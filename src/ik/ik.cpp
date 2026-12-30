#include "ik_local.h"

#include "bgame/bg_public.h"
#include "xanim/dobj.h"

namespace qos
{

constexpr int32_t IK_MAX_STATES = 128;
constexpr int32_t IK_MAX_ENTITIES = 1024;

static IKState s_ikStates[IK_MAX_STATES];          // jb_mp_s: 0x1118B7E0
static uint8_t s_ikStateIndex[IK_MAX_ENTITIES][2]; // jb_mp_s: 0x111897D4; [server], index + 1

// For the bones of the right hand it is really 0 in the DLL. jb_mp_s: 0x1055D170
static constexpr int8_t s_boneParents[IKBONE_COUNT] = { -1, 0, 1, 2, 3, 4, 5, 4, 7, 8, 9, 9, 4, 12, 13, 14, 14, 1, 17,
    18, 1, 20, 21, 15, 10, 10, 10, 10, 10, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0 };

int32_t IK_GetBoneParent(int32_t bone)
{
    return s_boneParents[bone];
}

// jb_mp_s: 0x1033A870
bool IK_IsCalcBone(const IKState *ik, int32_t bone)
{
    return PartBits_Test(ik->calcPartBits, ik->objBones[bone]);
}

// With all its parents but the root. jb_mp_s: 0x1033A8A0
bool IK_IsBoneAnimated(const IKState *ik, int32_t bone)
{
    if (!PartBits_Test(ik->animatedBits, bone))
        return false;
    for (bone = s_boneParents[bone]; bone > 0; bone = s_boneParents[bone])
    {
        if (!PartBits_Test(ik->animatedBits, bone))
            return false;
    }
    return true;
}

static bool IsServerObject(const DObj_s *obj)
{
    return obj->flags & DOBJ_FLAG_SERVER || obj->localClientIndex < 0;
}

// A free one or the one that was not used for the longest time. jb_mp_s: 0x1033AA50
static IKState *IK_AllocState()
{
    IKState *oldest = &s_ikStates[0];
    for (IKState &ik : s_ikStates)
    {
        if (!ik.used)
            return &ik;
        if (ik.frameNum < oldest->frameNum)
            oldest = &ik;
    }
    s_ikStateIndex[oldest->entityNum][oldest->isServer] = 0;
    oldest->used = false;
    return oldest;
}

// jb_mp_s: 0x1033AD30
static IKState *IK_CreateIKForEntity(int32_t entityNum, const DObj_s *obj)
{
    IKState *const ik = IK_AllocState();
    const int32_t frameNum = ik->frameNum;
    *ik = {};
    ik->frameNum = frameNum;
    ik->used = true;
    ik->entityNum = entityNum;
    ik->isServer = IsServerObject(obj);
    ik->clientNum = g_ikHooks.getPlayerOfEntity(entityNum, ik->isServer);
    ik->unknown_0C = 1;
    ik->obj = obj;
    ik->objUniqueId = obj->uniqueId;
    s_ikStateIndex[entityNum][ik->isServer] = (uint8_t)(ik - s_ikStates + 1);
    IKImport_GetBoneLookups(ik);
    return ik;
}

// Finds the state of an object or makes one. jb_mp_s: 0x1033A9F0
static IKState *IK_GetIKStateForObject(const DObj_s *obj)
{
    const int32_t entityNum = obj->entnum - 1;
    const uint8_t index = s_ikStateIndex[entityNum][IsServerObject(obj)];
    if (!index)
        return IK_CreateIKForEntity(entityNum, obj);
    IKState *const ik = &s_ikStates[index - 1];
    if (ik->objUniqueId != obj->uniqueId)
    {
        ik->obj = obj;
        ik->objUniqueId = obj->uniqueId;
        IKImport_GetBoneLookups(ik);
    }
    return ik;
}

// jb_mp_s: 0x1033AFA0
void IK_UpdateEntity(DObj_s *obj, bool beforeLocal, const uint32_t *calcPartBits)
{
    IKState *const ik = IK_GetIKStateForObject(obj);
    if (!ik->haveBones)
        return;
    ik->frameNum = g_ikHooks.getFrameNum();
    std::memcpy(ik->calcPartBits, calcPartBits, sizeof(ik->calcPartBits));
    ik->obj = obj;
    ikEntity = {};
    if (!g_ikHooks.getEntityInfo(ik, &ikEntity))
        return;
    IKImport_GetEntityXform(ik);
    IK_Process(ik, beforeLocal);
}

void IK_SetIKPartBits(const DObj_s *obj, uint32_t *partBits)
{
    IKImport_SetIKPartBits(IK_GetIKStateForObject(obj), partBits);
}

// jb_mp_s: inlined in 0x1018D570 and 0x1044A3C0
void IK_FreeEntity(int32_t entityNum, bool isServer)
{
    uint8_t &index = s_ikStateIndex[entityNum][isServer];
    if (index)
        s_ikStates[index - 1].used = false;
    index = 0;
}

void IK_Shutdown()
{
    std::memset(s_ikStates, 0, sizeof(s_ikStates));
    std::memset(s_ikStateIndex, 0, sizeof(s_ikStateIndex));
}

// jb_mp_s: 0x1033A800
void IK_UpdateTime(int32_t time, int32_t clientNum)
{
    for (IKState &ik : s_ikStates)
    {
        if (!ik.used || (ik.entityNum != clientNum && ik.clientNum != clientNum))
            continue;
        // As good as a new one after a pause
        if (!ik.time || ik.time < time - 500)
            ik.teleportTime = time;
        ik.time = time;
    }
}

// jb_mp_s: 0x1033A6C0
void IK_RegisterTeleport(int32_t entityNum)
{
    for (IKState &ik : s_ikStates)
    {
        if (ik.used && ik.entityNum == entityNum)
            ik.teleportTime = ik.time;
    }
}

// jb_mp_s: 0x1033A750
void IK_RegisterWeaponFire(int32_t entityNum)
{
    for (IKState &ik : s_ikStates)
    {
        if (ik.used && ik.entityNum == entityNum)
            ik.recoilStartTime = ik.shotTime = ik.time;
    }
}

} // namespace qos
