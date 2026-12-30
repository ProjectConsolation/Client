// Lists of what to draw: one 64-bit key for each surface or batch, sorted, then merged into the frame.
//
// World surfaces and static models are put together in batches. The object id of such a draw surface is a place in
// primDrawSurfData. There lie, until a count of 0:
//   world surfaces: count, then the numbers of the surfaces as uint16_t
//   static models:  count, surface of the level of detail | level << 8, then the numbers of the models as uint16_t
// (0x1036BFE0 and what calls it.)

#include "r_scene_local.h"

#include <algorithm>

namespace qos
{

constexpr int32_t MAX_BATCH = 128;             // surfaces or models behind one count
constexpr uint32_t MAX_BATCH_TOTAL = 0x10000;

// How long a list can get; the DLL drops the rest without a word. jb_mp_s: 0x103C1370
static size_t GetMaxDrawSurfs(DrawSurfList list)
{
    if (list < DRAW_SURF_SUN_SHADOW_0)
        return 0x2000;
    if (list < DRAW_SURF_SPOT_SHADOW_0)
        return list < DRAW_SURF_SUN_SHADOW_0 + 3 ? 0x1000 : 0x2000;
    return (list - DRAW_SURF_SPOT_SHADOW_0) % 3 == 2 ? 1344 : 256; // entities; world and static models
}

void R_AddDrawSurf(DrawSurfList list, uint64_t key)
{
    if (scene.lists[list].size() < GetMaxDrawSurfs(list))
        scene.lists[list].push_back(key);
}

static bool MaterialHasTechnique(const Material *material, int32_t techType)
{
    return Material_GetTechnique(material, techType) != nullptr;
}

static uint64_t GetMaterialKey(const Material *material)
{
    return R_GetDrawSurfKey(material->drawSurf);
}

static uint64_t SetType(uint64_t key, GfxSurfType type)
{
    return R_SetDrawSurfField(key, DRAWSURF_SURF_TYPE_SHIFT, 4, type);
}

static uint64_t SetId(uint64_t key, uint32_t id)
{
    return R_SetDrawSurfField(key, DRAWSURF_OBJECT_ID_SHIFT, 16, id);
}

// Beyond this the shaders for distant surfaces are used.
static float GetLodDistance(const Material *material)
{
    return material->unknown_50;
}

// ---- batches ----

// Collects the blocks of one draw surface after the other. jb_mp_s: 0x1036BFE0
class PrimDrawSurfWriter
{
public:
    explicit PrimDrawSurfWriter(DrawSurfList list) : m_list(list) {}
    ~PrimDrawSurfWriter() { Close(); }
    PrimDrawSurfWriter(const PrimDrawSurfWriter &) = delete;
    PrimDrawSurfWriter &operator=(const PrimDrawSurfWriter &) = delete;

    void Add(uint64_t key, const uint32_t *header, int32_t headerSize, const uint16_t *ids, int32_t count)
    {
        GfxSceneFrame &frame = R_GetSceneFrame();
        const int32_t idSize = (count + 1) / 2;
        if (m_isOpen && (m_key != key || m_total >= MAX_BATCH_TOTAL))
            Close();
        if (frame.primDrawSurfPos + 1 + headerSize + idSize + 1 > MAX_PRIM_DRAWSURF_DATA)
            return; // like the DLL, without a word
        if (!m_isOpen)
        {
            m_isOpen = true;
            m_key = key;
            m_total = 0;
            R_AddDrawSurf(m_list, SetId(key, frame.primDrawSurfPos));
        }
        uint32_t *out = &frame.primDrawSurfData[frame.primDrawSurfPos];
        *out++ = count;
        for (int32_t i = 0; i < headerSize; ++i)
            *out++ = header[i];
        out[idSize - 1] = 0;
        memcpy(out, ids, count * sizeof(uint16_t));
        frame.primDrawSurfPos += 1 + headerSize + idSize;
        m_total += count;
    }

private:
    void Close()
    {
        if (!m_isOpen)
            return;
        GfxSceneFrame &frame = R_GetSceneFrame();
        frame.primDrawSurfData[frame.primDrawSurfPos++] = 0;
        m_isOpen = false;
    }

    DrawSurfList m_list;
    uint64_t m_key = 0;
    uint32_t m_total = 0;
    bool m_isOpen = false;
};

// ---- world surfaces ----

// Surfaces lie in the order of their materials, so equal keys follow each other. jb_mp_s: 0x10391260
class WorldSurfaceBatch
{
public:
    explicit WorldSurfaceBatch(DrawSurfList list) : m_writer(list) {}
    ~WorldSurfaceBatch() { Flush(); }

