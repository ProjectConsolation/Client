// Traversals: ladders, pipes, mantling, ledges, beams, wall hugging and transitions. The player follows the motion of
// the animations of mp/playeranim_mp.script. jb_mp_s: 0x101EC1B0 to 0x101F6060.
//
// What trav_debug and trav_debug3D show is left out, and the calls to two functions of bgs that do nothing
// (unknown_160544 and unknown_160548).

#include "bg_cover.h"
#include "bg_customcamera.h"
#include "bg_local.h"
#include "bg_weapons.h"
#include "qcommon/cm_public.h"
#include "xanim/xanim.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

BGCameraHooks bg_serverCameraHooks;
BGCameraHooks bg_clientCameraHooks;
uint32_t (*bg_hooksFindScriptString)(const char *text);

bool CustomCamera_IsActive(const playerState_t *ps, int32_t localClientNum)
{
    const BGCameraHooks &hooks = BG_CameraHooks(localClientNum);
    return hooks.isActive && hooks.isActive(ps, localClientNum);
}

// ---- names; all of them are mine ----

// Of the brushes that a player can climb on
constexpr uint32_t MASK_TRAVERSAL = 0x1000000;
constexpr uint32_t MASK_TRAVERSAL_BODY = 0x2810011;
constexpr uint32_t SURF_CLIMB = 0x8;

// travState.anim: which part of a traversal is played. The animation is that of move type ANIM_MT_CLIMB_ROOT + anim.
enum TraversalAnim : int32_t
{
    TRAV_ANIM_NONE = 0,
    TRAV_ANIM_IDLE = 1,
    TRAV_ANIM_UP = 2,   // on a ledge or a beam: along it
    TRAV_ANIM_DOWN = 3, // on a beam: turns around
    TRAV_ANIM_MISC = 4, // a stop on a ladder, the mantle, a dash along a ledge
    TRAV_ANIM_GET_ON_TOP = 5,
    TRAV_ANIM_GET_OFF_TOP = 6,
    TRAV_ANIM_GET_ON_BOTTOM = 7,
    TRAV_ANIM_GET_OFF_BOTTOM = 8,
    TRAV_ANIM_COUNT = 9,
};

// travState.flags
enum TraversalFlags : uint32_t
{
    TRF_ON_THE_WAY = 0x1, // the player goes on by himself until the next animation
    TRF_FROM_TOP = 0x2,   // he faces along the normal of the surface
    TRF_FROM_LEDGE = 0x4, // the same
    TRF_ANIM_SET = 0x8,
    TRF_BLOCKED = 0x10,         // stands still: the way on is not allowed
    TRF_END_AFTER_ANIM = 0x20,  // he falls
    TRF_ENDED = 0x40,
    TRF_NO_JUMP = 0x200, // stops the jump off; nothing that sets it was found
    TRF_BEAM_REVERSED = 0x400,
    TRF_FRESH = 0x800, // does not come from another traversal; nothing that reads it was found
    TRF_KEPT = 0x604,  // stay when the animation changes
};
constexpr uint32_t TRF_REVERSED = TRF_FROM_TOP | TRF_FROM_LEDGE;

// The key travLinkFlags of an entity: where he can go on from it.
enum TraversalLink : uint32_t
{
    TRAV_LINK_CLIMB_BOTTOM = 0x2,
    TRAV_LINK_CLIMB_TOP = 0x4,
    TRAV_LINK_MANTLE = 0x20,
    TRAV_LINK_TRANSITION = 0x40,
    TRAV_LINK_ORIGIN = 0x100, // the place is that of the entity it links to
    TRAV_LINK_NO_START_HIDE = 0x200,
};

// The key travRestrictFlags
enum TraversalRestrict : uint32_t
{
    TRAV_NO_GET_ON_TOP = 0x1,
    TRAV_NO_GET_ON_BOTTOM = 0x2,
    TRAV_NO_GET_OFF_TOP = 0x4,
    TRAV_NO_GET_OFF_BOTTOM = 0x8,
    TRAV_NO_JUMP_OFF = 0x10,
    TRAV_NO_CLIMB_UP = 0x20,
    TRAV_NO_CLIMB_DOWN = 0x40,
};

// The key travMantleFlags
enum TraversalMantleFlags : uint32_t
{
    TRAV_MANTLE_ON = 0x1,
    TRAV_MANTLE_OVER_LONG = 0x2,
    TRAV_MANTLE_OVER_SHORT = 0x4,
};

constexpr uint32_t TRAV_GENERAL_REQUIRE_BUTTON = 0x1; // the key travGeneralFlags

enum TraversalClass : int32_t // named as in trav_debug3D
{
    TRAV_CLASS_NONE = 0,
    TRAV_CLASS_BALANCE = 1,
    TRAV_CLASS_CLIMB = 2,
    TRAV_CLASS_MANTLE = 3,
    TRAV_CLASS_TRANSITION = 4,
    TRAV_CLASS_WALL = 5,
};

enum TraversalInput : int32_t
{
    TRAV_INPUT_NONE = -1,
    TRAV_INPUT_FORWARD = 0,
    TRAV_INPUT_SIDE = 1,
    TRAV_INPUT_CLIMB = 2,
    TRAV_INPUT_BALANCE = 3,
};

struct TraversalNextAnim
{
    int32_t anim;
    int32_t animXfer;
    int32_t blendTime; // ms, -1: that of the animation
};

struct TraversalDef
{
    const char *name; // what scripts get in their notify
    TraversalNextAnim next[TRAV_ANIM_COUNT];
    TraversalInput input;
    TraversalClass travClass;
    int32_t modifierCount;
    const char *const *modifiers; // the condition "modifier" of the animation script, by animModifier
    float centerStep; // the steps in which the middle of the surface is searched
};

// jb_mp_s: 0x10472F50, 0x10472FC0, 0x10473050
static const char *const s_travBeamModifiers[] = { nullptr, "left_fall", "left_extreme", "left_slight", "center",
    "right_slight", "right_extreme", "right_fall" };
static const char *const s_travMantleModifiers[] = { "cover_left_on", "cover_left_over_long", "cover_left_over_short",
    "cover_right_on", "cover_right_over_long", "cover_right_over_short", "stand_on", "stand_over_long",
    "stand_over_short" };
static const char *const s_travSideModifiers[] = { "left", "right" };

// jb_mp_s: 0x1055656C, filled by 0x101EC690 to 0x101ECC10
#define TRAV_NEXT_NONE { 0, 0, -1 }
#define TRAV_MANTLE_DEF                                                                                                \
    {                                                                                                                  \
        "mantle",                                                                                                      \
            { TRAV_NEXT_NONE, TRAV_NEXT_NONE, TRAV_NEXT_NONE, TRAV_NEXT_NONE, TRAV_NEXT_NONE, TRAV_NEXT_NONE,          \
                TRAV_NEXT_NONE, TRAV_NEXT_NONE, TRAV_NEXT_NONE },                                                      \
            TRAV_INPUT_FORWARD, TRAV_CLASS_MANTLE, 9, s_travMantleModifiers, 0.0f                                      \
    }
#define TRAV_CLIMB_NEXT                                                                                                \
    {                                                                                                                  \
        TRAV_NEXT_NONE, TRAV_NEXT_NONE, { 2, 0, -1 }, { 3, 0, -1 }, { 4, 0, -1 }, { 3, 0, 0 }, TRAV_NEXT_NONE,         \
            { 2, 0, 0 }, TRAV_NEXT_NONE                                                                                \
    }
static const TraversalDef s_travDefs[] = {
    { "invalid", {}, TRAV_INPUT_NONE, TRAV_CLASS_NONE, 0, nullptr, 0.0f },
    { "beam",
        { TRAV_NEXT_NONE, { 1, 0, -1 }, { 2, 0, -1 }, { 8, 0, -1 }, { 1, 0, -1 }, TRAV_NEXT_NONE, TRAV_NEXT_NONE,
            TRAV_NEXT_NONE, { 1, 0, -1 } },
        TRAV_INPUT_BALANCE, TRAV_CLASS_BALANCE, 8, s_travBeamModifiers, 0.0f },
    { "ladder", TRAV_CLIMB_NEXT, TRAV_INPUT_CLIMB, TRAV_CLASS_CLIMB, 0, nullptr, 2.0f },
    { "ledge",
        { TRAV_NEXT_NONE, { 1, 0, -1 }, { 1, 0, 0 }, TRAV_NEXT_NONE, { 1, 2, 150 }, { 6, 0, 0 }, { 6, 0, -1 },
            TRAV_NEXT_NONE, TRAV_NEXT_NONE },
        TRAV_INPUT_SIDE, TRAV_CLASS_WALL, 2, s_travSideModifiers, 0.0f },
    TRAV_MANTLE_DEF,
    TRAV_MANTLE_DEF,
    TRAV_MANTLE_DEF,
    { "pipe", TRAV_CLIMB_NEXT, TRAV_INPUT_CLIMB, TRAV_CLASS_CLIMB, 0, nullptr, 1.0f },
    { "transition",
        { TRAV_NEXT_NONE, TRAV_NEXT_NONE, TRAV_NEXT_NONE, TRAV_NEXT_NONE, TRAV_NEXT_NONE, TRAV_NEXT_NONE,
            TRAV_NEXT_NONE, TRAV_NEXT_NONE, TRAV_NEXT_NONE },
        TRAV_INPUT_NONE, TRAV_CLASS_TRANSITION, 0, nullptr, 1.0f },
    { "wallhug",
        { TRAV_NEXT_NONE, TRAV_NEXT_NONE, { 2, 0, -1 }, { 3, 0, -1 }, TRAV_NEXT_NONE, TRAV_NEXT_NONE, TRAV_NEXT_NONE,
            TRAV_NEXT_NONE, TRAV_NEXT_NONE },
        TRAV_INPUT_SIDE, TRAV_CLASS_WALL, 2, s_travSideModifiers, 0.0f },
};
#undef TRAV_NEXT_NONE
#undef TRAV_MANTLE_DEF
#undef TRAV_CLIMB_NEXT
constexpr int32_t TRAV_TYPE_COUNT = 10;
static_assert(sizeof(s_travDefs) / sizeof(s_travDefs[0]) == TRAV_TYPE_COUNT);

// jb_mp_s: 0x10576450, by anim and animModifier
static const char *const s_travLedgeCameras[TRAV_ANIM_COUNT - 1][2] = { { nullptr, nullptr },
    { "ledge_idle_left.cam", "ledge_idle_right.cam" }, { "ledge_strafe_left.cam", "ledge_strafe_right.cam" },
    { nullptr, nullptr }, { "ledge_dash_left.cam", "ledge_dash_right.cam" },
    { "ledge_peek_left.cam", "ledge_peek_right.cam" }, { "ledge_peek_idle_left.cam", "ledge_peek_idle_right.cam" },
    { "ledge_strafe_left.cam", "ledge_strafe_right.cam" } };

static const TraversalDef &Traversal_GetDef(int32_t type)
{
    return s_travDefs[type];
}

static bool Traversal_IsMantleType(int32_t type)
{
    return type >= TRAV_MANTLE_44 && type <= TRAV_MANTLE_56;
}

static bool Traversal_IsActive(const playerState_t *ps)
{
    return (ps->pm_flags & PMF_TRAVERSING) != 0;
}

// The three values at the end of the state are floats or ints, by type.
static float Traversal_GetValue(const playerState_t *ps, int32_t index)
{
    float value;
    std::memcpy(&value, &ps->travState.anonymous[index], sizeof(value));
    return value;
}

static void Traversal_SetValue(playerState_t *ps, int32_t index, float value)
{
    std::memcpy(&ps->travState.anonymous[index], &value, sizeof(value));
}

static void Traversal_Rotate(float *v, float yaw) // jb_mp_s: 0x1026AD60
{
    float dir[2];
    YawVector(yaw, dir);
    const float x = (float)((double)v[0] * dir[0] - (double)v[1] * dir[1]);
    const float y = (float)((double)v[0] * dir[1] + (double)v[1] * dir[0]);
    v[0] = x;
    v[1] = y;
}

static void Traversal_LerpTrace(const float *start, const float *end, const trace_t &trace, float *out)
{
    Vec3Lerp(start, end, trace.fraction, out);
}

static void Traversal_Notify(const playerState_t *ps, int32_t type, const char *what)
{
    // Clients have no scripts
    if (!bgs->isServer || !bgs->notify || !bg_hooksFindScriptString)
        return;
    bgs->notify(ps->clientNum, 0, bg_hooksFindScriptString(Traversal_GetDef(type).name), 1,
        bg_hooksFindScriptString(what));
}

// ---- the entity that the brush belongs to ----

