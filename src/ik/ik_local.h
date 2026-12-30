#pragma once

#include "ik.h"
#include "ik_math.h"

namespace qos
{

struct ikWristStraightenData_t
{
    float clavicle[3];
    float shoulder[3];
    float twist;
};

struct ikRecoilData_t
{
    float force; // how fast the weapon goes back, 0: as fast for every weapon
    float forceDecel;
    float returnBaseRate;
    float returnMaxRate;
    float angularCap;
};

enum IKStance : int32_t
{
    IKSTANCE_NONE = 0,
    IKSTANCE_STAND = 1,
    IKSTANCE_CROUCH = 2,
    IKSTANCE_COVER = 3,
};

// ---- ik.cpp ----

bool IK_IsBoneAnimated(const IKState *ik, int32_t bone);
bool IK_IsCalcBone(const IKState *ik, int32_t bone); // it was asked for
int32_t IK_GetBoneParent(int32_t bone);

// ---- ik_process.cpp ----

struct IKJointBones // from the end to the body
{
    IKBoneNames end;
    IKBoneNames lower;
    IKBoneNames upper;
    IKBoneNames parent;
};
extern const IKJointBones ikJointBones[4];

void IK_Process(IKState *ik, bool beforeLocal);
// mats: ik->before or ik->current. The weapon hangs on the target of the right hand in the current pose.
void IK_CalcWorldMatrix(const IKState *ik, int32_t bone, const IKMatrix *mats, IKMatrix *out);
// Angles in degrees. inBone: turned in the space of the parent, else about the axes of the entity.
void IK_RotateBone(IKState *ik, int32_t bone, const float *angles, bool inBone);
void IK_ClearWorldCache(IKState *ik);

// ---- ik_layers.cpp ----

void IK_ProcessLayers(IKState *ik);

// ---- ik_import.cpp ----

extern IKEntityInfo ikEntity; // of the state that is worked on

void IKImport_GetBoneLookups(IKState *ik);
void IKImport_CalcAnimatedIKBonesBits(IKState *ik);
void IKImport_GetBoneMatrixArray(IKState *ik, bool beforeLocal);
void IKImport_ApplyIKToSkeleton(IKState *ik, bool beforeLocal);
void IKImport_GetEntityXform(IKState *ik);
void IKImport_SetIKPartBits(const IKState *ik, uint32_t *partBits);

float IKImport_GetLayerLerp(IKState *ik, IKLayerNames layer, float fadeTime);
bool IKImport_IsServer(const IKState *ik);
bool IKImport_IsExternalView(const IKState *ik);
bool IKImport_IsInCover();
uint32_t IKImport_GetCoverMode();
bool IKImport_IsLeftSideCover();
IKStance IKImport_GetStance(const IKState *ik);
void IKImport_GetPlayerViewAngles(float *angles, bool withYaw);
bool IKImport_IsWeaponClass(int32_t weapClass);
bool IKImport_GetWeaponTagMat(const IKState *ik, IKMiscBoneNames tag, IKMatrix *out);
float IKImport_GetWeaponOffset(IKState *ik, float *offset, float *angles);
void IKImport_GetWeaponDropWallVec(float *offset);
bool IKImport_GetRecoilData(ikRecoilData_t *data);
struct ikWristData_t
{
    ikWristStraightenData_t up, mid, down;
};
bool IKImport_GetWristStraightenData(ikWristData_t *left, ikWristData_t *right);
void IKImport_GetPelvisPitchOffset(const IKState *ik, float *offset);
bool IKImport_GetMovementEffects(IKState *ik, float *pelvisOffset, float *weaponOffset);
bool IKImport_IsTerrainEnabled(const IKState *ik);
bool IKImport_IsOnGround(IKState *ik);
bool IKImport_ApplyRightHandIK(const IKState *ik);

} // namespace qos
