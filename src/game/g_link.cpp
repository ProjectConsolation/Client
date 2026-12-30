// The server's entities in the collision world. The original is server/sv_world.cpp; there each entity also has a
// svEntity_s for the snapshots, which belongs to the server.

#include "g_local.h"

#include "DynEntity/dynentity.h"
#include "xanim/xanim_math.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace anim_math;

// The space a player's body can take, around the origin of the entity. 0x1055AF30
static constexpr float actorLocationalMins[3] = { -64.0f, -64.0f, -32.0f };
static constexpr float actorLocationalMaxs[3] = { 64.0f, 64.0f, 72.0f };

static CMEntityClusters s_entityClusters[MAX_GENTITIES];

const CMEntityClusters &G_GetEntityClusters(int32_t entnum)
{
    return s_entityClusters[entnum];
}

static void G_FillCollisionEntity(int32_t entnum, CMEntity *entity)
{
    const gentity_t &ent = g_entities[entnum];
    entity->contents = ent.r.contents;
    entity->mins = ent.r.mins;
    entity->maxs = ent.r.maxs;
    entity->absmin = ent.r.absmin;
    entity->absmax = ent.r.absmax;
    entity->origin = ent.r.currentOrigin;
    entity->angles = ent.r.currentAngles;
    entity->ownerNum = ent.r.ownerNum;
    entity->brushModel = (uint32_t)ent.s.index;
    entity->isBrushModel = ent.r.bmodel != 0;
    entity->isVehicle = ent.s.eType == ET_VEHICLE;
}

static int32_t ClampSolid(float value)
{
    const int32_t solid = (int32_t)value;
    return solid < 1 ? 1 : solid > 255 ? 255 : solid;
}

static float RadiusFromBounds(const float *mins, const float *maxs, int32_t axisCount)
{
    float lengthSq = 0.0f;
    for (int32_t i = 0; i < axisCount; ++i)
    {
        const float corner = std::fmax(std::fabs(mins[i]), std::fabs(maxs[i]));
        lengthSq += corner * corner;
    }
    return std::sqrt(lengthSq);
}

// Angles that are nearly whole numbers become whole.
// jb_mp_s: 0x10426DE0
static void G_SnapAngles(float *angles)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        const float snapped = (float)std::lrint((double)angles[i] + 9.313225746154785e-10);
        const float delta = snapped - angles[i];
        if (delta * delta < 0.000025f)
            angles[i] = snapped;
    }
}