static const entityState_t *Traversal_GetEntity(int32_t entityId, int32_t localClientNum)
{
    if ((uint32_t)entityId >= ENTITYNUM_NONE)
        return nullptr;
    return bgs->getEntityState(localClientNum, entityId);
}

// jb_mp_s: 0x101EC320. The place of the entity that it links to
static bool Traversal_GetLinkedPos(int32_t entityId, int32_t localClientNum, float *origin, float *angles)
{
    const entityState_t *const es = Traversal_GetEntity(entityId, localClientNum);
    if (!es || !es->target || !bgs->findEntityByTargetname)
        return false;
    const int32_t target = bgs->findEntityByTargetname(localClientNum, (uint16_t)es->target);
    // SUQOS: DEVIATION - the DLL goes on with the number of the string as an entity
    if ((uint32_t)target >= ENTITYNUM_NONE)
        return false;
    return bgs->getEntityOriginAngles(localClientNum, target, origin, angles);
}

// jb_mp_s: 0x101EC3D0
static uint32_t Traversal_GetLinkFlags(int32_t entityId, int32_t localClientNum)
{
    const entityState_t *const es = Traversal_GetEntity(entityId, localClientNum);
    return es ? (uint32_t)es->lerp.u.anonymous.data[6] : 0;
}

// Can he go on in this way from the last traversal, from this one, or with the entity? jb_mp_s: 0x101EC410
static bool Traversal_HasLink(int32_t entityId, const playerState_t *ps, int32_t localClientNum, uint32_t link)
{
    const TraversalState &trav = ps->travState;
    if ((BG_ClientInfo(ps)->cover.travLinkFlags & link) != 0)
        return true;
    if (Traversal_IsActive(ps))
    {
        if (trav.type == TRAV_LEDGE && (link & (TRAV_LINK_CLIMB_BOTTOM | TRAV_LINK_CLIMB_TOP | TRAV_LINK_MANTLE |
                                                   TRAV_LINK_TRANSITION)) != 0)
            return true;
        if ((Traversal_GetLinkFlags(trav.entityId, localClientNum) & link) != 0)
            return true;
    }
    if ((uint32_t)entityId >= ENTITYNUM_NONE || entityId == trav.entityId)
        return false;
    return (Traversal_GetLinkFlags(entityId, localClientNum) & link) != 0;
}

// jb_mp_s: 0x101EC4A0
static bool Traversal_IsRestricted(int32_t entityId, int32_t localClientNum, uint32_t restrict)
{
    const entityState_t *const es = Traversal_GetEntity(entityId, localClientNum);
    return es && (restrict & (uint32_t)es->lerp.u.anonymous.data[5]) != 0;
}

// jb_mp_s: 0x101EC4E0
static bool Traversal_HasMantleFlag(int32_t entityId, int32_t localClientNum, uint32_t flag)
{
    const entityState_t *const es = Traversal_GetEntity(entityId, localClientNum);
    return es && (flag & (uint32_t)es->lerp.u.anonymous.data[4]) != 0;
}

// jb_mp_s: 0x101EC520
static bool Traversal_RequiresButton(int32_t entityId, int32_t localClientNum)
{
    const entityState_t *const es = Traversal_GetEntity(entityId, localClientNum);
    return es && ((uint32_t)es->lerp.u.anonymous.data[3] & TRAV_GENERAL_REQUIRE_BUTTON) != 0;
}

// The hash for the condition "context" of the animation script: travAnimCfg, else travCfg
static uint32_t Traversal_GetContext(int32_t entityId, int32_t localClientNum)
{
    const entityState_t *const es = Traversal_GetEntity(entityId, localClientNum);
    if (!es)
        return 0;
    return (uint32_t)(es->lerp.u.anonymous.data[2] ? es->lerp.u.anonymous.data[2] : es->lerp.u.anonymous.data[1]);
}

// What the player may do next, for the hint on the screen. jb_mp_s: 0x101EC1E0
static void Traversal_SetHint(const playerState_t *ps, int32_t hint)
{
    BG_ClientInfo(ps)->cover.travHint = hint;
}

// jb_mp_s: 0x101EC1B0
int32_t Traversal_GetHint(const playerState_t *ps)
{
    return BG_ClientInfo(ps)->cover.travHint;
}

// jb_mp_s: 0x101EE230 (Trav_Type)
static int32_t Trav_Type(const trace_t &trace, int32_t localClientNum)
{
    if ((trace.surfaceFlags & SURF_MANTLE) != 0)
        return TRAV_MANTLE_44;
    if ((trace.surfaceFlags & SURF_CLIMB) == 0)
        return TRAV_INVALID;
    if (trace.hitType == TRACE_HITTYPE_ENTITY && trace.hitId && trace.hitId < ENTITYNUM_WORLD)
    {
        const entityState_t *const es = bgs->getEntityState(localClientNum, trace.hitId);
        if (es && es->lerp.u.anonymous.data[0])
        {
            if (es->lerp.u.anonymous.data[0] < TRAV_TYPE_COUNT)
                return es->lerp.u.anonymous.data[0];
            BG_Printf("invalid traversal type");
        }
    }
    return TRAV_LADDER;
}

static uint8_t Traversal_SurfaceType(const trace_t &trace)
{
    return (uint8_t)((trace.surfaceFlags >> 20) & 0x1F);
}

// ---- the animations ----

static uint64_t Traversal_HashCondition(uint32_t hash)
{
    return (uint64_t)(int64_t)(int32_t)hash;
}

static void Traversal_SetConditions(const playerState_t *ps, int32_t localClientNum, int32_t type, int32_t modifier,
    int32_t entityId)
{
    const TraversalDef &def = Traversal_GetDef(type);
    uint64_t *const conditions = BG_ClientInfo(ps)->clientConditions;
    conditions[ANIM_COND_TRAVERSAL] = (uint64_t)type;
    conditions[ANIM_COND_CONTEXT] = Traversal_HashCondition(Traversal_GetContext(entityId, localClientNum));
    // SUQOS: DEVIATION - the DLL reads what lies behind the list for a number that is too big: getting on a ladder from
    // the top gives it the number of the entity. No animation of a ladder asks for the modifier.
    const char *const name = modifier >= 0 && modifier < def.modifierCount ? def.modifiers[modifier] : nullptr;
    conditions[ANIM_COND_MODIFIER] = name ? Traversal_HashCondition(BG_StringHashValue(name)) : 0;
}

// jb_mp_s: 0x101EE340. Null: the script has none
static const XAnimParts *Traversal_GetAnim(const playerState_t *ps, int32_t localClientNum, int32_t type, int32_t anim,
    int32_t modifier, int32_t entityId)
{
    Traversal_SetConditions(ps, localClientNum, type, modifier, entityId);
    const char *const name = BG_GetScriptAnimName((scriptAnimMoveTypes_t)(ANIM_MT_CLIMB_ROOT + anim), ps->clientNum);
    return name ? XAnimFindData(name) : nullptr;
}

static int32_t Traversal_GetAnimLength(const XAnimParts *parts) // ms
{
    return (int32_t)((float)((double)parts->numframes / parts->framerate) * 1000.0);
}

// The motion of an animation from its start to a time from 0 to 1. jb_mp_s: 0x1034BEE0
static void Traversal_CalcAbsDelta(const XAnimParts *parts, float time, float *rot, float *pos)
{
    rot[0] = 0.0f;
    rot[1] = 1.0f;
    Vec3Clear(pos);
    if (!parts->bDelta)
        return;
    float delta[2];
    XAnim_CalcDeltaForTime(parts, time, delta, pos);
    const float z = (float)(delta[0] * 0.00003051850944757462);
    const float w = (float)(delta[1] * 0.00003051850944757462);
    if (z == 0.0f && w == 0.0f)
        return;
    rot[0] = z;
    rot[1] = w;
}

// msec -1: the whole of it. The motion is that of a player who faces 0 degrees. jb_mp_s: 0x101EE670
static void Traversal_GetAnimDelta(pmove_t *pm, int32_t type, int32_t anim, int32_t modifier, int32_t entityId,
    int32_t msec, float *delta, float *yaw)
{
    float unusedYaw;
    if (!yaw)
        yaw = &unusedYaw;
    *yaw = 0.0f;
    Vec3Clear(delta);
    const XAnimParts *const parts =
        Traversal_GetAnim(pm->ps, bgs->getLocalClientNum(pm), type, anim, modifier, entityId);
    if (!parts)
        return;
    const int32_t length = Traversal_GetAnimLength(parts);
    if (msec == -1)
        msec = length;
    float rot[2];
    Traversal_CalcAbsDelta(parts, length <= 0 ? 0.0f : (float)((double)msec / length), rot, delta);
    const double zz = (double)rot[0] * rot[0];
    const double scale = 2.0 / (float)((double)rot[1] * rot[1] + zz);
    *yaw = (float)(FloatAtan2((float)((double)rot[0] * rot[1] * scale), (float)(1.0 - scale * zz)) * 57.2957763671875);
}

// jb_mp_s: 0x101EE430 (Trav_CalcSpeedMultiplier)
static void Trav_CalcSpeedMultiplier(int32_t localClientNum, playerState_t *ps)
{
    TraversalState &trav = ps->travState;
    const XAnimParts *const parts =
        Traversal_GetAnim(ps, localClientNum, trav.type, trav.anim, trav.animModifier, trav.entityId);
    if (!parts)
        return;
    const int32_t length = Traversal_GetAnimLength(parts);
    float rot[2];
    float delta[3];
    Traversal_CalcAbsDelta(parts, 1.0f, rot, delta);
    const float animSpeed = length ? (float)((double)Vec3Length(delta) / length) : 0.0f;
    float speed = animSpeed;
    if (trav.anim == TRAV_ANIM_UP)
    {
        if (trav.type == TRAV_LADDER)
            speed = (float)((double)bgv.trav_ladder_up_speed.value * animSpeed);
        else if (trav.type == TRAV_PIPE)
            speed = (float)((double)bgv.trav_pipe_up_speed.value * animSpeed);
        else if (trav.type == TRAV_BEAM)
            speed = (float)(bgv.bal_move_speed.value / 1000.0);
    }
    else if (trav.anim == TRAV_ANIM_DOWN)
    {
        if (trav.type == TRAV_LADDER)
            speed = (float)((double)bgv.trav_ladder_down_speed.value * animSpeed);
        else if (trav.type == TRAV_PIPE)
            speed = (float)((double)bgv.trav_pipe_down_speed.value * animSpeed);
    }
    trav.animSpeedMult = animSpeed <= 0.00050000002f ? 1.0f : (float)((double)speed / animSpeed);
    if (trav.type == TRAV_BEAM && trav.anim == TRAV_ANIM_UP && trav.animModifier == 4 &&
        Traversal_GetContext(trav.entityId, localClientNum) == BG_StringHashValue("inclined_beam"))
        trav.animSpeedMult = 1.0f;
}

// ---- the camera ----

// jb_mp_s: 0x101EE2C0
static void Traversal_PopCamera(const playerState_t *ps)
{
    coverBGInfo_t &info = BG_ClientInfo(ps)->cover;
    if (!bgs->isServer || !info.travCameraId)
        return;
    if (bg_serverCameraHooks.pop)
        bg_serverCameraHooks.pop(info.travCameraId, ps->clientNum);
    info.travCameraId = 0;
    info.travCameraFile = 0;
    info.travCamera = 0;
}

static void Traversal_PushCamera(const playerState_t *ps, const CustomCameraView &view)
{
    Traversal_PopCamera(ps);
    if (bg_serverCameraHooks.push)
        BG_ClientInfo(ps)->cover.travCameraId = bg_serverCameraHooks.push(view, ps->clientNum);
}

