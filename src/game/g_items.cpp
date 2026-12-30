// Weapons that lie in the map. The original is game/g_items.cpp.

#include "g_dvars.h"
#include "g_local.h"

#include "bgame/bg_dvars.h"

#include "server/net_host.h"
#include "universal/snap_float.h"
#include "xanim/xanim_math.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace anim_math;

constexpr uint32_t MASK_ITEM = 0x491; // for an entity without a clip mask
constexpr uint32_t CONTENTS_ITEM = 0x407C0108;
constexpr int32_t SPAWNFLAG_SUSPENDED = 0x1;

enum perkBits_t : uint32_t
{
    PERK_EXTRA_AMMO = 0x40,
    PERK_MASSIVE_ARSENAL = 0x800,
    PERK_ENDURANCE = 0x2000000,
};

static bool s_itemRegistered[MAX_WEAPONS]; // 0x11A3FED0

static bool HasWeapon(const playerState_t &ps, int32_t weapon)
{
    return (ps.weapons[weapon >> 5] >> (weapon & 31) & 1) != 0;
}

// ---- registering ----

void ClearRegisteredItems()
{
    memset(s_itemRegistered, 0, sizeof(s_itemRegistered));
}

void RegisterItem(int32_t index)
{
    if (index <= 0 || index >= MAX_WEAPONS || s_itemRegistered[index])
        return;
    s_itemRegistered[index] = true;
    level.registerWeapons = 1;
    level.bRegisterItems = 1;
}

// A digit for every four items, the first of them in the lowest bit. jb_mp_s: 0x10179860
void SaveRegisteredItems()
{
    char string[MAX_WEAPONS / 4 + 1];
    level.bRegisterItems = 0;
    for (int32_t digit = 0; digit < MAX_WEAPONS / 4; ++digit)
    {
        int32_t bits = 0;
        for (int32_t bit = 0; bit < 4; ++bit)
            bits += s_itemRegistered[digit * 4 + bit] ? 1 << bit : 0;
        string[digit] = (char)(bits + (bits >= 10 ? 87 : 48));
    }
    string[MAX_WEAPONS / 4] = 0;
    gi.setConfigstring(CS_WEAPONS, string);
}

// The names of the weapons in the order of their numbers. jb_mp_s: 0x10179920
void SaveRegisteredWeapons()
{
    static char string[8192];
    size_t used = 0;
    level.registerWeapons = 0;
    string[0] = 0;
    for (int32_t weapon = 1; weapon < gi.getNumWeapons(); ++weapon)
    {
        const char *const name = gi.getWeaponDef(weapon)->szInternalName;
        const size_t length = strlen(name);
        if (used + length + 2 > sizeof(string))
            G_Error("SaveRegisteredWeapons: the names of the weapons are too long");
        if (used)
            string[used++] = ' ';
        memcpy(&string[used], name, length + 1);
        used += length;
    }
    gi.setConfigstring(CS_ITEMS, string);
}

// ---- ammo ----

// jb_mp_s: 0x1021A700
int32_t G_GetMaxAmmo(const playerState_t *ps, int32_t weapon)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    int32_t maxAmmo = weapDef->iMaxAmmo;
    if ((ps->perks & (PERK_EXTRA_AMMO | PERK_ENDURANCE))
        && (weapDef->inventoryType == WEAPINVENTORY_PRIMARY || weapDef->inventoryType == WEAPINVENTORY_SIDEARM)
        && weapDef->iClipSize > 0)
        maxAmmo += weapDef->iClipSize;
    return maxAmmo;
}

// Fills the clip from the stock. jb_mp_s: 0x10178650
static void Fill_Clip(playerState_t *ps, int32_t weapon)
{
    if (weapon <= 0 || weapon >= gi.getNumWeapons())
        return;
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    int32_t &clip = ps->ammoclip[weapDef->iClipIndex];
    int32_t &stock = ps->ammo[weapDef->iAmmoIndex];
    const int32_t moved = std::min(weapDef->iClipSize - clip, stock);
    stock -= moved;
    clip += moved;
    if (weapDef->szBulletTagFormat && weapDef->szBulletTagFormat[0])
    {
        for (int32_t round = 0; round < clip; ++round)
            ps->ammoshown[weapDef->iClipIndex] |= 1 << (round & 31);
    }
}

// Whether a weapon of the player fires the same ammo. jb_mp_s: 0x1021AAC0
static bool G_HasCompatibleWeapon(const playerState_t &ps, int32_t weapon)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    for (int32_t i = 1; i < gi.getNumWeapons(); ++i)
    {
        const WeaponDef *const other = gi.getWeaponDef(i);
        if (HasWeapon(ps, i) && other->iAmmoIndex == weapDef->iAmmoIndex && (other->enhanced || !weapDef->enhanced))
            return true;
    }
    return false;
}

