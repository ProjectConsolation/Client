#pragma once

// Which shapes are near each other: moving ones against the map in clusters, and against each other by
// sweep and prune.

#include "phys_gjk.h"
#include "rigid_body.h"

namespace qos
{

struct contact_point_info;
struct sap_node;

constexpr int SURFACE_TYPE_COUNT = 35;
constexpr int SURFACE_TYPE_OBJECT = 30;
constexpr int SURFACE_TYPE_RAGDOLL = 31;
constexpr int SURFACE_TYPE_RAGDOLL_START = 32; // while it follows the animation: slides along the map

struct broad_phase_base
{
    enum : uint32_t
    {
        FLAG_IS_BPI = 1,
        FLAG_IS_BPG = 2,
        FLAG_STATIC_BPI = 4,
        FLAG_STATIC_BPG = 8,
        FLAG_IN_CLUSTER = 0x10,
        BPI_FLAG_CALC_CG_TO_WORLD = 0x20,
        BPG_FLAG_NO_STATIC = 0x20, // does not touch the map
        BPI_FLAG_NO_STATIC = 0x40, // the same, only looked at when it is in no group
        BPG_FLAG_SWEEP = 0x40,     // pull it out of the map before its first frame
        FLAG_ON_LIST = 0x80,       // of what moves
        BPG_FLAG_ACTIVATE = 0x80,  // of a static group: call back when touched
        BPI_FLAG_ON_BPG_LIST = 0x100,
        BPG_FLAG_ACTIVATED = 0x100,
        BPI_FLAG_ACTIVATE = 0x200,
        BPI_FLAG_ACTIVATED = 0x400,
    };

    phys_vec3 m_aabb_mn;
    phys_vec3 m_aabb_mx;
    uint32_t m_flags = 0;
    broad_phase_base *m_list_bpb_next = nullptr;
    broad_phase_base *m_list_bpb_cluster_next = nullptr;
    sap_node *m_sap_node = nullptr;
    void (*m_activate)(void *userdata) = nullptr;
    void *m_activate_userdata = nullptr;

    bool is_bpi() const { return (m_flags & FLAG_IS_BPI) != 0; }
    bool overlaps(const broad_phase_base &b) const
    {
        return m_aabb_mn.x <= b.m_aabb_mx.x && m_aabb_mn.y <= b.m_aabb_mx.y && m_aabb_mn.z <= b.m_aabb_mx.z &&
               b.m_aabb_mn.x <= m_aabb_mx.x && b.m_aabb_mn.y <= m_aabb_mx.y && b.m_aabb_mn.z <= m_aabb_mx.z;
    }
};

// One convex shape of a body.
struct broad_phase_info : broad_phase_base, phys_free_list_node<broad_phase_info>
{
    rigid_body *m_rb = nullptr;
    const phys_mat44 *m_rb_to_world_xform = nullptr;
    phys_mat44 *m_cg_to_world_xform = nullptr;
    const phys_mat44 *m_cg_to_rb_xform = nullptr;
    const gjk_base_t *m_geom = nullptr;
    uintptr_t m_geom_id = 0;
    int m_surface_type = 0;
    const void *m_owner = nullptr; // shapes with the same one touch without friction
    broad_phase_info *m_next_env = nullptr;

    broad_phase_info *next_in_group() const { return static_cast<broad_phase_info *>(m_list_bpb_next); }
    void set(rigid_body *rb, const phys_mat44 *rbToWorld, phys_mat44 *cgToWorld, const phys_mat44 *cgToRb, const gjk_base_t *geom,
             int surfaceType);
    void prolog();

private:
    void comp_largest_vel() const;
};

struct broad_phase_group : broad_phase_base, phys_free_list_node<broad_phase_group>
{
    broad_phase_info *m_list_bpi_head = nullptr;
    int m_bpi_count = 0;
    broad_phase_group *m_next_env = nullptr;

    void prolog();
};

// What there is of the map in a box.
struct broad_phase_environment
{
    broad_phase_info *m_list_bpi = nullptr;
    broad_phase_group *m_list_bpg = nullptr;

    void add(broad_phase_info *bpi)
    {
        bpi->m_next_env = m_list_bpi;
        m_list_bpi = bpi;
    }
    void add(broad_phase_group *bpg)
    {
        bpg->m_next_env = m_list_bpg;
        m_list_bpg = bpg;
    }
};

// Two shapes that may touch in this step.
struct phys_collision_pair
{
    phys_collision_pair *m_next = nullptr;
    broad_phase_info *m_bpi1 = nullptr;
    broad_phase_info *m_bpi2 = nullptr;
    phys_gjk_cache_info *m_gjk_cache = nullptr;

    void set_contact_point_info_params(contact_point_info &cpi) const;
};

// Shapes of one body that must collide with each other although the sweep leaves them out (ragdolls).
struct broad_phase_chosen_pair : phys_free_list_node<broad_phase_chosen_pair>
{
    broad_phase_info *m_bpi1 = nullptr;
    broad_phase_info *m_bpi2 = nullptr;
};

struct surface_type_pair
{
    float m_fric_coef = 0.0f;
    float m_bounce_coef = 0.0f;
    int m_priority = 0;
};

struct sap_endpoint
{
    sap_node *m_node = nullptr;
    bool m_is_max = false;
    float m_value = 0.0f;
    int m_rank = 0;
    sap_endpoint *m_next = nullptr;
};

struct sap_node : phys_free_list_node<sap_node>
{
    broad_phase_base *m_bpb = nullptr;
    sap_endpoint m_endpoints[3][2]; // of each axis the smaller and the larger

