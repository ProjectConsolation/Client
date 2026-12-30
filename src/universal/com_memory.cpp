#include <universal/q_shared.h>
#include "com_memory.h"
#include "assertive.h"

#include "script/scr_stringlist.h"

#include <string.h>
#include <qcommon/qcommon.h>
#include <qcommon/threads.h>

#include <win32/win_local.h>
#include "com_files.h"
#include <qcommon/cmd.h>

#include <cstdint>
#include <stringed/stringed_hooks.h>
#include <win32/win_localize.h>
#include <algorithm>
#include <zlib/zlib.h>
#include <setjmp.h>
#include <Windows.h>
#include <mutex>

static bool __cdecl Z_TryVirtualCommitInternal(void* ptr, int32_t size);

HunkUser *g_user;

static HunkUser* g_debugUser;

#define LARGE_LOCAL_BUF_SIZE 0x400000
static int32_t g_largeLocalPos;
static int32_t g_maxLargeLocalPos;
static int32_t g_largeLocalRightPos;
static int32_t g_minLargeLocalRightPos;
static uint8_t *g_largeLocalBuf;

struct hunkUsed_t
{
	size_t permanent;
	size_t temp;
};
static_assert(sizeof(hunkUsed_t) == 0x10);

struct hunkHeader_t
{
	int64_t size;
	uint32_t magic;
	const char* name;
	int64_t dummy;
};
static_assert(sizeof(hunkHeader_t) == 32);

static hunkUsed_t hunk_high;
hunkUsed_t hunk_low;

static unsigned char* s_hunkData;
size_t s_hunkTotal;

#define HUNK_PAGE(p) ((uint8_t *)((uintptr_t)(p) & ~(uintptr_t)0xFFF))
#define HUNK_PAGE_UP(offset) ((uint8_t *)((uintptr_t)&s_hunkData[(offset) + 4095] & ~(uintptr_t)0xFFF))

const char* CopyString(const char* in)
{
	iassert(in);
	return SL_ConvertToString(SL_GetString_(in, 0, MT_TYPE_GENERIC));
}

void FreeString(const char* str)
{
	iassert(str);

	uint32_t out = SL_FindString(str);

	iassert(out);

	SL_RemoveRefToString(out);
}

void* __cdecl Z_VirtualReserve(size_t size, const char* name)
{
    iassert(size > 0);
    void *buf = VirtualAlloc(0, size, MEM_RESERVE, PAGE_READWRITE);
    iassert(buf);
    return buf;
}

void __cdecl Z_VirtualDecommitInternal(void* ptr, size_t size)
{
    VirtualFree(ptr, size, MEM_DECOMMIT);
}

void __cdecl Z_VirtualFreeInternal(void* ptr)
{
    VirtualFree(ptr, 0, 0x8000u);
}

void* __cdecl Z_TryVirtualAllocInternal(int32_t size)
{
    void* ptr;

    ptr = Z_VirtualReserve(size, "Z_TryVirtualAllocInternal");
    if (Z_TryVirtualCommitInternal(ptr, size))
        return ptr;
    Z_VirtualFree(ptr);
    return 0;
}

static bool __cdecl Z_TryVirtualCommitInternal(void* ptr, int32_t size)
{
    iassert(size >= 0);
    return VirtualAlloc(ptr, size, 0x1000u, 4u) != 0;
}

void __cdecl Z_VirtualCommitInternal(void* ptr, int32_t size)
{
    if (!Z_TryVirtualCommitInternal(ptr, size))
        Sys_OutOfMemErrorInternal(".\\universal\\com_memory.cpp", 729);
}

void __cdecl Z_VirtualFree(void* ptr)
{
    Z_VirtualFreeInternal(ptr);
}

void __cdecl Z_VirtualDecommit(void* ptr, size_t size)
{
    Z_VirtualDecommitInternal(ptr, size);
}

char* __cdecl Z_TryVirtualAlloc(int32_t size, const char* name, int32_t type)
{
    char* buf;

    buf = (char*)Z_TryVirtualAllocInternal(size);
    if (buf)
    return buf;
}

void __cdecl Z_VirtualCommit(void* ptr, int32_t size)
{
    Z_VirtualCommitInternal(ptr, size);
}

