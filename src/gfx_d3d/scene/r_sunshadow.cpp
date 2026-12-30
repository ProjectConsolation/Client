// The shadow maps of the sun: two of 1024 x 1024 below each other around the view, the far one with a quarter of the
// detail, and one of 512 x 512 around the player.

#include "r_scene_local.h"

#include <algorithm>

namespace qos
{

constexpr float SUN_SHADOW_TEXEL = 1.0f / SUN_SHADOW_MAP_SIZE;

// Forward (from the sun), and two axes across. jb_mp_s: 0x1039DD60
static void R_GetSunAxes(float axis[3][3])
{
    const GfxLight &sun = R_GetSceneFrame().sunLight;
    for (int32_t i = 0; i < 3; ++i)
        axis[0][i] = -sun.dir[i];
    const bool isUpright = axis[0][0] * axis[0][0] + axis[0][1] * axis[0][1] < 0.1f;
    axis[2][0] = isUpright ? 1.0f : 0.0f;
    axis[2][1] = 0.0f;
    axis[2][2] = isUpright ? 0.0f : 1.0f;
    Cross3(axis[2], axis[0], axis[1]);
    Normalize3(axis[1]);
    Cross3(axis[0], axis[1], axis[2]);
}

// How far the world reaches along the sun's direction. jb_mp_s: 0x1039D600
static void R_GetSceneExtentsAlongDir(const float *origin, const float *forward, float *nearClip, float *farClip)
{
    // The DLL has the third coordinate of the origin as the distance, which is 0 as origin comes from a view matrix.
    *nearClip = *farClip = -origin[2];
    for (int32_t i = 0; i < 3; ++i)
    {
        const bool positive = forward[i] > 0.0f;
        *farClip += forward[i] * (positive ? g_world->maxs[i] : g_world->mins[i]);
        *nearClip += forward[i] * (positive ? g_world->mins[i] : g_world->maxs[i]);
    }
}

// Parts of the view, cut where one shadow map ends and the next begins. jb_mp_s: 0x1039E000
static void R_SetupNearRegionPlanes(const float *partitionFraction)
{
    const float length = sqrtf(Dot3(partitionFraction, partitionFraction));
    float size = 1.0f;
    for (int32_t i = 0; i < SUN_SHADOW_PARTITION_COUNT; ++i)
    {
        const float nearScale = 1.0f / length;
        const float farScale = -1.0f / length;
        const float *plane = partitionFraction;
        scene.shadowNearPlane[i] = R_MakeDpvsPlane(plane[0] * nearScale, plane[1] * nearScale, plane[2] * nearScale,
            (plane[3] - size * 0.75f) * nearScale);
        scene.shadowFarPlane[i] = R_MakeDpvsPlane(plane[0] * farScale, plane[1] * farScale, plane[2] * farScale,
            (plane[3] - size) * farScale);
        size *= SUN_SHADOW_PARTITION_RATIO;
    }
    scene.shadowFarPlane[2] = scene.shadowNearPlane[0];
}

struct SunProjectionInput
{
    const float (*points)[2]; // the ones to cover; the last is the origin
    int32_t pointCount;
    float sampleSize;
    float mapSize;
    int32_t partitionCount;
};

// Fits the map around the points and moves it by whole texels, so that shadows do not crawl.
// jb_mp_s: 0x1039E490 (camera), 0x1039F2B0 (player)
static void R_SetupSunShadowMapProjection(const GfxViewParms &viewParms, const float sunAxis[3][3], const SunProjectionInput &in,
    GfxSunShadow *shadow)
{
    const float *origin = in.points[in.pointCount - 1];
    float mins[2] = { origin[0], origin[1] }, maxs[2] = { origin[0], origin[1] };
    for (int32_t i = 0; i < in.pointCount; ++i)
        for (int32_t k = 0; k < 2; ++k)
        {
            mins[k] = std::min(mins[k], in.points[i][k]);
            maxs[k] = std::max(maxs[k], in.points[i][k]);
        }
    const float size[2] = { maxs[0] - mins[0], maxs[1] - mins[1] };
    const float maxSize = std::max(size[0], size[1]);

    const float farSampleSize = in.sampleSize * SUN_SHADOW_PARTITION_RATIO;
    float snapped[2];
    for (int32_t k = 0; k < 2; ++k)
        snapped[k] = floorf(origin[k] / farSampleSize) * farSampleSize;

    const float scaleToFit = (in.mapSize - 1.0f) / maxSize;
    // In double as in the DLL: a texel more or less moves the whole map.
    const float originInPixels[2] = { (float)(((double)origin[0] - mins[0]) * scaleToFit + 1.0),
        (float)(((double)maxs[1] - origin[1]) * scaleToFit + 1.0) };
    const auto getOriginInTexture = [&](float sampleSize, float out[2]) {
        out[0] = floorf((float)((double)(snapped[0] - origin[0]) / sampleSize + originInPixels[0])) / in.mapSize;
        out[1] = floorf((float)(originInPixels[1] - (double)(snapped[1] - origin[1]) / sampleSize)) / in.mapSize;
    };
    float nearOrigin[2], farOrigin[2];
    getOriginInTexture(in.sampleSize, nearOrigin);
    getOriginInTexture(farSampleSize, farOrigin);
    const auto toClipSpace = [](const float *texture, float *out) {
        out[0] = texture[0] * 2.0f - 1.0f;
        out[1] = 1.0f - texture[1] * 2.0f;
    };
    toClipSpace(nearOrigin, shadow->viewOriginInClipSpace[0]);
    toClipSpace(farOrigin, shadow->viewOriginInClipSpace[1]);
    if (in.partitionCount == 2)
    {
        constexpr float ratio = 1.0f / SUN_SHADOW_PARTITION_RATIO;
        shadow->switchPartition[0] = farOrigin[0] - nearOrigin[0] * ratio;
        shadow->switchPartition[1] = (farOrigin[1] - nearOrigin[1] * ratio + 1.0f) * 0.5f;
        shadow->switchPartition[2] = 0.0f;
        shadow->switchPartition[3] = ratio;
    }
    else
    {
        shadow->switchPartition[0] = shadow->switchPartition[1] = shadow->switchPartition[2] = 0.0f;
        shadow->switchPartition[3] = 1.0f;
    }
    const float texelsPerUnit = in.mapSize / maxSize;
    shadow->width = (int32_t)ceilf((float)((double)size[0] * texelsPerUnit - 0.001f));
    shadow->height = (int32_t)ceilf((float)((double)size[1] * texelsPerUnit - 0.001f));

    auto &view = shadow->viewMatrix.m;
    for (int32_t i = 0; i < 3; ++i)
    {
        view[i][0] = -sunAxis[1][i];
        view[i][1] = sunAxis[2][i];
        view[i][2] = sunAxis[0][i];
        view[i][3] = 0.0f;
    }
    view[3][0] = -snapped[0];
    view[3][1] = -snapped[1];
    view[3][2] = 0.0f;
    view[3][3] = 1.0f;

    shadow->pointCount = Com_ConvexHull2D(in.points, in.pointCount, shadow->points);
    for (int32_t i = 0; i < shadow->pointCount; ++i)
        for (int32_t k = 0; k < 2; ++k)
            shadow->points[i][k] = (float)(((double)shadow->points[i][k] - origin[k]) * (2.0f / maxSize)
                + shadow->viewOriginInClipSpace[1][k]);
    shadow->snapDelta[0] = origin[0] - snapped[0];
    shadow->snapDelta[1] = origin[1] - snapped[1];

    // 0 at the eye, 1 where the near map ends.
    const float zNear = std::max(rdv.r_znear.current.value, 0.01f);
    const float scale = 1.0f / (zNear * in.sampleSize * scaleToFit);
    for (int32_t i = 0; i < 3; ++i)
        shadow->partitionFraction[i] = viewParms.axis[0][i] * scale;
    shadow->partitionFraction[3] = -Dot3(viewParms.origin, shadow->partitionFraction);
    R_SetupNearRegionPlanes(shadow->partitionFraction);
}

// jb_mp_s: 0x1039CDB0 (1024), 0x1039C680 (512)
static void R_SunShadowMapProjectionMatrix(const float *viewOriginInClipSpace, float sampleSize, float mapSize, float nearClip,
    float farClip, GfxViewParms *viewParms)
{
    auto &m = viewParms->projectionMatrix.m;
    viewParms->projectionMatrix = {};
    m[0][0] = m[1][1] = 2.0f / (sampleSize * mapSize);
    m[3][0] = viewOriginInClipSpace[0];
    m[3][1] = viewOriginInClipSpace[1];
    m[2][2] = 1.0f / (farClip - nearClip + 2.0f);
    m[3][2] = -(nearClip - 1.0f) * m[2][2];
    m[3][3] = 1.0f;
    viewParms->depthHackNearClip = m[3][2];
    R_SetupViewProjectionMatrices(viewParms);
}

// The lines around the area that is seen, in the clip space of the map. jb_mp_s: 0x1039D8A0
static int32_t R_SunShadowMapClipPlanes(const GfxSunShadow &shadow, float sampleSize, float mapSize, float (*planes)[4])
{
    const float scale = 2.0f / (sampleSize * mapSize);
    const float shift[2] = { shadow.snapDelta[0] * scale, shadow.snapDelta[1] * scale };
    for (int32_t i = 0; i < shadow.pointCount; ++i)
    {
        const float *first = shadow.points[i];
        const float *second = shadow.points[(i + 1) % shadow.pointCount];
        const float a[2] = { first[0] + shift[0], first[1] + shift[1] };
        const float b[2] = { second[0] + shift[0], second[1] + shift[1] };
        planes[i][0] = b[1] - a[1];
        planes[i][1] = a[0] - b[0];
        planes[i][2] = 0.0f;
        planes[i][3] = -(float)((double)planes[i][1] * a[1] + (double)planes[i][0] * a[0]);
    }
    return shadow.pointCount;
}

// From the world to the first map; w is the partition fraction. A half of a texel is added, as Direct3D 9 has the
// middle of a texel there. jb_mp_s: 0x1039C200, 0x1039BFA0
static void R_GetSunShadowLookupMatrix(const GfxViewParms &viewParms, const GfxSunShadow &shadow, float halfTexelX, float halfTexelY,
    float height, GfxMatrix *lookupMatrix)
{
    for (int32_t row = 0; row < 4; ++row)
    {
        const float *in = viewParms.viewProjectionMatrix.m[row];
        lookupMatrix->m[row][0] = in[0] * 0.5f + in[3] * (0.5f + halfTexelX);
        lookupMatrix->m[row][1] = in[1] * (-0.5f * height) + in[3] * (0.5f * height + halfTexelY);
        lookupMatrix->m[row][2] = in[2];
        lookupMatrix->m[row][3] = shadow.partitionFraction[row];
    }
}

static void InitSunViewParms(const GfxSunShadow &shadow, const float sunAxis[3][3], GfxViewParms *viewParms)
{
    *viewParms = {};
    for (int32_t i = 0; i < 3; ++i)
        viewParms->origin[i] = -sunAxis[0][i];
    viewParms->origin[3] = 0.0f; // a direction
    memcpy(viewParms->axis, sunAxis, sizeof(viewParms->axis));
    viewParms->viewMatrix = shadow.viewMatrix;
}

static void ProjectToSun(const float *point, const float sunAxis[3][3], float *out)
{
    out[0] = -Dot3(point, sunAxis[1]);
    out[1] = Dot3(point, sunAxis[2]);
}

// jb_mp_s: 0x103A0030
void R_SetupSunShadowMaps(const GfxViewParms *viewParms, GfxSunShadow *sunShadow)
{
    float sunAxis[3][3];
    R_GetSunAxes(sunAxis);

    // The corners of the near plane and the eye.
    static const float corners[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    float points[5][2];
    const auto &m = viewParms->inverseViewProjectionMatrix.m;
    for (int32_t i = 0; i < 4; ++i)
    {
        float point[4];
        for (int32_t k = 0; k < 4; ++k)
            point[k] = (float)((double)corners[i][0] * m[0][k] + (double)corners[i][1] * m[1][k] + m[3][k]);
        const float scale = 1.0f / point[3];
        const float world[3] = { point[0] * scale, point[1] * scale, point[2] * scale };
        ProjectToSun(world, sunAxis, points[i]);
    }
    ProjectToSun(viewParms->origin, sunAxis, points[4]);

    float sampleSize = rdv.sm_sunSampleSizeNear.current.value;
    const SunProjectionInput input = { points, 5, sampleSize, (float)SUN_SHADOW_MAP_SIZE, SUN_SHADOW_PARTITION_COUNT };
    R_SetupSunShadowMapProjection(*viewParms, sunAxis, input, sunShadow);
    const float origin[3] = {};
    R_GetSceneExtentsAlongDir(origin, sunAxis[0], &sunShadow->nearClip, &sunShadow->farClip);
    for (int32_t i = 0; i < SUN_SHADOW_PARTITION_COUNT; ++i)
    {
        GfxViewParms &partition = sunShadow->partition[i].viewParms;
        InitSunViewParms(*sunShadow, sunAxis, &partition);
        R_SunShadowMapProjectionMatrix(sunShadow->viewOriginInClipSpace[i], sampleSize, SUN_SHADOW_MAP_SIZE, sunShadow->nearClip,
            sunShadow->farClip, &partition);
        float planes[9][4];
        const int32_t planeCount = R_SunShadowMapClipPlanes(*sunShadow, sampleSize, SUN_SHADOW_MAP_SIZE, planes);
        R_SetupShadowDpvs(&partition, planes, planeCount, i);
        sampleSize *= SUN_SHADOW_PARTITION_RATIO;
    }
    R_GetSunShadowLookupMatrix(sunShadow->partition[0].viewParms, *sunShadow, 0.5f * SUN_SHADOW_TEXEL, 0.25f * SUN_SHADOW_TEXEL, 0.5f,
        &sunShadow->lookupMatrix);
}

// Fits the projection to the box of the player. jb_mp_s: 0x1039B0A0
static void R_FitSunProjection(GfxViewParms *viewParms, const float *mins, const float *maxs, float (*corners)[2])
{
    auto &m = viewParms->viewProjectionMatrix.m;
    float low[2] = { 10000.0f, 10000.0f }, high[2] = { -10000.0f, -10000.0f };
    for (int32_t corner = 0; corner < 8; ++corner)
    {
        const float point[3] = { corner & 1 ? maxs[0] : mins[0], corner & 2 ? maxs[1] : mins[1], corner & 4 ? maxs[2] : mins[2] };
        for (int32_t k = 0; k < 2; ++k)
        {
            const float value = point[0] * m[0][k] + point[1] * m[1][k] + point[2] * m[2][k] + m[3][k];
            low[k] = std::min(low[k], value);
            high[k] = std::max(high[k], value);
        }
    }
    for (int32_t k = 0; k < 2; ++k)
    {
        const float scale = 2.0f / (high[k] - low[k]);
        const float shift = -(low[k] + high[k]) * 0.5f * scale;
        for (int32_t row = 0; row < 4; ++row)
            m[row][k] = m[row][k] * scale + m[row][3] * shift;
    }
    MatrixInverse44(viewParms->viewProjectionMatrix, &viewParms->inverseViewProjectionMatrix);
    for (int32_t corner = 0; corner < 8; ++corner)
    {
        const float point[3] = { corner & 1 ? maxs[0] : mins[0], corner & 2 ? maxs[1] : mins[1], corner & 4 ? maxs[2] : mins[2] };
        for (int32_t k = 0; k < 2; ++k)
            corners[corner][k] = point[0] * m[0][k] + point[1] * m[1][k] + point[2] * m[2][k] + m[3][k];
    }
}

// The box is the one of the player's radius, the pose is not known yet. jb_mp_s: 0x1039FE60
void R_SetupPlayerSunShadowMap(const GfxViewParms *viewParms, const float *playerOrigin, const float *mins, const float *maxs,
    GfxSunShadow *sunShadow)
{
    float sunAxis[3][3];
    R_GetSunAxes(sunAxis);
    GfxViewParms playerView = *viewParms;
    Copy3(playerOrigin, playerView.origin);
    playerView.origin[2] += 40.0f;
    float center[2];
    ProjectToSun(playerView.origin, sunAxis, center);
    float points[5][2];
    static const float corners[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    for (int32_t i = 0; i < 4; ++i)
        for (int32_t k = 0; k < 2; ++k)
            points[i][k] = center[k] + corners[i][k] * 5.0f;
    points[4][0] = center[0];
    points[4][1] = center[1];

    const float sampleSize = rdv.sm_sunSampleSizeNear.current.value;
    const SunProjectionInput input = { points, 5, sampleSize, (float)PLAYER_SHADOW_MAP_SIZE, 1 };
    R_SetupSunShadowMapProjection(playerView, sunAxis, input, sunShadow);

    const float origin[3] = {};
    R_GetSceneExtentsAlongDir(origin, sunAxis[0], &sunShadow->nearClip, &sunShadow->farClip);
    GfxViewParms &partition = sunShadow->partition[0].viewParms;
    InitSunViewParms(*sunShadow, sunAxis, &partition);
    R_SunShadowMapProjectionMatrix(sunShadow->viewOriginInClipSpace[0], sampleSize, PLAYER_SHADOW_MAP_SIZE, sunShadow->nearClip,
        sunShadow->farClip, &partition);
    sunShadow->width = sunShadow->height = PLAYER_SHADOW_MAP_SIZE;
    // What can throw a shadow is looked for in the map before it is fitted to the box. The size is the one of the other
    // maps, as in the DLL.
    float planes[9][4];
    const int32_t planeCount = R_SunShadowMapClipPlanes(*sunShadow, sampleSize, SUN_SHADOW_MAP_SIZE, planes);
    R_SetupShadowDpvs(&partition, planes, planeCount, 2);
    R_FitSunProjection(&partition, mins, maxs, sunShadow->boxCorners);
    R_GetSunShadowLookupMatrix(partition, *sunShadow, 0.5f / PLAYER_SHADOW_MAP_SIZE, 0.25f / PLAYER_SHADOW_MAP_SIZE, 1.0f,
        &sunShadow->lookupMatrix);
}

} // namespace qos
