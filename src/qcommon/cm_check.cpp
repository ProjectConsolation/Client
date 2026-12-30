// suqos_cmcheck: loads the multiplayer maps without a window and proves the collision code against them.
//   suqos_cmcheck <game folder> [map]...
// Built from the zone loader without zone_check.cpp, and the cm_ files of this folder.
// The world is compared with a reference: a second walk through the tree in this file lists the leafs on the way, and
// everything in them is tested, after no more than a simple test of the bounds. Lines are also calculated by code that
// the traces do not use.

#include "cm_local.h"
#include "cm_world.h"

#include "database/zone/zone_file.h"
#include "database/zone/zone_registry.h"

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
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

// The loaders register their dump functions here; this program has no use for them.
void DB_SetDumpFunction(XAssetType, DumpFn)
{
}

static const char *const s_allMaps[] = {
    "mp_MiamiConcourse", "mp_barge", "mp_constructionsite", "mp_docks", "mp_ecohotel", "mp_embassy",
    "mp_facility", "mp_italia", "mp_rooftop", "mp_sauna", "mp_sciencecenter", "mp_siena",
};

// The player's box, jb_mp_s 0x10571934 and 0x10571940.
static const float s_playerMins[3] = { -15.0f, -15.0f, 0.0f };
static const float s_playerMaxs[3] = { 15.0f, 15.0f, 70.0f };
static const float s_zero[3]{};

static const char *s_gameFolder;

struct Vec
{
    float v[3];
};

// ---- results ----

// Counts one kind of test and prints the first failures.
struct Check
{
    const char *name;
    double allowedRate; // of failures, for tests where a line along an edge can go either way
    int32_t tests = 0;
    int32_t failures = 0;

    bool Fail()
    {
        ++failures;
        if (failures == 6)
            printf("    %s: more failures are not printed\n", name);
        return failures <= 5;
    }

    void FailTrace(const char *what, const float *start, const float *end, bool isBox, double expected, double got)
    {
        if (Fail())
            printf("    %s: %s, %s (%.3f %.3f %.3f) to (%.3f %.3f %.3f): expected %.6f, got %.6f\n", name, what,
                isBox ? "box" : "line", start[0], start[1], start[2], end[0], end[1], end[2], expected, got);
    }

    bool Report() const
    {
        const bool ok = failures <= tests * allowedRate;
        printf("  %s %-28s %7d tests, %d failures\n", ok ? "OK  " : "FAIL", name, tests, failures);
        return ok;
    }
};

// ---- random traces ----

static uint32_t s_random;

static float Random(float low, float high)
{
    s_random ^= s_random << 13;
    s_random ^= s_random >> 17;
    s_random ^= s_random << 5;
    return low + (high - low) * (float)((double)s_random / 4294967296.0);
}

static std::vector<Vec> s_spawns;

// Half of them near spawn points, where the map is, the others anywhere.
static Vec RandomPoint()
{
    Vec point;
    if (!s_spawns.empty() && Random(0.0f, 1.0f) < 0.5f)
    {
        const Vec &spawn = s_spawns[(size_t)Random(0.0f, (float)s_spawns.size() - 0.01f)];
        point.v[0] = spawn.v[0] + Random(-600.0f, 600.0f);
        point.v[1] = spawn.v[1] + Random(-600.0f, 600.0f);
        point.v[2] = spawn.v[2] + Random(-100.0f, 200.0f);
        return point;
    }
    for (int32_t i = 0; i < 3; ++i)
        point.v[i] = Random(cm->cmodels[0].mins[i], cm->cmodels[0].maxs[i]);
    return point;
}

static Vec RandomEnd(const Vec &start)
{
    if (Random(0.0f, 1.0f) < 0.2f)
        return RandomPoint();
    Vec end;
    for (int32_t i = 0; i < 3; ++i)
        end.v[i] = start.v[i] + Random(-400.0f, 400.0f);
    if (Random(0.0f, 1.0f) < 0.2f) // walking
        end.v[2] = start.v[2];
    return end;
}

static uint32_t RandomMask()
{
    static const uint32_t masks[] = { MASK_PLAYERSOLID, MASK_SHOT, MASK_COVER, CONTENTS_SOLID, 0x810411, 0xFFFFFFFF };
    return masks[(size_t)Random(0.0f, 5.99f)];
}

// ---- the reference ----

static float Length(const float *start, const float *end)
{
    float delta[3];
    CM_Sub(end, start, delta);
    return sqrtf(CM_LengthSq(delta));
}

struct LeafContents
{
    std::vector<uint16_t> brushes;
    std::vector<CollisionAabbTree> trees; // the lowest ones, with the material of the highest one above them
};
static std::vector<LeafContents> s_leafContents;

static void CollectBrushes(const cLeafBrushNode_t *node, std::set<uint16_t> *brushes)
{
    if (node->leafBrushCount > 0)
    {
        brushes->insert(node->data.leaf.brushes, node->data.leaf.brushes + node->leafBrushCount);
        return;
    }
    if (node->leafBrushCount)
        CollectBrushes(node + 1, brushes);
    for (const uint16_t offset : node->data.children.childOffset)
    {
        if (offset)
            CollectBrushes(node + offset, brushes);
    }
}

// By partition and material.
using PartitionMap = std::map<std::pair<int32_t, uint16_t>, CollisionAabbTree>;

static void CollectPartitions(const CollisionAabbTree &tree, uint16_t material, PartitionMap *partitions)
{
    if (!tree.childCount)
    {
        CollisionAabbTree lowest = tree;
        lowest.materialIndex = material;
        partitions->insert({ { tree.u.partitionIndex, material }, lowest });
        return;
    }
    for (int32_t i = 0; i < tree.childCount; ++i)
        CollectPartitions(cm->aabbTrees[tree.u.firstChildIndex + i], material, partitions);
}

constexpr float FAR_AWAY = 1000000.0f;

