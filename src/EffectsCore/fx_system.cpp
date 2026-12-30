// The effects system: pools, references, spawning, stopping and killing.
// Every function follows jb_mp_s.dll 1.1; the names are those of the Wii version.

#include "fx_system.h"

#include "fx_marks.h"
#include "fx_math.h"

#include "database/zone/zone_registry.h"
#include "universal/snap_float.h"

#include <intrin.h>

#include <algorithm>
#include <cmath>
#include <cassert>
#include <cstdlib>
#include <mutex>
#include <unordered_set>
#include <vector>

namespace qos
{

FxSystem fx_system;
FxSystemBuffers fx_systemBuffers;
FxHooks fx_hooks;

static std::recursive_mutex fx_allocLock; // 0x114DAE98
static std::recursive_mutex fx_visLock;   // 0x114DACE8
static std::recursive_mutex fx_physLock;  // 0x114DAD60

void FX_SetHooks(const FxHooks &hooks)
{
    fx_hooks = hooks;
}

// ---- pools ----

template <typename T, int32_t LIMIT>
static void FX_InitPool(FxPool<T> (&pool)[LIMIT], int32_t *firstFree, volatile long *activeCount)
{
    *firstFree = 0;
    *activeCount = 0;
    for (int32_t i = 0; i < LIMIT; ++i)
        pool[i].nextFree = i + 1 < LIMIT ? i + 1 : -1;
}

// jb_mp_s: 0x10253770 (FxTrail), 0x102537D0 (FxTrailElem), 0x10253830 (FxElem)
template <typename T>
static T *FX_AllocPool(FxPool<T> *pool, int32_t *firstFree, volatile long *activeCount)
{
    const std::lock_guard lock(fx_allocLock);
    if (*firstFree == -1)
        return nullptr;
    FxPool<T> *slot = &pool[*firstFree];
    *firstFree = slot->nextFree;
    _InterlockedIncrement(activeCount);
    return &slot->item;
}

// jb_mp_s: 0x10253720 (FxTrail), 0x10253680 (FxTrailElem), 0x102536D0 (FxElem)
template <typename T>
static void FX_FreePool(FxPool<T> *pool, T *item, int32_t *firstFree, volatile long *activeCount)
{
    memset(item, 0, sizeof(T));
    const std::lock_guard lock(fx_allocLock);
    FxPool<T> *slot = (FxPool<T> *)item;
    slot->nextFree = *firstFree;
    *firstFree = (int32_t)(slot - pool);
    _InterlockedDecrement(activeCount);
}

void *FX_GetElemPhysObj(const FxElem *elem)
{
    void *physObj;
    memcpy(&physObj, elem->origin, sizeof(physObj));
    return physObj;
}

void FX_SetElemPhysObj(FxElem *elem, void *physObj)
{
    static_assert(sizeof(physObj) <= sizeof(elem->origin));
    memcpy(elem->origin, &physObj, sizeof(physObj));
}

// ---- start and end ----

// jb_mp_s: 0x10253610
static void FX_LinkSystemBuffers(FxSystem *system, FxSystemBuffers *buffers)
{
    system->effects = buffers->effects;
    system->elems = buffers->elems;
    system->trails = buffers->trails;
    system->trailElems = buffers->trailElems;
    system->visState = buffers->visState;
    system->effectTint = buffers->effectTint;
}

// jb_mp_s: 0x10253A30
void FX_ResetSystem(FxSystem *system)
{
    for (int32_t i = 0; i < FX_EFFECT_LIMIT; ++i)
        system->allEffectHandles[i] = (uint16_t)i;
    system->firstActiveEffect = 0;
    system->firstNewEffect = 0;
    system->firstFreeEffect = 0;
    system->iteratorCount = 0;
    FxSystemBuffers *buffers = &fx_systemBuffers;
    FX_InitPool(buffers->elems, &system->firstFreeElem, &system->activeElemCount);
    FX_InitPool(buffers->trailElems, &system->firstFreeTrailElem, &system->activeTrailElemCount);
    FX_InitPool(buffers->trails, &system->firstFreeTrail, &system->activeTrailCount);
    system->gfxCloudCount = 0;
    system->visState[0].blockerCount = 0;
    system->visStateBufferRead = &system->visState[0];
    system->visStateBufferWrite = &system->visState[1];
}

// jb_mp_s: 0x10256170
void FX_InitSystem()
{
    FxSystem *system = FX_GetSystem();
    memset((void *)system, 0, sizeof(*system));
    memset((void *)&fx_systemBuffers, 0, sizeof(fx_systemBuffers));
    system->mainMemSystem = system;
    FX_LinkSystemBuffers(system, &fx_systemBuffers);
    FX_RegisterDvars();
    FX_ResetSystem(system);
    system->msecNow = 0;
    system->cameraPrev.isValid = 1;
    system->cameraPrev.frustumPlaneCount = 0;
    system->frameCount = 1;
    FX_InitMarksSystem(&fx_marksSystem);
    system->isInitialized = true;
}

// jb_mp_s: 0x10254850
void FX_ShutdownSystem()
{
    memset((void *)&fx_system, 0, sizeof(fx_system));
    memset((void *)&fx_systemBuffers, 0, sizeof(fx_systemBuffers));
    FX_InitMarksSystem(&fx_marksSystem);
}

// ---- effect definitions ----

// Where effects live in the asset pools. A reference that holds one of these is no name any more.
static std::unordered_set<const void *> &FX_KnownEffectDefs()
{
    static std::unordered_set<const void *> known;
    return known;
}

static int32_t FX_CollectEffectDefs(std::vector<void *> *assets)
{
    assets->resize(DB_GetXAssetHandler(ASSET_TYPE_FX).poolSize);
    const int32_t count = DB_GetAllXAssetOfType(ASSET_TYPE_FX, assets->data(), (int32_t)assets->size());
    assets->resize((size_t)count);
    FX_KnownEffectDefs().insert(assets->begin(), assets->end());
    return count;
}

static void FX_ResolveEffectDefRef(FxEffectDefRef *ref)
{
    if (!ref->name || FX_KnownEffectDefs().contains(ref->handle))
        return;
    FxEffectDef *def = DB_FindXAsset<FxEffectDef>(ASSET_TYPE_FX, ref->name);
    ref->handle = def;
    if (!def)
        return;
    FX_KnownEffectDefs().insert(def);
    FX_ResolveEffectDef(def);
}

// jb_mp_s: 0x103D17B0, which the DLL's loader calls for each reference.
// SUQOS: DEVIATION - our loader keeps the names, so that it does not have to wait for other zones.
void FX_ResolveEffectDef(FxEffectDef *def)
{
    const int32_t count = def->elemDefCountLooping + def->elemDefCountOneShot + def->elemDefCountEmission;
    for (int32_t i = 0; i < count; ++i)
    {
        FxElemDef *elemDef = &def->elemDefs[i];
        FX_ResolveEffectDefRef(&elemDef->effectOnImpact);
        FX_ResolveEffectDefRef(&elemDef->effectOnDeath);
        FX_ResolveEffectDefRef(&elemDef->effectEmitted);
        if (elemDef->elemType != FX_ELEM_TYPE_RUNNER)
            continue;
        if (elemDef->visualCount > 1)
        {
            for (int32_t visual = 0; visual < elemDef->visualCount; ++visual)
                FX_ResolveEffectDefRef(&elemDef->visuals.array[visual].effectDef);
        }
        else
        {
            FX_ResolveEffectDefRef(&elemDef->visuals.instance.effectDef);
        }
    }
}

int32_t FX_ResolveAllEffectDefs()
{
    std::vector<void *> assets;
    const int32_t count = FX_CollectEffectDefs(&assets);
    for (void *asset : assets)
        FX_ResolveEffectDef((FxEffectDef *)asset);
    return count;
}

// jb_mp_s: 0x10253490
const FxEffectDef *FX_Register(const char *name)
{
    FxEffectDef *def = DB_FindXAsset<FxEffectDef>(ASSET_TYPE_FX, name);
    std::vector<void *> assets;
    FX_CollectEffectDefs(&assets);
    if (def)
        FX_ResolveEffectDef(def);
    return def;
}

// jb_mp_s: 0x102541D0
bool FX_EffectAffectsGameplay(const FxEffectDef *def)
{
    const int32_t count = def->elemDefCountLooping + def->elemDefCountOneShot + def->elemDefCountEmission;
    for (int32_t i = 0; i < count; ++i)
    {
        const FxElemDef &elemDef = def->elemDefs[i];
        if (elemDef.flags & FX_ELEM_BLOCK_SIGHT)
            return true;
        if (elemDef.effectOnDeath.handle && FX_EffectAffectsGameplay(elemDef.effectOnDeath.handle))
            return true;
        if (elemDef.effectOnImpact.handle && FX_EffectAffectsGameplay(elemDef.effectOnImpact.handle))
            return true;
        if (elemDef.effectEmitted.handle && FX_EffectAffectsGameplay(elemDef.effectEmitted.handle))
            return true;
        if (elemDef.elemType != FX_ELEM_TYPE_RUNNER)
            continue;
        for (int32_t visual = 0; visual < elemDef.visualCount; ++visual)
        {
            const FxElemVisuals &visuals =
                elemDef.visualCount == 1 ? elemDef.visuals.instance : elemDef.visuals.array[visual];
            if (FX_EffectAffectsGameplay(visuals.effectDef.handle))
                return true;
        }
    }
    return false;
}

// jb_mp_s: 0x102535A0
bool FX_NeedsBoltUpdate(const FxEffectDef *def)
{
    const int32_t count = def->elemDefCountLooping + def->elemDefCountOneShot;
    for (int32_t i = 0; i < count; ++i)
    {
        const FxElemDef &elemDef = def->elemDefs[i];
        if (elemDef.elemType == FX_ELEM_TYPE_TRAIL || (elemDef.flags & FX_ELEM_RUN_MASK) == FX_ELEM_RUN_RELATIVE_TO_EFFECT)
            return true;
    }
    return false;
}

// ---- references and iteration ----

// jb_mp_s: 0x10113780
void FX_LockEffect(FxEffect *effect)
{
    for (;;)
    {
        const long status = effect->status;
        if (status & FX_STATUS_IS_LOCKED)
        {
            _mm_pause();
            continue;
        }
        if (_InterlockedCompareExchange(&effect->status, status | FX_STATUS_IS_LOCKED, status) == status)
            return;
    }
}

void FX_UnlockEffect(FxEffect *effect)
{
    // SUQOS: DEVIATION - the DLL uses a plain "and" here, which can lose a reference that another thread takes.
    _InterlockedAnd(&effect->status, ~(long)FX_STATUS_IS_LOCKED);
}

void FX_AddRefToEffect(FxEffect *effect)
{
    _InterlockedIncrement(&effect->status);
}

// jb_mp_s: 0x10254780
static void FX_EffectNoLongerReferenced(FxSystem *system, FxEffect *effect)
{
    if (!(effect->status & FX_STATUS_SELF_OWNED))
    {
        FxEffect *owner = FX_EffectFromHandle(system, effect->owner);
        _InterlockedExchangeAdd(&owner->status, -(long)FX_STATUS_OWNED_EFFECTS_ONE);
        FX_DelRefToEffect(system, owner);
    }
    system->needsGarbageCollection = true;
}

void FX_DelRefToEffect(FxSystem *system, FxEffect *effect)
{
    if ((effect->status & FX_STATUS_REF_COUNT_MASK) == 1)
        FX_EffectNoLongerReferenced(system, effect);
    _InterlockedDecrement(&effect->status);
}

// jb_mp_s: 0x10253560
bool FX_IsEffectReferenced(const FxEffect *effect)
{
    return effect && (effect->status & FX_STATUS_REF_COUNT_MASK) != 0;
}

// Only the reference of the one who asks is left. jb_mp_s: 0x10253580
bool FX_IsEffectDone(const FxEffect *effect)
{
    return (effect->status & FX_STATUS_REF_COUNT_MASK) == 1;
}

// jb_mp_s: 0x101137D0
void FX_BeginIteratingOverEffects_Cooperative(FxSystem *system)
{
    for (;;)
    {
        const long count = system->iteratorCount < 0 ? 0 : system->iteratorCount;
        if (_InterlockedCompareExchange(&system->iteratorCount, count + 1, count) == count)
            return;
        _mm_pause();
    }
}

void FX_EndIteratingOverEffects_Cooperative(FxSystem *system)
{
    if (!_InterlockedDecrement(&system->iteratorCount) && system->needsGarbageCollection)
        FX_RunGarbageCollection(system);
}

// jb_mp_s: 0x102539B0
static void FX_FreeTrails(FxSystem *system, FxEffect *effect)
{
    while (effect->firstTrailHandle != FX_HANDLE_NONE)
    {
        FxTrail *trail = FX_TrailFromHandle(system, effect->firstTrailHandle);
        effect->firstTrailHandle = trail->nextTrailHandle;
        FX_FreePool(system->trails, trail, &system->firstFreeTrail, &system->activeTrailCount);
        // SUQOS: DEVIATION - the DLL counts a freed trail twice. Nothing reads the count.
    }
}

// Takes the effects without references out of the ring. jb_mp_s: 0x10254360
void FX_RunGarbageCollection(FxSystem *system)
{
    if (!system->needsGarbageCollection || _InterlockedCompareExchange(&system->iteratorCount, -1, 0))
        return;
    system->needsGarbageCollection = false;

    uint16_t freedHandles[FX_EFFECT_LIMIT];
    int32_t freedCount = 0;
    long active = system->firstNewEffect;
    while (active != system->firstActiveEffect)
    {
        --active;
        const uint16_t handle = system->allEffectHandles[active & (FX_EFFECT_LIMIT - 1)];
        FxEffect *effect = FX_EffectFromHandle(system, handle);
        if (effect->status & FX_STATUS_REF_COUNT_MASK)
        {
            system->allEffectHandles[(active + freedCount) & (FX_EFFECT_LIMIT - 1)] = handle;
        }
        else
        {
            FX_FreeTrails(system, effect);
            freedHandles[freedCount++] = handle;
        }
    }
    while (freedCount)
        system->allEffectHandles[active++ & (FX_EFFECT_LIMIT - 1)] = freedHandles[--freedCount];
    system->firstActiveEffect = active;
    system->iteratorCount = 0;
}

// ---- culling ----

// jb_mp_s: 0x10254EE0
static bool FX_CullElemForSpawn(const FxCamera *camera, const FxElemDef *elemDef, const float *origin)
{
    if (elemDef->spawnRange.amplitude != 0.0f)
    {
        const float dist = sqrtf(Vec3DistanceSq(origin, camera->origin)) - elemDef->spawnRange.base;
        if (dist < 0.0f || dist > elemDef->spawnRange.amplitude)
            return true;
    }
    return (elemDef->flags & FX_ELEM_SPAWN_FRUSTUM_CULL) &&
           FX_CullSphere(camera, camera->frustumPlaneCount, origin, elemDef->spawnFrustumCullRadius);
}

// True when no elem would be spawned. jb_mp_s: 0x102551B0
// The DLL also tests a flag at 0x11A76561 here that nothing sets.
static bool FX_CullEffectForSpawn(const FxCamera *camera, const FxEffectDef *def, const float *origin)
{
    if (!fx_dvars.cull)
        return false;
    const int32_t count = def->elemDefCountLooping + def->elemDefCountOneShot;
    for (int32_t i = 0; i < count; ++i)
    {
        if (!FX_CullElemForSpawn(camera, &def->elemDefs[i], origin))
            return false;
    }
    return true;
}

// The parts of a trail that are far away are left out: the more often a part is a multiple of 2,
// the farther it is still made. jb_mp_s: 0x10254460
static bool FX_CullTrailElem(const FxCamera *camera, const FxElemDef *elemDef, const float *origin, uint8_t sequence)
{
    const float spawnRange = elemDef->spawnRange.base + elemDef->spawnRange.amplitude;
    if (spawnRange == 0.0f || !sequence)
        return false;
    float scale = 1.0f;
    for (; !(sequence & 1); sequence >>= 1)
        scale += 1.0f;
    const float range = scale * spawnRange;
    return Vec3DistanceSq(camera->origin, origin) > range * range;
}

// ---- spawning effects ----

// jb_mp_s: 0x10254730
static void FX_SetEffectRandomSeed(FxEffect *effect, const FxEffectDef *def)
{
    // An effect that hides players must be the same for everybody, so its seed comes from its time.
    if (FX_EffectAffectsGameplay(def))
        effect->randomSeed =
            (uint16_t)((FX_RANDOM_SEED_COUNT * ((214013u * (uint32_t)effect->msecBegin + 2531011u) >> 17)) >> 15);
    else
        effect->randomSeed = (uint16_t)((int32_t)FX_RANDOM_SEED_COUNT * rand() / 0x8000);
}

// jb_mp_s: 0x10254110
static void FX_SpawnEffect_AllocTrails(FxSystem *system, FxEffect *effect)
{
    const FxEffectDef *def = effect->def;
    const int32_t count = def->elemDefCountLooping + def->elemDefCountOneShot + def->elemDefCountEmission;
    for (int32_t i = 0; i < count; ++i)
    {
        if (def->elemDefs[i].elemType != FX_ELEM_TYPE_TRAIL)
            continue;
        FxTrail *trail = FX_AllocPool(system->trails, &system->firstFreeTrail, &system->activeTrailCount);
        if (!trail)
            return;
        trail->nextTrailHandle = effect->firstTrailHandle;
        trail->firstElemHandle = FX_HANDLE_NONE;
        trail->lastElemHandle = FX_HANDLE_NONE;
        trail->defIndex = (int8_t)i;
        trail->sequence = 0;
        effect->firstTrailHandle = (uint16_t)((FxPool<FxTrail> *)trail - system->trails);
    }
}

static uint8_t FX_ColorToByte(float value)
{
    return (uint8_t)std::clamp(SnapFloatToInt(value * 255.0f), 0, 255);
}

// jb_mp_s: 0x102558B0
FxEffect *FX_SpawnEffect(FxSystem *system, const FxEffectDef *def, int32_t msecBegin, const float *origin,
    const float (*axis)[3], uint16_t dobjHandle, int16_t boneIndex, uint16_t owner)
{
    assert(def && system->isInitialized);
    if (FX_CullEffectForSpawn(&system->cameraPrev, def, origin))
        return nullptr;

    const long index = _InterlockedExchangeAdd(&system->firstFreeEffect, 1);
    if (index - system->firstActiveEffect >= FX_EFFECT_LIMIT)
    {
        // No room. Give the place back, unless another thread made room meanwhile.
        bool hasRoom = false;
        while (_InterlockedCompareExchange(&system->firstFreeEffect, index, index + 1) != index + 1)
        {
            if (index - system->firstActiveEffect < FX_EFFECT_LIMIT)
            {
                hasRoom = true;
                break;
            }
        }
        if (!hasRoom)
            return nullptr;
    }

    const uint16_t handle = system->allEffectHandles[index & (FX_EFFECT_LIMIT - 1)];
    FxEffect *effect = FX_EffectFromHandle(system, handle);
    effect->def = def;
    // Locked, with a reference for the caller and one more while loops are still to come.
    effect->status = def->msecLoopingLife ? (long)(FX_STATUS_IS_LOCKED | FX_STATUS_HAS_PENDING_LOOP_ELEMS | 2)
                                          : (long)(FX_STATUS_IS_LOCKED | 1);
    for (uint16_t &firstElemHandle : effect->firstElemHandle)
        firstElemHandle = FX_HANDLE_NONE;
    effect->firstSortedElemHandle = FX_HANDLE_NONE;
    effect->msecBegin = msecBegin;
    effect->msecLastUpdate = msecBegin;
    effect->distanceTraveled = 0.0f;
    FxEffectTint *tint = &system->effectTint[handle];
    memset(tint->color, 0xFF, sizeof(tint->color));
    FX_SetEffectRandomSeed(effect, def);
    if (def->flags & FX_EFFECT_DEF_LIT_AT_SPAWN)
    {
        float light[3] = { 1.0f, 1.0f, 1.0f };
        if (fx_hooks.getPrimaryLightColor)
            fx_hooks.getPrimaryLightColor(origin, light);
        tint->spawnLighting[0] = FX_ColorToByte(light[2]);
        tint->spawnLighting[1] = FX_ColorToByte(light[1]);
        tint->spawnLighting[2] = FX_ColorToByte(light[0]);
        tint->spawnLighting[3] = 0xFF;
    }

    if (owner == FX_HANDLE_NONE)
    {
        effect->owner = handle;
        effect->status |= FX_STATUS_SELF_OWNED;
    }
    else
    {
        effect->owner = owner;
        FxEffect *ownerEffect = FX_EffectFromHandle(system, owner);
        _InterlockedIncrement(&ownerEffect->status);
        _InterlockedExchangeAdd(&ownerEffect->status, (long)FX_STATUS_OWNED_EFFECTS_ONE);
    }
    effect->dobjHandle = dobjHandle;
    effect->boneIndex = boneIndex;
    Vec3Copy(origin, effect->frameAtSpawn.origin);
    AxisToQuat(axis, effect->frameAtSpawn.quat);
    effect->framePrev = effect->frameAtSpawn;
    effect->frameNow = effect->frameAtSpawn;
    effect->firstTrailHandle = FX_HANDLE_NONE;

    // Effects become visible to the iterators in the order of their places in the ring.
    while (_InterlockedCompareExchange(&system->firstNewEffect, index + 1, index) != index)
        _mm_pause();
    FX_SpawnEffect_AllocTrails(system, effect);
    FX_StartNewEffect(system, effect);
    FX_UnlockEffect(effect);
    return effect;
}

// jb_mp_s: 0x10255FD0
FxEffect *FX_SpawnOrientedEffect(const FxEffectDef *def, int32_t msecBegin, const float *origin, const float (*axis)[3])
{
    if (!fx_dvars.enable)
        return nullptr;
    return FX_SpawnEffect(
        FX_GetSystem(), def, msecBegin, origin, axis, FX_HANDLE_NONE, (int16_t)-1, FX_HANDLE_NONE);
}

// jb_mp_s: 0x10256010
void FX_PlayOrientedEffect(const FxEffectDef *def, int32_t msecBegin, const float *origin, const float (*axis)[3])
{
    if (FxEffect *effect = FX_SpawnOrientedEffect(def, msecBegin, origin, axis))
        FX_DelRefToEffect(FX_GetSystem(), effect);
}

// jb_mp_s: 0x102621F0
bool FX_GetBoneOrientation(int32_t dobjHandle, int32_t boneIndex, orientation_t *orient)
{
    if (!fx_hooks.getBoneOrientation || !fx_hooks.getBoneOrientation(dobjHandle, boneIndex, orient))
        return false;
    if (boneIndex >= 0 && fx_dvars.debugBolt != 0.0f && fx_hooks.drawDebugLine)
    {
        for (int32_t i = 0; i < 3; ++i)
        {
            const float color[4] = { i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f, 1.0f };
            float end[3];
            Vec3Mad(orient->origin, fx_dvars.debugBolt, orient->axis[i], end);
            fx_hooks.drawDebugLine(color, orient->origin, end);
        }
    }
    return true;
}

// jb_mp_s: 0x10256240
FxEffect *FX_SpawnBoltedEffect(const FxEffectDef *def, int32_t msecBegin, int32_t dobjHandle, int32_t boneIndex)
{
    orientation_t orient;
    if (!fx_dvars.enable || !FX_GetBoneOrientation(dobjHandle, boneIndex, &orient))
        return nullptr;
    // An effect that does not follow its bone is only started there.
    if (!FX_NeedsBoltUpdate(def))
    {
        dobjHandle = -1;
        boneIndex = -1;
    }
    return FX_SpawnEffect(FX_GetSystem(), def, msecBegin, orient.origin, orient.axis, (uint16_t)dobjHandle,
        (int16_t)boneIndex, FX_HANDLE_NONE);
}

// jb_mp_s: 0x102562C0
void FX_PlayBoltedEffect(const FxEffectDef *def, int32_t msecBegin, int32_t dobjHandle, int32_t boneIndex)
{
    if (FxEffect *effect = FX_SpawnBoltedEffect(def, msecBegin, dobjHandle, boneIndex))
        FX_DelRefToEffect(FX_GetSystem(), effect);
}

// Starts a playing effect again. What it has already made lives on. jb_mp_s: 0x10256570
void FX_RetriggerEffect(FxEffect *effect, int32_t msecBegin)
{
    FxSystem *system = FX_GetSystem();
    FX_LockEffect(effect);
    FX_AddRefToEffect(effect);
    if (effect->status & FX_STATUS_HAS_PENDING_LOOP_ELEMS)
    {
        FX_SpawnAllFutureLooping(system, effect, effect->def->elemDefCountLooping, &effect->framePrev,
            &effect->frameNow, effect->msecBegin, effect->msecLastUpdate);
        FX_StopEffect(system, effect);
    }

    // What is there now, to tell it from what the new start adds.
    uint16_t oldElemHandles[FX_ELEM_CLASS_COUNT];
    std::copy(std::begin(effect->firstElemHandle), std::end(effect->firstElemHandle), oldElemHandles);
    uint16_t oldTrailElemHandles[FX_TRAIL_LIMIT];
    int32_t trailCount = 0;
    for (uint16_t handle = effect->firstTrailHandle; handle != FX_HANDLE_NONE;)
    {
        const FxTrail *trail = FX_TrailFromHandle(system, handle);
        oldTrailElemHandles[trailCount++] = trail->lastElemHandle;
        handle = trail->nextTrailHandle;
    }

    const int32_t msecLastUpdate = effect->msecLastUpdate;
    if (msecBegin > msecLastUpdate)
    {
        const uint16_t none[FX_ELEM_CLASS_COUNT] = { FX_HANDLE_NONE, FX_HANDLE_NONE, FX_HANDLE_NONE };
        FX_UpdateEffectPartial(system, effect, msecLastUpdate, msecBegin, 0.0f, 0.0f, oldElemHandles, none, nullptr,
            oldTrailElemHandles);
    }
    effect->msecBegin = msecBegin;
    effect->distanceTraveled = 0.0f;
    const FxEffectDef *def = effect->def;
    FX_BeginLooping(system, effect, def->elemDefCountLooping, &effect->frameNow, &effect->frameNow, msecBegin, msecBegin);
    for (int32_t i = 0; i < def->elemDefCountOneShot; ++i)
        FX_TriggerOneShot(system, effect, def->elemDefCountLooping + i, &effect->frameNow, msecBegin);
    const bool isLooping = def->msecLoopingLife != 0;
    if (isLooping)
        _InterlockedOr(&effect->status, FX_STATUS_HAS_PENDING_LOOP_ELEMS);
    if (msecBegin < msecLastUpdate)
    {
        FX_UpdateEffectPartial(system, effect, effect->msecBegin, effect->msecLastUpdate, 0.0f, 0.0f,
            effect->firstElemHandle, oldElemHandles, oldTrailElemHandles, nullptr);
    }
    FX_SortNewElemsInEffect(system, effect);
    // A looping effect keeps the reference for the loops to come.
    if (!isLooping)
        FX_DelRefToEffect(system, effect);
    FX_UnlockEffect(effect);
}

// jb_mp_s: 0x102540F0
void FX_SetEffectOrigin(FxEffect *effect, const float *origin)
{
    FX_LockEffect(effect);
    Vec3Copy(origin, effect->frameNow.origin);
    FX_UnlockEffect(effect);
}

// jb_mp_s: 0x102538B0
void FX_SetEffectTint(FxEffect *effect, const uint8_t *color)
{
    FxSystem *system = FX_GetSystem();
    memcpy(system->effectTint[FX_EffectToHandle(system, effect)].color, color, 4);
}

// ---- stopping ----

// No new loops: gives back the reference that stands for them. jb_mp_s: 0x10254D60
void FX_StopEffect(FxSystem *system, FxEffect *effect)
{
    for (long status = effect->status; status & FX_STATUS_HAS_PENDING_LOOP_ELEMS; status = effect->status)
    {
        if (_InterlockedCompareExchange(&effect->status, status & ~(long)FX_STATUS_HAS_PENDING_LOOP_ELEMS, status) ==
            status)
        {
            FX_DelRefToEffect(system, effect);
            return;
        }
    }
}

// The caller of FX_SpawnEffect does not need the effect any more. jb_mp_s: 0x10254DB0
void FX_ThroughWithEffect(FxEffect *effect)
{
    FxSystem *system = FX_GetSystem();
    if (!system->isInitialized)
        return;
    FX_DelRefToEffect(system, effect);
    FX_StopEffect(system, effect);
}

// jb_mp_s: 0x102550F0
void FX_RemoveAllEffectElems(FxSystem *system, FxEffect *effect)
{
    FX_AddRefToEffect(effect);
    FX_StopEffect(system, effect);
    for (uint32_t elemClass = 0; elemClass < FX_ELEM_CLASS_COUNT; ++elemClass)
    {
        while (effect->firstElemHandle[elemClass] != FX_HANDLE_NONE)
            FX_FreeElem(system, effect->firstElemHandle[elemClass], effect, elemClass);
    }
    for (uint16_t handle = effect->firstTrailHandle; handle != FX_HANDLE_NONE;)
    {
        FxTrail *trail = FX_TrailFromHandle(system, handle);
        while (trail->firstElemHandle != FX_HANDLE_NONE)
            FX_FreeTrailElem(system, trail->firstElemHandle, effect, trail);
        handle = trail->nextTrailHandle;
    }
    FX_DelRefToEffect(system, effect);
}

// Removes the effect with all that it started. jb_mp_s: 0x102552A0
void FX_KillEffect(FxSystem *system, FxEffect *effect)
{
    FX_AddRefToEffect(effect);
    FX_RemoveAllEffectElems(system, effect);
    if (effect->status & FX_STATUS_OWNED_EFFECTS_MASK)
    {
        const uint16_t handle = FX_EffectToHandle(system, effect);
        FX_BeginIteratingOverEffects_Cooperative(system);
        // SUQOS: DEVIATION - the DLL goes round the ring until the last owned effect is gone, and hangs when somebody
        // still holds a reference to one.
        const long end = system->firstNewEffect;
        for (long i = system->firstActiveEffect; i != end && (effect->status & FX_STATUS_OWNED_EFFECTS_MASK); ++i)
        {
            const uint16_t ownedHandle = system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)];
            FxEffect *owned = FX_EffectFromHandle(system, ownedHandle);
            if (ownedHandle == handle || owned->owner != handle)
                continue;
            FX_LockEffect(owned);
            if (FX_IsEffectReferenced(owned))
                FX_RemoveAllEffectElems(system, owned);
            FX_UnlockEffect(owned);
        }
        FX_EndIteratingOverEffects_Cooperative(system);
    }
    FX_DelRefToEffect(system, effect);
}

