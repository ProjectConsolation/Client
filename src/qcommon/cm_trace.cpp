// Traces, sight traces and position tests: the box model, the brushes and the way through the tree of the map.
// The triangles are in cm_mesh.cpp.

#include "cm_local.h"

#include <cstddef>

namespace qos
{

// ---- brushes ----

// The distance of a brush side from the centre of the capsule when the two touch.
static float CM_SideDistance(const traceWork_t *tw, const cplane_s &plane)
{
    return (float)((double)fabsf(tw->offsetZ * plane.normal[2]) + plane.dist + tw->radius);
}

// jb_mp_s: 0x103E80C0
static void CM_TraceThroughBrush(const traceWork_t *tw, const cbrush_t *brush, trace_t *trace)
{
    float enterFrac = 0.0f;
    float leaveFrac = trace->fraction;
    bool allsolid = true;
    bool hasLeadSide = false;
    float leadNormal[3]{};
    uint32_t leadMaterial = 0;

    float sign = -1.0f;
    for (int32_t index = 0; index < 2; ++index)
    {
        const float *bounds = index ? brush->maxs : brush->mins;
        for (int32_t i = 0; i < 3; ++i)
        {
            const float d1 = (float)(((double)tw->extents.start[i] - bounds[i]) * sign - tw->radiusOffset[i]);
            const float d2 = (float)(((double)tw->extents.end[i] - bounds[i]) * sign - tw->radiusOffset[i]);
            if (d1 > 0.0f)
            {
                // Outside of this side, and not getting nearer to it, or not near enough.
                if (d2 >= (d1 > 0.125f ? 0.125f : d1))
                    return;
                const float frac = (float)((d1 - SURFACE_CLIP_EPSILON) * tw->extents.invDelta[i] * sign);
                if (frac >= leaveFrac)
                    return;
                if (d2 > 0.0f)
                    allsolid = false;
                if (frac > enterFrac)
                    enterFrac = frac;
                else if (hasLeadSide)
                    continue;
                hasLeadSide = true;
                leadNormal[0] = leadNormal[1] = leadNormal[2] = 0.0f;
                leadNormal[i] = sign;
                leadMaterial = (uint32_t)brush->axialMaterialNum[index][i];
            }
            else if (d2 > 0.0f)
            {
                const float frac = (float)((double)tw->extents.invDelta[i] * d1 * sign);
                if (frac <= enterFrac)
                    return;
                allsolid = false;
                if (frac < leaveFrac)
                    leaveFrac = frac;
            }
        }
        sign = 1.0f;
    }

    for (uint32_t i = 0; i < brush->numsides; ++i)
    {
        const cbrushside_t &side = brush->sides[i];
        const cplane_s &plane = *side.plane;
        const float dist = CM_SideDistance(tw, plane);
        const float d1 = CM_Dot(tw->extents.start, plane.normal) - dist;
        const float d2 = CM_Dot(tw->extents.end, plane.normal) - dist;
        const float delta = d1 - d2;
        if (d1 > 0.0f)
        {
            if (d2 >= (d1 > 0.125f ? 0.125f : d1))
                return;
            if (d2 > 0.0f)
                allsolid = false;
            const float f = (float)(d1 - SURFACE_CLIP_EPSILON);
            if (f > (double)delta * enterFrac)
            {
                enterFrac = f / delta;
                if (enterFrac >= leaveFrac)
                    return;
            }
            else if (hasLeadSide)
            {
                continue;
            }
            hasLeadSide = true;
            CM_Copy(plane.normal, leadNormal);
            leadMaterial = side.materialNum;
        }
        else if (d2 > 0.0f)
        {
            if (d1 > (double)delta * leaveFrac)
            {
                leaveFrac = d1 / delta;
                if (leaveFrac <= enterFrac)
                    return;
            }
            allsolid = false;
        }
    }

    trace->contents = (uint32_t)brush->contents;
    if (hasLeadSide)
    {
        const dmaterial_t &material = cm->materials[leadMaterial];
        trace->fraction = enterFrac;
        CM_Copy(leadNormal, trace->normal);
        trace->surfaceFlags = (uint32_t)material.surfaceFlags;
        trace->material = material.material;
        trace->walkable = false;
        return;
    }
    trace->startsolid = true;
    if (allsolid)
    {
        trace->allsolid = true;
        trace->fraction = 0.0f;
        trace->surfaceFlags = SURF_NONE;
    }
}

// jb_mp_s: 0x103E74C0
static int32_t CM_SightTraceThroughBrush(const traceWork_t *tw, const cbrush_t *brush)
{
    float enterFrac = 0.0f;
    float leaveFrac = 1.0f;
    float sign = -1.0f;
    for (const float *bounds : { brush->mins, brush->maxs })
    {
        for (int32_t i = 0; i < 3; ++i)
        {
            const float d1 = (float)(((double)tw->extents.start[i] - bounds[i]) * sign - tw->radiusOffset[i]);
            const float d2 = (float)(((double)tw->extents.end[i] - bounds[i]) * sign - tw->radiusOffset[i]);
            const float frac = (float)((double)tw->extents.invDelta[i] * d1 * sign);
            if (d1 > 0.0f)
            {
                if (d2 > 0.0f || frac >= leaveFrac)
                    return 0;
                if (frac > enterFrac)
                    enterFrac = frac;
            }
            else if (d2 > 0.0f)
            {
                if (frac <= enterFrac)
                    return 0;
                if (frac < leaveFrac)
                    leaveFrac = frac;
            }
        }
        sign = 1.0f;
    }
    for (uint32_t i = 0; i < brush->numsides; ++i)
    {
        const cplane_s &plane = *brush->sides[i].plane;
        const float dist = CM_SideDistance(tw, plane);
        const float d1 = CM_Dot(tw->extents.start, plane.normal) - dist;
        const float d2 = CM_Dot(tw->extents.end, plane.normal) - dist;
        const float delta = d1 - d2;
        if (d1 > 0.0f)
        {
            if (d2 > 0.0f)
                return 0;
            if (d1 > (double)delta * enterFrac)
            {
                enterFrac = d1 / delta;
                if (enterFrac >= leaveFrac)
                    return 0;
            }
        }
        else if (d2 > 0.0f && d1 > (double)delta * leaveFrac)
        {
            leaveFrac = d1 / delta;
            if (leaveFrac <= enterFrac)
                return 0;
        }
    }
    return (int32_t)(brush - cm->brushes) + 1;
}

// jb_mp_s: 0x103E89E0
static void CM_TestBoxInBrush(const traceWork_t *tw, const cbrush_t *brush, trace_t *trace)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        if (tw->bounds[0][i] >= brush->maxs[i] || brush->mins[i] >= tw->bounds[1][i])
            return;
    }
    for (uint32_t i = 0; i < brush->numsides; ++i)
    {
        const cplane_s &plane = *brush->sides[i].plane;
        if (CM_Dot(tw->extents.start, plane.normal) - CM_SideDistance(tw, plane) > 0.0f)
            return;
    }
    trace->startsolid = true;
    trace->allsolid = true;
    trace->fraction = 0.0f;
    trace->contents = (uint32_t)brush->contents;
    trace->surfaceFlags = SURF_NONE;
}

