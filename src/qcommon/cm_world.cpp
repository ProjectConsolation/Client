#include "cm_world.h"

#include <cstring>

namespace qos
{

constexpr int32_t WORLD_SECTOR_COUNT = 1024;
constexpr uint16_t SECTOR_HEAD = 1; // 0 is no sector, and always empty
constexpr float MIN_SECTOR_SIZE = 512.0f;
constexpr int32_t ENTITY_CHANNEL = 16; // of Com_Printf: the server

struct worldSector_t
{
    uint32_t contentsStaticModels; // of all models here and below
    uint32_t contentsEntities;     // the entities' own contents and those of their brush models
    uint16_t entities;             // number + 1 of the first, in rising order
    uint16_t staticModels;
    float dist;
    uint16_t axis;     // 0 or 1
    uint16_t parent;   // the next free one while it is not in use
    uint16_t child[2]; // 0: above dist
};

// jb_mp_s: 0x1195BCF8
struct cm_world_t
{
    float mins[3];
    float maxs[3];
    uint16_t freeHead;
    worldSector_t sectors[WORLD_SECTOR_COUNT];
};

// The part of svEntity_s that belongs here.
struct linkedEntity_t
{
    uint16_t worldSector; // 0: not linked
    uint16_t nextEntityInWorldSector;
    uint32_t linkcontents;
    float linkmin[2];
    float linkmax[2];
};

static cm_world_t cm_world;
static linkedEntity_t s_entities[CM_MAX_ENTITIES];
static CMEntityHooks s_entityHooks;

static const float vec3_origin[3]{};

void CM_SetEntityHooks(const CMEntityHooks &hooks)
{
    s_entityHooks = hooks;
}

static CMEntity CM_GetEntity(int32_t entnum)
{
    CMEntity entity{};
    s_entityHooks.getEntity(entnum, &entity);
    return entity;
}

// ---- sectors ----

// Both lists are kept in the order of the numbers.
// jb_mp_s: 0x101AE8A0
static void CM_AddStaticModelToNode(cStaticModel_t *staticModel, uint16_t nodeIndex)
{
    const uint32_t modelnum = (uint32_t)(staticModel - cm->staticModelList);
    uint16_t *link = &cm_world.sectors[nodeIndex].staticModels;
    while (*link && *link - 1u <= modelnum)
        link = &cm->staticModelList[*link - 1].writable.nextModelInWorldSector;
    staticModel->writable.nextModelInWorldSector = *link;
    *link = (uint16_t)(modelnum + 1);
}

// jb_mp_s: 0x101AE910
static void CM_AddEntityToNode(int32_t entnum, uint16_t nodeIndex)
{
    uint16_t *link = &cm_world.sectors[nodeIndex].entities;
    while (*link && *link - 1 <= entnum)
        link = &s_entities[*link - 1].nextEntityInWorldSector;
    s_entities[entnum].worldSector = nodeIndex;
    s_entities[entnum].nextEntityInWorldSector = *link;
    *link = (uint16_t)(entnum + 1);
}

// jb_mp_s: 0x101AE980
static uint16_t CM_AllocWorldSector(const float *mins, const float *maxs)
{
    const uint16_t nodeIndex = cm_world.freeHead;
    if (!nodeIndex)
        return 0;
    const float size[2] = { maxs[0] - mins[0], maxs[1] - mins[1] };
    const uint16_t axis = size[1] >= size[0];
    if (size[axis] <= MIN_SECTOR_SIZE)
        return 0;
    worldSector_t &node = cm_world.sectors[nodeIndex];
    cm_world.freeHead = node.parent;
    node.axis = axis;
    node.dist = (float)(((double)maxs[axis] + mins[axis]) * 0.5);
    return nodeIndex;
}

// The sector below nodeIndex for something with these bounds, made if needed. 0: it stays where it is.
static uint16_t CM_GetChildSector(uint16_t nodeIndex, const float *linkmin, const float *linkmax, const float *mins,
    const float *maxs)
{
    worldSector_t &node = cm_world.sectors[nodeIndex];
    int32_t side;
    if (linkmin[node.axis] > node.dist)
        side = 0;
    else if (node.dist > linkmax[node.axis])
        side = 1;
    else
        return 0;
    if (!node.child[side])
    {
        // Like the DLL, with the size of nodeIndex itself.
        const uint16_t child = CM_AllocWorldSector(mins, maxs);
        if (!child)
            return 0;
        node.child[side] = child;
        cm_world.sectors[child].parent = nodeIndex;
    }
    return node.child[side];
}

// Moves what fits into one of the children down to it.
// jb_mp_s: 0x101AEA60
static void CM_SortNode(uint16_t nodeIndex, const float *mins, const float *maxs)
{
    worldSector_t &node = cm_world.sectors[nodeIndex];
    for (uint16_t *link = &node.entities; *link;)
    {
        const int32_t entnum = *link - 1;
        linkedEntity_t &entity = s_entities[entnum];
        const uint16_t child = CM_GetChildSector(nodeIndex, entity.linkmin, entity.linkmax, mins, maxs);
        if (!child)
        {
            link = &entity.nextEntityInWorldSector;
            continue;
        }
        *link = entity.nextEntityInWorldSector;
        CM_AddEntityToNode(entnum, child);
        cm_world.sectors[child].contentsEntities |= entity.linkcontents | CM_GetEntity(entnum).contents;
    }
    for (uint16_t *link = &node.staticModels; *link;)
    {
        cStaticModel_t *model = &cm->staticModelList[*link - 1];
        const uint16_t child = CM_GetChildSector(nodeIndex, model->absmin, model->absmax, mins, maxs);
        if (!child)
        {
            link = &model->writable.nextModelInWorldSector;
            continue;
        }
        *link = model->writable.nextModelInWorldSector;
        CM_AddStaticModelToNode(model, child);
        cm_world.sectors[child].contentsStaticModels |= (uint32_t)model->xmodel->contents;
    }
}

// Goes down to the deepest sector there is for the bounds and adds the contents on the way. mins and maxs become
// the size of that sector.
static uint16_t CM_FindSector(const float *absmin, const float *absmax, uint32_t worldSector_t::*contentsField,
    uint32_t contents, float *mins, float *maxs)
{
    mins[0] = cm_world.mins[0];
    mins[1] = cm_world.mins[1];
    maxs[0] = cm_world.maxs[0];
    maxs[1] = cm_world.maxs[1];
    uint16_t nodeIndex = SECTOR_HEAD;
    for (;;)
    {
        worldSector_t &node = cm_world.sectors[nodeIndex];
        node.*contentsField |= contents;
        int32_t side;
        if (absmin[node.axis] > node.dist)
        {
            mins[node.axis] = node.dist;
            side = 0;
        }
        else if (node.dist > absmax[node.axis])
        {
            maxs[node.axis] = node.dist;
            side = 1;
        }
        else
        {
            return nodeIndex;
        }
        if (!node.child[side])
            return nodeIndex;
        nodeIndex = node.child[side];
    }
}

// jb_mp_s: 0x101AF9F0
static void CM_ClearWorld()
{
    memset(&cm_world, 0, sizeof(cm_world));
    // The DLL's server clears these with its other state before it loads a map.
    memset(s_entities, 0, sizeof(s_entities));
    CM_ModelBounds(0, cm_world.mins, cm_world.maxs);
    cm_world.freeHead = SECTOR_HEAD + 1;
    for (int32_t i = SECTOR_HEAD + 1; i < WORLD_SECTOR_COUNT - 1; ++i)
        cm_world.sectors[i].parent = (uint16_t)(i + 1);
    worldSector_t &head = cm_world.sectors[SECTOR_HEAD];
    head.axis = cm_world.maxs[1] - cm_world.mins[1] >= cm_world.maxs[0] - cm_world.mins[0];
    head.dist = (float)(((double)cm_world.maxs[head.axis] + cm_world.mins[head.axis]) * 0.5);
}

// jb_mp_s: 0x101AEF10
static void CM_LinkStaticModel(cStaticModel_t *staticModel)
{
    float mins[2];
    float maxs[2];
    const uint16_t nodeIndex = CM_FindSector(staticModel->absmin, staticModel->absmax,
        &worldSector_t::contentsStaticModels, (uint32_t)staticModel->xmodel->contents, mins, maxs);
    CM_AddStaticModelToNode(staticModel, nodeIndex);
    CM_SortNode(nodeIndex, mins, maxs);
}

// jb_mp_s: 0x101AF7C0 and in SV_SpawnServer, 0x102F6940
void CM_LinkWorld()
{
    CM_ClearWorld();
    for (uint32_t i = 0; i < cm->numStaticModels; ++i)
    {
        if (cm->staticModelList[i].xmodel->contents)
            CM_LinkStaticModel(&cm->staticModelList[i]);
    }
}

// ---- entities in the sectors ----

// jb_mp_s: 0x101AED20
void CM_UnlinkEntity(int32_t entnum)
{
    linkedEntity_t &entity = s_entities[entnum];
    uint16_t nodeIndex = entity.worldSector;
    if (!nodeIndex)
        return;
    entity.worldSector = 0;
    worldSector_t *node = &cm_world.sectors[nodeIndex];
    uint16_t *link = &node->entities;
    while (*link != entnum + 1)
        link = &s_entities[*link - 1].nextEntityInWorldSector;
    *link = entity.nextEntityInWorldSector;

    // Gives back the sectors that are empty now.
    while (!node->entities && !node->staticModels && !node->child[0] && !node->child[1])
    {
        node->contentsEntities = 0;
        const uint16_t parent = node->parent;
        if (!parent)
            break;
        node->parent = cm_world.freeHead;
        cm_world.freeHead = nodeIndex;
        node = &cm_world.sectors[parent];
        node->child[node->child[0] == nodeIndex ? 0 : 1] = 0;
        nodeIndex = parent;
    }
    for (;;)
    {
        uint32_t contents = cm_world.sectors[node->child[0]].contentsEntities
            | cm_world.sectors[node->child[1]].contentsEntities;
        for (uint16_t number = node->entities; number; number = s_entities[number - 1].nextEntityInWorldSector)
            contents |= s_entities[number - 1].linkcontents | CM_GetEntity(number - 1).contents;
        node->contentsEntities = contents;
        if (!node->parent)
            break;
        node = &cm_world.sectors[node->parent];
    }
}

// jb_mp_s: 0x101AF800
void CM_LinkEntity(int32_t entnum, const float *absmin, const float *absmax, uint32_t clipHandle)
{
    const uint32_t linkcontents = CM_ContentsOfModel(clipHandle);
    if (!linkcontents)
    {
        CM_UnlinkEntity(entnum);
        return;
    }
    const uint32_t contents = linkcontents | CM_GetEntity(entnum).contents;
    linkedEntity_t &entity = s_entities[entnum];
    for (;;)
    {
        float mins[2];
        float maxs[2];
        const uint16_t nodeIndex
            = CM_FindSector(absmin, absmax, &worldSector_t::contentsEntities, contents, mins, maxs);
        const bool staysHere = nodeIndex == entity.worldSector && !(entity.linkcontents & ~linkcontents);
        if (entity.worldSector && !staysHere)
        {
            // This can also remove the sector that was just found.
            CM_UnlinkEntity(entnum);
            continue;
        }
        if (!staysHere)
            CM_AddEntityToNode(entnum, nodeIndex);
        entity.linkcontents = linkcontents;
        entity.linkmin[0] = absmin[0];
        entity.linkmin[1] = absmin[1];
        entity.linkmax[0] = absmax[0];
        entity.linkmax[1] = absmax[1];
        // The DLL leaves this out when the entity stays here because it crosses the middle; then nothing moves,
        // unless there was no sector left before.
        CM_SortNode(nodeIndex, mins, maxs);
        return;
    }
}

// jb_mp_s: 0x10426EA0
uint32_t CM_ClipHandleForEntity(const CMEntity &entity)
{
    if (entity.isBrushModel)
        return entity.brushModel;
    return CM_TempBoxModel(entity.mins, entity.maxs, entity.contents);
}

// A box does not turn with the entity.
static const float *CM_GetClipAngles(const CMEntity &entity)
{
    return entity.isBrushModel ? entity.angles : vec3_origin;
}

struct areaParms_t
{
    const float *mins;
    const float *maxs;
    int32_t *list;
    int32_t count;
    int32_t maxcount;
    uint32_t contentmask;
};

// jb_mp_s: 0x101B05F0
static void CM_AreaEntities_r(uint16_t nodeIndex, areaParms_t *ap)
{
    for (;;)
    {
        const worldSector_t &node = cm_world.sectors[nodeIndex];
        if (!(node.contentsEntities & ap->contentmask))
            return;
        for (uint16_t number = node.entities; number; number = s_entities[number - 1].nextEntityInWorldSector)
        {
            const CMEntity entity = CM_GetEntity(number - 1);
            if (!(entity.contents & ap->contentmask))
                continue;
            bool touches = true;
            for (int32_t i = 0; i < 3; ++i)
                touches = touches && entity.absmin[i] <= ap->maxs[i] && ap->mins[i] <= entity.absmax[i];
            if (!touches)
                continue;
            if (ap->count == ap->maxcount)
            {
                CM_DPrint(ENTITY_CHANNEL, "CM_AreaEntities: MAXCOUNT\n");
                return;
            }
            ap->list[ap->count++] = number - 1;
        }
        if (ap->maxs[node.axis] <= node.dist)
        {
            if (ap->mins[node.axis] >= node.dist)
                return;
            nodeIndex = node.child[1];
        }
        else if (node.dist > ap->mins[node.axis])
        {
            CM_AreaEntities_r(node.child[0], ap);
            nodeIndex = node.child[1];
        }
        else
        {
            nodeIndex = node.child[0];
        }
    }
}

// jb_mp_s: 0x101B07D0
int32_t CM_AreaEntities(const float *mins, const float *maxs, int32_t *entityList, int32_t maxcount,
    uint32_t contentmask)
{
    areaParms_t ap{ mins, maxs, entityList, 0, maxcount, contentmask };
    CM_AreaEntities_r(SECTOR_HEAD, &ap);
    return ap.count;
}

// jb_mp_s: 0x10427690
bool CM_EntityContact(const float *start, const float *end, int32_t entnum)
{
    const CMEntity entity = CM_GetEntity(entnum);
    if (!entity.contents)
        return false;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float low = start[i] < end[i] ? start[i] : end[i];
        const float high = start[i] < end[i] ? end[i] : start[i];
        if (entity.absmin[i] > high + 1.0f || low - 1.0f > entity.absmax[i])
            return false;
    }
    return CM_TransformedBoxSightTrace(0, start, end, vec3_origin, vec3_origin, CM_ClipHandleForEntity(entity),
        0xFFFFFFFF, entity.origin, CM_GetClipAngles(entity)) != 0;
}

