#include "dynentity.h"

#include <cfloat>
#include <cmath>
#include <cstring>

#include "xanim/xmodel.h"

// Where dynamic entities are: a tree of sectors over x and y, one for each kind, and traces through it.

namespace qos
{

DynEntHooks dynEntHooks;

constexpr int32_t MAX_SECTORS = 1024;
constexpr float MIN_SECTOR_SIZE = 512.0f;

struct DynEntityCollSector
{
    float dist;
    uint16_t axis;
    uint16_t parent; // or the next free one
    uint16_t child[2]; // in front of dist, and behind it
    int32_t contents;
    uint16_t entListHead; // id + 1
};

struct DynEntityCollWorld
{
    float mins[3];
    float maxs[3];
    uint16_t freeHead;
    DynEntityCollSector sectors[MAX_SECTORS]; // 0 is none, 1 the root
};
static DynEntityCollWorld s_collWorlds[DYNENT_COLL_COUNT];

static bool is_server(DynEntityCollType collType) { return collType >= DYNENT_COLL_SERVER_MODEL; }
static DynEntityDrawType draw_type_of(DynEntityCollType collType) { return (DynEntityDrawType)(collType & 1); }

// ---- entities ----

// jb_mp_s: 0x104B7A08
const DynEntityProps *DynEnt_GetEntityProps(DynEntityType type)
{
    static const DynEntityProps PROPS[DYNENT_TYPE_COUNT] = {
        {nullptr, false, false, false, false},
        {"clutter", true, false, true, false},
        {"destruct", true, false, true, true},
        {"solid", false, true, true, false},
    };
    return &PROPS[(uint32_t)type < DYNENT_TYPE_COUNT ? type : DYNENT_TYPE_INVALID];
}

DynEntityDef *DynEnt_GetEntityDef(uint32_t id, DynEntityDrawType drawType) { return &cm->dynEntDefList[drawType][id]; }
DynEntityClient *DynEnt_GetClientEntity(uint32_t id, DynEntityDrawType drawType) { return &cm->dynEntClientList[drawType][id]; }
DynEntityServer *DynEnt_GetServerEntity(uint32_t id, DynEntityDrawType drawType) { return &cm->dynEntServerList[drawType][id]; }
DynEntityColl *DynEnt_GetEntityColl(DynEntityCollType collType, uint32_t id) { return &cm->dynEntCollList[collType][id]; }
uint32_t DynEnt_GetId(const DynEntityDef *def, DynEntityDrawType drawType) { return (uint32_t)(def - cm->dynEntDefList[drawType]); }

int32_t DynEnt_GetContents(const DynEntityDef *def)
{
    return def->xModel ? def->xModel->contents : (int32_t)CM_ContentsOfModel(def->brushModel);
}

float DynEnt_GetRadius(const DynEntityDef *def)
{
    if (def->xModel)
        return def->xModel->radius;
    float mins[3];
    float maxs[3];
    CM_ModelBounds(def->brushModel, mins, maxs);
    // jb_mp_s: 0x1026C170
    float radiusSq = 0.0f;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float a = std::fabs(mins[i]);
        const float b = std::fabs(maxs[i]);
        radiusSq += a > b ? a * a : b * b;
    }
    return std::sqrt(radiusSq);
}

// The box around the sphere of an entity.
// jb_mp_s: 0x102E3340
static void sphere_bounds(const DynEntityDef *def, const float *origin, float *mins, float *maxs)
{
    const float radius = DynEnt_GetRadius(def);
    for (int32_t i = 0; i < 3; ++i)
    {
        mins[i] = origin[i] - radius;
        maxs[i] = origin[i] + radius;
    }
}

// jb_mp_s: 0x102E3710 and 0x102E3570
float DynEnt_GetDistanceSq(const DynEntityDef *def, const float *poseOrigin, const float *point, bool inCylinder)
{
    float mins[3];
    float maxs[3];
    sphere_bounds(def, poseOrigin, mins, maxs);
    float distanceSq = 0.0f;
    for (int32_t i = 0; i < (inCylinder ? 2 : 3); ++i)
    {
        const float d = mins[i] > point[i] ? mins[i] - point[i] : point[i] > maxs[i] ? point[i] - maxs[i] : 0.0f;
        distanceSq += d * d;
    }
    return distanceSq;
}