// ---- the box model: capsule against capsule ----

// The box model as a capsule. The centres of its spheres are halfHeight above and below the middle.
struct StationaryCapsule
{
    float center[3];
    float radius;
    float halfHeight;
    float top[3];
    float bottom[3];
};

static StationaryCapsule CM_GetBoxCapsule(const traceWork_t *tw)
{
    const cmodel_t &model = *tw->threadInfo.box_model;
    StationaryCapsule capsule;
    for (int32_t i = 0; i < 3; ++i)
        capsule.center[i] = (float)(((double)model.mins[i] + model.maxs[i]) * 0.5);
    const float halfWidth = model.maxs[0] - capsule.center[0];
    const float height = model.maxs[2] - capsule.center[2];
    capsule.radius = halfWidth > height ? height : halfWidth;
    capsule.halfHeight = height - capsule.radius;
    CM_Copy(capsule.center, capsule.top);
    CM_Copy(capsule.center, capsule.bottom);
    capsule.top[2] += capsule.halfHeight;
    capsule.bottom[2] -= capsule.halfHeight;
    return capsule;
}

// The centres of the spheres of the moving capsule.
struct MovingCapsule
{
    float startTop[3];
    float startBottom[3];
    float endTop[3];
    float endBottom[3];
};

static MovingCapsule CM_GetMovingCapsule(const traceWork_t *tw)
{
    MovingCapsule capsule;
    CM_Copy(tw->extents.start, capsule.startTop);
    CM_Copy(tw->extents.start, capsule.startBottom);
    CM_Copy(tw->extents.end, capsule.endTop);
    CM_Copy(tw->extents.end, capsule.endBottom);
    capsule.startTop[2] += tw->offsetZ;
    capsule.startBottom[2] -= tw->offsetZ;
    capsule.endTop[2] += tw->offsetZ;
    capsule.endBottom[2] -= tw->offsetZ;
    return capsule;
}

static bool CM_IsBoxModelNear(const traceWork_t *tw)
{
    const cmodel_t &model = *tw->threadInfo.box_model;
    for (int32_t i = 0; i < 3; ++i)
    {
        if (tw->bounds[0][i] > model.maxs[i] + 1.0f || tw->bounds[1][i] < model.mins[i] - 1.0f)
            return false;
    }
    return true;
}

static void CM_SetBoxModelHit(const traceWork_t *tw, trace_t *trace)
{
    trace->contents = (uint32_t)tw->threadInfo.box_brush->contents;
    trace->surfaceFlags = SURF_NONE;
    trace->walkable = false;
}

// true: missed.
// jb_mp_s: 0x103E7CD0
static bool CM_TraceSphereThroughSphere(const traceWork_t *tw, const float *start, const float *end,
    const float *stationary, float radius, trace_t *trace)
{
    float delta[3];
    CM_Sub(start, stationary, delta);
    const double totalRadius = (double)radius + tw->radius;
    const float radiusSq = (float)(totalRadius * totalRadius);
    const float distanceSq = CM_LengthSq(delta);
    const float c = distanceSq - radiusSq;
    if (c <= 0.0f)
    {
        trace->fraction = 0.0f;
        trace->startsolid = true;
        CM_NormalizeTo(delta, trace->normal);
        CM_SetBoxModelHit(tw, trace);
        CM_Sub(end, stationary, delta);
        if (CM_LengthSq(delta) <= radiusSq)
            trace->allsolid = true;
        return false;
    }
    const float b = CM_Dot(tw->delta, delta);
    if (b >= 0.0f)
        return true;
    const double a = tw->deltaLenSq;
    const float discriminant = (float)((double)b * b - a * c);
    if (discriminant < 0.0f)
        return true;
    float normal[3];
    const float distance = CM_NormalizeTo(delta, normal);
    const float entry = (float)((-(double)b - sqrtf(discriminant)) / a + distance * SURFACE_CLIP_EPSILON / b);
    if (entry >= trace->fraction)
        return true;
    trace->fraction = entry > 0.0f ? entry : 0.0f;
    CM_Copy(normal, trace->normal);
    CM_SetBoxModelHit(tw, trace);
    return false;
}

