#pragma once

// Shared by the files of the collision system. Offsets are those of the 32-bit struct.
// The DLL calculates in double and stores floats; the helpers here do the same.

#include "cm_public.h"
#include "cm_tracebox.h"

#include <cmath>

namespace qos
{

// Distance a trace keeps from what it hits.
constexpr double SURFACE_CLIP_EPSILON = 0.125;
constexpr double TRACE_EPSILON = 0.000000476837158203125;

struct TraceCheckCount
{
    int32_t global;
    int32_t *partitions; // the global of the last trace that looked at the partition
};

struct TraceThreadInfo
{
    TraceCheckCount checkcount;
    cbrush_t *box_brush;
    cmodel_t *box_model;
};

struct traceWork_t
{
    TraceExtents extents; // of the centre of the box
    float delta[3];       // 0x24
    float deltaLen;
    float deltaLenSq;
    float midpoint[3]; // 0x38
    float halfDelta[3];
    float halfDeltaAbs[3];
    float size[3];      // 0x5C, half of the box
    float bounds[2][3]; // 0x68, of the whole movement
    uint32_t contents;  // 0x80
    bool isPoint;
    bool axialCullOnly;
    float radius; // 0x88
    float offsetZ;
    float radiusOffset[3]; // 0x90
    float boundingRadius;
    TraceThreadInfo threadInfo; // 0xA0
};

struct leafList_t
{
    int32_t count;
    int32_t maxcount;
    bool overflowed;
    uint16_t *list;
    float bounds[2][3];
    int32_t lastLeaf;
};

[[noreturn]] void CM_Error(const char *text);
void CM_DPrint(int32_t channel, const char *text);

TraceThreadInfo *CM_GetTraceThreadInfo();

void CM_BoxLeafnums_r(leafList_t *ll, int32_t nodenum);

void CM_TraceThroughAabbTree(const traceWork_t *tw, const CollisionAabbTree *aabbTree, trace_t *trace);
void CM_MeshTestInLeaf(const traceWork_t *tw, const cLeaf_t *leaf, trace_t *trace);

void CM_AnglesToAxis(const float *angles, float axis[3][3]);

inline float CM_Dot(const float *a, const float *b)
{
    return (float)((double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2]);
}

inline float CM_LengthSq(const float *v)
{
    return CM_Dot(v, v);
}

inline void CM_Copy(const float *from, float *to)
{
    to[0] = from[0];
    to[1] = from[1];
    to[2] = from[2];
}

inline void CM_Sub(const float *a, const float *b, float *out)
{
    out[0] = a[0] - b[0];
    out[1] = a[1] - b[1];
    out[2] = a[2] - b[2];
}

inline void CM_Add(const float *a, const float *b, float *out)
{
    out[0] = a[0] + b[0];
    out[1] = a[1] + b[1];
    out[2] = a[2] + b[2];
}

inline void CM_Mad(const float *start, float scale, const float *dir, float *out)
{
    out[0] = (float)((double)dir[0] * scale + start[0]);
    out[1] = (float)((double)dir[1] * scale + start[1]);
    out[2] = (float)((double)dir[2] * scale + start[2]);
}

inline void CM_Cross(const float *a, const float *b, float *out)
{
    out[0] = (float)((double)a[1] * b[2] - (double)a[2] * b[1]);
    out[1] = (float)((double)a[2] * b[0] - (double)a[0] * b[2]);
    out[2] = (float)((double)a[0] * b[1] - (double)a[1] * b[0]);
}

// The point at fraction between two points of count values.
inline void CM_Lerp(const float *from, const float *to, float fraction, float *out, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
        out[i] = (float)(((double)to[i] - from[i]) * fraction + from[i]);
}

inline float CM_NormalizeTo(const float *v, float *out)
{
    const float length = sqrtf(CM_LengthSq(v));
    if (length == 0.0f)
    {
        out[0] = out[1] = out[2] = 0.0f;
        return length;
    }
    const float scale = (float)(1.0 / length);
    out[0] = v[0] * scale;
    out[1] = v[1] * scale;
    out[2] = v[2] * scale;
    return length;
}

// By the rows of the matrix: from the space around a model into the model.
inline void CM_Rotate(const float *in, const float axis[3][3], float *out)
{
    const float v[3] = { in[0], in[1], in[2] };
    out[0] = CM_Dot(v, axis[0]);
    out[1] = CM_Dot(v, axis[1]);
    out[2] = CM_Dot(v, axis[2]);
}

// The way back.
inline void CM_RotateBack(const float *in, const float axis[3][3], float *out)
{
    const float v[3] = { in[0], in[1], in[2] };
    for (int32_t i = 0; i < 3; ++i)
        out[i] = (float)((double)axis[0][i] * v[0] + (double)axis[1][i] * v[1] + (double)axis[2][i] * v[2]);
}

// Which part of a line lies on which side of a splitting plane. t1 and t2 are the distances of its ends.
struct TraceSplit
{
    int32_t nearSide; // the child to visit first
    float nearFrac;   // the line up to here is for the near child
    float farFrac;    // and from here on for the other
};

inline TraceSplit CM_SplitTrace(float t1, float t2, float offset, double epsilon)
{
    const float diff = t2 - t1;
    const float absDiff = fabsf(diff);
    TraceSplit split{ 0, 1.0f, 0.0f };
    if (absDiff > epsilon)
    {
        const float invDist = (float)(1.0 / absDiff);
        const float distance = diff < 0.0f ? t1 : -t1;
        split.farFrac = (float)(((double)distance - offset) * invDist);
        split.nearFrac = (float)(((double)distance + offset) * invDist);
        split.nearSide = diff >= 0.0f;
    }
    if (split.nearFrac > 1.0f)
        split.nearFrac = 1.0f;
    if (split.farFrac < 0.0f)
        split.farFrac = 0.0f;
    return split;
}

} // namespace qos
