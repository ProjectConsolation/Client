#include "gamepad_connect.h"

#include <aim_assist/aim_assist.h>
#include <client/cl_events.h>
#include <client/cl_gameconsole.h>
#include <client/cl_keys.h>
#include <client/cl_public.h>
#include <gamepad/engine/icons.h>
#include <gamepad/engine/import.h>
#include <gamepad/runtime.h>
#include <qcommon/com_base.h>
#include <qcommon/qcommon.h>
#include <ui/ui_public.h>

#include <cstring>
#include <exception>
#include <memory>

namespace qos
{

static std::unique_ptr<gamepad::runtime> s_runtime;

namespace gamepad::engine
{

PadAimState g_padAim;

dvar_t *Dvar_FindVar(const char *name) noexcept
{
    return const_cast<dvar_t *>(::Dvar_FindVar(name));
}

dvar_t *Dvar_RegisterBool(const char *name, bool value, int flags, const char *description)
{
    return const_cast<dvar_t *>(::Dvar_RegisterBool(name, value, (uint32_t)flags, description));
}

dvar_t *Dvar_RegisterFloat(const char *name, float value, float min, float max, int flags, const char *description)
{
    return const_cast<dvar_t *>(::Dvar_RegisterFloat(name, value, min, max, (uint32_t)flags, description));
}

dvar_t *Dvar_RegisterInt(const char *name, int value, int min, int max, int flags, const char *description)
{
    return const_cast<dvar_t *>(::Dvar_RegisterInt(name, value, min, max, (uint32_t)flags, description));
}

dvar_t *Dvar_RegisterString(const char *name, const char *value, int flags, const char *description)
{
    return const_cast<dvar_t *>(::Dvar_RegisterString(name, value, (uint32_t)flags, description));
}

void Dvar_SetBool(dvar_t *dvar, bool value) noexcept
{
    if (dvar)
        ::Dvar_SetBoolFromSource(dvar, value, DVAR_SOURCE_INTERNAL);
}

void Dvar_SetInt(dvar_t *dvar, int value) noexcept
{
    if (dvar)
        ::Dvar_SetIntFromSource(dvar, value, DVAR_SOURCE_INTERNAL);
}

void Dvar_SetString(dvar_t *dvar, const char *value) noexcept
{
    if (dvar)
        base::Dvar_SetText(dvar->name, value);
}

int Sys_Milliseconds() noexcept
{
    return base::Milliseconds();
}

bool menu_or_console_active() noexcept
{
    return Console_IsOpen() || CL_GetConnectionState() != CA_ACTIVE || Key_GetCatchers();
}

static bool s_emitsKey;

void emit_key(int key, bool down, unsigned time) noexcept
{
    s_emitsKey = true;
    CL_KeyEvent(key, down, (int32_t)time);
    s_emitsKey = false;
}

bool emitting_controller_key() noexcept
{
    return s_emitsKey;
}

const char *key_binding(int key) noexcept
{
    return Key_GetBinding(key);
}

void add_command_text(const char *text)
{
    base::Command_AddText(text);
}

} // namespace gamepad::engine

static void Status_f()
{
    base::Print(0, "%i gamepad(s), the player uses the %s. ui_controllerIcons: %s\n", (int)s_runtime->device_count(),
        s_runtime->keys().in_use() ? "gamepad" : "keyboard and mouse",
        gamepad::engine::displayed_icon_family(*s_runtime) == gamepad::mapping::glyph_family::xbox ? "xbox" : "ps3");
}

void Gamepad_Init()
{
    s_runtime = std::make_unique<gamepad::runtime>(false);
    s_runtime->engine_ready();
    base::Command_Add("controller_status", Status_f);
    // The menus of the mod call these.
    base::Command_Add("bindgpbuttonsconfigs", [] { s_runtime->binds().reapply_layout(); });
    base::Command_Add("bindgpsticksconfigs", [] {});
}

void Gamepad_Shutdown()
{
    s_runtime.reset();
}

void Gamepad_Frame()
{
    if (!s_runtime)
        return;
    try
    {
        s_runtime->frame();
    }
    catch (const std::exception &error)
    {
        // A pad that fails may not end the game, or leave its buttons held.
        s_runtime->keys().release_all();
        s_runtime->view().idle();
        base::Print(0, "gamepad: %s\n", error.what());
    }
}

bool Gamepad_IsInUse()
{
    return s_runtime && s_runtime->driving();
}

void Gamepad_NoteOtherInput()
{
    if (!s_runtime || gamepad::engine::emitting_controller_key())
        return;
    s_runtime->keys().note_other_input();
    s_runtime->view().idle();
}

static void CopyAimAssist()
{
    gamepad::engine::PadAimState &to = gamepad::engine::g_padAim;
    static_assert(sizeof(to.screenTargets[0]) == sizeof(AimScreenTarget));
    to.initialized = aaGlob.initialized;
    to.slowdownRegionWidth = aaGlob.tweakables.slowdownRegionWidth;
    to.slowdownRegionHeight = aaGlob.tweakables.slowdownRegionHeight;
    to.lockOnRegionWidth = aaGlob.tweakables.lockOnRegionWidth;
    to.lockOnRegionHeight = aaGlob.tweakables.lockOnRegionHeight;
    memcpy(to.viewAxis, aaGlob.viewAxis, sizeof(to.viewAxis));
    to.adsLerp = aaGlob.adsLerp;
    to.screenTargetCount = aaGlob.screenTargetCount;
    memcpy(to.screenTargets, aaGlob.screenTargets, sizeof(to.screenTargets));
}

void Gamepad_ApplyMove(usercmd_t *cmd, float *viewAngles, float seconds)
{
    if (!Gamepad_IsInUse() || gamepad::engine::menu_or_console_active())
        return;
    CopyAimAssist();
    s_runtime->view().apply_move(0, *cmd, viewAngles, seconds);
}

bool Gamepad_ShowsKey(int32_t key)
{
    return gamepad::mapping::is_controller_key(key) == Gamepad_IsInUse();
}

const char *Gamepad_CommandFor(const char *command)
{
    return Gamepad_IsInUse() ? gamepad::engine::controller_command_for(command) : command;
}

const char *Gamepad_KeyText(int32_t key)
{
    const auto button = gamepad::mapping::key_from_keynum(key);
    if (!button || !Gamepad_IsInUse())
        return nullptr;
    return gamepad::engine::displayed_button_icon(*s_runtime, *button);
}

} // namespace qos
