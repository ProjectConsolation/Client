// The expressions of menus and items ("visible when", "exp text" and so on).
// A statement is a list of operands and operators in the order in which they were written.

#include "ui_local.h"
#include "ui_public.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

// jb_mp_s: 0x1055AA18
const char *const g_expOperatorNames[NUM_OPERATORS] = {
    "NOOP", ")", "*", "/", "%", "+", "-", "!", "<", "<=", ">", ">=", "==", "!=", "&&", "||", "(", ",",
    "sin", "cos", "min", "max", "milliseconds", "dvarint", "dvarbool", "dvarfloat", "dvarstring", "stat",
    "ui_active", "flashbanged", "scoped", "scoreboard_visible", "inkillcam", "player", "selecting_location",
    "team", "otherteam", "marinesfield", "opforfield", "menuisopen", "writingdata", "inlobby", "inprivateparty",
    "privatepartyhost", "privatepartyhostinlobby", "aloneinparty", "adsjavelin", "weaplockblink", "weapattacktop",
    "weapattackdirect", "secondsastime", "tablelookup", "localvarint", "localvarbool", "localvarfloat",
    "localvarstring", "friendsonline",
};

// jb_mp_s: 0x1055ABB8. A smaller number binds tighter; all functions have 5.
static int32_t OperatorPrecedence(int32_t op)
{
    static const int32_t precedence[OP_SIN] = { INT32_MAX, 0, 12, 12, 12, 14, 14, 13, 16, 16, 16, 16, 17, 17, 18, 18,
        99, 19 };
    if (op < 0 || op >= NUM_OPERATORS)
        return INT32_MAX;
    return op >= OP_SIN ? 5 : precedence[op];
}

inline constexpr int32_t MAX_OPERAND_LIST = 4;
inline constexpr int32_t MAX_EXPRESSION_STACK = 60;

struct OperandList
{
    Operand operands[MAX_OPERAND_LIST];
    int32_t operandCount;
};

struct OperandStack
{
    OperandList stack[MAX_EXPRESSION_STACK];
    int32_t numOperandLists;
};

struct OperatorStack
{
    int32_t stack[MAX_EXPRESSION_STACK];
    int32_t numOperators;
};

static bool DebugLevel(int32_t level)
{
    return UI_DvarInt("uiscript_debug") >= level;
}

static Operand MakeInt(int32_t value)
{
    Operand operand{};
    operand.dataType = VAL_INT;
    operand.internals.intVal = value;
    return operand;
}

static Operand MakeFloat(float value)
{
    Operand operand{};
    operand.dataType = VAL_FLOAT;
    operand.internals.floatVal = value;
    return operand;
}

static Operand MakeString(const char *value)
{
    Operand operand{};
    operand.dataType = VAL_STRING;
    operand.internals.string = value;
    return operand;
}

static const char *DataTypeName(int32_t type)
{
    switch (type)
    {
    case VAL_INT:
        return "Int";
    case VAL_FLOAT:
        return "Float";
    case VAL_STRING:
        return "String";
    default:
        return "";
    }
}

// jb_mp_s: 0x102C9230
static const char *GetSourceString(const Operand &operand)
{
    static char buffers[4][256];
    static int32_t index;
    char *text = buffers[index];
    index = (index + 1) % 4;
    if (operand.dataType == VAL_STRING)
        snprintf(text, sizeof(buffers[0]), "%s", operand.internals.string);
    else if (operand.dataType == VAL_FLOAT)
        snprintf(text, sizeof(buffers[0]), "%f", operand.internals.floatVal);
    else
        snprintf(text, sizeof(buffers[0]), "%i", operand.internals.intVal);
    return text;
}

static int32_t GetSourceInt(const Operand &operand)
{
    if (operand.dataType == VAL_FLOAT)
        return (int32_t)operand.internals.floatVal;
    if (operand.dataType == VAL_STRING)
        return atoi(operand.internals.string);
    return operand.internals.intVal;
}

// jb_mp_s: 0x102CB560
static float GetSourceFloat(const Operand &operand)
{
    if (operand.dataType == VAL_FLOAT)
        return operand.internals.floatVal;
    if (operand.dataType == VAL_STRING)
        return (float)atof(operand.internals.string);
    return (float)operand.internals.intVal;
}

