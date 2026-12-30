// Ammunition rules, spread, recoil and other questions about weapons that do not change their state.

#include "bg_bullet.h"
#include "bg_local.h"

#include "qcommon/cm_public.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace qos
{

using namespace bg_math;

// Bits of playerState_t::perks that this file reads. The names are from the descriptions of the dvars.
enum AmmoPerks : uint32_t
{
    PERK_STABILITY = 0x2,
    PERK_GLOVES = 0x10,
    PERK_EXTRA_AMMO = 0x40, // my name
    PERK_HIP_FIRE_ACCURACY = 0x2000,
    PERK_BLIND_FIRE_ACCURACY = 0x4000,
    PERK_ENDURANCE = 0x2000000,
    PERK_WEAP_SPREAD = 0x40000000, // my name
};

bool BG_HasWeapon(const playerState_t *ps, int32_t weaponIndex)
{
    return (ps->weapons[weaponIndex >> 5] & (1u << (weaponIndex & 31))) != 0;
}

// jb_mp_s: 0x1021B740
bool BG_IsWeaponValid(const playerState_t *ps, int32_t weaponIndex)
{
    return (uint32_t)weaponIndex < (uint32_t)BG_GetNumWeapons() && BG_HasWeapon(ps, weaponIndex);
}

// jb_mp_s: 0x1021AA60
bool BG_PlayerWeaponsFull(const playerState_t *ps, int32_t weaponIndex)
{
    const weapInventoryType_t type = BG_GetWeaponDef(weaponIndex)->inventoryType;
    for (int32_t i = 1; i < BG_GetNumWeapons(); ++i)
    {
        if (BG_HasWeapon(ps, i) && BG_GetWeaponDef(i)->inventoryType == type)
            return true;
    }
    return false;
}

// jb_mp_s: 0x1021AAC0
bool BG_PlayerHasCompatibleWeapon(const playerState_t *ps, int32_t weaponIndex)
{
    const WeaponDef *const weapDef = BG_GetWeaponDef(weaponIndex);
    for (int32_t i = 1; i < BG_GetNumWeapons(); ++i)
    {
        const WeaponDef *const other = BG_GetWeaponDef(i);
        if (BG_HasWeapon(ps, i) && other->iAmmoIndex == weapDef->iAmmoIndex && (other->enhanced || !weapDef->enhanced))
            return true;
    }
    return false;
}

// jb_mp_s: 0x1021AB40. A weapon and its silenced version count once.
int32_t BG_PlayerWeaponCountTypes(const playerState_t *ps, weapInventoryType_t type)
{
    const bool isGunType = type == WEAPINVENTORY_PRIMARY || type == WEAPINVENTORY_SIDEARM || type == WEAPINVENTORY_POWER;
    const bool anyTwo = bgv.g_anyTwoWeapons.enabled && isGunType;
    int32_t count = 0;
    for (int32_t i = 1; i < BG_GetNumWeapons(); ++i)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef(i);
        const bool typeMatches = anyTwo
            ? (weapDef->inventoryType == WEAPINVENTORY_PRIMARY || weapDef->inventoryType == WEAPINVENTORY_SIDEARM
                || weapDef->inventoryType == WEAPINVENTORY_POWER)
            : weapDef->inventoryType == type;
        if (!typeMatches || weapDef->weapClass == WEAPCLASS_PHONE || weapDef->weapClass == WEAPCLASS_TASER
            || weapDef->weapClass == WEAPCLASS_UNARMED || !BG_HasWeapon(ps, i))
            continue;
        if (!weapDef->silenced || !weapDef->silencerWeaponIndex || !BG_HasWeapon(ps, weapDef->silencerWeaponIndex))
            ++count;
    }
    if (anyTwo)
        return count < 2 ? 0 : 999;
    return count;
}

// jb_mp_s: 0x1021B0C0
int32_t BG_WeaponAmmo(const playerState_t *ps, int32_t weaponIndex)
{
    const WeaponDef *const weapDef = BG_GetWeaponDef(weaponIndex);
    return ps->ammo[weapDef->iAmmoIndex] + ps->ammoclip[weapDef->iClipIndex];
}

