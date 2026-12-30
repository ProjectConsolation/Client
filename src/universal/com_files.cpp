#include <universal/q_shared.h>
#include "com_files.h"
#include "filestream.h"

#include <qcommon/cmd.h>
#include <qcommon/files.h>
#include <qcommon/qcommon.h>
#include <qcommon/threads.h>
#include <stringed/stringed_hooks.h>
#include <universal/assertive.h>
#include <universal/com_memory.h>
#include <win32/win_local.h>

#include <Windows.h>

#include <cstdarg>
#include <cstdio>

// File handles, in groups by thread: 1-49 the main thread, 50-62 sound streams and the render backend, 63 the database.
// SUQOS: DEVIATION - 64 for the server thread. The DLL's server thread opens no files.
static constexpr int FIRST_STREAM_HANDLE = 50;
static constexpr int STREAM_HANDLE_COUNT = 13;
static constexpr int MAX_FILE_HANDLES = 65;

static constexpr int MAX_LISTED_FILES = 0x3FFF;
static constexpr int LANGUAGE_COUNT = 15;

const dvar_t *fs_debug;                         // 0x114E7178
const dvar_t *fs_copyfiles;                     // 0x114E7058
const dvar_t *fs_cdpath;                        // 0x114E705C
const dvar_t *fs_basepath;                      // 0x114E717C
const dvar_t *fs_basegame;                      // 0x114E7064
const dvar_t *fs_gameDirVar;                    // 0x114E7170
const dvar_t *fs_ignoreLocalized;               // 0x114E706C
const dvar_t *fs_homepath;                      // 0x114E738C
const dvar_t *fs_personalSavedGamePath;         // 0x114E7388
const dvar_t *fs_personalApplicationDataPath;   // 0x114E7068
const dvar_t *fs_allUsersApplicationDataPath;   // 0x114E7060
const dvar_t *fs_screenshotPath;                // 0x114E7280

int com_fileAccessed;                           // 0x114E7174
char fs_gamedir[256];                           // 0x114E7070
searchpath_s *fs_searchpaths;                   // 0x11A76550
static fileHandleData_t fsh[MAX_FILE_HANDLES];  // 0x114E7390

bool __cdecl FS_Initialized()
{
    return fs_searchpaths != nullptr;
}

static FileStream *__cdecl FS_StreamForHandle(fileHandle_t f)
{
    vassert(f > 0 && f < MAX_FILE_HANDLES, "(f) = %i", (int)f);
    iassert(fsh[f].stream);
    return fsh[f].stream;
}

void __cdecl FS_DisplayHandles()
{
    Com_Printf(CON_CHANNEL_FILES, "\nFile Handles:\n");
    for (int i = 1; i < MAX_FILE_HANDLES; ++i)
    {
        if (fsh[i].stream)
            Com_Printf(CON_CHANNEL_FILES, "handle %i: %s\n", i, fsh[i].name);
    }
}

void __cdecl FS_Flush(fileHandle_t f)
{
    FS_StreamForHandle(f)->Flush();
}

// jb_mp_s: 0x10270DB0
static fileHandle_t __cdecl FS_HandleForFile(FsThread thread)
{
    int first;
    int count;
    switch (thread)
    {
    case FS_THREAD_MAIN:
        first = 1;
        count = FIRST_STREAM_HANDLE - 1;
        break;
    case FS_THREAD_STREAM:
    case FS_THREAD_BACKEND:
        first = FIRST_STREAM_HANDLE;
        count = STREAM_HANDLE_COUNT;
        break;
    case FS_THREAD_SERVER:
        first = 64;
        count = 1;
        break;
    default:
        first = 63;
        count = 1;
        break;
    }
    for (int i = 0; i < count; ++i)
    {
        if (!fsh[first + i].stream)
            return first + i;
    }
    // SUQOS: DEVIATION - the DLL stops with the error on every thread. Here only the main thread can leave its frame, so
    // the others get no file.
    if (thread == FS_THREAD_MAIN)
    {
        for (int i = 1; i < MAX_FILE_HANDLES; ++i)
            Com_Printf(CON_CHANNEL_FILES, "FILE %2i: '%s'\n", i, fsh[i].name);
        Com_Error(ERR_DROP, "\x15" "FS_HandleForFile: none free");
    }
    return 0;
}

