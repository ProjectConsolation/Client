// What a player looks at and can use: triggers, items, live grenades.

#include "g_dvars.h"
#include "g_local.h"

#include "EffectsCore/fx_system.h"
#include "bgame/bg_cover.h"
#include "bgame/bg_dvars.h"
#include "bgame/bg_math.h"
#include "bgame/bg_weapons.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

constexpr float MAX_LOOK_DISTANCE = 7874.0156f;
constexpr uint32_t WEAPFLAG_FRIENDLY_TARGET = 0x8; // my names
constexpr uint32_t WEAPFLAG_ENEMY_TARGET = 0x10;
constexpr uint32_t WEAPFLAG_THROWBACK_IN_COVER = 0x8000;
constexpr int32_t HINT_ACTIVATE_WEAPON = 23; // the hints of the weapons begin behind it
constexpr int32_t HINT_STRING_NONE = 255;
constexpr uint32_t USE_BUTTONS = BUTTON_USE | BUTTON_USE_RELOAD;

static bool HasClass(const gentity_t *ent, const char *classname)
{
    return ent->classname && strcmp(SL_ConvertToString(ent->classname), classname) == 0;
}

// ---- looking ----

// Smoke can hide what is there. jb_mp_s: 0x10159560
static gentity_t *Player_TraceLookAt(const gentity_t *ent, const float *start, const float *end, uint32_t contents,
    trace_t *trace)
{
    G_LocationalTrace(trace, start, end, ent->s.number, contents, nullptr);
    const bool sees = trace->hitType == TRACE_HITTYPE_ENTITY && trace->hitId < ENTITYNUM_WORLD
        && FX_GetVisibility(start, end) >= 0.2000000029802322;
    return sees ? &g_entities[trace->hitId] : nullptr;
}

// The DLL tells the scripts only when the list of triggers is full. jb_mp_s: 0x1017B510
static void NotifyClearLookAt(gentity_t *ent) // my name
{
    if (Scr_IsSystemActive() && level.pendingTriggerListSize == MAX_TRIGGER_INFOS)
        Scr_Notify(ent, SL_FindString("trigger_clear_lookat"), 0);
}

// jb_mp_s: 0x10159830
void Player_UpdateLookAtEntity(gentity_t *ent)
{
    constexpr uint32_t MASK_LOOK_AT = 0x2806801;
    constexpr uint32_t CONTENTS_TRIGGER_LOOKAT = 0x20000000;
    gclient_t *const client = ent->client;
    playerState_t &ps = client->ps;
    ps.weapFlags &= ~(WEAPFLAG_FRIENDLY_TARGET | WEAPFLAG_ENEMY_TARGET);
    client->lookAtEntity = nullptr;
    weaponParms_t wp{};
    wp.weapDef = gi.getWeaponDef(ps.weapon);
    CalcMuzzlePoints(ent, &wp);
    float end[3];
    Vec3Mad(wp.muzzleTrace, MAX_LOOK_DISTANCE, wp.forward, end);
    trace_t trace;
    gentity_t *target
        = Player_TraceLookAt(ent, wp.muzzleTrace, end, MASK_LOOK_AT | CONTENTS_TRIGGER_LOOKAT, &trace);
    if (!target)
    {
        NotifyClearLookAt(ent);
        return;
    }
    if (HasClass(target, "trigger_lookat"))
    {
        client->lookAtEntity = target;
        G_Trigger(target, ent);
        target = Player_TraceLookAt(ent, wp.muzzleTrace, end, MASK_LOOK_AT, &trace);
        if (!target)
            return;
    }
    else
    {
        NotifyClearLookAt(ent);
    }
    if (target->s.eType != ET_PLAYER || (trace.surfaceFlags & SURF_NOIMPACT))
        return;
    const float distanceSq = Vec3DistanceSq(target->r.currentOrigin, wp.muzzleTrace);
    const team_t team = client->sess.cs.team;
    if (team != TEAM_FREE && target->client->sess.cs.team == team)
    {
        const float nameRange = g_friendlyNameDist.current.value;
        if (distanceSq < nameRange * nameRange && !client->lookAtEntity)
            client->lookAtEntity = target;
        const float range = g_friendlyfireDist.current.value;
        if (distanceSq < range * range)
            ps.weapFlags |= WEAPFLAG_FRIENDLY_TARGET;
    }
    else if (distanceSq < wp.weapDef->enemyCrosshairRange * wp.weapDef->enemyCrosshairRange)
    {
        if (!client->lookAtEntity)
            client->lookAtEntity = target;
        ps.weapFlags |= WEAPFLAG_ENEMY_TARGET;
    }
}

