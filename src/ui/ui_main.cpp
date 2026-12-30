// Start and end, which menus are open when, uiScript commands, the connect screen, events of the movies.

#include "ui_public.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

// ---- Key catchers ----

// jb_mp_s: 0x10318540
static void SetUICatcher()
{
    uii.key.setCatchers((uii.key.getCatchers() & UI_KEYCATCH_CONSOLE) | UI_KEYCATCH_UI);
}

static void RemoveUICatcher()
{
    uii.key.setCatchers(uii.key.getCatchers() & ~UI_KEYCATCH_UI);
    uii.key.allowQuickMessageInput(false);
}

static bool HasUICatcher()
{
    return (uii.key.getCatchers() & UI_KEYCATCH_UI) != 0;
}

// jb_mp_s: 0x102CCF00
static void SetSystemCursorPos(float x, float y)
{
    uiContext.cursorX = x;
    uiContext.cursorY = y;
    uii.key.setMousePosition((int32_t)(x * scrPlaceFull.scaleVirtualToFull[0] + 0.5f),
        (int32_t)(y * scrPlaceFull.scaleVirtualToFull[1] + 0.5f));
}

// ---- Start and end ----

static void AddMenuFile(UiContext *dc, const char *name)
{
    UI_AddMenuList(dc, DB_FindXAsset<MenuList>(ASSET_TYPE_MENULIST, name));
}

static void ResetContext(int32_t localClientNum)
{
    UiContext *dc = &uiContext;
    dc->localClientNum = localClientNum;
    dc->menuCount = 0;
    dc->openMenuCount = 0;
    dc->unknown_880 = 0;
    // The old items are gone with their zone.
    ui.waitingForKey = false;
    ui.bindItem = nullptr;
    ui.editingField = false;
    ui.editItem = nullptr;
    ui.itemCapture = nullptr;
    ui.captureFunc = nullptr;
    ui.captureItem = nullptr;
}

// jb_mp_s: 0x102DD600, and in Com_Init (0x103F9900). The screen that stands while common_mp and ui_mp load.
void UI_InitBootMenus()
{
    ResetContext(0);
    ui.showEsrbWarning = true;
    UI_RegisterDvars();
    AddMenuFile(&uiContext, "ui_mp/code.txt");
    UI_AssetCache();
    UI_SetActiveMenu(0, UIMENU_EXESWITCH);
}

// jb_mp_s: 0x102DD390 (UI_Init), 0x10300580 (CL_InitUI)
void UI_Init(int32_t localClientNum)
{
    ui.initialized = true;
    UiContext *dc = &uiContext;
    ui.ingameMenusLoaded[localClientNum] = false;
    UI_RegisterDvars();
    ui.allowScriptMenuResponse = true;
    ResetContext(localClientNum);
    uii.render.displaySize(&dc->screenWidth, &dc->screenHeight, &dc->screenAspect);
    dc->bias = 480 * dc->screenWidth <= 640 * dc->screenHeight
        ? 0.0f
        : (float)(((double)dc->screenWidth - dc->screenHeight * 1.333333373069763) * 0.5);

    UI_LoadGameTypes();
    UI_UpdateArenas();
    AddMenuFile(dc, "ui_mp/code.txt");
    // While a map loads, the zone with the menus of the front end is not there.
    if (!ui.currentMap[0])
    {
        AddMenuFile(dc, "ui_mp/menus_sf.txt");
        if (!localClientNum)
            uii.movie.start(localClientNum);
    }
    UI_AssetCache();
    Menus_CloseAll(dc);
    UI_InitServerSort();
    uii.dvar.set("ui_mousePitch", UI_DvarFloat("m_pitch") < 0.0f ? "1" : "0");
    ui.showEsrbWarning = false;
}

// jb_mp_s: 0x103004E0
bool UI_Shutdown()
{
    if (!ui.initialized)
        return false;
    RemoveUICatcher();
    Menus_CloseAll(&uiContext);
    uiAssets.whiteMaterial = nullptr;
    UILocalVar_Shutdown(&uiContext.localVars);
    uii.movie.stop();
    ui.initialized = false;
    return true;
}

// jb_mp_s: in CG_Init, 0x102C2180. Once for each UI_Init.
void UI_LoadIngameMenus(int32_t localClientNum)
{
    if (ui.ingameMenusLoaded[localClientNum])
        return;
    ui.ingameMenusLoaded[localClientNum] = true;
    AddMenuFile(&uiContext, "ui_mp/ingame.txt");
}

// jb_mp_s: 0x102BCA70. CG_Init clears the context first.
void UI_LoadHudMenus(int32_t localClientNum)
{
    UILocalVar_Shutdown(&cgContext.localVars);
    memset(&cgContext, 0, sizeof(cgContext));
    cgContext.localClientNum = localClientNum;
    AddMenuFile(&cgContext, "ui_mp/hud.txt");
}

// jb_mp_s: 0x102E15A0
MenuList *UI_LoadScriptMenu(const char *menuName)
{
    char fileName[256];
    snprintf(fileName, sizeof(fileName), "ui_mp/scriptmenus/%s.menu", menuName);
    return DB_FindXAsset<MenuList>(ASSET_TYPE_MENULIST, fileName);
}

