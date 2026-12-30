// The player types. The getters are in the order of the DLL, from 0x101E6250 to 0x101E6930.

#include "bg_playertypes.h"

#include "bg_dvars.h"
#include "bg_local.h"
#include "database/zone/load_menu.h"
#include "database/zone/zone_registry.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace qos
{

using namespace bg_math;

static PlayerTypeDef bg_playerTypeDefs[PLAYER_TYPE_COUNT]; // jb_mp_s: 0x118ED0B0
static bool bg_playerTypesLoaded;                          // jb_mp_s: 0x118DA442

// jb_mp_s: 0x10555CA8
static const char *const g_playerTypeFiles[] = {
    "mp_default_type",
    "sp_default_type",
    "hero_agile",
    "hero_sneaky",
    "hero_strong",
    "hero_balanced",
    "villain_agile",
    "villain_sneaky",
    "villain_strong",
    "villain_balanced",
};

// jb_mp_s: 0x10555CD0
static const char *const g_gadgetTypeNames[] = {
    "None",
    "Flash Grenades",
    "Smoke Grenades",
    "Motion Sensor",
    "Disarm",
    "Defibrillator",
    "Proximity Explosives",
    "Night Vision Goggles",
    "Gas Grenades",
    "Scrambler",
};

// jb_mp_s: 0x10555D20
static const char *const g_signatureWeaponNames[] = {
    "None",
    "Use In-Game Menu",
    "Dual MP5Ks",
    "Walther WA2000",
    "Walther WA2000 w/ Thermal Scope",
    "M4 Grendel w/ Masterkey",
    "P99",
    "Glock 18s",
    "Dual Silenced Mac-11s",
    "Jackhammer",
    "Steyr AUG",
    "Steyr AUG w/ Grenade Launcher",
};

// jb_mp_s: 0x10555D80
static const char *const g_weaponBiasNames[] = { "None", "Pistol", "Shotgun", "SMG", "Rifle", "Sniper", "Melee" };

// jb_mp_s: 0x10555D9C
static const char *const g_armorTypeNames[] = { "None", "Light Armor", "Medium Armor", "Heavy Armor" };

enum PlayerTypeFieldType : int32_t
{
    PTFT_STRING = 0,
    PTFT_INT = 4,
    PTFT_BOOL = 5,
    PTFT_FLOAT = 6,
    PTFT_PRIMARY_WEAPON = 13,
    PTFT_SECONDARY_WEAPON = 14,
    PTFT_GADGET1 = 15,
    PTFT_GADGET2 = 16,
    PTFT_WEAPON_BIAS = 17,
    PTFT_ARMOR = 18,
};

struct PlayerTypeField
{
    const char *name;
    size_t offset;
    PlayerTypeFieldType type;
};

#define PLAYER_TYPE_FIELD(name, type) { #name, offsetof(PlayerTypeDef, name), type }

// jb_mp_s: 0x10555DB0
static const PlayerTypeField g_playerTypeFields[] = {
    PLAYER_TYPE_FIELD(displayName, PTFT_STRING),
    PLAYER_TYPE_FIELD(internalName, PTFT_STRING),
    PLAYER_TYPE_FIELD(gadgetType1, PTFT_GADGET1),
    PLAYER_TYPE_FIELD(gadgetType2, PTFT_GADGET2),
    PLAYER_TYPE_FIELD(sigPrimaryWeapon, PTFT_PRIMARY_WEAPON),
    PLAYER_TYPE_FIELD(sigSecondaryWeapon, PTFT_SECONDARY_WEAPON),
    PLAYER_TYPE_FIELD(maxSpeed, PTFT_INT),
    PLAYER_TYPE_FIELD(sprintSpeedScale, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(sprintTime, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(sprintRechargePause, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(strafeSpeedScale, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(backSpeedScale, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(sprintStrafeSpeedScale, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(stopSpeed, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(jumpSlowDownEnable, PTFT_BOOL),
    PLAYER_TYPE_FIELD(jumpHeight, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(jumpSpreadAdd, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(jumpSlowdownTime, PTFT_INT),
    PLAYER_TYPE_FIELD(jumpSlowdownTimeFull, PTFT_INT),
    PLAYER_TYPE_FIELD(jumpSlowdownFriction, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(jumpSlowdownVelocity, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(jumpJumpFactor, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(jumpHigherSlowdownTime, PTFT_INT),
    PLAYER_TYPE_FIELD(jumpHigherSlowdownVelocity, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(maxHealth, PTFT_INT),
    PLAYER_TYPE_FIELD(hpRegenRate, PTFT_INT),
    PLAYER_TYPE_FIELD(hpRegenCap, PTFT_INT),
    PLAYER_TYPE_FIELD(minFallDamageHeight, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(maxFallDamageHeight, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(slowTime, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(slowTimePerPoint, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(stumbleTime, PTFT_INT),
    PLAYER_TYPE_FIELD(flinchTime, PTFT_INT),
    PLAYER_TYPE_FIELD(shellshockViewKickRadius, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(shellshockViewKickPeriod, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(shellshockViewKickFadeTime, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(shellshockLookControlEnable, PTFT_BOOL),
    PLAYER_TYPE_FIELD(shellshockMovementEnable, PTFT_BOOL),
    PLAYER_TYPE_FIELD(noiseFootstepsThreshold, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(meleeRange, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(meleeWidth, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(meleeHeight, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(weaponBias, PTFT_WEAPON_BIAS),
    PLAYER_TYPE_FIELD(armorType, PTFT_ARMOR),
    PLAYER_TYPE_FIELD(knockbackMultiplier, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(recoilMultiplier, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(compassMaxRange, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(moveSpeedThreshold, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(viewKickScale, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(viewKickMax, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(overallDamageMultiplier, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(overallRadialDamageMultiplier, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(breathHoldTime, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(breathGaspTime, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(breathFireDelay, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(breathGaspScale, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(scopeSwayMultiplier, PTFT_FLOAT),
    PLAYER_TYPE_FIELD(scopeExitOnDamage, PTFT_BOOL),
};

#undef PLAYER_TYPE_FIELD

template <size_t N>
static int32_t BG_IndexOfName(const char *value, const char *const (&names)[N], const char *error,
    const PlayerTypeDef *def)
{
    for (size_t i = 0; i < N; ++i)
    {
        if (!_stricmp(value, names[i]))
            return (int32_t)i;
    }
    BG_Error(error, value, def->internalName);
}

// BG_ParsePlayerTypeDefSpecificFieldType, jb_mp_s: 0x101E6A70
static int32_t BG_ParsePlayerTypeName(const PlayerTypeDef *def, const char *value, PlayerTypeFieldType type)
{
    switch (type)
    {
    case PTFT_PRIMARY_WEAPON:
        return BG_IndexOfName(value, g_signatureWeaponNames,
            "Unknown primary signature weapon type \"%s\" in \"%s\"\n", def);
    case PTFT_SECONDARY_WEAPON:
        return BG_IndexOfName(value, g_signatureWeaponNames,
            "Unknown secondary signature weapon type \"%s\" in \"%s\"\n", def);
    case PTFT_GADGET1:
        return BG_IndexOfName(value, g_gadgetTypeNames, "Unknown primary signature gadget type \"%s\" in \"%s\"\n",
            def);
    case PTFT_GADGET2:
        return BG_IndexOfName(value, g_gadgetTypeNames, "Unknown secondary signature gadget type \"%s\" in \"%s\"\n",
            def);
    case PTFT_WEAPON_BIAS:
        return BG_IndexOfName(value, g_weaponBiasNames, "Unknown preferred weapon type \"%s\" in \"%s\"\n", def);
    case PTFT_ARMOR:
        return BG_IndexOfName(value, g_armorTypeNames, "Unknown armor type \"%s\" in \"%s\"\n", def);
    default:
        BG_Error("Bad field type %i in %s\n", (int32_t)type, def->internalName);
    }
}

static void BG_SetPlayerTypeField(PlayerTypeDef *def, const char *key, const char *value)
{
    for (const PlayerTypeField &field : g_playerTypeFields)
    {
        if (_stricmp(key, field.name))
            continue;
        void *const target = (char *)def + field.offset;
        switch (field.type)
        {
        case PTFT_STRING:
            // SUQOS: DEVIATION - the DLL copies 80 bytes and leaves a longer name without an end (0x101E61A0)
            snprintf((char *)target, 80, "%s", value);
            break;
        case PTFT_INT:
            *(int32_t *)target = std::atoi(value);
            break;
        case PTFT_BOOL:
            *(int32_t *)target = std::atoi(value) != 0;
            break;
        case PTFT_FLOAT:
            *(float *)target = (float)std::atof(value);
            break;
        default:
            *(int32_t *)target = BG_ParsePlayerTypeName(def, value, field.type);
            break;
        }
        return;
    }
}

const char *BG_GetPlayerTypeFileName(int32_t playerType)
{
    if (playerType < 1 || playerType > (int32_t)std::size(g_playerTypeFiles))
        return "mp_default_type";
    return g_playerTypeFiles[playerType - 1];
}

// BG_LoadPlayerType_FastFile, jb_mp_s: 0x101E6D90
static void BG_LoadPlayerType(int32_t playerType)
{
    static constexpr char HEADER[] = "PLAYERTYPEFILE";

    const char *const name = BG_GetPlayerTypeFileName(playerType);
    char path[64];
    snprintf(path, sizeof(path), "playertypes/%s", name);
    const RawFile *const file = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, path);
    if (!file || !file->buffer)
        BG_Error("Could not load player type [%s].\n", name);
    const char *info = file->buffer;
    if (std::strncmp(info, HEADER, sizeof(HEADER) - 1))
        BG_Error("[%s] does not appear to be a player type file.\n", name);
    info += sizeof(HEADER) - 1;
    if (std::strchr(info, '"') || std::strchr(info, ';'))
        BG_Error("[%s] is not a valid player type file.\n", name);

    PlayerTypeDef *const def = &bg_playerTypeDefs[playerType];
    *def = {};
    char key[INFO_PART_SIZE];
    char value[INFO_PART_SIZE];
    while (BG_NextInfoPair(&info, key, value))
        BG_SetPlayerTypeField(def, key, value);
}

// jb_mp_s: 0x101E6EC0
void BG_LoadPlayerTypes()
{
    if (bg_playerTypesLoaded)
        return;
    for (int32_t playerType = 0; playerType < PLAYER_TYPE_COUNT; ++playerType)
        BG_LoadPlayerType(playerType);
    bg_playerTypesLoaded = true;
}

void BG_ShutdownPlayerTypes()
{
    bg_playerTypesLoaded = false;
}

// jb_mp_s: 0x101E61D0
const PlayerTypeDef *BG_GetPlayerTypeDef(int32_t playerType)
{
    if (!bg_playerTypesLoaded || (uint32_t)playerType >= (uint32_t)PLAYER_TYPE_COUNT)
        return nullptr;
    return &bg_playerTypeDefs[playerType];
}

// jb_mp_s: 0x101E61C0
bool BG_IsPlayerHeroOrVillain(const playerState_t *ps)
{
    return ps->curPlayerType > 2;
}

static const PlayerTypeDef *TypeOf(const playerState_t *ps)
{
    return BG_GetPlayerTypeDef(ps->curPlayerType);
}

// For the speeds: the dvars win while player_speedScaleDebug is on.
static const PlayerTypeDef *SpeedTypeOf(const playerState_t *ps)
{
    return bgv.player_speedScaleDebug.enabled ? nullptr : TypeOf(ps);
}

// jb_mp_s: 0x101E6140, 0x101E6180 and inlined. The type files have no walk, run or crouch speed: without the debug
// dvar these are constants, and the dvars of the same names do nothing.
float BG_GetPlayerRunSpeedScale()
{
    return bgv.player_speedScaleDebug.enabled ? bgv.player_runSpeedScale.value : 1.1f;
}

float BG_GetPlayerWalkSpeedScale()
{
    return bgv.player_speedScaleDebug.enabled ? bgv.player_walkSpeedScale.value : 0.6f;
}

float BG_GetPlayerCrouchSpeedScale()
{
    return bgv.player_speedScaleDebug.enabled ? bgv.player_crouchSpeedScale.value : 0.5f;
}

// jb_mp_s: 0x101E6250
float BG_GetPlayerRecoilMultiplier(const playerState_t *ps)
{
    const PlayerTypeDef *const type = TypeOf(ps);
    return type ? type->recoilMultiplier : 1.0f;
}

// jb_mp_s: 0x101E6280
float BG_GetPlayerOverallDamageMultiplier(const playerState_t *ps)
{
    float scale = (ps->coverState.flags & COVER_IN_COVER) != 0 ? 0.85f : 1.0f;
    if ((ps->perks & 0x200) != 0) // extra health
        scale = (float)((double)bgv.perk_damageScale.value * scale);
    const PlayerTypeDef *const type = TypeOf(ps);
    return type ? (float)((double)type->overallDamageMultiplier * scale) : scale;
}

// jb_mp_s: 0x101E62F0
bool BG_GetPlayerScopeExitOnDamage(const playerState_t *ps)
{
    const PlayerTypeDef *const type = TypeOf(ps);
    return type ? type->scopeExitOnDamage != 0 : bgv.player_scopeExitOnDamage.enabled;
}

// jb_mp_s: 0x101E6560
bool BG_GetPlayerJumpSlowdownEnable(const playerState_t *ps)
{
    const PlayerTypeDef *const type = TypeOf(ps);
    return type ? type->jumpSlowDownEnable != 0 : bgv.jump_slowdownEnable.enabled;
}

// jb_mp_s: 0x101E6590
int32_t BG_GetPlayerMaxHealth(const playerState_t *ps)
{
    const PlayerTypeDef *const type = TypeOf(ps);
    return type ? type->maxHealth : ps->stats[STAT_MAX_HEALTH];
}

// The value of the player's type, or without one the fallback.
#define BG_TYPE_VALUE(result, function, field, fallback) \
    result function(const playerState_t *ps) \
    { \
        const PlayerTypeDef *const type = TypeOf(ps); \
        return type ? type->field : fallback; \
    }

#define BG_SPEED_VALUE(result, function, field, fallback) \
    result function(const playerState_t *ps) \
    { \
        const PlayerTypeDef *const type = SpeedTypeOf(ps); \
        return type ? type->field : fallback; \
    }

BG_TYPE_VALUE(float, BG_GetPlayerBreathGaspScale, breathGaspScale, bgv.player_breath_gasp_scale.value)
BG_TYPE_VALUE(float, BG_GetPlayerBreathFireDelay, breathFireDelay, bgv.player_breath_fire_delay.value)
BG_TYPE_VALUE(float, BG_GetPlayerBreathGaspTime, breathGaspTime, bgv.player_breath_gasp_time.value)
BG_TYPE_VALUE(float, BG_GetPlayerBreathHoldTime, breathHoldTime, bgv.player_breath_hold_time.value)
BG_TYPE_VALUE(float, BG_GetPlayerViewKickMax, viewKickMax, bgv.bg_viewKickMax.value)
BG_TYPE_VALUE(float, BG_GetPlayerViewKickScale, viewKickScale, bgv.bg_viewKickScale.value)
BG_TYPE_VALUE(float, BG_GetPlayerJumpHigherSlowdownVelocity, jumpHigherSlowdownVelocity, 0.5f)
BG_TYPE_VALUE(int32_t, BG_GetPlayerJumpHigherSlowdownTime, jumpHigherSlowdownTime, 1200)
BG_TYPE_VALUE(float, BG_GetPlayerJumpJumpFactor, jumpJumpFactor, 2.5f)
BG_TYPE_VALUE(float, BG_GetPlayerJumpSlowdownVelocity, jumpSlowdownVelocity, 0.65f)
BG_TYPE_VALUE(float, BG_GetPlayerJumpSlowdownFriction, jumpSlowdownFriction, 2.5f)
BG_TYPE_VALUE(int32_t, BG_GetPlayerJumpSlowdownTimeFull, jumpSlowdownTimeFull, 100)
BG_TYPE_VALUE(int32_t, BG_GetPlayerJumpSlowdownTime, jumpSlowdownTime, 1800)
BG_TYPE_VALUE(float, BG_GetPlayerAimSpreadMoveSpeedThreshold, moveSpeedThreshold,
    bgv.bg_aimSpreadMoveSpeedThreshold.value)
BG_TYPE_VALUE(float, BG_GetPlayerMeleeHeight, meleeHeight, bgv.player_meleeHeight.value)
BG_TYPE_VALUE(float, BG_GetPlayerMeleeWidth, meleeWidth, bgv.player_meleeWidth.value)
BG_TYPE_VALUE(float, BG_GetPlayerMeleeRange, meleeRange, bgv.player_meleeRange.value)
BG_TYPE_VALUE(float, BG_GetPlayerFootstepsThreshold, noiseFootstepsThreshold, bgv.player_footstepsThreshhold.value)
BG_TYPE_VALUE(int32_t, BG_GetPlayerDmgTimer_FlinchTime, flinchTime, bgv.player_dmgtimer_flinchTime.integer)
BG_TYPE_VALUE(float, BG_GetPlayerJumpSpreadAdd, jumpSpreadAdd, bgv.jump_spreadAdd.value)
BG_SPEED_VALUE(float, BG_GetPlayerStopSpeed, stopSpeed, bgv.stopspeed.value)
BG_SPEED_VALUE(float, BG_GetPlayerSprintStrafeSpeedScale, sprintStrafeSpeedScale,
    bgv.player_sprintStrafeSpeedScale.value)
BG_TYPE_VALUE(float, BG_GetPlayerSprintRechargePause, sprintRechargePause, bgv.player_sprintRechargePause.value)
BG_SPEED_VALUE(float, BG_GetPlayerBackSpeedScale, backSpeedScale, bgv.player_backSpeedScale.value)
BG_SPEED_VALUE(float, BG_GetPlayerStrafeSpeedScale, strafeSpeedScale, bgv.player_strafeSpeedScale.value)
BG_SPEED_VALUE(float, BG_GetPlayerSprintSpeedScale, sprintSpeedScale, bgv.player_sprintSpeedScale.value)
BG_TYPE_VALUE(float, BG_GetPlayerSprintTime, sprintTime, bgv.player_sprintTime.value)
BG_TYPE_VALUE(float, BG_GetPlayerFallDamageMaxHeight, maxFallDamageHeight, bgv.bg_fallDamageMaxHeight.value)
BG_TYPE_VALUE(float, BG_GetPlayerFallDamageMinHeight, minFallDamageHeight, bgv.bg_fallDamageMinHeight.value)

bool bg_usesConsolation;

float BG_GetPlayerJumpHeight(const playerState_t *ps)
{
    const PlayerTypeDef *const type = TypeOf(ps);
    return type && !bg_usesConsolation ? type->jumpHeight : bgv.jump_height.value;
}

int32_t BG_GetPlayerSpeed(const playerState_t *ps)
{
    const PlayerTypeDef *const type = SpeedTypeOf(ps);
    return type && !bg_usesConsolation ? type->maxSpeed : bgv.g_speed.integer;
}

#undef BG_TYPE_VALUE
#undef BG_SPEED_VALUE

} // namespace qos