// jb_mp_s: 0x10255390
void FX_KillEffectDef(const FxEffectDef *def)
{
    FxSystem *system = FX_GetSystem();
    FX_BeginIteratingOverEffects_Cooperative(system);
    for (long i = system->firstActiveEffect; i != system->firstFreeEffect; ++i)
    {
        FxEffect *effect = FX_EffectFromHandle(system, system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)]);
        if (effect->def != def || !FX_IsEffectReferenced(effect))
            continue;
        FX_LockEffect(effect);
        FX_KillEffect(system, effect);
        FX_UnlockEffect(effect);
    }
    FX_EndIteratingOverEffects_Cooperative(system);
}

// ---- elems ----

// jb_mp_s: 0x10253650
static uint32_t FX_GetElemClass(uint8_t elemType)
{
    if (elemType <= FX_ELEM_TYPE_TRAIL)
        return FX_ELEM_CLASS_SPRITE;
    return elemType == FX_ELEM_TYPE_CLOUD ? FX_ELEM_CLASS_CLOUD : FX_ELEM_CLASS_NONSPRITE;
}

// jb_mp_s: 0x10253BF0
static void FX_GetOriginForElem(const FxEffect *effect, const FxElemDef *elemDef,
    const FxSpatialFrame *effectFrameWhenPlayed, int32_t randomSeed, float *outOrigin)
{
    const int32_t runFlags = elemDef->flags & FX_ELEM_RUN_MASK;
    if (runFlags == FX_ELEM_RUN_RELATIVE_TO_OFFSET)
    {
        Vec3Clear(outOrigin);
        return;
    }
    const FxSpatialFrame *frame =
        runFlags == FX_ELEM_RUN_RELATIVE_TO_SPAWN ? &effect->frameAtSpawn : effectFrameWhenPlayed;
    FX_GetSpawnOrigin(frame, elemDef, randomSeed, outOrigin);
    FX_OffsetSpawnOrigin(frame, elemDef, randomSeed, outOrigin);
    if (runFlags == FX_ELEM_RUN_RELATIVE_TO_SPAWN || runFlags == FX_ELEM_RUN_RELATIVE_TO_EFFECT)
    {
        orientation_t orient;
        FX_SpatialFrameToOrientation(frame, &orient);
        float world[3];
        Vec3Copy(outOrigin, world);
        FX_OrientationPosFromWorldPos(&orient, world, outOrigin);
    }
}

