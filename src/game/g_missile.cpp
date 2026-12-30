#include "g_dvars.h"
#include "g_local.h"

#include "bgame/bg_math.h"
#include "xanim/xanim_math.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace qos
{

using namespace bg_math;

static const float s_up[3] = { 0.0f, 0.0f, 1.0f };

// WeaponDef::projExplosion
enum weapProjExplosion_t : int32_t
{
    WEAPPROJEXP_GRENADE = 0,
    WEAPPROJEXP_ROCKET = 1,
    WEAPPROJEXP_FLASHBANG = 2,
    WEAPPROJEXP_NONE = 3, // the smoke grenades have it
    WEAPPROJEXP_CUSTOM = 4,
    WEAPPROJEXP_DUD = 5,
    WEAPPROJEXP_SMOKE = 6,
    WEAPPROJEXP_7 = 7, // like a grenade, but its damage counts as MOD_EXPLOSIVE
};

// Bits of entityState_t::lerp.eFlags of missiles. My names.
constexpr uint32_t EF_MISSILE_EXPLODED = 0x20;
constexpr uint32_t EF_MISSILE_ROCKET = 0x400;
constexpr uint32_t EF_MISSILE_FREE_AT_TIME2 = 0x10000;
constexpr uint32_t EF_MISSILE_SMOKE = 0x80000;
constexpr uint32_t EF_MISSILE_BOUNCE = 0x1000000;

constexpr uint32_t FL_MISSILE_DESTABILIZED = 0x10000;

// WeaponDef::guidedMissileType
constexpr int32_t GUIDED_MISSILE_SIDEWINDER = 1;
constexpr int32_t GUIDED_MISSILE_HELLFIRE = 2;
constexpr int32_t GUIDED_MISSILE_JAVELIN = 3;
constexpr int32_t MISSILEFLIGHTMODE_DIRECT = 1; // 0: from the top
constexpr float MISSILE_FRAME = 0.05f;
constexpr float MISSILE_CRUMPLE_DOT = 0.707f;
constexpr uint32_t MASK_MISSILE = 0x2806891; // jb_mp_s: 41969809
constexpr int32_t MAX_MISSILE_TIME = 60000;

// jb_mp_s: 0x10171A10
static int32_t GetSplashMethodOfDeath(const gentity_t *ent)
{
    const int32_t mod = entityHandlers[ent->handler].splashMethodOfDeath;
    if (mod == MOD_GRENADE_SPLASH && gi.getWeaponDef(ent->s.weapon)->projExplosion == WEAPPROJEXP_7)
        return MOD_EXPLOSIVE;
    return mod;
}

// A missile that starts in something solid has hit it, with a normal against its way. jb_mp_s: 0x10174800
static void G_MissileTrace(trace_t *results, const float *start, const float *end, int32_t passEntityNum,
    uint32_t contentmask)
{
    G_LocationalTrace(results, start, end, passEntityNum, contentmask, bulletPriorityMap);
    if (!results->startsolid)
        return;
    results->fraction = 0.0f;
    float dir[3];
    Vec3Sub(start, end, dir);
    const float length = Vec3Length(dir);
    if (length == 0.0f)
        Vec3Clear(results->normal);
    else
        Vec3Scale(dir, 1.0f / length, results->normal);
}

// ---- explosions ----

static float DamageConeCos(const WeaponDef *weapDef)
{
    return weapDef->damageConeAngle < 180.0f ? (float)std::cos(weapDef->damageConeAngle * 0.01745329238474369) : -1.0f;
}

// The perk of the one who threw it makes grenades stronger.
static float ExplosionScale(const gentity_t *parent, const WeaponDef *weapDef)
{
    constexpr uint32_t PERK_EXPLOSIVE_DMG = 0x1000;
    if (parent && parent->client && (parent->client->ps.perks & PERK_EXPLOSIVE_DMG)
        && (weapDef->projExplosion == WEAPPROJEXP_GRENADE || weapDef->projExplosion == WEAPPROJEXP_7))
        return perk_explosionDamageScale.current.value;
    return 1.0f;
}

// Everyone who sees the flash gets the notify: how near, how much he looked at it, the thrower, his team.
// jb_mp_s: 0x1016F740
static void FlashbangBlastEnt(gentity_t *ent, const float *origin, float radiusMax, float radiusMin,
    gentity_t *attacker, team_t team)
{
    if (!ent->client || !ent->takedamage)
        return;
    // To the nearest point of what is as large as the entity. jb_mp_s: 0x1016E370
    float delta[3];
    for (int32_t i = 0; i < 3; ++i)
        delta[i] = ent->r.bmodel
            ? (origin[i] < ent->r.absmin[i]       ? ent->r.absmin[i] - origin[i]
                    : origin[i] > ent->r.absmax[i] ? origin[i] - ent->r.absmax[i]
                                                   : 0.0f)
            : ent->r.currentOrigin[i] - origin[i];
    const float distance = Vec3Length(delta);
    if (distance > radiusMax || CanDamage(ent, origin, 0x801, attacker) <= 0.0f)
        return;
    const float amountDistance = distance <= radiusMin ? 1.0f : 1.0f - (distance - radiusMin) / (radiusMax - radiusMin);

    const playerState_t &ps = ent->client->ps;
    float forward[3];
    AngleVectors(ps.viewangles, forward, nullptr, nullptr);
    float toFlash[3] = { origin[0] - ps.origin[0], origin[1] - ps.origin[1],
        origin[2] - (ps.origin[2] + ps.viewHeightCurrent) };
    Vec3Scale(toFlash, anim_math::I_rsqrt(Vec3Dot(toFlash, toFlash)), toFlash); // the quick one, as in the DLL
    const float amountAngle = (Vec3Dot(toFlash, forward) + 1.0f) * 0.5f;

    Scr_AddString(team == TEAM_AXIS ? "axis" : team == TEAM_ALLIES ? "allies" : team == TEAM_SPECTATOR ? "spectator" : "free");
    Scr_AddEntity(attacker);
    Scr_AddFloat(amountAngle);
    Scr_AddFloat(amountDistance);
    Scr_Notify(ent, SL_FindString("flashbang"), 4);
}

// jb_mp_s: 0x1016FAB0
static void G_FlashbangBlast(const float *origin, float radiusMax, float radiusMin, gentity_t *attacker, team_t team)
{
    radiusMin = std::fmax(radiusMin, 1.0f);
    radiusMax = std::fmax(radiusMax, radiusMin);
    const float reach = radiusMax * 1.4142135f;
    const float mins[3] = { origin[0] - reach, origin[1] - reach, origin[2] - reach };
    const float maxs[3] = { origin[0] + reach, origin[1] + reach, origin[2] + reach };
    int32_t list[MAX_GENTITIES];
    const int32_t count = CM_AreaEntities(mins, maxs, list, MAX_GENTITIES, ~0u);
    for (int32_t i = 0; i < count; ++i)
        FlashbangBlastEnt(&g_entities[list[i]], origin, radiusMax, radiusMin, attacker, team);
}

// jb_mp_s: 0x10427B10
static bool G_IsInWater(const float *origin)
{
    uint32_t contents = CM_PointContents(origin, 0);
    int32_t list[MAX_GENTITIES];
    const int32_t count = CM_AreaEntities(origin, origin, list, MAX_GENTITIES, CONTENTS_WATER);
    for (int32_t i = 0; i < count; ++i)
    {
        const gentity_t &ent = g_entities[list[i]];
        const uint32_t model = ent.r.bmodel ? (uint32_t)ent.s.index
                                            : CM_TempBoxModel(ent.r.mins, ent.r.maxs, ent.r.contents);
        contents |= CM_TransformedPointContents(origin, model, ent.r.currentOrigin, ent.r.currentAngles);
    }
    return (contents & CONTENTS_WATER) != 0;
}

// The fuse is over. The explosion is a new entity, the missile is freed. jb_mp_s: 0x101766E0
void G_ExplodeMissile(gentity_t *ent)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(ent->s.weapon);
    const bool isSmoke = weapDef->projExplosion == WEAPPROJEXP_SMOKE || weapDef->projExplosion == WEAPPROJEXP_NONE;
    if (isSmoke && ent->s.groundEntityNum == ENTITYNUM_NONE)
    {
        if (level.time - ent->missile.timeOfBirth <= MAX_MISSILE_TIME)
        {
            ent->nextthink = 50; // once more in the next frame, until it lies
            return;
        }
    }
    else
    {
        float origin[3];
        gi.evaluateTrajectory(&ent->s.lerp.pos, level.time, origin);
        SnapVector(origin);
        G_SetOrigin(ent, origin);

        gentity_t *const explosion = G_Spawn();
        explosion->s.eType = ET_GENERAL;
        explosion->s.lerp.eFlags = EF_MISSILE_EXPLODED;
        explosion->s.weapon = ent->s.weapon;
        explosion->r.contents = ent->r.contents;
        G_SetOrigin(explosion, ent->r.currentOrigin);
        explosion->r.svFlags = SVF_BROADCAST;
        ent->s.lerp.eFlags |= EF_MISSILE_EXPLODED;
        Scr_AddVector(ent->r.currentOrigin);
        Scr_Notify(ent, SL_FindString("explode"), 1);

        // The effect stands on what is under it.
        float end[3];
        if (weapDef->stickiness == WEAPSTICKINESS_ALL && ent->s.groundEntityNum != ENTITYNUM_NONE)
        {
            Vec3Mad(ent->r.currentOrigin, -16.0, ent->missile.surfaceNormal, end);
        }
        else
        {
            Vec3Copy(ent->r.currentOrigin, end);
            end[2] -= 16.0f;
        }
        trace_t trace;
        G_TraceCapsule(&trace, ent->r.currentOrigin, bg_math::vec3_origin, bg_math::vec3_origin, end, ent->s.number, 0x811);
        const int32_t dir = DirToByte(weapDef->projExplosionEffectForceNormalUp ? s_up : trace.normal);
        switch (weapDef->projExplosion)
        {
        case WEAPPROJEXP_GRENADE:
        case WEAPPROJEXP_7:
            G_AddEvent(explosion, EV_GRENADE_EXPLODE, dir);
            break;
        case WEAPPROJEXP_ROCKET:
            G_AddEvent(explosion, EV_ROCKET_EXPLODE, dir);
            break;
        case WEAPPROJEXP_FLASHBANG:
            G_AddEvent(explosion, EV_FLASHBANG_EXPLODE, dir);
            break;
        default:
            G_AddEvent(explosion, EV_CUSTOM_EXPLODE, dir);
            explosion->s.lerp.u.missile.launchTime = level.time;
            break;
        }
        explosion->s.surfType = G_IsInWater(ent->r.currentOrigin) ? (int32_t)SURF_TYPE_WATER : SURF_TYPEINDEX(trace.surfaceFlags);

        if (isSmoke && weapDef->projExplosionEffect)
        {
            SnapVector(explosion->s.lerp.pos.trBase);
            G_SetOrigin(explosion, explosion->s.lerp.pos.trBase);
            explosion->s.lerp.eFlags |= EF_MISSILE_FREE_AT_TIME2 | EF_MISSILE_SMOKE;
            explosion->s.lerp.u.missile.launchTime = level.time;
            explosion->s.time2 = level.time + 61000;
            explosion->handler = ENT_HANDLER_TIMED_OBJECT;
            explosion->nextthink = level.time + 1;
            const float *const base = explosion->s.lerp.pos.trBase;
            gi.print(15, va("Sending smoke grenade that starts at %i and is at ( %f, %f, %f )\n", level.time, base[0],
                base[1], base[2]));
        }
        else
        {
            explosion->freeAfterEvent = 1;
        }

        gentity_t *const parent = ent->parent;
        if (weapDef->iExplosionInnerDamage)
        {
            const float scale = ExplosionScale(parent, weapDef);
            float forward[3];
            AngleVectors(ent->r.currentAngles, forward, nullptr, nullptr);
            G_RadiusDamage(ent->r.currentOrigin, ent, parent, scale * (float)weapDef->iExplosionInnerDamage,
                scale * (float)weapDef->iExplosionOuterDamage, scale * (float)weapDef->iExplosionRadius,
                DamageConeCos(weapDef), forward, ent, GetSplashMethodOfDeath(ent), -1);
        }
        if (weapDef->projExplosion == WEAPPROJEXP_FLASHBANG)
        {
            G_FlashbangBlast(ent->r.currentOrigin, (float)weapDef->iExplosionRadius,
                (float)weapDef->iExplosionRadiusMin, parent, ent->missile.team);
        }
        else if (weapDef->projExplosion == WEAPPROJEXP_NONE && parent)
        {
            Scr_AddVector(ent->r.currentOrigin);
            Scr_Notify(parent, SL_FindString("teargas"), 1);
        }
        SV_LinkEntity(explosion);
    }
    Scr_Notify(ent, SL_FindString("death"), 0);
    G_FreeEntity(ent);
}

