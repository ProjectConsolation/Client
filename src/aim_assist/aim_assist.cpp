#include "aim_assist.h"

#include <EffectsCore/fx_system.h>
#include <bgame/bg_dvars.h>
#include <bgame/bg_math.h>
#include <bgame/bg_public.h>
#include <cgame/cg_dvars.h>
#include <cgame/cg_import.h>
#include <cgame/cg_local.h>
#include <cgame/cg_math.h>
#include <client/cl_public.h>
#include <qcommon/cm_public.h>
#include <qcommon/qcommon.h>
#include <ui/screen_placement.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace qos
{

constexpr int32_t MAX_AIM_TARGETS = 64;
constexpr uint32_t MASK_AIM_TARGET = 0x802003; // what a trace to a target stops at
constexpr uint32_t EF_AIM_ASSIST = 0x800;      // a brush model that wants to be a target
constexpr uint32_t OTHERFLAG_NO_AIM_TARGETS = 0x2; // my name

struct AimTarget
{
    int32_t entIndex;
    float worldDistSqr;
    float mins[3];
    float maxs[3];
    float velocity[3];
};
static_assert(sizeof(AimTarget) == 0x2C);

// The DLL keeps two lists, one for the server of single player and one for the client.
struct AimTargetGlob // 0x1149E6C0
{
    AimTarget targets[MAX_AIM_TARGETS];
    int32_t targetCount;
};
static AimTargetGlob atGlob;
AimAssistGlobals aaGlob;

struct AimDvars
{
    const dvar_t *sentientRadius;
    const dvar_t *slowdownRegionWidth, *slowdownRegionHeight;
    const dvar_t *autoAimRegionWidth, *autoAimRegionHeight;
    const dvar_t *autoMeleeRegionWidth, *autoMeleeRegionHeight;
    const dvar_t *lockOnRegionWidth, *lockOnRegionHeight;
    const dvar_t *autoMeleeEnabled, *autoMeleeLerp, *autoMeleeRange;
};
static AimDvars s_aimDvars;

// jb_mp_s: 0x102792F0, 0x1027BA50. The turn rates of the gamepad are in src/gamepad.
void AimAssist_RegisterDvars()
{
    const auto number = [](const char *name, float value, float max, const char *description) {
        return ::Dvar_RegisterFloat(name, value, 0.0f, max, DVAR_CHEAT, description);
    };
    AimDvars &d = s_aimDvars;
    d.sentientRadius = number("aim_target_sentient_radius", 10.0f, 128.0f,
        "The radius used to calculate target bounds for a sentient(actor or player)");
    d.slowdownRegionWidth = number("aim_slowdown_region_width", 90.0f, 640.0f, "The screen width of the aim slowdown region");
    d.slowdownRegionHeight = number("aim_slowdown_region_height", 90.0f, 480.0f, "The screen height of the aim assist slowdown region");
    d.autoAimRegionWidth = number("aim_autoaim_region_width", 80.0f, 640.0f,
        "The width of the auto aim region in virtual screen coordinates (0 - 640)");
    d.autoAimRegionHeight = number("aim_autoaim_region_height", 90.0f, 480.0f,
        "The height of the auto aim region in virtual screen coordinates (0 - 480)");
    d.autoMeleeRegionWidth = number("aim_automelee_region_width", 320.0f, 640.0f,
        "The width of the auto melee region in virtual screen coordinates (0 - 640)");
    d.autoMeleeRegionHeight = number("aim_automelee_region_height", 240.0f, 480.0f,
        "The height of the auto melee region in virtual screen coordinates (0 - 480)");
    d.lockOnRegionWidth = number("aim_lockon_region_width", 90.0f, 640.0f,
        "The width of the auto aim region in virtual screen coordinates(0-640)");
    d.lockOnRegionHeight = number("aim_lockon_region_height", 90.0f, 480.0f,
        "The height of the auto aim region in virtual screen coordinates(0-480)");
    d.autoMeleeEnabled = ::Dvar_RegisterBool("aim_automelee_enabled", true, DVAR_CHEAT, "Turn on auto melee");
    d.autoMeleeLerp = number("aim_automelee_lerp", 40.0f, 100.0f,
        "The rate in degrees per second that the auto melee will converge to its target");
    d.autoMeleeRange = number("aim_automelee_range", 128.0f, 255.0f, "The range of the auto melee");
}

// jb_mp_s: 0x10279400, 0x1027CA90 without the graphs
void AimAssist_Init()
{
    atGlob = {};
    aaGlob = {};
    aaGlob.autoMeleeTargetEnt = ENTITYNUM_NONE;
}

// ---- the targets in the world ----

void AimTarget_ClearTargetList()
{
    atGlob.targetCount = 0;
}

static uint32_t HeadTag()
{
    static const uint32_t tag = cgi.internString("head");
    return tag;
}

// jb_mp_s: 0x10279460
static void AimTarget_GetTagPos(const centity_t *cent, float *pos)
{
    DObj_s *const obj = CG_GetClientDObj(cent->nextState.number);
    if (obj && CG_DObjGetWorldTagPos(&cent->pose, obj, HeadTag(), pos))
        return;
    // SUQOS: DEVIATION - the DLL ends the match with an error when there is no such tag.
    bg_math::Vec3Copy(cent->pose.origin, pos);
}

// jb_mp_s: 0x102794E0
static void AimTarget_GetTargetBounds(const centity_t *cent, float *mins, float *maxs)
{
    if (cent->nextState.eType != ET_PLAYER)
    {
        CM_ModelBounds((uint32_t)cent->nextState.index, mins, maxs);
        return;
    }
    float head[3];
    AimTarget_GetTagPos(cent, head);
    const float radius = s_aimDvars.sentientRadius->current.value;
    mins[0] = mins[1] = -radius;
    mins[2] = 0.0f;
    maxs[0] = maxs[1] = radius;
    maxs[2] = head[2] - cent->pose.origin[2];
}

// jb_mp_s: 0x10279870
static float AimTarget_GetTargetRadius(const centity_t *cent)
{
    if (cent->nextState.eType == ET_PLAYER)
        return s_aimDvars.sentientRadius->current.value;
    float mins[3], maxs[3];
    AimTarget_GetTargetBounds(cent, mins, maxs);
    float lengthSqr = 0.0f;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float corner = std::max<float>(std::fabs(mins[i]), std::fabs(maxs[i]));
        lengthSqr += corner * corner;
    }
    return std::sqrt(lengthSqr);
}

