#include "botlib/navgen/internal.h"
#include "botlib/navgen/navgen.h"
#include <cmath>

namespace qos::bots::navgen
{
    int traceCount = 0;

    int statRayMiss = 0;
    int statRayStartSolid = 0;
    int statRaySlope = 0;
    int statRayZero = 0;
    int statMantleFaces = 0;
    int statMantleUnflagged = 0;
    int statMantleSlopes = 0;
    int statMantleNoApproach = 0;
    int statMantleWalled = 0;
    int statMantleLinks = 0;
    int statMantleOver = 0;
    int statMantleEngineRefused = 0;
    int statHopLinks = 0;
    int statSlideLinks = 0;
    int statLadderLinks = 0;
    int statLadderFaces = 0;
    int statLadderNoTop = 0;
    int statLadderBlocked = 0;
    int statLadderJumpLinks = 0;


    bool probeVerbose = false;

    static constexpr Bounds rayBounds = { { 0.0f, 0.0f, 0.0f }, { 0.75f, 0.75f, 0.75f } };


    void ResetTraceStats()
    {
        traceCount = 0;
        statRayMiss = 0;
        statRayStartSolid = 0;
        statRaySlope = 0;
        statRayZero = 0;
        statMantleFaces = 0;
        statMantleUnflagged = 0;
        statMantleSlopes = 0;
        statMantleNoApproach = 0;
        statMantleWalled = 0;
        statMantleLinks = 0;
        statMantleOver = 0;
        statMantleEngineRefused = 0;
        statHopLinks = 0;
        statSlideLinks = 0;
        statLadderLinks = 0;
        statLadderFaces = 0;
        statLadderNoTop = 0;
        statLadderBlocked = 0;
        statLadderJumpLinks = 0;
    }


    TraceHit TraceFull(const float* start, const float* end, const Bounds* bounds, int contentmask)
    {
        trace_t trace = {};

        ++traceCount;
        BotTrace(&trace, start, end, bounds, contentmask);

        TraceHit hit = {};
        hit.fraction = trace.fraction;
        const float* normal = trace.normal;
        hit.normal[0] = normal[0];
        hit.normal[1] = normal[1];
        hit.normal[2] = normal[2];
        hit.normalZ = normal[2];
        hit.hitType = trace.hitType;
        hit.hitId = trace.hitId;
        hit.surfaceFlags = trace.surfaceFlags;
        hit.contents = trace.contents;
        hit.isStartSolid = trace.startsolid != 0;
        return hit;
    }

    float TraceWorld(const float* start, const float* end, const Bounds* bounds, float* outNormalZ)
    {
        const TraceHit hit = TraceFull(start, end, bounds, MASK_DEADSOLID);
        if (outNormalZ)
        {
            *outNormalZ = hit.normalZ;
        }
        return hit.fraction;
    }

    static float TraceBox(const float* start, const float* end, float halfHeight, float* outNormalZ)
    {
        const Bounds bounds = { { 0.0f, 0.0f, halfHeight }, { 15.0f, 15.0f, halfHeight } };
        return TraceWorld(start, end, &bounds, outNormalZ);
    }

    static TraceHit RayDown(float x, float y, float fromZ, float depth)
    {
        const float start[3] = { x, y, fromZ };
        const float end[3] = { x, y, fromZ - depth };
        return TraceFull(start, end, &rayBounds, MASK_DEADSOLID);
    }

    bool GroundRay(float x, float y, float fromZ, float depth, float* outZ, float* outNormalZ)
    {
        const TraceHit hit = RayDown(x, y, fromZ, depth);
        if (hit.isStartSolid || hit.fraction < 0.01f || hit.fraction >= 1.0f)
        {
            return false;
        }

        *outZ = fromZ - depth * hit.fraction;
        *outNormalZ = hit.normalZ;
        return true;
    }

    bool GroundRayBox(float x, float y, float fromZ, float depth, float halfWidth, float* outZ, float* outNormalZ)
    {
        const Bounds bounds = { { 0.0f, 0.0f, 0.0f }, { halfWidth, halfWidth, 0.75f } };
        const float start[3] = { x, y, fromZ };
        const float end[3] = { x, y, fromZ - depth };
        const TraceHit hit = TraceFull(start, end, &bounds, MASK_DEADSOLID);
        if (hit.isStartSolid || hit.fraction < 0.01f || hit.fraction >= 1.0f)
        {
            return false;
        }

        *outZ = fromZ - depth * hit.fraction;
        *outNormalZ = hit.normalZ;
        return true;
    }

    GroundHit SnapBesideSolid(float x, float y, float fromZ, const float* parent, float* outX, float* outY)
    {
        static const float pushOffsets[12] = { 4.0f, -4.0f, 8.0f, -8.0f, 12.0f, -12.0f, 16.0f, -16.0f, 20.0f, -20.0f, 24.0f, -24.0f };
        static const float startDrops[2] = { 0.0f, 16.0f };
        const float point[2] = { x, y };
        float tries[28][2];
        int tryCount = 0;

        for (int axis = 0; axis < 2; ++axis)
        {
            float parentOffset = parent[axis] - point[axis];
            if (parentOffset > 24.0f)
            {
                parentOffset = 24.0f;
            }
            if (parentOffset < -24.0f)
            {
                parentOffset = -24.0f;
            }
            if (std::fabs(parentOffset) >= 4.0f)
            {
                tries[tryCount][0] = x;
                tries[tryCount][1] = y;
                tries[tryCount][axis] += parentOffset;
                ++tryCount;
            }
        }
        for (const float push : pushOffsets)
        {
            tries[tryCount][0] = x + push;
            tries[tryCount][1] = y;
            ++tryCount;
            tries[tryCount][0] = x;
            tries[tryCount][1] = y + push;
            ++tryCount;
        }

        const GroundHit lower = SnapToGround(x, y, fromZ - startDrops[1], 80.0f - startDrops[1]);
        if (lower.isValid)
        {
            const float candidate[3] = { x, y, lower.z };
            if (CanWalk(parent, candidate) || CanWalkCrouched(parent, candidate))
            {
                *outX = x;
                *outY = y;
                return lower;
            }
        }
        for (int t = 0; t < tryCount; ++t)
        {
            for (const float drop : startDrops)
            {
                const GroundHit shifted = SnapToGround(tries[t][0], tries[t][1], fromZ - drop, 80.0f - drop);
                if (!shifted.isValid)
                {
                    continue;
                }
                const float candidate[3] = { tries[t][0], tries[t][1], shifted.z };
                if (CanWalk(parent, candidate) || CanWalkCrouched(parent, candidate))
                {
                    *outX = tries[t][0];
                    *outY = tries[t][1];
                    return shifted;
                }
                break;
            }
        }

        GroundHit none = {};
        return none;
    }

    bool IsInsideSolid(float x, float y, float z)
    {
        const float point[3] = { x, y, z };
        return TraceFull(point, point, &rayBounds, MASK_DEADSOLID).isStartSolid;
    }

    int SurfaceFlagsUnder(float x, float y, float z)
    {
        const TraceHit hit = RayDown(x, y, z + 4.0f, 8.0f);
        if (hit.fraction >= 1.0f)
        {
            return 0;
        }
        return hit.surfaceFlags;
    }

    bool IsInsidePlayerClip(float x, float y, float z)
    {
        const float point[3] = { x, y, z };
        const TraceHit hit = TraceFull(point, point, &rayBounds, CONTENTS_PLAYERCLIP);
        return hit.isStartSolid;
    }


    bool ClearThroughGlass(const float* start, const float* end, const Bounds* bounds)
    {
        const TraceHit hit = TraceFull(start, end, bounds, MASK_DEADSOLID);
        return !hit.isStartSolid && hit.fraction >= 1.0f;
    }

