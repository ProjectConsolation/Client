#include "phys_connect.h"

#include <DynEntity/dynentity.h>
#include <cgame/cg_connect.h>
#include <cgame/cg_local.h>
#include <client/cl_public.h>
#include <database/zone/zone_stream.h>
#include <physics/phys_main.h>
#include <physics/ragdoll.h>
#include <EffectsCore/fx_system.h>
#include <cgame/cg_math.h>
#include <qcommon/cm_public.h>
#include <qcommon/com_dvarwatch.h>
#include <sound/snd_public.h>
#include <xanim/dobj.h>

#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace qos
{

static void RegisterPhysicsDvars()
{
    for (int32_t i = 0; i < physDvarInfoCount; ++i)
    {
        const PhysDvarInfo &info = physDvarInfos[i];
        base::DvarDef def;
        def.name = info.name;
        def.flags = info.flags;
        def.description = info.description;
        def.floatMin = info.min;
        def.floatMax = info.max;
        void *to = info.value;
        switch (info.type)
        {
        case PhysDvarInfo::BOOL:
            def.type = base::DvarType::Bool;
            def.reset.enabled = *(bool *)to;
            base::Dvar_Watch(def, [to](const base::DvarValue &value) { *(bool *)to = value.enabled; });
            break;
        case PhysDvarInfo::INT:
            def.type = base::DvarType::Int;
            def.reset.integer = *(int32_t *)to;
            def.intMin = (int32_t)info.min;
            def.intMax = info.max >= (float)INT_MAX ? INT_MAX : (int32_t)info.max;
            base::Dvar_Watch(def, [to](const base::DvarValue &value) { *(int32_t *)to = value.integer; });
            break;
        case PhysDvarInfo::FLOAT:
            def.type = base::DvarType::Float;
            def.reset.vector[0] = *(float *)to;
            base::Dvar_Watch(def, [to](const base::DvarValue &value) { *(float *)to = value.vector[0]; });
            break;
        case PhysDvarInfo::VEC3:
            def.type = base::DvarType::Vec3;
            memcpy(def.reset.vector, to, 3 * sizeof(float));
            base::Dvar_Watch(def, [to](const base::DvarValue &value) { memcpy(to, value.vector, 3 * sizeof(float)); });
            break;
        }
    }
}

static void RunRagdollCommand()
{
    std::vector<const char *> argv;
    for (int32_t i = 0; i < base::Command_ArgCount(); ++i)
        argv.push_back(base::Command_Arg(i));
    for (int32_t i = 0; i < ragdollCommandCount; ++i)
        if (!_stricmp(ragdollCommands[i].name, argv[0]))
            return ragdollCommands[i].function((int32_t)argv.size(), argv.data());
}

// The brush models of the last snapshot that the box touches. The DLL has a tree of the solid entities.
// jb_mp_s: 0x10424620
static void FindEntitiesInBox(const float *mins, const float *maxs, void (*found)(int32_t entnum, void *context), void *context)
{
    if (!cg.nextSnap)
        return;
    for (int32_t i = 0; i < cg.nextSnap->numEntities; ++i)
    {
        const int32_t entnum = cg.nextSnap->entities[i].number;
        const centity_t &cent = cg_entities[entnum];
        const entityState_t &s = cent.nextState;
        if (s.solid != SOLID_BMODEL || !s.index || s.eType == ET_TRIGGER)
            continue;
        float modelMins[3], modelMaxs[3];
        CM_ModelBounds((uint32_t)s.index, modelMins, modelMaxs);
        float radiusSq = 0.0f;
        for (int32_t k = 0; k < 3; ++k)
        {
            const float side = std::fmax(std::fabs(modelMins[k]), std::fabs(modelMaxs[k]));
            radiusSq += side * side;
        }
        const float radius = std::sqrt(radiusSq);
        bool touches = true;
        for (int32_t k = 0; k < 3; ++k)
            touches &= cent.pose.origin[k] - radius <= maxs[k] && cent.pose.origin[k] + radius >= mins[k];
        if (touches)
            found(entnum, context);
    }
}

// jb_mp_s: 0x1044D1B0, 0x101BCE20
static bool GetPhysicsEntity(int32_t entnum, PhysEntity *entity)
{
    const centity_t &cent = cg_entities[entnum];
    const entityState_t &s = cent.nextState;
    const trajectory_t &pos = cent.currentState.pos;
    if (!cent.nextValid || pos.trType == TR_PHYSICS || s.lerp.pos.trType == TR_PHYSICS)
        return false;
    entity->id = &cent;
    memcpy(entity->origin, cent.pose.origin, sizeof(entity->origin));
    memcpy(entity->angles, cent.pose.angles, sizeof(entity->angles));
    entity->moves = pos.trType != TR_STATIONARY;
    entity->pushesOnly = (int32_t)pos.trType == 11;
    memcpy(entity->velocity, pos.trDelta, sizeof(entity->velocity));
    entity->brushModel = (uint32_t)s.index;
    entity->models = nullptr;
    entity->modelCount = 0;
    if (s.solid != SOLID_BMODEL || s.eType == ET_VEHICLE)
    {
        const DObj_s *obj = CG_GetClientDObj(entnum);
        if (!obj)
            return false;
        entity->models = obj->models;
        entity->modelCount = obj->numModels;
    }
    return true;
}

void Phys_ConnectHooks()
{
    RegisterPhysicsDvars();
    for (int32_t i = 0; i < ragdollCommandCount; ++i)
        base::Command_Add(ragdollCommands[i].name, RunRagdollCommand);
    base::Command_AddText("exec ragdoll.cfg\n");

    ragdollHooks.print = [](const char *text) { base::Print(0, "%s", text); };
    ragdollHooks.getString = [](const char *name) { return Zone_InternString(name); };
    ragdollHooks.isPaused = [] { return base::Dvar_Number("cl_paused") != 0; };
    ragdollHooks.getDObj = [](int32_t, int32_t entnum) { return CG_GetClientDObj(entnum); };
    ragdollHooks.getPose = [](int32_t, int32_t entnum, float *origin, float *angles) { return CG_GetEntityPose(entnum, origin, angles); };
    ragdollHooks.calcBone = [](int32_t, int32_t entnum, DObj_s *obj, uint8_t boneIndex) {
        CG_DObjCalcBone(&cg_entities[entnum].pose, obj, boneIndex);
    };
    ragdollHooks.getSkelOffset = [](float *offset) { memcpy(offset, cg.refdef.viewOffset, sizeof(cg.refdef.viewOffset)); };

    physHooks.warning = [](const char *text) { base::PrintWarning(0, "%s", text); };
    physHooks.addDynEnts = DynEntCl_AddToEnvironment;
    physHooks.prologUpdate = Ragdoll_PrologUpdate;
    physHooks.epilogUpdate = Ragdoll_Update;
    physHooks.getViewOrigin = [](int32_t, float *origin) {
        if (CL_GetConnectionState() != CA_ACTIVE)
            return false;
        memcpy(origin, cg.refdef.vieworg, sizeof(cg.refdef.vieworg));
        return true;
    };
    physHooks.areaEntities = FindEntitiesInBox;
    physHooks.getEntity = GetPhysicsEntity;
    // jb_mp_s: 0x101C1060
    physHooks.playImpactEffect = [](int32_t surfaceType, const float *origin, const float *normal) {
        const FxEffectDef *effect = cgMedia.fx ? cgMedia.fx->table[12].nonflesh[surfaceType] : nullptr;
        if (!effect)
            return false;
        float axis[3][3];
        memcpy(axis[0], normal, sizeof(axis[0]));
        PerpendicularVector(axis[0], axis[1]);
        bg_math::Vec3Cross(axis[0], axis[1], axis[2]);
        FX_PlayOrientedEffect(effect, cg.oldTime, origin, axis);
        return true;
    };
    physHooks.findSoundAlias = [](const char *name) -> const void * { return Com_FindSoundAlias(name); };
}

} // namespace qos
