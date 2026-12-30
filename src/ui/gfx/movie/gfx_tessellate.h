#pragma once

#include <cstdint>
#include <vector>

#include "gfx_character.h"
#include "gfx_sweep.h"

namespace gfx::movie
{
    struct MeshBatch
    {
        FillStyle fill;
        bool stroke = false;
        int styleIndex = -1;
        std::vector<MeshVertex> triangles;

        // Of a stroke: thin ones are drawn as lines, which depends on the size on the screen.
        float strokeWidth = 0.0f; // twips; 0 is always a thin line
        std::vector<std::vector<MeshVertex>> lines;
    };

    struct ShapeMesh
    {
        std::vector<MeshBatch> batches;
        Rect bounds = Rect::Empty();

        int openContours = 0;
        int failedBatches = 0;
        int missingStyles = 0;

        size_t TriangleCount() const
        {
            size_t n = 0;
            for (const MeshBatch &b : batches)
                n += b.triangles.size() / 3;
            return n;
        }
    };

    constexpr float DefaultTolerance = 2.0f;

    void TessellatePaths(const std::vector<FillStyle> &fills, const std::vector<LineStyle> &lines,
                         const std::vector<ShapePath> &paths, FillRule rule, float tolerance, ShapeMesh &out);

    void TessellateShape(const ShapeDef &shape, float tolerance, ShapeMesh &out);

    void TessellateMorphShape(const MorphShapeDef &morph, float ratio, float tolerance, ShapeMesh &out);

    void TessellateGlyph(const FontGlyph &glyph, float tolerance, std::vector<MeshVertex> &out);

    void InterpolateMorph(const MorphShapeDef &morph, float ratio, std::vector<FillStyle> &fills,
                          std::vector<LineStyle> &lines, std::vector<ShapePath> &paths);
}