// ---- The stacks ----

// jb_mp_s: 0x102C90B0
static void PushOperand(OperandStack *stack, const Operand &operand)
{
    if (stack->numOperandLists >= MAX_EXPRESSION_STACK)
        return; // cannot happen: a result replaces at least the operator that made it
    OperandList *list = &stack->stack[stack->numOperandLists++];
    list->operands[0] = operand;
    list->operandCount = 1;
}

// jb_mp_s: 0x102C92D0
static bool GetOperandList(OperandStack *stack, OperandList *list)
{
    if (stack->numOperandLists >= 1)
    {
        *list = stack->stack[--stack->numOperandLists];
        return true;
    }
    UI_PrintError("Error: Invalid operation - missing parameter inside function or parenthesis\n");
    *list = stack->stack[0];
    stack->numOperandLists = 1;
    list->operandCount = 1;
    list->operands[0] = MakeInt(0);
    return false;
}

// jb_mp_s: 0x102C9380. After an error the stack is left as the DLL leaves it: a list of more than one operand stays.
static bool GetOperand(OperandStack *stack, Operand *operand)
{
    if (stack->numOperandLists < 1)
    {
        UI_PrintError("Error: Invalid operation - missing parameter inside function or parenthesis\n");
        stack->numOperandLists = 1;
        stack->stack[0].operandCount = 1;
        *operand = MakeInt(0);
        return false;
    }
    const OperandList &list = stack->stack[stack->numOperandLists - 1];
    if (list.operandCount != 1)
    {
        UI_PrintError("Error: Invalid operand count - expected to find one operand but instead found %i\n",
            list.operandCount);
        *operand = MakeInt(0);
        return false;
    }
    *operand = list.operands[0];
    --stack->numOperandLists;
    return true;
}

// ---- Operators ----

static bool IsTrue(const Operand &operand)
{
    if (operand.dataType == VAL_FLOAT)
        return operand.internals.floatVal != 0.0f;
    if (operand.dataType == VAL_STRING)
        return *operand.internals.string != 0;
    return operand.internals.intVal != 0;
}

template <typename T>
static bool Compare(int32_t op, T left, T right)
{
    switch (op)
    {
    case OP_LESSTHAN:
        return left < right;
    case OP_LESSTHANEQUALTO:
        return left <= right;
    case OP_GREATERTHAN:
        return left > right;
    case OP_GREATERTHANEQUALTO:
        return left >= right;
    case OP_EQUALS:
        return left == right;
    default:
        return left != right;
    }
}

// The five additions with a string (0x102C83F0 to 0x102C8650), each with its own buffer.
static Operand AddStrings(const Operand &left, const Operand &right)
{
    static char buffers[5][256];
    char leftText[256];
    char rightText[256];
    const int32_t buffer = left.dataType != VAL_STRING ? (left.dataType == VAL_INT ? 0 : 1)
        : right.dataType == VAL_STRING                 ? 2
        : right.dataType == VAL_INT                    ? 3
                                                       : 4;
    UI_StringCopy(leftText, GetSourceString(left), sizeof(leftText));
    UI_StringCopy(rightText, GetSourceString(right), sizeof(rightText));
    char *text = buffers[buffer];
    size_t length = strlen(leftText);
    memcpy(text, leftText, length);
    UI_StringCopy(text + length, rightText, sizeof(buffers[0]) - length);
    return MakeString(text);
}

