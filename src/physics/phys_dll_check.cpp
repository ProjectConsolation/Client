// suqos_physmapcheck compare <file>: runs small scenes and writes what was made and where everything is after each step,
// one JSON object a line. work/agent_render/physcmp.py makes the same scenes with the DLL's own code and compares.

#include "phys_dll_check.h"

#include <cstdarg>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "phys_main.h"
#include "qcommon/cm_public.h"

namespace qos
{

constexpr float TURN = 6.2831855f;
constexpr int32_t FRAME_MSEC = 16;

// A map of brushes and pieces of terrain, all in one leaf.
struct compare_map
{
    clipMap_t map{};
    cplane_s plane{};
    cNode_t node{};
    cLeaf_t leafs[2]{};
    cLeafBrushNode_t brushNodes[3]{}; // 1: the map, 2: the entity
    cmodel_t models[2]{};
    dmaterial_t material{};
    std::vector<uint16_t> brushIndices;
    std::vector<uint16_t> entityBrushIndices;
    std::vector<cbrush_t> brushes;
    std::vector<std::vector<phys_vec3>> brushVerts;
    std::vector<phys_vec3> verts;
    std::vector<uint16_t> indices;
    std::vector<CollisionPartition> partitions;
    std::vector<CollisionAabbTree> trees;

    void link()
    {
        plane.normal[0] = 1.0f;
        plane.dist = -100000.0f; // everything is in front
        node.plane = &plane;
        node.children[0] = -1;
        node.children[1] = -2;
        material.surfaceFlags = 5 << 20;
        material.contentFlags = 1;
        for (size_t i = 0; i < brushes.size(); ++i)
            brushes[i].verts = (float(*)[3]) & brushVerts[i][0].x;
        leafs[0].brushContents = brushes.empty() ? 0 : 1;
        leafs[0].terrainContents = partitions.empty() ? 0 : 1;
        for (int i = 0; i < 3; ++i)
        {
            leafs[0].mins[i] = -50000.0f;
            leafs[0].maxs[i] = 50000.0f;
        }
        leafs[0].leafBrushNode = 1;
        leafs[0].collAabbCount = (uint16_t)trees.size();
        brushNodes[1].leafBrushCount = (int16_t)brushes.size();
        brushNodes[1].contents = 1;
        brushNodes[1].data.leaf.brushes = brushIndices.data();
        brushNodes[2].leafBrushCount = (int16_t)entityBrushIndices.size();
        brushNodes[2].contents = 1;
        brushNodes[2].data.leaf.brushes = entityBrushIndices.data();
        models[1].leaf.leafBrushNode = 2;
        map.cmodels = models;
        map.numSubModels = 2;
        map.nodes = &node;
        map.numNodes = 1;
        map.leafs = leafs;
        map.numLeafs = 2;
        map.leafbrushNodes = brushNodes;
        map.materials = &material;
        map.brushes = brushes.data();
        map.verts = (float(*)[3])verts.data();
        map.uinds = indices.data();
        map.partitions = partitions.data();
        map.aabbTrees = trees.data();
        cm = &map;
    }
};

struct compare_random
{
    uint32_t state;
    float next(float mn, float mx)
    {
        state = state * 1664525u + 1013904223u;
        return mn + (mx - mn) * ((float)(state >> 8) / 16777216.0f);
    }
    phys_vec3 vec(float size)
    {
        const float x = next(-size, size);
        const float y = next(-size, size);
        return {x, y, next(-size, size)};
    }
    phys_vec3 unit()
    {
        phys_vec3 v;
        do
            v = vec(1.0f);
        while (phys_abs_squared(v) < 0.1f || phys_abs_squared(v) > 1.0f);
        return phys_unitize(v);
    }
    void quat(float *q)
    {
        const phys_vec3 axis = unit();
        const float angle = next(0.0f, TURN * 0.5f);
        (axis * std::sin(angle)).copy_to(q);
        q[3] = std::cos(angle);
    }
};

static FILE *s_out;
static PhysEntity s_entity; // of the scenes that have one

static std::string text(const char *format, ...)
{
    char buffer[256];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    return buffer;
}
static std::string text(const phys_vec3 &v) { return text("[%.9g,%.9g,%.9g]", v.x, v.y, v.z); }
static std::string text(const phys_mat44 &m) { return "[" + text(m.x) + "," + text(m.y) + "," + text(m.z) + "," + text(m.w) + "]"; }
static std::string text(const std::vector<phys_vec3> &list)
{
    std::string s = "[";
    for (const phys_vec3 &v : list)
        s += (s.size() > 1 ? "," : "") + text(v);
    return s + "]";
}

struct compare_scene
{
    std::unique_ptr<compare_map> map{new compare_map};
    std::vector<PhysObj *> objects;
    std::vector<std::unique_ptr<phys_hull>> hulls;
    uintptr_t nextId = 0x1000;
    int32_t time = 0;
    std::string geomText;