// jb_mp_s: 0x1021B770
int32_t BG_GetFirstAvailableOffhand(const playerState_t *ps)
{
    for (int32_t i = 1; i < BG_GetNumWeapons(); ++i)
    {
        if (BG_GetWeaponDef(i)->inventoryType == WEAPINVENTORY_OFFHAND && BG_HasWeapon(ps, i) &&
            (ps->throwBackGrenadeTimeLeft > 0 || BG_WeaponAmmo(ps, i) > 0))
            return i;
    }
    return 0;
}

// jb_mp_s: 0x1021A700. Two perks add a clip, to guns only.
int32_t BG_GetMaxAmmoForWeaponDef(const playerState_t *ps, const WeaponDef *weapDef)
{
    if (!ps || !weapDef)
        return 0;
    int32_t maxAmmo = weapDef->iMaxAmmo;
    if ((ps->perks & (PERK_EXTRA_AMMO | PERK_ENDURANCE)) != 0 &&
        (weapDef->inventoryType == WEAPINVENTORY_PRIMARY || weapDef->inventoryType == WEAPINVENTORY_SIDEARM) &&
        weapDef->iClipSize > 0)
        maxAmmo += weapDef->iClipSize;
    return maxAmmo;
}

// The ammunition of all weapons that he has under one shared cap; each kind counts once.
static int32_t BG_GetSharedAmmo(const playerState_t *ps, int32_t sharedCap)
{
    bool clipCounted[MAX_WEAPONS] = {};
    bool ammoCounted[MAX_WEAPONS] = {};
    int32_t total = 0;
    for (int32_t i = 1; i < BG_GetNumWeapons(); ++i)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef(i);
        if (!BG_HasWeapon(ps, i) || weapDef->iSharedAmmoCapIndex != sharedCap)
            continue;
        bool *const counted = weapDef->bClipOnly ? &clipCounted[weapDef->iClipIndex]
                                                 : &ammoCounted[weapDef->iAmmoIndex];
        if (*counted)
            continue;
        *counted = true;
        total += weapDef->bClipOnly ? ps->ammoclip[weapDef->iClipIndex] : ps->ammo[weapDef->iAmmoIndex];
    }
    return total;
}

// jb_mp_s: 0x1021B370
int32_t BG_GetTotalAmmoReserve(const playerState_t *ps, int32_t weaponIndex)
{
    const WeaponDef *const weapDef = BG_GetWeaponDef(weaponIndex);
    if (weapDef->iSharedAmmoCapIndex >= 0)
        return BG_GetSharedAmmo(ps, weapDef->iSharedAmmoCapIndex);
    return weapDef->bClipOnly ? ps->ammoclip[weapDef->iClipIndex] : ps->ammo[weapDef->iAmmoIndex];
}

// jb_mp_s: 0x1021B4A0
int32_t BG_GetMaxPickupableAmmo(const playerState_t *ps, int32_t weaponIndex)
{
    const WeaponDef *const weapDef = BG_GetWeaponDef(weaponIndex);
    if (weapDef->iSharedAmmoCapIndex >= 0)
        return weapDef->iSharedAmmoCap - BG_GetSharedAmmo(ps, weapDef->iSharedAmmoCapIndex);
    if (weapDef->bClipOnly)
        return weapDef->iClipSize - ps->ammoclip[weapDef->iClipIndex];
    return BG_GetMaxAmmoForWeaponDef(ps, weapDef) - ps->ammo[weapDef->iAmmoIndex];
}

static void BG_TakeWeapon(playerState_t *ps, int32_t weaponIndex, bool takeAwayAmmo)
{
    ps->weapons[weaponIndex >> 5] &= ~(1u << (weaponIndex & 31));
    if (!takeAwayAmmo)
        return;
    const WeaponDef *const weapDef = BG_GetWeaponDef(weaponIndex);
    ps->ammo[weapDef->iAmmoIndex] = 0;
    ps->ammoclip[weapDef->iClipIndex] = 0;
}