// jb_mp_s: in 0x1028D230
void UI_LoadScriptMenus()
{
    for (int32_t i = 0; i < MAX_SCRIPT_MENUS; ++i)
    {
        const char *name = uii.client.configString(CS_SCRIPT_MENUS + i);
        if (!*name)
            continue;
        if (MenuList *list = UI_LoadScriptMenu(name))
            UI_AddMenuList(&uiContext, list);
        else
            UI_Error(UI_ERR_DROP, "\x15" "Could not load script menu file '%s'\n", name);
    }
}

// ---- Screens ----

// jb_mp_s: 0x102CC800. The screen for the state the client is in, -1 for none.
static int32_t FindMenuScreen()
{
    if (uii.party.inLobby())
        return uii.party.isPrivateMatch() ? UIMENU_PRIVATELOBBY : UIMENU_GAMELOBBY;
    if (uii.party.inPrivateParty())
        return UIMENU_PARTY;
    if (uii.party.isStartingOnline())
        return UIMENU_MAIN;
    return UI_DvarBool("systemlink") ? UIMENU_MAIN : -1;
}

// In Com_Init (0x103F93C0)
int32_t UI_GetMenuScreen()
{
    const int32_t screen = FindMenuScreen();
    return screen < 0 ? UIMENU_MAIN : screen;
}

// In Com_ErrorCleanup (0x103F8C30)
int32_t UI_GetMenuScreenForError()
{
    const int32_t screen = FindMenuScreen();
    return screen < 0 ? UIMENU_NONE : screen;
}

// jb_mp_s: 0x102DC580. The error of the last game is shown by the movie of the screen.
static void GotoScreenWithError(const char *screen)
{
    char message[1024];
    UI_StringCopy(message, uii.dvar.getString("com_errorMessage"), sizeof(message));
    const char *title = nullptr;
    const char *text = nullptr;
    if (message[0] && !UI_StringEqual(message, ";") && UI_StringCompareN(message, "microsoft", 9))
    {
        title = "@MPUI_ERROR_TITLE";
        if (UI_DvarBool("restartingMainUI"))
        {
            uii.dvar.set("restartingMainUI", "0");
            title = "@MPUI_WINLIVE_OFFLINE_SIGNIN_WARNING_TITLE";
        }
        text = message;
    }
    uii.movie.gotoScreen(screen, title, text);
    uii.dvar.set("com_errorMessage", "");
}

static void OpenErrorPopup()
{
    const char *message = uii.dvar.getString("com_errorMessage");
    if (*message && !UI_StringEqual(message, ";"))
        Menus_OpenByName(&uiContext, "error_popmenu");
}

static void ExecuteNow(int32_t localClientNum, const char *text)
{
    uii.sys.executeNow(localClientNum, uii.client.controllerIndex(localClientNum), text);
}

static void FadeSoundIn()
{
    uii.sound.fadeAll(1.0f, 1000);
}

// The three online screens: settings, party, menu.
static void EnterOnlineScreen(int32_t localClientNum, int32_t menu, const char *settings, const char *screen)
{
    const bool privateMatch = UI_DvarBool("xblive_privatematch");
    SetUICatcher();
    ExecuteNow(localClientNum, "nosplitscreen\n");
    FadeSoundIn();
    ExecuteNow(localClientNum, settings);
    if (menu == UIMENU_GAMELOBBY || menu == UIMENU_PRIVATELOBBY)
        uii.dvar.set("xblive_privatematch", privateMatch ? "1" : "0"); // the config changes it
    if (menu != UIMENU_ONLINE)
        uii.party.enterScreen(uii.client.controllerIndex(localClientNum), menu);
    Menus_OpenByName(&uiContext, "main");
    GotoScreenWithError(screen);
}

