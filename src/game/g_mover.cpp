// Things that move along a trajectory and push what is in their way. The original is game/g_mover.cpp.

#include "g_local.h"

#include "xanim/xanim_math.h"
#include "xanim/xmodel.h"

#include <cmath>

namespace qos
{

using namespace anim_math;

constexpr uint32_t MASK_MOVER_DEFAULT = 0x811; // what an entity without a clip mask is tested against
constexpr uint32_t MASK_PUSHED = 0x6000180;    // the contents a mover looks for

// jb_mp_s: 0x11A40780
struct pushed_t
{
    gentity_t *ent;
    float origin[3];
    float angles[3];
    float surfaceNormal[3]; // of a missile
    float deltayaw;
};
static pushed_t s_pushed[MAX_GENTITIES];
static int32_t s_pushedCount;

// The entity that is stuck in something at this place gets that thing back, else null.
// jb_mp_s: 0x1016CA30
static gentity_t *G_TestEntityPosition(gentity_t *ent, const float *origin)
{
    uint32_t mask = MASK_MOVER_DEFAULT;
    if (ent->clipmask)
    {
        if (ent->r.contents & CONTENTS_CORPSE)
            return nullptr;
        mask = (uint32_t)ent->clipmask;
    }
    const int32_t pass = ent->s.eType == ET_MISSILE ? ent->r.ownerNum : ent->s.number;
    trace_t trace;
    G_TraceCapsule(&trace, origin, ent->r.mins, ent->r.maxs, origin, pass, mask);
    if (!trace.startsolid && !trace.allsolid)
        return nullptr;
    return &g_entities[Trace_GetEntityHitId(&trace)];
}

static void G_PlacePushedEntity(gentity_t *check, const gentity_t *pusher, const float *origin, float yaw)
{
    if (check->s.groundEntityNum != pusher->s.number)
        check->s.groundEntityNum = ENTITYNUM_NONE;
    Vec3Copy(origin, check->r.currentOrigin);
    Vec3Copy(origin, check->s.lerp.pos.trBase);
    if (check->client)
    {
        check->client->ps.delta_angles[1] += yaw;
        Vec3Copy(origin, check->client->ps.origin);
    }
}

// Moves the entity along with the pusher, or a little to the side. false: it is stuck.
// jb_mp_s: 0x1016CAD0
static bool G_TryPushingEntity(gentity_t *check, gentity_t *pusher, const float *move, const float *amove)
{
    float target[3];
    Vec3Add(check->r.currentOrigin, move, target);

    // Turned around the middle of the pusher.
    float axis[3][3];
    float delta[3];
    float turned[3];
    AnglesToAxis(amove, axis);
    Vec3Sub(target, pusher->r.currentOrigin, delta);
    MatrixTransformVector(delta, axis, turned);
    for (int32_t i = 0; i < 3; ++i)
        target[i] += turned[i] - delta[i];

    const auto turnMissile = [&]() {
        if (check->s.eType != ET_MISSILE)
            return;
        float normal[3];
        MatrixTransformVector(check->missile.surfaceNormal, axis, normal);
        Vec3Copy(normal, check->missile.surfaceNormal);
    };

    if (!G_TestEntityPosition(check, target))
    {
        G_PlacePushedEntity(check, pusher, target, amove[1]);
        turnMissile();
        ++s_pushedCount;
        return true;
    }

    // In growing steps of 4 units, up to half of its size.
    const float limit = check->r.maxs[0] * 0.5f;
    for (float z = 0.0f; z < limit; z += 4.0f)
    {
        for (float fz = -z; fz <= z; fz += z * 2.0f)
        {
            for (float x = 4.0f; x < limit; x += 4.0f)
            {
                for (float fx = -x; fx <= x; fx += x * 2.0f)
                {
                    for (float y = 4.0f; y < limit; y += 4.0f)
                    {
                        for (float fy = -y; fy <= y; fy += y * 2.0f)
                        {
                            const float moved[3] = { target[0] + fx, target[1] + fy, target[2] + fz };
                            if (G_TestEntityPosition(check, moved))
                                continue;
                            G_PlacePushedEntity(check, pusher, moved, amove[1]);
                            turnMissile();
                            ++s_pushedCount;
                            return true;
                        }
                    }
                }
            }
            if (z == 0.0f)
                break;
        }
    }

    // The place where it is now can still be free.
    if (G_TestEntityPosition(check, check->r.currentOrigin))
        return false;
    check->s.groundEntityNum = ENTITYNUM_NONE;
    return true;
}

static float G_LargestCorner(const float *mins, const float *maxs)
{
    float lengthSq = 0.0f;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float corner = std::fmax(std::fabs(mins[i]), std::fabs(maxs[i]));
        lengthSq += corner * corner;
    }
    return std::sqrt(lengthSq);
}

