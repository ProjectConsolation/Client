// Draws the surfaces of a list: technique, passes, streams, and the constants of each object.

#include "r_scene_local.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <mutex>

namespace qos
{

constexpr int32_t NO_LIGHTMAP = 31;
constexpr uint8_t NO_CUSTOM_SAMPLER = 0xFF; // MaterialPass::customSamplerFlags is the sampler of the reflection probe
constexpr uint8_t REFLECTION_PROBE_SAMPLER_STATE = 114; // clamped in u and v, linear with mip levels

// Strides of the second stream by vertex type. 0x1055D4A8
static const uint8_t s_layerStride[] = { 0, 40, 0, 0, 8, 12, 16, 20, 24, 24, 28, 32, 32, 36, 40, 0, 0, 0, 44 };

// ---- vertices of the frame ----

struct SceneVertexBuffer
{
    IDirect3DVertexBuffer9 *buffer;
};
struct SceneIndexBuffer
{
    IDirect3DIndexBuffer9 *buffer;
};
static SceneVertexBuffer s_skinnedVerts, s_codeMeshVerts, s_markVerts, s_cloudVerts;
static SceneIndexBuffer s_codeMeshIndices, s_markIndices, s_cloudIndices;

constexpr int32_t CLOUD_PARTICLE_COUNT = 8 * 8 * 16;

struct GfxParticleVertex
{
    float xyz[3];
    float texCoord[2];
};
static_assert(sizeof(GfxParticleVertex) == 20);

static void CreateVertexBuffer(SceneVertexBuffer *vb, int32_t size, uint32_t usage, D3DPOOL pool)
{
    const HRESULT hr = dx.device->CreateVertexBuffer(size, usage, 0, pool, &vb->buffer, nullptr);
    if (FAILED(hr))
        R_Error(GFX_ERR_FATAL, "DirectX didn't create a %i-byte dynamic vertex buffer: %s\n", size, R_ErrorDescription(hr));
}

static void CreateIndexBuffer(SceneIndexBuffer *ib, int32_t size, uint32_t usage, D3DPOOL pool)
{
    const HRESULT hr = dx.device->CreateIndexBuffer(size, usage, D3DFMT_INDEX16, pool, &ib->buffer, nullptr);
    if (FAILED(hr))
        R_Error(GFX_ERR_FATAL, "Couldn't create a %i-byte dynamic index buffer: %s", size, R_ErrorDescription(hr));
}

template <typename Buffer>
static void WriteBuffer(const Buffer &target, const void *data, size_t size, DWORD flags)
{
    if (!size)
        return;
    void *dest;
    const HRESULT hr = target.buffer->Lock(0, (UINT)size, &dest, flags);
    if (FAILED(hr))
        R_FatalLockError(hr);
    memcpy(dest, data, size);
    target.buffer->Unlock();
}

// A box of 1024 small squares at random places, for all clouds. jb_mp_s: 0x103AD410
static void R_CreateParticleCloudBuffer()
{
    static const float texCoords[4][2] = { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 } };
    static const uint16_t quad[6] = { 0, 1, 2, 2, 1, 3 };
    std::vector<GfxParticleVertex> verts;
    std::vector<uint16_t> indices;
    const auto place = [](int32_t cell, float cellSize) { return ((float)rand() / 32767.0f + (float)cell) * cellSize - 1.0f; };
    for (int32_t x = 0; x < 8; ++x)
        for (int32_t y = 0; y < 8; ++y)
            for (int32_t z = 0; z < 16; ++z)
            {
                const float xyz[3] = { place(x, 0.25f), place(y, 0.25f), place(z, 0.125f) };
                const uint16_t first = (uint16_t)verts.size();
                for (const float(&texCoord)[2] : texCoords)
                    verts.push_back({ { xyz[0], xyz[1], xyz[2] }, { texCoord[0], texCoord[1] } });
                for (const uint16_t index : quad)
                    indices.push_back((uint16_t)(first + index));
            }
    const size_t vertSize = verts.size() * sizeof(verts[0]), indexSize = indices.size() * sizeof(indices[0]);
    CreateVertexBuffer(&s_cloudVerts, (int32_t)vertSize, D3DUSAGE_WRITEONLY, D3DPOOL_MANAGED);
    WriteBuffer(s_cloudVerts, verts.data(), vertSize, 0);
    CreateIndexBuffer(&s_cloudIndices, (int32_t)indexSize, D3DUSAGE_WRITEONLY, D3DPOOL_MANAGED);
    WriteBuffer(s_cloudIndices, indices.data(), indexSize, 0);
}

// Also after a device reset.
void RB_InitSceneBuffers()
{
    if (s_skinnedVerts.buffer)
        return;
    std::lock_guard lock(g_dxDeviceLock);
    constexpr uint32_t dynamic = D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY;
    CreateVertexBuffer(&s_skinnedVerts, MAX_SKINNED_VERTS * sizeof(GfxPackedVertex), dynamic, D3DPOOL_DEFAULT);
    CreateVertexBuffer(&s_codeMeshVerts, MAX_CODE_MESH_VERTS * sizeof(GfxPackedVertex), dynamic, D3DPOOL_DEFAULT);
    CreateVertexBuffer(&s_markVerts, MAX_MARK_MESH_VERTS * sizeof(GfxMarkVertex), dynamic, D3DPOOL_DEFAULT);
    CreateIndexBuffer(&s_codeMeshIndices, MAX_CODE_MESH_INDICES * sizeof(uint16_t), dynamic, D3DPOOL_DEFAULT);
    CreateIndexBuffer(&s_markIndices, MAX_MARK_MESH_INDICES * sizeof(uint16_t), dynamic, D3DPOOL_DEFAULT);
    R_CreateParticleCloudBuffer();
}

// Also before a device reset.
void RB_ReleaseSceneBuffers()
{
    std::lock_guard lock(g_dxDeviceLock);
    for (SceneVertexBuffer *vb : { &s_skinnedVerts, &s_codeMeshVerts, &s_markVerts, &s_cloudVerts })
        R_ReleaseCom(vb->buffer);
    for (SceneIndexBuffer *ib : { &s_codeMeshIndices, &s_markIndices, &s_cloudIndices })
        R_ReleaseCom(ib->buffer);
}

