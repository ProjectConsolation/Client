#pragma once

// What the client calls.

#include "qcommon/com_configstrings.h"
#include "ui_local.h"

namespace qos
{

// The configstrings with the names of the menus that a game script precached.
inline constexpr int32_t MAX_SCRIPT_MENUS = 32;

void UI_InitBootMenus();                                  // at program start, with only code_post_gfx_mp loaded
void UI_Init(int32_t localClientNum);
bool UI_Shutdown();
void UI_LoadIngameMenus(int32_t localClientNum);          // when a map starts, from CG_Init
void UI_LoadHudMenus(int32_t localClientNum);             // ui_mp/hud.txt into cgContext
void UI_LoadScriptMenus();                                // the menus of CS_SCRIPT_MENUS
MenuList *UI_LoadScriptMenu(const char *menuName);

int32_t UI_GetMenuScreen();
int32_t UI_GetMenuScreenForError();
bool UI_SetActiveMenu(int32_t localClientNum, int32_t menu);
int32_t UI_GetActiveMenu();
constexpr int32_t UI_NO_MENU = 0;         // UIMENU_NONE
constexpr int32_t UI_MAIN_MENU = 1;       // UIMENU_MAIN
constexpr int32_t UI_INGAME_MENU = 2;     // UIMENU_INGAME
constexpr int32_t UI_SCRIPT_MENU = 6;     // UIMENU_SCRIPT_POPUP
constexpr int32_t UI_SCOREBOARD_MENU = 7; // UIMENU_SCOREBOARD
inline bool UI_IsScoreboardOpen()
{
    return UI_GetActiveMenu() == UI_SCOREBOARD_MENU;
}
const char *UI_GetTopActiveMenuName();
void UI_CloseAllMenus();
void UI_CloseInGameMenu();
bool UI_Popup(int32_t localClientNum, const char *menuName);
void UI_ClosePopup(const char *menuName);
bool UI_Scaleform_HandlePopup(int32_t localClientNum, const char *menuName);
void UI_AcceptInvitePopup(int32_t localClientNum);
void UI_AddCommands(); // toggleMenu, openmenu, closemenu, uiscript, ...
void UI_ToggleMenu_f();
void UI_OpenMenu_f();
void UI_CloseMenu_f();
void UI_RunScript_f();
void CL_SelectStringTableEntryInDvar_f();

// Script menus of a server: "t <index> [no mouse]" opens, "u" closes, "K" closes the ingame menu.
bool UI_PopupScriptMenu(const char *menuName, bool noMouse);
void UI_ClosePopupScriptMenu(bool allowResponse);
void CG_OpenScriptMenu(int32_t localClientNum, int32_t menuIndex, bool noMouse);
void CG_CloseScriptMenu(int32_t localClientNum, bool allowResponse);
void CG_RetryScriptMenu(int32_t localClientNum); // each snapshot

bool UI_IsFullscreen();
bool UI_AnyMenuVisible();
bool UI_IsMenuOpenAndVisible(const char *menuName);
bool UI_GameCodeHasInputControl();
bool UI_CheckExecKey(int32_t key);
void UI_UpdateTime(int32_t realTime);
void UI_Refresh(int32_t localClientNum);
void UI_KeyEvent(int32_t localClientNum, int32_t key, bool down);
bool UI_MouseEvent(int32_t x, int32_t y); // in the window; false when the mouse is outside
bool UI_DrawMapLevelshot(int32_t localClientNum);
void UI_DrawConnectScreen(int32_t localClientNum);
void UI_SetMap(const char *mapName, const char *gameType);
void UI_SetMapFromDvars();

// What a movie asks the engine for (fscommand and external functions), 0x102E1370.
enum UiMovieEventType : int32_t
{
    SF_EVENT_SCRIPT = 1,
    SF_EVENT_SCRIPT_2 = 2, // the same
    SF_EVENT_CLOSE_MENU = 9,
    SF_EVENT_FEEDER_DATA = 10,
    SF_EVENT_GAMERCARD = 11,
    SF_EVENT_KICK = 12,
    SF_EVENT_PLAYLIST_RULES = 13,
    SF_EVENT_FEEDER_SELECTION = 18,
    SF_EVENT_GET_KEY_BINDING = 19,
    SF_EVENT_GET_BINDING_TEXT = 20,
};
struct UiMovieEvent
{
    UiMovieEventType type;
    int32_t localClientNum;
    const char *text = nullptr; // script, menu name or command
    void *movie = nullptr;
    float feeder = 0.0f;
    int32_t index = 0; // list entry, first row or key
    int32_t count = 0; // rows, 0 for all
    bool party = false; // the private party, not the lobby
    const char *binding = nullptr; // out: SF_EVENT_GET_KEY_BINDING
    char bindingText[256]{};       // out: SF_EVENT_GET_BINDING_TEXT
};
void UI_ScaleformHandleEvent(UiMovieEvent *event);

} // namespace qos
