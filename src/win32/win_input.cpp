#include "win_input.h"

#include <client/cl_keys.h>

#include <windowsx.h>
#include <cctype>
#include <deque>

namespace qos
{

static std::deque<InputEvent> s_events;
static int32_t s_rawX, s_rawY;

static int32_t MapKey(WPARAM virtualKey, LPARAM lParam)
{
    const bool extended = (lParam >> 24) & 1;
    if (((lParam >> 16) & 0xFF) == 0x29)
        return '~';
    if (virtualKey >= VK_F1 && virtualKey <= VK_F15)
        return K_F1 + (int32_t)(virtualKey - VK_F1);
    switch (virtualKey)
    {
    case VK_TAB: return K_TAB;
    case VK_RETURN: return extended ? K_KP_ENTER : K_ENTER;
    case VK_ESCAPE: return K_ESCAPE;
    case VK_SPACE: return K_SPACE;
    case VK_BACK: return K_BACKSPACE;
    case VK_CAPITAL: return K_CAPSLOCK;
    case VK_PAUSE: return K_PAUSE;
    case VK_MENU: return K_ALT;
    case VK_CONTROL: return K_CTRL;
    case VK_SHIFT: return K_SHIFT;
    case VK_UP: return extended ? K_UPARROW : K_KP_UPARROW;
    case VK_DOWN: return extended ? K_DOWNARROW : K_KP_DOWNARROW;
    case VK_LEFT: return extended ? K_LEFTARROW : K_KP_LEFTARROW;
    case VK_RIGHT: return extended ? K_RIGHTARROW : K_KP_RIGHTARROW;
    case VK_INSERT: return extended ? K_INS : K_KP_INS;
    case VK_DELETE: return extended ? K_DEL : K_KP_DEL;
    case VK_NEXT: return extended ? K_PGDN : K_KP_PGDN;
    case VK_PRIOR: return extended ? K_PGUP : K_KP_PGUP;
    case VK_HOME: return extended ? K_HOME : K_KP_HOME;
    case VK_END: return extended ? K_END : K_KP_END;
    case VK_CLEAR: return K_KP_5;
    case VK_NUMPAD0: return K_KP_INS;
    case VK_NUMPAD1: return K_KP_END;
    case VK_NUMPAD2: return K_KP_DOWNARROW;
    case VK_NUMPAD3: return K_KP_PGDN;
    case VK_NUMPAD4: return K_KP_LEFTARROW;
    case VK_NUMPAD5: return K_KP_5;
    case VK_NUMPAD6: return K_KP_RIGHTARROW;
    case VK_NUMPAD7: return K_KP_HOME;
    case VK_NUMPAD8: return K_KP_UPARROW;
    case VK_NUMPAD9: return K_KP_PGUP;
    case VK_DECIMAL: return K_KP_DEL;
    case VK_DIVIDE: return K_KP_SLASH;
    case VK_MULTIPLY: return K_KP_STAR;
    case VK_SUBTRACT: return K_KP_MINUS;
    case VK_ADD: return K_KP_PLUS;
    case VK_NUMLOCK: return K_KP_NUMLOCK;
    }
    const uint32_t letter = MapVirtualKeyA((UINT)virtualKey, MAPVK_VK_TO_CHAR) & 0xFF;
    return letter ? tolower((int)letter) : 0;
}

// The DLL has its own clock for com_frameTime but takes the time of a message as it is, from the start of Windows. So a
// key moves the player from the frame after the one it went down in, and for the whole of the one it goes up in.
// (0x10244F57)
static void PushKey(int32_t key, bool down)
{
    if (key)
        s_events.push_back({ InputEvent::Kind::Key, key, down, 0, 0, GetMessageTime() });
}

bool Input_WindowMessage(HWND window, uint32_t message, uint64_t wParam, int64_t lParam)
{
    switch (message)
    {
    case WM_INPUT:
    {
        RAWINPUT raw;
        UINT size = sizeof(raw);
        if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) != (UINT)-1
            && raw.header.dwType == RIM_TYPEMOUSE && !(raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
        {
            s_rawX += raw.data.mouse.lLastX;
            s_rawY += raw.data.mouse.lLastY;
        }
        return false; // Windows cleans up behind it
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: PushKey(MapKey((WPARAM)wParam, (LPARAM)lParam), true); return true;
    case WM_KEYUP:
    case WM_SYSKEYUP: PushKey(MapKey((WPARAM)wParam, (LPARAM)lParam), false); return true;
    case WM_CHAR: PushKey((int32_t)(wParam & 0xFF) | K_CHAR_FLAG, true); return true;
    case WM_LBUTTONDOWN: SetCapture(window); PushKey(K_MOUSE1, true); return true;
    case WM_LBUTTONUP: ReleaseCapture(); PushKey(K_MOUSE1, false); return true;
    case WM_RBUTTONDOWN: PushKey(K_MOUSE2, true); return true;
    case WM_RBUTTONUP: PushKey(K_MOUSE2, false); return true;
    case WM_MBUTTONDOWN: PushKey(K_MOUSE3, true); return true;
    case WM_MBUTTONUP: PushKey(K_MOUSE3, false); return true;
    case WM_XBUTTONDOWN: PushKey(HIWORD(wParam) == XBUTTON1 ? K_MOUSE4 : K_MOUSE5, true); return true;
    case WM_XBUTTONUP: PushKey(HIWORD(wParam) == XBUTTON1 ? K_MOUSE4 : K_MOUSE5, false); return true;
    case WM_MOUSEWHEEL:
    {
        const int32_t key = GET_WHEEL_DELTA_WPARAM((WPARAM)wParam) > 0 ? K_MWHEELUP : K_MWHEELDOWN;
        PushKey(key, true);
        PushKey(key, false);
        return true;
    }
    case WM_MOUSEMOVE:
        // Only the last place counts until the frame takes it.
        if (!s_events.empty() && s_events.back().kind == InputEvent::Kind::MouseMove)
            s_events.pop_back();
        s_events.push_back({ InputEvent::Kind::MouseMove, 0, false, GET_X_LPARAM((LPARAM)lParam), GET_Y_LPARAM((LPARAM)lParam), GetMessageTime() });
        return true;
    }
    return false;
}

bool Input_Next(InputEvent *event)
{
    if (s_events.empty())
        return false;
    *event = s_events.front();
    s_events.pop_front();
    return true;
}

void Input_UseRawMouse(HWND window, bool use)
{
    static bool s_isUsed;
    if (use == s_isUsed)
        return;
    const RAWINPUTDEVICE device = { 0x01, 0x02, (DWORD)(use ? 0 : RIDEV_REMOVE), use ? window : nullptr };
    if (RegisterRawInputDevices(&device, 1, sizeof(device)))
        s_isUsed = use;
}

void Input_TakeRawMouse(int32_t *dx, int32_t *dy)
{
    *dx = s_rawX;
    *dy = s_rawY;
    s_rawX = s_rawY = 0;
}

void Input_Clear()
{
    s_events.clear();
}

} // namespace qos
