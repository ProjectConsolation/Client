#include <universal/q_shared.h>
#include "scr_stringlist.h"

#include <string.h>
#include <universal/assertive.h>
#include <win32/win_local.h>
#include <qcommon/qcommon.h>

#include "scr_memorytree.h"
#include "scr_variable.h"

#include "scr_vm.h"
#include "scr_animtree.h"
#include "scr_parser.h"
#include "scr_main.h"
#include <universal/com_memory.h>
#include <universal/com_files.h>
#include "scr_parsetree.h"
#include <qcommon/threads.h>
#include "scr_compiler.h"
#include <setjmp.h>
#include <Windows.h>
#include <mutex>

static void SL_InitCheckLeaks();

static int SL_GetRefStringLen(RefString* refString);

scrStringDebugGlob_t* scrStringDebugGlob;
static scrStringDebugGlob_t scrStringDebugGlobBuf;
static scrStringGlob_t scrStringGlob;

#define SCR_SYS_GAME 1

static uint32_t __cdecl GetHashCode(const char *str, uint32_t len)
{
	if (len < 0x100)
	{
		uint32_t hash = 0;
		while (len)
		{
			hash = *str++ + 31 * hash;
			--len;
		}
		return hash % (STRINGLIST_SIZE - 1) + 1;
	}

	return (len >> 2) % (STRINGLIST_SIZE - 1) + 1;
}

uint32_t __cdecl Scr_AllocString(char *s, int sys)
{
	iassert(sys == SCR_SYS_GAME);
	return SL_GetString(s, 1);
}

void SL_Init()
{
	iassert(!scrStringGlob.inited);

	MT_Init();

	Sys_EnterCriticalSection(CRITSECT_SCRIPT_STRING);

	scrStringGlob.hashTable[0].status_next = 0;
	uint32_t prev = 0;
	for (uint32_t hash = 1; hash < STRINGLIST_SIZE; ++hash)
	{
		iassert(!(hash & HASH_STAT_MASK));
		HashEntry *entry = &scrStringGlob.hashTable[hash];
		entry->status_next = HASH_STAT_FREE;
		scrStringGlob.hashTable[prev].status_next |= hash;
		entry->u.prev = prev;
		prev = hash;
	}

	scrStringGlob.hashTable[0].u.prev = prev;
	SL_InitCheckLeaks();
	scrStringGlob.inited = 1;
	Sys_LeaveCriticalSection(CRITSECT_SCRIPT_STRING);
}

static void SL_InitCheckLeaks()
{
	iassert(!scrStringDebugGlob);

	scrStringDebugGlob = &scrStringDebugGlobBuf;
	Com_Memset(&scrStringDebugGlobBuf, 0, 0x40000);
	scrStringDebugGlob->totalRefCount = 0;
}

int SL_IsString(const char *str)
{
	return (uintptr_t)(str - scrMemTreePub.mt_buffer) <= sizeof(scrMemTreeGlob.nodes) - 1;
}

static uint32_t SL_ConvertFromRefString(RefString *refString)
{
	return ((char *)refString - scrMemTreePub.mt_buffer) / MT_NODE_SIZE;
}

static void SL_AddUserInternal(RefString* refStr, uint32_t user)
{
	if (user)
	{
		const int userBits = user << 16;
		int oldData;
		do
			oldData = refStr->data;
		while (InterlockedCompareExchange(&refStr->data, oldData | userBits, oldData) != oldData);

		if (oldData & userBits)
			return;
	}

	if (scrStringDebugGlob)
	{
		int str = SL_ConvertFromRefString(refStr);
		iassert((scrStringDebugGlob->refCount[str] < 65536));
		iassert((scrStringDebugGlob->refCount[str] >= 0));

		InterlockedIncrement(&scrStringDebugGlob->totalRefCount);
		InterlockedIncrement(&scrStringDebugGlob->refCount[str]);
	}

	InterlockedIncrement(&refStr->data);
}

