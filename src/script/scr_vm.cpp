#include <universal/q_shared.h>
#include "scr_host.h"
#include <algorithm>
#include <universal/q_shared.h>
#include "scr_vm.h"

#include "scr_animtree.h"
#include "scr_parser.h"
#include "scr_main.h"
#include "scr_stringlist.h"




#include <universal/com_memory.h>
#include <universal/com_files.h>
#include "scr_memorytree.h"
#include "scr_parsetree.h"
#include <qcommon/threads.h>
#include "scr_compiler.h"

#include <setjmp.h>
#include "scr_variable.h"
#include <qcommon/qcommon.h>
#include <Windows.h>
#include <universal/q_parse.h>
#include <cstdint>
#include <qcommon/buildnumber.h>
#include <stringed/stringed_hooks.h>
#include <qcommon/cmd.h>

static unsigned short Scr_ReadUnsignedShort(const char **pos)
{
    unsigned short value = *(const unsigned short *)*pos;
    *pos += sizeof(unsigned short);
    return value;
}

static const char *Scr_ReadCodePos(const char **pos)
{
    const char *value = *(const char *const *)*pos;
    *pos += sizeof(const char *);
    return value;
}

static __declspec(noinline) void __cdecl VM_TrimStack(uint32_t startLocalId, VariableStackBuffer* stackValue, bool fromEndon);

static void __cdecl VM_TerminateTime(uint32_t timeId);

static void __cdecl VM_TerminateStack(uint32_t endLocalId, uint32_t startLocalId, VariableStackBuffer* stackValue);

static void VM_Shutdown();

static __forceinline void VM_SetTime();

static __forceinline void __cdecl VM_Resume(uint32_t timeId);

static uint32_t __cdecl VM_Execute(uint32_t localId, const char *pos, uint32_t paramcount);

static const dvar_s* Scr_VM_Init();

static void __cdecl Scr_TerminateWaittillThread(uint32_t localId, uint32_t startLocalId);

static void __cdecl Scr_TerminateWaitThread(uint32_t localId, uint32_t startLocalId);

static void __cdecl Scr_TerminateThread(uint32_t localId);

static void __cdecl Scr_TerminateRunningThread(uint32_t localId);

static void __cdecl Scr_SetErrorMessage(const char* error);

static const char* __cdecl Scr_GetStackThreadPos(uint32_t endLocalId, VariableStackBuffer* stackValue, bool killThread);

static const char* __cdecl Scr_GetRunningThreadPos(uint32_t localId);

static void __cdecl Scr_CancelWaittill(uint32_t startLocalId);

static int __cdecl Scr_AddLocalVars(uint32_t localId);

static void IncInParam();

extern scrVarPub_t scrVarPub;

#undef GetObject

#pragma warning(push)
#pragma warning( disable : 4146 )

scrVmPub_t scrVmPub;
static scrVmGlob_t scrVmGlob;
jmp_buf g_script_error[33];
int g_script_error_level;
static int32_t g_script_error_largeLocalMark[33];
scrVmDebugPub_t scrVmDebugPub;

function_stack_t fs;

static const dvar_s *loading_sre_fatal;

uint32_t opcode;
static int caseCount;
static int thread_count;

Scr_StringNode_s* __cdecl Scr_GetStringList(const char* filename, char** pBuf)
{
    Scr_StringNode_s* v3 = NULL;
    Scr_StringNode_s* head = NULL;
    char* buf = NULL;
    char* end = NULL;
    int len = 0;
    fileHandle_t f = 0;
    Scr_StringNode_s** pTail = NULL;
    char* text = NULL;

    len = FS_FOpenFileByMode((char*)filename, &f, FS_READ);
    if (len >= 0)
    {
        buf = (char*)Hunk_AllocDebugMem(len + 1);
        *pBuf = buf;
        FS_Read((unsigned char*)buf, len, f);
        buf[len] = 0;
        FS_FCloseFile(f);
        head = 0;
        pTail = &head;
        end = buf;
        for (text = buf; *text; text = end)
        {
            while (*end != 10 && *end != 13)
            {
                if (!*end)
                    goto LABEL_10;
                ++end;
            }
            *end++ = 0;
        LABEL_10:
            if (*end == 10)
                ++end;
            v3 = (Scr_StringNode_s*)Hunk_AllocDebugMem(sizeof(Scr_StringNode_s));
            *pTail = v3;
            v3->text = text;
            v3->next = 0;
            pTail = &v3->next;
        }
        return head;
    }
    else
    {
        *pBuf = 0;
        return 0;
    }
}

void __cdecl Scr_ClearErrorMessage()
{
    Scr_StoreErrorMessage(0);
    scrVmGlob.dialog_error_message = 0;
    Scr_StoreErrorIndex(0);
}

void __cdecl Scr_Init()
{
    if (scrVarPub.bInited)
        MyAssertHandler(".\\script\\scr_vm.cpp", 169, 0, "%s", "!scrVarPub.bInited");
    Scr_InitClassMap();
    Scr_VM_Init();
    scrCompilePub.script_loading = 0;
    scrAnimPub.animtree_loading = 0;
    scrAnimPub.animtrees = 0;
    scrCompilePub.scripts = 0;
    scrCompilePub.scriptsCount = 0;
    scrCompilePub.builtinFunc = 0;
    scrCompilePub.loadedscripts = 0;
    scrCompilePub.builtinMeth = 0;
    scrVarPub.bInited = 1;
}

static const dvar_s* Scr_VM_Init()
{
    const dvar_s* result;

    SCR_SET_VAR_USAGE_POS("<script init variable>");
    scrVmPub.maxstack = &scrVmPub.stack[2047];
    scrVmPub.top = scrVmPub.stack;
    scrVmPub.function_count = 0;
    scrVmPub.function_frame = scrVmPub.function_frame_start;
    scrVmPub.localVars = (uint32_t*)&scrVmGlob.starttime;
    scrVarPub.evaluate = 0;

    scrVmPub.debugCode = 0;
    Scr_ClearErrorMessage();
    scrVmPub.terminal_error = 0;
    scrVmPub.inparamcount = 0;
    scrVmPub.outparamcount = 0;
    scrVarPub.tempVariable = AllocValue(VARIABLELIST_CHILD_BEGIN);
    scrVarPub.timeArrayId = 0;
    scrVarPub.pauseArrayId = 0;
    scrVarPub.notifyArrayId = 0;
    scrVarPub.stackArrayId = 0;
    scrVarPub.levelId = 0;
    scrVarPub.gameId = 0;
    scrVarPub.animId = 0;
    scrVarPub.freeEntList = 0;
    scrVmPub.stack[0].type = VAR_CODEPOS;
    scrVmGlob.loading = 0;
    scrVmGlob.recordPlace = 0;
    scrVmGlob.lastFileName = 0;
    scrVmGlob.lastLine = 0;
    SCR_DEV_COUNT(scrVarDev.ext_threadcount = 0);
    SCR_DEV_COUNT(scrVarDev.numScriptThreads = 0);
    SCR_SET_VAR_USAGE_POS(0);

    result = Dvar_RegisterBool("loading_sre_fatal", true, DVAR_NOFLAG, "Loading errors prevent level from loading.");
    loading_sre_fatal = result;
    return result;
}

// jb_mp_s: 0x10234BC0. The DLL passes developer || logfile, developer_script, developer and com_scripterrordialog.
void __cdecl Scr_Settings(int developer, int developer_script, int abort_on_error, bool errorDialog)
{
    scrVarDev.errorDialog = errorDialog;
    scrVarDev.developer = developer != 0;
    scrVarPub.developer_script = developer_script != 0;
    scrVmPub.abort_on_error = abort_on_error != 0;
}

void __cdecl Scr_Shutdown()
{
    if (scrVarPub.bInited)
    {
        scrVarPub.bInited = 0;
        VM_Shutdown();
        Scr_ShutdownVariables();
    }
}

static void VM_Shutdown()
{
    if (scrVarPub.tempVariable)
    {
        FreeValue(VARIABLELIST_CHILD_BEGIN, scrVarPub.tempVariable);
        scrVarPub.tempVariable = 0;
    }
}

void __cdecl Scr_SetLoading(int bLoading)
{
    scrVmGlob.loading = bLoading;
}

uint32_t __cdecl Scr_GetNumScriptThreads()
{
    return scrVarDev.numScriptThreads;
}

void __cdecl Scr_ClearOutParams()
{
    while (scrVmPub.outparamcount)
    {
        RemoveRefToValue(scrVmPub.top->type, scrVmPub.top->u);
        --scrVmPub.top;
        --scrVmPub.outparamcount;
    }
}

char* __cdecl Scr_GetReturnPos(uint32_t* localId)
{
    char* pos;

    if (scrVmPub.function_count <= 1)
        return 0;
    pos = (char*)scrVmPub.function_frame[-1].fs.pos;
    if (pos == &g_EndPos)
        return 0;
    *localId = scrVmPub.function_frame[-1].fs.localId;
    return pos;
}

char* __cdecl Scr_GetNextCodepos(VariableValue* top, const char* pos, int opcode, int mode, uint32_t* localId)
{
    VariableValue value;
    uint16_t jumpOffset;
    uintptr_t caseValue;
    uintptr_t currentCaseValue;
    const char *currentCodePos;
    int caseCount;

    *localId = scrVmPub.function_frame->fs.localId;
    while (1)
    {
        ++pos;
        iassert(!scrVarDev.error_message);
        iassert(top);
        iassert(pos);
        iassert(scrVarPub.evaluate);

        if (mode == 2)
        {
            switch (opcode)
            {
            case OP_ScriptMethodCall:
            case OP_ScriptMethodThreadCall:
                if (top->type != VAR_POINTER)
                    break;
                [[fallthrough]];
            case OP_ScriptFunctionCall2:
            case OP_ScriptFunctionCall:
            case OP_ScriptThreadCall:
                if (scrVmPub.function_count >= 32)
                    break;
                *localId = 0;
                return *(char **)pos;

            case OP_ScriptMethodCallPointer:
            case OP_ScriptMethodThreadCallPointer:
                if (top[-1].type != VAR_POINTER)
                    break;
                [[fallthrough]];
            case OP_ScriptFunctionCallPointer:
            case OP_ScriptThreadCallPointer:
                if (top->type != VAR_FUNCTION || scrVmPub.function_count >= 32)
                    break;
                *localId = 0;
                return (char *)top->u.codePosValue;

            default:
                break;
            }
        }

        switch (opcode)
        {
        case OP_End:
        case OP_Return:
            return Scr_GetReturnPos(localId);

        case OP_GetUndefined:
        case OP_GetZero:
        case OP_GetLevelObject:
        case OP_GetAnimObject:
        case OP_GetSelf:
        case OP_GetLevel:
        case OP_GetGame:
        case OP_GetAnim:
        case OP_GetGameRef:
        case OP_EvalLocalVariableCached0:
        case OP_EvalLocalVariableCached1:
        case OP_EvalLocalVariableCached2:
        case OP_EvalLocalVariableCached3:
        case OP_EvalLocalVariableCached4:
        case OP_EvalLocalVariableCached5:
        case OP_EvalArray:
        case OP_EvalLocalArrayRefCached0:
        case OP_EvalArrayRef:
        case OP_ClearArray:
        case OP_EmptyArray:
        case OP_GetSelfObject:
        case OP_SafeSetVariableFieldCached0:
        case OP_clearparams:
        case OP_checkclearparams:
        case OP_EvalLocalVariableRefCached0:
        case OP_SetVariableField:
        case OP_SetLocalVariableFieldCached0:
        case OP_wait:
        case OP_waittillFrameEnd:
        case OP_PreScriptCall:
        case OP_DecTop:
        case OP_CastFieldObject:
        case OP_CastBool:
        case OP_BoolNot:
        case OP_BoolComplement:
        case OP_inc:
        case OP_dec:
        case OP_bit_or:
        case OP_bit_ex_or:
        case OP_bit_and:
        case OP_equality:
        case OP_inequality:
        case OP_less:
        case OP_greater:
        case OP_less_equal:
        case OP_greater_equal:
        case OP_shift_left:
        case OP_shift_right:
        case OP_plus:
        case OP_minus:
        case OP_multiply:
        case OP_divide:
        case OP_mod:
        case OP_size:
        case OP_waittill:
        case OP_notify:
        case OP_endon:
        case OP_voidCodepos:
        case OP_vector:
        case OP_NOP:
        case OP_abort:
        case OP_breakpoint:
        case OP_assignmentBreakpoint:
        case OP_manualAndAssignmentBreakpoint:
        case OP_ScriptFunctionCallPointer:
        case OP_ScriptMethodCallPointer:
            break;

        case OP_GetByte:
        case OP_GetNegByte:
        case OP_RemoveLocalVariables:
        case OP_EvalLocalVariableCached:
        case OP_EvalLocalArrayCached:
        case OP_EvalLocalArrayRefCached:
        case OP_SafeSetVariableFieldCached:
        case OP_SafeSetWaittillVariableFieldCached:
        case OP_EvalLocalVariableRefCached:
        case OP_SetLocalVariableFieldCached:
        case OP_EvalLocalVariableObjectCached:
        case OP_ScriptThreadCallPointer:
        case OP_ScriptMethodThreadCallPointer:
        case OP_waittillmatch:
        case OP_prof_begin:
        case OP_prof_end:
            pos += 1;
            break;

        case OP_GetUnsignedShort:
        case OP_GetNegUnsignedShort:
        case OP_GetString:
        case OP_GetIString:
        case OP_CreateLocalVariable:
        case OP_EvalLevelFieldVariable:
        case OP_EvalAnimFieldVariable:
        case OP_EvalSelfFieldVariable:
        case OP_EvalFieldVariable:
        case OP_EvalLevelFieldVariableRef:
        case OP_EvalAnimFieldVariableRef:
        case OP_EvalSelfFieldVariableRef:
        case OP_EvalFieldVariableRef:
        case OP_ClearFieldVariable:
        case OP_SafeCreateVariableFieldCached:
        case OP_SetLevelFieldVariableField:
        case OP_SetAnimFieldVariableField:
        case OP_SetSelfFieldVariableField:
        case OP_CallBuiltin0:
        case OP_CallBuiltin1:
        case OP_CallBuiltin2:
        case OP_CallBuiltin3:
        case OP_CallBuiltin4:
        case OP_CallBuiltin5:
        case OP_CallBuiltinMethod0:
        case OP_CallBuiltinMethod1:
        case OP_CallBuiltinMethod2:
        case OP_CallBuiltinMethod3:
        case OP_CallBuiltinMethod4:
        case OP_CallBuiltinMethod5:
        case OP_thread_object:
        case OP_EvalLocalVariable:
        case OP_EvalLocalVariableRef:
            pos += 2;
            break;

        case OP_CallBuiltin:
        case OP_CallBuiltinMethod:
            pos += 3;
            break;

        case OP_GetFloat:
            pos += sizeof(float);
            break;

        case OP_GetVector:
            pos += 3 * sizeof(float);
            break;

        case OP_GetInteger:
        case OP_GetAnimation:
            pos += 8;
            break;

        case OP_GetFunction:
        case OP_ScriptFunctionCall2:
        case OP_ScriptFunctionCall:
        case OP_ScriptMethodCall:
            pos += sizeof(const char *);
            break;

        case OP_ScriptThreadCall:
        case OP_ScriptMethodThreadCall:
            pos += sizeof(const char *) + 1;
            break;

        case OP_object:
            pos += 2 * sizeof(uintptr_t);
            break;

        case OP_JumpOnFalse:
        case OP_JumpOnFalseExpr:
        case OP_JumpOnTrue:
        case OP_JumpOnTrueExpr:
            value = *top;
            AddRefToValue(value.type, value.u);
            Scr_CastBool(&value);
            jumpOffset = *(const uint16_t *)pos;
            pos += 2;
            if (scrVarDev.error_message)
                break;
            iassert(value.type == VAR_INTEGER);
            if (opcode == OP_JumpOnFalse || opcode == OP_JumpOnFalseExpr)
                return value.u.intValue ? (char *)pos : (char *)&pos[jumpOffset];
            return value.u.intValue ? (char *)&pos[jumpOffset] : (char *)pos;

        case OP_jump:
            return (char *)&pos[*(const int *)pos + 8];

        case OP_jumpback:
            return (char *)&pos[-*(const uint16_t *)pos + 2];

        case OP_switch:
            pos = &pos[*(const int *)pos + 8];
            caseCount = *(const uint16_t *)pos;
            pos += 2;
            if (top->type == VAR_STRING)
            {
                caseValue = top->u.stringValue;
            }
            else
            {
                if (top->type != VAR_INTEGER || !IsValidArrayIndex(top->u.intValue))
                    return (char *)&pos[16 * caseCount];
                caseValue = GetInternalVariableIndex(top->u.intValue);
            }
            if (!caseCount)
                return (char *)pos;
            iassert(caseValue);
            do
            {
                currentCaseValue = *(const uintptr_t *)pos;
                currentCodePos = *(const char *const *)(pos + 8);
                pos += 16;
                if (currentCaseValue == caseValue)
                {
                    iassert(currentCodePos);
                    return (char *)currentCodePos;
                }
                --caseCount;
            } while (caseCount);
            if (!currentCaseValue)
            {
                pos = currentCodePos;
                iassert(pos);
            }
            return (char *)pos;

        case OP_endswitch:
            return (char *)&pos[16 * *(const uint16_t *)pos + 2];

        default:
            if (!alwaysfails)
            {
                MyAssertHandler(".\\script\\scr_vm.cpp", 2704, 0, va("unknown opcode %d", opcode));
            }
            break;
        }

        Scr_ClearErrorMessage();
        opcode = *pos;
        if (opcode != OP_SetVariableField)
            return (char *)pos;
    }
}

void __cdecl VM_CancelNotify(uint32_t notifyListOwnerId, uint32_t startLocalId)
{
    uint32_t notifyListId;
    uint32_t notifyNameListId;
    uint32_t stringValue;

    notifyListId = FindObject(scrVarPub.notifyArrayId, FindObjectVariable(scrVarPub.notifyArrayId, notifyListOwnerId));
    stringValue = Scr_GetThreadNotifyName(startLocalId);
    iassert(stringValue);
    notifyNameListId = FindObject(notifyListId, FindVariable(notifyListId, stringValue));
    VM_CancelNotifyInternal(notifyListOwnerId, startLocalId, notifyListId, notifyNameListId, stringValue);
}

static __forceinline void VM_CancelNotifyInternalBody(
    uint32_t notifyListOwnerId,
    uint32_t startLocalId,
    uint32_t notifyListId,
    uint32_t notifyNameListId,
    uint32_t stringValue)
{
    iassert(stringValue == Scr_GetThreadNotifyName(startLocalId));
    iassert(notifyListId == FindObject(scrVarPub.notifyArrayId, FindObjectVariable(scrVarPub.notifyArrayId, notifyListOwnerId)));
    iassert(notifyNameListId == FindObject(notifyListId, FindVariable(notifyListId, stringValue)));

    Scr_RemoveThreadNotifyName(startLocalId);
    RemoveObjectVariable(notifyNameListId, startLocalId);
    if (!GetArraySize(notifyNameListId))
    {
        RemoveVariable(notifyListId, stringValue);
        if (!GetArraySize(notifyListId))
            RemoveObjectVariable(scrVarPub.notifyArrayId, notifyListOwnerId);
    }
}

void __cdecl VM_CancelNotifyInternal(
    uint32_t notifyListOwnerId,
    uint32_t startLocalId,
    uint32_t notifyListId,
    uint32_t notifyNameListId,
    uint32_t stringValue)
{
    VM_CancelNotifyInternalBody(notifyListOwnerId, startLocalId, notifyListId, notifyNameListId, stringValue);
}