// jb_mp_s: 0x102DFD20
bool UI_SetActiveMenu(int32_t localClientNum, int32_t menu)
{
    static const char onlineSettings[] =
        "set systemlink 0; set splitscreen 0; set onlinegame 1; exec default_xboxlive.cfg";
    UiContext *dc = &uiContext;
    if (dc->menuCount <= 0)
        return false;
    ui.currentMenuType = menu;
    switch (menu)
    {
    case UIMENU_NONE:
        RemoveUICatcher();
        uii.dvar.set("cl_paused", "0");
        Menus_CloseAll(dc);
        return true;
    case UIMENU_MAIN:
        SetUICatcher();
        Menus_OpenByName(dc, "main");
        GotoScreenWithError("mpmainmenu");
        ExecuteNow(localClientNum, "splitscreencontrols\n");
        FadeSoundIn();
        return true;
    case UIMENU_INGAME:
        SetUICatcher();
        Menus_CloseAll(dc);
        if (!Menus_OpenByName(dc, uii.client.scriptMainMenu()))
            Menus_OpenByName(dc, "main");
        return true;
    case UIMENU_PREGAME:
        SetUICatcher();
        Menus_CloseAll(dc);
        Menus_OpenByName(dc, "pregame_loaderror_mp");
        return true;
    case UIMENU_WM_QUICKMESSAGE:
        SetSystemCursorPos(639.0f, 479.0f);
        SetUICatcher();
        uii.key.allowQuickMessageInput(true);
        Menus_CloseAll(dc);
        Menus_OpenByName(dc, "quickmessage");
        return true;
    case UIMENU_SCOREBOARD: // takes no keys: it does not set the catcher
        Menus_CloseAll(dc);
        Menus_OpenByName(dc, "scoreboard");
        OpenErrorPopup();
        return true;
    case UIMENU_SPLITSCREENGAMESETUP:
        SetUICatcher();
        Menus_OpenByName(dc, "main");
        if (menuDef_t *mainMenu = Menus_FindByName(dc, "main")) // 0x102D1970
        {
            itemDef_s *item = Menu_FindItemByName(mainMenu, "splitscreen");
            if (!item)
                UI_Printf(UI_CHANNEL_UI, "setFocusToItem: could not find widget named '%s' in menu '%s'\n",
                    "splitscreen", "main");
            else if (!Item_SetFocus(dc, item, item->window.rect.x, item->window.rect.y))
                UI_PrintError("setFocus: error focusing widget '%s' (widget was found but could not accept focus)\n",
                    "splitscreen");
        }
        else
        {
            UI_Printf(UI_CHANNEL_UI, "setFocusToItem: could not find menu named '%s'\n", "main");
        }
        Menus_OpenByName(dc, "menu_gamesetup_splitscreen");
        OpenErrorPopup();
        if (UI_DvarBool("splitscreen"))
            uii.party.enterScreen(uii.client.controllerIndex(0), menu);
        FadeSoundIn();
        return true;
    case UIMENU_SYSTEMLINKJOINGAME:
        SetUICatcher();
        Menus_OpenByName(dc, "main");
        GotoScreenWithError("mpsysjoin");
        ExecuteNow(localClientNum, "nosplitscreen\n");
        FadeSoundIn();
        return true;
    case UIMENU_PARTY:
        EnterOnlineScreen(localClientNum, menu, onlineSettings, "mpxblivemain");
        return true;
    case UIMENU_GAMELOBBY:
        EnterOnlineScreen(localClientNum, menu, onlineSettings, "mpxblobbymatch");
        return true;
    case UIMENU_PRIVATELOBBY:
        EnterOnlineScreen(localClientNum, menu, "set systemlink 0; set splitscreen 0; set onlinegame 1",
            "mpxblobbyprivatematch");
        return true;
    case UIMENU_ONLINE:
        EnterOnlineScreen(localClientNum, menu, onlineSettings, "mpxblivemain");
        return true;
    case UIMENU_WEAPONCAROUSEL:
        SetUICatcher();
        Menus_CloseAll(dc);
        Menus_OpenByName(dc, "weaponCar");
        return true;
    case UIMENU_EXESWITCH:
        Menus_CloseAll(dc);
        Menus_OpenByName(dc, "exeswitch");
        if (ui.showEsrbWarning && !UI_DvarBool("notESRBRatings"))
            Menus_ShowByName(dc, "esrb_warning");
        return true;
    default:
        return false;
    }
}

// jb_mp_s: 0x102D9540
int32_t UI_GetActiveMenu()
{
    return ui.currentMenuType;
}

const char *UI_GetTopActiveMenuName()
{
    const menuDef_t *menu = Menu_GetFocused(&uiContext);
    return menu ? menu->window.name : nullptr;
}

// jb_mp_s: 0x102E04A0
void UI_CloseAllMenus()
{
    Menus_CloseAll(&uiContext);
    UI_SetActiveMenu(uiContext.localClientNum, UIMENU_NONE);
}

// Closes the open menus of the game, but not when one of them covers the screen (0x102DA430).
static void CloseMenusUnlessFullScreen()
{
    if (uiContext.menuCount <= 0)
        return;
    if (Menu_GetFocused(&uiContext))
    {
        if (!Menus_AnyFullScreenVisible(&uiContext))
            Menus_CloseAll(&uiContext);
    }
    else if (HasUICatcher())
    {
        RemoveUICatcher();
    }
}

// jb_mp_s: 0x102DA7D0
void UI_CloseInGameMenu()
{
    if (!Menus_AnyFullScreenVisible(&uiContext) && ui.currentMenuType == UIMENU_INGAME)
        CloseMenusUnlessFullScreen();
}

// jb_mp_s: 0x102DA810. The popups that the movies show themselves.
bool UI_Scaleform_HandlePopup(int32_t, const char *menuName)
{
    if (UI_StringEqual(menuName, "popup_gettingdata"))
        return true;
    if (UI_StringEqual(menuName, "popup_reconnectingtoparty"))
    {
        uii.movie.reconnecting();
        return true;
    }
    const bool partyEnded = UI_StringEqual(menuName, "menu_xboxlive_partyended");
    if (partyEnded || UI_StringEqual(menuName, "menu_xboxlive_lobbyended"))
    {
        const char *reason = uii.dvar.getString("partyend_reason");
        uii.movie.gotoScreen(partyEnded ? "mpmainmenu" : "mpxblivemain", "@MPUI_NOTICE_TITLE",
            *reason ? reason : "@XBOXLIVE_PARTYENDED");
        return true;
    }
    if (UI_StringEqual(menuName, "acceptinvite_warning"))
    {
        uii.movie.gotoScreen("popup:mpacceptinvitewarn", nullptr, nullptr);
        return true;
    }
    return false;
}

// jb_mp_s: 0x102E14E0
bool UI_Popup(int32_t localClientNum, const char *menuName)
{
    return UI_Scaleform_HandlePopup(localClientNum, menuName) || Menus_OpenByName(&uiContext, menuName);
}

