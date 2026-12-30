#pragma once
#include "scr_variable.h"

#include <setjmp.h>

struct XAnim_s;
struct XAnimTree_s;

struct scr_anim_s
{
    union
    {
        struct
        {
            uint16_t index;
            uint16_t tree;
        };
        const char *linkPointer;
    };
};

enum $3FAD84344DD9017EDEA6C2E0F6A382A4 : __int32
{
    SCR_SYS_GAME = 0x1,
};

// The opcode numbers are those of jb_mp_s.dll (EmitOpcode 0x10224840, VM_Execute 0x10237800).
enum Opcode_t : __int32
{
    OP_End = 0,
    OP_Return = 1,
    OP_GetUndefined = 2,
    OP_GetZero = 3,
    OP_GetByte = 4,
    OP_GetNegByte = 5,
    OP_GetUnsignedShort = 6,
    OP_GetNegUnsignedShort = 7,
    OP_GetInteger = 8,
    OP_GetFloat = 9,
    OP_GetString = 10,
    OP_GetIString = 11,
    OP_GetVector = 12,
    OP_GetLevelObject = 13,
    OP_GetAnimObject = 14,
    OP_GetSelf = 15,
    OP_GetLevel = 16,
    OP_GetGame = 17,
    OP_GetAnim = 18,
    OP_GetAnimation = 19,
    OP_GetGameRef = 20,
    OP_GetFunction = 21,
    OP_CreateLocalVariable = 22,
    OP_RemoveLocalVariables = 23,
    OP_EvalLocalVariableCached0 = 24,
    OP_EvalLocalVariableCached1 = 25,
    OP_EvalLocalVariableCached2 = 26,
    OP_EvalLocalVariableCached3 = 27,
    OP_EvalLocalVariableCached4 = 28,
    OP_EvalLocalVariableCached5 = 29,
    OP_EvalLocalVariableCached = 30,
    OP_EvalLocalArrayCached = 31,
    OP_EvalArray = 32,
    OP_EvalLocalArrayRefCached0 = 33,
    OP_EvalLocalArrayRefCached = 34,
    OP_EvalArrayRef = 35,
    OP_ClearArray = 36,
    OP_EmptyArray = 37,
    OP_GetSelfObject = 38,
    OP_EvalLevelFieldVariable = 39,
    OP_EvalAnimFieldVariable = 40,
    OP_EvalSelfFieldVariable = 41,
    OP_EvalFieldVariable = 42,
    OP_EvalLevelFieldVariableRef = 43,
    OP_EvalAnimFieldVariableRef = 44,
    OP_EvalSelfFieldVariableRef = 45,
    OP_EvalFieldVariableRef = 46,
    OP_ClearFieldVariable = 47,
    OP_SafeCreateVariableFieldCached = 48,
    OP_SafeSetVariableFieldCached0 = 49,
    OP_SafeSetVariableFieldCached = 50,
    OP_SafeSetWaittillVariableFieldCached = 51,
    OP_clearparams = 52,
    OP_checkclearparams = 53,
    OP_EvalLocalVariableRefCached0 = 54,
    OP_EvalLocalVariableRefCached = 55,
    OP_SetLevelFieldVariableField = 56,
    OP_SetVariableField = 57,
    OP_SetAnimFieldVariableField = 58,
    OP_SetSelfFieldVariableField = 59,
    OP_SetLocalVariableFieldCached0 = 60,
    OP_SetLocalVariableFieldCached = 61,
    OP_CallBuiltin0 = 62,
    OP_CallBuiltin1 = 63,
    OP_CallBuiltin2 = 64,
    OP_CallBuiltin3 = 65,
    OP_CallBuiltin4 = 66,
    OP_CallBuiltin5 = 67,
    OP_CallBuiltin = 68,
    OP_CallBuiltinMethod0 = 69,
    OP_CallBuiltinMethod1 = 70,
    OP_CallBuiltinMethod2 = 71,
    OP_CallBuiltinMethod3 = 72,
    OP_CallBuiltinMethod4 = 73,
    OP_CallBuiltinMethod5 = 74,
    OP_CallBuiltinMethod = 75,
    OP_wait = 76,
    OP_waittillFrameEnd = 77,
    OP_PreScriptCall = 78,
    OP_ScriptFunctionCall2 = 79,
    OP_ScriptFunctionCall = 80,
    OP_ScriptFunctionCallPointer = 81,
    OP_ScriptMethodCall = 82,
    OP_ScriptMethodCallPointer = 83,
    OP_ScriptThreadCall = 84,
    OP_ScriptThreadCallPointer = 85,
    OP_ScriptMethodThreadCall = 86,
    OP_ScriptMethodThreadCallPointer = 87,
    OP_DecTop = 88,
    OP_CastFieldObject = 89,
    OP_EvalLocalVariableObjectCached = 90,
    OP_CastBool = 91,
    OP_BoolNot = 92,
    OP_BoolComplement = 93,
    OP_JumpOnFalse = 94,
    OP_JumpOnTrue = 95,
    OP_JumpOnFalseExpr = 96,
    OP_JumpOnTrueExpr = 97,
    OP_jump = 98,
    OP_jumpback = 99,
    OP_inc = 100,
    OP_dec = 101,
    OP_bit_or = 102,
    OP_bit_ex_or = 103,
    OP_bit_and = 104,
    OP_equality = 105,
    OP_inequality = 106,
    OP_less = 107,
    OP_greater = 108,
    OP_less_equal = 109,
    OP_greater_equal = 110,
    OP_shift_left = 111,
    OP_shift_right = 112,
    OP_plus = 113,
    OP_minus = 114,
    OP_multiply = 115,
    OP_divide = 116,
    OP_mod = 117,
    OP_size = 118,
    OP_waittillmatch = 119,
    OP_waittill = 120,
    OP_notify = 121,
    OP_endon = 122,
    OP_voidCodepos = 123,
    OP_switch = 124,
    OP_endswitch = 125,
    OP_vector = 126,
    OP_NOP = 127,
    OP_abort = 128,
    OP_object = 129,
    OP_thread_object = 130,
    OP_EvalLocalVariable = 131,
    OP_EvalLocalVariableRef = 132,
    OP_prof_begin = 133,
    OP_prof_end = 134,
    OP_breakpoint = 135,
    OP_assignmentBreakpoint = 136,
    OP_manualAndAssignmentBreakpoint = 137,
    OP_count = 138,
};