// The smoke is no longer new. jb_mp_s: 0x10171830
void G_TimedObjectThink(gentity_t *ent)
{
    ent->s.lerp.eFlags &= ~EF_MISSILE_SMOKE;
}

// ---- hits ----

static int32_t G_TraceEntityNum(const trace_t &trace)
{
    return trace.hitType == TRACE_HITTYPE_DYNENT_MODEL || trace.hitType == TRACE_HITTYPE_DYNENT_BRUSH ? ENTITYNUM_WORLD
        : trace.hitType == TRACE_HITTYPE_ENTITY                                                     ? trace.hitId
                                                                                                    : ENTITYNUM_NONE;
}

// Hits against the way of flight are strong enough to break a rocket. jb_mp_s: 0x10176310
static bool CheckCrumpleMissile(const gentity_t *ent, const trace_t &trace)
{
    if (gi.getWeaponDef(ent->s.weapon)->weapType != WEAPTYPE_PROJECTILE)
        return false;
    if (trace.surfaceFlags == (uint32_t)SURF_TYPE_FLESH << SURF_TYPE_SHIFT)
        return true;
    const int32_t hitTime = level.previousTime + (int32_t)((double)(level.time - level.previousTime) * trace.fraction);
    float velocity[3];
    gi.evaluateTrajectoryDelta(&ent->s.lerp.pos, hitTime, velocity);
    const float speed = Vec3Length(velocity);
    if (speed < 500.0f)
        return false;
    Vec3Scale(velocity, -1.0f / speed, velocity);
    return Vec3Dot(trace.normal, velocity) > MISSILE_CRUMPLE_DOT;
}

// Tells the players near a grenade. jb_mp_s: 0x10175290
static void CheckGrenadeDanger(gentity_t *grenade)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(grenade->s.weapon);
    const float radius = (float)weapDef->iExplosionRadius;
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        gentity_t *const ent = &g_entities[i];
        if (!ent->r.inuse || Vec3DistanceSq(ent->r.currentOrigin, grenade->r.currentOrigin) >= radius * radius)
            continue;
        Scr_AddString(weapDef->szInternalName);
        Scr_AddEntity(grenade->parent);
        Scr_AddEntity(grenade);
        Scr_Notify(ent, SL_FindString("grenade danger"), 3);
    }
}

static int32_t HitTime(const trace_t &trace)
{
    return level.previousTime + (int32_t)((double)(level.time - level.previousTime) * trace.fraction);
}

static void RollOntoPlane(const float *normal, float *angles)
{
    float right[3];
    float up[3];
    AngleVectors(angles, nullptr, right, up);
    angles[2] = (float)(FloatAtan2(Vec3Dot(normal, right), Vec3Dot(normal, up)) * 180.0 / 3.141592741012573);
}

// jb_mp_s: 0x10173280
static void MissileLandAnglesFlatMaintainingDirection(const gentity_t *ent, const trace_t &trace, float *angles)
{
    gi.evaluateTrajectory(&ent->s.lerp.apos, HitTime(trace), angles);
    angles[0] = PitchForYawOnNormal(angles[1], trace.normal);
    angles[2] = 0.0f;
    RollOntoPlane(trace.normal, angles);
}

// jb_mp_s: 0x101733B0
static void MissileLandAnglesFlat(const gentity_t *ent, const trace_t &trace, float *angles)
{
    gi.evaluateTrajectory(&ent->s.lerp.apos, HitTime(trace), angles);
    // The nearest direction in the plane. jb_mp_s: 0x1026CAD0
    float forward[3];
    AngleVectors(angles, forward, nullptr, nullptr);
    float onPlane[3];
    Vec3Mad(forward, -Vec3Dot(forward, trace.normal), trace.normal, onPlane);
    vectoangles(onPlane, angles);
    RollOntoPlane(trace.normal, angles);
}

