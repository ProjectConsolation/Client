// Light of models: each gets a block of 4 x 4 x 4 texels of a volume, filled from the light grid of the map.
// 64 blocks beside each other, then downwards. The first part is for static models, the rest for what moves.

#include "r_scene_local.h"

#include <algorithm>
#include <cfloat>
#include <mutex>

namespace qos
{

constexpr int32_t LIGHTING_BLOCK_SIZE = 4;
constexpr int32_t LIGHTING_BLOCKS_PER_ROW = 64;
constexpr int32_t LIGHTING_IMAGE_WIDTH = LIGHTING_BLOCKS_PER_ROW * LIGHTING_BLOCK_SIZE; // 256: 0x10392380
constexpr int32_t LIGHTING_FRAMES_IN_USE = 4;

struct GfxModelLightingGlob // 0x111471C0
{
    int32_t imageHeight;
    int32_t entryLimit;
    int32_t staticEntryLimit;
    IDirect3DVolumeTexture9 *texture;
    GfxImage image;
    // One layer after the other. What the back end uploads is only written again after LIGHTING_FRAMES_IN_USE frames.
    std::vector<uint32_t> pixels;
    std::vector<uint8_t> primaryLights;
    std::vector<uint16_t> smodelIndex; // whose block it is
    std::vector<uint32_t> usedFrame;
    int32_t staticEntryCount;
    int32_t nextStatic;
    int32_t nextDynamic;
    std::vector<float> cachedOrigin; // 3 for each block
    uint32_t frame;
};
static GfxModelLightingGlob s_lighting;

// ---- the light grid ----

// Which of the 56 colours each texel has. jb_mp_s: 0x10383470
static const uint8_t s_lightGridTexels[64] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,         //
    16, 17, 18, 19, 20, 0, 3, 21, 22, 12, 15, 23, 24, 25, 26, 27, //
    28, 29, 30, 31, 32, 40, 43, 33, 34, 52, 55, 35, 36, 37, 38, 39, //
    40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55,
};

struct GfxLightGridRow
{
    uint16_t colStart;
    uint16_t colCount;
    uint16_t zStart;
    uint16_t zCount;
    uint32_t firstEntry;
};
static_assert(sizeof(GfxLightGridRow) == 12);

// The entries at two columns and two heights. A column of the row is a run: how many columns are the same, how many
// entries each has, and where they start. jb_mp_s: 0x10382400
static void R_GetLightGridSampleEntryQuad(const GfxLightGrid &grid, const uint32_t *pos, const GfxLightGridEntry **entries,
    uint32_t *defaultGridEntry)
{
    entries[0] = entries[1] = entries[2] = entries[3] = nullptr;
    const uint32_t rowIndex = pos[grid.rowAxis] - grid.mins[grid.rowAxis];
    if (rowIndex >= grid.maxs[grid.rowAxis] + 1u - grid.mins[grid.rowAxis] || grid.rowDataStart[rowIndex] == 0xFFFF)
        return;
    const uint8_t *data = &grid.rawRowData[4 * grid.rowDataStart[rowIndex]];
    const GfxLightGridRow &row = *(const GfxLightGridRow *)data;
    const uint32_t column = pos[grid.colAxis] - row.colStart;
    const uint32_t z = pos[2] - row.zStart;
    if (column + 1 > row.colCount)
        return;
    if (z + 1 > row.zCount)
    {
        if (pos[2] < row.zStart)
            *defaultGridEntry = 0;
        return;
    }
    const bool wideZ = row.zCount > 255;
    const int32_t fullSize = wideZ ? 4 : 3;
    const uint8_t *run = data + sizeof(GfxLightGridRow);
    uint32_t firstEntry = row.firstEntry;
    // The two entries of one column.
    const auto lookup = [&](const uint8_t *block, uint32_t blockEntry, uint32_t columnInBlock, const GfxLightGridEntry **out) {
        const uint32_t count = block[1];
        if (!count)
            return;
        const uint32_t baseZ = block[2] + (wideZ ? block[3] << 8 : 0);
        if (z < baseZ)
            *defaultGridEntry = 0;
        const uint32_t localZ = z - baseZ;
        const uint32_t entry = blockEntry + columnInBlock * count + localZ;
        if (localZ < count)
            out[0] = &grid.entries[entry];
        if (localZ + 1 < count)
            out[1] = &grid.entries[entry + 1];
    };
    if (column == 0xFFFFFFFF)
    {
        lookup(run, firstEntry, 0, entries + 2);
        return;
    }
    uint32_t local = column;
    while (local >= run[0])
    {
        local -= run[0];
        firstEntry += run[1] * run[0];
        run += run[1] ? fullSize : 2;
    }
    if (run[1])
    {
        lookup(run, firstEntry, local, entries);
    }
    else if (run[3])
    {
        const uint32_t baseZ = run[4] + (wideZ ? run[5] << 8 : 0);
        if (z < baseZ + run[3])
            *defaultGridEntry = 0;
    }
    if (local + 1 < run[0])
    {
        lookup(run, firstEntry, local + 1, entries + 2);
        return;
    }
    if (pos[grid.colAxis] + 1 == (uint32_t)row.colCount + row.colStart)
        return;
    lookup(run + (run[1] ? fullSize : 2), firstEntry + run[1] * run[0], 0, entries + 2);
}