// ---- sectors ----

// jb_mp_s: 0x102E3480
void DynEnt_ClearCollWorld(DynEntityCollType collType)
{
    DynEntityCollWorld &world = s_collWorlds[collType];
    memset(&world, 0, sizeof(world));
    CM_ModelBounds(0, world.mins, world.maxs);
    world.freeHead = 2;
    for (uint16_t i = 2; i < MAX_SECTORS - 1; ++i)
        world.sectors[i].parent = i + 1;
    DynEntityCollSector &root = world.sectors[1];
    root.axis = world.maxs[1] - world.mins[1] >= world.maxs[0] - world.mins[0];
    root.dist = (world.maxs[root.axis] + world.mins[root.axis]) * 0.5f;
}

static void set_linked(DynEntityCollType collType, uint32_t id, bool linked)
{
    uint16_t &flags = is_server(collType) ? DynEnt_GetServerEntity(id, draw_type_of(collType))->flags
                                          : DynEnt_GetClientEntity(id, draw_type_of(collType))->flags;
    const uint16_t bit = is_server(collType) ? (uint16_t)DYNENT_SV_LINKED : (uint16_t)DYNENT_CL_LINKED;
    flags = (uint16_t)(linked ? flags | bit : flags & ~bit);
}

// jb_mp_s: 0x102E2E10
void DynEnt_UnlinkEntity(DynEntityCollType collType, uint32_t id)
{
    DynEntityCollWorld &world = s_collWorlds[collType];
    DynEntityColl *coll = DynEnt_GetEntityColl(collType, id);
    uint16_t sectorIndex = coll->sector;
    if (!sectorIndex)
        return;
    coll->sector = 0;
    DynEntityCollSector *sector = &world.sectors[sectorIndex];
    for (uint16_t *link = &sector->entListHead; *link; link = &DynEnt_GetEntityColl(collType, *link - 1u)->nextEntInSector)
    {
        if (*link - 1u == id)
        {
            *link = coll->nextEntInSector;
            break;
        }
    }
    coll->nextEntInSector = 0;

    // Sectors that got empty.
    while (!sector->entListHead && !sector->child[0] && !sector->child[1])
    {
        sector->contents = 0;
        const uint16_t parentIndex = sector->parent;
        if (!parentIndex)
            break;
        sector->parent = world.freeHead;
        world.freeHead = sectorIndex;
        sector = &world.sectors[parentIndex];
        sector->child[sector->child[0] == sectorIndex ? 0 : 1] = 0;
        sectorIndex = parentIndex;
    }
    for (;;)
    {
        int32_t contents = world.sectors[sector->child[0]].contents | world.sectors[sector->child[1]].contents;
        for (uint16_t i = sector->entListHead; i; i = DynEnt_GetEntityColl(collType, i - 1u)->nextEntInSector)
            contents |= DynEnt_GetEntityColl(collType, i - 1u)->contents;
        sector->contents = contents;
        if (!sector->parent)
            break;
        sector = &world.sectors[sector->parent];
    }
    set_linked(collType, id, false);
}

// The entities of a sector are sorted by id.
// jb_mp_s: 0x102E3030
static void add_to_sector(DynEntityCollType collType, uint32_t id, uint16_t sectorIndex)
{
    uint16_t *link = &s_collWorlds[collType].sectors[sectorIndex].entListHead;
    while (*link && *link - 1u <= id)
        link = &DynEnt_GetEntityColl(collType, *link - 1u)->nextEntInSector;
    DynEntityColl *coll = DynEnt_GetEntityColl(collType, id);
    coll->sector = sectorIndex;
    coll->nextEntInSector = *link;
    *link = (uint16_t)(id + 1);
}

