#include "phys_system.h"

namespace qos
{

static void cap_length(phys_vec3 &v, float limit)
{
    const float lengthSq = phys_abs_squared(v);
    if (lengthSq > limit * limit)
        v *= limit / std::sqrt(lengthSq);
}

// jb_mp_s: 0x101B6900
void rigid_body::set(const phys_vec3 &inertia, float mass, const phys_mat44 &mat, const phys_vec3 &tVel, const phys_vec3 &aVel,
                     int stableMinContactCount)
{
    m_inv_mass = 1.0f / mass;
    m_inv_inertia = {1.0f / inertia.x, 1.0f / inertia.y, 1.0f / inertia.z};
    m_mat = mat;
    m_last_position = mat.w;
    m_moved_vec = {};
    m_smallest_lambda = 0.0f;
    m_t_vel = tVel;
    m_a_vel = aVel;
    cap_length(m_t_vel, MAX_T_VEL);
    cap_length(m_a_vel, MAX_A_VEL);
    m_stable_min_contact_count = stableMinContactCount;
    m_force_sum = {};
    m_torque_sum = {};
    m_last_t_vel = m_t_vel;
    m_last_a_vel = m_a_vel;
    m_gravity_acc_vec = {0.0f, -9.8000002f, 0.0f};
    m_max_delta_t = RIGID_BODY_MAX_DELTA_T;
    m_flags = 0;
    m_tick = 0;
    m_max_avel = 1000.0f;
    m_stable_energy_time = 0.0f;
    m_largest_vel_sq = 1000.0f;
    m_t_drag_coef = 0.0f;
    m_a_drag_coef = 0.0f;
    if (!g_physics_system->m_in_collision)
    {
        m_next_mat = m_mat;
        return;
    }
    // Something was touched and got its body in the middle of a step: it must catch up.
    collision_prolog(g_physics_system->get_step_delta_t());
    m_flags |= FLAG_COLLISION_PROLOG;
}

// jb_mp_s: 0x101B61E0
void rigid_body::set_environment()
{
    const phys_free_list_node<rigid_body> links = *this;
    *this = rigid_body();
    static_cast<phys_free_list_node<rigid_body> &>(*this) = links;
    m_flags = FLAG_ENVIRONMENT;
}

// jb_mp_s: 0x10115C00
void rigid_body::set_t_vel(const phys_vec3 &v)
{
    m_t_vel = v;
    cap_length(m_t_vel, MAX_T_VEL);
}

// jb_mp_s: 0x10115D00
void rigid_body::set_a_vel(const phys_vec3 &v)
{
    m_a_vel = v;
    cap_length(m_a_vel, MAX_A_VEL);
}

// jb_mp_s: 0x10115AF0
void rigid_body::cap_force_sum()
{
    const float velSq = phys_abs_squared(m_force_sum) * (m_inv_mass * m_inv_mass);
    if (velSq > MAX_T_VEL * MAX_T_VEL)
        m_force_sum *= MAX_T_VEL / std::sqrt(velSq);
}

void rigid_body::add_force(const phys_vec3 &impulse)
{
    m_force_sum += impulse;
    cap_force_sum();
}

// jb_mp_s: 0x10115E00
void rigid_body::set_torque_sum(const phys_vec3 &torque)
{
    m_torque_sum = torque;
    const phys_vec3 local = phys_inv_multiply(m_mat, m_torque_sum);
    const phys_vec3 vel(m_inv_inertia.x * local.x, m_inv_inertia.y * local.y, m_inv_inertia.z * local.z);
    const float velSq = phys_abs_squared(vel);
    if (velSq > MAX_A_VEL * MAX_A_VEL)
        m_torque_sum *= MAX_A_VEL / std::sqrt(velSq);
}

// jb_mp_s: 0x101B64B0
void rigid_body::add_force(const phys_vec3 &point, const phys_vec3 &impulse, float torqueScale)
{
    m_force_sum += impulse;
    const phys_vec3 torque = m_torque_sum + phys_cross(point - m_mat.w, impulse) * torqueScale;
    cap_force_sum();
    set_torque_sum(torque);
}

phys_vec3 rigid_body::get_inertia_multiply(const phys_vec3 &v) const
{
    const phys_vec3 local = phys_inv_multiply(m_mat, v);
    return phys_multiply(m_mat, {local.x / m_inv_inertia.x, local.y / m_inv_inertia.y, local.z / m_inv_inertia.z});
}

// jb_mp_s: 0x10120B20
void rigid_body::collision_prolog(float deltaT)
{
    m_next_mat = phys_multiply_rotation(make_rotate(m_a_vel, deltaT, 0.61086524f), m_mat);
    m_next_mat.w = m_mat.w + m_t_vel * deltaT;
    m_moved_vec = m_next_mat.w - m_last_position;
    m_smallest_lambda = 1.0f;
    swap_last_position();
}

// While objects collide, m_mat.w is the last free position.
// jb_mp_s: 0x10120580
void rigid_body::swap_last_position()
{
    const phys_vec3 last = m_last_position;
    m_last_position = m_mat.w;
    m_mat.w = last;
}

// End of 0x1012BC10.
void rigid_body::apply_moved_vec()
{
    m_last_position += m_moved_vec * m_smallest_lambda;
}

// jb_mp_s: 0x10124C80
void rigid_body::integrate_vel(float deltaT)
{
    m_last_t_vel = m_t_vel;
    m_last_a_vel = m_a_vel;
    m_t_vel += (m_force_sum * m_inv_mass + m_gravity_acc_vec) * deltaT;
    m_a_vel += phys_multiply(m_node->m_inv_inertia, m_torque_sum) * deltaT;

    // The torque of the turning body on itself, without letting the energy grow.
    phys_vec3 local = phys_inv_multiply(m_mat, m_a_vel);
    phys_vec3 momentum(local.x / m_inv_inertia.x, local.y / m_inv_inertia.y, local.z / m_inv_inertia.z);
    const float energy = phys_dot(momentum, local);
    const phys_vec3 torque = phys_cross(momentum, local);
    m_a_vel += phys_multiply(m_mat, {m_inv_inertia.x * torque.x * deltaT, m_inv_inertia.y * torque.y * deltaT,
                                     m_inv_inertia.z * torque.z * deltaT});
    cap_length(m_a_vel, m_max_avel);

    local = phys_inv_multiply(m_mat, m_a_vel);
    momentum = {local.x / m_inv_inertia.x, local.y / m_inv_inertia.y, local.z / m_inv_inertia.z};
    const float newEnergy = phys_dot(momentum, local);
    if (newEnergy > energy && newEnergy > 0.0000099999997f)
        m_a_vel *= std::sqrt(energy / newEnergy);

    const float tDrag = m_t_drag_coef * deltaT;
    m_t_vel *= 1.0f - (tDrag >= 0.9f ? 0.9f : tDrag);
    const float aDrag = m_a_drag_coef * deltaT;
    m_a_vel *= 1.0f - (aDrag >= 0.9f ? 0.9f : aDrag);
}

// jb_mp_s: 0x10125660
void rigid_body::integrate_pos(float deltaT)
{
    m_mat.w += m_t_vel * deltaT;
    const phys_vec3 w = m_mat.w;
    m_mat = phys_multiply_rotation(make_rotate(m_a_vel, deltaT), m_mat);
    m_mat.w = w;
    if (++m_tick > 5)
    {
        m_tick = 0;
        phys_orthonormalize(m_mat);
    }
}

// jb_mp_s: 0x10125E60
void rigid_body::check_stable(float deltaT)
{
    if (m_largest_vel_sq > 141.60999f) // 11.9 units a second
    {
        m_flags &= ~FLAG_STABLE;
        m_stable_energy_time = 0.0f;
        return;
    }
    if (m_flags & FLAG_STABLE)
        return;
    m_stable_energy_time += deltaT;
    if (m_stable_energy_time >= 2.0f && m_contact_count >= m_stable_min_contact_count)
        m_flags |= FLAG_STABLE;
}

// jb_mp_s: 0x101B67E0
void user_rigid_body::set(const phys_mat44 &mat, bool inFrameAdvance, float deltaT)
{
    m_mat = mat;
    m_last_position = mat.w;
    m_moved_vec = {};
    m_smallest_lambda = 0.0f;
    m_inv_mass = 0.0f;
    m_inv_inertia = {};
    m_t_vel = {};
    m_a_vel = {};
    m_last_t_vel = {};
    m_last_a_vel = {};
    m_gravity_acc_vec = {};
    m_force_sum = {};
    m_torque_sum = {};
    m_dictator_mat = mat;
    m_dictator = &m_dictator_mat;
    m_node = nullptr;
    m_max_delta_t = RIGID_BODY_MAX_DELTA_T;
    m_flags = FLAG_USER;
    if (!inFrameAdvance)
    {
        m_next_mat = m_mat;
        return;
    }
    user_collision_prolog(deltaT);
    m_flags |= FLAG_COLLISION_PROLOG;
}

// jb_mp_s: 0x101205E0
void user_rigid_body::user_collision_prolog(float deltaT)
{
    const phys_vec3 next = m_flags & FLAG_USER_NO_MOVE ? m_mat.w : m_mat.w + m_t_vel * deltaT;
    m_next_mat = phys_multiply_rotation(make_rotate(m_a_vel, deltaT), m_mat);
    m_next_mat.w = next;
    m_moved_vec = next - m_mat.w;
    m_smallest_lambda = 0.0f;
}

// jb_mp_s: 0x101247E0
void user_rigid_body::user_integrate_pos(float deltaT)
{
    const phys_vec3 w = m_mat.w + m_t_vel * deltaT;
    m_mat = phys_multiply_rotation(make_rotate(m_a_vel, deltaT), m_mat);
    m_mat.w = w;
}

} // namespace qos
