// Traces against the world as the client sees it: the map, the entities of the last snapshot and the loose objects.
// cgame/cg_world.cpp of the original.

#include "cg_connect.h"
#include "cg_local.h"
#include "cg_math.h"

#include <DynEntity/dynentity.h>
#include <qcommon/cm_public.h>
#include <qcommon/cm_surfaceflags.h>
#include <qcommon/cm_world.h>
#include <xanim/dobj.h>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace qos
{

using namespace bg_math;

// Which entities a trace can hit. The DLL has a tree of them; here the snapshot's list is gone through. An entity comes
// in at the end of the frame in which it appears, so the player's own movement in that frame goes through it.
static bool s_isLinked[MAX_GENTITIES];

// jb_mp_s: 0x1027F550
void CG_ClearEntityWorld()
{
    std::fill(std::begin(s_isLinked), std::end(s_isLinked), false);
}

// jb_mp_s: 0x1027F000
void CG_UnlinkEntity(int32_t entnum)
{
    s_isLinked[entnum] = false;
}

// jb_mp_s: 0x10424A30, 0x104244B0
void CG_LinkEntity(const centity_t *cent, bool moved)
{
    const int32_t entnum = cent->nextState.number;
    if (!s_isLinked[entnum] || moved)
        s_isLinked[entnum] = cent->nextState.solid || CG_GetClientDObj(entnum);
}

constexpr uint32_t EF_NOT_SOLID = 0x1; // my name; for lines only of a brush model

// jb_mp_s: 0x10424B90
static uint32_t CG_GetEntityContents(const entityState_t &s)
{
    if (s.solid == SOLID_BMODEL)
        return CM_ContentsOfModel((uint32_t)s.index);
    return s.eType == ET_PLAYER ? 0x2000000u : 1u;
}

// The box of the entity itself, and one in the world that it cannot leave by turning. jb_mp_s: 0x10424870
static void CG_GetEntityBounds(const centity_t &cent, float *mins, float *maxs, float *absMins, float *absMaxs)
{
    const entityState_t &s = cent.nextState;
    if (s.solid == SOLID_BMODEL)
    {
        CM_ModelBounds((uint32_t)s.index, mins, maxs);
    }
    else
    {
        const int32_t width = s.solid & 0xFF;
        maxs[0] = maxs[1] = (float)(width - 1.0);
        mins[0] = mins[1] = (float)(1.0 - width);
        mins[2] = (float)(1.0 - ((s.solid >> 8 & 0xFF) - 1));
        maxs[2] = (float)((s.solid >> 16 & 0xFF) - 32 - 1.0);
    }
    float radiusSq = 0.0f;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float side = std::fmax(std::fabs(mins[i]), std::fabs(maxs[i]));
        radiusSq += side * side;
    }
    const float radius = std::sqrt(radiusSq);
    for (int32_t i = 0; i < 3; ++i)
    {
        absMins[i] = cent.pose.origin[i] - radius;
        absMaxs[i] = cent.pose.origin[i] + radius;
    }
}

// What moves by scripts and vehicles are hit where their model is; others by their box. jb_mp_s: 0x10424460
static DObj_s *CG_GetTraceModel(const entityState_t &s)
{
    if (s.solid || (s.eType != ET_SCRIPTMOVER && s.eType != ET_HELICOPTER && s.eType != ET_VEHICLE))
        return nullptr;
    return CG_GetClientDObj(s.number);
}

// From 0x10424BF0
static void CG_PointTraceToModel(const moveclip_t &clip, const centity_t &cent, DObj_s *obj, trace_t *results)
{
    const int32_t mask = (int32_t)clip.contentmask;
    if (!DObjHasContents(obj, mask))
        return;
    float absMins[3], absMaxs[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        absMins[i] = cent.pose.origin[i] - obj->radius;
        absMaxs[i] = cent.pose.origin[i] + obj->radius;
    }
    if (CM_TraceBox(&clip.extents, absMins, absMaxs, results->fraction))
        return;
    uint32_t partBits[DOBJ_MAX_PART_BITS]{};
    DObjGeomTracelinePartBits(obj, mask, partBits);
    CG_DObjCalcPose(&cent.pose, obj, partBits);
    // Its bones are in the world, but relative to the view.
    float start[3], end[3];
    Vec3Sub(clip.extents.start, cg.refdef.viewOffset, start);
    Vec3Sub(clip.extents.end, cg.refdef.viewOffset, end);
    DObjTrace_s trace{};
    trace.fraction = results->fraction;
    DObjGeomTraceline(obj, start, end, mask, &trace);
    if (trace.fraction >= results->fraction)
        return;
    results->fraction = trace.fraction;
    results->surfaceFlags = (uint32_t)trace.surfaceflags;
    Vec3Copy(trace.normal, results->normal);
    results->walkable = trace.normal[2] >= 0.7f;
    results->modelIndex = trace.modelIndex;
    results->partName = trace.partName;
    results->partGroup = trace.partGroup;
    results->hitType = TRACE_HITTYPE_ENTITY;
    results->hitId = (uint16_t)cent.nextState.number;
    results->contents = (uint32_t)DObjGetContents(obj);
    results->material = nullptr;
}