    GroundHit SnapToGround(float x, float y, float fromZ, float depth)
    {
        GroundHit hit = {};

        static const float rayReach[4] = { NavMove::snapReachUp, 40.0f, 24.0f, 8.0f };
        float groundZ = 0.0f;
        float rayNormalZ = 0.0f;
        bool hasFloor = false;
        bool isEveryStartSolid = true;
        for (const float reach : rayReach)
        {
            const TraceHit ray = RayDown(x, y, fromZ + reach, reach + depth);
            if (ray.isStartSolid || ray.fraction < 0.01f)
            {
                continue;
            }
            isEveryStartSolid = false;
            if (ray.fraction >= 1.0f)
            {
                break;
            }
            groundZ = fromZ + reach - (reach + depth) * ray.fraction;
            rayNormalZ = ray.normalZ;
            hasFloor = true;
            break;
        }
        if (!hasFloor)
        {
            if (isEveryStartSolid)
            {
                ++statRayStartSolid;
                hit.isRayStartSolid = true;
            }
            else
            {
                ++statRayMiss;
            }
            return hit;
        }

        hit.rayZ = groundZ;
        hit.rayNormalZ = rayNormalZ;

        float slopeLift = 0.0f;
        if (rayNormalZ > 0.1f && rayNormalZ < NavMove::trueNormalMin)
        {
            ++statRaySlope;
            hit.isSlope = true;
            float slopeNormal = rayNormalZ;
            if (slopeNormal < 0.35f)
            {
                slopeNormal = 0.35f;
            }
            slopeLift = Hull::halfWidth * std::sqrt(1.0f / (slopeNormal * slopeNormal) - 1.0f);
        }
        else if (rayNormalZ <= 0.1f)
        {
            ++statRayZero;
        }

        static const float fitTable[4][2] = {
            { Hull::standHalfHeight,  1.0f },
            { Hull::standHalfHeight,  NavMove::stepUpMax + 1.0f },
            { Hull::crouchHalfHeight, 1.0f },
            { Hull::crouchHalfHeight, NavMove::stepUpMax + 1.0f },
        };
        for (const float* fit : fitTable)
        {
            const float halfHeight = fit[0];
            const float start[3] = { x, y, groundZ + fit[1] + slopeLift };
            const float end[3] = { x, y, groundZ - 2.0f };

            float normalZ = 0.0f;
            const float fraction = TraceBox(start, end, halfHeight, &normalZ);
            if (fraction < 0.001f)
            {
                continue;
            }
            if (fraction >= 1.0f || normalZ < NavMove::walkableNormal)
            {
                continue;
            }

            hit.isValid = true;
            hit.needsCrouch = halfHeight == Hull::crouchHalfHeight;
            hit.z = start[2] + (end[2] - start[2]) * fraction;
            hit.normalZ = normalZ;
            return hit;
        }

        return hit;
    }


    static bool SlideSegment(const float* fromXY, const float* toXY, float* z, float halfHeight)
    {
        const Bounds bounds = { { 0.0f, 0.0f, halfHeight }, { 15.0f, 15.0f, halfHeight } };
        float start[3] = { fromXY[0], fromXY[1], *z };
        float end[3] = { toXY[0], toXY[1], *z };

        TraceHit hit = TraceFull(start, end, &bounds, MASK_DEADSOLID);
        if (hit.fraction >= 1.0f)
        {
            return true;
        }
        for (int bump = 0; bump < 4 && hit.normalZ >= NavMove::walkableNormal; ++bump)
        {
            const float contact[3] = {
                start[0] + (end[0] - start[0]) * hit.fraction,
                start[1] + (end[1] - start[1]) * hit.fraction,
                start[2] + (end[2] - start[2]) * hit.fraction,
            };
            const float dx = toXY[0] - contact[0];
            const float dy = toXY[1] - contact[1];
            const float dz = -(hit.normal[0] * dx + hit.normal[1] * dy) / hit.normal[2];
            if (probeVerbose)
            {
                Report("navgen:       slide: ground (normal %.2f) at %.0f%%, clipped along the plane, %+.1f up\n",
                       hit.normalZ, hit.fraction * 100.0f, dz);
            }

            start[0] = contact[0];
            start[1] = contact[1];
            start[2] = contact[2];
            end[0] = toXY[0];
            end[1] = toXY[1];
            end[2] = contact[2] + dz + NavMove::groundLift;

            hit = TraceFull(start, end, &bounds, MASK_DEADSOLID);
            if (hit.fraction >= 1.0f)
            {
                *z = end[2];
                return true;
            }
        }

        const float contact[3] = {
            start[0] + (end[0] - start[0]) * hit.fraction,
            start[1] + (end[1] - start[1]) * hit.fraction,
            start[2] + (end[2] - start[2]) * hit.fraction,
        };
        const float lifted[3] = { contact[0], contact[1], contact[2] + NavMove::stepUpMax };
        if (TraceWorld(contact, lifted, &bounds, nullptr) < 1.0f)
        {
            if (probeVerbose)
            {
                Report("navgen:       slide: stopped at %.0f%%, no room to step up\n", hit.fraction * 100.0f);
            }
            return false;
        }

        const float liftedEnd[3] = { toXY[0], toXY[1], contact[2] + NavMove::stepUpMax };
        if (TraceWorld(lifted, liftedEnd, &bounds, nullptr) < 1.0f)
        {
            if (probeVerbose)
            {
                Report("navgen:       slide: stopped at %.0f%%, stepped up, blocked again\n", hit.fraction * 100.0f);
            }
            return false;
        }

        if (probeVerbose)
        {
            Report("navgen:       slide: stopped at %.0f%%, stepped up and through\n", hit.fraction * 100.0f);
        }
        *z = contact[2] + NavMove::stepUpMax;
        return true;
    }


    bool HasShoulderRoom(float x, float y, float z, bool crouch, float* outPushX, float* outPushY)
    {
        static const float shifts[4][2] = {
            { NavMove::shoulderShift, 0.0f }, { -NavMove::shoulderShift, 0.0f },
            { 0.0f, NavMove::shoulderShift }, { 0.0f, -NavMove::shoulderShift },
        };

        if (outPushX)
        {
            *outPushX = 0.0f;
            *outPushY = 0.0f;
        }
        const float halfHeight = crouch ? Hull::crouchHalfHeight : Hull::standHalfHeight;
        const float fromXY[2] = { x, y };

        for (const float* shift : shifts)
        {
            const float toXY[2] = { x + shift[0], y + shift[1] };
            float shiftedZ = z + NavMove::groundLift;
            if (probeVerbose)
            {
                Report("navgen:     shoulder shift %+.0f %+.0f:\n", shift[0], shift[1]);
            }
            if (SlideSegment(fromXY, toXY, &shiftedZ, halfHeight))
            {
                continue;
            }

            float stepZ = 0.0f;
            float stepNormalZ = 0.0f;
            const float riserReach = NavMove::stepUpMax + 4.0f;
            const bool isRiser = GroundRay(toXY[0], toXY[1], z + riserReach, riserReach + NavMove::walkDropMax,
                                           &stepZ, &stepNormalZ)
                && stepZ - z > 2.0f && stepZ - z <= NavMove::stepUpMax;
            if (probeVerbose)
            {
                Report("navgen:       blocked; floor there %s\n",
                       isRiser ? "is a riser, allowed" : "is not a riser, rejected");
            }
            if (!isRiser)
            {
                if (outPushX)
                {
                    *outPushX = -shift[0] / NavMove::shoulderShift;
                    *outPushY = -shift[1] / NavMove::shoulderShift;
                }
                return false;
            }
        }
        return true;
    }


    static constexpr float flightRise = 4.0f;

