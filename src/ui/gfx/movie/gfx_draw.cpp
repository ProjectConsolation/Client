#include <algorithm>
#include <cmath>

#include "gfx_display.h"
#include "gfx_renderer.h"

namespace gfx::movie
{

    struct Scale9
    {
        Matrix clipWorld;
        Rect bounds;
        Rect grid;
        float scaleX = 1.0f;
        float scaleY = 1.0f;
    };

    struct DrawState
    {
        Renderer &renderer;
        Movie &movie;
        Matrix view;
        bool maskMode = false;
        const Scale9 *scale9 = nullptr;
        const std::string *rendererString = nullptr;
        std::vector<MeshVertex> textVertices;
    };

    struct Vertex9
    {
        float x, y;
        float u, v;
    };

    static void SplitPolygon(const std::vector<Vertex9> &poly, bool alongX, float at, std::vector<Vertex9> &lo,
                      std::vector<Vertex9> &hi)
    {
        lo.clear();
        hi.clear();
        const size_t n = poly.size();
        for (size_t i = 0; i < n; i++)
        {
            const Vertex9 &a = poly[i];
            const Vertex9 &b = poly[(i + 1) % n];
            const float va = alongX ? a.x : a.y;
            const float vb = alongX ? b.x : b.y;
            if (va <= at)
                lo.push_back(a);
            if (va >= at)
                hi.push_back(a);
            if ((va < at && vb > at) || (va > at && vb < at))
            {
                const float t = (at - va) / (vb - va);
                const Vertex9 m{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.u + (b.u - a.u) * t,
                                a.v + (b.v - a.v) * t};
                lo.push_back(m);
                hi.push_back(m);
            }
        }
    }

    static float Remap9(float v, float b0, float g0, float g1, float b1, float scale)
    {
        if (scale <= 0.0f || b1 <= b0)
            return v;
        float left = (g0 - b0) / scale;
        float right = (b1 - g1) / scale;
        const float total = b1 - b0;
        if (left + right > total && left + right > 0.0f)
        {

            const float k = total / (left + right);
            left *= k;
            right *= k;
        }
        const float l0 = b0 + left;
        const float r0 = b1 - right;
        if (v <= g0)
            return g0 > b0 ? b0 + (v - b0) * (left / (g0 - b0)) : l0;
        if (v >= g1)
            return b1 > g1 ? b1 - (b1 - v) * (right / (b1 - g1)) : r0;
        return g1 > g0 ? l0 + (v - g0) * ((r0 - l0) / (g1 - g0)) : l0;
    }

    static void BuildScale9Mesh(const std::vector<MeshVertex> &tris, const Matrix &toClip, const Scale9 &s9,
                         std::vector<MeshVertex> &positions, std::vector<MeshVertex> &fillCoords)
    {
        positions.clear();
        fillCoords.clear();
        std::vector<Vertex9> a, b;
        const float cuts[4] = {s9.grid.xMin, s9.grid.xMax, s9.grid.yMin, s9.grid.yMax};
        for (size_t t = 0; t + 2 < tris.size(); t += 3)
        {
            std::vector<std::vector<Vertex9>> polys(1);
            for (int k = 0; k < 3; k++)
            {
                const MeshVertex &v = tris[t + k];
                const Point p = toClip.Apply({v.x, v.y});
                polys[0].push_back({p.x, p.y, v.x, v.y});
            }
            for (int c = 0; c < 4; c++)
            {
                std::vector<std::vector<Vertex9>> next;
                for (const auto &pp : polys)
                {
                    SplitPolygon(pp, c < 2, cuts[c], a, b);
                    if (a.size() >= 3)
                        next.push_back(a);
                    if (b.size() >= 3)
                        next.push_back(b);
                }
                polys.swap(next);
            }
            for (const auto &pp : polys)
            {
                for (size_t i = 1; i + 1 < pp.size(); i++)
                {
                    for (const Vertex9 *v : {&pp[0], &pp[i], &pp[i + 1]})
                    {
                        positions.push_back(
                            {Remap9(v->x, s9.bounds.xMin, s9.grid.xMin, s9.grid.xMax, s9.bounds.xMax, s9.scaleX),
                             Remap9(v->y, s9.bounds.yMin, s9.grid.yMin, s9.grid.yMax, s9.bounds.yMax, s9.scaleY)});
                        fillCoords.push_back({v->u, v->v});
                    }
                }
            }
        }
    }

