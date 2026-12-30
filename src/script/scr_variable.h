#pragma once
#include "scr_stringlist.h"

#undef GetObject

enum Vartype_t : __int32
{
    VAR_UNDEFINED = 0x0,
    VAR_BEGIN_REF = 0x1,
    VAR_POINTER = 0x1,
    VAR_STRING = 0x2,
    VAR_ISTRING = 0x3,
    VAR_VECTOR = 0x4,
    VAR_END_REF = 0x5,
    VAR_FLOAT = 0x5,
    VAR_INTEGER = 0x6,
    VAR_CODEPOS = 0x7,
    VAR_PRECODEPOS = 0x8,
    VAR_FUNCTION = 0x9,
    VAR_STACK = 0xA,
    VAR_ANIMATION = 0xB,
    VAR_DEVELOPER_CODEPOS = 0xC,
    VAR_INCLUDE_CODEPOS = 0xD,

    VAR_THREAD = 0xE,
    VAR_NOTIFY_THREAD = 0xF,
    VAR_TIME_THREAD = 0x10,
    VAR_CHILD_THREAD = 0x11,
    VAR_OBJECT = 0x12,
    VAR_DEAD_ENTITY = 0x13,
    VAR_ENTITY = 0x14,
    VAR_ARRAY = 0x15,
    VAR_DEAD_THREAD = 0x16,
    VAR_COUNT = 0x17,
    VAR_THREAD_LIST = 0x18,
    VAR_ENDON_LIST = 0x19,
};

enum var_stat_t
{
	VAR_STAT_FREE = 0x0,
	VAR_STAT_MOVABLE = 0x20,
	VAR_STAT_HEAD = 0x40,
	VAR_STAT_EXTERNAL = 0x60,
	VAR_STAT_MASK = 0x60,
};

#define VAR_STAT_FREE 0
#define VAR_STAT_MOVABLE 0x20
#define VAR_STAT_MASK 0x60
#define VAR_STAT_EXTERNAL 0x60

#define VAR_MASK 0x1F

#define FIRST_DEAD_OBJECT VAR_DEAD_THREAD

enum scr_classnum_t
{
    CLASS_NUM_ENTITY      = 0x0,
    CLASS_NUM_HUDELEM     = 0x1,
    CLASS_NUM_PATHNODE    = 0x2,
    CLASS_NUM_VEHICLENODE = 0x3,
    CLASS_NUM_COUNT       = 0x4,
};

#define VAR_NAME_BITS 8
#define VAR_NAME_LOW_MASK 0x00FFFFFF

#define MAX_ARRAYINDEX 0x800000

// jb_mp_s: variableList at 0x11754E00: 0x6000 entries for objects, then 0xFFFE for their fields.
// One list of fields for all objects (the base had four).
#define VARIABLELIST_PARENT_BEGIN 1
#define VARIABLELIST_PARENT_SIZE 0x5FFE
#define VARIABLELIST_PARENT_LIST_COUNT 1
#define VARIABLELIST_CHILD_BEGIN (VARIABLELIST_PARENT_SIZE + 2)
#define VARIABLELIST_CHILD_SIZE 0xFFFE
#define VARIABLELIST_CHILD_BANK_STRIDE (VARIABLELIST_CHILD_SIZE + 1)
#define VARIABLELIST_CHILD_HASH_SIZE (VARIABLELIST_CHILD_SIZE - 1)
#define VARIABLELIST_SIZE (VARIABLELIST_CHILD_BEGIN + VARIABLELIST_PARENT_LIST_COUNT * VARIABLELIST_CHILD_BANK_STRIDE - 1)

#define VAR_NAME_HIGH_MASK 0xFFFFFF00

#define OBJECT_KEY_END (SL_MAX_STRING_INDEX + VARIABLELIST_PARENT_SIZE)

inline uint32_t Scr_GetChildBankOffset(uint32_t parentId)
{
    return (parentId % VARIABLELIST_PARENT_LIST_COUNT) * VARIABLELIST_CHILD_BANK_STRIDE;
}