    explicit compare_scene(const std::string &name)
    {
        Phys_Shutdown();
        cm = nullptr;
        fprintf(s_out, "{\"case\":\"%s\"}\n", name.c_str());
    }
    ~compare_scene()
    {
        Phys_Shutdown();
        cm = nullptr;
    }

    // ---- the map ----

    // Before start(). numsides only says whether the brush is a plain box.
    void brush(const std::vector<phys_vec3> &points, uint32_t numsides, bool isEntity = false)
    {
        cbrush_t b{};
        phys_vec3 mn = points[0];
        phys_vec3 mx = points[0];
        for (const phys_vec3 &p : points)
        {
            mn = phys_min(mn, p);
            mx = phys_max(mx, p);
        }
        mn.copy_to(b.mins);
        mx.copy_to(b.maxs);
        b.contents = 1;
        b.numsides = numsides;
        b.numverts = (int32_t)points.size();
        (isEntity ? map->entityBrushIndices : map->brushIndices).push_back((uint16_t)map->brushes.size());
        map->brushes.push_back(b);
        map->brushVerts.push_back(points);
        fprintf(s_out, "{\"brush\":%s,\"mins\":%s,\"maxs\":%s,\"sides\":%u,\"entity\":%d}\n", text(points).c_str(), text(mn).c_str(), text(mx).c_str(),
                numsides, isEntity);
    }
    void box_brush(const phys_vec3 &mn, const phys_vec3 &mx, bool isEntity = false)
    {
        std::vector<phys_vec3> points;
        for (int i = 0; i < 8; ++i)
            points.push_back({i & 1 ? mx.x : mn.x, i & 2 ? mx.y : mn.y, i & 4 ? mx.z : mn.z});
        brush(points, 0, isEntity);
    }
    void terrain(const std::vector<phys_vec3> &points, const std::vector<uint16_t> &indices)
    {
        CollisionPartition partition{};
        partition.nuinds = (int32_t)indices.size();
        partition.fuind = (int32_t)map->indices.size();
        phys_vec3 mn = points[0];
        phys_vec3 mx = points[0];
        std::string list;
        for (const uint16_t i : indices)
        {
            mn = phys_min(mn, points[i]);
            mx = phys_max(mx, points[i]);
            map->indices.push_back((uint16_t)(map->verts.size() + i));
            list += (list.empty() ? "" : ",") + std::to_string(i);
        }
        map->verts.insert(map->verts.end(), points.begin(), points.end());
        CollisionAabbTree tree{};
        ((mn + mx) * 0.5f).copy_to(tree.origin);
        ((mx - mn) * 0.5f).copy_to(tree.halfSize);
        tree.u.partitionIndex = (int32_t)map->partitions.size();
        map->partitions.push_back(partition);
        map->trees.push_back(tree);
        fprintf(s_out, "{\"terrain\":%s,\"indices\":[%s]}\n", text(points).c_str(), list.c_str());
    }
    void start()
    {
        map->link();
        Phys_InitCommon();
    }

    // ---- shapes; geomText collects what the next object is made of ----

    template <typename T>
    T *geom(phys_free_list<T> &pool, const std::string &description)
    {
        T *g = pool.add();
        g->m_id = ++nextId;
        geomText += (geomText.empty() ? "{\"id\":" : ",{\"id\":") + std::to_string(nextId) + "," + description + "}";
        return g;
    }
    gjk_base_t *box(const phys_vec3 &center, const phys_vec3 &dims)
    {
        gjk_aabb_t *g = geom(g_phys_geom_pools.m_aabbs, "\"t\":\"box\",\"c\":" + text(center) + ",\"d\":" + text(dims));
        g->m_center = center;
        g->m_dims = dims;
        return g;
    }
    gjk_base_t *capsule(const phys_vec3 &center, int32_t axis, float radius, float halfLength)
    {
        geom(g_phys_geom_pools.m_double_spheres, "\"t\":\"capsule\",\"c\":" + text(center) + text(",\"axis\":%d,\"r\":%.9g,\"h\":%.9g", axis, radius, halfLength));
        g_phys_geom_pools.m_double_spheres.remove(g_phys_geom_pools.m_double_spheres.m_first);
        return Phys_CreateCapsuleGeom(center, axis, radius, halfLength, nextId);
    }
    gjk_base_t *cylinder(const phys_mat44 &xform, float radius, float halfHeight)
    {
        gjk_cylinder_t *g = geom(g_phys_geom_pools.m_cylinders, "\"t\":\"cylinder\",\"m\":" + text(xform) + text(",\"r\":%.9g,\"h\":%.9g", radius, halfHeight));
        g->m_radius = radius;
        g->m_half_height = halfHeight;
        g->m_xform = xform;
        return g;
    }
    gjk_base_t *hull(const std::vector<phys_vec3> &points)
    {
        gjk_hull_t *g = geom(g_phys_geom_pools.m_hulls, "\"t\":\"hull\",\"v\":" + text(points));
        phys_hull *h = hulls.emplace_back(new phys_hull).get();
        for (const phys_vec3 &p : points)
            h->m_points[h->m_point_count++] = p;
        g->m_hull = h;
        return g;
    }
    gjk_base_t *list(const std::vector<gjk_base_t *> &geoms)
    {
        gjk_geom_list_t *l = g_phys_geom_pools.m_lists.add();
        l->m_id = ++nextId;
        for (gjk_base_t *g : geoms)
            l->add_geom(g);
        return l;
    }