// jb_mp_s: 0x101734E0
static void MissileLandAngles(gentity_t *ent, const trace_t &trace, float *angles, bool forceAlign)
{
    constexpr float ADJUST_PITCH_DIFF = 80.0f;
    const int32_t hitTime = HitTime(trace);
    trajectory_t &apos = ent->s.lerp.apos;
    gi.evaluateTrajectory(&apos, hitTime, angles);
    if (trace.normal[2] <= 0.1f)
    {
        if (!forceAlign)
            apos.trDelta[0] = AngleNormalize360((float)((G_rand() & 0x7F) - 63) + apos.trDelta[0]);
        return;
    }
    const float surfacePitch = PitchForYawOnNormal(angles[1], trace.normal);
    const float angleDelta = AngleSubtract(surfacePitch, angles[0]);
    const float difference = std::fabs(angleDelta);
    if (!forceAlign)
    {
        Vec3Copy(angles, apos.trBase);
        apos.trTime = hitTime;
        const float factor = G_random() * 0.3f + 0.85f;
        apos.trDelta[0] *= difference >= ADJUST_PITCH_DIFF ? factor : -factor;
    }
    angles[0] = AngleNormalize180(angles[0]);
    if (forceAlign || difference < 45.0f)
        angles[0] = AngleNormalize360(std::fabs(angles[0]) <= 90.0f ? surfacePitch : surfacePitch + 180.0f);
    else if (difference < ADJUST_PITCH_DIFF)
        angles[0] = AngleNormalize360(angleDelta * 0.25f + angles[0]);
    else
        angles[0] = AngleNormalize360(angles[0]);
}

// true: it made a noise. jb_mp_s: 0x10175DB0
static bool BounceMissile(gentity_t *ent, const trace_t &trace)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(ent->s.weapon);
    const bool inWater = G_IsInWater(ent->r.currentOrigin);
    const int32_t surfType = SURF_TYPEINDEX(trace.surfaceFlags);
    float velocity[3];
    gi.evaluateTrajectoryDelta(&ent->s.lerp.pos, HitTime(trace), velocity);
    const float dot = Vec3Dot(velocity, trace.normal);
    float *const delta = ent->s.lerp.pos.trDelta;
    Vec3Mad(velocity, -2.0f * dot, trace.normal, delta);

    // It does not come to rest on a player.
    const bool mayStick = !(weapDef->stickiness && trace.hitType == TRACE_HITTYPE_ENTITY && trace.hitId < com_playerSlots);
    if (mayStick && (weapDef->stickiness == WEAPSTICKINESS_ALL || trace.normal[2] > 0.7f))
        ent->s.groundEntityNum = G_TraceEntityNum(trace);

    float angles[3];
    if (ent->s.lerp.eFlags & EF_MISSILE_BOUNCE)
    {
        const float speed = Vec3Length(velocity);
        if (speed > 0.0f && dot <= 0.0f)
        {
            const float straight = dot / -speed;
            const float parallel = weapDef->parallelBounce[surfType];
            Vec3Scale(delta, (weapDef->perpendicularBounce[surfType] - parallel) * straight + parallel, delta);
        }
        if (mayStick
            && (weapDef->stickiness == WEAPSTICKINESS_ALL
                || (trace.normal[2] > 0.7f
                    && (weapDef->stickiness == WEAPSTICKINESS_GROUND
                        || weapDef->stickiness == WEAPSTICKINESS_GROUND_WITH_YAW || Vec3Length(delta) < 20.0f))))
        {
            G_SetOrigin(ent, ent->r.currentOrigin);
            if (weapDef->stickiness == WEAPSTICKINESS_GROUND_WITH_YAW)
                MissileLandAnglesFlatMaintainingDirection(ent, trace, angles);
            else if (weapDef->stickiness)
                MissileLandAnglesFlat(ent, trace, angles);
            else
                MissileLandAngles(ent, trace, angles, true);
            G_SetAngle(ent, angles);
            Vec3Copy(trace.normal, ent->missile.surfaceNormal);
            if (!weapDef->timedDetonation)
                ent->nextthink = 0;
            CheckGrenadeDanger(ent);
            return true;
        }
    }

    float offset[3];
    Vec3Scale(trace.normal, 0.1f, offset);
    offset[2] = std::fmin(offset[2], 0.0f);
    Vec3Add(ent->r.currentOrigin, offset, ent->r.currentOrigin);
    Vec3Copy(ent->r.currentOrigin, ent->s.lerp.pos.trBase);
    ent->s.lerp.pos.trTime = level.time;
    MissileLandAngles(ent, trace, angles, false);
    Vec3Copy(angles, ent->s.lerp.apos.trBase);
    ent->s.lerp.apos.trTime = level.time;
    if (inWater)
        return false;
    float change[3];
    Vec3Sub(delta, velocity, change);
    return Vec3Length(change) > 100.0f;
}

// jb_mp_s: 0x10181190
static bool LogAccuracyHit(const gentity_t *target, const gentity_t *attacker)
{
    return target->takedamage && target != attacker && target->client && attacker->client
        && target->client->ps.pm_type < PM_DEAD && !OnSameTeam(target, attacker);
}

// jb_mp_s: 0x10176E40
static void MissileImpact(gentity_t *ent, trace_t &trace, const float *dir, const float *endpos)
{
    gentity_t *const other = &g_entities[G_TraceEntityNum(trace)];
    const WeaponDef *const weapDef = gi.getWeaponDef(ent->s.weapon);
    const bool isJavelin = ent->s.eType == ET_MISSILE && weapDef->guidedMissileType == GUIDED_MISSILE_JAVELIN;
    bool explodes = weapDef->bProjImpactExplode != 0;
    int32_t explosionType = weapDef->projExplosion;
    int32_t mod;
    ent->s.surfType = SURF_TYPEINDEX(trace.surfaceFlags);

    // Too near to go off.
    if ((weapDef->iProjectileActivateDist > 0 && ent->missile.travelDist < (float)weapDef->iProjectileActivateDist)
        || (isJavelin && !ent->missile.stage))
    {
        explosionType = WEAPPROJEXP_DUD;
        explodes = false;
        ent->missile.travelDist = -1.0e10f;
        mod = MOD_IMPACT;
    }
    else
    {
        mod = explodes ? entityHandlers[ent->handler].methodOfDeath : (int32_t)MOD_IMPACT;
    }
    const hitLocation_t hitLoc = mod == MOD_IMPACT ? (hitLocation_t)trace.partGroup : HITLOC_NONE;

    if (!other->takedamage && (ent->s.lerp.eFlags & EF_MISSILE_BOUNCE) && !explodes && !CheckCrumpleMissile(ent, trace))
    {
        if (BounceMissile(ent, trace) && !trace.startsolid)
            G_AddEvent(ent, EV_GRENADE_BOUNCE, ent->s.surfType);
        if (weapDef->iProjectileActivateDist > 0 && ent->s.lerp.pos.trType == TR_STATIONARY)
        {
            G_AddEvent(ent, EV_CHANGE_TO_DUD, DirToByte(trace.normal));
            ent->freeAfterEvent = 1;
        }
        return;
    }

    gentity_t *const owner = ent->r.ownerNum == ENTITYNUM_NONE ? nullptr : &g_entities[ent->r.ownerNum];
    bool hitClient = false;
    if (other->takedamage)
    {
        if (weapDef->damage)
        {
            hitClient = owner && LogAccuracyHit(other, owner);
            float velocity[3];
            gi.evaluateTrajectoryDelta(&ent->s.lerp.pos, level.time, velocity);
            const float speed = Vec3Length(velocity);
            if (speed == 0.0f)
                velocity[2] = 1.0f;
            if (weapDef->weapType != WEAPTYPE_GRENADE || speed > g_minGrenadeDamageSpeed.current.value)
                G_Damage(other, ent, owner, velocity, ent->r.currentOrigin, weapDef->damage, 0, mod, ent->s.weapon,
                    hitLoc, trace.modelIndex, trace.partName, 0);
        }
        if (!explodes)
        {
            if (other->client && !trace.surfaceFlags)
                trace.surfaceFlags = (uint32_t)SURF_TYPE_FLESH << SURF_TYPE_SHIFT;
            if (!CheckCrumpleMissile(ent, trace))
            {
                if (BounceMissile(ent, trace) && !trace.startsolid)
                    G_AddEvent(ent, EV_GRENADE_BOUNCE, ent->s.surfType);
                return;
            }
        }
    }

    if (weapDef->damage)
        G_CheckHitTriggerDamage(owner ? owner : G_WorldEntity(), ent->r.currentOrigin, endpos, weapDef->damage, mod);

    const bool noMarks = hitClient || trace.partName;
    const bool upwards = weapDef->projExplosionEffectForceNormalUp
        || (isJavelin && !ent->missile.flightMode && ent->missile.target == other);
    const int32_t normal = DirToByte(upwards ? s_up : trace.normal);
    switch (explosionType)
    {
    case WEAPPROJEXP_GRENADE:
    case WEAPPROJEXP_7:
        G_AddEvent(ent, EV_GRENADE_EXPLODE, normal);
        break;
    case WEAPPROJEXP_ROCKET:
        G_AddEvent(ent, noMarks ? EV_ROCKET_EXPLODE_NOMARKS : EV_ROCKET_EXPLODE, normal);
        break;
    case WEAPPROJEXP_CUSTOM:
        G_AddEvent(ent, noMarks ? EV_CUSTOM_EXPLODE_NOMARKS : EV_CUSTOM_EXPLODE, normal);
        break;
    case WEAPPROJEXP_FLASHBANG:
        G_AddEvent(ent, EV_FLASHBANG_EXPLODE, normal);
        break;
    case WEAPPROJEXP_DUD:
        if (isJavelin)
        {
            float back[3];
            Vec3NormalizeTo(ent->s.lerp.pos.trDelta, back);
            Vec3Scale(back, -1.0f, back);
            G_AddEvent(ent, EV_DUD_IMPACT, DirToByte(back));
        }
        else
        {
            G_AddEvent(ent, EV_DUD_EXPLODE, normal);
        }
        break;
    default:
        break;
    }
    ent->s.surfType = SURF_TYPEINDEX(trace.surfaceFlags);
    Scr_Notify(ent, SL_FindString("death"), 0);
    ent->freeAfterEvent = 1;
    ent->s.lerp.eFlags = (ent->s.lerp.eFlags ^ EF_TELEPORT_BIT) | EF_MISSILE_EXPLODED;
    G_SetOrigin(ent, endpos);

    if (explodes && weapDef->iExplosionInnerDamage && ent->parent)
    {
        const float scale = ExplosionScale(ent->parent, weapDef);
        G_RadiusDamage(endpos, ent, ent->parent, scale * (float)weapDef->iExplosionInnerDamage,
            scale * (float)weapDef->iExplosionOuterDamage, scale * (float)weapDef->iExplosionRadius,
            DamageConeCos(weapDef), dir, other, GetSplashMethodOfDeath(ent), -1);
        Scr_AddInt(weapDef->iExplosionRadius);
        Scr_AddVector(endpos);
        Scr_AddString(weapDef->szInternalName);
        Scr_Notify(ent->parent, SL_FindString("projectile_impact"), 3);
    }
    if (explosionType == WEAPPROJEXP_FLASHBANG)
        G_FlashbangBlast(ent->r.currentOrigin, (float)weapDef->iExplosionRadius, (float)weapDef->iExplosionRadiusMin,
            ent->parent, ent->missile.team);
    SV_LinkEntity(ent);
}

