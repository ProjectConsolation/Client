#pragma once

// What the files of the shared game code need from each other.

#include "bg_dvars.h"
#include "bg_math.h"
#include "bg_public.h"
#include "bg_weapons.h"
#include "qcommon/cm_public.h"

namespace qos
{

// Stances as PM_GetEffectiveStance gives them.
enum PmStance : int32_t
{
    PM_STANCE_STAND = 0,
    PM_STANCE_PRONE = 1,
    PM_STANCE_CROUCH = 2,
};

// What lives for one PmoveSingle. 128 bytes in the DLL.
struct pml_t
{
    float forward[3];
    float right[3];
    float up[3];
    float frametime; // 0x24
    int32_t msec;
    int32_t walking; // 0x2C
    int32_t groundPlane;
    int32_t almostGroundPlane;
    trace_t groundTrace;        // 0x38
    float impactSpeed;          // 0x64
    float previous_origin[3];   // 0x68
    float previous_velocity[3]; // 0x74
};

// The capsule of a player. jb_mp_s: 0x10571934
extern const float playerMins[3];
extern const float playerMaxs[3];

[[noreturn]] void BG_Error(const char *format, ...);
void BG_Printf(const char *format, ...); // console channel 17, for players
void BG_DPrintf(const char *format, ...);

// The next pair of an info string (key and value, each after a backslash). false: there is none.
constexpr int32_t INFO_PART_SIZE = 1024;
bool BG_NextInfoPair(const char **info, char *key, char *value);

inline clientInfo_t *BG_ClientInfo(const playerState_t *ps)
{
    return &bgs->clientinfo[ps->clientNum];
}

inline void BG_AddEvent(playerState_t *ps, int32_t event, int32_t parm)
{
    ps->events[ps->eventSequence & (MAX_EVENTS - 1)] = event;
    ps->eventParms[ps->eventSequence & (MAX_EVENTS - 1)] = parm;
    ps->eventSequence = (uint8_t)(ps->eventSequence + 1);
}

// The weapon in use: the off-hand one while it is thrown.
inline int32_t BG_GetViewmodelWeaponIndex(const playerState_t *ps)
{
    return (ps->weapFlags & PWF_USING_OFFHAND) != 0 ? ps->offHandIndex : ps->weapon;
}

inline bool BG_IsReloading(int32_t weaponstate)
{
    return weaponstate >= WEAPON_RELOADING && weaponstate <= WEAPON_RELOAD_END;
}

inline bool BG_IsMeleeing(int32_t weaponstate)
{
    return weaponstate >= WEAPON_MELEE_WINDUP && weaponstate <= WEAPON_MELEE_END;
}

inline bool BG_IsUsingOffhand(int32_t weaponstate)
{
    return weaponstate >= WEAPON_OFFHAND_INIT && weaponstate <= WEAPON_OFFHAND_END;
}

// ---- bg_pmove.cpp ----

int32_t PM_GetEffectiveStance(const playerState_t *ps);
void PM_trace(pmove_t *pm, trace_t *results, const float *start, const float *mins, const float *maxs,
    const float *end, int32_t passEntityNum, uint32_t contentMask);
// Another player in the way is added to the touched entities and then passed through, if it was solid at the start.
void PM_playerTrace(pmove_t *pm, trace_t *results, const float *start, const float *mins, const float *maxs,
    const float *end, int32_t passEntityNum, uint32_t contentMask);
void PM_AddTouchEnt(pmove_t *pm, int32_t entityNum);
void PM_ClipVelocity(const float *in, const float *normal, float *out);
// Turns a velocity along a slope, keeping its speed.
void PM_ProjectVelocity(const float *in, const float *normal, float *out);
void PM_Friction(playerState_t *ps, pml_t *pml);
void PM_Accelerate(playerState_t *ps, const pml_t *pml, const float *wishdir, float wishspeed, float accel);
float PM_CmdScale_Walk(pmove_t *pm, const usercmd_t *cmd, bool alwaysRun);
float PM_DamageScale_Walk(int32_t damageTimer);
void PM_DropDamageTimer(playerState_t *ps, const pml_t *pml);
// Flattens the axis of the movement and returns the length of the wish. My names.
float PM_GetFlatWishDir(pml_t *pml, float forwardmove, float rightmove, float *wishdir);
float PM_GetGroundAcceleration(const playerState_t *ps, const pml_t *pml);
void PM_SetMovementDir(pmove_t *pm, pml_t *pml);
void PM_GroundTrace(pmove_t *pm, pml_t *pml);
void PM_AirMove(pmove_t *pm, pml_t *pml);
int32_t PM_GroundSurfaceType(const pml_t *pml); // 0: makes no sound
int32_t PM_FootstepType(const playerState_t *ps, const pml_t *pml);
bool PM_ShouldMakeFootsteps(const pmove_t *pm);
void PM_FootstepEvent(pmove_t *pm, pml_t *pml, int32_t oldBobCycle, int32_t newBobCycle, bool makeSound);
bool PM_IsSprinting(const playerState_t *ps);
float PM_GetViewHeightLerpFrac(const playerState_t *ps); // 0 to 1; only while viewHeightLerpTime is set
void PM_EndSprint(playerState_t *ps, pmove_t *pm);
void PM_DropTimers(playerState_t *ps, const pml_t *pml);

// ---- bg_slidemove.cpp ----

bool PM_SlideMove(pmove_t *pm, pml_t *pml, bool gravity); // true: something was hit
void PM_StepSlideMove(pmove_t *pm, pml_t *pml, bool gravity);
bool PM_VerifyPronePosition(pmove_t *pm, const float *fallbackOrigin, const float *fallbackVelocity);

// ---- bg_jump.cpp ----

void Jump_ClearState(playerState_t *ps);
void Jump_ActivateSlowdown(playerState_t *ps);
bool Jump_Check(pmove_t *pm, pml_t *pml);
bool Jump_IsPlayerAboveMax(const playerState_t *ps);
bool Jump_GetStepHeight(const playerState_t *ps, const float *origin, float *stepSize);
void Jump_ClampVelocity(playerState_t *ps);
void Jump_ApplySlowdown(playerState_t *ps);
float Jump_ReduceFriction(playerState_t *ps);

// ---- bg_misc.cpp ----

// Whether a body can lie at origin with its feet behind it. Sets the pitch of the torso and the waist.
bool BG_CheckProne(int32_t passEntityNum, const float *origin, float radius, float height, float yaw,
    float *torsoPitch, float *waistPitch, bool isAlreadyProne, bool isOnGround, bool isSlopeWalkable,
    uint8_t handler, float feetDist);

// ---- bg_animation.cpp ----

uint32_t BG_StringHashValue(const char *name); // of names in scripts and entities; does not look at the case
// The animation of a move type for the whole body, by the conditions of the player. Null: the script has none.
const char *BG_GetScriptAnimName(scriptAnimMoveTypes_t movetype, int32_t clientNum); // my name
void BG_AnimUpdatePlayerStateConditions(pmove_t *pm);
void BG_SetWeaponConditions(int32_t clientNum, const WeaponDef *weapDef);
const char *BG_GetWeaponString(int32_t index); // the names of the script's condition "weapon"; null after the last
// The animation of an event or move type from the script. Returns its time in ms, -1 for none.
int32_t BG_AnimScriptEvent(playerState_t *ps, scriptAnimEventTypes_t event, bool isContinue, bool force);
int32_t BG_AnimScriptAnimation(playerState_t *ps, scriptAnimMoveTypes_t movetype, animBodyPart_t bodyPart);
int32_t BG_PlayAnim(playerState_t *ps, int32_t animNum, animBodyPart_t bodyPart, int32_t forceDuration, bool setTimer,
    bool isContinue, bool force);

// ---- bg_customanim.cpp ----

void CustomAnim_Start(pmove_t *pm);
void CustomAnim_Move(pmove_t *pm, pml_t *pml);
void CustomAnim_ClampView(playerState_t *ps);
bool CustomAnim_IsActive(const playerState_t *ps);

// ---- bg_movebody.cpp ----

void MoveBody_Move(pmove_t *pm, playerState_t *ps);

// ---- bg_traversal.cpp ----

void Traversal_Check(pmove_t *pm, pml_t *pml);
void Traversal_Move(pmove_t *pm, pml_t *pml);
void Traversal_Abort(pmove_t *pm);
void Traversal_CapView(playerState_t *ps);
bool Traversal_CanJumpOff(const playerState_t *ps, int32_t localClientNum);
void Traversal_FootstepEvent(pmove_t *pm);

bool Traversal_IsWeaponInactive(const playerState_t *ps);

// ---- bg_cover.cpp ----

void Cover_Check(pmove_t *pm, pml_t *pml, bool replay);
void Cover_Move(pmove_t *pm, pml_t *pml);
void Cover_ExitDead(playerState_t *ps, int32_t localClientNum, uint32_t buttons);
void Cover_ExitForTraversal(playerState_t *ps, int32_t localClientNum, uint32_t buttons); // my name
void Cover_ClampView(playerState_t *ps);
bool Cover_CanFire(const playerState_t *ps);
bool Cover_CanADS(const playerState_t *ps);
bool Cover_CanThrowGrenade(const playerState_t *ps);
bool Cover_IsUsingSniperButNotADS(const playerState_t *ps);
bool Cover_CanKeepADS(const playerState_t *ps); // my name
float Cover_GetFireTimeScale(const playerState_t *ps, const WeaponDef *weapDef); // my name
// How far the model is drawn from where the player is, so that it touches the wall.
void Cover_GetDrawOffset(const playerState_t *ps, float *offset);

// ---- bg_weapons.cpp ----

void PM_AdjustAimSpreadScale(pmove_t *pm, pml_t *pml);
void PM_UpdateAimDownSightFlag(pmove_t *pm, pml_t *pml);
void PM_UpdateAimDownSightLerp(pmove_t *pm, pml_t *pml);
void PM_ExitAimDownSight(playerState_t *ps);
bool PM_InteruptWeaponWithProneMove(playerState_t *ps);
void PM_Weapon_CheckForGrenadeThrowCancel(pmove_t *pm);
void PM_ResetWeaponState(playerState_t *ps); // back to WEAPON_READY, no off-hand weapon
// animTime: how long the third person animation lasts, 0 for weaponTime.
void PM_StartWeaponAnim(playerState_t *ps, int32_t weaponTime, int32_t animTime, int32_t weapAnim);
void PM_BeginWeaponChange(playerState_t *ps, int32_t newWeapon, bool quick);
void PM_Weapon(pmove_t *pm, pml_t *pml);

} // namespace qos
