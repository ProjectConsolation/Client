#pragma once

// Physics objects of the client game: models and dynamic entities that fall, forces on them, and the frame.
// The server has none.

#include "database/zone/load_world.h"
#include "phys_system.h"

namespace qos
{

// ---- settings ----

struct PhysDvars
{
    float gravity = -800.0f;
    float bulletUpBias = 0.5f;
    float bulletSpinScale = 45.0f;
    bool entityCollision = true;
    float ragdollJointDampScale = 0.0399999991f;
    float dragLinear = 0.0299999993f;
    float dragAngular = 1.5f;
    float impactIntensityLimit = 50.0f;
    float impactSilenceWindow = 0.300000012f;
    float impactDistanceCutoff = 3000.0f;
    bool impactFx = true;
    float reevalFrequency = 3.0f;
    int32_t impactMaxPfxPerFrame = 100;

    float bulletForce = 400.0f; // dynEnt_
    float explodeForce = 500.0f;
    float explodeUpbias = 0.5f;
    float explodeSpinScale = 3.0f;
    float explodeMinForce = 40.0f;
    int32_t explodeMaxEnts = 20;
    float damageRadiusScale = 0.5f; // dynEnt_, of the server

    float piecesVelocity[3] = {}; // dynEntPieces_
    float piecesAngularVelocity[3] = {};
    float piecesImpactForce = 1000.0f;

    bool ragdollEnable = true;
    int32_t ragdollMaxLife = 20000; // ms
    float ragdollExplodeForce = 10000.0f;
    float ragdollExplodeUpbias = 0.800000012f;
    float ragdollBulletUpbias = 1.0f;
    float ragdollHitBoneForceScale = 5.0f;
    float ragdollBulletForceMin = 100.0f;
    float ragdollBulletForceMax = 5001.0f;
    float ragdollBulletDistanceMin = 10.0f;
    float ragdollBulletDistanceMax = 501.0f;
    int32_t ragdollBaselerpTime = 1000;
    int32_t ragdollJointlerpTime = 3000;
    float ragdollFilterTau = 0.800000012f;
    float ragdollJitterScale = 1.0f;
    float ragdollSelfCollisionScale = 1.20000005f;
};
extern PhysDvars physDvars;

// For the one who registers dvars: name, where the value goes, and the range.
struct PhysDvarInfo
{
    enum Type
    {
        BOOL,
        INT,
        FLOAT,
        VEC3
    };
    const char *name;
    Type type;
    void *value; // has the default until the game changes it
    float min;
    float max;
    uint32_t flags;
    const char *description;
};
extern const PhysDvarInfo physDvarInfos[];
extern const int32_t physDvarInfoCount;

// ---- what it needs from others ----

// A client entity as the static world of the physics sees it.
struct PhysEntity
{
    const void *id;          // the same in every frame
    float origin[3];         // where it is drawn
    float angles[3];
    bool moves;              // its trajectory is not stationary
    bool pushesOnly;         // trajectory type 11: a conveyor, only velocity counts
    float velocity[3];       // for pushesOnly
    uint32_t brushModel;     // when modelCount is 0
    const XModel *const *models;
    int32_t modelCount;
};

struct PhysHooks
{
    void (*warning)(const char *text) = nullptr;
    // Solid client entities (not of type 8) that touch the box. Calls found for each.
    void (*areaEntities)(const float *mins, const float *maxs, void (*found)(int32_t entnum, void *context), void *context) = nullptr;
    bool (*getEntity)(int32_t entnum, PhysEntity *entity) = nullptr; // false: gone
    // Dynamic entities without physics that touch the box.
    void (*addDynEnts)(const phys_vec3 &mins, const phys_vec3 &maxs, broad_phase_environment &env) = nullptr;
    // false: no such local client, or it is not in a game.
    bool (*getViewOrigin)(int32_t localClientNum, float *origin) = nullptr;
    // The effect of something hard against a surface type. false: there is none.
    bool (*playImpactEffect)(int32_t surfaceType, const float *origin, const float *normal) = nullptr;
    const void *(*findSoundAlias)(const char *name) = nullptr; // null when it does not exist
    // Before and after each frame: ragdolls and XDolls.
    void (*prologUpdate)(int32_t msec) = nullptr;
    void (*epilogUpdate)(int32_t msec) = nullptr;
};
extern PhysHooks physHooks;

// ---- objects ----

struct PhysObj : phys_free_list_node<PhysObj>
{
    enum : uint32_t
    {
        FLAG_EFFECTS = 1, // near enough to a player to make impact effects
        FLAG_NO_DRAG = 2, // ragdolls have their own
    };

