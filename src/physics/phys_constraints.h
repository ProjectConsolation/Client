#pragma once

#include "phys_solver.h"

namespace qos
{

constexpr float HINGE_ANGLE_TOLERANCE = 0.0436189994f; // sin of 2.5 degrees

struct rigid_body_constraint
{
    rigid_body *b1 = nullptr;
    rigid_body *b2 = nullptr;
};

// The points b1_r_loc of b1 and b2_r_loc of b2 stay together. All _loc values are in the space of their body.
struct rigid_body_constraint_point : rigid_body_constraint, phys_free_list_node<rigid_body_constraint_point>
{
    rigid_body_constraint_point *m_next = nullptr; // in the partition
    phys_vec3 m_b1_r_loc;
    phys_vec3 m_b2_r_loc;
    pulse_sum_cache m_ps_cache_list[3];
    float m_stress = 0.0f;
    float m_spring_k = 0.0f;
    float m_damp_k = 0.0f;
    bool m_spring_enabled = false;

    void setup_constraint(pulse_sum_constraint_solver &psys, float deltaT);
    void epilog_vel_constraint();
};

struct rigid_body_constraint_hinge : rigid_body_constraint, phys_free_list_node<rigid_body_constraint_hinge>
{
    enum : uint32_t
    {
        FLAG_MIN_ACTIVE = 1,
        FLAG_MAX_ACTIVE = 2,
        FLAG_ALL_LIMITS_ONCE = 4, // both limits off for the next step
        FLAG_NEAREST_LIMIT = 8,
        FLAG_NO_POINT = 0x10,
    };

    rigid_body_constraint_hinge *m_next = nullptr;
    phys_vec3 m_b1_r_loc;
    phys_vec3 m_b2_r_loc;
    phys_vec3 m_b1_axis_loc;
    phys_vec3 m_b2_axis_loc;
    phys_vec3 m_b1_a1_loc;
    phys_vec3 m_b1_a2_loc;
    phys_vec3 m_b1_ref_loc;
    phys_vec3 m_b2_ref_min_loc;
    phys_vec3 m_b2_ref_max_loc;
    float m_damp_k = 0.0f;
    float m_theta_min = 0.0f;
    float m_theta_max = 0.0f;
    uint32_t m_flags = 0;
    pulse_sum_cache m_ps_cache[8]; // point, damping, axis, limits

    void set(const phys_vec3 &b1_r_loc, const phys_vec3 &b2_r_loc, const phys_vec3 &b1_axis_loc, const phys_vec3 &b2_axis_loc,
             const phys_vec3 &b1_ref_loc, const phys_vec3 &b2_ref_loc, float thetaMin, float thetaMax, float dampK);
    void set_b2(const phys_vec3 &b2_r_loc, const phys_vec3 &b2_axis_loc, const phys_vec3 &b2_ref_loc);
    void prolog_vel_constraint();
    void setup_constraint(pulse_sum_constraint_solver &psys, float deltaT);
};

struct rigid_body_constraint_distance : rigid_body_constraint, phys_free_list_node<rigid_body_constraint_distance>
{
    enum : uint32_t
    {
        FLAG_ACTIVE = 1,
        FLAG_DAMP_AT_B2 = 2,
    };

    rigid_body_constraint_distance *m_next = nullptr;
    phys_vec3 m_b1_r_loc;
    phys_vec3 m_b2_r_loc;
    float m_min_distance = 0.0f;
    float m_max_distance = 0.0f;
    float m_next_max_distance = 0.0f;
    float m_max_distance_vel = 0.0f;
    float m_damp_coef = 0.0f;
    uint32_t m_flags = 0;
    pulse_sum_cache m_ps_cache_list[3];

    void set(const phys_vec3 &b1_r_loc, const phys_vec3 &b2_r_loc, float minDistance, float maxDistance);
    void outer_prolog_update(float deltaT) { m_max_distance_vel = (m_next_max_distance - m_max_distance) / deltaT; }
    void inner_update(float deltaT) { m_max_distance += m_max_distance_vel * deltaT; }
    void outer_epilog_update() { m_max_distance = m_next_max_distance; }
    void setup_constraint(pulse_sum_constraint_solver &psys, float deltaT);
};

// A cone about a direction of b1 that the axis of b2 stays in.
struct ragdoll_joint_limit_info
{
    phys_vec3 m_b1_ud_loc;
    float m_b1_ud_limit_co = 0.0f;
    float m_b1_ud_limit_si = 0.0f;
    float m_b1_ud_active_limit_co = 0.0f;
};

struct rigid_body_constraint_ragdoll : rigid_body_constraint, phys_free_list_node<rigid_body_constraint_ragdoll>
{
    static constexpr int MAX_JOINT_LIMITS = 2;
    enum : uint32_t
    {
        FLAG_JOINT_LIMIT_ACTIVE = 1, // << the number of the limit
        FLAG_HINGE = 4,
        FLAG_SWIVEL = 8,
        FLAG_MIN_ACTIVE = 0x10,
        FLAG_MAX_ACTIVE = 0x20,
        FLAG_DAMP = 0x40,
        FLAG_ALWAYS_ACTIVE = 0x80,
        FLAG_NO_JOINT_LIMITS = 0x100,
        FLAG_SOFT_DAMP = 0x200,
    };

