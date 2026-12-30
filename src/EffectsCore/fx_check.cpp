// suqos_fxcheck: plays effects without a window, a world or a renderer and reports what is wrong with them.
//   suqos_fxcheck <game folder> [map] [-v]                every effect of the start-up zones and the map
//   suqos_fxcheck <game folder> [map] -effect <name>      the elems of one effect over time

#include "fx_marks.h"
#include "fx_math.h"
#include "fx_system.h"

#include "database/zone/zone_registry.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

void Zone_Error(const char *fmt, ...)
{
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    throw std::runtime_error(text);
}

void DB_SetDumpFunction(XAssetType, DumpFn) {}

constexpr int32_t CHECK_START_MSEC = 1000;
constexpr int32_t CHECK_PLAY_MSEC = 10000;
constexpr int32_t CHECK_FRAME_MSEC = 33;
constexpr int32_t CHECK_FOREVER_MSEC = 1000000;
constexpr int32_t CHECK_MAX_REPORTS = 200;

static const char *g_gameFolder;
static const char *g_effectName = "-"; // that is played now
static int32_t g_problemCount;
static std::set<std::string> g_problems;

static const char *const g_elemTypeNames[FX_ELEM_TYPE_COUNT] = {
    "billboard", "oriented", "tail", "trail", "cloud", "model", "omni light", "spot light", "sound", "decal", "runner",
};

static const char *GetElemTypeName(uint8_t elemType)
{
    return elemType < FX_ELEM_TYPE_COUNT ? g_elemTypeNames[elemType] : "<bad type>";
}

