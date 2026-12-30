#pragma once

// The vector and quaternion arithmetic of the animation code, in the order of operations of the DLL, which adds and
// multiplies in double and rounds when it stores.
// Quaternions are x, y, z, w. "a then b" turns by a first.

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace qos::anim_math
{

constexpr float SHORT_TO_QUAT = 1.0f / 32767.0f; // 0.00003051850944757462
constexpr float HALF_DEG_TO_RAD = 0.008726646192371845f;

inline void Vec3Copy(const float *from, float *to)
{
    to[0] = from[0];
    to[1] = from[1];
    to[2] = from[2];
}

inline void Vec3Clear(float *v)
{
    v[0] = v[1] = v[2] = 0.0f;
}

inline float Vec3Dot(const float *a, const float *b)
{
    return (float)((double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2]);
}

inline float Vec4LengthSq(const float *v)
{
    return (float)((double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2] + (double)v[3] * v[3]);
}

inline void Vec3Add(const float *a, const float *b, float *out)
{
    out[0] = a[0] + b[0];
    out[1] = a[1] + b[1];
    out[2] = a[2] + b[2];
}

inline void Vec3Sub(const float *a, const float *b, float *out)
{
    out[0] = a[0] - b[0];
    out[1] = a[1] - b[1];
    out[2] = a[2] - b[2];
}

inline void Vec3Scale(const float *v, float scale, float *out)
{
    out[0] = v[0] * scale;
    out[1] = v[1] * scale;
    out[2] = v[2] * scale;
}

inline void Vec4Scale(const float *v, float scale, float *out)
{
    out[0] = v[0] * scale;
    out[1] = v[1] * scale;
    out[2] = v[2] * scale;
    out[3] = v[3] * scale;
}

// out = start + scale * dir
inline void Vec3Mad(const float *start, float scale, const float *dir, float *out)
{
    out[0] = (float)((double)scale * dir[0] + start[0]);
    out[1] = (float)((double)scale * dir[1] + start[1]);
    out[2] = (float)((double)scale * dir[2] + start[2]);
}

inline void Vec4Mad(const float *start, float scale, const float *dir, float *out)
{
    out[0] = (float)((double)scale * dir[0] + start[0]);
    out[1] = (float)((double)scale * dir[1] + start[1]);
    out[2] = (float)((double)scale * dir[2] + start[2]);
    out[3] = (float)((double)scale * dir[3] + start[3]);
}

// The DLL's fast 1 / sqrt: one Newton step from the 0x5F3759DF estimate. Its error (up to 0.18 %)
// shows in blended poses, so it is not replaced by an exact one.
inline float I_rsqrt(float number)
{
    const float estimate = std::bit_cast<float>(0x5F3759DFu - (std::bit_cast<uint32_t>(number) >> 1));
    const float half = number * 0.5f;
    return (float)((1.5 - (double)half * estimate * estimate) * estimate);
}

inline void QuatSetIdentity(float *quat)
{
    quat[0] = quat[1] = quat[2] = 0.0f;
    quat[3] = 1.0f;
}

// first, then second.
inline void QuatMultiply(const float *first, const float *second, float *out)
{
    out[0] = (float)((double)first[0] * second[3] + (double)first[3] * second[0] + (double)first[2] * second[1]
        - (double)first[1] * second[2]);
    out[1] = (float)((double)first[1] * second[3] - (double)first[2] * second[0] + (double)first[3] * second[1]
        + (double)first[0] * second[2]);
    out[2] = (float)((double)first[2] * second[3] + (double)first[1] * second[0] - (double)first[0] * second[1]
        + (double)first[3] * second[2]);
    out[3] = (float)((double)first[3] * second[3] - (double)first[0] * second[0] - (double)first[1] * second[1]
        - (double)first[2] * second[2]);
}

// second, then the inverse of first: out = second * conjugate(first).
inline void QuatMultiplyInverse(const float *first, const float *second, float *out)
{
    out[0] = (float)((double)first[3] * second[0] - (double)first[0] * second[3] - (double)first[1] * second[2]
        + (double)first[2] * second[1]);
    out[1] = (float)((double)second[2] * first[0] + (double)second[1] * first[3] - (double)first[1] * second[3]
        - (double)first[2] * second[0]);
    out[2] = (float)((double)second[2] * first[3] - (double)second[1] * first[0] + (double)first[1] * second[0]
        - (double)first[2] * second[3]);
    out[3] = (float)((double)second[3] * first[3] + (double)first[0] * second[0] + (double)second[1] * first[1]
        + (double)first[2] * second[2]);
}

// The rotation of a quaternion whose squared length is 2 / transWeight, as the rows of a matrix.
inline void ConvertQuatToMat(const float *quat, float transWeight, float axis[3][3])
{
    const float x2 = quat[0] * transWeight;
    const float y2 = quat[1] * transWeight;
    const float z2 = quat[2] * transWeight;
    const float xx = quat[0] * x2;
    const float xy = quat[1] * x2;
    const float xz = quat[2] * x2;
    const float xw = quat[3] * x2;
    const float yy = quat[1] * y2;
    const float yz = quat[2] * y2;
    const float yw = quat[3] * y2;
    const float zz = quat[2] * z2;
    const float zw = quat[3] * z2;
    axis[0][0] = (float)(1.0 - ((double)yy + zz));
    axis[0][1] = xy + zw;
    axis[0][2] = xz - yw;
    axis[1][0] = xy - zw;
    axis[1][1] = (float)(1.0 - ((double)xx + zz));
    axis[1][2] = yz + xw;
    axis[2][0] = xz + yw;
    axis[2][1] = yz - xw;
    axis[2][2] = (float)(1.0 - ((double)xx + yy));
}

inline void MatrixTransformVector(const float *in, const float axis[3][3], float *out)
{
    const float x = in[0], y = in[1], z = in[2];
    out[0] = (float)((double)x * axis[0][0] + (double)y * axis[1][0] + (double)z * axis[2][0]);
    out[1] = (float)((double)x * axis[0][1] + (double)y * axis[1][1] + (double)z * axis[2][1]);
    out[2] = (float)((double)x * axis[0][2] + (double)y * axis[1][2] + (double)z * axis[2][2]);
}

inline void MatrixTransposeTransformVector(const float *in, const float axis[3][3], float *out)
{
    const float x = in[0], y = in[1], z = in[2];
    out[0] = (float)((double)x * axis[0][0] + (double)y * axis[0][1] + (double)z * axis[0][2]);
    out[1] = (float)((double)x * axis[1][0] + (double)y * axis[1][1] + (double)z * axis[1][2]);
    out[2] = (float)((double)x * axis[2][0] + (double)y * axis[2][1] + (double)z * axis[2][2]);
}

// first, then second.
inline void MatrixMultiply(const float first[3][3], const float second[3][3], float out[3][3])
{
    float result[3][3];
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            result[row][column] = (float)((double)first[row][0] * second[0][column]
                + (double)first[row][1] * second[1][column] + (double)first[row][2] * second[2][column]);
    memcpy(out, result, sizeof(result));
}

// Angles are pitch, yaw and roll in degrees.
// jb_mp_s: 0x10345680
inline void AnglesToQuat(const float *angles, float *quat)
{
    // Sines and cosines are those of a double, rounded to float: fsincos
    const auto radians = [](float angle) { return (double)(float)((double)angle * HALF_DEG_TO_RAD); };
    const double pitch = radians(angles[0]), yaw = radians(angles[1]), roll = radians(angles[2]);
    const float cp = (float)std::cos(pitch), sp = (float)std::sin(pitch);
    const float cy = (float)std::cos(yaw), sy = (float)std::sin(yaw);
    const float cr = (float)std::cos(roll), sr = (float)std::sin(roll);
    const float cpcy = cp * cy;
    const float spsy = -sp * sy;
    const float cpsy = cp * sy;
    const float spcy = cy * sp;
    quat[0] = (float)((double)sr * cpcy + (double)cr * spsy);
    quat[1] = (float)((double)sr * cpsy + (double)cr * spcy);
    quat[2] = (float)((double)cr * cpsy - (double)sr * spcy);
    quat[3] = (float)((double)cr * cpcy - (double)sr * spsy);
}

// jb_mp_s: 0x10421490
inline void AnglesToAxis(const float *angles, float axis[3][3])
{
    const auto radians = [](float angle) { return (double)(float)((double)angle * 0.01745329238474369); };
    const double pitch = radians(angles[0]), yaw = radians(angles[1]), roll = radians(angles[2]);
    const float cp = (float)std::cos(pitch), sp = (float)std::sin(pitch);
    const float cy = (float)std::cos(yaw), sy = (float)std::sin(yaw);
    const float cr = (float)std::cos(roll), sr = (float)std::sin(roll);
    const double srsp = (double)sr * sp;
    const double crsp = (double)cr * sp;
    axis[0][0] = (float)((double)cp * cy);
    axis[0][1] = (float)((double)cp * sy);
    axis[0][2] = -sp;
    axis[1][0] = (float)((double)cy * srsp - (double)cr * sy);
    axis[1][1] = (float)((double)cr * cy + (double)sy * srsp);
    axis[1][2] = (float)((double)sr * cp);
    axis[2][0] = (float)((double)cy * crsp + (double)sy * sr);
    axis[2][1] = (float)((double)sy * crsp - (double)sr * cy);
    axis[2][2] = (float)((double)cr * cp);
}

// jb_mp_s: 0x1026A2A0
inline void AxisToQuat(const float mat[3][3], float *quat)
{
    const float zDiff = mat[0][1] - mat[1][0], yDiff = mat[2][0] - mat[0][2], xDiff = mat[1][2] - mat[2][1];
    const float xzSum = mat[0][2] + mat[2][0], yzSum = mat[2][1] + mat[1][2], xySum = mat[1][0] + mat[0][1];
    const float test[4][4] = {
        {xDiff, yDiff, zDiff, (float)((double)mat[0][0] + mat[1][1] + mat[2][2] + 1.0)},
        {xzSum, yzSum, (float)((double)mat[2][2] - mat[1][1] - mat[0][0] + 1.0), zDiff},
        {(float)((double)mat[0][0] - mat[1][1] - mat[2][2] + 1.0), xySum, xzSum, xDiff},
        {xySum, (float)((double)mat[1][1] - mat[0][0] - mat[2][2] + 1.0), yzSum, yDiff},
    };
    int best = 0;
    float lengthSq = Vec4LengthSq(test[0]);
    while (lengthSq < 1.0f && best < 3)
        lengthSq = Vec4LengthSq(test[++best]);
    Vec4Scale(test[best], 1.0f / sqrtf(lengthSq), quat);
}

} // namespace qos::anim_math
