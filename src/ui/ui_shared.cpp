// Windows, items and the menu stack.

#include "ui_local.h"

#include <cstdlib>
#include <cstring>

namespace qos
{

UiState ui;
UiAssets uiAssets;
UiContext uiContext;
UiContext cgContext;

// ---- Windows ----

// jb_mp_s: 0x102CC8C0 has the same test for the mouse, without fading windows
bool Window_IsVisible(int32_t localClientNum, const windowDef_t *window)
{
    return (window->dynamicFlags[localClientNum] & WINDOW_VISIBLE) != 0;
}

// jb_mp_s: 0x10113370
bool Window_HasFocus(int32_t localClientNum, const windowDef_t *window)
{
    const int32_t flags = window->dynamicFlags[localClientNum];
    return (flags & WINDOW_VISIBLE) && (flags & WINDOW_HASFOCUS);
}

// jb_mp_s: 0x102CD740. x and y are the cursor, whose 640x480 always covers the whole picture.
bool Rect_ContainsPoint(int32_t localClientNum, const rectDef_s *rect, float x, float y)
{
    const ScreenPlacement *place = &scrPlaceView[localClientNum];
    if (cg_hudSplitscreenOffsetsUseScale)
    {
        x = (float)((double)cg_hudSplitscreenScale * x);
        y = (float)((double)cg_hudSplitscreenScale * y);
    }
    const float realX = (float)((double)place->scaleVirtualToFull[0] * x);
    const float realY = (float)((double)place->scaleVirtualToFull[1] * y);
    float left = rect->x;
    float top = rect->y;
    float width = rect->w;
    float height = rect->h;
    ScrPlace_ApplyRect(place, &left, &top, &width, &height, rect->horzAlign, rect->vertAlign);
    return realX >= left && width + left >= realX && realY >= top && height + top >= realY;
}

// jb_mp_s: 0x102CD050. The text rect stands on its lower edge.
rectDef_s Item_CorrectedTextRect(int32_t localClientNum, const itemDef_s *item)
{
    rectDef_s rect{};
    if (item)
    {
        rect = item->textRect[localClientNum];
        if (rect.w != 0.0f)
            rect.y -= rect.h;
    }
    return rect;
}

// ---- Items ----

// jb_mp_s: 0x102CC4F0. Tests the type of the data, not of the item.
listBoxDef_s *Item_GetListBoxDef(const itemDef_s *item)
{
    if (item->dataType == ITEM_TYPE_LISTBOX)
        return item->typeData.listBox;
    UI_PrintError("Menu Error: Expecting type: ITEM_TYPE_LISTBOX\n");
    return nullptr;
}

// jb_mp_s: 0x102CC4A0
editFieldDef_s *Item_GetEditFieldDef(const itemDef_s *item)
{
    switch (item->dataType)
    {
    case ITEM_TYPE_TEXT:
    case ITEM_TYPE_EDITFIELD:
    case ITEM_TYPE_NUMERICFIELD:
    case ITEM_TYPE_SLIDER:
    case ITEM_TYPE_YESNO:
    case ITEM_TYPE_BIND:
    case ITEM_TYPE_VALIDFILEFIELD:
    case ITEM_TYPE_DECIMALFIELD:
    case ITEM_TYPE_UPREDITFIELD:
        return item->typeData.editField;
    default:
        UI_PrintError("Menu Error: Expecting type: ITEM_TYPE_EDITFIELD, ITEM_TYPE_NUMERICFIELD, "
                      "ITEM_TYPE_DECIMALFIELD, ITEM_TYPE_VALIDFILEFIELD, ITEM_TYPE_UPREDITFIELD, ITEM_TYPE_YESNO, "
                      "ITEM_TYPE_BIND, ITEM_TYPE_SLIDER, or ITEM_TYPE_TEXT\n");
        return nullptr;
    }
}

// jb_mp_s: 0x102CC110
multiDef_s *Item_GetMultiDef(const itemDef_s *item)
{
    return item->typeData.multi;
}

// jb_mp_s: 0x102CC950
bool Item_IsTextField(const itemDef_s *item)
{
    switch (item->type)
    {
    case ITEM_TYPE_EDITFIELD:
    case ITEM_TYPE_NUMERICFIELD:
    case ITEM_TYPE_VALIDFILEFIELD:
    case ITEM_TYPE_DECIMALFIELD:
    case ITEM_TYPE_UPREDITFIELD:
        return true;
    default:
        return false;
    }
}

// jb_mp_s: 0x102CC560. enableDvar is the list of values, dvarTest the dvar.
bool Item_EnableShowViaDvar(const itemDef_s *item, int32_t flag)
{
    if (!item->enableDvar || !*item->enableDvar || !item->dvarTest || !*item->dvarTest)
        return true;
    char value[1024];
    UI_StringCopy(value, uii.dvar.getString(item->dvarTest), sizeof(value));
    const char *list = item->enableDvar;
    char token[UI_MAX_TOKEN];
    while (String_Parse(&list, token, sizeof(token)))
    {
        if (token[0] == ';' && !token[1])
            continue;
        if (UI_StringEqual(value, token))
            return (flag & item->dvarFlags) != 0;
    }
    return (flag & item->dvarFlags) == 0;
}

bool Item_IsEnabled(const itemDef_s *item)
{
    return !(item->dvarFlags & (DVAR_ENABLE | DVAR_DISABLE)) || Item_EnableShowViaDvar(item, DVAR_ENABLE);
}

// jb_mp_s: 0x102CC780
bool Item_IsVisible(int32_t localClientNum, const itemDef_s *item)
{
    if (!Window_IsVisible(localClientNum, &item->window))
        return false;
    if ((item->dvarFlags & (DVAR_SHOW | DVAR_HIDE)) && !Item_EnableShowViaDvar(item, DVAR_SHOW))
        return false;
    if (item->visibleExp.numEntries && !IsExpressionTrue(localClientNum, &item->visibleExp))
    {
        if (UI_DvarInt("uiscript_debug"))
            UI_Printf(UI_CHANNEL_UI, "Item %s is hidden because its 'visible when' expression is false\n",
                item->window.name ? item->window.name : "unnamed");
        return false;
    }
    return true;
}

// jb_mp_s: 0x102CEAE0
int32_t Item_ListBox_Viewmax(const itemDef_s *item)
{
    const listBoxDef_s *listBox = Item_GetListBoxDef(item);
    if (!listBox)
        return 0;
    const bool horizontal = (item->window.staticFlags & WINDOW_HORIZONTAL) != 0;
    float size = (horizontal ? item->window.rect.w : item->window.rect.h) - 2.0f;
    if (size <= 0.0f)
        size = 0.0f;
    const float element = horizontal ? listBox->elementWidth : listBox->elementHeight;
    // SUQOS: DEVIATION - the DLL divides by 0 here, which gives 0x80000000
    return element == 0.0f ? 0 : (int32_t)((double)size / element);
}

// jb_mp_s: 0x102D4890
int32_t Item_ListBox_MaxScroll(int32_t localClientNum, const itemDef_s *item)
{
    const int32_t maxScroll = UI_FeederCount(localClientNum, item->special) - Item_ListBox_Viewmax(item) + 1;
    return maxScroll < 0 ? 0 : maxScroll;
}

// jb_mp_s: 0x102D5380
float Item_ListBox_ThumbPosition(int32_t localClientNum, const itemDef_s *item)
{
    const listBoxDef_s *listBox = Item_GetListBoxDef(item);
    if (!listBox)
        return 0.0f;
    const bool horizontal = (item->window.staticFlags & WINDOW_HORIZONTAL) != 0;
    const float size = horizontal ? item->window.rect.w : item->window.rect.h;
    const float origin = horizontal ? item->window.rect.x : item->window.rect.y;
    const int32_t maxScroll = Item_ListBox_MaxScroll(localClientNum, item);
    const float step = maxScroll > 0 ? (size - 32.0f - 2.0f - 16.0f) / (float)maxScroll : 0.0f;
    return (float)listBox->startPos[localClientNum] * step + origin + 1.0f + 16.0f;
}

// jb_mp_s: 0x102CE9C0. A slider is 96 wide, its scale 84.
float Item_Slider_ThumbPosition(const itemDef_s *item)
{
    const editFieldDef_s *edit = Item_GetEditFieldDef(item);
    if (!edit)
        return 0.0f;
    float x = item->textalignx + item->window.rect.x;
    const int32_t align = item->textAlignMode & ITEM_ALIGN_X_MASK;
    if (align)
    {
        const float free = item->window.rect.w - 96.0f;
        x += align == ITEM_ALIGN_CENTER ? free * 0.5f : free;
    }
    float value = item->dvar ? UI_DvarFloat(item->dvar) : 0.0f;
    if (value < edit->minVal)
        value = edit->minVal;
    else if (value > edit->maxVal)
        value = edit->maxVal;
    return (value - edit->minVal) / (edit->maxVal - edit->minVal) * 84.0f + 5.0f + 1.0f + x;
}

// jb_mp_s: 0x102CDE60. 0 when no entry has the value of the dvar.
static int32_t FindMultiValue(const itemDef_s *item, bool *found)
{
    *found = false;
    const multiDef_s *multi = Item_GetMultiDef(item);
    if (!multi)
        return 0;
    const char *text = uii.dvar.getString(item->dvar);
    const float value = multi->strDef ? 0.0f : (float)atof(text);
    for (int32_t i = 0; i < multi->count; ++i)
    {
        if (multi->strDef ? UI_StringEqual(text, multi->dvarStr[i]) : multi->dvarValue[i] == value)
        {
            *found = true;
            return i;
        }
    }
    return 0;
}

int32_t Item_Multi_FindDvarByValue(const itemDef_s *item)
{
    bool found;
    return FindMultiValue(item, &found);
}

// jb_mp_s: 0x102CDD80
const char *Item_Multi_Setting(const itemDef_s *item)
{
    const multiDef_s *multi = Item_GetMultiDef(item);
    if (!multi)
        return "<dvarStrList or dvarFloatList not set>";
    bool found;
    const int32_t index = FindMultiValue(item, &found);
    return found ? multi->dvarList[index] : "";
}

// jb_mp_s: 0x102CDD00
int32_t Item_DvarEnum_EnumIndex(const itemDef_s *item)
{
    const char *enumDvar = item->typeData.enumDvarName;
    if (!uii.dvar.exists(enumDvar) || uii.dvar.type(enumDvar) != UI_DVAR_ENUM)
        return 0;
    const int32_t count = uii.dvar.enumCount(enumDvar);
    const char *value = uii.dvar.getString(item->dvar);
    const int32_t number = atoi(value);
    // Every value that is not a number is 0 for atoi, so a name always gives the first entry (0x102CDD00).
    if (number >= 0 && number < count)
        return number;
    for (int32_t i = 0; i < count; ++i)
        if (UI_StringEqual(value, uii.dvar.enumString(enumDvar, i)))
            return i;
    return 0;
}

// jb_mp_s: 0x102CE020
const char *Item_DvarEnum_Setting(const itemDef_s *item)
{
    const char *enumDvar = item->typeData.enumDvarName;
    if (!enumDvar)
        return "<dvarEnumList not set>";
    if (!uii.dvar.exists(enumDvar) || uii.dvar.type(enumDvar) != UI_DVAR_ENUM)
        return "<not an enum dvar>";
    if (!uii.dvar.enumCount(enumDvar))
        return "";
    return uii.dvar.enumString(enumDvar, Item_DvarEnum_EnumIndex(item));
}

// jb_mp_s: 0x102D15C0. True when the item takes the focus. The mouse position matters for plain texts, and when
// the menu of the item is not the one in front.
bool Item_SetFocus(UiContext *dc, itemDef_s *item, float x, float y)
{
    const int32_t client = dc->localClientNum;
    if (!item || (item->window.staticFlags & WINDOW_DECORATION) || !Window_IsVisible(client, &item->window))
        return false;
    if ((item->window.dynamicFlags[client] & WINDOW_HASFOCUS) && Item_IsVisible(client, item))
    {
        if (item->onFocus)
            Item_RunScript(dc, item, item->onFocus, false);
        return true;
    }

    menuDef_t *parent = item->parent;
    if (parent && !Window_HasFocus(client, &parent->window))
    {
        const menuDef_t *focused = Menu_GetFocused(dc);
        if (focused && Rect_ContainsPoint(client, &focused->window.rect, x, y)
            && Rect_ContainsPoint(client, &parent->window.rect, x, y))
            return false;
    }
    if (!Item_IsEnabled(item) || !Item_IsVisible(client, item))
        return false;

    itemDef_s *oldFocus = Menu_ClearFocus(dc, parent);
    if (item->type != ITEM_TYPE_TEXT)
    {
        item->window.dynamicFlags[client] |= WINDOW_HASFOCUS;
        if (item->onFocus)
            Item_RunScript(dc, item, item->onFocus, false);
    }
    else
    {
        const rectDef_s textRect = Item_CorrectedTextRect(client, item);
        if (Rect_ContainsPoint(client, &textRect, x, y))
        {
            item->window.dynamicFlags[client] |= WINDOW_HASFOCUS;
        }
        else if (oldFocus)
        {
            oldFocus->window.dynamicFlags[client] |= WINDOW_HASFOCUS;
            if (oldFocus->onFocus)
                Item_RunScript(dc, oldFocus, oldFocus->onFocus, false);
        }
    }
    if (parent)
    {
        for (int32_t i = 0; i < parent->itemCount; ++i)
        {
            if (parent->items[i] == item)
            {
                parent->cursorItem[client] = i;
                break;
            }
        }
    }
    return true;
}

// ---- Menus ----

// jb_mp_s: 0x102CC260
static void Item_SetScreenCoords(int32_t localClientNum, itemDef_s *item, float x, float y, int32_t horzAlign,
    int32_t vertAlign)
{
    if (!item)
        return;
    if (item->window.border)
    {
        x += item->window.borderSize;
        y += item->window.borderSize;
    }
    rectDef_s *rect = &item->window.rect;
    *rect = item->window.rectClient;
    rect->x += x;
    rect->y += y;
    if (!rect->horzAlign && !rect->vertAlign)
    {
        rect->horzAlign = horzAlign;
        rect->vertAlign = vertAlign;
    }
    // The text rect is computed again when the text is drawn.
    item->textRect[localClientNum].w = 0.0f;
    item->textRect[localClientNum].h = 0.0f;
}

// jb_mp_s: 0x102CC390
void Menu_UpdatePosition(int32_t localClientNum, menuDef_t *menu)
{
    if (!menu)
        return;
    float x = menu->window.rect.x;
    float y = menu->window.rect.y;
    if (menu->window.border)
    {
        x += menu->window.borderSize;
        y += menu->window.borderSize;
    }
    for (int32_t i = 0; i < menu->itemCount; ++i)
        Item_SetScreenCoords(localClientNum, menu->items[i], x, y, menu->window.rect.horzAlign,
            menu->window.rect.vertAlign);
}

// jb_mp_s: 0x102CE890
bool Menu_IsVisible(UiContext *dc, menuDef_t *menu)
{
    if (!Window_IsVisible(dc->localClientNum, &menu->window))
        return false;
    const int32_t flags = menu->window.staticFlags;
    const bool ingame = uii.client.isIngame();
    if ((flags & WINDOW_HIDDEN_DURING_SCOPE) && ingame && uii.client.isScoped(dc->localClientNum))
        return false;
    if ((flags & WINDOW_HIDDEN_DURING_FLASHBANG) && ingame && uii.client.isFlashbanged())
        return false;
    if ((flags & WINDOW_HIDDEN_DURING_UI) && (uii.key.getCatchers() & UI_KEYCATCH_UI))
        return false;
    if (menu->visibleExp.numEntries && !IsExpressionTrue(dc->localClientNum, &menu->visibleExp))
    {
        if (UI_DvarInt("uiscript_debug"))
            UI_Printf(UI_CHANNEL_UI, "hiding the %s menu becuase the 'visible when' expression was false\n",
                menu->window.name ? menu->window.name : "unnamed");
        return false;
    }
    return true;
}

// jb_mp_s: 0x102CD4F0
itemDef_s *Menu_FindItemByName(menuDef_t *menu, const char *name)
{
    if (!menu || !name)
        return nullptr;
    for (int32_t i = 0; i < menu->itemCount; ++i)
        if (menu->items[i]->window.name && UI_StringEqual(name, menu->items[i]->window.name))
            return menu->items[i];
    return nullptr;
}

// name can end in "*"; then the part before it is compared, with case. Item names and groups both count.
static bool Item_MatchesName(const itemDef_s *item, const char *name)
{
    const char *star = strchr(name, '*');
    const char *const candidates[] = { item->window.name, item->window.group };
    for (const char *candidate : candidates)
    {
        if (!candidate)
            continue;
        if (star ? !strncmp(candidate, name, (size_t)(star - name)) : UI_StringEqual(candidate, name))
            return true;
    }
    return false;
}

// jb_mp_s: 0x102CD670
int32_t Menu_ItemsMatchingGroup(menuDef_t *menu, const char *name)
{
    int32_t count = 0;
    for (int32_t i = 0; i < menu->itemCount; ++i)
        count += Item_MatchesName(menu->items[i], name);
    return count;
}

// jb_mp_s: 0x102CD550
itemDef_s *Menu_GetMatchingItemByNumber(menuDef_t *menu, int32_t index, const char *name)
{
    int32_t count = 0;
    for (int32_t i = 0; i < menu->itemCount; ++i)
        if (Item_MatchesName(menu->items[i], name) && count++ == index)
            return menu->items[i];
    return nullptr;
}

// jb_mp_s: 0x102CDBA0
void Menu_ShowItemByName(int32_t localClientNum, menuDef_t *menu, const char *name, bool show)
{
    for (int32_t i = 0; i < menu->itemCount; ++i)
    {
        if (!Item_MatchesName(menu->items[i], name))
            continue;
        int32_t *flags = &menu->items[i]->window.dynamicFlags[localClientNum];
        *flags = show ? *flags | WINDOW_VISIBLE : *flags & ~(WINDOW_VISIBLE | WINDOW_HASFOCUS);
    }
}

// jb_mp_s: 0x102CDB40
void Menu_FadeItemByName(int32_t localClientNum, menuDef_t *menu, const char *name, bool fadeOut)
{
    for (int32_t i = 0; i < menu->itemCount; ++i)
    {
        if (!Item_MatchesName(menu->items[i], name))
            continue;
        int32_t *flags = &menu->items[i]->window.dynamicFlags[localClientNum];
        *flags &= ~(WINDOW_FADINGOUT | WINDOW_FADINGIN);
        *flags |= WINDOW_VISIBLE | (fadeOut ? WINDOW_FADINGOUT : WINDOW_FADINGIN);
    }
}

static int32_t Menu_FindFocusedItem(int32_t localClientNum, const menuDef_t *menu)
{
    for (int32_t i = 0; i < menu->itemCount; ++i)
        if (Window_HasFocus(localClientNum, &menu->items[i]->window))
            return i;
    return -1;
}

// jb_mp_s: 0x102CDC00. Returns the item that had the focus.
itemDef_s *Menu_ClearFocus(UiContext *dc, menuDef_t *menu)
{
    if (!menu)
        return nullptr;
    const int32_t index = Menu_FindFocusedItem(dc->localClientNum, menu);
    if (index < 0)
        return nullptr;
    itemDef_s *item = menu->items[index];
    item->window.dynamicFlags[dc->localClientNum] &= ~WINDOW_HASFOCUS;
    if (item->leaveFocus)
        Item_RunScript(dc, item, item->leaveFocus, false);
    return item;
}

// jb_mp_s: 0x102CDA80
static void Menu_GainFocusDueToOpen(UiContext *dc, menuDef_t *menu)
{
    const int32_t index = Menu_FindFocusedItem(dc->localClientNum, menu);
    if (index >= 0 && menu->items[index]->onFocus)
        Item_RunScript(dc, menu->items[index], menu->items[index]->onFocus, false);
}

// jb_mp_s: 0x102D8990. The item keeps its flag and gets the focus back with the menu.
static void Menu_LoseFocusDueToOpen(UiContext *dc, menuDef_t *menu)
{
    if (!Window_HasFocus(dc->localClientNum, &menu->window))
        return;
    menu->window.dynamicFlags[dc->localClientNum] &= ~WINDOW_HASFOCUS;
    const int32_t index = Menu_FindFocusedItem(dc->localClientNum, menu);
    if (index >= 0 && menu->items[index]->leaveFocus)
        Item_RunScript(dc, menu->items[index], menu->items[index]->leaveFocus, false);
}

// jb_mp_s: 0x102D2410
itemDef_s *Menu_SetNextCursorItem(UiContext *dc, menuDef_t *menu)
{
    int32_t *cursor = &menu->cursorItem[dc->localClientNum];
    const int32_t oldCursor = *cursor;
    bool wrapped = false;
    if (*cursor == -1)
    {
        *cursor = 0;
        wrapped = true;
    }
    while (*cursor < menu->itemCount)
    {
        ++*cursor;
        if (*cursor >= menu->itemCount)
        {
            if (wrapped)
            {
                // The cursor stays behind the last item, as in the DLL.
                return oldCursor >= 0 && oldCursor < menu->itemCount ? menu->items[oldCursor] : nullptr;
            }
            wrapped = true;
            *cursor = 0;
        }
        if (menu->itemCount && Item_SetFocus(dc, menu->items[*cursor], dc->cursorX, dc->cursorY))
            return menu->items[*cursor];
    }
    *cursor = oldCursor;
    return nullptr;
}

// jb_mp_s: 0x102D24E0
itemDef_s *Menu_SetPrevCursorItem(UiContext *dc, menuDef_t *menu)
{
    int32_t *cursor = &menu->cursorItem[dc->localClientNum];
    const int32_t oldCursor = *cursor;
    bool wrapped = false;
    if (*cursor < 0)
    {
        *cursor = menu->itemCount - 1;
        wrapped = true;
    }
    while (*cursor > -1)
    {
        --*cursor;
        if (*cursor < 0 && !wrapped)
        {
            wrapped = true;
            *cursor = menu->itemCount - 1;
        }
        if (*cursor < 0)
            break;
        if (*cursor < menu->itemCount && Item_SetFocus(dc, menu->items[*cursor], dc->cursorX, dc->cursorY))
            return menu->items[*cursor];
    }
    *cursor = oldCursor;
    return nullptr;
}

// jb_mp_s: 0x102D6F30
itemDef_s *Menu_FocusFirstSelectableItem(UiContext *dc, menuDef_t *menu)
{
    int32_t *cursor = &menu->cursorItem[dc->localClientNum];
    if (Menu_HandleMouseMove(dc, menu))
        return menu->items[*cursor];
    for (*cursor = 0; *cursor < menu->itemCount; ++*cursor)
    {
        // Item_SetFocus writes the cursor too, with the same value.
        const int32_t index = *cursor;
        if (Item_SetFocus(dc, menu->items[index], dc->cursorX, dc->cursorY))
            return menu->items[index];
        *cursor = index;
    }
    *cursor = 0;
    return nullptr;
}

// jb_mp_s: 0x102D3330
void Menu_SetFeederSelection(UiContext *dc, menuDef_t *menu, int32_t feeder, int32_t index)
{
    if (!menu)
        menu = Menu_GetFocused(dc);
    if (!menu)
        return;
    const int32_t client = dc->localClientNum;
    for (int32_t i = 0; i < menu->itemCount; ++i)
    {
        itemDef_s *item = menu->items[i];
        if (item->special != (float)feeder)
            continue;
        item->cursorPos[client] = index;
        UI_FeederSelection(client, item->special, index);
        listBoxDef_s *listBox = Item_GetListBoxDef(item);
        if (!listBox)
            continue;
        if (!index)
        {
            item->cursorPos[client] = 0;
            listBox->startPos[client] = 0;
        }
        else if (listBox->startPos[client] > index)
        {
            listBox->startPos[client] = index;
        }
    }
}

// ---- The menu stack ----

// jb_mp_s: 0x102CD280
void UI_AddMenuList(UiContext *dc, MenuList *menuList)
{
    if (!menuList)
        return;
    for (int32_t i = 0; i < menuList->menuCount; ++i)
    {
        if (dc->menuCount >= UI_MAX_MENUS)
        {
            UI_Error(UI_ERR_DROP, "\x15UI_AddMenu: \x14%s", "EXE_ERR_OUT_OF_MEMORY");
            return;
        }
        dc->Menus[dc->menuCount++] = menuList->menus[i];
    }
}

// jb_mp_s: 0x102CD4A0
menuDef_t *Menus_FindByName(UiContext *dc, const char *name)
{
    for (int32_t i = 0; i < dc->menuCount; ++i)
        if (UI_StringEqual(dc->Menus[i]->window.name, name))
            return dc->Menus[i];
    return nullptr;
}

// jb_mp_s: 0x102CD970
menuDef_t *Menu_GetFocused(UiContext *dc)
{
    for (int32_t i = dc->openMenuCount - 1; i >= 0; --i)
        if (Window_HasFocus(dc->localClientNum, &dc->menuStack[i]->window))
            return dc->menuStack[i];
    return nullptr;
}

bool Menus_MenuIsInStack(UiContext *dc, const menuDef_t *menu)
{
    for (int32_t i = dc->openMenuCount - 1; i >= 0; --i)
        if (dc->menuStack[i] == menu)
            return true;
    return false;
}

// jb_mp_s: 0x102CD380
bool Menus_AnyFullScreenVisible(UiContext *dc)
{
    for (int32_t i = dc->openMenuCount - 1; i >= 0; --i)
        if (Window_IsVisible(dc->localClientNum, &dc->menuStack[i]->window) && dc->menuStack[i]->fullScreen)
            return true;
    return false;
}

// jb_mp_s: 0x102CCAE0
static bool Menus_RemoveFromStack(UiContext *dc, const menuDef_t *menu)
{
    for (int32_t i = dc->openMenuCount - 1; i >= 0; --i)
    {
        if (dc->menuStack[i] != menu)
            continue;
        --dc->openMenuCount;
        for (; i < dc->openMenuCount; ++i)
            dc->menuStack[i] = dc->menuStack[i + 1];
        return true;
    }
    return false;
}

// jb_mp_s: 0x102D8A30
void Menus_Open(UiContext *dc, menuDef_t *menu, bool takeFocus)
{
    if (takeFocus)
        for (int32_t i = dc->openMenuCount - 1; i >= 0; --i)
            Menu_LoseFocusDueToOpen(dc, dc->menuStack[i]);
    Menus_RemoveFromStack(dc, menu);
    if (dc->openMenuCount == UI_MAX_OPEN_MENUS)
    {
        UI_Error(UI_ERR_DROP, "\x15Too many menus opened");
        return;
    }
    dc->menuStack[dc->openMenuCount++] = menu;
    int32_t *flags = &menu->window.dynamicFlags[dc->localClientNum];
    if (takeFocus)
    {
        *flags |= WINDOW_VISIBLE | WINDOW_HASFOCUS;
        Menu_GainFocusDueToOpen(dc, menu);
    }
    else
    {
        *flags |= WINDOW_VISIBLE;
    }
    if (dc->isCursorVisible)
        Menu_HandleMouseMove(dc, menu);
    if (menu->onOpen)
        Menu_RunScript(dc, menu, menu->onOpen);
    if (menu->soundName)
        uii.sound.playByName(dc->localClientNum, menu->soundName);
}

// jb_mp_s: 0x102D8B90
bool Menus_OpenByName(UiContext *dc, const char *name)
{
    if (menuDef_t *menu = Menus_FindByName(dc, name))
    {
        Menus_Open(dc, menu, true);
        return true;
    }
    UI_PrintWarning(UI_CHANNEL_UI, "Could not find menu '%s'\n", name);
    UI_Report(UI_REPORT_MENU, "%s", name);
    return false;
}

// jb_mp_s: 0x102CE070
void Menus_Close(UiContext *dc, menuDef_t *menu)
{
    const int32_t client = dc->localClientNum;
    if (Menus_MenuIsInStack(dc, menu))
    {
        if (Window_IsVisible(client, &menu->window) && menu->onClose)
            Menu_RunScript(dc, menu, menu->onClose);
        const bool hadFocus = Window_HasFocus(client, &menu->window);
        Menus_RemoveFromStack(dc, menu);
        if (hadFocus)
        {
            for (int32_t i = dc->openMenuCount - 1; i >= 0; --i)
            {
                menuDef_t *next = dc->menuStack[i];
                if (!Window_IsVisible(client, &next->window))
                    continue;
                next->window.dynamicFlags[client] |= WINDOW_HASFOCUS;
                Menu_GainFocusDueToOpen(dc, next);
                break;
            }
        }
    }
    menu->window.dynamicFlags[client] &= ~(WINDOW_VISIBLE | WINDOW_HASFOCUS);
}

// jb_mp_s: 0x102CE6F0
void Menus_CloseByName(UiContext *dc, const char *name)
{
    if (menuDef_t *menu = Menus_FindByName(dc, name))
        Menus_Close(dc, menu);
}

// jb_mp_s: 0x102CE6C0
void Menus_CloseAll(UiContext *dc)
{
    for (int32_t i = 0; i < dc->menuCount; ++i)
        Menus_Close(dc, dc->Menus[i]);
}

// jb_mp_s: 0x102CDB00
void Menus_ShowByName(UiContext *dc, const char *name)
{
    if (menuDef_t *menu = Menus_FindByName(dc, name))
        menu->window.dynamicFlags[dc->localClientNum] |= WINDOW_VISIBLE;
}

// jb_mp_s: 0x102CDB20
void Menus_HideByName(UiContext *dc, const char *name)
{
    if (menuDef_t *menu = Menus_FindByName(dc, name))
        menu->window.dynamicFlags[dc->localClientNum] &= ~(WINDOW_VISIBLE | WINDOW_HASFOCUS);
}

// jb_mp_s: 0x102CC8E0
bool Display_KeyBindPending()
{
    return ui.waitingForKey;
}

} // namespace qos