inline uint32_t Scr_GetChildBankBegin(uint32_t parentId)
{
    return Scr_GetChildBankOffset(parentId) + VARIABLELIST_CHILD_BEGIN;
}

inline uint32_t Scr_GetChildBankIndex(uint32_t bankBegin)
{
    return (bankBegin - VARIABLELIST_CHILD_BEGIN) / VARIABLELIST_CHILD_BANK_STRIDE;
}

// jb_mp_s: FindVariableIndexInternal 0x1022FFF0 and its callers
inline uint32_t Scr_GetVariableHash(uint32_t parentId, uint32_t name)
{
    return (parentId + name) % VARIABLELIST_CHILD_HASH_SIZE + 1;
}

#define FIRST_OBJECT VAR_THREAD
#define FIRST_CLEARABLE_OBJECT VAR_OBJECT
#define FIRST_NONFIELD_OBJECT VAR_ARRAY
#define FIRST_DEAD_OBJECT VAR_DEAD_THREAD

struct VariableStackBuffer
{
    const char *pos;
    uint16_t size;
    uint16_t bufLen;
    uint16_t localId;
    uint8_t time;
    char buf[1];
};

union VariableUnion
{
    VariableUnion(float f)
    {
        floatValue = f;
    }
    VariableUnion(int i)
    {
        intValue = i;
    }
    VariableUnion(char *str)
    {
        codePosValue = str;
    }
    VariableUnion(const char *str)
    {
        codePosValue = str;
    }
    VariableUnion() = default;

    int intValue;
    float floatValue;
    uint32_t stringValue;
    const float *vectorValue;
    const char *codePosValue;
    uint32_t pointerValue;
    VariableStackBuffer *stackValue;
    uint32_t entityOffset;
};

#define SCR_STACK_VALUE_SIZE (1 + sizeof(VariableUnion))

struct VariableValue
{

    VariableUnion u;
    Vartype_t type;
};

union ObjectInfo_u
{
    uint16_t size;
    uint16_t entnum;
    uint16_t nextEntId;
    uint16_t self;
};
static_assert(sizeof(ObjectInfo_u) == 0x2);

struct ObjectInfo
{
    uint16_t refCount;
    ObjectInfo_u u;
};
static_assert(sizeof(ObjectInfo) == 0x4);

union Variable_u
{
    uint16_t prev;
    uint16_t prevSibling;
};
static_assert(sizeof(Variable_u) == 0x2);

struct Variable
{
    uint16_t id;
    Variable_u u;
};
static_assert(sizeof(Variable) == 0x4);

union VariableValueInternal_u
{
    operator int()
    {
        return u.intValue;
    }
    VariableValueInternal_u(int i)
    {
        u.intValue = i;
    }
    VariableValueInternal_u()
    {
        u.intValue = 0;
    }

    uint16_t next;
    VariableUnion u;
    ObjectInfo o;
};

union VariableValueInternal_w
{
    uint32_t status;
    uint32_t type;
    uint32_t name;
    uint32_t classnum;
    uint32_t notifyName;
    uint32_t waitTime;
    uint32_t parentLocalId;
};
static_assert(sizeof(VariableValueInternal_w) == 0x4);

union VariableValueInternal_v
{
    uint16_t next;
    uint16_t index;
};
static_assert(sizeof(VariableValueInternal_v) == 0x2);

struct VariableValueInternal
{
    Variable hash;
    VariableValueInternal_u u;
    VariableValueInternal_w w;
    VariableValueInternal_v v;
    uint16_t nextSibling;
};

#ifdef _WIN64

static_assert(sizeof(VariableValueInternal) == 0x18);
#endif

struct scrVarDebugPub_t
{
    const char* varUsage[VARIABLELIST_SIZE];
    uint16_t extRefCount[VARIABLELIST_PARENT_SIZE];
    uint16_t refCount[VARIABLELIST_PARENT_SIZE];
    int leakCount[VARIABLELIST_SIZE];
    bool dummy;

};

struct scrVarGlob_t
{
    VariableValueInternal variableList[VARIABLELIST_SIZE];
};

