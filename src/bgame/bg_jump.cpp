// Jumping, and the slower movement after it.

#include "bg_local.h"

namespace qos
{

using namespace bg_math;

void Jump_ClearState(playerState_t *ps)
{
    ps->pm_flags &= ~PMF_JUMPING;
    ps->jumpOriginZ = 0.0f;
}

// jb_mp_s: 0x101DB230. Also after going prone.
void Jump_ActivateSlowdown(playerState_t *ps)
{
    if (!ps->pm_time)
    {
        ps->pm_flags |= PMF_JUMPING;
        ps->pm_time = BG_GetPlayerJumpSlowdownTime(ps);
    }
}

// How much lower a second jump is. jb_mp_s: 0x101DAF10
static float Jump_GetLandFactor(const playerState_t *ps)
{
    if (!BG_GetPlayerJumpSlowdownEnable(ps))
        return 1.0f;
    const float factor = BG_GetPlayerJumpJumpFactor(ps);
    const int32_t slowdownTime = BG_GetPlayerJumpSlowdownTime(ps) - BG_GetPlayerJumpSlowdownTimeFull(ps);
    if (ps->pm_time >= slowdownTime)
        return factor;
    return (float)(1.0 / (float)slowdownTime * ((factor - 1.0) * (float)ps->pm_time) + 1.0);
}

// jb_mp_s: 0x101DB550
float Jump_ReduceFriction(playerState_t *ps)
{
    if (ps->pm_time > BG_GetPlayerJumpSlowdownTime(ps))
    {
        Jump_ClearState(ps);
        return 1.0f;
    }
    if (!BG_GetPlayerJumpSlowdownEnable(ps))
        return 1.0f;
    const float friction = BG_GetPlayerJumpSlowdownFriction(ps);
    const int32_t slowdownTime = BG_GetPlayerJumpSlowdownTime(ps) - BG_GetPlayerJumpSlowdownTimeFull(ps);
    if (ps->pm_time >= slowdownTime)
        return friction;
    return (float)(1.0 / (float)slowdownTime * ((friction - 1.0) * (float)ps->pm_time) + 1.0);
}

// jb_mp_s: 0x101DB0F0
void Jump_ApplySlowdown(playerState_t *ps)
{
    float scale = 1.0f;
    if (ps->pm_time > BG_GetPlayerJumpSlowdownTime(ps))
    {
        Jump_ClearState(ps);
        scale = BG_GetPlayerJumpSlowdownVelocity(ps);
    }
    else if (!ps->pm_time)
    {
        if (ps->jumpOriginZ + 18.0 > ps->origin[2])
        {
            ps->pm_time = BG_GetPlayerJumpSlowdownTime(ps);
            scale = BG_GetPlayerJumpSlowdownVelocity(ps);
        }
        else
        {
            ps->pm_time = BG_GetPlayerJumpHigherSlowdownTime(ps);
            scale = BG_GetPlayerJumpHigherSlowdownVelocity(ps);
        }
    }

    if (BG_GetPlayerJumpSlowdownEnable(ps))
        Vec3Scale(ps->velocity, scale, ps->velocity);
}

// jb_mp_s: 0x101DB270
bool Jump_IsPlayerAboveMax(const playerState_t *ps)
{
    return ps->origin[2] >= (double)ps->jumpOriginZ + BG_GetPlayerJumpHeight(ps);
}

// jb_mp_s: 0x101DB2C0
bool Jump_GetStepHeight(const playerState_t *ps, const float *origin, float *stepSize)
{
    const float top = (float)((double)ps->jumpOriginZ + BG_GetPlayerJumpHeight(ps));
    if (top <= origin[2])
        return false;
    *stepSize = bgv.jump_stepSize.value;
    if ((double)*stepSize + origin[2] > top)
        *stepSize = (float)((double)top - origin[2]);
    return true;
}

// jb_mp_s: 0x101DB4B0
void Jump_ClampVelocity(playerState_t *ps)
{
    const float heightDiff = (float)((double)ps->jumpOriginZ + BG_GetPlayerJumpHeight(ps) - ps->origin[2]);
    if (heightDiff >= 0.1f)
    {
        const float newZVel = std::sqrt((float)((float)ps->gravity * (heightDiff * 2.0)));
        if (ps->velocity[2] > newZVel)
            ps->velocity[2] = newZVel;
    }
    else
    {
        ps->velocity[2] = 0.0f;
    }
}

// jb_mp_s: 0x101DB390
static void Jump_Start(pmove_t *pm, pml_t *pml, float height)
{
    playerState_t *const ps = pm->ps;
    float velocitySqrd = (float)((float)ps->gravity * (height * 2.0));
    if ((ps->pm_flags & PMF_JUMPING) != 0 && ps->pm_time <= BG_GetPlayerJumpSlowdownTime(ps))
        velocitySqrd = velocitySqrd / Jump_GetLandFactor(ps);

    pml->walking = 0;
    pml->groundPlane = 0;
    pml->almostGroundPlane = 0;

    ps->groundEntityNum = ENTITYNUM_NONE;
    ps->jumpTime = pm->cmd.serverTime;
    ps->jumpOriginZ = ps->origin[2];
    ps->velocity[2] = std::sqrt(velocitySqrd);
    ps->pm_flags = (ps->pm_flags & ~(PMF_TIME_HARDLANDING | PMF_TIME_KNOCKBACK)) | PMF_JUMPING;
    ps->pm_time = 0;
    ps->sprintState.sprintButtonUpRequired = 0;
    ps->aimSpreadScale = ps->aimSpreadScale + BG_GetPlayerJumpSpreadAdd(ps);
    if (ps->aimSpreadScale > 255.0f)
        ps->aimSpreadScale = 255.0f;
}

// jb_mp_s: 0x101DB5A0
static void Jump_AddSurfaceEvent(playerState_t *ps, const pml_t *pml)
{
    if ((ps->pm_flags & PMF_TRAVERSING) != 0)
    {
        BG_AddEvent(ps, EV_JUMP, SURF_TYPE_WOOD);
        return;
    }
    const int32_t surfaceType = PM_GroundSurfaceType(pml);
    if (surfaceType)
        BG_AddEvent(ps, EV_JUMP, (uint8_t)surfaceType);
}

// jb_mp_s: 0x101DB730. Away from a ladder or pipe, in the direction of the view.
static void Jump_PushOffLadder(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    ps->velocity[2] = (float)(ps->velocity[2] * 0.75);

    float pushOffDir[3] = { pml->forward[0], pml->forward[1], 0.0f };
    Vec3Normalize(pushOffDir);
    float ladderNormal[3];
    YawVector(ps->travState.yaw, ladderNormal);
    ladderNormal[2] = 0.0f;

    if (Vec3Dot(pml->forward, ladderNormal) < 0.0f)
    {
        // Looking at the ladder: push the other way
        const double reflect = Vec3Dot(pushOffDir, ladderNormal) * -2.0;
        Vec3Mad(pushOffDir, reflect, ladderNormal, pushOffDir);
        Vec3Normalize(pushOffDir);
    }

    ps->velocity[0] = pushOffDir[0] * bgv.jump_ladderPushVel.value;
    ps->velocity[1] = pushOffDir[1] * bgv.jump_ladderPushVel.value;

    Traversal_Abort(pm);

    // 16 units clear of it
    const float distance = (float)(1.0 - playerMins[0]);
    float end[3];
    Vec3Mad(ps->origin, distance, ladderNormal, end);
    trace_t trace;
    PM_playerTrace(pm, &trace, ps->origin, pm->mins, pm->maxs, end, ps->clientNum, pm->tracemask);
    Vec3Mad(ps->origin, (float)((double)trace.fraction * distance), ladderNormal, ps->origin);
}

// jb_mp_s: 0x101DBB30
bool Jump_Check(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);