// How much of it the player could take. jb_mp_s: 0x1017A990
int32_t Add_Ammo(gentity_t *ent, int32_t weapon, int32_t count, bool fillClip)
{
    playerState_t &ps = ent->client->ps;
    if (!HasWeapon(ps, weapon) && !G_HasCompatibleWeapon(ps, weapon))
        return 0;
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    int32_t &clip = ps.ammoclip[weapDef->iClipIndex];
    int32_t &stock = ps.ammo[weapDef->iAmmoIndex];
    const int32_t oldClip = clip;
    const int32_t oldStock = stock;
    stock += count;
    if (weapDef->bClipOnly)
        G_GivePlayerWeapon(&ps, weapon);
    if (fillClip || weapDef->bClipOnly)
        Fill_Clip(&ps, weapon);
    stock = weapDef->bClipOnly ? 0 : std::min(stock, G_GetMaxAmmo(&ps, weapon));
    clip = std::min(clip, weapDef->iClipSize);

    if (weapDef->iSharedAmmoCapIndex >= 0)
    {
        const int32_t room = gi.getMaxPickupableAmmo(&ps, weapon);
        if (room < 0 && weapDef->bClipOnly)
        {
            clip += room;
            if (clip <= 0)
            {
                gi.takePlayerWeapon(&ps, weapon);
                return 0;
            }
        }
        else if (room < 0)
        {
            stock = std::max(stock + room, 0);
        }
    }
    return stock + clip - oldClip - oldStock;
}

// jb_mp_s: 0x10161C40
void G_InitializeAmmo(gentity_t *ent, int32_t weapon, bool hadWeapon)
{
    playerState_t &ps = ent->client->ps;
    const int32_t first = weapon;
    int32_t left = gi.getNumWeapons();
    do
    {
        const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
        const int32_t missing = weapDef->iStartAmmo - ps.ammo[weapDef->iAmmoIndex];
        if (missing > 0)
            Add_Ammo(ent, weapon, missing, !hadWeapon);
        weapon = (int32_t)weapDef->altWeaponIndex;
        --left;
    } while (weapon && weapon != first && left >= 0 && HasWeapon(ps, weapon));
}

// ---- dropping ----

// What the player has goes with the weapon. The number of rounds. jb_mp_s: 0x101783E0
static int32_t G_SetItemAmmoFromPlayer(gentity_t *item, const gentity_t *player, int32_t weapon)
{
    const playerState_t &ps = player->client->ps;
    int32_t total = 0;
    for (item_ent_t &slot : item->item)
    {
        if (weapon <= 0)
            break;
        const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
        slot.index = weapon;
        slot.ammoCount = ps.ammo[weapDef->iAmmoIndex];
        slot.clipAmmoCount = ps.ammoclip[weapDef->iClipIndex];
        slot.fireType = ps.weaponFireType[weapon];
        total += slot.ammoCount + slot.clipAmmoCount;
        weapon = (int32_t)weapDef->altWeaponIndex;
    }
    return total;
}

// Weapons that always come with a full clip. jb_mp_s: 0x10178250
static bool G_HasFullClip(const WeaponDef *weapDef)
{
    static const char *const names[] = { "8cat_shanty", "hutchinsona3_white", "hutchinsona4_casino",
        "hutchinsona4_casino_s", "hutchinsona4_shanty", "hutchinsona4_shanty_s", "ltd22_barge", "ltd22_barge_s",
        "ltd22_opera", "ltd22_opera_s", "ltd22_scb", "ltd22_scb_s", "ltksm_get", "ltksm_siena", "ltksm_train",
        "dad_air", "dad_eco", "dad_sca", "dad_sink" };
    for (const char *const name : names)
    {
        if (strcmp(name, weapDef->szInternalName) == 0)
            return true;
    }
    return false;
}

// By chance, within the limits of the weapon. jb_mp_s: 0x101786E0
static int32_t G_SetItemRandomAmmo(gentity_t *item, int32_t weapon)
{
    int32_t total = 0;
    for (int32_t i = 0; i < 2 && weapon > 0; ++i)
    {
        const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
        if (weapDef->iSharedAmmoCapIndex && i)
            return total;
        const int32_t minimum = std::min(weapDef->iDropAmmoMin, weapDef->iDropAmmoMax);
        const int32_t maximum = std::max(weapDef->iDropAmmoMin, weapDef->iDropAmmoMax);
        int32_t stock = 0;
        int32_t clip = 0;
        if (!maximum && !minimum)
        {
            stock = SnapFloatToInt((float)(weapDef->iClipSize - 1) * ((G_random() + 1.0f) * 0.5f)) + 1;
            clip = SnapFloatToInt((G_random() * 0.5f + 0.25f) * (float)stock);
            stock -= clip;
        }
        else if (maximum >= 0)
        {
            stock = maximum == minimum ? minimum : minimum + rand() % (maximum - minimum);
            if (stock <= 0)
            {
                stock = 0;
            }
            else if (G_HasFullClip(weapDef))
            {
                clip = weapDef->iClipSize;
            }
            else
            {
                clip = weapDef->iClipSize ? rand() % weapDef->iClipSize : 0;
                clip = std::min(clip, stock);
                stock -= clip;
            }
        }
        item_ent_t &slot = item->item[i];
        slot.index = weapon;
        slot.ammoCount = stock;
        slot.clipAmmoCount = clip;
        total += stock + clip;
        weapon = (int32_t)weapDef->altWeaponIndex;
    }
    return total;
}

