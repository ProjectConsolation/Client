#pragma once

// Menus, localized strings, raw files and string tables.
// Offsets in comments are those of the 32-bit struct.

#include "zone_assets.h"

#include <cstddef>

namespace qos
{

struct rectDef_s
{
    float x;
    float y;
    float w;
    float h;
    int32_t horzAlign;
    int32_t vertAlign;
};
static_assert(sizeof(rectDef_s) == 24);

// Arrays of 4 hold one value for each local client.
struct windowDef_tDisk
{
    DiskPtr name;
    rectDef_s rect;
    rectDef_s rectClient;
    DiskPtr group;
    int32_t style;
    int32_t border;
    int32_t ownerDraw;
    int32_t ownerDrawFlags;
    float borderSize;
    int32_t staticFlags;
    int32_t dynamicFlags[4];
    int32_t nextTime;
    float foreColor[4];
    float backColor[4];
    float borderColor[4];
    float outlineColor[4];
    DiskPtr background;
};
static_assert(sizeof(windowDef_tDisk) == 168);

struct windowDef_t
{
    const char *name;
    rectDef_s rect;
    rectDef_s rectClient;
    const char *group;
    int32_t style;
    int32_t border;
    int32_t ownerDraw;
    int32_t ownerDrawFlags;
    float borderSize;
    int32_t staticFlags;
    int32_t dynamicFlags[4];
    int32_t nextTime;
    float foreColor[4];
    float backColor[4];
    float borderColor[4];
    float outlineColor[4];
    Material *background;
};

struct ItemKeyHandlerDisk
{
    int32_t key;
    DiskPtr action;
    DiskPtr next;
};
static_assert(sizeof(ItemKeyHandlerDisk) == 12);

struct ItemKeyHandler
{
    int32_t key;
    const char *action;
    ItemKeyHandler *next;
};

// The order of the DLL's operator names at 0x1055AA18. It is not the list of CoD4.
enum operationEnum : int32_t
{
    OP_NOOP = 0,
    OP_RIGHTPAREN = 1,
    OP_MULTIPLY = 2,
    OP_DIVIDE = 3,
    OP_MODULUS = 4,
    OP_ADD = 5,
    OP_SUBTRACT = 6,
    OP_NOT = 7,
    OP_LESSTHAN = 8,
    OP_LESSTHANEQUALTO = 9,
    OP_GREATERTHAN = 10,
    OP_GREATERTHANEQUALTO = 11,
    OP_EQUALS = 12,
    OP_NOTEQUAL = 13,
    OP_AND = 14,
    OP_OR = 15,
    OP_LEFTPAREN = 16,
    OP_COMMA = 17,
    OP_SIN = 18, // the first function
    OP_COS = 19,
    OP_MIN = 20,
    OP_MAX = 21,
    OP_MILLISECONDS = 22,
    OP_DVARINT = 23,
    OP_DVARBOOL = 24,
    OP_DVARFLOAT = 25,
    OP_DVARSTRING = 26,
    OP_STAT = 27,
    OP_UIACTIVE = 28,
    OP_FLASHBANGED = 29,
    OP_SCOPED = 30,
    OP_SCOREBOARDVISIBLE = 31,
    OP_INKILLCAM = 32,
    OP_PLAYERFIELD = 33,
    OP_SELECTINGLOCATION = 34,
    OP_TEAMFIELD = 35,
    OP_OTHERTEAMFIELD = 36,
    OP_MARINESFIELD = 37,
    OP_OPFORFIELD = 38,
    OP_MENUISOPEN = 39,
    OP_WRITINGDATA = 40,
    OP_INLOBBY = 41,
    OP_INPRIVATEPARTY = 42,
    OP_PRIVATEPARTYHOST = 43,
    OP_PRIVATEPARTYHOSTINLOBBY = 44,
    OP_ALONEINPARTY = 45,
    OP_ADSJAVELIN = 46,
    OP_WEAPLOCKBLINK = 47,
    OP_WEAPATTACKTOP = 48,
    OP_WEAPATTACKDIRECT = 49,
    OP_SECONDSASTIME = 50,
    OP_TABLELOOKUP = 51,
    OP_LOCALVARINT = 52,
    OP_LOCALVARBOOL = 53,
    OP_LOCALVARFLOAT = 54,
    OP_LOCALVARSTRING = 55,
    OP_FRIENDSONLINE = 56,
    NUM_OPERATORS = 57,
};

enum expDataType : int32_t
{
    VAL_INT = 0,
    VAL_FLOAT = 1,
    VAL_STRING = 2,
};

enum expressionEntryType : int32_t
{
    EET_OPERATOR = 0,
    EET_OPERAND = 1,
};

union operandInternalDataUnionDisk
{
    int32_t intVal;
    float floatVal;
    DiskPtr string;
};

struct OperandDisk
{
    int32_t dataType; // expDataType
    operandInternalDataUnionDisk internals;
};

union entryInternalDataDisk
{
    int32_t op; // operationEnum
    OperandDisk operand;
};

struct expressionEntryDisk
{
    int32_t type; // expressionEntryType
    entryInternalDataDisk data;
};
static_assert(sizeof(expressionEntryDisk) == 12);

union operandInternalDataUnion
{
    int32_t intVal;
    float floatVal;
    const char *string;
};

struct Operand
{
    expDataType dataType;
    operandInternalDataUnion internals;
};

union entryInternalData
{
    operationEnum op;
    Operand operand;
};

struct expressionEntry
{
    int32_t type; // expressionEntryType
    entryInternalData data;
};

struct statement_sDisk
{
    int32_t numEntries;
    DiskPtr entries;
};
static_assert(sizeof(statement_sDisk) == 8);

struct statement_s
{
    int32_t numEntries;
    expressionEntry **entries;
};

struct columnInfo_s
{
    int32_t pos;
    int32_t width;
    int32_t maxChars;
    int32_t alignment;
};
static_assert(sizeof(columnInfo_s) == 16);

struct listBoxDef_sDisk
{
    int32_t mousePos;
    int32_t startPos[4];
    int32_t endPos[4];
    int32_t drawPadding;
    float elementWidth;
    float elementHeight;
    int32_t elementStyle;
    int32_t numColumns;
    columnInfo_s columnInfo[16];
    DiskPtr doubleClick;
    int32_t notselectable;
    int32_t noScrollBars;
    int32_t usePaging;
    float selectBorder[4];
    float disableColor[4];
    DiskPtr selectIcon;
};
static_assert(sizeof(listBoxDef_sDisk) == 364);
static_assert(offsetof(listBoxDef_sDisk, doubleClick) == 312);
static_assert(offsetof(listBoxDef_sDisk, selectIcon) == 360);

struct listBoxDef_s
{
    int32_t mousePos;
    int32_t startPos[4];
    int32_t endPos[4];
    int32_t drawPadding;
    float elementWidth;
    float elementHeight;
    int32_t elementStyle;
    int32_t numColumns;
    columnInfo_s columnInfo[16];
    const char *doubleClick;
    int32_t notselectable;
    int32_t noScrollBars;
    int32_t usePaging;
    float selectBorder[4];
    float disableColor[4];
    Material *selectIcon;
};

struct editFieldDef_s
{
    float minVal;
    float maxVal;
    float defVal;
    float range;
    int32_t maxChars;
    int32_t maxCharsGotoNext;
    int32_t maxPaintChars;
    int32_t paintOffset;
};
static_assert(sizeof(editFieldDef_s) == 32);

struct multiDef_sDisk
{
    DiskPtr dvarList[32];
    DiskPtr dvarStr[32];
    float dvarValue[32];
    int32_t count;
    int32_t strDef;
};
static_assert(sizeof(multiDef_sDisk) == 392);

struct multiDef_s
{
    const char *dvarList[32]; // the texts that are shown
    const char *dvarStr[32];  // the values when strDef is set
    float dvarValue[32];      // the values when it is not
    int32_t count;
    int32_t strDef;
};

// The types that Item_Paint (0x102D7820), Item_HandleKey and the loader know.
enum itemType_t : int32_t
{
    ITEM_TYPE_TEXT = 0,
    ITEM_TYPE_BUTTON = 1,
    ITEM_TYPE_EDITFIELD = 4,
    ITEM_TYPE_LISTBOX = 6,
    ITEM_TYPE_OWNERDRAW = 8,
    ITEM_TYPE_NUMERICFIELD = 9,
    ITEM_TYPE_SLIDER = 10,
    ITEM_TYPE_YESNO = 11,
    ITEM_TYPE_MULTI = 12,
    ITEM_TYPE_DVARENUM = 13,
    ITEM_TYPE_BIND = 14,
    ITEM_TYPE_VALIDFILEFIELD = 16,
    ITEM_TYPE_DECIMALFIELD = 17,
    ITEM_TYPE_UPREDITFIELD = 18,
    ITEM_TYPE_GAME_MESSAGE_WINDOW = 19,
    ITEM_TYPE_SCALEFORM = 20, // text is the name of the movie
};

// Which member is valid follows from itemDef_s::type, see Load_itemDefData_t.
union itemDefData_t
{
    listBoxDef_s *listBox;
    editFieldDef_s *editField;
    multiDef_s *multi;
    const char *enumDvarName;
    void *data;
};

struct itemDef_sDisk
{
    windowDef_tDisk window;
    rectDef_s textRect[4];
    int32_t type;
    int32_t dataType;
    int32_t alignment;
    int32_t fontEnum;
    int32_t textAlignMode;
    float textalignx;
    float textaligny;
    float textscale;
    int32_t textStyle;
    int32_t gameMsgWindowIndex;
    int32_t gameMsgWindowMode;
    DiskPtr text;
    int32_t unknown_138;
    DiskPtr parent;
    DiskPtr mouseEnterText;
    DiskPtr mouseExitText;
    DiskPtr mouseEnter;
    DiskPtr mouseExit;
    DiskPtr action;
    DiskPtr onAccept;
    DiskPtr onFocus;
    DiskPtr leaveFocus;
    DiskPtr dvar;
    DiskPtr dvarTest;
    DiskPtr onKey;
    DiskPtr enableDvar;
    int32_t dvarFlags;
    DiskPtr focusSound;
    float special;
    int32_t cursorPos[4];
    DiskPtr typeData;
    int32_t imageTrack;
    statement_sDisk visibleExp;
    statement_sDisk textExp;
    statement_sDisk materialExp;
    statement_sDisk rectXExp;
    statement_sDisk rectYExp;
    statement_sDisk rectWExp;
    statement_sDisk rectHExp;
    statement_sDisk forecolorAExp;
};
static_assert(sizeof(itemDef_sDisk) == 468);
static_assert(offsetof(itemDef_sDisk, type) == 264);
static_assert(offsetof(itemDef_sDisk, text) == 308);
static_assert(offsetof(itemDef_sDisk, parent) == 316);
static_assert(offsetof(itemDef_sDisk, mouseEnterText) == 320);
static_assert(offsetof(itemDef_sDisk, dvarTest) == 356);
static_assert(offsetof(itemDef_sDisk, onKey) == 360);
static_assert(offsetof(itemDef_sDisk, focusSound) == 372);
static_assert(offsetof(itemDef_sDisk, typeData) == 396);
static_assert(offsetof(itemDef_sDisk, visibleExp) == 404);
static_assert(offsetof(itemDef_sDisk, forecolorAExp) == 460);

struct itemDef_s
{
    windowDef_t window;
    rectDef_s textRect[4];
    int32_t type; // itemType_t
    int32_t dataType;
    int32_t alignment;
    int32_t fontEnum;
    int32_t textAlignMode;
    float textalignx;
    float textaligny;
    float textscale;
    int32_t textStyle;
    int32_t gameMsgWindowIndex;
    int32_t gameMsgWindowMode;
    const char *text;
    int32_t unknown_138; // no user in the DLL; CoD4 has the textsavegame / cinematicsubtitle flags here
    menuDef_t *parent;   // set by Load_MenuAsset, what the zone holds is not used
    const char *mouseEnterText;
    const char *mouseExitText;
    const char *mouseEnter;
    const char *mouseExit;
    const char *action;
    const char *onAccept;
    const char *onFocus;
    const char *leaveFocus;
    const char *dvar;
    const char *dvarTest;
    ItemKeyHandler *onKey;
    const char *enableDvar;
    int32_t dvarFlags;
    snd_alias_list_t *focusSound;
    float special; // the feeder of a list box
    int32_t cursorPos[4];
    itemDefData_t typeData;
    int32_t imageTrack;
    statement_s visibleExp;
    statement_s textExp;
    statement_s materialExp;
    statement_s rectXExp;
    statement_s rectYExp;
    statement_s rectWExp;
    statement_s rectHExp;
    statement_s forecolorAExp;
};

struct menuDef_tDisk
{
    windowDef_tDisk window;
    DiskPtr font;
    int32_t fullScreen;
    int32_t itemCount;
    int32_t fontIndex;
    int32_t cursorItem[4];
    int32_t fadeCycle;
    float fadeClamp;
    float fadeAmount;
    float fadeInAmount;
    float blurRadius;
    DiskPtr onOpen;
    DiskPtr onClose;
    DiskPtr onESC;
    DiskPtr onKey;
    statement_sDisk visibleExp;
    DiskPtr allowedBinding;
    DiskPtr soundName;
    int32_t imageTrack;
    float focusColor[4];
    float disableColor[4];
    statement_sDisk rectXExp;
    statement_sDisk rectYExp;
    DiskPtr items;
};
static_assert(sizeof(menuDef_tDisk) == 308);
static_assert(offsetof(menuDef_tDisk, font) == 168);
static_assert(offsetof(menuDef_tDisk, itemCount) == 176);
static_assert(offsetof(menuDef_tDisk, onOpen) == 220);
static_assert(offsetof(menuDef_tDisk, onKey) == 232);
static_assert(offsetof(menuDef_tDisk, visibleExp) == 236);
static_assert(offsetof(menuDef_tDisk, allowedBinding) == 244);
static_assert(offsetof(menuDef_tDisk, rectXExp) == 288);
static_assert(offsetof(menuDef_tDisk, items) == 304);

// font, fontIndex and imageTrack have no user in the DLL's UI code. Their names are those of CoD4,
// whose fields around them are the same.
struct menuDef_t
{
    windowDef_t window;
    const char *font;
    int32_t fullScreen;
    int32_t itemCount;
    int32_t fontIndex;
    int32_t cursorItem[4];
    int32_t fadeCycle;
    float fadeClamp;
    float fadeAmount;
    float fadeInAmount;
    float blurRadius;
    const char *onOpen;
    const char *onClose;
    const char *onESC;
    ItemKeyHandler *onKey;
    statement_s visibleExp;
    const char *allowedBinding;
    const char *soundName;
    int32_t imageTrack;
    float focusColor[4];
    float disableColor[4];
    statement_s rectXExp;
    statement_s rectYExp;
    itemDef_s **items;
};

struct MenuListDisk
{
    DiskPtr name;
    int32_t menuCount;
    DiskPtr menus;
};
static_assert(sizeof(MenuListDisk) == 12);

struct MenuList
{
    const char *name;
    int32_t menuCount;
    menuDef_t **menus;
};

struct LocalizeEntryDisk
{
    DiskPtr value;
    DiskPtr name;
};
static_assert(sizeof(LocalizeEntryDisk) == 8);

struct LocalizeEntry
{
    const char *value;
    const char *name;
};

struct RawFileDisk
{
    DiskPtr name;
    int32_t len;
    DiskPtr buffer;
};
static_assert(sizeof(RawFileDisk) == 12);

// The file as it is on disk, plus a 0 that len does not count. The loader decompresses nothing.
// Stock zones hold text: .cfg, .gsc, .csv, .txt, .atr, .vision, .shock, .rmb, .graph, .sun, .arena, .menu, .inc,
// .def, .info and .script. The only binary files are the Scaleform movies (scaleform/*.gfx): "CFX", version 8 or 9,
// the size of the movie and then a zlib stream, which the movie player inflates. The stream inflates to more than
// that size. Some files are empty (len 0), such as the one named after its zone.
struct RawFile
{
    const char *name;
    int32_t len;
    const char *buffer;
};

struct StringTableDisk
{
    DiskPtr name;
    int32_t columnCount;
    int32_t rowCount;
    DiskPtr values;
};
static_assert(sizeof(StringTableDisk) == 16);

struct StringTable
{
    const char *name;
    int32_t columnCount;
    int32_t rowCount;
    const char **values; // values[row * columnCount + column]
};

} // namespace qos
