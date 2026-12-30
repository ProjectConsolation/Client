// The order in which effects and their sprites are drawn: far ones first.

#include "fx_math.h"
#include "fx_system.h"

#include <intrin.h>

namespace qos
{

// Sorts the ring of effects by their distance to the camera. jb_mp_s: 0x10449C40
void FX_SortEffects(FxSystem *system)
{
    while (_InterlockedCompareExchange(&system->iteratorCount, -1, 0))
        _mm_pause();
    float distSq[FX_EFFECT_LIMIT];
    const long first = system->firstActiveEffect;
    for (long i = first; i != system->firstNewEffect; ++i)
    {
        const uint16_t handle = system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)];
        const FxEffect *effect = FX_EffectFromHandle(system, handle);
        const float effectDistSq = Vec3DistanceSq(system->camera.origin, effect->frameNow.origin);
        long place = i;
        while (place != first)
        {
            const long before = (place - 1) & (FX_EFFECT_LIMIT - 1);
            // Nearly the same distance does not change the order, so that effects do not flicker.
            if (distSq[before] >= effectDistSq * 0.9999f)
                break;
            system->allEffectHandles[place & (FX_EFFECT_LIMIT - 1)] = system->allEffectHandles[before];
            distSq[place & (FX_EFFECT_LIMIT - 1)] = distSq[before];
            --place;
        }
        distSq[place & (FX_EFFECT_LIMIT - 1)] = effectDistSq;
        system->allEffectHandles[place & (FX_EFFECT_LIMIT - 1)] = handle;
    }
    system->iteratorCount = 0;
}

struct FxInsertSortElem
{
    int32_t defSortOrder;
    float distToCamSq;
};

static float FX_GetElemDistToCamSq(const FxSystem *system, const FxEffect *effect, const FxElemDef *elemDef,
    const FxElem *elem)
{
    const int32_t randomSeed = FX_ElemRandomSeed(effect, elem->msecBegin, elem->sequence);
    orientation_t orient;
    FX_GetOrientation(elemDef, &effect->frameAtSpawn, &effect->frameNow, randomSeed, &orient);
    float posWorld[3];
    FX_OrientationPosToWorldPos(&orient, elem->origin, posWorld);
    return Vec3DistanceSq(system->cameraPrev.origin, posWorld);
}

// Is the elem of the list drawn before the new one? jb_mp_s: 0x10449DB0
static bool FX_ExistingElemSortsBeforeNewElem(
    const FxSystem *system, const FxEffect *effect, const FxElem *elem, const FxInsertSortElem &sortElem)
{
    const FxElemDef *elemDef = FX_GetEffectElemDef(effect, elem->defIndex);
    if (elemDef->elemType > FX_ELEM_TYPE_TRAIL)
        return true;
    if (!elemDef->visualCount)
        return false;
    if (elemDef->sortOrder != sortElem.defSortOrder)
        return elemDef->sortOrder < sortElem.defSortOrder;
    return FX_GetElemDistToCamSq(system, effect, elemDef, elem) > sortElem.distToCamSq;
}

// jb_mp_s: 0x1044A1A0, 0x10449FC0 (FX_GetInsertSortElem)
static void FX_SortSpriteElemIntoEffect(FxSystem *system, FxEffect *effect, uint16_t elemHandle)
{
    FxElem *elem = FX_ElemFromHandle(system, elemHandle);
    uint16_t before = FX_HANDLE_NONE;
    uint16_t *link = &effect->firstElemHandle[FX_ELEM_CLASS_SPRITE];
    if (*link != FX_HANDLE_NONE)
    {
        const FxElemDef *elemDef = FX_GetEffectElemDef(effect, elem->defIndex);
        const FxInsertSortElem sortElem = {
            elemDef->sortOrder,
            FX_GetElemDistToCamSq(system, effect, elemDef, elem),
        };
        while (*link != FX_HANDLE_NONE)
        {
            FxElem *other = FX_ElemFromHandle(system, *link);
            if (!FX_ExistingElemSortsBeforeNewElem(system, effect, other, sortElem))
                break;
            before = *link;
            link = &other->nextElemHandleInEffect;
        }
    }
    elem->nextElemHandleInEffect = *link;
    elem->prevElemHandleInEffect = before;
    *link = elemHandle;
    if (elem->nextElemHandleInEffect != FX_HANDLE_NONE)
        FX_ElemFromHandle(system, elem->nextElemHandleInEffect)->prevElemHandleInEffect = elemHandle;
}

// New sprites are added in front of the sorted ones. Takes them out and sorts them in. jb_mp_s: 0x1044A250
void FX_SortNewElemsInEffect(FxSystem *system, FxEffect *effect)
{
    uint16_t handle = effect->firstElemHandle[FX_ELEM_CLASS_SPRITE];
    const uint16_t sorted = effect->firstSortedElemHandle;
    if (handle == sorted)
        return;
    effect->firstElemHandle[FX_ELEM_CLASS_SPRITE] = sorted;
    if (sorted != FX_HANDLE_NONE)
        FX_ElemFromHandle(system, sorted)->prevElemHandleInEffect = FX_HANDLE_NONE;
    while (handle != sorted)
    {
        const uint16_t next = FX_ElemFromHandle(system, handle)->nextElemHandleInEffect;
        FX_SortSpriteElemIntoEffect(system, effect, handle);
        handle = next;
    }
    effect->firstSortedElemHandle = effect->firstElemHandle[FX_ELEM_CLASS_SPRITE];
}

} // namespace qos
