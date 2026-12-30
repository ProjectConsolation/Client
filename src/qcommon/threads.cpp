#include <universal/q_shared.h>
#include "threads.h"

#include <Windows.h>

#include <universal/assertive.h>


#include <win32/win_local.h>


void Sys_ReserveCrashStack();

static uint32_t __cdecl Sys_GetCurrentThreadId();

static void __cdecl Sys_CreateEvent(bool manualReset, bool initialState, void** event);

static __declspec(thread) void **g_threadLocals;

typedef void (*ThreadFuncFn)(uint32_t);

void *g_threadValues[THREAD_CONTEXT_COUNT][4];
DWORD threadId[THREAD_CONTEXT_COUNT];
HANDLE threadHandle[THREAD_CONTEXT_COUNT];
uintptr_t s_affinityMaskForProcess;
uint32_t s_cpuCount;
DWORD_PTR s_affinityMaskForCpu[16];
static DWORD s_idealProcessorForCpu[16];
static DWORD_PTR s_affinityMaskForOthers;

static WinThreadLock s_threadLock;

static void *backendEvent[2];

static int s_threadAffinityCpu[THREAD_CONTEXT_COUNT];

uint32_t __cdecl Sys_GetCpuCount()
{
    return s_cpuCount;
}

static uint32_t Sys_EnumLogicalProcessors(DWORD *processors, uint32_t limit)
{
    DWORD size = 0;
    GetLogicalProcessorInformation(nullptr, &size);
    SYSTEM_LOGICAL_PROCESSOR_INFORMATION *info = (SYSTEM_LOGICAL_PROCESSOR_INFORMATION *)malloc(size);
    if (!info || !GetLogicalProcessorInformation(info, &size))
    {
        free(info);
        return 0;
    }
    uint32_t count = 0;
    bool found;
    do
    {
        found = false;
        for (uint32_t infoIndex = 0; infoIndex < size / sizeof(*info) && count < limit; ++infoIndex)
        {
            DWORD processor;
            if (info[infoIndex].Relationship == RelationProcessorCore && _BitScanForward64(&processor, info[infoIndex].ProcessorMask))
            {
                processors[count++] = processor;
                info[infoIndex].ProcessorMask &= ~((ULONG_PTR)1 << processor);
                found = true;
            }
        }
    } while (found && count < limit);
    free(info);
    return count;
}

static void Win_InitCpus()
{
    DWORD processors[32];
    const uint32_t processorCount = Sys_EnumLogicalProcessors(processors, ARRAY_COUNT(processors));
    uint32_t cpuCount = 0;
    for (uint32_t processorIndex = 0; processorIndex < processorCount && cpuCount < ARRAY_COUNT(s_affinityMaskForCpu); ++processorIndex)
    {
        const DWORD_PTR processorMask = (DWORD_PTR)1 << processors[processorIndex];
        if ((s_affinityMaskForProcess & processorMask) != 0)
        {
            s_affinityMaskForCpu[cpuCount] = processorMask;
            s_idealProcessorForCpu[cpuCount++] = processors[processorIndex];
        }
    }
    s_affinityMaskForOthers = s_affinityMaskForProcess;
    if (cpuCount < 2)
    {
        s_cpuCount = 1;
        s_affinityMaskForCpu[0] = s_affinityMaskForProcess;
        s_idealProcessorForCpu[0] = 0;
        return;
    }
    s_cpuCount = cpuCount;
    if (cpuCount > 2)
        s_affinityMaskForOthers &= ~(s_affinityMaskForCpu[0] | s_affinityMaskForCpu[1]);
}

void __cdecl Sys_InitCmdEvents()
{
    Sys_CreateEvent(1, 0, backendEvent);
}

void __cdecl Sys_InitMainThread()
{
    HANDLE process;
    HANDLE pseudoHandle;

    threadId[THREAD_CONTEXT_MAIN] = Sys_GetCurrentThreadId();
    process = GetCurrentProcess();
    pseudoHandle = GetCurrentThread();
    DuplicateHandle(process, pseudoHandle, process, threadHandle, 0, 0, 2);
    DWORD_PTR systemAffinityMask;
    GetProcessAffinityMask(process, &s_affinityMaskForProcess, &systemAffinityMask);
    Win_InitCpus();

    g_threadLocals = g_threadValues[THREAD_CONTEXT_MAIN];
    Com_InitThreadData(0);
}

