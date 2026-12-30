// The layers of the IK: each changes the pose a little, in a fixed order, and fades in and out by itself. They move
// the targets of the hands and feet; the arms and legs are solved for these at the end.

#include "ik_local.h"

#include "bgame/bg_public.h"
#include "cgame/cg_math.h"
#include "database/zone/load_weapon.h"

#include <algorithm>

namespace qos
{

using bg_math::Vec3Add;
using bg_math::Vec3Copy;
using bg_math::Vec3Mad;
using bg_math::Vec3Scale;
using bg_math::Vec3Set;

constexpr int32_t LEFT = 0;
constexpr int32_t RIGHT = 1;

// ---- helpers ----

// The left hand goes with the right one.
static void MoveLeftHandWithRight(IKState *ik)
{
    IK_MatrixMultiply(ik->leftHandInRight, ik->handTargets[RIGHT], &ik->handTargets[LEFT]);
}

static void KeepLeftHand(IKState *ik)
{
    IK_CalcLocalMatrix(ik->handTargets[LEFT], ik->handTargets[RIGHT], &ik->leftHandInRight);
}

static void MoveHands(IKState *ik, const float *offset)
{
    Vec3Add(ik->handTargets[LEFT].m[3], offset, ik->handTargets[LEFT].m[3]);
    Vec3Add(ik->handTargets[RIGHT].m[3], offset, ik->handTargets[RIGHT].m[3]);
}

static void MoveBody(IKState *ik, const float *offset)
{
    float *const pos = ik->current[IKBONE_MAINROOT].m[3];
    Vec3Add(pos, offset, pos);
}

static void RotateBoneScaled(IKState *ik, int32_t bone, const float *angles, double scale, bool inBone)
{
    float scaled[3];
    Vec3Scale(angles, (float)scale, scaled);
    IK_RotateBone(ik, bone, scaled, inBone);
}

// offset along the axes of the view, without its yaw: the IK works in the space of the player.
static void ViewToEntity(const float *viewAngles, const float *offset, float *out)
{
    float axis[3][3];
    AnglesToAxis(viewAngles, axis);
    Vec3Scale(axis[0], offset[0], out);
    Vec3Mad(out, offset[1], axis[1], out);
    Vec3Mad(out, offset[2], axis[2], out);
}

static bool HasHandToMove(const IKState *ik)
{
    return IK_IsCalcBone(ik, IKBONE_L_WRIST) || IK_IsCalcBone(ik, IKBONE_R_WRIST);
}

// ---- the view ----

// The spine follows the view, the legs stay behind. jb_mp_s: 0x104309A0
static void IK_Layer_Align(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_ALIGN, 0.0f);
    if (lerp <= 0.0f)
        return;
    ik->changed = true;
    if (!IK_IsCalcBone(ik, IKBONE_MAINROOT))
        return;
    static constexpr float turnBack[4] = { 0.6f, 0.2f, 0.1f, 0.1f }; // for bones 1 to 4
    static constexpr float twistScale[4] = { 0.0f, 0.4f, 0.4f, 0.2f };
    IKMatrix head, rightInHead;
    IK_CalcWorldMatrix(ik, IKBONE_HEAD, ik->current, &head);
    IK_CalcLocalMatrix(ik->handTargets[RIGHT], head, &rightInHead);

    const clientInfo_t *const ci = ikEntity.ci;
    const float pitchAngles[3] = { bg_math::AngleNormalize180(ci->torso.pitchAngle), 0.0f, 0.0f };
    const float twist = bg_math::AngleSubtract(ci->legs.yawAngle, ci->torso.yawAngle);
    const float traverse = std::max((float)((double)ci->bobSway.traverseFrac * lerp), 0.0f);
    const float amount = (float)((1.0 - traverse) * lerp);
    if (amount > 0.0f)
    {
        // Takes back how the animation turns the body, then turns it with the view.
        IKMatrix inverse;
        IK_MatrixInverse(ik->current[IKBONE_MAINROOT], &inverse);
        float axis[3][3], bodyAngles[3];
        IK_MatrixGetAxis(inverse, axis);
        AxisToAngles(axis, bodyAngles);
        for (float &angle : bodyAngles)
            angle = bg_math::AngleNormalize180(angle);
        for (int32_t i = 0; i < 4; ++i)
            RotateBoneScaled(ik, IKBONE_MAINROOT + i, bodyAngles, (double)turnBack[i] * amount, false);
        for (int32_t i = 0; i < 4; ++i)
            RotateBoneScaled(ik, IKBONE_MAINROOT + i, pitchAngles, (double)turnBack[i] * amount, false);
        if (twist != 0.0f)
        {
            const float back[3] = { 0.0f, (float)(twist * -0.6000000238418579), 0.0f };
            for (int32_t i = 1; i < 4; ++i)
                RotateBoneScaled(ik, IKBONE_MAINROOT + i, back, (double)twistScale[i] * amount, false);
            const float hips[3] = { 0.0f, (float)(twist * 0.6000000238418579), 0.0f };
            IK_RotateBone(ik, IKBONE_MAINROOT, hips, true);

            // The feet turn about the body.
            const float whole[3] = { 0.0f, twist, 0.0f };
            const float zero[3] = {};
            AnglesToAxis(whole, axis);
            IKMatrix turn, body, inBody;
            IK_MatrixFromAxis(axis, zero, &turn);
            IK_CalcWorldMatrix(ik, IKBONE_MAINROOT, ik->current, &body);
            IK_MatrixInverse(body, &inBody);
            for (IKMatrix &foot : ik->footTargets)
            {
                IKMatrix turned;
                IK_MatrixMultiply(foot, inBody, &turned);
                IK_MatrixMultiply(turned, turn, &turned);
                IK_MatrixMultiply(turned, body, &turned);
                IK_MatrixLerp(foot, turned, 0.30000001f, &foot);
                Vec3Copy(turned.m[3], foot.m[3]);
            }
        }
    }
    IK_CalcWorldMatrix(ik, IKBONE_HEAD, ik->current, &head);
    IK_MatrixMultiply(rightInHead, head, &ik->handTargets[RIGHT]);
    MoveLeftHandWithRight(ik);
}

// Up and down with the head, with the weapon and the pelvis. jb_mp_s: 0x10434F00
static void IK_Layer_HeadPitch(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_HEAD_PITCH, 0.3f);
    if (!IK_IsCalcBone(ik, IKBONE_HEAD) || ik->clientNum >= com_playerSlots)
        return;
    const float deltaTime = (float)((ik->time - ik->headPitchTime) * 0.001000000047497451);
    ik->headPitchTime = ik->time;
    if (lerp <= 0.0f)
        return;
    ik->changed = true;
    IKMatrix head, neck, rightInHead;
    IK_CalcWorldMatrix(ik, IKBONE_HEAD, ik->current, &head);
    IK_CalcLocalMatrix(ik->handTargets[RIGHT], head, &rightInHead);
    // IKImport_GetHeadRotAngles, jb_mp_s: 0x10335E40
    const float pitch = bg_math::AngleSubtract(ikEntity.ci->playerAngles[0], ikEntity.ci->torso.pitchAngle);
    const float headAngles[3] = { pitch * lerp, 0.0f, 0.0f };
    float axis[3][3];
    AnglesToAxis(headAngles, axis);
    IK_MatrixRotate(axis, &head);
    IK_CalcWorldMatrix(ik, IKBONE_NECK, ik->current, &neck);
    IK_CalcLocalMatrix(head, neck, &ik->current[IKBONE_HEAD]);
    IK_ClearWorldCache(ik);
    IK_MatrixMultiply(rightInHead, head, &ik->handTargets[RIGHT]);
    MoveLeftHandWithRight(ik);
    if (!IK_IsCalcBone(ik, IKBONE_MAINROOT) && deltaTime <= 0.00009999999747378752)
    {
        IK_ClearWorldCache(ik);
        return;
    }

    float viewAngles[3], pelvis[3];
    IKImport_GetPlayerViewAngles(viewAngles, false);
    IKImport_GetPelvisPitchOffset(ik, pelvis);
    Vec3Scale(pelvis, lerp, pelvis);
    MoveBody(ik, pelvis);
    IK_ClearWorldCache(ik);
    const float ads = ikEntity.adsFrac;
    if (IKImport_IsExternalView(ik) || ads < 1.0f)
    {
        const float amount = (float)((double)IK_Pow(std::fabs(viewAngles[0]) / 90.0, 1.5) * lerp);
        float offset[3], moved[3];
        if (viewAngles[0] > 0.0f)
        {
            bg_math::Vec3Lerp(ikv.ik_weapon_pitch_down_offset_stand.vector, ikv.ik_weapon_pitch_down_offset_crouch.vector,
                ik->layers[IKLAYER_CROUCH].lerp, offset);
        }
        else
        {
            Vec3Copy(ikv.ik_weapon_pitch_up_offset.vector, offset);
        }
        Vec3Scale(offset, amount, offset);
        Vec3Scale(offset, (float)(1.0 - ads), offset);
        ViewToEntity(viewAngles, offset, moved);
        MoveHands(ik, moved);
    }
    MoveHands(ik, pelvis);
}

