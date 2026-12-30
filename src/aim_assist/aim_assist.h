#pragma once

// Who is in front of the crosshair: for the pull and the charge of a melee attack, with any input, and for the
// slowdown of a gamepad's view.

#include <cstdint>

namespace qos
{

struct centity_t;
struct CLAimAssist;

struct AimScreenTarget
{
    int32_t entIndex;
    float clipMins[2]; // -1 to 1
    float clipMaxs[2];
    float aimPos[3];
    float velocity[3];
    float distSqr;          // from the player
    float crosshairDistSqr; // of the middle, in clip space
};
static_assert(sizeof(AimScreenTarget) == 0x34);

struct AimTweakables // half the regions, in clip space
{
    float slowdownRegionWidth;
    float slowdownRegionHeight;
    float autoAimRegionWidth;
    float autoAimRegionHeight;
    float autoMeleeRegionWidth;
    float autoMeleeRegionHeight;
    float lockOnRegionWidth;
    float lockOnRegionHeight;
};

struct AimAssistGlobals // 0x1149D290
{
    bool initialized;
    AimTweakables tweakables;
    float viewOrigin[3];
    float viewAngles[3];
    float viewAxis[3][3];
    float tanHalfFovX;
    float tanHalfFovY;
    float fovScaleInv;
    float adsLerp;
    AimScreenTarget screenTargets[64]; // the nearest to the crosshair first
    int32_t screenTargetCount;
    int32_t autoMeleeTargetEnt;
    bool autoMeleeActive;
    bool autoMeleePressed;
    float autoMeleePitch;
    float autoMeleePitchTarget;
    float autoMeleeYaw;
    float autoMeleeYawTarget;
};
extern AimAssistGlobals aaGlob;

void AimAssist_RegisterDvars();
void AimAssist_Init();
void AimTarget_ClearTargetList();
void AimTarget_ProcessEntity(const centity_t *cent);
void AimAssist_UpdateScreenTargets(float tanHalfFovX, float tanHalfFovY); // when all targets are in
void AimAssist_UpdateMouseInput(CLAimAssist *aim);
// The first target that touches the region. Null when there is none.
const AimScreenTarget *AimAssist_GetBestTarget(float range, float regionWidth, float regionHeight);
bool AimAssist_GetLockOnTargetPos(int32_t localClientNum, float *pos);

} // namespace qos