static uint32_t __cdecl Sys_GetCurrentThreadId()
{
    return GetCurrentThreadId();
}

static void __cdecl Sys_CreateEvent(bool manualReset, bool initialState, void** event)
{
    *event = CreateEventA(0, manualReset, initialState, 0);
}

#define MS_VC_EXCEPTION 0x406d1388

bool __cdecl Sys_IsServerThread()
{
    return Sys_GetCurrentThreadId() == threadId[THREAD_CONTEXT_SERVER];
}

bool __cdecl Sys_IsRenderThread()
{
    return Sys_GetCurrentThreadId() == threadId[THREAD_CONTEXT_BACKEND];
}

bool __cdecl Sys_IsDatabaseThread()
{
    return Sys_GetCurrentThreadId() == threadId[THREAD_CONTEXT_DATABASE];
}

bool __cdecl Sys_IsMainThread()
{
    return Sys_GetCurrentThreadId() == threadId[THREAD_CONTEXT_MAIN];
}

// The threads of the base have a context. Any other one (the QoS renderer, sound and database use std::thread) gets
// its own block the first time it asks.
static void Sys_EnsureThreadValues()
{
    if (g_threadLocals)
        return;
    static thread_local void *ownValues[ARRAY_COUNT(g_threadValues[0])];
    g_threadLocals = ownValues;
    Com_InitOwnThreadData();
}

void __cdecl Sys_SetValue(int valueIndex, void* data)
{
    Sys_EnsureThreadValues();
    g_threadLocals[valueIndex] = data;
}

void* __cdecl Sys_GetValue(int valueIndex)
{
    Sys_EnsureThreadValues();
    return g_threadLocals[valueIndex];
}

void __cdecl Sys_SuspendOtherThreads()
{
    Sys_EnterCriticalSection(CRITSECT_SUSPEND_THREADS);
    const uint32_t currentThreadId = Sys_GetCurrentThreadId();
    for (uint32_t threadIndex = 0; threadIndex < THREAD_CONTEXT_COUNT; ++threadIndex)
    {
        if (threadIndex == THREAD_CONTEXT_STREAM_PACKET)
            continue;
        if (threadHandle[threadIndex] && threadId[threadIndex] && threadId[threadIndex] != currentThreadId)
            SuspendThread(threadHandle[threadIndex]);
    }
}

static void Win_SetThreadAffinity(uint32_t threadContext, bool lock, int32_t cpu)
{
    const DWORD_PTR freeMask = threadContext > THREAD_CONTEXT_BACKEND ? s_affinityMaskForOthers : s_affinityMaskForProcess;
    SetThreadAffinityMask(threadHandle[threadContext], lock ? s_affinityMaskForCpu[cpu] : freeMask);
    SetThreadIdealProcessor(threadHandle[threadContext], s_idealProcessorForCpu[cpu]);
    s_threadAffinityCpu[threadContext] = lock ? (int)cpu : -1;
}

void __cdecl Win_SetThreadLock(WinThreadLock threadLock)
{
    if (s_cpuCount > 2 && threadLock != s_threadLock)
    {
        s_threadLock = threadLock;
        const bool lockAny = threadLock != THREAD_LOCK_NONE;
        const bool lockAll = threadLock == THREAD_LOCK_ALL;
        Win_SetThreadAffinity(THREAD_CONTEXT_MAIN, lockAny, 0);
        Win_SetThreadAffinity(THREAD_CONTEXT_BACKEND, lockAny, 1);
        Win_SetThreadAffinity(THREAD_CONTEXT_DATABASE, lockAll, 2);
        Win_SetThreadAffinity(THREAD_CONTEXT_CINEMATIC, lockAll, s_cpuCount - 1);
        for (uint32_t workerIndex = 0; workerIndex < MAX_WORKER_THREADS; ++workerIndex)
        {
            const uint32_t threadContext = THREAD_CONTEXT_WORKER0 + workerIndex;
            const bool hasCpu = threadContext < s_cpuCount;
            Win_SetThreadAffinity(threadContext, lockAll, hasCpu ? threadContext : s_cpuCount - 1);
        }
        Win_SetThreadAffinity(THREAD_CONTEXT_STREAM, false, s_cpuCount - 1);

        Win_SetThreadAffinity(THREAD_CONTEXT_SERVER, lockAll, 2);
    }
}

