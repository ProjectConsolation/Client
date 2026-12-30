#pragma once

// Shared by the files of the scene. Offsets in comments are those of the 32-bit structs in jb_mp_s.dll.

#include "r_scene.h"

#include "../r_rendercmds.h"
#include "../rb_backend.h"
#include "../rb_tess.h"

#include "EffectsCore/fx_draw.h"
#include "database/zone/load_world.h"
#include "xanim/dobj.h"
#include "xanim/xmodel.h"

#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

namespace qos
{

// ---- draw surfaces ----

// The 64 bits of a GfxDrawSurf, from the functions that make and read it (0x1038DD50, 0x103C6D90, 0x103C5C90,
// 0x103B4750). It sorts as a number; the sort key of the material leads.
enum GfxDrawSurfShift : int32_t
{
    DRAWSURF_OBJECT_ID_SHIFT = 0,         // 16 bits: what to draw, by the type
    DRAWSURF_CUSTOM_INDEX_SHIFT = 16,     // 5: lightmap (brush models, marks); 1 for materials that cast shadows
    DRAWSURF_REFLECTION_PROBE_SHIFT = 21, // 8
    DRAWSURF_MATERIAL_SHIFT = 29,         // 11: place among the sorted materials
    DRAWSURF_PREPASS_SHIFT = 40,          // 2: GfxDepthPrepassType
    DRAWSURF_PRIMARY_LIGHT_SHIFT = 42,    // 8
    DRAWSURF_PLAYER_SHADOW_SHIFT = 50,    // 1: lit with the shadow map of the player alone
    DRAWSURF_SURF_TYPE_SHIFT = 51,        // 4: GfxSurfType
    DRAWSURF_LOD_SHIFT = 55,              // 1: far away, the techniques for that are used
    DRAWSURF_SORT_KEY_SHIFT = 56,         // 6: Material::sortKey, one less for the view model
    DRAWSURF_FADE_SHIFT = 62,             // 1: blended by its alpha, after the others
};

enum GfxSurfType : uint32_t // functions at 0x104BC684
{
    SF_TRIANGLES = 0,          // world surfaces: 0x1037FA00
    SF_STATICMODEL_RIGID = 1,  // 0x1037EC30
    SF_STATICMODEL_DYNAMIC = 2, // static model without buffers of its own: 0x10380C30
    SF_BMODEL = 3,             // 0x1037F230
    SF_XMODEL_RIGID = 4,       // 0x1037DFB0
    SF_XMODEL_DYNAMIC = 5,     // rigid, without buffers of its own: 0x1037FB60
    SF_XMODEL_SKINNED = 6,     // 0x10380170
    SF_TYPE_7 = 7,             // 44-byte vertices with buffers of their own: 0x1037D9D0. Who adds them is not known
    SF_CODE_MESH = 8,          // 0x1037F790
    SF_MARK_MESH = 9,          // 0x1037ED90
    SF_PARTICLE_CLOUD = 10,    // 0x1037DE00
};

enum GfxDepthPrepassType : uint32_t // 0x1038DD50
{
    DEPTH_PREPASS_STANDARD = 0, // one material for all of them
    DEPTH_PREPASS_CUSTOM = 1,   // alpha tested: the material's own technique
    DEPTH_PREPASS_FLOAT_Z = 2,
    DEPTH_PREPASS_NONE = 3,
};

inline uint64_t R_GetDrawSurfKey(const GfxDrawSurf &surf)
{
    return (uint64_t)surf.packed[1] << 32 | surf.packed[0];
}
inline GfxDrawSurf R_MakeDrawSurf(uint64_t key)
{
    return { { (uint32_t)key, (uint32_t)(key >> 32) } };
}
inline uint32_t R_GetDrawSurfField(uint64_t key, GfxDrawSurfShift shift, uint32_t bits)
{
    return (uint32_t)(key >> shift) & ((1u << bits) - 1);
}
inline uint64_t R_SetDrawSurfField(uint64_t key, GfxDrawSurfShift shift, uint32_t bits, uint32_t value)
{
    const uint64_t mask = (uint64_t)((1u << bits) - 1) << shift;
    return (key & ~mask) | ((uint64_t)value << shift & mask);
}

// The lists of 0x10C1B7F4. Each is made and sorted alone; views merge a range of them.
enum DrawSurfList : int32_t
{
    DRAW_SURF_BSP_LIT = 0,
    DRAW_SURF_SMODEL_LIT = 1,
    DRAW_SURF_ENTITY_LIT = 2,
    DRAW_SURF_FX_LIT = 3, // to 5
    DRAW_SURF_LIT_COUNT = 6,
    DRAW_SURF_BSP_EMISSIVE = 6,
    DRAW_SURF_SMODEL_EMISSIVE = 7,
    DRAW_SURF_ENTITY_EMISSIVE = 8,
    DRAW_SURF_FX_EMISSIVE = 9, // to 11
    DRAW_SURF_EMISSIVE_COUNT = 6,
    // From here on three each: world, static models, entities.
    DRAW_SURF_SUN_SHADOW_0 = 12,
    DRAW_SURF_PLAYER_SUN_SHADOW = 18,
    DRAW_SURF_SPOT_SHADOW_0 = 21,
    DRAW_SURF_PLAYER_SPOT_SHADOW = 33,
    DRAW_SURF_LIST_COUNT = 36,
};

struct GfxDrawSurfListInfo // 32 bytes
{
    const GfxDrawSurf *drawSurfs;
    int32_t drawSurfCount;
    int32_t baseTechType;
    int32_t viewIndex;
    float viewOrigin[4];
    const GfxLight *light; // of the additive passes
};

constexpr int32_t MAX_DRAWSURFS = 0x8000;           // 0x1038DF40
constexpr int32_t MAX_PRIM_DRAWSURF_DATA = 0x10000; // in dwords: 0x1036BFE0
constexpr int32_t MAX_SORTED_MATERIALS = 2048;      // 11 bits of the key

// ---- models ----

enum GfxModelSurfKind : int32_t
{
    MODEL_SURF_SKINNED = -1, // SUQOS: the DLL has the offset into its skin cache here
    MODEL_SURF_RIGID = -2,
    MODEL_SURF_HIDDEN = -3,
};

struct GfxModelSurface
{
    GfxModelSurfKind kind;
    const XSurface *surface;
    uint16_t gfxEntIndex; // 0: none
    float fadeAlpha;
    GfxScaledPlacement placement; // rigid
    int32_t skinnedVertex;        // first vertex in the frame's skinned vertices
};

struct GfxEntity // 8 bytes, at sceneDef + 8
{
    uint16_t renderFxFlags;
    uint16_t lightingHandle; // + 1
    float materialTime;
};

struct GfxBrushModelSurface
{
    const GfxScaledPlacement *placement;
    const GfxSurface *surface;
};

struct GfxCodeMesh // 12 bytes
{
    uint32_t triCount;
    const uint16_t *indices;
    uint16_t argOffset;
    uint16_t argCount;
};

struct GfxMarkMesh // 12 bytes
{
    uint32_t triCount;
    const uint16_t *indices;
    uint16_t modelIndex;
    uint8_t modelTypeAndSurf;
};

constexpr int32_t MAX_MODEL_SURFACES = 0x4000;
constexpr int32_t MAX_BMODEL_SURFACES = 0x2000;
constexpr int32_t MAX_GFX_ENTS = 512;            // 0x103926A0
constexpr int32_t MAX_SKINNED_VERTS = 256000;    // 10240000 bytes: 0x103AD6B0
constexpr int32_t MAX_CODE_MESH_VERTS = 0x4000; // these four: 0x103C0C00
constexpr int32_t MAX_CODE_MESH_INDICES = 24576;
constexpr int32_t MAX_CODE_MESH_ARGS = 256;      // 0x10152BB0
constexpr int32_t MAX_MARK_MESH_VERTS = 3072;
constexpr int32_t MAX_MARK_MESH_INDICES = 4608;

// ---- shadows ----

constexpr int32_t SUN_SHADOW_MAP_SIZE = 1024;
constexpr int32_t SUN_SHADOW_PARTITION_COUNT = 2;
constexpr float SUN_SHADOW_PARTITION_RATIO = 4.0f;
constexpr int32_t PLAYER_SHADOW_MAP_SIZE = 512;
constexpr int32_t SPOT_SHADOW_MAP_SIZE = 512;
constexpr int32_t MAX_SPOT_SHADOWS = 4;

struct GfxSunShadowPartition // 576 bytes
{
    GfxViewParms viewParms;
    GfxDrawSurfListInfo info;
};

struct GfxSunShadow // viewInfo + 22784, and + 24176 for the player
{
    float farClip;
    float nearClip;
    int32_t width; // of the used part of a partition, in texels
    int32_t height;
    float partitionFraction[4];
    GfxMatrix viewMatrix;
    float viewOriginInClipSpace[2][2];
    float switchPartition[4];
    float snapDelta[2];
    int32_t pointCount;
    float points[9][2];
    float boxCorners[8][2]; // of the player in the clip space of his map; for sm_showOverlay (0x11147258)
    GfxMatrix lookupMatrix;
    GfxSunShadowPartition partition[SUN_SHADOW_PARTITION_COUNT];
};

struct GfxSpotShadow // 624 bytes
{
    GfxViewParms viewParms;
    GfxMatrix lookupMatrix;
    uint32_t lightIndex;
    const GfxLight *light;
    float fade;
    GfxDrawSurfListInfo info;
};

// ---- views ----

enum GfxSceneViewType : int32_t // Kind of visibility: 0x1105C338, 252 bytes each
{
    SCENE_VIEW_CAMERA = 0,
    SCENE_VIEW_SUN_SHADOW_0 = 1,
    SCENE_VIEW_SUN_SHADOW_1 = 2,
    SCENE_VIEW_PLAYER_SHADOW = 3,
    SCENE_VIEW_WORLD_COUNT = 4, // those that look at the world through planes
    SCENE_VIEW_SPOT_SHADOW_0 = 4,
    SCENE_VIEW_PLAYER_SPOT_SHADOW = 8,
    SCENE_VIEW_COUNT = 9,
};

constexpr int32_t MAX_VIEW_LIGHTS = 255;
constexpr int32_t MAX_POINT_LIGHTS = 4;  // r_dlightLimit
constexpr int32_t MAX_SCENE_LIGHTS = 32; // 0x10AB92DC
constexpr int32_t MAX_VIEW_INFOS = 2;

// Light added over the scene.
struct GfxPointLightPass
{
    GfxLight light;
    uint32_t lightIndex; // with a shadow map: its number among the lights of the view; else 0
    GfxDrawSurfListInfo info;
};

struct GfxViewInfo // 28848 bytes
{
    int32_t viewIndex;
    GfxSceneDef sceneDef;
    GfxViewParms viewParms;
    GfxViewport sceneViewport;
    GfxViewport displayViewport;
    bool useShadowMaps; // dynamicShadowType 2
    int32_t localClientNum;
    bool drawSun;
    int32_t lightCount;
    GfxLight lights[MAX_VIEW_LIGHTS];
    int32_t pointLightCount;
    GfxPointLightPass pointLights[MAX_POINT_LIGHTS + MAX_SPOT_SHADOWS];
    float frustumPlanes[4][4];
    float blurRadius;
    GfxDepthOfField dof;
    GfxFilm film;
    GfxGlow glow;
    GfxGlow glow2;
    GfxReviveFx revive;
    GfxMotionBlurState motionBlur;
    bool isFullDisplay; // + 4012: other views get nothing but the colours of the film
    GfxSunShadow sunShadow;
    GfxSunShadow playerSunShadow;
    int32_t spotShadowCount;
    GfxSpotShadow spotShadows[MAX_SPOT_SHADOWS];
    bool hasPlayerSpotShadow;
    GfxSpotShadow playerSpotShadow;
    GfxDrawSurfListInfo litInfo;
    // The end of litInfo, from the first surface that reads what is behind it.
    GfxDrawSurfListInfo resolvedInfo;
    GfxDrawSurfListInfo emissiveInfo;
};

// What the front end hands over; the DLL has it in GfxBackEndData.
struct GfxSceneFrame
{
    uint32_t frameCount;
    const GfxWorld *world;
    GfxLight sunLight;
    bool sunIsMoved;      // 708588: r_lightTweakSunDirection is not what the map has
    bool sunIsTurnedFar;  // 708592
    GfxFog fog;
    uint32_t lightHasShadowMap[8]; // a bit for each light of the view
    int32_t viewInfoCount;
    GfxViewInfo viewInfos[MAX_VIEW_INFOS];
    // The last player each view drew. Never cleared: the shadow map of the player is made before the view draws anything,
    // so it is made around where the player was when this memory was used before, two frames ago.
    struct LastPlayer
    {
        uint32_t primaryLight; // viewInfo + 28804
        float origin[3];
    } lastPlayers[MAX_VIEW_INFOS];

