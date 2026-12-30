// Player movement: the order of work of one user command, and walking, falling, flying, stances and view angles.

#include "bg_local.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

const float playerMins[3] = { -15.0f, -15.0f, 0.0f };
const float playerMaxs[3] = { 15.0f, 15.0f, 70.0f };

BGFallMotionBlur bg_fallMotionBlur;

static PmoveHandler g_pmoveHandlers[PMOVE_HANDLER_COUNT];

void BG_SetPmoveHandler(int32_t handler, const PmoveHandler &functions)
{
    g_pmoveHandlers[handler] = functions;
}

const PmoveHandler &BG_GetPmoveHandler(int32_t handler)
{
    return g_pmoveHandlers[handler];
}

// ---- traces and touched entities ----

// jb_mp_s: 0x101DC750
int32_t PM_GetEffectiveStance(const playerState_t *ps)
{
    if (ps->viewHeightTarget == 40)
        return PM_STANCE_CROUCH;
    return ps->viewHeightTarget == 11 ? PM_STANCE_PRONE : PM_STANCE_STAND;
}

// jb_mp_s: 0x101DC770
void PM_AddTouchEnt(pmove_t *pm, int32_t entityNum)
{
    if (entityNum == ENTITYNUM_WORLD || pm->numtouch == MAX_TOUCH_ENTS)
        return;
    for (int32_t i = 0; i < pm->numtouch; ++i)
    {
        if (pm->touchents[i] == entityNum)
            return;
    }
    pm->touchents[pm->numtouch++] = entityNum;
}

// jb_mp_s: 0x101DC7B0
void PM_trace(pmove_t *pm, trace_t *results, const float *start, const float *mins, const float *maxs,
    const float *end, int32_t passEntityNum, uint32_t contentMask)
{
    g_pmoveHandlers[pm->handler].trace(results, start, mins, maxs, end, passEntityNum, contentMask);
}

// jb_mp_s: 0x101DCA30
void PM_playerTrace(pmove_t *pm, trace_t *results, const float *start, const float *mins, const float *maxs,
    const float *end, int32_t passEntityNum, uint32_t contentMask)
{
    PM_trace(pm, results, start, mins, maxs, end, passEntityNum, contentMask);
    if (results->startsolid && (results->contents & CONTENTS_BODY) != 0)
    {
        PM_AddTouchEnt(pm, Trace_GetEntityHitId(results));
        pm->tracemask &= ~CONTENTS_BODY;
        PM_trace(pm, results, start, mins, maxs, end, passEntityNum, contentMask & ~CONTENTS_BODY);
    }
}

// ---- velocity ----

// jb_mp_s: 0x101E03D0
void PM_ClipVelocity(const float *in, const float *normal, float *out)
{
    const float into = Vec3Dot(in, normal);
    const double backoff = -(float)(into - std::fabs(into) * 0.001000000047497451);
    Vec3Mad(in, backoff, normal, out);
}

// jb_mp_s: 0x101DDB60
void PM_ProjectVelocity(const float *in, const float *normal, float *out)
{
    const float speedSqXY = Vec2Dot(in, in);
    if (std::fabs(normal[2]) < 0.005f || speedSqXY == 0.0f)
    {
        Vec3Copy(in, out);
        return;
    }
    const float newZ = (float)(-((double)normal[1] * in[1] + (double)normal[0] * in[0]) / normal[2]);
    const float speedSq = (float)((double)in[2] * in[2] + speedSqXY);
    const float newSpeedSq = (float)((double)newZ * newZ + speedSqXY);
    const float scale = std::sqrt((float)((double)speedSq / newSpeedSq));
    // Uphill it only slows down
    if (scale < 1.0f || newZ < 0.0f || in[2] > 0.0f)
    {
        const float x = in[0];
        const float y = in[1];
        out[0] = x * scale;
        out[1] = y * scale;
        out[2] = newZ * scale;
    }
}

// jb_mp_s: 0x101E01A0. The DLL also prints "Velocity change: %f to %f" here and after other changes of a velocity when
// velocity[1] rises above 400 by more than 80 in one step; that leftover debug print is not here.
void PM_Friction(playerState_t *ps, pml_t *pml)
{
    float vec[3];
    Vec3Copy(ps->velocity, vec);
    if (pml->walking)
        vec[2] = 0.0f;
    const float speed = Vec3Length(vec);
    if (speed < 1.0f)
    {
        Vec3Clear(ps->velocity);
        return;
    }

    float drop = 0.0f;
    if (pml->walking && (pml->groundTrace.surfaceFlags & SURF_SLICK) == 0 &&
        (ps->pm_flags & PMF_TIME_KNOCKBACK) == 0)
    {
        float control = bgv.stopspeed.value > speed ? bgv.stopspeed.value : speed;
        if ((ps->pm_flags & PMF_TIME_HARDLANDING) != 0)
            control = (float)(control * 0.300000011920929);
        else if ((ps->pm_flags & PMF_JUMPING) != 0)
            control = (float)((double)Jump_ReduceFriction(ps) * control);
        drop = (float)((double)bgv.friction.value * control * pml->frametime);
    }
    if (ps->pm_type == PM_SPECTATOR)
        drop = (float)(speed * 5.0 * pml->frametime + drop);

    float newspeed = speed - drop;
    if (newspeed < 0.0f)
        newspeed = 0.0f;
    Vec3Scale(ps->velocity, newspeed / speed, ps->velocity);
}

// jb_mp_s: 0x101DFFF0. Whether the player would turn too far away from where he went before.
static bool PM_CheckInertia(const playerState_t *ps, const float *wishdir, float accelspeed)
{
    const float velocity[2] = { (float)((double)wishdir[0] * accelspeed + ps->velocity[0]),
        (float)((double)wishdir[1] * accelspeed + ps->velocity[1]) };
    const float lengths = std::sqrt((float)((double)Vec2Dot(velocity, velocity) *
        Vec2Dot(ps->oldVelocity, ps->oldVelocity)));
    const float dot = Vec2Dot(ps->oldVelocity, velocity);
    if (dot >= (float)((double)bgv.inertiaAngle.value * lengths))
        return false;
    if (bgv.inertiaDebug.enabled)
    {
        BG_Printf("angle is %f (oldVel is (%f,%f), vel is (%f, %f))\n", dot / lengths, ps->oldVelocity[0],
            ps->oldVelocity[1], velocity[0], velocity[1]);
        BG_Printf("clamping acceleration from %f to %f\n", accelspeed, bgv.inertiaMax.value);
    }
    return true;
}

// jb_mp_s: 0x101E06C0
static float PM_LimitAccelByInertia(const playerState_t *ps, float accelspeed, const float *wishdir)
{
    if (ps->pm_type != PM_NOCLIP && bgv.inertiaMax.value < accelspeed &&
        Vec2Dot(ps->oldVelocity, ps->oldVelocity) >= 0.0001 && PM_CheckInertia(ps, wishdir, accelspeed))
        return bgv.inertiaMax.value;
    return accelspeed;
}

// jb_mp_s: 0x101E0D20
void PM_Accelerate(playerState_t *ps, const pml_t *pml, const float *wishdir, float wishspeed, float accel)
{
    if ((ps->pm_flags & PMF_TRAVERSING) != 0)
    {
        float push[3];
        for (int32_t i = 0; i < 3; ++i)
            push[i] = (float)((double)wishdir[i] * wishspeed - ps->velocity[i]);
        const float pushLen = Vec3Normalize(push);
        float canPush = (float)((double)pml->frametime * accel * wishspeed);
        if (canPush > pushLen)
            canPush = pushLen;
        Vec3Mad(ps->velocity, canPush, push, ps->velocity);
        return;
    }

    const float addspeed = (float)((double)wishspeed - Vec3Dot(ps->velocity, wishdir));
    if (addspeed <= 0.0f)
        return;
    const float stopSpeed = BG_GetPlayerStopSpeed(ps);
    const float control = stopSpeed > wishspeed ? stopSpeed : wishspeed;
    float accelspeed = (float)((double)pml->frametime * accel * control);
    if (accelspeed > addspeed)
        accelspeed = addspeed;
    accelspeed = PM_LimitAccelByInertia(ps, accelspeed, wishdir);
    Vec3Mad(ps->velocity, accelspeed, wishdir, ps->velocity);
}

// ---- wanted speed ----

// jb_mp_s: 0x101DC8F0
float PM_CmdScaleForStance(const pmove_t *pm)
{
    constexpr double PRONE_SCALE = 0.1500000059604645;

    const playerState_t *const ps = pm->ps;
    const float crouchScale = BG_GetPlayerCrouchSpeedScale();
    if (ps->viewHeightLerpTime)
    {
        const float lerp = (float)((float)(pm->cmd.serverTime - ps->viewHeightLerpTime) / 400.0);
        if (ps->viewHeightLerpTarget == 11 && lerp > 0.0f)
        {
            const double frac = std::min(lerp, 1.0f);
            return (float)((1.0 - frac) * crouchScale + frac * PRONE_SCALE);
        }
        if (ps->viewHeightLerpTarget == 40 && !ps->viewHeightLerpDown && lerp > 0.0f)
        {
            const double frac = std::min(lerp, 1.0f);
            return (float)((1.0 - frac) * PRONE_SCALE + frac * crouchScale);
        }
    }
    if (ps->viewHeightTarget == 40)
        return crouchScale;
    return ps->viewHeightTarget == 11 ? 0.15f : 1.0f;
}

// jb_mp_s: 0x101DD580. alwaysRun: the run speed even while the player walks (the movement in cover).
float PM_CmdScale_Walk(pmove_t *pm, const usercmd_t *cmd, bool alwaysRun)
{
    const playerState_t *const ps = pm->ps;
    const int32_t forwardmove = cmd->forwardmove;
    const int32_t rightmove = cmd->rightmove;
    const bool proneAiming = (ps->pm_flags & PMF_PRONE) != 0 && ps->fWeaponPosFrac > 0.0f;

    const float total = std::sqrt((float)(forwardmove * forwardmove + rightmove * rightmove));
    // The back speed is the dvar's here, not the player type's
    const float forward = std::fabs(forwardmove < 0
        ? (float)((double)bgv.player_backSpeedScale.value * forwardmove) : (float)forwardmove);
    const float right = std::fabs((float)((double)rightmove * BG_GetPlayerStrafeSpeedScale(ps)));
    const float max = (float)((double)forward - right) < 0.0f ? right : forward;
    if (max == 0.0f)
        return 0.0f;

    float scale = (float)((double)(float)ps->speed * max / (total * 127.0));
    const bool walking = (ps->pm_flags & PMF_WALKING) != 0;
    if (walking || ps->leanf != 0.0f || proneAiming)
        scale = (float)((double)(alwaysRun ? BG_GetPlayerRunSpeedScale() : BG_GetPlayerWalkSpeedScale()) * scale);
    else
        scale = (float)((double)BG_GetPlayerRunSpeedScale() * scale);

    // The sprint speed is the dvar's too
    if ((ps->pm_flags & PMF_SPRINTING) != 0)
        scale = (float)((double)bgv.player_sprintSpeedScale.value * scale);
    if ((ps->pm_flags & PMF_MOVING_BODY) != 0)
        scale = (float)((double)bgv.movebody_speed_scale.value * scale);

    if (ps->pm_type == PM_NOCLIP)
        scale = scale * 3.0f;
    else if (ps->pm_type == PM_UFO)
        scale = scale * 6.0f;
    else
        scale = (float)((double)PM_CmdScaleForStance(pm) * scale);

    if (ps->weapon)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef(ps->weapon);
        if (weapDef->moveSpeedScale > 0.0f && !walking && !proneAiming)
            scale = (float)((double)weapDef->moveSpeedScale * scale);
        else if (weapDef->adsMoveSpeedScale > 0.0f)
            scale = (float)((double)(alwaysRun ? weapDef->moveSpeedScale : weapDef->adsMoveSpeedScale) * scale);
    }

    if ((ps->pm_flags & PMF_SHELLSHOCKED) != 0 && BG_GetShellshockParms(ps->shellshockIndex)->affectsMovement)
        scale = (float)(scale * 0.4000000059604645);
    scale = (float)((double)ps->moveSpeedScaleMultiplier * scale);
    if ((ps->perks & 0x2000000) != 0) // endurance
        scale = (float)((double)bgv.perk_enduranceSpeedScale.value * scale);
    return scale;
}

// The part that PM_CmdScale (0x101DD8A0) and the version for a free direction (0x101DD9D0) share.
static float PM_CmdScale_Free(const playerState_t *ps, float forward, float right, float up)
{
    const float max = std::max({ std::fabs(forward), std::fabs(right), std::fabs(up) });
    if (max == 0.0f)
        return 0.0f;
    const float total = std::sqrt((float)((double)right * right + (double)forward * forward + (double)up * up));
    float scale = (float)((double)(float)ps->speed * max / (total * 127.0));
    const bool walking = (ps->pm_flags & PMF_WALKING) != 0 || ps->leanf != 0.0f;
    scale = (float)((double)(walking ? BG_GetPlayerWalkSpeedScale() : BG_GetPlayerRunSpeedScale()) * scale);
    if (ps->pm_type == PM_NOCLIP)
        scale = scale * 3.0f;
    if (ps->pm_type == PM_UFO)
        scale = scale * 6.0f;
    if (ps->pm_type == PM_SPECTATOR)
        scale = (float)((double)bgv.player_spectateSpeedScale.value * scale);
    return scale;
}

static float PM_CmdScale(const playerState_t *ps, const usercmd_t *cmd)
{
    return PM_CmdScale_Free(ps, cmd->forwardmove, cmd->rightmove, 0.0f);
}

// How much a hit slows the player down; it wears off with damageTimer.
float PM_DamageScale_Walk(int32_t damageTimer)
{
    const float maxTime = bgv.player_dmgtimer_maxTime.value;
    if (!damageTimer || maxTime == 0.0f)
        return 1.0f;
    return (float)((double)(float)(-bgv.player_dmgtimer_minScale.value / (double)maxTime) * (float)damageTimer + 1.0);
}

