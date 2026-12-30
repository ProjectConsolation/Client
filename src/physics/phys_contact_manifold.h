#pragma once

// From the nearest points of two shapes to up to 5 points of contact.

#include "phys_geom.h"

namespace qos
{

struct phys_gjk_info;
struct phys_collision_pair;
struct contact_point_info;

struct phys_vec2
{
    float x = 0.0f;
    float y = 0.0f;
};

struct contact_manifold_mesh_point
{
    phys_vec3 m_p;
    phys_vec2 m_contact_p; // first how far off the normal it is and its distance squared, then its place in the plane
    float m_area = 0.0f;
};

// The part of one shape's surface that takes part.
struct phys_contact_manifold
{
    static constexpr int MAX_MESH_POINTS = 512;

    phys_vec3 m_feature_normal;
    phys_vec3 m_feature_hitp;
    phys_vec3 m_feature_hitn; // into the shape
    float m_feature_distance_eps = 0.0f;
    float m_sin_feature_angular_eps_sq = 0.0f;
    int m_close_mesh_point_count = 0;
    int m_mesh_point_count = 0;
    int m_contact_point_count = 0;
    contact_manifold_mesh_point m_mesh_points[MAX_MESH_POINTS];
    contact_manifold_mesh_point *m_sorted_mesh_points[MAX_MESH_POINTS];
    contact_manifold_mesh_point *m_contact_points[2 * MAX_MESH_POINTS + 2];

    void start(const phys_vec3 &hitp, const phys_vec3 &hitn, float distanceEps, float sinAngularEpsSq);
    void add_feature_point(const phys_vec3 &p);
    void set_eps(float distanceEps, float sinAngularEpsSq)
    {
        m_feature_distance_eps = distanceEps;
        m_sin_feature_angular_eps_sq = sinAngularEpsSq;
    }
    void comp_feature_normal();
    void xform_and_translate_mesh_points(const phys_mat44 &xform, const phys_vec3 &translation);
    void generate_convex_poly(const phys_mat44 &contactMat);
    float compute_convex_poly_perimeter() const;

private:
    bool is_support_plane(const phys_vec3 &n, float nSq, float cosSq, const contact_manifold_mesh_point *p1,
                          const contact_manifold_mesh_point *p2) const;
};

struct phys_contact_manifold_process
{
    phys_contact_manifold cman1;
    phys_contact_manifold cman2;

    void process(phys_collision_pair &pair, const phys_gjk_info &gjk);

private:
    struct isect_info;
    struct bridge;

    phys_mat44 m_contact_mat;
    int m_isect_point_count = 0;
    contact_manifold_mesh_point *m_isect_points[4 * phys_contact_manifold::MAX_MESH_POINTS + 4];

    void comp_contact_mat(const phys_vec3 &normal);
    void intersect_poly_segment(phys_contact_manifold &cman, const phys_vec2 &p0, const phys_vec2 &p1);
    void intersect_poly_poly();
    bool find_bottom(bridge &b, const isect_info &left, const isect_info &right) const;
    void use_poly(const phys_contact_manifold &cman);
    void reduce_points(const phys_vec3 &n1, const phys_vec3 &n2);
};

} // namespace qos