    int32_t drawSurfCount;
    GfxDrawSurf drawSurfs[MAX_DRAWSURFS];
    int32_t primDrawSurfPos;
    uint32_t primDrawSurfData[MAX_PRIM_DRAWSURF_DATA];

    int32_t modelSurfaceCount;
    GfxModelSurface modelSurfaces[MAX_MODEL_SURFACES];
    int32_t bmodelSurfaceCount;
    GfxBrushModelSurface bmodelSurfaces[MAX_BMODEL_SURFACES];
    int32_t gfxEntCount; // the first is not used
    GfxEntity gfxEnts[MAX_GFX_ENTS];
    int32_t bmodelPlacementCount;
    GfxScaledPlacement bmodelPlacements[1024];

    int32_t skinnedVertCount;
    GfxPackedVertex skinnedVerts[MAX_SKINNED_VERTS];

    int32_t codeMeshCount;
    GfxCodeMesh codeMeshes[GFX_CODE_MESH_SURF_LIMIT];
    int32_t codeMeshArgCount;
    float codeMeshArgs[MAX_CODE_MESH_ARGS][4];
    int32_t codeMeshVertCount;
    GfxPackedVertex codeMeshVerts[MAX_CODE_MESH_VERTS];
    int32_t codeMeshIndexCount;
    uint16_t codeMeshIndices[MAX_CODE_MESH_INDICES];
    int32_t markMeshCount;
    GfxMarkMesh markMeshes[GFX_MARK_MESH_SURF_LIMIT];
    int32_t markMeshVertCount;
    GfxMarkVertex markMeshVerts[MAX_MARK_MESH_VERTS];
    int32_t markMeshIndexCount;
    uint16_t markMeshIndices[MAX_MARK_MESH_INDICES];
    int32_t cloudCount;
    GfxParticleCloud clouds[GFX_PARTICLE_CLOUD_LIMIT];