    void Add(uint64_t key, uint32_t surfIndex)
    {
        if (m_count && (key != m_key || m_count == MAX_BATCH))
            Flush();
        m_key = key;
        m_ids[m_count++] = (uint16_t)surfIndex;
    }

private:
    void Flush()
    {
        if (m_count)
            m_writer.Add(m_key, nullptr, 0, m_ids, m_count);
        m_count = 0;
    }

    PrimDrawSurfWriter m_writer;
    uint64_t m_key = 0;
    uint16_t m_ids[MAX_BATCH];
    int32_t m_count = 0;
};

static uint64_t SetLodByDistance(uint64_t key, const Material *material, float distSq)
{
    const float lodDistance = GetLodDistance(material);
    return R_SetDrawSurfField(key, DRAWSURF_LOD_SHIFT, 1, distSq >= lodDistance * lodDistance);
}

// jb_mp_s: 0x10391BA0 (lit), 0x10391A10 (decals and what glows)
void R_AddWorldDrawSurfs(GfxViewInfo *)
{
    const uint8_t *visible = g_world->surfaceVisData[SCENE_VIEW_CAMERA];
    const bool isLit = g_drawMethod.drawScene == GfxDrawMethod::STANDARD;
    {
        WorldSurfaceBatch batch(DRAW_SURF_BSP_LIT);
        for (uint32_t i = isLit ? g_world->litSurfsBegin : 0; i < g_world->litSurfsEnd; ++i)
        {
            if (!visible[i])
                continue;
            uint64_t key = R_GetDrawSurfKey(g_world->surfaceMaterials[i]);
            if (isLit)
            {
                const GfxSurface &surface = g_world->surfaces[i];
                key = SetLodByDistance(key, surface.material, BoxDistanceSq(scene.viewOrigin, surface.bounds[0], surface.bounds[1]));
                BitSet(scene.litTechniqueLights, surface.primaryLightIndex);
            }
            batch.Add(key, i);
        }
    }
    WorldSurfaceBatch batch(DRAW_SURF_BSP_EMISSIVE);
    for (uint32_t i = g_world->decalSurfsBegin; i < g_world->decalSurfsEnd; ++i)
        if (visible[i])
            batch.Add(R_GetDrawSurfKey(g_world->surfaceMaterials[i]), i);
}

static bool CastsShadow(uint64_t key)
{
    return R_GetDrawSurfField(key, DRAWSURF_CUSTOM_INDEX_SHIFT, 5) != 0;
}

static bool IsShadowOff(const Material *material)
{
    return (material->gameFlags & 0x80) != 0;
}

static bool IsShadowTechnique(int32_t techType)
{
    return techType == TECHNIQUE_BUILD_SHADOWMAP_DEPTH || techType == TECHNIQUE_BUILD_SHADOWMAP_COLOR;
}

// jb_mp_s: 0x10391730, 0x103912D0
static void R_AddWorldSunShadowDrawSurfs(DrawSurfList list, int32_t view)
{
    const uint8_t *visible = g_world->surfaceVisData[view];
    // The marks are for the direction the sun has in the map.
    const bool useMarks = !R_GetSceneFrame().sunIsTurnedFar && rdv.sm_fastSunShadow.current.enabled;
    // The player's own shadow map (0x103912D0) does not look at the mark of the material.
    const bool checkMaterial = view != SCENE_VIEW_PLAYER_SHADOW;
    WorldSurfaceBatch batch(list);
    const auto addRange = [&](uint32_t begin, uint32_t end) {
        for (uint32_t i = begin; i < end; ++i)
        {
            if (!visible[i])
                continue;
            const uint64_t key = R_GetDrawSurfKey(g_world->surfaceMaterials[i]);
            if (useMarks ? BitTest(g_world->surfaceCastsSunShadow, i) : CastsShadow(key) && !(checkMaterial && IsShadowOff(g_world->surfaces[i].material)))
                batch.Add(key, i);
        }
    };
    addRange(g_world->litSurfsBegin, g_world->litSurfsEnd);
    addRange(g_world->decalSurfsBegin, g_world->decalSurfsEnd);
}

// ---- static models ----

struct StaticModelRun
{
    const XModel *model;
    int32_t lod;
    uint8_t primaryLight;
    uint8_t reflectionProbe;
};

static bool operator==(const StaticModelRun &a, const StaticModelRun &b)
{
    return a.model == b.model && a.lod == b.lod && a.primaryLight == b.primaryLight && a.reflectionProbe == b.reflectionProbe;
}

// Models without buffers of their own are drawn from memory in the DLL (0x103A04E0). Here all have buffers.
constexpr GfxSurfType STATIC_MODEL_TYPE = SF_STATICMODEL_RIGID;

// All surfaces of models that are drawn alike. Those far away from the camera get the other techniques.
// jb_mp_s: 0x103A0AD0 (camera), 0x103A0610 (lights), 0x103A0A10 (shadows)
static void R_AddStaticModelRun(const StaticModelRun &run, const std::vector<uint16_t> &ids, int32_t techType,
    PrimDrawSurfWriter *lit, PrimDrawSurfWriter *emissive, bool splitByDistance)
{
    if (ids.empty())
        return;
    const XModelLodInfo &lodInfo = run.model->lodInfo[run.lod];
    std::vector<uint16_t> parts[2];
    for (int32_t i = 0; i < lodInfo.numsurfs; ++i)
    {
        const Material *material = run.model->materialHandles[lodInfo.surfIndex + i];
        PrimDrawSurfWriter *writer = nullptr;
        if (MaterialHasTechnique(material, techType))
            writer = lit;
        else if (emissive && MaterialHasTechnique(material, g_drawMethod.emissiveTechType))
            writer = emissive;
        if (!writer || IsShadowTechnique(techType) && IsShadowOff(material))
            continue;
        uint64_t key = SetType(GetMaterialKey(material), STATIC_MODEL_TYPE);
        if (splitByDistance)
            key = R_SetDrawSurfField(key, DRAWSURF_PRIMARY_LIGHT_SHIFT, 8, run.primaryLight);
        const float lodDistance = GetLodDistance(material);
        for (std::vector<uint16_t> &part : parts)
            part.clear();
        for (const uint16_t id : ids)
        {
            const GfxStaticModelInst &inst = g_world->smodelInsts[id];
            const bool isFar = splitByDistance && BoxDistanceSq(scene.viewOrigin, inst.mins, inst.maxs) >= lodDistance * lodDistance;
            parts[isFar].push_back(id);
        }
        const uint32_t header = i | run.lod << 8;
        for (uint32_t isFar = 0; isFar < 2; ++isFar)
        {
            const uint64_t partKey = R_SetDrawSurfField(key, DRAWSURF_LOD_SHIFT, 1, isFar);
            for (size_t first = 0; first < parts[isFar].size(); first += MAX_BATCH)
                writer->Add(partKey, &header, 1, &parts[isFar][first], (int32_t)std::min<size_t>(parts[isFar].size() - first, MAX_BATCH));
        }
    }
}

// jb_mp_s: 0x103A1FF0
void R_AddStaticModelDrawSurfs()
{
    uint8_t *visible = g_world->smodelVisData[SCENE_VIEW_CAMERA];
    PrimDrawSurfWriter lit(DRAW_SURF_SMODEL_LIT), emissive(DRAW_SURF_SMODEL_EMISSIVE);
    StaticModelRun current{};
    std::vector<uint16_t> ids;
    const auto flush = [&] {
        R_AddStaticModelRun(current, ids, g_drawMethod.litTechType, &lit, &emissive, true);
        ids.clear();
    };
    for (int32_t i = 0; i < g_world->smodelCount; ++i)
    {
        if (!visible[i])
            continue;
        const GfxStaticModelDrawInst &inst = g_world->smodelDrawInsts[i];
        StaticModelRun run{ inst.model, R_GetWorldModelLod(inst), 0, inst.reflectionProbeIndex };
        if (run.lod < 0 || !R_AllocStaticModelLighting(i, &run.primaryLight))
        {
            visible[i] = 0;
            continue;
        }
        visible[i] = (uint8_t)(run.lod + 1);
        if (!(run == current))
        {
            flush();
            current = run;
        }
        ids.push_back((uint16_t)i);
    }
    flush();
}

// jb_mp_s: 0x103A1CC0, 0x103A10F0 (sun), 0x103A19A0 (spot)
template <typename IsVisible>
static void R_AddStaticModelShadowDrawSurfs(DrawSurfList list, const IsVisible &isVisible)
{
    PrimDrawSurfWriter writer(list);
    StaticModelRun current{};
    std::vector<uint16_t> ids;
    const auto flush = [&] {
        R_AddStaticModelRun(current, ids, gfxMetrics.shadowmapBuildTechType, &writer, nullptr, false);
        ids.clear();
    };
    for (int32_t i = 0; i < g_world->smodelCount; ++i)
    {
        if (!isVisible(i))
            continue;
        const StaticModelRun run{ g_world->smodelDrawInsts[i].model, R_GetWorldModelLod(g_world->smodelDrawInsts[i]), 0, 0 };
        if (run.lod < 0)
            continue;
        if (!(run == current))
        {
            flush();
            current = run;
        }
        ids.push_back((uint16_t)i);
    }
    flush();
}

// ---- models and brush models ----

struct ModelDrawParms
{
    int32_t techType;
    DrawSurfList list;
    // Only for the camera.
    bool isCamera;
    DrawSurfList emissiveList;
    uint16_t gfxEntIndex;
    uint8_t primaryLight;
    uint8_t reflectionProbe;
    bool hasPlayerShadow;
    bool isDepthHack;
};

// jb_mp_s: 0x103C6D90, 0x103C55A0 (camera), 0x103C6B70, 0x103C51B0 (shadows and lights)
static void R_AddModelSurfaces(const ModelDrawParms &parms, const XModel *model, int32_t lod, int32_t firstSurface, float dist, float fade)
{
    if (fade < 0.001953125f) // 1 / 512
        return;
    GfxSceneFrame &frame = R_GetSceneFrame();
    const XModelLodInfo &lodInfo = model->lodInfo[lod];
    for (int32_t i = 0; i < lodInfo.numsurfs; ++i)
    {
        GfxModelSurface &surface = frame.modelSurfaces[firstSurface + i];
        const Material *material = model->materialHandles[lodInfo.surfIndex + i];
        if (surface.kind == MODEL_SURF_HIDDEN)
            continue;
        DrawSurfList list = parms.list;
        if (!MaterialHasTechnique(material, parms.techType))
        {
            if (!parms.isCamera || !MaterialHasTechnique(material, g_drawMethod.emissiveTechType))
                continue;
            list = parms.emissiveList;
        }
        if (IsShadowTechnique(parms.techType) && IsShadowOff(material))
            continue;
        uint64_t key = GetMaterialKey(material);
        key = SetType(key, surface.kind == MODEL_SURF_RIGID ? SF_XMODEL_RIGID : SF_XMODEL_SKINNED);
        key = SetId(key, firstSurface + i);
        key = R_SetDrawSurfField(key, DRAWSURF_FADE_SHIFT, 1, fade != 1.0f);
        const bool hasDistantTechnique = parms.isCamera || !IsShadowTechnique(parms.techType);
        key = R_SetDrawSurfField(key, DRAWSURF_LOD_SHIFT, 1, hasDistantTechnique && dist >= GetLodDistance(material));
        if (parms.isDepthHack)
            key = R_SetDrawSurfField(key, DRAWSURF_SORT_KEY_SHIFT, 6, material->sortKey - 1);
        if (parms.isCamera)
        {
            surface.gfxEntIndex = parms.gfxEntIndex;
            surface.fadeAlpha = fade;
            key = R_SetDrawSurfField(key, DRAWSURF_CUSTOM_INDEX_SHIFT, 5, 0); // stencil shadows, which nothing uses here
            key = R_SetDrawSurfField(key, DRAWSURF_REFLECTION_PROBE_SHIFT, 8, parms.reflectionProbe);
            key = R_SetDrawSurfField(key, DRAWSURF_PRIMARY_LIGHT_SHIFT, 8, parms.primaryLight);
            key = R_SetDrawSurfField(key, DRAWSURF_PLAYER_SHADOW_SHIFT, 1, parms.hasPlayerShadow);
        }
        R_AddDrawSurf(list, key);
    }
}

static void R_AddDObjSurfaces(const ModelDrawParms &parms, const GfxSceneEntity &entity)
{
    const DObj_s *obj = entity.obj;
    const float dist = sqrtf(BoxDistanceSq(scene.viewOrigin, entity.mins, entity.maxs));
    int32_t firstSurface = entity.firstSurface;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        const int32_t lod = entity.lods[m];
        if (lod < 0)
            continue;
        const float fade = !IsShadowTechnique(parms.techType) && obj->fadeMask >> m & 1 ? obj->fadeAlpha : 1.0f;
        R_AddModelSurfaces(parms, obj->models[m], lod, firstSurface, dist, fade);
        firstSurface += obj->models[m]->lodInfo[lod].numsurfs;
    }
}