// ---- lines through the sectors: static models and points ----

// Visits the sectors along the line from start to end, the near ones first. p1 and p2 also hold the fraction.
// visit(node) looks at what is in the sector. isDone() ends the walk.
// jb_mp_s: 0x101AF4E0, 0x101AF000 and 0x101B0A30 are this with their own visit
template <typename Visit, typename IsDone>
static void CM_WalkLine_r(uint16_t nodeIndex, uint32_t worldSector_t::*contentsField, uint32_t contentmask,
    const float *from, const float *p2, const Visit &visit, const IsDone &isDone)
{
    float p1[4] = { from[0], from[1], from[2], from[3] };
    for (;;)
    {
        const worldSector_t &node = cm_world.sectors[nodeIndex];
        if (!(node.*contentsField & contentmask))
            return;
        visit(node);
        const float t1 = p1[node.axis] - node.dist;
        const float t2 = p2[node.axis] - node.dist;
        if ((double)t1 * t2 < 0.0)
        {
            if (isDone(p1[3]))
                return;
            const float frac = (float)((double)t1 / ((double)t1 - t2));
            float mid[4];
            CM_Lerp(p1, p2, frac, mid, 4);
            const int32_t side = t2 >= 0.0f;
            CM_WalkLine_r(node.child[side], contentsField, contentmask, p1, mid, visit, isDone);
            nodeIndex = node.child[1 - side];
            CM_Copy(mid, p1);
            p1[3] = mid[3];
        }
        else
        {
            nodeIndex = node.child[(t2 < t1 ? t2 : t1) < 0.0f ? 1 : 0];
        }
    }
}