// ---- the list of what is near ----

struct useList_t
{
    gentity_t *ent;
    float score; // the lowest first
};

static void SortUseList(useList_t *list, int32_t count)
{
    std::stable_sort(list, list + count, [](const useList_t &a, const useList_t &b) { return a.score < b.score; });
}

// 0: it can not be reached
static bool ScoreUseEntity(const gentity_t *ent, gentity_t *other, int32_t lastHintEnt, const float *viewOrigin,
    const float *forward, float *score)
{
    const playerState_t &ps = ent->client->ps;
    const bool isMissile = other->s.eType == ET_MISSILE;
    float range = 128.0f;
    if (isMissile)
    {
        range = player_throwbackOuterRadius.current.value;
        const float height = other->r.currentOrigin[2] - ent->r.currentOrigin[2];
        const float inner = player_throwbackInnerRadius.current.value;
        if (other->s.number != lastHintEnt
            && Vec2DistanceSq(ent->r.currentOrigin, other->r.currentOrigin) > inner * inner)
            return false;
        if (height > ps.viewHeightCurrent + (float)atof(gi.dvarString("player_maxGrenadeCatchHeight")))
            return false;
        if (BG_GrenadeMovingAway(ent->r.currentOrigin, other->r.currentOrigin, &other->s.lerp.pos, level.time, height))
            return false;
    }
    float dir[3];
    for (int32_t i = 0; i < 3; ++i)
        dir[i] = (other->r.absmin[i] + other->r.absmax[i]) * 0.5f - viewOrigin[i];
    const float distance = Vec3Normalize(dir);
    if (distance > range)
        return false;
    const float dot = Vec3Dot(dir, forward);
    const bool isTriggerUse = HasClass(other, "trigger_use");
    if (isTriggerUse && other->trigger.requireLookAt && dot < 0.76f)
        return false;
    *score = (1.0f - (dot + 1.0f) * 0.5f) * 256.0f;
    if (isMissile)
        *score -= 512.0f;
    if (isTriggerUse)
        *score -= 256.0f;
    *score += distance;
    return true;
}