    static bool FootingCore(float x, float y, float z, bool allowLowSides)
    {
        static const float offsetTable[4][2] = {
            { 14.0f, 0.0f }, { -14.0f, 0.0f }, { 0.0f, 14.0f }, { 0.0f, -14.0f },
        };

        float centreZ = 0.0f;
        float centreNormalZ = 0.0f;
        if (!GroundRay(x, y, z + 24.0f, 64.0f, &centreZ, &centreNormalZ))
        {
            return false;
        }

        float slopeNormal = centreNormalZ;
        if (slopeNormal < NavMove::walkableNormal)
        {
            slopeNormal = NavMove::walkableNormal;
        }
        const float slopeTan = std::sqrt(1.0f / (slopeNormal * slopeNormal) - 1.0f);
        const float tolerance = 24.0f + Hull::halfWidth * slopeTan;

        const float lowAllowance = tolerance + NavMove::jumpHeight;
        const float rayDepth = (z + 24.0f) - (centreZ - lowAllowance) + 1.0f;

        bool isFound[4] = { false, false, false, false };
        float delta[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        for (int side = 0; side < 4; ++side)
        {
            const float* offset = offsetTable[side];
            float groundZ = 0.0f;
            float normalZ = 0.0f;
            if (!GroundRayBox(x + offset[0], y + offset[1], z + 24.0f, rayDepth, 3.0f, &groundZ, &normalZ))
            {
                if (!allowLowSides)
                {
                    return false;
                }
                continue;
            }
            delta[side] = groundZ - centreZ;
            if (delta[side] > tolerance)
            {
                return false;
            }
            if (delta[side] < -tolerance && !allowLowSides)
            {
                return false;
            }
            if (normalZ > 0.1f && normalZ < NavMove::walkableNormal)
            {
                return false;
            }
            isFound[side] = true;
        }

        bool isPlain = true;
        for (int side = 0; side < 4; ++side)
        {
            if (!isFound[side] || delta[side] < -tolerance)
            {
                isPlain = false;
            }
        }
        if (isPlain)
        {
            return true;
        }

        for (int axis = 0; axis < 2; ++axis)
        {
            const int a = axis * 2;
            const int b = a + 1;
            const bool isFlight = isFound[a] && isFound[b]
                && std::fabs(delta[a]) <= tolerance && std::fabs(delta[b]) <= tolerance
                && delta[a] * delta[b] < 0.0f
                && std::fabs(delta[a]) >= flightRise && std::fabs(delta[b]) >= flightRise;
            if (isFlight)
            {
                return true;
            }
        }
        return false;
    }

    bool HasSolidFooting(float x, float y, float z)
    {
        return FootingCore(x, y, z, false);
    }

    bool HasPathFooting(float x, float y, float z)
    {
        return FootingCore(x, y, z, true);
    }


    GroundHit GroundFitNoGlass(float x, float y, float ledgeZ)
    {
        GroundHit hit = {};
        hit.rayZ = ledgeZ;

        for (int attempt = 0; attempt < 2; ++attempt)
        {
            const bool crouch = attempt == 1;
            const float halfHeight = crouch ? Hull::crouchHalfHeight : Hull::standHalfHeight;
            const Bounds bounds = { { 0.0f, 0.0f, halfHeight }, { 15.0f, 15.0f, halfHeight } };
            const float start[3] = { x, y, ledgeZ + 10.0f };
            const float end[3] = { x, y, ledgeZ + 1.0f };

            const TraceHit drop = TraceFull(start, end, &bounds, MASK_DEADSOLID);
            if (drop.isStartSolid || drop.fraction < 1.0f)
            {
                continue;
            }

            hit.isValid = true;
            hit.needsCrouch = crouch;
            hit.z = ledgeZ;
            hit.normalZ = NavMove::walkableNormal;
            hit.rayNormalZ = NavMove::walkableNormal;
            return hit;
        }

        return hit;
    }


    static bool CanWalkWith(const float* from, const float* to, float halfHeight)
    {
        const float dx = to[0] - from[0];
        const float dy = to[1] - from[1];
        const float distance = std::sqrt(dx * dx + dy * dy);
        if (distance < 1.0f)
        {
            return true;
        }

        const Bounds bounds = { { 0.0f, 0.0f, halfHeight }, { 15.0f, 15.0f, halfHeight } };
        const int segments = static_cast<int>(distance / NavMove::walkSegment) + 1;
        float previous[2] = { from[0], from[1] };
        float groundZ = from[2];
        float z = groundZ + NavMove::groundLift;

        for (int i = 1; i <= segments; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(segments);
            const float next[2] = { from[0] + dx * t, from[1] + dy * t };

            if (probeVerbose)
            {
                Report("navgen:     seg %d/%d to %.0f %.0f from floor %.1f:\n", i, segments, next[0], next[1], groundZ);
            }
            if (!SlideSegment(previous, next, &z, halfHeight))
            {
                return false;
            }

            const float landStart[3] = { next[0], next[1], z };
            const float landEnd[3] = { next[0], next[1], groundZ - NavMove::walkDropMax };
            float normalZ = 0.0f;
            const float fraction = TraceWorld(landStart, landEnd, &bounds, &normalZ);
            if (fraction >= 1.0f || normalZ < NavMove::walkableNormal)
            {
                if (probeVerbose)
                {
                    Report("navgen:       land: %s\n", fraction >= 1.0f
                           ? "nothing to stand on within the fall tolerance"
                           : "surface too steep to stand on");
                }
                return false;
            }

            groundZ = landStart[2] + (landEnd[2] - landStart[2]) * fraction;
            z = groundZ + NavMove::groundLift;
            if (probeVerbose)
            {
                Report("navgen:       land: floor %.1f, normal %.2f\n", groundZ, normalZ);
            }
            previous[0] = next[0];
            previous[1] = next[1];
        }

        const bool arrived = std::fabs(groundZ - to[2]) <= NavMove::arriveSlack;
        if (probeVerbose)
        {
            Report("navgen:     arrival: floor %.1f vs target %.1f, %s\n", groundZ, to[2],
                   arrived ? "within slack" : "too far off");
        }
        return arrived;
    }

    bool CanWalk(const float* from, const float* to)
    {
        return CanWalkWith(from, to, Hull::standHalfHeight);
    }

    bool CanWalkCrouched(const float* from, const float* to)
    {
        return CanWalkWith(from, to, Hull::crouchHalfHeight);
    }


    static bool CanDropUpTo(const float* from, const float* to, float maxFall)
    {
        const float fall = from[2] - to[2];
        if (fall < DropLink::stepMin || fall > maxFall)
        {
            if (probeVerbose)
            {
                Report("navgen:     drop: fall %.0f outside %.0f..%.0f\n", fall, DropLink::stepMin, maxFall);
            }
            return false;
        }
        if (IsInHurtVolume(to))
        {
            if (probeVerbose)
            {
                Report("navgen:     drop: the landing is in a hurt volume\n");
            }
            return false;
        }

        static const float exitHeights[6] = { NavMove::groundLift, 6.0f, 12.0f, 20.0f, 28.0f, NavMove::jumpHeight };
        const Bounds bounds = { { 0.0f, 0.0f, Hull::standHalfHeight }, { 15.0f, 15.0f, Hull::standHalfHeight } };
        for (const float exitHeight : exitHeights)
        {
            const float ledge[3] = { from[0], from[1], from[2] + exitHeight };
            const float exit[3] = { to[0], to[1], from[2] + exitHeight };
            if (TraceWorld(ledge, exit, &bounds, nullptr) < 1.0f)
            {
                if (probeVerbose)
                {
                    Report("navgen:     drop: exit at +%.0f blocked\n", exitHeight);
                }
                continue;
            }

            const float landing[3] = { to[0], to[1], to[2] + 4.0f };
            const float landFraction = TraceBox(exit, landing, Hull::standHalfHeight, nullptr);
            if (landFraction >= 0.95f)
            {
                if (probeVerbose)
                {
                    Report("navgen:     drop: fall %.0f, exit at +%.0f clear, lands\n", fall, exitHeight);
                }
                return true;
            }
            if (probeVerbose)
            {
                Report("navgen:     drop: exit at +%.0f clear, the fall stops %.0f%% of the way down\n",
                       exitHeight, landFraction * 100.0f);
            }
        }
        return false;
    }


    bool CanSlideDown(const float* from, const float* to)
    {
        const float fall = from[2] - to[2];
        if (fall < DropLink::min || fall > DropLink::max)
        {
            if (probeVerbose)
            {
                Report("navgen:     slide-down: fall %.0f outside %.0f..%.0f\n", fall, DropLink::min, DropLink::max);
            }
            return false;
        }

        const float dx = to[0] - from[0];
        const float dy = to[1] - from[1];
        const float distance = std::sqrt(dx * dx + dy * dy);
        const int samples = static_cast<int>(distance / NavMove::walkSegment) + 1;
        const Bounds bounds = { { 0.0f, 0.0f, Hull::crouchHalfHeight }, { 15.0f, 15.0f, Hull::crouchHalfHeight } };

        float previousFloor = from[2];
        for (int i = 1; i <= samples; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(samples);
            const float sx = from[0] + dx * t;
            const float sy = from[1] + dy * t;

            float floorZ = 0.0f;
            float normalZ = 0.0f;
            if (!GroundRay(sx, sy, previousFloor + 24.0f, 24.0f + 60.0f + 1.0f, &floorZ, &normalZ))
            {
                if (probeVerbose)
                {
                    Report("navgen:     slide-down: sample %d/%d at %.0f %.0f: no floor within 60 of %.1f\n",
                           i, samples, sx, sy, previousFloor);
                }
                return false;
            }
            if (previousFloor - floorZ > 60.0f)
            {
                if (probeVerbose)
                {
                    Report("navgen:     slide-down: sample %d/%d: floor %.1f is a cliff below %.1f\n",
                           i, samples, floorZ, previousFloor);
                }
                return false;
            }

            float slopeNormal = normalZ;
            if (slopeNormal < 0.35f)
            {
                slopeNormal = 0.35f;
            }
            const float slopeTan = std::sqrt(1.0f / (slopeNormal * slopeNormal) - 1.0f);
            const float body[3] = { sx, sy, floorZ + 4.0f + Hull::halfWidth * slopeTan };
            const TraceHit fit = TraceFull(body, body, &bounds, MASK_DEADSOLID);
            if (fit.isStartSolid)
            {
                if (probeVerbose)
                {
                    Report("navgen:     slide-down: sample %d/%d: crouch body does not fit at floor %.1f\n",
                           i, samples, floorZ);
                }
                return false;
            }

            if (probeVerbose)
            {
                Report("navgen:     slide-down: sample %d/%d: floor %.1f normal %.2f, fits\n",
                       i, samples, floorZ, normalZ);
            }
            previousFloor = floorZ;
        }

        const bool arrived = std::fabs(previousFloor - to[2]) <= NavMove::arriveSlack;
        if (probeVerbose)
        {
            Report("navgen:     slide-down: arrival floor %.1f vs target %.1f, %s\n",
                   previousFloor, to[2], arrived ? "within slack" : "too far off");
        }
        return arrived;
    }


    static bool HopArcClear(const float* from, const float* to, float rise)
    {
        const Bounds bounds = { { 0.0f, 0.0f, Hull::standHalfHeight }, { 15.0f, 15.0f, Hull::standHalfHeight } };
        const float apexZ = from[2] + NavMove::jumpHeight;

        const float foot[3] = { from[0], from[1], from[2] + NavMove::groundLift };
        const float apex[3] = { from[0], from[1], apexZ };
        const TraceHit up = TraceFull(foot, apex, &bounds, MASK_DEADSOLID);
        if (up.isStartSolid || up.fraction < 1.0f)
        {
            if (probeVerbose)
            {
                Report("navgen:     hop: rise %.0f, no headroom for the jump\n", rise);
            }
            return false;
        }

        const float over[3] = { to[0], to[1], apexZ };
        const TraceHit across = TraceFull(apex, over, &bounds, MASK_DEADSOLID);
        if (across.fraction < 1.0f)
        {
            if (probeVerbose)
            {
                Report("navgen:     hop: rise %.0f, blocked at %.0f%% of the way across at jump height\n",
                       rise, across.fraction * 100.0f);
            }
            return false;
        }

        const float landing[3] = { to[0], to[1], to[2] + 4.0f };
        const TraceHit down = TraceFull(over, landing, &bounds, MASK_DEADSOLID);
        const float landZ = over[2] + (landing[2] - over[2]) * down.fraction;
        if (down.isStartSolid || landZ - landing[2] > 4.0f)
        {
            if (probeVerbose)
            {
                Report("navgen:     hop: rise %.0f, the box stops at %.1f, %.1f above the top\n",
                       rise, landZ, landZ - to[2]);
            }
            return false;
        }

        if (probeVerbose)
        {
            Report("navgen:     hop: rise %.0f, up, across and down all clear\n", rise);
        }
        return true;
    }

    bool CanHop(const float* from, const float* to)
    {
        const float rise = to[2] - from[2];
        if (rise <= NavMove::stepUpMax || rise > NavMove::hopRiseMax)
        {
            if (probeVerbose)
            {
                Report("navgen:     hop: rise %.0f outside %.0f..%.0f\n", rise, NavMove::stepUpMax, NavMove::hopRiseMax);
            }
            return false;
        }
        return HopArcClear(from, to, rise);
    }

    bool CanHopOver(const float* from, const float* to)
    {
        const float rise = to[2] - from[2];
        if (std::fabs(rise) > NavMove::stepUpMax)
        {
            if (probeVerbose)
            {
                Report("navgen:     hop over: rise %.0f, not level within %.0f\n", rise, NavMove::stepUpMax);
            }
            return false;
        }
        return HopArcClear(from, to, rise);
    }


    struct OpeningScan
    {
        static constexpr int   steps   = 12;
        static constexpr float step    = 4.0f;
        static constexpr float through = 48.0f;
    };

    bool FindOpening(const float* from, const float* to, float outNear[3], float outFar[3])
    {
        const float dx = to[0] - from[0];
        const float dy = to[1] - from[1];
        const float run = std::sqrt(dx * dx + dy * dy);
        if (run < 1.0f)
        {
            return false;
        }
        const Bounds bounds = { { 0.0f, 0.0f, Hull::standHalfHeight }, { Hull::halfWidth, Hull::halfWidth, Hull::standHalfHeight } };
        const float liftZ = from[2] + NavMove::groundLift + NavMove::stepUpMax;
        const float start[3] = { from[0], from[1], liftZ };
        const float end[3] = { to[0], to[1], liftZ };
        const TraceHit wall = TraceFull(start, end, &bounds, MASK_DEADSOLID);
        if (wall.isStartSolid || wall.fraction >= 1.0f)
        {
            if (probeVerbose)
            {
                const char* why = "no wall on the way";
                if (wall.isStartSolid)
                {
                    why = "starts inside solid";
                }
                Report("navgen:     door: %s\n", why);
            }
            return false;
        }
        float normalX = wall.normal[0];
        float normalY = wall.normal[1];
        const float normalLength = std::sqrt(normalX * normalX + normalY * normalY);
        if (normalLength < 0.5f)
        {
            normalX = -dx / run;
            normalY = -dy / run;
        }
        else
        {
            normalX /= normalLength;
            normalY /= normalLength;
        }
        const float tangentX = -normalY;
        const float tangentY = normalX;
        const float contactX = start[0] + (end[0] - start[0]) * wall.fraction;
        const float contactY = start[1] + (end[1] - start[1]) * wall.fraction;
        bool isOpen[OpeningScan::steps * 2 + 1] = {};
        for (int k = -OpeningScan::steps; k <= OpeningScan::steps; ++k)
        {
            const float slide = static_cast<float>(k) * OpeningScan::step;
            const float sample[3] = { contactX + tangentX * slide, contactY + tangentY * slide, liftZ };
            const float through[3] = { sample[0] - normalX * OpeningScan::through, sample[1] - normalY * OpeningScan::through, liftZ };
            const TraceHit pass = TraceFull(sample, through, &bounds, MASK_DEADSOLID);
            isOpen[k + OpeningScan::steps] = !pass.isStartSolid && pass.fraction >= 1.0f;
        }
        int first = -1;
        for (int distance = 0; distance <= OpeningScan::steps && first < 0; ++distance)
        {
            if (isOpen[OpeningScan::steps + distance])
            {
                first = OpeningScan::steps + distance;
            }
            else if (isOpen[OpeningScan::steps - distance])
            {
                first = OpeningScan::steps - distance;
            }
        }
        if (first < 0)
        {
            if (probeVerbose)
            {
                Report("navgen:     door: wall at %.0f%% facing %.2f %.2f, no opening within %.0f either side\n",
                       wall.fraction * 100.0f, normalX, normalY, OpeningScan::steps * OpeningScan::step);
            }
            return false;
        }
        int low = first;
        int high = first;
        while (low > 0 && isOpen[low - 1])
        {
            --low;
        }
        while (high < OpeningScan::steps * 2 && isOpen[high + 1])
        {
            ++high;
        }
        const float centre = (static_cast<float>(low + high) * 0.5f - static_cast<float>(OpeningScan::steps)) * OpeningScan::step;
        outNear[0] = contactX + tangentX * centre;
        outNear[1] = contactY + tangentY * centre;
        outNear[2] = from[2];
        outFar[0] = outNear[0] - normalX * OpeningScan::through;
        outFar[1] = outNear[1] - normalY * OpeningScan::through;
        outFar[2] = from[2];
        if (probeVerbose)
        {
            Report("navgen:     door: wall at %.0f%% facing %.2f %.2f, opening %.0f..%.0f along it, through at %.0f %.0f -> %.0f %.0f\n",
                   wall.fraction * 100.0f, normalX, normalY,
                   (low - OpeningScan::steps) * OpeningScan::step, (high - OpeningScan::steps) * OpeningScan::step,
                   outNear[0], outNear[1], outFar[0], outFar[1]);
        }
        return true;
    }

    bool FindDoorPath(const float* from, const float* to, bool allowDrop, DoorPath* out)
    {
        *out = {};
        float nearPoint[3];
        float farPoint[3];
        if (!FindOpening(from, to, nearPoint, farPoint))
        {
            return false;
        }
        out->nearGround = SnapToGround(nearPoint[0], nearPoint[1], from[2], 80.0f);
        out->farGround = SnapToGround(farPoint[0], farPoint[1], from[2], 80.0f);
        if (!out->nearGround.isValid || !out->farGround.isValid)
        {
            if (probeVerbose)
            {
                const char* side = "in front of";
                if (out->nearGround.isValid)
                {
                    side = "beyond";
                }
                Report("navgen:     door: no floor %s the opening\n", side);
            }
            return false;
        }
        out->nearAt[0] = nearPoint[0];
        out->nearAt[1] = nearPoint[1];
        out->nearAt[2] = out->nearGround.z;
        out->farAt[0] = farPoint[0];
        out->farAt[1] = farPoint[1];
        out->farAt[2] = out->farGround.z;
        if (IsInHurtVolume(out->nearAt) || IsInHurtVolume(out->farAt))
        {
            if (probeVerbose)
            {
                Report("navgen:     door: the opening is in a hurt volume\n");
            }
            return false;
        }
        if (probeVerbose)
        {
            Report("navgen:     door: to the opening, through it, then on to the target:\n");
        }
        if (!CanWalk(from, out->nearAt) || !CanWalk(out->nearAt, out->farAt))
        {
            return false;
        }
        if (!CanWalk(out->farAt, to))
        {
            if (!allowDrop || !CanDrop(out->farAt, to))
            {
                return false;
            }
            out->isFarDrop = true;
        }
        if (probeVerbose)
        {
            Report("navgen:     door: and back:\n");
        }
        out->canReturn = !out->isFarDrop && CanWalk(to, out->farAt) && CanWalk(out->farAt, out->nearAt)
            && CanWalk(out->nearAt, from);
        return true;
    }


    static const char* MantleFlagName(int surfaceFlags)
    {
        if (surfaceFlags & SURF_MANTLE)
        {
            return "mantle";
        }
        return "none";
    }

    static void MantleRefuse(MantleGeometry* geometry, const char* refusal)
    {
        geometry->refusal = refusal;
        if (probeVerbose)
        {
            Report("navgen:     mantle: refused: %s\n", refusal);
        }
    }

    static constexpr float mantleBodySweep = 96.0f;

    struct EngineMantle
    {
        bool isValid;
        bool isOver;
        bool needsLift;
        float reach;
    };


    struct EngineMantleProbe
    {
        static constexpr float range        = 48.0f;
        static constexpr float probeRise    = 6.0f;
        static constexpr float maxAngleDeg  = 45.0f;
        static constexpr float standOff     = 32.0f;
        static constexpr float hullReach    = 64.0f;
        static constexpr float heights[2]   = { 44.0f, 56.0f };
        static constexpr float topSlack     = 6.0f;
        static constexpr float farProbe     = 72.5f;
        static constexpr float nearProbe    = 48.5f;
        static constexpr float overRise     = 18.0f;
        static constexpr float on44[2]      = { 32.5f, 45.0f };
        static constexpr float on56[2]      = { 32.5156f, 56.6364f };
        static constexpr float overShort[2] = { 81.684f, 0.0f };
        static constexpr float overLong[2]  = { 93.0673f, 0.0f };
    };

    enum MantleEntityFlag : int
    {
        mantleEntityOn = 1,
        mantleEntityOverLong = 2,
        mantleEntityOverShort = 4,
    };

    static int MantleFlagsOfEntity(const TraceHit& gate)
    {
        if (gate.hitType != TRACE_HITTYPE_ENTITY || gate.hitId >= ENTITYNUM_WORLD)
        {
            return 0;
        }
        return *reinterpret_cast<const int*>(reinterpret_cast<const char*>(&g_entities[gate.hitId]) + 0x64);
    }

    static EngineMantle EngineMantleAt(const float* origin, float dirX, float dirY)
    {
        EngineMantle mantle = {};
        const Bounds point = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };

        const float range = EngineMantleProbe::range + 1.0f;
        const float gateStart[3] = { origin[0], origin[1], origin[2] + EngineMantleProbe::probeRise };
        const float gateEnd[3] = { gateStart[0] + dirX * range, gateStart[1] + dirY * range, gateStart[2] };
        const TraceHit gate = TraceFull(gateStart, gateEnd, &point, CONTENTS_MANTLE);
        if (gate.fraction >= 1.0f || (gate.surfaceFlags & SURF_MANTLE) == 0)
        {
            return mantle;
        }
        float facing = -(dirX * gate.normal[0] + dirY * gate.normal[1]);
        if (facing > 1.0f)
        {
            facing = 1.0f;
        }
        if (facing < -1.0f || std::acos(facing) * 57.2957763671875f > EngineMantleProbe::maxAngleDeg)
        {
            return mantle;
        }

        const float faceX = gateStart[0] + dirX * range * gate.fraction;
        const float faceY = gateStart[1] + dirY * range * gate.fraction;
        const float standX = faceX - dirX * EngineMantleProbe::standOff;
        const float standY = faceY - dirY * EngineMantleProbe::standOff;

        const Bounds hull = { { 0.0f, 0.0f, 22.0f }, { Hull::halfWidth, Hull::halfWidth, 17.0f } };
        float height = 0.0f;
        for (const float candidate : EngineMantleProbe::heights)
        {
            const float start[3] = { standX, standY, origin[2] + candidate };
            const float end[3] = { standX + dirX * EngineMantleProbe::hullReach, standY + dirY * EngineMantleProbe::hullReach, start[2] };
            const TraceHit sweep = TraceFull(start, end, &hull, static_cast<int>(MASK_DEADSOLID) | static_cast<int>(CONTENTS_MANTLE));
            if (!sweep.isStartSolid && sweep.fraction >= 1.0f)
            {
                height = candidate;
                break;
            }
        }
        if (height == 0.0f)
        {
            return mantle;
        }

        const float topStart[3] = { faceX + dirX * 0.5f, faceY + dirY * 0.5f, origin[2] + height + EngineMantleProbe::topSlack };
        const float topEnd[3] = { topStart[0], topStart[1], origin[2] + height - EngineMantleProbe::topSlack };
        TraceHit top = TraceFull(topStart, topEnd, &point, MASK_DEADSOLID);
        if (top.isStartSolid || top.fraction >= 1.0f)
        {
            top = TraceFull(topStart, topEnd, &point, CONTENTS_MANTLE);
            if (top.isStartSolid || top.fraction >= 1.0f)
            {
                return mantle;
            }
        }
        const float baseZ = topStart[2] + (topEnd[2] - topStart[2]) * top.fraction - height;

        bool isShort = false;
        bool isLong = false;
        const int entityFlags = MantleFlagsOfEntity(gate);
        if ((entityFlags & mantleEntityOn) == 0)
        {
            if (entityFlags & mantleEntityOverLong)
            {
                isLong = true;
            }
            else if (entityFlags & mantleEntityOverShort)
            {
                isShort = true;
            }
            else
            {
                const auto isClearBeyond = [&](float along)
                {
                    const float x = standX + dirX * along;
                    const float y = standY + dirY * along;
                    const float start[3] = { x, y, baseZ + height + EngineMantleProbe::topSlack };
                    const float end[3] = { x, y, baseZ + EngineMantleProbe::overRise };
                    const TraceHit hit = TraceFull(start, end, &point, MASK_DEADSOLID);
                    return !hit.isStartSolid && hit.fraction >= 1.0f;
                };
                if (isClearBeyond(EngineMantleProbe::farProbe))
                {
                    isShort = isClearBeyond(EngineMantleProbe::nearProbe);
                    isLong = !isShort;
                }
            }
        }

        const float* move = EngineMantleProbe::on44;
        if (height == EngineMantleProbe::heights[1])
        {
            move = EngineMantleProbe::on56;
        }
        else if (isShort)
        {
            move = EngineMantleProbe::overShort;
        }
        else if (isLong)
        {
            move = EngineMantleProbe::overLong;
        }

        const Bounds landingHull = { { 0.0f, 0.0f, 29.0f }, { Hull::halfWidth, Hull::halfWidth, 21.0f } };
        const float landing[3] = { standX + dirX * move[0], standY + dirY * move[0], baseZ + move[1] };
        if (TraceFull(landing, landing, &landingHull, MASK_DEADSOLID).isStartSolid)
        {
            return mantle;
        }

        mantle.isValid = true;
        mantle.isOver = move == EngineMantleProbe::overShort || move == EngineMantleProbe::overLong;
        mantle.reach = move[0] - EngineMantleProbe::standOff;
        return mantle;
    }

