// The entities of the snapshot: where they are now and what is drawn of them. cgame_mp/cg_ents_mp.cpp of the original.

#include "cg_local.h"
#include "cg_math.h"

#include "database/zone/load_world.h"
#include "xanim/dobj_management.h"
#include "xanim/xanim_math.h"

#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

// The place at which the renderer looked up the lights of each entity. 0x1148C690
static float cg_cullOrigins[MAX_GENTITIES][3];

void CG_ForgetCullOrigin(int32_t entnum)
{
    Vec3Set(cg_cullOrigins[entnum], 131072.0f, 131072.0f, 131072.0f);
}

// An entity that has gone further than 16 units is looked up again.
void CG_UpdateCullOrigin(int32_t localClientNum, int32_t entnum, const float *origin)
{
    if (Vec3DistanceSq(cg_cullOrigins[entnum], origin) <= 256.0f)
        return;
    Vec3Copy(origin, cg_cullOrigins[entnum]);
    if (const DObj_s *obj = CG_GetClientDObj(entnum))
        cgi.linkEntityToScene(localClientNum, entnum, origin, obj->radius + 16.0f);
}

// ---- DObjs ----

// jb_mp_s: 0x10424340
void CG_SafeDObjFree(int32_t entnum)
{
    Com_SafeClientDObjFree(entnum, cg.localClientNum);
    cg.iEntityLastType[entnum] = 0;
    cg.pEntityLastXModel[entnum] = nullptr;
    if (entnum == cgv.bg_shadowEntityNum.integer && cg.bgs.clientinfo[cg.clientNum].pXAnimTreeShadow)
        XAnimClearTree(cg.bgs.clientinfo[cg.clientNum].pXAnimTreeShadow);
    centity_t *cent = CG_GetEntity(entnum);
    if (cent->tree)
    {
        XAnimFreeTree(cent->tree, cgi.freeAnimTree);
        cent->tree = nullptr;
    }
}

// The turret's two animations. jb_mp_s: 0x102B8360
static XAnim_s *CG_GetMG42Anims()
{
    static XAnim_s *anims;
    if (!anims)
        anims = cgi.createTurretAnims();
    return anims;
}

// The DObj of an entity with one model, made anew when the model changed. jb_mp_s: 0x102B8B40
DObj_s *CG_PreProcess_GetDObj(int32_t localClientNum, int32_t entnum, int32_t eType, XModel *model, bool forceUpdate)
{
    DObj_s *obj = CG_GetClientDObj(entnum);
    bool keepMarks = false;
    if (obj)
    {
        if (!forceUpdate && model && cg.iEntityLastType[entnum] == eType && cg.pEntityLastXModel[entnum] == model)
            return obj;
        keepMarks = model != nullptr;
        if (keepMarks)
            cgi.beginMarksUpdate(obj);
        else
            cgi.detachMarks(entnum);
        CG_SafeDObjFree(entnum);
        obj = nullptr;
    }
    if (!model)
        return nullptr;

    centity_t *cent = CG_GetEntity(entnum);
    XAnim_s *anims = eType == ET_MG42 ? CG_GetMG42Anims() : eType == ET_HELICOPTER ? cgi.getHelicopterAnims() : nullptr;
    cent->tree = anims ? XAnimCreateTree(anims, cgi.allocAnimTree) : nullptr;

    DObjModel_s models[DOBJ_MAX_SUBMODELS]{};
    int32_t modelCount = 0;
    models[modelCount++] = { model, 0, false };
    if (cent->nextState.eType == ET_ITEM && cent->nextState.index > 0)
        modelCount = CG_AddWeaponAttachments(models, modelCount, cgi.getWeaponDef(cent->nextState.index));
    obj = Com_ClientDObjCreate(models, (uint32_t)modelCount, cent->tree, entnum, localClientNum,
        entnum == cg.clientNum);
    DObjSetHidePartBits(obj, cent->nextState.partBits);
    cg.iEntityLastType[entnum] = eType;
    cg.pEntityLastXModel[entnum] = model;
    if (keepMarks)
        cgi.endMarksUpdate(entnum, obj);
    Vec3Set(cg_cullOrigins[entnum], 131072.0f, 131072.0f, 131072.0f);
    if (eType == ET_HELICOPTER)
        XAnimSetCompleteGoalWeight(obj, 1, 1.0f, 0.2f, 1.0f, 0, 0, true);
    return obj;
}

// Makes the bones that partBits asks for. jb_mp_s: 0x102B8E20
void CG_DObjCalcPose(const cpose_t *pose, DObj_s *obj, const uint32_t *partBits)
{
    DObjLock lock(obj);
    uint32_t bits[DOBJ_MAX_PART_BITS];
    std::memcpy(bits, partBits, sizeof(bits));
    if (!cgi.createSkel(obj))
        return;
    if (DObjSkelAreBonesUpToDate(obj, bits))
        return;
    cgi.doControllers(pose, obj, bits);
    DObjCalcSkel(obj, bits);
}