// Moves the pusher and all that stands on it or in its way. false: *obstacle stops it; what was pushed must go back.
// jb_mp_s: 0x1016D530
static bool G_MoverPush(gentity_t *pusher, const float *move, const float *amove, gentity_t **obstacle)
{
    *obstacle = nullptr;
    float boundsMins[3];
    float boundsMaxs[3];
    Vec3Copy(pusher->r.mins, boundsMins);
    Vec3Copy(pusher->r.maxs, boundsMaxs);
    if (pusher->s.eType == ET_SCRIPTMOVER && pusher->model)
    {
        static constexpr float identity[3][3] = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
        float modelMins[3];
        float modelMaxs[3];
        if (XModelGetStaticBounds(G_GetModel(pusher->model), identity, modelMins, modelMaxs))
        {
            for (int32_t i = 0; i < 3; ++i)
            {
                boundsMins[i] = std::fmin(boundsMins[i], modelMins[i]);
                boundsMaxs[i] = std::fmax(boundsMaxs[i], modelMaxs[i]);
            }
        }
    }

    const float *const angles = pusher->r.currentAngles;
    const bool turns = angles[0] != 0.0f || angles[1] != 0.0f || angles[2] != 0.0f || amove[0] != 0.0f
        || amove[1] != 0.0f || amove[2] != 0.0f;
    float mins[3];
    float maxs[3];
    if (turns)
    {
        const float radius = G_LargestCorner(boundsMins, boundsMaxs);
        for (int32_t i = 0; i < 3; ++i)
        {
            mins[i] = pusher->r.currentOrigin[i] - radius;
            maxs[i] = pusher->r.currentOrigin[i] + radius;
        }
    }
    else
    {
        for (int32_t i = 0; i < 3; ++i)
        {
            mins[i] = pusher->r.currentOrigin[i] + boundsMins[i] - 1.0f;
            maxs[i] = pusher->r.currentOrigin[i] + boundsMaxs[i] + 1.0f;
        }
    }
    float totalMins[3];
    float totalMaxs[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        totalMins[i] = move[i] <= 0.0f ? mins[i] + move[i] : mins[i];
        totalMaxs[i] = move[i] <= 0.0f ? maxs[i] : maxs[i] + move[i];
        mins[i] += move[i];
        maxs[i] += move[i];
    }

    SV_UnlinkEntity(pusher);
    int32_t found[MAX_GENTITIES];
    const int32_t foundCount = CM_AreaEntities(totalMins, totalMaxs, found, MAX_GENTITIES, MASK_PUSHED);
    Vec3Add(pusher->r.currentOrigin, move, pusher->r.currentOrigin);
    Vec3Add(pusher->r.currentAngles, amove, pusher->r.currentAngles);
    SV_LinkEntity(pusher);

    int32_t moveList[MAX_GENTITIES];
    int32_t moveCount = 0;
    for (int32_t i = 0; i < foundCount; ++i)
    {
        gentity_t *const check = &g_entities[found[i]];
        const int32_t type = check->s.eType;
        if (type != ET_MISSILE && type != ET_ITEM && type != ET_PLAYER && !check->physicsObject)
            continue;
        if (check->s.groundEntityNum != pusher->s.number)
        {
            bool touches = true;
            for (int32_t j = 0; j < 3; ++j)
            {
                if (check->r.absmin[j] >= maxs[j] || check->r.absmax[j] <= mins[j])
                    touches = false;
            }
            if (!touches || G_TestEntityPosition(check, check->r.currentOrigin) != pusher)
                continue;
        }
        moveList[moveCount++] = found[i];
    }

    for (int32_t i = 0; i < moveCount; ++i)
        SV_UnlinkEntity(&g_entities[moveList[i]]);

    bool free = true;
    for (int32_t i = 0; i < moveCount; ++i)
    {
        gentity_t *const check = &g_entities[moveList[i]];
        pushed_t &pushed = s_pushed[s_pushedCount];
        pushed.ent = check;
        Vec3Copy(check->r.currentOrigin, pushed.origin);
        pushed.deltayaw = amove[1];
        if (check->s.eType == ET_MISSILE)
            Vec3Copy(check->missile.surfaceNormal, pushed.surfaceNormal);

        if (G_TryPushingEntity(check, pusher, move, amove) || check->s.eType == ET_ITEM)
        {
            SV_LinkEntity(check);
            continue;
        }
        // Something that swings does not stop.
        if (pusher->s.lerp.pos.trType != TR_SINE && pusher->s.lerp.apos.trType != TR_SINE)
        {
            *obstacle = check;
            free = false;
            break;
        }
        G_Damage(check, pusher, pusher, nullptr, nullptr, 99999, 0, MOD_CRUSH, -1, HITLOC_NONE, 0, 0, 0);
    }
    for (int32_t i = 0; i < moveCount; ++i)
        SV_LinkEntity(&g_entities[moveList[i]]);
    return free;
}