// jb_mp_s: 0x10255BD0
static void FX_SpawnRunner(FxSystem *system, FxEffect *effect, const FxElemDef *elemDef,
    const FxSpatialFrame *effectFrameWhenPlayed, int32_t randomSeed, int32_t msecWhenPlayed)
{
    float origin[3];
    FX_GetSpawnOrigin(effectFrameWhenPlayed, elemDef, randomSeed, origin);
    FX_OffsetSpawnOrigin(effectFrameWhenPlayed, elemDef, randomSeed, origin);
    float axis[3][3];
    QuatToAxis(effectFrameWhenPlayed->quat, axis);
    if (elemDef->flags & FX_ELEM_RUNNER_USES_RAND_ROT)
    {
        float rotated[3][3];
        FX_RandomlyRotateAxis(axis, randomSeed, rotated);
        memcpy(axis, rotated, sizeof(axis));
    }
    FxEffect *runner = FX_SpawnEffect(system, FX_GetElemVisuals(elemDef, randomSeed).effectDef.handle, msecWhenPlayed,
        origin, axis, effect->dobjHandle, effect->boneIndex, effect->owner);
    if (runner)
        FX_DelRefToEffect(system, runner);
}

// jb_mp_s: 0x10256070
static void FX_SpawnSound(const FxElemDef *elemDef, const FxSpatialFrame *effectFrameWhenPlayed, int32_t randomSeed)
{
    float origin[3];
    FX_GetSpawnOrigin(effectFrameWhenPlayed, elemDef, randomSeed, origin);
    FX_OffsetSpawnOrigin(effectFrameWhenPlayed, elemDef, randomSeed, origin);
    const char *soundName = FX_GetElemVisuals(elemDef, randomSeed).soundName;
    snd_alias_list_t *sound = DB_FindXAsset<snd_alias_list_t>(ASSET_TYPE_SOUND, soundName);
    if (sound && !DB_IsXAssetDefault(ASSET_TYPE_SOUND, soundName) && fx_hooks.playSound)
        fx_hooks.playSound(sound, origin);
}

