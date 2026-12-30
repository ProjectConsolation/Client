// The visible player: his model with its attachments, the animations of legs and torso that the entity state names, the
// angles that they follow, and the bones that are turned by code. For the server and the client game.

#include "bg_local.h"

#include "database/zone/zone_stream.h"
#include "xanim/dobj.h"
#include "xanim/xanim.h"
#include "xanim/xanim_math.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace qos
{

using namespace bg_math;

constexpr double MSEC_TO_SEC = 0.001000000047497451;
constexpr uint32_t EF_SETTLED = 0x80000; // my name: a corpse that was there before; it does not fall again
constexpr int32_t NO_SHADOW_ENTITY = 1023;

constexpr uint64_t MoveTypeBit(scriptAnimMoveTypes_t movetype)
{
    return 1ull << movetype;
}

// On a ladder or pipe. 0x3FC000
constexpr uint64_t CLIMB_MOVE_TYPES = MoveTypeBit(ANIM_MT_CLIMB_IDLE) | MoveTypeBit(ANIM_MT_CLIMB_UP) |
    MoveTypeBit(ANIM_MT_CLIMB_DOWN) | MoveTypeBit(ANIM_MT_CLIMB_MISC) | MoveTypeBit(ANIM_MT_CLIMB_GET_ON_TOP) |
    MoveTypeBit(ANIM_MT_CLIMB_GET_OFF_TOP) | MoveTypeBit(ANIM_MT_CLIMB_GET_ON_BOTTOM) |
    MoveTypeBit(ANIM_MT_CLIMB_GET_OFF_BOTTOM);
constexpr uint64_t PRONE_MOVE_TYPES = MoveTypeBit(ANIM_MT_IDLEPRONE) | MoveTypeBit(ANIM_MT_WALKPRONE);
// RUNCR is not among them in the DLL
constexpr uint64_t CROUCH_MOVE_TYPES = MoveTypeBit(ANIM_MT_IDLECR) | MoveTypeBit(ANIM_MT_WALKCR) |
    MoveTypeBit(ANIM_MT_STUMBLE_CROUCH_FORWARD) | MoveTypeBit(ANIM_MT_STUMBLE_CROUCH_BACKWARD);
static_assert(CLIMB_MOVE_TYPES == 0x3FC000);
static_assert(PRONE_MOVE_TYPES == 0x48);
static_assert(CROUCH_MOVE_TYPES == 0x300000000024);

static int32_t AnimIndex(int32_t animationNumber)
{
    return animationNumber & ~ANIM_TOGGLE_BIT;
}

static const animation_t *BG_GetAnimationForIndex(int32_t animIndex)
{
    if ((uint32_t)animIndex >= (uint32_t)bgs->animScriptData.numAnimations)
        BG_Error("BG_GetAnimationForIndex: index out of bounds");
    return &bgs->animScriptData.animations[animIndex];
}

// jb_mp_s: 0x102135A0
bool BG_IsCrouchingAnim(int32_t animIndex)
{
    return (BG_GetAnimationForIndex(animIndex)->movetype & CROUCH_MOVE_TYPES) != 0;
}

// Walking in any stance. jb_mp_s: 0x10213550
bool BG_IsWalkingAnim(int32_t animIndex)
{
    constexpr uint64_t WALK_MOVE_TYPES = 0x70; // WALK, WALKCR, WALKPRONE
    return (BG_GetAnimationForIndex(animIndex)->movetype & WALK_MOVE_TYPES) != 0;
}

// jb_mp_s: 0x10213500
static bool BG_IsProneAnim(int32_t animIndex)
{
    return (BG_GetAnimationForIndex(animIndex)->movetype & PRONE_MOVE_TYPES) != 0;
}

// What BG_LoadPlayerAnims wants to know, from a tree of src/xanim. For BGAnimHooks::getAnimInfo.
void BG_GetXAnimInfo(const XAnim_s *anims, uint32_t animIndex, BGAnimInfo *info)
{
    *info = {};
    info->isNode = !XAnimIsPrimitive(anims, animIndex);
    info->isLooped = XAnimIsLooped(anims, animIndex);
    if (info->isNode)
        return;
    float rot[2];
    float trans[3];
    XAnimGetRelDelta(anims, animIndex, rot, trans, 0.0f, 1.0f);
    info->length = XAnimGetLength(anims, animIndex);
    info->moveDist = Vec3Length(trans);
    info->name = XAnimGetAnimName(anims, animIndex);
}

// ---- angles ----

// Turns angle towards destination; faster when it is far away, never further from it than clampTolerance.
// jb_mp_s: 0x10213F70
static void BG_SwingAngles(float *angle, int32_t *swinging, float destination, float swingTolerance,
    float clampTolerance, float speed)
{
    if (!*swinging)
    {
        const float swing = AngleSubtract(*angle, destination);
        if (swing <= swingTolerance && swing >= -swingTolerance)
            return;
        *swinging = 1;
    }

    const float swing = AngleSubtract(destination, *angle);
    const double scale = std::max(std::fabs(swing) * 0.05000000074505806, 0.5);
    double move = (double)(float)bgs->frametime * scale * (swing < 0.0f ? -speed : speed);
    if (swing < 0.0f ? move <= swing : move >= swing)
    {
        move = swing;
        *swinging = 0;
    }
    else
    {
        *swinging = 1;
    }
    *angle = AngleNormalize360((float)(*angle + move));

    const float left = AngleSubtract(destination, *angle);
    if (left > clampTolerance)
        *angle = AngleNormalize360(destination - clampTolerance);
    else if (left < -clampTolerance)
        *angle = AngleNormalize360(destination + clampTolerance);
}

// The legs and the torso follow the view and the direction of movement. jb_mp_s: 0x10214E00
static void BG_PlayerAngles(const entityState_t *s, clientInfo_t *ci)
{
    constexpr float MAX_LEGS_YAW = 150.0f;
    constexpr float MAX_TORSO_YAW = 90.0f;
    constexpr float MAX_TORSO_YAW_FIRING = 45.0f;
    constexpr float MAX_TORSO_PITCH = 45.0f;
    constexpr float PITCH_SPEED = 0.15000001f;

    const uint32_t eFlags = s->lerp.eFlags;
    const float swingSpeed = bgv.bg_swingSpeed.value;
    const float viewYaw = AngleNormalize360(ci->playerAngles[YAW]);
    const float moveYaw = (float)((double)viewYaw + ci->lerpMoveDir);
    const bool climbing = (ci->clientConditions[ANIM_COND_MOVETYPE] & CLIMB_MOVE_TYPES) != 0;

    // The DLL first looks at what the player does to decide this, then sets all three anyway
    ci->torso.yawing = 1;
    ci->torso.pitching = 1;
    ci->legs.yawing = 1;

    float torsoYaw = viewYaw;
    float legsYaw = moveYaw;
    float maxTorsoYaw = MAX_TORSO_YAW;
    if ((eFlags & EF_DEAD) != 0)
        legsYaw = viewYaw;
    else if (climbing)
        torsoYaw = moveYaw;
    else if ((eFlags & EF_PRONE) != 0)
        torsoYaw = viewYaw;
    else if ((eFlags & EF_FIRING) != 0)
        maxTorsoYaw = MAX_TORSO_YAW_FIRING;
    else if ((eFlags & EF_AIM_DOWN_SIGHT) == 0)
        torsoYaw = (float)((double)bgv.player_move_factor_on_torso.value * ci->lerpMoveDir + viewYaw);
    BG_SwingAngles(&ci->torso.yawAngle, &ci->torso.yawing, torsoYaw, 0.0f, maxTorsoYaw, swingSpeed);

    const int32_t legsAnim = AnimIndex((int16_t)s->un3.player.legsAnim);
    if ((eFlags & EF_DEAD) != 0)
    {
        BG_SwingAngles(&ci->legs.yawAngle, &ci->legs.yawing, legsYaw, 0.0f, MAX_LEGS_YAW, swingSpeed);
    }
    else if ((eFlags & EF_PRONE) != 0)
    {
        ci->legs.yawing = 0;
        ci->legs.yawAngle = viewYaw;
    }
    else if ((BG_GetAnimationForIndex(legsAnim)->flags & (ANIMFL_STRAFE_LEFT | ANIMFL_STRAFE_RIGHT)) != 0)
    {
        // The animation itself goes sideways
        ci->legs.yawing = 0;
        BG_SwingAngles(&ci->legs.yawAngle, &ci->legs.yawing, viewYaw, 0.0f, MAX_LEGS_YAW, swingSpeed);
    }
    else
    {
        BG_SwingAngles(&ci->legs.yawAngle, &ci->legs.yawing, legsYaw, 0.0f, MAX_LEGS_YAW, swingSpeed);
    }

    if ((eFlags & EF_TURRET_ACTIVE) != 0)
        ci->legs.yawAngle = ci->torso.yawAngle = viewYaw;
    else if (climbing)
        ci->legs.yawAngle = ci->torso.yawAngle = moveYaw;

    float torsoPitch = 0.0f;
    if ((eFlags & (EF_DEAD | EF_TURRET_ACTIVE | EF_TRAVERSING)) == 0)
    {
        const double pitch = ci->playerAngles[PITCH];
        torsoPitch = (float)((pitch > 180.0 ? pitch - 360.0 : pitch) * 0.4000000059604645);
    }
    BG_SwingAngles(&ci->torso.pitchAngle, &ci->torso.pitching, torsoPitch, 0.0f, MAX_TORSO_PITCH, PITCH_SPEED);
}

// ---- what is played ----

static animStrafing_t BG_GetStrafing(uint32_t flags)
{
    const bool right = (flags & ANIMFL_STRAFE_RIGHT) != 0;
    const bool left = (flags & ANIMFL_STRAFE_LEFT) != 0;
    if ((flags & ANIMFL_STRAFE_FORE) != 0 && (right || left))
        return right ? ANIM_STRAFE_FORE_RIGHT : ANIM_STRAFE_FORE_LEFT;
    if ((flags & ANIMFL_STRAFE_BACK) != 0 && (right || left))
        return right ? ANIM_STRAFE_BACK_RIGHT : ANIM_STRAFE_BACK_LEFT;
    if ((flags & ANIMFL_STRAFE_FORE) != 0)
        return ANIM_STRAFE_FORE;
    if ((flags & ANIMFL_STRAFE_BACK) != 0)
        return ANIM_STRAFE_BACK;
    if (right)
        return ANIM_STRAFE_RIGHT;
    return left ? ANIM_STRAFE_LEFT : ANIM_STRAFE_NOT;
}

// The conditions of the script from the entity state, for players whose player state is not here. jb_mp_s: 0x10214B30
static void BG_AnimPlayerConditions(const entityState_t *s, const clientInfo_t *ci)
{
    if (s->weapon > 0)
        BG_SetWeaponConditions(s->clientNum, BG_GetWeaponDef((uint32_t)s->weapon));

    const uint32_t eFlags = s->lerp.eFlags;
    uint64_t *const conditions = bgs->clientinfo[s->clientNum].clientConditions; // not always those of ci: a corpse
    conditions[ANIM_COND_WEAPON_POSITION] = (eFlags & EF_AIM_DOWN_SIGHT) != 0;
    conditions[ANIM_COND_MOUNTED] = (eFlags & EF_TURRET_ACTIVE) != 0;
    conditions[ANIM_COND_UNDERHAND] = ci->playerAngles[PITCH] > 0.0f;
    conditions[ANIM_COND_CROUCHING] = (eFlags & EF_CROUCHING) != 0;
    conditions[ANIM_COND_FIRING] = (eFlags & EF_FIRING) != 0;

    const animation_t *const anim = BG_GetAnimationForIndex(AnimIndex((int16_t)s->un3.player.legsAnim));
    if (anim->movetype)
        conditions[ANIM_COND_MOVETYPE] = anim->movetype;
    conditions[ANIM_COND_STRAFING] = BG_GetStrafing(anim->flags);
}

// The animation is forgotten when the tree does not play it any more. jb_mp_s: 0x10213D00
static void BG_CheckLerpFrame(const XAnimTree_s *tree, lerpFrame_t *lf)
{
    if (!lf->animationNumber || XAnimGetWeight(tree, (uint32_t)AnimIndex(lf->animationNumber)) != 0.0f)
        return;
    lf->animationNumber = 0;
    lf->animation = nullptr;
    lf->animationTime = 150;
}

// Where a loop would be now had it always been running: the players do not all walk in step.
static float BG_GetSyncedTime(const XAnim_s *anims, int32_t animIndex, int32_t clientNum)
{
    int32_t length = 1000;
    if (XAnimIsPrimitive(anims, (uint32_t)animIndex))
        length = 200 - (int32_t)(XAnimGetLength(anims, (uint32_t)animIndex) * -1000.0);
    const float time = (float)((float)(bgs->time % length) / (double)(float)length +
        (float)clientNum * 0.3600000143051147);
    return (float)((double)time - (float)(int32_t)time);
}

// How long the new animation blends in, in ms.
static void BG_SetBlendTime(lerpFrame_t *lf, const animation_t *oldAnim, bool isFirstLegsAnim, const clientInfo_t *ci)
{
    const animation_t *const anim = lf->animation;
    if (isFirstLegsAnim)
    {
        lf->animationTime = 0;
        return;
    }
    int32_t least = -1;
    if (!anim || lf->animationTime <= 0)
    {
        if (anim && anim->moveSpeed != 0.0f)
            least = 120;
        else
            least = oldAnim && oldAnim->moveSpeed != 0.0f ? 250 : 170;
    }
    least = std::max(least, ci->stanceTransitionTime - bgs->time);
    lf->animationTime = std::max(lf->animationTime, least);
}

// Where an animation of a ladder starts. travAnimXfer: 0 at its start, 1 at the time of the last one, -1 at the
// opposite time, because it runs the other way.
static float BG_GetClimbStartTime(const entityState_t *s, const clientInfo_t *ci, const animation_t *oldAnim,
    int32_t oldIndex, int32_t newIndex)
{
    const XAnim_s *const anims = bgs->animScriptData.animTree;
    float time = oldAnim ? XAnimGetTime(ci->pXAnimTree, (uint32_t)oldIndex) : 0.0f;
    if (!s->travAnimXfer)
        time = 0.0f;
    else if (s->travAnimXfer == -1 && oldAnim)
        time = (float)(1.0 - time);
    else if (s->travAnimXfer != 1 || !oldAnim)
        time = -1.0f;
    if (time < 0.0f)
        time = BG_GetSyncedTime(anims, oldIndex, ci->clientNum);
    if (time == 1.0f && XAnimIsLooped(anims, (uint32_t)newIndex))
        time = 0.0f;
    return time;
}

// The nodes of the tree above the animations: without one of its own the torso does what the legs do.
static void BG_SetTorsoWeights(DObj_s *obj, float torso, float legs, float blendTime, uint32_t noteType)
{
    XAnimSetCompleteGoalWeight(obj, bgs->animScriptData.torsoAnim, torso, blendTime, 1.0f, 0, noteType, false);
    XAnimSetCompleteGoalWeight(obj, bgs->animScriptData.legsAnim, legs, blendTime, 1.0f, 0, noteType, false);
}

// jb_mp_s: 0x102162A0
static void BG_SetNewAnimation(lerpFrame_t *lf, int32_t localClientNum, clientInfo_t *ci, int32_t newAnimation,
    const entityState_t *s)
{
    static const uint32_t notetrackName = Zone_InternString("anim_notetrack");

    DObj_s *const obj = bgs->getDObj(s->number, localClientNum);
    if (!obj || !obj->tree)
        return;
    if (obj->player && obj->player->active && obj->player->player && obj->player->isSceneAnim)
        return;

    const bool isLegs = lf == &ci->legs;
    const uint32_t notifyName = bgs->anim_user == 1 ? notetrackName : 0;
    const animation_t *const oldAnim = lf->animation;
    const bool isFirstLegsAnim = isLegs && !oldAnim;
    const int32_t oldIndex = AnimIndex(lf->animationNumber);
    const int32_t newIndex = AnimIndex(newAnimation);
    XAnimTree_s *const tree = ci->pXAnimTree;
    const XAnim_s *const anims = bgs->animScriptData.animTree;

    ci->stanceTransitionTime = bgs->time;
    lf->animationNumber = newAnimation;
    if ((uint32_t)newIndex >= (uint32_t)bgs->animScriptData.numAnimations)
        BG_Error("Player animation index out of range (%i): %i", bgs->animScriptData.numAnimations, newIndex);
    if (newIndex)
    {
        lf->animation = &bgs->animScriptData.animations[newIndex];
        lf->animationTime = lf->animation->initialLerp;
        const bool sameStance = BG_IsCrouchingAnim(newIndex) == BG_IsCrouchingAnim(oldIndex) &&
            BG_IsProneAnim(newIndex) == BG_IsProneAnim(oldIndex);
        if (isLegs && !sameStance)
            ci->stanceTransitionTime = bgs->time + 400;
    }
    else
    {
        lf->animation = nullptr;
        lf->animationTime = 200;
    }
    BG_SetBlendTime(lf, oldAnim, isFirstLegsAnim, ci);
    if (lf->animation && oldAnim && !std::strncmp(lf->animation->name, "m40a3_reload_", 13)
        && (!std::strncmp(oldAnim->name, "m40a3_rechamber", 15)
            || !std::strncmp(oldAnim->name, "m40a3_ads_rechamber", 19)))
        lf->animationTime = 1;

    // The time in the animation, when it is one that moves and does not play yet
    const animation_t *const anim = lf->animation;
    bool setTime = anim && anim->moveSpeed != 0.0f && XAnimGetWeight(tree, (uint32_t)newIndex) == 0.0f;
    float startTime = 0.0f;
    if (anim && anim->moveSpeed != 0.0f && XAnimIsLooped(anims, (uint32_t)newIndex))
    {
        if (oldAnim && oldAnim->moveSpeed != 0.0f && XAnimIsLooped(anims, (uint32_t)oldIndex))
            startTime = XAnimGetTime(tree, (uint32_t)oldIndex); // in step with the one before
        else
            startTime = BG_GetSyncedTime(anims, oldIndex, ci->clientNum);
    }
    if (anim && (anim->flags & ANIMFL_LADDER) != 0)
    {
        if (ci->cover.climbBlendTime >= 0)
            lf->animationTime = ci->cover.climbBlendTime;
        setTime = XAnimGetWeight(tree, (uint32_t)newIndex) == 0.0f;
        if (setTime)
            startTime = BG_GetClimbStartTime(s, ci, oldAnim, oldIndex, newIndex);
    }

    const float blendTime = (float)((float)lf->animationTime * MSEC_TO_SEC);
    if (oldAnim)
        XAnimClearGoalWeight(tree, (uint32_t)oldIndex, blendTime);
    if (!anim)
    {
        if (!isLegs)
            BG_SetTorsoWeights(obj, 0.0f, 1.0f, blendTime, 0);
        return;
    }

    if (!isLegs)
        ci->leftHandGun = 0;
    if ((anim->flags & ANIMFL_DEATH) != 0)
    {
        if (XAnimIsLooped(anims, (uint32_t)newIndex))
            BG_Error("death animation '%s' is looping", anim->name);
        if ((s->lerp.eFlags & EF_SETTLED) != 0)
        {
            XAnimSetCompleteGoalWeight(obj, (uint32_t)newIndex, 1.0f, blendTime, 1.0f, notifyName, 0, false);
        }
        else
        {
            XAnimSetGoalWeightKnobAll(obj, (uint32_t)newIndex, 0, 1.0f, 0.0f, 1.0f, notifyName, 0, false);
            XAnimSetTime(tree, (uint32_t)newIndex, 1.0f);
        }
    }
    else
    {
        XAnimSetCompleteGoalWeight(obj, (uint32_t)newIndex, 1.0f, blendTime, 1.0f, notifyName,
            (uint32_t)anim->noteType, !isLegs);
        if (setTime)
            XAnimSetTime(tree, (uint32_t)newIndex, startTime);
    }
    if (!isLegs)
    {
        const bool sameAsLegs = newIndex == AnimIndex(ci->legs.animationNumber);
        BG_SetTorsoWeights(obj, 1.0f, sameAsLegs ? 1.0f : 0.0099999998f, blendTime, (uint32_t)anim->noteType);
    }
}

// How fast the animation runs, so that the feet do not slide. isClimbing: heights count too.
static float BG_GetAnimSpeedScale(const lerpFrame_t *lf, const entityState_t *s, const clientInfo_t *ci,
    bool isClimbing)
{
    const animation_t *const anim = lf->animation;
    const float *const position = s->lerp.pos.trBase;
    const float moved[3] = { lf->oldFramePos[0] - position[0], lf->oldFramePos[1] - position[1],
        isClimbing ? lf->oldFramePos[2] - position[2] : 0.0f };
    const double seconds = (float)(bgs->latestSnapshotTime - lf->oldFrameSnapshotTime) * MSEC_TO_SEC;
    float speed = (float)(Vec3Length(moved) / seconds);
    if (Vec3Length(ci->velocity) != 0.0f)
        speed = Vec2Length(ci->velocity);

    const float scale = (float)((double)speed / anim->moveSpeed);
    if (scale < 0.1f)
        return scale < 0.0099999998 && isClimbing ? 0.0f : 0.1f;
    if (scale <= 2.0f)
        return scale;
    if ((anim->flags & ANIMFL_LADDER) != 0)
        return std::min(scale, 4.0f);
    // Slow animations may run faster
    if (anim->moveSpeed > 150.0f)
        return 2.0f;
    if (anim->moveSpeed < 20.0f)
        return std::min(scale, 3.0f);
    return std::min(scale, (float)(3.0 - ((double)anim->moveSpeed - 20.0) / 130.0));
}

// jb_mp_s: 0x10216BC0
static void BG_RunLerpFrame(lerpFrame_t *lf, int32_t localClientNum, clientInfo_t *ci, int32_t newAnimation,
    const entityState_t *s)
{
    // Of the animation before this one
    const bool isClimbing = lf->animation && (lf->animation->flags & ANIMFL_LADDER) != 0;
    if (newAnimation != lf->animationNumber || (!lf->animation && AnimIndex(newAnimation)))
        BG_SetNewAnimation(lf, localClientNum, ci, newAnimation, s);
    if (!AnimIndex(newAnimation) || !lf->animation)
        return;

    const auto remember = [&]() {
        lf->oldFrameSnapshotTime = bgs->latestSnapshotTime;
        Vec3Copy(s->lerp.pos.trBase, lf->oldFramePos);
    };
    if ((lf->animation->flags & ANIMFL_FORCED_SPEED) != 0)
    {
        lf->animSpeedScale = lf->animation->moveSpeed;
    }
    else if (lf->animation->moveSpeed == 0.0f || !lf->oldFrameSnapshotTime)
    {
        lf->animSpeedScale = 1.0f;
        remember();
    }
    else if (lf->oldFrameSnapshotTime != bgs->latestSnapshotTime)
    {
        lf->animSpeedScale = BG_GetAnimSpeedScale(lf, s, ci, isClimbing);
        remember();
    }
    if (isClimbing)
    {
        lf->animSpeedScale = s->travAnimSpeedScale;
        remember();
    }
    if (lf->animationNumber)
        XAnimSetAnimRate(ci->pXAnimTree, (uint32_t)AnimIndex(lf->animationNumber), lf->animSpeedScale);
}

// Once a frame for a player or corpse that has his model (BG_UpdatePlayerDObj). jb_mp_s: 0x102170F0
void BG_PlayerAnimation(int32_t localClientNum, const entityState_t *s, clientInfo_t *ci)
{
    BG_PlayerAngles(s, ci);
    BG_AnimPlayerConditions(s, ci);
    BG_CheckLerpFrame(ci->pXAnimTree, &ci->legs);
    BG_CheckLerpFrame(ci->pXAnimTree, &ci->torso);
    if (!AnimIndex(ci->torso.animationNumber))
        ci->leftHandGun = 0;
    BG_RunLerpFrame(&ci->legs, localClientNum, ci, (int16_t)s->un3.player.legsAnim, s);
    BG_RunLerpFrame(&ci->torso, localClientNum, ci, (int16_t)s->un3.player.torsoAnim, s);
}

// jb_mp_s: 0x10216130
void BG_ResetPlayerAnimation(int32_t localClientNum, int32_t entNum, clientInfo_t *ci)
{
    XAnimTree_s *const tree = ci->pXAnimTree;
    if (!tree)
        return;
    DObj_s *const obj = bgs->getDObj(entNum, localClientNum);
    if (obj && obj->tree == tree)
    {
        XAnimClearTreeGoalWeights(tree, 0, 0.0f);
        BG_SetTorsoWeights(obj, 0.0f, 1.0f, 0.0f, 0);
        XAnimSetCompleteGoalWeight(obj, bgs->animScriptData.turningAnim, 0.0f, 0.0f, 1.0f, 0, 0, false);
    }
    ci->legs = {};
    ci->legs.yawAngle = ci->playerAngles[YAW];
    ci->torso = {};
    ci->torso.yawAngle = ci->playerAngles[YAW];
    ci->torso.pitchAngle = ci->playerAngles[PITCH];
}

// ---- the model ----

// The weapon that the model holds.
static int32_t BG_GetDObjWeapon(const entityState_t *s)
{
    if ((s->lerp.eFlags & (EF_TURRET_ACTIVE | EF_TRAVERSING)) != 0)
        return 0;
    if ((s->un3.player.weapFlags & PWF_USING_OFFHAND) == 0)
        return s->weapon;
    // The grenade is seen while it is held ready: the upper half of un2
    return (s->un2.anonymous >> 16) != 0 ? s->un3.player.offHandIndex : 0;
}

// Makes the object of a player again when his models or his weapon changed. obj: the one he has, or null.
// attachIgnoreCollision: a bit for each attached model that traces pass through.
// jb_mp_s: 0x10215CA0
void BG_UpdatePlayerDObj(int32_t localClientNum, DObj_s *obj, const entityState_t *s, clientInfo_t *ci,
    uint32_t attachIgnoreCollision)
{
    // The own player has a second object that only throws the shadow
    const int32_t shadowNum = bgv.bg_shadowEntityNum.integer;
    const bool hasShadow = !bgs->isServer && bgs->isInFirstPerson(localClientNum, s->number) &&
        shadowNum != NO_SHADOW_ENTITY;
    const auto freeObjects = [&]() {
        bgs->safeDObjFree(s->number, localClientNum);
        if (hasShadow)
            bgs->safeDObjFree(shadowNum, localClientNum);
    };

    if (!ci->infoValid || !ci->model[0])
    {
        if (ci->pXAnimTree)
            XAnimClearTree(ci->pXAnimTree);
        freeObjects();
        return;
    }

    const int32_t weapon = BG_GetDObjWeapon(s);
    DObjPlayer *player = nullptr;
    uint32_t fadeMask = 0;
    float fadeAlpha = 0.0f;
    uint32_t materialTime = 0;
    const bool hadObject = obj != nullptr;
    if (hadObject)
    {
        const bool needsShadow = hasShadow && !bgs->getDObj(shadowNum, localClientNum);
        if (!ci->dobjDirty && ci->iDObjWeapon == weapon && !needsShadow)
            return;
        fadeMask = obj->fadeMask;
        fadeAlpha = obj->fadeAlpha;
        materialTime = obj->materialTime;
        player = DObjUnattachPlayer(obj);
        freeObjects();
    }

    DObjModel_s models[DOBJ_MAX_SUBMODELS] = {}; // createDObj puts the models of the weapon behind them
    models[0].model = bgs->getXModel(ci->model);
    int32_t count = 1;
    for (int32_t i = 0; i < MAX_ATTACHED_MODELS && ci->attachModelNames[i][0]; ++i)
    {
        models[count].model = bgs->getXModel(ci->attachModelNames[i]);
        const char *const tag = ci->attachTagNames[i];
        models[count].boneName = *tag ? (uint16_t)Zone_InternString(tag) : (uint16_t)0;
        models[count].ignoreCollision = (attachIgnoreCollision >> i & 1) != 0;
        ++count;
    }
    ci->iDObjWeapon = weapon;
    bgs->createDObj(models, count, ci->pXAnimTree, s->number, localClientNum, ci);
    if (hasShadow)
    {
        bgs->safeDObjFree(shadowNum, localClientNum);
        bgs->createDObj(models, count, ci->pXAnimTreeShadow, shadowNum, localClientNum, ci);
        if (DObj_s *const shadow = bgs->getDObj(shadowNum, localClientNum))
            shadow->flags |= DOBJ_FLAG_LOCAL_PLAYER | DOBJ_FLAG_RECORDED;
    }
    ci->dobjDirty = 0;
    if (!hadObject)
        return;
    DObj_s *const newObj = bgs->getDObj(s->number, localClientNum);
    newObj->fadeMask = fadeMask;
    newObj->fadeAlpha = fadeAlpha;
    newObj->materialTime = materialTime;
    DObjAttachPlayer(newObj, player);
}

// 0 body, 1 head, 2 weapon: what the first bone of a model that is in the table says. jb_mp_s: 0x105762E8, 0x102B1480
int32_t BG_GetPlayerModelPart(const XModel *model)
{
    struct PartName
    {
        int32_t part;
        uint32_t boneName;
    };
    static const PartName partNames[] = {
        { 0, Zone_InternString("tag_origin") },
        { 1, Zone_InternString("tag_camera") },
        { 1, Zone_InternString("head") },
        { 2, Zone_InternString("tag_weapon") },
        { 2, Zone_InternString("tag_flash") },
        { 2, Zone_InternString("tag_brass") },
        { 2, Zone_InternString("tag_ammo_1") },
        { 2, Zone_InternString("tag_ammo_2") },
        { 2, Zone_InternString("tag_ammo_3") },
        { 2, Zone_InternString("tag_ammo_4") },
        { 2, Zone_InternString("tag_ammo_5") },
        { 2, Zone_InternString("tag_ammo_6") },
    };
    for (int32_t bone = 0; bone < model->numBones; ++bone)
    {
        for (const PartName &entry : partNames)
        {
            if (model->boneNames[bone] == entry.boneName)
                return entry.part;
        }
    }
    return 0;
}

// ---- bones that are turned by code ----

// The cylinder of a revolver turns from one place to the next. jb_mp_s: 0x10213DC0
static void BG_Player_CalcClipRotation(const entityState_t *s, clientControllers_t *control)
{
    *control = {};
    control->clipRotation[3] = 1.0f;
    const LerpEntityStatePlayer &state = s->lerp.u.player;
    const int32_t rotateTime = (int16_t)state.clipRotateTime;
    if (!state.clipRotateStart || !rotateTime)
        return;
    const float fraction
        = ClampFloat((float)((double)(float)(bgs->time - state.clipRotateStart) / rotateTime), 0.0f, 1.0f);
    const int32_t clipSize = BG_GetWeaponDef((uint32_t)s->weapon)->iClipSize;
    const float step = (float)(360.0 / (float)clipSize);
    const float start = (float)((double)(int8_t)state.clipAngleStart * step);
    const float end = (float)((double)(int8_t)state.clipAngleEnd * step);
    const float angles[3] = { 0.0f, 0.0f, (float)((double)AngleSubtract(end, start) * fraction + start) };
    float axis[3][3];
    anim_math::AnglesToAxis(angles, axis);
    anim_math::AxisToQuat(axis, control->clipRotation);
    control->clipRotates = true;
}

// Works out ci->control for this frame. The DLL has no use for the frame time either. jb_mp_s: 0x10214A90
bool BG_Player_DoControllersSetup(const entityState_t *s, clientInfo_t *ci, int32_t)
{
    BG_Player_CalcClipRotation(s, &ci->control);
    return true;
}

// Before DObjCalcSkel. partBits: the bones that are asked for. jb_mp_s: 0x1044C910, 0x1044C090
void BG_Player_DoControllers(const clientControllers_t *control, DObj_s *obj, const uint32_t *partBits)
{
    static const uint32_t clipBoneName = Zone_InternString("clip_ctrl");

    // Not for an object that is drawn away from its entity
    if (Vec3Dot(obj->offsetAngles, obj->offsetAngles) != 0.0f || Vec3Dot(obj->offsetTrans, obj->offsetTrans) != 0.0f)
        return;
    uint8_t clipBone = 254;
    DObjGetBoneIndex(obj, clipBoneName, &clipBone);
    if (clipBone < 254 && DObjSetControlRotTransIndex(obj, partBits, clipBone, control->clipRotates) && obj->skel.mat)
    {
        DObjAnimMat *const mat = &obj->skel.mat[clipBone];
        for (int32_t i = 0; i < 4; ++i)
            mat->quat[i] = control->clipRotation[i];
        Vec3Clear(mat->trans);
        mat->transWeight = 0.0f;
    }
    DObjSetLocalTag(obj, partBits, 0, &control->unknown_14[3], control->unknown_14);
}

// Puts the bones without a parent at the entity: origin less viewOffset, turned by angles. Bones that already were
// there before the controllers of this frame, in oldAnimBits (DSkelPartBits::anim), are left alone.
// jb_mp_s: 0x1044C230
void BG_DoBaseOriginController(const float *origin, const float *angles, const float *viewOffset, DObj_s *obj,
    const uint32_t *oldAnimBits)
{
    if (!obj->skel.mat)
        return;
    float axis[3][3];
    float quat[4];
    anim_math::AnglesToAxis(angles, axis);
    anim_math::AxisToQuat(axis, quat);
    const int32_t rootBones = obj->models[0]->numRootBones;
    for (int32_t bone = 0; bone < rootBones; ++bone)
    {
        const uint32_t bit = 0x80000000u >> (bone & 31);
        if ((oldAnimBits[bone >> 5] & bit) != 0)
            continue;
        DObjAnimMat *const mat = &obj->skel.mat[bone];
        uint32_t &animBits = obj->skel.partBits.anim[bone >> 5];
        float place[3];
        if ((animBits & bit) != 0)
        {
            // A controller has set it: turn that too
            float turned[4];
            float rows[3][3];
            anim_math::QuatMultiply(mat->quat, quat, turned);
            for (int32_t i = 0; i < 4; ++i)
                mat->quat[i] = turned[i];
            anim_math::ConvertQuatToMat(quat, 2.0f / anim_math::Vec4LengthSq(quat), rows);
            for (int32_t i = 0; i < 3; ++i)
                place[i] = mat->trans[0] * rows[0][i] + mat->trans[1] * rows[1][i] + mat->trans[2] * rows[2][i]
                    + origin[i];
        }
        else
        {
            animBits |= bit;
            for (int32_t i = 0; i < 4; ++i)
                mat->quat[i] = quat[i];
            Vec3Copy(origin, place);
        }
        Vec3Sub(place, viewOffset, mat->trans);
        mat->transWeight = 0.0f;
    }
}

// ---- the bobbing of the view ----

// The DLL does not write the three "was" flags here, so a change time is that of the last frame in that gait.
// jb_mp_s: 0x10213660
void BG_BobSway_Update(clientInfo_t *ci, const entityState_t *s, int32_t time, bool sprinting)
{
    bobSwayInfo_t &bob = ci->bobSway;
    const bool traversing = (s->lerp.eFlags & EF_TRAVERSING) != 0;
    const bool ducking = (uint32_t)ci->clientConditions[ANIM_COND_CROUCHING] != 0;
    const float seconds = (float)((float)(time - bob.lastTime) * MSEC_TO_SEC);
    bob.lastTime = time;
    if (seconds <= 0.0f || seconds > 1.0f)
        return;
    if (traversing != bob.wasTraversing || sprinting != bob.wasSprinting)
        bob.gaitChangeTime = time;
    if (ducking != bob.wasDucking)
        bob.duckChangeTime = time;

    const auto blend = [](float frac, bool in, double step) {
        return ClampFloat((float)((in ? step : -step) + frac), 0.0f, 1.0f);
    };
    bob.traverseFrac = blend(bob.traverseFrac, traversing, seconds * 2.0);
    bob.sprintFrac = blend(bob.sprintFrac, sprinting, seconds * 2.0);
    bob.duckFrac = blend(bob.duckFrac, ducking, seconds / 0.4000000059604645);
}

// The bobbing of the legs between two snapshots. from -1: from the value before to. All are bytes that wrap.
// jb_mp_s: the end of 0x102B62E0
void BG_SetClientBob(clientInfo_t *ci, int32_t from, int32_t to, float fraction, float speed)
{
    coverBGInfo_t &info = ci->cover;
    info.speedXY = speed;
    if (from != -1)
    {
        info.bobCycle = to;
        return;
    }
    if (to != info.snapshotBobCycles[0])
    {
        info.snapshotBobCycles[1] = info.snapshotBobCycles[0];
        info.snapshotBobCycles[0] = to;
    }
    const int32_t last = info.snapshotBobCycles[1];
    if (std::abs(last - to) > 128)
        to += 256;
    info.bobCycle = (uint8_t)(int32_t)(float)((1.0 - fraction) * (float)last + (double)(float)to * fraction);
}

// How the weapon lags behind a turn of the view. frametime in ms. jb_mp_s: 0x10214470
void BG_BobSway_Update_Sway(const clientInfo_t *ci, const float *viewAngles, int32_t frametime, float adsFrac,
    float *lastViewAngles, float *swayAngles, float *swayOffset)
{
    if (!frametime)
        return;
    const WeaponDef *const weapDef = BG_GetWeaponDef(ci->iDObjWeapon);
    if (weapDef->aimDownSight && adsFrac > 0.0f && weapDef->overlayReticle)
        return;
    // For the names of the fields see BG_CalculateWeaponMovement_Sway.
    const double ads = weapDef->aimDownSight ? adsFrac : 0.0;
    const auto blend = [ads](float hip, float sight) { return (float)(((double)sight - hip) * ads + hip); };
    const float seconds = (float)((float)frametime * MSEC_TO_SEC);
    const float maxAngle = blend(weapDef->swayMaxAngle, weapDef->adsSwayLerpSpeed);
    const float lerpSpeed = blend(weapDef->swayLerpSpeed, weapDef->adsSwayPitchScale);
    const float pitchScale = blend(weapDef->swayPitchScale, weapDef->adsSwayYawScale);
    const float yawScale = blend(weapDef->swayYawScale, weapDef->adsSwayHorizScale);
    const float horizScale = blend(weapDef->swayHorizScale, weapDef->adsSwayVertScale);
    const float vertScale = blend(weapDef->swayVertScale, weapDef->unknown_49C);

    const float perFrame = (float)(1.0 / (seconds * 60.0)); // of a sixtieth of a second
    const float pitch = ClampFloat((float)((double)perFrame * AngleSubtract(viewAngles[PITCH], lastViewAngles[PITCH])),
        -maxAngle, maxAngle);
    const float yaw = ClampFloat((float)((double)perFrame * AngleSubtract(viewAngles[YAW], lastViewAngles[YAW])),
        -maxAngle, maxAngle);
    const float scale = bgv.bg_swayScale.value;
    swayOffset[1] = DiffTrack(-yaw * horizScale, swayOffset[1], lerpSpeed, seconds);
    swayOffset[2] = DiffTrack(pitch * vertScale, swayOffset[2], lerpSpeed, seconds);
    Vec3Scale(swayOffset, scale, swayOffset);
    swayAngles[PITCH] = DiffTrackAngleLerp(pitch * pitchScale, swayAngles[PITCH], lerpSpeed, seconds);
    swayAngles[YAW] = DiffTrackAngleLerp(yaw * yawScale, swayAngles[YAW], lerpSpeed, seconds);
    Vec3Scale(swayAngles, scale, swayAngles);
    Vec3Copy(viewAngles, lastViewAngles);
}

// amplitudes: for x or y. jb_mp_s: the same parts of 0x10213850 and 0x102139B0
static float BG_BobSway_GetAmplitude(const clientInfo_t *ci, int32_t axis, bool persBond)
{
    const bobSwayInfo_t &bob = ci->bobSway;
    const float speed = ci->cover.speedXY;
    const auto amplitude = [&](const BGDvar &dvar) { return (float)((double)dvar.vector[axis] * speed); };
    const float stand = amplitude(persBond ? bgv.bg_bobAmplitudeStandingPersBond : bgv.bg_bobAmplitudeStanding);
    const float duck = amplitude(bgv.bg_bobAmplitudeDucked);
    const float sprint = amplitude(bgv.bg_bobAmplitudeSprinting);
    const float walk = (float)((1.0 - bob.duckFrac) * stand + (double)bob.duckFrac * duck);
    const float move = (float)(walk * (1.0 - bob.sprintFrac) + (double)bob.sprintFrac * sprint);
    float result = (float)(move * (1.0 - bob.traverseFrac));
    if (bob.adsFrac != 0.0f)
        result = (float)((1.0 - bob.adsFrac) * result);
    return result > bgv.bg_bobMax.value ? bgv.bg_bobMax.value : result;
}

// The bob of the walk: sideways and up. persBond: cg_viewPersBond. jb_mp_s: 0x10213C60
void BG_BobSway_GetBob(const clientInfo_t *ci, bool persBond, float *bob)
{
    constexpr double pi = 3.141592741012573;
    const double turn = (uint8_t)ci->cover.bobCycle / 255.0 * pi;
    const float cycle = (float)(turn + turn + 6.283185482025146);
    bob[0] = 0.0f;
    bob[1] = (float)((double)std::sin(cycle) * BG_BobSway_GetAmplitude(ci, 0, persBond));
    const double up = (double)std::sin((float)(cycle * 2.0))
        + std::sin((float)(cycle * 4.0 + 1.570796370506287)) * 0.2000000029802322;
    bob[2] = (float)(up * 0.75 * BG_BobSway_GetAmplitude(ci, 1, persBond));
}

} // namespace qos