    // ---- objects ----

    PhysObj *add(gjk_base_t *geom, const phys_vec3 &position, const float *quat, float mass, PhysWorld world = PHYS_WORLD_DYNENT)
    {
        PhysPreset preset{};
        preset.mass = mass;
        phys_mat44 pose = phys_quat_to_mat(quat);
        pose.w = position;
        PhysObj *obj = Phys_ObjCreate(world, &position.x, quat, geom, &preset, -1);
        objects.push_back(obj);
        fprintf(s_out, "{\"obj\":[%s],\"list\":%d,\"pose\":%s,\"mass\":%.9g,\"world\":%d}\n", geomText.c_str(), geom->m_type == GJK_GEOM_LIST,
                text(pose).c_str(), mass, (int)world);
        geomText.clear();
        return obj;
    }
    int32_t number(const PhysObj *obj) const
    {
        for (size_t i = 0; i < objects.size(); ++i)
        {
            if (objects[i] == obj)
                return (int32_t)i;
        }
        return -1; // the world
    }
    rigid_body *body(const PhysObj *obj) const { return obj ? obj->rb : &g_physics_system->m_environment_rigid_body; }
    void velocity(PhysObj *obj, const phys_vec3 &t, const phys_vec3 &a) const
    {
        obj->rb->m_t_vel = t;
        obj->rb->m_a_vel = a;
        fprintf(s_out, "{\"velocity\":%d,\"v\":%s,\"a\":%s}\n", number(obj), text(t).c_str(), text(a).c_str());
    }
    void force(PhysObj *obj, const phys_vec3 &position, const phys_vec3 &impulse) const
    {
        Phys_ObjAddForce(obj, &position.x, &impulse.x);
        fprintf(s_out, "{\"force\":%d,\"at\":%s,\"f\":%s}\n", number(obj), text(position).c_str(), text(impulse).c_str());
    }

    // One group that does not collide with itself but for the pairs, as Ragdoll does it (0x101D22E0).
    void group(const std::vector<std::pair<int, int>> &pairs)
    {
        broad_phase_memory &bpm = *g_broad_phase;
        std::string list;
        for (const auto &[a, b] : pairs)
        {
            broad_phase_chosen_pair *pair = bpm.m_chosen_pairs.add();
            pair->m_bpi1 = static_cast<broad_phase_info *>(objects[(size_t)a]->bpb);
            pair->m_bpi2 = static_cast<broad_phase_info *>(objects[(size_t)b]->bpb);
            list += (list.empty() ? "" : ",") + text("%d,%d", a, b);
        }
        broad_phase_group *bpg = bpm.create_bpg();
        for (PhysObj *obj : objects)
        {
            broad_phase_info *bpi = static_cast<broad_phase_info *>(obj->bpb);
            bpm.m_sap.remove(bpi);
            bpi->m_surface_type = SURFACE_TYPE_RAGDOLL;
            bpi->m_owner = this;
            bpm.group_add(bpg, bpi);
            obj->bpb = nullptr;
        }
        bpm.m_sap.add(bpg);
        bpg->m_flags |= broad_phase_base::BPG_FLAG_SWEEP;
        fprintf(s_out, "{\"group\":[%s]}\n", list.c_str());
    }
    void move_entity(const phys_vec3 &origin, const phys_vec3 &angles, bool moves, bool pushesOnly, const phys_vec3 &velocity) const
    {
        s_entity = PhysEntity();
        s_entity.id = &s_entity;
        s_entity.brushModel = 1;
        origin.copy_to(s_entity.origin);
        angles.copy_to(s_entity.angles);
        s_entity.moves = moves;
        s_entity.pushesOnly = pushesOnly;
        velocity.copy_to(s_entity.velocity);
        fprintf(s_out, "{\"entity\":%s,\"angles\":%s,\"moves\":%d,\"velocity\":%s}\n", text(origin).c_str(), text(angles).c_str(),
                pushesOnly ? 11 : moves ? 2 : 0, text(velocity).c_str());
    }