// jb_mp_s: 0x102E30B0
static uint16_t alloc_sector(DynEntityCollWorld &world, const float *mins, const float *maxs)
{
    const uint16_t index = world.freeHead;
    if (!index)
        return 0;
    const uint16_t axis = maxs[1] - mins[1] >= maxs[0] - mins[0];
    if (maxs[axis] - mins[axis] <= MIN_SECTOR_SIZE)
        return 0;
    DynEntityCollSector &sector = world.sectors[index];
    world.freeHead = sector.parent;
    sector.axis = axis;
    sector.dist = (mins[axis] + maxs[axis]) * 0.5f;
    return index;
}

// Moves what is on one side only into sectors below this one.
// jb_mp_s: 0x102E3970
static void sort_sector(DynEntityCollType collType, uint16_t sectorIndex, const float *mins, const float *maxs)
{
    DynEntityCollWorld &world = s_collWorlds[collType];
    DynEntityCollSector &sector = world.sectors[sectorIndex];
    for (uint16_t *link = &sector.entListHead; *link;)
    {
        const uint32_t id = *link - 1u;
        DynEntityColl *coll = DynEnt_GetEntityColl(collType, id);
        int32_t side = -1;
        if (coll->linkMins[sector.axis] > sector.dist)
            side = 0;
        else if (sector.dist > coll->linkMaxs[sector.axis])
            side = 1;
        if (side >= 0 && !sector.child[side])
        {
            sector.child[side] = alloc_sector(world, mins, maxs);
            if (sector.child[side])
                world.sectors[sector.child[side]].parent = sectorIndex;
        }
        if (side < 0 || !sector.child[side])
        {
            link = &coll->nextEntInSector;
            continue;
        }
        *link = coll->nextEntInSector;
        add_to_sector(collType, id, sector.child[side]);
        world.sectors[sector.child[side]].contents |= DynEnt_GetContents(DynEnt_GetEntityDef(id, draw_type_of(collType)));
    }
}

// jb_mp_s: 0x102E49D0
void DynEnt_LinkEntity(DynEntityCollType collType, uint32_t id, const float *absMins, const float *absMaxs)
{
    DynEntityCollWorld &world = s_collWorlds[collType];
    DynEntityColl *coll = DynEnt_GetEntityColl(collType, id);
    coll->contents = DynEnt_GetContents(DynEnt_GetEntityDef(id, draw_type_of(collType)));
    const auto setBounds = [&] {
        memcpy(coll->linkMins, absMins, sizeof(coll->linkMins));
        memcpy(coll->linkMaxs, absMaxs, sizeof(coll->linkMaxs));
    };
    float mins[2];
    float maxs[2];
    uint16_t sectorIndex;
    for (;;)
    {
        memcpy(mins, world.mins, sizeof(mins));
        memcpy(maxs, world.maxs, sizeof(maxs));
        sectorIndex = 1;
        bool canSplit = false; // it is on one side of a sector without children there
        for (;;)
        {
            DynEntityCollSector &sector = world.sectors[sectorIndex];
            sector.contents |= coll->contents;
            int32_t side;
            if (absMins[sector.axis] > sector.dist)
            {
                side = 0;
                mins[sector.axis] = sector.dist;
            }
            else if (sector.dist > absMaxs[sector.axis])
            {
                side = 1;
                maxs[sector.axis] = sector.dist;
            }
            else
                break;
            if (!sector.child[side])
            {
                canSplit = true;
                break;
            }
            sectorIndex = sector.child[side];
        }
        if (!canSplit && sectorIndex == coll->sector)
        {
            setBounds();
            return;
        }
        if (!coll->sector)
        {
            add_to_sector(collType, id, sectorIndex);
            break;
        }
        if (sectorIndex == coll->sector)
            break;
        DynEnt_UnlinkEntity(collType, id); // may remove sectors, so once more from the start
    }
    setBounds();
    sort_sector(collType, sectorIndex, mins, maxs);
    set_linked(collType, id, true);
}

// ---- traces through the sectors ----

struct trace_point
{
    float p[3];
    float fraction;
};

static trace_point lerp(const trace_point &a, const trace_point &b, float f)
{
    trace_point r;
    for (int32_t i = 0; i < 3; ++i)
        r.p[i] = (b.p[i] - a.p[i]) * f + a.p[i];
    r.fraction = (b.fraction - a.fraction) * f + a.fraction;
    return r;
}

