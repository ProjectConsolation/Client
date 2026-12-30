#include "g_dvars.h"
#include "g_local.h"

#include "bgame/bg_bullet.h"
#include "bgame/bg_math.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

// Which part is taken when a line hits several bones: the highest number. By hitLocation_t.
// jb_mp_s: 0x105531FC, 0x1055325C
extern const uint8_t bulletPriorityMap[HITLOC_NUM] = { 1, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 0 };
extern const uint8_t riflePriorityMap[HITLOC_NUM] = { 1, 9, 9, 9, 8, 7, 6, 6, 6, 6, 5, 5, 4, 4, 4, 4, 3, 3, 0 };

enum bulletImpactFlags_t : int32_t
{
    BULLET_IMPACT_HEAD = 0x1,
    BULLET_IMPACT_KILL = 0x2,
    BULLET_IMPACT_EXIT = 0x4, // it comes out of a wall here
};

enum bulletPerks_t : uint32_t
{
    PERK_FLAK_VEST = 0x1,
    PERK_PISTOL_DAMAGE = 0x10, // my name
    PERK_EXTRA_DAMAGE = 0x100,
    PERK_EXTRABP = 0x800000,
    PERK_FLAK_JACKET = 0x8000000,
};

struct BulletTraceResults
{
    trace_t trace;
    gentity_t *hitEnt;
    float hitPos[3];
    bool ignoreHitEnt;
};

// ---- the trace ----

// false: nothing is hit. jb_mp_s: 0x10157AB0
static bool Bullet_Trace(const BulletFireParams &bp, const WeaponDef *weapDef, const gentity_t *attacker,
    BulletTraceResults *br)
{
    memset(br, 0, sizeof(*br));
    G_LocationalTrace(&br->trace, bp.start, bp.end, bp.ignoreEntIndex, MASK_SHOT,
        weapDef->bRifleBullet ? riflePriorityMap : bulletPriorityMap);
    if (br->trace.hitType == TRACE_HITTYPE_NONE)
        return false;
    if (br->trace.hitType == TRACE_HITTYPE_ENTITY && br->trace.hitId != ENTITYNUM_WORLD)
        br->hitEnt = &g_entities[br->trace.hitId];
    Vec3Lerp(bp.start, bp.end, br->trace.fraction, br->hitPos);
    if (br->hitEnt)
    {
        if ((br->hitEnt->s.eType == ET_PLAYER || br->hitEnt->s.eType == ET_PLAYER_CORPSE) && !br->trace.surfaceFlags)
            br->trace.surfaceFlags = (uint32_t)SURF_TYPE_FLESH << SURF_TYPE_SHIFT;
        br->ignoreHitEnt = br->hitEnt == attacker;
    }
    return true;
}

// ---- hits ----

// jb_mp_s: 0x10157820
static int32_t Bullet_GetDamage(const BulletFireParams &bp, const BulletTraceResults &br, const WeaponDef *weapDef,
    const gentity_t *attacker)
{
    int32_t damage = weapDef->damage;
    const float maxRange = weapDef->fMaxDamageRange;
    const float minRange = weapDef->fMinDamageRange;
    if (damage != weapDef->minDamage && minRange - maxRange != 0.0f)
    {
        float way[3];
        Vec3Sub(br.hitPos, bp.origStart, way);
        const float distance = Vec3Length(way);
        if (distance >= minRange)
        {
            damage = weapDef->minDamage;
        }
        else if (distance >= maxRange)
        {
            const float fraction = (distance - maxRange) / (minRange - maxRange);
            damage = (int32_t)(float)((1.0 - fraction) * damage + (double)weapDef->minDamage * fraction);
        }
    }
    int32_t result = (int32_t)((double)bp.damageMultiplier * damage);
    if (!attacker->client)
        return result;
    const uint32_t perks = attacker->client->ps.perks;
    if (perks & PERK_EXTRA_DAMAGE)
        result = (int32_t)((double)perk_extraBulletDamage.current.value * result);
    if ((perks & PERK_PISTOL_DAMAGE) && weapDef->weapClass == WEAPCLASS_PISTOL)
        result = (int32_t)((double)perk_extraBulletDamage.current.value * result);
    return result;
}