void Com_InitHunkMemory()
{
    iassert(Sys_IsMainThread());
    iassert(!s_hunkData);

    s_hunkTotal = 0x1000000;
    s_hunkData = (unsigned char*)Z_VirtualReserve(s_hunkTotal, "Com_InitHunkMemory");
    if (!s_hunkData)
        Sys_OutOfMemErrorInternal(".\\universal\\com_memory.cpp", 1682);
}

void *__cdecl Hunk_AllocateTempMemoryHigh(size_t size, const char* name)
{
    iassert(Sys_IsMainThread());
    iassert(s_hunkData);
    uint8_t *endBuf = HUNK_PAGE(&s_hunkData[s_hunkTotal - hunk_high.temp]);
    hunk_high.temp = (size + hunk_high.temp + 15) & ~(size_t)15;
    uint8_t *buf = &s_hunkData[s_hunkTotal - hunk_high.temp];
    uint8_t *beginBuf = HUNK_PAGE(buf);
    if (HUNK_PAGE_UP(hunk_low.temp) > beginBuf)
    {
        Sys_Error("Hunk_AllocateTempMemoryHigh: failed on %zu bytes (total %zu MB, low %zu MB, high %zu MB)", size, s_hunkTotal >> 20, hunk_low.temp >> 20, hunk_high.temp >> 20);
    }
    iassert(!(((uintptr_t)buf) & 15));
    const size_t commitSize = endBuf - beginBuf;
    if (commitSize)
        Z_VirtualCommit(beginBuf, (int32_t)commitSize);
    return buf;
}

void Hunk_ClearTempMemoryHigh()
{
    iassert(Sys_IsMainThread());
    uint8_t *beginBuf = HUNK_PAGE(&s_hunkData[s_hunkTotal - hunk_high.temp]);
    hunk_high.temp = hunk_high.permanent;
    const size_t commitSize = HUNK_PAGE(&s_hunkData[s_hunkTotal - hunk_high.permanent]) - beginBuf;
    if (commitSize)
        Z_VirtualDecommit(beginBuf, commitSize);
}

uint32_t* __cdecl Hunk_AllocateTempMemory(size_t size, const char* name)
{
    iassert(Sys_IsMainThread());
    iassert(s_hunkData);
    size += sizeof(hunkHeader_t);
    const size_t prevTemp = hunk_low.temp;
    uint8_t *beginBuf = HUNK_PAGE_UP(hunk_low.temp);
    hunk_low.temp = (hunk_low.temp + 15) & ~(size_t)15;
    hunkHeader_t *hdr = (hunkHeader_t *)&s_hunkData[hunk_low.temp];
    hunk_low.temp += size;
    uint8_t *endBuf = HUNK_PAGE_UP(hunk_low.temp);
    if (endBuf > HUNK_PAGE(&s_hunkData[s_hunkTotal - hunk_high.temp]))
    {
        Sys_Error(
            "Hunk_AllocateTempMemory: failed on %zu bytes (total %zu MB, low %zu MB, high %zu MB), needs %zu more hunk bytes",
            size,
            s_hunkTotal >> 20,
            hunk_low.temp >> 20,
            hunk_high.temp >> 20,
            hunk_high.temp + hunk_low.temp - s_hunkTotal);
    }
    void *buf = hdr + 1;
    iassert(!(((uintptr_t)buf) & 15));
    const size_t commitSize = endBuf - beginBuf;
    if (commitSize)
        Z_VirtualCommit(beginBuf, (int32_t)commitSize);
    hdr->magic = 0x89537892;
    hdr->size = hunk_low.temp - prevTemp;
    hdr->name = name;
    return (uint32_t *)buf;
}