// The bone with everything that it hangs on: a bone alone would be put on what its parents were in another frame.
// Null without a skeleton. jb_mp_s: 0x102B8E20
const DObjAnimMat *CG_DObjCalcBone(const cpose_t *pose, DObj_s *obj, uint8_t boneIndex)
{
    uint32_t partBits[DOBJ_MAX_PART_BITS]{};
    DObjGetHierarchyBits(obj, boneIndex, partBits);
    CG_DObjCalcPose(pose, obj, partBits);
    return obj->skel.mat ? &obj->skel.mat[boneIndex] : nullptr;
}

static const DObjAnimMat *CG_GetTagMatrix(const cpose_t *pose, DObj_s *obj, uint32_t tagName)
{
    uint8_t boneIndex = 0xFE;
    return DObjGetBoneIndex(obj, tagName, &boneIndex) ? CG_DObjCalcBone(pose, obj, boneIndex) : nullptr;
}

// The bones are relative to refdef.viewOffset. jb_mp_s: 0x102B9370
bool CG_DObjGetWorldTagPos(const cpose_t *pose, DObj_s *obj, uint32_t tagName, float *pos)
{
    const DObjAnimMat *mat = CG_GetTagMatrix(pose, obj, tagName);
    if (!mat)
        return false;
    Vec3Add(mat->trans, cg.refdef.viewOffset, pos);
    return true;
}

// jb_mp_s: 0x102B8ED0
bool CG_DObjGetWorldBoneMatrix(const cpose_t *pose, DObj_s *obj, uint8_t boneIndex, float (*axis)[3], float *origin)
{
    const DObjAnimMat *mat = CG_DObjCalcBone(pose, obj, boneIndex);
    if (!mat)
        return false;
    anim_math::ConvertQuatToMat(mat->quat, mat->transWeight, axis);
    Vec3Add(mat->trans, cg.refdef.viewOffset, origin);
    return true;
}

// jb_mp_s: 0x102B9430
bool CG_DObjGetWorldTagMatrix(const cpose_t *pose, DObj_s *obj, uint32_t tagName, float (*tagMat)[3], float *origin)
{
    uint8_t boneIndex = 0xFE;
    return DObjGetBoneIndex(obj, tagName, &boneIndex) && CG_DObjGetWorldBoneMatrix(pose, obj, boneIndex, tagMat, origin);
}

// What the notetracks of the animations of an entity do. jb_mp_s: 0x102B8770
void CG_ProcessClientNoteTracks(int32_t entnum)
{
    const XAnimNotify_s *notifies;
    const int32_t count = DObjGetClientNotifyList(&notifies);
    for (int32_t i = 0; i < count; ++i)
    {
        const char *name = notifies[i].name;
        if (notifies[i].type & 1 && entnum < com_playerSlots)
        {
            clientInfo_t *ci = &cg.bgs.clientinfo[entnum];
            const bool isLeft = !_stricmp(name, "anim_gunhand = \"left\"");
            if (isLeft || !_stricmp(name, "anim_gunhand = \"right\""))
            {
                ci->leftHandGun = isLeft;
                ci->dobjDirty = 1;
            }
        }
        if (!_strnicmp(name, "sndnt#", 6))
            cgi.playSoundByName(entnum, CG_GetEntity(entnum)->pose.origin, name + 6);
    }
}

// jb_mp_s: 0x102A3B00
void CG_UpdateEntInfo(int32_t localClientNum)
{
    const float dtime = (float)(cg.frametime * 0.001000000047497451);
    for (int32_t i = 0; i < cg.nextSnap->numEntities; ++i)
    {
        const int32_t entnum = cg.nextSnap->entities[i].number;
        if (DObj_s *obj = CG_GetClientDObj(entnum))
        {
            DObjUpdateClientInfo(obj, dtime, true);
            CG_ProcessClientNoteTracks(entnum);
        }
    }
}

// ---- positions ----