// The camera of the brush, from the file of the kind of traversal. jb_mp_s: 0x101EE880 (Trav_StartCustomCam)
static void Trav_StartCustomCam(const playerState_t *ps, int32_t localClientNum)
{
    const TraversalState &trav = ps->travState;
    if (!bgs->isServer)
        return;
    if (trav.type == TRAV_BEAM && (trav.animModifier == 7 || trav.animModifier == 1))
        return;
    if (trav.type == TRAV_LEDGE && trav.anim == TRAV_ANIM_GET_OFF_BOTTOM)
        return;
    if (Traversal_IsMantleType(trav.type) && (uint32_t)trav.animModifier <= 5)
    {
        CustomCameraView view;
        view.viewType = 4; // CUSTOM_CAMERA_VIEW_ENTITY
        view.entity = ps->clientNum;
        Vec3Set(view.origin, 0.1f, -5.0f, 66.1f);
        view.lerp = view.dofLerp = view.fovLerp = { 1.0f, 1.0f, 0.0f };
        Traversal_PushCamera(ps, view);
        return;
    }

    // jb_mp_s: 0x101ECD70
    const char *file = "traversal.cam";
    if (trav.type == TRAV_LEDGE && trav.anim < TRAV_ANIM_COUNT - 1 && s_travLedgeCameras[trav.anim][trav.animModifier])
        file = s_travLedgeCameras[trav.anim][trav.animModifier];
    const entityState_t *const es = Traversal_GetEntity(trav.entityId, localClientNum);
    const uint32_t camera = es ? (uint32_t)es->lerp.u.anonymous.data[1] : 0;
    const uint32_t fileHash = BG_StringHashValue(file);

    coverBGInfo_t &info = BG_ClientInfo(ps)->cover;
    if (info.travCameraId)
    {
        if (fileHash == info.travCameraFile && camera == info.travCamera)
            return;
        Traversal_PopCamera(ps);
    }
    if (!fileHash || !camera || !bg_serverCameraHooks.pushExternal)
        return;
    info.travCameraId = bg_serverCameraHooks.pushExternal(file, camera, ps->clientNum);
    if (info.travCameraId)
    {
        info.travCameraFile = fileHash;
        info.travCamera = camera;
    }
}

// Stays where the camera is and looks at the player who falls. jb_mp_s: 0x101F41F0 (Trav_SwitchToDeathCustomCam)
static void Trav_SwitchToDeathCustomCam(const playerState_t *ps, int32_t localClientNum)
{
    if (!bgs->isServer)
        return;
    CustomCameraView view;
    view.viewType = 1; // CUSTOM_CAMERA_VIEW_WORLD
    view.lookAtEntity = ps->clientNum;
    float angles[3];
    if (bg_serverCameraHooks.calculateView)
        bg_serverCameraHooks.calculateView(ps, localClientNum, view.origin, angles);
    if (ps->travState.type == TRAV_BEAM)
        view.lookAtOffset[2] = -36.0f;
    view.lerp = { 1.5f, -1.0f, -1.0f };
    Traversal_PushCamera(ps, view);
}

// ---- one step ----

// jb_mp_s: 0x101EEAD0
static void Traversal_SetAnim(playerState_t *ps, int32_t localClientNum, int32_t anim, int32_t modifier, uint32_t flags,
    int32_t animXfer, int32_t blendTime)
{
    if (!Traversal_IsActive(ps))
        return;
    TraversalState &trav = ps->travState;
    trav.flags = flags | (trav.flags & TRF_KEPT) | TRF_ANIM_SET;
    trav.anim = anim;
    trav.animModifier = modifier;
    trav.animTimer = 0.0f;
    Trav_CalcSpeedMultiplier(localClientNum, ps);
    trav.animXfer = animXfer;
    coverBGInfo_t &info = BG_ClientInfo(ps)->cover;
    info.travAnimXfer = animXfer;
    info.climbBlendTime = blendTime;
    if (trav.anim)
        Trav_StartCustomCam(ps, localClientNum);
}

// jb_mp_s: 0x101EDEB0
void Traversal_CapView(playerState_t *ps)
{
    const TraversalState &trav = ps->travState;
    float yaw = (float)((double)trav.yaw + 180.0 + trav.unknown_18);
    if ((trav.flags & TRF_REVERSED) != 0)
        yaw = (float)(yaw - 180.0);
    const float delta = AngleNormalize180((float)((double)yaw - ps->viewangles[YAW]));
    const float cap = bgv.trav_view_yawcap.value;
    if (delta <= cap && delta >= -cap)
        return;
    const float over = delta <= cap ? (float)((double)cap + delta) : (float)((double)delta - cap);
    ps->delta_angles[YAW] = (float)((double)ps->delta_angles[YAW] + over);
    ps->viewangles[YAW] =
        AngleNormalize360(over <= 0.0f ? (double)yaw + cap : (double)yaw - cap);
}

// The stick, from 0 to 1, for the climb up or down
static float Traversal_GetClimbInput(const pmove_t *pm, int32_t anim)
{
    const int32_t forward = pm->cmd.forwardmove;
    if (!forward)
        return 0.0f;
    float input = std::fabs((float)(forward / 127.0));
    if (anim == TRAV_ANIM_UP && bgv.trav_climb_up_var_speed_min.value > input)
        input = bgv.trav_climb_up_var_speed_min.value;
    if (anim == TRAV_ANIM_DOWN && bgv.trav_climb_down_var_speed_min.value > input)
        input = bgv.trav_climb_down_var_speed_min.value;
    return forward < 0 ? -input : input;
}

// Moves the player with the animation. jb_mp_s: 0x101EF410
static void Traversal_MoveByAnim(pmove_t *pm, float msec)
{
    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    const TraversalDef &def = Traversal_GetDef(trav.type);
    const XAnimParts *const parts =
        Traversal_GetAnim(ps, localClientNum, trav.type, trav.anim, trav.animModifier, trav.entityId);
    const int32_t length = parts ? Traversal_GetAnimLength(parts) : 0;
    if (!length || (trav.flags & TRF_BLOCKED) != 0)
        return;

    float rate = 1.0f;
    if (def.travClass == TRAV_CLASS_CLIMB && (trav.anim == TRAV_ANIM_UP || trav.anim == TRAV_ANIM_DOWN))
    {
        const float wish = (float)(Traversal_GetClimbInput(pm, trav.anim) * 127.0);
        float speed = Traversal_GetValue(ps, 0);
        if ((wish < 0.0f && speed > 0.0f) || (wish > 0.0f && speed < 0.0f))
        {
            speed = 0.0f;
        }
        else
        {
            const float lerp = bgv.trav_climb_speed_lerp.value;
            speed = (float)((1.0 - lerp) * speed + (double)lerp * wish);
        }
        if (speed > -0.0099999998f && speed < 0.0099999998f)
            speed = 0.0f;
        Traversal_SetValue(ps, 0, speed);
        rate = std::fabs((float)(speed / 127.0));
    }
    if (trav.animTimer == 0.0f && rate == 0.0f)
    {
        rate = 1.0f;
        if (trav.animSpeedScale > 0.0f && trav.animSpeedMult > 0.0f)
            rate = (float)((double)trav.animSpeedScale / trav.animSpeedMult);
    }
    trav.animSpeedScale = (float)((double)trav.animSpeedMult * rate);
    const float oldTimer = trav.animTimer;
    trav.animTimer = (float)((double)trav.animSpeedMult * msec * rate + oldTimer);
    bool finished = false;
    float msecLeft = 0.0f;
    if (trav.animTimer > (float)length)
    {
        msecLeft = (float)((double)trav.animTimer - length);
        trav.animTimer = (float)length;
        finished = true;
    }

    float oldDelta[3];
    float delta[3];
    Traversal_GetAnimDelta(pm, trav.type, trav.anim, trav.animModifier, trav.entityId, (int32_t)oldTimer, oldDelta,
        nullptr);
    Traversal_GetAnimDelta(pm, trav.type, trav.anim, trav.animModifier, trav.entityId, (int32_t)trav.animTimer, delta,
        &trav.unknown_18);
    Vec3Sub(delta, oldDelta, delta);
    Traversal_Rotate(delta, (float)((double)trav.yaw + ((trav.flags & TRF_REVERSED) == 0 ? 180.0 : 0.0)));
    Vec3Add(trav.vPos, delta, trav.vPos);
    Traversal_CapView(ps);

    // Gets there in the first 150 ms
    const int32_t elapsed = pm->cmd.serverTime - trav.timeStart;
    if (elapsed >= 150)
        Vec3Copy(trav.vPos, ps->origin);
    else
        Vec3Lerp(ps->origin, trav.vPos, (float)(elapsed / 150.0), ps->origin);
    if (Vec3Length(delta) > 0.0f)
        Vec3Set(ps->velocity, delta[0], delta[1], 0.0f);

    if (!finished)
        return;
    trav.animTimer = 0.0f;
    uint32_t flags = 0;
    if (trav.anim == def.next[trav.anim].anim)
    {
        Traversal_MoveByAnim(pm, msecLeft);
        flags = (trav.flags & TRF_KEPT) | TRF_ON_THE_WAY;
    }
    if ((trav.flags & TRF_END_AFTER_ANIM) != 0)
    {
        Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_NONE, trav.animModifier, flags, 0, -1);
        return;
    }
    const TraversalNextAnim &next = def.next[trav.anim];
    Traversal_SetAnim(ps, localClientNum, next.anim, trav.animModifier, flags, next.animXfer, next.blendTime);
}

// jb_mp_s: 0x101F0200, with 0x101F00D0
void Traversal_Move(pmove_t *pm, pml_t *pml)
{
    if (!bgv.trav_enable.enabled)
        return;
    playerState_t *const ps = pm->ps;
    const TraversalState &trav = ps->travState;
    Traversal_SetConditions(ps, bgs->getLocalClientNum(pm), trav.type, trav.animModifier, trav.entityId);
    if (trav.anim)
    {
        const scriptAnimMoveTypes_t movetype = (scriptAnimMoveTypes_t)(ANIM_MT_CLIMB_ROOT + trav.anim);
        BG_AnimScriptAnimation(ps, movetype, ANIM_BP_LEGS);
        BG_AnimScriptAnimation(ps, movetype, ANIM_BP_TORSO);
    }
    Traversal_MoveByAnim(pm, (float)pml->msec);
}

// ---- end and start ----

static void Traversal_ClearState(TraversalState &trav)
{
    trav.anim = TRAV_ANIM_NONE;
    trav.animModifier = 0;
    trav.animTimer = 0.0f;
    trav.animSpeedMult = 1.0f;
    trav.animSpeedScale = 1.0f;
    trav.unknown_18 = 0.0f;
    std::memset(trav.anonymous, 0, sizeof(trav.anonymous));
}

// Finds a free place near the end of the traversal, and makes the player stand up or duck.
static void Traversal_PlacePlayer(pmove_t *pm)
{
    static constexpr float lowMaxs[3] = { 15.0f, 15.0f, 30.0f };
    static constexpr float crouchMins[3] = { -15.0f, -15.0f, 6.0f };
    static constexpr float crouchMaxs[3] = { 15.0f, 15.0f, 50.0f };

    playerState_t *const ps = pm->ps;
    float end[3];
    Vec3Copy(ps->origin, end);
    float start[3] = { end[0], end[1], (float)(end[2] + 12.0) };
    trace_t trace;
    PM_playerTrace(pm, &trace, start, playerMins, lowMaxs, end, ps->clientNum, pm->tracemask);
    if (!trace.allsolid && trace.fraction < 1.0f)
        Traversal_LerpTrace(start, end, trace, ps->origin);

    bool crouches = false;
    PM_playerTrace(pm, &trace, ps->origin, playerMins, playerMaxs, ps->origin, ps->clientNum, pm->tracemask);
    if (trace.startsolid)
    {
        PM_playerTrace(pm, &trace, ps->origin, crouchMins, crouchMaxs, ps->origin, ps->clientNum, pm->tracemask);
        crouches = !trace.startsolid;
        if (trace.startsolid)
        {
            float dir[3] = {};
            YawVector(ps->travState.yaw, dir);
            Vec3Copy(ps->origin, end);
            Vec3Mad(end, playerMaxs[0] * 1.5, dir, start);
            PM_playerTrace(pm, &trace, start, crouchMins, crouchMaxs, end, ps->clientNum, pm->tracemask);
            if (!trace.startsolid && trace.fraction < 1.0f)
                Traversal_LerpTrace(start, end, trace, ps->origin);
        }
    }
    BG_AddPredictableEventToPlayerstate(crouches ? EV_STANCE_FORCE_CROUCH : EV_STANCE_FORCE_STAND, 0, ps);
}

// jb_mp_s: 0x101F0230
static void Traversal_End(pmove_t *pm, bool placePlayer)
{
    playerState_t *const ps = pm->ps;
    if (!Traversal_IsActive(ps))
        return;
    TraversalState &trav = ps->travState;
    clientInfo_t *const ci = BG_ClientInfo(ps);
    coverBGInfo_t &info = ci->cover;
    const int32_t type = trav.type;
    const TraversalClass travClass = Traversal_GetDef(type).travClass;

    info.travLinkFlags = Traversal_GetLinkFlags(trav.entityId, bgs->getLocalClientNum(pm));
    info.travHint = 0;
    info.travAnimFrac = 0.0f;
    ci->walkAnimSpeed = 0.0f;
    trav.flags |= TRF_ENDED;
    Traversal_ClearState(trav);
    trav.entityId = ENTITYNUM_NONE;
    trav.surfType = 0;
    trav.timeStart = 0;
    if (travClass == TRAV_CLASS_CLIMB || (travClass == TRAV_CLASS_MANTLE && !info.travCameraId))
        trav.timeStart = pm->cmd.serverTime;
    ps->pm_flags &= ~PMF_TRAVERSING;
    ps->eFlags &= ~EF_TRAVERSING;
    Vec3Copy(trav.vPos, ps->origin);
    ps->weapFlags &= ~PWF_USING_OFFHAND;
    ps->pm_flags &= ~PMF_PRONEMOVE_OVERRIDDEN;
    ps->weaponDelay = 0;
    ps->weaponstate = WEAPON_READY;
    PM_StartWeaponAnim(ps, 0, 0, 0);
    cover_motionBlur = false;
    if (placePlayer)
        Traversal_PlacePlayer(pm);
    if (info.travCamera && info.travCameraFile)
    {
        info.travLinkFlags |= TRAV_LINK_NO_START_HIDE;
        Traversal_PopCamera(ps);
    }
    Traversal_Notify(ps, type, "end");
}