// Each problem of an effect is told once.
static void Problem(const char *fmt, ...)
{
    char text[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    if (!g_problems.insert(std::string(g_effectName) + text).second)
        return;
    if (++g_problemCount <= CHECK_MAX_REPORTS)
        printf("PROBLEM %s: %s\n", g_effectName, text);
}

static bool IsFinite(const float *values, int32_t count)
{
    return std::all_of(values, values + count, [](float value) { return std::isfinite(value); });
}

// ---- a renderer that only looks ----

struct CheckStats
{
    int64_t sprites;
    int64_t drawSurfs;
    int64_t clouds;
    int64_t models;
    int64_t lights;
    int64_t sounds;
    int64_t markSurfs;
    int32_t peakEffects;
    int32_t peakElems;
};
static CheckStats g_stats;

constexpr int32_t CHECK_VERT_LIMIT = 0x4000;
constexpr int32_t CHECK_INDEX_LIMIT = 0x8000;

template <typename Vertex>
struct CheckMesh
{
    std::vector<Vertex> verts = std::vector<Vertex>(CHECK_VERT_LIMIT);
    std::vector<uint16_t> indices = std::vector<uint16_t>(CHECK_INDEX_LIMIT);
    int32_t vertCount = 0;
    int32_t indexCount = 0;

    void Begin()
    {
        vertCount = 0;
        indexCount = 0;
    }
    Vertex *ReserveVerts(int32_t count, uint16_t *baseVertex)
    {
        if (count <= 0 || vertCount + count > CHECK_VERT_LIMIT)
            return nullptr;
        *baseVertex = (uint16_t)vertCount;
        vertCount += count;
        return &verts[(size_t)*baseVertex];
    }
    uint16_t *ReserveIndices(int32_t count)
    {
        if (count <= 0 || indexCount + count > CHECK_INDEX_LIMIT)
            return nullptr;
        uint16_t *reserved = &indices[(size_t)indexCount];
        indexCount += count;
        return reserved;
    }
    void CheckSurf(const char *what, const Material *material, const uint16_t *surfIndices, uint32_t count) const
    {
        if (!material)
            Problem("%s without a material", what);
        if (!count || count % 3 || surfIndices < indices.data() ||
            surfIndices + count > indices.data() + indexCount)
        {
            Problem("%s with %u indices outside of what was reserved", what, count);
            return;
        }
        for (uint32_t i = 0; i < count; ++i)
        {
            if (surfIndices[i] >= vertCount)
            {
                Problem("%s with a bad index", what);
                return;
            }
        }
    }
    // The vertices are written after or before the surface is added, so they are looked at when all is done.
    void CheckVerts(const char *what) const
    {
        for (int32_t i = 0; i < vertCount; ++i)
        {
            const Vertex &vert = verts[(size_t)i];
            if (!IsFinite(vert.xyz, 3) || !IsFinite(vert.texCoord, 2))
            {
                Problem("%s with a vertex that is not finite", what);
                return;
            }
        }
    }
};
static CheckMesh<GfxPackedVertex> g_codeMesh;
static CheckMesh<GfxMarkVertex> g_markMesh;
static GfxParticleCloud g_clouds[GFX_PARTICLE_CLOUD_LIMIT];
static int32_t g_cloudCount;

static void CheckLight(const float *origin, float radius, const float *rgb)
{
    ++g_stats.lights;
    if (!IsFinite(origin, 3) || !std::isfinite(radius) || !IsFinite(rgb, 3))
        Problem("light that is not finite");
}

static void SetCheckRenderer()
{
    FxRenderer renderer;
    renderer.beginCodeMeshVerts = [] { g_codeMesh.Begin(); };
    renderer.endCodeMeshVerts = [] { g_codeMesh.CheckVerts("sprite or trail"); };
    renderer.reserveCodeMeshVerts = [](int32_t count, uint16_t *base) { return g_codeMesh.ReserveVerts(count, base); };
    renderer.reserveCodeMeshIndices = [](int32_t count) { return g_codeMesh.ReserveIndices(count); };
    renderer.addCodeMeshDrawSurf = [](Material *material, const uint16_t *indices, uint32_t count, uint32_t, uint32_t,
                                       const char *) {
        ++g_stats.drawSurfs;
        g_stats.sprites += count / 6;
        g_codeMesh.CheckSurf("draw surface", material, indices, count);
    };
    renderer.addParticleCloud = [](Material *material) -> GfxParticleCloud * {
        ++g_stats.clouds;
        if (!material)
            Problem("cloud without a material");
        return g_cloudCount < GFX_PARTICLE_CLOUD_LIMIT ? &g_clouds[g_cloudCount++] : nullptr;
    };
    renderer.addModel = [](XModel *model, const FxScaledPlacement *placement, uint16_t *, uint32_t, float) {
        ++g_stats.models;
        if (!model || !IsFinite(placement->quat, 4) || !IsFinite(placement->origin, 3) ||
            !std::isfinite(placement->scale))
            Problem("model whose placement is not finite");
    };
    renderer.addOmniLight = CheckLight;
    renderer.addSpotLight = [](const float *origin, const float *dir, float radius, const float *rgb) {
        CheckLight(origin, radius, rgb);
        if (!IsFinite(dir, 3))
            Problem("spot light whose direction is not finite");
    };
    renderer.beginMarkMeshVerts = [] { g_markMesh.Begin(); };
    renderer.endMarkMeshVerts = [] { g_markMesh.CheckVerts("mark"); };
    renderer.reserveMarkMeshVerts = [](int32_t count, uint16_t *base) { return g_markMesh.ReserveVerts(count, base); };
    renderer.reserveMarkMeshIndices = [](int32_t count) { return g_markMesh.ReserveIndices(count); };
    renderer.addMarkMeshDrawSurf = [](Material *material, const GfxMarkContext &, const uint16_t *indices,
                                       uint32_t count) {
        ++g_stats.markSurfs;
        g_markMesh.CheckSurf("mark surface", material, indices, count);
    };
    FX_SetRenderer(renderer);
}

// ---- an empty world ----

struct CheckPhysObj
{
    float origin[3];
    float quat[4];
};
static std::set<CheckPhysObj *> g_physObjs;

// Every surface is a square of two triangles.
static void CheckMarkFragments(const FxMarkFragments &fragments, FxMarkFragmentsCallback callback, void *context)
{
    FxMarkTri tris[2] = {};
    FxMarkPoint points[4] = {};
    for (int32_t i = 0; i < 4; ++i)
    {
        const float side = i == 0 || i == 3 ? -fragments.radius : fragments.radius;
        const float up = i < 2 ? -fragments.radius : fragments.radius;
        Vec3Mad(fragments.origin, side, fragments.axis[1], points[i].xyz);
        Vec3Mad(points[i].xyz, up, fragments.axis[2], points[i].xyz);
        Vec3Copy(fragments.axis[0], points[i].normal);
    }
    const uint16_t indices[2][3] = { { 0, 1, 2 }, { 2, 3, 0 } };
    for (int32_t i = 0; i < 2; ++i)
    {
        memcpy(tris[i].indices, indices[i], sizeof(tris[i].indices));
        const bool isWorld = fragments.against == MARK_FRAGMENTS_AGAINST_BRUSHES;
        tris[i].context.modelTypeAndSurf = isWorld ? MARK_MODEL_TYPE_WORLD_BRUSH : MARK_MODEL_TYPE_WORLD_MODEL;
    }
    callback(context, 2, tris, 4, points, fragments.origin, fragments.axis[1]);
}

static void SetCheckHooks()
{
    FxHooks hooks;
    hooks.print = [](const char *text) { printf("%s", text); };
    hooks.trace = [](FxTraceResults *results, const float *start, const float *end, const float *mins,
                      const float *maxs, int32_t) {
        if (!IsFinite(start, 3) || !IsFinite(end, 3))
            Problem("trace that is not finite");
        if (!IsFinite(mins, 3) || !IsFinite(maxs, 3))
            Problem("collision box that is not finite");
        *results = {};
        results->fraction = 1.0f;
    };
    hooks.playSound = [](snd_alias_list_t *, const float *origin) {
        ++g_stats.sounds;
        if (!IsFinite(origin, 3))
            Problem("sound at a place that is not finite");
    };
    hooks.createPhysObj = [](XModel *model, const float *origin, const float *quat, const float *velocity,
                              const float *angularVelocity) -> void * {
        if (!model)
            Problem("physics without a model");
        if (!IsFinite(origin, 3) || !IsFinite(quat, 4) || !IsFinite(velocity, 3) || !IsFinite(angularVelocity, 3))
            Problem("physics object that is not finite");
        CheckPhysObj *physObj = new CheckPhysObj;
        Vec3Copy(origin, physObj->origin);
        memcpy(physObj->quat, quat, sizeof(physObj->quat));
        g_physObjs.insert(physObj);
        return physObj;
    };
    hooks.destroyPhysObj = [](void *physObj) {
        if (!g_physObjs.erase((CheckPhysObj *)physObj))
            Problem("physics object freed that is not there");
        else
            delete (CheckPhysObj *)physObj;
    };
    hooks.getPhysObjPlacement = [](void *physObj, float *origin, float *quat) {
        const CheckPhysObj *checkObj = (const CheckPhysObj *)physObj;
        Vec3Copy(checkObj->origin, origin);
        memcpy(quat, checkObj->quat, sizeof(checkObj->quat));
    };
    FX_SetHooks(hooks);
    FX_SetMarkFragments(CheckMarkFragments);
}

// ---- definitions ----

static int32_t GetElemDefCount(const FxEffectDef *def)
{
    return def->elemDefCountLooping + def->elemDefCountOneShot + def->elemDefCountEmission;
}

static void CheckRef(int32_t index, const char *what, const FxEffectDefRef &ref)
{
    if (ref.handle && DB_IsXAssetDefault(ASSET_TYPE_FX, ref.handle->name))
        Problem("elem %d: %s names the effect %s, which is missing", index, what, ref.handle->name);
}

static void CheckDef(const FxEffectDef *def)
{
    if (def->elemDefCountLooping < 0 || def->elemDefCountOneShot < 0 || def->elemDefCountEmission < 0 ||
        GetElemDefCount(def) > 256 || (GetElemDefCount(def) && !def->elemDefs))
    {
        Problem("bad elem counts %d %d %d", def->elemDefCountLooping, def->elemDefCountOneShot,
            def->elemDefCountEmission);
        return;
    }
    for (int32_t i = 0; i < GetElemDefCount(def); ++i)
    {
        const FxElemDef &elemDef = def->elemDefs[i];
        const char *type = GetElemTypeName(elemDef.elemType);
        if (elemDef.elemType >= FX_ELEM_TYPE_COUNT)
        {
            Problem("elem %d: bad type %u", i, elemDef.elemType);
            continue;
        }
        CheckRef(i, "effectOnImpact", elemDef.effectOnImpact);
        CheckRef(i, "effectOnDeath", elemDef.effectOnDeath);
        CheckRef(i, "effectEmitted", elemDef.effectEmitted);
        const bool livesAsElem = elemDef.elemType <= FX_ELEM_TYPE_SPOT_LIGHT;
        if (livesAsElem && (!elemDef.visSamples || !elemDef.velSamples))
            Problem("elem %d (%s): no samples", i, type);
        if (livesAsElem && (!elemDef.velIntervalCount || !elemDef.visStateIntervalCount))
            Problem("elem %d (%s): no intervals (%u velocity, %u visual)", i, type, elemDef.velIntervalCount,
                elemDef.visStateIntervalCount);
        if (i < def->elemDefCountLooping && elemDef.elemType != FX_ELEM_TYPE_TRAIL &&
            elemDef.spawn.looping.intervalMsec <= 0)
            Problem("elem %d (%s): loops every %d ms", i, type, elemDef.spawn.looping.intervalMsec);
        if (elemDef.elemType <= FX_ELEM_TYPE_TAIL &&
            (elemDef.atlas.entryCount < 1 || (elemDef.atlas.entryCount & (elemDef.atlas.entryCount - 1))))
            Problem("elem %d (%s): %d tiles, which is no power of 2", i, type, elemDef.atlas.entryCount);
        if (elemDef.elemType == FX_ELEM_TYPE_TRAIL &&
            (!elemDef.trailDef || elemDef.trailDef->repeatDist <= 0 || elemDef.trailDef->splitDist <= 0))
            Problem("elem %d: bad trail", i);
        if (elemDef.elemType == FX_ELEM_TYPE_OMNI_LIGHT || elemDef.elemType == FX_ELEM_TYPE_SPOT_LIGHT)
            continue;
        for (int32_t visual = 0; visual < elemDef.visualCount; ++visual)
        {
            if (elemDef.elemType == FX_ELEM_TYPE_DECAL)
            {
                const FxElemMarkVisuals &visuals = elemDef.visuals.markArray[visual];
                if (!visuals.materials[0] || !visuals.materials[1])
                    Problem("elem %d (decal): visual %d has no material", i, visual);
                continue;
            }
            const FxElemVisuals &visuals =
                elemDef.visualCount == 1 ? elemDef.visuals.instance : elemDef.visuals.array[visual];
            if (!visuals.anonymous)
                Problem("elem %d (%s): visual %d is empty", i, type, visual);
            else if (elemDef.elemType == FX_ELEM_TYPE_RUNNER)
                CheckRef(i, "runner", visuals.effectDef);
            else if (elemDef.elemType == FX_ELEM_TYPE_SOUND && DB_IsXAssetDefault(ASSET_TYPE_SOUND, visuals.soundName))
                Problem("elem %d: the sound %s is missing", i, visuals.soundName);
        }
    }
}

// ---- playing ----

// As in CG_DrawActiveFrame (0x102A4400) and the jobs that it starts (0x1045A980, 0x1045A890).
static void RunFrame(int32_t msecNow)
{
    FxSystem *system = FX_GetSystem();
    FX_BeginUpdate();
    FX_SetNextUpdateTime(msecNow);
    const FxViewParms view = {
        0.8f, 0.6f, { -300.0f, 0.0f, 50.0f }, { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, { 0.0f, 0.0f, 0.0f } };
    FX_SetNextUpdateCamera(view, 0.0f);
    FX_UpdateNonDependent();
    FX_UpdateRemaining();
    FX_EndUpdate();
    FX_GenerateMarkVertsForWorld();
    static const uint8_t smodelVisLods[1] = { 1 };
    FX_GenerateMarkVertsForStaticModels(smodelVisLods);
    FX_SortEffects(system);
    FX_AddNonSpriteDrawSurfs();
    g_cloudCount = 0;
    FxGenerateVertsCmd cmd;
    FX_FillGenerateVertsCmd(&cmd);
    FX_GenerateVerts(&cmd);
    for (int32_t i = 0; i < g_cloudCount; ++i)
    {
        if (!IsFinite(g_clouds[i].placement.quat, 4) || !IsFinite(g_clouds[i].placement.origin, 3) ||
            !IsFinite(g_clouds[i].endpos, 3) || !IsFinite(g_clouds[i].radius, 2))
            Problem("cloud that is not finite");
    }
}

static void GetElemWorldPos(const FxEffect *effect, const FxElem *elem, float *posWorld)
{
    const FxElemDef *elemDef = FX_GetEffectElemDef(effect, elem->defIndex);
    orientation_t orient;
    FX_GetOrientation(elemDef, &effect->frameAtSpawn, &effect->frameNow,
        FX_ElemRandomSeed(effect, elem->msecBegin, elem->sequence), &orient);
    FX_OrientationPosToWorldPos(&orient, elem->origin, posWorld);
}

// Goes through all lists. Returns the number of elems and trail elems in them.
static int32_t CheckLists(int32_t *outEffectCount)
{
    FxSystem *system = FX_GetSystem();
    int32_t elemCount = 0;
    int32_t effectCount = 0;
    for (long i = system->firstActiveEffect; i != system->firstNewEffect; ++i)
    {
        const FxEffect *effect = FX_EffectFromHandle(system, system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)]);
        if (!FX_IsEffectReferenced(effect))
            continue;
        ++effectCount;
        for (uint32_t elemClass = 0; elemClass < FX_ELEM_CLASS_COUNT; ++elemClass)
        {
            uint16_t prev = FX_HANDLE_NONE;
            for (uint16_t handle = effect->firstElemHandle[elemClass]; handle != FX_HANDLE_NONE;)
            {
                if (handle >= FX_ELEM_LIMIT || ++elemCount > FX_ELEM_LIMIT)
                    Zone_Error("%s: the list of elems is broken", effect->def->name);
                const FxElem *elem = FX_ElemFromHandle(system, handle);
                const FxElemDef *elemDef = FX_GetEffectElemDef(effect, elem->defIndex);
                if (elem->prevElemHandleInEffect != prev)
                    Problem("elem list of %s is not linked back", effect->def->name);
                float posWorld[3] = {};
                if (!(elemDef->flags & FX_ELEM_USE_MODEL_PHYSICS) || elemDef->elemType != FX_ELEM_TYPE_MODEL)
                    GetElemWorldPos(effect, elem, posWorld);
                if (!IsFinite(posWorld, 3) || !IsFinite(elem->baseVel, 3))
                    Problem("%s elem %u (%s): position is not finite", effect->def->name, elem->defIndex,
                        GetElemTypeName(elemDef->elemType));
                prev = handle;
                handle = elem->nextElemHandleInEffect;
            }
        }
        for (uint16_t trail = effect->firstTrailHandle; trail != FX_HANDLE_NONE;)
        {
            const FxTrail *trailItem = FX_TrailFromHandle(system, trail);
            int32_t trailElemCount = 0;
            for (uint16_t handle = trailItem->firstElemHandle; handle != FX_HANDLE_NONE;)
            {
                if (handle >= FX_TRAIL_ELEM_LIMIT || ++trailElemCount > FX_TRAIL_ELEM_LIMIT)
                    Zone_Error("%s: the list of trail elems is broken", effect->def->name);
                const FxTrailElem *trailElem = FX_TrailElemFromHandle(system, handle);
                if (!IsFinite(trailElem->origin, 3) || !std::isfinite(trailElem->spawnDist))
                    Problem("%s elem %d (trail): position is not finite", effect->def->name, trailItem->defIndex);
                handle = trailElem->nextTrailElemHandle;
            }
            elemCount += trailElemCount;
            trail = trailItem->nextTrailHandle;
        }
    }
    *outEffectCount = effectCount;
    return elemCount;
}