void SL_AddRefToString(uint32_t stringValue)
{
	if (scrStringDebugGlob)
	{
		iassert(scrStringDebugGlob->refCount[stringValue]);
		iassert((scrStringDebugGlob->refCount[stringValue] < 65536));

		InterlockedIncrement(&scrStringDebugGlob->totalRefCount);
		InterlockedIncrement(&scrStringDebugGlob->refCount[stringValue]);
	}

	RefString* refStr = GetRefString(stringValue);
	InterlockedIncrement(&refStr->data);

	iassert(refStr->refCount);
}

void SL_CheckExists(uint32_t stringValue)
{
	iassert(!scrStringDebugGlob || scrStringDebugGlob->refCount[stringValue]);
}

static void SL_CheckLeaks()
{
	if (scrStringDebugGlob)
	{
		if (!scrStringDebugGlob->ignoreLeaks)
		{
			for (int i = 1; i < 65536; ++i)
			{
				iassert(!scrStringDebugGlob->refCount[i]);
			}
			iassert((!scrStringDebugGlob->totalRefCount));
		}
		scrStringDebugGlob = NULL;
	}
}

void SL_Shutdown()
{
	if (scrStringGlob.inited)
	{
		scrStringGlob.inited = 0;
		SL_CheckLeaks();
	}
}

void SL_ShutdownSystem(uint32_t user)
{
	iassert(user);

	Sys_EnterCriticalSection(CRITSECT_SCRIPT_STRING);

	for (uint32_t hash = 1; hash < STRINGLIST_SIZE; ++hash)
	{
		do
		{
			if ((scrStringGlob.hashTable[hash].status_next & HASH_STAT_MASK) == 0)
				break;

			RefString* refStr = GetRefString(scrStringGlob.hashTable[hash].u.prev);

			if (((uint8_t)user & refStr->user) == 0)
				break;

			refStr->user &= ~user;

			scrStringGlob.nextFreeEntry = 0;
			SL_RemoveRefToString(scrStringGlob.hashTable[hash].u.prev);
		} while (scrStringGlob.nextFreeEntry);
	}

	Sys_LeaveCriticalSection(CRITSECT_SCRIPT_STRING);
}

int SL_IsLowercaseString(uint32_t stringValue)
{
	iassert(stringValue);

	for (const char* str = SL_ConvertToString(stringValue); *str; ++str)
	{
		int cmp = *str;
		if (cmp != (char)tolower(cmp))
		{
			return 0;
		}
	}

	return 1;
}

void SL_TransferSystem(uint32_t from, uint32_t to)
{
	iassert(from);
	iassert(to);

	Sys_EnterCriticalSection(CRITSECT_SCRIPT_STRING);

	for (uint32_t hash = 1; hash < STRINGLIST_SIZE; ++hash)
	{
		const HashEntry *entry = &scrStringGlob.hashTable[hash];
		if ((entry->status_next & HASH_STAT_MASK) != 0)
		{
			RefString* refStr = GetRefString(entry->u.prev);
			if (((uint8_t)from & refStr->user) != 0)
			{
				refStr->user = (refStr->user & ~from) | to;
			}
		}
	}

	Sys_LeaveCriticalSection(CRITSECT_SCRIPT_STRING);
}

uint32_t SL_GetString_(const char* str, uint32_t user, mtType_t type)
{
	const uint32_t len = (uint32_t)strlen(str);
	return SL_GetStringOfSize(str, user, len + 1, type);
}