// jb_mp_s: 0x101AFC50, 0x101AF4E0
void CM_PointTraceStaticModels(trace_t *trace, const float *start, const float *end, uint32_t contentmask)
{
    TraceExtents extents;
    CM_Copy(start, extents.start);
    CM_Copy(end, extents.end);
    CM_CalcTraceExtents(&extents);
    const auto visit = [&](const worldSector_t &node) {
        for (uint16_t number = node.staticModels; number;)
        {
            const cStaticModel_t &model = cm->staticModelList[number - 1];
            if (((uint32_t)model.xmodel->contents & contentmask)
                && !CM_TraceBox(&extents, model.absmin, model.absmax, trace->fraction))
                CM_TraceStaticModel(&model, trace, extents.start, extents.end, contentmask);
            number = model.writable.nextModelInWorldSector;
        }
    };
    const auto isDone = [&](float fraction) { return fraction >= trace->fraction; };
    const float p1[4] = { start[0], start[1], start[2], 0.0f };
    const float p2[4] = { end[0], end[1], end[2], trace->fraction };
    CM_WalkLine_r(SECTOR_HEAD, &worldSector_t::contentsStaticModels, contentmask, p1, p2, visit, isDone);
}

// jb_mp_s: 0x101AFB40, 0x101AF000
bool CM_PointTraceStaticModelsComplete(const float *start, const float *end, uint32_t contentmask)
{
    TraceExtents extents;
    CM_Copy(start, extents.start);
    CM_Copy(end, extents.end);
    CM_CalcTraceExtents(&extents);
    bool isHit = false;
    const auto visit = [&](const worldSector_t &node) {
        for (uint16_t number = node.staticModels; number && !isHit;)
        {
            const cStaticModel_t &model = cm->staticModelList[number - 1];
            isHit = ((uint32_t)model.xmodel->contents & contentmask)
                && !CM_TraceBox(&extents, model.absmin, model.absmax, 1.0f)
                && !CM_TraceStaticModelComplete(&model, extents.start, extents.end, contentmask);
            number = model.writable.nextModelInWorldSector;
        }
    };
    const auto isDone = [&](float) { return isHit; };
    const float p1[4] = { start[0], start[1], start[2], 0.0f };
    const float p2[4] = { end[0], end[1], end[2], 1.0f };
    CM_WalkLine_r(SECTOR_HEAD, &worldSector_t::contentsStaticModels, contentmask, p1, p2, visit, isDone);
    return !isHit;
}

