// The pose of an animation at a time, and the sum of several poses.

#include "dobj.h"
#include "xanim.h"
#include "xanim_math.h"

#include <type_traits>

namespace qos
{

using namespace anim_math;

struct XAnimTime
{
    float time;
    float frameFrac; // in frames
    int32_t frameIndex;
};

static void XAnim_SetTime(float time, int32_t numFrames, XAnimTime *animTime)
{
    animTime->time = time;
    animTime->frameFrac = (float)((double)numFrames * time);
    animTime->frameIndex = (int32_t)animTime->frameFrac;
}

// The last key at or before the frame, and how far the frame is on the way to the next one. indices has tableSize + 1
// entries. The DLL guesses a place from the time and closes in from there; the key is the same.
// jb_mp_s: 0x1033D360 (16 bit), 0x1033D450 (8 bit)
template <typename Index>
static int32_t XAnim_GetTimeIndex(const XAnimTime &animTime, const Index *indices, int32_t tableSize, float *lerpFrac)
{
    int32_t low = 0;
    int32_t high = tableSize;
    while (high - low > 1)
    {
        const int32_t middle = (low + high) >> 1;
        if (animTime.frameIndex < indices[middle])
            high = middle;
        else
            low = middle;
    }
    const float first = (float)indices[low];
    *lerpFrac = (animTime.frameFrac - first) / (float)(indices[low + 1] - indices[low]);
    return low;
}

// The arrays of XAnimParts. Each part takes what it needs from them, in the order of the parts.
template <typename Index>
class XAnimPartReader
{
public:
    XAnimPartReader(const XAnimParts *parts, float time)
        : dataByte(parts->dataByte), dataShort(parts->dataShort), dataInt(parts->dataInt),
          randomDataShort(parts->randomDataShort), randomDataByte(parts->randomDataByte), m_indices(nullptr)
    {
        if constexpr (sizeof(Index) == 2)
            m_indices = parts->indices._2;
        XAnim_SetTime(time, parts->numframes, &m_time);
    }

    // Reads the key times of a part and finds the key at the time. tableSize is the number of keys - 1.
    int32_t GetKeyFrame(bool ignored, uint32_t *tableSize, float *lerpFrac)
    {
        const uint32_t size = (uint16_t)*dataShort++;
        *tableSize = size;
        if constexpr (sizeof(Index) == 1)
        {
            const Index *indices = dataByte;
            dataByte += size + 1;
            return ignored ? 0 : XAnim_GetTimeIndex(m_time, indices, (int32_t)size, lerpFrac);
        }
        else
        {
            const Index *indices = (const Index *)dataShort;
            if (size < 64)
            {
                dataShort += size + 1;
                return ignored ? 0 : XAnim_GetTimeIndex(m_time, indices, (int32_t)size, lerpFrac);
            }
            // Long tables are in the shared index array; here is only every 256th time of them.
            const uint32_t coarseSize = ((size - 1) >> 8) + 1;
            dataShort += coarseSize + 1;
            const Index *fine = m_indices;
            m_indices += size + 1;
            if (ignored)
                return 0;
            float unused;
            const int32_t first = XAnim_GetTimeIndex(m_time, indices, (int32_t)coarseSize, &unused) << 8;
            const int32_t left = (int32_t)size - first;
            return first + XAnim_GetTimeIndex(m_time, fine + first, left > 256 ? 256 : left, lerpFrac);
        }
    }

    // The same without a time: the last key.
    int32_t GetLastFrame(uint32_t *tableSize)
    {
        const uint32_t size = (uint16_t)*dataShort++;
        *tableSize = size;
        if constexpr (sizeof(Index) == 1)
            dataByte += size + 1;
        else
            dataShort += size < 64 ? size + 1 : ((size - 1) >> 8) + 2;
        return (int32_t)size;
    }