    static EngineMantle EngineMantles(const float* from, float dirX, float dirY)
    {
        const float reach = mantleBodySweep;
        const Bounds bodyBounds = { { 0.0f, 0.0f, (Hull::standHalfHeight * 2.0f + NavMove::stepUpMax) * 0.5f }, { Hull::halfWidth, Hull::halfWidth, (Hull::standHalfHeight * 2.0f - NavMove::stepUpMax) * 0.5f } };
        const float bodyStart[3] = { from[0], from[1], from[2] + NavMove::groundLift };
        const float bodyEnd[3] = { from[0] + dirX * reach, from[1] + dirY * reach, from[2] + NavMove::groundLift };
        const TraceHit body = TraceFull(bodyStart, bodyEnd, &bodyBounds, MASK_DEADSOLID);
        float along = reach * body.fraction;
        if (body.isStartSolid)
        {
            along = 0.0f;
        }
        const float stopX = from[0] + dirX * along;
        const float stopY = from[1] + dirY * along;
        float floorZ = from[2];
        float floorNormalZ = 0.0f;
        if (!GroundRay(stopX, stopY, from[2] + NavMove::stepUpMax + 1.0f, NavMove::stepUpMax * 3.0f, &floorZ, &floorNormalZ))
        {
            floorZ = from[2];
        }

        static const float lifts[5] = { 0.0f, 10.0f, 20.0f, 30.0f, NavMove::jumpHeight };
        for (const float lift : lifts)
        {
            const float origin[3] = { stopX, stopY, floorZ + lift };
            EngineMantle mantle = EngineMantleAt(origin, dirX, dirY);
            if (mantle.isValid)
            {
                mantle.needsLift = lift > 0.0f;
                return mantle;
            }
        }
        return {};
    }


