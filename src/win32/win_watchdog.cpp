#include "win_watchdog.h"

#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>

#include <psapi.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <thread>

const char *Sys_ReportPath();
void Sys_WriteAddresses(FILE *fp, void *const *addresses, int count);

namespace qos
{

static std::atomic<uint32_t> s_frames;

struct ThreadStack
{
    DWORD id = 0;
    int32_t count = 0;
    void *addresses[48];
};

// Without the loader's lock and the heap: the thread that hangs may have them.
static void ReadStack(HANDLE thread, ThreadStack *stack)
{
    CONTEXT context{};
    context.ContextFlags = CONTEXT_FULL;
    if (SuspendThread(thread) == (DWORD)-1)
        return;
    if (GetThreadContext(thread, &context))
    {
        while (stack->count < (int32_t)std::size(stack->addresses) && context.Rip)
        {
            stack->addresses[stack->count++] = (void *)context.Rip;
            DWORD64 imageBase = 0;
            RUNTIME_FUNCTION *function = RtlLookupFunctionEntry(context.Rip, &imageBase, nullptr);
            if (function)
            {
                void *handlerData = nullptr;
                DWORD64 establisher = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, context.Rip, function, &context, &handlerData, &establisher, nullptr);
                continue;
            }
            MEMORY_BASIC_INFORMATION memory;
            if (!VirtualQuery((void *)context.Rsp, &memory, sizeof(memory)) || memory.State != MEM_COMMIT)
                break;
            context.Rip = *(DWORD64 *)context.Rsp; // a function without a frame
            context.Rsp += 8;
        }
    }
    ResumeThread(thread);
}

static void WriteAllStacks(int32_t seconds)
{
    const std::string path = std::string(Sys_ReportPath()) + "/SUQOS_error.txt";
    static ThreadStack stacks[128];
    int32_t stackCount = 0;
    const HANDLE threads = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 entry{ sizeof(entry) };
    for (BOOL more = Thread32First(threads, &entry); more && stackCount < (int32_t)std::size(stacks); more = Thread32Next(threads, &entry))
    {
        if (entry.th32OwnerProcessID != GetCurrentProcessId() || entry.th32ThreadID == GetCurrentThreadId())
            continue;
        const HANDLE thread = OpenThread(THREAD_ALL_ACCESS, FALSE, entry.th32ThreadID);
        if (!thread)
            continue;
        stacks[stackCount].id = entry.th32ThreadID;
        ReadStack(thread, &stacks[stackCount++]);
        CloseHandle(thread);
    }
    CloseHandle(threads);

    FILE *out = nullptr;
    if (fopen_s(&out, path.c_str(), "a") || !out)
        return;
    fprintf(out, "No frame for %i seconds, after %u frames\n", seconds, s_frames.load());
    for (int32_t i = 0; i < stackCount; ++i)
    {
        fprintf(out, "\nthread %lu\n", stacks[i].id);
        for (int32_t frame = 0; frame < stacks[i].count; ++frame)
        {
            char file[MAX_PATH] = "?";
            MEMORY_BASIC_INFORMATION memory{};
            VirtualQuery(stacks[i].addresses[frame], &memory, sizeof(memory));
            K32GetMappedFileNameA(GetCurrentProcess(), stacks[i].addresses[frame], file, sizeof(file));
            const char *name = strrchr(file, '\\');
            fprintf(out, "  %s+%llx\n", name ? name + 1 : file,
                (unsigned long long)((uint8_t *)stacks[i].addresses[frame] - (uint8_t *)memory.AllocationBase));
        }
    }
    fflush(out);
    // The names of our own functions. This may never return when the loader's lock is taken, so it comes last.
    for (int32_t i = 0; i < stackCount; ++i)
    {
        fprintf(out, "\nthread %lu\n", stacks[i].id);
        Sys_WriteAddresses(out, stacks[i].addresses, stacks[i].count);
        fflush(out);
    }
    fclose(out);
}

void Watchdog_Start(int32_t seconds)
{
    // Loads the symbols while nothing hangs yet.
    if (FILE *nowhere = nullptr; !fopen_s(&nowhere, "NUL", "w") && nowhere)
    {
        void *const here = (void *)&Watchdog_Start;
        Sys_WriteAddresses(nowhere, &here, 1);
        fclose(nowhere);
    }
    std::thread([seconds] {
        uint32_t last = s_frames;
        for (int32_t idle = 0; idle < seconds;)
        {
            Sleep(1000);
            const uint32_t now = s_frames;
            idle = now == last ? idle + 1 : 0;
            last = now;
        }
        // Another thread ends the program when the writing hangs too.
        std::thread([] {
            Sleep(8000);
            TerminateProcess(GetCurrentProcess(), 4);
        }).detach();
        WriteAllStacks(seconds);
        TerminateProcess(GetCurrentProcess(), 4);
    }).detach();
}

void Watchdog_FrameDone()
{
    ++s_frames;
}

} // namespace qos