bool __cdecl Scr_IsEndonThread(uint32_t localId)
{
    uint32_t stackId;
    uint32_t stackParentId;
    uint32_t type;

    if (GetObjectType(localId) != VAR_NOTIFY_THREAD)
        return 0;
    if (GetStartLocalId(localId) != localId)
        return 0;
    stackId = Scr_GetWaittillThreadStackId(localId, localId, &stackParentId);
    type = GetValueType(Scr_GetChildBankBegin(stackParentId), stackId);
    if (type)
    {
        if (type != VAR_STACK)
            MyAssertHandler(".\\script\\scr_vm.cpp", 3348, 0, "%s", "(type == VAR_UNDEFINED) || (type == VAR_STACK)");
    }
    return type == VAR_UNDEFINED;
}

uint32_t __cdecl Scr_GetWaittillThreadStackId(uint32_t localId, uint32_t startLocalId, uint32_t *stackParentId)
{
    uint16_t ThreadNotifyName;
    uint32_t ObjectVariable;
    VariableValueInternal_u Object;
    uint32_t v5;
    VariableValueInternal_u* VariableValueAddress;
    uint32_t Variable;
    uint32_t v8;
    VariableValueInternal_u v9;
    uint32_t stringValue;
    VariableValueInternal_u notifyListId;
    uint32_t selfId;

    iassert(Scr_IsDeveloper());
    ThreadNotifyName = Scr_GetThreadNotifyName(startLocalId);
    stringValue = ThreadNotifyName;
    if (!ThreadNotifyName)
    {
        *stackParentId = scrVarPub.stackArrayId;
        return FindObjectVariable(scrVarPub.stackArrayId, startLocalId);
    }
    selfId = Scr_GetSelf(startLocalId);
    ObjectVariable = FindObjectVariable(scrVarPub.pauseArrayId, selfId);
    Object = FindObject(scrVarPub.pauseArrayId, ObjectVariable);
    v5 = FindObjectVariable(Object.u.stringValue, startLocalId);
    VariableValueAddress = GetVariableValueAddress(Object.u.stringValue, v5);
    Variable = FindObjectVariable(scrVarPub.notifyArrayId, VariableValueAddress->u.intValue);
    notifyListId = FindObject(scrVarPub.notifyArrayId, Variable);
    v8 = FindVariable(notifyListId.u.stringValue, stringValue);
    v9 = FindObject(notifyListId.u.stringValue, v8);
    *stackParentId = v9.u.stringValue;
    return FindObjectVariable(v9.u.stringValue, startLocalId);
}

const char* __cdecl Scr_GetThreadPos(uint32_t localId)
{
    uint32_t ValueType;
    uint32_t v3;
    VariableValueInternal_u* VariableValueAddress;
    uint32_t ObjectType;
    uint32_t stackId;
    uint32_t stackParentId;
    uint32_t startLocalId;

    iassert(Scr_IsDeveloper());
    startLocalId = GetStartLocalId(localId);
    ObjectType = GetObjectType(startLocalId);
    switch (ObjectType)
    {
    case VAR_THREAD:
        return Scr_GetRunningThreadPos(localId);
    case VAR_NOTIFY_THREAD:
        stackId = Scr_GetWaittillThreadStackId(localId, startLocalId, &stackParentId);
        if (!stackId)
            MyAssertHandler(".\\script\\scr_vm.cpp", 3396, 0, "%s", "stackId");
        if (GetValueType(Scr_GetChildBankBegin(stackParentId), stackId) != VAR_STACK)
        {
            ValueType = GetValueType(Scr_GetChildBankBegin(stackParentId), stackId);
            MyAssertHandler(
                ".\\script\\scr_vm.cpp",
                3397,
                0,
                "%s\n\t(GetValueType( stackId )) = %i",
                "(GetValueType( stackId ) == VAR_STACK)",
                ValueType);
        }
        goto LABEL_21;
    case VAR_TIME_THREAD:
        stackId = Scr_GetWaitThreadStackId(localId, startLocalId, &stackParentId);
        if (!stackId)
            MyAssertHandler(".\\script\\scr_vm.cpp", 3402, 0, "%s", "stackId");
        if (GetValueType(Scr_GetChildBankBegin(stackParentId), stackId) != VAR_STACK)
        {
            v3 = GetValueType(Scr_GetChildBankBegin(stackParentId), stackId);
            MyAssertHandler(
                ".\\script\\scr_vm.cpp",
                3403,
                0,
                "%s\n\t(GetValueType( stackId )) = %i",
                "(GetValueType( stackId ) == VAR_STACK)",
                v3);
        }
    LABEL_21:
        VariableValueAddress = GetVariableValueAddress(stackParentId, stackId);
        return Scr_GetStackThreadPos(localId, VariableValueAddress->u.stackValue, 0);
    }
    if (!alwaysfails)
        MyAssertHandler(".\\script\\scr_vm.cpp", 3407, 0, "unreachable");
    return 0;
}

static const char* __cdecl Scr_GetStackThreadPos(uint32_t endLocalId, VariableStackBuffer* stackValue, bool killThread)
{
    const char* pos;
    uint32_t startLocalId;
    uint32_t localId;
    const char* buf;
    const char* bufa;
    int size;
    uint32_t parentLocalId;
    VariableUnion u;

    iassert(Scr_IsDeveloper());
    startLocalId = GetStartLocalId(endLocalId);
    if (!startLocalId)
        MyAssertHandler(".\\script\\scr_vm.cpp", 3012, 0, "%s", "startLocalId");
    size = stackValue->size;
    localId = stackValue->localId;
    buf = &stackValue->buf[SCR_STACK_VALUE_SIZE * size];
    pos = stackValue->pos;
    while (size)
    {
        bufa = buf - sizeof(VariableUnion);
        memcpy(&u, bufa, sizeof(VariableUnion));
        buf = bufa - 1;
        --size;
        if (*buf == VAR_CODEPOS)
        {
            parentLocalId = GetParentLocalId(localId);
            if (localId == endLocalId)
            {
                if (startLocalId == localId)
                    MyAssertHandler(".\\script\\scr_vm.cpp", 3044, 0, "%s", "startLocalId != localId");
                break;
            }
            localId = parentLocalId;
            if (!u.codePosValue)
                MyAssertHandler(".\\script\\scr_vm.cpp", 3039, 0, "%s", "u.codePosValue");
            pos = u.codePosValue;
        }
    }
    return pos;
}

static const char* __cdecl Scr_GetRunningThreadPos(uint32_t localId)
{
    int function_count;

    iassert(Scr_IsDeveloper());
    if (!scrVmPub.function_count)
        MyAssertHandler(".\\script\\scr_vm.cpp", 3179, 0, "%s", "scrVmPub.function_count");
    for (function_count = scrVmPub.function_count; function_count; --function_count)
    {
        if (scrVmPub.function_frame_start[function_count].fs.localId == localId)
            return &g_EndPos != scrVmPub.function_frame_start[function_count].fs.pos
            ? scrVmPub.function_frame_start[function_count].fs.pos
            : 0;
    }
    if (!alwaysfails)
        MyAssertHandler(".\\script\\scr_vm.cpp", 3191, 0, "unreachable");
    return 0;
}

uint32_t __cdecl Scr_GetWaitThreadStackId(uint32_t localId, uint32_t startLocalId, uint32_t *stackParentId)
{
    uint32_t Variable;
    uint32_t time;
    VariableValueInternal_u id;

    iassert(Scr_IsDeveloper());
    time = Scr_GetThreadWaitTime(startLocalId);
    Variable = FindVariable(scrVarPub.timeArrayId, time);
    id = FindObject(scrVarPub.timeArrayId, Variable);
    *stackParentId = id.u.stringValue;
    return FindObjectVariable(id.u.stringValue, startLocalId);
}

static void Scr_NotifyId(uint32_t id, uint32_t stringValue, uint32_t paramcount);

__declspec(noinline) void __cdecl Scr_NotifyNum(
    uint32_t entnum,
    uint32_t classnum,
    uint32_t stringValue,
    uint32_t paramcount)
{
    const uint32_t entId = FindEntityId(entnum, classnum);
    Scr_NotifyId(entId, stringValue, paramcount);
}

void __cdecl Scr_NotifyLevel(uint32_t stringValue, uint32_t paramcount)
{
    Scr_NotifyId(scrVarPub.levelId, stringValue, paramcount);
}

static void Scr_NotifyId(uint32_t id, uint32_t stringValue, uint32_t paramcount)
{
    SL_CheckExists(stringValue);
    const char *varUsagePos = scrVarDev.varUsagePos;
    if (!scrVarDev.varUsagePos)
        SCR_SET_VAR_USAGE_POS("<script notify variable>");
    iassert(scrVarPub.timeArrayId);
    iassert(paramcount <= scrVmPub.inparamcount);

    Scr_ClearOutParams();
    VariableValue *startTop = scrVmPub.top - paramcount;
    const uint32_t inparamcount = scrVmPub.inparamcount - paramcount;

    if (id)
    {
        const Vartype_t type = startTop->type;
        startTop->type = VAR_PRECODEPOS;
        scrVmPub.inparamcount = 0;
        VM_Notify(id, stringValue, scrVmPub.top);
        startTop->type = type;
    }

    while (scrVmPub.top != startTop)
    {
        RemoveRefToValue(scrVmPub.top->type, scrVmPub.top->u);
        --scrVmPub.top;
    }

    scrVmPub.inparamcount = inparamcount;
    iassert(!scrVmPub.outparamcount);
    SCR_SET_VAR_USAGE_POS(varUsagePos);
    SL_CheckExists(stringValue);
}

void __cdecl VM_Notify(uint32_t notifyListOwnerId, uint32_t stringValue, VariableValue* top)
{
    uint32_t notifyListId = FindObjectVariable(scrVarPub.notifyArrayId, notifyListOwnerId);
    if (!notifyListId)
        return;

    notifyListId = FindObject(scrVarPub.notifyArrayId, notifyListId);
    iassert(notifyListId);

    uint32_t notifyNameListId = FindVariable(notifyListId, stringValue);
    if (!notifyNameListId)
        return;

    notifyNameListId = FindObject(notifyListId, notifyNameListId);
    iassert(notifyNameListId);
    AddRefToObject(notifyNameListId);
    iassert(!scrVarPub.evaluate);
    scrVarPub.evaluate = 1;

    const uint32_t bankBegin = Scr_GetChildBankBegin(notifyNameListId);
    uint32_t notifyListIndex;

    for (;;)
    {
        notifyListIndex = FindLastSibling(notifyNameListId);
    next:
        if (!notifyListIndex)
            break;

        const uint32_t notifyListEntry = Scr_GetVarId(bankBegin, notifyListIndex);
        iassert(notifyListEntry);
        const uint32_t startLocalId = GetVariableKeyObject(bankBegin, notifyListEntry);
        const uint32_t selfId = Scr_GetSelf(startLocalId);
        const uint32_t selfNameId = FindObject(scrVarPub.pauseArrayId, FindObjectVariable(scrVarPub.pauseArrayId, selfId));

        if (GetValueType(bankBegin, notifyListEntry) != VAR_UNDEFINED)
        {
            iassert(GetValueType(bankBegin, notifyListEntry) == VAR_STACK);
            VariableStackBuffer *stackValue = GetVariableValueAddress(notifyNameListId, notifyListEntry)->u.stackValue;
            bool bNoStack;

            if (*((const byte *)stackValue->pos - 1) == OP_waittillmatch)
            {
                const int matchCount = *(const byte *)stackValue->pos;
                int size = matchCount;
                iassert(size <= stackValue->size);
                const char *buf = &stackValue->buf[SCR_STACK_VALUE_SIZE * (stackValue->size - size)];
                VariableValue *currentValue = top;

                while (size)
                {
                    iassert(currentValue->type != VAR_CODEPOS);
                    if (currentValue->type == VAR_PRECODEPOS)
                        goto mismatch;

                    VariableValue tempValue3;
                    tempValue3.type = (Vartype_t)*(const byte *)buf;
                    --size;
                    iassert(tempValue3.type != VAR_CODEPOS);
                    if (tempValue3.type == VAR_PRECODEPOS)
                        break;

                    memcpy(&tempValue3.u, buf + 1, sizeof(VariableUnion));
                    buf += SCR_STACK_VALUE_SIZE;
                    AddRefToValue(tempValue3.type, tempValue3.u);

                    VariableValue tempValue2 = *currentValue;
                    AddRefToValue(tempValue2.type, tempValue2.u);

                    Scr_EvalEquality(&tempValue3, &tempValue2);
                    if (scrVarDev.error_message)
                    {
                        RuntimeError((char *)stackValue->pos, matchCount - size + 3, scrVarDev.error_message, scrVmGlob.dialog_error_message);
                        Scr_ClearErrorMessage();
                        goto mismatch;
                    }

                    if (!tempValue3.u.intValue)
                        goto mismatch;

                    --currentValue;
                }

                ++stackValue->pos;
                bNoStack = true;
            }
            else
            {
                iassert(top->type != VAR_CODEPOS);
                bNoStack = top->type == VAR_PRECODEPOS;
            }

            {
                VariableValue tempValue;
                tempValue.type = VAR_STACK;
                tempValue.u.stackValue = stackValue;
                const uint32_t id = GetArray(scrVarPub.timeArrayId, GetVariable(scrVarPub.timeArrayId, scrVarPub.time));
                const uint32_t stackId = GetNewObjectVariable(id, startLocalId);
                SetNewVariableValue(id, stackId, &tempValue);
                VariableValueInternal_u *stackValueAddress = GetVariableValueAddress(id, stackId);

                VM_CancelNotifyInternalBody(notifyListOwnerId, startLocalId, notifyListId, notifyNameListId, stringValue);
                RemoveObjectVariable(selfNameId, startLocalId);
                if (!GetArraySize(selfNameId))
                    RemoveObjectVariable(scrVarPub.pauseArrayId, selfId);
                Scr_SetThreadWaitTime(startLocalId, scrVarPub.time);

                if (!bNoStack)
                {

                    iassert(top->type != VAR_PRECODEPOS);
                    iassert(top->type != VAR_CODEPOS);
                    const int size = stackValue->size;
                    int newSize = size;
                    VariableValue *currentValue = top;

                    do
                    {
                        --currentValue;
                        ++newSize;
                        iassert(currentValue->type != VAR_CODEPOS);
                    } while (currentValue->type != VAR_PRECODEPOS);

                    iassert(newSize >= 0 && newSize < (1 << 16));

                    const int len = SCR_STACK_VALUE_SIZE * size;
                    const int bufLen = SCR_STACK_VALUE_SIZE * newSize + offsetof(VariableStackBuffer, buf);

                    if (!MT_Realloc(stackValue->bufLen, bufLen))
                    {
                        VariableStackBuffer *newStackValue = (VariableStackBuffer *)MT_Alloc(bufLen, MT_TYPE_THREAD);
                        newStackValue->bufLen = bufLen;
                        newStackValue->pos = stackValue->pos;
                        newStackValue->localId = stackValue->localId;
                        memcpy(newStackValue->buf, stackValue->buf, len);
                        MT_Free((byte *)stackValue, stackValue->bufLen);
                        stackValue = newStackValue;
                        stackValueAddress->u.stackValue = newStackValue;
                    }

                    char *buf = &stackValue->buf[len];
                    stackValue->size = newSize;
                    newSize -= size;
                    iassert(newSize);

                    do
                    {
                        ++currentValue;
                        AddRefToValue(currentValue->type, currentValue->u);
                        iassert((unsigned)currentValue->type < VAR_COUNT);
                        *buf = currentValue->type;
                        memcpy(buf + 1, &currentValue->u, sizeof(VariableUnion));
                        buf += SCR_STACK_VALUE_SIZE;
                        --newSize;
                    } while (newSize);

                    iassert(buf - (const char *)stackValue == bufLen);
                }
            }
        }
        else
        {
            VM_CancelNotifyInternal(notifyListOwnerId, startLocalId, notifyListId, notifyNameListId, stringValue);
            Scr_KillEndonThread(startLocalId);
            RemoveObjectVariable(selfNameId, startLocalId);
            if (!GetArraySize(selfNameId))
                RemoveObjectVariable(scrVarPub.pauseArrayId, selfId);
            Scr_TerminateThread(selfId);
        }

        continue;

    mismatch:
        notifyListIndex = FindPrevSibling(bankBegin, notifyListIndex);
        goto next;
    }

    RemoveRefToObject(notifyNameListId);
    iassert(scrVarPub.evaluate);
    scrVarPub.evaluate = 0;
}

static void __cdecl Scr_TerminateThread(uint32_t localId)
{
    const uint32_t startLocalId = GetStartLocalId(localId);

    switch (GetObjectType(startLocalId))
    {
    case VAR_THREAD:
        Scr_TerminateRunningThread(localId);
        break;
    case VAR_NOTIFY_THREAD:
        Scr_TerminateWaittillThread(localId, startLocalId);
        break;
    default:
        iassert(GetObjectType(startLocalId) == VAR_TIME_THREAD);
        Scr_TerminateWaitThread(localId, startLocalId);
        break;
    }
}

static void __cdecl Scr_TerminateRunningThread(uint32_t localId)
{
    int function_count;
    int topThread;
    uint32_t threadId;

    iassert(scrVmPub.function_count);

    function_count = scrVmPub.function_count;
    topThread = scrVmPub.function_count;

    while (1)
    {
        iassert(function_count);

        threadId = scrVmPub.function_frame_start[function_count].fs.localId;
        if (threadId == localId)
            break;
        --function_count;
        if (!threadId || !GetSafeParentLocalId(threadId))
            topThread = function_count;
    }
    while (topThread >= function_count)
    {
        scrVmPub.function_frame_start[topThread].fs.pos = &g_EndPos;
        --topThread;
    }
}

static void __cdecl Scr_TerminateWaitThread(uint32_t localId, uint32_t startLocalId)
{
    uint32_t Variable;
    VariableStackBuffer* stackValue;
    uint32_t stackId;
    uint32_t time;
    uint32_t id;

    time = Scr_GetThreadWaitTime(startLocalId);
    Scr_ClearWaitTime(startLocalId);
    Variable = FindVariable(scrVarPub.timeArrayId, time);
    id = FindObject(scrVarPub.timeArrayId, Variable);
    stackId = FindObjectVariable(id, startLocalId);
    if (!stackId)
        MyAssertHandler(".\\script\\scr_vm.cpp", 3208, 0, "%s", "stackId");
    iassert(GetValueType(Scr_GetChildBankBegin(id), stackId) == VAR_STACK);
    stackValue = GetVariableValueAddress(id, stackId)->u.stackValue;
    if (Scr_IsDeveloper())
        Scr_GetStackThreadPos(localId, stackValue, 1);
    RemoveObjectVariable(id, startLocalId);
    if (!GetArraySize(id) && time != scrVarPub.time)
        RemoveVariable(scrVarPub.timeArrayId, time);
    VM_TerminateStack(localId, startLocalId, stackValue);
}