    static bool BuildDrawFill(DrawState &st, const FillStyle &f, DrawFill &out)
    {
        switch (f.type)
        {
        case FillType::Solid:
            out.kind = DrawFill::Kind::Solid;
            out.color = f.color;
            return true;
        case FillType::LinearGradient:
        case FillType::RadialGradient:
        case FillType::FocalGradient:
            out.kind = DrawFill::Kind::Gradient;
            out.gradient = GetGradientImage(f.type, f.gradient);
            out.fillMatrix = GradientToImage(f.type, *out.gradient) * f.matrix.Inverse();
            return true;
        case FillType::RepeatingBitmap:
        case FillType::ClippedBitmap:
        case FillType::RepeatingBitmapHard:
        case FillType::ClippedBitmapHard:
        {
            const CharacterDef *c = f.bitmap;
            const ExternalImageDef *image = nullptr;
            float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            if (c && c->type == CharacterType::ExternalImage)
            {
                image = static_cast<const ExternalImageDef *>(c);
                x2 = image->targetWidth;
                y2 = image->targetHeight;
            }
            else if (c && c->type == CharacterType::SubImage)
            {
                const auto *sub = static_cast<const SubImageDef *>(c);
                image = sub->atlas;
                x1 = sub->x1;
                y1 = sub->y1;
                x2 = sub->x2;
                y2 = sub->y2;
            }
            if (!image)
            {

                return false;
            }
            int width = image->targetWidth, height = image->targetHeight;
            if (!width || !height)
            {
                if (!st.renderer.GetImageSize(image->fileName.c_str(), &width, &height) || !width || !height)
                {
                    st.movie.WarnOnce("imgsize:" + image->fileName, "no size for image %s",
                                      image->fileName.c_str());
                    return false;
                }
                if (c->type == CharacterType::ExternalImage)
                {
                    x2 = float(width);
                    y2 = float(height);
                }
            }
            out.kind = DrawFill::Kind::Image;
            out.imageName = image->fileName.c_str();
            out.imageWidth = width;
            out.imageHeight = height;
            out.imageRepeat = f.type == FillType::RepeatingBitmap || f.type == FillType::RepeatingBitmapHard;
            out.imageSmooth = f.type == FillType::RepeatingBitmap || f.type == FillType::ClippedBitmap;
            out.uvClamp = {x1 / width, y1 / height, x2 / width, y2 / height};

            out.fillMatrix = Matrix::Scale(1.0f / width, 1.0f / height) * Matrix::Translation(x1, y1) *
                             f.matrix.Inverse();
            return true;
        }
        }
        return false;
    }

    static void WarnUnfinished(DrawState &st, const DisplayObject &obj)
    {
        if (obj.cacheAsBitmap)
            st.movie.WarnOnce("cacheasbitmap", "cacheAsBitmap ignored (drawn as vectors; same picture)");
    }

    static void DrawMeshBatches(DrawState &st, const ShapeMesh &mesh, const Matrix &world, const Matrix *toScale9,
                         const ColorTransform &cx, BlendMode blend, bool nonScalingStrokes = false)
    {
        std::vector<MeshVertex> positions, fillCoords;
        // A stroke that is at most this wide on the screen is a line of one pixel: GFxRenderConfig + 0x20.
        constexpr float ThinStroke = 1.2f;
        const float scaleX = world.ScaleX(), scaleY = world.ScaleY();
        const float strokeScale = std::sqrt((scaleX * scaleX + scaleY * scaleY) * 0.5f);
        for (const MeshBatch &batch : mesh.batches)
        {
            if (batch.stroke && (nonScalingStrokes || batch.strokeWidth * strokeScale <= ThinStroke))
            {
                for (const auto &line : batch.lines)
                    st.renderer.DrawLineStrip(line, batch.fill.color, world, cx, blend); // jb_mp_s: 0x100E46A0
                continue;
            }
            DrawFill fill;
            if (!BuildDrawFill(st, batch.fill, fill))
                continue;
            DrawMesh dm;
            if (st.scale9 && toScale9)
            {
                BuildScale9Mesh(batch.triangles, *toScale9, *st.scale9, positions, fillCoords);
                dm.vertices = positions.data();
                dm.vertexCount = positions.size();
                dm.fillCoords = fillCoords.data();
                st.renderer.DrawTriangles(dm, fill, st.scale9->clipWorld, cx, blend);
            }
            else
            {
                dm.vertices = batch.triangles.data();
                dm.vertexCount = batch.triangles.size();
                st.renderer.DrawTriangles(dm, fill, world, cx, blend);
            }
        }
    }

    static void DrawNode(DrawState &st, DisplayObject &obj, const Matrix &parentWorld, const Matrix *parentToScale9,
                  const ColorTransform &parentCx, BlendMode parentBlend);