// jb_mp_s: 0x1016DD50
static bool G_MoverTeamPush(gentity_t *ent, const float *move, const float *amove, gentity_t **obstacle)
{
    s_pushedCount = 0;
    *obstacle = nullptr;
    if (G_MoverPush(ent, move, amove, obstacle))
        return true;
    for (int32_t i = s_pushedCount - 1; i >= 0; --i)
    {
        const pushed_t &pushed = s_pushed[i];
        gentity_t *const check = pushed.ent;
        Vec3Copy(pushed.origin, check->r.currentOrigin);
        Vec3Copy(pushed.origin, check->s.lerp.pos.trBase);
        if (check->client)
        {
            check->client->ps.delta_angles[1] -= pushed.deltayaw;
            Vec3Copy(pushed.origin, check->client->ps.origin);
        }
        if (check->s.eType == ET_MISSILE)
            Vec3Copy(pushed.surfaceNormal, check->missile.surfaceNormal);
        SV_LinkEntity(check);
    }
    return false;
}

static bool G_TrajectoryEnded(const trajectory_t &trajectory)
{
    return level.time >= trajectory.trTime + trajectory.trDuration;
}

// physicslaunch() makes them. The body is moved by the physics of the client game: on a dedicated server it stays where
// it is, as in the DLL. jb_mp_s: 0x1016C930
static void G_RunPhysicsMover(gentity_t *ent) // my name
{
    void *const NOT_MADE = (void *)-1;
    trajectory_t &pos = ent->s.lerp.pos;
    trajectory_t &apos = ent->s.lerp.apos;
    if (ent->physicsMover == NOT_MADE)
    {
        pos.trType = TR_STATIONARY;
        apos.trType = TR_STATIONARY;
        return;
    }
    if (!ent->physicsMover)
    {
        ent->physicsMover = gi.createEntityPhysics(&ent->s, SL_ConvertToString(ent->classname));
        if (!ent->physicsMover)
        {
            ent->physicsMover = NOT_MADE;
            return;
        }
        pos.trDuration = 0;
    }
    float axis[3][3];
    const bool moves = gi.getEntityPhysicsPose(ent->physicsMover, ent->r.currentOrigin, axis); // jb_mp_s: 0x1016C1A0
    G_AxisToAngles(axis, ent->r.currentAngles);
    if (moves)
        return;
    gi.destroyEntityPhysics(ent->physicsMover);
    ent->physicsMover = nullptr;
    pos.trType = TR_STATIONARY;
    apos.trType = TR_STATIONARY;
    ent->s.groundEntityNum = ENTITYNUM_WORLD;
    Vec3Copy(ent->r.currentOrigin, pos.trBase);
    Vec3Copy(ent->r.currentAngles, apos.trBase);
}

// jb_mp_s: 0x1016DE60
void G_MoverTeam(gentity_t *ent)
{
    trajectory_t &pos = ent->s.lerp.pos;
    trajectory_t &apos = ent->s.lerp.apos;
    if (pos.trType == TR_PHYSICS)
    {
        G_RunPhysicsMover(ent);
        return;
    }
    if (pos.trType == TR_RAGDOLL || pos.trType == TR_RAGDOLL_GRAVITY)
        return;

    float origin[3];
    float angles[3];
    float move[3];
    float amove[3];
    gi.evaluateTrajectory(&pos, level.time, origin);
    gi.evaluateTrajectory(&apos, level.time, angles);
    Vec3Sub(origin, ent->r.currentOrigin, move);
    Vec3Sub(angles, ent->r.currentAngles, amove);

    gentity_t *obstacle;
    if (!G_MoverTeamPush(ent, move, amove, &obstacle))
    {
        // It waits: the whole way starts later.
        pos.trTime += level.time - level.previousTime;
        apos.trTime += level.time - level.previousTime;
        gi.evaluateTrajectory(&pos, level.time, ent->r.currentOrigin);
        gi.evaluateTrajectory(&apos, level.time, ent->r.currentAngles);
        SV_LinkEntity(ent);
        if (const auto blocked = entityHandlers[ent->handler].blocked)
            blocked(ent, obstacle);
        return;
    }

    const auto reached = entityHandlers[ent->handler].reached;
    if (pos.trType != TR_STATIONARY && pos.trType != TR_PHYSICS && pos.trType != TR_CONVEYOR
        && G_TrajectoryEnded(pos) && reached)
        reached(ent);
    if (apos.trType != TR_STATIONARY && pos.trType != TR_PHYSICS && pos.trType != TR_CONVEYOR
        && G_TrajectoryEnded(apos) && reached)
        reached(ent);
}

// jb_mp_s: 0x1016E0B0
void G_RunMover(gentity_t *ent)
{
    if (ent->tagInfo)
        G_GeneralLink(ent);
    else if (ent->s.lerp.pos.trType != TR_STATIONARY || ent->s.lerp.apos.trType != TR_STATIONARY)
        G_MoverTeam(ent);
    G_RunThink(ent);
}

} // namespace qos
