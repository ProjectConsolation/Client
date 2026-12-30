#pragma once

// Ragdolls: the bodies of the dead. A ragdoll is made of capsules between bones and of joints. It first watches the
// animation for two frames, takes over its speed, follows it until the animation nearly ends and is then left alone.
// When it lies still its bodies are removed and only the pose stays.

#include "phys_main.h"
#include "xanim/dobj.h"

namespace qos
{

constexpr int32_t RAGDOLL_MAX_BODIES = 16;
constexpr int32_t RAGDOLL_MAX_DEFS = 2;
constexpr int32_t RAGDOLL_MAX_BONES = 16;
constexpr int32_t RAGDOLL_MAX_JOINTS = 32;
constexpr int32_t RAGDOLL_MAX_SELF_PAIRS = 36;
constexpr int32_t RAGDOLL_MAX_LIMIT_AXES = 3;

// ---- definitions, from ragdoll.cfg ----

enum RagdollJointType : int32_t
{
    RAGDOLL_JOINT_NONE,
    RAGDOLL_JOINT_HINGE,
    RAGDOLL_JOINT_SWIVEL,
};

struct RagdollBoneDef
{
    char animBoneTextNames[2][20]; // from the first to the second
    uint32_t animBoneNames[2];     // script strings, 0 for "none"
    float radius;
    bool mirror; // the bone's axes are turned by 180 degrees about z
    float percent; // read from the file, not used
    float mass;
    float friction; // not used
    float buoyancy; // not used without water
    int32_t parentBone; // -1: none
    int32_t geomType; // all are capsules, whatever the file says
};

struct RagdollJointDef
{
    uint8_t bone;
    RagdollJointType type;
    int32_t numLimitAxes;
    float limitAxes[RAGDOLL_MAX_LIMIT_AXES][3]; // in the space of the bone
    float minAngles[RAGDOLL_MAX_LIMIT_AXES];
    float maxAngles[RAGDOLL_MAX_LIMIT_AXES];
    float axisFriction[RAGDOLL_MAX_LIMIT_AXES];
};

struct RagdollDef
{
    bool bound; // the bone names are looked up
    int32_t numBones;
    RagdollBoneDef boneDefs[RAGDOLL_MAX_BONES];
    int32_t numJoints;
    RagdollJointDef jointDefs[RAGDOLL_MAX_JOINTS];
    int32_t numSelfPairs;
    uint8_t selfPairs[RAGDOLL_MAX_SELF_PAIRS][2];
};
extern RagdollDef ragdollDefs[RAGDOLL_MAX_DEFS];

// ---- the ragdoll of one entity ----

enum RagdollState : int32_t
{
    RAGDOLL_DEAD,
    RAGDOLL_DOBJ_WAIT,
    RAGDOLL_VELOCITY_CAPTURE,
    RAGDOLL_TUNNEL_TEST, // makes the bodies; over at once
    RAGDOLL_RUNNING,
    RAGDOLL_IDLE,
    RAGDOLL_NUM_STATES,
};

enum RagdollMode : int32_t
{
    RAGDOLL_MODE_START,
    RAGDOLL_MODE_ANIM,        // follows the animation, but falls
    RAGDOLL_MODE_ANIM_FADING, // the animation is past 60 %: gravity grows
    RAGDOLL_MODE_FREE,
};

struct RagdollBoneOrientation
{
    float origin[3];
    float orientation[4];
};

struct RagdollBone
{
    int32_t parentBone;
    uint8_t animBones[2];
    PhysObj *obj;
    float length;
    float center[3];
};

struct Ragdoll
{
    bool inUse;
    int32_t references;

    phys_mat44 captured[2][RAGDOLL_MAX_BONES]; // the last two poses of the animation; captureCount & 1 is the newer
    int32_t captureCount;
    RagdollMode mode;
    float captureDeltaT; // seconds

