#pragma once

// A line against boxes. Apart from the rest because the models use it too.

namespace qos
{

struct TraceExtents
{
    float start[3];
    float end[3];
    float invDelta[3]; // 1 / (start - end), 0 when they are equal
};

void CM_CalcTraceExtents(TraceExtents *extents); // sets invDelta
// true: the line misses the box, or only gets to it after fraction.
bool CM_TraceBox(const TraceExtents *extents, const float *mins, const float *maxs, float fraction);

} // namespace qos
