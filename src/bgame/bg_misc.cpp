// Trajectories, the prone check, and what of a player goes into his entity.

#include "bg_local.h"
#include "universal/snap_float.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace qos
{

using namespace bg_math;

thread_local bgs_t *bgs;

static BGHooks bg_hooks;
static shellshock_parms_t bg_shellshockParms[MAX_SHELLSHOCKS]; // jb_mp_s: 0x118E8BD0

void BG_SetHooks(const BGHooks &hooks)
{
    bg_hooks = hooks;
}

void BG_Error(const char *format, ...)
{
    char text[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (bg_hooks.error)
        bg_hooks.error(text);
    fprintf(stderr, "%s", text);
    std::abort();
}

void BG_Printf(const char *format, ...)
{
    char text[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (bg_hooks.print)
        bg_hooks.print(17, text);
}

void BG_DPrintf(const char *format, ...)
{
    if (!bg_hooks.dprint)
        return;
    char text[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    bg_hooks.dprint(17, text);
}

static void ReadInfoPart(const char **info, char *text)
{
    int32_t length = 0;
    if (**info == '\\')
        ++*info;
    while (**info && **info != '\\')
    {
        if (length < INFO_PART_SIZE - 1)
            text[length++] = **info;
        ++*info;
    }
    text[length] = 0;
}

bool BG_NextInfoPair(const char **info, char *key, char *value)
{
    if (**info != '\\')
        return false;
    ReadInfoPart(info, key);
    ReadInfoPart(info, value);
    return true;
}

shellshock_parms_t *BG_GetShellshockParms(int32_t index)
{
    if ((uint32_t)index >= (uint32_t)MAX_SHELLSHOCKS)
        BG_Error("BG_GetShellshockParms: bad index %i\n", index);
    return &bg_shellshockParms[index];
}

static int32_t SecondsToMsec(float seconds)
{
    return SnapFloatToInt((float)(seconds * 1000.0));
}

static void CopyText(char *to, size_t size, const char *from)
{
    snprintf(to, size, "%s", from ? from : "");
}

// jb_mp_s: 0x1020E630
void BG_SetShellShockParmsFromDvars(shellshock_parms_t *parms, const float *busVolumes, int32_t busCount)
{
    parms->screenBlend.blurredEffectTime = SecondsToMsec(bgv.bg_shock_screenBlurBlendTime.value);
    parms->screenBlend.blurredFadeTime = SecondsToMsec(bgv.bg_shock_screenBlurBlendFadeTime.value);
    parms->screenBlend.flashShotFadeTime = SecondsToMsec(bgv.bg_shock_screenFlashShotFadeTime.value);
    parms->screenBlend.flashWhiteFadeTime = SecondsToMsec(bgv.bg_shock_screenFlashWhiteFadeTime.value);
    parms->screenBlend.type = bgv.bg_shock_screenType.integer;
    const float period = bgv.bg_shock_viewKickPeriod.value;
    parms->view.fadeTime = 3000;
    parms->view.kickRate = (float)(0.001000000047497451 / (0.001000000047497451 - period >= 0.0 ? 0.001f : period));
    parms->view.kickRadius = bgv.bg_shock_viewKickRadius.value;

    parms->sound.affect = bgv.bg_shock_sound.enabled;
    CopyText(parms->sound.loop, sizeof(parms->sound.loop), bgv.bg_shock_soundLoop.string);
    CopyText(parms->sound.loopSilent, sizeof(parms->sound.loopSilent), bgv.bg_shock_soundLoopSilent.string);
    CopyText(parms->sound.end, sizeof(parms->sound.end), bgv.bg_shock_soundEnd.string);
    CopyText(parms->sound.endAbort, sizeof(parms->sound.endAbort), bgv.bg_shock_soundEndAbort.string);
    parms->sound.fadeInTime = SecondsToMsec(bgv.bg_shock_soundFadeInTime.value);
    parms->sound.fadeOutTime = SecondsToMsec(bgv.bg_shock_soundFadeOutTime.value);
    parms->sound.loopFadeTime = SecondsToMsec(bgv.bg_shock_soundLoopFadeTime.value);
    parms->sound.loopEndDelay = SecondsToMsec(bgv.bg_shock_soundLoopEndDelay.value);
    const BGDvar &roomType = bgv.bg_shock_soundRoomType;
    CopyText(parms->sound.roomtype, sizeof(parms->sound.roomtype), roomType.enumNames[roomType.integer]);
    parms->sound.drylevel = bgv.bg_shock_soundDryLevel.value;
    parms->sound.wetlevel = bgv.bg_shock_soundWetLevel.value;
    parms->sound.modEndDelay = SecondsToMsec(bgv.bg_shock_soundModEndDelay.value);
    for (int32_t i = 0; i < busCount && i < MAX_SHELLSHOCK_BUSES; ++i)
        parms->sound.busVolume[i] = ClampFloat(busVolumes[i], 0.0f, 1.0f);

    parms->lookControl.affect = bgv.bg_shock_lookControl.enabled;
    parms->lookControl.fadeTime = SecondsToMsec(bgv.bg_shock_lookControl_fadeTime.value);
    parms->lookControl.mouseSensitivity = bgv.bg_shock_lookControl_mousesensitivityscale.value;
    parms->lookControl.maxPitchSpeed = bgv.bg_shock_lookControl_maxpitchspeed.value;
    parms->lookControl.maxYawSpeed = bgv.bg_shock_lookControl_maxyawspeed.value;
    parms->affectsMovement = bgv.bg_shock_movement.enabled;
}

// ---- trajectories ----

static float SecondsBetween(int32_t from, int32_t to)
{
    return (float)((float)(to - from) * 0.001000000047497451);
}

// jb_mp_s: 0x1020FE60
void BG_EvaluateTrajectory(const trajectory_t *tr, int32_t atTime, float *result)
{
    switch (tr->trType)
    {
    case TR_STATIONARY:
    case TR_INTERPOLATE:
    case TR_PHYSICS:
    case TR_RAGDOLL:
    case TR_CONVEYOR:
        Vec3Copy(tr->trBase, result);
        break;
    case TR_LINEAR:
        Vec3Mad(tr->trBase, SecondsBetween(tr->trTime, atTime), tr->trDelta, result);
        break;
    case TR_LINEAR_STOP:
    {
        const int32_t endTime = tr->trTime + tr->trDuration;
        float deltaTime = SecondsBetween(tr->trTime, atTime > endTime ? endTime : atTime);
        if (deltaTime < 0.0f)
            deltaTime = 0.0f;
        Vec3Mad(tr->trBase, deltaTime, tr->trDelta, result);
        break;
    }
    case TR_SINE:
    {
        const float deltaTime = (float)(atTime - tr->trTime) / (float)tr->trDuration;
        const float phase = std::sin((float)(deltaTime * 3.141592741012573 * 2.0));
        Vec3Mad(tr->trBase, phase, tr->trDelta, result);
        break;
    }
    case TR_GRAVITY:
    {
        const float deltaTime = SecondsBetween(tr->trTime, atTime);
        Vec3Mad(tr->trBase, deltaTime, tr->trDelta, result);
        result[2] = (float)(result[2] - deltaTime * 400.0 * deltaTime);
        break;
    }
    case TR_ACCELERATE:
    {
        const int32_t endTime = tr->trTime + tr->trDuration;
        const float deltaTime = SecondsBetween(tr->trTime, atTime > endTime ? endTime : atTime);
        const float phase = (float)(Vec3Length(tr->trDelta) / ((float)tr->trDuration * 0.001000000047497451));
        Vec3NormalizeTo(tr->trDelta, result);
        const float scale = (float)(phase * 0.5 * deltaTime * deltaTime);
        Vec3Mad(tr->trBase, scale, result, result);
        break;
    }
    case TR_DECELERATE:
    {
        const int32_t endTime = tr->trTime + tr->trDuration;
        const float deltaTime = SecondsBetween(tr->trTime, atTime > endTime ? endTime : atTime);
        const float phase = (float)(Vec3Length(tr->trDelta) / ((float)tr->trDuration * 0.001000000047497451));
        float dir[3];
        Vec3NormalizeTo(tr->trDelta, dir);
        float linear[3];
        Vec3Mad(tr->trBase, deltaTime, tr->trDelta, linear);
        Vec3Mad(linear, (float)(-phase * 0.5 * deltaTime * deltaTime), dir, result);
        break;
    }
    default:
        BG_Error("BG_EvaluateTrajectory: unknown trType: %i", (int32_t)tr->trType);
    }
}

// jb_mp_s: 0x10212B60. The slopes of the sine and of the accelerations are as wrong as in the DLL.
void BG_EvaluateTrajectoryDelta(const trajectory_t *tr, int32_t atTime, float *result)
{
    const int32_t endTime = tr->trTime + tr->trDuration;
    Vec3Clear(result);
    switch (tr->trType)
    {
    case TR_STATIONARY:
    case TR_INTERPOLATE:
    case TR_CONVEYOR:
        break;
    case TR_LINEAR:
        Vec3Copy(tr->trDelta, result);
        break;
    case TR_LINEAR_STOP:
        if (atTime <= endTime)
            Vec3Copy(tr->trDelta, result);
        break;
    case TR_SINE:
    {
        const float deltaTime = (float)((double)(atTime - tr->trTime) / (double)tr->trDuration);
        const float phase = (float)(std::cos((float)(deltaTime * 3.141592741012573 * 2.0)) * 0.5);
        Vec3Scale(tr->trDelta, phase, result);
        break;
    }
    case TR_GRAVITY:
        Vec3Copy(tr->trDelta, result);
        result[2] = (float)(result[2] - SecondsBetween(tr->trTime, atTime) * 800.0);
        break;
    case TR_ACCELERATE:
        if (atTime <= endTime)
        {
            const float deltaTime = SecondsBetween(tr->trTime, atTime);
            Vec3Scale(tr->trDelta, deltaTime * deltaTime, result);
        }
        break;
    case TR_DECELERATE:
        if (atTime <= endTime)
            Vec3Scale(tr->trDelta, SecondsBetween(tr->trTime, atTime), result);
        break;
    default:
        BG_Error("BG_EvaluateTrajectoryDelta: unknown trType: %i", (int32_t)tr->trType);
    }
}

// ---- prone ----

// jb_mp_s: 0x1020EE20
bool BG_CheckProne(int32_t passEntityNum, const float *origin, float radius, float height, float yaw,
    float *torsoPitch, float *waistPitch, bool isAlreadyProne, bool isOnGround, bool isSlopeWalkable,
    uint8_t handler, float feetDist)
{
    constexpr float FEET_RADIUS = 6.0f;
    constexpr double WAIST_DIST = 48.0;

    // SUQOS: DEVIATION - Client mod: bg_disableBarrierClips
    const uint32_t mask = bgv.bg_disableBarrierClips.enabled
        ? (MASK_DEADSOLID & ~CONTENTS_PLAYERCLIP) | CONTENTS_VEHICLECLIP
        : (uint32_t)MASK_DEADSOLID;
    const auto traceFn = BG_GetPmoveHandler(handler).trace;
    trace_t trace;
    float mins[3];
    float maxs[3];
    float start[3];
    float end[3];
    bool fits = true;

    // In the air a body that does not fit is let through with level angles
    const auto fail = [&]() {
        if (isOnGround)
            return false;
        if (torsoPitch)
            *torsoPitch = 0.0f;
        if (waistPitch)
            *waistPitch = 0.0f;
        return true;
    };

    if (!isAlreadyProne)
    {
        Vec3Set(mins, -radius, -radius, 0.0f);
        Vec3Set(maxs, radius, radius, height);
        Vec3Copy(origin, start);
        Vec3Copy(origin, end);
        end[2] = end[2] + 10.0f;
        traceFn(&trace, start, mins, maxs, end, passEntityNum, mask);
        if (trace.allsolid)
            return false;
    }
    if (isOnGround && !isSlopeWalkable)
        return false;

    // From the head back to the feet
    Vec3Set(mins, -FEET_RADIUS, -FEET_RADIUS, -FEET_RADIUS);
    Vec3Set(maxs, FEET_RADIUS, FEET_RADIUS, FEET_RADIUS);
    const float backAngles[3] = { 0.0f, (float)(yaw - 180.0), 0.0f };
    float back[3];
    AngleVectors(backAngles, back, nullptr, nullptr);
    const float headHeight = (float)(height - 6.0);
    const double feetReach = feetDist - 6.0;
    Vec3Copy(origin, start);
    start[2] = (float)((double)origin[2] + headHeight);
    Vec3Mad(start, feetReach, back, end);
    traceFn(&trace, start, mins, maxs, end, passEntityNum, mask);

    bool hitBehind = false;
    float behindDist = feetDist;
    if (trace.fraction < 1.0f)
    {
        if (!isOnGround)
            return false;
        hitBehind = true;
        behindDist = (float)(trace.fraction * feetReach + 6.0);
        if (radius + 2.0 > behindDist)
            return false;
        const float neededDist = (float)(headHeight * 0.699999988079071 + 48.0);
        if (neededDist > behindDist)
        {
            // Again, going up
            float delta[3];
            end[2] = end[2] + 22.0f;
            Vec3Sub(end, start, delta);
            const float length = Vec3NormalizeTo(delta, back);
            traceFn(&trace, start, mins, maxs, end, passEntityNum, mask);
            if (trace.fraction >= 1.0f)
            {
                hitBehind = false;
                behindDist = feetDist;
            }
            else
            {
                behindDist = (float)((double)length * trace.fraction + 6.0);
                if (neededDist > behindDist)
                    return false;
            }
        }
    }
    float feet[3];
    Vec3Lerp(start, end, trace.fraction, feet);

    // Down to the waist
    Vec3Mad(origin, WAIST_DIST, back, start);
    start[2] = (float)((double)start[2] + headHeight);
    Vec3Copy(start, end);
    const float downDist = (float)(radius * 2.5 + headHeight - 6.0);
    end[2] = (float)((double)start[2] - downDist);
    traceFn(&trace, start, mins, maxs, end, passEntityNum, mask);
    if (trace.fraction == 1.0f)
        return fail();
    if (!trace.walkable)
        return false;
    float waist[3];
    Vec3Lerp(start, end, trace.fraction, waist);
    const float waistTraceZ = waist[2];
    waist[2] = (float)((double)waistTraceZ - 6.0);

    float feetStart[3];
    if (hitBehind)
    {
        const float waistDrop = (float)((double)trace.fraction * downDist + 6.0);
        if (waistDrop * -0.75 > (double)behindDist - waistDrop)
            return fail();
        float dir[3];
        dir[0] = (float)(back[0] * 6.0 + (float)((double)feet[0] - waist[0]));
        dir[1] = (float)(back[1] * 6.0 + (float)((double)feet[1] - waist[1]));
        dir[2] = (float)((float)(back[2] * 6.0 + ((double)feet[2] - waist[2])) + 6.0);
        Vec3Normalize(dir);

        const double legReach = feetReach - WAIST_DIST;
        const float legX = (float)(legReach * dir[0] + start[0]);
        const float legY = (float)(legReach * dir[1] + start[1]);
        end[0] = (float)((back[0] * feetReach + origin[0] + legX) * 0.5);
        end[1] = (float)((back[1] * feetReach + origin[1] + legY) * 0.5);
        end[2] = (float)(legReach * dir[2] + start[2]);
        traceFn(&trace, start, mins, maxs, end, passEntityNum, mask);
        if (trace.fraction < 1.0f)
        {
            Vec3Lerp(start, end, trace.fraction, start);
            start[2] = start[2] + 18.0f;
            end[2] = end[2] + 18.0f;
            traceFn(&trace, start, mins, maxs, end, passEntityNum, mask);
            if (trace.fraction < 1.0f)
                return fail();
        }
        Vec3Lerp(start, end, trace.fraction, feetStart);
    }
    else
    {
        Vec3Copy(feet, feetStart);
    }

    // Down to the feet
    Vec3Copy(feetStart, start);
    Vec3Copy(feetStart, end);
    end[2] = (float)(feetStart[2] - (((double)feetStart[2] - waist[2]) * 2.0 + radius));
    traceFn(&trace, start, mins, maxs, end, passEntityNum, mask);
    if (trace.fraction == 1.0f)
        return fail();
    if (!trace.walkable)
        return false;
    Vec3Lerp(start, end, trace.fraction, feet);
    feet[2] = (float)(feet[2] - 6.0);

    float delta[3];
    Vec3Sub(origin, waist, delta);
    const float newTorsoPitch = AngleNormalize180(vectopitch(delta));
    Vec3Sub(waist, feet, delta);
    const float newWaistPitch = AngleNormalize180(vectopitch(delta));
    const float bend = AngleSubtract(newTorsoPitch, newWaistPitch);
    if (bend < -50.0f || bend > 70.0f)
        fits = false;

    // Nothing between the head, the waist and the feet
    float head[3];
    Vec3Copy(origin, head);
    head[2] = (float)(head[2] + 5.0);
    Vec3Copy(waist, end);
    end[2] = (float)(end[2] + 5.0);
    traceFn(&trace, head, vec3_origin, vec3_origin, end, passEntityNum, mask);
    if (trace.fraction < 1.0f)
        fits = false;
    Vec3Copy(end, start);
    Vec3Copy(feet, end);
    end[2] = (float)(end[2] + 5.0);
    traceFn(&trace, start, vec3_origin, vec3_origin, end, passEntityNum, mask);
    if (trace.fraction < 1.0f)
        fits = false;

    if (torsoPitch)
        *torsoPitch = newTorsoPitch;
    if (waistPitch)
        *waistPitch = newWaistPitch;
    return fits || fail();
}

// ---- items ----

// jb_mp_s: 0x10210440
bool BG_PlayerTouchesItem(const playerState_t *ps, const entityState_t *item, int32_t atTime)
{
    float origin[3];
    BG_EvaluateTrajectory(&item->lerp.pos, atTime, origin);
    const float x = ps->origin[0] - origin[0];
    const float y = ps->origin[1] - origin[1];
    const float z = ps->origin[2] - origin[2];
    return x <= 36.0f && x >= -36.0f && y <= 36.0f && y >= -36.0f && z <= 18.0f && z >= -88.0f;
}

// ---- from the player state to the entity ----

// jb_mp_s: 0x1020EA80
static void BG_PlayerToEntitySetTrajectory(const playerState_t *ps, entityState_t *s, bool snap)
{
    LerpEntityState &lerp = s->lerp;
    lerp.pos = {};
    lerp.pos.trType = TR_INTERPOLATE;
    Vec3Copy(ps->origin, lerp.pos.trBase);
    lerp.apos = {};
    lerp.apos.trType = TR_INTERPOLATE;
    Vec3Copy(ps->viewangles, lerp.apos.trBase);

    lerp.u.player.movementDir = ps->movementDir;
    lerp.u.player.coverStateFlags = ps->coverState.flags;
    lerp.u.player.layerCoverStateFlags = ps->coverState.layerFlags;
    lerp.u.player.modelYaw = ps->coverState.modelYaw;
    lerp.u.player.walkAnimFrac = ps->coverState.walkAnimFrac;
    lerp.u.player.weaponTime = ps->weaponTime;
    lerp.u.player.launchTime = ps->launchTime;
    if ((ps->coverState.flags & COVER_IN_COVER) != 0)
    {
        float offset[3];
        Cover_GetDrawOffset(ps, offset);
        Vec3Add(lerp.pos.trBase, offset, lerp.pos.trBase);
    }
    if (snap)
    {
        for (int32_t i = 0; i < 3; ++i)
        {
            lerp.pos.trBase[i] = (float)(int32_t)lerp.pos.trBase[i];
            lerp.apos.trBase[i] = (float)(int32_t)lerp.apos.trBase[i];
        }
    }
}

static void SetFlag(uint32_t *flags, uint32_t flag, bool set)
{
    *flags = set ? *flags | flag : *flags & ~flag;
}

// jb_mp_s: 0x1020E180
static void BG_PlayerToEntitySetFlags(const playerState_t *ps, entityState_t *s)
{
    uint32_t *const eFlags = &s->lerp.eFlags;
    *eFlags = ps->eFlags;
    SetFlag(eFlags, EF_DEAD, ps->pm_type >= PM_DEAD);
    SetFlag(eFlags, EF_AIM_DOWN_SIGHT, (ps->pm_flags & PMF_SIGHT_AIMING) != 0);
    SetFlag(eFlags, EF_RELOADING, BG_IsReloading(ps->weaponstate));
    SetFlag(eFlags, EF_SPRINTING, (ps->pm_flags & PMF_SPRINTING) != 0);
}

// jb_mp_s: 0x1020E210
static void BG_PlayerToEntitySetMisc(const playerState_t *ps, entityState_t *s)
{
    s->un3.player.legsAnim = (uint16_t)ps->legsAnim;
    s->un3.player.torsoAnim = (uint16_t)ps->torsoAnim;
    s->un3.player.weapFlags = (uint16_t)ps->weapFlags;
    s->un3.player.offHandIndex = (uint16_t)ps->offHandIndex;
    s->travAnimSpeedScale = ps->travState.animSpeedScale;
    if ((ps->coverState.flags & COVER_MODE_DASH) != 0)
        s->travAnimSpeedScale = BG_ClientInfo(ps)->cover.dashDistSq;
    s->lerp.u.player.leanf = ps->fWeaponPosFrac;
    s->surfType = (uint8_t)ps->bobCycle;
    if ((ps->eFlags & EF_TURRET_ACTIVE) != 0)
        s->otherEntityNum = ps->viewlocked_entNum;
    s->eType = (ps->otherFlags & POF_PLAYER) != 0 ? ET_PLAYER : ET_INVISIBLE;
    s->clientNum = ps->clientNum;
    s->weapon = (int16_t)BG_GetViewmodelWeaponIndex(ps);
    s->groundEntityNum = (uint16_t)ps->groundEntityNum;
    s->lerp.u.player.clipAngleStart = (uint8_t)ps->clipAngleStart;
    s->lerp.u.player.clipAngleEnd = (uint8_t)ps->clipAngleEnd;
    s->lerp.u.player.clipRotateTime = (uint16_t)ps->clipRotateTime;
    s->lerp.u.player.clipRotateStart = ps->clipRotateStart;
}

// jb_mp_s: 0x1020EBF0
static void BG_PlayerToEntitySetPitchAngles(const playerState_t *ps, entityState_t *s)
{
    if (ps->viewHeightTarget != 11)
    {
        s->un3.player.fTorsoPitch = 0.0f;
        s->un3.player.fWaistPitch = 0.0f;
        return;
    }
    float frac = 1.0f;
    if (ps->viewHeightLerpTime)
    {
        frac = PM_GetViewHeightLerpFrac(ps);
        if (!ps->viewHeightLerpDown)
            frac = (float)(1.0 - frac);
    }
    s->un3.player.fTorsoPitch = (float)((double)AngleNormalize180(ps->fTorsoPitch) * frac);
    s->un3.player.fWaistPitch = (float)((double)AngleNormalize180(ps->fWaistPitch) * frac);
}

// jb_mp_s: 0x1020E470
static void BG_PlayerToEntitySetEventParm(playerState_t *ps, entityState_t *s)
{
    if (ps->entityEventSequence > ps->eventSequence + 64)
        ps->entityEventSequence -= 256;
    if (ps->entityEventSequence - ps->eventSequence >= 0)
    {
        s->eventParm = 0;
        return;
    }
    if (ps->eventSequence - ps->entityEventSequence > MAX_EVENTS)
        ps->entityEventSequence = ps->eventSequence - MAX_EVENTS;
    s->eventParm = (uint8_t)ps->eventParms[ps->entityEventSequence & (MAX_EVENTS - 1)];
    ps->entityEventSequence = (uint8_t)(ps->entityEventSequence + 1);
}

// Events that stay with the player and do not reach the others.
static bool BG_IsSinglePlayerEvent(int32_t event)
{
    // jb_mp_s: 0x104B32C0 and 0x104B328C
    static constexpr int32_t events[] = {
        EV_FIRE_MELEE,
        EV_RELOAD_ADDAMMO,
        EV_RELOAD_START_NOTIFY,
        EV_STANCE_FORCE_STAND,
        EV_STANCE_FORCE_CROUCH,
        EV_STANCE_FORCE_PRONE,
        EV_SWITCH_OFFHAND,
        EV_EMPTY_OFFHAND,
        EV_RESET_ADS,
        EV_PREP_OFFHAND,
        EV_USE_OFFHAND,
        EV_MELEE_BLOOD,
        EV_BULLET_HIT_CLIENT_SMALL,
        EV_BULLET_HIT_CLIENT_LARGE,
    };
    for (const int32_t localEvent : events)
    {
        if (localEvent == event)
            return true;
    }
    return false;
}

// jb_mp_s: 0x1020E330
static void BG_PlayerToEntityProcessEvents(playerState_t *ps, entityState_t *s, uint8_t handler)
{
    if (ps->eventSequence - ps->oldEventSequence > MAX_EVENTS)
        ps->oldEventSequence = ps->eventSequence - MAX_EVENTS;
    if (ps->oldEventSequence - ps->eventSequence > 0)
        ps->oldEventSequence = ps->eventSequence;
    for (int32_t i = ps->oldEventSequence; i != ps->eventSequence; ++i)
    {
        const int32_t slot = i & (MAX_EVENTS - 1);
        const int32_t event = (uint8_t)ps->events[slot];
        if (BG_GetPmoveHandler(handler).playerEvent)
            BG_GetPmoveHandler(handler).playerEvent(s->number, event);
        if (BG_IsSinglePlayerEvent(event))
            continue;
        s->events[s->eventSequence & (MAX_EVENTS - 1)] = event;
        s->eventParms[s->eventSequence & (MAX_EVENTS - 1)] = (uint8_t)ps->eventParms[slot];
        s->eventSequence = (uint8_t)(s->eventSequence + 1);
    }
    ps->oldEventSequence = ps->eventSequence;
}

// jb_mp_s: 0x1020FDF0
void BG_PlayerStateToEntityState(playerState_t *ps, entityState_t *s, bool snap, uint8_t handler)
{
    BG_PlayerToEntitySetTrajectory(ps, s, snap);
    BG_PlayerToEntitySetFlags(ps, s);
    BG_PlayerToEntitySetMisc(ps, s);
    BG_PlayerToEntitySetPitchAngles(ps, s);
    BG_PlayerToEntitySetEventParm(ps, s);
    BG_PlayerToEntityProcessEvents(ps, s, handler);
    s->loopSound = ps->loopSound;
    s->travAnimXfer = ps->travState.animXfer;
}

// jb_mp_s: 0x1020E4F0
void BG_AddPredictableEventToPlayerstate(int32_t event, int32_t parm, playerState_t *ps)
{
    BG_AddEvent(ps, (uint8_t)event, (uint8_t)parm);
}

} // namespace qos
