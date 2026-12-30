// The skeleton of an object: local rotations from the animations, then the matrices in the space of the object.

#include "anim_player.h"
#include "dobj.h"
#include "xanim_math.h"
#include "xmodel.h"

#include <cassert>

namespace qos
{

using namespace anim_math;

DObjSkelHooks g_dobjSkelHooks;

// Rotates and moves a point from the space of a bone into that of the object.
static void MatrixTransformVectorQuatTransEquals(const DObjAnimMat *mat, float *trans)
{
    float axis[3][3], rotated[3];
    ConvertQuatToMat(mat->quat, mat->transWeight, axis);
    MatrixTransformVector(trans, axis, rotated);
    Vec3Add(rotated, mat->trans, trans);
}

// From here on transWeight is 2 / the squared length of quat, for ConvertQuatToMat.
static void DObjSetQuatScale(DObjAnimMat *mat)
{
    const float lengthSq = Vec4LengthSq(mat->quat);
    if (lengthSq == 0.0f)
    {
        mat->quat[3] = 1.0f;
        mat->transWeight = 2.0f;
    }
    else
    {
        mat->transWeight = 2.0f / lengthSq;
    }
}

static void DObjGetModelQuat(const XModel *model, int32_t bone, DObjAnimMat *mat, bool setTransWeight)
{
    const int32_t child = bone - model->numRootBones;
    if (child < 0)
    {
        QuatSetIdentity(mat->quat);
    }
    else
    {
        for (int32_t i = 0; i < 4; ++i)
            mat->quat[i] = model->quats[child][i] * SHORT_TO_QUAT;
    }
    Vec3Clear(mat->trans);
    if (setTransWeight)
        mat->transWeight = 0.0f;
}

// jb_mp_s: 0x10344BE0
static void DObjCalcTreeAnim(DObj_s *obj, const uint32_t *partBits)
{
    DSkel *skel = &obj->skel;
    uint32_t done[DOBJ_MAX_PART_BITS]; // bones that are not to be touched
    bool finished = true;
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
    {
        done[i] = skel->partBits.anim[i] | ~partBits[i];
        finished = finished && done[i] == ~0u;
    }
    if (finished)
        return;
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
        skel->partBits.anim[i] |= partBits[i];

    if (obj->tree && obj->tree->children)
    {
        static thread_local XAnimCalcAnimInfo animInfo;
        memcpy(animInfo.ignorePartBits, done, sizeof(done));
        memset(animInfo.animPartBits, 0, sizeof(animInfo.animPartBits));
        PartBits_Set(animInfo.ignorePartBits, PART_NOT_IN_MODEL);
        XAnimCalc(obj, &g_xAnimInfo[obj->tree->children], 1.0f, true, false, &animInfo, 0, skel->mat);
        // What no animation moves gets the pose of the model.
        for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
            done[i] |= animInfo.animPartBits[i];
    }

    int32_t bone = 0;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        const XModel *model = obj->models[m];
        for (int32_t i = 0; i < model->numBones; ++i, ++bone)
        {
            if (!PartBits_Test(done, bone))
                DObjGetModelQuat(model, i, &skel->mat[bone], true);
        }
    }
}

void DObjCalcAnim(DObj_s *obj, const uint32_t *partBits)
{
    if (DObjHasPlayer(obj))
        obj->player->player->GetPose(obj, partBits);
    else
        DObjCalcTreeAnim(obj, partBits);
}

// jb_mp_s: 0x1033B130
static const uint8_t *CalcSkelDuplicateBones(const XModel *model, DObjAnimMat *mat, int32_t minBoneIndex,
                                             const uint8_t *pos)
{
    const uint32_t maxBoneIndex = (uint32_t)minBoneIndex + model->numBones;
    // The 0 at the end is larger than every bone.
    for (; (uint32_t)(pos[0] - 1) < maxBoneIndex; pos += 2)
        mat[pos[0] - 1] = mat[pos[1] - 1];
    return pos;
}