// The entities of a sector that take part. visit: false ends the trace.
template <typename Visit>
static bool visit_entities(DynEntityCollType collType, const DynEntityCollSector &sector, Visit visit)
{
    for (uint16_t i = sector.entListHead; i;)
    {
        const uint32_t id = i - 1u;
        i = DynEnt_GetEntityColl(collType, id)->nextEntInSector;
        const bool isThere = is_server(collType) ? (DynEnt_GetServerEntity(id, draw_type_of(collType))->flags & DYNENT_SV_ACTIVE) != 0
                                                 : (DynEnt_GetClientEntity(id, draw_type_of(collType))->flags & DYNENT_CL_VISIBLE) != 0;
        if (isThere && !visit(id))
            return false;
    }
    return true;
}

// Along a line, nearer sectors first. getFraction: how far it still has to look.
// jb_mp_s: 0x102E9010, 0x102ED550 and 0x102ECDC0
template <typename Visit, typename GetFraction>
static bool trace_line_r(DynEntityCollType collType, uint16_t sectorIndex, trace_point start, const trace_point &end, int32_t contentmask,
                         Visit &visit, GetFraction &getFraction)
{
    while (sectorIndex)
    {
        const DynEntityCollSector &sector = s_collWorlds[collType].sectors[sectorIndex];
        if (!(sector.contents & contentmask))
            return true;
        if (!visit_entities(collType, sector, visit))
            return false;
        const float d1 = start.p[sector.axis] - sector.dist;
        const float d2 = end.p[sector.axis] - sector.dist;
        if (d1 * d2 >= 0.0f)
        {
            sectorIndex = sector.child[(d2 < d1 ? d2 : d1) < 0.0f ? 1 : 0];
            continue;
        }
        if (start.fraction >= getFraction())
            return true;
        const trace_point mid = lerp(start, end, d1 / (d1 - d2));
        const int32_t side = d2 >= 0.0f ? 1 : 0;
        if (!trace_line_r(collType, sector.child[side], start, mid, contentmask, visit, getFraction))
            return false;
        start = mid;
        sectorIndex = sector.child[side ^ 1];
    }
    return true;
}

// The same for a box.
// jb_mp_s: 0x102E8AD0, 0x102ED0F0 and 0x102EC9A0
template <typename Visit, typename GetFraction>
static bool trace_box_r(DynEntityCollType collType, uint16_t sectorIndex, trace_point start, const trace_point &end, const float *outerSize,
                        int32_t contentmask, Visit &visit, GetFraction &getFraction)
{
    while (sectorIndex)
    {
        const DynEntityCollSector &sector = s_collWorlds[collType].sectors[sectorIndex];
        if (!(sector.contents & contentmask))
            return true;
        if (!visit_entities(collType, sector, visit))
            return false;
        const float offset = outerSize[sector.axis];
        const float d1 = start.p[sector.axis] - sector.dist;
        const float d2 = end.p[sector.axis] - sector.dist;
        if ((d2 < d1 ? d2 : d1) >= offset)
        {
            sectorIndex = sector.child[0];
            continue;
        }
        if (-offset >= (d1 >= d2 ? d1 : d2))
        {
            sectorIndex = sector.child[1];
            continue;
        }
        if (start.fraction >= getFraction())
            return true;
        const float delta = d2 - d1;
        int32_t side = 0;
        float nearEnd = 1.0f;
        float farStart = 0.0f;
        if (delta != 0.0f)
        {
            side = delta >= 0.0f ? 1 : 0;
            const float d = side ? -d1 : d1;
            const float inv = 1.0f / std::fabs(delta);
            nearEnd = (d + offset) * inv;
            farStart = (d - offset) * inv;
        }
        nearEnd = nearEnd > 1.0f ? 1.0f : nearEnd;
        farStart = farStart < 0.0f ? 0.0f : farStart;
        if (!trace_box_r(collType, sector.child[side], start, lerp(start, end, nearEnd), outerSize, contentmask, visit, getFraction))
            return false;
        start = lerp(start, end, farStart);
        sectorIndex = sector.child[side ^ 1];
    }
    return true;
}

