#pragma once

// Pictures of glyphs with outlines, on pages of 1024 x 1024: the base's src/ui/gfx/gfx_glyph_cache on the QoS device.
// The stock movies do not need it, because their glyphs are pictures already (docs/SCALEFORM.md).

#include "sf_render.h"

#include <cstdint>
#include <vector>

namespace qos::sf
{

constexpr int GlyphPageSize = 1024;

struct CachedGlyph
{
    int page = -1; // -1: nothing to draw
    uint16_t x = 0, y = 0, width = 0, height = 0;
    int16_t left = 0, top = 0;
    float xScale = 0.0f, yScale = 0.0f;
};

void GlyphCache_BeginFrame();
// Null when the glyph is too large for the cache.
const CachedGlyph *GlyphCache_Find(const gfx::movie::FontDef *font, int index,
    const std::vector<gfx::movie::MeshVertex> &mesh, float size, bool readable);
void GlyphCache_Clear();

void RB_GlyphCache_Upload(IDirect3DDevice9 *device);
IDirect3DTexture9 *RB_GlyphCache_Texture(int page);
void RB_GlyphCache_ReleaseDevice();

} // namespace qos::sf