static bool CM_IsIgnored(const IgnoreEntParams *ignore, int32_t entnum, int32_t ownerNum)
{
    if (!ignore || ignore->baseEntity == ENTITYNUM_NONE)
        return false;
    return (ignore->ignoreSelf && entnum == ignore->baseEntity)
        || (ignore->ignoreParent && entnum == ignore->parentEntity)
        || (ignore->ignoreSiblings && ownerNum == ignore->parentEntity && entnum != ignore->baseEntity)
        || (ignore->ignoreChildren && ownerNum == ignore->baseEntity);
}

// jb_mp_s: 0x10428350
static void CM_PointTraceToEntity(const pointtrace_t *clip, int32_t entnum, trace_t *trace)
{
    const CMEntity entity = CM_GetEntity(entnum);
    if (!(entity.contents & clip->contentmask) || CM_IsIgnored(clip->ignoreEntParams, entnum, entity.ownerNum))
        return;
    if (clip->locational && s_entityHooks.pointTraceToModel && s_entityHooks.pointTraceToModel(clip, entnum, trace))
        return;
    if (!(s_entities[entnum].linkcontents & clip->contentmask)
        || CM_TraceBox(&clip->extents, entity.absmin, entity.absmax, trace->fraction))
        return;
    const float oldFraction = trace->fraction;
    CM_TransformedBoxTrace(trace, clip->extents.start, clip->extents.end, vec3_origin, vec3_origin,
        CM_ClipHandleForEntity(entity), clip->contentmask, entity.origin, CM_GetClipAngles(entity));
    if (trace->fraction >= oldFraction)
        return;
    trace->modelIndex = 0;
    trace->partName = 0;
    trace->partGroup = 0;
    trace->hitType = TRACE_HITTYPE_ENTITY;
    trace->hitId = (uint16_t)entnum;
    trace->contents = entity.contents;
    trace->material = nullptr;
}