// Something that stands on a moving platform goes with it. jb_mp_s: 0x102B70E0
void CG_AdjustPositionForMover(int32_t localClientNum, const float *in, int32_t moverNum, int32_t fromTime,
    int32_t toTime, float *out, float *outDeltaAngles)
{
    if (outDeltaAngles)
        Vec3Clear(outDeltaAngles);
    if (moverNum <= 0 || moverNum >= ENTITYNUM_WORLD)
    {
        Vec3Copy(in, out);
        return;
    }
    const centity_t *mover = CG_GetEntity(moverNum);
    if (mover->nextState.eType != ET_SCRIPTMOVER && mover->nextState.eType != ET_PLANE)
    {
        Vec3Copy(in, out);
        return;
    }
    float oldOrigin[3], oldAngles[3], origin[3], angles[3];
    cgi.evaluateTrajectory(&mover->currentState.pos, fromTime, oldOrigin);
    cgi.evaluateTrajectory(&mover->currentState.apos, fromTime, oldAngles);
    cgi.evaluateTrajectory(&mover->currentState.pos, toTime, origin);
    cgi.evaluateTrajectory(&mover->currentState.apos, toTime, angles);
    for (int32_t i = 0; i < 3; ++i)
    {
        out[i] = (float)((double)origin[i] - oldOrigin[i] + in[i]);
        if (outDeltaAngles)
            outDeltaAngles[i] = angles[i] - oldAngles[i];
    }
}

// Between two snapshots, for players. jb_mp_s: 0x102B62E0
static void CG_InterpolateEntityPosition(centity_t *cent)
{
    const float f = cg.frameInterpolation;
    const int32_t fromTime = cg.snap->serverTime;
    const int32_t toTime = cg.nextSnap->serverTime;
    float current[3], next[3];
    cgi.evaluateTrajectory(&cent->currentState.pos, fromTime, current);
    cgi.evaluateTrajectory(&cent->nextState.lerp.pos, toTime, next);
    float velocity[3]{};
    if (toTime > fromTime)
    {
        const float perSecond = (float)(1.0 / (float)((float)(toTime - fromTime) * 0.001000000047497451));
        for (int32_t i = 0; i < 3; ++i)
            velocity[i] = (next[i] - current[i]) * perSecond;
    }
    Vec3Lerp(current, next, f, cent->pose.origin);
    cgi.evaluateTrajectory(&cent->currentState.apos, fromTime, current);
    cgi.evaluateTrajectory(&cent->nextState.lerp.apos, toTime, next);
    for (int32_t i = 0; i < 3; ++i)
        cent->pose.angles[i] = LerpAngle(current[i], next[i], f);
    if (cent->nextState.eType != ET_PLAYER)
        return;

    clientInfo_t *ci = &cg.bgs.clientinfo[cent->nextState.clientNum];
    const playerState_t *ps = &cg.predictedPlayerState;
    ci->lerpMoveDir = LerpAngle((float)cent->currentState.u.player.movementDir,
        (float)cent->nextState.lerp.u.player.movementDir, f);
    if (cent->nextState.number == ps->clientNum)
        Vec3Copy(ps->viewangles, cent->pose.angles);
    Vec3Copy(cent->pose.angles, ci->playerAngles);
    cent->pose.angles[0] = 0.0f;
    cent->pose.angles[2] = 0.0f;
    cgi.updateBobSway(ci, &cent->nextState, cg.time, (ps->pm_flags & PMF_SPRINTING) != 0);
    if (cent->nextState.number == cg.clientNum)
    {
        ci->bobSway.adsFrac = ps->fWeaponPosFrac;
        Vec3Copy(ps->velocity, ci->velocity);
        cgi.setClientBob(ci, ps->bobCycle, ps->bobCycle, 1.0f, Vec2Length(ci->velocity));
        return;
    }
    ci->bobSway.adsFrac = LerpAngle(cent->currentState.u.player.leanf, cent->nextState.lerp.u.player.leanf, f);
    Vec3Copy(velocity, ci->velocity);
    // The bob goes on from its last value: the DLL keeps the last two and mixes them.
    cgi.setClientBob(ci, -1, cent->nextState.surfType, f, Vec2Length(ci->velocity));
}

// jb_mp_s: 0x102B6240
static void CG_CreateRagdoll(int32_t localClientNum, centity_t *cent)
{
    const int32_t entnum = cent->nextState.number;
    const bool settled = !cg.inKillCam && cent->nextState.lerp.eFlags & 0x80000;
    const bool ownInKillcam = entnum == cg.clientNum && cg.inKillCam;
    Ragdoll *ragdoll = cgi.createRagdoll(localClientNum, entnum, settled, ownInKillcam, cent->currentState.pos.trDelta);
    cent->pose.hasPhysJoints = true;
    cent->pose.isRagdoll = false;
    (ownInKillcam ? cent->pose.killcamRagdoll : cent->pose.ragdoll) = ragdoll;
}

// The body of a corpse follows its ragdoll. jb_mp_s: 0x102B7C60
static void CG_CalcRagdollPose(int32_t localClientNum, centity_t *cent)
{
    if (!cent->pose.ragdoll && !cent->pose.killcamRagdoll)
        CG_CreateRagdoll(localClientNum, cent);
    const Ragdoll *ragdoll = cent->pose.killcamRagdoll ? cent->pose.killcamRagdoll : cent->pose.ragdoll;
    if (ragdoll)
        cgi.getRagdollOrigin(ragdoll, cent->pose.origin); // nothing while it is not running yet
}