    const uint8_t *dataByte;
    const int16_t *dataShort;
    const int32_t *dataInt;
    const int16_t *randomDataShort;
    const uint8_t *randomDataByte;

private:
    const uint16_t *m_indices;
    XAnimTime m_time;
};

static void XAnimAddQuat(DObjAnimMat *mat, float weight, const float *quat)
{
    Vec4Mad(mat->quat, weight, quat, mat->quat);
}

static void XAnimAddQuatKey(DObjAnimMat *mat, const int16_t *key, uint32_t components, float weight)
{
    float quat[4] = {};
    for (uint32_t i = 0; i < components; ++i)
        quat[4 - components + i] = key[i] * SHORT_TO_QUAT;
    XAnimAddQuat(mat, weight, quat);
}

// Quaternion keys have 2 values (only z and w) or 4.
static void XAnimAddQuatKeys(DObjAnimMat *mat, const int16_t *keys, uint32_t components, float lerpFrac, float weight)
{
    const float weight1 = lerpFrac * weight;
    const float weight0 = weight - weight1;
    float quat[4];
    for (uint32_t i = 0; i < 4; ++i)
    {
        const bool stored = i >= 4 - components;
        const uint32_t from = i - (4 - components);
        const float value0 = stored ? keys[from] * SHORT_TO_QUAT : 0.0f;
        const float value1 = stored ? keys[components + from] * SHORT_TO_QUAT : 0.0f;
        quat[i] = weight0 * value0 + mat->quat[i] + weight1 * value1;
    }
    memcpy(mat->quat, quat, sizeof(quat));
}

// range: mins, then the size of one step.
template <typename Key>
static void XAnimAddTransKeys(DObjAnimMat *mat, const Key *keys, const float *range, float lerpFrac, bool lerp,
                              float weight)
{
    for (uint32_t i = 0; i < 3; ++i)
    {
        float value = (float)keys[i];
        if (lerp)
            value = ((float)keys[3 + i] - value) * lerpFrac + value;
        mat->trans[i] = (range[3 + i] * value + range[i]) * weight + mat->trans[i];
    }
    mat->transWeight += weight;
}

// lastFrame: the time is 1, or there is only one frame.
// jb_mp_s: 0x10340FB0 (16 bit indices), 0x10342B60 (8 bit indices), 0x1033EEC0 (last frame)
template <typename Index, bool lastFrame>
static void XAnimCalcParts(const XAnimParts *parts, const uint8_t *animToModel, float time, float weight,
                           DObjAnimMat *rotTransArray, const uint32_t *ignorePartBits)
{
    XAnimPartReader<Index> reader(parts, time);
    float lerpFrac = 0.0f;
    uint32_t tableSize = 0;
    const auto getKey = [&](bool ignored) {
        if constexpr (lastFrame)
        {
            (void)ignored;
            return reader.GetLastFrame(&tableSize);
        }
        else
        {
            return reader.GetKeyFrame(ignored, &tableSize, &lerpFrac);
        }
    };

    // Rotations. The parts are ordered by their type.
    uint32_t part = 0;
    uint32_t end = parts->boneCount[0]; // no rotation
    for (; part < end; ++part)
    {
        const uint32_t bone = animToModel[part];
        if (!PartBits_Test(ignorePartBits, bone))
            rotTransArray[bone].quat[3] += weight;
    }
    for (uint32_t components = 2; components <= 4; components += 2)
    {
        end += parts->boneCount[components / 2]; // 1: about z with keys, 2: any with keys
        for (; part < end; ++part)
        {
            const uint32_t bone = animToModel[part];
            const bool ignored = PartBits_Test(ignorePartBits, bone);
            const int32_t key = getKey(ignored);
            if (!ignored)
            {
                const int16_t *keys = reader.randomDataShort + (size_t)components * key;
                if constexpr (lastFrame)
                    XAnimAddQuatKey(&rotTransArray[bone], keys, components, weight);
                else
                    XAnimAddQuatKeys(&rotTransArray[bone], keys, components, lerpFrac, weight);
            }
            reader.randomDataShort += (size_t)components * (tableSize + 1);
        }
    }
    for (uint32_t components = 2; components <= 4; components += 2)
    {
        end += parts->boneCount[2 + components / 2]; // 3: about z, constant, 4: any, constant
        for (; part < end; ++part, reader.dataShort += components)
        {
            const uint32_t bone = animToModel[part];
            if (!PartBits_Test(ignorePartBits, bone))
                XAnimAddQuatKey(&rotTransArray[bone], reader.dataShort, components, weight);
        }
    }

    // Translations. The parts are counted again, and each names its part.
    part = 0;
    end = parts->boneCount[5]; // 8 bit keys
    for (; part < end; ++part, reader.dataInt += 6)
    {
        const uint32_t bone = animToModel[*reader.dataByte++];
        const bool ignored = PartBits_Test(ignorePartBits, bone);
        const int32_t key = getKey(ignored);
        if (!ignored)
            XAnimAddTransKeys(&rotTransArray[bone], reader.randomDataByte + (size_t)3 * key,
                              (const float *)reader.dataInt, lerpFrac, !lastFrame, weight);
        reader.randomDataByte += (size_t)3 * (tableSize + 1);
    }
    end += parts->boneCount[6]; // 16 bit keys
    for (; part < end; ++part, reader.dataInt += 6)
    {
        const uint32_t bone = animToModel[*reader.dataByte++];
        const bool ignored = PartBits_Test(ignorePartBits, bone);
        const int32_t key = getKey(ignored);
        if (!ignored)
            XAnimAddTransKeys(&rotTransArray[bone], (const uint16_t *)reader.randomDataShort + (size_t)3 * key,
                              (const float *)reader.dataInt, lerpFrac, !lastFrame, weight);
        reader.randomDataShort += (size_t)3 * (tableSize + 1);
    }
    end += parts->boneCount[7]; // constant
    for (; part < end; ++part, reader.dataInt += 3)
    {
        const uint32_t bone = animToModel[*reader.dataByte++];
        if (PartBits_Test(ignorePartBits, bone))
            continue;
        DObjAnimMat *mat = &rotTransArray[bone];
        Vec3Mad(mat->trans, weight, (const float *)reader.dataInt, mat->trans);
        mat->transWeight += weight;
    }
    end += parts->boneCount[8]; // no translation
    for (; part < end; ++part)
    {
        const uint32_t bone = animToModel[*reader.dataByte++];
        if (!PartBits_Test(ignorePartBits, bone))
            rotTransArray[bone].transWeight += weight;
    }
}

// jb_mp_s: 0x10344520
void XAnimCalcLeaf(const XAnimInfo *info, float weightScale, DObjAnimMat *rotTransArray, XAnimCalcAnimInfo *animInfo)
{
    const XAnimParts *parts = info->parts;
    const XAnimToXModel *animToModel = XAnim_GetAnimToModel(info->animToModel);
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
        animInfo->animPartBits[i] |= animToModel->partBits[i] & ~animInfo->ignorePartBits[i];
    const float time = info->state.currentAnimTime;
    const bool lastFrame = time == 1.0f || !parts->numframes;
    const bool bigIndices = parts->numframes >= 0x100;
    const auto calc = lastFrame ? (bigIndices ? XAnimCalcParts<uint16_t, true> : XAnimCalcParts<uint8_t, true>)
                                : (bigIndices ? XAnimCalcParts<uint16_t, false> : XAnimCalcParts<uint8_t, false>);
    calc(parts, animToModel->boneIndex, time, weightScale, rotTransArray, animInfo->ignorePartBits);
}

// jb_mp_s: 0x1033E5D0
void XAnimClearRotTransArray(int32_t numBones, DObjAnimMat *rotTransArray, const uint32_t *ignorePartBits)
{
    for (int32_t i = 0; i < numBones; ++i)
    {
        if (!PartBits_Test(ignorePartBits, i))
            rotTransArray[i] = {};
    }
}

// jb_mp_s: 0x1033DC80
static void XAnimScaleRotTransArray(int32_t numBones, const uint32_t *ignorePartBits, DObjAnimMat *rotTransArray)
{
    for (int32_t i = 0; i < numBones; ++i)
    {
        DObjAnimMat *mat = &rotTransArray[i];
        if (PartBits_Test(ignorePartBits, i) || mat->transWeight == 0.0f)
            continue;
        const float scale = 1.0f / mat->transWeight;
        Vec4Scale(mat->quat, scale, mat->quat);
        Vec3Scale(mat->trans, scale, mat->trans);
    }
}

// jb_mp_s: 0x1033DAA0
void XAnimNormalizeRotScaleTransArray(int32_t numBones, const uint32_t *ignorePartBits, float weightScale,
                                      DObjAnimMat *rotTransArray)
{
    for (int32_t i = 0; i < numBones; ++i)
    {
        if (PartBits_Test(ignorePartBits, i))
            continue;
        DObjAnimMat *mat = &rotTransArray[i];
        const float lengthSq = Vec4LengthSq(mat->quat);
        if (lengthSq != 0.0f)
            Vec4Scale(mat->quat, I_rsqrt(lengthSq) * weightScale, mat->quat);
        if (mat->transWeight != 0.0f)
        {
            Vec3Scale(mat->trans, weightScale / mat->transWeight, mat->trans);
            mat->transWeight = weightScale;
        }
    }
}

// jb_mp_s: 0x1033D840
static void XAnimMadRotTransArray(int32_t numBones, const uint32_t *ignorePartBits, float weightScale,
                                  const DObjAnimMat *rotTrans, DObjAnimMat *totalRotTrans)
{
    for (int32_t i = 0; i < numBones; ++i)
    {
        if (PartBits_Test(ignorePartBits, i))
            continue;
        const DObjAnimMat *from = &rotTrans[i];
        DObjAnimMat *to = &totalRotTrans[i];
        const float lengthSq = Vec4LengthSq(from->quat);
        if (lengthSq != 0.0f)
            Vec4Mad(to->quat, I_rsqrt(lengthSq) * weightScale, from->quat, to->quat);
        if (from->transWeight != 0.0f)
        {
            Vec3Mad(to->trans, weightScale / from->transWeight, from->trans, to->trans);
            to->transWeight += weightScale;
        }
    }
}

// The length of the summed quaternion is how much of the additive rotation is used.
// jb_mp_s: 0x10340C00
static void XAnimApplyAdditives(DObjAnimMat *rotTransArray, const DObjAnimMat *additiveArray, float weight,
                                int32_t numBones, const uint32_t *ignorePartBits)
{
    for (int32_t i = 0; i < numBones; ++i)
    {
        if (PartBits_Test(ignorePartBits, i))
            continue;
        const DObjAnimMat *additive = &additiveArray[i];
        DObjAnimMat *mat = &rotTransArray[i];
        const float lengthSq = Vec4LengthSq(additive->quat);
        if (lengthSq != 0.0f)
        {
            const float length = sqrtf(lengthSq);
            float quat[4], result[4];
            Vec4Scale(additive->quat, 1.0f / length, quat);
            const float amount = length * weight;
            Vec3Scale(quat, amount, quat);
            quat[3] = amount * quat[3] + 1.0f - amount;
            QuatMultiply(quat, mat->quat, result);
            memcpy(mat->quat, result, sizeof(result));
        }
        Vec3Mad(mat->trans, weight, additive->trans, mat->trans);
    }
}

static bool IsInfoAdditive(const XAnimInfo *info)
{
    return !info->animToModel && (info->animParent.flags & XANIM_ADDITIVE) != 0;
}

static DObjAnimMat *XAnimGetCalcBuffer(XAnimCalcAnimInfo *animInfo, const DObj_s *obj, int32_t *rotTransArrayIndex)
{
    const int32_t index = *rotTransArrayIndex + obj->numBones;
    if (index > MAX_XANIM_CALC_MATS)
    {
        XAnim_PrintWarning(19, "max calculation buffer exceeded\n");
        return nullptr;
    }
    DObjAnimMat *buffer = &animInfo->rotTransArray[*rotTransArrayIndex];
    *rotTransArrayIndex = index;
    return buffer;
}

// clear: rotTransArray is new, otherwise the result is added to it.
// jb_mp_s: 0x10344730
void XAnimCalc(const DObj_s *obj, const XAnimInfo *info, float weightScale, bool clear, bool normQuat,
               XAnimCalcAnimInfo *animInfo, int32_t rotTransArrayIndex, DObjAnimMat *rotTransArray)
{
    const uint32_t *ignorePartBits = animInfo->ignorePartBits;
    if (info->animToModel)
    {
        if (clear)
            XAnimClearRotTransArray(obj->numBones, rotTransArray, ignorePartBits);
        XAnimCalcLeaf(info, weightScale, rotTransArray, animInfo);
        return;
    }

    const auto withWeight = [](uint32_t infoIndex) {
        while (infoIndex && g_xAnimInfo[infoIndex].state.weight == 0.0f)
            infoIndex = g_xAnimInfo[infoIndex].next;
        return infoIndex;
    };
    const uint32_t firstIndex = withWeight(info->children);
    if (!firstIndex || IsInfoAdditive(&g_xAnimInfo[firstIndex]))
    {
        if (clear)
            XAnimClearRotTransArray(obj->numBones, rotTransArray, ignorePartBits);
        return;
    }
    const XAnimInfo *first = &g_xAnimInfo[firstIndex];

    DObjAnimMat *calcBuffer = nullptr;
    bool ownBuffer = false; // calcBuffer is not rotTransArray
    bool blended = false;
    uint32_t index = withWeight(first->next);
    for (; index && !IsInfoAdditive(&g_xAnimInfo[index]); index = withWeight(g_xAnimInfo[index].next))
    {
        if (!blended)
        {
            blended = true;
            if (clear)
            {
                calcBuffer = rotTransArray;
            }
            else
            {
                calcBuffer = XAnimGetCalcBuffer(animInfo, obj, &rotTransArrayIndex);
                if (!calcBuffer)
                    return;
                ownBuffer = true;
            }
            XAnimCalc(obj, first, first->state.weight, true, true, animInfo, rotTransArrayIndex, calcBuffer);
        }
        XAnimCalc(obj, &g_xAnimInfo[index], g_xAnimInfo[index].state.weight, false, true, animInfo,
                  rotTransArrayIndex, calcBuffer);
    }
    if (!blended)
        XAnimCalc(obj, first, clear ? weightScale : first->state.weight, clear, normQuat, animInfo,
                  rotTransArrayIndex, rotTransArray);
    else if (!normQuat)
        XAnimScaleRotTransArray(obj->numBones, ignorePartBits, rotTransArray);
    else if (clear)
        XAnimNormalizeRotScaleTransArray(obj->numBones, ignorePartBits, weightScale, rotTransArray);
    else
        XAnimMadRotTransArray(obj->numBones, ignorePartBits, weightScale, calcBuffer, rotTransArray);

    // The additive nodes come last.
    if (!index)
        return;
    if (!ownBuffer)
    {
        calcBuffer = XAnimGetCalcBuffer(animInfo, obj, &rotTransArrayIndex);
        if (!calcBuffer)
            return;
    }
    bool hasAdditive = false;
    for (; index; index = withWeight(g_xAnimInfo[index].next))
    {
        XAnimCalc(obj, &g_xAnimInfo[index], g_xAnimInfo[index].state.weight, !hasAdditive, true, animInfo,
                  rotTransArrayIndex, calcBuffer);
        hasAdditive = true;
    }
    if (hasAdditive)
        XAnimApplyAdditives(rotTransArray, calcBuffer, weightScale, obj->numBones, ignorePartBits);
}

// jb_mp_s: 0x10344600
void XExtCalcPose(const DObj_s *obj, const XAnimInfo *info, const uint32_t *ignorePartBits, DObjAnimMat *mats,
                  uint32_t *matBits)
{
    static thread_local XAnimCalcAnimInfo animInfo; // only its part bits are used
    memcpy(animInfo.ignorePartBits, ignorePartBits, sizeof(animInfo.ignorePartBits));
    memset(animInfo.animPartBits, 0, sizeof(animInfo.animPartBits));
    XAnimClearRotTransArray(obj->numBones, mats, ignorePartBits);
    XAnimCalcLeaf(info, 1.0f, mats, &animInfo);
    XAnimNormalizeRotScaleTransArray(obj->numBones, ignorePartBits, 1.0f, mats);
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
        matBits[i] |= animInfo.animPartBits[i];
}

// jb_mp_s: 0x10344A90 (the name Sys_ReadDebugSocketString there is wrong)
void XExtGetAnimPoseFromXAnimTree(const DObj_s *obj, const uint32_t *ignorePartBits, DObjAnimMat *mats,
                                  uint32_t *matBits)
{
    if (!obj->tree || !obj->tree->children)
        return;
    static thread_local XAnimCalcAnimInfo animInfo;
    memcpy(animInfo.ignorePartBits, ignorePartBits, sizeof(animInfo.ignorePartBits));
    memset(animInfo.animPartBits, 0, sizeof(animInfo.animPartBits));
    XAnimCalc(obj, &g_xAnimInfo[obj->tree->children], 1.0f, true, false, &animInfo, 0, mats);
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
        matBits[i] |= animInfo.animPartBits[i];
}

// ---- delta parts ----

// jb_mp_s: 0x1033E8F0 (16 bit), 0x1033ECA0 (8 bit)
template <typename Index>
static void XAnim_CalcRotDeltaDuring(const XAnimDeltaPartQuat *quat, const XAnimTime &animTime, float *rotDelta)
{
    float lerpFrac;
    const Index *indices = (const Index *)&quat->u.frames.indices;
    const int32_t key = XAnim_GetTimeIndex(animTime, indices, quat->size, &lerpFrac);
    const int16_t *from = quat->u.frames.frames[key];
    const int16_t *to = quat->u.frames.frames[key + 1];
    for (int32_t i = 0; i < 2; ++i)
        rotDelta[i] = (float)(to[i] - from[i]) * lerpFrac + from[i];
}

// jb_mp_s: 0x1033E660 (16 bit), 0x1033EA10 (8 bit)
template <typename Index>
static void XAnim_CalcPosDeltaDuring(const XAnimPartTrans *trans, const XAnimTime &animTime, float *posDelta)
{
    float lerpFrac;
    const XAnimPartTransFrames &frames = trans->u.frames;
    const Index *indices = (const Index *)&frames.indices;
    const int32_t key = XAnim_GetTimeIndex(animTime, indices, trans->size, &lerpFrac);
    for (int32_t i = 0; i < 3; ++i)
    {
        const float from = (float)(trans->smallTrans ? frames.frames._1[key][i] : frames.frames._2[key][i]);
        const float to = (float)(trans->smallTrans ? frames.frames._1[key + 1][i] : frames.frames._2[key + 1][i]);
        posDelta[i] = ((to - from) * lerpFrac + from) * frames.size[i] + frames.mins[i];
    }
}

static void XAnim_CalcRotDeltaEntire(const XAnimDeltaPartQuat *quat, float *rotDelta)
{
    const int16_t *last = quat->size ? quat->u.frames.frames[quat->size] : quat->u.frame0;
    rotDelta[0] = last[0];
    rotDelta[1] = last[1];
}

// jb_mp_s: 0x1033D6C0
static void XAnim_CalcPosDeltaEntire(const XAnimPartTrans *trans, float *posDelta)
{
    if (!trans->size)
    {
        Vec3Copy(trans->u.frame0, posDelta);
        return;
    }
    const XAnimPartTransFrames &frames = trans->u.frames;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float last =
            (float)(trans->smallTrans ? frames.frames._1[trans->size][i] : frames.frames._2[trans->size][i]);
        posDelta[i] = frames.size[i] * last + frames.mins[i];
    }
}