    // ---- constraints; null is the world. The DLL needs b1 to be an object for all that hold a point ----

    void begin_constraint(const char *type, const PhysObj *b1, const PhysObj *b2) const
    {
        fprintf(s_out, "{\"constraint\":\"%s\",\"b1\":%d,\"b2\":%d", type, number(b1), number(b2));
    }
    void point(const PhysObj *b1, const PhysObj *b2, const phys_vec3 &r1, const phys_vec3 &r2, bool spring, float springK, float dampK) const
    {
        rigid_body_constraint_point *c = physics_system::create_constraint(g_physics_system->m_points, body(b1), body(b2));
        c->m_b1_r_loc = r1;
        c->m_b2_r_loc = r2;
        c->m_spring_enabled = spring;
        c->m_spring_k = springK;
        c->m_damp_k = dampK;
        begin_constraint("point", b1, b2);
        fprintf(s_out, ",\"r1\":%s,\"r2\":%s,\"spring\":%d,\"k\":%.9g,\"damp\":%.9g}\n", text(r1).c_str(), text(r2).c_str(), spring, springK, dampK);
    }
    void hinge(const PhysObj *b1, const PhysObj *b2, const phys_vec3 &r1, const phys_vec3 &r2, const phys_vec3 &axis1, const phys_vec3 &axis2,
               const phys_vec3 &ref1, const phys_vec3 &ref2, float mn, float mx, float damp, uint32_t flags) const
    {
        rigid_body_constraint_hinge *c = physics_system::create_constraint(g_physics_system->m_hinges, body(b1), body(b2));
        c->set(r1, r2, axis1, axis2, ref1, ref2, mn, mx, damp);
        c->m_flags |= flags;
        begin_constraint("hinge", b1, b2);
        fprintf(s_out, ",\"r1\":%s,\"r2\":%s,\"axis1\":%s,\"axis2\":%s,\"ref1\":%s,\"ref2\":%s,\"min\":%.9g,\"max\":%.9g,\"damp\":%.9g,\"flags\":%u}\n",
                text(r1).c_str(), text(r2).c_str(), text(axis1).c_str(), text(axis2).c_str(), text(ref1).c_str(), text(ref2).c_str(), mn, mx, damp, flags);
    }
    void distance(const PhysObj *b1, const PhysObj *b2, const phys_vec3 &r1, const phys_vec3 &r2, float mn, float mx, float damp, uint32_t flags,
                  float nextMax) const
    {
        rigid_body_constraint_distance *c = physics_system::create_constraint(g_physics_system->m_distances, body(b1), body(b2));
        c->set(r1, r2, mn, mx);
        c->m_damp_coef = damp;
        c->m_flags |= flags;
        c->m_next_max_distance = nextMax;
        begin_constraint("distance", b1, b2);
        fprintf(s_out, ",\"r1\":%s,\"r2\":%s,\"min\":%.9g,\"max\":%.9g,\"damp\":%.9g,\"flags\":%u,\"next\":%.9g}\n", text(r1).c_str(), text(r2).c_str(), mn,
                mx, damp, flags, nextMax);
    }
    void joint(const PhysObj *b1, const PhysObj *b2, bool isHinge, const phys_vec3 &r1, const phys_vec3 &r2, const phys_vec3 &axis1,
               const phys_vec3 &axis2, const phys_vec3 &ref1, const phys_vec3 &ref2, float mn, float mx, const std::vector<phys_vec3> &limits,
               float limit, float damp, uint32_t flags) const
    {
        rigid_body_constraint_ragdoll *c = physics_system::create_constraint(g_physics_system->m_ragdolls, body(b1), body(b2));
        c->set(r1, r2);
        if (isHinge)
            c->set_hinge(axis1, axis2, ref1, ref2, mn, mx);
        else
            c->set_swivel(axis1, axis2, ref1, ref2, mn, mx);
        for (const phys_vec3 &ud : limits)
            c->add_joint_limit(ud, limit);
        c->set_damp_k(damp);
        c->m_flags |= flags;
        begin_constraint("joint", b1, b2);
        fprintf(s_out,
                ",\"hinge\":%d,\"r1\":%s,\"r2\":%s,\"axis1\":%s,\"axis2\":%s,\"ref1\":%s,\"ref2\":%s,\"min\":%.9g,\"max\":%.9g,\"limits\":%s,"
                "\"limit\":%.9g,\"damp\":%.9g,\"flags\":%u}\n",
                isHinge, text(r1).c_str(), text(r2).c_str(), text(axis1).c_str(), text(axis2).c_str(), text(ref1).c_str(), text(ref2).c_str(), mn, mx,
                text(limits).c_str(), limit, damp, flags);
    }
    void actuator(const PhysObj *b1, const PhysObj *b2, float power, const phys_mat44 &target, const phys_mat44 &next) const
    {
        rigid_body_constraint_angular_actuator *c = physics_system::create_constraint(g_physics_system->m_angular_actuators, body(b1), body(b2));
        c->set(power, target);
        c->m_next_target_mat = next;
        begin_constraint("actuator", b1, b2);
        fprintf(s_out, ",\"power\":%.9g,\"m\":%s,\"next\":%s}\n", power, text(target).c_str(), text(next).c_str());
    }

