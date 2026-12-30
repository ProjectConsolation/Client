#include "ik_connect.h"

#include "ik.h"

#include <bgame/bg_connect.h>
#include <bgame/bg_math.h>
#include <bgame/bg_weapons.h>
#include <cgame/cg_connect.h>
#include <cgame/cg_dvars.h>
#include <cgame/cg_local.h>
#include <database/zone/zone_stream.h>
#include <game/g_local.h>
#include <server/sv_public.h>
#include <xanim/dobj.h>

namespace qos
{

using bg_math::Vec3Copy;

static int32_t s_frameNum;

static bool IsServerObject(const DObj_s *obj)
{
    return obj->flags & DOBJ_FLAG_SERVER || obj->localClientIndex < 0;
}

// Living players only. jb_mp_s: 0x1033A540
static bool IsIKEntity(const DObj_s *obj)
{
    const int32_t entityNum = obj->entnum - 1;
    if (!obj->models || !obj->numModels || (uint32_t)entityNum > 1023)
        return false;
    if (IsServerObject(obj))
    {
        gentity_t *const ent = &g_entities[entityNum];
        if (ent->s.eType == ET_PLAYER_CORPSE || !ent->client || ent->client->sess.connected != CON_CONNECTED)
            return false;
        // The flag says that the server poses him without IK.
        ent->client->ps.eFlags |= 0x10;
        if (ent->s.eType != ET_PLAYER || ent->client->ps.eFlags & EF_DEAD
            || ent->client->ps.pm_flags & PMF_UNKNOWN_40000)
            return false;
        ent->client->ps.eFlags &= ~0x10u;
        return true;
    }
    if (entityNum == cgv.bg_shadowEntityNum.integer)
        return true;
    const centity_t *const cent = &cg_entities[entityNum];
    return cent->nextValid && !(cent->nextState.lerp.eFlags & EF_DEAD) && cent->nextState.eType == ET_PLAYER;
}

static bool GetServerInfo(const IKState *ik, IKEntityInfo *info)
{
    const gentity_t *const ent = &g_entities[ik->clientNum];
    if (!ent->client)
        return false;
    const playerState_t *const ps = &ent->client->ps;
    info->isViewer = false;
    info->externalView = true;
    info->hasEntity = true;
    info->eFlags = ent->s.lerp.eFlags;
    info->coverFlags = ent->s.lerp.u.player.coverStateFlags;
    info->layerCoverFlags = ent->s.lerp.u.player.layerCoverStateFlags;
    info->snapCoverFlags = info->stateCoverFlags = ps->coverState.flags;
    info->crouching = ps->viewHeightCurrent <= 40.0f;
    info->dead = ent->s.lerp.eFlags & EF_DEAD;
    info->pmType = ps->pm_type;
    info->groundEntityNum = ent->s.groundEntityNum;
    info->ps = ps;
    info->ci = &level_bgs.clientinfo[ik->clientNum];
    info->weapDef = BG_GetWeaponDef(ps->weapFlags & 2 ? ps->offHandIndex : ps->weapon);
    info->adsFrac = ps->fWeaponPosFrac;
    Vec3Copy(ps->viewangles, info->viewAngles);
    Vec3Copy(ps->velocity, info->velocity);
    Vec3Copy(ps->origin, info->origin);
    info->yaw = ps->viewangles[1];
    return true;
}

static bool GetClientInfo(const IKState *ik, IKEntityInfo *info)
{
    if (ik->clientNum < 0 || ik->clientNum >= com_playerSlots)
        return false;
    const centity_t *const cent = &cg_entities[ik->clientNum];
    const clientInfo_t *const ci = &cg.bgs.clientinfo[ik->clientNum];
    const playerState_t *const ps = &cg.predictedPlayerState;
    info->isViewer = ik->obj->flags & DOBJ_FLAG_LOCAL_PLAYER;
    info->isClientSlot = cg.clientNum == ik->clientNum;
    info->externalView = !info->isViewer || ik->entityNum != cg.clientNum || cg.viewMoved;
    info->hasEntity = cent->nextValid;
    const LerpEntityState &lerp = info->isClientSlot ? cg.predictedPlayerEntity.currentState : cent->currentState;
    info->eFlags = lerp.eFlags;
    info->coverFlags = lerp.u.player.coverStateFlags;
    info->layerCoverFlags = lerp.u.player.layerCoverStateFlags;
    info->snapCoverFlags = cent->nextValid ? cent->currentState.u.player.coverStateFlags : 0;
    info->stateCoverFlags = info->isViewer ? ps->coverState.flags : cent->currentState.u.player.coverStateFlags;
    info->crouching = cent->nextState.lerp.eFlags & EF_CROUCHING;
    info->dead = cent->nextState.lerp.eFlags & EF_DEAD;
    info->pmType = info->isClientSlot ? (int32_t)ps->pm_type : -1;
    info->groundEntityNum = cent->nextState.groundEntityNum;
    info->ps = info->isViewer && info->isClientSlot ? ps : nullptr;
    info->ci = ci;
    if (info->isViewer)
    {
        info->weapDef = BG_GetWeaponDef(ps->weapFlags & 2 ? ps->offHandIndex : ps->weapon);
        info->adsFrac = ps->fWeaponPosFrac;
    }
    else
    {
        info->weapDef = BG_GetWeaponDef(ci->iDObjWeapon);
        info->adsFrac = ci->bobSway.adsFrac;
    }
    Vec3Copy(info->isClientSlot ? ps->viewangles : ci->playerAngles, info->viewAngles);
    Vec3Copy(CG_GetPlayerVelocity(ik->clientNum), info->velocity);
    const cpose_t &pose = info->isViewer && info->isClientSlot ? cg.predictedPlayerEntity.pose : cent->pose;
    Vec3Copy(pose.origin, info->origin);
    info->yaw = pose.angles[1];
    return true;
}

static bool GetEntityInfo(const IKState *ik, IKEntityInfo *info)
{
    info->viewPersBond = cgv.cg_viewPersBond.enabled;
    return ik->isServer ? GetServerInfo(ik, info) : GetClientInfo(ik, info);
}

// jb_mp_s: 0x10337010
static IKTraceResult Trace(int32_t passEntityNum, const float *start, const float *end, float radius,
    uint32_t contentMask)
{
    const float mins[3] = { -radius, -radius, -radius };
    const float maxs[3] = { radius, radius, radius };
    trace_t trace = {};
    if (SV_IsRunning())
        G_TraceCapsule(&trace, start, mins, maxs, end, passEntityNum, contentMask);
    else
        CG_WorldTrace(&trace, start, mins, maxs, end, passEntityNum, contentMask);
    return { trace.fraction, trace.startsolid };
}

void IK_BeginFrame()
{
    ++s_frameNum;
}

void IK_ConnectHooks()
{
    g_ikHooks.getEntityInfo = GetEntityInfo;
    g_ikHooks.getPlayerOfEntity = [](int32_t entityNum, bool isServer) {
        return !isServer && entityNum == cgv.bg_shadowEntityNum.integer ? cg.clientNum : entityNum;
    };
    g_ikHooks.getFrameNum = [] { return s_frameNum; };
    g_ikHooks.canTrace = [] { return true; }; // the renderer has no other thread that makes skeletons
    g_ikHooks.trace = Trace;
    g_ikHooks.internString = [](const char *text) { return (uint32_t)Zone_InternString(text); };
    IKImport_InitVars(BG_RegisterEngineDvar);
    IK_InitSystem();

    g_dobjSkelHooks.isIKEntity = IsIKEntity;
    g_dobjSkelHooks.setIKPartBits = IK_SetIKPartBits;
    g_dobjSkelHooks.isOptimized = [] { return ikv.ik_optimization.enabled; };
    g_dobjSkelHooks.process = IK_UpdateEntity;
    g_dobjSkelHooks.freeEntity = IK_FreeEntity;
}

} // namespace qos