// ---- flight ----

// The time a rocket needs to reach its speed is over. jb_mp_s: 0x101719C0
static bool MissileIsReadyForSteering(const gentity_t *ent)
{
    return gi.getWeaponDef(ent->s.weapon)->timeToAccelerate - (float)(level.time - ent->s.lerp.pos.trTime) * 0.001f
        <= 0.0f;
}

// ---- attractors ----

constexpr uint32_t MAX_MISSILE_ATTRACTORS = 32;

struct missileAttractor_t
{
    bool inUse;
    bool isAttractor;
    int32_t entnum; // ENTITYNUM_NONE: at origin
    float origin[3];
    float strength;
    float maxDist;
};
static missileAttractor_t s_attractors[MAX_MISSILE_ATTRACTORS]; // 0x11A402E0

void Missile_InitAttractors()
{
    memset(s_attractors, 0, sizeof(s_attractors));
}

// jb_mp_s: 0x101717C0
void Missile_FreeAttractorRefs(gentity_t *ent)
{
    for (missileAttractor_t &attractor : s_attractors)
    {
        if (attractor.inUse && attractor.entnum == ent->s.number)
            attractor = {};
    }
}

// jb_mp_s: 0x10174D80
static uint32_t Missile_GetFreeAttractor()
{
    uint32_t index = 0;
    while (index < MAX_MISSILE_ATTRACTORS && s_attractors[index].inUse)
        ++index;
    if (index == MAX_MISSILE_ATTRACTORS)
        Scr_Error(va("Ran out of attractor/repulsors.  Max allowed: %i", (int32_t)MAX_MISSILE_ATTRACTORS));
    return index;
}

// missile_createattractorent( entity, strength, maxDist ) and the three like it.
// jb_mp_s: 0x10175150, 0x10174F80, 0x10175070, 0x10174E90
template <bool IsAttractor, bool AtEntity>
void Scr_MissileCreateAttractor()
{
    const uint32_t index = Missile_GetFreeAttractor();
    missileAttractor_t &attractor = s_attractors[index];
    attractor.isAttractor = IsAttractor;
    if constexpr (AtEntity)
    {
        attractor.entnum = Scr_GetEntity(0)->s.number;
    }
    else
    {
        attractor.entnum = ENTITYNUM_NONE;
        Scr_GetVector(0, attractor.origin);
    }
    attractor.strength = Scr_GetFloat(1);
    attractor.maxDist = Scr_GetFloat(2);
    if (attractor.maxDist <= 0.0f)
        Scr_ParamError(2, "maxDist must be greater than zero");
    attractor.inUse = true;
    Scr_AddInt((int32_t)index);
}
template void Scr_MissileCreateAttractor<true, true>();
template void Scr_MissileCreateAttractor<true, false>();
template void Scr_MissileCreateAttractor<false, true>();
template void Scr_MissileCreateAttractor<false, false>();

// jb_mp_s: 0x10174E10
void Scr_MissileDeleteAttractor()
{
    const uint32_t index = (uint32_t)Scr_GetInt(0);
    if (index >= MAX_MISSILE_ATTRACTORS)
        Scr_ParamError(0, "Invalid attractor or repulsor");
    s_attractors[index] = {};
}

// The unit vector; 0 0 0 for a zero one.
static float DirectionOf(const float *v, float *direction)
{
    const float length = Vec3Length(v);
    if (length == 0.0f)
        Vec3Clear(direction);
    else
        Vec3Scale(v, 1.0f / length, direction);
    return length;
}

// Only rockets that have lost their way feel them. jb_mp_s: 0x10172820
static void Missile_ApplyAttractorsRepulsors(gentity_t *missile)
{
    constexpr float NEAR_ZERO = 0.0000099999997f;
    const float projectileSpeed = (float)gi.getWeaponDef(missile->s.weapon)->iProjectileSpeed;
    trajectory_t &pos = missile->s.lerp.pos;
    float forward[3];
    if (DirectionOf(pos.trDelta, forward) < NEAR_ZERO)
        return;
    float force[3]{};
    for (const missileAttractor_t &attractor : s_attractors)
    {
        if (!attractor.inUse)
            continue;
        const float *const origin =
            attractor.entnum == ENTITYNUM_NONE ? attractor.origin : g_entities[attractor.entnum].r.currentOrigin;
        float delta[3];
        Vec3Sub(origin, pos.trBase, delta);
        const float forwardDist = Vec3Dot(delta, forward);
        if (forwardDist <= 0.0f)
            continue;
        float side[3];
        Vec3Mad(delta, -forwardDist, forward, side);
        float sideDir[3];
        float sideDist = DirectionOf(side, sideDir);
        if (sideDist < NEAR_ZERO)
        {
            if (attractor.isAttractor)
                continue;
            Vec3Set(sideDir, 0.0f, 0.0f, -1.0f);
        }
        // Never pushed into the ground.
        if (!attractor.isAttractor && sideDir[2] > 0.0f)
        {
            Vec3Set(sideDir, 0.0f, 0.0f, -1.0f);
            sideDist = 0.0f;
        }
        const float distance = Vec3Length(delta);
        if (distance > attractor.maxDist)
            continue;
        float amount = (float)(1.0 - (double)distance / attractor.maxDist);
        amount = amount * attractor.strength;
        const float tangent = std::fabs(sideDist) / forwardDist;
        float angle = (float)std::atan((double)tangent);
        angle = (float)((double)angle * 0.6366202831268311); // 1: at a right angle
        amount = (float)((attractor.isAttractor ? (double)angle : (double)angle - 1.0) * amount);
        if (attractor.isAttractor)
        {
            const float speedToMeet = (float)((double)projectileSpeed * sideDist / forwardDist);
            const float maximum = (float)(speedToMeet * 20.0);
            if (amount >= maximum)
                amount = maximum;
        }
        Vec3Mad(force, amount, sideDir, force);
    }
    if (force[0] == 0.0f && force[1] == 0.0f && force[2] == 0.0f)
        return;
    Vec3Mad(pos.trDelta, MISSILE_FRAME, force, pos.trDelta);
    DirectionOf(pos.trDelta, forward);
    Vec3Scale(forward, projectileSpeed, pos.trDelta);
    vectoangles(forward, missile->s.lerp.apos.trBase);
}

