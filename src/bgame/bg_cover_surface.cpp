// The part of the cover system that looks at the world: is there still a wall, where does it end, what is around the
// corner, and where could a dash go. The file name is mine; in the DLL it is one piece with bg_cover.cpp
// (jb_mp_s: 0x101F6490 to 0x101FD040). What cover_debug_draw draws here is left out.

#include "bg_cover_local.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

// jb_mp_s: 0x101F6490
void Cover_DuckForWall(playerState_t *ps)
{
    if (IsInCover(ps) && (ps->pm_flags & PMF_DUCKED) == 0 && (ps->coverState.flags & COVER_MUST_DUCK) != 0)
        BG_AddEvent(ps, EV_STANCE_FORCE_CROUCH, 0);
}

static void Cover_ViewAxis(float pitch, const playerState_t *ps, float *forward, float *right, float *up)
{
    const float angles[3] = { pitch, ps->viewangles[YAW], ps->viewangles[ROLL] };
    AngleVectors(angles, forward, right, up);
}

// The point on the wall in front of pos: nearestPos, moved out to where the player stands.
static void Cover_StandPos(const playerState_t *ps, const float *nearestPos, const float *normal, float *pos)
{
    Vec3Mad(nearestPos, bgv.cover_surface_offset.value, normal, pos);
}

// Is something in the way of the player, in the direction of the view or along the wall? jb_mp_s: 0x101F64F0
static void Cover_CheckBlockedAhead(pmove_t *pm, const float *standPos)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    cs.layerFlags &= ~(COVER_LAYER_BLOCKED_AHEAD | COVER_LAYER_BLOCKED_NEAR);
    if ((cs.flags & (COVER_MODE_AIM | COVER_MODE_AIM_LOW_COVER)) != 0)
        return;

    float forward[3];
    Cover_ViewAxis(0.0f, ps, forward, nullptr, nullptr);
    const float start[3] = { standPos[0], standPos[1],
        standPos[2] + ((ps->pm_flags & PMF_DUCKED) != 0 ? 30.0f : 60.0f) };
    float end[3];
    if (Vec3Dot(cs.surfaceNormal, forward) >= 0.0f)
    {
        Vec3Mad(start, 25.0, forward, end);
    }
    else
    {
        float side[3];
        Cover_WallSide(cs.surfaceNormal, Cover_FacesRight(ps), side);
        Vec3Mad(start, 25.0, side, end);
    }
    // jb_mp_s: 0x10576434 has the mask, from which this function takes 0x2080 away
    trace_t trace;
    PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, 0x2804831);
    if (!Cover_Hit(trace))
        return;
    cs.layerFlags |= COVER_LAYER_BLOCKED_AHEAD;
    cs.cover_ex_flags = (cs.cover_ex_flags & ~COVER_EX_PEEK_EDGE) | COVER_EX_UNKNOWN_1000;
    if (trace.fraction < 0.4000000059604645)
        cs.layerFlags |= COVER_LAYER_BLOCKED_NEAR;
}

// Where the plane of the wall meets the surface that a trace hit behind its end, width units inside of the wall.
// jb_mp_s: 0x101F6800
static bool Cover_GetCornerPoint(const float *hitNormal, const float *normal, const float *hitPos, float *corner,
    float width, bool right)
{
    const float depth = width - bgv.cover_surface_offset.value;
    float wallRight[3];
    float hitRight[3];
    Cover_WallRight(normal, wallRight);
    Cover_WallRight(hitNormal, hitRight);
    const float dot = Vec3Dot(hitRight, wallRight);
    if (std::fabs(dot) > 0.9900000095367432)
        return false;
    float dist = std::sqrt((float)((double)depth * depth / (1.0 - (double)dot * dot)));
    if (right)
        dist = -dist;
    Vec3Mad(hitPos, dist, hitRight, corner);
    return true;
}

// Does the stick point there? jb_mp_s: 0x101F69E0
bool Cover_PushesToward(const float *dir, int32_t minLength, const float *forward, const pmove_t *pm, float cosMin)
{
    const float *const right = forward + 3; // forward is that of pml_t
    const float move = (float)pm->cmd.forwardmove;
    const float strafe = (float)pm->cmd.rightmove;
    if (move * move + strafe * strafe <= (float)(minLength * minLength))
        return false;
    float push[3] = { (float)((double)right[0] * strafe + (double)forward[0] * move),
        (float)((double)right[1] * strafe + (double)forward[1] * move), 0.0f };
    Vec3Normalize(push);
    return Vec3Dot(push, dir) > cosMin;
}

// jb_mp_s: 0x101F6BD0
bool Cover_TraceWall(const float *pos, pmove_t *pm, float dist, float side, float height, float *hitPos,
    float *hitNormal, bool needCover, bool needSolid, bool readEntity)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    float start[3] = { pos[0], pos[1], pos[2] + height };
    if (side != 0.0f)
    {
        float right[3];
        Cover_WallRight(cs.surfaceNormal, right);
        Vec3Mad(start, side, right, start);
    }
    float delta[3];
    Vec3Scale(cs.surfaceNormal, -dist, delta);
    float end[3];
    Vec3Add(start, delta, end);

    trace_t trace;
    if (needCover)
    {
        PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_BRUSH);
        if (!Cover_HitCover(trace))
            return false;
        if (readEntity)
        {
            const entityState_t *const es =
                bgs->getEntityState(bgs->getLocalClientNum(pm), Trace_GetEntityHitId(&trace));
            if (es->lerp.u.anonymous.data[2])
            {
                cs.layerFlags |= COVER_LAYER_NO_LOW_AIM;
                cs.flags |= COVER_MUST_DUCK;
            }
            else
            {
                cs.layerFlags &= ~COVER_LAYER_NO_LOW_AIM;
            }
        }

        // The wall must be upright; a small error is taken out
        if (std::fabs(trace.normal[2]) >= 0.06100000068545341)
            return false;
        if (trace.normal[2] > 0.00100000005f)
        {
            trace.normal[2] = 0.0f;
            Vec3Normalize(trace.normal);
        }
        if (Vec3Dot(cs.surfaceNormal, trace.normal) <= 0.707000017f)
            return false;
        Vec3Mad(start, trace.fraction, delta, hitPos);
        Vec3Copy(trace.normal, hitNormal);
        if (!needSolid)
            return true;
        PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_SOLID);
        return Cover_HitOrSolid(trace);
    }

    if (needSolid)
    {
        PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_SOLID);
        if (Cover_HitOrSolid(trace))
        {
            Vec3Mad(start, trace.fraction, delta, hitPos);
            Vec3Copy(trace.normal, hitNormal);
            return true;
        }
    }
    return false;
}

