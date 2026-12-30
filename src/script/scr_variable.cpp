#include <universal/q_shared.h>
#include "scr_host.h"
#include <win32/win_local.h>
#include "scr_main.h"
#include "scr_animtree.h"
#include "scr_variable.h"
#include "scr_stringlist.h"
#include "scr_memorytree.h"
#include "scr_vm.h"
#include "scr_compiler.h"

#include <qcommon/qcommon.h>
#include <Windows.h>
#include <universal/com_files.h>
#include "scr_parser.h"
#include <universal/q_parse.h>
#include <cstdint>
#include <universal/assertive.h>
#include <qcommon/threads.h>
#include <mutex>

static int VariableInfoFileNameCompare(const void *p_info1, const void *p_info2);

static int __cdecl VariableInfoFileLineCompare(const void *p_info1, const void *p_info2);

static int VariableInfoCountCompare(const void *p_info1, const void *p_info2);

static int  ThreadInfoCompare(const void *p_info1, const void *p_info2);

static void Scr_InitVariableRange(uint32_t begin, uint32_t end, uint32_t first, uint32_t step);

static float  Scr_GetThreadUsage(const VariableStackBuffer* stackBuf, float* endonUsage);

static float  Scr_GetObjectUsage(uint32_t parentId);

static uint32_t  Scr_FindArrayIndex(uint32_t parentId, VariableValue* index);

static VariableValue  Scr_EvalVariableEntityField(uint32_t entId, uint32_t fieldName);

static void  Scr_ClearThread(uint32_t parentId);

static void  Scr_CheckLeaks(void);

static void  Scr_CastWeakerStringPair(VariableValue* value1, VariableValue* value2);

static void  Scr_CastWeakerPair(VariableValue* value1, VariableValue* value2);

static void  Scr_AddFieldsForFile(char const* filename);

static void  SafeRemoveArrayVariable(uint32_t parentId, uint32_t unsignedValue);

static void  MakeVariableExternal(uint32_t index, uint32_t parentId);

static uint32_t  GetNewVariableIndexReverseInternal(uint32_t parentId, uint32_t name);

static uint32_t  GetNewVariableIndexInternal2(uint32_t parentId, uint32_t name, uint32_t index);

static uint32_t  GetNewVariableIndexInternal(uint32_t parentId, uint32_t name);

static uint32_t  GetNewArrayVariableIndex(uint32_t parentId, uint32_t unsignedValue);

static void  FreeVariable(uint32_t id);

static void  FreeChildValue(uint32_t parentId, uint32_t id);

static uint32_t  FindVariableIndexInternal2(uint32_t bankBegin, uint32_t name, uint32_t index);

static uint32_t FindVariableIndexInternal(uint32_t parentId, uint32_t name);

static uint32_t  FindArrayVariableIndex(uint32_t parentId, uint32_t unsignedValue);

static void  CopyArray(uint32_t parentId, uint32_t newParentId);

static void  ClearObjectInternal(uint32_t parentId);

static uint32_t  AllocEntity(uint32_t classnum, unsigned short entnum);

#undef GetObject
#undef FindObject

scrVarPub_t scrVarPub;
scrVarDev_t scrVarDev;
scrVarDebugPub_t* scrVarDebugPub;
scrVarDebugPub_t scrVarDebugPubBuf;
scrVarGlob_t scrVarGlob;

// jb_mp_s: 0x105571C8
scr_classStruct_t g_classMap[CLASS_NUM_COUNT] =
{
	{ 0, 0, 'e', "entity" },
	{ 0, 0, 'h', "hudelem" },
	{ 0, 0, 'p', "pathnode" },
	{ 0, 0, 'v', "vehiclenode" },
};

static VariableValueInternal *Scr_GetChildEntry(uint32_t bankOffset, uint32_t index)
{
	return &scrVarGlob.variableList[VARIABLELIST_CHILD_BEGIN + bankOffset + index];
}

static uint32_t Scr_GetChildIdAt(uint32_t bankOffset, uint32_t index)
{
	return Scr_GetChildEntry(bankOffset, index)->hash.id;
}

static uint32_t FindChildIndex(uint32_t parentId, uint32_t name);
static void MaxScriptVarTerminalError();

static int  VariableInfoFunctionCompare(void *p_info1, void *p_info2)
{
	const VariableDebugInfo *info1 = (const VariableDebugInfo *)p_info1;
	const VariableDebugInfo *info2 = (const VariableDebugInfo *)p_info2;
	int fileNameCompare;

	fileNameCompare = VariableInfoFileNameCompare(p_info1, p_info2);
	if (fileNameCompare)
		return fileNameCompare;
	if (!info1->functionName)
		return 1;
	if (info2->functionName)
		return I_stricmp(info1->functionName, info2->functionName);
	return -1;
}

static int VariableInfoPosCompare(const void *arg1, const void *arg2)
{

	const char *pos1 = ((const VariableDebugInfo *)arg1)->pos;
	const char *pos2 = ((const VariableDebugInfo *)arg2)->pos;
	return pos1 < pos2 ? -1 : pos1 > pos2;
}

bool IsObject(const VariableValueInternal* entryValue)
{
	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);

	return (entryValue->w.type & VAR_MASK) >= VAR_THREAD;
}

bool IsObject(VariableValue* value)
{
	return value->type >= VAR_THREAD;
}

void Scr_InitVariables()
{
	if (!scrVarDebugPub)
		scrVarDebugPub = &scrVarDebugPubBuf;

	memset(scrVarDebugPub->leakCount, 0, sizeof(scrVarDebugPub->leakCount));

	SCR_DEV_COUNT(scrVarDev.totalObjectRefCount = 0);
	SCR_DEV_COUNT(scrVarDev.totalVectorRefCount = 0);

	if (scrVarDebugPub)
		memset(scrVarDebugPub->extRefCount, 0, sizeof(scrVarDebugPub->extRefCount));

	SCR_DEV_COUNT(scrVarDev.numScriptValues = 0);
	SCR_DEV_COUNT(scrVarDev.numScriptObjects = 0);

	if (scrVarDebugPub)
		memset(scrVarDebugPub->varUsage, 0, sizeof(scrVarDebugPub->varUsage));

	for (uint32_t list = 0; list < VARIABLELIST_PARENT_LIST_COUNT; ++list)
	{
		const uint32_t bankBegin = Scr_GetChildBankBegin(list);
		scrVarPub.numChildVariables[list] = 0;
		Scr_InitVariableRange(VARIABLELIST_PARENT_BEGIN, VARIABLELIST_PARENT_BEGIN + VARIABLELIST_PARENT_SIZE, list, VARIABLELIST_PARENT_LIST_COUNT);
		Scr_InitVariableRange(bankBegin, bankBegin + VARIABLELIST_CHILD_SIZE, 0, 1);
	}
}

static void Scr_InitVariableRange(uint32_t begin, uint32_t end, uint32_t first, uint32_t step)
{
	VariableValueInternal *value;
	uint32_t index;

	for (index = begin + first + step; index < end; index += step)
	{
		value = &scrVarGlob.variableList[index];
		value->w.status = 0;
		value->hash.id = (uint16_t)(index - begin);
		value->v.next = (uint16_t)(index - begin);
		value->u.next = (uint16_t)(index + step - begin);
		value->hash.u.prev = (uint16_t)(index - step - begin);
	}

	const uint32_t last = index - step;

	VariableValueInternal *head = &scrVarGlob.variableList[begin + first];
	head->u.next = (uint16_t)(first + step);
	head->hash.id = (uint16_t)first;
	head->v.next = (uint16_t)first;
	head->w.status = 0;
	scrVarGlob.variableList[begin + first + step].hash.u.prev = (uint16_t)first;
	head->hash.u.prev = (uint16_t)(last - begin);
	scrVarGlob.variableList[last].u.next = (uint16_t)first;
}

void Scr_InitClassMap()
{
	for (int classnum = 0; classnum < CLASS_NUM_COUNT; ++classnum)
	{
		g_classMap[classnum].entArrayId = 0;
		g_classMap[classnum].id = 0;
	}
}

uint32_t Scr_GetNumScriptVars(void)
{
	return scrVarDev.numScriptObjects + scrVarDev.numScriptValues;
}

uint32_t  GetVariableKeyObject(uint32_t bankBegin, uint32_t id)
{
	iassert(!IsObject(&scrVarGlob.variableList[bankBegin + id]));

	return (scrVarGlob.variableList[bankBegin + id].w.status >> VAR_NAME_BITS) - SL_MAX_STRING_INDEX;
}

uint32_t  Scr_GetVarId(uint32_t bankBegin, uint32_t index)
{
	return scrVarGlob.variableList[bankBegin + index].hash.id;
}

void  Scr_SetThreadNotifyName(uint32_t startLocalId, uint32_t stringValue)
{
	VariableValueInternal* entryValue;

	entryValue = &scrVarGlob.variableList[startLocalId + VARIABLELIST_PARENT_BEGIN];

	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(((entryValue->w.type & VAR_MASK) == VAR_THREAD));

	entryValue->w.status &= 0xFFFFFFE0;
	entryValue->w.status = (unsigned char)entryValue->w.status;
	entryValue->w.type |= VAR_NOTIFY_THREAD;
	entryValue->w.notifyName |= stringValue << VAR_NAME_BITS;
}

unsigned short  Scr_GetThreadNotifyName(uint32_t startLocalId)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + startLocalId].w.type & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + startLocalId].w.type & VAR_MASK) == VAR_NOTIFY_THREAD);

	return scrVarGlob.variableList[startLocalId + VARIABLELIST_PARENT_BEGIN].w.notifyName >> VAR_NAME_BITS;
}

void  Scr_SetThreadWaitTime(uint32_t startLocalId, uint32_t waitTime)
{
	VariableValueInternal* entryValue;

	entryValue = &scrVarGlob.variableList[startLocalId + VARIABLELIST_PARENT_BEGIN];
	iassert(((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL));
	iassert(((entryValue->w.type & VAR_MASK) == VAR_THREAD) || !Scr_GetThreadNotifyName(startLocalId));

	entryValue->w.status &= 0xFFFFFFE0;
	entryValue->w.status = (unsigned char)entryValue->w.status;
	entryValue->w.status |= VAR_TIME_THREAD;

	scrVarGlob.variableList[startLocalId + VARIABLELIST_PARENT_BEGIN].w.waitTime |= waitTime << VAR_NAME_BITS;
}

__declspec(noinline) void  Scr_ClearWaitTime(uint32_t startLocalId)
{
	VariableValueInternal* entryValue;

	entryValue = &scrVarGlob.variableList[startLocalId + VARIABLELIST_PARENT_BEGIN];
	iassert(((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL));
	iassert((entryValue->w.type & VAR_MASK) == VAR_TIME_THREAD);

	entryValue->w.status &= 0xFFFFFFE0;
	entryValue->w.status |= VAR_THREAD;
}

uint32_t  Scr_GetThreadWaitTime(uint32_t startLocalId)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + startLocalId].w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + startLocalId].w.type & VAR_MASK) == VAR_TIME_THREAD);

	return scrVarGlob.variableList[startLocalId + VARIABLELIST_PARENT_BEGIN].w.waitTime >> VAR_NAME_BITS;
}

uint32_t  GetParentLocalId(uint32_t threadId)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.type & VAR_MASK) == VAR_CHILD_THREAD);

	return scrVarGlob.variableList[threadId + VARIABLELIST_PARENT_BEGIN].w.parentLocalId >> VAR_NAME_BITS;
}

uint32_t  GetSafeParentLocalId(uint32_t threadId)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.type & VAR_MASK) >= VAR_THREAD
		&& (scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.type & VAR_MASK) <= VAR_CHILD_THREAD);

	const uint32_t parentLocalId = scrVarGlob.variableList[threadId + VARIABLELIST_PARENT_BEGIN].w.parentLocalId;

	return (parentLocalId & VAR_MASK) == VAR_CHILD_THREAD ? parentLocalId >> VAR_NAME_BITS : 0;
}

uint32_t  GetStartLocalId(uint32_t threadId)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.type & VAR_MASK) >= VAR_THREAD
		&& (scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.type & VAR_MASK) <= VAR_CHILD_THREAD);

	while ((scrVarGlob.variableList[threadId + VARIABLELIST_PARENT_BEGIN].w.type & VAR_MASK) == VAR_CHILD_THREAD)
		threadId = scrVarGlob.variableList[threadId + VARIABLELIST_PARENT_BEGIN].w.parentLocalId >> VAR_NAME_BITS;

	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.type & VAR_MASK) >= VAR_THREAD
		&& (scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.type & VAR_MASK) <= VAR_TIME_THREAD);

	return threadId;
}

uint32_t  AllocValue(uint32_t bankBegin)
{
	VariableValueInternal *entry;
	VariableValueInternal *entryValue;
	uint16_t index;
	uint32_t newIndex;
	uint16_t next;

	index = scrVarGlob.variableList[bankBegin].u.next;
	if (!index)
		MaxScriptVarTerminalError();

	entry = &scrVarGlob.variableList[bankBegin + index];
	entryValue = &scrVarGlob.variableList[bankBegin + entry->hash.id];
	iassert((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_FREE);

	next = entryValue->u.next;
	if (entry != entryValue && (entry->w.status & VAR_STAT_MASK) == VAR_STAT_FREE)
	{
		newIndex = entry->v.next;
		iassert(newIndex != index);
		scrVarGlob.variableList[bankBegin + newIndex].hash.id = entry->hash.id;
		entry->hash.id = (uint16_t)index;
		entryValue->v.next = (uint16_t)newIndex;
		entryValue->u.next = entry->u.next;
		entryValue = &scrVarGlob.variableList[bankBegin + index];
	}
	scrVarGlob.variableList[bankBegin].u.next = (uint16_t)next;
	scrVarGlob.variableList[bankBegin + next].hash.u.prev = 0;
	entryValue->v.next = (uint16_t)index;
	entryValue->nextSibling = 0;
	entry->hash.u.prev = 0;

	iassert(entry->hash.id > 0 && entry->hash.id < VARIABLELIST_CHILD_SIZE);

	SCR_DEV_COUNT(++scrVarDev.totalObjectRefCount);

	if (scrVarDebugPub)
	{
		iassert(!scrVarDebugPub->leakCount[bankBegin + entry->hash.id]);
		++scrVarDebugPub->leakCount[bankBegin + entry->hash.id];
	}
	SCR_DEV_COUNT(++scrVarDev.numScriptValues);

	iassert(scrVarDev.varUsagePos);

	if (scrVarDebugPub)
	{
		iassert(!scrVarDebugPub->varUsage[bankBegin + entry->hash.id]);
		scrVarDebugPub->varUsage[bankBegin + entry->hash.id] = scrVarDev.varUsagePos;
	}
	entryValue->w.status = VAR_STAT_EXTERNAL;
	++scrVarPub.numChildVariables[Scr_GetChildBankIndex(bankBegin)];

	return entry->hash.id;
}

uint32_t  AllocObject(void)
{
	VariableValueInternal* entryValue;
	uint32_t id;

	id = AllocVariable();
	entryValue = &scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN];
	entryValue->w.status = VAR_STAT_EXTERNAL;

	iassert(!(entryValue->w.type & VAR_MASK));

	entryValue->w.status |= VAR_OBJECT;
	entryValue->u.next = 0;
	return id;
}

uint32_t  Scr_AllocArray(void)
{
	VariableValueInternal* entryValue;
	uint32_t id;

	const char* varUsagePos = scrVarDev.varUsagePos;
	if (!scrVarDev.varUsagePos)
		SCR_SET_VAR_USAGE_POS("<script array variable>");
	id = AllocVariable();
	entryValue = &scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN];
	entryValue->w.status = VAR_STAT_EXTERNAL;

	iassert(!(entryValue->w.type & VAR_MASK));

	entryValue->w.type |= VAR_ARRAY;

	entryValue->u.next = 0;
	entryValue->u.o.u.size = 0;
	SCR_SET_VAR_USAGE_POS(varUsagePos);
	return id;
}

uint32_t  AllocThread(uint32_t self)
{
	VariableValueInternal* entryValue;
	uint32_t id;

	id = AllocVariable();

	entryValue = &scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN];
	entryValue->w.status = VAR_STAT_EXTERNAL;

	iassert(!(entryValue->w.type & VAR_MASK));
	entryValue->w.status |= VAR_THREAD;

	entryValue->u.next = 0;
	entryValue->u.o.u.self = self;

	return id;
}

uint32_t  AllocFunction(uint32_t self, uint32_t parentLocalId)
{
	VariableValueInternal* entryValue;
	uint32_t id;

	id = AllocVariable();
	entryValue = &scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN];
	entryValue->w.status = VAR_STAT_EXTERNAL;

	iassert(!(entryValue->w.type & VAR_MASK));

	entryValue->w.status |= VAR_CHILD_THREAD;

	iassert(!(entryValue->w.parentLocalId & VAR_NAME_HIGH_MASK));

	entryValue->w.status |= parentLocalId << 8;
	entryValue->u.next = 0;
	entryValue->u.o.u.self = self;

	return id;
}

uint32_t  Scr_GetSelf(uint32_t threadId)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.type & VAR_MASK) >= VAR_THREAD) &&
		((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + threadId].w.type & VAR_MASK) <= VAR_CHILD_THREAD));

	return scrVarGlob.variableList[threadId + VARIABLELIST_PARENT_BEGIN].u.o.u.self;
}

void  AddRefToObject(uint32_t id)
{
	iassert(id >= 1 && id < VARIABLELIST_PARENT_SIZE);

	SCR_DEV_COUNT(++scrVarDev.totalObjectRefCount);

	if (scrVarDebugPub)
	{
		iassert(scrVarDebugPub->leakCount[VARIABLELIST_PARENT_BEGIN + id]);
		++scrVarDebugPub->leakCount[id + VARIABLELIST_PARENT_BEGIN];
	}
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + id].w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(IsObject(&scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + id]));

	++scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + id].u.o.refCount;
	iassert(scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + id].u.o.refCount);
}

void  RemoveRefToEmptyObject(uint32_t id)
{
	VariableValueInternal* entryValue;

	entryValue = &scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN];
	iassert(((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL));
	iassert(IsObject(entryValue));
	iassert(!entryValue->nextSibling);

	if (entryValue->u.next)
	{
		iassert(id >= 1 && id < VARIABLELIST_PARENT_SIZE);
		SCR_DEV_COUNT(--scrVarDev.totalObjectRefCount);
		if (scrVarDebugPub)
		{
			iassert(scrVarDebugPub->leakCount[VARIABLELIST_PARENT_BEGIN + id]);
			--scrVarDebugPub->leakCount[id + VARIABLELIST_PARENT_BEGIN];
		}
		--entryValue->u.next;
	}
	else
	{
		FreeVariable(id);
	}
}

int  Scr_GetRefCountToObject(uint32_t id)
{
	VariableValueInternal* entryValue;

	entryValue = &scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN];

	iassert(((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL));
	iassert(IsObject(entryValue));
	return entryValue->u.o.refCount;
}

float const* Scr_AllocVector(float const* v)
{
	float* result;

	result = Scr_AllocVector();

	result[0] = v[0];
	result[1] = v[1];
	result[2] = v[2];

	return result;
}

void  AddRefToVector(float const* vectorValue)
{
	if (!*((_BYTE*)vectorValue - 1))
	{
		SCR_DEV_COUNT(InterlockedIncrement(&scrVarDev.totalVectorRefCount));
		if (scrStringDebugGlob)
		{
			iassert(scrStringDebugGlob->refCount[((char*)vectorValue - 4 - scrMemTreePub.mt_buffer) / MT_NODE_SIZE] >= 0);
			InterlockedIncrement(&scrStringDebugGlob->refCount[((char*)(vectorValue - 1) - scrMemTreePub.mt_buffer) / 12]);
		}
		((unsigned short*)vectorValue)[-2]++;
		iassert(((unsigned short*)vectorValue)[-2]);
	}
}

static __forceinline void RemoveRefToVectorInternal(float const* vectorValue)
{
	if (!*((_BYTE*)vectorValue - 1))
	{
		SCR_DEV_COUNT(InterlockedDecrement(&scrVarDev.totalVectorRefCount));
		if (scrStringDebugGlob)
		{
			iassert(scrStringDebugGlob->refCount[((char*)vectorValue - 4 - scrMemTreePub.mt_buffer) / MT_NODE_SIZE] >= 0);
			InterlockedDecrement(&scrStringDebugGlob->refCount[((char*)(vectorValue - 1) - scrMemTreePub.mt_buffer) / 12]);
		}
		if (*((_WORD*)vectorValue - 2))
			--*((_WORD*)vectorValue - 2);
		else
			MT_Free((_BYTE*)vectorValue - 4, 16);
	}
}

void  RemoveRefToVector(float const* vectorValue)
{
	RemoveRefToVectorInternal(vectorValue);
}

