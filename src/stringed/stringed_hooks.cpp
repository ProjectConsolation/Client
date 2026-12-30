#include <universal/q_shared.h>
#include "stringed_hooks.h"

#include <database/db_connect.h>
#include <qcommon/qcommon.h>
#include <universal/com_files.h>
#include <win32/win_localize.h>

#include <algorithm>
#include <cctype>
#include <cstring>

const dvar_t *loc_language;
const dvar_t *loc_forceEnglish;
const dvar_t *loc_translate;
const dvar_t *loc_warnings;
const dvar_t *loc_warningsAsErrors;

// ---- Languages ----

enum GameLanguage : int32_t
{
    LANGUAGE_ENGLISH = 0,
    LANGUAGE_KOREAN = 8,
    LANGUAGE_TAIWANESE = 9,
    LANGUAGE_JAPANESE = 10,
    LANGUAGE_CHINESE = 11,
    LANGUAGE_THAI = 12,
    MAX_LANGUAGES = 15,
};

// jb_mp_s: 0x1055E2E8
static const char *const s_languageNames[MAX_LANGUAGES] = {
    "english", "french", "german", "italian", "spanish", "british", "russian", "polish",
    "korean", "taiwanese", "japanese", "chinese", "thai", "leet", "czech",
};
static bool s_isInstalled[MAX_LANGUAGES];
static bool s_isAsian; // 0x10AB928C

// jb_mp_s: 0x103C9D60. SUQOS: DEVIATION - the language comes from Win_GetLocalizationLanguage and not straight from the
// registry (0x103C9C30), so an installation without the zones of the registry's language is English.
void SEH_InitLanguage()
{
    loc_language = Dvar_RegisterInt(
        "loc_language", Win_GetLocalizationLanguage(), 0, MAX_LANGUAGES - 1, DVAR_ARCHIVE | DVAR_LATCH, "Language");
    loc_forceEnglish = Dvar_RegisterBool(
        "loc_forceEnglish", false, DVAR_ARCHIVE | DVAR_LATCH, "Force english localized strings");
    loc_translate = Dvar_RegisterBool("loc_translate", true, DVAR_LATCH, "Enable translations");
    loc_warnings = Dvar_RegisterBool("loc_warnings", false, DVAR_NOFLAG, "Enable localization warnings");
    loc_warningsAsErrors = Dvar_RegisterBool(
        "loc_warningsAsErrors", false, DVAR_NOFLAG, "Throw an error for any unlocalized string");
    const int32_t language = loc_language->current.integer;
    s_isAsian = language >= LANGUAGE_KOREAN && language <= LANGUAGE_THAI;
}

// jb_mp_s: 0x103C9620
const char *SEH_GetLanguageName(int32_t language)
{
    return s_languageNames[language >= 0 && language < MAX_LANGUAGES ? language : LANGUAGE_ENGLISH];
}

// jb_mp_s: 0x103C98E0
bool SEH_GetLanguageIndexForName(const char *name, int32_t *language)
{
    for (int32_t i = 0; i < MAX_LANGUAGES; ++i)
    {
        if (!I_stricmp(name, s_languageNames[i]))
        {
            *language = i;
            return true;
        }
    }
    *language = LANGUAGE_ENGLISH;
    return false;
}

// jb_mp_s: 0x103C9720, 0x103C9800. The DLL looks for the files once, in SEH_InitLanguage.
int32_t SEH_GetInstalledLanguage(int32_t language)
{
    static bool isChecked;
    if (!isChecked)
    {
        for (int32_t i = 0; i < MAX_LANGUAGES; ++i)
            s_isInstalled[i] = FS_LanguageHasFastFiles(i);
        isChecked = true;
    }
    if (language < 0)
        return LANGUAGE_ENGLISH;
    for (int32_t i = 0; i < MAX_LANGUAGES; ++i)
        if (s_isInstalled[(language + i) % MAX_LANGUAGES])
            return (language + i) % MAX_LANGUAGES;
    return LANGUAGE_ENGLISH;
}