    // jb_mp_s: 0x100DBB70
    static void DrawChildren(DrawState &st, MovieClip &clip, const Matrix &world, const Matrix *toScale9,
                      const ColorTransform &cx, BlendMode blend)
    {
        // The DLL counts the masks but remembers only the last one's depth: each child behind that depth takes one mask
        // away, whichever it was.
        int masks = 0;
        int maskDepth = 0;

        const auto children = clip.Children();
        for (const auto &child : children)
        {
            if (!child->visible || child->maskUsers > 0 || child->topmost)
                continue;
            if (masks && child->depth > maskDepth)
            {
                st.renderer.PopMask();
                masks--;
            }
            if (child->clipDepth > 0 && !st.maskMode)
            {
                st.renderer.BeginMask();
                st.maskMode = true;
                DrawNode(st, *child, world, toScale9, cx, blend);
                st.maskMode = false;
                st.renderer.EndMask();
                masks++;
                maskDepth = child->clipDepth;
                continue;
            }
            DrawNode(st, *child, world, toScale9, cx, blend);
        }
        for (; masks; masks--)
            st.renderer.PopMask();
    }

    static void DrawSolidRect(DrawState &st, const Rect &r, const Rgba &color, const Matrix &world, const ColorTransform &cx,
                              BlendMode blend)
    {
        const MeshVertex quad[6] = {{r.xMin, r.yMin}, {r.xMax, r.yMin}, {r.xMax, r.yMax},
                                    {r.xMin, r.yMin}, {r.xMax, r.yMax}, {r.xMin, r.yMax}};
        DrawMesh dm;
        dm.vertices = quad;
        dm.vertexCount = 6;
        DrawFill fill;
        fill.color = color;
        st.renderer.DrawTriangles(dm, fill, world, cx, blend);
    }

    static void AddClippedTriangle(const MeshVertex (&triangle)[3], float xMin, float xMax, std::vector<MeshVertex> &out)
    {
        MeshVertex polygon[5], clipped[5];
        size_t count = 3;
        std::copy(triangle, triangle + 3, polygon);
        for (const float side : {xMin, xMax})
        {
            const auto inside = [&](const MeshVertex &v) { return side == xMin ? v.x >= side : v.x <= side; };
            size_t kept = 0;
            for (size_t i = 0; i < count; i++)
            {
                const MeshVertex &a = polygon[i], &b = polygon[(i + 1) % count];
                if (inside(a))
                    clipped[kept++] = a;
                if (inside(a) != inside(b))
                    clipped[kept++] = {side, a.y + (b.y - a.y) * (side - a.x) / (b.x - a.x)};
            }
            count = kept;
            std::copy(clipped, clipped + count, polygon);
        }
        for (size_t i = 2; i < count; i++)
        {
            out.push_back(polygon[0]);
            out.push_back(polygon[i - 1]);
            out.push_back(polygon[i]);
        }
    }

    // The glyphs of the lines that are shown, where they are drawn.
    // jb_mp_s: 0x1002CA40. A readable text starts each line on a whole pixel.
    static std::vector<PlacedGlyph> ShownGlyphs(EditTextObject &text, const TextLayout &layout, const Matrix &world)
    {
        const float scrollY = text.ScrollY();
        const uint32_t topLine = text.scrollLine, bottomLine = text.BottomLine();
        std::vector<Point> moved(layout.lineBoxes.size());
        const Matrix fromPixels = world.Inverse();
        for (size_t l = topLine; l < moved.size() && l <= bottomLine; l++)
        {
            const TextLine &line = layout.lineBoxes[l];
            const Point start{line.left - text.scrollX, line.baseline - scrollY};
            Point at = start;
            if (text.readable)
            {
                const Point pixel = world.Apply(start);
                at = fromPixels.Apply({std::floor(pixel.x + 0.5f), std::floor(pixel.y + 0.5f)});
            }
            moved[l] = {at.x - line.left, at.y - line.baseline};
        }
        std::vector<PlacedGlyph> shown;
        for (const PlacedGlyph &g : layout.glyphs)
        {
            if (g.line < topLine || g.line > bottomLine)
                continue;
            shown.push_back(g);
            shown.back().x += moved[g.line].x;
            shown.back().y += moved[g.line].y;
        }
        return shown;
    }

    // A glyph that the font does not have is an empty box.
    static void DrawMissingGlyph(DrawState &st, const PlacedGlyph &g, const Rgba &color, const Matrix &world,
                                 const ColorTransform &cx, BlendMode blend)
    {
        constexpr float Box[5][2] = {{32, 32}, {480, 32}, {480, -656}, {32, -656}, {32, 32}}; // 0x104D2834
        const float scale = g.scale * TwipsPerPixel;
        std::vector<MeshVertex> line;
        for (const auto &corner : Box)
            line.push_back({g.x + corner[0] * scale, g.y + corner[1] * scale});
        st.renderer.DrawLineStrip(line, color, world, cx, blend);
    }

