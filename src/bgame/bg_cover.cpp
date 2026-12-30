// The cover system: entering, moving along the wall, peeking, aiming, dashing, turning corners and leaving.
// jb_mp_s: 0x101FD150 to 0x10207D00 and 0x1020C5F0 to 0x1020DE60.

#include "bg_cover_local.h"
#include "bg_customcamera.h"
#include "xanim/dobj.h"
#include "xanim/xanim.h"
#include "xanim/xanim_math.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

bool cover_motionBlur;

static int32_t Cover_Milliseconds(float seconds)
{
    return (int32_t)((double)seconds * 1000.0);
}

// ---- questions about the state ----

// jb_mp_s: 0x101FED50
bool Cover_ScanIsCurrent(const playerState_t *ps)
{
    const uint32_t flags = ps->coverState.flags;
    return ((flags & COVER_SCAN_RIGHT) != 0) == Cover_FacesRight(ps) &&
        ((flags & COVER_SCAN_DUCKED) != 0) == Cover_IsDucking(ps);
}

// jb_mp_s: 0x101FFBF0
bool Cover_IsNearingEdge(const playerState_t *ps)
{
    return ((ps->coverState.flags & COVER_EDGE_AHEAD) != 0 && Cover_ScanIsCurrent(ps)) ||
        (ps->coverState.layerFlags & COVER_LAYER_BLOCKED_AHEAD) != 0;
}

// jb_mp_s: 0x101FFBB0
bool Cover_IsNearingPeekEdge(const playerState_t *ps)
{
    if (!bgv.cover_corner_aim_enabled.enabled)
        return false;
    const uint32_t layerFlags = ps->coverState.layerFlags;
    return ((ps->coverState.cover_ex_flags & COVER_EX_PEEK_EDGE) != 0 && Cover_ScanIsCurrent(ps) &&
               (layerFlags & COVER_LAYER_BLOCKED_AHEAD) == 0) ||
        (layerFlags & COVER_LAYER_BLOCKED_NEAR) != 0;
}

// jb_mp_s: 0x101FFB70
static bool Cover_IsNearingEdgeBehind(const playerState_t *ps)
{
    return (ps->coverState.flags & COVER_EDGE_BEHIND) != 0 && Cover_ScanIsCurrent(ps);
}

// There is a corner on the side that the player faces. jb_mp_s: 0x101FDD80
bool Cover_IsCornerPosValid(const playerState_t *ps)
{
    return (ps->coverState.flags & (Cover_FacesRight(ps) ? COVER_CORNER_RIGHT : COVER_CORNER_LEFT)) != 0;
}

// jb_mp_s: 0x101FEA90, 0x101FEB40
bool Cover_PushesToSide(const playerState_t *ps)
{
    return (Cover_GetBGInfo(ps)->pushFlags & (Cover_FacesRight(ps) ? COVER_PUSH_RIGHT : COVER_PUSH_LEFT)) != 0;
}

// jb_mp_s: 0x101FE940
static bool Cover_PushesToOtherSide(const playerState_t *ps)
{
    return (Cover_GetBGInfo(ps)->pushFlags & (Cover_FacesRight(ps) ? COVER_PUSH_LEFT : COVER_PUSH_RIGHT)) != 0;
}

// jb_mp_s: 0x101FEAF0
static bool Cover_PushesForward(const playerState_t *ps)
{
    return (Cover_GetBGInfo(ps)->pushFlags & COVER_PUSH_FORWARD) != 0;
}

// jb_mp_s: 0x101FEA20
static bool Cover_PushesAroundOpenCorner(const playerState_t *ps)
{
    return (Cover_GetBGInfo(ps)->pushFlags & COVER_PUSH_BACK) != 0 || Cover_PushesToOtherSide(ps);
}

// Wants to aim around the corner. jb_mp_s: 0x101FE9A0
static bool Cover_WantsToAim(const playerState_t *ps)
{
    return bgv.cover_autoaim_atpeek_with_ads.enabled ? (ps->pm_flags & PMF_SIGHT_AIMING) != 0
                                                     : Cover_PushesToSide(ps);
}

// Wants to aim over low cover. jb_mp_s: 0x101FEBA0
static bool Cover_WantsToAimOver(const playerState_t *ps)
{
    return bgv.cover_autoaim_atpeek_with_ads.enabled ? (ps->pm_flags & PMF_SIGHT_AIMING) != 0
                                                     : Cover_PushesForward(ps);
}

// jb_mp_s: 0x101FEC00
static bool Cover_WallScanIsCurrent(const playerState_t *ps)
{
    return ((ps->coverState.cover_ex_flags & COVER_EX_WALL_DUCKED) != 0) == Cover_IsDucking(ps);
}

// Moves on in the direction that the player faces, or back. jb_mp_s: 0x101FECA0, 0x101FEC40
static bool Cover_MovesAhead(const playerState_t *ps)
{
    const int32_t move = Cover_GetBGInfo(ps)->moveRight;
    return Cover_FacesRight(ps) ? move > 0 : move < 0;
}

static bool Cover_MovesBack(const playerState_t *ps)
{
    const int32_t move = Cover_GetBGInfo(ps)->moveRight;
    return Cover_FacesRight(ps) ? move < 0 : move > 0;
}

// Aims to the right side. The first one counts low cover with the side that the player faces, the second with the
// side of the aim. jb_mp_s: 0x101FDE70, 0x101FDE90
static bool Cover_AimSideIsRight(uint32_t flags)
{
    return ((flags & 0xF00) != 0 && (flags & COVER_FACES_RIGHT) != 0) ||
        ((flags & 0x2048) != 0 && (flags & COVER_AIMS_RIGHT) != 0);
}

static bool Cover_LeanSideIsRight(uint32_t flags)
{
    return ((flags & 0xB00) != 0 && (flags & COVER_FACES_RIGHT) != 0) ||
        ((flags & 0x2448) != 0 && (flags & COVER_AIMS_RIGHT) != 0);
}

// jb_mp_s: 0x101FDCF0
static bool Cover_HasJustTurnedCorner(const playerState_t *ps)
{
    const CoverState &cs = ps->coverState;
    return (cs.prevMode & COVER_MODE_CORNER_TRANS) != 0 &&
        ps->commandTime < cs.modeStartTime +
                Cover_Milliseconds(
                    bgv.cover_tween_dur_delay_corner_trans.value + bgv.cover_tween_dur_total_corner_trans.value) -
                bgv.cover_corner_trans_duration.integer;
}

// jb_mp_s: 0x101FDDB0
static float Cover_GetAimSideOffset(const playerState_t *ps)
{
    return ps->weapon ? bgv.cover_offset_side_aim.value : bgv.cover_offset_side_peek.value;
}

// The gun can be used 0.3 s after the player started to aim. jb_mp_s: 0x101FDE30
static int32_t Cover_GetAimDelay(const playerState_t *ps)
{
    if ((ps->coverState.flags & (COVER_AIM_MODES | COVER_BLIND_FIRE)) == 0)
        return 0;
    return ps->coverState.modeStartTime - ps->commandTime + 300;
}

// jb_mp_s: 0x101FDE50
static bool Cover_IsWeaponAtWall(const playerState_t *ps) // my name
{
    return !ps->weapon || (ps->coverState.flags & (COVER_AIM_MODES | COVER_BLIND_FIRE)) == 0;
}

// jb_mp_s: 0x101FE660, 0x101FE600
static int32_t Cover_GetEnterCoverDuration(const playerState_t *ps)
{
    return Cover_IsDucking(ps) ? bgv.cover_enter_cover_duration_crch.integer
                               : bgv.cover_enter_cover_duration_stnd.integer;
}

static int32_t Cover_GetExitCoverDuration(const playerState_t *ps)
{
    return Cover_IsDucking(ps) ? bgv.cover_exit_cover_duration_crch.integer
                               : bgv.cover_exit_cover_duration_stnd.integer;
}

// ---- angles ----

// jb_mp_s: 0x10200810
float Cover_GetTowardSurfaceYaw(const playerState_t *ps)
{
    const float *const normal = ps->coverState.surfaceNormal;
    float yaw = 0.0f;
    if (normal[0] != 0.0f || normal[1] != 0.0f)
        yaw = (float)(FloatAtan2(normal[1], normal[0]) * 180.0 / 3.141592741012573);
    return AngleNormalize180((double)yaw + 180.0);
}

// jb_mp_s: 0x10200AE0
float Cover_GetAngleAroundCorner(uint32_t flags, float yaw, float aroundYaw)
{
    if ((flags & (COVER_ALL_AIM_MODES | COVER_MODE_PEEK)) == 0)
        return 0.0f;
    const float angle = AngleNormalize360(yaw);
    const float around = AngleNormalize360(aroundYaw);
    const float left = (float)((angle <= around ? (double)angle + 360.0 : (double)angle) - around);
    const float right = (float)((around <= angle ? (double)around + 360.0 : (double)around) - angle);
    if ((flags & COVER_FACES_RIGHT) != 0)
        return right > left ? left : 0.0f;
    return left > right ? right : 0.0f;
}

// jb_mp_s: 0x102024E0
float Cover_GetAngleAroundWall(const playerState_t *ps, float yaw) // my name
{
    if ((ps->coverState.flags & COVER_BLIND_FIRE) != 0)
        return 0.0f;
    return Cover_GetAngleAroundCorner(ps->coverState.flags, yaw, Cover_GetTowardSurfaceYaw(ps));
}

// jb_mp_s: 0x10200C20
float Cover_GetCornerAimYaw(const playerState_t *ps, float offset)
{
    if ((ps->coverState.flags & COVER_CORNERS) == 0)
        return 0.0f;
    const bool right = Cover_FacesRight(ps);
    float side[3];
    Cover_WallSide(ps->coverState.nextSurfaceNormal, right, side);
    return AngleNormalize360((right ? (double)offset : -(double)offset) + vectoyaw(side));
}

// How far the view is away from the wall, in the direction of the aim. jb_mp_s: 0x101FFC20
static float Cover_GetMoveAimAngle(const playerState_t *ps) // my name
{
    const float surfaceYaw = vectoyaw(ps->coverState.surfaceNormal);
    const float viewYaw = AngleNormalize360(ps->viewangles[YAW]);
    float right = surfaceYaw - viewYaw;
    if (right < 0.0f)
        right += 360.0f;
    float left = viewYaw - surfaceYaw;
    if (left < 0.0f)
        left += 360.0f;
    const bool aimsRight = (ps->coverState.flags & COVER_AIMS_RIGHT) != 0;
    if (left <= right)
        return aimsRight ? left : -left;
    return aimsRight ? -right : right;
}

static float Cover_GetViewDelta(const playerState_t *ps, float yaw)
{
    return AngleSubtract(yaw, ps->viewangles[YAW]);
}

// While peeking: looks so far away from the wall that the player should move and aim. jb_mp_s: 0x10200140
static bool Cover_IsPeekingAway(const playerState_t *ps, float towardYaw) // my name
{
    const float delta = Cover_GetViewDelta(ps, towardYaw);
    const uint32_t flags = ps->coverState.flags;
    if ((flags & COVER_EDGE_BEHIND) != 0)
    {
        if ((flags & COVER_CORNER_RIGHT) != 0 ? delta < 0.0f && delta > -135.0f : delta > 0.0f && delta < 135.0f)
            return false;
    }
    return std::fabs(delta) > bgv.cover_mode_move_aim_angle_max.value;
}

// jb_mp_s: 0x102002C0
static bool Cover_IsLookingAwayOverLowCover(const playerState_t *ps, float towardYaw) // my name
{
    return std::fabs(Cover_GetViewDelta(ps, towardYaw)) > bgv.cover_mode_move_aim_angle_max_over_low_cover.value;
}

// Looks away from the wall. jb_mp_s: 0x10201700
bool Cover_ShouldEnterModeMoveAim(const playerState_t *ps)
{
    const uint32_t exFlags = ps->coverState.cover_ex_flags;
    const bool atCorner =
        (exFlags & (Cover_FacesRight(ps) ? COVER_EX_CORNER_SCAN_RIGHT : COVER_EX_CORNER_SCAN_LEFT)) != 0;
    const float limit = (exFlags & COVER_EX_LOW_COVER) == 0 || atCorner
        ? bgv.cover_mode_move_aim_angle_max.value
        : bgv.cover_mode_move_aim_angle_max_over_low_cover.value;
    return std::fabs(Cover_GetViewDelta(ps, Cover_GetTowardSurfaceYaw(ps))) > limit;
}

// jb_mp_s: 0x10200350
bool Cover_CheckYaw360Range(float yaw, float min, float max)
{
    const float angle = AngleNormalize360(yaw);
    if (max > min)
        return angle > min && max > angle;
    return min > max && (angle > min || max > angle);
}

// jb_mp_s: 0x10201840
bool Cover_IsYawInAimRange(const playerState_t *ps, float yaw)
{
    return Cover_CheckYaw360Range(yaw, Cover_UnpackAngle(ps->coverState.aimAngleRangeMin),
        Cover_UnpackAngle(ps->coverState.aimAngleRangeMax));
}

// jb_mp_s: 0x101DE620
void Cover_ClampView(playerState_t *ps)
{
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    const bool right = Cover_FacesRight(ps);
    const float viewYaw = ps->viewangles[YAW];
    const float yaw = AngleNormalize360((double)viewYaw + (right ? 1.0 : -1.0));
    if (Cover_IsYawInAimRange(ps, yaw))
    {
        info->validAimYawTime = ps->commandTime;
        return;
    }
    const float max = Cover_UnpackAngle(ps->coverState.aimAngleRangeMax);
    const float min = Cover_UnpackAngle(ps->coverState.aimAngleRangeMin);
    const float nearest = std::fabs(yaw - max) <= std::fabs(min - yaw) ? max : min;
    const float newYaw = AngleNormalize180((right ? -1.0 : 1.0) + (double)nearest);
    ps->delta_angles[YAW] += AngleSubtract(newYaw, viewYaw);
    ps->viewangles[YAW] = newYaw;
    if (ps->commandTime - info->validAimYawTime >= Cover_Milliseconds(bgv.cover_invalid_aim_yaw_delay.value))
        info->validAimYawTime = ps->commandTime;
}

// Which way the player faces (COVER_FACES_RIGHT) or aims (COVER_AIMS_RIGHT) by the view. Unless forced it only
// changes after the view went past the wall. jb_mp_s: 0x101FFE00
static void Cover_UpdateFacing(playerState_t *ps, uint32_t flag, bool force) // my name
{
    if (bgv.cover_debug_camera.enabled)
        return;
    const float *const normal = ps->coverState.surfaceNormal;
    float surfaceYaw = 0.0f;
    if (normal[0] != 0.0f || normal[1] != 0.0f)
        surfaceYaw = (float)(FloatAtan2(normal[1], normal[0]) * 180.0 / 3.141592741012573);
    const float angle = AngleSubtract(ps->viewangles[YAW], surfaceYaw);
    const float lastAngle = AngleSubtract(ps->coverState.lastViewYaw, surfaceYaw);
    const float toward = bgv.cover_facing_chg_angle_tol_toward_surf.value;
    const float from = bgv.cover_facing_chg_angle_tol_from_surf.value;
    const auto isLeft = [&](float a) { return a > (double)toward - 180.0 && -from > a; };

    uint32_t &flags = ps->coverState.flags;
    const bool isSet = (flags & flag) != 0;
    bool mayBeSet;
    if (force)
        mayBeSet = !isSet;
    else if (isSet)
        mayBeSet = isLeft(lastAngle);
    else
        mayBeSet = 180.0 - toward <= lastAngle || lastAngle <= from;
    if (mayBeSet)
    {
        if (180.0 - toward > angle && angle > from)
            flags |= flag;
    }
    else if (isLeft(angle))
    {
        flags &= ~flag;
    }
}

// ---- where the player should be ----

// The part of the way that is left that this frame goes, so that the player follows a cosine from start to
// start + duration. The DLL can also do it with a straight first half, but never asks for that. jb_mp_s: 0x101FF950
static float Cover_GetLerpStep(int32_t time, int32_t duration, int32_t prevTime, int32_t startTime)
{
    int32_t endTime = startTime + duration;
    if (prevTime >= endTime)
        return 0.0f;
    if (time > endTime)
    {
        endTime = time;
        duration = time - startTime;
    }
    if (prevTime >= endTime || !duration)
        return 0.0f;
    const auto curve = [](float frac) {
        frac = ClampFloat(frac, 0.0f, 1.0f);
        return (float)((std::cos((float)((double)frac * 3.141592741012573 - 3.141592741012573)) + 1.0) * 0.5);
    };
    const float prev = curve((float)((double)(prevTime - startTime) / (float)duration));
    const float now = curve((float)((double)(time - startTime) / (float)duration));
    const float left = (float)(1.0 - prev);
    return left != 0.0f ? (float)(((double)now - prev) / left) : 0.0f;
}

// jb_mp_s: 0x101FE220
static void Cover_InitPosLerp(const playerState_t *ps)
{
    Cover_GetBGInfo(ps)->posLerpStartTime = ps->commandTime;
}