// jb_mp_s: 0x101B0A30
void CM_PointTraceToEntities(const pointtrace_t *clip, trace_t *trace)
{
    const auto visit = [&](const worldSector_t &node) {
        for (uint16_t number = node.entities; number; number = s_entities[number - 1].nextEntityInWorldSector)
            CM_PointTraceToEntity(clip, number - 1, trace);
    };
    const auto isDone = [&](float fraction) { return fraction >= trace->fraction; };
    const float *start = clip->extents.start;
    const float *end = clip->extents.end;
    const float p1[4] = { start[0], start[1], start[2], 0.0f };
    const float p2[4] = { end[0], end[1], end[2], trace->fraction };
    CM_WalkLine_r(SECTOR_HEAD, &worldSector_t::contentsEntities, clip->contentmask, p1, p2, visit, isDone);
}

static bool CM_IsPassEntity(const int32_t passEntityNum[2], int32_t entnum, int32_t ownerNum)
{
    for (int32_t i = 0; i < 2; ++i)
    {
        const int32_t pass = passEntityNum[i];
        if (pass != ENTITYNUM_NONE && (entnum == pass || ownerNum == pass))
            return true;
    }
    return false;
}

// jb_mp_s: 0x10427D90
static bool CM_IsPointSightBlocked(const sightpointtrace_t *clip, int32_t entnum)
{
    const CMEntity entity = CM_GetEntity(entnum);
    if (!(entity.contents & clip->contentmask) || CM_IsPassEntity(clip->passEntityNum, entnum, entity.ownerNum))
        return false;
    bool hit = false;
    if (clip->locational && s_entityHooks.pointSightTraceToModel
        && s_entityHooks.pointSightTraceToModel(clip, entnum, &hit))
        return hit;
    return CM_TransformedBoxSightTrace(0, clip->extents.start, clip->extents.end, vec3_origin, vec3_origin,
        CM_ClipHandleForEntity(entity), clip->contentmask, entity.origin, CM_GetClipAngles(entity)) != 0;
}