// ---- steering ----

// The DLL's own clamp. jb_mp_s: 0x10006EC0
static float ClampSteering(float value, float minimum, float maximum)
{
    const float limited = value < maximum ? value : maximum;
    return minimum < value ? limited : minimum;
}

static float Vec2DirectionOf(const float *v, float *direction) // jb_mp_s: 0x1026C6F0
{
    const float length = Vec2Length(v);
    if (length == 0.0f)
    {
        direction[0] = 0.0f;
        direction[1] = 0.0f;
        return length;
    }
    const float scale = 1.0f / length;
    direction[0] = v[0] * scale;
    direction[1] = v[1] * scale;
    return length;
}

// toTarget here and below: in front, to the right, up. jb_mp_s: 0x10171FE0
static void MissileHorzSteerToTarget(const gentity_t *ent, const float *right, const float *toTarget, float horzSpeed,
    float *steer)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(ent->s.weapon);
    const float maxAccel = weapDef->maxSteeringAccel;
    const float maxSpeed = (float)weapDef->iProjectileSpeed;
    // Of the circle that leads to the target
    float radius = 3.4028235e38f;
    if (toTarget[1] != 0.0f)
        radius = (float)(Vec2Dot(toTarget, toTarget) / (toTarget[1] * 2.0));
    const float tightestRadius = (float)((double)maxSpeed * maxSpeed / maxAccel);
    float accel;
    if (toTarget[0] <= 0.0f)
    {
        // Too near and behind: it flies on until it can turn.
        if (tightestRadius + 60.0 > std::fabs(radius))
            return;
        accel = toTarget[1] <= 0.0f ? -maxAccel : maxAccel;
    }
    else
    {
        if (toTarget[1] == 0.0f || tightestRadius > std::fabs(radius))
            return;
        accel = ClampSteering((float)(horzSpeed * 2.0 * horzSpeed / radius), -maxAccel, maxAccel);
    }
    steer[0] = right[0] * accel;
    steer[1] = right[1] * accel;
}

// jb_mp_s: 0x10171F00
static void MissileVerticalSteerToTarget(const gentity_t *ent, const float *toTargetDir, float horzDist, float vertDist,
    float horzSpeed, float *steer)
{
    if (toTargetDir[0] < 0.0f)
        return;
    const float maxAccel = gi.getWeaponDef(ent->s.weapon)->maxSteeringAccel;
    const float speedToTarget = toTargetDir[0] * horzSpeed;
    const float wishSpeed = (float)((double)std::fabs(speedToTarget) * vertDist / horzDist);
    const float accel = (float)(((double)wishSpeed - ent->s.lerp.pos.trDelta[2]) * 20.0);
    steer[2] = ClampSteering(accel, -maxAccel, maxAccel);
}

// jb_mp_s: 0x101725F0
static void MissileVerticalSteering(gentity_t *ent, const float *toTarget, float horzSpeed, float *steer)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(ent->s.weapon);
    trajectory_t &pos = ent->s.lerp.pos;
    float direction[2];
    const float horzDist = Vec2DirectionOf(toTarget, direction);
    steer[2] = 0.0f;
    if (horzDist == 0.0f)
        return;
    if (weapDef->guidedMissileType != GUIDED_MISSILE_SIDEWINDER && weapDef->guidedMissileType != GUIDED_MISSILE_HELLFIRE)
        return;
    // trDuration: the climb is over.
    if (weapDef->guidedMissileType == GUIDED_MISSILE_SIDEWINDER || pos.trDuration)
    {
        MissileVerticalSteerToTarget(ent, direction, horzDist, toTarget[2], horzSpeed, steer);
        return;
    }
    const float maxAccel = weapDef->maxSteeringAccel;
    const float distance = toTarget[0] <= 0.0f || horzSpeed == 0.0f ? horzDist : toTarget[0];
    const float minTime = distance / (float)weapDef->iProjectileSpeed;
    const float straightSpeed = toTarget[2] / minTime;
    float maxVertSpeed = (float)((double)straightSpeed + maxAccel * 0.5 * minTime);
    maxVertSpeed = (float)(maxVertSpeed * 0.8999999761581421);
    const double steepest = (double)missileHellfireMaxSlope.current.value * horzSpeed;
    if (maxVertSpeed > steepest)
        maxVertSpeed = (float)steepest;
    if (maxVertSpeed <= pos.trDelta[2])
        pos.trDuration = 1;
    else
        steer[2] = ClampSteering((float)(((double)maxVertSpeed - pos.trDelta[2]) * 20.0), -maxAccel,
            missileHellfireUpAccel.current.value);
}

enum missileStage_t : int32_t
{
    MISSILESTAGE_SOFTLAUNCH = 0,
    MISSILESTAGE_ASCENT = 1,
    MISSILESTAGE_DESCENT = 2,
};

static void GetTargetPosition(const gentity_t *ent, float *result)
{
    Vec3Add(ent->missile.target->r.currentOrigin, ent->missile.targetOffset, result);
}

static float JavelinClimbCeiling(const gentity_t *ent)
{
    return ent->missile.flightMode == MISSILEFLIGHTMODE_DIRECT ? missileJavClimbCeilingDirect.current.value
                                                               : missileJavClimbCeilingTop.current.value;
}

// jb_mp_s: 0x10173910
static bool JavelinClimbExceededAngle(const gentity_t *ent, const float *targetPos)
{
    const float limit = ent->missile.flightMode ? missileJavClimbAngleDirect.current.value
                                                : missileJavClimbAngleTop.current.value;
    const trajectory_t &pos = ent->s.lerp.pos;
    float direction[2];
    Vec2DirectionOf(pos.trDelta, direction);
    float toTarget[3];
    Vec3Sub(targetPos, pos.trBase, toTarget);
    const float tangent = Vec2Dot(toTarget, direction) / toTarget[2];
    const float radians = (float)std::atan((double)tangent);
    const float degrees = (float)(radians * 57.2957763671875);
    if (limit <= std::fabs(degrees))
        return false;
    if (missileDebugText.current.enabled)
        gi.print(15, "Javelin: *** Exceeded climb angle ***\n");
    return true;
}

// jb_mp_s: 0x10173A70
static bool JavelinClimbEnd(const gentity_t *ent, const float *targetPos)
{
    const float *const origin = ent->s.lerp.pos.trBase;
    const float height = (float)((double)origin[2] - targetPos[2] - ent->missile.targetOffset[2]);
    if (height <= JavelinClimbCeiling(ent))
        return false;
    if (JavelinClimbExceededAngle(ent, targetPos))
        return true;
    if (std::sqrt(Vec2DistanceSq(targetPos, origin)) >= 400.0f)
        return false;
    if (missileDebugText.current.enabled)
        gi.print(15, "Javelin: *** Exceeded climb distance ***\n");
    return true;
}

// Where it climbs to: above the target, and a little to the one who fired. jb_mp_s: 0x10172470
static void JavelinClimbOffset(const gentity_t *ent, float *targetPos)
{
    if (!ent->missile.flightMode)
    {
        targetPos[2] += missileJavClimbHeightTop.current.value;
        return;
    }
    targetPos[2] += missileJavClimbHeightDirect.current.value;
    const float *const from = ent->missile.target->s.lerp.pos.trBase;
    const float *const owner = g_entities[ent->r.ownerNum].s.lerp.pos.trBase;
    float toOwner[2] = { owner[0] - from[0], owner[1] - from[1] };
    Vec2Normalize(toOwner);
    const float scale = missileJavClimbToOwner.current.value;
    targetPos[0] += scale * toOwner[0];
    targetPos[1] += scale * toOwner[1];
}

static void VecToQuat(const float *direction, float *quat)
{
    float angles[3];
    float axis[3][3];
    vectoangles(direction, angles);
    anim_math::AnglesToAxis(angles, axis);
    anim_math::AxisToQuat(axis, quat);
}