    // Glyphs that are pictures: one batch for each colour and texture.
    template <typename ColorOf>
    static void DrawTextureGlyphs(DrawState &st, EditTextObject &text, const std::vector<PlacedGlyph> &glyphs, const ColorOf &colorOf,
                                  const std::vector<Rgba> &colors, const Matrix &world, const ColorTransform &cx,
                                  BlendMode blend)
    {
        std::vector<const FontTexture *> textures;
        const auto textureOf = [](const PlacedGlyph &g) -> const FontTexture * {
            if (g.index < 0)
                return nullptr;
            const FontGlyph &glyph = g.font->glyphs[size_t(g.index)];
            return glyph.texture >= 0 ? &g.font->textures[size_t(glyph.texture)] : nullptr;
        };
        for (const PlacedGlyph &g : glyphs)
            if (const FontTexture *t = textureOf(g); t && std::find(textures.begin(), textures.end(), t) == textures.end())
                textures.push_back(t);
        const Rect view = text.TextRect();
        std::vector<MeshVertex> positions, coords;
        for (const FontTexture *texture : textures)
        {
            for (const Rgba &color : colors)
            {
                positions.clear();
                coords.clear();
                for (const PlacedGlyph &g : glyphs)
                {
                    if (textureOf(g) != texture || !(colorOf(g) == color))
                        continue;
                    const FontGlyph &glyph = g.font->glyphs[size_t(g.index)];
                    // From the texture's pixels to twips: the glyphs were drawn at glyphSize pixels per em.
                    const float unit = g.scale * FontEmUnits / std::max(1.0f, texture->glyphSize);
                    const float perU = float(texture->width) * unit, perV = float(texture->height) * unit;
                    Rect uv = glyph.uv;
                    Rect box{g.x + (uv.xMin - glyph.uvOrigin.x) * perU, g.y + (uv.yMin - glyph.uvOrigin.y) * perV,
                             g.x + (uv.xMax - glyph.uvOrigin.x) * perU, g.y + (uv.yMax - glyph.uvOrigin.y) * perV};
                    if (!text.showAllLines && perU > 0.0f)
                    {
                        if (box.xMin < view.xMin)
                        {
                            uv.xMin += (view.xMin - box.xMin) / perU;
                            box.xMin = view.xMin;
                        }
                        if (box.xMax > view.xMax)
                        {
                            uv.xMax -= (box.xMax - view.xMax) / perU;
                            box.xMax = view.xMax;
                        }
                    }
                    if (box.IsEmpty())
                        continue;
                    const auto quad = [](const Rect &r, std::vector<MeshVertex> &out) {
                        out.insert(out.end(), {{r.xMin, r.yMin}, {r.xMax, r.yMin}, {r.xMax, r.yMax},
                                               {r.xMin, r.yMin}, {r.xMax, r.yMax}, {r.xMin, r.yMax}});
                    };
                    quad(box, positions);
                    quad(uv, coords);
                }
                if (positions.empty())
                    continue;
                DrawMesh mesh;
                mesh.vertices = positions.data();
                mesh.vertexCount = positions.size();
                mesh.fillCoords = coords.data();
                DrawFill fill;
                fill.kind = DrawFill::Kind::Image;
                fill.imageName = texture->fileName.c_str();
                fill.imageWidth = texture->width;
                fill.imageHeight = texture->height;
                // Only the texture's alpha counts; the colour is the text's.
                ColorTransform tint;
                tint.mult[0] = tint.mult[1] = tint.mult[2] = 0.0f;
                tint.mult[3] = color.a / 255.0f;
                tint.add[0] = color.r;
                tint.add[1] = color.g;
                tint.add[2] = color.b;
                st.renderer.DrawTriangles(mesh, fill, world, cx * tint, blend);
            }
        }
    }