// Whether the corner sees the point. jb_mp_s: 0x10384220
static bool R_IsValidLightGridSample(const GfxLightGrid &grid, int32_t corner, const uint32_t *pos, const float *samplePos)
{
    if (!g_sceneHost.lightGridSightTrace)
        return true;
    float gridPos[3] = { pos[0] * 32.0f - 131072.0f, pos[1] * 32.0f - 131072.0f, pos[2] * 64.0f - 131072.0f };
    gridPos[grid.rowAxis] += corner & 4 ? 32.0f : 0.0f;
    gridPos[grid.colAxis] += corner & 2 ? 32.0f : 0.0f;
    gridPos[2] += corner & 1 ? 64.0f : 0.0f;
    float dir[3] = { samplePos[0] - gridPos[0], samplePos[1] - gridPos[1], samplePos[2] - gridPos[2] };
    Normalize3(dir);
    const float nudged[3] = { gridPos[0] + dir[0] * 0.01f, gridPos[1] + dir[1] * 0.01f, gridPos[2] + dir[2] * 0.01f };
    return g_sceneHost.lightGridSightTrace(samplePos, nudged);
}

// The eight entries around a point with their weights. Returns the primary light. jb_mp_s: 0x10384480
static uint8_t R_LightGridLookup(const GfxLightGrid &grid, const float *samplePos, float *weights, const GfxLightGridEntry **entries,
    uint32_t *defaultGridEntry)
{
    uint32_t pos[3];
    pos[0] = (uint32_t)((int32_t)floorf(samplePos[0]) + 0x20000) >> 5;
    pos[1] = (uint32_t)((int32_t)floorf(samplePos[1]) + 0x20000) >> 5;
    pos[2] = (uint32_t)((int32_t)floorf(samplePos[2]) + 0x20000) >> 6;
    const float rowLerp = (float)((samplePos[grid.rowAxis] + 131072.0) * 0.03125 - pos[grid.rowAxis]);
    const float colLerp = (float)((samplePos[grid.colAxis] + 131072.0) * 0.03125 - pos[grid.colAxis]);
    const float zLerp = (float)((samplePos[2] + 131072.0) * 0.015625 - pos[2]);
    for (int32_t i = 0; i < 8; ++i)
    {
        const float inColumn = (float)((i & 2 ? colLerp : 1.0 - colLerp) * (i & 1 ? zLerp : 1.0 - zLerp));
        weights[i] = (float)(inColumn * (i & 4 ? rowLerp : 1.0 - rowLerp));
    }
    *defaultGridEntry = 1;
    R_GetLightGridSampleEntryQuad(grid, pos, entries, defaultGridEntry);
    ++pos[grid.rowAxis];
    R_GetLightGridSampleEntryQuad(grid, pos, entries + 4, defaultGridEntry);
    --pos[grid.rowAxis];

    uint8_t bestLight = 0;
    float bestWeight = 0.0f;
    bool honorSuppression = false; // from the first corner on that sees the point, the others do not count
    for (int32_t i = 0; i < 8; ++i)
    {
        const GfxLightGridEntry *entry = entries[i];
        if (!entry)
            continue;
        if (weights[i] < 0.001f)
        {
            entries[i] = nullptr;
            continue;
        }
        const bool suppressed = entry->needsTrace & 1 << i && !R_IsValidLightGridSample(grid, i, pos, samplePos);
        if (suppressed && honorSuppression)
        {
            entries[i] = nullptr;
            continue;
        }
        const uint8_t light = entry->primaryLightIndex;
        if (!suppressed && !honorSuppression)
        {
            honorSuppression = true;
            bestWeight = weights[i];
            bestLight = light;
            for (int32_t k = 0; k < i; ++k)
                entries[k] = nullptr;
            continue;
        }
        if (!bestLight || (light && (bestLight == 255 || (light != 255 && weights[i] > bestWeight))))
        {
            bestWeight = weights[i];
            bestLight = light;
        }
    }
    return bestLight;
}

