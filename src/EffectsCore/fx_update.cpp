// The movement of effects and their elems from one frame to the next.
// Every function follows jb_mp_s.dll 1.1; the names are those of the Wii version.

#include "fx_math.h"
#include "fx_system.h"
#include "universal/snap_float.h"

#include <intrin.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace qos
{

constexpr int32_t FX_COLLISION_STEP_MSEC = 80;
constexpr int32_t FX_COLLISION_CONTENTS = 0x811;
constexpr float FX_GRAVITY = 800.0f;

// One elem while it is updated. 0x7C bytes in the DLL.
struct FxUpdateElem
{
    FxEffect *effect;
    int32_t elemIndex;
    int32_t atRestFraction;
    orientation_t orient;
    int32_t randomSeed;
    int32_t sequence;
    float msecLifeSpan;
    int32_t msecElemBegin;
    int32_t msecElemEnd;
    int32_t msecUpdateBegin;
    int32_t msecUpdateEnd;
    float msecElapsed;
    float normTimeUpdateEnd;
    float *elemOrigin;
    float *elemBaseVel;
    float posWorld[3];
    bool onGround;
};

static const FxElemDef *FX_GetUpdateElemDef(const FxUpdateElem *update)
{
    return FX_GetEffectElemDef(update->effect, update->elemIndex);
}

// ---- how long effects last ----

static int32_t FX_LimitStabilizeTimeForEffectDef_Recurse(const FxEffectDef *def, int32_t msecMax);

// jb_mp_s: 0x1025F100
static int32_t FX_LimitStabilizeTimeForElemDef_Recurse(const FxElemDef *elemDef, bool includeLoops, int32_t msecMax)
{
    int32_t msecElem = FX_LOOP_FOREVER;
    if (elemDef->elemType != FX_ELEM_TYPE_TRAIL)
    {
        msecElem = elemDef->spawnDelayMsec.base + elemDef->spawnDelayMsec.amplitude + elemDef->lifeSpanMsec.base +
                   elemDef->lifeSpanMsec.amplitude;
        const FxSpawnDefLooping &looping = elemDef->spawn.looping;
        if (includeLoops && looping.count == FX_LOOP_FOREVER)
            msecElem = FX_LOOP_FOREVER;
        else if (includeLoops && looping.count > 0)
            msecElem += looping.intervalMsec * (looping.count - 1);
    }
    if (msecElem >= msecMax)
        return msecMax;
    int32_t msecTotal = msecElem;
    if (elemDef->elemType == FX_ELEM_TYPE_RUNNER)
    {
        for (int32_t i = 0; i < elemDef->visualCount; ++i)
        {
            const FxElemVisuals &visuals =
                elemDef->visualCount == 1 ? elemDef->visuals.instance : elemDef->visuals.array[i];
            msecTotal = std::max(msecTotal, FX_LimitStabilizeTimeForEffectDef_Recurse(visuals.effectDef.handle, msecMax));
            if (msecTotal >= msecMax)
                return msecMax;
        }
    }
    for (const FxEffectDefRef &ref : { elemDef->effectOnDeath, elemDef->effectOnImpact, elemDef->effectEmitted })
    {
        if (!ref.handle)
            continue;
        msecTotal = std::max(msecTotal, msecElem + FX_LimitStabilizeTimeForEffectDef_Recurse(ref.handle, msecMax));
        if (msecTotal >= msecMax)
            return msecMax;
    }
    return msecTotal;
}

// jb_mp_s: 0x1025DC50
static int32_t FX_LimitStabilizeTimeForEffectDef_Recurse(const FxEffectDef *def, int32_t msecMax)
{
    const int32_t count = def->elemDefCountLooping + def->elemDefCountOneShot + def->elemDefCountEmission;
    int32_t msecTotal = 0;
    for (int32_t i = 0; i < count && msecTotal < msecMax; ++i)
        msecTotal = std::max(msecTotal, FX_LimitStabilizeTimeForElemDef_Recurse(&def->elemDefs[i], true, msecMax));
    return std::min(msecTotal, msecMax);
}

int32_t FX_LimitStabilizeTimeForEffectDef(const FxEffectDef *def, int32_t msecMax)
{
    return FX_LimitStabilizeTimeForEffectDef_Recurse(def, msecMax);
}

// jb_mp_s: 0x1025F620
int32_t FX_LimitStabilizeTimeForElemDef(const FxElemDef *elemDef, int32_t msecMax)
{
    return FX_LimitStabilizeTimeForElemDef_Recurse(elemDef, false, msecMax);
}

// ---- spawning over time ----

// jb_mp_s: 0x1025F720
static void FX_LerpSpatialFrame(
    const FxSpatialFrame *from, const FxSpatialFrame *to, float lerp, FxSpatialFrame *out)
{
    Vec3Lerp(from->origin, to->origin, lerp, out->origin);
    for (int32_t i = 0; i < 4; ++i)
        out->quat[i] = (to->quat[i] - from->quat[i]) * lerp + from->quat[i];
    const float length = sqrtf(anim_math::Vec4LengthSq(out->quat));
    if (length != 0.0f)
        anim_math::Vec4Scale(out->quat, 1.0f / length, out->quat);
}

// Makes the parts of a trail that lie between two places on the way of the effect. jb_mp_s: 0x1025FC50
static void FX_SpawnTrailLoopingElems(FxSystem *system, FxEffect *effect, FxTrail *trail,
    const FxSpatialFrame *frameBegin, const FxSpatialFrame *frameEnd, int32_t msecBegin, int32_t msecEnd,
    float distanceBegin, float distanceEnd)
{
    const float splitDist = (float)FX_GetEffectElemDef(effect, trail->defIndex)->trailDef->splitDist;
    const float splitCount = (distanceEnd - distanceBegin) / splitDist;
    const float splitsBefore = distanceBegin / splitDist;
    float step = 1.0f - (splitsBefore - floorf(splitsBefore));
    float position = 0.0f;
    float remaining = splitCount;
    while (remaining > step)
    {
        position += step;
        const float lerp = position / splitCount;
        FxSpatialFrame frame;
        FX_LerpSpatialFrame(frameBegin, frameEnd, lerp, &frame);
        const int32_t msec = msecBegin + (int32_t)((double)(msecEnd - msecBegin) * lerp);
        FX_SpawnTrailElem(system, effect, trail, &frame, msec, lerp * (distanceEnd - distanceBegin) + distanceBegin);
        remaining -= step;
        step = 1.0f;
    }
}

// jb_mp_s: 0x10262620
static void FX_SpawnLoopingElems(FxSystem *system, FxEffect *effect, int32_t elemDefIndex,
    const FxSpatialFrame *frameBegin, const FxSpatialFrame *frameEnd, int32_t msecWhenPlayed, int32_t msecUpdateBegin,
    int32_t msecUpdateEnd)
{
    const FxElemDef *elemDef = FX_GetEffectElemDef(effect, elemDefIndex);
    if (elemDef->elemType == FX_ELEM_TYPE_TRAIL)
        return;
    // After a long pause, only what can still be there.
    if (msecUpdateEnd != FX_LOOP_FOREVER && msecUpdateEnd - msecUpdateBegin > 128)
    {
        const int32_t msecUpdate = msecUpdateEnd - msecUpdateBegin;
        const int32_t msecStabilize = FX_LimitStabilizeTimeForElemDef(elemDef, msecUpdate) + 1;
        if (msecUpdate > msecStabilize)
            msecUpdateBegin = msecUpdateEnd - msecStabilize;
    }
    const int32_t interval = elemDef->spawn.looping.intervalMsec;
    int32_t sequence = (msecUpdateBegin - msecWhenPlayed) / interval + 1;
    // 64 bits: with msecUpdateEnd at its largest, the DLL's 32-bit sum could wrap.
    int64_t msec = msecWhenPlayed + (int64_t)sequence * interval;
    for (; msec <= msecUpdateEnd && sequence < elemDef->spawn.looping.count; ++sequence, msec += interval)
    {
        // An integer division, as in the DLL: 0 until the very end.
        const float lerp = (float)((msec - msecUpdateBegin) / ((int64_t)msecUpdateEnd - msecUpdateBegin));
        FxSpatialFrame frame;
        FX_LerpSpatialFrame(frameBegin, frameEnd, lerp, &frame);
        FX_SpawnElem(system, effect, elemDefIndex, &frame, (int32_t)msec, 0.0f, sequence);
    }
}

// Starts everything that a finite loop has still to give. jb_mp_s: 0x10262980
void FX_SpawnAllFutureLooping(FxSystem *system, FxEffect *effect, int32_t elemDefCount, const FxSpatialFrame *frameBegin,
    const FxSpatialFrame *frameEnd, int32_t msecWhenPlayed, int32_t msecUpdateBegin)
{
    for (int32_t i = 0; i < elemDefCount; ++i)
    {
        if (FX_GetEffectElemDef(effect, i)->spawn.looping.count != FX_LOOP_FOREVER)
        {
            FX_SpawnLoopingElems(
                system, effect, i, frameBegin, frameEnd, msecWhenPlayed, msecUpdateBegin, FX_LOOP_FOREVER);
        }
    }
}

// jb_mp_s: 0x102629F0
static void FX_ContinueLooping(FxSystem *system, FxEffect *effect, int32_t elemDefCount,
    const FxSpatialFrame *frameBegin, const FxSpatialFrame *frameEnd, int32_t msecWhenPlayed, int32_t msecUpdateBegin,
    int32_t msecUpdateEnd, float distanceBegin, float distanceEnd)
{
    for (int32_t i = 0; i < elemDefCount; ++i)
        FX_SpawnLoopingElems(
            system, effect, i, frameBegin, frameEnd, msecWhenPlayed, msecUpdateBegin, msecUpdateEnd);
    for (uint16_t handle = effect->firstTrailHandle; handle != FX_HANDLE_NONE;)
    {
        FxTrail *trail = FX_TrailFromHandle(system, handle);
        if (trail->defIndex >= 0 && trail->defIndex < elemDefCount)
        {
            FX_SpawnTrailLoopingElems(system, effect, trail, frameBegin, frameEnd, msecUpdateBegin, msecUpdateEnd,
                distanceBegin, distanceEnd);
        }
        handle = trail->nextTrailHandle;
    }
}

// jb_mp_s: 0x10262480
void FX_BeginLooping(FxSystem *system, FxEffect *effect, int32_t elemDefCount, const FxSpatialFrame *frameWhenPlayed,
    const FxSpatialFrame *frameNow, int32_t msecWhenPlayed, int32_t msecNow)
{
    for (int32_t i = 0; i < elemDefCount; ++i)
    {
        if (FX_GetEffectElemDef(effect, i)->elemType != FX_ELEM_TYPE_TRAIL)
            FX_SpawnElem(system, effect, i, frameWhenPlayed, msecWhenPlayed, 0.0f, 0);
    }
    for (uint16_t handle = effect->firstTrailHandle; handle != FX_HANDLE_NONE;)
    {
        FxTrail *trail = FX_TrailFromHandle(system, handle);
        if (trail->defIndex >= 0 && trail->defIndex < elemDefCount)
        {
            // Two parts from the start: the second one moves with the effect.
            FX_SpawnTrailElem(system, effect, trail, frameWhenPlayed, msecWhenPlayed, 0.0f);
            if (msecNow > msecWhenPlayed)
            {
                FX_SpawnTrailLoopingElems(system, effect, trail, frameWhenPlayed, frameNow, msecWhenPlayed, msecNow,
                    0.0f, effect->distanceTraveled);
                FX_SpawnTrailElem(system, effect, trail, frameNow, msecNow, 0.0f);
            }
            else
            {
                FX_SpawnTrailElem(system, effect, trail, frameWhenPlayed, msecWhenPlayed, 0.0f);
            }
        }
        handle = trail->nextTrailHandle;
    }
}

// jb_mp_s: 0x102625A0
void FX_TriggerOneShot(FxSystem *system, FxEffect *effect, int32_t elemDefIndex, const FxSpatialFrame *frameWhenPlayed,
    int32_t msecWhenPlayed)
{
    const FxElemDef *elemDef = FX_GetEffectElemDef(effect, elemDefIndex);
    if (elemDef->elemType == FX_ELEM_TYPE_TRAIL)
        return;
    int32_t count = elemDef->spawn.oneShot.count.base;
    if (elemDef->spawn.oneShot.count.amplitude)
        count = FX_RandomInt(elemDef->spawn.oneShot.count, effect->randomSeed, FXRAND_SPAWN_COUNT);
    for (int32_t i = 0; i < count; ++i)
        FX_SpawnElem(system, effect, elemDefIndex, frameWhenPlayed, msecWhenPlayed, 0.0f, i);
}

// jb_mp_s: 0x10262C00
void FX_StartNewEffect(FxSystem *system, FxEffect *effect)
{
    const FxEffectDef *def = effect->def;
    FX_BeginLooping(system, effect, def->elemDefCountLooping, &effect->frameAtSpawn, &effect->frameNow,
        effect->msecBegin, system->msecNow);
    for (int32_t i = 0; i < def->elemDefCountOneShot; ++i)
        FX_TriggerOneShot(system, effect, def->elemDefCountLooping + i, &effect->frameAtSpawn, effect->msecBegin);
    FX_SortNewElemsInEffect(system, effect);
}

// ---- positions ----

// The distance over a part of one interval of the velocity curve, in which the velocity changes evenly.
static float FX_IntegrateComponent(
    const FxElemVec3Range &velocity, const FxElemVec3Range &velocityNext, const float *rangeLerp, int32_t i,
    float weight, float weightNext)
{
    return (velocity.amplitude[i] * rangeLerp[i] + velocity.base[i]) * weight +
           (velocityNext.amplitude[i] * rangeLerp[i] + velocityNext.base[i]) * weightNext;
}

static float FX_LerpRange(const FxElemVec3Range &range, const float *rangeLerp, int32_t i)
{
    return range.amplitude[i] * rangeLerp[i] + range.base[i];
}

// jb_mp_s: 0x1025E2C0
static void FX_IntegrateVelocity_SameInterval(const FxElemVelStateSample *samples, int32_t flags,
    const orientation_t *orient, float lerpBegin, float lerpEnd, const float *rangeLerp, float msecLifeSpan,
    float *posLocal, float *posWorld)
{
    const float weightNext = (lerpEnd * lerpEnd - lerpBegin * lerpBegin) * (msecLifeSpan * 0.5f);
    const float weight = (lerpEnd - lerpBegin) * msecLifeSpan - weightNext;
    if (flags & FX_ELEM_HAS_VELOCITY_LOCAL)
    {
        for (int32_t i = 0; i < 3; ++i)
        {
            posLocal[i] += FX_IntegrateComponent(
                samples[0].local.velocity, samples[1].local.velocity, rangeLerp, i, weight, weightNext);
        }
    }
    FX_OrientationPosToWorldPos(orient, posLocal, posWorld);
    if (flags & FX_ELEM_HAS_VELOCITY_WORLD)
    {
        for (int32_t i = 0; i < 3; ++i)
        {
            posWorld[i] += FX_IntegrateComponent(
                samples[0].world.velocity, samples[1].world.velocity, rangeLerp, i, weight, weightNext);
        }
    }
}

// jb_mp_s: 0x1025E710
static void FX_IntegrateVelocity_AcrossIntervals(const FxElemVelStateSample *samplesBegin,
    const FxElemVelStateSample *samplesEnd, int32_t flags, const orientation_t *orient, float lerpBegin, float lerpEnd,
    const float *rangeLerp, float msecLifeSpan, float *posLocal, float *posWorld)
{
    // From the start of the life to the end, less that to the begin.
    const float endWeightNext = lerpEnd * 0.5f * (lerpEnd * msecLifeSpan);
    const float endWeight = lerpEnd * msecLifeSpan - endWeightNext;
    const float beginWeightNext = lerpBegin * 0.5f * (-msecLifeSpan * lerpBegin);
    const float beginWeight = -msecLifeSpan * lerpBegin - beginWeightNext;
    const auto integrate = [&](FxElemVelStateInFrame FxElemVelStateSample::*frame, float *pos) {
        for (int32_t i = 0; i < 3; ++i)
        {
            pos[i] += FX_LerpRange((samplesEnd[0].*frame).totalDelta, rangeLerp, i) * msecLifeSpan;
            pos[i] += FX_IntegrateComponent((samplesEnd[0].*frame).velocity, (samplesEnd[1].*frame).velocity, rangeLerp,
                i, endWeight, endWeightNext);
            pos[i] -= FX_LerpRange((samplesBegin[0].*frame).totalDelta, rangeLerp, i) * msecLifeSpan;
            pos[i] += FX_IntegrateComponent((samplesBegin[0].*frame).velocity, (samplesBegin[1].*frame).velocity,
                rangeLerp, i, beginWeight, beginWeightNext);
        }
    };
    if (flags & FX_ELEM_HAS_VELOCITY_LOCAL)
        integrate(&FxElemVelStateSample::local, posLocal);
    FX_OrientationPosToWorldPos(orient, posLocal, posWorld);
    if (flags & FX_ELEM_HAS_VELOCITY_WORLD)
        integrate(&FxElemVelStateSample::world, posWorld);
}

// Moves posLocal along the velocity curve and gives its place in the world. jb_mp_s: 0x1025F400, 0x1025F690
static void FX_NextElementPosition_NoExternalForces(
    const FxUpdateElem *update, int32_t msecBegin, int32_t msecEnd, float *posLocal, float *posWorld)
{
    const FxElemDef *elemDef = FX_GetUpdateElemDef(update);
    float normBegin = (float)(msecBegin - update->msecElemBegin) / update->msecLifeSpan;
    float normEnd = (float)(msecEnd - update->msecElemBegin) / update->msecLifeSpan;
    if (normEnd > 1.0f)
    {
        normEnd = 1.0f;
        normBegin = std::min(normBegin, 1.0f);
    }
    const float rangeLerp[3] = {
        FX_Random(update->randomSeed, FXRAND_VELOCITY_X),
        FX_Random(update->randomSeed, FXRAND_VELOCITY_Y),
        FX_Random(update->randomSeed, FXRAND_VELOCITY_Z),
    };
    const int32_t intervalCount = elemDef->velIntervalCount;
    if (!elemDef->velSamples || !intervalCount)
    {
        FX_OrientationPosToWorldPos(&update->orient, posLocal, posWorld);
        return;
    }
    if (intervalCount == 1)
    {
        FX_IntegrateVelocity_SameInterval(elemDef->velSamples, elemDef->flags, &update->orient, normBegin, normEnd,
            rangeLerp, update->msecLifeSpan, posLocal, posWorld);
        return;
    }
    const float samplePosBegin = (float)intervalCount * normBegin;
    const float samplePosEnd = (float)intervalCount * normEnd;
    const int32_t indexBegin = std::clamp((int32_t)floorf(samplePosBegin), 0, intervalCount - 1);
    const int32_t indexEnd = std::max((int32_t)ceilf(samplePosEnd) - 1, 0);
    const float lerpBegin = samplePosBegin - (float)indexBegin;
    const float lerpEnd = samplePosEnd - (float)indexEnd;
    if (indexBegin == indexEnd)
    {
        FX_IntegrateVelocity_SameInterval(&elemDef->velSamples[indexBegin], elemDef->flags, &update->orient, lerpBegin,
            lerpEnd, rangeLerp, update->msecLifeSpan, posLocal, posWorld);
    }
    else
    {
        FX_IntegrateVelocity_AcrossIntervals(&elemDef->velSamples[indexBegin], &elemDef->velSamples[indexEnd],
            elemDef->flags, &update->orient, lerpBegin, lerpEnd, rangeLerp, update->msecLifeSpan, posLocal, posWorld);
    }
}

static float FX_GetUpdateGravity(const FxUpdateElem *update)
{
    return FX_RandomFloat(FX_GetUpdateElemDef(update)->gravity, update->randomSeed, FXRAND_GRAVITY);
}

// jb_mp_s: 0x1025FA60
static void FX_NextElementPosition(FxUpdateElem *update, int32_t msecBegin, int32_t msecEnd)
{
    float posLocal[3];
    Vec3Copy(update->elemOrigin, posLocal);
    FX_NextElementPosition_NoExternalForces(update, msecBegin, msecEnd, posLocal, update->posWorld);
    const float seconds = (float)(msecEnd - msecBegin) * 0.001f;
    Vec3Mad(update->posWorld, seconds, update->elemBaseVel, update->posWorld);
    const float fall = FX_GetUpdateGravity(update) * FX_GRAVITY * seconds;
    update->elemBaseVel[2] -= fall;
    update->posWorld[2] -= fall * seconds * 0.5f;
}

// jb_mp_s: 0x1025DBF0
static int32_t FX_GetAtRestFraction(const FxUpdateElem *update, int32_t msec)
{
    return (int32_t)ceilf((float)(255 * (msec - update->msecElemBegin)) / update->msecLifeSpan - 0.25f);
}

// ---- effects started by elems ----

static void FX_PlayOwnedEffect(FxSystem *system, const FxUpdateElem *update, const FxEffectDef *def, int32_t msecBegin,
    const float *origin, const float (*axis)[3])
{
    FxEffect *effect = FX_SpawnEffect(
        system, def, msecBegin, origin, axis, FX_HANDLE_NONE, (int16_t)-1, update->effect->owner);
    if (effect)
        FX_DelRefToEffect(system, effect);
}

// jb_mp_s: 0x10260560
static void FX_SpawnImpactEffect(
    FxSystem *system, const FxUpdateElem *update, const FxEffectDef *def, int32_t msecOnImpact, const float *normal)
{
    float axis[3][3];
    Vec3Copy(normal, axis[0]);
    PerpendicularVector(axis[0], axis[2]);
    Vec3Cross(axis[2], axis[0], axis[1]);
    FX_PlayOwnedEffect(system, update, def, msecOnImpact, update->posWorld, axis);
}

// jb_mp_s: 0x102603E0
static void FX_SpawnDeathEffect(FxSystem *system, const FxUpdateElem *update)
{
    const FxEffect *effect = update->effect;
    const FxElemDef *elemDef = FX_GetUpdateElemDef(update);
    orientation_t orient;
    FX_GetOrientation(elemDef, &effect->frameAtSpawn, &effect->framePrev, update->randomSeed, &orient);
    float origin[3];
    FX_OrientationPosToWorldPos(&orient, update->elemOrigin, origin);
    FX_PlayOwnedEffect(system, update, elemDef->effectOnDeath.handle, update->msecUpdateBegin, origin, orient.axis);
}

static float FX_RandomFraction()
{
    return (float)rand() * 0.000030517578125f;
}

// Leaves effects at even distances on the way of an elem. What is left of the last distance is kept in the elem as
// its residual. Returns the new one. jb_mp_s: 0x10260680
static uint8_t FX_SpawnEmissions(
    FxSystem *system, const FxUpdateElem *update, const float *posBegin, const float *posEnd, uint8_t residual)
{
    float dir[3];
    Vec3Sub(posEnd, posBegin, dir);
    const float length = Vec3Normalize(dir);
    if (length == 0.0f)
        return residual;
    const FxElemDef *elemDef = FX_GetUpdateElemDef(update);
    const float distMin =
        FX_RandomFloat(elemDef->emitDist, update->randomSeed, FXRAND_EMIT_DIST) + elemDef->emitDistVariance.base;
    const float distMax = elemDef->emitDistVariance.amplitude + distMin;
    float axis[3][3];
    Vec3Copy(dir, axis[0]);
    PerpendicularVector(axis[0], axis[1]);
    Vec3Cross(axis[0], axis[1], axis[2]);

    float last = -(distMax * (float)residual * 0.00390625f);
    float next = FX_RandomFraction() * elemDef->emitDistVariance.amplitude + distMin + last;
    while (next <= length)
    {
        next = std::max(next, 0.0f);
        const float frac = next / length;
        const int32_t msec =
            update->msecUpdateBegin + (int32_t)floorf((float)(update->msecUpdateEnd - update->msecUpdateBegin) * frac);
        float origin[3];
        Vec3Lerp(posBegin, posEnd, frac, origin);
        FX_PlayOwnedEffect(system, update, elemDef->effectEmitted.handle, msec, origin, axis);
        last = next;
        next = FX_RandomFraction() * elemDef->emitDistVariance.amplitude + distMin + last;
        // SUQOS: DEVIATION - the DLL never ends when an effect asks for no distance at all.
        if (next <= last)
            break;
    }
    return (uint8_t)SnapFloatToInt((length - last) * 256.0f / distMax);
}

// jb_mp_s: 0x10260E80
static void FX_ProcessEmitting(
    FxSystem *system, const FxUpdateElem *update, FxElem *elem, const float *elemOriginPrev, bool *outAlive)
{
    const FxElemDef *elemDef = FX_GetUpdateElemDef(update);
    if (!elemDef->effectEmitted.handle)
        return;
    const FxEffect *effect = update->effect;
    orientation_t orientPrev;
    FX_GetOrientation(elemDef, &effect->frameAtSpawn, &effect->framePrev, update->randomSeed, &orientPrev);
    float posPrev[3];
    FX_OrientationPosToWorldPos(&orientPrev, elemOriginPrev, posPrev);
    elem->emitResidual = FX_SpawnEmissions(system, update, posPrev, update->posWorld, elem->emitResidual);
    if (update->msecUpdateEnd == update->msecElemEnd)
        *outAlive = false;
}

// ---- collision ----

// Stops or reflects an elem that hit something. Returns the time from which it goes on. jb_mp_s: 0x10261050
static int32_t FX_CollisionResponse(FxSystem *system, FxUpdateElem *update, const FxTraceResults *trace,
    int32_t msecUpdateBegin, int32_t msecUpdateEnd, float *posWorldOld)
{
    const FxElemDef *elemDef = FX_GetUpdateElemDef(update);
    Vec3Lerp(posWorldOld, update->posWorld, trace->fraction, update->posWorld);
    int32_t msecOnImpact =
        msecUpdateBegin + (int32_t)floorf((float)(msecUpdateEnd - msecUpdateBegin) * trace->fraction);
    const FxEffectDef *effectOnImpact = elemDef->effectOnImpact.handle;
    if ((elemDef->flags & FX_ELEM_DIE_ON_TOUCH) || msecOnImpact == update->msecElemEnd)
    {
        if (effectOnImpact)
            FX_SpawnImpactEffect(system, update, effectOnImpact, msecOnImpact, trace->normal);
        return msecOnImpact;
    }

    // Gravity was already added for the whole step.
    update->elemBaseVel[2] += FX_GetUpdateGravity(update) * (FX_GRAVITY * 0.001f) * (float)(msecUpdateEnd - msecOnImpact);
    float velocity[3];
    FX_GetVelocityAtTime(elemDef, update->randomSeed, update->msecLifeSpan,
        (float)(msecOnImpact - update->msecElemBegin), &update->orient, update->elemBaseVel, velocity);
    const float reflectionFactor =
        FX_RandomFloat(elemDef->reflectionFactor, update->randomSeed, FXRAND_REFLECTION_FACTOR);
    float reflected[3];
    Vec3Scale(velocity, reflectionFactor, reflected);
    if (effectOnImpact && Vec3LengthSq(velocity) > 1.0f)
        FX_SpawnImpactEffect(system, update, effectOnImpact, msecOnImpact, trace->normal);
    if (msecOnImpact == msecUpdateBegin)
    {
        ++msecOnImpact;
        if (Vec3LengthSq(reflected) <= 1.0f && trace->normal[2] > 0.7f)
        {
            update->atRestFraction = FX_GetAtRestFraction(update, msecOnImpact);
            return msecUpdateEnd;
        }
    }
    Vec3Mad(reflected, Vec3Dot(trace->normal, reflected) * -2.0f, trace->normal, reflected);
    for (int32_t i = 0; i < 3; ++i)
        update->elemBaseVel[i] += reflected[i] - velocity[i];
    FX_OrientationPosFromWorldPos(&update->orient, update->posWorld, update->elemOrigin);
    Vec3Copy(update->posWorld, posWorldOld);
    return msecOnImpact;
}

// jb_mp_s: 0x102615F0
static bool FX_UpdateElementPosition_CollidingStep(
    FxSystem *system, FxUpdateElem *update, int32_t msecUpdateBegin, int32_t msecUpdateEnd, float *posWorldOld)
{
    const FxElemDef *elemDef = FX_GetUpdateElemDef(update);
    for (;;)
    {
        update->onGround = false;
        FX_NextElementPosition(update, msecUpdateBegin, msecUpdateEnd);
        FxTraceResults trace = {};
        trace.fraction = 1.0f;
        if (fx_hooks.trace)
        {
            fx_hooks.trace(&trace, posWorldOld, update->posWorld, elemDef->collMins, elemDef->collMaxs,
                FX_COLLISION_CONTENTS);
        }
        if (trace.startsolid || trace.allsolid || trace.fraction == 1.0f)
            break;
        if (trace.normal[2] > 0.7f)
            update->onGround = true;
        msecUpdateBegin =
            FX_CollisionResponse(system, update, &trace, msecUpdateBegin, msecUpdateEnd, posWorldOld);
        if (elemDef->flags & FX_ELEM_DIE_ON_TOUCH)
            return false;
        if (msecUpdateBegin == msecUpdateEnd)
            break;
    }
    FX_OrientationPosFromWorldPos(&update->orient, update->posWorld, update->elemOrigin);
    Vec3Copy(update->posWorld, posWorldOld);
    return true;
}

// jb_mp_s: 0x10261820
static bool FX_UpdateElementPosition_Colliding(FxSystem *system, FxUpdateElem *update)
{
    if (update->atRestFraction != 255)
    {
        FX_OrientationPosToWorldPos(&update->orient, update->elemOrigin, update->posWorld);
        return true;
    }
    float posWorldOld[3];
    FX_OrientationPosToWorldPos(&update->orient, update->elemOrigin, posWorldOld);
    int32_t msecBegin = update->msecUpdateBegin;
    for (int32_t msecEnd = msecBegin + FX_COLLISION_STEP_MSEC; msecEnd < update->msecUpdateEnd;
         msecEnd += FX_COLLISION_STEP_MSEC)
    {
        if (!FX_UpdateElementPosition_CollidingStep(system, update, msecBegin, msecEnd, posWorldOld))
            return false;
        msecBegin = msecEnd;
    }
    return FX_UpdateElementPosition_CollidingStep(system, update, msecBegin, update->msecUpdateEnd, posWorldOld);
}

// False when the elem died of a touch. jb_mp_s: 0x10261A90
static bool FX_UpdateElementPosition(FxSystem *system, FxUpdateElem *update)
{
    const FxElemDef *elemDef = FX_GetUpdateElemDef(update);
    if (elemDef->elemType == FX_ELEM_TYPE_MODEL && (elemDef->flags & FX_ELEM_USE_MODEL_PHYSICS))
        return true;
    if (elemDef->flags & FX_ELEM_USE_COLLISION)
        return FX_UpdateElementPosition_Colliding(system, update);
    if (elemDef->flags & (FX_ELEM_HAS_GRAVITY | FX_ELEM_HAS_VELOCITY_WORLD))
    {
        FX_NextElementPosition(update, update->msecUpdateBegin, update->msecUpdateEnd);
        FX_OrientationPosFromWorldPos(&update->orient, update->posWorld, update->elemOrigin);
        return true;
    }
    // jb_mp_s: 0x1025F9C0
    FX_NextElementPosition_NoExternalForces(
        update, update->msecUpdateBegin, update->msecUpdateEnd, update->elemOrigin, update->posWorld);
    return true;
}

// ---- elems ----

// False when the elem has not begun. jb_mp_s: 0x1025F340
static bool FX_InitUpdateElem(FxUpdateElem *update, FxEffect *effect, int32_t elemIndex, int32_t msecUpdateBegin,
    int32_t msecUpdateEnd, int32_t atRestFraction, int32_t msecElemBegin, int32_t sequence, float *elemOrigin)
{
    memset(update, 0, sizeof(*update));
    update->effect = effect;
    update->msecUpdateBegin = msecUpdateBegin;
    update->msecUpdateEnd = msecUpdateEnd;
    update->msecElemBegin = msecElemBegin;
    if (msecUpdateEnd < msecElemBegin)
        return false;
    update->atRestFraction = atRestFraction;
    update->elemIndex = elemIndex;
    update->sequence = sequence;
    update->randomSeed = FX_ElemRandomSeed(effect, msecElemBegin, sequence);
    const int32_t msecLifeSpan = FX_GetElemLifeSpan(FX_GetEffectElemDef(effect, elemIndex), update->randomSeed);
    update->msecLifeSpan = (float)msecLifeSpan;
    // Through a float, as in the DLL: after 16777 seconds not every millisecond is left.
    update->msecElemEnd = (int32_t)((double)(float)msecElemBegin + (double)update->msecLifeSpan);
    update->elemOrigin = elemOrigin;
    return true;
}

// False when no time passes; then outAlive says whether the elem still lives. jb_mp_s: 0x1025F940
static bool FX_SetupUpdateTimes(FxUpdateElem *update, bool *outAlive)
{
    update->msecUpdateBegin = std::max(update->msecUpdateBegin, update->msecElemBegin);
    if (update->msecUpdateBegin == update->msecUpdateEnd)
    {
        *outAlive = update->msecUpdateBegin < update->msecElemEnd;
        return false;
    }
    update->msecElapsed = (float)(update->msecUpdateEnd - update->msecElemBegin);
    update->normTimeUpdateEnd = update->msecElapsed / update->msecLifeSpan;
    const FxEffect *effect = update->effect;
    FX_GetOrientation(FX_GetUpdateElemDef(update), &effect->frameAtSpawn, &effect->frameNow, update->randomSeed,
        &update->orient);
    return true;
}

// False when the elem is to be freed. jb_mp_s: 0x10261C30
static bool FX_UpdateElement(
    FxSystem *system, FxEffect *effect, FxElem *elem, int32_t msecUpdateBegin, int32_t msecUpdateEnd)
{
    FxUpdateElem update;
    if (!FX_InitUpdateElem(&update, effect, elem->defIndex, msecUpdateBegin, msecUpdateEnd, elem->atRestFraction,
            elem->msecBegin, elem->sequence, elem->origin))
        return true;
    const FxElemDef *elemDef = FX_GetUpdateElemDef(&update);
    float elemOriginPrev[3];
    memcpy(elemOriginPrev, elem->origin, sizeof(elemOriginPrev));
    bool isAlive = true;
    if (update.msecUpdateEnd >= update.msecElemEnd && !elemDef->effectEmitted.handle)
    {
        isAlive = false;
    }
    else
    {
        // An elem that emits goes to its end first.
        update.msecUpdateEnd = std::min(update.msecUpdateEnd, update.msecElemEnd);
        if (!FX_SetupUpdateTimes(&update, &isAlive))
            return isAlive;
        update.elemBaseVel = elem->baseVel;
        update.onGround = false;
        isAlive = FX_UpdateElementPosition(system, &update);
        FX_ProcessEmitting(system, &update, elem, elemOriginPrev, &isAlive);
    }
    if (!isAlive)
    {
        if (elemDef->effectOnDeath.handle)
            FX_SpawnDeathEffect(system, &update);
        return false;
    }
    if (update.atRestFraction == 255 && elem->origin[0] == elemOriginPrev[0] && elem->origin[1] == elemOriginPrev[1] &&
        elem->origin[2] == elemOriginPrev[2] && (!(elemDef->flags & FX_ELEM_USE_COLLISION) || update.onGround))
    {
        update.atRestFraction = FX_GetAtRestFraction(&update, update.msecUpdateEnd);
    }
    elem->atRestFraction = (uint8_t)update.atRestFraction;
    return true;
}

// jb_mp_s: 0x10261E40
static bool FX_UpdateTrailElement(FxSystem *system, FxEffect *effect, const FxTrail *trail, FxTrailElem *trailElem,
    int32_t msecUpdateBegin, int32_t msecUpdateEnd)
{
    FxUpdateElem update;
    if (!FX_InitUpdateElem(&update, effect, trail->defIndex, msecUpdateBegin, msecUpdateEnd, 0, trailElem->msecBegin, 0,
            trailElem->origin))
        return true;
    if (update.msecUpdateEnd >= update.msecElemEnd)
    {
        if (!FX_GetUpdateElemDef(&update)->effectEmitted.handle)
            return false;
        update.msecUpdateEnd = update.msecElemEnd;
    }
    bool isAlive = true;
    if (!FX_SetupUpdateTimes(&update, &isAlive))
        return isAlive;
    float baseVel[3] = { 0.0f, 0.0f, (float)(trailElem->baseVelZ * 0.001000000047497451) };
    update.elemBaseVel = baseVel;
    isAlive = FX_UpdateElementPosition(system, &update);
    trailElem->baseVelZ = (int16_t)std::clamp((int32_t)(baseVel[2] / 0.001000000047497451), -32768, 32767);
    return isAlive;
}

// Updates the elems of a class from elemHandleStart up to elemHandleStop, and those that were added in front of them
// meanwhile. jb_mp_s: 0x10262150
static void FX_UpdateEffectPartialForClass(FxSystem *system, FxEffect *effect, int32_t msecUpdateBegin,
    int32_t msecUpdateEnd, uint16_t elemHandleStart, uint16_t elemHandleStop, uint32_t elemClass)
{
    uint16_t firstBefore = effect->firstElemHandle[elemClass];
    for (;;)
    {
        for (uint16_t handle = elemHandleStart; handle != elemHandleStop;)
        {
            FxElem *elem = FX_ElemFromHandle(system, handle);
            const bool isAlive = FX_UpdateElement(system, effect, elem, msecUpdateBegin, msecUpdateEnd);
            const uint16_t next = elem->nextElemHandleInEffect;
            if (!isAlive)
            {
                FX_FreeElem(system, handle, effect, elemClass);
                if (firstBefore == handle)
                    firstBefore = next;
            }
            handle = next;
        }
        elemHandleStart = effect->firstElemHandle[elemClass];
        if (elemHandleStart == firstBefore)
            return;
        elemHandleStop = firstBefore;
        firstBefore = elemHandleStart;
    }
}

// jb_mp_s: 0x10261F80
static void FX_UpdateEffectPartialTrail(FxSystem *system, FxEffect *effect, FxTrail *trail, int32_t msecUpdateBegin,
    int32_t msecUpdateEnd, uint16_t trailElemStart, uint16_t trailElemStop, const FxSpatialFrame *frameNow)
{
    uint16_t handle = trailElemStart != FX_HANDLE_NONE ? trailElemStart : trail->firstElemHandle;
    // Trails lose their parts from the end, and one more part is kept so that the trail does not shrink in steps.
    bool canFree = handle == trail->firstElemHandle;
    uint16_t last = FX_HANDLE_NONE;
    FxTrailElem *trailElem = nullptr;
    while (handle != trailElemStop)
    {
        trailElem = FX_TrailElemFromHandle(system, handle);
        const uint16_t next = trailElem->nextTrailElemHandle;
        if (FX_UpdateTrailElement(system, effect, trail, trailElem, msecUpdateBegin, msecUpdateEnd))
            canFree = false;
        else if (canFree && last != FX_HANDLE_NONE)
            FX_FreeTrailElem(system, last, effect, trail);
        last = handle;
        handle = next;
    }
    if (last == FX_HANDLE_NONE || last != trail->lastElemHandle)
        return;
    if (canFree)
    {
        FX_FreeTrailElem(system, last, effect, trail);
    }
    else if (effect->status & FX_STATUS_HAS_PENDING_LOOP_ELEMS)
    {
        // The newest part stays at the effect.
        trailElem->msecBegin = msecUpdateEnd;
        trailElem->spawnDist = effect->distanceTraveled;
        orientation_t orient;
        FX_SpatialFrameToOrientation(frameNow, &orient);
        Vec3Copy(orient.origin, trailElem->origin);
        FX_TrailElem_CompressBasis(&orient.axis[1], trailElem->basis);
    }
}

// ---- effects ----

// jb_mp_s: 0x10262AA0
void FX_UpdateEffectPartial(FxSystem *system, FxEffect *effect, int32_t msecUpdateBegin, int32_t msecUpdateEnd,
    float distanceBegin, float distanceEnd, const uint16_t *elemHandleStart, const uint16_t *elemHandleStop,
    const uint16_t *trailElemStart, const uint16_t *trailElemStop)
{
    if (effect->status & FX_STATUS_HAS_PENDING_LOOP_ELEMS)
    {
        const FxEffectDef *def = effect->def;
        FX_ContinueLooping(system, effect, def->elemDefCountLooping, &effect->framePrev, &effect->frameNow,
            effect->msecBegin, msecUpdateBegin, msecUpdateEnd, distanceBegin, distanceEnd);
        if (msecUpdateEnd - effect->msecBegin > def->msecLoopingLife)
            FX_StopEffect(system, effect);
    }
    for (uint32_t elemClass = 0; elemClass < FX_ELEM_CLASS_COUNT; ++elemClass)
    {
        FX_UpdateEffectPartialForClass(system, effect, msecUpdateBegin, msecUpdateEnd, elemHandleStart[elemClass],
            elemHandleStop[elemClass], elemClass);
    }
    int32_t trailIndex = 0;
    for (uint16_t handle = effect->firstTrailHandle; handle != FX_HANDLE_NONE; ++trailIndex)
    {
        FxTrail *trail = FX_TrailFromHandle(system, handle);
        FX_UpdateEffectPartialTrail(system, effect, trail, msecUpdateBegin, msecUpdateEnd,
            trailElemStart ? trailElemStart[trailIndex] : FX_HANDLE_NONE,
            trailElemStop ? trailElemStop[trailIndex] : FX_HANDLE_NONE, &effect->frameNow);
        handle = trail->nextTrailHandle;
    }
    effect->msecLastUpdate = msecUpdateEnd;
}

// jb_mp_s: 0x10262EA0
static void FX_UpdateEffect(FxSystem *system, FxEffect *effect)
{
    if (!(effect->status & FX_STATUS_REF_COUNT_MASK) || effect->msecLastUpdate > system->msecNow)
        return;
    if (effect->dobjHandle != FX_HANDLE_NONE)
    {
        orientation_t orient;
        if (FX_GetBoneOrientation((int16_t)effect->dobjHandle, effect->boneIndex, &orient))
        {
            Vec3Copy(orient.origin, effect->frameNow.origin);
            AxisToQuat(orient.axis, effect->frameNow.quat);
        }
        else
        {
            FX_StopEffect(system, effect);
            effect->dobjHandle = FX_HANDLE_NONE;
        }
    }
    const float distanceBegin = effect->distanceTraveled;
    const float distanceEnd =
        sqrtf(Vec3DistanceSq(effect->frameNow.origin, effect->framePrev.origin)) + distanceBegin;
    const uint16_t none[FX_ELEM_CLASS_COUNT] = { FX_HANDLE_NONE, FX_HANDLE_NONE, FX_HANDLE_NONE };
    FX_UpdateEffectPartial(system, effect, effect->msecLastUpdate, system->msecNow, distanceBegin, distanceEnd,
        effect->firstElemHandle, none, nullptr, nullptr);
    FX_SortNewElemsInEffect(system, effect);
    effect->framePrev = effect->frameNow;
    effect->distanceTraveled = distanceEnd;
}

// jb_mp_s: 0x10263070
static void FX_Update(FxSystem *system, bool nonBoltedOnly)
{
    FX_BeginIteratingOverEffects_Cooperative(system);
    for (long i = system->firstActiveEffect; i != system->firstNewEffect; ++i)
    {
        FxEffect *effect = FX_EffectFromHandle(system, system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)]);
        if (nonBoltedOnly && effect->dobjHandle != FX_HANDLE_NONE)
            continue;
        // Once in each frame.
        if (_InterlockedExchange(&effect->frameCount, system->frameCount) == system->frameCount)
            continue;
        FX_LockEffect(effect);
        FX_UpdateEffect(system, effect);
        FX_UnlockEffect(effect);
    }
    FX_EndIteratingOverEffects_Cooperative(system);
}

