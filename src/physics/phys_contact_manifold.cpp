#include "phys_contact_manifold.h"

#include <utility>

#include "phys_broad_phase.h"
#include "phys_system.h"

namespace qos
{

constexpr float FEATURE_EPS_SQ = 0.000011559999f;   // 0.0034 squared
constexpr float POLY_MIN_EDGE_SQ = 0.115600005f;    // 0.34 squared
constexpr float POLY_MIN_SIN_SQ = 0.00030458649f;   // of 1 degree
constexpr float CONTACT_SHRINK = 0.3400000035762787f;
constexpr float FULL_PENETRATION = 10.200001f;
constexpr int MAX_CONTACT_POINTS = 5;

// ---- the features ----

// jb_mp_s: 0x1012EA70
void phys_contact_manifold::start(const phys_vec3 &hitp, const phys_vec3 &hitn, float distanceEps, float sinAngularEpsSq)
{
    m_feature_hitp = hitp;
    m_feature_hitn = hitn;
    set_eps(distanceEps, sinAngularEpsSq);
    m_close_mesh_point_count = 0;
    m_mesh_point_count = 0;
    m_contact_point_count = 0;
}

// Keeps the points that are near the plane of the hit, or flat enough seen from it.
// jb_mp_s: 0x10116AF0
void phys_contact_manifold::add_feature_point(const phys_vec3 &p)
{
    const phys_vec3 d = p - m_feature_hitp;
    const float distance = phys_dot(m_feature_hitn, d);
    const float distanceSq = distance * distance;
    const float lengthSq = phys_abs_squared(d);
    if (!(m_feature_distance_eps >= distance || m_sin_feature_angular_eps_sq * lengthSq >= distanceSq))
        return;
    if (m_mesh_point_count >= MAX_MESH_POINTS)
        return; // SUQOS: DEVIATION - the DLL writes behind its 16 KB buffer
    contact_manifold_mesh_point &mp = m_mesh_points[m_mesh_point_count++];
    mp.m_p = d;
    mp.m_contact_p.y = lengthSq;
    if (lengthSq <= FEATURE_EPS_SQ)
    {
        mp.m_contact_p.x = 2.0f;
        ++m_close_mesh_point_count;
    }
    else
        mp.m_contact_p.x = 1.0f - distanceSq / lengthSq;
}

// The order of equal items matters for which points are found first, so this is the DLL's quicksort.
// jb_mp_s: 0x10447AD0 and 0x104476A0
template <typename Less>
static void manifold_qsort(contact_manifold_mesh_point **list, int count, Less less)
{
    while (count > 2)
    {
        contact_manifold_mesh_point *pivot = list[0];
        int store = 0;
        for (int i = 1; i < count; ++i)
        {
            if (less(list[i], pivot))
                std::swap(list[++store], list[i]);
        }
        list[0] = list[store];
        list[store] = pivot;
        manifold_qsort(list, store, less);
        list += store + 1;
        count -= store + 1;
    }
    if (count == 2 && less(list[1], list[0]))
        std::swap(list[0], list[1]);
}

// Whether no feature point is far outside of the plane through the hit point with the normal n.
bool phys_contact_manifold::is_support_plane(const phys_vec3 &n, float nSq, float cosSq, const contact_manifold_mesh_point *p1,
                                             const contact_manifold_mesh_point *p2) const
{
    for (int i = m_close_mesh_point_count; i < m_mesh_point_count; ++i)
    {
        const contact_manifold_mesh_point *p = m_sorted_mesh_points[i];
        if (p->m_contact_p.x < cosSq)
            break;
        if (p == p1 || p == p2)
            continue;
        const float d = phys_dot(n, p->m_p);
        if (d >= 0.0f)
            continue;
        const float distanceSq = d * d / nSq;
        if (distanceSq > 0.0011560001f && distanceSq > p->m_contact_p.y * 0.0000068538761f)
            return false;
    }
    return true;
}

// The normal of the face or edge that was hit, and only its points.
// jb_mp_s: 0x10448090
void phys_contact_manifold::comp_feature_normal()
{
    for (int i = 0; i < m_mesh_point_count; ++i)
        m_sorted_mesh_points[i] = &m_mesh_points[i];

    m_feature_normal = m_feature_hitn;
    if (m_mesh_point_count == 2)
    {
        const phys_vec3 e = m_sorted_mesh_points[1]->m_p - m_sorted_mesh_points[0]->m_p;
        const float eSq = phys_abs_squared(e);
        if (eSq > FEATURE_EPS_SQ)
        {
            const phys_vec3 n = m_feature_hitn - e * (phys_dot(m_feature_hitn, e) / eSq);
            if (phys_abs_squared(n) > FEATURE_EPS_SQ)
                m_feature_normal = n;
        }
        m_sorted_mesh_points[0]->m_p += m_feature_hitp;
        m_sorted_mesh_points[1]->m_p += m_feature_hitp;
        return;
    }

    manifold_qsort(m_sorted_mesh_points, m_mesh_point_count,
                   [](const contact_manifold_mesh_point *a, const contact_manifold_mesh_point *b) { return a->m_contact_p.x > b->m_contact_p.x; });
    // Of the planes through the hit point and two others, the one nearest to the normal that all points are inside of.
    float bestCosSq = 0.11697778f; // 20 degrees off at most
    for (int i = m_close_mesh_point_count; i < m_mesh_point_count - 1; ++i)
    {
        const contact_manifold_mesh_point *p1 = m_sorted_mesh_points[i];
        if (p1->m_contact_p.x < bestCosSq)
            break;
        for (int j = i + 1; j < m_mesh_point_count; ++j)
        {
            const contact_manifold_mesh_point *p2 = m_sorted_mesh_points[j];
            if (p2->m_contact_p.x < bestCosSq)
                break;
            phys_vec3 n = phys_cross(p1->m_p, p2->m_p);
            const float nSq = phys_abs_squared(n);
            if (nSq <= FEATURE_EPS_SQ)
                continue;
            const float d = phys_dot(m_feature_hitn, n);
            const float cosSq = d * d / nSq;
            if (cosSq <= bestCosSq)
                continue;
            if (d < 0.0f)
                n = -n;
            if (!is_support_plane(n, nSq, cosSq, p1, p2))
                continue;
            bestCosSq = cosSq;
            m_feature_normal = n;
        }
    }

    // Leave out what is not in the plane, and put the rest into it.
    const float normalSq = phys_abs_squared(m_feature_normal);
    int count = 0;
    for (int i = 0; i < m_mesh_point_count; ++i)
    {
        contact_manifold_mesh_point *p = m_sorted_mesh_points[i];
        const float d = phys_dot(p->m_p, m_feature_normal);
        const float distanceSq = d * d / normalSq;
        if (m_feature_distance_eps * m_feature_distance_eps >= distanceSq ||
            p->m_contact_p.y * m_sin_feature_angular_eps_sq >= distanceSq)
        {
            p->m_p += m_feature_hitp - m_feature_normal * (d / normalSq);
            m_sorted_mesh_points[count++] = p;
        }
    }
    m_mesh_point_count = count;
}

// jb_mp_s: 0x1012EAE0
void phys_contact_manifold::xform_and_translate_mesh_points(const phys_mat44 &xform, const phys_vec3 &translation)
{
    for (int i = 0; i < m_mesh_point_count; ++i)
        m_sorted_mesh_points[i]->m_p = phys_full_multiply(xform, m_sorted_mesh_points[i]->m_p) + translation;
    m_feature_normal = phys_multiply(xform, m_feature_normal);
}

// ---- polygons in the plane of the contact ----

static phys_vec2 operator-(const phys_vec2 &a, const phys_vec2 &b) { return {a.x - b.x, a.y - b.y}; }
static float cross2(const phys_vec2 &a, const phys_vec2 &b) { return a.x * b.y - a.y * b.x; }
static float dot2(const phys_vec2 &a, const phys_vec2 &b) { return a.x * b.x + a.y * b.y; }

// A real turn to the left between two real edges.
static bool is_left_turn(const contact_manifold_mesh_point *a, const contact_manifold_mesh_point *b, const contact_manifold_mesh_point *c)
{
    const phys_vec2 e1 = b->m_contact_p - a->m_contact_p;
    const phys_vec2 e2 = c->m_contact_p - b->m_contact_p;
    const float turn = cross2(e1, e2);
    if (turn <= 0.0f)
        return false;
    const float e1Sq = dot2(e1, e1);
    const float e2Sq = dot2(e2, e2);
    return e1Sq > POLY_MIN_EDGE_SQ && e2Sq > POLY_MIN_EDGE_SQ && turn * turn / (e2Sq * e1Sq) > POLY_MIN_SIN_SQ;
}

// The hull of the points, counter clockwise.
// jb_mp_s: 0x10447FC0 and 0x104478C0
void phys_contact_manifold::generate_convex_poly(const phys_mat44 &contactMat)
{
    for (int i = 0; i < m_mesh_point_count; ++i)
    {
        contact_manifold_mesh_point *p = m_sorted_mesh_points[i];
        p->m_contact_p = {phys_dot(contactMat.x, p->m_p), phys_dot(contactMat.y, p->m_p)};
    }
    manifold_qsort(m_sorted_mesh_points, m_mesh_point_count, [](const contact_manifold_mesh_point *a, const contact_manifold_mesh_point *b) {
        return a->m_contact_p.x < b->m_contact_p.x || (a->m_contact_p.x == b->m_contact_p.x && a->m_contact_p.y < b->m_contact_p.y);
    });

    int count = 0;
    const auto add = [&](contact_manifold_mesh_point *p, int fixed) {
        while (count > fixed && !is_left_turn(m_contact_points[count - 2], m_contact_points[count - 1], p))
            --count;
        m_contact_points[count++] = p;
    };
    for (int i = 0; i < m_mesh_point_count; ++i)
        add(m_sorted_mesh_points[i], 1);
    const int lower = count;
    for (int i = m_mesh_point_count - 2; i >= 0; --i)
        add(m_sorted_mesh_points[i], lower);
    m_contact_point_count = count - 1; // the last is the first again

    if (m_contact_point_count == 2)
    {
        const phys_vec2 e = m_contact_points[0]->m_contact_p - m_contact_points[1]->m_contact_p;
        if (POLY_MIN_EDGE_SQ > dot2(e, e))
            m_contact_point_count = 1;
    }
}

// jb_mp_s: 0x10447850
float phys_contact_manifold::compute_convex_poly_perimeter() const
{
    float perimeter = 0.0f;
    const contact_manifold_mesh_point *last = m_contact_points[m_contact_point_count - 1];
    for (int i = 0; i < m_contact_point_count; ++i)
    {
        const phys_vec2 e = m_contact_points[i]->m_contact_p - last->m_contact_p;
        perimeter += std::sqrt(dot2(e, e));
        last = m_contact_points[i];
    }
    return perimeter;
}

// ---- their intersection ----

// An edge of a polygon, for two parallel lines that turn around both polygons.
struct phys_contact_manifold_process::isect_info
{
    phys_contact_manifold *m_cman;
    int m_i;
    phys_vec2 m_edge;