// jb_mp_s: the end of 0x102B83F0, 0x102B7FA0 and 0x102B7D80
static void CG_CalcPhysicsPose(int32_t localClientNum, centity_t *cent)
{
    DObj_s *obj = CG_GetClientDObj(cent->nextState.number);
    if (!obj)
        return;
    if (!cent->pose.physObjId)
    {
        const XModel *model = obj->models[0];
        const float *base = cent->currentState.pos.trBase;
        cent->pose.physObjId = -1;
        if (!model->physPreset)
        {
            CG_PrintWarning(1, "Failed to create physics object for '%s'.  No physics preset.\n", model->name);
        }
        else
        {
            const intptr_t body = cgi.createPhysicsObject(cent->nextState.number, base,
                cent->currentState.apos.trBase, cent->currentState.apos.trDelta, model->physPreset);
            if (body)
                cent->pose.physObjId = body;
            else
                CG_PrintWarning(1, "Failed to create physics object for '%s'.\n", model->name);
        }
    }
    if (cent->pose.physObjId == -1)
    {
        Vec3Copy(cent->currentState.pos.trBase, cent->pose.origin);
        Vec3Copy(cent->currentState.apos.trBase, cent->pose.angles);
        return;
    }
    float axis[3][3];
    const bool isMoving = cgi.getPhysicsObjectPose(cent->pose.physObjId, cent->pose.origin, axis);
    AxisToAngles(axis, cent->pose.angles);
    if (isMoving)
        return;
    cgi.destroyPhysicsObject(cent->pose.physObjId);
    cent->pose.physObjId = -1;
}

// jb_mp_s: 0x102B83F0
void CG_CalcEntityLerpPositions(int32_t localClientNum, centity_t *cent)
{
    const trType_t trType = cent->currentState.pos.trType;
    if (trType == TR_PHYSICS)
    {
        CG_CalcPhysicsPose(localClientNum, cent);
        return;
    }
    if (trType == TR_INTERPOLATE && cent->nextState.lerp.pos.trType != TR_PHYSICS)
    {
        CG_InterpolateEntityPosition(cent);
        return;
    }
    if (trType == TR_RAGDOLL)
        CG_CalcRagdollPose(localClientNum, cent);
    if (trType == TR_LINEAR_STOP && cent->nextState.number < com_playerSlots)
    {
        CG_InterpolateEntityPosition(cent);
        return;
    }
    cgi.evaluateTrajectory(&cent->currentState.pos, cg.time, cent->pose.origin);
    cgi.evaluateTrajectory(&cent->currentState.apos, cg.time, cent->pose.angles);
    if (cent->nextState.eType == ET_PLAYER || cent->nextState.eType == ET_PLAYER_CORPSE)
    {
        clientInfo_t *ci = CG_GetEntityClientInfo(cent);
        ci->lerpMoveDir = (float)cent->nextState.lerp.u.player.movementDir;
        Vec3Copy(cent->pose.angles, ci->playerAngles);
        cent->pose.angles[0] = 0.0f;
        cent->pose.angles[2] = 0.0f;
        ci->bobSway.adsFrac = cent->nextState.lerp.u.player.leanf;
    }
    if (cent != &cg.predictedPlayerEntity)
    {
        CG_AdjustPositionForMover(localClientNum, cent->pose.origin, cent->nextState.groundEntityNum,
            cg.snap->serverTime, cg.time, cent->pose.origin, nullptr);
    }
}

// The lighting of a script mover stays where it was first, if its flag says so. jb_mp_s: 0x102B5DB0
static void CG_GetLightingOrigin(centity_t *cent, float *origin)
{
    if (cent->nextState.lerp.eFlags & 0x400)
    {
        float *kept = cent->lightingOrigin;
        if (kept[0] == 0.0f && kept[1] == 0.0f && kept[2] == 0.0f)
            Vec3Copy(cent->pose.origin, kept);
        Vec3Copy(kept, origin);
        return;
    }
    Vec3Clear(cent->lightingOrigin);
    Vec3Set(origin, cent->pose.origin[0], cent->pose.origin[1], cent->pose.origin[2] + 4.0f);
}

// ---- by type ----