struct scr_entref_t
{
    uint16_t entnum;
    uint16_t classnum;
};
static_assert(sizeof(scr_entref_t) == 0x4);

struct scr_classStruct_t
{
    scr_classStruct_t(uint16_t _id, uint16_t _entArrayId, char _charID, const char* _name)
    {
        id = _id;
        entArrayId = _entArrayId;
        charId = _charID;
        name = _name;
    }
    uint16_t id;
    uint16_t entArrayId;
    char charId;

    const char *name;
};

struct VariableDebugInfo
{
    const char *pos;
    const char *fileName;
    const char *functionName;
    int varUsage;
};

void __cdecl Scr_Cleanup();
bool  IsObject(const VariableValueInternal* entryValue);
bool  IsObject(VariableValue* value);
void  Scr_InitVariables(void);
void  Scr_InitClassMap(void);
uint32_t  Scr_GetNumScriptVars(void);

uint32_t  GetVariableKeyObject(uint32_t bankBegin, uint32_t id);
uint32_t  Scr_GetVarId(uint32_t bankBegin, uint32_t index);
void  ClearVariableValue(uint32_t bankBegin, uint32_t id);
Vartype_t GetValueType(uint32_t bankBegin, uint32_t id);
void  Scr_SetThreadNotifyName(uint32_t startLocalId, uint32_t stringValue);
unsigned short  Scr_GetThreadNotifyName(uint32_t startLocalId);
void  Scr_SetThreadWaitTime(uint32_t startLocalId, uint32_t waitTime);
void  Scr_ClearWaitTime(uint32_t startLocalId);
uint32_t  Scr_GetThreadWaitTime(uint32_t startLocalId);
uint32_t  GetParentLocalId(uint32_t threadId);
uint32_t  GetSafeParentLocalId(uint32_t threadId);
uint32_t  GetStartLocalId(uint32_t);
uint32_t  AllocValue(uint32_t bankBegin);
uint32_t  AllocObject(void);
uint32_t  Scr_AllocArray(void);
uint32_t  AllocThread(uint32_t self);
uint32_t  AllocFunction(uint32_t self, uint32_t parentLocalId);
uint32_t  Scr_GetSelf(uint32_t threadId);
void  AddRefToObject(uint32_t id);
void  RemoveRefToEmptyObject(uint32_t id);
int  Scr_GetRefCountToObject(uint32_t id);
float const*  Scr_AllocVector(float const* v);
void  AddRefToVector(float const* vectorValue);
void  RemoveRefToVector(float const* vectorValue);
void  AddRefToValue(int type, VariableUnion u);
void  RemoveRefToValue(int type, VariableUnion u);
inline void RemoveRefToValue(VariableValue *value)
{
    RemoveRefToValue(value->type, value->u);
}
void  RemoveRefToVariableValue(VariableValue *value);
bool  IsValidArrayIndex(uint32_t unsignedValue);
uint32_t  GetInternalVariableIndex(uint32_t unsignedValue);
uint32_t  FindArrayVariable(uint32_t parentId, int intValue);
void Scr_AddFirstArrayKey(uint32_t parentId);
void Scr_AddNextArrayKey(uint32_t parentId, const struct VariableValue *key);
uint32_t  FindVariable(uint32_t parentId, uint32_t unsignedValue);
uint32_t  FindObjectVariable(uint32_t parentId, uint32_t id);
struct VariableValue  Scr_GetArrayIndexValue(uint32_t name);
void  SetVariableValue(uint32_t parentId, uint32_t id, struct VariableValue* value);
void  SetNewVariableValue(uint32_t parentId, uint32_t id, struct VariableValue* value);
VariableValueInternal_u*  GetVariableValueAddress(uint32_t parentId, uint32_t id);
uint32_t Scr_EvalVariableObject(uint32_t parentId, uint32_t id);
uint32_t  GetArraySize(uint32_t id);
uint32_t  FindFirstSibling(uint32_t parentId);
uint32_t  FindNextSibling(uint32_t bankBegin, uint32_t id);
uint32_t  FindLastSibling(uint32_t parentId);
uint32_t  FindPrevSibling(uint32_t bankBegin, uint32_t index);
uint32_t  GetVariableName(uint32_t parentId, uint32_t id);
uint32_t GetObject(uint32_t parentId, uint32_t id);
uint32_t GetObjectInternal(uint32_t bankBegin, uint32_t id);
uint32_t GetArray(uint32_t parentId, uint32_t id);
uint32_t FindObject(uint32_t parentId, uint32_t id);
bool  IsFieldObject(uint32_t id);
int  Scr_IsThreadAlive(uint32_t);
bool  IsObjectFree(uint32_t id);
uint32_t GetObjectType(uint32_t id);
void  Scr_SetClassMap(uint32_t classnum);
int Scr_GetOffset(uint32_t classnum, const char* name);
uint32_t FindEntityId(uint32_t entnum, uint32_t classnum);
void  Scr_AddArrayKeys(uint32_t parentId);
scr_entref_t Scr_GetEntityIdRef(uint32_t entId);
uint32_t  Scr_FindField(char const* name, int* type);
void  Scr_AddFields(char const* path, char const* extension);
void  Scr_AllocGameVariable(void);