void  AddRefToValue(int type, VariableUnion u)
{
	const uint32_t value = type - VAR_BEGIN_REF;
	if (value < VAR_END_REF - VAR_BEGIN_REF)
	{
		if (!value)
		{
			AddRefToObject(u.pointerValue);
		}
		else if (value <= 2)
		{
			SL_AddRefToString(u.stringValue);
		}
		else
		{
			iassert(value == VAR_VECTOR - VAR_BEGIN_REF);
			AddRefToVector(u.vectorValue);
		}
	}
}

static __forceinline void RemoveRefToValueInternal(int type, VariableUnion u)
{
	const uint32_t value = type - VAR_BEGIN_REF;
	if (value < VAR_END_REF - VAR_BEGIN_REF)
	{
		if (!value)
		{
			RemoveRefToObject(u.pointerValue);
		}
		else if (value <= 2)
		{
			SL_RemoveRefToString(u.stringValue);
		}
		else
		{
			iassert(value == VAR_VECTOR - VAR_BEGIN_REF);
			RemoveRefToVectorInternal(u.vectorValue);
		}
	}
}

void  RemoveRefToValue(int type, VariableUnion u)
{
	const uint32_t value = type - VAR_BEGIN_REF;
	if (value < VAR_END_REF - VAR_BEGIN_REF)
	{
		if (!value)
		{
			RemoveRefToObject(u.pointerValue);
		}
		else if (value <= 2)
		{
			SL_RemoveRefToString(u.stringValue);
		}
		else
		{
			iassert(value == VAR_VECTOR - VAR_BEGIN_REF);
			RemoveRefToVector(u.vectorValue);
		}
	}
}

__declspec(noinline) void  RemoveRefToVariableValue(VariableValue *value)
{
	RemoveRefToValue(value->type, value->u);
}

bool  IsValidArrayIndex(uint32_t unsignedValue)
{
	return unsignedValue + (MAX_ARRAYINDEX - OBJECT_KEY_END) <= VAR_NAME_LOW_MASK - OBJECT_KEY_END;
}

uint32_t  GetInternalVariableIndex(uint32_t unsignedValue)
{
	iassert(IsValidArrayIndex(unsignedValue));

	return (unsignedValue + MAX_ARRAYINDEX) & VAR_NAME_LOW_MASK;
}

uint32_t  FindArrayVariable(uint32_t parentId, int intValue)
{
	return Scr_GetChildIdAt(Scr_GetChildBankOffset(parentId), FindChildIndex(parentId, GetInternalVariableIndex(intValue)));
}

uint32_t  FindVariable(uint32_t parentId, uint32_t unsignedValue)
{
	return Scr_GetChildIdAt(Scr_GetChildBankOffset(parentId), FindChildIndex(parentId, unsignedValue));
}

uint32_t  FindObjectVariable(uint32_t parentId, uint32_t id)
{
	return Scr_GetChildIdAt(Scr_GetChildBankOffset(parentId), FindChildIndex(parentId, id + SL_MAX_STRING_INDEX));
}

struct VariableValue  Scr_GetArrayIndexValue(uint32_t name)
{
	VariableValue value;

	iassert(name);

	if (name < SL_MAX_STRING_INDEX)
	{
		value.type = VAR_STRING;
		value.u.stringValue = (uint16_t)name;
	}
	else if (name < OBJECT_KEY_END)
	{
		value.type = VAR_POINTER;
		value.u.intValue = name - SL_MAX_STRING_INDEX;
	}
	else
	{
		value.type = VAR_INTEGER;
		value.u.intValue = name - MAX_ARRAYINDEX;
	}

	return value;
}

void  SetVariableValue(uint32_t parentId, uint32_t id, struct VariableValue* value)
{
	SetVariableValueInternal(Scr_GetChildBankBegin(parentId), id, value);
}

void  SetVariableValueInternal(uint32_t bankBegin, uint32_t id, VariableValue *value)
{
	VariableValueInternal* entryValue;

	iassert(id);
	iassert(!IsObject(value));
	iassert(value->type >= 0 && value->type < VAR_COUNT);
	iassert(value->type != VAR_STACK);

	entryValue = &scrVarGlob.variableList[bankBegin + id];
	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);

	iassert(!IsObject(entryValue));
	iassert((entryValue->w.type & VAR_MASK) != VAR_STACK);

	RemoveRefToValue(entryValue->w.status & 0x1F, entryValue->u.u);
	entryValue->w.status &= 0xFFFFFFE0;
	entryValue->w.status |= value->type;
	entryValue->u.u = value->u;
}

void  SetNewVariableValue(uint32_t parentId, uint32_t id, struct VariableValue* value)
{
	VariableValueInternal* entryValue;

	iassert(!IsObject(value));

	entryValue = &scrVarGlob.variableList[Scr_GetChildBankBegin(parentId) + id];

	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(!IsObject(entryValue));
	iassert(value->type >= 0 && value->type < VAR_COUNT);
	iassert((entryValue->w.type & VAR_MASK) == VAR_UNDEFINED);
	iassert((value->type != VAR_POINTER) || ((entryValue->w.type & VAR_MASK) < FIRST_DEAD_OBJECT));
	iassert(!(entryValue->w.type & VAR_MASK));

	entryValue->w.type |= value->type;
	entryValue->u.u = value->u;
}

VariableValueInternal_u* GetVariableValueAddress(uint32_t parentId, uint32_t id)
{
	VariableValueInternal* entryValue;
	iassert(id);
	entryValue = &scrVarGlob.variableList[Scr_GetChildBankBegin(parentId) + id];
	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert((entryValue->w.type & VAR_MASK) != VAR_UNDEFINED);
	iassert(!IsObject(entryValue));

	return &entryValue->u;
}

void  ClearVariableValue(uint32_t bankBegin, uint32_t id)
{
	VariableValueInternal* entryValue;

	iassert(id);

	entryValue = &scrVarGlob.variableList[bankBegin + id];
	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(!IsObject(entryValue));
	iassert((entryValue->w.type & VAR_MASK) != VAR_STACK);

	RemoveRefToValue(entryValue->w.status & 0x1F, entryValue->u.u);

	entryValue->w.status &= 0xFFFFFFE0;

	iassert((entryValue->w.type & VAR_MASK) == VAR_UNDEFINED);
}

uint32_t Scr_EvalVariableObject(uint32_t parentId, uint32_t id)
{
	VariableValueInternal* entryValue;
	uint32_t type;

	entryValue = &scrVarGlob.variableList[Scr_GetChildBankBegin(parentId) + id];

	iassert(((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE) || !id);

	type = entryValue->w.type & VAR_MASK;

	if (type == VAR_POINTER)
	{
		type = scrVarGlob.variableList[entryValue->u.u.pointerValue + VARIABLELIST_PARENT_BEGIN].w.type & VAR_MASK;
		if (type < VAR_ARRAY)
		{
			iassert(type >= FIRST_OBJECT);
			return entryValue->u.u.pointerValue;
		}
	}

	Scr_Error(va("%s is not a field object", var_typename[type]));
	return 0;
}

uint32_t  GetArraySize(uint32_t id)
{
	iassert(id);
	iassert((scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN].w.status & VAR_MASK) == VAR_ARRAY);

	return scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN].u.o.u.size;
}

uint32_t  FindFirstSibling(uint32_t parentId)
{
	iassert(parentId);
	iassert(IsObject(&scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN]));

	return scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN].nextSibling;
}

uint32_t  FindNextSibling(uint32_t bankBegin, uint32_t id)
{
	iassert(id);

	const VariableValueInternal *entryValue = &scrVarGlob.variableList[bankBegin + id];

	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(!IsObject(entryValue));

	const uint32_t nextSibling = entryValue->nextSibling;
	if (nextSibling)
		return scrVarGlob.variableList[bankBegin + nextSibling].hash.id;
	return 0;
}

uint32_t  FindLastSibling(uint32_t parentId)
{
	const VariableValueInternal *parentValue;
	const VariableValueInternal *parent;
	uint32_t lastId;
	uint32_t index;

	iassert(parentId);
	parentValue = &scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN];
	iassert(IsObject(parentValue));
	iassert(((parentValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL));

	parent = &scrVarGlob.variableList[parentValue->v.index + VARIABLELIST_PARENT_BEGIN];
	lastId = parent->hash.u.prev;
	if (!lastId)
		return 0;

	index = FindChildIndex(parentId, scrVarGlob.variableList[Scr_GetChildBankBegin(parentId) + lastId].w.name >> VAR_NAME_BITS);

	iassert(index);

	return index;
}

uint32_t  FindPrevSibling(uint32_t bankBegin, uint32_t index)
{
	return scrVarGlob.variableList[bankBegin + index].hash.u.prev;
}

uint32_t  GetVariableName(uint32_t parentId, uint32_t id)
{
	const VariableValueInternal *entryValue = &scrVarGlob.variableList[Scr_GetChildBankBegin(parentId) + id];
	iassert(!IsObject(entryValue));

	return entryValue->w.name >> VAR_NAME_BITS;
}

uint32_t GetObject(uint32_t parentId, uint32_t id)
{
	VariableValueInternal* entryValue;

	iassert(id);

	entryValue = &scrVarGlob.variableList[Scr_GetChildBankBegin(parentId) + id];

	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert((entryValue->w.type & VAR_MASK) == VAR_UNDEFINED || (entryValue->w.type & VAR_MASK) == VAR_POINTER);

	if ((entryValue->w.status & VAR_MASK) == VAR_UNDEFINED)
	{
		entryValue->w.status |= VAR_POINTER;
		entryValue->u.u.pointerValue = AllocObject();
	}

	iassert((entryValue->w.type & VAR_MASK) == VAR_POINTER);

	return entryValue->u.u.pointerValue;
}

uint32_t GetObjectInternal(uint32_t bankBegin, uint32_t id)
{
	VariableValueInternal* entryValue;

	iassert(id);

	entryValue = &scrVarGlob.variableList[bankBegin + id];

	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert((entryValue->w.type & VAR_MASK) == VAR_UNDEFINED || (entryValue->w.type & VAR_MASK) == VAR_POINTER);

	if ((entryValue->w.status & VAR_MASK) == VAR_UNDEFINED)
	{
		entryValue->w.status |= VAR_POINTER;
		entryValue->u.u.pointerValue = AllocObject();
	}

	iassert((entryValue->w.type & VAR_MASK) == VAR_POINTER);

	return entryValue->u.u.pointerValue;
}

uint32_t GetArray(uint32_t parentId, uint32_t id)
{
	VariableValueInternal* entryValue;

	iassert(id);

	entryValue = &scrVarGlob.variableList[Scr_GetChildBankBegin(parentId) + id];
	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert((entryValue->w.type & VAR_MASK) == VAR_UNDEFINED || (entryValue->w.type & VAR_MASK) == VAR_POINTER);

	if ((entryValue->w.type & VAR_MASK) == VAR_UNDEFINED)
	{
		entryValue->w.type |= VAR_POINTER;
		entryValue->u.u.pointerValue = Scr_AllocArray();
	}

	iassert((entryValue->w.type & VAR_MASK) == VAR_POINTER);

	return entryValue->u.u.pointerValue;
}

uint32_t FindObject(uint32_t parentId, uint32_t id)
{
	VariableValueInternal* entryValue;

	iassert(id);

	entryValue = &scrVarGlob.variableList[Scr_GetChildBankBegin(parentId) + id];

	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert((entryValue->w.type & VAR_MASK) == VAR_POINTER);

	return entryValue->u.u.pointerValue;
}

bool  IsFieldObject(uint32_t id)
{
	iassert(id);
	iassert(IsObject(&scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN]));

	return (scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN].w.status & VAR_MASK) < VAR_ARRAY;
}

int Scr_IsThreadAlive(uint32_t thread)
{
	VariableValueInternal* entryValue;

	iassert(scrVarPub.timeArrayId);

	entryValue = &scrVarGlob.variableList[thread + VARIABLELIST_PARENT_BEGIN];

	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(((entryValue->w.type & VAR_MASK) >= VAR_THREAD && (entryValue->w.type & VAR_MASK) <= VAR_CHILD_THREAD) || (entryValue->w.type & VAR_MASK) == VAR_DEAD_THREAD);

	return (entryValue->w.status & VAR_MASK) != VAR_DEAD_THREAD;
}

bool  IsObjectFree(uint32_t id)
{
	return (scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN].w.status & VAR_STAT_MASK) == 0;
}

Vartype_t GetValueType(uint32_t bankBegin, uint32_t id)
{
	iassert((scrVarGlob.variableList[bankBegin + id].w.status & VAR_STAT_MASK) != VAR_STAT_FREE);

	return (Vartype_t)(scrVarGlob.variableList[bankBegin + id].w.status & VAR_MASK);
}

uint32_t GetObjectType(uint32_t id)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + id].w.status & VAR_STAT_MASK) != VAR_STAT_FREE);

	return scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN].w.type & VAR_MASK;
}

// jb_mp_s: 0x10231C90
void  Scr_SetClassMap(uint32_t classnum)
{
	iassert(!g_classMap[classnum].entArrayId);
	iassert(!g_classMap[classnum].id);

	g_classMap[classnum].entArrayId = Scr_AllocArray();

	if (scrVarDebugPub)
		++scrVarDebugPub->extRefCount[g_classMap[classnum].entArrayId];

	g_classMap[classnum].id = Scr_AllocArray();

	if (scrVarDebugPub)
		++scrVarDebugPub->extRefCount[g_classMap[classnum].id];
}

// jb_mp_s: 0x10230A20
int Scr_GetOffset(uint32_t classnum, const char* name)
{
	uint32_t fieldId;

	const uint32_t classFieldsId = g_classMap[classnum].id;
	fieldId = FindVariable(classFieldsId, SL_ConvertFromString(name));

	if (fieldId)
	{
		return scrVarGlob.variableList[Scr_GetChildBankBegin(classFieldsId) + fieldId].u.u.entityOffset;
	}

	return -1;
}

// jb_mp_s: 0x10230CC0
uint32_t FindEntityId(uint32_t entnum, uint32_t classnum)
{
	uint32_t entArrayId;
	VariableValueInternal* entryValue;
	uint32_t id;

	iassert((unsigned)entnum < (1 << 16));

	entArrayId = g_classMap[classnum].entArrayId;

	iassert(entArrayId);

	id = FindArrayVariable(entArrayId, entnum);

	if (!id)
		return 0;

	entryValue = &scrVarGlob.variableList[Scr_GetChildBankBegin(entArrayId) + id];
	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert((entryValue->w.type & VAR_MASK) == VAR_POINTER);
	iassert(entryValue->u.u.pointerValue);

	return entryValue->u.u.pointerValue;
}

// jb_mp_s: 0x102327D0
void  Scr_AddArrayKeys(uint32_t parentId)
{
	iassert(parentId);
	iassert(GetObjectType(parentId) == VAR_ARRAY);

	Scr_MakeArray();

	// The first key is the one that was added last.
	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
	for (uint32_t id = FindFirstSibling(parentId); id; id = FindNextSibling(bankBegin, id))
	{
		const VariableValueInternal *entryValue = &scrVarGlob.variableList[bankBegin + id];
		iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE && (entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_EXTERNAL);
		iassert(!IsObject(entryValue));

		const VariableValue key = Scr_GetArrayIndexValue(entryValue->w.name >> VAR_NAME_BITS);

		if (key.type == VAR_STRING)
		{
			Scr_AddConstString(key.u.stringValue);
		}
		else
		{
			iassert(key.type == VAR_INTEGER);
			Scr_AddInt(key.u.intValue);
		}

		Scr_AddArray();
	}
}

static VariableValue Scr_GetArrayKeyOf(uint32_t bankBegin, uint32_t id)
{
	return Scr_GetArrayIndexValue(scrVarGlob.variableList[bankBegin + id].w.name >> VAR_NAME_BITS);
}

void Scr_AddFirstArrayKey(uint32_t parentId)
{
	const uint32_t index = FindLastSibling(parentId);
	if (index)
	{
		const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
		VariableValue key = Scr_GetArrayKeyOf(bankBegin, Scr_GetVarId(bankBegin, index));
		Scr_AddValue(&key);
	}
}

void Scr_AddNextArrayKey(uint32_t parentId, const VariableValue *key)
{
	uint32_t index;

	if (key->type == VAR_INTEGER && IsValidArrayIndex(key->u.intValue))
	{
		index = FindArrayVariableIndex(parentId, key->u.intValue);
	}
	else if (key->type == VAR_STRING)
	{
		index = FindVariableIndexInternal(parentId, key->u.stringValue);
	}
	else
	{
		Scr_ErrorInternal();
		index = 0;
	}

	if (!index)
		Scr_ErrorInternal();

	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
	const uint32_t prevIndex = FindPrevSibling(bankBegin, index);
	if (prevIndex)
	{
		VariableValue key = Scr_GetArrayKeyOf(bankBegin, Scr_GetVarId(bankBegin, prevIndex));
		Scr_AddValue(&key);
	}
}

scr_entref_t Scr_GetEntityIdRef(uint32_t entId)
{
	scr_entref_t entref;
	VariableValueInternal* entValue;

	entValue = &scrVarGlob.variableList[entId + 1];

	iassert((entValue->w.type & VAR_MASK) == VAR_ENTITY);
	iassert((entValue->w.name >> VAR_NAME_BITS) < CLASS_NUM_COUNT);

	entref.entnum = entValue->u.o.u.size;
	entref.classnum = entValue->w.status >> 8;
	return entref;
}

// jb_mp_s: 0x10230970
uint32_t  Scr_FindField(char const* name, int* type)
{
	iassert(scrVarPub.fieldBuffer);

	for (const char *pos = scrVarPub.fieldBuffer; *pos; )
	{
		const uint32_t len = (uint32_t)strlen(pos) + 1;
		const char *field = &pos[len];

		if (!I_stricmp(name, pos))
		{
			const uint32_t index = *(const uint16_t *)field;
			*type = field[2];
			return index;
		}

		pos = field + 3;
	}

	return 0;
}

void  Scr_AllocGameVariable(void)
{
	if (!scrVarPub.gameId)
	{
		iassert(!scrVarDev.varUsagePos);
		SCR_SET_VAR_USAGE_POS("<game variable>");
		scrVarPub.gameId = AllocValue(VARIABLELIST_CHILD_BEGIN);
		VariableValue tempValue;
		tempValue.type = VAR_POINTER;
		tempValue.u.intValue = Scr_AllocArray();
		SetVariableValueInternal(VARIABLELIST_CHILD_BEGIN, scrVarPub.gameId, &tempValue);
		SCR_SET_VAR_USAGE_POS(0);
	}
}

int  Scr_GetClassnumForCharId(char charId)
{
	int i;

	for (i = 0; i < CLASS_NUM_COUNT; ++i)
	{
		if (g_classMap[i].charId == charId)
			return i;
	}
	return -1;
}

uint32_t  Scr_FindAllThreads(uint32_t selfId, uint32_t* threads, uint32_t localId)
{
	VariableValueInternal_u Object{ 0 };
	uint32_t stackId;
	uint32_t timeId;
	uint32_t notifyListId;
	uint32_t threadId;
	VariableValueInternal* entryValue;
	int count;
	uint32_t id;

	count = 0;
	if (localId && selfId == Scr_GetSelf(localId))
	{
		if (threads)
			*threads = localId;
		count = 1;
	}

	for (id = 1; id < VARIABLELIST_SIZE - VARIABLELIST_CHILD_BEGIN; ++id)
	{
		entryValue = &scrVarGlob.variableList[id + VARIABLELIST_CHILD_BEGIN];
		if ((entryValue->w.status & VAR_STAT_MASK) != 0 && (entryValue->w.status & VAR_MASK) == VAR_STACK)
		{
			for (threadId = entryValue->u.u.stackValue->localId;
				threadId;
				threadId = GetSafeParentLocalId(threadId))
			{
				if (selfId == Scr_GetSelf(threadId))
				{
					if (threads)
						threads[count] = threadId;
					++count;
					break;
				}
			}
		}
	}
	notifyListId = scrVarPub.notifyArrayId ? FindObjectVariable(scrVarPub.notifyArrayId, selfId) : 0;
	if (notifyListId)
	{
		Object = FindObject(scrVarPub.notifyArrayId, notifyListId);
		for (notifyListId = FindFirstSibling(Object.u.stringValue);
			notifyListId;
			notifyListId = FindNextSibling(Scr_GetChildBankBegin(Object.u.stringValue), notifyListId))
		{
			timeId = FindObject(Object.u.stringValue, notifyListId);
			iassert(timeId);
			for (stackId = FindFirstSibling(timeId); stackId; stackId = FindNextSibling(Scr_GetChildBankBegin(timeId), stackId))
			{
				if (GetValueType(Scr_GetChildBankBegin(timeId), stackId) == VAR_STACK)
				{
					for (threadId = GetVariableValueAddress(timeId, stackId)->u.stackValue->localId;
						threadId;
						threadId = GetSafeParentLocalId(threadId))
					{
						if (selfId != Scr_GetSelf(threadId))
						{
							if (threads)
								threads[count] = threadId;
							++count;
							break;
						}
					}
				}
			}
		}
	}
	return count;
}

