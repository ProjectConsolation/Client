// Models in the scene: pose, bounds, level of detail, and the skinned vertices of what moves.

#include "r_scene_local.h"

#include <algorithm>
#include <cfloat>

namespace qos
{

void R_TransformBounds(const GfxScaledPlacement &placement, const float *mins, const float *maxs, float *outMins, float *outMaxs)
{
    GfxMatrix matrix;
    MatrixForPlacement(placement, &matrix);
    for (int32_t k = 0; k < 3; ++k)
    {
        outMins[k] = outMaxs[k] = matrix.m[3][k];
        for (int32_t row = 0; row < 3; ++row)
        {
            const float a = matrix.m[row][k] * mins[row];
            const float b = matrix.m[row][k] * maxs[row];
            outMins[k] += std::min(a, b);
            outMaxs[k] += std::max(a, b);
        }
    }
}

static GfxModelSurface *AllocModelSurfaces(int32_t count, int32_t *first)
{
    GfxSceneFrame &frame = R_GetSceneFrame();
    if (frame.modelSurfaceCount + count > MAX_MODEL_SURFACES)
        return nullptr;
    *first = frame.modelSurfaceCount;
    frame.modelSurfaceCount += count;
    return &frame.modelSurfaces[*first];
}

// ---- animated objects ----

// jb_mp_s: 0x1036EA00
bool R_UpdateSceneDObj(GfxSceneEntity *entity)
{
    if (entity->surfaceCount)
        return entity->surfaceCount > 0;
    DObj_s *obj = entity->obj;
    entity->surfaceCount = -1;
    DObjGetLods(obj, entity->origin, entity->scale, entity->lods);
    uint32_t partBits[DOBJ_MAX_PART_BITS];
    const int32_t surfaceCount = DObjGetSurfaces(obj, partBits, entity->lods);
    if (!surfaceCount)
        return false;
    if (g_sceneHost.calcPose)
    {
        DObjCompleteHierarchyBits(obj, partBits);
        if (!g_sceneHost.calcPose(entity->pose, obj, partBits))
            return false;
    }
    if (!obj->skel.mat || !DObjSkelAreBonesUpToDate(obj, partBits))
        return false;
    DObjGetSkelBounds(obj, partBits, scene.def.viewOffset, entity->mins, entity->maxs);
    if (entity->mins[0] > entity->maxs[0])
        return false;
    entity->surfaceCount = surfaceCount;
    return true;
}

// A rotation matrix with the axes in its rows.
static void AxisToQuat(const float (*axis)[4], float *quat)
{
    const float trace = axis[0][0] + axis[1][1] + axis[2][2];
    if (trace > 0.0f)
    {
        const float s = sqrtf(trace + 1.0f) * 2.0f;
        quat[3] = 0.25f * s;
        quat[0] = (axis[1][2] - axis[2][1]) / s;
        quat[1] = (axis[2][0] - axis[0][2]) / s;
        quat[2] = (axis[0][1] - axis[1][0]) / s;
        return;
    }
    int32_t i = axis[1][1] > axis[0][0] ? 1 : 0;
    if (axis[2][2] > axis[i][i])
        i = 2;
    const int32_t j = (i + 1) % 3, k = (i + 2) % 3;
    const float s = sqrtf(std::max(axis[i][i] - axis[j][j] - axis[k][k] + 1.0f, 1e-12f)) * 2.0f;
    quat[i] = 0.25f * s;
    quat[3] = (axis[j][k] - axis[k][j]) / s;
    quat[j] = (axis[i][j] + axis[j][i]) / s;
    quat[k] = (axis[i][k] + axis[k][i]) / s;
}

static void TransformPoint(const DObjSkelMat &mat, const float *in, float *out)
{
    for (int32_t k = 0; k < 3; ++k)
        out[k] = in[0] * mat.axis[0][k] + in[1] * mat.axis[1][k] + in[2] * mat.axis[2][k] + mat.origin[k];
}

// A packed unit vector: three bytes from 0 to 254 around 127, and a scale in the fourth.
static void UnpackUnitVec(const uint8_t *packed, float *out)
{
    const float scale = ((float)packed[3] + 192.0f) / 32385.0f;
    for (int32_t k = 0; k < 3; ++k)
        out[k] = ((float)packed[k] - 127.0f) * scale;
}

// jb_mp_s: 0x10394A90
static void RotateAndPackUnitVec(const DObjSkelMat &mat, const uint8_t *in, uint8_t *out)
{
    float vec[3];
    UnpackUnitVec(in, vec);
    for (int32_t k = 0; k < 3; ++k)
    {
        const float rotated = vec[0] * mat.axis[0][k] + vec[1] * mat.axis[1][k] + vec[2] * mat.axis[2][k];
        out[k] = (uint8_t)std::clamp(std::lrint(rotated * 127.0f + 127.0f), 0l, 255l);
    }
    out[3] = 63;
}

// normalMat: a vertex on several bones takes its normal from the first one alone. isSimple: all normals and tangents
// are the same.
static void SkinVertex(const DObjSkelMat &mat, const DObjSkelMat &normalMat, const GfxPackedVertex &in, bool isSimple,
    GfxPackedVertex *out)
{
    *out = in;
    TransformPoint(mat, in.xyz, out->xyz);
    if (isSimple)
    {
        static const uint8_t normal[4] = { 0x7F, 0xFE, 0x7F, 0x3F };
        static const uint8_t tangent[4] = { 0x7F, 0x7F, 0xFE, 0x3F };
        memcpy(out->normal, normal, sizeof(out->normal));
        memcpy(out->tangent, tangent, sizeof(out->tangent));
        return;
    }
    RotateAndPackUnitVec(normalMat, in.normal, out->normal);
    RotateAndPackUnitVec(normalMat, in.tangent, out->tangent);
}

// boneOffset values count matrices of 64 bytes.
static const DObjSkelMat &GetBoneMat(const DObjSkelMat *mats, uint32_t boneOffset)
{
    return *(const DObjSkelMat *)((const uint8_t *)mats + boneOffset);
}

// jb_mp_s: 0x10395960
static void R_SkinXSurfaceRigid(const XSurface &surface, const DObjSkelMat *mats, GfxPackedVertex *out)
{
    const GfxPackedVertex *in = surface.verts0;
    int32_t left = surface.vertCount;
    for (int32_t i = 0; i < surface.vertListCount; ++i)
    {
        const XRigidVertList &list = surface.vertList[i];
        const DObjSkelMat &mat = GetBoneMat(mats, list.boneOffset);
        for (int32_t k = 0; k < list.vertCount && left > 0; ++k, --left)
            SkinVertex(mat, mat, *in++, false, out++);
    }
}

// The first bone has what the others leave. Weights are 16-bit fractions.
// jb_mp_s: 0x103968F0, 0x10396550 (one bone), 0x103961C0, 0x10395E30, 0x10395AA0 (four); simple: 0x103955B0 and on
static void R_SkinXSurfaceWeight(const XSurface &surface, const DObjSkelMat *mats, bool isSimple, GfxPackedVertex *out)
{
    const GfxPackedVertex *in = surface.verts0;
    const uint16_t *blend = surface.vertInfo.vertsBlend;
    for (int32_t boneCount = 1; boneCount <= 4; ++boneCount)
    {
        for (int32_t i = 0; i < surface.vertInfo.vertCount[boneCount - 1]; ++i)
        {
            const DObjSkelMat &firstMat = GetBoneMat(mats, blend[0]);
            DObjSkelMat mat = firstMat;
            float firstWeight = 1.0f;
            for (int32_t bone = 1; bone < boneCount; ++bone)
                firstWeight -= (float)blend[2 * bone] / 65536.0f;
            if (boneCount > 1)
            {
                for (float &value : mat.origin)
                    value *= firstWeight;
                for (auto &row : mat.axis)
                    for (float &value : row)
                        value *= firstWeight;
                for (int32_t bone = 1; bone < boneCount; ++bone)
                {
                    const DObjSkelMat &other = GetBoneMat(mats, blend[2 * bone - 1]);
                    const float weight = (float)blend[2 * bone] / 65536.0f;
                    for (int32_t k = 0; k < 3; ++k)
                    {
                        mat.origin[k] += other.origin[k] * weight;
                        for (int32_t row = 0; row < 3; ++row)
                            mat.axis[row][k] += other.axis[row][k] * weight;
                    }
                }
            }
            SkinVertex(mat, firstMat, *in++, isSimple, out++);
            blend += 2 * boneCount - 1;
        }
    }
}

// Whether a surface has a bone that is hidden. Bit 0 of the first word is the highest.
static bool IsSurfaceHidden(const XSurface &surface, const uint32_t *hideBits, int32_t firstBone)
{
    const int32_t words = firstBone >> 5, shift = firstBone & 31;
    for (int32_t i = words; i < DOBJ_MAX_PART_BITS; ++i)
    {
        uint32_t bits = surface.partBits[i - words] >> shift;
        if (shift && i > words)
            bits |= surface.partBits[i - words - 1] << (32 - shift);
        if (bits & hideBits[i])
            return true;
    }
    return false;
}

// Surfaces on one bone keep their buffers and get a placement; the others are skinned here.
// jb_mp_s: 0x10370510, 0x103700D0
// SUQOS: DEVIATION - on this thread, into memory that the back end copies to its vertex buffer. The DLL also keeps the
// vertices of the frame before, for motion blur.
bool R_SkinSceneDObj(GfxSceneEntity *entity)
{
    if (entity->firstSurface >= 0)
        return true;
    DObj_s *obj = entity->obj;
    GfxModelSurface *out = AllocModelSurfaces(entity->surfaceCount, &entity->firstSurface);
    if (!out)
    {
        entity->firstSurface = -1;
        return false;
    }
    uint32_t partBits[DOBJ_MAX_PART_BITS];
    DObjGetSurfaces(obj, partBits, entity->lods);
    uint32_t hideBits[DOBJ_MAX_PART_BITS];
    DObjGetHidePartBits(obj, hideBits);
    std::vector<DObjSkelMat> mats(obj->numBones);
    DObjGetSkelMats(obj, partBits, mats.data());
    GfxSceneFrame &frame = R_GetSceneFrame();
    bool isSimple = false;
    if (g_isLowQuality)
    {
        const float *eye = g_xmodelLodParms.viewOrigin;
        const float delta[3] = { eye[0] - entity->origin[0], eye[1] - entity->origin[1], eye[2] - entity->origin[2] };
        isSimple = sqrtf(Dot3(delta, delta)) > 350.0f;
    }
    int32_t firstBone = 0;
    bool anyVisible = false;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        const XModel *model = obj->models[m];
        const int32_t lod = entity->lods[m];
        if (lod >= 0)
        {
            const XModelLodInfo &lodInfo = model->lodInfo[lod];
            const XSurface *surfaces = &model->surfs[lodInfo.surfIndex];
            for (int32_t i = 0; i < lodInfo.numsurfs; ++i, ++out)
            {
                const XSurface &surface = surfaces[i];
                *out = {};
                out->surface = &surface;
                out->fadeAlpha = 1.0f;
                out->kind = MODEL_SURF_HIDDEN;
                if (!surface.vertCount || !surface.verts0 || IsSurfaceHidden(surface, hideBits, firstBone))
                    continue;
                const DObjSkelMat *modelMats = &mats[firstBone];
                if (!surface.deformed && surface.vertListCount == 1)
                {
                    const DObjSkelMat &mat = GetBoneMat(modelMats, surface.vertList[0].boneOffset);
                    out->kind = MODEL_SURF_RIGID;
                    AxisToQuat(mat.axis, out->placement.quat);
                    for (int32_t k = 0; k < 3; ++k)
                        out->placement.origin[k] = mat.origin[k] + scene.def.viewOffset[k];
                    out->placement.scale = 1.0f;
                }
                else
                {
                    if (frame.skinnedVertCount + surface.vertCount > MAX_SKINNED_VERTS)
                        continue;
                    out->kind = MODEL_SURF_SKINNED;
                    out->skinnedVertex = frame.skinnedVertCount;
                    GfxPackedVertex *verts = &frame.skinnedVerts[frame.skinnedVertCount];
                    frame.skinnedVertCount += surface.vertCount;
                    if (surface.deformed)
                        R_SkinXSurfaceWeight(surface, modelMats, isSimple, verts);
                    else
                        R_SkinXSurfaceRigid(surface, modelMats, verts);
                }
                anyVisible = true;
            }
        }
        firstBone += model->numBones;
    }
    return anyVisible;
}

