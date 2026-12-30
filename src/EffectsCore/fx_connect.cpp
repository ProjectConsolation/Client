#include "fx_connect.h"

#include <EffectsCore/fx_draw.h>
#include <EffectsCore/fx_marks.h>
#include <EffectsCore/fx_system.h>
#include <cgame/cg_connect.h>
#include <cgame/cg_local.h>
#include <gfx_d3d/r_rendercmds.h>
#include <gfx_d3d/scene/r_marks.h>
#include <gfx_d3d/scene/r_scene.h>
#include <physics/phys_main.h>
#include <qcommon/cm_public.h>
#include <qcommon/com_dvarwatch.h>
#include <sound/snd_public.h>
#include <xanim/dobj.h>
#include <xanim/xanim_math.h>

#include <cstring>

namespace qos
{

static void RegisterEffectsDvar(const FxDvarDef &fx)
{
    base::DvarDef def;
    def.name = fx.name;
    def.description = fx.description ? fx.description : "";
    def.flags = fx.flags;
    if (fx.boolValue)
    {
        bool *to = fx.boolValue;
        def.type = base::DvarType::Bool;
        def.reset.enabled = fx.reset != 0.0f;
        base::Dvar_Watch(def, [to](const base::DvarValue &value) { *to = value.enabled; });
        return;
    }
    float *to = fx.floatValue;
    def.type = base::DvarType::Float;
    def.reset.vector[0] = fx.reset;
    def.floatMin = fx.min;
    def.floatMax = fx.max;
    base::Dvar_Watch(def, [to](const base::DvarValue &value) { *to = value.vector[0]; });
}

// The own player's body stands where he is predicted to be. A handle above the entities is the weapon of the view.
// jb_mp_s: 0x102B5C90
static const cpose_t *GetPose(int32_t handle)
{
    if (handle >= MAX_GENTITIES)
        return &cg.viewModelPose;
    if (CG_IsPlayerFollowed() && handle == cg.nextSnap->ps.clientNum)
        return &cg.predictedPlayerEntity.pose;
    return &cg_entities[handle].pose;
}

// jb_mp_s: 0x102621F0
static bool GetBoneOrientation(int32_t handle, int32_t boneIndex, orientation_t *orient)
{
    if (handle < 0 || (handle < ENTITYNUM_WORLD && !cg_entities[handle].nextValid))
        return false;
    if (boneIndex < 0)
    {
        // jb_mp_s: 0x102BC810
        if (handle >= MAX_GENTITIES)
        {
            memcpy(orient->axis, cg.viewModelAxis, sizeof(orient->axis));
            memcpy(orient->origin, cg.viewModelAxis[3], sizeof(orient->origin));
            return true;
        }
        const cpose_t &pose = cg_entities[handle].pose;
        memcpy(orient->origin, pose.origin, sizeof(orient->origin));
        anim_math::AnglesToAxis(pose.angles, orient->axis);
        return true;
    }
    DObj_s *const obj = CG_GetClientDObj(handle);
    return obj && boneIndex < obj->numBones
        && CG_DObjGetWorldBoneMatrix(GetPose(handle), obj, (uint8_t)boneIndex, orient->axis, orient->origin);
}

void FX_ConnectHooks()
{
    FxHooks hooks;
    hooks.registerDvar = RegisterEffectsDvar;
    hooks.print = [](const char *text) { base::Print(0, "%s", text); };
    hooks.getBoneOrientation = GetBoneOrientation;
    hooks.trace = [](FxTraceResults *results, const float *start, const float *end, const float *mins, const float *maxs, int32_t contentMask) {
        trace_t trace;
        CM_BoxTrace(&trace, start, end, mins, maxs, 0, (uint32_t)contentMask);
        results->fraction = trace.fraction;
        memcpy(results->normal, trace.normal, sizeof(results->normal));
        results->allsolid = trace.allsolid;
        results->startsolid = trace.startsolid;
    };
    hooks.getPrimaryLightColor = CG_GetEffectLighting;
    hooks.playSound = [](snd_alias_list_t *sound, const float *origin) {
        // From another thread the DLL queues it for the end of the view (0x103FEE50); here all effects run on this one.
        if (SND_AnyActiveListeners())
            CG_PlaySoundAlias(SND_ENTITY_WORLD, origin, sound);
    };
    hooks.drawDebugLine = [](const float *color, const float *start, const float *end) {
        R_AddDebugLine(start, end, color, true, 1);
    };
    // jb_mp_s: 0x10255440
    hooks.createPhysObj = [](XModel *model, const float *origin, const float *quat, const float *velocity, const float *angularVelocity) -> void * {
        // SUQOS: DEVIATION - the DLL reads from null when the model has no preset.
        if (!model || !model->physPreset || !Phys_IsInitialized())
            return nullptr;
        static uintptr_t lastGeomId; // the DLL has the address of the elem here; it only tells the shapes apart
        gjk_base_t *geom = Phys_CreateModelGeom(model, ++lastGeomId, false);
        PhysObj *obj = Phys_ObjCreate(PHYS_WORLD_FX, origin, quat, geom, model->physPreset, -1);
        if (!obj)
            return nullptr;
        Phys_ObjSetVelocity(obj, velocity);
        obj->rb->set_a_vel(phys_vec3(angularVelocity));
        return obj;
    };
    hooks.destroyPhysObj = [](void *object) { Phys_ObjDestroy((PhysObj *)object); };
    hooks.getPhysObjPlacement = [](void *object, float *origin, float *quat) { Phys_ObjGetPose((PhysObj *)object, origin, quat); };
    FX_SetHooks(hooks);
    FX_RegisterDvars();
}

void FX_ConnectRenderer()
{
    FxRenderer renderer;
    renderer.beginCodeMeshVerts = [] {};
    renderer.endCodeMeshVerts = [] {};
    renderer.reserveCodeMeshVerts = R_ReserveCodeMeshVerts;
    renderer.reserveCodeMeshIndices = R_ReserveCodeMeshIndices;
    renderer.reserveCodeMeshArgs = R_ReserveCodeMeshArgs;
    renderer.addCodeMeshDrawSurf = R_AddCodeMeshDrawSurf;
    renderer.addParticleCloud = R_AddParticleCloudToScene;
    renderer.addModel = [](XModel *model, const FxScaledPlacement *placement, uint16_t *lightingHandle, uint32_t renderFxFlags, float alpha) {
        static_assert(sizeof(FxScaledPlacement) == sizeof(GfxScaledPlacement));
        R_FilterXModelIntoScene(model, (const GfxScaledPlacement *)placement, lightingHandle, renderFxFlags, alpha);
    };
    renderer.addOmniLight = R_AddOmniLightToScene;
    renderer.addSpotLight = R_AddSpotLightToScene;
    renderer.beginMarkMeshVerts = [] {};
    renderer.endMarkMeshVerts = [] {};
    renderer.reserveMarkMeshVerts = R_ReserveMarkMeshVerts;
    renderer.reserveMarkMeshIndices = R_ReserveMarkMeshIndices;
    renderer.addMarkMeshDrawSurf = R_AddMarkMeshDrawSurf;
    FX_SetRenderer(renderer);
    FX_SetMarkFragments(R_MarkFragments);
}

} // namespace qos
