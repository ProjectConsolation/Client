#include "phys_solver.h"

#include "phys_constraints.h"

namespace qos
{

constexpr float PULSE_INFINITY = 10000000.0f;
constexpr float MIN_CORRECTION_DELTA_T = 0.0041666669f; // 1 / 240

static float correction_delta_t(float deltaT)
{
    return deltaT <= MIN_CORRECTION_DELTA_T ? MIN_CORRECTION_DELTA_T : deltaT;
}

// The speed that ends a depth, spread over a few steps, or the speed that may be left until contact.
static void setup_uni_standard(float pos, float deltaT, float maxVel, float &rightSide, float &bigDirt)
{
    bigDirt = -(pos / correction_delta_t(deltaT));
    if (bigDirt < 0.0f)
        bigDirt *= 0.30000001f;
    if (bigDirt < -maxVel)
        bigDirt = -maxVel;
    rightSide = 0.0f;
    if (bigDirt >= 0.0f)
    {
        rightSide = bigDirt;
        bigDirt = 0.0f;
    }
}

static float warm_start(pulse_sum_cache &cache, int lastId, float deltaT)
{
    if (cache.m_id != lastId)
        cache.m_pulse_sum = 0.0f;
    return cache.m_pulse_sum * deltaT;
}

static void raise(float *largest, float change)
{
    const float sq = change * change;
    if (sq > *largest)
        *largest = sq;
}

// jb_mp_s: 0x1011F1B0
void pulse_sum_calc_spring_params(float springK, float dampK, float deltaT, float *cfm, float *erp)
{
    const float kt = springK * deltaT;
    const float sum = dampK * deltaT + kt * deltaT;
    *cfm = 1.0f / sum;
    *erp = 1.0f / sum * kt * deltaT;
}

// ---- normal ----

// jb_mp_s: 0x101B21C0 and 0x10126020
void pulse_sum_normal::set(const phys_vec3 &b1_r, const phys_vec3 &b2_r, rigid_body *b1, rigid_body *b2, const phys_vec3 &ud,
                           pulse_sum_cache *cache)
{
    m_b1 = b1->m_node;
    m_b2 = b2->m_node;
    if (m_b1)
    {
        m_b1_r = b1_r;
        m_b2_r = b2_r;
        m_ud = ud;
        if (!m_b2)
        {
            m_b2_ap = b2->get_point_vel(b2_r);
            m_b2_r = b2->m_mat.w + b2_r;
        }
    }
    else
    {
        m_b1 = m_b2;
        m_b2 = nullptr;
        m_b1_r = b2_r;
        m_b2_r = b1->m_mat.w + b1_r;
        m_b2_ap = b1->get_point_vel(b1_r);
        m_ud = -ud;
    }
    m_cache = cache;
    m_flags = 0;

    m_b1_ap = phys_multiply(m_b1->m_inv_inertia, phys_cross(m_b1_r, m_ud));
    m_denom = phys_dot(m_ud, phys_cross(m_b1_ap, m_b1_r)) + m_b1->m_inv_mass;
    if (m_b2)
    {
        const phys_vec3 a = phys_cross(m_b2_r, m_ud);
        m_b2_ap = phys_multiply(m_b2->m_inv_inertia, a);
        m_denom += phys_dot(a, m_b2_ap) + m_b2->m_inv_mass;
    }
}

// jb_mp_s: 0x101B17E0
float pulse_sum_normal::get_pos() const
{
    const phys_vec3 p2 = m_b2 ? m_b2->m_rb->m_mat.w + m_b2_r : m_b2_r;
    return phys_dot(m_ud, m_b1->m_rb->m_mat.w + m_b1_r - p2);
}

// jb_mp_s: 0x101B1350
phys_vec3 pulse_sum_normal::get_relative_velocity() const
{
    return m_b1->m_rb->get_point_vel(m_b1_r) - (m_b2 ? m_b2->m_rb->get_point_vel(m_b2_r) : m_b2_ap);
}

// jb_mp_s: 0x101B1580
phys_vec3 pulse_sum_normal::get_relative_velocity_change_dir() const
{
    phys_vec3 v = m_ud * m_b1->m_inv_mass + phys_cross(m_b1_ap, m_b1_r);
    if (m_b2)
        v += m_ud * m_b2->m_inv_mass + phys_cross(m_b2_ap, m_b2_r);
    return v;
}

// jb_mp_s: 0x1011F200
void pulse_sum_normal::setup_vel_uni_standard(float deltaT, float maxVel, float posAdjust)
{
    setup_uni_standard(get_pos() + posAdjust, deltaT, maxVel, m_right_side, m_big_dirt);
    m_cfm = 0.0f;
}

// jb_mp_s: 0x101269C0
float pulse_sum_normal::clamp_pulse_sum(float pulse)
{
    if (m_pulse_sum_min > pulse)
    {
        m_flags |= FLAG_CLAMPED;
        return m_pulse_sum_min;
    }
    if (pulse > m_pulse_sum_max)
    {
        m_flags |= FLAG_CLAMPED;
        return m_pulse_sum_max;
    }
    m_flags &= ~FLAG_CLAMPED;
    return pulse;
}

// jb_mp_s: 0x10126AE0
void pulse_sum_normal::prolog(int lastId, float deltaT)
{
    m_right_side -= phys_dot(m_ud, get_relative_velocity());
    m_pulse_sum = clamp_pulse_sum(warm_start(*m_cache, lastId, deltaT));
    apply(m_pulse_sum);
}

// jb_mp_s: 0x10126A40
void pulse_sum_normal::relax(float *largest)
{
    phys_vec3 v = m_b1->m_t_vel + phys_cross(m_b1->m_a_vel, m_b1_r);
    if (m_b2)
        v -= m_b2->m_t_vel + phys_cross(m_b2->m_a_vel, m_b2_r);
    const float last = m_pulse_sum;
    m_pulse_sum = clamp_pulse_sum(last - (phys_dot(m_ud, v) + m_cfm * last - m_right_side) / m_denom);
    apply(m_pulse_sum - last);
    raise(largest, (m_pulse_sum - last) * m_denom);
}

// jb_mp_s: 0x10126760
void pulse_sum_normal::apply(float pulse)
{
    m_b1->m_t_vel += m_ud * (m_b1->m_inv_mass * pulse);
    m_b1->m_a_vel += m_b1_ap * pulse;
    if (m_b2)
    {
        m_b2->m_t_vel -= m_ud * (m_b2->m_inv_mass * pulse);
        m_b2->m_a_vel -= m_b2_ap * pulse;
    }
}

// ---- point ----

// The change of the velocity of a point r by a unit pulse on each axis.
static void add_point_matrix(const pulse_sum_node &node, const phys_vec3 &r, phys_vec3 ap[3], phys_vec3 a[3])
{
    const phys_vec3 arms[3] = {{0.0f, r.z, -r.y}, {-r.z, 0.0f, r.x}, {r.y, -r.x, 0.0f}};
    for (int i = 0; i < 3; ++i)
    {
        ap[i] = phys_multiply(node.m_inv_inertia, arms[i]);
        a[i] += phys_cross(ap[i], r);
        a[i][i] += node.m_inv_mass;
    }
}

// jb_mp_s: 0x101B2110 and 0x10126B50
void pulse_sum_point::set(rigid_body *b1, rigid_body *b2, const phys_vec3 &b1_r, const phys_vec3 &b2_r, pulse_sum_cache *cache, float deltaT,
                          bool spring, float springK, float dampK)
{
    m_b1 = b1->m_node;
    m_b2 = b2->m_node;
    m_b1_r = b1_r;
    m_b2_r = b2_r;
    m_cache = cache;

    phys_vec3 a[3];
    add_point_matrix(*m_b1, m_b1_r, m_b1_ap, a);
    phys_vec3 p2;
    if (m_b2)
    {
        add_point_matrix(*m_b2, m_b2_r, m_b2_ap, a);
        p2 = b2->m_mat.w + b2_r;
    }
    else
    {
        m_b2_vel = b2->get_point_vel(b2_r);
        p2 = m_b2_r = b2->m_mat.w + b2_r;
    }

    const phys_vec3 pos = b1->m_mat.w + b1_r - p2;
    if (spring)
    {
        float erp;
        pulse_sum_calc_spring_params(springK, dampK, deltaT, &m_cfm, &erp);
        for (int i = 0; i < 3; ++i)
            a[i][i] += m_cfm;
        m_right_side = pos * -(erp / deltaT);
        m_big_dirt = {};
    }
    else
    {
        m_right_side = {};
        m_big_dirt = pos * (-0.5f / correction_delta_t(deltaT));
        m_cfm = 0.0f;
    }

    m_denom = {a[0].x, a[1].y, a[2].z};
    m_inv_a[0] = phys_cross(a[1], a[2]);
    m_inv_a[1] = phys_cross(a[2], a[0]);
    m_inv_a[2] = phys_cross(a[0], a[1]);
    const float invDet = 1.0f / phys_dot(m_inv_a[2], a[2]);
    for (phys_vec3 &row : m_inv_a)
        row *= invDet;
}

// jb_mp_s: 0x10128160
void pulse_sum_point::prolog(int lastId, float deltaT)
{
    m_right_side -= m_b1->m_rb->get_point_vel(m_b1_r) - (m_b2 ? m_b2->m_rb->get_point_vel(m_b2_r) : m_b2_vel);
    for (int i = 0; i < 3; ++i)
        m_pulse_sum[i] = warm_start(m_cache[i], lastId, deltaT);
    apply(m_pulse_sum);
}

// jb_mp_s: 0x10128200
void pulse_sum_point::relax(float *largest)
{
    phys_vec3 v = m_b1->m_t_vel + phys_cross(m_b1->m_a_vel, m_b1_r);
    if (m_b2)
        v -= m_b2->m_t_vel + phys_cross(m_b2->m_a_vel, m_b2_r);
    const phys_vec3 e = v + m_pulse_sum * m_cfm - m_right_side;
    const phys_vec3 last = m_pulse_sum;
    m_pulse_sum -= m_inv_a[0] * e.x + m_inv_a[1] * e.y + m_inv_a[2] * e.z;
    const phys_vec3 change = m_pulse_sum - last;
    apply(change);
    for (int i = 0; i < 3; ++i)
        raise(largest, m_denom[i] * change[i]);
}

// jb_mp_s: 0x10127D00
void pulse_sum_point::apply(const phys_vec3 &pulse)
{
    m_b1->m_t_vel += pulse * m_b1->m_inv_mass;
    m_b1->m_a_vel += m_b1_ap[0] * pulse.x + m_b1_ap[1] * pulse.y + m_b1_ap[2] * pulse.z;
    if (m_b2)
    {
        m_b2->m_t_vel -= pulse * m_b2->m_inv_mass;
        m_b2->m_a_vel -= m_b2_ap[0] * pulse.x + m_b2_ap[1] * pulse.y + m_b2_ap[2] * pulse.z;
    }
}

// ---- angular ----

// jb_mp_s: 0x101B1CB0
void pulse_sum_angular::set(rigid_body *b1, const phys_vec3 &b1_a, rigid_body *b2, const phys_vec3 &b2_a, const phys_vec3 &ud,
                            pulse_sum_cache *cache)
{
    m_b1 = b1->m_node;
    m_b2 = b2->m_node;
    if (m_b1)
    {
        m_a1 = b1_a;
        m_a2 = b2_a;
        m_ud = ud;
        if (!m_b2)
            m_b2_ap = b2->m_a_vel;
    }
    else
    {
        m_b1 = m_b2;
        m_b2 = nullptr;
        m_a1 = b2_a;
        m_a2 = b1_a;
        m_ud = -ud;
        m_b2_ap = b1->m_a_vel;
    }
    m_cache = cache;
    m_b1_ap = phys_multiply(m_b1->m_inv_inertia, m_ud);
    m_denom = phys_dot(m_b1_ap, m_ud);
    if (m_b2)
    {
        m_b2_ap = phys_multiply(m_b2->m_inv_inertia, m_ud);
        m_denom += phys_dot(m_b2_ap, m_ud);
    }
}

// jb_mp_s: 0x101B0E70
float pulse_sum_angular::get_pos() const { return -phys_dot(m_ud, phys_cross(m_a1, m_a2)); }

// jb_mp_s: 0x1011F320
void pulse_sum_angular::setup_vel_uni_standard(float deltaT, float maxVel)
{
    setup_uni_standard(get_pos(), deltaT, maxVel, m_right_side, m_big_dirt);
    m_cfm = 0.0f;
}

// Inlined in 0x1011F650.
void pulse_sum_angular::setup_vel_bi_standard(float deltaT)
{
    m_big_dirt = get_pos() * (-0.5f / correction_delta_t(deltaT));
    m_right_side = 0.0f;
    m_cfm = 0.0f;
}

void pulse_sum_angular::prolog(int lastId, float deltaT)
{
    m_right_side -= phys_dot(m_ud, m_b1->m_rb->m_a_vel - (m_b2 ? m_b2->m_rb->m_a_vel : m_b2_ap));
    float pulse = warm_start(*m_cache, lastId, deltaT);
    if (m_pulse_sum_min > pulse)
        pulse = m_pulse_sum_min;
    else if (pulse > m_pulse_sum_max)
        pulse = m_pulse_sum_max;
    m_pulse_sum = pulse;
    apply(m_pulse_sum);
}

// jb_mp_s: 0x10128D80
void pulse_sum_angular::relax(float *largest)
{
    phys_vec3 v = m_b1->m_a_vel;
    if (m_b2)
        v -= m_b2->m_a_vel;
    const float last = m_pulse_sum;
    float pulse = last - (phys_dot(m_ud, v) + m_cfm * last - m_right_side) / m_denom;
    if (m_pulse_sum_min > pulse)
        pulse = m_pulse_sum_min;
    else if (pulse > m_pulse_sum_max)
        pulse = m_pulse_sum_max;
    m_pulse_sum = pulse;
    apply(pulse - last);
    raise(largest, (pulse - last) * m_denom);
}

// jb_mp_s: 0x10128C50
void pulse_sum_angular::apply(float pulse)
{
    m_b1->m_a_vel += m_b1_ap * pulse;
    if (m_b2)
        m_b2->m_a_vel -= m_b2_ap * pulse;
}

// ---- contact ----

// jb_mp_s: 0x1012AF80, and 0x1012AD50 with the velocities before the last integration.
phys_vec3 pulse_sum_contact::get_relative_velocity(const psc_contact_point &p, bool last) const
{
    const auto pointVel = [last](const rigid_body &rb, const phys_vec3 &r) {
        return last ? rb.m_last_t_vel + phys_cross(rb.m_last_a_vel, r) : rb.get_point_vel(r);
    };
    return pointVel(*m_b1->m_rb, p.m_b1_r) - (m_b2 ? pointVel(*m_b2->m_rb, p.m_b2_r) : p.m_b2_ap);
}

// jb_mp_s: 0x1012B270
float pulse_sum_contact::get_pos(const psc_contact_point &p) const
{
    const phys_vec3 p2 = m_b2 ? m_b2->m_rb->m_mat.w + p.m_b2_r : p.m_b2_r;
    return phys_dot(m_ud, m_b1->m_rb->m_mat.w + p.m_b1_r - p2);
}

// jb_mp_s: 0x101B2620
void pulse_sum_contact::set(rigid_body *b1, rigid_body *b2, const contact_point_info &cpi, float deltaT)
{
    m_b1 = b1->m_node;
    m_b2 = b2->m_node;
    m_ud = cpi.m_normal;
    m_fric_coef = cpi.m_fric_coef;
    for (int i = 0; i < cpi.m_point_count; ++i)
    {
        psc_contact_point &p = m_points[i];
        p.m_b1_r = phys_multiply(b1->m_mat, cpi.m_list_b1_r_loc[i]);
        p.m_b2_r = phys_multiply(b2->m_mat, cpi.m_list_b2_r_loc[i]);
        if (!m_b2)
        {
            p.m_b2_ap = b2->get_point_vel(p.m_b2_r);
            p.m_b2_r = b2->m_mat.w + p.m_b2_r;
        }
        const phys_vec3 relVel = get_relative_velocity(p, false);
        // The restitution below needs the velocity of the unsolved body, which setup_dirs leaves alone.
        setup_dirs(p, relVel);
#ifdef PHYS_CHECK_MATCHING_WARM_START // only to measure what the difference does, never for the game
        p.m_cache = &cpi.m_list_pulse_sum_cache[4 * i];
#else
        p.m_cache = &cpi.m_list_pulse_sum_cache[2 * i]; // the DLL: 0x101B276C adds 16 bytes, but 0x1012FA28 32
#endif
        setup_vel(p, relVel, cpi.m_bounce_coef, cpi.m_max_restitution_vel, deltaT, 170.0f);
    }
}

// The direction of the sliding, or else the one the normal pulse will make it slide in.
// jb_mp_s: 0x101291B0
void pulse_sum_contact::calc_fric_dir(psc_contact_point &p, const phys_vec3 &relVel) const
{
    phys_vec3 dir = relVel - m_ud * phys_dot(relVel, m_ud);
    float length = phys_abs(dir);
    if (length < 0.0001f)
    {
        dir = m_ud * m_b1->m_inv_mass + phys_cross(p.m_b1_ap, p.m_b1_r);
        if (m_b2)
            dir += m_ud * m_b2->m_inv_mass + phys_cross(p.m_b2_ap, p.m_b2_r);
        dir -= m_ud * phys_dot(m_ud, dir);
        length = phys_abs(dir);
        if (length < 0.0001f)
        {
            dir = construct_orth_ud(m_ud);
            length = 1.0f;
        }
    }
    p.m_fric_dir = dir * (1.0f / length);
}

// jb_mp_s: 0x10129890
void pulse_sum_contact::setup_dirs(psc_contact_point &p, const phys_vec3 &relVel) const
{
    const phys_vec3 a1 = phys_cross(p.m_b1_r, m_ud);
    p.m_b1_ap = phys_multiply(m_b1->m_inv_inertia, a1);
    p.m_denom = phys_dot(p.m_b1_ap, a1) + m_b1->m_inv_mass;
    phys_vec3 a2;
    if (m_b2)
    {
        a2 = phys_cross(p.m_b2_r, m_ud);
        p.m_b2_ap = phys_multiply(m_b2->m_inv_inertia, a2);
        p.m_denom += phys_dot(p.m_b2_ap, a2) + m_b2->m_inv_mass;
    }

    calc_fric_dir(p, relVel);

    const phys_vec3 f1 = phys_cross(p.m_b1_r, p.m_fric_dir);
    p.m_b1_ap_fric = phys_multiply(m_b1->m_inv_inertia, f1);
    p.m_denom_fric = phys_dot(p.m_b1_ap_fric, f1) + m_b1->m_inv_mass;
    p.m_denom_normal_fric = phys_dot(p.m_b1_ap_fric, a1);
    if (m_b2)
    {
        const phys_vec3 f2 = phys_cross(p.m_b2_r, p.m_fric_dir);
        p.m_b2_ap_fric = phys_multiply(m_b2->m_inv_inertia, f2);
        p.m_denom_fric += phys_dot(p.m_b2_ap_fric, f2) + m_b2->m_inv_mass;
        p.m_denom_normal_fric += phys_dot(p.m_b2_ap_fric, a2);
    }
}

// jb_mp_s: 0x1012B3C0
void pulse_sum_contact::setup_vel(psc_contact_point &p, const phys_vec3 &relVel, float bounce, float maxBounceVel, float deltaT,
                                  float maxCorrectionVel) const
{
    const float pos = get_pos(p);
    setup_uni_standard(pos, deltaT, maxCorrectionVel, p.m_right_side, p.m_big_dirt);
    p.m_right_side_fric = 0.0f;

    if (!(bounce > 0.0000099999997f && maxBounceVel > 0.0000099999997f && pos >= 0.0f))
        return;
    const float lastSpeed = phys_dot(m_ud, get_relative_velocity(p, true)); // jb_mp_s: 0x1012B1B0
    const float speedNow = phys_dot(m_ud, relVel);
    const float speed = speedNow > lastSpeed ? speedNow : lastSpeed;
    if (speed <= 0.0f)
        return;
    // Slower than gravity makes it in 0.3 seconds: no bounce.
    if (speed * speed <= phys_abs_squared(m_b1->m_rb->m_gravity_acc_vec * 0.3f))
        return;
    float bounceVel = speed * bounce;
    if (bounceVel > maxBounceVel)
        bounceVel = maxBounceVel;
    if (p.m_big_dirt > -0.0000099999997f)
        p.m_right_side -= bounceVel;
    else if (p.m_big_dirt > -bounceVel)
    {
        p.m_big_dirt = 0.0f;
        p.m_right_side = -bounceVel;
    }
}

// jb_mp_s: 0x1012B5D0. The clamping and the pulse are SSE code at 0x1012AB10.
void pulse_sum_contact::prolog(int lastId, float deltaT)
{
    for (int i = 0; i < m_point_count; ++i)
    {
        psc_contact_point &p = m_points[i];
        const phys_vec3 relVel = get_relative_velocity(p, false); // jb_mp_s: 0x1012A260
        p.m_right_side -= phys_dot(m_ud, relVel);
        p.m_right_side_fric -= phys_dot(p.m_fric_dir, relVel);

        float pulse = warm_start(p.m_cache[0], lastId, deltaT);
        float fric = warm_start(p.m_cache[1], lastId, deltaT);
        if (pulse > 0.0f)
            pulse = 0.0f;
        const float limit = -(m_fric_coef * pulse);
        if (fric < -limit)
            fric = -limit;
        if (fric > limit)
            fric = limit;
        p.m_pulse_sum = pulse;
        p.m_pulse_sum_fric = fric;
        apply(p, pulse, fric);
    }
}

// jb_mp_s: 0x1012AC00
void pulse_sum_contact::relax(float *largest)
{
    for (int i = 0; i < m_point_count; ++i)
    {
        psc_contact_point &p = m_points[i];
        phys_vec3 v = m_b1->m_t_vel + phys_cross(m_b1->m_a_vel, p.m_b1_r); // jb_mp_s: 0x1012A4F0
        if (m_b2)
            v -= m_b2->m_t_vel + phys_cross(m_b2->m_a_vel, p.m_b2_r);
        const float last = p.m_pulse_sum;
        const float lastFric = p.m_pulse_sum_fric;

        p.m_pulse_sum -= (phys_dot(m_ud, v) - p.m_right_side) / p.m_denom;
        if (p.m_pulse_sum > 0.0f)
            p.m_pulse_sum = 0.0f;
        const float change = p.m_pulse_sum - last;

        const float fricError = phys_dot(p.m_fric_dir, v) - p.m_right_side_fric;
        p.m_pulse_sum_fric -= (change * p.m_denom_normal_fric + fricError) / p.m_denom_fric;
        const float limit = -(m_fric_coef * p.m_pulse_sum);
        if (p.m_pulse_sum_fric > limit)
            p.m_pulse_sum_fric = limit;
        else if (-limit > p.m_pulse_sum_fric)
            p.m_pulse_sum_fric = -limit;
        const float changeFric = p.m_pulse_sum_fric - lastFric;

        apply(p, change, changeFric);
        raise(largest, p.m_denom * change);
        raise(largest, p.m_denom_fric * changeFric);
    }
}

// jb_mp_s: 0x1012A740
void pulse_sum_contact::apply(const psc_contact_point &p, float pulse, float pulseFric) const
{
    const phys_vec3 t = m_ud * pulse + p.m_fric_dir * pulseFric;
    m_b1->m_t_vel += t * m_b1->m_inv_mass;
    m_b1->m_a_vel += p.m_b1_ap * pulse + p.m_b1_ap_fric * pulseFric;
    if (m_b2)
    {
        m_b2->m_t_vel -= t * m_b2->m_inv_mass;
        m_b2->m_a_vel -= p.m_b2_ap * pulse + p.m_b2_ap_fric * pulseFric;
    }
}

// jb_mp_s: 0x1012B6A0
void pulse_sum_contact::epilog(int id, float deltaT)
{
    const float invDeltaT = 1.0f / deltaT;
    for (int i = 0; i < m_point_count; ++i)
    {
        psc_contact_point &p = m_points[i];
        p.m_cache[0] = {id, p.m_pulse_sum * invDeltaT};
        p.m_cache[1] = {id, p.m_pulse_sum_fric * invDeltaT};
        p.m_right_side += p.m_big_dirt;
    }
}

// ---- the solver of one step ----

pulse_sum_node *pulse_sum_constraint_solver::create_pulse_sum_node(rigid_body *rb)
{
    pulse_sum_node *node = m_heap->allocate<pulse_sum_node>();
    if (!node)
        return nullptr;
    // jb_mp_s: 0x1012BBD0 and 0x10124260
    const phys_mat44 &m = rb->m_mat;
    const phys_vec3 &i = rb->m_inv_inertia;
    phys_vec3 *rows = &node->m_inv_inertia.x;
    for (int k = 0; k < 3; ++k)
        rows[k] = m.x * i.x * m.x[k] + m.y * i.y * m.y[k] + m.z * i.z * m.z[k];
    node->m_rb = rb;
    node->m_inv_mass = rb->m_inv_mass;
    rb->m_node = node;
    m_nodes.add(node);
    return node;
}

pulse_sum_normal *pulse_sum_constraint_solver::create_pulse_sum_normal()
{
    pulse_sum_normal *psn = m_heap->allocate<pulse_sum_normal>();
    if (psn)
        m_normals.add(psn);
    return psn;
}

// jb_mp_s: 0x1011F4D0
pulse_sum_point *pulse_sum_constraint_solver::create_point(rigid_body *b1, const phys_vec3 &b1_r, rigid_body *b2, const phys_vec3 &b2_r,
                                                           pulse_sum_cache *cache, float deltaT, bool spring, float springK, float dampK)
{
    pulse_sum_point *psp = m_heap->allocate<pulse_sum_point>();
    if (!psp)
        return nullptr;
    // The DLL needs b1 to be solved here, and so do all who make points.
    if (b1->m_node)
        psp->set(b1, b2, b1_r, b2_r, cache, deltaT, spring, springK, dampK);
    else // SUQOS: DEVIATION - the DLL would read a null node
        psp->set(b2, b1, b2_r, b1_r, cache, deltaT, spring, springK, dampK);
    m_points.add(psp);
    return psp;
}

// jb_mp_s: 0x1011F5C0
pulse_sum_angular *pulse_sum_constraint_solver::create_pulse_sum_angular(rigid_body *b1, const phys_vec3 &b1_a, rigid_body *b2,
                                                                         const phys_vec3 &b2_a, const phys_vec3 &ud, pulse_sum_cache *cache)
{
    pulse_sum_angular *psa = m_heap->allocate<pulse_sum_angular>();
    if (!psa)
        return nullptr;
    psa->set(b1, b1_a, b2, b2_a, ud, cache);
    m_angulars.add(psa);
    return psa;
}

// jb_mp_s: 0x1011F650
void pulse_sum_constraint_solver::create_hinge(rigid_body *b1, const phys_vec3 &b1Axis, rigid_body *b2, const phys_vec3 &b2Axis,
                                               const phys_vec3 &a1, const phys_vec3 &a2, pulse_sum_cache *cache, float deltaT)
{
    const phys_vec3 *dirs[2] = {&a1, &a2};
    for (int i = 0; i < 2; ++i)
    {
        if (pulse_sum_angular *psa = create_pulse_sum_angular(b1, b1Axis, b2, b2Axis, *dirs[i], &cache[i]))
        {
            psa->set_max(-PULSE_INFINITY, PULSE_INFINITY);
            psa->setup_vel_bi_standard(deltaT);
        }
    }
}

// jb_mp_s: 0x1012C610
void pulse_sum_constraint_solver::create_contact(rigid_body *b1, rigid_body *b2, const contact_point_info &cpi, float deltaT)
{
    pulse_sum_contact *psc = m_heap->allocate<pulse_sum_contact>();
    if (!psc)
        return;
    psc->m_points = m_heap->allocate<psc_contact_point>(cpi.m_point_count);
    if (!psc->m_points)
        return;
    psc->m_point_count = cpi.m_point_count;
    m_contacts.add(psc);
    psc->set(b1, b2, cpi, deltaT);
}

// jb_mp_s: 0x101B2500
void pulse_sum_constraint_solver::iterate(int maxIterations, float tolerance)
{
    float largest = tolerance * 2.0f;
    for (int i = 0; i <= maxIterations && largest > tolerance; ++i)
    {
        largest = 0.0f;
        for (pulse_sum_normal *psn = m_normals.m_first; psn; psn = psn->m_next)
            psn->relax(&largest);
        for (pulse_sum_point *psp = m_points.m_first; psp; psp = psp->m_next)
            psp->relax(&largest);
        for (pulse_sum_angular *psa = m_angulars.m_first; psa; psa = psa->m_next)
            psa->relax(&largest);
        for (pulse_sum_contact *psc = m_contacts.m_first; psc; psc = psc->m_next)
            psc->relax(&largest);
    }
}

// jb_mp_s: 0x1012B740
void pulse_sum_constraint_solver::solve()
{
    for (pulse_sum_node *node = m_nodes.m_first; node; node = node->m_next)
        node->m_rb->integrate_vel(m_delta_t);

    for (pulse_sum_normal *psn = m_normals.m_first; psn; psn = psn->m_next)
        psn->prolog(m_last_id, m_delta_t);
    for (pulse_sum_point *psp = m_points.m_first; psp; psp = psp->m_next)
        psp->prolog(m_last_id, m_delta_t);
    for (pulse_sum_angular *psa = m_angulars.m_first; psa; psa = psa->m_next)
        psa->prolog(m_last_id, m_delta_t);
    for (pulse_sum_contact *psc = m_contacts.m_first; psc; psc = psc->m_next)
        psc->prolog(m_last_id, m_delta_t);

    iterate(m_max_vel_iters, m_vel_tolerance);

    // Keep the pulses, without those that will correct positions.
    for (pulse_sum_normal *psn = m_normals.m_first; psn; psn = psn->m_next)
    {
        *psn->m_cache = {m_id, psn->m_pulse_sum / m_delta_t};
        psn->m_right_side += psn->m_big_dirt;
    }
    for (pulse_sum_point *psp = m_points.m_first; psp; psp = psp->m_next)
    {
        const float invDeltaT = 1.0f / m_delta_t;
        for (int i = 0; i < 3; ++i)
            psp->m_cache[i] = {m_id, psp->m_pulse_sum[i] * invDeltaT};
        psp->m_right_side += psp->m_big_dirt;
    }
    for (pulse_sum_angular *psa = m_angulars.m_first; psa; psa = psa->m_next)
    {
        *psa->m_cache = {m_id, psa->m_pulse_sum / m_delta_t};
        psa->m_right_side += psa->m_big_dirt;
    }
    for (pulse_sum_contact *psc = m_contacts.m_first; psc; psc = psc->m_next)
        psc->epilog(m_id, m_delta_t);

    iterate(m_max_vel_pos_iters, m_vel_pos_tolerance);

    bool allStable = true;
    for (pulse_sum_node *node = m_nodes.m_first; node; node = node->m_next)
    {
        rigid_body *rb = node->m_rb;
        rb->m_t_vel += node->m_t_vel; // jb_mp_s: 0x10125D80
        rb->m_a_vel += node->m_a_vel;
        rb->integrate_pos(m_delta_t);
        rb->check_stable(m_delta_t);
        allStable = allStable && (rb->m_flags & rigid_body::FLAG_STABLE) && !(rb->m_flags & rigid_body::FLAG_DISABLE_STABLE);
    }
    for (pulse_sum_node *node = m_nodes.m_first; node; node = node->m_next)
    {
        if (allStable)
            node->m_rb->m_flags |= rigid_body::FLAG_GROUP_STABLE;
        else
            node->m_rb->m_flags &= ~rigid_body::FLAG_GROUP_STABLE;
    }
}

// ---- a partition ----

// Solving works on copies of the user bodies, so that every partition sees them at the start of the frame.
struct temp_user_bodies
{
    struct entry
    {
        rigid_body *original = nullptr;
        user_rigid_body copy;
        entry *next = nullptr;
    };
    phys_memory_heap *heap = nullptr;
    entry *first = nullptr;

