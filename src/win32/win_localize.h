#pragma once

struct LocalizationData
{
    char* language;
    char* strings;
};

bool __cdecl Win_IsChineseLocalization();

int __cdecl Win_GetLocalizationLanguage();
bool __cdecl Win_InitLocalization(int *language);
char* __cdecl Win_LocalizeRef(const char* ref);

const char *Win_GetLanguageFolder(); // below zone\, by the installer's registry value