    if (pm->cmd.serverTime - ps->jumpTime < 500)
        return false;
    if ((ps->pm_flags & PMF_RESPAWNED) != 0)
        return false;
    if ((ps->pm_flags & PMF_TRAVERSING) != 0 && !Traversal_CanJumpOff(ps, localClientNum))
        return false;
    if ((ps->pm_flags & PMF_MOVING_BODY) != 0 || ps->pm_type >= PM_DEAD)
        return false;
    if ((pm->cmd.buttons & BUTTON_COVER) != 0 || PM_GetEffectiveStance(ps) != PM_STANCE_STAND)
        return false;

    const bool pressed = (pm->cmd.buttons & BUTTON_JUMP) != 0;
    const bool wasPressed = (pm->oldcmd.buttons & BUTTON_JUMP) != 0;
    if ((ps->pm_flags & PMF_TRAVERSING) != 0)
    {
        // Off a ladder when the button is let go
        if (!wasPressed)
            return false;
        if (pressed)
        {
            pm->cmd.buttons &= ~BUTTON_JUMP;
            return false;
        }
    }
    else
    {
        if (!pressed)
            return false;
        if (wasPressed)
        {
            pm->cmd.buttons &= ~BUTTON_JUMP;
            return false;
        }
    }

    Jump_Start(pm, pml, BG_GetPlayerJumpHeight(ps));
    Jump_AddSurfaceEvent(ps, pml);
    if ((ps->pm_flags & PMF_TRAVERSING) != 0)
        Jump_PushOffLadder(pm, pml);
    BG_AnimScriptEvent(ps, pm->cmd.forwardmove < 0 ? ANIM_ET_JUMPBK : ANIM_ET_JUMP, false, true);
    return true;
}

} // namespace qos