    // jb_mp_s: 0x101B1B90
    rigid_body *replace(rigid_body *rb)
    {
        if (!rb->is_user_rigid_body())
            return rb;
        for (entry *e = first; e; e = e->next)
        {
            if (e->original == rb)
                return &e->copy;
        }
        entry *e = heap->allocate<entry>();
        if (!e)
            return rb;
        e->original = rb;
        e->copy = *(const user_rigid_body *)rb;
        e->copy.m_flags &= ~rigid_body::FLAG_COLLISION_PROLOG;
        e->next = first;
        first = e;
        return &e->copy;
    }
    rigid_body *restore(rigid_body *rb) const
    {
        for (const entry *e = first; e; e = e->next)
        {
            if (&e->copy == rb)
                return e->original;
        }
        return rb;
    }
};

template <typename C, typename F>
static void for_each_constraint(C *first, F func)
{
    for (C *c = first; c; c = c->m_next)
        func(*c);
}

// jb_mp_s: 0x1012BC10. Wheels, uprights and the two custom constraints never exist in multiplayer.
void list_constraint_solver::solve_partition(phys_memory_heap *heap, rigid_body *partition) const
{
    const rb_inplace_partition_node &lists = partition->m_partition_node;
    uint8_t *start = heap->mark();
    temp_user_bodies users;
    users.heap = heap;

    for (rigid_body *rb = partition; rb; rb = rb->m_partition_node.m_next_node)
        rb->swap_last_position();

    const auto forAll = [&lists](auto func) {
        for_each_constraint(lists.m_rbc_point_first, func);
        for_each_constraint(lists.m_rbc_hinge_first, func);
        for_each_constraint(lists.m_rbc_dist_first, func);
        for_each_constraint(lists.m_rbc_ragdoll_first, func);
        for_each_constraint(lists.m_rbc_angular_actuator_first, func);
        for_each_constraint(lists.m_rbc_contact_first, func);
    };
    forAll([&users](auto &c) {
        c.b1 = users.replace(c.b1);
        c.b2 = users.replace(c.b2);
    });
    for_each_constraint(lists.m_rbc_hinge_first, [](auto &c) { c.prolog_vel_constraint(); });
    for_each_constraint(lists.m_rbc_ragdoll_first, [](auto &c) { c.prolog_vel_constraint(); });
    for (rigid_body *rb = partition; rb; rb = rb->m_partition_node.m_next_node)
        rb->m_flags &= ~rigid_body::FLAG_COLLISION_PROLOG;

    uint8_t *stepStart = heap->mark();
    const int stepCount = partition->m_partition_num_steps;
    const float deltaT = partition->m_partition_delta_t / (float)stepCount;
    for (int step = 0; step < stepCount; ++step)
    {
        heap->release(stepStart);
        pulse_sum_constraint_solver psys;
        psys.m_heap = heap;
        psys.m_delta_t = deltaT;
        psys.m_max_vel_iters = m_max_vel_iters / stepCount > 1 ? m_max_vel_iters / stepCount : 1;
        psys.m_max_vel_pos_iters = m_max_vel_pos_iters / stepCount > 1 ? m_max_vel_pos_iters / stepCount : 1;
        psys.m_last_id = m_first_id + step;
        psys.m_id = step + 1 == stepCount ? m_end_id : m_first_id + step + 1;

        bool complete = true;
        for (rigid_body *rb = partition; rb; rb = rb->m_partition_node.m_next_node)
            complete = psys.create_pulse_sum_node(rb) && complete;
        if (complete) // SUQOS: DEVIATION - the DLL would write to null when the scratch heap is full
        {
            forAll([&psys, deltaT](auto &c) { c.setup_constraint(psys, deltaT); });
            psys.solve();
        }

        for (temp_user_bodies::entry *e = users.first; e; e = e->next)
            e->copy.user_integrate_pos(deltaT);
        for_each_constraint(lists.m_rbc_dist_first, [deltaT](auto &c) { c.inner_update(deltaT); });
        for_each_constraint(lists.m_rbc_angular_actuator_first, [deltaT](auto &c) { c.inner_update(deltaT); });
    }

    forAll([&users](auto &c) {
        c.b1 = users.restore(c.b1);
        c.b2 = users.restore(c.b2);
    });
    for_each_constraint(lists.m_rbc_point_first, [](auto &c) { c.epilog_vel_constraint(); });
    for_each_constraint(lists.m_rbc_contact_first, [](auto &c) { c.epilog(); });
    for (rigid_body *rb = partition; rb; rb = rb->m_partition_node.m_next_node)
    {
        rb->apply_moved_vec();
        rb->m_node = nullptr;
    }
    heap->release(start);
}

} // namespace qos