    int32_t def;
    int32_t entnum;
    int32_t localClientNum;
    RagdollState state;
    int32_t stateMsec; // counts twice as fast as the clock, see Ragdoll_Update
    int32_t stateFrames;
    int32_t velCaptureMsec;
    int32_t stableTime;
    int32_t numBones;
    RagdollBone bones[RAGDOLL_MAX_BONES];
    int32_t numJoints;
    rigid_body_constraint_ragdoll *joints[RAGDOLL_MAX_JOINTS];
    RagdollBoneOrientation boneOrientations[RAGDOLL_MAX_BONES]; // in the world. The DLL has room for two but uses one

    broad_phase_group *bpg;
    broad_phase_chosen_pair *selfPairs[RAGDOLL_MAX_SELF_PAIRS];
    int32_t selfPairCount;
    uint32_t gravityDir; // DynEnt_PackGravityDir
    float gravityScale;  // 1: follows g_defaultGravityScale

    bool hasLaunch;
    float launchForce[3];
    bool launchIsFree; // does not follow the animation at all
    int32_t launchBone;
};

struct RagdollHooks
{
    void (*print)(const char *text) = nullptr;
    uint32_t (*getString)(const char *name) = nullptr; // SL_GetString
    bool (*isPaused)() = nullptr;                      // cl_paused
    // Null: the entity has none at the moment.
    DObj_s *(*getDObj)(int32_t localClientNum, int32_t entnum) = nullptr;
    // Where the entity is drawn; that of the predicted player for the player himself.
    bool (*getPose)(int32_t localClientNum, int32_t entnum, float *origin, float *angles) = nullptr;
    // Calculates one bone into obj->skel.mat, with the pose of the entity (CG_DObjCalcBone, 0x102B8E20).
    void (*calcBone)(int32_t localClientNum, int32_t entnum, DObj_s *obj, uint8_t boneIndex) = nullptr;
    // Skeletons are kept relative to this point (the view, 0x12A50318). Without it they are in the world.
    void (*getSkelOffset)(float *offset) = nullptr;
};
extern RagdollHooks ragdollHooks;

// ---- for the client game ----

// reset: starts anew when there is one already. share: the entity's ragdoll of before when there is one, and not a second.
// force: a push in pounds * inches / second when the bodies are made. Null when there is no ragdoll free or no definition.
Ragdoll *Ragdoll_CreateForDObj(int32_t localClientNum, int32_t entnum, bool reset, bool share, const float *force);
void Ragdoll_Release(Ragdoll *body);
// Leaves origin alone when the ragdoll does not run yet.
void Ragdoll_GetRootOrigin(const Ragdoll *body, float *origin);
// While the bones of an entity with a ragdoll are calculated (its isRagdoll is set).
void Ragdoll_DoControllers(const Ragdoll *body, DObj_s *obj, const uint32_t *partBits);
// impulse all 0: away from the origin.
void Ragdoll_ExplosionEvent(bool isCylinder, const float *origin, float innerRadius, float outerRadius, const float *impulse, float scale);

// ---- for PhysHooks, and the end ----

void Ragdoll_PrologUpdate(int32_t msec);
void Ragdoll_Update(int32_t msec);
// Before Phys_Shutdown. All pointers to ragdolls are void afterwards.
void Ragdoll_Shutdown();

// all: also those with a gravity of their own.
void Ragdoll_FollowDefaultGravityDir(bool all);
void Ragdoll_FollowDefaultGravityScale(bool all);

// ---- ragdoll.cfg (ragdoll_cmds.cpp) ----

struct RagdollCommand
{
    const char *name;
    void (*function)(int32_t argc, const char *const *argv); // argv[0] is the name
};
extern const RagdollCommand ragdollCommands[];
extern const int32_t ragdollCommandCount;

// Between the files.
void Ragdoll_Print(const char *fmt, ...);
bool Ragdoll_NewState(Ragdoll *body, RagdollState state);
void Ragdoll_RestartAll(); // after a change of the definitions
extern Ragdoll ragdollBodies[RAGDOLL_MAX_BODIES];

} // namespace qos