// ---- the weapon ----

// Turns the arms so that the wrists are straight when the weapon points up or down. jb_mp_s: 0x1043DD00
static void IK_Layer_StraightenWrist(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_STRAIGHTEN_WRIST, 0.050000001f);
    if (lerp <= 0.0f)
        return;
    ik->changed = true;
    ikWristData_t sides[2] = {};
    IKImport_GetWristStraightenData(&sides[LEFT], &sides[RIGHT]);
    const float pitch = ikEntity.viewAngles[0];
    const auto fraction = [](double value) {
        const float clamped = IK_Clamp01(value);
        return clamped > 0.0f ? IK_Pow(clamped, 1.5) : clamped;
    };
    const float up = fraction(pitch / -90.0);
    const float down = fraction(pitch / 90.0);
    const auto rotate = [&](int32_t side, const float *mid, const float *goal, float amount, int32_t bone) {
        float angles[3];
        bg_math::Vec3Lerp(mid, goal, amount, angles);
        Vec3Scale(angles, lerp, angles);
        if (side == RIGHT)
        {
            angles[1] = -angles[1];
            angles[2] = -angles[2];
        }
        IK_RotateBone(ik, bone, angles, true);
    };
    const float amount = up > 0.0f ? up : down;
    const auto goalOf = [&](int32_t side) -> const ikWristStraightenData_t & {
        return up > 0.0f ? sides[side].up : sides[side].down;
    };
    for (int32_t side = LEFT; side <= RIGHT; ++side)
    {
        rotate(side, sides[side].mid.clavicle, goalOf(side).clavicle, amount,
            side ? IKBONE_R_CLAVICLE : IKBONE_L_CLAVICLE);
    }
    for (int32_t side = LEFT; side <= RIGHT; ++side)
    {
        rotate(side, sides[side].mid.shoulder, goalOf(side).shoulder, amount,
            side ? IKBONE_R_UPPERARM : IKBONE_L_UPPERARM);
    }
    // The twist is not faded.
    for (int32_t side = LEFT; side <= RIGHT; ++side)
    {
        const float twist = (float)((1.0 - amount) * sides[side].mid.twist + (double)goalOf(side).twist * amount);
        const float angles[3] = { 0.0f, 0.0f, side == RIGHT ? -twist : twist };
        IK_RotateBone(ik, side ? IKBONE_R_WRIST_TWIST : IKBONE_L_WRIST_TWIST, angles, true);
    }
}

// The kick of the weapon: back, up and through the body. How far is in recoilFrac.
static void ApplyRecoil(IKState *ik, float lerp, float ads, float kick, float upAngle)
{
    IKMatrix weapon;
    IK_CalcWorldMatrix(ik, IKBONE_WEAPON, ik->current, &weapon);
    const float back = (float)((double)IK_Pow(ik->recoilFrac, 2.0) * kick);
    float offset[3];
    Vec3Scale(weapon.m[0], back, offset);
    Vec3Scale(offset, lerp, offset);
    if (IK_IsCalcBone(ik, IKBONE_L_WRIST))
        Vec3Add(ik->handTargets[LEFT].m[3], offset, ik->handTargets[LEFT].m[3]);
    if (IK_IsCalcBone(ik, IKBONE_R_WRIST))
        Vec3Add(ik->handTargets[RIGHT].m[3], offset, ik->handTargets[RIGHT].m[3]);
    if (ik->recoilAngle > 0.0f)
    {
        const float angles[3] = { upAngle * lerp, 0.0f, 0.0f };
        float axis[3][3];
        AnglesToAxis(angles, axis);
        IK_MatrixRotate(axis, &ik->handTargets[RIGHT]);
        MoveLeftHandWithRight(ik);
    }
    if (IKImport_IsServer(ik) || (!IKImport_IsExternalView(ik) && ads != 0.0f))
        return;
    // IKImport_Get_Torso_Recoil_Dvars, jb_mp_s: 0x10330560
    const float amp = ikv.ik_recoil_torso_amp.value == 0.0f ? ik->recoilFrac : ikv.ik_recoil_torso_amp.value;
    const float amount = (float)((float)((double)amp * lerp) * ((1.0 - ads) * 0.800000011920929 + 0.2000000029802322));
    const BGDvar *const angles[5] = { &ikv.ik_recoil_torso_spine1, &ikv.ik_recoil_torso_spine2,
        &ikv.ik_recoil_torso_spine3, &ikv.ik_recoil_torso_neck, &ikv.ik_recoil_torso_head };
    for (int32_t i = 0; i < 5; ++i)
        RotateBoneScaled(ik, IKBONE_SPINELOWER + i, angles[i]->vector, amount, true);
    float &x = ik->current[IKBONE_MAINROOT].m[3][0];
    x = (float)(x - amount * 0.699999988079071);
}

// The barrel goes up 80 ms after a shot, for 400 ms.
static void UpdateRecoilAngle(IKState *ik, float cap)
{
    if (!ik->shotTime)
        return;
    const int32_t since = ik->time - ik->shotTime;
    if (since >= 80)
    {
        if (since < 480)
        {
            const float turn = (float)((double)IK_Pow((since - 80) / 400.0, 0.7f) * 3.141592741012573);
            ik->recoilAngle = std::sin(turn) * (ik->recoilFrac * cap);
        }
    }
    else if (ik->recoilAngle > 0.0f)
    {
        ik->recoilAngle = 0.0f;
    }
}

static bool CanRecoil(const IKState *ik)
{
    return IK_IsBoneAnimated(ik, IKBONE_L_WRIST) && IK_IsBoneAnimated(ik, IKBONE_WEAPON) && HasHandToMove(ik);
}

// For weapons without values of their own, and for all in cover. jb_mp_s: 0x1043F630
static void IK_Layer_WeaponRecoilGeneric(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_RECOIL_GENERIC, 0.3f);
    ikRecoilData_t recoil;
    if (!IKImport_GetRecoilData(&recoil))
        return;
    if (recoil.force != 0.0f && !(ikEntity.ps && ikEntity.ps->coverState.flags & COVER_IN_COVER))
        return;
    if (!CanRecoil(ik))
        return;
    const float deltaTime = (float)((ik->time - ik->recoilGenericTime) * 0.001000000047497451);
    ik->recoilGenericTime = ik->time;
    if (lerp <= 0.0f)
        return;
    ik->changed = true;
    const bool inCover = IKImport_IsInCover();
    if (deltaTime > 0.0f)
    {
        if (ik->recoilStartTime > ik->time - 100)
        {
            ik->recoilFrac = (float)(deltaTime * 1000.0 / 100.0 + ik->recoilFrac);
            if (ik->recoilFrac > 1.0f)
            {
                ik->recoilFrac = 1.0f;
                ik->recoilStartTime = 0;
            }
        }
        else if (ik->recoilFrac > 0.0f)
        {
            ik->recoilFrac = std::max((float)(ik->recoilFrac - deltaTime * 1000.0 / 300.0), 0.0f);
        }
        UpdateRecoilAngle(ik, inCover ? 12.0f : 5.0f);
    }
    const float ads = inCover ? 1.0f : ikEntity.adsFrac;
    const float kick = inCover ? -6.0f : (float)(ads * -0.5 - (1.0 - ads) * 4.0);
    ApplyRecoil(ik, lerp, ads, kick, inCover ? -ik->recoilAngle : (float)((1.0 - ads) * -ik->recoilAngle));
}