int  Scr_GetClassnumForCharId(char charId);

uint32_t  Scr_FindAllThreads(uint32_t selfId, uint32_t* threads, uint32_t localId);
uint32_t  Scr_FindAllEndons(uint32_t threadId, uint32_t* names);

void  Scr_DumpScriptVariables(bool spreadsheet,
    bool summary,
    bool total,
    bool functionSummary,
    bool lineSort,
    const char* fileName,
    const char* functionName,
    int minCount);

uint32_t  GetVariableIndexInternal(uint32_t parentId, uint32_t name);
void  ClearObject(uint32_t parentId);
void  Scr_RemoveThreadNotifyName(uint32_t startLocalId);

void  FreeValue(uint32_t bankBegin, uint32_t id);
uint32_t  GetArrayVariableIndex(uint32_t parentId, uint32_t unsignedValue);
uint32_t  Scr_GetVariableFieldIndex(uint32_t parentId, uint32_t name);
uint32_t  Scr_FindAllVariableField(uint32_t parentId, uint32_t* names);
uint32_t  GetArrayVariable(uint32_t parentId, uint32_t unsignedValue);
uint32_t  GetNewArrayVariable(uint32_t parentId, uint32_t unsignedValue);
uint32_t  GetNewArrayVariableReverse(uint32_t parentId, uint32_t unsignedValue);
uint32_t  GetVariable(uint32_t parentId, uint32_t unsignedValue);
uint32_t  GetNewVariable(uint32_t parentId, uint32_t unsignedValue);
uint32_t  GetObjectVariable(uint32_t parentId, uint32_t id);
uint32_t  GetNewObjectVariable(uint32_t parentId, uint32_t id);
uint32_t  GetNewObjectVariableReverse(uint32_t parentId, uint32_t id);
void  RemoveVariable(uint32_t parentId, uint32_t unsignedValue);
void  RemoveNextVariable(uint32_t parentId);
void  RemoveObjectVariable(uint32_t parentId, uint32_t id);
void  SafeRemoveVariable(uint32_t parentId, uint32_t unsignedValue);
void  RemoveVariableValue(uint32_t parentId, uint32_t index);
void  SetVariableEntityFieldValue(uint32_t entId, uint32_t fieldName, VariableValue* value);
void  SetVariableFieldValue(uint32_t bankBegin, uint32_t id, VariableValue* value);
void  SetVariableValueInternal(uint32_t bankBegin, uint32_t id, VariableValue *value);
VariableValue  Scr_EvalVariable(uint32_t parentId, uint32_t id);
void  Scr_EvalBoolComplement(VariableValue* value);
void  Scr_CastBool(VariableValue* value);
bool  Scr_CastString(VariableValue* value);
void  Scr_CastDebugString(VariableValue* value);
char  Scr_GetEntClassId(uint32_t id);
int  Scr_GetEntNum(uint32_t id);
void  Scr_ClearVector(VariableValue* value);
void  Scr_CastVector(VariableValue* value);
uint32_t Scr_EvalFieldObject(uint32_t tempVariable, VariableValue* value);
void  Scr_UnmatchingTypesError(VariableValue* value1, VariableValue* value2);