static float GetModelDistance(const GfxSceneModel &model)
{
    const float *origin = model.placement.origin;
    const float delta[3] = { scene.viewOrigin[0] - origin[0], scene.viewOrigin[1] - origin[1], scene.viewOrigin[2] - origin[2] };
    return std::max(sqrtf(Dot3(delta, delta)) - model.model->radius * model.placement.scale, 0.0f);
}

// jb_mp_s: 0x103C5C90 (camera), 0x103C5A90
static void R_AddBrushSurfaces(const ModelDrawParms &parms, const GfxSceneBrush &brush)
{
    const GfxSceneFrame &frame = R_GetSceneFrame();
    const float distSq = BoxDistanceSq(scene.viewOrigin, brush.mins, brush.maxs);
    for (int32_t i = 0; i < g_world->models[brush.brushModel].surfaceCount; ++i)
    {
        const GfxSurface &surface = *frame.bmodelSurfaces[brush.firstSurface + i].surface;
        DrawSurfList list = parms.list;
        if (!MaterialHasTechnique(surface.material, parms.techType))
        {
            if (!parms.isCamera || !MaterialHasTechnique(surface.material, g_drawMethod.emissiveTechType))
                continue;
            list = parms.emissiveList;
        }
        uint64_t key = SetType(GetMaterialKey(surface.material), SF_BMODEL);
        key = SetId(key, brush.firstSurface + i);
        if (!IsShadowTechnique(parms.techType))
            key = SetLodByDistance(key, surface.material, distSq);
        if (parms.isCamera)
        {
            key = R_SetDrawSurfField(key, DRAWSURF_CUSTOM_INDEX_SHIFT, 5, surface.lightmapIndex);
            key = R_SetDrawSurfField(key, DRAWSURF_REFLECTION_PROBE_SHIFT, 8, parms.reflectionProbe);
            key = R_SetDrawSurfField(key, DRAWSURF_PRIMARY_LIGHT_SHIFT, 8, surface.primaryLightIndex);
        }
        R_AddDrawSurf(list, key);
    }
}