uint32_t SL_GetStringOfSize(const char* str, uint32_t user, uint32_t len, mtType_t type)
{
	iassert(str);

	uint32_t hash = GetHashCode(str, len);

	HashEntry *entry = &scrStringGlob.hashTable[hash];

	Sys_EnterCriticalSection(CRITSECT_SCRIPT_STRING);

	RefString* refStr = NULL;

	uint32_t stringValue = 0;

	uint32_t prev;
	uint32_t next;
	uint32_t newIndex;

	HashEntry *newEntry;

	if ((entry->status_next & HASH_STAT_MASK) == HASH_STAT_HEAD)
	{
		refStr = GetRefString(entry->u.prev);

		if (refStr->byteLen == (uint8_t)len && !memcmp(refStr->str, str, len))
		{
			SL_AddUserInternal(refStr, user);

			iassert((entry->status_next & HASH_STAT_MASK) != HASH_STAT_FREE);

			stringValue = entry->u.prev;

			iassert(refStr->str == SL_ConvertToString(stringValue));

			Sys_LeaveCriticalSection(CRITSECT_SCRIPT_STRING);
			return stringValue;
		}

		prev = hash;
		newIndex = (uint16_t)entry->status_next;

		for (newEntry = &scrStringGlob.hashTable[newIndex]; newEntry != entry; newEntry = &scrStringGlob.hashTable[newIndex])
		{
			iassert((newEntry->status_next & HASH_STAT_MASK) == HASH_STAT_MOVABLE);

			refStr = GetRefString(newEntry->u.prev);

			if (refStr->byteLen == (uint8_t)len && !memcmp(refStr->str, str, len))
			{
				scrStringGlob.hashTable[prev].status_next = (uint16_t)newEntry->status_next | scrStringGlob.hashTable[prev].status_next & HASH_STAT_MASK;
				newEntry->status_next = (uint16_t)entry->status_next | newEntry->status_next & HASH_STAT_MASK;
				entry->status_next = newIndex | entry->status_next & HASH_STAT_MASK;
				stringValue = newEntry->u.prev;
				newEntry->u.prev = entry->u.prev;
				entry->u.prev = stringValue;
				SL_AddUserInternal(refStr, user);

				iassert((newEntry->status_next & HASH_STAT_MASK) != HASH_STAT_FREE);
				iassert((entry->status_next & HASH_STAT_MASK) != HASH_STAT_FREE);
				iassert(refStr->str == SL_ConvertToString(stringValue));

				Sys_LeaveCriticalSection(CRITSECT_SCRIPT_STRING);
				return stringValue;
			}
			prev = newIndex;
			newIndex = (uint16_t)newEntry->status_next;
		}

		newIndex = scrStringGlob.hashTable[0].status_next;

		if (!newIndex)
		{

			Com_Error(ERR_DROP, "\x15" "exceeded maximum number of script strings (increase STRINGLIST_SIZE)\n");
		}

		stringValue = MT_AllocIndex(len + 4, type);
		newEntry = &scrStringGlob.hashTable[newIndex];
		iassert((newEntry->status_next & HASH_STAT_MASK) == HASH_STAT_FREE);

		uint32_t newNext = (uint16_t)newEntry->status_next;

		scrStringGlob.hashTable[0].status_next = newNext;
		scrStringGlob.hashTable[newNext].u.prev = 0;
		newEntry->status_next = (uint16_t)entry->status_next | HASH_STAT_MOVABLE;
		entry->status_next = (uint16_t)newIndex | entry->status_next & HASH_STAT_MASK;
		newEntry->u.prev = entry->u.prev;
	}
	else
	{
		if ((scrStringGlob.hashTable[hash].status_next & HASH_STAT_MASK) == 0)
		{
			stringValue = MT_AllocIndex(len + 4, type);
			prev = entry->u.prev;
			next = (uint16_t)entry->status_next;

			scrStringGlob.hashTable[prev].status_next = next | scrStringGlob.hashTable[prev].status_next & HASH_STAT_MASK;
			scrStringGlob.hashTable[next].u.prev = prev;
		}
		else
		{
			iassert((entry->status_next & HASH_STAT_MASK) == HASH_STAT_MOVABLE);

			next = (uint16_t)entry->status_next;

			for (prev = next;
				(uint16_t)scrStringGlob.hashTable[prev].status_next != hash;
				prev = (uint16_t)scrStringGlob.hashTable[prev].status_next)
			{
				;
			}

			iassert(prev);

			newIndex = scrStringGlob.hashTable[0].status_next;

			if (!newIndex)
			{

				Com_Error(ERR_DROP, "\x15" "exceeded maximum number of script strings\n");
			}

			stringValue = MT_AllocIndex(len + 4, type);
			newEntry = &scrStringGlob.hashTable[newIndex];

			iassert((newEntry->status_next & HASH_STAT_MASK) == HASH_STAT_FREE);

			uint32_t newNext = (uint16_t)newEntry->status_next;

			scrStringGlob.hashTable[0].status_next = newNext;
			scrStringGlob.hashTable[newNext].u.prev = 0;
			scrStringGlob.hashTable[prev].status_next = newIndex | scrStringGlob.hashTable[prev].status_next & HASH_STAT_MASK;
			newEntry->status_next = next | HASH_STAT_MOVABLE;
			newEntry->u.prev = entry->u.prev;
		}
		iassert(!(hash & HASH_STAT_MASK));
		entry->status_next = hash | HASH_STAT_HEAD;
	}
	iassert(stringValue);
	entry->u.prev = stringValue;

	refStr = GetRefString(stringValue);
	memcpy((uint8_t*)refStr->str, (uint8_t*)str, len);
	refStr->data = ((uint8_t)user << 16) | refStr->data & 0xFF00FFFF;
	iassert(refStr->user == user);
	refStr->data = refStr->data & 0xFFFF0000 | 1;
	refStr->data = (len << 24) | refStr->data & 0xFFFFFF;

	if (scrStringDebugGlob)
	{
		InterlockedIncrement(&scrStringDebugGlob->totalRefCount);
		InterlockedIncrement(&scrStringDebugGlob->refCount[stringValue]);
	}

	iassert((entry->status_next & HASH_STAT_MASK) != HASH_STAT_FREE);
	iassert(refStr->str == SL_ConvertToString(stringValue));

	Sys_LeaveCriticalSection(CRITSECT_SCRIPT_STRING);
	return stringValue;
}