uint32_t  Scr_FindAllEndons(uint32_t threadId, uint32_t* names)
{
	uint32_t localId;
	VariableValueInternal_u selfNameId{ 0 };
	uint32_t name;
	VariableValueInternal* threadValue;
	uint32_t count;
	uint32_t id;
	uint32_t notifyListEntry;

	iassert(threadId);

	threadValue = &scrVarGlob.variableList[threadId + 1];

	iassert((threadValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert(((threadValue->w.type & VAR_MASK) >= VAR_THREAD) && ((threadValue->w.type & VAR_MASK) <= VAR_CHILD_THREAD));
	count = 0;
	for (localId = threadId; localId; localId = GetSafeParentLocalId(localId))
	{
		id = FindObjectVariable(scrVarPub.pauseArrayId, localId);
		if (id)
		{
			selfNameId = FindObject(scrVarPub.pauseArrayId, id);
			const uint32_t bankBegin = Scr_GetChildBankBegin(selfNameId.u.stringValue);
			for (notifyListEntry = FindFirstSibling(selfNameId.u.stringValue);
				notifyListEntry;
				notifyListEntry = FindNextSibling(bankBegin, notifyListEntry))
			{
				iassert((scrVarGlob.variableList[bankBegin + notifyListEntry].w.type & VAR_MASK) == VAR_POINTER);
				name = scrVarGlob.variableList[bankBegin + notifyListEntry].w.status >> 8;
				iassert((name - SL_MAX_STRING_INDEX) < (1 << 16));
				if (names)
					names[count] = Scr_GetThreadNotifyName(name - SL_MAX_STRING_INDEX);
				++count;
			}
		}
	}
	return count;
}

void  Scr_DumpScriptVariables(bool spreadsheet,
	bool summary,
	bool total,
	bool functionSummary,
	bool lineSort,
	const char* fileName,
	const char* functionName,
	int minCount)
{
	const char* pos;
	int(__cdecl * VariableInfoCompareCallBack)(const void*, const void*);
	uint32_t index;
	VariableDebugInfo* pInfo;
	VariableDebugInfo* pInfoa;
	VariableDebugInfo* pInfob;
	signed int num;
	int filteredCount;
	int i;
	int ia;
	VariableDebugInfo* infoArray;
	int count;

	if (scrVarDebugPub
		&& (Scr_IsDeveloper() || !spreadsheet && !fileName && !functionName && !lineSort && !functionSummary && !minCount))
	{
		infoArray = (VariableDebugInfo*)Z_TryVirtualAlloc(sizeof(VariableDebugInfo) * VARIABLELIST_SIZE, "Scr_DumpScriptVariables", 0);
		if (infoArray)
		{
			num = 0;
			for (index = 0; index < VARIABLELIST_SIZE; ++index)
			{
				pos = scrVarDebugPub->varUsage[index];
				if (pos)
				{
					pInfo = &infoArray[num];
					if (!fileName || Scr_PrevCodePosFileNameMatches((char*)pos, fileName))
					{
						if (functionName || functionSummary)
							pInfo->functionName = Scr_PrevCodePosFunctionName((char *)pos);
						else
							pInfo->functionName = 0;
						if (!functionName || pInfo->functionName && I_stristr(pInfo->functionName, functionName))
						{
							pInfo->pos = pos;
							pInfo->fileName = Scr_PrevCodePosFileName((char *)pos);
							pInfo->varUsage = 1;
							++num;
						}
					}
				}
			}
			if (total)
			{
				Com_Printf(CON_CHANNEL_DONT_FILTER, "num vars:          %d\n", num);
				Z_VirtualFree(infoArray);
			}
			else
			{
				if (summary)
				{
					VariableInfoCompareCallBack = (int(*)(const void *, const void *))VariableInfoFileNameCompare;
					qsort(infoArray, num, sizeof(VariableDebugInfo), (int(*)(const void *, const void *))VariableInfoFileNameCompare);
				}
				else if (functionSummary)
				{
					VariableInfoCompareCallBack = (int(*)(const void *, const void *))VariableInfoFunctionCompare;
					qsort(infoArray, num, sizeof(VariableDebugInfo), (int(*)(const void *, const void *))VariableInfoFunctionCompare);
				}
				else
				{
					VariableInfoCompareCallBack = VariableInfoPosCompare;
					qsort(infoArray, num, sizeof(VariableDebugInfo), VariableInfoPosCompare);
				}
				i = 0;
				while (i < num)
				{
					pInfoa = &infoArray[i];
					do
					{
						++pInfoa->varUsage;
						--infoArray[i++].varUsage;
					} while (i < num && !VariableInfoCompareCallBack(pInfoa, &infoArray[i]));
				}
				if (lineSort)
					qsort(infoArray, num, sizeof(VariableDebugInfo), (int(*)(const void *, const void *))VariableInfoFileLineCompare);
				else
					qsort(infoArray, num, sizeof(VariableDebugInfo), (int(*)(const void *, const void *))VariableInfoCountCompare);
				Com_Printf(CON_CHANNEL_PARSERSCRIPT, "********************************\n");
				if (spreadsheet)
				{
					if (summary)
					{
						Com_Printf(CON_CHANNEL_DONT_FILTER, "count\tfile\n");
					}
					else if (functionSummary)
					{
						Com_Printf(CON_CHANNEL_DONT_FILTER, "count\tfile\tfunction\n");
					}
					else
					{
						Com_Printf(CON_CHANNEL_DONT_FILTER, "count\tfile\tline\tsource\tcol\n");
					}
				}
				count = 0;
				filteredCount = 0;
				for (ia = 0; ia < num; ++ia)
				{
					pInfob = &infoArray[ia];
					if (pInfob->varUsage)
					{
						count += pInfob->varUsage;
						if (pInfob->varUsage >= minCount)
						{
							filteredCount += pInfob->varUsage;
							if (spreadsheet)
							{
								Com_Printf(CON_CHANNEL_DONT_FILTER, "%d\t", pInfob->varUsage);
								Scr_PrintPrevCodePosSpreadSheet(CON_CHANNEL_DONT_FILTER, (char *)pInfob->pos, summary, functionSummary);
							}
							else
							{
								if (summary)
									MyAssertHandler(".\\script\\scr_variable.cpp", 746, 0, "%s", "!summary");
								Com_Printf(CON_CHANNEL_DONT_FILTER, "count: %d\n", pInfob->varUsage);
								Scr_PrintPrevCodePos(CON_CHANNEL_DONT_FILTER, (char*)pInfob->pos, 0);
							}
						}
					}
				}
				if (num != count)
					MyAssertHandler(".\\script\\scr_variable.cpp", 753, 0, "%s", "num == count");
				Com_Printf(CON_CHANNEL_DONT_FILTER, "********************************\n");
				Com_Printf(CON_CHANNEL_DONT_FILTER, "num vars:          %d\n", filteredCount);
				Com_Printf(CON_CHANNEL_DONT_FILTER, "num unlisted vars: %d\n", Scr_GetNumScriptVars() - filteredCount);
				Com_Printf(CON_CHANNEL_DONT_FILTER, "********************************\n");
				Z_VirtualFree(infoArray);
			}
		}
		else
		{
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "Cannot dump script variables: out of memory\n");
		}
	}
}

uint32_t  GetVariableIndexInternal(uint32_t parentId, uint32_t name)
{
	uint32_t newIndex;

	iassert(parentId);
	iassert((scrVarGlob.variableList[parentId + 1].w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert(IsObject(&scrVarGlob.variableList[parentId + 1]));

	const uint32_t hash = Scr_GetVariableHash(parentId, name);

	newIndex = FindVariableIndexInternal2(Scr_GetChildBankBegin(parentId), name, hash);
	if (!newIndex)
		newIndex = GetNewVariableIndexInternal2(parentId, name, hash);

	return newIndex;
}

void ClearObject(uint32_t parentId)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) != VAR_ENTITY)
		&& !((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) >= FIRST_OBJECT
			&& (scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) < FIRST_CLEARABLE_OBJECT)
	);

	AddRefToObject(parentId);
	ClearObjectInternal(parentId);
	RemoveRefToEmptyObject(parentId);
}

void  Scr_RemoveThreadNotifyName(uint32_t startLocalId)
{
	uint16_t stringValue;
	VariableValueInternal* entryValue;

	entryValue = &scrVarGlob.variableList[startLocalId + 1];
	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert((entryValue->w.type & VAR_MASK) == VAR_NOTIFY_THREAD);

	stringValue = Scr_GetThreadNotifyName(startLocalId);

	iassert(stringValue);

	SL_RemoveRefToString(stringValue);
	entryValue->w.status &= 0xFFFFFFE0;
	entryValue->w.status |= VAR_THREAD;
}

void  FreeValue(uint32_t bankBegin, uint32_t id)
{
	VariableValueInternal *entry;
	VariableValueInternal *entryValue;
	uint32_t index;

	iassert(id > 0 && id < VARIABLELIST_CHILD_SIZE);

	entryValue = &scrVarGlob.variableList[bankBegin + id];

	iassert(((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL));
	iassert(!IsObject(entryValue));
	iassert(scrVarGlob.variableList[bankBegin + entryValue->v.index].hash.id == id);

	RemoveRefToValue(entryValue->w.status & VAR_MASK, entryValue->u.u);

	SCR_DEV_COUNT(--scrVarDev.totalObjectRefCount);

	if (scrVarDebugPub)
	{
		iassert(scrVarDebugPub->leakCount[bankBegin + id]);
		scrVarDebugPub->leakCount[bankBegin + id]--;
		iassert(!scrVarDebugPub->leakCount[bankBegin + id]);
	}
	SCR_DEV_COUNT(--scrVarDev.numScriptValues);
	if (scrVarDebugPub)
	{
		iassert(scrVarDebugPub->varUsage[bankBegin + id]);
		scrVarDebugPub->varUsage[bankBegin + id] = 0;
	}

	index = entryValue->v.next;
	entry = &scrVarGlob.variableList[bankBegin + index];

	iassert(entry->hash.id == id);
	iassert(!entry->hash.u.prev);
	iassert(!entryValue->nextSibling);

	entryValue->w.status = 0;
	--scrVarPub.numChildVariables[Scr_GetChildBankIndex(bankBegin)];
	entryValue->u.next = scrVarGlob.variableList[bankBegin].u.next;
	entry->hash.u.prev = 0;
	scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin].u.next].hash.u.prev = (uint16_t)index;
	scrVarGlob.variableList[bankBegin].u.next = (uint16_t)index;
}

uint32_t GetArrayVariableIndex(uint32_t parentId, uint32_t unsignedValue)
{
	iassert(IsValidArrayIndex(unsignedValue));
	return GetVariableIndexInternal(parentId, (unsignedValue + MAX_ARRAYINDEX) & VAR_NAME_LOW_MASK);
}

// jb_mp_s: 0x10232220
uint32_t  Scr_GetVariableFieldIndex(uint32_t parentId, uint32_t name)
{
	uint32_t index;
	uint32_t type;

	iassert(parentId);
	iassert(&scrVarGlob.variableList[parentId + 1]);

	type = scrVarGlob.variableList[parentId + 1].w.type & VAR_MASK;

	if (type <= VAR_OBJECT)
		return GetVariableIndexInternal(parentId, name);

	if (type == VAR_ENTITY)
	{
		index = FindVariableIndexInternal(parentId, name);
		if (index)
		{
			return index;
		}
		else
		{
			scrVarPub.entId = parentId;
			scrVarPub.entFieldName = name;
			return 0;
		}
	}
	else
	{
		Scr_Error(va("cannot set field of %s", var_typename[type]));
		return 0;
	}
}

uint32_t  Scr_FindAllVariableField(uint32_t parentId, uint32_t* names)
{
	uint32_t classnum;
	VariableValueInternal* parentValue;
	uint32_t name;
	uint32_t namea;
	uint32_t nameb;
	uint32_t count;
	uint32_t id;
	uint32_t ida;
	uint32_t idb;

	parentValue = &scrVarGlob.variableList[parentId + 1];
	iassert((parentValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(IsObject(parentValue));

	count = 0;

	switch (parentValue->w.status & 0x1F)
	{
	case VAR_THREAD:
	case VAR_NOTIFY_THREAD:
	case VAR_TIME_THREAD:
	case VAR_CHILD_THREAD:
	case VAR_OBJECT:
	case VAR_DEAD_ENTITY:
		goto $LN18_17;
	case VAR_ENTITY:
		classnum = parentValue->w.status >> 8;
		if (classnum >= CLASS_NUM_COUNT)
			MyAssertHandler(".\\script\\scr_variable.cpp", 2558, 0, "%s", "classnum < CLASS_NUM_COUNT");
		for (id = FindFirstSibling(g_classMap[classnum].id); id; id = FindNextSibling(Scr_GetChildBankBegin(g_classMap[classnum].id), id))
		{
			name = (scrVarGlob.variableList[Scr_GetChildBankBegin(g_classMap[classnum].id) + id].w.status >> 8) - 0x800000;
			if (scrVarGlob.variableList[Scr_GetChildBankBegin(g_classMap[classnum].id) + id].w.status >> 8 == 0x800000)
				MyAssertHandler(".\\script\\scr_variable.cpp", 2566, 0, "%s", "name");
			if (name <= scrVarPub.canonicalStrCount && !FindVariable(parentId, name))
			{
				if (names)
					names[count] = name;
				++count;
			}
		}
	$LN18_17:
		for (ida = FindFirstSibling(parentId); ida; ida = FindNextSibling(Scr_GetChildBankBegin(parentId), ida))
		{
			namea = scrVarGlob.variableList[Scr_GetChildBankBegin(parentId) + ida].w.status >> 8;
			iassert(namea);
			iassert(namea <= scrVarPub.canonicalStrCount);
			if (names)
				names[count] = namea;
			++count;
		}
		break;
	case VAR_ARRAY:
		for (idb = FindFirstSibling(parentId); idb; idb = FindNextSibling(Scr_GetChildBankBegin(parentId), idb))
		{
			nameb = scrVarGlob.variableList[Scr_GetChildBankBegin(parentId) + idb].w.status >> 8;
			iassert(nameb);
			if (names)
				names[count] = nameb;
			++count;
		}
		break;
	default:
		return count;
	}
	return count;
}

uint32_t GetArrayVariable(uint32_t parentId, uint32_t unsignedValue)
{
	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);

	return Scr_GetVarId(bankBegin, GetArrayVariableIndex(parentId, unsignedValue));
}

uint32_t  GetNewArrayVariable(uint32_t parentId, uint32_t unsignedValue)
{
	return Scr_GetVarId(Scr_GetChildBankBegin(parentId), GetNewArrayVariableIndex(parentId, unsignedValue));
}

uint32_t  GetNewArrayVariableReverse(uint32_t parentId, uint32_t unsignedValue)
{
	iassert(IsValidArrayIndex(unsignedValue));

	return Scr_GetVarId(Scr_GetChildBankBegin(parentId), GetNewVariableIndexReverseInternal(parentId, (unsignedValue + MAX_ARRAYINDEX) & VAR_NAME_LOW_MASK));
}

uint32_t  GetVariable(uint32_t parentId, uint32_t unsignedValue)
{
	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);

	return Scr_GetVarId(bankBegin, GetVariableIndexInternal(parentId, unsignedValue));
}

uint32_t  GetNewVariable(uint32_t parentId, uint32_t unsignedValue)
{
	return Scr_GetVarId(Scr_GetChildBankBegin(parentId), GetNewVariableIndexInternal(parentId, unsignedValue));
}

uint32_t  GetObjectVariable(uint32_t parentId, uint32_t id)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) == VAR_ARRAY);
	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);

	return Scr_GetVarId(bankBegin, GetVariableIndexInternal(parentId, id + SL_MAX_STRING_INDEX));
}

uint32_t  GetNewObjectVariable(uint32_t parentId, uint32_t id)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) == VAR_ARRAY);
	return Scr_GetVarId(Scr_GetChildBankBegin(parentId), GetNewVariableIndexInternal(parentId, id + SL_MAX_STRING_INDEX));
}

uint32_t  GetNewObjectVariableReverse(uint32_t parentId, uint32_t id)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) == VAR_ARRAY);
	return Scr_GetVarId(Scr_GetChildBankBegin(parentId), GetNewVariableIndexReverseInternal(parentId, id + SL_MAX_STRING_INDEX));
}

static __forceinline void RemoveVariableInternal(uint32_t parentId, uint32_t unsignedValue)
{
	uint32_t index;
	uint32_t id;

	index = FindChildIndex(parentId, unsignedValue);
	iassert(index);
	id = Scr_GetChildEntry(Scr_GetChildBankOffset(parentId), index)->hash.id;
	MakeVariableExternal(index, parentId);
	FreeChildValue(parentId, id);
}

void  RemoveVariable(uint32_t parentId, uint32_t unsignedValue)
{
	RemoveVariableInternal(parentId, unsignedValue);
}

void  RemoveNextVariable(uint32_t parentId)
{
	uint32_t index;
	uint32_t id;

	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.status & VAR_STAT_MASK) != VAR_STAT_FREE);

	const uint32_t childBankOffset = Scr_GetChildBankOffset(parentId);

	id = scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN].nextSibling;
	iassert(id);

	index = FindChildIndex(parentId, (*Scr_GetChildEntry(childBankOffset, id)).w.name >> VAR_NAME_BITS);
	iassert(index);
	iassert(id == (*Scr_GetChildEntry(childBankOffset, index)).hash.id);

	MakeVariableExternal(index, parentId);
	FreeChildValue(parentId, id);
}

void  RemoveObjectVariable(uint32_t parentId, uint32_t id)
{
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) == VAR_ARRAY);
	RemoveVariableInternal(parentId, id + SL_MAX_STRING_INDEX);
}

void  SafeRemoveVariable(uint32_t parentId, uint32_t unsignedValue)
{
	uint32_t index;
	uint32_t id;

	index = FindChildIndex(parentId, unsignedValue);
	if (index)
	{
		const uint32_t childBankOffset = Scr_GetChildBankOffset(parentId);
		id = (*Scr_GetChildEntry(childBankOffset, index)).hash.id;
		iassert(!IsObject(&(*Scr_GetChildEntry(childBankOffset, id))));
		MakeVariableExternal(index, parentId);
		FreeChildValue(parentId, id);
	}
}

void  RemoveVariableValue(uint32_t parentId, uint32_t index)
{
	uint32_t id;

	iassert(index);

	id = Scr_GetChildEntry(Scr_GetChildBankOffset(parentId), index)->hash.id;
	iassert(id);

	MakeVariableExternal(index, parentId);
	FreeChildValue(parentId, id);
}

void  SetVariableEntityFieldValue(uint32_t entId, uint32_t fieldName, VariableValue* value)
{
	VariableValueInternal* entValue;
	VariableValueInternal* entryValue;
	uint32_t fieldId;

	iassert(!IsObject(value));
	iassert(value->type != VAR_STACK);

	entValue = &scrVarGlob.variableList[entId + 1];

	iassert((entValue->w.type & VAR_MASK) == VAR_ENTITY);
	iassert((entValue->w.classnum >> VAR_NAME_BITS) < CLASS_NUM_COUNT);
	const uint32_t classFieldsId = g_classMap[entValue->w.status >> 8].id;
	fieldId = FindArrayVariable(classFieldsId, fieldName);
	if (!fieldId
		|| !SetEntityFieldValue(
			entValue->w.status >> 8,
			entValue->u.o.u.size,
			scrVarGlob.variableList[Scr_GetChildBankBegin(classFieldsId) + fieldId].u.u.intValue,
			value))
	{
		entryValue = &scrVarGlob.variableList[Scr_GetChildBankBegin(entId) + GetNewVariable(entId, fieldName)];
		iassert(!(entryValue->w.type & VAR_MASK));

		entryValue->w.status |= value->type;
		entryValue->u.u = value->u;
	}
}

void  SetVariableFieldValue(uint32_t bankBegin, uint32_t id, VariableValue* value)
{
	if (id)
		SetVariableValueInternal(bankBegin, id, value);
	else
		SetVariableEntityFieldValue(scrVarPub.entId, scrVarPub.entFieldName, value);
}

VariableValue  Scr_EvalVariable(uint32_t parentId, uint32_t id)
{
	return Scr_EvalVariableInternal(Scr_GetChildBankBegin(parentId), id);
}