// The DLL looks at the far sectors before those above them; only whether something is hit comes out.
// jb_mp_s: 0x101B0810
int32_t CM_PointSightTraceToEntities(const sightpointtrace_t *clip)
{
    bool isHit = false;
    const auto visit = [&](const worldSector_t &node) {
        for (uint16_t number = node.entities; number && !isHit; number = s_entities[number - 1].nextEntityInWorldSector)
            isHit = CM_IsPointSightBlocked(clip, number - 1);
    };
    const auto isDone = [&](float) { return isHit; };
    const float *start = clip->extents.start;
    const float *end = clip->extents.end;
    const float p1[4] = { start[0], start[1], start[2], 0.0f };
    const float p2[4] = { end[0], end[1], end[2], 1.0f };
    CM_WalkLine_r(SECTOR_HEAD, &worldSector_t::contentsEntities, clip->contentmask, p1, p2, visit, isDone);
    return isHit ? -1 : 0;
}

// ---- boxes through the sectors ----

// The box around its middle, and one unit more for the sectors, as SV_Trace does it.
template <typename Clip>
static void CM_SetupClip(Clip *clip, const float *start, const float *end, const float *mins, const float *maxs)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        const float half = (maxs[i] - mins[i]) * 0.5f;
        const float offset = (float)(((double)mins[i] + maxs[i]) * 0.5);
        clip->mins[i] = -half;
        clip->maxs[i] = half;
        clip->outerSize[i] = half + 1.0f;
        clip->extents.start[i] = start[i] + offset;
        clip->extents.end[i] = end[i] + offset;
    }
    CM_CalcTraceExtents(&clip->extents);
}

// jb_mp_s: in SV_Trace, 0x10429110
void CM_SetupMoveClip(moveclip_t *clip, const float *start, const float *end, const float *mins, const float *maxs,
    int32_t passEntityNum, int32_t passOwnerNum, uint32_t contentmask)
{
    CM_SetupClip(clip, start, end, mins, maxs);
    clip->passEntityNum = passEntityNum;
    clip->passOwnerNum = passOwnerNum;
    clip->contentmask = contentmask;
}