// jb_mp_s: 0x10255440
static bool FX_SpawnModelPhysics(const FxEffect *effect, const FxElemDef *elemDef, int32_t randomSeed, FxElem *elem)
{
    orientation_t orient;
    FX_GetOrientation(elemDef, &effect->frameAtSpawn, &effect->frameNow, randomSeed, &orient);
    float origin[3];
    FX_OrientationPosToWorldPos(&orient, elem->origin, origin);
    float axis[3][3], quat[4];
    FX_GetElemAxis(elemDef, randomSeed, &orient, 0.0f, axis);
    AxisToQuat(axis, quat);
    float velocity[3];
    FX_GetVelocityAtTime(elemDef, randomSeed, (float)FX_GetElemLifeSpan(elemDef, randomSeed), 0.0f, &orient,
        elem->baseVel, velocity);
    float spin[3];
    for (int32_t i = 0; i < 3; ++i)
        spin[i] = FX_RandomFloat(elemDef->angularVelocity[i], randomSeed, (FxRandKey)(FXRAND_ANGULAR_VELOCITY_PITCH + i)) *
                  1000.0f;
    const float angularVelocity[3] = { spin[2], spin[0], spin[1] };

    void *physObj = nullptr;
    if (fx_hooks.createPhysObj)
    {
        const std::lock_guard lock(fx_physLock);
        physObj = fx_hooks.createPhysObj(
            FX_GetElemVisuals(elemDef, randomSeed).model, origin, quat, velocity, angularVelocity);
    }
    FX_SetElemPhysObj(elem, physObj);
    return physObj != nullptr;
}