    rigid_body_constraint_ragdoll *m_next = nullptr;
    phys_vec3 m_b1_r_loc;
    phys_vec3 m_b2_r_loc;
    uint32_t m_flags = 0;
    pulse_sum_cache m_ps_cache_list[10]; // point, damping, axis, turn limits, cone limits
    phys_vec3 m_b1_axis_loc;
    phys_vec3 m_b2_axis_loc;
    phys_vec3 m_b1_a1_loc;
    phys_vec3 m_b1_a2_loc;
    phys_vec3 m_b1_ref_loc;
    phys_vec3 m_b2_ref_min_loc;
    phys_vec3 m_b2_ref_max_loc;
    ragdoll_joint_limit_info m_joint_limits[MAX_JOINT_LIMITS];
    int m_joint_limits_count = 0;
    float m_damp_k = 0.0f;

    void set(const phys_vec3 &b1_r_loc, const phys_vec3 &b2_r_loc)
    {
        m_b1_r_loc = b1_r_loc;
        m_b2_r_loc = b2_r_loc;
    }
    void set_hinge(const phys_vec3 &b1_axis_loc, const phys_vec3 &b2_axis_loc, const phys_vec3 &b1_ref_loc, const phys_vec3 &b2_ref_loc,
                   float thetaMin, float thetaMax);
    void set_swivel(const phys_vec3 &b1_axis_loc, const phys_vec3 &b2_axis_loc, const phys_vec3 &b1_ref_loc, const phys_vec3 &b2_ref_loc,
                    float thetaMin, float thetaMax);
    void add_joint_limit(const phys_vec3 &b1_ud_loc, float thetaLimit);
    void set_damp_k(float dampK);
    // Moves b1 so that the points meet. How far they were apart, squared.
    float pull_together();
    void prolog_vel_constraint();
    void setup_constraint(pulse_sum_constraint_solver &psys, float deltaT);

private:
    void setup_hinge(pulse_sum_constraint_solver &psys, const phys_vec3 &b1_ref, const phys_vec3 &b2_axis, float deltaT);
};

// A motor that turns b2 to a pose relative to b1.
struct rigid_body_constraint_angular_actuator : rigid_body_constraint, phys_free_list_node<rigid_body_constraint_angular_actuator>
{
    rigid_body_constraint_angular_actuator *m_next = nullptr;
    phys_mat44 m_target_mat;
    phys_mat44 m_next_target_mat;
    phys_vec3 m_a_vel;
    float m_power = 0.0f;
    float m_power_scale = 1.0f;
    bool m_enabled = false;
    pulse_sum_cache m_ps_cache_list[3];

    void set(float power, const phys_mat44 &targetMat);
    void outer_prolog_update(float deltaT);
    void inner_update(float deltaT);
    void outer_epilog_update() { m_target_mat = m_next_target_mat; }
    void setup_constraint(pulse_sum_constraint_solver &psys, float deltaT);
};

// The points of one manifold. The arrays follow the struct in the contact heap.
struct contact_point_info
{
    enum : uint32_t
    {
        FLAG_PRIORITY_MASK = 7,
        FLAG_10 = 0x10,       // cleared when made, never read
        FLAG_HAS_PCP = 0x20,
    };

    phys_vec3 m_normal; // from b1 to b2, in the world
    float m_fric_coef = 0.0f;
    float m_bounce_coef = 0.0f;
    float m_max_restitution_vel = 0.0f;
    uint32_t m_flags = 0;
    int m_point_count = 0;
    phys_vec3 *m_list_b1_r_loc = nullptr;
    phys_vec3 *m_list_b2_r_loc = nullptr;
    // 4 for each point, of which the solver uses the first 2 * m_point_count. See docs/PHYSICS.md.
    pulse_sum_cache *m_list_pulse_sum_cache = nullptr;
    contact_point_info *m_next_link = nullptr;
    const struct broad_phase_info *m_bpi2 = nullptr;
    float m_translation_lambda = 1.0f;
};

struct rigid_body_constraint_contact : rigid_body_constraint, phys_free_list_node<rigid_body_constraint_contact>
{
    rigid_body_constraint_contact *m_next = nullptr;
    contact_point_info *m_list_contact_point_info = nullptr;
    contact_point_info *m_list_contact_point_info_last = nullptr;
    int m_solver_priority = 0;
    phys_pair_key m_key;

    void setup_constraint(pulse_sum_constraint_solver &psys, float deltaT);
    void epilog();
};

} // namespace qos