static bool FS_GetCurrentThread(FsThread &thread)
{
    if (Sys_IsMainThread())
        thread = FS_THREAD_MAIN;
    else if (Sys_IsDatabaseThread())
        thread = FS_THREAD_DATABASE;
    else if (Sys_IsRenderThread())
        thread = FS_THREAD_BACKEND;
    else if (Sys_IsServerThread())
        thread = FS_THREAD_SERVER;
    else
        return false;
    return true;
}

static fileHandle_t FS_HandleForStream(FileStream *stream, const char *filename, FsThread thread)
{
    const fileHandle_t f = FS_HandleForFile(thread);
    if (!f)
    {
        delete stream;
        return 0;
    }
    fsh[f].stream = stream;
    fsh[f].handleSync = 0;
    I_strncpyz(fsh[f].name, filename, sizeof(fsh[f].name));
    return f;
}

static void __cdecl FS_ReplaceSeparators(char *path)
{
    bool wasSep = false;
    char *dst = path;
    for (const char *src = path; *src; ++src)
    {
        if (*src != '/' && *src != '\\')
        {
            wasSep = false;
            *dst++ = *src;
        }
        else if (!wasSep)
        {
            wasSep = true;
            *dst++ = '\\';
        }
    }
    *dst = 0;
}

// jb_mp_s: 0x10270230
void __cdecl FS_BuildOSPath(const char *base, const char *game, const char *qpath, char *ospath)
{
    iassert(base);
    iassert(game);
    iassert(qpath);
    iassert(ospath);
    const int baseLen = (int)strlen(base);
    const int gameLen = (int)strlen(game);
    const int qpathLen = (int)strlen(qpath);
    if (baseLen + gameLen + qpathLen + 2 >= 256)
        Com_Error(ERR_FATAL, "\x15" "FS_BuildOSPath: os path length exceeded\n");
    memcpy(ospath, base, baseLen);
    ospath[baseLen] = '/';
    memcpy(ospath + baseLen + 1, game, gameLen);
    ospath[baseLen + 1 + gameLen] = '/';
    memcpy(ospath + baseLen + gameLen + 2, qpath, qpathLen + 1);
    FS_ReplaceSeparators(ospath);
}

// jb_mp_s: 0x10270D40
int __cdecl FS_CreatePath(char *OSPath)
{
    if (strstr(OSPath, "..") || strstr(OSPath, "::"))
    {
        Com_PrintWarning(CON_CHANNEL_FILES, "WARNING: refusing to create relative path \"%s\"\n", OSPath);
        return 1;
    }
    for (char *ofs = OSPath + 1; *ofs; ++ofs)
    {
        if (*ofs == '\\')
        {
            *ofs = 0;
            Sys_Mkdir(OSPath);
            *ofs = '\\';
        }
    }
    return 0;
}

// jb_mp_s: 0x102714D0
static void __cdecl FS_CopyFile(const char *fromOSPath, char *toOSPath)
{
    FILE *from = FS_FileOpenReadBinary(fromOSPath);
    if (!from)
        return;
    const int len = FS_FileGetFileSize(from);
    uint8_t *buf = (uint8_t *)malloc(len);
    if (FS_FileRead(buf, len, from) != len)
        Com_Error(ERR_FATAL, "\x15" "Short read in FS_CopyFile()\n");
    FS_FileClose(from);
    FILE *to = FS_CreatePath(toOSPath) ? nullptr : FS_FileOpenWriteBinary(toOSPath);
    if (to)
    {
        if (FS_FileWrite(buf, len, to) != len)
            Com_Error(ERR_FATAL, "\x15" "Short write in FS_CopyFile()\n");
        FS_FileClose(to);
    }
    free(buf);
}

// jb_mp_s: 0x10270920
void __cdecl FS_FCloseFile(fileHandle_t h)
{
    if (h && fsh[h].stream)
    {
        fsh[h].stream->Close();
        delete fsh[h].stream;
    }
    Com_Memset(&fsh[h], 0, sizeof(fsh[h]));
}

