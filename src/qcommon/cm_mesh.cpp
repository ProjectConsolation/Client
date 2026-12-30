// Traces and position tests against the triangle meshes: aabb trees, whose leaves are partitions, which have
// triangles and borders. A border is an outer edge of the mesh; the straight side of a capsule only stops at those,
// the triangles are only met by its spheres.

#include "cm_local.h"

#include <bit>

namespace qos
{

enum SphereEdgeTraceResult : int32_t
{
    SPHERE_HITS_EDGE = 0,
    SPHERE_MISSES_EDGE = 1,
    SPHERE_MAY_HIT_V0 = 2,
    SPHERE_MAY_HIT_V1 = 3,
};

// jb_mp_s: 0x103E33E0
static bool CM_CullBox(const traceWork_t *tw, const float *origin, const float *halfSize)
{
    float centerDelta[3];
    float halfBoxSize[3];
    CM_Sub(tw->midpoint, origin, centerDelta);
    CM_Add(halfSize, tw->size, halfBoxSize);
    for (int32_t i = 0; i < 3; ++i)
    {
        if (fabsf(centerDelta[i]) > (double)halfBoxSize[i] + tw->halfDeltaAbs[i])
            return true;
    }
    if (tw->axialCullOnly)
        return false;
    for (int32_t i = 0; i < 3; ++i)
    {
        const int32_t j = (i + 1) % 3;
        const int32_t k = (i + 2) % 3;
        const float cross = (float)((double)centerDelta[k] * tw->halfDelta[j] - (double)centerDelta[j] * tw->halfDelta[k]);
        if (fabsf(cross) > (double)halfBoxSize[j] * tw->halfDeltaAbs[k] + (double)halfBoxSize[k] * tw->halfDeltaAbs[j])
            return true;
    }
    return false;
}

// One step of Newton only, and a very small triangle has no normal.
static void CM_FastNormalizeTo(const float *v, float *out)
{
    const float lengthSq = CM_LengthSq(v);
    float scale = 0.0f;
    if (lengthSq >= 0.001f)
    {
        const float estimate = std::bit_cast<float>(0x5F3759DF - (std::bit_cast<int32_t>(lengthSq) >> 1));
        const float half = lengthSq * 0.5f;
        scale = (float)((1.5 - (double)half * estimate * estimate) * estimate);
    }
    out[0] = v[0] * scale;
    out[1] = v[1] * scale;
    out[2] = v[2] * scale;
}

// jb_mp_s: 0x103E43A0
static void CM_TracePointThroughTriangle(const traceWork_t *tw, const uint16_t *indices, trace_t *trace)
{
    const float *v0 = cm->verts[indices[0]];
    float v0_v1[3];
    float v0_v2[3];
    float scaledNormal[3]; // by twice the area
    CM_Sub(v0, cm->verts[indices[1]], v0_v1);
    CM_Sub(v0, cm->verts[indices[2]], v0_v2);
    CM_Cross(v0_v2, v0_v1, scaledNormal);
    const float projection = CM_Dot(tw->delta, scaledNormal);
    if (projection >= 0.0f)
        return;

    float v0_start[3];
    CM_Sub(v0, tw->extents.start, v0_start);
    const float t = CM_Dot(v0_start, scaledNormal);
    if (t > 0.0f || (double)trace->fraction * projection >= t)
        return;

    float tracePlane[3];
    CM_Cross(tw->delta, v0_start, tracePlane);
    const float v = CM_Dot(tracePlane, v0_v1);
    if (v > 0.0f || projection > v)
        return;
    const float negativeU = CM_Dot(tracePlane, v0_v2);
    if (negativeU < 0.0f || projection > (double)v - negativeU)
        return;

    trace->walkable = false;
    CM_FastNormalizeTo(scaledNormal, trace->normal);
    trace->fraction = t / projection;
}

// jb_mp_s: 0x103E4910
static void CM_TraceSphereThroughVertex(const traceWork_t *tw, bool isWalkable, const float *sphereStart,
    const float *vertex, trace_t *trace)
{
    float delta[3];
    CM_Sub(sphereStart, vertex, delta);
    const float b = CM_Dot(tw->delta, delta);
    if (b >= 0.0f)
        return;

    const double radius = tw->radius + SURFACE_CLIP_EPSILON;
    const float deltaLenSq = CM_LengthSq(delta);
    const float c = (float)(deltaLenSq - radius * radius);
    if (c <= 0.0f)
    {
        const float scale = (float)(1.0 / sqrtf(deltaLenSq));
        for (int32_t i = 0; i < 3; ++i)
            trace->normal[i] = delta[i] * scale;
        trace->fraction = 0.0f;
        trace->walkable = isWalkable;
        if (deltaLenSq < tw->radius * tw->radius)
            trace->startsolid = true;
        return;
    }

    const float a = tw->deltaLenSq;
    const float bSquared = b * b;
    const float discriminant = (float)(bSquared - (double)a * c);
    if (discriminant < bSquared * 0.004999999888241291)
        return;
    const float frac = (float)((-(double)sqrtf(discriminant) - b) / a);
    if (frac >= trace->fraction)
        return;
    float normal[3];
    CM_Mad(delta, frac, tw->delta, normal);
    const float scale = (float)(1.0 / radius);
    for (float &value : normal)
        value *= scale;
    const float approxRecipLen = (float)((3.0 - CM_LengthSq(normal)) * 0.5);
    for (int32_t i = 0; i < 3; ++i)
        trace->normal[i] = normal[i] * approxRecipLen;
    trace->walkable = isWalkable;
    trace->fraction = frac;
}

// v0_v1 is v0 - v1. The caller sets trace->walkable.
// jb_mp_s: 0x103E4CE0
static SphereEdgeTraceResult CM_TraceSphereThroughEdge(const traceWork_t *tw, const float *sphereStart,
    const float *v0, const float *v0_v1, trace_t *trace)
{
    float startDelta[3];
    float perpendicular[3];
    CM_Sub(sphereStart, v0, startDelta);
    CM_Cross(v0_v1, tw->delta, perpendicular);
    const float scaledDist = CM_Dot(startDelta, perpendicular);
    const float perpendicularLenSq = CM_LengthSq(perpendicular);
    const double scaledDistSq = (double)scaledDist * scaledDist;
    const float radius = (float)(tw->radius + SURFACE_CLIP_EPSILON);
    const float discriminant = (float)((double)(radius * radius) * perpendicularLenSq - scaledDistSq);
    if (discriminant <= 0.0f)
        return SPHERE_MISSES_EDGE;

    const float edgeLenSq = CM_LengthSq(v0_v1);
    const float halfWidth = (float)((double)sqrtf(edgeLenSq * discriminant) / perpendicularLenSq);
    float edgeCrossDelta[3];
    CM_Cross(startDelta, v0_v1, edgeCrossDelta);
    const float tScaled = CM_Dot(edgeCrossDelta, perpendicular);
    const float t = tScaled / perpendicularLenSq;
    if (t + halfWidth < 0.0f)
        return SPHERE_MISSES_EDGE;
    const float fracEnter = t - halfWidth;
    if (fracEnter >= trace->fraction)
        return SPHERE_MISSES_EDGE;

    if (fracEnter < 0.0f)
    {
        const float projection = -CM_Dot(startDelta, v0_v1);
        if (projection <= 0.0f)
            return SPHERE_MAY_HIT_V0;
        if (projection >= edgeLenSq)
            return SPHERE_MAY_HIT_V1;
        float scaledNormal[3];
        CM_Mad(startDelta, projection / edgeLenSq, v0_v1, scaledNormal);
        if (CM_Dot(scaledNormal, tw->delta) >= 0.0f)
            return SPHERE_MISSES_EDGE;
        CM_NormalizeTo(scaledNormal, trace->normal);
        trace->fraction = 0.0f;
        const float inside = (float)((double)tw->radius * tw->radius * perpendicularLenSq - scaledDistSq);
        trace->startsolid = (double)inside * edgeLenSq > (double)tScaled * tScaled;
        return SPHERE_HITS_EDGE;
    }

    float hitDelta[3];
    CM_Mad(startDelta, fracEnter, tw->delta, hitDelta);
    const float projection = -CM_Dot(hitDelta, v0_v1);
    if (projection <= 0.0f)
        return SPHERE_MAY_HIT_V0;
    if (projection >= edgeLenSq)
        return SPHERE_MAY_HIT_V1;
    float scaledNormal[3];
    CM_Mad(hitDelta, projection / edgeLenSq, v0_v1, scaledNormal);
    const float scale = (float)(1.0 / radius);
    for (int32_t i = 0; i < 3; ++i)
        trace->normal[i] = scaledNormal[i] * scale;
    trace->fraction = fracEnter;
    return SPHERE_HITS_EDGE;
}

// jb_mp_s: 0x103E5830
static void CM_TraceCapsuleThroughTriangle(const traceWork_t *tw, int32_t triIndex, const uint16_t *indices,
    trace_t *trace)
{
    const float *v0 = cm->verts[indices[0]];
    const float *v1 = cm->verts[indices[1]];
    const float *v2 = cm->verts[indices[2]];
    float v0_v1[3];
    float v0_v2[3];
    float scaledNormal[3]; // by twice the area
    CM_Sub(v0, v1, v0_v1);
    CM_Sub(v0, v2, v0_v2);
    CM_Cross(v0_v2, v0_v1, scaledNormal);
    const float projection = CM_Dot(tw->delta, scaledNormal);
    if (projection >= 0.0f)
        return;

    // The sphere at the end of the capsule that meets the plane first.
    float normal[3];
    const float areaX2 = CM_NormalizeTo(scaledNormal, normal);
    float sphereStart[3];
    CM_Copy(tw->extents.start, sphereStart);
    sphereStart[2] -= normal[2] < 0.0f ? -tw->offsetZ : tw->offsetZ;

    float shiftedStart[3];
    float start_v0[3];
    CM_Mad(sphereStart, -tw->radius, normal, shiftedStart);
    CM_Sub(shiftedStart, v0, start_v0);
    const float hitDist = CM_Dot(start_v0, normal);
    float hitFrac;
    bool startSolid;
    if (hitDist >= 0.0f)
    {
        hitFrac = (float)-((hitDist - SURFACE_CLIP_EPSILON) * areaX2 / projection);
        if (hitFrac >= trace->fraction)
            return;
        startSolid = false;
    }
    else
    {
        CM_Sub(sphereStart, v0, start_v0);
        const float startDist = CM_Dot(start_v0, normal);
        if ((double)startDist * startDist >= tw->radius * tw->radius)
            return;
        CM_Mad(start_v0, -startDist, normal, start_v0);
        hitFrac = 0.0f;
        startSolid = true;
    }

    // Where the sphere touches the plane is outside of the triangle when it is beyond one of the edges.
    float tracePlane[3];
    CM_Cross(tw->delta, start_v0, tracePlane);
    bool missedEdge = false;
    bool isWalkable = true;
    const float *vertToCheck = nullptr;
    // true: the edge is hit.
    const auto traceEdge = [&](const float *from, const float *to, const float *from_to, int32_t edgeIndex) {
        missedEdge = true;
        const SphereEdgeTraceResult result = CM_TraceSphereThroughEdge(tw, sphereStart, from, from_to, trace);
        if (result == SPHERE_HITS_EDGE)
        {
            trace->walkable = CM_IsEdgeWalkable(triIndex, edgeIndex);
            return true;
        }
        if (result != SPHERE_MISSES_EDGE)
        {
            vertToCheck = result == SPHERE_MAY_HIT_V0 ? from : to;
            isWalkable = isWalkable && CM_IsEdgeWalkable(triIndex, edgeIndex);
        }
        return false;
    };
    const float negativeV = CM_Dot(tracePlane, v0_v1);
    if (negativeV < 0.0f && traceEdge(v0, v1, v0_v1, 2))
        return;
    const float u = CM_Dot(tracePlane, v0_v2);
    if (u > 0.0f && traceEdge(v0, v2, v0_v2, 1))
        return;
    if (projection > (double)u - negativeV)
    {
        float v1_v2[3];
        CM_Sub(v1, v2, v1_v2);
        if (traceEdge(v1, v2, v1_v2, 0))
            return;
    }
    if (missedEdge)
    {
        if (vertToCheck)
            CM_TraceSphereThroughVertex(tw, isWalkable, sphereStart, vertToCheck, trace);
        return;
    }
    CM_Copy(normal, trace->normal);
    trace->walkable = false;
    trace->fraction = hitFrac > 0.0f ? hitFrac : 0.0f;
    trace->startsolid = startSolid;
}

// jb_mp_s: 0x103E5690
static void CM_TraceSphereThroughBorder(const traceWork_t *tw, const CollisionBorder *border, float offsetZ,
    trace_t *trace)
{
    const double nx = border->distEq[0];
    const double ny = border->distEq[1];
    const double dist = border->distEq[2];
    const double end = (double)border->start + border->length;
    const float v0[3] = { (float)(ny * border->start + nx * dist), (float)(ny * dist - nx * border->start),
        border->zBase };
    const float v1[3] = { (float)(ny * end + nx * dist), (float)(ny * dist - nx * end),
        (float)((double)border->zSlope * border->length + border->zBase) };
    float v0_v1[3];
    CM_Sub(v0, v1, v0_v1);
    const float sphereStart[3] = { tw->extents.start[0], tw->extents.start[1], tw->extents.start[2] + offsetZ };
    const SphereEdgeTraceResult result = CM_TraceSphereThroughEdge(tw, sphereStart, v0, v0_v1, trace);
    if (result == SPHERE_MAY_HIT_V0)
        CM_TraceSphereThroughVertex(tw, false, sphereStart, v0, trace);
    else if (result == SPHERE_MAY_HIT_V1)
        CM_TraceSphereThroughVertex(tw, false, sphereStart, v1, trace);
}

// The cylinder of the capsule against one end of the border, seen from above. s is the place on the border.
// true: t is when the cylinder meets it. false: it does not, or it starts in it, which is in trace then.
static bool CM_TraceCylinderThroughBorderEnd(const traceWork_t *tw, const CollisionBorder *border, float s, double radius,
    trace_t *trace, float *t)
{
    const float *normal = border->distEq;
    const float along = s == 0.0f ? border->start : (float)((double)s + border->start);
    const float offset[2] = {
        tw->extents.start[0] - (float)((double)normal[1] * along + (double)normal[0] * normal[2]),
        tw->extents.start[1] - (float)((double)normal[1] * normal[2] - (double)normal[0] * along),
    };
    const float b = (float)((double)tw->delta[1] * offset[1] + (double)tw->delta[0] * offset[0]);
    if (b >= 0.0f)
        return false;
    const float offsetLenSq = (float)((double)offset[0] * offset[0] + (double)offset[1] * offset[1]);
    const float c = (float)(offsetLenSq - radius * radius);
    if (c < 0.0f)
    {
        const float edgeZ = (float)((double)border->zSlope * s + border->zBase);
        if (fabsf(tw->extents.start[2] - edgeZ) <= tw->offsetZ)
        {
            trace->normal[0] = normal[0];
            trace->normal[1] = normal[1];
            trace->normal[2] = 0.0f;
            trace->fraction = 0.0f;
            trace->walkable = false;
            if (offsetLenSq < tw->radius * tw->radius)
                trace->startsolid = true;
        }
        return false;
    }
    // Like the DLL, with the length of the whole movement and not only its horizontal part.
    const float discriminant = (float)((double)b * b - (double)tw->deltaLenSq * c);
    if (discriminant < 0.0f)
        return false;
    *t = (float)((-(double)b - sqrtf(discriminant)) / tw->deltaLenSq);
    return *t < trace->fraction && *t > 0.0f;
}

// jb_mp_s: 0x103E60C0
static void CM_TraceCapsuleThroughBorder(const traceWork_t *tw, const CollisionBorder *border, trace_t *trace)
{
    const float *normal = border->distEq;
    const float *start = tw->extents.start;
    const float deltaDot = (float)((double)tw->delta[1] * normal[1] + (double)normal[0] * tw->delta[0]);
    if (deltaDot >= 0.0f)
        return;
    const float radius = (float)(tw->radius + SURFACE_CLIP_EPSILON);
    const float startDist = (float)((double)start[0] * normal[0] + (double)start[1] * normal[1]) - normal[2];
    float t = (float)(((double)radius - startDist) / deltaDot);
    if (t >= trace->fraction || -radius > tw->deltaLen * t)
        return;

    float endpos[3];
    CM_Mad(start, t, tw->delta, endpos);
    float s = (float)((double)normal[1] * endpos[0] - (double)normal[0] * endpos[1] - border->start);
    if (s >= 0.0f && s <= border->length)
    {
        if (t < 0.0f)
            t = 0.0f;
    }
    else
    {
        s = s < 0.0f ? 0.0f : border->length;
        if (!CM_TraceCylinderThroughBorderEnd(tw, border, s, radius, trace, &t))
            return;
        endpos[2] = (float)((double)tw->delta[2] * t + start[2]);
    }

    const float edgeZ = (float)((double)border->zSlope * s + border->zBase - endpos[2]);
    if (edgeZ > tw->offsetZ)
    {
        if (edgeZ < tw->offsetZ + tw->radius)
            CM_TraceSphereThroughBorder(tw, border, tw->offsetZ, trace);
    }
    else if (edgeZ >= -tw->offsetZ)
    {
        trace->fraction = t;
        trace->walkable = false;
        trace->normal[0] = normal[0];
        trace->normal[1] = normal[1];
        trace->normal[2] = 0.0f;
    }
    else if (edgeZ > -tw->offsetZ - tw->radius)
    {
        CM_TraceSphereThroughBorder(tw, border, -tw->offsetZ, trace);
    }
}

// jb_mp_s: 0x103E6780
static void CM_TraceThroughAabbTree_r(const traceWork_t *tw, const CollisionAabbTree *aabbTree, trace_t *trace)
{
    if (CM_CullBox(tw, aabbTree->origin, aabbTree->halfSize))
        return;
    if (aabbTree->childCount)
    {
        const CollisionAabbTree *child = &cm->aabbTrees[aabbTree->u.firstChildIndex];
        for (int32_t i = 0; i < aabbTree->childCount; ++i)
            CM_TraceThroughAabbTree_r(tw, &child[i], trace);
        return;
    }

    int32_t *checkStamp = &tw->threadInfo.checkcount.partitions[aabbTree->u.partitionIndex];
    if (*checkStamp == tw->threadInfo.checkcount.global)
        return;
    *checkStamp = tw->threadInfo.checkcount.global;
    const CollisionPartition &partition = cm->partitions[aabbTree->u.partitionIndex];
    const int32_t lastTri = partition.firstTri + partition.triCount;
    if (tw->isPoint)
    {
        for (int32_t i = partition.firstTri; i < lastTri; ++i)
            CM_TracePointThroughTriangle(tw, &cm->triIndices[3 * i], trace);
        return;
    }
    for (int32_t i = partition.firstTri; i < lastTri; ++i)
        CM_TraceCapsuleThroughTriangle(tw, i, &cm->triIndices[3 * i], trace);
    if ((tw->delta[0] != 0.0f || tw->delta[1] != 0.0f) && tw->offsetZ != 0.0f)
    {
        for (int32_t i = 0; i < partition.borderCount; ++i)
            CM_TraceCapsuleThroughBorder(tw, &partition.borders[i], trace);
    }
}

static void CM_SetMeshMaterial(const dmaterial_t &material, trace_t *trace)
{
    trace->surfaceFlags = (uint32_t)material.surfaceFlags;
    trace->contents = (uint32_t)material.contentFlags;
    trace->material = material.material;
}

// jb_mp_s: 0x103E6B80
void CM_TraceThroughAabbTree(const traceWork_t *tw, const CollisionAabbTree *aabbTree, trace_t *trace)
{
    const dmaterial_t &material = cm->materials[aabbTree->materialIndex];
    if (!((uint32_t)material.contentFlags & tw->contents))
        return;
    const float oldFraction = trace->fraction;
    CM_TraceThroughAabbTree_r(tw, aabbTree, trace);
    if (trace->fraction < oldFraction)
        CM_SetMeshMaterial(material, trace);
}

// The point of a triangle that is nearest to point. e0 and e1 go from v0 to the other two.
// jb_mp_s: 0x103E2EB0
static void CM_ClosestPointOnTri(const float *point, const float *v0, const float *e0, const float *e1, float a00,
    float a01, float a11, float *out)
{
    float v0_pt[3];
    CM_Sub(point, v0, v0_pt);
    const float b0 = CM_Dot(e0, v0_pt);
    const float b1 = CM_Dot(e1, v0_pt);
    const float det = (float)((double)a00 * a11 - (double)a01 * a01);
    float u = (float)((double)a01 * b1 - (double)a11 * b0);
    float v = (float)((double)a01 * b0 - (double)a00 * b1);

    const auto onEdge0 = [&] { // v = 0
        v = 0.0f;
        u = b0 >= 0.0f ? 0.0f : -b0 < a00 ? -b0 / a00 : 1.0f;
    };
    const auto onEdge1 = [&] { // u = 0
        u = 0.0f;
        v = b1 >= 0.0f ? 0.0f : -b1 < a11 ? -b1 / a11 : 1.0f;
    };
    const auto onEdge2 = [&] { // u + v = 1
        const float numer = (float)((double)a11 - a01 + b1 - b0);
        const float denom = (float)(a00 - a01 * 2.0 + a11);
        u = numer < 0.0f ? 0.0f : numer < denom ? numer / denom : 1.0f;
        v = 1.0f - u;
    };
    if ((double)u + v > det)
    {
        if (u < 0.0f)
        {
            if ((double)a11 + b1 > 0.0)
                onEdge1();
            else if ((double)a11 + b1 <= (double)a01 + b0)
                u = 0.0f, v = 1.0f;
            else
                onEdge2();
        }
        else if (v < 0.0f)
        {
            if ((double)a00 + b0 > 0.0)
                onEdge0();
            else if ((double)a00 + b0 <= (double)a01 + b1)
                u = 1.0f, v = 0.0f;
            else
                onEdge2();
        }
        else
        {
            onEdge2();
        }
    }
    else if (u < 0.0f)
    {
        if (v >= 0.0f)
            onEdge1();
        else if (b0 < 0.0f)
            onEdge0();
        else if (b1 < 0.0f)
            onEdge1();
        else
            u = v = 0.0f;
    }
    else if (v < 0.0f)
    {
        onEdge0();
    }
    else
    {
        const float invDet = (float)(1.0 / det);
        u *= invDet;
        v *= invDet;
    }
    for (int32_t i = 0; i < 3; ++i)
        out[i] = (float)((double)e0[i] * u + v0[i] + (double)e1[i] * v);
}

// jb_mp_s: 0x103E4160
static float CM_DistanceSquaredFromPointToTriangle(const float *point, const uint16_t *indices)
{
    const float *v0 = cm->verts[indices[0]];
    float e0[3];
    float e1[3];
    CM_Sub(cm->verts[indices[1]], v0, e0);
    CM_Sub(cm->verts[indices[2]], v0, e1);
    float nearest[3];
    CM_ClosestPointOnTri(point, v0, e0, e1, CM_LengthSq(e0), CM_Dot(e0, e1), CM_LengthSq(e1), nearest);
    CM_Sub(nearest, point, nearest);
    return CM_LengthSq(nearest);
}

// jb_mp_s: 0x103E2960
static float CM_DistanceSquaredBetweenSegments(const float *start0, const float *delta0, const float *start1,
    const float *delta1)
{
    const double a00 = CM_LengthSq(delta0);
    const double a01 = CM_Dot(delta0, delta1);
    const double a11 = CM_LengthSq(delta1);
    float s0_s1[3];
    CM_Sub(start0, start1, s0_s1);
    const double b0 = CM_Dot(delta0, s0_s1);
    const double b1 = CM_Dot(delta1, s0_s1);
    const double c = CM_LengthSq(s0_s1);
    const double det = a00 * a11 - a01 * a01;

    // The squared distance between the point at t0 of the first and the point at t1 of the second.
    const auto distance = [&](double t0, double t1) {
        return (float)((a00 * t0 - 2.0 * a01 * t1 + 2.0 * b0) * t0 + (a11 * t1 - 2.0 * b1) * t1 + c);
    };
    const auto secondAtStart = [&] {
        if (b0 >= 0.0)
            return distance(0.0, 0.0);
        return distance(-b0 < a00 ? -b0 / a00 : 1.0, 0.0);
    };
    const auto secondAtEnd = [&] {
        if (b0 >= a01)
            return distance(0.0, 1.0);
        return distance(a01 - b0 < a00 ? (a01 - b0) / a00 : 1.0, 1.0);
    };

    const double numer0 = b1 * a01 - b0 * a11;
    if (numer0 <= 0.0)
    {
        if (b1 <= 0.0)
            return secondAtStart();
        return b1 < a11 ? distance(0.0, b1 / a11) : secondAtEnd();
    }
    if (numer0 >= det)
    {
        const double numer1 = b1 + a01;
        if (numer1 <= 0.0)
            return secondAtStart();
        return numer1 < a11 ? distance(1.0, numer1 / a11) : secondAtEnd();
    }
    const double numer1 = b1 * a00 - b0 * a01;
    if (numer1 <= 0.0)
        return secondAtStart();
    if (numer1 >= det)
        return secondAtEnd();
    const double invDet = 1.0 / det;
    return distance(numer0 * invDet, numer1 * invDet);
}

// jb_mp_s: 0x103E3670
static bool CM_DoesCapsuleIntersectTriangle(const float *start, const float *end, float radiusSq,
    const uint16_t *indices)
{
    const float *v0 = cm->verts[indices[0]];
    const float *v1 = cm->verts[indices[1]];
    const float *v2 = cm->verts[indices[2]];
    float v1_v0[3];
    float v2_v0[3];
    float scaledNormal[3];
    CM_Sub(v1, v0, v1_v0);
    CM_Sub(v2, v0, v2_v0);
    CM_Cross(v1_v0, v2_v0, scaledNormal);
    const double planeDist = CM_Dot(v0, scaledNormal);
    const double startDist = CM_Dot(start, scaledNormal) - planeDist;
    const double endDist = CM_Dot(end, scaledNormal) - planeDist;
    const double cutoffDistSq = (double)CM_LengthSq(scaledNormal) * radiusSq;
    const bool isStartCloseEnough = startDist * startDist < cutoffDistSq;
    const bool isEndCloseEnough = endDist * endDist < cutoffDistSq;

    const double a00 = CM_LengthSq(v1_v0);
    const double a01 = CM_Dot(v1_v0, v2_v0);
    const double a11 = CM_LengthSq(v2_v0);
    const double det = a00 * a11 - a01 * a01;
    // Whether the point is above the triangle, along its normal.
    const auto isAbove = [&](const float *point) {
        float diff[3];
        CM_Sub(v0, point, diff);
        const double b0 = CM_Dot(v1_v0, diff);
        const double b1 = CM_Dot(v2_v0, diff);
        const double u = a01 * b1 - a11 * b0;
        const double v = a01 * b0 - a00 * b1;
        return u >= 0.0 && v >= 0.0 && u + v <= det;
    };
    if (startDist * endDist >= 0.0)
    {
        if (!isStartCloseEnough && !isEndCloseEnough)
            return false;
    }
    else
    {
        float crossing[3];
        CM_Lerp(start, end, (float)(startDist / (startDist - endDist)), crossing, 3);
        if (isAbove(crossing))
            return true;
    }
    if (isStartCloseEnough && isAbove(start))
        return true;
    if (isEndCloseEnough && isAbove(end))
        return true;

    float delta[3];
    CM_Sub(end, start, delta);
    if (CM_DistanceSquaredBetweenSegments(start, delta, v0, v1_v0) < radiusSq)
        return true;
    if (CM_DistanceSquaredBetweenSegments(start, delta, v0, v2_v0) < radiusSq)
        return true;
    float v2_v1[3];
    CM_Sub(v2, v1, v2_v1);
    return CM_DistanceSquaredBetweenSegments(start, delta, v1, v2_v1) < radiusSq;
}

// jb_mp_s: 0x103E4820
static void CM_PositionTestCapsuleInTriangle(const traceWork_t *tw, const uint16_t *indices, trace_t *trace)
{
    const float *start = tw->extents.start;
    const float radiusSq = tw->radius * tw->radius;
    if (tw->offsetZ == 0.0f)
    {
        if (CM_DistanceSquaredFromPointToTriangle(start, indices) >= radiusSq)
            return;
    }
    else
    {
        const float top[3] = { start[0], start[1], start[2] + tw->offsetZ };
        const float bottom[3] = { start[0], start[1], start[2] - tw->offsetZ };
        if (!CM_DoesCapsuleIntersectTriangle(top, bottom, radiusSq, indices))
            return;
    }
    trace->allsolid = true;
    trace->startsolid = true;
    trace->fraction = 0.0f;
}

// jb_mp_s: 0x103E5360
static void CM_PositionTestInAabbTree_r(const traceWork_t *tw, const CollisionAabbTree *aabbTree, trace_t *trace)
{
    if (CM_CullBox(tw, aabbTree->origin, aabbTree->halfSize))
        return;
    if (aabbTree->childCount)
    {
        const CollisionAabbTree *child = &cm->aabbTrees[aabbTree->u.firstChildIndex];
        for (int32_t i = 0; i < aabbTree->childCount; ++i)
        {
            CM_PositionTestInAabbTree_r(tw, &child[i], trace);
            if (trace->startsolid)
                break;
        }
        return;
    }

    // SUQOS: DEVIATION - the DLL uses only the low 16 bits of the stamp here, and so can take a partition that was
    // last looked at 65536 traces ago for one it has already seen.
    int32_t *checkStamp = &tw->threadInfo.checkcount.partitions[aabbTree->u.partitionIndex];
    if (*checkStamp == tw->threadInfo.checkcount.global)
        return;
    *checkStamp = tw->threadInfo.checkcount.global;
    const CollisionPartition &partition = cm->partitions[aabbTree->u.partitionIndex];
    for (int32_t i = 0; i < partition.triCount; ++i)
    {
        CM_PositionTestCapsuleInTriangle(tw, &cm->triIndices[3 * (partition.firstTri + i)], trace);
        if (trace->startsolid)
            break;
    }
}

// jb_mp_s: 0x103E6040
void CM_MeshTestInLeaf(const traceWork_t *tw, const cLeaf_t *leaf, trace_t *trace)
{
    for (int32_t i = 0; i < leaf->collAabbCount; ++i)
    {
        const CollisionAabbTree *aabbTree = &cm->aabbTrees[leaf->firstCollAabbIndex + i];
        const dmaterial_t &material = cm->materials[aabbTree->materialIndex];
        if (!((uint32_t)material.contentFlags & tw->contents))
            continue;
        CM_PositionTestInAabbTree_r(tw, aabbTree, trace);
        if (trace->allsolid)
        {
            CM_SetMeshMaterial(material, trace);
            return;
        }
    }
}

} // namespace qos
