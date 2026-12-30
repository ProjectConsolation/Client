#pragma once

// Vectors and matrices of the physics engine. The rows of a matrix are the axes of a body in the world,
// so a point goes to the world as x * mat.x + y * mat.y + z * mat.z + mat.w.

#include <cmath>
#include <cstdint>

namespace qos
{

struct phys_vec3
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    phys_vec3() = default;
    phys_vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    explicit phys_vec3(const float *v) : x(v[0]), y(v[1]), z(v[2]) {}

    float &operator[](int i) { return (&x)[i]; }
    float operator[](int i) const { return (&x)[i]; }
    phys_vec3 operator-() const { return {-x, -y, -z}; }
    phys_vec3 &operator+=(const phys_vec3 &v)
    {
        x += v.x;
        y += v.y;
        z += v.z;
        return *this;
    }
    phys_vec3 &operator-=(const phys_vec3 &v)
    {
        x -= v.x;
        y -= v.y;
        z -= v.z;
        return *this;
    }
    phys_vec3 &operator*=(float s)
    {
        x *= s;
        y *= s;
        z *= s;
        return *this;
    }
    void copy_to(float *v) const
    {
        v[0] = x;
        v[1] = y;
        v[2] = z;
    }
};

inline phys_vec3 operator+(phys_vec3 a, const phys_vec3 &b) { return a += b; }
inline phys_vec3 operator-(phys_vec3 a, const phys_vec3 &b) { return a -= b; }
inline phys_vec3 operator*(phys_vec3 a, float s) { return a *= s; }
inline phys_vec3 operator*(float s, phys_vec3 a) { return a *= s; }

// Dot and cross products are rounded once, at the end, as in the DLL. Shapes that lie flat on each other depend on it.
inline float phys_dot(const phys_vec3 &a, const phys_vec3 &b)
{
    return (float)((double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z);
}
inline float phys_abs_squared(const phys_vec3 &v) { return phys_dot(v, v); }
inline float phys_abs(const phys_vec3 &v) { return std::sqrt(phys_abs_squared(v)); }
inline phys_vec3 phys_cross(const phys_vec3 &a, const phys_vec3 &b)
{
    return {(float)((double)a.y * b.z - (double)a.z * b.y), (float)((double)a.z * b.x - (double)a.x * b.z),
            (float)((double)a.x * b.y - (double)a.y * b.x)};
}
inline phys_vec3 phys_unitize(const phys_vec3 &v) { return v * (1.0f / phys_abs(v)); }
inline phys_vec3 phys_min(const phys_vec3 &a, const phys_vec3 &b)
{
    return {b.x < a.x ? b.x : a.x, b.y < a.y ? b.y : a.y, b.z < a.z ? b.z : a.z};
}
inline phys_vec3 phys_max(const phys_vec3 &a, const phys_vec3 &b)
{
    return {a.x < b.x ? b.x : a.x, a.y < b.y ? b.y : a.y, a.z < b.z ? b.z : a.z};
}

struct phys_mat44
{
    phys_vec3 x{1.0f, 0.0f, 0.0f};
    phys_vec3 y{0.0f, 1.0f, 0.0f};
    phys_vec3 z{0.0f, 0.0f, 1.0f};
    phys_vec3 w;
};

inline const phys_mat44 PHYS_IDENTITY{};
inline const phys_vec3 PHYS_ZERO_VEC{};

// jb_mp_s: 0x1011F780. A direction to the world.
inline phys_vec3 phys_multiply(const phys_mat44 &m, const phys_vec3 &v) { return v.x * m.x + v.y * m.y + v.z * m.z; }
inline phys_vec3 phys_full_multiply(const phys_mat44 &m, const phys_vec3 &p) { return m.w + phys_multiply(m, p); }
// A direction of the world to the matrix's space.
inline phys_vec3 phys_inv_multiply(const phys_mat44 &m, const phys_vec3 &v)
{
    return {phys_dot(m.x, v), phys_dot(m.y, v), phys_dot(m.z, v)};
}
inline phys_vec3 phys_full_inv_multiply(const phys_mat44 &m, const phys_vec3 &p) { return phys_inv_multiply(m, p - m.w); }

// jb_mp_s: 0x1011EDB0. The rotation b followed by a; keeps no position.
inline phys_mat44 phys_multiply_rotation(const phys_mat44 &a, const phys_mat44 &b)
{
    phys_mat44 r;
    r.x = phys_multiply(a, b.x);
    r.y = phys_multiply(a, b.y);
    r.z = phys_multiply(a, b.z);
    return r;
}

// jb_mp_s: 0x10115120. b followed by a.
inline phys_mat44 phys_full_multiply_mat(const phys_mat44 &a, const phys_mat44 &b)
{
    phys_mat44 r = phys_multiply_rotation(a, b);
    r.w = phys_full_multiply(a, b.w);
    return r;
}

// jb_mp_s: 0x1012C910. b as seen from a.
inline phys_mat44 phys_full_inv_multiply_mat(const phys_mat44 &a, const phys_mat44 &b)
{
    phys_mat44 r;
    r.x = phys_inv_multiply(a, b.x);
    r.y = phys_inv_multiply(a, b.y);
    r.z = phys_inv_multiply(a, b.z);
    r.w = phys_full_inv_multiply(a, b.w);
    return r;
}

inline phys_mat44 phys_transpose(const phys_mat44 &m)
{
    phys_mat44 r;
    r.x = {m.x.x, m.y.x, m.z.x};
    r.y = {m.x.y, m.y.y, m.z.y};
    r.z = {m.x.z, m.y.z, m.z.z};
    return r;
}

// jb_mp_s: 0x101156D0
inline phys_mat44 phys_full_inverse(const phys_mat44 &m)
{
    phys_mat44 r = phys_transpose(m);
    r.w = -phys_multiply(r, m.w);
    return r;
}

// Turns by theta (at most maxTheta) times the length of axis.
phys_mat44 make_rotate(const phys_vec3 &axis, float theta, float maxTheta = 1000.0f);
// The shortest turn from one unit vector to the other.
phys_mat44 make_rotate(const phys_vec3 &from, const phys_vec3 &to);
void phys_orthonormalize(phys_mat44 &m);
// A unit vector at right angles to the unit vector v.
phys_vec3 construct_orth_ud(const phys_vec3 &v);
// The velocities that take one pose to the other in deltaT.
void phys_calc_velocities(const phys_mat44 &from, const phys_mat44 &to, float deltaT, phys_vec3 &tVel, phys_vec3 &aVel);

phys_mat44 phys_quat_to_mat(const float quat[4]);
void phys_mat_to_quat(const phys_mat44 &m, float quat[4]);

} // namespace qos