// SUQOS: DEVIATION - copied here in one go. The DLL's front end writes into the locked buffers.
void RB_UploadSceneVertices(const GfxSceneFrame &frame)
{
    WriteBuffer(s_skinnedVerts, frame.skinnedVerts, frame.skinnedVertCount * sizeof(GfxPackedVertex), D3DLOCK_DISCARD);
    WriteBuffer(s_codeMeshVerts, frame.codeMeshVerts, frame.codeMeshVertCount * sizeof(GfxPackedVertex), D3DLOCK_DISCARD);
    WriteBuffer(s_codeMeshIndices, frame.codeMeshIndices, frame.codeMeshIndexCount * sizeof(uint16_t), D3DLOCK_DISCARD);
    WriteBuffer(s_markVerts, frame.markMeshVerts, frame.markMeshVertCount * sizeof(GfxMarkVertex), D3DLOCK_DISCARD);
    WriteBuffer(s_markIndices, frame.markMeshIndices, frame.markMeshIndexCount * sizeof(uint16_t), D3DLOCK_DISCARD);
}

// ---- lights ----

// noShadow: an omni light then needs no factors of a cone. jb_mp_s: 0x103B3E70
void RB_SetLightConstants(GfxCmdBufSourceState *source, const GfxLight &light, bool noShadow, float shadowFade)
{
    GfxCodeImage &attenuation = source->input.codeImages[TEXTURE_SRC_CODE_LIGHT_ATTENUATION];
    if (light.def)
    {
        attenuation.image = light.def->attenuation.image;
        attenuation.samplerState = light.def->attenuation.samplerState;
    }
    const float *eye = source->eyeOffset;
    const float diffuse = rdv.r_diffuseColorScale.current.value;
    const float specular = rdv.r_specularColorScale.current.value;
    R_SetCodeConstant(source, CONST_SRC_CODE_LIGHT_POSITION, light.origin[0] - eye[0], light.origin[1] - eye[1], light.origin[2] - eye[2],
        1.0f / light.radius);
    R_SetCodeConstant(source, CONST_SRC_CODE_LIGHT_DIFFUSE, light.color[0] * diffuse, light.color[1] * diffuse, light.color[2] * diffuse, 1.0f);
    R_SetCodeConstant(source, CONST_SRC_CODE_LIGHT_SPECULAR, light.color[0] * specular, light.color[1] * specular,
        light.color[2] * specular, 1.0f);
    R_SetCodeConstant(source, CONST_SRC_CODE_LIGHT_SPOTDIR, light.dir[0], light.dir[1], light.dir[2], 0.0f);
    if (light.type != PRIMARY_LIGHT_SPOT && noShadow)
        return;
    const float scale = 1.0f / (light.cosHalfFovInner - light.cosHalfFovOuter);
    R_SetCodeConstant(source, CONST_SRC_CODE_LIGHT_SPOTFACTORS, scale, -scale * light.cosHalfFovOuter, (float)(int16_t)light.unknown_06,
        shadowFade);
}

// Each map has a matrix of its own, for all kinds of light. jb_mp_s: 0x1010F6D0
void RB_SetSpotShadowLookup(GfxCmdBufSourceState *source, const GfxMatrix &lookupMatrix)
{
    if (source->shadowLookupMatrixSource == &lookupMatrix)
        return;
    source->shadowLookupMatrixSource = &lookupMatrix;
    source->shadowLookupMatrix = lookupMatrix;
    ++source->matrixVersions[(CONST_SRC_CODE_SHADOW_LOOKUP_MATRIX - CONST_SRC_FIRST_CODE_MATRIX) / 4];
}

// jb_mp_s: 0x103B4300
void RB_SetShadowableLight(GfxCmdBufSourceState *source, uint32_t lightIndex, const GfxViewInfo *viewInfo)
{
    if (source->shadowableLightIndex == (int32_t)lightIndex)
        return;
    source->shadowableLightIndex = (int32_t)lightIndex;
    if (!lightIndex || lightIndex >= (uint32_t)viewInfo->lightCount)
        return;
    const GfxLight &light = viewInfo->lights[lightIndex];
    if (light.type == PRIMARY_LIGHT_DIR)
    {
        RB_SetSpotShadowLookup(source, viewInfo->sunShadow.lookupMatrix);
        return;
    }
    if (!light.def || !light.def->attenuation.image)
        return;
    const float lookupStart = (float)light.def->lmapLookupStart * (1.0f / 512.0f);
    const float lookupWidth = (float)light.def->attenuation.image->width * (1.0f / 512.0f);
    R_UpdateCodeConstant(source, CONST_SRC_CODE_LIGHT_FALLOFF_PLACEMENT, lookupWidth, 0.0f, lookupStart, 0.0f);
    bool noShadow = true;
    float fade = 0.0f;
    const GfxSceneFrame &frame = RB_GetSceneFrame(source->input.data);
    if (BitTest(frame.lightHasShadowMap, lightIndex) && light.spotShadowIndex < (uint32_t)viewInfo->spotShadowCount)
    {
        const GfxSpotShadow &shadow = viewInfo->spotShadows[light.spotShadowIndex];
        RB_SetSpotShadowLookup(source, shadow.lookupMatrix);
        noShadow = false;
        fade = shadow.fade;
    }
    RB_SetLightConstants(source, light, noShadow, fade);
}

// jb_mp_s: 0x10364D90, 0x103641B0
void RB_SetSunShadowConstants(GfxCmdBufSourceState *source, const GfxSunShadow &shadow, bool player)
{
    if (player)
        R_UpdateCodeConstant(source, CONST_SRC_CODE_SUN_SHADOWMAP_PIXEL_SIZE, 1.0f / 512.0f, 1.0f / 512.0f, 512.0f, 512.0f);
    else
        R_UpdateCodeConstant(source, CONST_SRC_CODE_SUN_SHADOWMAP_PIXEL_SIZE, 1.0f / 1024.0f, 1.0f / 2048.0f, 1024.0f, 2048.0f);
    const float *partition = shadow.switchPartition;
    R_UpdateCodeConstant(source, CONST_SRC_CODE_SHADOWMAP_SWITCH_PARTITION, partition[0], partition[1], partition[2], partition[3]);
}

// ---- the state of an object ----