void PM_DropDamageTimer(playerState_t *ps, const pml_t *pml)
{
    ps->damageTimer -= (int32_t)(pml->frametime * 1000.0);
    if (ps->damageTimer <= 0)
        ps->damageTimer = 0;
}

// jb_mp_s: 0x101DCAF0. The speed that the player would reach; for the animation and the bobbing.
static float PM_GetMaxMoveSpeed(const pmove_t *pm, bool walking, bool sprinting)
{
    const playerState_t *const ps = pm->ps;
    const int32_t forwardmove = pm->cmd.forwardmove;
    const int32_t rightmove = pm->cmd.rightmove;
    float speed = (float)ps->speed;
    if (forwardmove)
    {
        if (rightmove)
        {
            const double strafe = (BG_GetPlayerStrafeSpeedScale(ps) - 1.0) * 0.75 + 1.0;
            speed = (float)((strafe + 1.0) * 0.5 * speed);
            if (forwardmove < 0)
                speed = (float)((BG_GetPlayerBackSpeedScale(ps) + 1.0) * 0.5 * speed);
        }
        else if (forwardmove < 0)
        {
            speed = (float)((double)BG_GetPlayerBackSpeedScale(ps) * speed);
        }
    }
    else if (rightmove)
    {
        speed = (float)(((BG_GetPlayerStrafeSpeedScale(ps) - 1.0) * 0.75 + 1.0) * speed);
    }

    float gaitScale;
    if (walking)
        gaitScale = BG_GetPlayerWalkSpeedScale();
    else if (sprinting)
        gaitScale = BG_GetPlayerSprintSpeedScale(ps);
    else
        gaitScale = BG_GetPlayerRunSpeedScale();
    speed = (float)((double)gaitScale * speed);

    if (ps->weapon)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef(ps->weapon);
        if (weapDef->moveSpeedScale > 0.0f && (ps->pm_flags & PMF_WALKING) == 0)
            speed = (float)((double)weapDef->moveSpeedScale * speed);
        else if (weapDef->adsMoveSpeedScale > 0.0f)
        {
            const bool inCover = (ps->coverState.flags & COVER_IN_COVER) != 0;
            speed = (float)((double)(inCover ? weapDef->moveSpeedScale : weapDef->adsMoveSpeedScale) * speed);
        }
    }
    return (float)((double)(float)((double)PM_CmdScaleForStance(pm) * speed) * ps->moveSpeedScaleMultiplier);
}

// ---- sprinting ----

bool PM_IsSprinting(const playerState_t *ps)
{
    return ps->sprintState.lastSprintStart &&
        ps->sprintState.lastSprintStart > ps->sprintState.lastSprintEnd;
}

static int32_t BG_GetMaxSprintTime(const playerState_t *ps)
{
    return (int32_t)(BG_GetWeaponDef(ps->weapon)->sprintDurationScale * (BG_GetPlayerSprintTime(ps) * 1000.0));
}

// jb_mp_s: 0x101DD070. ms; it comes back as fast as it goes.
int32_t PM_GetSprintLeft(const playerState_t *ps, int32_t gametime)
{
    const SprintState &sprint = ps->sprintState;
    const int32_t maxSprintTime = BG_GetMaxSprintTime(ps);
    int32_t left;
    if (!sprint.lastSprintStart)
    {
        left = maxSprintTime;
    }
    else if (sprint.lastSprintStart > sprint.lastSprintEnd)
    {
        left = sprint.lastSprintStart + sprint.sprintStartMaxLength - gametime;
    }
    else
    {
        left = gametime + sprint.lastSprintStart + sprint.sprintStartMaxLength - 2 * sprint.lastSprintEnd;
        if (sprint.sprintDelay)
            left -= (int32_t)(BG_GetPlayerSprintRechargePause(ps) * 1000.0);
    }
    return std::min(std::max(left, 0), maxSprintTime);
}

// jb_mp_s: 0x101DC5D0
static bool PM_SprintEndingButtons(const playerState_t *ps, int32_t forwardmove, uint32_t buttons)
{
    constexpr uint32_t ENDING_BUTTONS = BUTTON_ATTACK | BUTTON_USE | BUTTON_WALK | BUTTON_JUMP | BUTTON_FRAG |
        BUTTON_SMOKE;
    static_assert(ENDING_BUTTONS == 0xC449);

    if ((ps->pm_flags & (PMF_TRAVERSING | PMF_SHELLSHOCKED)) != 0)
        return true;
    if (forwardmove <= bgv.player_sprintForwardMinimum.integer || (buttons & ENDING_BUTTONS) != 0)
        return true;
    return BG_IsReloading(ps->weaponstate) || BG_IsMeleeing(ps->weaponstate) || BG_IsUsingOffhand(ps->weaponstate) ||
        ps->weaponstate == WEAPON_NIGHTVISION_WEAR || ps->weaponstate == WEAPON_NIGHTVISION_REMOVE;
}

// jb_mp_s: 0x101DC650
static bool PM_SprintStartInterferingButtons(const playerState_t *ps, int32_t forwardmove, uint32_t buttons)
{
    constexpr uint32_t INTERFERING_BUTTONS = BUTTON_ATTACK | BUTTON_USE | BUTTON_RELOAD | BUTTON_USE_RELOAD |
        BUTTON_JUMP | BUTTON_FRAG | BUTTON_SMOKE;
    static_assert(INTERFERING_BUTTONS == 0xC439);

    if (!bgv.player_sprintEnabled.enabled || (ps->pm_flags & (PMF_TRAVERSING | PMF_SHELLSHOCKED)) != 0)
        return true;
    if (forwardmove <= bgv.player_sprintForwardMinimum.integer || (buttons & INTERFERING_BUTTONS) != 0)
        return true;
    if ((ps->pm_flags & PMF_JUMPING) != 0 && !ps->pm_time)
        return false;
    return BG_IsMeleeing(ps->weaponstate) || BG_IsUsingOffhand(ps->weaponstate);
}

// jb_mp_s: 0x101E4C40
static void PM_StartSprint(playerState_t *ps, pmove_t *pm)
{
    ps->sprintState.sprintStartMaxLength = PM_GetSprintLeft(ps, pm->cmd.serverTime);
    ps->sprintState.lastSprintStart = pm->cmd.serverTime;
    if ((ps->pm_flags & PMF_WALKING) != 0)
    {
        pm->cmd.buttons &= ~(BUTTON_WALK | BUTTON_ADS);
        ps->pm_flags &= ~PMF_WALKING;
    }
    if ((ps->pm_flags & PMF_SIGHT_AIMING) != 0)
    {
        BG_AddEvent(ps, EV_RESET_ADS, 0);
        ps->pm_flags &= ~PMF_SIGHT_AIMING;
    }
    if ((ps->pm_flags & (PMF_PRONE | PMF_DUCKED)) != 0)
    {
        BG_AddEvent(ps, EV_STANCE_FORCE_STAND, 0);
        ps->pm_flags &= ~(PMF_PRONE | PMF_DUCKED);
    }
    // SUQOS: DEVIATION - pm_legacySwitching of the Client mod: the bolt is worked to its end.
    const bool needsRechamber = (ps->weaponrechamber[ps->weapon >> 5] >> (ps->weapon & 31) & 1) != 0;
    const bool keepsBolt = bgv.pm_legacySwitching.enabled && (ps->weaponstate == WEAPON_RECHAMBERING
        || (ps->weaponstate == WEAPON_FIRING && needsRechamber));
    if (keepsBolt)
    {
        ps->weapFlags &= ~PWF_USING_OFFHAND;
        ps->pm_flags &= ~PMF_PRONEMOVE_OVERRIDDEN;
        ps->pm_flags |= PMF_SPRINTING;
        return;
    }
    PM_ResetWeaponState(ps);
    ps->pm_flags |= PMF_SPRINTING;
    ps->torsoTimer = 0;
}

// jb_mp_s: 0x101DC6C0
void PM_EndSprint(playerState_t *ps, pmove_t *pm)
{
    ps->sprintState.sprintDelay = 0;
    ps->sprintState.lastSprintEnd = pm->cmd.serverTime;
    ps->pm_flags &= ~PMF_SPRINTING;
    if ((pm->cmd.buttons & BUTTON_SPRINT) != 0)
        ps->sprintState.sprintButtonUpRequired = 1;
    BG_ClientInfo(ps)->walkAnimSpeed = 0.0f;
}

// jb_mp_s: 0x101E4D70
static void PM_UpdateSprint(pmove_t *pm)
{
    // SUQOS: DEVIATION - Client mod. PM_MoveOneStep gives the button back.
    if (bgv.pm_adsStopsSprint.enabled && (pm->cmd.buttons & BUTTON_ADS) != 0)
    {
        if ((pm->ps->pm_flags & PMF_SPRINTING) != 0)
            PM_EndSprint(pm->ps, pm);
        pm->cmd.buttons &= ~BUTTON_SPRINT;
    }
    if (bgv.sf_scope_visible.enabled)
        return;
    playerState_t *const ps = pm->ps;
    SprintState &sprint = ps->sprintState;
    if (sprint.sprintButtonUpRequired && (pm->cmd.buttons & BUTTON_SPRINT) == 0)
        sprint.sprintButtonUpRequired = 0;

    const bool sprinting = (ps->pm_flags & PMF_SPRINTING) != 0;
    if ((uint32_t)ps->pm_type >= PM_NOCLIP || BG_GetMaxSprintTime(ps) <= 0)
    {
        if (sprinting)
            PM_EndSprint(ps, pm);
        return;
    }
    if (sprinting)
    {
        if (pm->cmd.serverTime - sprint.lastSprintStart >= sprint.sprintStartMaxLength)
        {
            PM_EndSprint(ps, pm);
            sprint.sprintDelay = 1;
        }
        else if (PM_SprintEndingButtons(ps, pm->cmd.forwardmove, pm->cmd.buttons))
        {
            PM_EndSprint(ps, pm);
        }
        return;
    }
    if (sprint.sprintDelay &&
        BG_GetPlayerSprintRechargePause(ps) * 1000.0 > (float)(pm->cmd.serverTime - sprint.lastSprintEnd))
    {
        sprint.lastSprintEmpty = pm->cmd.serverTime;
        return;
    }
    if ((float)(pm->cmd.serverTime - sprint.lastSprintEmpty) > 1000.0f && (pm->cmd.buttons & BUTTON_SPRINT) != 0 &&
        !sprint.sprintButtonUpRequired &&
        !PM_SprintStartInterferingButtons(ps, pm->cmd.forwardmove, pm->cmd.buttons))
        PM_StartSprint(ps, pm);
}

// ---- view angles ----

// jb_mp_s: 0x101DD1B0
static void PM_UpdateViewAngles_Clamp(playerState_t *ps, const usercmd_t *cmd)
{
    float up = bgv.player_view_pitch_up.value;
    float down = bgv.player_view_pitch_down.value;
    if ((ps->coverState.flags & COVER_IN_COVER) != 0)
    {
        up = bgv.player_cover_view_pitch_up.value;
        down = bgv.player_cover_view_pitch_down.value;
    }
    else if ((ps->pm_flags & PMF_TRAVERSING) != 0)
    {
        if (ps->travState.type == TRAV_LADDER)
        {
            up = bgv.player_ladder_view_pitch_up.value;
            down = bgv.player_ladder_view_pitch_down.value;
        }
        else if (ps->travState.type >= TRAV_MANTLE_44 && ps->travState.type <= TRAV_MANTLE_56)
        {
            up = bgv.player_mantle_view_pitch_up.value;
            down = bgv.player_mantle_view_pitch_down.value;
        }
        else if (ps->travState.type == TRAV_PIPE)
        {
            up = bgv.player_pipe_view_pitch_up.value;
            down = bgv.player_pipe_view_pitch_down.value;
        }
    }

    for (int32_t i = 0; i < 3; ++i)
    {
        const float cmdAngle = (float)cmd->angles[i];
        const float turns = (float)((float)(cmdAngle * SHORT_TO_ANGLE + ps->delta_angles[i]) * DEG_TO_TURN);
        float angle = (float)((turns - std::floor((float)(turns + 0.5))) * 360.0);
        if (i == PITCH && (angle > down || angle < -up))
        {
            const float limit = angle > down ? down : -up;
            ps->delta_angles[PITCH] = (float)(limit - cmdAngle * SHORT_TO_ANGLE);
            angle = limit;
        }
        ps->viewangles[i] = AngleNormalize180(angle);
    }
}

// Turns the view back to a limit: delta is how far it is from the middle.
static void PM_LimitViewYaw(playerState_t *ps, int32_t axis, float middle, double delta, float limit)
{
    const float over = (float)(delta <= limit ? limit + delta : delta - limit);
    ps->delta_angles[axis] = (float)(ps->delta_angles[axis] + (double)over);
    ps->viewangles[axis] = AngleNormalize360(over <= 0.0f ? (double)middle + limit : (double)middle - limit);
}

// jb_mp_s: 0x101DE1B0
static void PM_UpdateViewAngles_RangeLimited(playerState_t *ps)
{
    for (int32_t i = 0; i < 2; ++i)
    {
        const float base = ps->viewAngleClampBase[i];
        const float range = ps->viewAngleClampRange[i];
        const float delta = AngleSubtract(base, ps->viewangles[i]);
        if (delta > range || delta < -range)
            PM_LimitViewYaw(ps, i, base, delta, range);
    }
}

// jb_mp_s: 0x101DF360. Whether a prone body fits when it is turned; the feet may come closer.
static bool BG_CheckProneTurned(playerState_t *ps, float newProneYaw, uint8_t handler)
{
    const float delta = AngleSubtract(newProneYaw, ps->viewangles[YAW]);
    const float turned = (float)(std::fabs(delta) / 240.0);
    const float straight = (float)(1.0 - turned);
    const float yaw = AngleNormalize360((float)(newProneYaw - (double)delta * straight));
    return BG_CheckProne(ps->clientNum, ps->origin, playerMaxs[0], 30.0f, yaw, &ps->fTorsoPitch, &ps->fWaistPitch, true,
        ps->groundEntityNum != ENTITYNUM_NONE, true, handler, (float)(turned * 45.0 + straight * 66.0));
}

