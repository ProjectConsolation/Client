// The commands of action scripts (onOpen, action, onFocus and so on).
// A script is a row of commands with quoted arguments, separated by ";".

#include "ui_local.h"
#include "ui_public.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

inline constexpr int32_t MAX_SCRIPT_TOKEN = 1024;
inline constexpr int32_t MAX_SCRIPT_LENGTH = 5120;

using ScriptHandler = void (*)(UiContext *dc, itemDef_s *item, const char **args);

static void AddCommand(UiContext *dc, const char *text)
{
    uii.sys.addCommand(dc->localClientNum, text);
}

static void ExecuteNow(UiContext *dc, const char *text)
{
    uii.sys.executeNow(dc->localClientNum, uii.client.controllerIndex(dc->localClientNum), text);
}

static int32_t Controller(const UiContext *dc)
{
    return uii.client.controllerIndex(dc->localClientNum);
}

// ---- Items of the menu ----

// jb_mp_s: 0x102D06A0
static void Script_FadeIn(UiContext *dc, itemDef_s *item, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, name, sizeof(name)) && item->parent)
        Menu_FadeItemByName(dc->localClientNum, item->parent, name, false);
}

// jb_mp_s: 0x102D0630
static void Script_FadeOut(UiContext *dc, itemDef_s *item, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, name, sizeof(name)) && item->parent)
        Menu_FadeItemByName(dc->localClientNum, item->parent, name, true);
}

// jb_mp_s: 0x102D0780
static void Script_Show(UiContext *dc, itemDef_s *item, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, name, sizeof(name)) && item->parent)
        Menu_ShowItemByName(dc->localClientNum, item->parent, name, true);
}

// jb_mp_s: 0x102D0710
static void Script_Hide(UiContext *dc, itemDef_s *item, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, name, sizeof(name)) && item->parent)
        Menu_ShowItemByName(dc->localClientNum, item->parent, name, false);
}

// jb_mp_s: 0x102D09F0
static void Script_SetColor(UiContext *dc, itemDef_s *item, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (!String_Parse(args, name, sizeof(name)))
        return;
    int32_t *flags = &item->window.dynamicFlags[dc->localClientNum];
    float *color;
    if (UI_StringEqual(name, "backcolor"))
    {
        *flags |= WINDOW_BACKCOLORSET;
        color = item->window.backColor;
    }
    else if (UI_StringEqual(name, "forecolor"))
    {
        *flags |= WINDOW_FORECOLORSET;
        color = item->window.foreColor;
    }
    else if (UI_StringEqual(name, "bordercolor"))
    {
        color = item->window.borderColor;
    }
    else
    {
        return;
    }
    Color_Parse(args, color); // what was read counts, also when a number is missing
}

// jb_mp_s: 0x102D07F0
static void Script_SetItemColor(UiContext *dc, itemDef_s *item, const char **args)
{
    char itemName[MAX_SCRIPT_TOKEN];
    char colorName[MAX_SCRIPT_TOKEN];
    if (!String_Parse(args, itemName, sizeof(itemName)) || !String_Parse(args, colorName, sizeof(colorName)))
        return;
    float color[4];
    if (!Color_Parse(args, color) || !item->parent)
        return;
    const int32_t count = Menu_ItemsMatchingGroup(item->parent, itemName);
    for (int32_t i = 0; i < count; ++i)
    {
        itemDef_s *target = Menu_GetMatchingItemByNumber(item->parent, i, itemName);
        if (!target)
            continue;
        if (UI_StringEqual(colorName, "backcolor"))
        {
            memcpy(target->window.backColor, color, sizeof(color));
        }
        else if (UI_StringEqual(colorName, "forecolor"))
        {
            target->window.dynamicFlags[dc->localClientNum] |= WINDOW_FORECOLORSET;
            memcpy(target->window.foreColor, color, sizeof(color));
        }
        else if (UI_StringEqual(colorName, "bordercolor"))
        {
            memcpy(target->window.borderColor, color, sizeof(color));
        }
    }
}

// jb_mp_s: 0x102D0970
static void Script_SetBackground(UiContext *, itemDef_s *item, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, name, sizeof(name)))
        item->window.background = uii.render.registerMaterial(name);
}