const char* SL_ConvertToString(uint32_t stringValue)
{
	iassert((!stringValue || !scrStringDebugGlob || scrStringDebugGlob->refCount[stringValue]));

	if (stringValue)
	{
		return GetRefString(stringValue)->str;
	}
	else
	{
		return NULL;
	}
}

RefString* GetRefString(uint32_t stringValue)
{
	iassert(stringValue);
	iassert(stringValue * MT_NODE_SIZE < MT_SIZE);

	return (RefString*)(&scrMemTreePub.mt_buffer[MT_NODE_SIZE * stringValue]);
}
RefString* GetRefString(const char* str)
{
	iassert(str >= scrMemTreePub.mt_buffer && str < scrMemTreePub.mt_buffer + MT_SIZE);

	return (RefString*)(str - 4);
}

int SL_GetStringLen(uint32_t stringValue)
{
	iassert(stringValue);
	RefString* refString = GetRefString(stringValue);
	return SL_GetRefStringLen(refString);
}

static uint32_t FindStringOfSize(const char* str, uint32_t len)
{
	uint32_t stringValue = 0;
	iassert(str);
	uint32_t hash = GetHashCode(str, len);

	Sys_EnterCriticalSection(CRITSECT_SCRIPT_STRING);

	HashEntry *entry = &scrStringGlob.hashTable[hash];

	if ((entry->status_next & HASH_STAT_MASK) == HASH_STAT_HEAD)
	{
		RefString *refStr = GetRefString(entry->u.prev);
		if (refStr->byteLen == (uint8_t)len && !memcmp(refStr->str, str, len))
		{
			iassert((entry->status_next & HASH_STAT_MASK) != HASH_STAT_FREE);
			stringValue = entry->u.prev;
			iassert(refStr->str == SL_ConvertToString(stringValue));
			Sys_LeaveCriticalSection(CRITSECT_SCRIPT_STRING);
			return stringValue;
		}
		uint32_t prev = hash;
		uint32_t newIndex = (uint16_t)entry->status_next;
		for (HashEntry *newEntry = &scrStringGlob.hashTable[newIndex];
			newEntry != entry;
			newEntry = &scrStringGlob.hashTable[newIndex])
		{
			iassert((newEntry->status_next & HASH_STAT_MASK) == HASH_STAT_MOVABLE);
			refStr = GetRefString(newEntry->u.prev);

			if (refStr->byteLen == (uint8_t)len && !memcmp(refStr->str, str, len))
			{
				scrStringGlob.hashTable[prev].status_next = (uint16_t)newEntry->status_next | scrStringGlob.hashTable[prev].status_next & HASH_STAT_MASK;
				newEntry->status_next = (uint16_t)entry->status_next | newEntry->status_next & HASH_STAT_MASK;
				entry->status_next = newIndex | entry->status_next & HASH_STAT_MASK;
				stringValue = newEntry->u.prev;
				newEntry->u.prev = entry->u.prev;
				entry->u.prev = stringValue;

				iassert((newEntry->status_next & HASH_STAT_MASK) != HASH_STAT_FREE);
				iassert((entry->status_next & HASH_STAT_MASK) != HASH_STAT_FREE);
				iassert(refStr->str == SL_ConvertToString(stringValue));
				Sys_LeaveCriticalSection(CRITSECT_SCRIPT_STRING);
				return stringValue;
			}
			prev = newIndex;
			newIndex = (uint16_t)newEntry->status_next;
		}
	}
	Sys_LeaveCriticalSection(CRITSECT_SCRIPT_STRING);
	return 0;
}

