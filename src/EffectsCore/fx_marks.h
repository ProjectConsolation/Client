#pragma once

// Impact marks: pieces of the surfaces that were hit, drawn once more with the material of the mark.
// The limits are the DLL's. A mark stays, without fading, until the room is needed for a new one; then the one that
// was drawn the longest time ago goes.

#include "fx_draw.h"

namespace qos
{

constexpr int32_t FX_MARKS_LIMIT = 512;
constexpr int32_t FX_TRI_GROUP_LIMIT = 1024;
constexpr int32_t FX_POINT_GROUP_LIMIT = 1536;
constexpr int32_t FX_MARK_ENTITY_LIMIT = 1024;
constexpr int32_t FX_MARK_MAX_TRIS = 96;    // of one mark
constexpr int32_t FX_MARK_MAX_POINTS = 288; // of one mark
constexpr int32_t FX_MARK_MAX_MODELS = 32;  // of one entity
constexpr int32_t FX_MARK_FREE = -1;        // FxMark::frameCountDrawn
constexpr int32_t FX_MARK_GROUP_NONE = -1;

// GfxMarkContext::modelTypeAndSurf
enum MarkModelType : uint8_t
{
    MARK_MODEL_TYPE_WORLD_BRUSH = 0x40,
    MARK_MODEL_TYPE_WORLD_MODEL = 0x80,
    MARK_MODEL_TYPE_ENT_MODEL = 0xC0,
    MARK_MODEL_TYPE_MASK = 0xC0,
    MARK_MODEL_SURF_MASK = 0x3F,
};

struct FxMarkTri
{
    uint16_t indices[3];
    GfxMarkContext context;
};
static_assert(sizeof(FxMarkTri) == 12);

struct FxMarkPoint
{
    float xyz[3]; // of a mark on an entity: relative to the bone
    float lmapCoord[2];
    float normal[3];
};
static_assert(sizeof(FxMarkPoint) == 32);

// The DLL links groups by byte offsets, this by indices.
struct FxTriGroup
{
    uint16_t indices[2][3];
    GfxMarkContext context;
    uint8_t triCount;
    uint8_t unused;
    int32_t next;
};
static_assert(sizeof(FxTriGroup) == 24);

struct FxPointGroup
{
    FxMarkPoint points[2];
    int32_t next;
};
static_assert(sizeof(FxPointGroup) == 68);

// 0x40 bytes in the DLL.
struct FxMark
{
    uint16_t prevMark;
    uint16_t nextMark;
    int32_t frameCountDrawn;
    float origin[3];
    float radius;
    float texCoordAxis[3];
    uint8_t nativeColor[4];
    Material *material;
    GfxMarkContext context;
    uint8_t triCount;
    uint16_t pointCount;
    int32_t tris;
    int32_t points;
};

struct FxMarksSystem
{
    int32_t frameCount;
    uint16_t firstFreeMarkHandle;
    uint16_t firstActiveWorldMarkHandle;
    uint16_t entFirstMarkHandles[FX_MARK_ENTITY_LIMIT];
    int32_t firstFreeTriGroup;
    int32_t firstFreePointGroup;
    FxMark marks[FX_MARKS_LIMIT];
    FxTriGroup triGroups[FX_TRI_GROUP_LIMIT];
    FxPointGroup pointGroups[FX_POINT_GROUP_LIMIT];
    bool noMarks; // nothing sets it in the DLL
};
extern FxMarksSystem fx_marksSystem; // 0x1157C880

enum MarkFragmentsAgainst : int32_t
{
    MARK_FRAGMENTS_AGAINST_BRUSHES = 0,
    MARK_FRAGMENTS_AGAINST_MODELS = 1, // static models and, when asked for, entities
};

struct FxMarkFragments
{
    MarkFragmentsAgainst against;
    bool againstEntities; // fx_marks_ents: also entities 12 to 1023 with models that the mark reaches, up to 32
    float origin[3];
    float axis[3][3]; // forward is out of the surface; the others are the directions of the texture
    float radius;
    float viewOffset[3];
    Material *material;
    int32_t maxTris;
    int32_t maxPoints;
};

// One piece per call: all of the world, or one static model, or one model of an entity. origin and texCoordAxis are in
// the space of the points. The tris may be sorted in place.
using FxMarkFragmentsCallback = void (*)(void *context, int32_t triCount, FxMarkTri *tris, int32_t pointCount,
    const FxMarkPoint *points, const float *origin, const float *texCoordAxis);

// R_MarkFragments_Begin to R_MarkFragments_Go (0x1036A6A0, 0x1025B470, 0x1036BE80): cuts the surfaces that a mark
// touches. It belongs to the renderer (r_marks.cpp), which knows the triangles. Without it there are no marks.
using FxMarkFragmentsFunc = void (*)(
    const FxMarkFragments &fragments, FxMarkFragmentsCallback callback, void *callbackContext);
void FX_SetMarkFragments(FxMarkFragmentsFunc markFragments);

void FX_InitMarksSystem(FxMarksSystem *marksSystem);
void FX_BeginMarks();
// A decal elem.
void FX_CreateImpactMark(const FxElemDef *elemDef, const FxSpatialFrame *spatialFrame, int32_t randomSeed);
void FX_ImpactMark(Material *worldMaterial, Material *modelMaterial, const float *origin, const float *quat,
    float rotation, float radius, const uint8_t *nativeColor);

// When the models of an entity change, the marks on models that it keeps must keep their places.
struct FxMarkDObjUpdateContext
{
    const XModel *models[FX_MARK_MAX_MODELS];
    uint32_t modelParentBones[FX_MARK_MAX_MODELS]; // script strings, 0 for the first model
    int32_t modelCount;
};
// Before the change, with the old models, or 0 of them. jb_mp_s: 0x1025C160
void FX_MarkEntBeginDobjUpdate(FxMarkDObjUpdateContext *context, const XModel *const *models,
    const uint32_t *modelParentBones, int32_t modelCount);
// After it, with the new ones. jb_mp_s: 0x1025C700
void FX_MarkEntEndDobjUpdate(const FxMarkDObjUpdateContext *context, int32_t entnum, const XModel *const *models,
    const uint32_t *modelParentBones, int32_t modelCount);
void FX_MarkEntDetachAll(int32_t entnum);

// ---- drawing: what the renderer calls for the marks it can see ----

void FX_GenerateMarkVertsForWorld();
// smodelVisLods: one byte for each static model, 0 when it is not drawn.
void FX_GenerateMarkVertsForStaticModels(const uint8_t *smodelVisLods);

struct FxMarkEntLighting
{
    uint16_t lightHandle;
    uint8_t reflectionProbeIndex;
    uint8_t primaryLightIndex;
};
// False when marks on entities are off; then the other two must not be called.
bool FX_BeginGeneratingMarkVertsForEntModels(uint32_t *indexCount);
// An entity that is one model, among them the view model.
void FX_GenerateMarkVertsForEntXModel(
    int32_t entnum, uint32_t *indexCount, const FxMarkEntLighting &lighting, const FxScaledPlacement *placement);
// boneMatrices: of all bones of the entity's models, one model after the other.
void FX_GenerateMarkVertsForEntDObj(int32_t entnum, uint32_t *indexCount, const FxMarkEntLighting &lighting,
    const XModel *const *models, int32_t modelCount, const DObjAnimMat *boneMatrices);
void FX_EndGeneratingMarkVertsForEntModels();

} // namespace qos