void __cdecl Hunk_FreeTempMemory(char* buf)
{
    hunkHeader_t* hdr;
    uint8_t* endBuf;
    uint8_t* beginBuf;

    iassert(Sys_IsMainThread());
    iassert(s_hunkData);

    if (!buf)
        MyAssertHandler(".\\universal\\com_memory.cpp", 2353, 0, "%s", "buf");
    hdr = (hunkHeader_t*)(buf - sizeof(hunkHeader_t));
    if (hdr->magic != 0x89537892)
        Com_Error(ERR_FATAL, "\x15Hunk_FreeTempMemory: bad magic");
    hdr->magic = -1991018349;
    iassert(hdr == (void *)( s_hunkData + ((hunk_low.temp - hdr->size + 15) & ~15) ));
    endBuf = (uint8_t*)((uintptr_t)&s_hunkData[hunk_low.temp + 4095] & ~(uintptr_t)0xFFF);
    hunk_low.temp -= hdr->size;
    beginBuf = (uint8_t*)((uintptr_t)&s_hunkData[hunk_low.temp + 4095] & ~(uintptr_t)0xFFF);
    const size_t decommitSize = endBuf - beginBuf;
    if (decommitSize)
        Z_VirtualDecommit(beginBuf, decommitSize);
}

void Hunk_CheckTempMemoryClear()
{
    iassert(Sys_IsMainThread());
    if (!s_hunkData)
        MyAssertHandler(".\\universal\\com_memory.cpp", 2431, 0, "%s", "s_hunkData");
    if (hunk_low.temp != hunk_low.permanent)
        MyAssertHandler(".\\universal\\com_memory.cpp", 2432, 0, "%s", "hunk_low.temp == hunk_low.permanent");
}

void Hunk_CheckTempMemoryHighClear()
{
    iassert(Sys_IsMainThread());
    iassert(s_hunkData);
    iassert(hunk_high.temp == hunk_high.permanent);
}

#define LARGE_LOCAL_PAGE(pos) ((uint8_t *)((uintptr_t)(g_largeLocalBuf + (pos)) & ~(uintptr_t)0xFFF))
#define LARGE_LOCAL_PAGE_UP(pos) ((uint8_t *)((uintptr_t)(g_largeLocalBuf + (pos) + 4095) & ~(uintptr_t)0xFFF))

static void LargeLocal_CommitPages(uint8_t *commitBegin, ptrdiff_t commitSize)
{
    if (commitSize && !VirtualAlloc(commitBegin, (int32_t)commitSize, MEM_COMMIT, PAGE_READWRITE))
        Sys_OutOfMemErrorInternal(".\\universal\\com_memory.cpp", 729);
}

LargeLocal::LargeLocal(int32_t sizeParam)
{
    const int32_t roundedSize = (sizeParam + 127) & 0xFFFFFF80;
    int32_t pos;
    if (Sys_IsMainThread())
    {
        pos = g_largeLocalPos;
        int32_t maxPos = roundedSize + g_largeLocalPos;
        uint8_t *const commitBegin = LARGE_LOCAL_PAGE_UP(g_maxLargeLocalPos);
        g_largeLocalPos = maxPos;
        if (g_maxLargeLocalPos >= maxPos)
            maxPos = g_maxLargeLocalPos;
        g_maxLargeLocalPos = maxPos;
        LargeLocal_CommitPages(commitBegin, LARGE_LOCAL_PAGE_UP(g_maxLargeLocalPos) - commitBegin);
    }
    else
    {
        pos = g_largeLocalRightPos;
        uint8_t *const commitEnd = LARGE_LOCAL_PAGE(g_minLargeLocalRightPos);
        g_largeLocalRightPos -= roundedSize;
        int32_t minPos = g_largeLocalRightPos;
        if (g_largeLocalRightPos >= g_minLargeLocalRightPos)
            minPos = g_minLargeLocalRightPos;
        uint8_t *const commitBegin = LARGE_LOCAL_PAGE(minPos);
        g_minLargeLocalRightPos = minPos;
        LargeLocal_CommitPages(commitBegin, commitEnd - commitBegin);
    }
    iassert(g_largeLocalPos <= g_largeLocalRightPos);
    this->startPos = pos;
    this->size = roundedSize;
}

LargeLocal::~LargeLocal()
{
    if (this->size)
    {
        if (Sys_IsMainThread())
            g_largeLocalPos = this->startPos;
        else
            g_largeLocalRightPos = this->startPos;
        this->size = 0;
    }
}

uint8_t *LargeLocal::GetBuf()
{
    const int32_t blockSize = this->size;
    const int32_t pos = this->startPos;
    if (Sys_IsMainThread())
        return &g_largeLocalBuf[pos];
    return &g_largeLocalBuf[pos - blockSize];
}

