// Offline check of the physics engine: phys_check [scene [full]]
// full: goes on after everything rests.
// Runs simple scenes for 60 simulated seconds and tests what must hold; with the name of a scene it also prints
// the state over time.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "phys_system.h"

namespace qos
{

static const float FRAME = 0.016f;
static const int FRAMES = 3750; // 60 seconds

struct check_body
{
    rigid_body *rb = nullptr;
    phys_mat44 cg_to_rb;
    phys_mat44 cg_to_world;
    broad_phase_info *bpi = nullptr;
};

static gjk_aabb_t g_floor;
static bool g_hasFloor;
static phys_mat44 g_identity;

static void query_floor(const phys_vec3 &, const phys_vec3 &, broad_phase_environment &env)
{
    if (!g_hasFloor)
        return;
    broad_phase_info *bpi = g_broad_phase->find_env_bpi(&g_floor);
    if (!bpi)
    {
        bpi = g_broad_phase->create_env_bpi(&g_floor);
        if (!bpi)
            return;
        bpi->set(&g_physics_system->m_environment_rigid_body, &g_identity, &g_identity, &g_identity, &g_floor, DEFAULT_SURFACE_TYPE);
        bpi->prolog();
    }
    env.add(bpi);
}

struct check_world
{
    std::vector<uint8_t> memory;
    phys_memory_heap heap;
    std::unique_ptr<physics_system> sys;
    std::vector<std::unique_ptr<check_body>> bodies;

    explicit check_world(bool hasFloor) : memory(32 * 1024 * 1024), sys(new physics_system)
    {
        heap.set_buffer(memory.data(), memory.size());
        g_hasFloor = hasFloor;
        g_floor.m_center = {0.0f, 0.0f, -50.0f};
        g_floor.m_dims = {1000.0f, 1000.0f, 50.0f};
        g_floor.m_id = 1;
        physics_system_config config;
        config.broad_phase.query_environment = query_floor;
        if (!sys->init(&heap, config))
        {
            printf("no memory\n");
            exit(1);
        }
#ifdef PHYS_CHECK_MANY_ITERATIONS
        sys->m_max_vel_iters = 400;
        sys->m_max_vel_pos_iters = 400;
#endif
        for (int a = 0; a < SURFACE_TYPE_COUNT; ++a)
        {
            for (int b = 0; b <= a; ++b)
                sys->m_broad_phase.surface_types(a, b) = {0.6f, 0.1f, a >= SURFACE_TYPE_OBJECT && b >= SURFACE_TYPE_OBJECT ? 0 : 1};
        }
    }