    MantleGeometry ProbeMantle(const float* from, float dirX, float dirY)
    {
        MantleGeometry geometry = {};
        geometry.refusal = "";

        const float gateReach = 96.0f;
        const Bounds gateBounds = { { 0.0f, 0.0f, 0.0f }, { 0.1f, 0.1f, Hull::standHalfHeight } };
        const float gateStart[3] = { from[0] - dirX * MantleLink::checkBehind, from[1] - dirY * MantleLink::checkBehind,
                                     from[2] + Hull::standHalfHeight };
        const float gateEnd[3] = { from[0] + dirX * gateReach, from[1] + dirY * gateReach,
                                   from[2] + Hull::standHalfHeight };
        const TraceHit gate = TraceFull(gateStart, gateEnd, &gateBounds, CONTENTS_MANTLE);
        geometry.hasFace = gate.fraction < 1.0f && !gate.isStartSolid;
        if (!geometry.hasFace)
        {
            geometry.refusal = "no face";
            return geometry;
        }
        geometry.faceDistance = gate.fraction * (gateReach + MantleLink::checkBehind) - MantleLink::checkBehind;
        if (geometry.faceDistance < 4.0f)
        {
            geometry.hasFace = false;
            geometry.refusal = "face too close";
            return geometry;
        }
        geometry.isFlagged = (gate.surfaceFlags & SURF_MANTLE) != 0;
        ++statMantleFaces;

        static const float normalHeights[3] = { 30.0f, 50.0f, 20.0f };
        bool hasSolidFace = false;
        for (const float height : normalHeights)
        {
            const float start[3] = { from[0], from[1], from[2] + height };
            const float end[3] = { from[0] + dirX * gateReach, from[1] + dirY * gateReach, from[2] + height };
            const TraceHit face = TraceFull(start, end, &rayBounds, MASK_DEADSOLID);
            if (face.fraction < 1.0f && !face.isStartSolid)
            {
                geometry.faceNormalZ = face.normalZ;
                hasSolidFace = true;
                break;
            }
        }
        if (probeVerbose)
        {
            Report("navgen:     mantle: face at %.0f normal %.2f flags %s\n",
                   geometry.faceDistance, geometry.faceNormalZ, MantleFlagName(gate.surfaceFlags));
        }
        if (!geometry.isFlagged)
        {
            ++statMantleUnflagged;
            MantleRefuse(&geometry, "no mantle flag");
            return geometry;
        }
        if (!hasSolidFace)
        {
            MantleRefuse(&geometry, "no solid face behind the mantle tag");
            return geometry;
        }
        if (geometry.faceNormalZ >= NavMove::faceNormalMax)
        {
            ++statMantleSlopes;
            MantleRefuse(&geometry, "a walkable slope, not a face");
            return geometry;
        }

        const float approachEnd = geometry.faceDistance - Hull::halfWidth - 1.0f;
        for (float along = MantleLink::approachStep; along < approachEnd; along += MantleLink::approachStep)
        {
            float approachZ = 0.0f;
            float approachNormalZ = 0.0f;
            const bool hasFloor = GroundRayBox(from[0] + dirX * along, from[1] + dirY * along, from[2] + NavMove::stepUpMax,
                                               NavMove::stepUpMax * 2.0f, MantleLink::approachHalfWidth, &approachZ, &approachNormalZ);
            if (!hasFloor)
            {
                ++statMantleNoApproach;
                MantleRefuse(&geometry, "no floor up to the face");
                return geometry;
            }
        }

        static const float ledgeDepths[3] = { 22.0f, 45.0f, 70.0f };
        const char* refusal = "no ledge in the mantle band";
        bool isWalledCounted = false;
        bool hasNearerLedge = false;
        float nearerLedgeZ = 0.0f;
        for (const float depth : ledgeDepths)
        {
            const float px = from[0] + dirX * (geometry.faceDistance + depth);
            const float py = from[1] + dirY * (geometry.faceDistance + depth);
            float ledgeZ = 0.0f;
            float ledgeNormalZ = 0.0f;
            bool hasLedge = GroundRay(px, py, from[2] + 76.0f, 70.0f, &ledgeZ, &ledgeNormalZ);
            if (!hasLedge)
            {
                hasLedge = GroundRay(px, py, from[2] + 76.0f + NavMove::jumpHeight, NavMove::jumpHeight, &ledgeZ, &ledgeNormalZ);
            }
            if (!hasLedge)
            {
                continue;
            }
            if (hasNearerLedge && std::fabs(ledgeZ - nearerLedgeZ) > NavMove::stepUpMax)
            {
                refusal = "a nearer ledge is where the engine lands";
                break;
            }
            if (!hasNearerLedge)
            {
                hasNearerLedge = true;
                nearerLedgeZ = ledgeZ;
            }

            const float rise = ledgeZ - from[2];
            const bool needsJump = rise > MantleLink::upMax;
            if (probeVerbose)
            {
                const char* jumpNote = "";
                if (needsJump)
                {
                    jumpNote = " (a jump first)";
                }
                Report("navgen:     mantle: ledge at depth %.0f rise %.0f normal %.2f%s\n", depth, rise, ledgeNormalZ, jumpNote);
            }
            if (rise <= NavMove::stepUpMax || rise > MantleLink::jumpReliableMax)
            {
                refusal = "ledge rise outside the mantle band";
                continue;
            }
            if (ledgeNormalZ < NavMove::walkableNormal)
            {
                refusal = "ledge too steep";
                continue;
            }

            static const float ledgeTiers[2] = { 49.0f, 61.0f };
            const float standBack = geometry.faceDistance - Hull::halfWidth - 1.0f;
            const float standX = from[0] + dirX * standBack;
            const float standY = from[1] + dirY * standBack;
            const Bounds clearBounds = { { 0.0f, 0.0f, 15.0f }, { 15.0f, 15.0f, 15.0f } };
            float originLift = 0.0f;
            if (needsJump)
            {
                originLift = NavMove::jumpHeight;
            }
            bool hasOpening = false;
            for (const float tier : ledgeTiers)
            {
                if (tier <= rise - originLift)
                {
                    continue;
                }
                const float clearStart[3] = { standX, standY, from[2] + originLift + tier };
                const float clearEnd[3] = { standX + dirX * 16.0f, standY + dirY * 16.0f, from[2] + originLift + tier };
                if (ClearThroughGlass(clearStart, clearEnd, &clearBounds))
                {
                    hasOpening = true;
                    break;
                }
            }
            if (!hasOpening)
            {
                refusal = "no opening above the ledge";
                continue;
            }

            GroundHit ground = SnapToGround(px, py, ledgeZ - 10.0f, 20.0f);
            if (!ground.isValid)
            {
                ground = GroundFitNoGlass(px, py, ledgeZ);
            }
            if (!ground.isValid || std::fabs(ground.z - ledgeZ) > 12.0f)
            {
                refusal = "no room for the body on the ledge";
                continue;
            }

            if (depth > ledgeDepths[0])
            {
                float walkHalfHeight = Hull::standHalfHeight;
                if (ground.needsCrouch)
                {
                    walkHalfHeight = Hull::crouchHalfHeight;
                }
                const Bounds walkBounds = { { 0.0f, 0.0f, walkHalfHeight }, { Hull::halfWidth, Hull::halfWidth, walkHalfHeight } };
                const float nearDepth = geometry.faceDistance + ledgeDepths[0];
                const float walkStart[3] = { from[0] + dirX * nearDepth, from[1] + dirY * nearDepth, ledgeZ + NavMove::stepUpMax };
                const float walkEnd[3] = { px, py, ledgeZ + NavMove::stepUpMax };
                if (!ClearThroughGlass(walkStart, walkEnd, &walkBounds))
                {
                    if (!isWalledCounted)
                    {
                        ++statMantleWalled;
                        isWalledCounted = true;
                    }
                    refusal = "a wall between the face and the ledge";
                    continue;
                }
            }

            geometry.ledgeDepth = depth;
            geometry.ledgeZ = ledgeZ;
            geometry.ledgeNormalZ = ledgeNormalZ;
            geometry.needsCrouch = ground.needsCrouch;
            geometry.needsJump = needsJump;
            geometry.landing[0] = px;
            geometry.landing[1] = py;
            geometry.landing[2] = ground.z;
            geometry.hasFooting = HasSolidFooting(px, py, ground.z);
            const EngineMantle engine = EngineMantles(from, dirX, dirY);
            if (!engine.isValid)
            {
                ++statMantleEngineRefused;
                MantleRefuse(&geometry, "the engine will not mantle it from where the body stops");
                return geometry;
            }
            geometry.isOver = engine.isOver;
            geometry.needsJump = needsJump || engine.needsLift;
            if (!geometry.isOver)
            {
                geometry.isValid = true;
                if (probeVerbose)
                {
                    Report("navgen:     mantle: lands at %.0f %.0f %.1f%s, footing %s\n", px, py, ground.z,
                           ground.needsCrouch ? " (crouch)" : "", geometry.hasFooting ? "ok" : "none");
                }
                return geometry;
            }

            const float farX = from[0] + dirX * (geometry.faceDistance + engine.reach);
            const float farY = from[1] + dirY * (geometry.faceDistance + engine.reach);
            const Bounds overBounds = { { 0.0f, 0.0f, Hull::crouchHalfHeight }, { 7.5f, 7.5f, Hull::crouchHalfHeight } };
            const float overStart[3] = { px, py, ledgeZ + 1.0f };
            const float overEnd[3] = { farX, farY, ledgeZ + 1.0f };
            const TraceHit over = TraceFull(overStart, overEnd, &overBounds, MASK_DEADSOLID);
            if (over.isStartSolid || over.fraction < 1.0f)
            {
                MantleRefuse(&geometry, "over: the obstacle is too thick to vault");
                return geometry;
            }

            float floorZ = 0.0f;
            float floorNormalZ = 0.0f;
            if (!GroundRay(farX, farY, ledgeZ + 1.0f, DropLink::max + 1.0f, &floorZ, &floorNormalZ)
                || ledgeZ - floorZ < MantleLink::overDrop || floorNormalZ < NavMove::walkableNormal)
            {
                MantleRefuse(&geometry, "over: no walkable floor beyond the obstacle");
                return geometry;
            }

            const GroundHit farGround = SnapToGround(farX, farY, floorZ - 40.0f, 20.0f);
            if (!farGround.isValid)
            {
                MantleRefuse(&geometry, "over: no room for the body beyond the obstacle");
                return geometry;
            }

            geometry.isValid = true;
            geometry.needsCrouch = farGround.needsCrouch;
            geometry.landing[0] = farX;
            geometry.landing[1] = farY;
            geometry.landing[2] = farGround.z;
            geometry.hasFooting = HasSolidFooting(farX, farY, farGround.z);
            if (probeVerbose)
            {
                Report("navgen:     mantle: over the obstacle, lands at %.0f %.0f %.1f (%.0f below the top), footing %s\n",
                       farX, farY, farGround.z, ledgeZ - farGround.z, geometry.hasFooting ? "ok" : "none");
            }
            return geometry;
        }

        MantleRefuse(&geometry, refusal);
        return geometry;
    }