    static void DrawText(DrawState &st, EditTextObject &text, const Matrix &world, const ColorTransform &cx, BlendMode blend)
    {
        if (st.maskMode)
        {
            st.movie.WarnOnce("textmask", "an edit text used as a mask is not drawn into the mask");
            return;
        }
        const EditTextDef &def = text.Def();

        if (text.background)
            DrawSolidRect(st, def.bounds, text.backgroundColor, world, cx, blend);
        if (def.border)
        {
            const Rect &b = def.bounds;
            constexpr float w = TwipsPerPixel;
            for (const Rect &side : {Rect{b.xMin, b.yMin, b.xMax, b.yMin + w}, Rect{b.xMin, b.yMax - w, b.xMax, b.yMax},
                                     Rect{b.xMin, b.yMin, b.xMin + w, b.yMax}, Rect{b.xMax - w, b.yMin, b.xMax, b.yMax}})
                DrawSolidRect(st, side, text.borderColor, world, cx, blend);
        }
        if (st.movie.fonts)
        {

            const TextLayout &layout = text.Layout();
            std::vector<MeshVertex> &verts = st.textVertices;
            const Rect view = text.TextRect();
            const float scrollY = text.ScrollY();
            const uint32_t topLine = text.scrollLine, bottomLine = text.BottomLine();
            auto sameColor = [](const Rgba &a, const Rgba &b) {
                return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
            };

            const uint32_t selBegin = std::min(text.selectionBegin, text.selectionEnd);
            const uint32_t selEnd = text.composition.empty() ? std::max(text.selectionBegin, text.selectionEnd) : selBegin;
            constexpr Rgba selected{255, 255, 255, 255};
            for (uint32_t i = selBegin; i < selEnd && i < layout.cells.size();)
            {
                const TextCell &first = layout.cells[i];
                float right = first.x + first.width;
                for (i++; i < selEnd && i < layout.cells.size() && layout.cells[i].line == first.line; i++)
                    right = layout.cells[i].x + layout.cells[i].width;
                if (first.line < topLine || first.line > bottomLine)
                    continue;
                const TextLine &line = layout.lineBoxes[first.line];
                const Rect box{std::max(first.x - text.scrollX, view.xMin), line.top - scrollY,
                               std::min(right - text.scrollX, view.xMax), line.bottom - scrollY};
                const Rgba color = text.selectionActive ? Rgba{0, 0, 0, 255} : Rgba{128, 128, 128, 255};
                if (!box.IsEmpty())
                    DrawSolidRect(st, box, color, world, cx, blend);
            }
            auto colorOf = [&](const PlacedGlyph &g) {
                return g.at >= selBegin && g.at < selEnd ? selected : g.hasColor ? g.color : text.textColor;
            };
            const std::vector<PlacedGlyph> glyphs = ShownGlyphs(text, layout, world);
            std::vector<Rgba> colors{text.textColor};
            for (const PlacedGlyph &g : glyphs)
            {
                const Rgba color = colorOf(g);
                if (std::none_of(colors.begin(), colors.end(), [&](const Rgba &c) { return sameColor(c, color); }))
                    colors.push_back(color);
            }

            const auto drawPass = [&](const Matrix &passWorld, const ColorTransform &passCx, const Rgba *overrideColor) {
                auto passColorOf = [&](const PlacedGlyph &g) {
                    return overrideColor ? *overrideColor : colorOf(g);
                };
                std::vector<Rgba> passColors;
                if (overrideColor)
                    passColors.push_back(*overrideColor);
                else
                    passColors = colors;
                DrawTextureGlyphs(st, text, glyphs, passColorOf, passColors, passWorld, passCx, blend);
                for (const Rgba &color : passColors)
                {
                    verts.clear();
                    for (const PlacedGlyph &g : glyphs)
                    {
                        if (!sameColor(passColorOf(g), color))
                            continue;
                        const float x = g.x, y = g.y;
                        if (!text.showAllLines && (x + g.advance <= view.xMin || x >= view.xMax))
                            continue;
                        if (g.index < 0)
                        {
                            DrawMissingGlyph(st, g, color, passWorld, passCx, blend);
                            continue;
                        }
                        if (g.font->glyphs[size_t(g.index)].texture >= 0)
                            continue; // DrawTextureGlyphs
                        const std::vector<MeshVertex> &mesh = st.movie.fonts->GlyphMesh(g.font, g.index);
                        const bool clipped = !text.showAllLines && (x < view.xMin || x + g.advance > view.xMax);
                        GlyphDraw glyph;
                        glyph.font = g.font;
                        glyph.index = g.index;
                        glyph.mesh = &mesh;
                        glyph.x = x;
                        glyph.y = y;
                        glyph.scale = g.scale;
                        glyph.clipped = clipped;
                        glyph.xMin = view.xMin;
                        glyph.xMax = view.xMax;
                        glyph.readable = text.readable;
                        glyph.color = color;
                        if (st.renderer.DrawGlyph(glyph, passWorld, passCx, blend))
                            continue;
                        if (clipped)
                        {
                            for (size_t v = 0; v + 2 < mesh.size(); v += 3)
                            {
                                MeshVertex triangle[3];
                                for (size_t k = 0; k < 3; k++)
                                    triangle[k] = {x + mesh[v + k].x * g.scale, y + mesh[v + k].y * g.scale};
                                AddClippedTriangle(triangle, view.xMin, view.xMax, verts);
                            }
                            continue;
                        }
                        for (const MeshVertex &v : mesh)
                            verts.push_back({x + v.x * g.scale, y + v.y * g.scale});
                    }
                    if (verts.empty())
                        continue;
                    DrawMesh mesh;
                    mesh.vertices = verts.data();
                    mesh.vertexCount = verts.size();
                    DrawFill fill;
                    fill.kind = DrawFill::Kind::Solid;
                    fill.color = color;
                    st.renderer.DrawTriangles(mesh, fill, passWorld, passCx, blend);
                }
            };
            bool knockout = false;
            for (const FilterData &f : text.filters)
            {
                if (f.type != FilterData::DropShadow && f.type != FilterData::Glow)
                    continue;
                if (f.knockout)
                    knockout = true;
                const float dx = f.type == FilterData::DropShadow ? std::cos(f.angle) * f.distance * TwipsPerPixel : 0.0f;
                const float dy = f.type == FilterData::DropShadow ? std::sin(f.angle) * f.distance * TwipsPerPixel : 0.0f;
                drawPass(Matrix::Translation(dx, dy) * world, cx, &f.color);
            }
            if (!knockout)
                drawPass(world, cx, nullptr);

            for (const PlacedImage &placed : layout.images)
            {
                if (placed.line < topLine || placed.line > bottomLine)
                    continue;
                int width = 0, height = 0;
                if (placed.image && placed.image->type == CharacterType::ExternalImage)
                {
                    width = static_cast<const ExternalImageDef *>(placed.image)->targetWidth;
                    height = static_cast<const ExternalImageDef *>(placed.image)->targetHeight;
                }
                if (width <= 0 || height <= 0)
                    continue;
                Rect box = placed.box;
                box.xMin -= text.scrollX;
                box.xMax -= text.scrollX;
                box.yMin -= scrollY;
                box.yMax -= scrollY;
                if (!text.showAllLines && (box.xMax <= view.xMin || box.xMin >= view.xMax))
                    continue;
                FillStyle style;
                style.type = FillType::ClippedBitmap;
                style.bitmapId = placed.image->id;
                style.bitmap = placed.image;
                style.matrix = Matrix::Translation(box.xMin, box.yMin) *
                               Matrix::Scale(box.Width() / float(width), box.Height() / float(height));
                DrawFill fill;
                if (!BuildDrawFill(st, style, fill))
                    continue;
                const MeshVertex quad[6] = {{box.xMin, box.yMin}, {box.xMax, box.yMin}, {box.xMax, box.yMax},
                                            {box.xMin, box.yMin}, {box.xMax, box.yMax}, {box.xMin, box.yMax}};
                DrawMesh mesh;
                mesh.vertices = quad;
                mesh.vertexCount = 6;
                st.renderer.DrawTriangles(mesh, fill, world, cx, blend);
            }

            for (const TextRun &run : text.runs)
            {
                if (!run.underline)
                    continue;
                for (uint32_t i = run.begin; i < run.end && i < layout.cells.size();)
                {
                    const TextCell &first = layout.cells[i];
                    float right = first.x + first.width;
                    for (i++; i < run.end && i < layout.cells.size() && layout.cells[i].line == first.line; i++)
                        right = layout.cells[i].x + layout.cells[i].width;
                    if (first.line < topLine || first.line > bottomLine)
                        continue;
                    const TextLine &line = layout.lineBoxes[first.line];
                    const float y = line.baseline + (line.bottom - line.baseline) * 0.5f - scrollY;
                    const Rect under{std::max(first.x - text.scrollX, view.xMin), y,
                                     std::min(right - text.scrollX, view.xMax), y + TwipsPerPixel};
                    if (!under.IsEmpty())
                        DrawSolidRect(st, under, run.hasColor ? run.color : text.textColor, world, cx, blend);
                }
            }

            if (!text.composition.empty())
            {
                const uint32_t end = text.caret + Utf16Length(text.composition);
                for (uint32_t i = text.caret; i < end && i < layout.cells.size(); i++)
                {
                    const TextCell &cell = layout.cells[i];
                    const float x = cell.x - text.scrollX, y = layout.lineBoxes[cell.line].bottom - scrollY;
                    const Rect under{std::max(x, view.xMin), y - TwipsPerPixel, std::min(x + cell.width, view.xMax), y};
                    if (!under.IsEmpty() && cell.line >= topLine && cell.line <= bottomLine)
                        DrawSolidRect(st, under, text.textColor, world, cx, blend);
                }
            }

            if (text.caretOn)
            {
                const uint32_t at = text.caret + (text.composition.empty() ? 0 : text.compositionCaret);
                Rect box = text.CaretRect(at);
                if (box.yMax > view.yMax && layout.cells[std::min(size_t(at), layout.cells.size() - 1)].line <= bottomLine)
                    box.yMax = view.yMax;
                if (box.xMin >= view.xMin && box.xMin <= view.xMax && box.yMin >= view.yMin && box.yMax <= view.yMax)
                    DrawSolidRect(st, box, text.textColor, world, cx, blend);
            }
            return;
        }
        TextDraw td;
        td.def = &def;
        td.bounds = def.bounds;
        td.text = def.password ? std::string(text.text.size(), '*') : text.text;
        if (def.hasFontClass)
            td.fontName = def.fontClass;
        else if (const FontDef *font = text.Source().Get<FontDef>(def.fontId, CharacterType::Font))
            td.fontName = font->name;
        td.fontHeight = def.fontHeight;
        td.color = text.textColor;
        td.align = def.align;
        td.leftMargin = def.leftMargin;
        td.rightMargin = def.rightMargin;
        td.indent = def.indent;
        td.leading = def.leading;
        td.multiline = def.multiline;
        td.wordWrap = def.wordWrap;
        td.border = def.border;
        td.password = def.password;
        st.renderer.DrawText(td, world, cx);
    }

