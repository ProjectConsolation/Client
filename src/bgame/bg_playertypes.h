#pragma once

// The player types: speeds, jump, damage and breath values of each class of player, from the raw files
// playertypes/<name> in common_mp. A player without a type uses the dvars.

#include "qcommon/state_structs.h"

#include <cstddef>

namespace qos
{

constexpr int32_t PLAYER_TYPE_COUNT = 11; // 0 is mp_default_type once more

// The field table is at 0x10555DB0.
struct PlayerTypeDef
{
    char displayName[80];
    char internalName[92];
    int32_t gadgetType1; // 0xAC: indices into the name tables of bg_playertypes.cpp
    int32_t gadgetType2;
    int32_t sigPrimaryWeapon;
    int32_t sigSecondaryWeapon;
    int32_t weaponBias;
    int32_t armorType;
    int32_t maxSpeed;
    float sprintSpeedScale;
    float sprintTime;
    float sprintRechargePause;
    float backSpeedScale;
    float strafeSpeedScale;
    float sprintStrafeSpeedScale;
    float stopSpeed;
    int32_t jumpSlowDownEnable;
    float jumpHeight;
    float jumpSpreadAdd;
    int32_t jumpSlowdownTime;
    int32_t jumpSlowdownTimeFull;
    float jumpSlowdownFriction;
    float jumpSlowdownVelocity;
    float jumpJumpFactor;
    int32_t jumpHigherSlowdownTime;
    float jumpHigherSlowdownVelocity;
    int32_t maxHealth;
    int32_t hpRegenRate;
    int32_t hpRegenCap;
    float minFallDamageHeight;
    float maxFallDamageHeight;
    float slowTime;
    float slowTimePerPoint;
    int32_t stumbleTime;
    int32_t flinchTime;
    float shellshockViewKickRadius;
    float shellshockViewKickPeriod;
    float shellshockViewKickFadeTime;
    int32_t shellshockLookControlEnable;
    int32_t shellshockMovementEnable;
    float noiseFootstepsThreshold;
    float meleeRange;
    float meleeWidth;
    float meleeHeight;
    float knockbackMultiplier;
    float recoilMultiplier;
    float compassMaxRange;
    float moveSpeedThreshold;
    float viewKickScale;
    float viewKickMax;
    float overallDamageMultiplier;
    float overallRadialDamageMultiplier;
    float breathHoldTime;
    float breathGaspTime;
    float breathFireDelay;
    float breathGaspScale;
    float scopeSwayMultiplier;
    int32_t scopeExitOnDamage;
};
static_assert(sizeof(PlayerTypeDef) == 0x18C);
static_assert(offsetof(PlayerTypeDef, maxSpeed) == 0xC4);
static_assert(offsetof(PlayerTypeDef, minFallDamageHeight) == 0x118);
static_assert(offsetof(PlayerTypeDef, viewKickMax) == 0x168);
static_assert(offsetof(PlayerTypeDef, scopeExitOnDamage) == 0x188);

void BG_LoadPlayerTypes();     // reads the files on the first call; needs common_mp
void BG_ShutdownPlayerTypes(); // the next BG_LoadPlayerTypes reads them again
const PlayerTypeDef *BG_GetPlayerTypeDef(int32_t playerType); // null before they are loaded
bool BG_IsPlayerHeroOrVillain(const playerState_t *ps);
const char *BG_GetPlayerTypeFileName(int32_t playerType);

int32_t BG_GetPlayerSpeed(const playerState_t *ps);
float BG_GetPlayerWalkSpeedScale();
float BG_GetPlayerRunSpeedScale();
float BG_GetPlayerCrouchSpeedScale();
float BG_GetPlayerSprintSpeedScale(const playerState_t *ps);
float BG_GetPlayerSprintStrafeSpeedScale(const playerState_t *ps);
float BG_GetPlayerStrafeSpeedScale(const playerState_t *ps);
float BG_GetPlayerBackSpeedScale(const playerState_t *ps);
float BG_GetPlayerSprintTime(const playerState_t *ps);
float BG_GetPlayerSprintRechargePause(const playerState_t *ps);
float BG_GetPlayerStopSpeed(const playerState_t *ps);
float BG_GetPlayerJumpHeight(const playerState_t *ps);
extern bool bg_usesConsolation; // the fixes of the Client mod are on. jump_height and g_speed count for every type of player then
float BG_GetPlayerJumpSpreadAdd(const playerState_t *ps);
bool BG_GetPlayerJumpSlowdownEnable(const playerState_t *ps);
int32_t BG_GetPlayerJumpSlowdownTime(const playerState_t *ps);
int32_t BG_GetPlayerJumpSlowdownTimeFull(const playerState_t *ps);
float BG_GetPlayerJumpSlowdownFriction(const playerState_t *ps);
float BG_GetPlayerJumpSlowdownVelocity(const playerState_t *ps);
float BG_GetPlayerJumpJumpFactor(const playerState_t *ps);
int32_t BG_GetPlayerJumpHigherSlowdownTime(const playerState_t *ps);
float BG_GetPlayerJumpHigherSlowdownVelocity(const playerState_t *ps);
float BG_GetPlayerFallDamageMinHeight(const playerState_t *ps);
float BG_GetPlayerFallDamageMaxHeight(const playerState_t *ps);
int32_t BG_GetPlayerMaxHealth(const playerState_t *ps);
int32_t BG_GetPlayerDmgTimer_FlinchTime(const playerState_t *ps);
float BG_GetPlayerFootstepsThreshold(const playerState_t *ps);
float BG_GetPlayerMeleeRange(const playerState_t *ps);
float BG_GetPlayerMeleeWidth(const playerState_t *ps);
float BG_GetPlayerMeleeHeight(const playerState_t *ps);
float BG_GetPlayerAimSpreadMoveSpeedThreshold(const playerState_t *ps);
float BG_GetPlayerViewKickScale(const playerState_t *ps);
float BG_GetPlayerViewKickMax(const playerState_t *ps);
float BG_GetPlayerBreathHoldTime(const playerState_t *ps);
float BG_GetPlayerBreathGaspTime(const playerState_t *ps);
float BG_GetPlayerBreathFireDelay(const playerState_t *ps);
float BG_GetPlayerBreathGaspScale(const playerState_t *ps);
bool BG_GetPlayerScopeExitOnDamage(const playerState_t *ps);
float BG_GetPlayerRecoilMultiplier(const playerState_t *ps);
// What the damage that a player takes is multiplied by: his type, armour perk and cover.
float BG_GetPlayerOverallDamageMultiplier(const playerState_t *ps);

} // namespace qos
