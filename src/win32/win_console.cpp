#include "win_console.h"

#include <qcommon/com_base.h>
#include <win32/win_window.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include <windows.h>

namespace qos
{

struct WinConData
{
    HWND hWnd = nullptr;
    HWND hwndBuffer = nullptr;
    HWND codLogo = nullptr;
    HFONT hfBufferFont = nullptr;
    HWND hwndInputLine = nullptr;
    WNDPROC sysInputLineWndProc = nullptr;
    int32_t windowWidth = 0;
    int32_t windowHeight = 0;
    uint32_t totalChars = 0;
    std::mutex mutex;
    std::string pendingText;
    std::vector<std::string> pendingCommands;
    std::vector<std::string> history;
    size_t historyIndex = 0;
};
static WinConData s_wcd;
static constexpr size_t MAX_EARLY_TEXT = 0x40000;

static void Conbuf_CleanText(const char *source, std::string &target)
{
    target.clear();
    if (!source)
        return;
    target.reserve(strlen(source) + 64);
    for (const char *s = source; *s;)
    {
        if (s[0] == '\n' && s[1] == '\r')
        {
            target += "\r\n";
            s += 2;
        }
        else if (s[0] == '\r' || s[0] == '\n')
        {
            target += "\r\n";
            ++s;
        }
        else if (s[0] == '^' && s[1] && s[1] != '^' && s[1] >= '0' && s[1] <= '9')
        {
            s += 2;
        }
        else
        {
            target += *s++;
        }
    }
}

static void Conbuf_AppendText(const char *msg)
{
    if (!s_wcd.hwndBuffer || !msg || !*msg)
        return;
    const size_t len = strlen(msg);
    const char *source = len <= 0x3FFF ? msg : &msg[len - 0x3FFF];
    std::string target;
    Conbuf_CleanText(source, target);
    if (target.empty())
        return;

    s_wcd.totalChars += (uint32_t)target.size();
    if (s_wcd.totalChars > 0x40000)
    {
        const int32_t lines = (int32_t)SendMessageA(s_wcd.hwndBuffer, EM_GETLINECOUNT, 0, 0);
        const int32_t cutIndex = (int32_t)SendMessageA(s_wcd.hwndBuffer, EM_LINEINDEX, (WPARAM)(lines / 2), 0);
        if (cutIndex > 0)
        {
            SendMessageA(s_wcd.hwndBuffer, EM_SETSEL, 0, cutIndex);
            SendMessageA(s_wcd.hwndBuffer, EM_REPLACESEL, 0, (LPARAM)"");
            s_wcd.totalChars = (uint32_t)GetWindowTextLengthA(s_wcd.hwndBuffer) + (uint32_t)target.size();
        }
        else
        {
            SendMessageA(s_wcd.hwndBuffer, EM_SETSEL, 0, -1);
            s_wcd.totalChars = (uint32_t)target.size();
        }
    }
    else
    {
        SendMessageA(s_wcd.hwndBuffer, EM_SETSEL, 0xFFFFu, 0xFFFF);
    }

    SendMessageA(s_wcd.hwndBuffer, EM_LINESCROLL, 0, 0xFFFF);
    SendMessageA(s_wcd.hwndBuffer, EM_SCROLLCARET, 0, 0);
    SendMessageA(s_wcd.hwndBuffer, EM_REPLACESEL, 0, (LPARAM)target.c_str());
}

static LRESULT CALLBACK ConWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg)
    {
    case WM_SIZE:
    {
        const int32_t top = s_wcd.codLogo ? 70 : 6;
        const int32_t width = std::max<int32_t>(100, LOWORD(lParam) - 12);
        const int32_t height = std::max<int32_t>(60, HIWORD(lParam) - top - 32);
        if (s_wcd.hwndBuffer)
            SetWindowPos(s_wcd.hwndBuffer, nullptr, 6, top, width, height, SWP_NOZORDER);
        if (s_wcd.hwndInputLine)
            SetWindowPos(s_wcd.hwndInputLine, nullptr, 6, top + height + 6, width, 20, SWP_NOZORDER);
        s_wcd.windowWidth = LOWORD(lParam);
        s_wcd.windowHeight = HIWORD(lParam);
        break;
    }
    case WM_ACTIVATE:
        if (LOWORD(wParam) && s_wcd.hwndInputLine)
            SetFocus(s_wcd.hwndInputLine);
        break;
    case WM_CLOSE:
        Win_Quit();
        return 0;
    case WM_DESTROY:
        s_wcd.hWnd = nullptr;
        s_wcd.hwndBuffer = nullptr;
        s_wcd.hwndInputLine = nullptr;
        s_wcd.codLogo = nullptr;
        if (s_wcd.hfBufferFont)
        {
            DeleteObject(s_wcd.hfBufferFont);
            s_wcd.hfBufferFont = nullptr;
        }
        break;
    }
    return DefWindowProcA(hWnd, uMsg, wParam, lParam);
}

