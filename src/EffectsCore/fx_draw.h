#pragma once

// What effects give the renderer: vertices, draw surfaces, models, lights and particle clouds.

#include "fx_system.h"

#include "database/zone/load_render.h"

namespace qos
{

// The same as the GfxScaledPlacement of gfx_d3d/r_state.h, which needs the headers of the renderer.
struct FxScaledPlacement
{
    float quat[4];
    float origin[3];
    float scale;
};
static_assert(sizeof(FxScaledPlacement) == 32);

struct GfxParticleCloud
{
    FxScaledPlacement placement;
    float endpos[3]; // where its particles were one unit of time before
    uint8_t color[4];
    float radius[2];
    uint32_t pad[2];
};
static_assert(sizeof(GfxParticleCloud) == 64);

struct GfxMarkContext
{
    uint8_t lmapIndex; // of a mark on a model of an entity: the bone in that model
    uint8_t primaryLightIndex;
    uint8_t reflectionProbeIndex;
    uint8_t modelTypeAndSurf; // MarkModelType and, of an entity, the number of the model
    uint16_t modelIndex;      // of a static model or an entity. For drawing on an entity: its lighting handle
};
static_assert(sizeof(GfxMarkContext) == 6);

struct GfxMarkVertex
{
    float xyz[3];
    float binormalSign;
    uint8_t color[4];
    float texCoord[2];
    float lmapCoord[2];
    uint8_t normal[4];
    uint8_t tangent[4];
};
static_assert(sizeof(GfxMarkVertex) == 44);

constexpr uint32_t FX_MODEL_RENDER_FX_FLAGS = 7;
constexpr int32_t GFX_PARTICLE_CLOUD_LIMIT = 256; // in one frame, for the renderer
constexpr int32_t GFX_CODE_MESH_SURF_LIMIT = 2048;
constexpr int32_t GFX_MARK_MESH_SURF_LIMIT = 768;

// The renderer's side. Without a function, the things it stands for are not drawn.
struct FxRenderer
{
    // Locks the dynamic vertex buffer of the frame. (R_BeginCodeMeshVerts 0x101531C0, R_EndCodeMeshVerts 0x10152CE0)
    void (*beginCodeMeshVerts)() = nullptr;
    void (*endCodeMeshVerts)() = nullptr;
    // Place for vertices or indices, null when the frame's buffer is full. baseVertex is what indices count from.
    // The DLL counts asked for room even when it does not get it.
    GfxPackedVertex *(*reserveCodeMeshVerts)(int32_t vertCount, uint16_t *baseVertex) = nullptr;
    uint16_t *(*reserveCodeMeshIndices)(int32_t indexCount) = nullptr;
    // Shader constants of a surface. (0x10152BB0)
    float (*(*reserveCodeMeshArgs)(int32_t argCount, uint32_t *argOffset))[4] = nullptr;
    // R_AddCodeMeshDrawSurf, 0x10152F80. The sort key is that of the material (Material::drawSurf). Surfaces of the
    // same key are drawn in the order in which they are added.
    void (*addCodeMeshDrawSurf)(Material *material, const uint16_t *indices, uint32_t indexCount, uint32_t argOffset,
        uint32_t argCount, const char *fxName) = nullptr;
    // R_AddParticleCloudToScene, 0x101530C0. Null when there is no room.
    GfxParticleCloud *(*addParticleCloud)(Material *material) = nullptr;
    // R_FilterXModelIntoScene, 0x103A70A0. lightingHandle belongs to the elem and keeps the place of its cached light.
    void (*addModel)(XModel *model, const FxScaledPlacement *placement, uint16_t *lightingHandle,
        uint32_t renderFxFlags, float materialTime) = nullptr;
    // R_AddOmniLightToScene, 0x103C4370, and R_AddSpotLightToScene, 0x103C7280. Colours are r, g, b from 0 to 1.
    void (*addOmniLight)(const float *origin, float radius, const float *rgb) = nullptr;
    void (*addSpotLight)(const float *origin, const float *dir, float radius, const float *rgb) = nullptr;

    // Marks have a dynamic vertex buffer of their own (0x10153140).
    void (*beginMarkMeshVerts)() = nullptr;
    void (*endMarkMeshVerts)() = nullptr;
    GfxMarkVertex *(*reserveMarkMeshVerts)(int32_t vertCount, uint16_t *baseVertex) = nullptr;
    uint16_t *(*reserveMarkMeshIndices)(int32_t indexCount) = nullptr;
    // R_AddMarkMeshDrawSurf, 0x10152E40.
    void (*addMarkMeshDrawSurf)(Material *material, const GfxMarkContext &context, const uint16_t *indices,
        uint32_t indexCount) = nullptr;
};
void FX_SetRenderer(const FxRenderer &renderer);
extern FxRenderer fx_renderer;

// The part of an elem's look that does not need its samples again.
struct FxElemPreVisualState
{
    float sampleLerp;
    float sampleLerpInv;
    const FxElemDef *elemDef;
    const FxElemVisStateSample *refState; // the sample before; the one after follows it
    int32_t randomSeed;
    uint32_t distanceFade; // 0 to 255
};
void FX_SetupVisualState(
    const FxElemDef *elemDef, int32_t randomSeed, float normTime, FxElemPreVisualState *preVisState);
// Colour and rotation.
void FX_EvaluateVisualState(const FxElemPreVisualState *preVisState, float msecLifeSpan, FxElemVisualState *visState);
void FX_EvaluateSize(const FxElemPreVisualState *preVisState, FxElemVisualState *visState);

// A normal of length 1 as the renderer's four bytes, rounded or cut off.
void FX_PackUnitVec(const float *unitVec, uint8_t *packed);
void FX_PackUnitVecTruncated(const float *unitVec, uint8_t *packed);

// ---- the frame ----

// Models and lights. Before the renderer collects its scene.
void FX_AddNonSpriteDrawSurfs();

struct FxGenerateVertsCmd
{
    FxSystem *system;
    float tanHalfFovY; // of the view
    bool enable;
    bool draw;
    bool drawSpriteEffect;
    bool drawNonSpriteEffect;
    bool drawTrailsEffect;
};
void FX_FillGenerateVertsCmd(FxGenerateVertsCmd *cmd);
// Sprites, tails, clouds and trails. May run on another thread.
void FX_GenerateVerts(const FxGenerateVertsCmd *cmd);

struct FxPostLight
{
    float begin[3];
    float end[3];
    float radius;
    uint8_t color[4];
    Material *material;
};
void FX_PostLight_Add(const FxPostLight &postLight);

} // namespace qos