static LeafContents GetLeafContents(const cLeaf_t &leaf)
{
    std::set<uint16_t> brushes;
    PartitionMap partitions;
    if (leaf.leafBrushNode)
        CollectBrushes(&cm->leafbrushNodes[leaf.leafBrushNode], &brushes);
    for (int32_t i = 0; i < leaf.collAabbCount; ++i)
    {
        const CollisionAabbTree &tree = cm->aabbTrees[leaf.firstCollAabbIndex + i];
        CollectPartitions(tree, tree.materialIndex, &partitions);
    }
    LeafContents contents;
    contents.brushes.assign(brushes.begin(), brushes.end());
    for (const auto &partition : partitions)
        contents.trees.push_back(partition.second);
    return contents;
}

// The map with only one leaf, which has the given contents.
struct FlatMap
{
    clipMap_t map;
    cplane_s plane;
    cNode_t node;
    cLeaf_t leaf;
    cLeafBrushNode_t brushNode;
};

static void MakeFlatMap(FlatMap *flat, LeafContents *contents, std::vector<CollisionAabbTree> *trees)
{
    if (contents->brushes.size() > INT16_MAX || trees->size() > UINT16_MAX)
        Zone_Error("too much for one leaf");
    flat->plane = {};
    flat->plane.normal[0] = 1.0f;
    flat->plane.dist = -FAR_AWAY;
    flat->node.plane = &flat->plane;
    flat->node.children[0] = flat->node.children[1] = -1;
    flat->leaf = {};
    flat->leaf.collAabbCount = (uint16_t)trees->size();
    flat->leaf.brushContents = contents->brushes.empty() ? 0 : -1;
    flat->leaf.terrainContents = -1;
    for (int32_t i = 0; i < 3; ++i)
    {
        flat->leaf.mins[i] = -FAR_AWAY;
        flat->leaf.maxs[i] = FAR_AWAY;
    }
    flat->brushNode = {};
    flat->brushNode.contents = -1;
    flat->brushNode.leafBrushCount = (int16_t)contents->brushes.size();
    flat->brushNode.data.leaf.brushes = contents->brushes.data();
    flat->map = *cm;
    flat->map.nodes = &flat->node;
    flat->map.leafs = &flat->leaf;
    flat->map.leafbrushNodes = &flat->brushNode;
    flat->map.aabbTrees = trees->data();
}

// Everything the leafs of the tree have. The leafs after them belong to the sub models.
static LeafContents s_worldContents;

static void PrepareReference()
{
    s_leafContents.assign(cm->numLeafs, {});
    std::set<uint16_t> brushes;
    PartitionMap partitions;
    for (uint32_t i = 0; i < cm->numNodes; ++i)
    {
        for (const int16_t child : cm->nodes[i].children)
        {
            if (child >= 0)
                continue;
            LeafContents &contents = s_leafContents[-1 - child];
            contents = GetLeafContents(cm->leafs[-1 - child]);
            brushes.insert(contents.brushes.begin(), contents.brushes.end());
            for (const CollisionAabbTree &tree : contents.trees)
                partitions.insert({ { tree.u.partitionIndex, tree.materialIndex }, tree });
        }
    }
    s_worldContents = {};
    s_worldContents.brushes.assign(brushes.begin(), brushes.end());
    for (const auto &partition : partitions)
        s_worldContents.trees.push_back(partition.second);
}

struct LeafVisit
{
    int32_t leaf;
    double enter; // the fraction where the box can first touch it
};

struct Box
{
    double size[3];
    double length; // of size
};

// The leafs that a box touches on its way, with the 0.125 a trace keeps from things. Without looking at any hit.
static void ListLeafs_r(int32_t num, const double *from, const double *to, double enter, double leave, const Box &box,
    std::vector<LeafVisit> *visits)
{
    if (num < 0)
    {
        visits->push_back({ -1 - num, enter });
        return;
    }
    const cplane_s &plane = *cm->nodes[num].plane;
    const double offset = (plane.type < 3 ? box.size[plane.type] : box.length) + 0.125;
    double t1 = -(double)plane.dist;
    double t2 = -(double)plane.dist;
    for (int32_t i = 0; i < 3; ++i)
    {
        t1 += plane.normal[i] * from[i];
        t2 += plane.normal[i] * to[i];
    }
    // The part of the way on each side: distance > -offset in front, distance < offset behind.
    for (int32_t side = 0; side < 2; ++side)
    {
        const double d1 = side ? offset - t1 : t1 + offset;
        const double d2 = side ? offset - t2 : t2 + offset;
        if (d1 <= 0.0 && d2 <= 0.0)
            continue;
        const double first = d1 < 0.0 ? d1 / (d1 - d2) : 0.0;
        const double last = d2 < 0.0 ? d1 / (d1 - d2) : 1.0;
        double a[3];
        double b[3];
        for (int32_t i = 0; i < 3; ++i)
        {
            a[i] = from[i] + (to[i] - from[i]) * first;
            b[i] = from[i] + (to[i] - from[i]) * last;
        }
        ListLeafs_r(cm->nodes[num].children[side], a, b, enter + (leave - enter) * first,
            enter + (leave - enter) * last, box, visits);
    }
}

// In the order in which they are reached.
static std::vector<LeafVisit> ListLeafs(const float *start, const float *end, const float *mins, const float *maxs)
{
    double from[3];
    double to[3];
    Box box;
    for (int32_t i = 0; i < 3; ++i)
    {
        const double middle = ((double)mins[i] + maxs[i]) * 0.5;
        box.size[i] = maxs[i] - middle;
        from[i] = start[i] + middle;
        to[i] = end[i] + middle;
    }
    box.length = std::sqrt(box.size[0] * box.size[0] + box.size[1] * box.size[1] + box.size[2] * box.size[2]);
    std::vector<LeafVisit> visits;
    ListLeafs_r(0, from, to, 0.0, 1.0, box, &visits);
    std::stable_sort(visits.begin(), visits.end(),
        [](const LeafVisit &a, const LeafVisit &b) { return a.enter < b.enter; });
    return visits;
}