// Everything in the scene that a view sees.
static void R_AddSceneEntities(ModelDrawParms parms, int32_t view)
{
    const auto allocLighting = [&](const float *lightingOrigin, const float *origin, uint32_t renderFxFlags, uint16_t *handle, float materialTime) {
        if (!parms.isCamera)
            return true;
        parms.gfxEntIndex = R_AllocModelLighting(lightingOrigin, renderFxFlags, handle, materialTime, &parms.primaryLight);
        if (!parms.gfxEntIndex)
            return false;
        parms.isDepthHack = (renderFxFlags & RF_DEPTHHACK) != 0;
        parms.reflectionProbe = (uint8_t)R_FindReflectionProbe(origin);
        return true;
    };
    for (int32_t i = 0; i < scene.dobjCount; ++i)
    {
        GfxSceneEntity &entity = scene.dobjs[i];
        if (scene.dobjVis[view][i] != 1 || entity.firstSurface < 0
            || !allocLighting(entity.lightingOrigin, entity.origin, entity.renderFxFlags, entity.lightingHandle, entity.materialTime))
            continue;
        // Every player reads the map of the last one.
        parms.hasPlayerShadow = parms.isCamera && rdv.r_playerShadowEnable.current.enabled && entity.obj->sceneFlags & DOBJ_SCENE_PLAYER;
        if (parms.hasPlayerShadow)
        {
            GfxSceneFrame &frame = R_GetSceneFrame();
            GfxSceneFrame::LastPlayer &last = frame.lastPlayers[frame.viewInfoCount - 1];
            last.primaryLight = parms.primaryLight;
            Copy3(entity.origin, last.origin);
        }
        if (parms.isCamera)
        {
            entity.primaryLight = parms.primaryLight;
            entity.reflectionProbe = parms.reflectionProbe;
        }
        R_AddDObjSurfaces(parms, entity);
    }
    parms.hasPlayerShadow = false;
    for (int32_t i = 0; i < scene.modelCount; ++i)
    {
        GfxSceneModel &model = scene.models[i];
        if (scene.modelVis[view][i] != 1 || model.firstSurface < 0
            || !allocLighting(model.lightingOrigin, model.placement.origin, model.renderFxFlags, model.lightingHandle, model.materialTime))
            continue;
        if (parms.isCamera)
        {
            model.primaryLight = parms.primaryLight;
            model.reflectionProbe = parms.reflectionProbe;
        }
        R_AddModelSurfaces(parms, model.model, model.lod, model.firstSurface, GetModelDistance(model), parms.isCamera ? model.fadeAlpha : 1.0f);
    }
    parms.isDepthHack = false;
    for (int32_t i = 0; i < scene.brushCount; ++i)
    {
        const GfxSceneBrush &brush = scene.brushes[i];
        if (scene.brushVis[view][i] != 1 || brush.firstSurface < 0)
            continue;
        if (parms.isCamera)
            parms.reflectionProbe = (uint8_t)R_FindReflectionProbe(brush.placement->origin);
        R_AddBrushSurfaces(parms, brush);
    }
}