// The velocity towards target. jb_mp_s: 0x10200990
static void Cover_LerpPos(const playerState_t *ps, int32_t duration, float frametime, const float *target,
    float *velocity) // my name
{
    Vec3Clear(velocity);
    if (frametime == 0.0f)
        return;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    const int32_t modeStartTime = ps->coverState.modeStartTime;
    if (info->posLerpStartTime > modeStartTime)
        info->posLerpStartTime = modeStartTime;
    const int32_t startTime = info->posLerpStartTime;
    const int32_t prevTime = ps->commandTime - Cover_Milliseconds(frametime);
    if (ps->commandTime < startTime || prevTime >= duration + startTime)
        return;
    const double scale =
        (double)Cover_GetLerpStep(ps->commandTime, duration, prevTime, modeStartTime) / frametime;
    float delta[3];
    Vec3Sub(target, ps->origin, delta);
    for (int32_t i = 0; i < 3; ++i)
        velocity[i] = (float)(delta[i] * scale);
}

// In front of the wall, sideOffset units before the corner. jb_mp_s: 0x101FE690
static void Cover_GetCornerStandPos(const playerState_t *ps, float sideOffset, float *pos) // my name
{
    float right[3];
    Cover_WallRight(ps->coverState.surfaceNormal, right);
    Vec3Mad(ps->coverState.cornerPos, bgv.cover_surface_offset.value, ps->coverState.surfaceNormal, pos);
    Vec3Mad(pos, Cover_FacesRight(ps) ? -sideOffset : sideOffset, right, pos);
}

static void Cover_GetStandPos(const playerState_t *ps, float *pos)
{
    Vec3Mad(ps->coverState.nearestPos, bgv.cover_surface_offset.value, ps->coverState.surfaceNormal, pos);
}

// jb_mp_s: 0x101FE860
static void Cover_GetDashPos(const playerState_t *ps, float *pos) // my name
{
    const CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_COPLANAR_DASH) != 0)
        Vec3Mad(cs.nearestPos, bgv.cover_surface_offset.value, cs.nextSurfaceNormal, pos);
    else
        Vec3Copy(Cover_GetBGInfo(ps)->nearestPos, pos);
}

static bool Cover_GetCoplanarDashDir(const playerState_t *ps, float *dir)
{
    if ((ps->coverState.flags & COVER_COPLANAR_DASH) == 0)
        return false;
    float pos[3];
    Cover_GetDashPos(ps, pos);
    Vec3Sub(pos, ps->origin, dir);
    Vec3Normalize(dir);
    return true;
}

// jb_mp_s: 0x10202370
static void Cover_GetDashDir(const playerState_t *ps, float *dir) // my name
{
    if (!Cover_GetCoplanarDashDir(ps, dir))
        Vec3Copy(Cover_GetBGInfo(ps)->viewForward, dir);
}

// jb_mp_s: 0x10202200
static void Cover_GetDashSurfaceNormal(const playerState_t *ps, float *normal) // my name
{
    if (!Cover_GetCoplanarDashDir(ps, normal))
        Vec3Copy(Cover_GetBGInfo(ps)->surfaceNormal, normal);
}

// Enters cover next to an edge, facing it. jb_mp_s: 0x102000F0
static bool Cover_IsEnteringCoverIntoPeek(const playerState_t *ps)
{
    const uint32_t flags = ps->coverState.flags;
    return (flags & (COVER_MODE_DASH_FINISH | COVER_MODE_ENTER_COVER)) != 0 && (flags & COVER_ENTERS_INTO_AIM) == 0 &&
        Cover_IsNearingEdge(ps) && Cover_IsCornerPosValid(ps);
}

// jb_mp_s: 0x101FEF60
void Cover_GetDrawOffset(const playerState_t *ps, float *offset)
{
    const CoverState &cs = ps->coverState;
    const float dist = bgv.cover_surface_offset_draw.value - bgv.cover_surface_offset.value;
    const float elapsed = (float)(ps->commandTime - cs.modeStartTime);
    float amount = dist;
    if ((cs.flags & COVER_MODE_CORNER_TRANS) != 0)
    {
        float side[3];
        Cover_WallSide(cs.surfaceNormal, ((cs.flags & COVER_CORNER_OPEN) != 0) != !Cover_FacesRight(ps), side);
        const float frac = (float)((double)elapsed / (float)bgv.cover_corner_trans_duration.integer);
        const float before = (float)((1.0 - frac) * dist);
        const float after = frac * dist;
        for (int32_t i = 0; i < 3; ++i)
            offset[i] = (float)((double)before * side[i] + (double)cs.surfaceNormal[i] * after);
        return;
    }
    const auto afterEntering = [&] {
        return (float)((double)(float)((double)elapsed / Cover_GetEnterCoverDuration(ps)) * dist);
    };
    if ((cs.flags & COVER_MODE_ENTER_COVER) != 0)
    {
        amount = afterEntering();
    }
    else if ((cs.flags & COVER_MODE_EXIT_COVER) != 0)
    {
        amount = (float)((1.0 - (float)((double)elapsed / Cover_GetExitCoverDuration(ps))) * dist);
    }
    else if ((cs.flags & COVER_MODE_DASH) != 0)
    {
        const float frac = (float)((double)elapsed / Cover_GetExitCoverDuration(ps));
        if ((cs.cover_ex_flags & COVER_EX_DASH_IN) != 0 || frac >= 1.0f)
        {
            Vec3Clear(offset);
            return;
        }
        amount = (float)((1.0 - frac) * dist);
    }
    else if ((cs.flags & COVER_MODE_DASH_FINISH) != 0)
    {
        amount = afterEntering();
    }
    Vec3Scale(cs.surfaceNormal, amount, offset);
}

// ---- what the weapon and the client game ask ----

// jb_mp_s: 0x101FE020
bool Cover_CanFire(const playerState_t *ps)
{
    const CoverState &cs = ps->coverState;
    if (!IsInCover(ps))
        return true;
    if ((cs.flags & (COVER_MODE_PEEK | COVER_MODE_CORNER_TRANS)) != 0)
        return false;
    if ((cs.flags & (COVER_AIM_MODES | COVER_BLIND_FIRE)) != 0)
        return ((cs.flags & COVER_BLIND_FIRE) == 0 || (cs.flags & COVER_MODE_MOVE) == 0) &&
            ((cs.prevMode & COVER_MODE_MOVE_AIM) != 0 || Cover_GetAimDelay(ps) <= 0);
    return (cs.layerFlags & COVER_LAYER_BLOCKED_AHEAD) == 0 && (cs.flags & COVER_MODE_MOVE_AIM) != 0;
}

// jb_mp_s: 0x101FE0E0
bool Cover_CanADS(const playerState_t *ps)
{
    const uint32_t flags = ps->coverState.flags;
    if (!IsInCover(ps))
        return true;
    if ((flags & COVER_ALL_AIM_MODES) != 0 && (flags & COVER_BLIND_FIRE) == 0 &&
        (ps->coverState.layerFlags & COVER_LAYER_BLOCKED_AHEAD) == 0)
        return true;
    return (flags & COVER_CORNER_TRANS_AIMING) == COVER_CORNER_TRANS_AIMING;
}

// jb_mp_s: 0x10200E60
bool Cover_CanKeepADS(const playerState_t *ps)
{
    const CoverState &cs = ps->coverState;
    if (!IsInCover(ps))
        return false;
    if ((cs.flags & COVER_MODE_DASH) != 0 || (cs.cover_ex_flags & COVER_EX_LOW_COVER) != 0 ||
        (cs.layerFlags & COVER_LAYER_GLASS) != 0)
        return true;
    return (cs.flags & COVER_MODE_PEEK) != 0 &&
        Cover_GetAngleAroundCorner(cs.flags, ps->viewangles[YAW],
            Cover_GetCornerAimYaw(ps, bgv.cover_aim_next_surf_angle_delta_max_blind_fire.value)) <= 0.0f;
}

// jb_mp_s: 0x101FE090
bool Cover_IsUsingSniperButNotADS(const playerState_t *ps)
{
    const WeaponDef *const weapDef = BG_GetWeaponDef(BG_GetViewmodelWeaponIndex(ps));
    return IsInCover(ps) && (ps->weapFlags & 0x10000) != 0 && weapDef->overlayMaterial && weapDef->overlayReticle;
}

// jb_mp_s: 0x101FDE10
bool Cover_CanThrowGrenade(const playerState_t *ps)
{
    return (ps->coverState.flags & COVER_MODE_MOVE) == 0 ||
        (ps->coverState.cover_ex_flags & COVER_EX_LOW_COVER) != 0;
}

// jb_mp_s: 0x10202520
bool Cover_ShowsReticle(const playerState_t *ps)
{
    const CoverState &cs = ps->coverState;
    return (cs.flags & COVER_ALL_AIM_MODES) != 0 ||
        ((cs.flags & COVER_MODE_PEEK) != 0 && Cover_IsYawInAimRange(ps, ps->viewangles[YAW])) ||
        ((ps->pm_flags & PMF_DUCKED) != 0 && (cs.cover_ex_flags & COVER_EX_LOW_COVER) != 0);
}

// The DLL also gives 1 while a custom camera is used; the caller checks that. jb_mp_s: 0x10200EE0
float Cover_GetMoveAimPlayerAlpha(const playerState_t *ps)
{
    if ((ps->coverState.flags & COVER_MODE_MOVE_AIM) == 0)
        return 1.0f;
    const float angle = std::fabs(Cover_GetMoveAimAngle(ps));
    const float min = bgv.cover_mode_move_aim_alpha_slide_ang_min.value;
    const float max = bgv.cover_mode_move_aim_alpha_slide_ang_max.value;
    if (min > angle)
        return 0.0f;
    return max <= angle ? 1.0f : (float)(((double)angle - min) / ((double)max - min));
}

// jb_mp_s: 0x101FEEB0
float Cover_GetDashFov(const playerState_t *ps, float fov)
{
    const float dashFov = bgv.cover_view_dash_fov.value;
    if ((ps->coverState.flags & COVER_MODE_DASH_STOP) == 0)
        return dashFov;
    const int32_t elapsed = ps->commandTime - ps->coverState.modeStartTime;
    const float frac = ClampFloat(
        (float)((double)(elapsed < 0 ? 0 : elapsed) / bgv.cover_dash_stop_time_milli.integer), 0.0f, 1.0f);
    return (float)(((double)fov - dashFov) * frac + dashFov);
}

// jb_mp_s: 0x10202560
void Cover_GetCameraPos(const playerState_t *ps, const float *forward, const float *right, const float *up,
    float *cameraPos, float *basePos)
{
    const CoverState &cs = ps->coverState;
    const bool ducking = Cover_IsDucking(ps);
    const float height = ducking ? bgv.cover_view_base_height_crch.value : bgv.cover_view_base_height_stnd.value;
    uint32_t flags = cs.flags;
    if ((flags & COVER_MODE_EXIT_COVER) != 0)
        flags = cs.prevMode | (flags & 0xEFFF0007);
    const bool facesRight = (flags & COVER_FACES_RIGHT) != 0;
    const bool blindFire = (flags & COVER_BLIND_FIRE) != 0;
    const bool glass = (cs.layerFlags & COVER_LAYER_GLASS) != 0;
    const bool intoPeek = Cover_IsEnteringCoverIntoPeek(ps);
    const auto toSide = [facesRight](float offset) { return facesRight ? offset : -offset; };

    // From the player: along the wall. From there: along the view
    float baseForward;
    float baseRight;
    float baseUp;
    float camForward;
    float camRight;
    float camUp;
    const auto setPeek = [&](float sideCrouched, float sideStanding) {
        baseForward = bgv.cover_view_peek_base_fwd.value;
        baseRight = toSide(ducking ? sideCrouched : sideStanding);
        baseUp = (ducking ? bgv.cover_view_peek_base_up_crch.value : bgv.cover_view_peek_base_up_stnd.value) + height;
        camRight = toSide(bgv.cover_view_peek_cam_rt.value);
        camForward = ducking ? bgv.cover_view_peek_cam_fwd_crch.value : bgv.cover_view_peek_cam_fwd_stnd.value;
        camUp = ducking ? bgv.cover_view_peek_cam_up_crch.value : bgv.cover_view_peek_cam_up_stnd.value;
    };
    const float pitch = ps->viewangles[PITCH];

    if ((flags & COVER_MODE_PEEK) != 0 || intoPeek ||
        ((flags & (COVER_MODE_DASH | COVER_MODE_DASH_STOP)) != 0 && (flags & COVER_COPLANAR_DASH) != 0))
    {
        setPeek(bgv.cover_view_peek_base_rt_crch.value, bgv.cover_view_peek_base_rt_stnd.value);
    }
    else if (blindFire && (cs.cover_ex_flags & COVER_EX_LOW_COVER) == 0 && !glass)
    {
        setPeek(bgv.cover_view_peek_base_rt_crch_blind.value, bgv.cover_view_peek_base_rt_stnd_blind.value);
    }
    else if ((flags & (COVER_MODE_MOVE_AIM | COVER_MODE_AIM)) != 0 ||
        (cs.flags & COVER_CORNER_TRANS_AIMING) == COVER_CORNER_TRANS_AIMING ||
        ((flags & COVER_MODE_ENTER_COVER) != 0 && (flags & COVER_ENTERS_INTO_AIM) != 0) ||
        (flags & COVER_MODE_AIM_AROUND_CORNER) != 0)
    {
        // Close behind the shoulder; behind the middle of the player while the view is along the wall
        float slide = 1.0f;
        if ((cs.flags & COVER_MODE_MOVE_AIM) != 0)
        {
            const float angle = Cover_GetMoveAimAngle(ps);
            const float max = bgv.cover_mode_move_aim_view_slide_ang_max.value;
            if (max > angle)
                slide = angle / max;
        }
        const bool leansRight = Cover_LeanSideIsRight(flags);
        const float pitchUp = pitch * 0.07999999821186066f;
        if (ducking)
        {
            baseForward = bgv.cover_view_aim_base_ads_fwd_crch.value;
            baseRight = bgv.cover_view_aim_base_ads_rt_crch.value * slide;
            baseUp = bgv.cover_view_aim_base_ads_up_crch.value + height;
            camForward = bgv.cover_view_aim_cam_ads_fwd_crch.value;
            camRight = bgv.cover_view_aim_cam_ads_rt_crch.value * slide;
            camUp = pitchUp + bgv.cover_view_aim_cam_ads_up_crch.value;
            if (!leansRight)
                baseForward = (float)(baseForward - slide * 10.0);
        }
        else
        {
            baseForward = bgv.cover_view_aim_base_ads_fwd_stnd.value;
            baseRight = bgv.cover_view_aim_base_ads_rt_stnd.value * slide;
            baseUp = bgv.cover_view_aim_base_ads_up_stnd.value + height;
            camForward = bgv.cover_view_aim_cam_ads_fwd_stnd.value;
            camRight = bgv.cover_view_aim_cam_ads_rt_stnd.value * slide;
            camUp = pitchUp + bgv.cover_view_aim_cam_ads_up_stnd.value;
        }
        if (!leansRight)
        {
            baseRight = -baseRight;
            camRight = -camRight;
        }
        if ((flags & COVER_MODE_AIM_AROUND_CORNER) != 0)
        {
            const float around = (float)(Cover_GetAngleAroundWall(ps, cs.modelYaw) / 63.0);
            const double dist = ducking ? 24.5 : 15.0;
            camRight = (float)((leansRight ? around * dist : -(around * dist)) + camRight);
        }
    }
    else if ((flags & COVER_MODE_AIM_LOW_COVER) != 0 || (blindFire && glass))
    {
        const float down = pitch > 0.0f ? (float)(pitch / 60.0) : 0.0f;
        const bool aimsRight = Cover_AimSideIsRight(flags);
        baseForward = bgv.cover_view_lc_base_ads_fwd.value;
        baseRight = aimsRight ? bgv.cover_view_lc_base_ads_rt.value : bgv.cover_view_lc_base_ads_lt.value;
        baseUp = bgv.cover_view_lc_base_ads_up.value + height;
        if (blindFire)
        {
            camForward = (float)(down * 15.0 + bgv.cover_view_lc_bf_cam_fwd.value);
            camRight = aimsRight ? bgv.cover_view_lc_bf_cam_rt.value : -bgv.cover_view_lc_bf_cam_rt.value;
            camUp = (float)(down * 10.0 + bgv.cover_view_lc_bf_cam_up.value);
        }
        else
        {
            camForward = (float)(down * 15.0 + bgv.cover_view_lc_cam_ads_fwd.value);
            camRight = aimsRight ? bgv.cover_view_lc_cam_ads_rt.value : bgv.cover_view_lc_cam_ads_lt.value;
            camUp = (float)(down * 10.0 + bgv.cover_view_lc_cam_ads_up.value);
        }
    }
    else if ((flags & COVER_MODE_DASH) != 0)
    {
        baseForward = bgv.cover_view_dash_base_fwd.value;
        baseRight = 0.0f;
        baseUp = bgv.cover_view_dash_base_up.value + bgv.cover_view_base_height_stnd.value;
        camForward = bgv.cover_view_dash_cam_fwd.value;
        camRight = 0.0f;
        camUp = bgv.cover_view_dash_cam_up.value;
    }
    else
    {
        // The DLL adds two offsets to the side that are always 0 (0x12B2C4A0 and 0x12B2C4A4)
        baseForward = bgv.cover_view_move_base_fwd.value;
        baseRight = 0.0f;
        baseUp = bgv.cover_view_move_base_up.value + height;
        camForward = ducking ? bgv.cover_view_move_cam_fwd_crch.value : bgv.cover_view_move_cam_fwd_stnd.value;
        camRight = 0.0f;
        camUp = ducking ? bgv.cover_view_move_cam_up_crch.value : bgv.cover_view_move_cam_up_stnd.value;
    }

    if ((flags & COVER_MODE_PEEK) != 0 || intoPeek)
        Cover_GetCornerStandPos(ps, bgv.cover_offset_side_peek.value, basePos);
    else
        Vec3Copy(ps->origin, basePos);
    float drawOffset[3];
    Cover_GetDrawOffset(ps, drawOffset);
    Vec3Add(basePos, drawOffset, basePos);

    float bodyForward[3] = {};
    YawVector((flags & (COVER_MODE_MOVE_AIM | COVER_MODE_AIM)) != 0 ? cs.modelYaw : Cover_GetTowardSurfaceYaw(ps),
        bodyForward);
    const float bodyRight[3] = { bodyForward[1], -bodyForward[0], 0.0f };
    Vec3Mad(basePos, baseForward, bodyForward, basePos);
    Vec3Mad(basePos, baseRight, bodyRight, basePos);
    basePos[2] += baseUp;

    Vec3Mad(basePos, camForward, forward, cameraPos);
    Vec3Mad(cameraPos, camRight, right, cameraPos);
    Vec3Mad(cameraPos, camUp, up, cameraPos);
    if (bgv.cover_debug_camera.enabled)
        Vec3Mad(cameraPos, -30.0, forward, cameraPos);
}