const char *__cdecl FS_GetLocationPath(fsLocation_t location)
{
    switch (location)
    {
    case FS_LOCATION_PROFILE:
        return fs_personalApplicationDataPath->current.string;
    case FS_LOCATION_MACHINE:
        return fs_allUsersApplicationDataPath->current.string;
    case FS_LOCATION_SAVEGAME:
        return fs_personalSavedGamePath->current.string;
    case FS_LOCATION_SCREENSHOT:
        return fs_screenshotPath->current.string;
    default:
        return fs_homepath->current.string;
    }
}

static void FS_BuildLocationPath(const char *filename, fsLocation_t location, char *ospath)
{
    FS_BuildOSPath(FS_GetLocationPath(location), location == FS_LOCATION_GAME ? fs_gamedir : "", filename, ospath);
}

// jb_mp_s: 0x10271460
static fileHandle_t __cdecl FS_GetHandleAndOpenFile(const char *filename, const char *ospath, FsThread thread)
{
    FILE *file = FS_FileOpenWriteBinary(ospath);
    if (!file)
        return 0;
    return FS_HandleForStream(new StdFileStream(file, ospath), filename, thread);
}

static fileHandle_t FS_FOpenOSFileWrite(const char *filename, char *ospath)
{
    if (fs_debug->current.integer)
        Com_Printf(CON_CHANNEL_FILES, "FS_FOpenFileWrite: %s\n", ospath);
    if (FS_CreatePath(ospath))
        return 0;
    return FS_GetHandleAndOpenFile(filename, ospath, FS_THREAD_MAIN);
}

// jb_mp_s: 0x10271B60
fileHandle_t __cdecl FS_FOpenFileWriteToLocation(const char *filename, fsLocation_t location)
{
    char ospath[256];

    FS_BuildLocationPath(filename, location, ospath);
    return FS_FOpenOSFileWrite(filename, ospath);
}

fileHandle_t __cdecl FS_FOpenFileWrite(const char *filename)
{
    return FS_FOpenFileWriteToLocation(filename, FS_LOCATION_GAME);
}

fileHandle_t __cdecl FS_FOpenTextFileWrite(const char *filename)
{
    char ospath[256];

    FS_BuildLocationPath(filename, FS_LOCATION_GAME, ospath);
    if (fs_debug->current.integer)
        Com_Printf(CON_CHANNEL_FILES, "FS_FOpenFileWrite: %s\n", ospath);
    if (FS_CreatePath(ospath))
        return 0;
    FILE *file = FS_FileOpenWriteText(ospath);
    if (!file)
        return 0;
    return FS_HandleForStream(new StdFileStream(file, ospath), filename, FS_THREAD_MAIN);
}

// jb_mp_s: 0x10271380
fileHandle_t __cdecl FS_FOpenFileAppend(const char *filename)
{
    char ospath[256];

    iassert(Sys_IsMainThread() || Sys_IsRenderThread());
    FS_BuildLocationPath(filename, FS_LOCATION_GAME, ospath);
    if (fs_debug->current.integer)
        Com_Printf(CON_CHANNEL_FILES, "FS_FOpenFileAppend: %s\n", ospath);
    if (FS_CreatePath(ospath))
        return 0;
    FILE *file = FS_FileOpenAppendText(ospath);
    if (!file)
        return 0;
    return FS_HandleForStream(new StdFileStream(file, ospath), filename,
        Sys_IsMainThread() ? FS_THREAD_MAIN : FS_THREAD_BACKEND);
}

static bool FS_IsBackupSubStr(const char *filenameSubStr)
{
    return filenameSubStr[0] == '.' && filenameSubStr[1] == '.' || filenameSubStr[0] == ':' && filenameSubStr[1] == ':';
}

