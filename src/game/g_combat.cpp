#include "g_dvars.h"
#include "g_local.h"
#include "g_public.h"

#include "DynEntity/dynentity.h"
#include "bgame/bg_math.h"
#include "xanim/xanim_math.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace anim_math;

static const float vec3_origin[3]{};

// ---- hit locations ----

// jb_mp_s: 0x10553210
static const char *const g_HitLocNames[HITLOC_NUM] = { "none", "helmet", "head", "neck", "torso_upper", "torso_lower",
    "right_arm_upper", "left_arm_upper", "right_arm_lower", "left_arm_lower", "right_hand", "left_hand",
    "right_leg_upper", "left_leg_upper", "right_leg_lower", "left_leg_lower", "right_foot", "left_foot", "gun" };

static float g_fHitLocDamageMult[HITLOC_NUM]; // 0x11A40708

const char *G_GetHitLocationString(hitLocation_t hitLoc)
{
    return g_HitLocNames[hitLoc];
}

hitLocation_t G_GetHitLocationIndexFromString(const char *name)
{
    for (int32_t i = 0; i < HITLOC_NUM; ++i)
    {
        if (strcmp(name, g_HitLocNames[i]) == 0)
            return (hitLocation_t)i;
    }
    return HITLOC_NONE;
}

// The file is "LOCDMGTABLE\key\value\key\value...". jb_mp_s: 0x1016FCD0
void G_ParseHitLocDmgTable()
{
    const char *const filename = "info/mp_lochit_dmgtable";
    for (float &multiplier : g_fHitLocDamageMult)
        multiplier = 1.0f;
    g_fHitLocDamageMult[HITLOC_GUN] = 0.0f;

    const char *text = gi.loadRawFile(filename);
    if (!text)
        G_Error("\x15"
                "Could not load %s [%s]",
            "hitloc damage table", filename);
    if (strncmp(text, "LOCDMGTABLE", 11) != 0 || strchr(text, '"') || strchr(text, ';'))
        G_Error("\x15"
                "File [%s] is not a valid %s\n",
            filename, "hitloc damage table");
    text += 11;
    while (*text == '\\')
    {
        const char *const key = text + 1;
        const char *const keyEnd = strchr(key, '\\');
        if (!keyEnd)
            break;
        const char *const value = keyEnd + 1;
        const char *const valueEnd = value + strcspn(value, "\\\r\n");
        for (int32_t i = 0; i < HITLOC_NUM; ++i)
        {
            if (strlen(g_HitLocNames[i]) == (size_t)(keyEnd - key)
                && _strnicmp(g_HitLocNames[i], key, (size_t)(keyEnd - key)) == 0)
                g_fHitLocDamageMult[i] = (float)atof(value);
        }
        text = valueEnd;
    }
}

// Bullet weapons have a table of their own. jb_mp_s: 0x1016E310
float G_GetWeaponHitLocationMultiplier(hitLocation_t hitLoc, int32_t weapon)
{
    if (weapon > 0)
    {
        const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
        if (weapDef->weapType == WEAPTYPE_BULLET)
            return weapDef->locationDamageMultipliers[hitLoc];
    }
    return g_fHitLocDamageMult[hitLoc];
}

// ---- who ----

// jb_mp_s: 0x1015CAA0
bool OnSameTeam(const gentity_t *a, const gentity_t *b)
{
    return a->client && b->client && a->client->sess.cs.team != TEAM_FREE
        && a->client->sess.cs.team == b->client->sess.cs.team;
}

// What an entity does damage with when nobody says it. jb_mp_s: 0x1016E2C0
static int32_t G_GetWeaponOfEntity(const gentity_t *ent)
{
    if (!ent->client)
        return ent->pTurretInfo ? 0 : ent->s.weapon;
    const playerState_t &ps = ent->client->ps;
    if ((ps.eFlags & EF_TURRET_ACTIVE) || (ps.pm_flags & PMF_VEHICLE_ATTACHED))
        return 0;
    return (ps.weapFlags & PWF_USING_OFFHAND) ? ps.offHandIndex : ps.weapon;
}

// ---- damage ----