VariableValue  Scr_EvalVariableInternal(uint32_t bankBegin, uint32_t id)
{
	const VariableValueInternal *entryValue = &scrVarGlob.variableList[bankBegin + id];
	iassert(((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE) || !id);
	VariableValue value;
	value.type = (Vartype_t)(entryValue->w.type & VAR_MASK);
	value.u = entryValue->u.u;
	iassert(!IsObject(&value));

	AddRefToValue(value.type, value.u);

	return value;
}

// jb_mp_s: 0x10231440
void  Scr_EvalBoolComplement(VariableValue* value)
{
	int type;

	if (value->type == VAR_INTEGER)
	{
		value->u.intValue = ~value->u.intValue;
	}
	else
	{
		type = value->type;
		RemoveRefToValue(type, value->u);
		value->type = VAR_UNDEFINED;
		Scr_Error(va("~ cannot be applied to \"%s\"", var_typename[type]));
	}
}

// jb_mp_s: 0x102313D0
void  Scr_CastBool(VariableValue* value)
{
	if (value->type == VAR_INTEGER)
	{
		value->u.intValue = value->u.intValue != 0;
	}
	else if (value->type == VAR_FLOAT)
	{
		value->type = VAR_INTEGER;
		value->u.intValue = value->u.floatValue != 0.0f;
	}
	else
	{
		const Vartype_t type = value->type;
		RemoveRefToValue(type, value->u);
		value->type = VAR_UNDEFINED;
		Scr_Error(va("cannot cast %s to bool", var_typename[type]));
	}
}

// jb_mp_s: 0x10232590
bool  Scr_CastString(VariableValue* value)
{
	if (value->type == VAR_STRING)
	{
		return true;
	}

	if (value->type == VAR_INTEGER)
	{
		value->type = VAR_STRING;
		value->u.stringValue = SL_GetStringForInt(value->u.intValue);
		return true;
	}

	if (value->type == VAR_FLOAT)
	{
		value->type = VAR_STRING;
		value->u.stringValue = SL_GetStringForFloat(value->u.floatValue);
		return true;
	}

	if (value->type == VAR_VECTOR)
	{
		const float *vectorValue = value->u.vectorValue;
		value->type = VAR_STRING;
		value->u.stringValue = SL_GetStringForVector(vectorValue);
		RemoveRefToVector(vectorValue);
		return true;
	}

	Scr_StoreErrorMessage(va("cannot cast %s to string", var_typename[value->type]));
	RemoveRefToVariableValue(value);
	value->type = VAR_UNDEFINED;
	return false;
}

// jb_mp_s: 0x10232AF0
void  Scr_CastDebugString(VariableValue* value)
{
	const XAnim_s* Anims;
	uint32_t v2;
	uint32_t intValue;
	uint32_t stringValue;
	char* s;
	char* sa;

	switch (value->type)
	{
	case VAR_POINTER:
		sa = (char*)var_typename[GetObjectType(value->u.intValue)];
		v2 = SL_GetString_(sa, 0, MT_TYPE_SCRIPT_STRING);
		goto LABEL_7;
	case VAR_STRING:
	case VAR_VECTOR:
	case VAR_END_REF:
	case VAR_INTEGER:
		Scr_CastString(value);
		return;
	case VAR_ISTRING:
		value->type = VAR_STRING;
		return;
	case VAR_ANIMATION:
		intValue = value->u.intValue;
		Anims = Scr_GetAnims(HIWORD(value->u.intValue));
		s = Scr_AnimDebugName(Anims, (uint16_t)intValue);
		v2 = SL_GetString_(s, 0, MT_TYPE_SCRIPT_STRING);
		goto LABEL_7;
	default:
		v2 = SL_GetString_((char*)var_typename[value->type], 0, MT_TYPE_SCRIPT_STRING);
	LABEL_7:
		stringValue = v2;
		RemoveRefToValue(value->type, value->u);
		value->type = VAR_STRING;
		value->u.intValue = stringValue;
		return;
	}
}

char  Scr_GetEntClassId(uint32_t id)
{
	iassert(GetObjectType(id) == VAR_ENTITY);
	return g_classMap[scrVarGlob.variableList[id + 1].w.status >> 8].charId;
}

int  Scr_GetEntNum(uint32_t id)
{
	iassert(GetObjectType(id) == VAR_ENTITY);
	return scrVarGlob.variableList[id + 1].u.o.u.size;
}

// jb_mp_s: 0x10230200
void  Scr_ClearVector(VariableValue* value)
{
	for (int i = 2; i >= 0; --i)
		RemoveRefToValue(value[i].type, value[i].u);

	value->type = VAR_UNDEFINED;
}

// jb_mp_s: 0x10232A10
void  Scr_CastVector(VariableValue* value)
{
	int type, i;
	float vec[3];

	for (i = 2; i >= 0; i--)
	{
		type = value[i].type;

		if (type == VAR_FLOAT)
		{
			vec[2 - i] = value[i].u.floatValue;
		}
		else if (type == VAR_INTEGER)
		{
			vec[2 - i] = (float)value[i].u.intValue;
		}
		else
		{
			Scr_StoreErrorIndex(i + 1);
			Scr_ClearVector(value);
			Scr_Error(va("type %s is not a float", var_typename[type]));
			return;
		}
	}
	value->type = VAR_VECTOR;
	value->u.vectorValue = Scr_AllocVector(vec);
}

// jb_mp_s: 0x10232ED0
uint32_t  Scr_EvalFieldObject(uint32_t tempVariable, VariableValue* value)
{
	uint32_t type;
	VariableValue tempValue;

	type = value->type;

	if (type == VAR_POINTER)
	{
		type = scrVarGlob.variableList[value->u.pointerValue + VARIABLELIST_PARENT_BEGIN].w.type & VAR_MASK;
		if (type < VAR_ARRAY)
		{
			iassert(type >= FIRST_OBJECT);

			tempValue.type = VAR_POINTER;
			tempValue.u.pointerValue = value->u.pointerValue;

			SetVariableValueInternal(VARIABLELIST_CHILD_BEGIN, tempVariable, &tempValue);
			return tempValue.u.pointerValue;
		}
	}

	RemoveRefToValue(value->type, value->u);
	Scr_Error(va("%s is not a field object", var_typename[type]));
	return 0;
}

// jb_mp_s: 0x10232E00
void  Scr_UnmatchingTypesError(VariableValue* value1, VariableValue* value2)
{
	char* error_message = nullptr;

	int type1;
	int type2;
	if (!scrVarDev.error_message)
	{
		type1 = value1->type;
		type2 = value2->type;
		Scr_CastDebugString(value1);
		Scr_CastDebugString(value2);
		iassert(value1->type == VAR_STRING);
		iassert(value2->type == VAR_STRING);
		error_message = va("pair '%s' and '%s' has unmatching types '%s' and '%s'",
			SL_ConvertToString(value1->u.intValue),
			SL_ConvertToString(value2->u.intValue),
			var_typename[type1],
			var_typename[type2]
		);
	}
	RemoveRefToValue(value1->type, value1->u);
	value1->type = VAR_UNDEFINED;
	RemoveRefToValue(value2->type, value2->u);
	value2->type = VAR_UNDEFINED;
	Scr_Error(error_message);
}

// jb_mp_s: 0x10233160
void  Scr_EvalOr(VariableValue* value1, VariableValue* value2)
{
	if (value1->type == VAR_INTEGER && value2->type == VAR_INTEGER)
		value1->u.intValue |= value2->u.intValue;
	else
		Scr_UnmatchingTypesError(value1, value2);
}

// jb_mp_s: 0x10233130
void  Scr_EvalExOr(VariableValue* value1, VariableValue* value2)
{
	if (value1->type == VAR_INTEGER && value2->type == VAR_INTEGER)
		value1->u.intValue ^= value2->u.intValue;
	else
		Scr_UnmatchingTypesError(value1, value2);
}

// jb_mp_s: 0x10233100
void  Scr_EvalAnd(VariableValue* value1, VariableValue* value2)
{
	if (value1->type == VAR_INTEGER && value2->type == VAR_INTEGER)
		value1->u.intValue &= value2->u.intValue;
	else
		Scr_UnmatchingTypesError(value1, value2);
}

// jb_mp_s: 0x10233A70
void  Scr_EvalLess(VariableValue* value1, VariableValue* value2)
{
	int type;

	Scr_CastWeakerPair(value1, value2);

	iassert(value1->type == value2->type);

	type = value1->type;
	switch (type)
	{
	case VAR_FLOAT:
		value1->type = VAR_INTEGER;
		value1->u.intValue = value2->u.floatValue > (float)value1->u.floatValue;
		break;

	case VAR_INTEGER:
		value1->u.intValue = value1->u.intValue < value2->u.intValue;
		break;

	default:
		Scr_UnmatchingTypesError(value1, value2);
		break;
	}
}

// jb_mp_s: 0x10234140
void  Scr_EvalGreaterEqual(VariableValue* value1, VariableValue* value2)
{
	Scr_EvalLess(value1, value2);
	iassert((value1->type == VAR_INTEGER) || (value1->type == VAR_UNDEFINED));
	value1->u.intValue = value1->u.intValue == 0;
}

// jb_mp_s: 0x10233A10
void  Scr_EvalGreater(VariableValue* value1, VariableValue* value2)
{
	int type;

	Scr_CastWeakerPair(value1, value2);

	iassert(value1->type == value2->type);

	type = value1->type;
	switch (type)
	{
	case VAR_FLOAT:
		value1->type = VAR_INTEGER;
		value1->u.intValue = value2->u.floatValue < (float)value1->u.floatValue;
		break;

	case VAR_INTEGER:
		value1->u.intValue = value1->u.intValue > value2->u.intValue;
		break;

	default:
		Scr_UnmatchingTypesError(value1, value2);
		break;
	}
}

// jb_mp_s: 0x10234120
void  Scr_EvalLessEqual(VariableValue* value1, VariableValue* value2)
{
	Scr_EvalGreater(value1, value2);
	iassert((value1->type == VAR_INTEGER) || (value1->type == VAR_UNDEFINED));
	value1->u.intValue = value1->u.intValue == 0;
}

// jb_mp_s: 0x102330D0
void  Scr_EvalShiftLeft(VariableValue* value1, VariableValue* value2)
{
	if (value1->type == VAR_INTEGER && value2->type == VAR_INTEGER)
		value1->u.intValue <<= value2->u.intValue;
	else
		Scr_UnmatchingTypesError(value1, value2);
}

// jb_mp_s: 0x102330A0
void  Scr_EvalShiftRight(VariableValue* value1, VariableValue* value2)
{
	if (value1->type == VAR_INTEGER && value2->type == VAR_INTEGER)
		value1->u.intValue >>= value2->u.intValue;
	else
		Scr_UnmatchingTypesError(value1, value2);
}

// jb_mp_s: 0x10233810
void  Scr_EvalPlus(VariableValue* value1, VariableValue* value2)
{
	char str[8192];

	Scr_CastWeakerStringPair(value1, value2);
	iassert(value1->type == value2->type);

	switch (value1->type)
	{
	case VAR_INTEGER:
		value1->u.intValue += value2->u.intValue;
		break;

	case VAR_FLOAT:
		value1->u.floatValue = value1->u.floatValue + value2->u.floatValue;
		break;

	case VAR_VECTOR:
	{
		float *vectorValue = Scr_AllocVector();
		vectorValue[0] = value1->u.vectorValue[0] + value2->u.vectorValue[0];
		vectorValue[1] = value1->u.vectorValue[1] + value2->u.vectorValue[1];
		vectorValue[2] = value1->u.vectorValue[2] + value2->u.vectorValue[2];
		RemoveRefToVector(value1->u.vectorValue);
		RemoveRefToVector(value2->u.vectorValue);
		value1->u.vectorValue = vectorValue;
		break;
	}

	case VAR_STRING:
	{
		const char *s1 = SL_ConvertToString(value1->u.stringValue);
		const char *s2 = SL_ConvertToString(value2->u.stringValue);
		const int s1len = SL_GetStringLen(value1->u.stringValue);
		const int len = s1len + SL_GetStringLen(value2->u.stringValue) + 1;

		if (len > (int)sizeof(str))
		{
			SL_RemoveRefToString(value1->u.stringValue);
			SL_RemoveRefToString(value2->u.stringValue);
			value1->type = VAR_UNDEFINED;
			value2->type = VAR_UNDEFINED;
			Scr_Error(va("cannot concat \"%s\" and \"%s\" - max string length exceeded", s1, s2));
			break;
		}

		strcpy(str, s1);
		strcpy(&str[s1len], s2);

		const uint32_t stringValue = SL_GetStringOfSize(str, 0, len, MT_TYPE_SCRIPT_STRING);
		SL_RemoveRefToString(value1->u.stringValue);
		SL_RemoveRefToString(value2->u.stringValue);
		value1->u.stringValue = stringValue;
		break;
	}

	default:
		Scr_UnmatchingTypesError(value1, value2);
		break;
	}
}

// jb_mp_s: 0x102336E0
void  Scr_EvalMinus(VariableValue* value1, VariableValue* value2)
{
	int type;
	float* tempVector;

	Scr_CastWeakerPair(value1, value2);
	iassert(value1->type == value2->type);

	type = value1->type;

	switch (type)
	{
	case VAR_VECTOR:
		tempVector = Scr_AllocVector();
		tempVector[0] = value1->u.vectorValue[0] - value2->u.vectorValue[0];
		tempVector[1] = value1->u.vectorValue[1] - value2->u.vectorValue[1];
		tempVector[2] = value1->u.vectorValue[2] - value2->u.vectorValue[2];
		RemoveRefToVector(value1->u.vectorValue);
		RemoveRefToVector(value2->u.vectorValue);
		value1->u.vectorValue = tempVector;
		break;
	case VAR_FLOAT:
		value1->u.floatValue = value1->u.floatValue - value2->u.floatValue;
		break;
	case VAR_INTEGER:
		value1->u.intValue -= value2->u.intValue;
		break;
	default:
		Scr_UnmatchingTypesError(value1, value2);
		break;
	}
}

// jb_mp_s: 0x102335B0
void  Scr_EvalMultiply(VariableValue* value1, VariableValue* value2)
{
	int type;
	float* tempVector;

	Scr_CastWeakerPair(value1, value2);
	iassert(value1->type == value2->type);
	type = value1->type;
	switch (type)
	{
	case VAR_VECTOR:
		tempVector = Scr_AllocVector();
		tempVector[0] = value1->u.vectorValue[0] * value2->u.vectorValue[0];
		tempVector[1] = value1->u.vectorValue[1] * value2->u.vectorValue[1];
		tempVector[2] = value1->u.vectorValue[2] * value2->u.vectorValue[2];
		RemoveRefToVector(value1->u.vectorValue);
		RemoveRefToVector(value2->u.vectorValue);
		value1->u.vectorValue = tempVector;
		break;
	case VAR_FLOAT:
		value1->u.floatValue = value1->u.floatValue * value2->u.floatValue;
		break;
	case VAR_INTEGER:
		value1->u.intValue *= value2->u.intValue;
		break;
	default:
		Scr_UnmatchingTypesError(value1, value2);
		break;
	}
}

// jb_mp_s: 0x102333D0
void  Scr_EvalDivide(VariableValue* value1, VariableValue* value2)
{
	int type;
	float* tempVector;

	Scr_CastWeakerPair(value1, value2);

	iassert(value1->type == value2->type);

	type = value1->type;
	switch (type)
	{
	case VAR_VECTOR:
		tempVector = Scr_AllocVector();
		if (value2->u.vectorValue[0] == 0.0f
			|| value2->u.vectorValue[1] == 0.0f
			|| value2->u.vectorValue[2] == 0.0f)
		{
			*tempVector = 0.0f;
			tempVector[1] = 0.0f;
			tempVector[2] = 0.0f;
			RemoveRefToVector(value1->u.vectorValue);
			RemoveRefToVector(value2->u.vectorValue);
			value1->u.vectorValue = tempVector;
			Scr_Error("divide by 0");
		}
		else
		{
			*tempVector = value1->u.vectorValue[0] / value2->u.vectorValue[0];
			tempVector[1] = value1->u.vectorValue[1] / value2->u.vectorValue[1];
			tempVector[2] = value1->u.vectorValue[2] / value2->u.vectorValue[2];
			RemoveRefToVector(value1->u.vectorValue);
			RemoveRefToVector(value2->u.vectorValue);
			value1->u.vectorValue = tempVector;
		}
		break;
	case VAR_FLOAT:
		if (value2->u.floatValue == 0.0f)
		{
		LABEL_8:
			value1->u.floatValue = 0.0f;
			Scr_Error("divide by 0");
			return;
		}
		value1->u.floatValue = value1->u.floatValue / value2->u.floatValue;
		break;
	case VAR_INTEGER:
		value1->type = VAR_FLOAT;
		if (value2->u.intValue)
		{
			value1->u.floatValue = (float)value1->u.intValue / (float)value2->u.intValue;
			return;
		}
		goto LABEL_8;
	default:
		Scr_UnmatchingTypesError(value1, value2);
		break;
	}
}

// jb_mp_s: 0x10233050
void  Scr_EvalMod(VariableValue* value1, VariableValue* value2)
{
	if (value1->type == VAR_INTEGER && value2->type == VAR_INTEGER)
	{
		if (value2->u.intValue)
		{
			value1->u.intValue %= value2->u.intValue;
		}
		else
		{
			value1->u.intValue = 0;
			Scr_Error("divide by 0");
		}
	}
	else
	{
		Scr_UnmatchingTypesError(value1, value2);
	}
}

// jb_mp_s: 0x10230D10
void  Scr_FreeEntityNum(uint32_t entnum, uint32_t classnum)
{
	uint32_t entArrayId;
	uint32_t entnumId;
	VariableValueInternal* entryValue;
	uint32_t entId;

	if (scrVarPub.bInited)
	{
		entArrayId = g_classMap[classnum].entArrayId;
		iassert(entArrayId);
		entnumId = FindArrayVariable(entArrayId, entnum);
		if (entnumId)
		{
			entId = FindObject(entArrayId, entnumId);
			iassert(entId);
			entryValue = &scrVarGlob.variableList[entId + 1];
			iassert((entryValue->w.type & VAR_MASK) == VAR_ENTITY);
			iassert(entryValue->u.o.u.entnum == entnum);
			iassert((entryValue->w.classnum >> VAR_NAME_BITS) == classnum);
			entryValue->w.status &= 0xFFFFFFE0;
			entryValue->w.status |= VAR_DEAD_ENTITY;
			AddRefToObject(entId);
			entryValue->u.o.u.size = scrVarPub.freeEntList;
			if (scrVarDebugPub)
				--scrVarDebugPub->extRefCount[scrVarPub.freeEntList];
			scrVarPub.freeEntList = entId;
			if (scrVarDebugPub)
				++scrVarDebugPub->extRefCount[scrVarPub.freeEntList];
			RemoveArrayVariable(entArrayId, entnum);
		}
	}
}

// jb_mp_s: 0x10232F90
void Scr_FreeObjects()
{
	VariableValueInternal* entryValue;
	uint32_t id;

	for (id = 1; id < VARIABLELIST_PARENT_SIZE; ++id)
	{
		if (scrVarPub.saveIdMap[id])
			continue;
		entryValue = &scrVarGlob.variableList[id + 1];

		if ((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_FREE)
			continue;

		const uint32_t type = entryValue->w.type & VAR_MASK;
		if (type == VAR_OBJECT || type == VAR_DEAD_ENTITY)
		{
			Scr_CancelNotifyList(id);
			ClearObject(id);
		}
	}
}

// jb_mp_s: 0x10232930
void  Scr_AddClassField(uint32_t classnum, char* name, uint32_t offset)
{
	iassert(offset < (1 << 16));

	for (const char *namePos = name; *namePos; ++namePos)
	{
		iassert((*namePos < 'A' || *namePos > 'Z'));
	}
	const uint32_t classId = g_classMap[classnum].id;
	uint32_t str = SL_GetCanonicalString(name);

	iassert(!FindArrayVariable(classId, (unsigned)str));

	const uint32_t index = GetNewArrayVariable(classId, str);
	const uint32_t bankBegin = Scr_GetChildBankBegin(classId);
	VariableValueInternal *entryValue = &scrVarGlob.variableList[bankBegin + index];
	entryValue->w.status &= 0xFFFFFFE0;
	entryValue->w.status |= VAR_INTEGER;
	entryValue->u.u.intValue = (uint16_t)offset;
	str = SL_GetString_(name, 0, MT_TYPE_CLASS);
	iassert(!FindVariable(classId, str));
	const uint32_t fieldId = GetNewVariable(classId, str);
	SL_RemoveRefToString(str);
	entryValue = &scrVarGlob.variableList[bankBegin + fieldId];
	entryValue->w.status &= 0xFFFFFFE0;
	entryValue->w.status |= VAR_INTEGER;
	entryValue->u.u.intValue = (uint16_t)offset;
}

// jb_mp_s: 0x102328B0
uint32_t  Scr_GetEntityId(uint32_t entnum, uint32_t classnum)
{
	uint32_t entArrayId;
	VariableValueInternal* entryValue;
	uint32_t entId;
	uint32_t id;

	iassert((unsigned)entnum < (1 << 16));
	entArrayId = g_classMap[classnum].entArrayId;
	iassert(entArrayId);
	id = GetArrayVariable(entArrayId, entnum);
	iassert(id);
	entryValue = &scrVarGlob.variableList[Scr_GetChildBankBegin(entArrayId) + id];
	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	if ((entryValue->w.status & VAR_MASK) != VAR_UNDEFINED)
	{
		iassert((entryValue->w.type & VAR_MASK) == VAR_POINTER);
		return entryValue->u.u.stringValue;
	}
	else
	{
		entId = AllocEntity(classnum, entnum);
		iassert(!(entryValue->w.type & VAR_MASK));
		entryValue->w.status |= VAR_POINTER;
		entryValue->u.u.intValue = entId;
		return entId;
	}
}

void  Scr_FreeGameVariable()
{
	if (scrVarPub.gameId)
	{
		FreeValue(VARIABLELIST_CHILD_BEGIN, scrVarPub.gameId);
		scrVarPub.gameId = 0;
	}
}

void  Scr_MarkVariable(uint32_t id)
{
	if (scrVarPub.saveIdMap[id])
		return;
	scrVarPub.saveIdMap[id] = 1;
	uint32_t childId = FindFirstSibling(id);
	if (!childId)
		return;
	const uint32_t bankBegin = Scr_GetChildBankBegin(id);
	while (1)
	{
		const VariableValueInternal *entryValue = &scrVarGlob.variableList[bankBegin + childId];
		if ((entryValue->w.type & VAR_MASK) == VAR_POINTER)
			Scr_MarkVariable(entryValue->u.u.pointerValue);

		const uint32_t nextSibling = entryValue->nextSibling;
		if (!nextSibling)
			break;
		childId = scrVarGlob.variableList[bankBegin + nextSibling].hash.id;
	}
}

// jb_mp_s: 0x10230880
// Removes what cannot outlive the script system (functions, animations, structs and entities) from an
// array. Returns false when id itself is not an array.
static bool Scr_MakeValuePrimitive(uint32_t parentId)
{
	if ((scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN].w.type & VAR_MASK) != VAR_ARRAY)
		return false;

	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
	uint32_t id = FindFirstSibling(parentId);
	while (id)
	{
		const VariableValueInternal *entryValue = &scrVarGlob.variableList[bankBegin + id];
		const uint32_t type = entryValue->w.type & VAR_MASK;
		bool primitive = true;

		if (type == VAR_POINTER)
			primitive = Scr_MakeValuePrimitive(entryValue->u.u.pointerValue);
		else if (type >= VAR_CODEPOS && type <= VAR_ANIMATION)
			primitive = false;

		if (primitive)
		{
			id = FindNextSibling(bankBegin, id);
		}
		else
		{
			RemoveVariable(parentId, entryValue->w.name >> VAR_NAME_BITS);
			id = FindFirstSibling(parentId);
		}
	}
	return true;
}

// Keeps game[] for the next round.
void  Scr_MarkGameVariable()
{
	if (scrVarPub.gameId && GetValueType(VARIABLELIST_CHILD_BEGIN, scrVarPub.gameId) == VAR_POINTER)
		Scr_MakeValuePrimitive(scrVarGlob.variableList[scrVarPub.gameId + VARIABLELIST_CHILD_BEGIN].u.u.pointerValue);

	if (scrVarPub.gameId && GetValueType(VARIABLELIST_CHILD_BEGIN, scrVarPub.gameId) == VAR_POINTER)
		Scr_MarkVariable(scrVarGlob.variableList[scrVarPub.gameId + VARIABLELIST_CHILD_BEGIN].u.u.stringValue);
}

void Scr_DumpScriptThreads(void)
{
	double ThreadUsage;
	double ObjectUsage;
	int j;
	int ja;
	uint32_t classnum;
	const char* pos;
	ThreadDebugInfo info;
	const char* buf;
	int size;
	VariableValueInternal* entryValue;
	ThreadDebugInfo* pInfo;
	int num;
	uint8_t type;
	VariableUnion u;
	int i;
	const VariableStackBuffer* stackBuf;
	uint32_t entId;
	ThreadDebugInfo* infoArray;
	int count;
	float endonUsage;
	uint32_t id;
	float varUsage;

	num = 0;
	for (id = 1; id < VARIABLELIST_SIZE - VARIABLELIST_CHILD_BEGIN; ++id)
	{
		entryValue = &scrVarGlob.variableList[id + VARIABLELIST_CHILD_BEGIN];
		if ((entryValue->w.status & VAR_STAT_MASK) != 0 && (entryValue->w.status & VAR_MASK) == VAR_STACK)
			++num;
	}
	if (num)
	{
		infoArray = (ThreadDebugInfo*)Z_TryVirtualAlloc(sizeof(ThreadDebugInfo) * num, "Scr_DumpScriptThreads", 0);
		if (infoArray)
		{
			num = 0;
			for (id = 1; id < VARIABLELIST_SIZE - VARIABLELIST_CHILD_BEGIN; ++id)
			{
				entryValue = &scrVarGlob.variableList[id + VARIABLELIST_CHILD_BEGIN];
				if ((entryValue->w.status & VAR_STAT_MASK) != 0 && (entryValue->w.status & VAR_MASK) == VAR_STACK)
				{
					pInfo = &infoArray[num++];
					info.posSize = 0;
					stackBuf = entryValue->u.u.stackValue;
					size = stackBuf->size;
					pos = stackBuf->pos;
					buf = stackBuf->buf;
					while (size)
					{
						--size;
						type = *buf++;
						memcpy(&u, buf, sizeof(VariableUnion));
						buf += sizeof(VariableUnion);
						if (type == VAR_CODEPOS)
							info.pos[info.posSize++] = u.codePosValue;
					}
					info.pos[info.posSize++] = pos;
					ThreadUsage = Scr_GetThreadUsage(stackBuf, &pInfo->endonUsage);
					pInfo->varUsage = ThreadUsage;
					pInfo->posSize = info.posSize--;
					for (j = 0; j < pInfo->posSize; ++j)
						pInfo->pos[j] = info.pos[info.posSize - j];
				}
			}
			qsort(infoArray, num, sizeof(ThreadDebugInfo), (int(*)(const void*, const void*))ThreadInfoCompare);
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "********************************\n");
			varUsage = 0.0;
			endonUsage = 0.0;
			i = 0;
			while (i < num)
			{
				pInfo = &infoArray[i];
				count = 0;
				info.varUsage = 0.0;
				info.endonUsage = 0.0;
				do
				{
					++count;
					info.varUsage = info.varUsage + infoArray[i].varUsage;
					info.endonUsage = info.endonUsage + infoArray[i++].endonUsage;
				} while (i < num && !ThreadInfoCompare(pInfo, &infoArray[i]));
				varUsage = varUsage + info.varUsage;
				endonUsage = endonUsage + info.endonUsage;
				Com_Printf(CON_CHANNEL_PARSERSCRIPT, "count: %d, var usage: %d, endon usage: %d\n", count, (int)info.varUsage, (int)info.endonUsage);
				Scr_PrintPrevCodePos(CON_CHANNEL_PARSERSCRIPT, (char*)pInfo->pos[0], 0);
				for (ja = 1; ja < pInfo->posSize; ++ja)
				{
					Com_Printf(CON_CHANNEL_PARSERSCRIPT, "called from:\n");
					Scr_PrintPrevCodePos(CON_CHANNEL_PARSERSCRIPT, (char*)pInfo->pos[ja], 0);
				}
			}
			Z_VirtualFree(infoArray);
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "********************************\n");
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "var usage: %d, endon usage: %d\n", (int)varUsage, (int)endonUsage);
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "\n");
			for (classnum = 0; classnum < CLASS_NUM_COUNT; ++classnum)
			{
				if (g_classMap[classnum].entArrayId)
				{
					info.varUsage = 0.0;
					count = 0;
					const uint32_t bankBegin = Scr_GetChildBankBegin(g_classMap[classnum].entArrayId);
					for (entId = FindFirstSibling(g_classMap[classnum].entArrayId); entId; entId = FindNextSibling(bankBegin, entId))
					{
						++count;
						if ((scrVarGlob.variableList[bankBegin + entId].w.status & VAR_MASK) == VAR_POINTER)
						{
							ObjectUsage = Scr_GetObjectUsage(scrVarGlob.variableList[bankBegin + entId].u.u.stringValue);
							info.varUsage = ObjectUsage + info.varUsage;
						}
					}
					Com_Printf(
						CON_CHANNEL_PARSERSCRIPT,
						"ent type '%s'... count: %d, var usage: %d\n",
						g_classMap[classnum].name,
						count,
						(int)info.varUsage);
				}
			}
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "********************************\n");
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "num vars:    %d\n", Scr_GetNumScriptVars());
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "num threads: %d\n", Scr_GetNumScriptThreads());
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "********************************\n");
		}
		else
		{
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "Cannot dump script threads: out of memory\n");
		}
	}
}

