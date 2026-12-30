#include "cm_tracebox.h"

#include <cstdint>
#include <initializer_list>

namespace qos
{

// Without movement along an axis its invDelta is 0, not infinity.
// jb_mp_s: 0x103E6C10
void CM_CalcTraceExtents(TraceExtents *extents)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        const float diff = extents->start[i] - extents->end[i];
        extents->invDelta[i] = diff == 0.0f ? 0.0f : (float)(1.0 / diff);
    }
}

// jb_mp_s: 0x103E6CE0
bool CM_TraceBox(const TraceExtents *extents, const float *mins, const float *maxs, float fraction)
{
    float enterFrac = 0.0f;
    float leaveFrac = fraction;
    float sign = -1.0f;
    for (const float *bounds : { mins, maxs })
    {
        for (int32_t i = 0; i < 3; ++i)
        {
            const float d1 = (extents->start[i] - bounds[i]) * sign;
            const float d2 = (extents->end[i] - bounds[i]) * sign;
            const float frac = (float)((double)extents->invDelta[i] * d1 * sign);
            if (d1 > 0.0f)
            {
                if (d2 > 0.0f || frac >= leaveFrac)
                    return true;
                if (frac > enterFrac)
                    enterFrac = frac;
            }
            else if (d2 > 0.0f)
            {
                if (frac <= enterFrac)
                    return true;
                if (frac < leaveFrac)
                    leaveFrac = frac;
            }
        }
        sign = 1.0f;
    }
    return false;
}

} // namespace qos