// jb_mp_s: 0x10426ED0
void SV_LinkEntity(gentity_t *ent)
{
    entityShared_t &r = ent->r;

    // The client predicts against a box that is packed into one number.
    if (r.bmodel)
        ent->s.solid = 0xFFFFFF;
    else if (r.contents & (CONTENTS_SOLID | CONTENTS_BODY))
        ent->s.solid = ClampSolid(r.maxs[0]) | ClampSolid(1.0f - r.mins[2]) << 8 | ClampSolid(r.maxs[2] + 32.0f) << 16;
    else
        ent->s.solid = 0;

    G_SnapAngles(r.currentAngles);

    const float *const angles = r.currentAngles;
    if (r.bmodel && (angles[0] != 0.0f || angles[1] != 0.0f || angles[2] != 0.0f))
    {
        const bool upright = angles[0] == 0.0f && angles[2] == 0.0f;
        const float radius = RadiusFromBounds(r.mins, r.maxs, upright ? 2 : 3);
        for (int32_t i = 0; i < 3; ++i)
        {
            r.absmin[i] = r.currentOrigin[i] - radius;
            r.absmax[i] = r.currentOrigin[i] + radius;
        }
        if (upright)
        {
            r.absmin[2] = r.currentOrigin[2] + r.mins[2];
            r.absmax[2] = r.currentOrigin[2] + r.maxs[2];
        }
    }
    else
    {
        Vec3Add(r.currentOrigin, r.mins, r.absmin);
        Vec3Add(r.currentOrigin, r.maxs, r.absmax);
    }
    for (int32_t i = 0; i < 3; ++i)
    {
        r.absmin[i] -= 1.0f;
        r.absmax[i] += 1.0f;
    }

    CMEntityClusters &clusters = s_entityClusters[ent->s.number];
    clusters.count = 0;
    clusters.lastCluster = 0;
    if (!(r.svFlags & (SVF_NOCLIENT | SVF_BROADCAST | SVF_OBJECTIVE))
        && !CM_FindEntityClusters(r.absmin, r.absmax, &clusters))
    {
        CM_UnlinkEntity(ent->s.number);
        return;
    }

    r.linked = true;
    if (!r.contents)
    {
        CM_UnlinkEntity(ent->s.number);
        return;
    }

    CMEntity entity{};
    G_FillCollisionEntity(ent->s.number, &entity);
    const uint32_t clip = CM_ClipHandleForEntity(entity);

    const DObj_s *const obj = G_GetEntDObj(ent);
    if (!obj || !(r.svFlags & (SVF_BODY | SVF_CAPSULE)))
    {
        CM_LinkEntity(ent->s.number, r.absmin, r.absmax, clip);
        return;
    }

    float lmins[3];
    float lmaxs[3];
    if (r.svFlags & SVF_BODY)
    {
        Vec3Add(r.currentOrigin, actorLocationalMins, lmins);
        Vec3Add(r.currentOrigin, actorLocationalMaxs, lmaxs);
    }
    else
    {
        for (int32_t i = 0; i < 3; ++i)
        {
            lmins[i] = r.currentOrigin[i] - obj->radius;
            lmaxs[i] = r.currentOrigin[i] + obj->radius;
        }
    }
    CM_LinkEntity(ent->s.number, lmins, lmaxs, clip);
}

// jb_mp_s: 0x10426E60
void SV_UnlinkEntity(gentity_t *ent)
{
    ent->r.linked = false;
    CM_UnlinkEntity(ent->s.number);
}

void SV_SetBrushModel(gentity_t *ent, const char *name)
{
    if (!name || name[0] != '*')
        G_Error("SV_SetBrushModel: %s isn't a brush model", name ? name : "(null)");
    ent->s.index = atoi(name + 1);
}

// Turns an entity whose s.index is a sub model into a brush model entity.
// SUQOS: DEVIATION - false when there is no such sub model; the DLL (SV_SetTriggerModel) then reads a box model.
// jb_mp_s: 0x102F4850
bool SV_SetBrushModelBounds(gentity_t *ent)
{
    if (ent->s.index <= 0 || !cm || (uint32_t)ent->s.index >= cm->numSubModels)
        return false;
    float mins[3];
    float maxs[3];
    CM_ModelBounds((uint32_t)ent->s.index, mins, maxs);
    Vec3Copy(mins, ent->r.mins);
    Vec3Copy(maxs, ent->r.maxs);
    ent->r.bmodel = 1;
    ent->r.contents = CM_ContentsOfModel((uint32_t)ent->s.index);
    SV_LinkEntity(ent);
    return true;
}

// Whether the box touches the entity: exactly for brush models and the round triggers.
// jb_mp_s: 0x102F49A0
bool SV_EntityContact(const float *mins, const float *maxs, const gentity_t *ent)
{
    const float *const origin = ent->r.currentOrigin;
    float center[3];
    float half[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        center[i] = (mins[i] + maxs[i]) * 0.5f;
        half[i] = maxs[i] - center[i];
    }
    if (ent->r.svFlags & (SVF_TRIGGER_CYLINDER | SVF_TRIGGER_DISK))
    {
        const float dx = center[0] - origin[0];
        const float dy = center[1] - origin[1];
        const float distanceSq = dx * dx + dy * dy;
        if (ent->r.svFlags & SVF_TRIGGER_CYLINDER)
        {
            if (origin[2] >= maxs[2] || mins[2] >= origin[2] + ent->r.maxs[2])
                return false;
            const float reach = half[0] + ent->r.maxs[0];
            return reach * reach > distanceSq;
        }
        // A disk is touched from the outside.
        const float reach = half[0] + ent->r.maxs[0] - 64.0f;
        return distanceSq >= reach * reach;
    }
    const float negHalf[3] = { -half[0], -half[1], -half[2] };
    const uint32_t clip = ent->r.bmodel ? (uint32_t)ent->s.index
                                        : CM_TempBoxModel(ent->r.mins, ent->r.maxs, ent->r.contents);
    static const float noAngles[3]{};
    trace_t trace;
    CM_TransformedBoxTraceExternal(&trace, center, center, negHalf, half, clip, ~0u, origin,
        ent->r.bmodel ? ent->r.currentAngles : noAngles);
    return trace.startsolid;
}