// true: missed.
// jb_mp_s: 0x103E7860
static bool CM_TraceCylinderThroughCylinder(const traceWork_t *tw, const StationaryCapsule &capsule, trace_t *trace)
{
    const float totalHeight = (float)((double)tw->size[2] - tw->radius + capsule.halfHeight);
    const float delta[3] = { tw->extents.start[0] - capsule.center[0], tw->extents.start[1] - capsule.center[1], 0.0f };
    const float startHeight = tw->extents.start[2] - capsule.center[2];
    const double totalRadius = (double)capsule.radius + tw->radius;
    const float c = CM_LengthSq(delta) - (float)(totalRadius * totalRadius);
    if (c <= 0.0f)
    {
        if (fabsf(startHeight) > totalHeight)
            return true;
        trace->fraction = 0.0f;
        trace->startsolid = true;
        CM_NormalizeTo(delta, trace->normal);
        CM_SetBoxModelHit(tw, trace);
        if (fabsf(tw->extents.end[2] - capsule.center[2]) <= totalHeight)
            trace->allsolid = true;
        return false;
    }
    const float b = (float)((double)tw->delta[1] * delta[1] + (double)tw->delta[0] * delta[0]);
    if (b >= 0.0f)
        return true;
    const float a = (float)((double)tw->delta[1] * tw->delta[1] + (double)tw->delta[0] * tw->delta[0]);
    const float discriminant = (float)((double)b * b - (double)a * c);
    if (discriminant < 0.0f)
        return true;
    float normal[3];
    const float epsilon = (float)(CM_NormalizeTo(delta, normal) * SURFACE_CLIP_EPSILON / b);
    const float entry = (float)((-(double)b - sqrtf(discriminant)) / a + epsilon);
    if (entry >= trace->fraction)
        return true;
    const float hitHeight = (float)(((double)entry - epsilon) * tw->delta[2] + startHeight);
    if (fabsf(hitHeight) > totalHeight)
        return true;
    trace->fraction = entry > 0.0f ? entry : 0.0f;
    CM_Copy(normal, trace->normal);
    CM_SetBoxModelHit(tw, trace);
    return false;
}

// jb_mp_s: 0x103E93B0
static void CM_TraceCapsuleThroughCapsule(const traceWork_t *tw, trace_t *trace)
{
    if (!CM_IsBoxModelNear(tw))
        return;
    const MovingCapsule move = CM_GetMovingCapsule(tw);
    const StationaryCapsule box = CM_GetBoxCapsule(tw);
    if (move.startBottom[2] > box.top[2])
    {
        if (!CM_TraceSphereThroughSphere(tw, move.startBottom, move.endBottom, box.top, box.radius, trace)
            || tw->delta[2] >= 0.0f)
            return;
    }
    else if (box.bottom[2] > move.startTop[2])
    {
        if (!CM_TraceSphereThroughSphere(tw, move.startTop, move.endTop, box.bottom, box.radius, trace)
            || tw->delta[2] <= 0.0f)
            return;
    }
    if (!CM_TraceCylinderThroughCylinder(tw, box, trace))
        return;
    if (move.endBottom[2] > box.top[2])
    {
        if (box.top[2] >= move.startBottom[2])
            CM_TraceSphereThroughSphere(tw, move.startBottom, move.endBottom, box.top, box.radius, trace);
    }
    else if (box.bottom[2] > move.endTop[2] && move.startTop[2] >= box.bottom[2])
    {
        CM_TraceSphereThroughSphere(tw, move.startTop, move.endTop, box.bottom, box.radius, trace);
    }
}

// true: missed. The DLL's epsilon is b * 0.125 / distance here, and not distance * 0.125 / b as in the full trace.
// jb_mp_s: 0x103E72F0
static bool CM_SightTraceSphereThroughSphere(const traceWork_t *tw, const float *start, const float *stationary,
    float radius, const trace_t *trace)
{
    float delta[3];
    CM_Sub(start, stationary, delta);
    const double totalRadius = (double)radius + tw->radius;
    const float distanceSq = CM_LengthSq(delta);
    const float c = distanceSq - (float)(totalRadius * totalRadius);
    if (c <= 0.0f)
        return false;
    const float b = CM_Dot(tw->delta, delta);
    if (b >= 0.0f)
        return true;
    const double a = tw->deltaLenSq;
    const float discriminant = (float)((double)b * b - a * c);
    if (discriminant < 0.0f)
        return true;
    const float entry = (float)((-(double)b - sqrtf(discriminant)) / a + b * SURFACE_CLIP_EPSILON / sqrtf(distanceSq));
    return entry >= trace->fraction;
}

// true: missed.
// jb_mp_s: 0x103E7090
static bool CM_SightTraceCylinderThroughCylinder(const traceWork_t *tw, const StationaryCapsule &capsule,
    const trace_t *trace)
{
    const float totalHeight = (float)((double)tw->size[2] - tw->radius + capsule.halfHeight);
    const float delta[3] = { tw->extents.start[0] - capsule.center[0], tw->extents.start[1] - capsule.center[1], 0.0f };
    float height = tw->extents.start[2] - capsule.center[2];
    const double totalRadius = (double)capsule.radius + tw->radius;
    const float distanceSq = CM_LengthSq(delta);
    const float c = distanceSq - (float)(totalRadius * totalRadius);
    if (c > 0.0f)
    {
        const float b = (float)((double)tw->delta[1] * delta[1] + (double)tw->delta[0] * delta[0]);
        if (b >= 0.0f)
            return true;
        const float a = (float)((double)tw->delta[0] * tw->delta[0] + (double)tw->delta[1] * tw->delta[1]);
        const float discriminant = (float)((double)b * b - (double)a * c);
        if (discriminant < 0.0f)
            return true;
        const float epsilon = (float)(b * SURFACE_CLIP_EPSILON / sqrtf(distanceSq));
        const float entry = (float)((-(double)b - sqrtf(discriminant)) / a + epsilon);
        if (entry >= trace->fraction)
            return true;
        height = (float)(((double)entry - epsilon) * tw->delta[2] + height);
    }
    return fabsf(height) > totalHeight;
}