static __forceinline void LargeLocalDecommitUnused()
{
    const int32_t usedEnd = (g_largeLocalPos + 4095) & 0xFFFFF000;
    const int32_t committedEnd = (g_maxLargeLocalPos + 4095) & 0xFFFFF000;
    if (usedEnd != committedEnd)
        VirtualFree(&g_largeLocalBuf[usedEnd], committedEnd - usedEnd, MEM_DECOMMIT);
    g_maxLargeLocalPos = g_largeLocalPos;
    const int32_t committedStart = g_minLargeLocalRightPos & 0xFFFFF000;
    const int32_t usedStart = g_largeLocalRightPos & 0xFFFFF000;
    if (committedStart != usedStart)
        VirtualFree(&g_largeLocalBuf[committedStart], usedStart - committedStart, MEM_DECOMMIT);
    g_minLargeLocalRightPos = g_largeLocalRightPos;
}

__declspec(noinline) int32_t __cdecl LargeLocalGetMark()
{
    if (Sys_IsMainThread())
        return g_largeLocalPos;
    return g_largeLocalRightPos;
}

void __cdecl LargeLocalInit()
{
    g_largeLocalBuf = (uint8_t *)VirtualAlloc(nullptr, LARGE_LOCAL_BUF_SIZE, MEM_RESERVE, PAGE_READWRITE);
    g_maxLargeLocalPos = 0;
    g_largeLocalPos = 0;
    g_minLargeLocalRightPos = LARGE_LOCAL_BUF_SIZE;
    g_largeLocalRightPos = LARGE_LOCAL_BUF_SIZE;
    LargeLocalDecommitUnused();
}

void __cdecl LargeLocalReset()
{
    LargeLocalDecommitUnused();
}

__declspec(noinline) void __cdecl LargeLocalResetToMark(int32_t markPos)
{
    if (Sys_IsMainThread())
        g_largeLocalPos = markPos;
    else
        g_largeLocalRightPos = markPos;
}

void __cdecl Hunk_InitDebugMemory()
{
    iassert(Sys_IsMainThread());
    if (g_debugUser)
        MyAssertHandler(".\\universal\\com_memory.cpp", 2744, 0, "%s", "!g_debugUser");
    g_debugUser = Hunk_UserCreate(0x1000000, "Hunk_InitDebugMemory", 0, 0);
}

void* Hunk_AllocDebugMem(uint32_t size)
{
    iassert(Sys_IsMainThread());
    iassert(g_debugUser);

    return Hunk_UserAlloc(g_debugUser, size, 4);
}

void __cdecl Hunk_FreeDebugMem(void* ptr)
{
    iassert(Sys_IsMainThread());
    iassert(g_debugUser);
}

static __forceinline HunkUser* Hunk_UserCreate_Inline(int32_t maxSize, const char* name, bool fixed, int32_t type)
{
    HunkUser* user;

    if (maxSize % 4096)
        MyAssertHandler(".\\universal\\com_memory.cpp", 2834, 0, "%s\n\t(maxSize) = %i", "(!(maxSize % (4*1024)))", maxSize);
    user = (HunkUser*)Z_VirtualReserve(maxSize, name);
    Z_VirtualCommit(user, offsetof(HunkUser, buf));
    user->end = (intptr_t)user + maxSize;
    user->pos = (intptr_t)user->buf;
    if ((user->pos & 0x1F) != 0)
        MyAssertHandler(".\\universal\\com_memory.cpp", 2848, 0, "%s\n\t(user->pos) = %i", "(!(user->pos & 31))", user->pos);
    user->maxSize = maxSize;
    user->current = user;
    user->fixed = fixed;
    user->name = name;
    user->type = type;
    if (user->next)
        MyAssertHandler(".\\universal\\com_memory.cpp", 2855, 0, "%s", "!user->next");
    return user;
}

HunkUser* __cdecl Hunk_UserCreate(int32_t maxSize, const char* name, bool fixed, int32_t type)
{
    return Hunk_UserCreate_Inline(maxSize, name, fixed, type);
}