// ---- the volume ----

static uint32_t *GetBlock(uint32_t entry)
{
    const uint32_t x = entry % LIGHTING_BLOCKS_PER_ROW * LIGHTING_BLOCK_SIZE;
    const uint32_t y = entry / LIGHTING_BLOCKS_PER_ROW * LIGHTING_BLOCK_SIZE;
    return &s_lighting.pixels[y * LIGHTING_IMAGE_WIDTH + x];
}

template <typename GetTexel>
static void FillBlock(uint32_t entry, const GetTexel &getTexel)
{
    uint32_t *block = GetBlock(entry);
    const int32_t layerSize = LIGHTING_IMAGE_WIDTH * s_lighting.imageHeight;
    for (int32_t i = 0; i < 64; ++i)
        block[(i >> 4) * layerSize + (i >> 2 & 3) * LIGHTING_IMAGE_WIDTH + (i & 3)] = getTexel(i);
    R_GetSceneFrame().lightingPatches.push_back((uint16_t)entry);
}

// alpha: how much the primary light reaches the point. jb_mp_s: 0x10383470
static void R_SetLightGridColors(uint32_t entry, const uint8_t (*rgb)[3], float primaryLightWeight)
{
    const uint32_t alpha = (uint32_t)(uint8_t)(int32_t)(primaryLightWeight * 255.0 + 0.5) << 24;
    FillBlock(entry, [&](int32_t i) {
        const uint8_t *color = rgb[s_lightGridTexels[i]];
        return alpha | (uint32_t)color[0] << 16 | (uint32_t)color[1] << 8 | color[2];
    });
}

// jb_mp_s: 0x10383D40
static void R_BlendAndSetLightGridColors(uint32_t entry, const GfxLightGrid &grid, const uint16_t *colors, const float *weights,
    int32_t count, float weightScale, float primaryLightWeight)
{
    uint32_t fixedWeights[8];
    uint32_t sum = 0;
    int32_t largest = 0;
    for (int32_t i = 0; i < count; ++i)
    {
        fixedWeights[i] = (uint32_t)(weightScale * 256.0 * weights[i] + 0.5);
        sum += fixedWeights[i];
        if (fixedWeights[i] > fixedWeights[largest])
            largest = i;
    }
    fixedWeights[largest] += 256 - sum;
    uint8_t blended[56][3];
    for (int32_t i = 0; i < 56 * 3; ++i)
    {
        uint32_t value = 127;
        for (int32_t k = 0; k < count; ++k)
            value += fixedWeights[k] * ((const uint8_t *)grid.colors[colors[k]].rgb)[i];
        ((uint8_t *)blended)[i] = (uint8_t)(value >> 8);
    }
    R_SetLightGridColors(entry, blended, primaryLightWeight);
}

// The light at a point: the colours that are mixed there, and the primary light.
struct GfxLightGridSample
{
    uint16_t colors[8];
    float weights[8]; // not yet scaled to 1
    int32_t count;
    float weightScale;
    float primaryLightWeight; // scaled
    uint8_t primaryLight;
};

