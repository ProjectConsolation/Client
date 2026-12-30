#include "load_menu.h"

#include <cctype>

namespace qos
{

// jb_mp_s: 0x103D2410 (Load_XStringArray, without the read of the pointers)
static void Load_XStringArray(const DiskPtr *disk, const char **strings, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
        Load_XString(disk[i], &strings[i]);
}

// jb_mp_s: 0x103D73F0
static void Load_windowDef_t(windowDef_tDisk *disk, windowDef_t *window)
{
    window->rect = disk->rect;
    window->rectClient = disk->rectClient;
    window->style = disk->style;
    window->border = disk->border;
    window->ownerDraw = disk->ownerDraw;
    window->ownerDrawFlags = disk->ownerDrawFlags;
    window->borderSize = disk->borderSize;
    window->staticFlags = disk->staticFlags;
    memcpy(window->dynamicFlags, disk->dynamicFlags, sizeof(window->dynamicFlags));
    window->nextTime = disk->nextTime;
    memcpy(window->foreColor, disk->foreColor, sizeof(window->foreColor));
    memcpy(window->backColor, disk->backColor, sizeof(window->backColor));
    memcpy(window->borderColor, disk->borderColor, sizeof(window->borderColor));
    memcpy(window->outlineColor, disk->outlineColor, sizeof(window->outlineColor));

    Load_XString(disk->name, &window->name);
    Load_XString(disk->group, &window->group);
    Load_MaterialHandle(&disk->background, &window->background);
}

// jb_mp_s: 0x103D1350, 0x103CF960 (Load_ItemKeyHandlerNext)
static void Load_ItemKeyHandler(ItemKeyHandlerDisk *disk, ItemKeyHandler *handler)
{
    handler->key = disk->key;
    Load_XString(disk->action, &handler->action);
    handler->next = Load_StructInline<ItemKeyHandler, ItemKeyHandlerDisk>(disk->next, 3, 1, Load_ItemKeyHandler);
}

// jb_mp_s: 0x103D4A30
static void Load_expressionEntry(expressionEntryDisk *disk, expressionEntry *entry)
{
    entry->type = disk->type;
    if (disk->type == EET_OPERATOR)
    {
        entry->data.op = (operationEnum)disk->data.op;
        return;
    }
    const OperandDisk &operand = disk->data.operand;
    entry->data.operand.dataType = (expDataType)operand.dataType;
    if (operand.dataType == VAL_STRING)
        Load_XString(operand.internals.string, &entry->data.operand.internals.string);
    else
        entry->data.operand.internals.intVal = operand.internals.intVal; // or the bits of floatVal
}

// jb_mp_s: 0x103D58A0 (Load_expressionEntry_ptrArray). Load_statement is inlined in its callers.
static void Load_statement(const statement_sDisk &disk, statement_s *statement)
{
    statement->numEntries = disk.numEntries;
    statement->entries = nullptr;
    if (!disk.entries)
        return;
    DB_AllocStreamPos(3);
    const DiskPtr *entries = Load_Disk<DiskPtr>(disk.numEntries);
    statement->entries = (expressionEntry **)DB_AllocWide(sizeof(expressionEntry *) * (size_t)disk.numEntries);
    for (int32_t i = 0; i < disk.numEntries; ++i)
        statement->entries[i] =
            Load_StructInline<expressionEntry, expressionEntryDisk>(entries[i], 3, 1, Load_expressionEntry);
}

// jb_mp_s: 0x103D74B0
static void Load_listBoxDef_t(listBoxDef_sDisk *disk, listBoxDef_s *listBox)
{
    listBox->mousePos = disk->mousePos;
    memcpy(listBox->startPos, disk->startPos, sizeof(listBox->startPos));
    memcpy(listBox->endPos, disk->endPos, sizeof(listBox->endPos));
    listBox->drawPadding = disk->drawPadding;
    listBox->elementWidth = disk->elementWidth;
    listBox->elementHeight = disk->elementHeight;
    listBox->elementStyle = disk->elementStyle;
    listBox->numColumns = disk->numColumns;
    memcpy(listBox->columnInfo, disk->columnInfo, sizeof(listBox->columnInfo));
    listBox->notselectable = disk->notselectable;
    listBox->noScrollBars = disk->noScrollBars;
    listBox->usePaging = disk->usePaging;
    memcpy(listBox->selectBorder, disk->selectBorder, sizeof(listBox->selectBorder));
    memcpy(listBox->disableColor, disk->disableColor, sizeof(listBox->disableColor));

    Load_XString(disk->doubleClick, &listBox->doubleClick);
    Load_MaterialHandle(&disk->selectIcon, &listBox->selectIcon);
}

// jb_mp_s: 0x103D2B00
static void Load_multiDef_t(multiDef_sDisk *disk, multiDef_s *multi)
{
    memcpy(multi->dvarValue, disk->dvarValue, sizeof(multi->dvarValue));
    multi->count = disk->count;
    multi->strDef = disk->strDef;

    Load_XStringArray(disk->dvarList, multi->dvarList, 32);
    Load_XStringArray(disk->dvarStr, multi->dvarStr, 32);
}

// jb_mp_s: 0x103D7DC0
static void Load_itemDefData_t(int32_t type, DiskPtr disk, itemDefData_t *typeData)
{
    typeData->data = nullptr;
    switch (type)
    {
    case ITEM_TYPE_LISTBOX:
        typeData->listBox = Load_StructInline<listBoxDef_s, listBoxDef_sDisk>(disk, 3, 1, Load_listBoxDef_t);
        break;
    case ITEM_TYPE_TEXT:
    case ITEM_TYPE_EDITFIELD:
    case ITEM_TYPE_NUMERICFIELD:
    case ITEM_TYPE_SLIDER:
    case ITEM_TYPE_YESNO:
    case ITEM_TYPE_BIND:
    case ITEM_TYPE_VALIDFILEFIELD:
    case ITEM_TYPE_DECIMALFIELD:
    case ITEM_TYPE_UPREDITFIELD:
        typeData->editField = Load_DataInline<editFieldDef_s>(disk, 3, 1); // 0x103CF9B0
        break;
    case ITEM_TYPE_MULTI:
        typeData->multi = Load_StructInline<multiDef_s, multiDef_sDisk>(disk, 3, 1, Load_multiDef_t);
        break;
    case ITEM_TYPE_DVARENUM:
        Load_XString(disk, &typeData->enumDvarName);
        break;
    default:
        break; // the DLL reads nothing for the other types
    }
}

// jb_mp_s: 0x103D8020
static void Load_itemDef_t(itemDef_sDisk *disk, itemDef_s *item)
{
    memcpy(item->textRect, disk->textRect, sizeof(item->textRect));
    item->type = disk->type;
    item->dataType = disk->dataType;
    item->alignment = disk->alignment;
    item->fontEnum = disk->fontEnum;
    item->textAlignMode = disk->textAlignMode;
    item->textalignx = disk->textalignx;
    item->textaligny = disk->textaligny;
    item->textscale = disk->textscale;
    item->textStyle = disk->textStyle;
    item->gameMsgWindowIndex = disk->gameMsgWindowIndex;
    item->gameMsgWindowMode = disk->gameMsgWindowMode;
    item->unknown_138 = disk->unknown_138;
    item->parent = nullptr;
    item->dvarFlags = disk->dvarFlags;
    item->special = disk->special;
    memcpy(item->cursorPos, disk->cursorPos, sizeof(item->cursorPos));
    item->imageTrack = disk->imageTrack;

    Load_windowDef_t(&disk->window, &item->window);
    Load_XString(disk->text, &item->text);
    Load_XString(disk->mouseEnterText, &item->mouseEnterText);
    Load_XString(disk->mouseExitText, &item->mouseExitText);
    Load_XString(disk->mouseEnter, &item->mouseEnter);
    Load_XString(disk->mouseExit, &item->mouseExit);
    Load_XString(disk->action, &item->action);
    Load_XString(disk->onAccept, &item->onAccept);
    Load_XString(disk->onFocus, &item->onFocus);
    Load_XString(disk->leaveFocus, &item->leaveFocus);
    Load_XString(disk->dvar, &item->dvar);
    Load_XString(disk->dvarTest, &item->dvarTest);
    item->onKey = Load_StructInline<ItemKeyHandler, ItemKeyHandlerDisk>(disk->onKey, 3, 1, Load_ItemKeyHandler);
    Load_XString(disk->enableDvar, &item->enableDvar);
    Load_snd_alias_list_ptr(&disk->focusSound, &item->focusSound);
    Load_itemDefData_t(disk->type, disk->typeData, &item->typeData);
    Load_statement(disk->visibleExp, &item->visibleExp);
    Load_statement(disk->textExp, &item->textExp);
    Load_statement(disk->materialExp, &item->materialExp);
    Load_statement(disk->rectXExp, &item->rectXExp);
    Load_statement(disk->rectYExp, &item->rectYExp);
    Load_statement(disk->rectWExp, &item->rectWExp);
    Load_statement(disk->rectHExp, &item->rectHExp);
    Load_statement(disk->forecolorAExp, &item->forecolorAExp);
}

// jb_mp_s: 0x103D9D10
static itemDef_s **Load_itemDef_ptrArray(int32_t count)
{
    const DiskPtr *disk = Load_Disk<DiskPtr>(count);
    itemDef_s **items = (itemDef_s **)DB_AllocWide(sizeof(itemDef_s *) * (size_t)count);
    for (int32_t i = 0; i < count; ++i)
        items[i] = Load_StructInline<itemDef_s, itemDef_sDisk>(disk[i], 3, 1, Load_itemDef_t);
    return items;
}

// jb_mp_s: 0x103D9FA0
static void Load_menuDef_t(menuDef_t *menu)
{
    menuDef_tDisk *disk = Load_Disk<menuDef_tDisk>();
    menu->fullScreen = disk->fullScreen;
    menu->itemCount = disk->itemCount;
    menu->fontIndex = disk->fontIndex;
    memcpy(menu->cursorItem, disk->cursorItem, sizeof(menu->cursorItem));
    menu->fadeCycle = disk->fadeCycle;
    menu->fadeClamp = disk->fadeClamp;
    menu->fadeAmount = disk->fadeAmount;
    menu->fadeInAmount = disk->fadeInAmount;
    menu->blurRadius = disk->blurRadius;
    menu->imageTrack = disk->imageTrack;
    memcpy(menu->focusColor, disk->focusColor, sizeof(menu->focusColor));
    memcpy(menu->disableColor, disk->disableColor, sizeof(menu->disableColor));

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_windowDef_t(&disk->window, &menu->window);
    Load_XString(disk->font, &menu->font);
    Load_XString(disk->onOpen, &menu->onOpen);
    Load_XString(disk->onClose, &menu->onClose);
    Load_XString(disk->onESC, &menu->onESC);
    menu->onKey = Load_StructInline<ItemKeyHandler, ItemKeyHandlerDisk>(disk->onKey, 3, 1, Load_ItemKeyHandler);
    Load_statement(disk->visibleExp, &menu->visibleExp);
    Load_XString(disk->allowedBinding, &menu->allowedBinding);
    Load_XString(disk->soundName, &menu->soundName);
    Load_statement(disk->rectXExp, &menu->rectXExp);
    Load_statement(disk->rectYExp, &menu->rectYExp);
    menu->items = nullptr;
    if (disk->items)
    {
        DB_AllocStreamPos(3);
        menu->items = Load_itemDef_ptrArray(disk->itemCount);
    }
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0DC0
static menuDef_t *Load_MenuAsset(menuDef_t *loaded)
{
    menuDef_t *menu = DB_AddXAsset(ASSET_TYPE_MENU, loaded, loaded->window.name);
    // The items that were loaded, also when the registered menu is another one.
    for (int32_t i = 0; i < loaded->itemCount; ++i)
        loaded->items[i]->parent = menu;
    return menu;
}

// jb_mp_s: 0x103DA600
void Load_menuDef_ptr(DiskPtr *slot, menuDef_t **menu)
{
    Load_AssetPtr(slot, menu, Load_menuDef_t, Load_MenuAsset);
}

// jb_mp_s: 0x103DA730
static menuDef_t **Load_menuDef_ptrArray(int32_t count)
{
    DiskPtr *disk = Load_Disk<DiskPtr>(count);
    menuDef_t **menus = (menuDef_t **)DB_AllocWide(sizeof(menuDef_t *) * (size_t)count);
    for (int32_t i = 0; i < count; ++i)
        Load_menuDef_ptr(&disk[i], &menus[i]);
    return menus;
}

// jb_mp_s: 0x103DBD20
static void Load_MenuList(MenuList *menuList)
{
    const MenuListDisk *disk = Load_Disk<MenuListDisk>();
    menuList->menuCount = disk->menuCount;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &menuList->name);
    menuList->menus = nullptr;
    if (disk->menus)
    {
        DB_AllocStreamPos(3);
        menuList->menus = Load_menuDef_ptrArray(disk->menuCount);
    }
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0E40
static MenuList *Load_MenuListAsset(MenuList *menuList)
{
    return DB_AddXAsset(ASSET_TYPE_MENULIST, menuList, menuList->name);
}

// jb_mp_s: 0x103DBFE0
void Load_MenuListPtr(DiskPtr *slot, MenuList **menuList)
{
    Load_AssetPtr(slot, menuList, Load_MenuList, Load_MenuListAsset);
}

// jb_mp_s: 0x103D1270
static void Load_LocalizeEntry(LocalizeEntry *localize)
{
    const LocalizeEntryDisk *disk = Load_Disk<LocalizeEntryDisk>();
    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->value, &localize->value);
    Load_XString(disk->name, &localize->name);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0D70
static LocalizeEntry *Load_LocalizeEntryAsset(LocalizeEntry *localize)
{
    return DB_AddXAsset(ASSET_TYPE_LOCALIZE_ENTRY, localize, localize->name);
}

// jb_mp_s: 0x103D2A30
void Load_LocalizeEntryPtr(DiskPtr *slot, LocalizeEntry **localize)
{
    Load_AssetPtr(slot, localize, Load_LocalizeEntry, Load_LocalizeEntryAsset);
}

// jb_mp_s: 0x103D1170
static void Load_RawFile(RawFile *rawFile)
{
    const RawFileDisk *disk = Load_Disk<RawFileDisk>();
    rawFile->len = disk->len;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &rawFile->name);
    rawFile->buffer = Load_DataInline<char>(disk->buffer, 0, disk->len + 1);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0C30
static RawFile *Load_RawFileAsset(RawFile *rawFile)
{
    return DB_AddXAsset(ASSET_TYPE_RAWFILE, rawFile, rawFile->name);
}

// jb_mp_s: 0x103D2960
void Load_RawFilePtr(DiskPtr *slot, RawFile **rawFile)
{
    Load_AssetPtr(slot, rawFile, Load_RawFile, Load_RawFileAsset);
}

// jb_mp_s: 0x103D28A0
static void Load_StringTable(StringTableDisk *disk, StringTable *table)
{
    table->columnCount = disk->columnCount;
    table->rowCount = disk->rowCount;
    Load_XString(disk->name, &table->name);
    table->values = nullptr;
    if (disk->values)
    {
        DB_AllocStreamPos(3);
        const int32_t count = disk->rowCount * disk->columnCount;
        const DiskPtr *values = Load_Disk<DiskPtr>(count);
        table->values = (const char **)DB_AllocWide(sizeof(const char *) * (size_t)count);
        Load_XStringArray(values, table->values, count);
    }
}

// jb_mp_s: 0x103E0BE0
static StringTable *Load_StringTableAsset(StringTable *table)
{
    return DB_AddXAsset(ASSET_TYPE_STRINGTABLE, table, table->name);
}

// Unlike the other assets it is read into the current block, and an offset names the table and not a slot.
// jb_mp_s: 0x103D3E70
void Load_StringTablePtr(DiskPtr *slot, StringTable **table)
{
    const DiskPtr value = *slot;
    *table = Load_StructPtr<StringTable, StringTableDisk>(value, 3, 1, Load_StringTable);
    if (value == DISK_PTR_INLINE)
        *table = Load_StringTableAsset(*table);
    DB_SetPointer(slot, *table);
}

static const char *const g_operatorNames[NUM_OPERATORS] = {
    "NOOP", ")", "*", "/", "%", "+", "-", "!", "<", "<=", ">", ">=", "==", "!=", "&&", "||", "(", ",", "sin", "cos",
    "min", "max", "milliseconds", "dvarint", "dvarbool", "dvarfloat", "dvarstring", "stat", "ui_active", "flashbanged",
    "scoped", "scoreboard_visible", "inkillcam", "player", "selecting_location", "team", "otherteam", "marinesfield",
    "opforfield", "menuisopen", "writingdata", "inlobby", "inprivateparty", "privatepartyhost",
    "privatepartyhostinlobby", "aloneinparty", "adsjavelin", "weaplockblink", "weapattacktop", "weapattackdirect",
    "secondsastime", "tablelookup", "localvarint", "localvarbool", "localvarfloat", "localvarstring", "friendsonline",
};

static void Dump_String(FILE *out, const char *indent, const char *label, const char *string)
{
    if (string)
        fprintf(out, "%s%s \"%s\"\n", indent, label, string);
}

// Materials and sounds start with their name.
static void Dump_AssetName(FILE *out, const char *indent, const char *label, const void *asset)
{
    if (asset)
        Dump_String(out, indent, label, *(const char *const *)asset);
}

static void Dump_Color(FILE *out, const char *indent, const char *label, const float *color)
{
    if (color[0] || color[1] || color[2] || color[3])
        fprintf(out, "%s%s %g %g %g %g\n", indent, label, color[0], color[1], color[2], color[3]);
}

static void Dump_Rect(FILE *out, const char *indent, const char *label, const rectDef_s &rect)
{
    fprintf(out, "%s%s %g %g %g %g align %d %d\n", indent, label, rect.x, rect.y, rect.w, rect.h, rect.horzAlign,
        rect.vertAlign);
}

static void Dump_Statement(FILE *out, const char *indent, const char *label, const statement_s &statement)
{
    if (!statement.numEntries && !statement.entries)
        return;
    fprintf(out, "%s%s (%d)", indent, label, statement.numEntries);
    for (int32_t i = 0; statement.entries && i < statement.numEntries; ++i)
    {
        const expressionEntry *entry = statement.entries[i];
        if (!entry)
        {
            fputs(" <null>", out);
        }
        else if (entry->type == EET_OPERATOR)
        {
            const uint32_t op = (uint32_t)entry->data.op;
            fprintf(out, " %s", op < NUM_OPERATORS ? g_operatorNames[op] : "<bad operator>");
        }
        else
        {
            const Operand &operand = entry->data.operand;
            if (entry->type != EET_OPERAND)
                fprintf(out, " <bad entry type %d>", entry->type);
            if (operand.dataType == VAL_INT)
                fprintf(out, " %d", operand.internals.intVal);
            else if (operand.dataType == VAL_FLOAT)
                fprintf(out, " %gf", operand.internals.floatVal);
            else if (operand.dataType == VAL_STRING)
                fprintf(out, " \"%s\"", operand.internals.string ? operand.internals.string : "<null>");
            else
                fprintf(out, " <bad operand type %d>", operand.dataType);
        }
    }
    fputc('\n', out);
}

static void Dump_KeyHandlers(FILE *out, const char *indent, const ItemKeyHandler *handler)
{
    for (; handler; handler = handler->next)
        fprintf(out, "%sonKey %d \"%s\"\n", indent, handler->key, handler->action ? handler->action : "<null>");
}

static void Dump_Window(FILE *out, const char *indent, const windowDef_t &window)
{
    Dump_Rect(out, indent, "rect", window.rect);
    Dump_Rect(out, indent, "rectClient", window.rectClient);
    Dump_String(out, indent, "group", window.group);
    fprintf(out, "%sstyle %d border %d borderSize %g ownerDraw %d ownerDrawFlags 0x%X staticFlags 0x%X\n", indent,
        window.style, window.border, window.borderSize, window.ownerDraw, window.ownerDrawFlags, window.staticFlags);
    fprintf(out, "%sdynamicFlags 0x%X 0x%X 0x%X 0x%X nextTime %d\n", indent, window.dynamicFlags[0],
        window.dynamicFlags[1], window.dynamicFlags[2], window.dynamicFlags[3], window.nextTime);
    Dump_Color(out, indent, "foreColor", window.foreColor);
    Dump_Color(out, indent, "backColor", window.backColor);
    Dump_Color(out, indent, "borderColor", window.borderColor);
    Dump_Color(out, indent, "outlineColor", window.outlineColor);
    Dump_AssetName(out, indent, "background", window.background);
}

static void Dump_ItemData(FILE *out, const char *indent, const itemDef_s &item)
{
    if (!item.typeData.data)
        return;
    if (item.type == ITEM_TYPE_LISTBOX)
    {
        const listBoxDef_s &listBox = *item.typeData.listBox;
        fprintf(out, "%slistBox element %g x %g style %d padding %d notselectable %d noScrollBars %d usePaging %d\n",
            indent, listBox.elementWidth, listBox.elementHeight, listBox.elementStyle, listBox.drawPadding,
            listBox.notselectable, listBox.noScrollBars, listBox.usePaging);
        fprintf(out, "%s%d columns", indent, listBox.numColumns);
        for (int32_t i = 0; i < listBox.numColumns && i < 16; ++i)
        {
            const columnInfo_s &column = listBox.columnInfo[i];
            fprintf(out, " (pos %d width %d maxChars %d align %d)", column.pos, column.width, column.maxChars,
                column.alignment);
        }
        fputc('\n', out);
        Dump_String(out, indent, "doubleClick", listBox.doubleClick);
        Dump_Color(out, indent, "selectBorder", listBox.selectBorder);
        Dump_Color(out, indent, "disableColor", listBox.disableColor);
        Dump_AssetName(out, indent, "selectIcon", listBox.selectIcon);
    }
    else if (item.type == ITEM_TYPE_MULTI)
    {
        const multiDef_s &multi = *item.typeData.multi;
        fprintf(out, "%smulti count %d strDef %d\n", indent, multi.count, multi.strDef);
        for (int32_t i = 0; i < multi.count && i < 32; ++i)
        {
            fprintf(out, "%s  \"%s\" = ", indent, multi.dvarList[i] ? multi.dvarList[i] : "<null>");
            if (multi.strDef)
                fprintf(out, "\"%s\"\n", multi.dvarStr[i] ? multi.dvarStr[i] : "<null>");
            else
                fprintf(out, "%g\n", multi.dvarValue[i]);
        }
    }
    else if (item.type == ITEM_TYPE_DVARENUM)
    {
        Dump_String(out, indent, "enumDvarName", item.typeData.enumDvarName);
    }
    else
    {
        const editFieldDef_s &edit = *item.typeData.editField;
        fprintf(out, "%seditField min %g max %g def %g range %g maxChars %d gotoNext %d maxPaintChars %d offset %d\n",
            indent, edit.minVal, edit.maxVal, edit.defVal, edit.range, edit.maxChars, edit.maxCharsGotoNext,
            edit.maxPaintChars, edit.paintOffset);
    }
}

static void Dump_Item(FILE *out, int32_t index, const itemDef_s &item)
{
    const char *indent = "      ";
    fprintf(out, "    item %d \"%s\" type %d dataType %d\n", index, item.window.name ? item.window.name : "", item.type,
        item.dataType);
    Dump_Window(out, indent, item.window);
    Dump_String(out, indent, "text", item.text);
    fprintf(out, "%salignment %d font %d textAlignMode %d textAlign %g %g textScale %g textStyle %d\n", indent,
        item.alignment, item.fontEnum, item.textAlignMode, item.textalignx, item.textaligny, item.textscale,
        item.textStyle);
    if (item.type == ITEM_TYPE_GAME_MESSAGE_WINDOW)
        fprintf(out, "%sgameMsgWindow index %d mode %d\n", indent, item.gameMsgWindowIndex, item.gameMsgWindowMode);
    if (item.unknown_138)
        fprintf(out, "%sunknown_138 0x%X\n", indent, item.unknown_138);
    Dump_String(out, indent, "mouseEnterText", item.mouseEnterText);
    Dump_String(out, indent, "mouseExitText", item.mouseExitText);
    Dump_String(out, indent, "mouseEnter", item.mouseEnter);
    Dump_String(out, indent, "mouseExit", item.mouseExit);
    Dump_String(out, indent, "action", item.action);
    Dump_String(out, indent, "onAccept", item.onAccept);
    Dump_String(out, indent, "onFocus", item.onFocus);
    Dump_String(out, indent, "leaveFocus", item.leaveFocus);
    Dump_String(out, indent, "dvar", item.dvar);
    Dump_String(out, indent, "dvarTest", item.dvarTest);
    Dump_KeyHandlers(out, indent, item.onKey);
    Dump_String(out, indent, "enableDvar", item.enableDvar);
    Dump_AssetName(out, indent, "focusSound", item.focusSound);
    fprintf(out, "%sdvarFlags 0x%X special %g imageTrack %d\n", indent, item.dvarFlags, item.special, item.imageTrack);
    Dump_ItemData(out, indent, item);
    Dump_Statement(out, indent, "visibleExp", item.visibleExp);
    Dump_Statement(out, indent, "textExp", item.textExp);
    Dump_Statement(out, indent, "materialExp", item.materialExp);
    Dump_Statement(out, indent, "rectXExp", item.rectXExp);
    Dump_Statement(out, indent, "rectYExp", item.rectYExp);
    Dump_Statement(out, indent, "rectWExp", item.rectWExp);
    Dump_Statement(out, indent, "rectHExp", item.rectHExp);
    Dump_Statement(out, indent, "forecolorAExp", item.forecolorAExp);
}

static void Dump_Menu(const void *asset, FILE *out)
{
    const menuDef_t &menu = *(const menuDef_t *)asset;
    const char *indent = "  ";
    Dump_Window(out, indent, menu.window);
    Dump_String(out, indent, "font", menu.font);
    fprintf(out, "%sfullScreen %d fontIndex %d cursorItem %d %d %d %d imageTrack %d\n", indent, menu.fullScreen,
        menu.fontIndex, menu.cursorItem[0], menu.cursorItem[1], menu.cursorItem[2], menu.cursorItem[3],
        menu.imageTrack);
    fprintf(out, "%sfade cycle %d clamp %g amount %g inAmount %g blurRadius %g\n", indent, menu.fadeCycle,
        menu.fadeClamp, menu.fadeAmount, menu.fadeInAmount, menu.blurRadius);
    Dump_String(out, indent, "onOpen", menu.onOpen);
    Dump_String(out, indent, "onClose", menu.onClose);
    Dump_String(out, indent, "onESC", menu.onESC);
    Dump_KeyHandlers(out, indent, menu.onKey);
    Dump_String(out, indent, "allowedBinding", menu.allowedBinding);
    Dump_String(out, indent, "soundName", menu.soundName);
    Dump_Color(out, indent, "focusColor", menu.focusColor);
    Dump_Color(out, indent, "disableColor", menu.disableColor);
    Dump_Statement(out, indent, "visibleExp", menu.visibleExp);
    Dump_Statement(out, indent, "rectXExp", menu.rectXExp);
    Dump_Statement(out, indent, "rectYExp", menu.rectYExp);
    fprintf(out, "%s%d items\n", indent, menu.itemCount);
    for (int32_t i = 0; menu.items && i < menu.itemCount; ++i)
        if (menu.items[i])
            Dump_Item(out, i, *menu.items[i]);
}

static void Dump_MenuList(const void *asset, FILE *out)
{
    const MenuList &menuList = *(const MenuList *)asset;
    fprintf(out, "  %d menus\n", menuList.menuCount);
    for (int32_t i = 0; menuList.menus && i < menuList.menuCount; ++i)
    {
        const menuDef_t *menu = menuList.menus[i];
        fprintf(out, "    \"%s\" %d items\n", menu && menu->window.name ? menu->window.name : "<null>",
            menu ? menu->itemCount : 0);
    }
}

static void Dump_Localize(const void *asset, FILE *out)
{
    const LocalizeEntry &localize = *(const LocalizeEntry *)asset;
    fprintf(out, "  %s = \"%s\"\n", localize.name, localize.value ? localize.value : "<null>");
}

static void Dump_RawFile(const void *asset, FILE *out)
{
    const RawFile &rawFile = *(const RawFile *)asset;
    fprintf(out, "  %s, %d bytes: ", rawFile.name, rawFile.len);
    for (int32_t i = 0; rawFile.buffer && i < rawFile.len && i < 120; ++i)
    {
        const uint8_t c = (uint8_t)rawFile.buffer[i];
        if (c == '\r' || c == '\n')
            break;
        fputc(isprint(c) || c == '\t' ? c : '.', out);
    }
    fputs(rawFile.buffer && rawFile.buffer[rawFile.len] ? " <no 0 at the end>\n" : "\n", out);
}

static void Dump_StringTable(const void *asset, FILE *out)
{
    const StringTable &table = *(const StringTable *)asset;
    fprintf(out, "  %d columns, %d rows\n", table.columnCount, table.rowCount);
    for (int32_t row = 0; table.values && row < table.rowCount; ++row)
    {
        fputs("   ", out);
        for (int32_t column = 0; column < table.columnCount; ++column)
        {
            const char *value = table.values[row * table.columnCount + column];
            fprintf(out, " [%s]", value ? value : "<null>");
        }
        fputc('\n', out);
    }
}

void Dump_RegisterMenu()
{
    DB_SetDumpFunction(ASSET_TYPE_MENULIST, Dump_MenuList);
    DB_SetDumpFunction(ASSET_TYPE_MENU, Dump_Menu);
    DB_SetDumpFunction(ASSET_TYPE_LOCALIZE_ENTRY, Dump_Localize);
    DB_SetDumpFunction(ASSET_TYPE_RAWFILE, Dump_RawFile);
    DB_SetDumpFunction(ASSET_TYPE_STRINGTABLE, Dump_StringTable);
}

} // namespace qos