// Is there glass (contents 0x10) in front of pos? jb_mp_s: 0x101F6120
static bool Cover_TraceGlass(const float *pos, pmove_t *pm, float dist, float height)
{
    const playerState_t *const ps = pm->ps;
    const float start[3] = { pos[0], pos[1], pos[2] + height };
    float end[3];
    Vec3Mad(start, -(double)dist, ps->coverState.surfaceNormal, end);
    trace_t trace;
    PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, 0x10);
    return Cover_HitOrSolid(trace);
}

// ---- the wall the player stands at ----

// jb_mp_s: 0x101F7CC0
static void Cover_CheckLowCover(pmove_t *pm, const float *pos)
{
    CoverState &cs = pm->ps->coverState;
    const float dist = bgv.cover_trace_dist.value;
    const float height = bgv.cover_test_height_low_cover.value;
    float hitPos[3];
    float hitNormal[3];
    cs.layerFlags &= ~COVER_LAYER_LOW_COVER;
    if (Cover_TraceWall(pos, pm, dist, 0.0f, height, hitPos, hitNormal, true, false, false) &&
        Cover_TraceWall(pos, pm, dist, 0.0f, height, hitPos, hitNormal, false, true, false))
        return;
    cs.cover_ex_flags |= COVER_EX_LOW_COVER;
    cs.layerFlags |= COVER_LAYER_LOW_COVER;
}

static void Cover_SetWall(CoverState &cs, const float *hitPos, const float *hitNormal, float height)
{
    Vec3Set(cs.nearestPos, hitPos[0], hitPos[1], hitPos[2] - height);
    Vec3Copy(hitNormal, cs.surfaceNormal);
}

// jb_mp_s: 0x101F7D70
void Cover_CheckStandingWall(pmove_t *pm, const float *pos)
{
    CoverState &cs = pm->ps->coverState;
    const float dist = bgv.cover_trace_dist.value;
    const float height = bgv.cover_test_height_stand_min.value;
    float hitPos[3];
    float hitNormal[3];
    if (Cover_TraceWall(pos, pm, dist, 0.0f, height, hitPos, hitNormal, true, true, false))
        Cover_SetWall(cs, hitPos, hitNormal, height);
    else
        cs.flags |= COVER_MUST_DUCK;

    const bool hadGlass = (cs.layerFlags & COVER_LAYER_GLASS) != 0;
    if (Cover_TraceGlass(pos, pm, dist, height))
        cs.layerFlags |= COVER_LAYER_GLASS;
    else
        cs.layerFlags &= ~COVER_LAYER_GLASS;
    if (hadGlass && (cs.layerFlags & COVER_LAYER_GLASS) == 0)
        cs.cover_ex_flags |= COVER_EX_UNKNOWN_1000;
}

// jb_mp_s: 0x101F7EB0
static void Cover_CheckDuckedWall(pmove_t *pm, const float *pos)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if (!Cover_IsDucking(ps))
    {
        cs.cover_ex_flags = (cs.cover_ex_flags & ~COVER_EX_WALL_DUCKED) | COVER_EX_WALL;
        return;
    }
    cs.cover_ex_flags |= COVER_EX_WALL_DUCKED;
    const float height = bgv.cover_test_height_knee.value;
    float hitPos[3];
    float hitNormal[3];
    if (Cover_TraceWall(pos, pm, bgv.cover_trace_dist.value, 0.0f, height, hitPos, hitNormal, true, true, true))
    {
        cs.cover_ex_flags |= COVER_EX_WALL;
        Cover_SetWall(cs, hitPos, hitNormal, height);
    }
}

// jb_mp_s: 0x101F7FB0
static void Cover_CheckEdges(pmove_t *pm, const float *pos)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const bool aimsLow = (cs.flags & COVER_MODE_AIM_LOW_COVER) != 0;
    float ahead = aimsLow ? bgv.cover_test_offset_ahead_aim_lc.value : bgv.cover_test_offset_ahead.value;
    float peek = aimsLow ? bgv.cover_test_offset_ahead_aim_lc_peek.value : bgv.cover_test_offset_ahead_peek.value;
    float behind = bgv.cover_test_offset_behind.value;
    if (Cover_FacesRight(ps))
    {
        cs.flags |= COVER_SCAN_RIGHT;
        behind = -behind;
    }
    else
    {
        cs.flags &= ~COVER_SCAN_RIGHT;
        ahead = -ahead;
        peek = -peek;
    }
    const float kneeHeight = bgv.cover_test_height_knee.value;
    float height;
    if (Cover_IsDucking(ps))
    {
        cs.flags |= COVER_SCAN_DUCKED;
        height = kneeHeight;
    }
    else
    {
        cs.flags &= ~COVER_SCAN_DUCKED;
        height = bgv.cover_test_height_stand_min.value;
    }

    const auto wallAt = [&](float side, float testHeight) {
        float hitPos[3];
        float hitNormal[3];
        return Cover_TraceWall(pos, pm, bgv.cover_trace_dist.value, side, testHeight, hitPos, hitNormal, true, false,
                   false) &&
            Vec3Dot(cs.surfaceNormal, hitNormal) >= bgv.cover_corner_cos_min.value;
    };
    cs.cover_ex_flags |= COVER_EX_PEEK_EDGE;
    cs.flags |= COVER_KNEE_EDGE_AHEAD | COVER_EDGE_AHEAD | COVER_EDGE_BEHIND;
    if (wallAt(ahead, height))
        cs.flags &= ~COVER_EDGE_AHEAD;
    if (wallAt(ahead, kneeHeight))
        cs.flags &= ~COVER_KNEE_EDGE_AHEAD;
    if (wallAt(peek, height))
        cs.cover_ex_flags &= ~COVER_EX_PEEK_EDGE;
    if (wallAt(behind, height))
        cs.flags &= ~COVER_EDGE_BEHIND;
}

// ---- walls around the player ----

