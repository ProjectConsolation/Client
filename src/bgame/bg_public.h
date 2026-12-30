#pragma once

// What the server and the client game share: the state of the player animations (bgs_t) and the functions of the
// movement, weapon and animation code. Offsets in comments are those of the 32-bit DLL.

#include "bg_playertypes.h"
#include "database/zone/load_weapon.h"
#include "qcommon/cm_surfaceflags.h"
#include "qcommon/state_structs.h"

#include <cstddef>

namespace qos
{

struct DObj_s;
struct DObjAnimMat;
struct DObjModel_s;
struct XAnim_s;
struct XAnimTree_s;
struct trace_t;

// ---- the player animation script (mp/playeranim_mp.script) ----

constexpr int32_t MAX_PLAYER_ANIMATIONS = 512;
constexpr int32_t MAX_ANIMSCRIPT_ITEMS_PER_SCRIPT = 48;
constexpr int32_t MAX_ANIMSCRIPT_ITEMS = 1024;
constexpr int32_t MAX_ANIMSCRIPT_CONDITIONS = 4;
constexpr int32_t MAX_ANIMSCRIPT_COMMANDS = 2;
constexpr int32_t ANIM_TOGGLE_BIT = 0x200; // flips to start the same animation again

// Names: 0x10556A74
enum aistateEnum_t : int32_t
{
    AISTATE_COMBAT = 0,
    MAX_AISTATES = 1,
};

// Names: 0x10556A88
enum scriptAnimMoveTypes_t : int32_t
{
    ANIM_MT_UNUSED = 0,
    ANIM_MT_IDLE = 1,
    ANIM_MT_IDLECR = 2,
    ANIM_MT_IDLEPRONE = 3,
    ANIM_MT_WALK = 4,
    ANIM_MT_WALKCR = 5,
    ANIM_MT_WALKPRONE = 6,
    ANIM_MT_RUN = 7,
    ANIM_MT_RUNCR = 8,
    ANIM_MT_TURNRIGHT = 9,
    ANIM_MT_TURNLEFT = 10,
    ANIM_MT_TURNRIGHTCR = 11,
    ANIM_MT_TURNLEFTCR = 12,
    ANIM_MT_CLIMB_ROOT = 13,
    ANIM_MT_CLIMB_IDLE = 14,
    ANIM_MT_CLIMB_UP = 15,
    ANIM_MT_CLIMB_DOWN = 16,
    ANIM_MT_CLIMB_MISC = 17,
    ANIM_MT_CLIMB_GET_ON_TOP = 18,
    ANIM_MT_CLIMB_GET_OFF_TOP = 19,
    ANIM_MT_CLIMB_GET_ON_BOTTOM = 20,
    ANIM_MT_CLIMB_GET_OFF_BOTTOM = 21,
    ANIM_MT_SPRINT = 22,
    ANIM_MT_QK_ROOT = 23,
    ANIM_MT_QK_REAR_KILL1 = 24,
    ANIM_MT_QK_REAR_KILL2 = 25,
    ANIM_MT_QK_REAR_KILL3 = 26,
    ANIM_MT_QK_FORWARD_KILL1 = 27,
    ANIM_MT_QK_FORWARD_KILL2 = 28,
    ANIM_MT_QK_FORWARD_KILL3 = 29,
    ANIM_MT_QK_REAR_BLOCK1 = 30,
    ANIM_MT_QK_REAR_BLOCK2 = 31,
    ANIM_MT_QK_REAR_BLOCK3 = 32,
    ANIM_MT_QK_FORWARD_BLOCK1 = 33,
    ANIM_MT_QK_FORWARD_BLOCK2 = 34,
    ANIM_MT_QK_FORWARD_BLOCK3 = 35,
    ANIM_MT_FLINCH_FORWARD = 36,
    ANIM_MT_FLINCH_BACKWARD = 37,
    ANIM_MT_FLINCH_LEFT = 38,
    ANIM_MT_FLINCH_RIGHT = 39,
    ANIM_MT_STUMBLE_FORWARD = 40,
    ANIM_MT_STUMBLE_BACKWARD = 41,
    ANIM_MT_STUMBLE_WALK_FORWARD = 42,
    ANIM_MT_STUMBLE_WALK_BACKWARD = 43,
    ANIM_MT_STUMBLE_CROUCH_FORWARD = 44,
    ANIM_MT_STUMBLE_CROUCH_BACKWARD = 45,
    ANIM_MT_STUMBLE_SPRINT_FORWARD = 46,
    ANIM_MT_IDLEFIRSTPERS = 47,
    ANIM_MT_IDLECRFIRSTPERS = 48,
    ANIM_MT_IDLEPRONEFIRSTPERS = 49,
    ANIM_MT_WALKFIRSTPERS = 50,
    ANIM_MT_WALKCRFIRSTPERS = 51,
    ANIM_MT_WALKPRONEFIRSTPERS = 52,
    ANIM_MT_RUNFIRSTPERS = 53,
    ANIM_MT_RUNCRFIRSTPERS = 54,
    ANIM_MT_TURNRIGHTFIRSTPERS = 55,
    ANIM_MT_TURNLEFTFIRSTPERS = 56,
    ANIM_MT_TURNRIGHTCRFIRSTPERS = 57,
    ANIM_MT_TURNLEFTCRFIRSTPERS = 58,
    NUM_ANIM_MOVETYPES = 59,
};

// Names: 0x10556C68
enum scriptAnimEventTypes_t : int32_t
{
    ANIM_ET_PAIN = 0,
    ANIM_ET_DEATH = 1,
    ANIM_ET_HOLDFIRE = 2,
    ANIM_ET_FIREWEAPON = 3,
    ANIM_ET_JUMP = 4,
    ANIM_ET_JUMPBK = 5,
    ANIM_ET_LAND = 6,
    ANIM_ET_DROPWEAPON = 7,
    ANIM_ET_RAISEWEAPON = 8,
    ANIM_ET_CLIMBMOUNT = 9,
    ANIM_ET_CLIMBDISMOUNT = 10,
    ANIM_ET_ADS_IN = 11,
    ANIM_ET_ADS_OUT = 12,
    ANIM_ET_RELOAD = 13,
    ANIM_ET_RELOAD_START = 14,
    ANIM_ET_RELOAD_END = 15,
    ANIM_ET_CROUCH_TO_PRONE = 16,
    ANIM_ET_PRONE_TO_CROUCH = 17,
    ANIM_ET_STAND_TO_CROUCH = 18,
    ANIM_ET_CROUCH_TO_STAND = 19,
    ANIM_ET_STAND_TO_PRONE = 20,
    ANIM_ET_PRONE_TO_STAND = 21,
    ANIM_ET_DOOR_BASH = 22,
    ANIM_ET_MELEEATTACK = 23,
    ANIM_ET_SHELLSHOCK = 24,
    ANIM_ET_SCRIPTEVENT = 25,
    ANIM_ET_SILENCER_ON = 26,
    ANIM_ET_SILENCER_OFF = 27,
    NUM_ANIM_EVENTTYPES = 28,
};

// Names: 0x10556D50
enum animBodyPart_t : int32_t
{
    ANIM_BP_UNUSED = 0,
    ANIM_BP_LEGS = 1,
    ANIM_BP_TORSO = 2,
    ANIM_BP_BOTH = 3,
};

// Names: 0x10556EE0. The type of each is at 0x10556F78.
enum animScriptConditionTypes_t : int32_t
{
    ANIM_COND_PLAYERANIMTYPE = 0, // bits
    ANIM_COND_WEAPONCLASS = 1,    // bits
    ANIM_COND_MOUNTED = 2,
    ANIM_COND_MOVETYPE = 3, // bits
    ANIM_COND_UNDERHAND = 4,
    ANIM_COND_CROUCHING = 5,
    ANIM_COND_FIRING = 6,
    ANIM_COND_WEAPON_POSITION = 7,
    ANIM_COND_STRAFING = 8, // animStrafing_t
    ANIM_COND_WEAPON = 9,
    ANIM_COND_PLAYER = 10,
    ANIM_COND_EVENT = 11,
    ANIM_COND_TRAVERSAL = 12, // TraversalType
    ANIM_COND_CONTEXT = 13,
    ANIM_COND_MODIFIER = 14,
    ANIM_COND_WEAPON_AMMO = 15,
    ANIM_COND_AMMO_CLIP = 16,
    ANIM_COND_WEAPON_ANIM = 17,
    NUM_ANIM_CONDITIONS = 18,
};

// Names: 0x10556E18
enum animStrafing_t : int32_t
{
    ANIM_STRAFE_NOT = 0,
    ANIM_STRAFE_RIGHT = 1,
    ANIM_STRAFE_FORE_RIGHT = 2,
    ANIM_STRAFE_FORE = 3,
    ANIM_STRAFE_FORE_LEFT = 4,
    ANIM_STRAFE_LEFT = 5,
    ANIM_STRAFE_BACK_LEFT = 6,
    ANIM_STRAFE_BACK = 7,
    ANIM_STRAFE_BACK_RIGHT = 8,
};

// animation_t::flags. Only the bits whose use was seen in the DLL.
enum animationFlags_t : uint32_t
{
    ANIMFL_NO_BLEND = 0x1, // a node of the tree without an animation of its own
    ANIMFL_LADDER = 0x2,   // CLIMB_ move types: the speed comes from the traversal
    ANIMFL_TURRET = 0x4,
    ANIMFL_FIRE = 0x8,
    ANIMFL_STRAFE_FORE = 0x10,
    ANIMFL_STRAFE_BACK = 0x20,
    ANIMFL_STRAFE_LEFT = 0x40,
    ANIMFL_STRAFE_RIGHT = 0x80,
    ANIMFL_DEATH = 0x100,
    ANIMFL_LOOPING = 0x200,
    ANIMFL_FORCED_SPEED = 0x400, // my name: moveSpeed is a rate, set to fit a duration
    ANIMFL_UNUSED = 0x800,
};

struct animation_t
{
    char name[64];
    int32_t initialLerp; // 0x40: ms, -1 for none given
    float moveSpeed;
    int32_t duration; // 0x48
    uint32_t nameHash;
    uint32_t flags; // 0x50: animationFlags_t
    uint64_t movetype; // 0x58: a bit for each scriptAnimMoveTypes_t
    int32_t noteType; // 0x60
};
static_assert(sizeof(animation_t) == 0x68);
static_assert(offsetof(animation_t, movetype) == 0x58);

struct animScriptCondition_t
{
    int32_t index; // animScriptConditionTypes_t
    int32_t value[2];
};

struct animScriptCommand_t
{
    int16_t bodyPart[2]; // animBodyPart_t
    int16_t animIndex[2]; // -1 - n: animation n of the weapon in hand
    int16_t animDuration[2];
    int32_t soundAlias; // what soundAlias() returned
};
static_assert(sizeof(animScriptCommand_t) == 0x10);

struct animScriptItem_t
{
    int32_t numConditions;
    animScriptCondition_t conditions[MAX_ANIMSCRIPT_CONDITIONS];
    int32_t numCommands; // 0x34: one of them is picked
    animScriptCommand_t commands[MAX_ANIMSCRIPT_COMMANDS];
};
static_assert(sizeof(animScriptItem_t) == 0x58);

struct animScript_t
{
    int32_t numItems;
    animScriptItem_t *items[MAX_ANIMSCRIPT_ITEMS_PER_SCRIPT];
};

struct animScriptData_t
{
    animation_t animations[MAX_PLAYER_ANIMATIONS];
    int32_t numAnimations;                                         // 0xD000
    animScript_t scriptAnims[MAX_AISTATES][NUM_ANIM_MOVETYPES];    // 0xD004
    animScript_t scriptEvents[NUM_ANIM_EVENTTYPES];                // 0xFD30
    animScriptItem_t scriptItems[MAX_ANIMSCRIPT_ITEMS];            // 0x112A0
    int32_t numScriptItems;                                        // 0x272A0
    XAnim_s *animTree;                                             // 0x272A4
    uint16_t torsoAnim; // 0x272A8: the nodes "torso", "legs" and "turning"
    uint16_t legsAnim;
    uint16_t turningAnim;
    int32_t (*soundAlias)(const char *name);                       // 0x272B0
    void (*playSoundAlias)(int32_t clientNum, int32_t soundAlias); // 0x272B4
};

// ---- clients ----

struct lerpFrame_t
{
    float yawAngle;
    int32_t yawing;
    float pitchAngle;
    int32_t pitching;
    int32_t animationNumber; // with ANIM_TOGGLE_BIT
    animation_t *animation;  // 0x14
    int32_t animationTime;   // 0x18: blend time in ms
    float oldFramePos[3];
    float animSpeedScale;        // 0x28
    int32_t oldFrameSnapshotTime; // 0x2C
};

// How far the bobbing of the view has blended into another gait. BG_BobSway_Update_Bob, jb_mp_s: 0x10213660.
// All names are mine.
struct bobSwayInfo_t
{
    float adsFrac;
    float traverseFrac;
    float sprintFrac;
    float duckFrac;
    int32_t gaitChangeTime; // 0x10
    bool wasTraversing;
    int32_t unknown_18;
    bool wasSprinting; // 0x1C
    int32_t duckChangeTime;
    bool wasDucking; // 0x24
    int32_t lastTime;
};
static_assert(sizeof(bobSwayInfo_t) == 0x2C);

// Player bones turned by code. BG_Player_DoControllers, jb_mp_s: 0x10214A90 and 0x10213DC0
struct clientControllers_t
{
    float clipRotation[4]; // a quaternion for the cylinder or drum of the weapon
    bool clipRotates;      // 0x10
    float unknown_14[6];   // always 0
};
static_assert(sizeof(clientControllers_t) == 0x2C);

struct CoverAnimData;

// What the cover code keeps of each client beside the player state. Work in progress: fields get names as the cover
// code is moved over. The size and the place of the pointer are the DLL's.
struct coverBGInfo_t
{
    int8_t moveForward; // the move relative to the cover: into the wall and along it
    int8_t moveRight;
    int8_t cmdForward; // 0x2: what the ladder and cover movement use as forwardmove
    int8_t unknown_03; // from usercmd_t::unknown_1D
    int8_t cmdRight;
    uint8_t unknown_05[3];
    uint32_t pushFlags;         // 0x8: CoverPush, where the stick is held
    int32_t posLerpStartTime;   // 0xC: Cover_InitPosLerp
    int32_t validAimYawTime;    // 0x10: my name
    int32_t unknown_14;
    float lastSurfaceNormal[3]; // 0x18: my name; the wall before a corner was turned
    float cornerNormal[3];      // 0x24: my name; the wall behind the corner
    float cornerNearestPos[3];  // 0x30: my name
    float surfaceNormal[3];     // 0x3C: the wall to dash to
    float nearestPos[3];        // 0x48
    float viewForward[3];       // 0x54: my name; where a dash was looked for last
    float lastViewForward[3];   // 0x60: my name
    float dashBlockNormal[3];   // 0x6C: my name; what stands in the way of a dash
    int32_t unknown_78;
    float dashDistSq;        // 0x7C: my name; left of a dash along the wall; sent as travAnimSpeedScale
    float linkNormal[3];     // 0x80: my name; the wall of the cover_side_link that can be reached
    float linkNearestPos[3]; // 0x8C: my name
    // An animation that is played after a short one between two stances. My names.
    int32_t nextAnim; // 0x98: 0 for none
    float nextAnimFadeTime;
    float nextAnimDuration;
    float nextAnimSpeed;
    CoverAnimData *animData; // 0xA8
    float lastWalkAnimFrac;  // 0xAC: my name
    float animFadeTimeLeft;  // 0xB0: my name
    float towardSurfaceYaw; // 0xB4: my name; when cover was entered
    uint32_t reloadFlags; // 0xB8: my name; the part of the reload that is played (coverState.layerFlags)
    uint32_t flags;       // 0xBC: 1 entered standing, 4 the animation data is new or gone, 8 the end of a dash plays
    float grenadeTimeLeft; // 0xC0: my name
    float reloadAnimFrac; // 0xC4: my name; how far the reload was when cover was entered
    int32_t fidgetInterval; // 0xC8: my name; set but never read
    int32_t fidgetVariant;
    int32_t unknown_D0;
    // Cover_ExitDead clears up to here.
    int32_t unknown_D4;
    // Of the traversal. All names are mine.
    int32_t travAnimXfer;   // 0xD8: as in travState
    int32_t climbBlendTime; // 0xDC: ms, for the animations of ladders; -1 for that of the animation
    uint32_t travCameraFile; // 0xE0: the hash of its name
    uint32_t travCamera;     // the hash of the camera in it
    int32_t travCameraId;    // 0xE8: 0 for none
    uint32_t travLinkFlags;  // 0xEC: how the player may go on from the traversal that he has just left
    int32_t travHint;        // 0xF0: TraversalHint
    float travAnimFrac;      // 0xF4: 0 to 1, how far he has fallen
    int32_t unknown_F8[5];
    // Not about cover, but they lie at the end of clientInfo_t in one row with it. My names.
    int32_t snapshotBobCycles[2]; // 0x10C: the last and the one before
    int32_t bobCycle;             // 0x114
    float speedXY;                // 0x118
};
static_assert(offsetof(coverBGInfo_t, surfaceNormal) == 0x3C);
static_assert(offsetof(coverBGInfo_t, animData) == 0xA8);
#ifndef _WIN64
static_assert(offsetof(coverBGInfo_t, climbBlendTime) == 0xDC);
static_assert(offsetof(coverBGInfo_t, travAnimFrac) == 0xF4);
static_assert(offsetof(coverBGInfo_t, snapshotBobCycles) == 0x10C);
#endif

// 0x960 bytes in the DLL.
struct clientInfo_t
{
    int32_t infoValid;
    int32_t nextValid;
    int32_t clientNum;
    char name[32]; // 0xC
    team_t team;   // 0x2C
    team_t oldteam;
    int32_t rank; // 0x34
    int32_t prestige;
    uint32_t perks;
    char clanAbbrev[8]; // 0x40
    int32_t score;      // 0x48
    int32_t location;
    int32_t health;
    char model[64];                                // 0x54
    char attachModelNames[MAX_ATTACHED_MODELS][64]; // 0x94
    char attachTagNames[MAX_ATTACHED_MODELS][64];   // 0x394
    lerpFrame_t legs;                              // 0x694
    lerpFrame_t torso;                             // 0x6C4
    int32_t forcedAnimDuration; // 0x6F4: my name; ms that a torso animation must last (reloads), 0 for none
    float lerpMoveDir;          // 0x6F8
    float lerpLean;             // 0x6FC
    bobSwayInfo_t bobSway;      // 0x700
    int32_t unknown_72C[4];
    float walkAnimSpeed; // 0x73C: my name; cleared when a sprint ends
    int32_t unknown_740;
    float playerAngles[3]; // 0x744
    float velocity[3];     // 0x750: my name; sets the speed of the leg animation
    int32_t leftHandGun;   // 0x75C
    int32_t dobjDirty;     // 0x760
    clientControllers_t control;              // 0x764
    uint64_t clientConditions[NUM_ANIM_CONDITIONS]; // 0x790
    XAnimTree_s *pXAnimTree;       // 0x820
    XAnimTree_s *pXAnimTreeShadow; // 0x824: my name; for bg_shadowEntityNum
    int32_t iDObjWeapon;           // 0x828
    int32_t stanceTransitionTime;
    int32_t turnAnimEndTime; // 0x830
    uint8_t turnAnimType;    // 0x834: ANIM_MT_TURNRIGHT, ANIM_MT_TURNLEFT or 0
    int32_t attachedVehEntNum;
    int32_t attachedVehSlotIndex;
    bool hideWeapon;     // 0x840
    coverBGInfo_t cover; // 0x844
};
#ifndef _WIN64
static_assert(sizeof(clientInfo_t) == 0x960);
#endif
static_assert(offsetof(clientInfo_t, clanAbbrev) == 0x40);
static_assert(offsetof(clientInfo_t, model) == 0x54);
static_assert(offsetof(clientInfo_t, attachModelNames) == 0x94);
static_assert(offsetof(clientInfo_t, attachTagNames) == 0x394);

// One for the server game and one for each client game. PMove and the animation code use the one that is set.
// The functions connect them to the engine; a localClientNum of -1 is the server.
struct bgs_t
{
    animScriptData_t animScriptData;
    struct
    {
        XAnim_s *anims; // 0x272B8
        uint32_t torso;
        uint32_t legs;
        uint32_t turning;
    } generic_human;
    int32_t time;               // 0x272C8
    int32_t latestSnapshotTime; // 0x272CC
    int32_t frametime;          // 0x272D0
    int32_t anim_user;          // 0x272D4: 1 in the server (0x101ACBCD), 0 in the client game (0x102C23AA)
    bool isServer;              // 0x272D8: my name