    // jb_mp_s: 0x10123D10
    explicit isect_info(phys_contact_manifold *cman) : m_cman(cman), m_i(0) { comp_edge(); }
    int next(int i) const { return i + 1 == m_cman->m_contact_point_count ? 0 : i + 1; }
    int prev(int i) const { return i == 0 ? m_cman->m_contact_point_count - 1 : i - 1; }
    contact_manifold_mesh_point *point(int i) const { return m_cman->m_contact_points[i]; }
    const phys_vec2 &p(int i) const { return m_cman->m_contact_points[i]->m_contact_p; }
    // jb_mp_s: 0x10123D70
    void update()
    {
        m_i = next(m_i);
        comp_edge();
    }

private:
    void comp_edge() { m_edge = p(next(m_i)) - p(m_i); }
};

// Where the outline changes from one polygon to the other.
struct phys_contact_manifold_process::bridge
{
    phys_vec2 m_intersection_p;
    int m_left_i;
    int m_right_i;
};

// Down from a common tangent to the place where the outlines cross.
// jb_mp_s: 0x10447310
bool phys_contact_manifold_process::find_bottom(bridge &b, const isect_info &left, const isect_info &right) const
{
    const int startLeft = b.m_left_i;
    const int startRight = b.m_right_i;
    for (;;)
    {
        const int lastLeft = b.m_left_i;
        const int lastRight = b.m_right_i;

        const phys_vec2 leftEnd = left.p(left.next(lastLeft));
        const phys_vec2 leftEdge = leftEnd - left.p(lastLeft);
        for (;;)
        {
            const int i = right.prev(b.m_right_i);
            if (cross2(leftEdge, right.p(i) - leftEnd) >= 0.0f)
                break;
            b.m_right_i = i;
            if (i == startRight)
                return false;
        }

        const phys_vec2 rightEnd = right.p(right.prev(b.m_right_i));
        const phys_vec2 rightEdge = rightEnd - right.p(b.m_right_i);
        for (;;)
        {
            const int i = left.next(b.m_left_i);
            if (cross2(rightEdge, left.p(i) - rightEnd) <= 0.0f)
                break;
            b.m_left_i = i;
            if (i == startLeft)
                return false;
        }
        if (lastLeft != b.m_left_i || lastRight != b.m_right_i)
            continue;

        const float det = cross2(leftEdge, rightEdge);
        if (det <= 0.000099999997f)
            b.m_intersection_p = right.p(b.m_right_i);
        else
        {
            const float t = cross2(rightEnd - leftEnd, rightEdge) / det;
            b.m_intersection_p = {leftEnd.x + t * leftEdge.x, leftEnd.y + t * leftEdge.y};
        }
        return true;
    }
}

void phys_contact_manifold_process::use_poly(const phys_contact_manifold &cman)
{
    m_isect_point_count = cman.m_contact_point_count;
    for (int i = 0; i < m_isect_point_count; ++i)
        m_isect_points[i] = cman.m_contact_points[i];
}

// jb_mp_s: 0x10447500
void phys_contact_manifold_process::intersect_poly_segment(phys_contact_manifold &cman, const phys_vec2 &p0, const phys_vec2 &p1)
{
    const phys_vec2 start = p0;
    const phys_vec2 d = p1 - p0;
    float t0 = 0.0f;
    float t1 = 1.0f;
    const contact_manifold_mesh_point *last = cman.m_contact_points[cman.m_contact_point_count - 1];
    for (int i = 0; i < cman.m_contact_point_count; ++i)
    {
        const contact_manifold_mesh_point *p = cman.m_contact_points[i];
        const phys_vec2 e = last->m_contact_p - p->m_contact_p;
        const phys_vec2 n = {-e.y, e.x};
        const float speed = dot2(n, d);
        const float distance = dot2(n, last->m_contact_p - start);
        if (speed <= -0.000099999997f || speed >= 0.000099999997f)
        {
            const float t = distance / speed;
            if (speed >= 0.0f)
                t1 = t1 > t ? t : t1;
            else if (t > t0)
                t0 = t;
            if (!(t0 <= t1))
                return;
        }
        else if (!(distance >= 0.0f))
            return;
        last = p;
    }
    m_isect_points[0] = cman.m_contact_points[0];
    m_isect_points[1] = cman.m_contact_points[1];
    m_isect_point_count = 2;
    m_isect_points[0]->m_contact_p = {start.x + d.x * t0, start.y + d.y * t0};
    m_isect_points[1]->m_contact_p = {start.x + d.x * t1, start.y + d.y * t1};
}

// jb_mp_s: 0x10447C00
void phys_contact_manifold_process::intersect_poly_poly()
{
    m_isect_point_count = 0;
    if (cman1.m_contact_point_count == 2)
    {
        intersect_poly_segment(cman2, cman1.m_contact_points[0]->m_contact_p, cman1.m_contact_points[1]->m_contact_p);
        return;
    }
    if (cman2.m_contact_point_count == 2)
    {
        intersect_poly_segment(cman1, cman2.m_contact_points[0]->m_contact_p, cman2.m_contact_points[1]->m_contact_p);
        return;
    }

    isect_info info1(&cman1);
    isect_info info2(&cman2);
    isect_info *left = &info1;
    isect_info *right = &info2;
    // One more than fits: the last one is only started.
    static thread_local bridge bridges[2 * phys_contact_manifold::MAX_MESH_POINTS + 2];
    int bridgeCount = 0;
    const int total = cman1.m_contact_point_count + cman2.m_contact_point_count;
    for (int i = 0; i <= total; ++i)
    {
        bridge &b = bridges[bridgeCount];
        b.m_left_i = left->m_i;
        b.m_right_i = right->m_i;
        isect_info *turned = cross2(left->m_edge, right->m_edge) < 0.0f ? right : left;
        const phys_vec2 dir = turned->m_edge;
        turned->update();

        const float side = cross2(dir, right->p(right->m_i) - left->p(left->m_i));
        if (side == 0.0f)
        {
            // Both on the line: move the right one off it.
            const float scale = 0.034000002f / std::sqrt(dot2(dir, dir));
            const phys_vec2 move = {-dir.y * scale, dir.x * scale};
            contact_manifold_mesh_point *p = right->point(right->m_i); // jb_mp_s: 0x10115080
            p->m_contact_p.x += move.x;
            p->m_contact_p.y += move.y;
            p->m_p += m_contact_mat.x * move.x + m_contact_mat.y * move.y;
        }
        else if (side < 0.0f)
        {
            if (i)
            {
                if (!find_bottom(b, *left, *right))
                    return;
                ++bridgeCount;
            }
            std::swap(left, right);
        }
    }

    if (bridgeCount % 2)
    {
        use_poly(cman1.compute_convex_poly_perimeter() > cman2.compute_convex_poly_perimeter() ? cman2 : cman1);
        return;
    }
    if (!bridgeCount)
    {
        use_poly(*right->m_cman);
        return;
    }
    constexpr int CAPACITY = sizeof(m_isect_points) / sizeof(m_isect_points[0]);
    for (int k = 0; k < bridgeCount; ++k)
    {
        const bridge &b = bridges[k];
        const int end = bridges[(k + 1) % bridgeCount].m_right_i;
        contact_manifold_mesh_point *p = left->point(b.m_left_i);
        p->m_contact_p = b.m_intersection_p;
        for (int i = b.m_left_i;;)
        {
            if (m_isect_point_count >= CAPACITY)
                return;
            m_isect_points[m_isect_point_count++] = left->point(i);
            i = left->next(i);
            if (i == end)
                break;
        }
        std::swap(left, right);
    }
}

// Rows: two axes of the plane, and the normal.
// jb_mp_s: 0x1012EE80
void phys_contact_manifold_process::comp_contact_mat(const phys_vec3 &normal)
{
    const phys_vec3 from = std::fabs(normal.x) >= 0.80000001f ? phys_vec3(0.0f, 1.0f, 0.0f) : phys_vec3(1.0f, 0.0f, 0.0f);
    m_contact_mat.y = phys_unitize(from - normal * phys_dot(from, normal));
    m_contact_mat.x = phys_cross(m_contact_mat.y, normal);
    m_contact_mat.z = normal;
}

// jb_mp_s: 0x1012F100
static float corner_area(const contact_manifold_mesh_point *a, const contact_manifold_mesh_point *b, const contact_manifold_mesh_point *c)
{
    return std::fabs(cross2(b->m_contact_p - c->m_contact_p, a->m_contact_p - c->m_contact_p));
}

// Drops the points that make the smallest corners, but not the deepest one.
// jb_mp_s: 0x10451E80
void phys_contact_manifold_process::reduce_points(const phys_vec3 &n1, const phys_vec3 &n2)
{
    contact_manifold_mesh_point **list = m_isect_points;
    int count = m_isect_point_count;
    const phys_vec3 d = n2 - n1;
    const phys_vec2 slope = {phys_dot(m_contact_mat.x, d), phys_dot(m_contact_mat.y, d)};

    const contact_manifold_mesh_point *deepest = nullptr;
    float smallest = 10000000.0f;
    contact_manifold_mesh_point *prev2 = list[count - 2];
    contact_manifold_mesh_point *prev = list[count - 1];
    for (int i = 0; i < count; ++i)
    {
        prev->m_area = corner_area(list[i], prev, prev2);
        const float depth = dot2(slope, prev->m_contact_p);
        if (smallest > depth)
        {
            smallest = depth;
            deepest = prev;
        }
        prev2 = prev;
        prev = list[i];
    }

    while (count > MAX_CONTACT_POINTS)
    {
        int worst = 0;
        for (int i = 1; i < count; ++i)
        {
            if (list[i] != deepest && list[worst]->m_area > list[i]->m_area)
                worst = i;
        }
        const int last = count - 1;
        const int before = worst > 0 ? worst - 1 : last;
        const int after = worst < last ? worst + 1 : 0;
        const int before2 = before > 0 ? before - 1 : last;
        const int after2 = after < last ? after + 1 : 0;
        list[before]->m_area = corner_area(list[after], list[before], list[before2]);
        list[after]->m_area = corner_area(list[after2], list[after], list[before]);
        for (int i = worst; i < last; ++i)
            list[i] = list[i + 1];
        --count;
    }
    m_isect_point_count = MAX_CONTACT_POINTS;
}

// ---- the contact ----

// Pulses of the nearest contact point of the last step.
// jb_mp_s: 0x1012F9F0, 0x1012F950 and 0x1012F150
static void transfer_pulse_caches(contact_point_info &cpi, const contact_point_info *lastList)
{
    for (int i = 0; i < cpi.m_point_count; ++i)
    {
        const pulse_sum_cache *best = nullptr;
        float bestDistanceSq = 10000000.0f;
        for (const contact_point_info *last = lastList; last; last = last->m_next_link)
        {
            const float normalSq = phys_abs_squared(cpi.m_normal - last->m_normal);
            for (int k = 0; k < last->m_point_count; ++k)
            {
                const float distanceSq = phys_abs_squared(last->m_list_b1_r_loc[k] - cpi.m_list_b1_r_loc[i]) + normalSq +
                                         phys_abs_squared(last->m_list_b2_r_loc[k] - cpi.m_list_b2_r_loc[i]);
                if (bestDistanceSq > distanceSq)
                {
                    bestDistanceSq = distanceSq;
                    best = &last->m_list_pulse_sum_cache[4 * k];
                }
            }
        }
        for (int k = 0; k < 4; ++k)
            cpi.m_list_pulse_sum_cache[4 * i + k] = best ? best[k] : pulse_sum_cache();
    }
}

// jb_mp_s: 0x10451E80
void phys_contact_manifold_process::process(phys_collision_pair &pair, const phys_gjk_info &gjk)
{
    broad_phase_info &bpi1 = *pair.m_bpi1;
    broad_phase_info &bpi2 = *pair.m_bpi2;
    const phys_vec3 &n = gjk.m_normal;
    const phys_vec3 p1 = gjk.m_point1 - n * CONTACT_SHRINK;
    const phys_vec3 p2 = gjk.m_point2 + n * CONTACT_SHRINK;
    const float distance = phys_dot(n, p1 - p2);
    float t = distance / -FULL_PENETRATION; // the deeper, the more tolerant
    if (!(t >= 0.0f))
        t = 0.0f;
    if (t > 1.0f)
        t = 1.0f;

    const float getDistanceEps = t * 5.1000004f + 1.7f;            // jb_mp_s: 0x1012EE40
    const float getAngularEps = t * 0.46984631f + 0.03015369f;     // jb_mp_s: 0x1012EE60
    const float compDistanceEps = (t + 1.0f) * 1.7f;               // jb_mp_s: 0x1012EE00
    const float compAngularEps = t * 0.0075892694f + 0.0000068538761f; // jb_mp_s: 0x1012EE20
    const phys_vec3 translation = gjk.m_translation * gjk.m_translation_lambda;

    cman1.start(gjk.m_point1, n, getDistanceEps, getAngularEps);
    bpi1.m_geom->get_feature(cman1);
    cman2.start(phys_full_inv_multiply(gjk.m_cg2_to_cg1, gjk.m_point2), phys_inv_multiply(gjk.m_cg2_to_cg1, -n), getDistanceEps, getAngularEps);
    bpi2.m_geom->get_feature(cman2);

    const auto isPatch = [](int count1, int count2) { return count1 >= 2 && count2 >= 2 && (count1 > 2 || count2 > 2); };
    m_isect_point_count = 0;
    if (isPatch(cman1.m_mesh_point_count, cman2.m_mesh_point_count))
    {
        cman1.set_eps(compDistanceEps, compAngularEps);
        cman1.comp_feature_normal();
        cman2.set_eps(compDistanceEps, compAngularEps);
        cman2.comp_feature_normal();
        if (isPatch(cman1.m_mesh_point_count, cman2.m_mesh_point_count))
        {
            comp_contact_mat(n);
            cman1.generate_convex_poly(m_contact_mat);
            cman2.xform_and_translate_mesh_points(gjk.m_cg2_to_cg1, -translation);
            cman2.generate_convex_poly(m_contact_mat);
            if (isPatch(cman1.m_contact_point_count, cman2.m_contact_point_count))
                intersect_poly_poly();
        }
    }

    const phys_mat44 &cg1_to_rb1 = *bpi1.m_cg_to_rb_xform;
    const phys_mat44 cg1_to_rb2 = phys_full_inv_multiply_mat(*bpi2.m_rb_to_world_xform, *bpi1.m_cg_to_world_xform);
    contact_point_info *cpi;
    if (m_isect_point_count)
    {
        const phys_vec3 &n1 = cman1.m_feature_normal;
        const phys_vec3 &n2 = cman2.m_feature_normal;
        const float n1n = phys_dot(n1, n);
        const float n2n = phys_dot(n2, n);
        const float d1 = phys_dot(n1, p1);
        const float d2 = phys_dot(n2, p2);
        if (m_isect_point_count > MAX_CONTACT_POINTS)
            reduce_points(n1 * (1.0f / n1n), n2 * (1.0f / n2n));
        cpi = g_physics_system->create_contact_point_info(m_isect_point_count);
        for (int i = 0; cpi && i < m_isect_point_count; ++i)
        {
            // From the plane of the contact onto the faces.
            const phys_vec2 &c = m_isect_points[i]->m_contact_p;
            const phys_vec3 p = m_contact_mat.x * c.x + m_contact_mat.y * c.y;
            cpi->m_list_b1_r_loc[i] = phys_full_multiply(cg1_to_rb1, p + n * ((d1 - phys_dot(n1, p)) / n1n));
            const phys_vec3 q = p + translation;
            cpi->m_list_b2_r_loc[i] = phys_full_multiply(cg1_to_rb2, q + n * ((d2 - phys_dot(n2, q)) / n2n));
        }
    }
    else
    {
        cpi = g_physics_system->create_contact_point_info(1);
        if (cpi)
        {
            cpi->m_list_b1_r_loc[0] = phys_full_multiply(cg1_to_rb1, p1);
            cpi->m_list_b2_r_loc[0] = phys_full_multiply(cg1_to_rb2, p2);
        }
    }
    if (!cpi)
        return;

    pair.set_contact_point_info_params(*cpi);
    cpi->m_normal = phys_multiply(*bpi1.m_cg_to_world_xform, -n);
    // How far the bodies can go before they touch.
    const float approach = phys_dot(n, gjk.m_translation);
    cpi->m_translation_lambda = 1.0f;
    if (approach < -0.170000002f)
    {
        const float lambda = -(distance / approach);
        cpi->m_translation_lambda = !(lambda >= 0.0f) ? 0.0f : lambda > 1.0f ? 1.0f : lambda;
    }

    rigid_body_constraint_contact *rbc = g_physics_system->find_or_create_contact(bpi1.m_rb, bpi2.m_rb);
    if (!rbc)
        return;
    rbc->m_solver_priority = (int)(cpi->m_flags & contact_point_info::FLAG_PRIORITY_MASK);
    if (rbc->b1 != bpi1.m_rb)
    {
        cpi->m_normal = -cpi->m_normal;
        std::swap(cpi->m_list_b1_r_loc, cpi->m_list_b2_r_loc);
    }
    transfer_pulse_caches(*cpi, rbc->m_list_contact_point_info_last);
    cpi->m_next_link = rbc->m_list_contact_point_info;
    rbc->m_list_contact_point_info = cpi;
}

} // namespace qos
