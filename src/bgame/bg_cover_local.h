#pragma once

// What the files of the cover system share: bg_cover.cpp (modes, movement), bg_cover_surface.cpp (finding walls and
// corners) and bg_cover_animation.cpp. Cover, in the words of this code: the player stands with the back to a wall whose
// brush has SURF_PLAYERCOVER. "Right" and "left" are as seen by somebody who faces the wall.

#include "bg_cover.h"
#include "bg_local.h"

namespace qos
{

// ---- coverState.flags beside the modes (coverFlags_t). My names, but for COVER_MUST_DUCK. ----

constexpr uint32_t COVER_FACES_RIGHT = 0x2; // the side to which the player looks along the wall
constexpr uint32_t COVER_AIMS_RIGHT = 0x4;  // the same for aiming away from the wall
constexpr uint32_t COVER_KNEE_EDGE_AHEAD = 0x10000;
constexpr uint32_t COVER_SCAN_DUCKED = 0x20000;  // how the player stood when the edges were looked for
constexpr uint32_t COVER_SCAN_RIGHT = 0x40000;
constexpr uint32_t COVER_EDGE_AHEAD = 0x80000;   // the wall ends in front of the player
constexpr uint32_t COVER_EDGE_BEHIND = 0x100000;
constexpr uint32_t COVER_CORNER_RIGHT = 0x400000; // cornerPos is set, on this side
constexpr uint32_t COVER_CORNER_LEFT = 0x800000;
constexpr uint32_t COVER_CORNERS = COVER_CORNER_RIGHT | COVER_CORNER_LEFT;
constexpr uint32_t COVER_CORNER_CONCAVE = 0x1000000;    // the corner to turn: into another wall,
constexpr uint32_t COVER_CORNER_THIN_WALL = 0x2000000;  // around the end of a thin wall,
constexpr uint32_t COVER_CORNER_OPEN = 0x4000000;       // or around the edge behind the player
constexpr uint32_t COVER_CORNER_TRANS_AIM = 0x8000000;  // turns the corner while aiming
constexpr uint32_t COVER_BLIND_FIRE = 0x10000000;
constexpr uint32_t COVER_ATTACKING = 0x20000000;        // shoots or uses the off-hand weapon
constexpr uint32_t COVER_ENTERS_INTO_AIM = 0x40000000;  // looks away from the wall when entering
constexpr uint32_t COVER_COPLANAR_DASH = 0x80000000;    // the dash goes across a gap in the same wall

constexpr uint32_t COVER_AIM_MODES = COVER_MODE_AIM | COVER_MODE_AIM_AROUND_CORNER | COVER_MODE_AIM_LOW_COVER; // 0x700
constexpr uint32_t COVER_ALL_AIM_MODES = COVER_AIM_MODES | COVER_MODE_MOVE_AIM;                                // 0x740
constexpr uint32_t COVER_CORNER_TRANS_AIMING = COVER_CORNER_TRANS_AIM | COVER_MODE_CORNER_TRANS;
constexpr uint32_t COVER_DASH_MODES =
    COVER_MODE_DASH | COVER_MODE_DASH_FINISH | COVER_MODE_DASH_STOP | COVER_MODE_DASH_RECOVER; // 0xF000
constexpr uint32_t COVER_PREV_MODE_MASK = COVER_MODE_MASK | COVER_BLIND_FIRE; // what goes into prevMode

// ---- coverState.layerFlags. My names. ----

constexpr uint32_t COVER_LAYER_DROPPING = 0x1;
constexpr uint32_t COVER_LAYER_RAISING = 0x2;
constexpr uint32_t COVER_LAYER_RELOADING = 0x4;
constexpr uint32_t COVER_LAYER_BLOCKED_AHEAD = 0x8;  // something stands in front of the player
constexpr uint32_t COVER_LAYER_BLOCKED_NEAR = 0x10;  // and it is less than 10 units away
constexpr uint32_t COVER_LAYER_OFFHAND = 0x200;
constexpr uint32_t COVER_LAYER_OFFHAND_START = 0x400;
constexpr uint32_t COVER_LAYER_UNKNOWN_800 = 0x800;  // an animation of the whole body runs; ends cover after 0.5 s
constexpr uint32_t COVER_LAYER_LOW_COVER = 0x1000;   // no wall at the height of low cover
constexpr uint32_t COVER_LAYER_SHORT_DASH = 0x2000;  // along the wall
constexpr uint32_t COVER_LAYER_RELOAD_START = 0x4000;
constexpr uint32_t COVER_LAYER_RELOAD_END = 0x8000;
constexpr uint32_t COVER_LAYER_NO_LOW_AIM = 0x10000; // the brush model of this cover says so
constexpr uint32_t COVER_LAYER_LONG_DASH = 0x20000;
constexpr uint32_t COVER_LAYER_ENTER_SIDE = 0x40000; // came in along the wall
constexpr uint32_t COVER_LAYER_EXIT_BACK = 0x80000;  // left with the button for backwards
constexpr uint32_t COVER_LAYER_GLASS = 0x100000;     // glass above low cover

// ---- coverState.cover_ex_flags. My names. ----

constexpr uint32_t COVER_EX_FORCED = 0x1;       // a script put the player here (force_cover_direction)
constexpr uint32_t COVER_EX_FORCED_ANY = 0x2;   // any wall will do if there is none in that direction
constexpr uint32_t COVER_EX_NO_EXIT = 0x4;
constexpr uint32_t COVER_EX_IN_REACH = 0x8;     // there is a wall that can be used
constexpr uint32_t COVER_EX_CAN_TURN_CORNER = 0x10;
constexpr uint32_t COVER_EX_CAN_DASH = 0x20;
constexpr uint32_t COVER_EX_WALL = 0x40;        // the wall is there at the height of this stance
constexpr uint32_t COVER_EX_WALL_DUCKED = 0x80; // and this was looked for while ducked
constexpr uint32_t COVER_EX_LOW_COVER = 0x100;
constexpr uint32_t COVER_EX_CORNER_SCAN_RIGHT = 0x200;
constexpr uint32_t COVER_EX_CORNER_SCAN_LEFT = 0x400;
constexpr uint32_t COVER_EX_CORNER_SCAN = COVER_EX_CORNER_SCAN_RIGHT | COVER_EX_CORNER_SCAN_LEFT;
constexpr uint32_t COVER_EX_MUST_EXIT = 0x800;
constexpr uint32_t COVER_EX_UNKNOWN_1000 = 0x1000; // blocked ahead, or the glass above low cover broke
constexpr uint32_t COVER_EX_PUSHED_IN = 0x2000;    // still holds the stick towards the wall since entering
constexpr uint32_t COVER_EX_RUNS = 0x4000;         // moves along the wall fast enough to turn
constexpr uint32_t COVER_EX_TURN_AT_EDGE = 0x8000;
constexpr uint32_t COVER_EX_STICK_LOCKED = 0x10000; // no movement until the stick was let go
constexpr uint32_t COVER_EX_BUTTON_HELD = 0x40000;  // the cover button has not been let go since it was used
constexpr uint32_t COVER_EX_DASH_DUCKED = 0x80000;
constexpr uint32_t COVER_EX_DASH_BLOCKED_LEFT = 0x100000; // left and right of the dash here
constexpr uint32_t COVER_EX_DASH_BLOCKED_RIGHT = 0x200000;
constexpr uint32_t COVER_EX_DASH_BLOCKED = COVER_EX_DASH_BLOCKED_LEFT | COVER_EX_DASH_BLOCKED_RIGHT;
constexpr uint32_t COVER_EX_DASH_IN = 0x400000; // a dash from outside of cover
constexpr uint32_t COVER_EX_LEFT_AIMING = 0x800000;
constexpr uint32_t COVER_EX_EXIT_DELAY = 0x1000000; // the stick does not end cover for a moment
constexpr uint32_t COVER_EX_PEEK_EDGE = 0x2000000;  // near enough to the edge to look around it
constexpr uint32_t COVER_EX_UNKNOWN_4000000 = 0x4000000;
// 0x8000000 and 0x10000000 are for dashes along a cover_side_link. bg_cover_link.cpp keeps a list of these entities
// (0x101D8D20 to 0x101DAEF0), but nothing in this DLL puts one into it, so all of that never runs and is left out.
constexpr uint32_t COVER_EX_RUNS_INTO_WALL = 0x20000000;
constexpr uint32_t COVER_EX_EXIT_NOW = 0x40000000;
constexpr uint32_t COVER_EX_DASH_TARGET = 0x80000000; // surfaceNormal and nearestPos of coverBGInfo_t are such a target

// coverBGInfo_t::pushFlags, relative to the wall. My names.
enum CoverPush : uint32_t
{
    COVER_PUSH_FORWARD = 0x1,
    COVER_PUSH_RIGHT = 0x2,
    COVER_PUSH_LEFT = 0x4,
    COVER_PUSH_BACK = 0x8,
    COVER_PUSH_DASH = 0x10, // unknown_1D of the command, which nothing sets
};

// The surface must also have SURF_PLAYERCOVER
constexpr uint32_t MASK_COVER_BRUSH = 0x10000000;
constexpr uint32_t MASK_COVER_SOLID = 0x810411;   // what can hide a player
constexpr uint32_t MASK_COVER_MOVE = 0x810011;    // what stops one
constexpr uint32_t MASK_COVER_BODY = 0x2810011;   // the same with other players

inline bool IsInCover(const playerState_t *ps)
{
    return (ps->coverState.flags & COVER_IN_COVER) != 0;
}

inline bool Cover_FacesRight(const playerState_t *ps)
{
    return (ps->coverState.flags & COVER_FACES_RIGHT) != 0;
}

// jb_mp_s: 0x101FDF10
inline coverBGInfo_t *Cover_GetBGInfo(const playerState_t *ps)
{
    return &BG_ClientInfo(ps)->cover;
}

// jb_mp_s: 0x101FDEF0
inline bool Cover_IsDucking(const playerState_t *ps)
{
    return (ps->pm_flags & PMF_DUCKED) != 0 || (ps->coverState.flags & COVER_MUST_DUCK) != 0;
}

// Along the wall to the right of somebody who faces it.
inline void Cover_WallRight(const float *normal, float *right)
{
    const float up[3] = { 0.0f, 0.0f, 1.0f };
    bg_math::Vec3Cross(up, normal, right);
}

inline void Cover_WallSide(const float *normal, bool right, float *side)
{
    Cover_WallRight(normal, side);
    if (!right)
        bg_math::Vec3Scale(side, -1.0f, side);
}

inline bool Cover_Hit(const trace_t &trace) // something, but not from the inside
{
    return trace.fraction != 1.0f && !trace.allsolid && !trace.startsolid;
}

inline bool Cover_HitOrSolid(const trace_t &trace)
{
    return trace.fraction != 1.0f || trace.allsolid || trace.startsolid;
}

inline bool Cover_HitCover(const trace_t &trace)
{
    return Cover_Hit(trace) && (trace.surfaceFlags & SURF_PLAYERCOVER) != 0;
}

// 0 to 65535 is a full turn in aimAngleRange, and 500 units a second in dashSpeed.
inline float Cover_UnpackAngle(int32_t angle)
{
    return (float)((double)(uint32_t)angle * 360.0 / 65535.0);
}

inline float Cover_UnpackDashSpeed(const playerState_t *ps)
{
    return (float)((double)(uint32_t)ps->coverState.dashSpeed * 500.0 / 65535.0);
}

// ---- bg_cover_surface.cpp ----

void Cover_DuckForWall(playerState_t *ps); // my name
bool Cover_PushesToward(const float *dir, int32_t minLength, const float *forward, const pmove_t *pm, float cosMin);
// The wall in front of pos, moved side units to the right and height up. False: none, or not the same wall.
bool Cover_TraceWall(const float *pos, pmove_t *pm, float dist, float side, float height, float *hitPos,
    float *hitNormal, bool needCover, bool needSolid, bool readEntity);
void Cover_CheckStandingWall(pmove_t *pm, const float *pos);
bool Cover_FindSurface(const float *pos, pmove_t *pm, const float *dir, float *normal, float *nearestPos,
    int32_t tries, float step, bool force);
void Cover_UpdateSurfaceInfo(pmove_t *pm);

bool Cover_CheckYaw360Range(float yaw, float min, float max);

// ---- bg_cover.cpp ----

bool Cover_ScanIsCurrent(const playerState_t *ps); // the edges were looked for in this stance and direction
bool Cover_IsNearingEdge(const playerState_t *ps);
bool Cover_IsNearingPeekEdge(const playerState_t *ps); // my name
bool Cover_IsCornerPosValid(const playerState_t *ps);
bool Cover_PushesToSide(const playerState_t *ps); // the one the player faces
float Cover_GetCornerAimYaw(const playerState_t *ps, float offset); // my name
// How many degrees yaw is past aroundYaw, to the side of the corner. 0: not at all.
float Cover_GetAngleAroundCorner(uint32_t flags, float yaw, float aroundYaw); // my name

// ---- bg_cover_animation.cpp ----

void Cover_InitAnimData(const playerState_t *ps);
void Cover_ExitAnimData(const playerState_t *ps);

} // namespace qos