// jb_mp_s: 0x10270110
static bool __cdecl FS_SanitizeFilename(const char *filename, char *sanitizedName, int sanitizedNameSize)
{
    iassert(filename);
    iassert(sanitizedName);
    iassert(sanitizedNameSize > 0);

    const char *src = filename;
    while (*src == '/' || *src == '\\')
        ++src;
    int dstIndex = 0;
    for (; *src; ++src)
    {
        if (FS_IsBackupSubStr(src))
            return false;
        if (src[0] == '.' && (!src[1] || src[1] == '/' || src[1] == '\\'))
            continue;
        if (dstIndex + 1 >= sanitizedNameSize)
            return false;
        if (src[0] == '/' || src[0] == '\\')
        {
            sanitizedName[dstIndex] = '/';
            while (src[1] == '/' || src[1] == '\\')
                ++src;
        }
        else
        {
            sanitizedName[dstIndex] = src[0];
        }
        ++dstIndex;
    }
    sanitizedName[dstIndex] = 0;
    return true;
}

bool __cdecl FS_UseSearchPath(const searchpath_s *search)
{
    if (!search->bLocalized)
        return true;
    return !fs_ignoreLocalized->current.enabled && search->language == loc_language->current.integer;
}

// jb_mp_s: 0x102715D0
static int32_t __cdecl FS_FOpenFileReadForThread(const char *filename, fileHandle_t *file, FsThread thread)
{
    char sanitizedName[256];
    char ospath[256];

    iassert(filename);
    if (!FS_SanitizeFilename(filename, sanitizedName, sizeof(sanitizedName)))
    {
        if (file)
            *file = 0;
        return -1;
    }

    if (!file)
    {
        for (const searchpath_s *search = fs_searchpaths; search; search = search->next)
        {
            if (!FS_UseSearchPath(search))
                continue;
            FS_BuildOSPath(search->dir->path, search->dir->gamedir, sanitizedName, ospath);
            if (FS_OSFileExists(ospath))
                return 1;
        }
        return -1;
    }

    *file = FS_HandleForFile(thread);
    if (!*file)
        return -1;
    fileHandleData_t *handle = &fsh[*file];
    for (const searchpath_s *search = fs_searchpaths; search; search = search->next)
    {
        if (!FS_UseSearchPath(search))
            continue;
        const directory_t *dir = search->dir;
        FS_BuildOSPath(dir->path, dir->gamedir, sanitizedName, ospath);
        handle->stream = FileStream_OpenRead(ospath, FS_SOURCE_DISK);
        if (!handle->stream)
            continue;
        I_strncpyz(handle->name, sanitizedName, sizeof(handle->name));
        if (fs_debug->current.integer && thread == FS_THREAD_MAIN)
        {
            Com_Printf(CON_CHANNEL_FILES, "FS_FOpenFileRead: %s (found in '%s/%s')\n", sanitizedName, dir->path,
                dir->gamedir);
        }
        // SUQOS: DEVIATION - the DLL copies the file into the game folder (fs_basepath).
        if (fs_copyfiles->current.enabled && !I_stricmp(dir->path, fs_cdpath->current.string))
        {
            char copypath[256];
            FS_BuildOSPath(fs_homepath->current.string, dir->gamedir, sanitizedName, copypath);
            FS_CopyFile(ospath, copypath);
        }
        return handle->stream->GetSize();
    }
    if (fs_debug->current.integer && thread == FS_THREAD_MAIN)
        Com_Printf(CON_CHANNEL_FILES, "Can't find %s\n", filename);
    *file = 0;
    return -1;
}

// jb_mp_s: 0x10271D60
int32_t __cdecl FS_FOpenFileRead(const char *filename, fileHandle_t *file)
{
    FsThread thread;

    if (!FS_GetCurrentThread(thread))
    {
        Com_PrintError(CON_CHANNEL_FILES, "FS_FOpenFileReadCurrentThread for an unknown thread\n");
        if (file)
            *file = 0;
        return -1;
    }
    if (thread == FS_THREAD_MAIN)
        com_fileAccessed = 1;
    return FS_FOpenFileReadForThread(filename, file, thread);
}

int32_t __cdecl FS_FOpenFileByMode(char *qpath, fileHandle_t *f, fsMode_t mode)
{
    int32_t r;
    switch (mode)
    {
    case FS_READ:
        r = FS_FOpenFileRead(qpath, f);
        break;
    case FS_WRITE:
        *f = FS_FOpenFileWrite(qpath);
        r = *f ? 0 : -1;
        break;
    case FS_APPEND:
    case FS_APPEND_SYNC:
        *f = FS_FOpenFileAppend(qpath);
        r = *f ? 0 : -1;
        break;
    default:
        Com_Error(ERR_FATAL, "\x15" "FSH_FOpenFile: bad mode");
        return -1;
    }
    if (f && *f)
    {
        fsh[*f].fileSize = r;
        fsh[*f].handleSync = mode == FS_APPEND_SYNC;
    }
    return r;
}