// jb_mp_s: 0x10159BF0
static int32_t Player_GetUseList(gentity_t *ent, useList_t *list, int32_t lastHintEnt)
{
    constexpr float NOT_USABLE = 10000.0f;
    const playerState_t &ps = ent->client->ps;
    const float reach = std::fmax(player_throwbackOuterRadius.current.value, 192.0f);
    float viewOrigin[3];
    float forward[3];
    G_GetPlayerViewOrigin(&ps, viewOrigin);
    AngleVectors(ps.viewangles, forward, nullptr, nullptr);
    const float mins[3] = { viewOrigin[0] - reach, viewOrigin[1] - reach, viewOrigin[2] - 96.0f };
    const float maxs[3] = { viewOrigin[0] + reach, viewOrigin[1] + reach, viewOrigin[2] + 96.0f };
    const float bodyMins[3] = { ps.origin[0] - 15.0f, ps.origin[1] - 15.0f, ps.origin[2] };
    const float bodyMaxs[3] = { ps.origin[0] + 15.0f, ps.origin[1] + 15.0f, ps.origin[2] + 70.0f };
    int32_t nearby[MAX_GENTITIES];
    const int32_t nearCount = CM_AreaEntities(mins, maxs, nearby, MAX_GENTITIES, CONTENTS_TRIGGER_USE);

    int32_t count = 0;
    int32_t notUsable = 0;
    for (int32_t i = 0; i < nearCount; ++i)
    {
        gentity_t *const other = &g_entities[nearby[i]];
        if (other == ent
            || (other->s.eType != ET_ITEM && !(other->r.contents & CONTENTS_TRIGGER_USE) && other->s.eType != ET_PLAYER))
            continue;
        float score;
        if (HasClass(other, "trigger_use_touch") || HasClass(other, "trigger_radius"))
        {
            bool overlaps = true;
            for (int32_t j = 0; j < 3; ++j)
                overlaps &= other->r.absmin[j] <= bodyMaxs[j] && bodyMins[j] <= other->r.absmax[j];
            if (!overlaps || !SV_EntityContact(bodyMins, bodyMaxs, other))
                continue;
            score = -256.0f;
        }
        else
        {
            if (!ScoreUseEntity(ent, other, lastHintEnt, viewOrigin, forward, &score))
                continue;
            if (other->s.eType == ET_ITEM && !BG_CanItemBeGrabbed(&other->s, &ps, false))
            {
                score += NOT_USABLE;
                ++notUsable;
            }
        }
        list[count++] = { other, score };
    }
    SortUseList(list, count);
    count -= notUsable;

    int32_t hidden = 0;
    for (int32_t i = 0; i < count; ++i)
    {
        const gentity_t *const other = list[i].ent;
        if (HasClass(other, "trigger_use_touch") || HasClass(other, "script_vehicle"))
            continue;
        float middle[3];
        for (int32_t j = 0; j < 3; ++j)
            middle[j] = (other->r.absmin[j] + other->r.absmax[j]) * 0.5f;
        if (!G_TraceCapsuleComplete(viewOrigin, vec3_origin, vec3_origin, middle, ps.clientNum,
                CONTENTS_SOLID | CONTENTS_GLASS))
        {
            list[i].score += NOT_USABLE;
            ++hidden;
        }
    }
    SortUseList(list, count);
    return count - hidden;
}

// ---- hints ----

// Weapons he can swap. 0: none. jb_mp_s: 0x10159470
static int32_t Player_GetItemCursorHint(const playerState_t &ps, const gentity_t *item)
{
    const int32_t weapon = item->s.index;
    const WeaponDef *const itemDef = gi.getWeaponDef(weapon);
    if (itemDef->weapType == WEAPTYPE_GRENADE || BG_HasWeapon(&ps, weapon))
        return 0;
    const WeaponDef *const held = gi.getWeaponDef(ps.weapon);
    const bool anyTwoGun = bgv.g_anyTwoWeapons.enabled
        && (itemDef->inventoryType == WEAPINVENTORY_PRIMARY || itemDef->inventoryType == WEAPINVENTORY_SIDEARM
            || itemDef->inventoryType == WEAPINVENTORY_POWER);
    if (!anyTwoGun && _stricmp(gi.dvarString("g_gametype"), "os") != 0 && held->bNoWeaponSwap)
        return 0;
    if (held->inventoryType != WEAPINVENTORY_PRIMARY && held->inventoryType != WEAPINVENTORY_SIDEARM
        && held->inventoryType != WEAPINVENTORY_POWER && held->inventoryType != WEAPINVENTORY_ALTMODE
        && BG_PlayerWeaponsFull(&ps, weapon))
        return 0;
    return weapon + HINT_ACTIVATE_WEAPON;
}