// jb_mp_s: 0x1043E540
static void IK_Layer_WeaponRecoilDefined(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_RECOIL_DEFINED, 0.3f);
    ikRecoilData_t recoil;
    if (!IKImport_GetRecoilData(&recoil) || recoil.force <= 0.0f || !CanRecoil(ik))
        return;
    const float deltaTime = (float)((ik->time - ik->recoilDefinedTime) * 0.001000000047497451);
    ik->recoilDefinedTime = ik->time;
    if (lerp <= 0.0f)
        return;
    ik->changed = true;
    if (ik->recoilStartTime)
    {
        ik->recoilSpeed = recoil.force;
        ik->recoilStartTime = 0;
    }
    if (deltaTime > 0.0f)
    {
        if (ik->recoilSpeed > 0.0f)
        {
            ik->recoilFrac = (float)((double)ik->recoilSpeed * deltaTime + ik->recoilFrac);
            if (ik->recoilFrac > 1.0f)
            {
                ik->recoilFrac = 1.0f;
                ik->recoilSpeed = 0.0f;
            }
            ik->recoilSpeed = std::max((float)(ik->recoilSpeed - (double)recoil.forceDecel * deltaTime), 0.0f);
        }
        const float rate = (float)((1.0 - ik->recoilFrac) * recoil.returnBaseRate
            + (double)ik->recoilFrac * recoil.returnMaxRate);
        ik->recoilFrac = std::max((float)(ik->recoilFrac - (double)rate * deltaTime), 0.0f);
        UpdateRecoilAngle(ik, recoil.angularCap);
    }
    const float ads = ikEntity.adsFrac;
    ApplyRecoil(ik, lerp, ads, (float)(ads * -0.5 - (1.0 - ads) * 4.0), (float)(-ik->recoilAngle * (1.0 - ads)));
}

// Where the weapon is held in the view: its values are in the weapon file. jb_mp_s: 0x10436660
static void IK_Layer_WeaponOffset(IKState *ik)
{
    const float layerLerp = IKImport_GetLayerLerp(ik, IKLAYER_WEAPON_OFFSET, 0.3f);
    const double hip = 1.0 - ikEntity.adsFrac;
    const float wall = IKImport_GetLayerLerp(ik, IKLAYER_GUN_DROP_WALL, 0.3f);
    float lerp = (float)((1.0 - wall * hip) * layerLerp);
    if (lerp <= 0.0f)
        return;
    ik->changed = true;
    if (!IK_IsBoneAnimated(ik, IKBONE_L_WRIST) || !IK_IsBoneAnimated(ik, IKBONE_WEAPON)
        || !IK_IsCalcBone(ik, IKBONE_R_WRIST))
        return;
    IKMatrix &hand = ik->handTargets[RIGHT];
    float offset[3], angles[3];
    lerp = (float)((double)IKImport_GetWeaponOffset(ik, offset, angles) * lerp);
    if (lerp > 0.001f)
    {
        float viewAngles[3], moved[3];
        IKImport_GetPlayerViewAngles(viewAngles, false);
        Vec3Scale(offset, lerp, offset);
        ViewToEntity(viewAngles, offset, moved);
        Vec3Add(hand.m[3], moved, hand.m[3]);
    }
    if (angles[0] != 0.0f || angles[1] != 0.0f || angles[2] != 0.0f)
    {
        // Turns about the sight.
        const float *const sight = ikEntity.weapDef->ikWeaponSightOffset;
        const float zero[3] = {};
        float axis[3][3];
        Vec3Scale(angles, lerp, angles);
        AnglesToAxis(angles, axis);
        IKMatrix turn, weapon, inWeapon;
        IK_MatrixFromAxis(axis, zero, &turn);
        IK_CalcWorldMatrix(ik, IKBONE_WEAPON, ik->current, &weapon);
        for (int32_t i = 0; i < 3; ++i)
            Vec3Mad(weapon.m[3], sight[i], weapon.m[i], weapon.m[3]);
        IK_CalcLocalMatrix(hand, weapon, &inWeapon);
        IK_MatrixMultiply(inWeapon, turn, &inWeapon);
        IK_MatrixMultiply(inWeapon, weapon, &hand);
    }
    if (IK_IsCalcBone(ik, IKBONE_L_WRIST))
        MoveLeftHandWithRight(ik);
}

// jb_mp_s: 0x10437E00
static void IK_Layer_LeftHandOnGun(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_LEFT_HAND_ON_GUN, 0.3f);
    if (ikv.ik_hand_test.enabled || !IK_IsBoneAnimated(ik, IKBONE_R_WRIST) || !IK_IsBoneAnimated(ik, IKBONE_WEAPON)
        || !IK_IsCalcBone(ik, IKBONE_WEAPON) || !IK_IsCalcBone(ik, IKBONE_L_WRIST) || lerp <= 0.0f)
        return;
    ik->changed = true;
    IKMatrix tag, weapon, hand;
    if (IKImport_GetWeaponTagMat(ik, IKMISCBONE_RIGHT_HAND, &tag))
    {
        ik->rightHandTag = tag;
    }
    else
    {
        const float *const first = ik->rightHandTag.m[0];
        if (first[0] == 0.0f && first[1] == 0.0f && first[2] == 0.0f)
            return;
        tag = ik->rightHandTag;
    }
    IK_CalcWorldMatrix(ik, IKBONE_WEAPON, ik->current, &weapon);
    IK_MatrixMultiply(tag, weapon, &hand);
    if (lerp < 1.0f)
        IK_MatrixLerp(ik->handTargets[RIGHT], hand, lerp, &hand);
    IK_CalcLocalMatrix(weapon, hand, &ik->current[IKBONE_WEAPON]);
    ik->handTargets[RIGHT] = hand;
}

// jb_mp_s: 0x10433B70
static void IK_Layer_MovementEffects(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_MOVEMENT_EFFECTS, 0.3f);
    if (!HasHandToMove(ik))
        return;
    float pelvis[3], weapon[3];
    if (!IKImport_GetMovementEffects(ik, pelvis, weapon) || lerp <= 0.0f)
        return;
    Vec3Scale(weapon, lerp, weapon);
    MoveHands(ik, weapon);
    Vec3Scale(pelvis, lerp, pelvis);
    MoveBody(ik, pelvis);
    IK_ClearWorldCache(ik);
}

// The weapon goes down in front of a wall. jb_mp_s: 0x1042ABC0
static void IK_Layer_GunDropWall(IKState *ik)
{
    const float layerLerp = IKImport_GetLayerLerp(ik, IKLAYER_GUN_DROP_WALL, 0.2f);
    const float lerp = (float)((1.0 - ikEntity.adsFrac) * layerLerp);
    if (!IK_IsCalcBone(ik, IKBONE_WEAPON) || lerp <= 0.0f)
        return;
    ik->changed = true;
    static constexpr float reloading[3] = { -2.0f, 0.0f, -9.0f };
    float viewAngles[3], offset[3], moved[3];
    IKImport_GetPlayerViewAngles(viewAngles, false);
    IKImport_GetWeaponDropWallVec(offset);
    bg_math::Vec3Lerp(offset, reloading, IKImport_GetLayerLerp(ik, IKLAYER_RELOAD, 0.2f), offset);
    const float level = (float)(1.0 - IK_Clamp01(std::fabs(viewAngles[0]) / 90.0));
    Vec3Scale(offset, (float)((double)level * lerp), offset);
    ViewToEntity(viewAngles, offset, moved);
    MoveHands(ik, moved);
    KeepLeftHand(ik);
}

