#pragma once

// The effects system of jb_mp_s.dll: the runtime structs, its hooks and its functions.
// Offsets and sizes in comments are those of the 32-bit structs. There is one system: the multiplayer
// client has one local client.

#include "database/zone/load_fx.h"
#include "database/zone/load_model.h"

#include <cstddef>
#include <cstdint>

namespace qos
{

// ---- limits ----

constexpr int32_t FX_EFFECT_LIMIT = 512;
constexpr int32_t FX_ELEM_LIMIT = 3072;
constexpr int32_t FX_TRAIL_LIMIT = 8;
constexpr int32_t FX_TRAIL_ELEM_LIMIT = 8;
constexpr int32_t FX_VIS_BLOCKER_LIMIT = 256;
constexpr uint16_t FX_HANDLE_NONE = 0xFFFF;
constexpr int32_t FX_LOOP_FOREVER = 0x7FFFFFFF;

// ---- FxElemDef::flags, as the DLL's code uses them ----

enum FxElemDefFlags : uint32_t
{
    FX_ELEM_SPAWN_RELATIVE_TO_EFFECT = 0x2,
    FX_ELEM_SPAWN_FRUSTUM_CULL = 0x4,
    FX_ELEM_RUNNER_USES_RAND_ROT = 0x8,
    FX_ELEM_SPAWN_OFFSET_SPHERE = 0x10,
    FX_ELEM_SPAWN_OFFSET_CYLINDER = 0x20,
    FX_ELEM_SPAWN_OFFSET_MASK = 0x30,
    FX_ELEM_RUN_RELATIVE_TO_WORLD = 0x00,
    FX_ELEM_RUN_RELATIVE_TO_SPAWN = 0x40,
    FX_ELEM_RUN_RELATIVE_TO_EFFECT = 0x80,
    FX_ELEM_RUN_RELATIVE_TO_OFFSET = 0xC0,
    FX_ELEM_RUN_MASK = 0xC0,
    FX_ELEM_USE_COLLISION = 0x100,
    FX_ELEM_DIE_ON_TOUCH = 0x200,
    FX_ELEM_DRAW_PAST_FOG = 0x400, // not culled by the sixth plane, the far one
    FX_ELEM_BLOCK_SIGHT = 0x1000,
    FX_ELEM_HAS_VELOCITY_LOCAL = 0x1000000,
    FX_ELEM_HAS_VELOCITY_WORLD = 0x2000000,
    FX_ELEM_HAS_GRAVITY = 0x4000000,
    FX_ELEM_USE_MODEL_PHYSICS = 0x8000000,
    FX_ELEM_NONUNIFORM_SCALE = 0x10000000,
    FX_ELEM_LIT_AT_SPAWN = 0x20000000, // takes the second tint too
};

enum FxElemAtlasBehavior : uint8_t
{
    FX_ATLAS_START_MASK = 0x03,
    FX_ATLAS_START_FIXED = 0x00,
    FX_ATLAS_START_RANDOM = 0x01, // the other values: from the elem's sequence
    FX_ATLAS_PLAY_OVER_LIFE = 0x04,
    FX_ATLAS_LOOP_ONLY_N_TIMES = 0x08,
};

constexpr int32_t FX_EFFECT_DEF_LIT_AT_SPAWN = 2; // FxEffectDef::flags

// ---- random numbers ----

enum FxRandKey : int32_t
{
    FXRAND_VELOCITY_X = 0,
    FXRAND_VELOCITY_Y = 1,
    FXRAND_VELOCITY_Z = 2,
    FXRAND_ANGULAR_VELOCITY_PITCH = 3,
    FXRAND_ANGULAR_VELOCITY_YAW = 4,
    FXRAND_ANGULAR_VELOCITY_ROLL = 5,
    FXRAND_ORIGIN_X = 6,
    FXRAND_ORIGIN_Y = 7,
    FXRAND_ORIGIN_Z = 8,
    FXRAND_OFFSET_YAW = 9,
    FXRAND_OFFSET_HEIGHT = 10,
    FXRAND_OFFSET_RADIUS = 11,
    FXRAND_ANGLES_PITCH = 12,
    FXRAND_ANGLES_YAW = 13,
    FXRAND_ANGLES_ROLL = 14,
    FXRAND_GRAVITY = 15,
    FXRAND_REFLECTION_FACTOR = 16,
    FXRAND_LIFE_SPAN = 17,
    FXRAND_SPAWN_DELAY = 18,
    FXRAND_SPAWN_COUNT = 19,
    FXRAND_EMIT_DIST = 20,
    FXRAND_VISUAL = 21,
    FXRAND_TILE_START = 22,
    FXRAND_COLOR = 23,
    FXRAND_ROTATION = 24,
    FXRAND_ROTATION_DELTA = 25,
    FXRAND_SIZE_0 = 26,
    FXRAND_SIZE_1 = 27,
    FXRAND_SCALE = 28,
};

constexpr uint32_t FX_RANDOM_SEED_COUNT = 479;
constexpr int32_t FX_RANDOM_TABLE_SIZE = 507;
constexpr uint32_t FX_SEQUENCE_SEED_STEP = 296;
extern const float fx_randomTable[FX_RANDOM_TABLE_SIZE];

// ---- runtime structs ----

struct orientation_t
{
    float origin[3];
    float axis[3][3];
};
static_assert(sizeof(orientation_t) == 48);

struct FxSpatialFrame
{
    float origin[3];
    float quat[4];
};
static_assert(sizeof(FxSpatialFrame) == 28);

enum FxEffectStatus : uint32_t
{
    FX_STATUS_REF_COUNT_MASK = 0xFFFF,
    FX_STATUS_HAS_PENDING_LOOP_ELEMS = 0x10000,
    FX_STATUS_OWNED_EFFECTS_ONE = 0x20000,
    FX_STATUS_OWNED_EFFECTS_MASK = 0x7FE0000,
    FX_STATUS_SELF_OWNED = 0x10000000,
    FX_STATUS_IS_LOCKED = 0x20000000,
};

enum FxElemClass : uint32_t
{
    FX_ELEM_CLASS_SPRITE = 0,
    FX_ELEM_CLASS_NONSPRITE = 1,
    FX_ELEM_CLASS_CLOUD = 2,
    FX_ELEM_CLASS_COUNT = 3,
};

// 0x80 bytes in the DLL.
struct FxEffect
{
    const FxEffectDef *def;
    volatile long status;                          // 4: FxEffectStatus
    uint16_t firstElemHandle[FX_ELEM_CLASS_COUNT]; // 8
    uint16_t firstSortedElemHandle;                // 14
    uint16_t firstTrailHandle;                     // 16
    uint16_t randomSeed;                           // 18
    uint16_t owner;                                // 20: itself without an owner
    uint16_t unknown_16;                           // never used
    uint16_t dobjHandle;                           // 24: FX_HANDLE_NONE when not bolted
    int16_t boneIndex;                             // 26: negative: the entity's own place
    volatile long frameCount;                      // 28
    int32_t msecBegin;                             // 32
    int32_t msecLastUpdate;                        // 36
    FxSpatialFrame frameAtSpawn;                   // 40
    FxSpatialFrame frameNow;                       // 68
    FxSpatialFrame framePrev;                      // 96
    float distanceTraveled;                        // 124
};

struct FxElem
{
    uint8_t defIndex;
    uint8_t sequence;
    uint8_t atRestFraction; // of the life span, in 255ths, at which it came to rest. 255: it moves
    uint8_t emitResidual;
    uint16_t nextElemHandleInEffect;
    uint16_t prevElemHandleInEffect;
    int32_t msecBegin;
    float baseVel[3];
    float origin[3]; // with FX_ELEM_USE_MODEL_PHYSICS: the physics object (FX_GetElemPhysObj)
    union
    {
        float trailTexCoord;
        uint16_t lightingHandle;
    };
};
static_assert(sizeof(FxElem) == 40);

struct FxTrail
{
    uint16_t nextTrailHandle;
    uint16_t firstElemHandle;
    uint16_t lastElemHandle;
    int8_t defIndex;
    uint8_t sequence;
};
static_assert(sizeof(FxTrail) == 8);

struct FxTrailElem
{
    float origin[3];
    float spawnDist;
    int32_t msecBegin;
    uint16_t nextTrailElemHandle;
    int16_t baseVelZ; // in thousandths
    int8_t basis[2][3];
    uint8_t sequence;
    uint8_t unused;
};
static_assert(sizeof(FxTrailElem) == 32);

struct FxVisBlocker
{
    float origin[3];
    uint16_t radius;     // in 16ths
    uint16_t visibility; // in 65536ths
};
static_assert(sizeof(FxVisBlocker) == 16);

struct FxVisState
{
    FxVisBlocker blocker[FX_VIS_BLOCKER_LIMIT];
    volatile long blockerCount;
    uint32_t pad[3];
};
static_assert(sizeof(FxVisState) == 4112);

struct FxEffectTint
{
    uint8_t color[4];         // white, or what FX_SetEffectTint gave
    uint8_t spawnLighting[4]; // only written for effects that are lit at spawn
};
static_assert(sizeof(FxEffectTint) == 8);

template <typename T>
union FxPool
{
    int32_t nextFree; // -1: the last one
    T item;
};
static_assert(sizeof(FxPool<FxElem>) == 40 && sizeof(FxPool<FxTrail>) == 8 && sizeof(FxPool<FxTrailElem>) == 32);

// 201088 (0x31180) bytes in the DLL.
struct FxSystemBuffers
{
    FxEffect effects[FX_EFFECT_LIMIT];
    FxPool<FxElem> elems[FX_ELEM_LIMIT];
    FxPool<FxTrail> trails[FX_TRAIL_LIMIT];
    FxPool<FxTrailElem> trailElems[FX_TRAIL_ELEM_LIMIT];
    FxVisState visState[2];
    FxEffectTint effectTint[FX_EFFECT_LIMIT];
};

// 0xA4 bytes in the DLL.
struct FxCamera
{
    volatile long isValid;
    int32_t frustumPlaneCount;
    float frustum[6][4];
    float origin[3];
    float axis[3][3];
    float viewOffset[3];
};
static_assert(sizeof(FxCamera) == 164);

// The sprites that wait to become one draw surface.
struct FxSpriteBatch
{
    uint16_t *indices;
    uint32_t indexCount;
    Material *material;
    const char *name; // of the effect
};

// 0x600 bytes in the DLL.
struct FxSystem
{
    bool isInitialized;                          // 0
    bool needsGarbageCollection;                 // 1
    int32_t msecNow;                             // 4
    volatile long frameCount;                    // 8
    int32_t firstFreeElem;                       // 12
    int32_t firstFreeTrailElem;                  // 16
    int32_t firstFreeTrail;                      // 20
    const FxVisState *visStateBufferRead;        // 24
    FxVisState *visStateBufferWrite;             // 28
    volatile long activeElemCount;               // 32
    volatile long activeTrailElemCount;          // 36
    volatile long activeTrailCount;              // 40
    FxEffect *effects;                           // 44
    FxPool<FxElem> *elems;                       // 48
    FxPool<FxTrail> *trails;                     // 52
    FxPool<FxTrailElem> *trailElems;             // 56
    FxVisState *visState;                        // 60
    FxEffectTint *effectTint;                    // 64
    volatile long gfxCloudCount;                 // 68
    volatile long iteratorCount;                 // 72: -1 while one thread has all effects to itself
    FxSpriteBatch sprite;                        // 76
    uint32_t restartList[FX_EFFECT_LIMIT / 32];  // 92
    FxSystem *mainMemSystem;                     // 156: itself
    uint16_t allEffectHandles[FX_EFFECT_LIMIT];  // 160: a ring
    volatile long firstActiveEffect;             // 1184
    volatile long firstNewEffect;                // 1200
    volatile long firstFreeEffect;               // 1204
    FxCamera cameraPrev;                         // 1208: for spawning and sorting
    FxCamera camera;                             // 1372: of the frame that is made now, for drawing
};

extern FxSystem fx_system;               // 0x1157C280
extern FxSystemBuffers fx_systemBuffers; // 0x115A5300

// ---- dvars ----

struct FxDvars
{
    bool enable;
    bool draw;
    bool drawSpriteEffect;
    bool drawNonSpriteEffect;
    bool drawTrailsEffect;
    bool cull;
    bool marks;
    bool marksSmodels;
    bool marksEnts;
    bool freeze;
    float debugBolt;
    bool count;
    float visMinTraceDist;
    bool profile;
    bool drawClouds;
};
extern FxDvars fx_dvars;

struct FxDvarDef
{
    const char *name;
    const char *description;
    uint32_t flags; // of the DLL's dvar system: 1 archived, 0x80 cheat
    bool *boolValue; // one of these two
    float *floatValue;
    float reset;
    float min;
    float max;
};
constexpr int32_t FX_DVAR_COUNT = 15;
extern const FxDvarDef fx_dvarDefs[FX_DVAR_COUNT];

// ---- what the effects need from the other systems ----

struct FxTraceResults
{
    float fraction;
    float normal[3];
    bool allsolid;
    bool startsolid;
};

struct FxHooks
{
    // Registers a dvar. From then on the engine keeps boolValue or floatValue up to date.
    void (*registerDvar)(const FxDvarDef &def) = nullptr;
    void (*print)(const char *text) = nullptr;