// jb_mp_s: 0x1021B5E0. With its alternate and silenced versions.
bool BG_TakePlayerWeapon(playerState_t *ps, int32_t weaponIndex, bool takeAwayAmmo)
{
    if (!BG_HasWeapon(ps, weaponIndex))
        return false;
    BG_TakeWeapon(ps, weaponIndex, takeAwayAmmo);
    const WeaponDef *const weapDef = BG_GetWeaponDef(weaponIndex);
    for (int32_t i = weapDef->altWeaponIndex; i && BG_HasWeapon(ps, i); i = BG_GetWeaponDef(i)->altWeaponIndex)
        BG_TakeWeapon(ps, i, takeAwayAmmo);
    for (int32_t i = weapDef->silencerWeaponIndex; i && BG_HasWeapon(ps, i);
         i = BG_GetWeaponDef(i)->silencerWeaponIndex)
        BG_TakeWeapon(ps, i, takeAwayAmmo);
    if (weaponIndex == ps->weapon)
        ps->weapon = 0;
    return true;
}

// jb_mp_s: 0x1020EDA0. Whether he can take ammunition for any weapon with the same kind.
static bool BG_CanTakeAmmo(const playerState_t *ps, int32_t weaponIndex)
{
    const WeaponDef *const weapDef = BG_GetWeaponDef(weaponIndex);
    if (!weapDef->szAmmoName || !*weapDef->szAmmoName)
        return true;
    for (int32_t i = 1; i < BG_GetNumWeapons(); ++i)
    {
        if (BG_GetWeaponDef(i)->iAmmoIndex == weapDef->iAmmoIndex && BG_GetMaxPickupableAmmo(ps, i) > 0)
            return true;
    }
    return false;
}

// jb_mp_s: 0x10210360
bool BG_CanItemBeGrabbed(const entityState_t *item, const playerState_t *ps, bool touched)
{
    const int32_t weapon = item->index;
    if (weapon < 1 || weapon >= MAX_WEAPONS)
        BG_Error("BG_CanItemBeGrabbed: index out of range (index is %i, eType is %i)", weapon, item->eType);
    if (item->clientNum == ps->clientNum || (ps->pm_flags & PMF_VEHICLE_ATTACHED) != 0)
        return false;
    const WeaponDef *const weapDef = BG_GetWeaponDef(weapon);
    const bool isOffhand = weapDef->inventoryType == WEAPINVENTORY_OFFHAND;
    if (item->eType == ET_MISSILE && isOffhand)
        return true;
    if (!BG_HasWeapon(ps, weapon) && !isOffhand)
    {
        if (BG_PlayerHasCompatibleWeapon(ps, weapon) || !BG_PlayerWeaponsFull(ps, weapon))
            return true;
        if (touched)
            return false;
    }
    return BG_CanTakeAmmo(ps, weapon);
}

// jb_mp_s: 0x1021A950
bool BG_SetFireType(playerState_t *ps, uint32_t fireType)
{
    const WeaponDef *const weapDef = BG_GetWeaponDef(ps->weapon);
    if (fireType >= WEAPON_FIRETYPECOUNT)
        BG_Error("Bad Fire Type.\n");
    if (weapDef->weapClass == WEAPCLASS_PHONE || weapDef->weapClass == WEAPCLASS_UNARMED)
        return false;
    const int32_t hasFireType[WEAPON_FIRETYPECOUNT] = { weapDef->bFireTypeFullAuto, weapDef->bFireTypeSingleShot,
        weapDef->bFireTypeBurst2, weapDef->bFireTypeBurst3, weapDef->bFireTypeBurst4 };
    if (!hasFireType[fireType])
        return false;

    ps->curFireType = (int32_t)fireType;
    const uint8_t stored = (uint8_t)(fireType + 1);
    if (ps->weaponFireType[ps->weapon] && ps->weaponFireType[ps->weapon] != stored)
        BG_AddEvent(ps, EV_WEAPON_ALT, 0);
    ps->weaponFireType[ps->weapon] = stored;
    if (weapDef->silencerWeaponIndex)
        ps->weaponFireType[weapDef->silencerWeaponIndex] = stored;
    return true;
}