// jb_mp_s: in 0x10428A90
void CM_SetupSightClip(sightclip_t *clip, const float *start, const float *end, const float *mins, const float *maxs,
    int32_t passEntityNum0, int32_t passEntityNum1, uint32_t contentmask)
{
    CM_SetupClip(clip, start, end, mins, maxs);
    clip->passEntityNum[0] = passEntityNum0;
    clip->passEntityNum[1] = passEntityNum1;
    clip->contentmask = contentmask;
}

// Like CM_WalkLine_r for a box: near the middle of a sector it goes through both halves.
template <typename Visit, typename IsDone>
static void CM_WalkBox_r(uint16_t nodeIndex, uint32_t contentmask, const float *outerSize, const float *from,
    const float *p2, const Visit &visit, const IsDone &isDone)
{
    float p1[4] = { from[0], from[1], from[2], from[3] };
    for (;;)
    {
        const worldSector_t &node = cm_world.sectors[nodeIndex];
        if (!(node.contentsEntities & contentmask))
            return;
        visit(node);
        const float t1 = p1[node.axis] - node.dist;
        const float t2 = p2[node.axis] - node.dist;
        const float offset = outerSize[node.axis];
        if ((t1 < t2 ? t1 : t2) >= offset)
        {
            nodeIndex = node.child[0];
            continue;
        }
        if ((t1 < t2 ? t2 : t1) <= -offset)
        {
            nodeIndex = node.child[1];
            continue;
        }
        if (isDone(p1[3]))
            return;
        const TraceSplit split = CM_SplitTrace(t1, t2, offset, 0.0);
        float mid[4];
        CM_Lerp(p1, p2, split.nearFrac, mid, 4);
        CM_WalkBox_r(node.child[split.nearSide], contentmask, outerSize, p1, mid, visit, isDone);
        CM_Lerp(p1, p2, split.farFrac, p1, 4);
        nodeIndex = node.child[1 - split.nearSide];
    }
}

// jb_mp_s: 0x10427940
static void CM_ClipMoveToEntity(const moveclip_t *clip, int32_t entnum, trace_t *trace)
{
    const CMEntity entity = CM_GetEntity(entnum);
    if (!(entity.contents & clip->contentmask))
        return;
    if (clip->passEntityNum != ENTITYNUM_NONE
        && (entnum == clip->passEntityNum || entity.ownerNum == clip->passEntityNum
            || entity.ownerNum == clip->passOwnerNum))
        return;
    float absmin[3];
    float absmax[3];
    CM_Add(entity.absmin, clip->mins, absmin);
    CM_Add(entity.absmax, clip->maxs, absmax);
    if (CM_TraceBox(&clip->extents, absmin, absmax, trace->fraction))
        return;
    if (!entity.isBrushModel && entity.isVehicle)
        return;
    const float oldFraction = trace->fraction;
    CM_TransformedBoxTrace(trace, clip->extents.start, clip->extents.end, clip->mins, clip->maxs,
        CM_ClipHandleForEntity(entity), clip->contentmask, entity.origin, CM_GetClipAngles(entity));
    if (trace->fraction < oldFraction)
    {
        trace->hitType = TRACE_HITTYPE_ENTITY;
        trace->hitId = (uint16_t)entnum;
    }
}

// jb_mp_s: 0x101B0580, 0x101B0140
void CM_ClipMoveToEntities(const moveclip_t *clip, trace_t *trace)
{
    const auto visit = [&](const worldSector_t &node) {
        for (uint16_t number = node.entities; number; number = s_entities[number - 1].nextEntityInWorldSector)
        {
            if (s_entities[number - 1].linkcontents & clip->contentmask)
                CM_ClipMoveToEntity(clip, number - 1, trace);
        }
    };
    const auto isDone = [&](float fraction) { return fraction >= trace->fraction; };
    const float *start = clip->extents.start;
    const float *end = clip->extents.end;
    const float p1[4] = { start[0], start[1], start[2], 0.0f };
    const float p2[4] = { end[0], end[1], end[2], trace->fraction };
    CM_WalkBox_r(SECTOR_HEAD, clip->contentmask, clip->outerSize, p1, p2, visit, isDone);
}

