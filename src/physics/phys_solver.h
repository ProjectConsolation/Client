#pragma once

#include "rigid_body.h"

namespace qos
{

struct contact_point_info;

// The pulse of the last step, for a warm start. Only good when m_id is the last step's.
struct pulse_sum_cache
{
    int32_t m_id = -1;
    float m_pulse_sum = 0.0f;
};
static_assert(sizeof(pulse_sum_cache) == 8);

struct pulse_sum_node
{
    pulse_sum_node *m_next = nullptr;
    phys_mat44 m_inv_inertia; // in the world
    phys_vec3 m_t_vel;        // what the pulses changed so far
    phys_vec3 m_a_vel;
    float m_inv_mass = 0.0f;
    rigid_body *m_rb = nullptr;
};

// A pulse along a line through a point of each body.
struct pulse_sum_normal
{
    enum : uint32_t
    {
        FLAG_FRICTION = 1, // the limits follow another pulse
        FLAG_CLAMPED = 2,
    };

    pulse_sum_normal *m_next = nullptr;
    phys_vec3 m_ud;
    phys_vec3 m_b1_r;
    phys_vec3 m_b2_r; // a point of the world when b2 is not solved
    phys_vec3 m_b1_ap;
    phys_vec3 m_b2_ap; // the velocity of that point when b2 is not solved
    float m_pulse_sum_min = 0.0f;
    float m_pulse_sum_max = 0.0f;
    float m_pulse_sum = 0.0f;
    float m_right_side = 0.0f;
    float m_big_dirt = 0.0f; // the correction of the position
    float m_cfm = 0.0f;
    float m_denom = 0.0f;
    pulse_sum_node *m_b1 = nullptr;
    pulse_sum_node *m_b2 = nullptr;
    pulse_sum_cache *m_cache = nullptr;
    uint32_t m_flags = 0;

    void set(const phys_vec3 &b1_r, const phys_vec3 &b2_r, rigid_body *b1, rigid_body *b2, const phys_vec3 &ud, pulse_sum_cache *cache);
    float get_pos() const;
    phys_vec3 get_relative_velocity() const;
    phys_vec3 get_relative_velocity_change_dir() const;
    void set_max(float min, float max)
    {
        m_pulse_sum_min = min;
        m_pulse_sum_max = max;
    }
    void setup_vel_uni_standard(float deltaT, float maxVel, float posAdjust);
    void prolog(int lastId, float deltaT);
    void relax(float *largest);
    float clamp_pulse_sum(float pulse);
    void apply(float pulse);
};

struct pulse_sum_point
{
    pulse_sum_point *m_next = nullptr;
    phys_vec3 m_b1_r;
    phys_vec3 m_b2_r;
    phys_vec3 m_b1_ap[3];
    phys_vec3 m_b2_ap[3];
    phys_vec3 m_b2_vel; // when b2 is not solved
    phys_vec3 m_pulse_sum;
    phys_vec3 m_right_side;
    phys_vec3 m_big_dirt;
    phys_vec3 m_inv_a[3];
    phys_vec3 m_denom;
    float m_cfm = 0.0f;
    pulse_sum_node *m_b1 = nullptr;
    pulse_sum_node *m_b2 = nullptr;
    pulse_sum_cache *m_cache = nullptr; // 3

    void set(rigid_body *b1, rigid_body *b2, const phys_vec3 &b1_r, const phys_vec3 &b2_r, pulse_sum_cache *cache, float deltaT,
             bool spring, float springK, float dampK);
    void prolog(int lastId, float deltaT);
    void relax(float *largest);
    void apply(const phys_vec3 &pulse);
};

// A turning pulse about an axis.
struct pulse_sum_angular
{
    pulse_sum_angular *m_next = nullptr;
    phys_vec3 m_ud;
    phys_vec3 m_a1; // held together: a1 of b1 and a2 of b2
    phys_vec3 m_a2;
    phys_vec3 m_b1_ap;
    phys_vec3 m_b2_ap; // the angular velocity of b2 when it is not solved
    float m_pulse_sum_min = 0.0f;
    float m_pulse_sum_max = 0.0f;
    float m_pulse_sum = 0.0f;
    float m_right_side = 0.0f;
    float m_big_dirt = 0.0f;
    float m_cfm = 0.0f;
    float m_denom = 0.0f;
    pulse_sum_node *m_b1 = nullptr;
    pulse_sum_node *m_b2 = nullptr;
    pulse_sum_cache *m_cache = nullptr;