// The height map of what is under the sky. Made here for the passes that ask for it, as r_state.cpp does not know the
// world. jb_mp_s: 0x10385D00
static void RB_PrepareOutdoorMatrix(GfxCmdBufSourceState *source, const MaterialPass *pass)
{
    constexpr int32_t matrixIndex = CONST_SRC_CODE_WORLD_OUTDOOR_LOOKUP_MATRIX - CONST_SRC_FIRST_CODE_MATRIX;
    const uint16_t version = source->matrixVersions[matrixIndex / 4];
    uint16_t &current = source->constVersions[CONST_SRC_CODE_WORLD_OUTDOOR_LOOKUP_MATRIX];
    if (current == version)
        return;
    const int32_t argCount = pass->perPrimArgCount + pass->perObjArgCount + pass->stableArgCount;
    const bool isUsed = std::any_of(pass->args, pass->args + argCount, [](const MaterialShaderArgument &arg) {
        return (arg.type == MTL_ARG_CODE_VERTEX_CONST || arg.type == MTL_ARG_CODE_PIXEL_CONST)
            && arg.u.codeConst.index >= CONST_SRC_CODE_WORLD_OUTDOOR_LOOKUP_MATRIX;
    });
    if (!isUsed)
        return;
    GfxMatrix lookup;
    memcpy(lookup.m, RB_GetSceneFrame(source->input.data).world->outdoorLookupMatrix, sizeof(lookup.m));
    GfxMatrix objectToWorld = source->matrices[0];
    for (int32_t i = 0; i < 3; ++i)
        objectToWorld.m[3][i] += source->eyeOffset[i];
    // Moved a little towards the eye, so that a surface does not cover itself.
    const float *inverseView = R_GetCodeMatrix(source, CONST_SRC_CODE_VIEW_MATRIX + 1, 0);
    float offset[4];
    for (int32_t k = 0; k < 4; ++k)
        offset[k] = inverseView[8 + k] * -rdv.r_outdoorAwayBias.current.value;
    offset[2] += rdv.r_outdoorDownBias.current.value;
    GfxMatrix &out = source->matrices[matrixIndex];
    MatrixMultiply44(objectToWorld, lookup, &out);
    for (int32_t k = 0; k < 4; ++k)
        out.m[3][k] += offset[0] * lookup.m[0][k] + offset[1] * lookup.m[1][k] + offset[2] * lookup.m[2][k] + offset[3] * lookup.m[3][k];
    current = version;
}

static const GfxScaledPlacement s_worldPlacement = { { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f }, 1.0f }; // 0x10E291F4

// jb_mp_s: 0x10384EC0
static void RB_SetLightmap(GfxCmdBufSourceState *source, const GfxWorld *world, int32_t index)
{
    if (source->lightmapIndex == index)
        return;
    source->lightmapIndex = index;
    const GfxImage *primary = nullptr, *secondary = nullptr;
    const int32_t mode = rdv.r_lightMap.current.integer; // black, unchanged, white, gray
    if (index != NO_LIGHTMAP && index < world->lightmapCount)
    {
        primary = world->lightmaps[index].primary;
        secondary = world->lightmaps[index].secondary;
        if (mode != 1)
            primary = secondary = mode == 0 ? rgp.blackImage : mode == 2 ? rgp.whiteImage : rgp.grayImage;
        else if (rdv.sm_enable.current.enabled && RB_GetSceneFrame(source->input.data).sunIsMoved)
            primary = rgp.whiteImage;
    }
    source->input.codeImages[TEXTURE_SRC_CODE_LIGHTMAP_PRIMARY].image = primary;
    source->input.codeImages[TEXTURE_SRC_CODE_LIGHTMAP_SECONDARY].image = secondary;
}

static void RB_SetReflectionProbe(GfxCmdBufState *state, const GfxWorld *world, uint32_t index)
{
    const uint8_t sampler = state->pass->customSamplerFlags;
    if (sampler == NO_CUSTOM_SAMPLER || !world->reflectionProbes || index >= (uint32_t)world->reflectionProbeCount)
        return;
    const GfxImage *image = world->reflectionProbes[index].reflectionImage;
    if (image)
        R_SetSampler(sampler, state, REFLECTION_PROBE_SAMPLER_STATE, image);
}

// The view model has a near plane of its own. (From 0x1037DFB0)
static void RB_SetDepthHack(const GfxCmdBufContext &context, bool enable)
{
    GfxCmdBufSourceState *source = context.source;
    const uint32_t flags = enable ? 2 : 0;
    if (source->depthHackFlags != flags)
    {
        source->depthHackFlags = flags;
        for (const int32_t constant : { CONST_SRC_CODE_PROJECTION_MATRIX, CONST_SRC_CODE_VIEW_PROJECTION_MATRIX,
                 CONST_SRC_CODE_WORLD_VIEW_PROJECTION_MATRIX })
            ++source->matrixVersions[(constant - CONST_SRC_FIRST_CODE_MATRIX) / 4];
        float *depthFromClip = source->input.consts[CONST_SRC_CODE_DEPTH_FROM_CLIP];
        depthFromClip[3] = -depthFromClip[3];
        ++source->constVersions[CONST_SRC_CODE_DEPTH_FROM_CLIP];
    }
    // Shadow maps have all of the range.
    // SUQOS: DEVIATION - the DLL gives them the type -1, which R_ChangeDepthRange makes the range of the view model
    // when it is not set yet; a new target always has it.
    if (source->cameraView)
        R_ChangeDepthRange(context.state, enable ? GFX_DEPTH_RANGE_VIEWMODEL : GFX_DEPTH_RANGE_SCENE);
}

// ---- drawing ----

struct DrawPassContext
{
    GfxCmdBufContext context;
    const GfxSceneFrame &frame;
    const GfxWorld *world;
    GfxScenePassStats *stats;
    uint32_t passIndex;
    bool isFading;
    bool isLit; // the technique depends on the light: 0x103B4750 with technique 7
};

static void DrawIndexed(const DrawPassContext &pass, int32_t vertexCount, int32_t baseIndex, int32_t triCount)
{
    if (!triCount)
        return;
    const GfxDrawPrimArgs args = { vertexCount, triCount, baseIndex };
    R_DrawIndexedPrimitive(&pass.context.state->prim, &args);
    ++pass.stats->batches;
    pass.stats->triangles += triCount;
}

static void SetObjectArgs(const DrawPassContext &pass)
{
    RB_PrepareOutdoorMatrix(pass.context.source, pass.context.state->pass);
    R_SetupPassPerObjectArgs(pass.context.state);
}

static void SetPrimArgs(const DrawPassContext &pass)
{
    RB_PrepareOutdoorMatrix(pass.context.source, pass.context.state->pass);
    R_SetupPassPerPrimArgs(pass.context.state);
}