// Is the wall at pos wide enough for a body? If not, a few places beside it are tried. jb_mp_s: 0x101F9510
static bool Cover_FindWideEnough(const float *pos, pmove_t *pm, const float *normal, float step, float offset,
    int32_t tries, float *nearestPos)
{
    const playerState_t *const ps = pm->ps;
    float side[3];
    Cover_WallSide(normal, false, side);
    float base[3];
    Vec3Mad(pos, offset, normal, base);
    base[2] = (float)(((double)normal[2] * offset + pos[2]) + bgv.cover_test_height_knee.value);
    const float sideDist = bgv.cover_entry_side_dist_min.value;
    const float depth = (float)(-(double)offset - 10.0);

    const auto wallBehind = [&](const float *start, uint32_t mask) {
        float end[3];
        Vec3Mad(start, depth, normal, end);
        trace_t trace;
        PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, mask);
        return mask == MASK_COVER_BRUSH ? Cover_HitCover(trace) : Cover_Hit(trace);
    };
    for (int32_t i = 0; i < tries; ++i)
    {
        const float sign = ((i + 1) & 1) != 0 ? -1.0f : 1.0f;
        const float away = (float)((double)((i + 1) / 2) * step * sideDist * 2.0 * sign);
        float middle[3];
        float left[3];
        float right[3];
        Vec3Mad(base, away, side, middle);
        Vec3Mad(middle, sideDist, side, left);
        Vec3Mad(middle, -(double)sideDist, side, right);
        // The first middle is where the caller hit the wall
        if ((i == 0 || wallBehind(middle, MASK_COVER_SOLID)) && wallBehind(left, MASK_COVER_SOLID) &&
            wallBehind(right, MASK_COVER_SOLID) && (i == 0 || wallBehind(middle, MASK_COVER_BRUSH)) &&
            wallBehind(left, MASK_COVER_BRUSH) && wallBehind(right, MASK_COVER_BRUSH))
        {
            Vec3Mad(middle, -(double)offset, normal, nearestPos);
            nearestPos[2] -= bgv.cover_test_height_knee.value;
            return true;
        }
    }
    return false;
}

// A wall in the direction dir that can be used. force: at any angle, and if a body does not fit there.
// jb_mp_s: 0x101F9D50
bool Cover_FindSurface(const float *pos, pmove_t *pm, const float *dir, float *normal, float *nearestPos,
    int32_t tries, float step, bool force)
{
    const playerState_t *const ps = pm->ps;
    const float dist = (ps->coverState.flags & COVER_MODE_DASH) != 0 ? 60.0f : 100.0f;
    const float kneeHeight = bgv.cover_test_height_knee.value;
    const float start[3] = { pos[0], pos[1], pos[2] + kneeHeight };
    float end[3];
    Vec3Mad(start, dist, dir, end);
    trace_t cover;
    PM_playerTrace(pm, &cover, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_BRUSH);
    if (!Cover_HitCover(cover))
        return false;
    trace_t solid;
    PM_playerTrace(pm, &solid, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_SOLID);
    if (cover.fraction > solid.fraction || !Cover_Hit(solid))
        return false;
    if (!force && std::fabs(Vec3Dot(dir, cover.normal)) <= 0.30000001f)
        return false;
    const float hitDist = cover.fraction * dist;
    if (hitDist <= -1.0f)
        return false;

    float hitPos[3];
    Vec3Mad(start, hitDist, dir, hitPos);
    hitPos[2] -= kneeHeight;
    float found[3];
    if (!Cover_FindWideEnough(hitPos, pm, cover.normal, step, 5.0f, tries, found))
        return false;

    const float side = bgv.cover_entry_side_dist_min.value;
    const float mins[3] = { -side, -side, 10.0f };
    const float maxs[3] = { side, side, bgv.cover_test_height_low_cover.value };
    float standPos[3];
    Cover_StandPos(ps, found, cover.normal, standPos);
    trace_t body;
    PM_playerTrace(pm, &body, standPos, mins, maxs, standPos, ps->clientNum, MASK_COVER_BODY);
    if (!force && (body.allsolid || body.startsolid))
        return false;
    Vec3Copy(found, nearestPos);
    Vec3Copy(cover.normal, normal);
    return true;
}

// Sets surfaceNormal, nearestPos and COVER_EX_IN_REACH. dir 0 0 0: in front of the view, or all around if a script
// allows any wall. jb_mp_s: 0x101FA1E0
static bool Cover_FindSurfaceAround(const float *wantedDir, pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    cs.cover_ex_flags &= ~COVER_EX_IN_REACH;
    if (Vec3Dot(wantedDir, wantedDir) > 0.0099999998f)
    {
        float dir[3];
        Vec3NormalizeTo(wantedDir, dir);
        if (!Cover_FindSurface(ps->origin, pm, dir, cs.surfaceNormal, cs.nearestPos, 5, 0.2f, false))
            return false;
        cs.cover_ex_flags |= COVER_EX_IN_REACH;
        return true;
    }

    const bool anyWall = (cs.cover_ex_flags & COVER_EX_FORCED_ANY) != 0;
    const int32_t count = anyWall ? 8 : 1;
    for (int32_t i = 0; i < count; ++i)
    {
        float turn = (float)((i + 1) / 2) * (float)(360.0 / count);
        if (i % 2 == 1)
            turn = -turn;
        const float yaw = (float)(((double)turn + ps->viewangles[YAW]) * DEG_TO_RAD);
        const float dir[3] = { std::cos(yaw), std::sin(yaw), 0.0f };
        const int32_t tries = i == 0 || anyWall ? 5 : 1;
        if (Cover_FindSurface(ps->origin, pm, dir, cs.surfaceNormal, cs.nearestPos, tries, (float)(1.0 / tries),
                false))
        {
            cs.cover_ex_flags |= COVER_EX_IN_REACH;
            return true;
        }
    }
    return false;
}

// ---- dashes ----

// Not for a dash along the wall that the player already has. jb_mp_s: 0x101F7150
static bool Cover_IsDashTargetNew(const pmove_t *pm, const float *forward, const float *normal, const float *pos)
{
    const playerState_t *const ps = pm->ps;
    const CoverState &cs = ps->coverState;
    const float *const wall = cs.surfaceNormal;
    float aimWall[2] = { wall[0], wall[1] }; // the wall around the corner, as far as the aim says where it is
    // SUQOS: DEVIATION - while the player only moves, the DLL uses the next one without having set it
    float aimSide[2] = { wall[1], -wall[0] };
    if ((cs.flags & (COVER_MODE_PEEK | COVER_MODE_AIM | COVER_MODE_AIM_AROUND_CORNER)) != 0 ||
        ((cs.flags & COVER_MODE_MOVE_AIM) != 0 && Cover_IsNearingEdge(ps)))
    {
        const float maxDelta = bgv.cover_aim_next_surf_angle_delta_max.value;
        const bool right = Cover_FacesRight(ps);
        const float yaw = AngleNormalize180(right ? (double)Cover_UnpackAngle(cs.aimAngleRangeMax) - maxDelta
                                                  : (double)Cover_UnpackAngle(cs.aimAngleRangeMin) + maxDelta);
        YawVector(yaw, aimSide);
        aimWall[0] = right ? aimSide[1] : -aimSide[1];
        aimWall[1] = right ? -aimSide[0] : aimSide[0];
    }

    const bool sameAsAim = Vec2Dot(forward, aimWall) < 0.0f && Vec2Dot(normal, aimWall) > 0.8999999761581421;
    const bool sameAsWall = Vec2Dot(forward, wall) < 0.0f && Vec2Dot(normal, wall) > 0.8999999761581421;
    if (!sameAsAim && !sameAsWall)
        return true;

    float toTarget[2] = { pos[0] - cs.nearestPos[0], pos[1] - cs.nearestPos[1] };
    const float dist = Vec2Normalize(toTarget);
    const float wallSide[2] = { wall[1], -wall[0] };
    return std::fabs(Vec2Dot(sameAsAim ? aimSide : wallSide, toTarget)) <= 0.949999988079071 ||
        (bgv.cover_dash_same_surf_dist_min.value <= dist && !bgv.dash_cover_to_cover.enabled);
}