// The weapon goes down before it is put away for something else.
static void DropWeapon(IKState *ik, float back, float pitch)
{
    ik->changed = true;
    float viewAngles[3], moved[3];
    IKImport_GetPlayerViewAngles(viewAngles, false);
    const float down[3] = { 0.0f, 0.0f, back };
    ViewToEntity(viewAngles, down, moved);
    MoveHands(ik, moved);
    IKMatrix weapon, handInWeapon;
    IK_CalcWorldMatrix(ik, IKBONE_WEAPON, ik->current, &weapon);
    IK_CalcLocalMatrix(ik->handTargets[RIGHT], weapon, &handInWeapon);
    const float angles[3] = { pitch, 0.0f, 0.0f };
    IK_RotateBone(ik, IKBONE_WEAPON, angles, true);
    IK_CalcWorldMatrix(ik, IKBONE_WEAPON, ik->current, &weapon);
    IK_MatrixMultiply(handInWeapon, weapon, &ik->handTargets[RIGHT]);
    MoveLeftHandWithRight(ik);
}

// jb_mp_s: 0x1042BFA0
static void IK_Layer_ScriptedWeapon(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_SCRIPTED_WEAPON, 0.40000001f);
    if (IK_IsCalcBone(ik, IKBONE_WEAPON) && lerp > 0.0f && lerp < 0.9900000095367432)
        DropWeapon(ik, (float)(lerp * -8.0), (float)(lerp * -20.0));
}

// jb_mp_s: 0x1042B0E0
static void IK_Layer_TraverseWeapon(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_TRAVERSE_WEAPON, 0.7f);
    if (IK_IsCalcBone(ik, IKBONE_WEAPON) && lerp > 0.0f && lerp < 0.9900000095367432)
        DropWeapon(ik, (float)(lerp * -10.0), (float)(lerp * -20.0));
}

// jb_mp_s: 0x104330E0
static void IK_Layer_SprintWeapon(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_SPRINT_WEAPON, 0.25f);
    if (lerp <= 0.0f)
        return;
    ik->changed = true;
    struct Pose
    {
        float offset[3];
        float angles[3];
    };
    static constexpr Pose pistol = { { 2.0f, -1.0f, -3.0f }, { -25.0f, 0.0f, 10.0f } };
    static constexpr Pose rocketLauncher = { { 8.0f, -2.0f, -3.0f }, { -15.0f, 70.0f, -15.0f } };
    static constexpr Pose others = { { 6.0f, -2.0f, -5.0f }, { -15.0f, 70.0f, -15.0f } };
    const Pose &pose = IKImport_IsWeaponClass(WEAPCLASS_PISTOL) ? pistol
        : IKImport_IsWeaponClass(WEAPCLASS_ROCKETLAUNCHER)      ? rocketLauncher
                                                                : others;
    Vec3Mad(ik->handTargets[RIGHT].m[3], lerp, pose.offset, ik->handTargets[RIGHT].m[3]);
    RotateBoneScaled(ik, IKBONE_R_WRIST, pose.angles, lerp, true);
    MoveLeftHandWithRight(ik);
}

// The left forearm takes over the turn of the wrist. jb_mp_s: 0x1042A880
static void IK_Layer_LeftArmOrient(IKState *ik)
{
    if (IKImport_GetLayerLerp(ik, IKLAYER_LEFT_ARM_ORIENT, 0.3f) <= 0.0f)
        return;
    ik->changed = true;
    float axis[3][3], wrist[3], twist[3];
    IK_MatrixGetAxis(ik->current[IKBONE_L_WRIST], axis);
    AxisToAngles(axis, wrist);
    IK_MatrixGetAxis(ik->before[IKBONE_L_WRIST_TWIST], axis);
    AxisToAngles(axis, twist);
    const float angles[3] = { 0.0f, 0.0f, (float)((float)((double)wrist[2] - twist[2]) * 0.6000000238418579) };
    IK_RotateBone(ik, IKBONE_L_WRIST_TWIST, angles, true);
}

// ---- the body ----

// The body leans over when it is low. jb_mp_s: 0x10433D80
static void IK_Layer_CrouchPose(IKState *ik)
{
    const float layerLerp = IKImport_GetLayerLerp(ik, IKLAYER_CROUCH_POSE, 0.3f);
    if (!IK_IsBoneAnimated(ik, IKBONE_L_WRIST) || !IK_IsBoneAnimated(ik, IKBONE_R_WRIST) || !HasHandToMove(ik)
        || !IK_IsCalcBone(ik, IKBONE_HEAD) || layerLerp <= 0.0f)
        return;
    ik->changed = true;
    const float lerp = (float)((double)IKImport_GetLayerLerp(ik, IKLAYER_CROUCH, 0.3f) * layerLerp);
    IKMatrix head, rightInHead;
    IK_CalcWorldMatrix(ik, IKBONE_HEAD, ik->current, &head);
    IK_CalcLocalMatrix(ik->handTargets[RIGHT], head, &rightInHead);
    static constexpr float pitch[6] = { 10.0f, 15.0f, 10.0f, 5.0f, -25.0f, -15.0f }; // for bones 1 to 6
    for (int32_t i = 0; i < 6; ++i)
    {
        const float angles[3] = { pitch[i] * lerp, 0.0f, 0.0f };
        IK_RotateBone(ik, IKBONE_MAINROOT + i, angles, false);
    }
    static constexpr float back[3] = { -2.0f, 0.0f, -3.0f };
    Vec3Mad(ik->current[IKBONE_MAINROOT].m[3], lerp, back, ik->current[IKBONE_MAINROOT].m[3]);
    IK_ClearWorldCache(ik);
    IK_CalcWorldMatrix(ik, IKBONE_HEAD, ik->current, &head);
    IK_MatrixMultiply(rightInHead, head, &ik->handTargets[RIGHT]);
    MoveLeftHandWithRight(ik);
}

// The whole body is some units behind the origin. jb_mp_s: 0x1042AA60
static void IK_Layer_BodyBack(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_BODY_BACK, 0.3f);
    if (lerp <= 0.0f)
        return;
    ik->changed = true;
    const float crouch = IKImport_GetLayerLerp(ik, IKLAYER_CROUCH, 0.3f);
    const float back = (float)((float)(crouch * -12.0 - (1.0 - crouch) * 4.0) * (double)lerp);
    if (IK_IsCalcBone(ik, IKBONE_TAG_ORIGIN))
    {
        ik->current[IKBONE_TAG_ORIGIN].m[3][0] = back;
        IK_ClearWorldCache(ik);
    }
    for (IKMatrix *mat : { &ik->handTargets[LEFT], &ik->handTargets[RIGHT], &ik->footTargets[LEFT],
             &ik->footTargets[RIGHT] })
        mat->m[3][0] += back;
}