// jb_mp_s: 0x10427880
static bool CM_IsSightBlocked(const sightclip_t *clip, int32_t entnum)
{
    const CMEntity entity = CM_GetEntity(entnum);
    if (!(entity.contents & clip->contentmask) || CM_IsPassEntity(clip->passEntityNum, entnum, entity.ownerNum))
        return false;
    return CM_TransformedBoxSightTrace(0, clip->extents.start, clip->extents.end, clip->mins, clip->maxs,
        CM_ClipHandleForEntity(entity), clip->contentmask, entity.origin, CM_GetClipAngles(entity)) != 0;
}

// jb_mp_s: 0x101AFDB0
int32_t CM_ClipSightTraceToEntities(const sightclip_t *clip)
{
    bool isHit = false;
    const auto visit = [&](const worldSector_t &node) {
        for (uint16_t number = node.entities; number && !isHit; number = s_entities[number - 1].nextEntityInWorldSector)
            isHit = CM_IsSightBlocked(clip, number - 1);
    };
    const auto isDone = [&](float) { return isHit; };
    const float *start = clip->extents.start;
    const float *end = clip->extents.end;
    const float p1[4] = { start[0], start[1], start[2], 0.0f };
    const float p2[4] = { end[0], end[1], end[2], 1.0f };
    CM_WalkBox_r(SECTOR_HEAD, clip->contentmask, clip->outerSize, p1, p2, visit, isDone);
    return isHit ? -1 : 0;
}

// ---- visibility ----

// jb_mp_s: in SV_LinkEntity, 0x10426ED0
bool CM_FindEntityClusters(const float *absmin, const float *absmax, CMEntityClusters *clusters)
{
    constexpr int32_t MAX_ENTITY_LEAFS = 128;
    uint16_t leafs[MAX_ENTITY_LEAFS];
    int32_t lastLeaf;
    clusters->count = 0;
    clusters->lastCluster = 0;
    const int32_t leafCount = CM_BoxLeafnums(absmin, absmax, leafs, MAX_ENTITY_LEAFS, &lastLeaf);
    if (!leafCount)
        return false;
    for (int32_t i = 0; i < leafCount; ++i)
    {
        const int32_t cluster = CM_LeafCluster(leafs[i]);
        if (cluster == -1)
            continue;
        clusters->clusters[clusters->count++] = cluster;
        if (clusters->count == CMEntityClusters::MAX_CLUSTERS)
        {
            clusters->lastCluster = CM_LeafCluster(lastLeaf);
            break;
        }
    }
    return true;
}

// jb_mp_s: in 0x102F1610
bool CM_IsBoxInPVS(const float *absmin, const float *absmax, const uint8_t *pvs)
{
    constexpr int32_t MAX_ENTITY_LEAFS = 128;
    uint16_t leafs[MAX_ENTITY_LEAFS];
    int32_t lastLeaf;
    const int32_t leafCount = CM_BoxLeafnums(absmin, absmax, leafs, MAX_ENTITY_LEAFS, &lastLeaf);
    for (int32_t i = 0; i < leafCount; ++i)
    {
        const int32_t cluster = CM_LeafCluster(leafs[i]);
        if (cluster != -1 && (pvs[cluster >> 3] >> (cluster & 7)) & 1)
            return true;
    }
    return false;
}

// jb_mp_s: in 0x102F46F0
bool CM_IsVisibleFromPoint(const float *point, const CMEntityClusters &clusters)
{
    if (!clusters.count)
        return false;
    const uint8_t *pvs = CM_ClusterPVS(CM_LeafCluster(CM_PointLeafnum(point)));
    const auto isVisible = [pvs](int32_t cluster) { return (pvs[cluster >> 3] >> (cluster & 7)) & 1; };
    for (int32_t i = 0; i < clusters.count; ++i)
    {
        if (isVisible(clusters.clusters[i]))
            return true;
    }
    if (!clusters.lastCluster)
        return false;
    // The rest of the clusters, from the last in the list on. As in the DLL, none visible at all counts as visible,
    // and only the last one visible as not.
    int32_t cluster = clusters.clusters[clusters.count - 1];
    while (cluster <= clusters.lastCluster && !isVisible(cluster))
        ++cluster;
    return cluster != clusters.lastCluster;
}

} // namespace qos