// jb_mp_s: 0x103E8C20
static int32_t CM_SightTraceCapsuleThroughCapsule(const traceWork_t *tw, const trace_t *trace)
{
    if (!CM_IsBoxModelNear(tw))
        return 0;
    const MovingCapsule move = CM_GetMovingCapsule(tw);
    const StationaryCapsule box = CM_GetBoxCapsule(tw);
    if (move.startBottom[2] > box.top[2])
    {
        if (!CM_SightTraceSphereThroughSphere(tw, move.startBottom, box.top, box.radius, trace))
            return -1;
        if (tw->delta[2] >= 0.0f)
            return 0;
    }
    else if (box.bottom[2] > move.startTop[2])
    {
        if (!CM_SightTraceSphereThroughSphere(tw, move.startTop, box.bottom, box.radius, trace))
            return -1;
        if (tw->delta[2] <= 0.0f)
            return 0;
    }
    if (!CM_SightTraceCylinderThroughCylinder(tw, box, trace))
        return -1;
    if (move.endBottom[2] > box.top[2])
    {
        if (box.top[2] >= move.startBottom[2]
            && !CM_SightTraceSphereThroughSphere(tw, move.startBottom, box.top, box.radius, trace))
            return -1;
    }
    else if (box.bottom[2] > move.endTop[2] && move.startTop[2] >= box.bottom[2]
        && !CM_SightTraceSphereThroughSphere(tw, move.startTop, box.bottom, box.radius, trace))
    {
        return -1;
    }
    return 0;
}

// jb_mp_s: 0x103E85E0
static void CM_TestCapsuleInCapsule(const traceWork_t *tw, trace_t *trace)
{
    const MovingCapsule capsule = CM_GetMovingCapsule(tw);
    const StationaryCapsule box = CM_GetBoxCapsule(tw);
    const double totalRadius = (double)box.radius + tw->radius;
    const float radiusSq = (float)(totalRadius * totalRadius);
    const auto isNear = [radiusSq](const float *a, const float *b) {
        float delta[3];
        CM_Sub(a, b, delta);
        return CM_LengthSq(delta) < radiusSq;
    };
    bool inside = isNear(box.top, capsule.startTop) || isNear(box.top, capsule.startBottom)
        || isNear(box.bottom, capsule.startTop) || isNear(box.bottom, capsule.startBottom);
    if (!inside)
    {
        const float totalHeight = (float)((double)tw->size[2] + box.halfHeight - tw->radius);
        if (fabsf(tw->extents.start[2] - box.center[2]) <= totalHeight)
        {
            const float start[3] = { tw->extents.start[0], tw->extents.start[1], 0.0f };
            const float center[3] = { box.center[0], box.center[1], 0.0f };
            inside = isNear(start, center);
        }
    }
    if (!inside)
        return;
    trace->startsolid = true;
    trace->allsolid = true;
    trace->fraction = 0.0f;
    trace->surfaceFlags = SURF_NONE;
}

// ---- leaves ----

// jb_mp_s: 0x103E9C00
static void CM_TestInLeafBrushNode_r(const traceWork_t *tw, const cLeafBrushNode_t *node, trace_t *trace)
{
    while ((uint32_t)node->contents & tw->contents)
    {
        if (node->leafBrushCount > 0)
        {
            for (int32_t i = 0; i < node->leafBrushCount; ++i)
            {
                const cbrush_t *brush = &cm->brushes[node->data.leaf.brushes[i]];
                if (!((uint32_t)brush->contents & tw->contents))
                    continue;
                CM_TestBoxInBrush(tw, brush, trace);
                if (trace->allsolid)
                    return;
            }
            return;
        }
        if (node->leafBrushCount)
        {
            CM_TestInLeafBrushNode_r(tw, node + 1, trace);
            if (trace->allsolid)
                return;
        }
        const cLeafBrushNodeChildren_t &children = node->data.children;
        if (tw->bounds[0][node->axis] > children.dist)
        {
            node += children.childOffset[0];
            continue;
        }
        if (tw->bounds[1][node->axis] >= children.dist)
        {
            CM_TestInLeafBrushNode_r(tw, node + children.childOffset[0], trace);
            if (trace->allsolid)
                return;
        }
        node += children.childOffset[1];
    }
}

// jb_mp_s: 0x103E9FE0
static bool CM_TestInLeafBrushNode(const traceWork_t *tw, const cLeaf_t *leaf, trace_t *trace)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        if (leaf->mins[i] >= tw->bounds[1][i] || tw->bounds[0][i] >= leaf->maxs[i])
            return false;
    }
    CM_TestInLeafBrushNode_r(tw, &cm->leafbrushNodes[leaf->leafBrushNode], trace);
    return trace->allsolid;
}

