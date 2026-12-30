// Moving the capsule of a player through the world: sliding along what it hits and stepping up.

#include "bg_local.h"

#include <cstdlib>

namespace qos
{

using namespace bg_math;

constexpr int32_t MAX_CLIP_PLANES = 8;
constexpr double GROUND_FOLLOW_DISTANCE = 9.0;

// Sorts the planes by how much the velocity goes into them, the worst first. Returns how much that is, below 0 for
// into. PM_PermuteRestrictiveClipPlanes, jb_mp_s: 0x1041F030
static float PM_PermuteRestrictiveClipPlanes(const float *velocity, int32_t planeCount, const float (*planes)[3],
    int32_t *permutation)
{
    float parallel[MAX_CLIP_PLANES];
    for (int32_t i = 0; i < planeCount; ++i)
    {
        parallel[i] = Vec3Dot(planes[i], velocity);
        int32_t slot = i;
        while (slot > 0 && !(parallel[i] > parallel[permutation[slot - 1]]))
        {
            permutation[slot] = permutation[slot - 1];
            --slot;
        }
        permutation[slot] = i;
    }
    return parallel[permutation[0]];
}

// jb_mp_s: 0x1041F1E0
bool PM_SlideMove(pmove_t *pm, pml_t *pml, bool gravity)
{
    playerState_t *const ps = pm->ps;
    float primal_velocity[3];
    float endVelocity[3];
    Vec3Copy(ps->velocity, primal_velocity);
    Vec3Copy(ps->velocity, endVelocity);
    if (gravity)
    {
        endVelocity[2] = (float)(ps->velocity[2] - (double)(float)ps->gravity * pml->frametime);
        ps->velocity[2] = (float)(((double)ps->velocity[2] + endVelocity[2]) * 0.5);
        primal_velocity[2] = endVelocity[2];
        if (pml->groundPlane)
            PM_ClipVelocity(ps->velocity, pml->groundTrace.normal, ps->velocity);
    }

    float time_left = pml->frametime;
    float planes[MAX_CLIP_PLANES][3];
    int32_t numplanes = 0;
    if (pml->groundPlane)
        Vec3Copy(pml->groundTrace.normal, planes[numplanes++]);
    Vec3NormalizeTo(ps->velocity, planes[numplanes++]);

    int32_t bumpcount;
    for (bumpcount = 0; bumpcount < 4; ++bumpcount)
    {
        float end[3];
        Vec3Mad(ps->origin, time_left, ps->velocity, end);
        trace_t trace;
        PM_playerTrace(pm, &trace, ps->origin, pm->mins, pm->maxs, end, ps->clientNum, pm->tracemask);
        if (trace.allsolid)
        {
            ps->velocity[2] = 0.0f;
            return true;
        }
        if (trace.fraction > 0.0f)
            Vec3Lerp(ps->origin, end, trace.fraction, ps->origin);
        if (trace.fraction == 1.0f)
            break;

        PM_AddTouchEnt(pm, Trace_GetEntityHitId(&trace));
        time_left = (float)((double)time_left - (double)trace.fraction * time_left);
        if (numplanes >= MAX_CLIP_PLANES)
        {
            Vec3Clear(ps->velocity);
            return true;
        }

        // The same plane again: nudge the velocity away from it
        int32_t i;
        for (i = 0; i < numplanes; ++i)
        {
            if (Vec3Dot(trace.normal, planes[i]) > 0.9990000128746033)
            {
                PM_ClipVelocity(ps->velocity, trace.normal, ps->velocity);
                Vec3Add(trace.normal, ps->velocity, ps->velocity);
                break;
            }
        }
        if (i < numplanes)
            continue;
        Vec3Copy(trace.normal, planes[numplanes++]);

        int32_t permutation[MAX_CLIP_PLANES];
        const float into = PM_PermuteRestrictiveClipPlanes(ps->velocity, numplanes, planes, permutation);
        if (into >= 0.1000000014901161)
            continue;
        if (-into > pml->impactSpeed)
            pml->impactSpeed = -into;

        const float *const first = planes[permutation[0]];
        float clipVelocity[3];
        float endClipVelocity[3];
        PM_ClipVelocity(ps->velocity, first, clipVelocity);
        PM_ClipVelocity(endVelocity, first, endClipVelocity);
        for (int32_t j = 1; j < numplanes; ++j)
        {
            const float *const second = planes[permutation[j]];
            if (Vec3Dot(clipVelocity, second) >= 0.1000000014901161)
                continue;
            PM_ClipVelocity(clipVelocity, second, clipVelocity);
            PM_ClipVelocity(endClipVelocity, second, endClipVelocity);
            if (Vec3Dot(clipVelocity, first) >= 0.0f)
                continue;

            // Back into the first one: go along the edge between them
            float dir[3];
            Vec3Cross(first, second, dir);
            Vec3Normalize(dir);
            Vec3Scale(dir, Vec3Dot(dir, ps->velocity), clipVelocity);
            Vec3Scale(dir, Vec3Dot(dir, endVelocity), endClipVelocity);
            for (int32_t k = 1; k < numplanes; ++k)
            {
                if (k != j && Vec3Dot(clipVelocity, planes[permutation[k]]) < 0.1000000014901161)
                {
                    Vec3Clear(ps->velocity);
                    return true;
                }
            }
        }
        Vec3Copy(clipVelocity, ps->velocity);
        Vec3Copy(endClipVelocity, endVelocity);
    }

    if (gravity)
        Vec3Copy(endVelocity, ps->velocity);
    // Knocked back, or just landed: what is hit does not change the velocity
    if (ps->pm_time)
        Vec3Copy(primal_velocity, ps->velocity);
    return bumpcount != 0;
}

// jb_mp_s: 0x1041F110. Takes the move back when the body would not fit; false then.
bool PM_VerifyPronePosition(pmove_t *pm, const float *fallbackOrigin, const float *fallbackVelocity)
{
    playerState_t *const ps = pm->ps;
    if ((ps->pm_flags & PMF_PRONE) == 0)
        return true;
    if (BG_CheckProne(ps->clientNum, ps->origin, playerMaxs[0], 30.0f, ps->proneDirection, &ps->fTorsoPitch,
            &ps->fWaistPitch, true, true, true, pm->handler, 66.0f))
        return true;
    Vec3Copy(fallbackOrigin, ps->origin);
    Vec3Copy(fallbackVelocity, ps->velocity);
    return false;
}

// Slows down for a step and moves the bobbing on with it.
static void PM_StepEffects(pmove_t *pm, pml_t *pml, const float *start_o, const float *down_o, float stepSize)
{
    playerState_t *const ps = pm->ps;
    const float rise = (float)((double)ps->origin[2] - down_o[2]);
    if (std::fabs(rise) <= 0.5f)
        return;
    int32_t delta = (int32_t)std::lrint(rise + 9.313225746154785e-10);
    if (!delta)
        return;
    const float height = std::fabs((float)((double)ps->origin[2] - start_o[2]));
    const float speedScale = (float)((1.0 - (double)height / stepSize) * 0.800000011920929 + 0.199999988079071);
    Vec3Scale(ps->velocity, speedScale, ps->velocity);

    delta = std::abs(delta);
    if (delta <= 3 || ps->groundEntityNum == ENTITYNUM_NONE || !PM_ShouldMakeFootsteps(pm))
        return;
    delta /= 2;
    if (delta > 4)
        delta = 4;
    const float bobMove = (float)((float)delta * 1.25 + 7.0);
    const int32_t oldBobCycle = ps->bobCycle;
    ps->bobCycle = (uint8_t)(int32_t)((double)bobMove + (float)oldBobCycle);
    PM_FootstepEvent(pm, pml, oldBobCycle, ps->bobCycle, true);
}

// jb_mp_s: 0x10420080
void PM_StepSlideMove(pmove_t *pm, pml_t *pml, bool gravity)
{
    playerState_t *const ps = pm->ps;
    bool hadGround = false;
    bool jumping = false;
    if ((ps->pm_flags & PMF_TRAVERSING) != 0)
        Jump_ClearState(ps);
    else if (pml->groundPlane)
        hadGround = true;
    else if ((ps->pm_flags & PMF_JUMPING) != 0 && ps->pm_time)
        Jump_ClearState(ps);

    float start_o[3];
    float start_v[3];
    Vec3Copy(ps->origin, start_o);
    Vec3Copy(ps->velocity, start_v);
    const bool bumped = PM_SlideMove(pm, pml, gravity);

    float stepSize = (ps->pm_flags & PMF_PRONE) != 0 ? 10.0f : 18.0f;
    if (ps->groundEntityNum == ENTITYNUM_NONE)
    {
        if ((ps->pm_flags & PMF_JUMPING) != 0 && ps->pm_time)
            Jump_ClearState(ps);
        if (bumped && (ps->pm_flags & PMF_JUMPING) != 0 && Jump_GetStepHeight(ps, start_o, &stepSize))
        {
            if (stepSize < 1.0f)
                return;
            jumping = true;
        }
        if (!jumping && ((ps->pm_flags & PMF_TRAVERSING) == 0 || ps->velocity[2] <= 0.0f))
            return;
    }

    float down_o[3];
    float down_v[3];
    Vec3Copy(ps->origin, down_o);
    Vec3Copy(ps->velocity, down_v);
    const float downDelta[2] = { down_o[0] - start_o[0], down_o[1] - start_o[1] };

    // Up, and the same move from there
    trace_t trace;
    float point[3];
    float stepAmount = 0.0f;
    if (bumped || (pml->groundPlane && pml->groundTrace.normal[2] < 0.8999999761581421))
    {
        const float up = (float)(stepSize + 1.0);
        Vec3Copy(start_o, point);
        point[2] = (float)((double)start_o[2] + up);
        PM_playerTrace(pm, &trace, start_o, pm->mins, pm->maxs, point, ps->clientNum, pm->tracemask);
        stepAmount = (float)((double)trace.fraction * up - 1.0);
        if (stepAmount >= 1.0f)
        {
            Vec3Set(ps->origin, point[0], point[1], (float)((double)start_o[2] + stepAmount));
            Vec3Copy(start_v, ps->velocity);
            PM_SlideMove(pm, pml, gravity);
        }
        else
        {
            stepAmount = 0.0f;
        }
    }

    // And down again
    if (hadGround || stepAmount != 0.0f)
    {
        Vec3Copy(ps->origin, point);
        point[2] = (float)((double)point[2] - stepAmount);
        if (hadGround)
            point[2] = (float)(point[2] - GROUND_FOLLOW_DISTANCE);
        PM_playerTrace(pm, &trace, ps->origin, pm->mins, pm->maxs, point, ps->clientNum, pm->tracemask);
        // Not onto another player, and not onto something steep
        const bool onPlayer = trace.hitType == TRACE_HITTYPE_ENTITY && trace.hitId < com_playerSlots;
        if (onPlayer || (trace.fraction < 1.0f && !trace.walkable && trace.normal[2] < 0.3f))
        {
            Vec3Copy(down_o, ps->origin);
            Vec3Copy(down_v, ps->velocity);
            return;
        }
        if (trace.fraction < 1.0f)
        {
            Vec3Lerp(ps->origin, point, trace.fraction, ps->origin);
            PM_ProjectVelocity(ps->velocity, trace.normal, ps->velocity);
        }
        else if (stepAmount != 0.0f)
        {
            ps->origin[2] = (float)((double)ps->origin[2] - stepAmount);
        }
    }

    // The step has to be further than the move without it
    const float stepDelta[2] = { ps->origin[0] - start_o[0], ps->origin[1] - start_o[1] };
    if (Vec2Dot(downDelta, start_v) + 0.004999999888241291 >= Vec2Dot(stepDelta, start_v) ||
        (jumping && Jump_IsPlayerAboveMax(ps)))
    {
        Vec3Copy(down_o, ps->origin);
        Vec3Copy(down_v, ps->velocity);
        if (hadGround)
        {
            Vec3Copy(ps->origin, point);
            point[2] = (float)(point[2] - GROUND_FOLLOW_DISTANCE);
            PM_playerTrace(pm, &trace, ps->origin, pm->mins, pm->maxs, point, ps->clientNum, pm->tracemask);
            if (trace.fraction < 1.0f)
            {
                Vec3Lerp(ps->origin, point, trace.fraction, ps->origin);
                PM_ClipVelocity(ps->velocity, trace.normal, ps->velocity);
            }
        }
    }
    if (jumping && (float)((double)ps->origin[2] - down_o[2]) > 0.0f)
        Jump_ClampVelocity(ps);

    if (hadGround && ps->pm_type < PM_DEAD && PM_VerifyPronePosition(pm, start_o, start_v))
        PM_StepEffects(pm, pml, start_o, down_o, stepSize);
}

} // namespace qos