// jb_mp_s: 0x1021B0F0
void BG_GetSpreadForWeapon(const playerState_t *ps, const WeaponDef *weapDef, float *minSpread, float *maxSpread)
{
    const bool inCover = (ps->coverState.flags & COVER_IN_COVER) != 0;
    if (ps->spreadOverrideState == SPREAD_OVERRIDE_ENABLED)
    {
        *minSpread = (float)ps->spreadOverride;
        *maxSpread = *minSpread;
    }
    else if (!inCover)
    {
        const float standFrac = ClampFloat((float)((ps->viewHeightCurrent - 40.0) / 20.0), 0.0f, 1.0f);
        *minSpread = (float)(((double)weapDef->fHipSpreadStandMin - weapDef->fHipSpreadDuckedMin) * standFrac +
            weapDef->fHipSpreadDuckedMin);
        *maxSpread = (float)(((double)weapDef->hipSpreadStandMax - weapDef->hipSpreadDuckedMax) * standFrac +
            weapDef->hipSpreadDuckedMax);
    }
    else
    {
        // unknown_7A4 is the least spread in cover: aimed, and from the hip
        *minSpread = weapDef->unknown_7A4[ps->fWeaponPosFrac == 1.0f ? 0 : 1];
        *maxSpread = weapDef->hipSpreadCoverMax;
    }
    if (ps->spreadOverrideState == SPREAD_OVERRIDE_RESETTING)
        *maxSpread = (float)ps->spreadOverride;

    const auto scaleSpread = [&](float scale) {
        *minSpread = scale * *minSpread;
        *maxSpread = scale * *maxSpread;
    };
    if ((ps->perks & PERK_BLIND_FIRE_ACCURACY) != 0 && (ps->coverState.flags & 0x10000000) != 0)
        scaleSpread(bgv.perk_blindFoldScale.value);
    else if ((ps->perks & PERK_HIP_FIRE_ACCURACY) != 0)
        scaleSpread(bgv.perk_hipFireScale.value);
    if ((ps->perks & PERK_WEAP_SPREAD) != 0)
        scaleSpread(bgv.perk_weapSpreadMultiplier.value);
    if ((ps->perks & PERK_STABILITY) != 0 && inCover && (ps->pm_flags & PMF_SIGHT_AIMING) != 0 &&
        ps->fWeaponPosFrac == 1.0f)
        scaleSpread(bgv.perk_weapSpreadStability.value);
    if ((ps->perks & PERK_GLOVES) != 0 && weapDef->weapClass == WEAPCLASS_PISTOL)
        scaleSpread(bgv.perk_weapSpreadGloves.value);
}

static float RandomBetween(float min, float max)
{
    const float frac = (float)((float)std::rand() * 0.000030517578125);
    return (float)(((double)max - min) * frac + min);
}

