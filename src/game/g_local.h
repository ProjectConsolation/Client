#pragma once

// The server's game: entities, players, combat and the builtins of the scripts.
// Offsets in comments are those of jb_mp_s.dll 1.1. A field named unknown_<offset> is not explained yet; where a
// comment says "my name", the use is known but the original name is not.

#include "g_import.h"
#include "g_script.h"

#include "database/zone/load_weapon.h"
#include "database/zone/load_world.h"
#include "qcommon/cm_world.h"
#include "qcommon/com_configstrings.h"
#include "qcommon/state_structs.h"
#include "xanim/dobj.h"

#include <cstddef>
#include <cstdint>

namespace qos
{

struct gentity_t;
struct gclient_t;
class NetArgs;

constexpr int32_t MAX_NORMAL_ENTITIES = MAX_GENTITIES - 2;             // 1022 is the world, 1023 is none
constexpr int32_t MAX_ENTITY_ATTACHMENTS = 19;
constexpr int32_t MAX_TRIGGER_INFOS = 256;
constexpr int32_t MAX_HUDELEM_SLOTS = 1024;
constexpr int32_t MAX_WEAPON_CUES = 32;
constexpr int32_t MAX_SPAWN_VARS = 64;
constexpr int32_t MAX_SPAWN_VAR_CHARS = 2048;
constexpr int32_t FRAMETIME_MAX_FREE_DELAY = 500;

enum svscmd_type_t : int32_t
{
    G_CMD_CAN_IGNORE = 0, // "unreliable" in docs/SCRIPT.md
    G_CMD_RELIABLE = 1,
};

// ---- config strings ----

// ---- entities ----

enum entityHandlerIndex_t : uint8_t
{
    ENT_HANDLER_NULL = 0,
    ENT_HANDLER_TRIGGER_MULTIPLE = 1,
    ENT_HANDLER_TRIGGER_HURT = 2,
    ENT_HANDLER_TRIGGER_HURT_TOUCH = 3,
    ENT_HANDLER_TRIGGER_DAMAGE = 4,
    ENT_HANDLER_SCRIPT_MOVER = 5,
    ENT_HANDLER_SCRIPT_MODEL = 6,
    ENT_HANDLER_GRENADE = 7,
    ENT_HANDLER_TIMED_OBJECT = 8,
    ENT_HANDLER_ROCKET = 9,
    ENT_HANDLER_CLIENT = 10,
    ENT_HANDLER_CLIENT_SPECTATOR = 11,
    ENT_HANDLER_CLIENT_DEAD = 12,
    ENT_HANDLER_PLAYER_CLONE = 13,
    ENT_HANDLER_TURRET_INIT = 14,
    ENT_HANDLER_TURRET = 15,
    ENT_HANDLER_DROPPED_ITEM = 16,
    ENT_HANDLER_ITEM_INIT = 17,
    ENT_HANDLER_ITEM = 18,
    ENT_HANDLER_TRIGGER_USE = 19,
    ENT_HANDLER_PRIMARY_LIGHT = 20,
    ENT_HANDLER_PLAYER_BLOCK = 21,
    ENT_HANDLER_VEHICLE = 22,
    ENT_HANDLER_HELICOPTER = 23,
    ENT_HANDLER_COUNT = 24,
};

enum svFlags_t : uint8_t
{
    SVF_NOCLIENT = 0x1,  // not sent
    SVF_BODY = 0x2,      // a player's body: hit by its model
    SVF_CAPSULE = 0x4,
    SVF_BROADCAST = 0x8, // always sent
    SVF_OBJECTIVE = 0x10,
    SVF_TRIGGER_CYLINDER = 0x20, // my names: the shape of trigger_radius and trigger_disk
    SVF_TRIGGER_DISK = 0x40,
    SVF_NOBASELINE = 0x80,
};

enum gentityFlags_t : uint32_t
{
    FL_GODMODE = 0x1,
    FL_DEMI_GODMODE = 0x2, // health stays at 1
    FL_NOTARGET = 0x4,
    FL_NO_KNOCKBACK = 0x8,
    FL_DROPPED_ITEM = 0x10,
    FL_SUPPORTS_LINKTO = 0x1000,
    FL_NO_AUTO_ANIM_UPDATE = 0x2000,
    FL_GRENADE_TOUCH_DAMAGE = 0x4000,
    FL_GLASS = 0x8000, // my name: a grenade flies through the entity
    FL_STABLE_MISSILES = 0x20000,
};

// Damage flags
enum dflags_t : int32_t
{
    DFLAG_RADIUS = 0x1,
    DFLAG_NO_ARMOR = 0x2,
    DFLAG_NO_KNOCKBACK = 0x4,
    DFLAG_PENETRATION = 0x8,
    DFLAG_NO_TEAM_PROTECTION = 0x10,
    DFLAG_NO_PROTECTION = 0x20,
    DFLAG_PASSTHRU = 0x40,
};

// The rest of the contents and masks is in cm_surfaceflags.h.
enum gameContents_t : uint32_t
{
    CONTENTS_SCRIPT_MODEL = 0x2080, // what solid() gives a script model
    CONTENTS_TRIGGER_USE = 0x200000,
    CONTENTS_CORPSE = 0x4000000,
    CONTENTS_TRIGGER_TOUCH = 0x40000000,
    MASK_SPECTATOR = 0x800811,
    MASK_SHOT_NO_CHARACTERS = 0x806831,
};

// Names: 0x10553270
enum meansOfDeath_t : int32_t
{
    MOD_UNKNOWN = 0,
    MOD_PISTOL_BULLET = 1,
    MOD_RIFLE_BULLET = 2,
    MOD_GRENADE = 3,
    MOD_GRENADE_SPLASH = 4,
    MOD_PROJECTILE = 5,
    MOD_PROJECTILE_SPLASH = 6,
    MOD_MELEE = 7,
    MOD_HEAD_SHOT = 8,
    MOD_QK_NORMAL = 9,
    MOD_QK_SPECIAL = 10,
    MOD_PROXMINE = 11,
    MOD_COLLATERAL = 12,
    MOD_CONCUSSION_GRENADE = 13,
    MOD_FLASHBANG = 14,
    MOD_CRUSH = 15,
    MOD_TELEFRAG = 16,
    MOD_FALLING = 17,
    MOD_SUICIDE = 18,
    MOD_TRIGGER_HURT = 19,
    MOD_EXPLOSIVE = 20,
    MOD_IMPACT = 21,
    MOD_FORCE_EXPLOSION = 22,
    MOD_NUM = 23,
};
extern const char *const g_modNames[MOD_NUM];

enum hitLocation_t : int32_t
{
    HITLOC_NONE = 0,
    HITLOC_HELMET = 1,
    HITLOC_HEAD = 2,
    HITLOC_NECK = 3,
    HITLOC_TORSO_UPR = 4,
    HITLOC_TORSO_LWR = 5,
    HITLOC_R_ARM_UPR = 6,
    HITLOC_L_ARM_UPR = 7,
    HITLOC_R_ARM_LWR = 8,
    HITLOC_L_ARM_LWR = 9,
    HITLOC_R_HAND = 10,
    HITLOC_L_HAND = 11,
    HITLOC_R_LEG_UPR = 12,
    HITLOC_L_LEG_UPR = 13,
    HITLOC_R_LEG_LWR = 14,
    HITLOC_L_LEG_LWR = 15,
    HITLOC_R_FOOT = 16,
    HITLOC_L_FOOT = 17,
    HITLOC_GUN = 18,
    HITLOC_NUM = 19,
};

struct entityShared_t
{
    bool linked;     // 0x11C
    uint8_t bmodel;  // 0x11D
    uint8_t svFlags; // 0x11E, svFlags_t
    int32_t clientMask[2]; // 0x120: a set bit hides it from that client
    bool inuse;            // 0x128
    int32_t broadcastTime; // 0x12C
    float mins[3];
    float maxs[3];         // 0x13C
    uint32_t contents;     // 0x148
    float absmin[3];
    float absmax[3];       // 0x158
    float currentOrigin[3]; // 0x164
    float currentAngles[3]; // 0x170
    int32_t ownerNum;       // 0x17C: ENTITYNUM_NONE for none
    int32_t eventTime;      // 0x180
};
static_assert(sizeof(entityShared_t) == 0x68);
static_assert(offsetof(entityShared_t, currentOrigin) == 0x48);

struct tagInfo_t
{
    gentity_t *parent;
    gentity_t *next; // the next child of the same parent
    scrString_t name;
    int32_t index;   // the bone, -1: the entity itself
    float axis[4][3];          // relative to the parent
    float parentInvAxis[4][3]; // of the last frame, for turning players with a mover
};

struct item_ent_t
{
    int32_t ammoCount;
    int32_t clipAmmoCount; // -1: not known
    int32_t index;         // the weapon
    int32_t fireType;      // goes into playerState_t::weaponFireType
};
static_assert(sizeof(item_ent_t) == 0x10);

struct trigger_ent_t
{
    int32_t threshold;
    int32_t accumulate;
    int32_t timestamp;
    int32_t singleUserEntIndex; // ENTITYNUM_NONE: everyone may use it
    bool requireLookAt;
};

struct mover_ent_t
{
    float decelTime;
    float aDecelTime;
    float speed;
    float aSpeed;
    float midTime;
    float aMidTime;
    float pos1[3];
    float pos2[3];
    float pos3[3];
    float apos1[3];
    float apos2[3];
    float apos3[3];
};
static_assert(sizeof(mover_ent_t) == 0x60);

struct corpse_ent_t
{
    int32_t deathAnimStartTime;
};

struct missile_ent_t
{
    float time;
    int32_t timeOfBirth;
    float travelDist;
    float surfaceNormal[3];
    team_t team;
    float curvature[3];
    gentity_t *target;
    float targetOffset[3];
    int32_t stage;
    int32_t flightMode;
};

// 0x4C bytes in the DLL, the array at 0x11A3F550.
struct turretInfo_t
{
    int32_t inuse;
    uint32_t flags;
    int32_t fireTime;
    float arcmin[2]; // 0xC: up and to the right, not above 0
    float arcmax[2]; // 0x14: down and to the left
    float dropPitch;
    int32_t stance; // 0x20
    int32_t prevStance;
    int32_t fireSndDelay;
    float userOrigin[3]; // 0x2C
    float playerSpread;  // 0x38
    int32_t unknown_3C[2];
    uint16_t fireSnd; // 0x44: of these four, configstring indexes
    uint16_t fireSndPlayer;
    uint16_t stopSnd;
    uint16_t stopSndPlayer;
};
static_assert(sizeof(turretInfo_t) == 0x4C);

struct destructible_t
{
    int32_t entnum = ENTITYNUM_NONE;
    DestructibleDef *def = nullptr;
    int16_t pieceHealth[32]{};
};
struct scrVehicle_t;

// 0x290 bytes in the DLL, the array at 0x11961F80.
struct gentity_t
{
    entityState_t s;
    entityShared_t r;           // 0x11C
    gclient_t *client;          // 0x184
    turretInfo_t *pTurretInfo;  // 0x188
    destructible_t *destructible; // 0x18C: my name
    scrVehicle_t *scr_vehicle;  // 0x190
    uint8_t physicsObject;      // 0x194
    bool takedamage;
    uint8_t active;             // 0x196: a turret: 0 free, 1 used, 2 being released
    uint8_t nopickup;
    uint8_t model;              // 0x198: CS_MODELS index
    entityHandlerIndex_t handler;
    uint8_t team;               // 0x19A: team_t of a trigger
    scrString_t classname;      // 0x19C
    scrString_t target;
    scrString_t targetname;     // 0x1A0
    uint32_t attachIgnoreCollision; // 0x1A4: a bit for each attachment
    int32_t spawnflags;         // 0x1A8
    uint32_t flags;             // gentityFlags_t
    int32_t eventTime;          // 0x1B0
    int32_t freeAfterEvent;
    int32_t unlinkAfterEvent;
    int32_t clipmask;           // 0x1BC
    int32_t processedFrame;     // 0x1C0
    gentity_t *parent;
    int32_t nextthink;          // 0x1C8
    int32_t health;
    int32_t maxHealth;          // 0x1D0
    int32_t damage;
    int32_t count;              // 0x1D8
    gentity_t *chain;
    union // 0x1E0
    {
        item_ent_t item[2]; // the weapon, and its alternate mode
        trigger_ent_t trigger;
        mover_ent_t mover;
        corpse_ent_t corpse;
        missile_ent_t missile;
    };
    tagInfo_t *tagInfo;         // 0x240: linked to an entity when set
    gentity_t *tagChildren;     // 0x244
    uint8_t attachModelNames[MAX_ENTITY_ATTACHMENTS];     // 0x248: CS_MODELS indexes, 0 ends the list
    scrString_t attachTagNames[MAX_ENTITY_ATTACHMENTS];   // 0x25C
    int32_t useCount;           // 0x284: goes up when the entity is freed
    void *physicsMover;         // 0x288: my name, the body of physicsLaunch(); -1: it could not be made
    gentity_t *nextFree;        // 0x28C
};
static_assert(offsetof(gentity_t, r) == 0x11C);

extern gentity_t g_entities[MAX_GENTITIES];

// The functions of an entity by gentity_t::handler. jb_mp_s: 0x10554600
struct entityHandler_t
{
    void (*think)(gentity_t *self);
    void (*reached)(gentity_t *self);
    void (*blocked)(gentity_t *self, gentity_t *other);
    void (*touch)(gentity_t *self, gentity_t *other, int32_t extra);
    void (*use)(gentity_t *self, gentity_t *other, gentity_t *activator);
    void (*pain)(gentity_t *self, gentity_t *attacker, int32_t damage, const float *point, int32_t mod,
        const float *dir, hitLocation_t hitLoc, int32_t weapon);
    void (*die)(gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int32_t damage, const float *point, int32_t mod,
        int32_t weapon, const float *dir, hitLocation_t hitLoc, int32_t psTimeOffset);
    void (*controller)(const gentity_t *self, uint32_t *partBits); // turns bones before the skeleton is made
    int32_t methodOfDeath;
    int32_t splashMethodOfDeath;
};
extern const entityHandler_t entityHandlers[ENT_HANDLER_COUNT];

// ---- clients ----

enum sessionState_t : int32_t
{
    SESS_STATE_PLAYING = 0,
    SESS_STATE_DEAD = 1,
    SESS_STATE_SPECTATOR = 2,
    SESS_STATE_INTERMISSION = 3,
};

enum clientConnected_t : int32_t
{
    CON_DISCONNECTED = 0,
    CON_CONNECTING = 1,
    CON_CONNECTED = 2,
};

// Offsets are from the start of gclient_t.
struct clientSession_t
{
    sessionState_t sessionState;  // 0x321C
    int32_t forceSpectatorClient; // 0x3220
    int32_t status_icon;          // 0x3224
    int32_t archiveTime;          // 0x3228: ms
    int32_t score;
    int32_t deaths;               // 0x3230
    int32_t kills;
    int32_t assists;
    uint16_t scriptPersId;        // 0x323C: the array "pers", a script object
    clientConnected_t connected;  // 0x3240
    usercmd_t cmd;
    usercmd_t oldcmd;             // 0x3270
    int32_t localClient;          // 0x329C
    int32_t predictItemPickup;    // 0x32A0
    char newnetname[32];
    int32_t maxHealth;            // 0x32C4
    int32_t enterTime;
    int32_t teamStateLocation;    // 0x32CC
    int32_t voteCount;            // 0x32D0
    int32_t teamVoteCount;
    float moveSpeedScaleMultiplier; // 0x32D8
    int32_t viewmodelIndex;
    int32_t noSpectate;             // 0x32E0: bits of the teams he may not watch; nothing reads it
    int32_t teamInfo;
    clientState_t cs;               // 0x32E8
    int32_t psOffsetTime;           // 0x3398
};
static_assert(sizeof(clientSession_t) == 0x180);
static_assert(offsetof(clientSession_t, maxHealth) == 0x32C4 - 0x321C);
static_assert(offsetof(clientSession_t, cs) == 0x32E8 - 0x321C);

// 0x34C0 bytes in the DLL, the array at 0x12AFED90.
struct gclient_t
{
    playerState_t ps; // must be the first
    clientSession_t sess;
    int32_t spectatorClient; // 0x339C: whom he watches, -1 for none
    int32_t noclip;          // 0x33A0
    int32_t ufo;
    int32_t bFrozen;
    int32_t lastCmdTime;
    uint32_t buttons;        // 0x33B0
    uint32_t oldbuttons;
    uint32_t latched_buttons;
    uint32_t buttonsSinceLastFrame;
    float oldOrigin[3];      // 0x33C0
    float fGunPitch;         // 0x33CC
    float fGunYaw;
    int32_t damage_blood;    // 0x33D4: the damage of this frame
    float damage_from[3];
    int32_t damage_fromWorld; // 0x33E4
    int32_t accurateCount;
    int32_t accuracy_shots;
    int32_t accuracy_hits;   // 0x33F0
    int32_t inactivityTime;
    int32_t inactivityWarning;
    int32_t lastVoiceTime;
    int32_t switchTeamTime;  // 0x3400
    float currentAimSpreadScale;
    gentity_t *persistantPowerup;
    int32_t portalID;
    int32_t dropWeaponTime;  // 0x3410
    int32_t sniperRifleFiredTime;
    float sniperRifleMuzzleYaw;
    int32_t PCSpecialPickedUpCount;
    gentity_t *lookAtEntity; // 0x3420
    int32_t useHoldEntity;   // 0x3424: ENTITYNUM_NONE for none
    int32_t useHoldTime;
    int32_t useButtonDone;   // 0x342C
    int32_t iLastCompassPlayerInfoEnt;
    int32_t compassPingTime; // 0x3434
    int32_t damageTime;
    float v_dmg_roll;
    float v_dmg_pitch;       // 0x3440
    float swayViewAngles[3];
    float swayOffset[3];     // 0x3450
    float swayAngles[3];
    float vLastMoveAng[3];   // 0x3468
    float fLastIdleFactor;
    float vGunOffset[3];     // 0x3478
    float vGunSpeed[3];
    int32_t weapIdleTime;    // 0x3490
    int32_t lastServerTime;
    int32_t lastSpawnTime;
    int32_t lastWeapon;      // 0x349C
    bool previouslyFiring;   // 0x34A0
    bool previouslyUsingNightVision;
    int32_t stowedShoulderWeapon; // 0x34A4: my names; weapons that show on the body (0x10182780, 0x101828B0)
    int32_t stowedHipWeapon;
    int32_t unknown_34AC;
    int32_t playerType;      // 0x34B0
    int32_t unknown_34B4[2]; // while the first is set, the pain function only runs in the frame of the second
    int32_t noActivateMsgTime; // 0x34BC: my name, noActivateMsgTime()
};
static_assert(offsetof(gclient_t, sess) == 0x321C);
static_assert(offsetof(gclient_t, spectatorClient) == 0x339C);
static_assert(offsetof(gclient_t, inactivityTime) == 0x33F4);

extern gclient_t g_clients[MAX_CLIENTS];

// ---- hud elements ----

struct game_hudelem_t
{
    hudelem_t elem;
    int32_t clientNum; // ENTITYNUM_NONE: for everyone
    int32_t team;      // 0x84: TEAM_FREE: all teams
    int32_t archived;  // 0x88
};
static_assert(sizeof(game_hudelem_t) == 0x8C);

extern game_hudelem_t g_hudelems[MAX_HUDELEM_SLOTS]; // 0x11A53040

// ---- the level ----

struct SpawnVar
{
    bool spawnVarsValid;
    int32_t numSpawnVars;
    const char *spawnVars[MAX_SPAWN_VARS][2]; // key, value
    int32_t numSpawnVarChars;
    char spawnVarChars[MAX_SPAWN_VAR_CHARS];
};

struct trigger_info_t
{
    uint16_t entnum;
    uint16_t otherEntnum;
    int32_t useCount; // an entity that was freed meanwhile has another one
    int32_t otherUseCount;
};
static_assert(sizeof(trigger_info_t) == 0xC);

struct cached_tag_mat_t
{
    int32_t time;
    int32_t entnum;
    scrString_t name;
    float tagMat[4][3];
};
static_assert(sizeof(cached_tag_mat_t) == 0x3C);

// 0x2D9C bytes in the DLL, at 0x11A34458.
struct level_locals_t
{
    gclient_t *clients;
    gentity_t *gentities;
    int32_t gentitySize;
    int32_t num_entities; // 0xC
    gentity_t *firstFreeEnt;
    gentity_t *lastFreeEnt;
    int32_t logFile; // 0x18
    int32_t initializing; // set until the first frame: things can be precached
    int32_t clientIsSpawning; // 0x20
    objective_t objectives[MAX_OBJECTIVES];
    int32_t maxclients; // 0x1E4
    int32_t framenum;
    int32_t time; // 0x1EC
    int32_t previousTime;
    int32_t frametime;
    int32_t startTime;
    int32_t teamScores[4]; // 0x1FC: by team_t
    int32_t lastTeammateHealthTime;
    int32_t bUpdateScoresForIntermission; // 0x210
    bool teamHasRadar[4];
    int32_t manualNameChange; // 0x218
    int32_t numConnectedClients;
    int32_t sortedClients[MAX_CLIENTS]; // 0x220
    char voteString[1024];
    char voteDisplayString[1024];
    int32_t voteTime; // 0xA50
    int32_t voteExecuteTime;
    int32_t voteYes;
    int32_t voteNo;
    int32_t numVotingClients;
    SpawnVar spawnVar;   // 0xA64
    int32_t savepersist; // 0x1470
    gentity_t *droppedWeaponCue[MAX_WEAPON_CUES];
    float fFogOpaqueDist;
    float fFogOpaqueDistSqrd;
    int32_t remapCount;
    int32_t currentPlayerClone; // 0x1500
    trigger_info_t pendingTriggerList[MAX_TRIGGER_INFOS];
    trigger_info_t currentTriggerList[MAX_TRIGGER_INFOS]; // 0x2104
    int32_t pendingTriggerListSize; // 0x2D04
    int32_t currentTriggerListSize;
    int32_t finished; // 0x2D0C: exitLevel or map_restart was called
    int32_t bPlayerIgnoreRadiusDamage;
    int32_t bPlayerIgnoreRadiusDamageLatched;
    int32_t registerWeapons; // 0x2D18: the config string of the weapons is to be sent
    int32_t bRegisterItems;
    int32_t currentEntityThink; // 0x2D20
    cached_tag_mat_t cachedTagMat; // 0x2D40
    int32_t scriptPrintChannel;    // 0x2D7C
    float compassMapUpperLeft[2];
    float compassMapWorldSize[2];
    float compassNorth[2]; // 0x2D90
    scrVehicle_t *vehicles;
};
extern level_locals_t level;

// ---- g_bgs.cpp ----

// The animation state of the players, and their models.
struct bgs_t;
extern bgs_t level_bgs;
void G_InitBgs(bool restart); // loads the player animations when the engine set BG_SetAnimHooks, see g_public.h
void G_ShutdownBgs();         // the animation trees of the players go
void G_SetBgsTime();
void G_ResetClientInfo(int32_t clientNum);
void G_FreeClientAnims(int32_t clientNum);
void G_UpdateClientInfoName(int32_t clientNum, const char *name, team_t team);
bool G_UpdateClientInfo(gentity_t *ent); // takes over the models. true: one is new
void G_UpdatePlayerModel(gentity_t *ent, bool modelChanged);
void G_UpdateCorpseModel(gentity_t *corpse, int32_t corpseIndex, int32_t clientNum);
void G_RunCorpseAnimate(gentity_t *corpse, int32_t corpseIndex);
const XAnim_s *G_GetCorpseAnims(int32_t corpseIndex);
void G_SetPlayerTypeHealth(gentity_t *ent); // full health of the new player type

// ---- g_main.cpp ----

extern bool g_scriptsRunning; // between Scr_InitSystem and Scr_ShutdownSystem
void G_InitGame(int32_t levelTime, uint32_t randomSeed, bool restart, bool savepersist);
void G_ShutdownGame(bool freeScripts);
void G_RunFrame(int32_t levelTime);
void G_RunThink(gentity_t *ent);
void G_RunFrameForEntity(gentity_t *ent);
void G_LogPrintf(const char *fmt, ...);
void ExitLevel();
void CalculateRanks();
void G_UpdateObjectiveToClients();
void G_InitObjectives();
void SendScoreboardMessageToAllIntermissionClients();
const char *va(const char *fmt, ...); // four buffers of 1024
void G_Error(const char *fmt, ...);   // Com_Error(ERR_DROP)
void G_Printf(const char *fmt, ...);
void G_PrintWarning(const char *fmt, ...);

// Traces against the world and the entities. contentmask: SurfaceContents.
void G_TraceCapsule(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
    int32_t passEntityNum, uint32_t contentmask);
void G_TraceEverything(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
    uint32_t contentmask);
bool G_TraceCapsuleComplete(const float *start, const float *mins, const float *maxs, const float *end,
    int32_t passEntityNum, uint32_t contentmask); // true: nothing in between
void G_LocationalTrace(trace_t *results, const float *start, const float *end, int32_t passEntityNum,
    uint32_t contentmask, const uint8_t *priorityMap);
bool G_LocationalTracePassed(const float *start, const float *end, int32_t passEntityNum0, int32_t passEntityNum1,
    uint32_t contentmask, const uint8_t *priorityMap);
bool G_SightTrace(const float *start, const float *end, int32_t passEntityNum, uint32_t contentmask);

// ---- g_link.cpp ----

void SV_LinkEntity(gentity_t *ent);
void SV_UnlinkEntity(gentity_t *ent);
void SV_SetBrushModel(gentity_t *ent, const char *name); // "*12"
bool SV_SetBrushModelBounds(gentity_t *ent);             // from s.index. false: there is no such sub model
const CMEntityClusters &G_GetEntityClusters(int32_t entnum); // for the snapshots
bool SV_EntityContact(const float *mins, const float *maxs, const gentity_t *ent);
void G_ConnectCollision(); // CM_SetEntityHooks

// ---- g_utils.cpp ----

int32_t G_FindConfigstringIndex(const char *name, int32_t start, int32_t max, bool create, const char *errormsg);
int32_t G_LocalizedStringIndex(const char *string);
int32_t G_MaterialIndex(const char *name);
int32_t G_ModelIndex(const char *name);
XModel *G_GetModel(int32_t index);
const char *G_ModelName(int32_t index);
int32_t G_TagIndex(const char *name);
int32_t G_EffectIndex(const char *name);
int32_t G_ShellShockIndex(const char *name);
int32_t G_SoundAliasIndex(const char *name);
void G_SetModel(gentity_t *ent, const char *modelName);
void G_OverrideModel(int32_t modelIndex, const char *modelName);

gentity_t *G_Spawn();
void G_InitGentity(gentity_t *ent);
void G_FreeEntity(gentity_t *ent);
gentity_t *G_SpawnPlayerClone();
void G_FreeEntities();
void G_FreeEntityRefs(gentity_t *ent);
void G_PrintEntities();
gentity_t *G_TempEntity(const float *origin, entity_event_t event);
void G_AddEvent(gentity_t *ent, entity_event_t event, int32_t eventParm);
void G_AddPredictableEvent(gentity_t *ent, entity_event_t event, int32_t eventParm);
gentity_t *G_PlaySoundAlias(gentity_t *ent, int32_t index);
void G_SetOrigin(gentity_t *ent, const float *origin);
void G_SetAngle(gentity_t *ent, const float *angles);
void G_EntToWorldOrientation(gentity_t *ent, float axis[4][3]);

DObj_s *G_GetEntDObj(const gentity_t *ent);
void G_ResetSkelCache(); // with every frame: the poses are made again
void G_VectoAngles(const float *vec, float *angles);
void G_AxisToAngles(const float axis[3][3], float *angles);
void G_DObjUpdate(gentity_t *ent);
bool G_Destructible_Damage(gentity_t *targ, int32_t damage, int32_t modelIndex, int32_t mod);
void G_DObjCalcBone(const gentity_t *ent, int32_t boneIndex);
void G_DObjCalcPose(const gentity_t *ent, uint32_t *partBits);
int32_t G_GetBoneIndex(const gentity_t *ent, scrString_t tagName); // -1: none
const DObjAnimMat *G_DObjGetLocalTagMatrix(const gentity_t *ent, scrString_t tagName);
const DObjAnimMat *G_DObjGetLocalBoneIndexMatrix(const gentity_t *ent, int32_t boneIndex);
bool G_DObjGetWorldTagMatrix(const gentity_t *ent, scrString_t tagName, float tagMat[4][3]);
bool G_DObjGetWorldTagPos(const gentity_t *ent, scrString_t tagName, float *pos);
void G_DObjGetWorldBoneIndexPos(const gentity_t *ent, int32_t boneIndex, float *pos);
void G_DObjGetWorldBoneIndexMatrix(const gentity_t *ent, int32_t boneIndex, float tagMat[4][3]);

bool G_EntAttach(gentity_t *ent, const char *modelName, scrString_t tagName, bool ignoreCollision, bool update = true);
bool G_EntDetach(gentity_t *ent, const char *modelName, scrString_t tagName, bool update = true);
void G_EntDetachAll(gentity_t *ent);
// tagName 0: to the entity itself. The place is kept, or is that of the tag with the offsets.
bool G_EntLinkTo(gentity_t *ent, gentity_t *parent, scrString_t tagName);
bool G_EntLinkToWithOffset(gentity_t *ent, gentity_t *parent, scrString_t tagName, const float *originOffset,
    const float *anglesOffset);
void G_EntUnlink(gentity_t *ent);
void G_UpdateTagInfoOfChildren(gentity_t *parent, bool hasDObj);
void G_CalcTagParentAxis(gentity_t *ent, float parentAxis[4][3]);
void G_CalcTagAxis(gentity_t *ent, bool anglesOnly);
void G_SetFixedLink(gentity_t *ent, int32_t type); // 0: all, 1: origin and yaw, 2: origin
void G_GeneralLink(gentity_t *ent);
int32_t G_rand();
float G_flrand(float minimum, float maximum);
int32_t G_irand(int32_t minimum, int32_t maximum);
float G_random();  // 0..1
float G_crandom(); // -1..1
gentity_t *G_WorldEntity();

// ---- g_spawn.cpp ----

struct SpawnFuncEntry
{
    const char *classname;
    void (*callback)(gentity_t *ent);
};

bool G_SpawnString(const char *key, const char *defaultString, const char **out);
bool G_SpawnFloat(const char *key, const char *defaultString, float *out);
bool G_SpawnInt(const char *key, const char *defaultString, int32_t *out);
void G_SpawnEntitiesFromString();
bool G_CallSpawnEntity(gentity_t *ent);
[[noreturn]] void Vehicle_SpawnError(const char *vehicleType);
void G_LoadStructs();
int32_t G_HashName(const char *name); // case does not matter
void GScr_AddFieldsForEntity();
void Scr_FreeEntity(gentity_t *ent);
gentity_t *Scr_GetEntity(uint32_t index);
gentity_t *GetEntity(scr_entref_t entref);
void Scr_AddEntity(const gentity_t *ent); // null: undefined
bool Scr_SetEntityField(int32_t entnum, int32_t offset);
void Scr_GetEntityField(int32_t entnum, int32_t offset);
int32_t Scr_ExecEntThread(gentity_t *ent, int32_t handle, uint32_t paramcount);
void Scr_Notify(gentity_t *ent, scrString_t name, uint32_t paramcount);
void Scr_GetEnt();
void Scr_GetEntArray();
void Scr_EntSearch();

// ---- g_scr_main.cpp ----

struct corpseInfo_t
{
    int32_t entnum; // -1: free
    int32_t time;
    bool falling;
    int32_t clientNum; // the client it was made from: his animation state is copied by G_UpdateCorpseModel
};

struct scr_data_t
{
    int32_t delete_;
    int32_t initstructs;
    int32_t createstruct;
    int32_t gametypeMain;
    int32_t startupgametype;
    int32_t playerconnect;
    int32_t playerdisconnect;
    int32_t playerdamage;
    int32_t playerkilled;
    int32_t playerlaststand;
    int32_t levelscript;
    corpseInfo_t playerCorpseInfo[MAX_BODY_ENTITIES];
};
extern scr_data_t g_scr_data;

void GScr_LoadScripts();
void GScr_RunCustomScripts(bool isStart);
void GScr_FreeScripts();
void Scr_LoadGameType();
void Scr_StartupGameType();
void Scr_LoadLevel();
void Scr_ConstructMessageString(int32_t firstParmIndex, int32_t lastParmIndex, const char *errorContext, char *string,
    uint32_t stringLimit);
void Scr_SetRandomSeed(uint32_t seed);
void Scr_RadiusDamageInternal(gentity_t *inflictor);
void Scr_VerifyWeaponIndex(int32_t weaponIndex, const char *weaponName);
void Scr_PlayerConnect(gentity_t *self);
void Scr_PlayerDisconnect(gentity_t *self);
void Scr_PlayerDamage(gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int32_t damage, int32_t dflags,
    int32_t meansOfDeath, int32_t weapon, const float *point, const float *dir, hitLocation_t hitLoc,
    int32_t timeOffset);
void Scr_PlayerKilled(gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int32_t damage, int32_t meansOfDeath,
    int32_t weapon, const float *dir, hitLocation_t hitLoc, int32_t psTimeOffset, int32_t deathAnimDuration);
const char *G_GetHitLocationString(hitLocation_t hitLoc);
hitLocation_t G_GetHitLocationIndexFromString(const char *name);
int32_t G_IndexForMeansOfDeath(const char *name);
team_t G_TeamFromString(const char *name); // -1 when it is neither allies nor axis
int32_t GScr_GetScriptMenuIndex(const char *name);
int32_t GScr_GetStatusIconIndex(const char *name);
int32_t GScr_GetLocSelIndex(const char *name);
int32_t GScr_GetHeadIconIndex(const char *name);
const char *CleanDvarValue(const char *text, char *buffer, size_t size);

struct ScriptFunction
{
    const char *name;
    void (*handler)();
    uint32_t address; // in jb_mp_s.dll
    bool developerOnly;
};
struct ScriptMethod
{
    const char *name;
    void (*handler)(scr_entref_t entref);
    uint32_t address;
    bool developerOnly;
};
// The names in the order of the DLL. *name becomes the pointer in the table. Null: there is no such builtin.
void (*Scr_GetFunction(const char **name, int32_t *type))();
void (*Scr_GetMethod(const char **name, int32_t *type))(scr_entref_t entref);
const ScriptMethod *Player_GetMethod(const char *name);
const ScriptMethod *ScriptEnt_GetMethod(const char *name);
const ScriptMethod *HudElem_GetMethod(const char *name);
const ScriptMethod *Helicopter_GetMethod(const char *name);
const ScriptMethod *Entity_GetMethod(const char *name);

// What is called but not written yet: raises a script error that names the builtin, and counts the call.
void Scr_MissingBuiltin(const char *name, uint32_t address);
// Of the builtins that do nothing on PC.
inline void Scr_NothingMethod(scr_entref_t)
{
}
struct MissingBuiltin
{
    const char *name;
    uint32_t address;
    int32_t calls;
};
int32_t Scr_GetMissingBuiltins(const MissingBuiltin **list);
template <size_t N>
struct BuiltinName
{
    char text[N];
    constexpr BuiltinName(const char (&name)[N])
    {
        for (size_t i = 0; i < N; ++i)
            text[i] = name[i];
    }
};
template <BuiltinName Name, uint32_t Address>
void MissingFunction()
{
    Scr_MissingBuiltin(Name.text, Address);
}
template <BuiltinName Name, uint32_t Address>
void MissingMethod(scr_entref_t)
{
    Scr_MissingBuiltin(Name.text, Address);
}

// ---- g_customcamera.cpp ----

void G_InitCustomCameras();
template <int32_t Stack> void ScrCmd_CustomCamera_Push(scr_entref_t entref); // CustomCameraStack
template <int32_t Stack> void ScrCmd_CustomCamera_Pop(scr_entref_t entref);
template <int32_t Stack> void ScrCmd_CustomCamera_Change(scr_entref_t entref);
template <int32_t Stack> void ScrCmd_CustomCamera_SetFov(scr_entref_t entref);
template <int32_t Stack> void ScrCmd_CustomCamera_SetDoF(scr_entref_t entref);
void ScrCmd_CustomCamera_Freeze(scr_entref_t entref);
void ScrCmd_CustomCamera_UnFreeze(scr_entref_t entref);
void ScrCmd_CustomCamera_CheckCollisions(scr_entref_t entref);

// ---- g_client_script_cmd.cpp, g_client_fields.cpp ----

gentity_t *GetPlayerEntity(scr_entref_t entref);
void SetClientViewAngle(gentity_t *ent, const float *angles);
void G_SetPerk(int32_t clientNum, const char *name);
void GScr_AddFieldsForClient();
bool Scr_SetClientField(gclient_t *client, int32_t index);
void Scr_GetClientField(gclient_t *client, int32_t index);

// ---- g_hudelem.cpp ----

void HudElem_DestroyAll();
void HudElem_ClientDisconnect(gentity_t *ent);
enum hudelem_update_t : int32_t
{
    HUDELEM_UPDATE_ARCHIVAL = 1,
    HUDELEM_UPDATE_CURRENT = 2,
    HUDELEM_UPDATE_ARCHIVAL_AND_CURRENT = 3,
};
void HudElem_UpdateClient(gclient_t *client, int32_t clientNum, hudelem_update_t which);
void GScr_AddFieldsForHudElems();
bool Scr_SetHudElemField(int32_t entnum, int32_t offset);
void Scr_GetHudElemField(int32_t entnum, int32_t offset);
void GScr_NewHudElem();
void GScr_NewClientHudElem();
void GScr_NewTeamHudElem();

// ---- g_client.cpp ----

const char *ClientConnect(int32_t clientNum, uint16_t scriptPersId); // null: he may come in
void ClientBegin(int32_t clientNum);
void ClientDisconnect(int32_t clientNum);
void ClientUserinfoChanged(int32_t clientNum);
void ClientSpawn(gentity_t *ent, const float *origin, const float *angles);
void ClientCleanName(const char *in, char *out, int32_t outSize);
void G_GetPlayerViewOrigin(const playerState_t *ps, float *origin);
void G_AddLeanToPosition(float *position, float viewYaw, float leanFrac, float viewRoll, float leanDist);
void G_GetPlayerViewDirection(const gentity_t *ent, float *forward, float *right, float *up);

// ---- g_active.cpp ----

void ClientThink(int32_t clientNum);
void ClientThink_real(gentity_t *ent, usercmd_t *cmd);
void G_RunClient(gentity_t *ent);
void ClientEndFrame(gentity_t *ent);
void G_TouchTriggers(gentity_t *ent);
void G_SetClientContents(gentity_t *ent);
void G_PlayerController(const gentity_t *self, uint32_t *partBits);
bool GetFollowPlayerState(int32_t clientNum, playerState_t *ps);
void G_PlayerEvent(int32_t clientNum, int32_t event);
int32_t G_GetClientArchiveTime(int32_t clientNum);
void G_SetClientArchiveTime(int32_t clientNum, int32_t time);
clientState_t *G_GetClientState(int32_t clientNum);

// ---- g_cmds.cpp ----

void ClientCommand(int32_t clientNum, const NetArgs &args);
bool Scr_IsValidGameType(const char *name);
const char *Scr_GetGameTypeNameForScript(const char *script); // null: there is none
void StopFollowing(gentity_t *ent);
bool Cmd_FollowCycle_f(gentity_t *ent, int32_t dir);
void SendScoreboard(gentity_t *ent);
void CheckVote();
enum sayMode_t : int32_t
{
    SAY_ALL = 0,
    SAY_TEAM = 1,
    SAY_TELL = 2,
};
void G_CleanString(char *text); // takes the colours and all that is not plain text out
void G_Say(gentity_t *ent, gentity_t *target, sayMode_t mode, const char *text);
void G_setfog(const char *fogstring);

// ---- g_combat.cpp ----

void G_ParseHitLocDmgTable();
float G_GetWeaponHitLocationMultiplier(hitLocation_t hitLoc, int32_t weapon);
void G_Damage(gentity_t *targ, gentity_t *inflictor, gentity_t *attacker, const float *dir, const float *point,
    int32_t damage, int32_t dflags, int32_t mod, int32_t weapon, hitLocation_t hitLoc, int32_t modelIndex,
    scrString_t partName, int32_t timeOffset); // modelIndex: 0, or the attached model that was hit + 1
void G_DamageClient(gentity_t *targ, gentity_t *inflictor, gentity_t *attacker, const float *dir, const float *point,
    int32_t damage, int32_t dflags, int32_t mod, int32_t weapon, hitLocation_t hitLoc, int32_t timeOffset);
bool G_RadiusDamage(const float *origin, gentity_t *inflictor, gentity_t *attacker, float innerDamage,
    float outerDamage, float radius, float coneAngleCos, const float *coneDirection, gentity_t *ignore, int32_t mod,
    int32_t weapon);
float CanDamage(gentity_t *targ, const float *centerVec, int32_t contentMask, const gentity_t *inflictor = nullptr,
    float coneAngleCos = -1.0f, const float *coneDirection = nullptr);
void player_die(gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int32_t damage, const float *point,
    int32_t mod, int32_t weapon,
    const float *dir, hitLocation_t hitLoc, int32_t psTimeOffset);
bool OnSameTeam(const gentity_t *a, const gentity_t *b);
int32_t G_MeansOfDeathFromScriptParam(uint32_t index);

// ---- g_weapon.cpp, g_bullet.cpp ----

struct weaponParms_t
{
    float forward[3];
    float right[3];
    float up[3];
    float muzzleTrace[3];
    float gunForward[3];
    const WeaponDef *weapDef;
    int32_t weapon;
};

extern const uint8_t bulletPriorityMap[HITLOC_NUM];
extern const uint8_t riflePriorityMap[HITLOC_NUM];

void FireWeapon(gentity_t *ent, int32_t gameTime);
void FireWeaponMelee(gentity_t *ent, int32_t gameTime);
void G_UseOffHand(gentity_t *ent);
void CalcMuzzlePoints(const gentity_t *ent, weaponParms_t *wp);
void Bullet_Fire(gentity_t *attacker, float spread, const weaponParms_t *wp, const gentity_t *weaponEnt,
    int32_t gameTime);
void G_SetupWeaponDef();
void G_RegisterWeapon(int32_t weapon);
int32_t G_GetWeaponIndexForName(const char *name);
bool G_GivePlayerWeapon(playerState_t *ps, int32_t weapon);
void G_InitializeAmmo(gentity_t *ent, int32_t weapon, bool hadWeapon); // start ammo, also of the other modes
void Weapon_AttachToBody(gentity_t *ent, int32_t weapon); // on his back or hip, when he does not hold it
void Weapon_Changed(playerState_t *ps, int32_t oldWeapon, int32_t newWeapon); // bgs_t::weaponChanged
int32_t G_GetMaxAmmo(const playerState_t *ps, int32_t weapon);
void G_SelectWeaponIndex(int32_t clientNum, int32_t weapon);

struct AntilagClientStore
{
    float realClientPositions[MAX_CLIENTS][3];
    bool clientMoved[MAX_CLIENTS];
};
void G_AntiLagRewindClientPos(int32_t gameTime, AntilagClientStore *store);
void G_AntiLag_RestoreClientPos(const AntilagClientStore *store);

// ---- g_svcmds.cpp ----

void G_ProcessIPBans();

// ---- g_missile.cpp ----

gentity_t *G_FireGrenade(gentity_t *parent, const float *start, const float *dir, int32_t weapon, bool rotate,
    int32_t time);
gentity_t *G_FireRocket(gentity_t *parent, int32_t weapon, const float *start, const float *dir,
    const float *inheritVelocity, gentity_t *target, const float *targetOffset);
void G_RunMissile(gentity_t *ent);
void G_ExplodeMissile(gentity_t *ent);
void G_TimedObjectThink(gentity_t *ent);
void Missile_InitAttractors();
void Missile_FreeAttractorRefs(gentity_t *ent);
template <bool IsAttractor, bool AtEntity> void Scr_MissileCreateAttractor();
void Scr_MissileDeleteAttractor();

// ---- g_items.cpp ----

void G_SpawnItem(gentity_t *ent, int32_t weapon);
gentity_t *Drop_Weapon(gentity_t *ent, int32_t weapon, scrString_t tag); // null: he has nothing to drop
gentity_t *Drop_Item(gentity_t *ent, int32_t weapon);
int32_t Add_Ammo(gentity_t *ent, int32_t weapon, int32_t count, bool fillClip);
void Touch_Item(gentity_t *ent, gentity_t *other, int32_t touch); // touch 0: with the use button
void Touch_Item_Auto(gentity_t *ent, gentity_t *other, int32_t touch);
void G_RunItem(gentity_t *ent);
void G_OrientItemToGround(gentity_t *ent, const float *normal);
void FinishSpawningItem(gentity_t *ent);
void DroppedItemClearOwner(gentity_t *ent);
void ClearRegisteredItems();
void RegisterItem(int32_t index);
void SaveRegisteredWeapons();
void SaveRegisteredItems();

// ---- g_trigger.cpp ----

void InitTrigger(gentity_t *ent);
void SP_trigger_multiple(gentity_t *ent);
void SP_trigger_radius(gentity_t *ent);
void SP_trigger_hurt(gentity_t *ent);
void SP_trigger_once(gentity_t *ent);
void SP_trigger_damage(gentity_t *ent);
void SP_trigger_lookat(gentity_t *ent);
void SP_trigger_use(gentity_t *ent);
void SP_trigger_use_touch(gentity_t *ent);
void SP_trigger_disk(gentity_t *ent);
void Touch_Multi(gentity_t *self, gentity_t *other, int32_t extra);
void hurt_touch(gentity_t *self, gentity_t *other, int32_t extra);
void hurt_use(gentity_t *self, gentity_t *other, gentity_t *activator);
void Use_trigger_damage(gentity_t *self, gentity_t *other, gentity_t *activator);
void Pain_trigger_damage(gentity_t *self, gentity_t *attacker, int32_t damage, const float *point, int32_t mod,
    const float *dir, hitLocation_t hitLoc, int32_t weapon);
void Die_trigger_damage(gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int32_t damage, const float *point, int32_t mod,
    int32_t weapon, const float *dir, hitLocation_t hitLoc, int32_t psTimeOffset);
void Activate_trigger_damage(gentity_t *self, gentity_t *other, int32_t damage, int32_t mod);
void G_CheckHitTriggerDamage(gentity_t *activator, const float *start, const float *end, int32_t damage, int32_t mod);
void G_GrenadeTouchTriggerDamage(gentity_t *activator, const float *start, const float *end, int32_t damage,
    int32_t mod);
void G_Trigger(gentity_t *self, gentity_t *other); // the scripts are notified in the next frame

int32_t G_GetHintIndex(const char *name);          // of HINT_..., 0: no such hint
int32_t G_GetHintStringIndex(const char *string); // -1: all slots are taken

// ---- g_mover.cpp, g_scr_mover.cpp ----

void G_RunMover(gentity_t *ent);
void G_MoverTeam(gentity_t *ent);
void SP_script_brushmodel(gentity_t *ent);
void SP_script_model(gentity_t *ent);
void SP_script_origin(gentity_t *ent);
void Reached_ScriptMover(gentity_t *ent);
void Blocked_ScriptMover(gentity_t *ent, gentity_t *other);

// ---- g_misc.cpp, g_turret.cpp ----

void SP_info_null(gentity_t *ent);
void SP_info_notnull(gentity_t *ent);
void SP_light(gentity_t *ent);
void SP_worldspawn();
void TeleportPlayer(gentity_t *player, const float *origin, const float *angles);
void G_InitTurrets();
void SP_turret(gentity_t *ent);
void G_SpawnTurret(gentity_t *ent, const char *weaponName);
void G_FreeTurret(gentity_t *ent);
void G_ClientStopUsingTurret(gentity_t *turret); // whoever has it lets go
void turret_think_init(gentity_t *ent);
void turret_think(gentity_t *ent);
void turret_think_client(gentity_t *ent);
void turret_use(gentity_t *self, gentity_t *other, gentity_t *activator);
void turret_controller(const gentity_t *self, uint32_t *partBits);
bool G_IsTurretUsable(const gentity_t *self, const gentity_t *owner);

// ---- g_player_use.cpp ----

void Player_UpdateActivate(gentity_t *ent);
void Player_UpdateCursorHints(gentity_t *ent);
void Player_UpdateLookAtEntity(gentity_t *ent);

// ---- g_player_corpse.cpp ----

int32_t G_GetFreePlayerCorpseIndex();
int32_t G_GetPlayerCorpseIndex(const gentity_t *ent);
void G_RunCorpse(gentity_t *ent);
void PlayerCorpse_Free(gentity_t *ent);
void PlayerCmd_ClonePlayer(scr_entref_t entref);

} // namespace qos
