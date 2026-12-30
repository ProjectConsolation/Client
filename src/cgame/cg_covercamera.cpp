// The camera behind a player in cover. When the mode changes it glides from where it was to the new place, and in
// some cases it turns the view so that the crosshair stays on what the player aims at. The file name is mine.
// jb_mp_s: 0x1044D810 to 0x1044F600.

#include "cg_import.h"
#include "cg_local.h"
#include "cg_math.h"
#include "qcommon/cm_public.h"

#include <cmath>

namespace qos
{

using namespace bg_math;

static float CoverCameraTime()
{
    return (float)(cg.oldTime * 0.001000000047497451);
}

// Whether the glide has begun for at least 1 ms. The DLL does this in double: only then the view is turned at all.
static bool CoverTweenHasBegun(const coverCamera_t &camera)
{
    return (float)cg.oldTime * 0.001000000047497451 - camera.startTime >= 0.001000000047497451;
}

static bool IsCornerTransWithoutAim(uint32_t flags)
{
    return flags & COVER_MODE_CORNER_TRANS && (flags & 0x8000800) != 0x8000800;
}

// The view that has the target in the middle, after the part frac of the way. jb_mp_s: 0x1044D810
static void CG_GetTrackingAngles(const coverCamera_t &camera, float frac, float *angles)
{
    if (camera.hasTargetYaw)
    {
        Vec3Copy(cg.predictedPlayerState.viewangles, angles);
        angles[1] = (float)((double)AngleNormalize180(camera.targetYaw - camera.fromYaw) * frac + camera.fromYaw);
        return;
    }
    float dir[3];
    Vec3Sub(camera.target, cg.refdef.vieworg, dir);
    Vec3Normalize(dir);
    vectoangles(dir, angles);
    angles[0] = AngleNormalize180(angles[0]);
}

// Turns the view of the client. What the player turned it by in the meantime is added. jb_mp_s: 0x1044DD70
static void CG_TrackCoverTarget(coverCamera_t &camera, float frac)
{
    const playerState_t &ps = cg.predictedPlayerState;
    if (cg.time - cg.damageTime < 500)
    {
        camera.isTracking = false;
        return;
    }
    if (!camera.isTracking)
        return;

    float angles[3];
    CG_GetTrackingAngles(camera, frac, angles);
    float viewAngles[3];
    cgi.getViewAngles(viewAngles);
    if (CoverTweenHasBegun(camera))
    {
        for (int32_t i = 0; i < 3; ++i)
        {
            camera.playerTurn[i] =
                AngleNormalize180(viewAngles[i] + camera.playerTurn[i] - camera.lastViewAngles[i]);
            angles[i] = AngleNormalize180(camera.playerTurn[i] + angles[i]);
        }
    }
    const uint32_t flags = ps.coverState.flags;
    if ((!(flags & COVER_MODE_AIM) || cgi.isYawInCoverAimRange(&ps, angles[1]))
        && (!(flags & COVER_MODE_PEEK) || !cgi.looksAwayFromCover(&ps)))
    {
        for (int32_t i = 0; i < 3; ++i)
            viewAngles[i] = AngleNormalize180(angles[i] - ps.delta_angles[i]);
        cgi.setViewAngles(viewAngles);
    }
    Vec3Copy(viewAngles, camera.lastViewAngles);
}

// The direction of the view after a corner was turned. jb_mp_s: 0x1044D9E0
static bool CG_GetCornerTransYaw(float *yaw)
{
    const playerState_t &ps = cg.predictedPlayerState;
    const uint32_t flags = ps.coverState.flags;
    if (!IsCornerTransWithoutAim(flags))
        return false;
    float offset = 0.0f;
    if (!(flags & 0x4000000)) // an open corner
    {
        offset = flags & 0x1000000 ? cgv.cover_tween_yaw_offset_corner_trans_concave.value
                                   : cgv.cover_tween_yaw_offset_corner_trans.value;
        if (!(flags & 0x2))
            offset = -offset;
    }
    *yaw = cgi.getTowardCoverYaw(&ps) + offset;
    return true;
}

// Whether the view should stay on its target while the camera moves. jb_mp_s: 0x1044DA80
static bool CG_ShouldTrackCoverTarget()
{
    const playerState_t &ps = cg.predictedPlayerState;
    const uint32_t flags = ps.coverState.flags;
    const uint32_t last = cg.lastCoverFlags;
    if (!(flags & COVER_IN_COVER) || flags & 0xF000)
        return false;
    const bool concave = flags & 0x1000000;
    if ((flags & COVER_MODE_CORNER_TRANS && !(last & COVER_MODE_CORNER_TRANS) && concave)
        || (flags & COVER_MODE_PEEK && last & COVER_MODE_CORNER_TRANS && concave)
        || (flags & COVER_MODE_AIM && last & COVER_MODE_PEEK) || (flags & COVER_MODE_PEEK && last & COVER_MODE_AIM)
        || flags & COVER_MODE_AIM_LOW_COVER)
        return true;

    constexpr uint32_t aims = COVER_MODE_AIM | COVER_MODE_AIM_LOW_COVER;
    constexpr uint32_t otherAims = COVER_MODE_MOVE_AIM | COVER_MODE_AIM_AROUND_CORNER;
    if (!(last & COVER_IN_COVER) || (flags & aims && !(last & otherAims)) || (last & aims && !(flags & otherAims)))
    {
        const float wallAngle = cgv.cover_mode_move_aim_angle_max.value - 10.0f;
        if (flags & COVER_MODE_AIM || last & COVER_MODE_AIM)
        {
            if (cgi.isViewInCoverCornerRange(&ps, cgv.cover_aim_next_surf_angle_delta_max.value,
                    cgv.cover_aim_around_corner_angle_max.value - 20.0f, -wallAngle))
                return true;
        }
        else if (std::fabs(AngleNormalize180(cgi.getTowardCoverYaw(&ps) - ps.viewangles[1])) < wallAngle)
        {
            return true;
        }
    }
    // Stood up or got down while aiming
    return flags & (aims | otherAims)
        && (ps.pm_flags & PMF_DUCKED || flags & COVER_MUST_DUCK) != (cg.lastDucked != 0);
}

// What the player looks at. The place of the weapon in the refdef is still the view of the last frame. jb_mp_s: 0x1044E020
static bool CG_FindCoverTarget(const float *cameraPos, float *target)
{
    const playerState_t &ps = cg.predictedPlayerState;
    if (!(ps.coverState.flags & COVER_IN_COVER))
        return false;
    if (IsCornerTransWithoutAim(ps.coverState.flags))
        return true;
    const float dist = cgv.cover_view_track_tgt_dist_max.value;
    const float *const start = cg.refdef.viewModelOrigin;
    float end[3];
    Vec3Mad(start, dist, cg.refdef.viewModelAxis[0], end);
    trace_t trace{};
    if (!cgi.traceMousetrap || !cgi.traceMousetrap(&trace, start, end, 0x2806011))
        cgi.trace(&trace, start, vec3_origin, vec3_origin, end, ps.clientNum, 0x2806011);
    if (trace.hitType == TRACE_HITTYPE_NONE || trace.surfaceFlags & 0x800)
        return false;
    Vec3Mad(start, dist * trace.fraction, cg.refdef.viewModelAxis[0], target);
    float aimPos[3];
    if (cgi.getAimAssistTargetPos && cgi.getAimAssistTargetPos(0, aimPos))
        return false;
    float delta[3];
    Vec3Sub(target, cameraPos, delta);
    const float min = cgv.cover_view_track_tgt_dist_min.value;
    return min * min <= Vec3Dot(delta, delta);
}

struct CoverTween // seconds; my name
{
    float total;
    float rampUp;
    float rampDown;
    float delay;
};

// How the camera goes to the new mode. False: it does not glide. jb_mp_s: 0x1044E380
static bool CG_GetCoverTween(coverCamera_t &camera, CoverTween *tween)
{
    const playerState_t &ps = cg.predictedPlayerState;
    const uint32_t flags = ps.coverState.flags;
    const uint32_t last = cg.lastCoverFlags;
    const bool ducking = ps.pm_flags & PMF_DUCKED || flags & COVER_MUST_DUCK;
    constexpr uint32_t cornerAims = COVER_MODE_AIM | COVER_MODE_AIM_AROUND_CORNER;
    const auto goes = [&](uint32_t from, uint32_t to) { return last & from && flags & to; };
#define USE_TWEEN(name)                                                                                              \
    (tween->total = cgv.cover_tween_dur_total_##name.value, tween->rampUp = cgv.cover_tween_dur_rampup_##name.value, \
        tween->rampDown = cgv.cover_tween_dur_rampdown_##name.value, true)

    if (goes(COVER_MODE_CORNER_TRANS, COVER_MODE_MOVE))
        return false;
    if (goes(COVER_MODE_MOVE, COVER_MODE_PEEK))
        return USE_TWEEN(move_to_peek);
    if (goes(COVER_MODE_PEEK, COVER_MODE_MOVE))
        return USE_TWEEN(peek_to_move);
    if (goes(cornerAims, COVER_MODE_PEEK))
        return cgi.getAngleAroundCover(&ps, ps.viewangles[1]) > 0.0f ? USE_TWEEN(aac_to_peek)
                                                                     : USE_TWEEN(aim_to_peek);
    if (goes(COVER_MODE_PEEK, cornerAims))
        return USE_TWEEN(peek_to_aim);
    if (flags & COVER_MODE_ENTER_COVER && !(last & COVER_MODE_ENTER_COVER))
        return ducking ? USE_TWEEN(enter_cover_crch) : USE_TWEEN(enter_cover_stnd);
    if (flags & COVER_MODE_EXIT_COVER && !(last & COVER_MODE_EXIT_COVER))
    {
        ducking ? USE_TWEEN(exit_cover_crch) : USE_TWEEN(exit_cover_stnd);
        if (ps.coverState.cover_ex_flags & 0x4020000)
        {
            tween->delay = cgv.cover_tween_dur_delay_exit_cover_meleed.value;
            tween->total = 0.0f;
        }
        camera.isExiting = true;
        return true;
    }
    if (flags & COVER_MODE_CORNER_TRANS && !(last & COVER_MODE_CORNER_TRANS))
    {
        if (IsCornerTransWithoutAim(flags))
        {
            tween->delay = cgv.cover_tween_dur_delay_corner_trans.value;
            return USE_TWEEN(corner_trans);
        }
        USE_TWEEN(corner_trans_aim);
        tween->delay = cgv.cover_tween_dur_delay_corner_trans_aim.value;
        const float left = (float)(cgv.cover_corner_trans_duration.integer * 0.001000000047497451 - tween->delay);
        if (left > tween->total)
            tween->total = left;
        return true;
    }
    if (goes(COVER_MODE_AIM, COVER_MODE_MOVE_AIM) || goes(COVER_MODE_MOVE_AIM, COVER_MODE_AIM)
        || goes(COVER_MODE_AIM, COVER_MODE_AIM_AROUND_CORNER) || goes(COVER_MODE_AIM_AROUND_CORNER, COVER_MODE_AIM))
        return false;
    if (flags & COVER_MODE_DASH && !(last & COVER_MODE_DASH))
    {
        tween->delay = cgv.cover_tween_dur_delay_dash.value;
        camera.isTracking = false;
        return USE_TWEEN(dash);
    }
    if ((flags ^ last) & COVER_MODE_MASK || (!(flags & 0x10000000) && last & 0x10000000)) // the end of blind fire
        return USE_TWEEN(mode_chg);
    if (!(flags & COVER_MODE_MOVE_AIM) && (flags ^ last) & 0x4) // the side of the aim
        return USE_TWEEN(move_aim_facing);
    if ((ps.pm_flags & PMF_DUCKED) != cg.lastDucked)
        return USE_TWEEN(stance_chg);
    return false;
#undef USE_TWEEN
}

// jb_mp_s: 0x1044E380
static void CG_StartCoverTween(coverCamera_t &camera, const float *cameraPos)
{
    const playerState_t &ps = cg.predictedPlayerState;
    CoverTween tween = { camera.total, camera.rampUp, camera.rampDown, 0.0f };
    const bool starts = CG_GetCoverTween(camera, &tween);
    if (cg.bgs.time < 500) // SUQOS: the DLL subtracts 0x11A76540, which nothing sets
        tween.total = tween.rampUp = tween.rampDown = 0.0f;
    camera.total = tween.total;
    camera.rampUp = tween.rampUp;
    camera.rampDown = tween.rampDown;
    camera.delay = tween.delay;
    if (!starts || camera.total + camera.delay == 0.0f)
        return;

    if (camera.rampDown + camera.rampUp > camera.total)
    {
        if (camera.rampUp <= camera.total)
        {
            camera.rampDown = camera.total - camera.rampUp;
        }
        else
        {
            camera.rampUp = camera.total;
            camera.rampDown = 0.0f;
        }
    }
    camera.startTime = CoverCameraTime() + camera.delay;
    Vec3Copy(cg.refdef.viewModelOrigin, camera.from);
    camera.mode = ps.coverState.flags & COVER_MODE_MASK;
    camera.isTracking = false;
    camera.hasTargetYaw = false;
    if (CG_ShouldTrackCoverTarget() && CG_FindCoverTarget(cameraPos, camera.target) && CoverTweenHasBegun(camera))
    {
        Vec3Clear(camera.lastViewAngles);
        Vec3Clear(camera.playerTurn);
        camera.isTracking = true;
        camera.fromYaw = ps.viewangles[1];
        camera.hasTargetYaw = CG_GetCornerTransYaw(&camera.targetYaw);
    }
    if (!camera.isTracking && ps.coverState.flags & COVER_MODE_DASH && !(cg.lastCoverFlags & COVER_MODE_DASH))
        camera.dashFromPitch = ps.viewangles[0];
}

// The part of the way after time seconds: faster in rampUp, the same speed, slower in rampDown.
static float CG_GetCoverTweenFrac(const coverCamera_t &camera, float time)
{
    const float rampDownStart = camera.total - camera.rampDown;
    const float speed = (float)(1.0 / (camera.total - (camera.rampUp + camera.rampDown) * 0.5));
    float frac = 0.0f;
    if (camera.rampUp > 0.0f)
    {
        const float t = time <= camera.rampUp ? time : camera.rampUp;
        frac = (float)((double)(float)((double)t * speed / camera.rampUp) * 0.5 * t);
    }
    if (time > camera.rampUp)
    {
        const float t = time <= rampDownStart ? time : rampDownStart;
        frac = (float)(((double)t - camera.rampUp) * speed + frac);
    }
    if (time > rampDownStart && camera.rampDown > 0.0f)
    {
        const float t = (time > camera.total ? camera.total : time) - rampDownStart;
        const float endSpeed = (float)((1.0 - (double)t / camera.rampDown) * speed);
        frac = (float)(((double)endSpeed + speed) * 0.5 * t + frac);
    }
    return frac > 1.0f ? 1.0f : frac;
}

// Puts the view on the way to cameraPos. jb_mp_s: 0x1044EBD0
static void CG_RunCoverTween(coverCamera_t &camera, const float *cameraPos)
{
    const playerState_t &ps = cg.predictedPlayerState;
    float *const vieworg = cg.refdef.vieworg;
    if (camera.startTime + camera.total <= CoverCameraTime())
    {
        if (!camera.isExiting || camera.total > 0.0f)
        {
            Vec3Copy(cameraPos, vieworg);
            CG_TrackCoverTarget(camera, 1.0f);
        }
        camera.isTracking = false;
        camera.isExiting = false;
        return;
    }
    const float time = (float)(cg.time * 0.001000000047497451);
    if (camera.total <= 0.0f || time < camera.startTime)
    {
        Vec3Copy(camera.from, vieworg);
        return;
    }
    const float frac = CG_GetCoverTweenFrac(camera, time - camera.startTime);
    for (int32_t i = 0; i < 3; ++i)
        vieworg[i] = (float)(((double)cameraPos[i] - camera.from[i]) * frac + camera.from[i]);
    CG_TrackCoverTarget(camera, frac);

    // A dash levels the view
    if (ps.coverState.flags & COVER_MODE_DASH && !(ps.coverState.prevMode & COVER_MODE_DASH)
        && std::fabs(ps.viewangles[0]) > cgv.cover_view_lc_pitch_clamped_max.value)
    {
        float viewAngles[3];
        cgi.getViewAngles(viewAngles);
        viewAngles[0] = AngleNormalize180(
            (float)((float)((1.0 - frac) * camera.dashFromPitch) - (double)ps.delta_angles[0]));
        cgi.setViewAngles(viewAngles);
    }
}

// Moves the camera so that no wall is between it and the player. jb_mp_s: 0x1044F080
static void CG_CollideCoverCamera(float *cameraPos)
{
    constexpr uint32_t mask = 0x18000011;
    const playerState_t &ps = cg.predictedPlayerState;
    const float *const forward = cg.refdef.viewaxis[0];
    // The point on the line of the view beside the player
    float toPlayer[3];
    Vec3Sub(ps.origin, cameraPos, toPlayer);
    const float dist = (float)((double)forward[1] * toPlayer[1] + (double)forward[0] * toPlayer[0]);
    float nearPlayer[3];
    Vec3Mad(cameraPos, dist, forward, nearPlayer);

    trace_t trace;
    cgi.trace(&trace, ps.origin, vec3_origin, vec3_origin, cameraPos, ps.clientNum, mask);
    if (trace.fraction != 1.0f)
        Vec3Mad(cameraPos, dist * 1.25f, forward, nearPlayer);
    cgi.trace(&trace, nearPlayer, vec3_origin, vec3_origin, cameraPos, ps.clientNum, mask);
    if (trace.fraction == 1.0f)
        return;
    float delta[3];
    Vec3Sub(cameraPos, nearPlayer, delta);
    const float length = Vec3Length(delta);
    if (length > 0.0f)
    {
        const float clear = (float)((double)length * trace.fraction * 0.800000011920929 - 0.1000000014901161);
        Vec3Mad(nearPlayer, clear / length, delta, cameraPos);
    }
}

// jb_mp_s: 0x1044F080
void CG_UpdateCoverCamera(int32_t)
{
    coverCamera_t &camera = cg.coverCamera;
    const playerState_t &ps = cg.predictedPlayerState;
    const uint32_t flags = ps.coverState.flags;
    refdef_t &rd = cg.refdef;
    if (camera.isExiting && (flags & COVER_MODE_EXIT_COVER || !(flags & COVER_IN_COVER)))
    {
        const float target[3] = { rd.vieworg[0], rd.vieworg[1], rd.vieworg[2] };
        CG_RunCoverTween(camera, target);
        Vec3Copy(ps.viewangles, cg.refdefViewAngles);
        AnglesToAxis(cg.refdefViewAngles, rd.viewaxis);
        return;
    }
    if (!camera.isExiting && !(flags & COVER_IN_COVER))
    {
        camera.isTracking = false;
        camera.startTime = camera.total = camera.rampUp = camera.rampDown = camera.delay = 0.0f;
        return;
    }

    if (!(flags & COVER_MODE_EXIT_COVER))
        camera.isExiting = false;
    AnglesToAxis(cg.refdefViewAngles, rd.viewaxis);
    float right[3];
    Vec3Scale(rd.viewaxis[1], -1.0f, right);
    float cameraPos[3];
    float basePos[3];
    cgi.getCoverCameraPos(&ps, rd.viewaxis[0], right, rd.viewaxis[2], cameraPos, basePos);
    CG_CollideCoverCamera(cameraPos);
    CG_StartCoverTween(camera, cameraPos);
    CG_RunCoverTween(camera, cameraPos);
}

} // namespace qos
