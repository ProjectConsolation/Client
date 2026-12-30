// suqos_pmovecheck: moves a player through the multiplayer maps without a window or a server.
//   suqos_pmovecheck <game folder> [-trace <what>] [-record <file> <every>] [-only <what>] [map]...
// -trace prints every frame of the runs whose name contains <what>: idle, run, jump, fall, random, a weapon's name...
// -record writes one of <every> moves, picked at random, with all that goes in and comes out: work/agent_motion/
// pmcompare.py lets the DLL's own Pmove do the same moves and compares.
// Built from bgame, the collision (qcommon/cm_*.cpp without cm_check.cpp), zone_host.cpp and the zone loader.
// What is expected comes from the constants of the DLL, calculated here again. Climbing is not tested: no
// multiplayer map has anything to climb.

#include "bg_bullet.h"
#include "bg_cover_local.h"
#include "bg_local.h"
#include "bg_playertypes.h"

#include "database/zone/load_model.h"
#include "database/zone/load_world.h"
#include "database/zone/zone_registry.h"
#include "qcommon/check_record.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

using namespace bg_math;

static const char *const s_allMaps[] = {
    "mp_MiamiConcourse", "mp_barge", "mp_constructionsite", "mp_docks", "mp_ecohotel", "mp_embassy",
    "mp_facility", "mp_italia", "mp_rooftop", "mp_sauna", "mp_sciencecenter", "mp_siena",
};

constexpr int32_t START_TIME = 100000;
constexpr float GRAVITY = 800.0f; // g_gravity

static const char *s_gameFolder;
static const char *s_traceName;
static const char *s_recordName;
static int32_t s_recordEvery;
static const char *s_recordOnly; // moves of runs whose name starts like this
static std::unique_ptr<bgs_t> s_bgs;
static entityState_t s_entityState;

// ---- results ----

struct Check
{
    const char *name;
    int32_t tests = 0;
    int32_t failures = 0;

    bool Fail()
    {
        ++failures;
        if (failures == 9)
            printf("    %s: more failures are not printed\n", name);
        return failures <= 8;
    }

    bool Report() const
    {
        printf("  %s %-26s %7d tests, %d failures\n", failures ? "FAIL" : tests ? "OK  " : "NONE", name, tests,
            failures);
        return !failures && tests;
    }
};

static uint32_t s_random;

static float Random(float low, float high)
{
    s_random ^= s_random << 13;
    s_random ^= s_random >> 17;
    s_random ^= s_random << 5;
    return low + (high - low) * (float)((double)s_random / 4294967296.0);
}

static float Distance(const float *a, const float *b)
{
    return std::sqrt(Vec3DistanceSq(a, b));
}

static bool Chance(float probability)
{
    return Random(0.0f, 1.0f) < probability;
}

// ---- the animation tree, only names and lengths ----

// Index 0 is the root. BG_LoadPlayerAnims asks for every name once before it looks at any.
static std::vector<std::string> s_animNames;
static std::set<std::string> s_animNodes; // no animation of that name
static uint8_t s_animTree;                // only its address is used

static void FindAnim(const char *, const char *name, uint32_t *animIndex, int32_t)
{
    const auto found = std::find(s_animNames.begin(), s_animNames.end(), name);
    *animIndex = (uint32_t)(found - s_animNames.begin());
    if (found == s_animNames.end())
        s_animNames.push_back(name);
}

static XAnim_s *LoadAnimTree(const char *, int32_t, uint32_t *animCount)
{
    *animCount = (uint32_t)s_animNames.size();
    return (XAnim_s *)&s_animTree;
}

static void GetAnimInfo(const XAnim_s *, uint32_t animIndex, BGAnimInfo *info)
{
    const std::string &name = s_animNames[animIndex];
    const XAnimParts *const parts = (const XAnimParts *)DB_FindXAssetHeader(ASSET_TYPE_XANIMPARTS, name.c_str(), false);
    info->isNode = !parts;
    if (!parts)
    {
        s_animNodes.insert(name);
        return;
    }
    info->isLooped = parts->bLoop;
    info->length = parts->framerate == 0.0f ? 0.0f : (float)parts->numframes / parts->framerate;
    info->name = parts->name;
}

static const char *AnimName(int32_t anim)
{
    return bgs->animScriptData.animations[anim & ~ANIM_TOGGLE_BIT].name;
}

// ---- the record for the comparison with the DLL ----

struct Recorder : RecordFile
{
    int32_t every = 0;
    int32_t weapons = 0; // written so far
    bool isActive = false; // this move is being written
    uint32_t random = 0x2545F491; // of its own: a record must not change the runs
    std::vector<uint8_t> traces;

    // What the DLL reads in its own places: weapons, player types, the animation script.
    void WriteTables()
    {
        for (; weapons < BG_GetNumWeapons(); ++weapons)
        {
            const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)weapons);
            Write("WEAP", weapDef, sizeof(*weapDef));
            WriteString(weapDef->szInternalName);
            WriteString(weapDef->szPlayerAnimWeaponName);
            for (const char *const name : weapDef->szXAnims)
                WriteString(name);
            WriteString(weapDef->szBulletTagFormat);
        }
    }

    // How the animations of the script move the player, for climbing.
    void WriteAnim(const XAnimParts *parts) const
    {
        WriteString(parts->name);
        const float header[4] = { (float)parts->numframes, parts->bLoop ? 1.0f : 0.0f, parts->framerate,
            parts->frequency };
        Write("XHDR", header, sizeof(header));
        const size_t indexSize = parts->numframes < 256 ? 1 : 2;
        const XAnimPartTrans *const trans = parts->deltaPart ? parts->deltaPart->trans : nullptr;
        const XAnimDeltaPartQuat *const quat = parts->deltaPart ? parts->deltaPart->quat : nullptr;
        if (trans)
        {
            const size_t count = (size_t)trans->size + 1;
            Write("XTRN", trans, 4);
            Write("XTRF", &trans->u, trans->size ? sizeof(float[6]) : sizeof(float[3]));
            if (trans->size)
            {
                Write("XTFR", trans->u.frames.frames._1, count * (trans->smallTrans ? 3 : 6));
                Write("XTIX", &trans->u.frames.indices, count * indexSize);
            }
        }
        if (quat)
        {
            const size_t count = (size_t)quat->size + 1;
            Write("XQUA", quat, 4);
            Write("XQFR", quat->size ? (const void *)quat->u.frames.frames : quat->u.frame0, count * 4);
            if (quat->size)
                Write("XQIX", &quat->u.frames.indices, count * indexSize);
        }
        Write("XEND", nullptr, 0);
    }

    // The collision of the map, so that the DLL can trace in it.
    void WriteMap(const char *map) const
    {
        Write("CMAP", map, std::strlen(map) + 1);
        WriteArray(cm, 1);
        WriteArray(cm->planes, (size_t)cm->planeCount);
        WriteArray(cm->materials, cm->numMaterials);
        WriteArray(cm->brushsides, cm->numBrushSides);
        WriteArray(cm->brushEdges, cm->numBrushEdges);
        WriteArray(cm->nodes, cm->numNodes);
        WriteArray(cm->leafs, cm->numLeafs);
        WriteArray(cm->leafbrushNodes, cm->leafbrushNodesCount);
        WriteArray(cm->leafbrushes, cm->numLeafBrushes);
        WriteArray(cm->leafsurfaces, cm->numLeafSurfaces);
        WriteArray(cm->verts, cm->vertCount);
        WriteArray(cm->brushVerts, cm->numBrushVerts);
        WriteArray(cm->uinds, cm->nuinds);
        WriteArray(cm->triIndices, (size_t)cm->triCount * 3);
        WriteArray(cm->triEdgeIsWalkable, ((size_t)cm->triCount * 3 + 31) / 32 * 4);
        WriteArray(cm->borders, (size_t)cm->borderCount);
        WriteArray(cm->partitions, (size_t)cm->partitionCount);
        WriteArray(cm->aabbTrees, (size_t)cm->aabbTreeCount);
        WriteArray(cm->cmodels, cm->numSubModels);
        WriteArray(cm->brushes, cm->numBrushes);
        WriteArray(cm->box_brush, 1);
        Write("CEND", nullptr, 0);
    }

    void Open(const char *name)
    {
        OpenFile(name);
        const uint64_t place = (uint64_t)bgs;
        Write("BASE", &place, sizeof(place));
        Write("ANIM", &bgs->animScriptData, sizeof(bgs->animScriptData));
        for (int32_t i = 0; i < PLAYER_TYPE_COUNT; ++i)
            Write("TYPE", BG_GetPlayerTypeDef(i), sizeof(PlayerTypeDef));
        for (const std::string &animName : s_animNames)
        {
            const void *const parts = DB_FindXAssetHeader(ASSET_TYPE_XANIMPARTS, animName.c_str(), false);
            if (parts)
                WriteAnim((const XAnimParts *)parts);
        }
        WriteTables();
    }

    bool WantsNext(const std::string &run)
    {
        if (s_recordOnly && run.compare(0, std::strlen(s_recordOnly), s_recordOnly) != 0)
            return false;
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return file && random % (uint32_t)every == 0;
    }

    void Begin(const std::string &run, const pmove_t &pm)
    {
        WriteTables();
        // The words of the script's condition "weapon": they are found while weapons are loaded
        for (int32_t i = 0; const char *const name = BG_GetWeaponString(i); ++i)
            Write("WSTR", name, std::strlen(name) + 1);
        const int32_t seed = pm.cmd.serverTime;
        srand((uint32_t)seed);
        Write("MOVE", run.c_str(), run.size() + 1);
        Write("SEED", &seed, sizeof(seed));
        Write("PS_0", pm.ps, sizeof(playerState_t));
        Write("CI_0", &bgs->clientinfo[0], sizeof(clientInfo_t));
        Write("PM_0", &pm, sizeof(pm));
        const int32_t times[4] = { bgs->time, bgs->latestSnapshotTime, bgs->frametime, bg_fallMotionBlur.active };
        Write("TIME", times, sizeof(times));
        traces.clear();
        isActive = true;
    }

    void End(const pmove_t &pm)
    {
        isActive = false;
        Write("TRAC", traces.data(), traces.size());
        Write("PS_1", pm.ps, sizeof(playerState_t));
        Write("CI_1", &bgs->clientinfo[0], sizeof(clientInfo_t));
        Write("PM_1", &pm, sizeof(pm));
    }

    void AddTrace(const trace_t &trace, const float *start, const float *mins, const float *maxs, const float *end,
        int32_t passEntityNum, uint32_t contentMask)
    {
        const auto add = [this](const void *data, size_t size) {
            const uint8_t *const bytes = (const uint8_t *)data;
            traces.insert(traces.end(), bytes, bytes + size);
        };
        for (const float *const vector : { start, mins, maxs, end })
            add(vector, sizeof(float[3]));
        add(&passEntityNum, sizeof(passEntityNum));
        add(&contentMask, sizeof(contentMask));
        add(&trace, sizeof(trace));
    }
};
static Recorder s_recorder;

// ---- a player ----

