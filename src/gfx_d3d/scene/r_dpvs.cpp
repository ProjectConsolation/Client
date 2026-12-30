// What each view can see: cells and portals, the trees of surfaces and static models in the cells, entities.
//
// The DLL gives most of this to worker threads as commands (0x103ABCF0). Here it runs in order on one thread.
// SUQOS: DEVIATION - the results are the same, as each command only sets marks.

#include "r_scene_local.h"

#include <algorithm>
#include <cfloat>

namespace qos
{

constexpr int32_t PORTAL_QUEUE_LIMIT = 256;
constexpr int32_t PORTAL_HULL_POINT_LIMIT = 64;
constexpr int32_t PORTAL_WINDING_LIMIT = 128;
constexpr float PORTAL_PLANE_EPSILON = 0.005f; // 0x10575BE4
constexpr int32_t MAX_WORLD_CELLS = 1024;

typedef float PortalWinding[PORTAL_WINDING_LIMIT][3];

struct GfxHullPoints
{
    float points[PORTAL_HULL_POINT_LIMIT][2];
};

struct PortalHeapNode
{
    GfxPortal *portal;
    float dist;
};

struct DpvsGlob // 0x110572E0
{
    DpvsPlane nearPlane;
    DpvsPlane farPlane;
    bool hasFarPlane;
    bool viewOrgIsDir;
    float viewOrg[4]; // the last one is 0 for a direction
    const GfxMatrix *viewProjection;
    const GfxMatrix *inverseViewProjection;
    uint32_t *cellBits;
    uint32_t cellVisibleBits[MAX_WORLD_CELLS / 32];
    std::vector<uint32_t> freeHullPoints;
    GfxHullPoints hullPoints[PORTAL_QUEUE_LIMIT];
    PortalHeapNode queue[PORTAL_QUEUE_LIMIT];
    int32_t queuedCount;
    bool addSurfaces; // false while the shadow casters are looked for
};
static DpvsGlob s_dpvs;
static DpvsView s_views[SCENE_VIEW_WORLD_COUNT];
// What entities are tested with. The DLL does that before it makes the shadow maps, so theirs are from the last frame.
static DpvsView s_entityCullViews[SCENE_VIEW_WORLD_COUNT];

const DpvsView &R_GetDpvsView(int32_t view)
{
    return s_views[view];
}

// ---- planes ----

// The corner of a box that is farthest along the plane, as offsets into mins and maxs.
// SUQOS: DEVIATION - the DLL compares the bits of the floats as integers, which is the same but for -0.
void R_SetDpvsPlaneSides(DpvsPlane *plane)
{
    plane->side[0] = plane->coeffs[0] <= 0.0f ? 0 : 12;
    plane->side[1] = plane->coeffs[1] <= 0.0f ? 4 : 16;
    plane->side[2] = plane->coeffs[2] <= 0.0f ? 8 : 20;
}

DpvsPlane R_MakeDpvsPlane(float x, float y, float z, float dist)
{
    DpvsPlane plane{};
    plane.coeffs[0] = x;
    plane.coeffs[1] = y;
    plane.coeffs[2] = z;
    plane.coeffs[3] = dist;
    R_SetDpvsPlaneSides(&plane);
    return plane;
}

static float PlaneDistance(const DpvsPlane &plane, const float *point)
{
    return Dot3(plane.coeffs, point) + plane.coeffs[3];
}

// In the order of the DLL, which rounds after each step.
static float CornerDistance(const DpvsPlane &plane, float x, float y, float z)
{
    float result = (float)((double)x * plane.coeffs[0] + plane.coeffs[3]);
    result = (float)(result + (double)y * plane.coeffs[1]);
    return (float)(result + (double)z * plane.coeffs[2]);
}

// bounds: mins and maxs behind each other. jb_mp_s: 0x1036E030, 0x1036DF60
static bool BoxIsBehind(const DpvsPlane &plane, const float *bounds)
{
    return CornerDistance(plane, bounds[plane.side[0] / 4], bounds[plane.side[1] / 4], bounds[plane.side[2] / 4]) <= 0.0f;
}

// jb_mp_s: 0x1036DE70
static bool BoxIsInFront(const DpvsPlane &plane, const float *bounds)
{
    const auto nearSide = [&](int32_t axis) { return bounds[plane.side[axis] >= 12 ? axis : axis + 3]; };
    return CornerDistance(plane, nearSide(0), nearSide(1), nearSide(2)) >= 0.0f;
}

bool R_CullBox(const DpvsView &view, const float *mins, const float *maxs)
{
    const float bounds[6] = { mins[0], mins[1], mins[2], maxs[0], maxs[1], maxs[2] };
    for (int32_t i = 0; i < view.planeCount; ++i)
        if (BoxIsBehind(view.planes[i], bounds))
            return true;
    return false;
}

bool R_CullSphere(const DpvsView &view, const float *origin, float radius)
{
    for (int32_t i = 0; i < view.planeCount; ++i)
        if (PlaneDistance(view.planes[i], origin) + radius <= 0.0f)
            return true;
    return false;
}

// The planes of clip space (0x104BBB70) moved into the world. jb_mp_s: 0x103A89D0
static void R_FrustumClipPlanes(const GfxMatrix &viewProjection, const float (*sidePlanes)[4], int32_t count, DpvsPlane *planes)
{
    for (int32_t i = 0; i < count; ++i)
    {
        float coeffs[4];
        for (int32_t row = 0; row < 4; ++row)
        {
            const float *m = viewProjection.m[row];
            coeffs[row] = (float)((double)sidePlanes[i][0] * m[0] + (double)sidePlanes[i][1] * m[1]
                + (double)sidePlanes[i][2] * m[2] + (double)sidePlanes[i][3] * m[3]);
        }
        const float scale = 1.0f / sqrtf(Dot3(coeffs, coeffs));
        planes[i] = R_MakeDpvsPlane(coeffs[0] * scale, coeffs[1] * scale, coeffs[2] * scale, coeffs[3] * scale);
    }
}

// ---- convex hull ----

static float Turn(const float *a, const float *b, const float *c)
{
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
}

// SUQOS: DEVIATION - another algorithm than the DLL's (0x10264430), with the same points in the same direction.
int32_t Com_ConvexHull2D(const float (*points)[2], int32_t pointCount, float (*hull)[2])
{
    struct Point
    {
        float x, y;
    };
    std::vector<Point> sorted(pointCount);
    for (int32_t i = 0; i < pointCount; ++i)
        sorted[i] = { points[i][0], points[i][1] };
    std::sort(sorted.begin(), sorted.end(), [](const Point &a, const Point &b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    sorted.erase(std::unique(sorted.begin(), sorted.end(), [](const Point &a, const Point &b) { return a.x == b.x && a.y == b.y; }),
        sorted.end());
    const int32_t count = (int32_t)sorted.size();
    if (count < 3)
        return 0;
    std::vector<Point> chain(2 * count);
    int32_t used = 0;
    const auto add = [&](const Point &point, int32_t keep) {
        while (used > keep && Turn(&chain[used - 2].x, &chain[used - 1].x, &point.x) >= 0.0f)
            --used; // clockwise: only right turns stay
        chain[used++] = point;
    };
    for (const Point &point : sorted)
        add(point, 1);
    const int32_t upper = used;
    for (int32_t i = count - 2; i >= 0; --i)
        add(sorted[i], upper);
    --used; // the first point again
    if (used < 3)
        return 0;
    for (int32_t i = 0; i < used; ++i)
    {
        // The DLL moves the points to the first one and back.
        const float x = chain[i].x - points[0][0], y = chain[i].y - points[0][1];
        hull[i][0] = x + points[0][0];
        hull[i][1] = y + points[0][1];
    }
    return used;
}

// ---- surfaces and static models of a cell ----

struct DpvsClipSet
{
    const DpvsPlane *planes[32];
    int32_t count;
};

// Drops the planes the box is wholly in front of. False when it is behind one.
static bool R_ClipBox(DpvsClipSet *set, const float *mins, const float *maxs)
{
    const float bounds[6] = { mins[0], mins[1], mins[2], maxs[0], maxs[1], maxs[2] };
    int32_t kept = 0;
    for (int32_t i = 0; i < set->count; ++i)
    {
        const DpvsPlane *plane = set->planes[i];
        if (BoxIsBehind(*plane, bounds))
            return false;
        if (!BoxIsInFront(*plane, bounds))
            set->planes[kept++] = plane;
    }
    set->count = kept;
    return true;
}

// jb_mp_s: 0x1036E2E0
static void R_AddWorldSurface(int32_t view, uint32_t surfIndex, const DpvsClipSet &set)
{
    uint8_t &visible = g_world->surfaceVisData[view][surfIndex];
    if (visible)
        return;
    const GfxSurface &surface = g_world->surfaces[surfIndex];
    DpvsClipSet own = set;
    if (R_ClipBox(&own, surface.bounds[0], surface.bounds[1]))
        visible = 1;
}

// jb_mp_s: 0x1036E100
static bool R_StaticModelIsTooFar(const GfxStaticModelDrawInst &inst)
{
    const float *origin = inst.placement.origin;
    const float delta[3] = { origin[0] - g_xmodelLodParms.viewOrigin[0], origin[1] - g_xmodelLodParms.viewOrigin[1],
        origin[2] - g_xmodelLodParms.viewOrigin[2] };
    const float distSq = Dot3(delta, delta) * g_xmodelLodParms.scaleSq;
    // Low quality also drops what is small on the screen.
    if (g_isLowQuality && distSq > inst.model->radius * inst.model->radius * (g_xmodelLodParms.scaleSq * 40000.0f))
        return true;
    const float cullDist = std::max(inst.cullDist - g_xmodelLodParms.bias, 0.0f);
    return distSq >= cullDist * cullDist;
}

// jb_mp_s: 0x1036E460
static void R_AddStaticModel(int32_t view, uint32_t smodelIndex, const DpvsClipSet &set)
{
    uint8_t &visible = g_world->smodelVisData[view][smodelIndex];
    if (visible || R_StaticModelIsTooFar(g_world->smodelDrawInsts[smodelIndex]))
        return;
    const GfxStaticModelInst &inst = g_world->smodelInsts[smodelIndex];
    DpvsClipSet own = set;
    if (R_ClipBox(&own, inst.mins, inst.maxs))
        visible = 1;
}

// A tree has the surfaces and models of all its children, so nothing below it is visited once it is wholly inside.
// jb_mp_s: 0x1036E580, 0x1036E790, 0x1036E6F0
static void R_AddAabbTree_r(int32_t view, const GfxAabbTree &tree, DpvsClipSet set)
{
    if (!R_ClipBox(&set, tree.mins, tree.maxs))
        return;
    if (set.count && tree.childCount)
    {
        for (int32_t i = 0; i < tree.childCount; ++i)
            R_AddAabbTree_r(view, tree.children[i], set);
        return;
    }
    if (s_views[view].drawWorld)
        for (int32_t i = 0; i < tree.surfaceCount; ++i)
            R_AddWorldSurface(view, g_world->sortedSurfIndex[tree.startSurfIndex + i], set);
    if (s_views[view].drawSModels)
        for (int32_t i = 0; i < tree.smodelIndexCount; ++i)
            R_AddStaticModel(view, tree.smodelIndexes[i], set);
}

constexpr int32_t SCENE_ENT_CELL_BITS = 4096; // for each cell in sceneEntCellBits
constexpr int32_t MAX_LINKED_CLIENTS = 4;

static uint32_t GetEntityBit(int32_t localClientNum, uint32_t entnum)
{
    return localClientNum * gfxCfg.entCount + entnum;
}

static uint32_t *GetCellEntityBits(uint32_t cellIndex)
{
    return (uint32_t *)(g_world->sceneEntCellBits + cellIndex * (SCENE_ENT_CELL_BITS / 8));
}

static uint8_t s_entVisData[SCENE_VIEW_COUNT][MAX_LINKED_CLIENTS * 1024]; // 0x10C1B928

static bool GetDynEnt(int32_t type, uint32_t index, GfxSceneHost::DynEnt *out)
{
    return g_sceneHost.getDynEnt && g_sceneHost.getDynEnt(type, index, out) && out->placement;
}

// Dynamic entities in the lists of the cell. (Command 5 and 6 of 0x103ABCF0; the bounds test here is by the radius.)
static void R_AddCellDynEnts(int32_t view, uint32_t cellIndex, const DpvsClipSet &set)
{
    if (!rdv.r_drawDynEnts.current.enabled)
        return;
    for (int32_t type = 0; type < GFX_DYNENT_TYPE_COUNT; ++type)
    {
        if (!g_world->dynEntCellRefs[type] || !(type ? s_views[view].drawBModels : s_views[view].drawXModels))
            continue;
        // The heads of the lists are the entries with the numbers of the cells.
        const GfxDynEntCellRef *refs = g_world->dynEntCellRefs[type];
        for (uint32_t ref = refs[cellIndex].nextDynEntInCell; ref; ref = refs[ref].nextDynEntInCell)
        {
            const uint32_t index = refs[ref].dynEntIndex;
            uint8_t &visible = g_world->dynEntVisData[type][view][index];
            if (visible)
                continue;
            GfxSceneHost::DynEnt ent{};
            if (!GetDynEnt(type, index, &ent))
                continue;
            bool culled = false;
            for (int32_t i = 0; i < set.count && !culled; ++i)
                culled = PlaneDistance(*set.planes[i], ent.placement->origin) + ent.radius <= 0.0f;
            if (!culled)
                visible = 1;
        }
    }
}

// jb_mp_s: 0x103ABCF0 and the commands it makes
static void R_AddCellSurfacesAndCullGroupsInFrustum(int32_t view, const GfxCell &cell, const DpvsPlane *planes, int32_t planeCount)
{
    DpvsClipSet set{};
    set.count = std::min(planeCount, (int32_t)std::size(set.planes));
    for (int32_t i = 0; i < set.count; ++i)
        set.planes[i] = &planes[i];
    const uint32_t cellIndex = (uint32_t)(&cell - g_world->cells);
    if (cell.aabbTree)
        R_AddAabbTree_r(view, *cell.aabbTree, set);
    if (s_views[view].drawWorld)
    {
        for (int32_t i = 0; i < cell.cullGroupCount; ++i)
        {
            const GfxCullGroup &group = g_world->cullGroups[cell.cullGroups[i]];
            DpvsClipSet groupSet = set;
            if (!R_ClipBox(&groupSet, group.mins, group.maxs))
                continue;
            for (int32_t k = 0; k < group.surfaceCount; ++k)
                R_AddWorldSurface(view, g_world->sortedSurfIndex[group.startSurfIndex + k], groupSet);
        }
    }
    const uint32_t *cellEntities = GetCellEntityBits(cellIndex);
    const uint32_t first = GetEntityBit(scene.localClientNum, 0);
    for (int32_t i = 0; i < gfxCfg.entCount; ++i)
        if (BitTest(cellEntities, first + i))
            s_entVisData[view][first + i] = std::max<uint8_t>(s_entVisData[view][first + i], 1);
    R_AddCellDynEnts(view, cellIndex, set);
}

// ---- portals ----

static void R_FreeHullPoints(GfxPortal *portal)
{
    s_dpvs.freeHullPoints.push_back((uint32_t)((GfxHullPoints *)portal->writable.hullPoints - s_dpvs.hullPoints));
    portal->writable.hullPoints = nullptr;
}

// jb_mp_s: 0x103A9A30
static void R_AddVertToPortalHullPoints(GfxPortal *portal, const float *vert)
{
    GfxPortalWritable &writable = portal->writable;
    if (!writable.hullPoints)
    {
        if (s_dpvs.freeHullPoints.empty())
            R_Error(GFX_ERR_DROP, "more than %i queued portals", PORTAL_QUEUE_LIMIT);
        writable.hullPoints = s_dpvs.hullPoints[s_dpvs.freeHullPoints.back()].points;
        s_dpvs.freeHullPoints.pop_back();
        writable.hullPointCount = 0;
    }
    else if (writable.hullPointCount == PORTAL_HULL_POINT_LIMIT)
    {
        float hull[PORTAL_HULL_POINT_LIMIT][2];
        const int32_t count = Com_ConvexHull2D(writable.hullPoints, PORTAL_HULL_POINT_LIMIT, hull);
        if (count == PORTAL_HULL_POINT_LIMIT)
            R_Error(GFX_ERR_DROP, "More than %i points on a clipped portal's convex hull\n", PORTAL_HULL_POINT_LIMIT);
        memcpy(writable.hullPoints, hull, sizeof(float[2]) * count);
        writable.hullPointCount = (uint8_t)count;
    }
    float *point = writable.hullPoints[writable.hullPointCount++];
    point[0] = Dot3(vert, portal->hullAxis[0]);
    point[1] = Dot3(vert, portal->hullAxis[1]);
}

// The point of the portal that is nearest or farthest. A winding is convex, so the search can stop early in the DLL;
// that gives the same.
static float R_WindingDistance(const float (*points)[3], int32_t count, const DpvsPlane &plane, bool furthest)
{
    float result = PlaneDistance(plane, points[0]);
    for (int32_t i = 1; i < count; ++i)
    {
        const float dist = PlaneDistance(plane, points[i]);
        result = furthest ? std::max(result, dist) : std::min(result, dist);
    }
    return result;
}

// jb_mp_s: 0x103A6B00
static void R_EnqueuePortal(GfxPortal *portal)
{
    if (s_dpvs.queuedCount >= PORTAL_QUEUE_LIMIT)
        R_Error(GFX_ERR_DROP, "More than %i queued portals", PORTAL_QUEUE_LIMIT);
    portal->writable.isQueued = true;
    const float dist = R_WindingDistance(portal->vertices, portal->vertexCount, s_dpvs.nearPlane, true);
    int32_t index = s_dpvs.queuedCount++;
    while (index > 0 && dist < s_dpvs.queue[(index - 1) >> 1].dist)
    {
        s_dpvs.queue[index] = s_dpvs.queue[(index - 1) >> 1];
        index = (index - 1) >> 1;
    }
    s_dpvs.queue[index] = { portal, dist };
}

// jb_mp_s: 0x103A4250
static GfxPortal *R_NextQueuedPortal()
{
    GfxPortal *portal = s_dpvs.queue[0].portal;
    portal->writable.isQueued = false;
    const PortalHeapNode last = s_dpvs.queue[--s_dpvs.queuedCount];
    int32_t index = 0;
    for (;;)
    {
        int32_t child = 2 * index + 1;
        if (child >= s_dpvs.queuedCount)
            break;
        if (child + 1 < s_dpvs.queuedCount && s_dpvs.queue[child].dist > s_dpvs.queue[child + 1].dist)
            ++child;
        if (s_dpvs.queue[child].dist >= last.dist)
            break;
        s_dpvs.queue[index] = s_dpvs.queue[child];
        index = child;
    }
    s_dpvs.queue[index] = last;
    return portal;
}

static float R_PortalDistToEye(const GfxPortal &portal)
{
    const float *plane = portal.plane.coeffs;
    return Dot3(plane, s_dpvs.viewOrg) + plane[3] * s_dpvs.viewOrg[3];
}

// jb_mp_s: 0x103A7530 and the test before it
static bool R_ShouldSkipPortal(const GfxPortal &portal, const DpvsPlane *planes, int32_t planeCount)
{
    if (portal.writable.isAncestor || R_PortalDistToEye(portal) > 0.0f)
        return true;
    for (int32_t i = 0; i < planeCount; ++i)
        if (R_WindingDistance(portal.vertices, portal.vertexCount, planes[i], true) <= 0.0f)
            return true;
    return false;
}

// Keeps what is in front of the plane. Returns the points to go on with, or null when nothing is left.
static const float (*R_ChopPortalWinding(const float (*in)[3], int32_t *count, const DpvsPlane &plane, PortalWinding out))[3]
{
    enum : uint8_t { FRONT, BACK, ON };
    uint8_t sides[PORTAL_WINDING_LIMIT + 1];
    float dists[PORTAL_WINDING_LIMIT + 1];
    int32_t frontCount = 0, backCount = 0;
    for (int32_t i = 0; i < *count; ++i)
    {
        dists[i] = PlaneDistance(plane, in[i]) - PORTAL_PLANE_EPSILON;
        sides[i] = ON;
        if (dists[i] < -PORTAL_PLANE_EPSILON)
        {
            sides[i] = BACK;
            ++backCount;
        }
        else if (dists[i] > PORTAL_PLANE_EPSILON)
        {
            sides[i] = FRONT;
            ++frontCount;
        }
    }
    if (!frontCount)
    {
        *count = 0;
        return nullptr;
    }
    if (!backCount)
        return in;
    sides[*count] = sides[0];
    dists[*count] = dists[0];
    int32_t used = 0;
    for (int32_t i = 0; i < *count && used < PORTAL_WINDING_LIMIT - 1; ++i)
    {
        if (sides[i] != BACK)
            Copy3(in[i], out[used++]);
        if (sides[i] == ON || sides[i + 1] == ON || sides[i + 1] == sides[i])
            continue;
        const float *next = in[(i + 1) % *count];
        const float fraction = dists[i] / (dists[i] - dists[i + 1]);
        for (int32_t k = 0; k < 3; ++k)
            out[used][k] = (next[k] - in[i][k]) * fraction + in[i][k];
        ++used;
    }
    *count = used;
    return out;
}

// jb_mp_s: 0x103A6A40
static int32_t R_ChopPortal(const GfxPortal &portal, const DpvsPlane *parentPlane, const DpvsPlane *planes, int32_t planeCount,
    PortalWinding buffers[2], const float (**verts)[3])
{
    int32_t count = portal.vertexCount;
    const float (*current)[3] = portal.vertices;
    const auto chop = [&](const DpvsPlane &plane) {
        current = R_ChopPortalWinding(current, &count, plane, buffers[current == buffers[0] ? 1 : 0]);
        return count != 0;
    };
    if (parentPlane && !chop(*parentPlane))
        return 0;
    if (s_dpvs.hasFarPlane && !chop(s_dpvs.farPlane))
        return 0;
    for (int32_t i = 0; i < planeCount; ++i)
        if (!chop(planes[i]))
            return 0;
    *verts = current;
    return count;
}

// jb_mp_s: 0x103AA380
static bool R_ChopPortalAndAddHullPoints(GfxPortal *portal, const DpvsPlane *parentPlane, const DpvsPlane *planes, int32_t planeCount)
{
    PortalWinding buffers[2];
    const float (*verts)[3] = portal->vertices;
    int32_t count = portal->vertexCount;
    // Without a view frustum the portals of the first cell stay whole (0x103AA300).
    if (s_dpvs.addSurfaces || parentPlane)
        count = R_ChopPortal(*portal, parentPlane, planes, planeCount, buffers, &verts);
    for (int32_t i = 0; i < count; ++i)
        R_AddVertToPortalHullPoints(portal, verts[i]);
    return count != 0;
}

// The planes through the eye and the edges.
static void R_GetSidePlaneNormals(const float (*winding)[3], int32_t count, float (*normals)[3])
{
    for (int32_t i = 0; i < count; ++i)
    {
        const float *vert = winding[i];
        const float *next = winding[(i + 1) % count];
        float a[3], b[3];
        if (s_dpvs.viewOrgIsDir)
        {
            for (int32_t k = 0; k < 3; ++k)
                b[k] = next[k] - vert[k];
            Cross3(s_dpvs.viewOrg, b, normals[i]);
        }
        else
        {
            for (int32_t k = 0; k < 3; ++k)
            {
                a[k] = next[k] - s_dpvs.viewOrg[k];
                b[k] = vert[k] - s_dpvs.viewOrg[k];
            }
            Cross3(a, b, normals[i]);
        }
        Normalize3(normals[i]);
    }
}

static int32_t R_AddSidePlanes(const float (*winding)[3], const float (*normals)[3], int32_t count, DpvsPlane *planes)
{
    int32_t planeCount = 0;
    for (int32_t i = 0; i < count; ++i)
    {
        if (Dot3(normals[i], normals[i]) == 0.0f)
            continue;
        const float *normal = normals[i];
        planes[planeCount++] = R_MakeDpvsPlane(normal[0], normal[1], normal[2], PORTAL_PLANE_EPSILON - Dot3(normal, winding[i]));
    }
    return planeCount;
}

// The rectangle on the screen around the portal. False when the portal is so small that what is behind it is taken
// without looking at its portals.
static bool R_ProjectPortal(const float (*winding)[3], int32_t count, float *mins, float *maxs)
{
    const auto &m = s_dpvs.viewProjection->m;
    float points[PORTAL_HULL_POINT_LIMIT + 2][2];
    mins[0] = mins[1] = 1.0f;
    maxs[0] = maxs[1] = -1.0f;
    for (int32_t i = 0; i < count; ++i)
    {
        const float *xyz = winding[i];
        const float w = xyz[0] * m[0][3] + xyz[1] * m[1][3] + xyz[2] * m[2][3] + m[3][3];
        if (w < 0.125f)
        {
            mins[0] = mins[1] = -1.0f;
            maxs[0] = maxs[1] = 1.0f;
            return true;
        }
        for (int32_t k = 0; k < 2; ++k)
        {
            points[i][k] = (xyz[0] * m[0][k] + xyz[1] * m[1][k] + xyz[2] * m[2][k] + m[3][k]) / w;
            mins[k] = std::min(mins[k], points[i][k]);
            maxs[k] = std::max(maxs[k], points[i][k]);
        }
    }
    const float minArea = rdv.r_portalMinClipArea.current.value;
    if ((maxs[0] - mins[0]) * (maxs[1] - mins[1]) * 0.25f < minArea)
        return false;
    memcpy(points[count], points[0], sizeof(points[0]));
    memcpy(points[count + 1], points[1], sizeof(points[1]));
    float area = 0.0f;
    for (int32_t i = 1; i <= count; ++i)
        area += (points[i + 1][1] - points[i - 1][1]) * points[i][0];
    return minArea <= area * 0.125f;
}

// Planes through the edges of the rectangle, where no edge of the portal is nearly the same.
static int32_t R_AddBevelPlanes(const float (*normals)[3], int32_t count, const float *mins, const float *maxs, bool force,
    DpvsPlane *planes)
{
    const auto &m = s_dpvs.inverseViewProjection->m;
    const float corners[4][2] = { { mins[0], maxs[1] }, { mins[0], mins[1] }, { maxs[0], mins[1] }, { maxs[0], maxs[1] } };
    float verts[4][3], bevelNormals[4][3];
    for (int32_t i = 0; i < 4; ++i)
    {
        float point[4];
        for (int32_t k = 0; k < 4; ++k)
            point[k] = m[0][k] * corners[i][0] + m[1][k] * corners[i][1] + m[3][k];
        for (int32_t k = 0; k < 3; ++k)
            verts[i][k] = point[k] / point[3];
    }
    R_GetSidePlaneNormals(verts, 4, bevelNormals);
    int32_t planeCount = 0;
    for (int32_t i = 0; i < 4; ++i)
    {
        bool isKnown = false;
        for (int32_t k = 0; k < count && !force; ++k)
            isKnown |= Dot3(normals[k], bevelNormals[i]) > rdv.r_portalBevels.current.value;
        if (!isKnown)
            planes[planeCount++] = R_MakeDpvsPlane(bevelNormals[i][0], bevelNormals[i][1], bevelNormals[i][2],
                PORTAL_PLANE_EPSILON - Dot3(bevelNormals[i], verts[i]));
    }
    return planeCount;
}

constexpr int32_t MAX_SIDE_PLANES = 10;
constexpr int32_t MAX_PORTAL_PLANES = MAX_SIDE_PLANES + 4 + 2;

// jb_mp_s: 0x103A9270; without surfaces 0x103A7C80
static int32_t R_PortalClipPlanes(const float (*winding)[3], int32_t count, DpvsPlane *planes, bool *clipChildren)
{
    float normals[PORTAL_HULL_POINT_LIMIT][3];
    R_GetSidePlaneNormals(winding, count, normals);
    *clipChildren = true;
    int32_t planeCount = 0;
    const bool useSides = count <= MAX_SIDE_PLANES;
    if (!s_dpvs.addSurfaces)
        return useSides ? R_AddSidePlanes(winding, normals, count, planes) : 0;
    const bool forceBevels = !useSides || rdv.r_portalBevelsOnly.current.enabled;
    const bool useBevels = forceBevels || rdv.r_portalBevels.current.value > 0.0f;
    if (useBevels || rdv.r_portalMinClipArea.current.value > 0.0f)
    {
        float mins[2], maxs[2];
        *clipChildren = R_ProjectPortal(winding, count, mins, maxs);
        if (useBevels)
            planeCount = R_AddBevelPlanes(normals, count, mins, maxs, forceBevels, planes);
    }
    if (useSides)
        planeCount += R_AddSidePlanes(winding, normals, count, planes + planeCount);
    DpvsPlane &nearPlane = planes[planeCount++];
    nearPlane = s_dpvs.nearPlane;
    const float distMin = R_WindingDistance(winding, count, nearPlane, false);
    if (distMin > 0.0f)
        nearPlane.coeffs[3] -= distMin;
    if (s_dpvs.hasFarPlane)
        planes[planeCount++] = s_dpvs.farPlane;
    return planeCount;
}

static void R_SetAncestorListStatus(GfxPortal *portal, bool isAncestor)
{
    for (; portal; portal = portal->writable.queuedParent)
        portal->writable.isAncestor = isAncestor;
}

static void R_VisitCell(const GfxCell &cell, const DpvsPlane *planes, int32_t planeCount)
{
    if (s_dpvs.addSurfaces)
        R_AddCellSurfacesAndCullGroupsInFrustum(SCENE_VIEW_CAMERA, cell, planes, planeCount);
    BitSet(s_dpvs.cellBits, (uint32_t)(&cell - g_world->cells));
}

// jb_mp_s: 0x103A9120
static void R_GetFurtherCellList_r(const GfxCell &cell, const DpvsPlane *parentPlane, const DpvsPlane *planes, int32_t planeCount,
    std::vector<const GfxCell *> *list)
{
    for (int32_t i = 0; i < cell.portalCount; ++i)
    {
        const GfxPortal &portal = cell.portals[i];
        if (std::find(list->begin(), list->end(), portal.cell) != list->end() || R_ShouldSkipPortal(portal, planes, planeCount))
            continue;
        PortalWinding buffers[2];
        const float (*verts)[3];
        if (!R_ChopPortal(portal, parentPlane, planes, planeCount, buffers, &verts))
            continue;
        list->push_back(portal.cell);
        R_GetFurtherCellList_r(*portal.cell, parentPlane, planes, planeCount, list);
    }
}

// Whether the point is inside the portal, seen along the axis the portal faces most. jb_mp_s: 0x1026B130, 0x1026A900
static bool R_PortalContainsCoplanarPoint(const GfxPortal &portal, const float *point)
{
    const float *normal = portal.plane.coeffs;
    int32_t axis = fabsf(normal[1]) > fabsf(normal[0]) ? 1 : 0;
    if (fabsf(normal[2]) > fabsf(normal[axis]))
        axis = 2;
    const int32_t x = (axis + 1) % 3, y = (axis + 2) % 3;
    bool hasLeft = false, hasRight = false;
    for (int32_t i = 0; i < portal.vertexCount; ++i)
    {
        const float *a = portal.vertices[i];
        const float *b = portal.vertices[(i + 1) % portal.vertexCount];
        const float side = (b[x] - a[x]) * (point[y] - a[y]) - (b[y] - a[y]) * (point[x] - a[x]);
        hasLeft |= side > 0.0f;
        hasRight |= side < 0.0f;
    }
    return !(hasLeft && hasRight);
}

// jb_mp_s: 0x103AC2A0; without surfaces 0x103AA3F0
static void R_VisitPortalsForCell(const GfxCell &cell, GfxPortal *parentPortal, const DpvsPlane *parentPlane, const DpvsPlane *planes,
    int32_t planeCount, int32_t recursionDepth, bool clipChildren)
{
    R_VisitCell(cell, planes, planeCount);
    R_SetAncestorListStatus(parentPortal, true);
    if (!clipChildren)
    {
        // jb_mp_s: 0x103AC1E0
        std::vector<const GfxCell *> list;
        R_GetFurtherCellList_r(cell, parentPlane, planes, planeCount, &list);
        for (const GfxCell *further : list)
            R_VisitCell(*further, planes, planeCount);
        R_SetAncestorListStatus(parentPortal, false);
        return;
    }
    for (int32_t i = 0; i < cell.portalCount; ++i)
    {
        GfxPortal &portal = cell.portals[i];
        if (R_ShouldSkipPortal(portal, planes, planeCount))
            continue;
        GfxPortalWritable &writable = portal.writable;
        if (s_dpvs.addSurfaces && R_PortalDistToEye(portal) > -0.125f)
        {
            // The eye is in the portal: the cell behind is seen through the same planes.
            if (R_PortalContainsCoplanarPoint(portal, s_dpvs.viewOrg))
            {
                writable.queuedParent = nullptr;
                R_VisitPortalsForCell(*portal.cell, &portal, &portal.plane, planes, planeCount, writable.recursionDepth + 1, clipChildren);
            }
            continue;
        }
        if (!R_ChopPortalAndAddHullPoints(&portal, parentPlane, planes, planeCount))
            continue;
        if (writable.isQueued)
        {
            writable.recursionDepth = (uint8_t)std::min<int32_t>(writable.recursionDepth, recursionDepth);
            if (writable.queuedParent != parentPortal)
                writable.queuedParent = nullptr;
            continue;
        }
        writable.recursionDepth = (uint8_t)recursionDepth;
        writable.queuedParent = parentPortal;
        R_EnqueuePortal(&portal);
    }
    R_SetAncestorListStatus(parentPortal, false);
}

// jb_mp_s: 0x103AC560; without surfaces 0x103AA560
static void R_VisitPortals(const GfxCell &cell, const DpvsPlane *parentPlane, const DpvsPlane *planes, int32_t planeCount)
{
    s_dpvs.freeHullPoints.clear();
    for (int32_t i = PORTAL_QUEUE_LIMIT - 1; i >= 0; --i)
        s_dpvs.freeHullPoints.push_back(i);
    s_dpvs.queuedCount = 0;
    R_VisitPortalsForCell(cell, nullptr, parentPlane, planes, planeCount, 0, true);
    for (int32_t iteration = 1; s_dpvs.queuedCount; ++iteration)
    {
        GfxPortal *portal = R_NextQueuedPortal();
        float hull[PORTAL_HULL_POINT_LIMIT][2];
        const int32_t hullPointCount = Com_ConvexHull2D(portal->writable.hullPoints, portal->writable.hullPointCount, hull);
        R_FreeHullPoints(portal);
        if (!hullPointCount)
            continue;
        if (s_dpvs.addSurfaces && iteration == rdv.r_portalWalkLimit.current.integer)
        {
            while (s_dpvs.queuedCount)
                R_FreeHullPoints(R_NextQueuedPortal());
            break;
        }
        float verts[PORTAL_HULL_POINT_LIMIT][3];
        for (int32_t i = 0; i < hullPointCount; ++i)
            for (int32_t k = 0; k < 3; ++k)
                verts[i][k] = portal->plane.coeffs[k] * -portal->plane.coeffs[3] + hull[i][0] * portal->hullAxis[0][k]
                    + hull[i][1] * portal->hullAxis[1][k];
        DpvsPlane childPlanes[MAX_PORTAL_PLANES];
        bool clipChildren;
        const int32_t childPlaneCount = R_PortalClipPlanes(verts, hullPointCount, childPlanes, &clipChildren);
        if (portal->writable.recursionDepth < rdv.r_portalMinRecurseDepth.current.integer)
            clipChildren = true;
        R_VisitPortalsForCell(*portal->cell, portal, &portal->plane, childPlanes, childPlaneCount, portal->writable.recursionDepth + 1,
            clipChildren);
    }
}

// For each cell the ones from which something can throw a shadow into it. jb_mp_s: 0x103AAC30
void R_GenerateShadowMapCasterCells()
{
    if (!g_world->cellCount)
        return;
    if (g_world->cellCount > MAX_WORLD_CELLS)
        R_Error(GFX_ERR_DROP, "The world has more than %i cells\n", MAX_WORLD_CELLS);
    const int32_t rowSize = (g_world->cellCount - 1) / 32 + 1;
    memset(g_world->cellCasterBits, 0, sizeof(uint32_t) * rowSize * g_world->cellCount);
    if (!g_world->sunLight || Dot3(g_world->sunLight->dir, g_world->sunLight->dir) == 0.0f)
        return;
    for (int32_t i = 0; i < 3; ++i)
        s_dpvs.viewOrg[i] = -g_world->sunLight->dir[i];
    s_dpvs.viewOrg[3] = 0.0f;
    s_dpvs.viewOrgIsDir = true;
    s_dpvs.hasFarPlane = false;
    s_dpvs.addSurfaces = false;
    s_dpvs.nearPlane = R_MakeDpvsPlane(s_dpvs.viewOrg[0], s_dpvs.viewOrg[1], s_dpvs.viewOrg[2], 0.0f);
    for (int32_t i = 0; i < g_world->cellCount; ++i)
    {
        s_dpvs.cellBits = &g_world->cellCasterBits[rowSize * i];
        R_VisitPortals(g_world->cells[i], nullptr, nullptr, 0);
    }
}

// ---- views ----

static void SetDrawFlags(DpvsView *view, const GfxDvar &world, const GfxDvar &smodels, const GfxDvar &xmodels, const GfxDvar &bmodels)
{
    view->drawWorld = world.current.enabled;
    view->drawSModels = smodels.current.enabled;
    view->drawXModels = xmodels.current.enabled;
    view->drawBModels = bmodels.current.enabled;
}

// jb_mp_s: 0x103A9060, 0x103A6820, 0x103A3D30
void R_SetupCameraDpvs(const GfxViewParms *viewParms)
{
    static const float clipPlanes[4][4] = { { -1, 0, 0, 1 }, { 1, 0, 0, 1 }, { 0, -1, 0, 1 }, { 0, 1, 0, 1 } };
    DpvsView &view = s_views[SCENE_VIEW_CAMERA];
    view.hiddenFxFlags = 0;
    SetDrawFlags(&view, rdv.r_drawWorld, rdv.r_drawSModels, rdv.r_drawXModels, rdv.r_drawBModels);
    s_dpvs.viewProjection = &viewParms->viewProjectionMatrix;
    s_dpvs.inverseViewProjection = &viewParms->inverseViewProjectionMatrix;
    R_FrustumClipPlanes(viewParms->viewProjectionMatrix, clipPlanes, 4, view.planes);

    memcpy(s_dpvs.viewOrg, viewParms->origin, sizeof(float[3]));
    s_dpvs.viewOrg[3] = 1.0f;
    s_dpvs.viewOrgIsDir = false;
    const float *forward = viewParms->axis[0];
    const float dist = Dot3(forward, viewParms->origin);
    s_dpvs.nearPlane = R_MakeDpvsPlane(forward[0], forward[1], forward[2], 0.1f - dist);
    // Without r_zfar the DLL takes the distance at 0x11057334, which nothing sets.
    const float zfar = rdv.r_zfar.current.value;
    s_dpvs.hasFarPlane = zfar > 0.0f;
    if (s_dpvs.hasFarPlane)
        s_dpvs.farPlane = R_MakeDpvsPlane(-forward[0], -forward[1], -forward[2], zfar + dist);
    view.frustumPlaneCount = 4;
    view.planeCount = 4;
    view.planes[view.planeCount++] = s_dpvs.nearPlane;
    if (s_dpvs.hasFarPlane)
        view.planes[view.planeCount++] = s_dpvs.farPlane;
    memcpy(s_entityCullViews, s_views, sizeof(s_entityCullViews));
}

// jb_mp_s: 0x1036E3A0
static void R_AddSkySurfacesDpvs(const DpvsView &view)
{
    DpvsClipSet set{};
    for (int32_t i = 0; i < view.planeCount - 1; ++i) // not cut off by the far plane, which is the last
        set.planes[set.count++] = &view.planes[i];
    for (int32_t i = 0; i < g_world->skySurfCount; ++i)
        R_AddWorldSurface(SCENE_VIEW_CAMERA, g_world->skyStartSurfs[i], set);
}

// jb_mp_s: 0x103ACEF0, 0x103ACDB0
void R_AddWorldSurfacesDpvs(int32_t cameraCell)
{
    const DpvsView &view = s_views[SCENE_VIEW_CAMERA];
    memset(s_dpvs.cellVisibleBits, 0, sizeof(s_dpvs.cellVisibleBits));
    s_dpvs.cellBits = s_dpvs.cellVisibleBits;
    s_dpvs.addSurfaces = true;
    if (!rdv.r_skipPvs.current.enabled)
    {
        if (cameraCell < 0)
        {
            for (int32_t i = 0; i < g_world->cellCount; ++i)
                R_VisitCell(g_world->cells[i], view.planes, view.planeCount);
        }
        else if (rdv.r_singleCell.current.enabled)
        {
            s_dpvs.hasFarPlane = false;
            R_VisitCell(g_world->cells[cameraCell], view.planes, view.planeCount);
        }
        else
        {
            R_VisitPortals(g_world->cells[cameraCell], &s_dpvs.nearPlane, view.planes, view.planeCount);
        }
    }
    if (s_dpvs.hasFarPlane)
        R_AddSkySurfacesDpvs(view);
}

// shadowIndex: the two partitions of the sun, then the player's own map. jb_mp_s: 0x103A8CC0
void R_SetupShadowDpvs(const GfxViewParms *viewParms, const float (*sidePlanes)[4], int32_t sidePlaneCount, int32_t shadowIndex)
{
    DpvsView &view = s_views[SCENE_VIEW_SUN_SHADOW_0 + shadowIndex];
    view.hiddenFxFlags = RF_NO_SHADOW;
    SetDrawFlags(&view, rdv.sm_drawWorld, rdv.sm_drawSModels, rdv.sm_drawXModels, rdv.sm_drawBModels);
    sidePlaneCount = std::min(sidePlaneCount, 6);
    R_FrustumClipPlanes(viewParms->viewProjectionMatrix, sidePlanes, sidePlaneCount, view.planes);
    int32_t count = sidePlaneCount;
    // What is behind the camera's planes that face away from the sun cannot throw a shadow into view.
    const auto addIfFacing = [&](const DpvsPlane &plane) {
        if (Dot3(plane.coeffs, viewParms->axis[0]) < 0.0f && count < (int32_t)std::size(view.planes))
            view.planes[count++] = plane;
    };
    addIfFacing(scene.shadowFarPlane[shadowIndex]);
    addIfFacing(s_dpvs.nearPlane);
    for (int32_t i = 0; i < 4; ++i)
        addIfFacing(s_views[SCENE_VIEW_CAMERA].planes[i]);
    view.frustumPlaneCount = view.planeCount = count;
}

// jb_mp_s: 0x103ABFA0
void R_AddWorldSurfacesFrustumOnly(int32_t viewIndex)
{
    const DpvsView &view = s_views[viewIndex];
    const int32_t rowSize = (g_world->cellCount - 1) / 32 + 1;
    uint32_t drawBits[MAX_WORLD_CELLS / 32];
    if (rdv.sm_strictCull.current.enabled)
    {
        memset(drawBits, 0, sizeof(drawBits));
        for (int32_t cell = 0; cell < g_world->cellCount; ++cell)
            if (BitTest(s_dpvs.cellVisibleBits, cell))
                for (int32_t i = 0; i < rowSize; ++i)
                    drawBits[i] |= g_world->cellCasterBits[rowSize * cell + i];
    }
    else
    {
        memset(drawBits, 0xFF, sizeof(drawBits));
    }
    for (int32_t i = 0; i < g_world->cellCount; ++i)
    {
        const GfxCell &cell = g_world->cells[i];
        if (BitTest(drawBits, i) && !R_CullBox(view, cell.mins, cell.maxs))
            R_AddCellSurfacesAndCullGroupsInFrustum(viewIndex, cell, view.planes, view.planeCount);
    }
}

// The level of detail of a static model for the camera, or -1. From 0x103A1FF0
int32_t R_GetWorldModelLod(const GfxStaticModelDrawInst &inst)
{
    const float *origin = inst.placement.origin;
    const float delta[3] = { g_xmodelLodParms.viewOrigin[0] - origin[0], g_xmodelLodParms.viewOrigin[1] - origin[1],
        g_xmodelLodParms.viewOrigin[2] - origin[2] };
    const float dist = sqrtf(Dot3(delta, delta)) * g_xmodelLodParms.scale + g_xmodelLodParms.bias;
    for (int32_t lod = 0; lod < inst.model->numLods; ++lod)
        if (inst.model->lodInfo[lod].dist * inst.placement.scale > dist)
            return lod;
    return -1;
}

// ---- entities ----

static uint32_t s_entLinked[MAX_LINKED_CLIENTS * 1024 / 32]; // 0x1105C734

static bool IsLinked(uint32_t entnum)
{
    return entnum < (uint32_t)gfxCfg.entCount && BitTest(s_entLinked, GetEntityBit(scene.localClientNum, entnum));
}

// What a view has for an entity: 1 seen, 2 culled, 0 not reached. An entity that is not linked to cells is only
// tested with the planes. From 0x103AB450
static uint8_t GetEntityVisibility(int32_t view, uint32_t entnum, uint32_t renderFxFlags, bool culled)
{
    if (view < SCENE_VIEW_WORLD_COUNT)
    {
        if (culled || renderFxFlags & s_views[view].hiddenFxFlags)
            return 0;
        if (entnum == ENTITYNUM_NONE_SCENE || !IsLinked(entnum))
            return 1;
    }
    return entnum < (uint32_t)gfxCfg.entCount ? s_entVisData[view][GetEntityBit(scene.localClientNum, entnum)] : 0;
}

static const GfxSpotShadow *GetSpotShadowOfView(const GfxViewInfo &viewInfo, int32_t view)
{
    if (view == SCENE_VIEW_PLAYER_SPOT_SHADOW)
        return viewInfo.hasPlayerSpotShadow ? &viewInfo.playerSpotShadow : nullptr;
    const int32_t index = view - SCENE_VIEW_SPOT_SHADOW_0;
    return index < viewInfo.spotShadowCount ? &viewInfo.spotShadows[index] : nullptr;
}

// Parts of a player are only for some views. (In 0x103AB450)
static bool IsHiddenPlayerPart(int32_t view, const GfxSceneEntity &entity)
{
    const uint32_t flags = entity.obj->sceneFlags;
    if (entity.entnum == ENTITYNUM_NONE_SCENE)
        return false;
    if (view == SCENE_VIEW_CAMERA)
        return flags & DOBJ_SCENE_SHADOW_ONLY;
    const bool isPlayerShadow = view == SCENE_VIEW_PLAYER_SHADOW || view == SCENE_VIEW_PLAYER_SPOT_SHADOW;
    return flags & DOBJ_SCENE_NO_SHADOW || (isPlayerShadow && flags && scene.hidesPlayersFromPlayerShadow);
}

// Spot shadows see what the primary light sees.
static bool EntityIsLitBySpot(int32_t view, uint32_t entnum, uint32_t renderFxFlags)
{
    const GfxViewInfo &viewInfo = R_GetSceneFrame().viewInfos[R_GetSceneFrame().viewInfoCount - 1];
    const GfxSpotShadow *shadow = GetSpotShadowOfView(viewInfo, view);
    if (renderFxFlags & RF_NO_SHADOW || !shadow)
        return false;
    const uint32_t light = shadow->lightIndex;
    if (!R_IsPrimaryLight(light))
        return true; // a light of this frame alone: tested with the bounds
    return entnum != ENTITYNUM_NONE_SCENE && R_IsEntityVisibleToPrimaryLight(scene.localClientNum, entnum, light);
}

// jb_mp_s: 0x103A6BC0 (planes), 0x103AB450
void R_FilterSceneEntities()
{
    const GfxSceneFrame &frame = R_GetSceneFrame();
    const GfxViewInfo &viewInfo = frame.viewInfos[frame.viewInfoCount - 1];
    // Views that are not made this time.
    const auto viewIsUsed = [&](int32_t view) {
        if (view == SCENE_VIEW_CAMERA)
            return true;
        if (view < SCENE_VIEW_WORLD_COUNT)
            return viewInfo.useShadowMaps && g_world->sunPrimaryLightIndex
                && BitTest(frame.lightHasShadowMap, g_world->sunPrimaryLightIndex);
        return GetSpotShadowOfView(viewInfo, view) != nullptr;
    };
    for (int32_t i = 0; i < scene.dobjCount; ++i)
    {
        GfxSceneEntity &entity = scene.dobjs[i];
        bool anyView = false;
        for (int32_t view = 0; view < SCENE_VIEW_COUNT; ++view)
        {
            uint8_t &visible = scene.dobjVis[view][i];
            visible = 0;
            if (!viewIsUsed(view))
                continue;
            if (view < SCENE_VIEW_WORLD_COUNT)
                visible = s_views[view].drawXModels
                    && GetEntityVisibility(view, entity.entnum, entity.renderFxFlags,
                           R_CullSphere(s_entityCullViews[view], entity.origin, entity.radius)) == 1;
            else
                visible = EntityIsLitBySpot(view, entity.entnum, entity.renderFxFlags);
            if (IsHiddenPlayerPart(view, entity))
                visible = 0;
            anyView |= visible != 0;
        }
        bool drawn = anyView && R_UpdateSceneDObj(&entity);
        if (drawn)
        {
            // Again with the box around the pose. jb_mp_s: 0x10370BA0 for the camera, 0x103905C0 for lights
            anyView = false;
            for (int32_t view = 0; view < SCENE_VIEW_COUNT; ++view)
            {
                uint8_t &visible = scene.dobjVis[view][i];
                if (visible && view < SCENE_VIEW_PLAYER_SHADOW && R_CullBox(s_views[view], entity.mins, entity.maxs))
                    visible = 0;
                if (visible && view >= SCENE_VIEW_SPOT_SHADOW_0
                    && R_CullBoxFromLight(*GetSpotShadowOfView(viewInfo, view)->light, entity.mins, entity.maxs))
                    visible = 0;
                anyView |= visible != 0;
            }
            drawn = anyView && R_SkinSceneDObj(&entity);
        }
        if (!drawn)
            for (int32_t view = 0; view < SCENE_VIEW_COUNT; ++view)
                scene.dobjVis[view][i] = 0;
    }
    for (int32_t i = 0; i < scene.modelCount; ++i)
    {
        GfxSceneModel &model = scene.models[i];
        // Models of effects come later than entities.
        const DpvsView *const cullViews = model.entnum == ENTITYNUM_NONE_SCENE ? s_views : s_entityCullViews;
        bool anyView = false;
        for (int32_t view = 0; view < SCENE_VIEW_COUNT; ++view)
        {
            uint8_t &visible = scene.modelVis[view][i];
            visible = 0;
            if (!viewIsUsed(view))
                continue;
            if (view < SCENE_VIEW_WORLD_COUNT)
                visible = s_views[view].drawXModels
                    && GetEntityVisibility(view, model.entnum, model.renderFxFlags,
                           !(model.seenViews >> view & 1)
                               && R_CullSphere(cullViews[view], model.placement.origin, model.model->radius * model.placement.scale)) == 1;
            else
                visible = EntityIsLitBySpot(view, model.entnum, model.renderFxFlags);
            anyView |= visible != 0;
        }
        if (anyView && !R_SetupSceneModel(&model))
            for (int32_t view = 0; view < SCENE_VIEW_COUNT; ++view)
                scene.modelVis[view][i] = 0;
    }
    for (int32_t i = 0; i < scene.brushCount; ++i)
    {
        GfxSceneBrush &brush = scene.brushes[i];
        bool anyView = false;
        for (int32_t view = 0; view < SCENE_VIEW_COUNT; ++view)
        {
            uint8_t &visible = scene.brushVis[view][i];
            visible = 0;
            if (!viewIsUsed(view))
                continue;
            if (view < SCENE_VIEW_WORLD_COUNT)
                visible = s_views[view].drawBModels
                    && GetEntityVisibility(view, brush.entnum, 0, R_CullBox(s_entityCullViews[view], brush.mins, brush.maxs)) == 1;
            else
                visible = EntityIsLitBySpot(view, brush.entnum, 0);
            anyView |= visible != 0;
        }
        if (anyView && !R_SetupSceneBrush(&brush))
            for (int32_t view = 0; view < SCENE_VIEW_COUNT; ++view)
                scene.brushVis[view][i] = 0;
    }
}

// jb_mp_s: 0x103A3E90
void R_ClearDpvsScene()
{
    memset(s_entVisData, 0, sizeof(s_entVisData));
    if (!g_world)
        return;
    const int32_t surfaceCount = g_world->models[0].surfaceCount; // the surfaces of brush models have no place in these
    for (int32_t view = 0; view < GFX_VIEW_COUNT; ++view)
    {
        memset(g_world->smodelVisData[view], 0, g_world->smodelCount);
        memset(g_world->surfaceVisData[view], 0, surfaceCount);
        for (int32_t type = 0; type < GFX_DYNENT_TYPE_COUNT; ++type)
            if (g_world->dynEntVisData[type][view])
                memset(g_world->dynEntVisData[type][view], 0, g_world->dynEntClientCount[type]);
    }
}

// ---- cells of entities ----

// 1: in front, 2: behind, 3: both. jb_mp_s: 0x10266D10
static int32_t R_BoxOnPlaneSide(const float *mins, const float *maxs, const cplane_s &plane)
{
    float nearDist = 0.0f, farDist = 0.0f;
    for (int32_t i = 0; i < 3; ++i)
    {
        const bool negative = (plane.signbits >> i) & 1;
        farDist += plane.normal[i] * (negative ? mins[i] : maxs[i]);
        nearDist += plane.normal[i] * (negative ? maxs[i] : mins[i]);
    }
    return (farDist >= plane.dist ? 1 : 0) | (nearDist < plane.dist ? 2 : 0);
}

// cut: below a plane of an axis, each side goes on with its part of the box only, so that the slanted planes there sort
// better. jb_mp_s: 0x103A5510, 0x103A56D0 (cut); 0x10368930, 0x10369640 (not)
template <typename Add>
static void R_FilterBoxIntoCells_r(const uint16_t *node, const float *mins, const float *maxs, bool cut, const Add &add)
{
    const int32_t planeIndex = (int32_t)node[0] - (g_world->cellCount + 1);
    if (planeIndex < 0)
    {
        if (node[0])
            add((uint32_t)node[0] - 1);
        return;
    }
    const cplane_s &plane = g_world->planes[planeIndex];
    const int32_t side = R_BoxOnPlaneSide(mins, maxs, plane);
    if (side == 3 && cut && plane.type < 3)
    {
        float frontMins[3], backMaxs[3];
        Copy3(mins, frontMins);
        Copy3(maxs, backMaxs);
        frontMins[plane.type] = backMaxs[plane.type] = plane.dist;
        if (maxs[plane.type] > plane.dist)
            R_FilterBoxIntoCells_r(node + 2, frontMins, maxs, cut, add);
        R_FilterBoxIntoCells_r(node + node[1], mins, backMaxs, cut, add);
        return;
    }
    if (side & 1)
        R_FilterBoxIntoCells_r(node + 2, mins, maxs, cut, add);
    if (side & 2)
        R_FilterBoxIntoCells_r(node + node[1], mins, maxs, cut, add);
}

template <typename Add>
static void R_FilterBoxIntoCells(const float *mins, const float *maxs, bool cut, const Add &add)
{
    if (g_world && g_world->nodes && g_world->nodeCount)
        R_FilterBoxIntoCells_r(g_world->nodes, mins, maxs, cut, add);
}

void R_UnlinkEntity(int32_t localClientNum, uint32_t entnum)
{
    if (!g_world || entnum >= (uint32_t)gfxCfg.entCount)
        return;
    const uint32_t bit = GetEntityBit(localClientNum, entnum);
    for (int32_t cell = 0; cell < g_world->cellCount; ++cell)
        GetCellEntityBits(cell)[bit >> 5] &= ~(1u << (bit & 31));
    s_entLinked[bit >> 5] &= ~(1u << (bit & 31));
    R_UnlinkEntityFromPrimaryLights(localClientNum, entnum);
}

// jb_mp_s: 0x103A6FB0, 0x103A3B40 (unlinks first)
static void R_LinkEntityToCells(int32_t localClientNum, uint32_t entnum, const float *mins, const float *maxs)
{
    const uint32_t bit = GetEntityBit(localClientNum, entnum);
    BitSet(s_entLinked, bit);
    R_FilterBoxIntoCells(mins, maxs, true, [bit](uint32_t cell) { BitSet(GetCellEntityBits(cell), bit); });
}

void R_LinkDObjEntity(int32_t localClientNum, uint32_t entnum, const float *origin, float radius)
{
    if (!g_world || entnum >= (uint32_t)gfxCfg.entCount)
        return;
    R_UnlinkEntity(localClientNum, entnum);
    const float mins[3] = { origin[0] - radius, origin[1] - radius, origin[2] - radius };
    const float maxs[3] = { origin[0] + radius, origin[1] + radius, origin[2] + radius };
    R_LinkEntityToCells(localClientNum, entnum, mins, maxs);
    R_LinkSphereToPrimaryLights(localClientNum, entnum, origin, radius);
}

void R_LinkBModelEntity(int32_t localClientNum, uint32_t entnum, const float *mins, const float *maxs)
{
    if (!g_world || entnum >= (uint32_t)gfxCfg.entCount)
        return;
    R_UnlinkEntity(localClientNum, entnum);
    R_LinkEntityToCells(localClientNum, entnum, mins, maxs);
    R_LinkBoxToPrimaryLights(localClientNum, entnum, mins, maxs);
}

static uint16_t s_firstFreeCellRef[GFX_DYNENT_TYPE_COUNT]; // 0x1105C75C

static uint32_t GetDynEntCellBit(uint32_t cell, uint32_t dynEntId)
{
    return dynEntId * g_world->cellCount + cell;
}

// Dynamic entities in no cell. jb_mp_s: 0x103A40A0
void R_InitDynEntCells()
{
    for (int32_t type = 0; type < GFX_DYNENT_TYPE_COUNT; ++type)
    {
        s_firstFreeCellRef[type] = 0;
        const int32_t entCount = g_world->dynEntClientCount[type];
        const int32_t refCount = g_world->dynEntCellRefCount[type];
        GfxDynEntCellRef *refs = g_world->dynEntCellRefs[type];
        if (!refs || refCount <= g_world->cellCount)
            continue;
        if (entCount)
        {
            memset(g_world->dynEntCellBits[type], 0, ((uint32_t)(entCount * g_world->cellCount) >> 3) + 1);
            memset(g_world->dynEntFirstCellRef[type], 0, sizeof(uint16_t) * entCount);
        }
        memset(refs, 0, sizeof(GfxDynEntCellRef) * g_world->cellCount);
        for (int32_t i = g_world->cellCount; i < refCount; ++i)
            refs[i].nextDynEntInCell = (uint16_t)(i + 1 < refCount ? i + 1 : 0);
        s_firstFreeCellRef[type] = (uint16_t)g_world->cellCount;
    }
    if (g_world->sceneEntCellBits)
        memset(g_world->sceneEntCellBits, 0, g_world->cellCount * (SCENE_ENT_CELL_BITS / 8));
    memset(s_entLinked, 0, sizeof(s_entLinked));
}

// jb_mp_s: 0x103A3A70, 0x103A2500 (the lights)
void R_UnlinkDynEnt(uint32_t dynEntId, int32_t type)
{
    if (!g_world || !g_world->dynEntCellRefs[type] || dynEntId >= (uint32_t)g_world->dynEntClientCount[type])
        return;
    GfxDynEntCellRef *refs = g_world->dynEntCellRefs[type];
    for (uint32_t ref = g_world->dynEntFirstCellRef[type][dynEntId]; ref;)
    {
        const uint32_t nextCell = refs[ref].nextCellOfDynEnt;
        refs[refs[ref].prevDynEntInCell].nextDynEntInCell = refs[ref].nextDynEntInCell;
        if (refs[ref].nextDynEntInCell)
            refs[refs[ref].nextDynEntInCell].prevDynEntInCell = refs[ref].prevDynEntInCell;
        refs[ref] = {};
        refs[ref].nextDynEntInCell = s_firstFreeCellRef[type];
        s_firstFreeCellRef[type] = (uint16_t)ref;
        ref = nextCell;
    }
    g_world->dynEntFirstCellRef[type][dynEntId] = 0;
    for (int32_t cell = 0; cell < g_world->cellCount; ++cell)
    {
        const uint32_t bit = GetDynEntCellBit(cell, dynEntId);
        g_world->dynEntCellBits[type][bit >> 3] &= ~(1 << (bit & 7));
    }
    R_UnlinkDynEntFromPrimaryLights(dynEntId, type);
}

// jb_mp_s: 0x103A44D0 (into the list of a cell), 0x103C47B0
void R_LinkDynEnt(uint32_t dynEntId, int32_t type, const float *mins, const float *maxs)
{
    if (!g_world || !g_world->dynEntCellRefs[type] || dynEntId >= (uint32_t)g_world->dynEntClientCount[type])
        return;
    R_UnlinkDynEnt(dynEntId, type);
    GfxDynEntCellRef *refs = g_world->dynEntCellRefs[type];
    R_FilterBoxIntoCells(mins, maxs, true, [&](uint32_t cell) {
        const uint32_t bit = GetDynEntCellBit(cell, dynEntId);
        uint8_t &bits = g_world->dynEntCellBits[type][bit >> 3];
        const uint16_t ref = s_firstFreeCellRef[type];
        if (bits & 1 << (bit & 7) || !ref)
            return;
        bits |= 1 << (bit & 7);
        s_firstFreeCellRef[type] = refs[ref].nextDynEntInCell;
        refs[ref] = { (uint16_t)dynEntId, refs[cell].nextDynEntInCell, (uint16_t)cell, g_world->dynEntFirstCellRef[type][dynEntId] };
        if (refs[cell].nextDynEntInCell)
            refs[refs[cell].nextDynEntInCell].prevDynEntInCell = ref;
        refs[cell].nextDynEntInCell = ref;
        g_world->dynEntFirstCellRef[type][dynEntId] = ref;
    });
    R_LinkDynEntToPrimaryLights(dynEntId, type, mins, maxs);
}

// ---- everything in a box, for dynamic lights ----

static bool BoxesTouch(const float *minsA, const float *maxsA, const float *minsB, const float *maxsB)
{
    for (int32_t i = 0; i < 3; ++i)
        if (minsA[i] > maxsB[i] || maxsA[i] < minsB[i])
            return false;
    return true;
}

template <typename Visit>
static void R_VisitTreesInBox_r(const GfxAabbTree &tree, const float *mins, const float *maxs, const Visit &visit)
{
    if (!BoxesTouch(tree.mins, tree.maxs, mins, maxs))
        return;
    for (int32_t i = 0; i < tree.childCount; ++i)
        R_VisitTreesInBox_r(tree.children[i], mins, maxs, visit);
    if (!tree.childCount)
        visit(tree);
}

template <typename T>
static void SortUnique(std::vector<T> *values)
{
    std::sort(values->begin(), values->end());
    values->erase(std::unique(values->begin(), values->end()), values->end());
}

// jb_mp_s: 0x10368930, 0x103677A0
void R_BoxSurfaces(const float *mins, const float *maxs, std::vector<uint32_t> *surfaces)
{
    const auto add = [&](int32_t first, int32_t count) {
        for (int32_t i = 0; i < count; ++i)
        {
            const uint32_t index = g_world->sortedSurfIndex[first + i];
            const GfxSurface &surface = g_world->surfaces[index];
            if (BoxesTouch(surface.bounds[0], surface.bounds[1], mins, maxs))
                surfaces->push_back(index);
        }
    };
    R_FilterBoxIntoCells(mins, maxs, false, [&](uint32_t cellIndex) {
        const GfxCell &cell = g_world->cells[cellIndex];
        if (cell.aabbTree)
            R_VisitTreesInBox_r(*cell.aabbTree, mins, maxs, [&](const GfxAabbTree &tree) { add(tree.startSurfIndex, tree.surfaceCount); });
        for (int32_t i = 0; i < cell.cullGroupCount; ++i)
            add(g_world->cullGroups[cell.cullGroups[i]].startSurfIndex, g_world->cullGroups[cell.cullGroups[i]].surfaceCount);
    });
    SortUnique(surfaces);
}

// jb_mp_s: 0x10369640
void R_BoxStaticModels(const float *mins, const float *maxs, std::vector<uint32_t> *models)
{
    R_FilterBoxIntoCells(mins, maxs, false, [&](uint32_t cellIndex) {
        const GfxCell &cell = g_world->cells[cellIndex];
        if (!cell.aabbTree)
            return;
        R_VisitTreesInBox_r(*cell.aabbTree, mins, maxs, [&](const GfxAabbTree &tree) {
            for (int32_t i = 0; i < tree.smodelIndexCount; ++i)
            {
                const GfxStaticModelInst &inst = g_world->smodelInsts[tree.smodelIndexes[i]];
                if (BoxesTouch(inst.mins, inst.maxs, mins, maxs))
                    models->push_back(tree.smodelIndexes[i]);
            }
        });
    });
    SortUnique(models);
}

} // namespace qos