static __forceinline void VM_TerminateStackInternal(uint32_t endLocalId, uint32_t startLocalId, VariableStackBuffer* stackValue)
{
    iassert(startLocalId);

    int size = stackValue->size;
    uint32_t localId = stackValue->localId;
    const char *buf = &stackValue->buf[SCR_STACK_VALUE_SIZE * size];

    while (size)
    {
        VariableUnion u;
        buf -= sizeof(VariableUnion);
        memcpy(&u, buf, sizeof(u));
        --buf;
        --size;

        if (*buf != VAR_CODEPOS)
        {
            RemoveRefToValue(*(const uint8_t *)buf, u);
            continue;
        }

        const uint32_t parentLocalId = GetParentLocalId(localId);
        Scr_KillThread(localId);
        RemoveRefToObject(localId);

        if (localId == endLocalId)
        {
            iassert(startLocalId != localId);
            ++size;
            *(char *)buf = VAR_UNDEFINED;
            iassert(stackValue->size >= size);
            Scr_SetThreadWaitTime(startLocalId, scrVarPub.time);
            iassert(u.codePosValue);
            stackValue->pos = u.codePosValue;
            stackValue->localId = parentLocalId;
            stackValue->size = size;

            VariableValue tempValue;
            tempValue.type = VAR_STACK;
            tempValue.u.stackValue = stackValue;
            const uint32_t id = GetArray(scrVarPub.timeArrayId, GetVariable(scrVarPub.timeArrayId, scrVarPub.time));
            const uint32_t stackId = GetNewObjectVariable(id, startLocalId);
            SetNewVariableValue(id, stackId, &tempValue);
            return;
        }

        localId = parentLocalId;
    }

    iassert(localId == endLocalId);
    iassert(startLocalId == localId);
    Scr_KillThread(localId);
    RemoveRefToObject(localId);
    SCR_DEV_COUNT(--scrVarDev.numScriptThreads);
    MT_Free((byte*)stackValue, stackValue->bufLen);
}

static __declspec(noinline) void __cdecl VM_TerminateStack(uint32_t endLocalId, uint32_t startLocalId, VariableStackBuffer* stackValue)
{
    VM_TerminateStackInternal(endLocalId, startLocalId, stackValue);
}

static void __cdecl Scr_TerminateWaittillThread(uint32_t localId, uint32_t startLocalId)
{
    uint16_t ThreadNotifyName;
    uint32_t ObjectVariable;
    uint32_t v4;
    uint32_t Variable;
    uint32_t v6;
    VariableStackBuffer* stackValue;
    uint32_t stringValue;
    uint32_t stackId;
    uint32_t stackIda;
    uint32_t selfNameId;
    uint32_t notifyListId;
    uint32_t notifyNameListId;
    VariableUnion notifyListOwnerId;
    uint32_t selfId;

    ThreadNotifyName = Scr_GetThreadNotifyName(startLocalId);
    stringValue = ThreadNotifyName;
    if (stringValue)
    {
        selfId = Scr_GetSelf(startLocalId);
        ObjectVariable = FindObjectVariable(scrVarPub.pauseArrayId, selfId);
        selfNameId = FindObject(scrVarPub.pauseArrayId, ObjectVariable);
        v4 = FindObjectVariable(selfNameId, startLocalId);
        notifyListOwnerId.intValue = GetVariableValueAddress(selfNameId, v4)->u.intValue;
        Variable = FindObjectVariable(scrVarPub.notifyArrayId, notifyListOwnerId.stringValue);
        notifyListId = FindObject(scrVarPub.notifyArrayId, Variable);
        v6 = FindVariable(notifyListId, stringValue);
        notifyNameListId = FindObject(notifyListId, v6);
        stackId = FindObjectVariable(notifyNameListId, startLocalId);
        if (!stackId)
            MyAssertHandler(".\\script\\scr_vm.cpp", 3276, 0, "%s", "stackId");
        iassert(GetValueType(Scr_GetChildBankBegin(notifyNameListId), stackId) == VAR_STACK);
        stackValue = GetVariableValueAddress(notifyNameListId, stackId)->u.stackValue;
        if (Scr_IsDeveloper())
            Scr_GetStackThreadPos(localId, stackValue, 1);
        VM_CancelNotifyInternal(notifyListOwnerId.stringValue, startLocalId, notifyListId, notifyNameListId, stringValue);
        RemoveObjectVariable(selfNameId, startLocalId);
        if (!GetArraySize(selfNameId))
            RemoveObjectVariable(scrVarPub.pauseArrayId, selfId);
    }
    else
    {

        stackIda = FindObjectVariable(scrVarPub.stackArrayId, startLocalId);
        if (!stackIda)
            MyAssertHandler(".\\script\\scr_vm.cpp", 3293, 0, "%s", "stackId");
        iassert(GetValueType(Scr_GetChildBankBegin(scrVarPub.stackArrayId), stackIda) == VAR_STACK);
        stackValue = GetVariableValueAddress(scrVarPub.stackArrayId, stackIda)->u.stackValue;
        if (Scr_IsDeveloper())
            Scr_GetStackThreadPos(localId, stackValue, 1);
        RemoveObjectVariable(scrVarPub.stackArrayId, startLocalId);
    }
    VM_TerminateStack(localId, startLocalId, stackValue);
}

static __forceinline void Scr_CancelNotifyListInternal(uint32_t notifyListOwnerId)
{
    VariableStackBuffer *stackValue;
    uint32_t stackId;
    uint32_t startLocalId;
    uint32_t selfStartLocalId;
    uint32_t notifyListId;
    uint32_t notifyNameListId;

    if (!scrVarPub.notifyArrayId)
        return;

    while (1)
    {
        notifyListId = FindObjectVariable(scrVarPub.notifyArrayId, notifyListOwnerId);
        if (!notifyListId)
            break;
        notifyListId = FindObject(scrVarPub.notifyArrayId, notifyListId);
        iassert(notifyListId);
        notifyNameListId = FindFirstSibling(notifyListId);
        if (!notifyNameListId)
            break;
        notifyNameListId = FindObject(notifyListId, notifyNameListId);
        iassert(notifyNameListId);
        stackId = FindFirstSibling(notifyNameListId);
        if (!stackId)
            break;
        startLocalId = GetVariableKeyObject(Scr_GetChildBankBegin(notifyNameListId), stackId);
        iassert(startLocalId);
        if (GetValueType(Scr_GetChildBankBegin(notifyNameListId), stackId) == VAR_STACK)
        {
            stackValue = GetVariableValueAddress(notifyNameListId, stackId)->u.stackValue;
            Scr_CancelWaittill(startLocalId);
            VM_TrimStack(startLocalId, stackValue, 0);
        }
        else
        {
            AddRefToObject(startLocalId);
            Scr_CancelWaittill(startLocalId);
            selfStartLocalId = GetStartLocalId(Scr_GetSelf(startLocalId));
            stackId = FindObjectVariable(scrVarPub.stackArrayId, selfStartLocalId);
            if (stackId)
            {
                iassert(!Scr_GetThreadNotifyName(selfStartLocalId));
                iassert(GetValueType(Scr_GetChildBankBegin(scrVarPub.stackArrayId), stackId) == VAR_STACK);
                VM_TrimStack(selfStartLocalId, GetVariableValueAddress(scrVarPub.stackArrayId, stackId)->u.stackValue, 1);
            }
            Scr_KillEndonThread(startLocalId);
            RemoveRefToEmptyObject(startLocalId);
        }
    }
}

void __cdecl Scr_CancelNotifyList(uint32_t notifyListOwnerId)
{
    Scr_CancelNotifyListInternal(notifyListOwnerId);
}

static __declspec(noinline) void __cdecl VM_TrimStack(uint32_t startLocalId, VariableStackBuffer* stackValue, bool fromEndon)
{
    VariableValue tempValue;
    uint32_t localId;
    const char *buf;
    int size;
    uint32_t parentLocalId;
    VariableUnion u;

    iassert(startLocalId);

    size = stackValue->size;
    localId = stackValue->localId;
    buf = &stackValue->buf[SCR_STACK_VALUE_SIZE * size];
    while (size)
    {
        buf -= sizeof(VariableUnion);
        memcpy(&u, buf, sizeof(VariableUnion));
        --buf;
        --size;
        if (*buf != VAR_CODEPOS)
        {
            RemoveRefToValue(*(uint8_t*)buf, u);
        }
        else
        {
            if (FindObjectVariable(scrVarPub.pauseArrayId, localId))
            {
                iassert(startLocalId != localId);
                stackValue->localId = localId;
                stackValue->size = size + 1;
                Scr_StopThread(localId);
                if (!fromEndon)
                {
                    Scr_SetThreadNotifyName(startLocalId, 0);
                    tempValue.type = VAR_STACK;
                    tempValue.u.stackValue = stackValue;
                    SetNewVariableValue(scrVarPub.stackArrayId, GetNewObjectVariable(scrVarPub.stackArrayId, startLocalId), &tempValue);
                }
                return;
            }
            parentLocalId = GetParentLocalId(localId);
            Scr_KillThread(localId);
            RemoveRefToObject(localId);
            localId = parentLocalId;
        }
    }
    iassert(startLocalId == localId);
    if (fromEndon)
        RemoveObjectVariable(scrVarPub.stackArrayId, startLocalId);
    Scr_KillThread(startLocalId);
    RemoveRefToObject(startLocalId);
    SCR_DEV_COUNT(--scrVarDev.numScriptThreads);
    MT_Free((unsigned char*)stackValue, stackValue->bufLen);
}

static void __cdecl Scr_CancelWaittill(uint32_t startLocalId)
{
    uint32_t selfNameId;
    uint32_t selfId;

    selfId = Scr_GetSelf(startLocalId);
    selfNameId = FindObject(scrVarPub.pauseArrayId, FindObjectVariable(scrVarPub.pauseArrayId, selfId));
    VM_CancelNotify(GetVariableValueAddress(selfNameId, FindObjectVariable(selfNameId, startLocalId))->u.intValue, startLocalId);
    RemoveObjectVariable(selfNameId, startLocalId);
    if (!GetArraySize(selfNameId))
        RemoveObjectVariable(scrVarPub.pauseArrayId, selfId);
}

static VariableStackBuffer *__cdecl VM_ArchiveStack()
{
    VariableStackBuffer *stackValue;
    VariableValue *top;
    char *buf;
    uint32_t localId;
    uint32_t size;
    size_t bufLen;

    top = fs.top;
    size = fs.top - fs.startTop;
    if (size != (uint16_t)size)
        MyAssertHandler(".\\script\\scr_vm.cpp", 2768, 0, "%s", "size == (unsigned short)size");
    bufLen = SCR_STACK_VALUE_SIZE * size + offsetof(VariableStackBuffer, buf);
    if (bufLen != (uint16_t)bufLen)
        MyAssertHandler(".\\script\\scr_vm.cpp", 2770, 0, "%s", "bufLen == (unsigned short)bufLen");
    stackValue = (VariableStackBuffer*) MT_Alloc(bufLen, MT_TYPE_THREAD);
    SCR_DEV_COUNT(++scrVarDev.numScriptThreads);
    localId = fs.localId;
    stackValue->localId = localId;
    stackValue->size = size;
    stackValue->bufLen = bufLen;
    stackValue->pos = fs.pos;
    stackValue->time = scrVarPub.time;
    scrVmPub.localVars -= fs.localVarCount;
    buf = &stackValue->buf[SCR_STACK_VALUE_SIZE * size];
    while (size)
    {
        buf -= sizeof(VariableUnion);
        if (top->type == VAR_CODEPOS)
        {
            --scrVmPub.function_count;
            --scrVmPub.function_frame;

            memcpy(buf, &scrVmPub.function_frame->fs.pos, sizeof(VariableUnion));
            scrVmPub.localVars -= scrVmPub.function_frame->fs.localVarCount;
            localId = GetParentLocalId(localId);
        }
        else
        {
            memcpy(buf, &top->u, sizeof(VariableUnion));
        }
        --buf;
        if (top->type >= 0x100u)
            MyAssertHandler(".\\script\\scr_vm.cpp", 2805, 0, "%s", "top->type >= 0 && top->type < (1 << 8)");
        *buf = top->type;
        --top;
        --size;
    }
    --scrVmPub.function_count;
    --scrVmPub.function_frame;
    AddRefToObject(localId);
    fs.localId = localId;
    return stackValue;
}

uint16_t __cdecl Scr_ExecThread(int handle, uint32_t paramcount)
{
    const char *pos;
    const char *varUsagePos;
    uint32_t id;

    pos = &scrVarPub.programBuffer[handle];
    if (!scrVmPub.function_count)
    {
        iassert(scrVmPub.localVars == scrVmGlob.localVarsStack - 1);

        Scr_ResetTimeout();
    }
    iassert(scrVarPub.timeArrayId);
    iassert(handle);

    SCR_DEV_COUNT(++scrVarDev.ext_threadcount);
    Scr_IsInOpcodeMemory(pos);
    varUsagePos = scrVarDev.varUsagePos;
    SCR_SET_VAR_USAGE_POS(pos + 1);
    AddRefToObject(scrVarPub.levelId);
    id = VM_Execute(AllocThread(scrVarPub.levelId), pos, paramcount);
    SCR_SET_VAR_USAGE_POS(varUsagePos);
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[id];
    RemoveRefToValue(scrVmPub.top->type, scrVmPub.top->u);
    scrVmPub.top->type = VAR_UNDEFINED;
    --scrVmPub.top;
    --scrVmPub.inparamcount;
    if (!scrVmPub.function_count)
    {

        iassert(scrVmPub.localVars == scrVmGlob.localVarsStack - 1);
    }
    return id;
}

static uint32_t __cdecl GetDummyObject()
{
    ClearVariableValue(VARIABLELIST_CHILD_BEGIN, scrVarPub.tempVariable);
    return GetObjectInternal(VARIABLELIST_CHILD_BEGIN, scrVarPub.tempVariable);
}

static uint32_t __cdecl GetDummyFieldValue()
{
    ClearVariableValue(VARIABLELIST_CHILD_BEGIN, scrVarPub.tempVariable);
    return scrVarPub.tempVariable;
}

uintptr_t Scr_ReadUnsigned(const char **pos)
{
    uintptr_t value = *(reinterpret_cast<const uintptr_t *>(*pos));
    *pos += sizeof(uintptr_t);
    return value;
}

float Scr_ReadFloat(const char **pos)
{
    float value = *(reinterpret_cast<const float *>(*pos));
    *pos += sizeof(float);
    return value;
}

const float *Scr_ReadVector(const char **pos)
{
    const float *value = reinterpret_cast<const float *>(*pos);
    *pos += (sizeof(float) * 3);
    return value;
}

void __cdecl Scr_Cleanup()
{
	scrVarPub.evaluate = 0;
}

#define INC_TOP() iassert(fs.top >= scrVmPub.stack); ++fs.top; iassert(fs.top <= scrVmPub.maxstack);

// The DLL reads sv_fps->current.integer: a script second is sv_fps server frames.
static int Scr_GetServerFps()
{
    static const dvar_s *sv_fps;

    if (!sv_fps)
    {
        sv_fps = Dvar_FindVar("sv_fps");
        if (!sv_fps)
            return 10;
    }
    return sv_fps->current.integer;
}

