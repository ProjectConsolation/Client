#pragma once

// Effects, impact effects, xml trees, scene animations, cutscenes and custom cameras.
// Offsets in comments are those of the 32-bit struct.

#include "zone_assets.h"

#include <cstddef>

namespace qos
{

// ---- fx ----

struct FxFloatRange
{
    float base;
    float amplitude;
};
static_assert(sizeof(FxFloatRange) == 8);

struct FxIntRange
{
    int32_t base;
    int32_t amplitude;
};
static_assert(sizeof(FxIntRange) == 8);

struct FxSpawnDefLooping
{
    int32_t intervalMsec;
    int32_t count; // 0x7FFFFFFF: without end
};

struct FxSpawnDefOneShot
{
    FxIntRange count;
};

union FxSpawnDef
{
    FxSpawnDefLooping looping;
    FxSpawnDefOneShot oneShot;
};
static_assert(sizeof(FxSpawnDef) == 8);

struct FxElemAtlas
{
    uint8_t behavior;
    uint8_t index;
    uint8_t fps;
    uint8_t loopCount;
    uint8_t colIndexBits;
    uint8_t rowIndexBits;
    int16_t entryCount;
};
static_assert(sizeof(FxElemAtlas) == 8);

struct FxElemVec3Range
{
    float base[3];
    float amplitude[3];
};

struct FxElemVelStateInFrame
{
    FxElemVec3Range velocity;
    FxElemVec3Range totalDelta;
};

struct FxElemVelStateSample
{
    FxElemVelStateInFrame local;
    FxElemVelStateInFrame world;
};
static_assert(sizeof(FxElemVelStateSample) == 96);

struct FxElemVisualState
{
    uint8_t color[4];
    float rotationDelta;
    float rotationTotal;
    float size[2];
    float scale;
};

struct FxElemVisStateSample
{
    FxElemVisualState base;
    FxElemVisualState amplitude;
};
static_assert(sizeof(FxElemVisStateSample) == 48);

struct FxTrailVertex
{
    float pos[2];
    float normal[2];
    float texCoord;
};
static_assert(sizeof(FxTrailVertex) == 20);

struct FxTrailDefDisk
{
    int32_t scrollTimeMsec;
    int32_t repeatDist;
    int32_t splitDist;
    int32_t vertCount;
    DiskPtr verts;
    int32_t indCount;
    DiskPtr inds;
};
static_assert(sizeof(FxTrailDefDisk) == 28);

struct FxTrailDef
{
    int32_t scrollTimeMsec;
    int32_t repeatDist;
    int32_t splitDist;
    int32_t vertCount;
    FxTrailVertex *verts;
    int32_t indCount;
    uint16_t *inds;
};

enum FxElemType : uint8_t
{
    FX_ELEM_TYPE_SPRITE_BILLBOARD = 0,
    FX_ELEM_TYPE_SPRITE_ORIENTED = 1,
    FX_ELEM_TYPE_TAIL = 2,
    FX_ELEM_TYPE_TRAIL = 3,
    FX_ELEM_TYPE_CLOUD = 4,
    FX_ELEM_TYPE_MODEL = 5,
    FX_ELEM_TYPE_OMNI_LIGHT = 6,
    FX_ELEM_TYPE_SPOT_LIGHT = 7,
    FX_ELEM_TYPE_SOUND = 8,
    FX_ELEM_TYPE_DECAL = 9,
    FX_ELEM_TYPE_RUNNER = 10,
    FX_ELEM_TYPE_COUNT = 11,
};

// An effect that is only named in the zone. The loader leaves the name here. The DLL replaces it at once by the
// asset of that name (Load_FxEffectDefFromName, 0x103D17B0), which needs the asset database.
union FxEffectDefRef
{
    const char *name;
    const FxEffectDef *handle;
};

// Which member is used follows from the elemType. Lights have no visuals.
union FxElemVisuals
{
    const void *anonymous;
    Material *material;
    XModel *model;
    FxEffectDefRef effectDef; // runners
    const char *soundName;
};
static_assert(sizeof(FxElemVisuals) == 8);

struct FxElemMarkVisualsDisk
{
    DiskPtr materials[2];
};
static_assert(sizeof(FxElemMarkVisualsDisk) == 8);

struct FxElemMarkVisuals
{
    Material *materials[2];
};

union FxElemDefVisuals
{
    FxElemMarkVisuals *markArray; // decals
    FxElemVisuals *array;         // visualCount > 1
    FxElemVisuals instance;
};
static_assert(sizeof(FxElemDefVisuals) == 8);

struct FxElemDefDisk
{
    int32_t flags;
    FxSpawnDef spawn;
    FxFloatRange spawnRange;
    FxFloatRange fadeInRange;
    FxFloatRange fadeOutRange;
    float spawnFrustumCullRadius;
    FxIntRange spawnDelayMsec;
    FxIntRange lifeSpanMsec;
    FxFloatRange spawnOrigin[3];
    FxFloatRange spawnOffsetRadius;
    FxFloatRange spawnOffsetHeight;
    FxFloatRange spawnAngles[3];
    FxFloatRange angularVelocity[3];
    FxFloatRange initialRotation;
    FxFloatRange gravity;
    FxFloatRange reflectionFactor;
    FxElemAtlas atlas;
    uint8_t elemType;
    uint8_t visualCount;
    uint8_t velIntervalCount;
    uint8_t visStateIntervalCount;
    DiskPtr velSamples;
    DiskPtr visSamples;
    DiskPtr visuals;
    float collMins[3];
    float collMaxs[3];
    DiskPtr effectOnImpact;
    DiskPtr effectOnDeath;
    DiskPtr effectEmitted;
    FxFloatRange emitDist;
    FxFloatRange emitDistVariance;
    DiskPtr trailDef;
    uint8_t sortOrder;
    uint8_t lightingFrac;
    uint8_t useItemClip;
    uint8_t unused[1];
};
static_assert(sizeof(FxElemDefDisk) == 252);
static_assert(offsetof(FxElemDefDisk, elemType) == 176 && offsetof(FxElemDefDisk, visuals) == 188);
static_assert(offsetof(FxElemDefDisk, effectOnImpact) == 216 && offsetof(FxElemDefDisk, trailDef) == 244);

struct FxElemDef
{
    int32_t flags;
    FxSpawnDef spawn;
    FxFloatRange spawnRange;
    FxFloatRange fadeInRange;
    FxFloatRange fadeOutRange;
    float spawnFrustumCullRadius;
    FxIntRange spawnDelayMsec;
    FxIntRange lifeSpanMsec;
    FxFloatRange spawnOrigin[3];
    FxFloatRange spawnOffsetRadius;
    FxFloatRange spawnOffsetHeight;
    FxFloatRange spawnAngles[3];
    FxFloatRange angularVelocity[3];
    FxFloatRange initialRotation;
    FxFloatRange gravity;
    FxFloatRange reflectionFactor;
    FxElemAtlas atlas;
    uint8_t elemType; // FxElemType
    uint8_t visualCount;
    uint8_t velIntervalCount;
    uint8_t visStateIntervalCount;
    FxElemVelStateSample *velSamples; // velIntervalCount + 1
    FxElemVisStateSample *visSamples; // visStateIntervalCount + 1
    FxElemDefVisuals visuals;
    float collMins[3];
    float collMaxs[3];
    FxEffectDefRef effectOnImpact;
    FxEffectDefRef effectOnDeath;
    FxEffectDefRef effectEmitted;
    FxFloatRange emitDist;
    FxFloatRange emitDistVariance;
    FxTrailDef *trailDef;
    uint8_t sortOrder;
    uint8_t lightingFrac;
    uint8_t useItemClip;
    uint8_t unused[1];
};

// totalSize and flags are the other way round in CoD4.
struct FxEffectDefDisk
{
    DiskPtr name;
    int32_t totalSize;
    int32_t flags;
    int32_t msecLoopingLife;
    int32_t elemDefCountLooping;
    int32_t elemDefCountOneShot;
    int32_t elemDefCountEmission;
    DiskPtr elemDefs;
};
static_assert(sizeof(FxEffectDefDisk) == 32);

struct FxEffectDef
{
    const char *name;
    int32_t totalSize; // of the 32-bit effect with all of its data
    int32_t flags;     // 2: the effect is lit where it is spawned
    int32_t msecLoopingLife;
    int32_t elemDefCountLooping;
    int32_t elemDefCountOneShot;
    int32_t elemDefCountEmission;
    FxElemDef *elemDefs; // looping, then one shot, then emission
};

// ---- impactfx ----

constexpr int32_t FX_IMPACT_TYPE_COUNT = 13;
constexpr int32_t FX_IMPACT_NONFLESH_COUNT = 30; // one for each surface type
constexpr int32_t FX_IMPACT_FLESH_COUNT = 4;

struct FxImpactEntryDisk
{
    DiskPtr nonflesh[FX_IMPACT_NONFLESH_COUNT];
    DiskPtr flesh[FX_IMPACT_FLESH_COUNT];
};
static_assert(sizeof(FxImpactEntryDisk) == 136);

struct FxImpactEntry
{
    FxEffectDef *nonflesh[FX_IMPACT_NONFLESH_COUNT];
    FxEffectDef *flesh[FX_IMPACT_FLESH_COUNT];
};

struct FxImpactTableDisk
{
    DiskPtr name;
    DiskPtr table;
};
static_assert(sizeof(FxImpactTableDisk) == 8);

struct FxImpactTable
{
    const char *name;
    FxImpactEntry *table; // FX_IMPACT_TYPE_COUNT
};

// ---- xmltree ----

struct xmlNode;

struct xmlAttributeDisk
{
    DiskPtr name;
    DiskPtr value;
    int32_t unknown_8;
};
static_assert(sizeof(xmlAttributeDisk) == 12);

struct xmlAttribute
{
    const char *name;
    const char *value;
    int32_t unknown_8; // 0 in every stock tree
};

constexpr int32_t XML_MAX_ATTRIBUTES = 8;

struct xmlAttribListDisk
{
    int32_t count;
    DiskPtr attributes[XML_MAX_ATTRIBUTES];
};
static_assert(sizeof(xmlAttribListDisk) == 36);

struct xmlAttribList
{
    int32_t count;
    xmlAttribute *attributes[XML_MAX_ATTRIBUTES];
};

struct xmlNodeListDisk
{
    int32_t count;
    DiskPtr nodes;
};
static_assert(sizeof(xmlNodeListDisk) == 8);

struct xmlNodeList
{
    int32_t count;
    xmlNode **nodes;
};

struct xmlNodeComplexDisk
{
    DiskPtr name;
    xmlAttribListDisk attributes;
    xmlNodeListDisk children;
};
static_assert(sizeof(xmlNodeComplexDisk) == 48);

// An element with its attributes and children.
struct xmlNodeComplex
{
    const char *name;
    xmlAttribList attributes;
    xmlNodeList children;
};

struct xmlNodeDisk
{
    DiskPtr value;
    int32_t type;
    DiskPtr complex;
};
static_assert(sizeof(xmlNodeDisk) == 12);

struct xmlNode
{
    const char *value; // null in every stock tree
    int32_t type;      // 1 in every stock tree, where every node is an element
    xmlNodeComplex *complex;
};

struct XmlTreeDisk
{
    xmlNodeListDisk nodes;
    DiskPtr name;
};
static_assert(sizeof(XmlTreeDisk) == 12);

struct XmlTree
{
    xmlNodeList nodes;
    const char *name;
};

// ---- scene_animation ----

enum AnimReferenceType : int32_t
{
    ANIM_REFERENCE_ENTITY = 0,
    ANIM_REFERENCE_CAMERA = 1,
    ANIM_REFERENCE_NOTIFY = 2, // only its notetracks are used
};

struct AnimReferenceDisk
{
    DiskPtr entityName;
    uint16_t animName;
    int32_t type;
    DiskPtr anim;
};
static_assert(sizeof(AnimReferenceDisk) == 16);

struct AnimReference
{
    const char *entityName; // who plays it: EntityDef::animEntityName of a cutscene
    uint16_t animName;      // script string
    int32_t type;           // AnimReferenceType
    XAnimParts *anim;
};

struct SceneAnimResourceDisk
{
    DiskPtr name;
    int32_t animCount;
    uint8_t looping;
    DiskPtr anims;
};
static_assert(sizeof(SceneAnimResourceDisk) == 16);

struct SceneAnimResource
{
    const char *name;
    int32_t animCount;
    uint8_t looping; // never finishes by itself
    AnimReference *anims;
};

// ---- cutscene ----

struct ModelAttachmentDisk
{
    DiskPtr modelName;
    DiskPtr tagName;
};
static_assert(sizeof(ModelAttachmentDisk) == 8);

struct ModelAttachment
{
    const char *modelName;
    const char *tagName;
};

struct EntityDefDisk
{
    DiskPtr targetName;
    uint8_t isPlayer;
    int32_t endAction;
    DiskPtr animEntityName;
    uint8_t spawn;
    uint8_t keepAfterEnd;
    uint16_t classname;
    int32_t modelCount;
    DiskPtr models;
};
static_assert(sizeof(EntityDefDisk) == 28);
static_assert(offsetof(EntityDefDisk, animEntityName) == 12 && offsetof(EntityDefDisk, classname) == 18);

struct EntityDef
{
    const char *targetName;     // of the entity in the level
    uint8_t isPlayer;           // the entity is the player; targetName is null
    int32_t endAction;          // 1: an actor becomes a corpse. Otherwise its AI goes on
    const char *animEntityName; // the entity's name in the scene animations
    uint8_t spawn;              // made for the cutscene
    uint8_t keepAfterEnd;       // a spawned entity is not freed at the end
    uint16_t classname;         // script string, for spawned entities
    int32_t modelCount;
    ModelAttachment *models; // the first is the entity's own model, without a tag
};

struct SectionDefDisk
{
    int32_t entityCount;
    DiskPtr entities;
    int32_t sceneAnimCount;
    DiskPtr sceneAnims;
};
static_assert(sizeof(SectionDefDisk) == 16);

struct SectionDef
{
    int32_t entityCount;
    EntityDef *entities;
    int32_t sceneAnimCount;
    SceneAnimResource **sceneAnims; // the first that does not loop sets the length of the section
};

struct CutsceneResourceDisk
{
    DiskPtr name;
    uint8_t looping;
    uint8_t skippable;
    uint8_t unknown_6;
    uint8_t hidePlayer;
    uint8_t unknown_8;
    uint8_t hideHud;
    uint8_t unknown_A;
    uint8_t renderPlayerFull;
    uint8_t keepCameraEffects;
    int32_t entityCount;
    DiskPtr entities;
    int32_t sectionCount;
    DiskPtr sections;
};
static_assert(sizeof(CutsceneResourceDisk) == 32);
static_assert(offsetof(CutsceneResourceDisk, entityCount) == 16);

struct CutsceneResource
{
    const char *name;
    uint8_t looping;           // starts again at the first section
    uint8_t skippable;         // the player can end it with a button
    uint8_t unknown_6;         // 1 in the stock cutscenes looked at
    uint8_t hidePlayer;        // CL_CutsceneNoRenderBond
    uint8_t unknown_8;         // 1 in the stock cutscenes looked at
    uint8_t hideHud;           // CL_CutsceneNoHud
    uint8_t unknown_A;         // 0 in the stock cutscenes looked at
    uint8_t renderPlayerFull;  // CL_CutsceneRenderPlayerFull
    uint8_t keepCameraEffects; // 0: CL_CutsceneStopCameraEffects
    int32_t entityCount;       // there for all sections
    EntityDef *entities;
    int32_t sectionCount;
    SectionDef *sections;
};

// ---- custom_camera ----

// The names are those of the table at 0x10552F44.
enum CustomCameraViewType : int32_t
{
    CUSTOM_CAMERA_VIEW_NONE = 0,
    CUSTOM_CAMERA_VIEW_WORLD = 1,
    CUSTOM_CAMERA_VIEW_OFFSET = 2,
    CUSTOM_CAMERA_VIEW_OFFSET_ABS = 3,
    CUSTOM_CAMERA_VIEW_ENTITY = 4,
    CUSTOM_CAMERA_VIEW_ENTITY_ABS = 5,
    CUSTOM_CAMERA_VIEW_VEHICLE_DRIVER = 6,
    CUSTOM_CAMERA_VIEW_EXTERNAL = 7,
    CUSTOM_CAMERA_VIEW_COUNT = 8,
};

// Accelerations and decelerations are times inside of the lerp time. -1 is the default.
struct CustomCameraDisk
{
    DiskPtr name;
    int32_t viewType;
    DiskPtr entityName;
    DiskPtr lookAtEntityName;
    float origin[3];
    float angles[3];
    float lookAtOffset[3];
    float lerpTime;
    float lerpAccelTime;
    float lerpDecelTime;
    float dofNearStart;
    float dofNearEnd;
    float dofFarStart;
    float dofFarEnd;
    float dofNearBlur;
    float dofFarBlur;
    float dofLerpTime;
    float dofLerpAccelTime;
    float dofLerpDecelTime;
    float fov;
    float fovLerpTime;
    float fovLerpAccelTime;
    float fovLerpDecelTime;
};
static_assert(sizeof(CustomCameraDisk) == 116);
static_assert(offsetof(CustomCameraDisk, lerpTime) == 52 && offsetof(CustomCameraDisk, fov) == 100);

struct CustomCamera
{
    const char *name;
    int32_t viewType;             // CustomCameraViewType
    const char *entityName;       // "*player" is the player who gets the camera, "" is none
    const char *lookAtEntityName; // the same
    float origin[3];              // relative to the entity, except for a world view
    float angles[3];              // added to the direction to the look at entity, when there is one
    float lookAtOffset[3];        // relative to the look at entity
    float lerpTime;               // in seconds
    float lerpAccelTime;
    float lerpDecelTime;
    float dofNearStart;
    float dofNearEnd;
    float dofFarStart;
    float dofFarEnd;
    float dofNearBlur;
    float dofFarBlur;
    float dofLerpTime;
    float dofLerpAccelTime;
    float dofLerpDecelTime;
    float fov; // 0: not changed
    float fovLerpTime;
    float fovLerpAccelTime;
    float fovLerpDecelTime;
};

struct CustomCameraListDisk
{
    DiskPtr name;
    int32_t cameraCount;
    DiskPtr cameras;
};
static_assert(sizeof(CustomCameraListDisk) == 12);

struct CustomCameraList
{
    const char *name;
    int32_t cameraCount;
    CustomCamera *cameras;
};

void Dump_RegisterFxScene(); // the types of load_scene.cpp, called by Dump_RegisterFx

} // namespace qos