static void ClearStream(GfxCmdBufPrimState *prim, uint32_t stream)
{
    R_SetStreams(prim, stream, nullptr, 0, 0);
}

// jb_mp_s: 0x10366680
static void SetWorldStreams(const DrawPassContext &pass, const srfTriangles_t &tris)
{
    GfxCmdBufPrimState *prim = &pass.context.state->prim;
    R_SetStreams(prim, 0, (IDirect3DVertexBuffer9 *)pass.world->vd.worldVb, tris.firstVertex * sizeof(GfxWorldVertex), sizeof(GfxWorldVertex));
    const uint32_t layerStride = s_layerStride[prim->vertDeclType];
    if (layerStride)
        R_SetStreams(prim, 1, (IDirect3DVertexBuffer9 *)pass.world->vld.layerVb, tris.vertexLayerData, layerStride);
    else
        ClearStream(prim, 1);
    R_SetIndices(prim, g_worldIndexBuffer);
}

// Surfaces whose triangles lie behind each other go in one call. jb_mp_s: 0x1037FA00, 0x10366950 (lit), 0x10366730
static void R_DrawWorldSurfaces(const DrawPassContext &pass, const GfxDrawSurf *surfs, int32_t count)
{
    GfxCmdBufSourceState *source = pass.context.source;
    R_SetObjectPlacement(source, &s_worldPlacement);
    RB_SetDepthHack(pass.context, false);
    R_UpdateCodeConstant(source, CONST_SRC_CODE_FADE_ALPHA, 1.0f, 0.0f, 0.0f, 1.0f);
    int32_t lightmap = -1, probe = -1;
    const srfTriangles_t *first = nullptr;
    int32_t triCount = 0;
    const auto flush = [&] {
        if (!first)
            return;
        SetWorldStreams(pass, *first);
        DrawIndexed(pass, first->vertexCount, first->baseIndex, triCount);
        first = nullptr;
        triCount = 0;
    };
    if (!pass.isLit)
    {
        SetObjectArgs(pass);
        SetPrimArgs(pass);
    }
    for (int32_t i = 0; i < count; ++i)
    {
        const uint32_t *data = &pass.frame.primDrawSurfData[surfs[i].packed[0] & 0xFFFF];
        while (const uint32_t surfaceCount = *data++)
        {
            const uint16_t *ids = (const uint16_t *)data;
            data += (surfaceCount + 1) / 2;
            for (uint32_t k = 0; k < surfaceCount; ++k)
            {
                const GfxSurface &surface = pass.world->surfaces[ids[k]];
                ++pass.stats->surfaces;
                if (pass.isLit && (surface.lightmapIndex != lightmap || surface.reflectionProbeIndex != probe))
                {
                    flush();
                    lightmap = surface.lightmapIndex;
                    probe = surface.reflectionProbeIndex;
                    RB_SetReflectionProbe(pass.context.state, pass.world, probe);
                    RB_SetLightmap(source, pass.world, lightmap);
                    SetObjectArgs(pass);
                    SetPrimArgs(pass);
                }
                if (first && (first->firstVertex != surface.tris.firstVertex || first->baseIndex + 3 * triCount != surface.tris.baseIndex))
                    flush();
                if (!first)
                    first = &surface.tris;
                triCount += surface.tris.triCount;
            }
        }
    }
    flush();
}

// jb_mp_s: 0x1037D8B0
static bool SetModelStreams(GfxCmdBufPrimState *prim, const XSurface &surface)
{
    if (!R_EnsureSurfaceBuffers(const_cast<XSurface *>(&surface)))
        return false;
    R_SetStreams(prim, 0, (IDirect3DVertexBuffer9 *)surface.vb0, 0, sizeof(GfxPackedVertex));
    if (surface.vb1)
        R_SetStreams(prim, 1, (IDirect3DVertexBuffer9 *)surface.vb1, 0, sizeof(GfxPackedVertex1));
    else
        ClearStream(prim, 1);
    R_SetIndices(prim, (IDirect3DIndexBuffer9 *)surface.indexBuffer);
    return true;
}

// Relative to the eye, straight from the axes. jb_mp_s: 0x10365B80
static void SetPackedPlacement(GfxCmdBufSourceState *source, const GfxPackedPlacement &placement)
{
    for (const int32_t constant : { CONST_SRC_CODE_WORLD_MATRIX, CONST_SRC_CODE_WORLD_VIEW_MATRIX, CONST_SRC_CODE_WORLD_VIEW_PROJECTION_MATRIX,
             CONST_SRC_CODE_WORLD_OUTDOOR_LOOKUP_MATRIX })
        ++source->matrixVersions[(constant - CONST_SRC_FIRST_CODE_MATRIX) / 4];
    source->constVersions[CONST_SRC_CODE_WORLD_MATRIX] = source->matrixVersions[0];
    source->objectPlacement = nullptr;
    GfxMatrix &world = source->matrices[0];
    for (int32_t row = 0; row < 3; ++row)
    {
        for (int32_t k = 0; k < 3; ++k)
            world.m[row][k] = placement.axis[row][k] * placement.scale;
        world.m[row][3] = 0.0f;
        world.m[3][row] = placement.origin[row] - source->eyeOffset[row];
    }
    world.m[3][3] = 1.0f;
}

// jb_mp_s: 0x1037EC30, 0x10365E40 (lit), 0x10366060
static void R_DrawStaticModels(const DrawPassContext &pass, const GfxDrawSurf *surfs, int32_t count)
{
    GfxCmdBufSourceState *source = pass.context.source;
    GfxCmdBufState *state = pass.context.state;
    RB_SetDepthHack(pass.context, false);
    R_UpdateCodeConstant(source, CONST_SRC_CODE_FADE_ALPHA, 1.0f, 0.0f, 0.0f, 1.0f);
    for (int32_t i = 0; i < count; ++i)
    {
        const uint32_t *data = &pass.frame.primDrawSurfData[surfs[i].packed[0] & 0xFFFF];
        while (const uint32_t modelCount = *data++)
        {
            const uint32_t header = *data++;
            const uint16_t *ids = (const uint16_t *)data;
            data += (modelCount + 1) / 2;
            const XModel *model = pass.world->smodelDrawInsts[ids[0]].model;
            const XSurface &surface = model->surfs[model->lodInfo[header >> 8].surfIndex + (header & 0xFF)];
            if (!SetModelStreams(&state->prim, surface))
                continue;
            for (uint32_t k = 0; k < modelCount; ++k)
            {
                const GfxStaticModelDrawInst &inst = pass.world->smodelDrawInsts[ids[k]];
                ++pass.stats->surfaces;
                SetPackedPlacement(source, inst.placement);
                if (pass.isLit)
                {
                    RB_SetReflectionProbe(state, pass.world, inst.reflectionProbeIndex);
                    if (inst.lightingHandle)
                        RB_SetModelLightingCoords(source, inst.lightingHandle);
                }
                SetObjectArgs(pass);
                SetPrimArgs(pass);
                DrawIndexed(pass, surface.vertCount, 0, surface.triCount);
            }
        }
    }
    source->objectPlacement = nullptr;
}