// jb_mp_s: 0x10279B30
static bool AimTarget_IsTargetValid(const centity_t *cent)
{
    const entityState_t &state = cent->nextState;
    if (state.eType == ET_PLAYER)
    {
        const clientInfo_t &target = cg.bgs.clientinfo[state.clientNum];
        if (!target.infoValid || !target.model[0])
            return false;
        const team_t team = cg.bgs.clientinfo[cg.predictedPlayerState.clientNum].team;
        if (target.team == team && team)
            return false;
    }
    else if (!(state.lerp.eFlags & EF_AIM_ASSIST) || state.solid != SOLID_BMODEL)
    {
        return false;
    }
    float ahead = 0.0f;
    for (int32_t i = 0; i < 3; ++i)
        ahead += (cent->pose.origin[i] - cg.predictedPlayerState.origin[i]) * cg.refdef.viewaxis[0][i];
    return AimTarget_GetTargetRadius(cent) + ahead >= 0.0f;
}

// jb_mp_s: 0x102798B0
static bool AimTarget_IsTargetVisible(const centity_t *cent)
{
    float target[3];
    if (cent->nextState.eType == ET_PLAYER)
    {
        AimTarget_GetTagPos(cent, target);
    }
    else // 0x10279790
    {
        float mins[3], maxs[3];
        AimTarget_GetTargetBounds(cent, mins, maxs);
        for (int32_t i = 0; i < 3; ++i)
            target[i] = cent->pose.origin[i] + (mins[i] + maxs[i]) * 0.5f;
    }
    static const float zero[3] = {};
    const float *const eye = cg.refdef.vieworg;
    trace_t trace;
    cgi.trace(&trace, eye, zero, zero, target, cg.predictedPlayerState.clientNum, MASK_AIM_TARGET);
    if (trace.fraction != 1.0f && Trace_GetEntityHitId(&trace) != cent->nextState.number)
    {
        if (cent->nextState.solid != SOLID_BMODEL)
            return false;
        float end[3];
        for (int32_t i = 0; i < 3; ++i)
            end[i] = eye[i] + (target[i] - eye[i]) * trace.fraction;
        if (!CM_TransformedPointContents(end, (uint32_t)cent->nextState.index, cent->pose.origin, cent->pose.angles))
            return false;
    }
    return cgi.getVisibility(eye, target) > 0.0001f;
}

