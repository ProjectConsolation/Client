// What the IK takes from the rest of the game.

#include "bgame/bg_dvars.h"
#include "bgame/bg_public.h"
#include "bgame/bg_weapons.h"
#include "cgame/cg_math.h"
#include "database/zone/load_model.h"
#include "database/zone/load_weapon.h"
#include "ik_local.h"
#include "xanim/dobj.h"
#include "xanim/xanim_math.h"
#include "xanim/xmodel.h"

#include <algorithm>
#include <bit>

namespace qos
{

using bg_math::AngleNormalize180;
using bg_math::Vec3Copy;
using bg_math::Vec3Set;

IKHooks g_ikHooks;
IKDvars ikv;
IKEntityInfo ikEntity;

static uint32_t s_boneStrings[IKBONE_COUNT];         // jb_mp_s: 0x111CF070
static uint32_t s_miscBoneStrings[IKMISCBONE_COUNT]; // jb_mp_s: 0x111CF144

// ---- start ----

static void SetupVar(BGDvar *dvar, BGDvarType type, const char *name, uint32_t flags, const char *description)
{
    *dvar = {};
    dvar->name = name;
    dvar->description = description;
    dvar->flags = flags;
    dvar->type = type;
    dvar->count = 1;
}

static void SetupVarVec(BGDvar *dvar, int32_t count, float x, float y, float z, float min, float max)
{
    dvar->count = count;
    dvar->floatMin = min;
    dvar->floatMax = max;
    Vec3Set(dvar->vector, x, y, z);
}

// jb_mp_s: 0x103395D0
void IKImport_InitVars(void (*registerDvar)(BGDvar *dvar))
{
#define IK_DVAR_BOOL(name, on, flags, desc) \
    SetupVar(&ikv.name, BG_DVAR_TYPE_BOOL, #name, flags, desc); \
    ikv.name.enabled = on;
#define IK_DVAR_INT(name, number, min, max, flags, desc) \
    SetupVar(&ikv.name, BG_DVAR_TYPE_INT, #name, flags, desc); \
    ikv.name.intMin = min; \
    ikv.name.intMax = max; \
    ikv.name.integer = number;
#define IK_DVAR_FLOAT(name, number, min, max, flags, desc) \
    SetupVar(&ikv.name, BG_DVAR_TYPE_FLOAT, #name, flags, desc); \
    SetupVarVec(&ikv.name, 1, number, 0.0f, 0.0f, min, max);
#define IK_DVAR_VEC3(name, x, y, z, min, max, flags, desc) \
    SetupVar(&ikv.name, BG_DVAR_TYPE_VEC, #name, flags, desc); \
    SetupVarVec(&ikv.name, 3, x, y, z, min, max);
#include "ik_dvar_list.inc"
#undef IK_DVAR_BOOL
#undef IK_DVAR_INT
#undef IK_DVAR_FLOAT
#undef IK_DVAR_VEC3
    if (!registerDvar)
        return;
#define IK_DVAR_BOOL(name, ...) registerDvar(&ikv.name);
#define IK_DVAR_INT(name, ...) registerDvar(&ikv.name);
#define IK_DVAR_FLOAT(name, ...) registerDvar(&ikv.name);
#define IK_DVAR_VEC3(name, ...) registerDvar(&ikv.name);
#include "ik_dvar_list.inc"
#undef IK_DVAR_BOOL
#undef IK_DVAR_INT
#undef IK_DVAR_FLOAT
#undef IK_DVAR_VEC3
}

// jb_mp_s: 0x10338B00
void IK_InitSystem()
{
    static const char *const boneNames[IKBONE_COUNT] = { "tag_origin", "mainroot", "spinelower", "spinemid",
        "spineupper", "neck", "head", "l_clavicle", "l_upperarm", "l_forearm", "l_wrist", "l_wrist_twist",
        "r_clavicle", "r_upperarm", "r_forearm", "r_wrist", "r_wrist_twist", "l_thigh", "l__calf", "l_foot", "r_thigh",
        "r_calf", "r_foot", "tag_weapon_right",
        "j_ring_le_1", "l_index_1", "l_mid_1", "l_pinky_1", "l_thumb_1", "l_ring_2",
        "l_index_2", "l_mid_2", "l_pinky_2", "l_thumb_2", "l_ring_3", "l_index_3",
        "l_mid_3", "l_pinky_3", "l_thumb_3", "r_ring_1", "r_index_1", "r_mid_1",
        "r_pinky_1", "r_thumb_1", "r_ring_2", "r_index_2", "r_mid_2", "r_pinky_2",
        "r_thumb_2", "r_ring_3", "r_index_3", "r_mid_3", "r_pinky_3", "r_thumb_3"
    };
    static const char *const miscNames[IKMISCBONE_COUNT] = { "left_hand_ik", "right_hand_ik", "tag_flash",
        "tag_flash_s", "drone" };
    for (int32_t i = 0; i < IKBONE_COUNT; ++i)
        s_boneStrings[i] = g_ikHooks.internString(boneNames[i]);
    for (int32_t i = 0; i < IKMISCBONE_COUNT; ++i)
        s_miscBoneStrings[i] = g_ikHooks.internString(miscNames[i]);
}

// ---- the skeleton ----

// jb_mp_s: 0x1033A940
void IKImport_GetBoneLookups(IKState *ik)
{
    std::memset(ik->boneToIK, 0, sizeof(ik->boneToIK));
    ik->haveBones = false;
    if (!ik->obj)
        return;
    for (int32_t i = 0; i < IKBONE_COUNT; ++i)
    {
        uint8_t index = 254;
        if (!DObjGetBoneIndex(ik->obj, s_boneStrings[i], &index) || index >= ik->obj->models[0]->numBones)
            return;
        ik->objBones[i] = index;
        ik->boneToIK[index] = (uint8_t)(i + 1);
    }
    ik->haveBones = true;
}

// jb_mp_s: 0x103302D0
void IKImport_CalcAnimatedIKBonesBits(IKState *ik)
{
    ik->animatedBits[0] = ik->animatedBits[1] = 0;
    for (int32_t i = 0; i < IKBONE_COUNT; ++i)
    {
        const uint8_t bone = ik->objBones[i];
        if (bone < ik->obj->models[0]->numBones && PartBits_Test(ik->obj->skel.partBits.anim, bone))
            PartBits_Set(ik->animatedBits, i);
    }
}

// The bones between an IK bone and the next one above it are not moved: they become a part of the lower one.
// jb_mp_s: 0x10332B20
static void AccumulateParentObjBones(const IKState *ik, const XModel *model, int32_t bone, const DObjAnimMat *mats,
    DObjAnimMat *mat)
{
    while (bone >= model->numRootBones)
    {
        const int32_t child = bone - model->numRootBones;
        const int32_t parent = bone - model->parentList[child];
        bg_math::Vec3Add(mat->trans, XModelGetLocalTrans(model, child), mat->trans);
        if (ik->boneToIK[parent])
            return;
        float quat[4], axis[3][3], trans[3];
        anim_math::QuatMultiply(mat->quat, mats[parent].quat, quat);
        std::memcpy(mat->quat, quat, sizeof(quat));
        anim_math::ConvertQuatToMat(mats[parent].quat, mats[parent].transWeight, axis);
        anim_math::MatrixTransformVector(mat->trans, axis, trans);
        bg_math::Vec3Add(trans, mats[parent].trans, mat->trans);
        bone = parent;
    }
}

// transWeight becomes 2 / the squared length of quat. jb_mp_s: 0x10113030
static void SetQuatScale(DObjAnimMat *mat)
{
    const float lengthSq = anim_math::Vec4LengthSq(mat->quat);
    if (lengthSq == 0.0f)
        mat->quat[3] = 1.0f;
    mat->transWeight = lengthSq == 0.0f ? 2.0f : 2.0f / lengthSq;
}

// Before the bones are chained each matrix is relative to the parent and the root bone is put aside, afterwards all
// are relative to the root. jb_mp_s: 0x10333650
void IKImport_GetBoneMatrixArray(IKState *ik, bool beforeLocal)
{
    DObjAnimMat *const mats = ik->obj->skel.mat;
    if (!beforeLocal)
    {
        const float *const trans = mats[0].trans;
        const bool moved = trans[0] != 0.0f || trans[1] != 0.0f || trans[2] != 0.0f;
        IKMatrix toRoot;
        if (moved)
        {
            IK_MatrixFromQuatPos(mats[0].quat, trans, &toRoot);
            IK_MatrixInverse(toRoot, &toRoot);
        }
        for (int32_t i = 0; i < IKBONE_COUNT; ++i)
        {
            if (!IK_IsBoneAnimated(ik, i))
                continue;
            const DObjAnimMat &mat = mats[ik->objBones[i]];
            IK_MatrixFromQuatPos(mat.quat, mat.trans, &ik->before[i]);
            if (moved)
                IK_MatrixMultiply(ik->before[i], toRoot, &ik->before[i]);
        }
        return;
    }
    Vec3Copy(mats[0].trans, ik->rootOffset);
    std::memcpy(ik->rootQuat, mats[0].quat, sizeof(ik->rootQuat));
    bg_math::Vec3Clear(mats[0].trans);
    anim_math::QuatSetIdentity(mats[0].quat);
    const XModel *const model = ik->obj->models[0];
    for (int32_t bone = 0; bone < model->numBones; ++bone)
    {
        if (PartBits_Test(ik->obj->skel.partBits.anim, bone))
            SetQuatScale(&mats[bone]);
    }
    for (int32_t i = 0; i < IKBONE_COUNT; ++i)
    {
        if (!IK_IsBoneAnimated(ik, i))
            continue;
        const int32_t bone = ik->objBones[i];
        DObjAnimMat mat = mats[bone];
        AccumulateParentObjBones(ik, model, bone, mats, &mat);
        IK_MatrixFromQuatPos(mat.quat, mat.trans, &ik->before[i]);
    }
}

// jb_mp_s: 0x10330240
static int32_t FindIKBoneOrParentForObjBoneIndex(const IKState *ik, const XModel *model, int32_t bone)
{
    while (bone >= model->numRootBones)
    {
        if (ik->boneToIK[bone])
            return ik->boneToIK[bone] - 1;
        bone -= model->parentList[bone - model->numRootBones];
        if (ik->boneToIK[bone])
            return ik->boneToIK[bone] - 1;
    }
    return IKBONE_INVALID;
}

// jb_mp_s: 0x10331410
void IKImport_ApplyIKToSkeleton(IKState *ik, bool beforeLocal)
{
    DObjAnimMat *const mats = ik->obj->skel.mat;
    const XModel *const model = ik->obj->models[0];
    float axis[3][3];
    if (beforeLocal)
    {
        if (ik->changed)
        {
            for (int32_t i = 0; i < IKBONE_COUNT; ++i)
            {
                if (!IK_IsBoneAnimated(ik, i))
                    continue;
                DObjAnimMat *const mat = &mats[ik->objBones[i]];
                if (i > 0)
                {
                    float change[4], quat[4];
                    IK_MatrixGetAxis(ik->change[i], axis);
                    anim_math::AxisToQuat(axis, change);
                    anim_math::QuatMultiply(change, mat->quat, quat);
                    std::memcpy(mat->quat, quat, sizeof(quat));
                    SetQuatScale(mat);
                }
                bg_math::Vec3Add(mat->trans, ik->change[i].m[3], mat->trans);
            }
        }
        IKMatrix root, offset;
        IK_MatrixFromQuatPos(ik->rootQuat, ik->rootOffset, &offset);
        IK_MatrixFromQuatPos(mats[0].quat, mats[0].trans, &root);
        IK_MatrixMultiply(root, offset, &root);
        IK_MatrixGetAxis(root, axis);
        anim_math::AxisToQuat(axis, mats[0].quat);
        Vec3Copy(root.m[3], mats[0].trans);
        return;
    }
    if (!ik->changed)
        return;
    for (int32_t bone = model->numRootBones; bone < model->numBones; ++bone)
    {
        if (!PartBits_Test(ik->obj->skel.partBits.anim, bone))
            continue;
        const int32_t ikBone = FindIKBoneOrParentForObjBoneIndex(ik, model, bone);
        if (ikBone == IKBONE_INVALID)
            continue;
        DObjAnimMat *const mat = &mats[bone];
        const DObjAnimMat &parentMat = mats[ik->objBones[ikBone]];
        IKMatrix now, parent, local;
        IK_MatrixFromQuatPos(mat->quat, mat->trans, &now);
        IK_MatrixFromQuatPos(parentMat.quat, parentMat.trans, &parent);
        IK_CalcLocalMatrix(now, parent, &local);
        IK_MatrixMultiply(local, ik->change[ikBone], &local);
        IK_MatrixMultiply(local, parent, &local);
        IK_MatrixGetAxis(local, axis);
        anim_math::AxisToQuat(axis, mat->quat);
        Vec3Copy(local.m[3], mat->trans);
        SetQuatScale(mat);
    }
}

// jb_mp_s: 0x10330270
static void RecurseSetIKPartBits(const XModel *model, int32_t bone, uint32_t *partBits)
{
    PartBits_Set(partBits, bone);
    while (bone >= model->numRootBones)
    {
        bone -= model->parentList[bone - model->numRootBones];
        PartBits_Set(partBits, bone);
    }
}

// The bones that the IK cannot work without. ik may be null. jb_mp_s: 0x1033A620
void IKImport_SetIKPartBits(const IKState *ik, uint32_t *partBits)
{
    if (!ik)
        return;
    const XModel *const model = ik->obj->models[0];
    for (const IKBoneNames bone : { IKBONE_HEAD, IKBONE_L_WRIST, IKBONE_R_WRIST, IKBONE_WEAPON, IKBONE_L_FOOT,
             IKBONE_R_FOOT })
    {
        if (ik->objBones[bone] < model->numBones)
            RecurseSetIKPartBits(model, ik->objBones[bone], partBits);
    }
}

// ---- the player ----

// jb_mp_s: 0x10331020
void IKImport_GetEntityXform(IKState *ik)
{
    const float angles[3] = { 0.0f, ikEntity.yaw, 0.0f };
    float axis[3][3];
    AnglesToAxis(angles, axis);
    IK_MatrixFromAxis(axis, ikEntity.origin, &ik->entityMatrix);
}

// jb_mp_s: 0x10330950
bool IKImport_IsServer(const IKState *ik)
{
    return ik->obj->flags & DOBJ_FLAG_SERVER || ik->obj->localClientIndex < 0;
}

// jb_mp_s: 0x10330D30
bool IKImport_IsExternalView(const IKState *)
{
    return ikEntity.externalView;
}

// jb_mp_s: 0x10330E70
bool IKImport_IsInCover()
{
    return ikEntity.stateCoverFlags & COVER_IN_COVER;
}

// jb_mp_s: 0x10330E10
uint32_t IKImport_GetCoverMode()
{
    return ikEntity.stateCoverFlags & COVER_MODE_MASK;
}

// jb_mp_s: 0x10332920
bool IKImport_IsLeftSideCover()
{
    return (ikEntity.ps ? ikEntity.ps->coverState.flags : ikEntity.coverFlags) & 2;
}

static bool IsPlayerInCover(const IKState *ik)
{
    return ik->clientNum < com_playerSlots && ikEntity.snapCoverFlags & COVER_IN_COVER
        && !(ikEntity.snapCoverFlags & COVER_MODE_EXIT_COVER);
}

// jb_mp_s: 0x10330D70
IKStance IKImport_GetStance(const IKState *ik)
{
    if (ik->clientNum >= com_playerSlots)
        return IKSTANCE_NONE;
    if (IsPlayerInCover(ik))
        return IKSTANCE_COVER;
    return ikEntity.crouching ? IKSTANCE_CROUCH : IKSTANCE_STAND;
}

static bool IsCrouching(const IKState *ik)
{
    return ik->clientNum < com_playerSlots && ikEntity.crouching;
}

// jb_mp_s: 0x10334100
void IKImport_GetPlayerViewAngles(float *angles, bool withYaw)
{
    Vec3Set(angles, ikEntity.viewAngles[0], withYaw ? ikEntity.viewAngles[1] : 0.0f, 0.0f);
}

bool IKImport_IsWeaponClass(int32_t weapClass)
{
    return ikEntity.weapDef && ikEntity.weapDef->weapClass == weapClass;
}

// jb_mp_s: 0x10330FE0
static bool IsRevolver()
{
    return IKImport_IsWeaponClass(WEAPCLASS_PISTOL)
        && !_stricmp(BG_GetPlayerAnimTypeName(ikEntity.weapDef->playerAnimType), "sw500");
}

// jb_mp_s: 0x10332950
bool IKImport_ApplyRightHandIK(const IKState *)
{
    return IKImport_IsWeaponClass(WEAPCLASS_PHONE);
}

// The place of a tag in the model of the weapon. jb_mp_s: 0x103307B0
bool IKImport_GetWeaponTagMat(const IKState *ik, IKMiscBoneNames tag, IKMatrix *out)
{
    const DObj_s *const obj = ik->obj;
    int32_t firstBone = obj->models[0]->numBones;
    uint8_t index = (uint8_t)firstBone;
    if (!DObjGetBoneIndex(obj, s_miscBoneStrings[tag], &index))
        return false;
    for (int32_t i = 1; i < obj->numModels; ++i)
    {
        const XModel *const model = obj->models[i];
        const int32_t bone = index - firstBone;
        if (bone >= model->numBones)
        {
            firstBone += model->numBones;
            continue;
        }
        const int32_t child = bone - model->numRootBones;
        if (child < 0)
            return false; // SUQOS: DEVIATION - the DLL reads in front of the array
        float quat[4];
        for (int32_t k = 0; k < 4; ++k)
            quat[k] = model->quats[child][k] * anim_math::SHORT_TO_QUAT;
        IK_MatrixFromQuatPos(quat, XModelGetLocalTrans(model, child), out);
        return true;
    }
    return false;
}

// Something stands in front of the barrel. jb_mp_s: 0x103371D0
static bool CheckGunDropWall(const IKState *ik)
{
    if (ikEntity.isViewer && ikEntity.ps && ikEntity.ps->weapFlags & 0x800)
        return true;
    if (!IK_IsBoneAnimated(ik, IKBONE_WEAPON))
        return false;
    IKMatrix weapon;
    IK_CalcWorldMatrix(ik, IKBONE_WEAPON, ik->current, &weapon);
    static constexpr float offset[3] = { 0.0f, 2.0f, 2.5f };
    for (int32_t i = 0; i < 3; ++i)
        bg_math::Vec3Mad(weapon.m[3], offset[i], weapon.m[i], weapon.m[3]);
    IK_MatrixMultiply(weapon, ik->entityMatrix, &weapon);
    IKMatrix hand;
    IK_MatrixMultiply(ik->handTargets[1], ik->entityMatrix, &hand);

    IKMatrix flash = ikIdentity, silencer = ikIdentity;
    if (IKImport_GetWeaponTagMat(ik, IKMISCBONE_FLASH_SILENCED, &silencer))
        silencer.m[3][0] = std::max(silencer.m[3][0], 5.0f);
    IKImport_GetWeaponTagMat(ik, IKMISCBONE_FLASH, &flash);
    const float length = std::max((float)(flash.m[3][0] + 1.0 + silencer.m[3][0]), 20.0f);
    float end[3];
    bg_math::Vec3Mad(weapon.m[3], length, hand.m[0], end);
    if (!g_ikHooks.canTrace())
        return false;
    const IKTraceResult trace = g_ikHooks.trace(ik->clientNum, weapon.m[3], end, 0.0f, 0x2806C31);
    return trace.fraction < 1.0f || trace.startsolid;
}

// ---- how much of a layer ----

// The feet stay where they are until the view has turned too far; then they step, one after the other.
// lerpTime and deltaTime are those of the layer. jb_mp_s: 0x103341F0
static bool GetFootPlantStatus(IKState *ik, const ikLerpInfo_t &layer, float *lerpTime, float *deltaTime)
{
    constexpr uint32_t coverMask = 0x743;
    const double turnScale = ik->layers[IKLAYER_CROUCH].enabled ? 0.30000001192092896 : 0.6000000238418579;
    float angles[3];
    IKImport_GetPlayerViewAngles(angles, true);
    const float viewYaw = angles[1];
    const bool inCover = IsPlayerInCover(ik);
    const float limit = inCover ? 15.0f : 30.0f;
    const float *const origin = ik->entityMatrix.m[3];
    float moved[3];
    bg_math::Vec3Sub(origin, ik->footOrigin, moved);
    if (bg_math::Vec3Length(moved) > 0.1000000014901161)
    {
        ik->footYaw = ik->stepYaw;
        ik->stepping = false;
        ik->footDelay = (float)((inCover ? 0.4000000059604645 : 0.1000000014901161) + 0.2000000029802322);
        Vec3Copy(origin, ik->footOrigin);
        *lerpTime = 0.2f;
        return false;
    }

    bool planted = true;
    const int32_t stance = ik->clientNum >= com_playerSlots ? 0 : (IsCrouching(ik) ? 2 : 1);
    const uint32_t cover = ikEntity.snapCoverFlags;
    if (ik->footStance == stance && (ik->footDelay != 0.0f || ik->footCoverFlags == (cover & coverMask)))
    {
        if (ik->footDelay != 0.0f)
        {
            bool arrived = false;
            if (ik->stepping)
            {
                // A wide turn makes faster steps.
                const float turned = std::fabs(bg_math::AngleSubtract(viewYaw, ik->footYaw));
                if (turned > limit)
                    *deltaTime = (float)((IK_Clamp01(((double)turned - limit) / 110.0) * 2.0 + 1.0) * *deltaTime);
                arrived = layer.lerp - (double)*deltaTime / *lerpTime <= 0.0;
            }
            if (arrived)
            {
                ik->plantedFeet[0] = ik->plantedFeetNext[0];
                ik->plantedFeet[1] = ik->plantedFeetNext[1];
                ik->footYaw = ik->stepYaw;
                ik->footDelay = 0.0f;
                Vec3Copy(origin, ik->footOrigin);
            }
            else
            {
                planted = false;
                ik->footDelay = (float)((double)ik->footDelay - *deltaTime);
                if (ik->footDelay > 0.0f)
                {
                    if (ik->stepping)
                        ik->stepYaw = viewYaw;
                }
                else
                {
                    ik->footDelay = 0.0f;
                    ik->footYaw = viewYaw;
                    Vec3Copy(origin, ik->footOrigin);
                    for (int32_t i = 0; i < 2; ++i)
                        IK_MatrixMultiply(ik->footTargets[i], ik->entityMatrix, &ik->plantedFeet[i]);
                }
            }
        }
    }
    else
    {
        // Another mode of the same cover: the feet stay. (0x1033579C)
        planted = cover & ik->footCoverFlags & COVER_IN_COVER
            && !(cover & (COVER_MODE_ENTER_COVER | COVER_MODE_EXIT_COVER));
        ik->footDelay = *lerpTime;
        ik->footStance = stance;
        ik->footCoverFlags = cover & coverMask;
        ik->stepping = false;
    }
    if (ik->footDelay != 0.0f || !planted || layer.lerp != 1.0f)
        return planted;
    if (IKImport_GetStance(ik) == IKSTANCE_COVER && !(cover & 0x740))
    {
        ik->footYaw = viewYaw;
        return planted;
    }
    const float turned = bg_math::AngleSubtract(viewYaw, ik->footYaw);
    if (turned >= -limit && turned <= limit * turnScale)
        return planted;
    ik->footDelay = *lerpTime;
    ik->stepping = false;
    ik->stepFoot = ik->layers[IKLAYER_CROUCH].enabled && turned >= 0.0f;
    return false;
}

// Whether the state of the player lets a layer work. jb_mp_s: the first part of 0x10337750
static bool IsLayerAllowed(const IKState *ik, IKLayerNames layer)
{
    struct LayerSet
    {
        bool active;
        std::initializer_list<int32_t> layers;
    };
    const uint32_t cover = ikEntity.coverFlags;
    const uint32_t eFlags = ikEntity.eFlags;
    const bool aimsFromCover = cover & 0x740;
    // The layers that still work in each of these states.
    const LayerSet sets[] = {
        { !aimsFromCover && cover & COVER_IN_COVER && !(cover & 0x6010), { 1, 8, 3, 4, 20, 34 } },
        { aimsFromCover, { 1, 20, 9, 23, 3, 4, 34, 10 } },
        { (eFlags & EF_TURRET_ACTIVE) != 0, { 1, 3, 5, 14 } },
        { (eFlags & EF_DEAD) != 0, {} },
        { (eFlags & EF_SCRIPTED_ANIM) != 0, { 20 } },
        { (eFlags & EF_TRAVERSING) != 0, { 25, 21 } },
        { (eFlags & 0x10) != 0, { 20 } },
        { eFlags & EF_SPRINTING && IKImport_IsExternalView(ik), {} },
    };
    const auto contains = [layer](const LayerSet &set) {
        return std::find(set.layers.begin(), set.layers.end(), (int32_t)layer) != set.layers.end();
    };
    if (layer == IKLAYER_HEAD_PITCH_COVER)
        return false;
    if (layer == IKLAYER_SCRIPTED_WEAPON || layer == IKLAYER_TRAVERSE_WEAPON)
        return std::any_of(std::begin(sets), std::end(sets), [&](const LayerSet &set) { return set.active && contains(set); });
    return std::all_of(std::begin(sets), std::end(sets), [&](const LayerSet &set) { return !set.active || contains(set); });
}

static bool IsReloadState(int32_t weaponstate)
{
    return weaponstate >= 7 && weaponstate <= 11;
}

// The weapon is down in a reload. jb_mp_s: 0x10337750, case 24
static bool IsWeaponDownForReload()
{
    const playerState_t *const ps = ikEntity.ps;
    if (!ps)
        return false;
    int32_t raiseTime = 200;
    if (ikEntity.weapDef && ikEntity.weapDef->unknown_9E4[0] != 0.0f)
        raiseTime = (int32_t)(ikEntity.weapDef->unknown_9E4[0] * 1000.0);
    const bool segmented = ps->weapon && BG_GetWeaponDef(ps->weapon)->bSegmentedReload;
    if (segmented && ps->weaponstate != 11)
        return IsReloadState(ps->weaponstate);
    return IsReloadState(ps->weaponstate) && ps->weaponTime > raiseTime;
}

// jb_mp_s: 0x10333260
static bool ApplyForegripStabilizer(IKState *ik)
{
    if (!IKImport_IsInCover() || !IK_IsBoneAnimated(ik, IKBONE_WEAPON))
        return false;
    const uint32_t mode = IKImport_GetCoverMode();
    if (mode & (COVER_MODE_ENTER_COVER | COVER_MODE_EXIT_COVER))
        return false;
    const bool smg = IKImport_IsWeaponClass(WEAPCLASS_SMG);
    if (!smg && !IKImport_IsWeaponClass(WEAPCLASS_PISTOL))
        return false;
    if (ik->foregripCoverMode != (int32_t)mode)
    {
        ik->foregripCoverMode = (int32_t)mode;
        return false;
    }
    if (!ik->haveForegrip)
        return false;
    // The left hand has to be near to where it holds these weapons, and not on its way.
    IKMatrix weapon, hand;
    IK_CalcWorldMatrix(ik, IKBONE_WEAPON, ik->current, &weapon);
    IK_CalcLocalMatrix(ik->handTargets[0], weapon, &hand);
    static constexpr float grips[2][3] = { { 1.9f, 0.0f, -1.4f }, { 13.3999996f, 0.0f, -0.15f } };
    float grip[3], delta[3];
    bg_math::Vec3Mad(hand.m[3], 4.0, hand.m[0], grip);
    bg_math::Vec3Sub(grip, grips[smg], delta);
    if (bg_math::Vec3Length(delta) > 2.0f)
        return false;
    bg_math::Vec3Sub(hand.m[3], ik->foregripOffset, delta);
    return bg_math::Vec3Length(delta) <= 1.600000023841858;
}

// jb_mp_s: 0x10330970
static bool IsLeftHandOnGun(const IKState *ik)
{
    const int32_t entityNum = ik->obj->entnum - 1;
    if ((uint32_t)entityNum > 1023)
        return false;
    if (ikv.ik_right_hand_lerp_test.enabled)
        return ik->time % 3000 < 1500;
    if (!(entityNum >= com_playerSlots ? ikv.ik_enable_ai_hand : ikv.ik_enable_player_hand).enabled)
        return false;
    uint8_t index = ik->obj->models[0]->numBones;
    return DObjGetBoneIndex(ik->obj, s_miscBoneStrings[IKMISCBONE_RIGHT_HAND], &index);
}

static bool IsOnTraversal(int32_t type, float *amount)
{
    const playerState_t *const ps = ikEntity.ps;
    if (!ikEntity.isViewer || !ps || !(ps->pm_flags & PMF_TRAVERSING) || ps->travState.type != type
        || ps->travState.anim != 2)
        return false;
    // Fades out to the sides.
    const float side = std::bit_cast<float>(ps->travState.anonymous[0]);
    const float middle = (float)(1.0 - std::fabs(side) / 22.0);
    *amount = IK_Pow(middle < 0.009999999776482582 ? 0.0099999998 : std::min(middle, 1.0f), 0.5);
    return true;
}

// Fades a layer in or out and returns how much of it is to be seen. jb_mp_s: 0x10337750
float IKImport_GetLayerLerp(IKState *ik, IKLayerNames layer, float fadeTime)
{
    ikLerpInfo_t *const info = &ik->layers[layer];
    float deltaTime = (float)((ik->time - info->lastTime) * 0.001000000047497451);
    info->lastTime = ik->time;
    if (deltaTime == 0.0f)
        return info->lerp;

    const uint32_t cover = ikEntity.coverFlags;
    const bool aimsFromCover = cover & 0x740;
    const bool external = IKImport_IsExternalView(ik);
    const IKStance stance = IKImport_GetStance(ik);
    bool on = IsLayerAllowed(ik, layer);
    float full = 1.0f;
    switch (layer)
    {
    case IKLAYER_TEST_HANDS:
        on = false;
        break;
    case IKLAYER_COVER_FOREGRIP:
        if (!IK_IsCalcBone(ik, IKBONE_L_WRIST))
            return info->lerp;
        if (!on || IKImport_IsServer(ik) || !ikEntity.isViewer || !ApplyForegripStabilizer(ik))
        {
            on = false;
            ik->haveForegrip = false;
            ik->foregripTime = ik->time + 400;
        }
        else
        {
            on = ik->foregripTime <= ik->time;
        }
        break;
    case IKLAYER_LEFT_HAND_ON_GUN:
    {
        IKMatrix tag;
        on = on && IsLeftHandOnGun(ik) && IKImport_GetWeaponTagMat(ik, IKMISCBONE_RIGHT_HAND, &tag);
        break;
    }
    case IKLAYER_WEAPON_OFFSET:
        if (!on && aimsFromCover)
            on = IsRevolver();
        break;
    case 11:
        on = on && (IKImport_IsServer(ik) || !external);
        break;
    case IKLAYER_CROUCH_POSE:
        if (cover & COVER_MODE_EXIT_COVER)
            fadeTime = 0.0f;
        break;
    case IKLAYER_CROUCH:
        on = stance == IKSTANCE_CROUCH;
        if (cover & COVER_MODE_EXIT_COVER)
        {
            fadeTime = 0.0f;
            on = IsCrouching(ik);
        }
        break;
    case IKLAYER_ALIGN:
        if (cover & (COVER_MODE_DASH_FINISH | COVER_MODE_DASH_RECOVER))
            on = false;
        else if (on && cover & COVER_MODE_DASH)
            fadeTime = 0.5f;
        break;
    case IKLAYER_MOVEMENT_EFFECTS:
        on = on && ikEntity.isViewer && !external;
        break;
    case IKLAYER_COVER_AIM:
        on = aimsFromCover && !(cover & COVER_MODE_AIM_LOW_COVER);
        break;
    case IKLAYER_LOW_COVER_AIM:
        on = cover & COVER_MODE_AIM_LOW_COVER;
        break;
    case IKLAYER_LOW_COVER_AIM_SIDE:
        on = cover & 0x10000000;
        break;
    case IKLAYER_SCRIPTED_WEAPON:
    case IKLAYER_TRAVERSE_WEAPON:
        if (on)
            fadeTime = 0.0f;
        break;
    case IKLAYER_GUN_DROP_WALL:
        on = on && CheckGunDropWall(ik);
        break;
    case IKLAYER_FOOT_PLANT:
        if (!on || IKImport_IsServer(ik) || cover & 0xF000)
        {
            on = false;
            fadeTime = std::min(fadeTime, 0.2f);
        }
        else
        {
            on = GetFootPlantStatus(ik, *info, &fadeTime, &deltaTime);
            if (on)
                fadeTime = 0.2f;
        }
        break;
    case IKLAYER_RELOAD:
        on = IsWeaponDownForReload();
        break;
    case IKLAYER_LEFT_ARM_ORIENT:
    case IKLAYER_STRAIGHTEN_WRIST:
        if ((layer == IKLAYER_STRAIGHTEN_WRIST || !(ikEntity.eFlags & EF_TRAVERSING)) && external
            && !ikv.ik_wrist_enable_tweaks.enabled)
            on = false;
        if (stance == IKSTANCE_COVER)
            on = false;
        break;
    case IKLAYER_HEAD_PITCH_CROUCHED:
        on = stance == IKSTANCE_COVER && IsCrouching(ik);
        break;
    case IKLAYER_COVER_DROP_WALL:
        on = (aimsFromCover || (cover & COVER_IN_COVER && !(cover & 0x6010))) && CheckGunDropWall(ik);
        break;
    case 29:
        on = cover & COVER_MODE_DASH && cover & 0x10000000 && ikEntity.layerCoverFlags & 0x1E0;
        break;
    case 30:
        on = on && !external;
        break;
    case IKLAYER_SPRINT_WEAPON:
        on = on && ikEntity.ps && ikEntity.ps->pm_flags & PMF_SPRINTING;
        break;
    case IKLAYER_PIPE:
        on = IsOnTraversal(TRAV_PIPE, &full);
        break;
    case IKLAYER_LADDER:
        on = IsOnTraversal(TRAV_LADDER, &full);
        break;
    case IKLAYER_COVER_DUCK:
        on = on && cover & COVER_IN_COVER && cover & COVER_MUST_DUCK && cover & 0xE0 && !(cover & COVER_MODE_MOVE_AIM);
        break;
    default:
        break;
    }
    // A scene animation plays the player.
    if (DObjHasPlayer(ik->obj) && DObjIsSceneAnim(ik->obj))
    {
        on = false;
        fadeTime = std::min(fadeTime, 0.2f);
    }
    if (!ikv.ik_enable.enabled)
        on = false;
    if (fadeTime == 0.0f)
    {
        info->lerp = on ? full : 0.0f;
    }
    else
    {
        const double step = (double)deltaTime / fadeTime;
        const float lerp = (float)(on ? step + info->lerp : info->lerp - step);
        info->lerp = lerp <= 0.0f ? 0.0f : std::min(lerp, full);
    }
    info->enabled = on;
    return info->lerp;
}

// ---- the weapon ----

// The three weights are those of the DLL's floats: a + (b - a) * fraction. jb_mp_s: 0x10338450
float IKImport_GetWeaponOffset(IKState *ik, float *offset, float *angles)
{
    const WeaponDef *const weapDef = ikEntity.weapDef;
    bg_math::Vec3Clear(offset);
    bg_math::Vec3Clear(angles);
    if (IKImport_IsInCover() && !IsRevolver())
        return 0.0f;
    const bool external = !ikv.ik_wrist_enable_tweaks.enabled && IKImport_IsExternalView(ik);
    const float ads = ikEntity.adsFrac;
    const float reload = IKImport_GetLayerLerp(ik, IKLAYER_RELOAD, 0.2f);
    if (!weapDef)
        return 0.0f;
    const auto blend = [&](const float *hip, const float *sight, const float *outside, const float *reloading, float *out) {
        if (external)
        {
            bg_math::Vec3Scale(outside, ads, out);
            return;
        }
        bg_math::Vec3Lerp(hip, sight, ads, out);
        if (reload > 0.0f)
            bg_math::Vec3Lerp(out, reloading, reload, out);
    };
    if (ikv.ik_weapon_offset_enable.enabled)
    {
        blend(ikv.ik_weapon_offset_vec.vector, ikv.ik_weapon_offset_ads_vec.vector,
            ikv.ik_weapon_offset_ads_3rd_vec.vector, ikv.ik_weapon_offset_reload_vec.vector, offset);
        blend(ikv.ik_weapon_offset_ang.vector, ikv.ik_weapon_offset_ads_ang.vector,
            ikv.ik_weapon_offset_ads_3rd_ang.vector, ikv.ik_weapon_offset_reload_ang.vector, angles);
    }
    else
    {
        blend(weapDef->ikWeaponOffset, weapDef->ikWeaponOffsetAds, weapDef->ikWeaponOffsetAds3rd,
            weapDef->ikWeaponOffsetReload, offset);
        blend(weapDef->ikWeaponOffsetAng, weapDef->ikWeaponOffsetAdsAng, weapDef->ikWeaponOffsetAds3rdAng,
            weapDef->ikWeaponOffsetReloadAng, angles);
    }
    if (IKImport_IsInCover())
        bg_math::Vec3Clear(offset);
    return 1.0f;
}

// jb_mp_s: 0x10330F10
void IKImport_GetWeaponDropWallVec(float *offset)
{
    const WeaponDef *const weapDef = ikEntity.weapDef;
    Vec3Set(offset, 0.0f, 0.0f, 0.0f);
    if (!weapDef)
        return;
    const float *const own = weapDef->ikWeaponDropWallOffset;
    if (ikv.ik_weapon_drop_wall_offset_enable.enabled)
        Vec3Copy(ikv.ik_weapon_drop_wall_offset.vector, offset);
    else if (ikEntity.externalView || (own[0] == 0.0f && own[1] == 0.0f && own[2] == 0.0f))
        Vec3Set(offset, -8.0f, 0.0f, -2.0f);
    else
        Vec3Copy(own, offset);
}

// jb_mp_s: 0x103391A0. The DLL also writes the values of the weapon into the dvars when ik_recoil_override goes on.
bool IKImport_GetRecoilData(ikRecoilData_t *data)
{
    const WeaponDef *const weapDef = ikEntity.weapDef;
    const float ads = ikEntity.adsFrac;
    const auto blend = [ads](float hip, float sight) { return (float)((1.0 - ads) * hip + (double)sight * ads); };
    if (ikv.ik_recoil_override.enabled)
    {
        data->force = blend(ikv.ik_recoil_hip_force.value, ikv.ik_recoil_ads_force.value);
        data->forceDecel = blend(ikv.ik_recoil_hip_force_decel.value, ikv.ik_recoil_ads_force_decel.value);
        data->returnBaseRate = blend(ikv.ik_recoil_hip_return_base_rate.value, ikv.ik_recoil_ads_return_base_rate.value);
        data->returnMaxRate = blend(ikv.ik_recoil_hip_return_max_rate.value, ikv.ik_recoil_ads_return_max_rate.value);
        data->angularCap = blend(ikv.ik_recoil_hip_angular_cap.value, ikv.ik_recoil_ads_angular_cap.value);
        return true;
    }
    if (!weapDef)
        return false;
    data->force = blend(weapDef->ikRecoilHipForce, weapDef->ikRecoilAdsForce);
    data->forceDecel = blend(weapDef->ikRecoilHipForceDecel, weapDef->ikRecoilAdsForceDecel);
    data->returnBaseRate = blend(weapDef->ikRecoilHipReturnBaseRate, weapDef->ikRecoilAdsReturnBaseRate);
    data->returnMaxRate = blend(weapDef->ikRecoilHipReturnMaxRate, weapDef->ikRecoilAdsReturnMaxRate);
    data->angularCap = blend(weapDef->ikRecoilHipAngularCap, weapDef->ikRecoilAdsAngularCap);
    return true;
}

// jb_mp_s: 0x10338BA0. As above, the DLL fills the dvars from the weapon when ik_wrist_enable_tweaks goes on.
bool IKImport_GetWristStraightenData(ikWristData_t *left, ikWristData_t *right)
{
    const auto set = [](ikWristStraightenData_t *data, const float *clavicle, const float *shoulder, float twist) {
        Vec3Copy(clavicle, data->clavicle);
        Vec3Copy(shoulder, data->shoulder);
        data->twist = twist;
    };
#define IK_WRIST_FROM_DVARS(side, part, name) \
    set(&side->part, ikv.ik_wrist_##side##_clavicle_rot_##name.vector, ikv.ik_wrist_##side##_shoulder_rot_##name.vector, \
        ikv.ik_wrist_##side##_twist_rot_##name.value);
#define IK_WRIST_FROM_WEAPON(side, part, Side, Name) \
    set(&side->part, weapDef->ikWrist##Side##ClavicleRot##Name, weapDef->ikWrist##Side##ShoulderRot##Name, \
        weapDef->ikWrist##Side##TwistRot##Name);
    if (ikv.ik_wrist_enable_tweaks.enabled)
    {
        IK_WRIST_FROM_DVARS(left, up, up)
        IK_WRIST_FROM_DVARS(left, mid, mid)
        IK_WRIST_FROM_DVARS(left, down, dn)
        IK_WRIST_FROM_DVARS(right, up, up)
        IK_WRIST_FROM_DVARS(right, mid, mid)
        IK_WRIST_FROM_DVARS(right, down, dn)
        return true;
    }
    const WeaponDef *const weapDef = ikEntity.weapDef;
    if (!weapDef)
        return false;
    IK_WRIST_FROM_WEAPON(left, up, Left, Up)
    IK_WRIST_FROM_WEAPON(left, mid, Left, Mid)
    IK_WRIST_FROM_WEAPON(left, down, Left, Dn)
    IK_WRIST_FROM_WEAPON(right, up, Right, Up)
    IK_WRIST_FROM_WEAPON(right, mid, Right, Mid)
    IK_WRIST_FROM_WEAPON(right, down, Right, Dn)
#undef IK_WRIST_FROM_DVARS
#undef IK_WRIST_FROM_WEAPON
    return true;
}

// ---- the body ----

// jb_mp_s: 0x103359A0
void IKImport_GetPelvisPitchOffset(const IKState *ik, float *offset)
{
    const float pitch = ikEntity.viewAngles[0];
    const bool down = pitch >= 0.0f;
    const BGDvar &stand = down ? ikv.ik_pelvis_stand_pitch_down_offset : ikv.ik_pelvis_stand_pitch_up_offset;
    const BGDvar &crouch = down ? ikv.ik_pelvis_crouch_pitch_down_offset : ikv.ik_pelvis_crouch_pitch_up_offset;
    bg_math::Vec3Lerp(stand.vector, crouch.vector, ik->layers[IKLAYER_CROUCH].lerp, offset);
    bg_math::Vec3Scale(offset, IK_Pow(std::fabs(pitch) / 90.0, 2.0), offset);
}

// The bob and the sway. jb_mp_s: 0x10335AC0. The DLL's angles are left out: nobody uses them.
bool IKImport_GetMovementEffects(IKState *ik, float *pelvisOffset, float *weaponOffset)
{
    if (ik->clientNum >= com_playerSlots || ikEntity.pmType == PM_NOCLIP)
        return false;
    ikMovement_t *const movement = &ik->movement;
    const int32_t frametime = ik->time - movement->lastTime;
    movement->lastTime = ik->time;
    float viewAngles[3];
    IKImport_GetPlayerViewAngles(viewAngles, true);
    BG_BobSway_Update_Sway(ikEntity.ci, viewAngles, frametime, ikEntity.adsFrac, movement->lastViewAngles,
        movement->swayAngles, movement->swayOffset);
    BG_BobSway_GetBob(ikEntity.ci, ikEntity.viewPersBond, movement->bob);
    // SUQOS: DEVIATION - Client mod: pm_airborneBobScale, for the player in front of this screen
    if (ikEntity.isViewer && ikEntity.ps && ikEntity.pmType == PM_NORMAL &&
        ikEntity.ps->groundEntityNum == ENTITYNUM_NONE && (ikEntity.ps->pm_flags & PMF_TRAVERSING) == 0)
        bg_math::Vec3Scale(movement->bob, bgv.pm_airborneBobScale.value, movement->bob);
    const bool external = IKImport_IsExternalView(ik);
    const bool outside = !IKImport_IsServer(ik) && external;
    bg_math::Vec3Scale(movement->bob, (outside ? ikv.ik_bob_pelvis_scale_3rd : ikv.ik_bob_pelvis_scale_1st).value,
        pelvisOffset);
    if (external)
    {
        bg_math::Vec3Scale(movement->bob, ikv.ik_bob_weapon_scale_3rd.value, weaponOffset);
    }
    else
    {
        bg_math::Vec3Scale(movement->bob, ikv.ik_bob_weapon_scale_1st.value, weaponOffset);
        bg_math::Vec3Add(weaponOffset, movement->swayOffset, weaponOffset);
    }
    return true;
}

// ---- the ground ----

// jb_mp_s: 0x10330200
bool IKImport_IsTerrainEnabled(const IKState *ik)
{
    const int32_t entityNum = ik->obj->entnum - 1;
    if ((uint32_t)entityNum > 1023)
        return false;
    return (entityNum >= com_playerSlots ? ikv.ik_enable_ai_terrain : ikv.ik_enable_player_terrain).enabled;
}

// Slow enough and on the ground for some time. jb_mp_s: 0x103334A0
bool IKImport_IsOnGround(IKState *ik)
{
    if ((uint32_t)(ik->obj->entnum - 1) > 1023)
        return false;
    const float *const velocity = ikEntity.velocity;
    if (velocity[2] > 80.0f || bg_math::Vec2Length(velocity) > 120.0f)
        return false;
    const bool onGround = ikEntity.groundEntityNum != ENTITYNUM_NONE;
    const auto wasOnGround = [&] {
        if (onGround)
            ik->onGroundTime = ik->time;
        else if (ik->onGroundTime < ik->time - 100)
            return false;
        return true;
    };
    const auto isLongEnough = [&] { return onGround || ik->noGroundEndTime <= ik->time - 200; };
    if (IKImport_IsServer(ik))
    {
        return !ikEntity.dead && !(ikEntity.stateCoverFlags & 0xF000) && ikEntity.pmType != PM_NOCLIP && wasOnGround()
            && isLongEnough();
    }
    return ikEntity.hasEntity && wasOnGround() && !ikEntity.dead && isLongEnough()
        && !(ikEntity.snapCoverFlags & 0xF000) && !(ikEntity.isViewer && ikEntity.pmType == PM_NOCLIP);
}

} // namespace qos
