#pragma once

// Dynamic entities: things of the map that can be hit, pushed and broken. The server knows where they stood at the
// start, traces against them and takes away their health. The client has their physics.

#include "physics/phys_main.h"
#include "qcommon/cm_world.h"

namespace qos
{

constexpr int32_t MAX_CREATED_DYNENTS = 512; // models that appear while the map runs
constexpr int32_t MAX_CREATED_CONSTRAINTS = 100;
constexpr uint8_t DYNENT_MAX_CONSTRAINTS = 4;

// An id with this bit is that of a brush, where only one number is kept.
constexpr uint16_t DYNENT_ID_BRUSH = 0x8000;

// DynEntityDef::flags
enum DynEntityDefFlags : int32_t
{
    DYNENT_DEF_START_PHYSICS = 1,
    DYNENT_DEF_COLLIDE = 2, // physics objects that touch it wake it up
    DYNENT_DEF_NO_DAMAGE = 4,
    DYNENT_DEF_NO_EXPLOSION = 8,
    DYNENT_DEF_CHAIN_DESTROY = 0x20, // damageDynEnt is destroyed with it
    DYNENT_DEF_REMOVE = 0x40,
};

// DynEntityClient::flags
enum DynEntityClientFlags : uint16_t
{
    DYNENT_CL_ACTIVE = 1,
    DYNENT_CL_VISIBLE = 2,
    DYNENT_CL_LINKED = 4,
    DYNENT_CL_PHYSICS = 8, // had physics
    DYNENT_CL_NO_PHYSICS = 0x20,
    DYNENT_CL_LINKED_TO_ENTITY = 0x40, // by a constraint
    DYNENT_CL_RELINK = 0x80,
    DYNENT_CL_SPLASHED = 0x100,
};

// DynEntityServer::flags
enum DynEntityServerFlags : uint16_t
{
    DYNENT_SV_ACTIVE = 1,
    DYNENT_SV_LINKED = 2,
};

struct DynEntityProps
{
    const char *name;
    bool active;      // is hit by bullets of the client
    bool clipMove;    // players walk against it
    bool usePhysics;
    bool destroyable;
};
const DynEntityProps *DynEnt_GetEntityProps(DynEntityType type);

struct DynEntHooks
{
    void (*warning)(const char *text) = nullptr;
    // Which local client is the first in a game; the entities belong to that one. -1: none.
    int32_t (*firstActiveClient)() = nullptr;
    bool (*isLocalPlayer)(int32_t entnum) = nullptr;
    int32_t (*clientTime)() = nullptr;
    // Where a client entity is drawn. false: it is not there.
    bool (*getEntityPose)(int32_t entnum, float *origin, float *angles) = nullptr;
    // -1: there is no client entity with this targetname.
    int32_t (*findEntity)(const char *targetname) = nullptr;
    PhysObj **(*entityPhysObj)(int32_t entnum) = nullptr; // where the entity keeps it

    // The renderer's cells and lights.
    void (*linkToRenderer)(uint32_t id, DynEntityDrawType drawType, const GfxPlacement *pose, const float *mins, const float *maxs) = nullptr;
    void (*unlinkFromRenderer)(uint32_t id, DynEntityDrawType drawType) = nullptr;
    void (*drawModel)(const XModel *model, const GfxPlacement *pose, uint16_t *lightingHandle) = nullptr;

    void (*playEffect)(const FxEffectDef *effect, const float *origin, const float axis[3][3]) = nullptr;
    // The hit of a bullet or, with isMelee, of a fist.
    void (*playBulletImpact)(int32_t localClientNum, int32_t sourceEntity, int32_t surfaceType, const float *origin, const float *normal,
                             bool isMelee) = nullptr;
    void (*playSplash)(int32_t localClientNum, const float *origin, const float *normal, const void *soundAlias) = nullptr;
    // A line of the client game against the world and entities.
    void (*traceLine)(trace_t *trace, const float *start, const float *end, uint32_t contentmask) = nullptr;

