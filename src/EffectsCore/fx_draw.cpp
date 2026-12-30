// The drawing of effects.
// Every function follows jb_mp_s.dll 1.1; the names are those of the Wii version.

#include "fx_draw.h"

#include "fx_beam.h"
#include "fx_marks.h"
#include "fx_math.h"
#include "fx_sprite.h"
#include "universal/snap_float.h"

#include <intrin.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace qos
{

FxRenderer fx_renderer;

void FX_SetRenderer(const FxRenderer &renderer)
{
    fx_renderer = renderer;
}

// One elem while it is drawn. 0xBC bytes in the DLL.
struct FxDrawState
{
    FxSystem *system;
    const FxEffect *effect;
    FxElem *elem; // null for trails
    const FxElemDef *elemDef;
    orientation_t orient;
    const FxCamera *camera;
    int32_t randomSeed;
    float msecLifeSpan;
    float msecElapsed;
    float normTimeUpdateEnd;
    float posWorld[3];
    float velDirWorld[3];
    FxElemVisualState visState;
    FxElemPreVisualState preVisState;
    float tint[4];
    float litTint[4];
};

// ---- the look of an elem ----

static void FX_LerpFloats(const float *from, const float *to, float lerp, int32_t count, float *out)
{
    for (int32_t i = 0; i < count; ++i)
        out[i] = (to[i] - from[i]) * lerp + from[i];
}

static float FX_VisRange(float base, float amplitude, int32_t randomSeed, FxRandKey key)
{
    return amplitude * FX_Random(randomSeed, key) + base;
}

// jb_mp_s: 0x102581B0
void FX_SetupVisualState(
    const FxElemDef *elemDef, int32_t randomSeed, float normTime, FxElemPreVisualState *preVisState)
{
    const int32_t intervalCount = elemDef->visStateIntervalCount;
    const float samplePos = (float)intervalCount * normTime;
    // Without intervals there is one sample; the DLL then reads the one in front of it, with weight 0.
    const int32_t index = std::max(std::min((int32_t)floorf(samplePos), intervalCount - 1), 0);
    preVisState->sampleLerp = samplePos - (float)index;
    preVisState->sampleLerpInv = 1.0f - preVisState->sampleLerp;
    preVisState->elemDef = elemDef;
    preVisState->refState = &elemDef->visSamples[index];
    preVisState->randomSeed = randomSeed;
    preVisState->distanceFade = 255;
}

static const FxElemVisStateSample *FX_GetNextVisState(const FxElemPreVisualState *preVisState)
{
    return preVisState->refState + (preVisState->elemDef->visStateIntervalCount ? 1 : 0);
}

// Size in both directions, without the scale. (In 0x10259450; 0x102580B0)
void FX_EvaluateSize(const FxElemPreVisualState *preVisState, FxElemVisualState *visState)
{
    const FxElemVisStateSample *sample = preVisState->refState;
    const FxElemVisStateSample *next = FX_GetNextVisState(preVisState);
    const auto evaluate = [&](int32_t i, FxRandKey key) {
        return FX_VisRange(sample->base.size[i], sample->amplitude.size[i], preVisState->randomSeed, key) *
                   preVisState->sampleLerpInv +
               FX_VisRange(next->base.size[i], next->amplitude.size[i], preVisState->randomSeed, key) *
                   preVisState->sampleLerp;
    };
    visState->size[0] = evaluate(0, FXRAND_SIZE_0);
    visState->size[1] = (preVisState->elemDef->flags & FX_ELEM_NONUNIFORM_SCALE) ? evaluate(1, FXRAND_SIZE_1)
                                                                                 : visState->size[0];
}

// jb_mp_s: 0x10256F40
static float FX_EvaluateScale(const FxElemPreVisualState *preVisState)
{
    const FxElemVisStateSample *sample = preVisState->refState;
    const FxElemVisStateSample *next = FX_GetNextVisState(preVisState);
    return FX_VisRange(sample->base.scale, sample->amplitude.scale, preVisState->randomSeed, FXRAND_SCALE) *
               preVisState->sampleLerpInv +
           FX_VisRange(next->base.scale, next->amplitude.scale, preVisState->randomSeed, FXRAND_SCALE) *
               preVisState->sampleLerp;
}

// The amplitude of a colour is the other end of its range, not a difference.
static float FX_InterpolateColor(const FxElemPreVisualState *preVisState, int32_t channel)
{
    const float random = FX_Random(preVisState->randomSeed, FXRAND_COLOR);
    const FxElemVisStateSample *sample = preVisState->refState;
    const FxElemVisStateSample *next = FX_GetNextVisState(preVisState);
    const float now = (float)sample->base.color[channel] * (1.0f - random) +
                      (float)sample->amplitude.color[channel] * random;
    const float then =
        (float)next->base.color[channel] * (1.0f - random) + (float)next->amplitude.color[channel] * random;
    return now * preVisState->sampleLerpInv + then * preVisState->sampleLerp;
}

// jb_mp_s: 0x10257EF0
void FX_EvaluateVisualState(const FxElemPreVisualState *preVisState, float msecLifeSpan, FxElemVisualState *visState)
{
    for (int32_t i = 0; i < 4; ++i)
        visState->color[i] = (uint8_t)_mm_cvtss_si32(_mm_set_ss(FX_InterpolateColor(preVisState, i)));
    visState->color[3] = (uint8_t)((preVisState->distanceFade * visState->color[3]) >> 8);

    // The angular velocity changes evenly inside of an interval.
    const int32_t seed = preVisState->randomSeed;
    const FxElemVisStateSample *sample = preVisState->refState;
    const FxElemVisStateSample *next = FX_GetNextVisState(preVisState);
    const float weightNext = preVisState->sampleLerp * preVisState->sampleLerp * 0.5f;
    const float weight = preVisState->sampleLerp - weightNext;
    const float rotation =
        FX_VisRange(sample->base.rotationTotal, sample->amplitude.rotationTotal, seed, FXRAND_ROTATION_DELTA) +
        FX_VisRange(sample->base.rotationDelta, sample->amplitude.rotationDelta, seed, FXRAND_ROTATION_DELTA) * weight +
        FX_VisRange(next->base.rotationDelta, next->amplitude.rotationDelta, seed, FXRAND_ROTATION_DELTA) * weightNext;
    visState->rotationTotal =
        FX_RandomFloat(preVisState->elemDef->initialRotation, seed, FXRAND_ROTATION) + rotation * msecLifeSpan;
}

// jb_mp_s: 0x102572D0
static void FX_ModulateColor(const float *tint, uint8_t *color)
{
    for (int32_t i = 0; i < 4; ++i)
        color[i] = (uint8_t)SnapFloatToInt((float)color[i] * tint[i]);
}

static const float *FX_GetElemTint(const FxDrawState *draw)
{
    return (draw->elemDef->flags & FX_ELEM_LIT_AT_SPAWN) ? draw->litTint : draw->tint;
}

// 1 up to the start of the range, 0 behind its end. jb_mp_s: 0x10256C60
static float FX_GetRangeNearness(float dist, const FxFloatRange &range)
{
    const float past = dist - range.base;
    if (past < 0.0f)
        return 1.0f;
    return range.amplitude > past ? 1.0f - past / range.amplitude : 0.0f;
}

// The elem fades out over the first range and in over the second one: fadeInRange and fadeOutRange have each
// other's names in load_fx.h. jb_mp_s: 0x10259230
static void FX_EvaluateDistanceFade(FxDrawState *draw)
{
    const FxFloatRange &farRange = draw->elemDef->fadeInRange;
    const FxFloatRange &nearRange = draw->elemDef->fadeOutRange;
    if (farRange.amplitude == 0.0f && nearRange.amplitude == 0.0f)
        return;
    const float dist = sqrtf(Vec3DistanceSq(draw->posWorld, draw->camera->origin));
    const float farFade = farRange.amplitude == 0.0f ? 1.0f : FX_GetRangeNearness(dist, farRange);
    const float nearFade = nearRange.amplitude == 0.0f ? 1.0f : 1.0f - FX_GetRangeNearness(dist, nearRange);
    // Rounded to the nearest even number after the half: 256 when nothing is taken away.
    draw->preVisState.distanceFade = (uint32_t)std::lrint(std::min(farFade, nearFade) * 255.0 + 0.5);
}

// jb_mp_s: 0x10259450
static void FX_DrawElement_Setup(FxDrawState *draw, int32_t msecElemBegin, int32_t sequence, const float *elemOrigin,
    float *outRealNormTime)
{
    FxSystem *system = draw->system;
    draw->randomSeed = FX_ElemRandomSeed(draw->effect, msecElemBegin, sequence);
    draw->msecLifeSpan = (float)FX_GetElemLifeSpan(draw->elemDef, draw->randomSeed);
    const int32_t msecElapsed = system->msecNow - msecElemBegin;
    draw->normTimeUpdateEnd = (float)msecElapsed / draw->msecLifeSpan;
    draw->msecElapsed = (float)msecElapsed;
    if (outRealNormTime)
        *outRealNormTime = draw->normTimeUpdateEnd;
    if (msecElapsed > (int32_t)draw->msecLifeSpan)
    {
        draw->normTimeUpdateEnd = 1.0f;
        draw->msecElapsed = draw->msecLifeSpan;
    }
    FX_GetOrientation(draw->elemDef, &draw->effect->frameAtSpawn, &draw->effect->frameNow, draw->randomSeed,
        &draw->orient);
    FX_OrientationPosToWorldPos(&draw->orient, elemOrigin, draw->posWorld);
    FX_SetupVisualState(draw->elemDef, draw->randomSeed, draw->normTimeUpdateEnd, &draw->preVisState);
    FX_EvaluateSize(&draw->preVisState, &draw->visState);
    draw->camera = &system->camera;
    FX_EvaluateDistanceFade(draw);
    if (draw->elemDef->flags & FX_ELEM_BLOCK_SIGHT)
    {
        const uint32_t alpha =
            (uint8_t)SnapFloatToInt(FX_InterpolateColor(&draw->preVisState, 3)); // 0x10258240
        const float opacity = (float)((draw->preVisState.distanceFade * alpha) >> 8) * 0.003921568859368563f;
        FX_AddVisBlocker(system, draw->posWorld, draw->visState.size[0], opacity);
    }
}

static float FX_GetMaxSize(const FxDrawState *draw)
{
    return std::max(draw->visState.size[0], draw->visState.size[1]);
}

// The velocity of the elem right now, with length 1. (In 0x10258B40 and 0x10258DB0)
static void FX_EvaluateVelocityDir(FxDrawState *draw)
{
    FX_GetVelocityAtTime(draw->elemDef, draw->randomSeed, draw->msecLifeSpan, draw->msecElapsed, &draw->orient,
        draw->elem->baseVel, draw->velDirWorld);
    Vec3Normalize(draw->velDirWorld);
}

// ---- culling ----

// jb_mp_s: 0x10256D40
static int32_t FX_CullElementForDraw_FrustumPlaneCount(const FxDrawState *draw)
{
    return (draw->elemDef->flags & FX_ELEM_DRAW_PAST_FOG) ? 5 : draw->camera->frustumPlaneCount;
}

// jb_mp_s: 0x10257AE0 (sprites), 0x10256E80 (lights), 0x10256ED0 (models), 0x10257980 (clouds)
static bool FX_CullElementForDraw(const FxDrawState *draw, float radius)
{
    return fx_dvars.cull &&
           FX_CullSphere(draw->camera, FX_CullElementForDraw_FrustumPlaneCount(draw), draw->posWorld, radius);
}

// jb_mp_s: 0x10256FC0
static bool FX_CullCylinder(const FxCamera *camera, int32_t frustumPlaneCount, const float *posWorld0,
    const float *posWorld1, float radius)
{
    for (int32_t i = 0; i < frustumPlaneCount; ++i)
    {
        const float *plane = camera->frustum[i];
        if (Vec3Dot(plane, posWorld0) - plane[3] <= -radius && Vec3Dot(plane, posWorld1) - plane[3] <= -radius)
            return true;
    }
    return false;
}

// jb_mp_s: 0x10257A00
static bool FX_CullElementForDraw_Tail(const FxDrawState *draw)
{
    if (!fx_dvars.cull)
        return false;
    float end[3];
    Vec3Mad(draw->posWorld, draw->visState.size[1] * -2.0f, draw->velDirWorld, end);
    return FX_CullCylinder(draw->camera, FX_CullElementForDraw_FrustumPlaneCount(draw), draw->posWorld, end,
        draw->visState.size[0]);
}

// ---- sprites ----

static uint8_t FX_PackByteRounded(float value)
{
    return (uint8_t)std::clamp(_mm_cvtss_si32(_mm_set_ss(value)), 0, 255);
}

// jb_mp_s: 0x10114280 (two at a time)
void FX_PackUnitVec(const float *unitVec, uint8_t *packed)
{
    for (int32_t i = 0; i < 3; ++i)
        packed[i] = FX_PackByteRounded(unitVec[i] * 127.0f + 127.0f);
    packed[3] = 63;
}

void FX_PackUnitVecTruncated(const float *unitVec, uint8_t *packed)
{
    for (int32_t i = 0; i < 3; ++i)
        packed[i] = (uint8_t)(int32_t)(unitVec[i] * 127.0 + 127.5);
    packed[3] = 63;
}

static void FX_FlushSpriteBatch(FxSystem *system)
{
    FxSpriteBatch *sprite = &system->sprite;
    if (sprite->indexCount && fx_renderer.addCodeMeshDrawSurf)
        fx_renderer.addCodeMeshDrawSurf(sprite->material, sprite->indices, sprite->indexCount, 0, 0, sprite->name);
    sprite->indexCount = 0;
}

// Sprites of the same material that follow each other become one draw surface. indices are the next ones of the
// frame's index buffer, so those of a batch lie behind each other.
static void FX_AddToSpriteBatch(FxDrawState *draw, Material *material, uint16_t *indices, uint32_t indexCount)
{
    FxSpriteBatch *sprite = &draw->system->sprite;
    // SUQOS: DEVIATION - the DLL does not look whether the indices follow. There, nobody else reserves any.
    if (sprite->material != material || sprite->indices + sprite->indexCount != indices)
    {
        FX_FlushSpriteBatch(draw->system);
        sprite->name = draw->effect->def->name;
        sprite->material = material;
        sprite->indices = indices;
    }
    sprite->indexCount += indexCount;
}

// The first corner and the size of the elem's tile in its texture. jb_mp_s: 0x10257170
static void FX_GetSpriteTexCoords(const FxDrawState *draw, float *s0, float *ds, float *t0, float *dt)
{
    const FxElemAtlas &atlas = draw->elemDef->atlas;
    const int32_t entryCount = atlas.entryCount;
    if (entryCount == 1)
    {
        *s0 = 0.0f;
        *ds = 1.0f;
        *t0 = 0.0f;
        *dt = 1.0f;
        return;
    }
    int32_t index = 0;
    switch (atlas.behavior & FX_ATLAS_START_MASK)
    {
    case FX_ATLAS_START_FIXED:
        index = atlas.index;
        break;
    case FX_ATLAS_START_RANDOM:
        index = (entryCount * FX_RandomBits(draw->randomSeed, FXRAND_TILE_START)) >> 16;
        break;
    default:
        index = (entryCount - 1) & draw->elem->sequence;
        break;
    }
    if (atlas.behavior & FX_ATLAS_PLAY_OVER_LIFE)
        index += (int32_t)((double)draw->normTimeUpdateEnd * entryCount);
    else if (atlas.fps)
        index += atlas.fps * (int32_t)draw->msecElapsed / 1000;
    if ((atlas.behavior & FX_ATLAS_LOOP_ONLY_N_TIMES) && index >= entryCount * atlas.loopCount)
        index = entryCount - 1;
    index &= entryCount - 1;
    const int32_t columnCount = 1 << atlas.colIndexBits;
    const int32_t rowCount = 1 << atlas.rowIndexBits;
    *s0 = (float)(index & (columnCount - 1)) / (float)columnCount;
    *ds = 1.0f / (float)columnCount;
    *t0 = (float)(index >> atlas.colIndexBits) / (float)rowCount;
    *dt = 1.0f / (float)rowCount;
}

// jb_mp_s: 0x10258730
static void FX_GenSpriteVerts(FxDrawState *draw, const float *tangent, const float *binormal, const float *normal)
{
    FX_EvaluateVisualState(&draw->preVisState, draw->msecLifeSpan, &draw->visState);
    if (!draw->visState.color[3] || !fx_renderer.reserveCodeMeshVerts || !fx_renderer.reserveCodeMeshIndices)
        return;
    uint16_t baseVertex = 0;
    GfxPackedVertex *verts = fx_renderer.reserveCodeMeshVerts(4, &baseVertex);
    if (!verts)
        return;
    uint16_t *indices = fx_renderer.reserveCodeMeshIndices(6);
    if (!indices)
        return;
    FX_AddToSpriteBatch(draw, FX_GetElemVisuals(draw->elemDef, draw->randomSeed).material, indices, 6);
    FX_ModulateColor(FX_GetElemTint(draw), draw->visState.color);

    const float cosRotation = cosf(draw->visState.rotationTotal);
    const float sinRotation = sinf(draw->visState.rotationTotal);
    float side[3], sideScaled[3], upScaled[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        side[i] = tangent[i] * cosRotation + binormal[i] * sinRotation;
        sideScaled[i] = side[i] * draw->visState.size[0];
        upScaled[i] = (tangent[i] * sinRotation - binormal[i] * cosRotation) * draw->visState.size[1];
    }
    float s0, ds, t0, dt;
    FX_GetSpriteTexCoords(draw, &s0, &ds, &t0, &dt);
    static constexpr float sideSigns[4] = { -1.0f, -1.0f, 1.0f, 1.0f };
    static constexpr float upSigns[4] = { 1.0f, -1.0f, -1.0f, 1.0f };
    for (int32_t i = 0; i < 4; ++i)
    {
        GfxPackedVertex *vert = &verts[i];
        for (int32_t j = 0; j < 3; ++j)
            vert->xyz[j] = draw->posWorld[j] + sideSigns[i] * sideScaled[j] + upSigns[i] * upScaled[j];
        vert->binormalSign = -1.0f;
        memcpy(vert->color, draw->visState.color, sizeof(vert->color));
        vert->texCoord[0] = sideSigns[i] < 0.0f ? s0 : s0 + ds;
        vert->texCoord[1] = upSigns[i] < 0.0f ? t0 : t0 + dt;
        FX_PackUnitVec(normal, vert->normal);
        FX_PackUnitVec(side, vert->tangent);
    }
    static constexpr uint16_t quad[6] = { 0, 1, 2, 2, 3, 0 };
    for (int32_t i = 0; i < 6; ++i)
        indices[i] = (uint16_t)(baseVertex + quad[i]);
}

// jb_mp_s: 0x10259160
static void FX_DrawElem_BillboardSprite(FxDrawState *draw)
{
    if (FX_CullElementForDraw(draw, FX_GetMaxSize(draw)))
        return;
    float tangent[3], normal[3];
    Vec3Scale(draw->camera->axis[0], -1.0f, normal);
    Vec3Scale(draw->camera->axis[1], -1.0f, tangent);
    FX_GenSpriteVerts(draw, tangent, draw->camera->axis[2], normal);
}

// jb_mp_s: 0x10259130
static void FX_DrawElem_OrientedSprite(FxDrawState *draw)
{
    if (!FX_CullElementForDraw(draw, FX_GetMaxSize(draw)))
        FX_GenSpriteVerts(draw, draw->orient.axis[1], draw->orient.axis[2], draw->orient.axis[0]);
}

// A sprite that lies along its velocity and ends at the elem. jb_mp_s: 0x10258DB0
static void FX_DrawElem_Tail(FxDrawState *draw)
{
    FX_EvaluateVelocityDir(draw);
    if (FX_CullElementForDraw_Tail(draw))
        return;
    Vec3Mad(draw->posWorld, -draw->visState.size[1], draw->velDirWorld, draw->posWorld);
    float toCamera[3], tangent[3], normal[3];
    Vec3Sub(draw->camera->origin, draw->posWorld, toCamera);
    Vec3Cross(draw->velDirWorld, toCamera, tangent);
    Vec3Normalize(tangent);
    Vec3Cross(tangent, draw->velDirWorld, normal);
    FX_GenSpriteVerts(draw, tangent, draw->velDirWorld, normal);
}

// ---- models, clouds and lights ----

// Turning gets slower and stops 300 ms after coming to rest. jb_mp_s: 0x10256CC0
static float FX_GetMsecForSamplingAxis(float msecElapsed, float msecLifeSpan, int32_t atRestFraction)
{
    const float msecAtRest = (float)atRestFraction * msecLifeSpan * 0.003921568859368563f;
    const float msecSince = msecElapsed - msecAtRest;
    if (msecSince <= 0.0f)
        return msecElapsed;
    if (msecSince < 300.0f)
        return msecElapsed - msecSince * msecSince * 0.001666666707023978f;
    return msecAtRest + 150.0f;
}

// jb_mp_s: 0x10258510
static void FX_SetPlacement(const FxDrawState *draw, FxScaledPlacement *placement)
{
    const float msec =
        FX_GetMsecForSamplingAxis(draw->msecElapsed, draw->msecLifeSpan, draw->elem->atRestFraction);
    float axis[3][3];
    FX_GetElemAxis(draw->elemDef, draw->randomSeed, &draw->orient, msec, axis);
    AxisToQuat(axis, placement->quat);
    Vec3Copy(draw->posWorld, placement->origin);
    placement->scale = draw->visState.scale;
}

// jb_mp_s: 0x10258B40
static void FX_DrawElem_Cloud(FxDrawState *draw)
{
    if (!fx_dvars.drawClouds)
        return;
    FX_EvaluateVelocityDir(draw);
    draw->visState.scale = FX_EvaluateScale(&draw->preVisState);
    if (draw->visState.scale == 0.0f || FX_CullElementForDraw(draw, draw->visState.scale + FX_GetMaxSize(draw)))
        return;
    _InterlockedIncrement(&draw->system->mainMemSystem->gfxCloudCount);
    if (!fx_renderer.addParticleCloud)
        return;
    GfxParticleCloud *cloud =
        fx_renderer.addParticleCloud(FX_GetElemVisuals(draw->elemDef, draw->randomSeed).material);
    if (!cloud)
        return;
    FX_EvaluateVisualState(&draw->preVisState, draw->msecLifeSpan, &draw->visState);
    FX_SetPlacement(draw, &cloud->placement);
    memcpy(cloud->color, draw->visState.color, sizeof(cloud->color));
    cloud->radius[0] = draw->visState.size[0];
    cloud->radius[1] = draw->visState.size[1];
    Vec3Sub(draw->posWorld, draw->velDirWorld, cloud->endpos);
}

// jb_mp_s: 0x1025A070
static void FX_DrawElem_Model(FxDrawState *draw)
{
    draw->visState.scale = FX_EvaluateScale(&draw->preVisState);
    if (draw->visState.scale == 0.0f)
        return;
    XModel *model = FX_GetElemVisuals(draw->elemDef, draw->randomSeed).model;
    if (FX_CullElementForDraw(draw, model->radius * draw->visState.scale))
        return;
    FxScaledPlacement placement;
    FX_SetPlacement(draw, &placement);
    if (draw->elemDef->flags & FX_ELEM_USE_MODEL_PHYSICS)
    {
        // jb_mp_s: 0x10259920
        void *physObj = FX_GetElemPhysObj(draw->elem);
        if (!physObj || !fx_hooks.getPhysObjPlacement)
            return;
        fx_hooks.getPhysObjPlacement(physObj, placement.origin, placement.quat);
    }
    if (fx_renderer.addModel)
        fx_renderer.addModel(model, &placement, &draw->elem->lightingHandle, FX_MODEL_RENDER_FX_FLAGS, 1.0f);
}

static bool FX_GetLightColor(FxDrawState *draw, float *rgb)
{
    if (FX_CullElementForDraw(draw, draw->visState.size[0]))
        return false;
    FX_EvaluateVisualState(&draw->preVisState, draw->msecLifeSpan, &draw->visState);
    for (int32_t i = 0; i < 3; ++i)
        rgb[i] = (float)draw->visState.color[2 - i] * 0.003921568859368563f;
    return true;
}

// jb_mp_s: 0x10258480
static void FX_DrawElem_Light(FxDrawState *draw)
{
    float rgb[3];
    if (FX_GetLightColor(draw, rgb) && fx_renderer.addOmniLight)
        fx_renderer.addOmniLight(draw->posWorld, draw->visState.size[0], rgb);
}

// jb_mp_s: 0x1025AA00
static void FX_DrawElem_SpotLight(FxDrawState *draw)
{
    float rgb[3];
    if (FX_GetLightColor(draw, rgb) && fx_renderer.addSpotLight)
        fx_renderer.addSpotLight(draw->posWorld, draw->orient.axis[0], draw->visState.size[0], rgb);
}

using FxDrawElemFunc = void (*)(FxDrawState *draw);
// jb_mp_s: 0x104B7034
static constexpr FxDrawElemFunc s_drawElemHandler[FX_ELEM_TYPE_COUNT] = {
    FX_DrawElem_BillboardSprite,
    FX_DrawElem_OrientedSprite,
    FX_DrawElem_Tail,
    nullptr, // trails have their own way
    FX_DrawElem_Cloud,
    FX_DrawElem_Model,
    FX_DrawElem_Light,
    FX_DrawElem_SpotLight,
    nullptr, // sounds, decals and runners do not live as elems
    nullptr,
    nullptr,
};

// jb_mp_s: 0x1025A020
static void FX_DrawElement(FxDrawState *draw, FxElem *elem)
{
    draw->elem = elem;
    draw->elemDef = FX_GetEffectElemDef(draw->effect, elem->defIndex);
    // Lights have a visual count too, although they have no visual.
    if (!draw->elemDef->visualCount || elem->msecBegin > draw->system->msecNow)
        return;
    const FxDrawElemFunc drawElem = s_drawElemHandler[draw->elemDef->elemType];
    if (!drawElem)
        return;
    FX_DrawElement_Setup(draw, elem->msecBegin, elem->sequence, elem->origin, nullptr);
    drawElem(draw);
}

// ---- trails ----

struct FxTrailSegmentDrawState
{
    const FxTrailDef *trailDef;
    float posWorld[3];
    float basis[2][3];
    float rotation;
    float size[2];
    float uCoord;
    uint8_t color[4];
};

// jb_mp_s: 0x10256E40
static void FX_TrailElem_UncompressBasis(const int8_t (*compressed)[3], float (*basis)[3])
{
    for (int32_t i = 0; i < 2; ++i)
        for (int32_t j = 0; j < 3; ++j)
            basis[i][j] = (float)compressed[i][j] * 0.007874015718698502f;
}

// jb_mp_s: 0x102570E0
static void FX_GenTrail_PopulateSegmentDrawState(const FxDrawState *draw, float spawnDist, float uCoordOffset,
    const float (*basis)[3], FxTrailSegmentDrawState *state)
{
    state->trailDef = draw->elemDef->trailDef;
    Vec3Copy(draw->posWorld, state->posWorld);
    memcpy(state->basis, basis, sizeof(state->basis));
    state->rotation = draw->visState.rotationTotal;
    state->size[0] = draw->visState.size[0];
    state->size[1] = draw->visState.size[1];
    state->uCoord = spawnDist / (float)state->trailDef->repeatDist + uCoordOffset;
    memcpy(state->color, draw->visState.color, sizeof(state->color));
}

// The cross section of the trail at one of its parts. jb_mp_s: 0x10257B60
static void FX_GenTrail_VertsForSegment(const FxTrailSegmentDrawState &state, GfxPackedVertex *verts)
{
    const float cosRotation = cosf(state.rotation);
    const float sinRotation = sinf(state.rotation);
    float side[3], up[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        side[i] = state.basis[0][i] * cosRotation + state.basis[1][i] * sinRotation;
        up[i] = state.basis[0][i] * sinRotation - state.basis[1][i] * cosRotation;
    }
    for (int32_t i = 0; i < state.trailDef->vertCount; ++i)
    {
        const FxTrailVertex &trailVert = state.trailDef->verts[i];
        GfxPackedVertex *vert = &verts[i];
        Vec3Mad(state.posWorld, trailVert.pos[0] * state.size[0], side, vert->xyz);
        Vec3Mad(vert->xyz, trailVert.pos[1] * state.size[1], up, vert->xyz);
        vert->binormalSign = -1.0f; // SUQOS: DEVIATION - the DLL leaves what was in the buffer.
        memcpy(vert->color, state.color, sizeof(vert->color));
        vert->texCoord[0] = state.uCoord;
        vert->texCoord[1] = trailVert.texCoord;
        float normal[3];
        Vec3Scale(side, trailVert.normal[0], normal);
        Vec3Mad(normal, trailVert.normal[1], up, normal);
        FX_PackUnitVecTruncated(normal, vert->normal);
        // Always the same tangent.
        vert->tangent[0] = 0xFE;
        vert->tangent[1] = 0x7F;
        vert->tangent[2] = 0x7F;
        vert->tangent[3] = 0x3F;
    }
}

// Two triangles for each line of the cross section, between each two parts. jb_mp_s: 0x10256D60
static void FX_GenTrail_Inds(const FxTrailDef *trailDef, int32_t gapCount, uint16_t baseVertex, uint16_t *indices)
{
    for (int32_t gap = 0; gap < gapCount; ++gap)
    {
        for (int32_t i = 0; i + 1 < trailDef->indCount; i += 2)
        {
            const uint16_t first = (uint16_t)(baseVertex + trailDef->inds[i]);
            const uint16_t second = (uint16_t)(baseVertex + trailDef->inds[i + 1]);
            const uint16_t firstNext = (uint16_t)(first + trailDef->vertCount);
            const uint16_t secondNext = (uint16_t)(second + trailDef->vertCount);
            const uint16_t quad[6] = { first, second, firstNext, secondNext, firstNext, second };
            memcpy(indices, quad, sizeof(quad));
            indices += 6;
        }
        baseVertex = (uint16_t)(baseVertex + trailDef->vertCount);
    }
}

// jb_mp_s: 0x10259970
static void FX_DrawTrail(FxDrawState *draw, FxTrail *trail)
{
    FxSystem *system = draw->system;
    draw->elemDef = FX_GetEffectElemDef(draw->effect, trail->defIndex);
    draw->elem = nullptr;
    if (!draw->elemDef->visualCount || trail->firstElemHandle == FX_HANDLE_NONE ||
        !fx_renderer.reserveCodeMeshVerts || !fx_renderer.reserveCodeMeshIndices)
        return;
    const FxTrailDef *trailDef = draw->elemDef->trailDef;

    // Keeps the texture coordinates small.
    const float firstSpawnDist = FX_TrailElemFromHandle(system, trail->firstElemHandle)->spawnDist;
    float uCoordOffset = -floorf(firstSpawnDist / (float)trailDef->repeatDist);
    if (trailDef->scrollTimeMsec)
    {
        const float scroll =
            (float)(system->msecNow % trailDef->scrollTimeMsec) / (float)trailDef->scrollTimeMsec;
        uCoordOffset += trailDef->scrollTimeMsec > 0 ? -scroll : 1.0f - scroll;
    }

    int32_t segmentLimit = 0;
    for (uint16_t handle = trail->firstElemHandle; handle != FX_HANDLE_NONE;)
    {
        const FxTrailElem *trailElem = FX_TrailElemFromHandle(system, handle);
        segmentLimit += trailElem->msecBegin <= system->msecNow;
        handle = trailElem->nextTrailElemHandle;
    }
    if (!segmentLimit)
        return;
    uint16_t baseVertex = 0;
    GfxPackedVertex *verts = fx_renderer.reserveCodeMeshVerts(segmentLimit * trailDef->vertCount, &baseVertex);
    if (!verts)
        return;

    FxTrailSegmentDrawState last = {};
    float lastNormTime = 1.0f;
    int32_t segmentCount = 0;
    const auto addSegment = [&](const FxTrailSegmentDrawState &state) {
        if (segmentCount < segmentLimit)
            FX_GenTrail_VertsForSegment(state, &verts[segmentCount++ * trailDef->vertCount]);
    };
    for (uint16_t handle = trail->firstElemHandle; handle != FX_HANDLE_NONE;)
    {
        const FxTrailElem *trailElem = FX_TrailElemFromHandle(system, handle);
        const uint16_t next = trailElem->nextTrailElemHandle;
        if (trailElem->msecBegin <= system->msecNow)
        {
            float normTime;
            FX_DrawElement_Setup(draw, trailElem->msecBegin, trailElem->sequence, trailElem->origin, &normTime);
            float basis[2][3];
            FX_TrailElem_UncompressBasis(trailElem->basis, basis);
            FX_EvaluateVisualState(&draw->preVisState, draw->msecLifeSpan, &draw->visState);
            FX_ModulateColor(FX_GetElemTint(draw), draw->visState.color);
            FxTrailSegmentDrawState state;
            FX_GenTrail_PopulateSegmentDrawState(draw, trailElem->spawnDist, uCoordOffset, basis, &state);
            // Parts that are over are not drawn, but the trail ends between the last of them and the next one.
            if (normTime < 1.0f)
            {
                if (handle == trail->firstElemHandle)
                {
                    if (!trailElem->sequence)
                        state.color[3] = 0;
                }
                else if (lastNormTime >= 1.0f)
                {
                    const float lerp = (1.0f - lastNormTime) / (normTime - lastNormTime);
                    FxTrailSegmentDrawState end = last;
                    FX_LerpFloats(&last.uCoord, &state.uCoord, lerp, 1, &end.uCoord);
                    FX_LerpFloats(last.posWorld, state.posWorld, lerp, 3, end.posWorld);
                    FX_LerpFloats(last.basis[0], state.basis[0], lerp, 3, end.basis[0]);
                    FX_LerpFloats(last.basis[1], state.basis[1], lerp, 3, end.basis[1]);
                    addSegment(end);
                }
                addSegment(state);
            }
            last = state;
            lastNormTime = normTime;
        }
        handle = next;
    }
    if (segmentCount <= 1)
        return;
    const int32_t indexCount = 3 * trailDef->indCount * (segmentCount - 1);
    uint16_t *indices = fx_renderer.reserveCodeMeshIndices(indexCount);
    if (!indices)
        return;
    FX_AddToSpriteBatch(
        draw, FX_GetElemVisuals(draw->elemDef, draw->randomSeed).material, indices, (uint32_t)indexCount);
    // SUQOS: DEVIATION - the DLL also writes the indices of one gap behind the last part, past what it reserved.
    FX_GenTrail_Inds(trailDef, segmentCount - 1, baseVertex, indices);
}

// ---- effects ----

static void FX_SetTint(const FxEffectTint &tint, FxDrawState *draw)
{
    for (int32_t i = 0; i < 4; ++i)
    {
        draw->tint[i] = (float)tint.color[i] * 0.003921568859368563f;
        draw->litTint[i] = (float)tint.spawnLighting[i] * 0.003921568859368563f * draw->tint[i];
    }
}

// jb_mp_s: 0x1025A1B0 (without tints), 0x1025A280 (FX_DrawSpriteEffect)
static void FX_DrawElemsOfEffect(FxSystem *system, FxEffect *effect, uint32_t elemClass)
{
    FxDrawState draw = {};
    draw.system = system;
    draw.effect = effect;
    FX_SetTint(system->effectTint[FX_EffectToHandle(system, effect)], &draw);
    for (uint16_t handle = effect->firstElemHandle[elemClass]; handle != FX_HANDLE_NONE;)
    {
        FxElem *elem = FX_ElemFromHandle(system, handle);
        FX_DrawElement(&draw, elem);
        handle = elem->nextElemHandleInEffect;
    }
}

// jb_mp_s: 0x1025A4F0
static void FX_DrawTrailsForEffect(FxSystem *system, FxEffect *effect)
{
    FxDrawState draw = {};
    draw.system = system;
    draw.effect = effect;
    FX_SetTint(system->effectTint[FX_EffectToHandle(system, effect)], &draw);
    for (uint16_t handle = effect->firstTrailHandle; handle != FX_HANDLE_NONE;)
    {
        FxTrail *trail = FX_TrailFromHandle(system, handle);
        FX_DrawTrail(&draw, trail);
        handle = trail->nextTrailHandle;
    }
}

// Effects from far to near; all trails come last. jb_mp_s: 0x1025A690
static void FX_DrawSpriteElems(FxSystem *system, bool drawSprites, bool drawClouds, bool drawTrails)
{
    system->gfxCloudCount = 0;
    system->sprite = {};
    uint16_t effectsWithTrails[FX_EFFECT_LIMIT];
    int32_t trailEffectCount = 0;
    FX_BeginIteratingOverEffects_Cooperative(system);
    for (long i = system->firstActiveEffect; i != system->firstNewEffect; ++i)
    {
        const uint16_t handle = system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)];
        FxEffect *effect = FX_EffectFromHandle(system, handle);
        if (drawSprites)
            FX_DrawElemsOfEffect(system, effect, FX_ELEM_CLASS_SPRITE);
        if (drawClouds)
            FX_DrawElemsOfEffect(system, effect, FX_ELEM_CLASS_CLOUD);
        if (effect->firstTrailHandle != FX_HANDLE_NONE && trailEffectCount < FX_EFFECT_LIMIT)
            effectsWithTrails[trailEffectCount++] = handle;
    }
    if (drawTrails)
    {
        for (int32_t i = 0; i < trailEffectCount; ++i)
            FX_DrawTrailsForEffect(system, FX_EffectFromHandle(system, effectsWithTrails[i]));
    }
    FX_EndIteratingOverEffects_Cooperative(system);
    FX_FlushSpriteBatch(system);
    system->sprite = {};
}

