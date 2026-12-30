#include <universal/q_shared.h>
#include "timing.h"

#include <Windows.h>
#include <qcommon/threads.h>

long double msecPerRawTimerTick;

double __cdecl SecondsPerTick()
{
    Win_SetThreadLock(THREAD_LOCK_ALL);
    HANDLE thread = GetCurrentThread();
    const int priority = GetThreadPriority(thread);
    SetThreadPriority(thread, THREAD_PRIORITY_TIME_CRITICAL);
    Sleep(0);
    LARGE_INTEGER qpcStart;
    LARGE_INTEGER qpcStop;
    LARGE_INTEGER qpcFrequency;
    qpcStart.QuadPart = 0;
    qpcStop.QuadPart = 0;
    QueryPerformanceFrequency(&qpcFrequency);
    QueryPerformanceCounter(&qpcStart);
    const int64_t tscStart = (int64_t)__rdtsc();
    QueryPerformanceCounter(&qpcStart);
    for (;;)
    {
        QueryPerformanceCounter(&qpcStop);
        if ((double)(qpcStop.QuadPart - qpcStart.QuadPart) / (double)qpcFrequency.QuadPart > 0.25)
            break;
    }
    const int64_t tscStop = (int64_t)__rdtsc();
    QueryPerformanceCounter(&qpcStop);
    const double secPerTick = (double)(qpcStop.QuadPart - qpcStart.QuadPart)
        / ((double)(tscStop - tscStart) * (double)qpcFrequency.QuadPart);
    SetThreadPriority(thread, priority);
    Win_SetThreadLock(THREAD_LOCK_NONE);
    return secPerTick;
}

void __cdecl InitTiming()
{
	msecPerRawTimerTick = SecondsPerTick() * 1000.0f;
}
