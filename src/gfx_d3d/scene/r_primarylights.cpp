// The lights of the map that light entities, and which of them get a shadow map.

#include "r_scene_local.h"

#include <algorithm>

namespace qos
{

constexpr int32_t MAX_SHADOW_CLIENTS = 4;

struct GfxShadowedLightHistory // 72 bytes at 0x1105C7F8
{
    struct Entry
    {
        uint8_t lightIndex;
        bool isFadingOut;
        float fade;
    };
    uint32_t lightWasUsed[8];
    Entry entries[MAX_SPOT_SHADOWS];
    int32_t entryCount;
    int32_t lastUpdateTime;
};
static GfxShadowedLightHistory s_shadowHistory[MAX_SHADOW_CLIENTS];

// ---- which light sees what ----

static uint32_t GetLightRow()
{
    return g_world->sunPrimaryLightIndex + 1;
}

static uint32_t GetShadowBit(uint32_t entity, uint32_t lightIndex)
{
    const uint32_t rowSize = g_world->primaryLightCount - GetLightRow();
    return lightIndex - GetLightRow() + rowSize * entity;
}

static uint32_t GetEntityRow(int32_t localClientNum, uint32_t entnum)
{
    return entnum + gfxCfg.entCount * localClientNum;
}

// The cone points against dir. (KisakCOD's form)
static bool CullSphereFromCone(const float *origin, const float *dir, float cosHalfFov, const float *center, float radius)
{
    const float delta[3] = { center[0] - origin[0], center[1] - origin[1], center[2] - origin[2] };
    const float dist = Dot3(delta, dir);
    if (radius <= dist)
        return true;
    float perpendicular[3];
    for (int32_t i = 0; i < 3; ++i)
        perpendicular[i] = delta[i] - dist * dir[i];
    const float cosSq = cosHalfFov * cosHalfFov;
    const float discriminant = sqrtf(1.0f - cosSq) * dist - radius;
    return discriminant * discriminant <= Dot3(perpendicular, perpendicular) * cosSq;
}

// jb_mp_s: 0x1026BA70
static bool CullBoxFromCone(const float *origin, const float *dir, float cosHalfFov, const float *center, const float *halfSize)
{
    float delta[3], corner[3], perpendicular[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        delta[i] = center[i] - origin[i];
        corner[i] = delta[i] - (dir[i] < 0.0f ? -halfSize[i] : halfSize[i]);
    }
    const float dist = Dot3(corner, dir);
    if (dist >= 0.0f)
        return true;
    for (int32_t i = 0; i < 3; ++i)
        perpendicular[i] = corner[i] - dist * dir[i];
    const float perpLenSq = Dot3(perpendicular, perpendicular);
    const float cosSq = cosHalfFov * cosHalfFov;
    const float sinSq = 1.0f - cosSq;
    if (dist * dist * sinSq >= perpLenSq * cosSq)
        return false;
    const float scale = cosHalfFov / sqrtf(perpLenSq * sinSq);
    float separation = 0.0f;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float axis = dir[i] + scale * perpendicular[i];
        separation += axis * delta[i] - fabsf(axis * halfSize[i]);
    }
    return separation >= 0.0f;
}

bool R_CullBoxFromLight(const GfxLight &light, const float *mins, const float *maxs)
{
    if (BoxDistanceSq(light.origin, mins, maxs) >= light.radius * light.radius)
        return true;
    if (light.type != PRIMARY_LIGHT_SPOT)
        return false;
    float center[3], halfSize[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        center[i] = (mins[i] + maxs[i]) * 0.5f;
        halfSize[i] = center[i] - mins[i];
    }
    return CullBoxFromCone(light.origin, light.dir, light.cosHalfFovOuter, center, halfSize);
}

bool R_LightReachesBox(const GfxLight &light, const float *mins, const float *maxs)
{
    return BoxDistanceSq(light.origin, mins, maxs) <= light.radius * light.radius;
}

// The corners of a square around the far end of the cone. jb_mp_s: 0x10398920
static void R_GetSpotLightCorners(const GfxLight &light, float corners[4][3])
{
    const float slant = light.radius / light.cosHalfFovOuter;
    const float halfSize = sqrtf((float)((double)slant * slant - (double)light.radius * light.radius));
    static const float forwardAxis[3] = { 1.0f, 0.0f, 0.0f }, leftAxis[3] = { 0.0f, 1.0f, 0.0f };
    float right[3], up[3];
    Cross3(light.dir[0] <= light.dir[1] ? forwardAxis : leftAxis, light.dir, right);
    Normalize3(right);
    Cross3(light.dir, right, up);
    static const float signs[4][2] = { { 1, 1 }, { 1, -1 }, { -1, -1 }, { -1, 1 } };
    for (int32_t i = 0; i < 4; ++i)
        for (int32_t k = 0; k < 3; ++k)
            corners[i][k] = light.origin[k] - light.dir[k] * light.radius + right[k] * halfSize * signs[i][0] + up[k] * halfSize * signs[i][1];
}