// Turns a bone with its parent. control: its rotation is in the space of the object already.
static void DObjApplyParentQuat(const DObjAnimMat *rootMat, const DObjAnimMat *parentMat, bool control,
                                DObjAnimMat *childMat)
{
    float quat[4], result[4];
    if (control)
    {
        // The parent seen from the root, then the control, then the root.
        QuatMultiplyInverse(rootMat->quat, parentMat->quat, quat);
        QuatMultiply(quat, childMat->quat, result);
        QuatMultiply(result, rootMat->quat, childMat->quat);
    }
    else
    {
        QuatMultiply(childMat->quat, parentMat->quat, result);
        memcpy(childMat->quat, result, sizeof(result));
    }
    DObjSetQuatScale(childMat);
}

static void DObjClearBit(uint32_t *bits, uint32_t bone)
{
    bits[bone >> 5] &= ~(HIGH_BIT >> (bone & 31));
}

// jb_mp_s: 0x1033B3A0 (without a parent), 0x1033BF00 (with one)
static void CalcSkelRootBones(const XModel *model, DObjAnimMat *mat, int32_t minBoneIndex, uint8_t modelParent,
                              uint32_t *calcPartBits, const uint32_t *controlPartBits)
{
    for (int32_t bone = minBoneIndex; bone < minBoneIndex + model->numRootBones; ++bone)
    {
        if (!PartBits_Test(calcPartBits, bone))
            continue;
        DObjClearBit(calcPartBits, bone);
        if (modelParent == NO_BONEINDEX)
        {
            DObjSetQuatScale(&mat[bone]);
            continue;
        }
        DObjApplyParentQuat(mat, &mat[modelParent], PartBits_Test(controlPartBits, bone), &mat[bone]);
        MatrixTransformVectorQuatTransEquals(&mat[modelParent], mat[bone].trans);
    }
}

// jb_mp_s: 0x1033B500
static void CalcSkelNonRootBones(const XModel *model, DObjAnimMat *mat, int32_t minBoneIndex, uint32_t *calcPartBits,
                                 const uint32_t *controlPartBits)
{
    const int32_t count = model->numBones - model->numRootBones;
    for (int32_t child = 0; child < count; ++child)
    {
        const int32_t bone = minBoneIndex + child;
        if (!PartBits_Test(calcPartBits, bone))
            continue;
        DObjClearBit(calcPartBits, bone);
        DObjAnimMat *childMat = &mat[bone];
        const DObjAnimMat *parentMat = childMat - model->parentList[child];
        DObjApplyParentQuat(mat, parentMat, PartBits_Test(controlPartBits, bone), childMat);
        Vec3Add(childMat->trans, XModelGetLocalTrans(model, child), childMat->trans);
        MatrixTransformVectorQuatTransEquals(parentMat, childMat->trans);
    }
}

// The bones of all models in order. obj is only given for a real skeleton, which can have IK between its models.
// jb_mp_s: 0x1033CA80, 0x1033C870
static void DObjCalcSkelMatrices(const DObj_s *obj, DObj_s *ikObj, DObjAnimMat *mat, uint32_t *calcPartBits,
                                 const uint32_t *controlPartBits)
{
    uint32_t firstCalcPartBits[DOBJ_MAX_PART_BITS];
    memcpy(firstCalcPartBits, calcPartBits, sizeof(firstCalcPartBits));
    const uint8_t *modelParents = DObjGetModelParents(obj);
    const uint8_t *pos = DObjGetDuplicateParts(obj)->pairs;
    int32_t boneIndex = 0;
    for (int32_t i = 0; i < obj->numModels; ++i)
    {
        const XModel *model = obj->models[i];
        pos = CalcSkelDuplicateBones(model, mat, boneIndex, pos);
        CalcSkelRootBones(model, mat, boneIndex, modelParents[i], calcPartBits, controlPartBits);

        // Inverse kinematics works on the first model: before its other bones, when no control moves them and the
        // hands follow the weapon, otherwise after them.
        const bool hasIK = i == 0 && ikObj && g_dobjSkelHooks.isIKEntity && g_dobjSkelHooks.isIKEntity(ikObj);
        bool processed = false;
        if (hasIK && g_dobjSkelHooks.isOptimized && g_dobjSkelHooks.isOptimized())
        {
            // No control on a bone of the first model.
            const uint32_t numBones = model->numBones;
            const uint32_t lastWord = numBones >> 5;
            bool hasControl = false;
            for (uint32_t word = 0; word < lastWord; ++word)
                hasControl = hasControl || controlPartBits[word] != 0;
            // The DLL compares the last word as a number, which also counts the first bone after the model.
            hasControl = hasControl || (lastWord < (uint32_t)DOBJ_MAX_PART_BITS &&
                                        controlPartBits[lastWord] >= (HIGH_BIT >> (numBones & 31)));
            if (!hasControl)
            {
                g_dobjSkelHooks.process(ikObj, true, firstCalcPartBits);
                processed = true;
            }
        }
        CalcSkelNonRootBones(model, mat, boneIndex + model->numRootBones, calcPartBits, controlPartBits);
        if (hasIK && !processed)
            g_dobjSkelHooks.process(ikObj, false, firstCalcPartBits);
        boneIndex += model->numBones;
    }
}