// The 66 functions of the table at 0x1055A5E8. False: the table has no entry for these types.
static bool ApplyOperator(int32_t op, const Operand &left, const Operand &right, Operand *result)
{
    const bool leftString = left.dataType == VAL_STRING;
    const bool rightString = right.dataType == VAL_STRING;
    const bool bothInt = left.dataType == VAL_INT && right.dataType == VAL_INT;

    if (op == OP_AND || op == OP_OR)
    {
        if (leftString && rightString)
            return false;
        // The table has no "||" for two floats.
        if (op == OP_OR && left.dataType == VAL_FLOAT && right.dataType == VAL_FLOAT)
            return false;
        *result = MakeInt(op == OP_AND ? IsTrue(left) && IsTrue(right) : IsTrue(left) || IsTrue(right));
        return true;
    }
    if (leftString || rightString)
    {
        if (op == OP_ADD)
        {
            *result = AddStrings(left, right);
            return true;
        }
        if (!leftString || !rightString || (op != OP_EQUALS && op != OP_NOTEQUAL))
            return false;
        const bool equal = UI_StringEqual(left.internals.string, right.internals.string);
        *result = MakeInt(op == OP_EQUALS ? equal : !equal);
        return true;
    }

    const int32_t leftInt = left.internals.intVal;
    const int32_t rightInt = right.internals.intVal;
    const float leftFloat = GetSourceFloat(left);
    const float rightFloat = GetSourceFloat(right);
    switch (op)
    {
    case OP_MULTIPLY:
        *result = bothInt ? MakeInt((int32_t)((uint32_t)leftInt * (uint32_t)rightInt))
                          : MakeFloat(leftFloat * rightFloat);
        return true;
    case OP_ADD:
        *result = bothInt ? MakeInt((int32_t)((uint32_t)leftInt + (uint32_t)rightInt))
                          : MakeFloat(leftFloat + rightFloat);
        return true;
    case OP_SUBTRACT:
        *result = bothInt ? MakeInt((int32_t)((uint32_t)leftInt - (uint32_t)rightInt))
                          : MakeFloat(leftFloat - rightFloat);
        return true;
    case OP_DIVIDE: // always a float, also of two ints
        *result = MakeFloat(rightFloat == 0.0f ? 0.0f : leftFloat / rightFloat);
        return true;
    case OP_MODULUS:
    {
        const int32_t divisor = right.dataType == VAL_INT ? rightInt : UI_RoundToInt(right.internals.floatVal);
        // A float modulo the int 0 gives the bits of the float (0x102C8E20).
        if (left.dataType == VAL_FLOAT && right.dataType == VAL_INT && !divisor)
        {
            int32_t bits;
            memcpy(&bits, &left.internals.floatVal, sizeof(bits));
            *result = MakeInt(bits);
            return true;
        }
        const int32_t dividend = left.dataType == VAL_INT ? leftInt : UI_RoundToInt(left.internals.floatVal);
        *result = MakeInt(divisor == 0 ? dividend : divisor == -1 ? 0 : dividend % divisor);
        return true;
    }
    case OP_LESSTHAN:
    case OP_LESSTHANEQUALTO:
    case OP_GREATERTHAN:
    case OP_GREATERTHANEQUALTO:
    case OP_EQUALS:
    case OP_NOTEQUAL:
        *result = MakeInt(bothInt ? Compare(op, leftInt, rightInt) : Compare(op, leftFloat, rightFloat));
        return true;
    default:
        return false;
    }
}

// jb_mp_s: 0x102C96B0
static void RunLogicOp(OperandStack *stack, int32_t op, const Operand &left, const Operand &right)
{
    if (DebugLevel(1))
        UI_Printf(UI_CHANNEL_UI, "running %s on a %s (%s) and a %s (%s)\n", g_expOperatorNames[op],
            DataTypeName(left.dataType), GetSourceString(left), DataTypeName(right.dataType), GetSourceString(right));
    Operand result;
    if (!ApplyOperator(op, left, right, &result))
    {
        UI_PrintError("Error: You cannot %s a '%s' (%s) and a '%s' (%s)\n", g_expOperatorNames[op],
            DataTypeName(left.dataType), GetSourceString(left), DataTypeName(right.dataType), GetSourceString(right));
        result = MakeInt(0);
    }
    PushOperand(stack, result);
    if (DebugLevel(1))
        UI_Printf(UI_CHANNEL_UI, "result is a %s (%s)\n", DataTypeName(result.dataType), GetSourceString(result));
}

// jb_mp_s: 0x102C9BD0
static Operand LogicalNot(const Operand &source)
{
    if (source.dataType == VAL_STRING)
    {
        UI_PrintError("Error: You cannot ! a '%s' (%s)\n", "String", GetSourceString(source));
        return MakeInt(0);
    }
    if (source.dataType != VAL_INT && source.dataType != VAL_FLOAT)
    {
        UI_PrintError("Unknown datatype %i in LogicalNot()\n", source.dataType);
        return MakeInt(0);
    }
    return MakeInt(!IsTrue(source));
}