// What the hint of one entity is. false: none, look at the next one. hint 0: it takes the place, but shows nothing.
static bool Player_GetEntityHint(gentity_t *ent, gentity_t *other, int32_t *hint, int32_t *hintString)
{
    gclient_t *const client = ent->client;
    playerState_t &ps = client->ps;
    switch (other->s.eType)
    {
    case ET_GENERAL:
        *hint = 0;
        if (!HasClass(other, "trigger_use") && !HasClass(other, "trigger_use_touch") && !HasClass(other, "trigger_radius"))
            return true;
        if (other->team && other->team != client->sess.cs.team)
            return false;
        if (other->trigger.singleUserEntIndex != ENTITYNUM_NONE && other->trigger.singleUserEntIndex != ps.clientNum)
            return false;
        *hint = other->s.un2.anonymous;
        if (*hint && other->s.un1.eventParm2 != HINT_STRING_NONE)
            *hintString = other->s.un1.eventParm2;
        return true;
    case ET_ITEM:
        *hint = Player_GetItemCursorHint(ps, other);
        return *hint != 0;
    case ET_MISSILE:
        *hint = other->s.index + HINT_ACTIVATE_WEAPON;
        if (other->nextthink)
            ps.throwBackGrenadeTimeLeft = other->nextthink - level.time;
        other->s.un2.anonymous = (other->s.un2.anonymous & ~0xFFFF) | (ps.throwBackGrenadeTimeLeft > 0 ? 1 : 0);
        if (ps.throwBackGrenadeTimeLeft > 0 && (ps.coverState.flags & COVER_IN_COVER) && (ps.perks & 4))
        {
            ps.weapFlags |= WEAPFLAG_THROWBACK_IN_COVER;
            ps.cursorHintEntIndex = other->s.number;
            *hint = 0;
        }
        return true;
    default:
        return false; // turrets and vehicles are not written
    }
}

// The hints for cover: 19 and 20 turn the corner, 21 dash, 22 dash along the wall. jb_mp_s: 0x10159370
static bool Player_UpdateCoverHint(playerState_t &ps) // my name
{
    ps.coverHint = 0;
    if (!cover_hints.current.enabled || ps.groundEntityNum == ENTITYNUM_NONE || BG_UsingSniperScope(&ps))
        return false;
    const uint32_t flags = ps.coverState.flags;
    const uint32_t exFlags = ps.coverState.cover_ex_flags;
    if (!(flags & COVER_IN_COVER))
        return false;
    if (exFlags & 0x20 && flags & 0x80000000)
    {
        if (bgv.cover_dash_coplaner_enabled.enabled && bgv.cover_dash_coplaner_enabled_actual.enabled
            && !(ps.weapFlags & PWF_USING_OFFHAND))
            ps.coverHint = 22;
    }
    else if (Cover_CanDoCornerTrans(&ps))
    {
        // The DLL compares the bit of the side with that of an open corner, so nearly always it is the first
        ps.coverHint = flags & 0x4000002 ? 19 : 20;
    }
    else if (bgv.dash_cover_to_cover.enabled && exFlags & 0x80000000 && exFlags & 0x20)
    {
        ps.coverHint = 21;
    }
    return ps.coverHint != 0;
}

// jb_mp_s: 0x10159230
static void Player_UpdateTurretHint(gentity_t *ent)
{
    playerState_t &ps = ent->client->ps;
    if (ps.viewlocked_entNum < 0 || ps.viewlocked_entNum >= MAX_GENTITIES)
        return;
    const gentity_t &turret = g_entities[ps.viewlocked_entNum];
    const WeaponDef *const weapDef = gi.getWeaponDef(turret.s.weapon);
    if (weapDef && weapDef->dropHintString && *weapDef->dropHintString)
    {
        ps.cursorHintEntIndex = ENTITYNUM_NONE;
        ps.cursorHint = turret.s.weapon + HINT_ACTIVATE_WEAPON;
        ps.cursorHintString = weapDef->dropHintStringIndex;
    }
}

// jb_mp_s: 0x1015A730
void Player_UpdateCursorHints(gentity_t *ent)
{
    gclient_t *const client = ent->client;
    playerState_t &ps = client->ps;
    // The entity, the text and the hint for cover keep what they had when nothing below sets them.
    ps.cursorHint = 0;
    if (ps.throwBackGrenadeOwner == ENTITYNUM_NONE)
        ps.throwBackGrenadeTimeLeft = 0;
    if (ent->health <= 0)
        return;
    if (ent->active)
    {
        if (ps.eFlags & EF_TURRET_ACTIVE)
            Player_UpdateTurretHint(ent);
        return;
    }
    if (ps.pm_flags & PMF_VEHICLE_ATTACHED)
    {
        ps.cursorHintEntIndex = ent->r.ownerNum;
        return;
    }
    if ((ps.pm_flags & (PMF_TRAVERSING | PMF_SPRINTING)) || client->noActivateMsgTime > level.time)
        return;
    Player_UpdateCoverHint(ps);
    static useList_t list[MAX_GENTITIES];
    const int32_t count = Player_GetUseList(ent, list, ps.cursorHintEntIndex);
    for (int32_t i = 0; i < count; ++i)
    {
        int32_t hint = 0;
        int32_t hintString = -1;
        if (!Player_GetEntityHint(ent, list[i].ent, &hint, &hintString))
            continue;
        if (hint)
        {
            ps.cursorHint = hint;
            ps.cursorHintString = hintString;
            ps.cursorHintEntIndex = list[i].ent->s.number;
        }
        else if (!(ps.weapFlags & WEAPFLAG_THROWBACK_IN_COVER))
        {
            ps.cursorHintEntIndex = ENTITYNUM_NONE;
        }
        return;
    }
}