// The feet stay on their places while the player turns, and step after him. jb_mp_s: 0x1043A1B0
static void IK_Layer_FootPlant(IKState *ik)
{
    ikLerpInfo_t &layer = ik->layers[IKLAYER_FOOT_PLANT];
    const bool crouchedInCover = ikEntity.crouching && IKImport_GetStance(ik) == IKSTANCE_COVER;
    const bool wasOn = layer.lerp != 0.0f;
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_FOOT_PLANT, crouchedInCover ? 1.4f : 0.7f);
    if ((!IK_IsCalcBone(ik, IKBONE_L_FOOT) && !IK_IsCalcBone(ik, IKBONE_R_FOOT)) || lerp <= 0.0f)
        return;
    ik->changed = true;
    IKMatrix (&feet)[2] = ik->footTargets;
    const float heights[2] = { feet[0].m[3][2], feet[1].m[3][2] };
    const auto middle = [&](int32_t axis) { return (float)(((double)feet[0].m[3][axis] + feet[1].m[3][axis]) * 0.5); };
    IKMatrix body;
    IK_CalcWorldMatrix(ik, IKBONE_MAINROOT, ik->current, &body);
    const float bodyOffset[2] = { body.m[3][0] - middle(0), body.m[3][1] - middle(1) };
    if (!wasOn)
    {
        for (int32_t i = 0; i < 2; ++i)
            IK_MatrixMultiply(feet[i], ik->entityMatrix, &ik->plantedFeet[i]);
    }

    if (lerp < 1.0f && !layer.enabled)
    {
        // One foot after the other goes to its new place.
        static constexpr float phases[2][2][2] = { { { 0.0f, 0.5f }, { 0.6f, 1.0f } }, { { 0.0f, 0.6f }, { 0.65f, 1.0f } } };
        const auto &phase = phases[ik->layers[IKLAYER_CROUCH].enabled];
        const float time = (float)(1.0 - lerp);
        for (int32_t step = 0; step < 2; ++step)
        {
            const int32_t foot = step ? ik->stepFoot == 0 : ik->stepFoot;
            const float fraction = IK_Clamp01(((double)time - phase[step][0]) / ((double)phase[step][1] - phase[step][0]));
            if (step == 0)
            {
                if (fraction < 1.0f)
                {
                    for (int32_t i = 0; i < 2; ++i)
                        IK_MatrixMultiply(feet[i], ik->entityMatrix, &ik->plantedFeetNext[i]);
                    Vec3Copy(ik->entityMatrix.m[3], ik->stepOrigin);
                    ik->stepping = true;
                }
                else if (ik->stepping)
                {
                    float moved[3];
                    bg_math::Vec3Sub(ik->stepOrigin, ik->entityMatrix.m[3], moved);
                    if (bg_math::Vec3Length(moved) > 0.5f)
                        ik->stepping = false;
                    else
                        IK_MatrixMultiply(feet[!foot], ik->entityMatrix, &ik->plantedFeetNext[!foot]);
                }
            }
            IKMatrix from, to = feet[foot];
            if (ik->stepping)
                IK_CalcLocalMatrix(ik->plantedFeetNext[foot], ik->entityMatrix, &to);
            const float height = feet[foot].m[3][2];
            IK_CalcLocalMatrix(ik->plantedFeet[foot], ik->entityMatrix, &from);
            IK_MatrixLerp(from, to, fraction, &feet[foot]);
            feet[foot].m[3][2] = height;
            if (ik->stepping && IKImport_GetStance(ik) != IKSTANCE_COVER)
            {
                const float lift = (float)((float)std::sin((double)(float)(fraction * 3.141592741012573)) * 1.200000047683716);
                feet[foot].m[3][2] = height + lift;
                if (IKImport_IsExternalView(ik))
                {
                    float &z = ik->current[IKBONE_MAINROOT].m[3][2];
                    z = (float)(lift * 0.5 + z);
                }
            }
        }
    }
    else
    {
        for (int32_t i = 0; i < 2; ++i)
        {
            const float height = feet[i].m[3][2];
            IK_CalcLocalMatrix(ik->plantedFeet[i], ik->entityMatrix, &feet[i]);
            feet[i].m[3][2] = height;
        }
    }

    // The knees between the feet and the body.
    const float crouch = ik->layers[IKLAYER_CROUCH].lerp;
    float viewAngles[3];
    IKImport_GetPlayerViewAngles(viewAngles, true);
    const float turned = bg_math::AngleSubtract(ik->footYaw, viewAngles[1]);
    const float thighs[3] = { 0.0f,
        (float)((double)turned * (float)((double)(float)((1.0 - crouch) * 0.6000000238418579 + crouch) * lerp)), 0.0f };
    IK_RotateBone(ik, IKBONE_L_THIGH, thighs, false);
    IK_RotateBone(ik, IKBONE_R_THIGH, thighs, false);
    if (!IKImport_IsServer(ik) && IKImport_IsExternalView(ik) && IKImport_GetStance(ik) != IKSTANCE_COVER)
    {
        const float amount = (float)((float)(1.0 - crouch + crouch * 1.200000047683716) * (double)lerp);
        float offset[3] = {};
        for (int32_t i = 0; i < 2; ++i)
            offset[i] = (float)((double)(float)((double)(float)((double)bodyOffset[i] + middle(i)) - body.m[3][i]) * amount);
        MoveBody(ik, offset);
        MoveHands(ik, offset);
    }
    for (int32_t i = 0; i < 2; ++i)
        feet[i].m[3][2] = std::max(feet[i].m[3][2], heights[i]);
    IK_ClearWorldCache(ik);
}

// Puts the feet on what is under them. jb_mp_s: 0x1043C850
static void IK_Layer_Terrain(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_TERRAIN, 0.3f);
    if (!ik->haveJoints)
        return;
    IKMatrix (&feet)[2] = ik->footTargets;
    const bool canMove = IK_IsBoneAnimated(ik, IKBONE_L_FOOT) && IK_IsBoneAnimated(ik, IKBONE_R_FOOT);
    if (ikv.ik_foot_test.enabled)
    {
        if (!canMove || !IK_IsCalcBone(ik, IKBONE_L_FOOT))
            return;
        ik->terrainTime = ik->time;
        const float swing = (float)std::fabs(ik->time % 2000 - 1000.0);
        feet[0].m[3][2] = (float)(swing * 6.0 / 1000.0 + feet[0].m[3][2]);
        feet[1].m[3][2] = (float)((1.0 - swing / 1000.0) * 6.0 + feet[1].m[3][2]);
        return;
    }
    if (!IKImport_IsTerrainEnabled(ik) || !canMove
        || (!IK_IsCalcBone(ik, IKBONE_L_FOOT) && !IK_IsCalcBone(ik, IKBONE_R_FOOT)))
        return;
    float deltaTime = (float)((ik->time - ik->terrainTime) * 0.001000000047497451);
    ik->terrainTime = ik->time;
    if (lerp <= 0.0f)
        return;
    ik->changed = true;

    const float floorZ = ik->entityMatrix.m[3][2];
    IKMatrix body;
    IK_CalcWorldMatrix(ik, IKBONE_MAINROOT, ik->current, &body);
    const bool smooth = std::fabs((float)((double)floorZ - ik->entityHeight)) < 48.0f
        && ik->teleportTime <= ik->time - 1000;
    ik->entityHeight = floorZ;
    const float speed = std::min(bg_math::Vec3Length(ikEntity.velocity), 200.0f);
    const float baseRate = (float)(speed * 2.0 / 200.0 + 1.0);
    const float legLength = (float)((double)ik->joints[2].lowerLength + ik->joints[2].upperLength + ik->ankleHeight - 3.0);
    IKMatrix inWorld[2];
    for (int32_t i = 0; i < 2; ++i)
        IK_MatrixMultiply(feet[i], ik->entityMatrix, &inWorld[i]);

    float lowest = 9999999.0f;
    bool noGround = false; // stays for the other foot, as in the DLL
    for (int32_t i = 0; i < 2; ++i)
    {
        float &footZ = feet[i].m[3][2];
        // From above the toes
        const double side = i == 0 ? 5.0 : -5.0;
        const float start[3] = { (float)(inWorld[i].m[1][0] * side + inWorld[i].m[3][0]),
            (float)(inWorld[i].m[1][1] * side + inWorld[i].m[3][1]), (float)(floorZ + 22.0) };
        const float end[3] = { start[0], start[1], (float)((double)floorZ - ik->ankleHeight - 20.0) };
        if (!IKImport_IsOnGround(ik))
            ik->noGroundEndTime = ik->time + 300;
        float ground = 0.0f;
        bool found = false;
        if (ik->noGroundEndTime < ik->time)
        {
            if (!g_ikHooks.canTrace())
            {
                ground = ik->footGround[i];
                found = true;
            }
            for (float size = 6.0f; size < 10.0f && !found; size += 2.0f)
            {
                const IKTraceResult trace = g_ikHooks.trace(ik->clientNum, start, end, size, 0x2814811);
                if (trace.fraction >= 1.0f && !trace.startsolid)
                    continue;
                found = true;
                const float hitZ = (float)(((double)end[2] - start[2]) * trace.fraction + start[2]);
                ground = (float)((double)hitZ - size);
                if (footZ > ik->ankleHeight && ground > floorZ)
                {
                    const float high = std::min((float)(((double)ground - floorZ) * 0.0625), 1.0f);
                    ground = (float)(ground - ((double)footZ - ik->ankleHeight) * high);
                }
                ik->footGroundTraced[i] = hitZ;
            }
        }
        if (!found)
        {
            ground = inWorld[i].m[3][2] - footZ;
            noGround = true;
        }
        if (smooth)
        {
            const float last = ik->footGround[i];
            const float step = (float)((double)ground - last);
            // The DLL means to go faster over steps of more than 32 units, but compares a value with itself.
            const float rate = noGround ? (float)(baseRate + 10.0) : std::min(baseRate, 3.0f);
            deltaTime = (float)((double)rate * deltaTime);
            const float power = (float)(std::fabs(step) / (12.0 / rate));
            if (step > 0.0f)
            {
                const float up = std::min(IK_Pow(step, bg_math::ClampFloat(power, 0.75f, 1.2f)),
                    (float)(deltaTime * 55.0));
                ground = std::min(ground, (float)((double)last + up));
            }
            else
            {
                const float down = std::max(-IK_Pow(-step, bg_math::ClampFloat(power, 0.5f, 1.2f)),
                    (float)(deltaTime * -55.0));
                ground = std::max(ground, (float)((double)last + down));
            }
        }
        footZ = (float)(((double)ground - floorZ) * lerp + footZ);
        lowest = std::min(lowest, ground);
        ik->footGround[i] = ground;
    }

    // A leg does not reach further down than 18 units below the other.
    const float *const grounds = ik->footGround;
    if (std::fabs((float)((double)grounds[0] - grounds[1])) > 18.0f)
    {
        const int32_t low = grounds[0] > grounds[1] ? 1 : 0;
        const float up = (float)(((double)grounds[!low] - grounds[low]) * lerp - 18.0);
        feet[low].m[3][2] += up;
        ik->footGround[low] += up;
        lowest = (float)((double)up + lowest);
    }
    if (!IK_IsCalcBone(ik, IKBONE_MAINROOT))
        return;
    // Not higher than the legs reach, and not lower than 4 units.
    const float highest = (float)((double)legLength + lowest - floorZ);
    const float lowestBody = (float)(lowest + 4.0 - floorZ);
    float offset[3] = {};
    if (body.m[3][2] > highest)
        offset[2] = (float)(((double)highest - body.m[3][2]) * lerp);
    else if (lowestBody > body.m[3][2])
        offset[2] = (float)(((double)lowestBody - body.m[3][2]) * lerp);
    MoveBody(ik, offset);
    MoveHands(ik, offset);
    IK_ClearWorldCache(ik);
}