// jb_mp_s: 0x103EA050
static void CM_TestInLeaf(const traceWork_t *tw, const cLeaf_t *leaf, trace_t *trace)
{
    if (((uint32_t)leaf->brushContents & tw->contents) && CM_TestInLeafBrushNode(tw, leaf, trace))
        return;
    if ((uint32_t)leaf->terrainContents & tw->contents)
        CM_MeshTestInLeaf(tw, leaf, trace);
}

// jb_mp_s: 0x103EA110
static void CM_PositionTest(const traceWork_t *tw, trace_t *trace)
{
    constexpr int32_t MAX_POSITION_LEAFS = 1024;
    if (trace->allsolid)
        return;
    uint16_t leafs[MAX_POSITION_LEAFS];
    leafList_t ll{};
    ll.maxcount = MAX_POSITION_LEAFS;
    ll.list = leafs;
    for (int32_t i = 0; i < 3; ++i)
    {
        ll.bounds[0][i] = (tw->extents.start[i] - tw->size[i]) - 1.0f;
        ll.bounds[1][i] = (tw->extents.start[i] + tw->size[i]) + 1.0f;
    }
    CM_BoxLeafnums_r(&ll, 0);
    for (int32_t i = 0; i < ll.count && !trace->allsolid; ++i)
        CM_TestInLeaf(tw, &cm->leafs[leafs[i]], trace);
}

// p1 and p2 are positions, then the fraction at that place.
// jb_mp_s: 0x103E97A0
static void CM_TraceThroughLeafBrushNode_r(const traceWork_t *tw, const cLeafBrushNode_t *node, const float *from,
    const float *p2, trace_t *trace)
{
    float p1[4] = { from[0], from[1], from[2], from[3] };
    while ((uint32_t)node->contents & tw->contents)
    {
        if (node->leafBrushCount > 0)
        {
            for (int32_t i = 0; i < node->leafBrushCount; ++i)
            {
                const cbrush_t *brush = &cm->brushes[node->data.leaf.brushes[i]];
                if ((uint32_t)brush->contents & tw->contents)
                    CM_TraceThroughBrush(tw, brush, trace);
            }
            return;
        }
        if (node->leafBrushCount)
            CM_TraceThroughLeafBrushNode_r(tw, node + 1, p1, p2, trace);

        const cLeafBrushNodeChildren_t &children = node->data.children;
        const float t1 = p1[node->axis] - children.dist;
        const float t2 = p2[node->axis] - children.dist;
        // The brushes of a child do not come nearer than range to the plane, so there can be a gap.
        const float offset = (float)(tw->size[node->axis] + SURFACE_CLIP_EPSILON - children.range);
        const float tmin = t1 < t2 ? t1 : t2;
        const float tmax = t1 < t2 ? t2 : t1;
        if (tmin >= offset)
        {
            if (tmax <= -offset)
                return;
            node += children.childOffset[0];
            continue;
        }
        if (tmax <= -offset)
        {
            node += children.childOffset[1];
            continue;
        }
        if (p1[3] >= trace->fraction)
            return;
        const TraceSplit split = CM_SplitTrace(t1, t2, offset, TRACE_EPSILON);
        float mid[4];
        CM_Lerp(p1, p2, split.nearFrac, mid, 4);
        CM_TraceThroughLeafBrushNode_r(tw, node + children.childOffset[split.nearSide], p1, mid, trace);
        CM_Lerp(p1, p2, split.farFrac, p1, 4);
        node += children.childOffset[1 - split.nearSide];
    }
}

// Whether the trace misses all brushes of the leaf.
static bool CM_CullLeafBrushes(const traceWork_t *tw, const cLeaf_t *leaf, float fraction)
{
    float absmin[3];
    float absmax[3];
    CM_Sub(leaf->mins, tw->size, absmin);
    CM_Add(leaf->maxs, tw->size, absmax);
    return CM_TraceBox(&tw->extents, absmin, absmax, fraction);
}

// true: nothing can be nearer.
// jb_mp_s: 0x103E9E50
static bool CM_TraceThroughLeafBrushNode(const traceWork_t *tw, const cLeaf_t *leaf, trace_t *trace)
{
    if (CM_CullLeafBrushes(tw, leaf, trace->fraction))
        return false;
    const float *start = tw->extents.start;
    const float *end = tw->extents.end;
    const float p1[4] = { start[0], start[1], start[2], 0.0f };
    const float p2[4] = { end[0], end[1], end[2], trace->fraction };
    CM_TraceThroughLeafBrushNode_r(tw, &cm->leafbrushNodes[leaf->leafBrushNode], p1, p2, trace);
    return trace->fraction == 0.0f;
}

// jb_mp_s: 0x103EA090
static void CM_TraceThroughLeaf(const traceWork_t *tw, const cLeaf_t *leaf, trace_t *trace)
{
    if (trace->fraction == 0.0f)
        return;
    if (((uint32_t)leaf->brushContents & tw->contents) && CM_TraceThroughLeafBrushNode(tw, leaf, trace))
        return;
    if (!((uint32_t)leaf->terrainContents & tw->contents))
        return;
    for (int32_t i = 0; i < leaf->collAabbCount && trace->fraction != 0.0f; ++i)
        CM_TraceThroughAabbTree(tw, &cm->aabbTrees[leaf->firstCollAabbIndex + i], trace);
}