template <typename T>
static int32_t CountFree(const FxPool<T> *pool, int32_t firstFree, int32_t limit)
{
    int32_t count = 0;
    for (int32_t i = firstFree; i != -1; i = pool[i].nextFree)
    {
        if (i < 0 || i >= limit || ++count > limit)
            Zone_Error("a free list is broken");
    }
    return count;
}

static void CheckAllFree(const char *when)
{
    const FxSystem *system = FX_GetSystem();
    int32_t effectCount = 0;
    const int32_t elemCount = CheckLists(&effectCount);
    if (effectCount || elemCount)
        Problem("%s: %d effects and %d elems are left", when, effectCount, elemCount);
    if (CountFree(system->elems, system->firstFreeElem, FX_ELEM_LIMIT) != FX_ELEM_LIMIT || system->activeElemCount)
        Problem("%s: elems are lost", when);
    if (CountFree(system->trailElems, system->firstFreeTrailElem, FX_TRAIL_ELEM_LIMIT) != FX_TRAIL_ELEM_LIMIT)
        Problem("%s: trail elems are lost", when);
    if (CountFree(system->trails, system->firstFreeTrail, FX_TRAIL_LIMIT) != FX_TRAIL_LIMIT)
        Problem("%s: trails are lost", when);
    if (!g_physObjs.empty())
        Problem("%s: %zu physics objects are left", when, g_physObjs.size());
}

