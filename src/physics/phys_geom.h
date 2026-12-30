#pragma once

// Convex shapes for the collision detection, and lists of them.

#include "phys_math.h"
#include "phys_mem.h"

namespace qos
{

struct cbrush_t;
struct phys_contact_manifold;

enum gjk_geom_type : int
{
    GJK_AABB = 1,
    GJK_BRUSH = 2,
    GJK_PARTITION = 3,
    GJK_DOUBLE_SPHERE = 4,
    GJK_CYLINDER = 5,
    GJK_POLYGON_SOUP = 6, // a hull of points
    GJK_GEOM_LIST = 7,
};

constexpr int DEFAULT_SURFACE_TYPE = 17;

struct gjk_base_t
{
    enum : uint32_t
    {
        FLAG_TEMP_ALLOCATION = 1, // lives until the end of the frame
        FLAG_AABB_LOC_VALID = 2,
    };

    phys_vec3 m_aabb_mn_loc;
    phys_vec3 m_aabb_mx_loc;
    uintptr_t m_id = 0; // together with that of another geom it finds the GJK cache
    gjk_base_t *m_next_geom = nullptr; // in a list
    uint32_t m_flags = 0;
    int m_surface_type = DEFAULT_SURFACE_TYPE;
    gjk_geom_type m_type;

    explicit gjk_base_t(gjk_geom_type type) : m_type(type) {}

    // The farthest point in a direction, without the radius.
    virtual phys_vec3 support(const phys_vec3 &dir) const = 0;
    virtual phys_vec3 get_center() const { return {}; }
    // Gives the manifold the points that may touch.
    virtual void get_feature(phys_contact_manifold &cman) const = 0;
    virtual float get_geom_radius() const { return 0.0f; }
    virtual void set_geom_radius(float) {}
    virtual void calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const = 0;
    void comp_aabb_loc()
    {
        m_flags |= FLAG_AABB_LOC_VALID;
        calc_aabb(PHYS_IDENTITY, &m_aabb_mn_loc, &m_aabb_mx_loc);
    }

protected:
    ~gjk_base_t() = default; // nobody deletes through the base; phys_geom_destroy knows the types
};

struct gjk_aabb_t final : gjk_base_t, phys_free_list_node<gjk_aabb_t>
{
    phys_vec3 m_center;
    phys_vec3 m_dims; // half

    gjk_aabb_t() : gjk_base_t(GJK_AABB) {}
    phys_vec3 support(const phys_vec3 &dir) const override;
    phys_vec3 get_center() const override { return m_center; }
    void get_feature(phys_contact_manifold &cman) const override;
    void calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const override;
};

struct gjk_brush_t final : gjk_base_t, phys_free_list_node<gjk_brush_t>
{
    const float (*m_verts)[3] = nullptr;
    int m_vert_count = 0;
    const cbrush_t *m_brush = nullptr;

    gjk_brush_t() : gjk_base_t(GJK_BRUSH) {}
    phys_vec3 support(const phys_vec3 &dir) const override;
    void get_feature(phys_contact_manifold &cman) const override;
    void calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const override;
};

// A piece of the map's triangle mesh.
struct gjk_partition_t final : gjk_base_t
{
    const float (*m_verts)[3] = nullptr;
    const uint16_t *m_indices = nullptr;
    int m_index_count = 0;

    gjk_partition_t() : gjk_base_t(GJK_PARTITION) {}
    phys_vec3 support(const phys_vec3 &dir) const override;
    void get_feature(phys_contact_manifold &cman) const override;
    void calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const override;
};

// A ball, or two joined by a cone. The geom radius belongs to the collision margin, the others to the shape.
struct gjk_double_sphere_t final : gjk_base_t, phys_free_list_node<gjk_double_sphere_t>
{
    phys_vec3 m_sphere_center[2];
    phys_vec3 m_center;
    float m_radius[2] = {};
    float m_geom_radius = 0.0f;
    int m_sphere_count = 0;

    gjk_double_sphere_t() : gjk_base_t(GJK_DOUBLE_SPHERE) {}
    void set_capsule(const phys_vec3 &p1, const phys_vec3 &p2, float radius);
    phys_vec3 support(const phys_vec3 &dir) const override;
    phys_vec3 get_center() const override { return m_center; }
    void get_feature(phys_contact_manifold &cman) const override;
    float get_geom_radius() const override { return m_geom_radius; }
    void set_geom_radius(float radius) override { m_geom_radius = radius; }
    void calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const override;
};

struct gjk_cylinder_t final : gjk_base_t, phys_free_list_node<gjk_cylinder_t>
{
    int m_direction = 0; // the axis of m_xform it stands on
    float m_half_height = 0.0f;
    float m_radius = 0.0f;
    phys_mat44 m_xform;

    gjk_cylinder_t() : gjk_base_t(GJK_CYLINDER) {}
    phys_vec3 support(const phys_vec3 &dir) const override;
    phys_vec3 get_center() const override { return m_xform.w; }
    void get_feature(phys_contact_manifold &cman) const override;
    void calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const override;
};

constexpr int MAX_HULL_POINTS = 12;

// Shared by all that use the same model.
struct phys_hull
{
    phys_vec3 m_points[MAX_HULL_POINTS];
    int m_point_count = 0;
    const void *m_owner = nullptr; // the XModel
};

struct gjk_hull_t final : gjk_base_t, phys_free_list_node<gjk_hull_t>
{
    const phys_hull *m_hull = nullptr;

    gjk_hull_t() : gjk_base_t(GJK_POLYGON_SOUP) {}
    phys_vec3 support(const phys_vec3 &dir) const override;
    void get_feature(phys_contact_manifold &cman) const override;
    void calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const override;
};

struct gjk_geom_list_t final : gjk_base_t, phys_free_list_node<gjk_geom_list_t>
{
    gjk_base_t *m_first_geom = nullptr;
    int m_geom_count = 0;

    gjk_geom_list_t() : gjk_base_t(GJK_GEOM_LIST) {}
    void add_geom(gjk_base_t *geom)
    {
        geom->m_next_geom = m_first_geom;
        m_first_geom = geom;
        ++m_geom_count;
    }
    phys_vec3 support(const phys_vec3 &) const override { return {}; } // never asked: its geoms are
    void get_feature(phys_contact_manifold &) const override {}
    void calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const override;
};

struct phys_geom_pools
{
    phys_free_list<gjk_aabb_t> m_aabbs;
    phys_free_list<gjk_brush_t> m_brushes;
    phys_free_list<gjk_double_sphere_t> m_double_spheres;
    phys_free_list<gjk_cylinder_t> m_cylinders;
    phys_free_list<gjk_hull_t> m_hulls;
    phys_free_list<gjk_geom_list_t> m_lists;

    void init(phys_memory_heap *heap);
};
extern phys_geom_pools g_phys_geom_pools;

// Gives a geom, and those in a list, back to the pools. Temporary ones are left alone.
void phys_geom_destroy(gjk_base_t *geom);

// Points of a hull that lie within the eps of the outline of the others are dropped, and more until maxCount are left.
int phys_reduce_hull_points(phys_vec3 *points, int count, float eps, int maxCount);

} // namespace qos