static bool PM_CheckProneFeet(playerState_t *ps, float yaw, uint8_t handler)
{
    return BG_CheckProne(ps->clientNum, ps->origin, playerMaxs[0], 30.0f, yaw, nullptr, nullptr, true,
        ps->groundEntityNum != ENTITYNUM_NONE, true, handler, 45.0f);
}

// jb_mp_s: 0x101DDED0
static void PM_UpdateViewAngles_ProneYawClamp(playerState_t *ps, float delta, bool isProneBlocked, float oldViewYaw,
    float newViewYaw)
{
    const float yawCap = bgv.bg_prone_yawcap.value;
    if (delta > yawCap || delta < -yawCap)
        PM_LimitViewYaw(ps, YAW, ps->proneDirection, delta, yawCap);

    if (!isProneBlocked)
        return;
    ps->pm_flags |= PMF_NO_PRONE;
    const float viewYaw = ps->viewangles[YAW];
    const float back = AngleSubtract(oldViewYaw, viewYaw);
    if (std::fabs(back) > 1.0f)
        return;
    const float forth = AngleSubtract(newViewYaw, viewYaw);
    if ((double)forth * back > 0.0)
    {
        const float step = (float)(back * 0.9800000190734863);
        ps->viewangles[YAW] = AngleNormalize360((float)((double)viewYaw + step));
        ps->delta_angles[YAW] = (float)((double)ps->delta_angles[YAW] + step);
    }
}

// jb_mp_s: 0x101DDD50
static void PM_UpdateViewAngles_PronePitchClamp(playerState_t *ps)
{
    constexpr float PITCH_LIMIT = 45.0f;

    const float middle = ps->proneTorsoPitch;
    const float delta = AngleSubtract(middle, ps->viewangles[PITCH]);
    if (delta <= PITCH_LIMIT && delta >= -PITCH_LIMIT)
        return;
    const float over = (float)(delta > PITCH_LIMIT ? delta - 45.0 : delta + 45.0);
    ps->delta_angles[PITCH] = (float)((double)ps->delta_angles[PITCH] + over);
    ps->viewangles[PITCH] = AngleNormalize180((float)(over <= 0.0f ? middle + 45.0 : middle - 45.0));
}

// One step of at most a degree towards a yaw; more is false once there is nothing left to go.
static float PM_ProneStep(float delta, bool *more)
{
    if (std::fabs(delta) <= 1.0f)
    {
        *more = false;
        return delta;
    }
    *more = true;
    return delta <= 0.0f ? -1.0f : 1.0f;
}

// jb_mp_s: 0x101DF750. Turns the body after the view, as far as there is room; without it the view turns back.
static void PM_UpdateViewAngles_Prone(playerState_t *ps, float msec, const usercmd_t *cmd, uint8_t handler,
    float oldViewYaw)
{
    const float newViewYaw = ps->viewangles[YAW];
    bool blocked = false;

    float delta = AngleSubtract(ps->proneDirection, newViewYaw);
    const float turnLimit = (float)(bgv.bg_prone_yawcap.value - 5.0);
    const bool tooFar = delta > turnLimit || delta < -turnLimit;
    const bool moving = (cmd->forwardmove || cmd->rightmove) && delta != 0.0f;
    if (tooFar || moving)
    {
        const float turn = (float)(msec * 55.0 * 0.001000000047497451);
        float newProneYaw;
        if (turn > std::fabs(delta))
            newProneYaw = newViewYaw;
        else
            newProneYaw = (float)(delta <= 0.0f ? (double)ps->proneDirection + turn : (double)ps->proneDirection - turn);

        bool more = true;
        bool fits = BG_CheckProneTurned(ps, newProneYaw, handler);
        while (!fits && more)
        {
            const float step = PM_ProneStep(AngleSubtract(ps->proneDirection, newProneYaw), &more);
            if (!more)
                blocked = true;
            newProneYaw = AngleNormalize360((float)((double)newProneYaw + step));
            fits = BG_CheckProneTurned(ps, newProneYaw, handler);
        }
        if (fits)
        {
            if (PM_CheckProneFeet(ps, ps->viewangles[YAW], handler) && PM_CheckProneFeet(ps, newProneYaw, handler))
                ps->proneDirection = newProneYaw;
            else
                blocked = true;
        }
    }

    delta = AngleSubtract(ps->proneDirection, ps->viewangles[YAW]);
    if (delta != 0.0f)
    {
        float proneYaw = ps->proneDirection;
        bool more = true;
        for (;;)
        {
            const bool feetFit = PM_CheckProneFeet(ps, proneYaw, handler);
            if (feetFit && BG_CheckProneTurned(ps, proneYaw, handler))
            {
                ps->proneDirection = proneYaw;
                break;
            }
            if (!more)
                break;
            const float step = PM_ProneStep(delta, &more);
            ps->delta_angles[YAW] = (float)((double)ps->delta_angles[YAW] + step);
            ps->viewangles[YAW] = AngleNormalize360((float)((double)step + ps->viewangles[YAW]));
            blocked = true;
            delta = AngleSubtract(ps->proneDirection, ps->viewangles[YAW]);
            if (!feetFit)
                proneYaw = AngleNormalize360((float)((double)proneYaw + delta));
        }
    }

    PM_UpdateViewAngles_ProneYawClamp(ps, delta, blocked, oldViewYaw, newViewYaw);
    PM_UpdateViewAngles_PronePitchClamp(ps);
}

// jb_mp_s: 0x101DFE80
void PM_UpdateViewAngles(playerState_t *ps, float msec, const usercmd_t *cmd, uint8_t handler)
{
    if (ps->pm_type == PM_INTERMISSION)
        return;
    if (ps->pm_type >= PM_DEAD)
    {
        if (ps->stats[STAT_DEAD_YAW] == 999)
        {
            // The DLL multiplies by 360 / 65536 here, where an angle to short needs the opposite
            const float yaw = AngleNormalize360((float)((float)cmd->angles[YAW] * SHORT_TO_ANGLE + ps->delta_angles[YAW]));
            ps->stats[STAT_DEAD_YAW] = (int32_t)((double)yaw * SHORT_TO_ANGLE);
        }
        return;
    }

    const float oldViewYaw = ps->viewangles[YAW];
    PM_UpdateViewAngles_Clamp(ps, cmd);
    if ((ps->eFlags & EF_TURRET_ACTIVE) != 0)
    {
        PM_UpdateViewAngles_RangeLimited(ps);
    }
    else if ((ps->pm_flags & PMF_TRAVERSING) != 0)
    {
        Traversal_CapView(ps);
    }
    else if ((ps->pm_flags & PMF_CUSTOM_ANIM) != 0)
    {
        CustomAnim_ClampView(ps);
    }
    else
    {
        if ((ps->coverState.flags & COVER_IN_COVER) != 0 &&
            (ps->coverState.flags & (COVER_MODE_AIM | COVER_MODE_AIM_AROUND_CORNER)) != 0)
            Cover_ClampView(ps);
        if ((ps->pm_flags & PMF_PRONE) != 0)
            PM_UpdateViewAngles_Prone(ps, msec, cmd, handler, oldViewYaw);
    }
}

// One angle that follows a slope at 70 degrees a second.
static float PM_FollowPitch(float current, float target, float frametime)
{
    const float delta = AngleSubtract(target, current);
    if (delta == 0.0f)
        return current;
    const float step = (float)(frametime * 70.0);
    const float moved = std::fabs(delta) <= step ? (float)((double)current + delta)
                                                 : (float)((delta < 0.0f ? -1.0 : 1.0) * step + current);
    return AngleNormalize180(moved);
}

// jb_mp_s: 0x101DEF40
static void PM_UpdatePronePitch(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    if ((ps->pm_flags & PMF_PRONE) == 0)
        return;
    if (ps->groundEntityNum == ENTITYNUM_NONE)
    {
        const bool walkable = !pml->groundPlane || pml->groundTrace.walkable;
        if (!BG_CheckProne(ps->clientNum, ps->origin, playerMaxs[0], 30.0f, ps->proneDirection, &ps->fTorsoPitch,
                &ps->fWaistPitch, true, false, walkable, pm->handler, 66.0f))
        {
            BG_AddEvent(ps, EV_STANCE_FORCE_CROUCH, 0);
            ps->pm_flags |= PMF_NO_PRONE;
        }
    }
    else if (pml->groundPlane && !pml->groundTrace.walkable)
    {
        BG_AddEvent(ps, EV_STANCE_FORCE_CROUCH, 0);
    }

    const float bodyPitch = pml->groundPlane ? PitchForYawOnNormal(ps->proneDirection, pml->groundTrace.normal) : 0.0f;
    ps->proneDirectionPitch = PM_FollowPitch(ps->proneDirectionPitch, bodyPitch, pml->frametime);
    const float torsoPitch = pml->groundPlane ? PitchForYawOnNormal(ps->viewangles[YAW], pml->groundTrace.normal) : 0.0f;
    ps->proneTorsoPitch = PM_FollowPitch(ps->proneTorsoPitch, torsoPitch, pml->frametime);
}

// jb_mp_s: 0x101DE950. The way the legs point beside the view, in whole degrees from -90 to 90.
void PM_SetMovementDir(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    float dir = 0.0f;
    if ((ps->pm_flags & PMF_PRONE) != 0 && (ps->eFlags & EF_TURRET_ACTIVE) == 0)
    {
        dir = AngleSubtract(ps->proneDirection, ps->viewangles[YAW]);
        if (std::fabs(dir) > 90.0f)
            dir = dir > 0.0f ? 90.0f : -90.0f;
    }
    else if ((ps->pm_flags & PMF_TRAVERSING) != 0)
    {
        dir = AngleNormalize180((float)((float)(ps->travState.yaw + 180.0) - (double)ps->viewangles[YAW]));
        if (std::fabs(dir) > 90.0f)
            dir = dir > 0.0f ? 90.0f : -90.0f;
    }
    else if ((ps->coverState.flags & COVER_MODE_DASH) == 0 && (pm->cmd.forwardmove || pm->cmd.rightmove) &&
        ps->groundEntityNum != ENTITYNUM_NONE)
    {
        float moved[3];
        Vec3Sub(ps->origin, pml->previous_origin, moved);
        float speed = Vec3Length(moved);
        bool moving = true;
        if (pml->frametime * 20.0 > speed)
        {
            // Hardly moved: go by the velocity
            if (Vec3Length(ps->velocity) <= 5.0f)
            {
                moving = false;
            }
            else
            {
                Vec3Scale(ps->velocity, pml->frametime, moved);
                speed = Vec3Length(moved);
            }
        }
        if (moving && speed > 0.0f)
        {
            float moveDir[3];
            float moveAngles[3];
            Vec3NormalizeTo(moved, moveDir);
            vectoangles(moveDir, moveAngles);
            float target = AngleSubtract(moveAngles[YAW], ps->viewangles[YAW]);
            if (pm->cmd.forwardmove < 0)
                target = AngleNormalize180((float)(target + 180.0));
            if (std::fabs(target) > 90.0f)
                target = target > 0.0f ? 90.0f : -90.0f;
            const float behind = std::fabs((float)(AngleSubtract(target, ps->movementDirExact) / 30.0));
            const float rate = (float)(ClampFloat(behind, 1.0f, 3.0f) * 40.0);
            dir = DiffTrackAngle(target, ps->movementDirExact, rate, pml->frametime);
        }
    }
    ps->movementDir = (int8_t)(int32_t)dir;
    ps->movementDirExact = dir;
}

// ---- moving ----

// Forward and right along the ground plane, and the wanted direction from them. Returns the length of the input.
float PM_GetFlatWishDir(pml_t *pml, float forwardmove, float rightmove, float *wishdir)
{
    pml->forward[2] = 0.0f;
    pml->right[2] = 0.0f;
    Vec2Normalize(pml->forward);
    Vec2Normalize(pml->right);
    for (int32_t i = 0; i < 2; ++i)
        wishdir[i] = (float)((double)pml->forward[i] * forwardmove + (double)pml->right[i] * rightmove);
    wishdir[2] = 0.0f;
    return Vec3Normalize(wishdir);
}

// jb_mp_s: 0x101E2100
void PM_AirMove(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    PM_Friction(ps, pml);
    const float scale = PM_CmdScale(ps, &pm->cmd);
    float wishdir[3];
    const float length = PM_GetFlatWishDir(pml, pm->cmd.forwardmove, pm->cmd.rightmove, wishdir);
    PM_Accelerate(ps, pml, wishdir, (float)((double)length * scale), 1.0f);
    if (pml->groundPlane)
        PM_ClipVelocity(ps->velocity, pml->groundTrace.normal, ps->velocity);
    PM_StepSlideMove(pm, pml, true);
    PM_SetMovementDir(pm, pml);

    if (bg_fallMotionBlur.active)
    {
        const float maxVelocity = bgv.bg_fallMotionBlurMaxAtVel.value;
        const float velocity = ClampFloat(ps->velocity[2], -maxVelocity, maxVelocity);
        Vec3Set(bg_fallMotionBlur.vector, 0.0f, 0.0f,
            (float)((double)(float)((double)velocity / maxVelocity) * bgv.bg_fallMotionBlurMaxVecMod.value));
    }
}

float PM_GetGroundAcceleration(const playerState_t *ps, const pml_t *pml)
{
    if ((pml->groundTrace.surfaceFlags & SURF_SLICK) != 0 || (ps->pm_flags & PMF_TIME_KNOCKBACK) != 0)
        return 1.0f;
    switch (PM_GetEffectiveStance(ps))
    {
    case PM_STANCE_PRONE:
        return 19.0f;
    case PM_STANCE_CROUCH:
        return 12.0f;
    default:
        return 9.0f;
    }
}

