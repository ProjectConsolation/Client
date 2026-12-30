#include "g_dvars.h"
#include "g_local.h"

#include "bgame/bg_math.h"
#include "bgame/bg_playertypes.h"
#include "bgame/bg_weapons.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace qos
{

using namespace bg_math;

constexpr uint32_t MASK_MELEE = 0x2806891;
constexpr int32_t LAST_BASIC_PLAYER_TYPE = 2; // heroes and villains are above

// ---- the table ----

// jb_mp_s: 0x10181EF0
void G_SetupWeaponDef()
{
    G_Printf("----------------------\n");
    G_Printf("Game: G_SetupWeaponDef\n");
    if (BG_TakeWeaponTable(WEAPON_TABLE_SERVER))
    {
        ClearRegisteredItems();
        G_GetWeaponIndexForName("defaultweapon_mp");
    }
    G_Printf("----------------------\n");
}

// A weapon is new: the clients must know it, and its models need config strings. jb_mp_s: 0x10179A60
void G_RegisterWeapon(int32_t weapon)
{
    // The numbers of the hints are kept in the asset, as in the DLL.
    WeaponDef *const weapDef = const_cast<WeaponDef *>(gi.getWeaponDef(weapon));
    RegisterItem(weapon);
    const auto registerHint = [](const char *text, int32_t *index) {
        if (!text || !*text)
            return;
        *index = G_GetHintStringIndex(text);
        if (*index < 0)
            G_Error("\x15Too many different hintstring values on weapons. Max allowed is %i different strings",
                (int32_t)CS_HINT_STRINGS_COUNT);
    };
    registerHint(weapDef->szUseHintString, &weapDef->iUseHintStringIndex);
    registerHint(weapDef->dropHintString, &weapDef->dropHintStringIndex);
    if (weapDef->worldModel)
        G_ModelIndex(weapDef->worldModel->name);
    if (weapDef->projectileModel)
        G_ModelIndex(weapDef->projectileModel->name);
    for (const XModel *const model : weapDef->attachModel)
    {
        if (model)
            G_ModelIndex(model->name);
    }
    if (weapDef->rocketModel)
        G_ModelIndex(weapDef->rocketModel->name);
}

// New weapons can only be loaded until the first frame.
int32_t G_GetWeaponIndexForName(const char *name)
{
    return gi.getWeaponIndexForName(name, level.initializing != 0);
}

// ---- the weapons on the body ----

static bool Weapon_IsHeldOnHip(const WeaponDef *weapDef)
{
    return weapDef->inventoryType == WEAPINVENTORY_SIDEARM || weapDef->weapClass == WEAPCLASS_PISTOL;
}

static bool Weapon_IsHeldOnShoulder(const WeaponDef *weapDef)
{
    return weapDef->weapClass != WEAPCLASS_PISTOL && weapDef->inventoryType == WEAPINVENTORY_PRIMARY;
}

// Runs func(model, tag) for everything that is fixed to the model of a weapon. false: one of them did not work.
template <typename Function>
static bool ForEachWeaponAttachment(const WeaponDef *weapDef, Function func)
{
    bool complete = true;
    for (int32_t i = 0; i < WEAPON_ATTACHMENT_COUNT; ++i)
    {
        if (weapDef->attachModel[i] && !func(weapDef->attachModel[i]->name, weapDef->szAttachTag[i]))
            complete = false;
    }
    if (!weapDef->rocketModel)
        return complete;
    // The rounds in the cylinder, or the rocket.
    if (weapDef->szBulletTagFormat && *weapDef->szBulletTagFormat)
    {
        for (int32_t i = 0; i < weapDef->iClipSize; ++i)
        {
            char tag[64];
            snprintf(tag, sizeof(tag), weapDef->szBulletTagFormat, i + 1);
            if (!func(weapDef->rocketModel->name, tag))
                complete = false;
        }
    }
    if (weapDef->szRocketTag && *weapDef->szRocketTag && !func(weapDef->rocketModel->name, weapDef->szRocketTag))
        complete = false;
    return complete;
}

// jb_mp_s: 0x101912C0
static bool G_DetachWeaponModel(gentity_t *ent, int32_t weapon, const char *tagName)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    const bool complete = ForEachWeaponAttachment(weapDef, [ent](const char *model, const char *tag) {
        return G_EntDetach(ent, model, SL_GetLowercaseString(tag, 0), false);
    });
    return weapDef->worldModel && G_EntDetach(ent, weapDef->worldModel->name, SL_FindString(tagName), true) && complete;
}