// Keeps the last two directions in which a dash was looked for. jb_mp_s: 0x101F8390
static void Cover_SetViewForward(coverBGInfo_t *info, const float *forward)
{
    Vec3Copy(info->viewForward, info->lastViewForward);
    Vec3Copy(forward, info->viewForward);
}

static void Cover_UpdateDashView(const pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    if (std::abs((int32_t)pm->cmd.rightmove) > 32)
        ps->coverState.cover_ex_flags &= ~COVER_EX_DASH_TARGET;
    if ((ps->coverState.cover_ex_flags & COVER_EX_DASH_TARGET) != 0)
        return;
    float forward[3];
    Cover_ViewAxis(0.0f, ps, forward, nullptr, nullptr);
    Cover_SetViewForward(Cover_GetBGInfo(ps), forward);
}

// Is the last part of the way to the wall blocked? jb_mp_s: 0x101F84D0
static bool Cover_DashCollides(const float *nearestPos, const float *normal, pmove_t *pm, const float *from)
{
    const playerState_t *const ps = pm->ps;
    float standPos[3];
    Cover_StandPos(ps, nearestPos, normal, standPos);
    const float target[3] = { standPos[0], standPos[1], standPos[2] + bgv.cover_test_height_knee.value };
    float dir[3];
    Vec3Sub(target, from, dir);
    Vec3Normalize(dir);
    float start[3];
    Vec3Mad(from, bgv.cover_dash_dist_collide_min.value, dir, start);
    // The result is not used, but the players it meets are added to the touched entities
    trace_t trace;
    PM_playerTrace(pm, &trace, from, vec3_origin, vec3_origin, start, ps->clientNum, MASK_COVER_SOLID);

    const float side = bgv.cover_dash_extents_xy.value;
    const float mins[3] = { -side, -side, bgv.cover_dash_extents_z_min.value };
    const float maxs[3] = { side, side, bgv.cover_dash_extents_z_max.value };
    PM_playerTrace(pm, &trace, start, mins, maxs, standPos, ps->clientNum, MASK_COVER_SOLID);
    return Cover_HitOrSolid(trace);
}

// No holes and no steps that are too high on the way. jb_mp_s: 0x101F88B0
static bool Cover_HasGroundBetween(const float *from, pmove_t *pm, const float *to)
{
    const playerState_t *const ps = pm->ps;
    float dir[3] = { to[0] - from[0], to[1] - from[1], 0.0f };
    const float dist = Vec3Normalize(dir);
    const float maxDelta = bgv.cover_dash_ground_test_delta_max.value;
    const float spacing = bgv.cover_dash_ground_test_spacing.value;
    const float startHeight = (float)((double)maxDelta * 0.5 + ps->origin[2]);
    float pos[3] = { from[0], from[1], startHeight };
    const int32_t count = (int32_t)((double)dist / spacing);
    for (int32_t i = 0; i < count; ++i)
    {
        const float below[3] = { pos[0], pos[1], pos[2] - maxDelta };
        trace_t trace;
        PM_playerTrace(pm, &trace, pos, vec3_origin, vec3_origin, below, ps->clientNum, MASK_COVER_MOVE);
        if (trace.fraction == 1.0f)
        {
            // Over a small gap
            pos[2] = startHeight;
            Vec3Mad(pos, spacing, dir, pos);
            PM_playerTrace(pm, &trace, pos, vec3_origin, vec3_origin, below, ps->clientNum, MASK_COVER_MOVE);
            if (trace.fraction == 1.0f)
                return false;
            continue;
        }
        if (i == count - 1)
        {
            const float ground = (float)(pos[2] - (double)maxDelta * trace.fraction);
            if (std::fabs(to[2] - ground) > maxDelta)
                return false;
        }
        pos[2] = (float)((0.5 - trace.fraction) * maxDelta + pos[2]);
        Vec3Mad(pos, spacing, dir, pos);
    }
    return true;
}

// ---- corners ----

// Goes around the end of the wall in three traces: ahead, in, and back. jb_mp_s: 0x101F7690
static bool Cover_FindCorner(pmove_t *pm, const float *normal, const float *wallPos, bool right, bool low,
    float *cornerPos, float *nextNormal)
{
    const playerState_t *const ps = pm->ps;
    const float height = low || Cover_IsDucking(ps) ? bgv.cover_test_height_knee.value
                                                    : bgv.cover_test_height_stand_min.value;
    const float depth =
        (float)((bgv.cover_next_surf_width_min.value - 0.5) + bgv.cover_surface_offset.value);
    const float ahead = (ps->coverState.flags & COVER_MODE_AIM_LOW_COVER) != 0
        ? bgv.cover_test_offset_ahead_aim_lc_peek.value + 5.0f
        : bgv.cover_test_offset_ahead_peek.value + 5.0f;
    const float path[4][2] = { { ahead, 0.0f }, { ahead, -depth }, { 0.0f, -depth }, { 0.0f, 0.0f } };

    float side[3];
    Cover_WallSide(normal, right, side);
    float standPos[3];
    Cover_StandPos(ps, wallPos, normal, standPos);
    for (int32_t i = 0; i < 3; ++i)
    {
        float start[3];
        Vec3Mad(standPos, path[i][0], side, start);
        Vec3Mad(start, path[i][1], normal, start);
        start[2] += height;
        float end[3];
        Vec3Mad(start, (float)((double)path[i + 1][0] - path[i][0]), side, end);
        Vec3Mad(end, (float)((double)path[i + 1][1] - path[i][1]), normal, end);
        trace_t trace;
        PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_SOLID);
        if (trace.allsolid || trace.startsolid)
            return false;
        if (trace.fraction == 1.0f || bgv.cover_corner_cos_min.value <= Vec3Dot(normal, trace.normal))
            continue;

        float width = depth;
        if (i == 0)
            width = trace.fraction * depth;
        else if (i == 2)
            width = (float)((1.0 - trace.fraction) * depth);
        float hitPos[3];
        Vec3Lerp(start, end, trace.fraction, hitPos);
        if (Cover_GetCornerPoint(trace.normal, normal, hitPos, cornerPos, width, right))
        {
            cornerPos[2] -= height;
            Vec3Copy(trace.normal, nextNormal);
            return true;
        }
    }
    return false;
}

