#pragma once

// The weapon table, ammunition rules and what the client needs of the weapon code.

#include "bg_public.h"

namespace qos
{

constexpr int32_t BG_NO_WEAPON = 0;

// Bits 0x1FF of playerState_t::weapAnim. The names are CoD4's where it has the same.
enum weapAnimNumber_t : int32_t
{
    WEAP_IDLE = 0,
    WEAP_FORCE_IDLE = 1,
    WEAP_ATTACK = 2,
    WEAP_ATTACK_LASTSHOT = 3,
    WEAP_RECHAMBER = 4,
    WEAP_ADS_ATTACK = 5,
    WEAP_ADS_ATTACK_LASTSHOT = 6,
    WEAP_ADS_RECHAMBER = 7,
    WEAP_MELEE_ATTACK = 8,
    WEAP_MELEE_CHARGE = 9,
    WEAP_DROP = 10,
    WEAP_RAISE = 11,
    WEAP_FIRST_RAISE = 12,
    WEAP_RELOAD = 13,
    WEAP_RELOAD_EMPTY = 14,
    WEAP_RELOAD_START = 15,
    WEAP_RELOAD_END = 16,
    WEAP_ALTSWITCHFROM = 17,
    WEAP_ALTSWITCHTO = 18,
    WEAP_QUICK_DROP = 19,
    WEAP_QUICK_RAISE = 20,
    WEAP_EMPTY_DROP = 21,
    WEAP_EMPTY_RAISE = 22,
    WEAP_SPRINT_IN = 23,
    WEAP_SPRINT_LOOP = 24,
    WEAP_SPRINT_OUT = 25,
    WEAP_HOLD_FIRE = 26,
    WEAP_DETONATE = 27,
    WEAP_NIGHTVISION_WEAR = 28,
    WEAP_NIGHTVISION_REMOVE = 29,
    WEAP_SILENCER_ON = 30,
    WEAP_SILENCER_OFF = 31,
    MAX_WP_ANIMATIONS = 32,
};

// playerState_t::spreadOverrideState
constexpr int32_t SPREAD_OVERRIDE_RESETTING = 1;
constexpr int32_t SPREAD_OVERRIDE_ENABLED = 2;

// ---- the table ----

void BG_LoadDefaultWeaponDef(); // empties the table; needs common_mp
void BG_LoadPenetrationDepthTable();
void BG_ShutdownWeapons();
// The table belongs to whoever fills it first: the server, or the client game of a player on another server.
enum WeaponTableOwner : int32_t // 0x11A761EC
{
    WEAPON_TABLE_NO_OWNER = 0,
    WEAPON_TABLE_SERVER = 1,
    WEAPON_TABLE_CLIENT = 2,
};
bool BG_TakeWeaponTable(WeaponTableOwner owner); // false: it has weapons already
void BG_ReleaseWeaponTable(WeaponTableOwner owner); // empties it when it is the owner's
int32_t BG_GetNumWeapons(); // with the empty weapon 0
int32_t BG_GetNumAmmoClips();
const WeaponDef *BG_GetWeaponDef(uint32_t weaponIndex);
// Finds or loads a weapon; 0 for none. registerWeapon runs for a weapon that is new, its alternates included.
int32_t BG_GetWeaponIndexForName(const char *name, void (*registerWeapon)(int32_t weaponIndex));
int32_t BG_FindWeaponIndexForName(const char *name); // only among the loaded ones
int32_t BG_GetWeaponIndex(const WeaponDef *weapDef);
void BG_FillInAllWeaponItems(); // the indices again, after the assets were loaded anew
float BG_GetSurfacePenetrationDepth(const WeaponDef *weapDef, int32_t surfaceType);
const char *BG_GetWeaponTypeName(weapType_t type);
const char *BG_GetWeaponClassName(weapClass_t type);
const char *BG_GetWeaponInventoryTypeName(weapInventoryType_t type);
const char *BG_GetPlayerAnimTypeName(int32_t playerAnimType); // from mp/playeranimtypes.txt
int32_t BG_GetNumPlayerAnimTypes();
int32_t BG_GetPhoneModeForName(const char *name);
int32_t BG_GetWeapAnimFromName(const char *name); // weapAnimFiles_t

// ---- weapons and ammunition of a player ----

bool BG_IsWeaponValid(const playerState_t *ps, int32_t weaponIndex); // exists and he has it
bool BG_HasWeapon(const playerState_t *ps, int32_t weaponIndex);
bool BG_TakePlayerWeapon(playerState_t *ps, int32_t weaponIndex, bool takeAwayAmmo);
bool BG_PlayerHasCompatibleWeapon(const playerState_t *ps, int32_t weaponIndex);
bool BG_PlayerWeaponsFull(const playerState_t *ps, int32_t weaponIndex); // he has one of the same inventory type
int32_t BG_PlayerWeaponCountTypes(const playerState_t *ps, weapInventoryType_t type);
int32_t BG_GetFirstAvailableOffhand(const playerState_t *ps);
bool BG_CanItemBeGrabbed(const entityState_t *item, const playerState_t *ps, bool touched);
int32_t BG_WeaponAmmo(const playerState_t *ps, int32_t weaponIndex); // clip and stock
int32_t BG_GetMaxAmmoForWeaponDef(const playerState_t *ps, const WeaponDef *weapDef);
int32_t BG_GetTotalAmmoReserve(const playerState_t *ps, int32_t weaponIndex);
int32_t BG_GetMaxPickupableAmmo(const playerState_t *ps, int32_t weaponIndex);
bool BG_SetFireType(playerState_t *ps, uint32_t fireType); // false: the weapon does not have it
void BG_GetSpreadForWeapon(const playerState_t *ps, const WeaponDef *weapDef, float *minSpread, float *maxSpread);
bool BG_UsingSniperScope(const playerState_t *ps);
bool BG_GrenadeMovingAway(const float *playerOrigin, const float *grenadeOrigin, const trajectory_t *tr, int32_t time,
    float distance);

// ---- the view ----

// Turns the view and the gun by one shot. kickAVel is added to, viewKick is set.
void BG_WeaponFireRecoil(const playerState_t *ps, float *kickAVel, float *viewKick);
// How the gun trails behind the view. lastViewAngles is updated.
void BG_CalculateWeaponMovement_Sway(const playerState_t *ps, int32_t frametime, float *lastViewAngles, float *swayOfs,
    float *swayAngles, float scale);

// For the HUD of the client: the phone is in the hand now. Whoever reads it clears it. jb_mp_s: 0x106CDA45
extern bool bg_phoneRaised;

} // namespace qos