// jb_mp_s: 0x103E8FC0
static int32_t CM_SightTraceThroughLeafBrushNode_r(const traceWork_t *tw, const cLeafBrushNode_t *node,
    const float *from, const float *p2)
{
    float p1[3] = { from[0], from[1], from[2] };
    while ((uint32_t)node->contents & tw->contents)
    {
        if (node->leafBrushCount > 0)
        {
            for (int32_t i = 0; i < node->leafBrushCount; ++i)
            {
                const cbrush_t *brush = &cm->brushes[node->data.leaf.brushes[i]];
                if (!((uint32_t)brush->contents & tw->contents))
                    continue;
                if (const int32_t hitNum = CM_SightTraceThroughBrush(tw, brush))
                    return hitNum;
            }
            return 0;
        }
        if (node->leafBrushCount)
        {
            if (const int32_t hitNum = CM_SightTraceThroughLeafBrushNode_r(tw, node + 1, p1, p2))
                return hitNum;
        }

        const cLeafBrushNodeChildren_t &children = node->data.children;
        const float t1 = p1[node->axis] - children.dist;
        const float t2 = p2[node->axis] - children.dist;
        const float offset = (float)(tw->size[node->axis] + SURFACE_CLIP_EPSILON - children.range);
        const float tmin = t1 < t2 ? t1 : t2;
        const float tmax = t1 < t2 ? t2 : t1;
        if (tmin >= offset)
        {
            if (tmax <= -offset)
                return 0;
            node += children.childOffset[0];
            continue;
        }
        if (tmax <= -offset)
        {
            node += children.childOffset[1];
            continue;
        }
        const TraceSplit split = CM_SplitTrace(t1, t2, offset, TRACE_EPSILON);
        float mid[3];
        CM_Lerp(p1, p2, split.nearFrac, mid, 3);
        if (const int32_t hitNum
            = CM_SightTraceThroughLeafBrushNode_r(tw, node + children.childOffset[split.nearSide], p1, mid))
            return hitNum;
        CM_Lerp(p1, p2, split.farFrac, p1, 3);
        node += children.childOffset[1 - split.nearSide];
    }
    return 0;
}

// jb_mp_s: 0x103E9D40
static int32_t CM_SightTraceThroughLeafBrushNode(const traceWork_t *tw, const cLeaf_t *leaf)
{
    if (CM_CullLeafBrushes(tw, leaf, 1.0f))
        return 0;
    return CM_SightTraceThroughLeafBrushNode_r(tw, &cm->leafbrushNodes[leaf->leafBrushNode], tw->extents.start,
        tw->extents.end);
}

// jb_mp_s: 0x103EA2D0
static int32_t CM_SightTraceThroughLeaf(const traceWork_t *tw, const cLeaf_t *leaf, trace_t *trace)
{
    if ((uint32_t)leaf->brushContents & tw->contents)
    {
        if (const int32_t hitNum = CM_SightTraceThroughLeafBrushNode(tw, leaf))
            return hitNum;
    }
    if (!((uint32_t)leaf->terrainContents & tw->contents))
        return 0;
    for (int32_t i = 0; i < leaf->collAabbCount; ++i)
    {
        CM_TraceThroughAabbTree(tw, &cm->aabbTrees[leaf->firstCollAabbIndex + i], trace);
        if (trace->fraction != 1.0f)
            return cm->numBrushes + leaf->firstCollAabbIndex + i + 1;
    }
    return 0;
}

// ---- the tree of the map ----

// The distances of the two points from the plane of a node, and how near to it the box can touch it.
static float CM_NodeDistances(const traceWork_t *tw, const cplane_s &plane, const float *p1, const float *p2,
    float *t1, float *t2)
{
    if (plane.type < 3)
    {
        *t1 = p1[plane.type] - plane.dist;
        *t2 = p2[plane.type] - plane.dist;
        return (float)(tw->size[plane.type] + SURFACE_CLIP_EPSILON);
    }
    *t1 = CM_Dot(plane.normal, p1) - plane.dist;
    *t2 = CM_Dot(plane.normal, p2) - plane.dist;
    return tw->isPoint ? 0.125f : (float)(tw->boundingRadius + SURFACE_CLIP_EPSILON);
}

// jb_mp_s: 0x103EA3C0
static void CM_TraceThroughTree(const traceWork_t *tw, int32_t num, const float *from, const float *p2, trace_t *trace)
{
    float p1[4] = { from[0], from[1], from[2], from[3] };
    while (num >= 0)
    {
        const cNode_t &node = cm->nodes[num];
        float t1;
        float t2;
        const float offset = CM_NodeDistances(tw, *node.plane, p1, p2, &t1, &t2);
        if ((t1 < t2 ? t1 : t2) >= offset)
        {
            num = node.children[0];
            continue;
        }
        if ((t1 < t2 ? t2 : t1) <= -offset)
        {
            num = node.children[1];
            continue;
        }
        if (p1[3] >= trace->fraction)
            return;
        const TraceSplit split = CM_SplitTrace(t1, t2, offset, TRACE_EPSILON);
        float mid[4];
        CM_Lerp(p1, p2, split.nearFrac, mid, 4);
        CM_TraceThroughTree(tw, node.children[split.nearSide], p1, mid, trace);
        CM_Lerp(p1, p2, split.farFrac, p1, 4);
        num = node.children[1 - split.nearSide];
    }
    CM_TraceThroughLeaf(tw, &cm->leafs[-1 - num], trace);
}