// jb_mp_s: 0x1016E8A0
static void G_DamageNotify(gentity_t *targ, gentity_t *attacker, const float *dir, const float *point, int32_t damage,
    int32_t mod, scrString_t partName, int32_t modelIndex)
{
    if (partName)
        Scr_AddConstString(partName);
    else
        Scr_AddString("");
    // The attached model that was hit, and its tag.
    if (!modelIndex || targ->destructible || modelIndex > MAX_ENTITY_ATTACHMENTS)
    {
        Scr_AddString("");
        Scr_AddString("");
    }
    else
    {
        const scrString_t tag = targ->attachTagNames[modelIndex - 1];
        Scr_AddString(tag ? SL_ConvertToString(tag) : "");
        Scr_AddString(G_ModelName(targ->attachModelNames[modelIndex - 1]));
    }
    Scr_AddString(g_modNames[mod]);
    Scr_AddVector(point ? point : vec3_origin);
    Scr_AddVector(dir ? dir : vec3_origin);
    Scr_AddEntity(attacker);
    Scr_AddInt(damage);
    Scr_Notify(targ, SL_FindString("damage"), 8);
}

// A player is only hurt by the script, which calls finishPlayerDamage. jb_mp_s: 0x1016FB80
void G_DamageClient(gentity_t *targ, gentity_t *inflictor, gentity_t *attacker, const float *dir, const float *point,
    int32_t damage, int32_t dflags, int32_t mod, int32_t weapon, hitLocation_t hitLoc, int32_t timeOffset)
{
    const gclient_t *const client = targ->client;
    if (!targ->takedamage || client->noclip || client->ufo || client->sess.connected != CON_CONNECTED
        || client->ps.pm_type == PM_DEAD || (targ->flags & FL_GODMODE))
        return;
    if (weapon == -1)
        weapon = inflictor ? G_GetWeaponOfEntity(inflictor) : attacker ? G_GetWeaponOfEntity(attacker) : 0;
    float multiplier = G_GetWeaponHitLocationMultiplier(hitLoc, weapon);
    if ((client->ps.coverState.flags & COVER_IN_COVER) && multiplier > 1.0f)
        multiplier = 1.0f;
    const int32_t taken = (int32_t)((double)gi.getOverallDamageMultiplier(&client->ps)
        * (int32_t)((double)damage * multiplier));
    if (taken <= 0)
        return;
    if ((client->ps.pm_flags & PMF_TRAVERSING) && !(targ->flags & (FL_GODMODE | FL_DEMI_GODMODE)))
        gi.abortTraversal(&targ->client->ps);
    Scr_PlayerDamage(targ, inflictor, attacker, taken, dflags, mod, weapon, point, dir, hitLoc, timeOffset);
}

// jb_mp_s: 0x1016FDF0
void G_Damage(gentity_t *targ, gentity_t *inflictor, gentity_t *attacker, const float *dir, const float *point,
    int32_t damage, int32_t dflags, int32_t mod, int32_t weapon, hitLocation_t hitLoc, int32_t modelIndex,
    scrString_t partName, int32_t timeOffset)
{
    if (targ->client)
    {
        G_DamageClient(targ, inflictor, attacker, dir, point, damage, dflags, mod, weapon, hitLoc, timeOffset);
        return;
    }
    if (!targ->takedamage)
        return;
    if (!inflictor)
        inflictor = G_WorldEntity();
    if (!attacker)
        attacker = G_WorldEntity();
    if (weapon == -1)
        weapon = G_GetWeaponOfEntity(inflictor);

    float localdir[3]{};
    if (dir)
    {
        const float length = std::sqrt(Vec3Dot(dir, dir));
        if (length != 0.0f)
            Vec3Scale(dir, 1.0f / length, localdir);
    }
    if (targ->flags & FL_GODMODE)
        return;
    damage = std::max(damage, 1);
    if ((targ->flags & FL_DEMI_GODMODE) && targ->health - damage <= 0)
        damage = targ->health - 1;
    targ->health -= damage;
    G_DamageNotify(targ, attacker, dir, point, damage, mod, partName, modelIndex);
    G_Destructible_Damage(targ, damage, modelIndex, mod);

    const entityHandler_t &handler = entityHandlers[targ->handler];
    if (targ->health > 0)
    {
        if (handler.pain)
            handler.pain(targ, attacker, damage, point, mod, localdir, hitLoc, weapon);
        return;
    }
    targ->health = std::max(targ->health, -999);
    Scr_AddEntity(attacker);
    Scr_Notify(targ, SL_FindString("death"), 1);
    if (handler.die)
        handler.die(targ, inflictor, attacker, damage, point, mod, weapon, localdir, hitLoc, timeOffset);
}

