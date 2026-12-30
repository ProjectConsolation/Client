#pragma once

// Inverse kinematics of the players: it brings the hands and the weapon into the view, turns the spine with the aim
// and puts the feet on the ground. How it works: docs/IK.md.

#include "bgame/bg_dvars.h"

#include <cstddef>
#include <cstdint>

namespace qos
{

struct DObj_s;
struct WeaponDef;
struct clientInfo_t;
struct playerState_t;

enum IKBoneNames : int32_t // names at 0x1055D098
{
    IKBONE_INVALID = -1,
    IKBONE_TAG_ORIGIN = 0,
    IKBONE_MAINROOT = 1,
    IKBONE_SPINELOWER = 2,
    IKBONE_SPINEMID = 3,
    IKBONE_SPINEUPPER = 4,
    IKBONE_NECK = 5,
    IKBONE_HEAD = 6,
    IKBONE_L_CLAVICLE = 7,
    IKBONE_L_UPPERARM = 8,
    IKBONE_L_FOREARM = 9,
    IKBONE_L_WRIST = 10,
    IKBONE_L_WRIST_TWIST = 11,
    IKBONE_R_CLAVICLE = 12,
    IKBONE_R_UPPERARM = 13,
    IKBONE_R_FOREARM = 14,
    IKBONE_R_WRIST = 15,
    IKBONE_R_WRIST_TWIST = 16,
    IKBONE_L_THIGH = 17,
    IKBONE_L_CALF = 18,
    IKBONE_L_FOOT = 19,
    IKBONE_R_THIGH = 20,
    IKBONE_R_CALF = 21,
    IKBONE_R_FOOT = 22,
    IKBONE_WEAPON = 23,
    IKBONE_FIRST_FINGER = 24,
    IKBONE_FIRST_RIGHT_FINGER = 39,
    IKBONE_COUNT = 54,
};

enum IKMiscBoneNames : int32_t // names at 0x1055CFCC; tags of the weapon
{
    IKMISCBONE_LEFT_HAND = 0,
    IKMISCBONE_RIGHT_HAND = 1,
    IKMISCBONE_FLASH = 2,
    IKMISCBONE_FLASH_SILENCED = 3,
    IKMISCBONE_DRONE = 4,
    IKMISCBONE_COUNT = 5,
};

// The numbers are the DLL's, most names are mine.
enum IKLayerNames : int32_t
{
    IKLAYER_TERRAIN = 1,
    IKLAYER_TEST_HANDS = 3,
    IKLAYER_COVER_FOREGRIP = 4,
    IKLAYER_LEFT_HAND_ON_GUN = 5,
    IKLAYER_WEAPON_OFFSET = 6,
    IKLAYER_HEAD_PITCH = 7,
    IKLAYER_HEAD_PITCH_COVER = 8,
    IKLAYER_RECOIL_GENERIC = 9,
    IKLAYER_RECOIL_DEFINED = 10,
    IKLAYER_CROUCH_POSE = 12,
    IKLAYER_CROUCH = 13,
    IKLAYER_ALIGN = 14,
    IKLAYER_MOVEMENT_EFFECTS = 15,
    IKLAYER_BODY_BACK = 16,
    IKLAYER_COVER_AIM = 17,
    IKLAYER_LOW_COVER_AIM = 18,
    IKLAYER_LOW_COVER_AIM_SIDE = 19,
    IKLAYER_SCRIPTED_WEAPON = 20,
    IKLAYER_TRAVERSE_WEAPON = 21,
    IKLAYER_GUN_DROP_WALL = 22,
    IKLAYER_FOOT_PLANT = 23,
    IKLAYER_RELOAD = 24,
    IKLAYER_LEFT_ARM_ORIENT = 25,
    IKLAYER_STRAIGHTEN_WRIST = 26,
    IKLAYER_HEAD_PITCH_CROUCHED = 27,
    IKLAYER_COVER_DROP_WALL = 28,
    IKLAYER_SPRINT_WEAPON = 31,
    IKLAYER_PIPE = 32,
    IKLAYER_LADDER = 33,
    IKLAYER_COVER_DUCK = 34,
    IKLAYER_COUNT = 35,
};

// Row vectors: a point in a child is taken to its parent by p * matrix, and world = local * parentWorld.
struct IKMatrix
{
    float m[4][4];
};

struct IKJointVars
{
    bool valid;
    float upperLength;
    float upperInv;  // 1 / (2 * upper)
    float upperDiff; // (upper^2 - lower^2) / (2 * upper)
    float lowerLength;
    float lowerInv;
    float lowerDiff;
};
static_assert(sizeof(IKJointVars) == 28);

struct ikLerpInfo_t
{
    int32_t lastTime;
    float lerp;
    bool enabled;
};
static_assert(sizeof(ikLerpInfo_t) == 12);

struct ikMovement_t // the sway and the bob of the weapon
{
    int32_t lastTime;
    float lastViewAngles[3];
    float swayAngles[3];
    float swayOffset[3];
    float unknown_28[3];
    float bob[3];
};
static_assert(sizeof(ikMovement_t) == 64);

// 0x870 bytes in the DLL, where there are 128 at 0x1118B7E0. Field names are mine.
struct IKState
{
    bool used;
    int32_t entityNum;
    int32_t clientNum; // the player: another number than the entity for his shadow
    int32_t unknown_0C; // 1
    const DObj_s *obj;
    uint32_t objUniqueId; // 0x14
    bool haveBones;       // all bones are in the first model
    bool isServer;
    int32_t time;     // 0x1C
    int32_t frameNum; // 0x20: of the last use
    uint8_t objBones[IKBONE_COUNT];  // 0x24
    uint8_t boneToIK[128];           // 0x5A: IK bone + 1
    bool haveJoints;                 // 0xDA
    IKJointVars joints[4];           // 0xDC: left arm, right arm, left leg, right leg
    float ankleHeight;               // 0x14C
    uint32_t animatedBits[2];        // 0x150
    uint32_t calcPartBits[4];        // 0x158
    IKMatrix footTargets[2];         // 0x168
    IKMatrix handTargets[2];         // 0x1E8
    IKMatrix leftHandInRight;        // 0x268
    IKMatrix *before;                // 0x2A8: the pose of the animations
    IKMatrix *current;
    IKMatrix *change;
    IKMatrix *worldCache;
    int32_t pelvisTestTime; // 0x2B8
    int32_t terrainTime;
    int32_t handTestTime;
    int32_t unknown_2C4[4];
    int32_t headPitchTime; // 0x2D4
    int32_t unknown_2D8;
    int32_t recoilGenericTime; // 0x2DC
    int32_t recoilDefinedTime;
    int32_t unknown_2E4[24];
    IKMatrix entityMatrix; // 0x344
    float rootOffset[3];   // 0x384: the root bone is taken out while the IK works
    float rootQuat[4];     // 0x390
    float footGround[2];   // 0x3A0
    float unknown_3A8;
    float entityHeight;        // 0x3AC
    float footGroundTraced[2]; // 0x3B0
    float unknown_3B8[16];
    IKMatrix rightHandTag;   // 0x3F8
    int32_t noGroundEndTime; // 0x438
    int32_t onGroundTime;
    int32_t recoilStartTime; // 0x440
    float recoilFrac;
    float recoilSpeed;
    int32_t unknown_44C[5];
    int32_t shotTime;    // 0x460
    float recoilAngle;
    int32_t teleportTime; // 0x468
    ikMovement_t movement;             // 0x46C
    ikLerpInfo_t layers[IKLAYER_COUNT]; // 0x4AC
    bool changed;                      // 0x650
    int32_t unknown_654;
    float footDelay; // 0x658
    float footYaw;
    float footOrigin[3];           // 0x660
    IKMatrix plantedFeet[2];       // 0x66C: in the world
    IKMatrix plantedFeetNext[2];   // 0x6EC
    float stepOrigin[3];           // 0x76C
    bool stepping;                 // 0x778
    float stepYaw;
    int32_t footStance; // 0x780
    uint32_t footCoverFlags;
    float coverPitch; // 0x788
    int32_t coverPitchTime;
    bool unknown_790;
    float foregripOffset[3]; // 0x794
    float foregripAngles[3]; // 0x7A0
    float fingerAngles[15][3]; // 0x7AC
    bool haveForegrip;         // 0x860
    int32_t foregripCoverMode;
    int32_t foregripTime; // 0x868
    int32_t stepFoot;
};
#ifndef _WIN64
static_assert(sizeof(IKState) == 0x870);
#endif

// What the IK wants to know of a player. In the DLL its functions read the structs of the server and of the client.
struct IKEntityInfo
{
    bool isViewer;     // the DObj of the player in front of this screen, DObjFlags 2
    bool externalView; // he is not seen with his own eyes
    bool isClientSlot; // cg.clientNum is the player
    bool hasEntity;    // the entity is in the current snapshot
    uint32_t eFlags;
    uint32_t coverFlags; // of the entity as it is drawn
    uint32_t layerCoverFlags;
    uint32_t snapCoverFlags; // of the snapshot
    uint32_t stateCoverFlags; // of the player state where there is one
    bool crouching;
    bool dead;
    bool viewPersBond; // cg_viewPersBond
    int32_t pmType;    // -1: not known
    int32_t groundEntityNum;
    const playerState_t *ps; // null for the other players of a client
    const clientInfo_t *ci;
    const WeaponDef *weapDef;
    float adsFrac;
    float viewAngles[3];
    float velocity[3];
    float origin[3];
    float yaw;
};

struct IKTraceResult
{
    float fraction;
    bool startsolid;
};

struct IKHooks
{
    bool (*getEntityInfo)(const IKState *ik, IKEntityInfo *info) = nullptr;
    int32_t (*getPlayerOfEntity)(int32_t entityNum, bool isServer) = nullptr; // for the shadow entity its player
    int32_t (*getFrameNum)() = nullptr;
    bool (*canTrace)() = nullptr;
    // A box of this half size; radius 0: a point.
    IKTraceResult (*trace)(int32_t passEntityNum, const float *start, const float *end, float radius,
        uint32_t contentMask) = nullptr;
    uint32_t (*internString)(const char *text) = nullptr;
};
extern IKHooks g_ikHooks;

struct IKDvars
{
#define IK_DVAR_BOOL(name, ...) BGDvar name;
#define IK_DVAR_INT(name, ...) BGDvar name;
#define IK_DVAR_FLOAT(name, ...) BGDvar name;
#define IK_DVAR_VEC3(name, ...) BGDvar name;
#include "ik_dvar_list.inc"
#undef IK_DVAR_BOOL
#undef IK_DVAR_INT
#undef IK_DVAR_FLOAT
#undef IK_DVAR_VEC3
};
extern IKDvars ikv;

void IKImport_InitVars(void (*registerDvar)(BGDvar *dvar));
void IK_InitSystem();
void IK_Shutdown(); // forgets all players
// beforeLocal: the bones are still relative to their parents.
void IK_UpdateEntity(DObj_s *obj, bool beforeLocal, const uint32_t *calcPartBits);
void IK_SetIKPartBits(const DObj_s *obj, uint32_t *partBits);
void IK_FreeEntity(int32_t entityNum, bool isServer); // the next one with this number starts anew
void IK_UpdateTime(int32_t time, int32_t clientNum);
void IK_RegisterTeleport(int32_t entityNum);
void IK_RegisterWeaponFire(int32_t entityNum);

} // namespace qos