// ---- cover ----

// jb_mp_s: 0x10430110
static void IK_Layer_CoverAim(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_COVER_AIM, 0.3f);
    if (!IK_IsBoneAnimated(ik, IKBONE_WEAPON) || lerp <= 0.0f)
        return;
    ik->changed = true;
    static constexpr float scale[3] = { 0.1f, 0.2f, 0.7f };
    float viewAngles[3];
    IKImport_GetPlayerViewAngles(viewAngles, false);
    IKMatrix before, after;
    IK_CalcWorldMatrix(ik, IKBONE_R_WRIST, ik->current, &before);
    for (int32_t i = 0; i < 3; ++i)
        RotateBoneScaled(ik, IKBONE_SPINELOWER + i, viewAngles, (float)((double)scale[i] * lerp), false);
    IK_CalcWorldMatrix(ik, IKBONE_R_WRIST, ik->current, &after);
    IK_CalcLocalMatrix(after, before, &after);
    IK_MatrixMultiply(after, ik->handTargets[RIGHT], &ik->handTargets[RIGHT]);
    MoveLeftHandWithRight(ik);
}

// Over the edge of a low cover. jb_mp_s: 0x1042CF50
static void IK_Layer_LowCoverAim(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_LOW_COVER_AIM, 0.3f);
    const float side = IKImport_GetLayerLerp(ik, IKLAYER_LOW_COVER_AIM_SIDE, 1.0f);
    if (!IK_IsBoneAnimated(ik, IKBONE_WEAPON) || lerp <= 0.0f)
        return;
    ik->changed = true;
    float viewAngles[3];
    IKImport_GetPlayerViewAngles(viewAngles, false);
    Vec3Scale(viewAngles, lerp, viewAngles);
    const auto soften = [](float value) {
        return value < 0.15000001f ? (float)(IK_Pow(value / 0.1500000059604645, 1.5) * 0.1500000059604645) : value;
    };
    float amount = soften(IK_Pow(std::fabs(viewAngles[0]) / 90.0, 0.7f));
    const bool down = viewAngles[0] >= 0.0f;
    const bool pistol = IKImport_IsWeaponClass(WEAPCLASS_PISTOL);

    // The weapon turns about a point in front of it or behind it.
    IKMatrix &hand = ik->handTargets[RIGHT];
    IKMatrix pivot, inPivot;
    IK_MatrixMultiply(ik->current[IKBONE_WEAPON], hand, &pivot);
    Vec3Mad(pivot.m[3], down ? 22.0 : -10.0, pivot.m[0], pivot.m[3]);
    IK_CalcLocalMatrix(hand, pivot, &inPivot);
    float axis[3][3];
    AnglesToAxis(viewAngles, axis);
    IK_MatrixRotate(axis, &pivot);
    IK_MatrixMultiply(inPivot, pivot, &hand);

    float offset[3];
    if (down)
    {
        static constexpr float offsets[2][3] = { { 10.0f, -4.0f, -8.0f }, { 4.0f, 0.0f, -12.0f } };
        Vec3Copy(offsets[pistol], offset);
    }
    else
    {
        static constexpr float offsets[2][2][3] = { { { -2.0f, -5.0f, -18.0f }, { -4.0f, 0.0f, -8.0f } },
            { { -2.0f, -5.0f, -28.0f }, { -4.0f, 0.0f, -18.0f } } };
        Vec3Copy(offsets[side > 0.0f][pistol], offset);
        if (!IKImport_IsLeftSideCover())
            offset[1] = -offset[1];
    }
    Vec3Mad(hand.m[3], amount, offset, hand.m[3]);
    if (!down && side > 0.0f && pistol && IKImport_IsLeftSideCover())
        KeepLeftHand(ik);
    else
        MoveLeftHandWithRight(ik);

    static constexpr float bodyOffsets[2][3] = { { 0.0f, 0.0f, -5.0f }, { 4.0f, 0.0f, 20.0f } };
    if (!down)
        amount = soften(std::fabs((float)(viewAngles[0] / 90.0)));
    float *const bodyPos = ik->current[IKBONE_MAINROOT].m[3];
    Vec3Mad(bodyPos, amount, bodyOffsets[down], bodyPos);
    IK_ClearWorldCache(ik);
    static constexpr float scales[2][4] = { { 0.1f, 0.1f, 0.2f, 0.2f }, { 0.4f, 0.2f, 0.1f, 0.1f } }; // bones 2 to 5
    for (int32_t i = 0; i < 4; ++i)
        RotateBoneScaled(ik, IKBONE_SPINELOWER + i, viewAngles, (float)((double)scales[down][i] * lerp), false);
}