// jb_mp_s: 0x10270840
uint32_t __cdecl FS_Read(uint8_t *buffer, uint32_t len, fileHandle_t h)
{
    if (!h)
        return 0;
    FileStream *stream = FS_StreamForHandle(h);
    uint32_t remaining = len;
    bool tried = false;
    while (remaining)
    {
        const int32_t read = stream->Read(buffer, remaining);
        if (!read)
        {
            if (tried)
                break;
            tried = true;
        }
        if (read == -1)
        {
            if (h >= FIRST_STREAM_HANDLE && h < FIRST_STREAM_HANDLE + STREAM_HANDLE_COUNT)
                return -1;
            Com_Error(ERR_FATAL, "\x15" "FS_Read: -1 bytes read");
        }
        remaining -= read;
        buffer += read;
    }
    return len - remaining;
}

// jb_mp_s: 0x10270330
uint32_t __cdecl FS_Write(const char *buffer, uint32_t len, fileHandle_t h)
{
    if (!h)
        return 0;
    FileStream *stream = FS_StreamForHandle(h);
    uint32_t remaining = len;
    bool tried = false;
    while (remaining)
    {
        const int32_t written = stream->Write(buffer, remaining);
        if (!written)
        {
            if (tried)
                return 0;
            tried = true;
        }
        if (written == -1)
            return 0;
        remaining -= written;
        buffer += written;
    }
    if (fsh[h].handleSync)
        stream->Flush();
    return len;
}

uint32_t __cdecl FS_WriteLog(const char *buffer, uint32_t len, fileHandle_t h)
{
    return FS_Write(buffer, len, h);
}

// jb_mp_s: 0x10271E40
int32_t __cdecl FS_ReadFile(const char *qpath, void **buffer)
{
    if (!qpath || !*qpath)
        Com_Error(ERR_FATAL, "\x15" "FS_ReadFile with empty name\n");
    fileHandle_t h;
    const int32_t len = FS_FOpenFileRead(qpath, &h);
    if (!h)
    {
        if (buffer)
            *buffer = nullptr;
        return -1;
    }
    if (buffer)
    {
        uint8_t *buf = (uint8_t *)Hunk_AllocateTempMemory(len + 1, "FS_ReadFile");
        *buffer = buf;
        FS_Read(buf, len, h);
        buf[len] = 0;
    }
    FS_FCloseFile(h);
    return len;
}

// jb_mp_s: 0x10270100
void __cdecl FS_FreeFile(char *buffer)
{
    iassert(buffer);
    Hunk_FreeTempMemory(buffer);
}

// jb_mp_s: 0x10271D00
int __cdecl FS_WriteFileToLocation(const char *filename, fsLocation_t location, const char *buffer, uint32_t size)
{
    const fileHandle_t f = FS_FOpenFileWriteToLocation(filename, location);
    if (!f)
    {
        Com_Printf(CON_CHANNEL_FILES, "Failed to open %s\n", filename);
        return 0;
    }
    const uint32_t written = FS_Write(buffer, size, f);
    FS_FCloseFile(f);
    if (written == size)
        return 1;
    // SUQOS: DEVIATION - the DLL removes the file of this name in the game folder (0x10270520), not the one it wrote.
    char ospath[256];
    FS_BuildLocationPath(filename, location, ospath);
    remove(ospath);
    return 0;
}

void __cdecl FS_ConvertPath(char *s)
{
    for (; *s; ++s)
    {
        if (*s == '\\' || *s == ':')
            *s = '/';
    }
}

