// Players and corpses. cgame_mp/cg_players_mp.cpp of the original.

#include "cg_local.h"
#include "cg_math.h"

#include "xanim/dobj_management.h"

#include <cstring>

namespace qos
{

using namespace bg_math;

// Where the player was last frame, for the smoothing of steps. 0x12A54960 and after
static struct
{
    float origin[3];
    float velocity[3];
    int32_t time;
} cg_lastPlayers[MAX_CLIENTS];

const float *CG_GetPlayerVelocity(int32_t clientNum)
{
    return cg_lastPlayers[clientNum].velocity;
}

void CG_CopyCorpseInfo(clientInfo_t *corpse, const clientInfo_t *player)
{
    std::memcpy(corpse, player, sizeof(*corpse));
}

// The bones of the player that code turns. jb_mp_s: 0x102B7CF0
void CG_Player_PreControllers(DObj_s *obj, centity_t *cent)
{
    cent->pose.eType = (uint8_t)cent->nextState.eType;
    clientInfo_t *ci = &cg.bgs.clientinfo[cent->nextState.clientNum];
    if (!ci->infoValid)
    {
        cent->pose.info.player.control = nullptr;
        return;
    }
    // Reads the angles into ci->control. False: nothing is turned.
    if (!cgi.playerDoControllersSetup(&cent->nextState, ci, cg.frametime))
        return;
    cent->pose.info.player.tag[0] = 0xFE;
    DObjGetBoneIndex(obj, cgi.internString("clip_ctrl"), &cent->pose.info.player.tag[0]);
    cent->pose.info.player.control = &ci->control;
}

// jb_mp_s: 0x102B1AC0
void CG_ResetPlayerEntity(int32_t localClientNum, centity_t *cent)
{
    clientInfo_t *ci = &cg.bgs.clientinfo[cent->nextState.clientNum];
    if (!(cent->nextState.lerp.eFlags & EF_DEAD))
    {
        if (DObj_s *obj = CG_GetClientDObj(cent->nextState.number))
        {
            XAnimClearTreeGoalWeights(ci->pXAnimTree, 0, 0.0f);
            XAnimSetCompleteGoalWeight(obj, cg.bgs.generic_human.torso, 0.0f, 0.0f, 1.0f, 0, 0, false);
            XAnimSetCompleteGoalWeight(obj, cg.bgs.generic_human.legs, 1.0f, 0.0f, 1.0f, 0, 0, false);
            XAnimSetCompleteGoalWeight(obj, cg.bgs.generic_human.turning, 0.0f, 0.0f, 1.0f, 0, 0, false);
            ci->legs = {};
            ci->legs.yawAngle = ci->playerAngles[1];
            ci->torso = {};
            ci->torso.yawAngle = ci->playerAngles[1];
            ci->torso.pitchAngle = ci->playerAngles[0];
        }
    }
    if (cgv.cg_debugposition.enabled)
    {
        CG_Printf(CON_CHANNEL_PLAYERWEAP, "%i ResetPlayerEntity yaw=%i\n", cent->nextState.number,
            (int32_t)ci->torso.yawAngle);
    }
}

// Models and weapon of a player as they are in the snapshot. 0x1044B0F0
void CG_UpdatePlayerDObj(int32_t localClientNum, centity_t *cent, clientInfo_t *ci)
{
    const int32_t entnum = cent->nextState.number;
    cgi.beginMarksUpdate(CG_GetClientDObj(entnum));
    cgi.updatePlayerDObj(localClientNum, CG_GetClientDObj(entnum), &cent->nextState, ci, false);
    cgi.endMarksUpdate(entnum, CG_GetClientDObj(entnum));
}

// Which animations run, for another player or for the own one in the third person. jb_mp_s: 0x102B2B00
void CG_UpdatePlayerAnimation(int32_t localClientNum, centity_t *cent)
{
    const entityState_t *s = &cent->nextState;
    clientInfo_t *ci = &cg.bgs.clientinfo[s->clientNum];
    DObj_s *obj = CG_GetClientDObj(s->number);
    cent->pose.unknown_20 = 1;
    if (!obj || s->lerp.eFlags & (EF_NODRAW | EF_DEAD))
        return;
    if (CG_IsPlayerFollowed() && s->number == cg.nextSnap->ps.clientNum && !cg.renderingThirdPerson)
        return;
    const bool inCover = s->lerp.u.player.coverStateFlags & COVER_IN_COVER;
    if (inCover)
    {
        cgi.coverPlayerAnim(localClientNum, cent, ci, cg.frametime);
    }
    else
    {
        if (DObjHasPlayer(obj))
            cgi.coverCleanup(s->clientNum, obj);
        // After cover the model is made anew.
        if (ci->cover.flags & 4)
        {
            ci->cover.flags &= ~4u;
            ci->dobjDirty = 1;
        }
        cgi.playerAnimation(localClientNum, s, ci);
    }
    if (s->lerp.eFlags & EF_TURRET_ACTIVE)
        CG_Unported("CG_PlayerTurretPositionAndBlend", 0x102B20B0);
    if (inCover)
        cent->pose.angles[1] = s->lerp.u.player.modelYaw;
    CG_Player_PreControllers(obj, cent);
    // The shadow of the own player is another DObj with the same animation.
    if (cg.bgs.isInFirstPerson && cg.bgs.isInFirstPerson(localClientNum, s->number))
    {
        if (DObj_s *shadow = CG_GetClientDObj(cgv.bg_shadowEntityNum.integer))
            DObjTransfer(shadow, obj, 0.05f);
    }
}

// Steps up and down of the players are drawn softly. jb_mp_s: 0x102B1070
static void CG_SmoothPlayerSteps(centity_t *cent)
{
    const int32_t entnum = cent->nextState.number;
    if (entnum >= com_playerSlots)
        return;
    auto &last = cg_lastPlayers[entnum];
    float *origin = cent->pose.origin;
    const float smoothing = cgv.cg_viewZSmoothing.value;
    if (cg.predictedPlayerState.clientNum == entnum)
    {
        const int32_t pmType = cg.nextSnap->ps.pm_type;
        if (!cg.playerTeleported && cg.predictedPlayerState.groundEntityNum != ENTITYNUM_NONE
            && (pmType == PM_NORMAL || pmType == PM_NOCLIP || pmType == PM_UFO))
        {
            origin[2] = (float)((origin[2] - last.origin[2]) * (double)smoothing + last.origin[2]);
        }
        Vec3Copy(origin, last.origin);
        Vec3Copy(cg.predictedPlayerState.velocity, last.velocity);
        return;
    }
    if (cent->nextState.groundEntityNum != ENTITYNUM_NONE && Vec3DistanceSq(last.origin, origin) < 4096.0f)
        origin[2] = (float)((origin[2] - last.origin[2]) * (double)smoothing + last.origin[2]);
    if (last.time != cg.time)
    {
        const float perSecond = 1000.0f / (float)(cg.time - last.time);
        for (int32_t i = 0; i < 3; ++i)
            last.velocity[i] = (origin[i] - last.origin[i]) * perSecond;
    }
    last.time = cg.time;
    Vec3Copy(origin, last.origin);
}

// On a pipe, ladder or ledge the hands are empty. jb_mp_s: 0x102B1C80
static void CG_HideWeaponInTraversal(centity_t *cent)
{
    clientInfo_t *ci = &cg.bgs.clientinfo[cent->nextState.clientNum];
    const uint32_t cover = cent->nextState.lerp.u.player.coverStateFlags;
    if (!ci->iDObjWeapon || (cover & COVER_IN_COVER && !(cover & COVER_MODE_EXIT_COVER)))
        return;
    if (!cgi.getWeaponDef(ci->iDObjWeapon)->worldModel)
        return;
    // Only a body that has the bone for it.
    DObj_s *const obj = CG_GetClientDObj(cent->nextState.number);
    const char *const bone = ci->leftHandGun ? cgv.cg_weaponleftbone.string : cgv.cg_weaponrightbone.string;
    float place[3];
    if (!obj || !CG_DObjGetWorldTagPos(&cent->pose, obj, cgi.internString(bone), place))
        return;
    const bool hide = cent->nextState.lerp.eFlags & EF_TRAVERSING;
    if (ci->hideWeapon == hide)
        return;
    ci->hideWeapon = hide;
    ci->dobjDirty = 1;
}

static float CG_PlayerLightingHeight(const centity_t *cent)
{
    if (cent->nextState.lerp.eFlags & EF_PRONE)
        return 12.0f;
    return cent->nextState.lerp.eFlags & EF_CROUCHING ? 20.0f : 32.0f;
}

// The parts of the model of the own player: by the name of a bone. 0x105762EC
enum playerModelPart_t : int32_t
{
    PLAYER_PART_BODY = 0,
    PLAYER_PART_HEAD = 1,
    PLAYER_PART_WEAPON = 2,
};

// Which models of the own DObj are body, head and weapon, a bit for each. jb_mp_s: 0x102B13B0
static void CG_GetPlayerPartMasks(const DObj_s *obj, const playerState_t *ps, const WeaponDef *weapDef,
    uint32_t (&masks)[3])
{
    masks[0] = masks[1] = masks[2] = 0;
    int32_t rocketIndex = 0;
    for (int32_t i = 0; i < obj->numModels; ++i)
    {
        const XModel *model = obj->models[i];
        bool isAttachment = false;
        for (const XModel *attached : weapDef->attachModel)
            isAttachment |= attached == model;
        if (isAttachment)
            masks[PLAYER_PART_WEAPON] |= 1u << i;
        if (model == weapDef->rocketModel)
        {
            if (CG_IsBulletShown(weapDef, rocketIndex, ps))
                masks[PLAYER_PART_WEAPON] |= 1u << i;
            ++rocketIndex;
            continue;
        }
        if (isAttachment)
            continue;
        masks[cgi.getPlayerModelPart(model)] |= 1u << i;
    }
}

// The own body in the view fades where the camera is in it. jb_mp_s: 0x102B1DD0
void CG_SetPlayerFade(DObj_s *obj, int32_t entnum)
{
    if (obj->numModels <= 1)
        return;
    if (!CG_IsPlayerFollowed() || entnum != cg.nextSnap->ps.clientNum)
    {
        DObjSetFadeMask(obj, 0);
        DObjSetFadeAlpha(obj, 1.0f);
        return;
    }
    const playerState_t *ps = &cg.predictedPlayerState;
    float head[3]{};
    CG_DObjGetWorldTagPos(&cg.predictedPlayerEntity.pose, obj, cgi.internString("head"), head);
    const float distance = std::sqrt(Vec3DistanceSq(cg.refdef.viewModelOrigin, head));
    uint32_t masks[3];
    CG_GetPlayerPartMasks(obj, ps, cgi.getWeaponDef(CG_GetViewmodelWeapon(ps)), masks);
    const uint32_t all = masks[0] | masks[1] | masks[2];
    const uint32_t others = ~all; // bits without a model, faded with every mode as in the DLL
    uint32_t mask = 0;
    switch (cgv.cg_viewPlayerFade.integer)
    {
    case 0: // auto
        break;
    case 2:
        mask = masks[PLAYER_PART_HEAD];
        break;
    case 3:
        mask = masks[PLAYER_PART_BODY];
        break;
    case 4:
        mask = masks[PLAYER_PART_WEAPON];
        break;
    case 5:
        mask = masks[PLAYER_PART_BODY] | masks[PLAYER_PART_HEAD];
        break;
    case 6:
        mask = masks[PLAYER_PART_HEAD] | masks[PLAYER_PART_WEAPON];
        break;
    case 7:
        mask = masks[PLAYER_PART_BODY] | masks[PLAYER_PART_WEAPON];
        break;
    case 8:
        mask = all;
        break;
    default: // none
        break;
    }
    if (cgv.cg_viewPlayerFade.integer)
    {
        DObjSetFadeMask(obj, mask | others);
        DObjSetFadeAlpha(obj, 0.0f);
        return;
    }

    const float minDist = cgv.cg_viewHeadFadeDistMin.value;
    const float maxDist = cgv.cg_viewHeadFadeDistMax.value;
    float alpha = 1.0f;
    if (distance < minDist)
    {
        mask = masks[PLAYER_PART_HEAD];
        alpha = 0.0f;
    }
    else if (distance <= maxDist)
    {
        mask = all;
        alpha = (distance - minDist) / (maxDist - minDist);
    }
    const uint32_t cover = ps->coverState.flags;
    if (cover & COVER_IN_COVER)
    {
        mask = 0;
        alpha = 1.0f;
        if (cover & COVER_MODE_MOVE_AIM)
        {
            mask = all;
            alpha = cgi.coverMoveAimFade(ps);
        }
        else if (cover & COVER_MODE_EXIT_COVER)
        {
            mask = all;
        }
    }
    float zoomFrac;
    const bool mantles = ps->pm_flags & PMF_TRAVERSING && ps->travState.type >= TRAV_MANTLE_44
        && ps->travState.type <= TRAV_MANTLE_56;
    if (CG_GetWeaponZoomFrac(&zoomFrac) || mantles)
    {
        mask = all;
        alpha = 0.0f;
    }
    if (alpha == 1.0f)
    {
        DObjSetFadeMask(obj, others);
        DObjSetFadeAlpha(obj, 0.0f);
        return;
    }
    DObjSetFadeMask(obj, mask | others);
    DObjSetFadeAlpha(obj, alpha);
}

// jb_mp_s: 0x102B3170
void CG_Player(int32_t localClientNum, centity_t *cent)
{
    const entityState_t *s = &cent->nextState;
    if (s->lerp.eFlags & EF_NODRAW)
        return;
    const bool isPlayerView = CG_IsPlayerFollowed() && s->number == cg.nextSnap->ps.clientNum;
    if (isPlayerView && !cg.renderingThirdPerson)
        return;
    DObj_s *obj = CG_GetClientDObj(s->number);
    if (!obj)
        return;
    DObj_s *shadow = nullptr;
    const int32_t shadowNum = cgv.bg_shadowEntityNum.integer;
    if (cg.bgs.isInFirstPerson && cg.bgs.isInFirstPerson(localClientNum, s->number))
        shadow = CG_GetClientDObj(shadowNum);
    // Once more: his IK state may have been made in this frame, for the camera.
    if (isPlayerView)
        cgi.updateIK(cg.time, s->number);
    if (s->lerp.eFlags & EF_DEAD)
        return;
    const clientInfo_t *ci = &cg.bgs.clientinfo[s->clientNum];
    if (!isPlayerView)
        CG_UpdatePlayerAnimation(localClientNum, cent);
    CG_SmoothPlayerSteps(cent);
    CG_HideWeaponInTraversal(cent);
    if (ci->clientNum != s->number)
        CG_UpdateCullOrigin(localClientNum, s->number, cent->pose.origin);
    const float lightingOrigin[3] = { cent->pose.origin[0], cent->pose.origin[1],
        cent->pose.origin[2] + CG_PlayerLightingHeight(cent) };
    CG_SetPlayerFade(obj, s->number);
    // The model in the view throws no shadow when it has one of its own for that.
    const bool useShadow = shadow && !cg.viewMoved;
    obj->sceneFlags = useShadow ? DOBJ_SCENE_PLAYER | DOBJ_SCENE_NO_SHADOW : DOBJ_SCENE_PLAYER;
    // SUQOS: DEVIATION - what has the flag 2 gets a field of view of its own, cg_vm_fov. The arms and the weapon of the
    // first person are this model.
    const bool isFirstPerson = cg.bgs.isInFirstPerson && cg.bgs.isInFirstPerson(localClientNum, s->number);
    const uint32_t renderFlags = isFirstPerson && cgv.cg_vm_fov.value > 0.0f ? 4 | 2 : 4;
    cgi.addDObjToScene(obj, &cent->pose, s->number, renderFlags, lightingOrigin, 0.0f);
    if (useShadow)
    {
        shadow->sceneFlags = DOBJ_SCENE_SHADOW_ONLY | DOBJ_SCENE_NO_DYNAMIC_LIGHTS;
        cgi.addDObjToScene(shadow, &cent->pose, shadowNum, 4, lightingOrigin, 0.0f);
    }
    CG_AddPlayerWeapon(localClientNum, nullptr, cent, true);
    if (cg.predictedPlayerState.pm_type == PM_NORMAL && !(cg.predictedPlayerState.otherFlags & 2)
        && cg.clientNum != s->number)
    {
        cgi.addAimTarget(localClientNum, cent);
    }
}

// jb_mp_s: 0x102B2F20
void CG_Corpse(int32_t localClientNum, centity_t *cent)
{
    const entityState_t *s = &cent->nextState;
    if (s->lerp.eFlags & EF_NODRAW)
        return;
    clientInfo_t *ci = &cgs.corpseinfo[s->number - com_playerSlots];
    CG_UpdatePlayerDObj(localClientNum, cent, ci);
    DObj_s *obj = CG_GetClientDObj(s->number);
    if (!obj)
        return;
    cgi.playerAnimation(localClientNum, s, ci);
    CG_UpdateCullOrigin(localClientNum, s->number, cent->pose.origin);
    const float lightingOrigin[3] = { cent->pose.origin[0], cent->pose.origin[1],
        cent->pose.origin[2] + CG_PlayerLightingHeight(cent) };
    cgi.addDObjToScene(obj, &cent->pose, s->number, 0, lightingOrigin, 0.0f);
}

// ---- icons above the heads ----

// jb_mp_s: 0x102B2950
static void CG_PlayerFloatSprite(const centity_t *cent, Material *material, float radius, int32_t additionalHeight,
    bool fixedScreenSize, uint8_t alpha)
{
    if (CG_IsPlayerFollowed() && cent->nextState.number == cg.nextSnap->ps.clientNum && !cg.renderingThirdPerson)
        return;
    float size = radius + 10.0f;
    if (fixedScreenSize)
        size = (float)(size * 0.00430000014603138);
    DObj_s *obj = CG_GetClientDObj(cent->nextState.number);
    float origin[3];
    if (obj && CG_DObjGetWorldTagPos(&cent->pose, obj, cgi.internString("head"), origin))
    {
        origin[2] = (float)((float)additionalHeight + 21.0 + origin[2]);
    }
    else
    {
        Vec3Copy(cent->pose.origin, origin);
        origin[2] = (float)((float)additionalHeight + 82.0 + origin[2]);
    }
    cgi.addSprite(material, origin, size, cgv.cg_headIconMinScreenRadius.value, alpha, fixedScreenSize);
}

// jb_mp_s: 0x102B2CF0
static void CG_PlayerSprites(const centity_t *cent)
{
    const entityState_t *s = &cent->nextState;
    const clientInfo_t *ci = &cg.bgs.clientinfo[s->clientNum];
    const clientInfo_t *viewer = &cg.bgs.clientinfo[cg.nextSnap->ps.clientNum];
    if (!ci->infoValid || !viewer->infoValid)
        return;
    const float iconSize = cgv.cg_scriptIconSize.value;
    const bool constantSize = cgv.cg_constantSizeHeadIcons.enabled;
    int32_t height = 0;
    // The icon that the game script gave him, for his team or for all.
    if (s->iHeadIcon
        && (!s->iHeadIconTeam || viewer->team == TEAM_SPECTATOR || s->iHeadIconTeam == (int32_t)viewer->team))
    {
        if (Material *icon = CG_RegisterMaterial(CG_ConfigString(CS_HEAD_ICONS + s->iHeadIcon - 1)))
        {
            CG_PlayerFloatSprite(cent, icon, iconSize, 0, constantSize, 100);
            height = (int32_t)iconSize + 16;
        }
    }
    if (s->number == cg.clientNum && cg.inKillCam)
    {
        CG_PlayerFloatSprite(cent, cgMedia.youInKillCamMaterial, cgv.cg_youInKillCamSize.value, height, true, 255);
        return;
    }
    const uint32_t eFlags = s->lerp.eFlags;
    if (eFlags & 0x80)
        CG_PlayerFloatSprite(cent, cgMedia.connectionMaterial, cgv.cg_connectionIconSize.value, height, false, 255);
    else if (s->number == cgv.cg_rival.integer)
        CG_PlayerFloatSprite(cent, cgMedia.rivalMaterial, iconSize, height, constantSize, 255);
    else if ((ci->team == viewer->team || viewer->team == TEAM_SPECTATOR) && eFlags & EF_IN_MENU)
        CG_PlayerFloatSprite(cent, cgMedia.balloonMaterial, cgv.cg_voiceIconSize.value, height - 5, false, 255);
}

void CG_AddAllPlayerSpriteDrawSurfs(int32_t localClientNum)
{
    for (int32_t i = 0; i < cg.nextSnap->numEntities; ++i)
    {
        const centity_t *cent = CG_GetEntity(cg.nextSnap->entities[i].number);
        if (cent->nextState.eType == ET_PLAYER)
            CG_PlayerSprites(cent);
    }
}

} // namespace qos