uint32_t SL_FindString(const char* str)
{
	return FindStringOfSize(str, strlen(str) + 1);
}

void __cdecl SL_TransferRefToUser(uint32_t stringValue, uint32_t user)
{
	LONG Comperand;
	RefString *refStr;
	refStr = GetRefString(stringValue);
	if ((user & refStr->user) != 0)
	{
		iassert(refStr->refCount > 1);

		if (scrStringDebugGlob)
		{
			iassert(scrStringDebugGlob->refCount[stringValue]);

			InterlockedDecrement(&scrStringDebugGlob->totalRefCount);
			InterlockedDecrement(&scrStringDebugGlob->refCount[stringValue]);
		}
		InterlockedDecrement(&refStr->data);
	}
	else
	{
		do
			Comperand = refStr->data;
		while (InterlockedCompareExchange(&refStr->data, Comperand | (user << 16), Comperand) != Comperand);
	}
}

uint32_t SL_GetStringForVector(const float* v)
{
	char tempString[128];

	sprintf(tempString, "(%g, %g, %g)", *v, v[1], v[2]);
	return SL_GetString_(tempString, 0, MT_TYPE_SCRIPT_STRING);
}

uint32_t SL_GetStringForInt(int i)
{
	char tempString[128];

	sprintf(tempString, "%i", i);
	return SL_GetString_(tempString, 0, MT_TYPE_SCRIPT_STRING);
}

uint32_t SL_GetStringForFloat(float f)
{
	char tempString[128];

	sprintf(tempString, "%g", f);
	return SL_GetString_(tempString, 0, MT_TYPE_SCRIPT_STRING);
}

uint32_t SL_GetString(const char* str, uint32_t user)
{
	return SL_GetString_(str, user, MT_TYPE_EXTERNAL);
}

static int SL_GetRefStringLen(RefString* refString)
{
	int len = (refString->byteLen - 1) & 0xFF;

	while (refString->str[len])
		len += 256;

	iassert((uintptr_t)refString->str >= (uintptr_t)&scrMemTreeGlob.nodes[0] && (uintptr_t)refString->str < (uintptr_t)&scrMemTreeGlob.nodes[MEMORY_NODE_COUNT]);
	iassert((uintptr_t)&refString->str[len + 1] >= (uintptr_t)&scrMemTreeGlob.nodes[0] && (uintptr_t)&refString->str[len + 1] < (uintptr_t)&scrMemTreeGlob.nodes[MEMORY_NODE_COUNT]);

	return len;
}