// jb_mp_s: 0x102C98D0. A comma joins two lists of parameters.
static void RunCommaOp(OperandStack *stack, const OperandList &left, const OperandList &right)
{
    const int32_t count = left.operandCount + right.operandCount;
    if (count > MAX_OPERAND_LIST)
    {
        UI_PrintError("UI Script error: No function takes %i parameters\n", count);
        PushOperand(stack, MakeInt(0));
        return;
    }
    OperandList *list = &stack->stack[stack->numOperandLists++];
    for (int32_t i = 0; i < left.operandCount; ++i)
        list->operands[i] = left.operands[i];
    for (int32_t i = 0; i < right.operandCount; ++i)
        list->operands[left.operandCount + i] = right.operands[i];
    list->operandCount = count;
}

// ---- Functions ----

// jb_mp_s: 0x102C94F0 (min), 0x102C9410 (max)
static Operand MinMaxValue(const OperandList &list, bool maximum)
{
    if (list.operandCount < 1)
    {
        UI_PrintError(maximum ? "UI Expression Error: Expected at least 1 parameter to max()\n"
                              : "UI Expression Error: Expected at least 1 parameter to min()\n");
        return MakeFloat(0.0f);
    }
    float value = GetSourceFloat(list.operands[0]);
    for (int32_t i = 1; i < list.operandCount; ++i)
    {
        const float other = GetSourceFloat(list.operands[i]);
        if (maximum ? other > value : value > other)
            value = other;
    }
    return MakeFloat(value);
}

// jb_mp_s: 0x102C95D0, 0x10263760. tablelookup(table, search column, search value, result column)
static Operand TableLookup(const OperandList &list)
{
    if (list.operandCount != 4)
    {
        UI_PrintError("UI Expression Error: Expected 4 params to function StringTableLookup, found %i\n",
            list.operandCount);
        return MakeString("");
    }
    const StringTable *table =
        DB_FindXAsset<StringTable>(ASSET_TYPE_STRINGTABLE, GetSourceString(list.operands[0]));
    const int32_t resultColumn = GetSourceInt(list.operands[3]);
    const int32_t searchColumn = GetSourceInt(list.operands[1]);
    const char *searchValue = GetSourceString(list.operands[2]);
    if (!table)
    {
        UI_PrintError("Unable to find the lookup table in the fastfile, aborting lookup\n");
        return MakeString("");
    }
    if (searchColumn < 0 || searchColumn >= table->columnCount || resultColumn < 0
        || resultColumn >= table->columnCount)
        return MakeString("");
    for (int32_t row = 0; row < table->rowCount; ++row)
    {
        const char *value = table->values[row * table->columnCount + searchColumn];
        if (!value || !UI_StringEqual(value, searchValue))
            continue;
        const char *found = table->values[row * table->columnCount + resultColumn];
        return MakeString(found ? found : "");
    }
    return MakeString("");
}

static void DebugResult(const char *name, const Operand &result)
{
    if (DebugLevel(1))
        UI_Printf(UI_CHANNEL_UI, "%s() = %s\n", name, GetSourceString(result));
}

static void DebugResult(const char *name, const Operand &source, const Operand &result)
{
    if (DebugLevel(1))
        UI_Printf(UI_CHANNEL_UI, "%s( %s ) = %s\n", name, GetSourceString(source), GetSourceString(result));
}

static bool CheckName(const Operand &source, const char *what)
{
    if (source.dataType == VAL_STRING)
        return true;
    UI_PrintError("Error: Must use a string as the name of a %s, not a %s\n", what, DataTypeName(source.dataType));
    return false;
}