static void PrintElems(int32_t msec)
{
    FxSystem *system = FX_GetSystem();
    printf("%5d ms\n", msec);
    for (long i = system->firstActiveEffect; i != system->firstNewEffect; ++i)
    {
        const FxEffect *effect = FX_EffectFromHandle(system, system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)]);
        if (!FX_IsEffectReferenced(effect))
            continue;
        printf("  %s, seed %u, status 0x%lX\n", effect->def->name, effect->randomSeed, effect->status);
        for (uint16_t firstElemHandle : effect->firstElemHandle)
        {
            for (uint16_t handle = firstElemHandle; handle != FX_HANDLE_NONE;)
            {
                const FxElem *elem = FX_ElemFromHandle(system, handle);
                const FxElemDef *elemDef = FX_GetEffectElemDef(effect, elem->defIndex);
                const int32_t seed = FX_ElemRandomSeed(effect, elem->msecBegin, elem->sequence);
                const int32_t msecLife = FX_GetElemLifeSpan(elemDef, seed);
                const int32_t msecAge = system->msecNow - elem->msecBegin;
                FxElemPreVisualState preVisState;
                FxElemVisualState visState = {};
                FX_SetupVisualState(
                    elemDef, seed, std::clamp((float)msecAge / (float)msecLife, 0.0f, 1.0f), &preVisState);
                FX_EvaluateSize(&preVisState, &visState);
                FX_EvaluateVisualState(&preVisState, (float)msecLife, &visState);
                float posWorld[3];
                GetElemWorldPos(effect, elem, posWorld);
                printf("    elem %2u.%-3u %-10s age %5d of %5d at (%.1f %.1f %.1f) size %.1f x %.1f colour %u %u %u %u "
                       "rest %u\n",
                    elem->defIndex, elem->sequence, GetElemTypeName(elemDef->elemType), msecAge, msecLife, posWorld[0],
                    posWorld[1], posWorld[2], visState.size[0], visState.size[1], visState.color[2], visState.color[1],
                    visState.color[0], visState.color[3], elem->atRestFraction);
                handle = elem->nextElemHandleInEffect;
            }
        }
    }
}