// jb_mp_s: 0x101F08E0
void Traversal_Abort(pmove_t *pm)
{
    Traversal_Notify(pm->ps, pm->ps->travState.type, "abort");
    Traversal_PopCamera(pm->ps);
    Traversal_End(pm, false);
}

// jb_mp_s: 0x101F0FE0
static void Traversal_Start(pmove_t *pm, int32_t type, const float *pos, const float *normal, int32_t entityId,
    uint8_t surfType)
{
    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    if ((ps->coverState.flags & COVER_IN_COVER) != 0)
        Cover_ExitForTraversal(ps, localClientNum, pm->cmd.buttons);
    if ((ps->pm_flags & PMF_MOVING_BODY) != 0)
    {
        ps->pm_flags &= ~PMF_MOVING_BODY;
        pm->cmd.buttons &= ~(uint32_t)(BUTTON_USE | BUTTON_USE_RELOAD);
    }
    if (Traversal_IsActive(ps))
        Traversal_End(pm, true);
    if ((ps->pm_flags & PMF_DUCKED) != 0)
    {
        BG_AddEvent(ps, EV_STANCE_FORCE_STAND, 0);
        ps->pm_flags &= ~PMF_DUCKED;
    }
    if ((ps->pm_flags & PMF_SIGHT_AIMING) != 0)
        PM_ExitAimDownSight(ps);
    if (bg_fallMotionBlur.active)
        bg_fallMotionBlur = {};

    ps->eFlags |= EF_TRAVERSING;
    ps->pm_flags = (ps->pm_flags & ~PMF_TRAVERSE_ENDED) | PMF_TRAVERSING;
    ps->legsTimer = 0;
    ps->torsoTimer = 0;
    coverBGInfo_t &info = BG_ClientInfo(ps)->cover;
    const bool goesOn =
        (info.travLinkFlags & TRAV_LINK_NO_START_HIDE) != 0 && pm->cmd.serverTime - trav.timeStart < 100;
    trav.flags = goesOn ? 0 : (uint32_t)TRF_FRESH;
    trav.entityId = entityId;
    trav.surfType = surfType;
    Traversal_ClearState(trav);
    trav.timeStart = pm->cmd.serverTime;
    trav.type = (TraversalType)type;
    Vec3Copy(pos, trav.vPos);
    trav.yaw = vectoyaw(normal);
    const float dist = bgv.trav_teleport_dist.value;
    if (Vec3DistanceSq(ps->origin, trav.vPos) > (double)dist * dist)
        ps->eFlags ^= EF_TELEPORT_BIT;
    info.travAnimFrac = 0.0f;
    info.travHint = 0;
    Traversal_Notify(ps, type, "begin");
}

// ---- the surface ----

// The middle of a brush under the player. jb_mp_s: 0x101ECDE0
static void Traversal_CenterOnBrush(pmove_t *pm, int32_t type, const float *pos, float *out)
{
    const float step = Traversal_GetDef(type).centerStep;
    if (step == 0.0f)
    {
        Vec3Copy(pos, out);
        return;
    }
    out[2] = pos[2];
    for (int32_t axis = 0; axis < 2; ++axis)
    {
        float point[3] = { pos[0], pos[1], pos[2] };
        const auto isOnBrush = [&] {
            const float start[3] = { point[0], point[1], (float)(pos[2] + 6.0) };
            const float end[3] = { point[0], point[1], (float)(pos[2] - 6.0) };
            trace_t trace;
            PM_trace(pm, &trace, start, vec3_origin, vec3_origin, end, pm->ps->clientNum, MASK_TRAVERSAL);
            return trace.fraction < 1.0f;
        };
        do
            point[axis] = (float)((double)point[axis] - step);
        while (isOnBrush());
        const float low = point[axis];
        do
            point[axis] = (float)((double)point[axis] + step);
        while (isOnBrush());
        out[axis] = (float)((float)((double)low + point[axis]) * 0.5);
    }
}

// The middle of a ladder in front of the player. pos goes one unit out of it. jb_mp_s: 0x101ED3C0
static void Traversal_CenterOnWall(pmove_t *pm, int32_t type, const float *normal, float *pos, float *out)
{
    const float step = Traversal_GetDef(type).centerStep;
    if (step == 0.0f)
    {
        Vec3Copy(pos, out);
        return;
    }
    float forward[3] = {};
    YawVector(vectoyaw(normal), forward);
    const float right[3] = { forward[1], -forward[0], 0.0f };
    Vec3Add(pos, forward, pos);

    float point[3];
    const auto isOnWall = [&] {
        float end[3];
        Vec3Mad(point, -48.0, forward, end);
        trace_t trace;
        PM_trace(pm, &trace, point, vec3_origin, vec3_origin, end, pm->ps->clientNum, MASK_TRAVERSAL);
        return trace.fraction < 1.0f && (trace.surfaceFlags & SURF_CLIMB) != 0;
    };
    Vec3Clear(out);
    for (const float side : { -1.0f, 1.0f })
    {
        Vec3Copy(pos, point);
        do
            Vec3Mad(point, side * step, right, point);
        while (isOnWall());
        do
            Vec3Mad(point, side * step * -0.25, right, point);
        while (!isOnWall());
        Vec3Add(out, point, out);
    }
    Vec3Scale(out, 0.5f, out);
    Vec3Add(out, normal, out);
}

// Walls that nobody may climb over stay, also with the Client mod's bg_disableBarrierClips.
static uint32_t Traversal_GetWallMask(const pmove_t *pm)
{
    return (uint32_t)pm->tracemask | (bgv.bg_disableBarrierClips.enabled ? CONTENTS_PLAYERCLIP : 0);
}

// Something to climb in this direction? jb_mp_s: 0x101EE080
static bool Traversal_TraceClimb(pmove_t *pm, const float *dir, float dist, trace_t *trace)
{
    const playerState_t *const ps = pm->ps;
    float flatDir[3] = { dir[0], dir[1], 0.0f };
    Vec3Normalize(flatDir);
    const float start[3] = { ps->origin[0], ps->origin[1], (float)(ps->origin[2] + 6.0) };
    float end[3];
    Vec3Mad(start, dist, flatDir, end);
    PM_trace(pm, trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_TRAVERSAL);
    return trace->fraction < 1.0f && (trace->surfaceFlags & SURF_CLIMB) != 0;
}

// ---- ladders and pipes ----

// jb_mp_s: 0x101EEBC0
static bool Traversal_CheckGetOffBottom(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    if (Traversal_GetDef(trav.type).travClass != TRAV_CLASS_CLIMB || trav.anim != TRAV_ANIM_DOWN)
        return false;
    if ((trav.flags & TRF_ON_THE_WAY) == 0 && pm->cmd.forwardmove >= 0)
        return false;

    float delta[3];
    Traversal_GetAnimDelta(pm, trav.type, TRAV_ANIM_GET_OFF_BOTTOM, 0, trav.entityId, -1, delta, nullptr);
    const float start[3] = { trav.vPos[0], trav.vPos[1], (float)(trav.vPos[2] + 6.0) };
    const float end[3] = { trav.vPos[0], trav.vPos[1], (float)((double)trav.vPos[2] + delta[2]) };
    trace_t trace;
    PM_trace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, pm->tracemask);
    if (trace.fraction >= 1.0f)
        return false;
    if (Traversal_IsRestricted(trav.entityId, localClientNum, TRAV_NO_GET_OFF_BOTTOM))
    {
        Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_MISC, 0, TRF_BLOCKED, 0, -1);
        return false;
    }
    Traversal_LerpTrace(start, end, trace, trav.vPos);
    trav.vPos[2] = (float)((double)trav.vPos[2] - delta[2]);
    Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_GET_OFF_BOTTOM, 0, 0, 0, -1);
    return true;
}

// jb_mp_s: 0x101EF160 and 0x101EEE90
static bool Traversal_CheckGetOffTop(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    if (Traversal_GetDef(trav.type).travClass != TRAV_CLASS_CLIMB || trav.anim != TRAV_ANIM_UP)
        return false;
    if ((trav.flags & TRF_ON_THE_WAY) == 0 && pm->cmd.forwardmove <= 0)
        return false;

    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    float delta[3];
    Traversal_GetAnimDelta(pm, trav.type, TRAV_ANIM_GET_OFF_TOP, 0, trav.entityId, -1, delta, nullptr);
    const float top[3] = { trav.vPos[0], trav.vPos[1], (float)((double)trav.vPos[2] + delta[2]) };
    float dir[3] = {};
    YawVector((float)(trav.yaw + 180.0), dir);
    float ahead[3];
    Vec3Mad(top, 13.0, dir, ahead);
    trace_t trace;
    PM_playerTrace(pm, &trace, top, vec3_origin, vec3_origin, ahead, ps->clientNum, pm->tracemask);
    if (trace.fraction < 1.0f)
        return false;
    if (Traversal_IsRestricted(trav.entityId, localClientNum, TRAV_NO_GET_OFF_TOP))
    {
        trav.flags |= TRF_BLOCKED;
        return false;
    }
    const float down[3] = { ahead[0], ahead[1], (float)((double)ahead[2] - (float)(delta[2] + 30.0)) };
    PM_trace(pm, &trace, ahead, vec3_origin, vec3_origin, down, ps->clientNum, MASK_TRAVERSAL_BODY);
    if (!trace.startsolid && !trace.allsolid)
        trav.vPos[2] = (float)((float)(((double)down[2] - ahead[2]) * trace.fraction + ahead[2]) - (double)delta[2]);
    Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_GET_OFF_TOP, 0, 0, 0, -1);
    return true;
}

// What the stick says for this kind: forward or sideways
static int32_t Traversal_GetMoveInput(const pmove_t *pm)
{
    switch (Traversal_GetDef(pm->ps->travState.type).input)
    {
    case TRAV_INPUT_FORWARD:
    case TRAV_INPUT_CLIMB:
        return pm->cmd.forwardmove;
    case TRAV_INPUT_SIDE:
        return pm->cmd.rightmove;
    default:
        return 0;
    }
}

// jb_mp_s: 0x101EF1B0
static bool Traversal_CheckStopClimb(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    if (Traversal_GetDef(trav.type).travClass != TRAV_CLASS_CLIMB || trav.anim != TRAV_ANIM_DOWN)
        return false;
    if (Traversal_IsRestricted(trav.entityId, localClientNum, TRAV_NO_CLIMB_DOWN) ||
        (pm->cmd.buttons & BUTTON_JUMP) != 0 || Traversal_GetMoveInput(pm))
        return false;
    Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_MISC, trav.animModifier, TRF_ON_THE_WAY, 0, 150);
    return true;
}

// jb_mp_s: 0x101EF270
static bool Traversal_CheckClimbDown(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    if (Traversal_GetDef(trav.type).travClass != TRAV_CLASS_CLIMB)
        return false;
    if (trav.anim != TRAV_ANIM_UP && (trav.anim != TRAV_ANIM_MISC || (trav.flags & TRF_BLOCKED) != 0))
        return false;
    if (Traversal_IsRestricted(trav.entityId, localClientNum, TRAV_NO_CLIMB_DOWN) ||
        (pm->cmd.buttons & BUTTON_JUMP) != 0 || Traversal_GetMoveInput(pm) >= 0)
        return false;
    Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_DOWN, trav.animModifier, TRF_ON_THE_WAY, 0, 300);
    return true;
}

// jb_mp_s: 0x101EF340
static bool Traversal_CheckClimbUp(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    if (Traversal_GetDef(trav.type).travClass != TRAV_CLASS_CLIMB)
        return false;
    if (trav.anim != TRAV_ANIM_DOWN && trav.anim != TRAV_ANIM_MISC)
        return false;
    if (Traversal_IsRestricted(trav.entityId, localClientNum, TRAV_NO_CLIMB_UP) ||
        (pm->cmd.buttons & BUTTON_JUMP) != 0 || Traversal_GetMoveInput(pm) <= 0)
        return false;
    trav.flags &= ~TRF_BLOCKED;
    Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_UP, trav.animModifier, TRF_ON_THE_WAY, 0, 300);
    return true;
}