// ---- the direction of the body ----

// The direction that the body should have. jb_mp_s: 0x10205240
static float Cover_GetWantedModelYaw(const playerState_t *ps) // my name
{
    const uint32_t flags = ps->coverState.flags;
    const float viewYaw = ps->viewangles[YAW];
    if ((flags & COVER_CORNER_TRANS_AIMING) == COVER_CORNER_TRANS_AIMING ||
        ((flags & (COVER_MODE_DASH_FINISH | COVER_MODE_ENTER_COVER)) != 0 && Cover_ShouldEnterModeMoveAim(ps)))
        return viewYaw;
    if ((flags & 0x88A8) != 0) // recovers from a dash, turns a corner, peeks, moves or enters
        return Cover_GetTowardSurfaceYaw(ps);
    if ((flags & (COVER_MODE_DASH | COVER_MODE_DASH_STOP)) == 0)
        return viewYaw;
    float dir[3];
    Cover_GetDashDir(ps, dir);
    return vectoyaw(dir);
}

// to, plus or minus 360, so that it is the short way from the other angle.
static float Cover_GetNearestAngle(float from, float to)
{
    if (from > to)
        to += 360.0f;
    const float up = to - from;
    if (to > from)
        to -= 360.0f;
    if (std::fabs(to - from) > up)
        to += 360.0f;
    return to;
}

// The body turns from yaw, in duration ms, or if that is -1 with degreesPerSecond (0 or less: that of the dvar).
// jb_mp_s: 0x10205BE0
static void Cover_StartYawLerp(playerState_t *ps, float yaw, float degreesPerSecond, int32_t duration) // my name
{
    CoverState &cs = ps->coverState;
    cs.modelYaw = AngleNormalize360(yaw);
    cs.yawLerpTimeStart = ps->commandTime;
    const float target = Cover_GetNearestAngle(cs.modelYaw, AngleNormalize360(Cover_GetWantedModelYaw(ps)));
    const float delta = std::fabs(target - yaw);
    if (duration == -1)
    {
        const float rate = degreesPerSecond <= 0.0f ? bgv.cover_model_yaw_lerp_rate.value : degreesPerSecond;
        duration = (int32_t)((double)delta / rate * 1000.0);
    }
    cs.yawLerpTimeEnd = ps->commandTime + duration;
}

// jb_mp_s: 0x10205DD0
static void Cover_UpdateModelYaw(playerState_t *ps, float frametime) // my name
{
    CoverState &cs = ps->coverState;
    float yaw = AngleNormalize360(Cover_GetWantedModelYaw(ps));
    if (ps->commandTime < cs.yawLerpTimeEnd)
    {
        const float target = Cover_GetNearestAngle(cs.modelYaw, yaw);
        const float step = Cover_GetLerpStep(ps->commandTime, cs.yawLerpTimeEnd - cs.yawLerpTimeStart,
            ps->commandTime - Cover_Milliseconds(frametime), cs.yawLerpTimeStart);
        yaw = AngleNormalize360((float)((double)step * ((double)target - cs.modelYaw) + cs.modelYaw));
    }
    cs.modelYaw = yaw;
}

// ---- starting a mode ----

// The bits in keep stay, the old mode goes into prevMode.
static void Cover_SetMode(playerState_t *ps, uint32_t keep, uint32_t mode) // my name
{
    CoverState &cs = ps->coverState;
    cs.prevMode = cs.flags & COVER_PREV_MODE_MASK;
    cs.flags = (cs.flags & keep) | mode;
    cs.modeStartTime = ps->commandTime;
}

constexpr uint32_t COVER_KEEP = 0xEFFF0007;
constexpr uint32_t COVER_KEEP_NO_DASH = COVER_KEEP & ~COVER_COPLANAR_DASH;                  // 0x6FFF0007
constexpr uint32_t COVER_KEEP_BLIND_FIRE = COVER_KEEP_NO_DASH | COVER_BLIND_FIRE;           // 0x7FFF0007
constexpr uint32_t COVER_EX_NEW_MODE = COVER_EX_STICK_LOCKED | COVER_EX_CAN_TURN_CORNER;    // cleared for most modes

static void Cover_PlayLocalSound(pmove_t *pm, const char *alias)
{
    // The DLL also calls a function that does nothing (0x27324 of bgs_t; probably it shook the controller)
    if (!bgs->isServer)
        bgs->playSound(bgs->getLocalClientNum(pm), pm->ps->clientNum, pm->ps->origin, alias);
}

static void Cover_SetMotionBlur(bool on)
{
    if (!bgs->isServer)
        cover_motionBlur = on;
}

// back: left with BUTTON_COVER_EXIT_ALT. jb_mp_s: 0x101FF410
static void Cover_EnterModeExitCover(playerState_t *ps, bool force, bool back)
{
    CoverState &cs = ps->coverState;
    if (!force && ((cs.flags & COVER_MODE_EXIT_COVER) != 0 || (cs.cover_ex_flags & COVER_EX_NO_EXIT) != 0))
        return;
    if ((cs.flags & COVER_MODE_DASH) != 0)
        cs.exitCoverByDashHoldTime = ps->commandTime + 1000;
    cs.layerFlags &= ~COVER_LAYER_UNKNOWN_800;
    ps->pm_flags &= ~PMF_SIGHT_AIMING;
    cs.cover_ex_flags &= 0xFFFEFFE4;
    Cover_SetMode(ps, COVER_KEEP_NO_DASH, COVER_MODE_EXIT_COVER);
    Cover_SetMotionBlur(false);
    Cover_InitPosLerp(ps);
    // The DLL sets COVER_EX_LEFT_AIMING here if the player still aims, which it has just ended
    BG_AddEvent(ps, 14, 0);
    BG_ClientInfo(ps)->dobjDirty = 1;
    if (back)
        cs.layerFlags |= COVER_LAYER_EXIT_BACK;
    else
        cs.layerFlags &= ~COVER_LAYER_EXIT_BACK;
}

// jb_mp_s: 0x1020CA00
static void Cover_EnterModeMove(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_MOVE) != 0)
        return;
    cs.cover_ex_flags &= ~(COVER_EX_TURN_AT_EDGE | COVER_EX_CAN_TURN_CORNER | COVER_EX_RUNS);
    Cover_SetMode(ps, COVER_KEEP_NO_DASH, COVER_MODE_MOVE);
    if ((cs.prevMode & COVER_MODE_DASH_FINISH) == 0)
        cs.cover_ex_flags &= ~COVER_EX_STICK_LOCKED;
    cs.walkAnimFracRate = 0.0f;
    cs.walkAnimFrac = 0.0f;
    if ((cs.prevMode & COVER_MODE_AIM_LOW_COVER) == 0 && !Cover_HasJustTurnedCorner(ps))
        Cover_UpdateFacing(ps, COVER_FACES_RIGHT, true);
    if ((cs.prevMode & COVER_ALL_AIM_MODES) != 0)
        Cover_StartYawLerp(ps, cs.modelYaw, -1.0f, -1);
    PM_Weapon_CheckForGrenadeThrowCancel(pm);
}

// jb_mp_s: 0x102062D0
static void Cover_EnterModeMoveAim(playerState_t *ps)
{
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_MOVE_AIM) != 0)
        return;
    if ((cs.flags & (COVER_MODE_DASH_FINISH | COVER_AIM_MODES)) != 0 ||
        ((cs.flags & COVER_MODE_PEEK) != 0 && Cover_WantsToAim(ps)))
        cs.cover_ex_flags |= COVER_EX_STICK_LOCKED;
    Cover_SetMode(ps, COVER_KEEP_NO_DASH, COVER_MODE_MOVE_AIM);
    cs.walkAnimFracRate = 0.0f;
    cs.walkAnimFrac = 0.0f;
    Cover_GetBGInfo(ps)->validAimYawTime = ps->commandTime;
    cs.cover_ex_flags &= ~COVER_EX_RUNS;
    Cover_UpdateFacing(ps, COVER_AIMS_RIGHT, true);
    if ((cs.prevMode & (COVER_MODE_DASH_FINISH | COVER_MODE_PEEK | COVER_MODE_MOVE | COVER_MODE_ENTER_COVER)) != 0)
        Cover_StartYawLerp(ps, cs.modelYaw, -1.0f, -1);
    if ((cs.prevMode & COVER_MODE_PEEK) != 0)
        Cover_InitPosLerp(ps);
}

// jb_mp_s: 0x10206240
static bool Cover_EnterModePeek(playerState_t *ps)
{
    CoverState &cs = ps->coverState;
    if (!bgv.cover_corner_aim_enabled.enabled)
        return false;
    if ((cs.flags & COVER_MODE_PEEK) != 0)
        return true;
    cs.cover_ex_flags &= ~COVER_EX_NEW_MODE;
    Cover_SetMode(ps, COVER_KEEP_NO_DASH, COVER_MODE_PEEK);
    if ((cs.prevMode & (COVER_ALL_AIM_MODES | COVER_MODE_CORNER_TRANS)) != 0)
        Cover_StartYawLerp(ps, cs.modelYaw, -1.0f, 200);
    if ((cs.prevMode & COVER_MODE_ENTER_COVER) == 0)
        Cover_InitPosLerp(ps);
    return true;
}

static void Cover_InitFireDelay(CoverState &cs, int32_t time)
{
    cs.fireDelayEndTime = time;
    if ((cs.flags & COVER_BLIND_FIRE) != 0)
        cs.fireDelayEndTime += Cover_Milliseconds(bgv.cover_blind_fire_wait_initial.value);
}

// Inlined in each function that uses it. jb_mp_s: 0x1020CC30
static void Cover_EnterModeAim(playerState_t *ps)
{
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_AIM) != 0)
        return;
    cs.cover_ex_flags &= ~COVER_EX_NEW_MODE;
    Cover_SetMode(ps, COVER_KEEP_BLIND_FIRE, COVER_MODE_AIM);
    if (Cover_FacesRight(ps))
        cs.flags |= COVER_AIMS_RIGHT;
    else
        cs.flags &= ~COVER_AIMS_RIGHT;
    Cover_InitFireDelay(cs, ps->commandTime);
    if ((cs.prevMode & (COVER_MODE_PEEK | COVER_MODE_MOVE)) != 0)
        Cover_StartYawLerp(ps, cs.modelYaw, -1.0f, 200);
    if ((cs.prevMode & COVER_MODE_AIM_AROUND_CORNER) == 0)
        Cover_InitPosLerp(ps);
}

// jb_mp_s: 0x102060C0
static void Cover_EnterModeAimAroundCorner(playerState_t *ps)
{
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_AIM_AROUND_CORNER) != 0)
        return;
    cs.cover_ex_flags &= ~COVER_EX_NEW_MODE;
    Cover_SetMode(ps, COVER_KEEP_BLIND_FIRE, COVER_MODE_AIM_AROUND_CORNER);
    if (Cover_GetAngleAroundWall(ps, ps->viewangles[YAW]) > 1.0f)
        Cover_StartYawLerp(ps, cs.modelYaw, -1.0f, -1);
}

// Aims to the side where there is room. jb_mp_s: 0x10201460
static void Cover_CheckAimSide(pmove_t *pm) // my name
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    Cover_UpdateFacing(ps, COVER_AIMS_RIGHT, true);
    const float start[3] = { ps->origin[0], ps->origin[1],
        (float)((double)bgv.cover_test_height_knee.value + ps->origin[2]) };
    float right[3];
    Cover_WallRight(cs.surfaceNormal, right);
    const auto blocked = [&](double dist) {
        float end[3];
        Vec3Mad(start, dist, right, end);
        trace_t trace;
        PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_BODY);
        return Cover_HitOrSolid(trace);
    };
    const bool rightBlocked = blocked(50.0);
    const bool leftBlocked = blocked(-50.0);
    if (rightBlocked && !leftBlocked)
        cs.flags &= ~COVER_AIMS_RIGHT;
    else if (leftBlocked && !rightBlocked)
        cs.flags |= COVER_AIMS_RIGHT;
}

// jb_mp_s: 0x10206010
static void Cover_EnterModeAimLowCover(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_AIM_LOW_COVER) != 0)
        return;
    cs.cover_ex_flags &= ~COVER_EX_NEW_MODE;
    Cover_SetMode(ps, COVER_KEEP_BLIND_FIRE, COVER_MODE_AIM_LOW_COVER);
    Cover_CheckAimSide(pm);
    Cover_InitFireDelay(cs, ps->commandTime);
    if ((cs.prevMode & (COVER_MODE_PEEK | COVER_MODE_MOVE)) != 0)
        Cover_StartYawLerp(ps, cs.modelYaw, -1.0f, 200);
}

// The wall behind the corner becomes the one the player stands at. jb_mp_s: 0x102063D0
static void Cover_EnterModeCornerTrans(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_CORNER_TRANS) != 0)
        return;
    cs.cover_ex_flags &= ~COVER_EX_NEW_MODE;
    Cover_SetMode(ps, COVER_KEEP, COVER_MODE_CORNER_TRANS);
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    Vec3Copy(cs.surfaceNormal, info->lastSurfaceNormal);
    Vec3Copy(info->cornerNormal, cs.surfaceNormal);
    Vec3Copy(info->cornerNearestPos, cs.nearestPos);
    Cover_UpdateSurfaceInfo(pm);
    Cover_DuckForWall(ps);
    if (((cs.prevMode & COVER_MODE_MOVE_AIM) != 0 || Cover_ShouldEnterModeMoveAim(ps)) &&
        (cs.flags & COVER_CORNER_CONCAVE) == 0 &&
        ((cs.prevMode & COVER_MODE_PEEK) == 0 || Cover_IsYawInAimRange(ps, ps->viewangles[YAW])))
        cs.flags |= COVER_CORNER_TRANS_AIM;
    Cover_StartYawLerp(ps, cs.modelYaw, -1.0f, bgv.cover_corner_trans_duration.integer);
    Cover_InitPosLerp(ps);
}

// Looks for a corner on the side that the player faces, and stands at it if there is one. jb_mp_s: 0x10206540
static bool Cover_CheckEntryCorner(pmove_t *pm) // my name
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    cs.flags &= ~COVER_CORNERS;
    cs.cover_ex_flags &= ~(COVER_EX_CORNER_SCAN | COVER_EX_CAN_TURN_CORNER);
    Cover_UpdateSurfaceInfo(pm);
    if (!Cover_IsCornerPosValid(ps))
        return false;

    const float kneeHeight = bgv.cover_test_height_knee.value;
    const float dist = bgv.cover_trace_dist.value;
    float start[3];
    Cover_GetCornerStandPos(ps, bgv.cover_offset_side_peek.value, start);
    start[2] += kneeHeight;
    float end[3];
    Vec3Mad(start, -(double)dist, cs.surfaceNormal, end);
    trace_t trace;
    PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_BRUSH);
    if (Cover_HitCover(trace))
    {
        Vec3Mad(start, -(double)dist * trace.fraction, cs.surfaceNormal, cs.nearestPos);
        cs.nearestPos[2] -= kneeHeight;
        Vec3Copy(trace.normal, cs.surfaceNormal);
    }
    return true;
}