// jb_mp_s: 0x101E4F10
static void PM_WalkMove(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    if ((ps->pm_flags & PMF_JUMPING) != 0)
        Jump_ApplySlowdown(ps);
    if ((ps->pm_flags & PMF_SPRINTING) != 0)
        pm->cmd.rightmove = (int8_t)(int32_t)((double)BG_GetPlayerSprintStrafeSpeedScale(ps) * pm->cmd.rightmove);
    if (Jump_Check(pm, pml))
    {
        PM_AirMove(pm, pml);
        return;
    }

    PM_Friction(ps, pml);
    const usercmd_t cmd = pm->cmd;
    const float scale = (float)((double)PM_DamageScale_Walk(ps->damageTimer) * PM_CmdScale_Walk(pm, &cmd, false));
    PM_DropDamageTimer(ps, pml);

    float wishdir[3];
    const float length = PM_GetFlatWishDir(pml, cmd.forwardmove, cmd.rightmove, wishdir);
    const float wishspeed = (float)((double)length * scale);
    PM_ProjectVelocity(wishdir, pml->groundTrace.normal, wishdir);
    float acceleration = PM_GetGroundAcceleration(ps, pml);
    if ((ps->pm_flags & PMF_TIME_HARDLANDING) != 0)
        acceleration = acceleration * 0.25f;
    PM_Accelerate(ps, pml, wishdir, wishspeed, acceleration);

    if ((ps->pm_flags & PMF_MELEE_CHARGE) != 0)
    {
        float chargeDir[2];
        YawVector(ps->meleeChargeYaw, chargeDir);
        float speed = (float)((double)(float)ps->meleeChargeDist * bgv.player_meleeChargeScale.value);
        if (bgv.bg_improvedMeleeLunge.enabled && ps->meleeChargeDist >= 0)
            speed = std::sqrt((float)ps->meleeChargeDist * 2400.0f); // SUQOS: DEVIATION - Client mod, as in CoD4
        ps->velocity[0] = chargeDir[0] * speed;
        ps->velocity[1] = chargeDir[1] * speed;
        ps->pm_flags &= ~PMF_MELEE_CHARGE;
    }

    if ((pml->groundTrace.surfaceFlags & SURF_SLICK) != 0 || (ps->pm_flags & PMF_TIME_KNOCKBACK) != 0)
        ps->velocity[2] = (float)(ps->velocity[2] - (double)(float)ps->gravity * pml->frametime);
    PM_ProjectVelocity(ps->velocity, pml->groundTrace.normal, ps->velocity);
    if (ps->velocity[0] != 0.0f || ps->velocity[1] != 0.0f)
        PM_StepSlideMove(pm, pml, false);
    PM_SetMovementDir(pm, pml);
}

// jb_mp_s: 0x101E2510. Spectators; attack is up and aim is down.
static void PM_FlyMove(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    PM_Friction(ps, pml);
    const float scale = PM_CmdScale(ps, &pm->cmd);
    float wishvel[3] = {};
    if (scale != 0.0f)
    {
        const double forwardmove = pm->cmd.forwardmove;
        const double rightmove = pm->cmd.rightmove;
        wishvel[0] = (float)((-pml->right[1] * forwardmove + pml->right[0] * rightmove) * scale);
        wishvel[1] = (float)((pml->right[1] * rightmove + pml->right[0] * forwardmove) * scale);
        wishvel[2] = (float)(pml->right[2] * rightmove * scale);
    }
    if (ps->speed)
    {
        const double upSpeed = PM_CmdScale_Free(ps, 0.0f, 0.0f, 127.0f) * 127.0;
        if ((pm->cmd.buttons & BUTTON_ATTACK) != 0)
            wishvel[2] = (float)(upSpeed + wishvel[2]);
        if ((pm->cmd.buttons & BUTTON_ADS) != 0)
            wishvel[2] = (float)(wishvel[2] - upSpeed);
    }
    const float wishspeed = Vec3Normalize(wishvel);
    PM_Accelerate(ps, pml, wishvel, wishspeed, 8.0f);
    PM_StepSlideMove(pm, pml, false);
}

static void PM_FreeMoveFriction(playerState_t *ps, const pml_t *pml, float speed)
{
    const float stopSpeed = BG_GetPlayerStopSpeed(ps);
    const double control = stopSpeed <= speed ? speed : stopSpeed;
    const float drop = (float)(control * (float)(bgv.friction.value * 1.5) * pml->frametime);
    float newspeed = speed - drop;
    if (newspeed < 0.0f)
        newspeed = 0.0f;
    Vec3Scale(ps->velocity, newspeed / speed, ps->velocity);
}

// jb_mp_s: 0x101E10F0. Free movement over the map with flat controls; attack is up and aim is down.
static void PM_UFOMove(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    ps->viewHeightTarget = 60;
    const float forwardmove = pm->cmd.forwardmove;
    const float rightmove = pm->cmd.rightmove;
    float upmove = 0.0f;
    if ((pm->cmd.buttons & BUTTON_ATTACK) != 0)
        upmove += 127.0f;
    if ((pm->cmd.buttons & BUTTON_ADS) != 0)
        upmove -= 127.0f;

    const float speed = Vec3Length(ps->velocity);
    if ((forwardmove == 0.0f && rightmove == 0.0f && upmove == 0.0f) || speed < 1.0f)
        Vec3Clear(ps->velocity);
    else
        PM_FreeMoveFriction(ps, pml, speed);

    const float scale = PM_CmdScale_Free(ps, forwardmove, rightmove, upmove);
    float wishdir[3];
    wishdir[0] = (float)((double)pml->right[0] * rightmove - (double)pml->right[1] * forwardmove);
    wishdir[1] = (float)((double)pml->right[1] * rightmove + (double)pml->right[0] * forwardmove);
    wishdir[2] = (float)((double)pml->right[2] * rightmove + upmove);
    const float length = Vec3Normalize(wishdir);
    PM_Accelerate(ps, pml, wishdir, (float)((double)length * scale), 9.0f);
    Vec3Mad(ps->origin, pml->frametime, ps->velocity, ps->origin);
}

// jb_mp_s: 0x101E1580
static void PM_NoclipMove(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    ps->viewHeightTarget = 60;
    const float speed = Vec3Length(ps->velocity);
    if (speed >= 1.0f)
        PM_FreeMoveFriction(ps, pml, speed);
    else
        Vec3Clear(ps->velocity);

    const float forwardmove = pm->cmd.forwardmove;
    const float rightmove = pm->cmd.rightmove;
    // SUQOS: DEVIATION - Client mod: up and down, and the speed. Both buttons at once are none.
    float upmove = 0.0f;
    if (bgv.pm_noclipVertical.enabled)
    {
        upmove += (pm->cmd.buttons & BUTTON_JUMP) != 0 ? 127.0f : 0.0f;
        upmove -= (pm->cmd.buttons & BUTTON_PRONE) != 0 ? 127.0f : 0.0f;
    }
    const float scale = PM_CmdScale_Free(ps, forwardmove, rightmove, upmove) * bgv.pm_noclipScale.value;
    float wishdir[3];
    for (int32_t i = 0; i < 3; ++i)
        wishdir[i] = (float)((double)pml->right[i] * rightmove + (double)pml->forward[i] * forwardmove +
            (double)pml->up[i] * upmove);
    const float length = Vec3Normalize(wishdir);
    PM_Accelerate(ps, pml, wishdir, (float)((double)length * scale), 9.0f);
    Vec3Mad(ps->origin, pml->frametime, ps->velocity, ps->origin);
}

// jb_mp_s: 0x101DE4A0. A body slides to a stop.
static void PM_DeadMove(playerState_t *ps)
{
    const float newspeed = (float)(Vec3Length(ps->velocity) - 20.0);
    if (newspeed > 0.0f)
    {
        Vec3Normalize(ps->velocity);
        Vec3Scale(ps->velocity, newspeed, ps->velocity);
    }
    else
    {
        Vec3Clear(ps->velocity);
    }
}

// ---- the ground ----

// jb_mp_s: 0x101DE910
int32_t PM_GroundSurfaceType(const pml_t *pml)
{
    if ((pml->groundTrace.surfaceFlags & SURF_NOSTEPS) != 0)
        return SURF_TYPE_DEFAULT;
    if ((CM_PointContents(pml->previous_origin, 0) & CONTENTS_WATER) != 0)
        return SURF_TYPE_WATER;
    return SURF_TYPEINDEX(pml->groundTrace.surfaceFlags);
}

// jb_mp_s: 0x101DF6C0
int32_t PM_FootstepType(const playerState_t *ps, const pml_t *pml)
{
    if (!PM_GroundSurfaceType(pml))
        return EV_NONE;
    if ((ps->pm_flags & PMF_PRONE) != 0)
        return EV_FOOTSTEP_PRONE;
    if ((ps->pm_flags & PMF_WALKING) != 0 || ps->leanf != 0.0f)
        return EV_FOOTSTEP_WALK;
    if (PM_IsSprinting(ps) || (ps->coverState.flags & COVER_MODE_DASH) != 0)
        return EV_FOOTSTEP_SPRINT;
    return EV_FOOTSTEP_RUN;
}

// jb_mp_s: 0x101E3AD0
static void PM_CrashLand(playerState_t *ps, pml_t *pml)
{
    // When it hit the ground within this frame, and how fast
    const float dist = -(float)((double)pml->previous_origin[2] - ps->origin[2]);
    const float vel = pml->previous_velocity[2];
    const float gravity = (float)ps->gravity;
    const float acc = -gravity;
    const float a = (float)(acc * 0.5);
    const float den = (float)((double)vel * vel + (double)dist * (a * 4.0));
    if (den < 0.0f)
        return;
    const float t = (float)(((double)-vel - std::sqrt(den)) / (a * 2.0));
    const float landVel = (float)(((double)t * acc + vel) * -1.0);
    const float fallHeight = (float)((double)landVel * landVel / (gravity * 2.0));

    int32_t damage = 0;
    const float minHeight = BG_GetPlayerFallDamageMinHeight(ps);
    const float maxHeight = BG_GetPlayerFallDamageMaxHeight(ps);
    if (minHeight >= maxHeight)
    {
        BG_Printf("bg_fallDamageMaxHeight must be greater than bg_fallDamageMinHeight\n");
    }
    else if (minHeight < fallHeight && (pml->groundTrace.surfaceFlags & SURF_NODAMAGE) == 0 && ps->pm_type < PM_DEAD)
    {
        if (fallHeight >= maxHeight)
            damage = 100;
        else
            damage = std::clamp((int32_t)(((double)fallHeight - minHeight) / ((double)maxHeight - minHeight) * 100.0),
                0, 100);
    }

    int32_t viewDip = 0;
    if (fallHeight > 12.0f)
    {
        viewDip = std::min((int32_t)((fallHeight - 12.0) / 26.0 * 4.0 + 4.0), 24);
        BG_AnimScriptEvent(ps, ANIM_ET_LAND, false, true);
    }

    const int32_t surfaceType = PM_GroundSurfaceType(pml);
    if (damage)
    {
        if (damage >= 100 || (pml->groundTrace.surfaceFlags & SURF_SLICK) != 0)
        {
            Vec3Scale(ps->velocity, 0.67f, ps->velocity);
        }
        else
        {
            const int32_t stunTime = std::min(35 * damage + 500, 2000);
            float speedMult = 0.2f;
            if (stunTime <= 500)
                speedMult = 0.5f;
            else if (stunTime < 1500)
                speedMult = (float)(0.5 - ((float)stunTime - 500.0) / 1000.0 * 0.300000011920929);
            ps->pm_flags |= PMF_TIME_HARDLANDING;
            ps->pm_time = stunTime;
            Vec3Scale(ps->velocity, speedMult, ps->velocity);
        }
        if (surfaceType)
            BG_AddEvent(ps, EV_LANDING_PAIN_DEFAULT + surfaceType, (uint8_t)damage);
    }
    else if (fallHeight > 4.0f)
    {
        if (fallHeight < 8.0f)
        {
            if (surfaceType)
                BG_AddEvent(ps, EV_FOOTSTEP_WALK, (uint8_t)surfaceType);
        }
        else if (fallHeight < 12.0f)
        {
            if (surfaceType)
                BG_AddEvent(ps, EV_FOOTSTEP_RUN, (uint8_t)surfaceType);
        }
        else
        {
            Vec3Scale(ps->velocity, 0.67f, ps->velocity);
            if (surfaceType)
                BG_AddEvent(ps, EV_LANDING_DEFAULT + surfaceType, (uint8_t)viewDip);
        }
    }
}

static void PM_SetInAir(playerState_t *ps, pml_t *pml)
{
    ps->groundEntityNum = ENTITYNUM_NONE;
    pml->groundPlane = 0;
    pml->almostGroundPlane = 0;
    pml->walking = 0;
}

// The places around a player where he is moved to when he is stuck. jb_mp_s: 0x104B3020
static const float g_correctSolidDeltas[26][3] = {
    { 0.0f, 0.0f, 1.0f },
    { -1.0f, 0.0f, 1.0f },
    { 0.0f, -1.0f, 1.0f },
    { 1.0f, 0.0f, 1.0f },
    { 0.0f, 1.0f, 1.0f },
    { -1.0f, 0.0f, 0.0f },
    { 0.0f, -1.0f, 0.0f },
    { 1.0f, 0.0f, 0.0f },
    { 0.0f, 1.0f, 0.0f },
    { 0.0f, 0.0f, -1.0f },
    { -1.0f, 0.0f, -1.0f },
    { 0.0f, -1.0f, -1.0f },
    { 1.0f, 0.0f, -1.0f },
    { 0.0f, 1.0f, -1.0f },
    { -1.0f, -1.0f, 1.0f },
    { 1.0f, -1.0f, 1.0f },
    { 1.0f, 1.0f, 1.0f },
    { -1.0f, 1.0f, 1.0f },
    { -1.0f, -1.0f, 0.0f },
    { 1.0f, -1.0f, 0.0f },
    { 1.0f, 1.0f, 0.0f },
    { -1.0f, 1.0f, 0.0f },
    { -1.0f, -1.0f, -1.0f },
    { 1.0f, -1.0f, -1.0f },
    { 1.0f, 1.0f, -1.0f },
    { -1.0f, 1.0f, -1.0f },
};

