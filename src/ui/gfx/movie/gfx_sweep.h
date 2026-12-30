#pragma once

#include <vector>

namespace gfx::movie
{
    struct MeshVertex
    {
        float x = 0.0f;
        float y = 0.0f;
    };

    struct SweepEdge
    {
        double x0, y0, x1, y1;
    };

    enum class FillRule
    {
        EvenOdd,
        NonZero,
    };

    bool SweepFill(const std::vector<SweepEdge> &edges, FillRule rule, std::vector<MeshVertex> &out);
}