// ---- models without bones, brush models ----

static bool R_AddRigidModelSurfaces(const XModel *model, int32_t lod, const GfxScaledPlacement &placement, int32_t *firstSurface)
{
    const XModelLodInfo &lodInfo = model->lodInfo[lod];
    GfxModelSurface *out = AllocModelSurfaces(lodInfo.numsurfs, firstSurface);
    if (!out)
        return false;
    for (int32_t i = 0; i < lodInfo.numsurfs; ++i)
    {
        out[i] = {};
        out[i].kind = MODEL_SURF_RIGID;
        out[i].surface = &model->surfs[lodInfo.surfIndex + i];
        out[i].fadeAlpha = 1.0f;
        out[i].placement = placement;
    }
    return true;
}

// jb_mp_s: 0x10443860
bool R_SetupSceneModel(GfxSceneModel *model)
{
    if (model->firstSurface >= 0)
        return true;
    const float *origin = model->placement.origin;
    const float delta[3] = { g_xmodelLodParms.viewOrigin[0] - origin[0], g_xmodelLodParms.viewOrigin[1] - origin[1],
        g_xmodelLodParms.viewOrigin[2] - origin[2] };
    const float dist = sqrtf(Dot3(delta, delta)) * g_xmodelLodParms.scale + g_xmodelLodParms.bias;
    model->lod = -1;
    for (int32_t lod = 0; lod < model->model->numLods && model->lod < 0; ++lod)
        if (model->model->lodInfo[lod].dist * model->placement.scale > dist)
            model->lod = lod;
    return model->lod >= 0 && R_AddRigidModelSurfaces(model->model, model->lod, model->placement, &model->firstSurface);
}

// jb_mp_s: 0x103A46A0
bool R_SetupSceneBrush(GfxSceneBrush *brush)
{
    if (brush->firstSurface >= 0)
        return true;
    GfxSceneFrame &frame = R_GetSceneFrame();
    const GfxBrushModel &model = g_world->models[brush->brushModel];
    if (model.startSurfIndex < 0 || !model.surfaceCount || frame.bmodelSurfaceCount + model.surfaceCount > MAX_BMODEL_SURFACES)
        return false;
    brush->firstSurface = frame.bmodelSurfaceCount;
    for (int32_t i = 0; i < model.surfaceCount; ++i)
        frame.bmodelSurfaces[frame.bmodelSurfaceCount++] = { brush->placement, &g_world->surfaces[model.startSurfIndex + i] };
    return true;
}

} // namespace qos