// Where to stand and which way to face when entering: at a corner if one is near. jb_mp_s: 0x102069F0
static void Cover_FindEntryPos(pmove_t *pm) // my name
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    float standPos[3];
    Cover_GetStandPos(ps, standPos);
    Cover_CheckStandingWall(pm, standPos);
    Cover_DuckForWall(ps);
    const float start[3] = { standPos[0], standPos[1],
        standPos[2] +
            (Cover_IsDucking(ps) ? bgv.cover_test_height_knee.value : bgv.cover_test_height_stand_min.value) };
    float right[3];
    Cover_WallRight(cs.surfaceNormal, right);

    const float angle = AngleSubtract(ps->viewangles[YAW], vectoyaw(cs.surfaceNormal));
    if (angle > -180.0f && angle < 0.0f)
        cs.flags &= ~COVER_FACES_RIGHT;
    else if (angle > 0.0f && angle < 180.0f)
        cs.flags |= COVER_FACES_RIGHT;
    if ((cs.flags & COVER_MODE_DASH_FINISH) == 0 && Cover_PushesToOtherSide(ps))
        cs.flags ^= COVER_FACES_RIGHT;

    if (Cover_CheckEntryCorner(pm))
        return;
    cs.flags ^= COVER_FACES_RIGHT;
    if (Cover_CheckEntryCorner(pm))
        return;
    cs.flags ^= COVER_FACES_RIGHT;

    // Further along the wall, until it ends or something is in the way
    const float offset = bgv.cover_surface_offset.value;
    float dist = bgv.cover_entry_side_dist_min.value;
    for (int32_t i = 0; i < bgv.cover_entry_test_times.integer;
         ++i, dist += bgv.cover_entry_test_dist_delta.value)
    {
        float side[3];
        Vec3Mad(start, Cover_FacesRight(ps) ? dist : -dist, right, side);
        trace_t trace;
        PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, side, ps->clientNum, MASK_COVER_BODY);
        if (Cover_HitOrSolid(trace))
            return;
        float wall[3];
        Vec3Mad(side, -(double)bgv.cover_trace_dist.value, cs.surfaceNormal, wall);
        PM_playerTrace(pm, &trace, side, vec3_origin, vec3_origin, wall, ps->clientNum,
            MASK_COVER_BODY | MASK_COVER_BRUSH);
        if (Cover_HitOrSolid(trace))
            continue;

        if (dist <= 0.0f)
            return;
        float before = 0.0f;
        if (dist > bgv.cover_entry_side_dist_min.value)
            before = dist - bgv.cover_entry_test_dist_delta.value;
        before -= 1.0f;
        if (!Cover_FacesRight(ps))
            before = -before;
        Vec3Mad(standPos, before, right, cs.nearestPos);
        Vec3Mad(cs.nearestPos, -(double)offset, cs.surfaceNormal, cs.nearestPos);
        cs.flags &= ~COVER_MUST_DUCK;
        if (!Cover_CheckEntryCorner(pm))
            Vec3Mad(standPos, -(double)offset, cs.surfaceNormal, cs.nearestPos);
        return;
    }
}

// jb_mp_s: 0x10203B10
static void Cover_OverrideFacingForBackwardRun(playerState_t *ps)
{
    CoverState &cs = ps->coverState;
    cs.flags &= ~COVER_ENTERS_INTO_AIM;
    cs.layerFlags &= ~COVER_LAYER_ENTER_SIDE;
    if (Cover_ShouldEnterModeMoveAim(ps))
    {
        cs.flags |= COVER_ENTERS_INTO_AIM;
        if (Cover_FacesRight(ps))
            cs.flags |= COVER_AIMS_RIGHT;
        else
            cs.flags &= ~COVER_AIMS_RIGHT;
    }
    if (std::fabs(Cover_GetViewDelta(ps, Cover_GetTowardSurfaceYaw(ps))) <=
        bgv.cover_mode_enter_angle_for_anims.value)
        return;
    cs.layerFlags |= COVER_LAYER_ENTER_SIDE;
    float right[3];
    Cover_WallRight(cs.surfaceNormal, right);
    float dir[3];
    Cover_GetDashDir(ps, dir);
    if (Vec3Dot(dir, right) >= 0.0f)
        cs.flags &= ~COVER_AIMS_RIGHT;
    else
        cs.flags |= COVER_AIMS_RIGHT;
}

// jb_mp_s: 0x10207220
static void Cover_EnterModeEnterCover(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_ENTER_COVER) != 0)
        return;
    ps->pm_flags &= ~PMF_SIGHT_AIMING;
    cs.flags |= COVER_MODE_ENTER_COVER;
    cs.modeStartTime = ps->commandTime;
    cs.cover_ex_flags = (cs.cover_ex_flags & 0xFFBBBFEF) | COVER_EX_BUTTON_HELD;
    cs.prevMode = 0;
    ps->weaponShotCount = 0;
    Cover_SetMotionBlur(false);
    Cover_FindEntryPos(pm);
    Cover_StartYawLerp(ps, ps->viewangles[YAW], -1.0f, Cover_GetEnterCoverDuration(ps));
    Cover_InitPosLerp(ps);
    Cover_OverrideFacingForBackwardRun(ps);
    Cover_PlayLocalSound(pm, "step_walk_plr_concrete");
}

static void Cover_SetDashTargetAsNext(CoverState &cs, const coverBGInfo_t *info)
{
    Vec3Copy(info->surfaceNormal, cs.nextSurfaceNormal);
    Vec3Copy(info->nearestPos, cs.nearestPos);
}

// jb_mp_s: 0x1020C660
static void Cover_EnterModeDash(playerState_t *ps)
{
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_DASH) != 0)
        return;
    const bool fromOutside = (cs.cover_ex_flags & COVER_EX_DASH_IN) != 0 && !IsInCover(ps);
    cs.cover_ex_flags &= 0xEFFEFFEF;
    Cover_SetMode(ps, COVER_KEEP, COVER_MODE_DASH);
    if (fromOutside)
        cs.prevMode = 0;
    if ((cs.flags & COVER_COPLANAR_DASH) == 0)
        Cover_SetMotionBlur(true);
    Vec3Copy(ps->origin, cs.cornerPos);
    cs.pushAheadTimeLast = ps->commandTime;
    cs.walkAnimFrac = 0.0f;
    cs.dashSpeed = (int32_t)bgv.cover_dash_start_speed.value;
    const coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    Cover_SetDashTargetAsNext(cs, info);
    if (info->moveForward || info->moveRight)
        cs.cover_ex_flags |= COVER_EX_STICK_LOCKED;
    if ((cs.flags & COVER_COPLANAR_DASH) != 0)
    {
        cs.layerFlags &= ~(COVER_LAYER_SHORT_DASH | COVER_LAYER_LONG_DASH);
        cs.flags ^= COVER_FACES_RIGHT;
        const float distSq = Vec3DistanceSq(ps->origin, info->nearestPos);
        const float shortDist = bgv.cover_dash_coplanar_short_dist.value;
        const float longDist = bgv.cover_dash_coplanar_long_dist.value;
        if ((float)((double)shortDist * shortDist) > distSq)
            cs.layerFlags |= COVER_LAYER_SHORT_DASH;
        else if (distSq > (float)((double)longDist * longDist))
            cs.layerFlags |= COVER_LAYER_LONG_DASH;
    }
    Vec3Copy(cs.nextSurfaceNormal, cs.surfaceNormal);
    Cover_StartYawLerp(ps, cs.modelYaw, -1.0f, 200);
    Cover_InitPosLerp(ps);
    cs.cover_ex_flags &= ~(COVER_EX_LOW_COVER | COVER_EX_WALL_DUCKED | COVER_EX_WALL | COVER_EX_CAN_DASH);
    if (Cover_IsDucking(ps))
    {
        cs.flags &= ~COVER_MUST_DUCK;
        BG_AddEvent(ps, EV_STANCE_FORCE_STAND, 0);
        cs.cover_ex_flags |= COVER_EX_DASH_DUCKED;
    }
    PM_ResetWeaponState(ps);
}

// Slides the last bit into cover. jb_mp_s: 0x102070E0
static void Cover_EnterModeDashFinish(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_DASH_FINISH) != 0)
        return;
    cs.cover_ex_flags = (cs.cover_ex_flags & 0xFFBBFFEF) | COVER_EX_BUTTON_HELD;
    Cover_SetMode(ps, COVER_KEEP, COVER_MODE_DASH_FINISH);
    Cover_SetMotionBlur(false);
    cs.pushAheadTimeLast = 0;
    Cover_SetDashTargetAsNext(cs, Cover_GetBGInfo(ps));
    Vec3Copy(cs.nextSurfaceNormal, cs.surfaceNormal);
    cs.cover_ex_flags &= ~COVER_EX_DASH_DUCKED;
    Cover_FindEntryPos(pm);
    Cover_UpdateSurfaceInfo(pm);
    Cover_DuckForWall(ps);
    Cover_OverrideFacingForBackwardRun(ps);
    if ((cs.flags & COVER_COPLANAR_DASH) != 0)
        Cover_EnterModePeek(ps);
}

// jb_mp_s: 0x10201070
static void Cover_EnterModeDashRecover(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_DASH_RECOVER) != 0)
        return;
    cs.cover_ex_flags &= ~(COVER_EX_DASH_IN | COVER_EX_CAN_TURN_CORNER);
    Cover_SetMode(ps, COVER_KEEP, COVER_MODE_DASH_RECOVER);
    cs.pushAheadTimeLast = 0;
    cs.modelYaw = Cover_GetTowardSurfaceYaw(ps);
    if ((cs.flags & COVER_COPLANAR_DASH) == 0)
        Cover_PlayLocalSound(pm, "fol_dash_wallstop");
}

// ---- when to change the mode ----

// jb_mp_s: 0x101FF620
static bool Cover_CanDoCoplanarDash(const playerState_t *ps)
{
    const CoverState &cs = ps->coverState;
    return bgv.cover_dash_coplaner_enabled.enabled && bgv.cover_dash_coplaner_enabled_actual.enabled &&
        Cover_PushesToSide(ps) && (cs.flags & (COVER_MODE_PEEK | COVER_MODE_CORNER_TRANS)) != 0 &&
        (cs.cover_ex_flags & COVER_EX_CAN_DASH) != 0 && (cs.flags & COVER_COPLANAR_DASH) != 0;
}

// Sets weapFlags 0x4000 while it is so, for the hint. jb_mp_s: 0x101FF670
static bool Cover_CanDoDash(playerState_t *ps)
{
    if (!bgv.pm_allowCover.enabled)
    {
        ps->weapFlags &= ~0x4000u;
        return false;
    }
    const CoverState &cs = ps->coverState;
    if ((bgv.dash_cover_to_cover.enabled && (cs.cover_ex_flags & COVER_EX_DASH_TARGET) == 0) ||
        BG_UsingSniperScope(ps) || Cover_CanDoCoplanarDash(ps) || bgv.cover_disable.enabled)
        return false;
    // dash_stop, corner_trans, aim_around_corner, aim, peek or move_aim
    const bool inRightMode = (cs.flags & 0x4BC0) != 0;
    const bool allowed = bgv.cover_dash_from1stperson_enabled.enabled
        ? !IsInCover(ps) || inRightMode
        : bgv.cover_dash_fromCover_enabled.enabled && inRightMode;
    if (allowed && (cs.cover_ex_flags & COVER_EX_CAN_DASH) != 0)
    {
        ps->weapFlags |= 0x4000;
        return true;
    }
    ps->weapFlags &= ~0x4000u;
    return false;
}

static bool Cover_Pressed(const pmove_t *pm, uint32_t button)
{
    return (pm->cmd.buttons & button) != 0 && (pm->oldcmd.buttons & button) == 0;
}

// jb_mp_s: 0x10200D80
static bool Cover_CheckCoplanarDash(const pmove_t *pm) // my name
{
    return Cover_CanDoCoplanarDash(pm->ps) && Cover_Pressed(pm, BUTTON_COVER_CORNER);
}

// jb_mp_s: 0x10200DB0
static bool Cover_CheckDash(pmove_t *pm) // my name
{
    playerState_t *const ps = pm->ps;
    if (!bgv.cover_dash_enabled.enabled)
    {
        ps->weapFlags &= ~0x4000u;
        return false;
    }
    if (!Cover_CanDoDash(ps) || !Cover_Pressed(pm, BUTTON_COVER_DASH))
        return false;
    ps->coverState.flags &= ~COVER_COPLANAR_DASH;
    return true;
}

// jb_mp_s: 0x101FF710
bool Cover_CanDoCornerTrans(const playerState_t *ps)
{
    const CoverState &cs = ps->coverState;
    if (!bgv.cover_corner_trans_enabled.enabled || (cs.cover_ex_flags & COVER_EX_CAN_TURN_CORNER) == 0 ||
        (cs.flags & COVER_BLIND_FIRE) != 0)
        return false;
    if ((cs.flags & COVER_CORNER_CONCAVE) != 0)
        return bgv.cover_corner_concave_trans_enabled.enabled &&
            ((cs.flags & COVER_MODE_MOVE) != 0 ||
                ((cs.flags & COVER_MODE_MOVE_AIM) != 0 && (cs.cover_ex_flags & COVER_EX_LOW_COVER) == 0)) &&
            Cover_PushesToSide(ps);
    if (!bgv.cover_corner_open_trans_enabled.enabled)
        return false;
    if ((cs.flags & COVER_CORNER_THIN_WALL) != 0)
    {
        if ((cs.flags & COVER_MODE_AIM_AROUND_CORNER) == 0 || !Cover_PushesForward(ps))
            return false;
        // Has to look along the wall behind the corner
        float side[3];
        Cover_WallSide(Cover_GetBGInfo(ps)->cornerNormal, Cover_FacesRight(ps), side);
        float forward[3];
        AngleVectors(ps->viewangles, forward, nullptr, nullptr);
        return Vec3Dot(forward, side) > 0.0f;
    }
    if ((cs.flags & COVER_CORNER_OPEN) != 0)
        return Cover_PushesAroundOpenCorner(ps);
    return (cs.flags &
               (COVER_MODE_MOVE_AIM | COVER_MODE_PEEK | COVER_MODE_AIM | COVER_MODE_AIM_AROUND_CORNER)) != 0 &&
        Cover_PushesForward(ps);
}

// jb_mp_s: 0x10200E00
static bool Cover_CheckCornerTrans(pmove_t *pm) // my name
{
    playerState_t *const ps = pm->ps;
    if (!Cover_CanDoCornerTrans(ps) || Cover_CanDoCoplanarDash(ps))
        return false;
    if (!bgv.cover_stick_exit.enabled)
        return (pm->cmd.buttons & BUTTON_JUMP) != 0;
    if (!Cover_Pressed(pm, BUTTON_COVER_CORNER))
        return false;
    if ((ps->coverState.flags & COVER_CORNER_OPEN) != 0)
        ps->coverState.cover_ex_flags |= COVER_EX_EXIT_DELAY;
    return true;
}

// Low enough and allowed to aim over it.
static bool Cover_CanAimOverLowCover(const playerState_t *ps)
{
    return (ps->pm_flags & PMF_DUCKED) != 0 && (ps->coverState.cover_ex_flags & COVER_EX_LOW_COVER) != 0 &&
        (ps->coverState.layerFlags & COVER_LAYER_NO_LOW_AIM) == 0;
}

static bool Cover_IsAtCorner(const playerState_t *ps)
{
    return Cover_IsNearingEdge(ps) && Cover_IsCornerPosValid(ps);
}

static bool Cover_IsBlindFiring(const playerState_t *ps)
{
    return (ps->coverState.flags & COVER_BLIND_FIRE) != 0;
}

// jb_mp_s: 0x1020D520
static void Cover_CheckModeEnterCover(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    if (pm->oldcmd.serverTime < Cover_GetEnterCoverDuration(ps) + ps->coverState.modeStartTime)
        return;
    if (Cover_ShouldEnterModeMoveAim(ps))
        Cover_EnterModeMoveAim(ps);
    else if (bgv.cover_corner_aim_enabled.enabled && Cover_IsAtCorner(ps) && !Cover_PushesToOtherSide(ps))
        Cover_EnterModePeek(ps);
    else
        Cover_EnterModeMove(pm);
}

// jb_mp_s: 0x102068B0
static void Cover_CheckModeMove(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    if (Cover_CheckCornerTrans(pm))
    {
        Cover_EnterModeCornerTrans(pm);
        return;
    }
    if (!Cover_HasJustTurnedCorner(ps) && Cover_ShouldEnterModeMoveAim(ps))
    {
        Cover_EnterModeMoveAim(ps);
        return;
    }
    if (Cover_IsNearingPeekEdge(ps) && Cover_IsCornerPosValid(ps) &&
        (bgv.cover_autoaim_atpeek_with_ads.enabled || Cover_WantsToAim(ps)))
    {
        Cover_EnterModePeek(ps);
        return;
    }
    if (BG_IsReloading(ps->weaponstate))
        return;
    const uint32_t layerFlags = ps->coverState.layerFlags;
    if ((Cover_CanAimOverLowCover(ps) && (Cover_WantsToAimOver(ps) || Cover_IsBlindFiring(ps))) ||
        ((ps->pm_flags & PMF_DUCKED) != 0 && (layerFlags & COVER_LAYER_GLASS) != 0 &&
            (layerFlags & COVER_LAYER_NO_LOW_AIM) == 0 && Cover_IsBlindFiring(ps)))
        Cover_EnterModeAimLowCover(pm);
}

