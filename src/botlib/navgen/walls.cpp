#include "botlib/navgen/internal.h"
#include "botlib/navgen/navgen.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace qos::bots::navgen
{
    struct WallCells
    {
        static constexpr float cellUnits       = 512.0f;
        static constexpr float maxHalfUnits    = 4096.0f;
        static constexpr int   maxCellsPerAxis = 256;
    };

    static constexpr int maxSlicePoints = 40;
    static constexpr float flatNormal = 0.0001f;

    struct Occluder
    {
        static constexpr float reachUnits = 400.0f;
        static constexpr float lineUnits  = 128.0f;
        static constexpr float aimOffset  = 12.0f;
    };

    static char wallMap[64] = "";
    static bool hasWalls = false;
    static float gridMin[2] = {};
    static int gridCells[2] = {};
    static std::vector<int> cellStarts;
    static std::vector<unsigned short> cellBrushes;
    static std::vector<int> brushStamps;
    static int stampCounter = 0;


    static const cbrush_t* BrushAt(int brush)
    {
        return &cm->brushes[brush];
    }


    static Bounds BoundsAt(int brush)
    {
        const cbrush_t* brushData = BrushAt(brush);
        Bounds bounds;
        for (int axis = 0; axis < 3; ++axis)
        {
            bounds.midPoint[axis] = (brushData->mins[axis] + brushData->maxs[axis]) * 0.5f;
            bounds.halfSize[axis] = (brushData->maxs[axis] - brushData->mins[axis]) * 0.5f;
        }
        return bounds;
    }


    static bool IsWallBrush(int brush)
    {
        if ((BrushAt(brush)->contents & CONTENTS_SOLID) == 0)
        {
            return false;
        }
        const Bounds bounds = BoundsAt(brush);
        return bounds.halfSize[0] <= WallCells::maxHalfUnits && bounds.halfSize[1] <= WallCells::maxHalfUnits;
    }


    static bool IsClipMapFor(const char* mapName)
    {
        const char* clipName = cm->name;
        if (!clipName)
        {
            return false;
        }
        char expected[96];
        _snprintf_s(expected, sizeof(expected), _TRUNCATE, "maps/mp/%s.d3dbsp", mapName);
        return _stricmp(clipName, expected) == 0;
    }


    static void CellOf(float x, float y, int* outX, int* outY)
    {
        int cellX = static_cast<int>((x - gridMin[0]) / WallCells::cellUnits);
        int cellY = static_cast<int>((y - gridMin[1]) / WallCells::cellUnits);
        if (cellX < 0)
        {
            cellX = 0;
        }
        if (cellY < 0)
        {
            cellY = 0;
        }
        if (cellX >= gridCells[0])
        {
            cellX = gridCells[0] - 1;
        }
        if (cellY >= gridCells[1])
        {
            cellY = gridCells[1] - 1;
        }
        *outX = cellX;
        *outY = cellY;
    }


    static bool BuildWallGrid()
    {
        const int count = cm->numBrushes;
        const bool hasArrays = cm->brushes != nullptr;
        if (count == 0 || !hasArrays)
        {
            return false;
        }

        float low[2] = { 1.0e30f, 1.0e30f };
        float high[2] = { -1.0e30f, -1.0e30f };
        int wallCount = 0;
        for (int brush = 0; brush < count; ++brush)
        {
            if (!IsWallBrush(brush))
            {
                continue;
            }
            const Bounds bounds = BoundsAt(brush);
            for (int axis = 0; axis < 2; ++axis)
            {
                const float minimum = bounds.midPoint[axis] - bounds.halfSize[axis];
                const float maximum = bounds.midPoint[axis] + bounds.halfSize[axis];
                if (minimum < low[axis])
                {
                    low[axis] = minimum;
                }
                if (maximum > high[axis])
                {
                    high[axis] = maximum;
                }
            }
            ++wallCount;
        }
        if (wallCount == 0)
        {
            return false;
        }

        gridMin[0] = low[0];
        gridMin[1] = low[1];
        for (int axis = 0; axis < 2; ++axis)
        {
            int cells = static_cast<int>((high[axis] - low[axis]) / WallCells::cellUnits) + 1;
            if (cells > WallCells::maxCellsPerAxis)
            {
                cells = WallCells::maxCellsPerAxis;
            }
            gridCells[axis] = cells;
        }

        const int cellTotal = gridCells[0] * gridCells[1];
        std::vector<int> cellCounts(cellTotal, 0);
        for (int pass = 0; pass < 2; ++pass)
        {
            if (pass == 1)
            {
                cellStarts.assign(cellTotal + 1, 0);
                for (int cell = 0; cell < cellTotal; ++cell)
                {
                    cellStarts[cell + 1] = cellStarts[cell] + cellCounts[cell];
                    cellCounts[cell] = 0;
                }
                cellBrushes.assign(cellStarts[cellTotal], 0);
            }
            for (int brush = 0; brush < count; ++brush)
            {
                if (!IsWallBrush(brush))
                {
                    continue;
                }
                const Bounds bounds = BoundsAt(brush);
                int fromX = 0;
                int fromY = 0;
                int toX = 0;
                int toY = 0;
                CellOf(bounds.midPoint[0] - bounds.halfSize[0], bounds.midPoint[1] - bounds.halfSize[1], &fromX, &fromY);
                CellOf(bounds.midPoint[0] + bounds.halfSize[0], bounds.midPoint[1] + bounds.halfSize[1], &toX, &toY);
                for (int cellY = fromY; cellY <= toY; ++cellY)
                {
                    for (int cellX = fromX; cellX <= toX; ++cellX)
                    {
                        const int cell = cellY * gridCells[0] + cellX;
                        if (pass == 1)
                        {
                            cellBrushes[cellStarts[cell] + cellCounts[cell]] = static_cast<unsigned short>(brush);
                        }
                        ++cellCounts[cell];
                    }
                }
            }
        }
        brushStamps.assign(count, 0);
        stampCounter = 0;
        Report("navgen: walls from %d solid brushes of %d, %d x %d cells\n", wallCount, count, gridCells[0], gridCells[1]);
        return true;
    }


    void RefreshWalls(const char* mapName)
    {
        if (!mapName || !*mapName)
        {
            return;
        }
        if (std::strcmp(mapName, wallMap) != 0)
        {
            hasWalls = false;
            cellStarts.clear();
            cellBrushes.clear();
            brushStamps.clear();
        }
        if (hasWalls || !IsClipMapFor(mapName))
        {
            return;
        }
        _snprintf_s(wallMap, sizeof(wallMap), _TRUNCATE, "%s", mapName);
        hasWalls = BuildWallGrid();
    }


    bool HasWallGeometry()
    {
        return hasWalls;
    }


    static int SliceBrush(int brush, float z, float (*outPoints)[2])
    {
        const Bounds bounds = BoundsAt(brush);
        if (z < bounds.midPoint[2] - bounds.halfSize[2] || z > bounds.midPoint[2] + bounds.halfSize[2])
        {
            return 0;
        }
        float points[maxSlicePoints][2] = {
            { bounds.midPoint[0] - bounds.halfSize[0], bounds.midPoint[1] - bounds.halfSize[1] },
            { bounds.midPoint[0] + bounds.halfSize[0], bounds.midPoint[1] - bounds.halfSize[1] },
            { bounds.midPoint[0] + bounds.halfSize[0], bounds.midPoint[1] + bounds.halfSize[1] },
            { bounds.midPoint[0] - bounds.halfSize[0], bounds.midPoint[1] + bounds.halfSize[1] },
        };
        int count = 4;

        const cbrush_t* brushData = BrushAt(brush);
        const int sideCount = brushData->numsides;
        const cbrushside_t* sides = brushData->sides;
        for (int side = 0; side < sideCount && sides; ++side)
        {
            const cplane_s* plane = sides[side].plane;
            if (!plane)
            {
                continue;
            }
            const float a = plane->normal[0];
            const float b = plane->normal[1];
            const float c = plane->dist - plane->normal[2] * z;
            if (std::fabs(a) < flatNormal && std::fabs(b) < flatNormal)
            {
                if (c < 0.0f)
                {
                    return 0;
                }
                continue;
            }
            float clipped[maxSlicePoints][2];
            int clippedCount = 0;
            for (int i = 0; i < count && clippedCount < maxSlicePoints - 1; ++i)
            {
                const float* current = points[i];
                const float* next = points[(i + 1) % count];
                const float currentSide = a * current[0] + b * current[1] - c;
                const float nextSide = a * next[0] + b * next[1] - c;
                if (currentSide <= 0.0f)
                {
                    clipped[clippedCount][0] = current[0];
                    clipped[clippedCount][1] = current[1];
                    ++clippedCount;
                }
                if ((currentSide <= 0.0f) != (nextSide <= 0.0f))
                {
                    const float share = currentSide / (currentSide - nextSide);
                    clipped[clippedCount][0] = current[0] + share * (next[0] - current[0]);
                    clipped[clippedCount][1] = current[1] + share * (next[1] - current[1]);
                    ++clippedCount;
                }
            }
            if (clippedCount < 3)
            {
                return 0;
            }
            for (int i = 0; i < clippedCount; ++i)
            {
                points[i][0] = clipped[i][0];
                points[i][1] = clipped[i][1];
            }
            count = clippedCount;
        }
        for (int i = 0; i < count; ++i)
        {
            outPoints[i][0] = points[i][0];
            outPoints[i][1] = points[i][1];
        }
        return count;
    }


    template <typename Visit>
    static void ForEachWallSlice(const float* around, float radius, float z, Visit visit)
    {
        if (!hasWalls)
        {
            return;
        }
        ++stampCounter;
        int fromX = 0;
        int fromY = 0;
        int toX = 0;
        int toY = 0;
        CellOf(around[0] - radius, around[1] - radius, &fromX, &fromY);
        CellOf(around[0] + radius, around[1] + radius, &toX, &toY);
        float points[maxSlicePoints][2];
        for (int cellY = fromY; cellY <= toY; ++cellY)
        {
            for (int cellX = fromX; cellX <= toX; ++cellX)
            {
                const int cell = cellY * gridCells[0] + cellX;
                for (int k = cellStarts[cell]; k < cellStarts[cell + 1]; ++k)
                {
                    const int brush = cellBrushes[k];
                    if (brushStamps[brush] == stampCounter)
                    {
                        continue;
                    }
                    brushStamps[brush] = stampCounter;
                    const Bounds bounds = BoundsAt(brush);
                    if (std::fabs(bounds.midPoint[0] - around[0]) > bounds.halfSize[0] + radius
                        || std::fabs(bounds.midPoint[1] - around[1]) > bounds.halfSize[1] + radius)
                    {
                        continue;
                    }
                    const int count = SliceBrush(brush, z, points);
                    if (count >= 3)
                    {
                        visit(points, count);
                    }
                }
            }
        }
    }


    int SliceWallsNear(const float* around, float radius, float z, WallEdge* out, int maxEdges)
    {
        int edgeCount = 0;
        ForEachWallSlice(around, radius, z, [&](const float (*points)[2], int count)
        {
            for (int i = 0; i < count && edgeCount < maxEdges; ++i)
            {
                const float* from = points[i];
                const float* to = points[(i + 1) % count];
                out[edgeCount].from[0] = from[0];
                out[edgeCount].from[1] = from[1];
                out[edgeCount].to[0] = to[0];
                out[edgeCount].to[1] = to[1];
                ++edgeCount;
            }
        });
        return edgeCount;
    }


    bool TryFindOccludingEdge(const float* from, const float* to, float* outPoint)
    {
        const float lineX = to[0] - from[0];
        const float lineY = to[1] - from[1];
        const float lengthSq = lineX * lineX + lineY * lineY;
        if (!hasWalls || lengthSq < 1.0f)
        {
            return false;
        }
        const float length = std::sqrt(lengthSq);
        float reach = length;
        if (reach > Occluder::reachUnits)
        {
            reach = Occluder::reachUnits;
        }

        bool isFound = false;
        float bestOffset = Occluder::lineUnits;
        float best[2] = {};
        float bestCentre[2] = {};
        ForEachWallSlice(from, reach, from[2], [&](const float (*points)[2], int count)
        {
            float centre[2] = { 0.0f, 0.0f };
            for (int i = 0; i < count; ++i)
            {
                centre[0] += points[i][0];
                centre[1] += points[i][1];
            }
            centre[0] /= static_cast<float>(count);
            centre[1] /= static_cast<float>(count);
            for (int i = 0; i < count; ++i)
            {
                const float offsetX = points[i][0] - from[0];
                const float offsetY = points[i][1] - from[1];
                const float along = (offsetX * lineX + offsetY * lineY) / lengthSq;
                if (along <= 0.05f || along >= 0.95f || along * length > reach)
                {
                    continue;
                }
                const float side = std::fabs(offsetX * lineY - offsetY * lineX) / length;
                if (side < bestOffset)
                {
                    bestOffset = side;
                    best[0] = points[i][0];
                    best[1] = points[i][1];
                    bestCentre[0] = centre[0];
                    bestCentre[1] = centre[1];
                    isFound = true;
                }
            }
        });
        if (!isFound)
        {
            return false;
        }
        float outwardX = best[0] - bestCentre[0];
        float outwardY = best[1] - bestCentre[1];
        const float outwardLength = std::sqrt(outwardX * outwardX + outwardY * outwardY);
        if (outwardLength > 0.001f)
        {
            outwardX /= outwardLength;
            outwardY /= outwardLength;
        }
        outPoint[0] = best[0] + outwardX * Occluder::aimOffset;
        outPoint[1] = best[1] + outwardY * Occluder::aimOffset;
        outPoint[2] = from[2];
        return true;
    }
}
