// sm_showOverlay: the shadow maps as pictures over the frame.

#include "r_scene_local.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace qos
{

constexpr uint8_t OVERLAY_SAMPLER_STATE = 97;
constexpr uint8_t FEEDBACK_SAMPLER_STATE = 98;
constexpr uint32_t OUTLINE_COLOR = 0xFF00FF00; // green
constexpr uint32_t BOX_COLOR = 0xFFFF0000;     // red

using ShadowOverlayLine = GfxPointVertex[2];
struct ShadowOverlayLines
{
    std::vector<GfxPointVertex> points; // two for each line
    float left, top, size;              // of the picture

    GfxPointVertex Place(const float *clip, uint32_t color) const
    {
        return { { (clip[0] * 0.5f + 0.5f) * size + left, (0.5f - clip[1] * 0.5f) * size + top, 0.0f }, color };
    }
    void Add(const float *a, const float *b, uint32_t color)
    {
        points.push_back(Place(a, color));
        points.push_back(Place(b, color));
    }
    // The part of the map that is used.
    void AddOutline(const GfxSunShadow &shadow, float sampleSize, float mapSize)
    {
        const float scale = 2.0f / (sampleSize * mapSize);
        const float shift[2] = { shadow.snapDelta[0] * scale, shadow.snapDelta[1] * scale };
        for (int32_t i = 0; i < shadow.pointCount; ++i)
        {
            const float *a = shadow.points[i], *b = shadow.points[(i + 1) % shadow.pointCount];
            const float from[2] = { a[0] + shift[0], a[1] + shift[1] }, to[2] = { b[0] + shift[0], b[1] + shift[1] };
            Add(from, to, OUTLINE_COLOR);
        }
    }
    void Draw()
    {
        if (points.empty())
            return;
        RB_DrawLines2D((const ShadowOverlayLine *)points.data(), (int32_t)points.size() / 2);
        RB_EndTessSurface();
        points.clear();
    }
};

// The depths that are black and white, at least 0.01 apart. (The start of 0x103642D0)
static void GetDepthBounds(float *nearDepth, float *farDepth)
{
    const float *bounds = rdv.sm_showOverlayDepthBounds.current.vector;
    *nearDepth = bounds[0];
    *farDepth = bounds[1];
    if (fabsf(bounds[1] - bounds[0]) >= 0.01f)
        return;
    const float low = (bounds[0] + bounds[1]) * 0.5f - 0.005f;
    *(bounds[1] <= bounds[0] ? farDepth : nearDepth) = low;
    *(bounds[1] <= bounds[0] ? nearDepth : farDepth) = low + 0.01f;
}

static void BeginOverlay(GfxRenderTargetId map)
{
    GfxCodeImage &feedback = gfxCmdBufSourceState.input.codeImages[TEXTURE_SRC_CODE_FEEDBACK];
    feedback.image = gfxRenderTargets[map].image;
    feedback.samplerState = OVERLAY_SAMPLER_STATE;
}

static void EndOverlay()
{
    gfxCmdBufSourceState.input.codeImages[TEXTURE_SRC_CODE_FEEDBACK].samplerState = FEEDBACK_SAMPLER_STATE;
}

// jb_mp_s: 0x103642D0, 0x10364F80
static void SetSunOverlayConstants()
{
    float nearDepth, farDepth;
    GetDepthBounds(&nearDepth, &farDepth);
    const float scale = 1.0f / (farDepth - nearDepth);
    R_UpdateCodeConstant(&gfxCmdBufSourceState, CONST_SRC_CODE_FILTER_TAP_0, scale, -scale * nearDepth, 1.0f, 1.0f);
}

// jb_mp_s: 0x10365560
static void RB_DrawSunShadowOverlay(const GfxSunShadow &shadow)
{
    const float size = (float)vidConfig.displayHeight * 0.5f;
    SetSunOverlayConstants();
    BeginOverlay(R_RENDERTARGET_SHADOWMAP_SUN);
    const auto getLeft = [size](int32_t i) { return (float)i * (size + 20.0f) + 4.0f; };
    for (int32_t i = 0; i < SUN_SHADOW_PARTITION_COUNT; ++i)
        RB_DrawStretchPic(rgp.shadowOverlayMaterial, getLeft(i), 4.0f, size, size, 0.0f, (float)i * 0.5f, 1.0f, (float)i * 0.5f + 0.5f, COLOR_WHITE);
    RB_EndTessSurface();
    EndOverlay();
    ShadowOverlayLines lines{ {}, 0.0f, 4.0f, size };
    float sampleSize = rdv.sm_sunSampleSizeNear.current.value;
    for (int32_t i = 0; i < SUN_SHADOW_PARTITION_COUNT; ++i)
    {
        lines.left = getLeft(i);
        lines.AddOutline(shadow, sampleSize, (float)SUN_SHADOW_MAP_SIZE);
        sampleSize *= SUN_SHADOW_PARTITION_RATIO;
    }
    lines.Draw();
}

// jb_mp_s: 0x10364870
static void RB_DrawPlayerShadowOverlay(const GfxSunShadow &shadow)
{
    const float size = (float)vidConfig.displayHeight * 0.5f;
    SetSunOverlayConstants();
    BeginOverlay(R_RENDERTARGET_SHADOWMAP_PLAYERSUN);
    const float left = (size + 20.0f) * 2.0f + 32.0f;
    RB_DrawStretchPic(rgp.shadowOverlayMaterial, left, 32.0f, size, size, 0.0f, 0.0f, 1.0f, 1.0f, COLOR_WHITE);
    RB_EndTessSurface();
    EndOverlay();
    if (!shadow.partition[0].info.drawSurfs)
        return;
    ShadowOverlayLines lines{ {}, left, 32.0f, size };
    lines.AddOutline(shadow, rdv.sm_sunSampleSizeNear.current.value, (float)PLAYER_SHADOW_MAP_SIZE);
    // The edges of his box: corners that differ in one axis.
    for (int32_t corner = 0; corner < 8; ++corner)
        for (int32_t axis = 1; axis < 8; axis *= 2)
            if (!(corner & axis))
                lines.Add(shadow.boxCorners[corner], shadow.boxCorners[corner | axis], BOX_COLOR);
    lines.Draw();
}

// Depth in a light's map is not linear. jb_mp_s: 0x10451490
static void SetSpotOverlayConstants(const GfxSpotShadow &shadow)
{
    float nearDepth, farDepth;
    GetDepthBounds(&nearDepth, &farDepth);
    const auto &m = shadow.viewParms.projectionMatrix.m;
    const float zNear = -m[3][2] / m[2][2], radius = shadow.light->radius;
    if (gfxMetrics.shadowmapBuildTechType == TECHNIQUE_BUILD_SHADOWMAP_COLOR)
    {
        const float depth = radius - zNear;
        const float scale = 1.0f / ((farDepth - nearDepth) * depth);
        R_UpdateCodeConstant(&gfxCmdBufSourceState, CONST_SRC_CODE_FILTER_TAP_0, scale, (nearDepth * depth + zNear) * -scale, 1.0f, 1.0f);
        return;
    }
    const float scale = 1.0f / (farDepth - nearDepth);
    R_UpdateCodeConstant(&gfxCmdBufSourceState, CONST_SRC_CODE_FILTER_TAP_0, scale, -scale * nearDepth, zNear, radius);
}

// jb_mp_s: 0x10451D10
static void RB_DrawSpotShadowOverlay(const GfxViewInfo &viewInfo)
{
    if (!viewInfo.spotShadowCount)
        return;
    const float size = (float)vidConfig.displayHeight * 0.25f;
    BeginOverlay(R_RENDERTARGET_SHADOWMAP_SPOT);
    for (int32_t i = 0; i < viewInfo.spotShadowCount; ++i)
    {
        SetSpotOverlayConstants(viewInfo.spotShadows[i]);
        const float t = (float)i * 0.25f;
        RB_DrawStretchPic(rgp.shadowOverlayMaterial, (float)i * (size + 2.0f) + 4.0f, 4.0f, size, size, 0.0f, t, 1.0f, t + 0.25f, COLOR_WHITE);
        RB_EndTessSurface();
    }
    EndOverlay();
}

// (The end of 0x10373F20)
void RB_DrawShadowMapOverlay(const GfxViewInfo &viewInfo)
{
    const int32_t mode = rdv.sm_showOverlay.current.integer; // off, sun, spot
    if (!mode)
        return;
    RB_Set2D();
    if (mode == 1)
    {
        RB_DrawSunShadowOverlay(viewInfo.sunShadow);
        RB_DrawPlayerShadowOverlay(viewInfo.playerSunShadow);
    }
    else
    {
        RB_DrawSpotShadowOverlay(viewInfo);
    }
}

struct DebugLineEntry
{
    float start[3];
    float end[3];
    uint32_t color;
    bool depthTest;
    int32_t duration;
};
static std::vector<DebugLineEntry> s_debugLines;

// jb_mp_s: 0x1031B8D0
void R_AddDebugLine(const float *start, const float *end, const float *color, bool depthTest, int32_t duration)
{
    if (!start || !end || !color || s_debugLines.size() >= 4096)
        return;
    const auto toByte = [](float c) -> uint32_t {
        return (uint32_t)std::clamp((int32_t)(c * 255.0f), 0, 255);
    };
    const uint32_t packed = (toByte(color[3]) << 24) | (toByte(color[0]) << 16) | (toByte(color[1]) << 8) | toByte(color[2]);
    DebugLineEntry entry{};
    std::copy_n(start, 3, entry.start);
    std::copy_n(end, 3, entry.end);
    entry.color = packed;
    entry.depthTest = depthTest;
    entry.duration = std::max(duration, 1);
    s_debugLines.push_back(entry);
}

void R_DrawDebugLines(IDirect3DDevice9 *device)
{
    if (!device || s_debugLines.empty())
        return;
    std::vector<GfxPointVertex> depthVerts, noDepthVerts;
    for (size_t i = 0; i < s_debugLines.size();)
    {
        DebugLineEntry &line = s_debugLines[i];
        std::vector<GfxPointVertex> &dst = line.depthTest ? depthVerts : noDepthVerts;
        dst.push_back({ { line.start[0], line.start[1], line.start[2] }, line.color });
        dst.push_back({ { line.end[0], line.end[1], line.end[2] }, line.color });
        if (--line.duration <= 0)
        {
            s_debugLines[i] = s_debugLines.back();
            s_debugLines.pop_back();
        }
        else
        {
            ++i;
        }
    }
    const auto draw = [device](const std::vector<GfxPointVertex> &verts, BOOL zEnable) {
        if (verts.empty())
            return;
        device->SetRenderState(D3DRS_ZENABLE, zEnable);
        device->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
        device->DrawPrimitiveUP(D3DPT_LINELIST, (UINT)(verts.size() / 2), verts.data(), sizeof(GfxPointVertex));
    };
    draw(depthVerts, TRUE);
    draw(noDepthVerts, FALSE);
}

} // namespace qos