// jb_mp_s: 0x1020D300
static void Cover_CheckModeMoveAim(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    if (BG_IsReloading(ps->weaponstate) && !Cover_IsWeaponAtWall(ps))
    {
        if (Cover_IsAtCorner(ps))
            Cover_EnterModePeek(ps);
        else
            Cover_EnterModeMove(pm);
        return;
    }
    if (Cover_CheckCornerTrans(pm))
    {
        Cover_EnterModeCornerTrans(pm);
        return;
    }
    if (Cover_CheckDash(pm))
    {
        Cover_EnterModeDash(ps);
        return;
    }
    const bool aimsOver = Cover_CanAimOverLowCover(ps) &&
        (Cover_WantsToAimOver(ps) || (ps->coverState.cover_ex_flags & COVER_EX_STICK_LOCKED) != 0);
    if (Cover_ShouldEnterModeMoveAim(ps))
    {
        if (!Cover_IsLookingAwayOverLowCover(ps, Cover_GetTowardSurfaceYaw(ps)) && aimsOver)
            Cover_EnterModeAimLowCover(pm);
        return;
    }
    if (!Cover_IsAtCorner(ps))
    {
        if (aimsOver)
            Cover_EnterModeAimLowCover(pm);
        else
            Cover_EnterModeMove(pm);
        return;
    }
    if (Cover_IsYawInAimRange(ps, ps->viewangles[YAW]) && Cover_WantsToAim(ps) &&
        Cover_GetAngleAroundWall(ps, ps->viewangles[YAW]) == 0.0f)
        Cover_EnterModeAim(ps);
    else if (bgv.cover_corner_aim_enabled.enabled)
        Cover_EnterModePeek(ps);
    else
        Cover_EnterModeMove(pm);
}

// jb_mp_s: 0x1020D100
static void Cover_CheckModePeek(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if ((ps->weapFlags & PWF_USING_OFFHAND) != 0)
        return;
    if (Cover_CheckCornerTrans(pm))
    {
        Cover_EnterModeCornerTrans(pm);
        return;
    }
    if (Cover_CheckCoplanarDash(pm) || Cover_CheckDash(pm))
    {
        Cover_EnterModeDash(ps);
        return;
    }
    const bool reloading = BG_IsReloading(ps->weaponstate);
    if (!reloading && Cover_IsPeekingAway(ps, Cover_GetTowardSurfaceYaw(ps)))
    {
        Cover_EnterModeMoveAim(ps);
        return;
    }
    if ((cs.cover_ex_flags & COVER_EX_STICK_LOCKED) == 0 &&
        (Cover_PushesToOtherSide(ps) ||
            (!Cover_IsCornerPosValid(ps) && (cs.prevMode & COVER_MODE_AIM_AROUND_CORNER) == 0)))
    {
        Cover_EnterModeMove(pm);
        return;
    }
    if (reloading)
        return;
    const int32_t delay = Cover_Milliseconds((cs.prevMode & COVER_ALL_AIM_MODES) != 0
            ? bgv.cover_peek_to_aim_delay2.value
            : bgv.cover_peek_to_aim_delay.value);
    if (ps->commandTime - cs.modeStartTime > delay && (Cover_WantsToAim(ps) || Cover_IsBlindFiring(ps)) &&
        Cover_IsYawInAimRange(ps, ps->viewangles[YAW]))
        Cover_EnterModeAim(ps);
    else if (Cover_CanAimOverLowCover(ps) && (Cover_WantsToAimOver(ps) || Cover_IsBlindFiring(ps)))
        Cover_EnterModeAimLowCover(pm);
}

// jb_mp_s: 0x1020CEE0
static void Cover_CheckModeAim(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const float viewYaw = ps->viewangles[YAW];
    if (!Cover_IsCornerPosValid(ps))
    {
        Cover_EnterModePeek(ps);
        return;
    }
    if (Cover_CheckCornerTrans(pm))
    {
        Cover_EnterModeCornerTrans(pm);
        return;
    }
    if (Cover_CheckDash(pm))
    {
        Cover_EnterModeDash(ps);
        return;
    }
    if (Cover_ShouldEnterModeMoveAim(ps) && !Cover_IsYawInAimRange(ps, viewYaw))
    {
        Cover_EnterModeMoveAim(ps);
        return;
    }
    if (ps->commandTime >= cs.modeStartTime + Cover_Milliseconds(bgv.cover_pos_lerp_duration_aim.value) &&
        Cover_GetAngleAroundWall(ps, viewYaw) > 0.0f && Cover_WantsToAim(ps) && !Cover_IsBlindFiring(ps))
    {
        Cover_EnterModeAimAroundCorner(ps);
        return;
    }
    if (BG_IsReloading(ps->weaponstate) && !Cover_IsWeaponAtWall(ps))
    {
        Cover_EnterModePeek(ps);
        return;
    }
    if (ps->weaponstate == WEAPON_FIRING)
        return;
    if (!Cover_IsYawInAimRange(ps, viewYaw))
    {
        Cover_EnterModePeek(ps);
        return;
    }
    if (Cover_IsBlindFiring(ps))
    {
        if (ps->commandTime > cs.fireDelayEndTime)
            Cover_EnterModePeek(ps);
        return;
    }

    bool aimsOver;
    if (Cover_WantsToAim(ps))
    {
        aimsOver = Cover_CanAimOverLowCover(ps) && Cover_PushesToOtherSide(ps);
    }
    else
    {
        if ((cs.prevMode & COVER_MODE_PEEK) == 0 ||
            ps->commandTime > cs.modeStartTime + bgv.cover_aim_mode_duration_min.integer)
        {
            Cover_EnterModePeek(ps);
            return;
        }
        aimsOver = Cover_CanAimOverLowCover(ps) && Cover_WantsToAimOver(ps);
    }
    if (aimsOver)
        Cover_EnterModeAimLowCover(pm);
}

// jb_mp_s: 0x1020CDA0
static void Cover_CheckModeAimAroundCorner(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    if ((ps->weapFlags & PWF_USING_OFFHAND) != 0)
        return;
    if (!Cover_IsCornerPosValid(ps))
        Cover_EnterModeAim(ps);
    else if (Cover_CheckCornerTrans(pm))
        Cover_EnterModeCornerTrans(pm);
    else if (Cover_CheckDash(pm))
        Cover_EnterModeDash(ps);
    else if (BG_IsReloading(ps->weaponstate) && !Cover_IsWeaponAtWall(ps))
        Cover_EnterModePeek(ps);
    else if (Cover_GetAngleAroundWall(ps, ps->viewangles[YAW]) == 0.0f)
        Cover_EnterModeAim(ps);
    else if (!Cover_WantsToAim(ps))
        Cover_EnterModePeek(ps);
    else if (Cover_IsBlindFiring(ps))
    {
        if (ps->commandTime > ps->coverState.fireDelayEndTime)
            Cover_EnterModePeek(ps);
    }
    else if (Cover_CanAimOverLowCover(ps) && Cover_WantsToAimOver(ps))
        Cover_EnterModeAimLowCover(pm);
}

// jb_mp_s: 0x1020CC30
static void Cover_CheckModeAimLowCover(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const CoverState &cs = ps->coverState;
    if ((ps->weapFlags & PWF_USING_OFFHAND) != 0)
        return;
    if (Cover_IsLookingAwayOverLowCover(ps, Cover_GetTowardSurfaceYaw(ps)))
    {
        Cover_EnterModeMoveAim(ps);
        return;
    }
    if (BG_IsReloading(ps->weaponstate) && !Cover_IsWeaponAtWall(ps))
    {
        Cover_EnterModeMove(pm);
        return;
    }
    if (Cover_IsBlindFiring(ps))
    {
        if (ps->commandTime > cs.fireDelayEndTime)
            Cover_EnterModeMove(pm);
        return;
    }
    if (Cover_WantsToAimOver(ps) && (cs.layerFlags & COVER_LAYER_NO_LOW_AIM) == 0)
        return;
    if (Cover_IsAtCorner(ps) && Cover_WantsToAim(ps) && Cover_IsYawInAimRange(ps, ps->viewangles[YAW]))
        Cover_EnterModeAim(ps);
    else if (!Cover_WantsToAim(ps) &&
        ps->commandTime > bgv.cover_aim_mode_duration_min.integer + cs.modeStartTime)
        Cover_EnterModeMove(pm);
}

// jb_mp_s: 0x1020CB80
static void Cover_CheckModeCornerTrans(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    if (pm->oldcmd.serverTime < bgv.cover_corner_trans_duration.integer + ps->coverState.modeStartTime)
        return;
    if ((ps->coverState.flags & COVER_CORNER_TRANS_AIMING) == COVER_CORNER_TRANS_AIMING &&
        Cover_ShouldEnterModeMoveAim(ps))
        Cover_EnterModeMoveAim(ps);
    else if (Cover_IsAtCorner(ps))
        Cover_EnterModePeek(ps);
    else
        Cover_EnterModeMove(pm);
}

// jb_mp_s: 0x10207370. What cover_debug_draw draws is left out.
static void Cover_CheckModeDash(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const uint32_t buttons = pm->cmd.buttons;
    const bool coplanar = (cs.flags & COVER_COPLANAR_DASH) != 0;
    float pos[3];
    Cover_GetDashPos(ps, pos);
    float dir[3];
    Cover_GetDashDir(ps, dir);
    float normal[3];
    Cover_GetDashSurfaceNormal(ps, normal);
    if (!coplanar)
        Vec3Mad(pos, -((double)bgv.cover_dash_finish_test_dist.value - 60.0), dir, pos);
    float delta[3];
    Vec3Sub(pos, ps->origin, delta);
    if (coplanar)
        delta[2] = 0.0f;
    if (pm->cmd.rightmove)
    {
        if ((float)(ps->viewHeightCurrent + 10.0) > std::fabs(delta[2]))
            delta[2] = 0.0f;
        Vec3Scale(delta, 0.5f, delta);
    }
    const float distSq = Vec3Dot(delta, delta);
    if (coplanar)
    {
        if (distSq < 4.0f)
            Cover_EnterModeDashFinish(pm);
        return;
    }

    const bool minTimePassed = (float)(ps->commandTime - cs.modeStartTime) > bgv.cover_minimum_dash_time.value * 1000.0;
    if ((cs.cover_ex_flags & COVER_EX_IN_REACH) != 0)
    {
        if ((bgv.dash_cover_to_cover.enabled && minTimePassed && (cs.cover_ex_flags & COVER_EX_DASH_TARGET) != 0) ||
            ((buttons & BUTTON_COVER) != 0 && (buttons & (BUTTON_COVER_EXIT | BUTTON_COVER_EXIT_ALT)) == 0))
            Cover_EnterModeEnterCover(pm);
    }
    else if (distSq < 3600.0f && Vec3Dot(normal, delta) < 0.0f)
    {
        Cover_EnterModeDashFinish(pm);
    }

    // The dash lasts as long as its button is held
    const int32_t elapsed = ps->commandTime - cs.modeStartTime;
    const bool held = (buttons & BUTTON_COVER_DASH) != 0 ||
        (Cover_GetBGInfo(ps)->pushFlags & COVER_PUSH_DASH) != 0;
    if (elapsed <= bgv.cover_minimum_dash_time.value * 1000.0 || held)
        return;
    if (bgv.dash_cover_to_cover.enabled)
    {
        if ((cs.flags & COVER_MODE_DASH) != 0 && (buttons & BUTTON_COVER) == 0)
            Cover_EnterModeExitCover(ps, true, false);
        return;
    }
    cs.lastSprintDuration = elapsed;
    Cover_EnterModeExitCover(ps, true, false);
}

// jb_mp_s: 0x1020CAE0
static void Cover_CheckModeDashRecover(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    if (pm->oldcmd.serverTime <
        ps->coverState.modeStartTime + Cover_Milliseconds(bgv.cover_dash_recover_duration.value))
        return;
    if (Cover_ShouldEnterModeMoveAim(ps))
        Cover_EnterModeMoveAim(ps);
    else if (!Cover_IsAtCorner(ps) || Cover_PushesToOtherSide(ps) || !Cover_EnterModePeek(ps))
        Cover_EnterModeMove(pm);
}

// jb_mp_s: 0x1020D5E0
static void Cover_CheckTransition(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const CoverState &cs = ps->coverState;
    const uint32_t flags = cs.flags;
    if ((flags & COVER_IN_COVER) == 0)
        return;
    if ((cs.layerFlags & COVER_LAYER_UNKNOWN_800) != 0)
    {
        if (ps->commandTime >= cs.modeStartTime + 500)
            Cover_EnterModeExitCover(ps, true, false);
    }
    else if ((flags & COVER_MODE_ENTER_COVER) != 0)
        Cover_CheckModeEnterCover(pm);
    else if ((flags & COVER_MODE_EXIT_COVER) != 0)
    {
        // jb_mp_s: 0x1020C5F0
        if (pm->oldcmd.serverTime >= Cover_GetExitCoverDuration(ps) + cs.modeStartTime)
            Cover_ExitDead(ps, bgs->getLocalClientNum(pm), pm->cmd.buttons);
    }
    else if ((flags & COVER_MODE_MOVE) != 0)
        Cover_CheckModeMove(pm);
    else if ((flags & COVER_MODE_MOVE_AIM) != 0)
        Cover_CheckModeMoveAim(pm);
    else if ((flags & COVER_MODE_PEEK) != 0)
        Cover_CheckModePeek(pm);
    else if ((flags & COVER_MODE_AIM) != 0)
        Cover_CheckModeAim(pm);
    else if ((flags & COVER_MODE_AIM_AROUND_CORNER) != 0)
        Cover_CheckModeAimAroundCorner(pm);
    else if ((flags & COVER_MODE_AIM_LOW_COVER) != 0)
        Cover_CheckModeAimLowCover(pm);
    else if ((flags & COVER_MODE_CORNER_TRANS) != 0)
        Cover_CheckModeCornerTrans(pm);
    else if ((flags & COVER_MODE_DASH) != 0)
        Cover_CheckModeDash(pm);
    else if ((flags & COVER_MODE_DASH_FINISH) != 0)
    {
        if (pm->oldcmd.serverTime >= cs.modeStartTime + Cover_Milliseconds(bgv.cover_dash_finish_duration.value))
            Cover_EnterModeDashRecover(pm);
    }
    else if ((flags & COVER_MODE_DASH_STOP) != 0)
    {
        if (ps->commandTime >= bgv.cover_dash_stop_time_milli.integer + cs.modeStartTime)
            Cover_EnterModeExitCover(ps, true, false);
    }
    else if ((flags & COVER_MODE_DASH_RECOVER) != 0)
        Cover_CheckModeDashRecover(pm);
}

// ---- what a mode does each frame ----

static void Cover_StopWalking(playerState_t *ps)
{
    Cover_GetBGInfo(ps)->cmdRight = 0;
    ps->coverState.walkAnimFracRate = 0.0f;
    ps->coverState.walkAnimFrac = 0.0f;
    Vec3Clear(ps->velocity);
}

// While the player shoots or throws, and for a moment after a blind shot.
static void Cover_UpdateAttacking(playerState_t *ps, bool delayBlindFire) // my name
{
    CoverState &cs = ps->coverState;
    const bool attacks = ps->weaponstate == WEAPON_FIRING || BG_IsUsingOffhand(ps->weaponstate);
    if (!delayBlindFire)
    {
        cs.flags = attacks ? cs.flags | COVER_ATTACKING : cs.flags & ~COVER_ATTACKING;
        return;
    }
    const bool blindFire = (cs.flags & COVER_BLIND_FIRE) != 0;
    if (!attacks || (blindFire && Cover_GetAimDelay(ps) > 0))
    {
        cs.flags &= ~COVER_ATTACKING;
        return;
    }
    cs.flags |= COVER_ATTACKING;
    if (blindFire)
        cs.fireDelayEndTime = ps->commandTime + Cover_Milliseconds(bgv.cover_blind_fire_wait.value);
}

// jb_mp_s: 0x10201160
static void Cover_CalcWalkAnimSpeed(playerState_t *ps, float frametime)
{
    CoverState &cs = ps->coverState;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    if ((cs.flags & (COVER_MODE_MOVE | COVER_MODE_MOVE_AIM | COVER_MODE_AIM_LOW_COVER)) == 0)
        return;
    if (bgv.cover_new_locomotion.enabled && (cs.flags & (COVER_MODE_MOVE | COVER_MODE_MOVE_AIM)) != 0)
    {
        // With these animations walkAnimFrac is the speed, below 0 to the left
        cs.walkAnimFrac = Vec3Length(ps->velocity);
        if (cs.walkAnimFrac < 1.0f)
            cs.walkAnimFrac = 0.0f;
        float right[3];
        Cover_WallRight(cs.surfaceNormal, right);
        if (Vec3Dot(ps->velocity, right) < 0.0f)
            cs.walkAnimFrac = -cs.walkAnimFrac;
        return;
    }

    bool moving = false;
    const float oldFrac = cs.walkAnimFrac;
    if (std::abs((int32_t)info->cmdRight) < bgv.cover_walk_right_move_min.integer)
    {
        // Ends a step that was begun
        if (std::fabs(oldFrac) > 0.0099999998f && std::fabs(oldFrac) < 0.4000000059604645)
        {
            const int8_t finish = (int8_t)bgv.cover_walk_right_move_anim_finish.integer;
            info->cmdRight = oldFrac <= 0.0f ? (int8_t)-finish : finish;
        }
        else
        {
            info->cmdRight = 0;
            cs.walkAnimFrac = 0.0f;
        }
    }
    else
    {
        moving = true;
        if ((oldFrac > 0.0f && info->cmdRight < 0) || (oldFrac < 0.0f && info->cmdRight > 0))
            cs.walkAnimFrac = 0.0f;
    }

    float scale;
    if ((cs.flags & COVER_MODE_AIM_LOW_COVER) != 0)
        scale = bgv.cover_strafe_right_move_anim_fac.value;
    else if (ps->weapon)
        scale = Cover_IsDucking(ps) ? bgv.cover_walk_anim_fac_crch.value : bgv.cover_walk_anim_fac_stnd.value;
    else
        scale = Cover_IsDucking(ps) ? bgv.cover_walk_anim_fac_crch_un.value : bgv.cover_walk_anim_fac_stnd_un.value;
    cs.walkAnimFracRate = (float)((double)scale * info->cmdRight * bgv.cover_movement_scale_old.value);
    cs.walkAnimFrac = (float)((double)cs.walkAnimFracRate * frametime + cs.walkAnimFrac);
    if (std::fabs(cs.walkAnimFrac) > 1.0f)
    {
        if (moving)
            cs.walkAnimFrac = cs.walkAnimFrac <= 0.0f ? cs.walkAnimFrac + 1.0f : cs.walkAnimFrac - 1.0f;
        else
            cs.walkAnimFrac = 0.0f;
    }
}

