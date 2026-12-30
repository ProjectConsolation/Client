#include "phys_math.h"

namespace qos
{

// About the unit vector u. Rounded where the DLL does it.
static phys_mat44 rotation(const phys_vec3 &u, float s, float c)
{
    const float t = 1.0f - c;
    const auto part = [t](float a, float b) { return (float)((double)a * b * t); };
    const phys_vec3 us = u * s;
    phys_mat44 r;
    r.x = {part(u.x, u.x) + c, part(u.x, u.y) + us.z, part(u.x, u.z) - us.y};
    r.y = {part(u.x, u.y) - us.z, part(u.y, u.y) + c, part(u.y, u.z) + us.x};
    r.z = {part(u.x, u.z) + us.y, part(u.y, u.z) - us.x, part(u.z, u.z) + c};
    return r;
}

// Inlined in the DLL, for example in 0x10120B20.
phys_mat44 make_rotate(const phys_vec3 &axis, float theta, float maxTheta)
{
    const float length = phys_abs(axis);
    if (length < 0.00001f)
        return PHYS_IDENTITY;

    const phys_vec3 u = axis * (1.0f / length);
    float angle = length * theta;
    if (angle > maxTheta)
        angle = maxTheta;
    return rotation(u, (float)std::sin((double)angle), (float)std::cos((double)angle));
}

// Inlined in the DLL, in 0x1041AC80 and 0x1041D610.
phys_mat44 make_rotate(const phys_vec3 &from, const phys_vec3 &to)
{
    phys_vec3 u = phys_cross(from, to);
    const float lengthSq = phys_abs_squared(u);
    if (lengthSq < 0.00001f)
        return PHYS_IDENTITY;

    float s = std::sqrt(lengthSq);
    u *= 1.0f / s;
    float c = phys_dot(from, to);
    const float length = std::sqrt(s * s + c * c);
    s /= length;
    c /= length;
    return rotation(u, s, c);
}

// Inlined in 0x10125660.
void phys_orthonormalize(phys_mat44 &m)
{
    m.x = phys_unitize(m.x);
    m.y -= m.x * phys_dot(m.y, m.x);
    m.y = phys_unitize(m.y);
    m.z = phys_cross(m.x, m.y);
}

// Inlined in 0x101B85C0.
phys_vec3 construct_orth_ud(const phys_vec3 &v)
{
    phys_vec3 r(0.0f, v.z, -v.y);
    float length = phys_abs(r);
    if (length < 0.0001f)
    {
        r = {-v.z, 0.0f, v.x};
        length = phys_abs(r);
        if (length < 0.0001f)
        {
            r = {v.y, -v.x, 0.0f};
            length = phys_abs(r);
        }
    }
    return r * (1.0f / length);
}

phys_mat44 phys_quat_to_mat(const float q[4])
{
    const float lengthSq = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    const float scale = 2.0f / lengthSq;
    const float xs = q[0] * scale, ys = q[1] * scale, zs = q[2] * scale;
    const float xx = q[0] * xs, xy = q[1] * xs, xz = q[2] * xs, xw = q[3] * xs;
    const float yy = q[1] * ys, yz = q[2] * ys, yw = q[3] * ys;
    const float zz = q[2] * zs, zw = q[3] * zs;

    phys_mat44 r;
    r.x = {1.0f - (zz + yy), zw + xy, xz - yw};
    r.y = {xy - zw, 1.0f - (zz + xx), yz + xw};
    r.z = {yw + xz, yz - xw, 1.0f - (yy + xx)};
    return r;
}

// jb_mp_s: 0x1026A2A0 does the same with other signs; q and -q are the same turn.
void phys_mat_to_quat(const phys_mat44 &m, float q[4])
{
    const float trace = m.x.x + m.y.y + m.z.z;
    if (trace > 0.0f)
    {
        float s = std::sqrt(trace + 1.0f);
        q[3] = s * 0.5f;
        s = 0.5f / s;
        q[0] = (m.y.z - m.z.y) * s;
        q[1] = (m.z.x - m.x.z) * s;
        q[2] = (m.x.y - m.y.x) * s;
        return;
    }
    const phys_vec3 *rows = &m.x;
    int i = 0;
    if (rows[1][1] > rows[0][0])
        i = 1;
    if (rows[2][2] > rows[i][i])
        i = 2;
    const int j = (i + 1) % 3;
    const int k = (i + 2) % 3;
    float s = std::sqrt(rows[i][i] - rows[j][j] - rows[k][k] + 1.0f);
    q[i] = s * 0.5f;
    if (s != 0.0f)
        s = 0.5f / s;
    q[3] = (rows[j][k] - rows[k][j]) * s;
    q[j] = (rows[j][i] + rows[i][j]) * s;
    q[k] = (rows[k][i] + rows[i][k]) * s;
}

// jb_mp_s: 0x10448980
void phys_calc_velocities(const phys_mat44 &from, const phys_mat44 &to, float deltaT, phys_vec3 &tVel, phys_vec3 &aVel)
{
    // The turn that takes from to to: to = from followed by turn.
    phys_mat44 inverse = phys_transpose(from);
    inverse.w = {};
    const phys_mat44 turn = phys_multiply_rotation(to, inverse);

    float q[4];
    phys_mat_to_quat(turn, q);
    if (turn.x.x + turn.y.y + turn.z.z <= 0.0f) // a turn of more than 120 degrees: the DLL has the other of the two
    {
        for (float &v : q)
            v = -v;
    }
    float halfAngle;
    if (q[3] >= 1.0f)
        halfAngle = 0.0f;
    else if (q[3] <= -1.0f)
        halfAngle = 3.1415927f;
    else
        halfAngle = std::acos(q[3]);

    const phys_vec3 axis(q[0], q[1], q[2]);
    const float length = phys_abs(axis);
    const float invDeltaT = 1.0f / deltaT;
    aVel = length <= 0.0001f ? phys_vec3() : axis * (halfAngle * 2.0f * (invDeltaT / length));
    tVel = (to.w - from.w) * invDeltaT;
}

} // namespace qos