// jb_mp_s: 0x1033EDC0
void XAnim_CalcDeltaForTime(const XAnimParts *parts, float time, float *rotDelta, float *posDelta)
{
    const XAnimDeltaPart *delta = parts->deltaPart;
    const XAnimDeltaPartQuat *quat = delta ? delta->quat : nullptr;
    const XAnimPartTrans *trans = delta ? delta->trans : nullptr;
    const bool entire = time == 1.0f || !parts->numframes;
    const bool bigIndices = parts->numframes >= 0x100;
    XAnimTime animTime;
    XAnim_SetTime(time, parts->numframes, &animTime);

    if (!quat)
    {
        rotDelta[0] = 0.0f;
        rotDelta[1] = 32767.0f;
    }
    else if (entire || !quat->size)
    {
        XAnim_CalcRotDeltaEntire(quat, rotDelta);
    }
    else if (bigIndices)
    {
        XAnim_CalcRotDeltaDuring<uint16_t>(quat, animTime, rotDelta);
    }
    else
    {
        XAnim_CalcRotDeltaDuring<uint8_t>(quat, animTime, rotDelta);
    }

    if (!trans)
        Vec3Clear(posDelta);
    else if (entire || !trans->size)
        XAnim_CalcPosDeltaEntire(trans, posDelta);
    else if (bigIndices)
        XAnim_CalcPosDeltaDuring<uint16_t>(trans, animTime, posDelta);
    else
        XAnim_CalcPosDeltaDuring<uint8_t>(trans, animTime, posDelta);
}

} // namespace qos
