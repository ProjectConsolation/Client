// script_model, script_brushmodel and script_origin, and the methods that move them.

#include "g_local.h"

#include "bgame/bg_math.h"
#include "xanim/xanim_math.h"

#include <cmath>
#include <cstring>

namespace qos
{

using namespace anim_math;

// The shortest time of a move: 0x10575F34
constexpr float MIN_MOVE_TIME = 0.001f;

using bg_math::AngleNormalize180;
using bg_math::AngleNormalize360;

// ---- spawning ----

// jb_mp_s: 0x1017EFB0
static void InitScriptMover(gentity_t *ent)
{
    ent->handler = ENT_HANDLER_SCRIPT_MOVER;
    ent->s.eType = ET_SCRIPTMOVER;
    ent->r.svFlags = 0;
    Vec3Copy(ent->r.currentOrigin, ent->s.lerp.pos.trBase);
    ent->s.lerp.pos.trType = TR_STATIONARY;
    Vec3Copy(ent->r.currentAngles, ent->s.lerp.apos.trBase);
    ent->s.lerp.apos.trType = TR_STATIONARY;
    ent->flags |= FL_SUPPORTS_LINKTO;
}

// jb_mp_s: 0x10180E70
void SP_script_brushmodel(gentity_t *ent)
{
    if (!SV_SetBrushModelBounds(ent))
    {
        G_PrintWarning("Killing script_brushmodel at (%f %f %f) because the brush model is invalid.\n",
            ent->s.lerp.pos.trBase[0], ent->s.lerp.pos.trBase[1], ent->s.lerp.pos.trBase[2]);
        G_FreeEntity(ent);
        return;
    }
    InitScriptMover(ent);
    if (ent->r.contents == ~0u)
        ent->r.contents = CONTENTS_SOLID;
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x10181130
void SP_script_model(gentity_t *ent)
{
    G_DObjUpdate(ent);
    InitScriptMover(ent);
    ent->r.svFlags |= SVF_CAPSULE;
    ent->r.contents = CONTENTS_SCRIPT_MODEL;
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x1017FD80
void SP_script_origin(gentity_t *ent)
{
    InitScriptMover(ent);
    ent->r.contents = 0;
    SV_LinkEntity(ent);
    ent->r.svFlags |= SVF_NOCLIENT;
}

// ---- moving ----

// The parts of a move: to pos1 with acceleration, to pos2 at full speed, to pos3 with deceleration.
struct MoveParts
{
    trajectory_t *tr;
    float *current;
    float *speed;
    float *midTime;
    float *decelTime;
    float *pos1;
    float *pos2;
    float *pos3;
};

static MoveParts GetOriginParts(gentity_t *ent, float *current)
{
    mover_ent_t &mover = ent->mover;
    return { &ent->s.lerp.pos, current, &mover.speed, &mover.midTime, &mover.decelTime, mover.pos1,
        mover.pos2, mover.pos3 };
}

static MoveParts GetAnglesParts(gentity_t *ent, float *current)
{
    mover_ent_t &mover = ent->mover;
    return { &ent->s.lerp.apos, current, &mover.aSpeed, &mover.aMidTime, &mover.aDecelTime, mover.apos1,
        mover.apos2, mover.apos3 };
}

static void SetTrajectory(trajectory_t *tr, trType_t type, int32_t duration, const float *base, const float *delta)
{
    tr->trTime = level.time;
    tr->trDuration = duration;
    Vec3Copy(base, tr->trBase);
    Vec3Copy(delta, tr->trDelta);
    tr->trType = type;
}

static int32_t SecondsToMsec(float seconds)
{
    return (int32_t)(seconds * 1000.0);
}

// The first part of a move at a known greatest speed. Sets pos1 and pos2.
static void StartMove(const MoveParts &move, const float *velocity, float accelTime)
{
    if (accelTime != 0.0f)
    {
        SetTrajectory(move.tr, TR_ACCELERATE, SecondsToMsec(accelTime), move.current, velocity);
        gi.evaluateTrajectory(move.tr, level.time + move.tr->trDuration, move.pos1);
    }
    else
    {
        Vec3Copy(move.current, move.pos1);
        if (*move.midTime != 0.0f)
            SetTrajectory(move.tr, TR_LINEAR_STOP, SecondsToMsec(*move.midTime), move.current, velocity);
        else
            SetTrajectory(move.tr, TR_DECELERATE, SecondsToMsec(*move.decelTime), move.current, velocity);
    }
    Vec3Mad(move.pos1, *move.midTime, velocity, move.pos2);
}

// jb_mp_s: 0x1017F5E0
static void ScriptMover_SetupMove(const MoveParts &move, const float *target, float totalTime, float accelTime,
    float decelTime)
{
    float delta[3];
    Vec3Sub(target, move.current, delta);
    if (move.tr->trType != TR_STATIONARY)
        gi.evaluateTrajectory(move.tr, level.time, move.current);

    if (accelTime == 0.0f && decelTime == 0.0f)
    {
        *move.midTime = totalTime;
        *move.decelTime = 0.0f;
        Vec3Copy(target, move.pos3);
        const int32_t duration = SecondsToMsec(totalTime);
        float velocity[3];
        Vec3Scale(delta, 1000.0f / (float)duration, velocity);
        SetTrajectory(move.tr, TR_LINEAR_STOP, duration, move.current, velocity);
    }
    else
    {
        *move.midTime = (float)((double)totalTime - accelTime - decelTime);
        *move.decelTime = decelTime;
        const float distance = std::sqrt(Vec3Dot(delta, delta));
        *move.speed = (float)(distance * 2.0 / (totalTime * 2.0 - accelTime - decelTime));
        float velocity[3]{};
        if (distance != 0.0f)
        {
            Vec3Scale(delta, 1.0f / distance, velocity);
            Vec3Scale(velocity, *move.speed, velocity);
        }
        StartMove(move, velocity, accelTime);
        // The DLL makes a constant part last a whole number of ms, and changes its speed to fit.
        if (accelTime == 0.0f && *move.midTime != 0.0f)
        {
            Vec3Scale(velocity, *move.midTime, move.tr->trDelta);
            Vec3Scale(move.tr->trDelta, 1000.0f / (float)move.tr->trDuration, move.tr->trDelta);
        }
        Vec3Copy(target, move.pos3);
    }
    gi.evaluateTrajectory(move.tr, level.time, move.current);
}

// The same with a velocity in place of a target. jb_mp_s: 0x1017F010
static void ScriptMover_SetupMoveSpeed(const MoveParts &move, const float *velocity, float totalTime, float accelTime,
    float decelTime)
{
    if (move.tr->trType != TR_STATIONARY)
        gi.evaluateTrajectory(move.tr, level.time, move.current);

    if (accelTime == 0.0f && decelTime == 0.0f)
    {
        *move.midTime = totalTime;
        *move.decelTime = 0.0f;
        SetTrajectory(move.tr, TR_LINEAR_STOP, SecondsToMsec(totalTime), move.current, velocity);
        gi.evaluateTrajectory(move.tr, level.time, move.current);
        gi.evaluateTrajectory(move.tr, level.time + move.tr->trDuration, move.pos3);
        return;
    }
    *move.midTime = (float)((double)totalTime - accelTime - decelTime);
    *move.decelTime = decelTime;
    *move.speed = std::sqrt(Vec3Dot(velocity, velocity));
    StartMove(move, velocity, accelTime);
    if (decelTime == 0.0f)
    {
        Vec3Copy(move.pos2, move.pos3);
    }
    else
    {
        trajectory_t last;
        SetTrajectory(&last, TR_DECELERATE, SecondsToMsec(decelTime), move.pos2, velocity);
        gi.evaluateTrajectory(&last, level.time + last.trDuration, move.pos3);
    }
    gi.evaluateTrajectory(move.tr, level.time, move.current);
}

// Starts the next part. true: that was the last one. jb_mp_s: 0x1017FAC0
static bool ScriptMover_UpdateMove(const MoveParts &move)
{
    trajectory_t *const tr = move.tr;
    const int32_t midTime = SecondsToMsec(*move.midTime);
    if (tr->trType == TR_ACCELERATE && midTime > 0)
    {
        float velocity[3];
        Vec3Sub(move.pos2, move.pos1, velocity);
        Vec3Scale(velocity, 1000.0f / (float)midTime, velocity);
        SetTrajectory(tr, TR_LINEAR_STOP, midTime, move.pos1, velocity);
        return false;
    }
    if ((tr->trType == TR_ACCELERATE || tr->trType == TR_LINEAR_STOP) && *move.decelTime > 0.0f)
    {
        float velocity[3];
        Vec3Sub(move.pos3, move.pos2, velocity);
        const float length = std::sqrt(Vec3Dot(velocity, velocity));
        if (length > 0.0f)
            Vec3Scale(velocity, 1.0f / length, velocity);
        Vec3Scale(velocity, *move.speed, velocity);
        SetTrajectory(tr, TR_DECELERATE, SecondsToMsec(*move.decelTime), move.pos2, velocity);
        return false;
    }
    if (tr->trType == TR_GRAVITY)
    {
        float base[3];
        gi.evaluateTrajectory(tr, level.time, base);
        Vec3Copy(base, tr->trBase);
    }
    else
    {
        Vec3Copy(move.pos3, tr->trBase);
    }
    tr->trTime = level.time;
    tr->trType = TR_STATIONARY;
    return true;
}

// jb_mp_s: 0x10180F00
void Reached_ScriptMover(gentity_t *ent)
{
    trajectory_t &pos = ent->s.lerp.pos;
    if (pos.trType != TR_STATIONARY && pos.trTime + pos.trDuration <= level.time)
    {
        const bool done = ScriptMover_UpdateMove(GetOriginParts(ent, ent->r.currentOrigin));
        gi.evaluateTrajectory(&pos, level.time, ent->r.currentOrigin);
        SV_LinkEntity(ent);
        if (done)
            Scr_Notify(ent, SL_FindString("movedone"), 0);
    }
    trajectory_t &apos = ent->s.lerp.apos;
    if (apos.trType != TR_STATIONARY && apos.trTime + apos.trDuration <= level.time)
    {
        const bool done = ScriptMover_UpdateMove(GetAnglesParts(ent, ent->r.currentAngles));
        gi.evaluateTrajectory(&apos, level.time, ent->r.currentAngles);
        SV_LinkEntity(ent);
        if (done)
        {
            float *const angles = ent->r.currentAngles;
            angles[0] = AngleNormalize180(angles[0]);
            angles[1] = AngleNormalize360(angles[1]);
            angles[2] = AngleNormalize180(angles[2]);
            Scr_Notify(ent, SL_FindString("rotatedone"), 0);
        }
    }
}

// jb_mp_s: 0x10181160
void Blocked_ScriptMover(gentity_t *ent, gentity_t *other)
{
    G_Damage(other, ent, ent, nullptr, nullptr, 99999, 0, MOD_CRUSH, -1, HITLOC_NONE, 0, 0, 0);
}

// jb_mp_s: 0x1017FF30
static void ScriptMover_Move(gentity_t *ent, const float *target, float totalTime, float accelTime, float decelTime)
{
    float current[3]; // the DLL works on a copy: the entity itself moves with the next frame
    Vec3Copy(ent->r.currentOrigin, current);
    ScriptMover_SetupMove(GetOriginParts(ent, current), target, totalTime, accelTime, decelTime);
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x1017FE20
static void ScriptMover_Rotate(gentity_t *ent, const float *target, float totalTime, float accelTime, float decelTime)
{
    float current[3];
    Vec3Copy(ent->r.currentAngles, current);
    ScriptMover_SetupMove(GetAnglesParts(ent, current), target, totalTime, accelTime, decelTime);
    SV_LinkEntity(ent);
}

// ---- methods ----

static gentity_t *GetScriptMover(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    const char *const classname = ent->classname ? SL_ConvertToString(ent->classname) : "";
    for (const char *const allowed : { "script_brushmodel", "script_model", "script_origin", "door_door", "light" })
    {
        if (strcmp(classname, allowed) == 0)
            return ent;
    }
    Scr_ObjectError(va("entity %i is not a script_brushmodel, script_model, script_origin, door, or light",
        entref.entnum));
}

static bool IsScriptOrigin(const gentity_t *ent)
{
    return ent->classname == SL_FindString("script_origin");
}

// jb_mp_s: 0x101807E0
static void ScriptEntCmdGetCommandTimes(float *totalTime, float *accelTime, float *decelTime)
{
    *totalTime = Scr_GetFloat(1);
    if (*totalTime <= 0.0f)
        Scr_ParamError(1, "total time must be positive");
    *totalTime = std::fmax(*totalTime, MIN_MOVE_TIME);
    const uint32_t count = Scr_GetNumParam();
    *accelTime = 0.0f;
    *decelTime = 0.0f;
    if (count > 2)
    {
        *accelTime = Scr_GetFloat(2);
        if (*accelTime < 0.0f)
            Scr_ParamError(2, "accel time must be nonnegative");
        if (count > 3)
        {
            *decelTime = Scr_GetFloat(3);
            if (*decelTime < 0.0f)
                Scr_ParamError(3, "decel time must be nonnegative");
        }
    }
    const float changing = *accelTime + *decelTime;
    if (changing > *totalTime)
    {
        // A rounding mistake is forgiven.
        const float limit = *totalTime * 1.0000005f;
        if (changing > limit)
            Scr_Error("accel time plus decel time is greater than total time");
        *totalTime = limit;
    }
}

// jb_mp_s: 0x10180D50
static void ScriptEntCmd_MoveTo(scr_entref_t entref)
{
    gentity_t *const ent = GetScriptMover(entref);
    float target[3];
    float totalTime;
    float accelTime;
    float decelTime;
    Scr_GetVector(0, target);
    ScriptEntCmdGetCommandTimes(&totalTime, &accelTime, &decelTime);
    ScriptMover_Move(ent, target, totalTime, accelTime, decelTime);
}

// jb_mp_s: 0x10180C40
template <int32_t Axis>
static void ScriptEntCmd_MoveAxis(scr_entref_t entref)
{
    gentity_t *const ent = GetScriptMover(entref);
    const float distance = Scr_GetFloat(0);
    float totalTime;
    float accelTime;
    float decelTime;
    ScriptEntCmdGetCommandTimes(&totalTime, &accelTime, &decelTime);
    float target[3];
    Vec3Copy(ent->r.currentOrigin, target);
    target[Axis] += distance;
    ScriptMover_Move(ent, target, totalTime, accelTime, decelTime);
}

// jb_mp_s: 0x101805E0
static void ScriptEntCmd_GravityMove(scr_entref_t entref)
{
    gentity_t *const ent = GetScriptMover(entref);
    float velocity[3];
    Scr_GetVector(0, velocity);
    if (!std::isfinite(velocity[0]) || !std::isfinite(velocity[1]) || !std::isfinite(velocity[2]))
        Scr_Error(va("invalid velocity parameter in movegravity command: %f %f %f", velocity[0], velocity[1],
            velocity[2]));
    const float totalTime = Scr_GetFloat(1);
    trajectory_t *const pos = &ent->s.lerp.pos;
    SetTrajectory(pos, TR_GRAVITY, SecondsToMsec(totalTime), ent->r.currentOrigin, velocity);
    gi.evaluateTrajectory(pos, level.time, ent->r.currentOrigin);
    SV_LinkEntity(ent);
}

// Every angle takes the short way. jb_mp_s: 0x10180AE0
static void ScriptEntCmd_RotateTo(scr_entref_t entref)
{
    gentity_t *const ent = GetScriptMover(entref);
    float target[3];
    float totalTime;
    float accelTime;
    float decelTime;
    Scr_GetVector(0, target);
    ScriptEntCmdGetCommandTimes(&totalTime, &accelTime, &decelTime);
    for (int32_t i = 0; i < 3; ++i)
        target[i] = AngleNormalize180(target[i] - ent->r.currentAngles[i]) + ent->r.currentAngles[i];
    ScriptMover_Rotate(ent, target, totalTime, accelTime, decelTime);
}

// jb_mp_s: 0x101809D0
template <int32_t Axis>
static void ScriptEntCmd_RotateAxis(scr_entref_t entref)
{
    gentity_t *const ent = GetScriptMover(entref);
    const float degrees = Scr_GetFloat(0);
    float totalTime;
    float accelTime;
    float decelTime;
    ScriptEntCmdGetCommandTimes(&totalTime, &accelTime, &decelTime);
    float target[3];
    Vec3Copy(ent->r.currentAngles, target);
    target[Axis] += degrees;
    ScriptMover_Rotate(ent, target, totalTime, accelTime, decelTime);
}

// jb_mp_s: 0x10180910
static void ScriptEntCmd_RotateVelocity(scr_entref_t entref)
{
    gentity_t *const ent = GetScriptMover(entref);
    float velocity[3];
    float totalTime;
    float accelTime;
    float decelTime;
    Scr_GetVector(0, velocity);
    ScriptEntCmdGetCommandTimes(&totalTime, &accelTime, &decelTime);
    ScriptMover_SetupMoveSpeed(GetAnglesParts(ent, ent->r.currentAngles), velocity, totalTime, accelTime, decelTime);
    SV_LinkEntity(ent);
}

// These do nothing in the DLL. jb_mp_s: 0x1017EFA0, 0x1017EF90, 0x1017EF80
static void ScriptEntCmd_DevAdd(scr_entref_t)
{
}

static void PrintNoScriptOrigin(const gentity_t *ent)
{
    gi.print(23, va("cannot use the solid/notsolid commands on a script_origin entity( number %i )\n", ent->s.number));
}

// jb_mp_s: 0x10180080
static void ScriptEntCmd_Solid(scr_entref_t entref)
{
    gentity_t *const ent = GetScriptMover(entref);
    if (IsScriptOrigin(ent))
    {
        PrintNoScriptOrigin(ent);
        return;
    }
    ent->s.lerp.eFlags &= ~1u;
    ent->r.contents = ent->classname == SL_FindString("script_model") ? (uint32_t)CONTENTS_SCRIPT_MODEL
                                                                      : (uint32_t)CONTENTS_SOLID;
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x1017FFD0
static void ScriptEntCmd_NotSolid(scr_entref_t entref)
{
    gentity_t *const ent = GetScriptMover(entref);
    if (IsScriptOrigin(ent))
    {
        PrintNoScriptOrigin(ent);
        return;
    }
    ent->s.lerp.eFlags |= 1;
    ent->r.contents = 0;
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x10180250
static void ScriptEntCmd_SetCanDamage(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (Scr_GetNumParam() != 1)
        Scr_Error("illegal call to setcandamage()\n");
    ent->takedamage = Scr_GetInt(0) != 0;
}

// vibrate( direction, amplitude, period, time ). jb_mp_s: 0x101802E0
static void ScriptEntCmd_Vibrate(scr_entref_t entref)
{
    gentity_t *const ent = GetScriptMover(entref);
    if (Scr_GetNumParam() != 4)
        Scr_Error("illegal call to vibrate()\n");
    float direction[3];
    Scr_GetVector(0, direction);
    const float amplitude = Scr_GetFloat(1);
    const float period = Scr_GetFloat(2);
    const float time = Scr_GetFloat(3);
    bg_math::Vec3Normalize(direction);
    Vec3Scale(direction, amplitude, direction);
    float axis[3][3];
    anim_math::AnglesToAxis(ent->r.currentAngles, axis);
    Vec3Copy(ent->r.currentAngles, ent->mover.apos3);
    trajectory_t &apos = ent->s.lerp.apos;
    apos.trDuration = SecondsToMsec(period);
    apos.trTime = level.time - (int32_t)(time * -1000.0);
    Vec3Copy(ent->r.currentAngles, apos.trBase);
    apos.trDelta[0] = Vec3Dot(direction, axis[0]);
    apos.trDelta[1] = 0.0f;
    apos.trDelta[2] = -Vec3Dot(direction, axis[1]);
    apos.trType = TR_SINE;
}

static int32_t PackAngle(float angle)
{
    return (uint16_t)(int32_t)std::floor((float)(AngleNormalize180(angle) * 182.0444488525391 + 0.5));
}

// The trajectory has no room for all of it: the angles go into the time and the length of apos, the point where the
// force acts into its start, and the force into its speed. jb_mp_s: 0x1017F3D0
static void ScriptMover_LaunchPhysics(gentity_t *ent, const float *velocity, const float *force, const float *point)
{
    trajectory_t &pos = ent->s.lerp.pos;
    trajectory_t &apos = ent->s.lerp.apos;
    pos.trDuration = pos.trType == TR_PHYSICS ? pos.trDuration + 1 : 0;
    pos.trTime = level.time;
    float origin[3];
    float angles[3];
    gi.evaluateTrajectory(&pos, level.time, origin);
    gi.evaluateTrajectory(&apos, level.time, angles);
    Vec3Copy(origin, pos.trBase);
    Vec3Copy(point, apos.trBase);
    apos.trTime = PackAngle(angles[0]) | PackAngle(angles[1]) << 16;
    apos.trDuration = (apos.trDuration & ~0xFFFF) | PackAngle(angles[2]);
    Vec3Copy(velocity, pos.trDelta);
    Vec3Copy(force, apos.trDelta);
    pos.trType = TR_PHYSICS;
    apos.trType = TR_PHYSICS;
}

// physicslaunch( [velocity, force] ). jb_mp_s: 0x10180150
static void ScriptEntCmd_PhysicsLaunch(scr_entref_t entref)
{
    gentity_t *const ent = GetScriptMover(entref);
    float velocity[3]{};
    float force[3]{};
    if (Scr_GetNumParam() == 2)
    {
        Scr_GetVector(0, velocity);
        Scr_GetVector(1, force);
    }
    const float point[3]{};
    ScriptMover_LaunchPhysics(ent, velocity, force, point);
}

// setconveyor( velocity ): it stays, and pushes what lies on it. jb_mp_s: 0x10180740
static void ScriptEntCmd_SetConveyor(scr_entref_t entref)
{
    gentity_t *const ent = GetScriptMover(entref);
    trajectory_t &pos = ent->s.lerp.pos;
    pos.trType = TR_CONVEYOR;
    Vec3Copy(ent->r.currentOrigin, pos.trBase);
    Scr_GetVector(0, pos.trDelta);
}

// jb_mp_s: 0x104B2710
static const ScriptMethod s_scriptEntMethods[] = {
    { "moveto", ScriptEntCmd_MoveTo, 0x10180D50, false },
    { "movex", ScriptEntCmd_MoveAxis<0>, 0x10180E60, false },
    { "movey", ScriptEntCmd_MoveAxis<1>, 0x10180E50, false },
    { "movez", ScriptEntCmd_MoveAxis<2>, 0x10180E40, false },
    { "movegravity", ScriptEntCmd_GravityMove, 0x101805E0, false },
    { "rotateto", ScriptEntCmd_RotateTo, 0x10180AE0, false },
    { "rotatepitch", ScriptEntCmd_RotateAxis<0>, 0x10180E30, false },
    { "rotateyaw", ScriptEntCmd_RotateAxis<1>, 0x10180E20, false },
    { "rotateroll", ScriptEntCmd_RotateAxis<2>, 0x10180E10, false },
    { "devaddpitch", ScriptEntCmd_DevAdd, 0x1017EFA0, true },
    { "devaddyaw", ScriptEntCmd_DevAdd, 0x1017EF90, true },
    { "devaddroll", ScriptEntCmd_DevAdd, 0x1017EF80, true },
    { "vibrate", ScriptEntCmd_Vibrate, 0x101802E0, false },
    { "rotatevelocity", ScriptEntCmd_RotateVelocity, 0x10180910, false },
    { "solid", ScriptEntCmd_Solid, 0x10180080, false },
    { "notsolid", ScriptEntCmd_NotSolid, 0x1017FFD0, false },
    { "setcandamage", ScriptEntCmd_SetCanDamage, 0x10180250, false },
    { "physicslaunch", ScriptEntCmd_PhysicsLaunch, 0x10180150, false },
    { "setconveyor", ScriptEntCmd_SetConveyor, 0x10180740, false },
};

const ScriptMethod *ScriptEnt_GetMethod(const char *name)
{
    for (const ScriptMethod &method : s_scriptEntMethods)
    {
        if (strcmp(method.name, name) == 0)
            return &method;
    }
    return nullptr;
}

} // namespace qos