static void TraceWorld(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
    int32_t passEntityNum, uint32_t contentMask)
{
    CM_BoxTrace(results, start, end, mins, maxs, 0, contentMask);
    results->hitType = results->fraction < 1.0f || results->startsolid ? TRACE_HITTYPE_ENTITY : TRACE_HITTYPE_NONE;
    results->hitId = ENTITYNUM_WORLD;
    if (s_recorder.isActive)
        s_recorder.AddTrace(*results, start, mins, maxs, end, passEntityNum, contentMask);
}

// ---- the other shared functions, for the record ----

// Calls them with the state after a recorded move and what else they need at random, and writes both sides of the call.
struct Probes
{
    uint32_t random = 0x9E3779B9;
    int32_t count = 0;

    float Next(float low, float high)
    {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return low + (high - low) * (float)((double)random / 4294967296.0);
    }

    void Fill(float *values, int32_t valueCount, float low, float high)
    {
        for (int32_t i = 0; i < valueCount; ++i)
            values[i] = Next(low, high);
    }

    void EntityState(const playerState_t &state)
    {
        static playerState_t ps;
        static entityState_t es;
        ps = state;
        std::memset((void *)&es, 0, sizeof(es));
        const int32_t snap = count & 1;
        BG_PlayerStateToEntityState(&ps, &es, snap != 0, PMOVE_HANDLER_SERVER);
        s_recorder.Write("PES0", &snap, sizeof(snap));
        s_recorder.Write("PES1", &es, sizeof(es));
        s_recorder.Write("PES2", &ps, sizeof(ps));
    }

    void Weapon(const playerState_t &state)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)state.weapon);
        float spread[2];
        BG_GetSpreadForWeapon(&state, weapDef, &spread[0], &spread[1]);
        s_recorder.Write("PSPR", spread, sizeof(spread));

        float recoil[9];
        Fill(recoil, 3, -50.0f, 50.0f);
        Vec3Copy(recoil, &recoil[3]);
        srand((uint32_t)count);
        BG_WeaponFireRecoil(&state, &recoil[3], &recoil[6]);
        s_recorder.Write("PREC", recoil, sizeof(recoil));

        float sway[22];
        Fill(sway, 3, -180.0f, 180.0f);
        Fill(&sway[3], 6, -5.0f, 5.0f);
        sway[9] = Next(0.0f, 2.0f);
        sway[10] = (float)(int32_t)Next(0.0f, 100.0f);
        std::memcpy(&sway[11], sway, sizeof(float[9]));
        BG_CalculateWeaponMovement_Sway(&state, (int32_t)sway[10], &sway[11], &sway[14], &sway[17], sway[9]);
        s_recorder.Write("PSWY", sway, sizeof(sway));
    }

    void Ammo(const playerState_t &state)
    {
        const int32_t weapon = 1 + count % (BG_GetNumWeapons() - 1);
        const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)weapon);
        entityState_t item = {};
        item.index = weapon;
        item.clientNum = 1; // dropped by somebody else
        const int32_t values[] = { weapon, BG_GetMaxAmmoForWeaponDef(&state, weapDef), BG_GetTotalAmmoReserve(&state, weapon),
            BG_GetMaxPickupableAmmo(&state, weapon), BG_WeaponAmmo(&state, weapon), BG_PlayerWeaponsFull(&state, weapon),
            BG_PlayerHasCompatibleWeapon(&state, weapon), BG_GetFirstAvailableOffhand(&state),
            BG_CanItemBeGrabbed(&item, &state, true), BG_CanItemBeGrabbed(&item, &state, false),
            BG_PlayerWeaponCountTypes(&state, weapDef->inventoryType) };
        s_recorder.Write("PAMM", values, sizeof(values));
    }

    void Trajectory(const playerState_t &state)
    {
        struct
        {
            trajectory_t tr;
            int32_t time;
            float place[3];
            float delta[3];
            entityState_t item;
            int32_t isTouched;
        } t = {};
        t.tr.trType = (trType_t)(count % 8);
        t.tr.trTime = START_TIME + (int32_t)Next(0.0f, 2000.0f);
        t.tr.trDuration = 1 + (int32_t)Next(0.0f, 2000.0f);
        Fill(t.tr.trBase, 3, -500.0f, 500.0f);
        Fill(t.tr.trDelta, 3, -500.0f, 500.0f);
        t.time = START_TIME + (int32_t)Next(0.0f, 4000.0f);
        BG_EvaluateTrajectory(&t.tr, t.time, t.place);
        BG_EvaluateTrajectoryDelta(&t.tr, t.time, t.delta);
        Fill(t.item.lerp.pos.trBase, 3, -60.0f, 60.0f);
        Vec3Add(t.item.lerp.pos.trBase, state.origin, t.item.lerp.pos.trBase);
        t.isTouched = BG_PlayerTouchesItem(&state, &t.item, t.time);
        s_recorder.Write("PTRJ", &t, sizeof(t));
    }

    void Bullet(const playerState_t &state)
    {
        struct
        {
            float start[3];
            int32_t seed;
            float spread;
            float range;
            float axis[3][3];
            float end[3];
            float dir[3];
        } b = {};
        Fill(b.start, 3, -5000.0f, 5000.0f);
        b.seed = bgs->time + count;
        b.spread = Next(0.0f, 12.0f);
        b.range = Next(100.0f, 8192.0f);
        AngleVectors(state.viewangles, b.axis[0], b.axis[1], b.axis[2]);
        BulletFireParams bp = {};
        Vec3Copy(b.start, bp.start);
        BG_SetBulletEndpos(&bp, b.seed, b.spread, b.axis[0], b.axis[1], b.axis[2], b.range);
        Vec3Copy(bp.end, b.end);
        Vec3Copy(bp.dir, b.dir);
        s_recorder.Write("PBUL", &b, sizeof(b));
    }

    void Bob(const playerState_t &state)
    {
        static clientInfo_t ci;
        ci = bgs->clientinfo[0];
        ci.iDObjWeapon = state.weapon;
        ci.cover.bobCycle = state.bobCycle;
        ci.cover.speedXY = Next(0.0f, 300.0f);
        Fill(&ci.bobSway.adsFrac, 1, 0.0f, 1.0f);
        Fill(&ci.bobSway.traverseFrac, 1, 0.0f, 1.0f);
        Fill(&ci.bobSway.sprintFrac, 1, 0.0f, 1.0f);
        Fill(&ci.bobSway.duckFrac, 1, 0.0f, 1.0f);
        ci.bobSway.lastTime = bgs->time - (int32_t)Next(0.0f, 200.0f);
        entityState_t es = {};
        es.lerp.eFlags = state.eFlags;
        s_recorder.Write("PBB0", &ci, sizeof(ci));
        const int32_t sprinting = (state.pm_flags & PMF_SPRINTING) != 0;
        BG_BobSway_Update(&ci, &es, bgs->time, sprinting != 0);
        s_recorder.Write("PBB1", &ci, sizeof(ci));
        float values[26];
        BG_BobSway_GetBob(&ci, false, values);
        Fill(&values[3], 3, -180.0f, 180.0f); // the view now, before, the angles, the offset
        for (int32_t i = 0; i < 3; ++i)
            values[6 + i] = values[3 + i] + Next(-10.0f, 10.0f);
        Fill(&values[9], 6, -5.0f, 5.0f);
        values[15] = (float)(1 + (int32_t)Next(0.0f, 100.0f));
        values[16] = count % 3 ? Next(0.0f, 1.0f) : 0.0f;
        std::memcpy(&values[17], &values[6], sizeof(float[9]));
        BG_BobSway_Update_Sway(&ci, &values[3], (int32_t)values[15], values[16], &values[17], &values[20], &values[23]);
        s_recorder.Write("PBB2", values, sizeof(values));
    }

    void Run(const playerState_t &state)
    {
        ++count;
        EntityState(state);
        Weapon(state);
        Ammo(state);
        Trajectory(state);
        Bullet(state);
        Bob(state);
        s_recorder.Write("PEND", &count, sizeof(count));
    }
};
static Probes s_probes;

struct Player
{
    playerState_t ps = {};
    usercmd_t oldcmd = {};
    pmove_t pm = {}; // of the last move
    float startXYSpeed = 0.0f; // pmove_t::xyspeed of the next move
    float startMins[3]{};      // and its mins and maxs
    float startMaxs[3]{};
    std::string run;
    bool isTraced = false;

    Player(const std::string &runName, const float *origin, float yaw)
    {
        run = runName;
        isTraced = s_traceName && runName.find(s_traceName) != std::string::npos;
        if (isTraced)
            printf("---- %s, from (%.3f %.3f %.3f), yaw %.1f\n", run.c_str(), origin[0], origin[1], origin[2], yaw);
        std::memset((void *)&ps, 0, sizeof(ps));
        std::memset((void *)&pm, 0, sizeof(pm));
        ps.commandTime = START_TIME;
        ps.pm_type = PM_NORMAL;
        Vec3Copy(origin, ps.origin);
        ps.gravity = (int32_t)GRAVITY;
        ps.speed = BG_GetPlayerSpeed(&ps);
        ps.groundEntityNum = ENTITYNUM_NONE;
        ps.viewlocked_entNum = ENTITYNUM_NONE;
        ps.movementLinkEntityNumber = ENTITYNUM_NONE;
        ps.viewHeightTarget = 60;
        ps.viewHeightCurrent = 60.0f;
        ps.moveSpeedScaleMultiplier = 1.0f;
        ps.stats[STAT_HEALTH] = ps.stats[STAT_MAX_HEALTH] = 100;
        ps.delta_angles[YAW] = yaw;
        ps.viewangles[YAW] = yaw;
        oldcmd.serverTime = START_TIME;

        clientInfo_t *const ci = &bgs->clientinfo[0];
        *ci = {};
        ci->infoValid = 1;
        ci->nextValid = 1;
        bgs->time = START_TIME;
        srand(1); // the script picks one of several animations with rand
    }

    int32_t Time() const
    {
        return ps.commandTime;
    }

    void Move(usercmd_t cmd, int32_t msec)
    {
        cmd.serverTime = ps.commandTime + msec;
        const int32_t firstEvent = ps.eventSequence;
        std::memset((void *)&pm, 0, sizeof(pm));
        pm.ps = &ps;
        pm.cmd = cmd;
        pm.oldcmd = oldcmd;
        pm.tracemask = MASK_PLAYERSOLID;
        pm.xyspeed = startXYSpeed;
        Vec3Copy(startMins, pm.mins);
        Vec3Copy(startMaxs, pm.maxs);
        pm.handler = PMOVE_HANDLER_SERVER;
        bgs->frametime = msec;
        bgs->time = bgs->latestSnapshotTime = cmd.serverTime;
        const bool isRecorded = s_recorder.WantsNext(run);
        if (isRecorded)
            s_recorder.Begin(run, pm);
        Pmove(&pm, false);
        if (isRecorded)
        {
            s_recorder.End(pm);
            if (BG_GetNumWeapons() > 1)
                s_probes.Run(ps);
        }
        oldcmd = cmd;
        if (isTraced)
            Print(cmd, firstEvent);
    }

