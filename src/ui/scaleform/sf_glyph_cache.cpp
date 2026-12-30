#include "sf_glyph_cache.h"
#include "ui/gfx/movie/gfx_text.h"

#include "gfx_d3d/r_gfx.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace qos::sf
{
using gfx::movie::FontDef;
using gfx::movie::FontEmUnits;
using gfx::movie::MeshVertex;

constexpr int GlyphSlotPadding = 2;
constexpr int GlyphMaxSlotHeight = 48;

static constexpr int s_rasterSizes[] = { 0, 2, 4, 6, 8, 12, 16, 18, 22, 26, 32, 36, 40, 45, 50, 56, 64, 72, 80, 90, 108, 128, 147, 168 };

static float RasterSizeAtLeast(int size)
{
    for (const int rasterSize : s_rasterSizes)
        if (rasterSize >= size)
            return (float)rasterSize;
    return 255.0f;
}

constexpr float ReadableStretch = 2.5f;

static void SmoothRow(uint8_t *row, int width, std::vector<uint8_t> &work)
{
    constexpr float Sum = 0.8888889f + 2.0f * 0.22222222f + 2.0f * 0.022222223f;
    constexpr float Center = 0.8888889f / Sum, Near = 0.22222222f / Sum, Far = 0.022222223f / Sum;
    work.assign(row, row + width);
    auto at = [&](int x) { return x >= 0 && x < width ? (int)work[size_t(x)] : 0; };
    for (int x = 0; x < width; x++)
        row[x] = (uint8_t)((int)((float)at(x) * Center) + (int)((float)at(x - 1) * Near) + (int)((float)at(x + 1) * Near) +
                           (int)((float)at(x - 2) * Far) + (int)((float)at(x + 2) * Far));
}

constexpr float MaxRasterSize = 200.0f;
constexpr int MaxPages = 6;

struct Shelf
{
    int y, height, x;
};

struct Page
{
    std::vector<uint8_t> pixels;
    std::vector<Shelf> shelves;
    std::vector<RECT> dirty;
    uint32_t lastFrame = 0;
    IDirect3DTexture9 *texture = nullptr;
};

struct GlyphKey
{
    const FontDef *font;
    uint32_t index;
    uint32_t size;
    bool operator==(const GlyphKey &other) const { return font == other.font && index == other.index && size == other.size; }
};
struct GlyphKeyHash
{
    size_t operator()(const GlyphKey &key) const
    {
        return std::hash<const void *>()(key.font) ^ (size_t(key.index) * 0x9E3779B1u) ^ (size_t(key.size) << 20);
    }
};

static std::mutex s_lock;
static std::vector<std::unique_ptr<Page>> s_pages;
static std::unordered_map<GlyphKey, CachedGlyph, GlyphKeyHash> s_glyphs;
static uint32_t s_frame;

static bool AllocOnPage(Page &page, int width, int height, int *x, int *y)
{
    int bottom = 0;
    for (Shelf &shelf : page.shelves)
    {
        if (height <= shelf.height && height + 8 > shelf.height && shelf.x + width <= GlyphPageSize)
        {
            *x = shelf.x;
            *y = shelf.y;
            shelf.x += width;
            return true;
        }
        bottom = shelf.y + shelf.height;
    }
    const int shelfHeight = (height + 3) & ~3;
    if (bottom + shelfHeight > GlyphPageSize)
        return false;
    page.shelves.push_back({ bottom, shelfHeight, width });
    *x = 0;
    *y = bottom;
    return true;
}

static int AllocSlot(int width, int height, int *x, int *y)
{
    for (size_t i = 0; i < s_pages.size(); i++)
        if (AllocOnPage(*s_pages[i], width, height, x, y))
            return (int)i;
    if (s_pages.size() < MaxPages)
    {
        s_pages.push_back(std::make_unique<Page>());
        s_pages.back()->pixels.assign(size_t(GlyphPageSize) * GlyphPageSize, 0);
        return AllocOnPage(*s_pages.back(), width, height, x, y) ? (int)s_pages.size() - 1 : -1;
    }

    int oldest = -1;
    for (size_t i = 0; i < s_pages.size(); i++)
        if (s_frame - s_pages[i]->lastFrame > 1 && (oldest < 0 || s_pages[i]->lastFrame < s_pages[size_t(oldest)]->lastFrame))
            oldest = (int)i;
    if (oldest < 0)
        return -1;
    Page &page = *s_pages[size_t(oldest)];
    page.shelves.clear();
    page.dirty.clear();
    std::fill(page.pixels.begin(), page.pixels.end(), uint8_t(0));
    for (auto it = s_glyphs.begin(); it != s_glyphs.end();)
        it = it->second.page == oldest ? s_glyphs.erase(it) : std::next(it);
    return AllocOnPage(page, width, height, x, y) ? oldest : -1;
}

static float GlyphRasterSize(float size)
{
    const int whole = (int)size;
    return RasterSizeAtLeast(((whole + 3) >> 2) + whole);
}

static void AddCoverage(const std::vector<MeshVertex> &mesh, float xScale, float yScale, int left, int top, int width, int height,
                 std::vector<float> &coverage)
{
    constexpr int SubLines = 16;
    constexpr float SubWeight = 1.0f / SubLines;
    for (size_t i = 0; i + 2 < mesh.size(); i += 3)
    {
        float px[3], py[3];
        for (int k = 0; k < 3; k++)
        {
            px[k] = mesh[i + k].x * xScale - (float)left;
            py[k] = mesh[i + k].y * yScale - (float)top;
        }
        const float yMin = std::min({ py[0], py[1], py[2] });
        const float yMax = std::max({ py[0], py[1], py[2] });
        const int first = std::max(0, (int)std::ceil(yMin * SubLines - 0.5f));
        const int last = std::min(height * SubLines - 1, (int)std::ceil(yMax * SubLines - 0.5f) - 1);
        for (int line = first; line <= last; line++)
        {
            const float y = ((float)line + 0.5f) * SubWeight;
            float xMin = 1e30f, xMax = -1e30f;
            for (int k = 0; k < 3; k++)
            {
                const int n = k == 2 ? 0 : k + 1;
                if ((py[k] <= y) == (py[n] <= y))
                    continue;
                const float x = px[k] + (px[n] - px[k]) * (y - py[k]) / (py[n] - py[k]);
                xMin = std::min(xMin, x);
                xMax = std::max(xMax, x);
            }
            xMin = std::max(xMin, 0.0f);
            xMax = std::min(xMax, (float)width);
            if (xMin >= xMax)
                continue;
            float *row = &coverage[size_t(line / SubLines) * width];
            for (int x = (int)xMin; x < width && (float)x < xMax; x++)
                row[x] += (std::min(xMax, (float)(x + 1)) - std::max(xMin, (float)x)) * SubWeight;
        }
    }
}

void GlyphCache_BeginFrame()
{
    ++s_frame;
}

const CachedGlyph *GlyphCache_Find(const FontDef *font, int index, const std::vector<MeshVertex> &mesh, float size, bool readable)
{
    float rasterSize = readable ? std::floor(size * 4.0f + 0.5f) * 0.25f : GlyphRasterSize(size);

    if (rasterSize > (float)(GlyphMaxSlotHeight - 2 * GlyphSlotPadding))
        rasterSize = std::floor(size * 4.0f + 0.5f) * 0.25f;
    if (rasterSize <= 0.0f || rasterSize > MaxRasterSize)
        return nullptr;

    const GlyphKey key = { font, uint32_t(index), uint32_t(rasterSize * 16.0f) | (readable ? 1u : 0u) };
    const auto found = s_glyphs.find(key);
    if (found != s_glyphs.end())
    {
        if (found->second.page >= 0)
            s_pages[size_t(found->second.page)]->lastFrame = s_frame;
        return &found->second;
    }

    CachedGlyph glyph;
    glyph.yScale = rasterSize / FontEmUnits;
    glyph.xScale = readable ? glyph.yScale * ReadableStretch : glyph.yScale;
    if (!mesh.empty())
    {
        float xMin = 1e30f, yMin = 1e30f, xMax = -1e30f, yMax = -1e30f;
        for (const MeshVertex &v : mesh)
        {
            xMin = std::min(xMin, v.x);
            yMin = std::min(yMin, v.y);
            xMax = std::max(xMax, v.x);
            yMax = std::max(yMax, v.y);
        }
        const int left = (int)std::floor(xMin * glyph.xScale) - GlyphSlotPadding;
        const int top = (int)std::floor(yMin * glyph.yScale) - GlyphSlotPadding;
        const int width = (int)std::ceil(xMax * glyph.xScale) + GlyphSlotPadding - left;
        const int height = (int)std::ceil(yMax * glyph.yScale) + GlyphSlotPadding - top;
        if (width > GlyphPageSize || height > GlyphPageSize)
            return nullptr;

        std::vector<float> coverage(size_t(width) * height, 0.0f);
        AddCoverage(mesh, glyph.xScale, glyph.yScale, left, top, width, height, coverage);
        std::vector<uint8_t> pixels(coverage.size());
        for (size_t i = 0; i < pixels.size(); i++)
            pixels[i] = (uint8_t)(std::min(coverage[i], 1.0f) * 255.0f + 0.5f);
        if (readable)
        {
            std::vector<uint8_t> work;
            for (int row = 0; row < height; row++)
                SmoothRow(&pixels[size_t(row) * width], width, work);
        }

        const std::lock_guard<std::mutex> lock(s_lock);
        int x, y;
        const int pageIndex = AllocSlot(width, height, &x, &y);
        if (pageIndex < 0)
            return nullptr;
        Page &page = *s_pages[size_t(pageIndex)];
        for (int row = 0; row < height; row++)
            memcpy(&page.pixels[size_t(y + row) * GlyphPageSize + x], &pixels[size_t(row) * width], size_t(width));
        page.dirty.push_back({ x, y, x + width, y + height });
        page.lastFrame = s_frame;
        glyph.page = pageIndex;
        glyph.x = (uint16_t)x;
        glyph.y = (uint16_t)y;
        glyph.width = (uint16_t)width;
        glyph.height = (uint16_t)height;
        glyph.left = (int16_t)left;
        glyph.top = (int16_t)top;
    }
    return &s_glyphs.emplace(key, glyph).first->second;
}

void GlyphCache_Clear()
{
    const std::lock_guard<std::mutex> lock(s_lock);
    s_glyphs.clear();
    for (const std::unique_ptr<Page> &page : s_pages)
    {
        page->shelves.clear();
        page->dirty.clear();
        page->lastFrame = 0;
    }
}

static IDirect3DTexture9 *CreatePageTexture(IDirect3DDevice9 *device)
{
    IDirect3DTexture9 *texture = nullptr;
    const HRESULT hr = device->CreateTexture(GlyphPageSize, GlyphPageSize, 1, 0, D3DFMT_A8, D3DPOOL_MANAGED, &texture, nullptr);
    return SUCCEEDED(hr) ? texture : nullptr;
}

static void WriteRect(IDirect3DTexture9 *texture, const RECT &rect, const std::vector<uint8_t> &pixels)
{
    D3DLOCKED_RECT locked;
    if (FAILED(texture->LockRect(0, &locked, &rect, 0)))
        return;
    for (LONG y = rect.top; y < rect.bottom; ++y)
        memcpy((uint8_t *)locked.pBits + (ptrdiff_t)locked.Pitch * (y - rect.top),
            &pixels[(size_t)y * GlyphPageSize + rect.left], (size_t)(rect.right - rect.left));
    texture->UnlockRect(0);
}

void RB_GlyphCache_Upload(IDirect3DDevice9 *device)
{
    const std::lock_guard<std::mutex> lock(s_lock);
    for (const std::unique_ptr<Page> &page : s_pages)
    {
        if (!page->texture)
        {
            page->texture = CreatePageTexture(device);
            if (!page->texture)
                continue;
            page->dirty.assign(1, { 0, 0, GlyphPageSize, GlyphPageSize });
        }
        for (const RECT &rect : page->dirty)
            WriteRect(page->texture, rect, page->pixels);
        page->dirty.clear();
    }
}

IDirect3DTexture9 *RB_GlyphCache_Texture(int page)
{
    const std::lock_guard<std::mutex> lock(s_lock);
    return page >= 0 && size_t(page) < s_pages.size() ? s_pages[size_t(page)]->texture : nullptr;
}

void RB_GlyphCache_ReleaseDevice()
{
    const std::lock_guard<std::mutex> lock(s_lock);
    for (const std::unique_ptr<Page> &page : s_pages)
        R_ReleaseCom(page->texture);
}

} // namespace qos::sf