void R_GetLightBounds(const GfxLight &light, float *mins, float *maxs)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        mins[i] = light.origin[i] - light.radius;
        maxs[i] = light.origin[i] + light.radius;
    }
    if (light.type != PRIMARY_LIGHT_SPOT)
        return;
    float corners[4][3];
    R_GetSpotLightCorners(light, corners);
    for (int32_t i = 0; i < 3; ++i)
    {
        float low = light.origin[i], high = light.origin[i];
        for (const float(&corner)[3] : corners)
        {
            low = std::min(low, corner[i]);
            high = std::max(high, corner[i]);
        }
        mins[i] = std::max(mins[i], low);
        maxs[i] = std::min(maxs[i], high);
    }
}

static bool CullSphereFromLight(const GfxLight &light, const float *origin, float radius)
{
    const float delta[3] = { origin[0] - light.origin[0], origin[1] - light.origin[1], origin[2] - light.origin[2] };
    const float reach = light.radius + radius;
    if (Dot3(delta, delta) >= reach * reach)
        return true;
    return light.type == PRIMARY_LIGHT_SPOT
        && CullSphereFromCone(light.origin, light.dir, light.cosHalfFovOuter, origin, radius);
}

// The lights are as in the map, not as a script has turned or moved them: so in the DLL.
template <typename Cull>
static void LinkToPrimaryLights(uint32_t *bits, uint32_t row, const Cull &isCulled)
{
    int32_t count;
    const GfxLight *lights = R_GetWorldLights(&count);
    for (uint32_t i = GetLightRow(); i < g_world->primaryLightCount && i < (uint32_t)count; ++i)
        if (!isCulled(lights[i]))
            BitSet(bits, GetShadowBit(row, i));
}

static void UnlinkFromPrimaryLights(uint32_t *bits, uint32_t row)
{
    for (uint32_t i = GetLightRow(); i < g_world->primaryLightCount; ++i)
    {
        const uint32_t bit = GetShadowBit(row, i);
        bits[bit >> 5] &= ~(1u << (bit & 31));
    }
}

// jb_mp_s: 0x103A2EE0
void R_LinkSphereToPrimaryLights(int32_t localClientNum, uint32_t entnum, const float *origin, float radius)
{
    if (g_world->primaryLightEntityShadowVis)
        LinkToPrimaryLights(g_world->primaryLightEntityShadowVis, GetEntityRow(localClientNum, entnum),
            [&](const GfxLight &light) { return CullSphereFromLight(light, origin, radius); });
}

// jb_mp_s: 0x103A2C20
void R_LinkBoxToPrimaryLights(int32_t localClientNum, uint32_t entnum, const float *mins, const float *maxs)
{
    if (g_world->primaryLightEntityShadowVis)
        LinkToPrimaryLights(g_world->primaryLightEntityShadowVis, GetEntityRow(localClientNum, entnum),
            [&](const GfxLight &light) { return R_CullBoxFromLight(light, mins, maxs); });
}

// jb_mp_s: 0x103A2960
void R_LinkDynEntToPrimaryLights(uint32_t dynEntId, int32_t type, const float *mins, const float *maxs)
{
    if (g_world->primaryLightDynEntShadowVis[type])
        LinkToPrimaryLights(g_world->primaryLightDynEntShadowVis[type], dynEntId,
            [&](const GfxLight &light) { return R_CullBoxFromLight(light, mins, maxs); });
}

void R_UnlinkEntityFromPrimaryLights(int32_t localClientNum, uint32_t entnum)
{
    if (g_world->primaryLightEntityShadowVis)
        UnlinkFromPrimaryLights(g_world->primaryLightEntityShadowVis, GetEntityRow(localClientNum, entnum));
}

void R_UnlinkDynEntFromPrimaryLights(uint32_t dynEntId, int32_t type)
{
    if (g_world->primaryLightDynEntShadowVis[type])
        UnlinkFromPrimaryLights(g_world->primaryLightDynEntShadowVis[type], dynEntId);
}