// ---- the frame ----

// jb_mp_s: 0x1025DAF0
void FX_SetNextUpdateTime(int32_t msecNow)
{
    FxSystem *system = FX_GetSystem();
    _InterlockedExchange(&system->camera.isValid, 0);
    system->msecNow = msecNow;
    system->frameCount = system->frameCount + 1;
    if (system->frameCount <= 0)
        system->frameCount = 1;
}

float fx_viewTanHalfFovY = 1.0f;

// jb_mp_s: 0x1025DD70
void FX_SetNextUpdateCamera(const FxViewParms &view, float zfar)
{
    fx_viewTanHalfFovY = view.tanHalfFovY;
    FxCamera *camera = &FX_GetSystem()->camera;
    Vec3Copy(view.origin, camera->origin);
    memcpy(camera->axis, view.axis, sizeof(camera->axis));
    Vec3Copy(view.viewOffset, camera->viewOffset);

    Vec3Copy(view.axis[0], camera->frustum[0]);
    const float tanHalfFov[2] = { view.tanHalfFovX, view.tanHalfFovY };
    for (int32_t i = 0; i < 2; ++i)
    {
        const float side = 1.0f / sqrtf(tanHalfFov[i] * tanHalfFov[i] + 1.0f);
        float forward[3];
        Vec3Scale(view.axis[0], tanHalfFov[i] * side, forward);
        Vec3Mad(forward, side, view.axis[1 + i], camera->frustum[1 + i * 2]);
        Vec3Mad(forward, -side, view.axis[1 + i], camera->frustum[2 + i * 2]);
    }
    camera->frustumPlaneCount = 5;
    for (int32_t i = 0; i < 5; ++i)
        camera->frustum[i][3] = Vec3Dot(camera->frustum[i], view.origin);
    if (zfar > 0.0f)
    {
        Vec3Scale(view.axis[0], -1.0f, camera->frustum[5]);
        camera->frustum[5][3] = -camera->frustum[0][3] - zfar;
        camera->frustumPlaneCount = 6;
    }
    _InterlockedExchange(&camera->isValid, 1);
}

