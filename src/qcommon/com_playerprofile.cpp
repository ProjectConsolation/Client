#include <universal/q_shared.h>
#include "com_playerprofile.h"

#include "cmd.h"
#include "qcommon.h"
#include <universal/assertive.h>
#include <universal/com_files.h>
#include <universal/q_parse.h>
#include <win32/win_local.h>

#include <Windows.h>

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

static constexpr int MAX_PROFILE_NAME = 64;
static constexpr int MAX_CONFIGURE_DVARS = 64;

static const char *const PROFILE_CONFIG_FILE = "config_mp.cfg";
static const char *const DEFAULT_PROFILE = "Default";

const dvar_t *com_playerProfile;                // 0x10806824
const dvar_t *ui_playerProfileAlreadyChosen;    // 0x10806820

// jb_mp_s: 0x103F1630
static int Com_BuildPlayerProfilePathInternal(char *path, int pathSize, const char *playerName, const char *format, va_list va)
{
    iassert(path);
    iassert(pathSize > 0);
    iassert(playerName);
    const int prefixLen = _snprintf(path, pathSize, "players/%s/", playerName);
    if (prefixLen >= 0 && prefixLen < pathSize)
    {
        const int nameLen = _vsnprintf(path + prefixLen, pathSize - prefixLen, format, va);
        if (nameLen >= 0 && prefixLen + nameLen < pathSize)
            return prefixLen + nameLen;
    }
    path[pathSize - 1] = 0;
    return pathSize;
}

// jb_mp_s: 0x103F16A0
int __cdecl Com_BuildPlayerProfilePath(char *path, int pathSize, const char *format, ...)
{
    va_list va;
    int result;

    va_start(va, format);
    if (com_playerProfile)
    {
        if (!*com_playerProfile->current.string)
        {
            Com_Error(ERR_FATAL,
                "\x15" "Tried to use a player profile before it was set.  This is probably a menu bug.\n");
        }
        result = Com_BuildPlayerProfilePathInternal(path, pathSize, com_playerProfile->current.string, format, va);
    }
    else
    {
        result = _vsnprintf(path, pathSize, format, va);
    }
    va_end(va);
    return result;
}

// jb_mp_s: 0x103F16F0
int __cdecl Com_BuildPlayerProfilePathForPlayer(char *path, int pathSize, const char *playerName, const char *format, ...)
{
    va_list va;

    va_start(va, format);
    const int result = Com_BuildPlayerProfilePathInternal(path, pathSize, playerName, format, va);
    va_end(va);
    return result;
}

// jb_mp_s: 0x103F1710
bool __cdecl Com_DoesPlayerProfileExist(const char *playerName)
{
    if (!*playerName)
        return false;
    int profileCount = 0;
    const char **profiles = FS_ListFiles("players", "/", &profileCount, 10);
    bool exists = false;
    for (int i = 0; i < profileCount && !exists; ++i)
        exists = !I_stricmp(profiles[i], playerName);
    FS_FreeFileList(profiles, 10);
    return exists;
}

// jb_mp_s: 0x103F17A0
bool __cdecl Com_NewPlayerProfile(const char *playerName)
{
    char path[MAX_PROFILE_NAME];
    char ospath[256];

    if (Com_DoesPlayerProfileExist(playerName))
    {
        Com_Printf(CON_CHANNEL_SYSTEM, "Profile '%s' already exists\n", playerName);
        return false;
    }
    Com_BuildPlayerProfilePathForPlayer(path, sizeof(path), playerName, "%s", "");
    FS_BuildOSPath(FS_GetLocationPath(FS_LOCATION_PROFILE), "", path, ospath);
    if (FS_CreatePath(ospath))
    {
        Com_Printf(CON_CHANNEL_SYSTEM, "Unable to create new profile path: %s\n", ospath);
        return false;
    }
    return true;
}

// jb_mp_s: 0x103F1890
bool __cdecl Com_HasPlayerProfileConfig()
{
    char configFile[MAX_PROFILE_NAME];
    void *buffer;

    const char *playerName = com_playerProfile->current.string;
    if (!*playerName || !Com_DoesPlayerProfileExist(playerName))
        return false;
    Com_BuildPlayerProfilePath(configFile, sizeof(configFile), "%s", PROFILE_CONFIG_FILE);
    FS_ReadFile(configFile, &buffer);
    if (!buffer)
        return false;
    FS_FreeFile((char *)buffer);
    return true;
}