    // Changed blocks of the model lighting volume.
    std::vector<uint16_t> lightingPatches;
};

// The frame the front end fills, and the one that belongs to the data of the back end.
GfxSceneFrame &R_GetSceneFrame();
const GfxSceneFrame &RB_GetSceneFrame(const GfxBackEndData *data);

// ---- the scene that is being collected ----

struct DpvsView // 252 bytes at 0x1105C338
{
    uint32_t hiddenFxFlags;
    DpvsPlane planes[12];
    int32_t frustumPlaneCount;
    int32_t planeCount;
    bool drawWorld;
    bool drawSModels;
    bool drawXModels;
    bool drawBModels;
};

struct GfxSceneEntity // 128 bytes
{
    DObj_s *obj;
    void *pose;
    uint32_t entnum;
    uint32_t renderFxFlags;
    float lightingOrigin[3];
    float origin[3];
    float radius;
    float scale;
    float mins[3];
    float maxs[3];
    uint16_t *lightingHandle;
    float materialTime;
    int8_t lods[DOBJ_MAX_SUBMODELS];
    int32_t firstSurface; // -1: not skinned
    int32_t surfaceCount;
    uint8_t primaryLight; // what lights it in the camera's picture; for its marks
    uint8_t reflectionProbe;
};

struct GfxSceneModel // 80 bytes
{
    XModel *model;
    GfxScaledPlacement placement;
    uint32_t entnum;
    uint32_t renderFxFlags;
    float lightingOrigin[3];
    uint16_t *lightingHandle;
    float materialTime;
    float fadeAlpha;
    uint32_t seenViews; // a bit for each view that does not test the bounds
    int32_t lod;
    int32_t firstSurface;
    uint8_t primaryLight; // as in GfxSceneEntity
    uint8_t reflectionProbe;
};

struct GfxSceneBrush // 36 bytes
{
    int32_t brushModel;
    uint32_t entnum;
    const GfxScaledPlacement *placement;
    float mins[3];
    float maxs[3];
    int32_t firstSurface;
};

constexpr int32_t MAX_SCENE_DOBJS = 512;   // 0x103C3940: rows of 512 bytes
constexpr int32_t MAX_SCENE_MODELS = 1024; // rows of 1024 bytes
constexpr int32_t MAX_SCENE_BRUSHES = 512;

struct GfxScene // 0x10AB9290
{
    int32_t localClientNum;
    GfxSceneDef def;
    float viewOrigin[3]; // 0x10AB92A8
    uint32_t litTechniqueLights[8]; // lights of the world surfaces that are seen: 0x10AB92B8