// jb_mp_s: 0x1033CC60
void DObjCalcSkel(DObj_s *obj, const uint32_t *partBits)
{
    DSkel *skel = &obj->skel;
    assert(skel->mat);
    uint32_t ignorePartBits[DOBJ_MAX_PART_BITS];
    bool finished = true;
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
    {
        ignorePartBits[i] = skel->partBits.skel[i] | ~partBits[i];
        finished = finished && ignorePartBits[i] == ~0u;
    }
    if (finished)
        return;

    const bool hadRoot = PartBits_Test(skel->partBits.anim, 0);
    DObjCalcAnim(obj, partBits);

    if (!hadRoot && DObjHasPlayer(obj) && DObjHasOffset(obj))
    {
        // The player's root bone is where the entity was when it started; bring it to where the entity is.
        // As in the DLL, transWeight is still the weight of the translation here (1) and not yet 2 / length squared.
        DObjAnimMat *root = skel->mat;
        float offsetAxis[3][3], axis[3][3], result[3][3], trans[3];
        AnglesToAxis(obj->offsetAngles, offsetAxis);
        ConvertQuatToMat(root->quat, root->transWeight, axis);
        MatrixMultiply(axis, offsetAxis, result);
        MatrixTransformVector(root->trans, offsetAxis, trans);
        Vec3Add(trans, obj->offsetTrans, root->trans);
        AxisToQuat(result, root->quat);
    }

    const DObjDuplicateParts *duplicateParts = DObjGetDuplicateParts(obj);
    uint32_t calcPartBits[DOBJ_MAX_PART_BITS];
    // jb_mp_s: 0x1033B1A0
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
    {
        skel->partBits.skel[i] |= partBits[i];
        calcPartBits[i] = ~(duplicateParts->partBits[i] | ignorePartBits[i]);
    }
    DObjCalcSkelMatrices(obj, obj, skel->mat, calcPartBits, skel->partBits.control);
}

// The local pose of the models without animations. Root bones are always set.
// jb_mp_s: 0x1033B240
void DObjCalcBaseAnim(const DObj_s *obj, DObjAnimMat *mat, const uint32_t *partBits)
{
    int32_t bone = 0;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        const XModel *model = obj->models[m];
        for (int32_t i = 0; i < model->numBones; ++i, ++bone)
        {
            if (i < model->numRootBones || PartBits_Test(partBits, bone))
                DObjGetModelQuat(model, i, &mat[bone], false);
        }
    }
}

// jb_mp_s: 0x1033C870
void DObjCalcBaseSkel(const DObj_s *obj, DObjAnimMat *mat, const uint32_t *partBits)
{
    DObjCalcBaseAnim(obj, mat, partBits);
    const DObjDuplicateParts *duplicateParts = DObjGetDuplicateParts(obj);
    uint32_t calcPartBits[DOBJ_MAX_PART_BITS];
    const uint32_t controlPartBits[DOBJ_MAX_PART_BITS] = {};
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
        calcPartBits[i] = partBits[i] & ~duplicateParts->partBits[i];
    DObjCalcSkelMatrices(obj, nullptr, mat, calcPartBits, controlPartBits);
}

// ---- what the owner puts in ----

// jb_mp_s: 0x10345150
void DObjCreateSkel(DObj_s *obj, DObjAnimMat *mat, int32_t timeStamp)
{
    obj->skel.mat = mat;
    obj->skel.timeStamp = timeStamp;
}