// A place in the list of dropped weapons. When it is full, the weapon that is farthest from all players goes.
// jb_mp_s: 0x10179150
static int32_t G_GetFreeCueSpot()
{
    const int32_t limit = std::min(g_maxDroppedWeapons.current.integer, MAX_WEAPON_CUES);
    float farthest = -1.0f;
    int32_t farthestIndex = 0;
    for (int32_t i = 0; i < limit; ++i)
    {
        const gentity_t *const cue = level.droppedWeaponCue[i];
        if (!cue)
            return i;
        float nearestPlayer = 9.9999803e11f;
        for (int32_t j = 0; j < level.maxclients; ++j)
        {
            const clientSession_t &sess = g_clients[j].sess;
            if (sess.connected != CON_CONNECTED || sess.sessionState != SESS_STATE_PLAYING)
                continue;
            float delta[3];
            Vec3Sub(cue->r.currentOrigin, g_entities[j].r.currentOrigin, delta);
            nearestPlayer = std::min(nearestPlayer, Vec3Dot(delta, delta));
        }
        if (nearestPlayer > farthest)
        {
            farthest = nearestPlayer;
            farthestIndex = i;
        }
    }
    if (level.droppedWeaponCue[farthestIndex])
        G_FreeEntity(level.droppedWeaponCue[farthestIndex]);
    level.droppedWeaponCue[farthestIndex] = nullptr;
    return farthestIndex;
}

static void G_InitItemEntity(gentity_t *ent, int32_t weapon)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    ent->s.eType = ET_ITEM;
    ent->s.index = weapon;
    ent->item[0].index = weapon;
    for (int32_t i = 0; i < 3; ++i)
    {
        ent->r.mins[i] = -1.0f;
        ent->r.maxs[i] = 1.0f;
    }
    ent->r.contents = CONTENTS_ITEM;
    if (weapDef->worldModel)
        G_SetModel(ent, weapDef->worldModel->name);
}

// jb_mp_s: 0x10179B90
static gentity_t *LaunchItem(int32_t weapon, const float *origin, const float *velocity, int32_t ownerNum)
{
    gentity_t *const dropped = G_Spawn();
    const int32_t cue = G_GetFreeCueSpot();
    level.droppedWeaponCue[cue] = dropped;
    G_InitItemEntity(dropped, weapon);
    const scrString_t classname = SL_GetLowercaseString(va("weapon_%s", gi.getWeaponDef(weapon)->szInternalName), 0);
    Scr_SetString(&dropped->classname, classname);
    SL_RemoveRefToString(classname); // the entity has a reference of its own
    dropped->s.clientNum = ownerNum; // he cannot take it back at once
    G_DObjUpdate(dropped);
    dropped->handler = ENT_HANDLER_DROPPED_ITEM;
    G_SetOrigin(dropped, origin);
    dropped->s.lerp.pos.trType = TR_GRAVITY;
    dropped->s.lerp.pos.trTime = level.time;
    Vec3Copy(velocity, dropped->s.lerp.apos.trDelta); // so in the DLL: not the fall gets it, but the turn
    dropped->flags = FL_DROPPED_ITEM;
    dropped->nextthink = level.time + 1000;
    SV_LinkEntity(dropped);
    return dropped;
}

// jb_mp_s: 0x1017A0A0
gentity_t *Drop_Item(gentity_t *ent, int32_t weapon)
{
    const float yaw = ent->r.currentAngles[1] * 0.017453292f;
    const float forward = g_dropForwardSpeed.current.value;
    const float horizontal = g_dropHorzSpeedRand.current.value;
    float velocity[3] = { std::cos(yaw) * forward, std::sin(yaw) * forward, 0.0f };
    velocity[2] += g_dropUpSpeedRand.current.value * G_crandom() + g_dropUpSpeedBase.current.value;
    velocity[0] += horizontal * G_crandom();
    velocity[1] += horizontal * G_crandom();
    const float origin[3] = { ent->r.currentOrigin[0], ent->r.currentOrigin[1],
        ent->r.currentOrigin[2] + (ent->r.maxs[2] - ent->r.mins[2]) * 0.5f };
    return LaunchItem(weapon, origin, velocity, ent->s.number);
}