    void Print(const usercmd_t &cmd, int32_t firstEvent) const
    {
        printf("%6d move %4d %4d buttons %6X at (%.3f %.3f %.3f) vel (%g %g %g) ground %d flags %X pm_time %d view %.2f "
               "legs %s torso %s weapon %d state %d time %d delay %d clip %d ads %.3f", Time() - START_TIME,
            cmd.forwardmove, cmd.rightmove, cmd.buttons, ps.origin[0], ps.origin[1], ps.origin[2], ps.velocity[0],
            ps.velocity[1], ps.velocity[2], ps.groundEntityNum, ps.pm_flags, ps.pm_time, ps.viewHeightCurrent,
            AnimName(ps.legsAnim), AnimName(ps.torsoAnim), ps.weapon, (int32_t)ps.weaponstate, ps.weaponTime,
            ps.weaponDelay, ps.ammoclip[BG_GetWeaponDef(ps.weapon)->iClipIndex], ps.fWeaponPosFrac);
        const int32_t count = std::min((uint8_t)(ps.eventSequence - firstEvent) + 0, (int32_t)MAX_EVENTS);
        for (int32_t i = count; i > 0; --i)
        {
            const int32_t slot = (ps.eventSequence - i) & (MAX_EVENTS - 1);
            printf(" event %d:%d", ps.events[slot], ps.eventParms[slot]);
        }
        printf("\n");
    }

    bool IsOnGround() const
    {
        return ps.groundEntityNum != ENTITYNUM_NONE;
    }

    bool IsInSolid() const
    {
        trace_t trace;
        TraceWorld(&trace, ps.origin, pm.mins, pm.maxs, ps.origin, 0, MASK_PLAYERSOLID);
        return trace.allsolid || trace.startsolid;
    }

    float SpeedXY() const
    {
        return Vec2Length(ps.velocity);
    }

    // Not only touching something: also a body that is a bit smaller.
    bool IsDeepInSolid() const
    {
        const float mins[3] = { pm.mins[0] + 0.125f, pm.mins[1] + 0.125f, pm.mins[2] + 0.125f };
        const float maxs[3] = { pm.maxs[0] - 0.125f, pm.maxs[1] - 0.125f, pm.maxs[2] - 0.125f };
        trace_t trace;
        TraceWorld(&trace, ps.origin, mins, maxs, ps.origin, 0, MASK_PLAYERSOLID);
        return trace.allsolid || trace.startsolid;
    }

    // The parameter of the last event of this kind, -1: none in the last few.
    int32_t FindEvent(int32_t first, int32_t last, int32_t firstEvent) const
    {
        const int32_t count = std::min((uint8_t)(ps.eventSequence - firstEvent) + 0, (int32_t)MAX_EVENTS);
        for (int32_t i = 1; i <= count; ++i)
        {
            const int32_t slot = (ps.eventSequence - i) & (MAX_EVENTS - 1);
            if (ps.events[slot] >= first && ps.events[slot] <= last)
                return ps.eventParms[slot];
        }
        return -1;
    }
};

static usercmd_t Command(int32_t forwardmove, int32_t rightmove, uint32_t buttons)
{
    usercmd_t cmd = {};
    cmd.forwardmove = (int8_t)forwardmove;
    cmd.rightmove = (int8_t)rightmove;
    cmd.buttons = buttons;
    return cmd;
}

// ---- spawn points ----

struct Spawn
{
    float origin[3];
    float yaw;
    bool isFlat; // level ground for 40 units around, and 160 units of air above
};

static std::vector<Spawn> s_spawns;

static std::string EntityValue(const std::string &entity, const char *key)
{
    const std::string quoted = std::string("\"") + key + "\" \"";
    const size_t start = entity.find(quoted);
    if (start == std::string::npos)
        return "";
    const size_t value = start + quoted.size();
    return entity.substr(value, entity.find('"', value) - value);
}

static bool IsFlatAround(const float *origin)
{
    float up[3] = { origin[0], origin[1], origin[2] + 160.0f };
    trace_t trace;
    TraceWorld(&trace, origin, playerMins, playerMaxs, up, 0, MASK_PLAYERSOLID);
    if (trace.fraction < 1.0f || trace.startsolid)
        return false;
    for (int32_t i = 0; i < 8; ++i)
    {
        const double angle = i * 0.785398163397448;
        const float start[3] = { origin[0] + (float)(40.0 * std::cos(angle)),
            origin[1] + (float)(40.0 * std::sin(angle)), origin[2] + 10.0f };
        const float end[3] = { start[0], start[1], origin[2] - 10.0f };
        TraceWorld(&trace, start, playerMins, playerMaxs, end, 0, MASK_PLAYERSOLID);
        const float height = start[2] + (end[2] - start[2]) * trace.fraction;
        if (trace.startsolid || trace.normal[2] < 0.9999f || std::fabs(height - origin[2]) > 0.1f)
            return false;
    }
    return true;
}

// As the script function placeSpawnPoint does, jb_mp_s 0x1019B680, with the map alone.
static void FindSpawns()
{
    s_spawns.clear();
    const std::string text = CM_EntityString();
    for (size_t open = text.find('{'); open != std::string::npos; open = text.find('{', open + 1))
    {
        const std::string entity = text.substr(open, text.find('}', open) - open);
        const std::string classname = EntityValue(entity, "classname");
        if (classname.compare(0, 3, "mp_") || classname.find("_spawn") == std::string::npos)
            continue;
        Spawn spawn = {};
        float angles[3] = {};
        if (sscanf_s(EntityValue(entity, "origin").c_str(), "%f %f %f", &spawn.origin[0], &spawn.origin[1],
                &spawn.origin[2]) != 3)
            continue;
        sscanf_s(EntityValue(entity, "angles").c_str(), "%f %f %f", &angles[0], &angles[1], &angles[2]);
        spawn.yaw = angles[1];
        float end[3] = { spawn.origin[0], spawn.origin[1], spawn.origin[2] + 128.0f };
        trace_t trace;
        TraceWorld(&trace, spawn.origin, playerMins, playerMaxs, end, 0, MASK_PLAYERSOLID);
        spawn.origin[2] += 128.0f * trace.fraction;
        end[2] = spawn.origin[2] - 262144.0f;
        TraceWorld(&trace, spawn.origin, playerMins, playerMaxs, end, 0, MASK_PLAYERSOLID);
        if (trace.fraction == 1.0f || trace.startsolid)
            continue;
        spawn.origin[2] -= 262144.0f * trace.fraction;
        spawn.isFlat = trace.normal[2] > 0.9999f && IsFlatAround(spawn.origin);
        s_spawns.push_back(spawn);
    }
}

// Half a second for the drop to the ground and the first animation.
static void Settle(Player *player)
{
    for (int32_t i = 0; i < 25; ++i)
        player->Move(Command(0, 0, 0), 20);
}

static std::string RunName(const char *what, size_t spawn)
{
    return std::string(what) + " " + std::to_string(spawn);
}

// ---- movement ----

static bool CheckIdle()
{
    Check check{ "standing still" };
    for (size_t i = 0; i < s_spawns.size(); ++i)
    {
        Player player(RunName("idle", i), s_spawns[i].origin, s_spawns[i].yaw);
        Settle(&player);
        float origin[3];
        Vec3Copy(player.ps.origin, origin);
        for (int32_t frame = 0; frame < 100; ++frame)
            player.Move(Command(0, 0, 0), 1 + frame % 50);
        ++check.tests;
        const char *problem = nullptr;
        if (!player.IsOnGround())
            problem = "not on the ground";
        else if (Distance(origin, player.ps.origin) > 0.001f)
            problem = "moved";
        else if (Vec3Length(player.ps.velocity) != 0.0f)
            problem = "has a velocity";
        else if (player.IsInSolid())
            problem = "in solid";
        else if (std::fabs(origin[2] - s_spawns[i].origin[2]) > 1.0f)
            problem = "moved off its place at the start";
        else if (player.ps.viewHeightCurrent != 60.0f)
            problem = "wrong view height";
        if (problem && check.Fail())
            printf("    spawn %d at (%g %g %g): %s, now (%.3f %.3f %.3f) vel (%g %g %g)\n", (int32_t)i,
                s_spawns[i].origin[0], s_spawns[i].origin[1], s_spawns[i].origin[2], problem, player.ps.origin[0],
                player.ps.origin[1], player.ps.origin[2], player.ps.velocity[0], player.ps.velocity[1],
                player.ps.velocity[2]);
    }
    return check.Report();
}

struct Gait
{
    const char *name;
    int32_t forwardmove;
    int32_t rightmove;
    uint32_t buttons;
    double scale; // of the player speed. PM_CmdScale_Walk; the constants 1.1, 0.5 and 0.15 are the DLL's
};

// Whether the player goes where the command wants, and not along a wall.
static bool IsUnhindered(const playerState_t &ps, const Gait &gait)
{
    float forward[3];
    float right[3];
    const float angles[3] = { 0.0f, ps.viewangles[YAW], 0.0f };
    AngleVectors(angles, forward, right, nullptr);
    float wanted[3] = {};
    for (int32_t i = 0; i < 2; ++i)
        wanted[i] = (forward[i] * (float)gait.forwardmove + right[i] * (float)gait.rightmove) / 127.0f;
    return Vec2Dot(wanted, ps.velocity) > 0.999f * Vec2Length(ps.velocity) - 1.0f;
}