// The nearest first. Into a list of T that is sorted by key: 0x10279330, 0x1027A660
template <typename T>
static void InsertTarget(T *list, int32_t *count, const T &target, float T::*key)
{
    T *const place = std::upper_bound(list, list + *count, target, [key](const T &a, const T &b) { return a.*key < b.*key; });
    const int32_t index = (int32_t)(place - list);
    if (index >= MAX_AIM_TARGETS)
        return;
    if (*count == MAX_AIM_TARGETS)
        --*count;
    memmove(place + 1, place, sizeof(T) * (size_t)(*count - index));
    *place = target;
    ++*count;
}

// jb_mp_s: 0x10279CA0, 0x10279590
void AimTarget_ProcessEntity(const centity_t *cent)
{
    const playerState_t &ps = cg.predictedPlayerState;
    if (ps.otherFlags & OTHERFLAG_NO_AIM_TARGETS)
        return;
    switch (ps.pm_type)
    {
    case 2: // noclip, ufo, spectator and the like, and the dead
    case 3:
    case 4:
    case 5:
    case 11:
    case 12: return;
    default: break;
    }
    if (!AimTarget_IsTargetValid(cent) || !AimTarget_IsTargetVisible(cent))
        return;
    AimTarget target{};
    target.entIndex = cent->nextState.number;
    target.worldDistSqr = bg_math::Vec3DistanceSq(cent->pose.origin, ps.origin);
    AimTarget_GetTargetBounds(cent, target.mins, target.maxs);
    const float seconds = (float)((float)(cg.nextSnap->serverTime - cg.snap->serverTime) * 0.001);
    if (seconds > 0.0f)
    {
        float from[3], to[3];
        BG_EvaluateTrajectory(&cent->currentState.pos, cg.snap->serverTime, from);
        BG_EvaluateTrajectory(&cent->nextState.lerp.pos, cg.nextSnap->serverTime, to);
        for (int32_t i = 0; i < 3; ++i)
            target.velocity[i] = (to[i] - from[i]) * (1.0f / seconds);
    }
    InsertTarget(atGlob.targets, &atGlob.targetCount, target, &AimTarget::worldDistSqr);
}

// ---- the targets on the screen ----

// The DLL makes a matrix of this and turns every point with it. jb_mp_s: 0x10279E60 and in 0x1027AB00
static bool AimAssist_XfmWorldPointToClipSpace(const float *point, float *out)
{
    constexpr float scale = 0.99951171875f;
    const float (*const axis)[3] = aaGlob.viewAxis;
    float local[3] = {};
    for (int32_t i = 0; i < 3; ++i)
        for (int32_t k = 0; k < 3; ++k)
            local[i] += (point[k] - aaGlob.viewOrigin[k]) * axis[i][k];
    const float w = local[0];
    if (w <= 0.0f)
        return false;
    out[0] = -local[1] * scale / aaGlob.tanHalfFovX / w;
    out[1] = -(local[2] * scale / aaGlob.tanHalfFovY / w);
    out[2] = (w * scale - scale) / w;
    return true;
}

// jb_mp_s: 0x1027AB00
static bool AimAssist_ConvertToClipBounds(const AimTarget &target, const centity_t *cent, float (*clipBounds)[3])
{
    float axis[3][3];
    AnglesToAxis(cent->pose.angles, axis);
    for (int32_t i = 0; i < 3; ++i)
    {
        clipBounds[0][i] = 131072.0f;
        clipBounds[1][i] = -131072.0f;
    }
    for (int32_t corner = 0; corner < 8; ++corner)
    {
        const float local[3] = { corner & 1 ? target.maxs[0] : target.mins[0], corner & 2 ? target.maxs[1] : target.mins[1],
            corner & 4 ? target.maxs[2] : target.mins[2] };
        float world[3];
        for (int32_t k = 0; k < 3; ++k)
            world[k] = cent->pose.origin[k] + local[0] * axis[0][k] + local[1] * axis[1][k] + local[2] * axis[2][k];
        float clip[3];
        if (!AimAssist_XfmWorldPointToClipSpace(world, clip))
            continue;
        for (int32_t k = 0; k < 3; ++k)
        {
            clipBounds[0][k] = std::min<float>(clipBounds[0][k], clip[k]);
            clipBounds[1][k] = std::max<float>(clipBounds[1][k], clip[k]);
        }
    }
    static const float lowest[3] = { -1.0f, -1.0f, 0.0f };
    for (int32_t k = 0; k < 3; ++k)
        if (clipBounds[0][k] >= clipBounds[1][k] || clipBounds[0][k] > 1.0f || clipBounds[1][k] < lowest[k])
            return false;
    for (int32_t side = 0; side < 2; ++side)
        for (int32_t k = 0; k < 3; ++k)
            clipBounds[side][k] = std::clamp<float>(clipBounds[side][k], lowest[k], 1.0f);
    return true;
}