static void make_points(const TraceExtents &extents, float fraction, trace_point *start, trace_point *end)
{
    memcpy(start->p, extents.start, sizeof(start->p));
    memcpy(end->p, extents.end, sizeof(end->p));
    start->fraction = 0.0f;
    end->fraction = fraction;
}

static void to_axis(const GfxPlacement &pose, float axis[3][3])
{
    const phys_mat44 m = phys_quat_to_mat(pose.quat);
    m.x.copy_to(axis[0]);
    m.y.copy_to(axis[1]);
    m.z.copy_to(axis[2]);
}

static const GfxPlacement &pose_of(DynEntityCollType collType, uint32_t id)
{
    return is_server(collType) ? DynEnt_GetServerEntity(id, draw_type_of(collType))->pose : DynEnt_GetClientEntity(id, draw_type_of(collType))->pose;
}

// ---- one entity ----

// Against the triangles of a model. false: missed. As in the DLL, the normal of a hit on another bone than the first
// stays in the space of the model.
static bool trace_model(const DynEntityDef *def, const GfxPlacement &pose, const TraceExtents &extents, uint32_t contentmask, XModelTrace *results,
                        bool *hitFirstBone)
{
    const phys_mat44 m = phys_pose_to_mat(pose.origin, pose.quat);
    const phys_vec3 start = phys_full_inv_multiply(m, phys_vec3(extents.start));
    const phys_vec3 end = phys_full_inv_multiply(m, phys_vec3(extents.end));
    const int32_t bone = XModelTraceLine(def->xModel, results, &start.x, &end.x, (int32_t)contentmask);
    *hitFirstBone = bone == 0;
    if (bone < 0)
        return false;
    if (bone > 0)
        return true;
    const phys_vec3 normal = phys_multiply(m, phys_vec3(results->normal));
    const float length = phys_abs(normal);
    (length > 0.0f ? normal * (1.0f / length) : normal).copy_to(results->normal);
    return true;
}

// jb_mp_s: 0x102E4150
static void point_trace_to_model(const DynEntityDef *def, uint32_t id, const GfxPlacement &pose, const pointtrace_t *clip, trace_t *results)
{
    if (!clip->locational || !(DynEnt_GetContents(def) & clip->contentmask))
        return;
    float mins[3];
    float maxs[3];
    sphere_bounds(def, pose.origin, mins, maxs);
    if (CM_TraceBox(&clip->extents, mins, maxs, results->fraction))
        return;
    XModelTrace trace;
    trace.fraction = results->fraction;
    memcpy(trace.normal, results->normal, sizeof(trace.normal));
    trace.surfaceFlags = (int32_t)results->surfaceFlags;
    trace.contents = (int32_t)results->contents;
    bool hitFirstBone;
    if (!trace_model(def, pose, clip->extents, clip->contentmask, &trace, &hitFirstBone))
        return;
    results->fraction = trace.fraction;
    memcpy(results->normal, trace.normal, sizeof(results->normal));
    results->surfaceFlags = (uint32_t)trace.surfaceFlags;
    results->contents = (uint32_t)trace.contents;
    if (!hitFirstBone)
        return; // as in the DLL: it stops here, but not whose bone it is
    results->hitType = TRACE_HITTYPE_DYNENT_MODEL;
    results->hitId = (uint16_t)id;
}

// jb_mp_s: 0x102E5520
static void point_trace_to_brush(const DynEntityDef *def, uint32_t id, const DynEntityColl *coll, const GfxPlacement &pose, const pointtrace_t *clip,
                                 trace_t *results)
{
    static const float ZERO[3] = {};
    if (!(clip->contentmask & (uint32_t)coll->contents) || CM_TraceBox(&clip->extents, coll->linkMins, coll->linkMaxs, results->fraction))
        return;
    const float oldFraction = results->fraction;
    float axis[3][3];
    to_axis(pose, axis);
    CM_TransformedBoxTraceRotated(results, clip->extents.start, clip->extents.end, ZERO, ZERO, def->brushModel, clip->contentmask, pose.origin, axis);
    if (results->fraction < oldFraction)
    {
        results->hitType = TRACE_HITTYPE_DYNENT_BRUSH;
        results->hitId = (uint16_t)id;
    }
}

