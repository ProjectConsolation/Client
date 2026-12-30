#pragma once

#include <script/scr_stringlist.h>
#include "q_shared.h"

#define HUNK_MAX_ALIGNEMT 4096

void* __cdecl Z_VirtualReserve(size_t size, const char* name);
void __cdecl Z_VirtualDecommitInternal(void* ptr, size_t size);
void __cdecl Z_VirtualFreeInternal(void* ptr);
void* __cdecl Z_TryVirtualAllocInternal(int size);
void __cdecl Z_VirtualCommitInternal(void* ptr, int size);
void __cdecl Z_VirtualFree(void* ptr);
void __cdecl Z_VirtualDecommit(void* ptr, size_t size);
char* __cdecl Z_TryVirtualAlloc(int size, const char* name, int type);

void __cdecl Z_VirtualCommit(void* ptr, int size);

void* Z_Malloc(int size, const char* name, int type);
void  Z_Free(void* ptr, int type);

void __cdecl FreeString(const char* str);

void Com_InitHunkMemory();

struct HunkUser
{
    HunkUser* current;
    HunkUser* next;
    int maxSize;
    intptr_t end;
    intptr_t pos;
    const char* name;
    bool fixed;
    int type;
    alignas(32) uint8_t buf[1];
};
static_assert(offsetof(HunkUser, fixed) == 0x30);
static_assert(offsetof(HunkUser, type) == 0x34);
static_assert(offsetof(HunkUser, buf) == 0x40);

void *__cdecl Hunk_AllocateTempMemoryHigh(size_t size, const char* name);

uint32_t* __cdecl Hunk_AllocateTempMemory(size_t size, const char* name);
void Hunk_ClearTempMemoryHigh();
void __cdecl Hunk_FreeTempMemory(char* buf);

void Hunk_CheckTempMemoryClear();
void Hunk_CheckTempMemoryHighClear();
void __cdecl Hunk_InitDebugMemory();

void* Hunk_AllocDebugMem(uint32_t size);
inline void *Hunk_AllocDebugMem(uint32_t size, const char *why)
{
    return Hunk_AllocDebugMem(size);
}

void __cdecl Hunk_FreeDebugMem(void* ptr = NULL);
HunkUser* __cdecl Hunk_UserCreate(int maxSize, const char* name, bool fixed, int type);
void* Hunk_UserAlloc(HunkUser* user, int size, int alignment);
void* Hunk_UserAllocAlignStrict(HunkUser* user, uint32_t size);
void __cdecl Hunk_UserSetPos(HunkUser* user, uint8_t* pos);
void __cdecl Hunk_UserReset(HunkUser* user);
void __cdecl Hunk_UserDestroy(HunkUser* user);
const char* CopyString(const char* in);
char* __cdecl Hunk_CopyString(HunkUser* user, const char* in);

char *__cdecl TempMalloc(uint32_t len);
void __cdecl TempMemorySetPos(char *pos);
void __cdecl TempMemoryReset(HunkUser *user);
char *__cdecl TempMallocAlignStrict(uint32_t len);
void __cdecl TempMemoryReset(HunkUser *user);

class LargeLocal
{
public:
    LargeLocal(int sizeParam);
    ~LargeLocal();

    uint8_t* GetBuf();

    int startPos;
    int size;
};

void __cdecl LargeLocalInit();

int32_t __cdecl LargeLocalGetMark();
void __cdecl LargeLocalReset();
void __cdecl LargeLocalResetToMark(int32_t markPos);

extern size_t s_hunkTotal;

extern struct HunkUser *g_user;