// jb_mp_s: 0x1027C5B0
static bool IsTagVisible(const centity_t *cent, const float *pos)
{
    static const float zero[3] = {};
    trace_t trace;
    cgi.trace(&trace, cg.refdef.vieworg, zero, zero, pos, cg.clientNum, MASK_AIM_TARGET);
    return trace.fraction == 1.0f || Trace_GetEntityHitId(&trace) == cent->nextState.number;
}

// The chest, or the head when the chest is hidden. jb_mp_s: 0x1027C680, 0x1027C530
static bool AimAssist_CalcAimPos(const centity_t *cent, const AimTarget &target, float *pos)
{
    if (cent->nextState.eType != ET_PLAYER)
    {
        for (int32_t i = 0; i < 3; ++i)
            pos[i] = cent->pose.origin[i] + (target.mins[i] + target.maxs[i]) * 0.5f;
        return true;
    }
    DObj_s *const obj = CG_GetClientDObj(cent->nextState.number);
    if (!obj)
        return false;
    static const uint32_t chest = cgi.internString("spineupper");
    if (CG_DObjGetWorldTagPos(&cent->pose, obj, chest, pos) && IsTagVisible(cent, pos))
        return true;
    return CG_DObjGetWorldTagPos(&cent->pose, obj, HeadTag(), pos);
}

// jb_mp_s: 0x1027C790, 0x1027B100
void AimAssist_UpdateScreenTargets(float tanHalfFovX, float tanHalfFovY)
{
    aaGlob.initialized = true; // the DLL: at the first snapshot (0x1044B6DC)
    bg_math::Vec3Copy(cg.refdef.vieworg, aaGlob.viewOrigin);
    memcpy(aaGlob.viewAxis, cg.refdef.viewaxis, sizeof(aaGlob.viewAxis));
    AxisToAngles(cg.refdef.viewaxis, aaGlob.viewAngles);
    aaGlob.tanHalfFovX = tanHalfFovX;
    aaGlob.tanHalfFovY = tanHalfFovY;
    const dvar_t *const fov = ::Dvar_FindVar("cg_fov");
    const float baseFov = fov ? fov->current.value : 65.0f;
    aaGlob.fovScaleInv = std::tan(baseFov * 0.01745329238474369f * 0.5f) * 0.75f / tanHalfFovY;
    aaGlob.screenTargetCount = 0;
    for (int32_t i = 0; i < atGlob.targetCount; ++i)
    {
        const AimTarget &target = atGlob.targets[i];
        const centity_t *const cent = CG_GetEntity(target.entIndex);
        float clipBounds[2][3];
        if (!cent->nextValid || !AimAssist_ConvertToClipBounds(target, cent, clipBounds))
            continue;
        AimScreenTarget screen{};
        screen.entIndex = target.entIndex;
        for (int32_t k = 0; k < 2; ++k)
        {
            screen.clipMins[k] = clipBounds[0][k];
            screen.clipMaxs[k] = clipBounds[1][k];
        }
        bg_math::Vec3Copy(target.velocity, screen.velocity);
        if (!AimAssist_CalcAimPos(cent, target, screen.aimPos))
            continue;
        screen.distSqr = target.worldDistSqr;
        const float x = (clipBounds[0][0] + clipBounds[1][0]) * 0.5f, y = (clipBounds[0][1] + clipBounds[1][1]) * 0.5f;
        screen.crosshairDistSqr = x * x + y * y;
        InsertTarget(aaGlob.screenTargets, &aaGlob.screenTargetCount, screen, &AimScreenTarget::crosshairDistSqr);
    }
}

