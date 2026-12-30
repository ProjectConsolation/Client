#pragma once

// All bodies and constraints, and how they move in a frame.

#include "phys_broad_phase.h"
#include "phys_constraints.h"

namespace qos
{

struct physics_system_config
{
    size_t contact_memory = 700000;      // twice. The DLL's 344400 with its smaller pointers
    size_t scratch_memory = 12582912;    // for a step. The DLL has 5242880
    broad_phase_config broad_phase;
};

struct physics_system
{
    phys_free_list<rigid_body> m_rigid_bodies;
    phys_free_list<user_rigid_body> m_user_rigid_bodies;
    phys_free_list<rigid_body_constraint_point> m_points;
    phys_free_list<rigid_body_constraint_hinge> m_hinges;
    phys_free_list<rigid_body_constraint_distance> m_distances;
    phys_free_list<rigid_body_constraint_ragdoll> m_ragdolls;
    phys_free_list<rigid_body_constraint_angular_actuator> m_angular_actuators;
    phys_free_list<rigid_body_constraint_contact> m_contacts;

    rigid_body m_environment_rigid_body;
    float m_max_delta_t = 1.0f;
    int m_max_vel_iters = 8;
    int m_max_vel_pos_iters = 4;
    bool m_in_collision = false; // new user bodies must catch up with the step

    // Called in each step when all know where they want to go. Without it only broad_phase.collide runs.
    void (*m_collision_callback)() = nullptr;

    broad_phase_memory m_broad_phase;

    // Sets the globals. heap keeps everything that is not for one step only. false: it is too small.
    bool init(phys_memory_heap *heap, const physics_system_config &config);

    template <typename C>
    static C *create_constraint(phys_free_list<C> &list, rigid_body *b1, rigid_body *b2)
    {
        C *c = list.add();
        if (c)
        {
            c->b1 = b1;
            c->b2 = b2;
        }
        return c;
    }
    void destroy_all_constraints(const rigid_body *rb);
    void destroy_rigid_body(rigid_body *rb);
    void destroy_user_rigid_body(user_rigid_body *rb);

    void frame_advance(float deltaT);
    // All shapes against each other, as part of the collision callback.
    void collide() { m_broad_phase.collide(m_scratch_buffer, m_scratch_size); }
    float get_step_delta_t() const { return m_delta_t; }

    // Null when the memory for contacts is full.
    contact_point_info *create_contact_point_info(int pointCount);
    rigid_body_constraint_contact *find_or_create_contact(rigid_body *b1, rigid_body *b2);

private:
    phys_memory_heap m_contact_heaps[2]; // this step's and the last one's, which has the pulses for the warm start
    int m_contact_heap = 0;
    void *m_scratch_buffer = nullptr;
    size_t m_scratch_size = 0;
    float m_delta_t = 0.0f;
    int m_tick = 0;
    phys_pair_table<rigid_body_constraint_contact> m_contact_table;

    void destroy_contact(rigid_body_constraint_contact *rbc);
    void step(float deltaT, bool last);
    void delete_old_contacts();
    void sort_contacts(phys_memory_heap *scratch);
    rigid_body *make_partitions(phys_memory_heap *scratch, float deltaT, int *maxSteps);
    template <typename C, C *rb_inplace_partition_node::*LIST>
    static void distribute(C *first);
    template <typename C>
    static void join_partitions(C *first);
};

extern physics_system *g_physics_system;

} // namespace qos