// jb_mp_s: 0x1037F230
static void R_DrawBrushModels(const DrawPassContext &pass, const GfxDrawSurf *surfs, int32_t count)
{
    GfxCmdBufSourceState *source = pass.context.source;
    RB_SetDepthHack(pass.context, false);
    R_UpdateCodeConstant(source, CONST_SRC_CODE_FADE_ALPHA, 1.0f, 0.0f, 0.0f, 1.0f);
    for (int32_t i = 0; i < count; ++i)
    {
        const uint64_t key = R_GetDrawSurfKey(surfs[i]);
        const GfxBrushModelSurface &surface = pass.frame.bmodelSurfaces[surfs[i].packed[0] & 0xFFFF];
        ++pass.stats->surfaces;
        if (pass.isLit)
        {
            RB_SetLightmap(source, pass.world, (int32_t)R_GetDrawSurfField(key, DRAWSURF_CUSTOM_INDEX_SHIFT, 5));
            RB_SetReflectionProbe(pass.context.state, pass.world, R_GetDrawSurfField(key, DRAWSURF_REFLECTION_PROBE_SHIFT, 8));
        }
        R_SetObjectPlacement(source, surface.placement);
        SetObjectArgs(pass);
        SetPrimArgs(pass);
        const srfTriangles_t &tris = surface.surface->tris;
        SetWorldStreams(pass, tris);
        DrawIndexed(pass, tris.vertexCount, tris.baseIndex, tris.triCount);
    }
}

static bool SetEntityTime(const DrawPassContext &pass, const GfxEntity &entity)
{
    GfxCmdBufSourceState *source = pass.context.source;
    if (entity.materialTime == source->materialTime)
        return false;
    source->materialTime = entity.materialTime;
    R_SetGameTime(source, source->sceneDef.floatTime - entity.materialTime);
    R_SetupPass(pass.passIndex, pass.context.state, pass.isFading);
    return true;
}

// What changes with the entity: light, near plane, fading and its own time. False: the camera does not draw it.
static bool SetEntityState(const DrawPassContext &pass, uint64_t key, const GfxModelSurface &surface, bool isFirst)
{
    GfxCmdBufSourceState *source = pass.context.source;
    GfxCmdBufState *state = pass.context.state;
    if (!source->cameraView)
    {
        RB_SetDepthHack(pass.context, false);
        if (surface.kind == MODEL_SURF_SKINNED && surface.gfxEntIndex && SetEntityTime(pass, pass.frame.gfxEnts[surface.gfxEntIndex]))
            R_SetupPassCriticalPixelShaderArgs(state);
        return true;
    }
    if (!surface.gfxEntIndex)
        return false; // there was no room for its light: 0x103926A0
    const GfxEntity &entity = pass.frame.gfxEnts[surface.gfxEntIndex];
    if (pass.isLit || (surface.kind != MODEL_SURF_SKINNED && entity.renderFxFlags & RF_NEEDS_LIGHTING))
    {
        RB_SetModelLightingCoords(source, entity.lightingHandle);
        RB_SetReflectionProbe(state, pass.world, R_GetDrawSurfField(key, DRAWSURF_REFLECTION_PROBE_SHIFT, 8));
    }
    R_UpdateCodeConstant(source, CONST_SRC_CODE_FADE_ALPHA, surface.fadeAlpha, 0.0f, 0.0f, 1.0f);
    // The view model has its own near plane only in the picture, not in the image of the distances.
    RB_SetDepthHack(pass.context, entity.renderFxFlags & RF_DEPTHHACK && state->renderTargetId == R_RENDERTARGET_SCENE);
    if (SetEntityTime(pass, entity) || isFirst)
        R_SetupPassCriticalPixelShaderArgs(state);
    return true;
}

// The player has a finer shadow map. (In 0x1037DFB0, 0x10380170)
class PlayerShadow
{
public:
    PlayerShadow(GfxCmdBufSourceState *source, const GfxSceneFrame &frame, const GfxViewInfo &viewInfo, uint64_t key, bool isLit)
        : m_source(source)
    {
        if (!isLit || !viewInfo.useShadowMaps || !R_GetDrawSurfField(key, DRAWSURF_PLAYER_SHADOW_SHIFT, 1))
            return;
        const uint32_t light = R_GetDrawSurfField(key, DRAWSURF_PRIMARY_LIGHT_SHIFT, 8);
        const bool isSun = light && light == frame.world->sunPrimaryLightIndex;
        if (isSun ? !viewInfo.playerSunShadow.partition[0].info.drawSurfs
                  : !viewInfo.hasPlayerSpotShadow || viewInfo.playerSpotShadow.lightIndex != light)
            return;
        m_viewInfo = &viewInfo;
        m_slot = isSun ? TEXTURE_SRC_CODE_SHADOWMAP_SUN : TEXTURE_SRC_CODE_SHADOWMAP_SPOT;
        m_image = source->input.codeImages[m_slot].image;
        m_lookup = source->shadowLookupMatrixSource;
        source->input.codeImages[m_slot].image = gfxRenderTargets[R_RENDERTARGET_SHADOWMAP_PLAYERSUN].image;
        if (isSun)
            RB_SetSunShadowConstants(source, viewInfo.playerSunShadow, true);
        else
            R_UpdateCodeConstant(source, CONST_SRC_CODE_SPOT_SHADOWMAP_PIXEL_SIZE, 1.0f / 512.0f, 1.0f / 512.0f, 512.0f, 512.0f);
        RB_SetSpotShadowLookup(source, isSun ? viewInfo.playerSunShadow.lookupMatrix : viewInfo.playerSpotShadow.lookupMatrix);
    }
    ~PlayerShadow()
    {
        if (!m_viewInfo)
            return;
        m_source->input.codeImages[m_slot].image = m_image;
        if (m_slot == TEXTURE_SRC_CODE_SHADOWMAP_SUN)
            RB_SetSunShadowConstants(m_source, m_viewInfo->sunShadow, false);
        else
            R_UpdateCodeConstant(m_source, CONST_SRC_CODE_SPOT_SHADOWMAP_PIXEL_SIZE, 1.0f / 512.0f, 1.0f / 2048.0f, 512.0f, 2048.0f);
        if (m_lookup)
            RB_SetSpotShadowLookup(m_source, *m_lookup);
    }
    PlayerShadow(const PlayerShadow &) = delete;
    PlayerShadow &operator=(const PlayerShadow &) = delete;

private:
    GfxCmdBufSourceState *m_source;
    const GfxViewInfo *m_viewInfo = nullptr;
    MaterialTextureSource m_slot = TEXTURE_SRC_CODE_SHADOWMAP_SUN;
    const GfxImage *m_image = nullptr;
    const GfxMatrix *m_lookup = nullptr;
};