static void SetInputHistory(int32_t delta)
{
    if (s_wcd.history.empty())
        return;
    const int32_t index = std::clamp<int32_t>((int32_t)s_wcd.historyIndex + delta, 0, (int32_t)s_wcd.history.size());
    s_wcd.historyIndex = (size_t)index;
    const char *text = s_wcd.historyIndex < s_wcd.history.size() ? s_wcd.history[s_wcd.historyIndex].c_str() : "";
    SetWindowTextA(s_wcd.hwndInputLine, text);
    const int32_t len = (int32_t)strlen(text);
    SendMessageA(s_wcd.hwndInputLine, EM_SETSEL, len, len);
}

static LRESULT CALLBACK InputLineWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg)
    {
    case WM_KILLFOCUS:
        if ((HWND)wParam == s_wcd.hWnd)
        {
            SetFocus(hWnd);
            return 0;
        }
        break;
    case WM_KEYDOWN:
        if (wParam == VK_UP)
        {
            SetInputHistory(-1);
            return 0;
        }
        if (wParam == VK_DOWN)
        {
            SetInputHistory(1);
            return 0;
        }
        if (wParam == VK_TAB)
        {
            char buf[512] = {};
            GetWindowTextA(hWnd, buf, sizeof(buf));
            const std::string completed = base::Console_CompleteName(buf);
            if (!completed.empty())
            {
                SetWindowTextA(hWnd, completed.c_str());
                const int32_t len = (int32_t)completed.size();
                SendMessageA(hWnd, EM_SETSEL, len, len);
            }
            return 0;
        }
        break;
    case WM_CHAR:
        if (wParam == '\t')
            return 0;
        if (wParam == '\r')
        {
            char inputBuffer[1024] = {};
            GetWindowTextA(s_wcd.hwndInputLine, inputBuffer, sizeof(inputBuffer));
            SetWindowTextA(s_wcd.hwndInputLine, "");
            if (inputBuffer[0])
            {
                std::lock_guard lock(s_wcd.mutex);
                if (s_wcd.history.empty() || s_wcd.history.back() != inputBuffer)
                    s_wcd.history.emplace_back(inputBuffer);
                s_wcd.historyIndex = s_wcd.history.size();
                s_wcd.pendingCommands.emplace_back(inputBuffer);
            }
            base::Print(0, "]%s\n", inputBuffer);
            return 0;
        }
        break;
    }
    return CallWindowProcA(s_wcd.sysInputLineWndProc, hWnd, uMsg, wParam, lParam);
}

void Win_ConsoleAddText(int32_t severity, const char *text)
{
    (void)severity;
    if (!text || !*text)
        return;
    std::lock_guard lock(s_wcd.mutex);
    s_wcd.pendingText += text;
    if (s_wcd.pendingText.size() > MAX_EARLY_TEXT)
        s_wcd.pendingText.erase(0, s_wcd.pendingText.size() - MAX_EARLY_TEXT);
}

