#pragma once

// The menus: runtime state and what the files of this folder share.
// ui_shared.cpp   windows, items, the menu stack            (ui_shared.cpp of the DLL)
// ui_script.cpp   the commands in action scripts            (ui_shared.cpp)
// ui_keys.cpp     keys and mouse                            (ui_shared.cpp)
// ui_paint.cpp    drawing                                   (ui_shared.cpp)
// ui_main.cpp     start, screens, uiScript, movie events    (ui_main_mp.cpp)
// ui_feeders.cpp  lists, servers, owner draws               (ui_main_mp.cpp)

#include "screen_placement.h"
#include "ui_import.h"

namespace qos
{

inline constexpr int32_t UI_MAX_MENUS = 512;
inline constexpr int32_t UI_MAX_OPEN_MENUS = 16;
inline constexpr int32_t UI_LOCALVAR_COUNT = 256;
inline constexpr int32_t UI_KEYCATCH_CONSOLE = 0x1;
inline constexpr int32_t UI_KEYCATCH_UI = 0x10;
// A key event with this bit carries a typed character, not a key.
inline constexpr int32_t UI_KEY_CHAR = 0x400;

// windowDef_t::staticFlags
enum WindowStaticFlags : int32_t
{
    WINDOW_HORIZONTAL = 0x200000,      // a list box that scrolls sideways
    WINDOW_DECORATION = 0x100000,      // takes no focus
    WINDOW_AUTOWRAPPED = 0x800000,
    WINDOW_POPUP = 0x1000000,          // takes all input while it has the focus
    WINDOW_OUTOFBOUNDSCLICK = 0x2000000, // a click beside it closes it
    WINDOW_LEGACY_SPLITSCREEN_SCALE = 0x4000000,
    WINDOW_HIDDEN_DURING_FLASHBANG = 0x10000000,
    WINDOW_HIDDEN_DURING_SCOPE = 0x20000000,
    WINDOW_HIDDEN_DURING_UI = 0x40000000,
};

// windowDef_t::dynamicFlags
enum WindowDynamicFlags : int32_t
{
    WINDOW_MOUSEOVER = 0x1,
    WINDOW_HASFOCUS = 0x2,
    WINDOW_VISIBLE = 0x4,
    WINDOW_FADINGOUT = 0x10,
    WINDOW_FADINGIN = 0x20,
    WINDOW_MOUSEOVERTEXT = 0x40,
    WINDOW_LB_LEFTARROW = 0x100, // or the upper one
    WINDOW_LB_RIGHTARROW = 0x200,
    WINDOW_LB_THUMB = 0x400,
    WINDOW_LB_PGUP = 0x800,
    WINDOW_LB_PGDN = 0x1000,
    WINDOW_LB_MASK = 0x1F00,
    WINDOW_FORCED_VISIBLE = 0x4000,
    WINDOW_BACKCOLORSET = 0x8000,
    WINDOW_FORECOLORSET = 0x10000,
};

enum WindowStyle : int32_t
{
    WINDOW_STYLE_EMPTY = 0,
    WINDOW_STYLE_FILLED = 1,
    WINDOW_STYLE_SHADER = 3,
    WINDOW_STYLE_DVAR_SHADER = 5, // the name of the material is the value of the item's dvar
    WINDOW_STYLE_LOADBAR = 6,
};

enum WindowBorder : int32_t
{
    WINDOW_BORDER_NONE = 0,
    WINDOW_BORDER_FULL = 1,
    WINDOW_BORDER_HORZ = 2,
    WINDOW_BORDER_VERT = 3,
    WINDOW_BORDER_KCGRADIENT = 4, // drawn by nothing
    WINDOW_BORDER_RAISED = 5,
    WINDOW_BORDER_SUNKEN = 6,
};

// itemDef_s::dvarFlags
enum ItemDvarFlags : int32_t
{
    DVAR_ENABLE = 0x1,
    DVAR_DISABLE = 0x2,
    DVAR_SHOW = 0x4,
    DVAR_HIDE = 0x8,
    DVAR_FOCUS = 0x10,
};

// itemDef_s::textAlignMode
enum ItemAlign : int32_t
{
    ITEM_ALIGN_X_MASK = 0x3,
    ITEM_ALIGN_LEFT = 0,
    ITEM_ALIGN_CENTER = 1,
    ITEM_ALIGN_RIGHT = 2,
    ITEM_ALIGN_Y_MASK = 0xC,
    ITEM_ALIGN_LEGACY_TOP = 0x0, // the text stands on the line instead of hanging from it
    ITEM_ALIGN_TOP = 0x4,
    ITEM_ALIGN_MIDDLE = 0x8,
    ITEM_ALIGN_BOTTOM = 0xC,
};

enum UiTextStyle : int32_t
{
    UI_TEXTSTYLE_NORMAL = 0,
    UI_TEXTSTYLE_BLINK = 1,
    UI_TEXTSTYLE_SHADOWED = 3,
    UI_TEXTSTYLE_SHADOWEDMORE = 6,
    UI_TEXTSTYLE_MONOSPACE = 128,
};

// What UI_SetActiveMenu opens. 4, 6 and 15 open nothing there; 6 is set when a script menu opens.
enum uiMenuCommand_t : int32_t
{
    UIMENU_NONE = 0,
    UIMENU_MAIN = 1,
    UIMENU_INGAME = 2,
    UIMENU_PREGAME = 3,
    UIMENU_POSTGAME = 4,
    UIMENU_WM_QUICKMESSAGE = 5,
    UIMENU_SCRIPT_POPUP = 6,
    UIMENU_SCOREBOARD = 7,
    UIMENU_SPLITSCREENGAMESETUP = 8,
    UIMENU_SYSTEMLINKJOINGAME = 9,
    UIMENU_PARTY = 10,
    UIMENU_GAMELOBBY = 11,
    UIMENU_PRIVATELOBBY = 12,
    UIMENU_ONLINE = 13,
    UIMENU_WEAPONCAROUSEL = 14,
    UIMENU_EXESWITCH = 16,
};

// A variable of the menus. The DLL keeps the strings as script strings; the names are compared with case.
struct UILocalVar
{
    int32_t type; // expDataType
    const char *name;
    union
    {
        int32_t integer;
        float value;
        const char *string;
    } u;
};

struct UILocalVarContext
{
    UILocalVar table[UI_LOCALVAR_COUNT];
};

// Field for field as in the DLL (5256 bytes there). There is one for the menus and one for the hud.
struct UiContext
{
    int32_t localClientNum;
    float bias;
    int32_t realTime;
    int32_t frameTime;
    float cursorX;
    float cursorY;
    float lastCursorX;
    float lastCursorY;
    int32_t isCursorVisible;
    int32_t screenWidth;
    int32_t screenHeight;
    float screenAspect;
    float FPS;
    float blurRadiusOut;
    menuDef_t *Menus[UI_MAX_MENUS];
    int32_t menuCount;
    menuDef_t *menuStack[UI_MAX_OPEN_MENUS];
    int32_t openMenuCount;
    int32_t unknown_880; // set to 0 by UI_Init, no reader found
    int32_t unknown_884;
    UILocalVarContext localVars;
};

// The materials and fonts of UI_AssetCache (0x102D9C40).
struct UiAssets
{
    Material *whiteMaterial;
    Material *scrollBar;
    Material *scrollBarArrowDown;
    Material *scrollBarArrowUp;
    Material *scrollBarArrowLeft;
    Material *scrollBarArrowRight;
    Material *scrollBarThumb;
    Material *sliderBar;
    Material *sliderThumb;
    Material *cursor;
    Font_s *bigFont;
    Font_s *objectiveFont; // stands in for the small font too
    Font_s *consoleFont;
    Font_s *boldFont;
    Font_s *textFont;
    Font_s *extraBigFont;
    Font_s *hudFont;
};

// What the menus keep between maps. UI_Init clears only the menus and the time.
struct UiState
{
    int32_t currentMenuType;     // dword_113D12E8, uiMenuCommand_t
    bool allowScriptMenuResponse; // byte_113D12EC
    bool ingameMenusLoaded[1];   // byte_1127BA4B
    bool initialized;            // dword_11255D6C
    bool showEsrbWarning;        // byte_113D12ED: set by the start of the program, cleared by UI_Init
    // The item that waits for a key to bind, and the one that is typed into
    bool waitingForKey;
    itemDef_s *bindItem;
    bool editingField;
    itemDef_s *editItem;
    // Holding the mouse button on a scroll bar or slider
    itemDef_s *itemCapture;
    void (*captureFunc)(UiContext *dc);
    int32_t captureNextScrollTime;
    int32_t captureNextAdjustTime;
    int32_t captureAdjustValue;
    int32_t captureScrollKey;
    float captureXStart;
    float captureYStart;
    itemDef_s *captureItem;
    bool captureScrollDirection;
    int32_t lastListBoxClickTime;
    bool debugMode;              // F11 with developer set
    char currentMap[64];         // byte_113CFBB8
    char currentGametype[64];
};

extern UiState ui;
extern UiAssets uiAssets;
extern UiContext uiContext;  // the menus
extern UiContext cgContext;  // the hud, 0x113F1140

// ---- Reports for tools ----

enum UiReportKind : int32_t
{
    UI_REPORT_COMMAND,  // neither a script command nor a uiScript command
    UI_REPORT_OPERATOR,
    UI_REPORT_EXPRESSION,
    UI_REPORT_FEEDER,
    UI_REPORT_OWNERDRAW,
    UI_REPORT_MENU,     // opened or closed but not there
};
// May be null. Called beside the messages of the DLL.
extern void (*g_uiReport)(UiReportKind kind, const char *text);
void UI_Report(UiReportKind kind, const char *fmt, ...);

// ---- Text ----

void UI_Printf(int32_t channel, const char *fmt, ...);
void UI_PrintWarning(int32_t channel, const char *fmt, ...);
void UI_PrintError(const char *fmt, ...);
void UI_Error(int32_t code, const char *fmt, ...);
const char *va_ui(const char *fmt, ...); // a ring of 8 buffers
void UI_StringCopy(char *dest, const char *src, size_t size);
void UI_StringAppend(char *dest, size_t size, const char *src);
bool UI_StringEqual(const char *a, const char *b); // I_stricmp(a, b) == 0
int32_t UI_StringCompare(const char *a, const char *b);
int32_t UI_StringCompareN(const char *a, const char *b, int32_t count);
// x87 fistp after adding 2^-30: to the nearest whole number, halves up.
int32_t UI_RoundToInt(float value);

inline constexpr int32_t UI_MAX_TOKEN = 1024;
// Com_ParseExt with its default settings. *data becomes null at the end of the text. False: no token.
const char *Com_ParseToken(const char **data, bool allowLineBreaks, char (&token)[UI_MAX_TOKEN]);
bool String_Parse(const char **args, char *out, int32_t size);
bool Int_Parse(const char **args, int32_t *value);
bool Color_Parse(const char **args, float *color);

const char *UI_SafeTranslateString(const char *reference);
const char *UI_ReplaceConversionString(const char *source, const char *value);
const char *UI_ReplaceConversionInt(const char *source, int32_t value);
int32_t UI_GetKeyBindingLocalizedString(int32_t localClientNum, const char *command, char *out, bool colored);
int32_t Key_GetCommandAssignment(int32_t localClientNum, const char *command, int32_t (&keys)[2]);

// ---- Dvars ----

int32_t UI_DvarInt(const char *name);
bool UI_DvarBool(const char *name);
float UI_DvarFloat(const char *name);
void UI_DvarSetInt(const char *name, int32_t value);
void UI_DvarColor(const char *name, float *color);
void UI_RegisterDvars();

// ---- Local variables ----

UILocalVar *UILocalVar_Find(UILocalVarContext *context, const char *name);
UILocalVar *UILocalVar_FindOrCreate(UILocalVarContext *context, const char *name); // null when the table is full
bool UILocalVar_GetBool(const UILocalVar *var);
int32_t UILocalVar_GetInt(const UILocalVar *var);
float UILocalVar_GetFloat(const UILocalVar *var);
const char *UILocalVar_GetString(const UILocalVar *var, char *buffer, size_t size);
void UILocalVar_SetBool(UILocalVar *var, bool value);
void UILocalVar_SetInt(UILocalVar *var, int32_t value);
void UILocalVar_SetFloat(UILocalVar *var, float value);
void UILocalVar_SetString(UILocalVar *var, const char *value);
void UILocalVar_Shutdown(UILocalVarContext *context);

// ---- Expressions ----

extern const char *const g_expOperatorNames[NUM_OPERATORS];
bool EvaluateExpression(int32_t localClientNum, const statement_s *statement, Operand *result);
bool IsExpressionTrue(int32_t localClientNum, const statement_s *statement);
float GetExpressionFloat(int32_t localClientNum, const statement_s *statement);
const char *GetExpressionResultString(int32_t localClientNum, const statement_s *statement);

// ---- Windows, items and menus ----

bool Window_IsVisible(int32_t localClientNum, const windowDef_t *window);
bool Window_HasFocus(int32_t localClientNum, const windowDef_t *window); // visible too
bool Rect_ContainsPoint(int32_t localClientNum, const rectDef_s *rect, float x, float y);
rectDef_s Item_CorrectedTextRect(int32_t localClientNum, const itemDef_s *item);

listBoxDef_s *Item_GetListBoxDef(const itemDef_s *item);
editFieldDef_s *Item_GetEditFieldDef(const itemDef_s *item);
multiDef_s *Item_GetMultiDef(const itemDef_s *item);
bool Item_IsTextField(const itemDef_s *item);
bool Item_IsVisible(int32_t localClientNum, const itemDef_s *item);
bool Item_EnableShowViaDvar(const itemDef_s *item, int32_t flag);
bool Item_IsEnabled(const itemDef_s *item); // by dvar
int32_t Item_ListBox_Viewmax(const itemDef_s *item);
int32_t Item_ListBox_MaxScroll(int32_t localClientNum, const itemDef_s *item);
float Item_ListBox_ThumbPosition(int32_t localClientNum, const itemDef_s *item);
float Item_Slider_ThumbPosition(const itemDef_s *item);
int32_t Item_Multi_FindDvarByValue(const itemDef_s *item);
const char *Item_Multi_Setting(const itemDef_s *item);
int32_t Item_DvarEnum_EnumIndex(const itemDef_s *item);
const char *Item_DvarEnum_Setting(const itemDef_s *item);
bool Item_SetFocus(UiContext *dc, itemDef_s *item, float x, float y);

void Menu_UpdatePosition(int32_t localClientNum, menuDef_t *menu);
bool Menu_IsVisible(UiContext *dc, menuDef_t *menu);
itemDef_s *Menu_FindItemByName(menuDef_t *menu, const char *name);
int32_t Menu_ItemsMatchingGroup(menuDef_t *menu, const char *name);
itemDef_s *Menu_GetMatchingItemByNumber(menuDef_t *menu, int32_t index, const char *name);
itemDef_s *Menu_ClearFocus(UiContext *dc, menuDef_t *menu);
void Menu_ShowItemByName(int32_t localClientNum, menuDef_t *menu, const char *name, bool show);
void Menu_FadeItemByName(int32_t localClientNum, menuDef_t *menu, const char *name, bool fadeOut);
itemDef_s *Menu_SetNextCursorItem(UiContext *dc, menuDef_t *menu);
itemDef_s *Menu_SetPrevCursorItem(UiContext *dc, menuDef_t *menu);
itemDef_s *Menu_FocusFirstSelectableItem(UiContext *dc, menuDef_t *menu);
void Menu_SetFeederSelection(UiContext *dc, menuDef_t *menu, int32_t feeder, int32_t index);
bool Menu_HandleMouseMove(UiContext *dc, menuDef_t *menu);
void Menu_HandleKey(UiContext *dc, menuDef_t *menu, int32_t key, bool down);

void UI_AddMenuList(UiContext *dc, MenuList *menuList);
menuDef_t *Menus_FindByName(UiContext *dc, const char *name);
menuDef_t *Menu_GetFocused(UiContext *dc);
bool Menus_MenuIsInStack(UiContext *dc, const menuDef_t *menu);
bool Menus_AnyFullScreenVisible(UiContext *dc);
void Menus_Open(UiContext *dc, menuDef_t *menu, bool takeFocus);
bool Menus_OpenByName(UiContext *dc, const char *name);
void Menus_Close(UiContext *dc, menuDef_t *menu);
void Menus_CloseByName(UiContext *dc, const char *name);
void Menus_CloseAll(UiContext *dc);
void Menus_ShowByName(UiContext *dc, const char *name);
void Menus_HideByName(UiContext *dc, const char *name);
void Display_MouseMove(UiContext *dc);
bool Display_KeyBindPending();

// Runs an action script. onlyFirst: stop after one command.
void Item_RunScript(UiContext *dc, itemDef_s *item, const char *script, bool onlyFirst);
void Menu_RunScript(UiContext *dc, menuDef_t *menu, const char *script); // with a stand-in item
void UI_Scaleform_RunScript(UiContext *dc, const char *script);
bool Script_IsCommand(const char *name);
void Script_FeederTop(UiContext *dc, itemDef_s *item);
void Script_FeederBottom(UiContext *dc, itemDef_s *item);
void Item_ListBox_SetCursorPos(int32_t localClientNum, itemDef_s *item, int32_t cursorPos, int32_t viewmax);
void Item_TextField_BeginEdit(int32_t localClientNum, itemDef_s *item);

// ---- Drawing ----

void UI_AssetCache();
Font_s *UI_GetFontHandle(int32_t fontEnum, float scale);
int32_t UI_TextWidth(const char *text, int32_t maxChars, Font_s *font, float scale);
int32_t UI_TextHeight(Font_s *font, float scale);
void UI_DrawText(const ScreenPlacement *place, const char *text, int32_t maxChars, Font_s *font, float x, float y,
    int32_t horzAlign, int32_t vertAlign, float scale, const float *color, int32_t style);
void UI_DrawTextWithCursor(const ScreenPlacement *place, const char *text, int32_t maxChars, Font_s *font, float x,
    float y, int32_t horzAlign, int32_t vertAlign, float scale, const float *color, int32_t style, int32_t cursorPos,
    int32_t cursorChar);
void UI_DrawWrappedText(const ScreenPlacement *place, const char *text, const rectDef_s *rect, Font_s *font, float x,
    float y, float scale, const float *color, int32_t style, int32_t textAlignMode, rectDef_s *textRect);
void UI_DrawStretchPic(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, float s0, float t0, float s1, float t1, const float *color, Material *material);
void UI_DrawHandlePic(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, const float *color, Material *material);
void UI_DrawLoadBar(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, const float *color, Material *material);
void UI_FillRect(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, const float *color);
void UI_DrawRect(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, float size, const float *color);
void Item_SetTextExtents(int32_t localClientNum, itemDef_s *item, const char *text);
void Item_TextColor(UiContext *dc, itemDef_s *item, float *color);
void LerpColor(const float *a, const float *b, float *out, float t);
void Item_Paint(UiContext *dc, itemDef_s *item);
bool Menu_Paint(UiContext *dc, menuDef_t *menu);
void Menu_PaintAll(UiContext *dc);

// ---- Lists and owner draws ----

int32_t UI_FeederCount(int32_t localClientNum, float feeder);
const char *UI_FeederItemText(int32_t localClientNum, itemDef_s *item, float feeder, int32_t index, int32_t column,
    Material **handle);
void UI_FeederItemColor(int32_t localClientNum, const itemDef_s *item, float feeder, int32_t index, float *color);
void UI_FeederSelection(int32_t localClientNum, float feeder, int32_t index);
void UI_OverrideCursorPos(int32_t localClientNum, itemDef_s *item);
void UI_SendFeederToMovie(UiContext *dc, void *movie, float feeder, int32_t start, int32_t count);
bool UI_IsKnownFeeder(float feeder);
int32_t UI_OwnerDrawWidth(int32_t ownerDraw, Font_s *font, float scale);
void UI_OwnerDraw(int32_t localClientNum, const rectDef_s &rect, float textX, float textY, int32_t ownerDraw,
    int32_t align, Font_s *font, float scale, const float *color, Material *material, int32_t textStyle,
    int32_t textAlignMode, const rectDef_s &parentRect);
bool UI_IsKnownOwnerDraw(int32_t ownerDraw);

struct UiMapInfo
{
    char displayName[32];
    char loadName[32];
};
struct UiGameTypeInfo
{
    char name[12];
    char displayName[32];
};
inline constexpr int32_t UI_MAX_MAPS = 128;
inline constexpr int32_t UI_MAX_GAMETYPES = 32;
extern int32_t uiMapCount;
extern UiMapInfo uiMaps[UI_MAX_MAPS];
extern int32_t uiGameTypeCount;
extern UiGameTypeInfo uiGameTypes[UI_MAX_GAMETYPES];
void UI_LoadGameTypes();
void UI_UpdateArenas();
const char *UI_GetMapDisplayName(const char *map);
const char *UI_GetMapDisplayNameFromPartialLoadNameMatch(const char *map, int32_t *length);
const char *UI_GetGameTypeDisplayName(const char *gameType);

void UI_StartServerRefresh(int32_t localClientNum, bool full);
void UI_BuildServerDisplayList(UiContext *dc, int32_t force); // 0, 1 or 2
void UI_DoServerRefresh(UiContext *dc);
void UI_SortServers(int32_t column);
void UI_RunServerScript_Join(int32_t localClientNum);
void UI_RunServerScript_Vote(int32_t localClientNum, const char *vote);
void UI_InitServerSort();
void UI_BuildPlayerList();

void PlayerProfile_AddAll();
void PlayerProfile_Sort(int32_t selected);
void PlayerProfile_ToggleSort();
void PlayerProfile_SelectActive();
void PlayerProfile_Create();
void PlayerProfile_Delete();
void PlayerProfile_Load(int32_t localClientNum);

// uiScript commands. args stands after the word uiScript.
void UI_RunMenuScript(int32_t localClientNum, const char **args, const char *script);

} // namespace qos