// jb_mp_s: 0x101914A0
static bool G_AttachWeaponModel(gentity_t *ent, int32_t weapon, const char *tagName)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    if (!weapDef->worldModel || !G_EntAttach(ent, weapDef->worldModel->name, SL_FindString(tagName), true, false))
        return false;
    if (!ForEachWeaponAttachment(weapDef, [ent](const char *model, const char *tag) {
            return G_EntAttach(ent, model, SL_GetLowercaseString(tag, 0), true, false);
        }))
        return false;
    G_DObjUpdate(ent);
    return true;
}

// jb_mp_s: 0x101916F0
static void G_SetStowedWeapon(gentity_t *ent, int32_t *stowed, const char *tagName, int32_t weapon)
{
    if (*stowed == weapon)
        return;
    if (*stowed)
        G_DetachWeaponModel(ent, *stowed, tagName);
    if (weapon && G_AttachWeaponModel(ent, weapon, tagName))
        *stowed = weapon;
}

static void Weapon_Stow(gentity_t *ent, int32_t weapon)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    if (Weapon_IsHeldOnShoulder(weapDef))
        G_SetStowedWeapon(ent, &ent->client->stowedShoulderWeapon, "tag_weapon_shoulder", weapon);
    else if (Weapon_IsHeldOnHip(weapDef))
        G_SetStowedWeapon(ent, &ent->client->stowedHipWeapon, "tag_weapon_hip", weapon);
}

// He got a weapon that he does not take in his hands. jb_mp_s: 0x101828B0
void Weapon_AttachToBody(gentity_t *ent, int32_t weapon)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    if (weapDef->weapClass >= WEAPCLASS_TURRET && weapDef->weapClass <= WEAPCLASS_PHONE)
        return;
    if (gi.getWeaponDef(ent->client->ps.weapon)->gunXModel != weapDef->gunXModel)
        Weapon_Stow(ent, weapon);
}

// The old weapon goes to its place on the body, the new one leaves it. jb_mp_s: 0x10182780
void Weapon_Changed(playerState_t *ps, int32_t oldWeapon, int32_t newWeapon)
{
    const WeaponDef *const newDef = gi.getWeaponDef(newWeapon);
    if (gi.getWeaponDef(oldWeapon)->gunXModel == newDef->gunXModel)
        return;
    gentity_t *const ent = &g_entities[ps->clientNum];
    if (oldWeapon)
        Weapon_Stow(ent, oldWeapon);
    if (!newWeapon)
        return;
    int32_t *stowed;
    const char *tagName;
    if (Weapon_IsHeldOnShoulder(newDef))
    {
        stowed = &ent->client->stowedShoulderWeapon;
        tagName = "tag_weapon_shoulder";
    }
    else if (Weapon_IsHeldOnHip(newDef))
    {
        stowed = &ent->client->stowedHipWeapon;
        tagName = "tag_weapon_hip";
    }
    else
    {
        return;
    }
    if (*stowed && gi.getWeaponDef(*stowed)->gunXModel == newDef->gunXModel && G_DetachWeaponModel(ent, *stowed, tagName))
        *stowed = 0;
}

// ---- giving ----

// jb_mp_s: 0x10181320
void G_SelectWeaponIndex(int32_t clientNum, int32_t weapon)
{
    gi.sendServerCommand(clientNum, G_CMD_RELIABLE, va("%c %i", 'a', weapon));
}