void* Hunk_UserAlloc(HunkUser* user, int size, int32_t alignment)
{
    iassert(user);
    iassert(size <= user->maxSize - (int)offsetof(HunkUser, buf));
    iassert(!(alignment & (alignment - 1)));
    iassert(alignment <= HUNK_MAX_ALIGNEMT);

    alignment = alignment - 1;

    HunkUser *current = user->current;
    intptr_t pos = current->pos;
    intptr_t result = (pos + alignment) & ~alignment;
    intptr_t end = size + result;
    while (end > current->end)
    {
        if (user->fixed)
            Com_Error(ERR_FATAL, "Hunk_UserAlloc: out of memory for '%s'", user->name);
        HunkUser *newCurrent = Hunk_UserCreate_Inline(user->maxSize, user->name, 0, user->type);
        user->current = newCurrent;
        current->next = newCurrent;
        current = newCurrent;
        pos = current->pos;
        result = (pos + alignment) & ~alignment;
        end = result + size;
    }

    current->pos = end;
    pos = (pos + 4095) & ~(intptr_t)0xFFF;

    if (pos != ((current->pos + 4095) & ~(intptr_t)0xFFF))
    {
        iassert(current->pos > pos);
        Z_VirtualCommit((void*)pos, (int)(current->pos - pos));
    }

    return (void*)result;
}

void* Hunk_UserAllocAlignStrict(HunkUser* user, uint32_t size)
{
    return Hunk_UserAlloc(user, size, 1);
}

void __cdecl Hunk_UserSetPos(HunkUser* user, uint8_t* pos)
{
    iassert(user->fixed);
    iassert(pos >= user->buf);
    iassert((intptr_t)pos <= user->pos);

    user->pos = (intptr_t)pos;
}

static __forceinline void Hunk_UserDestroy_Inline(HunkUser* user)
{
    HunkUser* current;
    HunkUser* newCurrent;

    if (!user)
        return;

    for (current = user->next; current; current = newCurrent)
    {
        newCurrent = current->next;
        Z_VirtualFree(current);
    }
    Z_VirtualFree(user);
}

void __cdecl Hunk_UserDestroy(HunkUser* user)
{
    Hunk_UserDestroy_Inline(user);
}

void __cdecl Hunk_UserReset(HunkUser* user)
{
    if (!user)
        return;

    if (user->next)
    {
        Hunk_UserDestroy_Inline(user->next);
        user->current = user;
        user->next = 0;
    }

    uint8_t *pos = (uint8_t *)(((intptr_t)user->buf + 4095) & ~(intptr_t)0xFFF);
    if (pos != (uint8_t *)((user->pos + 4095) & ~(intptr_t)0xFFF))
    {
        iassert(user->pos - (intptr_t)pos > 0);
        Z_VirtualDecommit(pos, user->pos - (intptr_t)pos);
    }
    user->pos = (intptr_t)user->buf;
    memset(user->buf, 0, 4096 - offsetof(HunkUser, buf));
}

char* __cdecl Hunk_CopyString(HunkUser* user, const char* in)
{
    char *out = (char *)Hunk_UserAlloc(user, (int)strlen(in) + 1, 1);
    strcpy(out, in);
    return out;
}

static char* __cdecl Z_TryMallocGarbage(int32_t size, const char* name, int32_t type)
{
    char* buf;

    buf = (char*)malloc(size);

    return buf;
}

static uint32_t* __cdecl Z_TryMalloc(int32_t size, const char* name, int32_t type)
{
    uint32_t* buf;

    buf = (uint32_t*)Z_TryMallocGarbage(size, name, type);
    if (buf)
        Com_Memset(buf, 0, size);
    return buf;
}

void* Z_Malloc(int32_t size, const char* name, int32_t type)
{
    uint32_t* buf;

    buf = Z_TryMalloc(size, name, type);

    return buf;
}

void __cdecl Z_Free(void *ptr, int32_t type)
{
    if (ptr)
    {

       free(ptr);
    }
}

// For zlib (zutil.c).
extern "C" void *Z_MallocInternal(size_t bytes)
{
    const int size = (int)bytes;
    void *buf = malloc(size);
    if (buf)
        Com_Memset(buf, 0, size);
    else
        Sys_OutOfMemErrorInternal(".\\universal\\com_memory.cpp", 949);
    return buf;
}

extern "C" __declspec(noinline) void Z_FreeInternal(void *ptr)
{
    free(ptr);
}
