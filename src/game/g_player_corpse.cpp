// The bodies of dead players.

#include "g_dvars.h"
#include "g_local.h"

#include "bgame/bg_math.h"
#include "xanim/dobj_management.h"
#include "xanim/xanim.h"
#include "xanim/xanim_math.h"

#include <cfloat>
#include <cmath>

namespace qos
{

using namespace bg_math;

// jb_mp_s: 0x1018D210, for "player"
static const gentity_t *G_FindFirstPlayer()
{
    const scrString_t player = (scrString_t)SL_FindString("player");
    for (int32_t i = 0; i < level.num_entities; ++i)
    {
        if (g_entities[i].r.inuse && g_entities[i].classname && g_entities[i].classname == player)
            return &g_entities[i];
    }
    return &g_entities[0]; // the DLL crashes
}

// A slot for a new body. Without a free one the body that is farthest from the first player goes. jb_mp_s: 0x1016B4E0
int32_t G_GetFreePlayerCorpseIndex()
{
    const float *const origin = G_FindFirstPlayer()->s.lerp.pos.trBase;
    float bestDistance = -1.0f;
    int32_t best = 0;
    for (int32_t i = 0; i < com_corpseSlots; ++i)
    {
        const int32_t entnum = g_scr_data.playerCorpseInfo[i].entnum;
        if (entnum == -1)
            return i;
        const float distance = Vec3DistanceSq(g_entities[entnum].r.currentOrigin, origin);
        if (distance > bestDistance)
        {
            bestDistance = distance;
            best = i;
        }
    }
    G_FreeEntity(&g_entities[g_scr_data.playerCorpseInfo[best].entnum]);
    g_scr_data.playerCorpseInfo[best].entnum = -1;
    return best;
}

// jb_mp_s: 0x1016B060
int32_t G_GetPlayerCorpseIndex(const gentity_t *ent)
{
    for (int32_t i = 0; i < com_corpseSlots; ++i)
    {
        if (g_scr_data.playerCorpseInfo[i].entnum == ent->s.number)
            return i;
    }
    return 0;
}

// jb_mp_s: 0x1016B090
void PlayerCorpse_Free(gentity_t *ent)
{
    g_scr_data.playerCorpseInfo[G_GetPlayerCorpseIndex(ent)].entnum = -1;
}

// jb_mp_s: 0x1015F550
void PlayerCmd_ClonePlayer(scr_entref_t entref)
{
    constexpr uint32_t EF_CORPSE = 0xA0000; // dead, and new
    const gentity_t *const self = GetPlayerEntity(entref);
    const int32_t deathAnimDuration = Scr_GetInt(0);
    const playerState_t &ps = self->client->ps;
    gentity_t *const body = G_SpawnPlayerClone();
    body->s.clientNum = ps.clientNum;
    body->s.lerp.eFlags = (body->s.lerp.eFlags & EF_TELEPORT_BIT) | (ps.eFlags & ~(uint32_t)EF_TELEPORT_BIT) | EF_CORPSE;
    G_SetOrigin(body, ps.origin);
    G_SetAngle(body, self->r.currentAngles);
    trajectory_t &pos = body->s.lerp.pos;
    pos.trType = TR_GRAVITY;
    pos.trTime = level.time;
    const float maxVelocity = g_clonePlayerMaxVelocity.current.value;
    pos.trDelta[0] = std::fmin(ps.velocity[0], maxVelocity);
    pos.trDelta[1] = std::fmin(ps.velocity[1], maxVelocity);
    pos.trDelta[2] = ps.velocity[2];
    body->s.eType = ET_PLAYER_CORPSE;
    body->physicsObject = 1;
    body->corpse.deathAnimStartTime = level.time;

    const int32_t corpseIndex = G_GetFreePlayerCorpseIndex();
    corpseInfo_t &corpse = g_scr_data.playerCorpseInfo[corpseIndex];
    corpse.entnum = body->s.number;
    corpse.time = level.time;
    corpse.falling = true;
    corpse.clientNum = ps.clientNum;

    body->s.groundEntityNum = ENTITYNUM_NONE;
    body->r.svFlags = SVF_BODY;
    Vec3Copy(self->r.mins, body->r.mins);
    Vec3Copy(self->r.maxs, body->r.maxs);
    Vec3Copy(self->r.absmin, body->r.absmin);
    Vec3Copy(self->r.absmax, body->r.absmax);
    body->s.un3.player.legsAnim = (uint16_t)ps.legsAnim;
    body->s.un3.player.torsoAnim = (uint16_t)ps.torsoAnim;
    body->clipmask = 0x10001;
    body->r.contents = 0x4004000;
    SV_LinkEntity(body);
    body->handler = ENT_HANDLER_PLAYER_CLONE;
    body->nextthink = level.time + deathAnimDuration / 2;
    G_UpdateCorpseModel(body, corpseIndex, ps.clientNum);
    Scr_AddEntity(body);
}

// The body has hit something. One that lies on the ground turns with it. jb_mp_s: 0x1016B110
static void G_CorpseLand(const trace_t &trace, const float *origin, gentity_t *ent, corpseInfo_t &corpse)
{
    trajectory_t &pos = ent->s.lerp.pos;
    Vec3Clear(pos.trDelta);
    if (!trace.allsolid && trace.normal[2] <= 0.0f)
    {
        // Away from the wall, and it falls on
        Vec3Add(ent->r.currentOrigin, trace.normal, ent->r.currentOrigin);
        Vec3Copy(ent->r.currentOrigin, pos.trBase);
        pos.trTime = level.time;
        return;
    }

    corpse.falling = false;
    pos.trType = TR_INTERPOLATE;
    Vec3Copy(origin, pos.trBase);
    pos.trTime = 0;
    pos.trDuration = 0;
    if (trace.hitType == TRACE_HITTYPE_DYNENT_MODEL || trace.hitType == TRACE_HITTYPE_DYNENT_BRUSH)
        ent->s.groundEntityNum = ENTITYNUM_WORLD;
    else if (trace.hitType == TRACE_HITTYPE_ENTITY)
        ent->s.groundEntityNum = (int32_t)trace.hitId;
    else
        ent->s.groundEntityNum = ENTITYNUM_NONE;

    float angles[3];
    if (trace.allsolid)
    {
        Vec3Copy(ent->r.currentAngles, angles);
    }
    else
    {
        float bodyAxis[3][3];
        anim_math::AnglesToAxis(ent->r.currentAngles, bodyAxis);
        float axis[3][3];
        Vec3Copy(trace.normal, axis[2]);
        Vec3Cross(axis[2], bodyAxis[0], axis[1]);
        Vec3Cross(axis[1], axis[2], axis[0]);
        G_AxisToAngles(axis, angles);
    }
    G_SetAngle(ent, angles);
    SV_LinkEntity(ent);
}

// The way of a body: it falls, or goes where its animation takes it as long as there is ground. jb_mp_s: 0x1016B6B0
static void G_MoveCorpse(gentity_t *ent, corpseInfo_t &corpse)
{
    trajectory_t &pos = ent->s.lerp.pos;
    float origin[3];
    if (ragdoll_enable.current.enabled && pos.trType == TR_RAGDOLL)
    {
        gi.evaluateTrajectory(&pos, level.time, origin);
        Vec3Copy(origin, ent->r.currentOrigin);
        Vec3Copy(origin, pos.trBase);
        SV_LinkEntity(ent);
        return;
    }

    float move[3] = {};
    bool isMoving = false; // by the animation
    if (DObj_s *const obj = Com_GetServerDObj(ent->s.number))
    {
        float rot[2];
        XAnimCalcDelta(obj, 0, rot, move, true);
        isMoving = !corpse.falling && Vec3Dot(move, move) > 1.0f;
    }
    if (!corpse.falling && !isMoving)
        return;

    gi.evaluateTrajectory(&pos, level.time, origin);
    float axis[3][3] = {};
    if (isMoving)
    {
        anim_math::AnglesToAxis(ent->r.currentAngles, axis);
        Vec3Normalize(axis[0]);
        Vec3Normalize(axis[1]);
        for (int32_t i = 0; i < 3; ++i)
            origin[i] = (float)((double)axis[1][i] * move[1] + ((double)axis[0][i] * move[0] + origin[i]));
    }

    trace_t trace;
    G_TraceCapsule(&trace, ent->r.currentOrigin, ent->r.mins, ent->r.maxs, origin, ent->r.ownerNum,
        (uint32_t)ent->clipmask);
    float end[3];
    Vec3Lerp(ent->r.currentOrigin, origin, trace.fraction, end);
    Vec3Copy(end, ent->r.currentOrigin);
    if (trace.startsolid)
        trace.fraction = 0.0f;
    SV_LinkEntity(ent);
    G_RunThink(ent);
    if (!ent->r.inuse)
        return;

    if (trace.fraction == 1.0f)
    {
        if (corpse.falling || !isMoving)
            return;
        G_SetOrigin(ent, end);
        pos.trType = TR_INTERPOLATE;
        origin[2] -= 1.0f;
        if (!G_TraceCapsuleComplete(ent->r.currentOrigin, ent->r.mins, ent->r.maxs, origin, ent->r.ownerNum,
                (uint32_t)ent->clipmask))
            return;
        // Over an edge: from here on it falls, with the speed of the animation
        corpse.falling = true;
        pos.trType = TR_GRAVITY;
        for (int32_t i = 0; i < 3; ++i)
            pos.trDelta[i] = (float)((double)axis[1][i] * move[1] + (float)((double)axis[0][i] * move[0]));
        pos.trTime = level.time;
        return;
    }
    if (!corpse.falling)
        return;
    if (trace.allsolid)
    {
        // Inside something: down on it from above, through clips that only stop bodies
        const float start[3] = { ent->r.currentOrigin[0], ent->r.currentOrigin[1], ent->r.currentOrigin[2] + 64.0f };
        G_TraceCapsule(&trace, start, ent->r.mins, ent->r.maxs, ent->r.currentOrigin, ent->r.ownerNum,
            (uint32_t)ent->clipmask & ~0x10000u);
        if (!trace.allsolid)
        {
            Vec3Lerp(start, ent->r.currentOrigin, trace.fraction, end);
            Vec3Copy(end, ent->r.currentOrigin);
        }
    }
    G_CorpseLand(trace, end, ent, corpse);
}

// jb_mp_s: 0x1016C030
void G_RunCorpse(gentity_t *ent)
{
    const int32_t corpseIndex = G_GetPlayerCorpseIndex(ent);
    G_MoveCorpse(ent, g_scr_data.playerCorpseInfo[corpseIndex]);
    G_RunCorpseAnimate(ent, corpseIndex);
    G_RunThink(ent);
}

} // namespace qos