// jb_mp_s: 0x103EA860
static int32_t CM_SightTraceThroughTree(const traceWork_t *tw, int32_t num, const float *from, const float *p2,
    trace_t *trace)
{
    float p1[3] = { from[0], from[1], from[2] };
    while (num >= 0)
    {
        const cNode_t &node = cm->nodes[num];
        float t1;
        float t2;
        const float offset = CM_NodeDistances(tw, *node.plane, p1, p2, &t1, &t2);
        if ((t1 < t2 ? t1 : t2) >= offset)
        {
            num = node.children[0];
            continue;
        }
        if ((t1 < t2 ? t2 : t1) <= -offset)
        {
            num = node.children[1];
            continue;
        }
        const TraceSplit split = CM_SplitTrace(t1, t2, offset, TRACE_EPSILON);
        float mid[3];
        CM_Lerp(p1, p2, split.nearFrac, mid, 3);
        if (const int32_t hitNum = CM_SightTraceThroughTree(tw, node.children[split.nearSide], p1, mid, trace))
            return hitNum;
        CM_Lerp(p1, p2, split.farFrac, p1, 3);
        num = node.children[1 - split.nearSide];
    }
    return CM_SightTraceThroughLeaf(tw, &cm->leafs[-1 - num], trace);
}

// ---- entry points ----

static void CM_SetupTraceWork(traceWork_t *tw, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t brushmask)
{
    tw->contents = brushmask;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float offset = (float)(((double)mins[i] + maxs[i]) * 0.5);
        tw->size[i] = maxs[i] - offset;
        tw->extents.start[i] = start[i] + offset;
        tw->extents.end[i] = end[i] + offset;
        tw->midpoint[i] = (float)(((double)tw->extents.start[i] + tw->extents.end[i]) * 0.5);
        tw->delta[i] = tw->extents.end[i] - tw->extents.start[i];
        tw->halfDelta[i] = tw->delta[i] * 0.5f;
        tw->halfDeltaAbs[i] = fabsf(tw->halfDelta[i]);
    }
    CM_CalcTraceExtents(&tw->extents);
    tw->deltaLenSq = CM_LengthSq(tw->delta);
    tw->deltaLen = sqrtf(tw->deltaLenSq);
    tw->radius = tw->size[0] > tw->size[2] ? tw->size[2] : tw->size[0];
    tw->boundingRadius = sqrtf(CM_LengthSq(tw->size));
    tw->offsetZ = tw->size[2] - tw->radius;
    tw->radiusOffset[0] = tw->radius;
    tw->radiusOffset[1] = tw->radius;
    tw->radiusOffset[2] = tw->offsetZ + tw->radius;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float low = tw->extents.start[i] < tw->extents.end[i] ? tw->extents.start[i] : tw->extents.end[i];
        const float high = tw->extents.start[i] < tw->extents.end[i] ? tw->extents.end[i] : tw->extents.start[i];
        const double height = i == 2 ? tw->offsetZ : 0.0;
        tw->bounds[0][i] = (float)(low - height - tw->radius);
        tw->bounds[1][i] = (float)(high + height + tw->radius);
    }
    // A long thin movement through a big box needs the exact test in CM_CullBox.
    const float width = tw->bounds[1][0] - tw->bounds[0][0];
    const float depth = tw->bounds[1][1] - tw->bounds[0][1];
    const float height = tw->bounds[1][2] - tw->bounds[0][2];
    const float totalVolume = (float)((double)depth * width * height);
    const float boxOctantVolume = (float)((double)tw->size[1] * tw->size[0] * tw->size[2]);
    const float twiceSweptVolume = (float)(boxOctantVolume * 16.0 * tw->deltaLen);
    tw->axialCullOnly = twiceSweptVolume > totalVolume;
    tw->isPoint = tw->size[1] + tw->size[0] + tw->size[2] == 0.0f;

    TraceThreadInfo *info = CM_GetTraceThreadInfo();
    ++info->checkcount.global;
    tw->threadInfo = *info;
}

// jb_mp_s: 0x103EAC90
void CM_Trace(trace_t *results, const float *start, const float *end, const float *mins, const float *maxs,
    uint32_t model, uint32_t brushmask)
{
    constexpr double CAPSULE_SIZE_EPSILON = 0.009999999776482582;
    const cLeaf_t *leaf = &CM_ClipHandleToModel(model)->leaf;
    traceWork_t tw;
    CM_SetupTraceWork(&tw, start, end, mins, maxs, brushmask);
    // Without a message, in the DLL too.
    if ((double)tw.size[0] - tw.size[2] >= CAPSULE_SIZE_EPSILON || (double)tw.size[1] - tw.size[2] >= CAPSULE_SIZE_EPSILON)
        return;

    const bool hitsBoxModel = ((uint32_t)tw.threadInfo.box_brush->contents & tw.contents) != 0;
    if (start[0] == end[0] && start[1] == end[1] && start[2] == end[2])
    {
        tw.isPoint = false;
        if (!model)
            CM_PositionTest(&tw, results);
        else if (model != CAPSULE_MODEL_HANDLE)
        {
            if (!results->allsolid)
                CM_TestInLeaf(&tw, leaf, results);
        }
        else if (hitsBoxModel)
            CM_TestCapsuleInCapsule(&tw, results);
    }
    else if (!model)
    {
        const float *from = tw.extents.start;
        const float *to = tw.extents.end;
        const float p1[4] = { from[0], from[1], from[2], 0.0f };
        const float p2[4] = { to[0], to[1], to[2], results->fraction };
        CM_TraceThroughTree(&tw, 0, p1, p2, results);
    }
    else if (model != CAPSULE_MODEL_HANDLE)
    {
        CM_TraceThroughLeaf(&tw, leaf, results);
    }
    else if (hitsBoxModel)
    {
        CM_TraceCapsuleThroughCapsule(&tw, results);
    }
    if (!results->walkable && !results->startsolid)
        results->walkable = results->normal[2] >= 0.699999988079071f;
}