enum ElevatorSetting : int32_t // the values of bg_elevators
{
    ELEVATORS_OFF = 0,
    ELEVATORS_NORMAL = 1,
    ELEVATORS_EASY = 2,
};

// jb_mp_s: 0x101DCE20
static bool PM_CorrectAllSolid(pmove_t *pm, pml_t *pml, trace_t *trace)
{
    // SUQOS: DEVIATION - Client mod: bg_elevators. The stock game does not look whether the second trace starts in
    // something solid, which lets players rise through walls.
    const int32_t elevators = bgv.bg_elevators.integer;
    playerState_t *const ps = pm->ps;
    for (const float(&delta)[3] : g_correctSolidDeltas)
    {
        float point[3];
        Vec3Add(ps->origin, delta, point);
        PM_playerTrace(pm, trace, point, pm->mins, pm->maxs, point, ps->clientNum, pm->tracemask);
        if (trace->startsolid && elevators != ELEVATORS_EASY)
            continue;

        const float start[3] = { point[0], point[1], point[2] };
        point[2] = (float)(start[2] - 1.0 - 0.25);
        PM_playerTrace(pm, trace, start, pm->mins, pm->maxs, point, ps->clientNum, pm->tracemask);
        if (trace->startsolid && elevators == ELEVATORS_OFF)
            continue;
        Vec3Copy(start, ps->origin);
        pml->groundTrace = *trace;
        Vec3Lerp(ps->origin, point, trace->fraction, ps->origin);
        return true;
    }
    PM_SetInAir(ps, pml);
    Jump_ClearState(ps);
    return false;
}

// jb_mp_s: 0x101E3770
static void PM_GroundTraceMissed(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    trace_t trace;
    float point[3];
    if (!bg_fallMotionBlur.active)
    {
        Vec3Copy(ps->origin, point);
        point[2] = (float)((double)point[2] - bgv.bg_fallMotionBlurMinHeight.value);
        PM_trace(pm, &trace, ps->origin, pm->mins, pm->maxs, point, ps->clientNum, pm->tracemask);
        if (trace.fraction == 1.0f)
        {
            bg_fallMotionBlur.active = true;
            Vec3Clear(bg_fallMotionBlur.vector);
        }
    }

    Vec3Copy(ps->origin, point);
    if (ps->groundEntityNum == ENTITYNUM_NONE)
    {
        point[2] = point[2] - 1.0f;
        PM_trace(pm, &trace, ps->origin, pm->mins, pm->maxs, point, ps->clientNum, pm->tracemask);
        pml->almostGroundPlane = trace.fraction != 1.0f;
    }
    else
    {
        point[2] = point[2] - 64.0f;
        PM_trace(pm, &trace, ps->origin, pm->mins, pm->maxs, point, ps->clientNum, pm->tracemask);
        if (trace.fraction == 1.0f)
        {
            BG_AnimScriptEvent(ps, pm->cmd.forwardmove < 0 ? ANIM_ET_JUMPBK : ANIM_ET_JUMP, false, true);
            pml->almostGroundPlane = 0;
        }
        else
        {
            pml->almostGroundPlane = trace.fraction < 0.015625f;
        }
    }
    ps->groundEntityNum = ENTITYNUM_NONE;
    pml->groundPlane = 0;
    pml->walking = 0;
}

// jb_mp_s: 0x101E43D0
void PM_GroundTrace(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    float start[3];
    float point[3];
    Vec3Copy(ps->origin, start);
    Vec3Copy(ps->origin, point);
    if ((ps->eFlags & EF_TURRET_ACTIVE) != 0)
    {
        point[2] = (float)(ps->origin[2] - 1.0);
    }
    else
    {
        start[2] = (float)(ps->origin[2] + 0.25);
        point[2] = (float)(ps->origin[2] - 0.25);
    }
    trace_t trace;
    PM_playerTrace(pm, &trace, start, pm->mins, pm->maxs, point, ps->clientNum, pm->tracemask);
    pml->groundTrace = trace;
    ps->groundSurfaceType = PM_GroundSurfaceType(pml);

    if (trace.allsolid && !PM_CorrectAllSolid(pm, pml, &trace))
        return;
    if (trace.startsolid)
    {
        start[2] = (float)(ps->origin[2] - 0.004999999888241291);
        PM_playerTrace(pm, &trace, start, pm->mins, pm->maxs, point, ps->clientNum, pm->tracemask);
        if (trace.startsolid)
        {
            PM_SetInAir(ps, pml);
            return;
        }
        pml->groundTrace = trace;
    }

    if (trace.fraction == 1.0f)
    {
        PM_GroundTraceMissed(pm, pml);
        return;
    }
    // Thrown off the ground
    if ((ps->pm_flags & PMF_TRAVERSING) == 0 && ps->velocity[2] > 0.0f &&
        Vec3Dot(ps->velocity, trace.normal) > 10.0f)
    {
        BG_AnimScriptEvent(ps, pm->cmd.forwardmove < 0 ? ANIM_ET_JUMPBK : ANIM_ET_JUMP, false, false);
        PM_SetInAir(ps, pml);
        return;
    }
    if (!trace.walkable)
    {
        ps->groundEntityNum = ENTITYNUM_NONE;
        pml->groundPlane = 1;
        pml->almostGroundPlane = 1;
        pml->walking = 0;
        Jump_ClearState(ps);
        return;
    }

    pml->groundPlane = 1;
    pml->almostGroundPlane = 1;
    pml->walking = 1;
    if (ps->groundEntityNum == ENTITYNUM_NONE)
        PM_CrashLand(ps, pml);
    ps->groundEntityNum = Trace_GetEntityHitId(&trace);
    PM_AddTouchEnt(pm, ps->groundEntityNum);
    if (bg_fallMotionBlur.active)
    {
        bg_fallMotionBlur.active = false;
        Vec3Clear(bg_fallMotionBlur.vector);
    }
}

// ---- stances ----

struct viewLerpWaypoint_t
{
    int32_t frac; // percent of the time
    float viewHeight;
    int32_t posOfs; // always 0
};

// jb_mp_s: 0x10555AD0, 0x105559D8, 0x10555B80, 0x10555A50
static const viewLerpWaypoint_t viewLerp_StandCrouch[] = {
    { 0, 60.0f, 0 }, { 1, 59.5f, 0 }, { 4, 58.5f, 0 }, { 30, 56.0f, 0 }, { 80, 44.0f, 0 }, { 90, 41.5f, 0 },
    { 95, 40.5f, 0 }, { 100, 40.0f, 0 }, { -1, 0.0f, 0 },
};
static const viewLerpWaypoint_t viewLerp_CrouchStand[] = {
    { 0, 40.0f, 0 }, { 5, 40.5f, 0 }, { 10, 41.5f, 0 }, { 20, 44.0f, 0 }, { 70, 56.0f, 0 }, { 96, 58.5f, 0 },
    { 99, 59.5f, 0 }, { 100, 60.0f, 0 }, { -1, 0.0f, 0 },
};
static const viewLerpWaypoint_t viewLerp_CrouchProne[] = {
    { 0, 40.0f, 0 }, { 11, 38.0f, 0 }, { 22, 33.0f, 0 }, { 34, 25.0f, 0 }, { 45, 16.0f, 0 }, { 50, 15.0f, 0 },
    { 55, 16.0f, 0 }, { 70, 18.0f, 0 }, { 90, 17.0f, 0 }, { 100, 11.0f, 0 }, { -1, 0.0f, 0 },
};
static const viewLerpWaypoint_t viewLerp_ProneCrouch[] = {
    { 0, 11.0f, 0 }, { 5, 10.0f, 0 }, { 30, 21.0f, 0 }, { 50, 25.0f, 0 }, { 67, 31.0f, 0 }, { 83, 34.0f, 0 },
    { 100, 40.0f, 0 }, { -1, 0.0f, 0 },
};

// jb_mp_s: 0x101DC470
static float PM_ViewHeightTableLerp(int32_t frac, const viewLerpWaypoint_t *table, float *posOfs)
{
    if (!frac)
    {
        *posOfs = (float)table->posOfs;
        return table->viewHeight;
    }
    for (int32_t i = 1; table[i].frac != -1; ++i)
    {
        const viewLerpWaypoint_t &to = table[i];
        if (to.frac == frac)
        {
            *posOfs = (float)to.posOfs;
            return to.viewHeight;
        }
        if (to.frac > frac)
        {
            const viewLerpWaypoint_t &from = table[i - 1];
            const float lerp = (float)(frac - from.frac) / (float)(to.frac - from.frac);
            *posOfs = (float)((double)(float)(to.posOfs - from.posOfs) * lerp + from.posOfs);
            return (float)(((double)to.viewHeight - from.viewHeight) * lerp + from.viewHeight);
        }
    }
    *posOfs = (float)table->posOfs;
    return table->viewHeight;
}

static const viewLerpWaypoint_t *PM_GetViewLerpTable(int32_t target, bool down)
{
    if (target == 11)
        return viewLerp_CrouchProne;
    if (target == 40)
        return down ? viewLerp_StandCrouch : viewLerp_ProneCrouch;
    return viewLerp_CrouchStand;
}

// jb_mp_s: 0x101DC540
static int32_t PM_GetViewHeightLerpTime(int32_t target, bool down)
{
    if (target == 11)
        return 400;
    if (target == 40)
        return down ? 200 : 400;
    return 200;
}

float PM_GetViewHeightLerpFrac(const playerState_t *ps)
{
    const int32_t lerpTime = PM_GetViewHeightLerpTime(ps->viewHeightLerpTarget, ps->viewHeightLerpDown != 0);
    return ClampFloat((float)(ps->commandTime - ps->viewHeightLerpTime) / (float)lerpTime, 0.0f, 1.0f);
}

// jb_mp_s: 0x101E0750
static void PM_ViewHeightAdjust(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    if (!ps->viewHeightTarget || ps->viewHeightCurrent == 0.0f)
    {
        ps->viewHeightCurrent = ps->pm_type == PM_SPECTATOR ? 0.0f : (float)ps->viewHeightTarget;
        return;
    }
    const float target = (float)ps->viewHeightTarget;
    if (ps->viewHeightCurrent == target && !ps->viewHeightLerpTime)
        return;

    if (ps->viewHeightTarget != 11 && ps->viewHeightTarget != 40 && ps->viewHeightTarget != 60)
    {
        // Dead: 180 units a second
        ps->viewHeightLerpTime = 0;
        if (target <= ps->viewHeightCurrent)
        {
            ps->viewHeightCurrent = (float)(ps->viewHeightCurrent - pml->frametime * 180.0);
            if (ps->viewHeightCurrent <= target)
                ps->viewHeightCurrent = target;
        }
        else
        {
            ps->viewHeightCurrent = (float)(pml->frametime * 180.0 + ps->viewHeightCurrent);
            if (ps->viewHeightCurrent >= target)
                ps->viewHeightCurrent = target;
        }
        return;
    }

    int32_t lerpFrac = 0;
    float posOfs;
    if (ps->viewHeightLerpTime)
    {
        lerpFrac = std::clamp(100 * (pm->cmd.serverTime - ps->viewHeightLerpTime) /
                PM_GetViewHeightLerpTime(ps->viewHeightLerpTarget, ps->viewHeightLerpDown != 0), 0, 100);
        if (lerpFrac == 100)
        {
            ps->viewHeightCurrent = (float)ps->viewHeightLerpTarget;
            ps->viewHeightLerpTime = 0;
            ps->viewHeightLerpPosAdj = 0.0f;
        }
        else
        {
            ps->viewHeightCurrent = PM_ViewHeightTableLerp(lerpFrac,
                PM_GetViewLerpTable(ps->viewHeightLerpTarget, ps->viewHeightLerpDown != 0), &posOfs);
            const float move = (float)((double)posOfs - ps->viewHeightLerpPosAdj);
            if (std::fabs(move) > 0.05000000074505806)
            {
                // Never happens with these tables
                float oldVelocity[3];
                Vec3Copy(ps->velocity, oldVelocity);
                const double distance = ps->groundEntityNum == ENTITYNUM_NONE ? move * 0.5 : move;
                float dir[3] = { pml->forward[0], pml->forward[1], 0.0f };
                Vec3Normalize(dir);
                Vec3Scale(dir, (float)(distance / pml->frametime), ps->velocity);
                PM_StepSlideMove(pm, pml, true);
                Vec3Copy(oldVelocity, ps->velocity);
                ps->viewHeightLerpPosAdj = posOfs;
            }
        }
    }

    if (ps->viewHeightLerpTime)
    {
        // The stance changed again on the way: turn round
        const int32_t lerpTarget = ps->viewHeightLerpTarget;
        const bool down = ps->viewHeightLerpDown != 0;
        if ((ps->viewHeightTarget >= lerpTarget || down) && (ps->viewHeightTarget <= lerpTarget || !down))
            return;
        lerpFrac = 100 - lerpFrac;
        ps->viewHeightLerpDown = !down;
        if (!down)
        {
            if (lerpTarget == 60)
                ps->viewHeightLerpTarget = 40;
            else if (lerpTarget == 40)
                ps->viewHeightLerpTarget = 11;
        }
        else
        {
            if (lerpTarget == 11)
                ps->viewHeightLerpTarget = 40;
            else if (lerpTarget == 40)
                ps->viewHeightLerpTarget = 60;
        }
        if (lerpFrac == 100)
        {
            ps->viewHeightCurrent = (float)ps->viewHeightLerpTarget;
            ps->viewHeightLerpTime = 0;
            ps->viewHeightLerpPosAdj = 0.0f;
        }
        else
        {
            const int32_t lerpTime = PM_GetViewHeightLerpTime(ps->viewHeightLerpTarget, !down);
            ps->viewHeightLerpTime = pm->cmd.serverTime -
                (int32_t)((float)lerpFrac * 0.009999999776482582 * (float)lerpTime);
            PM_ViewHeightTableLerp(lerpFrac, PM_GetViewLerpTable(ps->viewHeightLerpTarget, !down), &posOfs);
            ps->viewHeightLerpPosAdj = posOfs;
        }
        return;
    }

    if (ps->viewHeightCurrent == target)
        return;
    ps->viewHeightLerpTime = pm->cmd.serverTime;
    if (ps->viewHeightTarget == 11)
    {
        ps->viewHeightLerpDown = 1;
        ps->viewHeightLerpTarget = ps->viewHeightCurrent > 40.0f ? 40 : 11;
    }
    else if (ps->viewHeightTarget == 40)
    {
        ps->viewHeightLerpDown = ps->viewHeightCurrent > 40.0f;
        ps->viewHeightLerpTarget = 40;
    }
    else
    {
        ps->viewHeightLerpDown = 0;
        ps->viewHeightLerpTarget = ps->viewHeightCurrent < 40.0f ? 40 : 60;
    }
}