// The first part of 0x10384830.
static GfxLightGridSample R_SampleLightGrid(const GfxLightGrid &grid, const float *samplePos, bool showMissing)
{
    GfxLightGridSample sample{};
    float weights[8];
    const GfxLightGridEntry *entries[8];
    uint32_t defaultGridEntry;
    sample.primaryLight = R_LightGridLookup(grid, samplePos, weights, entries, &defaultGridEntry);
    float totalWeight = 0.0f, primaryWeight = 0.0f;
    for (int32_t i = 0; i < 8; ++i)
    {
        const GfxLightGridEntry *gridEntry = entries[i];
        if (!gridEntry)
            continue;
        const uint8_t entryLight = gridEntry->primaryLightIndex;
        if (entryLight && entryLight != 255)
        {
            if (entryLight != sample.primaryLight)
                continue;
            primaryWeight += weights[i];
        }
        totalWeight += weights[i];
        int32_t k = 0;
        while (k < sample.count && sample.colors[k] != gridEntry->colorsIndex)
            ++k;
        if (k == sample.count)
        {
            sample.colors[sample.count] = gridEntry->colorsIndex;
            sample.weights[sample.count++] = 0.0f;
        }
        sample.weights[k] += weights[i];
    }
    if (!sample.count)
    {
        // Outside of the grid. jb_mp_s: 0x103841A0, 0x10383CF0
        const bool isMissing = (showMissing && !defaultGridEntry && rdv.r_showMissingLightGrid.current.enabled)
            || (uint32_t)grid.colorCount <= defaultGridEntry;
        sample.colors[0] = (uint16_t)(isMissing ? grid.colorCount - 1 : defaultGridEntry);
        sample.weights[0] = 1.0f;
        sample.count = 1;
        sample.weightScale = 1.0f;
        sample.primaryLightWeight = 1.0f;
        sample.primaryLight = isMissing ? 0 : (uint8_t)grid.sunPrimaryLightIndex;
        return sample;
    }
    if (sample.primaryLight == 255)
        sample.primaryLight = (uint8_t)grid.sunPrimaryLightIndex;
    sample.weightScale = 1.0f / totalWeight;
    sample.primaryLightWeight = sample.weightScale * primaryWeight;
    return sample;
}

static bool R_HasLightGrid(const GfxLightGrid &grid)
{
    return grid.colorCount && grid.rowDataStart;
}

// Fills a block with the light at a point and returns the primary light. jb_mp_s: 0x10384830
static uint8_t R_GetLightingAtPoint(uint32_t entry, const float *samplePos, bool showMissing)
{
    const GfxLightGrid &grid = g_world->lightGrid;
    // SUQOS: DEVIATION - every stock map has a grid; the DLL does not ask.
    if (!R_HasLightGrid(grid))
    {
        FillBlock(entry, [](int32_t) { return 0xFF808080u; });
        return (uint8_t)grid.sunPrimaryLightIndex;
    }
    const GfxLightGridSample sample = R_SampleLightGrid(grid, samplePos, showMissing);
    if (sample.count == 1)
        R_SetLightGridColors(entry, grid.colors[sample.colors[0]].rgb, sample.primaryLightWeight);
    else
        R_BlendAndSetLightGridColors(entry, grid, sample.colors, sample.weights, sample.count, sample.weightScale, sample.primaryLightWeight);
    return sample.primaryLight;
}

// The mean of the grid's colours at a point: of the eight corners of the cube of directions, and twice as bright.
// jb_mp_s: 0x10384830 with its last argument, 0x103831B0, 0x10382A80
static uint8_t R_GetAverageLightingAtPoint(const float *samplePos, float *rgb, float *primaryLightWeight)
{
    static const uint8_t corners[8] = { 0, 3, 12, 15, 40, 43, 52, 55 };
    const GfxLightGrid &grid = g_world->lightGrid;
    const GfxLightGridSample sample = R_SampleLightGrid(grid, samplePos, true);
    float weights[8];
    float sum = 0.0f;
    int32_t largest = 0;
    for (int32_t i = 0; i < sample.count; ++i)
    {
        weights[i] = sample.weights[i] * sample.weightScale;
        sum += weights[i];
        if (weights[i] > weights[largest])
            largest = i;
    }
    weights[largest] += 1.0f - sum;
    for (int32_t k = 0; k < 3; ++k)
    {
        rgb[k] = 0.0f;
        for (const uint8_t corner : corners)
            for (int32_t i = 0; i < sample.count; ++i)
                rgb[k] += (float)grid.colors[sample.colors[i]].rgb[corner][k] * weights[i];
        rgb[k] *= 0.0009803922148421407f;
    }
    *primaryLightWeight = sample.primaryLightWeight;
    return sample.primaryLight;
}