    // CG_DObjGetWorldBoneMatrix or, with a negative bone, the pose of the entity (inside of 0x102621F0).
    // False when the entity is gone or has no such bone.
    bool (*getBoneOrientation)(int32_t dobjHandle, int32_t boneIndex, orientation_t *orient) = nullptr;
    // CM_Trace against the world. contentMask is 0x811.
    void (*trace)(FxTraceResults *results, const float *start, const float *end, const float *mins, const float *maxs,
        int32_t contentMask) = nullptr;
    // 0x102BCD90: the light of the primary light that reaches a point.
    void (*getPrimaryLightColor)(const float *origin, float *rgb) = nullptr;
    // Plays a sound for entity 1022 when there is a listener. May be called from the threads that update effects
    // (there the DLL picks an alias and queues it with SND_AddPlayFXSoundAlias).
    void (*playSound)(snd_alias_list_t *sound, const float *origin) = nullptr;
    // For fx_debugBolt, like CL_AddDebugLine.
    void (*drawDebugLine)(const float *color, const float *start, const float *end) = nullptr;

    // Phys_ObjCreate and Phys_ObjSetAngularVelocity. angularVelocity is roll, pitch, yaw. Null when there is no room.
    void *(*createPhysObj)(XModel *model, const float *origin, const float *quat, const float *velocity,
        const float *angularVelocity) = nullptr;
    void (*destroyPhysObj)(void *physObj) = nullptr;
    void (*getPhysObjPlacement)(void *physObj, float *origin, float *quat) = nullptr;
};
void FX_SetHooks(const FxHooks &hooks);
extern FxHooks fx_hooks;

// ---- system ----

inline FxSystem *FX_GetSystem() { return &fx_system; }
void FX_InitSystem();
void FX_ResetSystem(FxSystem *system);
void FX_ShutdownSystem();
void FX_RegisterDvars();
// The asset of that name, with the effects that it names found too.
const FxEffectDef *FX_Register(const char *name);
// Replaces the names of other effects in def by the effects (Load_FxEffectDefFromName, 0x103D17B0).
void FX_ResolveEffectDef(FxEffectDef *def);
// Does that for every loaded effect. To be called when zones were loaded and before effects are played.
// Returns the number of effects.
int32_t FX_ResolveAllEffectDefs();
bool FX_EffectAffectsGameplay(const FxEffectDef *def);
bool FX_NeedsBoltUpdate(const FxEffectDef *def);

inline FxEffect *FX_EffectFromHandle(FxSystem *system, uint16_t handle) { return &system->effects[handle]; }
inline uint16_t FX_EffectToHandle(const FxSystem *system, const FxEffect *effect)
{
    return (uint16_t)(effect - system->effects);
}
inline FxElem *FX_ElemFromHandle(FxSystem *system, uint16_t handle) { return &system->elems[handle].item; }
inline FxTrail *FX_TrailFromHandle(FxSystem *system, uint16_t handle) { return &system->trails[handle].item; }
inline FxTrailElem *FX_TrailElemFromHandle(FxSystem *system, uint16_t handle)
{
    return &system->trailElems[handle].item;
}
inline const FxElemDef *FX_GetEffectElemDef(const FxEffect *effect, int32_t index)
{
    return &effect->def->elemDefs[index];
}
void *FX_GetElemPhysObj(const FxElem *elem);
void FX_SetElemPhysObj(FxElem *elem, void *physObj);

void FX_AddRefToEffect(FxEffect *effect);
void FX_DelRefToEffect(FxSystem *system, FxEffect *effect);
void FX_LockEffect(FxEffect *effect);
void FX_UnlockEffect(FxEffect *effect);
void FX_BeginIteratingOverEffects_Cooperative(FxSystem *system);
void FX_EndIteratingOverEffects_Cooperative(FxSystem *system);
void FX_RunGarbageCollection(FxSystem *system);
bool FX_IsEffectReferenced(const FxEffect *effect);
bool FX_IsEffectDone(const FxEffect *effect);

// Starts an effect. The caller gets a reference to it, or null when it was culled or there is no room.
FxEffect *FX_SpawnEffect(FxSystem *system, const FxEffectDef *def, int32_t msecBegin, const float *origin,
    const float (*axis)[3], uint16_t dobjHandle, int16_t boneIndex, uint16_t owner);
FxEffect *FX_SpawnOrientedEffect(const FxEffectDef *def, int32_t msecBegin, const float *origin, const float (*axis)[3]);
void FX_PlayOrientedEffect(const FxEffectDef *def, int32_t msecBegin, const float *origin, const float (*axis)[3]);
FxEffect *FX_SpawnBoltedEffect(const FxEffectDef *def, int32_t msecBegin, int32_t dobjHandle, int32_t boneIndex);
void FX_PlayBoltedEffect(const FxEffectDef *def, int32_t msecBegin, int32_t dobjHandle, int32_t boneIndex);
void FX_RetriggerEffect(FxEffect *effect, int32_t msecBegin);
void FX_SetEffectOrigin(FxEffect *effect, const float *origin);
void FX_SetEffectTint(FxEffect *effect, const uint8_t *color);
void FX_ThroughWithEffect(FxEffect *effect);
void FX_StopEffect(FxSystem *system, FxEffect *effect);
void FX_KillEffect(FxSystem *system, FxEffect *effect);
void FX_KillEffectDef(const FxEffectDef *def);
void FX_RemoveAllEffectElems(FxSystem *system, FxEffect *effect);
bool FX_GetBoneOrientation(int32_t dobjHandle, int32_t boneIndex, orientation_t *orient);

void FX_SpawnElem(FxSystem *system, FxEffect *effect, int32_t elemDefIndex, const FxSpatialFrame *effectFrameWhenPlayed,
    int32_t msecWhenPlayed, float distanceWhenPlayed, int32_t sequence);
void FX_SpawnTrailElem(FxSystem *system, FxEffect *effect, FxTrail *trail, const FxSpatialFrame *effectFrameWhenPlayed,
    int32_t msecWhenPlayed, float distanceWhenPlayed);
void FX_TrailElem_CompressBasis(const float (*basis)[3], int8_t (*compressed)[3]);
void FX_FreeElem(FxSystem *system, uint16_t elemHandle, FxEffect *effect, uint32_t elemClass);
void FX_FreeTrailElem(FxSystem *system, uint16_t trailElemHandle, FxEffect *effect, FxTrail *trail);

// How much of the view from start to end the smoke of effects leaves, 0 to 1.
float FX_GetVisibility(const float *start, const float *end);
void FX_AddVisBlocker(FxSystem *system, const float *posWorld, float radius, float opacity);
void FX_ToggleVisBlockerFrame(FxSystem *system);

// ---- fx_random ----

inline float FX_Random(int32_t randomSeed, FxRandKey key) { return fx_randomTable[randomSeed + key]; }
// The low 16 bits of the table's floats are a second row of random numbers.
int32_t FX_RandomBits(int32_t randomSeed, FxRandKey key);
int32_t FX_RandomInt(const FxIntRange &range, int32_t randomSeed, FxRandKey key);
inline float FX_RandomFloat(const FxFloatRange &range, int32_t randomSeed, FxRandKey key)
{
    return FX_Random(randomSeed, key) * range.amplitude + range.base;
}
int32_t FX_ElemRandomSeed(const FxEffect *effect, int32_t msec, int32_t sequence);
void FX_RandomDir(int32_t randomSeed, float *dir);
void FX_RandomlyRotateAxis(const float (*axisIn)[3], int32_t randomSeed, float (*axisOut)[3]);
// The visual of an elem that has several.
const FxElemVisuals &FX_GetElemVisuals(const FxElemDef *elemDef, int32_t randomSeed);
const FxElemMarkVisuals &FX_GetElemMarkVisuals(const FxElemDef *elemDef, int32_t randomSeed);

// ---- fx_update_util ----

void FX_SpatialFrameToOrientation(const FxSpatialFrame *frame, orientation_t *orient);
void FX_OrientationPosToWorldPos(const orientation_t *orient, const float *pos, float *out);
void FX_OrientationPosFromWorldPos(const orientation_t *orient, const float *pos, float *out);
void FX_OrientationDirToWorldDir(const orientation_t *orient, const float *dir, float *out);
void FX_GetSpawnOrigin(const FxSpatialFrame *frame, const FxElemDef *elemDef, int32_t randomSeed, float *origin);
void FX_OffsetSpawnOrigin(const FxSpatialFrame *frame, const FxElemDef *elemDef, int32_t randomSeed, float *origin);
void FX_GetOrientation(const FxElemDef *elemDef, const FxSpatialFrame *frameAtSpawn, const FxSpatialFrame *frameNow,
    int32_t randomSeed, orientation_t *orient);
void FX_AnglesToOrientedAxis(const float *anglesInRad, const orientation_t *orient, float (*axisOut)[3]);
void FX_GetElemAxis(const FxElemDef *elemDef, int32_t randomSeed, const orientation_t *orient, float msecElapsed,
    float (*axis)[3]);
void FX_GetVelocityAtTime(const FxElemDef *elemDef, int32_t randomSeed, float msecLifeSpan, float msecElapsed,
    const orientation_t *orient, const float *baseVel, float *velocity);
bool FX_CullSphere(const FxCamera *camera, int32_t frustumPlaneCount, const float *posWorld, float radius);
int32_t FX_GetElemLifeSpan(const FxElemDef *elemDef, int32_t randomSeed);

// ---- fx_update ----

// What the client's draw frame gives the effects (the part of refdef_t that 0x1025DD70 reads).
struct FxViewParms
{
    float tanHalfFovX;
    float tanHalfFovY;
    float origin[3];
    float axis[3][3];
    float viewOffset[3];
};
void FX_SetNextUpdateTime(int32_t msecNow);
void FX_SetNextUpdateCamera(const FxViewParms &view, float zfar);
extern float fx_viewTanHalfFovY; // of the last camera
void FX_BeginUpdate();
// First the effects that are not bolted, which need nothing of the client, then the others.
void FX_UpdateNonDependent();
void FX_UpdateRemaining();
void FX_EndUpdate();

void FX_StartNewEffect(FxSystem *system, FxEffect *effect);
void FX_UpdateEffectPartial(FxSystem *system, FxEffect *effect, int32_t msecUpdateBegin, int32_t msecUpdateEnd,
    float distanceBegin, float distanceEnd, const uint16_t *elemHandleStart, const uint16_t *elemHandleStop,
    const uint16_t *trailElemStart, const uint16_t *trailElemStop);
void FX_BeginLooping(FxSystem *system, FxEffect *effect, int32_t elemDefCount, const FxSpatialFrame *frameWhenPlayed,
    const FxSpatialFrame *frameNow, int32_t msecWhenPlayed, int32_t msecNow);
void FX_TriggerOneShot(FxSystem *system, FxEffect *effect, int32_t elemDefIndex, const FxSpatialFrame *frameWhenPlayed,
    int32_t msecWhenPlayed);
void FX_SpawnAllFutureLooping(FxSystem *system, FxEffect *effect, int32_t elemDefCount, const FxSpatialFrame *frameBegin,
    const FxSpatialFrame *frameEnd, int32_t msecWhenPlayed, int32_t msecUpdateBegin);
// Goes back in time: every effect that began before msec starts again and has to be updated up to now.
void FX_RewindTo(int32_t msec);
// The same over a change of zones: Setup before assets move or leave, Finish when the new ones are there.
void FX_RewindTo_Setup(int32_t msec);
void FX_RewindTo_Finish();
// The most time in which an effect of that kind can still leave something, up to msecMax.
int32_t FX_LimitStabilizeTimeForEffectDef(const FxEffectDef *def, int32_t msecMax);
// Without the loops of the elem itself.
int32_t FX_LimitStabilizeTimeForElemDef(const FxElemDef *elemDef, int32_t msecMax);

// ---- fx_sort ----

void FX_SortEffects(FxSystem *system);
void FX_SortNewElemsInEffect(FxSystem *system, FxEffect *effect);

// ---- fx_archive ----

struct FxArchive
{
    void *context;
    void (*write)(void *context, const void *data, size_t size);
    void (*read)(void *context, void *data, size_t size);
};
// Writes all effects that play. The data can only be read again by the same build of the program.
void FX_Save(const FxArchive &archive);
// False when the data was written while effects were updated (PLATFORM_ERR_SAVEGAME_BAD).
bool FX_Restore(const FxArchive &archive);

// ---- fx_impact ----

enum FxImpactFlags : uint32_t
{
    FX_IMPACT_FLAG_HEAD = 1,  // of flesh. The names of 1 and 2 are CoD4's
    FX_IMPACT_FLAG_FATAL = 2, // of flesh
    FX_IMPACT_FLAG_EXIT = 4,
};
constexpr int32_t FX_IMPACT_SURF_TYPE_FLESH = 7;

// WeaponDef::impactType as the DLL uses it.
enum FxWeaponImpactType : int32_t
{
    FX_WEAPON_IMPACT_NONE = 0,
    FX_WEAPON_IMPACT_COUNT = 9,
};
// The entry of the impact table for a weapon, -1 for none.
int32_t FX_GetImpactTypeForWeapon(int32_t weaponImpactType, uint32_t impactFlags);
const FxEffectDef *FX_GetImpactEffect(const FxImpactTable *table, int32_t weaponImpactType, int32_t surfType,
    uint32_t impactFlags);

// ---- fx_commands ----

struct FxTestView
{
    float origin[3];
    float forward[3];
    int32_t msecNow;
};
void CG_FxSetTestPosition(const FxTestView &view);
void CG_FxTest(const FxTestView &view, int32_t argc, const char *const *argv);

} // namespace qos