void DObjClearSkel(DObj_s *obj)
{
    memset(&obj->skel.partBits, 0, sizeof(obj->skel.partBits));
}

void DObjSkelClear(DObj_s *obj)
{
    memset(&obj->skel, 0, sizeof(obj->skel));
}

// jb_mp_s: 0x104295D0 has this inlined
bool DObjSkelAreBonesUpToDate(const DObj_s *obj, const uint32_t *partBits)
{
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
    {
        if (partBits[i] & ~obj->skel.partBits.skel[i])
            return false;
    }
    return true;
}

// jb_mp_s: 0x10345170
void DObjSkelSetSkel(DObj_s *obj, const uint32_t *partBits)
{
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
    {
        obj->skel.partBits.skel[i] |= partBits[i];
        obj->skel.partBits.anim[i] |= partBits[i];
    }
}

// True when the bone is wanted and nobody has set it. It counts as set afterwards.
bool DObjSetRotTransIndex(DObj_s *obj, const uint32_t *partBits, int32_t boneIndex)
{
    if (!PartBits_Test(partBits, boneIndex) || PartBits_Test(obj->skel.partBits.anim, boneIndex))
        return false;
    PartBits_Set(obj->skel.partBits.anim, boneIndex);
    return true;
}

// Wii: 0x98018
bool DObjSetSkelRotTransIndex(DObj_s *obj, const uint32_t *partBits, int32_t boneIndex)
{
    if (!PartBits_Test(partBits, boneIndex))
        return true;
    if (PartBits_Test(obj->skel.partBits.anim, boneIndex))
        return false;
    PartBits_Set(obj->skel.partBits.anim, boneIndex);
    PartBits_Set(obj->skel.partBits.skel, boneIndex);
    return true;
}

// local: the rotation is relative to the parent, like that of an animation.
// jb_mp_s: 0x10345230
bool DObjSetControlRotTransIndex(DObj_s *obj, const uint32_t *partBits, int32_t boneIndex, bool local)
{
    if (!DObjSetRotTransIndex(obj, partBits, boneIndex))
        return false;
    if (!local)
        PartBits_Set(obj->skel.partBits.control, boneIndex);
    return true;
}

// jb_mp_s: 0x103458A0
static void DObjSetLocalTagInternal(DObj_s *obj, const float *trans, const float *angles, uint32_t boneIndex)
{
    if (!obj->skel.mat)
        return;
    DObjAnimMat *mat = &obj->skel.mat[boneIndex];
    if (angles)
        AnglesToQuat(angles, mat->quat);
    else
        QuatSetIdentity(mat->quat);
    mat->transWeight = 0.0f;
    Vec3Copy(trans, mat->trans);
}

// jb_mp_s: 0x10345900
void DObjSetLocalTag(DObj_s *obj, const uint32_t *partBits, uint32_t boneIndex, const float *trans,
                     const float *angles)
{
    if (boneIndex < 254 && DObjSetRotTransIndex(obj, partBits, (int32_t)boneIndex))
        DObjSetLocalTagInternal(obj, trans, angles, boneIndex);
}

// jb_mp_s: 0x103459C0
void DObjSetControlTagAngles(DObj_s *obj, const uint32_t *partBits, uint32_t boneIndex, const float *angles,
                             const float *trans)
{
    static constexpr float noTrans[3] = {0.0f, 0.0f, 0.0f};
    if (boneIndex < 254 && DObjSetControlRotTransIndex(obj, partBits, (int32_t)boneIndex, false))
        DObjSetLocalTagInternal(obj, trans ? trans : noTrans, angles, boneIndex);
}

// jb_mp_s: 0x10345840 (the matrix); its callers test the bits as in 0x103459C0
void DObjSetControlTagQuat(DObj_s *obj, const uint32_t *partBits, uint32_t boneIndex, const float *quat)
{
    if (boneIndex >= 254 || !DObjSetControlRotTransIndex(obj, partBits, (int32_t)boneIndex, false) || !obj->skel.mat)
        return;
    DObjAnimMat *mat = &obj->skel.mat[boneIndex];
    if (quat)
        memcpy(mat->quat, quat, sizeof(mat->quat));
    else
        QuatSetIdentity(mat->quat);
    mat->transWeight = 0.0f;
    Vec3Clear(mat->trans);
}