// jb_mp_s: 0x101F2C10
static bool Traversal_StartClimb(pmove_t *pm, const float *dir, int32_t type)
{
    playerState_t *const ps = pm->ps;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    float delta[3];
    Traversal_GetAnimDelta(pm, type, TRAV_ANIM_GET_ON_BOTTOM, 0, ENTITYNUM_NONE, -1, delta, nullptr);
    const float reach = (float)((type == TRAV_LADDER ? 16.0 : 48.0) + (float)(delta[0] + 1.0));
    trace_t trace;
    if (!Traversal_TraceClimb(pm, dir, reach, &trace))
        return false;

    float normal[3];
    Vec3Copy(trace.normal, normal);
    const float start[3] = { ps->origin[0], ps->origin[1], (float)(ps->origin[2] + 6.0) };
    float end[3];
    Vec3Mad(start, -reach, normal, end);
    PM_trace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_TRAVERSAL);
    if (trace.fraction >= 1.0f || (trace.surfaceFlags & SURF_CLIMB) == 0 || Trav_Type(trace, localClientNum) != type)
        return false;
    const int32_t entityId = (uint16_t)Trace_GetEntityHitId(&trace);
    if (Traversal_IsRestricted(entityId, localClientNum, TRAV_NO_GET_ON_BOTTOM))
        return false;
    const uint8_t surfType = Traversal_SurfaceType(trace);
    Vec3Copy(trace.normal, normal);

    // Comes from another traversal: is on it at once
    const uint32_t links = BG_ClientInfo(ps)->cover.travLinkFlags;
    int32_t anim = TRAV_ANIM_GET_ON_BOTTOM;
    int32_t blendTime = -1;
    if ((links & (TRAV_LINK_CLIMB_BOTTOM | TRAV_LINK_CLIMB_TOP)) != 0)
    {
        anim = (links & TRAV_LINK_CLIMB_TOP) != 0 ? TRAV_ANIM_DOWN : TRAV_ANIM_UP;
        blendTime = 250;
    }

    float hitPos[3];
    float center[3];
    Traversal_LerpTrace(start, end, trace, hitPos);
    Traversal_CenterOnWall(pm, type, normal, hitPos, center);
    Traversal_GetAnimDelta(pm, type, anim, 0, entityId, -1, delta, nullptr);
    Traversal_Rotate(delta, AngleNormalize180((float)(vectoyaw(normal) + 180.0)));
    const float pos[3] = { (float)((float)((double)center[0] + normal[0]) - (double)delta[0]),
        (float)((float)((double)center[1] + normal[1]) - (double)delta[1]), ps->origin[2] };

    // Is there a wall behind the top?
    Traversal_GetAnimDelta(pm, type, TRAV_ANIM_GET_OFF_TOP, 0, entityId, -1, delta, nullptr);
    const float top[3] = { pos[0], pos[1], (float)((double)delta[2] + ps->origin[2]) };
    float topEnd[3];
    Vec3Mad(top, -reach, normal, topEnd);
    trace_t topTrace;
    PM_playerTrace(pm, &topTrace, top, vec3_origin, vec3_origin, topEnd, ps->clientNum, Traversal_GetWallMask(pm));
    if (topTrace.fraction >= 1.0f)
        return false;

    Traversal_Start(pm, type, pos, normal, entityId, surfType);
    Traversal_SetAnim(ps, localClientNum, anim, 0, 0, 0, blendTime);
    Traversal_SetValue(ps, 0, (float)pm->cmd.forwardmove);
    return true;
}

// jb_mp_s: 0x101F31B0
static bool Traversal_CheckClimb(pmove_t *pm, const float *dir)
{
    playerState_t *const ps = pm->ps;
    const TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    trace_t trace;
    if (BG_UsingSniperScope(ps) || trav.anim == TRAV_ANIM_GET_OFF_BOTTOM || (ps->weapFlags & PWF_USING_OFFHAND) != 0 ||
        !Traversal_TraceClimb(pm, dir, 193.0f, &trace))
        return false;
    constexpr uint32_t links = TRAV_LINK_CLIMB_BOTTOM | TRAV_LINK_CLIMB_TOP;
    const bool linked = (BG_ClientInfo(ps)->cover.travLinkFlags & links) != 0 ||
        (Traversal_IsActive(ps) &&
            (trav.type == TRAV_LEDGE || (Traversal_GetLinkFlags(trav.entityId, localClientNum) & links) != 0));
    if (!linked && (pm->cmd.forwardmove <= 0 || Vec3Dot(ps->velocity, dir) < 1.0f))
        return false;
    const int32_t type = Trav_Type(trace, localClientNum);
    return Traversal_GetDef(type).travClass == TRAV_CLASS_CLIMB && Traversal_StartClimb(pm, dir, type);
}

// jb_mp_s: 0x101F3D00
static bool Traversal_CheckGetOnTop(pmove_t *pm, const float *dir)
{
    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    if (BG_UsingSniperScope(ps) || trav.anim == TRAV_ANIM_GET_OFF_TOP || trav.anim == TRAV_ANIM_GET_ON_TOP ||
        (ps->weapFlags & PWF_USING_OFFHAND) != 0)
        return false;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    float flatDir[3] = { dir[0], dir[1], 0.0f };
    Vec3Normalize(flatDir);
    const float start[3] = { ps->origin[0], ps->origin[1], (float)(ps->origin[2] + 6.0) };
    const float back[3] = { start[0], start[1], (float)(start[2] - 30.0) };
    float ahead[3];
    Vec3Mad(start, 48.0, flatDir, ahead);
    const float down[3] = { ahead[0], ahead[1], (float)(ahead[2] - 30.0) };

    // No ground there, nothing in the way, and a ladder below the edge
    trace_t trace;
    PM_trace(pm, &trace, ahead, vec3_origin, vec3_origin, down, ps->clientNum, pm->tracemask);
    if (trace.fraction < 1.0f)
        return false;
    PM_playerTrace(pm, &trace, start, vec3_origin, vec3_origin, ahead, ps->clientNum, pm->tracemask);
    if (trace.fraction < 1.0f)
        return false;
    PM_trace(pm, &trace, down, vec3_origin, vec3_origin, back, ps->clientNum, MASK_TRAVERSAL);
    if (trace.fraction >= 1.0f || (trace.surfaceFlags & SURF_CLIMB) == 0)
        return false;
    const int32_t type = Trav_Type(trace, localClientNum);
    if (Traversal_GetDef(type).input != TRAV_INPUT_CLIMB)
        return false;
    const int32_t entityId = (uint16_t)Trace_GetEntityHitId(&trace);
    float hitPos[3];
    Vec3Mad(down, trace.fraction * -48.0, flatDir, hitPos);
    if (Traversal_IsRestricted(entityId, localClientNum, TRAV_NO_GET_ON_TOP))
        return false;
    if (!Traversal_HasLink(ENTITYNUM_NONE, ps, localClientNum, TRAV_LINK_CLIMB_TOP) &&
        (pm->cmd.buttons & (BUTTON_USE | BUTTON_USE_RELOAD)) == 0)
    {
        trav.flags |= TRF_ON_THE_WAY | TRF_FROM_LEDGE;
        trav.anonymous[0] = 0;
        return false;
    }

    float center[3];
    Traversal_CenterOnWall(pm, type, trace.normal, hitPos, center);
    float delta[3];
    Traversal_GetAnimDelta(pm, type, TRAV_ANIM_GET_ON_TOP, entityId, ENTITYNUM_NONE, -1, delta, nullptr);
    Traversal_Rotate(delta, AngleNormalize180(vectoyaw(trace.normal)));
    const float pos[3] = { (float)((float)((double)center[0] + trace.normal[0]) - (double)delta[0]),
        (float)((float)((double)center[1] + trace.normal[1]) - (double)delta[1]), ps->origin[2] };
    Traversal_Start(pm, type, pos, trace.normal, entityId, Traversal_SurfaceType(trace));
    Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_GET_ON_TOP, 0, TRF_FROM_TOP, 0, -1);
    Traversal_SetValue(ps, 0, (float)pm->cmd.forwardmove);
    return true;
}

// ---- mantling ----

// jb_mp_s: 0x101ED2F0
static bool Traversal_CanMantle(const playerState_t *ps)
{
    return bgv.mantle_as_traversal.enabled && !BG_UsingSniperScope(ps) &&
        (ps->coverState.flags & COVER_IN_COVER) == 0 && ps->fWeaponPosFrac != 1.0f && ps->weaponstate != 7 &&
        (ps->pm_flags & PMF_MOVING_BODY) == 0 && (ps->weapFlags & PWF_USING_OFFHAND) == 0;
}

// Is it free so far behind the wall? Then the player goes over it.
static bool Traversal_IsFreeBehind(pmove_t *pm, const float *pos, const float *dir, float dist, float height)
{
    float point[3];
    Vec3Mad(pos, dist, dir, point);
    const float start[3] = { point[0], point[1], (float)((double)point[2] + height) };
    const float end[3] = { point[0], point[1], (float)(point[2] + 18.0) };
    trace_t trace;
    PM_trace(pm, &trace, start, vec3_origin, vec3_origin, end, pm->ps->clientNum, pm->tracemask);
    return !trace.startsolid && !trace.allsolid && trace.fraction >= 1.0f;
}