void Scr_ShutdownVariables()
{
	if (scrVarPub.gameId)
	{
		FreeValue(VARIABLELIST_CHILD_BEGIN, scrVarPub.gameId);
		scrVarPub.gameId = 0;
	}
	if (!scrStringDebugGlob || !scrStringDebugGlob->ignoreLeaks)
	{
		iassert((!scrVarDev.numScriptValues));
		iassert((!scrVarDev.numScriptObjects));
	}
	Scr_CheckLeaks();
}

void RemoveRefToObject(uint32_t id)
{
	uint32_t classnum;
	uint16_t entArrayId;
	VariableValueInternal* entryValue;

	iassert(id >= 1 && id < VARIABLELIST_PARENT_SIZE);
	entryValue = &scrVarGlob.variableList[id + 1];
	iassert(((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL));
	iassert(IsObject(entryValue));
	if (entryValue->u.next)
	{
		SCR_DEV_COUNT(--scrVarDev.totalObjectRefCount);
		if (scrVarDebugPub)
		{
			iassert(scrVarDebugPub->leakCount[VARIABLELIST_PARENT_BEGIN + id]);
			--scrVarDebugPub->leakCount[id + 1];
		}
		if (!--entryValue->u.next && (entryValue->w.status & VAR_MASK) == VAR_ENTITY && !entryValue->nextSibling)
		{
			entryValue->w.status &= 0xFFFFFFE0;
			entryValue->w.status |= VAR_DEAD_ENTITY;
			classnum = entryValue->w.status >> 8;
			iassert(classnum < CLASS_NUM_COUNT);
			entArrayId = g_classMap[classnum].entArrayId;
			iassert(entArrayId);
			RemoveArrayVariable(entArrayId, entryValue->u.o.u.size);
		}
	}
	else
	{
		if (entryValue->nextSibling)
			ClearObject(id);
		FreeVariable(id);
	}
}

void  ClearVariableField(uint32_t parentId, uint32_t name, VariableValue* value)
{
	uint32_t classnum;
	VariableValueInternal* parentValue;
	uint32_t fieldId;

	iassert(IsObject(&scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId]));
	iassert(((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) >= FIRST_OBJECT && (scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) < FIRST_NONFIELD_OBJECT) || ((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) >= FIRST_DEAD_OBJECT));

	if (FindVariableIndexInternal(parentId, name))
	{
		RemoveVariableInternal(parentId, name);
	}
	else
	{
		parentValue = &scrVarGlob.variableList[parentId + 1];
		if ((parentValue->w.status & VAR_MASK) == VAR_ENTITY)
		{
			iassert((parentValue->w.classnum >> VAR_NAME_BITS) < CLASS_NUM_COUNT);
			classnum = parentValue->w.status >> 8;
			const uint32_t classFieldsId = g_classMap[classnum].id;
			fieldId = FindArrayVariable(classFieldsId, name);
			if (fieldId)
			{
				++value;
				value->type = VAR_UNDEFINED;
				SetEntityFieldValue(
					classnum,
					parentValue->u.o.u.size,
					scrVarGlob.variableList[Scr_GetChildBankBegin(classFieldsId) + fieldId].u.u.intValue,
					value);
			}
		}
	}
}

VariableValue Scr_EvalVariableField(uint32_t bankBegin, uint32_t id)
{
	VariableValue value = id ? Scr_EvalVariableInternal(bankBegin, id) : Scr_EvalVariableEntityField(scrVarPub.entId, scrVarPub.entFieldName);
	const VariableValue *result = &value;
	return *result;
}

// jb_mp_s: 0x10231EF0
void  Scr_EvalSizeValue(VariableValue* value)
{
	const char *error_message;

	if (value->type == VAR_POINTER)
	{
		const uint32_t id = value->u.pointerValue;
		const VariableValueInternal *entryValue = &scrVarGlob.variableList[id + 1];
		value->type = VAR_INTEGER;
		if ((entryValue->w.status & VAR_MASK) == VAR_ARRAY)
			value->u.intValue = entryValue->u.o.u.size;
		else
			value->u.intValue = 1;
		RemoveRefToObject(id);
	}
	else if (value->type == VAR_STRING)
	{
		value->type = VAR_INTEGER;
		const uint32_t stringValue = value->u.stringValue;
		value->u.intValue = strlen(SL_ConvertToString(stringValue));
		SL_RemoveRefToString(stringValue);
	}
	else
	{
		iassert(value->type != VAR_STACK);
		error_message = va("size cannot be applied to %s", var_typename[value->type]);
		RemoveRefToValue(value->type, value->u);
		value->type = VAR_UNDEFINED;
		Scr_Error(error_message);
	}
}

void  Scr_EvalBoolNot(VariableValue* value)
{
	Scr_CastBool(value);
	if (value->type == VAR_INTEGER)
		value->u.intValue = value->u.intValue == 0;
}

// jb_mp_s: 0x10233AD0
void  Scr_EvalEquality(VariableValue* value1, VariableValue* value2)
{
	int tempInt;

	Scr_CastWeakerPair(value1, value2);
	iassert(value1->type == value2->type);
	switch (value1->type)
	{
	case VAR_UNDEFINED:
		value1->type = VAR_INTEGER;
		value1->u.intValue = 1;
		break;
	case VAR_ANIMATION:
		value1->type = VAR_INTEGER;
		[[fallthrough]];
	case VAR_INTEGER:
		value1->u.intValue = value1->u.intValue == value2->u.intValue;
		break;
	case VAR_FLOAT:
		value1->type = VAR_INTEGER;
		value1->u.intValue = I_fabs(value1->u.floatValue - value2->u.floatValue) < 0.0000009999999974752427f;
		break;
	case VAR_STRING:
	case VAR_ISTRING:
		value1->type = VAR_INTEGER;
		tempInt = value1->u.stringValue == value2->u.stringValue;
		SL_RemoveRefToString(value1->u.stringValue);
		SL_RemoveRefToString(value2->u.stringValue);
		value1->u.intValue = tempInt;
		break;
	case VAR_VECTOR:
		value1->type = VAR_INTEGER;
		tempInt = value1->u.vectorValue[0] == value2->u.vectorValue[0]
			&& value1->u.vectorValue[1] == value2->u.vectorValue[1]
			&& value1->u.vectorValue[2] == value2->u.vectorValue[2];
		RemoveRefToVector(value1->u.vectorValue);
		RemoveRefToVector(value2->u.vectorValue);
		value1->u.intValue = tempInt;
		break;
	case VAR_POINTER:
		// The DLL means to refuse arrays here, but looks at the value with the object's number and not at the object:
		// two arrays are compared by their numbers, without an error.
		value1->type = VAR_INTEGER;
		tempInt = value1->u.pointerValue == value2->u.pointerValue;
		RemoveRefToObject(value1->u.pointerValue);
		RemoveRefToObject(value2->u.pointerValue);
		value1->u.intValue = tempInt;
		break;
	case VAR_FUNCTION:
		value1->type = VAR_INTEGER;
		value1->u.intValue = value1->u.codePosValue == value2->u.codePosValue;
		break;
	default:
		Scr_UnmatchingTypesError(value1, value2);
		break;
	}
}

// jb_mp_s: 0x10234160
void  Scr_EvalInequality(VariableValue* value1, VariableValue* value2)
{
	Scr_EvalEquality(value1, value2);
	iassert((value1->type == VAR_INTEGER) || (value1->type == VAR_UNDEFINED));
	value1->u.intValue = value1->u.intValue == 0;
}

// jb_mp_s: 0x10234470
void __cdecl Scr_EvalBinaryOperator(int op, VariableValue *value1, VariableValue *value2)
{
	switch (op)
	{
	case OP_bit_or:
		Scr_EvalOr(value1, value2);
		break;
	case OP_bit_ex_or:
		Scr_EvalExOr(value1, value2);
		break;
	case OP_bit_and:
		Scr_EvalAnd(value1, value2);
		break;
	case OP_equality:
		Scr_EvalEquality(value1, value2);
		break;
	case OP_inequality:
		Scr_EvalInequality(value1, value2);
		break;
	case OP_less:
		Scr_EvalLess(value1, value2);
		break;
	case OP_greater:
		Scr_EvalGreater(value1, value2);
		break;
	case OP_less_equal:
		Scr_EvalLessEqual(value1, value2);
		break;
	case OP_greater_equal:
		Scr_EvalGreaterEqual(value1, value2);
		break;
	case OP_shift_left:
		Scr_EvalShiftLeft(value1, value2);
		break;
	case OP_shift_right:
		Scr_EvalShiftRight(value1, value2);
		break;
	case OP_plus:
		Scr_EvalPlus(value1, value2);
		break;
	case OP_minus:
		Scr_EvalMinus(value1, value2);
		break;
	case OP_multiply:
		Scr_EvalMultiply(value1, value2);
		break;
	case OP_divide:
		Scr_EvalDivide(value1, value2);
		break;
	case OP_mod:
		Scr_EvalMod(value1, value2);
		break;
	default:
		return;
	}
}

// jb_mp_s: 0x10232FF0
void  Scr_FreeEntityList(void)
{
	VariableValueInternal* entryValue;
	uint32_t entId;

	if (scrVarDebugPub)
		--scrVarDebugPub->extRefCount[scrVarPub.freeEntList];
	while (scrVarPub.freeEntList)
	{
		entId = scrVarPub.freeEntList;
		entryValue = &scrVarGlob.variableList[scrVarPub.freeEntList + 1];
		scrVarPub.freeEntList = entryValue->u.o.u.size;
		entryValue->u.o.u.size = 0;
		Scr_CancelNotifyList(entId);

		if (entryValue->nextSibling)
			ClearObjectInternal(entId);

		RemoveRefToObject(entId);
	}
}

// jb_mp_s: 0x10230F10
void  Scr_RemoveClassMap(uint32_t classnum)
{
	if (scrVarPub.bInited)
	{
		if (g_classMap[classnum].entArrayId)
		{
			if (scrVarDebugPub)
				--scrVarDebugPub->extRefCount[g_classMap[classnum].entArrayId];
			RemoveRefToObject(g_classMap[classnum].entArrayId);
			g_classMap[classnum].entArrayId = 0;
		}
		if (g_classMap[classnum].id)
		{
			if (scrVarDebugPub)
				--scrVarDebugPub->extRefCount[g_classMap[classnum].id];
			RemoveRefToObject(g_classMap[classnum].id);
			g_classMap[classnum].id = 0;
		}
	}
}

// jb_mp_s: 0x102323D0
void  Scr_EvalArray(VariableValue* value, VariableValue* index)
{
	char c[4];
	const char* s;
	VariableValueInternal* entryValue;

	iassert(value != index);
	switch (value->type)
	{
	case VAR_POINTER:
		entryValue = &scrVarGlob.variableList[value->u.pointerValue + VARIABLELIST_PARENT_BEGIN];

		iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
		iassert(IsObject(entryValue));

		if ((entryValue->w.type & VAR_MASK) != VAR_ARRAY)
		{
			Scr_StoreErrorIndex(1);
			Scr_Error(va("%s is not an array", var_typename[entryValue->w.type & VAR_MASK]));
		}
		else
		{
			*index = Scr_EvalVariable(value->u.pointerValue, Scr_FindArrayIndex(value->u.pointerValue, index));
			RemoveRefToObject(value->u.pointerValue);
		}
		break;
	case VAR_STRING:
		if (index->type == VAR_INTEGER)
		{
			if (index->u.intValue < 0)
			{
				Scr_Error(va("string index %d out of range", index->u.intValue));
				return;
			}
			s = SL_ConvertToString(value->u.stringValue);

			if (index->u.intValue >= (int)strlen(s))
			{
				Scr_Error(va("string index %d out of range", index->u.intValue));
				return;
			}

			index->type = VAR_STRING;

			c[0] = s[index->u.intValue];
			c[1] = 0;

			index->u.stringValue = SL_GetStringOfSize(c, 0, 2, MT_TYPE_SCRIPT_STRING);
			SL_RemoveRefToString(value->u.stringValue);
		}
		else
		{
			Scr_Error(va("%s is not a string index", var_typename[index->type]));
		}
		break;
	case VAR_VECTOR:
		if (index->type == VAR_INTEGER)
		{
			if ((unsigned)index->u.intValue >= 3)
			{
				Scr_Error(va("vector index %d out of range", index->u.intValue));
			}
			else
			{
				index->type = VAR_FLOAT;

				index->u.floatValue = value->u.vectorValue[index->u.intValue];
				RemoveRefToVector(value->u.vectorValue);
			}
		}
		else
		{
			Scr_Error(va("%s is not a vector index", var_typename[index->type]));
		}
		break;
	default:
		iassert(value->type != VAR_STACK);
		Scr_StoreErrorIndex(1);
		Scr_Error(va("%s is not an array, string, or vector", var_typename[value->type]));
		break;
	}
}