// The angles between which the player can aim around the corner. jb_mp_s: 0x10200410
static void Cover_CalcAimAngleRange(const playerState_t *ps, const float *nextSide, float nextSurfaceDelta,
    float cornerAngle, float wallAngle, float *max, float *min)
{
    const auto distance = [](float from, float to) { // counterclockwise, above 0 to 360
        return (float)((to <= from ? (double)to + 360.0 : (double)to) - from);
    };
    const float towardYaw = AngleNormalize360((double)vectoyaw(ps->coverState.surfaceNormal) + 180.0);
    const float nextYaw = vectoyaw(nextSide);
    if (Cover_FacesRight(ps))
    {
        *min = AngleNormalize360((double)towardYaw - wallAngle);
        const float nextMax = AngleNormalize360((double)nextYaw + nextSurfaceDelta);
        const float cornerMax = AngleNormalize360((double)towardYaw + cornerAngle);
        *max = distance(nextMax, cornerMax) > distance(cornerMax, nextMax) ? cornerMax : nextMax;
    }
    else
    {
        *max = AngleNormalize360((double)towardYaw + wallAngle);
        const float nextMin = AngleNormalize360((double)nextYaw - nextSurfaceDelta);
        const float cornerMin = AngleNormalize360((double)towardYaw - cornerAngle);
        *min = distance(cornerMin, nextMin) > distance(nextMin, cornerMin) ? cornerMin : nextMin;
    }
}

// For the camera, in 0x1044DA80
bool Cover_IsViewInCornerRange(const playerState_t *ps, float nextSurfaceDelta, float cornerAngle, float wallAngle)
{
    float side[3];
    Cover_WallSide(ps->coverState.nextSurfaceNormal, Cover_FacesRight(ps), side);
    float max;
    float min;
    Cover_CalcAimAngleRange(ps, side, nextSurfaceDelta, cornerAngle, wallAngle, &max, &min);
    return Cover_CheckYaw360Range(ps->viewangles[YAW], min, max);
}

// The wall behind the corner. If it is thin, what counts is its other side: *nextNormal becomes the direction of
// that. Sets nextSurfaceWidth and the range of the aim. jb_mp_s: 0x101F8DE0
static void Cover_CheckNextSurface(pmove_t *pm, float *nextNormal)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const bool right = Cover_FacesRight(ps);
    cs.nextSurfaceWidth = 0.0f;
    float normal[3];
    Vec3Copy(cs.nextSurfaceNormal, normal);
    float side[3];
    Cover_WallSide(normal, right, side);
    const float width = bgv.cover_wall_thickness_max.value + 0.1000000014901161f;

    // Is the wall behind the corner still there this far away?
    float start[3] = { cs.cornerPos[0], cs.cornerPos[1], cs.cornerPos[2] + bgv.cover_test_height_knee.value };
    Vec3Mad(start, width, side, start);
    Vec3Mad(start, 10.0, normal, start);
    float end[3];
    Vec3Mad(start, -20.0, normal, end);
    trace_t trace;
    PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_BRUSH);
    if (trace.fraction == 1.0f)
    {
        float back[3];
        Vec3Mad(end, -(double)width, side, back);
        trace_t thin;
        PM_playerTrace(pm, &thin, end, vec3_origin, vec3_origin, back, ps->clientNum, MASK_COVER_BRUSH);
        if (Cover_Hit(thin) && thin.fraction != 0.0f)
        {
            Vec3Copy(thin.normal, normal);
            cs.nextSurfaceWidth = (float)((1.0 - thin.fraction) * width);
        }
    }
    Cover_WallSide(normal, right, side);

    // The brush model of the cover may have its own limits
    const entityState_t *const es = bgs->getEntityState(bgs->getLocalClientNum(pm), Trace_GetEntityHitId(&trace));
    const auto entityAngle = [es](int32_t index) {
        float angle;
        std::memcpy(&angle, &es->lerp.u.anonymous.data[index], sizeof(angle));
        return angle;
    };
    float cornerAngle = bgv.cover_aim_around_corner_angle_max.value;
    if (Cover_IsDucking(ps) && entityAngle(0) > 0.0f)
        cornerAngle = entityAngle(0);
    else if (entityAngle(1) > 0.0f)
        cornerAngle = entityAngle(1);
    if ((cs.flags & COVER_CORNER_THIN_WALL) != 0)
        cornerAngle = bgv.cover_aim_around_corner_angle_max_thin_wall.value;
    float max;
    float min;
    Cover_CalcAimAngleRange(ps, side, bgv.cover_aim_next_surf_angle_delta_max.value, cornerAngle,
        bgv.cover_mode_move_aim_angle_max.value, &max, &min);
    cs.aimAngleRangeMax = (int32_t)((double)max / 360.0 * 65535.0);
    cs.aimAngleRangeMin = (int32_t)((double)min / 360.0 * 65535.0);
    Vec3Copy(normal, nextNormal);
}

// If the player can stand at the wall behind the corner, it can be turned. jb_mp_s: 0x101FBF80
static void Cover_SetCornerTarget(pmove_t *pm, const float *normal, const float *pos, uint32_t cornerFlag)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if ((cs.flags & COVER_MODE_CORNER_TRANS) != 0)
        return;
    float dir[3];
    Vec3Scale(normal, -1.0f, dir);
    float foundNormal[3];
    float foundPos[3];
    if (!Cover_FindSurface(pos, pm, dir, foundNormal, foundPos, 1, 1.0f, false))
        return;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    cs.cover_ex_flags |= COVER_EX_CAN_TURN_CORNER;
    Vec3Copy(normal, info->cornerNormal);
    Vec3Copy(foundPos, info->cornerNearestPos);
    cs.flags = cornerFlag | (cs.flags & 0xF0FFFFFF);
}

