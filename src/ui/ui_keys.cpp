// Keys and mouse.

#include "ui_local.h"

#include "client/cl_keys.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

inline constexpr float SCROLLBAR_SIZE = 16.0f;
inline constexpr int32_t SCROLL_TIME_START = 500;
inline constexpr int32_t SCROLL_TIME_ADJUST = 150;
inline constexpr int32_t SCROLL_TIME_ADJUSTOFFSET = 40;
inline constexpr int32_t SCROLL_TIME_FLOOR = 20;
inline constexpr int32_t DOUBLE_CLICK_DELAY = 300;

static bool IsMouseKey(int32_t key)
{
    return key == K_MOUSE1 || key == K_MOUSE2 || key == K_MOUSE3;
}

static int32_t Clamp(int32_t value, int32_t maximum)
{
    if (value >= maximum)
        value = maximum;
    return value <= 0 ? 0 : value;
}

static bool CursorIsOver(const UiContext *dc, const rectDef_s *rect)
{
    return Rect_ContainsPoint(dc->localClientNum, rect, dc->cursorX, dc->cursorY);
}

// jb_mp_s: 0x102CDF20
static bool Item_AcceptsKey(const UiContext *dc, const itemDef_s *item, int32_t key)
{
    if (!Window_HasFocus(dc->localClientNum, &item->window))
        return false;
    return !IsMouseKey(key) || (dc->isCursorVisible && CursorIsOver(dc, &item->window.rect));
}

// jb_mp_s: 0x102CC930, 0x102CC910
static bool IsDecreaseKey(int32_t key)
{
    return key == K_LEFTARROW || key == K_PGUP;
}

static bool IsIncreaseKey(int32_t key)
{
    return key == K_RIGHTARROW || key == K_PGDN;
}

// jb_mp_s: 0x102CD130
static int32_t NextEntry(int32_t current, int32_t key, int32_t count)
{
    if (!count)
        return 0;
    if (key == K_MOUSE1 || key == K_MOUSE3 || key == K_ENTER || IsIncreaseKey(key))
        return (current + 1) % count;
    if (key == K_MOUSE2 || IsDecreaseKey(key))
        return (current + count - 1) % count;
    return current;
}

// ---- List boxes ----

// jb_mp_s: 0x102D3E20
void Item_ListBox_SetCursorPos(int32_t localClientNum, itemDef_s *item, int32_t cursorPos, int32_t viewmax)
{
    listBoxDef_s *listBox = Item_GetListBoxDef(item);
    if (!listBox)
        return;
    item->cursorPos[localClientNum] = cursorPos;
    int32_t *startPos = &listBox->startPos[localClientNum];
    if (*startPos > cursorPos)
        *startPos = cursorPos;
    if (*startPos <= cursorPos - viewmax)
        *startPos = cursorPos - viewmax + 1;
    UI_FeederSelection(localClientNum, item->special, cursorPos);
}

// jb_mp_s: 0x102D4190
static void Item_ListBox_Scroll(int32_t client, itemDef_s *item, int32_t maxScroll, int32_t lastEntry, int32_t viewmax,
    int32_t delta)
{
    listBoxDef_s *listBox = item->typeData.listBox;
    if (listBox->notselectable)
        listBox->startPos[client] = Clamp(listBox->startPos[client] + delta, maxScroll);
    else
        Item_ListBox_SetCursorPos(client, item, Clamp(item->cursorPos[client] + delta, lastEntry), viewmax);
}

// jb_mp_s: 0x102D4220
static void Item_ListBox_Page(int32_t client, itemDef_s *item, int32_t maxScroll, int32_t lastEntry, int32_t viewmax,
    int32_t delta)
{
    listBoxDef_s *listBox = item->typeData.listBox;
    listBox->startPos[client] = Clamp(listBox->startPos[client] + delta, maxScroll);
    if (!listBox->notselectable)
        Item_ListBox_SetCursorPos(client, item, Clamp(item->cursorPos[client] + delta, lastEntry), viewmax);
}

// jb_mp_s: 0x102D5810. Which part of the scroll bar is under the point.
static int32_t Item_ListBox_OverLB(int32_t client, const itemDef_s *item, float x, float y)
{
    const listBoxDef_s *listBox = Item_GetListBoxDef(item);
    if (!listBox)
        return 0;
    const rectDef_s &box = item->window.rect;
    const bool horizontal = (item->window.staticFlags & WINDOW_HORIZONTAL) != 0;
    rectDef_s rect = box;
    rect.w = SCROLLBAR_SIZE;
    rect.h = SCROLLBAR_SIZE;
    if (horizontal)
        rect.y = box.y + box.h - SCROLLBAR_SIZE;
    else
        rect.x = box.x + box.w - SCROLLBAR_SIZE;
    float *position = horizontal ? &rect.x : &rect.y;
    float *length = horizontal ? &rect.w : &rect.h;
    const float origin = horizontal ? box.x : box.y;
    const float size = horizontal ? box.w : box.h;

    if (Rect_ContainsPoint(client, &rect, x, y))
        return WINDOW_LB_LEFTARROW;
    *position = origin + size - SCROLLBAR_SIZE;
    if (Rect_ContainsPoint(client, &rect, x, y))
        return WINDOW_LB_RIGHTARROW;
    const float thumb = Item_ListBox_ThumbPosition(client, item);
    *position = thumb;
    if (Rect_ContainsPoint(client, &rect, x, y))
        return WINDOW_LB_THUMB;
    *position = origin + SCROLLBAR_SIZE;
    *length = thumb - *position;
    if (Rect_ContainsPoint(client, &rect, x, y))
        return WINDOW_LB_PGUP;
    *position = thumb + SCROLLBAR_SIZE;
    *length = origin + size - SCROLLBAR_SIZE; // the DLL has the lower end here, not the length
    return Rect_ContainsPoint(client, &rect, x, y) ? WINDOW_LB_PGDN : 0;
}