// jb_mp_s: 0x1045A980
void FX_UpdateNonDependent()
{
    if (fx_dvars.enable)
        FX_Update(FX_GetSystem(), true);
}

// jb_mp_s: 0x1045A890 (its first part)
void FX_UpdateRemaining()
{
    if (fx_dvars.enable)
        FX_Update(FX_GetSystem(), false);
}

// The new camera is the one that the next effects are spawned for. jb_mp_s: 0x1025DB30
void FX_EndUpdate()
{
    FxSystem *system = FX_GetSystem();
    if (fx_dvars.enable)
        memcpy((void *)&system->cameraPrev, (const void *)&system->camera, sizeof(system->camera));
}

// ---- going back in time ----

static void FX_RestartEffect(FxSystem *system, FxEffect *effect)
{
    effect->msecLastUpdate = effect->msecBegin;
    if (effect->def->msecLoopingLife)
    {
        // The reference that kept the effect is now the one for its loops.
        _InterlockedOr(&effect->status, FX_STATUS_HAS_PENDING_LOOP_ELEMS);
        FX_StartNewEffect(system, effect);
    }
    else
    {
        FX_StartNewEffect(system, effect);
        FX_DelRefToEffect(system, effect);
    }
}

// Kills all effects and gives each one that has to start again a reference. Their handles go to outHandles, in the
// order of the ring. (0x10260240, 0x10262C60)
static int32_t FX_KillEffectsForRewind(FxSystem *system, int32_t msec, uint16_t *outHandles)
{
    int32_t count = 0;
    system->msecNow = msec;
    FX_BeginIteratingOverEffects_Cooperative(system);
    for (long i = system->firstActiveEffect; i != system->firstNewEffect; ++i)
    {
        const uint16_t handle = system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)];
        FxEffect *effect = FX_EffectFromHandle(system, handle);
        if (!FX_IsEffectReferenced(effect))
            continue;
        // Effects of other effects come back by themselves.
        if (effect->msecBegin < msec && effect->owner == handle)
        {
            FX_AddRefToEffect(effect);
            outHandles[count++] = handle;
        }
        FX_LockEffect(effect);
        FX_KillEffect(system, effect);
        FX_UnlockEffect(effect);
    }
    FX_EndIteratingOverEffects_Cooperative(system);
    return count;
}