// jb_mp_s: 0x101F1C30
static bool Traversal_CheckMantle(pmove_t *pm, const float *wishDir, float dist)
{
    static constexpr float heights[] = { 44.0f, 56.0f }; // jb_mp_s: 0x10556300, from TRAV_MANTLE_44 on
    static constexpr float endMins[3] = { -15.0f, -15.0f, 8.0f };
    static constexpr float endMaxs[3] = { 15.0f, 15.0f, 50.0f };

    playerState_t *const ps = pm->ps;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    if (!Traversal_CanMantle(ps))
        return false;
    // SUQOS: DEVIATION - none in the result: the DLL has a mantle out of cover here too, but Traversal_CanMantle never
    // lets a player in cover come so far.

    float dir[3] = { wishDir[0], wishDir[1], 0.0f };
    Vec3Normalize(dir);
    const float reach = (float)(dist + 1.0);
    const float start[3] = { ps->origin[0], ps->origin[1], (float)(ps->origin[2] + 6.0) };
    float end[3];
    Vec3Mad(start, reach, dir, end);
    trace_t trace;
    PM_trace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_TRAVERSAL);
    if (trace.fraction >= 1.0f || (trace.surfaceFlags & SURF_MANTLE) == 0 ||
        !Traversal_IsMantleType(Trav_Type(trace, localClientNum)))
        return false;
    const float back[3] = { -dir[0], -dir[1], -dir[2] };
    if (std::acos(Vec3Dot(back, trace.normal)) * 57.2957763671875 > bgv.mantle_check_angle.value)
        return false;
    float normal[3];
    Vec3Copy(bgv.mantle_slanted.enabled ? back : trace.normal, normal);
    Vec3Scale(normal, -1.0f, dir);
    const float yaw = vectoyaw(dir);

    Vec3Mad(start, reach, dir, end);
    PM_trace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_TRAVERSAL);
    if (trace.fraction >= 1.0f || (trace.surfaceFlags & SURF_MANTLE) == 0 ||
        !Traversal_IsMantleType(Trav_Type(trace, localClientNum)))
        return false;
    float hitPos[3];
    Traversal_LerpTrace(start, end, trace, hitPos);
    const int32_t entityId = (uint16_t)Trace_GetEntityHitId(&trace);
    const uint8_t surfType = Traversal_SurfaceType(trace);

    float pos[3] = { (float)(hitPos[0] - dir[0] * 32.0), (float)(hitPos[1] - dir[1] * 32.0), ps->origin[2] };
    float linkOrigin[3];
    float linkAngles[3];
    if (Traversal_HasLink(entityId, ps, localClientNum, TRAV_LINK_ORIGIN) &&
        Traversal_GetLinkedPos(entityId, localClientNum, linkOrigin, linkAngles))
    {
        Vec3Copy(linkOrigin, pos);
        Vec3Clear(normal);
        YawVector((float)(linkAngles[YAW] + 180.0), normal);
    }

    // How high is it?
    const float boxMins[3] = { pm->mins[0], pm->mins[1], (float)(pm->mins[2] + 5.0) };
    const float boxMaxs[3] = { pm->maxs[0], pm->maxs[1], 39.0f };
    uint32_t mask = Traversal_GetWallMask(pm) | MASK_TRAVERSAL;
    if (bgv.mantle_through_glass.enabled)
        mask &= ~CONTENTS_GLASS;
    float height = 0.0f;
    int32_t type = TRAV_INVALID;
    float boxStart[3];
    float boxEnd[3];
    for (int32_t i = 0; i < 2 && type == TRAV_INVALID; ++i)
    {
        height = heights[i];
        Vec3Set(boxStart, pos[0], pos[1], (float)((double)height + pos[2]));
        Vec3Set(boxEnd, (float)(dir[0] * 64.0 + pos[0]), (float)(dir[1] * 64.0 + pos[1]), boxStart[2]);
        PM_trace(pm, &trace, boxStart, boxMins, boxMaxs, boxEnd, ps->clientNum, mask);
        if (!trace.startsolid && trace.fraction >= 1.0f)
            type = TRAV_MANTLE_44 + i;
    }
    if (type == TRAV_INVALID)
        return false;
    int32_t glassEntity = ENTITYNUM_NONE;
    if (bgv.mantle_through_glass.enabled)
    {
        PM_trace(pm, &trace, boxStart, boxMins, boxMaxs, boxEnd, ps->clientNum, CONTENTS_GLASS);
        if (trace.fraction < 1.0f)
            glassEntity = (uint16_t)Trace_GetEntityHitId(&trace);
    }

    // The upper edge
    const float edge[2] = { (float)(dir[0] * 0.5 + hitPos[0]), (float)(dir[1] * 0.5 + hitPos[1]) };
    const float edgeHeight = (float)((double)height + pos[2]);
    const float edgeStart[3] = { edge[0], edge[1], (float)(edgeHeight + 5.0 + 1.0) };
    const float edgeEnd[3] = { edge[0], edge[1], (float)(edgeHeight - 5.0 - 1.0) };
    PM_trace(pm, &trace, edgeStart, vec3_origin, vec3_origin, edgeEnd, ps->clientNum, pm->tracemask);
    if (trace.startsolid || trace.fraction >= 1.0f)
    {
        PM_trace(pm, &trace, edgeStart, vec3_origin, vec3_origin, edgeEnd, ps->clientNum, MASK_TRAVERSAL);
        if (trace.startsolid || trace.fraction >= 1.0f)
            return false;
    }
    const float edgeZ = (float)(((double)edgeEnd[2] - edgeStart[2]) * trace.fraction + edgeStart[2]);
    const float startPos[3] = { pos[0], pos[1], (float)((float)((double)edgeZ - pos[2] - height) + (double)pos[2]) };

    // On it, or over it?
    int32_t modifier = 6; // stand_on
    if (!Traversal_HasMantleFlag(entityId, localClientNum, TRAV_MANTLE_ON))
    {
        const float over = (float)((double)height + 5.0 + 1.0);
        if (Traversal_HasMantleFlag(entityId, localClientNum, TRAV_MANTLE_OVER_LONG))
            modifier += 1;
        else if (Traversal_HasMantleFlag(entityId, localClientNum, TRAV_MANTLE_OVER_SHORT))
            modifier += 2;
        else if (Traversal_IsFreeBehind(pm, startPos, dir, 72.5f, over))
            modifier += Traversal_IsFreeBehind(pm, startPos, dir, 48.5f, over) ? 2 : 1;
    }

    // Is there room at the end?
    float delta[3];
    Traversal_GetAnimDelta(pm, type, TRAV_ANIM_MISC, modifier, entityId, -1, delta, nullptr);
    Traversal_Rotate(delta, AngleNormalize180(yaw));
    float endPos[3];
    Vec3Add(startPos, delta, endPos);
    PM_trace(pm, &trace, endPos, endMins, endMaxs, endPos, ps->clientNum, pm->tracemask);
    if (trace.startsolid || trace.allsolid)
        return false;

    if (!Traversal_HasLink(ENTITYNUM_NONE, ps, localClientNum, TRAV_LINK_MANTLE) ||
        Traversal_RequiresButton(entityId, localClientNum))
    {
        if ((pm->cmd.buttons & BUTTON_CROUCH) != 0)
            return false;
        Traversal_SetHint(ps, TRAV_HINT_MANTLE);
        if (ps->commandTime - ps->coverState.modeStartTime < 250 || (pm->oldcmd.buttons & BUTTON_CROUCH) != 0 ||
            (pm->cmd.buttons & BUTTON_JUMP) == 0)
            return false;
    }
    Traversal_Start(pm, type, startPos, normal, entityId, surfType);
    Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_MISC, modifier, 0, 0, -1);
    ps->travState.anonymous[0] = glassEntity;
    return true;
}

// ---- ledges and wall hugging ----

// Keeps the player at the wall. Where it ends he lets go. jb_mp_s: 0x101F0940
static bool Traversal_FollowWall(pmove_t *pm, const pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    float dir[3] = {};
    YawVector(trav.yaw, dir);
    const float start[3] = { trav.vPos[0], trav.vPos[1], (float)(trav.vPos[2] + 6.0) };
    float end[3];
    Vec3Mad(start, -24.0, dir, end);
    trace_t trace;
    PM_trace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_TRAVERSAL);
    if (trace.fraction >= 1.0f || Trav_Type(trace, localClientNum) != trav.type)
    {
        float yaw = (float)(trav.yaw + (trav.animModifier ? 90.0 : -90.0));
        if ((trav.flags & TRF_REVERSED) == 0)
            yaw = (float)(yaw + 180.0);
        ps->delta_angles[YAW] = (float)((double)ps->delta_angles[YAW] +
            AngleNormalize180((float)((double)yaw - ps->viewangles[YAW])));
        ps->viewangles[YAW] = yaw;
        YawVector(yaw, dir);
        Vec3Mad(trav.vPos, 26.0, dir, trav.vPos);
        Traversal_End(pm, true);
        return true;
    }

    const int32_t entityId = Trace_GetEntityHitId(&trace);
    if (entityId != trav.entityId)
    {
        trav.entityId = entityId;
        Trav_StartCustomCam(ps, localClientNum);
    }
    const float maxTurn = (float)(pml->frametime * 45.0);
    const float turn = ClampFloat(AngleSubtract(vectoyaw(trace.normal), trav.yaw), -maxTurn, maxTurn);
    if (std::fabs(turn) > 1.0f)
        trav.yaw = (float)((double)trav.yaw + turn);

    float hitPos[3];
    Traversal_LerpTrace(start, end, trace, hitPos);
    const float away[3] = { start[0] - hitPos[0], start[1] - hitPos[1], start[2] - trav.vPos[2] };
    const float dist = Vec3Length(away);
    const float maxMove = (float)(pml->frametime * 36.0);
    const float move = ClampFloat((float)(16.0 - dist), -maxMove, maxMove);
    if (std::fabs(move) > 0.75f)
    {
        YawVector(trav.yaw, dir);
        const float newDist = (float)((double)move + dist);
        trav.vPos[0] = (float)((double)dir[0] * newDist + hitPos[0]);
        trav.vPos[1] = (float)((double)dir[1] * newDist + hitPos[1]);
    }
    return false;
}

// jb_mp_s: 0x101F12E0
static bool Traversal_CheckWall(pmove_t *pm, const pml_t *pml)
{
    static constexpr float nearMins[3] = { -24.0f, -24.0f, 0.0f };
    static constexpr float nearMaxs[3] = { 24.0f, 24.0f, 48.0f };
    static constexpr float groundMaxs[3] = { 15.0f, 15.0f, 30.0f };
    static constexpr float directions[] = { 0.0f, 90.0f, 270.0f, 180.0f };

    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    const bool wasActive = Traversal_IsActive(ps);
    const float middle[3] = { ps->origin[0], ps->origin[1], (float)(ps->origin[2] + 6.0) };
    trace_t trace;
    PM_trace(pm, &trace, middle, nearMins, nearMaxs, middle, ps->clientNum, MASK_TRAVERSAL);
    if (!trace.startsolid)
        return false;

    // On the ground?
    const float below[3] = { middle[0], middle[1], (float)(ps->origin[2] - 6.0) };
    PM_trace(pm, &trace, middle, playerMins, groundMaxs, below, ps->clientNum, pm->tracemask);
    if (trace.fraction >= 1.0f)
        return false;
    float height = ps->origin[2];
    if (!trace.startsolid)
        height = (float)(((double)below[2] - middle[2]) * trace.fraction + middle[2]);

    int32_t type = TRAV_INVALID;
    float end[3];
    for (const float angle : directions)
    {
        float dir[3] = { pml->forward[0], pml->forward[1], 0.0f };
        Vec3Normalize(dir);
        Traversal_Rotate(dir, angle);
        Vec3Mad(middle, 25.0, dir, end);
        PM_trace(pm, &trace, middle, vec3_origin, vec3_origin, end, ps->clientNum, MASK_TRAVERSAL);
        if (trace.fraction >= 1.0f ||
            Traversal_GetDef(Trav_Type(trace, localClientNum)).travClass != TRAV_CLASS_WALL ||
            (wasActive && trav.type == TRAV_LEDGE && trav.entityId == trace.hitId))
            continue;
        float normal[3];
        Vec3Copy(trace.normal, normal);
        Vec3Mad(middle, -25.0, normal, end);
        PM_trace(pm, &trace, middle, vec3_origin, vec3_origin, end, ps->clientNum, MASK_TRAVERSAL);
        if (trace.fraction >= 1.0f)
            continue;
        type = Trav_Type(trace, localClientNum);
        if (Traversal_GetDef(type).travClass == TRAV_CLASS_WALL)
            break;
        type = TRAV_INVALID;
    }
    if (type == TRAV_INVALID)
        return false;

    const int32_t entityId = (uint16_t)Trace_GetEntityHitId(&trace);
    float hitPos[3];
    Traversal_LerpTrace(middle, end, trace, hitPos);
    hitPos[2] = height;

    // To the right or the left, as he was going
    int32_t modifier = wasActive && trav.type == type ? trav.animModifier : 0;
    float dir[2];
    YawVector(vectoyaw(Vec3Length(ps->velocity) > 0.0f ? ps->velocity : ps->oldVelocity), dir);
    const float side = (float)((double)dir[1] * trace.normal[0] - (double)dir[0] * trace.normal[1]);
    if (side != 0.0f)
        modifier = side > 0.0f;

    if (wasActive && trav.type == TRAV_LEDGE)
    {
        Vec3Mad(hitPos, 25.0, trace.normal, trav.vPos);
        Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_GET_ON_BOTTOM, trav.animModifier, 0, 0, -1);
        return true;
    }
    const float pos[3] = { (float)(trace.normal[0] * 16.0 + hitPos[0]), (float)(trace.normal[1] * 16.0 + hitPos[1]),
        height };
    Traversal_Start(pm, type, pos, trace.normal, entityId, Traversal_SurfaceType(trace));
    Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_IDLE, modifier, TRF_ON_THE_WAY | TRF_FROM_LEDGE, 2, 300);
    return true;
}

// What is at the end of the ledge? jb_mp_s: 0x101F43D0
static bool Traversal_CheckLedgeEnd(pmove_t *pm, const pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    float side[3];
    Vec3Scale(pml->right, trav.animModifier == 1 ? -1.0f : 1.0f, side);
    float toWall[3] = {};
    YawVector((float)(trav.yaw + 180.0), toWall);

    constexpr float reach = 49.0f;
    float start[3] = { trav.vPos[0], trav.vPos[1], (float)(trav.vPos[2] + 6.0) };
    float end[3];
    Vec3Mad(start, reach, side, end);
    trace_t trace;
    PM_trace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_TRAVERSAL);
    if (trace.fraction < 1.0f)
    {
        const int32_t type = Trav_Type(trace, localClientNum);
        if (Traversal_GetDef(type).travClass == TRAV_CLASS_CLIMB && Traversal_CheckClimb(pm, side))
            return true;
        if (Traversal_IsMantleType(type) && (float)((double)trace.fraction * reach) <= 32.0f)
        {
            const bool mayExit = pm->cmd.serverTime - trav.timeStart > (int32_t)(bgv.trav_no_exit_time.value * 1000.0);
            if (!mayExit)
            {
                Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_IDLE, trav.animModifier, 0, 2, -1);
                return false;
            }
            if (Traversal_CheckMantle(pm, side, 32.0f))
                return true;
            if (trav.anim != TRAV_ANIM_UP)
                return false;
            Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_IDLE, trav.animModifier, TRF_BLOCKED, 2, -1);
            return true;
        }
        if (type == TRAV_LEDGE)
            return Traversal_CheckWall(pm, pml);
    }

    Vec3Mad(start, bgv.ledge_peek_dist.value, side, end);
    PM_trace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, pm->tracemask);
    if (trace.fraction < 1.0f)
    {
        Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_IDLE, trav.animModifier, 0, 2, -1);
        return true;
    }
    float wall[3];
    Vec3Mad(end, 24.0, toWall, wall);
    PM_trace(pm, &trace, end, vec3_origin, vec3_origin, wall, ps->clientNum, MASK_TRAVERSAL);
    if (trace.fraction < 1.0f && Trav_Type(trace, localClientNum) == TRAV_LEDGE)
        return false;

    // Does it go on behind a window?
    float delta[3];
    Traversal_GetAnimDelta(pm, trav.type, TRAV_ANIM_MISC, trav.animModifier, trav.entityId, -1, delta, nullptr);
    Traversal_Rotate(delta, (float)((double)trav.yaw + ((trav.flags & TRF_REVERSED) == 0 ? 180.0 : 0.0)));
    Vec3Add(start, delta, end);
    Vec3Mad(end, 24.0, toWall, wall);
    PM_trace(pm, &trace, end, vec3_origin, vec3_origin, wall, ps->clientNum, MASK_TRAVERSAL);
    if (trace.fraction < 1.0f && Trav_Type(trace, localClientNum) == TRAV_LEDGE)
    {
        Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_IDLE, trav.animModifier, 0, 2,
            bgv.ledge_pre_peek_delay.integer);
        trav.anonymous[0] = pm->cmd.serverTime;
        return true;
    }
    return Traversal_CheckGetOnTop(pm, side);
}