// jb_mp_s: 0x102DA320
void UI_ClosePopup(const char *menuName)
{
    if (UI_StringEqual(menuName, "popup_gettingdata") || UI_StringEqual(menuName, "popup_reconnectingtoparty"))
        uii.movie.gettingDataClosed();
    else
        Menus_CloseByName(&uiContext, menuName);
}

// jb_mp_s: 0x102E1510
void UI_AcceptInvitePopup(int32_t localClientNum)
{
    SetUICatcher();
    UI_Popup(localClientNum, "acceptinvite_warning");
}

// ---- Script menus ----

struct PendingScriptMenu
{
    char name[64];
    int32_t index;
    bool noMouse;
};
static PendingScriptMenu g_pendingScriptMenu[1];

// jb_mp_s: 0x102DA380. False: another menu is in the way.
bool UI_PopupScriptMenu(const char *menuName, bool noMouse)
{
    const menuDef_t *focused = Menu_GetFocused(&uiContext);
    if (focused && ui.currentMenuType != UIMENU_SCRIPT_POPUP)
        return false;
    if (focused && UI_StringEqual(focused->window.name, menuName))
        return true;
    ui.currentMenuType = UIMENU_SCRIPT_POPUP;
    if (!noMouse)
        SetSystemCursorPos(639.0f, 479.0f);
    SetUICatcher();
    Menus_CloseAll(&uiContext);
    Menus_OpenByName(&uiContext, menuName);
    return true;
}

// jb_mp_s: in 0x1028B160. onClose scripts answer the server only when allowResponse is set.
void UI_ClosePopupScriptMenu(bool allowResponse)
{
    if (ui.currentMenuType != UIMENU_SCRIPT_POPUP)
        return;
    ui.allowScriptMenuResponse = allowResponse;
    CloseMenusUnlessFullScreen();
    ui.allowScriptMenuResponse = true;
}

// jb_mp_s: 0x1028B6C0. A menu that cannot open yet waits; only one can wait.
void CG_OpenScriptMenu(int32_t localClientNum, int32_t menuIndex, bool noMouse)
{
    if (menuIndex < 0 || menuIndex >= MAX_SCRIPT_MENUS)
    {
        UI_Printf(UI_CHANNEL_CLIENT, "Server tried to open a bad script menu index: %i\n", menuIndex);
        uii.sys.addCommand(localClientNum, va_ui("cmd mr %i bad\n", menuIndex));
        return;
    }
    const char *name = uii.client.configString(CS_SCRIPT_MENUS + menuIndex);
    if (!*name)
    {
        UI_Printf(UI_CHANNEL_CLIENT, "Server tried to open a non-loaded script menu index: %i\n", menuIndex);
        uii.sys.addCommand(localClientNum, va_ui("cmd mr %i bad\n", menuIndex));
        return;
    }
    if (UI_PopupScriptMenu(name, noMouse))
        return;
    PendingScriptMenu *pending = &g_pendingScriptMenu[localClientNum];
    if (pending->name[0])
    {
        if (UI_StringEqual(name, pending->name))
            return;
        uii.sys.addCommand(localClientNum, va_ui("cmd mr %i noop\n", pending->index));
    }
    UI_StringCopy(pending->name, name, sizeof(pending->name));
    pending->index = menuIndex;
    pending->noMouse = noMouse;
}

// jb_mp_s: 0x1028B160
void CG_CloseScriptMenu(int32_t localClientNum, bool allowResponse)
{
    UI_ClosePopupScriptMenu(allowResponse);
    g_pendingScriptMenu[localClientNum].name[0] = 0;
}

// jb_mp_s: in CG_SetNextSnap, 0x1044AB20
void CG_RetryScriptMenu(int32_t localClientNum)
{
    PendingScriptMenu *pending = &g_pendingScriptMenu[localClientNum];
    if (pending->name[0] && UI_PopupScriptMenu(pending->name, pending->noMouse))
        pending->name[0] = 0;
}

// ---- Questions of the client ----

// jb_mp_s: 0x102D9760
bool UI_IsFullscreen()
{
    return Menus_AnyFullScreenVisible(&uiContext);
}

// jb_mp_s: 0x102D9510
bool UI_AnyMenuVisible()
{
    return uiContext.openMenuCount != 0;
}

// jb_mp_s: 0x102DA960
bool UI_IsMenuOpenAndVisible(const char *menuName)
{
    menuDef_t *menu = Menus_FindByName(&uiContext, menuName);
    return menu && Menus_MenuIsInStack(&uiContext, menu) && Menu_IsVisible(&uiContext, menu);
}

// jb_mp_s: 0x102DA010
bool UI_GameCodeHasInputControl()
{
    return UI_DvarBool("cl_bypassMouseInput") || ui.currentMenuType == UIMENU_SCOREBOARD;
}

// jb_mp_s: 0x102D9A80. True when the menus want this key even while the game has the input.
bool UI_CheckExecKey(int32_t key)
{
    const menuDef_t *menu = Menu_GetFocused(&uiContext);
    if (ui.editingField)
        return true;
    if (key > 256 || !menu)
        return false;
    for (const ItemKeyHandler *handler = menu->onKey; handler; handler = handler->next)
        if (handler->key == key)
            return true;
    return false;
}

// ---- Each frame ----