// Which part of the entity is seen from a place, 0 to 1. Five points are looked at: the middle and the corners of the
// side that faces the place. One of them is enough for anything but a player. jb_mp_s: 0x1016E9B0
float CanDamage(gentity_t *targ, const float *centerVec, int32_t contentMask, const gentity_t *inflictor,
    float coneAngleCos, const float *coneDirection)
{
    const int32_t inflictorNum = inflictor ? inflictor->s.number : ENTITYNUM_NONE;
    float middle[3];
    float right[3];
    float up[3];
    if (targ->client)
    {
        float eye[3];
        G_GetPlayerViewOrigin(&targ->client->ps, eye);
        const float *const origin = targ->r.currentOrigin;
        for (int32_t i = 0; i < 3; ++i)
            middle[i] = (origin[i] + eye[i]) * 0.5f;
        float dir[2] = { centerVec[0] - origin[0], centerVec[1] - origin[1] };
        const float length = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1]);
        if (length > 0.0f)
        {
            dir[0] /= length;
            dir[1] /= length;
        }
        right[0] = -dir[1] * 15.0f;
        right[1] = dir[0] * 15.0f;
        right[2] = 0.0f;
        up[0] = up[1] = 0.0f;
        up[2] = (eye[2] - origin[2]) * 0.5f;
    }
    else
    {
        float half[3];
        for (int32_t i = 0; i < 3; ++i)
        {
            middle[i] = (targ->r.absmin[i] + targ->r.absmax[i]) * 0.5f;
            half[i] = targ->r.absmax[i] - middle[i];
        }
        float dir[3];
        Vec3Sub(centerVec, middle, dir);
        const float length = std::sqrt(Vec3Dot(dir, dir));
        if (length > 0.0f)
            Vec3Scale(dir, 1.0f / length, dir);
        float side[2] = { -dir[1], dir[0] };
        const float sideLength = std::sqrt(side[0] * side[0] + side[1] * side[1]);
        if (sideLength > 0.0f)
        {
            side[0] /= sideLength;
            side[1] /= sideLength;
        }
        const float above[3] = { -dir[2] * side[1], dir[2] * side[0], side[1] * dir[0] - side[0] * dir[1] };
        const float width = std::fabs(half[0] * side[0]) + std::fabs(half[1] * side[1]);
        const float height
            = std::fabs(half[0] * above[0]) + std::fabs(half[1] * above[1]) + std::fabs(half[2] * above[2]);
        right[0] = side[0] * width;
        right[1] = side[1] * width;
        right[2] = 0.0f;
        Vec3Scale(above, height, up);
    }

    static const float corners[5][2] = { { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 1.0f, -1.0f }, { -1.0f, 1.0f },
        { -1.0f, -1.0f } };
    int32_t passed = 0;
    for (const auto &corner : corners)
    {
        float dest[3];
        for (int32_t i = 0; i < 3; ++i)
            dest[i] = middle[i] + right[i] * corner[0] + up[i] * corner[1];
        if (coneDirection && coneAngleCos != -1.0f)
        {
            float delta[3];
            Vec3Sub(dest, centerVec, delta);
            const float distance = std::sqrt(Vec3Dot(delta, delta));
            if (distance > 0.0f)
                Vec3Scale(delta, 1.0f / distance, delta);
            if (Vec3Dot(delta, coneDirection) < coneAngleCos)
                continue;
        }
        if (!G_LocationalTracePassed(centerVec, dest, targ->s.number, inflictorNum, (uint32_t)contentMask, nullptr))
            continue;
        if (!targ->client)
            return 1.0f;
        ++passed;
    }
    return passed > 3 ? 1.0f : (float)passed / 3.0f;
}