// jb_mp_s: 0x10233EF0
uint32_t Scr_EvalArrayRef(uint32_t bankBegin, uint32_t id)
{
	VariableValueInternal* parentValue;
	VariableValueInternal* entValue;
	VariableValue varValue;
	VariableValueInternal* entryValue;
	uint32_t fieldId;
	uint32_t arrayId;

	if (!id)
	{
		entValue = &scrVarGlob.variableList[scrVarPub.entId + 1];
		iassert((entValue->w.type & VAR_MASK) == VAR_ENTITY);
		iassert((entValue->w.classnum >> VAR_NAME_BITS) < CLASS_NUM_COUNT);
		const uint32_t classFieldsId = g_classMap[entValue->w.status >> 8].id;
		fieldId = FindArrayVariable(classFieldsId, scrVarPub.entFieldName);
		if (fieldId)
		{
			varValue = GetEntityFieldValue(entValue->w.classnum >> VAR_NAME_BITS, entValue->u.o.u.entnum, scrVarGlob.variableList[Scr_GetChildBankBegin(classFieldsId) + fieldId].u.u.entityOffset);
			if (varValue.type)
			{
				if (varValue.type == VAR_POINTER && !scrVarGlob.variableList[varValue.u.pointerValue + 1].u.next)
				{
					RemoveRefToValueInternal(VAR_POINTER, varValue.u);
					Scr_StoreErrorIndex(1);
					Scr_Error("read-only array cannot be changed");
					return 0;
				}
				RemoveRefToValueInternal(varValue.type, varValue.u);
				iassert((varValue.type != VAR_POINTER) || !scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + varValue.u.pointerValue].u.o.refCount);
				parentValue = 0;
				goto add_array;
			}
		}
		parentValue = &scrVarGlob.variableList[Scr_GetChildBankBegin(scrVarPub.entId) + GetNewVariable(scrVarPub.entId, scrVarPub.entFieldName)];
	}
	else
	{
		parentValue = &scrVarGlob.variableList[bankBegin + id];
		iassert((parentValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
		varValue.type = (Vartype_t)(parentValue->w.type & VAR_MASK);
		if (!varValue.type)
			goto new_array;
		varValue.u = parentValue->u.u;
		goto add_array;
	}

new_array:

	iassert(!(parentValue->w.type & VAR_MASK));

	parentValue->w.type |= VAR_POINTER;
	parentValue->u.u.pointerValue = Scr_AllocArray();
	return parentValue->u.u.pointerValue;

add_array:
	if (varValue.type == VAR_POINTER)
	{
		entryValue = &scrVarGlob.variableList[varValue.u.pointerValue + 1];
		iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
		iassert(IsObject(entryValue));
		if ((entryValue->w.status & VAR_MASK) == VAR_ARRAY)
		{
			if (entryValue->u.next)
			{
				arrayId = varValue.u.intValue;
				RemoveRefToObject(varValue.u.stringValue);
				varValue.u.pointerValue = Scr_AllocArray();
				CopyArray(arrayId, varValue.u.pointerValue);
				iassert(parentValue);
				parentValue->u.u = varValue.u;
			}
			return varValue.u.pointerValue;
		}
		else
		{
			Scr_StoreErrorIndex(1);
			Scr_Error(va("%s is not an array", var_typename[entryValue->w.status & VAR_MASK]));
			return 0;
		}
	}
	else
	{
		iassert(varValue.type != VAR_STACK);
		Scr_StoreErrorIndex(1);
		if (varValue.type == VAR_STRING)
		{
			Scr_Error("string characters cannot be individually changed");
			return 0;
		}
		else
		{
			if (varValue.type == VAR_VECTOR)
			{
				Scr_Error("vector components cannot be individually changed");
			}
			else
			{
				Scr_Error(va("%s is not an array", var_typename[varValue.type]));
				iassert(0);
			}
			return 0;
		}
	}
}

// jb_mp_s: 0x10233CC0
void  ClearArray(uint32_t bankBegin, uint32_t parentId, VariableValue* value)
{
	VariableValueInternal* parentValue;
	VariableValueInternal* entValue;
	VariableValue varValue;
	VariableValueInternal* entryValue;
	uint32_t fieldId;
	uint32_t classFieldsId;
	VariableUnion id;

	if (!parentId)
	{
		entValue = &scrVarGlob.variableList[scrVarPub.entId + 1];
		iassert((entValue->w.type & VAR_MASK) == VAR_ENTITY);
		iassert((entValue->w.classnum >> VAR_NAME_BITS) < CLASS_NUM_COUNT);
		classFieldsId = g_classMap[entValue->w.status >> 8].id;
		fieldId = FindArrayVariable(classFieldsId, scrVarPub.entFieldName);
		if (!fieldId
			|| (varValue = GetEntityFieldValue(
				entValue->w.status >> 8,
				entValue->u.o.u.size,
				scrVarGlob.variableList[Scr_GetChildBankBegin(classFieldsId) + fieldId].u.u.intValue),
				!varValue.type))
		{
			varValue.type = VAR_UNDEFINED;
		error_0:
			Scr_StoreErrorIndex(1);
			Scr_Error(va("%s is not an array", var_typename[varValue.type]));
			return;
		}
		if (varValue.type == VAR_POINTER && !scrVarGlob.variableList[varValue.u.pointerValue + 1].u.next)
		{
			RemoveRefToValueInternal(VAR_POINTER, varValue.u);
			Scr_StoreErrorIndex(1);
			Scr_Error("read-only array cannot be changed");
			return;
		}
		RemoveRefToValueInternal(varValue.type, varValue.u);
		iassert((varValue.type != VAR_POINTER) || !scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + varValue.u.pointerValue].u.o.refCount);
		parentValue = 0;
	}
	else
	{
		parentValue = &scrVarGlob.variableList[bankBegin + parentId];
		iassert((parentValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
		varValue.type = (Vartype_t)(parentValue->w.status & 0x1F);
		varValue.u = parentValue->u.u;
	}
	if (varValue.type != VAR_POINTER)
	{
		iassert(varValue.type != VAR_STACK);
		goto error_0;
	}
	entryValue = &scrVarGlob.variableList[varValue.u.pointerValue + 1];
	iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(IsObject(entryValue));
	if ((entryValue->w.status & VAR_MASK) == VAR_ARRAY)
	{
		if (entryValue->u.next)
		{
			id.intValue = varValue.u.intValue;
			RemoveRefToObject(varValue.u.stringValue);
			varValue.u.intValue = Scr_AllocArray();
			CopyArray(id.stringValue, varValue.u.stringValue);
			iassert(parentValue);
			parentValue->u.u = varValue.u;
		}
		if (value->type == VAR_INTEGER)
		{
			if (IsValidArrayIndex(value->u.intValue))
			{
				SafeRemoveArrayVariable(varValue.u.stringValue, value->u.intValue);
			}
			else
			{
				Scr_Error(va("array index %d out of range", value->u.intValue));
			}
		}
		else if (value->type == VAR_STRING)
		{
			SL_RemoveRefToString(value->u.intValue);
			SafeRemoveVariable(varValue.u.stringValue, value->u.intValue);
		}
		else
		{
			Scr_Error(va("%s is not an array index", var_typename[value->type]));
		}
	}
	else
	{
		Scr_StoreErrorIndex(1);
		Scr_Error(va("%s is not an array", var_typename[entryValue->w.status & VAR_MASK]));
	}
}

// jb_mp_s: 0x10230F70
void  Scr_StopThread(uint32_t threadId)
{
	iassert(threadId);
	Scr_ClearThread(threadId);
	scrVarGlob.variableList[threadId + 1].u.o.u.size = scrVarPub.levelId;
	AddRefToObject(scrVarPub.levelId);
}

// jb_mp_s: 0x10230EA0
void  Scr_KillEndonThread(uint32_t threadId)
{
	VariableValueInternal* parentValue;

	parentValue = &scrVarGlob.variableList[threadId + 1];
	iassert((parentValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert((parentValue->w.type & VAR_MASK) == VAR_THREAD);
	iassert(!parentValue->nextSibling);
	RemoveRefToObject(parentValue->u.o.u.size);
	iassert(!FindObjectVariable(scrVarPub.pauseArrayId, threadId));
	parentValue->w.status &= 0xFFFFFFE0;
	parentValue->w.status |= VAR_DEAD_THREAD;
}

// jb_mp_s: 0x102343E0
VariableValue Scr_FindVariableField(uint32_t parentId, uint32_t name)
{
	uint32_t id;

	iassert(parentId);
	iassert(IsObject(&scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId]));
	iassert(((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) >= FIRST_OBJECT
		&& (scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) < FIRST_NONFIELD_OBJECT)
		|| ((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + parentId].w.type & VAR_MASK) >= FIRST_DEAD_OBJECT));

	id = FindVariable(parentId, name);

	if (id)
		return Scr_EvalVariable(parentId, id);

	if ((scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN].w.type & VAR_MASK) != VAR_ENTITY)
	{
		VariableValue value;
		value.type = VAR_UNDEFINED;
		return value;
	}

	return Scr_EvalVariableEntityField(parentId, name);
}

// jb_mp_s: 0x10232C20
void  Scr_KillThread(uint32_t parentId)
{
	VariableValueInternal* parentValue;
	uint32_t selfNameId;
	uint32_t name;
	uint32_t id;
	uint32_t notifyListEntry;

	iassert(parentId);
	parentValue = &scrVarGlob.variableList[parentId + 1];
	iassert((parentValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert(((parentValue->w.type & VAR_MASK) >= VAR_THREAD) && ((parentValue->w.type & VAR_MASK) <= VAR_CHILD_THREAD));
	Scr_ClearThread(parentId);
	id = FindObjectVariable(scrVarPub.pauseArrayId, parentId);
	if (id)
	{
		selfNameId = FindObject(scrVarPub.pauseArrayId, id);
		const uint32_t bankBegin = Scr_GetChildBankBegin(selfNameId);
		for (; ; RemoveObjectVariable(selfNameId, name))
		{
			notifyListEntry = FindFirstSibling(selfNameId);
			if (!notifyListEntry)
				break;

			iassert((scrVarGlob.variableList[bankBegin + notifyListEntry].w.type & VAR_MASK) == VAR_POINTER);
			name = scrVarGlob.variableList[bankBegin + notifyListEntry].w.status >> 8;
			iassert((name - SL_MAX_STRING_INDEX) < (1 << 16));
			name = (uint16_t)(name - SL_MAX_STRING_INDEX);

			VM_CancelNotify(GetVariableValueAddress(selfNameId, FindObjectVariable(selfNameId, name))->u.intValue, name);
			Scr_KillEndonThread(name);
		}
		iassert(!GetArraySize(selfNameId));
		RemoveObjectVariable(scrVarPub.pauseArrayId, parentId);
	}
	parentValue->w.status &= 0xFFFFFFE0;
	parentValue->w.status |= VAR_DEAD_THREAD;
}

static void  Scr_CheckLeakRange(uint32_t begin, uint32_t end)
{
	Variable* entry;
	int index;
	VariableValueInternal* value;

	for (index = 1; index < (int)(end - begin); ++index)
	{
		entry = &scrVarGlob.variableList[index + begin].hash;
		value = &scrVarGlob.variableList[begin + entry->id];
		switch (value->w.status & 0x60)
		{
		case ' ':
			Com_Printf(
				CON_CHANNEL_PARSERSCRIPT,
				"move: %d -> %d\n",
				begin + entry->id,
				begin + scrVarGlob.variableList[begin + value->v.next].hash.id);
		LABEL_11:
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "%d -> %d\n", begin + entry->id, scrVarGlob.variableList[begin + value->nextSibling].hash.id);
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "%d <- %d\n", begin + entry->id, scrVarGlob.variableList[begin + entry->u.prev].hash.id);
			continue;
		case '@':
			Com_Printf(
				CON_CHANNEL_PARSERSCRIPT,
				"head: %d -> %d\n",
				begin + entry->id,
				begin + scrVarGlob.variableList[begin + value->v.next].hash.id);
			goto LABEL_11;
		case '`':
			Com_Printf(
				CON_CHANNEL_PARSERSCRIPT,
				"ext: %d %d\n",
				begin + entry->id,
				begin + scrVarGlob.variableList[begin + value->v.next].hash.id);
			goto LABEL_11;
		}
	}
}

static void  Scr_CheckLeaks(void)
{
	bool bLeak;
	uint32_t id;
	uint32_t ida;

	if (!scrStringDebugGlob || !scrStringDebugGlob->ignoreLeaks)
	{
		Scr_CheckLeakRange(VARIABLELIST_PARENT_BEGIN, VARIABLELIST_PARENT_BEGIN + VARIABLELIST_PARENT_SIZE);
		for (uint32_t list = 0; list < VARIABLELIST_PARENT_LIST_COUNT; ++list)
			Scr_CheckLeakRange(Scr_GetChildBankBegin(list), Scr_GetChildBankBegin(list) + VARIABLELIST_CHILD_SIZE);
		iassert(!scrVarDev.totalObjectRefCount);
		iassert(!scrVarDev.totalVectorRefCount);
		iassert(!scrVarDev.ext_threadcount);
	}
	if (scrVarDebugPub)
	{
		bLeak = 0;
		for (id = 0; id < VARIABLELIST_SIZE; ++id)
		{
			if (scrVarDebugPub->leakCount[id])
				bLeak = 1;
		}
		if (bLeak)
		{
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "leak:\n");
			for (ida = 0; ida < VARIABLELIST_SIZE; ++ida)
			{
				if (scrVarDebugPub->leakCount[ida])
					Com_Printf(CON_CHANNEL_PARSERSCRIPT, "%d, %d\n", ida, scrVarDebugPub->leakCount[ida]);
			}
			Com_Printf(CON_CHANNEL_PARSERSCRIPT, "\n");
			if ((!scrStringDebugGlob || !scrStringDebugGlob->ignoreLeaks) && !alwaysfails)
				MyAssertHandler(".\\script\\scr_variable.cpp", 182, 0, "leak");
		}
		scrVarDebugPub = 0;
	}
}

static int  ThreadInfoCompare(const void *p_info1, const void *p_info2)
{
	const ThreadDebugInfo *info1 = (const ThreadDebugInfo *)p_info1;
	const ThreadDebugInfo *info2 = (const ThreadDebugInfo *)p_info2;
	int i;

	for (i = 0; ; ++i)
	{
		if (i >= info1->posSize || i >= info2->posSize)
			return info1->posSize - info2->posSize;
		if (info1->pos[i] != info2->pos[i])
			return info1->pos[i] < info2->pos[i] ? -1 : 1;
	}
}

static int VariableInfoFileNameCompare(const void *p_info1, const void *p_info2)
{
	const char *fileName1 = ((const VariableDebugInfo *)p_info1)->fileName;
	const char *fileName2 = ((const VariableDebugInfo *)p_info2)->fileName;

	if (!fileName1)
		return 1;
	if (fileName2)
		return I_stricmp(fileName1, fileName2);
	return -1;
}

static int VariableInfoCountCompare(const void *p_info1, const void *p_info2)
{
	return ((const VariableDebugInfo *)p_info1)->varUsage - ((const VariableDebugInfo *)p_info2)->varUsage;
}

static int __cdecl VariableInfoFileLineCompare(const void *p_info1, const void *p_info2)
{
	int fileCompare = VariableInfoFileNameCompare(p_info1, p_info2);
	if (fileCompare)
		return fileCompare;
	return VariableInfoPosCompare(p_info1, p_info2);
}