// jb_mp_s: 0x102D9660
void UI_UpdateTime(int32_t realTime)
{
    static int32_t previousTimes[4];
    static int32_t index;
    uiContext.frameTime = realTime - uiContext.realTime;
    uiContext.realTime = realTime;
    previousTimes[index++ % 4] = uiContext.frameTime;
    if (index <= 4)
        return;
    int32_t total = previousTimes[0] + previousTimes[1] + previousTimes[2] + previousTimes[3];
    if (!total)
        total = 1;
    uiContext.FPS = (float)(4000 / total);
}

// jb_mp_s: 0x102DFB60. The cinematic before it and the keyboard for clan names after it belong to others.
void UI_Refresh(int32_t localClientNum)
{
    UiContext *dc = &uiContext;
    if (dc->menuCount > 0)
    {
        Menu_PaintAll(dc);
        UI_DoServerRefresh(dc);
        if (dc->isCursorVisible && !UI_GameCodeHasInputControl())
        {
            const float w = scrPlaceFull.scaleVirtualToReal[0] * 32.0f / scrPlaceFull.scaleVirtualToFull[0];
            const float h = scrPlaceFull.scaleVirtualToReal[1] * 32.0f / scrPlaceFull.scaleVirtualToFull[1];
            UI_DrawHandlePic(&scrPlaceView[localClientNum], dc->cursorX - w * 0.5f, dc->cursorY - h * 0.5f, w, h,
                ALIGN_FULLSCREEN, ALIGN_FULLSCREEN, nullptr, uiAssets.cursor);
        }
    }
    if (!Menu_GetFocused(dc) && HasUICatcher())
        RemoveUICatcher();
}

// jb_mp_s: 0x102DF6F0
void UI_KeyEvent(int32_t localClientNum, int32_t key, bool down)
{
    static bool keepKeys; // the game code had the input, so its keys stay down
    UiContext *dc = &uiContext;
    if (!dc->menuCount)
        return;
    if (menuDef_t *menu = Menu_GetFocused(dc))
    {
        if (UI_GameCodeHasInputControl())
            keepKeys = true;
        constexpr int32_t escape = 27;
        if (key == escape && down && !Menus_AnyFullScreenVisible(dc) && !menu->onESC)
            Menus_CloseAll(dc);
        if (HasUICatcher())
            Menu_HandleKey(dc, menu, key, down);
        if (Menu_GetFocused(dc))
            return;
    }
    if (!HasUICatcher())
        return;
    RemoveUICatcher();
    if (!keepKeys)
        uii.key.clearStates(localClientNum);
    keepKeys = false;
    uii.dvar.set("cl_paused", "0");
}

// jb_mp_s: 0x102DF450
bool UI_MouseEvent(int32_t x, int32_t y)
{
    UiContext *dc = &uiContext;
    dc->lastCursorX = dc->cursorX;
    dc->lastCursorY = dc->cursorY;
    dc->cursorX = (float)x / scrPlaceFull.scaleVirtualToFull[0];
    dc->cursorY = (float)y / scrPlaceFull.scaleVirtualToFull[1];
    dc->isCursorVisible = dc->cursorX >= 0.0f && dc->cursorX <= 640.0f && dc->cursorY >= 0.0f && dc->cursorY <= 480.0f;
    uii.key.showCursor(!dc->isCursorVisible);
    if (dc->isCursorVisible && dc->menuCount > 0)
        Display_MouseMove(dc);
    return dc->isCursorVisible != 0;
}

// ---- Connecting ----

// jb_mp_s: 0x102DFA30. The menu "connect" while a map loads, without a map a black picture.
bool UI_DrawMapLevelshot(int32_t localClientNum)
{
    UiContext *dc = &uiContext;
    if (ui.currentMap[0])
    {
        if (menuDef_t *menu = DB_FindXAsset<menuDef_t>(ASSET_TYPE_MENU, "connect"))
        {
            if (!Menus_MenuIsInStack(dc, menu))
                Menus_Open(dc, menu, true);
            dc->blurRadiusOut = 0.0f;
            menu->window.dynamicFlags[localClientNum] = WINDOW_FORCED_VISIBLE | WINDOW_VISIBLE;
            return Menu_Paint(dc, menu);
        }
    }
    static const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    if (uiAssets.whiteMaterial)
        UI_DrawStretchPic(&scrPlaceView[localClientNum], 0.0f, 0.0f, 640.0f, 480.0f, ALIGN_SUBSCREEN,
            ALIGN_SUBSCREEN, 0.0f, 0.0f, 0.0f, 0.0f, black, uiAssets.whiteMaterial);
    return uiAssets.whiteMaterial != nullptr;
}

// jb_mp_s: 0x102DA490
static void DrawTextWithDots(const char *text, Font_s *font, float x, float y, float scale)
{
    static const char *const dots[4] = { "   ", ".  ", ".. ", "..." };
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    const int32_t halfWidth = UI_TextWidth(text, 0, font, scale) / 2;
    UI_DrawText(&scrPlaceFull, va_ui("%s%s", text, dots[(uii.sys.milliseconds() / 500) & 3]), INT32_MAX, font,
        x - (float)halfWidth, y, ALIGN_SUBSCREEN, ALIGN_SUBSCREEN, scale, white, UI_TEXTSTYLE_SHADOWEDMORE);
}