// jb_mp_s: 0x102CA340 (int), 0x102CA3D0 (bool), 0x102CA290 (float), 0x102CA460 (string)
static Operand GetDvarValue(int32_t op, const Operand &source)
{
    const bool valid = CheckName(source, "dvar");
    const char *value = valid ? uii.dvar.getString(source.internals.string) : "";
    Operand result;
    const char *name;
    switch (op)
    {
    case OP_DVARFLOAT:
        name = "dvarfloat";
        result = MakeFloat((float)atof(value));
        break;
    case OP_DVARSTRING:
        name = "dvarstring";
        result = MakeString(value);
        break;
    default: // a bool is not brought to 0 or 1
        name = op == OP_DVARBOOL ? "dvarbool" : "dvarint";
        result = MakeInt(atoi(value));
        break;
    }
    if (valid)
        DebugResult(name, source, result);
    return result;
}

// jb_mp_s: 0x102CA9B0 (int), 0x102CAA20 (bool), 0x102CA920 (float), 0x102CAA70 (string)
// The variables are always those of the menus, also for an expression of the hud.
static Operand GetLocalVarValue(int32_t op, const Operand &source)
{
    static char buffers[4][32];
    static uint32_t bufferIndex;
    const UILocalVar *var = nullptr;
    if (CheckName(source, "localVar"))
        var = UILocalVar_Find(&uiContext.localVars, source.internals.string);
    Operand result;
    const char *name;
    switch (op)
    {
    case OP_LOCALVARBOOL:
        name = "localVarBool";
        result = MakeInt(var && UILocalVar_GetBool(var));
        break;
    case OP_LOCALVARFLOAT:
        name = "localVarFloat";
        result = MakeFloat(var ? UILocalVar_GetFloat(var) : 0.0f);
        break;
    case OP_LOCALVARSTRING:
        name = "localVarString";
        result = MakeString(
            var ? UILocalVar_GetString(var, buffers[bufferIndex++ % 4], sizeof(buffers[0])) : "");
        break;
    default:
        name = "localVarInt";
        result = MakeInt(var ? UILocalVar_GetInt(var) : 0);
        break;
    }
    if (var)
        DebugResult(name, source, result);
    return result;
}

// jb_mp_s: 0x102C9F90
static Operand GetFieldForTeam(int32_t team, const Operand &source)
{
    static const char *const teamNames[] = { "TEAM_FREE", "TEAM_AXIS", "TEAM_ALLIES", "TEAM_SPECTATOR" };
    if (!CheckName(source, "team parameter"))
        return MakeString("");
    Operand result;
    if (UI_StringEqual(source.internals.string, "score"))
    {
        result = MakeInt(uii.client.teamScore(team));
    }
    else if (UI_StringEqual(source.internals.string, "name"))
    {
        result = MakeString(team >= 0 && team < 4 ? teamNames[team] : "");
    }
    else
    {
        UI_Printf(UI_CHANNEL_UI, "ERROR: Unknown team field '%s'\n", source.internals.string);
        return MakeInt(0);
    }
    if (DebugLevel(1))
        UI_Printf(UI_CHANNEL_UI, "team(%i)( %s ) = %s\n", team, source.internals.string, GetSourceString(result));
    return result;
}

// jb_mp_s: 0x102CA670
static int32_t GetOtherTeam(int32_t team)
{
    switch (team)
    {
    case 1:
        return 2;
    case 2:
        return 1;
    case 3:
        return 3;
    default:
        return 0;
    }
}

// jb_mp_s: 0x102CA700
static Operand GetPlayerField(int32_t localClientNum, const Operand &source)
{
    if (!CheckName(source, "player field"))
        return MakeString("");
    const char *field = source.internals.string;
    Operand result;
    if (UI_StringEqual(field, "teamname"))
        result = MakeString(uii.client.teamName(localClientNum));
    else if (UI_StringEqual(field, "otherteamname"))
        result = MakeString(uii.client.otherTeamName(localClientNum));
    else if (UI_StringEqual(field, "dead"))
        result = MakeInt(uii.client.isDead(localClientNum));
    else if (UI_StringEqual(field, "clipAmmo"))
        result = MakeInt(uii.client.clipAmmo(localClientNum));
    else if (UI_StringEqual(field, "nightvision"))
        result = MakeInt(uii.client.nightvision(localClientNum));
    else
    {
        UI_Printf(UI_CHANNEL_UI, "ERROR: Unknown player field '%s'\n", field);
        return MakeInt(0);
    }
    DebugResult("player", source, result);
    return result;
}

