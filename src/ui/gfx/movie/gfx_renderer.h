#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "gfx_character.h"
#include "gfx_gradient.h"
#include "gfx_sweep.h"
#include "gfx_types.h"

namespace gfx::movie
{
    struct DrawFill
    {
        enum class Kind : uint8_t
        {
            Solid,
            Gradient,
            Image,
            Video,
        };
        Kind kind = Kind::Solid;
        Rgba color;

        std::shared_ptr<const GradientImage> gradient;

        Matrix fillMatrix;

        bool videoAlpha = false;

        const char *imageName = nullptr;
        int imageWidth = 0;
        int imageHeight = 0;
        bool imageRepeat = false;
        bool imageSmooth = true;
        Rect uvClamp = {0.0f, 0.0f, 1.0f, 1.0f};
    };

    struct DrawMesh
    {
        const MeshVertex *vertices = nullptr;
        size_t vertexCount = 0;

        const MeshVertex *fillCoords = nullptr;
    };

    struct TextDraw
    {
        const EditTextDef *def = nullptr;
        Rect bounds;
        std::string text;
        std::string fontName;
        float fontHeight = 0.0f;
        Rgba color;
        TextAlign align = TextAlign::Left;
        float leftMargin = 0.0f, rightMargin = 0.0f, indent = 0.0f, leading = 0.0f;
        bool multiline = false;
        bool wordWrap = false;
        bool border = false;
        bool password = false;
    };

    struct GlyphDraw
    {
        const FontDef *font = nullptr;
        int index = -1;
        const std::vector<MeshVertex> *mesh = nullptr;
        float x = 0.0f, y = 0.0f;
        float scale = 0.0f;
        bool clipped = false;
        float xMin = 0.0f, xMax = 0.0f;
        bool readable = false;
        Rgba color;
    };

    class Renderer
    {
    public:
        virtual ~Renderer() = default;

        virtual void BeginDisplay(Rgba background) = 0;
        virtual void EndDisplay() = 0;

        virtual void DrawTriangles(const DrawMesh &mesh, const DrawFill &fill, const Matrix &toTarget,
                                   const ColorTransform &cxform, BlendMode blend) = 0;

        virtual void BeginMask() = 0;
        virtual void EndMask() = 0;
        virtual void PopMask() = 0;

        // One pixel wide on the screen, however large the movie is.
        virtual void DrawLineStrip(const std::vector<MeshVertex> &points, Rgba color, const Matrix &toTarget,
                                   const ColorTransform &cxform, BlendMode blend) = 0;

        virtual bool DrawGlyph(const GlyphDraw &, const Matrix &, const ColorTransform &, BlendMode) { return false; }

        virtual void DrawText(const TextDraw &, const Matrix &, const ColorTransform &) {}

        virtual bool GetImageSize(const char *name, int *width, int *height) = 0;
    };
}
