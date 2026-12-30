#pragma once

// What the client game asks about cover. How the cover system works: bg_cover_local.h.

#include "bg_public.h"

namespace qos
{

struct DObj_s;

// Where the camera of cover is. basePos: the point that it turns around. The names of the next four are mine.
void Cover_GetCameraPos(const playerState_t *ps, const float *forward, const float *right, const float *up,
    float *cameraPos, float *basePos);
float Cover_GetDashFov(const playerState_t *ps, float fov); // for the modes DASH and DASH_STOP
bool Cover_CanFire(const playerState_t *ps);
bool Cover_ShowsReticle(const playerState_t *ps);
bool Cover_IsYawInAimRange(const playerState_t *ps, float yaw); // of the corner
bool Cover_CanDoCornerTrans(const playerState_t *ps); // my name
float Cover_GetTowardSurfaceYaw(const playerState_t *ps);
bool Cover_ShouldEnterModeMoveAim(const playerState_t *ps); // looks away from the wall
// The range as Cover_IsYawInAimRange has it, but with other limits. My name.
bool Cover_IsViewInCornerRange(const playerState_t *ps, float nextSurfaceDelta, float cornerAngle, float wallAngle);
float Cover_GetAngleAroundWall(const playerState_t *ps, float yaw); // degrees past the wall; my name
// How much of the own player is seen while moving and aiming: less when the view is along the wall.
float Cover_GetMoveAimPlayerAlpha(const playerState_t *ps);
bool Cover_IsUsingSniperButNotADS(const playerState_t *ps);

// Plays the animations of a player in cover.
void Cover_UpdateAnims(int32_t localClientNum, const entityState_t *es, clientInfo_t *ci, int32_t msec);
// After cover: the object goes back to its animation tree.
void Cover_Cleanup(int32_t clientNum, DObj_s *obj);
void Cover_FreeAnimData(coverBGInfo_t *info); // my name

// Set while the view should be blurred by movement: a dash (and a balance beam). jb_mp_s: 0x110549B4, read by the
// renderer at 0x10375500.
extern bool cover_motionBlur; // my name

} // namespace qos
