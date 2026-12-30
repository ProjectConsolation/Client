#pragma once

// The distance between two convex shapes, or when they meet on their way (GJK).

#include "phys_geom.h"

namespace qos
{

constexpr float GJK_GEOM_EPS = 0.0340000018f;
constexpr float COLLISION_GJK_EPS = 1.01999998f; // shapes nearer than this get contacts

// Where to start the next time for the same pair.
struct phys_gjk_cache_info : phys_free_list_node<phys_gjk_cache_info>
{
    enum : uint32_t
    {
        FLAG_USED = 1, // in this frame
        FLAG_SWAPPED = 2, // the shapes are in the opposite order
        FLAG_SEP_DIR_VALID = 4,
        FLAG_SUPPORT_VALID = 8,
    };

    phys_vec3 m_sep_dir; // in the world
    phys_vec3 m_verts1[4];
    phys_vec3 m_verts2[4];
    int m_support_count = 0;
    phys_pair_key m_key;
    uint32_t m_flags = 0;

    void set_swapped(bool swapped);
};

struct phys_gjk_input
{
    phys_vec3 translation1;
    phys_vec3 translation2;
    const gjk_base_t *geom1 = nullptr;
    const gjk_base_t *geom2 = nullptr;
    const phys_mat44 *cg_to_world1 = nullptr;
    const phys_mat44 *cg_to_world2 = nullptr;
    phys_gjk_cache_info *cache = nullptr;
};

// All positions are in the space of the first shape.
struct phys_gjk_info
{
    enum result : int
    {
        SEPARATED = 0,
        CLOSE = 1,
        INTERSECTING = 2,
        FAILED = 3,
    };
    enum : uint32_t
    {
        FLAG_STOP_WHEN_FAR = 1,
        FLAG_INTERSECTION_TEST = 2,
        FLAG_TRANSLATION_DONE = 4,
        FLAG_HAS_TRANSLATION = 8,
        FLAG_WAS_CLOSE = 0x10, // stop moving as soon as it is close
        FLAG_POSITIVE_BOUND = 0x20,
    };

    phys_mat44 m_cg2_to_cg1;
    phys_vec3 m_translation; // of the first relative to the second
    float m_translation_lambda = 1.0f; // how much of it can be done
    phys_vec3 m_point1; // nearest points
    phys_vec3 m_point2;
    phys_vec3 m_normal; // from 2 to 1

    // Whether the shapes, on their way, come nearer than eps. With intersectionOnly nothing but that is found out.
    bool collide(const phys_gjk_input &input, float eps, bool intersectionOnly);

private:
    struct simplex_set
    {
        float det[4] = {};
        bool valid = false;
    };

    phys_vec3 m_shift; // of the second shape, for lambda or against a penetration
    phys_vec3 m_w[4];  // points of the difference
    phys_vec3 m_a[4];
    phys_vec3 m_b[4];
    phys_vec3 m_b_loc[4]; // in the space of the second shape
    phys_vec3 m_v;        // the point of the simplex nearest to the origin
    float m_geom_radius = 0.0f;
    int m_translation_count = 0;
    uint32_t m_flags = 0;
    int m_set = 0;
    int m_last_set = 0;
    int m_iteration = 0;
    float m_eps = 0.0f;
    float m_stop_distance_sq = 0.0f;
    float m_v_sq = 0.0f;
    float m_lower_bound_sq = 0.0f;
    float m_dot[4][4] = {};
    simplex_set m_sets[16];

    result run(const phys_gjk_input &input);
    result distance(const phys_gjk_input &input, const phys_vec3 &firstDir, bool keepSimplex);
    result translate(const phys_gjk_input &input, const phys_vec3 &firstDir);
    phys_vec3 initial_dir(const phys_gjk_input &input) const;
    phys_vec3 separating_dir(const phys_gjk_input &input) const;
    bool seed(const phys_gjk_input &input, const phys_vec3 &firstDir, bool keepSimplex);
    int compact_simplex(int set);
    int free_vertex() const;
    phys_vec3 support(const phys_gjk_input &input, int vertex);
    bool is_duplicate(const phys_vec3 &w) const;
    int add_vertex(const phys_vec3 &w, int vertex);
    int find_first_subset(int count);
    int find_subset(int set, int last);
    void comp_sub1(int i);
    void comp_sub2(int i, int j);
    void comp_sub3(int i, int j, int k);
    void comp_sub4();
    phys_vec3 closest_point(int set) const;
    void comp_witness_points();
    void save_sep_dir(const phys_gjk_input &input, const phys_vec3 &dir) const;
};

} // namespace qos