// ---- traces against models ----

// The line in the space of the entity.
static void G_LineToEntity(const gentity_t &ent, const float *start, const float *end, float axis[3][3],
    float *localStart, float *localEnd)
{
    AnglesToAxis(ent.r.currentAngles, axis);
    float delta[3];
    Vec3Sub(start, ent.r.currentOrigin, delta);
    MatrixTransposeTransformVector(delta, axis, localStart);
    Vec3Sub(end, ent.r.currentOrigin, delta);
    MatrixTransposeTransformVector(delta, axis, localEnd);
}

// false: the entity has no model for this trace, its box is used.
static bool G_GetTraceModel(const gentity_t &ent, const uint8_t *priorityMap, DObj_s **obj, float *mins, float *maxs)
{
    const uint8_t svFlags = ent.r.svFlags;
    if (!(svFlags & (SVF_BODY | SVF_CAPSULE)) || ((svFlags & SVF_BODY) && !priorityMap))
        return false;
    *obj = G_GetEntDObj(&ent);
    if (!*obj)
        return false;
    if (svFlags & SVF_CAPSULE)
    {
        for (int32_t i = 0; i < 3; ++i)
        {
            mins[i] = ent.r.currentOrigin[i] - (*obj)->radius;
            maxs[i] = ent.r.currentOrigin[i] + (*obj)->radius;
        }
    }
    else
    {
        Vec3Add(ent.r.currentOrigin, actorLocationalMins, mins);
        Vec3Add(ent.r.currentOrigin, actorLocationalMaxs, maxs);
    }
    return true;
}

static void G_TraceModel(const gentity_t &ent, DObj_s *obj, const float *localStart, const float *localEnd,
    uint32_t contentmask, const uint8_t *priorityMap, DObjTrace_s *trace)
{
    uint32_t partBits[DOBJ_MAX_PART_BITS]{};
    if (ent.r.svFlags & SVF_CAPSULE)
    {
        DObjGeomTracelinePartBits(obj, (int32_t)contentmask, partBits);
        G_DObjCalcPose(&ent, partBits);
        DObjGeomTraceline(obj, localStart, localEnd, (int32_t)contentmask, trace);
    }
    else
    {
        DObjTracelinePartBits(obj, partBits);
        G_DObjCalcPose(&ent, partBits);
        DObjTraceline(obj, localStart, localEnd, priorityMap, trace);
    }
}