// jb_mp_s: 0x1027A540
const AimScreenTarget *AimAssist_GetBestTarget(float range, float regionWidth, float regionHeight)
{
    for (int32_t i = 0; i < aaGlob.screenTargetCount; ++i)
    {
        const AimScreenTarget &target = aaGlob.screenTargets[i];
        if (target.distSqr <= range * range && regionWidth >= target.clipMins[0] && target.clipMaxs[0] >= -regionWidth
            && regionHeight >= target.clipMins[1] && target.clipMaxs[1] >= -regionHeight)
            return &target;
    }
    return nullptr;
}

// ---- the melee attack ----

// jb_mp_s: 0x1027B170
static void AimAssist_UpdateTweakables()
{
    const float xScale = cg_hudSplitscreenScale * scrPlaceView[0].scaleVirtualToReal[0] / (float)std::max(cg.refdef.width, 1);
    const float yScale = cg_hudSplitscreenScale * scrPlaceView[0].scaleVirtualToReal[1] / (float)std::max(cg.refdef.height, 1);
    AimTweakables &t = aaGlob.tweakables;
    t.slowdownRegionWidth = s_aimDvars.slowdownRegionWidth->current.value * xScale;
    t.slowdownRegionHeight = s_aimDvars.slowdownRegionHeight->current.value * yScale;
    t.autoAimRegionWidth = s_aimDvars.autoAimRegionWidth->current.value * xScale * aaGlob.fovScaleInv;
    t.autoAimRegionHeight = s_aimDvars.autoAimRegionHeight->current.value * yScale * aaGlob.fovScaleInv;
    t.autoMeleeRegionWidth = s_aimDvars.autoMeleeRegionWidth->current.value * xScale * aaGlob.fovScaleInv;
    t.autoMeleeRegionHeight = s_aimDvars.autoMeleeRegionHeight->current.value * yScale * aaGlob.fovScaleInv;
    t.lockOnRegionWidth = s_aimDvars.lockOnRegionWidth->current.value * xScale;
    t.lockOnRegionHeight = s_aimDvars.lockOnRegionHeight->current.value * yScale;
}

static const AimScreenTarget *GetMeleeTarget(const playerState_t &ps)
{
    constexpr uint32_t PERK_QUICK_KILL_RADIUS = 0x8000;
    float range = s_aimDvars.autoMeleeRange->current.value;
    if (ps.perks & PERK_QUICK_KILL_RADIUS)
        range *= ::Dvar_FindVar("perk_quickKillRadiusScale")->current.value;
    return AimAssist_GetBestTarget(range, aaGlob.tweakables.autoMeleeRegionWidth, aaGlob.tweakables.autoMeleeRegionHeight);
}

static void AimAssist_ClearAutoMeleeTarget()
{
    aaGlob.autoMeleeTargetEnt = ENTITYNUM_NONE;
    aaGlob.autoMeleeActive = false;
    aaGlob.autoMeleePitch = aaGlob.autoMeleePitchTarget = 0.0f;
    aaGlob.autoMeleeYaw = aaGlob.autoMeleeYawTarget = 0.0f;
}

// jb_mp_s: 0x1027B5C0
static bool AimAssist_UpdateAutoMeleeTarget()
{
    if (aaGlob.autoMeleeTargetEnt == ENTITYNUM_NONE)
        return false;
    for (int32_t i = 0; i < aaGlob.screenTargetCount; ++i)
    {
        const AimScreenTarget &target = aaGlob.screenTargets[i];
        if (target.entIndex != aaGlob.autoMeleeTargetEnt)
            continue;
        float dir[3], angles[3];
        bg_math::Vec3Sub(target.aimPos, aaGlob.viewOrigin, dir);
        bg_math::vectoangles(dir, angles);
        aaGlob.autoMeleePitchTarget = angles[0];
        aaGlob.autoMeleeYawTarget = angles[1];
        return true;
    }
    return false;
}