// Effects that an elem starts must happen even when it is gone before it was ever seen. jb_mp_s: 0x102535E0
static bool FX_ElemStartsEffects(const FxElemDef *elemDef)
{
    return elemDef->effectOnImpact.handle || elemDef->effectOnDeath.handle || elemDef->effectEmitted.handle;
}

// jb_mp_s: 0x10256300
void FX_SpawnElem(FxSystem *system, FxEffect *effect, int32_t elemDefIndex, const FxSpatialFrame *effectFrameWhenPlayed,
    int32_t msecWhenPlayed, float distanceWhenPlayed, int32_t sequence)
{
    const FxElemDef *elemDef = FX_GetEffectElemDef(effect, elemDefIndex);
    if (FX_CullElemForSpawn(&system->cameraPrev, elemDef, effectFrameWhenPlayed->origin))
        return;
    int32_t msecBegin = msecWhenPlayed + elemDef->spawnDelayMsec.base;
    if (elemDef->spawnDelayMsec.amplitude)
    {
        const int32_t delaySeed = FX_ElemRandomSeed(effect, msecBegin, sequence);
        msecBegin += ((elemDef->spawnDelayMsec.amplitude + 1) * FX_RandomBits(delaySeed, FXRAND_SPAWN_DELAY)) >> 16;
    }
    const int32_t randomSeed = FX_ElemRandomSeed(effect, msecBegin, (uint8_t)sequence);
    switch (elemDef->elemType)
    {
    case FX_ELEM_TYPE_RUNNER:
        FX_SpawnRunner(system, effect, elemDef, effectFrameWhenPlayed, randomSeed, msecBegin);
        return;
    case FX_ELEM_TYPE_DECAL:
        FX_CreateImpactMark(elemDef, effectFrameWhenPlayed, randomSeed);
        return;
    case FX_ELEM_TYPE_SOUND:
        FX_SpawnSound(elemDef, effectFrameWhenPlayed, randomSeed);
        return;
    default:
        break;
    }

    if (!FX_ElemStartsEffects(elemDef) && msecBegin + FX_GetElemLifeSpan(elemDef, randomSeed) <= system->msecNow)
        return;
    FxElem *elem = FX_AllocPool(system->elems, &system->firstFreeElem, &system->activeElemCount);
    if (!elem)
        return;
    FX_AddRefToEffect(effect);
    elem->defIndex = (uint8_t)elemDefIndex;
    elem->sequence = (uint8_t)sequence;
    elem->atRestFraction = 255;
    elem->emitResidual = 0;
    elem->msecBegin = msecBegin;
    FX_GetOriginForElem(effect, elemDef, effectFrameWhenPlayed, randomSeed, elem->origin);
    Vec3Clear(elem->baseVel);
    if (elemDef->elemType == FX_ELEM_TYPE_TRAIL)
        elem->trailTexCoord = distanceWhenPlayed / (float)elemDef->trailDef->repeatDist;

    const uint32_t elemClass = FX_GetElemClass(elemDef->elemType);
    const uint16_t handle = (uint16_t)((FxPool<FxElem> *)elem - system->elems);
    elem->prevElemHandleInEffect = FX_HANDLE_NONE;
    elem->nextElemHandleInEffect = effect->firstElemHandle[elemClass];
    effect->firstElemHandle[elemClass] = handle;
    if (elem->nextElemHandleInEffect != FX_HANDLE_NONE)
        FX_ElemFromHandle(system, elem->nextElemHandleInEffect)->prevElemHandleInEffect = handle;

    if (elemDef->elemType == FX_ELEM_TYPE_MODEL)
    {
        elem->lightingHandle = 0;
        if ((elemDef->flags & FX_ELEM_USE_MODEL_PHYSICS) && !FX_SpawnModelPhysics(effect, elemDef, randomSeed, elem))
            FX_FreeElem(system, handle, effect, elemClass);
    }
}

