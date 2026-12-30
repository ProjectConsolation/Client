#include "phys_constraints.h"

namespace qos
{

constexpr float LIMIT_PULSE = 10000000.0f;
constexpr float ANGULAR_LIMIT_MAX_VEL = 5.0f;

static phys_vec3 to_world(const rigid_body *rb, const phys_vec3 &dirLoc) { return phys_multiply(rb->m_mat, dirLoc); }

// b2's reference direction turned about its axis to a limit.
static phys_vec3 turned_ref(const phys_vec3 &b2_axis_loc, const phys_vec3 &b2_ref_loc, float theta)
{
    return phys_unitize(phys_multiply(make_rotate(b2_axis_loc, theta), b2_ref_loc));
}

// Whether the turn from b1_ref to b2_ref about b2_axis is near or past a limit.
static bool past_min_limit(const phys_vec3 &b1_ref, const phys_vec3 &b2_ref_min, const phys_vec3 &b2_axis)
{
    return !(phys_dot(phys_cross(b1_ref, b2_ref_min), b2_axis) < -HINGE_ANGLE_TOLERANCE);
}
static bool past_max_limit(const phys_vec3 &b1_ref, const phys_vec3 &b2_ref_max, const phys_vec3 &b2_axis)
{
    return !(HINGE_ANGLE_TOLERANCE < phys_dot(phys_cross(b1_ref, b2_ref_max), b2_axis));
}

static void create_angular_limit(pulse_sum_constraint_solver &psys, rigid_body *b1, const phys_vec3 &b1_a, rigid_body *b2,
                                 const phys_vec3 &b2_a, const phys_vec3 &ud, pulse_sum_cache *cache, float deltaT)
{
    pulse_sum_angular *psa = psys.create_pulse_sum_angular(b1, b1_a, b2, b2_a, ud, cache);
    if (!psa)
        return;
    psa->set_max(-LIMIT_PULSE, 0.0f);
    psa->setup_vel_uni_standard(deltaT, ANGULAR_LIMIT_MAX_VEL);
}

// ---- point ----

// jb_mp_s: 0x101B99A0
void rigid_body_constraint_point::setup_constraint(pulse_sum_constraint_solver &psys, float deltaT)
{
    psys.create_point(b1, to_world(b1, m_b1_r_loc), b2, to_world(b2, m_b2_r_loc), m_ps_cache_list, deltaT, m_spring_enabled, m_spring_k,
                      m_damp_k);
}

// jb_mp_s: 0x101B73A0
void rigid_body_constraint_point::epilog_vel_constraint()
{
    m_stress = 0.0f;
    for (const pulse_sum_cache &cache : m_ps_cache_list)
        m_stress += cache.m_pulse_sum * cache.m_pulse_sum;
}

// ---- hinge ----

// jb_mp_s: 0x101B85C0
void rigid_body_constraint_hinge::set(const phys_vec3 &b1_r_loc, const phys_vec3 &b2_r_loc, const phys_vec3 &b1_axis_loc,
                                      const phys_vec3 &b2_axis_loc, const phys_vec3 &b1_ref_loc, const phys_vec3 &b2_ref_loc,
                                      float thetaMin, float thetaMax, float dampK)
{
    m_theta_min = thetaMin;
    m_theta_max = thetaMax;
    m_b1_r_loc = b1_r_loc;
    m_b1_axis_loc = phys_unitize(b1_axis_loc);
    m_b1_ref_loc = phys_unitize(b1_ref_loc);
    m_b1_a1_loc = construct_orth_ud(m_b1_axis_loc);
    m_b1_a2_loc = phys_cross(m_b1_axis_loc, m_b1_a1_loc);
    m_damp_k = dampK;
    set_b2(b2_r_loc, b2_axis_loc, b2_ref_loc);
}

void rigid_body_constraint_hinge::set_b2(const phys_vec3 &b2_r_loc, const phys_vec3 &b2_axis_loc, const phys_vec3 &b2_ref_loc)
{
    m_b2_r_loc = b2_r_loc;
    m_b2_axis_loc = phys_unitize(b2_axis_loc);
    const phys_vec3 ref = phys_unitize(b2_ref_loc);
    m_b2_ref_min_loc = turned_ref(m_b2_axis_loc, ref, m_theta_min);
    m_b2_ref_max_loc = turned_ref(m_b2_axis_loc, ref, m_theta_max);
}

// jb_mp_s: 0x101B81B0
void rigid_body_constraint_hinge::prolog_vel_constraint()
{
    const uint32_t flags = m_flags & ~(uint32_t)(FLAG_MIN_ACTIVE | FLAG_MAX_ACTIVE);
    if (m_flags & FLAG_ALL_LIMITS_ONCE)
    {
        m_flags = flags;
        return;
    }
    const phys_vec3 b1_ref = phys_multiply(b1->m_next_mat, m_b1_ref_loc);
    const phys_vec3 b2_ref_min = phys_multiply(b2->m_next_mat, m_b2_ref_min_loc);
    const phys_vec3 b2_ref_max = phys_multiply(b2->m_next_mat, m_b2_ref_max_loc);
    m_flags = flags;
    if (flags & FLAG_NEAREST_LIMIT)
    {
        m_flags |= phys_dot(b1_ref, b2_ref_min) < phys_dot(b1_ref, b2_ref_max) ? FLAG_MAX_ACTIVE : FLAG_MIN_ACTIVE;
        return;
    }
    const phys_vec3 b2_axis = phys_multiply(b2->m_next_mat, m_b2_axis_loc);
    if (past_min_limit(b1_ref, b2_ref_min, b2_axis))
        m_flags |= FLAG_MIN_ACTIVE;
    if (past_max_limit(b1_ref, b2_ref_max, b2_axis))
        m_flags |= FLAG_MAX_ACTIVE;
}

// jb_mp_s: 0x101B9A10
void rigid_body_constraint_hinge::setup_constraint(pulse_sum_constraint_solver &psys, float deltaT)
{
    if (!(m_flags & FLAG_NO_POINT))
        psys.create_point(b1, to_world(b1, m_b1_r_loc), b2, to_world(b2, m_b2_r_loc), m_ps_cache, deltaT, false, 0.0f, 0.0f);

    const phys_vec3 b2_axis = to_world(b2, m_b2_axis_loc);
    psys.create_hinge(b1, to_world(b1, m_b1_axis_loc), b2, b2_axis, to_world(b1, m_b1_a1_loc), to_world(b1, m_b1_a2_loc), &m_ps_cache[4],
                      deltaT);

    if (m_damp_k > 0.0000099999997f)
    {
        if (pulse_sum_angular *psa = psys.create_pulse_sum_angular(b1, PHYS_ZERO_VEC, b2, PHYS_ZERO_VEC, b2_axis, &m_ps_cache[3]))
            psa->set_max(-(m_damp_k * deltaT), m_damp_k * deltaT);
    }

    const phys_vec3 b1_ref = to_world(b1, m_b1_ref_loc);
    if (m_flags & FLAG_MIN_ACTIVE)
        create_angular_limit(psys, b1, b1_ref, b2, to_world(b2, m_b2_ref_min_loc), -b2_axis, &m_ps_cache[6], deltaT);
    if (m_flags & FLAG_MAX_ACTIVE)
        create_angular_limit(psys, b1, b1_ref, b2, to_world(b2, m_b2_ref_max_loc), b2_axis, &m_ps_cache[7], deltaT);
}

// ---- distance ----

// jb_mp_s: 0x101B7350
void rigid_body_constraint_distance::set(const phys_vec3 &b1_r_loc, const phys_vec3 &b2_r_loc, float minDistance, float maxDistance)
{
    m_b1_r_loc = b1_r_loc;
    m_b2_r_loc = b2_r_loc;
    m_min_distance = minDistance;
    m_max_distance = maxDistance;
    m_next_max_distance = maxDistance;
    m_max_distance_vel = 0.0f;
    m_damp_coef = 0.0f;
    m_flags = FLAG_ACTIVE;
}

// jb_mp_s: 0x101B7B30
void rigid_body_constraint_distance::setup_constraint(pulse_sum_constraint_solver &psys, float deltaT)
{
    constexpr float MAX_CORRECTION_VEL = 1700.0f;
    constexpr float DAMP_WINDOW = 0.1f; // damps only while the rope is about tight
    constexpr float MIN_LENGTH = 0.000099999997f;

    if (!(m_flags & FLAG_ACTIVE))
        return;
    const phys_vec3 b1_r = to_world(b1, m_b1_r_loc);
    const phys_vec3 b2_r = to_world(b2, m_b2_r_loc);
    const phys_vec3 p1 = b1->m_mat.w + b1_r;
    const phys_vec3 p2 = b2->m_mat.w + b2_r;
    const phys_vec3 d = p2 - p1;
    const float distanceSq = phys_abs_squared(d);
    if (distanceSq < 0.0000010000001f)
        return;
    const phys_vec3 ud = d * (1.0f / std::sqrt(distanceSq));

    pulse_sum_normal *longest = psys.create_pulse_sum_normal();
    if (!longest)
        return;
    longest->set(b1_r, b2_r, b1, b2, -ud, &m_ps_cache_list[0]);
    longest->set_max(-LIMIT_PULSE, 0.0f);
    longest->setup_vel_uni_standard(deltaT, MAX_CORRECTION_VEL, -m_max_distance);
    longest->m_right_side += m_max_distance_vel;

    if (m_min_distance > 0.0099999998f)
    {
        if (pulse_sum_normal *shortest = psys.create_pulse_sum_normal())
        {
            shortest->set(b1_r, b2_r, b1, b2, ud, &m_ps_cache_list[1]);
            shortest->set_max(-LIMIT_PULSE, 0.0f);
            shortest->setup_vel_uni_standard(deltaT, MAX_CORRECTION_VEL, m_min_distance);
        }
    }

    if (!(m_damp_coef > 0.0000099999997f))
        return;
    const float windowMin = m_max_distance - DAMP_WINDOW;
    const float windowMax = m_max_distance + DAMP_WINDOW;
    if (distanceSq < windowMin * windowMin || distanceSq > windowMax * windowMax)
        return;

    // Damp the swinging: the velocity across the rope, or else the way the pulse above will push.
    phys_vec3 dir = longest->get_relative_velocity();
    dir -= ud * phys_dot(dir, ud);
    float length = phys_abs(dir);
    if (length < MIN_LENGTH)
    {
        dir = longest->get_relative_velocity_change_dir();
        dir -= ud * phys_dot(dir, ud);
        length = phys_abs(dir);
    }
    if (!(length > MIN_LENGTH))
        return;
    pulse_sum_normal *damp = psys.create_pulse_sum_normal();
    if (!damp)
        return;
    // Both arms go to the same point, so the pulse is one force and not a couple.
    const bool atB2 = (m_flags & FLAG_DAMP_AT_B2) != 0;
    damp->set(atB2 ? p2 - b1->m_mat.w : b1_r, atB2 ? b2_r : p1 - b2->m_mat.w, b1, b2, dir * (1.0f / length), &m_ps_cache_list[2]);
    damp->m_cfm = 1.0f / (m_damp_coef * deltaT);
    damp->m_denom += damp->m_cfm;
    damp->set_max(-LIMIT_PULSE, LIMIT_PULSE);
}

// ---- ragdoll joint ----

// jb_mp_s: 0x1041C580
void rigid_body_constraint_ragdoll::set_hinge(const phys_vec3 &b1_axis_loc, const phys_vec3 &b2_axis_loc, const phys_vec3 &b1_ref_loc,
                                              const phys_vec3 &b2_ref_loc, float thetaMin, float thetaMax)
{
    set_swivel(b1_axis_loc, b2_axis_loc, b1_ref_loc, b2_ref_loc, thetaMin, thetaMax);
    m_flags = (m_flags & ~(uint32_t)FLAG_SWIVEL) | FLAG_HINGE;
    m_b1_a1_loc = construct_orth_ud(m_b1_axis_loc);
    m_b1_a2_loc = phys_cross(m_b1_axis_loc, m_b1_a1_loc);
}

// jb_mp_s: 0x1041B970
void rigid_body_constraint_ragdoll::set_swivel(const phys_vec3 &b1_axis_loc, const phys_vec3 &b2_axis_loc, const phys_vec3 &b1_ref_loc,
                                               const phys_vec3 &b2_ref_loc, float thetaMin, float thetaMax)
{
    m_b1_axis_loc = phys_unitize(b1_axis_loc);
    m_b2_axis_loc = phys_unitize(b2_axis_loc);
    m_b1_ref_loc = phys_unitize(b1_ref_loc);
    m_b2_ref_min_loc = turned_ref(m_b2_axis_loc, b2_ref_loc, thetaMin);
    m_b2_ref_max_loc = turned_ref(m_b2_axis_loc, b2_ref_loc, thetaMax);
    m_flags |= FLAG_SWIVEL;
}

// jb_mp_s: 0x1041B940 and 0x1041AB60
void rigid_body_constraint_ragdoll::add_joint_limit(const phys_vec3 &b1_ud_loc, float thetaLimit)
{
    if (m_joint_limits_count >= MAX_JOINT_LIMITS)
        return;
    ragdoll_joint_limit_info &limit = m_joint_limits[m_joint_limits_count++];
    limit.m_b1_ud_loc = phys_unitize(b1_ud_loc);
    limit.m_b1_ud_limit_co = std::cos(thetaLimit);
    limit.m_b1_ud_limit_si = std::sin(thetaLimit);
    // Reads like a slip for max: a limit wider than 2.5 degrees is always active. Kept.
    const float active = thetaLimit - 0.04363323f;
    limit.m_b1_ud_active_limit_co = std::cos(active > 0.0f ? 0.0f : active);
}

// jb_mp_s: 0x1041AB10
void rigid_body_constraint_ragdoll::set_damp_k(float dampK)
{
    m_damp_k = dampK;
    if (dampK <= 0.0f)
        m_flags &= ~(uint32_t)FLAG_DAMP;
    else
        m_flags |= FLAG_DAMP;
}

// Inlined in 0x101CDF60.
float rigid_body_constraint_ragdoll::pull_together()
{
    const phys_vec3 d = phys_full_multiply(b1->m_mat, m_b1_r_loc) - phys_full_multiply(b2->m_mat, m_b2_r_loc);
    b1->m_mat.w -= d;
    return phys_abs_squared(d);
}

// jb_mp_s: 0x1041AC80
void rigid_body_constraint_ragdoll::prolog_vel_constraint()
{
    if (m_flags & FLAG_ALWAYS_ACTIVE)
    {
        m_flags |= FLAG_MIN_ACTIVE | FLAG_MAX_ACTIVE;
        for (int i = 0; i < m_joint_limits_count; ++i)
            m_flags |= FLAG_JOINT_LIMIT_ACTIVE << i;
        return;
    }

    const phys_vec3 b2_axis = phys_multiply(b2->m_next_mat, m_b2_axis_loc);
    phys_vec3 b1_ref = phys_multiply(b1->m_next_mat, m_b1_ref_loc);
    if (m_flags & FLAG_SWIVEL)
    {
        for (int i = 0; i < m_joint_limits_count; ++i)
        {
            const ragdoll_joint_limit_info &limit = m_joint_limits[i];
            const uint32_t bit = FLAG_JOINT_LIMIT_ACTIVE << i;
            if (limit.m_b1_ud_active_limit_co < phys_dot(phys_multiply(b1->m_next_mat, limit.m_b1_ud_loc), b2_axis))
                m_flags &= ~bit;
            else
                m_flags |= bit;
        }
        b1_ref = phys_multiply(make_rotate(phys_multiply(b1->m_next_mat, m_b1_axis_loc), b2_axis), b1_ref);
    }
    m_flags &= ~(uint32_t)(FLAG_MIN_ACTIVE | FLAG_MAX_ACTIVE);
    if (past_min_limit(b1_ref, phys_multiply(b2->m_next_mat, m_b2_ref_min_loc), b2_axis))
        m_flags |= FLAG_MIN_ACTIVE;
    if (past_max_limit(b1_ref, phys_multiply(b2->m_next_mat, m_b2_ref_max_loc), b2_axis))
        m_flags |= FLAG_MAX_ACTIVE;
}

// jb_mp_s: 0x1041D420
void rigid_body_constraint_ragdoll::setup_hinge(pulse_sum_constraint_solver &psys, const phys_vec3 &b1_ref, const phys_vec3 &b2_axis,
                                                float deltaT)
{
    if (m_flags & FLAG_MIN_ACTIVE)
        create_angular_limit(psys, b1, b1_ref, b2, to_world(b2, m_b2_ref_min_loc), -b2_axis, &m_ps_cache_list[6], deltaT);
    if (m_flags & FLAG_MAX_ACTIVE)
        create_angular_limit(psys, b1, b1_ref, b2, to_world(b2, m_b2_ref_max_loc), b2_axis, &m_ps_cache_list[7], deltaT);
}

// jb_mp_s: 0x1041D610
void rigid_body_constraint_ragdoll::setup_constraint(pulse_sum_constraint_solver &psys, float deltaT)
{
    constexpr float MIN_LENGTH = 0.000099999997f;

    psys.create_point(b1, to_world(b1, m_b1_r_loc), b2, to_world(b2, m_b2_r_loc), m_ps_cache_list, deltaT, false, 0.0f, 0.0f);
    const phys_vec3 b1_axis = to_world(b1, m_b1_axis_loc);
    const phys_vec3 b2_axis = to_world(b2, m_b2_axis_loc);

    if (m_flags & FLAG_DAMP)
    {
        phys_vec3 dir = b2->m_a_vel - b1->m_a_vel;
        const float length = phys_abs(dir);
        dir = length <= MIN_LENGTH ? b2_axis : dir * (1.0f / length);
        if (pulse_sum_angular *psa = psys.create_pulse_sum_angular(b1, PHYS_ZERO_VEC, b2, PHYS_ZERO_VEC, dir, &m_ps_cache_list[3]))
        {
            if (m_flags & FLAG_SOFT_DAMP)
            {
                psa->m_cfm = 1.0f / (m_damp_k * deltaT);
                psa->m_denom += psa->m_cfm;
                psa->set_max(-LIMIT_PULSE, LIMIT_PULSE);
            }
            else
                psa->set_max(-(m_damp_k * deltaT), m_damp_k * deltaT);
        }
    }

    if (m_flags & FLAG_HINGE)
    {
        psys.create_hinge(b1, b1_axis, b2, b2_axis, to_world(b1, m_b1_a1_loc), to_world(b1, m_b1_a2_loc), &m_ps_cache_list[4], deltaT);
        setup_hinge(psys, to_world(b1, m_b1_ref_loc), b2_axis, deltaT);
    }

    if (!(m_flags & FLAG_SWIVEL))
        return;
    for (int i = 0; i < m_joint_limits_count && !(m_flags & FLAG_NO_JOINT_LIMITS); ++i)
    {
        if (!(m_flags & (FLAG_JOINT_LIMIT_ACTIVE << i)))
            continue;
        const ragdoll_joint_limit_info &limit = m_joint_limits[i];
        const phys_vec3 b1_ud = to_world(b1, limit.m_b1_ud_loc);
        const phys_vec3 side = b2_axis - b1_ud * phys_dot(b1_ud, b2_axis);
        const float length = phys_abs(side);
        if (!(length >= MIN_LENGTH))
            continue;
        // The direction on the cone that is nearest to the axis of b2.
        const phys_vec3 onCone = b1_ud * limit.m_b1_ud_limit_co + side * (limit.m_b1_ud_limit_si / length);
        const phys_vec3 axis = phys_cross(onCone, b1_ud) * (1.0f / limit.m_b1_ud_limit_si);
        create_angular_limit(psys, b1, onCone, b2, b2_axis, axis, &m_ps_cache_list[8 + i], deltaT);
    }
    if (m_flags & (FLAG_MIN_ACTIVE | FLAG_MAX_ACTIVE))
        setup_hinge(psys, phys_multiply(make_rotate(b1_axis, b2_axis), to_world(b1, m_b1_ref_loc)), b2_axis, deltaT);
}

// ---- angular actuator ----

// jb_mp_s: 0x101B7640
void rigid_body_constraint_angular_actuator::set(float power, const phys_mat44 &targetMat)
{
    m_power = power;
    m_power_scale = 1.0f;
    m_target_mat = targetMat;
    m_next_target_mat = targetMat;
    m_a_vel = {};
    m_enabled = true;
}

// jb_mp_s: 0x101B7AB0
void rigid_body_constraint_angular_actuator::outer_prolog_update(float deltaT)
{
    m_target_mat.w = {};
    m_next_target_mat.w = {};
    phys_vec3 tVel;
    phys_calc_velocities(m_target_mat, m_next_target_mat, deltaT, tVel, m_a_vel);
}

// jb_mp_s: 0x101B76B0
void rigid_body_constraint_angular_actuator::inner_update(float deltaT)
{
    m_target_mat = phys_multiply_rotation(make_rotate(m_a_vel, deltaT), m_target_mat);
}

// jb_mp_s: 0x101B95E0
void rigid_body_constraint_angular_actuator::setup_constraint(pulse_sum_constraint_solver &psys, float deltaT)
{
    if (!m_enabled)
        return;
    const phys_mat44 target = phys_multiply_rotation(b1->m_mat, m_target_mat);
    const phys_vec3 aVel = to_world(b1, m_a_vel);
    const phys_vec3 *targetRows[3] = {&target.x, &target.y, &target.z};
    const phys_vec3 *rows[3] = {&b2->m_mat.x, &b2->m_mat.y, &b2->m_mat.z};
    const float maxPulse = m_power * m_power_scale * deltaT;
    for (int i = 0; i < 3; ++i)
    {
        const phys_vec3 &ud = *targetRows[(i + 1) % 3];
        pulse_sum_angular *psa = psys.create_pulse_sum_angular(b1, *targetRows[i], b2, *rows[i], ud, &m_ps_cache_list[i]);
        if (!psa)
            return;
        psa->set_max(-maxPulse, maxPulse);
        psa->m_big_dirt = -psa->get_pos() / deltaT;
        psa->m_right_side = -phys_dot(ud, aVel);
    }
}

// ---- contact ----

// jb_mp_s: 0x101B0E20
void rigid_body_constraint_contact::setup_constraint(pulse_sum_constraint_solver &psys, float deltaT)
{
    m_list_contact_point_info_last = nullptr;
    for (const contact_point_info *cpi = m_list_contact_point_info; cpi; cpi = cpi->m_next_link)
        psys.create_contact(b1, b2, *cpi, deltaT);
}

// jb_mp_s: 0x10126000 and 0x10125FC0
void rigid_body_constraint_contact::epilog()
{
    if (b2->is_environment_rigid_body())
    {
        for (const contact_point_info *cpi = m_list_contact_point_info; cpi; cpi = cpi->m_next_link)
        {
            if (cpi->m_translation_lambda < b1->m_smallest_lambda)
                b1->m_smallest_lambda = cpi->m_translation_lambda;
        }
    }
    m_list_contact_point_info_last = m_list_contact_point_info;
    m_list_contact_point_info = nullptr;
}

} // namespace qos