// The bounds of a brush model in the world, for the culling of the renderer. jb_mp_s: 0x102B72A0
void CG_UpdateBModelWorldBounds(int32_t localClientNum, centity_t *cent, bool force)
{
    float mins[3], maxs[3];
    cgi.getBrushModelBounds(cent->nextState.index, mins, maxs);
    float axis[3][3];
    AnglesToAxis(cent->pose.angles, axis);
    float absmin[3], absmax[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        double low = cent->pose.origin[i];
        double high = low;
        for (int32_t j = 0; j < 3; ++j)
        {
            const double a = (double)axis[j][i] * mins[j];
            const double b = (double)axis[j][i] * maxs[j];
            low += a < b ? a : b;
            high += a < b ? b : a;
        }
        absmin[i] = (float)low;
        absmax[i] = (float)high;
    }
    cgi.setBrushModelBounds(localClientNum, cent->nextState.number, cent->nextState.index, absmin, absmax, force);
}

// jb_mp_s: 0x102B9DE0
static void CG_General(int32_t localClientNum, centity_t *cent)
{
    const entityState_t *s = &cent->nextState;
    if (s->lerp.eFlags & EF_NODRAW)
        return;
    DObj_s *obj = CG_PreProcess_GetDObj(localClientNum, s->number, s->eType, cgs.gameModels[s->index], false);
    if (!obj)
        return;
    float lightingOrigin[3];
    CG_GetLightingOrigin(cent, lightingOrigin);
    cgi.addDObjToScene(obj, &cent->pose, s->number, 0, lightingOrigin, 0.0f);
}

// jb_mp_s: 0x102B9CF0
static void CG_Item(int32_t localClientNum, centity_t *cent)
{
    const entityState_t *s = &cent->nextState;
    if (s->index >= MAX_WEAPONS)
        CG_Error("Bad item index %i on entity", s->index);
    if (s->lerp.eFlags & EF_NODRAW)
        return;
    const WeaponDef *weapDef = cgi.getWeaponDef(s->index);
    if (!weapDef->worldModel)
        CG_Error("No XModel loaded for item index %i (%s)", s->index, weapDef->szDisplayName);
    DObj_s *obj = CG_PreProcess_GetDObj(localClientNum, s->number, s->eType, weapDef->worldModel, false);
    if (!obj)
        return;
    const float lightingOrigin[3] = { cent->pose.origin[0], cent->pose.origin[1], cent->pose.origin[2] + 4.0f };
    cgi.addDObjToScene(obj, &cent->pose, s->number, 0, lightingOrigin, 0.0f);
}

// jb_mp_s: 0x102B9A10
static void CG_Missile(int32_t localClientNum, centity_t *cent)
{
    const entityState_t *s = &cent->nextState;
    const LerpEntityStateMissile &missile = s->lerp.u.missile;
    if (s->lerp.eFlags & EF_NODRAW || missile.launchTime > cg.time)
        return;
    const int32_t weapon = s->weapon < CG_GetWeaponCount() ? s->weapon : 0;
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    if (const snd_alias_list_t *sound = CG_FindSound(weapDef->projectileSound))
        cgi.playSound(s->number, cent->pose.origin, sound);
    DObj_s *obj = CG_PreProcess_GetDObj(localClientNum, s->number, s->eType, weapDef->projectileModel, false);
    if (!obj)
        return;
    if (missile.blinkStart && missile.blinkStart < cg.time)
    {
        if (missile.blinkRate + cent->lastBeepTime + 100 <= cg.time)
        {
            cent->lastBeepTime = cg.time;
            CG_PlayEntitySoundAliasByName(s->number, weapDef->projBeepSound);
            if (weapDef->projBeepEffect)
                CG_PlayBoltedEffectOnModel(weapDef->projBeepEffect, s->number, weapDef->gunXModel, cgi.internString("tag_redlight"));
        }
    }
    else if (weapDef->projActivateEffect && !cent->projActivated)
    {
        cent->projActivated = true;
        CG_PlayBoltedEffectOnModel(
            weapDef->projActivateEffect, s->number, weapDef->gunXModel, cgi.internString("tag_greenlight"));
    }
    if (!cent->bTrailMade && cg.time - missile.launchTime > weapDef->projIgnitionDelay)
    {
        cent->bTrailMade = true;
        const uint32_t effectTag = cgi.internString("tag_weapon");
        if (weapDef->projTrailEffect)
            CG_PlayBoltedEffect(weapDef->projTrailEffect, s->number, effectTag);
        if (weapDef->projIgnitionEffect)
            CG_PlayBoltedEffect(weapDef->projIgnitionEffect, s->number, effectTag);
        if (const snd_alias_list_t *sound = CG_FindSound(weapDef->projIgnitionSound))
            cgi.playSound(s->number, cent->pose.origin, sound);
    }
    const float lightingOrigin[3] = { cent->pose.origin[0], cent->pose.origin[1], cent->pose.origin[2] + 4.0f };
    cgi.addDObjToScene(obj, &cent->pose, s->number, 0, lightingOrigin, 0.0f);
}