// jb_mp_s: 0x101F4C10
static bool Traversal_CheckWallMove(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    if (Traversal_GetDef(trav.type).travClass != TRAV_CLASS_WALL)
        return false;
    const bool stands = pm->cmd.rightmove == 0;
    const int32_t side = pm->cmd.rightmove >= 0;
    PM_GroundTrace(pm, pml);

    const auto turnAround = [&] {
        Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_UP, side, 0, 0, -1);
        trav.anonymous[0] = 0;
        return true;
    };
    switch (trav.anim)
    {
    case TRAV_ANIM_IDLE:
        if (Traversal_FollowWall(pm, pml))
            return true;
        if (trav.animTimer <= 100.0f && (trav.flags & TRF_BLOCKED) == 0)
            return false;
        if (trav.anonymous[0])
        {
            // At a window: looks into it after a while
            if (pm->cmd.serverTime - trav.anonymous[0] <= bgv.ledge_pre_peek_delay.integer || stands)
                return false;
            if (side != trav.animModifier)
                return turnAround();
            Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_GET_ON_TOP, trav.animModifier, 0, 0, 0);
            return true;
        }
        if (!stands)
            Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_UP, side, 0, 0, side == trav.animModifier ? 0 : 150);
        Traversal_CheckLedgeEnd(pm, pml);
        return trav.anim != TRAV_ANIM_IDLE;
    case TRAV_ANIM_UP:
        return Traversal_FollowWall(pm, pml) || Traversal_CheckLedgeEnd(pm, pml);
    case TRAV_ANIM_GET_ON_TOP: // begins to look into the window
        if (!stands)
            return side != trav.animModifier && turnAround();
        Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_IDLE, trav.animModifier, 0, 2, -1);
        return true;
    case TRAV_ANIM_GET_OFF_TOP: // looks into the window
        if (stands)
        {
            Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_IDLE, trav.animModifier, 0, 2, 350);
            return true;
        }
        if (side != trav.animModifier)
            return turnAround();
        if ((pm->cmd.buttons & BUTTON_JUMP) == 0)
        {
            Traversal_SetHint(ps, TRAV_HINT_LEDGE_DASH);
            return false;
        }
        trav.anonymous[0] = 0;
        Traversal_SetAnim(ps, localClientNum, TRAV_ANIM_MISC, trav.animModifier, 0, 0, -1);
        return true;
    case TRAV_ANIM_GET_OFF_BOTTOM: // falls
    {
        const XAnimParts *const parts = Traversal_GetAnim(ps, localClientNum, trav.type, TRAV_ANIM_GET_OFF_BOTTOM,
            trav.animModifier, trav.entityId);
        if (parts)
            BG_ClientInfo(ps)->cover.travAnimFrac =
                ClampFloat((float)((double)trav.animTimer / Traversal_GetAnimLength(parts) * 3.0), 0.0f, 1.0f);
        return false;
    }
    default:
        return false;
    }
}

// ---- transitions: an animation from one traversal to the next ----

// jb_mp_s: 0x101F3330
static bool Traversal_CheckTransition(pmove_t *pm, const pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    const TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    const bool wasActive = Traversal_IsActive(ps);
    const bool linked = Traversal_HasLink(trav.entityId, ps, localClientNum, TRAV_LINK_TRANSITION);
    if (!pml->walking && (!wasActive || !linked))
        return false;

    const float start[3] = { ps->origin[0], ps->origin[1], (float)(ps->origin[2] + 6.0) };
    const float end[3] = { ps->origin[0], ps->origin[1], (float)(ps->origin[2] - 6.0) };
    trace_t trace;
    PM_trace(pm, &trace, start, vec3_origin, vec3_origin, end, ps->clientNum, MASK_TRAVERSAL);
    if (trace.startsolid || trace.allsolid || trace.fraction >= 1.0f)
        return false;
    const int32_t entityId = (uint16_t)Trace_GetEntityHitId(&trace);
    const uint8_t surfType = Traversal_SurfaceType(trace);
    if (Trav_Type(trace, localClientNum) != TRAV_TRANSITION ||
        (trav.type == TRAV_TRANSITION && trav.entityId == entityId))
        return false;

    float pos[3];
    float angles[3];
    float dir[2];
    if (Traversal_GetLinkedPos(entityId, localClientNum, pos, angles))
    {
        // The animation ends at the linked entity
        float delta[3];
        float deltaYaw;
        Traversal_GetAnimDelta(pm, TRAV_TRANSITION, TRAV_ANIM_GET_ON_TOP, 0, entityId, -1, delta, &deltaYaw);
        const float yaw = (float)((double)angles[YAW] - deltaYaw);
        Traversal_Rotate(delta, yaw);
        Vec3Sub(pos, delta, pos);
        YawVector(yaw, dir);
    }
    else
    {
        float hitPos[3];
        Traversal_LerpTrace(start, end, trace, hitPos);
        Traversal_CenterOnBrush(pm, TRAV_TRANSITION, hitPos, pos);
        pos[2] = ps->origin[2];
        YawVector(ps->viewangles[YAW], dir);
    }
    const float normal[3] = { -dir[0], -dir[1], 0.0f };
    if (Traversal_IsActive(ps))
        Traversal_End(pm, true);
    // The DLL compares the hash as a signed number
    const bool hasAnim = (int32_t)Traversal_GetContext(entityId, localClientNum) > 0;
    Traversal_Start(pm, TRAV_TRANSITION, pos, normal, entityId, surfType);
    Traversal_SetAnim(ps, localClientNum, hasAnim ? TRAV_ANIM_GET_ON_TOP : TRAV_ANIM_NONE, 0, 0, 0,
        wasActive && linked ? 250 : 150);
    return true;
}

// ---- beams ----

// jb_mp_s: 0x101F3830
static bool Traversal_CheckBeam(pmove_t *pm, const pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    if (!pml->walking)
        return false;
    const float start[3] = { ps->origin[0], ps->origin[1], (float)(ps->origin[2] + 6.0) };
    const float end[3] = { ps->origin[0], ps->origin[1], (float)(ps->origin[2] - 6.0) };
    trace_t trace;
    PM_trace(pm, &trace, start, playerMins, playerMaxs, end, ps->clientNum, MASK_TRAVERSAL);
    if (trace.startsolid || trace.allsolid || trace.fraction >= 1.0f)
        return false;
    const int32_t entityId = (uint16_t)Trace_GetEntityHitId(&trace);
    float pos[3];
    float angles[3];
    if (Trav_Type(trace, localClientNum) != TRAV_BEAM ||
        !Traversal_GetLinkedPos(entityId, localClientNum, pos, angles))
        return false;

    bool backwards = false;
    if (std::fabs(AngleNormalize180((float)((double)ps->viewangles[YAW] - angles[YAW]))) > 90.0f)
    {
        angles[YAW] = (float)(angles[YAW] + 180.0);
        backwards = true;
    }
    float normal[3] = {};
    YawVector(AngleNormalize180((float)(angles[YAW] + 180.0)), normal);
    const float right[2] = { normal[1], -normal[0] };
    const float fromBeam[2] = { ps->origin[0] - pos[0], ps->origin[1] - pos[1] };
    if (Vec2Dot(fromBeam, fromBeam) > 0.0f)
    {
        // The nearest place on the line of the beam
        const float dist = (float)((double)normal[1] * fromBeam[0] - (double)fromBeam[1] * normal[0]);
        pos[0] = (float)((double)right[0] * -dist + ps->origin[0]);
        pos[1] = (float)((double)right[1] * -dist + ps->origin[1]);
        pos[2] = ps->origin[2];
    }

    int32_t anim = TRAV_ANIM_IDLE;
    uint32_t flags = 0;
    if (backwards && Traversal_IsRestricted(entityId, localClientNum, TRAV_NO_CLIMB_DOWN))
    {
        // Only one way is allowed: turns around at once
        anim = TRAV_ANIM_DOWN;
        flags = TRF_BEAM_REVERSED;
        float delta[3];
        float deltaYaw;
        Traversal_GetAnimDelta(pm, TRAV_BEAM, TRAV_ANIM_DOWN, 4, entityId, -1, delta, &deltaYaw);
        Traversal_Rotate(delta, (float)(angles[YAW] + 180.0 - deltaYaw));
        Vec3Sub(pos, delta, pos);
    }
    Traversal_Start(pm, TRAV_BEAM, pos, normal, entityId, Traversal_SurfaceType(trace));
    Traversal_SetAnim(ps, localClientNum, anim, 4, flags, 0, -1);
    ps->travState.anonymous[2] = 0;
    cover_motionBlur = true;
    return true;
}

// 1 and 7: he falls, 4: safe. jb_mp_s: 0x101EC5C0
static int32_t Traversal_GetWobbleLevel(float wobble)
{
    const float *const levels = bgv.bal_wobble_levels.vector;
    if (-levels[2] > wobble)
        return 1;
    if (-levels[1] > wobble)
        return 2;
    if (-levels[0] > wobble)
        return 3;
    if (wobble > levels[2])
        return 7;
    if (wobble > levels[1])
        return 6;
    return wobble > levels[0] ? 5 : 4;
}

static float Traversal_NextRandom(int32_t *seed) // 0 to 1
{
    *seed = (int32_t)(1103515245u * (uint32_t)*seed + 12345u);
    return (float)(((*seed / 0x10000) & 0x7FFF) * 0.000030517578125);
}

static float Traversal_NextInRange(int32_t *seed, const float *range)
{
    const float random = Traversal_NextRandom(seed);
    return (float)((double)(float)((double)range[1] - range[0]) * random + range[0]);
}

// The push to the side at this time. The client and the server get the same row of random numbers from the start of
// the traversal. jb_mp_s: 0x101EDB50
static float Traversal_GetBalanceForce(const pmove_t *pm)
{
    const TraversalState &trav = pm->ps->travState;
    const float fixedForce = Traversal_GetValue(pm->ps, 1);
    if (fixedForce != 0.0f)
        return fixedForce;
    int32_t seed = trav.timeStart;
    int32_t now = pm->cmd.serverTime;
    for (int32_t elapsed = now - trav.timeStart; elapsed / 1000 > 60; elapsed -= 60000)
    {
        now -= 60000;
        ++seed;
    }
    int32_t start = trav.timeStart;
    int32_t end = trav.timeStart;
    while (start < now && end < now)
    {
        start = end - (int32_t)(Traversal_NextInRange(&seed, bgv.bal_force_freq_range.vector) * -1000.0);
        end = start - (int32_t)(Traversal_NextInRange(&seed, bgv.bal_force_duration_range.vector) * -1000.0);
    }
    if (start > now)
        return 0.0f;
    float force = Traversal_NextInRange(&seed, bgv.bal_force_magnitude_range.vector);
    if (Traversal_NextRandom(&seed) >= 0.5f)
        force = -force;
    if (bgv.bal_force_constant.enabled)
        return force;
    const float angle = (float)((double)(now - start) / (end - start) * 3.141592741012573);
    return (float)((double)std::sin(angle) * force);
}

// Forward along the beam, and to the left. jb_mp_s: 0x101EDE10
static void Traversal_GetBalanceStick(const pmove_t *pm, float *stick)
{
    // A second stick; nothing that sets it was found
    const int32_t lean = (int8_t)(pm->cmd.unknown_20 >> 8);
    stick[0] = (float)((double)pm->cmd.forwardmove / 127.0);
    stick[1] = (float)(-pm->cmd.rightmove / 127.0);
    if (std::abs(lean) > std::abs((int32_t)pm->cmd.rightmove))
        stick[1] = (float)((double)lean / 127.0);
}

