// The sun: its sprite, how much of it can be seen, and what that does to the picture.

#include "r_scene_local.h"

#include <algorithm>

namespace qos
{

constexpr float SUN_QUERY_SIZE = 16.0f; // pixels

struct SunFlareDynamic // 40 bytes at 0x11147570
{
    float flareIntensity;
    float currentBlind;
    float currentGlare;
    int32_t lastTime;
    float lastVisibility;
    float lastDot;
    bool queryIssued[2];
    IDirect3DQuery9 *query[2];
};
static SunFlareDynamic s_sunFlares[MAX_VIEW_INFOS];

void RB_ReleaseSun()
{
    for (SunFlareDynamic &flare : s_sunFlares)
    {
        for (IDirect3DQuery9 *&query : flare.query)
            R_ReleaseCom(query);
        flare.queryIssued[0] = flare.queryIssued[1] = false;
    }
}

// With a new world, and after a device reset. Without queries (the card has none) the sun is never seen.
void RB_InitSun()
{
    RB_ReleaseSun();
    for (SunFlareDynamic &flare : s_sunFlares)
    {
        flare = {};
        for (IDirect3DQuery9 *&query : flare.query)
            if (FAILED(dx.device->CreateQuery(D3DQUERYTYPE_OCCLUSION, &query)))
                query = nullptr;
    }
}

// A rectangle around the sun, in clip space, a little in front of the farthest depth. False: behind the camera.
// jb_mp_s: 0x1038A630
static bool RB_TessSunBillboard(const Material *material, float widthInClipSpace, float heightInClipSpace, uint32_t color)
{
    const float *sun = RB_GetSceneFrame(gfxCmdBufSourceState.input.data).world->sun.sunFxPosition;
    const auto &m = gfxCmdBufSourceState.viewParms3D->viewProjectionMatrix.m;
    float center[4];
    for (int32_t k = 0; k < 4; ++k)
        center[k] = sun[0] * m[0][k] + sun[1] * m[1][k] + sun[2] * m[2][k];
    if (center[3] <= 0.0f)
        return false;
    RB_SetIdentity();
    RB_SetTessTechnique(material, TECHNIQUE_UNLIT);
    RB_CheckTessOverflow(4, 6);
    static const float corners[4][4] = { { 1, 1, 0, 0 }, { 1, -1, 1, 0 }, { -1, -1, 1, 1 }, { -1, 1, 0, 1 } }; // x, y, s, t
    static const uint16_t quad[6] = { 3, 0, 2, 2, 0, 1 };
    for (int32_t i = 0; i < 6; ++i)
        tess.indices[tess.indexCount++] = (uint16_t)(tess.vertexCount + quad[i]);
    const float halfWidth = center[3] * widthInClipSpace, halfHeight = center[3] * heightInClipSpace;
    for (const float(&corner)[4] : corners)
        RB_SetTessVertex(&tess.verts[tess.vertexCount++], center[0] + corner[0] * halfWidth, center[1] + corner[1] * halfHeight,
            center[2] - center[3] * 0.001f, center[3], color, corner[2], corner[3]);
    return true;
}

// Counts the pixels of a black square at the sun that nothing covers. The answer comes some frames later.
// SUQOS: DEVIATION - the DLL takes the two queries in turn and waits for the answer of the one before last; this never waits.
// SUQOS: DEVIATION - for a card without queries the DLL traces a line to the sun (0x1038A920). Every card that runs this has them.
// jb_mp_s: 0x1038AEC0
static void RB_UpdateSunVisibility(SunFlareDynamic *flare)
{
    for (int32_t i = 0; i < 2; ++i)
    {
        DWORD sampleCount;
        if (!flare->queryIssued[i])
            continue;
        const HRESULT hr = flare->query[i]->GetData(&sampleCount, sizeof(sampleCount), D3DGETDATA_FLUSH);
        if (hr == S_FALSE)
            continue;
        flare->queryIssued[i] = false;
        // SUQOS: DEVIATION - the DLL measures how many samples a whole square has (0x1038B2E0); this is the same number for
        // a target without antialiasing or with n samples a pixel.
        const float whole = SUN_QUERY_SIZE * SUN_QUERY_SIZE * (float)std::max((int32_t)dx.multiSampleType, 1);
        if (hr == S_OK)
            flare->lastVisibility = std::min((float)sampleCount / whole, 1.0f);
    }
    const int32_t next = !flare->queryIssued[0] ? 0 : 1;
    if (!flare->query[next] || flare->queryIssued[next])
        return;
    const bool isInView = RB_TessSunBillboard(rgp.additiveMaterial, SUN_QUERY_SIZE / (float)gfxCmdBufSourceState.renderTargetWidth,
        SUN_QUERY_SIZE / (float)gfxCmdBufSourceState.renderTargetHeight, 0xFF000000);
    if (!isInView)
    {
        flare->lastVisibility = 0.0f;
        return;
    }
    flare->query[next]->Issue(D3DISSUE_BEGIN);
    RB_EndTessSurface();
    flare->query[next]->Issue(D3DISSUE_END);
    flare->queryIssued[next] = true;
}

// A square on the sky, endlessly far away. jb_mp_s: 0x1038AAB0
static void RB_DrawSunSprite(const sunflare_t &sun)
{
    if (!sun.spriteMaterial)
        return;
    RB_Set3D();
    RB_SetTessTechnique(sun.spriteMaterial, TECHNIQUE_UNLIT);
    RB_CheckTessOverflow(4, 6);
    const float *position = sun.sunFxPosition;
    const float scale = sun.spriteSize / 640.0f;
    float side[3] = { position[1], -position[0], 0.0f };
    if (position[2] * position[2] > 0.99f)
    {
        side[0] = 1.0f;
        side[1] = 0.0f;
    }
    float right[3], up[3];
    Cross3(position, side, right);
    Normalize3(right);
    for (float &value : right)
        value *= scale;
    Cross3(right, position, up);
    static const float corners[4][4] = { { 1, 1, 0, 0 }, { 1, -1, 1, 0 }, { -1, -1, 1, 1 }, { -1, 1, 0, 1 } }; // right, up, s, t
    static const uint16_t quad[6] = { 3, 0, 2, 2, 0, 1 };
    for (int32_t i = 0; i < 6; ++i)
        tess.indices[tess.indexCount++] = (uint16_t)(tess.vertexCount + quad[i]);
    for (const float(&corner)[4] : corners)
    {
        float xyz[3];
        for (int32_t k = 0; k < 3; ++k)
            xyz[k] = position[k] + corner[0] * right[k] + corner[1] * up[k];
        RB_SetTessVertex(&tess.verts[tess.vertexCount++], xyz[0], xyz[1], xyz[2], 0.0f, COLOR_WHITE, corner[2], corner[3]);
    }
    RB_EndTessSurface();
}

// The 3D view is set, the scene is bound.
void RB_DrawSun(const GfxViewInfo *viewInfo)
{
    if (!rdv.r_drawSun.current.enabled || !viewInfo->drawSun)
        return;
    const sunflare_t &sun = RB_GetSceneFrame(gfxCmdBufSourceState.input.data).world->sun;
    SunFlareDynamic &flare = s_sunFlares[viewInfo->viewIndex];
    RB_UpdateSunVisibility(&flare);
    flare.lastDot = Dot3(sun.sunFxPosition, viewInfo->viewParms.axis[0]);
    if (flare.lastDot > 0.0f)
        RB_DrawSunSprite(sun);
    RB_EndSurfaceIfNeeded();
}

// 0 below low, 1 above high.
static float GetFraction(float value, float low, float high)
{
    if (value <= low)
        return 0.0f;
    return value < high ? (value - low) / (high - low) : 1.0f;
}

// Inlined in 0x1038A070.
static float R_UpdateOverTime(float current, float goal, int32_t fadeInTime, int32_t fadeOutTime, int32_t frameTime)
{
    if (goal > current)
        return fadeInTime > 0 ? std::min(current + (float)frameTime / (float)fadeInTime, goal) : goal;
    if (goal < current)
        return fadeOutTime > 0 ? std::max(current - (float)frameTime / (float)fadeOutTime, goal) : goal;
    return current;
}

static void RB_DrawSunFlare(SunFlareDynamic *flare, const sunflare_t &sun, int32_t frameTime)
{
    if (!sun.flareMaterial || flare->lastDot <= sun.flareMinDot)
        return;
    const float fraction = GetFraction(flare->lastDot, sun.flareMinDot, sun.flareMaxDot);
    const float size = sun.flareMaxSize * fraction + sun.flareMinSize;
    flare->flareIntensity = R_UpdateOverTime(flare->flareIntensity, flare->lastVisibility, sun.flareFadeInTime, sun.flareFadeOutTime, frameTime);
    const float alpha = flare->flareIntensity * sun.flareMaxAlpha * fraction;
    const float color[4] = { alpha, alpha, alpha, 1.0f };
    RB_TessSunBillboard(sun.flareMaterial, size / 640.0f, size / 480.0f, R_ConvertColorToBytes(color));
    RB_EndSurfaceIfNeeded();
}

// jb_mp_s: 0x1038A070
static void RB_DrawBlindAndGlare(SunFlareDynamic *flare, const sunflare_t &sun, int32_t frameTime)
{
    const float dot = Dot3(sun.sunFxPosition, gfxCmdBufSourceState.viewParms3D->axis[0]);
    float blind = 0.0f, glare = 0.0f;
    if (sun.blindMaxDarken > 0.0f)
    {
        const float goal = flare->lastVisibility * GetFraction(dot, sun.blindMinDot, sun.blindMaxDot);
        flare->currentBlind = R_UpdateOverTime(flare->currentBlind, goal, sun.blindFadeInTime, sun.blindFadeOutTime, frameTime);
        blind = flare->currentBlind * sun.blindMaxDarken;
    }
    if (sun.glareMaxLighten > 0.0f)
    {
        const float goal = flare->lastVisibility * GetFraction(dot, sun.glareMinDot, sun.glareMaxDot);
        flare->currentGlare = R_UpdateOverTime(flare->currentGlare, goal, sun.glareFadeInTime, sun.glareFadeOutTime, frameTime);
        glare = flare->currentGlare * sun.glareMaxLighten;
    }
    const float color[4] = { glare, glare, glare, blind };
    RB_DrawFullScreenColoredQuad(rgp.glareBlindMaterial, 0.0f, 0.0f, 1.0f, 1.0f, R_ConvertColorToBytes(color));
}

void RB_DrawSunPostEffects(const GfxViewInfo *viewInfo)
{
    SunFlareDynamic &flare = s_sunFlares[viewInfo->viewIndex];
    const int32_t time = viewInfo->sceneDef.time;
    const int32_t frameTime = flare.lastTime && flare.lastTime <= time ? time - flare.lastTime : 10;
    flare.lastTime = time;
    if (!rdv.r_drawSun.current.enabled || !viewInfo->drawSun)
        return;
    const sunflare_t &sun = RB_GetSceneFrame(gfxCmdBufSourceState.input.data).world->sun;
    RB_DrawSunFlare(&flare, sun, frameTime);
    RB_DrawBlindAndGlare(&flare, sun, frameTime);
}

} // namespace qos