// Null when the clients make the effect themselves, and on players. jb_mp_s: 0x10157C00
static gentity_t *Bullet_ImpactEffect(const BulletFireParams &bp, const BulletTraceResults &br, const float *normal,
    int32_t weapon, int32_t impactFlags)
{
    if ((br.trace.surfaceFlags & (SURF_NOIMPACT | SURF_SKY)) || br.trace.fraction >= 1.0f
        || (br.hitEnt && br.hitEnt->client) || sv_clientSideBullets.current.enabled)
        return nullptr;
    gentity_t *const effect = G_TempEntity(br.hitPos, EV_BULLET_HIT);
    effect->s.weapon = (uint8_t)weapon;
    effect->s.eventParm = DirToByte(normal);
    effect->s.un1.eventParm2 = impactFlags;
    effect->s.surfType = SURF_TYPEINDEX(br.trace.surfaceFlags);
    effect->s.otherEntityNum = bp.weaponEntIndex;
    return effect;
}

// jb_mp_s: 0x10157DD0
static void Bullet_Process(const BulletFireParams &bp, const BulletTraceResults &br, const weaponParms_t *wp,
    gentity_t *attacker, int32_t gameTime, int32_t *impactFlags, bool processFx)
{
    const WeaponDef *const weapDef = wp->weapDef;
    *impactFlags = 0;
    int32_t damage = Bullet_GetDamage(bp, br, weapDef, attacker);
    G_CheckHitTriggerDamage(attacker, bp.start, br.hitPos, damage, bp.methodOfDeath);
    gentity_t *const effect = processFx ? Bullet_ImpactEffect(bp, br, br.trace.normal, wp->weapon, 0) : nullptr;

    if ((br.trace.hitType == TRACE_HITTYPE_DYNENT_MODEL || br.trace.hitType == TRACE_HITTYPE_DYNENT_BRUSH)
        && br.trace.hitId != 0xFFFF)
        gi.damageDynEntity(br.trace.hitId, br.trace.hitType == TRACE_HITTYPE_DYNENT_BRUSH ? 1 : 0, br.hitPos, bp.dir,
            damage);

    gentity_t *const target = br.hitEnt;
    if (target && target->takedamage && !br.ignoreHitEnt)
    {
        const bool wasAlive = target->health > 0;
        if (br.trace.partGroup == HITLOC_HEAD)
            *impactFlags |= BULLET_IMPACT_HEAD;
        if (target->client)
        {
            const playerState_t &ps = target->client->ps;
            if ((ps.perks & PERK_FLAK_VEST) && (ps.coverState.flags & COVER_IN_COVER))
                damage = (int32_t)((double)perk_flakVestScale.current.value * damage);
            if (ps.perks & PERK_FLAK_JACKET)
                damage = (int32_t)((double)perk_flakJacketScale.current.value * damage);
        }
        G_Damage(target, attacker, attacker, bp.dir, br.hitPos, damage, weapDef->armorPiercing ? DFLAG_NO_ARMOR : 0,
            bp.methodOfDeath, -1, (hitLocation_t)br.trace.partGroup, br.trace.modelIndex, br.trace.partName,
            level.time - gameTime);
        const bool isAlive = target->r.inuse && target->health > 0;
        if (wasAlive && !isAlive)
            *impactFlags |= BULLET_IMPACT_KILL;
        if (!isAlive && (target->r.contents & 0x4004000))
        {
            gentity_t *const corpseHit = G_TempEntity(br.hitPos, EV_BULLET_HIT_CORPSE);
            corpseHit->s.weapon = (uint8_t)wp->weapon;
            corpseHit->s.eventParm = DirToByte(bp.dir);
            corpseHit->s.un1.eventParm2 = *impactFlags;
            corpseHit->s.surfType = SURF_TYPE_FLESH;
            corpseHit->s.otherEntityNum = bp.weaponEntIndex;
            memcpy(corpseHit->s.lerp.u.anonymous.data, bp.start, sizeof(bp.start));
        }
    }
    if (effect)
        effect->s.un1.eventParm2 |= *impactFlags;
}