struct Scr_StringNode_s
{
    const char *text;
    Scr_StringNode_s *next;
};

struct function_stack_t
{
    const char *pos;
    uint32_t localId;
    uint32_t localVarCount;
    VariableValue *top;
    VariableValue *startTop;
};

struct function_frame_t
{
    function_stack_t fs;
    Vartype_t topType;
};

struct scrVmPub_t
{
    uint32_t* localVars;
    VariableValue* maxstack;
    int function_count;
    function_frame_t* function_frame;
    VariableValue* top;
    uint32_t inparamcount;
    uint32_t outparamcount;
    function_frame_t function_frame_start[32];
    VariableValue stack[2048];

    bool debugCode;
    bool abort_on_error;
    bool terminal_error;
    uint32_t breakpointOutparamcount;
};
static_assert(offsetof(scrVmPub_t, inparamcount) == 0x28);
static_assert(offsetof(scrVmPub_t, function_frame_start) == 0x30);
static_assert(offsetof(scrVmPub_t, stack) == 0x530);

struct FuncDebugData
{
    int breakpointCount;
    const char *name;
    int prof;
    int usage;
};

struct scrVmDebugPub_t
{
    FuncDebugData func_table[1024];
    int checkBreakon;
    int builtInTime;
    int dummy;
};

struct scrVmGlob_t
{
    VariableValue eval_stack[2];
    const char *dialog_error_message;
    int loading;
    int starttime;
    uint32_t localVarsStack[2048];
    bool recordPlace;

    char *lastFileName;
    int lastLine;
};

void Scr_Error(const char* error);

void(__cdecl* __cdecl Scr_GetFunction(const char** pName, int* type))();
void(__cdecl *__cdecl Scr_GetMethod(const char **pName, int *type))(scr_entref_t);

void __cdecl Scr_RegisterFunction(uintptr_t func, const char *name);

Scr_StringNode_s* __cdecl Scr_GetStringList(const char* filename, char** pBuf);

void __cdecl Scr_InitDebuggerSystem();
void __cdecl Scr_ShutdownDebuggerSystem(int restart);

int __cdecl Scr_GetFunctionHandle(const char* filename, const char* name);
int __cdecl Scr_GetStringUsage();
void __cdecl Scr_ShutdownGameStrings();
void __cdecl Scr_ClearErrorMessage();
void __cdecl Scr_Init();
void __cdecl Scr_Settings(int developer, int developer_script, int abort_on_error, bool errorDialog = false);
void __cdecl Scr_Shutdown();
void __cdecl Scr_SetLoading(int bLoading);
uint32_t __cdecl Scr_GetNumScriptThreads();
void __cdecl Scr_ClearOutParams();
char* __cdecl Scr_GetReturnPos(uint32_t* localId);
char* __cdecl Scr_GetNextCodepos(VariableValue* top, const char* pos, int opcode, int mode, uint32_t* localId);
void __cdecl VM_CancelNotify(uint32_t notifyListOwnerId, uint32_t startLocalId);
void __cdecl VM_CancelNotifyInternal(
    uint32_t notifyListOwnerId,
    uint32_t startLocalId,
    uint32_t notifyListId,
    uint32_t notifyNameListId,
    uint32_t stringValue);
bool __cdecl Scr_IsEndonThread(uint32_t localId);
uint32_t __cdecl Scr_GetWaittillThreadStackId(uint32_t localId, uint32_t startLocalId, uint32_t *stackParentId);
const char* __cdecl Scr_GetThreadPos(uint32_t localId);
uint32_t __cdecl Scr_GetWaitThreadStackId(uint32_t localId, uint32_t startLocalId, uint32_t *stackParentId);
void __cdecl Scr_NotifyNum(
    uint32_t entnum,
    uint32_t classnum,
    uint32_t stringValue,
    uint32_t paramcount);