// jb_mp_s: 0x1017A360
gentity_t *Drop_Weapon(gentity_t *ent, int32_t weapon, scrString_t tag)
{
    const WeaponDef *weapDef = gi.getWeaponDef(weapon);
    if (weapDef->inventoryType == WEAPINVENTORY_ALTMODE)
    {
        weapon = (int32_t)weapDef->altWeaponIndex;
        if (!weapon)
        {
            G_PrintWarning("Drop_Weapon(): Trying to drop alt-type weapon, \"%s\", but it has no corresponding "
                           "altWeapon set.\n",
                weapDef->szInternalName);
            return nullptr;
        }
        weapDef = gi.getWeaponDef(weapon);
    }
    if (ent->client)
    {
        playerState_t &ps = ent->client->ps;
        if (!HasWeapon(ps, weapon) || (weapDef->bClipOnly && !ps.ammoclip[weapDef->iClipIndex]))
        {
            gi.takePlayerWeapon(&ps, weapon);
            return nullptr;
        }
    }

    gentity_t *const item = Drop_Item(ent, weapon);
    int32_t rounds;
    if (ent->client)
    {
        rounds = G_SetItemAmmoFromPlayer(item, ent, weapon);
        gi.takePlayerWeapon(&ent->client->ps, weapon);
    }
    else
    {
        rounds = G_SetItemRandomAmmo(item, weapon);
    }
    if (!rounds)
        item->r.contents &= ~(uint32_t)CONTENTS_TRIGGER_USE;

    if (!tag)
        return item;
    float tagMat[4][3];
    if (G_DObjGetWorldTagMatrix(ent, tag, tagMat))
    {
        // Out of the hand, but not through a wall that the hand is in.
        float start[3];
        for (int32_t i = 0; i < 3; ++i)
            start[i] = ent->r.currentOrigin[i] + (ent->r.mins[i] + ent->r.maxs[i]) * 0.5f;
        trace_t trace;
        G_TraceCapsule(&trace, start, item->r.mins, item->r.maxs, tagMat[3], ent->s.number,
            item->clipmask ? (uint32_t)item->clipmask : MASK_ITEM);
        for (int32_t i = 0; i < 3; ++i)
            item->s.lerp.pos.trBase[i] = start[i] + (tagMat[3][i] - start[i]) * trace.fraction;
        Vec3Copy(item->s.lerp.pos.trBase, item->r.currentOrigin);
        item->s.lerp.pos.trTime = level.time;
    }
    // The DLL gets the angles of the tag too, but does not use them.
    G_SetAngle(item, ent->r.currentAngles);
    trajectory_t &apos = item->s.lerp.apos;
    apos.trType = item->s.lerp.pos.trType != TR_PHYSICS ? TR_LINEAR : TR_PHYSICS;
    apos.trTime = level.time;
    apos.trDelta[2] = G_crandom() * 60.0f;
    apos.trDelta[1] = G_crandom() * 40.0f;
    apos.trDelta[0] = G_crandom() * 50.0f;
    return item;
}

// ---- in the map ----

// jb_mp_s: 0x10179D10
void G_SpawnItem(gentity_t *ent, int32_t weapon)
{
    G_InitItemEntity(ent, weapon);
    G_SetItemRandomAmmo(ent, weapon);
    // SUQOS: DEVIATION - the DLL also puts the attachments of the weapon into attachModelNames. G_DObjUpdate adds
    // them to every item by itself, so they would only be there twice.
    G_DObjUpdate(ent);
    ent->flags |= FL_SUPPORTS_LINKTO;
    ent->s.clientNum = com_playerSlots;
    if (level.spawnVar.spawnVarsValid)
    {
        G_SetAngle(ent, ent->r.currentAngles);
        ent->nextthink = level.time + 100;
        ent->handler = ENT_HANDLER_ITEM_INIT;
        return;
    }
    ent->handler = ENT_HANDLER_ITEM;
    if (!(ent->spawnflags & SPAWNFLAG_SUSPENDED))
    {
        ent->s.groundEntityNum = ENTITYNUM_NONE;
        ent->r.currentAngles[2] += 90.0f;
    }
    G_SetAngle(ent, ent->r.currentAngles);
    G_SetOrigin(ent, ent->r.currentOrigin);
    SV_LinkEntity(ent);
}

// Lays the weapon on its side. jb_mp_s: 0x101788F0
void G_OrientItemToGround(gentity_t *ent, const float *normal)
{
    float viewAxis[3][3];
    AnglesToAxis(ent->r.currentAngles, viewAxis);
    const float *const forward = viewAxis[0];
    float axis[3][3];
    Vec3Copy(normal, axis[2]);
    axis[1][0] = normal[1] * forward[2] - normal[2] * forward[1];
    axis[1][1] = normal[2] * forward[0] - normal[0] * forward[2];
    axis[1][2] = normal[0] * forward[1] - normal[1] * forward[0];
    axis[0][0] = axis[1][1] * normal[2] - axis[1][2] * normal[1];
    axis[0][1] = axis[1][2] * normal[0] - axis[1][0] * normal[2];
    axis[0][2] = axis[1][0] * normal[1] - axis[1][1] * normal[0];
    float angles[3];
    G_AxisToAngles(axis, angles);
    if (ent->s.index)
        angles[2] += 90.0f;
    G_SetAngle(ent, angles);
}