// The player turns around when walking the other way. jb_mp_s: 0x101FDC10
static void Cover_FaceMovement(playerState_t *ps) // my name
{
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_MOVE) == 0)
        return;
    const bool newLocomotion = bgv.cover_new_locomotion.enabled;
    const int32_t enterMin = newLocomotion ? 0 : bgv.cover_rightmove_run_enter_min.integer;
    const int32_t exitMax = newLocomotion ? 0 : bgv.cover_rightmove_run_exit_max.integer;
    const int32_t move = Cover_GetBGInfo(ps)->moveRight;
    if ((cs.cover_ex_flags & COVER_EX_RUNS) != 0 ? std::abs(move) < exitMax : std::abs(move) <= enterMin)
    {
        cs.cover_ex_flags &= ~COVER_EX_RUNS;
        return;
    }
    cs.cover_ex_flags |= COVER_EX_RUNS;
    if (move < 0)
        cs.flags &= ~COVER_FACES_RIGHT;
    else if (move > 0)
        cs.flags |= COVER_FACES_RIGHT;
}

static bool Cover_IsStickReleased(const playerState_t *ps)
{
    const coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    const CoverState &cs = ps->coverState;
    return (!info->moveRight && !info->moveForward) ||
        ((cs.prevMode & COVER_MODE_DASH_FINISH) != 0 &&
            ps->commandTime - cs.modeStartTime > bgv.cover_dash_locked_stick_duration.integer);
}

static void Cover_ReleaseStickLock(playerState_t *ps)
{
    CoverState &cs = ps->coverState;
    if ((cs.cover_ex_flags & COVER_EX_STICK_LOCKED) != 0 && Cover_IsStickReleased(ps))
        cs.cover_ex_flags &= ~COVER_EX_STICK_LOCKED;
}

// Shooting from behind the wall starts with a new press of the button.
static void Cover_UpdateBlindFire(pmove_t *pm) // my name
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const bool canFire = Cover_CanKeepADS(ps) && ps->weaponstate == WEAPON_READY &&
        ps->ammoclip[BG_GetWeaponDef(ps->weapon)->iClipIndex] && (pm->cmd.buttons & BUTTON_ATTACK) != 0;
    if (!canFire)
        cs.flags &= ~COVER_BLIND_FIRE;
    else if ((pm->oldcmd.buttons & BUTTON_ATTACK) == 0)
        cs.flags |= COVER_BLIND_FIRE;
}

static bool Cover_IsMoveBlocked(const playerState_t *ps)
{
    return (Cover_IsNearingEdge(ps) && Cover_MovesAhead(ps)) ||
        (Cover_IsNearingEdgeBehind(ps) && Cover_MovesBack(ps));
}

// jb_mp_s: 0x10203830
static void Cover_UpdateModeMove(pmove_t *pm, float frametime)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    if ((cs.cover_ex_flags & COVER_EX_STICK_LOCKED) != 0)
    {
        if (Cover_IsStickReleased(ps))
            cs.cover_ex_flags &= ~COVER_EX_STICK_LOCKED;
        else
            Cover_StopWalking(ps);
    }
    info->cmdForward = 0;
    Cover_CalcWalkAnimSpeed(ps, frametime);
    if (Cover_IsNearingEdge(ps) && Cover_MovesAhead(ps))
        Cover_StopWalking(ps);
    bool stoppedBehind = false;
    if (!Cover_IsNearingEdgeBehind(ps))
    {
        cs.cover_ex_flags &= ~COVER_EX_TURN_AT_EDGE;
    }
    else if (Cover_MovesBack(ps))
    {
        Cover_StopWalking(ps);
        stoppedBehind = true;
    }
    else
    {
        cs.cover_ex_flags |= COVER_EX_TURN_AT_EDGE;
    }
    Cover_UpdateBlindFire(pm);

    const bool justAimed = (cs.prevMode & COVER_MODE_AIM_LOW_COVER) != 0 &&
        ps->commandTime <= cs.modeStartTime + Cover_Milliseconds(bgv.cover_low_cover_facing_chg_delay.value);
    if (!Cover_HasJustTurnedCorner(ps) && !justAimed)
    {
        if ((cs.cover_ex_flags & COVER_EX_LOW_COVER) == 0)
            Cover_UpdateFacing(ps, COVER_FACES_RIGHT, stoppedBehind);
        Cover_FaceMovement(ps);
    }

    if ((cs.cover_ex_flags & COVER_EX_TURN_AT_EDGE) != 0 && Cover_IsNearingEdgeBehind(ps))
    {
        if (Cover_FacesRight(ps) && info->moveRight < -20)
        {
            cs.cover_ex_flags &= ~COVER_EX_TURN_AT_EDGE;
            cs.flags &= ~COVER_FACES_RIGHT;
        }
        else if (!Cover_FacesRight(ps) && info->moveRight > 20)
        {
            cs.cover_ex_flags &= ~COVER_EX_TURN_AT_EDGE;
            cs.flags |= COVER_FACES_RIGHT;
        }
    }
}

// jb_mp_s: 0x102036C0
static void Cover_UpdateModeMoveAim(pmove_t *pm, float frametime)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    Cover_ReleaseStickLock(ps);
    Cover_GetBGInfo(ps)->cmdForward = 0;
    Cover_CalcWalkAnimSpeed(ps, frametime);
    Cover_UpdateAttacking(ps, false);
    if ((cs.cover_ex_flags & COVER_EX_STICK_LOCKED) != 0 || Cover_IsMoveBlocked(ps))
        Cover_StopWalking(ps);
    Cover_UpdateFacing(ps, COVER_AIMS_RIGHT, false);
    if ((cs.flags & COVER_AIMS_RIGHT) != 0)
        cs.flags |= COVER_FACES_RIGHT;
    else
        cs.flags &= ~COVER_FACES_RIGHT;
    Cover_FaceMovement(ps);
}

// jb_mp_s: 0x102035B0
static void Cover_UpdateModePeek(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    Cover_ReleaseStickLock(ps);
    info->cmdForward = 0;
    info->cmdRight = 0;
    Vec3Clear(ps->velocity);
    Cover_UpdateBlindFire(pm);
}

// jb_mp_s: 0x101FE120
static void Cover_UpdateModeAim(playerState_t *ps)
{
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    info->cmdForward = 0;
    info->cmdRight = 0;
    Vec3Clear(ps->velocity);
    Cover_UpdateAttacking(ps, true);
}

// jb_mp_s: 0x10205FC0
static void Cover_UpdateModeAimAroundCorner(playerState_t *ps)
{
    Cover_UpdateModeAim(ps);
    if (!Cover_WantsToAim(ps) && ps->commandTime >= ps->coverState.yawLerpTimeEnd)
        Cover_StartYawLerp(ps, ps->coverState.modelYaw, -1.0f, -1);
}

// jb_mp_s: 0x102033A0
static void Cover_UpdateModeAimLowCover(pmove_t *pm, float frametime)
{
    playerState_t *const ps = pm->ps;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    info->cmdForward = 0;
    bool stops = Cover_IsMoveBlocked(ps) || Cover_IsBlindFiring(ps);
    if (!stops)
    {
        // Is the wall there too high to aim over it?
        float side;
        if (Cover_FacesRight(ps))
            side = info->moveRight < 0 ? -6.0f : 20.0f;
        else
            side = info->moveRight > 0 ? 12.0f : -16.0f;
        float hitPos[3];
        float hitNormal[3];
        stops = Cover_TraceWall(ps->origin, pm, bgv.cover_trace_dist.value, side,
                    bgv.cover_test_height_low_cover.value, hitPos, hitNormal, true, true, false) ||
            std::abs((int32_t)info->cmdRight) < bgv.cover_low_cover_side_move_min.integer;
    }
    if (stops)
        Cover_StopWalking(ps);
    Cover_CalcWalkAnimSpeed(ps, frametime);
    Cover_UpdateAttacking(ps, true);
}

// jb_mp_s: 0x10200FE0
static void Cover_UpdateModeCornerTrans(playerState_t *ps)
{
    CoverState &cs = ps->coverState;
    Cover_StopWalking(ps);
    cs.flags &= ~COVER_ATTACKING;
    if ((cs.flags & COVER_CORNER_TRANS_AIMING) == COVER_CORNER_TRANS_AIMING && (cs.flags & COVER_CORNER_OPEN) == 0)
        Cover_UpdateFacing(ps, COVER_FACES_RIGHT, true);
}

// Looks for things in the way, to go around them. jb_mp_s: 0x10203CF0
static void Cover_CheckDashBlocked(pmove_t *pm) // my name
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const float width = bgv.cover_entry_side_dist_min.value;
    const float halfWidth = (float)(width * 0.5);
    const float kneeHeight = bgv.cover_test_height_knee.value;
    const float mins[3] = { -width, -width, 0.0f };
    const float maxs[3] = { width, width, bgv.cover_test_height_stand_min.value - kneeHeight };
    cs.cover_ex_flags &= ~COVER_EX_DASH_BLOCKED;

    float dir[3];
    Cover_GetDashDir(ps, dir);
    float side[3];
    Cover_WallSide(dir, false, side); // to the right of the dash
    const float base[3] = { ps->origin[0], ps->origin[1], ps->origin[2] + kneeHeight };
    const auto check = [&](float offset, uint32_t flag) {
        float start[3];
        Vec3Mad(base, offset, side, start);
        float end[3];
        Vec3Mad(start, 20.0, dir, end);
        trace_t trace;
        PM_playerTrace(pm, &trace, start, mins, maxs, end, ps->clientNum, MASK_COVER_MOVE);
        if (trace.fraction == 1.0f)
            return;
        cs.cover_ex_flags |= flag;
        Vec3Copy(trace.normal, Cover_GetBGInfo(ps)->dashBlockNormal);
    };
    check(halfWidth, COVER_EX_DASH_BLOCKED_LEFT);
    check(-halfWidth, COVER_EX_DASH_BLOCKED_RIGHT);

    const uint32_t blocked = cs.cover_ex_flags & COVER_EX_DASH_BLOCKED;
    if (!blocked)
    {
        cs.pushAheadTimeLast = ps->commandTime;
        return;
    }
    if (ps->commandTime - cs.pushAheadTimeLast > bgv.cover_dash_avoid_duration_max.integer)
    {
        cs.cover_ex_flags |= COVER_EX_MUST_EXIT;
        return;
    }
    if (blocked != COVER_EX_DASH_BLOCKED)
        return;
    if (ps->commandTime - cs.modeStartTime <= bgv.cover_dash_avoid_duration_initial.integer)
    {
        cs.cover_ex_flags &= ~(Cover_FacesRight(ps) ? COVER_EX_DASH_BLOCKED_LEFT : COVER_EX_DASH_BLOCKED_RIGHT);
        return;
    }

    // Both sides: the one from which more of the way to the target is free
    float target[3];
    Vec3Mad(cs.nearestPos, bgv.cover_surface_offset.value, cs.nextSurfaceNormal, target);
    target[2] += kneeHeight;
    const auto freePart = [&](double offset) {
        float start[3];
        Vec3Mad(base, offset, side, start);
        trace_t trace;
        PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, target, ps->clientNum, MASK_COVER_MOVE);
        return trace.fraction;
    };
    const float right = freePart(30.0);
    const float left = freePart(-30.0);
    if (right > left)
        cs.cover_ex_flags &= ~COVER_EX_DASH_BLOCKED_LEFT;
    else if (left > right)
        cs.cover_ex_flags &= ~COVER_EX_DASH_BLOCKED_RIGHT;
}

// jb_mp_s: 0x102052D0
static void Cover_UpdateModeDash(pmove_t *pm, float frametime)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    const bool coplanar = (cs.flags & COVER_COPLANAR_DASH) != 0;
    if (!coplanar)
        Cover_SetDashTargetAsNext(cs, info);
    Cover_StopWalking(ps);

    // jb_mp_s: 0x101FDB70
    cs.walkAnimFrac = (float)((double)Cover_UnpackDashSpeed(ps) * bgv.cover_dash_anim_fac.value * frametime +
        cs.walkAnimFrac);
    while (cs.walkAnimFrac > 1.0f)
        cs.walkAnimFrac = cs.walkAnimFrac - 1.0f;

    cs.lastDashTime = ps->commandTime;
    Cover_CheckDashBlocked(pm);
    if (!info->moveForward && !info->moveRight)
        cs.cover_ex_flags &= ~COVER_EX_STICK_LOCKED;
    info->dashDistSq = 0.0f;
    if (coplanar)
    {
        float pos[3];
        Cover_GetDashPos(ps, pos);
        info->dashDistSq = Vec3DistanceSq(pos, ps->origin);
    }
}

// Finishes a dash, or gets up from it. jb_mp_s: 0x101FF330, 0x101FF3A0
static void Cover_UpdateModeDashEnd(playerState_t *ps) // my name
{
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    Cover_StopWalking(ps);
    info->moveForward = 0;
    info->moveRight = 0;
    info->cmdForward = 0;
    ps->coverState.cover_ex_flags &= ~COVER_EX_STICK_LOCKED;
}

// ---- movement ----

// jb_mp_s: 0x101FE340
static void Cover_PullToWall(const playerState_t *ps, float frametime, float *velocity) // my name
{
    const CoverState &cs = ps->coverState;
    float standPos[3];
    Cover_GetStandPos(ps, standPos);
    float delta[3];
    Vec3Sub(standPos, ps->origin, delta);
    Vec3Mad(velocity, (double)Vec3Dot(cs.surfaceNormal, delta) / frametime, cs.surfaceNormal, velocity);
    if ((cs.layerFlags & COVER_LAYER_BLOCKED_NEAR) != 0)
    {
        float right[3];
        Cover_WallRight(cs.surfaceNormal, right);
        Vec3Mad(velocity, Cover_FacesRight(ps) ? -50.0 : 50.0, right, velocity);
    }
}

// jb_mp_s: 0x10201C50
static void Cover_CalcCornerTransMove(const playerState_t *ps, float frametime, float *velocity) // my name
{
    const CoverState &cs = ps->coverState;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    if (info->posLerpStartTime > cs.modeStartTime)
        info->posLerpStartTime = cs.modeStartTime;
    const int32_t startTime = info->posLerpStartTime;
    const int32_t duration = bgv.cover_corner_trans_duration.integer;
    const int32_t prevTime = ps->commandTime - Cover_Milliseconds(frametime);
    if (ps->commandTime < startTime || prevTime >= duration + startTime)
        return;

    float target[3];
    Cover_GetStandPos(ps, target);
    const double scale =
        (double)Cover_GetLerpStep(ps->commandTime, duration, prevTime, cs.modeStartTime) / frametime;
    float delta[3];
    Vec3Sub(target, ps->origin, delta);
    for (int32_t i = 0; i < 3; ++i)
        velocity[i] = (float)(delta[i] * scale);

    // Pushed away from the corner while near it
    float dir[3];
    float strength = 120.0f;
    if ((cs.flags & COVER_CORNER_THIN_WALL) != 0 || Vec3Dot(cs.surfaceNormal, info->lastSurfaceNormal) <= -1.0f)
    {
        float side = bgv.cover_offset_side_corner_trans.value;
        if (Cover_FacesRight(ps) != ((cs.flags & COVER_CORNER_OPEN) != 0))
            side = -side;
        strength = (float)(side * 30.0);
        Cover_WallRight(cs.surfaceNormal, dir);
    }
    else
    {
        Vec3Add(cs.surfaceNormal, info->lastSurfaceNormal, dir);
        Vec3Normalize(dir);
    }
    Vec3Sub(ps->origin, cs.cornerPos, delta);
    const float dist = Vec3Length(delta);
    const float nearness = (float)((30.0 - dist) / 30.0);
    if (dist > 0.0f && nearness > 0.0f)
    {
        float push = nearness * strength;
        if ((cs.flags & COVER_CORNER_CONCAVE) != 0)
            push = -push;
        Vec3Mad(velocity, push, dir, velocity);
    }
}