    std::vector<uint64_t> lists[DRAW_SURF_LIST_COUNT];

    int32_t dobjCount;
    GfxSceneEntity dobjs[MAX_SCENE_DOBJS];
    uint8_t dobjVis[SCENE_VIEW_COUNT][MAX_SCENE_DOBJS];
    int32_t modelCount;
    GfxSceneModel models[MAX_SCENE_MODELS];
    uint8_t modelVis[SCENE_VIEW_COUNT][MAX_SCENE_MODELS];
    int32_t brushCount;
    GfxSceneBrush brushes[MAX_SCENE_BRUSHES];
    uint8_t brushVis[SCENE_VIEW_COUNT][MAX_SCENE_BRUSHES];
    int32_t playerEntity; // the dobj of a player that was added last, -1: none. The player's shadow map is made for it. 0x11A76228
    bool hidesPlayersFromPlayerShadow; // 0x1105C72C

    int32_t lightCount;
    GfxLight lights[MAX_SCENE_LIGHTS];

    DpvsPlane shadowFarPlane[3]; // the last is the first near plane, which the DLL has behind these two
    DpvsPlane shadowNearPlane[2];
};
extern GfxScene scene;

extern GfxWorld *g_world;
extern const ComWorld *g_comWorld;
extern GfxFog g_fogs[FOG_INDEX_COUNT];
extern Material *g_sortedMaterials[MAX_SORTED_MATERIALS]; // 0x10C48960
extern XModel *g_skyBoxModel;
extern bool g_isLowQuality; // sf_bx_alt_vid_quality: small and far models are simpler

struct GfxDrawMethod // 0x1105C928
{
    enum Scene : int32_t
    {
        FULLBRIGHT = 1,
        DEBUG_SHADER = 2,
        STANDARD = 3,
    } drawScene;
    int32_t litTechType;
    int32_t emissiveTechType;
    uint8_t litTechTypes[DRAWSURF_TYPE_COUNT][7][2]; // by the kind of light, then near and far
};
extern GfxDrawMethod g_drawMethod;
void R_UpdateDrawMethod(); // 0x1039B020

// ---- functions ----

// r_world.cpp
void R_SortWorldMaterials();
void R_UpdateSunLight();
bool R_EnsureSurfaceBuffers(XSurface *surface);
int32_t R_CellForPoint(const float *point); // 0x103A4BB0: -1 outside
uint32_t R_FindReflectionProbe(const float *origin); // 0x103A4840, 0x103A4760
void R_InitLights();
bool R_IsPrimaryLight(uint32_t lightIndex);
extern IDirect3DIndexBuffer9 *g_worldIndexBuffer;

// r_dpvs.cpp
void R_SetDpvsPlaneSides(DpvsPlane *plane);
DpvsPlane R_MakeDpvsPlane(float x, float y, float z, float dist);
void R_ClearDpvsScene();
void R_InitDynEntCells();
void R_SetupCameraDpvs(const GfxViewParms *viewParms);
void R_AddWorldSurfacesDpvs(int32_t cameraCell);
void R_SetupShadowDpvs(const GfxViewParms *viewParms, const float (*sidePlanes)[4], int32_t sidePlaneCount, int32_t shadowIndex);
void R_AddWorldSurfacesFrustumOnly(int32_t view); // 0x103ABFA0
void R_FilterSceneEntities();                     // which entities each view sees
void R_GenerateShadowMapCasterCells();            // 0x103AAC30
int32_t R_GetWorldModelLod(const GfxStaticModelDrawInst &inst);
const DpvsView &R_GetDpvsView(int32_t view);
bool R_CullBox(const DpvsView &view, const float *mins, const float *maxs);
bool R_CullSphere(const DpvsView &view, const float *origin, float radius);
// Everything the box touches, whatever is visible.
void R_BoxSurfaces(const float *mins, const float *maxs, std::vector<uint32_t> *surfaces);
void R_BoxStaticModels(const float *mins, const float *maxs, std::vector<uint32_t> *models);
// The part of a clockwise hull; 0 when the points have no area.
int32_t Com_ConvexHull2D(const float (*points)[2], int32_t pointCount, float (*hull)[2]); // 0x10264430

// r_primarylights.cpp
void R_InitPrimaryLightShadows();
void R_LinkSphereToPrimaryLights(int32_t localClientNum, uint32_t entnum, const float *origin, float radius);
void R_LinkBoxToPrimaryLights(int32_t localClientNum, uint32_t entnum, const float *mins, const float *maxs);
void R_LinkDynEntToPrimaryLights(uint32_t dynEntId, int32_t type, const float *mins, const float *maxs);
void R_UnlinkEntityFromPrimaryLights(int32_t localClientNum, uint32_t entnum);
void R_UnlinkDynEntFromPrimaryLights(uint32_t dynEntId, int32_t type);
bool R_IsEntityVisibleToPrimaryLight(int32_t localClientNum, uint32_t entnum, uint32_t lightIndex);
bool R_IsDynEntVisibleToPrimaryLight(uint32_t dynEntId, int32_t type, uint32_t lightIndex);
bool R_CullBoxFromLight(const GfxLight &light, const float *mins, const float *maxs);
void R_GetLightBounds(const GfxLight &light, float *mins, float *maxs); // the start of 0x10390770
// Whether the box is in reach of the light, whatever way that shines: how the world is tested. 0x10397540, 0x103A03B0
bool R_LightReachesBox(const GfxLight &light, const float *mins, const float *maxs);
void R_ChooseShadowedLights(GfxViewInfo *viewInfo); // 0x103A3640

// r_drawsurf.cpp
void R_AddDrawSurf(DrawSurfList list, uint64_t key);
void R_AddWorldDrawSurfs(GfxViewInfo *viewInfo);
void R_AddStaticModelDrawSurfs();
void R_AddEntityDrawSurfs(const GfxViewInfo *viewInfo);
void R_AddSunShadowDrawSurfs(int32_t shadowIndex);
void R_AddSpotShadowDrawSurfs(const GfxViewInfo *viewInfo, const GfxSpotShadow &shadow, int32_t list, int32_t view);
// What a moving light with a shadow map shines on; false: nothing that is seen.
bool R_AddShadowedLightDrawSurfs(GfxViewInfo *viewInfo, const GfxSpotShadow &shadow);
void R_AddPointLightDrawSurfs(GfxViewInfo *viewInfo);
GfxDrawSurfListInfo R_EmitDrawSurfs(int32_t firstList, int32_t listCount, int32_t techType, const GfxViewInfo *viewInfo,
    const float viewOrigin[4]);
GfxDrawSurfListInfo R_EmitShadowDrawSurfs(int32_t firstList, const GfxViewInfo *viewInfo, const float viewOrigin[4]);

// r_model_scene.cpp
bool R_UpdateSceneDObj(GfxSceneEntity *entity);  // pose and bounds; false: nothing to draw
bool R_SkinSceneDObj(GfxSceneEntity *entity);
bool R_SetupSceneModel(GfxSceneModel *model);
bool R_SetupSceneBrush(GfxSceneBrush *brush);

// r_model_lighting.cpp
void R_InitModelLighting();
void R_ShutdownModelLighting();
void R_ResetModelLighting(); // with a new world
void R_ToggleModelLightingFrame(); // 0x10392200
bool R_AllocStaticModelLighting(uint32_t smodelIndex, uint8_t *primaryLight); // 0x10392D00
// Makes the GfxEntity of an object. 0: no room. jb_mp_s: 0x103926A0
uint16_t R_AllocModelLighting(const float *lightingOrigin, uint32_t renderFxFlags, uint16_t *handle, float materialTime,
    uint8_t *primaryLight);
void R_ReadModelLighting(uint16_t gfxEntIndex, uint32_t texels[64]); // for the checker
void RB_UploadModelLighting(const GfxSceneFrame &frame);
void RB_SetModelLightingCoords(GfxCmdBufSourceState *source, uint16_t handle); // 0x10392380
void RB_SetupModelLightingConstants(GfxCmdBufSourceState *source);             // 0x103924C0

// r_sunshadow.cpp, r_spotshadow.cpp
void R_SetupSunShadowMaps(const GfxViewParms *viewParms, GfxSunShadow *sunShadow);
void R_SetupPlayerSunShadowMap(const GfxViewParms *viewParms, const float *playerOrigin, const float *mins, const float *maxs,
    GfxSunShadow *sunShadow);
bool R_AddSpotShadow(GfxViewInfo *viewInfo, GfxLight *light, uint32_t lightIndex, float fade);

// r_scene.cpp
void R_SetupViewProjectionMatrices(GfxViewParms *viewParms);

// rb_surfaces.cpp
struct GfxCmdBufContext
{
    GfxCmdBufSourceState *source;
    GfxCmdBufState *state;
};
// Returns how many surfaces were drawn; without drawFading it stops before those that fade.
int32_t RB_DrawSurfs(const GfxCmdBufContext &context, const GfxDrawSurfListInfo &info, bool drawFading, GfxScenePassStats *stats);
void RB_SetShadowableLight(GfxCmdBufSourceState *source, uint32_t lightIndex, const GfxViewInfo *viewInfo); // 0x103B4300
void RB_SetLightConstants(GfxCmdBufSourceState *source, const GfxLight &light, bool noShadow, float shadowFade);    // 0x103B3E70
void RB_SetSunShadowConstants(GfxCmdBufSourceState *source, const GfxSunShadow &shadow, bool player); // 0x10364D90, 0x103641B0
void RB_SetSpotShadowLookup(GfxCmdBufSourceState *source, const GfxMatrix &lookupMatrix);
void RB_InitSceneBuffers();
void RB_ReleaseSceneBuffers();
void RB_UploadSceneVertices(const GfxSceneFrame &frame);

// rb_sky.cpp
void RB_InitSun();    // makes its queries; also after a device reset
void RB_ReleaseSun(); // also before a device reset
void RB_DrawSun(const GfxViewInfo *viewInfo);            // 0x1038B220
void RB_DrawSunPostEffects(const GfxViewInfo *viewInfo);

// rb_postfx.cpp
void RB_SetFilmConstants(const GfxFilm *film); // null or not enabled: neutral. 0x10378EA0
void RB_DrawShadowMapOverlay(const GfxViewInfo &viewInfo); // rb_showoverlay.cpp
void RB_DrawPostEffects(const GfxViewInfo *viewInfo); // 0x1037C9F0
void RB_DrawFilmOnly(const GfxViewInfo *viewInfo);    // of a view that is only a part of the screen
void RB_FinishView(const GfxViewInfo *viewInfo);      // 0x10379F90
void RB_ResolveScene(); // the scene into its image, when that is not done yet

// ---- math ----
// The DLL calculates in double and rounds when it stores: that decides what is seen at the very edge of a plane, and
// where a shadow map snaps to.

inline float Dot3(const float *a, const float *b)
{
    return (float)((double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2]);
}
inline void Cross3(const float *a, const float *b, float *out)
{
    const float x = (float)((double)a[1] * b[2] - (double)a[2] * b[1]);
    const float y = (float)((double)a[2] * b[0] - (double)a[0] * b[2]);
    const float z = (float)((double)a[0] * b[1] - (double)a[1] * b[0]);
    out[0] = x;
    out[1] = y;
    out[2] = z;
}
inline float Normalize3(float *v)
{
    const float length = sqrtf(Dot3(v, v));
    if (length > 0.0f)
    {
        const float scale = 1.0f / length;
        v[0] *= scale;
        v[1] *= scale;
        v[2] *= scale;
    }
    return length;
}
inline void Copy3(const float *from, float *to)
{
    to[0] = from[0];
    to[1] = from[1];
    to[2] = from[2];
}
// The square of the distance to a box, 0 inside.
inline float BoxDistanceSq(const float *point, const float *mins, const float *maxs)
{
    float result = 0.0f;
    for (int32_t i = 0; i < 3; ++i)
    {
        float delta = mins[i] - point[i];
        if (delta <= 0.0f)
            delta = point[i] - maxs[i];
        if (delta > 0.0f)
            result += delta * delta;
    }
    return result;
}
// The box around a turned and moved one.
void R_TransformBounds(const GfxScaledPlacement &placement, const float *mins, const float *maxs, float *outMins, float *outMaxs);
inline bool BitTest(const uint32_t *bits, uint32_t index)
{
    return bits[index >> 5] >> (index & 31) & 1;
}
inline void BitSet(uint32_t *bits, uint32_t index)
{
    bits[index >> 5] |= 1u << (index & 31);
}

} // namespace qos