// true: an enemy was hit. jb_mp_s: 0x101700E0
bool G_RadiusDamage(const float *origin, gentity_t *inflictor, gentity_t *attacker, float innerDamage,
    float outerDamage, float radius, float coneAngleCos, const float *coneDirection, gentity_t *ignore, int32_t mod,
    int32_t weapon)
{
    if (!attacker)
        return false;
    bool hitClient = false;
    radius = std::fmax(radius, 1.0f);
    const float reach = radius * 1.4142135f;
    const float mins[3] = { origin[0] - reach, origin[1] - reach, origin[2] - reach };
    const float maxs[3] = { origin[0] + reach, origin[1] + reach, origin[2] + reach };
    int32_t list[MAX_GENTITIES];
    const int32_t count = CM_AreaEntities(mins, maxs, list, MAX_GENTITIES, ~0u);
    for (int32_t i = 0; i < count; ++i)
    {
        gentity_t *const ent = &g_entities[list[i]];
        if (ent == ignore || !ent->takedamage || (ent->client && level.bPlayerIgnoreRadiusDamage))
            continue;
        float delta[3];
        if (ent->r.bmodel)
        {
            for (int32_t j = 0; j < 3; ++j)
                delta[j] = origin[j] < ent->r.absmin[j] ? ent->r.absmin[j] - origin[j]
                    : origin[j] > ent->r.absmax[j]      ? origin[j] - ent->r.absmax[j]
                                                        : 0.0f;
        }
        else
        {
            Vec3Sub(ent->r.currentOrigin, origin, delta);
        }
        const float distanceSq = Vec3Dot(delta, delta);
        if (distanceSq >= radius * radius)
            continue;
        const float points = (float)((1.0 - (double)std::sqrt(distanceSq) / radius)
                * ((double)innerDamage - outerDamage)
            + outerDamage);
        const float seen = CanDamage(ent, origin, 0x802891, inflictor, coneAngleCos, coneDirection);
        if (seen <= 0.0f)
            continue;
        if (ent != attacker && ent->client && attacker->client && ent->client->ps.pm_type < PM_DEAD
            && !OnSameTeam(ent, attacker))
            hitClient = true;
        float dir[3];
        Vec3Sub(ent->r.currentOrigin, origin, dir);
        dir[2] += 24.0f;
        G_Damage(ent, inflictor, attacker, dir, origin, (int32_t)((double)points * seen), DFLAG_RADIUS | DFLAG_NO_KNOCKBACK,
            mod, weapon, HITLOC_NONE, 0, 0, 0);
    }
    DynEntSv_RadiusDamage(origin, radius, innerDamage, outerDamage, coneDirection, coneAngleCos);
    return hitClient;
}

// ---- death ----

// A grenade that was being held falls to the ground. jb_mp_s: 0x101705C0
static void G_DropGrenade(gentity_t *self)
{
    const playerState_t &ps = self->client->ps;
    const int32_t weapon = (ps.weapFlags & PWF_USING_OFFHAND) ? ps.offHandIndex : ps.weapon;
    if (!ps.grenadeTimeLeft || !weapon)
        return;
    const float launch[3] = { G_crandom() * 160.0f, G_crandom() * 160.0f, G_crandom() * 160.0f };
    const float start[3] = { self->r.currentOrigin[0], self->r.currentOrigin[1], self->r.currentOrigin[2] + 40.0f };
    G_FireGrenade(self, start, launch, weapon, true, ps.grenadeTimeLeft);
}