// jb_mp_s: 0x102D71A0
static void Script_FocusFirstInMenu(UiContext *dc, itemDef_s *item, const char **)
{
    if (!item->parent)
        return;
    itemDef_s *focused = Menu_FocusFirstSelectableItem(dc, item->parent);
    if (!focused)
    {
        const char *name = item->parent->window.name ? item->parent->window.name
            : item->window.name                      ? item->window.name
                                                     : "itemDef's unnamed menu";
        UI_Printf(UI_CHANNEL_UI, "focusFirst: no itemDefs in %s were selectable\n", name);
    }
    else if (Item_IsTextField(focused))
    {
        Item_TextField_BeginEdit(dc->localClientNum, focused);
    }
}

// jb_mp_s: 0x102D1870
static void Script_SetFocus(UiContext *dc, itemDef_s *item, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (!String_Parse(args, name, sizeof(name)))
        return;
    itemDef_s *target = Menu_FindItemByName(item->parent, name);
    if (!target)
    {
        UI_Printf(UI_CHANNEL_UI, "setFocus: could not find widget named '%s'\n", name);
    }
    else if (!Item_SetFocus(dc, target, target->window.rect.x, target->window.rect.y))
    {
        UI_PrintError("setFocus: error focusing widget '%s' (widget was found but could not accept focus)\n", name);
    }
    else if (Item_IsTextField(target))
    {
        Item_TextField_BeginEdit(dc->localClientNum, target);
    }
}

// jb_mp_s: 0x102D8E70
static void Script_SetFocusByDvar(UiContext *dc, itemDef_s *item, const char **args)
{
    char dvarName[MAX_SCRIPT_TOKEN];
    if (!String_Parse(args, dvarName, sizeof(dvarName)) || !item->parent)
        return;
    for (int32_t i = 0; i < item->parent->itemCount; ++i)
    {
        itemDef_s *target = item->parent->items[i];
        if (!(target->dvarFlags & DVAR_FOCUS))
            continue;
        if (!target->dvarTest)
        {
            UI_Error(UI_ERR_DROP, "\x15Script_SetFocusByDvar: Item's dvarTest field is empty.");
            return;
        }
        if (UI_StringEqual(target->dvarTest, dvarName) && Item_EnableShowViaDvar(target, DVAR_FOCUS)
            && Item_SetFocus(dc, target, target->window.rect.x, target->window.rect.y))
            break;
    }
}

// jb_mp_s: 0x102D3E80
void Script_FeederTop(UiContext *dc, itemDef_s *item)
{
    listBoxDef_s *listBox = Item_GetListBoxDef(item);
    if (!listBox)
        return;
    listBox->startPos[dc->localClientNum] = 0;
    if (listBox->notselectable)
        return;
    item->cursorPos[dc->localClientNum] = 0;
    UI_FeederSelection(dc->localClientNum, item->special, 0);
}

// jb_mp_s: 0x102D48D0
void Script_FeederBottom(UiContext *dc, itemDef_s *item)
{
    listBoxDef_s *listBox = Item_GetListBoxDef(item);
    if (!listBox)
        return;
    const int32_t client = dc->localClientNum;
    if (listBox->notselectable)
    {
        listBox->startPos[client] = Item_ListBox_MaxScroll(client, item);
        return;
    }
    const int32_t count = UI_FeederCount(client, item->special);
    Item_ListBox_SetCursorPos(client, item, count > 0 ? count - 1 : 0, Item_ListBox_Viewmax(item));
}

static void Script_FeederTopCommand(UiContext *dc, itemDef_s *item, const char **)
{
    Script_FeederTop(dc, item);
}

static void Script_FeederBottomCommand(UiContext *dc, itemDef_s *item, const char **)
{
    Script_FeederBottom(dc, item);
}

// ---- Menus ----

// jb_mp_s: 0x102D05C0
static void Script_ShowMenu(UiContext *dc, itemDef_s *, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, name, sizeof(name)))
        Menus_ShowByName(dc, name);
}

// jb_mp_s: 0x102D0550
static void Script_HideMenu(UiContext *dc, itemDef_s *, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, name, sizeof(name)))
        Menus_HideByName(dc, name);
}

