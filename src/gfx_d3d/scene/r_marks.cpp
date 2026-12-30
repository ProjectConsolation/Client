// Cuts the surfaces of the world, of static models and of entities for impact marks.

#include "r_marks.h"

#include "r_scene_local.h"
#include "qcommon/state_structs.h"
#include "xanim/xanim_math.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace qos
{

constexpr int32_t CLIP_PLANE_COUNT = 6;
constexpr int32_t MAX_CLIPPED_POINTS = 9; // a triangle and one more point for each plane
constexpr float MARK_FACING_DOT = 0.707f; // 0x10576430
constexpr int32_t MAX_MARK_WORLD_SURFACES = 256;
constexpr int32_t MAX_MARK_STATIC_MODELS = 32;
constexpr int32_t MAX_MARK_MODEL_SURFACES = 64;
constexpr uint8_t NO_MARK_LIGHTMAP = 31;
constexpr int32_t CON_CHANNEL_MARKS = 14;

// Material::gameFlags and stateFlags
constexpr uint32_t GAMEFLAG_MARK_LIGHTMAP = 0x02; // the mark is made for surfaces with a lightmap
constexpr uint32_t GAMEFLAG_NO_MARKS = 0x04;
constexpr uint32_t GAMEFLAG_MARK_REFLECTION = 0x10; // for surfaces with a reflection probe
constexpr uint32_t STATEFLAG_NO_MARKS = 0x04;

struct MarkMatrix // rows are axes, the last one is the origin
{
    float m[4][3];
};

// All that has been cut and not yet handed over.
struct MarkInfo
{
    const FxMarkFragments &fragments;
    FxMarkFragmentsCallback callback;
    void *callbackContext;
    float planes[CLIP_PLANE_COUNT][4];
    float mins[3], maxs[3];
    int32_t triCount = 0;
    int32_t pointCount = 0;
    FxMarkTri tris[FX_MARK_MAX_TRIS];
    FxMarkPoint points[FX_MARK_MAX_POINTS];
};

static void HandOver(MarkInfo *info, const float *origin, const float *texCoordAxis)
{
    if (info->triCount && info->pointCount)
        info->callback(info->callbackContext, info->triCount, info->tris, info->pointCount, info->points, origin, texCoordAxis);
    info->triCount = 0;
    info->pointCount = 0;
}

static bool MaterialTakesMarks(const Material *material)
{
    return !(material->gameFlags & GAMEFLAG_NO_MARKS) && !(material->stateFlags & STATEFLAG_NO_MARKS);
}

static void UnpackNormal(uint32_t packed, float *out)
{
    const double scale = ((double)(packed >> 24) + 192.0) / 32385.0;
    for (int32_t i = 0; i < 3; ++i)
        out[i] = (float)(((double)(packed >> 8 * i & 0xFF) - 127.0) * scale);
}

// ---- clipping ----

// Points are any struct of floats that starts with a place. Returns the number of points that are left.
// jb_mp_s: 0x10368BB0 (world), 0x10368EB0 (models)
template <typename Point>
static int32_t R_ChopPolyBehindPlane(const Point *in, int32_t inCount, const float *plane, Point *out)
{
    constexpr float epsilon = 0.5f;
    constexpr int32_t floatCount = sizeof(Point) / sizeof(float);
    enum Side : int32_t { SIDE_FRONT, SIDE_BACK, SIDE_ON };
    float dists[MAX_CLIPPED_POINTS + 1];
    Side sides[MAX_CLIPPED_POINTS + 1];
    int32_t counts[3] = {};
    for (int32_t i = 0; i < inCount; ++i)
    {
        dists[i] = Dot3((const float *)&in[i], plane) - plane[3];
        sides[i] = dists[i] > epsilon ? SIDE_FRONT : dists[i] >= -epsilon ? SIDE_ON : SIDE_BACK;
        ++counts[sides[i]];
    }
    dists[inCount] = dists[0];
    sides[inCount] = sides[0];
    if (!counts[SIDE_FRONT])
        return 0;
    if (!counts[SIDE_BACK])
    {
        std::copy_n(in, inCount, out);
        return inCount;
    }
    int32_t outCount = 0;
    for (int32_t i = 0; i < inCount; ++i)
    {
        if (sides[i] != SIDE_BACK)
            out[outCount++] = in[i];
        if (sides[i] == SIDE_ON || sides[i + 1] == SIDE_ON || sides[i + 1] == sides[i])
            continue;
        const float fraction = dists[i] / (dists[i] - dists[i + 1]);
        const float *from = (const float *)&in[i];
        const float *to = (const float *)&in[(i + 1) % inCount];
        float *result = (float *)&out[outCount++];
        for (int32_t k = 0; k < floatCount; ++k)
            result[k] = (to[k] - from[k]) * fraction + from[k];
    }
    return outCount;
}

// The part of a triangle inside of the box of the mark, in points[return value's half]. 0: nothing is left.
template <typename Point>
static int32_t ClipTriangle(const MarkInfo &info, Point (&points)[2][MAX_CLIPPED_POINTS], const Point **result)
{
    int32_t count = 3;
    for (int32_t i = 0; i < CLIP_PLANE_COUNT; ++i)
    {
        count = R_ChopPolyBehindPlane(points[i & 1], count, info.planes[i], points[~i & 1]);
        if (!count)
            return 0;
    }
    *result = points[CLIP_PLANE_COUNT & 1];
    return count;
}

static bool IsTriangleRejected(const float *markDir, const float *a, const float *b, const float *c)
{
    const float side0[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
    const float side1[3] = { c[0] - b[0], c[1] - b[1], c[2] - b[2] };
    float normal[3];
    Cross3(side0, side1, normal);
    Normalize3(normal);
    return Dot3(markDir, normal) < MARK_FACING_DOT;
}

// Makes a fan of triangles. False: no room. It asks for three times the triangles, as in the DLL.
static bool AddFan(MarkInfo *info, int32_t pointCount, const GfxMarkContext &context)
{
    if (pointCount > info->fragments.maxPoints - info->pointCount || 3 * pointCount - 6 > info->fragments.maxTris - info->triCount)
        return false;
    for (int32_t i = 2; i < pointCount; ++i)
    {
        FxMarkTri &tri = info->tris[info->triCount++];
        tri.indices[0] = (uint16_t)(info->pointCount + i - 1);
        tri.indices[1] = (uint16_t)(info->pointCount + i);
        tri.indices[2] = (uint16_t)info->pointCount;
        tri.context = context;
    }
    return true;
}

// ---- the world ----

struct WorldClipPoint
{
    float xyz[3];
    float weights[3]; // of the triangle's corners
};

// jb_mp_s: 0x10369870
static bool R_MarkFragments_WorldBrushes(MarkInfo *info)
{
    const FxMarkFragments &fragments = info->fragments;
    const bool wantsLightmap = (fragments.material->gameFlags & GAMEFLAG_MARK_LIGHTMAP) != 0;
    const bool wantsReflection = (fragments.material->gameFlags & GAMEFLAG_MARK_REFLECTION) != 0;
    std::vector<uint32_t> surfaces;
    R_BoxSurfaces(info->mins, info->maxs, &surfaces);
    std::erase_if(surfaces, [](uint32_t index) { return !MaterialTakesMarks(g_world->surfaces[index].material); });
    if (surfaces.size() > MAX_MARK_WORLD_SURFACES)
        surfaces.resize(MAX_MARK_WORLD_SURFACES);
    for (const uint32_t index : surfaces)
    {
        const GfxSurface &surface = g_world->surfaces[index];
        if (wantsLightmap != (surface.lightmapIndex != NO_MARK_LIGHTMAP) || wantsReflection != (surface.reflectionProbeIndex != 0))
            continue;
        const GfxMarkContext context = { surface.lightmapIndex, surface.primaryLightIndex, surface.reflectionProbeIndex,
            MARK_MODEL_TYPE_WORLD_BRUSH, 0 };
        const GfxWorldVertex *verts = &g_world->vd.vertices[surface.tris.firstVertex];
        const uint16_t *indices = &g_world->indices[surface.tris.baseIndex];
        for (int32_t tri = 0; tri < surface.tris.triCount; ++tri, indices += 3)
        {
            const GfxWorldVertex *corners[3] = { &verts[indices[0]], &verts[indices[1]], &verts[indices[2]] };
            if (IsTriangleRejected(fragments.axis[0], corners[0]->xyz, corners[1]->xyz, corners[2]->xyz))
                continue;
            WorldClipPoint points[2][MAX_CLIPPED_POINTS];
            for (int32_t i = 0; i < 3; ++i)
            {
                points[0][i] = {};
                Copy3(corners[i]->xyz, points[0][i].xyz);
                points[0][i].weights[i] = 1.0f;
            }
            const WorldClipPoint *clipped;
            const int32_t count = ClipTriangle(*info, points, &clipped);
            if (!count)
                continue;
            if (!AddFan(info, count, context))
                return false;
            float normals[3][3];
            for (int32_t i = 0; i < 3; ++i)
                UnpackNormal(corners[i]->normal, normals[i]);
            for (int32_t i = 0; i < count; ++i)
            {
                FxMarkPoint &point = info->points[info->pointCount++];
                const float *weights = clipped[i].weights;
                Copy3(clipped[i].xyz, point.xyz);
                for (int32_t k = 0; k < 2; ++k)
                    point.lmapCoord[k] = weights[0] * corners[0]->lmapCoord[k] + weights[1] * corners[1]->lmapCoord[k]
                        + weights[2] * corners[2]->lmapCoord[k];
                for (int32_t k = 0; k < 3; ++k)
                    point.normal[k] = weights[0] * normals[0][k] + weights[1] * normals[1][k] + weights[2] * normals[2][k];
            }
        }
        HandOver(info, fragments.origin, fragments.axis[1]);
    }
    return true;
}

// ---- models ----

static void TransformPoint(const MarkMatrix &matrix, const float *in, float *out)
{
    for (int32_t k = 0; k < 3; ++k)
        out[k] = in[0] * matrix.m[0][k] + in[1] * matrix.m[1][k] + in[2] * matrix.m[2][k] + matrix.m[3][k];
}

static void TransformDir(const MarkMatrix &matrix, const float *in, float *out)
{
    for (int32_t k = 0; k < 3; ++k)
        out[k] = in[0] * matrix.m[0][k] + in[1] * matrix.m[1][k] + in[2] * matrix.m[2][k];
}

// Triangles of a model whose vertices one matrix moves. False: no room. jb_mp_s: 0x1036A7B0, 0x10368540, 0x1036A0A0, 0x103694D0
static bool MarkModelTriangles(MarkInfo *info, const uint16_t *indices, int32_t triCount, const GfxPackedVertex *verts,
    const MarkMatrix &matrix, const MarkMatrix &normalMatrix, const GfxMarkContext &context)
{
    static_assert(sizeof(FxMarkPoint) == 8 * sizeof(float));
    for (int32_t tri = 0; tri < triCount; ++tri, indices += 3)
    {
        FxMarkPoint points[2][MAX_CLIPPED_POINTS];
        for (int32_t i = 0; i < 3; ++i)
            TransformPoint(matrix, verts[indices[i]].xyz, points[0][i].xyz);
        if (IsTriangleRejected(info->fragments.axis[0], points[0][0].xyz, points[0][1].xyz, points[0][2].xyz))
            continue;
        for (int32_t i = 0; i < 3; ++i)
        {
            uint32_t packed;
            memcpy(&packed, verts[indices[i]].normal, sizeof(packed));
            float normal[3];
            UnpackNormal(packed, normal);
            TransformDir(normalMatrix, normal, points[0][i].normal);
            points[0][i].lmapCoord[0] = points[0][i].lmapCoord[1] = 0.0f;
        }
        const FxMarkPoint *clipped;
        const int32_t count = ClipTriangle(*info, points, &clipped);
        if (!count)
            continue;
        if (!AddFan(info, count, context))
            return false;
        std::copy_n(clipped, count, &info->points[info->pointCount]);
        info->pointCount += count;
    }
    return true;
}

// jb_mp_s: 0x1036BAE0, 0x1036BA20
static bool R_MarkFragments_StaticModels(MarkInfo *info)
{
    std::vector<uint32_t> models;
    R_BoxStaticModels(info->mins, info->maxs, &models);
    if (models.size() > MAX_MARK_STATIC_MODELS)
        models.resize(MAX_MARK_STATIC_MODELS);
    for (const uint32_t index : models)
    {
        const GfxStaticModelDrawInst &inst = g_world->smodelDrawInsts[index];
        MarkMatrix normalMatrix{}, matrix{};
        for (int32_t row = 0; row < 3; ++row)
        {
            for (int32_t k = 0; k < 3; ++k)
            {
                normalMatrix.m[row][k] = inst.placement.axis[row][k];
                matrix.m[row][k] = inst.placement.axis[row][k] * inst.placement.scale;
            }
            matrix.m[3][row] = inst.placement.origin[row];
        }
        const XModelLodInfo &lodInfo = inst.model->lodInfo[0];
        for (int32_t i = 0; i < std::min<int32_t>(lodInfo.numsurfs, MAX_MARK_MODEL_SURFACES); ++i)
        {
            if (!MaterialTakesMarks(inst.model->materialHandles[lodInfo.surfIndex + i]))
                continue;
            const XSurface &surface = inst.model->surfs[lodInfo.surfIndex + i];
            const GfxMarkContext context = { NO_MARK_LIGHTMAP, g_world->smodelInsts[index].primaryLightIndex, inst.reflectionProbeIndex,
                (uint8_t)(i | MARK_MODEL_TYPE_WORLD_MODEL), (uint16_t)index };
            if (!MarkModelTriangles(info, surface.triIndices, surface.triCount, surface.verts0, matrix, normalMatrix, context))
                return false;
        }
        HandOver(info, info->fragments.origin, info->fragments.axis[1]);
    }
    return true;
}

// The inverse of a bone's place. jb_mp_s: 0x101101F0
static MarkMatrix InvertBone(const float (*axis)[3], const float *origin)
{
    MarkMatrix out;
    for (int32_t row = 0; row < 3; ++row)
        for (int32_t k = 0; k < 3; ++k)
            out.m[row][k] = axis[k][row];
    for (int32_t k = 0; k < 3; ++k)
        out.m[3][k] = -Dot3(origin, axis[k]);
    return out;
}

// The triangles that one bone moves. They are kept relative to the bone. jb_mp_s: 0x1036ADC0
static bool MarkBoneTriangles(MarkInfo *info, const DObjAnimMat &bone, const DObjAnimMat &baseMat, const XSurface &surface,
    const uint16_t *indices, int32_t triCount, const GfxMarkContext &context)
{
    float boneAxis[3][3], baseAxis[3][3], boneOrigin[3];
    anim_math::ConvertQuatToMat(bone.quat, bone.transWeight, boneAxis);
    anim_math::ConvertQuatToMat(baseMat.quat, baseMat.transWeight, baseAxis);
    for (int32_t k = 0; k < 3; ++k)
        boneOrigin[k] = info->fragments.viewOffset[k] + bone.trans[k];
    const MarkMatrix toBase = InvertBone(baseAxis, baseMat.trans);
    MarkMatrix matrix;
    for (int32_t row = 0; row < 4; ++row)
        for (int32_t k = 0; k < 3; ++k)
            matrix.m[row][k] = toBase.m[row][0] * boneAxis[0][k] + toBase.m[row][1] * boneAxis[1][k] + toBase.m[row][2] * boneAxis[2][k]
                + (row == 3 ? boneOrigin[k] : 0.0f);
    const int32_t firstPoint = info->pointCount;
    if (!MarkModelTriangles(info, indices, triCount, surface.verts0, matrix, matrix, context))
        return false;
    if (info->pointCount == firstPoint)
        return true;
    const MarkMatrix toBone = InvertBone(boneAxis, boneOrigin);
    for (int32_t i = firstPoint; i < info->pointCount; ++i)
    {
        const FxMarkPoint point = info->points[i];
        TransformPoint(toBone, point.xyz, info->points[i].xyz);
        TransformDir(toBone, point.normal, info->points[i].normal);
    }
    float origin[3], texCoordAxis[3];
    TransformPoint(toBone, info->fragments.origin, origin);
    TransformDir(toBone, info->fragments.axis[1], texCoordAxis);
    HandOver(info, origin, texCoordAxis);
    return true;
}

// The surfaces of the nearest level of detail that are not bent by several bones. jb_mp_s: 0x1036B890
static bool R_MarkFragments_AnimatedXModel(MarkInfo *info, const XModel &model, const DObjAnimMat *bones, const uint32_t *hideBits,
    int32_t firstBone, GfxMarkContext context)
{
    const XModelLodInfo &lodInfo = model.lodInfo[0];
    for (int32_t i = 0; i < lodInfo.numsurfs; ++i)
    {
        const XSurface &surface = model.surfs[lodInfo.surfIndex + i];
        if (surface.deformed || !MaterialTakesMarks(model.materialHandles[lodInfo.surfIndex + i]))
            continue;
        const uint16_t *indices = surface.triIndices;
        for (int32_t k = 0; k < surface.vertListCount; ++k)
        {
            const XRigidVertList &list = surface.vertList[k];
            const int32_t boneIndex = list.boneOffset >> 6;
            const int32_t bit = firstBone + boneIndex;
            // The DLL does not step over the triangles of a hidden bone; the bones behind it then get the wrong ones.
            if (hideBits[bit >> 5] & 0x80000000u >> (bit & 31))
                continue;
            context.lmapIndex = (uint8_t)boneIndex;
            if (!MarkBoneTriangles(info, bones[firstBone + boneIndex], model.baseMat[boneIndex], surface, indices, list.triCount, context))
                return false;
            indices += 3 * list.triCount;
        }
    }
    return true;
}

// jb_mp_s: 0x1025B470, 0x1036BD50, 0x1036BC70
static bool R_MarkFragments_Entities(MarkInfo *info)
{
    if (!g_sceneHost.getMarkEntity || !g_sceneHost.calcPose)
        return true;
    int32_t found = 0;
    // Those before are players; 12 in the DLL.
    for (uint32_t entnum = (uint32_t)com_playerSlots; entnum < FX_MARK_ENTITY_LIMIT; ++entnum)
    {
        GfxSceneHost::MarkEntity entity{};
        if (!g_sceneHost.getMarkEntity(entnum, &entity) || !entity.obj)
            continue;
        const float *origin = info->fragments.origin;
        const float delta[3] = { origin[0] - entity.origin[0], origin[1] - entity.origin[1], origin[2] - entity.origin[2] };
        const float reach = entity.obj->radius + info->fragments.radius;
        if (Dot3(delta, delta) > reach * reach)
            continue;
        if (found++ == FX_MARK_MAX_MODELS)
            break;
        DObj_s *obj = entity.obj;
        const int8_t lods[DOBJ_MAX_SUBMODELS] = {};
        uint32_t partBits[DOBJ_MAX_PART_BITS], hideBits[DOBJ_MAX_PART_BITS];
        DObjGetSurfaces(obj, partBits, lods);
        DObjCompleteHierarchyBits(obj, partBits);
        const DObjAnimMat *bones = g_sceneHost.calcPose(entity.pose, obj, partBits);
        if (!bones)
            continue;
        DObjGetHidePartBits(obj, hideBits);
        int32_t firstBone = 0;
        for (int32_t m = 0; m < obj->numModels; ++m)
        {
            const GfxMarkContext context = { 0, 0, 0, (uint8_t)(m | MARK_MODEL_TYPE_ENT_MODEL), (uint16_t)entnum };
            if (!R_MarkFragments_AnimatedXModel(info, *obj->models[m], bones, hideBits, firstBone, context))
                return false;
            firstBone += obj->models[m]->numBones;
        }
    }
    return true;
}

// ---- begin ----

// jb_mp_s: 0x10369400, 0x10367AD0
static void SetupBox(MarkInfo *info)
{
    const FxMarkFragments &fragments = info->fragments;
    for (int32_t k = 0; k < 3; ++k)
    {
        const float extent = (fabsf(fragments.axis[0][k]) + fabsf(fragments.axis[1][k]) + fabsf(fragments.axis[2][k])) * fragments.radius;
        info->mins[k] = fragments.origin[k] - extent;
        info->maxs[k] = fragments.origin[k] + extent;
    }
    for (int32_t i = 0; i < CLIP_PLANE_COUNT; ++i)
    {
        float *plane = info->planes[i];
        for (int32_t k = 0; k < 3; ++k)
            plane[k] = i & 1 ? -fragments.axis[i / 2][k] : fragments.axis[i / 2][k];
        plane[3] = Dot3(plane, fragments.origin) - fragments.radius;
    }
}

void R_MarkFragments(const FxMarkFragments &fragments, FxMarkFragmentsCallback callback, void *callbackContext)
{
    if (!g_world || !fragments.material)
        return;
    MarkInfo info = { fragments, callback, callbackContext };
    SetupBox(&info);
    bool fits;
    if (fragments.against == MARK_FRAGMENTS_AGAINST_BRUSHES)
        fits = R_MarkFragments_WorldBrushes(&info);
    else
        fits = R_MarkFragments_StaticModels(&info) && (!fragments.againstEntities || R_MarkFragments_Entities(&info));
    if (!fits)
        R_Printf(CON_CHANNEL_MARKS, "R_MarkFragments: Too many triangles to mark, max %d radius %.2f at %.2f %.2f %.2f\n",
            fragments.maxTris, fragments.radius, fragments.origin[0], fragments.origin[1], fragments.origin[2]);
}

// ---- drawing ----

void R_GenerateMarkVertsForModels()
{
    FX_GenerateMarkVertsForStaticModels(g_world->smodelVisData[SCENE_VIEW_CAMERA]);
    uint32_t indexCount = 0;
    if (!FX_BeginGeneratingMarkVertsForEntModels(&indexCount))
        return;
    for (int32_t i = 0; i < scene.dobjCount; ++i)
    {
        const GfxSceneEntity &entity = scene.dobjs[i];
        if (entity.entnum == ENTITYNUM_NONE_SCENE || scene.dobjVis[SCENE_VIEW_CAMERA][i] != 1 || !entity.lightingHandle
            || !entity.obj->skel.mat)
            continue;
        const FxMarkEntLighting lighting = { *entity.lightingHandle, entity.reflectionProbe, entity.primaryLight };
        FX_GenerateMarkVertsForEntDObj((int32_t)entity.entnum, &indexCount, lighting, entity.obj->models, entity.obj->numModels,
            entity.obj->skel.mat);
    }
    for (int32_t i = 0; i < scene.modelCount; ++i)
    {
        const GfxSceneModel &model = scene.models[i];
        if (model.entnum == ENTITYNUM_NONE_SCENE || scene.modelVis[SCENE_VIEW_CAMERA][i] != 1 || !model.lightingHandle)
            continue;
        static_assert(sizeof(FxScaledPlacement) == sizeof(GfxScaledPlacement));
        const FxMarkEntLighting lighting = { *model.lightingHandle, model.reflectionProbe, model.primaryLight };
        FX_GenerateMarkVertsForEntXModel((int32_t)model.entnum, &indexCount, lighting, (const FxScaledPlacement *)&model.placement);
    }
    FX_EndGeneratingMarkVertsForEntModels();
}

} // namespace qos
