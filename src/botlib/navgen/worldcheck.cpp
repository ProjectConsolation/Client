#include "botlib/navgen/internal.h"
#include <cmath>
#include <vector>

namespace qos::bots::navgen
{
    struct WorldCheck
    {
        static constexpr float margin     = 256.0f;
        static constexpr float rayUnits   = 1024.0f;
        static constexpr float slackUnits = 0.5f;
        static constexpr float grazingDot = 0.2f;
        static constexpr int   shown      = 12;
    };

    struct ReaderHit
    {
        float fraction;
        int brush;
        int material;
        float normal[3];
        bool isStartSolid;
    };

    static unsigned int checkSeed = 1;

    static float CheckRandom()
    {
        checkSeed = checkSeed * 1664525u + 1013904223u;
        return static_cast<float>(checkSeed >> 8) / 16777216.0f;
    }

    static void MarkModelBrushes(int node, std::vector<bool>& isModelBrush, int depth)
    {
        const clipMap_t& clip = (*cm);
        if (node < 0 || node >= static_cast<int>(clip.leafbrushNodesCount) || depth > 64)
        {
            return;
        }
        const cLeafBrushNode_t& entry = clip.leafbrushNodes[node];
        if (entry.leafBrushCount > 0)
        {
            for (int i = 0; i < entry.leafBrushCount; ++i)
            {
                if (entry.data.leaf.brushes[i] < isModelBrush.size())
                {
                    isModelBrush[entry.data.leaf.brushes[i]] = true;
                }
            }
            return;
        }
        if (entry.leafBrushCount < 0)
        {
            MarkModelBrushes(node + 1, isModelBrush, depth + 1);
        }
        for (const unsigned short offset : entry.data.children.childOffset)
        {
            if (offset != 0)
            {
                MarkModelBrushes(node + offset, isModelBrush, depth + 1);
            }
        }
    }

    static void TestBrush(int index, const float* start, const float* delta, ReaderHit* best)
    {
        const cbrush_t& brush = cm->brushes[index];
        float enter = -1.0f;
        float leave = 1.0f;
        int material = 0;
        float normal[3] = { 0.0f, 0.0f, 0.0f };
        bool isOutside = false;

        const auto clipPlane = [&](const float* planeNormal, float dist, int planeMaterial)
        {
            const float from = start[0] * planeNormal[0] + start[1] * planeNormal[1] + start[2] * planeNormal[2] - dist;
            const float step = delta[0] * planeNormal[0] + delta[1] * planeNormal[1] + delta[2] * planeNormal[2];
            if (from > 0.0f)
            {
                isOutside = true;
                if (step >= 0.0f)
                {
                    return false;
                }
                const float at = from / -step;
                if (at > enter)
                {
                    enter = at;
                    material = planeMaterial;
                    normal[0] = planeNormal[0];
                    normal[1] = planeNormal[1];
                    normal[2] = planeNormal[2];
                }
            }
            else if (step > 0.0f)
            {
                const float at = -from / step;
                if (at < leave)
                {
                    leave = at;
                }
            }
            return enter < leave;
        };

        for (int axis = 0; axis < 3; ++axis)
        {
            float low[3] = { 0.0f, 0.0f, 0.0f };
            float high[3] = { 0.0f, 0.0f, 0.0f };
            low[axis] = -1.0f;
            high[axis] = 1.0f;
            if (!clipPlane(low, -brush.mins[axis], brush.axialMaterialNum[0][axis])
                || !clipPlane(high, brush.maxs[axis], brush.axialMaterialNum[1][axis]))
            {
                return;
            }
        }
        for (int side = 0; side < brush.numsides; ++side)
        {
            const cplane_s* plane = brush.sides[side].plane;
            if (!clipPlane(plane->normal, plane->dist, static_cast<int>(brush.sides[side].materialNum)))
            {
                return;
            }
        }
        if (!isOutside)
        {
            best->isStartSolid = true;
            return;
        }
        if (enter < best->fraction)
        {
            best->fraction = enter;
            best->brush = index;
            best->material = material;
            for (int axis = 0; axis < 3; ++axis)
            {
                best->normal[axis] = normal[axis];
            }
        }
    }