// jb_mp_s: 0x10181300
static void G_SelectOffhandWeaponIndex(int32_t clientNum, int32_t weapon)
{
    gi.sendServerCommand(clientNum, G_CMD_RELIABLE, va("%c %i", 'C', weapon));
}

static void SetWeaponBit(uint32_t *bits, int32_t weapon)
{
    bits[weapon >> 5] |= 1u << (weapon & 31);
}

static void ClearWeaponBit(uint32_t *bits, int32_t weapon)
{
    bits[weapon >> 5] &= ~(1u << (weapon & 31));
}

// false: he has it, or may not have it. jb_mp_s: 0x10182BA0
bool G_GivePlayerWeapon(playerState_t *ps, int32_t weapon)
{
    if (BG_HasWeapon(ps, weapon))
        return false;
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    if (weapDef->weapClass == WEAPCLASS_TURRET || weapDef->weapClass == WEAPCLASS_NON_PLAYER)
        return false;
    if (!weapDef->gunXModel)
    {
        G_Printf("G_GivePlayerWeapon: Cannot give player weapon %s: no gunXModel\n", weapDef->szInternalName);
        return false;
    }
    if ((weapDef->inventoryType == WEAPINVENTORY_ITEM && ps->curPlayerType <= LAST_BASIC_PLAYER_TYPE)
        || level.clientIsSpawning)
        return false;

    SetWeaponBit(ps->weapons, weapon);
    ClearWeaponBit(ps->weaponrechamber, weapon);
    ClearWeaponBit(ps->weaponold, weapon);
    Weapon_AttachToBody(&g_entities[ps->clientNum], weapon);
    if (weapDef->weapClass == WEAPCLASS_ITEM || weapDef->weapClass == WEAPCLASS_PHONE
        || weapDef->weapClass == WEAPCLASS_TASER)
        return true;

    if (weapDef->inventoryType == WEAPINVENTORY_OFFHAND)
    {
        if (!ps->offHandIndex)
        {
            ps->offHandIndex = weapon;
        }
        else
        {
            if (BG_WeaponAmmo(ps, ps->offHandIndex) > 0 || ps->throwBackGrenadeOwner != ENTITYNUM_NONE)
                return true;
            const int32_t available = BG_GetFirstAvailableOffhand(ps);
            ps->offHandIndex = available ? available : weapon;
        }
        G_SelectOffhandWeaponIndex(ps->clientNum, ps->offHandIndex);
        return true;
    }

    if (ps->curPlayerType > LAST_BASIC_PLAYER_TYPE)
    {
        for (int32_t alt = (int32_t)weapDef->altWeaponIndex; alt && !BG_HasWeapon(ps, alt);
             alt = (int32_t)gi.getWeaponDef(alt)->altWeaponIndex)
        {
            SetWeaponBit(ps->weapons, alt);
            ClearWeaponBit(ps->weaponrechamber, weapon);
        }
    }
    if (weapDef->silenced && weapDef->silencerWeaponIndex)
        SetWeaponBit(ps->weapons, (int32_t)weapDef->silencerWeaponIndex);
    return true;
}

// ---- where a shot starts ----

// jb_mp_s: 0x10181340
void CalcMuzzlePoints(const gentity_t *ent, weaponParms_t *wp)
{
    const gclient_t *const client = ent->client;
    const playerState_t &ps = client->ps;
    const bool inCover = (ps.coverState.flags & COVER_IN_COVER) != 0;
    float angles[3];
    Vec3Copy(ps.viewangles, angles);
    if (inCover)
    {
        angles[0] = client->fGunPitch;
        angles[1] = client->fGunYaw;
    }
    AngleVectors(angles, wp->forward, wp->right, wp->up);
    G_GetPlayerViewOrigin(&ps, wp->muzzleTrace);
    if (!inCover)
        return;
    // The camera stands behind him then.
    float anchor[3];
    gi.getCoverView(&ps, wp->forward, wp->right, wp->up, wp->muzzleTrace, anchor);
    const bool low = (ps.pm_flags & PMF_DUCKED) || (ps.coverState.flags & COVER_MUST_DUCK);
    const float back = (low ? cover_view_aim_cam_fwd_crch : cover_view_aim_cam_fwd_stnd).current.value;
    Vec3Mad(wp->muzzleTrace, -back, wp->forward, wp->muzzleTrace);
}