// jb_mp_s: 0x10254FD0
void FX_FreeElem(FxSystem *system, uint16_t elemHandle, FxEffect *effect, uint32_t elemClass)
{
    FxElem *elem = FX_ElemFromHandle(system, elemHandle);
    if (elemClass == FX_ELEM_CLASS_SPRITE && effect->firstSortedElemHandle == elemHandle)
        effect->firstSortedElemHandle = elem->nextElemHandleInEffect;
    if (elem->nextElemHandleInEffect != FX_HANDLE_NONE)
        FX_ElemFromHandle(system, elem->nextElemHandleInEffect)->prevElemHandleInEffect = elem->prevElemHandleInEffect;
    if (elem->prevElemHandleInEffect != FX_HANDLE_NONE)
        FX_ElemFromHandle(system, elem->prevElemHandleInEffect)->nextElemHandleInEffect = elem->nextElemHandleInEffect;
    else
        effect->firstElemHandle[elemClass] = elem->nextElemHandleInEffect;

    const FxElemDef *elemDef = FX_GetEffectElemDef(effect, elem->defIndex);
    if (elemDef->elemType == FX_ELEM_TYPE_MODEL && (elemDef->flags & FX_ELEM_USE_MODEL_PHYSICS))
    {
        void *physObj = FX_GetElemPhysObj(elem);
        if (physObj && fx_hooks.destroyPhysObj)
        {
            const std::lock_guard lock(fx_physLock);
            fx_hooks.destroyPhysObj(physObj);
        }
    }
    FX_FreePool(system->elems, elem, &system->firstFreeElem, &system->activeElemCount);
    FX_DelRefToEffect(system, effect);
}