void __cdecl Scr_NotifyLevel(uint32_t stringValue, uint32_t paramcount);
void __cdecl VM_Notify(uint32_t notifyListOwnerId, uint32_t stringValue, VariableValue* top);
void __cdecl Scr_CancelNotifyList(uint32_t notifyListOwnerId);
uint16_t __cdecl Scr_ExecThread(int handle, uint32_t paramcount);

uint16_t __cdecl Scr_ExecEntThreadNum(
    uint32_t entnum,
    uint32_t classnum,
    int handle,
    uint32_t paramcount);
void __cdecl Scr_AddExecThread(int handle, uint32_t paramcount);
void __cdecl Scr_FreeThread(uint16_t handle);
void __cdecl Scr_ExecCode(const char* pos, uint32_t localId);
void __cdecl Scr_InitSystem(int sys);
void __cdecl Scr_ShutdownSystem(uint8_t sys);
int __cdecl Scr_IsSystemActive(uint8_t sys);
int __cdecl Scr_GetInt(uint32_t index);
scr_anim_s __cdecl Scr_GetAnim(uint32_t index, XAnimTree_s* tree);
void Scr_ErrorInternal();
float __cdecl Scr_GetFloat(uint32_t index);
uint32_t __cdecl Scr_GetConstString(uint32_t index);
uint32_t __cdecl Scr_GetConstLowercaseString(uint32_t index);
const char* __cdecl Scr_GetString(uint32_t index);
uint32_t __cdecl Scr_GetConstStringIncludeNull(uint32_t index);
const char* __cdecl Scr_GetDebugString(uint32_t index);
uint32_t __cdecl Scr_GetConstIString(uint32_t index);
const char* __cdecl Scr_GetIString(uint32_t index);
void __cdecl Scr_GetVector(uint32_t index, float* vectorValue);
scr_entref_t __cdecl Scr_GetEntityRef(uint32_t index);
uint32_t __cdecl Scr_GetObject(uint32_t index);
int __cdecl Scr_GetType(uint32_t index);
const char* __cdecl Scr_GetTypeName(uint32_t index);
uint32_t __cdecl Scr_GetPointerType(uint32_t index);
VariableValue *__cdecl Scr_GetVariable(uint32_t index);
uint32_t __cdecl Scr_GetNumParam();
void __cdecl Scr_AddBool(uint32_t value);
void __cdecl Scr_AddInt(int value);
void __cdecl Scr_AddFloat(float value);
void __cdecl Scr_AddAnim(scr_anim_s value);
void __cdecl Scr_AddValue(const VariableValue *value);
void __cdecl Scr_AddUndefined();
void __cdecl Scr_AddObject(uint32_t id);
void __cdecl Scr_AddEntityNum(uint32_t entnum, uint32_t classnum);
void __cdecl Scr_AddStruct();
void __cdecl Scr_AddString(const char* value);
void __cdecl Scr_AddIString(const char* value);
void __cdecl Scr_AddConstString(uint32_t value);
void __cdecl Scr_AddVector(const float* value);
void __cdecl Scr_MakeArray();
void __cdecl Scr_AddArray();
void __cdecl Scr_AddArrayStringIndexed(uint32_t stringValue);
void __cdecl Scr_Error(const char* error);
void __cdecl Scr_TerminalError(const char* error);
void __cdecl Scr_ParamError(uint32_t index, const char* error);
void __cdecl Scr_ObjectError(const char* error);
char __cdecl SetEntityFieldValue(uint32_t classnum, int entnum, int offset, VariableValue* value);
VariableValue __cdecl GetEntityFieldValue(uint32_t classnum, int entnum, int offset);
void __cdecl Scr_SetStructField(uint32_t structId, uint32_t index);
void __cdecl Scr_SetDynamicEntityField(uint32_t entnum, uint32_t classnum, uint32_t index);
void VM_Endon(uint32_t notifyListOwnerId, uint32_t localId, uint32_t name);
void __cdecl Scr_IncTime();
void __cdecl Scr_RunCurrentThreads();
void __cdecl VM_UnarchiveStack(uint32_t startLocalId, VariableStackBuffer* stackValue);
void __cdecl Scr_ResetTimeout();
int __cdecl Scr_IsStackClear();
void __cdecl Scr_StackClear();
void __cdecl Scr_DoProfile(float minTime);
void __cdecl Scr_DoProfileBuiltin(float minTime);

extern scrVmPub_t scrVmPub;
extern scrVmDebugPub_t scrVmDebugPub;

inline uint32_t Scr_GetLocalVar(const char *pos)
{
    return scrVmPub.localVars[-*(const unsigned char *)pos];
}

extern int g_script_error_level;
extern jmp_buf g_script_error[33];
