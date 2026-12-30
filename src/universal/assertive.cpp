#define ASSERTIVE_IMPLEMENTATION
#include <universal/q_shared.h>
#include "assertive.h"
#include <qcommon/qcommon.h>
#include <win32/win_local.h>
#include <Windows.h>
#include <cstdarg>

int alwaysfails;

HWND g_hwndGame[4];
int32_t g_hiddenCount;

int __stdcall HideWindowCallback(HWND hwnd, LPARAM lParam)
{
    LONG styleEx;
    char caption[1024];
    int style;

    if (GetWindowTextA(hwnd, caption, 1024) &&
        strcmp(caption, GAME_WINDOW_TITLE))
        return 1;
    style = GetWindowLongA(hwnd, -16);
    styleEx = GetWindowLongA(hwnd, -20);
    if ((style & 0x10000000) != 0)
    {
        g_hwndGame[g_hiddenCount++] = hwnd;
        SetWindowLongA(hwnd, -16, style & 0xEFFFFFFF);
        SetWindowLongA(hwnd, -20, styleEx & 0xFFFFFFF7);
    }
    return 1;
}

void __cdecl FixWindowsDesktop()
{
    ChangeDisplaySettingsA(nullptr, 0);
    EnumThreadWindows(GetCurrentThreadId(), HideWindowCallback, 0);
}

void MyAssertHandler(const char *filename, int line, int type, const char *fmt, ...)
{
    static SRWLOCK s_lock = SRWLOCK_INIT;
    static const char *s_files[1024];
    static int s_lines[1024];
    static int s_count;

    AcquireSRWLockExclusive(&s_lock);
    bool isKnown = s_count == ARRAY_COUNT(s_files);
    for (int i = 0; i < s_count && !isKnown; ++i)
        isKnown = s_files[i] == filename && s_lines[i] == line;
    if (!isKnown)
    {
        char path[MAX_PATH];
        snprintf(path, sizeof(path), "%s\\SUQOS_asserts.txt", Sys_ReportPath());
        if (FILE *file = fopen(path, "a"))
        {
            if (!s_count)
            {
                SYSTEMTIME now;
                GetLocalTime(&now);
                fprintf(file, "\n== %04d-%02d-%02d %02d:%02d:%02d ==\n", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
            }
            fprintf(file, "%s:%d (thread %lu): ", filename, line, GetCurrentThreadId());
            va_list args;
            va_start(args, fmt);
            vfprintf(file, fmt, args);
            va_end(args);
            fputc('\n', file);
            Sys_WriteCallerStack(file);
            fclose(file);
        }
        s_files[s_count] = filename;
        s_lines[s_count] = line;
        ++s_count;
    }
    ReleaseSRWLockExclusive(&s_lock);
}