// jb_mp_s: 0x10271C60
static int __cdecl FS_AddFileToList(HunkUser *user, const char *name, const char **list, int nfiles)
{
    if (nfiles == MAX_LISTED_FILES)
    {
        Com_PrintWarning(CON_CHANNEL_FILES, "WARNING: FS_AddFileToList - max files reached, dropping %s\n", name);
        return MAX_LISTED_FILES;
    }
    for (int i = 0; i < nfiles; ++i)
    {
        if (!I_stricmp(name, list[i]))
            return nfiles;
    }
    list[nfiles] = Hunk_CopyString(user, name);
    return nfiles + 1;
}

// jb_mp_s: 0x102723E0
const char **__cdecl FS_ListFilteredFiles(
    const searchpath_s *searchPath,
    const char *path,
    const char *extension,
    const char *filter,
    int *numfiles)
{
    char sanitizedPath[256];
    char ospath[256];

    *numfiles = 0;
    if (!path)
        return nullptr;
    if (!extension)
        extension = "";
    if (!FS_SanitizeFilename(path, sanitizedPath, sizeof(sanitizedPath)))
        return nullptr;
    const bool isDirSearch = !I_stricmp(extension, "/");
    int nfiles = 0;
    // Twice the DLL's size: the list alone is as large as the DLL's block when the pointers are 64-bit.
    HunkUser *user = Hunk_UserCreate(0x40000, "FS_ListFilteredFiles", false, 3);

    const char **list = (const char **)Hunk_UserAlloc(user, sizeof(*list) * (MAX_LISTED_FILES + 2), sizeof(*list));
    *list++ = (const char *)user;
    for (const searchpath_s *search = searchPath; search; search = search->next)
    {
        if (!FS_UseSearchPath(search))
            continue;
        FS_BuildOSPath(search->dir->path, search->dir->gamedir, sanitizedPath, ospath);
        int numSysFiles;
        char **sysFiles = Sys_ListFiles(ospath, extension, filter, &numSysFiles, isDirSearch);
        for (int i = 0; i < numSysFiles; ++i)
            nfiles = FS_AddFileToList(user, sysFiles[i], list, nfiles);
        FS_FreeFileList((const char **)sysFiles, 10);
    }
    if (!nfiles)
    {
        Hunk_UserDestroy(user);
        return nullptr;
    }
    *numfiles = nfiles;
    list[nfiles] = nullptr;
    return list;
}

const char **__cdecl FS_ListFiles(const char *path, const char *extension, int *numfiles, int allocTrackType)
{
    return FS_ListFilteredFiles(fs_searchpaths, path, extension, nullptr, numfiles);
}

void __cdecl FS_FreeFileList(const char **list, int allocTrackType)
{
    if (list)
        Hunk_UserDestroy((HunkUser *)*(list - 1));
}

// jb_mp_s: 0x10270090
static int __cdecl FS_PathCmp(const char *s1, const char *s2)
{
    int c1;
    do
    {
        c1 = *s1++;
        int c2 = *s2++;
        if (I_islower(c1))
            c1 -= ' ';
        if (I_islower(c2))
            c2 -= ' ';
        if (c1 == '\\' || c1 == ':')
            c1 = '/';
        if (c2 == '\\' || c2 == ':')
            c2 = '/';
        if (c1 < c2)
            return -1;
        if (c1 > c2)
            return 1;
    } while (c1);
    return 0;
}

// jb_mp_s: 0x10270E70
void __cdecl FS_SortFileList(const char **filelist, int numfiles)
{
    const char **sortedlist = (const char **)Z_Malloc(sizeof(*sortedlist) * (numfiles + 1), "FS_SortFileList", 3);
    sortedlist[0] = nullptr;
    for (int numsortedfiles = 0; numsortedfiles < numfiles; ++numsortedfiles)
    {
        int j = 0;
        while (j < numsortedfiles && FS_PathCmp(filelist[numsortedfiles], sortedlist[j]) >= 0)
            ++j;
        for (int k = numsortedfiles; k > j; --k)
            sortedlist[k] = sortedlist[k - 1];
        sortedlist[j] = filelist[numsortedfiles];
    }
    Com_Memcpy(filelist, sortedlist, sizeof(*sortedlist) * numfiles);
    Z_Free(sortedlist, 3);
}

int __cdecl FS_TouchFile(const char *name)
{
    return FS_FOpenFileRead(name, nullptr) >= 0;
}