// The dash across a gap to the next wall in the same plane. jb_mp_s: 0x101FA470
static bool Cover_TestForCoplanarDash(pmove_t *pm, float depth, float gap)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const bool right = Cover_FacesRight(ps);
    const float kneeHeight = bgv.cover_test_height_knee.value;
    float side[3];
    Cover_WallSide(cs.surfaceNormal, right, side);
    float start[3];
    Vec3Mad(cs.cornerPos, gap, side, start);
    Vec3Mad(start, -(double)depth, cs.surfaceNormal, start);
    start[2] += kneeHeight;
    const float maxGap = bgv.cover_dash_coplanar_gap_dist_max.value - gap;
    float end[3];
    Vec3Mad(start, maxGap, side, end);
    trace_t trace;
    PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_SOLID);
    if (!Cover_Hit(trace))
        return false;

    float hitPos[3];
    Vec3Mad(start, trace.fraction * maxGap, side, hitPos);
    hitPos[2] -= kneeHeight;
    float corner[3];
    float cornerNormal[3];
    if (!Cover_FindCorner(pm, trace.normal, hitPos, right, true, corner, cornerNormal))
        return false;
    // The DLL keeps the values that the two dvars have the first time
    static const float sideOffset = bgv.cover_offset_side_peek.value;
    static const float surfaceOffset = bgv.cover_surface_offset.value;
    float from[3];
    Vec3Mad(corner, sideOffset, side, from);
    Vec3Mad(from, surfaceOffset, cs.surfaceNormal, from);
    float dir[3];
    Vec3Scale(cs.surfaceNormal, -1.0f, dir);
    float normal[3];
    float nearestPos[3];
    if (!Cover_FindSurface(from, pm, dir, normal, nearestPos, 5, 0.2f, true))
        return false;

    float standPos[3];
    Cover_StandPos(ps, nearestPos, normal, standPos);
    if (!Cover_HasGroundBetween(ps->origin, pm, standPos))
        return false;
    const float extent = bgv.cover_dash_extents_xy.value;
    const float mins[3] = { -extent, -extent, bgv.cover_dash_extents_z_min.value };
    const float maxs[3] = { extent, extent, bgv.cover_dash_extents_z_max.value };
    PM_playerTrace(pm, &trace, ps->origin, mins, maxs, standPos, ps->clientNum, MASK_COVER_SOLID);
    if (Cover_HitOrSolid(trace))
        return false;

    cs.cover_ex_flags |= COVER_EX_CAN_DASH;
    cs.flags |= COVER_COPLANAR_DASH;
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    Vec3Copy(normal, info->surfaceNormal);
    Vec3Copy(nearestPos, info->nearestPos);
    return true;
}

// jb_mp_s: 0x101FC090
static void Cover_TestForCoplanarDashAvailable(pmove_t *pm)
{
    if ((pm->ps->coverState.flags & COVER_MODE_PEEK) == 0)
        return;
    for (const float depth : { 2.0f, 10.0f, -10.0f, 20.0f, 25.0f })
    {
        if (Cover_TestForCoplanarDash(pm, depth, 5.0f))
            return;
    }
}

// jb_mp_s: 0x101FC160
static bool Cover_FindCorners(pmove_t *pm, bool low)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const bool right = Cover_FacesRight(ps);
    cs.flags &= ~COVER_CORNERS;
    cs.cover_ex_flags = (cs.cover_ex_flags & ~COVER_EX_CORNER_SCAN) |
        (right ? COVER_EX_CORNER_SCAN_RIGHT : COVER_EX_CORNER_SCAN_LEFT);
    const float height = low || Cover_IsDucking(ps) ? bgv.cover_test_height_knee.value
                                                    : bgv.cover_test_height_stand_min.value;
    const float ahead = (cs.flags & COVER_MODE_AIM_LOW_COVER) != 0 ? bgv.cover_test_offset_ahead_aim_lc.value + 5.0f
                                                                   : bgv.cover_test_offset_ahead.value + 5.0f;
    float standPos[3];
    Cover_StandPos(ps, cs.nearestPos, cs.surfaceNormal, standPos);
    float wallPos[3];
    float normal[3];
    if (!Cover_TraceWall(standPos, pm, bgv.cover_trace_dist.value, 0.0f, height, wallPos, normal, true, false, false))
        return false;
    wallPos[2] -= height;

    // Nothing may stand in the way to the edge
    float start[3];
    Cover_StandPos(ps, wallPos, normal, start);
    start[2] += height;
    float side[3];
    Cover_WallSide(normal, right, side);
    float end[3];
    Vec3Mad(start, ahead, side, end);
    trace_t trace;
    PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_SOLID);
    if (Cover_HitOrSolid(trace))
        return false;

    float nextNormal[3];
    if (!Cover_FindCorner(pm, normal, wallPos, right, low, cs.cornerPos, nextNormal))
        return true;
    Vec3Copy(nextNormal, cs.nextSurfaceNormal);
    Cover_CheckNextSurface(pm, nextNormal);
    const uint32_t cornerFlag =
        Vec3Dot(cs.nextSurfaceNormal, nextNormal) < 0.9900000095367432 ? COVER_CORNER_THIN_WALL : 0;
    cs.flags |= right ? COVER_CORNER_RIGHT : COVER_CORNER_LEFT;
    Cover_WallSide(nextNormal, right, side);
    float target[3];
    Cover_StandPos(ps, cs.cornerPos, nextNormal, target);
    Vec3Mad(target, (double)bgv.cover_wall_lip_width_max.value + bgv.cover_entry_side_dist_min.value, side, target);
    Cover_SetCornerTarget(pm, nextNormal, target, cornerFlag);
    return true;
}

// The edge behind the player. jb_mp_s: 0x101FC730
static void Cover_CheckOpenCorner(pmove_t *pm)
{
    const playerState_t *const ps = pm->ps;
    const CoverState &cs = ps->coverState;
    if ((cs.flags & (COVER_MODE_MOVE | COVER_MODE_MOVE_AIM)) == 0 || (cs.flags & COVER_EDGE_BEHIND) == 0 ||
        !Cover_ScanIsCurrent(ps) || (cs.cover_ex_flags & COVER_EX_WALL) == 0)
        return;
    float normal[3];
    Cover_WallSide(cs.surfaceNormal, !Cover_FacesRight(ps), normal);
    const float sideDist = bgv.cover_entry_side_dist_min.value;
    float target[3];
    Vec3Mad(cs.nearestPos, -((double)bgv.cover_wall_lip_width_max.value + sideDist), cs.surfaceNormal, target);
    Vec3Mad(target, (double)bgv.cover_test_offset_behind.value + sideDist, normal, target);
    Cover_SetCornerTarget(pm, normal, target, COVER_CORNER_OPEN);
}

