// What changes in the state of the followed player. cgame/cg_playerstate.cpp of the original.

#include "cg_local.h"
#include "cg_math.h"

#include "xanim/dobj_management.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

// jb_mp_s: 0x10455D50
void CG_DamageFeedback(int32_t localClientNum, int32_t yawByte, int32_t pitchByte, int32_t damage)
{
    float scale = cgv.bg_viewKickScale.value;
    float maxKick = cgv.bg_viewKickMax.value;
    cgi.getPlayerTypeViewKick(cg.predictedPlayerState.curPlayerType, &scale, &maxKick);
    float kick = (float)damage * scale;
    if (kick < cgv.bg_viewKickMin.value)
        kick = cgv.bg_viewKickMin.value;
    else if (kick > maxKick)
        kick = maxKick;

    if (yawByte == 255 && pitchByte == 255)
    {
        cg.v_dmg_roll = 0.0f;
        cg.v_dmg_pitch = -kick;
    }
    else
    {
        const float yaw = (float)((float)yawByte / 255.0 * 360.0);
        const float pitch = (float)((float)pitchByte / 255.0 * 360.0);
        const float angles[3] = { pitch, yaw, 0.0f };
        float dir[3];
        AngleVectors(angles, dir, nullptr, nullptr);
        cg.v_dmg_roll = Vec3Dot(cg.refdef.viewaxis[1], dir) * -kick;
        cg.v_dmg_pitch = Vec3Dot(cg.refdef.viewaxis[0], dir) * kick;

        int32_t slot = 0;
        for (int32_t i = 1; i < 8; ++i)
        {
            if (cg.viewDamage[i].time < cg.viewDamage[slot].time)
                slot = i;
        }
        cg.viewDamage[slot].time = cg.snap->serverTime;
        cg.viewDamage[slot].duration = cgv.cg_hudDamageIconTime.integer;
        const float random = (float)std::rand() * 0.000030517578125f;
        cg.viewDamage[slot].yaw = AngleNormalize360((random - 0.5) * 20.0 + yaw);
    }
    cg.v_dmg_time = cg.time + 500;
    cg.damageTime = cg.snap->serverTime;
    if (cg.snap->serverTime - cg.lastPainSoundTime > (int32_t)(cgv.player_breath_snd_delay.value * 1000.0))
    {
        cg.lastPainSoundTime = cg.snap->serverTime;
        cgi.playSound(cg.nextSnap->ps.clientNum, cg.nextSnap->ps.origin, cgSounds.playerPain);
    }
    CG_MenuShowNotify(localClientNum, MENU_SHOW_HEALTH);
}

// jb_mp_s: 0x10456180
void CG_Respawn(int32_t localClientNum)
{
    cg.predictedPlayerState = cg.snap->ps;
    if (DObj_s *obj = CG_GetClientDObj(cg.predictedPlayerState.clientNum); DObjHasPlayer(obj))
        cgi.coverCleanup(cg.predictedPlayerState.clientNum, obj);
    cg.weaponSelect = cg.predictedPlayerState.weapon;
    cg.weaponSelectTime = cg.time;
    cg.equippedOffHand = cg.predictedPlayerState.offHandIndex;
    cg.cursorHintIcon = 0;
    cg.cursorHintTime = 0;
    cg.proneBlockedEndTime = 0;
    Vec3Clear(cg.swayViewAngles);
    Vec3Clear(cg.swayAngles);
    Vec3Clear(cg.swayOffset);
    Vec3Clear(cg.kickAngles);
    Vec3Clear(cg.kickAVel);
    cg.xyspeed = 0.0f;
    cg.playerEntity = {};
    cg.damageTime = 0;
    cg.lastPainSoundTime = 0;
    cg.v_dmg_pitch = 0.0f;
    cg.v_dmg_roll = 0.0f;
    Vec3Clear(cg.vGunOffset);
    Vec3Clear(cg.vGunSpeed);
    std::memset(cg.viewDamage, 0, sizeof(cg.viewDamage));
    CG_ClearCameraShakes();
    Vec3Clear(cg.predictedError);
    cg.adsViewErrorDone = 0;
    cgi.resetStance();
    cgi.resetAds();
    CG_SetEquippedOffHand(localClientNum, cg.predictedPlayerState.offHandIndex);
    cg.healthOverlayHurt = false;
    cg.healthOverlayToAlpha = cgv.hud_healthOverlay_phaseEnd_toAlpha.value;
    cg.healthOverlayOldHealth = 1.0f;
    cg.healthOverlayPulseDuration = 0;
    cg.healthOverlayPulsePhase = 0;
    cg.healthOverlayPulseIndex = 0;
    cg.holdBreathInTime = 0;
    cg.holdBreathDelay = 0;
    cg.playerEntity.sprintFrac = 0.0f;
    cg.heightToCeiling = 3.4028235e38f;
    cg.holdBreathTime = -1;
    cg.holdBreathFrac = 0.0f;
}

// Plays the events that ps has and ops has not. jb_mp_s: 0x104563F0
void CG_TransitionPlayerState(int32_t localClientNum, playerState_t *ps, playerState_t *ops)
{
    if (ops->eventSequence > ps->eventSequence + 64)
        ops->eventSequence -= 256;
    for (int32_t i = ps->eventSequence - MAX_EVENTS; i < ps->eventSequence; ++i)
    {
        const int32_t slot = i & (MAX_EVENTS - 1);
        if (i < ops->eventSequence && (i <= ops->eventSequence - MAX_EVENTS || ps->events[slot] == ops->events[slot]))
            continue;
        cg.predictedPlayerEntity.nextState.eventParm = (uint8_t)ps->eventParms[slot];
        CG_EntityEvent(localClientNum, &cg.predictedPlayerEntity, ps->events[slot]);
    }
}

} // namespace qos