static __declspec(noinline) uint32_t FindVariableIndexInternal2(uint32_t bankBegin, uint32_t name, uint32_t index)
{
	const VariableValueInternal *entry;
	const VariableValueInternal *entryValue;
	const VariableValueInternal *newEntry;
	const VariableValueInternal *newEntryValue;
	uint32_t newIndex;

	iassert(!(name & ~VAR_NAME_LOW_MASK));
	iassert(index > 0 && index < VARIABLELIST_CHILD_SIZE);

	entry = &scrVarGlob.variableList[bankBegin + index];
	entryValue = &scrVarGlob.variableList[bankBegin + entry->hash.id];
	if ((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_HEAD)
		return 0;

	iassert(!IsObject(entryValue));
	if (entryValue->w.name >> VAR_NAME_BITS == name)
		return index;

	newIndex = entryValue->v.next;
	for (newEntry = &scrVarGlob.variableList[bankBegin + newIndex]; newEntry != entry; newEntry = &scrVarGlob.variableList[bankBegin + newIndex])
	{
		newEntryValue = &scrVarGlob.variableList[bankBegin + newEntry->hash.id];
		iassert((newEntryValue->w.status & VAR_STAT_MASK) == VAR_STAT_MOVABLE);
		iassert(!IsObject(newEntryValue));

		if (newEntryValue->w.name >> VAR_NAME_BITS == name)
			return newIndex;
		newIndex = newEntryValue->v.next;
	}
	return 0;
}

static uint32_t FindChildIndex(uint32_t parentId, uint32_t name)
{
	iassert(parentId);
	iassert((scrVarGlob.variableList[parentId + 1].w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert(IsObject(&scrVarGlob.variableList[parentId + 1]));

	return FindVariableIndexInternal2(VARIABLELIST_CHILD_BEGIN + Scr_GetChildBankOffset(parentId), name, Scr_GetVariableHash(parentId, name));
}

static uint32_t FindVariableIndexInternal(uint32_t parentId, uint32_t name)
{
	return FindChildIndex(parentId, name);
}

unsigned short  AllocVariable(void)
{
	VariableValueInternal *entry;
	VariableValueInternal *entryValue;
	VariableValueInternal_u *head;
	uint32_t listIndex;
	uint32_t newIndex;
	uint32_t next;
	uint16_t index;

	listIndex = VARIABLELIST_PARENT_LIST_COUNT;
	for (uint32_t list = 0; list < VARIABLELIST_PARENT_LIST_COUNT; ++list)
	{

		if (scrVarGlob.variableList[list + VARIABLELIST_PARENT_BEGIN].u.next != list
			&& (listIndex == VARIABLELIST_PARENT_LIST_COUNT || scrVarPub.numChildVariables[list] < scrVarPub.numChildVariables[listIndex]))
			listIndex = list;
	}
	if (listIndex == VARIABLELIST_PARENT_LIST_COUNT)
		MaxScriptVarTerminalError();
	head = &scrVarGlob.variableList[listIndex + VARIABLELIST_PARENT_BEGIN].u;
	index = head->next;

	entry = &scrVarGlob.variableList[index + VARIABLELIST_PARENT_BEGIN];
	entryValue = &scrVarGlob.variableList[entry->hash.id + VARIABLELIST_PARENT_BEGIN];
	iassert((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_FREE);
	next = entryValue->u.next;
	if (entry != entryValue && (entry->w.status & VAR_STAT_MASK) == VAR_STAT_FREE)
	{
		newIndex = entry->v.next;
		iassert(newIndex != index);
		scrVarGlob.variableList[newIndex + VARIABLELIST_PARENT_BEGIN].hash.id = entry->hash.id;
		entry->hash.id = (uint16_t)index;
		entryValue->v.next = (uint16_t)newIndex;
		entryValue->u.next = entry->u.next;
		entryValue = &scrVarGlob.variableList[index + VARIABLELIST_PARENT_BEGIN];
	}
	head->next = (uint16_t)next;
	scrVarGlob.variableList[next + VARIABLELIST_PARENT_BEGIN].hash.u.prev = (uint16_t)listIndex;
	entryValue->v.next = (uint16_t)index;
	entryValue->nextSibling = 0;
	entry->hash.u.prev = 0;
	iassert(entry->hash.id >= VARIABLELIST_PARENT_LIST_COUNT && entry->hash.id < VARIABLELIST_PARENT_SIZE);

	SCR_DEV_COUNT(++scrVarDev.totalObjectRefCount);

	if (scrVarDebugPub)
	{
		iassert(!scrVarDebugPub->leakCount[VARIABLELIST_PARENT_BEGIN + entry->hash.id]);
		++scrVarDebugPub->leakCount[VARIABLELIST_PARENT_BEGIN + entry->hash.id];
	}

	SCR_DEV_COUNT(++scrVarDev.numScriptObjects);

	iassert(scrVarDev.varUsagePos);

	if (scrVarDebugPub)
	{
		iassert(!scrVarDebugPub->varUsage[VARIABLELIST_PARENT_BEGIN + entry->hash.id]);
		scrVarDebugPub->varUsage[VARIABLELIST_PARENT_BEGIN + entry->hash.id] = scrVarDev.varUsagePos;
	}
	return entry->hash.id;
}

static void  FreeVariable(uint32_t id)
{
	VariableValueInternal *entry;
	VariableValueInternal *entryValue;
	VariableValueInternal *head;
	uint32_t listIndex;
	uint32_t index;

	iassert(id >= VARIABLELIST_PARENT_LIST_COUNT && id < VARIABLELIST_PARENT_SIZE);

	SCR_DEV_COUNT(--scrVarDev.totalObjectRefCount);

	if (scrVarDebugPub)
	{
		iassert(scrVarDebugPub->leakCount[VARIABLELIST_PARENT_BEGIN + id]);
		scrVarDebugPub->leakCount[VARIABLELIST_PARENT_BEGIN + id]--;
		iassert(!scrVarDebugPub->leakCount[VARIABLELIST_PARENT_BEGIN + id]);
	}

	SCR_DEV_COUNT(--scrVarDev.numScriptObjects);

	if (scrVarDebugPub)
	{
		iassert(scrVarDebugPub->varUsage[VARIABLELIST_PARENT_BEGIN + id]);
		scrVarDebugPub->varUsage[id + VARIABLELIST_PARENT_BEGIN] = 0;
	}

	entryValue = &scrVarGlob.variableList[id + VARIABLELIST_PARENT_BEGIN];
	iassert(((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL));
	index = entryValue->v.index;
	entry = &scrVarGlob.variableList[index + VARIABLELIST_PARENT_BEGIN];
	iassert(entry->hash.id == id);
	iassert(!entry->hash.u.prev);
	iassert(!entryValue->nextSibling);

	entryValue->w.status = 0;
	listIndex = index % VARIABLELIST_PARENT_LIST_COUNT;
	head = &scrVarGlob.variableList[listIndex + VARIABLELIST_PARENT_BEGIN];

	const uint16_t next = head->u.next;
	entryValue->u.next = next;
	entry->hash.u.prev = (uint16_t)listIndex;
	scrVarGlob.variableList[next + VARIABLELIST_PARENT_BEGIN].hash.u.prev = (uint16_t)index;
	head->u.next = (uint16_t)index;
}

static uint32_t  AllocEntity(uint32_t classnum, unsigned short entnum)
{
	VariableValueInternal* entryValue;
	uint32_t id;

	id = AllocVariable();
	entryValue = &scrVarGlob.variableList[id + 1];
	entryValue->w.status = VAR_STAT_EXTERNAL;
	iassert(!(entryValue->w.type & VAR_MASK));
	entryValue->w.status |= VAR_ENTITY;
	iassert(!(entryValue->w.classnum & VAR_NAME_HIGH_MASK));
	entryValue->w.classnum|= classnum << VAR_NAME_BITS;
	entryValue->u.next = 0;
	entryValue->u.o.u.entnum = entnum;
	return id;
}

float* Scr_AllocVector(void)
{
	float* result;

	result = (float *)((char *)MT_Alloc(sizeof(RefVector), MT_TYPE_VECTOR) + sizeof(uint32_t));
	((uint32_t *)result)[-1] = 0;

	SCR_DEV_COUNT(InterlockedIncrement(&scrVarDev.totalVectorRefCount));
	if (scrStringDebugGlob)
		InterlockedIncrement(&scrStringDebugGlob->refCount[((char*)(result - 1) - scrMemTreePub.mt_buffer) / 12]);

	return result;
}

static uint32_t  FindArrayVariableIndex(uint32_t parentId, uint32_t unsignedValue)
{
	iassert(IsValidArrayIndex(unsignedValue));
	return FindVariableIndexInternal(parentId, (unsignedValue + 0x800000) & 0xFFFFFF);
}

static uint32_t  Scr_FindArrayIndex(uint32_t parentId, VariableValue* index)
{
	uint32_t id;

	if (index->type == VAR_INTEGER)
	{
		if (IsValidArrayIndex(index->u.intValue))
		{
			return FindArrayVariable(parentId, index->u.intValue);
		}
		else
		{
			Scr_Error(va("array index %d out of range", index->u.intValue));
			AddRefToObject(parentId);
			return 0;
		}
	}
	else if (index->type == VAR_STRING)
	{
		id = FindVariable(parentId, index->u.intValue);
		SL_RemoveRefToString(index->u.intValue);
		return id;
	}
	else
	{
		Scr_Error(va("%s is not an array index", var_typename[index->type]));
		AddRefToObject(parentId);
		return 0;
	}
}

float  Scr_GetEntryUsage(uint32_t type, VariableUnion u)
{
	VariableValueInternal* parentValue;

	if (type != VAR_POINTER)
		return 0.0f;

	parentValue = &scrVarGlob.variableList[u.intValue + 1];

	iassert((parentValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(IsObject(parentValue));

	if ((parentValue->w.status & VAR_MASK) != VAR_ARRAY)
		return 0.0f;

	return (float)(Scr_GetObjectUsage(u.stringValue) / ((float)parentValue->u.next + 1.0f));

}

float  Scr_GetEntryUsage(VariableValueInternal* entryValue)
{
	return (float)(Scr_GetEntryUsage(entryValue->w.status & VAR_MASK, entryValue->u.u) + 1.0f);
}

static float  Scr_GetObjectUsage(uint32_t parentId)
{
	float usage;
	uint32_t id;

	VariableValueInternal *parentValue = &scrVarGlob.variableList[parentId + 1];

	iassert((parentValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(IsObject(parentValue));

	usage = 1.0f;

	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
	for (id = FindFirstSibling(parentId); id; id = FindNextSibling(bankBegin, id))
		usage = Scr_GetEntryUsage(&scrVarGlob.variableList[bankBegin + id]) + usage;

	return usage;
}

static char* Scr_GetSourceFile_FastFile(char const* filename)
{
	char* sourceBuffer;

	const char* text = scr_host.readRawFile(filename);
	if (!text)
		Com_Error(ERR_DROP, va("\x15" "cannot find '%s'", filename));
	const int size = (int)strlen(text) + 1;
	sourceBuffer = (char*)Hunk_AllocateTempMemoryHigh(size, "Scr_AddFieldsForFile");
	memcpy(sourceBuffer, text, size);
	return sourceBuffer;
}

static void  Scr_AddFieldsForFile(char const* filename)
{
	const char* sourcePos;
	Hunk_CheckTempMemoryHighClear();
	sourcePos = Scr_GetSourceFile_FastFile(filename);
	Com_BeginParseSession("Scr_AddFields");
	char* targetPos = TempMalloc(0);
	for (char* token = (char*)Com_Parse(&sourcePos); sourcePos; token = (char*)Com_Parse(&sourcePos))
	{
		int type;
		if (!strcmp(token, "float"))
		{
			type = VAR_FLOAT;
		}
		else if (!strcmp(token, "int"))
		{
			type = VAR_INTEGER;
		}
		else if (!strcmp(token, "string"))
		{
			type = VAR_STRING;
		}
		else if (!strcmp(token, "vector"))
		{
			type = VAR_VECTOR;
		}
		else
		{
			Com_Error(ERR_DROP, va("\x15" "unknown type '%s' in '%s'", token, filename));
			return;
		}
		token = (char*)Com_Parse(&sourcePos);
		if (!sourcePos)
			Com_Error(ERR_DROP, va("\x15" "missing field name in '%s'", filename));
		const int nameLen = (int)strlen(token);
		const int len = nameLen + 1;
		for (int i = nameLen; i >= 0; --i)
			token[i] = tolower(token[i]);
		const uint32_t index = SL_GetCanonicalString(token);
		int tempType;
		if (Scr_FindField(token, &tempType))
			Com_Error(ERR_DROP, "\x15" "duplicate key '%s' in '%s'", token, filename);
		TempMemorySetPos(targetPos);
		targetPos = TempMalloc(len + 4);
		strcpy(targetPos, token);
		targetPos += len;
		*(uint16_t*)targetPos = (uint16_t)index;
		targetPos += 2;
		*targetPos++ = (char)type;
		*targetPos = 0;
	}
	Com_EndParseSession();
	Hunk_ClearTempMemoryHigh();
}

void  Scr_AddFields(char const* path, char const* extension)
{
	char filename[64];
	char* targetPos;

	scrVarPub.fieldBuffer = TempMalloc(1);
	*scrVarPub.fieldBuffer = 0;
	TempMemorySetPos(scrVarPub.fieldBuffer);
	sprintf(filename, "%s/%s.%s", path, "keys", extension);
	Scr_AddFieldsForFile(filename);
	targetPos = TempMalloc(1);
	*targetPos = 0;
}

static void MaxScriptVarTerminalError()
{
	Scr_TerminalError("exceeded maximum number of script variables");
}

// jb_mp_s: 0x10231690
static uint32_t  GetNewVariableIndexInternal3(uint32_t parentId, uint32_t name, uint32_t index)
{
	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
	VariableValueInternal *parentValue;
	VariableValueInternal *entry;
	VariableValueInternal *entryValue;
	VariableValueInternal *newEntry;
	VariableValueInternal *newEntryValue;
	uint32_t newIndex;
	uint32_t prevId;
	uint32_t next;
	uint32_t prev;
	uint32_t type;
	uint16_t id;

	iassert(!(name & ~VAR_NAME_LOW_MASK));
	iassert(index > 0 && index < VARIABLELIST_CHILD_SIZE);

	entry = &scrVarGlob.variableList[bankBegin + index];
	entryValue = &scrVarGlob.variableList[bankBegin + entry->hash.id];
	type = entryValue->w.status & VAR_STAT_MASK;
	if (!type)
	{

		newIndex = entry->v.next;
		next = entryValue->u.next;
		if (newIndex == entry->hash.id || (entry->w.status & VAR_STAT_MASK) != VAR_STAT_FREE)
		{
			newEntryValue = entryValue;
		}
		else
		{
			scrVarGlob.variableList[bankBegin + newIndex].hash.id = entry->hash.id;
			entry->hash.id = (uint16_t)index;
			entryValue->v.next = (uint16_t)newIndex;
			entryValue->u.next = entry->u.next;
			newEntryValue = entry;
		}
		prev = entry->hash.u.prev;
		scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin + prev].hash.id].u.next = (uint16_t)next;
		scrVarGlob.variableList[bankBegin + next].hash.u.prev = (uint16_t)prev;
		newEntryValue->w.status = VAR_STAT_HEAD;
		newEntryValue->v.next = (uint16_t)index;
	}
	else
	{
		if (type == VAR_STAT_HEAD)
		{
			if ((entry->w.status & VAR_STAT_MASK) == VAR_STAT_FREE)
			{

				newIndex = entry->v.next;
				newEntry = &scrVarGlob.variableList[bankBegin + newIndex];
				newEntryValue = entry;
				prev = newEntry->hash.u.prev;
				next = entry->u.next;
				scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin + prev].hash.id].u.next = (uint16_t)next;
				scrVarGlob.variableList[bankBegin + next].hash.u.prev = (uint16_t)prev;
				newEntry->hash.id = entry->hash.id;
				entry->hash.id = (uint16_t)index;
				newEntry->hash.u.prev = entry->hash.u.prev;
				scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin + newEntry->hash.u.prev].hash.id].nextSibling = (uint16_t)newIndex;
				scrVarGlob.variableList[bankBegin + entryValue->nextSibling].hash.u.prev = (uint16_t)newIndex;
				entryValue->w.status &= ~VAR_STAT_MASK;
				entryValue->w.status |= VAR_STAT_MOVABLE;
				entry->w.status = VAR_STAT_HEAD;
			}
			else
			{

				index = scrVarGlob.variableList[bankBegin].u.next;
				if (!index)
					MaxScriptVarTerminalError();

				entry = &scrVarGlob.variableList[bankBegin + index];
				newEntryValue = &scrVarGlob.variableList[bankBegin + entry->hash.id];
				iassert((newEntryValue->w.status & VAR_STAT_MASK) == VAR_STAT_FREE);

				next = newEntryValue->u.next;
				scrVarGlob.variableList[bankBegin].u.next = (uint16_t)next;
				scrVarGlob.variableList[bankBegin + next].hash.u.prev = 0;
				newEntryValue->w.status = VAR_STAT_MOVABLE;
				newEntryValue->v.next = entryValue->v.next;
				entryValue->v.next = (uint16_t)index;
			}
		}
		else
		{
			iassert(type == VAR_STAT_MOVABLE || type == VAR_STAT_EXTERNAL);

			if ((entry->w.status & VAR_STAT_MASK) == VAR_STAT_FREE)
			{
				iassert(entry != entryValue);
				newIndex = entry->v.next;
				newEntryValue = entry;
				next = entry->u.next;
				newEntry = &scrVarGlob.variableList[bankBegin + newIndex];
				prev = newEntry->hash.u.prev;
				scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin + prev].hash.id].u.next = (uint16_t)next;
				scrVarGlob.variableList[bankBegin + next].hash.u.prev = (uint16_t)prev;
			}
			else
			{
				newIndex = scrVarGlob.variableList[bankBegin].u.next;
				if (!newIndex)
					MaxScriptVarTerminalError();

				newEntry = &scrVarGlob.variableList[bankBegin + newIndex];
				newEntryValue = &scrVarGlob.variableList[bankBegin + newEntry->hash.id];
				iassert((newEntryValue->w.status & VAR_STAT_MASK) == VAR_STAT_FREE);
				next = newEntryValue->u.next;
				scrVarGlob.variableList[bankBegin].u.next = (uint16_t)next;
				scrVarGlob.variableList[bankBegin + next].hash.u.prev = 0;
			}

			const uint32_t prevSibling = entry->hash.u.prev;
			if (prevSibling)
				scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin + prevSibling].hash.id].nextSibling = (uint16_t)newIndex;

			const uint32_t nextSibling = entryValue->nextSibling;
			if (nextSibling)
				scrVarGlob.variableList[bankBegin + nextSibling].hash.u.prev = (uint16_t)newIndex;

			if (type == VAR_STAT_MOVABLE)
			{
				prevId = scrVarGlob.variableList[bankBegin + entryValue->v.next].hash.id;
				iassert((scrVarGlob.variableList[bankBegin + prevId].w.status & VAR_STAT_MASK) == VAR_STAT_MOVABLE || (scrVarGlob.variableList[bankBegin + prevId].w.status & VAR_STAT_MASK) == VAR_STAT_HEAD);

				while (scrVarGlob.variableList[bankBegin + prevId].v.next != index)
				{
					prevId = scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin + prevId].v.next].hash.id;
					iassert((scrVarGlob.variableList[bankBegin + prevId].w.status & VAR_STAT_MASK) == VAR_STAT_MOVABLE || (scrVarGlob.variableList[bankBegin + prevId].w.status & VAR_STAT_MASK) == VAR_STAT_HEAD);
				}
				scrVarGlob.variableList[bankBegin + prevId].v.next = (uint16_t)newIndex;
			}
			else
			{
				iassert(type == VAR_STAT_EXTERNAL);
				entryValue->v.next = (uint16_t)newIndex;
			}

			id = newEntry->hash.id;
			newEntry->hash.u.prev = entry->hash.u.prev;
			newEntry->hash.id = entry->hash.id;
			entry->hash.id = id;
			newEntryValue->w.status = VAR_STAT_HEAD;
			newEntryValue->v.next = (uint16_t)index;
		}
	}

	iassert(entry == &scrVarGlob.variableList[bankBegin + index]);
	iassert(newEntryValue == &scrVarGlob.variableList[bankBegin + entry->hash.id]);
	iassert((newEntryValue->w.type & VAR_MASK) == VAR_UNDEFINED);

	newEntryValue->w.status &= 0xFF;
	newEntryValue->w.name |= name << VAR_NAME_BITS;

	iassert(entry->hash.id > 0 && entry->hash.id < VARIABLELIST_CHILD_SIZE);

	const uint32_t listIndex = bankBegin + entry->hash.id;

	SCR_DEV_COUNT(++scrVarDev.totalObjectRefCount);

	if (scrVarDebugPub)
	{
		iassert(!scrVarDebugPub->leakCount[listIndex]);
		++scrVarDebugPub->leakCount[listIndex];
	}

	SCR_DEV_COUNT(++scrVarDev.numScriptValues);

	iassert(scrVarDev.varUsagePos);

	if (scrVarDebugPub)
	{
		iassert(!scrVarDebugPub->varUsage[listIndex]);
		scrVarDebugPub->varUsage[listIndex] = scrVarDev.varUsagePos;
	}

	++scrVarPub.numChildVariables[Scr_GetChildBankIndex(bankBegin)];

	parentValue = &scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN];
	iassert((parentValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert(IsObject(parentValue));
	if ((parentValue->w.type & VAR_MASK) == VAR_ARRAY)
	{
		++parentValue->u.o.u.size;
		const VariableValue value = Scr_GetArrayIndexValue(name);
		AddRefToValue(value.type, value.u);
	}
	return index;
}

// jb_mp_s: 0x10231BE0
static uint32_t  GetNewVariableIndexInternal2(uint32_t parentId, uint32_t name, uint32_t index)
{
	VariableValueInternal *parentValue;
	VariableValueInternal *entry;
	uint32_t siblingId;
	uint32_t siblingIndex;
	uint32_t id;

	index = GetNewVariableIndexInternal3(parentId, name, index);
	parentValue = &scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN];
	iassert((parentValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
	entry = &scrVarGlob.variableList[bankBegin + index];
	id = entry->hash.id;
	siblingId = parentValue->nextSibling;
	if (siblingId)
	{
		const VariableValueInternal *siblingValue = &scrVarGlob.variableList[bankBegin + siblingId];
		iassert((siblingValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
		iassert(!IsObject(siblingValue));
		siblingIndex = FindChildIndex(parentId, siblingValue->w.name >> VAR_NAME_BITS);
		iassert(siblingIndex);
		scrVarGlob.variableList[bankBegin + siblingIndex].hash.u.prev = (uint16_t)index;
	}
	else
	{
		siblingIndex = 0;
		scrVarGlob.variableList[parentValue->v.index + VARIABLELIST_PARENT_BEGIN].hash.u.prev = (uint16_t)id;
	}
	parentValue->nextSibling = (uint16_t)id;
	entry->hash.u.prev = 0;
	scrVarGlob.variableList[bankBegin + id].nextSibling = (uint16_t)siblingIndex;
	return index;
}

// jb_mp_s: 0x10231B40
static uint32_t  GetNewVariableIndexReverseInternal2(uint32_t parentId, uint32_t name, uint32_t index)
{
	VariableValueInternal *parentValue;
	VariableValueInternal *parent;
	uint32_t siblingIndex;
	uint32_t id;

	index = GetNewVariableIndexInternal3(parentId, name, index);
	parentValue = &scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN];
	iassert(((parentValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL));
	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
	VariableValueInternal *entry = &scrVarGlob.variableList[bankBegin + index];
	id = entry->hash.id;
	parent = &scrVarGlob.variableList[parentValue->v.index + VARIABLELIST_PARENT_BEGIN];
	const uint32_t lastId = parent->hash.u.prev;
	if (lastId)
	{
		VariableValueInternal *siblingValue = &scrVarGlob.variableList[bankBegin + lastId];
		iassert(!IsObject(siblingValue));
		siblingValue->nextSibling = (uint16_t)index;
		siblingIndex = FindChildIndex(parentId, siblingValue->w.name >> VAR_NAME_BITS);
		iassert(siblingIndex);
	}
	else
	{
		siblingIndex = 0;
		parentValue->nextSibling = (uint16_t)id;
	}
	parent->hash.u.prev = (uint16_t)id;
	entry->hash.u.prev = (uint16_t)siblingIndex;
	scrVarGlob.variableList[bankBegin + id].nextSibling = 0;
	return index;
}

static uint32_t  GetNewVariableIndexInternal(uint32_t parentId, uint32_t name)
{
	iassert(!FindChildIndex(parentId, name));
	return GetNewVariableIndexInternal2(parentId, name, Scr_GetVariableHash(parentId, name));
}

static uint32_t  GetNewVariableIndexReverseInternal(uint32_t parentId, uint32_t name)
{
	iassert(!FindChildIndex(parentId, name));
	return GetNewVariableIndexReverseInternal2(parentId, name, Scr_GetVariableHash(parentId, name));
}

static void  MakeVariableExternal(uint32_t index, uint32_t parentId)
{
	VariableValueInternal *parentValue = &scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN];
	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
	VariableValueInternal *entry;
	VariableValueInternal *entryValue;
	VariableValueInternal *oldEntry;
	VariableValueInternal *oldEntryValue;
	uint32_t oldPrevSiblingIndex;
	uint32_t nextSiblingIndex;
	uint32_t prevSiblingIndex;
	uint32_t oldIndex;
	Variable tempEntry;
	Variable *prev;

	entry = &scrVarGlob.variableList[bankBegin + index];
	entryValue = &scrVarGlob.variableList[bankBegin + entry->hash.id];
	iassert((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_MOVABLE || (entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_HEAD);
	iassert(!IsObject(entryValue));

	if ((parentValue->w.type & VAR_MASK) == VAR_ARRAY)
	{
		--parentValue->u.o.u.size;
		const VariableValue value = Scr_GetArrayIndexValue(entryValue->w.name >> VAR_NAME_BITS);
		RemoveRefToValueInternal(value.type, value.u);
	}

	if ((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_HEAD)
	{

		oldIndex = entryValue->v.next;
		oldEntry = &scrVarGlob.variableList[bankBegin + oldIndex];
		oldEntryValue = &scrVarGlob.variableList[bankBegin + oldEntry->hash.id];

		if (oldEntry != entry)
		{
			iassert((oldEntryValue->w.status & VAR_STAT_MASK) == VAR_STAT_MOVABLE);
			oldEntryValue->w.status &= ~VAR_STAT_MASK;
			oldEntryValue->w.status |= VAR_STAT_HEAD;
			prevSiblingIndex = entry->hash.u.prev;
			nextSiblingIndex = entryValue->nextSibling;
			oldPrevSiblingIndex = oldEntry->hash.u.prev;
			const uint32_t oldNextSiblingIndex = oldEntryValue->nextSibling;
			if (oldNextSiblingIndex)
				scrVarGlob.variableList[bankBegin + oldNextSiblingIndex].hash.u.prev = (uint16_t)index;
			if (oldPrevSiblingIndex)
				scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin + oldPrevSiblingIndex].hash.id].nextSibling = (uint16_t)index;
			if (nextSiblingIndex)
				scrVarGlob.variableList[bankBegin + nextSiblingIndex].hash.u.prev = (uint16_t)oldIndex;
			if (prevSiblingIndex)
				scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin + prevSiblingIndex].hash.id].nextSibling = (uint16_t)oldIndex;
			tempEntry = entry->hash;
			entry->hash = oldEntry->hash;
			oldEntry->hash = tempEntry;
			index = oldIndex;
		}
	}
	else
	{

		oldEntry = entry;
		oldEntryValue = entryValue;
		do
		{
			iassert((oldEntryValue->w.status & VAR_STAT_MASK) == VAR_STAT_MOVABLE || (oldEntryValue->w.status & VAR_STAT_MASK) == VAR_STAT_HEAD);
			prev = &oldEntry->hash;
			oldEntry = &scrVarGlob.variableList[bankBegin + oldEntryValue->v.next];
			oldEntryValue = &scrVarGlob.variableList[bankBegin + oldEntry->hash.id];
		} while (oldEntry != entry);
		scrVarGlob.variableList[bankBegin + prev->id].v.next = entryValue->v.next;
	}

	iassert(entryValue == &scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin + index].hash.id]);
	entryValue->w.status |= VAR_STAT_EXTERNAL;
	entryValue->v.next = (uint16_t)index;
}