static bool IsSeen(const uint32_t *bits, uint32_t row, uint32_t lightIndex)
{
    return bits && lightIndex >= GetLightRow() && lightIndex < g_world->primaryLightCount && BitTest(bits, GetShadowBit(row, lightIndex));
}

bool R_IsEntityVisibleToPrimaryLight(int32_t localClientNum, uint32_t entnum, uint32_t lightIndex)
{
    return IsSeen(g_world->primaryLightEntityShadowVis, GetEntityRow(localClientNum, entnum), lightIndex);
}

bool R_IsDynEntVisibleToPrimaryLight(uint32_t dynEntId, int32_t type, uint32_t lightIndex)
{
    return IsSeen(g_world->primaryLightDynEntShadowVis[type], dynEntId, lightIndex);
}

void R_InitPrimaryLightShadows()
{
    memset(s_shadowHistory, 0, sizeof(s_shadowHistory));
}

// ---- which lights get a shadow map ----

// jb_mp_s: 0x103A3300, 0x103A34C0
static float R_ShadowedSpotLightScore(const GfxViewParms &viewParms, const GfxLight &light, bool isDynamic)
{
    const float intensity = light.color[0] * 0.299f + light.color[1] * 0.587f + light.color[2] * 0.114f;
    if (intensity == 0.0f)
        return 0.0f;
    float toFocus[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        const float eye = viewParms.origin[i] + rdv.sm_lightScore_eyeProjectDist.current.value * viewParms.axis[0][i];
        toFocus[i] = light.origin[i] - eye - light.dir[i] * light.radius * rdv.sm_lightScore_spotProjectFrac.current.value;
    }
    float dist = sqrtf(Dot3(toFocus, toFocus));
    if (isDynamic)
        dist /= rdv.sm_lightScore_dynamic.current.value;
    return intensity * light.radius / (dist + 1.0f);
}

// jb_mp_s: 0x103A2610
static void R_FadeOutShadowHistoryEntries(GfxShadowedLightHistory *history, float fadeDelta)
{
    for (int32_t i = 0; i < history->entryCount;)
    {
        GfxShadowedLightHistory::Entry &entry = history->entries[i];
        bool keep = BitTest(scene.litTechniqueLights, entry.lightIndex);
        if (keep && entry.isFadingOut)
        {
            entry.fade -= fadeDelta;
            keep = entry.fade >= 0.01f;
        }
        if (keep)
        {
            entry.isFadingOut = true;
            ++i;
        }
        else
        {
            entry = history->entries[--history->entryCount];
        }
    }
}

// jb_mp_s: 0x103A2740
static void R_AddShadowedLightToShadowHistory(GfxShadowedLightHistory *history, uint32_t lightIndex, float fadeDelta)
{
    for (int32_t i = 0; i < history->entryCount; ++i)
    {
        GfxShadowedLightHistory::Entry &entry = history->entries[i];
        if (entry.lightIndex != lightIndex)
            continue;
        entry.isFadingOut = false;
        entry.fade = std::min(entry.fade + fadeDelta, 1.0f);
        return;
    }
    if (history->entryCount < std::min(rdv.sm_maxLights.current.integer, MAX_SPOT_SHADOWS))
        history->entries[history->entryCount++] = { (uint8_t)lightIndex, false,
            BitTest(history->lightWasUsed, lightIndex) ? fadeDelta : 1.0f };
}

// Whether the pyramid around the light's cone is outside of the view. jb_mp_s: 0x103A66F0, 0x10398920
static bool R_CullSpotLight(const DpvsView &view, const GfxLight &light)
{
    static const float axisX[3] = { 1.0f, 0.0f, 0.0f };
    static const float axisY[3] = { 0.0f, 1.0f, 0.0f };
    const float slant = light.radius / light.cosHalfFovOuter;
    const float halfSize = sqrtf(slant * slant - light.radius * light.radius);
    float right[3], up[3];
    Cross3(light.dir[0] <= light.dir[1] ? axisX : axisY, light.dir, right);
    Normalize3(right);
    Cross3(light.dir, right, up);
    float points[5][3];
    Copy3(light.origin, points[4]);
    for (int32_t i = 0; i < 4; ++i)
        for (int32_t k = 0; k < 3; ++k)
            points[i][k] = light.origin[k] - light.radius * light.dir[k] + (i & 1 ? -halfSize : halfSize) * right[k]
                + (i & 2 ? -halfSize : halfSize) * up[k];
    for (int32_t i = 0; i < view.planeCount; ++i)
    {
        const float *plane = view.planes[i].coeffs;
        if (std::all_of(points, points + 5, [plane](const float *point) { return Dot3(plane, point) <= -plane[3]; }))
            return true;
    }
    return false;
}