static trace_t TraceWorld(const float *start, const float *end, const float *mins, const float *maxs, uint32_t mask)
{
    trace_t trace;
    CM_BoxTrace(&trace, start, end, mins, maxs, 0, mask);
    return trace;
}

static void TraceContents(LeafContents *contents, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t mask, trace_t *trace)
{
    // The bounds of a partition count without the 0.125 (0x103E6780): what a box would only come near to is not hit.
    // The trees that are left get endless bounds, so the tests of the traces for them do nothing here.
    std::vector<CollisionAabbTree> trees;
    for (const CollisionAabbTree &tree : contents->trees)
    {
        bool touches = true;
        for (int32_t i = 0; i < 3; ++i)
        {
            const double low = std::fmin(start[i], end[i]) + (double)mins[i];
            const double high = std::fmax(start[i], end[i]) + (double)maxs[i];
            touches = touches && low <= (double)tree.origin[i] + tree.halfSize[i]
                && high >= (double)tree.origin[i] - tree.halfSize[i];
        }
        if (!touches)
            continue;
        trees.push_back(tree);
        for (int32_t i = 0; i < 3; ++i)
        {
            trees.back().origin[i] = 0.0f;
            trees.back().halfSize[i] = FAR_AWAY;
        }
    }
    FlatMap flat;
    MakeFlatMap(&flat, contents, &trees);
    clipMap_t *world = cm;
    cm = &flat.map;
    CM_Trace(trace, start, end, mins, maxs, 0, mask);
    cm = world;
}

// A trace does not enter a leaf behind the nearest hit so far, though a thing in it can reach out of the leaf and be
// nearer (jb_mp_s 0x103EA5A1). How often it finds that out depends on the way through the tree, so there are two
// results: with all leafs on the way, and with those only that are reached before the nearest hit.
struct Reference
{
    trace_t allLeafs;
    trace_t untilHit;
};

static Reference TraceReference(const float *start, const float *end, const float *mins, const float *maxs,
    uint32_t mask)
{
    Reference reference{};
    reference.allLeafs.fraction = reference.untilHit.fraction = 1.0f;
    for (const LeafVisit &visit : ListLeafs(start, end, mins, maxs))
    {
        LeafContents *contents = &s_leafContents[visit.leaf];
        TraceContents(contents, start, end, mins, maxs, mask, &reference.allLeafs);
        if (visit.enter < reference.untilHit.fraction)
            TraceContents(contents, start, end, mins, maxs, mask, &reference.untilHit);
    }
    return reference;
}

// ---- lines, calculated again ----