    static void DrawMaskRect(DrawState &st, const Rect &r, const Matrix &world)
    {
        DrawSolidRect(st, r, {255, 255, 255, 255}, world, ColorTransform::Identity(), BlendMode::Normal);
    }

    static void DrawContent(DrawState &st, DisplayObject &obj, const Matrix &world, const Matrix *toS9,
                     const ColorTransform &cx, BlendMode blend)
    {
        if (obj.graphics && obj.kind != DisplayKind::MovieClip)
            DrawMeshBatches(st, *obj.graphics, world, toS9, cx, blend);
        switch (obj.kind)
        {
        case DisplayKind::Shape:
            if (obj.def)
            {
                const auto *shape = static_cast<const ShapeDef *>(obj.def);
                DrawMeshBatches(st, st.movie.GetShapeMesh(*shape), world, toS9, cx, blend, shape->usesNonScalingStrokes);
            }
            break;
        case DisplayKind::MorphShape:
        {
            const auto *morph = static_cast<const MorphShapeDef *>(obj.def);
            DrawMeshBatches(st, st.movie.GetMorphMesh(*morph, obj.ratio), world, toS9, cx, blend,
                            morph->usesNonScalingStrokes);
            break;
        }
        case DisplayKind::Bitmap:
        {
            if (!obj.def)
            {

                const std::string *how = st.rendererString;
                if (how && (*how == "yuv2rgb" || *how == "yuva2rgba"))
                {
                    const Rect r = obj.LocalBounds();
                    if (r.IsEmpty())
                        break;
                    DrawFill video;
                    video.kind = DrawFill::Kind::Video;
                    video.videoAlpha = *how == "yuva2rgba";
                    video.fillMatrix = Matrix::Scale(1.0f / r.Width(), 1.0f / r.Height()) *
                                       Matrix::Translation(-r.xMin, -r.yMin);
                    const MeshVertex quad[6] = {{r.xMin, r.yMin}, {r.xMax, r.yMin}, {r.xMax, r.yMax},
                                                {r.xMin, r.yMin}, {r.xMax, r.yMax}, {r.xMin, r.yMax}};
                    DrawMesh dm;
                    dm.vertices = quad;
                    dm.vertexCount = 6;
                    st.renderer.DrawTriangles(dm, video, world, cx, blend);
                    break;
                }

                break;
            }

            const Rect r = obj.LocalBounds();
            if (r.IsEmpty())
                break;
            FillStyle f;
            f.type = static_cast<BitmapObject &>(obj).smoothing ? FillType::ClippedBitmap
                                                                : FillType::ClippedBitmapHard;
            f.bitmapId = obj.def->id;
            f.bitmap = obj.def;
            f.matrix = Matrix::Scale(TwipsPerPixel, TwipsPerPixel);
            DrawFill fill;
            if (!BuildDrawFill(st, f, fill))
                break;
            const MeshVertex quad[6] = {{r.xMin, r.yMin}, {r.xMax, r.yMin}, {r.xMax, r.yMax},
                                        {r.xMin, r.yMin}, {r.xMax, r.yMax}, {r.xMin, r.yMax}};
            DrawMesh dm;
            dm.vertices = quad;
            dm.vertexCount = 6;
            st.renderer.DrawTriangles(dm, fill, world, cx, blend);
            break;
        }
        case DisplayKind::EditText:
            DrawText(st, static_cast<EditTextObject &>(obj), world, cx, blend);
            break;
        case DisplayKind::MovieClip:
        {
            MovieClip &clip = *obj.AsClip();

            const bool hasGrid = obj.hasScale9Grid || (obj.def && obj.def->hasScalingGrid);
            if (hasGrid && !st.scale9)
            {
                const float sx = obj.matrix.ScaleX(), sy = obj.matrix.ScaleY();
                if (std::fabs(sx - 1.0f) > 1e-3f || std::fabs(sy - 1.0f) > 1e-3f)
                {
                    Scale9 s9;
                    s9.clipWorld = world;
                    s9.bounds = obj.LocalBounds();
                    s9.grid = obj.hasScale9Grid ? obj.scale9Grid : obj.def->scalingGrid;
                    s9.scaleX = sx;
                    s9.scaleY = sy;
                    st.scale9 = &s9;
                    const Matrix identity;
                    if (obj.graphics)
                        DrawMeshBatches(st, *obj.graphics, world, &identity, cx, blend);
                    DrawChildren(st, clip, world, &identity, cx, blend);
                    st.scale9 = nullptr;
                    break;
                }
            }
            if (obj.graphics)
                DrawMeshBatches(st, *obj.graphics, world, toS9, cx, blend);
            DrawChildren(st, clip, world, toS9, cx, blend);
            break;
        }
        }
    }

