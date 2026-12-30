#include "cm_local.h"

namespace qos
{

// The bone that was hit, or -1. Hits only the front of the triangles, like the traces against the meshes of the map.
// The same as XModelTraceLine in src/xanim, for a trace_t and without the need for the animation code.
// jb_mp_s: 0x10347180
static int32_t CM_TraceLineThroughModel(const XModel *model, trace_t *results, const float *start, const float *end,
    uint32_t contentmask)
{
    if (model->collLod < 0)
        return -1;
    TraceExtents extents;
    CM_Copy(start, extents.start);
    CM_Copy(end, extents.end);
    CM_CalcTraceExtents(&extents);
    float delta[3];
    CM_Sub(end, start, delta);

    int32_t hitBone = -1;
    for (int32_t i = 0; i < model->numCollSurfs; ++i)
    {
        const XModelCollSurf_s &surf = model->collSurfs[i];
        if (!((uint32_t)surf.contents & contentmask)
            || CM_TraceBox(&extents, surf.mins, surf.maxs, results->fraction))
            continue;
        for (int32_t k = 0; k < surf.numCollTris; ++k)
        {
            const XModelCollTri_s &tri = surf.collTris[k];
            const float endDist = CM_Dot(tri.plane, end) - tri.plane[3];
            if (endDist >= 0.0f)
                continue;
            const float startDist = CM_Dot(tri.plane, start) - tri.plane[3];
            if (startDist <= 0.0f)
                continue;
            const double range = (double)startDist - endDist;
            float fraction = (float)((startDist - SURFACE_CLIP_EPSILON) / range);
            if (fraction < 0.0f)
                fraction = 0.0f;
            if (fraction >= results->fraction)
                continue;
            float point[3];
            CM_Mad(start, (float)(startDist / range), delta, point);
            const float s = CM_Dot(tri.svec, point) - tri.svec[3];
            if (s < -0.0049999999 || s > 1.005)
                continue;
            const float t = CM_Dot(tri.tvec, point) - tri.tvec[3];
            if (t < -0.0049999999 || (double)s + t > 1.004999995231628)
                continue;
            hitBone = surf.boneIdx;
            results->startsolid = false;
            results->allsolid = false;
            results->fraction = fraction;
            results->surfaceFlags = (uint32_t)surf.surfFlags;
            results->contents = (uint32_t)surf.contents;
            CM_Copy(tri.plane, results->normal);
        }
    }
    return hitBone;
}

// invScaledAxis has the axes in its columns, so this and not CM_Rotate goes into the model.
static void CM_GetModelSpaceLine(const cStaticModel_t *model, const float *start, const float *end, float *localStart,
    float *localEnd)
{
    CM_Sub(start, model->origin, localStart);
    CM_Sub(end, model->origin, localEnd);
    CM_RotateBack(localStart, model->invScaledAxis, localStart);
    CM_RotateBack(localEnd, model->invScaledAxis, localEnd);
}

// jb_mp_s: 0x10450720
void CM_TraceStaticModel(const cStaticModel_t *model, trace_t *trace, const float *start, const float *end,
    uint32_t contentmask)
{
    float localStart[3];
    float localEnd[3];
    CM_GetModelSpaceLine(model, start, end, localStart, localEnd);
    if (CM_TraceLineThroughModel(model->xmodel, trace, localStart, localEnd, contentmask) < 0)
        return;
    trace->hitType = TRACE_HITTYPE_ENTITY;
    trace->hitId = ENTITYNUM_WORLD;
    float normal[3];
    CM_Rotate(trace->normal, model->invScaledAxis, normal);
    CM_NormalizeTo(normal, trace->normal);
}

// jb_mp_s: in CM_PointTraceStaticModelsComplete_r, 0x101AF000
bool CM_TraceStaticModelComplete(const cStaticModel_t *model, const float *start, const float *end,
    uint32_t contentmask)
{
    float localStart[3];
    float localEnd[3];
    CM_GetModelSpaceLine(model, start, end, localStart, localEnd);
    trace_t results{};
    results.fraction = 1.0f;
    return CM_TraceLineThroughModel(model->xmodel, &results, localStart, localEnd, contentmask) < 0;
}

} // namespace qos