    void CheckWorldReader(int rays)
    {
        const clipMap_t& clip = (*cm);
        if (!clip.name || !clip.brushes || clip.numBrushes == 0 || waypoints::Count() == 0)
        {
            Report("navgen: worldcheck: needs a loaded map with a graph\n");
            return;
        }
        if (rays < 1)
        {
            rays = 1;
        }
        if (rays > 200000)
        {
            rays = 200000;
        }
        Report("navgen: worldcheck: %s, %d planes, %d static models, %d materials, %d sides, %d brushes, %d models\n",
               clip.name, clip.planeCount, static_cast<int>(clip.numStaticModels), static_cast<int>(clip.numMaterials),
               static_cast<int>(clip.numBrushSides), clip.numBrushes, static_cast<int>(clip.numSubModels));

        std::vector<bool> isModelBrush(clip.numBrushes, false);
        for (unsigned int model = 1; model < clip.numSubModels; ++model)
        {
            MarkModelBrushes(clip.cmodels[model].leaf.leafBrushNode, isModelBrush, 0);
        }
        int sideSum = 0;
        int badBrushes = 0;
        std::vector<int> tested;
        for (int i = 0; i < clip.numBrushes; ++i)
        {
            const cbrush_t& brush = clip.brushes[i];
            sideSum += brush.numsides;
            bool isBad = brush.numsides < 0 || (brush.numsides > 0 && !brush.sides);
            for (int axis = 0; axis < 3; ++axis)
            {
                isBad = isBad || !(brush.mins[axis] <= brush.maxs[axis]);
            }
            if (isBad)
            {
                ++badBrushes;
                continue;
            }
            if (!isModelBrush[i] && (brush.contents & MASK_DEADSOLID) != 0)
            {
                tested.push_back(i);
            }
        }
        Report("navgen: worldcheck: sides of all brushes %d (must equal the side count), %d malformed brush(es), %d tested\n",
               sideSum, badBrushes, static_cast<int>(tested.size()));

        float low[3];
        float high[3];
        for (int axis = 0; axis < 3; ++axis)
        {
            low[axis] = 1.0e30f;
            high[axis] = -1.0e30f;
            for (int node = 0; node < waypoints::Count(); ++node)
            {
                const float value = waypoints::Origin(node)[axis];
                low[axis] = value < low[axis] ? value : low[axis];
                high[axis] = value > high[axis] ? value : high[axis];
            }
            low[axis] -= WorldCheck::margin;
            high[axis] += WorldCheck::margin;
        }

        const Bounds point = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
        checkSeed = static_cast<unsigned int>(NowMs());
        int agreed = 0;
        int clear = 0;
        int engineFirst = 0;
        int solidAgreed = 0;
        int grazing = 0;
        int flagsWrong = 0;
        int missed = 0;
        for (int ray = 0; ray < rays; ++ray)
        {
            float start[3];
            float direction[3];
            float length = 0.0f;
            for (int axis = 0; axis < 3; ++axis)
            {
                start[axis] = low[axis] + (high[axis] - low[axis]) * CheckRandom();
                direction[axis] = CheckRandom() * 2.0f - 1.0f;
                length += direction[axis] * direction[axis];
            }
            length = std::sqrt(length);
            if (length < 0.1f)
            {
                continue;
            }
            float delta[3];
            float end[3];
            for (int axis = 0; axis < 3; ++axis)
            {
                delta[axis] = direction[axis] / length * WorldCheck::rayUnits;
                end[axis] = start[axis] + delta[axis];
            }

            ReaderHit reader = {};
            reader.fraction = 1.0f;
            reader.brush = -1;
            for (const int index : tested)
            {
                TestBrush(index, start, delta, &reader);
            }
            const TraceHit engine = TraceFull(start, end, &point, MASK_DEADSOLID);
            if (reader.isStartSolid || engine.isStartSolid)
            {
                if (reader.isStartSolid && !engine.isStartSolid)
                {
                    ReportCapped(missed++, WorldCheck::shown, "navgen:   start %.0f %.0f %.0f is solid only for the reader\n",
                                 start[0], start[1], start[2]);
                }
                else
                {
                    ++solidAgreed;
                }
                continue;
            }
            const float gap = (engine.fraction - reader.fraction) * WorldCheck::rayUnits;
            if (reader.brush < 0 && engine.fraction >= 1.0f)
            {
                ++clear;
                continue;
            }
            if (gap < -WorldCheck::slackUnits)
            {
                ++engineFirst;
                continue;
            }
            const float facing = (delta[0] * reader.normal[0] + delta[1] * reader.normal[1] + delta[2] * reader.normal[2])
                / WorldCheck::rayUnits;
            if (std::fabs(facing) < WorldCheck::grazingDot)
            {
                ++grazing;
                continue;
            }
            if (gap > WorldCheck::slackUnits)
            {
                ReportCapped(missed++, WorldCheck::shown,
                             "navgen:   brush %d (contents %08X) hit at %.3f by the reader, the engine says %.3f, from %.0f %.0f %.0f\n",
                             reader.brush, static_cast<unsigned int>(clip.brushes[reader.brush].contents),
                             reader.fraction, engine.fraction, start[0], start[1], start[2]);
                continue;
            }
            ++agreed;
            if (reader.material >= 0 && reader.material < static_cast<int>(clip.numMaterials)
                && clip.materials[reader.material].surfaceFlags != engine.surfaceFlags)
            {
                ++flagsWrong;
            }
        }
        Report("navgen: worldcheck: %d agree (%d of them with other surface flags), %d clear for both, %d solid starts, "
               "%d where the engine stops first (terrain, models, entities), %d grazing skipped, %d WRONG\n",
               agreed, flagsWrong, clear, solidAgreed, engineFirst, grazing, missed);
        Report("navgen: worldcheck: %s\n", missed * 1000 <= rays && sideSum == static_cast<int>(clip.numBrushSides)
               ? "PASSED" : "FAILED, do not trust the clip map layout");
    }
}
