#pragma once

#include "phys_math.h"
#include "phys_mem.h"

namespace qos
{

struct pulse_sum_node;
struct pulse_sum_constraint_solver;
struct rigid_body;
struct rigid_body_constraint_point;
struct rigid_body_constraint_hinge;
struct rigid_body_constraint_distance;
struct rigid_body_constraint_ragdoll;
struct rigid_body_constraint_angular_actuator;
struct rigid_body_constraint_contact;

constexpr float MAX_T_VEL = 1020.0f;
constexpr float MAX_A_VEL = 15.0f;
constexpr float RIGID_BODY_MAX_DELTA_T = 0.0338983051f; // 1 / 29.5

// Bodies joined by constraints, while the partitions are made.
struct rb_inplace_partition_node
{
    rigid_body_constraint_point *m_rbc_point_first = nullptr;
    rigid_body_constraint_hinge *m_rbc_hinge_first = nullptr;
    rigid_body_constraint_distance *m_rbc_dist_first = nullptr;
    rigid_body_constraint_ragdoll *m_rbc_ragdoll_first = nullptr;
    rigid_body_constraint_angular_actuator *m_rbc_angular_actuator_first = nullptr;
    rigid_body_constraint_contact *m_rbc_contact_first = nullptr;
    rigid_body *m_partition_head = nullptr; // null: a user or environment body, in no partition
    rigid_body *m_partition_tail = nullptr;
    rigid_body *m_next_node = nullptr;
    int m_partition_size = 0;
};

struct rigid_body : phys_free_list_node<rigid_body>
{
    enum : uint32_t
    {
        FLAG_STABLE = 0x4,       // was slow for long enough
        FLAG_GROUP_STABLE = 0x8, // so was everything it is joined with
        FLAG_ENVIRONMENT = 0x10, // the world: never moves
        FLAG_USER = 0x20,        // moved by the game
        FLAG_COLLISION_PROLOG = 0x40,
        FLAG_DISABLE_STABLE = 0x80,
        FLAG_USER_NO_MOVE = 0x200, // a user body whose velocity is only felt by others (conveyors)
    };

    phys_vec3 m_last_position; // up to here the way was free
    phys_vec3 m_moved_vec;     // from there to the wanted position
    float m_smallest_lambda = 0.0f;
    phys_mat44 m_mat;
    phys_mat44 m_next_mat;
    phys_vec3 m_inv_inertia;
    phys_vec3 m_gravity_acc_vec;
    phys_vec3 m_t_vel;
    phys_vec3 m_a_vel;
    phys_vec3 m_last_t_vel;
    phys_vec3 m_last_a_vel;
    phys_vec3 m_force_sum; // impulses until the frame starts, then forces
    phys_vec3 m_torque_sum;
    float m_inv_mass = 0.0f;
    float m_max_avel = 1000.0f;
    float m_max_delta_t = RIGID_BODY_MAX_DELTA_T;
    uint32_t m_flags = 0;
    uint32_t m_tick = 0;
    pulse_sum_node *m_node = nullptr;
    int m_constraint_count = 0;
    int m_contact_count = 0;
    int m_stable_min_contact_count = 0;
    float m_stable_energy_time = 0.0f;
    float m_largest_vel_sq = 1000.0f;
    float m_t_drag_coef = 0.0f;
    float m_a_drag_coef = 0.0f;
    void *m_userdata = nullptr;
    rb_inplace_partition_node m_partition_node;
    int m_partition_num_steps = 0;
    float m_partition_delta_t = 0.0f;
    rigid_body *m_next_partition = nullptr;

    bool is_environment_rigid_body() const { return (m_flags & FLAG_ENVIRONMENT) != 0; }
    bool is_user_rigid_body() const { return (m_flags & FLAG_USER) != 0; }
    bool is_dynamic() const { return (m_flags & (FLAG_ENVIRONMENT | FLAG_USER)) == 0; }

    void set(const phys_vec3 &inertia, float mass, const phys_mat44 &mat, const phys_vec3 &tVel, const phys_vec3 &aVel,
             int stableMinContactCount);
    void set_environment();
    void set_t_vel(const phys_vec3 &v);
    void set_a_vel(const phys_vec3 &v);
    void add_force(const phys_vec3 &impulse); // caps the sum
    void set_torque_sum(const phys_vec3 &torque);
    void cap_force_sum();
    // An impulse at a point of the world.
    void add_force(const phys_vec3 &point, const phys_vec3 &impulse, float torqueScale);

    phys_vec3 get_inertia_multiply(const phys_vec3 &v) const; // of a vector in the world
    phys_vec3 get_point_vel(const phys_vec3 &r) const { return m_t_vel + phys_cross(m_a_vel, r); }

    void collision_prolog(float deltaT);
    void swap_last_position();
    void apply_moved_vec();
    void integrate_vel(float deltaT);
    void integrate_pos(float deltaT);
    void check_stable(float deltaT);
};

// Follows a pose of the game and is not moved by others.
struct user_rigid_body : rigid_body, phys_free_list_node<user_rigid_body>
{
    using phys_free_list_node<user_rigid_body>::m_prev_T_internal;
    using phys_free_list_node<user_rigid_body>::m_next_T_internal;

    const phys_mat44 *m_dictator = nullptr;
    phys_mat44 m_dictator_mat;

    void set(const phys_mat44 &mat, bool inFrameAdvance, float deltaT);
    void user_collision_prolog(float deltaT);
    void user_integrate_pos(float deltaT);
};

} // namespace qos
