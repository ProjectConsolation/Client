#include "phys_gjk.h"

namespace qos
{

constexpr float GJK_REL_TOLERANCE = 0.00100000005f;
constexpr float GJK_NEAR_PARALLEL = 6.85387613e-06f; // sin squared of 0.15 degrees
constexpr float GJK_DUPLICATE_SQ = 0.0000010000001f;
constexpr float GJK_MIN_DIR_SQ = 0.0000000099999991f;
constexpr float GJK_TRANSLATION_EPS = 0.050999999f;
constexpr float GJK_PENETRATION_MARGIN = 17.0f; // how far penetrating shapes are pulled apart to find the way out
constexpr int GJK_MAX_ITERATIONS = 30;
constexpr int GJK_MAX_PENETRATION_STEPS = 10;

// jb_mp_s: 0x10121170
void phys_gjk_cache_info::set_swapped(bool swapped)
{
    if (swapped == ((m_flags & FLAG_SWAPPED) != 0))
        return;
    m_flags = swapped ? m_flags | FLAG_SWAPPED : m_flags & ~FLAG_SWAPPED;
    if (m_flags & FLAG_SEP_DIR_VALID)
        m_sep_dir = -m_sep_dir;
    if (m_flags & FLAG_SUPPORT_VALID)
    {
        for (int i = 0; i < m_support_count; ++i)
        {
            const phys_vec3 v = m_verts1[i];
            m_verts1[i] = m_verts2[i];
            m_verts2[i] = v;
        }
    }
}

// ---- the simplex: Johnson's sub distances ----

// jb_mp_s: 0x1012DB50
void phys_gjk_info::comp_sub1(int i)
{
    m_sets[1 << i].det[i] = 1.0f;
    m_sets[1 << i].valid = true;
}

// jb_mp_s: 0x1012DB80
void phys_gjk_info::comp_sub2(int i, int j)
{
    simplex_set &both = m_sets[(1 << i) | (1 << j)];
    const float dj = m_dot[i][i] - m_dot[i][j];
    const float di = m_dot[j][j] - m_dot[j][i];
    both.det[j] = dj;
    both.det[i] = di;
    both.valid = dj > 0.0f && di > 0.0f;
    m_sets[1 << i].valid = m_sets[1 << i].valid && dj <= 0.0f;
    m_sets[1 << j].valid = m_sets[1 << j].valid && di <= 0.0f;
}

// jb_mp_s: 0x1012DC60
void phys_gjk_info::comp_sub3(int i, int j, int k)
{
    simplex_set &all = m_sets[(1 << i) | (1 << j) | (1 << k)];
    simplex_set &ik = m_sets[(1 << i) | (1 << k)];
    simplex_set &ij = m_sets[(1 << i) | (1 << j)];
    simplex_set &jk = m_sets[(1 << j) | (1 << k)];
    const float dj = (m_dot[i][i] - m_dot[i][j]) * ik.det[i] + (m_dot[k][i] - m_dot[k][j]) * ik.det[k];
    const float dk = (m_dot[j][j] - m_dot[j][k]) * ij.det[j] + (m_dot[i][j] - m_dot[i][k]) * ij.det[i];
    const float di = (m_dot[j][j] - m_dot[j][i]) * jk.det[j] + (m_dot[k][j] - m_dot[k][i]) * jk.det[k];
    all.det[j] = dj;
    all.det[k] = dk;
    all.det[i] = di;
    all.valid = dj > 0.0f && dk > 0.0f && di > 0.0f;
    ik.valid = ik.valid && dj <= 0.0f;
    ij.valid = ij.valid && dk <= 0.0f;
    jk.valid = jk.valid && di <= 0.0f;
}

// jb_mp_s: 0x1012DE10
void phys_gjk_info::comp_sub4()
{
    simplex_set &all = m_sets[15];
    // The vertex i against the face of the others, added in the order of the DLL.
    static const int ORDER[4][3] = {{3, 1, 2}, {2, 3, 0}, {1, 3, 0}, {1, 0, 2}};
    for (int i = 0; i < 4; ++i)
    {
        const simplex_set &face = m_sets[15 & ~(1 << i)];
        const int base = i == 0 ? 3 : 0;
        const auto part = [&](int n) {
            const int k = ORDER[i][n];
            return (m_dot[k][base] - m_dot[k][i]) * face.det[k];
        };
        all.det[i] = part(0) + part(1) + part(2);
    }
    all.valid = all.det[0] > 0.0f && all.det[1] > 0.0f && all.det[2] > 0.0f && all.det[3] > 0.0f;
    for (int i = 0; i < 4; ++i)
    {
        simplex_set &face = m_sets[15 & ~(1 << i)];
        face.valid = face.valid && all.det[i] <= 0.0f;
    }
}

// The smallest part of a new simplex that has the nearest point.
// jb_mp_s: 0x10415AB0. Never called with 4 points: the simplex of a penetration is not kept.
int phys_gjk_info::find_first_subset(int count)
{
    for (int i = 0; i < count; ++i)
        m_w[i] = m_a[i] - m_b[i] - m_shift;
    for (int i = 0; i < count; ++i)
    {
        for (int j = i; j < count; ++j)
            m_dot[i][j] = m_dot[j][i] = phys_dot(m_w[i], m_w[j]);
    }
    for (int i = 0; i < count; ++i)
        comp_sub1(i);
    if (count == 1)
        return 1;
    for (int i = 0; i < count - 1; ++i)
    {
        for (int j = i + 1; j < count; ++j)
            comp_sub2(j, i);
    }
    for (int i = 0; i < count; ++i)
    {
        if (m_sets[1 << i].valid)
            return 1 << i;
    }
    if (count == 2)
        return 3;
    comp_sub3(2, 0, 1);
    for (int i = 0; i < count - 1; ++i)
    {
        for (int j = i + 1; j < count; ++j)
        {
            if (m_sets[(1 << i) | (1 << j)].valid)
                return (1 << i) | (1 << j);
        }
    }
    return 7;
}

// The same after the vertex last came to the others of a set.
// jb_mp_s: 0x104158F0
int phys_gjk_info::find_subset(int set, int last)
{
    int others[3];
    int count = 0;
    for (int i = 0; i < 4; ++i)
    {
        if ((set & (1 << i)) && i != last)
            others[count++] = i;
    }
    comp_sub1(last);
    if (count == 0)
        return set;
    for (int i = 0; i < count; ++i)
        comp_sub2(others[i], last);
    if (m_sets[1 << last].valid)
        return 1 << last;
    if (count == 1)
        return set;
    for (int i = 0; i < count - 1; ++i)
    {
        for (int j = i + 1; j < count; ++j)
            comp_sub3(others[j], last, others[i]);
    }
    for (int i = 0; i < count; ++i)
    {
        const int edge = (1 << last) | (1 << others[i]);
        if (m_sets[edge].valid)
            return edge;
    }
    if (count == 2)
        return set;
    comp_sub4();
    for (int i = 0; i < 4; ++i)
    {
        if (i != last && m_sets[15 & ~(1 << i)].valid)
            return 15 & ~(1 << i);
    }
    return set;
}

// jb_mp_s: 0x1012CFD0
phys_vec3 phys_gjk_info::closest_point(int set) const
{
    phys_vec3 p[4];
    int count = 0;
    for (int i = 0; i < 4; ++i)
    {
        if (set & (1 << i))
            p[count++] = m_w[i];
    }
    if (count == 1)
        return p[0];
    const phys_vec3 e = p[1] - p[0];
    if (count == 2)
        return p[0] - e * (phys_dot(e, p[0]) / phys_abs_squared(e));

    const phys_vec3 n = phys_cross(e, p[2] - p[0]);
    const float nSq = phys_abs_squared(n);
    if (nSq > 0.0000010000001f)
        return n * (phys_dot(n, p[0]) / nSq);
    // No triangle: the longest side.
    const phys_vec3 sides[3] = {e, p[2] - p[1], p[0] - p[2]};
    const float lengths[3] = {phys_abs_squared(sides[0]), phys_abs_squared(sides[1]), phys_abs_squared(sides[2])};
    const int k = lengths[1] < lengths[2] ? 2 : 1; // the DLL leaves out side 0
    return p[k] - sides[k] * (phys_dot(p[k], sides[k]) / lengths[k]);
}

// jb_mp_s: 0x1012D5A0
void phys_gjk_info::comp_witness_points()
{
    m_point1 = {};
    m_point2 = {};
    const simplex_set &set = m_sets[m_set];
    float sum = 0.0f;
    for (int i = 0; i < 4; ++i)
    {
        if (m_set & (1 << i))
        {
            m_point1 += m_a[i] * set.det[i];
            m_point2 += m_b[i] * set.det[i];
            sum += set.det[i];
        }
    }
    m_point1 *= 1.0f / sum;
    m_point2 *= 1.0f / sum;
}

// Vertices of the set to the front.
// jb_mp_s: 0x1012CDF0
int phys_gjk_info::compact_simplex(int set)
{
    int count = 0;
    for (int i = 0; i < 4; ++i)
    {
        if (set & (1 << i))
        {
            m_a[count] = m_a[i];
            m_b[count] = m_b[i];
            m_b_loc[count] = m_b_loc[i];
            ++count;
        }
    }
    return count;
}

// true: m_v comes from an old simplex.
// jb_mp_s: 0x1012DFF0
bool phys_gjk_info::seed(const phys_gjk_input &input, const phys_vec3 &firstDir, bool keepSimplex)
{
    int count = 0;
    if (keepSimplex)
        count = compact_simplex(m_set);
    else if (input.cache && (input.cache->m_flags & phys_gjk_cache_info::FLAG_SUPPORT_VALID))
    {
        // jb_mp_s: 0x1012CCC0
        count = input.cache->m_support_count;
        for (int i = 0; i < count; ++i)
        {
            m_a[i] = input.cache->m_verts1[i];
            m_b_loc[i] = input.cache->m_verts2[i];
            m_b[i] = phys_full_multiply(m_cg2_to_cg1, m_b_loc[i]);
        }
    }
    if (count > 0)
    {
        m_set = find_first_subset(count);
        if (m_sets[m_set].valid)
        {
            m_v = closest_point(m_set);
            m_last_set = m_set;
            return true;
        }
    }
    m_v = firstDir;
    m_last_set = 0;
    m_set = 0;
    return false;
}

int phys_gjk_info::free_vertex() const
{
    for (int i = 0; i < 3; ++i)
    {
        if (!(m_set & (1 << i)))
            return i;
    }
    return 3;
}

// The point of the difference farthest against m_v.
phys_vec3 phys_gjk_info::support(const phys_gjk_input &input, int vertex)
{
    m_a[vertex] = input.geom1->support(-m_v);
    m_b_loc[vertex] = input.geom2->support(phys_inv_multiply(m_cg2_to_cg1, m_v));
    m_b[vertex] = phys_full_multiply(m_cg2_to_cg1, m_b_loc[vertex]);
    return m_a[vertex] - m_b[vertex] - m_shift;
}

bool phys_gjk_info::is_duplicate(const phys_vec3 &w) const
{
    for (int i = 0; i < 4; ++i)
    {
        if ((m_last_set & (1 << i)) && phys_abs_squared(w - m_w[i]) < GJK_DUPLICATE_SQ)
            return true;
    }
    return false;
}

int phys_gjk_info::add_vertex(const phys_vec3 &w, int vertex)
{
    m_w[vertex] = w;
    m_set |= 1 << vertex;
    for (int i = 0; i < 4; ++i)
    {
        if (m_set & (1 << i))
            m_dot[i][vertex] = m_dot[vertex][i] = phys_dot(m_w[i], w);
    }
    m_last_set = m_set;
    m_set = find_subset(m_set, vertex);
    return m_set;
}

// Further steps change nothing worth it.
static bool gjk_converged(float lowerBoundSq, float vSq, const phys_vec3 &v, const phys_vec3 &w)
{
    if (lowerBoundSq > (1.0f - GJK_REL_TOLERANCE) * (1.0f - GJK_REL_TOLERANCE) * vSq)
        return true;
    const phys_vec3 d = w - v;
    const float vd = phys_dot(v, d);
    return GJK_NEAR_PARALLEL * (phys_abs_squared(d) * vSq) >= vd * vd;
}

// jb_mp_s: 0x10416FF0
phys_gjk_info::result phys_gjk_info::distance(const phys_gjk_input &input, const phys_vec3 &firstDir, bool keepSimplex)
{
    m_lower_bound_sq = -34.0f;
    m_v_sq = 34.0f;
    m_iteration = seed(input, firstDir, keepSimplex);
    for (;;)
    {
        m_v_sq = phys_abs_squared(m_v);
        if (m_iteration && m_stop_distance_sq > m_v_sq)
            return INTERSECTING;

        const int vertex = free_vertex();
        const phys_vec3 w = support(input, vertex);
        const float vw = phys_dot(m_v, w);
        if (vw > 0.0f && m_v_sq > 0.0f)
        {
            const float boundSq = vw * vw / m_v_sq;
            if (boundSq > m_lower_bound_sq)
            {
                m_lower_bound_sq = boundSq;
                if ((m_flags & FLAG_STOP_WHEN_FAR) && boundSq > m_eps * m_eps)
                    return SEPARATED;
            }
        }
        if (m_iteration && m_lower_bound_sq > 0.0f && gjk_converged(m_lower_bound_sq, m_v_sq, m_v, w))
            return CLOSE;
        if (is_duplicate(w))
            return CLOSE;

        const int set = add_vertex(w, vertex);
        if (!m_sets[set].valid || (set == 15 && m_lower_bound_sq > 0.0f))
        {
            m_set = m_last_set & ~(1 << vertex);
            return CLOSE;
        }
        if (set == 15)
            return INTERSECTING;
        m_v = closest_point(set);
        if (++m_iteration > GJK_MAX_ITERATIONS)
            return CLOSE;
    }
}

// The same while the shapes move: whenever a plane keeps them apart, they are moved until it does not.
// jb_mp_s: 0x104161C0
phys_gjk_info::result phys_gjk_info::translate(const phys_gjk_input &input, const phys_vec3 &firstDir)
{
    m_lower_bound_sq = -34.0f;
    m_v_sq = 34.0f;
    m_iteration = seed(input, firstDir, false);
    m_flags &= ~(uint32_t)(FLAG_STOP_WHEN_FAR | FLAG_TRANSLATION_DONE | FLAG_WAS_CLOSE | FLAG_POSITIVE_BOUND);
    m_translation_lambda = 0.0f;
    if (input.cache && (input.cache->m_flags & phys_gjk_cache_info::FLAG_SEP_DIR_VALID))
        m_flags |= FLAG_WAS_CLOSE;
    m_translation_count = 0;
    for (;;)
    {
        m_v_sq = phys_abs_squared(m_v);
        if (m_iteration)
        {
            if ((m_flags & FLAG_WAS_CLOSE) && m_eps * m_eps > m_v_sq)
                m_flags |= FLAG_STOP_WHEN_FAR | FLAG_TRANSLATION_DONE;
            if (m_stop_distance_sq > m_v_sq)
                return INTERSECTING;
        }

        const int vertex = free_vertex();
        phys_vec3 w = support(input, vertex);
        const float vw = phys_dot(m_v, w);
        if (vw > 0.0f && m_v_sq > 0.0f)
        {
            m_flags |= FLAG_POSITIVE_BOUND;
            const float boundSq = vw * vw / m_v_sq;
            if (boundSq > m_lower_bound_sq)
            {
                m_lower_bound_sq = boundSq;
                if ((m_flags & FLAG_STOP_WHEN_FAR) && boundSq > m_eps * m_eps)
                    return SEPARATED;
            }
        }
        if (m_iteration && (m_flags & FLAG_TRANSLATION_DONE) && m_lower_bound_sq > 0.0f &&
            gjk_converged(m_lower_bound_sq, m_v_sq, m_v, w))
            return CLOSE;

        if (!(m_flags & FLAG_TRANSLATION_DONE))
        {
            const float vLength = std::sqrt(m_v_sq);
            const float approach = -phys_dot(m_v, m_translation);
            const float gap = phys_dot(m_v, w - m_v * ((GJK_TRANSLATION_EPS + m_geom_radius) / vLength));
            if (approach <= 0.0f)
            {
                if (gap > 0.0f) // apart, and it will not get better
                {
                    if (m_lower_bound_sq > m_eps * m_eps)
                        return SEPARATED;
                    m_flags |= FLAG_STOP_WHEN_FAR | FLAG_TRANSLATION_DONE;
                }
            }
            else if (gap >= 0.0f)
            {
                const float shifted = phys_dot(m_v, m_shift);
                float lambda = (shifted + gap) / approach;
                if (lambda > 1.0f)
                {
                    if (gap - approach + shifted > m_eps * vLength)
                        return SEPARATED;
                    lambda = 1.0f;
                    m_flags |= FLAG_STOP_WHEN_FAR | FLAG_TRANSLATION_DONE;
                }
                m_translation_lambda = lambda;
                m_shift = m_translation * -lambda;
                m_lower_bound_sq = -34.0f;
                m_v_sq = 34.0f;
                m_last_set = 0;
                m_set = 0;
                w = m_a[vertex] - m_b[vertex] - m_shift;
                if (++m_translation_count > 1)
                    m_flags |= FLAG_WAS_CLOSE;
            }
        }

        if (is_duplicate(w))
            return CLOSE;
        const int set = add_vertex(w, vertex);
        if (!m_sets[set].valid)
        {
            m_set = m_last_set & ~(1 << vertex);
            return CLOSE;
        }
        if (set == 15)
        {
            if (m_lower_bound_sq > 0.0f || (m_flags & FLAG_POSITIVE_BOUND))
            {
                m_set = m_last_set & ~(1 << vertex);
                return CLOSE;
            }
            return INTERSECTING;
        }
        m_v = closest_point(set);
        if (++m_iteration > GJK_MAX_ITERATIONS)
            return CLOSE;
    }
}

// jb_mp_s: 0x1012E260
phys_vec3 phys_gjk_info::initial_dir(const phys_gjk_input &input) const
{
    if (input.cache && (input.cache->m_flags & phys_gjk_cache_info::FLAG_SEP_DIR_VALID))
        return phys_inv_multiply(*input.cg_to_world1, input.cache->m_sep_dir);
    const phys_vec3 d = input.geom1->get_center() - phys_full_multiply(m_cg2_to_cg1, input.geom2->get_center());
    return phys_abs_squared(d) < GJK_MIN_DIR_SQ ? phys_vec3(1.0f, 0.0f, 0.0f) : d;
}

// Out of 20 faces of the difference, the one nearest to the origin.
// jb_mp_s: 0x10450B00
phys_vec3 phys_gjk_info::separating_dir(const phys_gjk_input &input) const
{
    static const phys_vec3 DIRECTIONS[12] = {
        {-0.515304029f, 0.445122987f, -0.732343972f},  {-0.222600996f, 0.275979012f, 0.93503201f},
        {0.497602999f, 0.665552974f, -0.556263983f},   {0.515302002f, -0.445124f, 0.732343972f},
        {-0.960413992f, 0.204353005f, 0.189327002f},   {-0.678502023f, -0.561016023f, -0.474231005f},
        {0.960413992f, -0.204353005f, -0.189327002f},  {-0.497604012f, -0.665552974f, 0.556263983f},
        {0.222600996f, -0.275976986f, -0.93503201f},   {0.67850399f, 0.56101501f, 0.474231005f},
        {-0.233539999f, 0.962414026f, 0.138628006f},   {0.233539999f, -0.962414026f, -0.138628006f},
    };
    static const uint8_t TRIANGLES[20][3] = {
        {10, 1, 4}, {8, 11, 6}, {0, 10, 4}, {2, 8, 6}, {0, 2, 10}, {2, 0, 8}, {9, 1, 10}, {9, 2, 6},  {2, 9, 10}, {1, 7, 4},
        {5, 11, 8}, {0, 5, 8},  {5, 7, 11}, {5, 0, 4}, {7, 5, 4},  {7, 3, 11}, {11, 3, 6}, {3, 9, 6}, {9, 3, 1},  {3, 7, 1},
    };
    phys_vec3 points[12];
    phys_vec3 center;
    phys_vec3 center1;
    phys_vec3 center2;
    for (int i = 0; i < 12; ++i)
    {
        const phys_vec3 a = input.geom1->support(DIRECTIONS[i]);
        const phys_vec3 b = phys_full_multiply(m_cg2_to_cg1, input.geom2->support(phys_inv_multiply(m_cg2_to_cg1, -DIRECTIONS[i])));
        points[i] = a - b;
        center1 += a;
        center2 += b;
        center += points[i];
    }
    center *= 0.0833333358168602f;
    center1 *= 0.0833333358168602f;
    center2 *= 0.0833333358168602f;

    bool found = false;
    float best = 0.0f;
    phys_vec3 bestNormal;
    for (const uint8_t (&t)[3] : TRIANGLES)
    {
        const phys_vec3 &p = points[t[0]];
        phys_vec3 n = phys_cross(points[t[1]] - p, points[t[2]] - p);
        if (phys_dot(p - center, n) < 0.0f)
            n = -n;
        const float nSq = phys_abs_squared(n);
        if (nSq < GJK_MIN_DIR_SQ)
            continue;
        const float d = -phys_dot(p, n);
        const float distanceSq = d >= 0.0f ? d * d / nSq : -(d * d / nSq);
        if (!found || distanceSq > best)
        {
            found = true;
            best = distanceSq;
            bestNormal = n;
        }
    }
    if (found)
        return -bestNormal;
    const phys_vec3 d = center1 - center2;
    return phys_abs_squared(d) < GJK_MIN_DIR_SQ ? phys_vec3(1.0f, 0.0f, 0.0f) : d;
}

// jb_mp_s: 0x10417A00
phys_gjk_info::result phys_gjk_info::run(const phys_gjk_input &input)
{
    m_shift = {};
    m_flags |= FLAG_STOP_WHEN_FAR;
    const phys_vec3 dir = initial_dir(input);
    const result r = m_flags & FLAG_HAS_TRANSLATION ? translate(input, dir) : distance(input, dir, false);
    if (r != INTERSECTING || (m_flags & FLAG_INTERSECTION_TEST))
        return r;

    // In each other from the start: pull the second away along a direction, and turn that until it is the shortest way.
    m_translation_lambda = 0.0f;
    phys_vec3 v = input.cache && (input.cache->m_flags & phys_gjk_cache_info::FLAG_SEP_DIR_VALID) ? dir : separating_dir(input);
    if (phys_abs_squared(v) < GJK_MIN_DIR_SQ)
    {
        if (phys_abs_squared(dir) < GJK_MIN_DIR_SQ)
            return FAILED;
        v = dir;
    }
    m_flags &= ~(uint32_t)FLAG_STOP_WHEN_FAR;
    for (int step = 1;; ++step)
    {
        const phys_vec3 b = phys_full_multiply(m_cg2_to_cg1, input.geom2->support(phys_inv_multiply(m_cg2_to_cg1, v)));
        const phys_vec3 w = input.geom1->support(-v) - b;
        const float vSq = phys_abs_squared(v);
        m_shift = v * -(GJK_PENETRATION_MARGIN / std::sqrt(vSq) - phys_dot(v, w) / vSq);
        if (distance(input, v, step > 1) == INTERSECTING)
        {
            if (step != 1 || !input.cache || !(input.cache->m_flags & phys_gjk_cache_info::FLAG_SUPPORT_VALID))
                return FAILED;
            // Once more without the old simplex.
            input.cache->m_flags &= ~phys_gjk_cache_info::FLAG_SUPPORT_VALID;
            if (distance(input, v, false) == INTERSECTING)
                return FAILED;
        }
        v = closest_point(m_set);
        const float marginSq = GJK_PENETRATION_MARGIN * GJK_PENETRATION_MARGIN;
        if (marginSq > (1.0f - GJK_REL_TOLERANCE) * (1.0f - GJK_REL_TOLERANCE) * m_lower_bound_sq || step >= GJK_MAX_PENETRATION_STEPS)
            return INTERSECTING;
    }
}

// jb_mp_s: 0x1012E5D0
void phys_gjk_info::save_sep_dir(const phys_gjk_input &input, const phys_vec3 &dir) const
{
    if (!input.cache)
        return;
    input.cache->m_flags |= phys_gjk_cache_info::FLAG_USED | phys_gjk_cache_info::FLAG_SEP_DIR_VALID;
    input.cache->m_flags &= ~phys_gjk_cache_info::FLAG_SUPPORT_VALID;
    input.cache->m_sep_dir = phys_multiply(*input.cg_to_world1, dir);
}

// jb_mp_s: 0x10418050
bool phys_gjk_info::collide(const phys_gjk_input &input, float eps, bool intersectionOnly)
{
    m_cg2_to_cg1 = phys_full_inv_multiply_mat(*input.cg_to_world1, *input.cg_to_world2);
    m_translation = phys_inv_multiply(*input.cg_to_world1, input.translation1 - input.translation2);
    m_flags = FLAG_HAS_TRANSLATION;
    m_geom_radius = input.geom1->get_geom_radius() + input.geom2->get_geom_radius();
    m_eps = m_geom_radius + eps;
    if (intersectionOnly)
        m_flags |= FLAG_INTERSECTION_TEST;
    const float stopDistance = intersectionOnly ? m_eps : GJK_GEOM_EPS;
    m_stop_distance_sq = stopDistance * stopDistance;

    const result r = run(input);
    if (r == SEPARATED)
    {
        save_sep_dir(input, m_v);
        return false;
    }
    const auto dropCache = [&input](uint32_t flags) {
        if (input.cache)
            input.cache->m_flags = (input.cache->m_flags | phys_gjk_cache_info::FLAG_USED) & ~flags;
    };
    constexpr uint32_t ALL = phys_gjk_cache_info::FLAG_SEP_DIR_VALID | phys_gjk_cache_info::FLAG_SUPPORT_VALID;
    if (r == FAILED)
    {
        dropCache(ALL);
        return false;
    }
    if (intersectionOnly)
    {
        if (m_set == 15 || m_set == 0)
            dropCache(ALL);
        else if (r == CLOSE)
            save_sep_dir(input, closest_point(m_set));
        else
            dropCache(phys_gjk_cache_info::FLAG_SUPPORT_VALID);
        return true;
    }
    if (m_set == 15 || m_set == 0)
    {
        dropCache(ALL);
        return false;
    }

    comp_witness_points();
    m_normal = phys_unitize(closest_point(m_set));
    m_point1 -= m_normal * input.geom1->get_geom_radius();
    m_point2 += m_normal * input.geom2->get_geom_radius();
    if (input.cache)
    {
        // jb_mp_s: 0x1012E740 and 0x1012CD30
        save_sep_dir(input, m_normal);
        input.cache->m_flags |= phys_gjk_cache_info::FLAG_SUPPORT_VALID;
        input.cache->m_support_count = 0;
        for (int i = 0; i < 4; ++i)
        {
            if (m_set & (1 << i))
            {
                input.cache->m_verts1[input.cache->m_support_count] = m_a[i];
                input.cache->m_verts2[input.cache->m_support_count] = m_b_loc[i];
                ++input.cache->m_support_count;
            }
        }
    }
    return true;
}

} // namespace qos