// ---- melee ----

// jb_mp_s: 0x101814A0
static bool Melee_Trace(gentity_t *ent, const weaponParms_t *wp, int32_t damage, float range, float width,
    float height, trace_t *results, float *hitPos)
{
    static const float offsets[5][2]
        = { { 0.0f, 0.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f }, { 1.0f, -1.0f }, { -1.0f, -1.0f } };
    const int32_t traceCount = width > 0.0f || height > 0.0f ? 5 : 1;
    const auto corner = [&](int32_t index, float *point) {
        Vec3Mad(wp->muzzleTrace, range, wp->forward, point);
        Vec3Mad(point, (double)(offsets[index][0] * width), wp->right, point);
        Vec3Mad(point, (double)(offsets[index][1] * height), wp->up, point);
    };
    float end[3];
    for (int32_t i = 0; i < traceCount; ++i)
    {
        corner(i, end);
        G_LocationalTrace(results, wp->muzzleTrace, end, ent->s.number, MASK_MELEE, bulletPriorityMap);
        Vec3Lerp(wp->muzzleTrace, end, results->fraction, hitPos);
        if (i == 0)
            G_CheckHitTriggerDamage(ent, wp->muzzleTrace, hitPos, damage, MOD_MELEE);
        if (!(results->surfaceFlags & SURF_NOIMPACT) && results->fraction != 1.0f)
            return true;
    }
    // Then along the upper and the lower side of the far end.
    for (int32_t i = 1; i + 1 < traceCount; i += 2)
    {
        float start[3];
        corner(i, start);
        corner(i + 1, end);
        G_LocationalTrace(results, start, end, ent->s.number, MASK_MELEE, bulletPriorityMap);
        Vec3Lerp(start, end, results->fraction, hitPos);
        if (!(results->surfaceFlags & SURF_NOIMPACT) && !results->startsolid && results->fraction != 1.0f)
            return true;
    }
    return false;
}

// jb_mp_s: 0x10182490
static void Weapon_Melee_internal(gentity_t *ent, const weaponParms_t *wp, float range, float width, float height)
{
    const int32_t damage = wp->weapDef->iMeleeDamage;
    trace_t trace;
    float hitPos[3];
    if (!Melee_Trace(ent, wp, damage, range, width, height, &trace, hitPos))
        return;
    const int32_t hitNum = trace.hitType == TRACE_HITTYPE_NONE ? ENTITYNUM_NONE
        : trace.hitType == TRACE_HITTYPE_ENTITY                ? trace.hitId
                                                               : ENTITYNUM_WORLD;
    gentity_t *const target = &g_entities[hitNum];
    if (ent->client && target->client)
        G_AddEvent(ent, EV_MELEE_BLOOD, 0);
    gentity_t *const effect = G_TempEntity(hitPos, target->client ? EV_MELEE_HIT : EV_MELEE_MISS);
    effect->s.attackerEntityNum = ent->client ? (uint16_t)ent->client->ps.clientNum : 0;
    effect->s.otherEntityNum = hitNum;
    effect->s.eventParm = DirToByte(trace.normal);
    effect->s.weapon = ent->s.weapon;
    if (target->s.eType == ET_VEHICLE || target->s.eType == ET_SCRIPTMOVER || hitNum == ENTITYNUM_WORLD
        || !target->takedamage)
        return;
    G_Damage(target, ent, ent, wp->forward, hitPos, damage + G_rand() % 5, 0, MOD_MELEE, -1,
        (hitLocation_t)trace.partGroup, trace.modelIndex, trace.partName, 0);
}