// jb_mp_s: 0x103F7140
void __cdecl Com_ExecStartupConfigs(int localClientNum, const char *configFile)
{
    Cbuf_AddText(localClientNum, "exec default_mp.cfg\n");
    Cbuf_AddText(localClientNum, "exec language.cfg\n");
    if (configFile)
    {
        // The config runs twice: at once, for what the default configs depend on, and again after them.
        const bool hasConfig = Cmd_ExecFromDisk(localClientNum, 0, configFile);
        Dvar_SetBoolByName("com_profilefirstrun", !hasConfig);
        if (hasConfig)
            Cbuf_AddText(localClientNum, va("exec %s\n", configFile));
    }
    Cbuf_Execute(localClientNum, 0);
    Dvar_SetInAutoExec(false);
    if (Com_SafeMode())
        Cbuf_AddText(localClientNum, "exec safemode_mp.cfg\n");
    Cbuf_Execute(localClientNum, 0);
}

// jb_mp_s: 0x103F1A30
void __cdecl Com_SetPlayerProfile(int localClientNum, const char *playerName)
{
    char configFile[MAX_PROFILE_NAME];

    Dvar_SetString(com_playerProfile, playerName);
    Com_BuildPlayerProfilePath(configFile, sizeof(configFile), "%s", PROFILE_CONFIG_FILE);
    Com_ExecStartupConfigs(localClientNum, configFile);
}

// The end of 0x103F1B50 and 0x103F1C00
static void Com_SwitchPlayerProfile(int localClientNum, const char *playerName)
{
    char disconnect[] = "disconnect";

    Cmd_ExecuteSingleCommand(localClientNum, 0, disconnect);
    Dvar_ResetProfileDvars();
    Com_SetPlayerProfile(localClientNum, playerName);
    if (Dvar_AnyLatchedValues())
        Cbuf_AddText(localClientNum, "snd_restart\n");
}

// jb_mp_s: 0x103F1B50
void __cdecl Com_RestorePlayerProfile()
{
    char playerName[MAX_PROFILE_NAME];

    I_strncpyz(playerName, com_playerProfile->current.string, sizeof(playerName));
    if (*playerName && Com_DoesPlayerProfileExist(playerName))
        Com_SwitchPlayerProfile(0, playerName);
}

// jb_mp_s: 0x103F1C00
void __cdecl Com_ChangePlayerProfile(int localClientNum, const char *newPlayerName)
{
    char playerName[MAX_PROFILE_NAME];

    if (!I_stricmp(newPlayerName, com_playerProfile->current.string))
        return;
    I_strncpyz(playerName, newPlayerName, sizeof(playerName));
    if (!Com_DoesPlayerProfileExist(playerName))
        Com_ExecStartupConfigs(localClientNum, nullptr);
    Com_SwitchPlayerProfile(localClientNum, playerName);
}