// jb_mp_s: 0x102D66F0
static void Item_ListBox_MouseEnter(int32_t client, itemDef_s *item, float x, float y)
{
    listBoxDef_s *listBox = Item_GetListBoxDef(item);
    if (!listBox)
        return;
    int32_t *flags = &item->window.dynamicFlags[client];
    *flags &= ~WINDOW_LB_MASK;
    *flags |= Item_ListBox_OverLB(client, item, x, y);
    if (*flags & WINDOW_LB_MASK)
        return;
    rectDef_s rect = item->window.rect;
    float row;
    if (item->window.staticFlags & WINDOW_HORIZONTAL)
    {
        if (listBox->elementStyle != 1)
            return;
        rect.w -= (float)listBox->drawPadding;
        rect.h -= SCROLLBAR_SIZE;
        if (!Rect_ContainsPoint(client, &rect, x, y))
            return;
        row = (x - rect.x) / listBox->elementWidth;
    }
    else
    {
        rect.w -= SCROLLBAR_SIZE;
        rect.h -= (float)listBox->drawPadding;
        if (!Rect_ContainsPoint(client, &rect, x, y))
            return;
        row = (y - 2.0f - rect.y) / listBox->elementHeight;
    }
    // The next lower whole number, as the DLL makes it.
    int32_t entry = (int32_t)std::nearbyint(row - 0.4999999990686774) + listBox->startPos[client];
    if (listBox->endPos[client] < entry)
        entry = listBox->endPos[client];
    listBox->mousePos = entry;
}

// The click on an entry
static void Item_ListBox_Select(UiContext *dc, itemDef_s *item)
{
    const int32_t client = dc->localClientNum;
    listBoxDef_s *listBox = item->typeData.listBox;
    if (item->special == 25.0f)
    {
        UI_OverrideCursorPos(client, item);
        UI_FeederSelection(client, item->special, item->cursorPos[client]);
    }
    if (item->special == 28.0f
        && (!uii.party.canUsePlaylist(client, false) || !uii.party.canUsePlaylist(client, true)))
        return;
    int32_t *cursorPos = &item->cursorPos[client];
    if (dc->realTime < ui.lastListBoxClickTime && listBox->doubleClick && *cursorPos == listBox->mousePos
        && *cursorPos >= listBox->startPos[client] && *cursorPos < listBox->endPos[client])
        Item_RunScript(dc, item, listBox->doubleClick, false);
    ui.lastListBoxClickTime = dc->realTime + DOUBLE_CLICK_DELAY;
    if (*cursorPos == listBox->mousePos)
        return;
    if (*cursorPos < 0 || listBox->mousePos < UI_FeederCount(client, item->special))
        *cursorPos = listBox->mousePos;
    UI_FeederSelection(client, item->special, *cursorPos);
}

// jb_mp_s: 0x102D4DC0
static bool Item_ListBox_HandleKey(UiContext *dc, itemDef_s *item, int32_t key)
{
    const int32_t client = dc->localClientNum;
    const bool cursorOver = dc->isCursorVisible && CursorIsOver(dc, &item->window.rect);
    listBoxDef_s *listBox = Item_GetListBoxDef(item);
    if (!listBox)
        return false;
    const int32_t count = UI_FeederCount(client, item->special);
    const int32_t lastEntry = count > 0 ? count - 1 : 0;
    const int32_t flags = item->window.dynamicFlags[client];
    if (!cursorOver || !(flags & WINDOW_HASFOCUS))
        return false;
    UI_OverrideCursorPos(client, item);
    const int32_t maxScroll = Item_ListBox_MaxScroll(client, item);
    const int32_t viewmax = Item_ListBox_Viewmax(item);
    int32_t *startPos = &listBox->startPos[client];

    if (item->window.staticFlags & WINDOW_HORIZONTAL)
    {
        if (key == K_LEFTARROW || key == K_KP_LEFTARROW)
        {
            Item_ListBox_Scroll(client, item, maxScroll, lastEntry, viewmax, -1);
            return true;
        }
        if (key == K_RIGHTARROW || key == K_KP_RIGHTARROW)
        {
            Item_ListBox_Scroll(client, item, maxScroll, lastEntry, viewmax, 1);
            return true;
        }
    }
    else
    {
        if (key == K_UPARROW || key == K_KP_UPARROW || key == K_MWHEELUP)
        {
            Item_ListBox_Scroll(client, item, maxScroll, lastEntry, viewmax, -1);
            return true;
        }
        if (key == K_DOWNARROW || key == K_KP_DOWNARROW || key == K_MWHEELDOWN)
        {
            Item_ListBox_Scroll(client, item, maxScroll, lastEntry, viewmax, 1);
            return true;
        }
    }

    switch (key)
    {
    case K_MOUSE1:
    case K_MOUSE2:
        if (flags & WINDOW_LB_LEFTARROW)
            *startPos = *startPos - 1 <= 0 ? 0 : *startPos - 1;
        else if (flags & WINDOW_LB_RIGHTARROW)
            *startPos = *startPos + 1 >= maxScroll ? maxScroll : *startPos + 1;
        else if (flags & WINDOW_LB_PGUP)
            *startPos = *startPos - viewmax <= 0 ? 0 : *startPos - viewmax;
        else if (flags & WINDOW_LB_PGDN)
            *startPos = *startPos + viewmax >= maxScroll ? maxScroll : *startPos + viewmax;
        else if (!(flags & WINDOW_LB_THUMB))
            Item_ListBox_Select(dc, item);
        return true;
    case K_HOME:
    case K_KP_HOME:
        Script_FeederTop(dc, item);
        return true;
    case K_END:
    case K_KP_END:
        Script_FeederBottom(dc, item);
        return true;
    case K_PGUP:
    case K_KP_PGUP:
        Item_ListBox_Page(client, item, maxScroll, lastEntry, viewmax, -viewmax);
        return true;
    case K_PGDN:
    case K_KP_PGDN:
        Item_ListBox_Page(client, item, maxScroll, lastEntry, viewmax, viewmax);
        return true;
    default:
        break;
    }
    for (const ItemKeyHandler *handler = item->onKey; handler; handler = handler->next)
    {
        if (handler->key == key)
        {
            Item_RunScript(dc, item, handler->action, false);
            return true;
        }
    }
    return false;
}