static void PlayEffect(const FxEffectDef *def, bool print)
{
    static constexpr float origin[3] = { 0.0f, 0.0f, 0.0f };
    static constexpr float axis[3][3] = { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } };
    srand(1);
    FX_InitSystem();
    // Everything is to be looked at, wherever it is.
    fx_dvars.cull = false;
    FxSystem *system = FX_GetSystem();
    RunFrame(CHECK_START_MSEC);

    FxEffect *effect = FX_SpawnOrientedEffect(def, CHECK_START_MSEC, origin, axis);
    if (!effect)
    {
        Problem("was not spawned");
        return;
    }
    const bool moves = FX_NeedsBoltUpdate(def);
    for (int32_t msec = 0; msec <= CHECK_PLAY_MSEC; msec += CHECK_FRAME_MSEC)
    {
        if (moves)
        {
            const float place[3] = { (float)msec * 0.3f, 0.0f, 0.0f };
            FX_SetEffectOrigin(effect, place);
        }
        RunFrame(CHECK_START_MSEC + msec);
        int32_t effectCount = 0;
        const int32_t elemCount = CheckLists(&effectCount);
        g_stats.peakEffects = std::max(g_stats.peakEffects, effectCount);
        g_stats.peakElems = std::max(g_stats.peakElems, elemCount);
        if (print && msec / 100 != (msec - CHECK_FRAME_MSEC) / 100)
            PrintElems(msec);
    }

    const int32_t msecStabilize =
        std::max(FX_LimitStabilizeTimeForEffectDef(def, CHECK_FOREVER_MSEC), def->msecLoopingLife);
    if (msecStabilize < CHECK_PLAY_MSEC - 2 * CHECK_FRAME_MSEC)
    {
        if (!FX_IsEffectDone(effect))
            Problem("still plays after %d ms, but has nothing that lasts longer than %d ms", CHECK_PLAY_MSEC, msecStabilize);
        FX_ThroughWithEffect(effect);
        RunFrame(CHECK_START_MSEC + CHECK_PLAY_MSEC + CHECK_FRAME_MSEC);
        FX_RunGarbageCollection(system);
        CheckAllFree("at its end");
        return;
    }
    FX_KillEffect(system, effect);
    FX_DelRefToEffect(system, effect);
    // What it started without owning is on its own.
    FX_BeginIteratingOverEffects_Cooperative(system);
    for (long i = system->firstActiveEffect; i != system->firstNewEffect; ++i)
    {
        FxEffect *other = FX_EffectFromHandle(system, system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)]);
        if (FX_IsEffectReferenced(other))
            FX_KillEffect(system, other);
    }
    FX_EndIteratingOverEffects_Cooperative(system);
    FX_RunGarbageCollection(system);
    CheckAllFree("after it was killed");
}

