#include "dynentity_connect.h"

#include <DynEntity/dynentity.h>
#include <EffectsCore/fx_system.h>
#include <cgame/cg_connect.h>
#include <cgame/cg_local.h>
#include <cgame/cg_math.h>
#include <client/cl_public.h>
#include <gfx_d3d/scene/r_scene.h>
#include <qcommon/com_base.h>
#include <server/sv_public.h>
#include <sound/snd_public.h>

#include <cstring>

namespace qos
{

// An effect along a normal; without one there is none. In 0x102EA150, 0x102EB980
static void PlayImpact(const FxEffectDef *effect, const snd_alias_list_t *sound, const float *origin, const float *normal)
{
    if (effect && (normal[0] != 0.0f || normal[1] != 0.0f || normal[2] != 0.0f))
    {
        float axis[3][3];
        memcpy(axis[0], normal, sizeof(axis[0]));
        PerpendicularVector(axis[0], axis[1]);
        bg_math::Vec3Cross(axis[0], axis[1], axis[2]);
        FX_PlayOrientedEffect(effect, cg.oldTime, origin, axis);
    }
    if (sound)
        cgi.playSound(ENTITYNUM_WORLD, origin, sound);
}

// For the renderer. The placement stays as it is until the next call.
static bool GetDynEntForRenderer(int32_t type, uint32_t index, GfxSceneHost::DynEnt *out)
{
    static GfxScaledPlacement placement;
    const DynEntityDef *def = DynEnt_GetEntityDef(index, (DynEntityDrawType)type);
    DynEntityClient *client = DynEnt_GetClientEntity(index, (DynEntityDrawType)type);
    if (!def || !client)
        return false;
    memcpy(placement.quat, client->pose.quat, sizeof(placement.quat));
    memcpy(placement.origin, client->pose.origin, sizeof(placement.origin));
    placement.scale = 1.0f;
    *out = { &placement, def->xModel, def->brushModel, DynEnt_GetRadius(def), &client->lightingHandle };
    return type != DYNENT_DRAW_MODEL || def->xModel;
}

// jb_mp_s: 0x10113460
int32_t CG_FindEntityByTargetname(int32_t, uint32_t targetname)
{
    for (int32_t i = 0; i < MAX_GENTITIES; ++i)
    {
        if (cg_entities[i].nextState.targetName == targetname)
            return cg_entities[i].nextState.number;
    }
    return ENTITYNUM_NONE;
}

void DynEnt_ConnectHooks()
{
    g_sceneHost.getDynEnt = GetDynEntForRenderer;
    dynEntHooks.linkToRenderer = [](uint32_t id, DynEntityDrawType drawType, const GfxPlacement *, const float *mins, const float *maxs) {
        R_LinkDynEnt(id, drawType, mins, maxs);
    };
    g_sceneHost.addPieces = DynEntPieces_AddDrawSurfs;
    dynEntHooks.drawModel = [](const XModel *model, const GfxPlacement *pose, uint16_t *lightingHandle) {
        GfxScaledPlacement placement;
        memcpy(placement.quat, pose->quat, sizeof(placement.quat));
        memcpy(placement.origin, pose->origin, sizeof(placement.origin));
        placement.scale = 1.0f;
        R_FilterXModelIntoScene(const_cast<XModel *>(model), &placement, lightingHandle, 0, 1.0f);
    };
    dynEntHooks.unlinkFromRenderer = [](uint32_t id, DynEntityDrawType drawType) { R_UnlinkDynEnt(id, drawType); };
    // jb_mp_s: 0x102EA150
    dynEntHooks.playBulletImpact = [](int32_t, int32_t sourceEntity, int32_t surfaceType, const float *origin, const float *normal, bool isMelee) {
        if (isMelee)
        {
            if (cgSounds.meleeHit)
                cgi.playSound(ENTITYNUM_WORLD, origin, cgSounds.meleeHit);
            return;
        }
        const FxEffectDef *effect = nullptr;
        const snd_alias_list_t *sound = nullptr;
        CG_ImpactEffectForWeapon((uint32_t)cg_entities[sourceEntity].nextState.weapon, surfaceType, 0, &effect, &sound);
        PlayImpact(effect, sound, origin, normal);
    };
    // jb_mp_s: 0x102EB980
    dynEntHooks.playSplash = [](int32_t, const float *origin, const float *normal, const void *soundAlias) {
        PlayImpact(cgMedia.fx ? cgMedia.fx->table[12].nonflesh[SURFACE_TYPE_WATER] : nullptr, (const snd_alias_list_t *)soundAlias, origin, normal);
    };
    dynEntHooks.findEntity = [](const char *targetname) {
        const uint32_t name = cgi.internString(targetname);
        const int32_t entnum = name ? CG_FindEntityByTargetname(0, name) : ENTITYNUM_NONE;
        return entnum == ENTITYNUM_NONE ? -1 : entnum;
    };
    dynEntHooks.entityPhysObj = [](int32_t entnum) { return (PhysObj **)&cg_entities[entnum].pose.physObjId; };
    dynEntHooks.warning = [](const char *text) { base::PrintWarning(0, "%s", text); };
    dynEntHooks.firstActiveClient = [] { return CL_IsInitialized() ? 0 : -1; };
    // jb_mp_s: 0x10294FC0
    dynEntHooks.isLocalPlayer = [](int32_t entnum) {
        return cg.nextSnap && cg.nextSnap->ps.otherFlags & 6 && entnum == cg.nextSnap->ps.clientNum;
    };
    dynEntHooks.clientTime = [] { return cg.time; };
    dynEntHooks.getEntityPose = CG_GetEntityPose;
    dynEntHooks.playEffect = [](const FxEffectDef *effect, const float *origin, const float axis[3][3]) {
        FX_PlayOrientedEffect(effect, cg.oldTime, origin, axis);
    };
    dynEntHooks.traceLine = [](trace_t *trace, const float *start, const float *end, uint32_t contentmask) {
        CG_WorldTrace(trace, start, nullptr, nullptr, end, 0, contentmask);
    };
    dynEntHooks.sendServerCommand = [](const char *text) { SV_GameSendServerCommand(-1, SV_CMD_RELIABLE, text); };
}

} // namespace qos