// The light on an effect at a point: the grid's, and that of the primary light without its shadow.
// jb_mp_s: 0x102BCD90
void R_GetEffectLightingAtPoint(const float *origin, const GfxLight *lights, int32_t lightCount, float *rgb)
{
    rgb[0] = rgb[1] = rgb[2] = 1.0f;
    if (!g_world || !R_HasLightGrid(g_world->lightGrid))
        return;
    float primaryLightWeight;
    const int32_t index = R_GetAverageLightingAtPoint(origin, rgb, &primaryLightWeight);
    if (!index || index >= lightCount)
        return;
    const GfxLight &light = lights[index];
    float scale = 1.0f;
    if (light.type != PRIMARY_LIGHT_DIR)
    {
        float toLight[3] = { light.origin[0] - origin[0], light.origin[1] - origin[1], light.origin[2] - origin[2] };
        const float dist = Normalize3(toLight);
        scale = 1.0f - std::min(dist / light.radius, 1.0f);
        if (light.type == PRIMARY_LIGHT_SPOT)
        {
            float inCone = (Dot3(light.dir, toLight) - light.cosHalfFovOuter) / (light.cosHalfFovInner - light.cosHalfFovOuter);
            inCone = std::clamp(inCone, 0.0f, 1.0f);
            scale *= inCone == 0.0f ? 0.0f : powf(inCone, (float)(int16_t)light.unknown_06);
        }
    }
    for (int32_t i = 0; i < 3; ++i)
        rgb[i] += light.color[i] * scale * primaryLightWeight * 0.5f;
}

// ---- allocation ----

// jb_mp_s: 0x10392920
// SUQOS: DEVIATION - one volume with a copy in memory; the DLL makes one for each of the two frames.
void R_InitModelLighting()
{
    if (s_lighting.texture)
        return;
    s_lighting.imageHeight = 256; // 4096 blocks
    s_lighting.entryLimit = LIGHTING_BLOCKS_PER_ROW * s_lighting.imageHeight / LIGHTING_BLOCK_SIZE;
    s_lighting.staticEntryLimit = s_lighting.entryLimit - 2 * MAX_GFX_ENTS;
    std::lock_guard lock(g_dxDeviceLock);
    const HRESULT hr = dx.device->CreateVolumeTexture(LIGHTING_IMAGE_WIDTH, s_lighting.imageHeight, LIGHTING_BLOCK_SIZE, 1, 0,
        D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &s_lighting.texture, nullptr);
    if (FAILED(hr))
        R_Error(GFX_ERR_FATAL, "Couldn't create the model lighting volume: %s\n", R_ErrorDescription(hr));
    s_lighting.image = {};
    s_lighting.image.name = "$model_lighting";
    s_lighting.image.mapType = MAPTYPE_3D;
    s_lighting.image.width = LIGHTING_IMAGE_WIDTH;
    s_lighting.image.height = (uint16_t)s_lighting.imageHeight;
    s_lighting.image.depth = LIGHTING_BLOCK_SIZE;
    s_lighting.image.texture.basemap = s_lighting.texture;
    s_lighting.pixels.assign((size_t)LIGHTING_IMAGE_WIDTH * s_lighting.imageHeight * LIGHTING_BLOCK_SIZE, 0);
    s_lighting.primaryLights.assign(s_lighting.entryLimit, 0);
    s_lighting.smodelIndex.assign(s_lighting.entryLimit, 0);
    s_lighting.usedFrame.assign(s_lighting.entryLimit, 0);
    s_lighting.cachedOrigin.assign((size_t)s_lighting.entryLimit * 3, FLT_MAX);
    s_lighting.frame = LIGHTING_FRAMES_IN_USE;
}

