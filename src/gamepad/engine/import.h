#pragma once

// What the gamepad needs of the game.

#include <qcommon/state_structs.h>
#include <universal/q_shared.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace qos::gamepad::engine
{
using dvar_t = ::dvar_s;
using usercmd_s = usercmd_t;

inline constexpr int DVAR_NONE = 0;

inline constexpr int K_ENTER = 13;
inline constexpr int K_ESCAPE = 27;
inline constexpr int K_UPARROW = 154;
inline constexpr int K_DOWNARROW = 155;
inline constexpr int K_LEFTARROW = 156;
inline constexpr int K_RIGHTARROW = 157;
inline constexpr int K_INS = 161;
inline constexpr int K_DEL = 162;
inline constexpr int K_F4 = 170;
inline constexpr int K_F5 = 171;

dvar_t *Dvar_FindVar(const char *name) noexcept;
dvar_t *Dvar_RegisterBool(const char *, bool, int, const char *);
dvar_t *Dvar_RegisterFloat(const char *, float, float, float, int, const char *);
dvar_t *Dvar_RegisterInt(const char *, int, int, int, int, const char *);
dvar_t *Dvar_RegisterString(const char *, const char *, int, const char *);
void Dvar_SetBool(dvar_t *, bool) noexcept;
void Dvar_SetInt(dvar_t *, int) noexcept;
void Dvar_SetString(dvar_t *, const char *) noexcept;

int Sys_Milliseconds() noexcept;
bool menu_or_console_active() noexcept;
void emit_key(int key, bool down, unsigned time) noexcept;
bool emitting_controller_key() noexcept;
const char *key_binding(int key) noexcept; // null when nothing is bound
void add_command_text(const char *text);

// What the DLL's aim assist finds out for each frame (0x1149D290).
struct PadAimTarget
{
    int32_t entityNum;
    float clipMins[2];
    float clipMaxs[2];
    float position[3];
    float velocity[3];
    float distSqr;
    float crosshairDistSqr;
};

struct PadAimState
{
    bool initialized = false;
    float slowdownRegionWidth = 0.0f;
    float slowdownRegionHeight = 0.0f;
    float lockOnRegionWidth = 0.0f;
    float lockOnRegionHeight = 0.0f;
    float playerVelocity[3]{};
    float viewAxis[3][3]{};
    float adsLerp = 0.0f;
    PadAimTarget screenTargets[64]{};
    int32_t screenTargetCount = 0;
};
extern PadAimState g_padAim;
} // namespace qos::gamepad::engine