// jb_mp_s: 0x10260240
void FX_RewindTo_Setup(int32_t msec)
{
    FxSystem *system = FX_GetSystem();
    if (msec > system->msecNow)
        return;
    memset(system->restartList, 0, sizeof(system->restartList));
    uint16_t handles[FX_EFFECT_LIMIT];
    const int32_t count = FX_KillEffectsForRewind(system, msec, handles);
    for (int32_t i = 0; i < count; ++i)
        system->restartList[handles[i] >> 5] |= 1u << (handles[i] & 31);
}

// jb_mp_s: 0x10262DE0
void FX_RewindTo_Finish()
{
    FxSystem *system = FX_GetSystem();
    for (int32_t handle = 0; handle < FX_EFFECT_LIMIT; ++handle)
    {
        if (system->restartList[handle >> 5] & (1u << (handle & 31)))
            FX_RestartEffect(system, FX_EffectFromHandle(system, (uint16_t)handle));
    }
    // SUQOS: DEVIATION - the DLL leaves the list, so a second Finish without a Setup would start the effects twice.
    memset(system->restartList, 0, sizeof(system->restartList));
    FX_RunGarbageCollection(system);
}

// Here the effects start in the order of the ring, in FX_RewindTo_Finish in that of their handles.
// jb_mp_s: 0x10262C60
void FX_RewindTo(int32_t msec)
{
    FxSystem *system = FX_GetSystem();
    if (msec > system->msecNow)
        return;
    uint16_t handles[FX_EFFECT_LIMIT];
    const int32_t count = FX_KillEffectsForRewind(system, msec, handles);
    for (int32_t i = 0; i < count; ++i)
        FX_RestartEffect(system, FX_EffectFromHandle(system, handles[i]));
    FX_RunGarbageCollection(system);
}

} // namespace qos