// jb_mp_s: 0x103AAD60
void R_AddEntityDrawSurfs(const GfxViewInfo *)
{
    ModelDrawParms parms{};
    parms.techType = g_drawMethod.litTechType;
    parms.list = DRAW_SURF_ENTITY_LIT;
    parms.isCamera = true;
    parms.emissiveList = DRAW_SURF_ENTITY_EMISSIVE;
    R_AddSceneEntities(parms, SCENE_VIEW_CAMERA);
}

// shadowIndex: the two partitions, then the player's own. jb_mp_s: 0x1039FCE0, 0x1039E3D0, 0x103AA0A0
void R_AddSunShadowDrawSurfs(int32_t shadowIndex)
{
    const int32_t view = SCENE_VIEW_SUN_SHADOW_0 + shadowIndex;
    const int32_t firstList = DRAW_SURF_SUN_SHADOW_0 + 3 * shadowIndex;
    ModelDrawParms parms{};
    parms.techType = gfxMetrics.shadowmapBuildTechType;
    parms.list = (DrawSurfList)(firstList + 2);
    R_AddSceneEntities(parms, view);
    if (R_GetDpvsView(view).drawWorld)
        R_AddWorldSunShadowDrawSurfs((DrawSurfList)firstList, view);
    const uint8_t *visible = g_world->smodelVisData[view];
    R_AddStaticModelShadowDrawSurfs((DrawSurfList)(firstList + 1), [visible](int32_t i) { return visible[i] != 0; });
}