    void set(rigid_body *b1, const phys_vec3 &b1_a, rigid_body *b2, const phys_vec3 &b2_a, const phys_vec3 &ud, pulse_sum_cache *cache);
    float get_pos() const;
    void set_max(float min, float max)
    {
        m_pulse_sum_min = min;
        m_pulse_sum_max = max;
    }
    void setup_vel_uni_standard(float deltaT, float maxVel);
    void setup_vel_bi_standard(float deltaT);
    void prolog(int lastId, float deltaT);
    void relax(float *largest);
    void apply(float pulse);
};

struct psc_contact_point
{
    phys_vec3 m_b1_r;
    phys_vec3 m_b2_r;
    phys_vec3 m_fric_dir;
    phys_vec3 m_b1_ap;
    phys_vec3 m_b2_ap; // the velocity of the point when b2 is not solved
    phys_vec3 m_b1_ap_fric;
    phys_vec3 m_b2_ap_fric;
    float m_pulse_sum = 0.0f;
    float m_pulse_sum_fric = 0.0f;
    float m_right_side = 0.0f;
    float m_right_side_fric = 0.0f;
    float m_big_dirt = 0.0f;
    float m_denom = 0.0f;
    float m_denom_fric = 0.0f;
    float m_denom_normal_fric = 0.0f;
    pulse_sum_cache *m_cache = nullptr; // 2
};

struct pulse_sum_contact
{
    pulse_sum_contact *m_next = nullptr;
    phys_vec3 m_ud;
    float m_fric_coef = 0.0f;
    pulse_sum_node *m_b1 = nullptr;
    pulse_sum_node *m_b2 = nullptr;
    psc_contact_point *m_points = nullptr;
    int m_point_count = 0;

    void set(rigid_body *b1, rigid_body *b2, const contact_point_info &cpi, float deltaT);
    phys_vec3 get_relative_velocity(const psc_contact_point &p, bool last) const;
    float get_pos(const psc_contact_point &p) const;
    void calc_fric_dir(psc_contact_point &p, const phys_vec3 &relVel) const;
    void setup_dirs(psc_contact_point &p, const phys_vec3 &relVel) const;
    void setup_vel(psc_contact_point &p, const phys_vec3 &relVel, float bounce, float maxBounceVel, float deltaT, float maxCorrectionVel) const;
    void prolog(int lastId, float deltaT);
    void relax(float *largest);
    void epilog(int id, float deltaT);
    void apply(const psc_contact_point &p, float pulse, float pulseFric) const;
};

// Items in the order they were made.
template <typename T>
struct phys_link_list
{
    T *m_first = nullptr;
    T *m_last = nullptr;

    void add(T *item)
    {
        item->m_next = nullptr;
        if (m_last)
            m_last->m_next = item;
        else
            m_first = item;
        m_last = item;
    }
};

struct pulse_sum_constraint_solver
{
    phys_memory_heap *m_heap = nullptr;
    int m_last_id = 0; // the step the caches must be from
    int m_id = 0;      // the id they get
    int m_max_vel_iters = 0;
    int m_max_vel_pos_iters = 0;
#ifdef PHYS_CHECK_NO_TOLERANCE // only to measure what the tolerance does, never for the game
    float m_vel_tolerance = 1e-10f; // not 0: iterate starts with twice the tolerance and would never run
    float m_vel_pos_tolerance = 1e-10f;
#else
    float m_vel_tolerance = 11.5600004f; // 3.4 * 3.4: it stops when no velocity changes by more than 3.4 units/s
    float m_vel_pos_tolerance = 289.0f;  // 17 * 17
#endif
    float m_delta_t = 0.0f;

    phys_link_list<pulse_sum_node> m_nodes;
    phys_link_list<pulse_sum_normal> m_normals;
    phys_link_list<pulse_sum_point> m_points;
    phys_link_list<pulse_sum_angular> m_angulars;
    phys_link_list<pulse_sum_contact> m_contacts;

    // Null when the scratch heap is full.
    pulse_sum_node *create_pulse_sum_node(rigid_body *rb);
    pulse_sum_normal *create_pulse_sum_normal();
    pulse_sum_point *create_point(rigid_body *b1, const phys_vec3 &b1_r, rigid_body *b2, const phys_vec3 &b2_r, pulse_sum_cache *cache,
                                  float deltaT, bool spring, float springK, float dampK);
    pulse_sum_angular *create_pulse_sum_angular(rigid_body *b1, const phys_vec3 &b1_a, rigid_body *b2, const phys_vec3 &b2_a,
                                                const phys_vec3 &ud, pulse_sum_cache *cache);
    // Keeps b1Axis and b2Axis together. a1 and a2 are at right angles to b1Axis.
    void create_hinge(rigid_body *b1, const phys_vec3 &b1Axis, rigid_body *b2, const phys_vec3 &b2Axis, const phys_vec3 &a1,
                      const phys_vec3 &a2, pulse_sum_cache *cache, float deltaT);
    void create_contact(rigid_body *b1, rigid_body *b2, const contact_point_info &cpi, float deltaT);
    void solve();

private:
    void iterate(int maxIterations, float tolerance);
};

// How a spring acts as a soft constraint.
void pulse_sum_calc_spring_params(float springK, float dampK, float deltaT, float *cfm, float *erp);

struct physics_system;

// One partition after another.
struct list_constraint_solver
{
    int m_first_id = 0;
    int m_end_id = 0; // of the whole frame
    int m_max_vel_iters = 0;
    int m_max_vel_pos_iters = 0;

    void solve_partition(phys_memory_heap *heap, rigid_body *partition) const;
};

} // namespace qos
