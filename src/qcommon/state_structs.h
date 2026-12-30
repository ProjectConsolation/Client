#pragma once

// The gameplay state of Quantum of Solace: what the server simulates, sends and the client predicts.
// Offsets in comments are those of the DLL. Names come from the DLL's own net field tables, see
// docs/NET_PROTOCOL.md. A field named unknown_<offset> is not explained yet; where a comment says "my name",
// the use is known but the original name is not.
//
// Only pmove_t holds a pointer, so all other layouts are the same in the 32-bit DLL and here.

#include <cstddef>
#include <cstdint>

namespace qos
{

// SUQOS: DEVIATION - more than 12 players, as with player_limit.cpp of the Client mod. The arrays have places for 63. A
// match uses 12 of them, and then all is as in the DLL, or 63. That number decides where the corpses begin and how many
// bits a player number has on the wire. The server chooses it when it starts a map, a client by the server's info.
constexpr int32_t MAX_CLIENTS = 63;
constexpr int32_t STOCK_MAX_CLIENTS = 12;
constexpr int32_t MAX_BODY_ENTITIES = 16;
constexpr int32_t STOCK_BODY_ENTITIES = 6;
inline int32_t com_playerSlots = STOCK_MAX_CLIENTS;
inline int32_t com_corpseSlots = STOCK_BODY_ENTITIES; // entities com_playerSlots and up: the player corpses
inline void Com_SetPlayerSlots(int32_t maxClients)
{
    const bool large = maxClients > STOCK_MAX_CLIENTS;
    com_playerSlots = large ? MAX_CLIENTS : STOCK_MAX_CLIENTS;
    com_corpseSlots = large ? MAX_BODY_ENTITIES : STOCK_BODY_ENTITIES;
}
constexpr int32_t GENTITYNUM_BITS = 10;
constexpr int32_t MAX_GENTITIES = 1 << GENTITYNUM_BITS;
constexpr int32_t ENTITYNUM_NONE = MAX_GENTITIES - 1;
constexpr int32_t ENTITYNUM_WORLD = MAX_GENTITIES - 2;
constexpr int32_t MAX_WEAPONS = 256;
constexpr int32_t WEAPON_BIT_WORDS = MAX_WEAPONS / 32;
constexpr int32_t MAX_CONFIGSTRINGS = 2048;
constexpr int32_t MAX_OBJECTIVES = 16;
constexpr int32_t MAX_HUDELEMS = 31;
constexpr int32_t MAX_ATTACHED_MODELS = 12;
constexpr int32_t MAX_EVENTS = 4;
constexpr int32_t PART_BIT_WORDS = 6;

// ---- trajectories ----

// BG_EvaluateTrajectory, jb_mp_s: 0x1020FE60
enum trType_t : int32_t
{
    TR_STATIONARY = 0,
    TR_INTERPOLATE = 1,
    TR_LINEAR = 2,
    TR_LINEAR_STOP = 3,
    TR_SINE = 4,
    TR_GRAVITY = 5, // 800 units/s^2
    TR_ACCELERATE = 6,
    TR_DECELERATE = 7,
    TR_PHYSICS = 8,
    TR_RAGDOLL = 9,
    TR_RAGDOLL_GRAVITY = 10, // BG_EvaluateTrajectory refuses it
    TR_CONVEYOR = 11,
};

struct trajectory_t
{
    trType_t trType;
    int32_t trTime;
    int32_t trDuration;
    float trBase[3];
    float trDelta[3];
};
static_assert(sizeof(trajectory_t) == 0x24);

// ---- entities ----

// Names: 0x1051CE54 to 0x1051CF70. The field table of each type: 0x104C2B80.
enum entityType_t : int32_t
{
    ET_GENERAL = 0,
    ET_PLAYER = 1,
    ET_PLAYER_SHADOW = 2,
    ET_PLAYER_CORPSE = 3,
    ET_ITEM = 4,
    ET_MISSILE = 5,
    ET_INVISIBLE = 6,
    ET_SCRIPTMOVER = 7,
    ET_SOUND_BLEND = 8,
    ET_FX = 9,
    ET_LOOP_FX = 10,
    ET_PRIMARY_LIGHT = 11,
    ET_MG42 = 12,
    ET_HELICOPTER = 13,
    ET_PLANE = 14,
    ET_VEHICLE = 15,
    ET_VEHICLE_COLLMAP = 16,
    ET_VEHICLE_CORPSE = 17,
    ET_DOOR = 18,
    ET_ZONE_EMITTER = 19,
    ET_TRIGGER = 20,
    ET_EVENTS = 21, // a temporary entity: ET_EVENTS + entity_event_t
};

// Name table: 0x10556758
enum entity_event_t : int32_t
{
    EV_NONE = 0,
    EV_FOLIAGE_SOUND = 1,
    EV_STOP_WEAPON_SOUND = 2,
    EV_SOUND_ALIAS = 3,
    EV_SOUND_ALIAS_AS_MASTER = 4,
    EV_STANCE_FORCE_STAND = 5,
    EV_STANCE_FORCE_CROUCH = 6,
    EV_STANCE_FORCE_PRONE = 7,
    EV_ITEM_PICKUP = 8,
    EV_AMMO_PICKUP = 9,
    EV_NOAMMO = 10,
    EV_NOAMMO_GRENADE = 11,
    EV_EMPTYCLIP = 12,
    EV_EMPTY_OFFHAND = 13,
    EV_RESET_ADS = 14,
    EV_RELOAD = 15,
    EV_RELOAD_FROM_EMPTY = 16,
    EV_RELOAD_START = 17,
    EV_RELOAD_END = 18,
    EV_RELOAD_START_NOTIFY = 19,
    EV_RELOAD_ADDAMMO = 20,
    EV_RAISE_WEAPON = 21,
    EV_FIRST_RAISE_WEAPON = 22,
    EV_PUTAWAY_WEAPON = 23,
    EV_WEAPON_ALT = 24,
    EV_WEAPON_SILENCER_ON = 25,
    EV_WEAPON_SILENCER_OFF = 26,
    EV_PULLBACK_WEAPON = 27,
    EV_FIRE_WEAPON = 28,
    EV_FIRE_WEAPON_LASTSHOT = 29,
    EV_RECHAMBER_WEAPON = 30,
    EV_EJECT_BRASS = 31,
    EV_DOOR_BASH = 32,
    EV_MELEE_SWIPE = 33,
    EV_FIRE_MELEE = 34,
    EV_PREP_OFFHAND = 35,
    EV_USE_OFFHAND = 36,
    EV_SWITCH_OFFHAND = 37,
    EV_MELEE_HIT = 38,
    EV_MELEE_MISS = 39,
    EV_MELEE_BLOOD = 40,
    EV_FIRE_WEAPON_MG42 = 41,
    EV_FIRE_QUADBARREL_1 = 42,
    EV_FIRE_QUADBARREL_2 = 43,
    EV_BULLET_HIT = 44,
    EV_BULLET_HIT_CLIENT_SMALL = 45,
    EV_BULLET_HIT_CLIENT_LARGE = 46,
    EV_BULLET_HIT_CORPSE = 47,
    EV_DESTRUCTIBLE_HIT = 48,
    EV_GRENADE_BOUNCE = 49,
    EV_GRENADE_EXPLODE = 50,
    EV_ROCKET_EXPLODE = 51,
    EV_ROCKET_EXPLODE_NOMARKS = 52,
    EV_FLASHBANG_EXPLODE = 53,
    EV_CUSTOM_EXPLODE = 54,
    EV_CUSTOM_EXPLODE_NOMARKS = 55,
    EV_CHANGE_TO_DUD = 56,
    EV_DUD_EXPLODE = 57,
    EV_DUD_IMPACT = 58,
    EV_BULLET = 59,
    EV_PLAY_FX = 60,
    EV_PLAY_FX_ON_TAG = 61,
    EV_ATTACH_LIGHT_TO_TAG = 62,
    EV_DETACH_LIGHT = 63,
    EV_PHYS_EXPLOSION_SPHERE = 64,
    EV_PHYS_EXPLOSION_CYLINDER = 65,
    EV_PHYS_EXPLOSION_JOLT = 66,
    EV_PHYS_JITTER = 67,
    EV_EARTHQUAKE = 68,
    EV_GRENADE_SUICIDE = 69,
    EV_GRENADE_BLINK_WHILE_HOLDING = 70,
    EV_DETONATE = 71,
    EV_NIGHTVISION_WEAR = 72,
    EV_NIGHTVISION_REMOVE = 73,
    EV_OBITUARY = 74,
    EV_FOOTSTEP_SPRINT = 75,
    EV_FOOTSTEP_RUN = 76,
    EV_FOOTSTEP_WALK = 77,
    EV_FOOTSTEP_PRONE = 78,
    EV_FOOTSTEP_LADDER = 79,
    EV_JUMP = 80,
    EV_LANDING_DEFAULT = 81,
    EV_LANDING_BARK = 82,
    EV_LANDING_BRICK = 83,
    EV_LANDING_CARPET = 84,
    EV_LANDING_CLOTH = 85,
    EV_LANDING_CONCRETE = 86,
    EV_LANDING_DIRT = 87,
    EV_LANDING_FLESH = 88,
    EV_LANDING_FOLIAGE = 89,
    EV_LANDING_GLASS = 90,
    EV_LANDING_GRASS = 91,
    EV_LANDING_GRAVEL = 92,
    EV_LANDING_ICE = 93,
    EV_LANDING_METAL = 94,
    EV_LANDING_MUD = 95,
    EV_LANDING_PAPER = 96,
    EV_LANDING_PLASTER = 97,
    EV_LANDING_ROCK = 98,
    EV_LANDING_SAND = 99,
    EV_LANDING_SNOW = 100,
    EV_LANDING_WATER = 101,
    EV_LANDING_WOOD = 102,
    EV_LANDING_ASPHALT = 103,
    EV_LANDING_CERAMIC = 104,
    EV_LANDING_PLASTIC = 105,
    EV_LANDING_RUBBER = 106,
    EV_LANDING_CUSHION = 107,
    EV_LANDING_FRUIT = 108,
    EV_LANDING_PAINTEDMETAL = 109,
    EV_LANDING_METALGRATE = 110,
    EV_LANDING_PAIN_DEFAULT = 111,
    EV_LANDING_PAIN_BARK = 112,
    EV_LANDING_PAIN_BRICK = 113,
    EV_LANDING_PAIN_CARPET = 114,
    EV_LANDING_PAIN_CLOTH = 115,
    EV_LANDING_PAIN_CONCRETE = 116,
    EV_LANDING_PAIN_DIRT = 117,
    EV_LANDING_PAIN_FLESH = 118,
    EV_LANDING_PAIN_FOLIAGE = 119,
    EV_LANDING_PAIN_GLASS = 120,
    EV_LANDING_PAIN_GRASS = 121,
    EV_LANDING_PAIN_GRAVEL = 122,
    EV_LANDING_PAIN_ICE = 123,
    EV_LANDING_PAIN_METAL = 124,
    EV_LANDING_PAIN_MUD = 125,
    EV_LANDING_PAIN_PAPER = 126,
    EV_LANDING_PAIN_PLASTER = 127,
    EV_LANDING_PAIN_ROCK = 128,
    EV_LANDING_PAIN_SAND = 129,
    EV_LANDING_PAIN_SNOW = 130,
    EV_LANDING_PAIN_WATER = 131,
    EV_LANDING_PAIN_WOOD = 132,
    EV_LANDING_PAIN_ASPHALT = 133,
    EV_LANDING_PAIN_CERAMIC = 134,
    EV_LANDING_PAIN_PLASTIC = 135,
    EV_LANDING_PAIN_RUBBER = 136,
    EV_LANDING_PAIN_CUSHION = 137,
    EV_LANDING_PAIN_FRUIT = 138,
    EV_LANDING_PAIN_PAINTEDMETAL = 139,
    EV_LANDING_PAIN_METALGRATE = 140,
    EV_MATERIAL_TIME = 141,
    EV_MAX_EVENTS = 142,
};

// playerState_t::eFlags and entityState_t::lerp.eFlags. Only the bits whose use was seen in the DLL.
enum entityFlags_t : uint32_t
{
    EF_TELEPORT_BIT = 0x2, // flips when the origin jumps
    EF_CROUCHING = 0x4,
    EF_RELOADING = 0x8, // entity only, from weaponstate
    EF_FIRING = 0x40,
    EF_TURRET_ACTIVE = 0x200, // viewlocked_entNum is the turret
    EF_TRAVERSING = 0x8000,
    EF_DEAD = 0x20000,       // entity only, from pm_type
    EF_AIM_DOWN_SIGHT = 0x40000, // entity only, from PMF_SIGHT_AIMING
    EF_VOTED = 0x100000,
    EF_IN_MENU = 0x200000, // from BUTTON_IN_MENU
    EF_PRONE = 0x4000000,
    EF_SPRINTING = 0x20000000, // entity only, from PMF_SPRINTING
    EF_SCRIPTED_ANIM = 0x40000000,
};

struct LerpEntityStateAnonymous
{
    int32_t data[11];
};

// BG_PlayerStateToEntityState, jb_mp_s: 0x1020EA80 and 0x1020E210
struct LerpEntityStatePlayer
{
    float leanf;         // 0x54: fWeaponPosFrac, in spite of its name
    int32_t movementDir; // 0x58
    uint32_t coverStateFlags;
    uint32_t layerCoverStateFlags;
    float modelYaw;
    float walkAnimFrac;
    int32_t weaponTime;
    int32_t launchTime;
    uint8_t clipAngleStart; // 0x74: these three are written by the server, but no field table sends them
    uint8_t clipAngleEnd;
    uint16_t clipRotateTime;
    int32_t clipRotateStart; // 0x78
    int32_t unknown_28;      // 0x7C: not sent
};

// The 16-bit fields are sent as fields of 16 bits, but compared and written as dwords. See NET_PROTOCOL.md.
struct LerpEntityStateVehicle
{
    int16_t bodyPitch;
    int16_t bodyRoll;
    int16_t steerYaw;
    int16_t wheelRot;
    int32_t materialTime;
    int16_t gunPitch;
    int16_t gunYaw;
    int32_t unknown_10[2]; // 0x64: not sent
    int32_t team;          // 0x6C
};

struct LerpEntityStateMissile
{
    int32_t launchTime;
    int32_t fuseTime;
    int32_t blinkStart;
    int32_t blinkRate;
    int32_t pinTime;
};

struct LerpEntityStateSoundBlend
{
    float lerp;
};

struct LerpEntityStateLoopFx
{
    float cullDist;
    int32_t period;
};

// ET_EVENTS + EV_EARTHQUAKE. GScr_Earthquake, jb_mp_s: 0x101A2FA0
struct LerpEntityStateEarthquake
{
    float scale;
    float radius;
    int32_t duration;
    float unknown_0C; // scale, times the fifth script argument if there is one
};

// ET_EVENTS + EV_PHYS_JITTER, and without the displacements EV_PHYS_EXPLOSION_JOLT.
// jb_mp_s: 0x101A3B70, 0x101A3D20
struct LerpEntityStatePhysicsJitter
{
    float innerRadius;
    float outerRadius;
    float minDisplacement;
    float maxDisplacement;
};

union LerpEntityStateTypeUnion
{
    LerpEntityStateAnonymous anonymous;
    LerpEntityStatePlayer player;
    LerpEntityStateVehicle vehicle;
    LerpEntityStateMissile missile;
    LerpEntityStateSoundBlend soundBlend;
    LerpEntityStateLoopFx loopFx;
    LerpEntityStateEarthquake earthquake;
    LerpEntityStatePhysicsJitter physicsJitter;
};
static_assert(sizeof(LerpEntityStateTypeUnion) == 0x2C);
static_assert(offsetof(LerpEntityStatePlayer, clipRotateStart) == 0x24);
static_assert(offsetof(LerpEntityStateVehicle, team) == 0x18);

struct LerpEntityState
{
    uint32_t eFlags;
    trajectory_t pos;
    trajectory_t apos;
    LerpEntityStateTypeUnion u;
    int32_t useCount;
};
static_assert(sizeof(LerpEntityState) == 0x7C);

struct LoopSound
{
    uint16_t soundAlias; // a configstring index
    uint16_t fadeTime;   // only the low 8 bits are sent
};

// 0x1020E210 for a player
struct entityStatePlayerParts
{
    uint16_t legsAnim;
    uint16_t torsoAnim;
    uint16_t weapFlags; // low half of playerState_t::weapFlags
    uint16_t offHandIndex;
    float fTorsoPitch;
    float fWaistPitch;
};

union entityState_un1
{
    int32_t eventParm2;
    int32_t helicopterStage;
};

union entityState_un2
{
    int32_t anonymous;
};

union entityState_un3
{
    struct
    {
        int32_t data[4];
    } anonymous;
    entityStatePlayerParts player;
};
static_assert(sizeof(entityState_un3) == 0x10);

struct entityState_t
{
    int32_t number;
    int32_t eType; // entityType_t or ET_EVENTS + entity_event_t
    LerpEntityState lerp;
    int32_t time2; // 0x84
    int32_t otherEntityNum;
    int32_t attackerEntityNum;
    int32_t groundEntityNum;
    LoopSound loopSound;
    int32_t surfType; // a player: the low byte of bobCycle
    int32_t index;    // model, brush model, item, effect, ... by type
    int32_t clientNum;
    int32_t iHeadIcon;
    int32_t iHeadIconTeam;
    int32_t solid;
    int32_t eventParm;
    int32_t eventSequence;
    int32_t events[MAX_EVENTS];
    int32_t eventParms[MAX_EVENTS];
    int32_t weapon;
    entityState_un3 un3;
    float travAnimSpeedScale;
    int32_t travAnimXfer;
    entityState_un1 un1;
    entityState_un2 un2;
    uint32_t partBits[PART_BIT_WORDS];
    uint32_t target;     // a script string; 16 bits are sent
    uint32_t targetName; // a script string; 16 bits are sent
};
static_assert(sizeof(entityState_t) == 0x11C);
static_assert(offsetof(entityState_t, lerp.pos) == 0xC);
static_assert(offsetof(entityState_t, lerp.apos) == 0x30);
static_assert(offsetof(entityState_t, lerp.u) == 0x54);
static_assert(offsetof(entityState_t, lerp.useCount) == 0x80);
static_assert(offsetof(entityState_t, events) == 0xB8);
static_assert(offsetof(entityState_t, un3) == 0xDC);
static_assert(offsetof(entityState_t, partBits) == 0xFC);

// What the server keeps of an entity to build old snapshots from (kill cam).
struct archivedEntity_t
{
    entityState_t s;
    int32_t svFlags;
    int32_t clientMask[2];
    float absmin[3];
    float absmax[3];
};
static_assert(sizeof(archivedEntity_t) == 0x140);
static_assert(offsetof(archivedEntity_t, absmin) == 0x128);

// ---- clients ----

enum team_t : int32_t
{
    TEAM_FREE = 0,
    TEAM_AXIS = 1,
    TEAM_ALLIES = 2,
    TEAM_SPECTATOR = 3,
};

struct clientState_t
{
    int32_t clientIndex;
    team_t team;
    int32_t modelindex;
    int32_t attachModelIndex[MAX_ATTACHED_MODELS];
    int32_t attachTagIndex[MAX_ATTACHED_MODELS];
    char name[32];
    float maxSprintTimeMultiplier;
    int32_t rankIcon;
    uint32_t perks;
    uint32_t voiceConnectivityBits;
    char clanAbbrev[8];
    int32_t attachedVehEntNum;
    int32_t attachedVehSlotIndex;
    uint32_t voicePipeBits;
};
static_assert(sizeof(clientState_t) == 0xB0);
static_assert(offsetof(clientState_t, name) == 0x6C);
static_assert(offsetof(clientState_t, voicePipeBits) == 0xAC);

// ---- user commands ----

// CL_CmdButtons (0x102FBD80), CL_KeyMove (0x102FF970) and the key commands of CL_InitInput (0x102FD790).
// 31 bits are sent; a set bit 31 is refused.
enum usercmdButtons_t : uint32_t
{
    BUTTON_ATTACK = 0x1,
    BUTTON_SPRINT = 0x2,
    BUTTON_MELEE = 0x4,
    BUTTON_USE = 0x8, // +activate, +use
    BUTTON_RELOAD = 0x10,
    BUTTON_USE_RELOAD = 0x20,
    BUTTON_WALK = 0x40,
    BUTTON_PRONE = 0x100,
    BUTTON_CROUCH = 0x200,
    BUTTON_JUMP = 0x400, // +moveup, +gostand
    BUTTON_ADS = 0x800,
    BUTTON_TEMP_STANCE = 0x1000, // the stance key is held, not toggled
    BUTTON_FRAG = 0x4000,
    BUTTON_SMOKE = 0x8000,
    BUTTON_LOC_CONFIRM = 0x10000,
    BUTTON_LOC_CANCEL = 0x20000,
    BUTTON_NIGHTVISION = 0x40000,
    BUTTON_COVER = 0x80000,           // +cover, +cover2, +cover3
    BUTTON_COVER_DASH = 0x100000,     // my name: set by +cover2, +cover3 and +gostand
    BUTTON_COVER_CORNER = 0x200000,   // my name: set by +breath_corner, +cover2 and +gostand
    BUTTON_COVER_EXIT = 0x400000,     // my name: set by +cover, +cover3, +dash and +melee_qk_coverexit
    BUTTON_COVER_EXIT_ALT = 0x800000, // read by the cover code, never set by the client
    BUTTON_MELEE_QK = 0x8000000,      // +melee_qk, +altscope
    BUTTON_IN_MENU = 0x20000000,      // the client has a key catcher
    BUTTON_SCORES = 0x40000000,
};

struct usercmd_t
{
    int32_t serverTime;
    uint32_t buttons;
    int16_t weapon;       // 0x8: 8 bits are sent
    uint8_t phoneMode;    // 0xA: not sent
    uint8_t unknown_0B;
    int16_t offHandIndex; // 0xC: 8 bits are sent
    uint8_t unknown_0E[2];
    int32_t angles[3];    // 0x10: 0 to 65535 is a full turn
    int8_t forwardmove;   // 0x1C: arrives as -127, 0 or 127
    int8_t unknown_1D;    // read by the cover animation as a move axis, never set or sent
    int8_t rightmove;     // 0x1E: like forwardmove
    uint8_t playerType;   // 0x1F
    int32_t unknown_20;
    float meleeChargeYaw;    // 0x24: sent only with BUTTON_MELEE
    uint8_t meleeChargeDist; // 0x28: sent only with BUTTON_MELEE
    uint8_t unknown_29[3];
};
static_assert(sizeof(usercmd_t) == 0x2C);
static_assert(offsetof(usercmd_t, angles) == 0x10);
static_assert(offsetof(usercmd_t, playerType) == 0x1F);
static_assert(offsetof(usercmd_t, meleeChargeDist) == 0x28);

// ---- hud elements and objectives ----

// The HECmd_ script functions, 0x1015B7A0 to 0x1015C9A0
enum he_type_t : int32_t
{
    HE_TYPE_FREE = 0, // ends the list that is sent
    HE_TYPE_TEXT = 1,
    HE_TYPE_VALUE = 2,
    HE_TYPE_PLAYERNAME = 3,
    HE_TYPE_MAPNAME = 4,
    HE_TYPE_GAMETYPE = 5,
    HE_TYPE_MATERIAL = 6,
    HE_TYPE_TIMER_DOWN = 7,
    HE_TYPE_TIMER_UP = 8,
    HE_TYPE_TENTHS_TIMER_DOWN = 9,
    HE_TYPE_TENTHS_TIMER_UP = 10,
    HE_TYPE_CLOCK_DOWN = 11,
    HE_TYPE_CLOCK_UP = 12,
    HE_TYPE_WAYPOINT = 13,
};

struct hudelem_channels_t
{
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
};

union hudelem_color_t
{
    hudelem_channels_t channels;
    int32_t rgba;
};
static_assert(sizeof(hudelem_color_t) == 4);

struct hudelem_t
{
    he_type_t type;
    float x;
    float y;
    float z;
    float fontScale;
    int32_t font;
    int32_t alignOrg;
    int32_t alignScreen;
    hudelem_color_t color; // 0x20
    hudelem_color_t fromColor;
    int32_t fadeStartTime;
    int32_t fadeTime;
    int32_t label; // 0x30
    int32_t width;
    int32_t height;
    int32_t materialIndex;
    int32_t fromWidth; // 0x40
    int32_t fromHeight;
    int32_t scaleStartTime;
    int32_t scaleTime;
    float fromX; // 0x50
    float fromY;
    int32_t fromAlignOrg;
    int32_t fromAlignScreen;
    int32_t moveStartTime; // 0x60
    int32_t moveTime;
    int32_t time;
    int32_t duration;
    float value; // 0x70
    int32_t text;
    float sort;
    int32_t flags;
};
static_assert(sizeof(hudelem_t) == 0x80);
static_assert(offsetof(hudelem_t, flags) == 0x7C);

// Scr_Objective_State, jb_mp_s: 0x101A0AB0
enum objectiveState_t : int32_t
{
    OBJST_EMPTY = 0,
    OBJST_ACTIVE = 1,
    OBJST_INVISIBLE = 2,
    OBJST_CURRENT = 4,
};

struct objective_t
{
    objectiveState_t state;
    float origin[3];
    int32_t entNum;
    int32_t teamNum;
    int32_t icon;
};
static_assert(sizeof(objective_t) == 0x1C);

// ---- the player ----

// PmoveSingle, jb_mp_s: 0x101E54C0
enum pmtype_t : int32_t
{
    PM_NORMAL = 0,
    PM_NORMAL_LINKED = 1,
    PM_NOCLIP = 2,
    PM_UFO = 3,
    PM_SPECTATOR = 4,
    PM_INTERMISSION = 5,
    PM_LASTSTAND = 6,
    PM_UNKNOWN_7 = 7,   // no movement at all
    PM_UNKNOWN_10 = 10, // only the off-hand and weapon part runs; nothing that sets it was found
    PM_DEAD = 11,       // this and above count as dead
    PM_DEAD_LINKED = 12,
};

enum pmFlags_t : uint32_t
{
    PMF_PRONE = 0x1,
    PMF_DUCKED = 0x2,
    PMF_TRAVERSING = 0x8, // travState is in use
    PMF_SIGHT_AIMING = 0x10,
    PMF_BACKWARDS_RUN = 0x20,
    PMF_WALKING = 0x40,
    PMF_TIME_HARDLANDING = 0x80,
    PMF_TIME_KNOCKBACK = 0x100,
    PMF_PRONEMOVE_OVERRIDDEN = 0x200,
    PMF_RESPAWNED = 0x400,
    PMF_FROZEN = 0x800,
    PMF_NO_PRONE = 0x1000,
    PMF_TRAVERSE_ENDED = 0x2000, // my name
    PMF_JUMPING = 0x4000,
    PMF_SPRINTING = 0x8000,
    PMF_SHELLSHOCKED = 0x10000,
    PMF_MELEE_CHARGE = 0x20000,
    PMF_UNKNOWN_40000 = 0x40000, // stops all movement; probably the victim of a quick kill
    PMF_MOVING_BODY = 0x80000,   // moveBodyState is in use
    PMF_CUSTOM_ANIM = 0x100000,  // customAnimState is in use
    PMF_MELEE_QK = 0x800000,     // set when a quick kill starts
    PMF_VEHICLE_ATTACHED = 0x1000000,
};

enum weapFlags_t : uint32_t
{
    PWF_USING_OFFHAND = 0x2,
    PWF_DISABLE_ADS = 0x20,     // my name: the script command allowAds
    PWF_NIGHTVISION_ON = 0x40,  // my name
    PWF_DISABLE_WEAPONS = 0x80, // the script command disableWeapons
    PWF_BURST_REPRESSED = 0x100, // my name: attack was pressed again during a burst
    PWF_DOOR_BASH = 0x1000,      // my name: the melee is a door bash
};

// otherFlags: an entity of type ET_PLAYER is made only when one of POF_PLAYER is set, else ET_INVISIBLE.
enum otherFlags_t : uint32_t
{
    POF_PLAYER = 0x6,
};

// PM_Weapon, jb_mp_s: 0x10220590
enum weaponstate_t : int32_t
{
    WEAPON_READY = 0,
    WEAPON_RAISING = 1,
    WEAPON_RAISING_ALTSWITCH = 2,
    WEAPON_DROPPING = 3,
    WEAPON_DROPPING_QUICK = 4,
    WEAPON_FIRING = 5,
    WEAPON_RECHAMBERING = 6,
    WEAPON_RELOADING = 7,
    WEAPON_RELOADING_INTERUPT = 8,
    WEAPON_RELOAD_START = 9,
    WEAPON_RELOAD_START_INTERUPT = 10,
    WEAPON_RELOAD_END = 11,
    WEAPON_MELEE_WINDUP = 12,
    WEAPON_MELEE_INIT = 13,
    WEAPON_MELEE_FIRE = 14,
    WEAPON_MELEE_SECOND_INIT = 15, // my name: the second swing, straight after MELEE_FIRE (0x1021DC10)
    WEAPON_MELEE_SECOND_FIRE = 16, // my name
    WEAPON_MELEE_END = 17,
    WEAPON_OFFHAND_INIT = 18,
    WEAPON_OFFHAND_PREPARE = 19,
    WEAPON_OFFHAND_HOLD = 20,
    WEAPON_OFFHAND_START = 21,
    WEAPON_OFFHAND = 22,
    WEAPON_OFFHAND_END = 23,
    WEAPON_DETONATING = 24,
    WEAPON_SPRINT_RAISE = 25,
    WEAPON_SPRINT_LOOP = 26,
    WEAPON_SPRINT_DROP = 27,
    WEAPON_NIGHTVISION_WEAR = 28,
    WEAPON_NIGHTVISION_REMOVE = 29,
    WEAPON_RAISING_SILENCER_ON = 30,  // my name: raising the silenced version of the last weapon
    WEAPON_RAISING_SILENCER_OFF = 31, // my name
    WEAPONSTATES_NUM = 32,
};

// Bits 0x3FF of playerState_t::weapAnim name an animation; 0x200 flips to restart it.
constexpr int32_t WEAP_ANIM_TOGGLE_BIT = 0x200;

// BG_GetPhoneModeForName, jb_mp_s: 0x1021BC00
enum phoneMode_t : int32_t
{
    PHONE_MODE_MINIMAP = 0,
    PHONE_MODE_CAMERA = 1,
    PHONE_MODE_BOOMMIC = 2,
    PHONE_MODE_FLASHDRIVE = 3,
    PHONE_MODE_OBJECTIVES = 4,
    PHONE_MODE_VIDEOCALL = 5,
    PHONE_MODE_MECHLOCKPICK = 6,
    PHONE_MODE_ELECLOCKPICK = 7,
    PHONE_MODE_TASER = 8,
    PHONE_MODE_FULLMAP = 9,
};

enum playerStat_t : int32_t
{
    STAT_HEALTH = 0,
    STAT_DEAD_YAW = 1, // 999: not set
    STAT_UNKNOWN_2 = 2,
    STAT_MAX_HEALTH = 3,
    STAT_IDENT_CLIENT_NUM = 4, // the client under the crosshair, -1 for none; 4 bits are sent
    STAT_SPAWN_COUNT = 5,
    MAX_STATS = 6,
};

struct SprintState
{
    int32_t sprintButtonUpRequired;
    int32_t sprintDelay;
    int32_t lastSprintStart;
    int32_t lastSprintEnd;
    int32_t lastSprintEmpty;
    int32_t sprintStartMaxLength;
};

// Name table: 0x10556324
enum TraversalType : int32_t
{
    TRAV_INVALID = 0,
    TRAV_BEAM = 1,
    TRAV_LADDER = 2,
    TRAV_LEDGE = 3,
    TRAV_MANTLE_40 = 4,
    TRAV_MANTLE_44 = 5,
    TRAV_MANTLE_56 = 6,
    TRAV_PIPE = 7,
    TRAV_TRANSITION = 8,
    TRAV_WALLHUG = 9,
};

// The data of the player's traversal: ladder, mantle, pipe, ledge, beam.
struct TraversalState
{
    TraversalType type; // 0xF74
    int32_t anim;
    int32_t animModifier;
    float animTimer;
    float animSpeedMult;
    float animSpeedScale;
    float unknown_18; // 0xF8C: a yaw added to 'yaw' + 180 to get the way the player faces; not sent
    int32_t animXfer; // 0xF90
    uint32_t flags;
    int32_t entityId;
    int32_t surfType;
    float vPos[3]; // 0xFA0
    float yaw;
    int32_t timeStart;
    int32_t anonymous[3]; // 0xFB4: by type
};
static_assert(sizeof(TraversalState) == 0x4C);

// coverState.flags. Cover_CheckTransition: the mode bits exclude each other.
enum coverFlags_t : uint32_t
{
    COVER_IN_COVER = 0x1,
    COVER_MODE_ENTER_COVER = 0x8,
    COVER_MODE_EXIT_COVER = 0x10,
    COVER_MODE_MOVE = 0x20,
    COVER_MODE_MOVE_AIM = 0x40,
    COVER_MODE_PEEK = 0x80,
    COVER_MODE_AIM = 0x100,
    COVER_MODE_AIM_AROUND_CORNER = 0x200,
    COVER_MODE_AIM_LOW_COVER = 0x400,
    COVER_MODE_CORNER_TRANS = 0x800,
    COVER_MODE_DASH = 0x1000,
    COVER_MODE_DASH_FINISH = 0x2000,
    COVER_MODE_DASH_STOP = 0x4000,
    COVER_MODE_DASH_RECOVER = 0x8000,
    COVER_MODE_MASK = 0xFFF8,
    COVER_MUST_DUCK = 0x200000,
};

struct CoverState
{
    uint32_t flags; // 0xFC0
    uint32_t layerFlags;
    uint32_t prevMode;
    int32_t modeStartTime;
    int32_t lastDashTime; // 0xFD0
    int32_t lastSprintDuration;
    int32_t exitCoverByDashHoldTime;
    int32_t unknown_1C; // 0xFDC: not sent
    int32_t timeRunningIntoAWall; // 0xFE0
    int32_t fireDelayEndTime;
    int32_t pushAheadTimeLast;
    int32_t unknown_2C; // 0xFEC: ms since cover_ex_flags 0x1000000 was set (0x101FD610); not sent
    int32_t yawLerpTimeStart; // 0xFF0
    int32_t yawLerpTimeEnd;
    float modelYaw;
    float walkAnimFracRate;
    float walkAnimFrac; // 0x1000
    float nextSurfaceWidth;
    float lastViewYaw;
    float surfaceNormal[3]; // 0x100C
    float nextSurfaceNormal[3];
    float nearestPos[3]; // 0x1024
    float cornerPos[3];
    int32_t aimAngleRangeMax; // 0x103C
    int32_t aimAngleRangeMin;
    int32_t dashSpeed;
    uint32_t cover_ex_flags; // 0x1048
    float force_cover_direction[3];
    float adsFrac;       // 0x1058: my name; 0 to 1 in 0.2 s (Cover_UpdateADSFrac, 0x101FEDA0); not sent
    int32_t adsFracTime; // 0x105C: my name; not sent
};
static_assert(sizeof(CoverState) == 0xA0);

struct MoveBodyState
{
    int32_t corpseID;            // ENTITYNUM_NONE: none
    int32_t useButtonUpRequired; // my name (0x10212F70); not sent
};

struct CustomAnimState
{
    float yaw;
    int32_t timer;
    int32_t flags;
    int32_t originEntity;
    int32_t customAnim;
};

struct playerState_t
{
    int32_t commandTime;
    pmtype_t pm_type;
    int32_t bobCycle;
    uint32_t pm_flags;
    uint32_t weapFlags; // 0x10
    uint32_t otherFlags;
    int32_t pm_time;
    LoopSound loopSound;
    float origin[3]; // 0x20
    float velocity[3];
    float oldVelocity[2]; // 0x38: not sent
    int32_t weaponTime;   // 0x40
    int32_t launchTime;
    int32_t weaponDelay;
    int32_t clipDropDelay;   // 0x4C: my name; ms until the old clip is emptied, in a reload (0x1021FC60); not sent
    int32_t clipInsertDelay; // 0x50: my name; ms until a round shows in the clip (ammoshown); not sent
    int32_t grenadeTimeLeft;
    int32_t throwBackGrenadeOwner;
    int32_t throwBackGrenadeTimeLeft;
    int32_t weaponRestrictKickTime; // 0x60
    int32_t foliageSoundTime;
    int32_t gravity;
    float leanf;
    int32_t speed; // 0x70
    float delta_angles[3];
    int32_t groundEntityNum; // 0x80
    int32_t unknown_84;      // not sent
    int32_t jumpTime;
    float jumpOriginZ;
    int32_t legsTimer; // 0x90
    int32_t legsAnim;
    int32_t torsoTimer;
    int32_t torsoAnim;
    int32_t legsAnimDuration; // 0xA0: not sent
    int32_t torsoAnimDuration; // not sent
    int32_t damageTimer;
    int32_t damageDuration;
    int32_t flinchYawAnim; // 0xB0
    int32_t movementDir;   // a signed byte of degrees
    float movementDirExact; // 0xB8: my name; movementDir before it is rounded; not sent
    uint32_t eFlags;
    int32_t eventSequence; // 0xC0: wraps at 256
    int32_t events[MAX_EVENTS];
    int32_t eventParms[MAX_EVENTS];
    int32_t oldEventSequence; // 0xE4: not sent
    int32_t clientNum;
    int32_t offHandIndex;
    int32_t weapon; // 0xF0
    weaponstate_t weaponstate;
    int32_t weaponShotCount;
    float fWeaponPosFrac; // 1: fully aimed down the sight
    int32_t adsDelayTime; // 0x100
    int32_t spreadOverride;
    int32_t spreadOverrideState;
    int32_t curFireType;
    int32_t viewmodelIndex; // 0x110
    int32_t unknown_114[2]; // not sent
    float viewangles[3];    // 0x11C
    int32_t viewHeightTarget; // 0x128: 60, 40, 11 or 8
    float viewHeightCurrent;
    int32_t viewHeightLerpTime; // 0x130
    int32_t viewHeightLerpTarget;
    int32_t viewHeightLerpDown;
    float viewHeightLerpPosAdj;
    float viewAngleClampBase[2]; // 0x140
    float viewAngleClampRange[2];
    int32_t damageEvent; // 0x150
    int32_t damageYaw;
    int32_t damagePitch;
    int32_t damageCount;
    int32_t unknown_160[3];         // not sent
    int32_t stats[MAX_STATS];       // 0x16C
    int32_t ammo[MAX_WEAPONS];      // 0x184: by ammo index; only the first 64 are sent
    int32_t ammoclip[MAX_WEAPONS];  // 0x584: by clip index
    int32_t ammoshown[MAX_WEAPONS]; // 0x984: by clip index, a bit for each round drawn on the weapon's model
    uint32_t weapons[WEAPON_BIT_WORDS];         // 0xD84: only the first 4 words are sent
    uint32_t weaponold[WEAPON_BIT_WORDS];       // 0xDA4: only the first 4 words are sent
    uint32_t weaponrechamber[WEAPON_BIT_WORDS]; // 0xDC4: only the first 2 words are sent
    uint8_t weaponFireType[MAX_WEAPONS]; // 0xDE4: my name; fire type + 1, 0 is the default (0x1021A950); not sent
    int32_t unknown_EE4[9];              // not sent; nothing that uses it was found
    float proneDirection;                // 0xF08
    float proneDirectionPitch;
    float proneTorsoPitch;
    int32_t viewlocked;
    int32_t viewlocked_entNum; // 0xF18: ENTITYNUM_NONE for none
    int32_t cursorHint;
    int32_t coverHint; // 0xF20
    int32_t cursorHintString;
    int32_t cursorHintEntIndex; // not sent
    int32_t unknown_F2C;        // copied into the client's hint state (0x102A8780); not sent
    int32_t iCompassPlayerInfo; // 0xF30
    int32_t radarEnabled;
    int32_t locationSelectionInfo;
    SprintState sprintState; // 0xF3C
    float fTorsoPitch;
    float fWaistPitch;
    float holdBreathScale;
    int32_t holdBreathTimer; // 0xF60
    int32_t sniperZoomIndex;
    int32_t sniperZoomTime;
    float moveSpeedScaleMultiplier;
    int32_t movementLinkEntityNumber; // 0xF70
    TraversalState travState;
    CoverState coverState;           // 0xFC0
    MoveBodyState moveBodyState;     // 0x1060
    CustomAnimState customAnimState; // 0x1068
    int32_t unknown_107C[11];        // not sent; nothing that uses it was found
    int32_t curPlayerType;           // 0x10A8
    int32_t unknown_10AC;            // not sent
    phoneMode_t phoneMode;           // 0x10B0: my name; from the user command; not sent
    int32_t scriptedAnim;
    float meleeChargeYaw;
    int32_t meleeChargeDist;
    uint32_t perks; // 0x10C0
    int32_t actionSlotType[5];
    int32_t actionSlotParam[5];
    int32_t entityEventSequence; // 0x10EC: not sent
    int32_t weapAnim;
    float aimSpreadScale; // 0 to 255
    int32_t shellshockIndex;
    int32_t shellshockTime;
    int32_t shellshockDuration; // 0x1100
    float dofNearStart;
    float dofNearEnd;
    float dofFarStart;
    float dofFarEnd; // 0x1110
    float dofNearBlur;
    float dofFarBlur;
    float vSecurityCameraPos[3];
    float vSecurityCameraLookAtPos[3];
    float fSecurityCameraFov; // 0x1134
    float fSecurityCameraAspectRatio;
    int32_t iNumHackedCameras; // a byte on the Wii; sent as a raw dword
    int32_t iAllowVideoCamera; // 0x1140
    int32_t clipAngleStart;
    int32_t clipAngleEnd;
    int32_t clipRotateTime;
    int32_t clipRotateStart;               // 0x1150
    int32_t groundSurfaceType;             // my name; PM_GroundTrace, 0x101E4533; not sent
    objective_t objective[MAX_OBJECTIVES]; // 0x1158
    int32_t deltaTime;                     // 0x1318
    struct
    {
        hudelem_t current[MAX_HUDELEMS];  // 0x131C
        hudelem_t archival[MAX_HUDELEMS]; // 0x229C
    } hud;
};
static_assert(sizeof(playerState_t) == 0x321C);
static_assert(offsetof(playerState_t, origin) == 0x20);
static_assert(offsetof(playerState_t, weaponTime) == 0x40);
static_assert(offsetof(playerState_t, delta_angles) == 0x74);
static_assert(offsetof(playerState_t, movementDir) == 0xB4);
static_assert(offsetof(playerState_t, eFlags) == 0xBC);
static_assert(offsetof(playerState_t, clientNum) == 0xE8);
static_assert(offsetof(playerState_t, curFireType) == 0x10C);
static_assert(offsetof(playerState_t, viewangles) == 0x11C);
static_assert(offsetof(playerState_t, stats) == 0x16C);
static_assert(offsetof(playerState_t, ammo) == 0x184);
static_assert(offsetof(playerState_t, weapons) == 0xD84);
static_assert(offsetof(playerState_t, weaponFireType) == 0xDE4);
static_assert(offsetof(playerState_t, proneDirection) == 0xF08);
static_assert(offsetof(playerState_t, sprintState) == 0xF3C);
static_assert(offsetof(playerState_t, travState) == 0xF74);
static_assert(offsetof(playerState_t, coverState) == 0xFC0);
static_assert(offsetof(playerState_t, moveBodyState) == 0x1060);
static_assert(offsetof(playerState_t, curPlayerType) == 0x10A8);
static_assert(offsetof(playerState_t, weapAnim) == 0x10F0);
static_assert(offsetof(playerState_t, objective) == 0x1158);
static_assert(offsetof(playerState_t, hud) == 0x131C);

// ---- movement ----

constexpr int32_t MAX_TOUCH_ENTS = 32;

// Pmove, jb_mp_s: 0x101E6020. The DLL's offsets are 4 lower from cmd on.
struct pmove_t
{
    playerState_t *ps;
    usercmd_t cmd;     // 0x4
    usercmd_t oldcmd;  // 0x30
    int32_t tracemask; // 0x5C
    int32_t numtouch;
    int32_t touchents[MAX_TOUCH_ENTS]; // 0x64
    float mins[3];                     // 0xE4
    float maxs[3];                     // 0xF0
    float xyspeed;                     // 0xFC
    int32_t proneChange;               // 0x100
    int32_t unknown_104;
    int32_t viewChangeTime; // 0x108
    float viewChange;       // 0x10C
    uint8_t handler;        // 0x110: 0 client, 1 server
};
static_assert(sizeof(pmove_t) == 0x118); // 0x114 in the DLL
static_assert(offsetof(pmove_t, cmd) == 0x4 + 4);
static_assert(offsetof(pmove_t, tracemask) == 0x5C + 4);
static_assert(offsetof(pmove_t, handler) == 0x110 + 4);

// ---- snapshots ----

constexpr int32_t PACKET_BACKUP = 32;
constexpr int32_t MAX_PARSE_ENTITIES = 2048;
constexpr int32_t MAX_PARSE_CLIENTS = 2048;
constexpr int32_t MAX_SNAPSHOT_ENTITIES = 512;

enum snapFlags_t : int32_t
{
    SNAPFLAG_RATE_DELAYED = 1,
    SNAPFLAG_NOT_ACTIVE = 2,
    SNAPFLAG_SERVERCOUNT = 4, // flips on a new map and on a map restart
};

// The client's copy of a snapshot. Its entities and clients are in the parse rings of clientActive_t.
// CL_ParseSnapshot, jb_mp_s: 0x1030D2A0
struct clSnapshot_t
{
    int32_t valid;
    int32_t snapFlags;
    int32_t serverTime;
    int32_t messageNum;
    int32_t deltaNum; // -1: not a delta
    int32_t ping;
    int32_t cmdNum; // never written
    playerState_t ps; // 0x1C
    int32_t numEntities; // 0x3238
    int32_t numClients;
    int32_t parseEntitiesNum;
    int32_t parseClientsNum;
    int32_t serverCommandNum;
};
static_assert(sizeof(clSnapshot_t) == 0x324C);
static_assert(offsetof(clSnapshot_t, numEntities) == 0x3238);

// What the client game gets. CL_GetSnapshot, jb_mp_s: 0x10302B50
struct snapshot_t
{
    int32_t snapFlags;
    int32_t ping;
    int32_t serverTime;
    playerState_t ps; // 0xC
    int32_t numEntities; // 0x3228
    int32_t numClients;
    entityState_t entities[MAX_SNAPSHOT_ENTITIES]; // 0x3230
    clientState_t clients[MAX_CLIENTS];            // 0x26A30
    int32_t serverCommandSequence;                 // 0x27270
};
static_assert(sizeof(snapshot_t) == 0x27274 + (MAX_CLIENTS - STOCK_MAX_CLIENTS) * sizeof(clientState_t));
static_assert(offsetof(snapshot_t, clients) == 0x26A30);

// The server's record of a snapshot it sent. SV_BuildClientSnapshot, jb_mp_s: 0x102F2B90
struct clientSnapshot_t
{
    playerState_t ps;
    int32_t num_entities; // 0x321C
    int32_t num_clients;
    int32_t first_entity;
    int32_t first_client;
    int32_t messageSent;  // 0x322C: time
    int32_t messageAcked; // time it took, -1 until acknowledged
    int32_t messageSize;
    int32_t serverTime;
};
static_assert(sizeof(clientSnapshot_t) == 0x323C);

// One client in the server's ring of old frames (kill cam).
struct cachedClient_t
{
    int32_t playerStateExists;
    clientState_t cs;
    playerState_t ps; // 0xB4
};
static_assert(sizeof(cachedClient_t) == 0x32D0);

// SV_GetCachedSnapshotInternal, jb_mp_s: 0x102F1F10
struct cachedSnapshot_t
{
    int32_t archivedFrame;
    int32_t time;
    int32_t num_entities;
    int32_t first_entity;
    int32_t num_clients;
    int32_t first_client;
    int32_t usesDelta;
};
static_assert(sizeof(cachedSnapshot_t) == 0x1C);

} // namespace qos
