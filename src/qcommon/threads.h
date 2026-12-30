#pragma once

#include <Windows.h>

#include <cstdint>

#define MAX_WORKER_THREADS 8
enum ThreadContext_t : __int32
{
    THREAD_CONTEXT_MAIN         = 0x0,
    THREAD_CONTEXT_BACKEND      = 0x1,
    THREAD_CONTEXT_WORKER0      = 0x2,
    THREAD_CONTEXT_SERVER       = THREAD_CONTEXT_WORKER0 + MAX_WORKER_THREADS,
    THREAD_CONTEXT_TRACE_LAST   = THREAD_CONTEXT_SERVER,
    THREAD_CONTEXT_TRACE_COUNT,
    THREAD_CONTEXT_CINEMATIC    = THREAD_CONTEXT_TRACE_COUNT,
    THREAD_CONTEXT_DATABASE,
    THREAD_CONTEXT_STREAM,
    THREAD_CONTEXT_STREAM_PACKET,
    THREAD_CONTEXT_COUNT,
};

uint32_t __cdecl Sys_GetCpuCount();
void __cdecl Sys_InitMainThread();

bool __cdecl Sys_IsServerThread();

bool __cdecl Sys_IsRenderThread();
bool __cdecl Sys_IsDatabaseThread();
bool __cdecl Sys_IsMainThread();
void __cdecl Sys_SetValue(int valueIndex, void* data);
void* __cdecl Sys_GetValue(int valueIndex);

void __cdecl Sys_InitCmdEvents();

void __cdecl Sys_SuspendOtherThreads();

struct TempPriority;

enum WinThreadLock : __int32
{
    THREAD_LOCK_NONE = 0x0,
    THREAD_LOCK_MINIMAL = 0x1,
    THREAD_LOCK_ALL = 0x2,
};
void __cdecl Win_SetThreadLock(WinThreadLock threadLock);

extern void *g_threadValues[THREAD_CONTEXT_COUNT][4];
extern DWORD threadId[THREAD_CONTEXT_COUNT];

extern HANDLE threadHandle[THREAD_CONTEXT_COUNT];
extern uintptr_t s_affinityMaskForProcess;
extern uint32_t s_cpuCount;
extern DWORD_PTR s_affinityMaskForCpu[16];
