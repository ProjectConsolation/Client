#pragma once

// The 3D scene as the rest of the engine sees it: the world, what is added to each frame, and the views.
//
//   R_LoadWorld                                    once for a map
//   R_BeginFrame, R_BeginSceneFrame                each frame
//   R_ClearScene, R_Add...ToScene, R_RenderScene   for each view of a client
//   R_EndFrame                                     the back end calls RB_Draw3D
//
// docs/SCENE.md has the order of the passes and what is missing.

#include "../r_state.h"

#include <cstdint>

namespace qos
{

struct ComPrimaryLight;
struct DObj_s;
struct DObjAnimMat;
struct GfxBackEndData;
struct GfxParticleCloud; // EffectsCore/fx_draw.h
struct GfxMarkContext;
struct GfxMarkVertex;

// ---- what a view needs ----

struct GfxDepthOfField
{
    float viewModelStart;
    float viewModelEnd;
    float nearStart;
    float nearEnd;
    float farStart;
    float farEnd;
    float nearBlur;
    float farBlur;
};
static_assert(sizeof(GfxDepthOfField) == 32);

struct GfxFilm
{
    int32_t enabled;
    float colorTemp; // Kelvin
    float hue;       // degrees
    float saturation;
    float contrast;
    float brightness;
    int32_t invert;
    float blackLevel[3];
    float whiteLevel[3];
    float darkTint[3];
    float middleTint[3];
    float lightTint[3];
    float tintRange[4]; // where dark ends, middle starts and ends, light starts
    uint32_t unknown_68; // copied with the rest, nothing reads it (0x103757F0)
};
static_assert(sizeof(GfxFilm) == 108);

struct GfxGlow
{
    int32_t enabled;
    float bloomCutoff;
    float bloomDesaturation;
    float bloomIntensity;
    float radius;
    float rayExpansion;
    float rayIntensity;
    float unknown_1C;
    float godraysPos[2];
    float godraysTint[4];
};
static_assert(sizeof(GfxGlow) == 56);

// The screen of a player who can be revived. From the middle of the screen (Center) to its edge (Edge), which is blurred.
struct GfxReviveFx // 244 bytes in the DLL, viewInfo + 22516
{
    bool enabled;
    float contrastCenter;
    float brightnessCenter;
    float darkTintCenter[3];
    float lightTintCenter[3];
    float desaturationCenter;
    float contrastEdge;
    float brightnessEdge;
    float darkTintEdge[3];
    float lightTintEdge[3];
    float desaturationEdge;
    float blurRadiusEdge;
    float unknown_22740; // these two are the part of fadeDuration that has gone by
    float unknown_22744;
    float fadeDuration; // 0: no fading
    float highThreshold;
    float lowThreshold;
};

// Motion blur that the movement code turns on. The DLL has these in globals (0x11054744, 0x11054574, 0x110549B4).
struct GfxMotionBlurState
{
    bool isAllowed = true; // SUQOS: DEVIATION - r_blur_extra of the Client mod
    bool isFalling;
    float fallMotionVector[3];
    bool isDashingToCover;
};

// refdef_s, with the DLL's fields in its order but without those of the second camera (0x4654 on).
struct GfxSceneView
{
    int32_t x, y;
    int32_t width, height;
    float tanHalfFovX, tanHalfFovY;
    float viewOrigin[3];
    float viewAxis[3][3];
    float viewOffset[3]; // what skeletons are relative to
    int32_t time;
    float zNear; // 0: r_znear
    float blurRadius;
    GfxDepthOfField dof;
    GfxFilm film;
    GfxGlow glow;
    GfxGlow glow2;
    GfxReviveFx revive;
    GfxMotionBlurState motionBlur;
    int32_t localClientNum;
    // The world's lights as the game has changed them; null: as in the map. See R_GetWorldLights.
    const GfxLight *lights;
};
// Neutral effects, and the field of view that the DLL's game code makes from 65 degrees at 4:3.
void R_InitSceneView(GfxSceneView *view, int32_t width, int32_t height, float fovX);

// ---- the engine's side ----

struct GfxSceneHost
{
    // CG_DObjCalcPose: the bones in partBits, relative to viewOffset. Without it only objects that have a finished
    // skeleton are drawn.
    DObjAnimMat *(*calcPose)(void *pose, DObj_s *obj, uint32_t *partBits) = nullptr;
    // True when nothing solid is between the points: 0x103EB480 with the mask 0x2001.
    bool (*lightGridSightTrace)(const float *start, const float *end) = nullptr;
    // Placement of a dynamic entity (type 0: model, 1: brush), and its model or the index of its brush model.
    struct DynEnt
    {
        const GfxScaledPlacement *placement;
        XModel *model;
        int32_t brushModel;
        float radius;
        uint16_t *lightingHandle;
    };
    bool (*getDynEnt)(int32_t type, uint32_t index, DynEnt *out) = nullptr;
    // An entity that marks can stick to: one of the last snapshot with models. False: not there. 0x1025B470
    struct MarkEntity
    {
        DObj_s *obj;
        void *pose; // for calcPose
        const float *origin;
    };
    bool (*getMarkEntity)(uint32_t entnum, MarkEntity *out) = nullptr;
    // sf_bx_alt_vid_quality, the "low" of the video menu. Null: not low.
    bool (*isLowQuality)() = nullptr;
    // FX_GenerateVerts, while the scene is collected.
    void (*generateEffects)() = nullptr;
    // The models that destroyed dynamic entities fell into.
    void (*addPieces)() = nullptr;
};
extern GfxSceneHost g_sceneHost;

// ---- the world ----

// The world must be loaded with its zone. checksum may be null. jb_mp_s: 0x104436D0
void R_LoadWorld(const char *name, int32_t *checksum);
void R_UnloadWorld();
GfxWorld *R_GetWorld();
// The map's lights, primary ones first, then the sun once more, then dynamic ones. jb_mp_s: 0x10442540
const GfxLight *R_GetWorldLights(int32_t *count);
// How the map has a light; null when it has none of that number. The lights after the primary ones may be moved freely.
const ComPrimaryLight *R_GetMapLight(int32_t index, bool *isPrimary);
// lights: as in GfxSceneView. jb_mp_s: 0x102BCD90
void R_GetEffectLightingAtPoint(const float *origin, const GfxLight *lights, int32_t lightCount, float *rgb);
// Before the models of a zone leave memory.
void R_ReleaseModelBuffers(XModel *model);

// Which cells an entity is in. The renderer draws linked entities only through visible cells.
void R_LinkDObjEntity(int32_t localClientNum, uint32_t entnum, const float *origin, float radius);           // 0x103C4710
void R_LinkBModelEntity(int32_t localClientNum, uint32_t entnum, const float *mins, const float *maxs);      // 0x103C4750
void R_UnlinkEntity(int32_t localClientNum, uint32_t entnum);
void R_LinkDynEnt(uint32_t dynEntId, int32_t type, const float *mins, const float *maxs);                    // 0x103C47B0
void R_UnlinkDynEnt(uint32_t dynEntId, int32_t type);

// ---- fog ----

struct GfxFog // 24 bytes in the DLL
{
    int32_t startTime;
    int32_t finishTime;
    uint8_t color[4]; // B, G, R, A
    float fogStart;
    float density;
    float maxFog; // the part of the picture that fog can hide
};
static_assert(sizeof(GfxFog) == 24);

enum GfxFogIndex : int32_t
{
    FOG_INDEX_NONE = 0,
    FOG_INDEX_SERVER = 1,
    FOG_INDEX_CURRENT = 2,
    FOG_INDEX_LAST = 3,
    FOG_INDEX_TARGET = 4,
    FOG_INDEX_COUNT = 5,
};
void R_ClearFogs();
void R_SetFogFromServer(float start, uint8_t r, uint8_t g, uint8_t b, float density, float maxFog);
void R_SwitchFog(int32_t fogIndex, int32_t startTime, int32_t transitionTime);

// ---- a frame ----

void R_InitScene();     // after R_Init
void R_ShutdownScene(); // before the device goes
// Around a device reset: GfxHost::releaseDeviceObjects and createDeviceObjects. Nothing happens before R_InitScene.
void R_ReleaseSceneDeviceObjects();
void R_CreateSceneDeviceObjects();
// The parts of R_BeginFrame (0x103C0E70) for 3D: the memory of this frame, and the order of the materials when it is
// old.
void R_BeginSceneFrame();
void R_ClearScene(int32_t localClientNum); // 0x103C39F0
void R_SetCoverView(bool normalView);       // 0x103A38D0

enum GfxRenderFxFlags : uint32_t
{
    RF_NO_SHADOW = 0x01,
    RF_DEPTHHACK = 0x02,   // the view model
    RF_FORCE_DOBJ = 0x04,  // skinned bone by bone even when it is one model without animation
    RF_NEEDS_LIGHTING = 0x08, // my name: a rigid model that gets its light in the unlit passes too
};

constexpr uint32_t ENTITYNUM_NONE_SCENE = 1023; // gfxCfg.entnumNone: always looked at, not through cells

// What the DLL reads from the cpose_t (at 0, 8 and 20): the renderer does not know that struct.
struct GfxScenePose
{
    void *pose; // for GfxSceneHost::calcPose
    uint16_t *lightingHandle;
    float origin[3];
    float angles[3]; // degrees
};
// lightingOrigin: where the light grid is read. jb_mp_s: 0x103C7620
void R_AddDObjToScene(DObj_s *obj, const GfxScenePose *pose, uint32_t entnum, uint32_t renderFxFlags,
    const float *lightingOrigin, float materialTime);
// A model that no entity has: effects, the box of the sky. seenViews: a bit for each view that takes it without
// looking at its bounds (camera, two sun shadows, the player's shadow). jb_mp_s: 0x103A70A0
void R_FilterXModelIntoScene(XModel *model, const GfxScaledPlacement *placement, uint16_t *lightingHandle, uint32_t seenViews,
    float fadeAlpha);
// jb_mp_s: 0x103C4670
void R_AddBrushModelToScene(int32_t brushModel, uint32_t entnum, const float *origin, const float *angles);
void R_AddOmniLightToScene(const float *origin, float radius, const float *rgb);                    // 0x103C4370
void R_AddSpotLightToScene(const float *origin, const float *dir, float radius, const float *rgb);  // 0x103C7280

// Effects. The functions fit those of FxRenderer.
GfxPackedVertex *R_ReserveCodeMeshVerts(int32_t vertCount, uint16_t *baseVertex);
uint16_t *R_ReserveCodeMeshIndices(int32_t indexCount);
float (*R_ReserveCodeMeshArgs(int32_t argCount, uint32_t *argOffset))[4]; // 0x10152BB0
void R_AddCodeMeshDrawSurf(Material *material, const uint16_t *indices, uint32_t indexCount, uint32_t argOffset,
    uint32_t argCount, const char *fxName); // 0x10152F80
GfxParticleCloud *R_AddParticleCloudToScene(Material *material); // 0x101530C0
GfxMarkVertex *R_ReserveMarkMeshVerts(int32_t vertCount, uint16_t *baseVertex);
uint16_t *R_ReserveMarkMeshIndices(int32_t indexCount);
void R_AddMarkMeshDrawSurf(Material *material, const GfxMarkContext &context, const uint16_t *indices, uint32_t indexCount); // 0x10152E40

// Finds what is visible and makes the lists of surfaces. jb_mp_s: 0x103C8320
void R_RenderScene(const GfxSceneView *view);

struct GfxScenePassStats
{
    const char *name;
    int32_t surfaces;
    int32_t batches;
    int32_t triangles;
    int32_t missingTechniques;
};
// Counts of the last RB_Draw3D.
int32_t RB_GetScenePassStats(const GfxScenePassStats **stats);

// ---- the back end ----

// Draws all views of the frame and leaves the frame buffer bound. jb_mp_s: 0x10375050
void RB_Draw3D(const GfxBackEndData *data);

} // namespace qos
