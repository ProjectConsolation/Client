// The passes of a frame, in the order of the DLL (0x10373F20). docs/SCENE.md has the list.

#include "r_scene_local.h"

#include <algorithm>

namespace qos
{

constexpr int32_t MAX_PASS_STATS = 32;
static GfxScenePassStats s_stats[MAX_PASS_STATS];
static int32_t s_statCount;

int32_t RB_GetScenePassStats(const GfxScenePassStats **stats)
{
    *stats = s_stats;
    return s_statCount;
}

// Passes of the same name (of several views or lights) are counted as one.
static GfxScenePassStats *GetStats(const char *name)
{
    for (int32_t i = 0; i < s_statCount; ++i)
        if (!strcmp(s_stats[i].name, name))
            return &s_stats[i];
    if (s_statCount < MAX_PASS_STATS)
        ++s_statCount;
    GfxScenePassStats *stats = &s_stats[s_statCount - 1];
    *stats = { name, 0, 0, 0, 0 };
    return stats;
}

struct ScenePass
{
    const GfxViewInfo *viewInfo;
    const GfxViewParms *viewParms;
    GfxViewport viewport;
    GfxRenderTargetId target;
    bool isCamera;
};

static ScenePass GetCameraPass(const GfxViewInfo &viewInfo, GfxRenderTargetId target)
{
    return { &viewInfo, &viewInfo.viewParms, viewInfo.sceneViewport, target, true };
}

// Each pass has a state of its own, made from the constants and images of the frame.
// jb_mp_s: 0x10371450
template <typename SetupFn, typename DrawFn>
static void RB_DrawPass(const ScenePass &pass, SetupFn setup, DrawFn draw)
{
    static GfxCmdBufSourceState source; // only the back end's thread comes here
    static GfxCmdBufState state;
    RB_EndSurfaceIfNeeded();
    R_InitCmdBufSourceState(&source, &gfxCmdBufSourceState.input, pass.isCamera);
    source.shadowableLightIndex = -1;
    R_SetCodeConstant(&source, CONST_SRC_CODE_DEPTH_FROM_CLIP, 0.0f, 0.0f, 0.0f, 1.0f);
    R_SetRenderTargetSize(&source, pass.target);
    source.viewportBehavior = GFX_USE_VIEWPORT_FOR_VIEW;
    source.sceneViewport = pass.viewport;
    R_SetViewParmsForScene(&source, &pass.viewInfo->sceneDef, pass.viewParms);
    R_SetViewportValues(&source, pass.viewport.x, pass.viewport.y, pass.viewport.width, pass.viewport.height);
    setup(&source);

    state.source = &source;
    state.prim.device = dx.device;
    R_InitCmdBufState(&state);
    R_UnbindAllImages(&state);
    R_SetRenderTarget(&state, pass.target);
    draw(GfxCmdBufContext{ &source, &state });
    R_UnbindAllImages(&state);

    // The shared state no longer knows what the device has.
    R_InitCmdBufState(&gfxCmdBufState);
    R_UnbindAllImages(&gfxCmdBufState);
}

static void SetScissor(const RECT *rect)
{
    dx.device->SetRenderState(D3DRS_SCISSORTESTENABLE, rect != nullptr);
    if (rect)
        dx.device->SetScissorRect(rect);
}

// ---- constants of the frame ----

// jb_mp_s: 0x103711C0
static void RB_SetSunConstants(GfxCmdBufSourceState *source, const GfxLight &sun)
{
    const float specular = rdv.r_specularColorScale.current.value;
    R_UpdateCodeConstant(source, CONST_SRC_CODE_SUN_POSITION, sun.dir[0], sun.dir[1], sun.dir[2], sun.origin[0]);
    R_UpdateCodeConstant(source, CONST_SRC_CODE_SUN_DIFFUSE, sun.color[0], sun.color[1], sun.color[2], 1.0f);
    R_UpdateCodeConstant(source, CONST_SRC_CODE_SUN_SPECULAR, sun.color[0] * specular, sun.color[1] * specular, sun.color[2] * specular, 1.0f);
}

// jb_mp_s: 0x1044FBB0
static void RB_SetFogConstants(GfxCmdBufSourceState *source, const GfxFog &fog)
{
    if (!rdv.r_fog.current.enabled)
    {
        R_UpdateCodeConstant(source, CONST_SRC_CODE_FOG, 0.0f, 1.0f, 0.0f, 0.0f);
        return;
    }
    constexpr float toFloat = 1.0f / 255.0f;
    R_UpdateCodeConstant(source, CONST_SRC_CODE_FOG_COLOR, fog.color[2] * toFloat, fog.color[1] * toFloat, fog.color[0] * toFloat,
        fog.color[3] * toFloat);
    R_UpdateCodeConstant(source, CONST_SRC_CODE_FOG, fog.maxFog, 1.0f - fog.maxFog, -fog.density, fog.fogStart * fog.density);
}

// Of the passes that see the scene with its shadows. (In 0x10372D60, 0x10372BA0)
static void RB_SetCameraConstants(GfxCmdBufSourceState *source, const GfxViewInfo &viewInfo)
{
    RB_SetupModelLightingConstants(source);
    if (viewInfo.useShadowMaps)
        RB_SetSunShadowConstants(source, viewInfo.sunShadow, false);
    R_UpdateCodeConstant(source, CONST_SRC_CODE_SPOT_SHADOWMAP_PIXEL_SIZE, 1.0f / 512.0f, 1.0f / 2048.0f, 512.0f, 2048.0f);
}

// ---- shadow maps ----

struct ShadowMapPass
{
    const char *name;
    uint16_t polygonOffset; // which dvars R_SetState1 takes
    float bias;             // already scaled by the projection for the sun
    float slopeScale;
    bool clear;
    const RECT *scissor;
};

// jb_mp_s: 0x103650F0, 0x10451710
static void RB_DrawShadowMap(const ScenePass &pass, const GfxDrawSurfListInfo &info, const ShadowMapPass &map)
{
    // The colour is only seen in maps that keep depth as a colour.
    // 0x104BA808
    static const float farColor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    const auto setup = [&](GfxCmdBufSourceState *source) {
        // Shader model 2 with colour maps has no slope.
        const bool isColor = rdv.r_rendererInUse.current.integer == GFX_RENDERER_SHADER_2
            && gfxMetrics.shadowmapBuildTechType == TECHNIQUE_BUILD_SHADOWMAP_COLOR;
        R_UpdateCodeConstant(source, CONST_SRC_CODE_SHADOWMAP_POLYGON_OFFSET, isColor ? map.bias : map.bias * 0.25f,
            isColor ? 0.0f : map.slopeScale, 0.0f, 0.0f);
    };
    RB_DrawPass(pass, setup, [&](const GfxCmdBufContext &context) {
        context.state->shadowmapPolygonOffset = map.polygonOffset;
        if (map.clear)
            R_ClearScreen(dx.device, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, farColor, 1.0f, 0);
        if (map.scissor)
            SetScissor(map.scissor);
        if (info.drawSurfCount)
            RB_DrawSurfs(context, info, true, GetStats(map.name));
        if (map.scissor)
            SetScissor(nullptr);
    });
}

// jb_mp_s: 0x10365240, 0x10364570
static void RB_DrawSunShadowMaps(const GfxViewInfo &viewInfo)
{
    const GfxSunShadow &shadow = viewInfo.sunShadow;
    for (int32_t i = 0; i < SUN_SHADOW_PARTITION_COUNT; ++i)
    {
        const GfxSunShadowPartition &partition = shadow.partition[i];
        const int32_t top = i * SUN_SHADOW_MAP_SIZE;
        const ScenePass pass = { &viewInfo, &partition.viewParms, { 0, top, SUN_SHADOW_MAP_SIZE, SUN_SHADOW_MAP_SIZE },
            R_RENDERTARGET_SHADOWMAP_SUN, false };
        const RECT scissor = { 0, top, shadow.width, top + shadow.height };
        const float zScale = partition.viewParms.projectionMatrix.m[2][2];
        RB_DrawShadowMap(pass, partition.info,
            { "sun shadow", 0, rdv.sm_polygonOffsetBias.current.value * zScale, rdv.sm_polygonOffsetScale.current.value, i == 0, &scissor });
    }
    const GfxSunShadowPartition &player = viewInfo.playerSunShadow.partition[0];
    if (!player.info.drawSurfs)
        return;
    const ScenePass pass = { &viewInfo, &player.viewParms, { 0, 0, PLAYER_SHADOW_MAP_SIZE, PLAYER_SHADOW_MAP_SIZE },
        R_RENDERTARGET_SHADOWMAP_PLAYERSUN, false };
    RB_DrawShadowMap(pass, player.info,
        { "player sun shadow", 2, rdv.sm_playerPolygonOffsetBias.current.value * player.viewParms.projectionMatrix.m[2][2],
            rdv.sm_playerPolygonOffsetScale.current.value, true, nullptr });
}

// jb_mp_s: 0x104518D0
static void RB_DrawSpotShadowMaps(const GfxViewInfo &viewInfo)
{
    if (viewInfo.hasPlayerSpotShadow)
    {
        const GfxSpotShadow &shadow = viewInfo.playerSpotShadow;
        const ScenePass pass = { &viewInfo, &shadow.viewParms, { 0, 0, PLAYER_SHADOW_MAP_SIZE, PLAYER_SHADOW_MAP_SIZE },
            R_RENDERTARGET_SHADOWMAP_PLAYERSUN, false };
        RB_DrawShadowMap(pass, shadow.info,
            { "player spot shadow", 3, rdv.smspot_playerPolygonOffsetBias.current.value,
                rdv.smspot_playerPolygonOffsetScale.current.value, true, nullptr });
    }
    for (int32_t i = 0; i < viewInfo.spotShadowCount; ++i)
    {
        const GfxSpotShadow &shadow = viewInfo.spotShadows[i];
        const ScenePass pass = { &viewInfo, &shadow.viewParms, { 0, i * SPOT_SHADOW_MAP_SIZE, SPOT_SHADOW_MAP_SIZE, SPOT_SHADOW_MAP_SIZE },
            R_RENDERTARGET_SHADOWMAP_SPOT, false };
        RB_DrawShadowMap(pass, shadow.info,
            { "spot shadow", 1, rdv.smspot_polygonOffsetBias.current.value, rdv.smspot_polygonOffsetScale.current.value, i == 0, nullptr });
    }
}

// ---- the scene ----

static bool RB_HasFloatZ()
{
    return rdv.r_zFeather.current.enabled && gfxRenderTargets[R_RENDERTARGET_FLOAT_Z].surface.color;
}

// Fog hides what is far away, so its colour is behind everything. jb_mp_s: 0x103716E0, 0x103717B0
static void RB_ClearSceneTarget()
{
    const GfxFog &fog = g_fogs[FOG_INDEX_CURRENT];
    float color[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    if (fog.density != 0.0f)
    {
        constexpr float toFloat = 1.0f / 255.0f;
        for (int32_t i = 0; i < 3; ++i)
            color[i] = fog.color[2 - i] * toFloat;
    }
    else
    {
        Copy3(rdv.r_clearColor.current.vector, color);
    }
    R_ClearScreen(dx.device, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, color, 1.0f, 0);
}

static void RB_SetSceneViewport(const GfxViewInfo &viewInfo)
{
    const GfxViewport &viewport = viewInfo.sceneViewport;
    R_SetViewportValues(&gfxCmdBufSourceState, viewport.x, viewport.y, viewport.width, viewport.height);
}

// The distance of what the camera sees, for soft particles and depth of field.
// SUQOS: DEVIATION - without that target the DLL still draws the depth alone with r_zPrePassEnable, and then clears it
// again before the scene (0x10371880); that is left out.
// jb_mp_s: 0x1045AD70, 0x1045AB80
static void RB_DrawFloatZ(const GfxViewInfo &viewInfo, GfxRenderTargetId target = R_RENDERTARGET_FLOAT_Z)
{
    RB_SetSceneViewport(viewInfo);
    RB_SetRenderTarget(target);
    static const float black[4] = {};
    if (!viewInfo.viewIndex)
        R_ClearScreen(dx.device, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, black, 1.0f, 0);
    RB_DrawFullScreenColoredQuad(rgp.shadowClearMaterial, 0.0f, 0.0f, 1.0f, 1.0f, COLOR_WHITE);
    const auto setup = [&](GfxCmdBufSourceState *source) { RB_SetCameraConstants(source, viewInfo); };
    RB_DrawPass(GetCameraPass(viewInfo, target), setup, [&](const GfxCmdBufContext &context) {
        for (const GfxDrawSurfListInfo *list : { &viewInfo.litInfo, &viewInfo.resolvedInfo })
        {
            GfxDrawSurfListInfo info = *list;
            info.baseTechType = TECHNIQUE_BUILD_FLOAT_Z;
            RB_DrawSurfs(context, info, false, GetStats("float z"));
        }
    });
}

// The edges of what was drawn. 2: also of what is behind something. jb_mp_s: 0x10371AA0
static void RB_ShowTris(const GfxCmdBufContext &context, const GfxDrawSurfListInfo &info)
{
    const int32_t mode = rdv.r_showTris.current.integer;
    if (!mode)
        return;
    static const float black[4] = {};
    if (mode & 2)
        R_ClearScreen(dx.device, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, black, 1.0f, 0);
    GfxDrawSurfListInfo edges = info;
    edges.baseTechType = TECHNIQUE_WIREFRAME_SOLID;
    RB_DrawSurfs(context, edges, true, GetStats("edges"));
}

// jb_mp_s: 0x10372D60, 0x10371B60
static void RB_DrawLit(const GfxViewInfo &viewInfo, const GfxDrawSurfListInfo &info, const char *name,
    GfxRenderTargetId target = R_RENDERTARGET_SCENE)
{
    if (!info.drawSurfCount)
        return;
    const auto setup = [&](GfxCmdBufSourceState *source) { RB_SetCameraConstants(source, viewInfo); };
    RB_DrawPass(GetCameraPass(viewInfo, target), setup, [&](const GfxCmdBufContext &context) {
        const int32_t drawn = RB_DrawSurfs(context, info, false, GetStats(name));
        if (drawn < info.drawSurfCount)
        {
            // What fades: its depth first, so that it is not seen through itself.
            GfxDrawSurfListInfo fading = info;
            fading.drawSurfs += drawn;
            fading.drawSurfCount -= drawn;
            fading.baseTechType = TECHNIQUE_DEPTH_PREPASS;
            RB_DrawSurfs(context, fading, true, GetStats("fading depth"));
            fading.baseTechType = info.baseTechType;
            RB_DrawSurfs(context, fading, true, GetStats("fading"));
        }
        RB_ShowTris(context, info);
    });
}

struct GfxLightRect
{
    float x, y, width, height; // in the view
    RECT scissor;              // in the target
};

// The part of the target that a light reaches; false: none. From the points where lines from the eye touch the sphere of
// the light, above, below and beside its middle. A side stays the one of the view when its point is not in view.
// jb_mp_s: 0x10371D10
static bool RB_GetLightRect(const GfxViewInfo &viewInfo, const GfxLight &light, GfxLightRect *rect)
{
    const GfxViewParms &view = viewInfo.viewParms;
    const auto &m = view.viewProjectionMatrix.m;
    float sides[4] = { 1.0f, -1.0f, 1.0f, -1.0f }; // right, left, top, bottom
    const float toLight[3] = { light.origin[0] - view.origin[0], light.origin[1] - view.origin[1], light.origin[2] - view.origin[2] };
    const float distSq = Dot3(toLight, toLight);
    const float tangentSq = (float)(distSq - (double)light.radius * light.radius);
    if (tangentSq > 1.0f) // else the eye is in the light
    {
        const float offset = (float)((double)sqrtf(tangentSq) * sqrtf(distSq) / light.radius);
        for (int32_t i = 0; i < 4; ++i)
        {
            const float sign = i & 1 ? -1.0f : 1.0f;
            const float *axis = view.axis[2 - (i >> 1)];
            const float signedAxis[3] = { axis[0] * sign, axis[1] * sign, axis[2] * sign };
            float across[3];
            Cross3(signedAxis, toLight, across);
            Normalize3(across);
            float point[3];
            for (int32_t k = 0; k < 3; ++k)
                point[k] = view.origin[k] - across[k] * offset - light.origin[k];
            Normalize3(point);
            for (int32_t k = 0; k < 3; ++k)
                point[k] = point[k] * light.radius + light.origin[k];
            const float *plane = viewInfo.frustumPlanes[i];
            if (Dot3(plane, point) + plane[3] <= 0.0f)
                continue;
            const int32_t column = i >> 1;
            const float w = point[0] * m[0][3] + point[1] * m[1][3] + point[2] * m[2][3] + m[3][3];
            if (w > 0.0f)
                sides[i] = std::clamp((point[0] * m[0][column] + point[1] * m[1][column] + point[2] * m[2][column] + m[3][column]) / w,
                    -1.0f, 1.0f);
        }
    }
    const GfxViewport &viewport = viewInfo.sceneViewport;
    const float halfWidth = (float)(viewport.width >> 1), halfHeight = (float)(viewport.height >> 1);
    rect->x = (sides[1] + 1.0f) * halfWidth;
    rect->y = (1.0f - sides[2]) * halfHeight;
    rect->width = (sides[0] - sides[1]) * halfWidth;
    rect->height = (sides[2] - sides[3]) * halfHeight;
    rect->scissor.left = viewport.x + (LONG)floorf(rect->x);
    rect->scissor.top = viewport.y + (LONG)floorf(rect->y);
    rect->scissor.right = viewport.x + (LONG)ceilf((sides[0] + 1.0f) * halfWidth);
    rect->scissor.bottom = viewport.y + (LONG)ceilf((1.0f - sides[3]) * halfHeight);
    return rect->scissor.left < rect->scissor.right && rect->scissor.top < rect->scissor.bottom;
}

// Adds a light to the scene. The alpha of the target keeps what has been lit. jb_mp_s: 0x10371D10, 0x10371910
static void RB_DrawPointLight(const GfxViewInfo &viewInfo, const GfxPointLightPass &light)
{
    GfxLightRect rect;
    if (!light.info.drawSurfCount || !RB_GetLightRect(viewInfo, light.light, &rect))
        return;
    RB_SetRenderTarget(R_RENDERTARGET_SCENE);
    RB_SetSceneViewport(viewInfo);
    RB_Set2D();
    RB_DrawStretchPic(rgp.clearAlphaStencilMaterial, rect.x, rect.y, rect.width, rect.height, 0.0f, 0.0f, 1.0f, 1.0f, COLOR_WHITE);
    RB_EndTessSurface();
    const auto setup = [&](GfxCmdBufSourceState *source) {
        RB_SetCameraConstants(source, viewInfo);
    };
    RB_DrawPass(GetCameraPass(viewInfo, R_RENDERTARGET_SCENE), setup, [&](const GfxCmdBufContext &context) {
        R_Set3D(context.source); // light positions are relative to its eye
        if (light.lightIndex)
            RB_SetShadowableLight(context.source, light.lightIndex, &viewInfo);
        else
            RB_SetLightConstants(context.source, light.light, true, 0.0f);
        SetScissor(&rect.scissor);
        RB_DrawSurfs(context, light.info, true, GetStats("dynamic lights"));
        SetScissor(nullptr);
    });
}

// What is on the screen so far becomes an image for the surfaces that bend it. Those are not drawn without.
static bool RB_ResolvePostSun()
{
    const GfxRenderTarget &resolved = gfxRenderTargets[R_RENDERTARGET_RESOLVED_POST_SUN];
    if (!rdv.r_distortion.current.enabled || !resolved.image)
        return false;
    RB_SetRenderTarget(R_RENDERTARGET_SCENE);
    R_CopyRenderTargetToImage(&gfxCmdBufState, resolved.image);
    gfxCmdBufSourceState.input.codeImages[TEXTURE_SRC_CODE_RESOLVED_POST_SUN].image = resolved.image;
    return true;
}

// jb_mp_s: 0x10372AB0, 0x10371C40
static void RB_DrawEmissive(const GfxViewInfo &viewInfo)
{
    if (!viewInfo.emissiveInfo.drawSurfCount)
        return;
    const auto setup = [&](GfxCmdBufSourceState *source) { RB_SetCameraConstants(source, viewInfo); };
    RB_DrawPass(GetCameraPass(viewInfo, R_RENDERTARGET_SCENE), setup, [&](const GfxCmdBufContext &context) {
        RB_DrawSurfs(context, viewInfo.emissiveInfo, true, GetStats("emissive"));
        RB_ShowTris(context, viewInfo.emissiveInfo);
    });
}

static uint32_t GetCameraFlags(const GfxViewInfo &viewInfo)
{
    uint32_t flags = 0;
    memcpy(&flags, &viewInfo.viewParms.unknown_1F8[1], sizeof(flags));
    return flags;
}

// jb_mp_s: 0x10375050, 0x10373F20, 0x103738B0
void RB_Draw3D(const GfxBackEndData *data)
{
    s_statCount = 0;
    const GfxSceneFrame &frame = RB_GetSceneFrame(data);
    GfxCmdBufSourceState *source = &gfxCmdBufSourceState;
    GfxCodeImage *images = source->input.codeImages;
    images[TEXTURE_SRC_CODE_RESOLVED_POST_SUN].image = nullptr;
    images[TEXTURE_SRC_CODE_RESOLVED_SCENE].image = nullptr;
    if (!frame.viewInfoCount || !frame.world)
        return;
    RB_InitSceneBuffers();
    RB_UploadModelLighting(frame);
    RB_UploadSceneVertices(frame);

    const bool isStandard = g_drawMethod.drawScene == GfxDrawMethod::STANDARD;
    RB_SetupModelLightingConstants(source);
    RB_SetSunConstants(source, frame.sunLight);
    RB_SetFogConstants(source, frame.fog);
    R_SetCodeConstant(source, CONST_SRC_CODE_MATERIAL_COLOR, 1.0f, 1.0f, 1.0f, 1.0f);
    images[TEXTURE_SRC_CODE_SHADOWMAP_SUN].image = gfxRenderTargets[R_RENDERTARGET_SHADOWMAP_SUN].image;
    images[TEXTURE_SRC_CODE_SHADOWMAP_SPOT].image = gfxRenderTargets[R_RENDERTARGET_SHADOWMAP_SPOT].image;

    if (gfxRenderTargets[R_RENDERTARGET_TEXTURE_MOBILE_PHONE_SCREEN].surface.color)
    {
        RB_SetRenderTarget(R_RENDERTARGET_TEXTURE_MOBILE_PHONE_SCREEN);
        RB_ClearSceneTarget();
    }

    bool hasVideoCam = false;
    for (int32_t i = 0; i < frame.viewInfoCount; ++i)
    {
        if ((GetCameraFlags(frame.viewInfos[i]) & 0xF) == 1)
        {
            hasVideoCam = true;
            break;
        }
    }
    if (hasVideoCam)
    {
        if (gfxRenderTargets[R_RENDERTARGET_TEXTURE_VIDEO_CAMERA_MIRROR].surface.color)
        {
            RB_SetRenderTarget(R_RENDERTARGET_TEXTURE_VIDEO_CAMERA_MIRROR);
            RB_ClearSceneTarget();
            for (int32_t i = 0; i < frame.viewInfoCount; ++i)
            {
                const GfxViewInfo &viewInfo = frame.viewInfos[i];
                const uint32_t flags = GetCameraFlags(viewInfo);
                if ((flags & 0xF) != 1 || (flags & 0x30) != 0x20)
                    continue;
                dx.device->SetRenderState(D3DRS_CLIPPLANEENABLE, D3DCLIPPLANE0);
                dx.device->SetClipPlane(0, viewInfo.viewParms.unknown_140);
                RB_DrawLit(viewInfo, viewInfo.litInfo, "video camera mirror", R_RENDERTARGET_TEXTURE_VIDEO_CAMERA_MIRROR);
                dx.device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
            }
        }
        if (gfxRenderTargets[R_RENDERTARGET_TEXTURE_VIDEO_CAMERA].surface.color)
        {
            const bool hasCamFloatZ = isStandard && rdv.r_zFeather.current.enabled
                && gfxRenderTargets[R_RENDERTARGET_TEXTURE_VIDEO_CAMERA_FLOATZ].surface.color;
            for (int32_t i = 0; i < frame.viewInfoCount; ++i)
            {
                const GfxViewInfo &viewInfo = frame.viewInfos[i];
                const uint32_t flags = GetCameraFlags(viewInfo);
                if ((flags & 0xF) != 1 || (flags & 0x30) == 0x20)
                    continue;
                images[TEXTURE_SRC_CODE_FLOATZ].image = hasCamFloatZ
                    ? gfxRenderTargets[R_RENDERTARGET_TEXTURE_VIDEO_CAMERA_FLOATZ].image
                    : rgp.whiteImage;
                if (hasCamFloatZ)
                    RB_DrawFloatZ(viewInfo, R_RENDERTARGET_TEXTURE_VIDEO_CAMERA_FLOATZ);
                RB_SetRenderTarget(R_RENDERTARGET_TEXTURE_VIDEO_CAMERA);
                RB_SetSceneViewport(viewInfo);
                RB_ClearSceneTarget();
                RB_DrawLit(viewInfo, viewInfo.litInfo, "video camera lit", R_RENDERTARGET_TEXTURE_VIDEO_CAMERA);
                RB_DrawLit(viewInfo, viewInfo.resolvedInfo, "video camera resolved", R_RENDERTARGET_TEXTURE_VIDEO_CAMERA);
            }
        }
    }

    const uint32_t sun = frame.world->sunPrimaryLightIndex;
    bool isResolved = false;
    bool clearedScene = false;
    for (int32_t i = 0; i < frame.viewInfoCount; ++i)
    {
        const GfxViewInfo &viewInfo = frame.viewInfos[i];
        const uint32_t flags = GetCameraFlags(viewInfo);
        if ((flags & 0xF) != 0 || (flags & 0x30) == 0x20)
            continue;
        const bool hasFloatZ = isStandard && RB_HasFloatZ();
        images[TEXTURE_SRC_CODE_RESOLVED_POST_SUN].image = nullptr;
        if (viewInfo.useShadowMaps)
        {
            if (sun && BitTest(frame.lightHasShadowMap, sun))
                RB_DrawSunShadowMaps(viewInfo);
            RB_DrawSpotShadowMaps(viewInfo);
        }
        images[TEXTURE_SRC_CODE_FLOATZ].image = hasFloatZ ? gfxRenderTargets[R_RENDERTARGET_FLOAT_Z].image : rgp.whiteImage;
        if (hasFloatZ)
            RB_DrawFloatZ(viewInfo);

        RB_SetRenderTarget(R_RENDERTARGET_SCENE);
        RB_SetSceneViewport(viewInfo);
        if (!clearedScene)
        {
            RB_ClearSceneTarget();
            clearedScene = true;
        }
        RB_DrawLit(viewInfo, viewInfo.litInfo, "lit");
        if (viewInfo.resolvedInfo.drawSurfCount)
        {
            RB_ResolvePostSun();
            RB_DrawLit(viewInfo, viewInfo.resolvedInfo, "lit, reads the scene");
        }

        RB_SetRenderTarget(R_RENDERTARGET_SCENE);
        R_SetViewParmsForScene(source, &viewInfo.sceneDef, &viewInfo.viewParms);
        RB_SetSceneViewport(viewInfo);
        if (rdv.r_drawSun.current.enabled)
            RB_DrawSun(&viewInfo);
        for (int32_t light = 0; light < viewInfo.pointLightCount; ++light)
            RB_DrawPointLight(viewInfo, viewInfo.pointLights[light]);
        // Both copies are made whether anything reads them or not.
        if (viewInfo.isFullDisplay)
            RB_ResolvePostSun();
        RB_DrawEmissive(viewInfo);
        isResolved = viewInfo.isFullDisplay && RB_ResolvePostSun();
    }

    for (int32_t i = 0; i < frame.viewInfoCount; ++i)
    {
        const GfxViewInfo &viewInfo = frame.viewInfos[i];
        const uint32_t flags = GetCameraFlags(viewInfo);
        if ((flags & 0xF) != 0 || (flags & 0x30) == 0x20)
            continue;
        RB_SetRenderTarget(R_RENDERTARGET_SCENE);
        R_SetViewParmsForScene(source, &viewInfo.sceneDef, &viewInfo.viewParms);
        RB_SetSceneViewport(viewInfo);
        // The first effect reads the copy that was made last; both images are the same target.
        // SUQOS: DEVIATION - the DLL takes the image even when r_distortion 0 kept it from being made, and shows an old frame.
        images[TEXTURE_SRC_CODE_RESOLVED_SCENE].image = isResolved && i == 0 ? gfxRenderTargets[R_RENDERTARGET_RESOLVED_SCENE].image : nullptr;
        if (isStandard)
        {
            if (viewInfo.isFullDisplay)
                RB_DrawPostEffects(&viewInfo);
            else
                RB_DrawFilmOnly(&viewInfo);
            RB_DrawSunPostEffects(&viewInfo);
        }
        RB_FinishView(&viewInfo);
    }
    if (isStandard && frame.viewInfos[0].useShadowMaps)
        RB_DrawShadowMapOverlay(frame.viewInfos[0]);
    R_DrawDebugLines(dx.device);
    images[TEXTURE_SRC_CODE_RESOLVED_POST_SUN].image = nullptr;
    images[TEXTURE_SRC_CODE_RESOLVED_SCENE].image = nullptr;
    R_InitCmdBufState(&gfxCmdBufState);
    R_UnbindAllImages(&gfxCmdBufState);
}

} // namespace qos