// Lines of 41 to 59 characters, centred, 22 below each other.
static void DrawConnectMessage(const char *message, Font_s *font)
{
    static const float yellow[4] = { 1.0f, 1.0f, 0.0f, 1.0f };
    const char *text = UI_SafeTranslateString(message);
    const int32_t length = (int32_t)strlen(text);
    char line[60];
    int32_t lineLength = 0;
    float y = 299.0f;
    bool wantsBreak = false;
    for (int32_t i = 0; i < length; ++i)
    {
        line[lineLength] = text[i];
        if (lineLength > 40 && i > 0)
            wantsBreak = true;
        if (lineLength >= 58 || i == length - 1 || (wantsBreak && text[i] == ' '))
        {
            line[lineLength + 1] = 0;
            const int32_t halfWidth = UI_TextWidth(line, 0, font, 0.5f) / 2;
            UI_DrawText(&scrPlaceFull, line, INT32_MAX, font, 320.0f - (float)halfWidth, y, ALIGN_SUBSCREEN,
                ALIGN_SUBSCREEN, 0.5f, yellow, UI_TEXTSTYLE_SHADOWEDMORE);
            wantsBreak = false;
            y += 22.0f;
            lineLength = 0;
        }
        else
        {
            ++lineLength;
        }
    }
}

// jb_mp_s: 0x102E0500. CG_DrawInformation (0x1044F670) comes before it; it draws the level picture.
void UI_DrawConnectScreen(int32_t)
{
    int32_t state = 0;
    int32_t packetCount = 0;
    const char *serverName = "";
    const char *message = "";
    uii.client.connectionInfo(&state, &packetCount, &serverName, &message);
    Font_s *font = UI_GetFontHandle(0, 0.5f);
    if (state < 5 && *message)
        DrawConnectMessage(message, font);

    // A local game says nothing until the map is loaded.
    if (UI_StringEqual(serverName, "localhost") && uii.render.loadedFraction() != 1.0f)
        return;
    const char *text = nullptr;
    switch (state)
    {
    case 3:
        text = UI_ReplaceConversionInt(UI_SafeTranslateString("EXE_AWAITINGCONNECTION"), packetCount);
        break;
    case 4:
        text = UI_ReplaceConversionInt(UI_SafeTranslateString("EXE_AWAITINGCHALLENGE"), packetCount);
        break;
    case 5:
        text = UI_SafeTranslateString("EXE_AWAITINGGAMESTATE");
        break;
    case 6:
        text = UI_SafeTranslateString("EXE_UPLOADINGSTATS");
        break;
    case 7:
    case 8:
    case 9:
        text = UI_SafeTranslateString("EXE_AWAITINGHOST");
        break;
    default:
        break;
    }
    if (text)
        DrawTextWithDots(text, font, 320.0f, 360.0f, 0.5f);
}

// jb_mp_s: 0x102DCC10
void UI_SetMap(const char *mapName, const char *gameType)
{
    if (!uii.dvar.set)
        return;
    // The arguments can be the texts of the dvars that are set here.
    char map[64];
    char type[64];
    UI_StringCopy(map, mapName, sizeof(map));
    UI_StringCopy(type, gameType, sizeof(type));
    UI_StringCopy(ui.currentMap, map, sizeof(ui.currentMap));
    UI_StringCopy(ui.currentGametype, type, sizeof(ui.currentGametype));
    uii.dvar.set("ui_mapname", map);
    uii.dvar.set("ui_mapname_text", UI_GetMapDisplayName(map));
    uii.dvar.set("ui_gametype", type);
    uii.dvar.set("ui_gametype_text", UI_SafeTranslateString(UI_GetGameTypeDisplayName(type)));
}

// jb_mp_s: 0x102DDA10
void UI_SetMapFromDvars()
{
    char type[64];
    UI_StringCopy(type, uii.dvar.getString("g_gametype"), sizeof(type));
    UI_SetMap(uii.dvar.getString("mapname"), type);
}

// ---- uiScript ----

// jb_mp_s: 0x102DCB00
static void UI_VerifyLanguage()
{
    const int32_t current = UI_DvarInt("loc_language");
    const int32_t selected = UI_DvarInt("ui_language");
    const int32_t installed = uii.sys.installedLanguage(selected);
    if (installed != selected)
        UI_DvarSetInt("ui_language", installed);
    uii.dvar.set("ui_languagechanged", selected != current ? "1" : "0");
}

// jb_mp_s: 0x102DABB0, 0x102DAB60, 0x102DB440, 0x102DB4A0. <dvar> <value> <menu>
static void OpenOrCloseMenuOnDvar(const char **args, const char *command, bool open, bool whenEqual)
{
    char dvarName[128];
    char testValue[256];
    char menuName[128];
    if (!String_Parse(args, dvarName, sizeof(dvarName)))
    {
        UI_Printf(UI_CHANNEL_UI, "%s: invalid dvar name.\n", command);
        return;
    }
    if (!String_Parse(args, testValue, sizeof(testValue)))
    {
        UI_Printf(UI_CHANNEL_UI, "%s: invalid test value.\n", command);
        return;
    }
    if (!String_Parse(args, menuName, sizeof(menuName)))
    {
        UI_Printf(UI_CHANNEL_UI, "%s: invalid menu name.\n", command);
        return;
    }
    if (!uii.dvar.exists(dvarName))
    {
        UI_Printf(UI_CHANNEL_UI, "%s: cannot find dvar %s\n", command, dvarName);
        return;
    }
    if (UI_StringEqual(testValue, uii.dvar.getString(dvarName)) != whenEqual)
        return;
    if (open)
        Menus_OpenByName(&uiContext, menuName);
    else
        Menus_CloseByName(&uiContext, menuName);
}