// The speed that a player keeps on level ground. Along a wall he gets faster than that, as in Quake: only the part of
// the velocity in the wanted direction is limited. With the friction and acceleration of the DLL that gives at most
// 1.22 times the speed standing and 1.35 times crouching.
static bool CheckGaits()
{
    constexpr int32_t FRAME = 20;
    const playerState_t defaults = {}; // the default player type
    const double back = bgv.player_backSpeedScale.value;
    const double strafe = BG_GetPlayerStrafeSpeedScale(&defaults);
    const Gait gaits[] = {
        { "run forward", 127, 0, 0, 1.1 },
        { "run back", -127, 0, 0, 1.1 * back },
        { "run right", 0, 127, 0, 1.1 * strafe },
        { "run left", 0, -127, 0, 1.1 * strafe },
        { "crouch forward", 127, 0, BUTTON_CROUCH, 1.1 * 0.5 },
        { "prone forward", 127, 0, BUTTON_PRONE, 1.1 * 0.15 },
        { "sprint", 127, 0, BUTTON_SPRINT, 1.1 * bgv.player_sprintSpeedScale.value },
    };
    Check check{ "speeds" };
    for (const Gait &gait : gaits)
    {
        const double expected = gait.scale * BG_GetPlayerSpeed(&defaults);
        double fastest = 0.0; // of all runs
        std::vector<float> steady;
        bool isWrong = false;
        int32_t runs = 0;
        std::set<std::string> anims;
        for (size_t i = 0; i < s_spawns.size(); ++i)
        {
            if (!s_spawns[i].isFlat)
                continue;
            for (int32_t direction = 0; direction < 4; ++direction)
            {
                Player player(RunName(gait.name, i), s_spawns[i].origin, s_spawns[i].yaw + 90.0f * (float)direction);
                Settle(&player);
                // Into the stance first; it lasts as long as the button is held
                const uint32_t stance = gait.buttons & (BUTTON_CROUCH | BUTTON_PRONE);
                for (int32_t frame = 0; stance && frame < 75; ++frame)
                    player.Move(Command(0, 0, stance), FRAME);
                const float startZ = player.ps.origin[2];
                ++runs;
                bool isFree = true;
                for (int32_t frame = 0; frame < 75 && isFree; ++frame)
                {
                    player.Move(Command(gait.forwardmove, gait.rightmove, gait.buttons), FRAME);
                    isFree = player.IsOnGround() && std::fabs(player.ps.origin[2] - startZ) <= 0.01f;
                    if (!isFree || frame < 5)
                        continue;
                    fastest = std::max(fastest, (double)player.SpeedXY());
                    anims.insert(AnimName(player.ps.legsAnim));
                    isFree = IsUnhindered(player.ps, gait) &&
                        (frame < 15 || player.SpeedXY() > expected * 0.5); // else he stands before a wall
                }
                // Where there is no room to lie down he only crouches
                const uint32_t wantedFlag = stance == BUTTON_PRONE ? (uint32_t)PMF_PRONE
                    : stance == BUTTON_CROUCH ? (uint32_t)PMF_DUCKED : 0u;
                if (!isFree || (player.ps.pm_flags & (PMF_PRONE | PMF_DUCKED)) != wantedFlag)
                    continue;
                steady.push_back(player.SpeedXY());
                isWrong = isWrong || std::fabs(steady.back() - expected) > 1.5;
            }
        }
        if (!runs)
            continue;
        ++check.tests;
        std::sort(steady.begin(), steady.end());
        const double middle = steady.empty() ? 0.0 : steady[steady.size() / 2];
        // On a map without room for a free run the speed along its walls has to do.
        const bool isUnproved = steady.empty() && std::fabs(fastest - expected) > 1.5;
        if ((isUnproved || isWrong) && check.Fail())
            printf("    %s: expected %.2f, %d free runs of %d end with %.2f to %.2f\n", gait.name, expected,
                (int32_t)steady.size(), runs, steady.empty() ? 0.0f : steady.front(),
                steady.empty() ? 0.0f : steady.back());
        printf("       %-15s %7.2f of %7.2f, %3d free runs of %d, along walls up to %.2f, legs:", gait.name, middle,
            expected, (int32_t)steady.size(), runs, fastest);
        for (const std::string &anim : anims)
            printf(" %s", anim.c_str());
        printf("\n");
    }
    return check.Report();
}

struct JumpResult
{
    double height;
    int32_t time;
};

// A jump on the spot, calculated with nothing but the rules of the DLL: the jump speed (0x101DB390), the average speed
// of a frame, and at the end of PmoveSingle (0x101E54C0) the distance over the time where that is less than half of the
// velocity, then the rounding to whole numbers. These two make a jump depend on the length of the frames.
static JumpResult ExpectedJump(double jumpHeight, int32_t frameTime)
{
    const double seconds = frameTime * 0.001;
    double velocity = std::sqrt(2.0 * GRAVITY * jumpHeight);
    double height = 0.0;
    JumpResult result = {};
    for (;;)
    {
        const double end = velocity - GRAVITY * seconds;
        const double average = (velocity + end) * 0.5;
        height += average * seconds;
        result.time += frameTime;
        if (height <= 0.0)
            return result;
        result.height = std::max(result.height, height);
        const bool isSlow = average != 0.0 && end * end * 0.25 > average * average;
        velocity = std::nearbyint(isSlow ? average : end);
    }
}

static bool CheckJump()
{
    Check check{ "jumps" };
    const playerState_t defaults = {}; // the default player type
    const double wantedHeight = BG_GetPlayerJumpHeight(&defaults);
    std::map<int32_t, std::pair<double, int32_t>> shown;
    for (size_t i = 0; i < s_spawns.size(); ++i)
    {
        if (!s_spawns[i].isFlat)
            continue;
        for (const int32_t frameTime : { 5, 8, 10, 16, 20, 40 })
        {
            Player player(RunName("jump", i), s_spawns[i].origin, s_spawns[i].yaw);
            Settle(&player);
            const float startZ = player.ps.origin[2];
            const int32_t startTime = player.Time();
            double height = 0.0;
            int32_t airTime = -1;
            bool left = false;
            for (int32_t time = 0; time < 1500 && airTime < 0; time += frameTime)
            {
                player.Move(Command(0, 0, BUTTON_JUMP), frameTime);
                height = std::max(height, (double)player.ps.origin[2] - startZ);
                left = left || !player.IsOnGround();
                if (left && player.IsOnGround())
                    airTime = player.Time() - startTime;
            }
            shown[frameTime] = { height, airTime };
            ++check.tests;
            // The ground is found up to 0.25 above it, so the last frame can be one less
            const JumpResult expected = ExpectedJump(wantedHeight, frameTime);
            const bool isWrong = std::fabs(height - expected.height) > 0.02 || airTime > expected.time ||
                airTime < expected.time - frameTime;
            if (isWrong && check.Fail())
                printf("    spawn %d, %d ms frames: height %.3f, expected %.3f; %d ms in the air, expected %d\n",
                    (int32_t)i, frameTime, height, expected.height, airTime, expected.time);
        }
    }
    for (const auto &[frameTime, jump] : shown)
        printf("       %2d ms frames: %.3f high, %d ms\n", frameTime, jump.first, jump.second);
    return check.Report();
}

// Drops on level ground. PM_CrashLand: nothing up to the least height, then up to 100 at the greatest.
static bool CheckFall()
{
    constexpr int32_t FRAME = 10;
    Check check{ "falls" };
    for (size_t i = 0; i < s_spawns.size(); ++i)
    {
        if (!s_spawns[i].isFlat)
            continue;
        for (const float height : { 100.0f, 240.0f, 300.0f, 400.0f, 600.0f })
        {
            float origin[3];
            Vec3Copy(s_spawns[i].origin, origin);
            origin[2] += height;
            trace_t trace;
            TraceWorld(&trace, origin, playerMins, playerMaxs, s_spawns[i].origin, 0, MASK_PLAYERSOLID);
            if (trace.startsolid || std::fabs(1.0 - trace.fraction) * height > 0.5)
                continue;
            float below[3];
            Vec3Copy(s_spawns[i].origin, below);
            below[2] -= 1.0f;
            TraceWorld(&trace, s_spawns[i].origin, playerMins, playerMaxs, below, 0, MASK_PLAYERSOLID);
            if ((trace.surfaceFlags & SURF_NODAMAGE) != 0)
                continue;
            Player player(RunName("fall", i), origin, s_spawns[i].yaw);
            const double minHeight = BG_GetPlayerFallDamageMinHeight(&player.ps);
            const double maxHeight = BG_GetPlayerFallDamageMaxHeight(&player.ps);
            const double expected = std::clamp((height - minHeight) / (maxHeight - minHeight) * 100.0, 0.0, 100.0);
            int32_t damage = -1;
            bool landed = false;
            for (int32_t frame = 0; frame < 300 && !landed; ++frame)
            {
                const int32_t firstEvent = player.ps.eventSequence;
                player.Move(Command(0, 0, 0), FRAME);
                landed = player.IsOnGround();
                if (landed)
                    damage = player.FindEvent(EV_LANDING_PAIN_DEFAULT, EV_LANDING_PAIN_DEFAULT + SURF_TYPE_COUNT - 1,
                        firstEvent);
            }
            ++check.tests;
            const bool isWrong = !landed || (expected <= 0.0 ? damage >= 0 : std::fabs(damage - expected) > 3.0);
            if (isWrong && check.Fail())
                printf("    spawn %d, from %g: %s, damage %d, expected %.1f\n", (int32_t)i, height,
                    landed ? "landed" : "never landed", damage, expected);
        }
    }
    return check.Report();
}

// Someone who runs, turns, jumps and changes his stance at random.
struct RandomInput
{
    usercmd_t cmd = {};
    int32_t yaw = 0;
    int32_t turn = 0;
    uint32_t stance = 0; // the button that is held
    bool allowStances = true;

    const usercmd_t &Next(int32_t msec)
    {
        if (Chance((float)msec / 400.0f))
        {
            cmd.forwardmove = Chance(0.65f) ? 127 : Chance(0.5f) ? -127 : 0;
            cmd.rightmove = Chance(0.6f) ? 0 : Chance(0.5f) ? 127 : -127;
            turn = Chance(0.5f) ? 0 : (int32_t)Random(-40.0f, 40.0f);
        }
        cmd.buttons = (cmd.buttons & BUTTON_SPRINT) | (Chance((float)msec / 500.0f) ? BUTTON_JUMP : 0);
        if (Chance((float)msec / 1500.0f))
            cmd.buttons ^= BUTTON_SPRINT;
        if (allowStances && Chance((float)msec / 1500.0f))
            stance = stance ? 0u : Chance(0.6f) ? (uint32_t)BUTTON_CROUCH : (uint32_t)BUTTON_PRONE;
        cmd.buttons |= stance;
        yaw = (yaw + turn * msec) & 0xFFFF;
        cmd.angles[YAW] = yaw;
        return cmd;
    }
};

static bool CheckRandomRuns()
{
    constexpr int32_t RUNS = 200;
    constexpr int32_t RUN_TIME = 15000;
    Check solid{ "never in solid" };
    Check steps{ "no jumps in place" };
    Check world{ "stays in the map" };
    float worldMins[3];
    float worldMaxs[3];
    CM_ModelBounds(0, worldMins, worldMaxs);
    double distance = 0.0;
    int32_t touching = 0;
    int32_t climbing = 0;
    for (int32_t run = 0; run < RUNS && !s_spawns.empty(); ++run)
    {
        const size_t i = (size_t)run % s_spawns.size();
        const uint32_t seed = s_random;
        Player player(RunName("random", (size_t)run), s_spawns[i].origin, s_spawns[i].yaw);
        RandomInput input;
        const int32_t msec = (int32_t)Random(4.0f, 50.0f);
        bool isGood = true;
        while (isGood && player.Time() < START_TIME + RUN_TIME)
        {
            float before[3];
            Vec3Copy(player.ps.origin, before);
            const float speedBefore = Vec3Length(player.ps.velocity);
            player.Move(input.Next(msec), msec);
            const float moved = Distance(before, player.ps.origin);
            distance += moved;
            // The speed of this frame, a step up of 18, and what the ground trace may correct
            const float allowed
                = (std::max({ speedBefore, Vec3Length(player.ps.velocity), 400.0f }) + 50.0f) * (float)msec * 0.001f
                + 20.0f;
            ++solid.tests;
            ++steps.tests;
            ++world.tests;
            const char *problem = nullptr;
            Check *check = nullptr;
            // The animation of a climb takes the player through edges. He must be free when it ends.
            const bool isClimbing = (player.ps.pm_flags & PMF_TRAVERSING) != 0;
            const bool isInSolid = !isClimbing && player.IsInSolid();
            climbing += isClimbing;
            const bool isDeep = isInSolid && player.IsDeepInSolid();
            touching += isInSolid && !isDeep;
            if (isDeep)
            {
                problem = "in solid";
                check = &solid;
            }
            else if (moved > allowed || !std::isfinite(moved))
            {
                problem = "moved too far";
                check = &steps;
            }
            else if (player.ps.origin[2] < worldMins[2] - 100.0f)
            {
                problem = "fell out of the map";
                check = &world;
            }
            if (!problem)
                continue;
            isGood = false;
            if (check->Fail())
                printf("    random %d (seed %08X, spawn %d, %d ms frames) at %d ms: %s, (%.3f %.3f %.3f) to "
                       "(%.3f %.3f %.3f), flags %X\n", run, seed, (int32_t)i, msec, player.Time() - START_TIME, problem,
                    before[0], before[1], before[2], player.ps.origin[0], player.ps.origin[1], player.ps.origin[2],
                    player.ps.pm_flags);
        }
    }
    printf("       %.0f units travelled, %d frames in solid by less than 0.125, %d frames of climbing\n", distance,
        touching, climbing);
    const bool ok = solid.Report();
    const bool ok2 = steps.Report();
    return world.Report() && ok && ok2;
}