// jb_mp_s: 0x10219C00. Uses rand, like the DLL.
void BG_WeaponFireRecoil(const playerState_t *ps, float *kickAVel, float *viewKick)
{
    const WeaponDef *const weapDef = BG_GetWeaponDef(BG_GetViewmodelWeaponIndex(ps));
    const bool ads = ps->fWeaponPosFrac == 1.0f;
    const bool inCover = (ps->coverState.flags & COVER_IN_COVER) != 0;
    double scale = 1.0;
    if (ps->weaponRestrictKickTime > 0)
        scale = (float)((ads ? weapDef->adsGunKickReducedKickPercent : weapDef->hipGunKickReducedKickPercent) *
            0.009999999776482582);

    float pitch;
    float yaw;
    if (inCover && ads)
    {
        pitch = RandomBetween(weapDef->fCoverAdsViewKickPitchMin, weapDef->fCoverAdsViewKickPitchMax);
        yaw = RandomBetween(weapDef->fCoverAdsViewKickYawMin, weapDef->fCoverAdsViewKickYawMax);
    }
    else if (inCover)
    {
        pitch = RandomBetween(weapDef->fCoverHipViewKickPitchMin, weapDef->fCoverHipViewKickPitchMax);
        yaw = RandomBetween(weapDef->fCoverHipViewKickYawMin, weapDef->fCoverHipViewKickYawMax);
    }
    else if (ads)
    {
        pitch = RandomBetween(weapDef->fAdsViewKickPitchMin, weapDef->fAdsViewKickPitchMax);
        yaw = RandomBetween(weapDef->fAdsViewKickYawMin, weapDef->fAdsViewKickYawMax);
    }
    else
    {
        pitch = RandomBetween(weapDef->fHipViewKickPitchMin, weapDef->fHipViewKickPitchMax);
        yaw = RandomBetween(weapDef->fHipViewKickYawMin, weapDef->fHipViewKickYawMax);
    }
    viewKick[YAW] = (float)(yaw * scale);
    viewKick[ROLL] = viewKick[YAW] * -0.5f;
    viewKick[PITCH] = -(float)(pitch * scale);

    if (ps->fWeaponPosFrac > 0.0f)
    {
        pitch = RandomBetween(weapDef->fAdsGunKickPitchMin, weapDef->fAdsGunKickPitchMax);
        yaw = RandomBetween(weapDef->fAdsGunKickYawMin, weapDef->fAdsGunKickYawMax);
    }
    else
    {
        pitch = RandomBetween(weapDef->fHipGunKickPitchMin, weapDef->fHipGunKickPitchMax);
        yaw = RandomBetween(weapDef->fHipGunKickYawMin, weapDef->fHipGunKickYawMax);
    }
    const double recoil = BG_GetPlayerRecoilMultiplier(ps);
    kickAVel[PITCH] = (float)(recoil * (float)(pitch * scale) + kickAVel[PITCH]);
    kickAVel[YAW] = (float)(recoil * (float)(yaw * scale) + kickAVel[YAW]);
}

// jb_mp_s: 0x1021C8C0. The names of the ads sway fields in load_weapon.h are one field off: the DLL blends
// swayMaxAngle (0x468) with 0x488, which is called adsSwayLerpSpeed there, and so on up to unknown_49C. The code
// goes by the offsets.
void BG_CalculateWeaponMovement_Sway(const playerState_t *ps, int32_t frametime, float *lastViewAngles, float *swayOfs,
    float *swayAngles, float scale)
{
    if (!frametime)
        return;
    const WeaponDef *const weapDef = BG_GetWeaponDef(BG_GetViewmodelWeaponIndex(ps));
    if (weapDef->aimDownSight && ps->fWeaponPosFrac > 0.0f && weapDef->overlayReticle)
        return;
    const double ads = weapDef->aimDownSight ? ps->fWeaponPosFrac : 0.0;
    const auto blend = [ads](float hip, float sight) { return (float)(((double)sight - hip) * ads + hip); };
    const float seconds = (float)((float)frametime * 0.001000000047497451);
    const float maxAngle = blend(weapDef->swayMaxAngle, weapDef->adsSwayLerpSpeed);
    const float lerpSpeed = blend(weapDef->swayLerpSpeed, weapDef->adsSwayPitchScale);
    const float pitchScale = blend(weapDef->swayPitchScale, weapDef->adsSwayYawScale) * scale;
    const float yawScale = blend(weapDef->swayYawScale, weapDef->adsSwayHorizScale) * scale;
    const float horizScale = blend(weapDef->swayHorizScale, weapDef->adsSwayVertScale) * scale;
    const float vertScale = blend(weapDef->swayVertScale, weapDef->unknown_49C) * scale;

    // Per frame of a sixtieth of a second
    const float perFrame = (float)(1.0 / (seconds * 60.0));
    const float pitch = ClampFloat(perFrame * AngleSubtract(ps->viewangles[PITCH], lastViewAngles[PITCH]), -maxAngle,
        maxAngle);
    const float yaw = ClampFloat(perFrame * AngleSubtract(ps->viewangles[YAW], lastViewAngles[YAW]), -maxAngle,
        maxAngle);
    swayOfs[1] = DiffTrack(yaw * horizScale, swayOfs[1], lerpSpeed, seconds);
    swayOfs[2] = DiffTrack(pitch * vertScale, swayOfs[2], lerpSpeed, seconds);
    swayAngles[PITCH] = DiffTrackAngleLerp(pitch * pitchScale, swayAngles[PITCH], lerpSpeed, seconds);
    swayAngles[YAW] = DiffTrackAngleLerp(yaw * yawScale, swayAngles[YAW], lerpSpeed, seconds);
    Vec3Copy(ps->viewangles, lastViewAngles);
}