// jb_mp_s: 0x10237800
uint32_t VM_ExecuteInternal()
{

    int builtInTime;
    int time;
    int timeSpent;
    uint32_t parentLocalId;
    uint32_t builtinIndex;
    VariableValue stackValue;
    int jumpOffset;
    uint32_t waitTime;
    uint32_t stringValue;
    uint32_t id;
    uint32_t threadId;
    const char *tempCodePos;
    VariableValue tempValue;
    uint32_t outparamcount;
    uint32_t selfId;
    uint32_t objectId;
    uint32_t objectType;
    uint32_t fieldValueId;
    uint32_t fieldValueIndex;
    uint32_t fieldValueBank;
    int profileIndex;
    int profileBit;

    uintptr_t caseValue;
    uintptr_t currentCaseValue;
    uint32_t classnum;
    int entnum;
    const char *currentCodePos;
    unsigned char removeCount;
    scr_entref_t entref;
    uint32_t stackId;

    ++g_script_error_level;
    bcassert(g_script_error_level, ARRAY_COUNT(g_script_error));

#pragma region ERROR_CHECKER

error_restart:
    g_script_error_largeLocalMark[g_script_error_level] = LargeLocalGetMark();
    if (setjmp(g_script_error[g_script_error_level]))
    {
        LargeLocalResetToMark(g_script_error_largeLocalMark[g_script_error_level]);
        goto error_recover;
    }
#pragma endregion
    while (2)
    {
        iassert(!scrVarDev.error_message);
        iassert(!scrVarDev.error_index);
        iassert(!scrVmPub.outparamcount);
        iassert(!scrVmPub.inparamcount);

        opcode = *(unsigned char *)fs.pos++;

interrupt_return:
        SCR_SET_VAR_USAGE_POS(fs.pos);
        switch (opcode)
        {
        case OP_End:
            parentLocalId = GetSafeParentLocalId(fs.localId);
            Scr_KillThread(fs.localId);
            scrVmPub.localVars -= fs.localVarCount;
            iassert(fs.top->type != VAR_PRECODEPOS);
            while (fs.top->type != VAR_CODEPOS)
            {
                RemoveRefToValue(fs.top->type, fs.top->u);
                --fs.top;
                iassert(fs.top->type != VAR_PRECODEPOS);
            }
            --scrVmPub.function_count;
            --scrVmPub.function_frame;
            if (!parentLocalId)
            {
                iassert(fs.top == fs.startTop);
thread_end:
                fs.startTop[1].type = VAR_UNDEFINED;
                goto thread_return;
            }
            iassert(fs.top->type == VAR_CODEPOS);
            fs.top->type = VAR_UNDEFINED;
            goto end_0;

        case OP_Return:
            parentLocalId = GetSafeParentLocalId(fs.localId);
            Scr_KillThread(fs.localId);
            scrVmPub.localVars -= fs.localVarCount;
            tempValue = *fs.top;
            --fs.top;
            iassert(fs.top->type != VAR_PRECODEPOS);
            while (fs.top->type != VAR_CODEPOS)
            {
                RemoveRefToValue(fs.top->type, fs.top->u);
                --fs.top;
                iassert(fs.top->type != VAR_PRECODEPOS);
            }
            --scrVmPub.function_count;
            --scrVmPub.function_frame;
            if (parentLocalId)
            {
                iassert(fs.top->type == VAR_CODEPOS);
                *fs.top = tempValue;
end_0:
                iassert(fs.top != fs.startTop);
                RemoveRefToObject(fs.localId);
                fs.pos = scrVmPub.function_frame->fs.pos;
                iassert(fs.pos);
                fs.localVarCount = scrVmPub.function_frame->fs.localVarCount;
                fs.localId = parentLocalId;
                continue;
            }

            iassert(fs.top == fs.startTop);
            fs.top[1] = tempValue;
thread_return:
            if (thread_count)
            {
                --thread_count;
                RemoveRefToObject(fs.localId);
                fs = scrVmPub.function_frame->fs;
                fs.top->type = scrVmPub.function_frame->topType;
                ++fs.top;
                continue;
            }
            iassert(g_script_error_level >= 0);
            --g_script_error_level;
            return fs.localId;

        case OP_GetUndefined:
            INC_TOP();
            fs.top->type = VAR_UNDEFINED;
            continue;

        case OP_GetZero:
            INC_TOP();
            fs.top->type = VAR_INTEGER;
            fs.top->u.intValue = 0;
            continue;

        case OP_GetByte:
            INC_TOP();
            fs.top->type = VAR_INTEGER;
            fs.top->u.intValue = *(unsigned char *)fs.pos++;
            continue;

        case OP_GetNegByte:
            INC_TOP();
            fs.top->type = VAR_INTEGER;
            fs.top->u.intValue = -*(unsigned char *)fs.pos++;
            continue;

        case OP_GetUnsignedShort:
            INC_TOP();
            fs.top->type = VAR_INTEGER;
            fs.top->u.intValue = Scr_ReadUnsignedShort(&fs.pos);
            continue;

        case OP_GetNegUnsignedShort:
            INC_TOP();
            fs.top->type = VAR_INTEGER;
            fs.top->u.intValue = -Scr_ReadUnsignedShort(&fs.pos);
            continue;

        case OP_GetInteger:

            INC_TOP();
            fs.top->type = VAR_INTEGER;
            fs.top->u.intValue = (int)Scr_ReadUnsigned(&fs.pos);
            continue;

        case OP_GetFloat:
            INC_TOP();
            fs.top->type = VAR_FLOAT;
            fs.top->u.floatValue = Scr_ReadFloat(&fs.pos);
            continue;

        case OP_GetString:
            INC_TOP();
            fs.top->type = VAR_STRING;
            fs.top->u.stringValue = Scr_ReadUnsignedShort(&fs.pos);
            SL_AddRefToString(fs.top->u.stringValue);
            continue;

        case OP_GetIString:
            INC_TOP();
            fs.top->type = VAR_ISTRING;
            fs.top->u.stringValue = Scr_ReadUnsignedShort(&fs.pos);
            SL_AddRefToString(fs.top->u.stringValue);
            continue;

        case OP_GetVector:
            INC_TOP();
            fs.top->type = VAR_VECTOR;
            fs.top->u.vectorValue = Scr_ReadVector(&fs.pos);
            continue;

        case OP_GetLevelObject:
            objectId = scrVarPub.levelId;
            continue;

        case OP_GetAnimObject:
            objectId = scrVarPub.animId;
            continue;

        case OP_GetSelf:
            INC_TOP();
            fs.top->type = VAR_POINTER;
            fs.top->u.pointerValue = Scr_GetSelf(fs.localId);
            AddRefToObject(fs.top->u.pointerValue);
            continue;

        case OP_GetLevel:
            INC_TOP();
            fs.top->type = VAR_POINTER;
            fs.top->u.pointerValue = scrVarPub.levelId;
            AddRefToObject(scrVarPub.levelId);
            continue;

        case OP_GetGame:
            INC_TOP();
            *fs.top = Scr_EvalVariableInternal(VARIABLELIST_CHILD_BEGIN, scrVarPub.gameId);
            continue;

        case OP_GetAnim:
            INC_TOP();
            fs.top->type = VAR_POINTER;
            fs.top->u.pointerValue = scrVarPub.animId;
            AddRefToObject(scrVarPub.animId);
            continue;

        case OP_GetAnimation:
            INC_TOP();
            fs.top->type = VAR_ANIMATION;
            goto read_codepos_value;

        case OP_GetGameRef:
            fieldValueIndex = 0;
            fieldValueId = scrVarPub.gameId;
            fieldValueBank = VARIABLELIST_CHILD_BEGIN;
            continue;

        case OP_GetFunction:
            INC_TOP();
            fs.top->type = VAR_FUNCTION;
read_codepos_value:
            fs.top->u.codePosValue = Scr_ReadCodePos(&fs.pos);
            continue;

        case OP_CreateLocalVariable:
            ++scrVmPub.localVars;
            ++fs.localVarCount;
            scrVmPub.localVars[0] = GetNewVariable(fs.localId, Scr_ReadUnsignedShort(&fs.pos));
            continue;

        case OP_RemoveLocalVariables:
            removeCount = *fs.pos++;
            scrVmPub.localVars -= removeCount;
            fs.localVarCount -= removeCount;
            while (removeCount)
            {
                RemoveNextVariable(fs.localId);
                --removeCount;
            }
            continue;

        case OP_EvalLocalVariableCached0:
            INC_TOP();
            *fs.top = Scr_EvalVariable(fs.localId, scrVmPub.localVars[0]);
            continue;

        case OP_EvalLocalVariableCached1:
            INC_TOP();
            *fs.top = Scr_EvalVariable(fs.localId, scrVmPub.localVars[-1]);
            continue;

        case OP_EvalLocalVariableCached2:
            INC_TOP();
            *fs.top = Scr_EvalVariable(fs.localId, scrVmPub.localVars[-2]);
            continue;

        case OP_EvalLocalVariableCached3:
            INC_TOP();
            *fs.top = Scr_EvalVariable(fs.localId, scrVmPub.localVars[-3]);
            continue;

        case OP_EvalLocalVariableCached4:
            INC_TOP();
            *fs.top = Scr_EvalVariable(fs.localId, scrVmPub.localVars[-4]);
            continue;

        case OP_EvalLocalVariableCached5:
            INC_TOP();
            *fs.top = Scr_EvalVariable(fs.localId, scrVmPub.localVars[-5]);
            continue;

        case OP_EvalLocalVariableCached:
            INC_TOP();
            *fs.top = Scr_EvalVariable(fs.localId, Scr_GetLocalVar(fs.pos));
            ++fs.pos;
            continue;

        case OP_EvalLocalArrayCached:
            INC_TOP();
            *fs.top = Scr_EvalVariable(fs.localId, Scr_GetLocalVar(fs.pos));
            ++fs.pos;
            [[fallthrough]];

        case OP_EvalArray:
            Scr_EvalArray(fs.top, fs.top - 1);
            --fs.top;
            continue;

        case OP_EvalLocalArrayRefCached0:
            fieldValueId = scrVmPub.localVars[0];
            fieldValueBank = Scr_GetChildBankBegin(fs.localId);
            goto evalarrayref;

        case OP_EvalLocalArrayRefCached:
            fieldValueId = Scr_GetLocalVar(fs.pos++);
            fieldValueBank = Scr_GetChildBankBegin(fs.localId);
            goto evalarrayref;

        case OP_EvalArrayRef:
evalarrayref:
            objectId = Scr_EvalArrayRef(fieldValueBank, fieldValueId);
            if (fs.top->type == VAR_INTEGER)
            {
                if (!IsValidArrayIndex(fs.top->u.intValue))
                {
                    Scr_Error(va("array index %d out of range", fs.top->u.intValue));
                }
                fieldValueIndex = GetArrayVariableIndex(objectId, fs.top->u.intValue);
            }
            else if (fs.top->type == VAR_STRING)
            {
                fieldValueIndex = GetVariableIndexInternal(objectId, fs.top->u.stringValue);
                SL_RemoveRefToString(fs.top->u.stringValue);
            }
            else
            {
                Scr_Error(va("%s is not an array index", var_typename[fs.top->type]));
            }
            fieldValueBank = Scr_GetChildBankBegin(objectId);
            fieldValueId = Scr_GetVarId(fieldValueBank, fieldValueIndex);
            iassert(fieldValueId);
            --fs.top;
            continue;

        case OP_ClearArray:
            ClearArray(fieldValueBank, fieldValueId, fs.top);
            --fs.top;
            continue;

        case OP_EmptyArray:
            ++fs.top;
            fs.top->type = VAR_POINTER;
            fs.top->u.pointerValue = Scr_AllocArray();
            continue;

        case OP_GetSelfObject:
            objectId = Scr_GetSelf(fs.localId);
            if (IsFieldObject(objectId))
                continue;
            Scr_Error(va("%s is not an object", var_typename[GetObjectType(objectId)]));

        case OP_EvalLevelFieldVariable:
            objectId = scrVarPub.levelId;
            goto EvalObjectFieldVariable;

        case OP_EvalAnimFieldVariable:
            objectId = scrVarPub.animId;
EvalObjectFieldVariable:
            INC_TOP();
            *fs.top = Scr_EvalVariable(objectId, FindVariable(objectId, Scr_ReadUnsignedShort(&fs.pos)));
            continue;

        case OP_EvalSelfFieldVariable:
            objectId = Scr_GetSelf(fs.localId);
            if (IsFieldObject(objectId))
            {
                goto EvalFieldVariable;
            }
            INC_TOP();
            Scr_ReadUnsignedShort(&fs.pos);
            goto not_an_object2_id;

        case OP_EvalFieldVariable:
EvalFieldVariable:
            INC_TOP();
            *fs.top = Scr_FindVariableField(objectId, Scr_ReadUnsignedShort(&fs.pos));
            continue;

        case OP_EvalLevelFieldVariableRef:
            objectId = scrVarPub.levelId;
            goto EvalFieldVariableRef;

        case OP_EvalAnimFieldVariableRef:
            objectId = scrVarPub.animId;
            goto EvalFieldVariableRef;

        case OP_EvalSelfFieldVariableRef:
            objectId = Scr_GetSelf(fs.localId);
            goto EvalFieldVariableRef;

        case OP_EvalFieldVariableRef:
EvalFieldVariableRef:
            fieldValueIndex = Scr_GetVariableFieldIndex(objectId, Scr_ReadUnsignedShort(&fs.pos));
            fieldValueBank = Scr_GetChildBankBegin(objectId);
            fieldValueId = Scr_GetVarId(fieldValueBank, fieldValueIndex);
            continue;

        case OP_ClearFieldVariable:
            ClearVariableField(objectId, Scr_ReadUnsignedShort(&fs.pos), fs.top);
            continue;

        case OP_SafeCreateVariableFieldCached:
            ++scrVmPub.localVars;
            ++fs.localVarCount;
            scrVmPub.localVars[0] = GetNewVariable(fs.localId, Scr_ReadUnsignedShort(&fs.pos));
            goto SafeSetVariableFieldCached0;

        case OP_SafeSetVariableFieldCached0:
SafeSetVariableFieldCached0:
            iassert(fs.top->type != VAR_CODEPOS);
            if (fs.top->type != VAR_PRECODEPOS)
            {
                goto setlocalvariablefieldcached0;
            }
            continue;

        case OP_SetLocalVariableFieldCached0:
setlocalvariablefieldcached0:
            SetVariableValue(fs.localId, scrVmPub.localVars[0], fs.top);
            --fs.top;
            continue;

        case OP_SafeSetVariableFieldCached:
            iassert(fs.top->type != VAR_CODEPOS);
            if (fs.top->type != VAR_PRECODEPOS)
            {
                goto setlocalvariablefieldcached;
            }
            ++fs.pos;
            continue;

        case OP_SafeSetWaittillVariableFieldCached:
            iassert(fs.top->type != VAR_PRECODEPOS);
            if (fs.top->type != VAR_CODEPOS)
            {
                goto setlocalvariablefieldcached;
            }
            ClearVariableValue(Scr_GetChildBankBegin(fs.localId), Scr_GetLocalVar(fs.pos));
            ++fs.pos;
            continue;

        case OP_clearparams:
            iassert(fs.top->type != VAR_PRECODEPOS);

            while (fs.top->type != VAR_CODEPOS)
            {
                RemoveRefToValue(fs.top->type, fs.top->u);
                --fs.top;
                iassert(fs.top->type != VAR_PRECODEPOS);
            }
            continue;

        case OP_checkclearparams:
            iassert(fs.top->type != VAR_CODEPOS);
            if (fs.top->type == VAR_PRECODEPOS)
            {

                fs.top->type = VAR_CODEPOS;
            }
            else
            {
                Scr_Error("function called with too many parameters");
            }
            continue;

        case OP_EvalLocalVariableRefCached0:
            fieldValueIndex = 0;
            fieldValueId = scrVmPub.localVars[0];
            fieldValueBank = Scr_GetChildBankBegin(fs.localId);
            continue;

        case OP_EvalLocalVariableRefCached:
            fieldValueIndex = 0;
            fieldValueId = Scr_GetLocalVar(fs.pos++);
            fieldValueBank = Scr_GetChildBankBegin(fs.localId);
            continue;

        case OP_SetLevelFieldVariableField:
            SetVariableValue(scrVarPub.levelId, GetVariable(scrVarPub.levelId, Scr_ReadUnsignedShort(&fs.pos)), fs.top);
            --fs.top;
            continue;

        case OP_SetSelfFieldVariableField:
            objectId = Scr_GetSelf(fs.localId);
            fieldValueIndex = Scr_GetVariableFieldIndex(objectId, Scr_ReadUnsignedShort(&fs.pos));
            fieldValueBank = Scr_GetChildBankBegin(objectId);
            fieldValueId = Scr_GetVarId(fieldValueBank, fieldValueIndex);
LN403:
            if (fieldValueIndex)
            {
                iassert(fieldValueId);
                if (fs.top->type)
                    SetVariableValueInternal(fieldValueBank, fieldValueId, fs.top);
                else
                    RemoveVariableValue(objectId, fieldValueIndex);
            }
            else
            {
                SetVariableFieldValue(fieldValueBank, fieldValueId, fs.top);
            }

            --fs.top;
            continue;

        case OP_SetVariableField:
            goto LN403;

        case OP_SetAnimFieldVariableField:
            SetVariableValue(scrVarPub.animId, GetVariable(scrVarPub.animId, Scr_ReadUnsignedShort(&fs.pos)), fs.top);
            --fs.top;
            continue;

        case OP_SetLocalVariableFieldCached:
setlocalvariablefieldcached:
            SetVariableValue(fs.localId, Scr_GetLocalVar(fs.pos), fs.top);
            ++fs.pos;
            --fs.top;
            continue;

        case OP_CallBuiltin0:
        case OP_CallBuiltin1:
        case OP_CallBuiltin2:
        case OP_CallBuiltin3:
        case OP_CallBuiltin4:
        case OP_CallBuiltin5:
            iassert(!scrVmPub.outparamcount);
            scrVmPub.outparamcount = opcode - OP_CallBuiltin0;
            goto CallBuiltIn;

        case OP_CallBuiltin:
            iassert(!scrVmPub.outparamcount);
            scrVmPub.outparamcount = *(unsigned char *)fs.pos++;
CallBuiltIn:
            iassert(!scrVmPub.inparamcount);
            builtinIndex = Scr_ReadUnsignedShort(&fs.pos);
            goto CallBuiltinIndex;

        case OP_CallBuiltinMethod0:
        case OP_CallBuiltinMethod1:
        case OP_CallBuiltinMethod2:
        case OP_CallBuiltinMethod3:
        case OP_CallBuiltinMethod4:
        case OP_CallBuiltinMethod5:
            iassert(!scrVmPub.outparamcount);
            scrVmPub.outparamcount = opcode - OP_CallBuiltinMethod0;
            goto CallBuiltinMethod;

        case OP_CallBuiltinMethod:
            iassert(!scrVmPub.outparamcount);
            scrVmPub.outparamcount = *(unsigned char *)fs.pos++;
CallBuiltinMethod:
            iassert(!scrVmPub.inparamcount);
            builtinIndex = Scr_ReadUnsignedShort(&fs.pos);
            goto CallBuiltinMethodIndex;

        case OP_ScriptFunctionCall2:
            INC_TOP();
            fs.top->type = VAR_PRECODEPOS;
            goto ScriptFunctionCall;

        case OP_ScriptFunctionCall:
ScriptFunctionCall:
            if (scrVmPub.function_count < 31)
            {
                selfId = Scr_GetSelf(fs.localId);
                AddRefToObject(selfId);
                fs.localId = AllocFunction(selfId, fs.localId);
                scrVmPub.function_frame->fs.pos = fs.pos;
                fs.pos = Scr_ReadCodePos(&scrVmPub.function_frame->fs.pos);
                goto function_call;
            }
            Scr_Error("script stack overflow (too many embedded function calls)");

        case OP_ScriptFunctionCallPointer:
            if (fs.top->type != VAR_FUNCTION)
            {
                Scr_Error(va("%s is not a function pointer", var_typename[fs.top->type]));
            }
            if (scrVmPub.function_count < 31)
            {
                selfId = Scr_GetSelf(fs.localId);
                AddRefToObject(selfId);
                fs.localId = AllocFunction(selfId, fs.localId);
                scrVmPub.function_frame->fs.pos = fs.pos;
                fs.pos = fs.top->u.codePosValue;
                --fs.top;
                goto function_call;
            }
            Scr_StoreErrorIndex(1);
            Scr_Error("script stack overflow (too many embedded function calls)");

        case OP_ScriptMethodCall:
            if (fs.top->type != VAR_POINTER)
            {
                Scr_StoreErrorIndex(1);
                goto not_an_object1;
            }
            if (scrVmPub.function_count >= 31)
                goto method_call_overflow;
            fs.localId = AllocFunction(fs.top->u.stringValue, fs.localId);
            --fs.top;
            scrVmPub.function_frame->fs.pos = fs.pos;
            fs.pos = Scr_ReadCodePos(&scrVmPub.function_frame->fs.pos);
            goto function_call;

        case OP_ScriptMethodCallPointer:
            if (fs.top->type == VAR_FUNCTION)
            {
                tempCodePos = fs.top->u.codePosValue;
                --fs.top;
                if (fs.top->type != VAR_POINTER)
                {
                    Scr_StoreErrorIndex(2);
                    goto not_an_object1;
                }
                if (scrVmPub.function_count >= 31)
                    goto method_call_pointer_overflow;
                fs.localId = AllocFunction(fs.top->u.stringValue, fs.localId);
                --fs.top;
                scrVmPub.function_frame->fs.pos = fs.pos;
                fs.pos = tempCodePos;
                goto function_call;
            }
            RemoveRefToValue(fs.top--);
            Scr_Error(va("%s is not a function pointer", var_typename[fs.top[1].type]));

        case OP_ScriptThreadCall:
            if (scrVmPub.function_count < 31)
            {
                selfId = Scr_GetSelf(fs.localId);
                fs.localId = AllocThread(selfId);
                AddRefToObject(selfId);
                scrVmPub.function_frame->fs.pos = fs.pos;
                scrVmPub.function_frame->fs.startTop = fs.startTop;
                fs.pos = Scr_ReadCodePos(&scrVmPub.function_frame->fs.pos);
                fs.startTop = fs.top - *(const unsigned char *)scrVmPub.function_frame->fs.pos++;
                goto thread_call;
            }
            Scr_StoreErrorIndex(1);
            Scr_Error("script stack overflow (too many embedded function calls)");

        case OP_ScriptThreadCallPointer:
            if (fs.top->type == VAR_FUNCTION)
            {
                if (scrVmPub.function_count < 31)
                {
                    selfId = Scr_GetSelf(fs.localId);
                    fs.localId = AllocThread(selfId);
                    AddRefToObject(selfId);
                    tempCodePos = fs.top->u.codePosValue;
                    --fs.top;
                    scrVmPub.function_frame->fs.pos = fs.pos;
                    scrVmPub.function_frame->fs.startTop = fs.startTop;
                    fs.pos = tempCodePos;
                    fs.startTop = fs.top - *(const unsigned char *)scrVmPub.function_frame->fs.pos++;
                    goto thread_call;
                }
                Scr_StoreErrorIndex(1);
                Scr_Error("script stack overflow (too many embedded function calls)");
            }
            Scr_Error(va("%s is not a function pointer", var_typename[fs.top->type]));

CallBuiltinIndex:
            scrVmPub.function_frame->fs.pos = fs.pos;
            scrVmPub.top = fs.top;
            builtInTime = scrVmDebugPub.builtInTime;
            time = __rdtsc();
            ((void (*)(void))scrCompilePub.func_table[builtinIndex])();
            timeSpent = __rdtsc() - time;
            scrVmDebugPub.builtInTime = timeSpent + builtInTime;
            scrVmDebugPub.func_table[builtinIndex].prof += timeSpent;
            ++scrVmDebugPub.func_table[builtinIndex].usage;
            goto post_builtin;

        case OP_ScriptMethodThreadCall:
            if (fs.top->type != VAR_POINTER)
            {
                Scr_StoreErrorIndex(2);
                goto not_an_object1;
            }
            if (scrVmPub.function_count >= 31)
                goto method_thread_call_overflow;
            fs.localId = AllocThread(fs.top->u.stringValue);
            --fs.top;
            scrVmPub.function_frame->fs.pos = fs.pos;
            scrVmPub.function_frame->fs.startTop = fs.startTop;
            fs.pos = Scr_ReadCodePos(&scrVmPub.function_frame->fs.pos);
            fs.startTop = fs.top - *(const unsigned char *)scrVmPub.function_frame->fs.pos++;
            goto thread_call;

        case OP_ScriptMethodThreadCallPointer:
            if (fs.top->type != VAR_FUNCTION)
            {
                RemoveRefToValue(fs.top->type, fs.top->u);
                --fs.top;
                Scr_Error(va("%s is not a function pointer", var_typename[fs.top[1].type]));
            }
            tempCodePos = fs.top->u.codePosValue;
            --fs.top;
            if (fs.top->type != VAR_POINTER)
            {
                Scr_StoreErrorIndex(2);
                goto not_an_object1;
            }
            if (scrVmPub.function_count >= 31)
                goto method_thread_call_pointer_overflow;
            fs.localId = AllocThread(fs.top->u.intValue);
            --fs.top;
            scrVmPub.function_frame->fs.pos = fs.pos;
            scrVmPub.function_frame->fs.startTop = fs.startTop;
            fs.pos = tempCodePos;
            fs.startTop = fs.top - *(const unsigned char *)scrVmPub.function_frame->fs.pos++;
thread_call:
            scrVmPub.function_frame->fs.top = fs.startTop;
            scrVmPub.function_frame->topType = fs.startTop->type;
            fs.startTop->type = VAR_PRECODEPOS;
            ++thread_count;
function_call:
            scrVmPub.function_frame->fs.localVarCount = fs.localVarCount;
            fs.localVarCount = 0;
            ++scrVmPub.function_count;
            ++scrVmPub.function_frame;
            scrVmPub.function_frame->fs.localId = fs.localId;
            iassert(fs.pos);
            continue;

CallBuiltinMethodIndex:
            scrVmPub.top = fs.top - 1;
            if (fs.top->type == VAR_POINTER)
            {
                objectId = fs.top->u.pointerValue;
                if (GetObjectType(objectId) == VAR_ENTITY)
                {
                    entref = Scr_GetEntityIdRef(objectId);
                    RemoveRefToObject(objectId);
                    scrVmPub.function_frame->fs.pos = fs.pos;
                    if (scrVmGlob.recordPlace)
                        Scr_GetFileAndLine(fs.pos, &scrVmGlob.lastFileName, &scrVmGlob.lastLine);
                    builtInTime = scrVmDebugPub.builtInTime;
                    time = __rdtsc();
                    ((void (*)(scr_entref_t))scrCompilePub.func_table[builtinIndex])(entref);
                    timeSpent = __rdtsc() - time;
                    scrVmDebugPub.builtInTime = timeSpent + builtInTime;
                    scrVmDebugPub.func_table[builtinIndex].prof += timeSpent;
                    ++scrVmDebugPub.func_table[builtinIndex].usage;
post_builtin:
                    fs.top = scrVmPub.top;
                    fs.pos = scrVmPub.function_frame->fs.pos;
                    if (scrVmPub.outparamcount)
                    {
                        outparamcount = scrVmPub.outparamcount;
                        scrVmPub.outparamcount = 0;
                        scrVmPub.top -= outparamcount;
                        do
                        {
                            RemoveRefToValue(fs.top->type, fs.top->u);
                            --fs.top;
                            --outparamcount;
                        } while (outparamcount);
                    }
                    if (scrVmPub.inparamcount)
                    {
                        iassert(scrVmPub.inparamcount == 1);
                        scrVmPub.inparamcount = 0;
                        iassert(fs.top == scrVmPub.top);
                    }
                    else
                    {
                        iassert(fs.top == scrVmPub.top);
                        ++fs.top;
                        fs.top->type = VAR_UNDEFINED;
                    }
                    continue;
                }
                objectType = GetObjectType(objectId);
                RemoveRefToObject(objectId);
                Scr_StoreErrorIndex(-1);
                Scr_Error(va("%s is not an entity", var_typename[objectType]));
            }
            RemoveRefToValue(fs.top->type, fs.top->u);
            Scr_StoreErrorIndex(-1);
            Scr_Error(va("%s is not an entity", var_typename[fs.top->type]));

        case OP_wait:
            if (fs.top->type == VAR_FLOAT)
            {
                if (fs.top->u.floatValue < 0.0f)
                    Scr_Error("negative wait is not allowed");

                waitTime = (int)floor((double)((float)Scr_GetServerFps() * fs.top->u.floatValue) + 0.5);
                if (!waitTime)
                    waitTime = fs.top->u.floatValue != 0.0f;
            }
            else if (fs.top->type == VAR_INTEGER)
            {
                waitTime = fs.top->u.intValue * Scr_GetServerFps();
            }
            else
            {
                Scr_StoreErrorIndex(2);
                Scr_Error(va("type %s is not a float", var_typename[fs.top->type]));
            }

            if (waitTime > 0xFFFFFE)
            {
                Scr_StoreErrorIndex(2);
                if ((waitTime & 0x80000000) == 0)
                    Scr_Error("wait is too long");
                Scr_Error("negative wait is not allowed");
            }
            if (waitTime)
                Scr_ResetTimeout();
            waitTime = (scrVarPub.time + waitTime) & 0xFFFFFF;
            --fs.top;

            stackValue.type = VAR_STACK;
            stackValue.u.stackValue = VM_ArchiveStack();
            id = GetArray(scrVarPub.timeArrayId, GetVariable(scrVarPub.timeArrayId, waitTime));
            stackId = GetNewObjectVariable(id, fs.localId);
            SetNewVariableValue(id, stackId, &stackValue);
            Scr_SetThreadWaitTime(fs.localId, waitTime);
            goto thread_end;

        case OP_waittillFrameEnd:
            iassert(Scr_IsInOpcodeMemory(fs.pos));
            iassert(!(scrVarPub.time & ~VAR_NAME_LOW_MASK));
            stackValue.type = VAR_STACK;

            stackValue.u.stackValue = VM_ArchiveStack();
            id = GetArray(scrVarPub.timeArrayId, GetVariable(scrVarPub.timeArrayId, scrVarPub.time));
            stackId = GetNewObjectVariableReverse(id, fs.localId);
            SetNewVariableValue(id, stackId, &stackValue);
            Scr_SetThreadWaitTime(fs.localId, scrVarPub.time);
            goto thread_end;

        case OP_DecTop:
            RemoveRefToValue(fs.top->type, fs.top->u);
            --fs.top;
            continue;

        case OP_CastFieldObject:
            objectId = Scr_EvalFieldObject(scrVarPub.tempVariable, fs.top);
            --fs.top;
            continue;

        case OP_EvalLocalVariableObjectCached:
            objectId = Scr_EvalVariableObject(fs.localId, Scr_GetLocalVar(fs.pos));
            ++fs.pos;
            continue;

        case OP_CastBool:
            Scr_CastBool(fs.top);
            continue;

        case OP_BoolNot:
            Scr_EvalBoolNot(fs.top);
            continue;

        case OP_BoolComplement:
            Scr_EvalBoolComplement(fs.top);
            continue;

        case OP_JumpOnFalse:
            Scr_CastBool(fs.top);
            iassert(fs.top->type == VAR_INTEGER);
            jumpOffset = Scr_ReadUnsignedShort(&fs.pos);
            if (!fs.top->u.intValue)
                fs.pos += jumpOffset;
            --fs.top;
            continue;

        case OP_JumpOnTrue:
            Scr_CastBool(fs.top);
            iassert(fs.top->type == VAR_INTEGER);
            jumpOffset = Scr_ReadUnsignedShort(&fs.pos);
            if (fs.top->u.intValue)
                fs.pos += jumpOffset;
            --fs.top;
            continue;

        case OP_JumpOnFalseExpr:
            Scr_CastBool(fs.top);
            iassert(fs.top->type == VAR_INTEGER);
            jumpOffset = Scr_ReadUnsignedShort(&fs.pos);
            if (fs.top->u.intValue)
            {
                --fs.top;
                continue;
            }
            fs.pos += jumpOffset;
            continue;

        case OP_JumpOnTrueExpr:
            Scr_CastBool(fs.top);
            jumpOffset = Scr_ReadUnsignedShort(&fs.pos);
            if (!fs.top->u.intValue)
            {
                --fs.top;
                continue;
            }
            fs.pos += jumpOffset;
            continue;

        case OP_jump:

            jumpOffset = (int)*(const intptr_t *)fs.pos;
            fs.pos += sizeof(intptr_t);
            fs.pos += jumpOffset;
            continue;

#define INFINITE_LOOP_TIMEOUT 2500

        case OP_jumpback:

            if (Sys_Milliseconds() - scrVmGlob.starttime < INFINITE_LOOP_TIMEOUT)
            {
                jumpOffset = Scr_ReadUnsignedShort(&fs.pos);
                fs.pos -= jumpOffset;
                continue;
            }
            if (scrVmGlob.loading)
            {
                Com_PrintWarning(CON_CHANNEL_PARSERSCRIPT, "script runtime warning: potential infinite loop in script.\n");
                Scr_PrintPrevCodePos(CON_CHANNEL_PARSERSCRIPT, (char*)fs.pos, 0);
                jumpOffset = Scr_ReadUnsignedShort(&fs.pos);
                fs.pos -= jumpOffset;
                Scr_ResetTimeout();
                continue;
            }
            if (scrVmPub.abort_on_error)
                Scr_TerminalError("potential infinite loop in script");
            Com_PrintError(CON_CHANNEL_PARSERSCRIPT, "script runtime error: potential infinite loop in script - killing thread.\n");
            Scr_PrintPrevCodePos(CON_CHANNEL_PARSERSCRIPT, (char*)fs.pos, 0);
            Scr_ResetTimeout();
            while (1)
            {
                parentLocalId = GetSafeParentLocalId(fs.localId);
                Scr_KillThread(fs.localId);
                scrVmPub.localVars -= fs.localVarCount;
                iassert(fs.top->type != VAR_PRECODEPOS);
                while (fs.top->type != VAR_CODEPOS)
                {
                    RemoveRefToValue(fs.top->type, fs.top->u);
                    --fs.top;
                    iassert(fs.top->type != VAR_PRECODEPOS);
                }
                --scrVmPub.function_count;
                --scrVmPub.function_frame;
                if (!parentLocalId)
                    break;
                iassert(fs.top != fs.startTop);
                RemoveRefToObject(fs.localId);
                iassert(fs.top->type == VAR_CODEPOS);
                fs.pos = scrVmPub.function_frame->fs.pos;
                iassert(fs.pos);
                fs.localVarCount = scrVmPub.function_frame->fs.localVarCount;
                fs.localId = parentLocalId;
                --fs.top;
            }
            iassert(fs.top == fs.startTop);
            goto thread_end;

        case OP_inc:
            INC_TOP();
            *fs.top = Scr_EvalVariableField(fieldValueBank, fieldValueId);
            if (fs.top->type == VAR_INTEGER)
            {
                ++fs.top->u.intValue;
inc_dec_set:
                iassert(*fs.pos == OP_SetVariableField);
                ++fs.pos;
                SetVariableFieldValue(fieldValueBank, fieldValueId, fs.top);
                --fs.top;
                continue;
            }
            Scr_Error(va("++ must be applied to an int (applied to %s)", var_typename[fs.top->type]));
            [[fallthrough]];

        case OP_dec:
            INC_TOP();
            *fs.top = Scr_EvalVariableField(fieldValueBank, fieldValueId);
            if (fs.top->type == VAR_INTEGER)
            {
                --fs.top->u.intValue;
                goto inc_dec_set;
            }
            Scr_Error(va("-- must be applied to an int (applied to %s)", var_typename[fs.top->type]));
            [[fallthrough]];

        case OP_bit_or:
            Scr_EvalOr(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_bit_ex_or:
            Scr_EvalExOr(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_bit_and:
            Scr_EvalAnd(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_equality:
            Scr_EvalEquality(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_inequality:
            Scr_EvalInequality(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_less:
            Scr_EvalLess(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_greater:
            Scr_EvalGreater(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_less_equal:
            Scr_EvalLessEqual(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_greater_equal:
            Scr_EvalGreaterEqual(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_shift_left:
            Scr_EvalShiftLeft(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_shift_right:
            Scr_EvalShiftRight(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_plus:
            Scr_EvalPlus(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_minus:
            Scr_EvalMinus(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_multiply:
            Scr_EvalMultiply(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_divide:
            Scr_EvalDivide(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_mod:
            Scr_EvalMod(fs.top - 1, fs.top);
            --fs.top;
            continue;

        case OP_size:
            Scr_EvalSizeValue(fs.top);
            continue;

        case OP_waittillmatch:
        case OP_waittill:
            iassert(Scr_IsInOpcodeMemory(fs.pos));
            if (fs.top->type != VAR_POINTER)
            {
                Scr_StoreErrorIndex(2);
                goto not_an_object1;
            }
            if (!IsFieldObject(fs.top->u.pointerValue))
            {
                Scr_StoreErrorIndex(2);
                goto not_an_object2;
            }
            tempValue.u = fs.top->u;
            --fs.top;
            if (fs.top->type == VAR_STRING)
            {
                stringValue = fs.top->u.stringValue;
                --fs.top;

                iassert(GetObjectType(tempValue.u.pointerValue) != VAR_THREAD);
                iassert(GetObjectType(tempValue.u.pointerValue) != VAR_NOTIFY_THREAD);
                iassert(GetObjectType(tempValue.u.pointerValue) != VAR_TIME_THREAD);
                iassert(GetObjectType(tempValue.u.pointerValue) != VAR_CHILD_THREAD);
                iassert(GetObjectType(tempValue.u.pointerValue) != VAR_DEAD_THREAD);


                stackValue.type = VAR_STACK;

                stackValue.u.stackValue = VM_ArchiveStack();

                {
                    const uint32_t notifyListId = GetArray(scrVarPub.notifyArrayId, GetObjectVariable(scrVarPub.notifyArrayId, tempValue.u.stringValue));
                    id = GetArray(notifyListId, GetVariable(notifyListId, stringValue));
                    stackId = GetNewObjectVariable(id, fs.localId);
                    SetNewVariableValue(id, stackId, &stackValue);
                    tempValue.type = VAR_POINTER;
                    const uint32_t selfNameId = GetArray(scrVarPub.pauseArrayId, GetObjectVariable(scrVarPub.pauseArrayId, Scr_GetSelf(fs.localId)));
                    SetNewVariableValue(selfNameId, GetNewObjectVariable(selfNameId, fs.localId), &tempValue);
                }
                Scr_SetThreadNotifyName(fs.localId, stringValue);
                goto thread_end;
            }
            goto waittill_string_error;

        case OP_notify:
            if (fs.top->type != VAR_POINTER)
            {
                Scr_StoreErrorIndex(2);
                goto not_an_object1;
            }
            id = fs.top->u.pointerValue;
            if (!IsFieldObject(id))
            {
                Scr_StoreErrorIndex(2);
                goto not_an_object2;
            }
            --fs.top;
            if (fs.top->type != VAR_STRING)
            {
                goto notify_string_error;
            }
            stringValue = fs.top->u.stringValue;
            --fs.top;
            scrVmPub.function_frame->fs.pos = fs.pos;
            VM_Notify(id, stringValue, fs.top);
            fs.pos = scrVmPub.function_frame->fs.pos;
            RemoveRefToObject(id);
            SL_RemoveRefToString(stringValue);
            iassert(fs.top->type != VAR_CODEPOS);
            while (fs.top->type != VAR_PRECODEPOS)
            {
                RemoveRefToValue(fs.top->type, fs.top->u);
                fs.top--;
                iassert(fs.top->type != VAR_CODEPOS);
            }
            --fs.top;
            continue;

        case OP_endon:
            if (fs.top->type != VAR_POINTER)
            {
                Scr_StoreErrorIndex(1);
                goto not_an_object1;
            }
            if (!IsFieldObject(fs.top->u.pointerValue))
            {
                Scr_StoreErrorIndex(1);
                goto not_an_object2;
            }
            if (fs.top[-1].type == VAR_STRING)
            {
                stringValue = fs.top[-1].u.stringValue;
                AddRefToObject(fs.localId);
                threadId = AllocThread(fs.localId);
                iassert(GetObjectType(fs.top->u.pointerValue) != VAR_THREAD);
                iassert(GetObjectType(fs.top->u.pointerValue) != VAR_NOTIFY_THREAD);
                iassert(GetObjectType(fs.top->u.pointerValue) != VAR_TIME_THREAD);
                iassert(GetObjectType(fs.top->u.pointerValue) != VAR_CHILD_THREAD);
                iassert(GetObjectType(fs.top->u.pointerValue) != VAR_DEAD_THREAD);

                {
                    const uint32_t notifyListId = GetArray(scrVarPub.notifyArrayId, GetObjectVariable(scrVarPub.notifyArrayId, fs.top->u.stringValue));
                    GetObjectVariable(GetArray(notifyListId, GetVariable(notifyListId, stringValue)), threadId);
                    RemoveRefToObject(threadId);
                    VariableValue threadValue;
                    threadValue.type = VAR_POINTER;
                    threadValue.u = fs.top->u;
                    const uint32_t selfNameId = GetArray(scrVarPub.pauseArrayId, GetObjectVariable(scrVarPub.pauseArrayId, fs.localId));
                    SetNewVariableValue(selfNameId, GetNewObjectVariable(selfNameId, threadId), &threadValue);
                }
                Scr_SetThreadNotifyName(threadId, stringValue);
                fs.top -= 2;
                continue;
            }
            goto endon_string_error;

        case OP_PreScriptCall:
        case OP_voidCodepos:
            INC_TOP();
            fs.top->type = VAR_PRECODEPOS;
            continue;

        case OP_switch:
            jumpOffset = Scr_ReadUnsigned(&fs.pos);
            fs.pos += jumpOffset;
            caseCount = Scr_ReadUnsignedShort(&fs.pos);
            switch (fs.top->type)
            {
            case VAR_INTEGER:
                if (IsValidArrayIndex(fs.top->u.pointerValue))
                {
                    caseValue = GetInternalVariableIndex(fs.top->u.pointerValue);
                    break;
                }
                Scr_Error(va("switch index %d out of range", fs.top->u.intValue));
                [[fallthrough]];
            case VAR_STRING:
                caseValue = fs.top->u.stringValue;
                SL_RemoveRefToString(fs.top->u.stringValue);
                break;
            default:
                Scr_Error(va("cannot switch on %s", var_typename[fs.top->type]));
                break;
            }
            if (!caseCount)
            {
            loop_dec_top:
                --fs.top;
                continue;
            }
            iassert(caseValue);
            do
            {
                currentCaseValue = Scr_ReadUnsigned(&fs.pos);
                currentCodePos = Scr_ReadCodePos(&fs.pos);
                if (currentCaseValue == caseValue)
                {
                    fs.pos = currentCodePos;
                    iassert(fs.pos);
                    goto loop_dec_top;
                }
                --caseCount;
            } while (caseCount);
            if (!currentCaseValue)
            {
                fs.pos = currentCodePos;
                iassert(fs.pos);
            }
            --fs.top;
            continue;

        case OP_endswitch:
            caseCount = Scr_ReadUnsignedShort(&fs.pos);
            fs.pos += 2 * sizeof(const char *) * caseCount;
            continue;

        case OP_vector:
            fs.top -= 2;
            Scr_CastVector(fs.top);
            continue;

        case OP_NOP:
            continue;

        case OP_abort:
            iassert(g_script_error_level >= 0);
            --g_script_error_level;
            return 0;

        case OP_object:
            INC_TOP();
            classnum = Scr_ReadUnsigned(&fs.pos);
            entnum = Scr_ReadUnsigned(&fs.pos);
            fs.top->u.pointerValue = FindEntityId(entnum, classnum);
            if (!fs.top->u.pointerValue)
            {
                fs.top->type = VAR_UNDEFINED;
                Scr_Error("unknown object");
            }
            fs.top->type = VAR_POINTER;
            AddRefToObject(fs.top->u.pointerValue);
            continue;

        case OP_thread_object:
            INC_TOP();
            fs.top->u.pointerValue = Scr_ReadUnsignedShort(&fs.pos);
            fs.top->type = VAR_POINTER;
            AddRefToObject(fs.top->u.pointerValue);
            continue;

        case OP_EvalLocalVariable:
            INC_TOP();
            tempValue = Scr_EvalVariable(fs.localId, FindVariable(fs.localId, Scr_ReadUnsignedShort(&fs.pos)));
            fs.top->u = tempValue.u;
            fs.top->type = tempValue.type;
            continue;

        case OP_EvalLocalVariableRef:
            fieldValueIndex = 0;
            fieldValueId = FindVariable(fs.localId, Scr_ReadUnsignedShort(&fs.pos));
            fieldValueBank = Scr_GetChildBankBegin(fs.localId);
            if (fieldValueId)
                continue;
            Scr_Error("cannot create a new local variable in the debugger");

        case OP_prof_begin:
        case OP_prof_end:
            ++fs.pos;
            continue;

        default:
            continue;
        }
    }
method_call_overflow:
    Scr_Error("script stack overflow (too many embedded function calls)");
    goto not_an_object1;
method_call_pointer_overflow:
    Scr_StoreErrorIndex(1);
    Scr_Error("script stack overflow (too many embedded function calls)");
    goto not_an_object1;
method_thread_call_overflow:
    Scr_StoreErrorIndex(1);
    Scr_Error("script stack overflow (too many embedded function calls)");
    goto not_an_object1;
method_thread_call_pointer_overflow:
    Scr_StoreErrorIndex(1);
    Scr_Error("script stack overflow (too many embedded function calls)");
    goto not_an_object1;
waittill_string_error:
    ++fs.top;
    Scr_StoreErrorIndex(3);
    Scr_Error("first parameter of waittill must evaluate to a string");
    goto not_an_object2;
notify_string_error:
    ++fs.top;
    Scr_StoreErrorIndex(1);
    Scr_Error("first parameter of notify must evaluate to a string");
    goto not_an_object2;
endon_string_error:
    Scr_Error("first parameter of endon must evaluate to a string");
not_an_object2:
    objectId = fs.top->u.pointerValue;
not_an_object2_id:
    objectType = GetObjectType(objectId);
    Scr_Error(va("%s is not an object", var_typename[objectType]));
not_an_object1:
    Scr_Error(va("%s is not an object", var_typename[fs.top->type]));
error_recover:
    switch (opcode)
    {
    case OP_EvalLocalArrayRefCached0:
    case OP_EvalLocalArrayRefCached:
    case OP_EvalArrayRef:
    case OP_ClearArray:
    case OP_EvalLocalVariableRef:
        iassert(scrVarDev.error_index >= -1);
        if (scrVarDev.error_index < 0)
            Scr_StoreErrorIndex(1);
        break;

    case OP_EvalSelfFieldVariable:
    case OP_EvalFieldVariable:
    case OP_ClearFieldVariable:
    case OP_SetVariableField:
    case OP_SetSelfFieldVariableField:
    case OP_inc:
    case OP_dec:
        Scr_StoreErrorIndex(0);
        break;

    case OP_CallBuiltin0:
    case OP_CallBuiltin1:
    case OP_CallBuiltin2:
    case OP_CallBuiltin3:
    case OP_CallBuiltin4:
    case OP_CallBuiltin5:
    case OP_CallBuiltin:
        iassert(scrVarDev.error_index >= 0);
        if (scrVarDev.error_index > 0)
            Scr_StoreErrorIndex(scrVmPub.outparamcount - scrVarDev.error_index + 1);
        break;

    case OP_CallBuiltinMethod0:
    case OP_CallBuiltinMethod1:
    case OP_CallBuiltinMethod2:
    case OP_CallBuiltinMethod3:
    case OP_CallBuiltinMethod4:
    case OP_CallBuiltinMethod5:
    case OP_CallBuiltinMethod:
        iassert(scrVarDev.error_index >= -1);
        if (scrVarDev.error_index <= 0)
        {
            if (scrVarDev.error_index < 0)
                Scr_StoreErrorIndex(1);
        }
        else
        {
            Scr_StoreErrorIndex(scrVmPub.outparamcount - scrVarDev.error_index + 2);
        }
        break;

    default:
        break;
    }

    RuntimeError((char*)fs.pos, scrVarDev.error_index, scrVarDev.error_message, scrVmGlob.dialog_error_message);
    Scr_ClearErrorMessage();

    switch (opcode)
    {
    // Nothing to do for OP_inc and OP_dec: the value stays on the stack and the OP_SetVariableField behind them
    // writes it back. A variable that was undefined is removed by that.
    case OP_EvalSelfFieldVariableRef:
    case OP_EvalFieldVariableRef:
        fieldValueIndex = 0;
        fieldValueId = GetDummyFieldValue();
        fieldValueBank = VARIABLELIST_CHILD_BEGIN;
        break;

    case OP_EvalLocalArrayRefCached0:
    case OP_EvalLocalArrayRefCached:
    case OP_EvalArrayRef:
    case OP_EvalLocalVariableRef:
        fieldValueIndex = 0;
        fieldValueId = GetDummyFieldValue();
        fieldValueBank = VARIABLELIST_CHILD_BEGIN;
        RemoveRefToValue(fs.top->type, fs.top->u);
        --fs.top;
        break;

    case OP_CastFieldObject:
        objectId = GetDummyObject();
        --fs.top;
        break;

    case OP_EvalLocalVariableObjectCached:
        ++fs.pos;
        objectId = GetDummyObject();
        break;

    case OP_GetSelfObject:
        objectId = GetDummyObject();
        break;

    case OP_ClearFieldVariable:
        if (scrVmPub.outparamcount)
        {
            iassert(scrVmPub.outparamcount == 1);
            iassert(scrVmPub.top->type == VAR_UNDEFINED);
            scrVmPub.outparamcount = 0;
        }
        break;

    case OP_SetVariableField:
        if (scrVmPub.outparamcount)
        {
            iassert(scrVmPub.outparamcount == 1);
            iassert(scrVmPub.top == fs.top);
            RemoveRefToValue(fs.top->type, fs.top->u);
            scrVmPub.outparamcount = 0;
        }
        --fs.top;
        break;

    case OP_SetSelfFieldVariableField:
        RemoveRefToValue(fs.top->type, fs.top->u);
        scrVmPub.outparamcount = 0;
        --fs.top;
        break;

    case OP_CallBuiltin0:
    case OP_CallBuiltin1:
    case OP_CallBuiltin2:
    case OP_CallBuiltin3:
    case OP_CallBuiltin4:
    case OP_CallBuiltin5:
    case OP_CallBuiltin:
    case OP_CallBuiltinMethod0:
    case OP_CallBuiltinMethod1:
    case OP_CallBuiltinMethod2:
    case OP_CallBuiltinMethod3:
    case OP_CallBuiltinMethod4:
    case OP_CallBuiltinMethod5:
    case OP_CallBuiltinMethod:
        [[msvc::forceinline_calls]] Scr_ClearOutParams();
        fs.top = scrVmPub.top + 1;
        scrVmPub.top[1].type = VAR_UNDEFINED;
        break;

    case OP_jumpback:
        jumpOffset = Scr_ReadUnsignedShort(&fs.pos);
        fs.pos -= jumpOffset;
        break;

    case OP_waittillmatch:
        ++fs.pos;
        [[fallthrough]];
    case OP_waittill:
    case OP_endon:
        RemoveRefToValue(fs.top->type, fs.top->u);
        --fs.top;
        RemoveRefToValue(fs.top->type, fs.top->u);
        --fs.top;
        break;

    case OP_EvalLocalArrayCached:
    case OP_EvalArray:
        RemoveRefToValue(fs.top->type, fs.top->u);
        fs.top--;
        RemoveRefToValue(fs.top->type, fs.top->u);
        fs.top->type = VAR_UNDEFINED;
        break;

    case OP_checkclearparams:
        iassert(fs.top->type != VAR_CODEPOS);
        while (fs.top->type != VAR_PRECODEPOS)
        {
            RemoveRefToValue(fs.top->type, fs.top->u);
            --fs.top;
            iassert(fs.top->type != VAR_CODEPOS);
        }
        fs.top->type = VAR_CODEPOS;
        break;

    case OP_ScriptFunctionCall2:
    case OP_ScriptFunctionCall:
    case OP_ScriptMethodCall:
        Scr_ReadCodePos(&fs.pos);
        goto methodcallpointer;

    case OP_ScriptFunctionCallPointer:
    case OP_ScriptMethodCallPointer:
methodcallpointer:
        iassert(fs.top->type != VAR_CODEPOS);
        while (fs.top->type != VAR_PRECODEPOS)
        {
            RemoveRefToValue(fs.top->type, fs.top->u);
            --fs.top;
            iassert(fs.top->type != VAR_CODEPOS);
        }
        fs.top->type = VAR_UNDEFINED;
        break;

    case OP_EvalSelfFieldVariable:
    case OP_EvalFieldVariable:
        fs.top->type = VAR_UNDEFINED;
        break;

    case OP_ScriptThreadCallPointer:

        RemoveRefToValue(fs.top->type, fs.top->u);
        --fs.top;
        goto scriptmethodthreadcallpointer;

    case OP_ScriptThreadCall:
    case OP_ScriptMethodThreadCall:
        Scr_ReadCodePos(&fs.pos);
        goto scriptmethodthreadcallpointer;

    case OP_ScriptMethodThreadCallPointer:
scriptmethodthreadcallpointer:
        for (outparamcount = *(const unsigned char *)fs.pos++; outparamcount; --outparamcount)
            RemoveRefToValue(fs.top--);
        ++fs.top;
        fs.top->type = VAR_UNDEFINED;
        break;

    case OP_JumpOnFalse:
    case OP_JumpOnTrue:
    case OP_JumpOnFalseExpr:
    case OP_JumpOnTrueExpr:
        Scr_ReadUnsignedShort(&fs.pos);
        --fs.top;
        break;

    case OP_notify:
        while (fs.top->type != VAR_PRECODEPOS)
        {
            RemoveRefToValue(fs.top->type, fs.top->u);
            --fs.top;
            iassert(fs.top->type != VAR_CODEPOS);
        }
        RemoveRefToValue(fs.top->type, fs.top->u);
        --fs.top;
        break;

    case OP_switch:
        if (caseCount)
        {
            do
            {
                currentCaseValue = Scr_ReadUnsigned(&fs.pos);
                currentCodePos = Scr_ReadCodePos(&fs.pos);
                --caseCount;
            } while (caseCount);

            if (!currentCaseValue)
            {
                fs.pos = currentCodePos;
                iassert(fs.pos);
            }
        }
        RemoveRefToValue(fs.top->type, fs.top->u);
        --fs.top;
        break;

    case OP_ClearArray:
    case OP_wait:
        RemoveRefToValue(fs.top->type, fs.top->u);
        --fs.top;
        break;

    case OP_bit_or:
    case OP_bit_ex_or:
    case OP_bit_and:
    case OP_equality:
    case OP_inequality:
    case OP_less:
    case OP_greater:
    case OP_less_equal:
    case OP_greater_equal:
    case OP_shift_left:
    case OP_shift_right:
    case OP_plus:
    case OP_minus:
    case OP_multiply:
    case OP_divide:
    case OP_mod:
        --fs.top;
        break;

    default:
        break;
    }
    iassert(!scrVmPub.inparamcount);
    iassert(!scrVmPub.outparamcount);

    goto error_restart;
}

static uint32_t __cdecl VM_Execute(uint32_t localId, const char *pos, uint32_t paramcount)
{
    int time;
    function_stack_t fs_backup;
    VariableValue *startTop;
    int type;
    int thread_count_backup;
    uint32_t localIda;
    uint32_t paramcounta;

    iassert(paramcount <= scrVmPub.inparamcount);
    Scr_ClearOutParams();
    startTop = scrVmPub.top - paramcount;
    paramcounta = scrVmPub.inparamcount - paramcount;
    if (scrVmPub.function_count < 30)
    {
        fs_backup = fs;
        thread_count_backup = thread_count;
        fs.localId = localId;
        fs.startTop = startTop;
        if (scrVmPub.function_count)
        {
            ++scrVmPub.function_count;
            ++scrVmPub.function_frame;
            scrVmPub.function_frame->fs.localId = 0;
        }
        scrVmPub.function_frame->fs.pos = pos;
        ++scrVmPub.function_count;
        ++scrVmPub.function_frame;
        scrVmPub.function_frame->fs.localId = localId;
        type = startTop->type;
        startTop->type = VAR_PRECODEPOS;
        scrVmPub.inparamcount = 0;
        fs.top = scrVmPub.top;
        fs.pos = pos;
        fs.localVarCount = 0;
        thread_count = 0;

        if (scrVarDev.bScriptProfile)
        {
            scrVmDebugPub.builtInTime = 0;
            time = __rdtsc();
            localIda = VM_ExecuteInternal();
            if (!scrVmPub.function_count)
                Scr_AddProfileTime(pos, __rdtsc() - time, scrVmDebugPub.builtInTime);
        }
        else
        {
            localIda = VM_ExecuteInternal();
        }
        fs = fs_backup;
        thread_count = thread_count_backup;
        startTop->type = (Vartype_t)type;
        scrVmPub.top = startTop + 1;
        scrVmPub.inparamcount = paramcounta + 1;
        iassert(!scrVmPub.outparamcount);
        ClearVariableValue(VARIABLELIST_CHILD_BEGIN, scrVarPub.tempVariable);
        if (scrVmPub.function_count)
        {
            --scrVmPub.function_count;
            --scrVmPub.function_frame;
        }
        return localIda;
    }
    else
    {
        Scr_KillThread(localId);
        scrVmPub.inparamcount = paramcounta + 1;
        iassert(!scrVmPub.outparamcount);
        while (paramcounta)
        {
            RemoveRefToValue(scrVmPub.top->type, scrVmPub.top->u);
            --scrVmPub.top;
            --paramcounta;
        }
        ++scrVmPub.top;
        scrVmPub.top->type = VAR_UNDEFINED;
        RuntimeError((char *)pos, 0, "script stack overflow (too many embedded function calls)", NULL);
        return localId;
    }
}

uint16_t __cdecl Scr_ExecEntThreadNum(
    uint32_t entnum,
    uint32_t classnum,
    int handle,
    uint32_t paramcount)
{
    const char *pos;
    const char *varUsagePos;
    uint32_t objId;
    uint32_t id;

    pos = &scrVarPub.programBuffer[handle];
    if (!scrVmPub.function_count)
    {
        if ((int *)scrVmPub.localVars != &scrVmGlob.starttime)
            MyAssertHandler(".\\script\\scr_vm.cpp", 4087, 0, "%s", "scrVmPub.localVars == scrVmGlob.localVarsStack - 1");

        Scr_ResetTimeout();
    }
    if (!scrVarPub.timeArrayId)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4093, 0, "%s", "scrVarPub.timeArrayId");
    if (!handle)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4094, 0, "%s", "handle");
    SCR_DEV_COUNT(++scrVarDev.ext_threadcount);
    iassert(Scr_IsInOpcodeMemory( pos ));
    varUsagePos = scrVarDev.varUsagePos;
    SCR_SET_VAR_USAGE_POS(pos + 1);
    objId = Scr_GetEntityId(entnum, classnum);
    AddRefToObject(objId);
    id = VM_Execute(AllocThread(objId), pos, paramcount);
    SCR_SET_VAR_USAGE_POS(varUsagePos);
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[id];
    RemoveRefToValue(scrVmPub.top->type, scrVmPub.top->u);
    scrVmPub.top->type = VAR_UNDEFINED;
    --scrVmPub.top;
    --scrVmPub.inparamcount;
    if (!scrVmPub.function_count)
    {

        if ((int *)scrVmPub.localVars != &scrVmGlob.starttime)
            MyAssertHandler(".\\script\\scr_vm.cpp", 4129, 0, "%s", "scrVmPub.localVars == scrVmGlob.localVarsStack - 1");
    }
    return id;
}

void __cdecl Scr_AddExecThread(int handle, uint32_t paramcount)
{
    uint32_t v3;
    const char *pos;
    const char *varUsagePos;

    pos = &scrVarPub.programBuffer[handle];
    if (!scrVmPub.function_count)
    {
        if ((int *)scrVmPub.localVars != &scrVmGlob.starttime)
            MyAssertHandler(".\\script\\scr_vm.cpp", 4149, 0, "%s", "scrVmPub.localVars == scrVmGlob.localVarsStack - 1");

        Scr_ResetTimeout();
    }
    if (!scrVarPub.timeArrayId)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4155, 0, "%s", "scrVarPub.timeArrayId");
    if (!handle)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4156, 0, "%s", "handle");
    iassert(Scr_IsInOpcodeMemory( pos ));
    varUsagePos = scrVarDev.varUsagePos;
    SCR_SET_VAR_USAGE_POS(pos + 1);
    AddRefToObject(scrVarPub.levelId);
    v3 = VM_Execute(AllocThread(scrVarPub.levelId), pos, paramcount);
    RemoveRefToObject(v3);
    SCR_SET_VAR_USAGE_POS(varUsagePos);
    ++scrVmPub.outparamcount;
    --scrVmPub.inparamcount;
    if (!scrVmPub.function_count)
    {

        if ((int *)scrVmPub.localVars != &scrVmGlob.starttime)
            MyAssertHandler(".\\script\\scr_vm.cpp", 4179, 0, "%s", "scrVmPub.localVars == scrVmGlob.localVarsStack - 1");
    }
}

void __cdecl Scr_FreeThread(uint16_t handle)
{
    if (!scrVarPub.timeArrayId)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4236, 0, "%s", "scrVarPub.timeArrayId");
    if (!handle)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4237, 0, "%s", "handle");
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[handle];
    RemoveRefToObject(handle);
    SCR_DEV_COUNT(--scrVarDev.ext_threadcount);
}

void __cdecl Scr_ExecCode(const char *pos, uint32_t localId)
{
    uint32_t localIda;

    Scr_ResetTimeout();
    if (!scrVarPub.timeArrayId)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4256, 0, "%s", "scrVarPub.timeArrayId");
    if (scrVmPub.inparamcount)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4257, 0, "%s", "!scrVmPub.inparamcount");
    if (scrVmPub.outparamcount)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4258, 0, "%s", "!scrVmPub.outparamcount");
    if (scrVarPub.evaluate)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4260, 0, "%s", "!scrVarPub.evaluate");
    if (scrVmPub.debugCode)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4262, 0, "%s", "!scrVmPub.debugCode");
    scrVmPub.debugCode = 1;
    if (localId)
    {
        VM_Execute(localId, pos, 0);
    }
    else
    {
        AddRefToObject(scrVarPub.levelId);
        localIda = AllocThread(scrVarPub.levelId);
        VM_Execute(localIda, pos, 0);
        Scr_KillThread(localIda);
        RemoveRefToObject(localIda);
    }
    if (!scrVmPub.debugCode)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4278, 0, "%s", "scrVmPub.debugCode");
    scrVmPub.debugCode = 0;
    if (scrVmPub.inparamcount != 1)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4281, 0, "%s", "scrVmPub.inparamcount == 1");
    if (scrVmPub.outparamcount)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4282, 0, "%s", "!scrVmPub.outparamcount");
    if (scrVmPub.function_count)
    {
        --scrVmPub.function_count;
        --scrVmPub.function_frame;
    }
    --scrVmPub.top;
    scrVmPub.inparamcount = 0;
}

void __cdecl Scr_InitSystem(int sys)
{
    if (sys != 1)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4319, 0, "%s", "sys == SCR_SYS_GAME");
    if (scrVarPub.timeArrayId)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4320, 0, "%s", "!scrVarPub.timeArrayId");
    iassert(!scrVarDev.ext_threadcount);
    if (scrVarDev.varUsagePos)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4326, 0, "%s", "!scrVarPub.varUsagePos");
    SCR_SET_VAR_USAGE_POS("<script init variable>");
    scrVarPub.timeArrayId = AllocObject();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrVarPub.timeArrayId];
    if (scrVarPub.pauseArrayId)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4340, 0, "%s", "!scrVarPub.pauseArrayId");
    scrVarPub.pauseArrayId = Scr_AllocArray();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrVarPub.pauseArrayId];

    iassert(!scrVarPub.notifyArrayId);
    scrVarPub.notifyArrayId = Scr_AllocArray();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrVarPub.notifyArrayId];
    iassert(!scrVarPub.stackArrayId);
    scrVarPub.stackArrayId = Scr_AllocArray();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrVarPub.stackArrayId];
    if (scrVarPub.levelId)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4347, 0, "%s", "!scrVarPub.levelId");
    scrVarPub.levelId = AllocObject();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrVarPub.levelId];
    if (scrVarPub.animId)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4354, 0, "%s", "!scrVarPub.animId");
    scrVarPub.animId = AllocObject();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrVarPub.animId];
    if (scrVarPub.freeEntList)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4361, 0, "%s", "!scrVarPub.freeEntList");
    scrVarPub.time = 0;
    g_script_error_level = -1;

    Scr_IncTime();
    SCR_SET_VAR_USAGE_POS(0);
}