static void LerpTrace(const float *start, const float *end, float fraction, float *out)
{
    for (int32_t i = 0; i < 3; ++i)
        out[i] = start[i] + (end[i] - start[i]) * fraction;
}

// Puts an item of the map on the ground. jb_mp_s: 0x10178BF0
void FinishSpawningItem(gentity_t *ent)
{
    ent->handler = ENT_HANDLER_ITEM;
    if (ent->spawnflags & SPAWNFLAG_SUSPENDED)
    {
        G_SetOrigin(ent, ent->r.currentOrigin);
        SV_LinkEntity(ent);
        return;
    }
    static constexpr float mins[3] = { -1.0f, -1.0f, -1.0f };
    static constexpr float maxs[3] = { 1.0f, 1.0f, 1.0f };
    const uint32_t mask = ent->clipmask ? (uint32_t)ent->clipmask : MASK_ITEM;
    float start[3];
    float end[3];
    trace_t trace;
    Vec3Copy(ent->r.currentOrigin, start);
    Vec3Copy(start, end);
    end[2] -= 4096.0f;
    G_TraceCapsule(&trace, start, mins, maxs, end, ent->s.number, mask);
    if (trace.startsolid)
    {
        start[2] -= 15.0f;
        G_TraceCapsule(&trace, start, mins, maxs, end, ent->s.number, mask);
        if (trace.startsolid)
        {
            G_Printf("FinishSpawningItem: %s startsolid at (%i %i %i)\n",
                ent->classname ? SL_ConvertToString(ent->classname) : "", (int32_t)ent->r.currentOrigin[0],
                (int32_t)ent->r.currentOrigin[1], (int32_t)ent->r.currentOrigin[2]);
            G_FreeEntity(ent);
            return;
        }
    }
    ent->s.groundEntityNum = Trace_GetEntityHitId(&trace);
    float origin[3];
    LerpTrace(start, end, trace.fraction, origin);
    G_SetOrigin(ent, origin);
    if (trace.fraction < 1.0f)
        G_OrientItemToGround(ent, trace.normal);
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x10178240
void DroppedItemClearOwner(gentity_t *ent)
{
    ent->s.clientNum = com_playerSlots;
}

// jb_mp_s: 0x101792D0
void G_RunItem(gentity_t *ent)
{
    trajectory_t &pos = ent->s.lerp.pos;
    // Without ground, or on something that moves, it falls.
    const int32_t ground = ent->s.groundEntityNum;
    if (ground == ENTITYNUM_NONE || g_entities[ground].s.lerp.pos.trType != TR_STATIONARY)
    {
        if (pos.trType == TR_PHYSICS)
            return;
        if (pos.trType != TR_GRAVITY && !(ent->spawnflags & SPAWNFLAG_SUSPENDED))
        {
            pos.trType = TR_GRAVITY;
            pos.trTime = level.time;
            Vec3Copy(ent->r.currentOrigin, pos.trBase);
            Vec3Clear(pos.trDelta);
        }
    }
    if (pos.trType == TR_STATIONARY || ent->tagInfo)
    {
        G_RunThink(ent);
        return;
    }

    const uint32_t mask = ent->clipmask ? (uint32_t)ent->clipmask : MASK_ITEM;
    float target[3];
    float move[3];
    gi.evaluateTrajectory(&pos, level.time + 50, target);
    Vec3Sub(target, ent->r.currentOrigin, move);
    if (Vec3Dot(move, move) < 0.1f)
        target[2] -= 1.0f;
    trace_t trace;
    G_TraceCapsule(&trace, ent->r.currentOrigin, ent->r.mins, ent->r.maxs, target, ent->r.ownerNum, mask);
    float place[3];
    if (trace.fraction >= 1.0f)
    {
        Vec3Copy(target, place);
    }
    else
    {
        LerpTrace(ent->r.currentOrigin, target, trace.fraction, place);
        if (!trace.startsolid && trace.fraction < 0.01f && trace.normal[2] < 0.5f)
        {
            // Along a steep wall.
            Vec3Sub(target, ent->r.currentOrigin, move);
            const float distance = 1.0f - Vec3Dot(trace.normal, move);
            for (int32_t i = 0; i < 3; ++i)
                target[i] += trace.normal[i] * distance;
            G_TraceCapsule(&trace, place, ent->r.mins, ent->r.maxs, target, ent->r.ownerNum, mask);
            float slid[3];
            LerpTrace(place, target, trace.fraction, slid);
            Vec3Copy(slid, place);
        }
        pos.trType = TR_LINEAR_STOP;
        pos.trTime = level.time;
        pos.trDuration = 50;
        Vec3Copy(ent->r.currentOrigin, pos.trBase);
        Vec3Sub(place, ent->r.currentOrigin, move);
        Vec3Scale(move, 20.0f, pos.trDelta);
    }
    Vec3Copy(place, ent->r.currentOrigin);
    SV_LinkEntity(ent);
    G_RunThink(ent);

    if (!ent->r.inuse || trace.fraction >= 0.01f)
        return;
    if (trace.normal[2] <= 0.0f)
    {
        G_FreeEntity(ent);
        return;
    }
    G_OrientItemToGround(ent, trace.normal);
    G_SetOrigin(ent, place);
    ent->s.groundEntityNum = Trace_GetEntityHitId(&trace);
    SV_LinkEntity(ent);
    Scr_Notify(ent, SL_FindString("movedone"), 0);
}

// ---- picking up ----

static bool G_IsGunInventoryType(weapInventoryType_t type)
{
    return type == WEAPINVENTORY_PRIMARY || type == WEAPINVENTORY_SIDEARM || type == WEAPINVENTORY_POWER;
}

// The weapons of a kind that take a place. jb_mp_s: 0x1021AB40
static int32_t G_CountWeapons(const playerState_t &ps, weapInventoryType_t type)
{
    const bool anyTwo = bgv.g_anyTwoWeapons.enabled && G_IsGunInventoryType(type);
    int32_t count = 0;
    for (int32_t i = 1; i < gi.getNumWeapons(); ++i)
    {
        const WeaponDef *const weapDef = gi.getWeaponDef(i);
        const bool typeMatches = anyTwo ? G_IsGunInventoryType(weapDef->inventoryType) : weapDef->inventoryType == type;
        if (!HasWeapon(ps, i) || !typeMatches || weapDef->weapClass == WEAPCLASS_UNARMED
            || weapDef->weapClass == WEAPCLASS_PHONE || weapDef->weapClass == WEAPCLASS_TASER)
            continue;
        // The version with a silencer and the one without count once.
        if (weapDef->silenced && weapDef->silencerWeaponIndex && HasWeapon(ps, (int32_t)weapDef->silencerWeaponIndex))
            continue;
        ++count;
    }
    if (anyTwo)
        return count < 2 ? 0 : 999;
    return count;
}

static bool G_HasWeaponOfType(const playerState_t &ps, weapInventoryType_t type) // jb_mp_s: 0x1021AA60
{
    for (int32_t i = 1; i < gi.getNumWeapons(); ++i)
    {
        if (HasWeapon(ps, i) && gi.getWeaponDef(i)->inventoryType == type)
            return true;
    }
    return false;
}

// jb_mp_s: 0x1020EDA0
static bool G_HasRoomForAmmo(const playerState_t &ps, int32_t weapon)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    if (!weapDef->szAmmoName[0])
        return true;
    for (int32_t i = 1; i < gi.getNumWeapons(); ++i)
    {
        if (gi.getWeaponDef(i)->iAmmoIndex == weapDef->iAmmoIndex && gi.getMaxPickupableAmmo(&ps, i) > 0)
            return true;
    }
    return false;
}