// jb_mp_s: 0x10253F40
static void FX_GetOriginForTrailElem(const FxElemDef *elemDef, const FxSpatialFrame *effectFrameWhenPlayed,
    int32_t randomSeed, float *outOrigin, float (*outBasis)[3])
{
    float axis[3][3];
    QuatToAxis(effectFrameWhenPlayed->quat, axis);
    Vec3Copy(axis[1], outBasis[0]);
    Vec3Copy(axis[2], outBasis[1]);
    FX_GetSpawnOrigin(effectFrameWhenPlayed, elemDef, randomSeed, outOrigin);
    FX_OffsetSpawnOrigin(effectFrameWhenPlayed, elemDef, randomSeed, outOrigin);
}

// jb_mp_s: 0x10253BA0
void FX_TrailElem_CompressBasis(const float (*basis)[3], int8_t (*compressed)[3])
{
    for (int32_t i = 0; i < 2; ++i)
        for (int32_t j = 0; j < 3; ++j)
            compressed[i][j] = (int8_t)std::clamp((int32_t)(basis[i][j] * 127.0), -128, 127);
}

// jb_mp_s: 0x10254570 (with FX_SpawnTrailElem_Cull, 0x10254D00)
void FX_SpawnTrailElem(FxSystem *system, FxEffect *effect, FxTrail *trail, const FxSpatialFrame *effectFrameWhenPlayed,
    int32_t msecWhenPlayed, float distanceWhenPlayed)
{
    const FxElemDef *elemDef = FX_GetEffectElemDef(effect, trail->defIndex);
    const int32_t sequence = (int8_t)trail->sequence;
    if (FX_CullTrailElem(&system->cameraPrev, elemDef, effectFrameWhenPlayed->origin, trail->sequence))
    {
        ++trail->sequence;
        return;
    }
    int32_t msecBegin = msecWhenPlayed + elemDef->spawnDelayMsec.base;
    if (elemDef->spawnDelayMsec.amplitude)
    {
        const int32_t delaySeed = FX_ElemRandomSeed(effect, msecBegin, sequence);
        msecBegin += ((elemDef->spawnDelayMsec.amplitude + 1) * FX_RandomBits(delaySeed, FXRAND_SPAWN_DELAY)) >> 16;
    }
    const int32_t randomSeed = FX_ElemRandomSeed(effect, msecBegin, sequence);
    if (!FX_ElemStartsEffects(elemDef) && msecBegin + FX_GetElemLifeSpan(elemDef, randomSeed) <= system->msecNow)
        return;
    FxTrailElem *trailElem =
        FX_AllocPool(system->trailElems, &system->firstFreeTrailElem, &system->activeTrailElemCount);
    if (!trailElem)
        return;
    FX_AddRefToEffect(effect);
    float basis[2][3];
    FX_GetOriginForTrailElem(elemDef, effectFrameWhenPlayed, randomSeed, trailElem->origin, basis);
    const uint16_t handle = (uint16_t)((FxPool<FxTrailElem> *)trailElem - system->trailElems);
    if (trail->lastElemHandle == FX_HANDLE_NONE)
        trail->firstElemHandle = handle;
    else
        FX_TrailElemFromHandle(system, trail->lastElemHandle)->nextTrailElemHandle = handle;
    trail->lastElemHandle = handle;
    trailElem->nextTrailElemHandle = FX_HANDLE_NONE;
    trailElem->msecBegin = msecBegin;
    trailElem->spawnDist = distanceWhenPlayed;
    trailElem->baseVelZ = 0;
    trailElem->sequence = trail->sequence++;
    FX_TrailElem_CompressBasis(basis, trailElem->basis);
}