static trace_t CM_CleanTrace()
{
    trace_t trace{};
    trace.fraction = 1.0f;
    return trace;
}

// Inlined in the DLL, as in SV_Trace, 0x10429110.
void CM_BoxTrace(trace_t *results, const float *start, const float *end, const float *mins, const float *maxs,
    uint32_t model, uint32_t brushmask)
{
    *results = CM_CleanTrace();
    CM_Trace(results, start, end, mins, maxs, model, brushmask);
}

// The start, end and size of a box around the origin of a model, with the box moved to its own middle.
struct LocalTrace
{
    float start[3];
    float end[3];
    float mins[3];
    float maxs[3];
};

static LocalTrace CM_GetLocalTrace(const float *start, const float *end, const float *mins, const float *maxs,
    const float *origin)
{
    LocalTrace local;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float offset = (float)(((double)mins[i] + maxs[i]) * 0.5);
        local.mins[i] = mins[i] - offset;
        local.maxs[i] = maxs[i] - offset;
        local.start[i] = (start[i] + offset) - origin[i];
        local.end[i] = (end[i] + offset) - origin[i];
    }
    return local;
}

// jb_mp_s: 0x103EBB40
void CM_TransformedBoxTraceRotated(trace_t *results, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t model, uint32_t brushmask, const float *origin, const float axis[3][3])
{
    LocalTrace local = CM_GetLocalTrace(start, end, mins, maxs, origin);
    CM_Rotate(local.start, axis, local.start);
    CM_Rotate(local.end, axis, local.end);
    const float oldFraction = results->fraction;
    CM_Trace(results, local.start, local.end, local.mins, local.maxs, model, brushmask);
    if (results->fraction < oldFraction)
        CM_RotateBack(results->normal, axis, results->normal);
}

static bool CM_IsRotated(const float *angles)
{
    return angles[0] != 0.0f || angles[1] != 0.0f || angles[2] != 0.0f;
}

// jb_mp_s: 0x103EC440
void CM_TransformedBoxTrace(trace_t *results, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t model, uint32_t brushmask, const float *origin, const float *angles)
{
    if (CM_IsRotated(angles))
    {
        float axis[3][3];
        CM_AnglesToAxis(angles, axis);
        CM_TransformedBoxTraceRotated(results, start, end, mins, maxs, model, brushmask, origin, axis);
        return;
    }
    const LocalTrace local = CM_GetLocalTrace(start, end, mins, maxs, origin);
    CM_Trace(results, local.start, local.end, local.mins, local.maxs, model, brushmask);
}

void CM_TransformedBoxTraceExternal(trace_t *results, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t model, uint32_t brushmask, const float *origin, const float *angles)
{
    *results = CM_CleanTrace();
    CM_TransformedBoxTrace(results, start, end, mins, maxs, model, brushmask, origin, angles);
}

// jb_mp_s: 0x103EB480
int32_t CM_BoxSightTrace(int32_t oldHitNum, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t model, uint32_t brushmask)
{
    trace_t trace = CM_CleanTrace();
    const cLeaf_t *leaf = &CM_ClipHandleToModel(model)->leaf;
    traceWork_t tw;
    CM_SetupTraceWork(&tw, start, end, mins, maxs, brushmask);
    if (model == CAPSULE_MODEL_HANDLE)
    {
        if (!((uint32_t)tw.threadInfo.box_brush->contents & tw.contents))
            return 0;
        return CM_SightTraceCapsuleThroughCapsule(&tw, &trace);
    }
    if (model)
        return CM_SightTraceThroughLeaf(&tw, leaf, &trace);
    // The contents of the old brush are not looked at again.
    if (oldHitNum > 0 && oldHitNum - 1 < cm->numBrushes)
    {
        if (const int32_t hitNum = CM_SightTraceThroughBrush(&tw, &cm->brushes[oldHitNum - 1]))
            return hitNum;
    }
    return CM_SightTraceThroughTree(&tw, 0, tw.extents.start, tw.extents.end, &trace);
}

// The DLL's version has no oldHitNum, it is always 0 there.
// jb_mp_s: 0x103EC060
int32_t CM_TransformedBoxSightTrace(int32_t oldHitNum, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t model, uint32_t brushmask, const float *origin, const float *angles)
{
    LocalTrace local = CM_GetLocalTrace(start, end, mins, maxs, origin);
    if (CM_IsRotated(angles))
    {
        float axis[3][3];
        CM_AnglesToAxis(angles, axis);
        CM_Rotate(local.start, axis, local.start);
        CM_Rotate(local.end, axis, local.end);
    }
    return CM_BoxSightTrace(oldHitNum, local.start, local.end, local.mins, local.maxs, model, brushmask);
}

// jb_mp_s: 0x103E6E80
int32_t Trace_GetEntityHitId(const trace_t *trace)
{
    if (trace->hitType == TRACE_HITTYPE_DYNENT_MODEL || trace->hitType == TRACE_HITTYPE_DYNENT_BRUSH)
        return ENTITYNUM_WORLD;
    if (trace->hitType == TRACE_HITTYPE_ENTITY)
        return trace->hitId;
    return ENTITYNUM_NONE;
}

int32_t Trace_GetDynEntHitId(const trace_t *trace, DynEntityDrawType *drawType)
{
    if (trace->hitType == TRACE_HITTYPE_DYNENT_MODEL)
        *drawType = DYNENT_DRAW_MODEL;
    else if (trace->hitType == TRACE_HITTYPE_DYNENT_BRUSH)
        *drawType = DYNENT_DRAW_BRUSH;
    else
        return DYNENT_NONE;
    return trace->hitId;
}

} // namespace qos