// jb_mp_s: 0x102043B0
static void Cover_CalcDashMove(playerState_t *ps, float frametime, float *velocity) // my name
{
    CoverState &cs = ps->coverState;
    const bool coplanar = (cs.flags & COVER_COPLANAR_DASH) != 0;
    float speed = Cover_UnpackDashSpeed(ps);
    float dir[3];
    Cover_GetDashDir(ps, dir);
    float maxSpeed = bgv.cover_dash_max_speed.value;
    float accel = bgv.cover_dash_accel.value;
    if (coplanar)
    {
        accel = bgv.cover_dash_accel_coplaner.value;
        if ((cs.layerFlags & COVER_LAYER_SHORT_DASH) != 0)
            maxSpeed = bgv.cover_dash_max_speed_coplaner_short.value;
        else if ((cs.layerFlags & COVER_LAYER_LONG_DASH) != 0)
            maxSpeed = bgv.cover_dash_max_speed_coplaner_long.value;
        else
            maxSpeed = bgv.cover_dash_max_speed_coplaner.value;
    }
    else if ((cs.cover_ex_flags & COVER_EX_RUNS_INTO_WALL) != 0)
    {
        maxSpeed = maxSpeed * 0.5f;
    }
    if ((cs.flags & COVER_MODE_DASH_STOP) != 0)
        speed = (float)(speed - (double)bgv.cover_dash_decel.value * frametime);
    else
        speed = (float)((double)accel * frametime + speed);
    if (speed > maxSpeed)
        speed = maxSpeed;
    else if (speed < 0.0f)
        speed = 0.0f;
    cs.dashSpeed = (int32_t)(speed / 500.0 * 65535.0);
    Vec3Scale(dir, speed, velocity);

    if ((cs.cover_ex_flags & COVER_EX_DASH_BLOCKED) != 0)
    {
        float avoidSpeed = bgv.cover_dash_avoid_speed_initial.value;
        if ((cs.cover_ex_flags & COVER_EX_RUNS_INTO_WALL) != 0)
            avoidSpeed = 10.0f;
        else if (cs.pushAheadTimeLast - cs.modeStartTime >= 50)
            avoidSpeed = bgv.cover_dash_avoid_speed.value;
        // More, the more straight the dash goes against it
        const float straight = ClampFloat(
            (float)(std::fabs(Vec3Dot(Cover_GetBGInfo(ps)->dashBlockNormal, dir)) / 0.5), 0.0f, 1.0f);
        const float amount = straight * avoidSpeed;
        float side[3];
        Cover_WallSide(dir, false, side);
        Vec3Mad(velocity, (cs.cover_ex_flags & COVER_EX_DASH_BLOCKED_RIGHT) != 0 ? amount : -amount, side, velocity);
    }

    if (coplanar)
    {
        // Not past the target
        float target[3];
        Cover_GetDashPos(ps, target);
        float next[3];
        Vec3Mad(ps->origin, frametime, velocity, next);
        float left[3];
        Vec3Sub(target, next, left);
        if (Vec3Dot(velocity, left) < 0.0f)
        {
            Vec3Sub(target, ps->origin, velocity);
            Vec3Scale(velocity, (float)(1.0 / frametime), velocity);
        }
    }
}

// Where the player stands while aiming around the corner: from in front of it over a point beside it to the end of
// the next wall. jb_mp_s: 0x10204900
static void Cover_GetAroundCornerPos(const playerState_t *ps, float *pos) // my name
{
    const CoverState &cs = ps->coverState;
    const float sideOffset = Cover_GetAimSideOffset(ps);
    const float surfaceOffset = bgv.cover_surface_offset.value;
    float first[3];
    Cover_GetCornerStandPos(ps, sideOffset, first);
    const float angle = Cover_GetAngleAroundWall(ps, cs.modelYaw);
    if (angle <= 0.0f)
    {
        Vec3Copy(first, pos);
        return;
    }

    const bool right = Cover_FacesRight(ps);
    float outward[3];
    Vec3Add(cs.surfaceNormal, cs.nextSurfaceNormal, outward);
    Vec3Normalize(outward);
    float nextSide[3];
    Cover_WallSide(cs.nextSurfaceNormal, right, nextSide);
    float back[3];
    Cover_WallSide(outward, !right, back);
    const float drawDelta = surfaceOffset - bgv.cover_surface_offset_draw.value;

    float middle[3];
    Vec3Mad(cs.cornerPos, cs.nextSurfaceWidth, nextSide, middle);
    Vec3Mad(middle, bgv.cover_around_corner_midway_offset.value, outward, middle);
    Vec3Mad(middle, sideOffset, back, middle);
    Vec3Mad(middle, (float)(drawDelta * 0.5), cs.surfaceNormal, middle);

    float last[3];
    Vec3Mad(cs.cornerPos, (float)((double)cs.nextSurfaceWidth - bgv.cover_offset_side_aim_next.value), nextSide, last);
    Vec3Mad(last, surfaceOffset, cs.nextSurfaceNormal, last);
    Vec3Mad(last, drawDelta, cs.surfaceNormal, last);

    const float frac = (float)(angle / 90.0);
    if (frac >= 0.5f)
        Vec3Lerp(middle, last, (float)((frac - 0.5) * 2.0), pos);
    else
        Vec3Lerp(first, middle, (float)(frac * 2.0), pos);
}

// The velocity that the mode adds to that of the player. jb_mp_s: 0x10205460
static void Cover_CalcPushVelocity(playerState_t *ps, float frametime, float *velocity) // my name
{
    const CoverState &cs = ps->coverState;
    Vec3Clear(velocity);
    if (frametime == 0.0f)
        return;
    float target[3];
    if ((cs.flags & (COVER_MODE_MOVE | COVER_MODE_MOVE_AIM)) != 0)
    {
        Cover_PullToWall(ps, frametime, velocity);
    }
    else if ((cs.flags & (COVER_MODE_ENTER_COVER | COVER_MODE_DASH_FINISH)) != 0)
    {
        if (Cover_IsEnteringCoverIntoPeek(ps))
            Cover_GetCornerStandPos(ps, bgv.cover_offset_side_peek.value, target);
        else
            Cover_GetStandPos(ps, target);
        target[2] = ps->origin[2];
        if ((cs.flags & COVER_MODE_ENTER_COVER) != 0)
        {
            Cover_LerpPos(ps, Cover_GetEnterCoverDuration(ps), frametime, target, velocity);
            return;
        }
        const int32_t left =
            cs.modeStartTime + Cover_Milliseconds(bgv.cover_dash_finish_duration.value) - ps->commandTime;
        Vec3Sub(target, ps->origin, velocity);
        if (left > 0)
            Vec3Scale(velocity, (float)(1.0 / (float)(left * 0.001000000047497451)), velocity);
    }
    else if ((cs.flags & COVER_MODE_EXIT_COVER) != 0)
    {
        if ((cs.prevMode & COVER_MODE_DASH) != 0 || (cs.cover_ex_flags & 0x20000) != 0 ||
            (cs.prevMode & COVER_MODE_PEEK) == 0 || (cs.layerFlags & COVER_LAYER_EXIT_BACK) == 0)
            return;
        // Steps out from behind the corner
        const bool right = Cover_FacesRight(ps);
        float side[3];
        Cover_WallSide(cs.surfaceNormal, false, side);
        const float left = (float)((float)(Cover_GetBGInfo(ps)->posLerpStartTime - ps->commandTime + 100) / 100.0);
        const float dist = (float)(((right ? -200.0 : 200.0) - bgv.cover_surface_offset.value) * left);
        Vec3Mad(ps->origin, dist, side, target);
        Cover_LerpPos(ps, 100, frametime, target, velocity);
    }
    else if ((cs.flags & COVER_MODE_PEEK) != 0)
    {
        Cover_GetCornerStandPos(ps, bgv.cover_offset_side_peek.value, target);
        Cover_LerpPos(ps, Cover_Milliseconds(bgv.cover_pos_lerp_duration_peek.value), frametime, target, velocity);
    }
    else if ((cs.flags & COVER_MODE_AIM) != 0)
    {
        Cover_GetCornerStandPos(ps,
            Cover_IsBlindFiring(ps) ? bgv.cover_offset_side_peek.value : Cover_GetAimSideOffset(ps), target);
        Cover_LerpPos(ps, Cover_Milliseconds(bgv.cover_pos_lerp_duration_aim.value), frametime, target, velocity);
    }
    else if ((cs.flags & COVER_MODE_CORNER_TRANS) != 0)
    {
        Cover_CalcCornerTransMove(ps, frametime, velocity);
    }
    else if ((cs.flags & (COVER_MODE_DASH | COVER_MODE_DASH_STOP)) != 0)
    {
        Cover_CalcDashMove(ps, frametime, velocity);
    }
    else if ((cs.flags & COVER_MODE_AIM_AROUND_CORNER) != 0)
    {
        Cover_GetAroundCornerPos(ps, target);
        Vec3Sub(target, ps->origin, velocity);
        Vec3Scale(velocity, (float)(1.0 / frametime), velocity);
    }
}

// jb_mp_s: 0x101E1980
void Cover_Move(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    const CoverState &cs = ps->coverState;
    const coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    const int8_t oldForwardmove = pm->cmd.forwardmove;
    const int8_t oldRightmove = pm->cmd.rightmove;
    pm->cmd.forwardmove = info->cmdForward;
    pm->cmd.rightmove = info->cmdRight;

    PM_Friction(ps, pml);
    const usercmd_t cmd = pm->cmd;
    float coverScale = bgv.cover_movement_scale_old.value;
    if (bgv.cover_new_locomotion.enabled)
    {
        const bool ducking = Cover_IsDucking(ps);
        if ((cs.flags & COVER_MODE_MOVE_AIM) != 0)
            coverScale = ducking ? bgv.cover_movement_scale_aim_crch.value : bgv.cover_movement_scale_aim_stnd.value;
        else if ((cs.flags & COVER_MODE_MOVE) != 0)
            coverScale = ducking ? bgv.cover_movement_scale_crch.value : bgv.cover_movement_scale_stnd.value;
    }
    const float scale = (float)((double)PM_DamageScale_Walk(ps->damageTimer) *
        ((double)PM_CmdScale_Walk(pm, &cmd, true) * coverScale));
    PM_DropDamageTimer(ps, pml);
    float wishdir[3];
    const float wishspeed =
        (float)((double)PM_GetFlatWishDir(pml, cmd.forwardmove, cmd.rightmove, wishdir) * scale);
    PM_ProjectVelocity(wishdir, pml->groundTrace.normal, wishdir);
    PM_Accelerate(ps, pml, wishdir, wishspeed, PM_GetGroundAcceleration(ps, pml));
    if ((pml->groundTrace.surfaceFlags & SURF_SLICK) != 0)
        ps->velocity[2] = (float)(ps->velocity[2] - (double)(float)ps->gravity * pml->frametime);

    const bool dashing = (cs.flags & COVER_DASH_MODES) != 0;
    PM_ProjectVelocity(ps->velocity, pml->groundTrace.normal, ps->velocity);
    float push[3];
    Cover_CalcPushVelocity(ps, pml->frametime, push);
    Vec3Add(ps->velocity, push, ps->velocity);
    float before[3];
    Vec3Copy(ps->velocity, before);
    if (ps->velocity[0] != 0.0f || ps->velocity[1] != 0.0f)
        PM_StepSlideMove(pm, pml, dashing);
    PM_SetMovementDir(pm, pml);

    // The push only counts for this frame
    if (Vec3Length(push) > 0.0f)
    {
        const auto unchanged = [&](int32_t i) { return std::fabs(ps->velocity[i] - before[i]) < 0.00100000005f; };
        if (unchanged(0) && unchanged(1) && unchanged(2))
            Vec3Sub(ps->velocity, push, ps->velocity);
        else if ((cs.flags & COVER_MODE_MOVE) == 0)
            Vec3Clear(ps->velocity);
    }
    pm->cmd.forwardmove = oldForwardmove;
    pm->cmd.rightmove = oldRightmove;
}

// Puts the player on the ground if it is at most 24 units away. jb_mp_s: 0x101FE260
static void Cover_SnapToGround(pmove_t *pm) // my name
{
    playerState_t *const ps = pm->ps;
    const float start[3] = { ps->origin[0], ps->origin[1], ps->origin[2] + 24.0f };
    const float end[3] = { ps->origin[0], ps->origin[1], ps->origin[2] - 24.0f };
    trace_t trace;
    PM_playerTrace(pm, &trace, start, pm->mins, pm->maxs, end, ps->clientNum, MASK_COVER_MOVE);
    if (trace.fraction != 0.0f && !trace.allsolid && !trace.startsolid)
        ps->origin[2] = (float)(start[2] - trace.fraction * 48.0);
}

// jb_mp_s: 0x101FF5C0
static void Cover_LostGround(pmove_t *pm) // my name
{
    playerState_t *const ps = pm->ps;
    if ((ps->coverState.flags & COVER_MODE_DASH) != 0)
        Cover_EnterModeExitCover(ps, true, false);
    const uint32_t flags = ps->coverState.flags;
    if (flags && (flags & (COVER_DASH_MODES | COVER_MODE_EXIT_COVER)) == 0)
        Cover_SnapToGround(pm);
}

// ---- input ----

// Moves the player away from an edge if the wall is gone, or out of cover. The name is a guess. jb_mp_s: 0x102008D0
static void Cover_CheckOvershotCover(playerState_t *ps)
{
    CoverState &cs = ps->coverState;
    if (!Cover_ScanIsCurrent(ps) || (cs.flags & 0x7818) != 0 || !Cover_WallScanIsCurrent(ps) ||
        (cs.cover_ex_flags & COVER_EX_WALL) != 0)
        return;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    info->cmdRight = 0;
    const bool ahead = Cover_IsNearingEdge(ps);
    const bool behind = Cover_IsNearingEdgeBehind(ps);
    const int8_t speed = Cover_FacesRight(ps) ? 10 : -10;
    if (behind && !ahead)
        info->cmdRight = speed;
    else if (ahead && !behind)
        info->cmdRight = -speed;
    else
        cs.cover_ex_flags |= COVER_EX_MUST_EXIT;
}

// The rotation around the up axis and what the view adds to it, from the forward and right vector of a pml_t.
static void Cover_AxisToQuat(const float *forward, const float *right, float *quat)
{
    const float axis[3][3] = { { forward[0], forward[1], forward[2] }, { -right[0], -right[1], -right[2] },
        { 0.0f, 0.0f, 1.0f } };
    anim_math::AxisToQuat(axis, quat);
}

static int8_t Cover_ClampMove(float move)
{
    const int32_t value = (int32_t)move;
    return (int8_t)(value < -128 ? -128 : (value > 127 ? 127 : value));
}

// Turns the movement of the player into one relative to the wall, and the axis of the movement too.
// jb_mp_s: 0x1020D6D0
static void Cover_CalcRelativeMove(pmove_t *pm, pml_t *pml) // my name
{
    playerState_t *const ps = pm->ps;
    const CoverState &cs = ps->coverState;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    const bool ignores = (cs.flags & COVER_MODE_DASH_FINISH) != 0;
    info->moveForward = ignores ? 0 : pm->cmd.forwardmove;
    info->moveRight = ignores ? 0 : pm->cmd.rightmove;

    const int32_t localClientNum = bgs->getLocalClientNum ? bgs->getLocalClientNum(pm) : -1;
    const BGCameraHooks &cameraHooks = BG_CameraHooks(localClientNum);
    const bool customCamera = cameraHooks.isActive && cameraHooks.isActive(ps, localClientNum);
    float viewForward[3];
    float viewRight[3];
    if (customCamera && cameraHooks.calculateView)
    {
        float camOrigin[3];
        float camAngles[3];
        cameraHooks.calculateView(ps, localClientNum, camOrigin, camAngles);
        AngleVectors(camAngles, viewForward, viewRight, nullptr);
    }
    else
    {
        Vec3Copy(pml->forward, viewForward);
        Vec3Copy(pml->right, viewRight);
    }
    Vec3Scale(cs.surfaceNormal, -1.0f, pml->forward);
    const float up[3] = { 0.0f, 0.0f, 1.0f };
    Vec3Cross(pml->forward, up, pml->right);

    if ((customCamera || (cs.flags & COVER_MODE_MOVE_AIM) != 0) && (info->moveForward || info->moveRight))
    {
        // Between "relative to the view" and "relative to the wall"
        float viewQuat[4];
        float wallQuat[4];
        float quat[4];
        Cover_AxisToQuat(viewForward, viewRight, viewQuat);
        Cover_AxisToQuat(pml->forward, pml->right, wallQuat);
        QuatSlerp(wallQuat, viewQuat, bgv.cover_view_rel_input_scale.value, quat);
        const double scale = 2.0 /
            (float)((double)quat[1] * quat[1] + (double)quat[0] * quat[0] + (double)quat[2] * quat[2] +
                (double)quat[3] * quat[3]);
        const float xx = (float)(quat[0] * (double)quat[0] * scale);
        const float yy = (float)(quat[1] * (double)quat[1] * scale);
        const float zz = (float)(quat[2] * (double)quat[2] * scale);
        const float xy = (float)(quat[1] * (quat[0] * scale));
        const float zw = (float)(quat[2] * scale * quat[3]);
        const float move = (float)info->moveForward;
        const float left = -(float)info->moveRight;
        const float x = (float)(((double)xy - zw) * left + move * (1.0 - ((double)zz + yy)));
        const float y = (float)(((double)zw + xy) * move + (1.0 - ((double)zz + xx)) * left);
        info->moveForward = Cover_ClampMove((float)((double)x * pml->forward[0] + (double)y * pml->forward[1]));
        info->moveRight = Cover_ClampMove((float)((double)pml->right[1] * y + (double)pml->right[0] * x));
    }
    info->cmdForward = info->moveForward;
    info->cmdRight = info->moveRight;
    info->unknown_03 = pm->cmd.unknown_1D;
}