void Win_OpenConsole()
{
    if (s_wcd.hWnd)
    {
        ShowWindow(s_wcd.hWnd, SW_SHOW);
        return;
    }

    const HINSTANCE hInstance = Win_GetInstance();
    static constexpr DWORD dwStyle = WS_OVERLAPPED | WS_BORDER | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_SIZEBOX;
    WNDCLASSA wndClass{};
    wndClass.lpfnWndProc = ConWndProc;
    wndClass.hInstance = hInstance;
    wndClass.hIcon = LoadIconA(hInstance, MAKEINTRESOURCEA(1));
    wndClass.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wndClass.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wndClass.lpszClassName = "SUQOS WinConsole";
    RegisterClassA(&wndClass);

    RECT rect = { 0, 0, 620, 450 };
    AdjustWindowRect(&rect, dwStyle, FALSE);

    HDC hDC = GetDC(GetDesktopWindow());
    const int32_t swidth = GetDeviceCaps(hDC, HORZRES);
    const int32_t sheight = GetDeviceCaps(hDC, VERTRES);
    ReleaseDC(GetDesktopWindow(), hDC);

    s_wcd.windowWidth = rect.right - rect.left + 1;
    s_wcd.windowHeight = rect.bottom - rect.top + 1;

    s_wcd.hWnd = CreateWindowExA(0, "SUQOS WinConsole", "SUQOS Console", dwStyle, (swidth - 620) / 2,
        (sheight - 450) / 2, s_wcd.windowWidth, s_wcd.windowHeight, nullptr, nullptr, hInstance, nullptr);
    if (!s_wcd.hWnd)
        return;

    hDC = GetDC(s_wcd.hWnd);
    const int32_t cHeight = -MulDiv(8, GetDeviceCaps(hDC, LOGPIXELSY), 72);
    s_wcd.hfBufferFont = CreateFontA(
        cHeight, 0, 0, 0, FW_LIGHT, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, FIXED_PITCH | FF_MODERN, "Courier New");
    ReleaseDC(s_wcd.hWnd, hDC);

    HANDLE logo = LoadImageA(nullptr, "jblogo.bmp", IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
    if (!logo)
        logo = LoadImageA(nullptr, "logo.bmp", IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
    if (logo)
    {
        s_wcd.codLogo = CreateWindowExA(
            0, "Static", nullptr, WS_CHILD | WS_VISIBLE | SS_BITMAP, 5, 5, 0, 0, s_wcd.hWnd, (HMENU)1, hInstance, nullptr);
        SendMessageA(s_wcd.codLogo, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)logo);
    }

    const int32_t top = s_wcd.codLogo ? 70 : 6;
    const int32_t bufHeight = s_wcd.codLogo ? 324 : 388;
    s_wcd.hwndInputLine = CreateWindowExA(0, "edit", nullptr,
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_LEFT | ES_AUTOHSCROLL, 6, 400, 608, 20, s_wcd.hWnd, (HMENU)101,
        hInstance, nullptr);
    s_wcd.hwndBuffer = CreateWindowExA(0, "edit", nullptr,
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY, 6, top, 606,
        bufHeight, s_wcd.hWnd, (HMENU)100, hInstance, nullptr);
    SendMessageA(s_wcd.hwndBuffer, WM_SETFONT, (WPARAM)s_wcd.hfBufferFont, 0);
    SendMessageA(s_wcd.hwndInputLine, WM_SETFONT, (WPARAM)s_wcd.hfBufferFont, 0);

    s_wcd.sysInputLineWndProc = (WNDPROC)SetWindowLongPtrA(
        s_wcd.hwndInputLine, GWLP_WNDPROC, (LONG_PTR)InputLineWndProc);

    ShowWindow(s_wcd.hWnd, SW_SHOW);
    SetFocus(s_wcd.hwndInputLine);
    Win_ConsoleFrame();
}

void Win_ConsoleFrame()
{
    if (!s_wcd.hwndBuffer)
        return;
    std::string text;
    std::vector<std::string> commands;
    {
        std::lock_guard lock(s_wcd.mutex);
        text.swap(s_wcd.pendingText);
        commands.swap(s_wcd.pendingCommands);
    }
    if (!text.empty())
        Conbuf_AppendText(text.c_str());
    for (const std::string &cmd : commands)
        base::Command_AddText((cmd + "\n").c_str());
}

} // namespace qos