// A weapon without penetration: through glass, and rifles also through players. jb_mp_s: 0x10158760
static void Bullet_FireExtended(BulletFireParams &bp, const weaponParms_t *wp, gentity_t *attacker, int32_t gameTime)
{
    BulletTraceResults br;
    int32_t impactFlags;
    for (int32_t i = 0; i < 12; ++i)
    {
        if (!Bullet_Trace(bp, wp->weapDef, attacker, &br))
            break;
        Bullet_Process(bp, br, wp, attacker, gameTime, &impactFlags, true);
        if (br.trace.contents & CONTENTS_GLASS)
        {
            if (!BG_AdvanceTrace(&bp, br.trace, br.hitPos, 0.135f))
                break;
            continue;
        }
        if (!br.hitEnt || !br.hitEnt->takedamage)
            break;
        if (!br.ignoreHitEnt)
        {
            if (!wp->weapDef->bRifleBullet || !br.hitEnt->client)
                break;
            if (!atoi(gi.dvarString("scr_friendlyfire")) && OnSameTeam(br.hitEnt, attacker))
                break;
            bp.damageMultiplier *= 0.5f;
        }
        BG_AdvanceTrace(&bp, br.trace, br.hitPos, 0.0f);
    }
}

// Through walls. The DLL does not use the table info/bullet_penetration_mp here: every surface stops the bullet after one
// unit, or perk_bulletPenetrationMultiplier units with the perk. jb_mp_s: 0x10158040
static void Bullet_FirePenetrate(BulletFireParams &bp, const weaponParms_t *wp, gentity_t *attacker, int32_t gameTime)
{
    const WeaponDef *const weapDef = wp->weapDef;
    const float minFxDistSq = bullet_penetrationMinFxDist.current.value * bullet_penetrationMinFxDist.current.value;
    const float maxDepth = attacker->client && (attacker->client->ps.perks & PERK_EXTRABP)
        ? perk_bulletPenetrationMultiplier.current.value
        : 1.0f;
    BulletTraceResults br;
    int32_t impactFlags;
    if (!Bullet_Trace(bp, weapDef, attacker, &br))
        return;
    Bullet_Process(bp, br, wp, attacker, gameTime, &impactFlags, true);
    for (int32_t i = 0; i < 10; ++i)
    {
        if (maxDepth <= 0.0f)
            return;
        float lastHitPos[3];
        Vec3Copy(br.hitPos, lastHitPos);
        if (!BG_AdvanceTrace(&bp, br.trace, br.hitPos, 0.135f))
            return;
        const bool traceHit = Bullet_Trace(bp, weapDef, attacker, &br);

        // Back again, to see how thick it was.
        BulletFireParams revBp = bp;
        Vec3Scale(bp.dir, -1.0f, revBp.dir);
        Vec3Copy(bp.end, revBp.start);
        Vec3Mad(lastHitPos, 0.01, revBp.dir, revBp.end);
        BulletTraceResults revBr = br;
        Vec3Scale(br.trace.normal, -1.0f, revBr.trace.normal);
        if (traceHit)
            BG_AdvanceTrace(&revBp, revBr.trace, revBr.hitPos, 0.01f);
        const bool revTraceHit = Bullet_Trace(revBp, weapDef, attacker, &revBr);
        const bool allSolid = (revTraceHit && revBr.trace.allsolid) || (br.trace.startsolid && revBr.trace.startsolid);

        if (!revTraceHit && !allSolid)
        {
            if (!traceHit)
                return;
            Bullet_Process(bp, br, wp, attacker, gameTime, &impactFlags,
                Vec3DistanceSq(lastHitPos, br.hitPos) > minFxDistSq);
            continue;
        }
        const float depth = std::sqrt(allSolid ? Vec3DistanceSq(revBp.end, revBp.start)
                                               : Vec3DistanceSq(lastHitPos, revBr.hitPos));
        bp.damageMultiplier -= std::fmax(depth, 1.0f) / maxDepth;
        if (bp.damageMultiplier <= 0.0f)
            return;
        if (!allSolid)
        {
            const bool processFx = Vec3DistanceSq(revBr.hitPos, br.hitPos) > minFxDistSq;
            if (processFx && (!traceHit || !(br.trace.surfaceFlags & SURF_SKY)))
                Bullet_ImpactEffect(revBp, revBr, bp.dir, wp->weapon, impactFlags | BULLET_IMPACT_EXIT);
            if (traceHit)
                Bullet_Process(bp, br, wp, attacker, gameTime, &impactFlags, processFx);
        }
        if (!traceHit)
            return;
    }
}

