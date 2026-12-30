#include "com_commands.h"

#include "com_base.h"

#include <server/net_udp.h>
#include <win32/win_input.h>

#include <cstdlib>
#include <string>
#include <windows.h>
#include <psapi.h>

namespace qos
{

// jb_mp_s: 0x1031D1C0
static void Setenv_f()
{
    const int32_t count = base::Command_ArgCount();
    if (count > 2)
    {
        std::string text = std::string(base::Command_Arg(1)) + "=";
        for (int32_t i = 2; i < count; ++i)
            text += std::string(base::Command_Arg(i)) + " ";
        _putenv(text.c_str());
    }
    else if (count == 2)
    {
        char *value = nullptr;
        size_t size = 0;
        if (!_dupenv_s(&value, &size, base::Command_Arg(1)) && value)
            base::Print(0, "%s=%s\n", base::Command_Arg(1), value);
        else
            base::Print(0, "%s undefined\n", base::Command_Arg(1));
        free(value);
    }
}

// jb_mp_s: 0x1026F3C0. SUQOS: DEVIATION - there is no hunk with two ends to report about; this is what the program uses.
static void Meminfo_f()
{
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&counters, sizeof(counters)))
        return;
    base::Print(0, "%8llu KB in use\n", (unsigned long long)counters.WorkingSetSize / 1024);
    base::Print(0, "%8llu KB in use at most\n", (unsigned long long)counters.PeakWorkingSetSize / 1024);
    base::Print(0, "%8llu KB private\n", (unsigned long long)counters.PrivateUsage / 1024);
}

void Com_AddCommands()
{
    base::Command_Add("setenv", Setenv_f);
    base::Command_Add("meminfo", Meminfo_f);
    base::Command_Add("net_restart", [] { // jb_mp_s: 0x102458B0
        NET_Config(false);
        NET_Config(true);
    });
    base::Command_Add("in_restart", Input_Clear); // jb_mp_s: 0x102451B0
    // Empty in the DLL as well.
    for (const char *const name : { "snd_restart", "scriptUsage", "stringUsage", "loadzone" })
        base::Command_Add(name, [] {});
}

} // namespace qos