// The folders without a language come first, the newest in front; then the ones of a language, the newest in front.
static void __cdecl FS_AddSearchPath(searchpath_s *search)
{
    searchpath_s **pSearch = &fs_searchpaths;
    if (search->bLocalized)
    {
        while (*pSearch && !(*pSearch)->bLocalized)
            pSearch = &(*pSearch)->next;
    }
    search->next = *pSearch;
    *pSearch = search;
}

// jb_mp_s: 0x103C9800 (the test for one language)
bool FS_LanguageHasFastFiles(int language)
{
    char ospath[256];

    FS_BuildOSPath(fs_basepath->current.string, va("zone\\%s", SEH_GetLanguageName(language)), "code_post_gfx_mp.ff", ospath);
    return FS_OSFileExists(ospath);
}

// jb_mp_s: 0x10272810
static void __cdecl FS_AddGameDirectory(const char *path, const char *dir, int bLanguageDirectory, int iLanguage)
{
    char ospath[256];
    char szGameFolder[64];

    if (bLanguageDirectory)
        Com_sprintf(szGameFolder, sizeof(szGameFolder), "%s/%s", dir, SEH_GetLanguageName(iLanguage));
    else
        I_strncpyz(szGameFolder, dir, sizeof(szGameFolder));
    for (const searchpath_s *search = fs_searchpaths; search; search = search->next)
    {
        if (I_stricmp(search->dir->path, path) || I_stricmp(search->dir->gamedir, szGameFolder))
            continue;
        if (search->bLocalized != bLanguageDirectory)
        {
            Com_PrintWarning(CON_CHANNEL_FILES,
                "WARNING: game folder %s/%s added as both localized & non-localized. Using folder as %s\n", path,
                szGameFolder, search->bLocalized ? "localized" : "non-localized");
        }
        if (search->bLocalized && search->language != iLanguage)
        {
            Com_PrintWarning(CON_CHANNEL_FILES,
                "WARNING: game golder %s/%s re-added as localized folder with different language\n", path, szGameFolder);
        }
        return;
    }
    if (bLanguageDirectory)
    {
        FS_BuildOSPath(path, szGameFolder, "", ospath);
        ospath[strlen(ospath) - 1] = 0;
        if (!Sys_DirectoryHasContents(ospath))
            return;
    }
    else
    {
        I_strncpyz(fs_gamedir, szGameFolder, sizeof(fs_gamedir));
    }
    searchpath_s *search = (searchpath_s *)Z_Malloc(sizeof(searchpath_s), "FS_AddGameDirectory", 3);
    search->dir = (directory_t *)Z_Malloc(sizeof(directory_t), "FS_AddGameDirectory", 3);
    I_strncpyz(search->dir->path, path, sizeof(search->dir->path));
    I_strncpyz(search->dir->gamedir, szGameFolder, sizeof(search->dir->gamedir));
    search->bLocalized = bLanguageDirectory;
    search->language = iLanguage;
    FS_AddSearchPath(search);
}

// jb_mp_s: 0x10272AE0
static void __cdecl FS_AddLocalizedGameDirectory(const char *path, const char *dir)
{
    for (int language = LANGUAGE_COUNT - 1; language >= 0; --language)
        FS_AddGameDirectory(path, dir, 1, language);
    FS_AddGameDirectory(path, dir, 0, 0);
}