// jb_mp_s: 0x10391560, 0x103A19A0, 0x103A9B60
void R_AddSpotShadowDrawSurfs(const GfxViewInfo *viewInfo, const GfxSpotShadow &shadow, int32_t firstList, int32_t view)
{
    if (R_IsPrimaryLight(shadow.lightIndex))
    {
        const GfxShadowGeometry &geometry = g_world->shadowGeom[shadow.lightIndex];
        {
            WorldSurfaceBatch batch((DrawSurfList)firstList);
            for (int32_t i = 0; i < geometry.surfaceCount; ++i)
            {
                const uint32_t surfIndex = geometry.sortedSurfIndex[i];
                if (!IsShadowOff(g_world->surfaces[surfIndex].material))
                    batch.Add(R_GetDrawSurfKey(g_world->surfaceMaterials[surfIndex]), surfIndex);
            }
        }
        std::vector<bool> inLight(g_world->smodelCount);
        for (int32_t i = 0; i < geometry.smodelCount; ++i)
            inLight[geometry.smodelIndex[i]] = true;
        R_AddStaticModelShadowDrawSurfs((DrawSurfList)(firstList + 1), [&](int32_t i) { return inLight[i]; });
    }
    else
    {
        // A light that is only in this frame. jb_mp_s: 0x10390770, 0x10397F20, 0x103A1410
        const GfxLight &light = *shadow.light;
        float mins[3], maxs[3];
        R_GetLightBounds(light, mins, maxs);
        std::vector<uint32_t> found;
        R_BoxSurfaces(mins, maxs, &found);
        {
            WorldSurfaceBatch batch((DrawSurfList)firstList);
            for (const uint32_t surfIndex : found)
            {
                const GfxSurface &surface = g_world->surfaces[surfIndex];
                // Unlike the lights of the map, this takes materials that are marked as without shadow too.
                if (R_LightReachesBox(light, surface.bounds[0], surface.bounds[1]))
                    batch.Add(R_GetDrawSurfKey(g_world->surfaceMaterials[surfIndex]), surfIndex);
            }
        }
        std::vector<uint32_t> models;
        R_BoxStaticModels(mins, maxs, &models);
        std::vector<bool> inLight(g_world->smodelCount);
        for (const uint32_t i : models)
            inLight[i] = R_LightReachesBox(light, g_world->smodelInsts[i].mins, g_world->smodelInsts[i].maxs);
        R_AddStaticModelShadowDrawSurfs((DrawSurfList)(firstList + 1), [&](int32_t i) { return inLight[i]; });
    }
    ModelDrawParms parms{};
    parms.techType = gfxMetrics.shadowmapBuildTechType;
    parms.list = (DrawSurfList)(firstList + 2);
    R_AddSceneEntities(parms, view);
}

// ---- dynamic lights ----

// jb_mp_s: 0x10397BC0: the ones that look biggest are kept
static float GetLightImportance(const GfxLight &light)
{
    const float *eye = g_xmodelLodParms.viewOrigin;
    const float delta[3] = { eye[0] - light.origin[0], eye[1] - light.origin[1], eye[2] - light.origin[2] };
    return light.radius * light.radius / std::max(Dot3(delta, delta), 1e-6f);
}

