#include "phys_geom.h"

#include "phys_contact_manifold.h"

namespace qos
{

phys_geom_pools g_phys_geom_pools;

void phys_geom_pools::init(phys_memory_heap *heap)
{
    m_aabbs.init(heap);
    m_brushes.init(heap);
    m_double_spheres.init(heap);
    m_cylinders.init(heap);
    m_hulls.init(heap);
    m_lists.init(heap);
}

// jb_mp_s: 0x101C4350
void phys_geom_destroy(gjk_base_t *geom)
{
    if (!geom || (geom->m_flags & gjk_base_t::FLAG_TEMP_ALLOCATION))
        return;
    switch (geom->m_type)
    {
    case GJK_AABB:
        g_phys_geom_pools.m_aabbs.remove(static_cast<gjk_aabb_t *>(geom));
        break;
    case GJK_BRUSH:
        g_phys_geom_pools.m_brushes.remove(static_cast<gjk_brush_t *>(geom));
        break;
    case GJK_PARTITION:
        break; // always temporary
    case GJK_DOUBLE_SPHERE:
        g_phys_geom_pools.m_double_spheres.remove(static_cast<gjk_double_sphere_t *>(geom));
        break;
    case GJK_CYLINDER:
        g_phys_geom_pools.m_cylinders.remove(static_cast<gjk_cylinder_t *>(geom));
        break;
    case GJK_POLYGON_SOUP:
        g_phys_geom_pools.m_hulls.remove(static_cast<gjk_hull_t *>(geom));
        break;
    case GJK_GEOM_LIST:
    {
        gjk_geom_list_t *list = static_cast<gjk_geom_list_t *>(geom);
        while (gjk_base_t *child = list->m_first_geom)
        {
            list->m_first_geom = child->m_next_geom;
            phys_geom_destroy(child);
        }
        g_phys_geom_pools.m_lists.remove(list);
        break;
    }
    }
}

// The first of the points that are farthest in a direction.
template <typename GetPoint>
static phys_vec3 support_point(int count, const phys_vec3 &dir, GetPoint getPoint)
{
    phys_vec3 best = getPoint(0);
    float bestDot = phys_dot(best, dir);
    for (int i = 1; i < count; ++i)
    {
        const phys_vec3 p = getPoint(i);
        const float d = phys_dot(p, dir);
        if (d > bestDot)
        {
            bestDot = d;
            best = p;
        }
    }
    return best;
}

template <typename GetPoint>
static void points_aabb(int count, const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx, GetPoint getPoint)
{
    *mn = *mx = phys_full_multiply(xform, getPoint(0));
    for (int i = 1; i < count; ++i)
    {
        const phys_vec3 p = phys_full_multiply(xform, getPoint(i));
        *mn = phys_min(*mn, p);
        *mx = phys_max(*mx, p);
    }
}

// ---- box ----

static const phys_vec3 BOX_CORNERS[8] = {
    {1.0f, 1.0f, 1.0f},   {1.0f, 1.0f, -1.0f},  {1.0f, -1.0f, 1.0f},   {1.0f, -1.0f, -1.0f},
    {-1.0f, 1.0f, 1.0f},  {-1.0f, 1.0f, -1.0f}, {-1.0f, -1.0f, 1.0f},  {-1.0f, -1.0f, -1.0f},
};

static phys_vec3 box_corner(const gjk_aabb_t &box, int i)
{
    const phys_vec3 &sign = BOX_CORNERS[i];
    return box.m_center + phys_vec3(sign.x * box.m_dims.x, sign.y * box.m_dims.y, sign.z * box.m_dims.z);
}

// jb_mp_s: 0x10116CA0
phys_vec3 gjk_aabb_t::support(const phys_vec3 &dir) const
{
    return m_center + phys_vec3(dir.x >= 0.0f ? m_dims.x : -m_dims.x, dir.y >= 0.0f ? m_dims.y : -m_dims.y,
                                dir.z >= 0.0f ? m_dims.z : -m_dims.z);
}

// jb_mp_s: 0x10116D70
void gjk_aabb_t::get_feature(phys_contact_manifold &cman) const
{
    for (int i = 0; i < 8; ++i)
        cman.add_feature_point(box_corner(*this, i));
}

// jb_mp_s: 0x10116F20
void gjk_aabb_t::calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const
{
    points_aabb(8, xform, mn, mx, [this](int i) { return box_corner(*this, i); });
}

// ---- brush ----

// jb_mp_s: 0x101173F0
phys_vec3 gjk_brush_t::support(const phys_vec3 &dir) const
{
    return support_point(m_vert_count, dir, [this](int i) { return phys_vec3(m_verts[i]); });
}

// jb_mp_s: 0x10117680
void gjk_brush_t::get_feature(phys_contact_manifold &cman) const
{
    for (int i = 0; i < m_vert_count; ++i)
        cman.add_feature_point(phys_vec3(m_verts[i]));
}

// jb_mp_s: 0x10117800
void gjk_brush_t::calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const
{
    points_aabb(m_vert_count, xform, mn, mx, [this](int i) { return phys_vec3(m_verts[i]); });
}

// ---- triangles of the map ----

// jb_mp_s: 0x101178C0
phys_vec3 gjk_partition_t::support(const phys_vec3 &dir) const
{
    return support_point(m_index_count, dir, [this](int i) { return phys_vec3(m_verts[m_indices[i]]); });
}

// jb_mp_s: 0x10117B60
void gjk_partition_t::get_feature(phys_contact_manifold &cman) const
{
    for (int i = 0; i < m_index_count; ++i)
        cman.add_feature_point(phys_vec3(m_verts[m_indices[i]]));
}

// jb_mp_s: 0x10117CF0
void gjk_partition_t::calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const
{
    points_aabb(m_index_count, xform, mn, mx, [this](int i) { return phys_vec3(m_verts[m_indices[i]]); });
}

// ---- double sphere ----

// jb_mp_s: 0x101C4DA0
void gjk_double_sphere_t::set_capsule(const phys_vec3 &p1, const phys_vec3 &p2, float radius)
{
    m_center = (p1 + p2) * 0.5f;
    m_sphere_center[0] = p1;
    m_sphere_center[1] = p2;
    m_sphere_count = 2;
    m_radius[0] = 0.0f;
    m_radius[1] = 0.0f;
    m_geom_radius = radius;
    m_surface_type = 7;
}

// jb_mp_s: 0x101180F0. The radius of the first sphere is left out, as if it was always 0.
phys_vec3 gjk_double_sphere_t::support(const phys_vec3 &dir) const
{
    if (m_sphere_count == 1)
        return m_sphere_center[0];
    const phys_vec3 p = m_sphere_center[1] + phys_unitize(dir) * m_radius[1];
    return phys_dot(dir, m_sphere_center[0] - p) < 0.0f ? p : m_sphere_center[0];
}

// jb_mp_s: 0x10118320
void gjk_double_sphere_t::get_feature(phys_contact_manifold &cman) const
{
    for (int i = 0; i < m_sphere_count; ++i)
        cman.add_feature_point(m_sphere_center[i] - cman.m_feature_hitn * (m_radius[i] + m_geom_radius));
}

// jb_mp_s: 0x101185D0
void gjk_double_sphere_t::calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const
{
    for (int i = 0; i < m_sphere_count; ++i)
    {
        const phys_vec3 c = phys_full_multiply(xform, m_sphere_center[i]);
        const float r = m_radius[i] + m_geom_radius;
        const phys_vec3 extent(r, r, r);
        *mn = i ? phys_min(*mn, c - extent) : c - extent;
        *mx = i ? phys_max(*mx, c + extent) : c + extent;
    }
}

// ---- cylinder ----

// jb_mp_s: 0x10118B00
phys_vec3 gjk_cylinder_t::support(const phys_vec3 &dir) const
{
    const phys_vec3 d = phys_inv_multiply(m_xform, dir);
    phys_vec3 p = d;
    p[m_direction] = 0.0f;
    const float length = phys_abs(p);
    p *= length > 0.001f ? m_radius / length : 0.0f;
    p[m_direction] = d[m_direction] <= 0.0f ? -m_half_height : m_half_height;
    return phys_full_multiply(m_xform, p);
}

// Two points of the side, or four of an end.
// jb_mp_s: 0x10119000
void gjk_cylinder_t::get_feature(phys_contact_manifold &cman) const
{
    const phys_vec3 n = phys_inv_multiply(m_xform, cman.m_feature_hitn);
    const float along = std::fabs(n[m_direction]);
    phys_vec3 side = n;
    side[m_direction] = 0.0f;
    if (along < 0.70709997f)
    {
        phys_vec3 p = side * -(m_radius / phys_abs(side));
        p[m_direction] = m_half_height;
        cman.add_feature_point(phys_full_multiply(m_xform, p));
        p[m_direction] = -m_half_height;
        cman.add_feature_point(phys_full_multiply(m_xform, p));
        return;
    }

    phys_vec3 axis;
    axis[m_direction] = 1.0f;
    phys_vec3 d1;
    phys_vec3 d2;
    if (along >= 0.9900000095367432)
    {
        d1 = {axis.z, axis.x, axis.y};
        d2 = {axis.y, axis.z, axis.x};
    }
    else
    {
        d1 = phys_unitize(side);
        d2 = phys_cross(d1, axis);
    }
    phys_vec3 center;
    center[m_direction] = n[m_direction] <= 0.0f ? m_half_height : -m_half_height;
    d1 *= m_radius;
    d2 *= m_radius;
    cman.add_feature_point(phys_full_multiply(m_xform, center + d1));
    cman.add_feature_point(phys_full_multiply(m_xform, center + d2));
    cman.add_feature_point(phys_full_multiply(m_xform, center - d1));
    cman.add_feature_point(phys_full_multiply(m_xform, center - d2));
}

// A capsule's: too big at the ends.
// jb_mp_s: 0x10119EE0
void gjk_cylinder_t::calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const
{
    phys_vec3 end;
    end[m_direction] = m_half_height;
    const phys_vec3 p1 = phys_full_multiply(xform, phys_full_multiply(m_xform, end));
    const phys_vec3 p2 = phys_full_multiply(xform, phys_full_multiply(m_xform, -end));
    const phys_vec3 extent(m_radius, m_radius, m_radius);
    *mn = phys_min(p1, p2) - extent;
    *mx = phys_max(p1, p2) + extent;
}

// ---- hull ----

// jb_mp_s: 0x1011A6E0
phys_vec3 gjk_hull_t::support(const phys_vec3 &dir) const
{
    return support_point(m_hull->m_point_count, dir, [this](int i) { return m_hull->m_points[i]; });
}

// jb_mp_s: 0x1011A930
void gjk_hull_t::get_feature(phys_contact_manifold &cman) const
{
    for (int i = 0; i < m_hull->m_point_count; ++i)
        cman.add_feature_point(m_hull->m_points[i]);
}

// jb_mp_s: 0x1011A980
void gjk_hull_t::calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const
{
    points_aabb(m_hull->m_point_count, xform, mn, mx, [this](int i) { return m_hull->m_points[i]; });
}

// ---- list ----

// jb_mp_s: 0x1011AED0
void gjk_geom_list_t::calc_aabb(const phys_mat44 &xform, phys_vec3 *mn, phys_vec3 *mx) const
{
    *mn = {};
    *mx = {};
    for (const gjk_base_t *geom = m_first_geom; geom; geom = geom->m_next_geom)
    {
        phys_vec3 geomMin;
        phys_vec3 geomMax;
        geom->calc_aabb(xform, &geomMin, &geomMax);
        *mn = geom == m_first_geom ? geomMin : phys_min(*mn, geomMin);
        *mx = geom == m_first_geom ? geomMax : phys_max(*mx, geomMax);
    }
}

} // namespace qos