// Sorts the stick into directions. jb_mp_s: 0x10201950
static void Cover_CalcPushDir(playerState_t *ps)
{
    CoverState &cs = ps->coverState;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    info->pushFlags = 0;
    if ((cs.flags & COVER_MODE_DASH_FINISH) != 0)
    {
        cs.cover_ex_flags &= ~COVER_EX_PUSHED_IN;
        return;
    }
    // The DLL compares the squares with the plain dvar
    const float minLength = (float)bgv.cover_push_vec_len_min.integer;
    const float forward = info->moveForward;
    const float right = info->moveRight;
    const bool dashing = (cs.flags & COVER_MODE_DASH) != 0;
    if (dashing && (float)(info->unknown_03 * info->unknown_03) > minLength)
        info->pushFlags = COVER_PUSH_DASH;
    if (forward * forward + right * right <= minLength)
    {
        cs.cover_ex_flags &= ~COVER_EX_PUSHED_IN;
        return;
    }

    const float yaw = (float)(FloatAtan2(right, forward) * 180.0 / 3.141592741012573);
    const float fromForward = std::fabs(AngleNormalize180(yaw));
    const float maxForward = (cs.flags & COVER_MODE_AIM_LOW_COVER) != 0 ? bgv.cover_push_angle_tol_max_fwd_aim.value
                                                                        : bgv.cover_push_angle_tol_max_fwd.value;
    if (maxForward <= fromForward)
    {
        cs.cover_ex_flags &= ~COVER_EX_PUSHED_IN;
        info->pushFlags |= COVER_PUSH_BACK;
    }
    else if ((cs.cover_ex_flags & COVER_EX_PUSHED_IN) == 0 || dashing)
    {
        info->pushFlags |= COVER_PUSH_FORWARD;
    }
    const float fromRight = std::fabs(AngleNormalize180(yaw - 90.0));
    const float maxSide =
        (cs.flags & (COVER_MODE_MOVE_AIM | COVER_MODE_AIM | COVER_MODE_AIM_AROUND_CORNER)) != 0
        ? bgv.cover_push_angle_tol_max_side_aim.value
        : bgv.cover_push_angle_tol_max_side.value;
    if (maxSide > fromRight)
        info->pushFlags |= COVER_PUSH_RIGHT;
    else if (fromRight > 180.0 - maxSide)
        info->pushFlags |= COVER_PUSH_LEFT;
}

// ---- entering and leaving ----

// jb_mp_s: 0x101FD3D0
static void Cover_Enter(pmove_t *pm, const pml_t *pml) // my name
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if (IsInCover(ps) || !bgv.pm_allowCover.enabled)
        return;
    float back[3];
    Vec3Scale(pml->forward, -1.0f, back);
    if ((cs.cover_ex_flags & (COVER_EX_DASH_IN | COVER_EX_NO_EXIT)) == 0 &&
        Cover_PushesToward(back, 0, pml->forward, pm, 0.5f))
        return;

    cs.flags = COVER_IN_COVER;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    if ((ps->pm_flags & PMF_DUCKED) != 0)
        info->flags &= ~1u;
    else
        info->flags |= 1;
    info->towardSurfaceYaw = Cover_GetTowardSurfaceYaw(ps);
    cs.cover_ex_flags |= COVER_EX_PUSHED_IN;
    Cover_UpdateFacing(ps, COVER_FACES_RIGHT, true);
    if ((cs.cover_ex_flags & COVER_EX_DASH_IN) != 0)
    {
        Cover_EnterModeDash(ps);
    }
    else
    {
        Cover_EnterModeEnterCover(pm);
        Cover_UpdateSurfaceInfo(pm);
        Cover_DuckForWall(ps);
    }
    Cover_InitAnimData(ps);

    info->reloadAnimFrac = 0.0f;
    if (!BG_IsReloading(ps->weaponstate))
        PM_ResetWeaponState(ps);
    else if (ps->torsoAnimDuration)
        info->reloadAnimFrac =
            ClampFloat((float)(1.0 - (float)((double)ps->torsoTimer / ps->torsoAnimDuration)), 0.0f, 1.0f);
}

// Ends cover at once. jb_mp_s: 0x101FD150
void Cover_ExitDead(playerState_t *ps, int32_t localClientNum, uint32_t buttons)
{
    CoverState &cs = ps->coverState;
    if (!IsInCover(ps))
        return;
    // 0x2000000: nothing that sets this button was found
    BG_AddEvent(ps, (buttons & 0x2000000) != 0 ? EV_STANCE_FORCE_CROUCH : EV_STANCE_FORCE_STAND, 0);
    Cover_ExitAnimData(ps);
    std::memset((void *)Cover_GetBGInfo(ps), 0, offsetof(coverBGInfo_t, unknown_D4));
    cs.modeStartTime = ps->commandTime;
    cs.flags = 0;
    if ((cs.cover_ex_flags & 0x20000) != 0)
        cs.cover_ex_flags |= COVER_EX_BUTTON_HELD;
    cs.cover_ex_flags &= COVER_EX_LEFT_AIMING | COVER_EX_BUTTON_HELD;
    if (DObj_s *const obj = bgs->getDObj(ps->clientNum, localClientNum))
        DObjFreePlayer(obj);

    if (BG_IsReloading(ps->weaponstate))
    {
        // The normal animation goes on where that of cover was
        XAnimTree_s *const tree = BG_ClientInfo(ps)->pXAnimTree;
        if (tree && (ps->torsoAnim & ~0x200) != 0)
        {
            float frac = 0.0f; // jb_mp_s: 0x10213B60
            if (ps->torsoAnimDuration)
                frac = ClampFloat((float)(1.0 - (float)((double)ps->torsoTimer / ps->torsoAnimDuration)), 0.0f, 1.0f);
            XAnimSetTime(tree, ps->torsoAnim & ~0x200, frac >= 1.0f ? 0.99900001f : frac);
            ps->weaponTime = ps->torsoTimer;
        }
    }
    else if ((ps->weapFlags & PWF_USING_OFFHAND) == 0)
    {
        PM_ResetWeaponState(ps);
    }

    // A dash ends in a run
    const float speed = Cover_UnpackDashSpeed(ps);
    float forward[2];
    YawVector(ps->viewangles[YAW], forward);
    ps->velocity[0] = ps->oldVelocity[0] = forward[0] * speed;
    ps->velocity[1] = ps->oldVelocity[1] = forward[1] * speed;
    ps->velocity[2] = 0.0f;
}

void Cover_ExitForTraversal(playerState_t *ps, int32_t localClientNum, uint32_t buttons)
{
    Cover_EnterModeExitCover(ps, false, false);
    Cover_ExitDead(ps, localClientNum, buttons);
}

// jb_mp_s: 0x101FD610
static void Cover_CheckExitButtons(pmove_t *pm, const pml_t *pml, bool usesScope) // my name
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const uint32_t buttons = pm->cmd.buttons;
    if (bgv.cover_hold_button_to_use.enabled ? (buttons & BUTTON_COVER) == 0
                                             : !bgv.cover_stick_exit.enabled && Cover_Pressed(pm, BUTTON_COVER))
        Cover_EnterModeExitCover(ps, false, false);

    if (!bgv.cover_stick_exit.enabled)
    {
        if (usesScope)
            return;
        if ((buttons & BUTTON_COVER_EXIT) != 0)
            Cover_EnterModeExitCover(ps, false, false);
        else if ((buttons & BUTTON_COVER_EXIT_ALT) != 0)
            Cover_EnterModeExitCover(ps, false, true);
        return;
    }

    float away[3];
    if (bgv.cover_view_rel_input_scale.value <= 0.0f)
        Vec3Scale(pml->forward, -1.0f, away);
    else
        Vec3Copy(cs.surfaceNormal, away);
    if ((cs.flags & (COVER_MODE_DASH | COVER_MODE_DASH_FINISH | COVER_MODE_DASH_RECOVER)) != 0)
        return;
    int32_t delay = 0;
    if ((cs.cover_ex_flags & COVER_EX_EXIT_DELAY) != 0)
    {
        delay = cs.unknown_2C + Cover_Milliseconds(pml->frametime);
        if (delay > Cover_Milliseconds(bgv.cover_stick_exit_duration_min.value))
            cs.cover_ex_flags &= ~COVER_EX_EXIT_DELAY;
    }
    cs.unknown_2C = delay;
    if (!pm->cmd.forwardmove && !pm->cmd.rightmove)
        cs.cover_ex_flags &= ~COVER_EX_EXIT_DELAY;
    if (usesScope)
        return;
    if ((Cover_PushesToward(away, bgv.cover_stick_exit_vec_len_min.integer, pml->forward, pm,
             bgv.cover_stick_exit_cos_min.value) &&
            (cs.cover_ex_flags & COVER_EX_EXIT_DELAY) == 0) ||
        (buttons & BUTTON_COVER_EXIT) != 0)
        Cover_EnterModeExitCover(ps, false, false);
    if ((buttons & BUTTON_COVER_EXIT_ALT) != 0)
        Cover_EnterModeExitCover(ps, false, true);
}

// jb_mp_s: 0x101FD610
static void Cover_CheckButtons(pmove_t *pm, const pml_t *pml) // my name
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const uint32_t buttons = pm->cmd.buttons;
    const bool usesScope = BG_UsingSniperScope(ps);
    const bool pushesDash = (Cover_GetBGInfo(ps)->pushFlags & COVER_PUSH_DASH) != 0;
    const bool dash = (buttons & BUTTON_COVER_DASH) != 0;
    const bool oldDash = (pm->oldcmd.buttons & BUTTON_COVER_DASH) != 0;
    if (!dash && !oldDash && !pushesDash)
        cs.cover_ex_flags &= ~COVER_EX_RUNS_INTO_WALL;

    if (IsInCover(ps) && (cs.flags & (COVER_MODE_ENTER_COVER | COVER_MODE_EXIT_COVER)) == 0)
    {
        if ((cs.cover_ex_flags & COVER_EX_EXIT_NOW) != 0)
            Cover_EnterModeExitCover(ps, true, false);
        else if ((cs.cover_ex_flags & COVER_EX_MUST_EXIT) != 0)
            Cover_EnterModeExitCover(ps, false, false);
        if ((cs.cover_ex_flags & COVER_EX_FORCED) == 0 && (ps->pm_flags & PMF_FROZEN) == 0)
            Cover_CheckExitButtons(pm, pml, usesScope);
    }

    if (!dash && oldDash && !pushesDash)
        cs.exitCoverByDashHoldTime = 0;
    if (ps->groundEntityNum == ENTITYNUM_NONE || BG_UsingSniperScope(ps) ||
        cs.exitCoverByDashHoldTime >= ps->commandTime ||
        (buttons & (BUTTON_COVER_EXIT | BUTTON_COVER_EXIT_ALT)) != 0)
        return;
    const bool cover = (buttons & BUTTON_COVER) != 0;
    if (!cover)
        cs.cover_ex_flags &= ~COVER_EX_BUTTON_HELD;
    if ((cs.cover_ex_flags & COVER_EX_IN_REACH) != 0)
    {
        if ((cover && (cs.cover_ex_flags & COVER_EX_BUTTON_HELD) == 0) || (cs.cover_ex_flags & COVER_EX_FORCED) != 0)
            Cover_Enter(pm, pml);
        return;
    }
    if (!bgv.cover_dash_enabled.enabled)
    {
        ps->weapFlags &= ~0x4000u;
        return;
    }
    if (!Cover_CanDoDash(ps) || oldDash ||
        (cs.cover_ex_flags & (COVER_EX_RUNS_INTO_WALL | COVER_EX_UNKNOWN_4000000 | COVER_EX_BUTTON_HELD)) != 0)
        return;
    if ((bgv.cover_dash_into_cover_pre_scan.enabled ? dash : cover) || (cs.cover_ex_flags & COVER_EX_NO_EXIT) != 0)
    {
        cs.cover_ex_flags |= COVER_EX_DASH_IN;
        Cover_Enter(pm, pml);
    }
}

// ---- once a frame ----

// jb_mp_s: 0x101FEDA0
static void Cover_UpdateADSFrac(playerState_t *ps)
{
    CoverState &cs = ps->coverState;
    int32_t elapsed = ps->commandTime - cs.adsFracTime;
    if (elapsed < 0)
        elapsed = 0;
    cs.adsFracTime = ps->commandTime;
    const float step = (float)(elapsed * 0.001000000047497451 / 0.2000000029802322);
    cs.adsFrac = ClampFloat(Cover_CanADS(ps) ? step + cs.adsFrac : cs.adsFrac - step, 0.0f, 1.0f);
}

// jb_mp_s: 0x101FDF50
static void Cover_SetLayerFlags(playerState_t *ps)
{
    uint32_t &flags = ps->coverState.layerFlags;
    const int32_t state = ps->weaponstate;
    flags &= ~(COVER_LAYER_RELOADING | COVER_LAYER_RELOAD_START | COVER_LAYER_RELOAD_END | COVER_LAYER_RAISING |
        COVER_LAYER_DROPPING | COVER_LAYER_OFFHAND | COVER_LAYER_OFFHAND_START);
    if (Cover_IsWeaponAtWall(ps))
    {
        if (state == WEAPON_RELOADING)
            flags |= COVER_LAYER_RELOADING;
        else if (state == WEAPON_RELOAD_START)
            flags |= COVER_LAYER_RELOAD_START;
        else if (state == WEAPON_RELOAD_END)
            flags |= COVER_LAYER_RELOAD_END;
    }
    if (state == WEAPON_RAISING || state == WEAPON_RAISING_ALTSWITCH || state == WEAPON_RAISING_SILENCER_ON ||
        state == WEAPON_RAISING_SILENCER_OFF)
        flags |= COVER_LAYER_RAISING;
    else if (state == WEAPON_DROPPING || state == WEAPON_DROPPING_QUICK)
        flags |= COVER_LAYER_DROPPING;
    if ((ps->weapFlags & PWF_USING_OFFHAND) != 0)
    {
        flags |= COVER_LAYER_OFFHAND;
        if (state == WEAPON_OFFHAND_START)
            flags |= COVER_LAYER_OFFHAND_START;
    }
}

static void Cover_UpdateMode(pmove_t *pm, float frametime) // my name
{
    playerState_t *const ps = pm->ps;
    const uint32_t flags = ps->coverState.flags;
    if ((ps->coverState.layerFlags & COVER_LAYER_UNKNOWN_800) != 0)
        return;
    if ((flags & COVER_MODE_MOVE) != 0)
        Cover_UpdateModeMove(pm, frametime);
    else if ((flags & COVER_MODE_MOVE_AIM) != 0)
    {
        if (!BG_UsingSniperScope(ps))
            ps->pm_flags |= PMF_SIGHT_AIMING;
        Cover_UpdateModeMoveAim(pm, frametime);
    }
    else if ((flags & COVER_MODE_PEEK) != 0)
        Cover_UpdateModePeek(pm);
    else if ((flags & COVER_MODE_AIM) != 0)
        Cover_UpdateModeAim(ps);
    else if ((flags & COVER_MODE_AIM_AROUND_CORNER) != 0)
        Cover_UpdateModeAimAroundCorner(ps);
    else if ((flags & COVER_MODE_AIM_LOW_COVER) != 0)
        Cover_UpdateModeAimLowCover(pm, frametime);
    else if ((flags & COVER_MODE_CORNER_TRANS) != 0)
        Cover_UpdateModeCornerTrans(ps);
    else if ((flags & COVER_MODE_DASH) != 0)
        Cover_UpdateModeDash(pm, frametime);
    else if ((flags & (COVER_MODE_DASH_FINISH | COVER_MODE_DASH_RECOVER)) != 0)
        Cover_UpdateModeDashEnd(ps);
}

// jb_mp_s: 0x1020DC30
void Cover_Check(pmove_t *pm, pml_t *pml, bool replay)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if (bgv.cover_disable.enabled)
    {
        cs.cover_ex_flags &= ~(COVER_EX_IN_REACH | COVER_EX_CAN_DASH);
        return;
    }
    // SUQOS: DEVIATION - Client mod: pm_allowCover 0 ends cover
    if (!bgv.pm_allowCover.enabled && IsInCover(ps) && (cs.flags & COVER_MODE_EXIT_COVER) == 0)
        Cover_EnterModeExitCover(ps, true, false);
    if (!replay || IsInCover(ps))
        Cover_UpdateSurfaceInfo(pm);
    Cover_CheckButtons(pm, pml);
    Cover_UpdateADSFrac(ps);
    if (!IsInCover(ps))
    {
        Cover_UpdateModelYaw(ps, pml->frametime);
        cs.cover_ex_flags &= ~(COVER_EX_FORCED | COVER_EX_FORCED_ANY | COVER_EX_MUST_EXIT);
        Cover_ExitAnimData(ps);
        return;
    }

    Cover_CheckOvershotCover(ps);
    Cover_CalcRelativeMove(pm, pml);
    Cover_CalcPushDir(ps);
    if ((cs.flags & (COVER_MODE_DASH | COVER_MODE_MOVE_AIM)) != 0)
        cs.pushAheadTimeLast = ps->commandTime;
    Cover_CheckTransition(pm);
    if (!pml->walking)
        Cover_LostGround(pm);
    Cover_SetLayerFlags(ps);
    Cover_UpdateMode(pm, pml->frametime);
    Cover_UpdateModelYaw(ps, pml->frametime);
    cs.lastViewYaw = ps->viewangles[YAW];
    if ((cs.flags & COVER_MODE_EXIT_COVER) == 0 && (ps->pm_flags & PMF_SIGHT_AIMING) != 0)
        cs.cover_ex_flags &= ~COVER_EX_LEFT_AIMING;
}

} // namespace qos