// jb_mp_s: 0x102C9980. The number is in seconds, the text of the debug output says minutes.
static Operand GetSecondsAsTime(const Operand &source)
{
    static char text[128];
    const int32_t minutes = UI_RoundToInt((float)((float)GetSourceInt(source) / 60.0));
    snprintf(text, sizeof(text), "%id %ih %im", minutes / 1440, minutes % 1440 / 60, minutes % 60);
    if (DebugLevel(1))
        UI_Printf(UI_CHANNEL_UI, "minutesToTime() = %s\n", text);
    return MakeString(text);
}

static bool IsOpeningOperator(int32_t op)
{
    return (op >= OP_SIN && op <= NUM_OPERATORS) || op == OP_LEFTPAREN;
}

// Functions without parameters
static bool RunStateFunction(int32_t localClientNum, int32_t op, Operand *result)
{
    switch (op)
    {
    case OP_MILLISECONDS:
        *result = MakeInt(uii.sys.milliseconds());
        return true;
    case OP_UIACTIVE: // 0x102C9F40
        *result = MakeInt((uii.key.getCatchers() & UI_KEYCATCH_UI) != 0 || uii.client.uiActiveOverride());
        break;
    case OP_FLASHBANGED:
        *result = MakeInt(uii.client.isFlashbanged());
        break;
    case OP_SCOPED:
        *result = MakeInt(uii.client.isScoped(localClientNum));
        break;
    case OP_SCOREBOARDVISIBLE: // 0x102C9E20
        *result = MakeInt(ui.currentMenuType == UIMENU_SCOREBOARD);
        break;
    case OP_INKILLCAM:
        *result = MakeInt(uii.client.isInKillcam());
        break;
    case OP_SELECTINGLOCATION:
        *result = MakeInt(uii.client.isSelectingLocation());
        break;
    case OP_WRITINGDATA:
        *result = MakeInt(uii.client.isWritingSave());
        break;
    case OP_INLOBBY:
        *result = MakeInt(uii.party.inLobby());
        break;
    case OP_INPRIVATEPARTY:
        *result = MakeInt(uii.party.inPrivateParty());
        break;
    case OP_PRIVATEPARTYHOST:
        *result = MakeInt(uii.party.isPrivatePartyHost());
        break;
    case OP_PRIVATEPARTYHOSTINLOBBY:
        *result = MakeInt(uii.party.isPrivatePartyHostInLobby());
        break;
    case OP_ALONEINPARTY: // 0x102C9D20
        *result = MakeInt(uii.party.privatePartyMembers() == 1);
        break;
    case OP_ADSJAVELIN:
        *result = MakeInt(uii.client.aimsJavelin(localClientNum));
        break;
    case OP_WEAPATTACKTOP:    // 0x102C9AB0: always 0
    case OP_WEAPATTACKDIRECT: // 0x102C9A80: always 0
    case OP_FRIENDSONLINE:    // always 0
        *result = MakeInt(0);
        break;
    default:
        return false;
    }
    DebugResult(g_expOperatorNames[op], *result);
    return true;
}

