// Saves and loads the effects that play.

#include "fx_system.h"

#include "database/zone/zone_registry.h"

#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace qos
{

template <typename T>
static void FX_Write(const FxArchive &archive, const T &data)
{
    archive.write(archive.context, &data, sizeof(data));
}

template <typename T>
static void FX_Read(const FxArchive &archive, T *data)
{
    archive.read(archive.context, data, sizeof(*data));
}

// The names of all effects with where they are now. jb_mp_s: 0x10256B10, 0x10256AC0
static void FX_SaveEffectDefTable(const FxArchive &archive)
{
    DB_EnumXAssets(
        ASSET_TYPE_FX,
        [](void *asset, void *data) {
            const FxArchive &archive = *(const FxArchive *)data;
            const FxEffectDef *def = (const FxEffectDef *)asset;
            archive.write(archive.context, def->name, strlen(def->name) + 1);
            FX_Write(archive, def);
        },
        (void *)&archive, false);
    FX_Write(archive, '\0');
}

// jb_mp_s: 0x10256960
static std::unordered_map<const FxEffectDef *, const FxEffectDef *> FX_RestoreEffectDefTable(const FxArchive &archive)
{
    std::unordered_map<const FxEffectDef *, const FxEffectDef *> defs;
    for (;;)
    {
        std::string name;
        for (;;)
        {
            char letter;
            FX_Read(archive, &letter);
            if (!letter)
                break;
            name += letter;
        }
        if (name.empty())
            return defs;
        const FxEffectDef *savedDef;
        FX_Read(archive, &savedDef);
        defs[savedDef] = FX_Register(name.c_str());
    }
}

// jb_mp_s: 0x10256BB0. The DLL then goes through all models with physics, without doing anything to them.
void FX_Save(const FxArchive &archive)
{
    const FxSystem *system = FX_GetSystem();
    FX_SaveEffectDefTable(archive);
    FX_Write(archive, *system);
    FX_Write(archive, fx_systemBuffers);
    FX_Write(archive, system);
}

// Physics objects are not kept. jb_mp_s: 0x102568D0
static void FX_RestorePhysicsData(FxSystem *system)
{
    for (long i = system->firstActiveEffect; i != system->firstNewEffect; ++i)
    {
        const FxEffect *effect = FX_EffectFromHandle(system, system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)]);
        if (!effect->def)
            continue;
        for (uint16_t handle = effect->firstElemHandle[FX_ELEM_CLASS_NONSPRITE]; handle != FX_HANDLE_NONE;)
        {
            FxElem *elem = FX_ElemFromHandle(system, handle);
            const FxElemDef *elemDef = FX_GetEffectElemDef(effect, elem->defIndex);
            if (elemDef->elemType == FX_ELEM_TYPE_MODEL && (elemDef->flags & FX_ELEM_USE_MODEL_PHYSICS))
                FX_SetElemPhysObj(elem, nullptr);
            handle = elem->nextElemHandleInEffect;
        }
    }
}

// jb_mp_s: 0x102569C0, 0x10256850 (FX_FixupEffectDefHandles)
bool FX_Restore(const FxArchive &archive)
{
    FxSystem *system = FX_GetSystem();
    const auto defs = FX_RestoreEffectDefTable(archive);
    FX_Read(archive, system);
    if (system->iteratorCount)
        return false;
    system->mainMemSystem = system;
    system->effects = fx_systemBuffers.effects;
    system->elems = fx_systemBuffers.elems;
    system->trails = fx_systemBuffers.trails;
    system->trailElems = fx_systemBuffers.trailElems;
    const FxVisState *savedVisState = system->visState;
    const ptrdiff_t readIndex = system->visStateBufferRead - savedVisState;
    const ptrdiff_t writeIndex = system->visStateBufferWrite - savedVisState;
    system->visState = fx_systemBuffers.visState;
    // SUQOS: DEVIATION - the DLL moves these two by the distance of the system instead of that of its buffers.
    system->visStateBufferRead = &system->visState[readIndex];
    system->visStateBufferWrite = &system->visState[writeIndex];
    system->effectTint = fx_systemBuffers.effectTint;
    FX_Read(archive, &fx_systemBuffers);
    for (long i = system->firstActiveEffect; i != system->firstNewEffect; ++i)
    {
        FxEffect *effect = FX_EffectFromHandle(system, system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)]);
        const auto def = defs.find(effect->def);
        effect->def = def != defs.end() ? def->second : nullptr;
    }
    const FxSystem *savedSystem;
    FX_Read(archive, &savedSystem);
    FX_RestorePhysicsData(system);
    return true;
}

} // namespace qos