// What a light shines on, as a pass of its own. jb_mp_s: 0x10398480, 0x10398E70, 0x10399240, 0x10397940
static bool R_AddLightPass(GfxViewInfo *viewInfo, const GfxLight &light, uint32_t lightIndex, int32_t techType)
{
    float mins[3], maxs[3];
    R_GetLightBounds(light, mins, maxs);
    std::vector<uint32_t> surfaces, models;
    R_BoxSurfaces(mins, maxs, &surfaces);
    R_BoxStaticModels(mins, maxs, &models);
    // A list that nothing else uses is taken again for each light.
    constexpr DrawSurfList list = (DrawSurfList)(DRAW_SURF_FX_LIT + 2);
    scene.lists[list].clear();
    {
        WorldSurfaceBatch batch(list);
        for (const uint32_t surfIndex : surfaces)
        {
            const GfxSurface &surface = g_world->surfaces[surfIndex];
            if (!g_world->surfaceVisData[SCENE_VIEW_CAMERA][surfIndex]
                || !R_LightReachesBox(light, surface.bounds[0], surface.bounds[1]))
                continue;
            const uint64_t key = R_GetDrawSurfKey(g_world->surfaceMaterials[surfIndex]);
            batch.Add(SetLodByDistance(key, surface.material, BoxDistanceSq(scene.viewOrigin, surface.bounds[0], surface.bounds[1])), surfIndex);
        }
    }
    {
        PrimDrawSurfWriter writer(list);
        for (const uint32_t i : models)
        {
            const uint8_t visible = g_world->smodelVisData[SCENE_VIEW_CAMERA][i];
            if (visible && R_LightReachesBox(light, g_world->smodelInsts[i].mins, g_world->smodelInsts[i].maxs))
                R_AddStaticModelRun({ g_world->smodelDrawInsts[i].model, visible - 1, 0, 0 }, { (uint16_t)i }, techType, &writer, nullptr, false);
        }
    }
    ModelDrawParms parms{};
    parms.techType = techType;
    parms.list = list;
    for (int32_t i = 0; i < scene.dobjCount; ++i)
        if (scene.dobjVis[SCENE_VIEW_CAMERA][i] == 1 && scene.dobjs[i].firstSurface >= 0
            && !R_CullBoxFromLight(light, scene.dobjs[i].mins, scene.dobjs[i].maxs))
            R_AddDObjSurfaces(parms, scene.dobjs[i]);
    for (int32_t i = 0; i < scene.modelCount; ++i)
    {
        const GfxSceneModel &model = scene.models[i];
        if (scene.modelVis[SCENE_VIEW_CAMERA][i] != 1 || model.firstSurface < 0)
            continue;
        float modelMins[3], modelMaxs[3];
        R_TransformBounds(model.placement, model.model->mins, model.model->maxs, modelMins, modelMaxs);
        if (!R_CullBoxFromLight(light, modelMins, modelMaxs))
            R_AddModelSurfaces(parms, model.model, model.lod, model.firstSurface, GetModelDistance(model), 1.0f);
    }
    for (int32_t i = 0; i < scene.brushCount; ++i)
        if (scene.brushVis[SCENE_VIEW_CAMERA][i] == 1 && scene.brushes[i].firstSurface >= 0
            && !R_CullBoxFromLight(light, scene.brushes[i].mins, scene.brushes[i].maxs))
            R_AddBrushSurfaces(parms, scene.brushes[i]);
    // The highest sort key first. jb_mp_s: 0x10110E50
    std::sort(scene.lists[list].begin(), scene.lists[list].end(), [](uint64_t a, uint64_t b) {
        constexpr uint64_t sortKeyBits = 0x3Full << DRAWSURF_SORT_KEY_SHIFT;
        return (a ^ sortKeyBits) < (b ^ sortKeyBits);
    });
    const bool isUsed = !scene.lists[list].empty();
    if (isUsed)
    {
        GfxPointLightPass &pass = viewInfo->pointLights[viewInfo->pointLightCount++];
        pass.light = light;
        pass.lightIndex = lightIndex;
        pass.info = R_EmitDrawSurfs(list, 1, techType, viewInfo, viewInfo->viewParms.origin);
        pass.info.light = &pass.light;
    }
    scene.lists[list].clear();
    return isUsed;
}