// jb_mp_s: 0x10182620
void FireWeaponMelee(gentity_t *ent, int32_t)
{
    const playerState_t &ps = ent->client->ps;
    if ((ps.eFlags & EF_TURRET_ACTIVE) && ent->active)
        return;
    weaponParms_t wp{};
    wp.weapon = ent->s.weapon;
    wp.weapDef = gi.getWeaponDef(ent->s.weapon);
    G_GetPlayerViewOrigin(&ps, wp.muzzleTrace);
    AngleVectors(ps.viewangles, wp.forward, wp.right, wp.up);
    Weapon_Melee_internal(
        ent, &wp, BG_GetPlayerMeleeRange(&ps), BG_GetPlayerMeleeWidth(&ps), BG_GetPlayerMeleeHeight(&ps));
}

// ---- grenades and rockets ----

// It keeps what the thrower's own speed adds along its way.
static void AddThrowerSpeed(gentity_t *projectile, const float *velocity, const gentity_t *thrower)
{
    float direction[3];
    Vec3NormalizeTo(velocity, direction);
    const float speed = Vec3Dot(thrower->client->ps.velocity, direction);
    Vec3Mad(projectile->s.lerp.pos.trDelta, speed, direction, projectile->s.lerp.pos.trDelta);
}

// Thrown by hand. jb_mp_s: 0x10182160
static void Weapon_Throw_Grenade(gentity_t *ent, int32_t weapon, const weaponParms_t *wp)
{
    const WeaponDef *const weapDef = wp->weapDef;
    float velocity[3];
    Vec3Scale(wp->forward, (float)weapDef->iProjectileSpeed, velocity);
    velocity[2] += (float)weapDef->iProjectileSpeedUp;
    if (weapDef->iProjectileSpeedForward)
    {
        // The DLL takes the quick inverse root here, which is up to 0.2% off
        const float *const forward = wp->forward;
        const float lengthSq = (float)((double)forward[0] * forward[0] + (double)forward[1] * forward[1]);
        const double guess = std::bit_cast<float>(0x5F3759DF - (std::bit_cast<int32_t>(lengthSq) >> 1));
        const double scale = (1.5 - (double)(float)(lengthSq * 0.5) * guess * guess) * guess;
        velocity[0] = (float)((double)weapDef->iProjectileSpeedForward * (float)(forward[0] * scale) + velocity[0]);
        velocity[1] = (float)((double)(float)(forward[1] * scale) * weapDef->iProjectileSpeedForward + velocity[1]);
    }
    gentity_t *const grenade = G_FireGrenade(ent, wp->muzzleTrace, velocity, weapon, true,
        ent->client ? weapDef->fuseTime : weapDef->aiFuseTime);
    AddThrowerSpeed(grenade, velocity, ent);
    const playerState_t &ps = ent->client->ps;
    if (ps.throwBackGrenadeOwner == ENTITYNUM_NONE && !BG_WeaponAmmo(&ps, weapon))
        G_AddEvent(ent, EV_NOAMMO_GRENADE, 0);
}

// jb_mp_s: 0x10181F70
static void Weapon_GrenadeLauncher_Fire(gentity_t *ent, int32_t weapon, const weaponParms_t *wp)
{
    float velocity[3];
    Vec3Scale(wp->forward, (float)wp->weapDef->iProjectileSpeed, velocity);
    velocity[2] += (float)wp->weapDef->iProjectileSpeedUp;
    gentity_t *const grenade = G_FireGrenade(ent, wp->muzzleTrace, velocity, weapon, false, 0);
    grenade->flags |= FL_STABLE_MISSILES;
    AddThrowerSpeed(grenade, velocity, ent);
}

