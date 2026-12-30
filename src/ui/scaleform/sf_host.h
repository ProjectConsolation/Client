#pragma once

// What the movies need from the rest of the engine. SF_SetHost refuses a table with holes.

#include "ui/ui_public.h"

#include <cstdint>

namespace qos
{

struct SfHost
{
    void (*print)(int32_t channel, const char *text);
    void (*printWarning)(int32_t channel, const char *text);
    void (*error)(const char *text); // does not return
    int32_t (*milliseconds)();
    const char *(*gameFolder)();     // without a trailing slash
    int32_t (*languageIndex)();      // the GameLanguage registry value
    bool (*useConsolationMovies)();  // an option, off in the stock game: <game>\consolation\scaleform goes first

    // SEH_LocalizeTextMessage(message, "scaleform translator", 0): the text of the reference, or the reference itself.
    const char *(*localizeMessage)(const char *message);
    bool (*dvarIsString)(const char *name);
    const char *(*dvarText)(const char *name); // "" for an unknown dvar
    int32_t (*dvarEnumCount)(const char *name); // 0 for a dvar that is no enum
    const char *(*dvarEnumText)(const char *name, int32_t index);
    void (*setDvar)(const char *name, const char *value);

    void (*addCommandText)(const char *text);                     // Cbuf_AddText
    void (*registerCommand)(const char *name, void (*function)()); // Cmd_AddCommand
    int32_t (*commandArgCount)();
    const char *(*commandArg)(int32_t index);

    void (*handleEvent)(UiMovieEvent *event); // UI_ScaleformHandleEvent

    bool (*isSignedIn)();         // dword_115D6A10 > 0
    bool (*isOnline)();           // 0x10249FC0
    bool (*isSystemUiActive)();   // byte_11A76578
    bool (*isLobbyHost)();        // 0x1040E0D0
    bool (*isPartyHost)();        // 0x1040E080
    int32_t (*uploadBitsPerSecond)();                   // dword_115D7E70
    const char *(*playlistDescription)(int32_t playlist); // 0x102E2C90: null when there is none
    // The settings of configure_mp.csv for this computer (0x103F8930). False past the last one.
    bool (*recommendedSetting)(int32_t index, const char **dvarName, const char **value);
};
static_assert(sizeof(SfHost) % sizeof(void *) == 0);

} // namespace qos