// ---- for the renderer ----

void DObjSkelMat_FromAnimMat(const DObjAnimMat *baseMat, const DObjAnimMat *boneMat, DObjSkelMat *out)
{
    float baseAxis[3][3], boneAxis[3][3];
    ConvertQuatToMat(baseMat->quat, baseMat->transWeight, baseAxis);
    ConvertQuatToMat(boneMat->quat, boneMat->transWeight, boneAxis);
    // inverse(base) * bone
    for (int32_t row = 0; row < 3; ++row)
    {
        for (int32_t column = 0; column < 3; ++column)
            out->axis[row][column] = baseAxis[0][row] * boneAxis[0][column] + baseAxis[1][row] * boneAxis[1][column] +
                                     baseAxis[2][row] * boneAxis[2][column];
        out->axis[row][3] = 0.0f;
    }
    float inverseOrigin[3], origin[3];
    MatrixTransposeTransformVector(baseMat->trans, baseAxis, inverseOrigin);
    Vec3Scale(inverseOrigin, -1.0f, inverseOrigin);
    // inverseOrigin is in the space of the bone.
    MatrixTransformVector(inverseOrigin, boneAxis, origin);
    Vec3Add(origin, boneMat->trans, out->origin);
    out->origin[3] = 1.0f;
}

void DObjGetSkelMats(const DObj_s *obj, const uint32_t *partBits, DObjSkelMat *skelMats)
{
    int32_t bone = 0;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        const XModel *model = obj->models[m];
        for (int32_t i = 0; i < model->numBones; ++i, ++bone)
        {
            if (PartBits_Test(partBits, bone))
                DObjSkelMat_FromAnimMat(&model->baseMat[i], &obj->skel.mat[bone], &skelMats[bone]);
        }
    }
}

// jb_mp_s: 0x10345390
int32_t DObjGetSurfaces(const DObj_s *obj, uint32_t *partBits, const int8_t *lods)
{
    memset(partBits, 0, DOBJ_MAX_PART_BITS * sizeof(uint32_t));
    int32_t surfaceCount = 0;
    int32_t boneIndex = 0;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        const XModel *model = obj->models[m];
        if (lods[m] >= 0)
        {
            const XModelLodInfo *lod = &model->lodInfo[lods[m]];
            surfaceCount += lod->numsurfs;
            // Moves the bits of the model up to its first bone.
            const int32_t words = boneIndex >> 5;
            const int32_t shift = boneIndex & 31;
            for (int32_t i = words; i < DOBJ_MAX_PART_BITS; ++i)
            {
                partBits[i] |= lod->partBits[i - words] >> shift;
                if (shift && i > words)
                    partBits[i] |= lod->partBits[i - words - 1] << (32 - shift);
            }
        }
        boneIndex += model->numBones;
    }
    return surfaceCount;
}

// jb_mp_s: 0x1036EA00
void DObjGetSkelBounds(const DObj_s *obj, const uint32_t *partBits, const float *offset, float *mins, float *maxs)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        mins[i] = 131072.0f;
        maxs[i] = -131072.0f;
    }
    int32_t bone = 0;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        const XModel *model = obj->models[m];
        for (int32_t b = 0; b < model->numBones; ++b, ++bone)
        {
            if (!PartBits_Test(partBits, bone))
                continue;
            const DObjAnimMat *mat = &obj->skel.mat[bone];
            const XBoneInfo *info = &model->boneInfo[b];
            float axis[3][3];
            ConvertQuatToMat(mat->quat, mat->transWeight, axis);
            for (int32_t i = 0; i < 3; ++i)
            {
                float low = mat->trans[i] + offset[i];
                float high = low;
                for (int32_t row = 0; row < 3; ++row)
                {
                    const bool negative = axis[row][i] < 0.0f;
                    low = info->bounds[negative ? 1 : 0][row] * axis[row][i] + low;
                    high = info->bounds[negative ? 0 : 1][row] * axis[row][i] + high;
                }
                if (mins[i] > low)
                    mins[i] = low;
                if (maxs[i] <= high)
                    maxs[i] = high;
            }
        }
    }
}

} // namespace qos