// jb_mp_s: 0x10272B20
static void FS_RegisterDvars()
{
    fs_debug = Dvar_RegisterInt("fs_debug", 0, 0, 2, DVAR_NOFLAG, "Enable file system debugging information");
    fs_copyfiles = Dvar_RegisterBool("fs_copyfiles", false, DVAR_INIT, "Copy all used files to another location");
    fs_cdpath = Dvar_RegisterString("fs_cdpath", "", DVAR_INIT, "CD path");
    fs_basepath = Dvar_RegisterString("fs_basepath", Sys_Cwd(), DVAR_INIT | DVAR_CHANGEABLE_RESET, "Base game path");
    fs_basegame = Dvar_RegisterString("fs_basegame", "", DVAR_INIT, "Base game name");
    fs_gameDirVar = Dvar_RegisterString("fs_game", "", DVAR_SERVERINFO | DVAR_SYSTEMINFO | DVAR_INIT, "Game Name");
    fs_ignoreLocalized = Dvar_RegisterBool("fs_ignoreLocalized", false, DVAR_LATCH | DVAR_CHEAT, "Ignore localized files");

    // SUQOS: DEVIATION - the DLL writes into the game folder (fs_homepath), the player's and all users' application data
    // folder and the player's documents, each in Activision\Quantum of Solace. SUQOS leaves those as they are and keeps
    // everything it writes in its own folder.
    const char *ownPath = Sys_DefaultHomePath();
    if (!ownPath || !*ownPath)
        Com_Error(ERR_FATAL, "\x15" "Couldn't find a folder for the files of SUQOS\n");
    fs_homepath = Dvar_RegisterString("fs_homepath", ownPath, DVAR_INIT | DVAR_CHANGEABLE_RESET, "Game home path");
    ownPath = fs_homepath->current.string;
    fs_personalSavedGamePath = Dvar_RegisterString("fs_personalSavedGamePath", va("%s\\Saved Games", ownPath),
        DVAR_INIT, "user saved game path.");
    fs_personalApplicationDataPath = Dvar_RegisterString("fs_personalApplicationDataPath", ownPath, DVAR_INIT,
        "user application data path.");
    fs_allUsersApplicationDataPath = Dvar_RegisterString("fs_allUsersApplicationDataPath", ownPath, DVAR_INIT,
        "all users application data path.");
    fs_screenshotPath = Dvar_RegisterString("fs_screenshotPath", ownPath, DVAR_INIT,
        "The MyDocuments/Activision/Quantum of Solace path, screenshot are placed in the 'screenshot' subfolder.");
}

// jb_mp_s: 0x10272D80
static void __cdecl FS_Startup()
{
    Com_Printf(CON_CHANNEL_FILES, "----- FS_Startup -----\n");
    FS_RegisterDvars();
    const char *const gameName = fs_gameDirVar->current.string;
    const char *const cdPath = fs_cdpath->current.string;
    const char *const basePath = fs_basepath->current.string;
    const char *const homePath = fs_homepath->current.string;
    FS_AddLocalizedGameDirectory(fs_personalApplicationDataPath->current.string, gameName);
    FS_AddLocalizedGameDirectory(fs_allUsersApplicationDataPath->current.string, gameName);
    FS_AddLocalizedGameDirectory(fs_personalSavedGamePath->current.string, gameName);
    FS_AddLocalizedGameDirectory(fs_screenshotPath->current.string, gameName);
    if (*cdPath)
    {
        FS_AddLocalizedGameDirectory(cdPath, "devraw_shared");
        FS_AddLocalizedGameDirectory(cdPath, "devraw");
        FS_AddLocalizedGameDirectory(cdPath, "main");
    }
    // SUQOS: DEVIATION - loose files for the checks and tests of the scripts (g_scr_main_mp.cpp), next to the exe or in
    // the game folder. The stock game has no such folder.
    FS_AddLocalizedGameDirectory(
        Sys_DirectoryHasContents(va("%s\\raw", Sys_DefaultInstallPath())) ? Sys_DefaultInstallPath() : basePath, "raw");
    FS_AddLocalizedGameDirectory(homePath, "players");
    if (*basePath)
        FS_AddLocalizedGameDirectory(basePath, "main");
    if (*basePath && I_stricmp(homePath, basePath))
        FS_AddLocalizedGameDirectory(homePath, "main");
    FS_AddCommands();
    FS_DisplayPath();
    Dvar_ClearModified((dvar_s *)fs_gameDirVar);
    Com_Printf(CON_CHANNEL_FILES, "----------------------\n");
}

// jb_mp_s: 0x10272EF0
void __cdecl FS_InitFilesystem()
{
    Com_StartupVariable("fs_cdpath");
    Com_StartupVariable("fs_basepath");
    Com_StartupVariable("fs_homepath");
    Com_StartupVariable("fs_game");
    Com_StartupVariable("fs_copyfiles");
    Com_StartupVariable("loc_language");
    SEH_InitLanguage();
    FS_Startup();
}

// Not in QoS. Kept for callers outside this file; each goes when its last caller does.