// Another wall in front of the player. True: it can be reached. jb_mp_s: 0x101FC960
static bool Cover_CheckConcaveCorner(pmove_t *pm)
{
    const playerState_t *const ps = pm->ps;
    const CoverState &cs = ps->coverState;
    if ((cs.flags & (COVER_MODE_MOVE | COVER_MODE_MOVE_AIM)) == 0 || !Cover_IsNearingEdge(ps) ||
        Cover_IsCornerPosValid(ps) || (cs.cover_ex_flags & COVER_EX_WALL) == 0)
        return false;
    float normal[3];
    Cover_WallSide(cs.surfaceNormal, !Cover_FacesRight(ps), normal);
    float target[3];
    Vec3Mad(cs.nearestPos, (double)bgv.cover_wall_lip_width_max.value + bgv.cover_entry_side_dist_min.value,
        cs.surfaceNormal, target);
    Cover_SetCornerTarget(pm, normal, target, COVER_CORNER_CONCAVE);
    return (cs.cover_ex_flags & COVER_EX_CAN_TURN_CORNER) != 0;
}

// ---- the dash to where the player looks ----

// Runs against a wall: at three heights in front of the player. Longer than half a second ends cover (or a dash).
static void Cover_CheckRunsIntoWall(pmove_t *pm, const float *forward)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const bool was = (cs.cover_ex_flags & COVER_EX_RUNS_INTO_WALL) != 0;
    cs.cover_ex_flags &= ~COVER_EX_RUNS_INTO_WALL;

    const auto blocked = [&](float startHeight, float endHeight) {
        float start[3];
        float end[3];
        Vec3Add(ps->origin, forward, start);
        Vec3Mad(ps->origin, 40.0, forward, end);
        start[2] += startHeight;
        end[2] += endHeight;
        trace_t trace;
        PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, 0x2814831);
        return Cover_Hit(trace);
    };
    if (blocked(26.0f, 26.0f) || blocked(60.0f, 60.0f))
    {
        cs.cover_ex_flags = (cs.cover_ex_flags & ~(COVER_EX_DASH_TARGET | COVER_EX_CAN_DASH)) |
            COVER_EX_RUNS_INTO_WALL;
        if (!was)
        {
            cs.timeRunningIntoAWall = ps->commandTime;
            return;
        }
    }
    else
    {
        if (blocked(50.0f, 80.0f))
            cs.cover_ex_flags = (cs.cover_ex_flags & ~(COVER_EX_DASH_TARGET | COVER_EX_CAN_DASH)) |
                COVER_EX_RUNS_INTO_WALL | COVER_EX_MUST_EXIT;
        if (!was)
            return;
    }
    if ((cs.cover_ex_flags & COVER_EX_RUNS_INTO_WALL) != 0 && ps->commandTime > cs.timeRunningIntoAWall + 500)
        cs.cover_ex_flags |= COVER_EX_MUST_EXIT;
}

// jb_mp_s: 0x101FAB30
static void Cover_FindDashTarget(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    const bool coverToCover = bgv.dash_cover_to_cover.enabled;
    const auto forget = [&cs] { cs.cover_ex_flags &= ~(COVER_EX_DASH_TARGET | COVER_EX_CAN_DASH); };
    if (!bgv.cover_dash_fromCover_enabled.enabled)
        return forget();
    if (coverToCover)
    {
        if ((cs.flags & 0xEE18) != 0)
            return forget();
        if ((cs.flags & COVER_MODE_PEEK) != 0 &&
            Cover_GetAngleAroundCorner(cs.flags, ps->viewangles[YAW], Cover_GetCornerAimYaw(ps, 5.0f)) > 0.0f)
            return forget();
    }
    if (((cs.flags & (COVER_MODE_PEEK | COVER_MODE_AIM | COVER_MODE_AIM_AROUND_CORNER)) != 0 &&
            (cs.flags & COVER_KNEE_EDGE_AHEAD) == 0) ||
        (ps->weapFlags & 0x400) != 0)
        return forget();
    if ((cs.flags & COVER_COPLANAR_DASH) != 0 || (coverToCover && (cs.flags & COVER_MODE_DASH) != 0) ||
        (cs.flags & 0xEC18) != 0)
        return;

    const bool inCover = IsInCover(ps);
    const float maxDist =
        inCover ? bgv.cover_dash_dist_max_actual.value : bgv.cover_dash_dist_max_actual_1st.value;
    const float minDist = inCover ? bgv.cover_dash_dist_min_actual.value : 5.0f;
    cs.cover_ex_flags &= ~COVER_EX_CAN_DASH;
    if ((cs.flags & COVER_MODE_DASH) == 0)
        cs.cover_ex_flags &= ~COVER_EX_DASH_TARGET;
    if (inCover &&
        (cs.flags & (COVER_MODE_DASH | COVER_MODE_MOVE_AIM | COVER_MODE_PEEK | COVER_MODE_AIM |
                        COVER_MODE_AIM_AROUND_CORNER)) == 0)
        return;

    // From the camera, or from the eyes
    float forward[3];
    float right[3];
    float up[3];
    Cover_ViewAxis(coverToCover ? ps->viewangles[PITCH] : 0.0f, ps, forward, right, up);
    const bool leftPeek =
        (cs.prevMode & COVER_MODE_PEEK) != 0 && ps->commandTime < cs.modeStartTime + 200;
    float from[3];
    float startDist = minDist;
    if (inCover)
    {
        float base[3];
        Cover_GetCameraPos(ps, forward, right, up, from, base);
        if (!coverToCover)
            from[2] -= 35.0f;
    }
    else
    {
        Vec3Copy(ps->origin, from);
        if (!coverToCover)
        {
            from[2] += 35.0f;
            if (leftPeek)
                startDist = 80.0f;
        }
        else
        {
            from[2] += (ps->pm_flags & PMF_DUCKED) != 0 ? 48.0f : 65.0f;
        }
    }
    float start[3];
    float end[3];
    Vec3Mad(from, startDist, forward, start);
    Vec3Mad(from, maxDist, forward, end);

    trace_t trace;
    PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_COVER_BRUSH);
    if (Cover_HitCover(trace) && (cs.flags & COVER_MODE_DASH) == 0 && trace.normal[2] < 0.800000011920929)
    {
        trace_t clip;
        PM_playerTrace(pm, &clip, start, vec3_origin, vec3_origin, end, ps->clientNum, 0x10000);
        if ((double)trace.fraction - clip.fraction > 0.4000000059604645)
            return;
        float length = maxDist - minDist;
        if (coverToCover)
        {
            float delta[3];
            Vec3Sub(end, start, delta);
            length = Vec3Length(delta);
        }
        const float dist = length * trace.fraction;
        if (dist < 100.0f)
            return;
        float hitPos[3];
        Vec3Mad(start, dist, forward, hitPos);
        if (!inCover || Cover_IsDashTargetNew(pm, forward, trace.normal, hitPos))
        {
            // Down to the ground in front of that wall
            float above[3];
            Cover_StandPos(ps, hitPos, trace.normal, above);
            const float height = bgv.cover_dash_test_height_max.value;
            const float below[3] = { above[0], above[1], above[2] - height };
            trace_t ground;
            PM_playerTrace(pm, &ground, above, vec3_origin, vec3_origin, below, ps->clientNum, MASK_COVER_MOVE);
            if (Cover_Hit(ground))
            {
                const float groundPos[3] = { above[0], above[1],
                    (float)(above[2] - (double)height * ground.fraction) };
                float dir[3];
                Vec3Scale(trace.normal, -1.0f, dir);
                float normal[3];
                float nearestPos[3];
                if (Cover_HasGroundBetween(start, pm, groundPos) &&
                    Cover_FindSurface(groundPos, pm, dir, normal, nearestPos, 3, 0.5f, false) &&
                    !Cover_DashCollides(nearestPos, normal, pm, from))
                {
                    cs.cover_ex_flags |= COVER_EX_DASH_TARGET | COVER_EX_CAN_DASH;
                    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
                    Vec3Copy(normal, info->surfaceNormal);
                    Vec3Copy(nearestPos, info->nearestPos);
                    float viewForward[3];
                    Cover_ViewAxis(0.0f, ps, viewForward, nullptr, nullptr);
                    Cover_SetViewForward(info, viewForward);
                }
                else
                {
                    Cover_UpdateDashView(pm);
                }
            }
        }
    }

    if (((cs.flags & COVER_MODE_DASH) != 0 || !IsInCover(ps)) && !leftPeek)
        Cover_CheckRunsIntoWall(pm, forward);
    Cover_UpdateDashView(pm);
}

