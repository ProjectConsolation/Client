#include "phys_main.h"

#include <unordered_map>
#include <vector>

#include "qcommon/cm_public.h"

// The shapes of models, brushes and dynamic entities.

namespace qos
{

constexpr float MIN_BOX_SIZE = 1.25f;
constexpr int MAX_HULLS = 200;
constexpr int MAX_HULL_SOURCE_POINTS = 6144;

template <typename T>
static T *create_geom(phys_free_list<T> &pool, uintptr_t id, int surfaceType, bool temporary)
{
    T *geom = temporary ? g_broad_phase->m_transient.allocate<T>() : pool.add();
    if (!geom)
        return nullptr;
    if (temporary)
        geom->m_flags |= gjk_base_t::FLAG_TEMP_ALLOCATION;
    geom->m_id = id;
    geom->m_surface_type = surfaceType;
    return geom;
}

// ---- surface types ----

static int32_t surface_type_of(int32_t surfaceFlags) { return (surfaceFlags >> 20) & 0x1F; }

int32_t Phys_GetModelSurfaceType(const XModel *model)
{
    return model->collSurfs ? surface_type_of(model->collSurfs->surfFlags) : DEFAULT_SURFACE_TYPE;
}

int32_t Phys_GetBrushSurfaceType(const cbrush_t *brush) { return surface_type_of(cm->materials[brush->axialMaterialNum[0][0]].surfaceFlags); }

// jb_mp_s: 0x102E6670
int32_t Phys_GetDynEntSurfaceType(const DynEntityDef *def)
{
    if (def->xModel)
        return def->xModel->collSurfs ? surface_type_of(def->xModel->collSurfs->surfFlags) : 0;
    return surface_type_of((int32_t)CM_ModelSurfaceFlags(def->brushModel));
}

// ---- boxes and capsules ----

// jb_mp_s: 0x101C48F0
void Phys_MakeMinBounds(float *mins, float *maxs)
{
    for (int i = 0; i < 3; ++i)
    {
        const float size = maxs[i] - mins[i];
        if (size < MIN_BOX_SIZE)
        {
            const float grow = (MIN_BOX_SIZE - size) * 0.5f;
            mins[i] -= grow;
            maxs[i] += grow;
        }
    }
}

// jb_mp_s: 0x101C5370 and 0x101C4F20
gjk_base_t *Phys_CreateBoxGeom(const float *mins, const float *maxs, uintptr_t id, int32_t surfaceType, bool temporary)
{
    gjk_aabb_t *geom = create_geom(g_phys_geom_pools.m_aabbs, id, surfaceType, temporary);
    if (!geom)
        return nullptr;
    geom->m_center = phys_vec3(mins) * 0.5f + phys_vec3(maxs) * 0.5f;
    geom->m_dims = phys_vec3(maxs) * 0.5f - phys_vec3(mins) * 0.5f;
    return geom;
}

// jb_mp_s: 0x101C52A0
gjk_base_t *Phys_CreateCapsuleGeom(const phys_vec3 &center, int32_t axis, float radius, float halfLength, uintptr_t id)
{
    gjk_double_sphere_t *geom = create_geom(g_phys_geom_pools.m_double_spheres, id, 7, false);
    if (!geom)
        return nullptr;
    phys_vec3 p1 = center;
    phys_vec3 p2 = center;
    p1[axis] -= halfLength;
    p2[axis] += halfLength;
    geom->set_capsule(p1, p2, radius);
    return geom;
}

// jb_mp_s: 0x101C4E90
static gjk_base_t *create_brush_geom(const cbrush_t *brush, const float (*verts)[3], int vertCount, uintptr_t id, int surfaceType, bool temporary)
{
    if (vertCount <= 0)
        return nullptr; // SUQOS: DEVIATION - the DLL reads a point that is not there
    gjk_brush_t *geom = create_geom(g_phys_geom_pools.m_brushes, id, surfaceType, temporary);
    if (!geom)
        return nullptr;
    geom->m_verts = verts;
    geom->m_vert_count = vertCount;
    geom->m_brush = brush;
    return geom;
}

// jb_mp_s: 0x101C51C0 and 0x101C4CE0
static gjk_base_t *create_cylinder_geom(const PhysGeomInfo &info, uintptr_t id, int surfaceType, bool temporary)
{
    gjk_cylinder_t *geom = create_geom(g_phys_geom_pools.m_cylinders, id, surfaceType, temporary);
    if (!geom)
        return nullptr;
    geom->m_direction = 0;
    geom->m_half_height = info.halfLengths[0];
    geom->m_radius = info.halfLengths[1];
    geom->m_xform.x = phys_vec3(info.orientation[0]);
    geom->m_xform.y = phys_vec3(info.orientation[1]);
    geom->m_xform.z = phys_vec3(info.orientation[2]);
    geom->m_xform.w = phys_vec3(info.offset);
    return geom;
}

// A list that only has one shape is that shape.
static gjk_base_t *unwrap_list(gjk_geom_list_t *list)
{
    gjk_base_t *first = list->m_first_geom;
    if (!first || first->m_next_geom)
        return list;
    list->m_first_geom = nullptr;
    phys_geom_destroy(list);
    return first;
}

// ---- hulls of models ----

struct hull_entry
{
    phys_hull hull;
    int refCount = 0;
    int lastTemporaryUse = -1; // the time of the step
};
static hull_entry s_hulls[MAX_HULLS];
static std::unordered_map<const XModel *, hull_entry *> s_hullTable;

// The C runtime's rand, so that a model always gets the same hull.
struct hull_random
{
    uint32_t state = 0x56B;
    float next()
    {
        state = state * 214013u + 2531011u;
        return (float)((state >> 16) & 0x7FFF) / 32767.0f - 0.5f;
    }
};

// The vertices of the collision LOD, or when they are very many the extremes in 32 directions.
// jb_mp_s: 0x101C4A50
static void collect_model_points(const XModel *model, std::vector<phys_vec3> &points)
{
    const XModelLodInfo &lod = model->lodInfo[model->collLod];
    const XSurface *surfs = &model->surfs[lod.surfIndex];
    int total = 0;
    for (int i = 0; i < lod.numsurfs; ++i)
        total += surfs[i].vertCount;
    if (total < MAX_HULL_SOURCE_POINTS)
    {
        for (int i = 0; i < lod.numsurfs; ++i)
        {
            for (int v = 0; v < surfs[i].vertCount; ++v)
                points.push_back(phys_vec3(surfs[i].verts0[v].xyz));
        }
        return;
    }
    hull_random random;
    for (int n = 0; n < 32; ++n)
    {
        phys_vec3 dir;
        dir.x = random.next();
        dir.y = random.next();
        dir.z = random.next();
        // jb_mp_s: 0x101C4570
        phys_vec3 best;
        float bestDot = -100000000.0f;
        for (int i = 0; i < lod.numsurfs; ++i)
        {
            for (int v = 0; v < surfs[i].vertCount; ++v)
            {
                const phys_vec3 p(surfs[i].verts0[v].xyz);
                const float d = phys_dot(p, dir);
                if (d > bestDot)
                {
                    bestDot = d;
                    best = p;
                }
            }
        }
        points.push_back(best);
    }
}

// Null when all are in use.
// jb_mp_s: 0x101C5730
static const phys_hull *get_model_hull(const XModel *model, bool temporary)
{
    hull_entry *entry = nullptr;
    const auto it = s_hullTable.find(model);
    if (it != s_hullTable.end())
        entry = it->second;
    else
    {
        for (hull_entry &e : s_hulls)
        {
            if (!e.hull.m_owner)
            {
                entry = &e;
                break;
            }
        }
        for (int i = 0; !entry && i < MAX_HULLS; ++i)
        {
            if (!s_hulls[i].refCount && s_hulls[i].lastTemporaryUse != Phys_GetTime())
                entry = &s_hulls[i];
        }
        if (!entry)
            return nullptr;
        if (entry->hull.m_owner)
            s_hullTable.erase((const XModel *)entry->hull.m_owner);
        *entry = hull_entry();

        std::vector<phys_vec3> points;
        collect_model_points(model, points);
        const int count = points.empty() ? 0 : phys_reduce_hull_points(points.data(), (int)points.size(), 0.0099999998f, MAX_HULL_POINTS);
        for (int i = 0; i < count && i < MAX_HULL_POINTS; ++i)
            entry->hull.m_points[entry->hull.m_point_count++] = points[(size_t)i];
        entry->hull.m_owner = model;
        s_hullTable[model] = entry;
    }
    if (temporary)
        entry->lastTemporaryUse = Phys_GetTime();
    else
        ++entry->refCount;
    return &entry->hull;
}

void Phys_ReleaseHull(const phys_hull *hull)
{
    const auto it = s_hullTable.find((const XModel *)hull->m_owner);
    if (it != s_hullTable.end() && it->second->refCount > 0)
        --it->second->refCount;
}

void Phys_ShutdownHulls()
{
    s_hullTable.clear();
    for (hull_entry &entry : s_hulls)
        entry = hull_entry();
}

// ---- models ----

// A model of one triangle has no shape.
static bool has_collision_triangles(const XModel *model)
{
    if (model->collLod < 0)
        return false; // SUQOS: DEVIATION - the DLL reads what is in front of the first LOD
    const XModelLodInfo &lod = model->lodInfo[model->collLod];
    return lod.numsurfs >= 1 && (lod.numsurfs != 1 || model->surfs[lod.surfIndex].vertCount > 3);
}

int32_t Phys_CountModelGeoms(const XModel *model)
{
    if (model->physGeoms && model->physGeoms->count)
        return (int32_t)model->physGeoms->count;
    return has_collision_triangles(model) ? 1 : 0;
}

// jb_mp_s: 0x101C5A70
static void add_model_geoms(gjk_geom_list_t *list, const XModel *model, uintptr_t &id, bool temporary)
{
    const int surfaceType = Phys_GetModelSurfaceType(model);
    if (model->physGeoms && model->physGeoms->count)
    {
        for (uint32_t i = 0; i < model->physGeoms->count; ++i)
        {
            const PhysGeomInfo &info = model->physGeoms->geoms[i];
            gjk_base_t *geom;
            if (info.brush)
                geom = create_brush_geom(nullptr, info.brush->verts, info.brush->numverts, id, surfaceType, temporary);
            else if (info.type == 1)
            {
                float mins[3];
                float maxs[3];
                for (int k = 0; k < 3; ++k)
                {
                    mins[k] = info.offset[k] - info.halfLengths[k];
                    maxs[k] = info.offset[k] + info.halfLengths[k];
                }
                geom = Phys_CreateBoxGeom(mins, maxs, id, surfaceType, temporary);
            }
            else
                geom = create_cylinder_geom(info, id, surfaceType, temporary);
            if (geom)
                list->add_geom(geom);
            ++id;
        }
        return;
    }
    if (!has_collision_triangles(model))
        return;
    gjk_base_t *geom = nullptr;
    // jb_mp_s: 0x101C59E0
    if (const phys_hull *hull = get_model_hull(model, temporary))
    {
        gjk_hull_t *hullGeom = hull->m_point_count ? create_geom(g_phys_geom_pools.m_hulls, id, surfaceType, temporary) : nullptr;
        if (hullGeom)
        {
            hullGeom->m_hull = hull;
            geom = hullGeom;
        }
        else if (!temporary)
            Phys_ReleaseHull(hull);
    }
    if (!geom)
    {
        float mins[3] = {model->mins[0], model->mins[1], model->mins[2]};
        float maxs[3] = {model->maxs[0], model->maxs[1], model->maxs[2]};
        Phys_MakeMinBounds(mins, maxs);
        geom = Phys_CreateBoxGeom(mins, maxs, id, surfaceType, temporary);
    }
    if (geom)
        list->add_geom(geom);
    ++id;
}

// Null when no model has triangles.
// jb_mp_s: 0x10114330 and 0x101C5DC0
gjk_base_t *Phys_CreateModelsGeom(const XModel *const *models, int32_t count, uintptr_t id, bool temporary)
{
    gjk_geom_list_t *list = create_geom(g_phys_geom_pools.m_lists, id, DEFAULT_SURFACE_TYPE, temporary);
    if (!list)
        return nullptr;
    for (int32_t i = 0; i < count; ++i)
        add_model_geoms(list, models[i], id, temporary);
    if (!list->m_first_geom)
    {
        phys_geom_destroy(list); // SUQOS: DEVIATION - the DLL makes a body with an empty list, whose bounds are not set
        return nullptr;
    }
    return unwrap_list(list);
}

gjk_base_t *Phys_CreateModelGeom(const XModel *model, uintptr_t id, bool temporary) { return Phys_CreateModelsGeom(&model, 1, id, temporary); }

// ---- brush models ----

static bool is_physics_contents(int32_t contents) { return (contents & PHYS_CONTENTS_MASK) != 0 && (contents & 0x20) == 0; }

// jb_mp_s: 0x101C42C0
static int32_t count_brushes(const cLeafBrushNode_t *node, bool temporary)
{
    if (temporary && !is_physics_contents(node->contents))
        return 0;
    if (node->leafBrushCount > 0)
        return node->leafBrushCount;
    int32_t count = 0;
    if (node->leafBrushCount)
        count = count_brushes(node + 1, temporary);
    for (const uint16_t offset : node->data.children.childOffset)
    {
        if (offset)
            count += count_brushes(node + offset, temporary);
    }
    return count;
}

// jb_mp_s: 0x101C50C0
static void add_brushes(gjk_geom_list_t *list, const cLeafBrushNode_t *node, uintptr_t &id, bool temporary)
{
    if (temporary && !is_physics_contents(node->contents))
        return;
    if (node->leafBrushCount > 0)
    {
        for (int i = 0; i < node->leafBrushCount; ++i)
        {
            const cbrush_t *brush = &cm->brushes[node->data.leaf.brushes[i]];
            if (gjk_base_t *geom = create_brush_geom(brush, brush->verts, brush->numverts, ++id, Phys_GetBrushSurfaceType(brush), temporary))
                list->add_geom(geom);
        }
        return;
    }
    if (node->leafBrushCount)
    {
        ++id;
        add_brushes(list, node + 1, id, temporary);
    }
    for (const uint16_t offset : node->data.children.childOffset)
    {
        if (offset)
            add_brushes(list, node + offset, id, temporary);
    }
}

// jb_mp_s: 0x101C5050
int32_t Phys_CountBrushModelGeoms(uint32_t brushModel, bool temporary)
{
    const cLeafBrushNode_t *node = &cm->leafbrushNodes[CM_ClipHandleToModel(brushModel)->leaf.leafBrushNode];
    if (temporary && !is_physics_contents(node->contents))
        return 0;
    if (!node->leafBrushCount)
        return 1;
    const int32_t count = count_brushes(node, temporary);
    return count <= 1 && node->leafBrushCount != -1 ? 1 : count;
}

// jb_mp_s: 0x101C58A0 and 0x101C54A0
gjk_base_t *Phys_CreateBrushModelGeom(uint32_t brushModel, uintptr_t id, bool temporary)
{
    const cmodel_t *model = CM_ClipHandleToModel(brushModel);
    const cLeafBrushNode_t *node = &cm->leafbrushNodes[model->leaf.leafBrushNode];
    if (temporary && !is_physics_contents(node->contents))
        return nullptr;
    if (!node->leafBrushCount)
    {
        // No brushes: a small box in the middle.
        gjk_aabb_t *geom = create_geom(g_phys_geom_pools.m_aabbs, id, DEFAULT_SURFACE_TYPE, temporary);
        if (geom)
        {
            geom->m_center = phys_vec3(model->mins) * 0.5f + phys_vec3(model->maxs) * 0.5f;
            geom->m_dims = {2.0f, 2.0f, 2.0f};
        }
        return geom;
    }
    if (count_brushes(node, temporary) <= 1 && node->leafBrushCount > 0)
    {
        const cbrush_t *brush = &cm->brushes[node->data.leaf.brushes[0]];
        return create_brush_geom(brush, brush->verts, brush->numverts, id, Phys_GetBrushSurfaceType(brush), temporary);
    }
    gjk_geom_list_t *list = create_geom(g_phys_geom_pools.m_lists, id, 0, temporary);
    if (!list)
        return nullptr;
    ++id;
    add_brushes(list, node, id, temporary);
    if (list->m_first_geom)
        return list;
    phys_geom_destroy(list);
    return nullptr;
}

// ---- dynamic entities ----

// jb_mp_s: 0x102E3420
void Phys_GetDynEntBounds(const DynEntityDef *def, float *mins, float *maxs)
{
    if (!def->xModel)
    {
        CM_ModelBounds(def->brushModel, mins, maxs);
        return;
    }
    for (int i = 0; i < 3; ++i)
    {
        mins[i] = def->xModel->mins[i];
        maxs[i] = def->xModel->maxs[i];
    }
}

// jb_mp_s: 0x101C5CE0
gjk_base_t *Phys_CreateDynEntGeom(const DynEntityDef *def, bool temporary)
{
    const uintptr_t id = (uintptr_t)def;
    if (def->physicsBrushModel)
        return Phys_CreateBrushModelGeom(def->physicsBrushModel, id, temporary);
    if (def->xModel)
        return Phys_CreateModelGeom(def->xModel, id, temporary);
    float mins[3];
    float maxs[3];
    Phys_GetDynEntBounds(def, mins, maxs);
    Phys_MakeMinBounds(mins, maxs);
    return Phys_CreateBoxGeom(mins, maxs, id, Phys_GetDynEntSurfaceType(def), temporary);
}

} // namespace qos