// jb_mp_s: 0x10428350
static bool G_PointTraceToModel(const pointtrace_t *clip, int32_t entnum, trace_t *trace)
{
    const gentity_t &ent = g_entities[entnum];
    DObj_s *obj;
    float mins[3];
    float maxs[3];
    if (!G_GetTraceModel(ent, clip->priorityMap, &obj, mins, maxs))
        return false;
    if ((ent.r.svFlags & SVF_CAPSULE) && !DObjHasContents(obj, (int32_t)clip->contentmask))
        return true;
    if (CM_TraceBox(&clip->extents, mins, maxs, trace->fraction))
        return true;

    float axis[3][3];
    float localStart[3];
    float localEnd[3];
    G_LineToEntity(ent, clip->extents.start, clip->extents.end, axis, localStart, localEnd);
    DObjTrace_s objTrace{};
    objTrace.fraction = trace->fraction;
    G_TraceModel(ent, obj, localStart, localEnd, clip->contentmask, clip->priorityMap, &objTrace);
    if (objTrace.fraction >= trace->fraction)
        return true;

    trace->fraction = objTrace.fraction;
    trace->surfaceFlags = (uint32_t)objTrace.surfaceflags;
    trace->modelIndex = objTrace.modelIndex;
    trace->partName = objTrace.partName;
    trace->partGroup = objTrace.partGroup;
    MatrixTransformVector(objTrace.normal, axis, trace->normal);
    trace->walkable = trace->normal[2] >= 0.7f;
    trace->hitType = TRACE_HITTYPE_ENTITY;
    trace->hitId = (uint16_t)entnum;
    trace->contents = ent.r.contents;
    trace->material = nullptr;
    return true;
}

// jb_mp_s: 0x10427D90
static bool G_PointSightTraceToModel(const sightpointtrace_t *clip, int32_t entnum, bool *hit)
{
    const gentity_t &ent = g_entities[entnum];
    DObj_s *obj;
    float mins[3];
    float maxs[3];
    if (!G_GetTraceModel(ent, clip->priorityMap, &obj, mins, maxs))
        return false;
    *hit = false;
    if ((ent.r.svFlags & SVF_CAPSULE) && !DObjHasContents(obj, (int32_t)clip->contentmask))
        return true;
    if (CM_TraceBox(&clip->extents, mins, maxs, 1.0f))
        return true;

    float axis[3][3];
    float localStart[3];
    float localEnd[3];
    G_LineToEntity(ent, clip->extents.start, clip->extents.end, axis, localStart, localEnd);
    DObjTrace_s objTrace{};
    objTrace.fraction = 1.0f;
    G_TraceModel(ent, obj, localStart, localEnd, clip->contentmask, clip->priorityMap, &objTrace);
    *hit = objTrace.fraction < 1.0f;
    return true;
}

void G_ConnectCollision()
{
    CMEntityHooks hooks;
    hooks.getEntity = G_FillCollisionEntity;
    hooks.pointTraceToModel = G_PointTraceToModel;
    hooks.pointSightTraceToModel = G_PointSightTraceToModel;
    CM_SetEntityHooks(hooks);
}

// ---- traces ----

static int32_t G_OwnerForTrace(int32_t passEntityNum)
{
    if (passEntityNum == ENTITYNUM_NONE)
        return -1;
    const int32_t owner = g_entities[passEntityNum].r.ownerNum;
    return owner == ENTITYNUM_NONE ? -1 : owner;
}

// jb_mp_s: 0x10429110. staticModels is only set for traces of a line.
static void SV_Trace(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
    const IgnoreEntParams &ignore, uint32_t contentmask, bool locational, const uint8_t *priorityMap,
    bool staticModels)
{
    memset(results, 0, sizeof(*results));
    results->fraction = 1.0f;
    CM_BoxTrace(results, start, end, mins, maxs, 0, contentmask);
    if (results->fraction == 1.0f)
    {
        results->hitType = TRACE_HITTYPE_NONE;
        results->hitId = 0;
    }
    else
    {
        results->hitType = TRACE_HITTYPE_ENTITY;
        results->hitId = ENTITYNUM_WORLD;
    }
    if (results->fraction == 0.0f)
        return;

    if ((maxs[0] - mins[0]) + (maxs[1] - mins[1]) + (maxs[2] - mins[2]) == 0.0f)
    {
        if (staticModels)
        {
            CM_PointTraceStaticModels(results, start, end, contentmask);
            if (results->fraction == 0.0f)
                return;
        }
        pointtrace_t clip{};
        Vec3Copy(start, clip.extents.start);
        Vec3Copy(end, clip.extents.end);
        CM_CalcTraceExtents(&clip.extents);
        clip.ignoreEntParams = &ignore;
        clip.contentmask = contentmask;
        clip.locational = locational;
        clip.priorityMap = priorityMap;
        CM_PointTraceToEntities(&clip, results);
        DynEntSv_PointTrace(&clip, results);
        return;
    }

    moveclip_t clip{};
    CM_SetupMoveClip(&clip, start, end, mins, maxs, ignore.baseEntity, ignore.parentEntity, contentmask);
    CM_ClipMoveToEntities(&clip, results);
    DynEntSv_ClipMoveTrace(&clip, results);
}