// jb_mp_s: 0x103C9940, with the tests at 0x103C9700 (Korean), 0x103C96D0 (Taiwanese), 0x103C9690 (Japanese) and
// 0x103C97E0 (Chinese)
uint32_t SEH_DecodeLetter(uint8_t first, uint8_t second, int32_t *usedCount)
{
    const auto isIn = [](uint8_t value, uint8_t low, uint8_t high) { return value >= low && value <= high; };
    bool isWide = false;
    if (s_isAsian)
    {
        switch (loc_language->current.integer)
        {
        case LANGUAGE_KOREAN:
            isWide = isIn(first, 0xB0, 0xC8) && isIn(second, 0xA1, 0xFE);
            break;
        case LANGUAGE_TAIWANESE:
            isWide = (isIn(first, 0xA1, 0xC6) || isIn(first, 0xC9, 0xF9))
                && (isIn(second, 0x40, 0x7E) || isIn(second, 0xA1, 0xFE));
            break;
        case LANGUAGE_JAPANESE:
            isWide = (isIn(first, 0x81, 0x9F) || isIn(first, 0xE0, 0xEF))
                && (isIn(second, 0x40, 0x7E) || isIn(second, 0x80, 0xFC));
            break;
        case LANGUAGE_CHINESE:
            isWide = isIn(first, 0x81, 0xFE) && isIn(second, 0x41, 0xFE);
            break;
        default:
            break;
        }
    }
    *usedCount = isWide ? 2 : 1;
    return isWide ? (uint32_t)(first << 8 | second) : first;
}

// ---- Texts ----

// jb_mp_s: 0x103C9F20, 0x103C9EF0. A single character is no reference.
const char *SEH_StringEd_GetString(const char *reference)
{
    if (!loc_translate || !loc_translate->current.enabled)
        return reference;
    if (!reference[0] || !reference[1])
        return reference;
    return qos::DB_Localize(reference);
}

// jb_mp_s: 0x103C9B60
const char *SEH_SafeTranslateString(const char *reference)
{
    static char text[1024];
    if (const char *translated = SEH_StringEd_GetString(reference))
        return translated;
    if (!loc_warnings || !loc_warnings->current.enabled)
    {
        I_strncpyz(text, reference, sizeof(text));
        return text;
    }
    if (loc_warningsAsErrors && loc_warningsAsErrors->current.enabled)
        Com_Error(ERR_LOCALIZATION, "Could not translate exe string \"%s\"", reference);
    else
        Com_PrintWarning(CON_CHANNEL_SYSTEM, "WARNING: Could not translate exe string \"%s\"\n", reference);
    Com_sprintf(text, sizeof(text), "^1UNLOCALIZED(^7%s^1)^7", reference);
    return text;
}

constexpr int32_t MAX_LOCALIZED_TEXT = 1024;

static bool ReportsErrors(msgLocErrType_t errType)
{
    return loc_warnings && loc_warnings->current.enabled && loc_warningsAsErrors
        && loc_warningsAsErrors->current.enabled && errType != LOCMSG_NOERR;
}

// jb_mp_s: 0x103C9F60. False: there is no text, and the caller wants to know.
static bool TranslatePart(const char *messageType, char (&part)[MAX_LOCALIZED_TEXT], msgLocErrType_t errType)
{
    if (const char *translated = SEH_StringEd_GetString(part))
    {
        if (translated != part)
            I_strncpyz(part, translated, sizeof(part));
        return true;
    }
    if (loc_warnings && loc_warnings->current.enabled)
    {
        if (ReportsErrors(errType))
            Com_Error(ERR_LOCALIZATION, "Could not translate part of %s: \"%s\"", messageType, part);
        else
            Com_PrintWarning(
                CON_CHANNEL_SYSTEM, "WARNING: Could not translate part of %s: \"%s\"\n", messageType, part);
        char marked[MAX_LOCALIZED_TEXT];
        Com_sprintf(marked, sizeof(marked), "^1UNLOCALIZED(^7%s^1)^7", part);
        I_strncpyz(part, marked, sizeof(part));
    }
    return errType != LOCMSG_NOERR;
}

