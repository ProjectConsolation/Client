// The player's own movement, ahead of the server. cgame_mp/cg_predict_mp.cpp of the original.

#include "cg_local.h"
#include "cg_math.h"

#include "qcommon/cm_surfaceflags.h"

#include <cmath>
#include <cstdlib>

namespace qos
{

using namespace bg_math;

constexpr int32_t CMD_BACKUP = 128;

static pmove_t cg_pmove; // 0x11493060

// jb_mp_s: 0x10288260
void CG_InterpolatePlayerState(int32_t localClientNum, bool grabAngles)
{
    const snapshot_t *prev = cg.snap;
    const snapshot_t *next = cg.nextSnap;
    playerState_t *out = &cg.predictedPlayerState;
    *out = next->ps;
    if (grabAngles)
    {
        usercmd_t cmd;
        cgi.getUserCmd(localClientNum, cgi.getCurrentCmdNumber(localClientNum), &cmd);
        cgi.updateViewAngles(out, 0.0f, &cmd);
    }
    if (next->serverTime <= prev->serverTime)
        return;
    const float f = cg.frameInterpolation;
    int32_t bobCycle = next->ps.bobCycle;
    if (bobCycle < prev->ps.bobCycle)
        bobCycle += 256;
    out->bobCycle = prev->ps.bobCycle + (int32_t)((double)(bobCycle - prev->ps.bobCycle) * f);
    out->aimSpreadScale = LerpFloat(prev->ps.aimSpreadScale, next->ps.aimSpreadScale, f);
    for (int32_t i = 0; i < 3; ++i)
    {
        out->origin[i] = LerpFloat(prev->ps.origin[i], next->ps.origin[i], f);
        out->velocity[i] = LerpFloat(prev->ps.velocity[i], next->ps.velocity[i], f);
        if (grabAngles)
            continue;
        out->viewangles[i] = LerpAngle(prev->ps.viewangles[i], next->ps.viewangles[i], f);
        out->delta_angles[i] = LerpAngle(prev->ps.delta_angles[i], next->ps.delta_angles[i], f);
    }
    out->viewHeightCurrent = LerpFloat(prev->ps.viewHeightCurrent, next->ps.viewHeightCurrent, f);
    out->leanf = LerpFloat(prev->ps.leanf, next->ps.leanf, f);
    out->fWeaponPosFrac = LerpFloat(prev->ps.fWeaponPosFrac, next->ps.fWeaponPosFrac, f);
    if (!next->ps.cursorHint)
    {
        out->cursorHintString = -1;
        out->cursorHintEntIndex = ENTITYNUM_NONE;
    }
}

// An item that lies there is taken at once, without waiting for the server. jb_mp_s: 0x10288170
static void CG_TouchItem(centity_t *cent)
{
    playerState_t *ps = &cg.predictedPlayerState;
    if (!cgv.cg_predictItems.enabled || cent->miscTime == cg.time)
        return;
    if (!cgi.playerTouchesItem(ps, &cent->nextState, cg.time))
        return;
    const int32_t item = cent->nextState.index;
    // Only the ammo of a weapon that the player has.
    if (!(ps->weapons[item >> 5] & 1u << (item & 31)) || !cgi.canItemBeGrabbed(&cent->nextState, ps, true))
        return;
    cent->nextState.lerp.eFlags |= 0x20; // no longer drawn
    cent->miscTime = cg.time;
    const int32_t slot = ps->eventSequence & (MAX_EVENTS - 1);
    ps->events[slot] = EV_ITEM_PICKUP;
    ps->eventParms[slot] = (uint8_t)item;
    ps->eventSequence = (uint8_t)(ps->eventSequence + 1);
}

// The DLL has a list of the items in the snapshot, made as they are taken over from it. jb_mp_s: 0x10288210
static void CG_TouchTriggerPrediction()
{
    if (cg.predictedPlayerState.pm_type != PM_NORMAL && cg.predictedPlayerState.pm_type != PM_NORMAL_LINKED)
        return;
    for (int32_t i = 0; i < cg.nextSnap->numEntities; ++i)
    {
        centity_t *cent = CG_GetEntity(cg.nextSnap->entities[i].number);
        if (cent->nextState.eType == ET_ITEM && cent->nextState.solid)
            CG_TouchItem(cent);
    }
}

// The server put the player somewhere else than he was drawn. The error goes to 0 over cg_errorDecay ms.
static void CG_AddPredictionError(const playerState_t *oldPS, const float *adjusted)
{
    const int32_t showMiss = cgv.cg_showmiss.integer;
    float delta[3];
    Vec3Sub(oldPS->origin, adjusted, delta);
    if (showMiss && (delta[0] != 0.0f || delta[1] != 0.0f || delta[2] != 0.0f))
        CG_PrintError(CON_CHANNEL_PLAYERWEAP, "prediction error\n");
    const float length = Vec3Length(delta);
    if (length <= 0.1000000014901161)
        return;
    if (showMiss)
        CG_Printf(CON_CHANNEL_PLAYERWEAP, "Prediction miss: %f\n", length);
    const float decay = cgv.cg_errordecay.value;
    float fraction = 0.0f;
    if (decay != 0.0f)
    {
        fraction = (float)((decay - (float)(cg.time - cg.predictedErrorTime)) / decay);
        if (fraction < 0.0f)
            fraction = 0.0f;
        else if (fraction > 0.0f && showMiss)
            CG_Printf(CON_CHANNEL_PLAYERWEAP, "Double prediction decay: %f\n", fraction);
    }
    for (int32_t i = 0; i < 3; ++i)
        cg.predictedError[i] = (float)((double)cg.predictedError[i] * fraction + delta[i]);
    cg.predictedErrorTime = cg.oldTime;
}

// A step up or down is drawn over cg_viewZSmoothingTime. 0x10288BC0
static void CG_SmoothStepView(const pmove_t *pm, int32_t snapshotPmType)
{
    const float smoothingTime = (float)(cgv.cg_viewZSmoothingTime.value * 1000.0);
    const int32_t passed = cg.time - cg.predictedStepTime;
    const bool freeMove = snapshotPmType != PM_NORMAL && snapshotPmType != PM_NOCLIP && snapshotPmType != PM_UFO;
    const float change = pm->viewChange;
    if (change == 0.0f || pm->viewChangeTime == cg.predictedStepTime || cg.playerTeleported || freeMove
        || std::fabs(change) < cgv.cg_viewZSmoothingMin.value)
    {
        if ((float)passed > smoothingTime)
            cg.predictedStep = 0.0f;
        return;
    }
    float left = 0.0f;
    if (smoothingTime > (float)passed)
    {
        const int32_t since = pm->viewChangeTime - cg.predictedStepTime;
        if (since >= 0 && since < (int32_t)smoothingTime)
            left = (float)((1.0 - (float)since / (float)(int32_t)smoothingTime) * cg.predictedStep);
    }
    const float max = cgv.cg_viewZSmoothingMax.value;
    cg.predictedStep = ClampFloat(left + change, -max, max);
    cg.predictedStepTime = pm->viewChangeTime;
}

// Runs all commands that the server has not seen on top of its last state. jb_mp_s: 0x10288670
static void CG_PredictPlayerState_Internal(int32_t localClientNum)
{
    playerState_t *ps = &cg.predictedPlayerState;
    const playerState_t *snapPS = &cg.nextSnap->ps;
    if (cg.demoType != DEMO_TYPE_NONE || snapPS->otherFlags & 2)
    {
        CG_InterpolatePlayerState(localClientNum, false);
        return;
    }
    if (cgv.cg_nopredict.enabled || cgv.g_synchronousClients.enabled)
    {
        CG_InterpolatePlayerState(localClientNum, true);
        return;
    }
    pmove_t *pm = &cg_pmove;
    pm->ps = ps;
    pm->handler = 0;
    pm->tracemask = ps->pm_type < PM_DEAD ? MASK_PLAYERSOLID : MASK_DEADSOLID;
    if (snapPS->pm_type == PM_SPECTATOR)
        pm->tracemask &= ~0x2010000;
    pm->viewChangeTime = cg.predictedStepTime;
    pm->viewChange = 0.0f;

    // The oldest command must still be there.
    const int32_t currentCmd = cgi.getCurrentCmdNumber(localClientNum);
    const int32_t firstCmd = currentCmd - CMD_BACKUP + 1;
    usercmd_t latestCmd;
    if (!cgi.getUserCmd(localClientNum, firstCmd, &latestCmd))
    {
        if (cgv.cg_showmiss.integer)
            CG_Printf(CON_CHANNEL_PLAYERWEAP, "exceeded PACKET_BACKUP on commands\n");
        return;
    }
    static playerState_t oldPlayerState;
    oldPlayerState = *ps;
    cgi.getUserCmd(localClientNum, currentCmd, &latestCmd);
    *ps = *snapPS;
    // Two fields that the server does not send.
    ps->oldVelocity[0] = oldPlayerState.oldVelocity[0];
    ps->oldVelocity[1] = oldPlayerState.oldVelocity[1];
    ps->movementDirExact = oldPlayerState.movementDirExact;
    cg.physicsTime = cg.nextSnap->serverTime;
    if (ps->pm_type == PM_NORMAL_LINKED || ps->pm_type == PM_DEAD_LINKED)
        CG_InterpolatePlayerState(localClientNum, false);
    float deltaAngles[3];
    CG_AdjustPositionForMover(localClientNum, ps->origin, ps->groundEntityNum, cg.physicsTime, cg.time, ps->origin,
        deltaAngles);

    bool moved = false;
    if (snapPS->commandTime >= latestCmd.serverTime)
    {
        Vec3Copy(oldPlayerState.viewangles, ps->viewangles);
    }
    else
    {
        for (int32_t cmdNum = firstCmd; cmdNum <= currentCmd; ++cmdNum)
        {
            cgi.getUserCmd(localClientNum, cmdNum, &pm->cmd);
            if (pm->cmd.serverTime <= ps->commandTime || pm->cmd.serverTime > latestCmd.serverTime
                || !cgi.getUserCmd(localClientNum, cmdNum - 1, &pm->oldcmd))
            {
                continue;
            }
            // The state that was drawn last can be compared with the server's when both are for the same command.
            if (ps->commandTime == oldPlayerState.commandTime)
            {
                float adjusted[3];
                CG_AdjustPositionForMover(localClientNum, ps->origin, ps->groundEntityNum, cg.time, cg.oldTime,
                    adjusted, deltaAngles);
                ps->delta_angles[1] += deltaAngles[1];
                CG_AddPredictionError(&oldPlayerState, adjusted);
            }
            cgi.Pmove(pm, moved);
            CG_TouchTriggerPrediction();
            moved = true;
            if (ps->coverState.flags & COVER_IN_COVER)
                cg.coverExitFrames = cgv.cover_exit_cover_trans_frames.integer;
        }
    }
    if (!(ps->coverState.flags & COVER_IN_COVER) && cg.coverExitFrames > 0)
        --cg.coverExitFrames;
    if (cgv.cg_showmiss.integer > 1)
        CG_Printf(CON_CHANNEL_PLAYERWEAP, "[%i : %i] ", pm->cmd.serverTime, cg.time);
    if (!moved && cgv.cg_showmiss.integer)
        CG_Printf(CON_CHANNEL_PLAYERWEAP, "no prediction run\n");

    // jb_mp_s: 0x10456490
    if (ps->damageEvent != oldPlayerState.damageEvent && ps->damageCount)
        CG_DamageFeedback(localClientNum, ps->damageYaw, ps->damagePitch, ps->damageCount);
    CG_TransitionPlayerState(localClientNum, ps, &oldPlayerState);
    if (ps->pm_flags & PMF_RESPAWNED)
        cgi.setStance(localClientNum, 0);
    if (!ps->cursorHint)
    {
        ps->cursorHintString = -1;
        ps->cursorHintEntIndex = ENTITYNUM_NONE;
    }
    CG_SmoothStepView(pm, snapPS->pm_type);
}

// The sight is a little off each time the player aims. 0x10288F9C
static void CG_AddAdsViewError()
{
    float adsFrac;
    const playerState_t *ps = &cg.predictedPlayerState;
    if (!(cg.nextSnap->ps.otherFlags & 4) || !CG_GetWeaponZoomFrac(&adsFrac))
    {
        cg.adsViewErrorDone = 0;
        return;
    }
    const WeaponDef *weapDef = cgi.getWeaponDef(ps->weapon);
    if (weapDef->adsViewErrorMax == 0.0f || cg.adsViewErrorDone)
        return;
    cg.adsViewErrorDone = 1;
    const float error = LerpFloat(weapDef->adsViewErrorMin, weapDef->adsViewErrorMax, CG_Random());
    const float angle = (float)(CG_Random() * 2.0 * 3.141592741012573);
    cg.offsetAngles[0] = AngleNormalize360(std::sin(angle) * error + cg.offsetAngles[0]);
    cg.offsetAngles[1] = AngleNormalize360(std::cos(angle) * error + cg.offsetAngles[1]);
}

// jb_mp_s: 0x10288F30
void CG_PredictPlayerState(int32_t localClientNum)
{
    playerState_t *ps = &cg.predictedPlayerState;
    cg.lastFrame.aimSpreadScale = ps->aimSpreadScale;
    CG_PredictPlayerState_Internal(localClientNum);
    centity_t *cent = CG_GetEntity(ps->clientNum);
    Vec3Copy(ps->origin, cent->pose.origin);
    cgi.evaluateTrajectory(&cent->currentState.apos, cg.time, cent->pose.angles);
    CG_AddAdsViewError();
    centity_t *predicted = &cg.predictedPlayerEntity;
    predicted->nextState.number = (uint16_t)ps->clientNum;
    cgi.playerStateToEntityState(ps, &predicted->nextState, false, false);
    predicted->currentState = predicted->nextState.lerp;
    // Goes to the server with the next packet, so that it can leave these fields out.
    cgi.setPredictedData(ps->origin, ps->velocity, ps->bobCycle, ps->movementDir);
}

} // namespace qos