// jb_mp_s: 0x102B9910
static void CG_ScriptMover(int32_t localClientNum, centity_t *cent)
{
    const entityState_t *s = &cent->nextState;
    if (s->lerp.eFlags & EF_NODRAW)
        return;
    if (s->solid == SOLID_BMODEL)
    {
        if (cg.predictedPlayerState.pm_type == PM_NORMAL && !(cg.predictedPlayerState.otherFlags & 2)
            && s->lerp.eFlags & 0x800)
        {
            cgi.addAimTarget(localClientNum, cent);
        }
        cgi.addBrushModelToScene(s->number, s->index, cent->pose.origin, cent->pose.angles);
        return;
    }
    DObj_s *obj = CG_PreProcess_GetDObj(localClientNum, s->number, s->eType, cgs.gameModels[s->index], false);
    if (!obj)
        return;
    float lightingOrigin[3];
    CG_GetLightingOrigin(cent, lightingOrigin);
    cgi.addDObjToScene(obj, &cent->pose, s->number, cent->destructible || cent->pose.hasPhysJoints ? 4 : 0,
        lightingOrigin, 0.0f);
}

// Two sounds that are mixed by a script. jb_mp_s: 0x102B8530
static void CG_SoundBlend(centity_t *cent)
{
    const entityState_t *s = &cent->nextState;
    if (!s->eventParms[0] || !s->eventParms[1])
        return;
    cgi.playBlendedSoundByName(s->number, cent->pose.origin, CG_ConfigString(CS_SOUND_ALIASES + s->eventParms[0]),
        CG_ConfigString(CS_SOUND_ALIASES + s->eventParms[1]),
        LerpFloat(cent->currentState.u.soundBlend.lerp, s->lerp.u.soundBlend.lerp, cg.frameInterpolation));
}

// jb_mp_s: 0x102B82A0
static FxEffect *CG_StartFx(centity_t *cent, int32_t startAtTime)
{
    if (!cgv.fx_enable.enabled)
        return nullptr;
    const int32_t index = cent->nextState.un1.eventParm2;
    if (index < 1 || index >= MAX_GAME_EFFECTS || !cgs.fxs[index])
        return nullptr;
    float axis[3][3];
    AnglesToAxis(cent->pose.angles, axis);
    return cgi.spawnOrientedEffect(cgs.fxs[index], startAtTime, cent->pose.origin, axis);
}

// An effect that a script starts and stops. jb_mp_s: 0x102B9840
static void CG_Fx(centity_t *cent)
{
    CEntFx &fx = cent->pose.info.fx;
    const int32_t flags = cent->nextState.eventParm;
    const int32_t startTime = cent->nextState.time2;
    if (flags & 1 && fx.triggerTime != startTime)
    {
        if (fx.effect)
        {
            cgi.retriggerEffect(fx.effect, startTime);
        }
        else
        {
            fx.effect = CG_StartFx(cent, startTime);
            if (!fx.effect)
                return;
        }
        fx.triggerTime = startTime;
    }
    if (flags & 2 && fx.effect)
        cgi.setEffectTint(fx.effect, (uint32_t)cent->nextState.un2.anonymous);
}

// jb_mp_s: 0x102B96F0
static void CG_LoopFx(centity_t *cent)
{
    CEntFx &fx = cent->pose.info.fx;
    const int32_t flags = cent->nextState.eventParm;
    if (flags & 1)
    {
        const LerpEntityStateLoopFx &loop = cent->nextState.lerp.u.loopFx;
        if (loop.cullDist == 0.0f
            || loop.cullDist * loop.cullDist > Vec3DistanceSq(cent->pose.origin, cg.predictedPlayerState.origin))
        {
            if (!fx.effect)
            {
                fx.effect = CG_StartFx(cent, cg.oldTime);
                if (!fx.effect)
                    return;
                fx.triggerTime = loop.period + cg.time;
            }
            // SUQOS: DEVIATION - the DLL would hang on a period of 0
            for (; cg.time >= fx.triggerTime && loop.period > 0; fx.triggerTime += loop.period)
                cgi.retriggerEffect(fx.effect, fx.triggerTime);
        }
    }
    if (flags & 2 && fx.effect)
        cgi.setEffectTint(fx.effect, (uint32_t)cent->nextState.un2.anonymous);
}