// jb_mp_s: 0x102D8E10
static void Script_Open(UiContext *dc, itemDef_s *, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, name, sizeof(name)))
        Menus_OpenByName(dc, name);
}

// jb_mp_s: 0x102CFE50. "self" counts with its case.
static void Script_Close(UiContext *dc, itemDef_s *item, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (!String_Parse(args, name, sizeof(name)))
        return;
    menuDef_t *menu = !strcmp(name, "self") ? item->parent : Menus_FindByName(dc, name);
    if (menu)
        Menus_Close(dc, menu);
}

// jb_mp_s: 0x102D8CF0
static void Script_InGameOpen(UiContext *dc, itemDef_s *, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, name, sizeof(name)) && uii.client.connectionState() == 10)
        Menus_OpenByName(dc, name);
}

// jb_mp_s: 0x102CFDD0
static void Script_InGameClose(UiContext *dc, itemDef_s *, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, name, sizeof(name)) && uii.client.connectionState() == 10)
        Menus_CloseByName(dc, name);
}

// The name is a pattern with one %s for the value of the item's dvar.
static bool ParseGameTypeMenu(const itemDef_s *item, const char **args, char (&menuName)[MAX_SCRIPT_TOKEN])
{
    char pattern[MAX_SCRIPT_TOKEN];
    if (!String_Parse(args, pattern, sizeof(pattern)))
        return false;
    const char *value = item->dvar ? uii.dvar.getString(item->dvar) : "";
    // SUQOS: DEVIATION - only %s is replaced. The DLL hands the pattern to printf.
    menuName[0] = 0;
    if (const char *mark = strstr(pattern, "%s"))
    {
        UI_StringCopy(menuName, pattern, (size_t)(mark - pattern) + 1);
        UI_StringAppend(menuName, sizeof(menuName), value);
        UI_StringAppend(menuName, sizeof(menuName), mark + 2);
    }
    else
    {
        UI_StringCopy(menuName, pattern, sizeof(menuName));
    }
    return true;
}

// jb_mp_s: 0x102D8D60
static void Script_OpenForGameType(UiContext *dc, itemDef_s *item, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (ParseGameTypeMenu(item, args, name))
        Menus_OpenByName(dc, name);
}

// jb_mp_s: 0x102D0490
static void Script_CloseForGameType(UiContext *dc, itemDef_s *item, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    if (ParseGameTypeMenu(item, args, name))
        Menus_CloseByName(dc, name);
}

// ---- Console, sound, keys ----

// jb_mp_s: 0x102CFD40
static bool ParseExec(const char **args, char (&command)[MAX_SCRIPT_TOKEN])
{
    if (!String_Parse(args, command, sizeof(command) - 1))
        return false;
    UI_StringAppend(command, sizeof(command), "\n");
    return true;
}

// jb_mp_s: 0x102D0BE0
static void Script_Exec(UiContext *dc, itemDef_s *, const char **args)
{
    char command[MAX_SCRIPT_TOKEN];
    if (ParseExec(args, command))
        AddCommand(dc, command);
}

// jb_mp_s: 0x102D77F0
static void Script_ExecNow(UiContext *dc, itemDef_s *, const char **args)
{
    char command[MAX_SCRIPT_TOKEN];
    if (ParseExec(args, command))
        ExecuteNow(dc, command);
}

using CompareFunction = bool (*)(const char *dvarValue, const char *testValue);

// jb_mp_s: 0x102CD440
static bool StringsEqual(const char *dvarValue, const char *testValue)
{
    return UI_StringEqual(dvarValue, testValue);
}

// jb_mp_s: 0x102CCA80
static bool IntsEqual(const char *dvarValue, const char *testValue)
{
    return atoi(dvarValue) == atoi(testValue);
}

// jb_mp_s: 0x102CDA30
static bool FloatsEqual(const char *dvarValue, const char *testValue)
{
    return fabsf((float)(atof(dvarValue) - atof(testValue))) < 0.0000099999997f;
}