    bool overlaps(const sap_node &b) const;
};

struct sap_active_pair : phys_free_list_node<sap_active_pair>
{
    sap_node *m_node1 = nullptr;
    sap_node *m_node2 = nullptr;
    sap_active_pair *m_next = nullptr;
    phys_gjk_cache_info *m_gjk_cache = nullptr;
};

// The ends of all boxes, sorted along each axis. They stay nearly sorted between steps.
struct axis_aligned_sweep_and_prune
{
    phys_free_list<sap_node> m_nodes;
    phys_free_list<phys_gjk_cache_info> m_gjk_caches;
    phys_free_list<sap_active_pair> m_active_pairs;
    int m_max_active_pairs = 0;

    void init(phys_memory_heap *heap, int maxActivePairs);
    bool add(broad_phase_base *bpb); // false: no memory
    void remove(broad_phase_base *bpb);
    void do_sap(phys_memory_heap *scratch);

private:
    enum pair_type
    {
        BPI_BPI,
        BPI_BPG,
        BPG_BPG,
        PAIR_TYPE_COUNT
    };
    sap_endpoint *m_axis_first[3] = {};
    sap_endpoint *m_axis_last[3] = {};
    sap_active_pair *m_pair_lists[PAIR_TYPE_COUNT] = {};

    void sort(sap_endpoint **list, int count);
    void swap(sap_endpoint **a, sap_endpoint **b);
    void add_active_pair(sap_node *a, sap_node *b);
    void delete_active_pair(sap_active_pair *pair);
    void collect_pairs();
};

struct broad_phase_config
{
    int max_gjk_caches = 2048;
    int max_active_pairs = 1024;
    // Adds what there is of the map. Its shapes come from the transient heap.
    void (*query_environment)(const phys_vec3 &mn, const phys_vec3 &mx, broad_phase_environment &env) = nullptr;
};

struct broad_phase_memory
{
    phys_free_list<broad_phase_info> m_bpis;
    phys_free_list<broad_phase_group> m_bpgs;
    phys_free_list<phys_gjk_cache_info> m_gjk_caches;
    phys_free_list<broad_phase_chosen_pair> m_chosen_pairs;
    axis_aligned_sweep_and_prune m_sap;
    phys_memory_heap m_transient; // for one step
    surface_type_pair m_surface_types[SURFACE_TYPE_COUNT * (SURFACE_TYPE_COUNT + 1) / 2];

    void init(phys_memory_heap *heap, const broad_phase_config &config);
    surface_type_pair &surface_types(int a, int b)
    {
        return a < b ? m_surface_types[a + b * (b + 1) / 2] : m_surface_types[b + a * (a + 1) / 2];
    }

    broad_phase_info *create_bpi(); // on the list of what moves
    broad_phase_group *create_bpg();
    void group_add(broad_phase_group *bpg, broad_phase_info *bpi);
    // With its shapes, and out of the sweep.
    void destroy(broad_phase_base *bpb);

    // For the environment query. The key is whatever the shape is made of.
    broad_phase_info *find_env_bpi(const void *key) const;
    broad_phase_group *find_env_bpg(const void *key) const;
    broad_phase_info *create_env_bpi(const void *key);
    broad_phase_group *create_env_bpg(const void *key, int bpiCount, broad_phase_info **bpis);
    // A number for two pointers that stays the same while it is used in every frame.
    uintptr_t get_geom_id(const void *a, const void *b);

    // Finds all contacts. transientBuffer is only used until the next call.
    void collide(void *transientBuffer, size_t transientSize);
    // After a frame: forget caches and ids that were not used in it.
    void free_unused();

    void add_pair(broad_phase_info *bpi1, broad_phase_info *bpi2, phys_gjk_cache_info *cache);

private:
    struct cluster;
    struct geom_id_info
    {
        uint32_t id = 0;
        bool used = false;
    };

    broad_phase_config m_config;
    broad_phase_base *m_list_bpb = nullptr;
    int m_list_bpb_count = 0;
    phys_collision_pair *m_first_pair = nullptr;
    phys_collision_pair *m_last_pair = nullptr;
    phys_pair_table<phys_gjk_cache_info> m_gjk_cache_table;
    phys_table<broad_phase_info> m_env_bpis;
    phys_table<broad_phase_group> m_env_bpgs;
    std::unordered_map<phys_pair_key, geom_id_info, phys_pair_key_hash> m_geom_ids;
    uint32_t m_next_geom_id = 0x20000000;

    void list_bpb_add(broad_phase_base *bpb);
    void list_bpb_remove(broad_phase_base *bpb);
    phys_gjk_cache_info *get_gjk_cache(uintptr_t id1, uintptr_t id2);
    void do_clusters(broad_phase_base *&first, broad_phase_base *end);
    void do_cluster(const cluster &c);
    void collide_static(broad_phase_info &bpi, const broad_phase_environment &env);
    void collide_static(broad_phase_group &bpg, const broad_phase_environment &env);
    void sweep_out_of_static(broad_phase_group &bpg, const broad_phase_environment &env);
    bool touches(const broad_phase_info &staticBpi, const broad_phase_info &bpi);
    void do_chosen_pairs();
};

extern broad_phase_memory *g_broad_phase;

} // namespace qos