// jb_mp_s: 0x10210360
static bool BG_CanItemBeGrabbed(const gentity_t *item, const playerState_t &ps, bool touched)
{
    const int32_t weapon = item->s.index;
    if (weapon < 1 || weapon >= MAX_WEAPONS)
        G_Error("\x15"
                "BG_CanItemBeGrabbed: index out of range (index is %i, eType is %i)",
            weapon, item->s.eType);
    if (item->s.clientNum == ps.clientNum || (ps.pm_flags & PMF_VEHICLE_ATTACHED))
        return false;
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    const bool offhand = weapDef->inventoryType == WEAPINVENTORY_OFFHAND;
    if (item->s.eType == ET_MISSILE && offhand)
        return true;
    if (!HasWeapon(ps, weapon) && !offhand)
    {
        if (G_HasCompatibleWeapon(ps, weapon) || !G_HasWeaponOfType(ps, weapDef->inventoryType))
            return true;
        if (touched)
            return false;
    }
    return G_HasRoomForAmmo(ps, weapon);
}

// false: something is left in it. jb_mp_s: 0x1017AC10
static bool WeaponPickup_LeechFromWeaponEnt(gentity_t *weaponEnt, gentity_t *player)
{
    bool empty = true;
    for (item_ent_t &slot : weaponEnt->item)
    {
        if (slot.index <= 0)
            continue;
        const WeaponDef *const weapDef = gi.getWeaponDef(slot.index);
        const int32_t offered = slot.ammoCount + slot.clipAmmoCount;
        const int32_t taken = Add_Ammo(player, slot.index, offered, false);
        if (!taken)
        {
            empty = false;
            continue;
        }
        if (pickupPrints.current.enabled)
            gi.sendServerCommand(player->s.number, G_CMD_CAN_IGNORE,
                va("%c \"%s\x14%s\"", 'f', weapDef->bClipOnly ? "GAME_PICKUP_CLIPONLY_AMMO" : "GAME_PICKUP_AMMO",
                    weapDef->szDisplayName));
        if (taken == offered)
            continue;
        slot.ammoCount -= taken;
        if (slot.ammoCount < 0)
        {
            slot.clipAmmoCount = std::max(slot.clipAmmoCount + slot.ammoCount, 0);
            slot.ammoCount = 0;
        }
        // Without shared ammunition the weapon goes, whatever is left in it.
        if ((slot.ammoCount > 0 || slot.clipAmmoCount > 0) && g_weaponAmmoPools.current.enabled)
            empty = false;
    }
    return empty;
}