// Rigid: 0x1037DFB0; skinned: 0x10380170
static void R_DrawModels(const DrawPassContext &pass, const GfxDrawSurf *surfs, int32_t count)
{
    GfxCmdBufSourceState *source = pass.context.source;
    GfxCmdBufState *state = pass.context.state;
    R_UpdateCodeConstant(source, CONST_SRC_CODE_FADE_ALPHA, 1.0f, 0.0f, 0.0f, 1.0f);
    bool isFirst = true;
    for (int32_t i = 0; i < count; ++i)
    {
        const uint64_t key = R_GetDrawSurfKey(surfs[i]);
        const GfxModelSurface &surface = pass.frame.modelSurfaces[surfs[i].packed[0] & 0xFFFF];
        ++pass.stats->surfaces;
        if (!SetEntityState(pass, key, surface, isFirst))
            continue;
        isFirst = false;
        if (!SetModelStreams(&state->prim, *surface.surface))
            continue;
        if (surface.kind == MODEL_SURF_SKINNED)
        {
            R_SetObjectPlacement(source, &source->skinnedPlacement);
            R_SetStreams(&state->prim, 0, s_skinnedVerts.buffer, surface.skinnedVertex * sizeof(GfxPackedVertex), sizeof(GfxPackedVertex));
        }
        else
        {
            R_SetObjectPlacement(source, &surface.placement);
        }
        SetObjectArgs(pass);
        SetPrimArgs(pass);
        DrawIndexed(pass, surface.surface->vertCount, 0, surface.surface->triCount);
    }
    RB_SetDepthHack(pass.context, false);
}

// The place of a mesh's indices among those of the frame, or -1.
template <typename Mesh>
static int32_t GetFirstIndex(const Mesh &mesh, const uint16_t *indices, int32_t indexCount)
{
    if (mesh.indices < indices || mesh.indices + 3 * (size_t)mesh.triCount > indices + indexCount)
        return -1;
    return (int32_t)(mesh.indices - indices);
}

// jb_mp_s: 0x1037F790, constants: 0x1037D180
static void R_DrawCodeMeshes(const DrawPassContext &pass, const GfxDrawSurf *surfs, int32_t count)
{
    GfxCmdBufSourceState *source = pass.context.source;
    GfxCmdBufPrimState *prim = &pass.context.state->prim;
    R_SetObjectPlacement(source, &s_worldPlacement);
    RB_SetDepthHack(pass.context, false);
    R_SetStreams(prim, 0, s_codeMeshVerts.buffer, 0, sizeof(GfxPackedVertex));
    ClearStream(prim, 1);
    R_SetIndices(prim, s_codeMeshIndices.buffer);
    for (int32_t i = 0; i < count; ++i)
    {
        const GfxCodeMesh &mesh = pass.frame.codeMeshes[surfs[i].packed[0] & 0xFFFF];
        ++pass.stats->surfaces;
        for (int32_t k = 0; k < std::min<int32_t>(mesh.argCount, 2); ++k)
            R_SetCodeConstantFromVec4(source, CONST_SRC_CODE_CODE_MESH_ARG_0 + k, pass.frame.codeMeshArgs[mesh.argOffset + k]);
        const int32_t firstIndex = GetFirstIndex(mesh, pass.frame.codeMeshIndices, pass.frame.codeMeshIndexCount);
        if (firstIndex < 0)
            R_Error(GFX_ERR_DROP, "A code mesh has indices from outside of the frame\n");
        SetObjectArgs(pass);
        SetPrimArgs(pass);
        // Meshes behind each other without constants go in one call.
        int32_t triCount = (int32_t)mesh.triCount;
        while (!mesh.argCount && i + 1 < count)
        {
            const GfxCodeMesh &next = pass.frame.codeMeshes[surfs[i + 1].packed[0] & 0xFFFF];
            if (next.argCount || next.indices != mesh.indices + 3 * triCount)
                break;
            triCount += next.triCount;
            ++pass.stats->surfaces;
            ++i;
        }
        DrawIndexed(pass, pass.frame.codeMeshVertCount, firstIndex, triCount);
    }
}

// jb_mp_s: 0x1037ED90
static void R_DrawMarkMeshes(const DrawPassContext &pass, const GfxDrawSurf *surfs, int32_t count)
{
    GfxCmdBufSourceState *source = pass.context.source;
    GfxCmdBufPrimState *prim = &pass.context.state->prim;
    R_SetObjectPlacement(source, &s_worldPlacement);
    RB_SetDepthHack(pass.context, false);
    R_UpdateCodeConstant(source, CONST_SRC_CODE_FADE_ALPHA, 1.0f, 0.0f, 0.0f, 1.0f);
    R_SetStreams(prim, 0, s_markVerts.buffer, 0, sizeof(GfxMarkVertex));
    ClearStream(prim, 1);
    R_SetIndices(prim, s_markIndices.buffer);
    for (int32_t i = 0; i < count; ++i)
    {
        const uint64_t key = R_GetDrawSurfKey(surfs[i]);
        const GfxMarkMesh &mesh = pass.frame.markMeshes[surfs[i].packed[0] & 0xFFFF];
        ++pass.stats->surfaces;
        if (pass.isLit)
        {
            const uint32_t modelType = mesh.modelTypeAndSurf & 0xC0;
            if (modelType == 0x80) // on a static model
            {
                const uint16_t handle = pass.world->smodelDrawInsts[mesh.modelIndex].lightingHandle;
                if (handle)
                    RB_SetModelLightingCoords(source, handle);
            }
            else if (modelType == 0xC0) // on an entity
            {
                RB_SetModelLightingCoords(source, mesh.modelIndex);
            }
            else
            {
                RB_SetLightmap(source, pass.world, (int32_t)R_GetDrawSurfField(key, DRAWSURF_CUSTOM_INDEX_SHIFT, 5));
            }
            RB_SetReflectionProbe(pass.context.state, pass.world, R_GetDrawSurfField(key, DRAWSURF_REFLECTION_PROBE_SHIFT, 8));
        }
        const int32_t firstIndex = GetFirstIndex(mesh, pass.frame.markMeshIndices, pass.frame.markMeshIndexCount);
        if (firstIndex < 0)
            R_Error(GFX_ERR_DROP, "A mark has indices from outside of the frame\n");
        SetObjectArgs(pass);
        SetPrimArgs(pass);
        DrawIndexed(pass, pass.frame.markMeshVertCount, firstIndex, (int32_t)mesh.triCount);
    }
}

