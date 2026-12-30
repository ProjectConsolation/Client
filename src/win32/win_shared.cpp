#include <universal/q_shared.h>
#include <universal/q_shared.h>

#include <cmath>

#include <Windows.h>
#include <qcommon/qcommon.h>

int initialized_1 = 0;
int sys_timeBase;

__declspec(noinline) int __cdecl Sys_Milliseconds()
{
    if (!initialized_1)
    {
        sys_timeBase = timeGetTime();
        initialized_1 = 1;
    }
    return timeGetTime() - sys_timeBase;
}