// Frees the first elem of a trail. jb_mp_s: 0x10254C50
void FX_FreeTrailElem(FxSystem *system, uint16_t trailElemHandle, FxEffect *effect, FxTrail *trail)
{
    FxTrailElem *trailElem = FX_TrailElemFromHandle(system, trailElemHandle);
    if (trail->lastElemHandle == trailElemHandle)
        trail->lastElemHandle = FX_HANDLE_NONE;
    trail->firstElemHandle = trailElem->nextTrailElemHandle;
    FX_FreePool(system->trailElems, trailElem, &system->firstFreeTrailElem, &system->activeTrailElemCount);
    // SUQOS: DEVIATION - the DLL counts a freed trail elem twice. Nothing reads the count.
    FX_DelRefToEffect(system, effect);
}

// ---- visibility ----

// jb_mp_s: 0x102538D0
void FX_AddVisBlocker(FxSystem *system, const float *posWorld, float radius, float opacity)
{
    FxVisState *visState = system->visStateBufferWrite;
    const long index = _InterlockedExchangeAdd(&visState->blockerCount, 1);
    if (index >= FX_VIS_BLOCKER_LIMIT)
    {
        _InterlockedDecrement(&visState->blockerCount);
        return;
    }
    FxVisBlocker *blocker = &visState->blocker[index];
    Vec3Copy(posWorld, blocker->origin);
    blocker->radius = (uint16_t)(int32_t)(radius * 16.0);
    blocker->visibility = (uint16_t)(int32_t)((1.0 - opacity) * 65536.0);
}

// What the drawing of one frame collected is what the next one sees. (End of 0x1025A8F0)
void FX_ToggleVisBlockerFrame(FxSystem *system)
{
    const std::lock_guard lock(fx_visLock);
    FxVisState *write = (FxVisState *)system->visStateBufferRead;
    system->visStateBufferRead = system->visStateBufferWrite;
    system->visStateBufferWrite = write;
    write->blockerCount = 0;
}

// jb_mp_s: 0x10254890
float FX_GetVisibility(const float *start, const float *end)
{
    const std::lock_guard lock(fx_visLock);
    const FxVisState *visState = FX_GetSystem()->visStateBufferRead;
    if (!visState || !visState->blockerCount)
        return 1.0f;
    float dir[3];
    Vec3Sub(end, start, dir);
    const float length = Vec3Normalize(dir);
    if (length < fx_dvars.visMinTraceDist)
        return 1.0f;
    const float halfLength = length * 0.5f;
    float visibility = 1.0f;
    for (long i = 0; i < visState->blockerCount; ++i)
    {
        const FxVisBlocker &blocker = visState->blocker[i];
        float delta[3];
        Vec3Sub(blocker.origin, start, delta);
        const float along = Vec3Dot(delta, dir);
        if (fabsf(along - halfLength) > halfLength)
            continue;
        float nearest[3];
        Vec3Mad(start, along, dir, nearest);
        const float radius = (float)blocker.radius * 0.0625f;
        if (Vec3DistanceSq(nearest, blocker.origin) < radius * radius)
            visibility *= (float)blocker.visibility * 0.0000152587890625f;
    }
    return visibility;
}

} // namespace qos
