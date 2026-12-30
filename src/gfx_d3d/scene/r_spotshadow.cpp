// Shadow maps of spot and omni lights: up to four of 512 x 512 below each other, and one for the player alone.

#include "r_scene_local.h"

#include <algorithm>

namespace qos
{

// A vector at a right angle: the axis that is farthest from dir, made flat. jb_mp_s: 0x1026D4B0
static void PerpendicularVector(const float *dir, float *out)
{
    int32_t axis = 0;
    for (int32_t i = 1; i < 3; ++i)
        if (fabsf(dir[i]) < fabsf(dir[axis]))
            axis = i;
    for (int32_t i = 0; i < 3; ++i)
        out[i] = (i == axis ? 1.0f : 0.0f) - dir[axis] * dir[i];
    Normalize3(out);
}

// jb_mp_s: 0x1038F250. The near plane is 6 units away.
static void R_SetViewParmsForLight(const GfxLight &light, GfxViewParms *viewParms)
{
    constexpr float zNear = 6.0f;
    *viewParms = {};
    auto &axis = viewParms->axis;
    for (int32_t i = 0; i < 3; ++i)
        axis[0][i] = -light.dir[i];
    PerpendicularVector(axis[0], axis[2]);
    Cross3(axis[2], axis[0], axis[1]);
    Copy3(light.origin, viewParms->origin);
    viewParms->origin[3] = 1.0f;

    auto &view = viewParms->viewMatrix.m;
    for (int32_t i = 0; i < 3; ++i)
    {
        view[i][0] = -axis[1][i];
        view[i][1] = axis[2][i];
        view[i][2] = axis[0][i];
    }
    for (int32_t i = 0; i < 3; ++i)
        view[3][i] = -(view[0][i] * light.origin[0] + view[1][i] * light.origin[1] + view[2][i] * light.origin[2]);
    view[3][3] = 1.0f;

    const float cosHalfFov = light.cosHalfFovOuter;
    const float tanHalfFov = sqrtf(1.0f - cosHalfFov * cosHalfFov) / cosHalfFov;
    auto &projection = viewParms->projectionMatrix.m;
    projection[0][0] = 1.0f / tanHalfFov;
    projection[1][1] = 1.0f / tanHalfFov;
    projection[2][2] = -light.radius / (zNear - light.radius);
    projection[2][3] = 1.0f;
    projection[3][2] = light.radius * zNear / (zNear - light.radius);
    viewParms->depthHackNearClip = projection[3][2];
    R_SetupViewProjectionMatrices(viewParms);
}

// The projection drawn in so that the box fills the map; not when a corner is behind the light.
// The second half of 0x1038F250.
static void R_FitProjectionToBounds(GfxViewParms *viewParms, const float *mins, const float *maxs)
{
    auto &m = viewParms->viewProjectionMatrix.m;
    float low[2] = { 10000.0f, 10000.0f }, high[2] = { -10000.0f, -10000.0f };
    for (int32_t corner = 0; corner < 8; ++corner)
    {
        const float point[3] = { corner & 1 ? maxs[0] : mins[0], corner & 2 ? maxs[1] : mins[1], corner & 4 ? maxs[2] : mins[2] };
        const float w = point[0] * m[0][3] + point[1] * m[1][3] + point[2] * m[2][3] + m[3][3];
        if (w <= 0.0f)
            return;
        for (int32_t k = 0; k < 2; ++k)
        {
            const float value = (point[0] * m[0][k] + point[1] * m[1][k] + point[2] * m[2][k] + m[3][k]) / w;
            low[k] = std::min(low[k], value);
            high[k] = std::max(high[k], value);
        }
    }
    for (int32_t k = 0; k < 2; ++k)
    {
        low[k] = std::clamp(low[k], -1.0f, 1.0f);
        high[k] = std::clamp(high[k], -1.0f, 1.0f);
        if (high[k] == low[k])
            high[k] = low[k] + 0.1f;
        const float scale = 2.0f / (high[k] - low[k]);
        const float shift = -(low[k] + high[k]) * 0.5f * scale;
        for (int32_t row = 0; row < 4; ++row)
            m[row][k] = m[row][k] * scale + m[row][3] * shift;
    }
    MatrixInverse44(viewParms->viewProjectionMatrix, &viewParms->inverseViewProjectionMatrix);
}

// From the world to the light's tile of the map. jb_mp_s: 0x1038EC90
static void R_GetSpotShadowLookupMatrix(const GfxViewParms &viewParms, int32_t tile, int32_t tileCount, GfxMatrix *lookupMatrix)
{
    const float top = (float)tile / (float)tileCount;
    const float bottom = top + 1.0f / (float)tileCount;
    for (int32_t row = 0; row < 4; ++row)
    {
        const float *in = viewParms.viewProjectionMatrix.m[row];
        lookupMatrix->m[row][0] = in[0] * 0.5f + in[3] * 0.5f;
        lookupMatrix->m[row][1] = in[1] * (top - bottom) * 0.5f + in[3] * (top + bottom) * 0.5f;
        lookupMatrix->m[row][2] = in[2];
        lookupMatrix->m[row][3] = in[3];
    }
}

// jb_mp_s: 0x10390CD0
bool R_AddSpotShadow(GfxViewInfo *viewInfo, GfxLight *light, uint32_t lightIndex, float fade)
{
    if (viewInfo->spotShadowCount >= MAX_SPOT_SHADOWS || light->cosHalfFovOuter <= 0.0f || light->cosHalfFovOuter >= 1.0f)
        return false;
    const int32_t index = viewInfo->spotShadowCount++;
    light->spotShadowIndex = index;
    GfxSpotShadow &shadow = viewInfo->spotShadows[index];
    shadow.lightIndex = lightIndex;
    shadow.light = light;
    shadow.fade = fade;
    shadow.info = {};
    R_SetViewParmsForLight(*light, &shadow.viewParms);
    R_GetSpotShadowLookupMatrix(shadow.viewParms, index, MAX_SPOT_SHADOWS, &shadow.lookupMatrix);
    if (!R_IsPrimaryLight(lightIndex))
    {
        // Dynamic lights lose their shadow where they end.
        const float *eye = viewInfo->viewParms.origin;
        const float delta[3] = { eye[0] - light->origin[0], eye[1] - light->origin[1], eye[2] - light->origin[2] };
        const float inside = (light->unknown_38 - sqrtf(Dot3(delta, delta))) / (light->unknown_38 * 0.25f);
        shadow.fade *= std::clamp(inside, 0.0f, 1.0f);
    }
    // The light of the last player: it also gets a map around the player.
    if (scene.playerEntity >= 0 && lightIndex == R_GetSceneFrame().lastPlayers[viewInfo->viewIndex].primaryLight
        && R_IsPrimaryLight(lightIndex))
    {
        const GfxSceneEntity &player = scene.dobjs[scene.playerEntity];
        GfxSpotShadow &own = viewInfo->playerSpotShadow;
        own = shadow;
        R_FitProjectionToBounds(&own.viewParms, player.mins, player.maxs);
        R_GetSpotShadowLookupMatrix(own.viewParms, 0, 1, &own.lookupMatrix);
        viewInfo->hasPlayerSpotShadow = true;
    }
    return true;
}

} // namespace qos