// Pmove cuts a command into parts of 66 ms. One of 132 ms must do exactly what two of 66 ms do. What the first part
// changes in the command (the strafing of a sprinter, a jump that is not allowed) stays changed for the second. So does
// its xyspeed, which a step up reads (PM_StepEffects, through 0x101DCDB0) before PM_Footsteps sets it: a step moves
// bobCycle on by 8 to 12, but not in the first part of a command. And the size of the player, which the test for a
// mantle reads before PM_CheckDuck sets it.
static bool CheckSlices()
{
    constexpr int32_t RUNS = 100;
    constexpr int32_t SLICE = 66;
    Check check{ "commands in parts" };
    for (int32_t run = 0; run < RUNS && !s_spawns.empty(); ++run)
    {
        const Spawn &spawn = s_spawns[(size_t)run % s_spawns.size()];
        RandomInput input;
        input.allowStances = false; // a stance button changes the command that the second part sees
        std::vector<usercmd_t> cmds;
        for (int32_t i = 0; i < 60; ++i)
            cmds.push_back(input.Next(2 * SLICE));

        std::vector<playerState_t> states;
        Player whole(RunName("whole", (size_t)run), spawn.origin, spawn.yaw);
        for (const usercmd_t &cmd : cmds)
        {
            whole.Move(cmd, 2 * SLICE);
            states.push_back(whole.ps);
        }
        Player parts(RunName("parts", (size_t)run), spawn.origin, spawn.yaw);
        ++check.tests;
        for (size_t i = 0; i < cmds.size(); ++i)
        {
            parts.Move(cmds[i], SLICE);
            const usercmd_t changed = parts.pm.cmd;
            parts.oldcmd = changed;
            parts.startXYSpeed = parts.pm.xyspeed;
            Vec3Copy(parts.pm.mins, parts.startMins);
            Vec3Copy(parts.pm.maxs, parts.startMaxs);
            parts.Move(changed, SLICE);
            parts.oldcmd = cmds[i];
            parts.startXYSpeed = 0.0f;
            Vec3Clear(parts.startMins);
            Vec3Clear(parts.startMaxs);
            if (!std::memcmp(&parts.ps, &states[i], sizeof(playerState_t)))
                continue;
            size_t offset = 0;
            while (((const uint8_t *)&parts.ps)[offset] == ((const uint8_t *)&states[i])[offset])
                ++offset;
            offset &= ~(size_t)3;
            int32_t values[2];
            std::memcpy(&values[0], (const uint8_t *)&states[i] + offset, sizeof(int32_t));
            std::memcpy(&values[1], (const uint8_t *)&parts.ps + offset, sizeof(int32_t));
            if (check.Fail())
                printf("    run %d, command %d: playerState_t differs from 0x%X on, 0x%X and 0x%X; (%.3f %.3f %.3f) "
                       "and (%.3f %.3f %.3f)\n", run, (int32_t)i, (uint32_t)offset, values[0], values[1],
                    states[i].origin[0], states[i].origin[1], states[i].origin[2], parts.ps.origin[0],
                    parts.ps.origin[1], parts.ps.origin[2]);
            break;
        }
    }
    return check.Report();
}

// ---- cover ----

struct CoverSpot
{
    float origin[3];
    float yaw; // towards the wall
};

// In front of the walls around the spawn points.
static std::vector<CoverSpot> FindCoverSpots()
{
    constexpr float DISTANCE = 24.0f;
    std::vector<CoverSpot> spots;
    for (const Spawn &spawn : s_spawns)
    {
        for (int32_t i = 0; i < 16; ++i)
        {
            const double angle = i * 0.39269908169872414;
            const float start[3] = { spawn.origin[0], spawn.origin[1], spawn.origin[2] + 30.0f };
            const float end[3] = { start[0] + (float)(600.0 * std::cos(angle)), start[1] + (float)(600.0 * std::sin(angle)),
                start[2] };
            static const float point[3] = {};
            trace_t trace;
            TraceWorld(&trace, start, point, point, end, 0, MASK_COVER_BRUSH | MASK_COVER_SOLID);
            if (trace.fraction == 1.0f || trace.startsolid || !(trace.surfaceFlags & SURF_PLAYERCOVER)
                || std::fabs(trace.normal[2]) > 0.01f)
                continue;
            float top[3], bottom[3];
            Vec3Lerp(start, end, trace.fraction, top);
            Vec3Mad(top, DISTANCE, trace.normal, top);
            Vec3Copy(top, bottom);
            bottom[2] -= 100.0f;
            const float wallNormal[3] = { trace.normal[0], trace.normal[1], trace.normal[2] };
            TraceWorld(&trace, top, playerMins, playerMaxs, bottom, 0, MASK_PLAYERSOLID);
            if (trace.startsolid || trace.fraction == 1.0f || trace.normal[2] < 0.7f)
                continue;
            CoverSpot spot;
            Vec3Lerp(top, bottom, trace.fraction, spot.origin);
            spot.yaw = (float)(std::atan2(-wallNormal[1], -wallNormal[0]) * 57.29577951308232);
            spots.push_back(spot);
        }
    }
    return spots;
}

static const char *CoverModeName(uint32_t flags)
{
    static constexpr const char *names[] = { "enter", "exit", "move", "move and aim", "peek", "aim", "aim around corner",
        "aim over low cover", "corner", "dash", "dash finish", "dash stop", "dash recover" };
    for (int32_t i = 0; i < 13; ++i)
    {
        if (flags & COVER_MODE_ENTER_COVER << i)
            return names[i];
    }
    return "none";
}

static void GiveFirstGun(playerState_t *ps);
static int32_t RegisterAllWeapons();

static usercmd_t HoldingWeapon(const Player &player, usercmd_t cmd)
{
    cmd.weapon = (uint8_t)player.ps.weapon;
    return cmd;
}

static bool CheckCover()
{
    constexpr int32_t RUN_TIME = 12000;
    Check enter{ "takes cover at most walls" }; // some are too narrow or too low
    int32_t refused = 0;
    Check leave{ "leaves cover" };
    Check solid{ "cover: never in solid" };
    Check steps{ "cover: no jumps in place" };
    std::map<std::string, int32_t> modes;
    const std::vector<CoverSpot> spots = FindCoverSpots();
    if (BG_GetNumWeapons() <= 1)
        RegisterAllWeapons();
    const size_t runs = std::min<size_t>(spots.size(), 150);
    int32_t touching = 0;
    for (size_t run = 0; run < runs; ++run)
    {
        const CoverSpot &spot = spots[run * spots.size() / runs];
        Player player(RunName("cover", run), spot.origin, spot.yaw);
        GiveFirstGun(&player.ps);
        Settle(&player);

        for (int32_t i = 0; i < 50; ++i)
            player.Move(HoldingWeapon(player, Command(0, 0, i < 3 ? BUTTON_COVER : 0)), 20);
        const bool entered = (player.ps.coverState.flags & COVER_IN_COVER) != 0;
        if (s_traceName && !std::strcmp(s_traceName, "spots"))
            printf("    cover %d: %.0f %.0f %.0f %.0f %s\n", (int32_t)run, spot.origin[0], spot.origin[1], spot.origin[2],
                spot.yaw, entered ? "taken" : "refused");
        if (!entered)
        {
            ++refused;
            continue;
        }
        for (int32_t i = 0; i < 75; ++i)
            player.Move(HoldingWeapon(player, Command(0, 0, i < 3 ? BUTTON_COVER | BUTTON_COVER_EXIT : 0)), 20);
        ++leave.tests;
        if (player.ps.coverState.flags & COVER_IN_COVER && leave.Fail())
            printf("    cover %d at (%.1f %.1f %.1f): still mode %s, flags %X\n", (int32_t)run, spot.origin[0],
                spot.origin[1], spot.origin[2], CoverModeName(player.ps.coverState.flags), player.ps.coverState.flags);

        // In again, and then anything that a player can do there.
        for (int32_t i = 0; i < 40; ++i)
            player.Move(HoldingWeapon(player, Command(0, 0, i < 3 ? BUTTON_COVER : 0)), 20);
        usercmd_t cmd = HoldingWeapon(player, {});
        int32_t yaw = 0, turn = 0;
        const int32_t msec = (int32_t)Random(8.0f, 40.0f);
        bool isGood = true;
        for (const int32_t endTime = player.Time() + RUN_TIME; isGood && player.Time() < endTime;)
        {
            if (Chance((float)msec / 500.0f))
            {
                cmd.rightmove = Chance(0.3f) ? 0 : Chance(0.5f) ? 127 : -127;
                cmd.forwardmove = Chance(0.7f) ? 0 : Chance(0.5f) ? 127 : -127;
                turn = Chance(0.5f) ? 0 : (int32_t)Random(-30.0f, 30.0f);
            }
            const auto toggle = [&cmd, msec](uint32_t button, float seconds) {
                if (Chance((float)msec / (seconds * 1000.0f)))
                    cmd.buttons ^= button;
            };
            toggle(BUTTON_ADS, 1.0f);
            toggle(BUTTON_ATTACK, 1.0f);
            toggle(BUTTON_COVER, 1.5f);
            toggle(BUTTON_COVER_DASH, 1.5f);
            toggle(BUTTON_COVER_CORNER, 1.5f);
            toggle(BUTTON_SPRINT, 3.0f);
            toggle(BUTTON_CROUCH, 3.0f);
            yaw = (yaw + turn * msec) & 0xFFFF;
            cmd.angles[YAW] = yaw;
            float before[3];
            Vec3Copy(player.ps.origin, before);
            const uint32_t flagsBefore = player.ps.coverState.flags;
            const float speedBefore = Vec3Length(player.ps.velocity);
            player.Move(cmd, msec);
            modes[CoverModeName(player.ps.coverState.flags)] += msec;
            const float moved = Distance(before, player.ps.origin);
            const float allowed
                = (std::max({ speedBefore, Vec3Length(player.ps.velocity), 1000.0f }) + 50.0f) * (float)msec * 0.001f + 20.0f;
            ++solid.tests;
            ++steps.tests;
            const bool isDeep = player.IsDeepInSolid();
            touching += !isDeep && player.IsInSolid();
            // At a corner and at the end of a dash he is put into place; Cover_GetDrawOffset hides it.
            const bool isNewMode = (flagsBefore ^ player.ps.coverState.flags) & COVER_MODE_MASK;
            const bool isJump = (moved > allowed && !isNewMode) || !std::isfinite(moved);
            if (!isDeep && !isJump)
                continue;
            isGood = false;
            if ((isDeep ? solid : steps).Fail())
                printf("    cover %d, %d ms frames, at %d ms: %s, (%.3f %.3f %.3f) to (%.3f %.3f %.3f), mode %s then %s\n",
                    (int32_t)run, msec, player.Time() - START_TIME, isDeep ? "in solid" : "moved too far", before[0],
                    before[1], before[2], player.ps.origin[0], player.ps.origin[1], player.ps.origin[2],
                    CoverModeName(flagsBefore), CoverModeName(player.ps.coverState.flags));
        }
    }
    printf("       %d walls, %d frames in solid by less than 0.125, seconds:", (int32_t)spots.size(), touching);
    for (const auto &[name, time] : modes)
        printf(" %s %.0f,", name.c_str(), time * 0.001);
    printf("\n");
    enter.tests = (int32_t)runs;
    enter.failures = refused * 5 > (int32_t)runs ? refused : 0;
    printf("       %d of %d walls refused\n", refused, (int32_t)runs);
    const bool ok[] = { enter.Report(), leave.Report(), solid.Report(), steps.Report() };
    return ok[0] && ok[1] && ok[2] && ok[3];
}