    XModel *(*getXModel)(const char *name); // 0x272DC
    void (*createDObj)(DObjModel_s *models, int32_t numModels, XAnimTree_s *tree, int32_t entNum,
        int32_t localClientNum, clientInfo_t *ci);                          // 0x272E0
    DObj_s *(*getDObj)(int32_t entNum, int32_t localClientNum);             // 0x272E4
    void (*safeDObjFree)(int32_t entNum, int32_t localClientNum);           // 0x272E8
    void *(*allocXAnim)(size_t size);                                       // 0x272EC
    void (*weaponChanged)(playerState_t *ps, int32_t oldWeapon, int32_t newWeapon); // 0x272F0: null for a client
    // The place of a bone of an entity. world: turned and moved by the entity, else relative to it.
    bool (*getTagMat)(int32_t entNum, int32_t localClientNum, uint32_t tagName, bool world,
        DObjAnimMat *mat); // 0x272F4
    bool (*isInFirstPerson)(int32_t localClientNum, int32_t clientNum);     // 0x272F8: false on the server
    void *unknown_160508;                                                   // 0x272FC: null in both
    entityState_t *(*getEntityState)(int32_t localClientNum, int32_t entNum); // 0x27300
    bool (*getEntityOriginAngles)(int32_t localClientNum, int32_t entNum, float *origin, float *angles); // 0x27304
    int32_t (*findEntityByTargetname)(int32_t localClientNum, uint32_t targetname); // 0x27308
    bool (*getTagAxis)(int32_t localClientNum, int32_t entNum, uint32_t tagName, bool world,
        float (*axisAndOrigin)[3]); // 0x2730C: four rows, the origin last
    int32_t (*getLocalClientNum)(const pmove_t *pm); // 0x27310: -1 on the server
    // 0x27314: null on the server
    int32_t (*unknown_160532)(int32_t localClientNum, uint32_t, int32_t, const void *, int32_t);
    // Script notify with paramCount script strings. Does nothing on a client.
    void (*notify)(int32_t entNum, int32_t classnum, uint32_t name, int32_t paramCount, ...); // 0x27318
    void (*playSound)(int32_t localClientNum, int32_t entNum, const float *origin, const char *alias); // 0x2731C
    void (*unknown_160544)(int32_t localClientNum, int32_t, float, float, float, float); // 0x27320: does nothing
    void (*unknown_160548)(int32_t localClientNum, int32_t, float);                      // 0x27324: does nothing
    int32_t unknown_27328[5];
    clientInfo_t clientinfo[MAX_CLIENTS]; // 0x2733C
};

// An animation that the script names. 72 bytes in the DLL. The engine writes animIndex when it builds the tree.
struct loadAnim_t
{
    uint32_t animIndex;
    uint32_t nameHash;
    char name[64];
};

// What an entry of the animation tree is.
struct BGAnimInfo
{
    bool isNode;      // has children, no animation of its own
    bool isLooped;
    float length;     // seconds
    float moveDist;   // how far one run of it goes
    const char *name; // of the animation; not used for a node
};

// The tree "multiplayer" (animtrees/multiplayer.atr) belongs to the script engine and the animation system.
struct BGAnimHooks
{
    // Asks for the animation: *animIndex is written before loadTree returns. Scr_FindAnim.
    void (*findAnim)(const char *tree, const char *name, uint32_t *animIndex, int32_t animUser) = nullptr;
    // Builds the tree with what was asked for and sets the size. Scr_LoadAnimTreeAtIndex.
    XAnim_s *(*loadTree)(const char *tree, int32_t animUser, uint32_t *animCount) = nullptr;
    void (*getAnimInfo)(const XAnim_s *anims, uint32_t animIndex, BGAnimInfo *info) = nullptr;
};
void BG_SetAnimHooks(const BGAnimHooks &hooks);
// Reads mp/playeranim_mp.script into bgs, which must be cleared but for its functions and anim_user. Needs the
// weapons' BG_LoadDefaultWeaponDef first, for the player animation types.
void BG_LoadPlayerAnims();

// The tree of src/xanim as getAnimInfo needs it.
void BG_GetXAnimInfo(const XAnim_s *anims, uint32_t animIndex, BGAnimInfo *info);

// ---- the model and animation of a player, bg_playeranim.cpp ----

// localClientNum is -1 on the server. bgs must be set for all of these.
void BG_UpdatePlayerDObj(int32_t localClientNum, DObj_s *obj, const entityState_t *s, clientInfo_t *ci,
    uint32_t attachIgnoreCollision);
bool BG_IsCrouchingAnim(int32_t animIndex);
bool BG_IsWalkingAnim(int32_t animIndex);
void BG_PlayerAnimation(int32_t localClientNum, const entityState_t *s, clientInfo_t *ci);
int32_t BG_GetPlayerModelPart(const XModel *model); // 0 body, 1 head, 2 weapon
void BG_ResetPlayerAnimation(int32_t localClientNum, int32_t entNum, clientInfo_t *ci);
bool BG_Player_DoControllersSetup(const entityState_t *s, clientInfo_t *ci, int32_t frametime);
void BG_Player_DoControllers(const clientControllers_t *control, DObj_s *obj, const uint32_t *partBits);
void BG_DoBaseOriginController(const float *origin, const float *angles, const float *viewOffset, DObj_s *obj,
    const uint32_t *oldAnimBits);
void BG_BobSway_Update(clientInfo_t *ci, const entityState_t *s, int32_t time, bool sprinting);
void BG_BobSway_Update_Sway(const clientInfo_t *ci, const float *viewAngles, int32_t frametime, float adsFrac,
    float *lastViewAngles, float *swayAngles, float *swayOffset);
void BG_BobSway_GetBob(const clientInfo_t *ci, bool persBond, float *bob);
void BG_SetClientBob(clientInfo_t *ci, int32_t from, int32_t to, float fraction, float speed);

// The state that the calling thread works on. jb_mp_s: thread storage + 0x58
extern thread_local bgs_t *bgs;

struct BGHooks
{
    // Must not return. Without it a problem ends the program.
    void (*error)(const char *text) = nullptr;
    void (*print)(int32_t channel, const char *text) = nullptr;
    void (*dprint)(int32_t channel, const char *text) = nullptr; // only with the dvar developer on
};
void BG_SetHooks(const BGHooks &hooks);

// ---- movement ----

// The world as the movement sees it. jb_mp_s: 0x10555BE0
struct PmoveHandler
{
    void (*trace)(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
        int32_t passEntityNum, uint32_t contentMask);
    void (*playerEvent)(int32_t clientNum, int32_t event); // may be null; it is for the client
};
constexpr int32_t PMOVE_HANDLER_CLIENT = 0;
constexpr int32_t PMOVE_HANDLER_SERVER = 1;
constexpr int32_t PMOVE_HANDLER_COUNT = 2;
void BG_SetPmoveHandler(int32_t handler, const PmoveHandler &functions);
const PmoveHandler &BG_GetPmoveHandler(int32_t handler);

// Runs pm->cmd in steps of at most 66 ms. bgs must be set. replay: the client runs a command again.
void Pmove(pmove_t *pm, bool replay);
int32_t PM_GetSprintLeft(const playerState_t *ps, int32_t gametime);
float PM_CmdScaleForStance(const pmove_t *pm);
void PM_UpdateViewAngles(playerState_t *ps, float msec, const usercmd_t *cmd, uint8_t handler);

// Set by a long fall, for the blur of the view. jb_mp_s: 0x11054744, 0x11054574
struct BGFallMotionBlur
{
    bool active;
    float vector[3];
};
extern BGFallMotionBlur bg_fallMotionBlur;

// ---- shell shock ----

constexpr int32_t MAX_SHELLSHOCKS = 16;
constexpr int32_t MAX_SHELLSHOCK_BUSES = 128;

struct shellshock_parms_t
{
    struct
    {
        int32_t blurredFadeTime;
        int32_t blurredEffectTime;
        int32_t flashWhiteFadeTime;
        int32_t flashShotFadeTime;
        int32_t type; // 0 blurred, 1 flashed
    } screenBlend;
    struct
    {
        int32_t fadeTime; // 0x14
        float kickRate;
        float kickRadius;
    } view;
    struct
    {
        bool affect; // 0x20
        char loop[64];
        char loopSilent[64];
        char end[64];
        char endAbort[64];
        int32_t fadeInTime; // 0x124
        int32_t fadeOutTime;
        float drylevel;
        float wetlevel;
        char roomtype[16];                     // 0x134
        float busVolume[MAX_SHELLSHOCK_BUSES]; // 0x144
        int32_t modEndDelay;                   // 0x344
        int32_t loopFadeTime;
        int32_t loopEndDelay;
    } sound;
    struct
    {
        bool affect; // 0x350
        int32_t fadeTime;
        float mouseSensitivity;
        float maxPitchSpeed;
        float maxYawSpeed;
    } lookControl;
    bool affectsMovement; // 0x364
};
static_assert(sizeof(shellshock_parms_t) == 872);
static_assert(offsetof(shellshock_parms_t, sound.busVolume) == 0x144);
static_assert(offsetof(shellshock_parms_t, lookControl) == 0x350);

shellshock_parms_t *BG_GetShellshockParms(int32_t index);
// busVolumes: the bg_shock_volume_ dvars, one for each sound bus.
void BG_SetShellShockParmsFromDvars(shellshock_parms_t *parms, const float *busVolumes, int32_t busCount);

// ---- entities ----

void BG_EvaluateTrajectory(const trajectory_t *tr, int32_t atTime, float *result);
void BG_EvaluateTrajectoryDelta(const trajectory_t *tr, int32_t atTime, float *result);
bool BG_PlayerTouchesItem(const playerState_t *ps, const entityState_t *item, int32_t atTime);
void BG_PlayerStateToEntityState(playerState_t *ps, entityState_t *s, bool snap, uint8_t handler);
void BG_AddPredictableEventToPlayerstate(int32_t event, int32_t parm, playerState_t *ps);

// ---- traversals ----

// What the player can do now if he presses jump. The names are mine.
enum TraversalHint : int32_t
{
    TRAV_HINT_NONE = 0,
    TRAV_HINT_LEDGE_DASH = 2, // past the window that he looks into
    TRAV_HINT_LADDER = 3,
    TRAV_HINT_PIPE = 4,
    TRAV_HINT_MANTLE = 5,
};
int32_t Traversal_GetHint(const playerState_t *ps); // TraversalHint
void Traversal_Hit(playerState_t *ps, int32_t localClientNum);

// The number of a script string; set by the server. My name.
extern uint32_t (*bg_hooksFindScriptString)(const char *text);

} // namespace qos