// A light of the map that a script changes or moves. jb_mp_s: 0x102B6A10
static void CG_PrimaryLight(centity_t *cent)
{
    const LerpEntityStateAnonymous &from = cent->currentState.u.anonymous;
    const LerpEntityStateAnonymous &to = cent->nextState.lerp.u.anonymous;
    const uint8_t *fromColor = (const uint8_t *)&from.data[0];
    const uint8_t *toColor = (const uint8_t *)&to.data[0];
    const float *fromValue = (const float *)from.data;
    const float *toValue = (const float *)to.data;
    const float f = cg.frameInterpolation;
    CgPrimaryLight light;
    for (int32_t i = 0; i < 3; ++i)
    {
        light.color[i] = LerpFloat((float)(fromColor[i] * 0.003921568859368563 * fromValue[1]),
            (float)(toColor[i] * 0.003921568859368563 * toValue[1]), f);
    }
    light.radius = LerpFloat(fromValue[2], toValue[2], f);
    light.cosHalfFovOuter = LerpFloat(fromValue[3], toValue[3], f);
    light.cosHalfFovInner = LerpFloat(fromValue[4], toValue[4], f);
    light.exponent = fromColor[3] + (int32_t)((double)(toColor[3] - fromColor[3]) * f);
    float angles[3], forward[3];
    cgi.evaluateTrajectory(&cent->nextState.lerp.apos, cg.time, angles);
    AngleVectors(angles, forward, nullptr, nullptr);
    Vec3Scale(forward, -1.0f, light.dir);
    cgi.evaluateTrajectory(&cent->nextState.lerp.pos, cg.time, light.origin);
    cgi.setPrimaryLight(cent->nextState.index, light);
}

// jb_mp_s: 0x102B88C0
void CG_mg42_PreControllers(DObj_s *obj, centity_t *cent)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const bool playerUsing = ps->eFlags & EF_TURRET_ACTIVE && ps->viewlocked_entNum == cent->nextState.number;
    CEntTurretInfo &turret = cent->pose.info.turret;
    turret.playerUsing = playerUsing;
    if (playerUsing)
    {
        turret.viewAngles = cg.refdefViewAngles;
        cent->pose.cullIn = 0;
    }
    else
    {
        const float *from = (const float *)cent->currentState.u.anonymous.data;
        const float *to = (const float *)cent->nextState.lerp.u.anonymous.data;
        turret.viewAngles = nullptr;
        turret.pitch = LerpAngle(from[0], to[0], cg.frameInterpolation);
        turret.yaw = LerpAngle(from[1], to[1], cg.frameInterpolation);
    }
    turret.barrelPitch = LerpAngle(((const float *)cent->currentState.u.anonymous.data)[2],
        ((const float *)cent->nextState.lerp.u.anonymous.data)[2], cg.frameInterpolation);
    DObjGetBoneIndex(obj, cgi.internString("tag_aim"), &turret.tag_pivot);
    DObjGetBoneIndex(obj, cgi.internString("tag_aim_animated"), &turret.tag_aim);
    DObjGetBoneIndex(obj, cgi.internString("tag_flash"), &turret.tag_flash);
    const bool firing = !playerUsing && cent->nextState.lerp.eFlags & EF_FIRING;
    XAnimSetGoalWeightKnobAll(obj, firing ? 2 : 1, 0, 1.0f, 0.1f, 1.0f, 0, 0, false);
}

// jb_mp_s: 0x102B9C30
static void CG_mg42(int32_t localClientNum, centity_t *cent)
{
    const entityState_t *s = &cent->nextState;
    if (s->lerp.eFlags & EF_NODRAW)
        return;
    DObj_s *obj = CG_PreProcess_GetDObj(localClientNum, s->number, s->eType, cgs.gameModels[s->index], false);
    if (!obj)
        return;
    CG_mg42_PreControllers(obj, cent);
    if (CG_PlayerUsingScopedTurret() && !cg.renderingThirdPerson
        && cg.predictedPlayerState.viewlocked_entNum == s->number)
    {
        return;
    }
    const float lightingOrigin[3] = { cent->pose.origin[0], cent->pose.origin[1], cent->pose.origin[2] + 32.0f };
    cgi.addDObjToScene(obj, &cent->pose, s->number, 4, lightingOrigin, 0.0f);
}

// The loop sound of an entity; that of a brush model comes from its middle. jb_mp_s: 0x102B8650
static void CG_EntityEffects(centity_t *cent)
{
    const entityState_t *s = &cent->nextState;
    float origin[3];
    Vec3Copy(cent->pose.origin, origin);
    if (s->solid == SOLID_BMODEL)
    {
        float mins[3], maxs[3];
        cgi.getBrushModelBounds(s->index, mins, maxs);
        for (int32_t i = 0; i < 3; ++i)
            origin[i] = (float)(((double)mins[i] + maxs[i]) * 0.5 + origin[i]);
    }
    cgi.fadeInSoundByName(s->number, origin, s->loopSound.fadeTime,
        CG_ConfigString(CS_SOUND_ALIASES + s->loopSound.soundAlias));
}