static const float vec3_origin[3]{};

// jb_mp_s: 0x101AAC90
void G_TraceCapsule(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
    int32_t passEntityNum, uint32_t contentmask)
{
    const IgnoreEntParams ignore = { passEntityNum, G_OwnerForTrace(passEntityNum), true, false, true, true };
    SV_Trace(results, start, mins, maxs, end, ignore, contentmask, false, nullptr, false);
}

// For the bots: with the static models too, and nothing is left out.
void G_TraceEverything(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
    uint32_t contentmask)
{
    const IgnoreEntParams ignore = { -1, -1, false, false, false, false };
    SV_Trace(results, start, mins, maxs, end, ignore, contentmask, false, nullptr, true);
}

// jb_mp_s: 0x101AAC70
bool G_TraceCapsuleComplete(const float *start, const float *mins, const float *maxs, const float *end,
    int32_t passEntityNum, uint32_t contentmask)
{
    if (CM_BoxSightTrace(0, start, end, mins, maxs, 0, contentmask))
        return false;
    sightclip_t clip{};
    CM_SetupSightClip(&clip, start, end, mins, maxs, passEntityNum, ENTITYNUM_NONE, contentmask);
    return CM_ClipSightTraceToEntities(&clip) == 0;
}

// jb_mp_s: 0x101AABF0
void G_LocationalTrace(trace_t *results, const float *start, const float *end, int32_t passEntityNum,
    uint32_t contentmask, const uint8_t *priorityMap)
{
    const IgnoreEntParams ignore = { passEntityNum, G_OwnerForTrace(passEntityNum), true, false, true, true };
    SV_Trace(results, start, vec3_origin, vec3_origin, end, ignore, contentmask, true, priorityMap, true);
}

// jb_mp_s: 0x101AA870
bool G_LocationalTracePassed(const float *start, const float *end, int32_t passEntityNum0, int32_t passEntityNum1,
    uint32_t contentmask, const uint8_t *priorityMap)
{
    if (CM_BoxSightTrace(0, start, end, vec3_origin, vec3_origin, 0, contentmask))
        return false;
    if (!CM_PointTraceStaticModelsComplete(start, end, contentmask))
        return false;
    sightpointtrace_t clip{};
    Vec3Copy(start, clip.extents.start);
    Vec3Copy(end, clip.extents.end);
    CM_CalcTraceExtents(&clip.extents);
    clip.passEntityNum[0] = passEntityNum0;
    clip.passEntityNum[1] = passEntityNum1;
    clip.contentmask = contentmask;
    clip.locational = true;
    clip.priorityMap = priorityMap;
    return CM_PointSightTraceToEntities(&clip) == 0;
}

// Against the boxes of the entities, and without the static models. jb_mp_s: 0x10428A90
bool G_SightTrace(const float *start, const float *end, int32_t passEntityNum, uint32_t contentmask)
{
    if (CM_BoxSightTrace(0, start, end, vec3_origin, vec3_origin, 0, contentmask))
        return false;
    sightpointtrace_t clip{};
    Vec3Copy(start, clip.extents.start);
    Vec3Copy(end, clip.extents.end);
    CM_CalcTraceExtents(&clip.extents);
    clip.passEntityNum[0] = passEntityNum;
    clip.passEntityNum[1] = ENTITYNUM_NONE;
    clip.contentmask = contentmask;
    return !CM_PointSightTraceToEntities(&clip) && !DynEntSv_PointSightTrace(&clip);
}

} // namespace qos