// The box around the sphere, made bigger by the moving box.
static void moving_bounds(const DynEntityDef *def, const float *origin, const float *mins, const float *maxs, float *outMins, float *outMaxs)
{
    sphere_bounds(def, origin, outMins, outMaxs);
    for (int32_t i = 0; i < 3; ++i)
    {
        outMins[i] += mins[i];
        outMaxs[i] += maxs[i];
    }
}

// jb_mp_s: 0x102E50B0
static void clip_move_trace_to_brush(const DynEntityDef *def, uint32_t id, const GfxPlacement &pose, const moveclip_t *clip, trace_t *results)
{
    if (!(DynEnt_GetContents(def) & clip->contentmask) || !DynEnt_GetEntityProps(def->type)->clipMove)
        return;
    float mins[3];
    float maxs[3];
    moving_bounds(def, pose.origin, clip->mins, clip->maxs, mins, maxs);
    if (CM_TraceBox(&clip->extents, mins, maxs, results->fraction))
        return;
    const float oldFraction = results->fraction;
    float axis[3][3];
    to_axis(pose, axis);
    CM_TransformedBoxTraceRotated(results, clip->extents.start, clip->extents.end, clip->mins, clip->maxs, def->brushModel, clip->contentmask,
                                  pose.origin, axis);
    if (results->fraction < oldFraction)
    {
        results->hitType = TRACE_HITTYPE_DYNENT_BRUSH;
        results->hitId = (uint16_t)id;
    }
}

// ---- traces ----

static void clip_move_trace(DynEntityCollType collType, const moveclip_t *clip, trace_t *results)
{
    if (!cm || results->fraction == 0.0f)
        return;
    trace_point start;
    trace_point end;
    make_points(clip->extents, results->fraction, &start, &end);
    auto visit = [&](uint32_t id) {
        // On the client a thing that moved is no obstacle any more: the server does not know where it is.
        if (!is_server(collType) && (DynEnt_GetClientEntity(id, draw_type_of(collType))->flags & DYNENT_CL_PHYSICS))
            return true;
        clip_move_trace_to_brush(DynEnt_GetEntityDef(id, draw_type_of(collType)), id, pose_of(collType, id), clip, results);
        return results->fraction != 0.0f;
    };
    auto getFraction = [results] { return results->fraction; };
    trace_box_r(collType, 1, start, end, clip->outerSize, (int32_t)clip->contentmask, visit, getFraction);
}

static void point_trace(DynEntityCollType collType, const pointtrace_t *clip, float fraction, trace_t *results)
{
    trace_point start;
    trace_point end;
    make_points(clip->extents, fraction, &start, &end);
    auto visit = [&](uint32_t id) {
        const DynEntityDef *def = DynEnt_GetEntityDef(id, draw_type_of(collType));
        if (draw_type_of(collType) == DYNENT_DRAW_BRUSH)
            point_trace_to_brush(def, id, DynEnt_GetEntityColl(collType, id), pose_of(collType, id), clip, results);
        else
            point_trace_to_model(def, id, pose_of(collType, id), clip, results);
        return results->fraction != 0.0f;
    };
    auto getFraction = [results] { return results->fraction; };
    trace_line_r(collType, 1, start, end, (int32_t)clip->contentmask, visit, getFraction);
}

// jb_mp_s: 0x102E9450
void DynEntCl_ClipMoveTrace(const moveclip_t *clip, trace_t *results) { clip_move_trace(DYNENT_COLL_CLIENT_BRUSH, clip, results); }

// jb_mp_s: 0x102ED900
void DynEntSv_ClipMoveTrace(const moveclip_t *clip, trace_t *results) { clip_move_trace(DYNENT_COLL_SERVER_BRUSH, clip, results); }

// jb_mp_s: 0x102E94D0
void DynEntCl_PointTrace(const pointtrace_t *clip, trace_t *results)
{
    const float fraction = results->fraction;
    if (!cm || fraction == 0.0f)
        return;
    point_trace(DYNENT_COLL_CLIENT_BRUSH, clip, fraction, results);
    if (results->fraction != 0.0f)
        point_trace(DYNENT_COLL_CLIENT_MODEL, clip, fraction, results);
}