// ---- the use button ----

// jb_mp_s: 0x10159660
static void Player_Activate(gentity_t *ent, gentity_t *target)
{
    if (target->s.eType == ET_ITEM)
    {
        Scr_AddEntity(ent);
        Scr_Notify(target, SL_FindString("touch"), 1);
        target->active = 1;
        if (const auto touch = entityHandlers[target->handler].touch)
            touch(target, ent, 0);
    }
    else if (target->s.eType != ET_MG42)
    {
        Scr_AddEntity(ent);
        Scr_Notify(target, SL_FindString("trigger"), 1);
        if (const auto use = entityHandlers[target->handler].use)
            use(target, ent, ent);
    }
    ent->client->useHoldEntity = ENTITYNUM_NONE;
}

// true: the button is taken, he does not reload. jb_mp_s: 0x101592A0
static bool Player_ActivateCmd(gentity_t *ent)
{
    gclient_t *const client = ent->client;
    const playerState_t &ps = client->ps;
    if (!Scr_IsSystemActive())
        return false;
    client->useHoldEntity = ENTITYNUM_NONE;
    if (ent->active)
    {
        ent->active = ps.eFlags & EF_TURRET_ACTIVE ? 2 : 0;
        return true;
    }
    if (ps.pm_flags & (PMF_TRAVERSING | PMF_SPRINTING))
        return true;
    if (!ps.cursorHint || ps.cursorHintEntIndex == ENTITYNUM_NONE)
        return false;
    client->useHoldEntity = ps.cursorHintEntIndex;
    client->useHoldTime = level.time;
    return true;
}

// jb_mp_s: 0x10159720
static void Player_ActivateHoldCmd(gentity_t *ent)
{
    const gclient_t &client = *ent->client;
    if (!Scr_IsSystemActive() || client.useHoldEntity == ENTITYNUM_NONE
        || level.time - client.lastSpawnTime < g_useholdspawndelay.current.integer
        || level.time - client.useHoldTime < g_useholdtime.current.integer)
        return;
    Player_Activate(ent, &g_entities[client.useHoldEntity]);
}

// jb_mp_s: 0x10159790
void Player_UpdateActivate(gentity_t *ent)
{
    constexpr uint32_t WEAPFLAG_RELOAD = 0x1; // my name: the button that does both is for reloading now
    gclient_t *const client = ent->client;
    client->ps.weapFlags &= ~WEAPFLAG_RELOAD;
    if (client->useHoldEntity != ENTITYNUM_NONE && (client->oldbuttons & BUTTON_USE_RELOAD)
        && !(client->buttons & BUTTON_USE_RELOAD))
    {
        client->ps.weapFlags |= WEAPFLAG_RELOAD; // he let it go too early to use it
        return;
    }
    bool taken = false;
    if (client->latched_buttons & USE_BUTTONS)
        taken = Player_ActivateCmd(ent);
    if (client->useHoldEntity != ENTITYNUM_NONE || taken)
    {
        if (client->buttons & USE_BUTTONS)
            Player_ActivateHoldCmd(ent);
        client->useButtonDone = 1;
    }
    else if (client->latched_buttons & BUTTON_USE_RELOAD)
    {
        client->ps.weapFlags |= WEAPFLAG_RELOAD;
    }
}

} // namespace qos