struct MenuScriptCommand
{
    const char *name;
    void (*run)(int32_t localClientNum, const char **args);
};

// In the order of the DLL's tests.
static const MenuScriptCommand g_menuScripts[] = {
    { "StartServer",
        [](int32_t client, const char **) {
            uii.dvar.set("cg_thirdPerson", "0");
            uii.dvar.set("g_gametype", uii.dvar.getString("ui_gametype"));
            uii.sys.addCommand(client, va_ui("wait ; wait ; map %s\n", uii.dvar.getString("ui_mapname")));
        } },
    { "clearError",
        [](int32_t, const char **) {
            uii.dvar.set("com_errorMessage", "");
            uii.dvar.set("com_isNotice", "0");
            if (uii.client.connectionState() > 0)
                RemoveUICatcher();
        } },
    { "RefreshServers",
        [](int32_t client, const char **) {
            UI_StartServerRefresh(client, true);
            UI_BuildServerDisplayList(&uiContext, 1);
        } },
    { "RefreshFilter",
        [](int32_t client, const char **) {
            UI_StartServerRefresh(client, false);
            UI_BuildServerDisplayList(&uiContext, 1);
        } },
    { "addPlayerProfiles", [](int32_t, const char **) { PlayerProfile_AddAll(); } },
    { "sortPlayerProfiles", [](int32_t, const char **) { PlayerProfile_ToggleSort(); } },
    { "selectActivePlayerProfile", [](int32_t, const char **) { PlayerProfile_SelectActive(); } },
    { "createPlayerProfile", [](int32_t, const char **) { PlayerProfile_Create(); } },
    { "deletePlayerProfile", [](int32_t, const char **) { PlayerProfile_Delete(); } },
    { "loadPlayerProfile", [](int32_t client, const char **) { PlayerProfile_Load(client); } },
    { "UpdateFilter",
        [](int32_t client, const char **) {
            if (!UI_DvarInt("ui_netSource"))
                UI_StartServerRefresh(client, true);
            UI_BuildServerDisplayList(&uiContext, 1);
            UI_FeederSelection(client, 2.0f, 0);
        } },
    { "JoinServer", [](int32_t client, const char **) { UI_RunServerScript_Join(client); } },
    { "Quit", [](int32_t client, const char **) { ExecuteNow(client, "quit"); } },
    { "Controls",
        [](int32_t, const char **) {
            uii.dvar.set("cl_paused", "1");
            SetUICatcher();
            Menus_CloseAll(&uiContext);
            Menus_OpenByName(&uiContext, "setup_menu2");
        } },
    { "Leave",
        [](int32_t client, const char **) {
            uii.sys.addCommand(client, "disconnect\n");
            SetUICatcher();
            Menus_CloseAll(&uiContext);
            Menus_OpenByName(&uiContext, "main");
            uii.movie.gotoScreen("mpxblivemain", nullptr, nullptr);
        } },
    { "ServerSort",
        [](int32_t, const char **args) {
            int32_t column;
            if (Int_Parse(args, &column))
                UI_SortServers(column);
        } },
    { "closeingame",
        [](int32_t client, const char **) {
            RemoveUICatcher();
            uii.key.clearStates(client);
            uii.dvar.set("cl_paused", "0");
            Menus_CloseAll(&uiContext);
        } },
    { "voteKick", [](int32_t client, const char **) { UI_RunServerScript_Vote(client, "kick"); } },
    { "voteTempBan", [](int32_t client, const char **) { UI_RunServerScript_Vote(client, "tempBanUser"); } },
    { "update", [](int32_t, const char **) {} }, // does nothing in the DLL
    { "startSingleplayer",
        [](int32_t client, const char **) { uii.sys.addCommand(client, "startSingleplayer\n"); } },
    { "getLanguage",
        [](int32_t, const char **) {
            UI_DvarSetInt("ui_language", UI_DvarInt("loc_language"));
            UI_VerifyLanguage();
        } },
    { "verifyLanguage", [](int32_t, const char **) { UI_VerifyLanguage(); } },
    { "updateLanguage",
        [](int32_t client, const char **) {
            UI_DvarSetInt("loc_language", UI_DvarInt("ui_language"));
            UI_VerifyLanguage();
            uii.sys.addCommand(client, "vid_restart\n");
        } },
    { "openMenuOnDvar",
        [](int32_t, const char **args) { OpenOrCloseMenuOnDvar(args, "openMenuOnDvar", true, true); } },
    { "openMenuOnDvarNot",
        [](int32_t, const char **args) { OpenOrCloseMenuOnDvar(args, "openMenuOnDvarNot", true, false); } },
    { "closeMenuOnDvar",
        [](int32_t, const char **args) { OpenOrCloseMenuOnDvar(args, "closeMenuOnDvar", false, true); } },
    { "closeMenuOnDvarNot",
        [](int32_t, const char **args) { OpenOrCloseMenuOnDvar(args, "closeMenuOnDvarNot", false, false); } },
    { "clearLoadErrorsSummary", [](int32_t, const char **) { Menus_CloseAll(&uiContext); } },
    { "RefreshLeaderboards", [](int32_t, const char **) { uii.party.refreshLeaderboards(); } },
    { "ViewGamerCard", [](int32_t, const char **) { uii.party.viewGamerCard(); } },
};