static bool CheckMap(const char *map)
{
    // The zones and flags of a map start, jb_mp_s 0x103094C0.
    const std::string load = std::string(map) + "_load";
    const XZoneInfo loadScreen[] = { { load.c_str(), 4, 12 } };
    DB_LoadXAssets(loadScreen, 1, false);
    DB_SyncXAssets();
    const XZoneInfo level[] = { { map, 2, 2 } };
    DB_LoadXAssets(level, 1, false);
    DB_SyncXAssets();

    const std::string bsp = std::string("maps/mp/") + map + ".d3dbsp";
    uint32_t checksum;
    CM_LoadMap(bsp.c_str(), &checksum);
    if (s_recorder.file)
        s_recorder.WriteMap(map);
    s_random = 0x51B0D007;
    FindSpawns();
    const auto flat = std::count_if(s_spawns.begin(), s_spawns.end(), [](const Spawn &s) { return s.isFlat; });
    printf("%s: %d spawn points, %d on level ground\n", map, (int32_t)s_spawns.size(), (int32_t)flat);
    bool ok = CheckIdle();
    ok = CheckGaits() && ok;
    ok = CheckJump() && ok;
    ok = CheckFall() && ok;
    ok = CheckRandomRuns() && ok;
    ok = CheckSlices() && ok;
    ok = CheckCover() && ok;
    return ok;
}

// ---- weapons ----

static int32_t RegisterAllWeapons()
{
    std::vector<void *> assets(1024);
    const int32_t count = DB_GetAllXAssetOfType(ASSET_TYPE_WEAPON, assets.data(), (int32_t)assets.size());
    for (int32_t i = 0; i < count; ++i)
        BG_GetWeaponIndexForName(((const WeaponDef *)assets[(size_t)i])->szInternalName, nullptr);
    return BG_GetNumWeapons();
}

static void GiveWeapon(playerState_t *ps, int32_t weapon)
{
    const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)weapon);
    ps->weapons[weapon >> 5] |= 1u << (weapon & 31);
    ps->ammoclip[weapDef->iClipIndex] = weapDef->iClipSize;
    ps->ammo[weapDef->iAmmoIndex] = weapDef->iClipSize * 4;
}

static bool IsGun(const WeaponDef *weapDef);

static void GiveFirstGun(playerState_t *ps)
{
    for (int32_t i = 1; i < BG_GetNumWeapons(); ++i)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)i);
        if (!IsGun(weapDef) || weapDef->weapClass != WEAPCLASS_SMG)
            continue;
        GiveWeapon(ps, i);
        ps->weapon = (uint32_t)i;
        return;
    }
}

static bool IsGun(const WeaponDef *weapDef)
{
    if (weapDef->weapType != WEAPTYPE_BULLET || weapDef->iClipSize < 2 || weapDef->iFireTime <= 0)
        return false;
    if (weapDef->inventoryType != WEAPINVENTORY_PRIMARY && weapDef->inventoryType != WEAPINVENTORY_SIDEARM)
        return false;
    return weapDef->weapClass >= WEAPCLASS_RIFLE && weapDef->weapClass <= WEAPCLASS_PISTOL;
}

// Runs with 1 ms commands, so that every time must be right to about 1 ms.
struct WeaponCheck
{
    Check raise{ "raising" };
    Check fire{ "time between shots" };
    Check reload{ "reload time" };
    Check ads{ "sight up and down" };
    int32_t skipped = 0;

    // Runs until the weapon is in this state. Returns the time, -1: too long.
    static int32_t WaitForState(Player *player, int32_t weapon, weaponstate_t state, int32_t limit)
    {
        const int32_t start = player->Time();
        while (player->ps.weaponstate != state || player->ps.weaponTime)
        {
            if (player->Time() - start > limit)
                return -1;
            usercmd_t cmd = Command(0, 0, 0);
            cmd.weapon = (int16_t)weapon;
            player->Move(cmd, 1);
        }
        return player->Time() - start;
    }

    void TestFire(Player *player, int32_t weapon, const WeaponDef *weapDef)
    {
        playerState_t &ps = player->ps;
        if (weapDef->adsFireOnly || weapDef->iFireDelay)
        {
            ++skipped;
            return;
        }
        const int32_t clip = weapDef->iClipIndex;
        const bool isAutomatic = ps.curFireType == WEAPON_FIRETYPE_FULLAUTO && !weapDef->bBoltAction;
        const int32_t wantedShots = std::min(weapDef->iClipSize, 5);
        std::vector<int32_t> shots;
        bool pressed = false;
        const int32_t start = player->Time();
        while ((int32_t)shots.size() < wantedShots && player->Time() - start < 20000)
        {
            pressed = isAutomatic || !pressed;
            usercmd_t cmd = Command(0, 0, pressed ? BUTTON_ATTACK : 0);
            cmd.weapon = (int16_t)weapon;
            const int32_t before = ps.ammoclip[clip];
            player->Move(cmd, 1);
            if (ps.ammoclip[clip] < before)
                shots.push_back(player->Time());
        }
        ++fire.tests;
        if ((int32_t)shots.size() < wantedShots)
        {
            if (fire.Fail())
                printf("    %s: %d of %d shots in 20 s\n", weapDef->szInternalName, (int32_t)shots.size(), wantedShots);
            return;
        }
        const bool isBurst = ps.curFireType >= WEAPON_FIRETYPE_BURSTFIRE2;
        int32_t wanted = weapDef->iFireTime;
        if (weapDef->bBoltAction)
            wanted += weapDef->iRechamberTime;
        for (size_t i = 1; i < shots.size(); ++i)
        {
            const int32_t time = shots[i] - shots[i - 1];
            // Up to 5 ms for the button of a single shot; the pause after a burst has its own dvar
            const int32_t extra = isBurst ? (int32_t)(bgv.player_burstFireCooldown.value * 1000.0f) + 5
                                          : isAutomatic ? 0 : 5;
            if (time >= wanted && time <= wanted + extra)
                continue;
            if (fire.Fail())
                printf("    %s: %d ms between shots, expected %d (fire type %d%s)\n", weapDef->szInternalName, time,
                    wanted, ps.curFireType, weapDef->bBoltAction ? ", bolt" : "");
            break;
        }
    }

    void TestReload(Player *player, int32_t weapon, const WeaponDef *weapDef, bool fromEmpty)
    {
        playerState_t &ps = player->ps;
        const int32_t clip = weapDef->iClipIndex;
        if (!fromEmpty && weapDef->bNoPartialReload)
            return;
        ps.ammoclip[clip] = fromEmpty ? 0 : weapDef->iClipSize - 1;
        ps.ammo[weapDef->iAmmoIndex] = weapDef->iClipSize * 4;
        // Such a weapon is emptied first
        const bool isEmptied = weapDef->bUnloadOnReload && weapDef->iReloadStartEjectTime > 0;
        const int32_t missing = weapDef->iClipSize - (isEmptied ? 0 : ps.ammoclip[clip]);

        int32_t wanted = fromEmpty ? weapDef->iReloadEmptyTime : weapDef->iReloadTime;
        if (weapDef->bSegmentedReload)
        {
            const int32_t inStart = weapDef->iReloadStartTime ? std::min(weapDef->iReloadStartAdd, missing) : 0;
            const int32_t each = weapDef->iReloadAmmoAdd ? weapDef->iReloadAmmoAdd : weapDef->iClipSize;
            const int32_t rounds = (missing - inStart + each - 1) / each;
            // The first round into an empty clip takes the time of an empty reload
            wanted = weapDef->iReloadStartTime + weapDef->iReloadEndTime + rounds * weapDef->iReloadTime;
            if (fromEmpty && !inStart && rounds)
                wanted += weapDef->iReloadEmptyTime - weapDef->iReloadTime;
        }

        usercmd_t cmd = Command(0, 0, BUTTON_RELOAD);
        cmd.weapon = (int16_t)weapon;
        player->Move(cmd, 1);
        const int32_t time = BG_IsReloading(ps.weaponstate) ? WaitForState(player, weapon, WEAPON_READY, 30000) : -1;
        ++reload.tests;
        const bool isPartial
            = !weapDef->bSegmentedReload && weapDef->iReloadAmmoAdd && weapDef->iReloadAmmoAdd < missing;
        const bool isFull = isPartial || ps.ammoclip[clip] == weapDef->iClipSize;
        const int32_t slack = weapDef->bSegmentedReload ? 20 : 1;
        if ((time < 0 || std::abs(time - wanted) > slack || !isFull) && reload.Fail())
            printf("    %s: %s reload took %d ms, expected %d; %d of %d in the clip%s\n", weapDef->szInternalName,
                fromEmpty ? "empty" : "partial", time, wanted, ps.ammoclip[clip], weapDef->iClipSize,
                weapDef->bSegmentedReload ? " (round by round)" : "");
    }

    void TestSight(Player *player, int32_t weapon, const WeaponDef *weapDef)
    {
        if (!weapDef->aimDownSight || weapDef->bAlwaysAds)
            return;
        for (const bool up : { true, false })
        {
            const float target = up ? 1.0f : 0.0f;
            const int32_t start = player->Time();
            while (player->ps.fWeaponPosFrac != target && player->Time() - start < 5000)
            {
                usercmd_t cmd = Command(0, 0, up ? BUTTON_ADS : 0);
                cmd.weapon = (int16_t)weapon;
                player->Move(cmd, 1);
            }
            const int32_t time = player->Time() - start;
            const int32_t wanted = up ? weapDef->iAdsTransInTime
                                      : weapDef->iAdsTransOutTime + bgv.player_adsExitDelay.integer;
            ++ads.tests;
            if (std::abs(time - std::max(wanted, 1)) > 3 && ads.Fail())
                printf("    %s: sight %s in %d ms, expected %d\n", weapDef->szInternalName, up ? "up" : "down", time,
                    wanted);
        }
    }