// jb_mp_s: 0x1042CE30
static void IK_Layer_CoverDuck(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_COVER_DUCK, 0.3f);
    if (lerp <= 0.0f)
        return;
    ik->changed = true;
    if (!IK_IsBoneAnimated(ik, IKBONE_WEAPON))
        return;
    static constexpr float scale[3] = { 0.6f, 0.3f, 0.1f };
    for (int32_t i = 0; i < 3; ++i)
    {
        const float angles[3] = { (float)((double)scale[i] * lerp * 10.0), 0.0f, 0.0f };
        IK_RotateBone(ik, IKBONE_SPINELOWER + i, angles, true);
    }
    if (IK_IsCalcBone(ik, IKBONE_MAINROOT))
    {
        float &z = ik->current[IKBONE_MAINROOT].m[3][2];
        z = (float)(z - lerp * 3.0);
    }
}

static void BlendRotation(IKMatrix *mat, const float *angles, float lerp)
{
    float axis[3][3];
    AnglesToAxis(angles, axis);
    if (lerp >= 1.0f)
    {
        IK_MatrixSetAxis(axis, mat);
        return;
    }
    IKMatrix goal;
    IK_MatrixFromAxis(axis, mat->m[3], &goal);
    IK_MatrixLerp(*mat, goal, lerp, mat);
}

// Remembers how the left hand holds the weapon, and keeps it so in cover. jb_mp_s: 0x10438660
static void IK_Layer_StabilizeCoverForegrip(IKState *ik)
{
    const float lerp = IKImport_GetLayerLerp(ik, IKLAYER_COVER_FOREGRIP, 0.2f);
    if (!IK_IsBoneAnimated(ik, IKBONE_L_WRIST) || !IK_IsBoneAnimated(ik, IKBONE_WEAPON) || ikv.ik_hand_test.enabled
        || !ik->haveJoints)
        return;
    const bool remember = lerp == 0.0f;
    float axis[3][3];
    if (IK_IsCalcBone(ik, IKBONE_L_WRIST))
    {
        IKMatrix weapon, hand;
        if (remember)
        {
            IK_CalcWorldMatrix(ik, IKBONE_WEAPON, ik->current, &weapon);
            IK_CalcLocalMatrix(ik->handTargets[LEFT], weapon, &hand);
            IK_MatrixGetAxis(hand, axis);
            AxisToAngles(axis, ik->foregripAngles);
            Vec3Copy(hand.m[3], ik->foregripOffset);
            ik->haveForegrip = true;
        }
        if (lerp > 0.0f)
        {
            AnglesToAxis(ik->foregripAngles, axis);
            IK_MatrixFromAxis(axis, ik->foregripOffset, &hand);
            IK_CalcWorldMatrix(ik, IKBONE_WEAPON, ik->current, &weapon);
            IK_MatrixMultiply(hand, weapon, &hand);
            if (lerp >= 1.0f)
                ik->handTargets[LEFT] = hand;
            else
                IK_MatrixLerp(ik->handTargets[LEFT], hand, lerp, &ik->handTargets[LEFT]);
            KeepLeftHand(ik);
        }
    }
    for (int32_t i = 0; i < 15; ++i)
    {
        const int32_t bone = IKBONE_FIRST_FINGER + i;
        if (!IK_IsBoneAnimated(ik, bone) || !IK_IsCalcBone(ik, bone))
            continue;
        if (remember)
        {
            IK_MatrixGetAxis(ik->current[bone], axis);
            AxisToAngles(axis, ik->fingerAngles[i]);
        }
        if (lerp > 0.0f)
            BlendRotation(&ik->current[bone], ik->fingerAngles[i], lerp);
    }
}

// ---- ladders and pipes ----

struct IKClimbPose
{
    float leftHand[2];
    float rightHand[2];
    float handAngles[2][3];
    float fingerAngles[30][3];
};

// jb_mp_s: 0x10575F38
static constexpr IKClimbPose s_pipePose = { { 4.0f, 2.7f }, { 4.8000002f, -3.2f },
    { { 323.0f, 352.0f, 20.0f }, { 318.0f, 22.0f, 165.0f } },
    {
        { 24.0f, 0.0f, -4.0f }, { 14.0f, 354.0f, -4.0f }, { 21.0f, 354.0f, -4.0f }, { 35.0f, 356.0f, -13.0f },
        { 320.0f, 314.0f, 84.0f }, { 0.0f, 307.0f, 3.0f }, { 1.0f, 332.0f, 1.0f }, { 0.0f, 328.0f, 0.0f },
        { 359.0f, 336.0f, -1.0f }, { 358.0f, 344.0f, -7.0f }, { 0.0f, 324.0f, 0.0f }, { 3.0f, 336.0f, 2.0f },
        { 0.0f, 312.0f, 0.0f }, { 3.0f, 307.0f, -1.0f }, { 4.0f, 358.0f, 10.0f }, { 348.0f, 341.0f, 18.0f },
        { 354.0f, 3.0f, -3.0f }, { 355.0f, 347.0f, 5.0f }, { 344.0f, 346.0f, 21.0f }, { 38.0f, 309.0f, -85.0f },
        { 0.0f, 333.0f, -4.0f }, { 358.0f, 338.0f, 1.0f }, { 0.0f, 336.0f, 0.0f }, { 1.0f, 344.0f, -2.0f },
        { 351.0f, 334.0f, -10.0f }, { 0.0f, 337.0f, -1.0f }, { 357.0f, 330.0f, 1.0f }, { 0.0f, 336.0f, 0.0f },
        { -1.0f, 338.0f, -1.0f }, { 13.0f, 7.0f, -10.0f },
    } };
// jb_mp_s: 0x105760C8
static constexpr IKClimbPose s_ladderPose = { { 4.6999998f, 10.0f }, { 4.5f, -9.5f },
    { { 330.0f, 347.0f, 11.0f }, { 326.0f, 7.0f, 166.0f } },
    {
        { 11.0f, 3.0f, -7.0f }, { 10.0f, 12.0f, 4.0f }, { 9.0f, 5.0f, -2.0f }, { 18.0f, 12.0f, -10.0f },
        { 331.0f, 307.0f, 84.0f }, { 356.0f, 349.0f, 2.0f }, { 3.0f, 351.0f, 1.0f }, { 1.0f, 349.0f, 0.0f },
        { 358.0f, 352.0f, -1.0f }, { 43.0f, 322.0f, -10.0f }, { 359.0f, 358.0f, 0.0f }, { 3.0f, 345.0f, 2.0f },
        { 0.0f, 347.0f, 0.0f }, { 0.0f, 349.0f, 0.0f }, { 32.0f, 340.0f, 35.0f }, { 345.0f, 1.0f, 10.0f },
        { 352.0f, 3.0f, -6.0f }, { 352.0f, 6.0f, 1.0f }, { 342.0f, 1.0f, 17.0f }, { 30.0f, -60.0f, -100.0f },
        { 359.0f, 333.0f, -4.0f }, { 358.0f, 339.0f, 0.0f }, { 359.0f, 336.0f, 0.0f }, { 1.0f, 348.0f, -1.0f },
        { -40.0f, -40.0f, 20.0f }, { 0.0f, 349.0f, 0.0f }, { 355.0f, 358.0f, -1.0f }, { 359.0f, 347.0f, 0.0f },
        { 0.0f, 349.0f, 0.0f }, { 331.0f, 334.0f, -41.0f },
    } };

// The hands go round the pipe or the rung. jb_mp_s: 0x1042A260 (pipe), 0x10429C40 (ladder)
static void IK_Layer_Climb(IKState *ik, IKLayerNames layer, const IKClimbPose &pose)
{
    const float lerp = IKImport_GetLayerLerp(ik, layer, 0.001f);
    if (lerp <= 0.0f)
        return;
    ik->changed = true;
    const float (*const goals[2])[2] = { &pose.leftHand, &pose.rightHand };
    for (int32_t side = LEFT; side <= RIGHT; ++side)
    {
        float *const pos = ik->handTargets[side].m[3];
        for (int32_t i = 0; i < 2; ++i)
            pos[i] = (float)(((double)(*goals[side])[i] - pos[i]) * lerp + pos[i]);
    }
    KeepLeftHand(ik);
    for (int32_t side = LEFT; side <= RIGHT; ++side)
        BlendRotation(&ik->handTargets[side], pose.handAngles[side], lerp);
    for (int32_t i = 0; i < 30; ++i)
    {
        const int32_t bone = IKBONE_FIRST_FINGER + i;
        if (IK_IsBoneAnimated(ik, bone) && IK_IsCalcBone(ik, bone))
            BlendRotation(&ik->current[bone], pose.fingerAngles[i], lerp);
    }
}