// jb_mp_s: 0x103A31E0
static void R_MarkVisibleDynamicLights(const GfxViewInfo &viewInfo)
{
    const float *eye = viewInfo.viewParms.origin;
    for (int32_t i = g_comWorld ? (int32_t)g_comWorld->primaryLightCount : 0; i < viewInfo.lightCount; ++i)
    {
        const GfxLight &light = viewInfo.lights[i];
        const float delta[3] = { eye[0] - light.origin[0], eye[1] - light.origin[1], eye[2] - light.origin[2] };
        // Such a light has the distance from which it is seen here.
        if (light.unknown_38 * light.unknown_38 > Dot3(delta, delta) && !R_CullSpotLight(R_GetDpvsView(SCENE_VIEW_CAMERA), light))
            BitSet(scene.litTechniqueLights, i);
    }
}

// jb_mp_s: 0x103A3640
void R_ChooseShadowedLights(GfxViewInfo *viewInfo)
{
    GfxSceneFrame &frame = R_GetSceneFrame();
    GfxShadowedLightHistory &history = s_shadowHistory[viewInfo->localClientNum & (MAX_SHADOW_CLIENTS - 1)];
    const uint32_t sun = g_world->sunPrimaryLightIndex;
    const int32_t timeDelta = viewInfo->sceneDef.time - history.lastUpdateTime;
    if (timeDelta)
    {
        R_MarkVisibleDynamicLights(*viewInfo);
        history.lastUpdateTime = viewInfo->sceneDef.time;
        // SUQOS: DEVIATION - time that goes back (a new map) counts as none; the DLL would take it for a very long time.
        const float fadeDelta = 0.001f / rdv.sm_spotShadowFadeTime.current.value * (float)std::max(timeDelta, 0);
        R_FadeOutShadowHistoryEntries(&history, fadeDelta);

        struct Candidate
        {
            uint32_t lightIndex;
            float score;
        };
        std::vector<Candidate> candidates;
        for (int32_t place = 0; place < ((viewInfo->lightCount + 31) & ~31); ++place)
        {
            const int32_t i = place ^ 31; // from the highest bit of each word down: the first of two equal ones wins
            if (!i || i >= viewInfo->lightCount || !BitTest(scene.litTechniqueLights, i))
                continue;
            if ((uint32_t)i == sun)
            {
                if (rdv.sm_sunShadowEnable.current.enabled)
                    BitSet(frame.lightHasShadowMap, i);
                continue;
            }
            const GfxLight &light = viewInfo->lights[i];
            const float score = light.canUseShadowMap ? R_ShadowedSpotLightScore(viewInfo->viewParms, light, !R_IsPrimaryLight(i)) : 0.0f;
            if (score != 0.0f)
                candidates.push_back({ (uint32_t)i, score });
        }
        std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) { return a.score > b.score; });
        if ((int32_t)candidates.size() > rdv.sm_maxLights.current.integer)
            candidates.resize(rdv.sm_maxLights.current.integer);
        for (const Candidate &candidate : candidates)
            R_AddShadowedLightToShadowHistory(&history, candidate.lightIndex, fadeDelta);
        memcpy(history.lightWasUsed, scene.litTechniqueLights, sizeof(history.lightWasUsed));
    }
    else if (sun && BitTest(scene.litTechniqueLights, sun))
    {
        BitSet(frame.lightHasShadowMap, sun);
    }
    const bool canDrawSpotShadows = rdv.r_rendererInUse.current.integer != GFX_RENDERER_SHADER_2
        || gfxMetrics.shadowmapBuildTechType != TECHNIQUE_BUILD_SHADOWMAP_COLOR;
    viewInfo->spotShadowCount = 0;
    viewInfo->hasPlayerSpotShadow = false;
    if (!canDrawSpotShadows || !rdv.sm_spotShadowEnable.current.enabled)
        return;
    for (int32_t i = 0; i < history.entryCount; ++i)
    {
        const GfxShadowedLightHistory::Entry &entry = history.entries[i];
        if (entry.lightIndex < viewInfo->lightCount
            && R_AddSpotShadow(viewInfo, &viewInfo->lights[entry.lightIndex], entry.lightIndex, entry.fade))
            BitSet(frame.lightHasShadowMap, entry.lightIndex);
    }
}

} // namespace qos
