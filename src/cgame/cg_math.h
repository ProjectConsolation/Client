#pragma once

// Vector arithmetic that the client game needs beside that of the shared game code. As there, the sums are made in
// double and rounded when they are stored, like the DLL does.

#include "bgame/bg_math.h"

#include <cmath>
#include <cstdint>

namespace qos
{

// A vector at a right angle to a unit vector. jb_mp_s: 0x1026D4B0
static inline void PerpendicularVector(const float *src, float *dst)
{
    const float sq[3] = { src[0] * src[0], src[1] * src[1], src[2] * src[2] };
    int32_t pos = sq[0] > sq[1] ? 1 : 0;
    if (sq[pos] > sq[2])
        pos = 2;
    const float d = -src[pos];
    bg_math::Vec3Scale(src, d, dst);
    dst[pos] = (float)(dst[pos] + 1.0);
    bg_math::Vec3Normalize(dst);
}

// jb_mp_s: 0x10421490
static inline void AnglesToAxis(const float *angles, float (*axis)[3])
{
    float right[3];
    bg_math::AngleVectors(angles, axis[0], right, axis[2]);
    axis[1][0] = -right[0];
    axis[1][1] = -right[1];
    axis[1][2] = -right[2];
}

// jb_mp_s: 0x1026CDF0
static inline void AxisToAngles(const float (*axis)[3], float *angles)
{
    bg_math::vectoangles(axis[0], angles);
    // Turns the left axis back by yaw and pitch: what remains of it is the roll.
    const float yaw = (float)(-angles[1] * bg_math::DEG_TO_RAD);
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    const float pitch = (float)(-angles[0] * bg_math::DEG_TO_RAD);
    const float cp = std::cos(pitch), sp = std::sin(pitch);
    const float forward = (float)((double)axis[1][0] * cy - (double)axis[1][1] * sy);
    const float right[3] = { (float)((double)axis[1][2] * sp + (double)forward * cp),
        (float)((double)axis[1][0] * sy + (double)axis[1][1] * cy),
        (float)((double)axis[1][2] * cp - (double)forward * sp) };
    const float up = bg_math::vectosignedpitch(right);
    if (right[1] < 0.0f)
        angles[2] = up + (up >= 0.0f ? -180.0f : 180.0f);
    else
        angles[2] = -up;
}

// The shortest way from one angle to another.
static inline float LerpAngle(float from, float to, float fraction)
{
    return (float)((double)bg_math::AngleSubtract(to, from) * fraction + from);
}
static inline float LerpFloat(float from, float to, float fraction)
{
    return (float)(((double)to - from) * fraction + from);
}

// 0 to just below 1
float CG_Random();  // rand() / 32768
static inline float CG_CRandom()
{
    return (float)(CG_Random() * 2.0 - 1.0);
}

} // namespace qos
