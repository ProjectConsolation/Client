#include <universal/q_shared.h>
#include <universal/com_memory.h>
#include <universal/assertive.h>
#include "script/scr_stringlist.h"
#include <string.h>
#include <qcommon/qcommon.h>
#include <qcommon/threads.h>
#include <win32/win_local.h>
#include <universal/com_files.h>
#include <qcommon/cmd.h>
#include <cstdint>
#include <stringed/stringed_hooks.h>
#include <win32/win_localize.h>
#include <algorithm>
#include <zlib/zlib.h>
#include <setjmp.h>

extern HunkUser *g_user;

char *__cdecl TempMalloc(uint32_t len)
{
    return (char *)Hunk_UserAlloc(g_user, len, 1);
}

char *__cdecl TempMallocAlignStrict(uint32_t len)
{
    return (char *)Hunk_UserAllocAlignStrict(g_user, len);
}

void __cdecl TempMemoryReset(HunkUser *user)
{
    g_user = user;
}

void __cdecl TempMemorySetPos(char *pos)
{
    Hunk_UserSetPos(g_user, (uint8_t *)pos);
}