// jb_mp_s: 0x101DF510
static bool PM_CanGoProne(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const int32_t allowProne = bgv.pm_allowProne.integer; // SUQOS: DEVIATION - Client mod; 2 is stock
    if (allowProne == 0 || (allowProne == 2 && BG_GetWeaponDef(ps->weapon)->blocksProne))
        return false;
    if ((ps->pm_flags & PMF_PRONE) != 0)
        return true;
    return ps->groundEntityNum != ENTITYNUM_NONE &&
        BG_CheckProne(ps->clientNum, ps->origin, pm->maxs[0], 30.0f, ps->viewangles[YAW], &ps->fTorsoPitch,
            &ps->fWaistPitch, false, true, true, pm->handler, 66.0f);
}

// Whether something is in the way at the height that maxs has.
static bool PM_IsStanceBlocked(pmove_t *pm)
{
    const playerState_t *const ps = pm->ps;
    trace_t trace;
    PM_trace(pm, &trace, ps->origin, pm->mins, pm->maxs, ps->origin, ps->clientNum, pm->tracemask & ~CONTENTS_BODY);
    return trace.allsolid && bgv.bg_elevators.integer != ELEVATORS_EASY;
}

static void PM_SetStanceFlag(playerState_t *ps, uint32_t flag)
{
    ps->pm_flags = (ps->pm_flags & ~(PMF_PRONE | PMF_DUCKED)) | flag;
}

// The wanted stance from the buttons, as far as there is room for it.
static void PM_CheckStanceButtons(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const bool showHint = (pm->cmd.buttons & BUTTON_TEMP_STANCE) == 0;
    if (ps->pm_type == PM_LASTSTAND)
    {
        if (PM_CanGoProne(pm))
        {
            PM_SetStanceFlag(ps, PMF_PRONE);
            return;
        }
        pm->maxs[2] = 50.0f;
        if (!PM_IsStanceBlocked(pm))
        {
            PM_SetStanceFlag(ps, PMF_DUCKED);
            return;
        }
        PM_SetStanceFlag(ps, 0);
    }
    else if ((pm->cmd.buttons & BUTTON_PRONE) != 0 && (ps->pm_flags & PMF_RESPAWNED) == 0)
    {
        if (PM_CanGoProne(pm))
        {
            PM_SetStanceFlag(ps, PMF_PRONE);
        }
        else if (ps->groundEntityNum != ENTITYNUM_NONE)
        {
            ps->pm_flags |= PMF_NO_PRONE;
            if (showHint)
                BG_AddEvent(ps, (ps->pm_flags & (PMF_PRONE | PMF_DUCKED)) != 0 ? EV_STANCE_FORCE_CROUCH
                                                                              : EV_STANCE_FORCE_STAND, 0);
        }
    }
    else if ((pm->cmd.buttons & BUTTON_CROUCH) != 0)
    {
        if ((ps->pm_flags & PMF_PRONE) != 0)
        {
            pm->maxs[2] = 50.0f;
            if (PM_IsStanceBlocked(pm))
            {
                if (showHint)
                    BG_AddEvent(ps, EV_STANCE_FORCE_PRONE, 2);
            }
            else
            {
                BG_AnimScriptEvent(ps, ANIM_ET_PRONE_TO_CROUCH, false, false);
                PM_SetStanceFlag(ps, PMF_DUCKED);
            }
        }
        else if ((ps->pm_flags & PMF_DUCKED) == 0)
        {
            BG_AnimScriptEvent(ps, ANIM_ET_STAND_TO_CROUCH, false, false);
            ps->pm_flags |= PMF_DUCKED;
        }
    }
    else if ((ps->pm_flags & PMF_PRONE) != 0)
    {
        if (!PM_IsStanceBlocked(pm))
        {
            BG_AnimScriptEvent(ps, ANIM_ET_PRONE_TO_STAND, false, false);
            PM_SetStanceFlag(ps, 0);
            return;
        }
        pm->maxs[2] = 50.0f;
        if (!PM_IsStanceBlocked(pm))
            PM_SetStanceFlag(ps, PMF_DUCKED);
        else if (showHint)
            BG_AddEvent(ps, EV_STANCE_FORCE_PRONE, 1);
    }
    else if ((ps->pm_flags & PMF_DUCKED) != 0)
    {
        const bool lowCover = (ps->coverState.flags & COVER_IN_COVER) != 0 &&
            ((ps->coverState.cover_ex_flags & 0x100) != 0 || (ps->coverState.flags & COVER_MUST_DUCK) != 0);
        if (lowCover || PM_IsStanceBlocked(pm))
        {
            if (showHint)
                BG_AddEvent(ps, EV_STANCE_FORCE_CROUCH, 1);
        }
        else
        {
            BG_AnimScriptEvent(ps, ANIM_ET_CROUCH_TO_STAND, false, false);
            ps->pm_flags &= ~PMF_DUCKED;
        }
    }
}

// Puts a player who just went prone on the ground and takes over its slope.
static void PM_StartProne(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const uint32_t mask = pm->tracemask & ~CONTENTS_BODY;
    if (pm->cmd.forwardmove || pm->cmd.rightmove)
    {
        ps->pm_flags &= ~PMF_PRONEMOVE_OVERRIDDEN;
        PM_ExitAimDownSight(ps);
    }

    trace_t trace;
    float point[3];
    Vec3Copy(ps->origin, point);
    point[2] = (float)(ps->origin[2] + 10.0);
    PM_trace(pm, &trace, ps->origin, pm->mins, pm->maxs, point, ps->clientNum, mask);
    Vec3Lerp(ps->origin, point, trace.fraction, point);
    PM_trace(pm, &trace, point, pm->mins, pm->maxs, ps->origin, ps->clientNum, mask);
    Vec3Lerp(point, ps->origin, trace.fraction, ps->origin);

    ps->proneDirection = ps->viewangles[YAW];
    Vec3Copy(ps->origin, point);
    point[2] = (float)(ps->origin[2] - 0.25);
    PM_trace(pm, &trace, ps->origin, pm->mins, pm->maxs, point, ps->clientNum, mask);
    if (trace.startsolid || trace.fraction >= 1.0f)
        ps->proneDirectionPitch = 0.0f;
    else
        ps->proneDirectionPitch = PitchForYawOnNormal(ps->proneDirection, trace.normal);

    const float pitch = ps->viewangles[PITCH];
    const float delta = AngleSubtract(ps->proneDirectionPitch, pitch);
    if (delta < -45.0f)
        ps->proneTorsoPitch = pitch - 45.0f;
    else if (delta > 45.0f)
        ps->proneTorsoPitch = pitch + 45.0f;
    else
        ps->proneTorsoPitch = ps->proneDirectionPitch;
}

// jb_mp_s: 0x101E27A0
static void PM_CheckDuck(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    pm->proneChange = 0;
    if (ps->pm_type == PM_SPECTATOR)
    {
        Vec3Set(pm->mins, -8.0f, -8.0f, -8.0f);
        Vec3Set(pm->maxs, 8.0f, 8.0f, 16.0f);
        ps->pm_flags &= ~(PMF_PRONE | PMF_DUCKED);
        if ((pm->cmd.buttons & BUTTON_PRONE) != 0)
        {
            pm->cmd.buttons &= ~BUTTON_PRONE;
            BG_AddEvent(ps, EV_STANCE_FORCE_STAND, 0);
        }
        ps->viewHeightTarget = 0;
        ps->viewHeightCurrent = 0.0f;
        return;
    }

    const bool wasProne = (ps->pm_flags & PMF_PRONE) != 0;
    Vec3Copy(playerMins, pm->mins);
    Vec3Copy(playerMaxs, pm->maxs);
    if (ps->pm_type == PM_DEAD)
    {
        ps->viewHeightTarget = 8;
        PM_ViewHeightAdjust(pm, pml);
        return;
    }
    if ((ps->pm_flags & PMF_VEHICLE_ATTACHED) != 0)
    {
        PM_SetStanceFlag(ps, 0);
        ps->viewHeightTarget = 60;
        BG_AddEvent(ps, EV_STANCE_FORCE_STAND, 0);
        PM_ViewHeightAdjust(pm, pml);
        return;
    }
    if ((ps->pm_flags & PMF_TRAVERSING) != 0)
    {
        PM_SetStanceFlag(ps, 0);
        ps->viewHeightTarget = 60;
        PM_ViewHeightAdjust(pm, pml);
        return;
    }

    if ((ps->eFlags & EF_TURRET_ACTIVE) != 0)
        PM_SetStanceFlag(ps, PMF_DUCKED);
    else if ((ps->pm_flags & (PMF_RESPAWNED | PMF_FROZEN)) == 0)
        PM_CheckStanceButtons(pm);

    if (!ps->viewHeightLerpTime)
    {
        // From standing to prone and back goes through the crouch
        if ((ps->pm_flags & PMF_PRONE) != 0)
        {
            if (ps->viewHeightTarget == 60)
            {
                ps->viewHeightTarget = 40;
            }
            else if (ps->viewHeightTarget != 11)
            {
                ps->viewHeightTarget = 11;
                pm->proneChange = 1;
                BG_PlayAnim(ps, 0, ANIM_BP_TORSO, 0, false, true, true);
                Jump_ActivateSlowdown(ps);
            }
        }
        else if (ps->viewHeightTarget == 11)
        {
            ps->viewHeightTarget = 40;
            pm->proneChange = 1;
            BG_PlayAnim(ps, 0, ANIM_BP_TORSO, 0, false, true, true);
        }
        else
        {
            ps->viewHeightTarget = (ps->pm_flags & PMF_DUCKED) != 0 ? 40 : 60;
        }
    }
    PM_ViewHeightAdjust(pm, pml);

    switch (PM_GetEffectiveStance(ps))
    {
    case PM_STANCE_PRONE:
        pm->maxs[2] = 30.0f;
        ps->eFlags = (ps->eFlags & ~EF_CROUCHING) | EF_PRONE;
        PM_SetStanceFlag(ps, PMF_PRONE);
        break;
    case PM_STANCE_CROUCH:
        pm->maxs[2] = 50.0f;
        ps->eFlags = (ps->eFlags & ~EF_PRONE) | EF_CROUCHING;
        PM_SetStanceFlag(ps, PMF_DUCKED);
        break;
    default:
        pm->maxs[2] = playerMaxs[2];
        ps->eFlags &= ~(EF_CROUCHING | EF_PRONE);
        PM_SetStanceFlag(ps, 0);
        break;
    }

    if ((ps->pm_flags & PMF_PRONE) != 0 && !wasProne)
        PM_StartProne(pm);
}

// ---- footsteps and leg animations ----

// jb_mp_s: 0x101DCDB0
bool PM_ShouldMakeFootsteps(const pmove_t *pm)
{
    const playerState_t *const ps = pm->ps;
    if ((ps->perks & 0x40000) != 0 || PM_GetEffectiveStance(ps) != PM_STANCE_STAND ||
        (ps->pm_flags & PMF_WALKING) != 0)
        return false;
    return pm->xyspeed >= BG_GetPlayerFootstepsThreshold(ps);
}

// jb_mp_s: 0x101DFE30, with the test of the bob cycle that its callers have in line
void PM_FootstepEvent(pmove_t *pm, pml_t *pml, int32_t oldBobCycle, int32_t newBobCycle, bool makeSound)
{
    if ((((newBobCycle + 64) ^ (oldBobCycle + 64)) & 128) == 0 || !makeSound)
        return;
    playerState_t *const ps = pm->ps;
    if (ps->groundEntityNum == ENTITYNUM_NONE)
    {
        if ((ps->pm_flags & PMF_TRAVERSING) != 0)
            Traversal_FootstepEvent(pm);
        return;
    }
    const int32_t event = PM_FootstepType(ps, pml);
    if (event)
        BG_AddEvent(ps, event, (uint8_t)PM_GroundSurfaceType(pml));
}

// jb_mp_s: 0x101DCD70
static bool PM_ShouldFlinch(const playerState_t *ps)
{
    return ps->damageTimer > std::max(ps->damageDuration - BG_GetPlayerDmgTimer_FlinchTime(ps), 0);
}

// Plays a leg and a torso animation. The time of the first that there is, -1 for neither.
static int32_t PM_PlayMoveAnim(playerState_t *ps, int32_t movetype)
{
    const int32_t legs = BG_AnimScriptAnimation(ps, (scriptAnimMoveTypes_t)movetype, ANIM_BP_LEGS);
    const int32_t torso = BG_AnimScriptAnimation(ps, (scriptAnimMoveTypes_t)movetype, ANIM_BP_TORSO);
    return legs > 0 ? legs : torso;
}

// jb_mp_s: 0x101DC3B0. The player's own body has animations of its own on his client.
static int32_t PM_GetFirstPersonAnim(int32_t movetype)
{
    if (bgs->isServer || bgv.player_disable_firstpers_anims.enabled)
        return movetype;
    return movetype >= ANIM_MT_IDLE && movetype <= ANIM_MT_TURNLEFTCR ? movetype + 46 : movetype;
}

// SUQOS: DEVIATION - Client mod: the stock game plays the third person idle here, and the arms jump for a moment.
static int32_t PM_GetSlidingAnim(int32_t movetype)
{
    return bgv.bg_firstPersonIdleFix.enabled ? PM_GetFirstPersonAnim(movetype) : movetype;
}