// jb_mp_s: 0x102B9E50
void CG_ProcessEntity(int32_t localClientNum, centity_t *cent)
{
    if (cent->nextState.loopSound.soundAlias)
        CG_EntityEffects(cent);
    if (cent->currentState.pos.trType == TR_RAGDOLL)
        CG_CalcEntityLerpPositions(localClientNum, cent);
    switch (cent->nextState.eType)
    {
    case ET_GENERAL:
        CG_General(localClientNum, cent);
        break;
    case ET_PLAYER:
        CG_Player(localClientNum, cent);
        CG_FindWaterAroundPlayer(cent);
        break;
    case ET_PLAYER_SHADOW:
    case ET_INVISIBLE:
    case ET_ZONE_EMITTER:
        break;
    case ET_PLAYER_CORPSE:
        CG_Corpse(localClientNum, cent);
        break;
    case ET_ITEM:
        CG_Item(localClientNum, cent);
        break;
    case ET_MISSILE:
        CG_Missile(localClientNum, cent);
        break;
    case ET_SCRIPTMOVER:
        CG_ScriptMover(localClientNum, cent);
        break;
    case ET_SOUND_BLEND:
        CG_SoundBlend(cent);
        break;
    case ET_FX:
        CG_Fx(cent);
        break;
    case ET_LOOP_FX:
        CG_LoopFx(cent);
        break;
    case ET_PRIMARY_LIGHT:
        CG_PrimaryLight(cent);
        break;
    case ET_MG42:
        CG_mg42(localClientNum, cent);
        break;
    case ET_PLANE:
        CG_CompassUpdateVehicleInfo(cent->nextState.number);
        CG_Unported("CG_DoPlaneFX", 0x1029E270);
        CG_ScriptMover(localClientNum, cent);
        break;
    case ET_HELICOPTER:
    case ET_VEHICLE:
        CG_Unported("CG_Vehicle", 0x1029FC20);
        CG_CompassUpdateVehicleInfo(cent->nextState.number);
        break;
    default:
        CG_Error("Bad entity type: %i\n", cent->nextState.eType);
    }
}

static bool CG_IsInVehicle(const centity_t *cent)
{
    return cent->nextState.eType == ET_PLAYER
        && cg.bgs.clientinfo[cent->nextState.clientNum].attachedVehEntNum != ENTITYNUM_NONE;
}

// jb_mp_s: 0x102B9FC0
static void CG_AddPacketEntity(int32_t localClientNum, int32_t entnum)
{
    centity_t *cent = CG_GetEntity(entnum);
    const int32_t eType = cent->nextState.eType;
    float oldOrigin[3], oldAngles[3];
    Vec3Copy(cent->pose.origin, oldOrigin);
    Vec3Copy(cent->pose.angles, oldAngles);
    CG_CalcEntityLerpPositions(localClientNum, cent);
    const bool moved = std::memcmp(oldOrigin, cent->pose.origin, sizeof(oldOrigin))
        || std::memcmp(oldAngles, cent->pose.angles, sizeof(oldAngles));
    if ((eType == ET_SCRIPTMOVER || eType == ET_PLANE) && cent->nextState.solid == SOLID_BMODEL)
    {
        if (moved)
            CG_UpdateBModelWorldBounds(localClientNum, cent, false);
    }
    else
    {
        CG_UpdateCullOrigin(localClientNum, entnum, cent->pose.origin);
    }
    if (cent->pose.physObjId == -1)
    {
        CG_UnlinkEntity(entnum);
        return;
    }
    CG_LinkEntity(cent, moved);
    if (DObj_s *obj = CG_GetClientDObj(entnum))
        DObjSetHidePartBits(obj, cent->nextState.partBits);
    CG_ProcessEntity(localClientNum, cent);
}

// Players in vehicles come last, they need its place. jb_mp_s: 0x102BA3D0
bool CG_AddPacketEntities(int32_t localClientNum)
{
    cg.rumbleScale = 0.0f;
    const int32_t lockedEntity = cg.predictedPlayerState.viewlocked_entNum;
    bool lockedEntityFound = false;
    int32_t riders[MAX_CLIENTS];
    int32_t riderCount = 0;
    for (int32_t i = 0; i < cg.nextSnap->numEntities; ++i)
    {
        const int32_t entnum = cg.nextSnap->entities[i].number;
        centity_t *cent = CG_GetEntity(entnum);
        if (cent->nextState.eType >= ET_EVENTS)
            continue;
        if (entnum == lockedEntity)
        {
            lockedEntityFound = true;
            CG_CalcEntityLerpPositions(localClientNum, cent);
        }
        else if (CG_IsInVehicle(cent) && riderCount < com_playerSlots)
        {
            riders[riderCount++] = entnum;
        }
        else
        {
            CG_AddPacketEntity(localClientNum, entnum);
        }
    }
    for (int32_t i = 0; i < riderCount; ++i)
        CG_AddPacketEntity(localClientNum, riders[i]);
    return lockedEntityFound;
}

} // namespace qos
