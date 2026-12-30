#pragma once

#include <universal/assertive.h>

#include <math.h>
#include <cstdint>

struct Bounds
{
    float midPoint[3];
    float halfSize[3];
};

#define EQUAL_EPSILON 0.001f
#define ZERO_EPSILON 0.000001f
#define WEIGHT_EPSILON EQUAL_EPSILON

#define MAX_11BIT_FLT 0.99951172f

#define CLAMP(x, low, high) ((x) < (low) ? (low) : ((x) > (high) ? (high) : (x)))
#define IS_NAN(x) _isnan(x)

struct cplane_s
{
    float normal[3];
    float dist;
    uint8_t type;
    uint8_t signbits;
    uint8_t pad[2];
};

using vec2 = float[2];
using vec3 = float[3];
using vec4 = float[4];

#define vec2r float*
#define vec3r float*
#define vec4r float*

using mat3x3 = float[3][3];
using mat4x3 = float[4][3];
using mat4x4 = float[4][4];

using uint4 = uint32_t[4];

inline void __cdecl Vec3Copy(const vec3r from, vec3r to);
#define VectorCopy(...) \
    typedef char VectorCopy_From_Quake_Is_Vec3Copy_same_args_though[-1]

#define VectorMA(...) \
    typedef char VectorMA_From_Quake_Is_Vec3Mad[-1]

void __cdecl MatrixInverse(const float (*in)[3], float (*out)[3]);

int __cdecl ProjectedWindingContainsCoplanarPoint(
    const float (*verts)[3],
    int vertCount,
    int x,
    int y,
    const float *point);

inline float Q_fabs(float f);

#define I_rsqrt Q_rsqrt
#define I_fabs Q_fabs

inline float Q_fabs(float f)
{
    return fabsf(f);
}

inline void __cdecl Vec3Copy(const vec3r from, vec3r to)
{
    to[0] = from[0];
    to[1] = from[1];
    to[2] = from[2];
}