// Functions with one parameter
static bool RunValueFunction(int32_t localClientNum, int32_t op, OperandStack *stack, Operand *result)
{
    switch (op)
    {
    case OP_NOT:
    case OP_SIN:
    case OP_COS:
    case OP_DVARINT:
    case OP_DVARBOOL:
    case OP_DVARFLOAT:
    case OP_DVARSTRING:
    case OP_STAT:
    case OP_PLAYERFIELD:
    case OP_TEAMFIELD:
    case OP_OTHERTEAMFIELD:
    case OP_MARINESFIELD:
    case OP_OPFORFIELD:
    case OP_MENUISOPEN:
    case OP_WEAPLOCKBLINK:
    case OP_SECONDSASTIME:
    case OP_LOCALVARINT:
    case OP_LOCALVARBOOL:
    case OP_LOCALVARFLOAT:
    case OP_LOCALVARSTRING:
        break;
    default:
        return false;
    }
    Operand source;
    GetOperand(stack, &source); // after an error the function runs with 0, like the DLL
    switch (op)
    {
    case OP_NOT:
        *result = LogicalNot(source);
        return true;
    case OP_SIN: // 0x102CA150
        *result = MakeFloat(sinf(GetSourceFloat(source)));
        break;
    case OP_COS: // 0x102CA0B0
        *result = MakeFloat((float)cos((double)GetSourceFloat(source)));
        break;
    case OP_DVARINT:
    case OP_DVARBOOL:
    case OP_DVARFLOAT:
    case OP_DVARSTRING:
        *result = GetDvarValue(op, source);
        return true;
    case OP_STAT: // 0x102CA5A0
        *result = MakeInt(uii.client.getStat(uii.client.controllerIndex(localClientNum), GetSourceInt(source)));
        break;
    case OP_PLAYERFIELD:
        *result = GetPlayerField(localClientNum, source);
        return true;
    case OP_TEAMFIELD: // 0x102CA630
        *result = GetFieldForTeam(uii.client.team(localClientNum), source);
        return true;
    case OP_OTHERTEAMFIELD:
        *result = GetFieldForTeam(GetOtherTeam(uii.client.team(localClientNum)), source);
        return true;
    case OP_MARINESFIELD:
        *result = GetFieldForTeam(2, source);
        return true;
    case OP_OPFORFIELD:
        *result = GetFieldForTeam(1, source);
        return true;
    case OP_MENUISOPEN: // 0x102CA510
        *result = MakeInt(CheckName(source, "menu") && UI_IsMenuOpenAndVisible(source.internals.string));
        break;
    case OP_WEAPLOCKBLINK: // 0x102C9AE0: always 0
        *result = MakeInt(0);
        break;
    case OP_SECONDSASTIME:
        *result = GetSecondsAsTime(source);
        return true;
    default:
        *result = GetLocalVarValue(op, source);
        return true;
    }
    DebugResult(g_expOperatorNames[op], source, *result);
    return true;
}

// jb_mp_s: 0x102CAAC0
static void RunOp(int32_t localClientNum, OperatorStack *opStack, OperandStack *dataStack)
{
    const int32_t op = opStack->stack[--opStack->numOperators];
    if (op < 0 || op >= NUM_OPERATORS)
    {
        UI_Report(UI_REPORT_OPERATOR, "operator %i", op);
        return;
    }
    if (DebugLevel(2))
        UI_Printf(UI_CHANNEL_UI, "evaluating %s\n", g_expOperatorNames[op]);

    Operand left;
    Operand right;
    Operand result;
    switch (op)
    {
    case OP_NOOP:
    case OP_LEFTPAREN:
        return;
    case OP_RIGHTPAREN:
    {
        int32_t closed = OP_NOOP;
        while (opStack->numOperators)
        {
            closed = opStack->stack[opStack->numOperators - 1];
            RunOp(localClientNum, opStack, dataStack);
            if (IsOpeningOperator(closed))
                break;
        }
        if (!IsOpeningOperator(closed))
            UI_PrintError("Error: found ')' but couldn't find what it was closing\n");
        return;
    }
    case OP_SUBTRACT:
        if (!GetOperand(dataStack, &right))
            return;
        if (dataStack->numOperandLists >= 1)
        {
            GetOperand(dataStack, &left);
            RunLogicOp(dataStack, op, left, right);
        }
        else if (right.dataType == VAL_INT)
        {
            PushOperand(dataStack, MakeInt((int32_t)(0u - (uint32_t)right.internals.intVal)));
        }
        else if (right.dataType == VAL_FLOAT)
        {
            PushOperand(dataStack, MakeFloat(-right.internals.floatVal));
        }
        else
        {
            UI_PrintError("Error: trying to negate a string: %s\n", right.internals.string);
        }
        return;
    case OP_MULTIPLY:
    case OP_DIVIDE:
    case OP_MODULUS:
    case OP_ADD:
    case OP_LESSTHAN:
    case OP_LESSTHANEQUALTO:
    case OP_GREATERTHAN:
    case OP_GREATERTHANEQUALTO:
    case OP_EQUALS:
    case OP_NOTEQUAL:
    case OP_AND:
    case OP_OR:
        GetOperand(dataStack, &right);
        GetOperand(dataStack, &left);
        RunLogicOp(dataStack, op, left, right);
        return;
    case OP_COMMA:
    {
        OperandList rightList;
        OperandList leftList;
        if (GetOperandList(dataStack, &rightList) && GetOperandList(dataStack, &leftList))
            RunCommaOp(dataStack, leftList, rightList);
        return;
    }
    case OP_MIN:
    case OP_MAX:
    case OP_TABLELOOKUP:
    {
        OperandList list;
        GetOperandList(dataStack, &list);
        PushOperand(dataStack, op == OP_TABLELOOKUP ? TableLookup(list) : MinMaxValue(list, op == OP_MAX));
        return;
    }
    default:
        if (RunStateFunction(localClientNum, op, &result) || RunValueFunction(localClientNum, op, dataStack, &result))
            PushOperand(dataStack, result);
        else
            UI_Report(UI_REPORT_OPERATOR, "operator %s has no code", g_expOperatorNames[op]);
        return;
    }
}