// jb_mp_s: 0x102ED980
void DynEntSv_PointTrace(const pointtrace_t *clip, trace_t *results)
{
    if (!cm || !(results->fraction > 0.0f))
        return;
    if (results->fraction > 1.0f)
        results->fraction = 1.0f;
    const float fraction = results->fraction;
    point_trace(DYNENT_COLL_SERVER_BRUSH, clip, fraction, results);
    if (results->fraction != 0.0f)
        point_trace(DYNENT_COLL_SERVER_MODEL, clip, fraction, results);
}

// jb_mp_s: 0x102EC9A0 and 0x102E4C30
int32_t DynEntSv_ClipSightTrace(const sightclip_t *clip)
{
    if (!cm)
        return 0;
    trace_point start;
    trace_point end;
    make_points(clip->extents, 1.0f, &start, &end);
    auto visit = [&](uint32_t id) {
        const DynEntityDef *def = DynEnt_GetEntityDef(id, DYNENT_DRAW_BRUSH);
        const GfxPlacement &pose = pose_of(DYNENT_COLL_SERVER_BRUSH, id);
        if (!(DynEnt_GetContents(def) & clip->contentmask))
            return true;
        float mins[3];
        float maxs[3];
        moving_bounds(def, pose.origin, clip->mins, clip->maxs, mins, maxs);
        if (CM_TraceBox(&clip->extents, mins, maxs, 1.0f))
            return true;
        float axis[3][3];
        to_axis(pose, axis);
        trace_t trace{};
        trace.fraction = 1.0f;
        CM_TransformedBoxTraceRotated(&trace, clip->extents.start, clip->extents.end, clip->mins, clip->maxs, def->brushModel, clip->contentmask,
                                      pose.origin, axis);
        return trace.fraction == 1.0f;
    };
    auto getFraction = [] { return FLT_MAX; };
    return trace_box_r(DYNENT_COLL_SERVER_BRUSH, 1, start, end, clip->outerSize, (int32_t)clip->contentmask, visit, getFraction) ? 0 : -1;
}

// jb_mp_s: 0x102ED8D0, 0x102E52B0 and 0x102E3B70
int32_t DynEntSv_PointSightTrace(const sightpointtrace_t *clip)
{
    static const float ZERO[3] = {};
    if (!cm)
        return 0;
    trace_point start;
    trace_point end;
    make_points(clip->extents, 0.0f, &start, &end); // like the DLL; the fraction is not used
    auto visitBrush = [&](uint32_t id) {
        const DynEntityColl *coll = DynEnt_GetEntityColl(DYNENT_COLL_SERVER_BRUSH, id);
        if (!(coll->contents & (int32_t)clip->contentmask) || CM_TraceBox(&clip->extents, coll->linkMins, coll->linkMaxs, 1.0f))
            return true;
        const GfxPlacement &pose = pose_of(DYNENT_COLL_SERVER_BRUSH, id);
        float axis[3][3];
        to_axis(pose, axis);
        trace_t trace{};
        trace.fraction = 1.0f;
        CM_TransformedBoxTraceRotated(&trace, clip->extents.start, clip->extents.end, ZERO, ZERO, DynEnt_GetEntityDef(id, DYNENT_DRAW_BRUSH)->brushModel,
                                      clip->contentmask, pose.origin, axis);
        return trace.fraction == 1.0f;
    };
    auto visitModel = [&](uint32_t id) {
        const DynEntityDef *def = DynEnt_GetEntityDef(id, DYNENT_DRAW_MODEL);
        if (!clip->locational || !(DynEnt_GetContents(def) & clip->contentmask))
            return true;
        const GfxPlacement &pose = pose_of(DYNENT_COLL_SERVER_MODEL, id);
        float mins[3];
        float maxs[3];
        sphere_bounds(def, pose.origin, mins, maxs);
        if (CM_TraceBox(&clip->extents, mins, maxs, 1.0f))
            return true;
        XModelTrace trace{};
        trace.fraction = 1.0f;
        bool hitFirstBone;
        trace_model(def, pose, clip->extents, clip->contentmask, &trace, &hitFirstBone);
        return !hitFirstBone || trace.fraction == 1.0f;
    };
    auto getFraction = [] { return FLT_MAX; };
    if (!trace_line_r(DYNENT_COLL_SERVER_BRUSH, 1, start, end, (int32_t)clip->contentmask, visitBrush, getFraction))
        return -1;
    return trace_line_r(DYNENT_COLL_SERVER_MODEL, 1, start, end, (int32_t)clip->contentmask, visitModel, getFraction) ? 0 : -1;
}