// How the squares of a cloud are drawn out along its movement, on the screen. jb_mp_s: 0x1037D4D0
static void SetParticleCloudConstants(GfxCmdBufSourceState *source, const GfxParticleCloud &cloud)
{
    const float radius = cloud.radius[0], length = cloud.radius[1];
    float matrix[4] = { radius, 0.0f, 0.0f, length };
    float dir[3];
    bool moves = false;
    for (int32_t i = 0; i < 3; ++i)
    {
        dir[i] = cloud.endpos[i] - cloud.placement.origin[i];
        moves |= dir[i] * dir[i] > 0.000025f;
    }
    if (radius != length && moves)
    {
        Normalize3(dir);
        const auto &view = source->viewParms.viewMatrix.m;
        const float x = length * (dir[0] * view[0][0] + dir[1] * view[1][0] + dir[2] * view[2][0]);
        const float y = length * (dir[0] * view[0][1] + dir[1] * view[1][1] + dir[2] * view[2][1]);
        if (x >= 0.005f || y >= 0.005f)
        {
            const float onScreen = sqrtf(x * x + y * y);
            const float scale = radius / onScreen;
            const float along = radius <= onScreen ? 1.0f : scale; // never shorter than it is wide
            matrix[0] = scale * y;
            matrix[1] = scale * -x;
            matrix[2] = along * x;
            matrix[3] = along * y;
        }
    }
    R_SetCodeConstantFromVec4(source, CONST_SRC_CODE_PARTICLE_CLOUD_MATRIX, matrix);
    constexpr float toFloat = 1.0f / 255.0f;
    R_SetCodeConstant(source, CONST_SRC_CODE_PARTICLE_CLOUD_COLOR, cloud.color[2] * toFloat, cloud.color[1] * toFloat,
        cloud.color[0] * toFloat, cloud.color[3] * toFloat);
}

// jb_mp_s: 0x1037DE00
static void R_DrawParticleClouds(const DrawPassContext &pass, const GfxDrawSurf *surfs, int32_t count)
{
    static_assert(sizeof(FxScaledPlacement) == sizeof(GfxScaledPlacement));
    GfxCmdBufSourceState *source = pass.context.source;
    GfxCmdBufState *state = pass.context.state;
    RB_SetDepthHack(pass.context, false);
    R_SetIndices(&state->prim, s_cloudIndices.buffer);
    R_SetStreams(&state->prim, 0, s_cloudVerts.buffer, 0, sizeof(GfxParticleVertex));
    ClearStream(&state->prim, 1);
    for (int32_t i = 0; i < count; ++i)
    {
        const GfxParticleCloud &cloud = pass.frame.clouds[surfs[i].packed[0] & 0xFFFF];
        ++pass.stats->surfaces;
        SetParticleCloudConstants(source, cloud);
        // The colour is a stable constant.
        R_SetupPass(pass.passIndex, state, pass.isFading);
        R_SetupPassCriticalPixelShaderArgs(state);
        R_SetObjectPlacement(source, (const GfxScaledPlacement *)&cloud.placement);
        SetObjectArgs(pass);
        SetPrimArgs(pass);
        DrawIndexed(pass, 4 * CLOUD_PARTICLE_COUNT, 0, 2 * CLOUD_PARTICLE_COUNT);
    }
}

static void DrawByType(const DrawPassContext &pass, uint32_t type, const GfxDrawSurf *surfs, int32_t count)
{
    switch (type)
    {
    case SF_TRIANGLES: return R_DrawWorldSurfaces(pass, surfs, count);
    case SF_STATICMODEL_RIGID: return R_DrawStaticModels(pass, surfs, count);
    case SF_BMODEL: return R_DrawBrushModels(pass, surfs, count);
    case SF_XMODEL_RIGID:
    case SF_XMODEL_SKINNED: return R_DrawModels(pass, surfs, count);
    case SF_CODE_MESH: return R_DrawCodeMeshes(pass, surfs, count);
    case SF_MARK_MESH: return R_DrawMarkMeshes(pass, surfs, count);
    case SF_PARTICLE_CLOUD: return R_DrawParticleClouds(pass, surfs, count);
    default: R_Error(GFX_ERR_FATAL, "Draw surface type %i is not made by this renderer\n", type);
    }
}

// ---- techniques ----

static bool HasImage(const GfxCmdBufSourceState *source, MaterialTextureSource image)
{
    return source->input.codeImages[image].image != nullptr;
}

// jb_mp_s: 0x10387350
static bool R_SetMaterialTechnique(const GfxCmdBufContext &context, const Material *material, uint32_t surfType, int32_t techType)
{
    const MaterialTechnique *technique = Material_GetTechnique(material, techType);
    if (!technique)
        return false;
    if (technique->flags & TECHNIQUE_FLAG_NEEDS_RESOLVED_POST_SUN && !HasImage(context.source, TEXTURE_SRC_CODE_RESOLVED_POST_SUN))
        return false;
    if (technique->flags & TECHNIQUE_FLAG_NEEDS_RESOLVED_SCENE && !HasImage(context.source, TEXTURE_SRC_CODE_RESOLVED_SCENE))
        return false;
    if (techType == TECHNIQUE_EMISSIVE && technique->flags & TECHNIQUE_FLAG_NEEDS_SPOT_CONSTS
        && !context.source->constVersions[CONST_SRC_CODE_LIGHT_SPOTFACTORS])
        return false;
    int32_t vertDecl = g_surfTypeVertexDecl[surfType];
    if (vertDecl == VERTDECL_WORLD && technique->flags & TECHNIQUE_FLAG_USES_WORLD_VERT_FORMAT)
        vertDecl += material->techniqueSet->worldVertFormat;
    GfxCmdBufState *state = context.state;
    state->material = material;
    state->technique = technique;
    state->techType = techType;
    state->prim.vertDeclType = vertDecl;
    return true;
}