    void TestWeapon(const Spawn &spawn, int32_t weapon)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)weapon);
        Player player(weapDef->szInternalName, spawn.origin, spawn.yaw);
        Settle(&player);
        GiveWeapon(&player.ps, weapon);
        usercmd_t cmd = Command(0, 0, 0);
        cmd.weapon = (int16_t)weapon;
        const int32_t start = player.Time();
        while (player.ps.weapon != weapon && player.Time() - start < 1000)
            player.Move(cmd, 1);
        const int32_t time = WaitForState(&player, weapon, WEAPON_READY, 10000);
        ++raise.tests;
        if (player.ps.weapon != weapon || std::abs(time - weapDef->iFirstRaiseTime) > 2)
        {
            if (raise.Fail())
                printf("    %s: weapon %d in hand, ready after %d ms, expected %d\n", weapDef->szInternalName,
                    player.ps.weapon, time, weapDef->iFirstRaiseTime);
            if (player.ps.weapon != weapon || time < 0)
                return;
        }
        TestSight(&player, weapon, weapDef);
        TestFire(&player, weapon, weapDef);
        if (WaitForState(&player, weapon, WEAPON_READY, 10000) < 0)
        {
            ++reload.tests;
            if (reload.Fail())
                printf("    %s: not ready again after the shots, state %d\n", weapDef->szInternalName,
                    (int32_t)player.ps.weaponstate);
            return;
        }
        TestReload(&player, weapon, weapDef, false);
        TestReload(&player, weapon, weapDef, true);
    }
};

// The parts of a weapon in the world hang on its bones. The weapon files write some tags in capitals.
static bool CheckWeaponParts()
{
    int32_t parts = 0, missing = 0, capitals = 0;
    for (int32_t weapon = 1; weapon < BG_GetNumWeapons(); ++weapon)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)weapon);
        if (!weapDef->worldModel)
            continue;
        std::vector<const XModel *> models = { weapDef->worldModel };
        const auto add = [&](const XModel *model, std::string tag) {
            const std::string written = tag;
            std::transform(tag.begin(), tag.end(), tag.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            bool isFound = false;
            for (const XModel *const other : models)
                for (int32_t i = 0; i < other->numBones; ++i)
                    isFound |= tag == Zone_ScriptString(other->boneNames[i]);
            ++parts;
            capitals += tag != written;
            if (!isFound && ++missing <= 20)
                printf("    %s: %s has no %s for %s\n", weapDef->szInternalName, weapDef->worldModel->name, tag.c_str(), model->name);
            models.push_back(model);
        };
        for (int32_t i = 0; i < WEAPON_ATTACHMENT_COUNT; ++i)
            if (weapDef->attachModel[i])
                add(weapDef->attachModel[i], weapDef->szAttachTag[i]);
        for (int32_t i = 0; weapDef->rocketModel && weapDef->szBulletTagFormat && i < weapDef->iClipSize; ++i)
        {
            char tag[64];
            snprintf(tag, sizeof(tag), weapDef->szBulletTagFormat, i + 1);
            add(weapDef->rocketModel, tag);
        }
    }
    printf("weapon parts: %d, %d with capitals in the tag, %d without their bone\n", parts, capitals, missing);
    return !missing;
}

static bool CheckWeapons()
{
    const auto spawn = std::find_if(s_spawns.begin(), s_spawns.end(), [](const Spawn &s) { return s.isFlat; });
    if (spawn == s_spawns.end())
    {
        printf("weapons: no level ground on the last map\n");
        return false;
    }
    const int32_t count = RegisterAllWeapons();
    const bool hasParts = CheckWeaponParts();
    WeaponCheck check;
    int32_t guns = 0;
    for (int32_t weapon = 1; weapon < count; ++weapon)
    {
        if (!IsGun(BG_GetWeaponDef((uint32_t)weapon)))
            continue;
        ++guns;
        check.TestWeapon(*spawn, weapon);
    }
    printf("weapons: %d loaded, %d guns tested, %d of them not for the time between shots\n", count - 1, guns,
        check.skipped);
    bool ok = check.raise.Report() && hasParts;
    ok = check.fire.Report() && ok;
    ok = check.reload.Report() && ok;
    ok = check.ads.Report() && ok;
    return ok;
}

// ---- every weapon through the same steps ----

struct WeaponStep
{
    int32_t msec;
    uint32_t buttons;
    uint32_t taps;     // these are held for 100 of each 300 ms
    int32_t weapon;    // 0: the tested one, 1: its other mode, 2: another gun
};

// Each state of each weapon, as far as buttons reach it. Like the chaos only for the record.
static void RunWeaponSteps()
{
    static constexpr WeaponStep steps[] = {
        { 2000, 0, 0, 0 },
        { 1500, 0, BUTTON_ATTACK, 0 },
        { 2500, BUTTON_ATTACK, 0, 0 },
        { 700, BUTTON_ADS, 0, 0 },
        { 1500, BUTTON_ADS, BUTTON_ATTACK, 0 },
        { 1500, BUTTON_ADS | BUTTON_SPRINT, 0, 0 }, // holds the breath
        { 1200, BUTTON_ADS | BUTTON_SPRINT | BUTTON_ATTACK, 0, 0 },
        { 200, BUTTON_RELOAD, 0, 0 },
        { 900, 0, 0, 0 },
        { 200, BUTTON_ATTACK, 0, 0 }, // stops a reload that is done round by round
        { 1500, 0, 0, 0 },
        { 300, BUTTON_RELOAD, 0, 0 },
        { 4500, BUTTON_ADS, 0, 0 },
        { 200, BUTTON_MELEE, 0, 0 },
        { 1500, 0, 0, 0 },
        { 200, BUTTON_ATTACK, 0, 0 },
        { 200, BUTTON_MELEE, 0, 0 }, // out of a shot
        { 1200, 0, 0, 0 },
        { 900, BUTTON_FRAG, 0, 0 },
        { 1800, 0, 0, 0 },
        { 300, BUTTON_SMOKE, 0, 0 },
        { 1800, 0, 0, 0 },
        { 600, BUTTON_FRAG, 0, 0 },
        { 1200, BUTTON_FRAG | BUTTON_MELEE, 0, 0 }, // puts the grenade away
        { 1500, BUTTON_ATTACK, 0, 1 },
        { 1200, 0, BUTTON_ATTACK, 1 },
        { 1500, 0, BUTTON_RELOAD, 1 },
        { 1200, BUTTON_ADS, 0, 0 },
        { 1200, BUTTON_ATTACK, 0, 2 },
        { 300, 0, 0, 0 },
        { 800, 0, 0, 2 }, // changes the mind on the way
        { 1500, 0, 0, 0 },
        { 9000, BUTTON_ATTACK, 0, 0 }, // to the last round
        { 1500, 0, BUTTON_ATTACK, 0 },
        { 1500, BUTTON_SPRINT, BUTTON_RELOAD, 0 },
        { 2000, BUTTON_PRONE, BUTTON_ATTACK, 0 },
        { 1000, BUTTON_CROUCH, BUTTON_ATTACK, 0 },
        { 1500, 0, BUTTON_USE, 0 },
    };
    static constexpr int32_t frameTimes[] = { 8, 16, 33, 50 };
    const auto spawn = std::find_if(s_spawns.begin(), s_spawns.end(), [](const Spawn &s) { return s.isFlat; });
    if (spawn == s_spawns.end())
        return;
    if (BG_GetNumWeapons() <= 1)
        RegisterAllWeapons();
    std::vector<int32_t> grenades;
    int32_t other = 0;
    for (int32_t i = 1; i < BG_GetNumWeapons(); ++i)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)i);
        if (weapDef->inventoryType == WEAPINVENTORY_OFFHAND)
            grenades.push_back(i);
        else if (!other && IsGun(weapDef))
            other = i;
    }
    for (int32_t weapon = 1; weapon < BG_GetNumWeapons(); ++weapon)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)weapon);
        for (int32_t run = 0; run < (int32_t)std::size(frameTimes); ++run)
        {
            Player player("weapon " + std::to_string(weapon) + " " + weapDef->szInternalName + " " + std::to_string(run),
                spawn->origin, spawn->yaw);
            playerState_t &ps = player.ps;
            ps.perks = run & 1 ? (uint32_t)Random(0.0f, 65536.0f) : 0u;
            GiveWeapon(&ps, other);
            const int32_t alternate = weapDef->altWeaponIndex ? (int32_t)weapDef->altWeaponIndex : (int32_t)weapDef->silencerWeaponIndex;
            if (alternate)
                GiveWeapon(&ps, alternate);
            GiveWeapon(&ps, weapon);
            if (run == 2) // a clip that cannot be filled
            {
                ps.ammoclip[weapDef->iClipIndex] = std::max(weapDef->iClipSize / 2, 1);
                ps.ammo[weapDef->iAmmoIndex] = 2;
            }
            ps.weaponFireType[weapon] = (uint8_t)run;
            const int32_t offhand = grenades.empty() ? 0 : grenades[(size_t)(weapon + run) % grenades.size()];
            if (offhand)
                GiveWeapon(&ps, offhand);
            usercmd_t cmd = {};
            cmd.offHandIndex = (int16_t)offhand;
            cmd.meleeChargeDist = (uint8_t)(run == 3 ? 100 : 0);
            for (const WeaponStep &step : steps)
            {
                const int32_t start = player.Time();
                while (player.Time() - start < step.msec)
                {
                    cmd.buttons = step.buttons | ((player.Time() - start) % 300 < 100 ? step.taps : 0u);
                    cmd.weapon = (int16_t)(step.weapon == 2 ? other : step.weapon == 1 && alternate ? alternate : weapon);
                    cmd.forwardmove = (int8_t)(step.buttons & BUTTON_SPRINT && !(step.buttons & BUTTON_ADS) || run == 1 ? 127 : 0);
                    player.Move(cmd, frameTimes[run]);
                }
            }
        }
    }
}

// ---- anything goes ----