// jb_mp_s: 0x1038EF50
bool R_AddShadowedLightDrawSurfs(GfxViewInfo *viewInfo, const GfxSpotShadow &shadow)
{
    return R_AddLightPass(viewInfo, *shadow.light, shadow.lightIndex, TECHNIQUE_LIGHT_SPOT_SHADOW);
}

// The lights of effects, after the moving lights of the map. jb_mp_s: 0x103A5430, 0x10398DD0
void R_AddPointLightDrawSurfs(GfxViewInfo *viewInfo)
{
    const int32_t limit = std::clamp(rdv.r_dlightLimit.current.integer, 0, MAX_POINT_LIGHTS);
    std::vector<const GfxLight *> lights;
    for (int32_t i = 0; i < scene.lightCount; ++i)
        if (!R_CullSphere(R_GetDpvsView(SCENE_VIEW_CAMERA), scene.lights[i].origin, scene.lights[i].radius))
            lights.push_back(&scene.lights[i]);
    std::stable_sort(lights.begin(), lights.end(), [](const GfxLight *a, const GfxLight *b) { return GetLightImportance(*a) > GetLightImportance(*b); });
    if ((int32_t)lights.size() > limit)
        lights.resize(limit);
    for (const GfxLight *light : lights)
        R_AddLightPass(viewInfo, *light, 0, light->type == PRIMARY_LIGHT_SPOT ? TECHNIQUE_LIGHT_SPOT : TECHNIQUE_LIGHT_OMNI);
}

// ---- merging ----

// World surfaces stay in the order of the map, and effects of the two special sort keys in the order they were added in:
// what is behind comes first.
static bool IsSortedList(int32_t list)
{
    if (list < DRAW_SURF_SUN_SHADOW_0)
        return list % DRAW_SURF_LIT_COUNT >= 1 && list % DRAW_SURF_LIT_COUNT <= 3;
    return (list - DRAW_SURF_SUN_SHADOW_0) % 3 != 0;
}

// Joins lists by the material's sort key; within one, in the order of the lists.
// jb_mp_s: 0x1038DF40, 0x1038DED0, 0x10110D00 (what sorts a list, called where it is made)
GfxDrawSurfListInfo R_EmitDrawSurfs(int32_t firstList, int32_t listCount, int32_t techType, const GfxViewInfo *viewInfo,
    const float viewOrigin[4])
{
    GfxSceneFrame &frame = R_GetSceneFrame();
    GfxDrawSurfListInfo info{};
    info.drawSurfs = &frame.drawSurfs[frame.drawSurfCount];
    info.baseTechType = techType;
    info.viewIndex = viewInfo->viewIndex;
    memcpy(info.viewOrigin, viewOrigin, sizeof(info.viewOrigin));
    std::vector<size_t> positions(listCount);
    for (int32_t i = firstList; i < firstList + listCount; ++i)
        if (IsSortedList(i))
            std::sort(scene.lists[i].begin(), scene.lists[i].end());
    const int32_t first = frame.drawSurfCount;
    for (;;)
    {
        uint32_t group = 0xFFFFFFFF;
        for (int32_t i = 0; i < listCount; ++i)
            if (positions[i] < scene.lists[firstList + i].size())
                group = std::min(group, (uint32_t)(scene.lists[firstList + i][positions[i]] >> DRAWSURF_SORT_KEY_SHIFT));
        if (group == 0xFFFFFFFF)
            break;
        for (int32_t i = 0; i < listCount; ++i)
        {
            const std::vector<uint64_t> &list = scene.lists[firstList + i];
            while (positions[i] < list.size() && (uint32_t)(list[positions[i]] >> DRAWSURF_SORT_KEY_SHIFT) == group)
            {
                if (frame.drawSurfCount < MAX_DRAWSURFS)
                    frame.drawSurfs[frame.drawSurfCount++] = R_MakeDrawSurf(list[positions[i]]);
                ++positions[i];
            }
        }
    }
    info.drawSurfCount = frame.drawSurfCount - first;
    return info;
}

// First the world, then the models. jb_mp_s: 0x1039C5B0 (sun), 0x1038F090 (spot)
GfxDrawSurfListInfo R_EmitShadowDrawSurfs(int32_t firstList, const GfxViewInfo *viewInfo, const float viewOrigin[4])
{
    GfxDrawSurfListInfo info = R_EmitDrawSurfs(firstList, 1, gfxMetrics.shadowmapBuildTechType, viewInfo, viewOrigin);
    info.drawSurfCount += R_EmitDrawSurfs(firstList + 1, 2, gfxMetrics.shadowmapBuildTechType, viewInfo, viewOrigin).drawSurfCount;
    return info;
}

} // namespace qos
