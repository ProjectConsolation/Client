#include "xmodel.h"

#include "database/zone/zone_registry.h"
#include "dobj.h"
#include "xanim_math.h"

#include <cfloat>

namespace qos
{

using namespace anim_math;

constexpr float SURFACE_CLIP_EPSILON = 0.125f;
constexpr float TRIANGLE_EPSILON = 0.005f;
constexpr float LOD_FOV_SCALE = 2.118673086166382f;

XModelLodParms g_xmodelLodParms = {{0.0f, 0.0f, 0.0f}, 1.0f, 1.0f, 0.0f};

bool XModelBad(const XModel *model)
{
    return DB_IsXAssetDefault(ASSET_TYPE_XMODEL, model->name);
}

// jb_mp_s: 0x10345D90
bool XModelGetBoneIndex(const XModel *model, uint32_t name, int32_t offset, uint8_t *index)
{
    for (int32_t i = 0; i < model->numBones; ++i)
    {
        if (model->boneNames[i] == name)
        {
            *index = (uint8_t)(i + offset);
            return true;
        }
    }
    return false;
}

// Wii: 0xA73E8
bool XModelGetStaticBounds(const XModel *model, const float axis[3][3], float *mins, float *maxs)
{
    if (!model->numCollSurfs)
        return false;
    for (int32_t i = 0; i < 3; ++i)
    {
        mins[i] = FLT_MAX;
        maxs[i] = -FLT_MAX;
    }
    for (int32_t s = 0; s < model->numCollSurfs; ++s)
    {
        const XModelCollSurf_s *surf = &model->collSurfs[s];
        for (int32_t corner = 0; corner < 8; ++corner)
        {
            const float point[3] = {(corner & 1) ? surf->mins[0] : surf->maxs[0],
                                    (corner & 2) ? surf->mins[1] : surf->maxs[1],
                                    (corner & 4) ? surf->mins[2] : surf->maxs[2]};
            float turned[3];
            MatrixTransformVector(point, axis, turned);
            for (int32_t i = 0; i < 3; ++i)
            {
                if (mins[i] > turned[i])
                    mins[i] = turned[i];
                if (maxs[i] < turned[i])
                    maxs[i] = turned[i];
            }
        }
    }
    return true;
}

// ---- levels of detail ----

// jb_mp_s: 0x103C6A20
void XModelSetLodParms(const float *viewOrigin, float tanHalfFovY, float lodScale, float lodBias)
{
    const float fovScale = tanHalfFovY * LOD_FOV_SCALE;
    Vec3Copy(viewOrigin, g_xmodelLodParms.viewOrigin);
    g_xmodelLodParms.scale = lodScale * fovScale;
    g_xmodelLodParms.scaleSq = g_xmodelLodParms.scale * g_xmodelLodParms.scale;
    g_xmodelLodParms.bias = lodBias * fovScale;
}

float XModelGetLodDist(const float *origin)
{
    float delta[3];
    Vec3Sub(g_xmodelLodParms.viewOrigin, origin, delta);
    return g_xmodelLodParms.scale * sqrtf(Vec3Dot(delta, delta)) + g_xmodelLodParms.bias;
}

int32_t XModelGetLodForDist(const XModel *model, float dist)
{
    for (int32_t lod = 0; lod < model->numLods; ++lod)
    {
        if (model->lodInfo[lod].dist > dist)
            return lod;
    }
    return -1;
}

// jb_mp_s: 0x10345C10
void DObjGetLods(const DObj_s *obj, const float *origin, float scale, int8_t *lods)
{
    float dist = XModelGetLodDist(origin) * (1.0f / scale);
    if (DObjIsSceneAnim(obj))
        dist = 1.0f; // a scene shows the best models
    for (int32_t i = 0; i < obj->numModels; ++i)
        lods[i] = (int8_t)XModelGetLodForDist(obj->models[i], dist);
}

int32_t XModelGetSurfaces(const XModel *model, XSurface **surfaces, int32_t lod)
{
    *surfaces = &model->surfs[model->lodInfo[lod].surfIndex];
    return model->lodInfo[lod].numsurfs;
}

Material **XModelGetSkins(const XModel *model, int32_t lod)
{
    return &model->materialHandles[model->lodInfo[lod].surfIndex];
}

// ---- collision ----

static bool XModelTraceCollSurf(const XModelCollSurf_s *surf, const TraceExtents &extents, XModelTrace *results)
{
    if (CM_TraceBox(&extents, surf->mins, surf->maxs, results->fraction))
        return false;
    float delta[3];
    Vec3Sub(extents.end, extents.start, delta);
    bool hitSomething = false;
    for (int32_t i = 0; i < surf->numCollTris; ++i)
    {
        const XModelCollTri_s *tri = &surf->collTris[i];
        const float endDist = Vec3Dot(extents.end, tri->plane) - tri->plane[3];
        if (endDist >= 0.0f)
            continue;
        const float startDist = Vec3Dot(extents.start, tri->plane) - tri->plane[3];
        if (startDist <= 0.0f)
            continue;
        const float length = startDist - endDist;
        float fraction = (startDist - SURFACE_CLIP_EPSILON) / length;
        if (fraction < 0.0f)
            fraction = 0.0f;
        if (fraction >= results->fraction)
            continue;
        float hit[3];
        Vec3Mad(extents.start, startDist / length, delta, hit);
        const float s = Vec3Dot(hit, tri->svec) - tri->svec[3];
        if (s < -TRIANGLE_EPSILON || s > 1.0f + TRIANGLE_EPSILON)
            continue;
        const float t = Vec3Dot(hit, tri->tvec) - tri->tvec[3];
        if (t < -TRIANGLE_EPSILON || s + t > 1.0f + TRIANGLE_EPSILON)
            continue;
        results->fraction = fraction;
        Vec3Copy(tri->plane, results->normal);
        results->surfaceFlags = surf->surfFlags;
        results->contents = surf->contents;
        hitSomething = true;
    }
    return hitSomething;
}

// jb_mp_s: 0x10347180
int32_t XModelTraceLine(const XModel *model, XModelTrace *results, const float *localStart, const float *localEnd,
                        int32_t contentmask)
{
    if (model->collLod < 0)
        return -1;
    TraceExtents extents;
    Vec3Copy(localStart, extents.start);
    Vec3Copy(localEnd, extents.end);
    CM_CalcTraceExtents(&extents);
    int32_t partIndex = -1;
    for (int32_t i = 0; i < model->numCollSurfs; ++i)
    {
        const XModelCollSurf_s *surf = &model->collSurfs[i];
        if ((surf->contents & contentmask) && XModelTraceCollSurf(surf, extents, results))
            partIndex = surf->boneIdx;
    }
    return partIndex;
}

static bool XModelIsBoneInBasePose(const DObjAnimMat *mat, const DObjAnimMat *baseMat)
{
    return mat->trans[0] == baseMat->trans[0] && mat->trans[1] == baseMat->trans[1] &&
           mat->trans[2] == baseMat->trans[2] && mat->quat[0] == baseMat->quat[0] &&
           mat->quat[1] == baseMat->quat[1] && mat->quat[2] == baseMat->quat[2] && mat->quat[3] == baseMat->quat[3];
}

// jb_mp_s: 0x10345F40
int32_t XModelTraceLineAnimated(const DObj_s *obj, uint32_t modelIndex, int32_t baseBoneIndex, XModelTrace *results,
                                const DObjAnimMat *boneMtxList, const float *localStart, const float *localEnd,
                                int32_t contentmask)
{
    const XModel *model = obj->models[modelIndex];
    if (model->collLod < 0)
        return -1;
    int32_t partIndex = -1;
    for (int32_t i = 0; i < model->numCollSurfs; ++i)
    {
        const XModelCollSurf_s *surf = &model->collSurfs[i];
        if (!(surf->contents & contentmask) || PartBits_Test(obj->hidePartBits, baseBoneIndex + surf->boneIdx))
            continue;
        const DObjAnimMat *mat = &boneMtxList[surf->boneIdx];
        const DObjAnimMat *baseMat = &model->baseMat[surf->boneIdx];
        TraceExtents extents;
        if (XModelIsBoneInBasePose(mat, baseMat))
        {
            Vec3Copy(localStart, extents.start);
            Vec3Copy(localEnd, extents.end);
        }
        else
        {
            // The line, moved back into the bind pose.
            DObjSkelMat skelMat;
            DObjSkelMat_FromAnimMat(baseMat, mat, &skelMat);
            const float *const points[2] = {localStart, localEnd};
            float *const moved[2] = {extents.start, extents.end};
            for (int32_t p = 0; p < 2; ++p)
            {
                float delta[3];
                Vec3Sub(points[p], skelMat.origin, delta);
                for (int32_t row = 0; row < 3; ++row)
                    moved[p][row] = Vec3Dot(delta, skelMat.axis[row]);
            }
        }
        CM_CalcTraceExtents(&extents);
        if (XModelTraceCollSurf(surf, extents, results))
            partIndex = surf->boneIdx;
    }
    return partIndex;
}

// jb_mp_s: 0x10345DD0
void XModelTraceLineAnimatedPartBits(const DObj_s *obj, uint32_t modelIndex, int32_t baseBoneIndex,
                                     int32_t contentmask, uint32_t *partBits)
{
    const XModel *model = obj->models[modelIndex];
    if (model->collLod < 0)
        return;
    for (int32_t i = 0; i < model->numCollSurfs; ++i)
    {
        const XModelCollSurf_s *surf = &model->collSurfs[i];
        const uint32_t bone = (uint32_t)(baseBoneIndex + surf->boneIdx);
        if ((surf->contents & contentmask) && !PartBits_Test(obj->hidePartBits, bone))
            PartBits_Set(partBits, bone);
    }
}

} // namespace qos