// jb_mp_s: 0x102CB320. Runs what binds tighter than op. An open function waits for its ")".
static void RunHigherPriorityOps(int32_t localClientNum, OperatorStack *opStack, int32_t op, OperandStack *dataStack)
{
    while (opStack->numOperators)
    {
        const int32_t previous = OperatorPrecedence(opStack->stack[opStack->numOperators - 1]);
        if (previous >= OperatorPrecedence(op) || (previous == 5 && op != OP_RIGHTPAREN))
            break;
        RunOp(localClientNum, opStack, dataStack);
    }
}

// jb_mp_s: 0x102CB380
bool EvaluateExpression(int32_t localClientNum, const statement_s *statement, Operand *result)
{
    OperandStack dataStack{};
    OperatorStack opStack{};
    for (int32_t i = 0; i < statement->numEntries; ++i)
    {
        const expressionEntry *entry = statement->entries[i];
        if (entry->type == EET_OPERAND)
        {
            if (dataStack.numOperandLists == MAX_EXPRESSION_STACK)
            {
                UI_PrintError("Invalid expression - too many operands\n");
                return false;
            }
            PushOperand(&dataStack, entry->data.operand);
        }
        else if (entry->type == EET_OPERATOR)
        {
            const int32_t op = entry->data.op;
            if (op != OP_LEFTPAREN)
                RunHigherPriorityOps(localClientNum, &opStack, op, &dataStack);
            if (opStack.numOperators == MAX_EXPRESSION_STACK)
            {
                UI_PrintError("Invalid expression - operators are nested too deeply\n");
                return false;
            }
            opStack.stack[opStack.numOperators++] = op;
        }
    }
    while (opStack.numOperators)
        RunOp(localClientNum, &opStack, &dataStack);

    if (dataStack.numOperandLists > 1)
    {
        UI_PrintError("Error: stray operands in expression\n");
        return false;
    }
    if (!dataStack.numOperandLists)
        return false;
    if (dataStack.stack[0].operandCount > 1)
    {
        UI_PrintError("Error: More than one operand in expression result\n");
        return false;
    }
    *result = dataStack.stack[0].operands[0];
    return true;
}

// jb_mp_s: 0x102CB5A0
bool IsExpressionTrue(int32_t localClientNum, const statement_s *statement)
{
    Operand result;
    return EvaluateExpression(localClientNum, statement, &result) && GetSourceInt(result) > 0;
}

float GetExpressionFloat(int32_t localClientNum, const statement_s *statement)
{
    Operand result;
    return EvaluateExpression(localClientNum, statement, &result) ? GetSourceFloat(result) : 0.0f;
}

// jb_mp_s: 0x102CB600
const char *GetExpressionResultString(int32_t localClientNum, const statement_s *statement)
{
    static char text[128];
    Operand result;
    if (!EvaluateExpression(localClientNum, statement, &result))
        return "";
    switch (result.dataType)
    {
    case VAL_INT:
        snprintf(text, sizeof(text), "%i", result.internals.intVal);
        return text;
    case VAL_FLOAT:
        snprintf(text, sizeof(text), "%f", result.internals.floatVal);
        return text;
    case VAL_STRING:
        UI_StringCopy(text, result.internals.string, sizeof(text));
        return text;
    default:
        return "";
    }
}

} // namespace qos
