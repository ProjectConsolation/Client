// Impact marks.
// Every function follows jb_mp_s.dll 1.1; the names are those of the Wii version.

#include "fx_marks.h"

#include "fx_math.h"

#include <algorithm>
#include <cassert>
#include <mutex>

namespace qos
{

FxMarksSystem fx_marksSystem;

static FxMarkFragmentsFunc fx_markFragments;
static std::recursive_mutex fx_marksLock; // 0x114DAC10

void FX_SetMarkFragments(FxMarkFragmentsFunc markFragments)
{
    fx_markFragments = markFragments;
}

static FxMark *FX_MarkFromHandle(FxMarksSystem *marksSystem, uint16_t handle)
{
    return &marksSystem->marks[handle];
}

static uint16_t FX_MarkToHandle(const FxMarksSystem *marksSystem, const FxMark *mark)
{
    return (uint16_t)(mark - marksSystem->marks);
}

static uint8_t FX_GetMarkModelType(const GfxMarkContext &context)
{
    return context.modelTypeAndSurf & MARK_MODEL_TYPE_MASK;
}

// jb_mp_s: 0x10113800
static bool FX_MarkContextsEqual(const GfxMarkContext &a, const GfxMarkContext &b)
{
    return !memcmp(&a, &b, sizeof(a));
}

// jb_mp_s: 0x1025ADF0
void FX_InitMarksSystem(FxMarksSystem *marksSystem)
{
    std::fill(std::begin(marksSystem->entFirstMarkHandles), std::end(marksSystem->entFirstMarkHandles), FX_HANDLE_NONE);
    marksSystem->firstFreeMarkHandle = 0;
    marksSystem->firstActiveWorldMarkHandle = FX_HANDLE_NONE;
    for (int32_t i = 0; i < FX_MARKS_LIMIT; ++i)
    {
        FxMark *mark = &marksSystem->marks[i];
        mark->prevMark = FX_HANDLE_NONE;
        mark->nextMark = i + 1 < FX_MARKS_LIMIT ? (uint16_t)(i + 1) : FX_HANDLE_NONE;
        mark->frameCountDrawn = FX_MARK_FREE;
    }
    marksSystem->firstFreeTriGroup = 0;
    for (int32_t i = 0; i < FX_TRI_GROUP_LIMIT; ++i)
        marksSystem->triGroups[i].next = i + 1 < FX_TRI_GROUP_LIMIT ? i + 1 : FX_MARK_GROUP_NONE;
    marksSystem->firstFreePointGroup = 0;
    for (int32_t i = 0; i < FX_POINT_GROUP_LIMIT; ++i)
        marksSystem->pointGroups[i].next = i + 1 < FX_POINT_GROUP_LIMIT ? i + 1 : FX_MARK_GROUP_NONE;
}

// jb_mp_s: 0x1025AB80
void FX_BeginMarks()
{
    if (++fx_marksSystem.frameCount <= 0)
        fx_marksSystem.frameCount = 1;
}

// ---- freeing ----

// jb_mp_s: 0x1025ADB0 (tris), 0x1025AD70 (points)
template <typename Group>
static void FX_FreeMarkGroups(Group *groups, int32_t first, int32_t *firstFree)
{
    while (first != FX_MARK_GROUP_NONE)
    {
        const int32_t next = groups[first].next;
        groups[first].next = *firstFree;
        *firstFree = first;
        first = next;
    }
}

// The start of the list that a mark is in. Those on static models have none.
static uint16_t *FX_GetMarkListHead(FxMarksSystem *marksSystem, const GfxMarkContext &context)
{
    switch (FX_GetMarkModelType(context))
    {
    case MARK_MODEL_TYPE_WORLD_BRUSH:
        return &marksSystem->firstActiveWorldMarkHandle;
    case MARK_MODEL_TYPE_ENT_MODEL:
        return &marksSystem->entFirstMarkHandles[context.modelIndex];
    default:
        return nullptr;
    }
}

// jb_mp_s: 0x1025B710, 0x1025C1E0
static void FX_FreeMark(FxMarksSystem *marksSystem, FxMark *mark)
{
    FX_FreeMarkGroups(marksSystem->triGroups, mark->tris, &marksSystem->firstFreeTriGroup);
    FX_FreeMarkGroups(marksSystem->pointGroups, mark->points, &marksSystem->firstFreePointGroup);
    if (mark->nextMark != FX_HANDLE_NONE)
        FX_MarkFromHandle(marksSystem, mark->nextMark)->prevMark = mark->prevMark;
    if (mark->prevMark != FX_HANDLE_NONE)
        FX_MarkFromHandle(marksSystem, mark->prevMark)->nextMark = mark->nextMark;
    else if (uint16_t *head = FX_GetMarkListHead(marksSystem, mark->context))
        *head = mark->nextMark;
    mark->frameCountDrawn = FX_MARK_FREE;
    mark->nextMark = marksSystem->firstFreeMarkHandle;
    marksSystem->firstFreeMarkHandle = FX_MarkToHandle(marksSystem, mark);
}

// jb_mp_s: 0x1025C570
static void FX_FreeLruMark(FxMarksSystem *marksSystem)
{
    FxMark *lruMark = nullptr;
    for (FxMark &mark : marksSystem->marks)
    {
        if (mark.frameCountDrawn != FX_MARK_FREE &&
            (!lruMark || mark.frameCountDrawn < lruMark->frameCountDrawn))
            lruMark = &mark;
    }
    assert(lruMark);
    FX_FreeMark(marksSystem, lruMark);
}

// jb_mp_s: 0x1025C470
void FX_MarkEntDetachAll(int32_t entnum)
{
    FxMarksSystem *marksSystem = &fx_marksSystem;
    while (marksSystem->entFirstMarkHandles[entnum] != FX_HANDLE_NONE)
        FX_FreeMark(marksSystem, FX_MarkFromHandle(marksSystem, marksSystem->entFirstMarkHandles[entnum]));
}

// Frees the marks on one model of an entity; the models behind it move up. jb_mp_s: 0x1025C370
static void FX_MarkEntDetachModel(FxMarksSystem *marksSystem, int32_t entnum, int32_t oldModelIndex)
{
    for (uint16_t handle = marksSystem->entFirstMarkHandles[entnum]; handle != FX_HANDLE_NONE;)
    {
        FxMark *mark = FX_MarkFromHandle(marksSystem, handle);
        handle = mark->nextMark;
        const int32_t modelIndex = mark->context.modelTypeAndSurf & MARK_MODEL_SURF_MASK;
        if (modelIndex == oldModelIndex)
            FX_FreeMark(marksSystem, mark);
        else if (modelIndex > oldModelIndex)
            --mark->context.modelTypeAndSurf;
    }
}

void FX_MarkEntBeginDobjUpdate(FxMarkDObjUpdateContext *context, const XModel *const *models,
    const uint32_t *modelParentBones, int32_t modelCount)
{
    assert(modelCount <= FX_MARK_MAX_MODELS);
    context->modelCount = modelCount;
    std::copy_n(models, modelCount, context->models);
    std::copy_n(modelParentBones, modelCount, context->modelParentBones);
}

void FX_MarkEntEndDobjUpdate(const FxMarkDObjUpdateContext *context, int32_t entnum, const XModel *const *models,
    const uint32_t *modelParentBones, int32_t modelCount)
{
    if (!modelCount)
    {
        FX_MarkEntDetachAll(entnum);
        return;
    }
    int32_t newIndex = 0;
    int32_t removedCount = 0;
    for (int32_t oldIndex = 0; oldIndex < context->modelCount; ++oldIndex)
    {
        if (newIndex < modelCount && models[newIndex] == context->models[oldIndex] &&
            modelParentBones[newIndex] == context->modelParentBones[oldIndex])
            ++newIndex;
        else
            FX_MarkEntDetachModel(&fx_marksSystem, entnum, oldIndex - removedCount++);
    }
}

// ---- making ----

// jb_mp_s: 0x1025AAC0
static int32_t FX_CompareMarkContexts(const GfxMarkContext &a, const GfxMarkContext &b)
{
    if (FX_GetMarkModelType(a) != FX_GetMarkModelType(b))
        return FX_GetMarkModelType(b) - FX_GetMarkModelType(a);
    if (a.primaryLightIndex != b.primaryLightIndex)
        return b.primaryLightIndex - a.primaryLightIndex;
    if (a.reflectionProbeIndex != b.reflectionProbeIndex)
        return b.reflectionProbeIndex - a.reflectionProbeIndex;
    if (a.lmapIndex != b.lmapIndex)
        return b.lmapIndex - a.lmapIndex;
    if (a.modelIndex != b.modelIndex)
        return b.modelIndex - a.modelIndex;
    return (b.modelTypeAndSurf & MARK_MODEL_SURF_MASK) - (a.modelTypeAndSurf & MARK_MODEL_SURF_MASK);
}

// jb_mp_s: 0x1025ABA0
static bool FX_CompareMarkTris(const FxMarkTri &a, const FxMarkTri &b)
{
    const int32_t compare = FX_CompareMarkContexts(a.context, b.context);
    return compare ? compare > 0 : a.indices[0] < b.indices[0];
}

// A new mark goes in front of the first one with the same look, or to the very front when it touches another mark
// before that one, or else to the end. jb_mp_s: 0x1025B5B0
static void FX_LinkMarkIntoList(FxMarksSystem *marksSystem, FxMark *mark, uint16_t *head)
{
    uint16_t *link = head;
    uint16_t prev = FX_HANDLE_NONE;
    while (*link != FX_HANDLE_NONE)
    {
        FxMark *other = FX_MarkFromHandle(marksSystem, *link);
        if (other->material == mark->material && FX_MarkContextsEqual(other->context, mark->context))
            break;
        const float reach = other->radius + mark->radius;
        if (Vec3DistanceSq(other->origin, mark->origin) < reach * reach)
        {
            link = head;
            prev = FX_HANDLE_NONE;
            break;
        }
        prev = *link;
        link = &other->nextMark;
    }
    const uint16_t handle = FX_MarkToHandle(marksSystem, mark);
    mark->nextMark = *link;
    mark->prevMark = prev;
    if (mark->nextMark != FX_HANDLE_NONE)
        FX_MarkFromHandle(marksSystem, mark->nextMark)->prevMark = handle;
    *link = handle;
}

// jb_mp_s: 0x1025ABE0
static uint16_t FX_FindModelHead(const FxMarksSystem *marksSystem, uint16_t modelIndex, uint8_t modelType)
{
    for (const FxMark &mark : marksSystem->marks)
    {
        if (mark.frameCountDrawn != FX_MARK_FREE && mark.prevMark == FX_HANDLE_NONE &&
            FX_GetMarkModelType(mark.context) == modelType && mark.context.modelIndex == modelIndex)
            return FX_MarkToHandle(marksSystem, &mark);
    }
    return FX_HANDLE_NONE;
}

static int32_t FX_GetTriGroupSize(const FxMarkTri *tris, int32_t triCount)
{
    return triCount >= 2 && FX_MarkContextsEqual(tris[0].context, tris[1].context) ? 2 : 1;
}

// jb_mp_s: 0x1025C830
static int32_t FX_AllocMarkTris(FxMarksSystem *marksSystem, const FxMarkTri *tris, int32_t triCount)
{
    int32_t first = FX_MARK_GROUP_NONE;
    while (triCount > 0)
    {
        if (marksSystem->firstFreeTriGroup == FX_MARK_GROUP_NONE)
            FX_FreeLruMark(marksSystem);
        const int32_t group = marksSystem->firstFreeTriGroup;
        marksSystem->firstFreeTriGroup = marksSystem->triGroups[group].next;
        marksSystem->triGroups[group].next = first;
        first = group;
        const int32_t size = FX_GetTriGroupSize(tris, triCount);
        tris += size;
        triCount -= size;
    }
    return first;
}

// jb_mp_s: 0x1025C7E0
static int32_t FX_AllocMarkPoints(FxMarksSystem *marksSystem, int32_t pointCount)
{
    int32_t first = FX_MARK_GROUP_NONE;
    for (int32_t groupCount = (pointCount + 1) / 2; groupCount > 0; --groupCount)
    {
        if (marksSystem->firstFreePointGroup == FX_MARK_GROUP_NONE)
            FX_FreeLruMark(marksSystem);
        const int32_t group = marksSystem->firstFreePointGroup;
        marksSystem->firstFreePointGroup = marksSystem->pointGroups[group].next;
        marksSystem->pointGroups[group].next = first;
        first = group;
    }
    return first;
}

// jb_mp_s: 0x1025ACC0
static void FX_CopyMarkTris(FxMarksSystem *marksSystem, const FxMarkTri *tris, int32_t group, int32_t triCount)
{
    while (triCount > 0)
    {
        FxTriGroup *triGroup = &marksSystem->triGroups[group];
        const int32_t size = FX_GetTriGroupSize(tris, triCount);
        triGroup->context = tris[0].context;
        triGroup->triCount = (uint8_t)size;
        for (int32_t i = 0; i < size; ++i)
            memcpy(triGroup->indices[i], tris[i].indices, sizeof(triGroup->indices[i]));
        tris += size;
        triCount -= size;
        group = triGroup->next;
    }
}

// jb_mp_s: 0x1025AC40
static void FX_CopyMarkPoints(
    FxMarksSystem *marksSystem, const FxMarkPoint *points, int32_t group, int32_t pointCount)
{
    while (pointCount > 0)
    {
        FxPointGroup *pointGroup = &marksSystem->pointGroups[group];
        const int32_t size = std::min(pointCount, 2);
        std::copy_n(points, size, pointGroup->points);
        points += size;
        pointCount -= size;
        group = pointGroup->next;
    }
}

struct FxImpactMarkContext
{
    Material *material;
    float radius;
    const uint8_t *nativeColor;
};

// jb_mp_s: 0x1025C9B0, 0x1025CEB0 (FX_ImpactMark_Generate_Callback)
static void FX_AllocAndConstructMark(void *context, int32_t triCount, FxMarkTri *tris, int32_t pointCount,
    const FxMarkPoint *points, const float *origin, const float *texCoordAxis)
{
    if (triCount <= 0 || pointCount <= 0)
        return;
    assert(triCount <= FX_MARK_MAX_TRIS && pointCount <= FX_MARK_MAX_POINTS);
    const FxImpactMarkContext &impact = *(const FxImpactMarkContext *)context;
    std::sort(tris, tris + triCount, FX_CompareMarkTris);

    // SUQOS: DEVIATION - the DLL copies the triangles and points after it has left the lock.
    const std::lock_guard lock(fx_marksLock);
    FxMarksSystem *marksSystem = &fx_marksSystem;
    const int32_t triGroup = FX_AllocMarkTris(marksSystem, tris, triCount);
    const int32_t pointGroup = FX_AllocMarkPoints(marksSystem, pointCount);
    if (marksSystem->firstFreeMarkHandle == FX_HANDLE_NONE)
        FX_FreeLruMark(marksSystem);
    FxMark *mark = FX_MarkFromHandle(marksSystem, marksSystem->firstFreeMarkHandle);
    marksSystem->firstFreeMarkHandle = mark->nextMark;
    Vec3Copy(origin, mark->origin);
    mark->radius = impact.radius;
    Vec3Copy(texCoordAxis, mark->texCoordAxis);
    memcpy(mark->nativeColor, impact.nativeColor, sizeof(mark->nativeColor));
    mark->material = impact.material;
    mark->context = tris[0].context;
    uint16_t *head = FX_GetMarkListHead(marksSystem, mark->context);
    uint16_t modelHead = FX_HANDLE_NONE;
    if (!head)
    {
        modelHead = FX_FindModelHead(marksSystem, mark->context.modelIndex, FX_GetMarkModelType(mark->context));
        head = &modelHead;
    }
    FX_LinkMarkIntoList(marksSystem, mark, head);
    mark->frameCountDrawn = marksSystem->frameCount - 1;
    mark->tris = triGroup;
    mark->triCount = (uint8_t)triCount;
    mark->points = pointGroup;
    mark->pointCount = (uint16_t)pointCount;
    FX_CopyMarkTris(marksSystem, tris, triGroup, triCount);
    FX_CopyMarkPoints(marksSystem, points, pointGroup, pointCount);
}

// jb_mp_s: 0x1025D140
static void FX_ImpactMark_Generate(MarkFragmentsAgainst against, Material *material, const float *origin,
    const float (*axis)[3], float radius, const uint8_t *nativeColor)
{
    if (!fx_dvars.marks || !fx_markFragments ||
        (against == MARK_FRAGMENTS_AGAINST_MODELS && !fx_dvars.marksEnts && !fx_dvars.marksSmodels))
        return;
    FxMarkFragments fragments = {};
    fragments.against = against;
    fragments.againstEntities = against == MARK_FRAGMENTS_AGAINST_MODELS && fx_dvars.marksEnts;
    Vec3Copy(origin, fragments.origin);
    memcpy(fragments.axis, axis, sizeof(fragments.axis));
    fragments.radius = radius;
    Vec3Copy(FX_GetSystem()->camera.viewOffset, fragments.viewOffset);
    fragments.material = material;
    fragments.maxTris = FX_MARK_MAX_TRIS;
    fragments.maxPoints = FX_MARK_MAX_POINTS;
    FxImpactMarkContext context = { material, radius, nativeColor };
    fx_markFragments(fragments, FX_AllocAndConstructMark, &context);
}

// jb_mp_s: 0x1025D240
void FX_ImpactMark(Material *worldMaterial, Material *modelMaterial, const float *origin, const float *quat,
    float rotation, float radius, const uint8_t *nativeColor)
{
    if (!fx_dvars.marks || fx_marksSystem.noMarks || radius < 0.1f)
        return;
    float axis[3][3];
    QuatToAxis(quat, axis);
    RotatePointAroundVector(axis[2], axis[0], axis[1], rotation * 57.2957763671875f);
    Vec3Cross(axis[0], axis[2], axis[1]);
    FX_ImpactMark_Generate(MARK_FRAGMENTS_AGAINST_BRUSHES, worldMaterial, origin, axis, radius, nativeColor);
    // As in the DLL, fx_marks_smodels 0 also keeps marks from entities.
    if (fx_dvars.marksSmodels)
        FX_ImpactMark_Generate(MARK_FRAGMENTS_AGAINST_MODELS, modelMaterial, origin, axis, radius, nativeColor);
}

// jb_mp_s: 0x1025D560
void FX_CreateImpactMark(const FxElemDef *elemDef, const FxSpatialFrame *spatialFrame, int32_t randomSeed)
{
    if (!elemDef->visualCount)
        return;
    FxElemPreVisualState preVisState;
    FxElemVisualState visState = {};
    FX_SetupVisualState(elemDef, randomSeed, 0.0f, &preVisState);
    FX_EvaluateSize(&preVisState, &visState);
    FX_EvaluateVisualState(&preVisState, 1.0f, &visState);
    const FxElemMarkVisuals &visuals = FX_GetElemMarkVisuals(elemDef, randomSeed);
    FX_ImpactMark(visuals.materials[1], visuals.materials[0], spatialFrame->origin, spatialFrame->quat,
        visState.rotationTotal, visState.size[0], visState.color);
}

// ---- drawing ----

struct FxActiveMarkSurf
{
    Material *material;
    GfxMarkContext context;
    uint32_t indexCount;
    uint16_t *indices;
};

static void FX_FlushMarkSurf(const FxActiveMarkSurf &surf)
{
    if (surf.indexCount && fx_renderer.addMarkMeshDrawSurf)
        fx_renderer.addMarkMeshDrawSurf(surf.material, surf.context, surf.indices, surf.indexCount);
}

// jb_mp_s: 0x1025C650, 0x1025C270 (FX_DrawMarkTris_Emit)
// The DLL writes its indices by twos and carries an odd one over to the next mark, because its index memory may only
// be written like that. Here they are written one by one, to the same places.
static void FX_DrawMarkTris(const FxMarksSystem *marksSystem, const FxMark *mark, uint16_t baseVertex,
    uint16_t *indices, FxActiveMarkSurf *outSurf)
{
    outSurf->material = mark->material;
    outSurf->context = { 0xFF, 0, 0, mark->context.modelTypeAndSurf, mark->context.modelIndex };
    outSurf->indices = indices;
    outSurf->indexCount = 0;
    int32_t triCount = mark->triCount;
    for (int32_t group = mark->tris; triCount > 0 && group != FX_MARK_GROUP_NONE;)
    {
        const FxTriGroup &triGroup = marksSystem->triGroups[group];
        if (!FX_MarkContextsEqual(outSurf->context, triGroup.context))
        {
            FX_FlushMarkSurf(*outSurf);
            outSurf->indices += outSurf->indexCount;
            outSurf->indexCount = 0;
            outSurf->context = triGroup.context;
        }
        for (int32_t i = 0; i < triGroup.triCount; ++i)
            for (int32_t j = 0; j < 3; ++j)
                outSurf->indices[outSurf->indexCount++] = (uint16_t)(baseVertex + triGroup.indices[i][j]);
        triCount -= triGroup.triCount;
        group = triGroup.next;
    }
}

// False when the frame's buffers are full. The mark is then lost, as in the DLL. jb_mp_s: 0x1025C8A0
static bool FX_GenerateMarkVertsForMark_Begin(FxMarksSystem *marksSystem, FxMark *mark, uint32_t *indexCount,
    GfxMarkVertex **verts, FxActiveMarkSurf *outSurf)
{
    uint16_t baseVertex = 0;
    const uint32_t markIndexCount = 3u * mark->triCount;
    *verts = fx_renderer.reserveMarkMeshVerts(mark->pointCount, &baseVertex);
    uint16_t *indices = *verts ? fx_renderer.reserveMarkMeshIndices((int32_t)markIndexCount) : nullptr;
    if (!indices)
    {
        FX_FreeMark(marksSystem, mark);
        return false;
    }
    *indexCount += markIndexCount;
    mark->frameCountDrawn = marksSystem->frameCount;
    FX_DrawMarkTris(marksSystem, mark, baseVertex, indices, outSurf);
    return true;
}

// The vertices of a mark, moved by axis and origin. jb_mp_s: 0x1025B7C0, 0x1025BE40 (without them)
static void FX_ExpandMarkVerts(const FxMarksSystem *marksSystem, const FxMark *mark, const orientation_t *orient,
    GfxMarkVertex *verts)
{
    const float texScale = 0.5f / mark->radius;
    float texCoordAxis[3];
    if (orient)
        FX_OrientationDirToWorldDir(orient, mark->texCoordAxis, texCoordAxis);
    else
        Vec3Copy(mark->texCoordAxis, texCoordAxis);
    int32_t pointCount = mark->pointCount;
    for (int32_t group = mark->points; pointCount > 0 && group != FX_MARK_GROUP_NONE;)
    {
        const FxPointGroup &pointGroup = marksSystem->pointGroups[group];
        const int32_t size = std::min(pointCount, 2);
        for (int32_t i = 0; i < size; ++i)
        {
            const FxMarkPoint &point = pointGroup.points[i];
            GfxMarkVertex *vert = verts++;
            float delta[3], normal[3], binormal[3];
            Vec3Sub(point.xyz, mark->origin, delta);
            if (orient)
            {
                float localDelta[3];
                Vec3Copy(delta, localDelta);
                FX_OrientationDirToWorldDir(orient, localDelta, delta);
                FX_OrientationPosToWorldPos(orient, point.xyz, vert->xyz);
                FX_OrientationDirToWorldDir(orient, point.normal, normal);
            }
            else
            {
                Vec3Copy(point.xyz, vert->xyz);
                Vec3Copy(point.normal, normal);
            }
            Vec3Cross(texCoordAxis, normal, binormal);
            vert->binormalSign = -1.0f;
            memcpy(vert->color, mark->nativeColor, sizeof(vert->color));
            vert->texCoord[0] = Vec3Dot(texCoordAxis, delta) * texScale + 0.5f;
            vert->texCoord[1] = Vec3Dot(binormal, delta) * texScale + 0.5f;
            vert->lmapCoord[0] = point.lmapCoord[0];
            vert->lmapCoord[1] = point.lmapCoord[1];
            FX_PackUnitVecTruncated(normal, vert->normal);
            FX_PackUnitVecTruncated(texCoordAxis, vert->tangent);
        }
        pointCount -= size;
        group = pointGroup.next;
    }
}

// Marks that find no room in the renderer's buffers are freed, which must not happen for want of a renderer.
static bool FX_CanDrawMarks()
{
    return fx_renderer.reserveMarkMeshVerts && fx_renderer.reserveMarkMeshIndices;
}

static void FX_BeginMarkVerts()
{
    if (fx_renderer.beginMarkMeshVerts)
        fx_renderer.beginMarkMeshVerts();
}

static void FX_EndMarkVerts()
{
    if (fx_renderer.endMarkMeshVerts)
        fx_renderer.endMarkMeshVerts();
}

// Draws a list of marks that do not move. camera: leaves out what it does not see. False when the buffers are full.
// jb_mp_s: 0x1025CB70 (with a camera), 0x1025CCA0
static bool FX_GenerateMarkVertsForList(
    FxMarksSystem *marksSystem, uint16_t head, const FxCamera *camera, uint32_t *indexCount)
{
    for (uint16_t handle = head; handle != FX_HANDLE_NONE;)
    {
        FxMark *mark = FX_MarkFromHandle(marksSystem, handle);
        handle = mark->nextMark;
        if (camera && FX_CullSphere(camera, camera->frustumPlaneCount, mark->origin, mark->radius))
            continue;
        GfxMarkVertex *verts;
        FxActiveMarkSurf surf;
        if (!FX_GenerateMarkVertsForMark_Begin(marksSystem, mark, indexCount, &verts, &surf))
            return false;
        FX_FlushMarkSurf(surf);
        FX_ExpandMarkVerts(marksSystem, mark, nullptr, verts);
    }
    return true;
}

// jb_mp_s: 0x1025CF30
void FX_GenerateMarkVertsForWorld()
{
    if (!fx_dvars.marks || !FX_CanDrawMarks())
        return;
    FX_BeginMarkVerts();
    uint32_t indexCount = 0;
    FX_GenerateMarkVertsForList(
        &fx_marksSystem, fx_marksSystem.firstActiveWorldMarkHandle, &FX_GetSystem()->camera, &indexCount);
    FX_EndMarkVerts();
}

// jb_mp_s: 0x1025CF90. fx_marks is looked at where it is called, in 0x103C7960.
void FX_GenerateMarkVertsForStaticModels(const uint8_t *smodelVisLods)
{
    if (!fx_dvars.marks || !fx_dvars.marksSmodels || !FX_CanDrawMarks())
        return;
    FX_BeginMarkVerts();
    uint32_t indexCount = 0;
    for (const FxMark &mark : fx_marksSystem.marks)
    {
        if (mark.frameCountDrawn != FX_MARK_FREE && mark.prevMark == FX_HANDLE_NONE &&
            FX_GetMarkModelType(mark.context) == MARK_MODEL_TYPE_WORLD_MODEL &&
            smodelVisLods[mark.context.modelIndex])
        {
            FX_GenerateMarkVertsForList(
                &fx_marksSystem, FX_MarkToHandle(&fx_marksSystem, &mark), nullptr, &indexCount);
        }
    }
    FX_EndMarkVerts();
}

// jb_mp_s: 0x1025D090
bool FX_BeginGeneratingMarkVertsForEntModels(uint32_t *indexCount)
{
    if (!fx_dvars.marks || !fx_dvars.marksEnts || !FX_CanDrawMarks())
        return false;
    FX_BeginMarkVerts();
    *indexCount = 0;
    return true;
}

// jb_mp_s: 0x1025AEA0
void FX_EndGeneratingMarkVertsForEntModels()
{
    FX_EndMarkVerts();
}

// jb_mp_s: 0x1025AAA0
static void FX_GenerateMarkVertsForMark_SetEntLighting(FxActiveMarkSurf *surf, const FxMarkEntLighting &lighting)
{
    surf->context.modelIndex = lighting.lightHandle;
    surf->context.reflectionProbeIndex = lighting.reflectionProbeIndex;
    surf->context.primaryLightIndex = lighting.primaryLightIndex;
}

template <typename GetOrientation>
static void FX_GenerateMarkVertsForEntity(
    int32_t entnum, uint32_t *indexCount, const FxMarkEntLighting &lighting, GetOrientation getOrientation)
{
    if (entnum >= FX_MARK_ENTITY_LIMIT)
        return;
    FxMarksSystem *marksSystem = &fx_marksSystem;
    for (uint16_t handle = marksSystem->entFirstMarkHandles[entnum]; handle != FX_HANDLE_NONE;)
    {
        FxMark *mark = FX_MarkFromHandle(marksSystem, handle);
        handle = mark->nextMark;
        GfxMarkVertex *verts;
        FxActiveMarkSurf surf;
        if (!FX_GenerateMarkVertsForMark_Begin(marksSystem, mark, indexCount, &verts, &surf))
            return;
        FX_GenerateMarkVertsForMark_SetEntLighting(&surf, lighting);
        orientation_t orient;
        getOrientation(mark, &orient);
        FX_FlushMarkSurf(surf);
        FX_ExpandMarkVerts(marksSystem, mark, &orient, verts);
    }
}

// The renderer draws entities relative to the view offset.
static void FX_AddViewOffset(orientation_t *orient)
{
    Vec3Add(orient->origin, FX_GetSystem()->camera.viewOffset, orient->origin);
}

// The scale is not used. jb_mp_s: 0x1025CD20, 0x1025CEF0, 0x1025B1E0 (its matrix)
void FX_GenerateMarkVertsForEntXModel(
    int32_t entnum, uint32_t *indexCount, const FxMarkEntLighting &lighting, const FxScaledPlacement *placement)
{
    orientation_t orient;
    QuatToAxis(placement->quat, orient.axis);
    Vec3Copy(placement->origin, orient.origin);
    FX_AddViewOffset(&orient);
    FX_GenerateMarkVertsForEntity(
        entnum, indexCount, lighting, [&](const FxMark *, orientation_t *out) { *out = orient; });
}

// jb_mp_s: 0x1025D0D0, 0x1025CDE0, 0x1025AEF0 (the matrix of a bone)
void FX_GenerateMarkVertsForEntDObj(int32_t entnum, uint32_t *indexCount, const FxMarkEntLighting &lighting,
    const XModel *const *models, int32_t modelCount, const DObjAnimMat *boneMatrices)
{
    FX_GenerateMarkVertsForEntity(entnum, indexCount, lighting, [&](const FxMark *mark, orientation_t *out) {
        const int32_t markModel = mark->context.modelTypeAndSurf & MARK_MODEL_SURF_MASK;
        int32_t boneIndex = mark->context.lmapIndex;
        for (int32_t i = 0; i < markModel && i < modelCount; ++i)
            boneIndex += models[i]->numBones;
        const DObjAnimMat &bone = boneMatrices[boneIndex];
        ConvertQuatToMat(bone.quat, bone.transWeight, out->axis);
        Vec3Copy(bone.trans, out->origin);
        FX_AddViewOffset(out);
    });
}

} // namespace qos
