#include <universal/q_shared.h>
#include <win32/win_local.h>

#include <universal/assertive.h>

#include <qcommon/qcommon.h>
#include <qcommon/threads.h>

#include <qcommon/com_fileaccess.h>
#include <stringed/stringed_hooks.h>

#include <direct.h>
#include <io.h>
#include <string>
#include <vector>
#include "com_memory.h"

#if defined(_WIN32)
_RTL_CRITICAL_SECTION s_criticalSections[CRITSECT_COUNT];
#else
#include <mutex>
std::mutex s_criticalSections[CRITSECT_COUNT];
uint32_t s_criticalSectionsCount[CRITSECT_COUNT] = { 0 };
#endif

void Sys_InitializeCriticalSections()
{
#if defined(_WIN32)
	for (int critSect = 0; critSect < CRITSECT_COUNT; critSect++) {
		InitializeCriticalSection(&s_criticalSections[critSect]);
	}
#endif
}

void Sys_EnterCriticalSection(int critSect)
{
	iassert(critSect >= 0 && critSect < CRITSECT_COUNT);
#if defined(_WIN32)
	EnterCriticalSection(&s_criticalSections[critSect]);
#else
    s_criticalSections[critSect].lock();

    iassert(s_criticalSectionsCount[critSect] == 0);
    s_criticalSectionsCount[critSect]++;
#endif
}

void Sys_LeaveCriticalSection(int critSect)
{
	iassert(critSect >= 0 && critSect < CRITSECT_COUNT);
#if defined(_WIN32)
	LeaveCriticalSection(&s_criticalSections[critSect]);
#else
    s_criticalSectionsCount[critSect]--;
    s_criticalSections[critSect].unlock();
#endif
}

void __cdecl Sys_Mkdir(const char *path)
{
    _mkdir(path);
}

static bool Sys_IsListedEntry(const _finddata64i32_t &findinfo)
{
    return !(findinfo.attrib & _A_SUBDIR)
        || I_stricmp(findinfo.name, ".") && I_stricmp(findinfo.name, "..") && I_stricmp(findinfo.name, "CVS");
}

static void __cdecl Sys_ListFilteredFiles(HunkUser *user, const char *basedir, const char *filter, char **list, int *numfiles)
{
    char search[256];
    char filename[256];
    _finddata64i32_t findinfo;

    Com_sprintf(search, sizeof(search), "%s\\*", basedir);
    const intptr_t findhandle = _findfirst64i32(search, &findinfo);
    if (findhandle == -1)
        return;
    do
    {
        if (!Sys_IsListedEntry(findinfo))
            continue;
        if (*numfiles >= 0x1FFF)
            break;

        Com_sprintf(filename, sizeof(filename), "%s\\%s", "", findinfo.name);
        if (Com_FilterPath(filter, filename, 0))
            list[(*numfiles)++] = Hunk_CopyString(user, filename);
    } while (_findnext64i32(findhandle, &findinfo) != -1);
    _findclose(findhandle);
}

static BOOL __cdecl HasFileExtension(const char *name, const char *extension)
{
    char search[256];

    Com_sprintf(search, sizeof(search), "*.%s", extension);
    return I_stricmpwild(search, name) == 0;
}

static char **Sys_FinishFileList(HunkUser *user, char *const *list, int nfiles, int *numfiles)
{
    *numfiles = nfiles;
    if (!nfiles)
    {
        Hunk_UserDestroy(user);
        return nullptr;
    }
    char **listCopy = (char **)Hunk_UserAlloc(user, sizeof(char *) * (nfiles + 2), sizeof(char *));
    *listCopy++ = (char *)user;
    for (int i = 0; i < nfiles; ++i)
        listCopy[i] = list[i];
    listCopy[nfiles] = nullptr;
    return listCopy;
}

char **__cdecl Sys_ListFiles(
    const char *directory,
    const char *extension,
    const char *filter,
    int *numfiles,
    int wantsubs)
{
    LargeLocal list_large_local(0x2000 * sizeof(char *));
    char **list = (char **)list_large_local.GetBuf();
    int nfiles = 0;
    if (filter)
    {
        HunkUser *user = Hunk_UserCreate(0x20000, "Sys_ListFiles", 0, 3);
        Sys_ListFilteredFiles(user, directory, filter, list, &nfiles);
        return Sys_FinishFileList(user, list, nfiles, numfiles);
    }

    int unwantedType = _A_SUBDIR;
    if (!extension)
        extension = "";
    if (extension[0] == '/' && !extension[1])
    {
        extension = "";
        unwantedType = 0;
    }
    char search[256];
    if (*extension)
        Com_sprintf(search, sizeof(search), "%s\\*.%s", directory, extension);
    else
        Com_sprintf(search, sizeof(search), "%s\\*", directory);
    _finddata64i32_t findinfo;
    const intptr_t findhandle = _findfirst64i32(search, &findinfo);
    if (findhandle == -1)
    {
        *numfiles = 0;
        return nullptr;
    }
    HunkUser *user = Hunk_UserCreate(0x20000, "Sys_ListFiles", 0, 3);
    do
    {
        const int type = findinfo.attrib & _A_SUBDIR;
        if (wantsubs ? !type : type == unwantedType)
            continue;
        if (!Sys_IsListedEntry(findinfo) || *extension && !HasFileExtension(findinfo.name, extension))
            continue;
        list[nfiles++] = Hunk_CopyString(user, findinfo.name);
        if (nfiles == 0x1FFF)
            break;
    } while (_findnext64i32(findhandle, &findinfo) != -1);
    _findclose(findhandle);
    return Sys_FinishFileList(user, list, nfiles, numfiles);
}

int __cdecl Sys_DirectoryHasContents(const char *directory)
{
    char search[256];
    _finddata64i32_t findinfo;

    Com_sprintf(search, sizeof(search), "%s\\*", directory);
    const intptr_t findhandle = _findfirst64i32(search, &findinfo);
    if (findhandle == -1)
        return 0;
    int hasContents = 0;
    do
    {
        if (Sys_IsListedEntry(findinfo))
        {
            hasContents = 1;
            break;
        }
    } while (_findnext64i32(findhandle, &findinfo) != -1);
    _findclose(findhandle);
    return hasContents;
}

char cwd[256];

char *__cdecl Sys_Cwd()
{
    _getcwd(cwd, 255);
    cwd[255] = 0;
    return cwd;
}

__declspec(noinline) const char *__cdecl Sys_DefaultHomePath()
{
    static char homePath[MAX_PATH];
    if (!homePath[0])
    {
        const char *localAppData = getenv("LOCALAPPDATA");
        if (!localAppData || !*localAppData)
            return NULL;
        Com_sprintf(homePath, sizeof(homePath), "%s\\SUQOS", localAppData);
        CreateDirectoryA(homePath, NULL);
    }
    return homePath;
}

static char s_reportPath[MAX_PATH];

const char *Sys_ReportPath()
{
    return s_reportPath[0] ? s_reportPath : Sys_DefaultHomePath();
}

char exePath[256];

char *__cdecl Sys_DefaultInstallPath()
{
    if (!exePath[0])
    {

        if (IsDebuggerPresent())
        {
            I_strncpyz(exePath, Sys_Cwd(), 256);
            return exePath;
        }
        HMODULE hinst = GetModuleHandleA(nullptr);
        int len = GetModuleFileNameA(hinst, exePath, 0x100u);
        if (len == 256)
            len = 255;
        while (len && exePath[len] != '\\' && exePath[len] != '/' && exePath[len] != ':')
            --len;
        exePath[len] = 0;
    }
    return exePath;
}