    // From the server to all clients, reliably.
    void (*sendServerCommand)(const char *text) = nullptr;
};
extern DynEntHooks dynEntHooks;

// The entity's PhysObj when a command has stopped its physics.
inline PhysObj *const PHYS_OBJ_STOPPED = (PhysObj *)-1;

// ---- shared (dynentity_coll.cpp) ----

DynEntityDef *DynEnt_GetEntityDef(uint32_t id, DynEntityDrawType drawType);
DynEntityClient *DynEnt_GetClientEntity(uint32_t id, DynEntityDrawType drawType);
DynEntityServer *DynEnt_GetServerEntity(uint32_t id, DynEntityDrawType drawType);
DynEntityColl *DynEnt_GetEntityColl(DynEntityCollType collType, uint32_t id);
uint32_t DynEnt_GetId(const DynEntityDef *def, DynEntityDrawType drawType);
int32_t DynEnt_GetContents(const DynEntityDef *def);
float DynEnt_GetRadius(const DynEntityDef *def);
// Squared, from the box around its sphere. inCylinder: without the height.
float DynEnt_GetDistanceSq(const DynEntityDef *def, const float *poseOrigin, const float *point, bool inCylinder);

void DynEnt_ClearCollWorld(DynEntityCollType collType);
void DynEnt_UnlinkEntity(DynEntityCollType collType, uint32_t id);
void DynEnt_LinkEntity(DynEntityCollType collType, uint32_t id, const float *absMins, const float *absMaxs);

// These change results only when something nearer is hit.
void DynEntCl_ClipMoveTrace(const moveclip_t *clip, trace_t *results);
void DynEntCl_PointTrace(const pointtrace_t *clip, trace_t *results);
void DynEntSv_ClipMoveTrace(const moveclip_t *clip, trace_t *results);
void DynEntSv_PointTrace(const pointtrace_t *clip, trace_t *results);
// 0: nothing in between, else -1.
int32_t DynEntSv_ClipSightTrace(const sightclip_t *clip);
int32_t DynEntSv_PointSightTrace(const sightpointtrace_t *clip);
int32_t DynEntCl_AreaEntities(DynEntityDrawType drawType, const float *mins, const float *maxs, int32_t contents, uint16_t *list,
                              int32_t maxCount);
int32_t DynEntSv_AreaEntities(DynEntityDrawType drawType, const float *mins, const float *maxs, int32_t contents, uint16_t *list,
                              int32_t maxCount);

// ---- client (dynentity_client.cpp) ----

// After the map is loaded and at each new game; also starts the physics.
void DynEntCl_InitEntities(int32_t localClientNum);
void DynEntCl_Shutdown(int32_t localClientNum);
// Each frame: runs the physics and moves everything.
void DynEntCl_ProcessEntities(int32_t localClientNum);

PhysObj *DynEntCl_CreatePhysObj(const DynEntityDef *def, DynEntityClient *client, bool startTimer);
void DynEntCl_DestroyPhysObj(const DynEntityDef *def, DynEntityClient *client);
// Puts a model into the world. DYNENT_NONE: too many.
uint16_t DynEntCl_CreateEntity(XModel *model, const float *origin, const float *quat, const float *hitPos, const float *hitDir, bool explosion);
// The server says that an entity broke.
void DynEntCl_DestroyEvent(int32_t localClientNum, uint32_t id, DynEntityDrawType drawType, const float *hitPos, const float *hitDir);
// true: hit one.
bool DynEntCl_BulletHitEvent(int32_t localClientNum, int32_t sourceEntity, const float *start, const float *end, int32_t damage, bool isMelee);
// axis: forward, right and up of the view.
void DynEntCl_MeleeEvent(int32_t localClientNum, int32_t entnum, const float *eye, const float axis[3][3], float range, float width,
                         float height, int32_t damage);

struct DynEntExplosion
{
    const float *origin;
    bool isCylinder;
    float innerRadius;
    float outerRadius;
    float direction[3]; // all 0: away from the origin
    float strength;     // at the inner radius
    int32_t innerDamage;
    int32_t outerDamage;
    bool hitAll; // also those with DYNENT_DEF_NO_EXPLOSION
};
void DynEntCl_ExplosionEvent(int32_t localClientNum, const DynEntExplosion &explosion);
void DynEntCl_AddToEnvironment(const phys_vec3 &mins, const phys_vec3 &maxs, broad_phase_environment &env); // for PhysHooks

extern float g_defaultGravityDir[3];
extern float g_defaultGravityScale;
constexpr uint32_t DYNENT_DEFAULT_GRAVITY_DIR = 2146434048; // straight down: follows g_defaultGravityDir
uint32_t DynEnt_PackGravityDir(const float *dir);
void DynEnt_UnpackGravityDir(uint32_t packed, float *dir);

// ---- constraints (dynentity_constraints.cpp) ----

extern DynEntityPhysConstraint g_createdConstraints[MAX_CREATED_CONSTRAINTS];
DynEntityPhysConstraint *DynEnt_GetConstraint(uint8_t index); // null for DYNENT_NO_CONSTRAINT
void DynEnt_ResetCreatedConstraints();
void DynEnt_SetupConstraints(const DynEntityDef *def, PhysObj *obj);
void DynEnt_UpdateConstraints(const DynEntityDef *def, const DynEntityClient *client);
void DynEnt_ForgetConstraintObjects(const DynEntityDef *def);
void DynEnt_DestroyConstraintObject(DynEntityPhysConstraint *constraint);
bool DynEnt_AddConstraint(DynEntityDef *def, DynEntityClient *client, const DynEntityPhysConstraint &constraint);
void DynEnt_RemoveCreatedConstraints(DynEntityDef *def, uint32_t targetnameHash);
void DynEnt_LinkConstraintToEntity(DynEntityDef *def, DynEntityClient *client, uint32_t targetnameHash, int32_t entnum);

// ---- server (dynentity_server.cpp) ----

void DynEntSv_InitEntities();
void DynEntSv_StartPhysics(const char *targetname);
// explosion: not for those with DYNENT_DEF_NO_EXPLOSION.
void DynEntSv_Damage(uint32_t id, DynEntityDrawType drawType, const float *hitPos, const float *hitDir, int32_t damage, bool explosion);
void DynEntSv_RadiusDamage(const float *origin, float radius, float innerDamage, float outerDamage, const float *coneDirection,
                           float coneAngleCos);

// ---- pieces (dynentity_pieces.cpp) ----

void DynEntPieces_Reset();
void DynEntPieces_SpawnPhysicsModels(const XModelPieces *pieces, const float *origin, const float axis[3][3], const float *hitPos,
                                     const float *hitDir);
void DynEntPieces_AddDrawSurfs();

// ---- the physics server command (dynentity_cmds.cpp) ----

uint32_t DynEnt_HashName(const char *name);
void DynEnt_ServerCommand(int32_t localClientNum, int32_t argc, const char *const *argv); // argv[1] is the letter

} // namespace qos