static void  FreeChildValue(uint32_t parentId, uint32_t id)
{
	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
	VariableValueInternal *parentValue;
	VariableValueInternal *entry;
	VariableValueInternal *entryValue;
	uint32_t nextSiblingIndex;
	uint32_t prevSiblingIndex;
	uint32_t index;

	iassert(id > 0 && id < VARIABLELIST_CHILD_SIZE);

	entryValue = &scrVarGlob.variableList[bankBegin + id];

	iassert((entryValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert(!IsObject(entryValue));
	iassert(scrVarGlob.variableList[bankBegin + entryValue->v.index].hash.id == id);

	const VariableUnion u = entryValue->u.u;
	const uint32_t refType = (entryValue->w.status & VAR_MASK) - VAR_BEGIN_REF;
	if (refType < VAR_END_REF - VAR_BEGIN_REF)
	{
		if (!refType)
			RemoveRefToObject(u.pointerValue);
		else if (refType <= 2)
			SL_RemoveRefToString(u.stringValue);
		else
			RemoveRefToVector(u.vectorValue);
	}

	const uint32_t listIndex = bankBegin + id;

	SCR_DEV_COUNT(--scrVarDev.totalObjectRefCount);

	if (scrVarDebugPub)
	{
		iassert(scrVarDebugPub->leakCount[listIndex]);
		scrVarDebugPub->leakCount[listIndex]--;
		iassert(!scrVarDebugPub->leakCount[listIndex]);
	}

	SCR_DEV_COUNT(--scrVarDev.numScriptValues);

	if (scrVarDebugPub)
	{
		iassert(scrVarDebugPub->varUsage[listIndex]);
		scrVarDebugPub->varUsage[listIndex] = 0;
	}

	--scrVarPub.numChildVariables[Scr_GetChildBankIndex(bankBegin)];

	index = entryValue->v.next;
	entry = &scrVarGlob.variableList[bankBegin + index];

	iassert(entry->hash.id == id);

	nextSiblingIndex = entryValue->nextSibling;
	prevSiblingIndex = entry->hash.u.prev;

	if (prevSiblingIndex)
	{
		scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin + prevSiblingIndex].hash.id].nextSibling = (uint16_t)nextSiblingIndex;
	}
	else
	{
		iassert(!scrVarGlob.variableList[bankBegin].hash.id);
		parentValue = &scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN];
		parentValue->nextSibling = scrVarGlob.variableList[bankBegin + nextSiblingIndex].hash.id;
	}
	if (nextSiblingIndex)
	{
		scrVarGlob.variableList[bankBegin + nextSiblingIndex].hash.u.prev = (uint16_t)prevSiblingIndex;
	}
	else
	{
		iassert(!scrVarGlob.variableList[bankBegin].hash.id);
		parentValue = &scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN];
		scrVarGlob.variableList[parentValue->v.index + VARIABLELIST_PARENT_BEGIN].hash.u.prev = scrVarGlob.variableList[bankBegin + prevSiblingIndex].hash.id;
	}
	entryValue->w.status = 0;
	entryValue->u = 0;
	entryValue->u.next = scrVarGlob.variableList[bankBegin].u.next;
	entry->hash.u.prev = 0;
	scrVarGlob.variableList[bankBegin + scrVarGlob.variableList[bankBegin].u.next].hash.u.prev = (uint16_t)index;
	scrVarGlob.variableList[bankBegin].u.next = (uint16_t)index;
}

static void  ClearObjectInternal(uint32_t parentId)
{
	VariableValueInternal *parentValue;
	uint32_t nextSibling;
	uint32_t nextId;
	uint32_t id;

	parentValue = &scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN];
	iassert(IsObject(parentValue));

	const uint16_t firstId = parentValue->nextSibling;
	if (firstId)
	{
		const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
		const VariableValueInternal *entryValue = &scrVarGlob.variableList[bankBegin + firstId];
		iassert(!IsObject(entryValue));

		nextSibling = FindChildIndex(parentId, entryValue->w.name >> VAR_NAME_BITS);
		iassert(nextSibling);

		do
		{
			id = scrVarGlob.variableList[nextSibling + bankBegin].hash.id;
			MakeVariableExternal(nextSibling, parentId);
			nextSibling = scrVarGlob.variableList[id + bankBegin].nextSibling;
		} while (nextSibling);

		nextId = parentValue->nextSibling;

		do
		{
			id = nextId;
			nextSibling = scrVarGlob.variableList[nextId + bankBegin].nextSibling;
			nextId = scrVarGlob.variableList[nextSibling + bankBegin].hash.id;
			FreeChildValue(parentId, id);
		} while (nextSibling);
	}
}

static uint32_t  GetNewArrayVariableIndex(uint32_t parentId, uint32_t unsignedValue)
{
	iassert(IsValidArrayIndex(unsignedValue));

	return GetNewVariableIndexInternal(parentId, (unsignedValue + MAX_ARRAYINDEX) & VAR_NAME_LOW_MASK);
}

void  RemoveArrayVariable(uint32_t parentId, uint32_t unsignedValue)
{
	iassert(IsValidArrayIndex(unsignedValue));

	RemoveVariable(parentId, (unsignedValue + MAX_ARRAYINDEX) & VAR_NAME_LOW_MASK);
}

// jb_mp_s: 0x10231FA0
// Each key goes in front of the ones before it, so the copy lists its keys in the opposite order.
static void  CopyArray(uint32_t parentId, uint32_t newParentId)
{
	const VariableValueInternal *parentValue = &scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN];
	iassert(IsObject(parentValue));
	iassert((parentValue->w.type & VAR_MASK) == VAR_ARRAY);

	uint32_t id = FindFirstSibling(parentId);
	if (!id)
		return;

	const uint32_t newBankBegin = Scr_GetChildBankBegin(newParentId);
	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);

	while (1)
	{
		const VariableValueInternal *entryValue = &scrVarGlob.variableList[bankBegin + id];
		iassert(!IsObject(entryValue));

		const uint32_t type = entryValue->w.type & VAR_MASK;
		const uint32_t newId = scrVarGlob.variableList[newBankBegin + GetNewVariableIndexInternal(newParentId, entryValue->w.name >> VAR_NAME_BITS)].hash.id;
		VariableValueInternal *newEntryValue = &scrVarGlob.variableList[newBankBegin + newId];

		iassert((newEntryValue->w.type & VAR_MASK) == VAR_UNDEFINED);

		newEntryValue->w.type |= type;

		if (type != VAR_POINTER)
		{
			iassert(type != VAR_STACK);
			newEntryValue->u.u = entryValue->u.u;
			AddRefToValue(type, entryValue->u.u);
		}
		else if ((scrVarGlob.variableList[entryValue->u.u.pointerValue + VARIABLELIST_PARENT_BEGIN].w.type & VAR_MASK) == VAR_ARRAY)
		{
			const uint32_t arrayId = Scr_AllocArray();
			newEntryValue->u.u.pointerValue = arrayId;
			CopyArray(entryValue->u.u.pointerValue, arrayId);
		}
		else
		{
			newEntryValue->u.u.pointerValue = entryValue->u.u.pointerValue;
			AddRefToObject(entryValue->u.u.pointerValue);
		}

		const uint32_t nextSibling = entryValue->nextSibling;
		if (!nextSibling)
			break;
		id = scrVarGlob.variableList[bankBegin + nextSibling].hash.id;
	}
}

// jb_mp_s: 0x102332D0
static void  Scr_CastWeakerPair(VariableValue* value1, VariableValue* value2)
{
	int type1;
	float* tempVector;
	float* tempVectora;
	float* tempVectorb;
	float* tempVectorc;
	int type2;

	type1 = value1->type;
	type2 = value2->type;

	if (type1 != type2)
	{
		if (type1 == VAR_FLOAT && type2 == VAR_INTEGER)
		{
			value2->type = VAR_FLOAT;
			value2->u.floatValue = (float)value2->u.intValue;
			return;
		}
		if (type1 == VAR_INTEGER && type2 == VAR_FLOAT)
		{
			value1->type = VAR_FLOAT;
			value1->u.floatValue = (float)value1->u.intValue;
			return;
		}
		if (type1 == VAR_VECTOR)
		{
			if (type2 == VAR_FLOAT)
			{
				tempVector = Scr_AllocVector();
				tempVector[0] = value2->u.floatValue;
				tempVector[1] = value2->u.floatValue;
				tempVector[2] = value2->u.floatValue;
				value2->u.vectorValue = tempVector;
				value2->type = VAR_VECTOR;
				return;
			}
			if (type2 == VAR_INTEGER)
			{
				tempVectora = Scr_AllocVector();
				tempVectora[0] = (float)value2->u.intValue;
				tempVectora[1] = (float)value2->u.intValue;
				tempVectora[2] = (float)value2->u.intValue;
				value2->u.vectorValue = tempVectora;
				value2->type = VAR_VECTOR;
				return;
			}
		}
		if (type2 != VAR_VECTOR)
			goto LABEL_18;
		if (type1 == VAR_FLOAT)
		{
			tempVectorb = Scr_AllocVector();
			tempVectorb[0] = value1->u.floatValue;
			tempVectorb[1] = value1->u.floatValue;
			tempVectorb[2] = value1->u.floatValue;
			value1->u.vectorValue = tempVectorb;
			value1->type = VAR_VECTOR;
			return;
		}
		if (type1 == VAR_INTEGER)
		{
			tempVectorc = Scr_AllocVector();
			tempVectorc[0] = (float)value1->u.intValue;
			tempVectorc[1] = (float)value1->u.intValue;
			tempVectorc[2] = (float)value1->u.intValue;
			value1->u.vectorValue = tempVectorc;
			value1->type = VAR_VECTOR;
		}
		else
		{
		LABEL_18:
			Scr_UnmatchingTypesError(value1, value2);
		}
	}
}

// jb_mp_s: 0x10233190
static void  Scr_CastWeakerStringPair(VariableValue* value1, VariableValue* value2)
{
	const Vartype_t type1 = value1->type;
	const Vartype_t type2 = value2->type;

	if (type1 == type2)
	{
		return;
	}

	if (type1 < type2)
	{
		switch (type1)
		{
		case VAR_STRING:
			switch (type2)
			{
			case VAR_VECTOR:
			{
				const float *vectorValue = value2->u.vectorValue;
				value2->type = VAR_STRING;
				value2->u.stringValue = SL_GetStringForVector(vectorValue);
				RemoveRefToVector(vectorValue);
				return;
			}
			case VAR_FLOAT:
				value2->type = VAR_STRING;
				value2->u.stringValue = SL_GetStringForFloat(value2->u.floatValue);
				return;
			case VAR_INTEGER:
				value2->type = VAR_STRING;
				value2->u.stringValue = SL_GetStringForInt(value2->u.intValue);
				return;
			}
			[[fallthrough]];
		case VAR_FLOAT:
			if (type2 == VAR_INTEGER)
			{
				value2->type = VAR_FLOAT;
				value2->u.floatValue = (float)value2->u.intValue;
				return;
			}
			[[fallthrough]];
		default:
			Scr_UnmatchingTypesError(value1, value2);
			return;
		}
	}

	switch (type2)
	{
	case VAR_STRING:
		switch (type1)
		{
		case VAR_VECTOR:
		{
			const float *vectorValue = value1->u.vectorValue;
			value1->type = VAR_STRING;
			value1->u.stringValue = SL_GetStringForVector(vectorValue);
			RemoveRefToVector(vectorValue);
			return;
		}
		case VAR_FLOAT:
			value1->type = VAR_STRING;
			value1->u.stringValue = SL_GetStringForFloat(value1->u.floatValue);
			return;
		case VAR_INTEGER:
			value1->type = VAR_STRING;
			value1->u.stringValue = SL_GetStringForInt(value1->u.intValue);
			return;
		}
		[[fallthrough]];
	case VAR_FLOAT:
		if (type1 == VAR_INTEGER)
		{
			value1->type = VAR_FLOAT;
			value1->u.floatValue = (float)value1->u.intValue;
			return;
		}
		[[fallthrough]];
	default:
		Scr_UnmatchingTypesError(value1, value2);
		return;
	}
}
static float  Scr_GetEndonUsage(uint32_t parentId)
{
	VariableValueInternal_u Object;
	uint32_t id;

	VariableValueInternal *parentValue = &scrVarGlob.variableList[parentId + 1];

	iassert((parentValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(IsObject(parentValue));

	id = FindObjectVariable(scrVarPub.pauseArrayId, parentId);
	if (!id)
		return 0.0f;
	Object = FindObject(scrVarPub.pauseArrayId, id);
	return Scr_GetObjectUsage(Object.u.stringValue);
}

static float  Scr_GetThreadUsage(const VariableStackBuffer* stackBuf, float* endonUsage)
{
	const char* buf;
	const char* bufa;
	uint32_t localId;
	int size;
	float usage;
	VariableUnion u;

	size = stackBuf->size;
	buf = &stackBuf->buf[SCR_STACK_VALUE_SIZE * size];
	usage = Scr_GetObjectUsage(stackBuf->localId);
	*endonUsage = Scr_GetEndonUsage(stackBuf->localId);
	localId = stackBuf->localId;
	while (size)
	{
		bufa = buf - sizeof(VariableUnion);
		memcpy(&u, bufa, sizeof(VariableUnion));
		buf = bufa - 1;
		--size;
		if (*buf == 7)
		{
			localId = GetParentLocalId(localId);
			usage = Scr_GetObjectUsage(localId) + usage;
			*endonUsage = Scr_GetEndonUsage(localId) + *endonUsage;
		}
		else
		{
			usage = Scr_GetEntryUsage(*buf, u) + usage;
		}
	}
	return usage;
}

static void  SafeRemoveArrayVariable(uint32_t parentId, uint32_t unsignedValue)
{
	iassert(IsValidArrayIndex(unsignedValue));

	SafeRemoveVariable(parentId, (unsignedValue + MAX_ARRAYINDEX) & VAR_NAME_LOW_MASK);
}

static VariableValue  Scr_EvalVariableEntityField(uint32_t entId, uint32_t fieldName)
{
	VariableValueInternal* entValue;
	uint32_t fieldId;
	VariableValue valuea;
	VariableUnion id;

	entValue = &scrVarGlob.variableList[entId + VARIABLELIST_PARENT_BEGIN];

	iassert((entValue->w.type & VAR_MASK) == VAR_ENTITY);
	iassert((entValue->w.classnum >> VAR_NAME_BITS) < CLASS_NUM_COUNT);

	const uint32_t classFieldsId = g_classMap[entValue->w.status >> 8].id;
	fieldId = FindArrayVariable(classFieldsId, fieldName);
	if (fieldId)
	{
		valuea = GetEntityFieldValue(entValue->w.status >> 8, entValue->u.o.u.entnum, scrVarGlob.variableList[Scr_GetChildBankBegin(classFieldsId) + fieldId].u.u.entityOffset);
		if (valuea.type == VAR_POINTER)
		{
			if ((scrVarGlob.variableList[valuea.u.pointerValue + 1].w.type & VAR_MASK) == VAR_ARRAY)
			{
				if (scrVarGlob.variableList[valuea.u.pointerValue + 1].u.next)
				{
					id.pointerValue = valuea.u.pointerValue;
					RemoveRefToObject(valuea.u.pointerValue);
					valuea.u.pointerValue = Scr_AllocArray();
					CopyArray(id.pointerValue, valuea.u.pointerValue);
				}
				return valuea;
			}
			else
			{
				return valuea;
			}
		}
		else
		{
			return valuea;
		}
	}
	else
	{
		valuea.type = VAR_UNDEFINED;
		return valuea;
	}
}

static void  Scr_ClearThread(uint32_t parentId)
{
	VariableValueInternal* parentValue;

	iassert(parentId);

	parentValue = &scrVarGlob.variableList[parentId + 1];

	iassert((parentValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
	iassert(((parentValue->w.type & VAR_MASK) >= VAR_THREAD) && ((parentValue->w.type & VAR_MASK) <= VAR_CHILD_THREAD));
	iassert(!scrVarPub.stackArrayId || !FindObjectVariable(scrVarPub.stackArrayId, parentId));

	if (parentValue->nextSibling)
		ClearObjectInternal(parentId);

	RemoveRefToObject(parentValue->u.o.u.size);
}

static void CopyEntity(uint32_t parentId, uint32_t newParentId)
{
	VariableValueInternal *parentValue;
	VariableValueInternal *entryValue;
	uint32_t name;
	VariableValueInternal *newEntryValue;

	iassert(parentId);
	iassert(newParentId);

	parentValue = &scrVarGlob.variableList[parentId + VARIABLELIST_PARENT_BEGIN];

	iassert((parentValue->w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert(IsObject(parentValue));
	iassert((parentValue->w.type & VAR_MASK) == VAR_ENTITY);
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + newParentId].w.status & VAR_STAT_MASK) == VAR_STAT_EXTERNAL);
	iassert(IsObject(&scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + newParentId]));
	iassert((scrVarGlob.variableList[VARIABLELIST_PARENT_BEGIN + newParentId].w.type & VAR_MASK) == VAR_ENTITY);

	const uint32_t bankBegin = Scr_GetChildBankBegin(parentId);
	const uint32_t newBankBegin = Scr_GetChildBankBegin(newParentId);

	for (uint32_t id = FindFirstSibling(parentId); id; id = FindNextSibling(bankBegin, id))
	{
		entryValue = &scrVarGlob.variableList[bankBegin + id];

		iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE && (entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_EXTERNAL);
		iassert((entryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE);
		iassert(!IsObject(entryValue));

		name = entryValue->w.name >> VAR_NAME_BITS;
		{
			iassert(!FindVariableIndexInternal(newParentId, name));
			newEntryValue = &scrVarGlob.variableList[newBankBegin + GetVariable(newParentId, name)];
			iassert((newEntryValue->w.status & VAR_STAT_MASK) != VAR_STAT_FREE && (newEntryValue->w.status & VAR_STAT_MASK) != VAR_STAT_EXTERNAL);
			iassert((newEntryValue->w.type & VAR_MASK) == VAR_UNDEFINED);
			int type = entryValue->w.status & VAR_MASK;
			iassert(!(newEntryValue->w.type & VAR_MASK));
			newEntryValue->w.status |= type;
			iassert((newEntryValue->w.name >> VAR_NAME_BITS) == name);
			newEntryValue->u.u = entryValue->u.u;
			AddRefToValue(type, newEntryValue->u.u);
		}
	}
}

void Scr_CopyEntityNum(int fromEntnum, int toEntnum, uint32_t classnum)
{
	uint32_t entID;

	entID = FindEntityId(fromEntnum, classnum);
	if (entID && FindFirstSibling(entID))
	{
		iassert(!FindEntityId(toEntnum, classnum));
		CopyEntity(entID, Scr_GetEntityId(toEntnum, classnum));
	}
}

void __cdecl Scr_FreeExtArray(uint32_t id)
{
    RemoveRefToObject(id);
}
