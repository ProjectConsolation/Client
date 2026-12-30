#include <universal/q_shared.h>
#include "win_localize.h"
#include <universal/q_parse.h>
#include <stringed/stringed_hooks.h>
#include <qcommon/com_fileaccess.h>
#include "win_local.h"

#include <algorithm>

static LocalizationData localization;

#define LANGUAGE_BUF_SIZE 0x4000
static char language_buffer[LANGUAGE_BUF_SIZE];

bool __cdecl Win_IsChineseLocalization()
{
    int language = 0;
    if (localization.language)
        SEH_GetLanguageIndexForName(localization.language, &language);
    return language == 11;
}

// The folders in the order of the installer's language number. The DLL has no folder for some languages
// and uses the English one for them.
static const char *const s_languageFolders[] = {
    "english", "french", "german", "italian", "spanish", "english", "russian", "polish",
    "korean", "english", "japanese", "english", "english", "english", "czech",
};

// jb_mp_s: 0x102C2AA0
const char *Win_GetLanguageFolder()
{
    // SUQOS: DEVIATION - the DLL creates the key when it is missing. The key belongs to the 32-bit game.
    DWORD language = 0;
    DWORD size = sizeof(language);
    const LSTATUS status = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Activision\\QuantumOfSolace", L"GameLanguage",
        RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6432KEY, nullptr, &language, &size);
    // SUQOS: DEVIATION - the DLL does not check the number.
    if (status != ERROR_SUCCESS || language >= ARRAY_COUNT(s_languageFolders))
        language = 0;
    return s_languageFolders[language];
}

static int s_localizationLanguage;

int __cdecl Win_GetLocalizationLanguage()
{
    return s_localizationLanguage;
}

// jb_mp_s: 0x102C2B10
bool __cdecl Win_InitLocalization(int *language)
{
    localization.language = 0;
    localization.strings = 0;

    FILE *fp = FS_FileOpenReadText(va("zone\\%s\\localization.txt", Win_GetLanguageFolder()));
    // SUQOS: DEVIATION - a language that is not installed falls back to English.
    if (!fp)
        fp = FS_FileOpenReadText("zone\\english\\localization.txt");
    if (!fp)
        return false;

    const int size = (std::min)(FS_FileGetFileSize(fp), LANGUAGE_BUF_SIZE - 1);

    localization.language = language_buffer;
    const size_t readSize = FS_FileRead(language_buffer, size, fp);
    FS_FileClose(fp);
    if (!readSize)
    {
        localization.language = 0;
        return false;
    }

    localization.language[readSize] = 0;

    int lang = 0;
    for (int i = 0; localization.language[i]; ++i)
    {
        if (localization.language[i] == '\n')
        {
            localization.language[i] = 0;
            localization.strings = &localization.language[i] + 1;
            SEH_GetLanguageIndexForName(localization.language, &lang);
            break;
        }
    }

    if (language)
        *language = lang;
    s_localizationLanguage = lang;
    return true;
}

char* __cdecl Win_LocalizeRef(const char* ref)
{
    Com_BeginParseSession("localization");
    const char *strings = localization.strings;
    for (;;)
    {
        const char *token = Com_Parse(&strings)->token;
        if (!*token)
            break;
        const bool found = !strcmp(token, ref);
        token = Com_Parse(&strings)->token;
        if (!*token)
            break;
        if (found)
        {
            Com_EndParseSession();
            return va("%s", token);
        }
    }
    Com_EndParseSession();
    return va("%s", ref);
}