// ---- Holding the mouse button ----

static void Capture_RepeatScroll(UiContext *dc)
{
    if (dc->realTime > ui.captureNextScrollTime)
    {
        Item_ListBox_HandleKey(dc, ui.captureItem, ui.captureScrollKey);
        ui.captureNextScrollTime = dc->realTime + ui.captureAdjustValue;
    }
    if (dc->realTime > ui.captureNextAdjustTime)
    {
        ui.captureNextAdjustTime = dc->realTime + SCROLL_TIME_ADJUST;
        if (ui.captureAdjustValue > SCROLL_TIME_FLOOR)
            ui.captureAdjustValue -= SCROLL_TIME_ADJUSTOFFSET;
    }
}

// jb_mp_s: 0x102D57C0
static void Scroll_ListBox_AutoFunc(UiContext *dc)
{
    Capture_RepeatScroll(dc);
}

// jb_mp_s: 0x102D5580
static void Scroll_ListBox_ThumbFunc(UiContext *dc)
{
    if (!dc->isCursorVisible)
        return;
    itemDef_s *item = ui.captureItem;
    listBoxDef_s *listBox = Item_GetListBoxDef(item);
    if (!listBox)
        return;
    const bool horizontal = (item->window.staticFlags & WINDOW_HORIZONTAL) != 0;
    const float cursor = horizontal ? dc->cursorX : dc->cursorY;
    float *start = horizontal ? &ui.captureXStart : &ui.captureYStart;
    if (cursor != *start)
    {
        const float origin = (horizontal ? item->window.rect.x : item->window.rect.y) + SCROLLBAR_SIZE + 1.0f;
        const float size = (horizontal ? item->window.rect.w : item->window.rect.h) - SCROLLBAR_SIZE * 2.0f - 2.0f;
        const int32_t maxScroll = Item_ListBox_MaxScroll(dc->localClientNum, item);
        int32_t position = (int32_t)(((double)cursor - origin - 8.0) * maxScroll
            / ((double)size - SCROLLBAR_SIZE));
        if (position < 0)
            position = 0;
        else if (position > maxScroll)
            position = maxScroll;
        listBox->startPos[dc->localClientNum] = position;
        *start = cursor;
    }
    else if (horizontal)
    {
        return;
    }
    Capture_RepeatScroll(dc);
}

// jb_mp_s: 0x102D3420
static void Item_Slider_SetValueFromCursor(UiContext *dc, itemDef_s *item)
{
    const editFieldDef_s *edit = Item_GetEditFieldDef(item);
    if (!edit)
        return;
    float x = item->textalignx + item->window.rect.x;
    const int32_t align = item->textAlignMode & ITEM_ALIGN_X_MASK;
    if (align)
    {
        const float free = item->window.rect.w - 96.0f;
        x += align == ITEM_ALIGN_CENTER ? free * 0.5f : free;
    }
    x = x + 5.0f + 1.0f;
    float width = 84.0f;
    float y = 0.0f;
    float height = 0.0f;
    const ScreenPlacement *place = &scrPlaceView[dc->localClientNum];
    ScrPlace_ApplyRect(place, &x, &y, &width, &height, item->window.rect.horzAlign, item->window.rect.vertAlign);
    const float cursorX = cg_hudSplitscreenOffsetsUseScale ? cg_hudSplitscreenScale * dc->cursorX : dc->cursorX;
    float offset = place->scaleVirtualToFull[0] * cursorX - x;
    if (offset >= width)
        offset = width;
    if (offset <= 0.0f)
        offset = 0.0f;
    const float value = offset / width * (edit->maxVal - edit->minVal) + edit->minVal;
    if (item->dvar)
        uii.dvar.set(item->dvar, va_ui("%g", value));
}

// jb_mp_s: 0x102D4170
static void Scroll_Slider_ThumbFunc(UiContext *dc)
{
    Item_Slider_SetValueFromCursor(dc, ui.captureItem);
}

// jb_mp_s: 0x102CF6C0
static bool Item_Slider_IsOverThumb(int32_t client, const itemDef_s *item, float x, float y)
{
    rectDef_s rect = item->window.rect;
    rect.x = Item_Slider_ThumbPosition(item) - 5.0f;
    rect.y -= 2.0f;
    rect.w = 10.0f;
    rect.h = 20.0f;
    return Rect_ContainsPoint(client, &rect, x, y);
}