// The way a dead player looks. jb_mp_s: 0x1016E530
static void LookAtKiller(gentity_t *self, const gentity_t *inflictor, const gentity_t *attacker, const float *mine)
{
    int32_t (&stats)[MAX_STATS] = self->client->ps.stats;
    float dir[3];
    if (mine)
    {
        // Down at the mine that killed him
        Vec3Sub(mine, self->r.currentOrigin, dir);
        stats[STAT_DEAD_YAW] = (int32_t)bg_math::vectoyaw(dir);
        stats[STAT_UNKNOWN_2] = (int32_t)bg_math::vectosignedpitch(dir);
        return;
    }
    const gentity_t *const killer = attacker && attacker != self ? attacker
        : inflictor && inflictor != self                         ? inflictor
                                                                 : nullptr;
    stats[STAT_UNKNOWN_2] = 0;
    if (!killer)
    {
        stats[STAT_DEAD_YAW] = (int32_t)self->r.currentAngles[1];
        return;
    }
    float angles[3];
    Vec3Sub(killer->r.currentOrigin, self->r.currentOrigin, dir);
    G_VectoAngles(dir, angles);
    stats[STAT_DEAD_YAW] = (int32_t)angles[1];
}

// jb_mp_s: 0x10170730
void player_die(gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int32_t damage, const float *point,
    int32_t mod, int32_t weapon,
    const float *dir, hitLocation_t hitLoc, int32_t psTimeOffset)
{
    constexpr int32_t ANIM_EVENT_DEATH = 1; // ANIM_ET_DEATH
    gclient_t *const client = self->client;
    playerState_t &ps = client->ps;
    // SUQOS: DEVIATION - the DLL does nothing when the player has no DObj. Then he can never die, so it is not asked.
    if ((ps.pm_type >= PM_NOCLIP && ps.pm_type != PM_LASTSTAND) || (ps.otherFlags & 2))
        return;
    if (attacker->s.eType == ET_MG42 && attacker->r.ownerNum != ENTITYNUM_NONE)
        attacker = &g_entities[attacker->r.ownerNum];

    G_DropGrenade(self);
    Scr_AddEntity(attacker);
    Scr_Notify(self, SL_FindString("death"), 1);
    if (weapon && attacker->client && (attacker->client->ps.eFlags & EF_TURRET_ACTIVE))
    {
        const gentity_t &turret = g_entities[attacker->s.otherEntityNum];
        if (turret.s.eType == ET_MG42)
            weapon = turret.s.weapon;
    }
    if (ps.coverState.flags & COVER_IN_COVER)
        gi.exitCoverDead(&ps, client->buttons);
    ps.pm_type = ps.pm_type == PM_NORMAL_LINKED ? PM_DEAD_LINKED : PM_DEAD;

    int32_t deathAnimDuration = -1;
    if (!(ps.pm_flags & PMF_TRAVERSING))
        deathAnimDuration = gi.animScriptEvent(&ps, ANIM_EVENT_DEATH, false, true);
    ps.stats[STAT_HEALTH] = 0;
    ps.weapFlags &= ~(uint32_t)PWF_USING_OFFHAND;
    if (ps.travState.type != TRAV_INVALID)
        deathAnimDuration = 0;
    gi.print(0, va("************************ DEATHANIMDURATION = %d ************", deathAnimDuration)); // no line end there either
    Scr_PlayerKilled(self, inflictor, attacker, damage, mod, weapon, dir, hitLoc, psTimeOffset, deathAnimDuration);

    // Those who watch him get his score.
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        const gclient_t &other = g_clients[i];
        if (other.sess.connected == CON_CONNECTED && other.sess.sessionState == SESS_STATE_SPECTATOR
            && other.spectatorClient == self->s.number)
            SendScoreboard(&g_entities[i]);
    }

    self->takedamage = true;
    self->r.contents = CONTENTS_CORPSE;
    self->r.currentAngles[2] = 0.0f;
    LookAtKiller(self, inflictor, attacker, mod == MOD_PROXMINE ? point : nullptr);
    Vec3Copy(self->r.currentAngles, ps.viewangles);
    self->s.loopSound = {};
    SV_UnlinkEntity(self);
    self->r.maxs[2] = 30.0f;
    SV_LinkEntity(self);
    self->health = 0;
    self->handler = ENT_HANDLER_CLIENT_DEAD;
    // The blur of a wound or a flash bang goes.
    gi.sendServerCommand(self->s.number, G_CMD_RELIABLE, va("%c %i %f %i %i", 'Q', 0, 0.0f, 1, 0));
    G_NotifyBotsOfDeath(self, attacker, weapon);
}

} // namespace qos
