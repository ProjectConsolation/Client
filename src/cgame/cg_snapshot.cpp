// Snapshots: from the network's copy to the entities that are drawn. cgame_mp/cg_snapshot_mp.cpp of the original.

#include "cg_local.h"
#include "cg_math.h"
#include "cg_text.h"

#include "xanim/dobj_management.h"

#include <cstring>

namespace qos
{

using namespace bg_math;

static void CG_SetCurrentState(centity_t *cent)
{
    cent->currentState = cent->nextState.lerp;
}


// The entity leaves the snapshot or starts anew. jb_mp_s: 0x1044A3C0
void CG_ShutdownEntity(int32_t localClientNum, centity_t *cent)
{
    const int32_t entnum = cent->nextState.number;
    cgi.freeIKEntity(entnum);
    if (cent->pose.hasPhysJoints || cent->currentState.pos.trType == TR_RAGDOLL)
    {
        cent->pose.hasPhysJoints = false;
        cent->pose.isRagdoll = false;
        if (cent->pose.ragdoll)
            cgi.releaseRagdoll(cent->pose.ragdoll);
        cent->pose.ragdoll = nullptr;
        if (cent->pose.killcamRagdoll)
            cgi.releaseRagdoll(cent->pose.killcamRagdoll);
        cent->pose.killcamRagdoll = nullptr;
        cent->currentState.pos.trType = TR_STATIONARY;
        cent->currentState.apos.trType = TR_STATIONARY;
    }
    if (cent->pose.physObjId && cent->pose.physObjId != -1)
    {
        cgi.destroyPhysicsObject(cent->pose.physObjId);
        cent->currentState.pos.trType = TR_STATIONARY;
        cent->currentState.apos.trType = TR_STATIONARY;
    }
    cent->pose.physObjId = 0;
    if (cent->destructible)
    {
        cgi.freeDestructible(cent->destructible);
        cent->destructible = nullptr;
        cent->pose.unknown_34 = 0;
        CG_SafeDObjFree(entnum);
    }
}

static void CG_ResetPlayer(int32_t localClientNum, centity_t *cent)
{
    clientInfo_t *ci = &cg.bgs.clientinfo[cent->nextState.clientNum];
    cent->pose.info.player.tag[0] = 0xFE;
    cent->previousEventSequence = cent->nextState.eventSequence;
    ci->lerpMoveDir = (float)cent->nextState.lerp.u.player.movementDir;
    ci->bobSway.adsFrac = cent->nextState.lerp.u.player.leanf;
    ci->bobSway.traverseFrac = cent->nextState.lerp.eFlags & EF_TRAVERSING ? 1.0f : 0.0f;
    ci->bobSway.sprintFrac = 0.0f;
    Vec3Copy(cent->pose.angles, ci->playerAngles);
    cent->pose.angles[0] = 0.0f;
    cent->pose.angles[2] = 0.0f;
    CG_ResetPlayerEntity(localClientNum, cent);
    cgi.setIKTeleportTime(cent->nextState.clientNum);
    if (DObj_s *obj = CG_GetClientDObj(cent->nextState.number))
    {
        CG_Player_PreControllers(obj, cent);
        if (DObjHasPlayer(obj))
            cgi.coverCleanup(cent->nextState.number, obj);
    }
}

static void CG_ResetCorpse(centity_t *cent)
{
    clientInfo_t *corpse = &cgs.corpseinfo[cent->nextState.number - com_playerSlots];
    const clientInfo_t *player = &cg.bgs.clientinfo[cent->nextState.clientNum];
    XAnimTree_s *tree = corpse->pXAnimTree;
    const bool fresh = cent->nextState.lerp.eFlags & 0x80000;
    if (fresh || !corpse->model[0] || corpse->clientNum != player->clientNum)
    {
        CG_CopyCorpseInfo(corpse, player);
        corpse->pXAnimTree = tree;
    }
    if (fresh)
    {
        XAnimCloneAnimTree(player->pXAnimTree, tree);
        cent->previousEventSequence = 0;
    }
    else
    {
        cent->previousEventSequence = cent->nextState.eventSequence;
    }
    corpse->dobjDirty = 1;
}

// An entity comes into the snapshot, or is somewhere else at once: there is nothing to interpolate from.
// jb_mp_s: 0x1044A620
void CG_ResetEntity(int32_t localClientNum, centity_t *cent)
{
    const int32_t eType = cent->nextState.eType;
    const bool sameUse = cent->currentState.useCount == cent->nextState.lerp.useCount;
    if (!sameUse || (eType != ET_VEHICLE && eType != ET_PLAYER && eType != ET_PLAYER_CORPSE))
    {
        cent->previousEventSequence = 0;
        Vec3Clear(cent->lightingOrigin);
        CG_ShutdownEntity(localClientNum, cent);
    }
    CG_SetCurrentState(cent);
    cent->bTrailMade = false;
    cent->pose.cullIn = 0;
    cent->pose.unknown_20 = 1;
    cgi.evaluateTrajectory(&cent->nextState.lerp.pos, cg.time, cent->pose.origin);
    cgi.evaluateTrajectory(&cent->nextState.lerp.apos, cg.time, cent->pose.angles);
    cent->pose.eType = (uint8_t)eType;
    CG_UnlinkEntity(cent->nextState.number);

    switch (eType)
    {
    case ET_GENERAL:
    case ET_MISSILE:
        // An old event of something that has been there for a while is not played again.
        cent->previousEventSequence =
            cent->nextState.lerp.eFlags & 0x10000 && cg.time - cent->nextState.lerp.u.missile.launchTime > 200
            ? cent->nextState.eventSequence
            : 0;
        break;
    case ET_PLAYER:
        CG_ResetPlayer(localClientNum, cent);
        break;
    case ET_PLAYER_CORPSE:
        CG_ResetCorpse(cent);
        break;
    case ET_SCRIPTMOVER:
    case ET_PLANE:
        cent->previousEventSequence = cent->nextState.eventSequence;
        if (cent->nextState.solid == SOLID_BMODEL)
        {
            CG_UpdateBModelWorldBounds(localClientNum, cent, true);
            return; // the lighting place of brush models stays
        }
        break;
    case ET_FX:
    case ET_LOOP_FX:
        if (cent->pose.info.fx.effect)
        {
            if (!cg.mapRestart)
                cgi.throughWithEffect(cent->pose.info.fx.effect);
            cent->pose.info.fx.effect = nullptr;
            cent->pose.info.fx.triggerTime = 0;
        }
        break;
    case ET_MG42:
        cent->previousEventSequence = cent->nextState.eventSequence;
        cent->pose.info.turret.tag_pivot = 0xFE;
        cent->pose.info.turret.tag_aim = 0xFE;
        cent->pose.info.turret.tag_flash = 0xFE;
        if (DObj_s *obj = CG_GetClientDObj(cent->nextState.number))
            CG_mg42_PreControllers(obj, cent);
        break;
    default:
        cent->previousEventSequence = cent->nextState.eventSequence;
        break;
    }
    CG_ForgetCullOrigin(cent->nextState.number);
}

// jb_mp_s: 0x1044A4D0
static void CG_TransitionSnapshot(int32_t localClientNum)
{
    for (int32_t i = 0; i < cg.snap->numClients; ++i)
    {
        const int32_t clientNum = cg.snap->clients[i].clientIndex;
        clientInfo_t *ci = &cg.bgs.clientinfo[clientNum];
        if (ci->nextValid)
        {
            ci->nextValid = 0;
            continue;
        }
        cgi.freeClientScriptData(ci);
        XAnimTree_s *tree = ci->pXAnimTree;
        std::memset(ci, 0, sizeof(*ci));
        ci->pXAnimTree = tree;
        CG_SafeDObjFree(clientNum);
    }
    cg.snap = cg.nextSnap;
    if (cg.snap->ps.otherFlags & POF_PLAYER)
        CG_SetCurrentState(CG_GetEntity(cg.snap->ps.clientNum));
    for (int32_t i = 0; i < cg.snap->numEntities; ++i)
        CG_SetCurrentState(CG_GetEntity(cg.snap->entities[i].number));
}

// jb_mp_s: 0x1044AA00
static void CG_TransitionKillcam(int32_t localClientNum)
{
    if (!cg.inKillCam)
    {
        if (!cg.nextSnap->ps.deltaTime)
            return;
        cg.inKillCam = 1;
        CG_SetEquippedOffHand(localClientNum, 0);
        CG_RestartSmokeGrenades();
    }
    if (cg.nextSnap->ps.deltaTime)
        return;
    cg.inKillCam = 0;
    CG_RestartSmokeGrenades();
    // Back to the present: the corpses lie where their animation ends.
    for (int32_t i = 0; i < cg.nextSnap->numEntities; ++i)
    {
        const centity_t *cent = CG_GetEntity(cg.nextSnap->entities[i].number);
        if (cent->nextState.eType != ET_PLAYER_CORPSE)
            continue;
        const clientInfo_t *corpse = &cgs.corpseinfo[cent->nextState.number - com_playerSlots];
        const uint32_t anim = corpse->legs.animationNumber & ~WEAP_ANIM_TOGGLE_BIT;
        const XAnim_s *anims = corpse->pXAnimTree->anims;
        if (anim && XAnimIsPrimitive(anims, anim) && !XAnimIsLooped(anims, anim))
            XAnimSetTime(corpse->pXAnimTree, anim, 1.0f);
    }
}

// The settings of the clients in the snapshot. jb_mp_s: 0x1044ACE4
static void CG_TransitionClients(int32_t localClientNum, const snapshot_t *snap)
{
    for (int32_t i = 0; i < snap->numClients; ++i)
    {
        const clientState_t *cs = &snap->clients[i];
        clientInfo_t *ci = &cg.bgs.clientinfo[cs->clientIndex];
        ci->oldteam = ci->infoValid ? ci->team : cs->team;
        ci->infoValid = 1;
        ci->nextValid = 1;
        ci->clientNum = cs->clientIndex;
        ci->team = cs->team;
        CG_CopyString(ci->clanAbbrev, cs->clanAbbrev);
        ci->attachedVehEntNum = cs->attachedVehEntNum;
        ci->attachedVehSlotIndex = cs->attachedVehSlotIndex;
        if (std::strcmp(ci->name, cs->name))
        {
            if (ci->name[0])
            {
                const char *format = cgi.localize("CGAME_PLAYERRENAMES");
                cgi.consolePrint(localClientNum, 2, CG_va("%s^7 %s %s", ci->name, format, cs->name), 0,
                    cgv.cg_gameMessageWidth.integer, 0);
            }
            CG_CopyString(ci->name, cs->name);
        }
        const char *model = CG_ConfigString(CS_MODELS + cs->modelindex);
        if (std::strcmp(ci->model, model))
        {
            CG_CopyString(ci->model, model);
            ci->dobjDirty = 1;
        }
        for (int32_t j = 0; j < MAX_ATTACHED_MODELS; ++j)
        {
            const char *attached = CG_ConfigString(CS_MODELS + cs->attachModelIndex[j]);
            if (std::strcmp(ci->attachModelNames[j], attached))
            {
                CG_CopyString(ci->attachModelNames[j], attached);
                ci->dobjDirty = 1;
            }
            const char *tag = CG_ConfigString(CS_TAGS + cs->attachTagIndex[j]);
            if (std::strcmp(ci->attachTagNames[j], tag))
            {
                CG_CopyString(ci->attachTagNames[j], tag);
                ci->dobjDirty = 1;
            }
        }
    }
}

void CG_SetFrameInterpolation()
{
    cg.frameInterpolation = 0.0f;
    const int32_t delta = cg.nextSnap->serverTime - cg.snap->serverTime;
    if (!delta)
        return;
    const float fraction = (float)(cg.time - cg.snap->serverTime) / (float)delta;
    cg.frameInterpolation = fraction < 0.0f ? 0.0f : fraction;
}

// jb_mp_s: 0x1044AB20
void CG_SetNextSnap(int32_t localClientNum, snapshot_t *snap)
{
    bool wasValid[MAX_GENTITIES]{};
    if (cg.nextSnap)
    {
        for (int32_t i = 0; i < cg.nextSnap->numEntities; ++i)
        {
            const int32_t entnum = cg.nextSnap->entities[i].number;
            CG_GetEntity(entnum)->nextValid = false;
            wasValid[entnum] = true;
        }
        const int32_t clientNum = cg.nextSnap->ps.clientNum;
        if (CG_GetEntity(clientNum)->nextValid)
        {
            CG_GetEntity(clientNum)->nextValid = false;
            wasValid[clientNum] = true;
        }
    }
    cg.nextSnap = snap;
    if (!snap)
    {
        if (cg.snap)
        {
            for (int32_t i = 0; i < cg.snap->numEntities; ++i)
                CG_ShutdownEntity(localClientNum, CG_GetEntity(cg.snap->entities[i].number));
            cg.snap = nullptr;
        }
        CG_InitLocalEntities();
        return;
    }
    CG_SetupSnapshotView();
    CG_SetFrameInterpolation();
    CG_ExecuteNewServerCommands(localClientNum, snap->serverCommandSequence);
    cgi.retryScriptMenu(localClientNum);
    CG_TransitionClients(localClientNum, snap);

    cg.identifyClientNum = snap->ps.stats[STAT_IDENT_CLIENT_NUM];
    cg.playerTeleported = false;
    const int32_t clientNum = snap->ps.clientNum;
    centity_t *playerCent = CG_GetEntity(clientNum);
    const bool newLife = cg.mapRestart || snap->ps.stats[STAT_SPAWN_COUNT] != cg.snap->ps.stats[STAT_SPAWN_COUNT]
        || clientNum != cg.snap->ps.clientNum;
    if (snap->ps.otherFlags & POF_PLAYER)
    {
        playerCent->nextState.number = clientNum;
        cgi.playerStateToEntityState(&snap->ps, &playerCent->nextState, false, false);
        playerCent->nextValid = true;
        if (newLife)
        {
            cg.playerTeleported = true;
            wasValid[cg.snap->ps.clientNum] = false;
            cg.snap->ps = snap->ps;
            CG_ResetEntity(localClientNum, playerCent);
            CG_Respawn(localClientNum);
        }
        else if (!wasValid[clientNum]
            || (playerCent->currentState.eFlags ^ playerCent->nextState.lerp.eFlags) & EF_TELEPORT_BIT)
        {
            cg.snap->ps = snap->ps;
            CG_ResetEntity(localClientNum, playerCent);
            Vec3Clear(cg.predictedError);
        }
    }
    else if (snap->ps.pm_type == PM_SPECTATOR)
    {
        wasValid[cg.snap->ps.clientNum] = false;
        CG_ResetEntity(localClientNum, playerCent);
    }
    else if (newLife)
    {
        cg.snap->ps = snap->ps;
        CG_Respawn(localClientNum);
    }

    for (int32_t i = 0; i < snap->numEntities; ++i)
    {
        const entityState_t *s = &snap->entities[i];
        centity_t *cent = CG_GetEntity(s->number);
        cent->nextState = *s;
        cent->nextValid = true;
        if (!wasValid[s->number] || cg.playerTeleported
            || (cent->currentState.eFlags ^ s->lerp.eFlags) & EF_TELEPORT_BIT)
        {
            CG_ResetEntity(localClientNum, cent);
        }
        wasValid[s->number] = false;
    }

    // What is not there any more.
    for (int32_t i = 0; i < cg.snap->numEntities; ++i)
    {
        const int32_t entnum = cg.snap->entities[i].number;
        if (!wasValid[entnum])
            continue;
        cgi.removeEntityFromScene(localClientNum, entnum);
        CG_UnlinkEntity(entnum);
        cgi.detachMarks(entnum);
        centity_t *cent = CG_GetEntity(entnum);
        CG_ShutdownEntity(localClientNum, cent);
        if ((cent->nextState.eType == ET_FX || cent->nextState.eType == ET_LOOP_FX) && cent->pose.info.fx.effect)
        {
            cgi.stopEffect(cent->pose.info.fx.effect);
            cent->pose.info.fx.effect = nullptr;
            cent->pose.info.fx.triggerTime = 0;
        }
    }

    for (int32_t i = 0; i < snap->numClients; ++i)
    {
        const int32_t number = snap->clients[i].clientIndex;
        centity_t *cent = CG_GetEntity(number);
        if (cent->nextValid)
            CG_UpdatePlayerDObj(localClientNum, cent, &cg.bgs.clientinfo[cent->nextState.clientNum]);
    }
    if (snap->ps.viewmodelIndex > 0)
        CG_UpdateHandViewmodels(localClientNum, cgi.registerModel(CG_ConfigString(CS_MODELS + snap->ps.viewmodelIndex)));
    CG_TransitionKillcam(localClientNum);
    for (int32_t i = 0; i < snap->numEntities; ++i)
        CG_CheckEvents(localClientNum, CG_GetEntity(snap->entities[i].number));

    // Without prediction the events of the player come from the snapshot.
    if (cg.demoType != DEMO_TYPE_NONE || cg.nextSnap->ps.otherFlags & 2 || cgv.cg_nopredict.enabled
        || cgv.g_synchronousClients.enabled)
    {
        playerState_t *ps = &cg.nextSnap->ps;
        playerState_t *ops = &cg.snap->ps;
        if (ps->damageEvent != ops->damageEvent && ps->damageCount)
            CG_DamageFeedback(localClientNum, ps->damageYaw, ps->damagePitch, ps->damageCount);
        CG_TransitionPlayerState(localClientNum, ps, ops);
    }
    cg.mapRestart = 0;
}

// jb_mp_s: 0x1044B550
static void CG_SetInitialSnapshot(int32_t localClientNum, snapshot_t *snap)
{
    cgi.clearScene(localClientNum);
    CG_SetNextSnap(localClientNum, nullptr);
    cg.snap = snap;
    cg.nextSnap = snap;
    cg.time = snap->serverTime;
    cg.oldTime = cg.time;
    cg.bgs.time = cg.time;
    const float origin[3] = { snap->ps.origin[0], snap->ps.origin[1],
        (float)((double)snap->ps.viewHeightCurrent + snap->ps.origin[2]) };
    float axis[3][3];
    AnglesToAxis(snap->ps.viewangles, axis);
    cgi.setListener(localClientNum, snap->ps.clientNum, origin, axis);
    cgi.resetSoundFade();
    CG_Respawn(localClientNum);
    CG_RestartSmokeGrenades();
    CG_ClearEntityWorld();
    CG_InitView(localClientNum);
    cg.nextSnap = nullptr;
}

// jb_mp_s: 0x1044A310
static snapshot_t *CG_ReadNextSnapshot(int32_t localClientNum)
{
    if (cg.latestSnapshotNum > cgs.processedSnapshotNum + 1000)
    {
        CG_PrintWarning(CON_CHANNEL_CLIENT, "WARNING: CG_ReadNextSnapshot: way out of range, %i > %i\n",
            cg.latestSnapshotNum, cgs.processedSnapshotNum);
    }
    while (cgs.processedSnapshotNum < cg.latestSnapshotNum)
    {
        snapshot_t *dest = &cg.activeSnapshots[cg.snap == &cg.activeSnapshots[0] ? 1 : 0];
        ++cgs.processedSnapshotNum;
        if (cgi.getSnapshot(localClientNum, cgs.processedSnapshotNum, dest))
        {
            CG_AddLagometerSnapshotInfo(dest);
            return dest;
        }
        CG_AddLagometerSnapshotInfo(nullptr);
    }
    return nullptr;
}

static void CG_StartFromSnapshot(int32_t localClientNum, snapshot_t *snap)
{
    CG_SetInitialSnapshot(localClientNum, snap);
    CG_SetNextSnap(localClientNum, snap);
    CG_TransitionSnapshot(localClientNum);
}

// jb_mp_s: 0x1044B640
void CG_ProcessSnapshots(int32_t localClientNum)
{
    int32_t latest;
    cgi.getCurrentSnapshotNumber(localClientNum, &latest, &cg.latestSnapshotTime);
    if (latest != cg.latestSnapshotNum)
    {
        if (latest < cg.latestSnapshotNum)
            CG_Error("CG_ProcessSnapshots: n < cg->latestSnapshotNum");
        cg.latestSnapshotNum = latest;
    }
    while (!cg.snap)
    {
        snapshot_t *snap = CG_ReadNextSnapshot(localClientNum);
        if (!snap)
            return;
        if (snap->snapFlags & SNAPFLAG_NOT_ACTIVE)
            continue;
        CG_StartFromSnapshot(localClientNum, snap);
        cgi.initAimAssist(localClientNum);
    }
    cg.bgs.latestSnapshotTime = cg.latestSnapshotTime;
    CG_SetFrameInterpolation();
    while (true)
    {
        if (cg.nextSnap == cg.snap || cg.cubemapShot != CUBEMAPSHOT_NONE)
        {
            snapshot_t *snap = CG_ReadNextSnapshot(localClientNum);
            if (!snap)
                break;
            if ((snap->snapFlags ^ cg.nextSnap->snapFlags) & SNAPFLAG_SERVERCOUNT)
            {
                // A new map or a restart.
                CG_StartFromSnapshot(localClientNum, snap);
                continue;
            }
            if (snap->serverTime - cg.nextSnap->serverTime < 0)
                CG_Error("CG_ProcessSnapshots: Server time went backwards");
            CG_SetNextSnap(localClientNum, snap);
        }
        if (cg.time - cg.snap->serverTime >= 0 && cg.time - cg.nextSnap->serverTime < 0)
            break;
        CG_TransitionSnapshot(localClientNum);
    }
    if (cg.time - cg.snap->serverTime < 0)
    {
        cg.time = cg.snap->serverTime;
        cg.bgs.time = cg.time;
    }
}

// After a jump in time the smoke that lies around is made again. jb_mp_s: 0x102C1600
void CG_RestartSmokeGrenades()
{
    if (!cgs.smokeGrenadeFx)
        return;
    CG_Printf(CON_CHANNEL_CLIENT, "Playing smoke grenades at time %i\n", cg.time);
    cgi.killEffectDef(cgs.smokeGrenadeFx);
    cgi.rewindEffects(cg.time);
    for (int32_t i = 0; i < cg.nextSnap->numEntities; ++i)
    {
        const entityState_t *s = &cg.nextSnap->entities[i];
        const int32_t startTime = s->lerp.u.missile.launchTime;
        if (!(s->lerp.eFlags & 0x10000) || s->time2 < cg.time || startTime > cg.time)
            continue;
        float axis[3][3];
        cgi.byteToDir((uint8_t)s->eventParms[(s->eventSequence - 1) & 3], axis[0]);
        PerpendicularVector(axis[0], axis[2]);
        Vec3Cross(axis[2], axis[0], axis[1]);
        CG_Printf(CON_CHANNEL_CLIENT, "Restarting smoke grenade at time %i at ( %f, %f, %f )\n", startTime,
            s->lerp.pos.trBase[0], s->lerp.pos.trBase[1], s->lerp.pos.trBase[2]);
        cgi.playOrientedEffect(cgs.smokeGrenadeFx, startTime, s->lerp.pos.trBase, axis);
    }
}

} // namespace qos