uint32_t GetLowercaseStringOfSize(
	const char* str,
	uint32_t user,
	uint32_t len,
	mtType_t type)
{
	char lowerStr[8192];
	if (len > 0x2000)
	{
		Com_Error(ERR_DROP, "max string length exceeded: \"%s\"", str);
		return 0;
	}
	for (uint32_t i = 0; i < len; ++i)
		lowerStr[i] = tolower(str[i]);
	return SL_GetStringOfSize(lowerStr, user, len, type);
}

uint32_t SL_GetLowercaseString_(const char* str, uint32_t user, mtType_t type)
{
	const uint32_t len = (uint32_t)strlen(str);
	return GetLowercaseStringOfSize(str, user, len + 1, type);
}
uint32_t SL_GetLowercaseString(const char* str, uint32_t user)
{
	return SL_GetLowercaseString_(str, user, MT_TYPE_EXTERNAL);
}

void SL_RemoveRefToString(uint32_t stringValue)
{
	RefString* refStr = GetRefString(stringValue);
	const int len = SL_GetRefStringLen(refStr) + 1;
	SL_RemoveRefToStringOfSize(stringValue, len);
}

static void SL_FreeString(uint32_t stringValue, RefString* refStr, uint32_t len)
{
	uint32_t index = GetHashCode(refStr->str, len);
	HashEntry *entry = &scrStringGlob.hashTable[index];

	Sys_EnterCriticalSection(CRITSECT_SCRIPT_STRING);

	if (!refStr->refCount)
	{
		iassert(!refStr->user);

		MT_FreeIndex(stringValue, len + 4);

		iassert(((entry->status_next & HASH_STAT_MASK) == HASH_STAT_HEAD));

		uint32_t newIndex = (uint16_t)entry->status_next;
		HashEntry* newEntry = &scrStringGlob.hashTable[newIndex];

		if (entry->u.prev == stringValue)
		{
			if (newEntry != entry)
			{
				entry->status_next = (uint16_t)newEntry->status_next | HASH_STAT_HEAD;
				entry->u.prev = newEntry->u.prev;
				scrStringGlob.nextFreeEntry = entry;
			}
			else
			{
				newEntry = entry;
				newIndex = index;
			}
		}
		else
		{
			uint32_t prev = index;
			while (1)
			{
				iassert(newEntry != entry);
				iassert((newEntry->status_next & HASH_STAT_MASK) == HASH_STAT_MOVABLE);

				if (newEntry->u.prev == stringValue)
					break;

				prev = newIndex;
				newIndex = (uint16_t)newEntry->status_next;
				newEntry = &scrStringGlob.hashTable[newIndex];
			}
			scrStringGlob.hashTable[prev].status_next = (scrStringGlob.hashTable[prev].status_next & HASH_STAT_MASK) | (uint16_t)newEntry->status_next;
		}

		iassert((newEntry->status_next & HASH_STAT_MASK) != HASH_STAT_FREE);
		uint32_t newNext = scrStringGlob.hashTable[0].status_next;
		iassert((newNext & HASH_STAT_MASK) == HASH_STAT_FREE);

		newEntry->status_next = newNext;
		newEntry->u.prev = 0;
		scrStringGlob.hashTable[newNext].u.prev = newIndex;
		scrStringGlob.hashTable[0].status_next = newIndex;
	}
	Sys_LeaveCriticalSection(CRITSECT_SCRIPT_STRING);
}

uint32_t SL_ConvertFromString(const char* str)
{
	iassert(str);
	RefString* refStr = GetRefString(str);
	return SL_ConvertFromRefString(refStr);
}

