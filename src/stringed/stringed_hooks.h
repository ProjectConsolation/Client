#pragma once

// The language of the game and the texts of the localize assets.

#include <cstdint>

struct dvar_s;

enum msgLocErrType_t : int32_t
{
    LOCMSG_SAFE = 0x0,
    LOCMSG_NOERR = 0x1, // a missing text gives null instead of the reference
};

// Reads the language of the installation and which languages have fast files.
void SEH_InitLanguage();

const char *SEH_GetLanguageName(int32_t language);
bool SEH_GetLanguageIndexForName(const char *name, int32_t *language);
// The language itself, or the next one that is installed.
int32_t SEH_GetInstalledLanguage(int32_t language);

// Null when there is no such text.
const char *SEH_StringEd_GetString(const char *reference);
// The reference itself when there is no such text. The result is good until the next call.
const char *SEH_SafeTranslateString(const char *reference);

// A message is one reference, or parts that begin with \x14 (a reference) or \x15 (plain text). Every part after the
// first takes the place of "&&1", "&&2" and so on in the parts before it, or goes to the end. \x16 before a part: its
// own "&&" are no places. The last ten results stay good.
const char *SEH_LocalizeTextMessage(const char *message, const char *messageType, msgLocErrType_t errType);

// One letter of a text in the code page of the language; Asian letters can have two bytes.
uint32_t SEH_DecodeLetter(uint8_t first, uint8_t second, int32_t *usedCount);

extern const dvar_s *loc_language;
extern const dvar_s *loc_forceEnglish;
extern const dvar_s *loc_translate;
extern const dvar_s *loc_warnings;
extern const dvar_s *loc_warningsAsErrors;