void R_ShutdownModelLighting()
{
    R_ReleaseCom(s_lighting.texture);
    s_lighting = {};
}

// jb_mp_s: 0x103928B0, 0x10391FE0
void R_ResetModelLighting()
{
    s_lighting.staticEntryCount = 0;
    s_lighting.nextStatic = 0;
    s_lighting.nextDynamic = 0;
    std::fill(s_lighting.cachedOrigin.begin(), s_lighting.cachedOrigin.end(), FLT_MAX);
    std::fill(s_lighting.usedFrame.begin(), s_lighting.usedFrame.end(), 0);
}

void R_ToggleModelLightingFrame()
{
    ++s_lighting.frame;
}

static bool IsFree(uint32_t entry)
{
    return s_lighting.frame - s_lighting.usedFrame[entry] >= LIGHTING_FRAMES_IN_USE;
}

bool R_AllocStaticModelLighting(uint32_t smodelIndex, uint8_t *primaryLight)
{
    GfxStaticModelDrawInst &inst = g_world->smodelDrawInsts[smodelIndex];
    uint32_t entry;
    if (inst.lightingHandle)
    {
        entry = inst.lightingHandle - 1;
    }
    else
    {
        if (s_lighting.staticEntryCount < s_lighting.staticEntryLimit)
        {
            entry = s_lighting.staticEntryCount++;
        }
        else
        {
            int32_t tries = 0;
            while (tries < s_lighting.staticEntryLimit && !IsFree(s_lighting.nextStatic))
            {
                s_lighting.nextStatic = (s_lighting.nextStatic + 1) % s_lighting.staticEntryLimit;
                ++tries;
            }
            if (tries == s_lighting.staticEntryLimit)
                return false;
            entry = s_lighting.nextStatic;
            g_world->smodelDrawInsts[s_lighting.smodelIndex[entry]].lightingHandle = 0;
        }
        inst.lightingHandle = (uint16_t)(entry + 1);
        s_lighting.smodelIndex[entry] = (uint16_t)smodelIndex;
        // jb_mp_s: 0x10392C30, 0x10392190
        const GfxStaticModelInst &bounds = g_world->smodelInsts[smodelIndex];
        if (bounds.groundLighting)
        {
            FillBlock(entry, [&](int32_t) { return bounds.groundLighting; });
            s_lighting.primaryLights[entry] = bounds.primaryLightIndex;
        }
        else
        {
            const float center[3] = { (bounds.mins[0] + bounds.maxs[0]) * 0.5f, (bounds.mins[1] + bounds.maxs[1]) * 0.5f,
                (bounds.mins[2] + bounds.maxs[2]) * 0.5f };
            s_lighting.primaryLights[entry] = R_GetLightingAtPoint(entry, center, false);
        }
    }
    s_lighting.usedFrame[entry] = s_lighting.frame;
    *primaryLight = s_lighting.primaryLights[entry];
    return true;
}

uint16_t R_AllocModelLighting(const float *lightingOrigin, uint32_t renderFxFlags, uint16_t *handle, float materialTime,
    uint8_t *primaryLight)
{
    GfxSceneFrame &frame = R_GetSceneFrame();
    if (frame.gfxEntCount >= MAX_GFX_ENTS)
        return 0;
    uint32_t entry = 0;
    const auto hasSameOrigin = [&](uint32_t index) {
        const float *origin = &s_lighting.cachedOrigin[index * 3];
        return origin[0] == lightingOrigin[0] && origin[1] == lightingOrigin[1] && origin[2] == lightingOrigin[2];
    };
    uint16_t ownHandle = 0;
    if (!handle)
        handle = &ownHandle;
    if (*handle > s_lighting.staticEntryLimit && *handle <= s_lighting.entryLimit && hasSameOrigin(*handle - 1))
    {
        entry = *handle - 1;
    }
    else
    {
        const int32_t count = s_lighting.entryLimit - s_lighting.staticEntryLimit;
        int32_t tries = 0;
        while (tries < count && !IsFree(s_lighting.staticEntryLimit + s_lighting.nextDynamic))
        {
            s_lighting.nextDynamic = (s_lighting.nextDynamic + 1) % count;
            ++tries;
        }
        if (tries == count)
            return 0;
        entry = s_lighting.staticEntryLimit + s_lighting.nextDynamic;
        Copy3(lightingOrigin, &s_lighting.cachedOrigin[entry * 3]);
        s_lighting.primaryLights[entry] = R_GetLightingAtPoint(entry, lightingOrigin, true);
        *handle = (uint16_t)(entry + 1);
    }
    s_lighting.usedFrame[entry] = s_lighting.frame;
    *primaryLight = s_lighting.primaryLights[entry];
    const uint16_t entIndex = (uint16_t)frame.gfxEntCount++;
    frame.gfxEnts[entIndex] = { (uint16_t)renderFxFlags, (uint16_t)(entry + 1), materialTime };
    return entIndex;
}