// jb_mp_s: 0x102CFC50. <dvar> <value> <command>
template <CompareFunction compare, bool now>
static void Script_ExecOnDvarValue(UiContext *dc, itemDef_s *, const char **args)
{
    char dvarName[MAX_SCRIPT_TOKEN];
    char testValue[MAX_SCRIPT_TOKEN];
    char command[MAX_SCRIPT_TOKEN];
    if (!String_Parse(args, dvarName, sizeof(dvarName)) || !String_Parse(args, testValue, sizeof(testValue))
        || !String_Parse(args, command, sizeof(command) - 1))
        return;
    if (!compare(uii.dvar.getString(dvarName), testValue))
        return;
    UI_StringAppend(command, sizeof(command), "\n");
    if (now)
        ExecuteNow(dc, command);
    else
        AddCommand(dc, command);
}

// jb_mp_s: 0x102D8840. <dvar> <value> <any script command>. Whatever follows up to the ";" belongs to that command.
static void Script_RunScriptOnDvarIntValue(UiContext *dc, itemDef_s *item, const char **args)
{
    char dvarName[MAX_SCRIPT_TOKEN];
    char testValue[MAX_SCRIPT_TOKEN];
    if (!String_Parse(args, dvarName, sizeof(dvarName)) || !String_Parse(args, testValue, sizeof(testValue)))
        return;
    if (IntsEqual(uii.dvar.getString(dvarName), testValue))
        Item_RunScript(dc, item, *args, true);
    char token[MAX_SCRIPT_TOKEN];
    while (String_Parse(args, token, sizeof(token)) && !UI_StringEqual(token, ";"))
    {
    }
}

// jb_mp_s: 0x102D3F00
static void Script_SetDvar(UiContext *, itemDef_s *, const char **args)
{
    char name[MAX_SCRIPT_TOKEN];
    char value[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, name, sizeof(name)) && String_Parse(args, value, sizeof(value)))
        uii.dvar.set(name, value);
}

// jb_mp_s: 0x102D1810
static void Script_Play(UiContext *dc, itemDef_s *, const char **args)
{
    char alias[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, alias, sizeof(alias)))
        uii.sound.playByName(dc->localClientNum, alias);
}

// jb_mp_s: 0x102CFAA0
static void Script_StopSoundBus(UiContext *, itemDef_s *, const char **args)
{
    char bus[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, bus, sizeof(bus)))
        uii.sound.stopBus(bus);
}

// The table at 0x105619D0 joins the keys of the engine to the virtual keys of Windows, which the movies use.
static int32_t KeyFromVirtualKey(int32_t virtualKey)
{
    static const uint8_t table[][2] = { { 192, 96 }, { 188, 97 }, { 189, 98 }, { 190, 99 }, { 185, 100 }, { 186, 101 },
        { 187, 102 }, { 182, 103 }, { 183, 104 }, { 184, 105 }, { 45, 189 }, { 61, 187 }, { 127, 8 }, { 151, 20 },
        { 59, 186 }, { 160, 16 }, { 44, 188 }, { 46, 190 }, { 159, 17 }, { 158, 18 }, { 154, 38 }, { 155, 40 },
        { 156, 37 }, { 157, 39 }, { 161, 45 }, { 165, 36 }, { 164, 33 }, { 162, 46 }, { 166, 35 }, { 163, 34 },
        { 197, 144 }, { 194, 111 }, { 198, 106 }, { 195, 109 }, { 196, 107 },
        { 191, 108 }, { 193, 110 } };
    if (virtualKey >= 'A' && virtualKey <= 'Z')
        return virtualKey + ('a' - 'A');
    if (virtualKey >= 112 && virtualKey <= 126) // F1 to F15
        return virtualKey - 112 + 167;
    for (const auto &entry : table)
        if (entry[1] == virtualKey)
            return entry[0];
    return virtualKey;
}