    static void DrawNode(DrawState &st, DisplayObject &obj, const Matrix &parentWorld, const Matrix *parentToScale9,
                  const ColorTransform &parentCx, BlendMode parentBlend)
    {
        const Matrix world = parentWorld * obj.matrix;
        const ColorTransform cx = parentCx * obj.cxform;
        // What cannot be seen is left out; a mask counts all the same.
        const BlendMode blend = obj.blendMode > BlendMode::Layer ? obj.blendMode : parentBlend; // jb_mp_s: 0x10005590
        if (!st.maskMode && blend != BlendMode::Lighten && cx.mult[3] <= 0.0f && cx.add[3] <= 0.0f)
            return;
        WarnUnfinished(st, obj);
        const std::string *const outerRendererString = st.rendererString;
        if (!obj.rendererString.empty())
            st.rendererString = &obj.rendererString;

        const Scale9 *const outerScale9 = st.scale9;
        if (st.scale9 && obj.kind == DisplayKind::MovieClip)
        {
            st.scale9 = nullptr;
            parentToScale9 = nullptr;
        }
        Matrix toScale9;
        if (parentToScale9)
            toScale9 = *parentToScale9 * obj.matrix;
        const Matrix *toS9 = parentToScale9 ? &toScale9 : nullptr;

        int pushedMasks = 0;
        std::shared_ptr<DisplayObject> mask = obj.scriptMask.lock();
        if (mask && !st.maskMode)
        {
            st.renderer.BeginMask();
            st.maskMode = true;
            const Matrix maskParent = mask->parent ? st.view * mask->parent->GlobalMatrix() : st.view;
            DrawNode(st, *mask, maskParent, nullptr, ColorTransform::Identity(), BlendMode::Normal);
            st.maskMode = false;
            st.renderer.EndMask();
            pushedMasks++;
        }

        int pushedInner = 0;
        Matrix contentWorld = world;
        if (obj.hasScrollRect)
        {
            const Rect clip = {0.0f, 0.0f, obj.scrollRect.Width(), obj.scrollRect.Height()};
            if (!st.maskMode)
            {
                st.renderer.BeginMask();
                DrawMaskRect(st, clip, world);
                st.renderer.EndMask();
                pushedInner++;
            }
            contentWorld = world * Matrix::Translation(-obj.scrollRect.xMin, -obj.scrollRect.yMin);
            if (toS9)
                toScale9 = toScale9 * Matrix::Translation(-obj.scrollRect.xMin, -obj.scrollRect.yMin);
        }

        DrawContent(st, obj, contentWorld, toS9, cx, blend);
        while (pushedInner-- > 0)
            st.renderer.PopMask();

        while (pushedMasks-- > 0)
            st.renderer.PopMask();
        st.scale9 = outerScale9;
        st.rendererString = outerRendererString;
    }

    void Movie::Draw(Renderer &renderer, const Matrix &view)
    {
        renderer.BeginDisplay(def_.backgroundColor);
        DrawObject(renderer, *root_, view);
        renderer.EndDisplay();
    }

    void Movie::DrawObject(Renderer &renderer, DisplayObject &obj, const Matrix &view)
    {
        if (!obj.visible)
            return;
        DrawState st{renderer, *this, view};
        DrawNode(st, obj, view, nullptr, ColorTransform::Identity(), BlendMode::Normal);
    }

    void Movie::DrawTopmost(Renderer &renderer, DisplayObject &obj, const Matrix &view)
    {
        DrawState st{renderer, *this, view};
        const Matrix parentWorld = obj.parent ? view * obj.parent->GlobalMatrix() : view;
        const ColorTransform parentCx = obj.parent ? obj.parent->GlobalColorTransform() : ColorTransform::Identity();
        DrawNode(st, obj, parentWorld, nullptr, parentCx, BlendMode::Normal);
    }
}