// jb_mp_s: 0x101E4060. Slides without the player wanting to: stands still, if there is an animation for it.
static bool PM_Footstep_NotTryingToMove(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    if (pm->xyspeed > 120.0f)
        return false;
    if (ps->viewHeightTarget == 11 || ps->viewHeightTarget == 40)
    {
        if (PM_PlayMoveAnim(ps, PM_GetSlidingAnim(ps->viewHeightTarget == 11 ? ANIM_MT_IDLEPRONE : ANIM_MT_IDLECR)) >= 0)
            return true;
    }
    return PM_PlayMoveAnim(ps, PM_GetSlidingAnim(PM_ShouldFlinch(ps) ? ps->flinchYawAnim : ANIM_MT_IDLE)) != -1;
}

// jb_mp_s: 0x101E0560
static int32_t PM_GetTurnAnim(clientInfo_t *ci)
{
    if (ci->turnAnimType && ci->turnAnimEndTime)
        BG_DPrintf("turn anim end time is %i, time is %i\n", ci->turnAnimEndTime, bgs->time);

    int32_t turnAnim = 0;
    if (ci->legs.yawing)
    {
        const float turn = AngleSubtract(ci->legs.yawAngle, ci->torso.yawAngle);
        turnAnim = turn > 0.0f ? ANIM_MT_TURNRIGHT : ANIM_MT_TURNLEFT;
        ci->legs.yawAngle = ci->torso.yawAngle;
        ci->turnAnimType = (uint8_t)turnAnim;
        if (ci->turnAnimEndTime < bgs->time)
            ci->turnAnimEndTime = 0;
    }
    else if (ci->turnAnimEndTime > bgs->time)
    {
        ci->legs.yawAngle = ci->torso.yawAngle;
    }
    else if (ci->turnAnimEndTime)
    {
        ci->turnAnimEndTime = 0;
        ci->legs.yawAngle = ci->torso.yawAngle;
    }
    return turnAnim;
}

// jb_mp_s: 0x101DC7F0
static int32_t PM_GetNotMovingAnim(const playerState_t *ps, int32_t turnAnim)
{
    // jb_mp_s: 0x10513AE4
    static constexpr int32_t notMovingAnims[3][3] = {
        { ANIM_MT_IDLE, ANIM_MT_TURNRIGHT, ANIM_MT_TURNLEFT },
        { ANIM_MT_IDLEPRONE, ANIM_MT_IDLEPRONE, ANIM_MT_IDLEPRONE },
        { ANIM_MT_IDLECR, ANIM_MT_TURNRIGHTCR, ANIM_MT_TURNLEFTCR },
    };
    if (ps->pm_time > 0 && (ps->pm_flags & PMF_TIME_KNOCKBACK) != 0 && ps->flinchYawAnim)
        return ps->flinchYawAnim;
    const int32_t turn = !turnAnim ? 0 : (turnAnim == ANIM_MT_TURNRIGHT ? 1 : 2);
    return notMovingAnims[PM_GetEffectiveStance(ps)][turn];
}

// jb_mp_s: 0x101E4150
static void PM_Footsteps_NotMoving(pmove_t *pm, int32_t stance)
{
    playerState_t *const ps = pm->ps;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    if (pm->xyspeed < 1.0f)
        ps->bobCycle = 0;

    clientInfo_t *const ci = BG_ClientInfo(ps);
    const bool flinch = PM_ShouldFlinch(ps) && !bgs->isInFirstPerson(localClientNum, ci->clientNum);
    int32_t turnAnim = 0;
    if (bgv.player_turnAnims.enabled && stance != PM_STANCE_PRONE)
        turnAnim = PM_GetTurnAnim(ci);
    const int32_t movetype = PM_GetFirstPersonAnim(PM_GetNotMovingAnim(ps, turnAnim));

    int32_t duration;
    if (turnAnim)
    {
        duration = PM_PlayMoveAnim(ps, movetype);
        if (duration > 0 && !ci->turnAnimEndTime)
            ci->turnAnimEndTime = ps->legsAnimDuration + bgs->time;
    }
    else if (flinch)
    {
        int32_t flinchAnim = ps->flinchYawAnim;
        if (flinchAnim != ANIM_MT_STUMBLE_BACKWARD &&
            (flinchAnim < ANIM_MT_FLINCH_FORWARD || flinchAnim > ANIM_MT_FLINCH_RIGHT))
            flinchAnim = 0;
        BG_AnimScriptAnimation(ps, (scriptAnimMoveTypes_t)flinchAnim, ANIM_BP_LEGS);
        BG_AnimScriptAnimation(ps, (scriptAnimMoveTypes_t)flinchAnim, ANIM_BP_TORSO);
        return;
    }
    else
    {
        duration = PM_PlayMoveAnim(ps, movetype);
    }
    if (duration < 0)
    {
        const int32_t idleAnim = flinch ? ANIM_MT_FLINCH_FORWARD : ANIM_MT_IDLE;
        PM_PlayMoveAnim(ps, ps->viewHeightTarget == 40 ? ANIM_MT_IDLECR : idleAnim);
    }
}

// jb_mp_s: 0x101DE350
static void PM_SetStrafeCondition(const pmove_t *pm)
{
    const float move[2] = { (float)pm->cmd.forwardmove, (float)pm->cmd.rightmove };
    const float length = Vec2Length(move);
    const float forward = length == 0.0f ? move[0] : (float)(1.0 / length * move[0]);
    const float cosAngle = bgv.player_strafeAnimCosAngle.value;

    int32_t strafing = ANIM_STRAFE_NOT;
    if (cosAngle <= length)
    {
        if (forward > cosAngle)
            strafing = ANIM_STRAFE_FORE;
        else if (forward < -cosAngle)
            strafing = ANIM_STRAFE_BACK;
        else
            strafing = pm->cmd.rightmove <= 0 ? ANIM_STRAFE_LEFT : ANIM_STRAFE_RIGHT;
    }
    BG_ClientInfo(pm->ps)->clientConditions[ANIM_COND_STRAFING] = strafing;
}

// jb_mp_s: 0x101DC370
static float PM_GetBobMove(int32_t stance, bool walking, float xyspeed, float maxSpeed, bool sprinting)
{
    // jb_mp_s: 0x10513B08
    static constexpr float bobMoves[3][2] = { { 0.335f, 0.305f }, { 0.25f, 0.24f }, { 0.34f, 0.315f } };
    const float bobMove = stance == PM_STANCE_STAND && sprinting ? bgv.player_sprintCameraBob.value
                                                                : bobMoves[stance][walking];
    return (float)((double)(float)((double)xyspeed / maxSpeed) * bobMove);
}

// jb_mp_s: 0x101E48B0
static void PM_Footsteps(pmove_t *pm, pml_t *pml)
{
    // jb_mp_s: 0x10513B20
    static constexpr int32_t moveAnims[3][2] = {
        { ANIM_MT_RUN, ANIM_MT_WALK },
        { ANIM_MT_WALKPRONE, ANIM_MT_WALKPRONE },
        { ANIM_MT_RUNCR, ANIM_MT_WALKCR },
    };

    playerState_t *const ps = pm->ps;
    if (ps->pm_type >= PM_DEAD)
        return;
    if (ps->scriptedAnim)
    {
        BG_AnimScriptEvent(ps, ANIM_ET_SCRIPTEVENT, false, false);
        return;
    }

    pm->xyspeed = Vec2Length(ps->velocity);
    if ((ps->eFlags & EF_TURRET_ACTIVE) != 0)
    {
        if ((ps->pm_flags & PMF_PRONE) != 0)
            PM_PlayMoveAnim(ps, ANIM_MT_IDLEPRONE);
        else
            PM_PlayMoveAnim(ps, (ps->pm_flags & PMF_DUCKED) != 0 ? ANIM_MT_IDLECR : ANIM_MT_IDLE);
        return;
    }

    const int32_t stance = PM_GetEffectiveStance(ps);
    const bool walking = (ps->pm_flags & PMF_WALKING) != 0 || ps->leanf != 0.0f;
    bool sprinting = (ps->pm_flags & PMF_SPRINTING) != 0;
    const bool dashing = (ps->coverState.flags & COVER_IN_COVER) != 0 &&
        (ps->coverState.flags & COVER_MODE_DASH) != 0;
    if (dashing)
    {
        sprinting = true;
    }
    else if (bgv.player_moveThreshhold.value > pm->xyspeed || ps->pm_type == PM_NORMAL_LINKED)
    {
        PM_Footsteps_NotMoving(pm, stance);
        return;
    }
    if (!pm->cmd.forwardmove && !pm->cmd.rightmove && PM_Footstep_NotTryingToMove(pm))
        return;

    PM_SetStrafeCondition(pm);
    const int32_t movetype = PM_GetFirstPersonAnim(moveAnims[stance][walking]);
    const int32_t legs = BG_AnimScriptAnimation(ps, (scriptAnimMoveTypes_t)movetype, ANIM_BP_LEGS);
    const int32_t torso = BG_AnimScriptAnimation(ps, (scriptAnimMoveTypes_t)movetype, ANIM_BP_TORSO);
    if (legs <= 0 && torso < 0)
        PM_PlayMoveAnim(ps, ANIM_MT_IDLE);

    const float maxSpeed = PM_GetMaxMoveSpeed(pm, walking, sprinting);
    const float bobMove = PM_GetBobMove(stance, walking, dashing ? maxSpeed : pm->xyspeed, maxSpeed, sprinting);
    const int32_t oldBobCycle = ps->bobCycle;
    ps->bobCycle = (uint8_t)(int32_t)((double)(float)pml->msec * bobMove + (float)oldBobCycle);
    PM_FootstepEvent(pm, pml, oldBobCycle, ps->bobCycle, PM_ShouldMakeFootsteps(pm));
}

// jb_mp_s: 0x101DD3A0
static void PM_FoliageSounds(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const float minSpeed = bgv.bg_foliagesnd_minspeed.value;
    if (minSpeed > pm->xyspeed)
    {
        if (ps->foliageSoundTime + bgv.bg_foliagesnd_resetinterval.integer < pm->cmd.serverTime)
            ps->foliageSoundTime = 0;
        return;
    }
    const float fast = (float)std::min(
        ((double)pm->xyspeed - minSpeed) / ((double)bgv.bg_foliagesnd_maxspeed.value - minSpeed), 1.0);
    const int32_t slowInterval = bgv.bg_foliagesnd_slowinterval.integer;
    const int32_t interval = (int32_t)((double)(float)(bgv.bg_foliagesnd_fastinterval.integer - slowInterval) * fast +
        (float)slowInterval);
    if (ps->foliageSoundTime + interval >= pm->cmd.serverTime)
        return;

    float mins[3];
    float maxs[3];
    Vec3Scale(pm->mins, 0.75f, mins);
    Vec3Set(maxs, pm->maxs[0] * 0.75f, pm->maxs[1] * 0.75f, (float)(pm->maxs[2] * 0.8999999761581421));
    trace_t trace;
    PM_playerTrace(pm, &trace, ps->origin, mins, maxs, ps->origin, ps->clientNum, CONTENTS_FOLIAGE);
    if (trace.startsolid)
    {
        BG_AddEvent(ps, EV_FOLIAGE_SOUND, 0);
        ps->foliageSoundTime = pm->cmd.serverTime;
    }
}

// ---- timers and the order of work ----

static void PM_DropTimer(int32_t *timer, int32_t msec)
{
    if (*timer > 0)
        *timer = std::max(*timer - msec, 0);
}

// jb_mp_s: 0x101DC2A0
void PM_DropTimers(playerState_t *ps, const pml_t *pml)
{
    if (ps->pm_time)
    {
        if (pml->msec < ps->pm_time)
        {
            ps->pm_time -= pml->msec;
        }
        else
        {
            if ((ps->pm_flags & PMF_JUMPING) != 0)
                Jump_ClearState(ps);
            ps->pm_flags &= ~(PMF_TIME_HARDLANDING | PMF_TIME_KNOCKBACK | PMF_JUMPING);
            ps->pm_time = 0;
        }
    }
    PM_DropTimer(&ps->legsTimer, pml->msec);
    PM_DropTimer(&ps->torsoTimer, pml->msec);
}

// jb_mp_s: 0x101DC200
static void PM_UpdatePlayerWalkingFlag(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    ps->pm_flags &= ~PMF_WALKING;
    if (ps->pm_type >= PM_DEAD)
        return;
    const bool onFoot = ((ps->pm_flags & PMF_TRAVERSING) == 0 && ps->groundEntityNum != ENTITYNUM_NONE) ||
        ps->pm_type == PM_NORMAL_LINKED;
    if ((pm->cmd.buttons & BUTTON_WALK) != 0 && onFoot)
    {
        if ((ps->otherFlags & 4) != 0)
            ps->pm_flags |= PMF_WALKING;
        return;
    }
    if ((pm->cmd.buttons & BUTTON_ADS) != 0 && (ps->pm_flags & (PMF_SPRINTING | PMF_PRONE)) == 0 &&
        (ps->pm_flags & PMF_SIGHT_AIMING) != 0 && !BG_IsReloading(ps->weaponstate))
        ps->pm_flags |= PMF_WALKING;
}

// jb_mp_s: 0x101E4D50
static void PM_EndTraversal(pmove_t *pm)
{
    if ((pm->ps->pm_flags & PMF_TRAVERSING) != 0)
    {
        Traversal_Abort(pm);
        pm->ps->pm_flags |= PMF_TRAVERSE_ENDED;
    }
}

// Held by something else: a link, or a turret.
static void PM_HoldStill(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    ps->groundEntityNum = ENTITYNUM_NONE;
    pml->walking = 0;
    pml->groundPlane = 0;
    pml->almostGroundPlane = 0;
    Vec3Clear(ps->velocity);
    PM_UpdateAimDownSightFlag(pm, pml);
    PM_UpdatePlayerWalkingFlag(pm);
    PM_DropTimers(ps, pml);
    PM_CheckDuck(pm, pml);
    PM_Footsteps(pm, pml);
}

