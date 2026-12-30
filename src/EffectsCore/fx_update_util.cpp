// Frames, origins and velocities of effect elems.

#include "fx_math.h"
#include "fx_system.h"

#include <algorithm>

namespace qos
{

// jb_mp_s: 0x1024E140
void FX_SpatialFrameToOrientation(const FxSpatialFrame *frame, orientation_t *orient)
{
    Vec3Copy(frame->origin, orient->origin);
    QuatToAxis(frame->quat, orient->axis);
}

void FX_OrientationPosToWorldPos(const orientation_t *orient, const float *pos, float *out)
{
    float rotated[3];
    FX_OrientationDirToWorldDir(orient, pos, rotated);
    Vec3Add(rotated, orient->origin, out);
}

void FX_OrientationPosFromWorldPos(const orientation_t *orient, const float *pos, float *out)
{
    float delta[3];
    Vec3Sub(pos, orient->origin, delta);
    anim_math::MatrixTransposeTransformVector(delta, orient->axis, out);
}

void FX_OrientationDirToWorldDir(const orientation_t *orient, const float *dir, float *out)
{
    anim_math::MatrixTransformVector(dir, orient->axis, out);
}

// jb_mp_s: 0x1024EAB0
void FX_GetSpawnOrigin(const FxSpatialFrame *frame, const FxElemDef *elemDef, int32_t randomSeed, float *origin)
{
    float local[3];
    for (int32_t i = 0; i < 3; ++i)
        local[i] = FX_RandomFloat(elemDef->spawnOrigin[i], randomSeed, (FxRandKey)(FXRAND_ORIGIN_X + i));
    if (elemDef->flags & FX_ELEM_SPAWN_RELATIVE_TO_EFFECT)
    {
        orientation_t orient;
        FX_SpatialFrameToOrientation(frame, &orient);
        FX_OrientationPosToWorldPos(&orient, local, origin);
    }
    else
    {
        Vec3Add(frame->origin, local, origin);
    }
}

// Moves origin to a random place on a sphere, or on a cylinder about the x axis of the frame. jb_mp_s: 0x1024EE80
void FX_OffsetSpawnOrigin(const FxSpatialFrame *frame, const FxElemDef *elemDef, int32_t randomSeed, float *origin)
{
    const int32_t offsetFlags = elemDef->flags & FX_ELEM_SPAWN_OFFSET_MASK;
    if (!offsetFlags)
        return;
    const float radius = FX_RandomFloat(elemDef->spawnOffsetRadius, randomSeed, FXRAND_OFFSET_RADIUS);
    if (offsetFlags == FX_ELEM_SPAWN_OFFSET_SPHERE)
    {
        float dir[3];
        FX_RandomDir(randomSeed, dir);
        Vec3Mad(origin, radius, dir, origin);
        return;
    }
    const float yaw = FX_Random(randomSeed, FXRAND_OFFSET_YAW) * 6.283185482025146f;
    const float height = FX_RandomFloat(elemDef->spawnOffsetHeight, randomSeed, FXRAND_OFFSET_HEIGHT);
    float axis[3][3];
    QuatToAxis(frame->quat, axis);
    Vec3Mad(origin, cosf(yaw) * radius, axis[1], origin);
    Vec3Mad(origin, sinf(yaw) * radius, axis[2], origin);
    Vec3Mad(origin, height, axis[0], origin);
}

// The space in which an elem moves. jb_mp_s: 0x1024F2D0
void FX_GetOrientation(const FxElemDef *elemDef, const FxSpatialFrame *frameAtSpawn, const FxSpatialFrame *frameNow,
    int32_t randomSeed, orientation_t *orient)
{
    switch (elemDef->flags & FX_ELEM_RUN_MASK)
    {
    case FX_ELEM_RUN_RELATIVE_TO_WORLD:
        *orient = { { 0.0f, 0.0f, 0.0f }, { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } } };
        return;
    case FX_ELEM_RUN_RELATIVE_TO_SPAWN:
        FX_SpatialFrameToOrientation(frameAtSpawn, orient);
        return;
    case FX_ELEM_RUN_RELATIVE_TO_EFFECT:
        FX_SpatialFrameToOrientation(frameNow, orient);
        return;
    default:
        break;
    }
    // Forward is away from the place where the elem would be without its offset.
    float(*axis)[3] = orient->axis;
    FX_GetSpawnOrigin(frameAtSpawn, elemDef, randomSeed, orient->origin);
    Vec3Clear(axis[0]);
    FX_OffsetSpawnOrigin(frameAtSpawn, elemDef, randomSeed, axis[0]);
    Vec3Add(orient->origin, axis[0], orient->origin);
    if (Vec3Normalize(axis[0]) == 0.0f)
    {
        axis[0][0] = 1.0f;
        axis[0][1] = 0.0f;
        axis[0][2] = 0.0f;
    }
    if ((elemDef->flags & FX_ELEM_SPAWN_OFFSET_MASK) == FX_ELEM_SPAWN_OFFSET_SPHERE)
    {
        PerpendicularVector(axis[0], axis[2]);
        Vec3Cross(axis[2], axis[0], axis[1]);
        return;
    }
    const float up[3] = { 0.0f, 0.0f, 1.0f };
    const float side[3] = { 0.0f, 1.0f, 0.0f };
    Vec3Cross(fabsf(axis[0][2]) < 0.995f ? up : side, axis[0], axis[1]);
    Vec3Normalize(axis[1]);
    Vec3Cross(axis[0], axis[1], axis[2]);
}

