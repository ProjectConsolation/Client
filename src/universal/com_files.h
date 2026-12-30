#pragma once

#include "q_shared.h"

#include <qcommon/com_fileaccess.h>

class FileStream;

enum FsThread : __int32
{
    FS_THREAD_MAIN = 0x0,
    FS_THREAD_STREAM = 0x1,
    FS_THREAD_DATABASE = 0x2,
    FS_THREAD_BACKEND = 0x3,
    FS_THREAD_SERVER = 0x4,
};

enum fsMode_t : __int32
{
    FS_READ = 0x0,
    FS_WRITE = 0x1,
    FS_APPEND = 0x2,
    FS_APPEND_SYNC = 0x3,
};

// Where a file is written. Reading always goes through the search path; the DLL's read functions take one of these too,
// but do nothing with it (0x102715D0).
enum fsLocation_t : __int32
{
    FS_LOCATION_GAME = 0x0,         // fs_homepath, in fs_gamedir ("main")
    FS_LOCATION_PROFILE = 0x1,      // fs_personalApplicationDataPath
    FS_LOCATION_MACHINE = 0x2,      // fs_allUsersApplicationDataPath
    FS_LOCATION_SAVEGAME = 0x3,     // fs_personalSavedGamePath
    FS_LOCATION_SCREENSHOT = 0x4,   // fs_screenshotPath
};

struct directory_t
{
    char path[256];
    char gamedir[256];
};
static_assert(sizeof(directory_t) == 0x200);

// SUQOS: DEVIATION - the DLL's node also has an iwd file. The stock game has none, and SUQOS does not read them.
struct searchpath_s
{
    searchpath_s *next;
    directory_t *dir;
    int bLocalized;
    int language;
};

struct fileHandleData_t
{
    FileStream *stream;
    int handleSync;
    int fileSize;
    char name[256];
};

bool __cdecl FS_Initialized();
void __cdecl FS_InitFilesystem();

int32_t __cdecl FS_FOpenFileRead(const char *filename, fileHandle_t *file);

int32_t __cdecl FS_FOpenFileByMode(char *qpath, fileHandle_t *f, fsMode_t mode);
uint32_t __cdecl FS_Read(uint8_t *buffer, uint32_t len, fileHandle_t h);

void __cdecl FS_FCloseFile(fileHandle_t h);

int32_t __cdecl FS_ReadFile(const char *qpath, void **buffer);
void __cdecl FS_FreeFile(char *buffer);

fileHandle_t __cdecl FS_FOpenFileWrite(const char *filename);
fileHandle_t __cdecl FS_FOpenFileWriteToLocation(const char *filename, fsLocation_t location);
fileHandle_t __cdecl FS_FOpenTextFileWrite(const char *filename);
fileHandle_t __cdecl FS_FOpenFileAppend(const char *filename);
uint32_t __cdecl FS_Write(const char *buffer, uint32_t len, fileHandle_t h);
uint32_t __cdecl FS_WriteLog(const char *buffer, uint32_t len, fileHandle_t h);

void __cdecl FS_Flush(fileHandle_t f);

int __cdecl FS_WriteFileToLocation(const char *filename, fsLocation_t location, const char *buffer, uint32_t size);

const char *__cdecl FS_GetLocationPath(fsLocation_t location);
int __cdecl FS_CreatePath(char *OSPath);
void __cdecl FS_BuildOSPath(const char *base, const char *game, const char *qpath, char *ospath);
void __cdecl FS_ConvertPath(char *s);

bool FS_LanguageHasFastFiles(int language);
const char **__cdecl FS_ListFiles(const char *path, const char *extension, int *numfiles, int allocTrackType);
const char **__cdecl FS_ListFilteredFiles(
    const searchpath_s *searchPath,
    const char *path,
    const char *extension,
    const char *filter,
    int *numfiles);
void __cdecl FS_SortFileList(const char **filelist, int numfiles);
void __cdecl FS_FreeFileList(const char **list, int allocTrackType);
int __cdecl FS_TouchFile(const char *name);
bool __cdecl FS_UseSearchPath(const searchpath_s *search);
void __cdecl FS_DisplayHandles();

extern const dvar_t *fs_homepath;
extern const dvar_t *fs_debug;
extern const dvar_t *fs_ignoreLocalized;
extern const dvar_t *fs_basepath;
extern const dvar_t *fs_copyfiles;
extern const dvar_t *fs_cdpath;
extern const dvar_t *fs_gameDirVar;
extern const dvar_t *fs_basegame;
extern const dvar_t *fs_personalSavedGamePath;
extern const dvar_t *fs_personalApplicationDataPath;
extern const dvar_t *fs_allUsersApplicationDataPath;
extern const dvar_t *fs_screenshotPath;

extern searchpath_s *fs_searchpaths;

extern int com_fileAccessed;
extern char fs_gamedir[256];
