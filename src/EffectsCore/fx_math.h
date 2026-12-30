#pragma once

// Vector arithmetic of the effects code. Vectors, quaternions (x, y, z, w) and matrices (rows) as in
// xanim_math.h; this adds what only the effects need.

#include "xanim/xanim_math.h"

namespace qos
{

using anim_math::ConvertQuatToMat;
using anim_math::Vec3Add;
using anim_math::Vec3Clear;
using anim_math::Vec3Copy;
using anim_math::Vec3Dot;
using anim_math::Vec3Mad;
using anim_math::Vec3Scale;
using anim_math::Vec3Sub;

inline void Vec3Cross(const float *a, const float *b, float *out)
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

inline float Vec3LengthSq(const float *v) { return Vec3Dot(v, v); }

inline float Vec3DistanceSq(const float *a, const float *b)
{
    float delta[3];
    Vec3Sub(a, b, delta);
    return Vec3LengthSq(delta);
}

// jb_mp_s: 0x1026C8D0. Returns the old length.
inline float Vec3Normalize(float *v)
{
    const float length = sqrtf(Vec3LengthSq(v));
    if (length > 0.0f)
        Vec3Scale(v, 1.0f / length, v);
    return length;
}

inline void Vec3Lerp(const float *from, const float *to, float frac, float *out)
{
    for (int i = 0; i < 3; ++i)
        out[i] = (to[i] - from[i]) * frac + from[i];
}

// jb_mp_s: 0x1026D4B0
inline void PerpendicularVector(const float *src, float *dst)
{
    const float sq[3] = { src[0] * src[0], src[1] * src[1], src[2] * src[2] };
    int pos = sq[0] > sq[1];
    if (sq[pos] > sq[2])
        pos = 2;
    const float d = -src[pos];
    Vec3Scale(src, d, dst);
    dst[pos] += 1.0f;
    Vec3Normalize(dst);
}

// jb_mp_s: 0x1026D8F0. Turns point about dir, which has length 1.
inline void RotatePointAroundVector(float *dst, const float *dir, const float *point, float degrees)
{
    const float angle = degrees * 0.01745329238474369f;
    const float c = cosf(angle);
    const float s = sinf(angle);
    const float along = Vec3Dot(dir, point) * (1.0f - c);
    float cross[3];
    Vec3Cross(dir, point, cross);
    float result[3];
    for (int i = 0; i < 3; ++i)
        result[i] = point[i] * c + cross[i] * s + dir[i] * along;
    Vec3Copy(result, dst);
}

// jb_mp_s: 0x1026A2A0
inline void AxisToQuat(const float (*m)[3], float *quat)
{
    const float test[4][4] = {
        { m[1][2] - m[2][1], m[2][0] - m[0][2], m[0][1] - m[1][0], m[0][0] + m[1][1] + m[2][2] + 1.0f },
        { m[0][2] + m[2][0], m[2][1] + m[1][2], m[2][2] - m[1][1] - m[0][0] + 1.0f, m[0][1] - m[1][0] },
        { m[0][0] - m[1][1] - m[2][2] + 1.0f, m[1][0] + m[0][1], m[0][2] + m[2][0], m[1][2] - m[2][1] },
        { m[1][0] + m[0][1], m[1][1] - m[0][0] - m[2][2] + 1.0f, m[2][1] + m[1][2], m[2][0] - m[0][2] },
    };
    int best = 0;
    float lengthSq = anim_math::Vec4LengthSq(test[0]);
    while (lengthSq < 1.0f && best < 3)
        lengthSq = anim_math::Vec4LengthSq(test[++best]);
    anim_math::Vec4Scale(test[best], 1.0f / sqrtf(lengthSq), quat);
}

inline void QuatToAxis(const float *quat, float (*axis)[3]) { ConvertQuatToMat(quat, 2.0f, axis); }

} // namespace qos