// Plays many effects at once: the pools must run full without harm, and going back in time and saving must work.
static void CheckCrowd(const std::vector<const FxEffectDef *> &defs)
{
    g_effectName = "<all at once>";
    static constexpr float axis[3][3] = { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } };
    FX_InitSystem();
    fx_dvars.cull = false;
    FxSystem *system = FX_GetSystem();
    int32_t effectCount = 0;
    int32_t msec = CHECK_START_MSEC;
    for (int32_t round = 0; round < 60; ++round, msec += CHECK_FRAME_MSEC)
    {
        for (size_t i = 0; i < 40 && !defs.empty(); ++i)
        {
            const float origin[3] = { (float)i * 50.0f, (float)round * 20.0f, 0.0f };
            FX_PlayOrientedEffect(defs[((size_t)round * 40 + i) % defs.size()], msec, origin, axis);
        }
        RunFrame(msec);
        const int32_t elemCount = CheckLists(&effectCount);
        g_stats.peakEffects = std::max(g_stats.peakEffects, effectCount);
        g_stats.peakElems = std::max(g_stats.peakElems, elemCount);
        if (system->firstFreeEffect - system->firstActiveEffect > FX_EFFECT_LIMIT)
            Problem("more than %d effects", FX_EFFECT_LIMIT);
    }

    static std::vector<uint8_t> saved;
    static size_t readPos;
    saved.clear();
    readPos = 0;
    FxArchive archive = {};
    archive.write = [](void *, const void *data, size_t size) {
        saved.insert(saved.end(), (const uint8_t *)data, (const uint8_t *)data + size);
    };
    archive.read = [](void *, void *data, size_t size) {
        if (readPos + size > saved.size())
            Zone_Error("the archive of effects is read past its end");
        memcpy(data, saved.data() + readPos, size);
        readPos += size;
    };
    const int32_t savedElemCount = CheckLists(&effectCount);
    const int32_t savedEffectCount = effectCount;
    FX_Save(archive);
    if (!FX_Restore(archive) || readPos != saved.size())
        Problem("the archive was not read as it was written");
    if (CheckLists(&effectCount) != savedElemCount || effectCount != savedEffectCount)
        Problem("the archive lost effects");
    // The restored models have lost their physics, as in the DLL.
    for (CheckPhysObj *physObj : g_physObjs)
        delete physObj;
    g_physObjs.clear();
    RunFrame(msec);

    FX_RewindTo_Setup(msec);
    CheckLists(&effectCount);
    FX_RewindTo_Finish();
    RunFrame(msec + CHECK_FRAME_MSEC);
    CheckLists(&effectCount);
    for (long i = system->firstActiveEffect; i != system->firstNewEffect; ++i)
    {
        FxEffect *effect = FX_EffectFromHandle(system, system->allEffectHandles[i & (FX_EFFECT_LIMIT - 1)]);
        if (FX_IsEffectReferenced(effect))
            FX_KillEffect(system, effect);
    }
    FX_RunGarbageCollection(system);
    CheckAllFree("after all were killed");
}