// ---- in a box ----

struct area_query
{
    DynEntityCollType collType;
    const float *mins;
    const float *maxs;
    int32_t contents;
    uint16_t *list;
    int32_t count;
    int32_t maxCount;
};

static bool boxes_touch(const float *mins1, const float *maxs1, const float *mins2, const float *maxs2)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        if (mins1[i] > maxs2[i] || mins2[i] > maxs1[i])
            return false;
    }
    return true;
}

// jb_mp_s: 0x102E95E0, 0x102EDA40 and 0x102E47F0
static void area_entities_r(area_query &query, uint16_t sectorIndex)
{
    while (sectorIndex)
    {
        const DynEntityCollSector &sector = s_collWorlds[query.collType].sectors[sectorIndex];
        if (!(sector.contents & query.contents))
            return;
        const bool roomLeft = visit_entities(query.collType, sector, [&query](uint32_t id) {
            const DynEntityColl *coll = DynEnt_GetEntityColl(query.collType, id);
            if (!(coll->contents & query.contents))
                return true;
            float mins[3];
            float maxs[3];
            memcpy(mins, coll->linkMins, sizeof(mins));
            memcpy(maxs, coll->linkMaxs, sizeof(maxs));
            // The server looks at where the entity is, not at where it was linked.
            if (is_server(query.collType))
                sphere_bounds(DynEnt_GetEntityDef(id, draw_type_of(query.collType)), pose_of(query.collType, id).origin, mins, maxs);
            if (!boxes_touch(mins, maxs, query.mins, query.maxs))
                return true;
            if (query.count == query.maxCount)
            {
                if (dynEntHooks.warning)
                    dynEntHooks.warning(is_server(query.collType) ? "DynEntSv_AreaEntities_r: Hit max count!\n"
                                                                  : "DynEntCl_AreaEntities_r: Hit max count!\n");
                return false;
            }
            query.list[query.count++] = (uint16_t)id;
            return true;
        });
        if (!roomLeft)
            return;
        const bool front = query.maxs[sector.axis] > sector.dist;
        const bool back = sector.dist > query.mins[sector.axis];
        if (front && back)
            area_entities_r(query, sector.child[0]);
        sectorIndex = back ? sector.child[1] : front ? sector.child[0] : (uint16_t)0;
    }
}

static int32_t area_entities(DynEntityCollType collType, const float *mins, const float *maxs, int32_t contents, uint16_t *list, int32_t maxCount)
{
    if (!cm)
        return 0;
    area_query query = {collType, mins, maxs, contents, list, 0, maxCount};
    area_entities_r(query, 1);
    return query.count;
}

// jb_mp_s: 0x102E99E0
int32_t DynEntCl_AreaEntities(DynEntityDrawType drawType, const float *mins, const float *maxs, int32_t contents, uint16_t *list, int32_t maxCount)
{
    return area_entities(drawType == DYNENT_DRAW_BRUSH ? DYNENT_COLL_CLIENT_BRUSH : DYNENT_COLL_CLIENT_MODEL, mins, maxs, contents, list, maxCount);
}

// jb_mp_s: 0x102EDBE0
int32_t DynEntSv_AreaEntities(DynEntityDrawType drawType, const float *mins, const float *maxs, int32_t contents, uint16_t *list, int32_t maxCount)
{
    return area_entities(drawType == DYNENT_DRAW_BRUSH ? DYNENT_COLL_SERVER_BRUSH : DYNENT_COLL_SERVER_MODEL, mins, maxs, contents, list, maxCount);
}

} // namespace qos