// Turns the direction as far as a frame allows. Returns the difference, 0 when it is reached. jb_mp_s: 0x10173B70
static float JavelinRotateDir(const gentity_t *ent, const float *currentDir, const float *targetDir, float *result)
{
    const float maxRate = ent->missile.flightMode ? missileJavTurnRateDirect.current.value
                                                  : missileJavTurnRateTop.current.value;
    const bool print = missileDebugText.current.enabled;
    const float dot = Vec3Dot(currentDir, targetDir);
    const float difference = (float)((1.0 - (dot + 1.0) * 0.5) * 180.0);
    if (difference <= 0.1000000014901161)
    {
        Vec3Copy(targetDir, result);
        if (print)
            gi.print(15, va("dot:%.2f ", difference));
        return 0.0f;
    }
    const float targetRate = (float)(difference / 0.05000000074505806);
    if (maxRate > targetRate)
    {
        Vec3Copy(targetDir, result);
        if (print)
            gi.print(15, va("dot:%.2f (%.0f > %.0f) ", difference, maxRate, targetRate));
        return 0.0f;
    }
    const float fraction = maxRate / targetRate;
    if (print)
        gi.print(15, va("dot:%.2f frac:%.2f =%.0f/%.0f ", difference, fraction, maxRate, targetRate));
    float from[4];
    float to[4];
    float quat[4];
    VecToQuat(currentDir, from);
    VecToQuat(targetDir, to);
    QuatSlerp(from, to, fraction, quat);
    const float length = (float)std::sqrt((float)((double)quat[0] * quat[0] + (double)quat[1] * quat[1]
        + (double)quat[2] * quat[2] + (double)quat[3] * quat[3]));
    if (length != 0.0f)
    {
        const float scale = 1.0f / length;
        for (float &value : quat)
            value *= scale;
    }
    const double x = quat[0], y = quat[1], z = quat[2], w = quat[3];
    result[0] = (float)(1.0 - (y * y + z * z) * 2.0);
    result[1] = (float)((w * z + x * y) * 2.0);
    result[2] = (float)((x * z - w * y) * 2.0);
    return difference;
}

// jb_mp_s: 0x10173FF0
static void JavelinRotateVelocity(gentity_t *ent, const float *targetDir)
{
    float *const velocity = ent->s.lerp.pos.trDelta;
    float direction[3];
    float speed = DirectionOf(velocity, direction);
    float result[3];
    const float difference = JavelinRotateDir(ent, direction, targetDir, result);
    if (difference < 30.0f)
    {
        const bool climbs = ent->missile.stage == MISSILESTAGE_ASCENT || velocity[2] > 0.0f;
        const float accel = climbs ? missileJavAccelClimb.current.value : missileJavAccelDescend.current.value;
        const float limit = climbs ? missileJavSpeedLimitClimb.current.value : missileJavSpeedLimitDescend.current.value;
        speed = (float)(accel * 0.05000000074505806 + speed);
        if (speed > limit)
            speed = limit;
    }
    speed = (float)((1.0 - difference / 180.0 * missileJavTurnDecel.current.value) * speed);
    Vec3Scale(result, speed, velocity);
}

// jb_mp_s: 0x10174210
static void JavelinSteering(gentity_t *ent, const WeaponDef *weapDef)
{
    trajectory_t &pos = ent->s.lerp.pos;
    const bool print = missileDebugText.current.enabled;
    if (ent->missile.stage == MISSILESTAGE_SOFTLAUNCH)
    {
        if (level.time - ent->s.lerp.u.missile.launchTime < weapDef->projIgnitionDelay)
        {
            if (print)
                gi.print(15, "Javelin: softlaunch\n");
            return;
        }
        ent->missile.stage = MISSILESTAGE_ASCENT;
        pos.trType = TR_INTERPOLATE;
        Vec3Copy(ent->r.currentOrigin, pos.trBase);
    }
    float targetPos[3];
    GetTargetPosition(ent, targetPos);
    if (ent->missile.stage == MISSILESTAGE_ASCENT)
    {
        if (JavelinClimbEnd(ent, targetPos))
            ent->missile.stage = MISSILESTAGE_DESCENT;
        else
            JavelinClimbOffset(ent, targetPos);
    }
    float toTarget[3];
    Vec3Sub(targetPos, pos.trBase, toTarget);
    Vec3Normalize(toTarget);
    JavelinRotateVelocity(ent, toTarget);
    if (print)
    {
        gi.print(15, va("Jav:%s h:%.0f/%.0f dist 2d:%.0f 3d:%.0f\n", ent->missile.stage == MISSILESTAGE_ASCENT ? "A" : "D",
            pos.trBase[2] - targetPos[2] - ent->missile.targetOffset[2], JavelinClimbCeiling(ent),
            std::sqrt(Vec2DistanceSq(targetPos, pos.trBase)), std::sqrt(Vec3DistanceSq(targetPos, pos.trBase))));
    }
}

// jb_mp_s: 0x101745B0
static void GuidedMissileSteering(gentity_t *ent)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(ent->s.weapon);
    if (!weapDef->guidedMissileType || !ent->missile.target || !ent->missile.target->r.inuse
        || !MissileIsReadyForSteering(ent))
        return;
    if (weapDef->guidedMissileType == GUIDED_MISSILE_JAVELIN)
    {
        JavelinSteering(ent, weapDef);
        return;
    }
    trajectory_t &pos = ent->s.lerp.pos;
    float forward[2];
    const float horzSpeed = Vec2DirectionOf(pos.trDelta, forward);
    const float right[2] = { forward[1], -forward[0] };
    float targetPos[3];
    GetTargetPosition(ent, targetPos);
    float delta[3];
    Vec3Sub(targetPos, pos.trBase, delta);
    const float toTarget[3] = { Vec2Dot(delta, forward), Vec2Dot(delta, right), delta[2] };
    float steer[3]{};
    MissileHorzSteerToTarget(ent, right, toTarget, horzSpeed, steer);
    MissileVerticalSteering(ent, toTarget, horzSpeed, steer);
    Vec3Mad(pos.trDelta, MISSILE_FRAME, steer, pos.trDelta);
}

// jb_mp_s: 0x10172EF0
static void RunMissile_Destabilize(gentity_t *missile)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(missile->s.weapon);
    trajectory_t &pos = missile->s.lerp.pos;
    const bool destabilized = (missile->flags & FL_MISSILE_DESTABILIZED) != 0;
    if (pos.trTime + (int32_t)missile->missile.time >= level.time)
    {
        if (!destabilized)
            return;
    }
    else
    {
        const float maximum = weapDef->destabilizationCurvatureMax;
        float *const curvature = missile->missile.curvature;
        float perturbation[3];
        if (destabilized)
        {
            // Now it turns the other way.
            for (float &value : perturbation)
                value = G_random() * maximum;
            const bool yawWasPositive = curvature[1] >= 0.0f;
            const bool pitchWasPositive = curvature[0] > 0.0f;
            curvature[0] = yawWasPositive ? perturbation[0] : -perturbation[0];
            curvature[1] = pitchWasPositive ? -perturbation[1] : perturbation[1];
            curvature[2] = perturbation[2];
        }
        else
        {
            for (int32_t i = 0; i < 3; ++i)
                curvature[i] = G_crandom() * maximum;
        }
        pos.trTime = level.time;
        missile->flags |= FL_MISSILE_DESTABILIZED;
        missile->missile.time = weapDef->destabilizationRateTime * 1000.0f;
    }
    float angles[3];
    Vec3Mad(missile->s.lerp.apos.trBase, MISSILE_FRAME, missile->missile.curvature, angles);
    G_SetAngle(missile, angles);
    float forward[3];
    AngleVectors(angles, forward, nullptr, nullptr);
    Vec3Scale(forward, (float)weapDef->iProjectileSpeed, pos.trDelta);
    Vec3Copy(missile->r.currentOrigin, pos.trBase);
    pos.trType = TR_INTERPOLATE;
    missile->s.lerp.apos.trType = TR_INTERPOLATE;
    Missile_ApplyAttractorsRepulsors(missile);
}