// jb_mp_s: 0x102E08C0
void UI_RunMenuScript(int32_t localClientNum, const char **args, const char *script)
{
    char name[1024];
    if (!String_Parse(args, name, sizeof(name)))
        return;
    for (const MenuScriptCommand &command : g_menuScripts)
    {
        if (UI_StringEqual(name, command.name))
        {
            command.run(localClientNum, args);
            return;
        }
    }
    UI_Printf(UI_CHANNEL_UI, "unknown UI script %s in block:\n%s\n", name, script);
    UI_Report(UI_REPORT_COMMAND, "uiScript %s", name);
}

// ---- Console commands ----

// jb_mp_s: 0x103F4980. All arguments from the first on.
static void JoinArguments(char *out, size_t size)
{
    out[0] = 0;
    for (int32_t i = 1; i < uii.sys.commandArgCount(); ++i)
    {
        if (i > 1)
            UI_StringAppend(out, size, " ");
        UI_StringAppend(out, size, uii.sys.commandArg(i));
    }
}

// The menu of the match, for a gamepad. jb_mp_s: 0x1031E3E0
void UI_ToggleMenu_f()
{
    constexpr int32_t KEYCATCH_UI = 0x10;
    if (uii.client.connectionState() != 10)
        return;
    const int32_t catchers = uii.key.getCatchers();
    if (catchers & KEYCATCH_UI && ui.currentMenuType == UIMENU_INGAME)
        UI_SetActiveMenu(0, UIMENU_NONE);
    else if (!catchers)
        UI_SetActiveMenu(0, UIMENU_INGAME);
}

// jb_mp_s: 0x102E1560
void UI_OpenMenu_f()
{
    char name[64];
    JoinArguments(name, sizeof(name));
    Menus_OpenByName(&uiContext, name);
}

// jb_mp_s: 0x102DA650
void UI_CloseMenu_f()
{
    char name[64];
    JoinArguments(name, sizeof(name));
    Menus_CloseByName(&uiContext, name);
}

// jb_mp_s: 0x102E1480
void UI_RunScript_f()
{
    UI_Scaleform_RunScript(&uiContext, uii.sys.commandArgCount() > 1 ? uii.sys.commandArg(1) : "");
}

// jb_mp_s: 0x102DC6C0. Puts a random row of a table into a dvar.
void CL_SelectStringTableEntryInDvar_f()
{
    if (uii.sys.commandArgCount() < 4)
    {
        UI_Printf(UI_CHANNEL_SYSTEM,
            "usage: selectStringTableEntryInDvar <tableFileName> <columnNum> <dvarName>");
        return;
    }
    const StringTable *table = DB_FindXAsset<StringTable>(ASSET_TYPE_STRINGTABLE, uii.sys.commandArg(1));
    if (!table)
        return;
    srand((uint32_t)uii.sys.milliseconds());
    const int32_t row = (int32_t)((double)rand() * table->rowCount / 32767.0);
    const int32_t column = atoi(uii.sys.commandArg(2));
    const char *value = nullptr;
    if (column >= 0 && column < table->columnCount && row < table->rowCount)
        value = table->values[row * table->columnCount + column];
    uii.dvar.set(uii.sys.commandArg(3), value ? value : "");
}

// ---- Movies ----

// jb_mp_s: 0x102E1370
void UI_ScaleformHandleEvent(UiMovieEvent *event)
{
    UiContext *dc = &uiContext;
    const int32_t client = event->localClientNum;
    switch (event->type)
    {
    case SF_EVENT_SCRIPT:
    case SF_EVENT_SCRIPT_2:
        UI_Scaleform_RunScript(dc, event->text);
        break;
    case SF_EVENT_CLOSE_MENU:
        Menus_CloseByName(dc, event->text);
        break;
    case SF_EVENT_FEEDER_DATA:
        if (event->movie)
            UI_SendFeederToMovie(dc, event->movie, event->feeder, event->index, event->count);
        break;
    case SF_EVENT_GAMERCARD: // 0x102DAAF0
        uii.party.selectMember(client, event->index, event->party);
        uii.party.showGamerCard(client);
        break;
    case SF_EVENT_KICK: // 0x102DB3D0
        if (uii.party.inPrivateParty() || (uii.party.inLobby() && uii.party.isPrivateMatch()))
        {
            uii.party.selectMember(client, event->index, uii.party.inPrivateParty());
            uii.sys.insertCommand(0, "uiscript kickplayer");
        }
        else
        {
            UI_PrintError("Attempt to kick a player from a public lobby.\n");
        }
        break;
    case SF_EVENT_PLAYLIST_RULES:
        UI_Scaleform_RunScript(dc, "exec \"runplaylistrules\"");
        break;
    case SF_EVENT_FEEDER_SELECTION:
        UI_FeederSelection(client, event->feeder, event->index);
        break;
    case SF_EVENT_GET_KEY_BINDING:
        event->binding = uii.key.getBinding(client, event->index);
        break;
    case SF_EVENT_GET_BINDING_TEXT:
        UI_GetKeyBindingLocalizedString(client, event->text, event->bindingText, false);
        break;
    default:
        break;
    }
}

} // namespace qos