// ---- all of it, once a frame ----

// jb_mp_s: 0x101FCB60. True: a dash may be looked for.
static bool Cover_UpdateCurrentSurface(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    float oldNormal[3];
    Vec3Copy(cs.surfaceNormal, oldNormal);
    float pos[3];
    Vec3Copy(ps->origin, pos);
    if ((cs.flags & 0x2FE8) == 0) // leaves cover, dashes to another one, or gets up from a dash
        return true;

    cs.cover_ex_flags &= ~(COVER_EX_WALL | COVER_EX_WALL_DUCKED | COVER_EX_LOW_COVER);
    cs.flags &= 0xFFC0FFFF;
    if ((cs.flags & (COVER_MODE_DASH_FINISH | COVER_MODE_CORNER_TRANS | COVER_MODE_AIM_AROUND_CORNER |
                        COVER_MODE_AIM | COVER_MODE_PEEK | COVER_MODE_ENTER_COVER)) != 0)
        Cover_StandPos(ps, cs.nearestPos, cs.surfaceNormal, pos);
    if ((cs.flags & COVER_MODE_PEEK) == 0 || (cs.prevMode & COVER_MODE_AIM_AROUND_CORNER) == 0)
        Cover_CheckStandingWall(pm, pos);
    Cover_CheckLowCover(pm, pos);
    if ((cs.flags & COVER_MODE_ENTER_COVER) == 0)
        Cover_DuckForWall(ps);
    Cover_CheckDuckedWall(pm, pos);
    Cover_CheckEdges(pm, pos);
    Cover_CheckBlockedAhead(pm, pos);

    if ((cs.cover_ex_flags & COVER_EX_WALL) != 0 && (Cover_IsNearingEdge(ps) || Cover_IsNearingPeekEdge(ps)))
    {
        // jb_mp_s: 0x101F60E0
        const bool scanned = (cs.cover_ex_flags &
                                 (Cover_FacesRight(ps) ? COVER_EX_CORNER_SCAN_RIGHT : COVER_EX_CORNER_SCAN_LEFT)) != 0;
        if (!scanned || (cs.flags & 0x1BC0) != 0 ||
            (cs.cover_ex_flags & (COVER_EX_FORCED | COVER_EX_FORCED_ANY)) != 0)
        {
            Cover_FindCorners(pm, false);
            if ((cs.flags & (COVER_CORNERS | COVER_MUST_DUCK)) == 0 && (ps->pm_flags & PMF_DUCKED) == 0)
            {
                Cover_FindCorners(pm, true);
                if ((cs.flags & COVER_CORNERS) != 0)
                    Cover_DuckForWall(ps);
            }
        }
    }
    else
    {
        cs.flags &= ~COVER_CORNERS;
        cs.cover_ex_flags &= ~(COVER_EX_CORNER_SCAN | COVER_EX_CAN_TURN_CORNER);
    }
    if (!Cover_CheckConcaveCorner(pm))
        Cover_CheckOpenCorner(pm);

    if ((cs.flags & COVER_MODE_PEEK) != 0)
    {
        cs.cover_ex_flags &= ~COVER_EX_CAN_DASH;
        cs.flags &= ~COVER_COPLANAR_DASH;
    }
    const bool pushesToSide = Cover_PushesToSide(ps);
    if (pushesToSide)
        Cover_TestForCoplanarDashAvailable(pm);
    if (Vec3Dot(cs.surfaceNormal, oldNormal) < 0.9900000095367432)
        Cover_StandPos(ps, cs.nearestPos, cs.surfaceNormal, ps->origin);
    return !pushesToSide;
}

// jb_mp_s: 0x101FCB60
void Cover_UpdateSurfaceInfo(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CoverState &cs = ps->coverState;
    if (ps->pm_type == PM_UNKNOWN_10)
        return;
    if (IsInCover(ps))
    {
        if ((cs.flags & COVER_MODE_DASH) != 0 && (cs.flags & COVER_COPLANAR_DASH) == 0 &&
            !Cover_FindSurfaceAround(vec3_origin, pm))
            return;
        if (Cover_UpdateCurrentSurface(pm) &&
            ((pm->cmd.buttons & BUTTON_COVER_DASH) != 0 ||
                (Cover_GetBGInfo(ps)->pushFlags & COVER_PUSH_DASH) != 0 || bgv.dash_cover_to_cover.enabled))
            Cover_FindDashTarget(pm);
        return;
    }

    if ((cs.cover_ex_flags & COVER_EX_FORCED) == 0)
    {
        if (!Cover_FindSurfaceAround(vec3_origin, pm) && bgv.cover_dash_from1stperson_enabled.enabled)
            Cover_FindDashTarget(pm);
        return;
    }
    // The DLL has code here that tries any wall for COVER_EX_FORCED_ANY, but only after one was found: it never runs
    Cover_FindSurfaceAround(cs.force_cover_direction, pm);
}

} // namespace qos