// The config of the profile with this name, or else of the one that was used last. The game's own files are only read.
static bool Com_FindStockProfileConfig(const char *playerName, char *configPath, int configPathSize)
{
    char stockPath[MAX_PATH];
    char search[MAX_PATH];
    WIN32_FIND_DATAA dir;

    // CSIDL_APPDATA, like fs_personalApplicationDataPath in the DLL (0x10272B20)
    const char *appData = getenv("APPDATA");
    if (!appData || !*appData)
        return false;
    _snprintf_s(stockPath, _TRUNCATE, "%s\\Activision\\Quantum of Solace\\players", appData);
    _snprintf_s(search, _TRUNCATE, "%s\\*", stockPath);
    const HANDLE find = FindFirstFileA(search, &dir);
    if (find == INVALID_HANDLE_VALUE)
        return false;

    bool found = false;
    FILETIME newest = {};
    do
    {
        char candidate[MAX_PATH];
        WIN32_FILE_ATTRIBUTE_DATA attributes;

        if (!(dir.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || dir.cFileName[0] == '.')
            continue;
        if (_snprintf_s(candidate, _TRUNCATE, "%s\\%s\\%s", stockPath, dir.cFileName, PROFILE_CONFIG_FILE) < 0)
            continue;
        if (!GetFileAttributesExA(candidate, GetFileExInfoStandard, &attributes))
            continue;
        const bool isSameName = !I_stricmp(dir.cFileName, playerName);
        if (!isSameName && found && CompareFileTime(&attributes.ftLastWriteTime, &newest) <= 0)
            continue;
        newest = attributes.ftLastWriteTime;
        I_strncpyz(configPath, candidate, configPathSize);
        found = true;
        if (isSameName)
            break;
    } while (FindNextFileA(find, &dir));
    FindClose(find);
    return found;
}

// SUQOS: DEVIATION - SUQOS has its own profile folder. The first time, it starts with a copy of the player's config.
static void Com_ImportStockProfile(const char *playerName)
{
    char stockConfig[MAX_PATH];
    char path[MAX_PROFILE_NAME];
    char ospath[256];

    if (Com_DoesPlayerProfileExist(playerName) || !Com_FindStockProfileConfig(playerName, stockConfig, sizeof(stockConfig)))
        return;
    if (!Com_NewPlayerProfile(playerName))
        return;
    Com_BuildPlayerProfilePathForPlayer(path, sizeof(path), playerName, "%s", PROFILE_CONFIG_FILE);
    FS_BuildOSPath(FS_GetLocationPath(FS_LOCATION_PROFILE), "", path, ospath);
    if (CopyFileA(stockConfig, ospath, TRUE))
        Com_Printf(CON_CHANNEL_SYSTEM, "Imported the player config from %s\n", stockConfig);
    else
        Com_PrintWarning(CON_CHANNEL_SYSTEM, "Couldn't import the player config from %s\n", stockConfig);
}

// jb_mp_s: 0x103F1A90
static bool Com_SetInitialPlayerProfile(int localClientNum)
{
    Com_ImportStockProfile(DEFAULT_PROFILE);
    if (!Com_DoesPlayerProfileExist(DEFAULT_PROFILE))
        return false;
    Com_SetPlayerProfile(localClientNum, DEFAULT_PROFILE);
    return true;
}

// jb_mp_s: 0x103F1CB0
void __cdecl Com_InitPlayerProfiles(int localClientNum)
{
    ui_playerProfileAlreadyChosen = Dvar_RegisterInt("ui_playerProfileAlreadyChosen", 0, 0, 1, DVAR_CHANGEABLE_RESET,
        "true if player profile has been selected.");
    Dvar_ChangeResetValue((dvar_s *)ui_playerProfileAlreadyChosen, 1);
    com_playerProfile = Dvar_RegisterString("com_playerProfile", "", DVAR_ROM, "Player profile");
    if (!Com_SetInitialPlayerProfile(localClientNum))
        Com_ExecStartupConfigs(localClientNum, nullptr);
}

// jb_mp_s: 0x103F5CE0
// '*' matches any text, '?' any character, and ' ' any text without a digit.
static int Com_GpuStringCompare(const char *wild, const char *s)
{
    iassert(wild);
    iassert(s);
    while (true)
    {
        const char charWild = *wild++;
        if (charWild == '*')
        {
            if (!*wild)
                return 0;
            if (*s && !Com_GpuStringCompare(wild - 1, s + 1))
                return 0;
            continue;
        }
        const char charRef = *s;
        if (charWild == ' ')
        {
            if (charRef && !isdigit((uint8_t)charRef) && !Com_GpuStringCompare(wild - 1, s + 1))
                return 0;
            continue;
        }
        ++s;
        if (charWild != charRef && charWild != '?')
        {
            const int delta = tolower((uint8_t)charWild) - tolower((uint8_t)charRef);
            if (delta)
                return delta < 0 ? -1 : 1;
        }
        if (!charWild)
            return 0;
    }
}

// jb_mp_s: 0x103F7CE0
bool __cdecl Com_DoesGpuStringMatch(const char *find, const char *ref)
{
    char wildcardTemplate[1024];

    wildcardTemplate[0] = '*';
    int wildcardLen = 1;
    for (; *find; ++find)
    {
        char letter = *find;
        if (isspace((uint8_t)letter))
        {
            if (wildcardTemplate[wildcardLen - 1] == ' ')
                continue;
            letter = ' ';
        }
        wildcardTemplate[wildcardLen] = letter;
        if (++wildcardLen == ARRAY_COUNT(wildcardTemplate) - 1)
            Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: \"find\" string is too long\n");
    }
    if (wildcardTemplate[wildcardLen - 1] != '*')
        wildcardTemplate[wildcardLen++] = '*';
    wildcardTemplate[wildcardLen] = 0;
    return Com_GpuStringCompare(wildcardTemplate, ref) == 0;
}