// The weapon to give away for this one, 0 for none. jb_mp_s: 0x101784D0 and 0x101785B0
static int32_t G_ChooseWeaponToSwap(const playerState_t &ps, int32_t weapon)
{
    const int32_t count = gi.getNumWeapons();
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    // First the plain version of an enhanced weapon.
    for (int32_t i = 1; i < count && weapDef->enhanced; ++i)
    {
        const WeaponDef *other = gi.getWeaponDef(i);
        if (!HasWeapon(ps, i) || other->iAmmoIndex != weapDef->iAmmoIndex || other->enhanced)
            continue;
        int32_t swap = i;
        if (other->inventoryType == WEAPINVENTORY_ALTMODE)
        {
            swap = (int32_t)other->altWeaponIndex;
            other = gi.getWeaponDef(swap);
        }
        const bool carried = other->inventoryType == WEAPINVENTORY_PRIMARY
            || other->inventoryType == WEAPINVENTORY_SIDEARM || other->inventoryType == WEAPINVENTORY_POWER;
        if (HasWeapon(ps, swap) && carried && other->weapClass != WEAPCLASS_PHONE
            && other->weapClass != WEAPCLASS_TASER)
            return swap;
    }
    if (bgv.g_anyTwoWeapons.enabled && G_IsGunInventoryType(weapDef->inventoryType))
    {
        int32_t held = ps.weapon;
        if (held > 0 && held < count)
        {
            if (gi.getWeaponDef(held)->inventoryType == WEAPINVENTORY_ALTMODE)
                held = (int32_t)gi.getWeaponDef(held)->altWeaponIndex;
            const WeaponDef *const heldDef = held > 0 ? gi.getWeaponDef(held) : nullptr;
            if (held > 0 && HasWeapon(ps, held) && heldDef && G_IsGunInventoryType(heldDef->inventoryType)
                && heldDef->weapClass != WEAPCLASS_PHONE && heldDef->weapClass != WEAPCLASS_TASER)
                return held;
        }
        for (int32_t i = 1; i < count; ++i)
        {
            const WeaponDef *const other = gi.getWeaponDef(i);
            if (HasWeapon(ps, i) && G_IsGunInventoryType(other->inventoryType)
                && other->weapClass != WEAPCLASS_PHONE && other->weapClass != WEAPCLASS_TASER)
                return i;
        }
        return 0;
    }
    // Then the one in hand, or the next of the same kind.
    for (int32_t step = 0; step < count; ++step)
    {
        const int32_t i = (ps.weapon + step) % count;
        if (i && HasWeapon(ps, i) && gi.getWeaponDef(i)->inventoryType == weapDef->inventoryType)
            return i;
    }
    return 0;
}

// Takes the weapon, and lays down what there is no place for. false: he may not. jb_mp_s: 0x1017A760
static bool WeaponPickup_Grab(const gentity_t *weaponEnt, gentity_t *player, int32_t weapon, gentity_t **droppedEnt)
{
    static constexpr int32_t limits[WEAPINVENTORYCOUNT] = { 1, 999, 999, 999, 1, 1 }; // 0x105570CC
    playerState_t &ps = player->client->ps;
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    const weapInventoryType_t type = weapDef->inventoryType;
    if ((type == WEAPINVENTORY_PRIMARY || type == WEAPINVENTORY_SIDEARM || type == WEAPINVENTORY_POWER)
        && weapDef->weapClass != WEAPCLASS_PHONE && weapDef->weapClass != WEAPCLASS_TASER)
    {
        if (ps.weapon && !HasWeapon(ps, ps.weapon))
            return false;
        const int32_t limit = type == WEAPINVENTORY_PRIMARY && (ps.perks & PERK_MASSIVE_ARSENAL) ? 2 : limits[type];
        while (G_CountWeapons(ps, type) >= limit)
        {
            const int32_t swap = G_ChooseWeaponToSwap(ps, weapon);
            if (!swap)
            {
                gi.sendServerCommand(player->s.number, G_CMD_CAN_IGNORE,
                    va("%c \"GAME_CANT_GET_PRIMARY_WEAP_MESSAGE\"", 'f'));
                return false;
            }
            gentity_t *const dropped = Drop_Weapon(player, swap, 0);
            if (dropped)
            {
                // It lies where the new one was.
                dropped->spawnflags = weaponEnt->spawnflags;
                dropped->s.groundEntityNum = weaponEnt->s.groundEntityNum;
                G_SetOrigin(dropped, weaponEnt->r.currentOrigin);
                G_SetAngle(dropped, weaponEnt->r.currentAngles);
                SV_LinkEntity(dropped);
            }
            *droppedEnt = dropped;
        }
    }
    G_GivePlayerWeapon(&ps, weapon);
    return true;
}