    static bool EngineMountsLadder(float planeX, float planeY, float normalX, float normalY, float floorZ,
                                   float* outLift, float* outShift)
    {
        static const float lifts[2] = { 0.0f, NavMove::jumpHeight };
        static const float shifts[3] = { 0.0f, 9.0f, -9.0f };
        const Bounds point = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
        for (const float lift : lifts)
        {
            for (const float shift : shifts)
            {
                const float x = planeX - normalY * shift;
                const float y = planeY + normalX * shift;
                const float z = floorZ + lift + EngineMantleProbe::probeRise;
                const float start[3] = { x + normalX * LadderLink::standOff, y + normalY * LadderLink::standOff, z };
                const float end[3] = { x - normalX * LadderLink::standOff, y - normalY * LadderLink::standOff, z };
                const TraceHit face = TraceFull(start, end, &point, CONTENTS_MANTLE);
                if (face.fraction < 1.0f && !face.isStartSolid && (face.surfaceFlags & SURF_LADDER) != 0)
                {
                    *outLift = lift;
                    *outShift = shift;
                    return true;
                }
            }
        }
        return false;
    }

    bool FindLadder(const float* from, float dirX, float dirY, LadderHit* out)
    {
        *out = {};

        const Bounds feetBounds = { { 0.0f, 0.0f, 0.0f }, { 9.0f, 9.0f, 4.0f } };

        static const float grabLifts[2] = { 0.0f, NavMove::jumpHeight };
        const Bounds grabBounds = { { 0.0f, 0.0f, LadderLink::grabMid }, { 9.0f, 9.0f, LadderLink::grabHalf } };
        TraceHit grab = {};
        float grabHeight = 0.0f;
        bool hasGrab = false;
        for (const float lift : grabLifts)
        {
            const float start[3] = { from[0], from[1], from[2] + lift };
            const float end[3] = { from[0] + dirX * LadderLink::probeReach, from[1] + dirY * LadderLink::probeReach,
                                   from[2] + lift };
            grab = TraceFull(start, end, &grabBounds, MASK_DEADSOLID);
            if (grab.isStartSolid || grab.fraction >= 1.0f)
            {
                continue;
            }
            if ((grab.surfaceFlags & SURF_LADDER) == 0)
            {
                continue;
            }
            hasGrab = true;
            grabHeight = lift + LadderLink::grabMid;
            break;
        }
        if (!hasGrab)
        {
            return false;
        }
        ++statLadderFaces;
        out->needsJump = grabHeight > LadderLink::grabMid;

        float normalX = grab.normal[0];
        float normalY = grab.normal[1];
        const float normalLength = std::sqrt(normalX * normalX + normalY * normalY);
        if (normalLength < 0.5f)
        {
            return false;
        }
        normalX /= normalLength;
        normalY /= normalLength;
        const float boxReach = 9.0f * (std::fabs(normalX) + std::fabs(normalY));
        float planeX = from[0] + dirX * grab.fraction * LadderLink::probeReach - normalX * boxReach;
        float planeY = from[1] + dirY * grab.fraction * LadderLink::probeReach - normalY * boxReach;
        float mountLift = 0.0f;
        float mountShift = 0.0f;
        if (!EngineMountsLadder(planeX, planeY, normalX, normalY, from[2], &mountLift, &mountShift))
        {
            if (probeVerbose)
            {
                Report("navgen:     ladder: the engine would not mount it at %.0f %.0f\n", planeX, planeY);
            }
            return false;
        }
        out->needsJump = mountLift > 0.0f;
        planeX -= normalY * mountShift;
        planeY += normalX * mountShift;
        if (probeVerbose)
        {
            const char* jumpNote = "";
            if (out->needsJump)
            {
                jumpNote = " (a jump grabs it)";
            }
            Report("navgen:     ladder: rung at %.0f ahead, %.0f up, plane at %.0f %.0f facing %.2f %.2f%s\n",
                   grab.fraction * LadderLink::probeReach, grabHeight, planeX, planeY, normalX, normalY, jumpNote);
        }

        float lastHitZ = from[2] + grabHeight;
        float lastFraction = grab.fraction;
        for (int step = 1; step <= 16; ++step)
        {
            const float stepZ = from[2] + grabHeight + 40.0f * static_cast<float>(step);
            const float stepStart[3] = { from[0], from[1], stepZ };
            const float stepEnd[3] = { from[0] + dirX * LadderLink::probeReach, from[1] + dirY * LadderLink::probeReach, stepZ };
            const TraceHit rung = TraceFull(stepStart, stepEnd, &feetBounds, MASK_DEADSOLID);
            if (rung.isStartSolid || rung.fraction >= 1.0f || (rung.surfaceFlags & SURF_LADDER) == 0)
            {
                break;
            }
            lastHitZ = stepZ;
            lastFraction = rung.fraction;
        }

        const float topPlaneX = from[0] + dirX * lastFraction * LadderLink::probeReach - normalX * boxReach;
        const float topPlaneY = from[1] + dirY * lastFraction * LadderLink::probeReach - normalY * boxReach;
        float searchDepth = lastHitZ - (from[2] + 20.0f);
        if (searchDepth > LadderLink::topSearch)
        {
            searchDepth = LadderLink::topSearch;
        }
        if (searchDepth < 20.0f)
        {
            searchDepth = 20.0f;
        }
        static const float exitDepths[3] = { 20.0f, 40.0f, 60.0f };
        const Bounds bodyBounds = { { 0.0f, 0.0f, Hull::standHalfHeight }, { Hull::halfWidth, Hull::halfWidth, Hull::standHalfHeight } };
        const float climbX = topPlaneX + normalX * (Hull::halfWidth + LadderLink::climbGap);
        const float climbY = topPlaneY + normalY * (Hull::halfWidth + LadderLink::climbGap);
        bool isClimbRefused = false;
        for (const float depth : exitDepths)
        {
            const float topX = topPlaneX - normalX * depth;
            const float topY = topPlaneY - normalY * depth;
            const GroundHit top = SnapToGround(topX, topY, lastHitZ + 8.0f, searchDepth);
            if (!top.isValid || top.z - from[2] <= NavMove::stepUpMax)
            {
                continue;
            }

            const float climbStart[3] = { climbX, climbY, from[2] + NavMove::stepUpMax };
            const float climbEnd[3] = { climbX, climbY, top.z + LadderLink::crestLift };
            const TraceHit climb = TraceFull(climbStart, climbEnd, &bodyBounds, MASK_DEADSOLID);
            const float stepOffStart[3] = { climbX, climbY, top.z + LadderLink::crestLift };
            const float stepOffEnd[3] = { topX, topY, top.z + LadderLink::crestLift };
            const TraceHit stepOff = TraceFull(stepOffStart, stepOffEnd, &bodyBounds, MASK_DEADSOLID);
            if (climb.isStartSolid || climb.fraction < 1.0f || stepOff.isStartSolid || stepOff.fraction < 1.0f)
            {
                if (probeVerbose)
                {
                    Report("navgen:     ladder: the body cannot climb to %.1f and step off %.0f past the plane (climb %.2f, step off %.2f)\n",
                           top.z, depth, climb.fraction, stepOff.fraction);
                }
                isClimbRefused = true;
                continue;
            }

            out->isValid = true;
            out->bottom[0] = planeX + normalX * LadderLink::standOff;
            out->bottom[1] = planeY + normalY * LadderLink::standOff;
            out->bottom[2] = from[2];
            out->top[0] = topX;
            out->top[1] = topY;
            out->top[2] = top.z;
            out->normal[0] = normalX;
            out->normal[1] = normalY;
            if (probeVerbose)
            {
                Report("navgen:     ladder: top at %.0f %.0f %.1f, %.0f up, %.0f past the plane\n",
                       topX, topY, top.z, top.z - from[2], depth);
            }
            return true;
        }

        if (isClimbRefused)
        {
            ++statLadderBlocked;
            return false;
        }
        ++statLadderNoTop;
        if (probeVerbose)
        {
            Report("navgen:     ladder: last rung at %.1f, no floor to step off onto past the plane\n", lastHitZ);
        }
        return false;
    }


    bool CanDrop(const float* from, const float* to)
    {
        return CanDropUpTo(from, to, DropLink::max);
    }

    bool CanDropDeep(const float* from, const float* to)
    {
        return CanDropUpTo(from, to, DropLink::deepMax);
    }


    bool MantleFaceAhead(const float* start, const float* end, float* outNormalZ)
    {
        const Bounds bounds = { { 0.0f, 0.0f, 37.0f }, { 0.1f, 0.1f, 34.0f } };
        const TraceHit solid = TraceFull(start, end, &bounds, MASK_DEADSOLID);
        if (outNormalZ)
        {
            *outNormalZ = solid.normalZ;
        }
        if (solid.fraction >= 1.0f || solid.normalZ >= NavMove::faceNormalMax)
        {
            return false;
        }

        const TraceHit gate = TraceFull(start, end, &bounds, CONTENTS_MANTLE);
        return gate.fraction < 1.0f && !gate.isStartSolid && (gate.surfaceFlags & SURF_MANTLE) != 0;
    }
}