// The stick relative to the camera, not to the player. jb_mp_s: 0x101F5050
static void Traversal_GetBalanceStickForCamera(const pmove_t *pm, float *stick)
{
    const playerState_t *const ps = pm->ps;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    const BGCameraHooks &hooks = BG_CameraHooks(localClientNum);
    float beamOrigin[3];
    float beamAngles[3];
    if (!hooks.calculateView ||
        !Traversal_GetLinkedPos(ps->travState.entityId, localClientNum, beamOrigin, beamAngles))
        return;
    float viewOrigin[3];
    float viewAngles[3];
    hooks.calculateView(ps, localClientNum, viewOrigin, viewAngles);
    float cameraForward[3];
    float cameraRight[3];
    AngleVectors(viewAngles, cameraForward, cameraRight, nullptr);
    float beamForward[3];
    float beamRight[3];
    AngleVectors(beamAngles, beamForward, beamRight, nullptr);

    // The first two values of a row of the axis of the beam times the inverse axis of the camera. An axis has the left
    // side in its second row.
    const double sign = (ps->travState.flags & TRF_BEAM_REVERSED) != 0 ? -1.0 : 1.0;
    const float along[2] = { (float)(sign * Vec3Dot(beamForward, cameraForward)),
        (float)(sign * -Vec3Dot(beamForward, cameraRight)) };
    float across[2];
    if (bgv.bal_cam_relative.integer == 1)
    {
        across[0] = (float)(sign * -Vec3Dot(beamRight, cameraForward));
        across[1] = (float)(sign * Vec3Dot(beamRight, cameraRight));
    }
    else
    {
        const float yaw = AngleNormalize360(
            (float)((float)(FloatAtan2(along[0], -along[1]) * 180.0 / 3.141592741012573) + 90.0));
        const float radians = (float)(yaw * 3.141592741012573 / 180.0);
        across[0] = std::sin(radians);
        across[1] = -std::cos(radians);
    }
    const float forward = stick[0];
    const float side = stick[1];
    stick[0] = (float)((double)forward * along[0] + (double)side * along[1]);
    stick[1] = (float)((double)forward * across[0] + (double)side * across[1]);
}

// jb_mp_s: 0x101F5600
static bool Traversal_CheckBalance(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    const int32_t localClientNum = bgs->getLocalClientNum(pm);
    if (Traversal_GetDef(trav.type).travClass != TRAV_CLASS_BALANCE || trav.anim == TRAV_ANIM_DOWN)
        return false;
    if (trav.anim == TRAV_ANIM_GET_OFF_BOTTOM)
    {
        trav.flags ^= TRF_REVERSED;
        trav.anonymous[2] = pm->cmd.serverTime;
    }
    if (trav.animModifier == 1 || trav.animModifier == 7 || (trav.flags & TRF_END_AFTER_ANIM) != 0)
    {
        // Falls
        const XAnimParts *const parts =
            Traversal_GetAnim(ps, localClientNum, trav.type, trav.anim, trav.animModifier, trav.entityId);
        if (parts)
            BG_ClientInfo(ps)->cover.travAnimFrac =
                ClampFloat((float)((double)trav.animTimer / Traversal_GetAnimLength(parts) * 3.0), 0.0f, 1.0f);
        return false;
    }

    PM_GroundTrace(pm, pml);
    float wobble = Traversal_GetValue(ps, 0);
    const int32_t oldLevel = Traversal_GetWobbleLevel(wobble);
    const float rate = (float)(pml->msec / 1000.0 * bgv.bal_wobble_sensitivity.value);
    float stick[2];
    Traversal_GetBalanceStick(pm, stick);
    if (bgv.bal_cam_relative.integer > 0)
        Traversal_GetBalanceStickForCamera(pm, stick);
    const float push = (float)((double)(float)((double)Traversal_GetBalanceForce(pm) - stick[1]) * rate);
    wobble = (float)((double)wobble *
        (oldLevel >= 3 && oldLevel <= 5 ? bgv.bal_wobble_decel.value : bgv.bal_wobble_accel.value));
    wobble = (float)((double)wobble + push);
    Traversal_SetValue(ps, 0, wobble);

    const int32_t level = Traversal_GetWobbleLevel(wobble);
    const float moveLevel = bgv.bal_move_level.value;
    int32_t anim;
    if (stick[0] > moveLevel)
        anim = TRAV_ANIM_UP;
    else if (stick[0] < -moveLevel && level >= 3 && level <= 5 &&
        !Traversal_IsRestricted(trav.entityId, localClientNum, TRAV_NO_CLIMB_DOWN) &&
        (float)(pm->cmd.serverTime - trav.anonymous[2]) > 315.0f)
        anim = TRAV_ANIM_DOWN;
    else if ((trav.anim == TRAV_ANIM_MISC ||
                 (float)((double)bgv.bal_wobble_idle_chance.value * pml->msec / 1000.0) >
                     (float)(std::rand() * 0.000030517578125)) &&
        level == 4)
        anim = TRAV_ANIM_MISC;
    else
        anim = TRAV_ANIM_IDLE;

    int32_t blendTime = -1;
    int32_t animXfer = 0;
    uint32_t flags = 0;
    if (level == 1 || level == 7)
    {
        blendTime = 350;
        flags = TRF_END_AFTER_ANIM;
        Traversal_Notify(ps, trav.type, "fall");
        Trav_SwitchToDeathCustomCam(ps, localClientNum);
    }
    else if (anim == trav.anim && (anim == TRAV_ANIM_IDLE || anim == TRAV_ANIM_UP))
    {
        animXfer = 1;
        blendTime = 50 * (std::abs(level - trav.animModifier) + 5);
    }
    const int32_t camera = BG_ClientInfo(ps)->cover.travCameraId;
    if (bgs->isServer && anim != trav.anim && camera && bg_serverCameraHooks.freeze)
    {
        // The camera waits while he turns around
        if (anim == TRAV_ANIM_DOWN)
            bg_serverCameraHooks.freeze(camera, ps->clientNum, true);
        else if (trav.anim == TRAV_ANIM_GET_OFF_BOTTOM)
            bg_serverCameraHooks.freeze(camera, ps->clientNum, false);
    }
    // jb_mp_s: 0x101EEB80
    if (anim != trav.anim || level != trav.animModifier)
        Traversal_SetAnim(ps, localClientNum, anim, level, flags, animXfer, blendTime);

    const float start[3] = { trav.vPos[0], trav.vPos[1], (float)(trav.vPos[2] + 12.0) };
    const float end[3] = { trav.vPos[0], trav.vPos[1], (float)(trav.vPos[2] - 12.0) };
    trace_t trace;
    PM_trace(pm, &trace, start, playerMins, playerMaxs, end, ps->clientNum, MASK_TRAVERSAL);
    if (trace.fraction < 1.0f && Trav_Type(trace, localClientNum) == TRAV_BEAM)
    {
        Traversal_LerpTrace(start, end, trace, trav.vPos);
        return false;
    }
    Traversal_End(pm, true);
    return true;
}

// ---- for the rest of the movement ----

// jb_mp_s: 0x101F5E20
void Traversal_Check(pmove_t *pm, pml_t *pml)
{
    if (!bgv.trav_enable.enabled)
        return;
    playerState_t *const ps = pm->ps;
    TraversalState &trav = ps->travState;
    coverBGInfo_t &info = BG_ClientInfo(ps)->cover;
    info.travHint = 0;
    if ((ps->coverState.flags & COVER_IN_COVER) != 0)
        return;
    if (pml->walking)
        ps->pm_flags &= ~PMF_TRAVERSE_ENDED;
    if (ps->pm_type == PM_UNKNOWN_10)
    {
        if (Traversal_IsActive(ps))
            Traversal_Abort(pm);
        return;
    }
    if (ps->pm_type >= PM_DEAD || (ps->eFlags & EF_PRONE) != 0 || (ps->pm_flags & PMF_TRAVERSE_ENDED) != 0)
        return;
    if ((trav.flags & TRF_ENDED) != 0)
    {
        trav.flags &= ~TRF_ENDED;
        trav.type = TRAV_INVALID;
    }
    if (Traversal_IsActive(ps) && !trav.anim)
        Traversal_End(pm, true);
    if (Traversal_IsActive(ps))
    {
        if (Traversal_CheckClimbUp(pm) || Traversal_CheckClimbDown(pm) || Traversal_CheckStopClimb(pm) ||
            Traversal_CheckGetOffTop(pm) || Traversal_CheckGetOffBottom(pm) || Traversal_CheckWallMove(pm, pml) ||
            Traversal_CheckBalance(pm, pml))
            return;
    }
    if (!Traversal_IsActive(ps))
    {
        if (Traversal_CheckGetOnTop(pm, pml->forward) || Traversal_CheckClimb(pm, pml->forward) ||
            Traversal_CheckMantle(pm, pml->forward, 48.0f) || Traversal_CheckWall(pm, pml) ||
            Traversal_CheckBeam(pm, pml))
            return;
    }
    if (!Traversal_CheckTransition(pm, pml))
        info.travLinkFlags = 0;
}

// jb_mp_s: 0x101ECCF0
bool Traversal_CanJumpOff(const playerState_t *ps, int32_t localClientNum)
{
    if (!Traversal_IsActive(ps))
        return true;
    const TraversalState &trav = ps->travState;
    switch (Traversal_GetDef(trav.type).travClass)
    {
    case TRAV_CLASS_BALANCE:
    case TRAV_CLASS_WALL:
    case TRAV_CLASS_TRANSITION:
        return false;
    case TRAV_CLASS_CLIMB:
        if (trav.anim >= TRAV_ANIM_GET_ON_TOP && trav.anim <= TRAV_ANIM_GET_OFF_BOTTOM)
            return false;
        break;
    default:
        break;
    }
    return !Traversal_IsMantleType(trav.type) && (trav.flags & TRF_NO_JUMP) == 0 &&
        !Traversal_IsRestricted(trav.entityId, localClientNum, TRAV_NO_JUMP_OFF);
}

// The sound of a step, from the wall that he climbs. jb_mp_s: 0x101ED100
void Traversal_FootstepEvent(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const float mins[3] = { (float)(pm->mins[0] + 6.0), (float)(pm->mins[1] + 6.0), 6.0f };
    const float maxs[3] = { (float)(pm->maxs[0] - 6.0), (float)(pm->maxs[1] - 6.0),
        pm->maxs[2] < 6.0f ? 6.0f : pm->maxs[2] };
    float dir[3] = {};
    YawVector(ps->travState.yaw, dir);
    float end[3];
    Vec3Mad(ps->origin, -48.0, dir, end);
    trace_t trace;
    PM_playerTrace(pm, &trace, ps->origin, mins, maxs, end, ps->clientNum, pm->tracemask & 0xFDFEFFFF);
    int32_t surfType = Traversal_SurfaceType(trace);
    if (trace.fraction == 1.0f || !surfType)
        surfType = 21; // metal
    BG_AddEvent(ps, EV_FOOTSTEP_RUN, surfType);
}

// jb_mp_s: 0x101EC240
bool Traversal_IsWeaponInactive(const playerState_t *ps)
{
    return bgv.trav_enable.enabled && Traversal_IsActive(ps);
}

// A hit throws him off a beam, a ledge or a wall. jb_mp_s: 0x101F6010
void Traversal_Hit(playerState_t *ps, int32_t localClientNum) // my name
{
    if (!Traversal_IsActive(ps))
        return;
    const TraversalState &trav = ps->travState;
    int32_t anim;
    int32_t modifier;
    switch (Traversal_GetDef(trav.type).travClass)
    {
    case TRAV_CLASS_BALANCE:
        if (trav.animModifier == 7 || trav.animModifier == 1)
            return;
        anim = trav.anim == TRAV_ANIM_MISC ? (int32_t)TRAV_ANIM_IDLE : trav.anim;
        modifier = 1;
        break;
    case TRAV_CLASS_WALL:
        if (trav.anim == TRAV_ANIM_GET_OFF_BOTTOM)
            return;
        anim = TRAV_ANIM_GET_OFF_BOTTOM;
        modifier = trav.animModifier;
        break;
    default:
        return;
    }
    Traversal_SetAnim(ps, localClientNum, anim, modifier, TRF_END_AFTER_ANIM, 0, -1);
    Traversal_Notify(ps, trav.type, "fall");
    Trav_SwitchToDeathCustomCam(ps, localClientNum);
}

} // namespace qos