void R_ReadModelLighting(uint16_t gfxEntIndex, uint32_t texels[64])
{
    const uint32_t *block = GetBlock(R_GetSceneFrame().gfxEnts[gfxEntIndex].lightingHandle - 1);
    const int32_t layerSize = LIGHTING_IMAGE_WIDTH * s_lighting.imageHeight;
    for (int32_t i = 0; i < 64; ++i)
        texels[i] = block[(i >> 4) * layerSize + (i >> 2 & 3) * LIGHTING_IMAGE_WIDTH + (i & 3)];
}

// ---- back end ----

// jb_mp_s: 0x10392320 (locks), 0x103C7960 (unlocks)
void RB_UploadModelLighting(const GfxSceneFrame &frame)
{
    if (frame.lightingPatches.empty() || !s_lighting.texture)
        return;
    D3DLOCKED_BOX box;
    const HRESULT hr = s_lighting.texture->LockBox(0, &box, nullptr, 0);
    if (FAILED(hr))
        R_FatalLockError(hr);
    const int32_t layerSize = LIGHTING_IMAGE_WIDTH * s_lighting.imageHeight;
    for (const uint16_t entry : frame.lightingPatches)
    {
        const uint32_t x = entry % LIGHTING_BLOCKS_PER_ROW * LIGHTING_BLOCK_SIZE;
        const uint32_t y = entry / LIGHTING_BLOCKS_PER_ROW * LIGHTING_BLOCK_SIZE;
        for (int32_t z = 0; z < LIGHTING_BLOCK_SIZE; ++z)
            for (int32_t row = 0; row < LIGHTING_BLOCK_SIZE; ++row)
                memcpy((uint8_t *)box.pBits + z * box.SlicePitch + (y + row) * box.RowPitch + x * sizeof(uint32_t),
                    &s_lighting.pixels[z * layerSize + (y + row) * LIGHTING_IMAGE_WIDTH + x], LIGHTING_BLOCK_SIZE * sizeof(uint32_t));
    }
    s_lighting.texture->UnlockBox(0);
}

void RB_SetModelLightingCoords(GfxCmdBufSourceState *source, uint16_t handle)
{
    const uint32_t entry = handle - 1;
    R_SetCodeConstant(source, CONST_SRC_CODE_BASE_LIGHTING_COORDS,
        (float)(entry % LIGHTING_BLOCKS_PER_ROW * LIGHTING_BLOCK_SIZE + 2) / LIGHTING_IMAGE_WIDTH,
        (float)(entry / LIGHTING_BLOCKS_PER_ROW * LIGHTING_BLOCK_SIZE + 2) / (float)s_lighting.imageHeight, 0.5f, 1.0f);
}

void RB_SetupModelLightingConstants(GfxCmdBufSourceState *source)
{
    source->input.codeImages[TEXTURE_SRC_CODE_MODEL_LIGHTING].image = &s_lighting.image;
    R_UpdateCodeConstant(source, CONST_SRC_CODE_LIGHTING_LOOKUP_SCALE, 1.5f / LIGHTING_IMAGE_WIDTH, 1.5f / (float)s_lighting.imageHeight,
        1.5f / LIGHTING_BLOCK_SIZE, 0.0f);
}

} // namespace qos