// jb_mp_s: 0x102D3140. bind "<virtual key> <command>": the rest of the script belongs to it.
// 127 takes the command off its keys. A command has at most two keys; a third replaces both.
static void Script_Bind(UiContext *dc, itemDef_s *, const char **args)
{
    if (!*args || !**args)
        return;
    const char *text = *args + 1;
    *args = nullptr;
    const char *command = strchr(text, ' ');
    if (!command)
        return; // SUQOS: DEVIATION - the DLL crashes
    ++command;
    char binding[128];
    UI_StringCopy(binding, command, sizeof(binding));
    const int32_t client = dc->localClientNum;
    const int32_t key = KeyFromVirtualKey(atoi(text));
    int32_t oldKeys[2];
    const int32_t oldCount = Key_GetCommandAssignment(client, binding, oldKeys);
    if (key == 127 || (oldCount == 2 && key != 27))
        for (int32_t oldKey : oldKeys)
            if (oldKey != -1)
                uii.key.setBinding(client, oldKey, "");
    if (key != 127 && key != 27 && key != -1)
        uii.key.setBinding(client, key, binding);
}

// jb_mp_s: 0x102CFDC0
static void Script_SetDefaultBindings(UiContext *, itemDef_s *, const char **)
{
    uii.sys.insertCommand(0, "exec buttons_default_mp.cfg");
}

// ---- Answers to the server ----

static int32_t GetScriptMenuIndex(const itemDef_s *item)
{
    if (!item->parent)
        return -1;
    for (int32_t i = 0; i < MAX_SCRIPT_MENUS; ++i)
    {
        const char *name = uii.client.configString(CS_SCRIPT_MENUS + i);
        if (*name && UI_StringEqual(item->parent->window.name, name))
            return i;
    }
    return -1;
}

static void SendMenuResponse(UiContext *dc, const itemDef_s *item, const char *response, const char *extra)
{
    AddCommand(dc, va_ui("cmd mr %i %i %s%s\n", UI_DvarInt("sv_serverId"), GetScriptMenuIndex(item), response, extra));
}

// jb_mp_s: 0x102CF9A0
static void Script_ScriptMenuResponse(UiContext *dc, itemDef_s *item, const char **args)
{
    char response[MAX_SCRIPT_TOKEN];
    if (ui.allowScriptMenuResponse && String_Parse(args, response, sizeof(response)))
        SendMenuResponse(dc, item, response, "");
}

// jb_mp_s: 0x102CF750. The values of all dvars that are named after the response. It takes the rest of the script,
// also a ";" and what is behind it.
static void Script_ScriptMenuResponseWithDvars(UiContext *dc, itemDef_s *item, const char **args)
{
    char response[MAX_SCRIPT_TOKEN];
    if (!ui.allowScriptMenuResponse || !String_Parse(args, response, sizeof(response)))
        return;
    char values[MAX_SCRIPT_TOKEN]{};
    char name[MAX_SCRIPT_TOKEN];
    while (String_Parse(args, name, sizeof(name)))
    {
        if (UI_StringEqual(name, ","))
            continue;
        UI_StringAppend(values, sizeof(values), ",");
        UI_StringAppend(values, sizeof(values), uii.dvar.getString(name));
    }
    SendMenuResponse(dc, item, response, values);
}

// jb_mp_s: 0x102CFB00. Does not ask whether responses are allowed.
template <CompareFunction compare>
static void Script_RespondOnDvarValue(UiContext *dc, itemDef_s *item, const char **args)
{
    char dvarName[MAX_SCRIPT_TOKEN];
    char testValue[MAX_SCRIPT_TOKEN];
    char response[MAX_SCRIPT_TOKEN];
    if (String_Parse(args, dvarName, sizeof(dvarName)) && String_Parse(args, testValue, sizeof(testValue))
        && String_Parse(args, response, sizeof(response)) && compare(uii.dvar.getString(dvarName), testValue))
        SendMenuResponse(dc, item, response, "");
}

// jb_mp_s: 0x102D0380. The argument is the slot ("1" for the dvars cg_slot1...).
static void Script_SendCustomLoadout(UiContext *dc, itemDef_s *item, const char **args)
{
    char loadout[MAX_SCRIPT_TOKEN];
    if (!ui.allowScriptMenuResponse || !String_Parse(args, loadout, sizeof(loadout)))
        return;
    uii.client.makeLoadout(loadout, sizeof(loadout));
    SendMenuResponse(dc, item, loadout, "");
}

// ---- Local variables ----

// jb_mp_s: 0x102D2DC0
static UILocalVar *ParseLocalVar(UiContext *dc, const char **args)
{
    char name[256];
    return String_Parse(args, name, sizeof(name)) ? UILocalVar_FindOrCreate(&dc->localVars, name) : nullptr;
}