void __cdecl Scr_ShutdownSystem(uint8_t sys)
{
    uint32_t id;

    iassert(sys == SCR_SYS_GAME);

    Com_Memset(scrVarPub.saveIdMap, 0, sizeof(scrVarPub.saveIdMap));
    SCR_SET_VAR_USAGE_POS("<script shutdown variable>");
    Scr_FreeEntityList();

    if (!scrVarPub.timeArrayId)
    {
        SCR_SET_VAR_USAGE_POS(0);
        return;
    }

    const int function_count = scrVmPub.function_count;
    scrVmPub.function_count = 0;

    for (id = FindFirstSibling(scrVarPub.timeArrayId); id; id = FindFirstSibling(scrVarPub.timeArrayId))
    {
        VM_TerminateTime(FindObject(scrVarPub.timeArrayId, id));
        RemoveVariable(scrVarPub.timeArrayId, GetVariableName(scrVarPub.timeArrayId, id));
    }

    for (id = FindFirstSibling(scrVarPub.pauseArrayId); id; id = FindFirstSibling(scrVarPub.pauseArrayId))
    {
        const uint32_t selfNameId = FindObject(scrVarPub.pauseArrayId, id);
        const uint32_t selfId = FindFirstSibling(selfNameId);
        iassert(selfId);
        const uint32_t parentId = GetVariableValueAddress(selfNameId, selfId)->u.pointerValue;

        AddRefToObject(parentId);
        Scr_CancelNotifyListInternal(parentId);
        RemoveRefToObject(parentId);
    }

    iassert(scrVarPub.levelId);
    ClearObject(scrVarPub.levelId);
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrVarPub.levelId];
    RemoveRefToEmptyObject(scrVarPub.levelId);
    scrVarPub.levelId = 0;

    iassert(scrVarPub.animId);
    ClearObject(scrVarPub.animId);
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrVarPub.animId];
    RemoveRefToEmptyObject(scrVarPub.animId);
    scrVarPub.animId = 0;

    iassert(scrVarPub.timeArrayId);
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrVarPub.timeArrayId];
    RemoveRefToEmptyObject(scrVarPub.timeArrayId);
    scrVarPub.timeArrayId = 0;

    iassert(scrVarPub.pauseArrayId);
    iassert(!GetArraySize(scrVarPub.pauseArrayId));
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrVarPub.pauseArrayId];
    RemoveRefToEmptyObject(scrVarPub.pauseArrayId);
    scrVarPub.pauseArrayId = 0;

    iassert(scrVarPub.notifyArrayId);
    iassert(!GetArraySize(scrVarPub.notifyArrayId));
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrVarPub.notifyArrayId];
    RemoveRefToEmptyObject(scrVarPub.notifyArrayId);
    scrVarPub.notifyArrayId = 0;

    iassert(scrVarPub.stackArrayId);
    iassert(!GetArraySize(scrVarPub.stackArrayId));
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrVarPub.stackArrayId];
    RemoveRefToEmptyObject(scrVarPub.stackArrayId);
    scrVarPub.stackArrayId = 0;

    iassert(!scrVarPub.freeEntList);
    SCR_SET_VAR_USAGE_POS(0);

    if (function_count)
    {
        scrVarPub.bInited = 0;
        Scr_Init();
        if (scrStringDebugGlob)
            scrStringDebugGlob->ignoreLeaks = 1;
    }
    else
    {
        iassert(!scrVarDev.ext_threadcount);
        iassert(Scr_IsStackClear());
    }
}