static void CheckMarkLimits(Material *material)
{
    g_effectName = "<marks>";
    FX_InitSystem();
    static constexpr float quat[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    static constexpr uint8_t white[4] = { 255, 255, 255, 255 };
    for (int32_t i = 0; i < 3 * FX_MARKS_LIMIT; ++i)
    {
        if (i % 16 == 0)
            RunFrame(CHECK_START_MSEC + i);
        const float origin[3] = { 0.0f, (float)(i % 40) * 4.0f, (float)(i / 40) * 4.0f };
        FX_ImpactMark(material, material, origin, quat, (float)i, 3.0f, white);
    }
    int32_t used = 0;
    for (const FxMark &mark : fx_marksSystem.marks)
        used += mark.frameCountDrawn != FX_MARK_FREE;
    int32_t free = 0;
    for (uint16_t handle = fx_marksSystem.firstFreeMarkHandle; handle != FX_HANDLE_NONE; ++free)
    {
        if (free > FX_MARKS_LIMIT)
            Zone_Error("the free list of marks is broken");
        handle = fx_marksSystem.marks[handle].nextMark;
    }
    if (used + free != FX_MARKS_LIMIT)
        Problem("%d marks and %d free ones", used, free);
    int32_t listed = 0;
    for (uint16_t handle = fx_marksSystem.firstActiveWorldMarkHandle; handle != FX_HANDLE_NONE; ++listed)
    {
        if (listed > FX_MARKS_LIMIT)
            Zone_Error("the list of world marks is broken");
        handle = fx_marksSystem.marks[handle].nextMark;
    }
    printf("marks: %d of %d used, %d on the world\n", used, FX_MARKS_LIMIT, listed);
}

static void CheckImpactTables()
{
    std::vector<void *> tables(DB_GetXAssetHandler(ASSET_TYPE_IMPACT_FX).poolSize);
    const int32_t count = DB_GetAllXAssetOfType(ASSET_TYPE_IMPACT_FX, tables.data(), (int32_t)tables.size());
    if (!count)
        printf("no impact table\n");
    for (int32_t i = 0; i < count; ++i)
    {
        const FxImpactTable *table = (const FxImpactTable *)tables[(size_t)i];
        g_effectName = table->name;
        int32_t effectCount = 0;
        for (int32_t type = 0; type < FX_IMPACT_TYPE_COUNT; ++type)
        {
            const FxImpactEntry &entry = table->table[type];
            const auto check = [&](const char *what, int32_t index, const FxEffectDef *def) {
                if (!def)
                    return;
                ++effectCount;
                if (DB_IsXAssetDefault(ASSET_TYPE_FX, def->name))
                    Problem("type %d %s %d: the effect %s is missing", type, what, index, def->name);
            };
            for (int32_t surface = 0; surface < FX_IMPACT_NONFLESH_COUNT; ++surface)
                check("surface", surface, entry.nonflesh[surface]);
            for (int32_t flesh = 0; flesh < FX_IMPACT_FLESH_COUNT; ++flesh)
                check("flesh", flesh, entry.flesh[flesh]);
        }
        const FxEffectDef *bullet = FX_GetImpactEffect(table, 1, 1, 0);
        const FxEffectDef *flesh = FX_GetImpactEffect(table, 1, FX_IMPACT_SURF_TYPE_FLESH, FX_IMPACT_FLAG_FATAL);
        printf("impact table %s: %d effects; a small bullet plays %s on surface 1 and %s on flesh\n", table->name,
            effectCount, bullet ? bullet->name : "nothing", flesh ? flesh->name : "nothing");
    }
}

// The zones of the game's start and, when there is one, of a map (as suqos_zonecheck -session).
static void LoadZones(const char *map)
{
    DBHooks hooks;
    hooks.print = [](int, const char *text) { printf("  %s", text); };
    hooks.basePath = [] { return g_gameFolder; };
    DB_SetHooks(hooks);
    const XZoneInfo code[] = { { "code_post_gfx_mp", 1, 0 } };
    DB_LoadXAssets(code, 1, true);
    DB_SyncXAssets();
    const XZoneInfo configuration[] = { { "configuration_mp", 1, 0 } };
    DB_LoadXAssets(configuration, 1, false);
    DB_SyncXAssets();
    const XZoneInfo common[] = { { "common_mp", 2, 0 }, { "ui_mp", 4, 0 } };
    DB_LoadXAssets(common, 2, true);
    DB_SyncXAssets();
    if (map)
    {
        const std::string load = std::string(map) + "_load";
        const XZoneInfo level[] = { { load.c_str(), 8, 4 | 8 }, { map, 8, 0 } };
        DB_LoadXAssets(level, 2, false);
        DB_SyncXAssets();
    }
}

static int RunCheck(const char *map, const char *effectName, bool verbose)
{
    LoadZones(map);
    SetCheckHooks();
    SetCheckRenderer();
    const int32_t defCount = FX_ResolveAllEffectDefs();
    printf("%d effects\n", defCount);
    if (effectName)
    {
        const FxEffectDef *def = FX_Register(effectName);
        if (!def || DB_IsXAssetDefault(ASSET_TYPE_FX, effectName))
        {
            printf("there is no effect %s\n", effectName);
            return 2;
        }
        g_effectName = def->name;
        CheckDef(def);
        PlayEffect(def, true);
        return g_problemCount ? 1 : 0;
    }

    // Resolving can add the defaults of missing effects, so they are asked for again.
    std::vector<void *> assets(DB_GetXAssetHandler(ASSET_TYPE_FX).poolSize);
    assets.resize((size_t)DB_GetAllXAssetOfType(ASSET_TYPE_FX, assets.data(), (int32_t)assets.size()));
    std::vector<const FxEffectDef *> defs;
    Material *markMaterial = nullptr;
    for (const void *asset : assets)
    {
        const FxEffectDef *def = (const FxEffectDef *)asset;
        g_effectName = def->name;
        const int32_t problemsBefore = g_problemCount;
        CheckDef(def);
        if (g_problemCount == problemsBefore)
            defs.push_back(def);
        for (int32_t i = 0; i < GetElemDefCount(def) && !markMaterial; ++i)
        {
            if (def->elemDefs[i].elemType == FX_ELEM_TYPE_DECAL && def->elemDefs[i].visualCount)
                markMaterial = def->elemDefs[i].visuals.markArray[0].materials[1];
        }
    }
    printf("%zu of %zu definitions are good\n", defs.size(), assets.size());

    // Effects with a doubtful definition are played too: the game does.
    int32_t endingCount = 0;
    for (const void *asset : assets)
    {
        const FxEffectDef *def = (const FxEffectDef *)asset;
        g_effectName = def->name;
        const CheckStats before = g_stats;
        PlayEffect(def, false);
        endingCount += FX_LimitStabilizeTimeForEffectDef(def, CHECK_PLAY_MSEC) < CHECK_PLAY_MSEC;
        if (verbose)
        {
            printf("%-60s %lld sprites, %lld clouds, %lld models, %lld lights, %lld sounds\n", def->name,
                (long long)(g_stats.sprites - before.sprites), (long long)(g_stats.clouds - before.clouds),
                (long long)(g_stats.models - before.models), (long long)(g_stats.lights - before.lights),
                (long long)(g_stats.sounds - before.sounds));
        }
    }
    printf("played one by one: %d end within %d ms, at most %d effects and %d elems at once\n", endingCount,
        CHECK_PLAY_MSEC, g_stats.peakEffects, g_stats.peakElems);
    CheckCrowd(defs);
    printf("played all at once: at most %d effects and %d elems\n", g_stats.peakEffects, g_stats.peakElems);
    CheckMarkLimits(markMaterial);
    CheckImpactTables();
    printf("drawn: %lld sprites in %lld surfaces, %lld clouds, %lld models, %lld lights, %lld mark surfaces; %lld sounds\n",
        (long long)g_stats.sprites, (long long)g_stats.drawSurfs, (long long)g_stats.clouds, (long long)g_stats.models,
        (long long)g_stats.lights, (long long)g_stats.markSurfs, (long long)g_stats.sounds);
    printf("%s: %d problems\n", g_problemCount ? "FAIL" : "OK", g_problemCount);
    return g_problemCount ? 1 : 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    using namespace qos;
    const char *map = nullptr;
    const char *effectName = nullptr;
    bool verbose = false;
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "-v"))
            verbose = true;
        else if (!strcmp(argv[i], "-effect") && i + 1 < argc)
            effectName = argv[++i];
        else if (!g_gameFolder)
            g_gameFolder = argv[i];
        else
            map = argv[i];
    }
    if (!g_gameFolder)
    {
        printf("suqos_fxcheck <game folder> [map] [-v] [-effect <name>]\n");
        return 2;
    }
    int result = 1;
    try
    {
        result = RunCheck(map, effectName, verbose);
    }
    catch (const std::exception &error)
    {
        printf("FAIL %s: %s\n", g_effectName, error.what());
    }
    DB_ShutdownXAssets();
    return result;
}