    rigid_body *rb = nullptr;
    gjk_base_t *geom = nullptr;
    broad_phase_base *bpb = nullptr;
    phys_mat44 cg_to_rb; // the pose of the object as seen from its body, which sits at the centre of mass
    phys_mat44 cg_to_world;
    phys_mat44 lastPose; // at the start of the frame
    int32_t id = -1;     // objects with the same one (not -1) are one
    int32_t refCount = 1;
    float timeSinceImpact = 0.0f;
    float timeSinceReeval = 0.0f;
    uint32_t flags = 0;
    int32_t constraintCount = 0; // of the map; while there are any, it can rest without contacts
};

enum PhysWorld : int32_t
{
    PHYS_WORLD_DYNENT = 0,
    PHYS_WORLD_FX = 1,
    PHYS_WORLD_RAGDOLL = 2, // rests on one contact
};

// Once for each map, after the zone was loaded. false: no memory.
bool Phys_InitCommon();
void Phys_Shutdown();
bool Phys_IsInitialized();

// Takes geom over. Null when geom is null or there are too many objects.
PhysObj *Phys_ObjCreate(PhysWorld world, const float *position, const float *quat, gjk_base_t *geom, const PhysPreset *preset, int32_t id);
void Phys_ObjDestroy(PhysObj *obj);
void Phys_ObjGetPose(const PhysObj *obj, float *position, float *quat);
void Phys_ObjSetPose(PhysObj *obj, const float *position, const float *quat);
void Phys_ObjSetVelocity(PhysObj *obj, const float *velocity);
// Pitch, yaw and roll speeds, in radians.
void Phys_ObjSetAngularVelocity(PhysObj *obj, const float *velocity);
void Phys_ObjAddConstraint(PhysObj *obj);
void Phys_ObjRemoveConstraint(PhysObj *obj);
bool Phys_ObjIsAsleep(const PhysObj *obj);
// force is an impulse in pounds * inches / second.
void Phys_ObjAddForce(PhysObj *obj, const float *position, const float *force);
void Phys_ObjBulletImpact(PhysObj *obj, const float *position, const float *direction, float force, float scale);
// How a hit goes into the calculation above: up a bit, and further from the centre of mass.
void Phys_AdjustForBulletImpact(float *hitPos, float *hitDir, const float *centerOfMass);
void Phys_ObjSetGravityScale(PhysObj *obj, float scale); // and down again
void Phys_ObjSetGravityDir(PhysObj *obj, const float *direction);

// Fills in what a preset leaves open, from the size and the surface type.
void Phys_FixPreset(PhysPreset *preset, int32_t surfaceType, const float *size);
void Phys_MakeDefaultPreset(PhysPreset *preset, int32_t surfaceType, const float *size);

// Runs the simulation up to a client time in ms.
void Phys_RunToTime(int32_t time);
int32_t Phys_GetTime();

// ---- shapes (phys_geom_create.cpp) ----

// Temporary shapes live until the end of the step and only have what physics objects collide with.
gjk_base_t *Phys_CreateModelGeom(const XModel *model, uintptr_t id, bool temporary);
gjk_base_t *Phys_CreateModelsGeom(const XModel *const *models, int32_t count, uintptr_t id, bool temporary);
gjk_base_t *Phys_CreateBrushModelGeom(uint32_t brushModel, uintptr_t id, bool temporary);
gjk_base_t *Phys_CreateBoxGeom(const float *mins, const float *maxs, uintptr_t id, int32_t surfaceType, bool temporary);
// Along an axis of the box: from center - halfLength to center + halfLength.
gjk_base_t *Phys_CreateCapsuleGeom(const phys_vec3 &center, int32_t axis, float radius, float halfLength, uintptr_t id);
gjk_base_t *Phys_CreateDynEntGeom(const DynEntityDef *def, bool temporary);
int32_t Phys_CountModelGeoms(const XModel *model);
int32_t Phys_CountBrushModelGeoms(uint32_t brushModel, bool temporary);
int32_t Phys_GetModelSurfaceType(const XModel *model);
int32_t Phys_GetBrushSurfaceType(const cbrush_t *brush);
int32_t Phys_GetDynEntSurfaceType(const DynEntityDef *def);
void Phys_GetDynEntBounds(const DynEntityDef *def, float *mins, float *maxs);
// At least 1.25 inches on each side.
void Phys_MakeMinBounds(float *mins, float *maxs);
void Phys_ReleaseHull(const phys_hull *hull);
void Phys_ShutdownHulls();

// ---- the world (phys_world.cpp) ----

constexpr int32_t PHYS_CONTENTS_MASK = 0x2804411;

void Phys_QueryEnvironment(const phys_vec3 &mins, const phys_vec3 &maxs, broad_phase_environment &env);
// Adds something that stands still. geomCount is of the shape that create makes.
void Phys_AddStaticObject(broad_phase_environment &env, const void *key, const phys_mat44 &pose, int32_t geomCount,
                          gjk_base_t *(*create)(const void *context), const void *context, void (*activate)(void *), void *activateData);
void Phys_UpdateEntityBodies();
void Phys_ShutdownEntityBodies();

// ---- effects of impacts (phys_effects.cpp) ----

void Phys_InitImpactAliases();
// The sound of two surface types that hit each other. Only the splash of a dynamic entity uses it.
const void *Phys_GetImpactAlias(int32_t surfaceType1, int32_t surfaceType2);
constexpr int32_t SURFACE_TYPE_FOLIAGE = 8;
constexpr int32_t SURFACE_TYPE_WATER = 20;
void Phys_PlayImpactEffects();

// ---- small helpers ----

inline phys_mat44 phys_pose_to_mat(const float *position, const float *quat)
{
    phys_mat44 m = phys_quat_to_mat(quat);
    m.w = phys_vec3(position);
    return m;
}
phys_mat44 phys_angles_to_mat(const float *angles); // rows forward, left, up; no position

} // namespace qos