static void __cdecl VM_TerminateTime(uint32_t timeId)
{
    iassert(timeId);
    iassert(!scrVmPub.function_count);

    const uint32_t bankBegin = Scr_GetChildBankBegin(timeId);
    AddRefToObject(timeId);

    for (uint32_t stackId = FindFirstSibling(timeId); stackId; stackId = FindFirstSibling(timeId))
    {
        const uint32_t startLocalId = GetVariableKeyObject(bankBegin, stackId);
        iassert(startLocalId);
        iassert(GetValueType(bankBegin, stackId) == VAR_STACK);
        VariableStackBuffer *stackValue = GetVariableValueAddress(timeId, stackId)->u.stackValue;
        RemoveObjectVariable(timeId, startLocalId);
        Scr_ClearWaitTime(startLocalId);
        VM_TerminateStackInternal(startLocalId, startLocalId, stackValue);
    }

    RemoveRefToObject(timeId);
}

int __cdecl Scr_IsSystemActive(uint8_t sys)
{
    return scrVarPub.timeArrayId != 0;
}

int __cdecl Scr_GetInt(uint32_t index)
{
	if (index < scrVmPub.outparamcount)
	{
		VariableValue *entryValue = scrVmPub.top - index;
		if (entryValue->type == VAR_INTEGER)
			return entryValue->u.intValue;
		Scr_StoreErrorIndex(index + 1);
		Scr_Error(va("type %s is not an int", var_typename[entryValue->type]));
	}
	else
	{
		Scr_Error(va("parameter %d does not exist", index + 1));
	}
	return 0;
}

