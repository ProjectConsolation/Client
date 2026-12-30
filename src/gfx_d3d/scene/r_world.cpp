// The world of a map: its buffers, lights, probes and lightmaps, and the order of all materials.

#include "r_scene_local.h"

#include "database/zone/zone_registry.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <mutex>
#include <utility>
#include <vector>

namespace qos
{

GfxWorld *g_world; // 0x10C4A354
const ComWorld *g_comWorld;
XModel *g_skyBoxModel; // 0x11A7635C
Material *g_sortedMaterials[MAX_SORTED_MATERIALS];
IDirect3DIndexBuffer9 *g_worldIndexBuffer;

static std::vector<GfxLight> s_worldLights;
static bool s_worldIsNew; // 0x10C48958, with s_materialRevision
static uint32_t s_materialRevision; // at the last sort
static uint32_t s_materialOverrideCount;

// ---- buffers ----

// Static data in D3DPOOL_MANAGED.
// SUQOS: DEVIATION - the DLL makes these in the default pool and fills them again after each device reset.
template <typename Buffer, typename Create>
static Buffer *CreateStaticBuffer(const void *data, uint32_t size, const char *what, Create create)
{
    std::lock_guard lock(g_dxDeviceLock);
    Buffer *buffer = nullptr;
    HRESULT hr = create(&buffer);
    if (FAILED(hr))
        R_Error(GFX_ERR_FATAL, "DirectX didn't create a %i-byte %s buffer: %s\n", size, what, R_ErrorDescription(hr));
    void *dest = nullptr;
    hr = buffer->Lock(0, 0, &dest, 0);
    if (FAILED(hr))
    {
        buffer->Release();
        R_Error(GFX_ERR_FATAL, "DirectX didn't lock a %s buffer: %s\n", what, R_ErrorDescription(hr));
    }
    memcpy(dest, data, size);
    buffer->Unlock();
    return buffer;
}

static IDirect3DVertexBuffer9 *CreateStaticVertexBuffer(const void *data, uint32_t size)
{
    return CreateStaticBuffer<IDirect3DVertexBuffer9>(data, size, "vertex", [size](IDirect3DVertexBuffer9 **buffer) {
        return dx.device->CreateVertexBuffer(size, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, buffer, nullptr);
    });
}

static IDirect3DIndexBuffer9 *CreateStaticIndexBuffer(const uint16_t *indices, uint32_t count)
{
    const uint32_t size = count * sizeof(uint16_t);
    return CreateStaticBuffer<IDirect3DIndexBuffer9>(indices, size, "index", [size](IDirect3DIndexBuffer9 **buffer) {
        return dx.device->CreateIndexBuffer(size, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_MANAGED, buffer, nullptr);
    });
}

static void ReleaseBuffer(void *&buffer)
{
    IUnknown *object = (IUnknown *)buffer;
    R_ReleaseCom(object);
    buffer = nullptr;
}

// jb_mp_s: 0x104424B0. The indices stay in memory in the DLL, which copies them for each draw call.
static void R_CreateWorldBuffers(GfxWorld *world)
{
    if (!dx.device)
        return;
    if (!world->vd.worldVb && world->vertexCount)
        world->vd.worldVb = CreateStaticVertexBuffer(world->vd.vertices, world->vertexCount * sizeof(GfxWorldVertex));
    if (!world->vld.layerVb && world->vertexLayerDataSize)
        world->vld.layerVb = CreateStaticVertexBuffer(world->vld.data, world->vertexLayerDataSize);
    if (!g_worldIndexBuffer && world->indexCount)
        g_worldIndexBuffer = CreateStaticIndexBuffer(world->indices, world->indexCount);
}

// jb_mp_s: 0x104429E0 (vertices)
// SUQOS: DEVIATION - made when the surface is drawn first, not while its zone loads.
bool R_EnsureSurfaceBuffers(XSurface *surface)
{
    if (!surface->vertCount || !surface->triCount || !surface->verts0 || !surface->triIndices)
        return false;
    if (!surface->vb0)
        surface->vb0 = CreateStaticVertexBuffer(surface->verts0, surface->vertCount * sizeof(GfxPackedVertex));
    if (!surface->vb1 && surface->verts1)
        surface->vb1 = CreateStaticVertexBuffer(surface->verts1, surface->vertCount * sizeof(GfxPackedVertex1));
    if (!surface->indexBuffer)
        surface->indexBuffer = CreateStaticIndexBuffer(surface->triIndices, 3 * surface->triCount);
    return true;
}

// jb_mp_s: 0x104437F0
void R_ReleaseModelBuffers(XModel *model)
{
    for (int32_t i = 0; i < model->numsurfs; ++i)
    {
        XSurface &surface = model->surfs[i];
        ReleaseBuffer(surface.vb0);
        ReleaseBuffer(surface.vb1);
        ReleaseBuffer(surface.indexBuffer);
    }
}

// ---- lights ----

bool R_IsPrimaryLight(uint32_t lightIndex)
{
    return g_comWorld && lightIndex < g_comWorld->primaryLightCount;
}

static GfxLight R_LightFromComWorld(const ComPrimaryLight &in)
{
    GfxLight out{};
    out.type = in.type;
    out.canUseShadowMap = in.canUseShadowMap;
    out.unknown_02 = -1;
    out.unknown_04 = 254;
    out.unknown_06 = in.exponent;
    Copy3(in.color, out.color);
    Copy3(in.dir, out.dir);
    Copy3(in.origin, out.origin);
    out.radius = in.radius;
    out.cosHalfFovOuter = in.cosHalfFovOuter;
    out.cosHalfFovInner = in.cosHalfFovInner;
    out.unknown_38 = in.rotationLimit;
    out.def = in.defName ? DB_FindXAsset<GfxLightDef>(ASSET_TYPE_LIGHT_DEF, in.defName) : nullptr;
    return out;
}

// jb_mp_s: 0x10442540
void R_InitLights()
{
    s_worldLights.assign(g_world->primaryLightCount + g_world->dynamicLightCount, {});
    const uint32_t available = g_comWorld ? g_comWorld->lightCount : 0;
    for (uint32_t i = 0; i < s_worldLights.size() && i < available; ++i)
        s_worldLights[i] = R_LightFromComWorld(g_comWorld->lights[i]);
    const uint32_t sun = g_world->sunPrimaryLightIndex;
    if (sun && sun < s_worldLights.size() && g_world->sunLight)
        s_worldLights[sun] = *g_world->sunLight;
}

const GfxLight *R_GetWorldLights(int32_t *count)
{
    *count = (int32_t)s_worldLights.size();
    return s_worldLights.data();
}

const ComPrimaryLight *R_GetMapLight(int32_t index, bool *isPrimary)
{
    if (!g_comWorld || index < 0 || (uint32_t)index >= g_comWorld->lightCount)
        return nullptr;
    *isPrimary = R_IsPrimaryLight((uint32_t)index);
    return &g_comWorld->lights[index];
}

// The sun's colours and direction as the map compiler was given them. jb_mp_s: 0x104432B0
static void R_SetSunLightDvars(const SunLightParseParams &sun)
{
    const auto setFloat = [](GfxDvar &dvar, float value) {
        dvar.current.value = value;
        dvar.reset.value = value;
        if (g_gfxHost.dvarChanged)
            g_gfxHost.dvarChanged(&dvar);
        dvar.modified = false;
    };
    const auto setVector = [](GfxDvar &dvar, const float *value) {
        for (int32_t i = 0; i < 3; ++i)
            dvar.current.vector[i] = dvar.reset.vector[i] = value[i];
        dvar.current.vector[3] = dvar.reset.vector[3] = 1.0f;
        if (g_gfxHost.dvarChanged)
            g_gfxHost.dvarChanged(&dvar);
        dvar.modified = false;
    };
    setFloat(rdv.r_lightTweakAmbient, sun.ambientScale);
    setFloat(rdv.r_lightTweakDiffuseFraction, sun.diffuseFraction);
    setFloat(rdv.r_lightTweakSunLight, sun.sunLight);
    setVector(rdv.r_lightTweakAmbientColor, sun.ambientColor);
    setVector(rdv.r_lightTweakSunColor, sun.sunColor);
    setVector(rdv.r_lightTweakSunDiffuseColor, sun.diffuseColor);
    setVector(rdv.r_lightTweakSunDirection, sun.angles);
}

// jb_mp_s: 0x10442720
static void R_ParseSunLight(const SunLightParseParams &sun, GfxLight *light)
{
    constexpr float degrees = 0.01745329238474369f;
    const float yaw = sun.angles[1] * degrees;
    const float pitch = sun.angles[0] * degrees;
    const float direct = (sun.sunLight - sun.ambientScale) * (1.0f - sun.diffuseFraction);
    *light = {};
    light->type = PRIMARY_LIGHT_DIR;
    light->dir[0] = cosf(pitch) * cosf(yaw);
    light->dir[1] = cosf(pitch) * sinf(yaw);
    light->dir[2] = -sinf(pitch);
    for (int32_t i = 0; i < 3; ++i)
        light->color[i] = direct * sun.sunColor[i];
}

static void SetDvarFloat(GfxDvar &dvar, float value)
{
    dvar.current.value = value;
    if (g_gfxHost.dvarChanged)
        g_gfxHost.dvarChanged(&dvar);
    dvar.modified = false;
}

// The dvar keeps a colour in bytes; the brightest channel becomes 1. jb_mp_s: 0x10443180, 0x10277BC0
static void GetSunColor(const float *vector, float *color)
{
    float brightest = 0.0f;
    for (int32_t i = 0; i < 3; ++i)
    {
        color[i] = (float)std::lrint(std::clamp(vector[i], 0.0f, 1.0f) * 255.0f);
        brightest = std::max(brightest, color[i]);
    }
    for (int32_t i = 0; i < 3; ++i)
        color[i] = brightest == 0.0f ? 1.0f : color[i] * (1.0f / brightest);
}

// The sun as the dvars have it. How bright the scattered light is comes from the map, so more sunlight makes its share
// smaller. jb_mp_s: 0x10443480
static SunLightParseParams R_GetSunLightOfDvars(const SunLightParseParams &mapSun)
{
    SunLightParseParams sun = mapSun;
    const float ambient = sun.ambientScale;
    const float scattered = (sun.sunLight - ambient) * sun.diffuseFraction + ambient;
    sun.sunLight = rdv.r_lightTweakSunLight.current.value;
    if (scattered < sun.sunLight)
    {
        sun.diffuseFraction = (scattered - ambient) / (sun.sunLight - ambient);
    }
    else
    {
        sun.sunLight = scattered;
        sun.diffuseFraction = 1.0f;
        SetDvarFloat(rdv.r_lightTweakSunLight, scattered);
    }
    SetDvarFloat(rdv.r_lightTweakDiffuseFraction, sun.diffuseFraction);
    GetSunColor(rdv.r_lightTweakSunColor.current.vector, sun.sunColor);
    Copy3(rdv.r_lightTweakSunDirection.current.vector, sun.angles);
    return sun;
}

// jb_mp_s: 0x10443580
static void R_InitSunLight(GfxWorld *world)
{
    if (!world->sunLight)
        return;
    const float *direction = rdv.r_lightTweakSunDirection.current.vector;
    const float *mapDirection = rdv.r_lightTweakSunDirection.reset.vector;
    if (!rdv.sm_enable.current.enabled
        && (direction[0] != mapDirection[0] || direction[1] != mapDirection[1] || direction[2] != mapDirection[2]))
        SetDvarFloat(rdv.sm_sunSampleSizeNear, 1.0f);
    R_ParseSunLight(R_GetSunLightOfDvars(world->sunParse), world->sunLight);
    Copy3(world->sunLight->color, world->sunColorFromBsp);
}

// After a change of the r_lightTweak dvars. jb_mp_s: 0x103BF280
void R_UpdateSunLight()
{
    bool changed = false;
    for (GfxDvar *dvar : { &rdv.r_lightTweakAmbient, &rdv.r_lightTweakDiffuseFraction, &rdv.r_lightTweakSunLight,
             &rdv.r_lightTweakAmbientColor, &rdv.r_lightTweakSunColor, &rdv.r_lightTweakSunDiffuseColor,
             &rdv.r_lightTweakSunDirection })
        changed |= R_CheckDvarModified(dvar);
    if (!changed || !g_world || !g_world->sunLight)
        return;
    R_InitSunLight(g_world);
    R_InitLights();
}

// ---- cells ----

// jb_mp_s: 0x103A4BB0
int32_t R_CellForPoint(const float *point)
{
    const uint16_t *node = g_world->nodes;
    if (!node || !g_world->nodeCount)
        return g_world->cellCount ? 0 : -1;
    const int32_t firstPlane = g_world->cellCount + 1;
    // A node is the number of its plane, counted after the cells, and how far away the one for the back side is.
    for (;;)
    {
        const int32_t planeIndex = (int32_t)node[0] - firstPlane;
        if (planeIndex < 0)
            return (int32_t)node[0] - 1;
        const cplane_s &plane = g_world->planes[planeIndex];
        const float dist = Dot3(plane.normal, point) - plane.dist;
        node += dist <= 0.0f ? node[1] : 2;
    }
}

// The nearest one that the point's cell knows; outside of all cells the nearest of all. The first is the default.
// jb_mp_s: 0x103A4840, 0x103A4760
uint32_t R_FindReflectionProbe(const float *origin)
{
    if (!g_world->reflectionProbes)
        return 0; // a zone without probes, as with the Client mod
    uint32_t best = 0;
    float bestDistSq = FLT_MAX;
    const auto consider = [&](uint32_t index) {
        const float *probe = g_world->reflectionProbes[index].origin;
        const float delta[3] = { probe[0] - origin[0], probe[1] - origin[1], probe[2] - origin[2] };
        const float distSq = Dot3(delta, delta);
        if (distSq < bestDistSq)
        {
            bestDistSq = distSq;
            best = index;
        }
    };
    const int32_t cellIndex = R_CellForPoint(origin);
    if (cellIndex >= 0)
    {
        const GfxCell &cell = g_world->cells[cellIndex];
        for (int32_t i = 0; i < cell.reflectionProbeCount; ++i)
            consider(cell.reflectionProbes[i]);
        return best;
    }
    for (int32_t i = 1; i < g_world->reflectionProbeCount; ++i)
        consider(i);
    return best;
}

// ---- the order of the materials ----

static bool UsesFloatZ()
{
    return rdv.r_zFeather.current.enabled && gfxRenderTargets[R_RENDERTARGET_FLOAT_Z].surface.color;
}

// jb_mp_s: 0x1038D990
static GfxDepthPrepassType Material_GetPrepassType(const Material *material)
{
    if (UsesFloatZ() && material->techniqueSet->techniques[TECHNIQUE_BUILD_FLOAT_Z])
        return DEPTH_PREPASS_FLOAT_Z;
    const MaterialTechnique *prepass = material->techniqueSet->techniques[TECHNIQUE_DEPTH_PREPASS];
    if (!prepass || material->stateFlags & STATE_FLAG_DECAL)
        return DEPTH_PREPASS_NONE;
    return prepass->flags & TECHNIQUE_FLAG_4 ? DEPTH_PREPASS_STANDARD : DEPTH_PREPASS_CUSTOM;
}

// The pixel shader's constants of a pass: which of the code's, then the material's and literal ones by register.
struct MaterialPixelConsts
{
    std::vector<uint16_t> codeConsts;
    std::vector<std::pair<uint16_t, const float *>> values;
};

// jb_mp_s: 0x103671F0, 0x10367130, 0x103670E0
static MaterialPixelConsts Material_GetPixelConsts(const Material *material, const MaterialPass &pass)
{
    MaterialPixelConsts consts;
    const MaterialShaderArgument *args = &pass.args[pass.perPrimArgCount + pass.perObjArgCount];
    for (int32_t i = 0; i < pass.stableArgCount; ++i)
    {
        const float *value = nullptr;
        if (args[i].type == MTL_ARG_CODE_PIXEL_CONST)
        {
            consts.codeConsts.push_back(args[i].u.codeConst.index);
        }
        else if (args[i].type == MTL_ARG_MATERIAL_PIXEL_CONST)
        {
            for (int32_t k = 0; k < material->constantCount && !value; ++k)
                if (material->constantTable[k].nameHash == args[i].u.nameHash)
                    value = material->constantTable[k].literal;
        }
        else if (args[i].type == MTL_ARG_LITERAL_PIXEL_CONST)
        {
            value = args[i].u.literalConst;
        }
        if (value)
        {
            const auto isBehind = [](uint16_t dest, const std::pair<uint16_t, const float *> &entry) { return dest < entry.first; };
            consts.values.insert(std::upper_bound(consts.values.begin(), consts.values.end(), args[i].dest, isBehind), { args[i].dest, value });
        }
    }
    return consts;
}

// jb_mp_s: 0x1038D940, 0x103671F0
static int32_t Material_ComparePixelConsts(const Material *a, const Material *b, int32_t techType)
{
    const MaterialPixelConsts constsA = Material_GetPixelConsts(a, Material_GetTechnique(a, techType)->passArray[0]);
    const MaterialPixelConsts constsB = Material_GetPixelConsts(b, Material_GetTechnique(b, techType)->passArray[0]);
    if (constsA.codeConsts.size() != constsB.codeConsts.size())
        return (int32_t)constsA.codeConsts.size() - (int32_t)constsB.codeConsts.size();
    for (size_t i = 0; i < constsA.codeConsts.size(); ++i)
        if (constsA.codeConsts[i] != constsB.codeConsts[i])
            return (int32_t)constsA.codeConsts[i] - (int32_t)constsB.codeConsts[i];
    if (constsA.values.size() != constsB.values.size())
        return (int32_t)constsA.values.size() - (int32_t)constsB.values.size();
    for (size_t i = 0; i < constsA.values.size(); ++i)
    {
        if (constsA.values[i].first != constsB.values[i].first)
            return (int32_t)constsA.values[i].first - (int32_t)constsB.values[i].first;
        for (int32_t k = 0; k < 4; ++k)
        {
            const float valueA = constsA.values[i].second[k], valueB = constsB.values[i].second[k];
            if (valueA != valueB)
                return valueA < valueB ? -1 : 1;
        }
    }
    return 0;
}

template <typename Shader>
static const char *GetShaderName(const Shader *shader)
{
    return shader && shader->name ? shader->name : "";
}

static const char *Material_GetTechniqueSetName(const Material *material)
{
    const MaterialTechniqueSet *remapped = material->techniqueSet->remappedTechniqueSet;
    return remapped ? remapped->name : material->techniqueSet->name;
}

// Lit materials first, in the order of their sort keys, then by what is cheap to change.
// jb_mp_s: 0x1038DA20
static bool Material_IsBefore(const Material *a, const Material *b)
{
    const MaterialTechnique *litA = Material_GetTechnique(a, TECHNIQUE_LIT);
    const MaterialTechnique *litB = Material_GetTechnique(b, TECHNIQUE_LIT);
    if (!litA != !litB)
        return litA != nullptr;
    const MaterialTechnique *emissiveA = Material_GetTechnique(a, TECHNIQUE_EMISSIVE);
    const MaterialTechnique *emissiveB = Material_GetTechnique(b, TECHNIQUE_EMISSIVE);
    if (!litA && !emissiveA != !emissiveB)
        return emissiveA != nullptr;
    if (a->sortKey != b->sortKey)
        return a->sortKey < b->sortKey;
    if (litA && (a->gameFlags & 2) != (b->gameFlags & 2))
        return (a->gameFlags & 2) != 0;
    const GfxDepthPrepassType prepassA = Material_GetPrepassType(a);
    const GfxDepthPrepassType prepassB = Material_GetPrepassType(b);
    if (prepassA != prepassB)
        return prepassA < prepassB;
    if ((a->stateFlags & STATE_FLAG_WRITES_DEPTH) != (b->stateFlags & STATE_FLAG_WRITES_DEPTH))
        return (a->stateFlags & STATE_FLAG_WRITES_DEPTH) != 0;
    const MaterialTechnique *techniqueA = litA ? litA : emissiveA;
    const MaterialTechnique *techniqueB = litB ? litB : emissiveB;
    int32_t order = 0;
    if (techniqueA && techniqueB)
    {
        const MaterialPass &passA = techniqueA->passArray[0];
        const MaterialPass &passB = techniqueB->passArray[0];
        order = strcmp(GetShaderName(passA.pixelShader), GetShaderName(passB.pixelShader));
        if (!order && (!litA || a->stateFlags & STATE_FLAG_WRITES_DEPTH))
            order = Material_ComparePixelConsts(a, b, litA ? TECHNIQUE_LIT : TECHNIQUE_EMISSIVE);
        if (!order)
            order = strncmp(GetShaderName(passA.vertexShader), GetShaderName(passB.vertexShader), 127);
    }
    if (!order)
        order = strcmp(Material_GetTechniqueSetName(a), Material_GetTechniqueSetName(b));
    if (!order)
        order = strcmp(a->name, b->name);
    return order < 0;
}

// jb_mp_s: 0x1038DD50
static void R_SortMaterials()
{
    std::vector<void *> assets(DB_GetXAssetHandler(ASSET_TYPE_MATERIAL).poolSize);
    int32_t count = DB_GetAllXAssetOfType(ASSET_TYPE_MATERIAL, assets.data(), (int32_t)assets.size());
    count = std::min(count, (int32_t)assets.size());
    std::vector<Material *> materials;
    for (int32_t i = 0; i < count; ++i)
        if (((Material *)assets[i])->techniqueSet)
            materials.push_back((Material *)assets[i]);
    if (materials.size() > MAX_SORTED_MATERIALS)
        R_Error(GFX_ERR_FATAL, "Too many unique materials (%i or more)\n", MAX_SORTED_MATERIALS);
    std::sort(materials.begin(), materials.end(), Material_IsBefore);
    memset(g_sortedMaterials, 0, sizeof(g_sortedMaterials));
    for (uint32_t i = 0; i < materials.size(); ++i)
    {
        Material *material = materials[i];
        g_sortedMaterials[i] = material;
        const bool castsShadow = Material_GetTechnique(material, gfxMetrics.shadowmapBuildTechType)
            && !(material->stateFlags & STATE_FLAG_DECAL);
        uint64_t key = R_SetDrawSurfField(0, DRAWSURF_SORT_KEY_SHIFT, 6, material->sortKey);
        key = R_SetDrawSurfField(key, DRAWSURF_PREPASS_SHIFT, 2, Material_GetPrepassType(material));
        key = R_SetDrawSurfField(key, DRAWSURF_CUSTOM_INDEX_SHIFT, 5, castsShadow);
        key = R_SetDrawSurfField(key, DRAWSURF_MATERIAL_SHIFT, 11, i);
        material->drawSurf = R_MakeDrawSurf(key);
    }
}

// The surfaces that a primary light other than the sun can cast shadows of. jb_mp_s: 0x10391050
static void R_SetPrimaryLightShadowSurfaces()
{
    for (uint32_t i = 0; i < g_world->primaryLightCount; ++i)
        g_world->shadowGeom[i].surfaceCount = 0;
    for (int32_t i = 0; i < g_world->models[0].surfaceCount; ++i)
    {
        const uint64_t key = R_GetDrawSurfKey(g_world->surfaceMaterials[i]);
        if (!R_GetDrawSurfField(key, DRAWSURF_CUSTOM_INDEX_SHIFT, 5))
            continue;
        const uint32_t light = g_world->surfaces[i].primaryLightIndex;
        if (light < g_world->primaryLightCount && g_world->shadowGeom[light].sortedSurfIndex)
        {
            GfxShadowGeometry &geometry = g_world->shadowGeom[light];
            geometry.sortedSurfIndex[geometry.surfaceCount++] = (uint16_t)i;
        }
    }
}

// The sort keys of the world's surfaces. jb_mp_s: 0x10391100
static void R_SetSurfaceMaterials()
{
    const int32_t surfaceCount = g_world->models[0].surfaceCount;
    if (surfaceCount)
        memset(g_world->surfaceCastsSunShadow, 0, ((surfaceCount - 1) / 32 + 1) * sizeof(uint32_t));
    for (int32_t i = 0; i < surfaceCount; ++i)
    {
        const GfxSurface &surface = g_world->surfaces[i];
        uint64_t key = R_GetDrawSurfKey(surface.material->drawSurf);
        key = R_SetDrawSurfField(key, DRAWSURF_PRIMARY_LIGHT_SHIFT, 8, surface.primaryLightIndex);
        g_world->surfaceMaterials[i] = R_MakeDrawSurf(key);
        if (R_GetDrawSurfField(key, DRAWSURF_CUSTOM_INDEX_SHIFT, 5) && surface.flags & 1)
            BitSet(g_world->surfaceCastsSunShadow, i);
    }
    R_SetPrimaryLightShadowSurfaces();
}

// After the load of a world, and whenever a material came or went or the technique sets changed. From 0x103C0E70
// As in the DLL, r_specular, r_normal, r_detail and the other options of Material_OverrideTechniqueSets do nothing in a
// match until then.
void R_SortWorldMaterials()
{
    const uint32_t revision = DB_GetXAssetRevision(ASSET_TYPE_MATERIAL);
    const bool isOld = s_worldIsNew || revision != s_materialRevision || Material_GetOverrideCount() != s_materialOverrideCount;
    if (!g_world || !isOld)
        return;
    R_SyncRenderThread();
    Material_OverrideTechniqueSets();
    s_worldIsNew = false;
    s_materialRevision = revision;
    s_materialOverrideCount = Material_GetOverrideCount();
    R_SortMaterials();
    R_SetSurfaceMaterials();
}

// ---- loading ----

// jb_mp_s: 0x104436D0
void R_LoadWorld(const char *name, int32_t *checksum)
{
    if (g_world)
        R_UnloadWorld();
    // SUQOS: DEVIATION - the DLL takes whatever world there is when the names differ.
    g_world = DB_FindXAsset<GfxWorld>(ASSET_TYPE_GFXWORLD, name);
    if (!g_world || !g_world->surfaces || !g_world->cells)
    {
        g_world = nullptr;
        R_Error(GFX_ERR_DROP, "Couldn't load the renderer's world '%s'\n", name);
    }
    g_comWorld = DB_FindXAsset<ComWorld>(ASSET_TYPE_COMWORLD, name);
    s_worldIsNew = true;
    R_CreateWorldBuffers(g_world);
    if (checksum)
        *checksum = (int32_t)g_world->checksum;
    R_SetSunLightDvars(g_world->sunParse);
    R_InitSunLight(g_world);
    RB_InitSun();
    g_skyBoxModel = nullptr;
    if (g_world->skyBoxModel && g_world->skyBoxModel[0])
        g_skyBoxModel = DB_FindXAsset<XModel>(ASSET_TYPE_XMODEL, g_world->skyBoxModel);
    for (int32_t i = 0; i < g_world->smodelCount; ++i)
        g_world->smodelDrawInsts[i].lightingHandle = 0;
    R_ResetModelLighting();

    GfxCodeImage *images = gfxCmdBufSourceState.input.codeImages;
    images[TEXTURE_SRC_CODE_OUTDOOR].image = g_world->outdoorImage;
    images[TEXTURE_SRC_CODE_SKY].image = g_world->skyImage;
    images[TEXTURE_SRC_CODE_SKY].samplerState = g_world->skySamplerState;

    R_InitDynEntCells();
    R_InitLights();
    R_InitPrimaryLightShadows();
    R_GenerateShadowMapCasterCells();
}

void R_UnloadWorld()
{
    if (!g_world)
        return;
    R_SyncRenderThread();
    ReleaseBuffer(g_world->vd.worldVb);
    ReleaseBuffer(g_world->vld.layerVb);
    R_ReleaseCom(g_worldIndexBuffer);
    for (const MaterialTextureSource source : { TEXTURE_SRC_CODE_OUTDOOR, TEXTURE_SRC_CODE_SKY, TEXTURE_SRC_CODE_LIGHTMAP_PRIMARY,
             TEXTURE_SRC_CODE_LIGHTMAP_SECONDARY, TEXTURE_SRC_CODE_LIGHT_ATTENUATION })
        gfxCmdBufSourceState.input.codeImages[source].image = nullptr;
    memset(g_sortedMaterials, 0, sizeof(g_sortedMaterials));
    s_worldLights.clear();
    g_skyBoxModel = nullptr;
    g_comWorld = nullptr;
    g_world = nullptr;
    // What was collected belongs to the old world.
    R_ClearScene(0);
}

GfxWorld *R_GetWorld()
{
    return g_world;
}

} // namespace qos