// ---- where the players were ----

// jb_mp_s: 0x10157CC0
void G_AntiLagRewindClientPos(int32_t gameTime, AntilagClientStore *store)
{
    memset(store, 0, sizeof(*store));
    if (!g_antilag.current.enabled)
        return;
    const int32_t delta = level.time - gameTime;
    if (delta > 500 || delta <= 1000 / sv_fps.current.integer)
        return;
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        const clientSession_t &sess = g_clients[i].sess;
        float position[3];
        if (sess.connected != CON_CONNECTED || sess.sessionState != SESS_STATE_PLAYING
            || !gi.getClientPositionAtTime(i, gameTime, position))
            continue;
        gentity_t *const ent = &g_entities[i];
        Vec3Copy(ent->r.currentOrigin, store->realClientPositions[i]);
        SV_UnlinkEntity(ent);
        Vec3Copy(position, ent->r.currentOrigin);
        SV_LinkEntity(ent);
        store->clientMoved[i] = true;
    }
}

// jb_mp_s: 0x10157A00
void G_AntiLag_RestoreClientPos(const AntilagClientStore *store)
{
    // SUQOS: DEVIATION - the DLL asks g_antilag again; when it was switched off by a script in between, the players stay
    // in the past.
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        if (!store->clientMoved[i])
            continue;
        gentity_t *const ent = &g_entities[i];
        SV_UnlinkEntity(ent);
        Vec3Copy(store->realClientPositions[i], ent->r.currentOrigin);
        SV_LinkEntity(ent);
    }
}

// jb_mp_s: 0x10158880
void Bullet_Fire(gentity_t *attacker, float spread, const weaponParms_t *wp, const gentity_t *weaponEnt,
    int32_t gameTime)
{
    AntilagClientStore antilag;
    G_AntiLagRewindClientPos(gameTime, &antilag);
    const WeaponDef *const weapDef = wp->weapDef;
    const bool isShotgun = weapDef->weapClass == WEAPCLASS_SPREAD;
    const float range = isShotgun ? weapDef->fMinDamageRange : 8192.0f;
    const int32_t shotCount = isShotgun ? weapDef->shotCount : 1;
    for (int32_t shot = 0; shot < shotCount; ++shot)
    {
        BulletFireParams bp;
        bp.weaponEntIndex = weaponEnt ? weaponEnt->s.number : ENTITYNUM_WORLD;
        bp.ignoreEntIndex = bp.weaponEntIndex;
        bp.damageMultiplier = 1.0f;
        bp.methodOfDeath = weapDef->bRifleBullet ? MOD_RIFLE_BULLET : MOD_PISTOL_BULLET;
        const gclient_t *const client = attacker->client;
        if (client && !(client->ps.coverState.flags & COVER_IN_COVER))
        {
            G_GetPlayerViewOrigin(&client->ps, bp.origStart);
            AngleVectors(client->ps.viewangles, bp.dir, nullptr, nullptr);
            Vec3Copy(weapDef->weapClass == WEAPCLASS_TURRET ? wp->muzzleTrace : bp.origStart, bp.start);
        }
        else
        {
            Vec3Copy(wp->muzzleTrace, bp.origStart);
            Vec3Copy(wp->muzzleTrace, bp.start);
            Vec3Copy(wp->forward, bp.dir);
        }

        const float forward[3] = { bp.dir[0], bp.dir[1], bp.dir[2] };
        BG_SetBulletEndpos(&bp, gameTime + shot, spread, forward, wp->right, wp->up, range);

        if (com_bullet_penetrationEnabled.current.enabled && weapDef->penetrateType != PENETRATE_TYPE_NONE)
            Bullet_FirePenetrate(bp, wp, attacker, gameTime);
        else
            Bullet_FireExtended(bp, wp, attacker, gameTime);
    }
    G_AntiLag_RestoreClientPos(&antilag);
}

} // namespace qos