scr_anim_s __cdecl Scr_GetAnim(uint32_t index, XAnimTree_s* tree)
{
    scr_anim_s anim;

    if (index < scrVmPub.outparamcount)
    {
        VariableValue *value = scrVmPub.top - index;
        if (value->type == VAR_ANIMATION)
        {
            anim.linkPointer = value->u.codePosValue;
            if (!tree)
                return anim;
            if (Scr_GetAnims(anim.tree) == scr_host.getTreeAnims(tree))
                return anim;
            Scr_StoreErrorMessage(va(
                "anim '%s' in animtree '%s' does not belong to the entity's animtree '%s'",
                Scr_AnimDebugName(Scr_GetAnims(anim.tree), anim.index),
                scr_host.animTreeName(Scr_GetAnims(anim.tree)),
                scr_host.animTreeName(scr_host.getTreeAnims(tree))));
        }
        else
        {
            Scr_StoreErrorMessage(va("type %s is not an anim", var_typename[value->type]));
        }
        RemoveRefToValue(value->type, value->u);
        value->type = VAR_UNDEFINED;
        Scr_StoreErrorIndex(index + 1);
        Scr_ErrorInternal();
    }
    else
    {
        Scr_Error(va("parameter %d does not exist", index + 1));
    }
    anim.index = 0;
    anim.tree = 0;
    return anim;
}

// jb_mp_s: 0x10234D40
void Scr_ErrorInternal()
{
    if (!scrVarPub.evaluate && !scrCompilePub.script_loading)
    {
        if (Scr_IsDeveloper() && scrVmGlob.loading)
            scrVmPub.terminal_error = 1;

        if (scrVmPub.function_count || scrVmPub.debugCode)
        {
            bcassert(g_script_error_level, ARRAY_COUNT(g_script_error));

            longjmp(g_script_error[g_script_error_level], -1);
        }

        Sys_Error("%s", scrVarDev.error_message);
    }

    if (scrVmPub.terminal_error)
        Sys_Error("%s", scrVarDev.error_message);
}

float __cdecl Scr_GetFloat(uint32_t index)
{
    VariableValue* value;

    if (index < scrVmPub.outparamcount)
    {
        value = scrVmPub.top - index;
        if (value->type == VAR_FLOAT)
            return value->u.floatValue;
        if (value->type == VAR_INTEGER)
            return (float)value->u.intValue;
        Scr_StoreErrorIndex(index + 1);
        Scr_Error(va("type %s is not a float", var_typename[value->type]));
    }
    Scr_Error(va("parameter %d does not exist", index + 1));
    return 0.0f;
}

uint32_t __cdecl Scr_GetConstString(uint32_t index)
{
    if (index < scrVmPub.outparamcount)
    {
        VariableValue *value = scrVmPub.top - index;
        if (Scr_CastString(value))
        {
            iassert(value->type == VAR_STRING);
            SL_CheckExists(value->u.intValue);
            return value->u.stringValue;
        }
        Scr_StoreErrorIndex(index + 1);
        Scr_ErrorInternal();
    }
    else
    {
        Scr_Error(va("parameter %d does not exist", index + 1));
    }
    return 0;
}

uint32_t __cdecl Scr_GetConstLowercaseString(uint32_t index)
{
    const char* string;
    uint32_t stringValue;
    char str[8192];
    int i;
    VariableValue* value;

    if (index < scrVmPub.outparamcount)
    {
        value = scrVmPub.top - index;
        if (Scr_CastString(value))
        {
            iassert(value->type == VAR_STRING);
            stringValue = value->u.stringValue;
            string = SL_ConvertToString(value->u.stringValue);
            for (i = 0; ; ++i)
            {
                str[i] = tolower(string[i]);
                if (!string[i])
                    break;
            }
            iassert(value->type == VAR_STRING);
            value->u.stringValue = SL_GetString(str, 0);
            SL_RemoveRefToString(stringValue);
            SL_CheckExists(value->u.intValue);
            return value->u.stringValue;
        }
        Scr_StoreErrorIndex(index + 1);
        Scr_ErrorInternal();
    }
    else
    {
        Scr_Error(va("parameter %d does not exist", index + 1));
    }
    return 0;

}

const char* __cdecl Scr_GetString(uint32_t index)
{
    return SL_ConvertToString(Scr_GetConstString(index));
}

uint32_t __cdecl Scr_GetConstStringIncludeNull(uint32_t index)
{
    if (index >= scrVmPub.outparamcount || (scrVmPub.top - index)->type)
        return Scr_GetConstString(index);

    return 0;
}

const char* __cdecl Scr_GetDebugString(uint32_t index)
{
    const char* v2;
    VariableValue* value;

    if (index >= scrVmPub.outparamcount)
    {
        Scr_Error(va("parameter %d does not exist", index + 1));
        return 0;
    }
    else
    {
        value = scrVmPub.top - index;
        Scr_CastDebugString(value);

        iassert(value->type == VAR_STRING);
        return SL_ConvertToString(value->u.intValue);
    }
}

uint32_t __cdecl Scr_GetConstIString(uint32_t index)
{
	if (index < scrVmPub.outparamcount)
	{
		VariableValue *entryValue = scrVmPub.top - index;
		if (entryValue->type == VAR_ISTRING)
			return entryValue->u.stringValue;
		Scr_StoreErrorIndex(index + 1);
		Scr_Error(va("type %s is not a localized string", var_typename[entryValue->type]));
	}
	else
	{
		Scr_Error(va("parameter %d does not exist", index + 1));
	}
	return 0;
}

const char* __cdecl Scr_GetIString(uint32_t index)
{
    return SL_ConvertToString(Scr_GetConstIString(index));
}

void __cdecl Scr_GetVector(uint32_t index, float* vectorValue)
{
    const char* v2;
    const char* v3;
    const float* vecValue;
    VariableValue* value;

    if (index < scrVmPub.outparamcount)
    {
        value = scrVmPub.top - index;
        if (value->type == VAR_VECTOR)
        {
            vecValue = value->u.vectorValue;
            vectorValue[0] = vecValue[0];
            vectorValue[1] = vecValue[1];
            vectorValue[2] = vecValue[2];
            return;
        }
        Scr_StoreErrorIndex(index + 1);
        Scr_Error(va("type %s is not a vector", var_typename[value->type]));
    }
    Scr_Error(va("parameter %d does not exist", index + 1));
}

scr_entref_t __cdecl Scr_GetEntityRef(uint32_t index)
{
    if (index < scrVmPub.outparamcount)
    {
        VariableValue *value = scrVmPub.top - index;
        if (value->type == VAR_POINTER)
        {
            const uint32_t id = value->u.intValue;
            if (GetObjectType(id) == VAR_ENTITY)
                return Scr_GetEntityIdRef(id);
            Scr_StoreErrorIndex(index + 1);
            Scr_Error(va("type %s is not an entity", var_typename[GetObjectType(id)]));
        }
        Scr_StoreErrorIndex(index + 1);
        Scr_Error(va("type %s is not an entity", var_typename[value->type]));
    }
    else
    {
        Scr_Error(va("parameter %d does not exist", index + 1));
    }
    scr_entref_t entref;
    entref.entnum = 0;
    entref.classnum = 0;
    return entref;
}

uint32_t __cdecl Scr_GetObject(uint32_t paramnum)
{
	if (paramnum < scrVmPub.outparamcount)
	{
		VariableValue *var = scrVmPub.top - paramnum;
		if (var->type == VAR_POINTER)
			return var->u.pointerValue;
		Scr_StoreErrorIndex(paramnum + 1);
		Scr_Error(va("type %s is not an object", var_typename[var->type]));
	}
	else
	{
		Scr_Error(va("parameter %d does not exist", paramnum + 1));
	}
	return 0;
}

int __cdecl Scr_GetType(uint32_t index)
{
    if (index < scrVmPub.outparamcount)
        return (scrVmPub.top - index)->type;
    Scr_Error(va("parameter %d does not exist", index + 1));
    return 0;
}

const char* __cdecl Scr_GetTypeName(uint32_t index)
{
    const char* v2;

    if (index < scrVmPub.outparamcount)
        return var_typename[(scrVmPub.top - index)->type];
    Scr_Error(va("parameter %d does not exist", index + 1));
    return 0;
}

VariableValue *__cdecl Scr_GetVariable(uint32_t index)
{
    if (index < scrVmPub.outparamcount)
        return scrVmPub.top - index;
    Scr_Error(va("parameter %d does not exist", index + 1));
    return nullptr;
}

uint32_t __cdecl Scr_GetPointerType(uint32_t index)
{
    if (index < scrVmPub.outparamcount)
    {
        if ((scrVmPub.top - index)->type == VAR_POINTER)
            return GetObjectType((scrVmPub.top - index)->u.stringValue);
        Scr_Error(va("type %s is not an object", var_typename[(scrVmPub.top - index)->type]));
    }
    Scr_Error(va("parameter %d does not exist", index + 1));
    return 0;
}

uint32_t __cdecl Scr_GetNumParam()
{
    return scrVmPub.outparamcount;
}

void __cdecl Scr_AddBool(uint32_t value)
{
    iassert(value == 0 || value == 1);

    IncInParam();
    scrVmPub.top->type = VAR_INTEGER;
    scrVmPub.top->u.intValue = value;
}

static void IncInParam()
{
    if ((scrVmPub.top < (VariableValue*)&scrVmGlob - 1 || scrVmPub.top >(VariableValue*) & scrVmGlob)
        && (scrVmPub.top < scrVmPub.stack || scrVmPub.top > scrVmPub.maxstack))
    {
        MyAssertHandler(
            ".\\script\\scr_vm.cpp",
            3894,
            0,
            "%s",
            "((scrVmPub.top >= scrVmGlob.eval_stack - 1) && (scrVmPub.top <= scrVmGlob.eval_stack)) || ((scrVmPub.top >= scrVmP"
            "ub.stack) && (scrVmPub.top <= scrVmPub.maxstack))");
    }
    Scr_ClearOutParams();
    if (scrVmPub.top == scrVmPub.maxstack)
        Sys_Error("Internal script stack overflow");
    ++scrVmPub.top;
    ++scrVmPub.inparamcount;
    if ((scrVmPub.top < (VariableValue*)&scrVmGlob || scrVmPub.top > &scrVmGlob.eval_stack[1])
        && (scrVmPub.top < scrVmPub.stack || scrVmPub.top > scrVmPub.maxstack))
    {
        MyAssertHandler(
            ".\\script\\scr_vm.cpp",
            3904,
            0,
            "%s",
            "((scrVmPub.top >= scrVmGlob.eval_stack) && (scrVmPub.top <= scrVmGlob.eval_stack + 1)) || ((scrVmPub.top >= scrVmP"
            "ub.stack) && (scrVmPub.top <= scrVmPub.maxstack))");
    }
}

void __cdecl Scr_AddInt(int value)
{
    IncInParam();
    scrVmPub.top->type = VAR_INTEGER;
    scrVmPub.top->u.intValue = value;
}

void __cdecl Scr_AddFloat(float value)
{
    IncInParam();
    scrVmPub.top->type = VAR_FLOAT;
    scrVmPub.top->u.floatValue = value;
}

void __cdecl Scr_AddAnim(scr_anim_s value)
{
    IncInParam();
    scrVmPub.top->type = VAR_ANIMATION;

    scrVmPub.top->u.intValue = (int32_t)(intptr_t)value.linkPointer;
}

void __cdecl Scr_AddValue(const VariableValue *value)
{
    IncInParam();
    *scrVmPub.top = *value;
    AddRefToValue(value->type, value->u);
}

void __cdecl Scr_AddUndefined()
{
    IncInParam();
    scrVmPub.top->type = VAR_UNDEFINED;
}

void __cdecl Scr_AddObject(uint32_t id)
{
    if (!id)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4891, 0, "%s", "id");
    iassert(GetObjectType( id ) != VAR_THREAD);
    iassert(GetObjectType( id ) != VAR_NOTIFY_THREAD);
    iassert(GetObjectType( id ) != VAR_TIME_THREAD);
    iassert(GetObjectType( id ) != VAR_CHILD_THREAD);
    iassert(GetObjectType( id ) != VAR_DEAD_THREAD);
    IncInParam();
    scrVmPub.top->type = VAR_POINTER;
    scrVmPub.top->u.intValue = id;
    AddRefToObject(id);
}

