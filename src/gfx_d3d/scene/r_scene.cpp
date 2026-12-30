// Collects the scene of a frame and turns it into the lists that the back end draws.

#include "r_scene_local.h"

#include "../r_cinematic.h"
#include "r_marks.h"

#include "xanim/xanim_math.h"

#include <algorithm>
#include <cmath>

namespace qos
{

using anim_math::AnglesToQuat;

GfxScene scene;
GfxSceneHost g_sceneHost;
GfxDrawMethod g_drawMethod;
bool g_isLowQuality;
GfxFog g_fogs[FOG_INDEX_COUNT]; // 0x10E27550 on
static int32_t s_fogIndex;      // 0x10E275B0
static std::unique_ptr<GfxSceneFrame> s_frames[2];
static bool s_sceneIsReady;

GfxSceneFrame &R_GetSceneFrame()
{
    return *s_frames[frontEndDataOut->frameCount & 1];
}

const GfxSceneFrame &RB_GetSceneFrame(const GfxBackEndData *data)
{
    return *s_frames[data->frameCount & 1];
}

// ---- techniques by light ----

// jb_mp_s: 0x1039B020, 0x1039ABC0
void R_UpdateDrawMethod()
{
    const auto useOne = [](GfxDrawMethod::Scene drawScene, int32_t techType) {
        g_drawMethod.drawScene = drawScene;
        g_drawMethod.litTechType = techType;
        g_drawMethod.emissiveTechType = techType;
        memset(g_drawMethod.litTechTypes, techType, sizeof(g_drawMethod.litTechTypes));
    };
    if (rdv.r_fullbright.current.enabled)
        return useOne(GfxDrawMethod::FULLBRIGHT, TECHNIQUE_UNLIT);
    if (rdv.r_debugShader.current.integer)
        return useOne(GfxDrawMethod::DEBUG_SHADER, TECHNIQUE_DEBUG_BUMPMAP);
    g_drawMethod.drawScene = GfxDrawMethod::STANDARD;
    g_drawMethod.litTechType = TECHNIQUE_LIT;
    g_drawMethod.emissiveTechType = TECHNIQUE_EMISSIVE;
    // No light, sun, spot, omni; the last three with a shadow map.
    static const uint8_t techTypes[7] = { TECHNIQUE_LIT, TECHNIQUE_LIT_SUN, TECHNIQUE_LIT_SPOT, TECHNIQUE_LIT_OMNI,
        TECHNIQUE_LIT_SUN_SHADOW, TECHNIQUE_LIT_SPOT_SHADOW, TECHNIQUE_LIT_OMNI_SHADOW };
    for (int32_t type = 0; type < DRAWSURF_TYPE_COUNT; ++type)
    {
        for (int32_t light = 0; light < 7; ++light)
        {
            uint8_t *lods = g_drawMethod.litTechTypes[type][light];
            lods[0] = lods[1] = techTypes[light];
            if (type != SF_STATICMODEL_DYNAMIC && type != SF_XMODEL_DYNAMIC)
                lods[1] += TECHNIQUE_LIT_LOD - TECHNIQUE_LIT;
            if (type == SF_CODE_MESH || type == SF_PARTICLE_CLOUD)
                lods[0] = lods[1] = TECHNIQUE_LIT; // these are never lit
        }
    }
}

// ---- fog ----

void R_ClearFogs()
{
    memset(g_fogs, 0, sizeof(g_fogs));
    s_fogIndex = 0;
}

void R_SetFogFromServer(float start, uint8_t r, uint8_t g, uint8_t b, float density, float maxFog)
{
    g_fogs[FOG_INDEX_SERVER] = { 0, 0, { b, g, r, 255 }, start, density, maxFog };
}

void R_SwitchFog(int32_t fogIndex, int32_t startTime, int32_t transitionTime)
{
    s_fogIndex = fogIndex;
    if (g_fogs[FOG_INDEX_CURRENT].density == 0.0f)
    {
        g_fogs[FOG_INDEX_LAST] = g_fogs[fogIndex];
        transitionTime = 0;
    }
    else
    {
        g_fogs[FOG_INDEX_LAST] = g_fogs[FOG_INDEX_CURRENT];
    }
    g_fogs[FOG_INDEX_TARGET] = g_fogs[fogIndex];
    g_fogs[FOG_INDEX_TARGET].startTime = transitionTime ? startTime : 0;
    g_fogs[FOG_INDEX_TARGET].finishTime = transitionTime ? startTime + transitionTime : 0;
}

// jb_mp_s: 0x103C4120
static void R_UpdateFrameFog(int32_t time)
{
    const GfxFog &last = g_fogs[FOG_INDEX_LAST];
    const GfxFog &target = g_fogs[FOG_INDEX_TARGET];
    GfxFog &current = g_fogs[FOG_INDEX_CURRENT];
    if (time < target.finishTime)
    {
        const int32_t duration = std::max(target.finishTime - target.startTime, 1);
        const float fraction = std::min((float)(time - target.startTime) / (float)duration, 1.0f);
        const auto lerp = [fraction](float from, float to) { return (to - from) * fraction + from; };
        current.fogStart = lerp(last.fogStart, target.fogStart);
        current.density = lerp(last.density, target.density);
        current.maxFog = lerp(last.maxFog, target.maxFog);
        for (int32_t i = 0; i < 4; ++i)
            current.color[i] = (uint8_t)(int32_t)lerp(last.color[i], target.color[i]);
    }
    else
    {
        current = target;
    }
    R_GetSceneFrame().fog = s_fogIndex ? current : GfxFog{};
}

// ---- frames ----

void R_InitScene()
{
    for (std::unique_ptr<GfxSceneFrame> &frame : s_frames)
        if (!frame)
            frame = std::make_unique<GfxSceneFrame>();
    R_UpdateDrawMethod();
    R_InitModelLighting();
    RB_InitSceneBuffers();
    s_sceneIsReady = true;
    scene.playerEntity = -1;
    R_ClearFogs();
}

void R_ReleaseSceneDeviceObjects()
{
    RB_ReleaseSceneBuffers();
    RB_ReleaseSun();
}

void R_CreateSceneDeviceObjects()
{
    if (!s_sceneIsReady)
        return;
    RB_InitSceneBuffers();
    if (g_world)
        RB_InitSun();
}

void R_ShutdownScene()
{
    R_SyncRenderThread();
    R_UnloadWorld();
    R_ReleaseSceneDeviceObjects();
    R_ShutdownModelLighting();
    s_sceneIsReady = false;
    for (std::unique_ptr<GfxSceneFrame> &frame : s_frames)
        frame.reset();
}

void R_BeginSceneFrame()
{
    if (!s_sceneIsReady)
        return;
    GfxSceneFrame &frame = R_GetSceneFrame();
    if (frame.frameCount == frontEndDataOut->frameCount)
        return;
    const bool debugShaderChanged = R_CheckDvarModified(&rdv.r_debugShader);
    if (R_CheckDvarModified(&rdv.r_fullbright) || debugShaderChanged)
        R_UpdateDrawMethod();
    if (R_CheckDvarModified(&rdv.r_showMissingLightGrid))
        R_ResetModelLighting();
    R_UpdateSunLight();
    frame.frameCount = frontEndDataOut->frameCount;
    frame.world = g_world;
    memset(frame.lightHasShadowMap, 0, sizeof(frame.lightHasShadowMap));
    frame.viewInfoCount = 0;
    frame.drawSurfCount = 0;
    frame.primDrawSurfPos = 0;
    frame.modelSurfaceCount = 0;
    frame.bmodelSurfaceCount = 0;
    frame.bmodelPlacementCount = 0;
    frame.gfxEntCount = 1;
    frame.skinnedVertCount = 0;
    frame.codeMeshCount = 0;
    frame.codeMeshArgCount = 0;
    frame.codeMeshVertCount = 0;
    frame.codeMeshIndexCount = 0;
    frame.markMeshCount = 0;
    frame.markMeshVertCount = 0;
    frame.markMeshIndexCount = 0;
    frame.cloudCount = 0;
    frame.lightingPatches.clear();
    if (!g_world)
        return;
    R_SortWorldMaterials();
    R_ToggleModelLightingFrame();
}

void R_ClearScene(int32_t localClientNum)
{
    scene.localClientNum = localClientNum;
    for (std::vector<uint64_t> &list : scene.lists)
        list.clear();
    scene.dobjCount = 0;
    scene.modelCount = 0;
    scene.brushCount = 0;
    scene.lightCount = 0;
    scene.playerEntity = -1;
    memset(scene.litTechniqueLights, 0, sizeof(scene.litTechniqueLights));
    R_ClearDpvsScene();
}

// normalView: the player is not in cover. Players then throw no shadow into the shadow map of the player.
// jb_mp_s: 0x103A38D0
void R_SetCoverView(bool normalView)
{
    scene.hidesPlayersFromPlayerShadow = normalView;
}

// ---- adding to the scene ----

static bool CanAddToScene()
{
    return s_sceneIsReady && g_world && R_GetSceneFrame().frameCount == frontEndDataOut->frameCount;
}

void R_AddDObjToScene(DObj_s *obj, const GfxScenePose *pose, uint32_t entnum, uint32_t renderFxFlags,
    const float *lightingOrigin, float materialTime)
{
    if (!CanAddToScene() || !rdv.r_drawEntities.current.enabled)
        return;
    if (renderFxFlags & RF_FORCE_DOBJ || obj->tree || obj->numModels != 1 || DObjHasPlayer(obj))
    {
        if (scene.dobjCount >= MAX_SCENE_DOBJS)
            return;
        if (rdv.r_playerShadowEnable.current.enabled && obj->sceneFlags & DOBJ_SCENE_PLAYER)
            scene.playerEntity = scene.dobjCount;
        GfxSceneEntity &entity = scene.dobjs[scene.dobjCount++];
        entity = {};
        entity.obj = obj;
        entity.pose = pose->pose;
        entity.entnum = entnum;
        entity.renderFxFlags = renderFxFlags;
        Copy3(lightingOrigin, entity.lightingOrigin);
        Copy3(pose->origin, entity.origin);
        entity.radius = obj->radius;
        for (int32_t i = 0; i < 3; ++i)
        {
            entity.mins[i] = entity.origin[i] - entity.radius;
            entity.maxs[i] = entity.origin[i] + entity.radius;
        }
        entity.scale = 1.0f;
        entity.lightingHandle = pose->lightingHandle;
        entity.materialTime = materialTime;
        entity.firstSurface = -1;
        return;
    }
    if (scene.modelCount >= MAX_SCENE_MODELS)
        return;
    GfxSceneModel &model = scene.models[scene.modelCount++];
    model = {};
    model.model = obj->models[0];
    AnglesToQuat(pose->angles, model.placement.quat);
    Copy3(pose->origin, model.placement.origin);
    model.placement.scale = 1.0f;
    model.entnum = entnum;
    model.renderFxFlags = renderFxFlags;
    Copy3(lightingOrigin, model.lightingOrigin);
    model.lightingHandle = pose->lightingHandle;
    model.materialTime = materialTime;
    model.fadeAlpha = 1.0f;
    model.firstSurface = -1;
}

void R_FilterXModelIntoScene(XModel *model, const GfxScaledPlacement *placement, uint16_t *lightingHandle, uint32_t seenViews,
    float fadeAlpha)
{
    if (!CanAddToScene() || !rdv.r_drawXModels.current.enabled || scene.modelCount >= MAX_SCENE_MODELS)
        return;
    GfxSceneModel &out = scene.models[scene.modelCount++];
    out = {};
    out.model = model;
    out.placement = *placement;
    out.entnum = ENTITYNUM_NONE_SCENE;
    Copy3(placement->origin, out.lightingOrigin);
    out.lightingOrigin[2] += 4.0f;
    out.lightingHandle = lightingHandle;
    out.fadeAlpha = fadeAlpha;
    out.seenViews = seenViews;
    out.firstSurface = -1;
}

void R_AddBrushModelToScene(int32_t brushModel, uint32_t entnum, const float *origin, const float *angles)
{
    if (!CanAddToScene() || !rdv.r_drawEntities.current.enabled || !rdv.r_drawBModels.current.enabled)
        return;
    GfxSceneFrame &frame = R_GetSceneFrame();
    if (brushModel <= 0 || brushModel >= g_world->modelCount || !g_world->models[brushModel].surfaceCount
        || scene.brushCount >= MAX_SCENE_BRUSHES || frame.bmodelPlacementCount >= (int32_t)std::size(frame.bmodelPlacements))
        return;
    GfxScaledPlacement &placement = frame.bmodelPlacements[frame.bmodelPlacementCount++];
    AnglesToQuat(angles, placement.quat);
    Copy3(origin, placement.origin);
    placement.scale = 1.0f;
    GfxSceneBrush &brush = scene.brushes[scene.brushCount++];
    brush = {};
    brush.brushModel = brushModel;
    brush.entnum = entnum;
    brush.placement = &placement;
    const GfxBrushModel &model = g_world->models[brushModel];
    R_TransformBounds(placement, model.bounds[0], model.bounds[1], brush.mins, brush.maxs);
    brush.firstSurface = -1;
}

static GfxLight *R_AllocSceneLight(uint8_t type, const float *origin, float radius, const float *rgb)
{
    if (!CanAddToScene() || radius <= 0.0f || scene.lightCount >= MAX_SCENE_LIGHTS)
        return nullptr;
    GfxLight &light = scene.lights[scene.lightCount++];
    light = {};
    light.type = type;
    Copy3(rgb, light.color);
    Copy3(origin, light.origin);
    light.radius = radius;
    light.spotShadowIndex = 0xFFFFFFFF;
    light.def = rgp.dlightDef;
    return &light;
}

void R_AddOmniLightToScene(const float *origin, float radius, const float *rgb)
{
    R_AllocSceneLight(PRIMARY_LIGHT_OMNI, origin, radius, rgb);
}

void R_AddSpotLightToScene(const float *origin, const float *dir, float radius, const float *rgb)
{
    GfxLight *light = R_AllocSceneLight(PRIMARY_LIGHT_SPOT, origin, radius, rgb);
    if (!light)
        return;
    constexpr float halfDegrees = 0.008726646f;
    for (int32_t i = 0; i < 3; ++i)
        light->dir[i] = -dir[i];
    light->unknown_06 = 1;
    const float inner = rdv.r_spotLightHalfFovInner.current.value;
    const float outer = std::max(rdv.r_spotLightHalfFovOuter.current.value, inner + 0.1f);
    light->cosHalfFovInner = cosf(inner * halfDegrees);
    light->cosHalfFovOuter = cosf(outer * halfDegrees);
    light->canUseShadowMap = rdv.r_spotLightShadows.current.enabled;
}

// ---- effects ----

template <typename T, int32_t N>
static T *Reserve(T (&items)[N], int32_t *used, int32_t count)
{
    if (!CanAddToScene())
        return nullptr;
    if (*used + count > N)
    {
        *used = N; // no room any more in this frame, not even for something smaller, as in the DLL
        return nullptr;
    }
    T *result = &items[*used];
    *used += count;
    return result;
}

GfxPackedVertex *R_ReserveCodeMeshVerts(int32_t vertCount, uint16_t *baseVertex)
{
    GfxSceneFrame &frame = R_GetSceneFrame();
    *baseVertex = (uint16_t)frame.codeMeshVertCount;
    return Reserve(frame.codeMeshVerts, &frame.codeMeshVertCount, vertCount);
}

uint16_t *R_ReserveCodeMeshIndices(int32_t indexCount)
{
    return Reserve(R_GetSceneFrame().codeMeshIndices, &R_GetSceneFrame().codeMeshIndexCount, indexCount);
}

float (*R_ReserveCodeMeshArgs(int32_t argCount, uint32_t *argOffset))[4]
{
    GfxSceneFrame &frame = R_GetSceneFrame();
    *argOffset = frame.codeMeshArgCount;
    return Reserve(frame.codeMeshArgs, &frame.codeMeshArgCount, argCount);
}

// Which of the three lists for effects a material goes to: only the first is sorted. From 0x10152DA0, 0x10152E40 (marks)
static DrawSurfList GetEffectList(DrawSurfList first, const Material *material)
{
    return (DrawSurfList)(first + (material->sortKey == 48) + (material->sortKey == 24 ? 2 : 0));
}

static uint64_t MakeEffectKey(const Material *material, GfxSurfType type, uint32_t id)
{
    uint64_t key = R_GetDrawSurfKey(material->drawSurf);
    key = R_SetDrawSurfField(key, DRAWSURF_SURF_TYPE_SHIFT, 4, type);
    return R_SetDrawSurfField(key, DRAWSURF_OBJECT_ID_SHIFT, 16, id);
}

void R_AddCodeMeshDrawSurf(Material *material, const uint16_t *indices, uint32_t indexCount, uint32_t argOffset, uint32_t argCount,
    const char *)
{
    if (!Material_GetTechnique(material, g_drawMethod.emissiveTechType) || material->gameFlags & 2)
        return;
    GfxSceneFrame &frame = R_GetSceneFrame();
    GfxCodeMesh *mesh = Reserve(frame.codeMeshes, &frame.codeMeshCount, 1);
    if (!mesh)
        return;
    *mesh = { indexCount / 3, indices, (uint16_t)argOffset, (uint16_t)argCount };
    R_AddDrawSurf(GetEffectList(DRAW_SURF_FX_EMISSIVE, material), MakeEffectKey(material, SF_CODE_MESH, (uint32_t)(mesh - frame.codeMeshes)));
}

GfxParticleCloud *R_AddParticleCloudToScene(Material *material)
{
    if (!Material_GetTechnique(material, g_drawMethod.emissiveTechType))
        return nullptr;
    GfxSceneFrame &frame = R_GetSceneFrame();
    GfxParticleCloud *cloud = Reserve(frame.clouds, &frame.cloudCount, 1);
    if (cloud)
        R_AddDrawSurf(GetEffectList(DRAW_SURF_FX_EMISSIVE, material), MakeEffectKey(material, SF_PARTICLE_CLOUD, (uint32_t)(cloud - frame.clouds)));
    return cloud;
}

GfxMarkVertex *R_ReserveMarkMeshVerts(int32_t vertCount, uint16_t *baseVertex)
{
    GfxSceneFrame &frame = R_GetSceneFrame();
    *baseVertex = (uint16_t)frame.markMeshVertCount;
    return Reserve(frame.markMeshVerts, &frame.markMeshVertCount, vertCount);
}

uint16_t *R_ReserveMarkMeshIndices(int32_t indexCount)
{
    return Reserve(R_GetSceneFrame().markMeshIndices, &R_GetSceneFrame().markMeshIndexCount, indexCount);
}

void R_AddMarkMeshDrawSurf(Material *material, const GfxMarkContext &context, const uint16_t *indices, uint32_t indexCount)
{
    if (!Material_GetTechnique(material, g_drawMethod.litTechTypes[SF_MARK_MESH][0][0]))
        return;
    GfxSceneFrame &frame = R_GetSceneFrame();
    GfxMarkMesh *mesh = Reserve(frame.markMeshes, &frame.markMeshCount, 1);
    if (!mesh)
        return;
    *mesh = { indexCount / 3, indices, context.modelIndex, context.modelTypeAndSurf };
    uint64_t key = MakeEffectKey(material, SF_MARK_MESH, (uint32_t)(mesh - frame.markMeshes));
    key = R_SetDrawSurfField(key, DRAWSURF_CUSTOM_INDEX_SHIFT, 5, context.lmapIndex);
    key = R_SetDrawSurfField(key, DRAWSURF_REFLECTION_PROBE_SHIFT, 8, context.reflectionProbeIndex);
    key = R_SetDrawSurfField(key, DRAWSURF_PRIMARY_LIGHT_SHIFT, 8, context.primaryLightIndex);
    R_AddDrawSurf(GetEffectList(DRAW_SURF_FX_LIT, material), key);
}

// ---- views ----

void R_InitSceneView(GfxSceneView *view, int32_t width, int32_t height, float fovX)
{
    *view = {};
    view->width = width;
    view->height = height;
    // The field of view is across a picture of 4:3; a wider one shows more.
    const float tanHalfFov = tanf(fovX * 0.5f * 0.017453292f);
    view->tanHalfFovY = tanHalfFov * 0.75f;
    view->tanHalfFovX = view->tanHalfFovY * (float)width / (float)height;
    for (int32_t i = 0; i < 3; ++i)
        view->viewAxis[i][i] = 1.0f;
    view->film.colorTemp = 6500.0f;
    view->film.saturation = view->film.contrast = 1.0f;
    for (int32_t i = 0; i < 3; ++i)
        view->film.whiteLevel[i] = view->film.darkTint[i] = view->film.middleTint[i] = view->film.lightTint[i] = 1.0f;
    view->film.tintRange[1] = 0.25f;
    view->film.tintRange[2] = 0.75f;
    view->film.tintRange[3] = 1.0f;
}

void R_SetupViewProjectionMatrices(GfxViewParms *viewParms)
{
    MatrixMultiply44(viewParms->viewMatrix, viewParms->projectionMatrix, &viewParms->viewProjectionMatrix);
    MatrixInverse44(viewParms->viewProjectionMatrix, &viewParms->inverseViewProjectionMatrix);
    GfxMatrix transposed;
    MatrixTranspose44(viewParms->inverseViewProjectionMatrix, &transposed);
    memcpy(viewParms->inverseViewProjectionRows, transposed.m, sizeof(transposed.m));
}

// An endless projection; the factor keeps the horizon inside of the depth buffer. jb_mp_s: 0x103C47F0
static void R_SetViewParms(const GfxSceneView &view, GfxViewParms *viewParms)
{
    constexpr float farScale = 0.99951171875f; // 1 - 1 / 2048
    *viewParms = {};
    Copy3(view.viewOrigin, viewParms->origin);
    viewParms->origin[3] = 1.0f;
    memcpy(viewParms->axis, view.viewAxis, sizeof(viewParms->axis));
    auto &m = viewParms->viewMatrix.m;
    for (int32_t i = 0; i < 3; ++i)
    {
        m[i][0] = -view.viewAxis[1][i];
        m[i][1] = view.viewAxis[2][i];
        m[i][2] = view.viewAxis[0][i];
    }
    m[3][0] = Dot3(view.viewOrigin, view.viewAxis[1]);
    m[3][1] = -Dot3(view.viewOrigin, view.viewAxis[2]);
    m[3][2] = -Dot3(view.viewOrigin, view.viewAxis[0]);
    m[3][3] = 1.0f;
    const float zNear = view.zNear > 0.0f ? view.zNear : std::max(rdv.r_znear.current.value, 0.01f);
    auto &p = viewParms->projectionMatrix.m;
    p[0][0] = farScale / view.tanHalfFovX;
    p[1][1] = farScale / view.tanHalfFovY;
    p[2][2] = farScale;
    p[2][3] = 1.0f;
    p[3][2] = -zNear * farScale;
    viewParms->depthHackNearClip = -rdv.r_znear_depthhack.current.value;
    R_SetupViewProjectionMatrices(viewParms);
}

// jb_mp_s: 0x103C44F0
static void R_SetDepthOfField(GfxViewInfo *viewInfo, const GfxSceneView &view)
{
    viewInfo->dof = {};
    if (!rdv.r_zFeather.current.enabled || !gfxRenderTargets[R_RENDERTARGET_FLOAT_Z].surface.color)
        return;
    if (rdv.r_dof_tweak.current.enabled)
        viewInfo->dof = { rdv.r_dof_viewModelStart.current.value, rdv.r_dof_viewModelEnd.current.value, rdv.r_dof_nearStart.current.value,
            rdv.r_dof_nearEnd.current.value, rdv.r_dof_farStart.current.value, rdv.r_dof_farEnd.current.value,
            rdv.r_dof_nearBlur.current.value, rdv.r_dof_farBlur.current.value };
    else if (rdv.r_dof_enable.current.enabled)
        viewInfo->dof = view.dof;
}

// jb_mp_s: 0x103C3E40
static void R_SetFilmInfo(GfxViewInfo *viewInfo, const GfxSceneView &view)
{
    GfxFilm &film = viewInfo->film;
    film = view.film;
    if (!rdv.r_filmUseTweaks.current.enabled)
        return;
    film.enabled = rdv.r_filmTweakEnable.current.enabled;
    film.colorTemp = rdv.r_filmTweakColorTemp.current.value;
    film.hue = rdv.r_filmTweakHue.current.value;
    film.saturation = rdv.r_filmTweakSaturation.current.value;
    film.contrast = rdv.r_filmTweakContrast.current.value;
    film.brightness = rdv.r_filmTweakBrightness.current.value;
    film.invert = rdv.r_filmTweakInvert.current.enabled;
    Copy3(rdv.r_filmTweakBlackLevel.current.vector, film.blackLevel);
    Copy3(rdv.r_filmTweakWhiteLevel.current.vector, film.whiteLevel);
    Copy3(rdv.r_filmTweakDarkTint.current.vector, film.darkTint);
    Copy3(rdv.r_filmTweakMiddleTint.current.vector, film.middleTint);
    Copy3(rdv.r_filmTweakLightTint.current.vector, film.lightTint);
    memcpy(film.tintRange, rdv.r_filmTweakTintDLRange.current.vector, sizeof(film.tintRange));
}

// jb_mp_s: 0x103C3D40, 0x103C3BD0
static void R_SetGlowInfo(GfxViewInfo *viewInfo, const GfxSceneView &view)
{
    viewInfo->glow = view.glow;
    if (rdv.r_glowUseTweaks.current.enabled)
    {
        GfxGlow &glow = viewInfo->glow;
        glow.enabled = rdv.r_glowTweakEnable.current.enabled;
        glow.bloomCutoff = rdv.r_glowTweakBloomCutoff.current.value;
        glow.bloomDesaturation = rdv.r_glowTweakBloomDesaturation.current.value;
        glow.bloomIntensity = rdv.r_glowTweakBloomIntensity0.current.value;
        glow.radius = rdv.r_glowTweakRadius0.current.value;
        glow.rayExpansion = rdv.r_glowTweakRayExpansion.current.value;
        glow.rayIntensity = rdv.r_glowTweakRayIntensity.current.value;
        glow.godraysPos[0] = rdv.r_godraysPosX.current.value;
        glow.godraysPos[1] = rdv.r_godraysPosY.current.value;
    }
    GfxGlow &glow2 = viewInfo->glow2;
    glow2 = view.glow2;
    if (rdv.r_glowUseTweaks2.current.enabled)
    {
        glow2.enabled = rdv.r_glowTweakEnable2.current.enabled;
        glow2.bloomCutoff = rdv.r_glowTweakBloomCutoff2.current.value;
        glow2.bloomDesaturation = rdv.r_glowTweakBloomDesaturation2.current.value;
        glow2.bloomIntensity = rdv.r_glowTweakBloomIntensity2.current.value;
        glow2.radius = rdv.r_glowTweakRadius2.current.value;
        glow2.rayExpansion = rdv.r_glowTweakRayExpansion2.current.value;
        glow2.rayIntensity = rdv.r_glowTweakRayIntensity2.current.value;
        memcpy(glow2.godraysTint, rdv.r_godraysColorTint.current.vector, sizeof(glow2.godraysTint));
        glow2.unknown_1C = view.glow.unknown_1C; // of the first glow, as in the DLL
    }
    glow2.godraysPos[0] = rdv.r_godraysPosX2.current.value;
    glow2.godraysPos[1] = rdv.r_godraysPosY2.current.value;
    glow2.bloomIntensity = std::max(glow2.bloomIntensity, 0.001f);
}

// jb_mp_s: 0x103C3FC0
static void R_SetReviveFx(GfxViewInfo *viewInfo, const GfxSceneView &view)
{
    GfxReviveFx &revive = viewInfo->revive;
    revive = view.revive;
    if (!rdv.r_reviveFX_enable.current.enabled)
        return;
    revive.blurRadiusEdge = rdv.r_reviveFX_blurRadiusEdge.current.value;
    revive.brightnessCenter = rdv.r_reviveFX_brightnessCenter.current.value;
    revive.contrastCenter = rdv.r_reviveFX_contrastCenter.current.value;
    revive.desaturationCenter = rdv.r_reviveFX_desaturationCenter.current.value;
    Copy3(rdv.r_reviveFX_darkTintCenter.current.vector, revive.darkTintCenter);
    Copy3(rdv.r_reviveFX_lightTintCenter.current.vector, revive.lightTintCenter);
    revive.brightnessEdge = rdv.r_reviveFX_brightnessEdge.current.value;
    revive.contrastEdge = rdv.r_reviveFX_contrastEdge.current.value;
    revive.desaturationEdge = rdv.r_reviveFX_desaturationEdge.current.value;
    Copy3(rdv.r_reviveFX_darkTintEdge.current.vector, revive.darkTintEdge);
    Copy3(rdv.r_reviveFX_lightTintEdge.current.vector, revive.lightTintEdge);
    revive.highThreshold = rdv.r_reviveFX_highThreshold.current.value;
    revive.lowThreshold = rdv.r_reviveFX_lowThreshold.current.value;
    revive.fadeDuration = 0.0f;
}

// The lit list ends where the first surface reads the picture behind it. jb_mp_s: 0x103C4480
static void R_SplitResolvedSurfaces(GfxDrawSurfListInfo *info, GfxDrawSurfListInfo *resolved)
{
    int32_t first = 0;
    for (; first < info->drawSurfCount; ++first)
    {
        const uint32_t index = R_GetDrawSurfField(R_GetDrawSurfKey(info->drawSurfs[first]), DRAWSURF_MATERIAL_SHIFT, 11);
        const Material *material = g_sortedMaterials[index];
        const MaterialTechnique *technique = material ? Material_GetTechnique(material, info->baseTechType) : nullptr;
        if (technique && technique->flags & TECHNIQUE_FLAG_NEEDS_RESOLVED_POST_SUN)
            break;
    }
    *resolved = *info;
    resolved->drawSurfs += first;
    resolved->drawSurfCount -= first;
    info->drawSurfCount = first;
}

static void R_ClearLists(int32_t first, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
        scene.lists[first + i].clear();
}

// Effects and dynamic entities that the camera sees become part of the scene. jb_mp_s: 0x103A72C0
static void R_AddDynEntsToScene(const GfxViewInfo &viewInfo)
{
    if (!g_sceneHost.getDynEnt)
        return;
    for (uint32_t type = 0; type < GFX_DYNENT_TYPE_COUNT; ++type)
    {
        for (uint32_t i = 0; i < (uint32_t)g_world->dynEntClientCount[type]; ++i)
        {
            uint32_t views = 0;
            for (int32_t view = 0; view < GFX_VIEW_COUNT; ++view)
                views |= (g_world->dynEntVisData[type][view] && g_world->dynEntVisData[type][view][i] == 1) << view;
            bool lit = false;
            for (int32_t k = 0; k < viewInfo.spotShadowCount && !lit; ++k)
                lit = R_IsDynEntVisibleToPrimaryLight(i, type, viewInfo.spotShadows[k].lightIndex);
            GfxSceneHost::DynEnt ent{};
            if ((!views && !lit) || !g_sceneHost.getDynEnt(type, i, &ent) || !ent.placement)
                continue;
            if (type == 0)
            {
                const int32_t index = scene.modelCount;
                R_FilterXModelIntoScene(ent.model, ent.placement, ent.lightingHandle, views, 1.0f);
                if (scene.modelCount > index)
                    scene.models[index].lightingOrigin[2] = ent.placement->origin[2] + 18.0f; // 0x103AAD60
                continue;
            }
            if (scene.brushCount >= MAX_SCENE_BRUSHES || ent.brushModel <= 0 || ent.brushModel >= g_world->modelCount)
                continue;
            GfxSceneFrame &frame = R_GetSceneFrame();
            GfxScaledPlacement *placement = Reserve(frame.bmodelPlacements, &frame.bmodelPlacementCount, 1);
            if (!placement)
                continue;
            *placement = *ent.placement;
            GfxSceneBrush &brush = scene.brushes[scene.brushCount++];
            brush = {};
            brush.brushModel = ent.brushModel;
            brush.entnum = ENTITYNUM_NONE_SCENE;
            brush.placement = placement;
            const GfxBrushModel &model = g_world->models[ent.brushModel];
            R_TransformBounds(*placement, model.bounds[0], model.bounds[1], brush.mins, brush.maxs);
            brush.firstSurface = -1;
        }
    }
}

static bool R_GetAllowShadowMaps()
{
    return rdv.r_rendererInUse.current.integer != GFX_RENDERER_SHADER_2 && rdv.sm_enable.current.enabled
        && gfxRenderTargets[R_RENDERTARGET_SHADOWMAP_SUN].surface.depthStencil;
}

// jb_mp_s: 0x103C7960
static void R_GenerateSortedDrawSurfs(const GfxSceneView &view, GfxViewInfo *viewInfo)
{
    GfxSceneFrame &frame = R_GetSceneFrame();
    viewInfo->sceneDef = scene.def;
    viewInfo->sceneViewport = { (int32_t)(vidConfig.sceneWidth * view.x / vidConfig.displayWidth),
        (int32_t)(vidConfig.sceneHeight * view.y / vidConfig.displayHeight),
        (int32_t)(vidConfig.sceneWidth * view.width / vidConfig.displayWidth),
        (int32_t)(vidConfig.sceneHeight * view.height / vidConfig.displayHeight) };
    viewInfo->displayViewport = { view.x, view.y, view.width, view.height };
    viewInfo->localClientNum = view.localClientNum;
    if (rdv.r_no3dincinematic.current.enabled && R_Cinematic_IsInProgress())
    {
        viewInfo->isFullDisplay = true;
        R_ClearLists(0, DRAW_SURF_LIST_COUNT);
        return;
    }
    viewInfo->useShadowMaps = R_GetAllowShadowMaps() && g_drawMethod.drawScene == GfxDrawMethod::STANDARD;
    viewInfo->blurRadius = view.blurRadius;
    viewInfo->drawSun = g_world->sun.hasValidData;
    int32_t lightCount;
    const GfxLight *lights = R_GetWorldLights(&lightCount);
    if (view.lights)
        lights = view.lights;
    viewInfo->lightCount = std::min(lightCount, MAX_VIEW_LIGHTS);
    std::copy_n(lights, viewInfo->lightCount, viewInfo->lights);
    R_SetDepthOfField(viewInfo, view);
    R_SetFilmInfo(viewInfo, view);
    R_SetGlowInfo(viewInfo, view);
    R_SetReviveFx(viewInfo, view);
    viewInfo->motionBlur = view.motionBlur;
    viewInfo->isFullDisplay = view.width == (int32_t)vidConfig.displayWidth && view.height == (int32_t)vidConfig.displayHeight;
    Copy3(viewInfo->viewParms.origin, scene.viewOrigin);

    R_SetupCameraDpvs(&viewInfo->viewParms);
    for (int32_t i = 0; i < 4; ++i)
        memcpy(viewInfo->frustumPlanes[i], R_GetDpvsView(SCENE_VIEW_CAMERA).planes[i].coeffs, sizeof(float[4]));
    R_AddWorldSurfacesDpvs(R_CellForPoint(viewInfo->viewParms.origin));

    // Only world surfaces say which lights are in use: one that shines on nothing but models gets no shadow map.
    R_AddWorldDrawSurfs(viewInfo);
    R_AddStaticModelDrawSurfs();
    if (g_drawMethod.drawScene == GfxDrawMethod::STANDARD && viewInfo->useShadowMaps)
        R_ChooseShadowedLights(viewInfo);
    const uint32_t sun = g_world->sunPrimaryLightIndex;
    const bool hasSunShadow = viewInfo->useShadowMaps && sun && BitTest(frame.lightHasShadowMap, sun);
    bool hasPlayerSunShadow = false;
    if (hasSunShadow)
    {
        R_SetupSunShadowMaps(&viewInfo->viewParms, &viewInfo->sunShadow);
        for (int32_t i = 0; i < SUN_SHADOW_PARTITION_COUNT; ++i)
            R_AddWorldSurfacesFrustumOnly(SCENE_VIEW_SUN_SHADOW_0 + i);
        // SUQOS: DEVIATION - the DLL makes this map without a player too; nothing reads it then.
        if (scene.playerEntity >= 0)
        {
            hasPlayerSunShadow = true;
            const GfxSceneEntity &player = scene.dobjs[scene.playerEntity];
            R_SetupPlayerSunShadowMap(&viewInfo->viewParms, frame.lastPlayers[viewInfo->viewIndex].origin, player.mins, player.maxs,
                &viewInfo->playerSunShadow);
            R_AddWorldSurfacesFrustumOnly(SCENE_VIEW_PLAYER_SHADOW);
        }
    }
    if (g_skyBoxModel)
    {
        static uint16_t lightingHandle; // 0x12B2C2F8
        GfxScaledPlacement placement{ { 0, 0, 0, 1 }, {}, 1.0f };
        Copy3(viewInfo->viewParms.origin, placement.origin);
        R_FilterXModelIntoScene(g_skyBoxModel, &placement, &lightingHandle, 7, 1.0f);
    }
    if (g_sceneHost.addPieces)
        g_sceneHost.addPieces(); // 0x104267A0
    R_AddDynEntsToScene(*viewInfo);
    if (g_sceneHost.generateEffects)
        g_sceneHost.generateEffects();
    R_FilterSceneEntities();
    R_AddEntityDrawSurfs(viewInfo);
    R_GenerateMarkVertsForModels();

    if (hasSunShadow)
    {
        const float *dir = frame.sunLight.dir;
        const float direction[4] = { dir[0], dir[1], dir[2], 0.0f };
        for (int32_t i = 0; i < SUN_SHADOW_PARTITION_COUNT + (hasPlayerSunShadow ? 1 : 0); ++i)
        {
            R_AddSunShadowDrawSurfs(i);
            GfxDrawSurfListInfo &info = i < SUN_SHADOW_PARTITION_COUNT ? viewInfo->sunShadow.partition[i].info
                                                                        : viewInfo->playerSunShadow.partition[0].info;
            info = i < SUN_SHADOW_PARTITION_COUNT ? R_EmitShadowDrawSurfs(DRAW_SURF_SUN_SHADOW_0 + 3 * i, viewInfo, direction)
                : R_EmitDrawSurfs(DRAW_SURF_PLAYER_SUN_SHADOW, 3, gfxMetrics.shadowmapBuildTechType, viewInfo, direction); // 0x1039C500
        }
    }
    viewInfo->pointLightCount = 0;
    for (int32_t i = 0; i < viewInfo->spotShadowCount; ++i)
    {
        GfxSpotShadow &shadow = viewInfo->spotShadows[i];
        // A moving light that shines on nothing that is seen has an empty shadow map. jb_mp_s: 0x1038F090
        const bool isUsed = R_IsPrimaryLight(shadow.lightIndex) || g_drawMethod.drawScene != GfxDrawMethod::STANDARD
            || R_AddShadowedLightDrawSurfs(viewInfo, shadow);
        const float origin[4] = { shadow.light->origin[0], shadow.light->origin[1], shadow.light->origin[2], 1.0f };
        const int32_t list = DRAW_SURF_SPOT_SHADOW_0 + 3 * i;
        if (isUsed)
            R_AddSpotShadowDrawSurfs(viewInfo, shadow, list, SCENE_VIEW_SPOT_SHADOW_0 + i);
        shadow.info = R_EmitShadowDrawSurfs(list, viewInfo, origin);
    }
    if (viewInfo->hasPlayerSpotShadow)
    {
        GfxSpotShadow &shadow = viewInfo->playerSpotShadow;
        const float origin[4] = { shadow.light->origin[0], shadow.light->origin[1], shadow.light->origin[2], 1.0f };
        if (R_IsPrimaryLight(shadow.lightIndex)) // 0x10390A20: a moving light adds nothing here
            R_AddSpotShadowDrawSurfs(viewInfo, shadow, DRAW_SURF_PLAYER_SPOT_SHADOW, SCENE_VIEW_PLAYER_SPOT_SHADOW);
        shadow.info = R_EmitShadowDrawSurfs(DRAW_SURF_PLAYER_SPOT_SHADOW, viewInfo, origin);
    }
    if (g_drawMethod.drawScene == GfxDrawMethod::STANDARD)
        R_AddPointLightDrawSurfs(viewInfo);

    viewInfo->litInfo = R_EmitDrawSurfs(DRAW_SURF_BSP_LIT, DRAW_SURF_LIT_COUNT, g_drawMethod.litTechType, viewInfo,
        viewInfo->viewParms.origin);
    R_SplitResolvedSurfaces(&viewInfo->litInfo, &viewInfo->resolvedInfo);
    viewInfo->emissiveInfo = R_EmitDrawSurfs(DRAW_SURF_BSP_EMISSIVE, DRAW_SURF_EMISSIVE_COUNT, g_drawMethod.emissiveTechType, viewInfo,
        viewInfo->viewParms.origin);
    R_ClearLists(0, DRAW_SURF_LIST_COUNT);
}

// The DLL can also turn and colour the sun for a frame, but nothing in it sets the marks for that. jb_mp_s: 0x103C5F60
static void R_SetFrameSunLight(GfxSceneFrame *frame)
{
    frame->sunLight = g_world->sunLight ? *g_world->sunLight : GfxLight{};
    const float *angles = rdv.r_lightTweakSunDirection.current.vector;
    const float *mapAngles = rdv.r_lightTweakSunDirection.reset.vector;
    frame->sunIsMoved = angles[0] != mapAngles[0] || angles[1] != mapAngles[1] || angles[2] != mapAngles[2];
    // Only a turn in the positive direction counts, as in the DLL.
    const auto isTurnedFar = [&](int32_t i) {
        const float turns = (angles[i] - mapAngles[i]) * 0.0027777778f;
        return (turns - floorf(turns + 0.5f)) * 360.0f > 5.0f;
    };
    frame->sunIsTurnedFar = isTurnedFar(0) || isTurnedFar(1);
}

// SUQOS: without the second camera (0x103C6160), which only the single player game turns on, and the mirrored view
// (0x103C1DA0, 0x103C27E0): nothing in the DLL adds a mirror to the list at 0x10C47FB8.
void R_RenderScene(const GfxSceneView *view)
{
    if (rdv.r_norefresh.current.enabled)
        return;
    if (!g_world)
        R_Error(GFX_ERR_DROP, "R_RenderScene: NULL worldmodel");
    GfxSceneFrame &frame = R_GetSceneFrame();
    if (!CanAddToScene() || frame.viewInfoCount >= MAX_VIEW_INFOS || !g_sortedMaterials[0])
        return;
    scene.def = {};
    scene.def.time = view->time;
    scene.def.floatTime = (float)view->time * 0.001f;
    Copy3(view->viewOffset, scene.def.viewOffset);
    if (!frame.viewInfoCount)
    {
        R_UpdateFrameFog(view->time);
        R_SetFrameSunLight(&frame);
    }
    GfxViewInfo &viewInfo = frame.viewInfos[frame.viewInfoCount];
    viewInfo = {};
    viewInfo.viewIndex = frame.viewInfoCount++;
    static GfxViewParms lockedView; // 0x10C48740
    static GfxSceneView lockedLodView;
    R_SetViewParms(*view, &viewInfo.viewParms);
    if (R_CheckDvarModified(&rdv.r_lockPvs) || !rdv.r_lockPvs.current.enabled)
    {
        lockedView = viewInfo.viewParms;
        lockedLodView = *view;
    }
    g_isLowQuality = g_sceneHost.isLowQuality && g_sceneHost.isLowQuality();
    XModelSetLodParms(lockedLodView.viewOrigin, view->tanHalfFovY, rdv.r_lodScale.current.value, rdv.r_lodBias.current.value);
    const GfxViewParms drawnView = viewInfo.viewParms;
    viewInfo.viewParms = lockedView;
    R_GenerateSortedDrawSurfs(*view, &viewInfo);
    viewInfo.viewParms = drawnView;
    frontEndDataOut->viewInfoCount = frame.viewInfoCount;
}

} // namespace qos
