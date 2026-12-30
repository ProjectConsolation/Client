#include "botlib/navgen/internal.h"
#include "qcommon/com_base.h"
#include "botlib/navgen/navgen.h"
#include <cmath>

namespace qos::bots::navgen
{
    struct Grazing
    {
        static constexpr float dot          = -0.125f;
        static constexpr float advanceScale = 8.0f;
    };

    void RefreshSightBlockers(const char*)
    {
    }

    bool IsRenderBlocked(const float*, const float*)
    {
        return false;
    }


    static float Dot3(const float* a, const float* b)
    {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    struct ShotHit
    {
        bool isHit;
        bool isStartSolid;
        bool isAllSolid;
        float position[3];
        float normal[3];
    };

    static ShotHit TraceShot(const float* start, const float* end)
    {
        trace_t trace = {};
        const Bounds bounds = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
        BotTrace(&trace, start, end, &bounds, MASK_BOT_WORLD);

        ShotHit hit = {};
        const float fraction = trace.fraction;
        const float* normal = trace.normal;
        hit.isHit = fraction < 1.0f;
        hit.isStartSolid = trace.startsolid != 0;
        hit.isAllSolid = trace.allsolid != 0;
        for (int k = 0; k < 3; ++k)
        {
            hit.position[k] = start[k] + (end[k] - start[k]) * fraction;
            hit.normal[k] = normal[k];
        }
        return hit;
    }

    static float DepthFor(int penetrateType)
    {
        return penetrateType > 0 ? bulletSurfaceDepth : 0.0f;
    }

    static bool IsPenetrationEnabled()
    {
        return base::Dvar_Number("com_bullet_penetrationEnabled") != 0.0;
    }

    static float Distance3Of(const float* a, const float* b)
    {
        const float dx = b[0] - a[0];
        const float dy = b[1] - a[1];
        const float dz = b[2] - a[2];
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    float PenetrationShare(const float* from, const float* to, int penetrateType, float depthScale)
    {
        ShotHit hit = TraceShot(from, to);
        if (hit.isStartSolid)
        {
            return 0.0f;
        }
        if (!hit.isHit)
        {
            return 1.0f;
        }
        if (penetrateType <= 0 || depthScale <= 0.0f || !IsPenetrationEnabled())
        {
            return 0.0f;
        }
        const float length = Distance3Of(from, to);
        if (length < 1.0f)
        {
            return 1.0f;
        }
        const float direction[3] = { (to[0] - from[0]) / length, (to[1] - from[1]) / length, (to[2] - from[2]) / length };

        float power = 1.0f;
        for (int surface = 0; surface < maxBulletPenetrations; ++surface)
        {
            const float entryDepth = DepthFor(penetrateType) * depthScale;
            if (entryDepth <= 0.0f)
            {
                return 0.0f;
            }
            const float entryDot = Dot3(direction, hit.normal);
            if (entryDot > Grazing::dot)
            {
                return 0.0f;
            }
            const float advance = bulletAdvanceThroughSurface / -entryDot;
            const float entry[3] = { hit.position[0], hit.position[1], hit.position[2] };
            const float next[3] = { entry[0] + direction[0] * advance, entry[1] + direction[1] * advance,
                                    entry[2] + direction[2] * advance };
            const ShotHit forward = TraceShot(next, to);

            float backStart[3] = { to[0], to[1], to[2] };
            if (forward.isHit)
            {
                const float backDot = Dot3(direction, forward.normal);
                float backAdvance = bulletAdvancePastExit * Grazing::advanceScale;
                if (backDot <= Grazing::dot)
                {
                    backAdvance = bulletAdvancePastExit / -backDot;
                }
                for (int k = 0; k < 3; ++k)
                {
                    backStart[k] = forward.position[k] - direction[k] * backAdvance;
                }
            }
            const float backEnd[3] = { entry[0] - direction[0] * bulletAdvancePastExit,
                                       entry[1] - direction[1] * bulletAdvancePastExit,
                                       entry[2] - direction[2] * bulletAdvancePastExit };
            const ShotHit back = TraceShot(backStart, backEnd);

            const bool isUnresolved = (back.isHit && back.isAllSolid) || (forward.isStartSolid && back.isStartSolid);
            if (isUnresolved || back.isHit)
            {
                float thickness = 0.0f;
                float depth = entryDepth;
                if (isUnresolved)
                {
                    thickness = Distance3Of(backStart, backEnd);
                }
                else
                {
                    thickness = Distance3Of(entry, back.position);
                    const float exitDepth = DepthFor(penetrateType) * depthScale;
                    if (exitDepth < depth)
                    {
                        depth = exitDepth;
                    }
                }
                if (depth <= 0.0f)
                {
                    return 0.0f;
                }
                if (thickness < 1.0f)
                {
                    thickness = 1.0f;
                }
                power -= thickness / depth;
                if (power <= 0.0f)
                {
                    return 0.0f;
                }
            }
            if (!forward.isHit)
            {
                return power;
            }
            hit = forward;
        }
        return 0.0f;
    }
}