// jb_mp_s: 0x10425030, and 0x10424BF0 for lines
static void CG_ClipMoveToEntities(const moveclip_t &clip, bool isLine, bool locational, trace_t *results)
{
    if (!cg.nextSnap)
        return;
    static const float noAngles[3] = {};
    for (int32_t i = 0; i < cg.nextSnap->numEntities && results->fraction != 0.0f; ++i)
    {
        const centity_t &cent = *CG_GetEntity(cg.nextSnap->entities[i].number);
        const entityState_t &s = cent.nextState;
        if (s.number == clip.passEntityNum || !s_isLinked[s.number])
            continue;
        if (DObj_s *const obj = locational ? CG_GetTraceModel(s) : nullptr)
        {
            CG_PointTraceToModel(clip, cent, obj, results);
            continue;
        }
        if (!s.solid || ((!isLine || s.solid == SOLID_BMODEL) && s.lerp.eFlags & EF_NOT_SOLID))
            continue;
        const uint32_t contents = CG_GetEntityContents(s);
        if (!(contents & clip.contentmask))
            continue;
        float mins[3], maxs[3], absMins[3], absMaxs[3];
        CG_GetEntityBounds(cent, mins, maxs, absMins, absMaxs);
        for (int32_t axis = 0; axis < 3; ++axis)
        {
            absMins[axis] += clip.mins[axis];
            absMaxs[axis] += clip.maxs[axis];
        }
        if (CM_TraceBox(&clip.extents, absMins, absMaxs, results->fraction))
            continue;
        const bool isBrushModel = s.solid == SOLID_BMODEL;
        const uint32_t model = isBrushModel ? (uint32_t)s.index : CM_TempBoxModel(mins, maxs, contents);
        const float before = results->fraction;
        CM_TransformedBoxTrace(results, clip.extents.start, clip.extents.end, clip.mins, clip.maxs, model,
            clip.contentmask, cent.pose.origin, isBrushModel ? cent.pose.angles : noAngles);
        if (results->fraction >= before)
            continue;
        results->modelIndex = 0;
        results->partName = 0;
        results->partGroup = 0;
        results->hitType = TRACE_HITTYPE_ENTITY;
        results->hitId = (uint16_t)s.number;
        if (isLine)
        {
            results->contents = contents;
            results->material = nullptr;
        }
    }
}

// jb_mp_s: 0x10425A60. forBullets: with the static models of the map and the shapes of moving models
static void CG_Trace(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
    int32_t passEntityNum, uint32_t contentMask, bool forBullets)
{
    static const float zero[3] = {};
    if (!mins)
        mins = zero;
    if (!maxs)
        maxs = zero;
    *results = {};
    results->fraction = 1.0f;
    CM_BoxTrace(results, start, end, mins, maxs, 0, contentMask);
    const bool hit = results->fraction != 1.0f;
    results->hitType = hit ? TRACE_HITTYPE_ENTITY : TRACE_HITTYPE_NONE;
    results->hitId = hit ? (uint16_t)ENTITYNUM_WORLD : 0;
    if (results->fraction == 0.0f)
        return;
    if (forBullets) // always lines
    {
        CM_PointTraceStaticModels(results, start, end, contentMask);
        if (results->fraction == 0.0f)
            return;
    }

    // The box around its middle
    moveclip_t clip{};
    for (int32_t i = 0; i < 3; ++i)
    {
        const float half = (float)(((double)maxs[i] - mins[i]) * 0.5);
        const float middle = (float)(((double)maxs[i] + mins[i]) * 0.5);
        clip.mins[i] = -half;
        clip.maxs[i] = half;
        clip.outerSize[i] = half + 1.0f;
        clip.extents.start[i] = start[i] + middle;
        clip.extents.end[i] = end[i] + middle;
    }
    CM_CalcTraceExtents(&clip.extents);
    clip.passEntityNum = passEntityNum;
    clip.passOwnerNum = -1;
    clip.contentmask = contentMask;
    const bool isLine = (maxs[0] - mins[0]) + (maxs[1] - mins[1]) + (maxs[2] - mins[2]) == 0.0f;
    CG_ClipMoveToEntities(clip, isLine, isLine && forBullets, results);
    if (results->fraction == 0.0f)
        return;
    if (!isLine)
    {
        DynEntCl_ClipMoveTrace(&clip, results);
        return;
    }
    const IgnoreEntParams ignore = { passEntityNum, -1, true };
    pointtrace_t line{};
    line.extents = clip.extents;
    line.ignoreEntParams = &ignore;
    line.contentmask = contentMask;
    line.locational = forBullets;
    DynEntCl_PointTrace(&line, results);
}

// jb_mp_s: 0x10425ED0
void CG_WorldTrace(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
    int32_t passEntityNum, uint32_t contentMask)
{
    CG_Trace(results, start, mins, maxs, end, passEntityNum, contentMask, false);
}

void CG_BulletTrace(trace_t *results, const float *start, const float *end, int32_t passEntityNum, uint32_t contentMask)
{
    CG_Trace(results, start, nullptr, nullptr, end, passEntityNum, contentMask, true);
}

} // namespace qos