// Players of every type who press everything with every weapon and are hurt. Nothing is expected here but that it ends;
// it is for the record, whose comparison with the DLL is the test. Only with -record.
static void RunChaos()
{
    constexpr int32_t RUNS = 400;
    constexpr int32_t RUN_TIME = 15000;
    if (BG_GetNumWeapons() <= 1)
        RegisterAllWeapons();
    std::vector<int32_t> grenades;
    std::vector<int32_t> others;
    for (int32_t i = 1; i < BG_GetNumWeapons(); ++i)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)i);
        (weapDef->inventoryType == WEAPINVENTORY_OFFHAND ? grenades : others).push_back(i);
    }
    const auto pick = [](const std::vector<int32_t> &list) {
        return list[(size_t)Random(0.0f, 0.999f * (float)list.size())];
    };
    const auto pressed = [](uint32_t *buttons, uint32_t button, int32_t msec, float every, float held) {
        const bool isDown = (*buttons & button) != 0;
        if (Chance((float)msec * 0.001f / (isDown ? held : every)))
            *buttons ^= button;
    };
    for (int32_t run = 0; run < RUNS && !s_spawns.empty(); ++run)
    {
        const Spawn &spawn = s_spawns[(size_t)run % s_spawns.size()];
        Player player(RunName("chaos", (size_t)run), spawn.origin, spawn.yaw);
        playerState_t &ps = player.ps;
        ps.curPlayerType = (int32_t)Random(0.0f, (float)PLAYER_TYPE_COUNT - 0.001f);
        ps.speed = BG_GetPlayerSpeed(&ps);
        ps.perks = Chance(0.5f) ? (uint32_t)Random(0.0f, 65536.0f) : 0u;
        std::vector<int32_t> guns;
        for (int32_t i = 0; i < 4; ++i)
        {
            guns.push_back(pick(others));
            GiveWeapon(&ps, guns.back());
        }
        int32_t offhand = 0;
        if (!grenades.empty())
        {
            offhand = pick(grenades);
            GiveWeapon(&ps, offhand);
        }
        // Few of them see the game from another state than the normal one
        static constexpr pmtype_t types[]
            = { PM_NOCLIP, PM_UFO, PM_SPECTATOR, PM_INTERMISSION, PM_LASTSTAND, PM_NORMAL_LINKED, PM_DEAD };
        if (run % 8 == 7)
            ps.pm_type = types[(size_t)(run / 8) % std::size(types)];
        if (ps.pm_type == PM_DEAD)
            ps.stats[STAT_DEAD_YAW] = Chance(0.5f) ? 999 : 30;

        usercmd_t cmd = {};
        cmd.weapon = (int16_t)guns[0];
        cmd.playerType = (uint8_t)ps.curPlayerType;
        int32_t turn[2] = {};
        const int32_t msec = (int32_t)Random(4.0f, 80.0f);
        while (player.Time() < START_TIME + RUN_TIME)
        {
            if (Chance((float)msec / 500.0f))
            {
                cmd.forwardmove = Chance(0.6f) ? 127 : Chance(0.5f) ? -127 : 0;
                cmd.rightmove = Chance(0.6f) ? 0 : Chance(0.5f) ? 127 : -127;
                turn[PITCH] = Chance(0.6f) ? 0 : (int32_t)Random(-15.0f, 15.0f);
                turn[YAW] = Chance(0.5f) ? 0 : (int32_t)Random(-40.0f, 40.0f);
            }
            cmd.angles[PITCH] = (cmd.angles[PITCH] + turn[PITCH] * msec) & 0xFFFF;
            cmd.angles[YAW] = (cmd.angles[YAW] + turn[YAW] * msec) & 0xFFFF;
            pressed(&cmd.buttons, BUTTON_ATTACK, msec, 1.0f, 0.5f);
            pressed(&cmd.buttons, BUTTON_ADS, msec, 2.0f, 1.5f);
            pressed(&cmd.buttons, BUTTON_SPRINT, msec, 2.0f, 2.0f);
            pressed(&cmd.buttons, BUTTON_JUMP, msec, 2.0f, 0.1f);
            pressed(&cmd.buttons, BUTTON_MELEE, msec, 4.0f, 0.2f);
            pressed(&cmd.buttons, BUTTON_FRAG, msec, 4.0f, 0.6f);
            pressed(&cmd.buttons, BUTTON_SMOKE, msec, 8.0f, 0.6f);
            pressed(&cmd.buttons, BUTTON_RELOAD, msec, 5.0f, 0.2f);
            pressed(&cmd.buttons, BUTTON_USE, msec, 8.0f, 0.2f);
            pressed(&cmd.buttons, BUTTON_WALK, msec, 8.0f, 1.0f);
            pressed(&cmd.buttons, BUTTON_CROUCH, msec, 5.0f, 1.5f);
            pressed(&cmd.buttons, BUTTON_PRONE, msec, 8.0f, 1.5f);
            pressed(&cmd.buttons, BUTTON_COVER, msec, 3.0f, 0.2f);
            pressed(&cmd.buttons, BUTTON_COVER_DASH, msec, 4.0f, 0.2f);
            pressed(&cmd.buttons, BUTTON_COVER_CORNER, msec, 4.0f, 0.3f);
            pressed(&cmd.buttons, BUTTON_COVER_EXIT, msec, 5.0f, 0.2f);
            pressed(&cmd.buttons, BUTTON_NIGHTVISION, msec, 10.0f, 0.2f);
            pressed(&cmd.buttons, BUTTON_IN_MENU, msec, 15.0f, 0.5f);
            if (Chance((float)msec / 3000.0f))
                cmd.weapon = (int16_t)(Chance(0.1f) ? 0 : guns[(size_t)Random(0.0f, 3.99f)]);
            cmd.offHandIndex = (int16_t)offhand;
            cmd.meleeChargeYaw = Chance(0.5f) ? Random(-180.0f, 180.0f) : 0.0f;
            cmd.meleeChargeDist = (uint8_t)(Chance(0.5f) ? Random(0.0f, 255.0f) : 0.0f);

            // What the server does between two commands
            ps.damageCount = Chance((float)msec / 2000.0f) ? (int32_t)Random(1.0f, 60.0f) : 0;
            if (ps.damageCount)
            {
                ++ps.damageEvent;
                ps.damageYaw = (int32_t)Random(0.0f, 255.0f);
                ps.damageTimer = ps.damageDuration = (int32_t)Random(0.0f, 500.0f);
                ps.flinchYawAnim = (int32_t)Random(0.0f, 3.99f);
                ps.velocity[0] += Random(-200.0f, 200.0f);
                ps.velocity[1] += Random(-200.0f, 200.0f);
                if (Chance(0.5f))
                {
                    ps.pm_flags |= PMF_TIME_KNOCKBACK;
                    ps.pm_time = (int32_t)Random(50.0f, 200.0f);
                }
            }
            if (Chance((float)msec / 6000.0f))
                ps.pm_flags ^= PMF_SHELLSHOCKED;
            if (Chance((float)msec / 8000.0f))
                ps.weapFlags ^= PWF_DISABLE_WEAPONS;
            if (Chance((float)msec / 8000.0f))
                ps.moveSpeedScaleMultiplier = Random(0.5f, 1.5f);
            if (Chance((float)msec / 5000.0f))
                ps.weaponFireType[ps.weapon] = (uint8_t)Random(0.0f, 5.99f);
            if (Chance((float)msec / 5000.0f))
                ps.ammo[BG_GetWeaponDef((uint32_t)ps.weapon)->iAmmoIndex] += 30;
            player.Move(cmd, msec);
        }
    }
}

// ---- the program ----

static bool SetUp()
{
    s_bgs = std::make_unique<bgs_t>();
    bgs = s_bgs.get();
    std::memset((void *)bgs, 0, sizeof(*bgs));
    bgs->isServer = true;
    bgs->getLocalClientNum = [](const pmove_t *) { return -1; };
    bgs->isInFirstPerson = [](int32_t, int32_t) { return false; };
    bgs->getEntityState = [](int32_t, int32_t) { return &s_entityState; };
    bgs->getEntityOriginAngles = [](int32_t, int32_t, float *, float *) { return false; };
    bgs->findEntityByTargetname = [](int32_t, uint32_t) { return ENTITYNUM_NONE; };
    bgs->getDObj = [](int32_t, int32_t) -> DObj_s * { return nullptr; };
    bgs->weaponChanged = [](playerState_t *, int32_t, int32_t) {};
    bgs->notify = [](int32_t, int32_t, uint32_t, int32_t, ...) {};
    bgs->playSound = [](int32_t, int32_t, const float *, const char *) {};

    BG_RegisterDvars({});
    BG_LoadPlayerTypes();
    BG_LoadDefaultWeaponDef();
    BG_LoadPenetrationDepthTable();
    PmoveHandler handler;
    handler.trace = TraceWorld;
    handler.playerEvent = nullptr;
    BG_SetPmoveHandler(PMOVE_HANDLER_SERVER, handler);

    s_animNames = { "root" };
    BGAnimHooks animHooks;
    animHooks.findAnim = FindAnim;
    animHooks.loadTree = LoadAnimTree;
    animHooks.getAnimInfo = GetAnimInfo;
    BG_SetAnimHooks(animHooks);
    BG_LoadPlayerAnims();
    const animScriptData_t &data = bgs->animScriptData;
    printf("animation script: %d animations, %d items, %d player animation types; not animations:", data.numAnimations,
        data.numScriptItems, BG_GetNumPlayerAnimTypes());
    for (const std::string &name : s_animNodes)
        printf(" %s", name.c_str());
    printf("\n");
    return data.numAnimations > 1 && data.numScriptItems > 0;
}

static int RunChecks(const std::vector<const char *> &maps)
{
    DBHooks dbHooks;
    dbHooks.basePath = [] { return s_gameFolder; };
    DB_SetHooks(dbHooks);
    CMHooks cmHooks;
    cmHooks.error = [](const char *text) { throw std::runtime_error(text); };
    CM_SetHooks(cmHooks);
    BGHooks bgHooks;
    bgHooks.error = [](const char *text) { throw std::runtime_error(text); };
    bgHooks.print = [](int32_t, const char *text) { printf("  game: %s", text); };
    BG_SetHooks(bgHooks);
    int32_t failed = 0;
    try
    {
        const XZoneInfo configuration[] = { { "configuration_mp", 0, 0 } };
        DB_LoadXAssets(configuration, 1, false);
        DB_SyncXAssets();
        const XZoneInfo code[] = { { "code_post_gfx_mp", 0, 0 } };
        DB_LoadXAssets(code, 1, true);
        DB_SyncXAssets();
        const XZoneInfo common[] = { { "common_mp", 17, 0 }, { "ui_mp", 34, 0 } };
        DB_LoadXAssets(common, 2, true);
        DB_SyncXAssets();
        failed += !SetUp();
        s_recorder.every = s_recordEvery;
        if (s_recordName)
            s_recorder.Open(s_recordName);
        for (size_t i = 0; i < maps.size(); ++i)
        {
            failed += !CheckMap(maps[i]);
            // On the last map: the weapon table keeps pointers into the zones
            if (i + 1 == maps.size())
                failed += !CheckWeapons();
            if (s_recorder.file)
            {
                RunWeaponSteps();
                RunChaos();
            }
            CM_Shutdown();
        }
    }
    catch (const std::exception &error)
    {
        printf("FAIL: %s\n", error.what());
        ++failed;
    }
    if (s_recorder.file)
        fclose(s_recorder.file);
    BG_ShutdownWeapons();
    DB_ShutdownXAssets();
    printf("%s: %d parts failed, %d maps\n", failed ? "FAIL" : "OK", failed, (int32_t)maps.size());
    return failed ? 1 : 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    using namespace qos;
    if (argc < 2)
    {
        printf("suqos_pmovecheck <game folder> [-trace <what>] [-record <file> <every>] [-only <what>] [map]...\n");
        return 2;
    }
    s_gameFolder = argv[1];
    std::vector<const char *> maps;
    for (int i = 2; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "-trace") && i + 1 < argc)
            s_traceName = argv[++i];
        else if (!std::strcmp(argv[i], "-record") && i + 2 < argc)
        {
            s_recordName = argv[++i];
            s_recordEvery = std::max(1, std::atoi(argv[++i]));
        }
        else if (!std::strcmp(argv[i], "-only") && i + 1 < argc)
            s_recordOnly = argv[++i];
        else
            maps.push_back(argv[i]);
    }
    if (maps.empty())
        maps.assign(std::begin(s_allMaps), std::end(s_allMaps));
    return RunChecks(maps);
}