// Turns the view to the target while the arm swings back. jb_mp_s: 0x1027B700, 0x1027B690
static void AimAssist_ApplyAutoMelee(const playerState_t &ps, CLAimAssist *aim)
{
    constexpr uint32_t EF_TURRET = 0x200, WEAPFLAG_OFFHAND = 0x2;
    int32_t weapon = ps.weapFlags & WEAPFLAG_OFFHAND ? ps.offHandIndex : (int32_t)ps.weapon;
    if (ps.eFlags & EF_TURRET)
        weapon = (int32_t)CG_GetEntity(ps.viewlocked_entNum)->nextState.weapon;
    if (!s_aimDvars.autoMeleeEnabled->current.enabled || ps.weaponstate != WEAPON_MELEE_WINDUP || !weapon)
    {
        AimAssist_ClearAutoMeleeTarget();
        aaGlob.autoMeleePressed = false;
        return;
    }
    if (!aaGlob.autoMeleePressed)
    {
        if (const AimScreenTarget *const target = GetMeleeTarget(ps))
        {
            AimAssist_ClearAutoMeleeTarget();
            aaGlob.autoMeleePitch = aaGlob.viewAngles[0];
            aaGlob.autoMeleeYaw = aaGlob.viewAngles[1];
            aaGlob.autoMeleeTargetEnt = target->entIndex;
            aaGlob.autoMeleeActive = true;
        }
        aaGlob.autoMeleePressed = true;
    }
    if (!aaGlob.autoMeleeActive)
        return;
    if (!AimAssist_UpdateAutoMeleeTarget())
    {
        AimAssist_ClearAutoMeleeTarget();
        return;
    }
    const float rate = s_aimDvars.autoMeleeLerp->current.value;
    const float pitch = bg_math::DiffTrackAngleLerp(aaGlob.autoMeleePitchTarget, aaGlob.autoMeleePitch, rate, aim->deltaTime);
    const float yaw = bg_math::DiffTrackAngleLerp(aaGlob.autoMeleeYawTarget, aaGlob.autoMeleeYaw, rate, aim->deltaTime);
    aim->viewAngles[0] += bg_math::AngleNormalize180(pitch - aaGlob.autoMeleePitch);
    aim->viewAngles[1] += bg_math::AngleNormalize180(yaw - aaGlob.autoMeleeYaw);
    aaGlob.autoMeleePitch = pitch;
    aaGlob.autoMeleeYaw = yaw;
}

// Where the attack carries the player. jb_mp_s: 0x1027B4A0
static void AimAssist_ApplyMeleeCharge(const playerState_t &ps, CLAimAssist *aim)
{
    aim->meleeChargeYaw = 0.0f;
    aim->meleeChargeDist = 0;
    if (!(aim->buttons & BUTTON_MELEE) || ps.pm_flags & PMF_PRONE)
        return;
    const AimScreenTarget *const target = GetMeleeTarget(ps);
    const float reach = ::Dvar_FindVar("player_meleeRange")->current.value;
    if (!target || target->distSqr < reach * reach)
        return;
    const float dir[3] = { target->aimPos[0] - aaGlob.viewOrigin[0], target->aimPos[1] - aaGlob.viewOrigin[1], 0.0f };
    aim->meleeChargeYaw = bg_math::vectoyaw(dir);
    aim->meleeChargeDist = (uint8_t)(int32_t)std::sqrt(target->distSqr);
}

// jb_mp_s: 0x1027B9D0
void AimAssist_UpdateMouseInput(CLAimAssist *aim)
{
    if (!aaGlob.initialized || !cg.nextSnap)
        return;
    const playerState_t &ps = cg.predictedPlayerState;
    AimAssist_UpdateTweakables();
    constexpr uint32_t EF_TURRET = 0x200;
    aaGlob.adsLerp = ps.eFlags & EF_TURRET ? 1.0f : ps.fWeaponPosFrac;
    AimAssist_ApplyAutoMelee(ps, aim);
    AimAssist_ApplyMeleeCharge(ps, aim);
}

// jb_mp_s: 0x1027A620
bool AimAssist_GetLockOnTargetPos(int32_t localClientNum, float *pos)
{
    if (localClientNum != 0 || !aaGlob.autoMeleePressed || aaGlob.autoMeleeTargetEnt == ENTITYNUM_NONE)
        return false;
    for (int32_t i = 0; i < aaGlob.screenTargetCount; ++i)
    {
        if (aaGlob.screenTargets[i].entIndex == aaGlob.autoMeleeTargetEnt)
        {
            if (pos)
                bg_math::Vec3Copy(aaGlob.screenTargets[i].aimPos, pos);
            return true;
        }
    }
    return false;
}

} // namespace qos