__declspec(noinline) void __cdecl Scr_AddEntityNum(uint32_t entnum, uint32_t classnum)
{
    uint32_t EntityId;
    const char* varUsagePos;

    varUsagePos = scrVarDev.varUsagePos;
    if (!scrVarDev.varUsagePos)
        SCR_SET_VAR_USAGE_POS("<script entity variable>");
    EntityId = Scr_GetEntityId(entnum, classnum);
    Scr_AddObject(EntityId);
    SCR_SET_VAR_USAGE_POS(varUsagePos);
}

void __cdecl Scr_AddStruct()
{
    uint32_t id;

    id = AllocObject();
    Scr_AddObject(id);
    RemoveRefToObject(id);
}

void __cdecl Scr_AddString(const char* value)
{
    if (!value)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4946, 0, "%s", "value");
    IncInParam();
    scrVmPub.top->type = VAR_STRING;
    scrVmPub.top->u.intValue = SL_GetString(value, 0);
}

void __cdecl Scr_AddIString(const char* value)
{
    if (!value)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4956, 0, "%s", "value");
    IncInParam();
    scrVmPub.top->type = VAR_ISTRING;
    scrVmPub.top->u.intValue = SL_GetString(value, 0);
}

void __cdecl Scr_AddConstString(uint32_t value)
{
    if (!value)
        MyAssertHandler(".\\script\\scr_vm.cpp", 4966, 0, "%s", "value");
    IncInParam();
    scrVmPub.top->type = VAR_STRING;
    scrVmPub.top->u.intValue = value;
    SL_AddRefToString(value);
}

void __cdecl Scr_AddVector(const float* value)
{
    IncInParam();
    scrVmPub.top->type = VAR_VECTOR;
    scrVmPub.top->u.vectorValue = Scr_AllocVector(value);
}

void __cdecl Scr_MakeArray()
{
    IncInParam();
    scrVmPub.top->type = VAR_POINTER;
    scrVmPub.top->u.intValue = Scr_AllocArray();
}

void __cdecl Scr_AddArray()
{
    uint32_t ArraySize;
    const char* varUsagePos;
    uint32_t id;

    varUsagePos = scrVarDev.varUsagePos;
    if (!scrVarDev.varUsagePos)
        SCR_SET_VAR_USAGE_POS("<script array variable>");
    iassert(scrVmPub.inparamcount);
    --scrVmPub.top;
    --scrVmPub.inparamcount;
    iassert(scrVmPub.top->type == VAR_POINTER);
    const uint32_t arrayId = scrVmPub.top->u.pointerValue;
    ArraySize = GetArraySize(arrayId);
    id = GetNewArrayVariable(arrayId, ArraySize);
    SetNewVariableValue(arrayId, id, scrVmPub.top + 1);
    SCR_SET_VAR_USAGE_POS(varUsagePos);
}

void __cdecl Scr_AddArrayStringIndexed(uint32_t stringValue)
{
    uint32_t id;

    if (!scrVmPub.inparamcount)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5019, 0, "%s", "scrVmPub.inparamcount");
    --scrVmPub.top;
    --scrVmPub.inparamcount;
    if (scrVmPub.top->type != VAR_POINTER)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5022, 0, "%s", "scrVmPub.top->type == VAR_POINTER");
    const uint32_t arrayId = scrVmPub.top->u.pointerValue;
    id = GetNewVariable(arrayId, stringValue);
    SetNewVariableValue(arrayId, id, scrVmPub.top + 1);
}

void __cdecl Scr_Error(const char* error)
{
    Scr_SetErrorMessage(error);
    Scr_ErrorInternal();
}

char error_message[1024];
static void __cdecl Scr_SetErrorMessage(const char* error)
{
    if (!scrVarDev.error_message)
    {
        I_strncpyz(error_message, error, 1024);
        Scr_StoreErrorMessage(error_message);
    }
}

// jb_mp_s: 0x102356C0
void __cdecl Scr_TerminalError(const char* error)
{
    Scr_DumpScriptThreads();
    scrVmPub.terminal_error = 1;
    Scr_Error(error);
}

void __cdecl Scr_ParamError(uint32_t index, const char* error)
{
    if (index >= scrVmPub.outparamcount)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5078, 0, "%s", "index < scrVmPub.outparamcount");
    Scr_StoreErrorIndex(index + 1);
    Scr_Error(error);
}

void __cdecl Scr_ObjectError(const char* error)
{
    Scr_StoreErrorIndex(-1);
    Scr_Error(error);
}

char __cdecl SetEntityFieldValue(uint32_t classnum, int entnum, int offset, VariableValue* value)
{
    if (value - scrVmPub.stack <= 0)
        MyAssertHandler(
            ".\\script\\scr_vm.cpp",
            5093,
            0,
            "%s\n\t(value - scrVmPub.stack) = %i",
            "(value - scrVmPub.stack > 0)",
            value - scrVmPub.stack);
    if (value - scrVmPub.maxstack > 0)
        MyAssertHandler(
            ".\\script\\scr_vm.cpp",
            5094,
            0,
            "%s\n\t(value - scrVmPub.maxstack) = %i",
            "(value - scrVmPub.maxstack <= 0)",
            value - scrVmPub.maxstack);
    if (scrVmPub.inparamcount)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5095, 0, "%s", "!scrVmPub.inparamcount");
    if (scrVmPub.outparamcount)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5096, 0, "%s", "!scrVmPub.outparamcount");
    scrVmPub.outparamcount = 1;
    scrVmPub.top = value;
    if (!(scr_host.setObjectField(classnum, entnum, offset)))
    {
        if (scrVmPub.inparamcount)
            MyAssertHandler(".\\script\\scr_vm.cpp", 5102, 0, "%s", "!scrVmPub.inparamcount");
        if (scrVmPub.outparamcount != 1)
            MyAssertHandler(".\\script\\scr_vm.cpp", 5103, 0, "%s", "scrVmPub.outparamcount == 1");
        scrVmPub.outparamcount = 0;
        return 0;
    }
    else
    {
        if (scrVmPub.inparamcount)
            MyAssertHandler(".\\script\\scr_vm.cpp", 5108, 0, "%s", "!scrVmPub.inparamcount");
        if (scrVmPub.outparamcount)
        {
            if (scrVmPub.outparamcount != 1)
                MyAssertHandler(".\\script\\scr_vm.cpp", 5112, 0, "%s", "scrVmPub.outparamcount == 1");
            RemoveRefToValue(scrVmPub.top->type, scrVmPub.top->u);
            --scrVmPub.top;
            scrVmPub.outparamcount = 0;
        }
        return 1;
    }
}

VariableValue __cdecl GetEntityFieldValue(uint32_t classnum, int entnum, int offset)
{
    iassert(!scrVmPub.inparamcount);
    iassert(!scrVmPub.outparamcount);

    scrVmPub.top = scrVmGlob.eval_stack - 1;
    scrVmGlob.eval_stack[0].type = VAR_UNDEFINED;

    scr_host.getObjectField(classnum, entnum, offset);
    iassert(!scrVmPub.inparamcount || scrVmPub.inparamcount == 1);
    iassert(!scrVmPub.outparamcount);
    iassert(scrVmPub.top - scrVmPub.inparamcount == scrVmGlob.eval_stack - 1);

    scrVmPub.inparamcount = 0;
    return scrVmGlob.eval_stack[0];
}

void __cdecl Scr_SetStructField(uint32_t structId, uint32_t index)
{
    uint32_t fieldValueId;
    uint32_t fieldValueIndex;

    if (scrVmPub.outparamcount)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5146, 0, "%s", "!scrVmPub.outparamcount");
    if (scrVmPub.inparamcount != 1)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5147, 0, "%s", "scrVmPub.inparamcount == 1");
    if (scrVarDev.varUsagePos)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5150, 0, "%s", "!scrVarPub.varUsagePos");
    SCR_SET_VAR_USAGE_POS("<radiant field variable>");
    fieldValueIndex = Scr_GetVariableFieldIndex(structId, index);
    fieldValueId = Scr_GetVarId(Scr_GetChildBankBegin(structId), fieldValueIndex);
    if (scrVmPub.inparamcount != 1)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5157, 0, "%s", "scrVmPub.inparamcount == 1");
    scrVmPub.inparamcount = 0;
    SetVariableFieldValue(Scr_GetChildBankBegin(structId), fieldValueId, scrVmPub.top);
    if (scrVmPub.inparamcount)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5162, 0, "%s", "!scrVmPub.inparamcount");
    if (scrVmPub.outparamcount)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5163, 0, "%s", "!scrVmPub.outparamcount");
    --scrVmPub.top;
    SCR_SET_VAR_USAGE_POS(0);
}

void __cdecl Scr_SetDynamicEntityField(uint32_t entnum, uint32_t classnum, uint32_t index)
{
    uint32_t entId;

    if (scrVarDev.varUsagePos)
        MyAssertHandler(".\\script\\scr_vm.cpp", 5178, 0, "%s", "!scrVarPub.varUsagePos");
    SCR_SET_VAR_USAGE_POS("<radiant field variable>");
    entId = Scr_GetEntityId(entnum, classnum);
    iassert(GetObjectType( entId ) == VAR_ENTITY);
    SCR_SET_VAR_USAGE_POS(0);
    Scr_SetStructField(entId, index);
}

void VM_Endon(uint32_t notifyListOwnerId, uint32_t localId, uint32_t name)
{
    VariableValue tempValue;
    uint32_t threadId;

    AddRefToObject(localId);
    threadId = AllocThread(localId);
    const uint32_t notifyListId = GetArray(scrVarPub.notifyArrayId, GetObjectVariable(scrVarPub.notifyArrayId, notifyListOwnerId));
    GetObjectVariable(GetArray(notifyListId, GetVariable(notifyListId, name)), threadId);
    RemoveRefToObject(threadId);
    tempValue.type = VAR_POINTER;
    tempValue.u.pointerValue = notifyListOwnerId;
    const uint32_t selfNameId = GetArray(scrVarPub.pauseArrayId, GetObjectVariable(scrVarPub.pauseArrayId, localId));
    SetNewVariableValue(selfNameId, GetNewObjectVariable(selfNameId, threadId), &tempValue);
    Scr_SetThreadNotifyName(threadId, name);
}

// jb_mp_s: inlined in G_RunFrame, 0x101AC360
void __cdecl Scr_IncTime()
{
    VM_SetTime();
    Scr_FreeEntityList();
    iassert(!(scrVarPub.time & ~VAR_NAME_LOW_MASK));
    ++scrVarPub.time;
    scrVarPub.time &= VAR_NAME_LOW_MASK;
}

void __cdecl Scr_RunCurrentThreads()
{
    iassert(!scrVmPub.function_count);
    iassert(!scrVarDev.error_message);
    iassert(!scrVarDev.error_index);
    iassert(!scrVmPub.outparamcount);
    iassert(!scrVmPub.inparamcount);
    iassert(scrVmPub.top == scrVmPub.stack);

    VM_SetTime();
}

// jb_mp_s: 0x1023B780
static __forceinline void VM_SetTime()
{
    uint32_t id;

    iassert(!(scrVarPub.time & ~VAR_NAME_LOW_MASK));

    if (scrVarPub.timeArrayId)
    {
        id = FindVariable(scrVarPub.timeArrayId, scrVarPub.time);
        if (id)
        {
            VM_Resume(FindObject(scrVarPub.timeArrayId, id));
            SafeRemoveVariable(scrVarPub.timeArrayId, scrVarPub.time);
        }
    }
}

// jb_mp_s: 0x1023B630
static __forceinline void __cdecl VM_Resume(uint32_t timeId)
{
    uint32_t v1;
    uint32_t v2;
    const char* pos;
    int time;
    VariableStackBuffer* stackValue;
    uint32_t stackId;
    uint32_t startLocalId;
    iassert(scrVmPub.top == scrVmPub.stack);

    Scr_ResetTimeout();

    iassert(timeId);

    AddRefToObject(timeId);
    fs.startTop = scrVmPub.stack;
    thread_count = 0;

    const uint32_t bankBegin = Scr_GetChildBankBegin(timeId);

    while (1)
    {
        iassert(!scrVarDev.error_message);
        iassert(!scrVarDev.error_index);
        iassert(!scrVmPub.outparamcount);
        iassert(!scrVmPub.inparamcount);
        iassert(!scrVmPub.function_count);
        iassert(scrVmPub.localVars == scrVmGlob.localVarsStack - 1);
        iassert(fs.startTop == &scrVmPub.stack[0]);
        iassert(!thread_count);

        // The newest thread runs first. waittillframeend puts its thread at the end of the list.
        stackId = FindFirstSibling(timeId);
        if (!stackId)
            break;

        startLocalId = GetVariableKeyObject(bankBegin, stackId);
        iassert(startLocalId);
        iassert(GetValueType(bankBegin, stackId) == VAR_STACK);
        stackValue = GetVariableValueAddress(timeId, stackId)->u.stackValue;
        RemoveObjectVariable(timeId, startLocalId);
        VM_UnarchiveStack(startLocalId, stackValue);

        if (scrVarDev.bScriptProfile)
        {
            scrVmDebugPub.builtInTime = 0;
            time = __rdtsc();
            pos = fs.pos;

            v2 = VM_ExecuteInternal();
            RemoveRefToObject(v2);
            RemoveRefToValue(scrVmPub.stack[1].type, scrVmPub.stack[1].u);
            Scr_AddProfileTime(pos, __rdtsc() - time, scrVmDebugPub.builtInTime);
        }
        else
        {

            v1 = VM_ExecuteInternal();
            RemoveRefToObject(v1);
            RemoveRefToValue(scrVmPub.stack[1].type, scrVmPub.stack[1].u);
        }
    }
    RemoveRefToObject(timeId);
    ClearVariableValue(VARIABLELIST_CHILD_BEGIN, scrVarPub.tempVariable);
    scrVmPub.top = scrVmPub.stack;
}

__declspec(noinline) void __cdecl VM_UnarchiveStack(uint32_t startLocalId, VariableStackBuffer* stackValue)
{
    VariableValue* top;
    char* buf;
    uint32_t localId;
    int function_count;
    int size;

    iassert(!scrVmPub.function_count);
    iassert(stackValue->pos);
    iassert(fs.startTop == &scrVmPub.stack[0]);

    scrVmPub.function_frame->fs.pos = stackValue->pos;
    ++scrVmPub.function_count;
    ++scrVmPub.function_frame;
    size = stackValue->size;
    buf = stackValue->buf;
    top = scrVmPub.stack;

    while (size)
    {
        ++top;
        --size;
        top->type = (Vartype_t)*(unsigned char*)buf;
        buf += 1;

        if (top->type == VAR_CODEPOS)
        {
            iassert(scrVmPub.function_count < 32  );

            scrVmPub.function_frame->fs.pos = *(const char**)buf;
            ++scrVmPub.function_count;
            ++scrVmPub.function_frame;
        }
        else
        {
            memcpy(&top->u, buf, sizeof(VariableUnion));
        }

        buf += sizeof(VariableUnion);
    }
    fs.pos = stackValue->pos;
    fs.top = top;
    localId = stackValue->localId;
    fs.localId = localId;
    Scr_ClearWaitTime(startLocalId);

    iassert(scrVmPub.function_count < 32  );

    function_count = scrVmPub.function_count;

    while (1)
    {
        scrVmPub.function_frame_start[function_count--].fs.localId = localId;

        if (!function_count)
            break;

        localId = GetParentLocalId(localId);
    }

    while (++function_count != scrVmPub.function_count)
    {

        scrVmPub.function_frame_start[function_count].fs.localVarCount = Scr_AddLocalVars(scrVmPub.function_frame_start[function_count].fs.localId);
    }

    fs.localVarCount = Scr_AddLocalVars(fs.localId);

    if (stackValue->time != LOBYTE(scrVarPub.time))
        Scr_ResetTimeout();

    SCR_DEV_COUNT(--scrVarDev.numScriptThreads);
    MT_Free((byte*)stackValue, stackValue->bufLen);

    iassert(scrVmPub.stack[0].type == VAR_CODEPOS);
}

static int __cdecl Scr_AddLocalVars(uint32_t localId)
{
    int localVarCount;
    uint32_t fieldIndex;

    localVarCount = 0;
    const uint32_t bankBegin = Scr_GetChildBankBegin(localId);
    for (fieldIndex = FindLastSibling(localId); fieldIndex; fieldIndex = FindPrevSibling(bankBegin, fieldIndex))
    {
        ++scrVmPub.localVars;
        *scrVmPub.localVars = Scr_GetVarId(bankBegin, fieldIndex);
        ++localVarCount;
    }
    return localVarCount;
}

int32_t Scr_GetEntityArray(
    uint32_t arrayId,
    uint32_t maxCount,
    uint32_t *entities,
    uint32_t *count,
    uint32_t *badIndex,
    uint32_t *badType)
{
    *count = 0;
    const uint32_t bankBegin = Scr_GetChildBankBegin(arrayId);
    for (uint32_t id = FindFirstSibling(arrayId); id; id = FindNextSibling(bankBegin, id))
    {
        if (GetValueType(bankBegin, id) != VAR_POINTER || *count >= maxCount)
        {
            *badIndex = *count;
            *badType = GetValueType(bankBegin, id);
            return false;
        }
        const uint32_t objectId = FindObject(arrayId, id);
        const uint32_t type = GetObjectType(objectId);
        if (type != VAR_DEAD_ENTITY)
        {
            if (type != VAR_ENTITY)
            {
                *badIndex = *count;
                *badType = GetValueType(bankBegin, id);
                return false;
            }
            entities[*count] = objectId;
            ++*count;
        }
    }
    return true;
}

int32_t Scr_GetObjectArray(uint32_t arrayId, uint32_t maxCount, uint32_t *objects, uint32_t *badIndex, uint32_t *badType)
{
    uint32_t count = 0;
    const uint32_t bankBegin = Scr_GetChildBankBegin(arrayId);
    for (uint32_t id = FindFirstSibling(arrayId); id; id = FindNextSibling(bankBegin, id))
    {
        if (GetValueType(bankBegin, id) != VAR_POINTER || count >= maxCount)
        {
            *badIndex = count;
            *badType = GetValueType(bankBegin, id);
            return false;
        }
        objects[count] = FindObject(arrayId, id);
        ++count;
    }
    return true;
}

int32_t Scr_GetObjectOrigin(uint32_t objectId, float *origin)
{
    VariableValue *top = scrVmPub.top;
    VariableValue value = Scr_FindVariableField(objectId, scrCompilePub.canonicalOrigin);

    scrVmPub.top = top;
    if (value.type == VAR_VECTOR)
    {
        Vec3Copy(value.u.vectorValue, origin);
        RemoveRefToValue(value.type, value.u);
        return true;
    }
    RemoveRefToValue(value.type, value.u);
    return false;
}

// jb_mp_s: 0x10234C20
void __cdecl Scr_ResetTimeout()
{
    scrVmGlob.starttime = Sys_Milliseconds();
}

int __cdecl Scr_IsStackClear()
{
    return scrVmPub.top == scrVmPub.stack;
}

void __cdecl Scr_StackClear()
{
    scrVmPub.top = scrVmPub.stack;
}

void __cdecl Scr_DoProfile(float minTime)
{
#if 0
    scrVarDev.bScriptProfile = 1;
    scrVarDev.scriptProfileMinTime = minTime;
#endif
}

void __cdecl Scr_DoProfileBuiltin(float minTime)
{
#if 0
    scrVarDev.bScriptProfileBuiltin = 1;
    scrVarDev.scriptProfileBuiltinMinTime = minTime;
#endif
}

#pragma warning(pop)