// Where it is at the end of the frame. jb_mp_s: 0x10174940
static void MissileTrajectory(gentity_t *ent, float *result)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(ent->s.weapon);
    trajectory_t &pos = ent->s.lerp.pos;
    if (level.time <= ent->s.lerp.u.missile.launchTime || pos.trType == TR_LINEAR
        || ent->handler != ENT_HANDLER_ROCKET)
    {
        gi.evaluateTrajectory(&pos, level.time, result);
        return;
    }
    if (weapDef->timeToAccelerate > 0.0f)
    {
        float forward[3];
        AngleVectors(ent->r.currentAngles, forward, nullptr, nullptr);
        const float speed = Vec3Dot(pos.trDelta, forward);
        const float maximum = (float)weapDef->iProjectileSpeed;
        const float gain = speed < maximum ? maximum / weapDef->timeToAccelerate * MISSILE_FRAME : maximum - speed;
        Vec3Mad(pos.trDelta, gain, forward, pos.trDelta);
    }
    if (weapDef->projectileCurvature > 0.0f)
        Vec3Mad(pos.trDelta, MISSILE_FRAME, ent->missile.curvature, pos.trDelta);
    GuidedMissileSteering(ent);
    if (weapDef->guidedMissileType != GUIDED_MISSILE_JAVELIN || ent->missile.stage)
    {
        Vec3Mad(pos.trBase, MISSILE_FRAME, pos.trDelta, pos.trBase);
        Vec3Copy(pos.trBase, result);
    }
    else
    {
        gi.evaluateTrajectory(&pos, level.time, result);
    }
    if (ent->s.lerp.apos.trType == TR_INTERPOLATE && MissileIsReadyForSteering(ent))
    {
        vectoangles(pos.trDelta, ent->r.currentAngles);
        G_SetAngle(ent, ent->r.currentAngles);
        ent->s.lerp.apos.trType = TR_INTERPOLATE;
    }
}

// jb_mp_s: 0x101775D0
void G_RunMissile(gentity_t *ent)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(ent->s.weapon);
    trajectory_t &pos = ent->s.lerp.pos;
    float *const origin = ent->r.currentOrigin;
    float end[3];
    trace_t trace;
    ent->s.un2.anonymous &= ~0xFFFF;

    if (ent->s.groundEntityNum != ENTITYNUM_WORLD && weapDef->stickiness == WEAPSTICKINESS_ALL)
    {
        const gentity_t &ground = g_entities[ent->s.groundEntityNum];
        if (ground.scr_vehicle)
        {
            pos.trType = ground.s.lerp.pos.trType;
            G_RunThink(ent);
            SV_LinkEntity(ent);
            return;
        }
    }
    // What it lies on may be gone.
    if (pos.trType == TR_STATIONARY && ent->s.groundEntityNum != ENTITYNUM_WORLD)
    {
        Vec3Mad(origin, -1.51, ent->missile.surfaceNormal, end);
        G_MissileTrace(&trace, origin, end, ent->r.ownerNum, (uint32_t)ent->clipmask);
        if (trace.fraction == 1.0f)
        {
            pos.trType = TR_GRAVITY;
            pos.trTime = level.time;
            pos.trDuration = 0;
            Vec3Copy(origin, pos.trBase);
            Vec3Clear(pos.trDelta);
        }
    }

    float oldOrigin[3];
    Vec3Copy(origin, oldOrigin);
    MissileTrajectory(ent, end);
    float dir[3];
    Vec3Sub(end, origin, dir);
    if (Vec3Normalize(dir) < 0.005f)
    {
        G_RunThink(ent);
        return;
    }
    const bool noSplash = std::fabs(pos.trDelta[2]) <= 30.0f || G_IsInWater(origin);
    G_MissileTrace(&trace, origin, end, ent->r.ownerNum,
        (uint32_t)ent->clipmask | (noSplash ? 0u : (uint32_t)CONTENTS_WATER));
    if (SURF_TYPEINDEX(trace.surfaceFlags) == SURF_TYPE_WATER)
    {
        // jb_mp_s: 0x10176470
        gentity_t *const splash = G_TempEntity(origin, EV_GRENADE_BOUNCE);
        splash->s.eventParm = DirToByte(trace.normal);
        splash->s.un1.eventParm2 = 0;
        splash->s.surfType = SURF_TYPE_WATER;
        splash->s.otherEntityNum = ent->s.number;
        G_MissileTrace(&trace, origin, end, ent->r.ownerNum, (uint32_t)ent->clipmask);
    }
    const int32_t methodOfDeath = entityHandlers[ent->handler].methodOfDeath;
    gentity_t &hit = g_entities[G_TraceEntityNum(trace)];
    if (methodOfDeath == MOD_GRENADE && (hit.flags & FL_GLASS))
    {
        // jb_mp_s: 0x10174D30
        const uint32_t contents = hit.r.contents;
        hit.r.contents = 0;
        G_MissileTrace(&trace, origin, end, ent->r.ownerNum, (uint32_t)ent->clipmask);
        hit.r.contents = contents;
    }

    Vec3Lerp(origin, end, trace.fraction, origin);
    float endpos[3];
    Vec3Copy(origin, endpos);
    if (ent->s.lerp.eFlags & EF_MISSILE_BOUNCE)
    {
        // It is kept 1.5 units away from what it touches.
        trace_t second;
        float from[3];
        float to[3];
        if (weapDef->stickiness == WEAPSTICKINESS_ALL)
        {
            if (trace.fraction < 1.0f)
            {
                Vec3Mad(origin, 0.01, trace.normal, from);
                Vec3Mad(origin, -1.5, trace.normal, to);
                G_MissileTrace(&second, from, to, ent->r.ownerNum, (uint32_t)ent->clipmask);
                if (second.fraction != 1.0f)
                {
                    trace = second;
                    Vec3Lerp(from, to, second.fraction, endpos);
                    float offset[3];
                    Vec3Sub(endpos, to, offset);
                    Vec3Add(pos.trBase, offset, pos.trBase);
                    Vec3Add(endpos, offset, origin);
                }
            }
        }
        else if (trace.fraction == 1.0f || (trace.fraction < 1.0f && trace.normal[2] > 0.7f))
        {
            Vec3Copy(origin, from);
            Vec3Copy(origin, to);
            from[2] += 0.01f;
            to[2] -= 1.5f;
            G_MissileTrace(&second, from, to, ent->r.ownerNum, (uint32_t)ent->clipmask);
            if (second.fraction != 1.0f)
            {
                trace = second;
                Vec3Lerp(from, to, second.fraction, endpos);
                pos.trBase[2] += endpos[2] + 1.5f - origin[2];
                Vec3Copy(endpos, origin);
                origin[2] += 1.5f;
            }
        }
    }
    SV_LinkEntity(ent);

    if (weapDef->iProjectileActivateDist > 0)
    {
        float way[3];
        Vec3Sub(endpos, oldOrigin, way);
        ent->missile.travelDist += Vec3Length(way);
    }
    if (methodOfDeath == MOD_GRENADE)
        G_GrenadeTouchTriggerDamage(ent, oldOrigin, origin, weapDef->iExplosionInnerDamage, MOD_GRENADE);

    if (trace.fraction == 1.0f)
    {
        if (Vec3Length(pos.trDelta) != 0.0f)
        {
            ent->s.groundEntityNum = ENTITYNUM_NONE;
            if (weapDef->weapType == WEAPTYPE_PROJECTILE && !(ent->flags & FL_STABLE_MISSILES)
                && !weapDef->guidedMissileType)
                RunMissile_Destabilize(ent);
        }
        G_RunThink(ent);
        return;
    }
    if (trace.surfaceFlags & SURF_NOIMPACT)
    {
        Scr_Notify(ent, SL_FindString("death"), 0);
        G_FreeEntity(ent);
        return;
    }
    MissileImpact(ent, trace, dir, endpos);
    if (ent->s.eType == ET_MISSILE)
        G_RunThink(ent);
}

// ---- start ----

// The client does not draw it before, so that it does not come out of his face.
static int32_t CalcMissileNoDrawTime(float speed)
{
    return std::clamp((int32_t)(speed * -35.0 / 600.0 + 85.0), 20, 50);
}

// jb_mp_s: 0x10171DD0
static void G_InitGrenadeEntity(gentity_t *parent, gentity_t *grenade)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(grenade->s.weapon);
    grenade->s.eType = ET_MISSILE;
    grenade->s.lerp.eFlags = EF_MISSILE_BOUNCE;
    grenade->s.lerp.u.missile.launchTime = level.time;
    grenade->s.lerp.u.missile.pinTime = parent->client ? parent->client->ps.launchTime : level.time;
    grenade->r.contents = 0x2100;
    for (int32_t i = 0; i < 3; ++i)
    {
        grenade->r.mins[i] = -1.5f;
        grenade->r.maxs[i] = 1.5f;
    }
    // One that was thrown back belongs to the one who threw it first.
    int32_t ownerNum = parent->s.number;
    if (parent->client && parent->client->ps.grenadeTimeLeft < 0
        && parent->client->ps.throwBackGrenadeOwner != ENTITYNUM_NONE)
        ownerNum = parent->client->ps.throwBackGrenadeOwner;
    grenade->r.ownerNum = ownerNum;
    grenade->parent = &g_entities[ownerNum];
    grenade->clipmask = (int32_t)MASK_MISSILE;
    grenade->handler = ENT_HANDLER_GRENADE;
    grenade->missile.target = nullptr;
    grenade->r.svFlags = SVF_CAPSULE;
    if (weapDef->bCanThrowBack || weapDef->bCanReclaim)
    {
        // It can be picked up. jb_mp_s: 0x10171880
        for (int32_t i = 0; i < 3; ++i)
        {
            grenade->r.mins[i] = -1.0f;
            grenade->r.maxs[i] = 1.0f;
        }
        grenade->r.contents |= CONTENTS_TRIGGER_USE;
        grenade->s.index = grenade->s.weapon;
        grenade->s.clientNum = com_playerSlots;
    }
    grenade->missile.team = parent->client ? parent->client->sess.cs.team : TEAM_FREE;
}