// jb_mp_s: 0x10387280
static bool R_SetPrepassMaterial(const GfxCmdBufContext &context, const Material *material, uint64_t key, int32_t techType)
{
    const uint32_t type = R_GetDrawSurfField(key, DRAWSURF_SURF_TYPE_SHIFT, 4);
    const uint32_t prepass = R_GetDrawSurfField(key, DRAWSURF_PREPASS_SHIFT, 2);
    if (type >= SF_CODE_MESH || prepass == DEPTH_PREPASS_NONE)
        return false;
    if (prepass == DEPTH_PREPASS_STANDARD && material->stateFlags & STATE_FLAG_CULL_BACK)
        material = rgp.depthPrepassMaterial;
    return R_SetMaterialTechnique(context, material, type, techType);
}

// jb_mp_s: 0x1039AFB0
static int32_t R_GetLitTechType(const GfxViewInfo &viewInfo, const GfxSceneFrame &frame, uint64_t key)
{
    const uint32_t light = R_GetDrawSurfField(key, DRAWSURF_PRIMARY_LIGHT_SHIFT, 8);
    uint32_t kind = light < (uint32_t)viewInfo.lightCount ? viewInfo.lights[light].type : 0;
    if (kind > PRIMARY_LIGHT_OMNI)
        kind = PRIMARY_LIGHT_NONE;
    if (kind && viewInfo.useShadowMaps && BitTest(frame.lightHasShadowMap, light))
        kind += 3;
    return g_drawMethod.litTechTypes[R_GetDrawSurfField(key, DRAWSURF_SURF_TYPE_SHIFT, 4)][kind][R_GetDrawSurfField(key, DRAWSURF_LOD_SHIFT, 1)];
}

// jb_mp_s: 0x103B4990, 0x103B4750
int32_t RB_DrawSurfs(const GfxCmdBufContext &context, const GfxDrawSurfListInfo &info, bool drawFading, GfxScenePassStats *stats)
{
    GfxCmdBufSourceState *source = context.source;
    GfxCmdBufState *state = context.state;
    R_Set3D(source);
    if (source->viewportIsDirty)
    {
        const GfxViewport viewport = R_GetViewport(source);
        R_SetViewport(state, &viewport);
        R_UpdateViewport(source, &viewport);
    }
    const GfxSceneFrame &frame = RB_GetSceneFrame(source->input.data);
    const GfxViewInfo &viewInfo = frame.viewInfos[info.viewIndex];
    R_SetCodeConstant(source, CONST_SRC_CODE_CODE_MESH_ORIGIN, 0.0f, 0.0f, 0.0f, 0.0f);
    if (info.viewOrigin[3] == 0.0f)
        R_SetCodeConstant(source, CONST_SRC_CODE_EYE_OFFSET, 0.0f, 0.0f, 0.0f, 0.0f);
    else
        R_SetCodeConstant(source, CONST_SRC_CODE_EYE_OFFSET, info.viewOrigin[0], info.viewOrigin[1], info.viewOrigin[2], 0.0f);

    // Everything but the object.
    const auto getGroup = [&](int32_t i) { return R_GetDrawSurfKey(info.drawSurfs[i]) & ~(uint64_t)0xFFFF; };
    int32_t first = 0;
    while (first < info.drawSurfCount)
    {
        const uint64_t key = getGroup(first);
        const bool isFading = R_GetDrawSurfField(key, DRAWSURF_FADE_SHIFT, 1) != 0;
        if (isFading && !drawFading)
            break;
        int32_t end = first + 1;
        while (end < info.drawSurfCount && getGroup(end) == key)
            ++end;
        const GfxDrawSurf *surfs = &info.drawSurfs[first];
        const int32_t count = end - first;
        first = end;
        const Material *material = g_sortedMaterials[R_GetDrawSurfField(key, DRAWSURF_MATERIAL_SHIFT, 11)];
        const uint32_t type = R_GetDrawSurfField(key, DRAWSURF_SURF_TYPE_SHIFT, 4);
        const bool isLit = info.baseTechType == TECHNIQUE_LIT;
        bool canDraw;
        if (info.baseTechType == TECHNIQUE_DEPTH_PREPASS || info.baseTechType == TECHNIQUE_BUILD_FLOAT_Z)
            canDraw = R_SetPrepassMaterial(context, material, key, info.baseTechType);
        else
            canDraw = R_SetMaterialTechnique(context, material, type,
                isLit ? R_GetLitTechType(viewInfo, frame, key) : info.baseTechType);
        if (!canDraw)
        {
            // Many materials have no part in the depth prepass.
            if (info.baseTechType > TECHNIQUE_BUILD_FLOAT_Z)
                stats->missingTechniques += count;
            continue;
        }
        if (isLit)
        {
            RB_SetShadowableLight(source, R_GetDrawSurfField(key, DRAWSURF_PRIMARY_LIGHT_SHIFT, 8), &viewInfo);
            R_SetCodeImageTexture(source, TEXTURE_SRC_CODE_DYNAMIC_SHADOWS, rgp.whiteImage);
        }
        const PlayerShadow playerShadow(source, frame, viewInfo, key, isLit);
        for (uint32_t passIndex = 0; passIndex < state->technique->passCount; ++passIndex)
        {
            if (source->materialTime != 0.0f)
            {
                source->materialTime = 0.0f;
                R_SetGameTime(source, source->sceneDef.floatTime);
            }
            // SUQOS: DEVIATION - the DLL ends with an error in R_SetupPass here.
            const MaterialVertexDeclaration *decl = state->technique->passArray[passIndex].vertexDecl;
            if (!decl || !decl->decl[state->prim.vertDeclType])
            {
                stats->missingTechniques += count;
                break;
            }
            const DrawPassContext pass = { context, frame, frame.world, stats, passIndex, isFading && isLit, isLit };
            R_SetupPass(passIndex, state, pass.isFading);
            R_SetupPassCriticalPixelShaderArgs(state);
            DrawByType(pass, type, surfs, count);
        }
    }
    RB_SetDepthHack(context, false);
    return first;
}

} // namespace qos