// jb_mp_s: 0x102D65D0
static void Item_StartCapture(UiContext *dc, itemDef_s *item, int32_t key)
{
    const int32_t client = dc->localClientNum;
    if (item->type == ITEM_TYPE_LISTBOX)
    {
        const int32_t part = Item_ListBox_OverLB(client, item, dc->cursorX, dc->cursorY);
        if (part & (WINDOW_LB_LEFTARROW | WINDOW_LB_RIGHTARROW))
        {
            ui.captureNextScrollTime = dc->realTime + SCROLL_TIME_START;
            ui.captureNextAdjustTime = dc->realTime + SCROLL_TIME_ADJUST;
            ui.captureAdjustValue = SCROLL_TIME_START;
            ui.captureScrollDirection = (part & WINDOW_LB_LEFTARROW) != 0;
            ui.captureFunc = Scroll_ListBox_AutoFunc;
        }
        else if (part & WINDOW_LB_THUMB)
        {
            ui.captureXStart = dc->cursorX;
            ui.captureYStart = dc->cursorY;
            ui.captureFunc = Scroll_ListBox_ThumbFunc;
        }
        else
        {
            return;
        }
    }
    else if (item->type == ITEM_TYPE_SLIDER && Item_Slider_IsOverThumb(client, item, dc->cursorX, dc->cursorY))
    {
        ui.captureXStart = dc->cursorX;
        ui.captureYStart = dc->cursorY;
        ui.captureFunc = Scroll_Slider_ThumbFunc;
    }
    else
    {
        return;
    }
    ui.captureScrollKey = key;
    ui.captureItem = item;
    ui.itemCapture = item;
}

// ---- Items with a dvar ----

// jb_mp_s: 0x102D3FC0
static bool Item_Slider_HandleKey(UiContext *dc, itemDef_s *item, int32_t key)
{
    if (!Item_AcceptsKey(dc, item, key))
        return false;
    if (IsMouseKey(key))
    {
        Item_Slider_SetValueFromCursor(dc, item);
        return true;
    }
    const editFieldDef_s *edit = Item_GetEditFieldDef(item);
    if (!edit)
        return false;
    const float step = (edit->maxVal - edit->minVal) * 0.05f;
    float value = UI_DvarFloat(item->dvar);
    if (IsDecreaseKey(key))
    {
        value -= step;
        if (value < edit->minVal)
            value = edit->minVal;
    }
    else if (IsIncreaseKey(key))
    {
        value += step;
        if (value > edit->maxVal)
            value = edit->maxVal;
    }
    else
    {
        return false;
    }
    uii.dvar.set(item->dvar, va_ui("%g", value));
    return true;
}

// jb_mp_s: 0x102D3D70
static bool Item_YesNo_HandleKey(UiContext *dc, itemDef_s *item, int32_t key)
{
    if (!item->dvar || !Item_AcceptsKey(dc, item, key))
        return false;
    if (!IsMouseKey(key) && key != K_ENTER && !IsDecreaseKey(key) && !IsIncreaseKey(key))
        return false;
    uii.dvar.set(item->dvar, UI_DvarInt(item->dvar) ? "0" : "1");
    return true;
}

// jb_mp_s: 0x102D3CB0
static bool Item_Multi_HandleKey(UiContext *dc, itemDef_s *item, int32_t key)
{
    const multiDef_s *multi = Item_GetMultiDef(item);
    if (!multi || !Item_AcceptsKey(dc, item, key))
        return false;
    const int32_t current = Item_Multi_FindDvarByValue(item);
    const int32_t next = NextEntry(current, key, multi->count);
    if (next == current)
        return false;
    uii.dvar.set(item->dvar, multi->strDef ? multi->dvarStr[next] : va_ui("%g", multi->dvarValue[next]));
    return true;
}

// jb_mp_s: 0x102D3C30
static bool Item_DvarEnum_HandleKey(UiContext *dc, itemDef_s *item, int32_t key)
{
    if (!Item_AcceptsKey(dc, item, key))
        return false;
    const char *enumDvar = item->typeData.enumDvarName;
    const int32_t current = Item_DvarEnum_EnumIndex(item);
    const bool isEnum = enumDvar && uii.dvar.exists(enumDvar) && uii.dvar.type(enumDvar) == UI_DVAR_ENUM;
    const int32_t next = NextEntry(current, key, isEnum ? uii.dvar.enumCount(enumDvar) : 0);
    if (next == current)
        return false;
    uii.dvar.set(item->dvar, va_ui("%i", next));
    return true;
}

// jb_mp_s: 0x102D3040. The first click or Enter waits for a key; Escape gives up; Delete unbinds.
static bool Item_Bind_HandleKey(UiContext *dc, itemDef_s *item, int32_t key, bool down)
{
    if (!ui.waitingForKey)
    {
        const bool clicked = key == K_MOUSE1 && dc->isCursorVisible && CursorIsOver(dc, &item->window.rect);
        if (!down || (!clicked && key != K_ENTER))
            return false;
        ui.waitingForKey = true;
        ui.bindItem = item;
        return true;
    }
    if (!ui.bindItem)
        return false;
    if ((key & UI_KEY_CHAR) || key == '`')
        return true;
    if (key != K_ESCAPE)
    {
        const int32_t client = dc->localClientNum;
        int32_t keys[2];
        const int32_t count = Key_GetCommandAssignment(client, item->dvar, keys);
        if (key == K_BACKSPACE || count == 2)
            for (int32_t oldKey : keys)
                if (oldKey != -1)
                    uii.key.setBinding(client, oldKey, "");
        if (key != K_BACKSPACE)
            uii.key.setBinding(client, key, item->dvar);
    }
    ui.waitingForKey = false;
    return true;
}

// ---- Text fields ----

static bool IsColorCode(const char *text)
{
    return text[0] == '^' && text[1] && text[1] != '^' && text[1] >= '0' && text[1] <= '9';
}