uint32_t SL_FindLowercaseString(const char* str)
{
	char lowerStr[8192];
	const int32_t len = (int32_t)strlen(str) + 1;
	if (len > 0x2000)
		return 0;
	for (int32_t i = 0; i < len; ++i)
		lowerStr[i] = tolower(str[i]);
	return FindStringOfSize(lowerStr, len);
}

void SL_RemoveRefToStringOfSize(uint32_t stringValue, uint32_t len)
{
	RefString* refStr = GetRefString(stringValue);

	if (!(uint16_t)InterlockedDecrement(&refStr->data))
	{
		SL_FreeString(stringValue, refStr, len);
		if (scrStringDebugGlob)
		{
			iassert(scrStringDebugGlob->totalRefCount && scrStringDebugGlob->refCount[stringValue]);
			iassert(scrStringDebugGlob->refCount[stringValue]);

			if (scrStringDebugGlob->refCount[stringValue])
			{
				InterlockedDecrement(&scrStringDebugGlob->totalRefCount);
				InterlockedDecrement(&scrStringDebugGlob->refCount[stringValue]);
			}
		}
	}
	else if (scrStringDebugGlob)
	{

		iassert(scrStringDebugGlob->totalRefCount && scrStringDebugGlob->refCount[stringValue]);
		iassert(scrStringDebugGlob->refCount[stringValue]);

		if (scrStringDebugGlob->refCount[stringValue])
		{
			InterlockedDecrement(&scrStringDebugGlob->totalRefCount);
			InterlockedDecrement(&scrStringDebugGlob->refCount[stringValue]);
		}
	}
}

void __cdecl SL_AddUser(uint32_t stringValue, uint32_t user)
{
	RefString *RefString;

	RefString = GetRefString(stringValue);
	SL_AddUserInternal(RefString, user);
}

void __cdecl Scr_SetString(uint16_t *to, uint32_t from)
{
	if (from)
		SL_AddRefToString(from);
	if (*to)
		SL_RemoveRefToString(*to);
	*to = from;
}

uint32_t __cdecl SL_ConvertToLowercase(uint32_t stringValue, uint32_t user, mtType_t type)
{
	const char *v4;
	char str[8192];
	uint32_t stringOfSize;
	uint32_t len;
	uint32_t i;
	len = SL_GetStringLen(stringValue) + 1;
	if (len > 0x2000)
		return stringValue;
	v4 = SL_ConvertToString(stringValue);
	for (i = 0; i < len; ++i)
		str[i] = tolower(v4[i]);
	stringOfSize = SL_GetStringOfSize(str, user, len, type);
	SL_RemoveRefToString(stringValue);
	return stringOfSize;
}

static void __cdecl CreateCanonicalFilename(char *newFilename, const char *filename, int count)
{
	uint32_t c;

	iassert(count);
	do
	{
		do
		{
			do
				c = *filename++;
			while (c == '\\');
		} while (c == '/');
		while (c >= ' ')
		{
			*newFilename++ = tolower(c);
			if (!--count)
				Com_Error(ERR_DROP, "\x15" "Filename '%s' exceeds maximum length of %d", filename, count);
			if (c == '/')
				break;
			c = *filename++;
			if (c == '\\')
				c = '/';
		}
	} while (c);
	*newFilename = 0;
}

uint32_t __cdecl Scr_CreateCanonicalFilename(const char *filename)
{
	char newFilename[1024];

	CreateCanonicalFilename(newFilename, filename, 1024);
	return SL_GetString_(newFilename, 0, MT_TYPE_TEMP);
}

const char *SL_ConvertToStringSafe(uint32_t stringValue)
{
	if (stringValue)
	{
		iassert(!scrStringDebugGlob || scrStringDebugGlob->refCount[stringValue]);
		return GetRefString(stringValue)->str;
	}
	return "(NULL)";
}
void __cdecl Scr_ShutdownGameStrings()
{
    SL_ShutdownSystem(1);
}