// jb_mp_s: 0x10257470
void FX_AnglesToOrientedAxis(const float *anglesInRad, const orientation_t *orient, float (*axisOut)[3])
{
    const float cp = cosf(anglesInRad[0]), sp = sinf(anglesInRad[0]);
    const float cy = cosf(anglesInRad[1]), sy = sinf(anglesInRad[1]);
    const float cr = cosf(anglesInRad[2]), sr = sinf(anglesInRad[2]);
    const float axis[3][3] = {
        { cp * cy, cp * sy, -sp },
        { sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp },
        { cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp },
    };
    for (int32_t i = 0; i < 3; ++i)
        FX_OrientationDirToWorldDir(orient, axis[i], axisOut[i]);
}

// jb_mp_s: 0x10258310
void FX_GetElemAxis(const FxElemDef *elemDef, int32_t randomSeed, const orientation_t *orient, float msecElapsed,
    float (*axis)[3])
{
    float angles[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        const float start = FX_RandomFloat(elemDef->spawnAngles[i], randomSeed, (FxRandKey)(FXRAND_ANGLES_PITCH + i));
        const float velocity =
            FX_RandomFloat(elemDef->angularVelocity[i], randomSeed, (FxRandKey)(FXRAND_ANGULAR_VELOCITY_PITCH + i));
        angles[i] = velocity * msecElapsed + start;
    }
    FX_AnglesToOrientedAxis(angles, orient, axis);
}

static float FX_RangeComponent(const FxElemVec3Range &range, int32_t randomSeed, int32_t component)
{
    return range.amplitude[component] * FX_Random(randomSeed, (FxRandKey)(FXRAND_VELOCITY_X + component)) +
           range.base[component];
}

// In units per second. jb_mp_s: 0x1024E600
void FX_GetVelocityAtTime(const FxElemDef *elemDef, int32_t randomSeed, float msecLifeSpan, float msecElapsed,
    const orientation_t *orient, const float *baseVel, float *velocity)
{
    Vec3Copy(baseVel, velocity);
    const int32_t intervalCount = elemDef->velIntervalCount;
    if (!elemDef->velSamples || !intervalCount)
        return; // The DLL would read in front of the samples. No stock effect has none.
    const float samplePos = msecElapsed / msecLifeSpan * (float)intervalCount;
    const int32_t index = std::min((int32_t)floorf(samplePos), intervalCount - 1);
    const float lerp = samplePos - (float)index;
    const float weightNext = lerp * (float)intervalCount;
    const float weight = (float)intervalCount - weightNext;
    const FxElemVelStateSample *samples = &elemDef->velSamples[index];
    if (elemDef->flags & FX_ELEM_HAS_VELOCITY_WORLD)
    {
        for (int32_t i = 0; i < 3; ++i)
        {
            velocity[i] += (FX_RangeComponent(samples[0].world.velocity, randomSeed, i) * weight +
                               FX_RangeComponent(samples[1].world.velocity, randomSeed, i) * weightNext) *
                           1000.0f;
        }
    }
    if (elemDef->flags & FX_ELEM_HAS_VELOCITY_LOCAL)
    {
        float local[3], world[3];
        for (int32_t i = 0; i < 3; ++i)
        {
            local[i] = FX_RangeComponent(samples[0].local.velocity, randomSeed, i) * weight +
                       FX_RangeComponent(samples[1].local.velocity, randomSeed, i) * weightNext;
        }
        FX_OrientationDirToWorldDir(orient, local, world);
        Vec3Mad(velocity, 1000.0f, world, velocity);
    }
}

// jb_mp_s: 0x1024E060
bool FX_CullSphere(const FxCamera *camera, int32_t frustumPlaneCount, const float *posWorld, float radius)
{
    for (int32_t i = 0; i < frustumPlaneCount; ++i)
    {
        const float *plane = camera->frustum[i];
        if (Vec3Dot(plane, posWorld) - plane[3] <= -radius)
            return true;
    }
    return false;
}

int32_t FX_GetElemLifeSpan(const FxElemDef *elemDef, int32_t randomSeed)
{
    return FX_RandomInt(elemDef->lifeSpanMsec, randomSeed, FXRAND_LIFE_SPAN);
}

} // namespace qos