    check_body *add_box(const phys_vec3 &pos, const phys_vec3 &dims, const phys_mat44 &rot = phys_mat44())
    {
        gjk_aabb_t *geom = g_phys_geom_pools.m_aabbs.add();
        geom->m_dims = dims;
        geom->m_id = 100 + bodies.size();
        geom->comp_aabb_loc();
        check_body *b = bodies.emplace_back(new check_body).get();
        b->rb = sys->m_rigid_bodies.add();
        phys_mat44 mat = rot;
        mat.w = pos;
        // As Phys_ObjCreate does: a solid box.
        const phys_vec3 size = dims * 2.0f;
        const phys_vec3 inertia((size.y * size.y + size.z * size.z) / 12.0f, (size.x * size.x + size.z * size.z) / 12.0f,
                                (size.x * size.x + size.y * size.y) / 12.0f);
        b->rb->set(inertia, 1.0f, mat, {}, {}, 2);
        b->rb->m_gravity_acc_vec = {0.0f, 0.0f, -800.0f};
        b->rb->m_max_avel = 16.0f;
        b->rb->m_t_drag_coef = 0.03f;
        b->rb->m_a_drag_coef = 1.5f;
        b->bpi = sys->m_broad_phase.create_bpi();
        b->bpi->m_flags |= broad_phase_base::BPI_FLAG_CALC_CG_TO_WORLD;
        b->bpi->set(b->rb, &b->rb->m_mat, &b->cg_to_world, &b->cg_to_rb, geom, SURFACE_TYPE_OBJECT);
        sys->m_broad_phase.m_sap.add(b->bpi);
        return b;
    }
};

static bool is_finite(const phys_vec3 &v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
static bool is_asleep(const check_body &b) { return (b.rb->m_flags & rigid_body::FLAG_GROUP_STABLE) != 0; }
static float energy(const check_body &b)
{
    const phys_vec3 &a = b.rb->m_a_vel;
    return 0.5f * phys_abs_squared(b.rb->m_t_vel) + 0.5f * phys_dot(a, b.rb->get_inertia_multiply(a)) - phys_dot(b.rb->m_gravity_acc_vec, b.rb->m_mat.w);
}

static int g_failures;
static const char *g_scene;
static const char *g_printScene = "";
static bool g_full;

static void check(bool ok, const char *what)
{
    if (!ok)
    {
        ++g_failures;
        printf("FAILED %s: %s\n", g_scene, what);
    }
}

struct scene
{
    const char *name;
    bool hasFloor;
    void (*build)(check_world &w);
    void (*test)(check_world &w, int frame);
    bool endsAtRest = false; // the game destroys objects when their whole group rests, so nothing after that matters
};

static phys_mat44 tilt(const phys_vec3 &axis, float angle) { return make_rotate(axis, angle); }

static void test_common(check_world &w, int)
{
    for (const auto &b : w.bodies)
    {
        check(is_finite(b->rb->m_mat.w) && is_finite(b->rb->m_mat.x) && is_finite(b->rb->m_t_vel) && is_finite(b->rb->m_a_vel), "numbers are finite");
        check(phys_abs(b->rb->m_t_vel) < 1100.0f, "speed stays in range");
    }
}

// ---- scenes ----

// The manifold (0x10451E80) puts the contact points 0.34 outside of both shapes, so things rest this far apart.
static const float REST_GAP = 0.68f;

static void build_drop(check_world &w) { w.add_box({0.0f, 0.0f, 100.0f}, {8.0f, 8.0f, 8.0f}, tilt({1.0f, 0.5f, 0.2f}, 0.4f)); }
static void test_drop(check_world &w, int frame)
{
    const check_body &b = *w.bodies[0];
    check(b.rb->m_mat.w.z > 6.0f, "box does not sink into the floor");
    if (frame == FRAMES - 1)
    {
        check(is_asleep(b), "box sleeps");
        check(std::fabs(b.rb->m_mat.w.z - (8.0f + REST_GAP)) < 0.1f, "box lies flat");
    }
}

static void build_flat(check_world &w) { w.add_box({0.0f, 0.0f, 60.0f}, {8.0f, 8.0f, 8.0f}); }

static float stack_height(size_t i) { return 8.0f + REST_GAP + (16.0f + REST_GAP) * (float)i; }
static void build_stack(check_world &w)
{
    for (int i = 0; i < 5; ++i)
        w.add_box({0.1f * (float)i, 0.0f, stack_height((size_t)i) + 0.3f * (float)(i + 1)}, {8.0f, 8.0f, 8.0f});
}
static void test_stack(check_world &w, int frame)
{
    for (size_t i = 0; i < w.bodies.size(); ++i)
    {
        const phys_vec3 &p = w.bodies[i]->rb->m_mat.w;
        check(std::fabs(p.z - stack_height(i)) < 1.7f, "stack stays up"); // the top one starts 1.5 above
        check(std::fabs(p.x) < 6.0f && std::fabs(p.y) < 6.0f, "stack stays in place");
    }
}

static rigid_body_constraint_hinge *g_hinge;
static void build_hinge(check_world &w)
{
    check_body *b = w.add_box({20.0f, 0.0f, 100.0f}, {8.0f, 2.0f, 2.0f});
    g_hinge = physics_system::create_constraint(w.sys->m_hinges, &w.sys->m_environment_rigid_body, b->rb);
    g_hinge->set({0.0f, 0.0f, 100.0f}, {-20.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, -0.5f,
                 0.7f, 0.0f);
}
static void test_hinge(check_world &w, int frame)
{
    const phys_mat44 &m = w.bodies[0]->rb->m_mat;
    check(phys_abs(phys_full_multiply(m, {-20.0f, 0.0f, 0.0f}) - phys_vec3(0.0f, 0.0f, 100.0f)) < 1.5f, "hinge holds its point");
    check(phys_dot(m.y, {0.0f, 1.0f, 0.0f}) > 0.99f, "hinge holds its axis");
    // The limits are for b1 as seen from b2, here the world from the box: the box itself turns from -0.7 to 0.5.
    const float angle = std::atan2(-m.x.z, m.x.x);
    check(angle > -0.82f && angle < 0.62f, "hinge keeps its limits");
    if (frame == FRAMES - 1)
        check(std::fabs(phys_abs(w.bodies[0]->rb->m_t_vel)) < 20.0f, "hinge comes to rest");
}

static void build_rope(check_world &w)
{
    rigid_body *last = &w.sys->m_environment_rigid_body;
    for (int i = 0; i < 4; ++i)
    {
        check_body *b = w.add_box({10.0f + 10.0f * (float)i, 0.0f, 200.0f}, {2.0f, 2.0f, 2.0f});
        rigid_body_constraint_distance *c = physics_system::create_constraint(w.sys->m_distances, last, b->rb);
        c->set(i ? phys_vec3() : phys_vec3(0.0f, 0.0f, 200.0f), {}, 0.0f, 10.0f);
        last = b->rb;
    }
}
static void test_rope(check_world &w, int)
{
    phys_vec3 last(0.0f, 0.0f, 200.0f);
    for (const auto &b : w.bodies)
    {
        check(phys_abs(b->rb->m_mat.w - last) < 13.0f, "rope keeps its length");
        last = b->rb->m_mat.w;
    }
}

static void build_joint(check_world &w)
{
    check_body *b = w.add_box({0.0f, 0.0f, 90.0f}, {2.0f, 2.0f, 8.0f});
    rigid_body_constraint_ragdoll *c = physics_system::create_constraint(w.sys->m_ragdolls, b->rb, &w.sys->m_environment_rigid_body);
    c->set({0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 100.0f});
    c->set_swivel({0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, -0.5f, 0.5f);
    c->add_joint_limit({0.0f, 0.0f, 1.0f}, 0.6f);
    c->set_damp_k(5.0f);
    // At the end of its 10 inches: the solver lets nothing turn faster than 16 radians a second.
    b->rb->set_t_vel({100.0f, 30.0f, 0.0f});
    b->rb->set_a_vel({3.0f, -10.0f, 0.0f});
}
static void test_joint(check_world &w, int)
{
    const phys_mat44 &m = w.bodies[0]->rb->m_mat;
    check(phys_abs(phys_full_multiply(m, {0.0f, 0.0f, 10.0f}) - phys_vec3(0.0f, 0.0f, 100.0f)) < 2.0f, "joint holds its point");
    check(m.z.z > std::cos(0.85f), "joint keeps its cone");
}

static void build_free(check_world &w)
{
    check_body *b = w.add_box({0.0f, 0.0f, 0.0f}, {8.0f, 4.0f, 2.0f});
    b->rb->set({4.0f, 1.0f, 2.0f}, 1.0f, b->rb->m_mat, {100.0f, 0.0f, 0.0f}, {0.1f, 6.0f, 0.1f}, 1);
    b->rb->m_gravity_acc_vec = {};
    b->rb->m_max_avel = 16.0f;
}
static void test_free(check_world &w, int)
{
    const rigid_body &rb = *w.bodies[0]->rb;
    check(std::fabs(phys_abs(rb.m_t_vel) - 100.0f) < 0.1f, "free body keeps its speed");
    const phys_vec3 a = phys_inv_multiply(rb.m_mat, rb.m_a_vel);
    const float turning = 4.0f * a.x * a.x + a.y * a.y + 2.0f * a.z * a.z;
    check(turning < 36.2f, "turning energy does not grow");
}

static const scene SCENES[] = {
    {"drop", true, build_drop, test_drop},    {"flat", true, build_flat, test_drop},   {"stack", true, build_stack, test_stack, true},
    {"hinge", false, build_hinge, test_hinge}, {"rope", false, build_rope, test_rope}, {"joint", false, build_joint, test_joint},
    {"free", false, build_free, test_free},
};

// The final state, to compare two runs.
static std::vector<float> run_scene(const scene &s, bool quiet)
{
    g_scene = s.name;
    check_world w(s.hasFloor);
    s.build(w);
    float startEnergy = 0.0f;
    for (const auto &b : w.bodies)
        startEnergy += energy(*b);
    const bool print = !quiet && !strcmp(g_printScene, s.name);
    bool rests = false;
    for (int frame = 0; frame < FRAMES; ++frame)
    {
        w.sys->frame_advance(FRAME);
        float now = 0.0f;
        for (const auto &b : w.bodies)
            now += energy(*b);
        if (!quiet)
        {
            const int before = g_failures;
            test_common(w, frame);
            s.test(w, frame);
            check(now <= startEnergy + 0.02f * std::fabs(startEnergy) + 200.0f, "energy does not grow");
            if (g_failures != before)
            {
                const phys_mat44 &m = w.bodies[0]->rb->m_mat;
                printf("  at frame %d; first body at %g %g %g\n", frame, m.w.x, m.w.y, m.w.z);
                break;
            }
        }
        if (print && (frame < 120 ? frame % 6 == 0 : frame % 125 == 0))
        {
            printf("%7.3f s  energy %10.1f  contacts %d\n", FRAME * (float)(frame + 1), now, w.sys->m_contacts.m_count);
            for (const auto &b : w.bodies)
            {
                const rigid_body &rb = *b->rb;
                printf("    pos %9.3f %9.3f %9.3f  vel %8.2f %8.2f %8.2f  turn %6.2f %6.2f %6.2f%s\n", rb.m_mat.w.x, rb.m_mat.w.y,
                       rb.m_mat.w.z, rb.m_t_vel.x, rb.m_t_vel.y, rb.m_t_vel.z, rb.m_a_vel.x, rb.m_a_vel.y, rb.m_a_vel.z,
                       is_asleep(*b) ? "  rests" : "");
            }
        }
        rests = true;
        for (const auto &b : w.bodies)
            rests = rests && is_asleep(*b);
        if (rests && s.endsAtRest && !g_full)
        {
            if (!quiet)
                printf("%s rests after %.3f s\n", s.name, FRAME * (float)(frame + 1));
            break;
        }
    }
    if (s.endsAtRest && !g_full && !quiet)
        check(rests, "comes to rest");
    std::vector<float> state;
    for (const auto &b : w.bodies)
    {
        const float *p = &b->rb->m_mat.x.x;
        state.insert(state.end(), p, p + sizeof(phys_mat44) / sizeof(float));
    }
    return state;
}

static int PhysCheck_Main(int argc, char **argv)
{
    if (argc > 1)
        g_printScene = argv[1];
    g_full = argc > 2 && !strcmp(argv[2], "full");
    for (const scene &s : SCENES)
    {
        const int before = g_failures;
        const std::vector<float> first = run_scene(s, false);
        if (g_failures == before)
        {
            const std::vector<float> second = run_scene(s, true);
            check(!memcmp(first.data(), second.data(), first.size() * sizeof(float)), "equal input gives equal output");
        }
        printf("%-8s %s\n", s.name, g_failures == before ? "ok" : "FAILED");
    }
    printf("%d failures\n", g_failures);
    return g_failures != 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    return qos::PhysCheck_Main(argc, argv);
}