// jb_mp_s: 0x1025A880
void FX_AddNonSpriteDrawSurfs()
{
    if (!fx_dvars.enable || !fx_dvars.draw)
        return;
    FxSystem *system = FX_GetSystem();
    FX_BeginIteratingOverEffects_Cooperative(system);
    for (long i = system->firstActiveEffect; i != system->firstNewEffect; ++i)
    {
        FX_DrawElemsOfEffect(system,
            FX_EffectFromHandle(system, system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)]), FX_ELEM_CLASS_NONSPRITE);
    }
    FX_EndIteratingOverEffects_Cooperative(system);
}

// jb_mp_s: 0x10257860
void FX_FillGenerateVertsCmd(FxGenerateVertsCmd *cmd)
{
    cmd->system = FX_GetSystem();
    cmd->tanHalfFovY = fx_viewTanHalfFovY;
    cmd->enable = fx_dvars.enable;
    cmd->draw = fx_dvars.draw;
    cmd->drawSpriteEffect = fx_dvars.drawSpriteEffect;
    cmd->drawNonSpriteEffect = fx_dvars.drawNonSpriteEffect;
    cmd->drawTrailsEffect = fx_dvars.drawTrailsEffect;
}

constexpr int32_t FX_POSTLIGHT_LIMIT = 96;