// jb_mp_s: 0x102D2FC0
static void Script_SetLocalVarBool(UiContext *dc, itemDef_s *, const char **args)
{
    char value[256];
    UILocalVar *var = ParseLocalVar(dc, args);
    if (String_Parse(args, value, sizeof(value)) && var)
        UILocalVar_SetBool(var, atoi(value) != 0);
}

// jb_mp_s: 0x102D2F40
static void Script_SetLocalVarInt(UiContext *dc, itemDef_s *, const char **args)
{
    char value[256];
    UILocalVar *var = ParseLocalVar(dc, args);
    if (String_Parse(args, value, sizeof(value)) && var)
        UILocalVar_SetInt(var, atoi(value));
}

// jb_mp_s: 0x102D2EC0
static void Script_SetLocalVarFloat(UiContext *dc, itemDef_s *, const char **args)
{
    char value[256];
    UILocalVar *var = ParseLocalVar(dc, args);
    if (String_Parse(args, value, sizeof(value)) && var)
        UILocalVar_SetFloat(var, (float)atof(value));
}

// jb_mp_s: 0x102D2E30. An empty text changes nothing.
static void Script_SetLocalVarString(UiContext *dc, itemDef_s *, const char **args)
{
    char value[256];
    UILocalVar *var = ParseLocalVar(dc, args);
    if (String_Parse(args, value, sizeof(value)) && var && value[0])
        UILocalVar_SetString(var, value);
}

// ---- Stats ----

// Reads the next token that is not one of the marks. False at the end of the script.
static bool ParseSkipping(const char **args, char (&token)[MAX_SCRIPT_TOKEN], const char *const *marks, int32_t count)
{
    for (;;)
    {
        if (!String_Parse(args, token, sizeof(token)))
        {
            token[0] = 0;
            return false;
        }
        bool isMark = false;
        for (int32_t i = 0; i < count; ++i)
            isMark |= UI_StringEqual(token, marks[i]);
        if (!isMark)
            return true;
    }
}

static const char *const g_openMark[] = { "(" };
static const char *const g_commaMark[] = { "," };
static const char *const g_closeMark[] = { ")" };

// Skips the closing brackets, but not the token after them.
static void SkipClosingMarks(const char **args)
{
    const char *before = *args;
    char token[MAX_SCRIPT_TOKEN];
    while (String_Parse(args, token, sizeof(token)) && UI_StringEqual(token, g_closeMark[0]))
        before = *args;
    if (*args)
        *args = before;
}

// jb_mp_s: 0x102CFEF0. ( <dvar with the number of the stat> , <dvar with the bits> )
static void ParseStatBitMask(const char **args, int32_t *stat, int32_t *bits)
{
    char name[MAX_SCRIPT_TOKEN];
    ParseSkipping(args, name, g_openMark, 1);
    *stat = UI_DvarInt(name);
    ParseSkipping(args, name, g_commaMark, 1);
    *bits = UI_DvarInt(name);
    SkipClosingMarks(args);
}

// jb_mp_s: 0x102D0C70
static void Script_StatSetBitMask(UiContext *dc, itemDef_s *, const char **args)
{
    int32_t stat;
    int32_t bits;
    ParseStatBitMask(args, &stat, &bits);
    uii.client.setStat(Controller(dc), stat, uii.client.getStat(Controller(dc), stat) | bits);
}

// jb_mp_s: 0x102D0C10
static void Script_StatClearBitMask(UiContext *dc, itemDef_s *, const char **args)
{
    int32_t stat;
    int32_t bits;
    ParseStatBitMask(args, &stat, &bits);
    uii.client.setStat(Controller(dc), stat, uii.client.getStat(Controller(dc), stat) & ~bits);
}