// jb_mp_s: 0x102CC160. Moves over characters that are seen: a color code counts nothing.
static int32_t Item_GetCursorPosOffset(int32_t client, const itemDef_s *item, const char *text, int32_t delta)
{
    int32_t position = item->cursorPos[client];
    if (delta > 0)
    {
        for (;;)
        {
            while (IsColorCode(&text[position]))
                position += 2;
            if (!text[position] || !delta)
                break;
            ++position;
            --delta;
        }
        return position;
    }
    while (position && delta)
    {
        if (position >= 2 && IsColorCode(&text[position - 2]))
        {
            position -= 2;
        }
        else
        {
            --position;
            ++delta;
        }
    }
    return position;
}

// jb_mp_s: 0x102CE940
static void Item_TextField_AdjustPaintOffset(int32_t client, itemDef_s *item, const char *text)
{
    editFieldDef_s *edit = Item_GetEditFieldDef(item);
    if (!edit)
        return;
    int32_t position = item->cursorPos[client];
    if (edit->paintOffset <= position)
    {
        if (!edit->maxPaintChars)
            return;
        position = Item_GetCursorPosOffset(client, item, text, -edit->maxPaintChars);
        if (edit->paintOffset >= position)
            return;
    }
    edit->paintOffset = position;
}

// jb_mp_s: 0x102CE980
void Item_TextField_BeginEdit(int32_t localClientNum, itemDef_s *item)
{
    if (editFieldDef_s *edit = Item_GetEditFieldDef(item))
        edit->paintOffset = 0;
    item->cursorPos[localClientNum] = 0;
    ui.editingField = true;
    ui.editItem = item;
    uii.key.setOverstrikeMode(localClientNum, true);
}

static void Item_TextField_MoveTo(UiContext *dc, itemDef_s *next)
{
    if (next && Item_IsTextField(next))
        ui.editItem = next;
}

// The field can only hold what the dvar takes, so the text is read again after each change.
static void Item_TextField_SetText(const itemDef_s *item, char (&text)[1024])
{
    uii.dvar.set(item->dvar, text);
    UI_StringCopy(text, uii.dvar.getString(item->dvar), sizeof(text));
}