static void PM_ClearMoveInput(usercmd_t *cmd)
{
    cmd->forwardmove = 0;
    cmd->rightmove = 0;
}

// Takes from the command what the player may not do now.
static void PM_RestrictCommand(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    bool stop = true;
    if ((ps->pm_flags & PMF_FROZEN) != 0)
        pm->cmd.buttons &= BUTTON_PRONE | BUTTON_CROUCH | BUTTON_TEMP_STANCE;
    else if ((ps->pm_flags & PMF_RESPAWNED) != 0)
        pm->cmd.buttons &= BUTTON_ATTACK | BUTTON_PRONE | BUTTON_CROUCH | BUTTON_TEMP_STANCE;
    else
        stop = ps->weaponstate == WEAPON_FIRING && ps->weapon &&
            BG_GetWeaponDef(ps->weapon)->freezeMovementWhenFiring;
    if (stop)
    {
        PM_ClearMoveInput(&pm->cmd);
        Vec3Clear(ps->velocity);
    }
    if ((pm->cmd.buttons & BUTTON_IN_MENU) != 0)
    {
        pm->cmd.buttons &= 0x20001B42;
        PM_ClearMoveInput(&pm->cmd);
    }

    ps->pm_flags &= ~PMF_NO_PRONE;
    if (ps->pm_type >= PM_DEAD)
        pm->tracemask &= ~CONTENTS_BODY;

    // Moving while prone takes the hands off the weapon
    if ((ps->pm_flags & PMF_PRONE) == 0 || BG_UsingSniperScope(ps))
    {
        ps->pm_flags &= ~PMF_PRONEMOVE_OVERRIDDEN;
    }
    else if (std::abs(pm->cmd.forwardmove) > std::abs(pm->oldcmd.forwardmove) ||
        std::abs(pm->cmd.rightmove) > std::abs(pm->oldcmd.rightmove))
    {
        if (PM_InteruptWeaponWithProneMove(ps))
        {
            ps->pm_flags &= ~PMF_PRONEMOVE_OVERRIDDEN;
            PM_ExitAimDownSight(ps);
        }
    }
    else if ((ps->pm_flags & PMF_SIGHT_AIMING) == 0)
    {
        switch (ps->weaponstate)
        {
        case WEAPON_READY:
        case WEAPON_RAISING:
        case WEAPON_RAISING_ALTSWITCH:
        case WEAPON_RAISING_SILENCER_ON:
        case WEAPON_RAISING_SILENCER_OFF:
        case WEAPON_DROPPING:
        case WEAPON_DROPPING_QUICK:
        case WEAPON_RELOADING:
            ps->pm_flags &= ~PMF_PRONEMOVE_OVERRIDDEN;
            break;
        default:
            break;
        }
    }
}

// The change of place in this frame may be less than the velocity says: then it is the velocity. Runs at the end.
static void PM_FinishVelocity(playerState_t *ps, const pml_t *pml)
{
    float move[3];
    Vec3Sub(ps->origin, pml->previous_origin, move);
    const float realSpeedSq = (float)(Vec3Dot(move, move) / ((double)pml->frametime * pml->frametime));
    if (realSpeedSq != 0.0f && Vec3Dot(ps->velocity, ps->velocity) * 0.25 > realSpeedSq)
        Vec3Scale(move, 1.0f / pml->frametime, ps->velocity);

    const float follow = pml->frametime > 1.0f ? 1.0f : pml->frametime;
    for (int32_t i = 0; i < 2; ++i)
        ps->oldVelocity[i] = (float)((double)(float)((double)ps->velocity[i] - ps->oldVelocity[i]) * follow +
            ps->oldVelocity[i]);
    SnapVector(ps->velocity);
}

// jb_mp_s: 0x101E54C0
static void PmoveSingle(pmove_t *pm, bool replay)
{
    playerState_t *const ps = pm->ps;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    BG_AnimUpdatePlayerStateConditions(pm);
    PM_RestrictCommand(pm);

    const int32_t stance = PM_GetEffectiveStance(ps);
    if ((ps->pm_flags & PMF_SIGHT_AIMING) != 0 && stance == PM_STANCE_PRONE && !BG_UsingSniperScope(ps))
        PM_ClearMoveInput(&pm->cmd);

    if ((pm->cmd.buttons & BUTTON_IN_MENU) != 0)
        ps->eFlags |= EF_IN_MENU;
    else
        ps->eFlags &= ~EF_IN_MENU;
    ps->eFlags &= ~EF_FIRING;
    if (ps->pm_type != PM_INTERMISSION && (ps->pm_flags & PMF_RESPAWNED) == 0 &&
        (ps->weaponstate == WEAPON_READY || ps->weaponstate == WEAPON_FIRING) &&
        ps->ammoclip[BG_GetWeaponDef(ps->weapon)->iClipIndex] && (pm->cmd.buttons & BUTTON_ATTACK) != 0)
        ps->eFlags |= EF_FIRING;
    if (ps->pm_type < PM_DEAD && (pm->cmd.buttons & (BUTTON_ATTACK | BUTTON_PRONE)) == 0)
        ps->pm_flags &= ~PMF_RESPAWNED;

    pml_t pml = {};
    pml.msec = std::clamp(pm->cmd.serverTime - ps->commandTime, 1, 200);
    ps->commandTime = pm->cmd.serverTime;
    Vec3Copy(ps->origin, pml.previous_origin);
    Vec3Copy(ps->velocity, pml.previous_velocity);
    pml.frametime = (float)((float)pml.msec * 0.001000000047497451);

    PM_AdjustAimSpreadScale(pm, &pml);
    if (ps->pm_type != PM_UNKNOWN_7 && ps->pm_type != PM_UNKNOWN_10)
        PM_UpdateViewAngles(ps, (float)pml.msec, &pm->cmd, pm->handler);
    AngleVectors(ps->viewangles, pml.forward, pml.right, pml.up);

    if (pm->cmd.forwardmove < 0)
        ps->pm_flags |= PMF_BACKWARDS_RUN;
    else if (pm->cmd.forwardmove > 0 || pm->cmd.rightmove)
        ps->pm_flags &= ~PMF_BACKWARDS_RUN;
    if (ps->pm_type >= PM_LASTSTAND)
        PM_ClearMoveInput(&pm->cmd);
    if (stance == PM_STANCE_PRONE && (ps->pm_flags & PMF_PRONEMOVE_OVERRIDDEN) != 0)
        PM_ClearMoveInput(&pm->cmd);

    PM_UpdateSprint(pm);

    if ((ps->pm_flags & PMF_MOVING_BODY) != 0 &&
        ((ps->pm_flags & PMF_UNKNOWN_40000) != 0 || ps->pm_type == PM_UNKNOWN_7 || ps->pm_type == PM_UNKNOWN_10))
        MoveBody_Move(pm, ps);
    if ((ps->pm_flags & PMF_UNKNOWN_40000) != 0)
    {
        if ((ps->pm_flags & PMF_TRAVERSING) != 0)
            Traversal_Abort(pm);
        PM_Weapon_CheckForGrenadeThrowCancel(pm);
        return;
    }

    switch (ps->pm_type)
    {
    case PM_NORMAL_LINKED:
    case PM_DEAD_LINKED:
        PM_EndTraversal(pm);
        PM_HoldStill(pm, &pml);
        PM_Weapon(pm, &pml);
        return;
    case PM_NOCLIP:
        PM_EndTraversal(pm);
        PM_UpdateAimDownSightFlag(pm, &pml);
        PM_UpdatePlayerWalkingFlag(pm);
        PM_DropTimers(ps, &pml);
        PM_NoclipMove(pm, &pml);
        PM_UpdateAimDownSightLerp(pm, &pml);
        return;
    case PM_UFO:
        PM_EndTraversal(pm);
        PM_UpdateAimDownSightFlag(pm, &pml);
        PM_UpdatePlayerWalkingFlag(pm);
        ps->viewHeightCurrent = 32.5f;
        PM_DropTimers(ps, &pml);
        PM_UFOMove(pm, &pml);
        PM_UpdateAimDownSightLerp(pm, &pml);
        return;
    case PM_SPECTATOR:
        PM_EndTraversal(pm);
        PM_UpdateAimDownSightFlag(pm, &pml);
        PM_UpdatePlayerWalkingFlag(pm);
        PM_CheckDuck(pm, &pml);
        PM_DropTimers(ps, &pml);
        PM_FlyMove(pm, &pml);
        PM_UpdateAimDownSightLerp(pm, &pml);
        return;
    case PM_INTERMISSION:
        PM_EndTraversal(pm);
        PM_UpdateAimDownSightFlag(pm, &pml);
        PM_UpdateAimDownSightLerp(pm, &pml);
        return;
    case PM_LASTSTAND:
        PM_EndTraversal(pm);
        ps->eFlags &= ~EF_TURRET_ACTIVE;
        break;
    case PM_UNKNOWN_7:
        return;
    case PM_UNKNOWN_10:
        PM_EndTraversal(pm);
        PM_Weapon_CheckForGrenadeThrowCancel(pm);
        return;
    default:
        break;
    }

    if ((ps->eFlags & EF_TURRET_ACTIVE) != 0)
    {
        PM_EndTraversal(pm);
        PM_HoldStill(pm, &pml);
        PM_ResetWeaponState(ps);
        return;
    }

    if ((ps->pm_flags & PMF_TRAVERSING) == 0)
    {
        PM_CheckDuck(pm, &pml);
        PM_GroundTrace(pm, &pml);
    }
    if ((ps->pm_flags & PMF_MOVING_BODY) != 0)
    {
        MoveBody_Move(pm, ps);
    }
    else
    {
        if (ps->pm_type < PM_DEAD && (ps->customAnimState.flags & 1) != 0)
            CustomAnim_Start(pm);
        if ((ps->pm_flags & PMF_CUSTOM_ANIM) != 0)
        {
            CustomAnim_Move(pm, &pml);
            PM_DropTimers(ps, &pml);
            PM_Weapon(pm, &pml);
            return;
        }
    }

    Traversal_Check(pm, &pml);
    if ((ps->pm_flags & PMF_TRAVERSING) != 0)
    {
        ps->groundEntityNum = ENTITYNUM_NONE;
        pml.groundPlane = 0;
        pml.walking = 0;
        PM_UpdateAimDownSightFlag(pm, &pml);
        PM_UpdatePlayerWalkingFlag(pm);
        PM_CheckDuck(pm, &pml);
        PM_DropTimers(ps, &pml);
        Traversal_Move(pm, &pml);
        if (Jump_Check(pm, &pml))
        {
            PM_AirMove(pm, &pml);
        }
        else
        {
            PM_SetMovementDir(pm, &pml);
            PM_Weapon(pm, &pml);
        }
        return;
    }

    PM_UpdateAimDownSightFlag(pm, &pml);
    PM_UpdatePlayerWalkingFlag(pm);
    PM_UpdatePronePitch(pm, &pml);
    PM_DropTimers(ps, &pml);
    if (ps->pm_type >= PM_LASTSTAND && pml.walking)
        PM_DeadMove(ps);
    if ((ps->pm_flags & PMF_MOVING_BODY) == 0 && ps->pm_type < PM_DEAD)
        Cover_Check(pm, &pml, replay);

    if ((ps->coverState.flags & COVER_IN_COVER) != 0)
    {
        if (ps->pm_type >= PM_DEAD)
        {
            Cover_ExitDead(ps, localClientNum, pm->cmd.buttons);
        }
        else
        {
            Cover_Move(pm, &pml);
            if ((ps->coverState.flags & COVER_MODE_EXIT_COVER) != 0 && pml.walking)
                PM_WalkMove(pm, &pml);
        }
    }
    else if (pml.walking)
    {
        PM_WalkMove(pm, &pml);
    }
    else
    {
        PM_AirMove(pm, &pml);
    }

    PM_GroundTrace(pm, &pml);
    PM_Footsteps(pm, &pml);
    PM_Weapon(pm, &pml);
    PM_FoliageSounds(pm);
    PM_FinishVelocity(ps, &pml);
}

// PmoveSingle with what the Client mod's dvars change in the command and in what stops the player.
static void PM_MoveOneStep(pmove_t *pm, bool replay)
{
    const uint32_t sprint = pm->cmd.buttons & BUTTON_SPRINT;
    const bool holdsSprint = bgv.pm_adsStopsSprint.enabled && (pm->cmd.buttons & BUTTON_ADS) != 0;
    const uint32_t clips = (uint32_t)pm->tracemask & (CONTENTS_PLAYERCLIP | CONTENTS_VEHICLECLIP);
    const bool dropsBarriers = bgv.bg_disableBarrierClips.enabled && (clips & CONTENTS_PLAYERCLIP) != 0;
    if (dropsBarriers)
        pm->tracemask = (pm->tracemask & ~CONTENTS_PLAYERCLIP) | CONTENTS_VEHICLECLIP;
    PmoveSingle(pm, replay);
    if (dropsBarriers)
        pm->tracemask = (pm->tracemask & ~CONTENTS_VEHICLECLIP) | clips;
    if (holdsSprint)
        pm->cmd.buttons = (pm->cmd.buttons & ~BUTTON_SPRINT) | sprint;
}

// jb_mp_s: 0x101E6020
void Pmove(pmove_t *pm, bool replay)
{
    playerState_t *const ps = pm->ps;
    const int32_t finalTime = pm->cmd.serverTime;
    if (finalTime < ps->commandTime)
        return;
    if (finalTime > ps->commandTime + 1000)
        ps->commandTime = finalTime - 1000;
    pm->numtouch = 0;
    while (ps->commandTime != finalTime)
    {
        pm->cmd.serverTime = ps->commandTime + std::min(finalTime - ps->commandTime, 66);
        PM_MoveOneStep(pm, replay);
        pm->oldcmd = pm->cmd;
    }
    // SUQOS: the DLL calls bgs_t::unknown_160508 here for PM_UNKNOWN_10. It is null in the server and in the client,
    // so that type cannot occur in multiplayer.
}

} // namespace qos
