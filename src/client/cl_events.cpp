#include "cl_events.h"

#include <cgame/cg_connect.h>
#include <client/cl_gameconsole.h>
#include <client/cl_keys.h>
#include <client/cl_message.h>
#include <client/cl_public.h>
#include <gamepad/gamepad_connect.h>
#include <gfx_d3d/r_init.h>
#include <qcommon/com_base.h>
#include <sound/snd_public.h>
#include <ui/ui_public.h>
#include <win32/win_input.h>
#include <win32/win_window.h>

namespace qos
{

static dvar_s *m_rawInput;

// SUQOS: DEVIATION - m_rawInput of the Client mod, off by default as in the stock game
void CL_InitMouse()
{
    base::DvarDef def;
    def.name = "m_rawInput";
    def.type = base::DvarType::Bool;
    def.flags = 0x1; // archived
    def.description = "Use raw mouse input";
    m_rawInput = base::Dvar_Register(def);
}

// The mouse turns the player: it is put back into the middle of the window each frame, as in the DLL (IN_MouseMove).
static void HandleGameMouse(bool isPlaying)
{
    static bool s_wasPlaying;
    const HWND window = R_GetWindow();
    base::DvarValue raw;
    base::Dvar_Read(m_rawInput, &raw);
    Input_UseRawMouse(window, raw.enabled);
    int32_t rawX, rawY;
    Input_TakeRawMouse(&rawX, &rawY);
    if (!isPlaying || !Win_IsActive() || GetForegroundWindow() != window)
    {
        s_wasPlaying = false;
        return;
    }
    RECT client;
    GetClientRect(window, &client);
    POINT middle = { (client.right - client.left) / 2, (client.bottom - client.top) / 2 };
    ClientToScreen(window, &middle);
    POINT now;
    GetCursorPos(&now);
    if (raw.enabled)
    {
        if (s_wasPlaying && (rawX || rawY))
        {
            Gamepad_NoteOtherInput();
            CL_MouseEvent(rawX, rawY);
        }
    }
    else if (s_wasPlaying && (now.x != middle.x || now.y != middle.y))
    {
        Gamepad_NoteOtherInput();
        CL_MouseEvent(now.x - middle.x, now.y - middle.y);
    }
    if (now.x != middle.x || now.y != middle.y)
        SetCursorPos(middle.x, middle.y);
    s_wasPlaying = true;
}

// Escape opens the menu of the match. (in 0x1031A680)
static void EscapeKey()
{
    switch (CL_GetConnectionState())
    {
    case CA_LOGO: // 0x1031E4A0
        CL_SetLogoState(false);
        SND_StopSounds(SND_STOP_ALL);
        return;
    case CA_CINEMATIC:
    case CA_CHALLENGING:
    case CA_CONNECTING:
    case CA_CONNECTED:
        return;
    case CA_ACTIVE:
        UI_SetActiveMenu(0, UI_INGAME_MENU);
        return;
    default:
        UI_SetActiveMenu(0, UI_MAIN_MENU);
        return;
    }
}

// A key that is held sends more events. The menus take them only for the arrows and pages, the lines for typing take
// them for all but Escape. (in 0x1031A680)
static bool IsRepeatUsed(int32_t key, int32_t catchers)
{
    if (catchers & (KEYCATCH_CONSOLE | KEYCATCH_MESSAGE))
        return key != K_ESCAPE;
    if (!(catchers & KEYCATCH_UI))
        return false;
    if (key == K_LEFTARROW || key == K_RIGHTARROW)
        return UI_GetActiveMenu() == UI_SCRIPT_MENU;
    return key == K_UPARROW || key == K_DOWNARROW || key == K_PGDN || key == K_PGUP;
}

// jb_mp_s: 0x1031A680; a typed letter: 0x1031A1D0
void CL_KeyEvent(int32_t key, bool down, int32_t time)
{
    const int32_t catchers = Key_GetCatchers();
    if (key & K_CHAR_FLAG)
    {
        if (catchers & KEYCATCH_UI)
            UI_KeyEvent(0, key, down);
        else if (catchers & KEYCATCH_MESSAGE && down)
            Message_Key(key);
        return;
    }
    static bool s_isDown[KEY_COUNT];
    if (key >= 0 && key < KEY_COUNT)
    {
        const bool isRepeat = down && s_isDown[key];
        s_isDown[key] = down;
        if (isRepeat && !IsRepeatUsed(key, catchers))
            return;
    }
    if (down && !catchers && (key < 128 || key == K_MOUSE1) && CL_GetConnectionState() == CA_LOGO)
        key = K_ESCAPE; // any key ends the logo
    if (key == K_ESCAPE)
    {
        if (!down)
            return;
        if (catchers & KEYCATCH_MESSAGE)
            Message_Key(key);
        else if (catchers & KEYCATCH_UI)
            UI_KeyEvent(0, key, true);
        else
            EscapeKey();
        return;
    }
    if (CG_ScoreboardKey(key, down))
        return;
    if (!down)
    {
        // What a key has started ends with it, whoever has the keys now.
        Key_RunBinding(key, false, time);
        if (catchers & KEYCATCH_UI)
            UI_KeyEvent(0, key, false);
        return;
    }
    if (catchers & KEYCATCH_UI)
    {
        // With cl_bypassMouseInput the player still aims and shoots while a menu is open. jb_mp_s: 0x10318D30
        const bool isMouse = key >= K_MOUSE1 && key <= K_MOUSE3;
        if (!base::Dvar_Number("cl_bypassMouseInput") || (!isMouse && UI_CheckExecKey(key)))
        {
            UI_KeyEvent(0, key, true);
            return;
        }
    }
    if (catchers & KEYCATCH_MESSAGE)
        Message_Key(key);
    else
        Key_RunBinding(key, true, time);
}

static bool IsPlaying()
{
    return CL_GetConnectionState() == CA_ACTIVE && !(Key_GetCatchers() & ~KEYCATCH_MESSAGE);
}

void CL_UpdateMouse()
{
    HandleGameMouse(IsPlaying());
}

void CL_HandleInput()
{
    if (!Win_IsActive())
        Console_LostFocus();
    InputEvent event;
    while (Input_Next(&event))
    {
        if (Console_HandleInput(event))
            continue;
        Gamepad_NoteOtherInput();
        if (event.kind == InputEvent::Kind::MouseMove)
        {
            if (!IsPlaying())
                UI_MouseEvent(event.x, event.y);
        }
        else
            CL_KeyEvent(event.key, event.down, event.time);
    }
    CL_UpdateMouse();
}

} // namespace qos
