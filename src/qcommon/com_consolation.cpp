#include "com_consolation.h"

#include <universal/q_shared.h>
#include <qcommon/qcommon.h>

namespace qos
{

static constexpr uint32_t LOCKED = DVAR_LATCH | DVAR_ROM | DVAR_INIT;
static const char *const s_drawFpsModes[] = { "Off", "Simple", "Detailed", "Detailed 3", "Detailed 4", "Detailed 5",
    "Detailed 6", "Detailed 7", nullptr };

// name, default, limits, flags to add, flags to take away, names. patches.cpp and game/dvars.cpp of the mod
static const DvarOverride s_modDvars[] = {
    { "sv_cheats", "1", false, 0.0f, 0.0f, DVAR_ARCHIVE, LOCKED },
    { "monkeytoy", "0" },
    { "developer", nullptr, false, 0.0f, 0.0f, 0, LOCKED },

    // the picture
    { "com_maxfps", "85", false, 0.0f, 0.0f, DVAR_ARCHIVE, LOCKED | DVAR_CHEAT },
    { "r_vsync", "0" },
    { "r_fullscreen", "0", false, 0.0f, 0.0f, DVAR_ARCHIVE | DVAR_LATCH, DVAR_ROM | DVAR_INIT },
    { "r_aaSamples", nullptr, true, 1.0f, 16.0f },
    { "r_blur_extra", "0" },
    { "r_lodScale", "0", true, 0.0f, 3.0f, DVAR_ARCHIVE, LOCKED | DVAR_CHEAT },
    { "vid_xpos", nullptr, false, 0.0f, 0.0f, DVAR_ARCHIVE, LOCKED },
    { "vid_ypos", nullptr, false, 0.0f, 0.0f, DVAR_ARCHIVE, LOCKED },
    { "cg_fov", "65", true, 0.0f, 160.0f, DVAR_ARCHIVE, LOCKED | DVAR_CHEAT },
    { "cg_fovScale", "1", true, 0.0f, 2.0f, DVAR_ARCHIVE, LOCKED | DVAR_CHEAT },
    { "cg_drawFPS", nullptr, false, 0.0f, 0.0f, DVAR_ARCHIVE, LOCKED, s_drawFpsModes },
    { "cg_debugInfoCornerOffset", "0 0" },
    { "cg_drawWatermark", "1" },
    { "cg_drawVersion", "1" },
    { "safeArea_horizontal", "0.85" },
    { "safeArea_vertical", "0.85" },
    { "cl_drawping", "1" },
    { "cg_reloadHint", "1" },
    { "cg_overheadNamesFont", "2" },
    { "cg_overheadNamesSize", "0.5", true, 0.0f, 1.0f, DVAR_ARCHIVE, 0 },
    { "ui_smallFont", "0", false, 0.0f, 0.0f, DVAR_ARCHIVE, 0 },
    { "ui_bigFont", "0", false, 0.0f, 0.0f, DVAR_ARCHIVE, 0 },
    { "ui_extraBigFont", "0", false, 0.0f, 0.0f, DVAR_ARCHIVE, 0 },

    // movement and input
    { "jump_height", "41", true, 0.0f, 1000.0f, DVAR_ARCHIVE, LOCKED | DVAR_CHEAT | DVAR_CODINFO },
    { "g_speed", "210", true, 0.0f, 1000.0f, DVAR_ARCHIVE, LOCKED },
    { "pm_airborneBobScale", "0" },
    { "g_anyTwoWeapons", "1" },
    { "sv_allowKillcams", "1" },
    { "m_rawInput", "1" },
    { "input_viewSensitivity", "1", true, 0.01f, 30.0f, DVAR_ARCHIVE, 0 },
    { "cl_yawspeed", nullptr, false, 0.0f, 0.0f, DVAR_ARCHIVE, LOCKED },
    { "cl_pitchspeed", nullptr, false, 0.0f, 0.0f, DVAR_ARCHIVE, LOCKED },
    { "cl_yawspeed_ads", nullptr, false, 0.0f, 0.0f, DVAR_ARCHIVE, LOCKED },
    { "cl_pitchspeed_ads", nullptr, false, 0.0f, 0.0f, DVAR_ARCHIVE, LOCKED },
};

void Com_UseConsolationDvars()
{
    for (const DvarOverride &change : s_modDvars)
        Dvar_AddOverride(change);
}

} // namespace qos