// jb_mp_s: 0x10220940
bool BG_GrenadeMovingAway(const float *playerOrigin, const float *grenadeOrigin, const trajectory_t *tr, int32_t time,
    float distance)
{
    float velocity[3];
    BG_EvaluateTrajectoryDelta(tr, time, velocity);
    if (velocity[2] > 0.0f && distance > 60.0f)
        return true;
    const float away = (float)(((double)grenadeOrigin[0] - playerOrigin[0]) * velocity[0] +
        ((double)grenadeOrigin[1] - playerOrigin[1]) * velocity[1]);
    return away > 0.0f && Vec2Dot(velocity, velocity) > 10000.0f;
}

// ---- bullets ----

// The same numbers as on the client, from the time of the shot. jb_mp_s: 0x101572F0, 0x10296C80
static float BG_random(int32_t *seed)
{
    const auto next = [](int32_t value) {
        const int32_t result = (int32_t)(16807u * (uint32_t)value - 0x7FFFFFFFu * (uint32_t)(value / 127773));
        return result < 0 ? (int32_t)((uint32_t)result + 0x7FFFFFFFu) : result;
    };
    int32_t table[32];
    int32_t value = (int32_t)(0u - (uint32_t)*seed);
    for (int32_t i = 39; i >= 0; --i)
    {
        value = next(value);
        if (i < 32)
            table[i] = value;
    }
    *seed = next(value);
    const double result = (double)table[(uint32_t)table[0] / 0x4000000] * 4.656612875245797e-10;
    return (float)std::min(result, 0.99999988);
}

// jb_mp_s: 0x102974D0
void BG_SetBulletEndpos(BulletFireParams *bp, int32_t seed, float spread, const float *forward, const float *right,
    const float *up, float range)
{
    const float radians = (float)((double)spread * 0.01745329238474369);
    const float endSpread = (float)std::tan((double)radians) * range;
    const float angle = (float)((double)(BG_random(&seed) * 360.0f) * 0.01745329238474369);
    const float distance = BG_random(&seed);
    const float x = (float)std::cos((double)angle) * distance;
    const float y = (float)std::sin((double)angle) * distance;
    Vec3Mad(bp->start, range, forward, bp->end);
    Vec3Mad(bp->end, x * endSpread, right, bp->end);
    Vec3Mad(bp->end, y * endSpread, up, bp->end);
    Vec3Sub(bp->end, bp->start, bp->dir);
    Vec3Normalize(bp->dir);
}

// jb_mp_s: 0x1021A790
bool BG_AdvanceTrace(BulletFireParams *bp, const trace_t &trace, const float *hitPos, float distance)
{
    bp->ignoreEntIndex = trace.hitType == TRACE_HITTYPE_NONE ? ENTITYNUM_NONE
        : trace.hitType == TRACE_HITTYPE_ENTITY              ? trace.hitId
                                                             : ENTITYNUM_WORLD;
    if (bp->ignoreEntIndex != ENTITYNUM_WORLD || distance <= 0.0f)
    {
        Vec3Copy(hitPos, bp->start);
        return true;
    }
    const float dot = -Vec3Dot(bp->dir, trace.normal);
    if (dot < 0.125f)
    {
        Vec3Mad(hitPos, distance * 8.0f, bp->dir, bp->start);
        return false;
    }
    Vec3Mad(hitPos, distance / dot, bp->dir, bp->start);
    return true;
}

} // namespace qos
