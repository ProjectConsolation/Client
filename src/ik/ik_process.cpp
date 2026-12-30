#include "ik_local.h"

#include "cgame/cg_math.h"

namespace qos
{

// jb_mp_s: 0x11189794
const IKJointBones ikJointBones[4] = {
    { IKBONE_L_WRIST, IKBONE_L_FOREARM, IKBONE_L_UPPERARM, IKBONE_L_CLAVICLE },
    { IKBONE_R_WRIST, IKBONE_R_FOREARM, IKBONE_R_UPPERARM, IKBONE_R_CLAVICLE },
    { IKBONE_L_FOOT, IKBONE_L_CALF, IKBONE_L_THIGH, IKBONE_MAINROOT },
    { IKBONE_R_FOOT, IKBONE_R_CALF, IKBONE_R_THIGH, IKBONE_MAINROOT },
};

void IK_ClearWorldCache(IKState *ik)
{
    ik->changed = true;
    std::memset(ik->worldCache, 0, sizeof(IKMatrix) * IKBONE_COUNT);
}

// jb_mp_s: 0x1032BD90
void IK_CalcWorldMatrix(const IKState *ik, int32_t bone, const IKMatrix *mats, IKMatrix *out)
{
    if (!IK_IsBoneAnimated(ik, bone))
    {
        *out = ikIdentity; // SUQOS: DEVIATION - the DLL only does so when it finds infinite numbers there
        return;
    }
    const bool current = mats == ik->current;
    if (current && bone == IKBONE_WEAPON)
    {
        IK_MatrixMultiply(mats[bone], ik->handTargets[1], out);
        return;
    }
    IKMatrix *const cache = current ? ik->worldCache : nullptr;
    if (cache && cache[bone].m[3][3] != 0.0f)
    {
        *out = cache[bone];
        return;
    }
    const int32_t parent = IK_GetBoneParent(bone);
    if (parent == IKBONE_INVALID)
    {
        *out = mats[bone];
    }
    else
    {
        // The root has no parent, so an animated bone always has animated parents but for bone 0.
        IKMatrix parentWorld;
        if (parent == IKBONE_TAG_ORIGIN)
            parentWorld = mats[parent];
        else
            IK_CalcWorldMatrix(ik, parent, mats, &parentWorld);
        IK_MatrixMultiply(mats[bone], parentWorld, out);
    }
    if (cache)
        cache[bone] = *out;
}

// jb_mp_s: 0x1032E040
void IK_RotateBone(IKState *ik, int32_t bone, const float *angles, bool inBone)
{
    if (!IK_IsCalcBone(ik, bone))
        return;
    IKMatrix *mat = &ik->current[bone];
    if (bone == IKBONE_L_WRIST)
        mat = &ik->handTargets[0];
    else if (bone == IKBONE_R_WRIST)
        mat = &ik->handTargets[1];
    float axis[3][3];
    AnglesToAxis(angles, axis);
    if (inBone)
    {
        IK_MatrixRotate(axis, mat);
    }
    else
    {
        IKMatrix parentWorld, world;
        IK_CalcWorldMatrix(ik, IK_GetBoneParent(bone), ik->current, &parentWorld);
        IK_CalcWorldMatrix(ik, bone, ik->current, &world);
        IK_MatrixRotate(axis, &world);
        IK_CalcLocalMatrix(world, parentWorld, mat);
    }
    IK_ClearWorldCache(ik);
}

// The bones of the arms and legs have fixed lengths. jb_mp_s: 0x1033AAD0
static void IK_GetJointVars(IKState *ik)
{
    bool complete = true;
    for (int32_t i = 0; i < 4; ++i)
    {
        IKJointVars &vars = ik->joints[i];
        if (vars.valid)
            continue;
        const IKJointBones &bones = ikJointBones[i];
        if (!IK_IsBoneAnimated(ik, bones.end))
        {
            complete = false;
            continue;
        }
        IKMatrix end, lower, upper;
        IK_CalcWorldMatrix(ik, bones.end, ik->current, &end);
        IK_CalcWorldMatrix(ik, bones.lower, ik->current, &lower);
        IK_CalcWorldMatrix(ik, bones.upper, ik->current, &upper);
        float delta[3];
        bg_math::Vec3Sub(end.m[3], lower.m[3], delta);
        vars.lowerLength = bg_math::Vec3Length(delta);
        bg_math::Vec3Sub(lower.m[3], upper.m[3], delta);
        vars.upperLength = bg_math::Vec3Length(delta);
        const double upperSq = (double)vars.upperLength * vars.upperLength;
        const double lowerSq = (double)vars.lowerLength * vars.lowerLength;
        vars.upperInv = (float)(1.0 / (vars.upperLength * 2.0));
        vars.upperDiff = (float)((upperSq - lowerSq) / (vars.upperLength * 2.0));
        vars.lowerInv = (float)(1.0 / (vars.lowerLength * 2.0));
        vars.lowerDiff = (float)((lowerSq - upperSq) / (vars.lowerLength * 2.0));
        if (i >= 2)
            ik->ankleHeight = 4.773946762084961f;
        vars.valid = true;
    }
    if (complete)
        ik->haveJoints = true;
}

// jb_mp_s: 0x10441600
static bool IK_HasCalcBone(const IKState *ik)
{
    for (int32_t i = 1; i < IKBONE_COUNT; ++i)
    {
        if (IK_IsBoneAnimated(ik, i) && IK_IsCalcBone(ik, i))
            return true;
    }
    return false;
}

// jb_mp_s: 0x10441C80
static void IK_GeneratePreIKMatrices(IKState *ik, bool beforeLocal)
{
    IKImport_GetBoneMatrixArray(ik, beforeLocal);
    if (beforeLocal)
        return;
    IKMatrix inverse[IKBONE_COUNT];
    for (int32_t i = 0; i < IKBONE_COUNT; ++i)
    {
        if (IK_IsBoneAnimated(ik, i))
            IK_MatrixInverse(ik->before[i], &inverse[i]);
    }
    for (int32_t i = 0; i < IKBONE_COUNT; ++i)
    {
        const int32_t parent = IK_GetBoneParent(i);
        if (parent >= 0 && IK_IsBoneAnimated(ik, i))
            IK_MatrixMultiply(ik->before[i], inverse[parent], &ik->before[i]);
    }
}

// jb_mp_s: 0x10441650
static void IK_GenerateIKXformMatrices(IKState *ik, bool beforeLocal)
{
    for (int32_t i = 0; i < IKBONE_COUNT; ++i)
    {
        IKMatrix *const change = &ik->change[i];
        if (!IK_IsBoneAnimated(ik, i))
        {
            *change = ikIdentity;
            continue;
        }
        if (!beforeLocal)
        {
            IKMatrix before, current;
            IK_CalcWorldMatrix(ik, i, ik->before, &before);
            IK_CalcWorldMatrix(ik, i, ik->current, &current);
            IK_CalcLocalMatrix(current, before, change);
            continue;
        }
        IKMatrix before = ik->before[i], current = ik->current[i];
        float trans[3];
        bg_math::Vec3Sub(current.m[3], before.m[3], trans);
        bg_math::Vec3Clear(before.m[3]);
        bg_math::Vec3Clear(current.m[3]);
        IK_CalcLocalMatrix(current, before, change);
        bg_math::Vec3Copy(trans, change->m[3]);
    }
}

// jb_mp_s: 0x1033A8A0
static bool IK_IsChainAnimated(const IKState *ik, int32_t bone)
{
    for (int32_t b = bone; b >= 0; b = IK_GetBoneParent(b))
    {
        if (!IK_IsBoneAnimated(ik, b))
            return false;
        if (b == 0)
            break;
    }
    return true;
}

// jb_mp_s: 0x10336240, 0x10336010, 0x10335F10
static void IKImport_DrawDebugSkeleton(const IKState *ik)
{
    if (ik->isServer)
        return;
    const int32_t side = ikEntity.externalView ? 4 : 3;
    static const float sideColors[5][4] = {
        { 1.0f, 0.0f, 0.0f, 1.0f },
        { 0.0f, 1.0f, 0.0f, 1.0f },
        { 0.0f, 0.0f, 1.0f, 1.0f },
        { 0.0f, 0.75f, 0.75f, 1.0f },
        { 1.0f, 0.7f, 0.0f, 1.0f },
    };
    const auto drawLine = [](const float *start, const float *end, const float *color, int32_t duration) {
        (void)start;
        (void)end;
        (void)color;
        (void)duration;
    };
    for (int32_t i = 0; i < IKBONE_COUNT; ++i)
    {
        const int32_t parent = IK_GetBoneParent(i);
        if (parent < 0 || !IK_IsBoneAnimated(ik, parent) || !IK_IsChainAnimated(ik, i))
            continue;
        IKMatrix local, world;
        IK_CalcWorldMatrix(ik, i, ik->current, &local);
        IK_MatrixMultiply(local, ik->entityMatrix, &world);
        if (ikv.ik_debug.integer > 2 && i == IKBONE_HEAD)
        {
            for (int32_t axis = 0; axis < 3; ++axis)
            {
                float axisColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
                axisColor[axis] = 1.0f;
                const float end[3] = {
                    world.m[3][0] + world.m[axis][0] * 5.0f,
                    world.m[3][1] + world.m[axis][1] * 5.0f,
                    world.m[3][2] + world.m[axis][2] * 5.0f,
                };
                drawLine(world.m[3], end, axisColor, 1);
            }
        }
        IKMatrix parentLocal, parentWorld;
        IK_CalcWorldMatrix(ik, parent, ik->current, &parentLocal);
        IK_MatrixMultiply(parentLocal, ik->entityMatrix, &parentWorld);
        drawLine(parentWorld.m[3], world.m[3], sideColors[side], 3);
    }
}

// jb_mp_s: 0x10442360
void IK_Process(IKState *ik, bool beforeLocal)
{
    IKMatrix before[IKBONE_COUNT], current[IKBONE_COUNT], change[IKBONE_COUNT], worldCache[IKBONE_COUNT];
    ik->before = before;
    ik->current = current;
    ik->change = change;
    ik->worldCache = worldCache;
    IK_ClearWorldCache(ik);
    for (IKMatrix &mat : before)
        mat = ikIdentity; // SUQOS: DEVIATION - bones that are not animated are not set in the DLL
    IKImport_CalcAnimatedIKBonesBits(ik);
    if (IK_HasCalcBone(ik))
    {
        IK_GeneratePreIKMatrices(ik, beforeLocal);
        std::memcpy(current, before, sizeof(current));
        if (!ik->haveJoints)
            IK_GetJointVars(ik);
        IK_ProcessLayers(ik);
        if (ik->changed)
            IK_GenerateIKXformMatrices(ik, beforeLocal);
        IKImport_ApplyIKToSkeleton(ik, beforeLocal);
        if (ikv.ik_debug.integer >= 2)
            IKImport_DrawDebugSkeleton(ik);
    }
    ik->before = ik->current = ik->change = ik->worldCache = nullptr;
}

} // namespace qos