// "&&" and a digit
static bool IsPlace(const char *text)
{
    return text[0] == '&' && text[1] == '&' && isdigit((uint8_t)text[2]);
}

// jb_mp_s: 0x103CA030. SUQOS: DEVIATION - the DLL has two results instead of ten and writes past the end of one when a
// text is too long; here it is cut.
const char *SEH_LocalizeTextMessage(const char *message, const char *messageType, msgLocErrType_t errType)
{
    constexpr char reference = 0x14, plain = 0x15, noPlaces = 0x16;
    static char results[10][MAX_LOCALIZED_TEXT];
    static uint32_t resultIndex;
    char(&result)[MAX_LOCALIZED_TEXT] = results[resultIndex++ % 10];
    memset(result, 0, sizeof(result));

    int32_t length = 0;
    int32_t placeCount = 0; // in the result
    int32_t nextPlace = 1;
    bool isReference = true;
    bool hasPlaces = true;
    bool isMarked = false;
    char tail[MAX_LOCALIZED_TEXT] = "";

    for (const char *in = message; *in;)
    {
        const char *const begin = in;
        while (*in && *in != reference && *in != plain && *in != noPlaces)
            ++in;
        if (in > begin)
        {
            char part[MAX_LOCALIZED_TEXT];
            I_strncpyz(part, begin, (std::min)((int32_t)(in - begin) + 1, MAX_LOCALIZED_TEXT));
            if (isReference && !TranslatePart(messageType, part, errType))
                return nullptr;
            const int32_t partLength = (int32_t)strlen(part);
            if (partLength + length >= MAX_LOCALIZED_TEXT)
            {
                if (ReportsErrors(errType))
                    Com_Error(ERR_DROP, "%s too long when translated: \"%s\"", messageType, message);
                Com_Printf(CON_CHANNEL_SYSTEM, "%s too long when translated: \"%s\"\n", messageType, message);
            }
            for (int32_t i = 0; i < partLength - 2; ++i)
            {
                if (!IsPlace(&part[i]))
                    continue;
                if (hasPlaces)
                {
                    ++placeCount;
                }
                else
                {
                    part[i] = noPlaces;
                    isMarked = true;
                }
            }
            int32_t at = length;
            const bool isInserted = placeCount > 0 && length > 0;
            if (isInserted)
            {
                // Without the right place the text goes over the last two characters, as in the DLL.
                for (at = 0; at < length - 2; ++at)
                {
                    if (!IsPlace(&result[at]))
                        continue;
                    if (result[at + 2] == '0')
                        Com_Printf(CON_CHANNEL_SYSTEM, "%s cannot have &&0 as conversion format: \"%s\"\n", messageType,
                            message);
                    if (result[at + 2] - '0' == nextPlace)
                    {
                        I_strncpyz(tail, &result[at + 3], sizeof(tail));
                        ++nextPlace;
                        break;
                    }
                }
                --placeCount;
                length = (std::max)(length - 3, 0);
            }
            I_strncpyz(&result[at], part, MAX_LOCALIZED_TEXT - at);
            if (isInserted && at + partLength < MAX_LOCALIZED_TEXT)
                I_strncpyz(&result[at + partLength], tail, MAX_LOCALIZED_TEXT - at - partLength);
            length = (std::min)(length + partLength, MAX_LOCALIZED_TEXT - 1);
        }
        hasPlaces = true;
        if (*in == reference || *in == plain)
            isReference = *in++ == reference;
        if (*in == noPlaces)
        {
            ++in;
            hasPlaces = false;
        }
    }
    if (isMarked)
        std::replace(result, result + length, noPlaces, '%');
    return result;
}