// jb_mp_s: 0x1017AB90
static void WeaponPickup_AddAmmoForNewWeapon(const gentity_t *weaponEnt, gentity_t *player)
{
    playerState_t &ps = player->client->ps;
    for (const item_ent_t &slot : weaponEnt->item)
    {
        if (slot.index <= 0)
            continue;
        if (slot.clipAmmoCount >= 0)
            ps.ammoclip[gi.getWeaponDef(slot.index)->iClipIndex] = slot.clipAmmoCount;
        Add_Ammo(player, slot.index, slot.ammoCount, slot.clipAmmoCount == -1);
        ps.weaponFireType[slot.index] = (uint8_t)slot.fireType;
    }
}

// jb_mp_s: 0x1017AD30
static bool Pickup_Weapon(gentity_t *ent, gentity_t *other, entity_event_t *pickupEvent, bool touched)
{
    const playerState_t &ps = other->client->ps;
    if (ps.grenadeTimeLeft)
        return false;
    const int32_t weapon = ent->s.index;
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    bool onlyAmmo = HasWeapon(ps, weapon) || (touched && G_HasCompatibleWeapon(ps, weapon));
    // Loose ammo is a weapon that nobody can hold.
    if (strcmp(weapDef->szInternalName, "p99_ammo") == 0)
    {
        if (!G_HasCompatibleWeapon(ps, weapon))
            return false;
        onlyAmmo = true;
    }
    gentity_t *dropped = nullptr;
    if (!onlyAmmo)
    {
        if (!WeaponPickup_Grab(ent, other, weapon, &dropped))
            return false;
        if (weapDef->inventoryType != WEAPINVENTORY_OFFHAND)
            G_SelectWeaponIndex(other->s.number, weapon);
    }
    if (ent->s.eType == ET_MISSILE)
    {
        *pickupEvent = EV_AMMO_PICKUP;
    }
    else if (!onlyAmmo)
    {
        WeaponPickup_AddAmmoForNewWeapon(ent, other);
    }
    else
    {
        if (!WeaponPickup_LeechFromWeaponEnt(ent, other))
            return false;
        *pickupEvent = EV_AMMO_PICKUP;
    }
    Scr_AddEntity(dropped);
    Scr_AddEntity(other);
    Scr_Notify(ent, SL_FindString("trigger"), 2);
    gi.sendServerCommand(other->s.number, G_CMD_CAN_IGNORE,
        va("%c \"%i\"", 'I', weapDef->inventoryType == WEAPINVENTORY_OFFHAND ? 4 : 1));
    return true;
}

// jb_mp_s: 0x1017AF00
void Touch_Item(gentity_t *ent, gentity_t *other, int32_t touch)
{
    if (!ent->active)
        return;
    ent->active = 0;
    if (!other->client || other->health < 1 || level.clientIsSpawning)
        return;
    const int32_t weapon = ent->s.index;
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    if (!BG_CanItemBeGrabbed(ent, other->client->ps, touch != 0))
    {
        if (touch || ent->s.clientNum == other->s.number)
            return;
        gi.sendServerCommand(other->s.number, G_CMD_CAN_IGNORE,
            HasWeapon(other->client->ps, weapon)
                ? va("%c \"GAME_PICKUP_CANTCARRYMOREAMMO\x14%s\"", 'f', weapDef->szDisplayName)
                : va("%c \"GAME_CANT_GET_PRIMARY_WEAP_MESSAGE\"", 'f'));
        return;
    }
    char name[64];
    Net_StrCpy(name, other->client->sess.cs.name);
    G_CleanString(name);
    G_LogPrintf("Weapon;%d;%d;%s;%s\n", gi.getGuid(other->s.number), other->s.number, name, weapDef->szInternalName);
    entity_event_t event = EV_ITEM_PICKUP;
    if (!Pickup_Weapon(ent, other, &event, touch != 0))
        return;
    if (other->client->sess.predictItemPickup)
        G_AddPredictableEvent(other, event, weapon);
    else
        G_AddEvent(other, event, weapon);
    if (ent->s.eType == ET_MISSILE)
        Scr_Notify(ent, SL_FindString("death"), 0);
    G_FreeEntity(ent);
}

// jb_mp_s: 0x1017B110
void Touch_Item_Auto(gentity_t *ent, gentity_t *other, int32_t touch)
{
    ent->active = 1;
    Touch_Item(ent, other, touch);
}

} // namespace qos