// jb_mp_s: 0x101721E0
static void G_InitGrenadeMovement(gentity_t *grenade, const float *start, const float *dir, bool rotate)
{
    grenade->missile.travelDist = 0.0f;
    G_SetOrigin(grenade, start);
    trajectory_t &pos = grenade->s.lerp.pos;
    trajectory_t &apos = grenade->s.lerp.apos;
    pos.trType = TR_GRAVITY;
    pos.trTime = level.time;
    Vec3Copy(dir, pos.trDelta);
    float *const angles = grenade->r.currentAngles;
    vectoangles(dir, angles);
    SnapVector(pos.trDelta);
    G_SetAngle(grenade, angles);
    if (!rotate)
        return;
    apos.trType = TR_LINEAR;
    apos.trTime = level.time;
    apos.trBase[0] = AngleNormalize360(apos.trBase[0] - 120.0f);
    const float pitchSpeed = G_random() * 480.0f + 320.0f;
    apos.trDelta[0] = (float)(2 * (2 * G_rand() / 0x8000) - 1) * pitchSpeed;
    apos.trDelta[1] = 0.0f;
    const float rollSpeed = G_random() * 360.0f + 180.0f;
    apos.trDelta[2] = (float)(2 * (2 * G_rand() / 0x8000) - 1) * rollSpeed;
    Vec3Copy(apos.trBase, angles);
}

// jb_mp_s: 0x10171690
static void InitGrenadeTimer(gentity_t *parent, gentity_t *grenade, const WeaponDef *weapDef, int32_t time)
{
    int32_t &fuseTime = grenade->s.lerp.u.missile.fuseTime;
    if (!weapDef->iProjectileActivateDist || time > 0)
    {
        if (parent->client && !weapDef->timedDetonation)
        {
            parent->client->ps.grenadeTimeLeft = 0;
        }
        else if (parent->client && parent->client->ps.grenadeTimeLeft)
        {
            fuseTime = parent->client->ps.grenadeTimeLeft;
            grenade->nextthink = level.time + fuseTime;
            parent->client->ps.grenadeTimeLeft = 0;
        }
        else
        {
            grenade->nextthink = level.time + time;
            fuseTime = time;
        }
    }
    grenade->missile.timeOfBirth = level.time;
    if (!grenade->nextthink)
        grenade->nextthink = level.time + 30000;
    grenade->nextthink = std::min(grenade->nextthink, level.time + MAX_MISSILE_TIME);
}

// jb_mp_s: 0x10176540
gentity_t *G_FireGrenade(gentity_t *parent, const float *start, const float *dir, int32_t weapon, bool rotate,
    int32_t time)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    gentity_t *const grenade = G_Spawn();
    Scr_SetString(&grenade->classname, SL_FindString("grenade"));
    grenade->s.weapon = weapon;
    grenade->takedamage = weapDef->bProjTakesDamage != 0;
    G_InitGrenadeEntity(parent, grenade);
    G_InitGrenadeMovement(grenade, start, dir, rotate && weapDef->rotate);
    if (parent->client)
        grenade->s.lerp.u.missile.launchTime += CalcMissileNoDrawTime(Vec3Length(dir));
    InitGrenadeTimer(parent, grenade, weapDef, time);
    if (weapDef->projectileModel)
        grenade->model = *weapDef->projectileModel->name ? (uint8_t)G_ModelIndex(weapDef->projectileModel->name) : 0;
    G_DObjUpdate(grenade);
    if (!weapDef->iProjectileActivateDist)
    {
        Scr_AddString(weapDef->szInternalName);
        Scr_AddEntity(grenade);
        Scr_Notify(parent, SL_FindString("grenade_fire"), 2);
    }
    return grenade;
}

// jb_mp_s: 0x101754C0
gentity_t *G_FireRocket(gentity_t *parent, int32_t weapon, const float *start, const float *dir,
    const float *inheritVelocity, gentity_t *target, const float *targetOffset)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    float direction[3];
    float origin[3];
    Vec3Copy(start, origin);
    Vec3NormalizeTo(dir, direction);
    if (weapDef->guidedMissileType == GUIDED_MISSILE_JAVELIN)
    {
        direction[2] += 0.3f;
        Vec3Normalize(direction);
        float right[3];
        AngleVectors(parent->s.lerp.apos.trBase, nullptr, right, nullptr);
        Vec3Mad(origin, 10.0, right, origin);
    }

    gentity_t *const bolt = G_Spawn();
    Scr_SetString(&bolt->classname, SL_FindString("rocket"));
    bolt->s.lerp.eFlags |= EF_MISSILE_ROCKET;
    bolt->s.eType = ET_MISSILE;
    bolt->s.weapon = weapon;
    bolt->s.lerp.u.missile.launchTime = level.time;
    if (parent->client)
        bolt->s.lerp.u.missile.launchTime += CalcMissileNoDrawTime((float)weapDef->iProjectileSpeed);
    bolt->r.ownerNum = parent->s.number;
    bolt->parent = parent;
    bolt->clipmask = (int32_t)MASK_MISSILE;
    bolt->handler = ENT_HANDLER_ROCKET;
    bolt->nextthink = std::min(level.time - (int32_t)(weapDef->projLifetime * -1000.0), level.time + MAX_MISSILE_TIME);
    bolt->missile.target = target;
    if (targetOffset)
        Vec3Copy(targetOffset, bolt->missile.targetOffset);
    else
        Vec3Clear(bolt->missile.targetOffset);
    bolt->missile.team = parent->client ? parent->client->sess.cs.team : TEAM_FREE;
    bolt->r.svFlags = SVF_BROADCAST;

    trajectory_t &pos = bolt->s.lerp.pos;
    if (weapDef->timeToAccelerate > 0.0f)
    {
        pos.trType = TR_INTERPOLATE;
        Vec3Clear(pos.trDelta);
    }
    else
    {
        pos.trType = TR_LINEAR;
        Vec3Scale(direction, (float)weapDef->iProjectileSpeed, pos.trDelta);
    }
    pos.trTime = level.time;
    Vec3Copy(origin, pos.trBase);
    Vec3Add(pos.trDelta, inheritVelocity, pos.trDelta);
    SnapVector(pos.trDelta);
    Vec3Copy(origin, bolt->r.currentOrigin);
    vectoangles(direction, bolt->r.currentAngles);
    G_SetAngle(bolt, bolt->r.currentAngles);

    if (weapDef->projectileCurvature > 0.0f)
    {
        pos.trType = TR_INTERPOLATE;
        float right[3];
        float up[3];
        AngleVectors(bolt->r.currentAngles, nullptr, right, up);
        const double angle = (double)(G_random() * 360.0f) * 0.01745329238474369;
        const float amount = G_random() * weapDef->projectileCurvature;
        Vec3Scale(right, (float)std::cos(angle) * amount, bolt->missile.curvature);
        Vec3Mad(bolt->missile.curvature, std::sin(angle) * amount, up, bolt->missile.curvature);
    }
    if (weapDef->guidedMissileType)
    {
        pos.trType = TR_INTERPOLATE;
        bolt->s.lerp.apos.trType = TR_INTERPOLATE;
        pos.trDuration = 0;
        if (weapDef->guidedMissileType == GUIDED_MISSILE_JAVELIN)
        {
            pos.trType = TR_GRAVITY;
            pos.trTime = level.time;
            bolt->missile.stage = MISSILESTAGE_SOFTLAUNCH;
            bolt->missile.flightMode = MISSILEFLIGHTMODE_DIRECT;
        }
    }
    bolt->missile.time = (float)weapDef->destabilizeDistance / (float)weapDef->iProjectileSpeed * 1000.0f;
    if (weapDef->destabilizationRateTime == 0.0f)
        bolt->flags |= FL_STABLE_MISSILES;
    else
        bolt->flags |= parent->flags & FL_STABLE_MISSILES;
    SV_LinkEntity(bolt);
    return bolt;
}

} // namespace qos
