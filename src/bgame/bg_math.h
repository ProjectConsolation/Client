#pragma once

// The vector and angle arithmetic of the shared game code. The DLL adds and multiplies in double and rounds when it
// stores, so these do the same: a move must end on the same float as in the original client.

#include <cmath>
#include <cstdint>

namespace qos::bg_math
{

enum : int32_t
{
    PITCH = 0,
    YAW = 1,
    ROLL = 2,
};

inline constexpr float vec3_origin[3] = {};

constexpr double DEG_TO_RAD = 0.01745329238474369;
constexpr double DEG_TO_TURN = 0.002777777845039964; // 1 / 360 as a float
constexpr double SHORT_TO_ANGLE = 0.0054931640625;   // 360 / 65536

inline void Vec3Copy(const float *from, float *to)
{
    to[0] = from[0];
    to[1] = from[1];
    to[2] = from[2];
}

inline void Vec3Set(float *v, float x, float y, float z)
{
    v[0] = x;
    v[1] = y;
    v[2] = z;
}

inline void Vec3Clear(float *v)
{
    v[0] = v[1] = v[2] = 0.0f;
}

inline float Vec3Dot(const float *a, const float *b)
{
    return (float)((double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2]);
}

inline float Vec2Dot(const float *a, const float *b)
{
    return (float)((double)a[0] * b[0] + (double)a[1] * b[1]);
}

inline void Vec3Sub(const float *a, const float *b, float *out)
{
    out[0] = a[0] - b[0];
    out[1] = a[1] - b[1];
    out[2] = a[2] - b[2];
}

inline void Vec3Add(const float *a, const float *b, float *out)
{
    out[0] = a[0] + b[0];
    out[1] = a[1] + b[1];
    out[2] = a[2] + b[2];
}

inline void Vec3Scale(const float *v, float scale, float *out)
{
    out[0] = v[0] * scale;
    out[1] = v[1] * scale;
    out[2] = v[2] * scale;
}

inline void Vec3Mad(const float *start, double scale, const float *dir, float *out)
{
    out[0] = (float)(dir[0] * scale + start[0]);
    out[1] = (float)(dir[1] * scale + start[1]);
    out[2] = (float)(dir[2] * scale + start[2]);
}

inline void Vec3Lerp(const float *start, const float *end, float fraction, float *out)
{
    for (int32_t i = 0; i < 3; ++i)
        out[i] = (float)(((double)end[i] - start[i]) * fraction + start[i]);
}

inline void Vec3Cross(const float *a, const float *b, float *out)
{
    const float x = (float)((double)a[1] * b[2] - (double)a[2] * b[1]);
    const float y = (float)((double)a[2] * b[0] - (double)a[0] * b[2]);
    const float z = (float)((double)a[0] * b[1] - (double)a[1] * b[0]);
    out[0] = x;
    out[1] = y;
    out[2] = z;
}

inline float Vec3Length(const float *v)
{
    return std::sqrt(Vec3Dot(v, v));
}

inline float Vec2Length(const float *v)
{
    return std::sqrt(Vec2Dot(v, v));
}

inline float Vec3DistanceSq(const float *a, const float *b)
{
    float d[3];
    Vec3Sub(a, b, d);
    return Vec3Dot(d, d);
}

inline float Vec2DistanceSq(const float *a, const float *b)
{
    const float d[2] = { a[0] - b[0], a[1] - b[1] };
    return Vec2Dot(d, d);
}

// These leave a zero vector alone and return the old length.
inline float Vec3NormalizeTo(const float *v, float *out)
{
    const float length = Vec3Length(v);
    if (length > 0.0f)
    {
        const float scale = 1.0f / length;
        out[0] = v[0] * scale;
        out[1] = v[1] * scale;
        out[2] = v[2] * scale;
    }
    else
    {
        Vec3Copy(v, out);
    }
    return length;
}

inline float Vec3Normalize(float *v)
{
    return Vec3NormalizeTo(v, v);
}

inline float Vec2Normalize(float *v)
{
    const float length = Vec2Length(v);
    if (length != 0.0f)
    {
        const float scale = 1.0f / length;
        v[0] *= scale;
        v[1] *= scale;
    }
    return length;
}

inline float ClampFloat(float value, float min, float max)
{
    return value < min ? min : (value > max ? max : value);
}

// -180 to 180
inline float AngleNormalize180(double angle)
{
    const float turns = (float)(angle * DEG_TO_TURN);
    return (float)((turns - std::floor((float)(turns + 0.5))) * 360.0);
}

// 0 to 360
inline float AngleNormalize360(double angle)
{
    const float turns = (float)(angle * DEG_TO_TURN);
    const float result = (float)((turns - std::floor((double)turns)) * 360.0);
    const float over = (float)(result - 360.0);
    return over < 0.0f ? result : over;
}

inline float AngleSubtract(float a, float b)
{
    return AngleNormalize180((float)((double)a - b));
}

inline float ShortToAngle(int32_t angle)
{
    return (float)(angle * SHORT_TO_ANGLE);
}

// jb_mp_s: 0x10421680. Every output may be null.
inline void AngleVectors(const float *angles, float *forward, float *right, float *up)
{
    const float yaw = (float)(angles[1] * DEG_TO_RAD);
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    const float pitch = (float)(angles[0] * DEG_TO_RAD);
    const float cp = std::cos(pitch);
    const float sp = std::sin(pitch);
    const float roll = (float)(angles[2] * DEG_TO_RAD);
    const float cr = std::cos(roll);
    const float sr = std::sin(roll);
    if (forward)
        Vec3Set(forward, cp * cy, cp * sy, -sp);
    if (right)
    {
        const float srsp = sr * sp;
        Vec3Set(right, (float)((double)sy * cr - (double)cy * srsp), (float)(-(double)cy * cr - (double)sy * srsp),
            -sr * cp);
    }
    if (up)
    {
        const float crsp = cr * sp;
        Vec3Set(up, (float)((double)cy * crsp + (double)sy * sr), (float)((double)sy * crsp - (double)sr * cy), cr * cp);
    }
}

// jb_mp_s: 0x1026B050
inline void YawVector(float yaw, float *forward)
{
    const float radians = (float)(yaw * DEG_TO_RAD);
    forward[0] = std::cos(radians);
    forward[1] = std::sin(radians);
}

// 0 to 360, as in vectoangles
// The DLL rounds what atan2 returns before it goes on. jb_mp_s: 0x1008D2B0
inline double FloatAtan2(double y, double x)
{
    return (float)std::atan2(y, x);
}

inline float vectoyaw(const float *v)
{
    if (v[0] == 0.0f && v[1] == 0.0f)
        return 0.0f;
    const float yaw = (float)(FloatAtan2(v[1], v[0]) * 180.0 / 3.141592741012573);
    return yaw < 0.0f ? yaw + 360.0f : yaw;
}

float vectopitch(const float *v); // 0 to 360, down is positive
float vectosignedpitch(const float *v); // -90 to 90
void vectoangles(const float *v, float *angles);
// The pitch of a slope for something that faces yaw.
float PitchForYawOnNormal(float yaw, const float *normal);
// Goes a part of the way: the difference times rate times deltaTime.
float DiffTrack(float target, float current, float rate, float deltaTime);
float DiffTrackAngleLerp(float target, float current, float rate, float deltaTime);
// Goes rate * deltaTime degrees.
float DiffTrackAngle(float target, float current, float rate, float deltaTime);

void QuatSlerp(const float *from, const float *to, float t, float *out);

// The direction that an event sends as a byte. 0 0 0 for a wrong one.
void ByteToDir(uint32_t index, float *dir);
int32_t DirToByte(const float *dir); // the nearest one, 0 to 161

// Rounds to whole numbers, to the nearest even one from the middle (the fistp of the DLL).
void SnapVector(float *v);

} // namespace qos::bg_math