// jb_mp_s: 0x102D0090. ( <stat> , tablelookup ( <table> , <search column> , <value> , <result column> ) )
static void Script_StatSetUsingStatsTable(UiContext *dc, itemDef_s *, const char **args)
{
    static const char *const lookupMarks[] = { "tablelookup", ",", "(" };
    char token[MAX_SCRIPT_TOKEN];
    ParseSkipping(args, token, g_openMark, 1);
    const int32_t stat = atoi(token);
    ParseSkipping(args, token, lookupMarks, 3);
    const StringTable *table = DB_FindXAsset<StringTable>(ASSET_TYPE_STRINGTABLE, token);
    ParseSkipping(args, token, g_commaMark, 1);
    const int32_t searchColumn = atoi(token);
    char searchValue[MAX_SCRIPT_TOKEN];
    ParseSkipping(args, searchValue, g_commaMark, 1);
    ParseSkipping(args, token, g_commaMark, 1);
    const int32_t resultColumn = atoi(token);
    SkipClosingMarks(args);

    const char *value = "";
    if (!table)
    {
        UI_PrintError("Unable to find the lookup table in the fastfile, aborting lookup\n");
    }
    else if (searchColumn >= 0 && searchColumn < table->columnCount && resultColumn >= 0
        && resultColumn < table->columnCount)
    {
        for (int32_t row = 0; row < table->rowCount; ++row)
        {
            const char *const *cells = &table->values[row * table->columnCount];
            if (!cells[searchColumn] || !UI_StringEqual(cells[searchColumn], searchValue))
                continue;
            if (cells[resultColumn])
                value = cells[resultColumn];
            break;
        }
    }
    uii.client.setStat(Controller(dc), stat, atoi(value));
}

// ---- Party ----

// jb_mp_s: 0x102CEC20
static void Script_ShowGamerCard(UiContext *dc, itemDef_s *, const char **)
{
    uii.party.showGamerCard(dc->localClientNum);
}

static bool CheckKickAllowed()
{
    if (uii.party.inPrivateParty() || (uii.party.inLobby() && uii.party.isPrivateMatch()))
        return uii.party.canKick();
    UI_PrintError("Attempt to kick a player from a public lobby.\n");
    return false;
}

// jb_mp_s: 0x102D5C80
static void Script_KickPlayer(UiContext *, itemDef_s *, const char **)
{
    if (CheckKickAllowed())
        uii.party.kick();
}

// jb_mp_s: 0x102D8BE0
static void Script_GetKickPlayerQuestionString(UiContext *dc, itemDef_s *, const char **)
{
    if (!CheckKickAllowed())
        return;
    uii.dvar.set("party_kickplayerquestion",
        UI_ReplaceConversionString(UI_SafeTranslateString("XBOXLIVE_KICKPLAYER"), uii.party.selectedName()));
    Menus_OpenByName(dc, "kickwarning");
}

// jb_mp_s: 0x102CEB90
static void Script_TogglePlayerMute(UiContext *dc, itemDef_s *, const char **)
{
    if (uii.party.inPrivateParty() || uii.party.inLobby())
        uii.party.toggleMute(dc->localClientNum);
    else
        UI_PrintError("Attempt to mute a player while not in a party/lobby.\n");
}

// ---- Running ----

struct ScriptCommand
{
    const char *name;
    ScriptHandler handler;
};