static double Dot(const float *a, const double *b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// Where the line enters the brush, less the distance a trace keeps, or 1. The planes are moved out by grow.
static double LineThroughBrush(const cbrush_t &brush, const double *start, const double *end, double grow,
    bool *startsInside)
{
    double enter = -1.0;
    double leave = 1.0;
    bool inside = true;
    const auto clip = [&](double d1, double d2) {
        d1 -= grow;
        d2 -= grow;
        if (d1 > 0.0)
        {
            inside = false;
            if (d2 >= (d1 < 0.125 ? d1 : 0.125))
                return false;
            enter = std::fmax(enter, std::fmax(0.0, (d1 - 0.125) / (d1 - d2)));
        }
        else if (d2 > 0.0)
        {
            leave = std::fmin(leave, d1 / (d1 - d2));
        }
        return enter < leave;
    };
    for (int32_t i = 0; i < 3; ++i)
    {
        if (!clip(brush.mins[i] - start[i], brush.mins[i] - end[i])
            || !clip(start[i] - brush.maxs[i], end[i] - brush.maxs[i]))
            return 1.0;
    }
    for (uint32_t i = 0; i < brush.numsides; ++i)
    {
        const cplane_s &plane = *brush.sides[i].plane;
        if (!clip(Dot(plane.normal, start) - plane.dist, Dot(plane.normal, end) - plane.dist))
            return 1.0;
    }
    if (inside)
    {
        *startsInside = true;
        return 1.0;
    }
    return enter;
}

// Where the line goes through the front of the triangle, or 1. The edges are moved out by grow, a part of the size.
static double LineThroughTriangle(const uint16_t *indices, const double *start, const double *end, double grow)
{
    double e1[3];
    double e2[3];
    double from[3];
    double dir[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        const double v0 = cm->verts[indices[0]][i];
        e1[i] = cm->verts[indices[1]][i] - v0;
        e2[i] = cm->verts[indices[2]][i] - v0;
        from[i] = start[i] - v0;
        dir[i] = end[i] - start[i];
    }
    const auto cross = [](const double *a, const double *b, double *out) {
        out[0] = a[1] * b[2] - a[2] * b[1];
        out[1] = a[2] * b[0] - a[0] * b[2];
        out[2] = a[0] * b[1] - a[1] * b[0];
    };
    const auto dot = [](const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    double normal[3];
    cross(e2, e1, normal); // the front of a clockwise triangle
    const double along = dot(dir, normal);
    if (along >= 0.0)
        return 1.0;
    const double t = -dot(from, normal) / along;
    if (t < 0.0 || t >= 1.0)
        return 1.0;
    double hit[3];
    double side[3];
    for (int32_t i = 0; i < 3; ++i)
        hit[i] = from[i] + dir[i] * t;
    const double areaSq = dot(normal, normal);
    cross(e2, hit, side);
    const double u = dot(side, normal) / areaSq;
    cross(hit, e1, side);
    const double v = dot(side, normal) / areaSq;
    return u >= -grow && v >= -grow && u + v <= 1.0 + grow ? t : 1.0;
}

static double LineThroughLeaf(const LeafContents &contents, const float *from, const float *to, uint32_t mask,
    double grow, bool *startsInside)
{
    const double start[3] = { from[0], from[1], from[2] };
    const double end[3] = { to[0], to[1], to[2] };
    double nearest = 1.0;
    for (const uint16_t number : contents.brushes)
    {
        const cbrush_t &brush = cm->brushes[number];
        if ((uint32_t)brush.contents & mask)
            nearest = std::fmin(nearest, LineThroughBrush(brush, start, end, grow * 10.0, startsInside));
    }
    for (const CollisionAabbTree &tree : contents.trees)
    {
        if (!((uint32_t)cm->materials[tree.materialIndex].contentFlags & mask))
            continue;
        const CollisionPartition &partition = cm->partitions[tree.u.partitionIndex];
        for (int32_t i = 0; i < partition.triCount; ++i)
        {
            const uint16_t *indices = &cm->triIndices[3 * (partition.firstTri + i)];
            nearest = std::fmin(nearest, LineThroughTriangle(indices, start, end, grow));
        }
    }
    return nearest;
}

// ---- the checks ----

static bool CheckFlags()
{
    Check check{ "material flags", 0.0 };
    uint32_t knownSurface = SURF_TYPE_MASK;
    uint32_t knownContents = CONTENTS_SOLID | CONTENTS_NONCOLLIDING | CONTENTS_TRANSLUCENT;
    for (const infoParm_t &parm : infoParms)
    {
        knownSurface |= parm.surfaceFlags;
        knownContents |= parm.contents;
    }
    for (uint32_t i = 0; i < cm->numMaterials; ++i)
    {
        const dmaterial_t &material = cm->materials[i];
        ++check.tests;
        const uint32_t surface = (uint32_t)material.surfaceFlags;
        const uint32_t contents = (uint32_t)material.contentFlags;
        if (((surface & ~knownSurface) || (contents & ~knownContents) || SURF_TYPEINDEX(surface) >= SURF_TYPE_COUNT)
            && check.Fail())
            printf("    material \"%.64s\": surface 0x%X contents 0x%X\n", material.material, surface, contents);
    }
    return check.Report();
}

// The value of a key in one entity of the map's entity string, or an empty string.
static std::string EntityValue(const std::string &entity, const char *key)
{
    const std::string quoted = std::string("\"") + key + "\" \"";
    const size_t start = entity.find(quoted);
    if (start == std::string::npos)
        return "";
    const size_t value = start + quoted.size();
    return entity.substr(value, entity.find('"', value) - value);
}

// What the script function placeSpawnPoint does, jb_mp_s 0x1019B680, with the map alone.
static bool CheckSpawns()
{
    Check check{ "spawn points", 0.0 };
    s_spawns.clear();
    const std::string text = CM_EntityString();
    for (size_t open = text.find('{'); open != std::string::npos; open = text.find('{', open + 1))
    {
        const std::string entity = text.substr(open, text.find('}', open) - open);
        const std::string classname = EntityValue(entity, "classname");
        if (classname.compare(0, 3, "mp_") || classname.find("_spawn") == std::string::npos)
            continue;
        Vec origin;
        if (sscanf_s(EntityValue(entity, "origin").c_str(), "%f %f %f", &origin.v[0], &origin.v[1], &origin.v[2]) != 3)
            continue;
        s_spawns.push_back(origin);
        ++check.tests;
        float place[3];
        float end[3];
        CM_Copy(origin.v, place);
        CM_Copy(origin.v, end);
        end[2] = place[2] + 128.0f;
        trace_t trace = TraceWorld(place, end, s_playerMins, s_playerMaxs, MASK_PLAYERSOLID);
        place[2] += (end[2] - place[2]) * trace.fraction;
        end[2] = place[2] - 262144.0f;
        trace = TraceWorld(place, end, s_playerMins, s_playerMaxs, MASK_PLAYERSOLID);
        const bool hasGround = trace.fraction < 1.0f;
        const bool isWalkable = trace.walkable;
        place[2] += (end[2] - place[2]) * trace.fraction;
        trace = TraceWorld(place, place, s_playerMins, s_playerMaxs, MASK_PLAYERSOLID);
        const char *problem = nullptr;
        if (!hasGround)
            problem = "no ground below";
        else if (trace.startsolid)
            problem = "in solid";
        else if (!isWalkable)
            problem = "the ground is too steep";
        else if (fabsf(place[2] - origin.v[2]) > 128.0f)
            problem = "the ground is far away";
        if (problem && check.Fail())
            printf("    %s at (%g %g %g), placed at z %g: %s\n", classname.c_str(), origin.v[0], origin.v[1],
                origin.v[2], place[2], problem);
    }
    if (!check.tests && check.Fail())
        printf("    the map has no spawn points\n");
    return check.Report();
}

// The leafs that the bounds of the box touch, one unit wider as in 0x103EA110.
static void ListTouchedLeafs_r(int32_t num, const double *middle, const double *size, std::vector<int32_t> *leafs)
{
    if (num < 0)
    {
        leafs->push_back(-1 - num);
        return;
    }
    const cplane_s &plane = *cm->nodes[num].plane;
    double distance = -(double)plane.dist;
    double reach = 0.0;
    for (int32_t i = 0; i < 3; ++i)
    {
        distance += plane.normal[i] * middle[i];
        reach += std::fabs(plane.normal[i]) * size[i];
    }
    if (distance + reach >= 0.0)
        ListTouchedLeafs_r(cm->nodes[num].children[0], middle, size, leafs);
    if (distance - reach < 0.0)
        ListTouchedLeafs_r(cm->nodes[num].children[1], middle, size, leafs);
}

static bool IsInSolidReference(const float *position, const float *mins, const float *maxs, uint32_t mask)
{
    double middle[3];
    double size[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        const double offset = ((double)mins[i] + maxs[i]) * 0.5;
        middle[i] = position[i] + offset;
        size[i] = maxs[i] - offset + 1.0;
    }
    std::vector<int32_t> leafs;
    ListTouchedLeafs_r(0, middle, size, &leafs);
    trace_t trace{};
    trace.fraction = 1.0f;
    for (const int32_t leaf : leafs)
        TraceContents(&s_leafContents[leaf], position, position, mins, maxs, mask, &trace);
    return trace.allsolid;
}

static bool CheckAgainstReference()
{
    constexpr int32_t TRACES = 3000;
    constexpr float SLACK = 0.01f; // units
    Check moves{ "traces against reference", 0.0 };
    Check positions{ "position tests", 0.0 };
    int32_t cutTraces = 0;
    int32_t missingTraces = 0;
    for (int32_t i = 0; i < TRACES; ++i)
    {
        const Vec start = RandomPoint();
        const Vec end = RandomEnd(start);
        const uint32_t mask = RandomMask();
        const bool isBox = i & 1;
        const float *mins = isBox ? s_playerMins : s_zero;
        const float *maxs = isBox ? s_playerMaxs : s_zero;
        const float slack = SLACK / Length(start.v, end.v);
        const trace_t trace = TraceWorld(start.v, end.v, mins, maxs, mask);
        const Reference reference = TraceReference(start.v, end.v, mins, maxs, mask);
        ++moves.tests;
        const float low = reference.allLeafs.fraction;
        const float high = reference.untilHit.fraction;
        cutTraces += high - low > slack;
        if (trace.fraction < low - slack || trace.fraction > high + slack)
            moves.FailTrace("fraction", start.v, end.v, isBox, low, trace.fraction);
        // After a hit at 0 nothing else is looked at (0x103EA090), also not whether it is all in solid.
        else if (trace.fraction != 0.0f && trace.allsolid != reference.allLeafs.allsolid)
            moves.FailTrace("allsolid", start.v, end.v, isBox, reference.allLeafs.allsolid, trace.allsolid);

        trace_t everything{};
        everything.fraction = 1.0f;
        TraceContents(&s_worldContents, start.v, end.v, mins, maxs, mask, &everything);
        missingTraces += everything.fraction < low - slack;
        if (!isBox)
            continue;
        ++positions.tests;
        const bool inSolid = TraceWorld(start.v, start.v, mins, maxs, mask).allsolid;
        const bool expected = IsInSolidReference(start.v, mins, maxs, mask);
        if (inSolid != expected)
            positions.FailTrace("allsolid", start.v, start.v, true, expected, inSolid);
    }
    const bool ok = moves.Report();
    printf("       %d of them can differ by the order of the leafs, %d pass a surface that its leaf does not list\n",
        cutTraces, missingTraces);
    return positions.Report() && ok;
}

static bool CheckLines()
{
    constexpr int32_t TRACES = 3000;
    Check check{ "lines, calculated again", 0.0 };
    for (int32_t i = 0; i < TRACES; ++i)
    {
        const Vec start = RandomPoint();
        const Vec end = RandomEnd(start);
        const uint32_t mask = RandomMask();
        const trace_t trace = TraceWorld(start.v, end.v, s_zero, s_zero, mask);
        // A line along an edge may hit or miss: the result must be between those with a bit more and a bit less.
        constexpr double GROW = 0.001;
        bool insideMore = false;
        bool insideLess = false;
        double low = 1.0;
        double high = 1.0;
        for (const LeafVisit &visit : ListLeafs(start.v, end.v, s_zero, s_zero))
        {
            const LeafContents &contents = s_leafContents[visit.leaf];
            low = std::fmin(low, LineThroughLeaf(contents, start.v, end.v, mask, GROW, &insideMore));
            if (visit.enter < high)
                high = std::fmin(high, LineThroughLeaf(contents, start.v, end.v, mask, -GROW, &insideLess));
        }
        const double slack = 0.05 / Length(start.v, end.v);
        ++check.tests;
        if (insideMore || insideLess)
        {
            // Something can be hit before the brush it starts in is looked at; only then is it not startsolid.
            if (insideLess && !trace.startsolid && trace.fraction > low + slack)
                check.FailTrace("startsolid", start.v, end.v, false, 1.0, 0.0);
            continue;
        }
        if (trace.fraction < low - slack || trace.fraction > high + slack)
            check.FailTrace("fraction", start.v, end.v, false, high, trace.fraction);
    }
    return check.Report();
}

static bool CheckSight()
{
    constexpr int32_t TRACES = 20000;
    Check check{ "sight against full traces", 0.0 };
    for (int32_t i = 0; i < TRACES; ++i)
    {
        const Vec start = RandomPoint();
        const Vec end = RandomEnd(start);
        const uint32_t mask = RandomMask();
        const bool isBox = i & 1;
        const float *mins = isBox ? s_playerMins : s_zero;
        const float *maxs = isBox ? s_playerMaxs : s_zero;
        const trace_t trace = TraceWorld(start.v, end.v, mins, maxs, mask);
        const bool isBlocked = trace.fraction < 1.0f || trace.startsolid;
        const int32_t hitNum = CM_BoxSightTrace(0, start.v, end.v, mins, maxs, 0, mask);
        ++check.tests;
        if (hitNum && !isBlocked)
        {
            check.FailTrace("only the sight trace is blocked", start.v, end.v, isBox, 0.0, trace.fraction);
        }
        else if (!hitNum && isBlocked)
        {
            // A full trace stops 0.125 before a brush, a sight trace only in it. A bigger box must be blocked then.
            float bigMins[3];
            float bigMaxs[3];
            for (int32_t k = 0; k < 3; ++k)
            {
                bigMins[k] = mins[k] - 0.25f;
                bigMaxs[k] = maxs[k] + 0.25f;
            }
            if (!CM_BoxSightTrace(0, start.v, end.v, bigMins, bigMaxs, 0, mask))
                check.FailTrace("only the full trace is blocked", start.v, end.v, isBox, 1.0, trace.fraction);
        }
        if (hitNum && !CM_BoxSightTrace(hitNum, start.v, end.v, mins, maxs, 0, mask))
            check.FailTrace("clear with the old hit number", start.v, end.v, isBox, 0.0, 1.0);
    }
    return check.Report();
}

static bool CheckSplit()
{
    constexpr int32_t TRACES = 20000;
    // From far away a sphere passes a vertex that it only grazes, but one that starts as near to it is stopped
    // (0x103E4910: a hit needs a discriminant of 0.005 * b * b, except within the 0.125). The failures on the stock maps
    // are such vertices.
    Check check{ "split traces", 0.0002 };
    for (int32_t i = 0; i < TRACES; ++i)
    {
        const Vec start = RandomPoint();
        const Vec end = RandomEnd(start);
        const uint32_t mask = RandomMask();
        const bool isBox = i & 1;
        const float *mins = isBox ? s_playerMins : s_zero;
        const float *maxs = isBox ? s_playerMaxs : s_zero;
        const float middle = Random(0.1f, 0.9f);
        float mid[3];
        CM_Lerp(start.v, end.v, middle, mid, 3);
        const trace_t whole = TraceWorld(start.v, end.v, mins, maxs, mask);
        // whole.startsolid is not enough: a triangle that is hit later sets it back to false (0x103E6037).
        if (whole.startsolid || TraceWorld(start.v, start.v, mins, maxs, mask).allsolid)
            continue;
        ++check.tests;
        trace_t part = TraceWorld(start.v, mid, mins, maxs, mask);
        float fraction = part.fraction * middle;
        if (part.fraction == 1.0f)
        {
            part = TraceWorld(mid, end.v, mins, maxs, mask);
            fraction = middle + part.fraction * (1.0f - middle);
        }
        // The distance kept from a surface is along its normal, so it is longer along a line that is nearly parallel.
        float delta[3];
        CM_Sub(end.v, start.v, delta);
        const float length = Length(start.v, end.v);
        const trace_t &hit = whole.fraction < 1.0f ? whole : part;
        const float slope = fabsf(CM_Dot(delta, hit.normal)) / length;
        const float allowed = 0.3f / (slope > 0.05f ? slope : 0.05f);
        if (fabsf(fraction - whole.fraction) * length > allowed)
            check.FailTrace("the parts differ", start.v, end.v, isBox, whole.fraction, fraction);
    }
    return check.Report();
}

// Two capsules of radius 15 whose spheres are 20 above and below the middle: how far they are apart, at the nearest,
// while one goes from start to end.
static double CapsuleDistance(const double *start, const double *end)
{
    constexpr int32_t STEPS = 1000;
    double nearest = 1000.0;
    for (int32_t step = 0; step <= STEPS; ++step)
    {
        const double t = (double)step / STEPS;
        const double x = start[0] + (end[0] - start[0]) * t;
        const double y = start[1] + (end[1] - start[1]) * t;
        const double z = std::fmax(std::fabs(start[2] + (end[2] - start[2]) * t) - 40.0, 0.0);
        nearest = std::fmin(nearest, std::sqrt(x * x + y * y + z * z) - 30.0);
    }
    return nearest;
}

// The box model is a capsule: compared with small steps along the line.
static bool CheckBoxModel()
{
    constexpr int32_t TRACES = 5000;
    constexpr double UNSURE = 0.3;
    Check check{ "box model", 0.0 };
    int32_t blockedBehind = 0;
    for (int32_t i = 0; i < TRACES; ++i)
    {
        const uint32_t model = CM_TempBoxModel(s_playerMins, s_playerMaxs, CONTENTS_BODY);
        Vec start;
        Vec end;
        double from[3];
        double to[3];
        for (int32_t k = 0; k < 3; ++k)
        {
            from[k] = start.v[k] = Random(-120.0f, 120.0f);
            to[k] = end.v[k] = Random(-120.0f, 120.0f);
        }
        const double nearest = CapsuleDistance(from, to);
        trace_t trace;
        CM_BoxTrace(&trace, start.v, end.v, s_playerMins, s_playerMaxs, model, CONTENTS_BODY);
        const bool isHit = trace.fraction < 1.0f || trace.startsolid;
        const bool isSightHit
            = CM_BoxSightTrace(0, start.v, end.v, s_playerMins, s_playerMaxs, model, CONTENTS_BODY) != 0;
        const bool shouldHit = nearest < 0.0;
        ++check.tests;
        if (std::fabs(nearest) <= UNSURE)
            continue;
        if (isHit != shouldHit)
            check.FailTrace("full trace", start.v, end.v, true, shouldHit ? 0.0 : 1.0, trace.fraction);
        if (isSightHit == shouldHit)
            continue;
        // The DLL's sight traces have the distance they keep upside down, b * 0.125 / distance (0x103E747F and
        // 0x103E71FA; the full trace has distance * 0.125 / b). It is far too big, so a capsule behind the end of the
        // line blocks as well. One that is not on the longer line either must not.
        double beyond[3];
        for (int32_t k = 0; k < 3; ++k)
            beyond[k] = to[k] + (to[k] - from[k]) * (300.0 / Length(start.v, end.v));
        if (isSightHit && CapsuleDistance(to, beyond) < UNSURE)
            ++blockedBehind;
        else
            check.FailTrace("sight trace", start.v, end.v, true, shouldHit ? 0.0 : 1.0, isSightHit ? 0.0 : 1.0);
    }
    const bool ok = check.Report();
    printf("       %d sight traces were blocked by the box behind their end, as in the DLL\n", blockedBehind);
    return ok;
}

static bool CheckStaticModels()
{
    constexpr int32_t TRACES = 5000;
    Check check{ "static models", 0.0 };
    for (uint32_t i = 0; i < cm->numStaticModels; ++i)
    {
        const cStaticModel_t &model = cm->staticModelList[i];
        ++check.tests;
        if (model.xmodel->contents && model.absmin[0] >= model.absmax[0] && check.Fail())
            printf("    \"%s\" at (%g %g %g) has contents 0x%X but no bounds\n", model.xmodel->name, model.origin[0],
                model.origin[1], model.origin[2], (uint32_t)model.xmodel->contents);
    }
    for (int32_t i = 0; i < TRACES; ++i)
    {
        const Vec start = RandomPoint();
        const Vec end = RandomEnd(start);
        const uint32_t mask = RandomMask();
        trace_t sectors{};
        trace_t all{};
        sectors.fraction = all.fraction = 1.0f;
        CM_PointTraceStaticModels(&sectors, start.v, end.v, mask);
        TraceExtents extents;
        CM_Copy(start.v, extents.start);
        CM_Copy(end.v, extents.end);
        CM_CalcTraceExtents(&extents);
        for (uint32_t k = 0; k < cm->numStaticModels; ++k)
        {
            const cStaticModel_t &model = cm->staticModelList[k];
            if (((uint32_t)model.xmodel->contents & mask)
                && !CM_TraceBox(&extents, model.absmin, model.absmax, all.fraction))
                CM_TraceStaticModel(&model, &all, start.v, end.v, mask);
        }
        ++check.tests;
        if (sectors.fraction != all.fraction)
            check.FailTrace("fraction", start.v, end.v, false, all.fraction, sectors.fraction);
        else if (CM_PointTraceStaticModelsComplete(start.v, end.v, mask) != (all.fraction == 1.0f))
            check.FailTrace("complete", start.v, end.v, false, all.fraction, sectors.fraction);
    }
    return check.Report();
}

// ---- entities ----

struct TestEntity
{
    Vec origin;
    Vec mins;
    Vec maxs;
    Vec absmin;
    Vec absmax;
    uint32_t contents;
    bool isLinked;
};

constexpr int32_t TEST_ENTITIES = 400;
static TestEntity s_testEntities[TEST_ENTITIES];

static void GetTestEntity(int32_t entnum, CMEntity *entity)
{
    const TestEntity &test = s_testEntities[entnum];
    entity->contents = test.contents;
    entity->mins = test.mins.v;
    entity->maxs = test.maxs.v;
    entity->absmin = test.absmin.v;
    entity->absmax = test.absmax.v;
    entity->origin = test.origin.v;
    entity->angles = s_zero;
    entity->ownerNum = ENTITYNUM_NONE;
}

static void MoveTestEntity(int32_t entnum)
{
    TestEntity &test = s_testEntities[entnum];
    test.origin = RandomPoint();
    const float width = Random(4.0f, 100.0f);
    const float height = Random(2.0f, 3.0f) * width;
    test.contents = Random(0.0f, 1.0f) < 0.5f ? CONTENTS_BODY : CONTENTS_CLIPSHOT;
    for (int32_t i = 0; i < 3; ++i)
    {
        test.mins.v[i] = i == 2 ? 0.0f : -width;
        test.maxs.v[i] = i == 2 ? height : width;
        test.absmin.v[i] = test.origin.v[i] + test.mins.v[i] - 1.0f;
        test.absmax.v[i] = test.origin.v[i] + test.maxs.v[i] + 1.0f;
    }
    CMEntity entity{};
    GetTestEntity(entnum, &entity);
    CM_LinkEntity(entnum, test.absmin.v, test.absmax.v, CM_ClipHandleForEntity(entity));
    test.isLinked = true;
}

static bool CheckEntities()
{
    constexpr int32_t ROUNDS = 5000;
    Check check{ "entities", 0.0 };
    CMEntityHooks hooks;
    hooks.getEntity = GetTestEntity;
    CM_SetEntityHooks(hooks);
    CM_LinkWorld();
    for (int32_t i = 0; i < TEST_ENTITIES; ++i)
        MoveTestEntity(i);
    for (int32_t round = 0; round < ROUNDS; ++round)
    {
        const int32_t changed = (int32_t)Random(0.0f, TEST_ENTITIES - 0.01f);
        if (Random(0.0f, 1.0f) < 0.3f)
        {
            CM_UnlinkEntity(changed);
            s_testEntities[changed].isLinked = false;
        }
        else
        {
            MoveTestEntity(changed);
        }

        const Vec start = RandomPoint();
        const Vec end = RandomEnd(start);
        const uint32_t mask
            = Random(0.0f, 1.0f) < 0.5f ? (uint32_t)CONTENTS_BODY : (uint32_t)(CONTENTS_BODY | CONTENTS_CLIPSHOT);
        moveclip_t move;
        CM_SetupMoveClip(&move, start.v, end.v, s_playerMins, s_playerMaxs, ENTITYNUM_NONE, ENTITYNUM_NONE, mask);
        trace_t sectors{};
        trace_t all{};
        sectors.fraction = all.fraction = 1.0f;
        int32_t allHit = 0;
        CM_ClipMoveToEntities(&move, &sectors);

        pointtrace_t point{};
        CM_Copy(start.v, point.extents.start);
        CM_Copy(end.v, point.extents.end);
        CM_CalcTraceExtents(&point.extents);
        point.contentmask = mask;
        trace_t pointSectors{};
        trace_t pointAll{};
        pointSectors.fraction = pointAll.fraction = 1.0f;
        CM_PointTraceToEntities(&point, &pointSectors);

        Vec mins;
        Vec maxs;
        for (int32_t i = 0; i < 3; ++i)
        {
            mins.v[i] = start.v[i] - 200.0f;
            maxs.v[i] = start.v[i] + 200.0f;
        }
        int32_t found[CM_MAX_ENTITIES];
        const int32_t foundCount = CM_AreaEntities(mins.v, maxs.v, found, CM_MAX_ENTITIES, mask);
        const std::set<int32_t> foundSet(found, found + foundCount);
        std::set<int32_t> expected;
        for (int32_t i = 0; i < TEST_ENTITIES; ++i)
        {
            const TestEntity &test = s_testEntities[i];
            if (!test.isLinked || !(test.contents & mask))
                continue;
            CMEntity entity{};
            GetTestEntity(i, &entity);
            const uint32_t handle = CM_ClipHandleForEntity(entity);
            const float oldFraction = all.fraction;
            CM_TransformedBoxTrace(&all, start.v, end.v, s_playerMins, s_playerMaxs, handle, mask, test.origin.v,
                s_zero);
            if (all.fraction < oldFraction)
                allHit = i;
            CM_TransformedBoxTrace(&pointAll, start.v, end.v, s_zero, s_zero, handle, mask, test.origin.v, s_zero);
            bool touches = true;
            for (int32_t k = 0; k < 3; ++k)
                touches = touches && test.absmin.v[k] <= maxs.v[k] && mins.v[k] <= test.absmax.v[k];
            if (touches)
                expected.insert(i);
        }
        // When the lower sphere of the moving capsule starts above the other capsule and hits its upper sphere, the DLL
        // does not look at the cylinders, which can touch earlier (0x103E9686). It does when there is already a hit
        // before that. So the result depends on the order: the nearer one must come from the entity with that hit.
        const float length = Length(start.v, end.v);
        const bool sectorsNearer = sectors.fraction < all.fraction;
        const trace_t &nearer = sectorsNearer ? sectors : all;
        const trace_t &farther = sectorsNearer ? all : sectors;
        bool isSame = (farther.fraction - nearer.fraction) * length <= 0.01f;
        if (!isSame)
        {
            const TestEntity &test = s_testEntities[sectorsNearer ? sectors.hitId : allHit];
            trace_t alone{};
            alone.fraction = 1.0f;
            trace_t again{};
            again.fraction = farther.fraction;
            for (trace_t *trace : { &alone, &again })
            {
                const uint32_t handle = CM_TempBoxModel(test.mins.v, test.maxs.v, test.contents);
                CM_TransformedBoxTrace(trace, start.v, end.v, s_playerMins, s_playerMaxs, handle, mask, test.origin.v,
                    s_zero);
            }
            isSame = alone.fraction >= farther.fraction && again.fraction == nearer.fraction;
        }
        ++check.tests;
        if (!isSame)
            check.FailTrace("clip move", start.v, end.v, true, all.fraction, sectors.fraction);
        else if (fabsf(pointSectors.fraction - pointAll.fraction) * length > 0.01f)
            check.FailTrace("point trace", start.v, end.v, false, pointAll.fraction, pointSectors.fraction);
        else if ((foundSet != expected || foundCount != (int32_t)expected.size()) && check.Fail())
            printf("    entities near (%g %g %g): expected %d, got %d\n", start.v[0], start.v[1], start.v[2],
                (int32_t)expected.size(), foundCount);
    }
    for (int32_t i = 0; i < TEST_ENTITIES; ++i)
        CM_UnlinkEntity(i);
    int32_t left[CM_MAX_ENTITIES];
    ++check.tests;
    if (CM_AreaEntities(cm->cmodels[0].mins, cm->cmodels[0].maxs, left, CM_MAX_ENTITIES, 0xFFFFFFFF) && check.Fail())
        printf("    entities are left after all were unlinked\n");
    CM_SetEntityHooks({});
    return check.Report();
}

static void MeasureTime()
{
    constexpr int32_t TRACES = 100000;
    std::vector<Vec> points;
    for (int32_t i = 0; i < TRACES; ++i)
    {
        const Vec start = RandomPoint();
        points.push_back(start);
        points.push_back(RandomEnd(start));
    }
    for (const bool isBox : { false, true })
    {
        const float *mins = isBox ? s_playerMins : s_zero;
        const float *maxs = isBox ? s_playerMaxs : s_zero;
        const uint32_t mask = isBox ? MASK_PLAYERSOLID : MASK_SHOT;
        int32_t hits = 0;
        const auto begin = std::chrono::steady_clock::now();
        for (int32_t i = 0; i < TRACES; ++i)
            hits += TraceWorld(points[2 * i].v, points[2 * i + 1].v, mins, maxs, mask).fraction < 1.0f;
        const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - begin;
        printf("  time: %d %s traces in %.1f ms, %d hit\n", TRACES, isBox ? "player" : "line", time.count(), hits);
    }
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
    CM_LinkWorld();
    printf("%s: %u brushes, %d triangles, %u leafs, %u sub models, %u static models\n", map, cm->numBrushes,
        cm->triCount, cm->numLeafs, cm->numSubModels, cm->numStaticModels);
    s_random = 0x51B0D007;
    PrepareReference();
    bool ok = CheckFlags();
    ok = CheckSpawns() && ok;
    ok = CheckAgainstReference() && ok;
    ok = CheckLines() && ok;
    ok = CheckSight() && ok;
    ok = CheckSplit() && ok;
    ok = CheckBoxModel() && ok;
    ok = CheckStaticModels() && ok;
    ok = CheckEntities() && ok;
    MeasureTime();
    CM_Shutdown();
    return ok;
}

static int RunChecks(const std::vector<const char *> &maps)
{
    DBHooks dbHooks;
    dbHooks.basePath = [] { return s_gameFolder; };
    DB_SetHooks(dbHooks);
    CMHooks cmHooks;
    cmHooks.error = [](const char *text) { throw std::runtime_error(text); };
    CM_SetHooks(cmHooks);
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
        for (const char *map : maps)
            failed += !CheckMap(map);
    }
    catch (const std::exception &error)
    {
        printf("FAIL: %s\n", error.what());
        ++failed;
    }
    DB_ShutdownXAssets();
    printf("%s: %d of %d maps failed\n", failed ? "FAIL" : "OK", failed, (int32_t)maps.size());
    return failed ? 1 : 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    using namespace qos;
    if (argc < 2)
    {
        printf("suqos_cmcheck <game folder> [map]...\n");
        return 2;
    }
    s_gameFolder = argv[1];
    std::vector<const char *> maps(argv + 2, argv + argc);
    if (maps.empty())
        maps.assign(std::begin(s_allMaps), std::end(s_allMaps));
    return RunChecks(maps);
}
