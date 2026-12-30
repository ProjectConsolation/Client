#include "win_window.h"

#include <win32/win_input.h>

#include <stdexcept>

namespace qos
{

static HINSTANCE s_instance;
static bool s_quit;
static bool s_isActive = true;

void Win_SetInstance(HINSTANCE instance)
{
    s_instance = instance;
}

HINSTANCE Win_GetInstance()
{
    return s_instance;
}

bool Win_IsActive()
{
    return s_isActive;
}

void Win_Quit()
{
    s_quit = true;
}

bool Win_HasQuit()
{
    return s_quit;
}

void Win_PumpMessages()
{
    MSG message;
    while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE))
    {
        if (message.message == WM_QUIT)
            s_quit = true;
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
}

LRESULT CALLBACK Win_WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (Input_WindowMessage(window, message, wParam, lParam))
    {
        // Alt+F4 still has to close the window.
        if (message == WM_SYSKEYDOWN && wParam == VK_F4)
            s_quit = true;
        return message == WM_XBUTTONDOWN || message == WM_XBUTTONUP;
    }
    switch (message)
    {
    case WM_CLOSE: s_quit = true; return 0;
    case WM_ACTIVATEAPP:
        s_isActive = wParam != 0;
        Input_Clear();
        break;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT)
        {
            SetCursor(nullptr); // the menus draw their own
            return TRUE;
        }
        break;
    case WM_ERASEBKGND: return 1;
    case WM_SYSCOMMAND:
        // No menu by Alt, no screen saver.
        if ((wParam & 0xFFF0) == SC_KEYMENU || (wParam & 0xFFF0) == SC_SCREENSAVE)
            return 0;
        break;
    }
    return DefWindowProcA(window, message, wParam, lParam);
}

void Win_RegisterClass()
{
    WNDCLASSEXA windowClass{ sizeof(windowClass) };
    windowClass.lpfnWndProc = Win_WindowProc;
    windowClass.hInstance = s_instance;
    windowClass.hIcon = LoadIconA(s_instance, MAKEINTRESOURCEA(1));
    windowClass.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    windowClass.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    windowClass.lpszClassName = "JB_MP";
    if (!RegisterClassExA(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        throw std::runtime_error("EXE_ERR_COULDNT_REGISTER_WINDOW");
}

} // namespace qos
