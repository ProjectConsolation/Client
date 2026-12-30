#include "phys_main.h"

#include <vector>

#include "qcommon/cm_public.h"

// What of the map and of its entities physics objects can touch.

namespace qos
{

constexpr float MAX_BRUSH_SIZE = 1400.0f;
constexpr int MAX_FOUND = 512;
constexpr int ENTITY_BODY_FRAMES = 3;
constexpr int MAX_GEOMS_PER_OBJECT = 30;

static phys_mat44 s_identity; // shapes of the map are already in the world

static void set_static_bpi(broad_phase_info *bpi, rigid_body *rb, const phys_mat44 *rbToWorld, phys_mat44 *cgToWorld, const phys_mat44 *cgToRb,
                           const gjk_base_t *geom, int surfaceType)
{
    bpi->set(rb, rbToWorld, cgToWorld, cgToRb, geom, surfaceType);
    bpi->m_flags &= ~(uint32_t)broad_phase_base::BPI_FLAG_CALC_CG_TO_WORLD;
}

// ---- brushes and triangles ----

struct world_query
{
    float mins[3];
    float maxs[3];
    std::vector<const cbrush_t *> brushes;
    std::vector<const CollisionAabbTree *> partitions;

    template <typename T>
    static void add(std::vector<const T *> &list, const T *item)
    {
        if (list.size() >= MAX_FOUND)
            return;
        for (const T *other : list)
        {
            if (other == item)
                return;
        }
        list.push_back(item);
    }
};

// Calls found with each brush in the box and the contents of its node.
// jb_mp_s: 0x101BC160
template <typename Found>
static void visit_brushes(const cLeafBrushNode_t *node, const float *mins, const float *maxs, Found found)
{
    for (;;)
    {
        if (!(node->contents & PHYS_CONTENTS_MASK))
            return;
        if (node->leafBrushCount > 0)
        {
            for (int i = 0; i < node->leafBrushCount; ++i)
            {
                const cbrush_t *b = &cm->brushes[node->data.leaf.brushes[i]];
                if ((b->contents & PHYS_CONTENTS_MASK) && mins[0] <= b->maxs[0] && mins[1] <= b->maxs[1] && mins[2] <= b->maxs[2] &&
                    b->mins[0] <= maxs[0] && b->mins[1] <= maxs[1] && b->mins[2] <= maxs[2])
                    found(b, node->contents);
            }
            return;
        }
        if (node->leafBrushCount)
            visit_brushes(node + 1, mins, maxs, found);
        const cLeafBrushNodeChildren_t &children = node->data.children;
        if (mins[node->axis] <= children.dist)
        {
            if (maxs[node->axis] >= children.dist)
                visit_brushes(node + children.childOffset[0], mins, maxs, found);
            node += children.childOffset[1];
        }
        else
            node += children.childOffset[0];
    }
}

// jb_mp_s: 0x101BC310. A partition can be in several trees, but is only taken once.
static void visit_partitions(const CollisionAabbTree *tree, world_query &query)
{
    for (int i = 0; i < 3; ++i)
    {
        if (query.mins[i] > tree->origin[i] + tree->halfSize[i] || tree->origin[i] - tree->halfSize[i] > query.maxs[i])
            return;
    }
    if (tree->childCount)
    {
        for (int i = 0; i < tree->childCount; ++i)
            visit_partitions(&cm->aabbTrees[tree->u.firstChildIndex + i], query);
        return;
    }
    for (const CollisionAabbTree *other : query.partitions)
    {
        if (other->u.partitionIndex == tree->u.partitionIndex)
            return;
    }
    world_query::add(query.partitions, tree);
}

// jb_mp_s: 0x101BC570, 0x101BC440 and 0x101BC4F0
static void collect_world(world_query &query)
{
    uint16_t leafs[1024];
    int32_t lastLeaf = 0;
    const int32_t count = CM_BoxLeafnums(query.mins, query.maxs, leafs, 1024, &lastLeaf);
    for (int32_t i = 0; i < count; ++i)
    {
        const cLeaf_t *leaf = &cm->leafs[leafs[i]];
        if ((leaf->brushContents & PHYS_CONTENTS_MASK) && leaf->leafBrushNode)
        {
            bool touches = true;
            for (int k = 0; k < 3; ++k)
                touches = touches && leaf->mins[k] < query.maxs[k] && query.mins[k] < leaf->maxs[k];
            if (touches)
                visit_brushes(&cm->leafbrushNodes[leaf->leafBrushNode], query.mins, query.maxs,
                              [&query](const cbrush_t *brush, int32_t) { world_query::add(query.brushes, brush); });
        }
        if (leaf->terrainContents & PHYS_CONTENTS_MASK)
        {
            for (int k = 0; k < leaf->collAabbCount; ++k)
            {
                const CollisionAabbTree *tree = &cm->aabbTrees[leaf->firstCollAabbIndex + k];
                if (cm->materials[tree->materialIndex].contentFlags & PHYS_CONTENTS_MASK)
                    visit_partitions(tree, query);
            }
        }
    }
}

static void add_world_brush(const cbrush_t *brush, const world_query &query, broad_phase_environment &env)
{
    broad_phase_memory &bpm = *g_broad_phase;
    rigid_body *world = &g_physics_system->m_environment_rigid_body;
    const int surfaceType = Phys_GetBrushSurfaceType(brush);
    float size = 0.0f;
    for (int i = 0; i < 3; ++i)
        size = brush->maxs[i] - brush->mins[i] > size ? brush->maxs[i] - brush->mins[i] : size;
    if (!brush->numsides && size > MAX_BRUSH_SIZE)
    {
        // A huge box: only the part that is near, for the precision of GJK. Another query has another part.
        float mins[3];
        float maxs[3];
        for (int i = 0; i < 3; ++i)
        {
            mins[i] = brush->mins[i] < query.mins[i] ? query.mins[i] : brush->mins[i];
            maxs[i] = query.maxs[i] < brush->maxs[i] ? query.maxs[i] : brush->maxs[i];
        }
        gjk_base_t *geom = Phys_CreateBoxGeom(mins, maxs, (uintptr_t)brush, surfaceType, true);
        broad_phase_info *bpi = geom ? bpm.m_transient.allocate<broad_phase_info>() : nullptr;
        if (!bpi)
            return;
        bpi->m_flags = broad_phase_base::FLAG_STATIC_BPI;
        set_static_bpi(bpi, world, &s_identity, &s_identity, &s_identity, geom, surfaceType);
        bpi->prolog();
        env.add(bpi);
        return;
    }
    broad_phase_info *bpi = bpm.find_env_bpi(brush);
    if (!bpi)
    {
        if (brush->numverts <= 0)
            return; // SUQOS: DEVIATION - the DLL reads a point that is not there
        gjk_brush_t *geom = bpm.m_transient.allocate<gjk_brush_t>();
        bpi = geom ? bpm.create_env_bpi(brush) : nullptr;
        if (!bpi)
            return;
        geom->m_flags |= gjk_base_t::FLAG_TEMP_ALLOCATION;
        geom->m_verts = brush->verts;
        geom->m_vert_count = brush->numverts;
        geom->m_brush = brush;
        geom->m_id = (uintptr_t)brush;
        geom->m_surface_type = surfaceType;
        set_static_bpi(bpi, world, &s_identity, &s_identity, &s_identity, geom, surfaceType);
        bpi->prolog();
    }
    env.add(bpi);
}

static void add_world_partition(const CollisionAabbTree *tree, broad_phase_environment &env)
{
    broad_phase_memory &bpm = *g_broad_phase;
    const CollisionPartition *partition = &cm->partitions[tree->u.partitionIndex];
    broad_phase_info *bpi = bpm.find_env_bpi(partition);
    if (!bpi)
    {
        if (partition->nuinds <= 0)
            return;
        gjk_partition_t *geom = bpm.m_transient.allocate<gjk_partition_t>();
        bpi = geom ? bpm.create_env_bpi(partition) : nullptr;
        if (!bpi)
            return;
        const int surfaceType = (cm->materials[tree->materialIndex].surfaceFlags >> 20) & 0x1F;
        geom->m_flags |= gjk_base_t::FLAG_TEMP_ALLOCATION;
        geom->m_verts = cm->verts;
        geom->m_indices = &cm->uinds[partition->fuind];
        geom->m_index_count = partition->nuinds;
        geom->m_id = (uintptr_t)partition;
        geom->m_surface_type = surfaceType;
        set_static_bpi(bpi, &g_physics_system->m_environment_rigid_body, &s_identity, &s_identity, &s_identity, geom, surfaceType);
        bpi->prolog();
    }
    env.add(bpi);
}

// ---- objects ----

struct static_pose
{
    rigid_body *rb;
    const phys_mat44 *rbToWorld;
    phys_mat44 *cgToWorld;
    const phys_mat44 *cgToRb;
};

// One shape, or a group of them.
static void add_object(broad_phase_environment &env, const void *key, const static_pose &pose, int32_t geomCount,
                       gjk_base_t *(*create)(const void *), const void *context, void (*activate)(void *), void *activateData)
{
    if (geomCount < 1)
        return;
    broad_phase_memory &bpm = *g_broad_phase;
    if (geomCount == 1)
    {
        broad_phase_info *bpi = bpm.find_env_bpi(key);
        if (!bpi)
        {
            const gjk_base_t *geom = create(context);
            if (geom && geom->m_type == GJK_GEOM_LIST)
                geom = static_cast<const gjk_geom_list_t *>(geom)->m_first_geom;
            bpi = geom ? bpm.create_env_bpi(key) : nullptr;
            if (!bpi)
                return;
            set_static_bpi(bpi, pose.rb, pose.rbToWorld, pose.cgToWorld, pose.cgToRb, geom, geom->m_surface_type);
            if (activate)
            {
                bpi->m_flags |= broad_phase_base::BPI_FLAG_ACTIVATE;
                bpi->m_activate = activate;
                bpi->m_activate_userdata = activateData;
            }
            bpi->prolog();
        }
        env.add(bpi);
        return;
    }
    if (geomCount > MAX_GEOMS_PER_OBJECT && physHooks.warning)
        physHooks.warning("PHYSICS: Too many geoms for this entity\n");
    broad_phase_group *bpg = bpm.find_env_bpg(key);
    if (!bpg)
    {
        const gjk_base_t *geom = create(context);
        if (!geom || geom->m_type != GJK_GEOM_LIST)
            return;
        const gjk_geom_list_t *list = static_cast<const gjk_geom_list_t *>(geom);
        broad_phase_info *bpis = nullptr;
        bpg = bpm.create_env_bpg(key, list->m_geom_count, &bpis);
        if (!bpg)
            return;
        int i = 0;
        for (const gjk_base_t *child = list->m_first_geom; child; child = child->m_next_geom)
            set_static_bpi(&bpis[i++], pose.rb, pose.rbToWorld, pose.cgToWorld, pose.cgToRb, child, child->m_surface_type);
        if (activate)
        {
            bpg->m_flags |= broad_phase_base::BPG_FLAG_ACTIVATE;
            bpg->m_activate = activate;
            bpg->m_activate_userdata = activateData;
        }
        bpg->prolog();
    }
    env.add(bpg);
}

// jb_mp_s: 0x101BD040, its part for dynamic entities
void Phys_AddStaticObject(broad_phase_environment &env, const void *key, const phys_mat44 &pose, int32_t geomCount,
                          gjk_base_t *(*create)(const void *context), const void *context, void (*activate)(void *), void *activateData)
{
    phys_mat44 *mat = g_broad_phase->m_transient.allocate<phys_mat44>();
    if (!mat)
        return;
    *mat = pose;
    add_object(env, key, {&g_physics_system->m_environment_rigid_body, &s_identity, mat, mat}, geomCount, create, context, activate, activateData);
}

// ---- entities ----

// A moving entity gets a body that pushes others, for as long as something is near it.
struct entity_body
{
    user_rigid_body *rb = nullptr;
    int32_t entnum = 0;
    const void *id = nullptr;
    int framesLeft = 0;
};
static std::vector<entity_body> s_entityBodies;

static phys_mat44 entity_pose(const PhysEntity &entity)
{
    phys_mat44 m = phys_angles_to_mat(entity.angles);
    m.w = phys_vec3(entity.origin);
    return m;
}

// jb_mp_s: 0x1044CD60
static void update_conveyor(const entity_body &body, const PhysEntity &entity)
{
    if (entity.pushesOnly)
    {
        body.rb->m_flags |= rigid_body::FLAG_USER_NO_MOVE;
        body.rb->set_t_vel(phys_vec3(entity.velocity));
    }
    else
        body.rb->m_flags &= ~(uint32_t)rigid_body::FLAG_USER_NO_MOVE;
}

static gjk_base_t *create_entity_geom(const void *context)
{
    const PhysEntity &entity = *(const PhysEntity *)context;
    return Phys_CreateModelsGeom(entity.models, entity.modelCount, (uintptr_t)entity.id, true);
}

// The brushes of a brush model one by one, so that a train is not tested as a whole.
// jb_mp_s: 0x101BC990 and 0x101BC830
static void add_brush_model_entity(broad_phase_environment &env, const PhysEntity &entity, const static_pose &pose, const phys_vec3 &mins,
                                   const phys_vec3 &maxs)
{
    const phys_mat44 &m = *pose.cgToWorld;
    const phys_vec3 half = (maxs - mins) * 0.5f;
    const phys_vec3 center = phys_full_inv_multiply(m, (mins + maxs) * 0.5f);
    const auto extent = [&half](const phys_vec3 &axis) { return std::fabs(axis.x) * half.x + std::fabs(axis.y) * half.y + std::fabs(axis.z) * half.z; };
    const phys_vec3 size(extent(m.x), extent(m.y), extent(m.z));
    const phys_vec3 localMins = center - size;
    const phys_vec3 localMaxs = center + size;
    const cLeafBrushNode_t *node = &cm->leafbrushNodes[CM_ClipHandleToModel(entity.brushModel)->leaf.leafBrushNode];
    visit_brushes(node, &localMins.x, &localMaxs.x, [&](const cbrush_t *brush, int32_t contents) {
        if ((contents & 0x20) || brush->numverts <= 0) // one such brush in the node is enough
            return;
        broad_phase_memory &bpm = *g_broad_phase;
        const uintptr_t id = bpm.get_geom_id(brush, entity.id);
        broad_phase_info *bpi = bpm.find_env_bpi((const void *)id);
        if (!bpi)
        {
            gjk_brush_t *geom = bpm.m_transient.allocate<gjk_brush_t>();
            bpi = geom ? bpm.create_env_bpi((const void *)id) : nullptr;
            if (!bpi)
                return;
            geom->m_flags |= gjk_base_t::FLAG_TEMP_ALLOCATION;
            geom->m_verts = brush->verts;
            geom->m_vert_count = brush->numverts;
            geom->m_brush = brush;
            geom->m_id = id;
            geom->m_surface_type = Phys_GetBrushSurfaceType(brush);
            set_static_bpi(bpi, pose.rb, pose.rbToWorld, pose.cgToWorld, pose.cgToRb, geom, geom->m_surface_type);
            bpi->prolog();
        }
        env.add(bpi);
    });
}

// jb_mp_s: 0x1044D1B0 and 0x101BCE20
static void add_entity(broad_phase_environment &env, int32_t entnum, const phys_vec3 &mins, const phys_vec3 &maxs)
{
    PhysEntity entity{};
    if (!physHooks.getEntity || !physHooks.getEntity(entnum, &entity))
        return;
    entity_body *body = nullptr;
    for (entity_body &b : s_entityBodies)
    {
        if (b.id == entity.id)
            body = &b;
    }
    if (body)
    {
        if (entity.moves)
            body->framesLeft = ENTITY_BODY_FRAMES;
    }
    else if (entity.moves)
    {
        if (user_rigid_body *rb = g_physics_system->m_user_rigid_bodies.add())
        {
            s_entityBodies.push_back({rb, entnum, entity.id, ENTITY_BODY_FRAMES});
            body = &s_entityBodies.back();
            rb->set(entity_pose(entity), g_physics_system->m_in_collision, g_physics_system->get_step_delta_t());
        }
    }

    static_pose pose;
    if (body)
    {
        update_conveyor(*body, entity);
        pose = {body->rb, &body->rb->m_mat, &body->rb->m_mat, &PHYS_IDENTITY};
    }
    else
    {
        phys_mat44 *mat = g_broad_phase->m_transient.allocate<phys_mat44>();
        if (!mat)
            return;
        *mat = entity_pose(entity);
        pose = {&g_physics_system->m_environment_rigid_body, &s_identity, mat, mat};
    }
    if (!entity.modelCount)
    {
        add_brush_model_entity(env, entity, pose, mins, maxs);
        return;
    }
    int32_t geomCount = 0;
    for (int32_t i = 0; i < entity.modelCount; ++i)
        geomCount += Phys_CountModelGeoms(entity.models[i]);
    add_object(env, entity.id, pose, geomCount, create_entity_geom, &entity, nullptr, nullptr);
}

// Before a frame: where the entities are now is where their bodies go.
// jb_mp_s: 0x1044CDE0
void Phys_UpdateEntityBodies()
{
    for (size_t i = 0; i < s_entityBodies.size();)
    {
        entity_body &body = s_entityBodies[i];
        PhysEntity entity{};
        if (--body.framesLeft > 0 && physHooks.getEntity && physHooks.getEntity(body.entnum, &entity) && entity.id == body.id)
        {
            body.rb->m_dictator_mat = entity_pose(entity);
            body.rb->m_dictator = &body.rb->m_dictator_mat;
            update_conveyor(body, entity);
            ++i;
            continue;
        }
        g_physics_system->destroy_user_rigid_body(body.rb);
        s_entityBodies.erase(s_entityBodies.begin() + (ptrdiff_t)i);
    }
}

void Phys_ShutdownEntityBodies() { s_entityBodies.clear(); }

// ---- the query ----

// jb_mp_s: 0x101BD040
void Phys_QueryEnvironment(const phys_vec3 &mins, const phys_vec3 &maxs, broad_phase_environment &env)
{
    if (cm)
    {
        world_query query;
        mins.copy_to(query.mins);
        maxs.copy_to(query.maxs);
        collect_world(query);
        for (const cbrush_t *brush : query.brushes)
            add_world_brush(brush, query, env);

        if (physHooks.areaEntities)
        {
            std::vector<int32_t> entities;
            physHooks.areaEntities(query.mins, query.maxs,
                                   [](int32_t entnum, void *context) {
                                       std::vector<int32_t> &list = *(std::vector<int32_t> *)context;
                                       if (list.size() < MAX_FOUND)
                                           list.push_back(entnum);
                                   },
                                   &entities);
            for (const int32_t entnum : entities)
                add_entity(env, entnum, mins, maxs);
        }
        for (const CollisionAabbTree *tree : query.partitions)
            add_world_partition(tree, env);
    }
    if (physDvars.entityCollision && physHooks.addDynEnts)
        physHooks.addDynEnts(mins, maxs, env);
}

} // namespace qos