static struct
{
    FxPostLight postLights[FX_POSTLIGHT_LIMIT];
    int32_t count;
} g_postLightInfo; // jb_mp_s: 0x115D7E80

static void FX_PostLight_Begin()
{
    g_postLightInfo.count = 0;
}

// jb_mp_s: 0x1024F630
void FX_PostLight_Add(const FxPostLight &postLight)
{
    if (g_postLightInfo.count != FX_POSTLIGHT_LIMIT)
        g_postLightInfo.postLights[g_postLightInfo.count++] = postLight;
}

// jb_mp_s: 0x1024F690
static void FX_PostLight_GenerateVerts(const FxCamera &camera)
{
    if (!fx_renderer.reserveCodeMeshVerts || !fx_renderer.reserveCodeMeshIndices || !fx_renderer.reserveCodeMeshArgs ||
        !fx_renderer.addCodeMeshDrawSurf)
        return;

    for (int32_t i = 0; i < g_postLightInfo.count; ++i)
    {
        const FxPostLight &pl = g_postLightInfo.postLights[i];
        float delta[3];
        Vec3Sub(pl.end, pl.begin, delta);
        const float lenSq = Vec3Dot(delta, delta);
        if (lenSq < 0.00009999999747378752f)
            continue;

        constexpr int32_t INDEX_COUNT = 84;
        constexpr int32_t VERT_COUNT = 16;
        uint16_t baseVertex = 0;
        uint32_t argOffset = 0;
        uint16_t *const indices = fx_renderer.reserveCodeMeshIndices(INDEX_COUNT);
        GfxPackedVertex *const verts = indices ? fx_renderer.reserveCodeMeshVerts(VERT_COUNT, &baseVertex) : nullptr;
        float(*const args)[4] = verts ? fx_renderer.reserveCodeMeshArgs(2, &argOffset) : nullptr;
        if (!args)
            break;

        fx_renderer.addCodeMeshDrawSurf(pl.material, indices, INDEX_COUNT, argOffset, 2, "PostLight");

        Vec3Sub(pl.begin, camera.origin, args[0]);
        args[0][3] = 1.0f / pl.radius;
        Vec3Copy(delta, args[1]);
        args[1][3] = 1.0f / lenSq;

        const float len = std::sqrt(lenSq);
        float dir[3] = {};
        if (len != 0.0f)
            Vec3Scale(delta, 1.0f / len, dir);

        float perp1[3], perp2[3];
        PerpendicularVector(dir, perp1);
        Vec3Cross(dir, perp1, perp2);

        const float outerRadius = pl.radius * 1.414213538169861f;
        float beginOffset[3], endOffset[3];
        Vec3Scale(dir, -pl.radius, beginOffset);
        Vec3Scale(dir, pl.radius, endOffset);

        for (int32_t j = 0; j < 8; ++j)
        {
            const float angle = (float)j * 2.0f * 3.141592741012573f * 0.125f;
            const float c = std::cos(angle);
            const float s = std::sin(angle);
            float radial[3];
            for (int32_t k = 0; k < 3; ++k)
                radial[k] = (perp1[k] * s + perp2[k] * c) * outerRadius;

            GfxPackedVertex &v0 = verts[j];
            GfxPackedVertex &v1 = verts[j + 8];
            for (int32_t k = 0; k < 3; ++k)
            {
                v0.xyz[k] = radial[k] + pl.begin[k] + beginOffset[k];
                v1.xyz[k] = radial[k] + pl.end[k] + endOffset[k];
            }
            std::memcpy(v0.color, pl.color, sizeof(v0.color));
            std::memcpy(v1.color, pl.color, sizeof(v1.color));
            v0.texCoord[0] = 0.0f;
            v0.texCoord[1] = 0.0f;
            v1.texCoord[0] = 0.0f;
            v1.texCoord[1] = 0.0f;
        }

        uint16_t *idx = indices;
        for (int32_t j = 0; j < 8; ++j)
        {
            const int32_t next = (j + 1) % 8;
            *idx++ = (uint16_t)(baseVertex + j);
            *idx++ = (uint16_t)(baseVertex + next);
            *idx++ = (uint16_t)(baseVertex + 8 + j);
            *idx++ = (uint16_t)(baseVertex + 8 + j);
            *idx++ = (uint16_t)(baseVertex + next);
            *idx++ = (uint16_t)(baseVertex + 8 + next);
        }
        for (int32_t j = 0; j < 6; j += 2)
        {
            *idx++ = (uint16_t)(baseVertex + j + 2);
            *idx++ = (uint16_t)(baseVertex + j + 1);
            *idx++ = baseVertex;
            *idx++ = (uint16_t)(baseVertex + j + 3);
            *idx++ = (uint16_t)(baseVertex + j + 2);
            *idx++ = baseVertex;
        }
        for (int32_t j = 0; j < 6; j += 2)
        {
            *idx++ = (uint16_t)(baseVertex + 8);
            *idx++ = (uint16_t)(baseVertex + 8 + j + 1);
            *idx++ = (uint16_t)(baseVertex + 8 + j + 2);
            *idx++ = (uint16_t)(baseVertex + 8);
            *idx++ = (uint16_t)(baseVertex + 8 + j + 2);
            *idx++ = (uint16_t)(baseVertex + 8 + j + 3);
        }
    }
}

// jb_mp_s: 0x1025A8F0
void FX_GenerateVerts(const FxGenerateVertsCmd *cmd)
{
    if (fx_renderer.beginCodeMeshVerts)
        fx_renderer.beginCodeMeshVerts();
    FX_Sprite_GenerateVerts(cmd->system->camera, cmd->tanHalfFovY);
    FX_Beam_GenerateVerts(cmd->system->camera);
    FX_PostLight_GenerateVerts(cmd->system->camera);
    if (cmd->enable && cmd->draw)
        FX_DrawSpriteElems(cmd->system, cmd->drawSpriteEffect, cmd->drawNonSpriteEffect, cmd->drawTrailsEffect);
    if (fx_renderer.endCodeMeshVerts)
        fx_renderer.endCodeMeshVerts();
    FX_ToggleVisBlockerFrame(cmd->system);
}

// jb_mp_s: 0x1025DB60
void FX_BeginUpdate()
{
    FX_BeginMarks();
    FX_Beam_Begin();
    FX_PostLight_Begin();
    FX_Sprite_Begin();
}

} // namespace qos