void  Scr_EvalOr(VariableValue* value1, VariableValue* value2);
void  Scr_EvalExOr(VariableValue* value1, VariableValue* value2);
void  Scr_EvalAnd(VariableValue* value1, VariableValue* value2);
void  Scr_EvalLess(VariableValue* value1, VariableValue* value2);
void  Scr_EvalGreaterEqual(VariableValue* value1, VariableValue* value2);
void  Scr_EvalGreater(VariableValue* value1, VariableValue* value2);
void  Scr_EvalLessEqual(VariableValue* value1, VariableValue* value2);
void  Scr_EvalShiftLeft(VariableValue* value1, VariableValue* value2);
void  Scr_EvalShiftRight(VariableValue* value1, VariableValue* value2);
void  Scr_EvalPlus(VariableValue* value1, VariableValue* value2);
void  Scr_EvalMinus(VariableValue* value1, VariableValue* value2);
void  Scr_EvalMultiply(VariableValue* value1, VariableValue* value2);
void  Scr_EvalDivide(VariableValue* value1, VariableValue* value2);
void  Scr_EvalMod(VariableValue* value1, VariableValue* value2);

void  Scr_FreeEntityNum(uint32_t entnum, uint32_t classnum);
void  Scr_FreeObjects(void);
void  Scr_AddClassField(uint32_t classnum, char* name, uint32_t offset);
uint32_t  Scr_GetEntityId(uint32_t entnum, uint32_t classnum);

void  Scr_FreeGameVariable();
void  Scr_MarkVariable(uint32_t id);
void  Scr_MarkGameVariable();

struct ThreadDebugInfo
{
    const char *pos[32];
    int posSize;
    float varUsage;
    float endonUsage;
};

void  Scr_DumpScriptThreads(void);
void  Scr_ShutdownVariables(void);
void  RemoveRefToObject(uint32_t id);
void __cdecl Scr_FreeExtArray(uint32_t id);
void  ClearVariableField(uint32_t parentId, uint32_t name, VariableValue* value);
VariableValue  Scr_EvalVariableField(uint32_t bankBegin, uint32_t id);
VariableValue  Scr_EvalVariableInternal(uint32_t bankBegin, uint32_t id);
void  Scr_EvalSizeValue(VariableValue* value);
void  Scr_EvalBoolNot(VariableValue* value);
void  Scr_EvalEquality(VariableValue* value1, VariableValue* value2);
void  Scr_EvalInequality(VariableValue* value1, VariableValue* value2);
void  Scr_EvalBinaryOperator(int op, VariableValue* value1, VariableValue* value2);
void  Scr_FreeEntityList(void);
void  Scr_RemoveClassMap(uint32_t classnum);
void  Scr_EvalArray(VariableValue* value, VariableValue* index);
uint32_t Scr_EvalArrayRef(uint32_t bankBegin, uint32_t id);
void  ClearArray(uint32_t bankBegin, uint32_t id, VariableValue* value);

void  Scr_StopThread(uint32_t threadId);
void  Scr_KillEndonThread(uint32_t threadId);
VariableValue Scr_FindVariableField(uint32_t parentId, uint32_t name);
void  Scr_KillThread(uint32_t parentId);

unsigned short  AllocVariable(void);
float*  Scr_AllocVector(void);
float  Scr_GetEntryUsage(uint32_t type, VariableUnion u);
float  Scr_GetEntryUsage(VariableValueInternal* entryValue);

void  RemoveArrayVariable(uint32_t parentId, uint32_t unsignedValue);

void Scr_CopyEntityNum(int fromEntnum, int toEntnum, uint32_t classnum);

extern scr_classStruct_t g_classMap[CLASS_NUM_COUNT];
extern scrStringDebugGlob_t *scrStringDebugGlob;
extern scrMemTreePub_t scrMemTreePub;
extern scrVarGlob_t scrVarGlob;;