// jb_mp_s: 0x104B7848
static const ScriptCommand g_scriptCommands[] = {
    { "fadein", Script_FadeIn },
    { "fadeout", Script_FadeOut },
    { "show", Script_Show },
    { "hide", Script_Hide },
    { "showMenu", Script_ShowMenu },
    { "hideMenu", Script_HideMenu },
    { "setcolor", Script_SetColor },
    { "open", Script_Open },
    { "close", Script_Close },
    { "ingameopen", Script_InGameOpen },
    { "ingameclose", Script_InGameClose },
    { "setbackground", Script_SetBackground },
    { "setitemcolor", Script_SetItemColor },
    { "focusfirst", Script_FocusFirstInMenu },
    { "setfocus", Script_SetFocus },
    { "setfocusbydvar", Script_SetFocusByDvar },
    { "setdvar", Script_SetDvar },
    { "bind", Script_Bind },
    { "setDefault", Script_SetDefaultBindings },
    { "exec", Script_Exec },
    { "execnow", Script_ExecNow },
    { "execOnDvarStringValue", Script_ExecOnDvarValue<StringsEqual, false> },
    { "execOnDvarIntValue", Script_ExecOnDvarValue<IntsEqual, false> },
    { "execOnDvarFloatValue", Script_ExecOnDvarValue<FloatsEqual, false> },
    { "execNowOnDvarStringValue", Script_ExecOnDvarValue<StringsEqual, true> },
    { "execNowOnDvarIntValue", Script_ExecOnDvarValue<IntsEqual, true> },
    { "enodiv", Script_ExecOnDvarValue<IntsEqual, true> },
    { "execNowOnDvarFloatValue", Script_ExecOnDvarValue<FloatsEqual, true> },
    { "runScriptOnDvarIntValue", Script_RunScriptOnDvarIntValue },
    { "rsodiv", Script_RunScriptOnDvarIntValue },
    { "play", Script_Play },
    { "stopsoundbus", Script_StopSoundBus },
    { "scriptmenuresponse", Script_ScriptMenuResponse },
    { "scriptmenuresponsewithdvars", Script_ScriptMenuResponseWithDvars },
    { "scriptMenuRespondOnDvarStringValue", Script_RespondOnDvarValue<StringsEqual> },
    { "scriptMenuRespondOnDvarIntValue", Script_RespondOnDvarValue<IntsEqual> },
    { "scriptMenuRespondOnDvarFloatValue", Script_RespondOnDvarValue<FloatsEqual> },
    { "setLocalVarBool", Script_SetLocalVarBool },
    { "setLocalVarInt", Script_SetLocalVarInt },
    { "setLocalVarFloat", Script_SetLocalVarFloat },
    { "setLocalVarString", Script_SetLocalVarString },
    { "feederTop", Script_FeederTopCommand },
    { "feederBottom", Script_FeederBottomCommand },
    { "openforgametype", Script_OpenForGameType },
    { "closeforgametype", Script_CloseForGameType },
    { "sendcustomloadout", Script_SendCustomLoadout },
    { "statsetusingtable", Script_StatSetUsingStatsTable },
    { "statsetbitmask", Script_StatSetBitMask },
    { "statclearbitmask", Script_StatClearBitMask },
    { "showGamerCard", Script_ShowGamerCard },
    { "kickPlayer", Script_KickPlayer },
    { "getKickPlayerQuestion", Script_GetKickPlayerQuestionString },
    { "togglePlayerMute", Script_TogglePlayerMute },
};
static_assert(sizeof(g_scriptCommands) / sizeof(g_scriptCommands[0]) == 0x35);

static const ScriptCommand *FindCommand(const char *name)
{
    for (const ScriptCommand &command : g_scriptCommands)
        if (UI_StringEqual(name, command.name))
            return &command;
    return nullptr;
}

bool Script_IsCommand(const char *name)
{
    return FindCommand(name) != nullptr;
}

// jb_mp_s: 0x102D8700
void Item_RunScript(UiContext *dc, itemDef_s *item, const char *script, bool onlyFirst)
{
    if (!item || !script || !*script)
        return;
    char text[MAX_SCRIPT_LENGTH];
    UI_StringCopy(text, script, sizeof(text));
    const char *args = text;
    char token[MAX_SCRIPT_TOKEN];
    while (String_Parse(&args, token, sizeof(token)))
    {
        if (token[0] == ';' && !token[1])
            continue;
        if (const ScriptCommand *command = FindCommand(token))
        {
            command->handler(dc, item, &args);
        }
        else
        {
            // "uiScript" is no command of the table: every unknown word leads here, and the next one is the name.
            if (!UI_StringEqual(token, "uiScript"))
                UI_Report(UI_REPORT_COMMAND, "%s", token);
            UI_RunMenuScript(dc->localClientNum, &args, script);
        }
        if (onlyFirst)
            break;
    }
}

// Menu scripts run with an item of which only the parent is set.
void Menu_RunScript(UiContext *dc, menuDef_t *menu, const char *script)
{
    itemDef_s item{};
    item.parent = menu;
    Item_RunScript(dc, &item, script, false);
}

// jb_mp_s: 0x102D8B30
void UI_Scaleform_RunScript(UiContext *dc, const char *script)
{
    itemDef_s item{};
    item.type = ITEM_TYPE_SCALEFORM;
    item.text = "scaleform";
    Item_RunScript(dc, &item, script, false);
}

} // namespace qos