// jb_mp_s: 0x10181BE0
static void Weapon_RocketLauncher_Fire(gentity_t *ent, int32_t weapon, float spread, const weaponParms_t *wp,
    const float *inheritVelocity, gentity_t *target, const float *targetOffset)
{
    const float radius = (float)std::tan((double)spread * 0.01745329238474369) * 16.0f;
    const double angle = (double)(G_random() * 360.0f) * 0.01745329238474369;
    const float amount = G_random() * radius;
    float dir[3];
    Vec3Scale(wp->forward, 16.0f, dir);
    Vec3Mad(dir, std::cos(angle) * amount, wp->right, dir);
    Vec3Mad(dir, std::sin(angle) * amount, wp->up, dir);
    Vec3Normalize(dir);

    float start[3];
    if (ent->client && !(ent->client->ps.coverState.flags & COVER_IN_COVER))
        G_GetPlayerViewOrigin(&ent->client->ps, start);
    else
        Vec3Copy(wp->muzzleTrace, start);
    G_FireRocket(ent, weapon, start, dir, inheritVelocity, target, targetOffset);
    if (ent->client)
        Vec3Mad(ent->client->ps.velocity, -64.0, wp->forward, ent->client->ps.velocity);
}

// jb_mp_s: 0x10182730
void G_UseOffHand(gentity_t *ent)
{
    weaponParms_t wp{};
    wp.weapon = ent->client->ps.offHandIndex;
    wp.weapDef = gi.getWeaponDef(wp.weapon);
    CalcMuzzlePoints(ent, &wp);
    Weapon_Throw_Grenade(ent, wp.weapon, &wp);
}

// ---- fire ----

// A weapon that is only its clip goes with the last shot. jb_mp_s: 0x101812A0
static void TakeEmptyWeapon(gentity_t *ent)
{
    playerState_t &ps = ent->client->ps;
    const WeaponDef *const weapDef = gi.getWeaponDef(ps.weapon);
    if (!weapDef->bClipOnly || ps.ammoclip[weapDef->iClipIndex] || ps.ammo[weapDef->iAmmoIndex]
        || weapDef->hasDetonator)
        return;
    gi.takePlayerWeapon(&ps, ps.weapon);
    G_AddEvent(ent, EV_NOAMMO, 0);
}

// jb_mp_s: 0x10182950
void FireWeapon(gentity_t *ent, int32_t gameTime)
{
    static const float noOffset[3]{};
    gclient_t *const client = ent->client;
    const playerState_t &ps = client->ps;
    if ((ps.eFlags & EF_TURRET_ACTIVE) && ent->active)
        return;
    weaponParms_t wp{};
    wp.weapon = ent->s.weapon;
    wp.weapDef = gi.getWeaponDef(ent->s.weapon);
    const WeaponDef *const weapDef = wp.weapDef;
    Scr_AddInt(weapDef->silenced);
    Scr_Notify(ent, SL_FindString("weapon_fired"), 1);
    if (weapDef->weapClass == WEAPCLASS_PHONE)
    {
        Scr_AddInt(ps.phoneMode);
        Scr_Notify(ent, SL_FindString("phone_activated"), 1);
    }
    CalcMuzzlePoints(ent, &wp);

    float minSpread;
    float maxSpread;
    gi.getSpreadForWeapon(&ps, weapDef, &minSpread, &maxSpread);
    if (!(ps.coverState.flags & COVER_IN_COVER) && ps.fWeaponPosFrac == 1.0f)
        minSpread = weapDef->fAdsSpread;
    const float spread = (maxSpread - minSpread) * client->currentAimSpreadScale + minSpread;

    switch (weapDef->weapType)
    {
    case WEAPTYPE_BULLET:
        Bullet_Fire(ent, spread, &wp, ent, gameTime);
        break;
    case WEAPTYPE_GRENADE:
        Weapon_Throw_Grenade(ent, ent->s.weapon, &wp);
        break;
    case WEAPTYPE_PROJECTILE:
        if (weapDef->weapClass == WEAPCLASS_GRENADE)
            Weapon_GrenadeLauncher_Fire(ent, ent->s.weapon, &wp);
        else
            Weapon_RocketLauncher_Fire(ent, ent->s.weapon, 0.0f, &wp, noOffset, nullptr, noOffset);
        break;
    default:
        if (weapDef->weapClass != WEAPCLASS_PHONE)
            G_Error("\x15Unknown weapon type %i for %s\n", (int32_t)weapDef->weapType, weapDef->szInternalName);
        break;
    }
    TakeEmptyWeapon(ent);
}

} // namespace qos