    // ---- time ----

    void step(int32_t msec = FRAME_MSEC)
    {
        time += msec;
        Phys_RunToTime(time);
        std::string states;
        for (const PhysObj *obj : objects)
        {
            const rigid_body &rb = *obj->rb;
            states += (states.empty() ? "[" : ",[") + text(rb.m_mat) + "," + text(rb.m_t_vel) + "," + text(rb.m_a_vel) +
                      text(",%u,%.9g,%.9g]", rb.m_flags, rb.m_largest_vel_sq, rb.m_stable_energy_time);
        }
        std::string contacts;
        for (const rigid_body_constraint_contact *c = g_physics_system->m_contacts.m_first; c; c = c->m_next_T_internal)
        {
            const auto find = [this](const rigid_body *rb) {
                for (size_t i = 0; i < objects.size(); ++i)
                {
                    if (objects[i]->rb == rb)
                        return (int)i;
                }
                return -1;
            };
            contacts += (contacts.empty() ? "[" : ",[") + text("%d,%d", find(c->b1), find(c->b2));
            for (const contact_point_info *cpi = c->m_list_contact_point_info_last; cpi; cpi = cpi->m_next_link)
            {
                contacts += "," + text(cpi->m_normal);
                for (int i = 0; i < cpi->m_point_count; ++i)
                    contacts += "," + text(cpi->m_list_b1_r_loc[i]);
            }
            contacts += "]";
        }
        fprintf(s_out, "{\"step\":%d,\"s\":[%s],\"c\":[%s]}\n", msec, states.c_str(), contacts.c_str());
    }
    void steps(int count)
    {
        for (int i = 0; i < count; ++i)
            step();
    }
};

// ---- the scenes ----

enum compare_shape
{
    SHAPE_BOX,
    SHAPE_CAPSULE,
    SHAPE_CYLINDER,
    SHAPE_HULL,
    SHAPE_LIST,
    SHAPE_COUNT
};
static const char *const s_shapeNames[SHAPE_COUNT] = {"box", "capsule", "cylinder", "hull", "list"};

static gjk_base_t *make_shape(compare_scene &s, compare_random &r, compare_shape shape)
{
    const auto size = [&r] { return r.next(2.0f, 12.0f); };
    switch (shape)
    {
    case SHAPE_BOX: {
        const float x = size();
        const float y = size();
        return s.box(r.vec(4.0f), {x, y, size()});
    }
    case SHAPE_CAPSULE: {
        const float radius = r.next(1.5f, 5.0f);
        const int32_t axis = (int32_t)r.next(0.0f, 2.999f);
        return s.capsule(r.vec(4.0f), axis, radius, size());
    }
    case SHAPE_CYLINDER: {
        float q[4];
        r.quat(q);
        phys_mat44 m = phys_quat_to_mat(q);
        m.w = r.vec(4.0f);
        const float radius = size();
        return s.cylinder(m, radius, size());
    }
    case SHAPE_HULL: {
        std::vector<phys_vec3> points;
        const int count = 6 + (int)r.next(0.0f, 6.0f);
        for (int i = 0; i < count; ++i)
            points.push_back(r.unit() * r.next(6.0f, 10.0f));
        return s.hull(points);
    }
    default: {
        gjk_base_t *a = make_shape(s, r, SHAPE_BOX);
        gjk_base_t *b = make_shape(s, r, SHAPE_CYLINDER);
        return s.list({a, b, make_shape(s, r, SHAPE_BOX)});
    }
    }
}

static void add_floor(compare_scene &s) { s.box_brush({-600.0f, -600.0f, -100.0f}, {600.0f, 600.0f, 0.0f}); }

static void drop(compare_shape shape, int32_t seed)
{
    compare_random r{(uint32_t)(seed * 7919 + shape * 104729 + 17)};
    compare_scene s(text("drop_%s_%d", s_shapeNames[shape], seed));
    add_floor(s);
    if (seed & 1)
        s.box_brush({14.0f, -40.0f, 0.0f}, {60.0f, 40.0f, 24.0f}); // a step to hit
    s.start();
    float q[4];
    r.quat(q);
    PhysObj *obj = s.add(make_shape(s, r, shape), {0.0f, 0.0f, 45.0f}, q, r.next(0.005f, 0.2f));
    const phys_vec3 v = r.vec(150.0f);
    s.velocity(obj, v, r.vec(6.0f));
    s.steps(90);
}

static void pile(int32_t seed)
{
    compare_random r{(uint32_t)(seed * 65537 + 3)};
    compare_scene s(text("pile_%d", seed));
    add_floor(s);
    s.start();
    for (int i = 0; i < 5; ++i)
    {
        float q[4];
        r.quat(q);
        const compare_shape shape = (compare_shape)((i + seed) % SHAPE_COUNT);
        gjk_base_t *geom = make_shape(s, r, shape);
        const float x = r.next(-8.0f, 8.0f);
        const float y = r.next(-8.0f, 8.0f);
        s.add(geom, {x, y, 25.0f + 32.0f * (float)i}, q, r.next(0.005f, 0.2f));
    }
    s.steps(110);
}

static void on_terrain(int32_t seed)
{
    compare_random r{(uint32_t)(seed * 31337 + 5)};
    compare_scene s(text("terrain_%d", seed));
    // 4 pieces of 2 by 2 uneven squares
    for (int piece = 0; piece < 4; ++piece)
    {
        std::vector<phys_vec3> points;
        std::vector<uint16_t> indices;
        const float x = piece & 1 ? 0.0f : -80.0f;
        const float y = piece & 2 ? 0.0f : -80.0f;
        for (int i = 0; i < 9; ++i)
        {
            const float px = x + 40.0f * (float)(i % 3);
            const float py = y + 40.0f * (float)(i / 3);
            points.push_back({px, py, 6.0f * std::sin(px * 0.05f + (float)seed) + 5.0f * std::cos(py * 0.04f)});
        }
        for (uint16_t i = 0; i < 9; ++i)
            indices.push_back(i);
        s.terrain(points, indices);
    }
    add_floor(s);
    s.start();
    for (int i = 0; i < 2; ++i)
    {
        float q[4];
        r.quat(q);
        gjk_base_t *geom = make_shape(s, r, (compare_shape)((seed + i) % SHAPE_COUNT));
        const float x = r.next(-40.0f, 40.0f);
        const float y = r.next(-40.0f, 40.0f);
        PhysObj *obj = s.add(geom, {x, y, 45.0f}, q, r.next(0.005f, 0.2f));
        s.velocity(obj, r.vec(200.0f), {});
    }
    s.steps(90);
}

// A floor so big that only the part near the query is used, and a slanted brush on it.
static void on_slope(int32_t seed)
{
    compare_random r{(uint32_t)(seed * 271 + 11)};
    compare_scene s(text("slope_%d", seed));
    s.box_brush({-2000.0f, -2000.0f, -100.0f}, {2000.0f, 2000.0f, 0.0f});
    s.brush({{0.0f, -50.0f, 0.0f}, {90.0f, -50.0f, 0.0f}, {90.0f, -50.0f, 45.0f}, {0.0f, 50.0f, 0.0f}, {90.0f, 50.0f, 0.0f}, {90.0f, 50.0f, 45.0f}}, 1);
    s.start();
    float q[4];
    r.quat(q);
    PhysObj *obj = s.add(make_shape(s, r, (compare_shape)(seed % SHAPE_COUNT)), {70.0f, 0.0f, 75.0f}, q, 0.05f);
    s.steps(20);
    s.force(obj, obj->rb->m_mat.w + r.vec(4.0f), r.vec(6000.0f));
    s.steps(70);
}

static const float s_noTurn[4] = {0.0f, 0.0f, 0.0f, 1.0f};

static void constraints(int32_t kind, int32_t seed)
{
    compare_random r{(uint32_t)(seed * 977 + kind * 131071 + 1)};
    compare_scene s(text("constraint_%d_%d", kind, seed));
    s.box_brush({-600.0f, -600.0f, -100.0f}, {600.0f, 600.0f, 0.0f});
    s.start();
    float q[4] = {s_noTurn[0], s_noTurn[1], s_noTurn[2], s_noTurn[3]};
    if (kind != 4)
        r.quat(q);
    PhysObj *a = s.add(s.box({}, {8.0f, 3.0f, 2.0f}), {0.0f, 0.0f, 100.0f}, q, 0.05f);
    PhysObj *b = s.add(s.box({}, {7.0f, 2.0f, 3.0f}), {30.0f, 0.0f, 104.0f}, s_noTurn, 0.02f);
    const phys_vec3 v = r.vec(150.0f);
    s.velocity(a, v, r.vec(5.0f));
    const phys_vec3 anchorA = phys_full_inv_multiply(a->rb->m_mat, {0.0f, 0.0f, 110.0f});
    const phys_vec3 anchorA2 = phys_full_inv_multiply(a->rb->m_mat, {15.0f, 0.0f, 100.0f});
    const phys_vec3 anchorB = phys_full_inv_multiply(b->rb->m_mat, {15.0f, 0.0f, 100.0f});
    const phys_vec3 axis = r.unit();
    const phys_vec3 ref = construct_orth_ud(axis);
    const auto inA = [a](const phys_vec3 &d) { return phys_inv_multiply(a->rb->m_mat, d); };
    switch (kind)
    {
    case 0: // points, with and without a spring
        s.point(a, nullptr, anchorA, {0.0f, 0.0f, 110.0f}, false, 0.0f, 0.0f);
        s.point(a, b, anchorA2, anchorB, (seed & 1) != 0, 30.0f, 2.0f);
        break;
    case 1: // hinges with limits
        s.hinge(a, nullptr, anchorA, {0.0f, 0.0f, 110.0f}, inA(axis), axis, inA(ref), ref, -0.5f, 0.7f, seed & 1 ? 0.5f : 0.0f, seed == 2 ? 8u : 0u);
        s.hinge(a, b, anchorA2, anchorB, inA(axis), axis, inA(ref), ref, -0.2f, 0.4f, 0.0f, 0);
        break;
    case 2: // ropes
        s.distance(nullptr, a, {0.0f, 0.0f, 130.0f}, {}, 10.0f, 30.0f, seed & 1 ? 3.0f : 0.0f, seed & 2, 30.0f);
        s.distance(a, b, anchorA2, anchorB, 5.0f, 12.0f, 1.0f, 2, seed == 3 ? 6.0f : 12.0f);
        break;
    case 3: // joints of ragdolls
        s.joint(a, nullptr, false, anchorA, {0.0f, 0.0f, 110.0f}, inA(axis), axis, inA(ref), ref, -0.4f, 0.4f, {inA(axis), inA(r.unit())}, 0.6f,
                0.2f, seed == 1 ? 0x200u : 0u);
        s.joint(b, a, (seed & 1) != 0, anchorB, anchorA2, axis, inA(axis), ref, inA(ref), -0.3f, 0.6f, seed & 1 ? std::vector<phys_vec3>() : std::vector<phys_vec3>{axis},
                0.4f, seed == 2 ? 0.0f : 1.0f, seed == 3 ? 0x80u : 0u);
        break;
    default: { // a motor
        s.point(a, nullptr, {}, {0.0f, 0.0f, 100.0f}, false, 0.0f, 0.0f);
        const phys_mat44 target = make_rotate(axis, 0.8f);
        s.actuator(nullptr, a, 900.0f, target, seed & 1 ? make_rotate(axis, 1.1f) : target);
        s.point(a, b, anchorA2, anchorB, false, 0.0f, 0.0f);
        break;
    }
    }
    s.steps(70);
}

// Capsules in a chain like an arm or a leg, thrown on the floor and a step.
static void limbs(int32_t seed)
{
    compare_random r{(uint32_t)(seed * 4099 + 7)};
    compare_scene s(text("limbs_%d", seed));
    add_floor(s);
    s.box_brush({14.0f, -40.0f, 0.0f}, {60.0f, 40.0f, 24.0f});
    s.start();
    constexpr int COUNT = 5;
    for (int i = 0; i < COUNT; ++i)
        s.add(s.capsule({7.0f, 0.0f, 0.0f}, 0, 3.0f, 7.0f), {14.0f * (float)i - 30.0f, 0.0f, 40.0f + (float)i}, s_noTurn, 0.01f, PHYS_WORLD_RAGDOLL);
    for (int i = 1; i < COUNT; ++i)
    {
        const bool isHinge = (i & 1) != 0;
        s.joint(s.objects[(size_t)i], s.objects[(size_t)i - 1], isHinge, {}, {14.0f, 0.0f, 0.0f}, {0.0f, isHinge ? 1.0f : 0.0f, isHinge ? 0.0f : 1.0f},
                {0.0f, isHinge ? 1.0f : 0.0f, isHinge ? 0.0f : 1.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, -1.0f, 0.3f,
                isHinge ? std::vector<phys_vec3>() : std::vector<phys_vec3>{{0.0f, 0.0f, 1.0f}}, 0.7f, 0.5f, 0);
    }
    s.group({{0, 2}, {1, 3}, {2, 4}, {0, 4}});
    for (PhysObj *obj : s.objects)
    {
        const phys_vec3 v = r.vec(60.0f);
        s.velocity(obj, v, r.vec(4.0f));
    }
    s.steps(110);
}

// A door or a lift that pushes things. kind 2: it stands still. 3: a conveyor.
static void pushed(int32_t kind)
{
    compare_random r{(uint32_t)(kind * 709 + 13)};
    compare_scene s(text("pushed_%d", kind));
    add_floor(s);
    s.box_brush({-20.0f, -20.0f, -4.0f}, {20.0f, 20.0f, 4.0f}, true);
    s.start();
    physHooks.areaEntities = [](const float *, const float *, void (*found)(int32_t, void *), void *context) { found(5, context); };
    physHooks.getEntity = [](int32_t, PhysEntity *entity) {
        *entity = s_entity;
        return true;
    };
    for (int i = 0; i < 2; ++i)
    {
        float q[4];
        r.quat(q);
        s.add(make_shape(s, r, i ? SHAPE_BOX : SHAPE_CYLINDER), {12.0f * (float)i - 6.0f, 6.0f * (float)i, 24.0f + 14.0f * (float)i}, q, 0.05f);
    }
    for (int i = 0; i < 80; ++i)
    {
        const float t = (float)i;
        if (kind == 0) // up
            s.move_entity({0.0f, 0.0f, 5.0f + 0.6f * t}, {}, i < 60, false, {});
        else if (kind == 1) // turns and slides
            s.move_entity({0.5f * t, 0.0f, 6.0f}, {0.0f, 1.5f * t, 0.2f * t}, true, false, {});
        else
            s.move_entity({0.0f, 0.0f, 6.0f}, {0.0f, 20.0f, 0.0f}, kind == 3, kind == 3, {40.0f, 10.0f, 0.0f});
        s.step();
    }
    physHooks = PhysHooks();
}

// How a model's points become a hull of at most 12.
static void hull_points(int32_t seed)
{
    compare_random r{(uint32_t)(seed * 8191 + 19)};
    std::vector<phys_vec3> points;
    const int count = 4 + (int)r.next(0.0f, 60.0f);
    const phys_vec3 size(r.next(1.0f, 30.0f), r.next(1.0f, 30.0f), seed % 5 == 4 ? 0.0f : r.next(1.0f, 30.0f));
    for (int i = 0; i < count; ++i)
    {
        phys_vec3 p = seed & 1 ? r.unit() : r.vec(1.0f);
        if (seed % 3 == 2) // on a grid, with many points in one place or in one plane
            p = {std::floor(p.x * 2.0f), std::floor(p.y * 2.0f), std::floor(p.z * 2.0f)};
        points.push_back({p.x * size.x, p.y * size.y, p.z * size.z});
    }
    fprintf(s_out, "{\"hull\":%s", text(points).c_str());
    points.resize((size_t)phys_reduce_hull_points(points.data(), (int)points.size(), 0.0099999998f, MAX_HULL_POINTS));
    fprintf(s_out, ",\"result\":%s}\n", text(points).c_str());
}

int Phys_WriteDllCases(const char *path)
{
    if (fopen_s(&s_out, path, "w"))
    {
        printf("cannot write %s\n", path);
        return 2;
    }
    physHooks = PhysHooks();
    for (int32_t shape = 0; shape < SHAPE_COUNT; ++shape)
    {
        for (int32_t seed = 0; seed < 4; ++seed)
            drop((compare_shape)shape, seed);
    }
    for (int32_t seed = 0; seed < 5; ++seed)
    {
        pile(seed);
        on_terrain(seed);
        on_slope(seed);
    }
    for (int32_t kind = 0; kind < 5; ++kind)
    {
        for (int32_t seed = 0; seed < 4; ++seed)
            constraints(kind, seed);
    }
    for (int32_t seed = 0; seed < 6; ++seed)
        limbs(seed);
    for (int32_t kind = 0; kind < 4; ++kind)
        pushed(kind);
    fprintf(s_out, "{\"case\":\"hulls\"}\n");
    for (int32_t seed = 0; seed < 60; ++seed)
        hull_points(seed);
    fclose(s_out);
    return 0;
}

} // namespace qos