// ---- tests ----

// jb_mp_s: 0x104298D0
static void IK_Layer_PelvisTest(IKState *ik)
{
    if (!ik->haveJoints || (!IK_IsCalcBone(ik, IKBONE_MAINROOT) && ik->pelvisTestTime == ik->time))
        return;
    ik->pelvisTestTime = ik->time;
    if (!ikv.ik_pelvis_test.enabled)
        return;
    const float swing = (float)std::sin((double)(float)((float)(ik->time / 2000.0) * 3.141592741012573));
    float &z = ik->current[IKBONE_MAINROOT].m[3][2];
    z = (float)(z - (swing * 6.0 + 6.0));
    IK_ClearWorldCache(ik);
}

// jb_mp_s: 0x104296B0
static void IK_Layer_HandTest(IKState *ik)
{
    if (!ikv.ik_hand_test.enabled || !IK_IsBoneAnimated(ik, IKBONE_L_WRIST) || !IK_IsBoneAnimated(ik, IKBONE_R_WRIST))
        return;
    ik->handTestTime = ik->time;
    const double turn = (float)(ik->time / 500.0);
    for (int32_t side = LEFT; side <= RIGHT; ++side)
    {
        if (!IK_IsCalcBone(ik, side ? IKBONE_R_WRIST : IKBONE_L_WRIST))
            continue;
        float *const pos = ik->handTargets[side].m[3];
        Vec3Mad(pos, (float)(std::sin(turn) * 5.0), ik->entityMatrix.m[0], pos);
        Vec3Mad(pos, (float)(std::cos(turn) * 3.00000011920929), ik->entityMatrix.m[2], pos);
    }
}

// ---- the limbs ----

// jb_mp_s: 0x104299A0 (arms), 0x10429AF0 (legs)
static void IK_Layer_ApplyLimb(IKState *ik, int32_t limb, IKMatrix *target)
{
    const IKJointBones &bones = ikJointBones[limb];
    const IKJointVars &joints = ik->joints[limb];
    if (!ik->haveJoints || !joints.valid || !IK_IsBoneAnimated(ik, bones.end) || !IK_IsCalcBone(ik, bones.end))
        return;
    const bool flipped = bones.end == IKBONE_L_WRIST || bones.end == IKBONE_R_FOOT;
    IKMatrix now, upper, lower, parent;
    IK_CalcWorldMatrix(ik, bones.upper, ik->current, &now);
    // A hand that is out of reach is pulled in, and its target with it.
    if (limb < 2)
        IK_SolveArm(ik, joints, flipped, target->m[3], now, &upper, &lower);
    else
        IK_SolveLeg(joints, flipped, target->m[3], now, &upper, &lower);
    IK_CalcWorldMatrix(ik, bones.parent, ik->current, &parent);
    IK_CalcLocalMatrix(upper, parent, &ik->current[bones.upper]);
    IK_CalcLocalMatrix(lower, upper, &ik->current[bones.lower]);
    IK_CalcLocalMatrix(*target, lower, &ik->current[bones.end]);
    IK_ClearWorldCache(ik);
}

// jb_mp_s: 0x10440750
void IK_ProcessLayers(IKState *ik)
{
    if (!ik->haveJoints)
        return;
    ik->changed = false;
    for (const IKJointBones &bones : ikJointBones)
    {
        if (!IK_IsBoneAnimated(ik, bones.end))
            return;
    }
    IKImport_GetLayerLerp(ik, IKLAYER_COVER_DROP_WALL, 0.0f); // nothing uses it

    IKMatrix (&hands)[2] = ik->handTargets;
    IK_CalcWorldMatrix(ik, IKBONE_L_FOOT, ik->before, &ik->footTargets[LEFT]);
    IK_CalcWorldMatrix(ik, IKBONE_R_FOOT, ik->before, &ik->footTargets[RIGHT]);
    IK_CalcWorldMatrix(ik, IKBONE_L_WRIST, ik->current, &hands[LEFT]);
    IK_CalcWorldMatrix(ik, IKBONE_R_WRIST, ik->current, &hands[RIGHT]);
    KeepLeftHand(ik);
    IKMatrix weaponInLeftHand;
    IK_MatrixMultiply(ik->current[IKBONE_WEAPON], hands[RIGHT], &weaponInLeftHand);
    IK_CalcLocalMatrix(weaponInLeftHand, hands[LEFT], &weaponInLeftHand);

    IK_Layer_Align(ik);
    IK_Layer_StraightenWrist(ik);
    IK_Layer_CoverAim(ik);
    IK_Layer_LowCoverAim(ik);
    IK_Layer_CoverDuck(ik);
    IK_Layer_WeaponRecoilGeneric(ik);
    IK_Layer_WeaponRecoilDefined(ik);
    IK_Layer_BodyBack(ik);
    IK_Layer_FootPlant(ik);
    IK_Layer_PelvisTest(ik);
    IK_Layer_Terrain(ik);
    IKImport_GetLayerLerp(ik, IKLAYER_TEST_HANDS, 0.1f); // 0x10439420: a layer that is always off
    IK_Layer_StabilizeCoverForegrip(ik);
    IK_Layer_LeftHandOnGun(ik);
    IK_Layer_HandTest(ik);
    IK_Layer_HeadPitch(ik);
    IKImport_GetLayerLerp(ik, IKLAYER_HEAD_PITCH_COVER, 0.3f); // 0x10434C80: the same
    IK_Layer_WeaponOffset(ik);
    IK_Layer_CrouchPose(ik);
    IK_Layer_MovementEffects(ik);
    IK_Layer_SprintWeapon(ik);
    IK_Layer_ScriptedWeapon(ik);
    IK_Layer_TraverseWeapon(ik);
    IK_Layer_GunDropWall(ik);
    IK_Layer_Climb(ik, IKLAYER_PIPE, s_pipePose);
    IK_Layer_Climb(ik, IKLAYER_LADDER, s_ladderPose);
    if (!ik->changed)
        return;

    IK_Layer_ApplyLimb(ik, 2, &ik->footTargets[LEFT]);
    IK_Layer_ApplyLimb(ik, 3, &ik->footTargets[RIGHT]);
    IK_Layer_ApplyLimb(ik, 0, &hands[LEFT]);
    IK_Layer_ApplyLimb(ik, 1, &hands[RIGHT]);
    if (ik->layers[IKLAYER_PIPE].lerp != 0.0f || ik->layers[IKLAYER_LADDER].lerp != 0.0f)
    {
        // Turns the right upper arm and leaves the forearm.
        static constexpr float elbowOut[3] = { 0.0f, 0.0f, -20.0f };
        IKMatrix forearm, upperArm;
        IK_CalcWorldMatrix(ik, IKBONE_R_FOREARM, ik->current, &forearm);
        IK_RotateBone(ik, IKBONE_R_UPPERARM, elbowOut, true);
        IK_CalcWorldMatrix(ik, IKBONE_R_UPPERARM, ik->current, &upperArm);
        IK_CalcLocalMatrix(forearm, upperArm, &ik->current[IKBONE_R_FOREARM]);
    }
    IK_Layer_LeftArmOrient(ik);
    if (IKImport_ApplyRightHandIK(ik))
    {
        // The phone is in the left hand.
        IKMatrix weapon;
        IK_MatrixMultiply(weaponInLeftHand, hands[LEFT], &weapon);
        IK_CalcLocalMatrix(weapon, hands[RIGHT], &ik->current[IKBONE_WEAPON]);
    }
}

} // namespace qos