// jb_mp_s: 0x10273D30
static bool IsValidFileChar(int32_t c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

// jb_mp_s: 0x102D3600. False: the edit is over.
static bool Item_TextField_HandleKey(UiContext *dc, int32_t key)
{
    itemDef_s *item = ui.editItem;
    const int32_t client = dc->localClientNum;
    editFieldDef_s *edit = item ? Item_GetEditFieldDef(item) : nullptr;
    if (!edit || !item->dvar)
        return false;
    char text[1024];
    memset(text, 0, sizeof(text));
    UI_StringCopy(text, uii.dvar.getString(item->dvar), sizeof(text));
    int32_t length = (int32_t)strlen(text);
    if (edit->maxChars && length > edit->maxChars)
    {
        length = edit->maxChars;
        text[length] = 0;
    }
    int32_t *cursorPos = &item->cursorPos[client];
    if (*cursorPos > length) // SUQOS: DEVIATION - the DLL reads and writes behind the text
        *cursorPos = length;

    if (key & UI_KEY_CHAR)
    {
        key &= ~UI_KEY_CHAR;
        if (key == 8) // Ctrl+H, the character of Backspace
        {
            if (*cursorPos > 0)
                memmove(&text[*cursorPos - 1], &text[*cursorPos], (size_t)(length - *cursorPos + 1));
            Item_TextField_SetText(item, text);
            *cursorPos = Item_GetCursorPosOffset(client, item, text, -1);
            Item_TextField_AdjustPaintOffset(client, item, text);
            return true;
        }
        if ((item->type == ITEM_TYPE_VALIDFILEFIELD && !IsValidFileChar(key)) || key < ' ' || key == '@')
            return true;
        if (item->type == ITEM_TYPE_NUMERICFIELD && (key < '0' || key > '9'))
            return false;
        if (item->type == ITEM_TYPE_DECIMALFIELD)
        {
            const int32_t separator = uii.sys.decimalSeparator();
            if ((key < '0' || key > '9') && key != separator)
                return false;
            if (key == separator)
                key = '.';
        }
        if (item->type == ITEM_TYPE_UPREDITFIELD)
            key = toupper(key);

        if (!uii.key.getOverstrikeMode(client))
        {
            if (length >= 255 || (edit->maxChars && length >= edit->maxChars))
                return true;
            memmove(&text[*cursorPos + 1], &text[*cursorPos], (size_t)(length - *cursorPos + 1));
        }
        else if (edit->maxChars && *cursorPos >= edit->maxChars)
        {
            if (edit->maxCharsGotoNext)
                Item_TextField_MoveTo(dc, Menu_SetNextCursorItem(dc, item->parent));
            return true;
        }
        text[*cursorPos] = (char)key;
        Item_TextField_SetText(item, text);
        *cursorPos = Item_GetCursorPosOffset(client, item, text, 1);
        Item_TextField_AdjustPaintOffset(client, item, text);
        if (edit->maxChars && *cursorPos >= edit->maxChars && edit->maxCharsGotoNext)
        {
            itemDef_s *next = Menu_SetNextCursorItem(dc, item->parent);
            if (next)
                next->cursorPos[client] = 0;
            Item_TextField_MoveTo(dc, next);
        }
    }
    else
    {
        switch (key)
        {
        case K_DEL:
        case K_KP_DEL:
            if (*cursorPos < length)
            {
                memmove(&text[*cursorPos], &text[*cursorPos + 1], (size_t)(length - *cursorPos));
                uii.dvar.set(item->dvar, text);
            }
            return true;
        case K_RIGHTARROW:
        case K_KP_RIGHTARROW:
            *cursorPos = Item_GetCursorPosOffset(client, item, text, 1);
            Item_TextField_AdjustPaintOffset(client, item, text);
            return true;
        case K_LEFTARROW:
        case K_KP_LEFTARROW:
            *cursorPos = Item_GetCursorPosOffset(client, item, text, -1);
            Item_TextField_AdjustPaintOffset(client, item, text);
            return true;
        case K_HOME:
        case K_KP_HOME:
            *cursorPos = 0;
            edit->paintOffset = 0;
            return true;
        case K_END:
        case K_KP_END:
            *cursorPos = length;
            Item_TextField_AdjustPaintOffset(client, item, text);
            return true;
        case K_INS:
        case K_KP_INS:
            uii.key.setOverstrikeMode(client, !uii.key.getOverstrikeMode(client));
            return true;
        default:
            break;
        }
    }

    if (key == K_TAB || key == K_DOWNARROW || key == K_KP_DOWNARROW)
        Item_TextField_MoveTo(dc, Menu_SetNextCursorItem(dc, item->parent));
    if (key == K_UPARROW || key == K_KP_UPARROW)
        Item_TextField_MoveTo(dc, Menu_SetPrevCursorItem(dc, item->parent));
    if ((key == K_ENTER || key == K_KP_ENTER) && item->onAccept)
        Item_RunScript(dc, item, item->onAccept, false);
    return key != K_ENTER && key != K_KP_ENTER && key != K_ESCAPE;
}

// ---- Items ----

// jb_mp_s: 0x102CC8F0
static void Item_Action(UiContext *dc, itemDef_s *item)
{
    if (item)
        Item_RunScript(dc, item, item->action, false);
}

static void *Item_GetMovie(const itemDef_s *item)
{
    return UI_DvarBool("sf_enable") && item->text ? uii.movie.find(item->text) : nullptr;
}

// jb_mp_s: 0x102D6920. True when the item used the key; then its action runs.
static bool Item_HandleKey(UiContext *dc, itemDef_s *item, int32_t key, bool down)
{
    if (ui.itemCapture)
    {
        ui.itemCapture = nullptr;
        ui.captureFunc = nullptr;
    }
    else if (down && IsMouseKey(key))
    {
        Item_StartCapture(dc, item, key);
    }
    if (!down && item->type != ITEM_TYPE_SCALEFORM)
        return false;
    switch (item->type)
    {
    case ITEM_TYPE_LISTBOX:
        return Item_ListBox_HandleKey(dc, item, key);
    case ITEM_TYPE_SLIDER:
        return item->dvar && Item_Slider_HandleKey(dc, item, key);
    case ITEM_TYPE_YESNO:
        return Item_YesNo_HandleKey(dc, item, key);
    case ITEM_TYPE_MULTI:
        return Item_Multi_HandleKey(dc, item, key);
    case ITEM_TYPE_DVARENUM:
        return Item_DvarEnum_HandleKey(dc, item, key);
    case ITEM_TYPE_BIND:
        return Item_Bind_HandleKey(dc, item, key, down);
    case ITEM_TYPE_SCALEFORM: // 0x102CE7F0
    {
        void *movie = Item_GetMovie(item);
        return movie && uii.movie.keyEvent(movie, key, down);
    }
    default:
        return false;
    }
}

// jb_mp_s: 0x102D6AA0
static void Item_MouseEnter(UiContext *dc, itemDef_s *item, float x, float y)
{
    const int32_t client = dc->localClientNum;
    const rectDef_s textRect = Item_CorrectedTextRect(client, item);
    if (!Item_IsEnabled(item) || !Item_IsVisible(client, item))
        return;
    int32_t *flags = &item->window.dynamicFlags[client];
    const int32_t oldFlags = *flags;
    const bool overText = Rect_ContainsPoint(client, &textRect, x, y);
    if (overText && !(oldFlags & WINDOW_MOUSEOVERTEXT))
    {
        Item_RunScript(dc, item, item->mouseEnterText, false);
        *flags |= WINDOW_MOUSEOVERTEXT;
    }
    else if (!overText && (oldFlags & WINDOW_MOUSEOVERTEXT))
    {
        Item_RunScript(dc, item, item->mouseExitText, false);
        *flags &= ~WINDOW_MOUSEOVERTEXT;
    }
    if (!(oldFlags & WINDOW_MOUSEOVER))
    {
        Item_RunScript(dc, item, item->mouseEnter, false);
        *flags |= WINDOW_MOUSEOVER;
    }
    if (!overText && item->type == ITEM_TYPE_LISTBOX)
        Item_ListBox_MouseEnter(client, item, x, y);
}

// jb_mp_s: 0x102CD1C0
static void Item_MouseLeave(UiContext *dc, itemDef_s *item)
{
    int32_t *flags = &item->window.dynamicFlags[dc->localClientNum];
    if (*flags & WINDOW_MOUSEOVERTEXT)
    {
        Item_RunScript(dc, item, item->mouseExitText, false);
        *flags &= ~WINDOW_MOUSEOVERTEXT;
    }
    Item_RunScript(dc, item, item->mouseExit, false);
    *flags &= ~(WINDOW_LB_LEFTARROW | WINDOW_LB_RIGHTARROW);
}

// ---- Menus ----

static bool Window_IsShown(int32_t client, const windowDef_t *window)
{
    return (window->dynamicFlags[client] & (WINDOW_VISIBLE | WINDOW_FORCED_VISIBLE)) != 0;
}

// A plain text is only hit on its letters.
static bool Item_IsHit(int32_t client, const itemDef_s *item, float x, float y)
{
    if (item->type != ITEM_TYPE_TEXT || !item->text)
        return true;
    const rectDef_s textRect = Item_CorrectedTextRect(client, item);
    return Rect_ContainsPoint(client, &textRect, x, y);
}

// jb_mp_s: 0x102D6C30. True when an item took the focus. The first round lets the items go that the mouse left,
// the second one enters; the last items of the menu lie on top.
bool Menu_HandleMouseMove(UiContext *dc, menuDef_t *menu)
{
    const int32_t client = dc->localClientNum;
    if (!dc->isCursorVisible || !menu || !Window_IsShown(client, &menu->window) || ui.itemCapture
        || ui.waitingForKey)
        return false;
    const float x = dc->cursorX;
    const float y = dc->cursorY;
    itemDef_s *focusItem = nullptr;
    bool focusSet = false;
    for (int32_t round = 0; round < 2; ++round)
    {
        for (int32_t i = menu->itemCount - 1; i >= 0; --i)
        {
            itemDef_s *item = menu->items[i];
            if (!Window_IsShown(client, &item->window) || !Item_IsEnabled(item))
                continue;
            if ((item->dvarFlags & (DVAR_SHOW | DVAR_HIDE)) && !Item_EnableShowViaDvar(item, DVAR_SHOW))
                continue;
            if (!Item_IsVisible(client, item))
                continue;
            if (!focusItem && Window_HasFocus(client, &item->window))
                focusItem = item;
            if (!Rect_ContainsPoint(client, &item->window.rect, x, y))
            {
                if (item->window.dynamicFlags[client] & WINDOW_MOUSEOVER)
                {
                    Item_MouseLeave(dc, item);
                    item->window.dynamicFlags[client] &= ~WINDOW_MOUSEOVER;
                }
                continue;
            }
            if (round != 1 || !Item_IsHit(client, item, x, y))
                continue;
            if (item->type == ITEM_TYPE_SCALEFORM) // 0x102CE840
            {
                if (void *movie = Item_GetMovie(item))
                    uii.movie.mouseMove(movie, x, y);
                continue;
            }
            const int32_t flags = item->window.dynamicFlags[client];
            if (!(flags & WINDOW_VISIBLE) || (flags & WINDOW_FADINGOUT))
                continue;
            Item_MouseEnter(dc, item, x, y);
            if (focusSet)
                continue;
            if (fabsf(x - dc->lastCursorX) < 0.5f && fabsf(y - dc->lastCursorY) < 0.5f)
                return false;
            if (focusItem != item)
            {
                focusSet = Item_SetFocus(dc, item, x, y);
                if (focusSet)
                    focusItem = item;
            }
        }
    }
    return focusSet;
}

// jb_mp_s: 0x102D6FD0
void Display_MouseMove(UiContext *dc)
{
    menuDef_t *focused = Menu_GetFocused(dc);
    if (focused && (focused->window.staticFlags & WINDOW_POPUP))
    {
        Menu_HandleMouseMove(dc, focused);
        return;
    }
    for (int32_t i = dc->openMenuCount - 1; i >= 0 && i < dc->openMenuCount; --i)
        if (Menu_HandleMouseMove(dc, dc->menuStack[i]) || (i < dc->openMenuCount && dc->menuStack[i]->fullScreen))
            break;
}

// jb_mp_s: 0x102CD880
static bool Menu_OverActiveItem(int32_t client, menuDef_t *menu, float x, float y)
{
    if (!menu || !Window_IsShown(client, &menu->window) || !Rect_ContainsPoint(client, &menu->window.rect, x, y))
        return false;
    for (int32_t i = 0; i < menu->itemCount; ++i)
    {
        const itemDef_s *item = menu->items[i];
        if (Window_IsShown(client, &item->window) && !(item->window.staticFlags & WINDOW_DECORATION)
            && Rect_ContainsPoint(client, &item->window.rect, x, y) && Item_IsHit(client, item, x, y))
            return true;
    }
    return false;
}

// jb_mp_s: 0x102D7040. A click beside the menu in front goes to the menu that lies there.
static void Menus_HandleOOBClick(UiContext *dc, menuDef_t *menu, int32_t key, bool down)
{
    const int32_t client = dc->localClientNum;
    if (down && (menu->window.staticFlags & WINDOW_OUTOFBOUNDSCLICK))
    {
        if (Window_IsVisible(client, &menu->window) && menu->onClose)
            Menu_RunScript(dc, menu, menu->onClose);
        menu->window.dynamicFlags[client] &= ~(WINDOW_VISIBLE | WINDOW_HASFOCUS);
    }
    for (int32_t i = dc->openMenuCount - 1; i >= 0; --i)
    {
        menuDef_t *other = dc->menuStack[i];
        if (!Menu_OverActiveItem(client, other, dc->cursorX, dc->cursorY))
            continue;
        for (int32_t j = dc->openMenuCount - 1; j >= 0; --j)
            dc->menuStack[j]->window.dynamicFlags[client] &= ~WINDOW_HASFOCUS;
        other->window.dynamicFlags[client] |= WINDOW_VISIBLE | WINDOW_HASFOCUS;
        Display_MouseMove(dc);
        Menu_HandleMouseMove(dc, other);
        Menu_HandleKey(dc, other, key, down);
        break;
    }
    for (int32_t i = 0; i < dc->menuCount; ++i)
        if (Window_IsShown(client, &dc->Menus[i]->window))
            return;
    uii.key.setCatchers(uii.key.getCatchers() & ~UI_KEYCATCH_UI);
    uii.key.clearStates(client);
    uii.dvar.set("cl_paused", "0");
}

static const char *FindKeyHandler(const ItemKeyHandler *handler, int32_t key)
{
    for (; handler; handler = handler->next)
        if (handler->key == key)
            return handler->action;
    return nullptr;
}

// jb_mp_s: 0x102D1460. "execKey" of the menu, then of the item with the focus and of all decorations.
static bool Menu_CheckOnKey(UiContext *dc, menuDef_t *menu, int32_t key)
{
    const int32_t client = dc->localClientNum;
    if (const char *action = FindKeyHandler(menu->onKey, key))
    {
        Menu_RunScript(dc, menu, action);
        return true;
    }
    for (int32_t i = 0; i < menu->itemCount; ++i)
    {
        const itemDef_s *item = menu->items[i];
        const int32_t flags = item->window.dynamicFlags[client];
        if (!(flags & WINDOW_VISIBLE)
            || (!(flags & WINDOW_HASFOCUS) && !(item->window.staticFlags & WINDOW_DECORATION)))
            continue;
        if (!Item_IsVisible(client, item) || !Item_IsEnabled(item))
            continue;
        if (const char *action = FindKeyHandler(item->onKey, key))
        {
            Menu_RunScript(dc, menu, action);
            return true;
        }
    }
    return false;
}

static void StopEditing()
{
    ui.editingField = false;
    ui.editItem = nullptr;
}

static void Menu_HandleClick(UiContext *dc, itemDef_s *item)
{
    const int32_t client = dc->localClientNum;
    if (item->type != ITEM_TYPE_TEXT)
    {
        if (!CursorIsOver(dc, &item->window.rect))
            return;
        if (Item_IsTextField(item))
            Item_TextField_BeginEdit(client, item);
        else
            Item_Action(dc, item);
        return;
    }
    const rectDef_s textRect = Item_CorrectedTextRect(client, item);
    if (CursorIsOver(dc, &textRect))
        Item_Action(dc, item);
}

// jb_mp_s: 0x102D7210
void Menu_HandleKey(UiContext *dc, menuDef_t *menu, int32_t key, bool down)
{
    static bool inHandler;
    const int32_t client = dc->localClientNum;

    if (ui.waitingForKey && down)
    {
        if (ui.bindItem)
            Item_Bind_HandleKey(dc, ui.bindItem, key, down);
        return;
    }
    if (ui.editingField && down)
    {
        if (!Item_TextField_HandleKey(dc, key))
        {
            StopEditing();
            return;
        }
        if (!IsMouseKey(key))
            return;
        StopEditing();
        Display_MouseMove(dc);
    }
    if (!menu)
        return;

    if (down)
    {
        if (!(key & UI_KEY_CHAR) && menu->allowedBinding)
        {
            const char *binding = uii.key.getBinding(client, key);
            if (binding && UI_StringEqual(binding, menu->allowedBinding))
            {
                uii.sys.executeNow(client, uii.client.controllerIndex(client), binding);
                return;
            }
        }
        if (!(menu->window.staticFlags & WINDOW_POPUP) && !menu->fullScreen
            && !CursorIsOver(dc, &menu->window.rect) && !inHandler && IsMouseKey(key))
        {
            inHandler = true;
            Menus_HandleOOBClick(dc, menu, key, down);
            inHandler = false;
            return;
        }
    }

    // The last item with the focus; without one the movie gets the keys.
    itemDef_s *item = nullptr;
    for (int32_t i = 0; i < menu->itemCount; ++i)
        if (Item_IsVisible(client, menu->items[i]) && Window_HasFocus(client, &menu->items[i]->window))
            item = menu->items[i];
    for (int32_t i = 0; i < menu->itemCount && !item; ++i)
        if (menu->items[i]->type == ITEM_TYPE_SCALEFORM)
            item = menu->items[i];

    if ((key == K_MWHEELDOWN || key == K_MWHEELUP)
        && !(item && (item->type == ITEM_TYPE_LISTBOX || item->type == ITEM_TYPE_SCALEFORM)))
        return;
    if (item && Item_HandleKey(dc, item, key, down))
    {
        Item_RunScript(dc, item, item->action, false);
        return;
    }
    if (!down)
        return;
    if (key >= 1 && key <= 255 && Menu_CheckOnKey(dc, menu, key))
        return;
    const char *binding = uii.key.getBinding(0, key & ~UI_KEY_CHAR);
    if (binding && UI_StringEqual(binding, "TakeScreenshot"))
        uii.sys.addCommand(client, "screenshot 1\n");

    switch (key)
    {
    case K_TAB:
    case K_DOWNARROW:
    case K_RIGHTARROW:
    case K_KP_DOWNARROW:
    case K_MWHEELDOWN:
        Menu_SetNextCursorItem(dc, menu);
        break;
    case K_UPARROW:
    case K_LEFTARROW:
    case K_KP_UPARROW:
    case K_MWHEELUP:
        Menu_SetPrevCursorItem(dc, menu);
        break;
    case K_ENTER:
    case K_KP_ENTER:
    case K_MOUSE3:
        if (!item)
            break;
        if (Item_IsTextField(item))
        {
            item->cursorPos[client] = 0;
            ui.editingField = true;
            ui.editItem = item;
            uii.key.setOverstrikeMode(client, true);
        }
        else
        {
            Item_Action(dc, item);
        }
        break;
    case K_ESCAPE:
        if (!ui.waitingForKey && menu->onESC)
            Menu_RunScript(dc, menu, menu->onESC);
        break;
    case K_F11:
        if (UI_DvarBool("developer"))
            ui.debugMode = !ui.debugMode;
        break;
    case K_MOUSE1:
    case K_MOUSE2:
        if (item)
            Menu_HandleClick(dc, item);
        break;
    default:
        break;
    }
}

} // namespace qos
