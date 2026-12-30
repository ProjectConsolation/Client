#include "phys_geom.h"

#include <utility>
#include <vector>

// Picks the points that make most of a hull's volume, one at a time.

namespace qos
{

constexpr float HULL_INSIDE_EPS = 0.034000002f;

struct hull_triangle
{
    phys_vec3 n;
    int v[3];
};

struct hull_builder
{
    const phys_vec3 *points;
    std::vector<int> outside;
    std::vector<hull_triangle> triangles; // that points may still be outside of
    std::vector<std::pair<int, int>> edges;
    std::vector<int> result;

    float distance(const hull_triangle &t, int p) const { return phys_dot(t.n, points[p] - points[t.v[0]]); }

    // Index in outside.
    int support(const phys_vec3 &dir) const
    {
        int best = -1;
        float bestDot = -1000000.0f;
        for (size_t i = 0; i < outside.size(); ++i)
        {
            const float d = phys_dot(points[outside[i]], dir);
            if (d > bestDot)
            {
                bestDot = d;
                best = (int)i;
            }
        }
        return best;
    }

    // jb_mp_s: 0x1011B0E0
    void add_triangle(int v0, int v1, int v2)
    {
        const phys_vec3 n = phys_cross(points[v1] - points[v0], points[v2] - points[v0]);
        triangles.push_back({phys_unitize(n), {v0, v1, v2}});
    }

    void take(int i)
    {
        result.push_back(outside[i]);
        outside[i] = outside.back();
        outside.pop_back();
    }

    // An edge that two removed triangles share is inside of the hole.
    // jb_mp_s: 0x1011B040
    void add_edge(int a, int b)
    {
        for (std::pair<int, int> &edge : edges)
        {
            if ((edge.first == a && edge.second == b) || (edge.first == b && edge.second == a))
            {
                edge = edges.back();
                edges.pop_back();
                return;
            }
        }
        edges.emplace_back(a, b);
    }

    // jb_mp_s: 0x1011C060
    float expansion_volume(int p) const
    {
        float volume = 0.0f;
        for (const hull_triangle &t : triangles)
        {
            if (distance(t, p) <= HULL_INSIDE_EPS)
                continue;
            const phys_vec3 &base = points[t.v[2]];
            const phys_vec3 n = phys_cross(points[t.v[0]] - base, points[t.v[1]] - base);
            volume += std::fabs(phys_dot(points[p] - base, n)) / 6.0f;
        }
        return volume;
    }

    bool find_first_triangle();
    void expand(int p);
    void remove_inside();
};

// The largest triangle of the points farthest in 20 directions.
// jb_mp_s: 0x1011B2C0
bool hull_builder::find_first_triangle()
{
    static const phys_vec3 DIRECTIONS[20] = {
        {-0.492033988f, 0.442997009f, -0.749436975f},   {-0.406639993f, -0.549703002f, 0.729705989f},
        {0.893841982f, 0.346590996f, -0.284464985f},    {0.835482001f, -0.546899974f, 0.0535690002f},
        {-0.554940999f, 0.222433999f, 0.801600993f},    {0.114037998f, -0.865253985f, -0.488191992f},
        {0.666788995f, -0.315591991f, -0.675125003f},   {-0.54450798f, -0.837041974f, -0.0535899997f},
        {-0.116870001f, -0.272098005f, -0.955146015f},  {0.870209992f, 0.108372003f, 0.48061499f},
        {0.336306989f, 0.431757003f, -0.836948991f},    {0.201212004f, -0.930545986f, 0.305938989f},
        {-0.288612992f, 0.866959989f, 0.406302989f},    {-0.0117790001f, 0.939428985f, -0.342539996f},
        {0.207960993f, 0.404906005f, 0.890394986f},     {-0.792182982f, -0.272022992f, -0.546305001f},
        {0.351283014f, -0.370797992f, 0.859713972f},    {0.523370981f, 0.821627975f, 0.225856006f},
        {-0.95746702f, -0.172050998f, 0.231636003f},    {-0.83546102f, 0.546931982f, -0.0535839982f},
    };
    int extreme[20];
    for (int i = 0; i < 20; ++i)
    {
        extreme[i] = support(DIRECTIONS[i]);
        if (extreme[i] < 0)
            return false;
    }
    int best[3] = {-1, -1, -1};
    float bestArea = 0.0f;
    for (int i = 0; i < 18; ++i)
    {
        const phys_vec3 &p = points[outside[extreme[i]]];
        for (int j = i + 1; j < 19; ++j)
        {
            const phys_vec3 e = points[outside[extreme[j]]] - p;
            for (int k = j + 1; k < 20; ++k)
            {
                const float area = phys_abs_squared(phys_cross(e, points[outside[extreme[k]]] - p));
                if (area > bestArea)
                {
                    bestArea = area;
                    best[0] = extreme[i];
                    best[1] = extreme[j];
                    best[2] = extreme[k];
                }
            }
        }
    }
    if (best[0] < 0)
        return false; // SUQOS: DEVIATION - all points on a line; the DLL goes on with garbage

    // From the back, so that taking one does not move the others.
    if (best[0] < best[1])
        std::swap(best[0], best[1]);
    if (best[1] < best[2])
        std::swap(best[1], best[2]);
    if (best[0] < best[1])
        std::swap(best[0], best[1]);
    for (int i : best)
        take(i);
    return true;
}

// jb_mp_s: 0x1011C300
void hull_builder::expand(int p)
{
    edges.clear();
    for (size_t i = 0; i < triangles.size();)
    {
        const hull_triangle t = triangles[i];
        if (distance(t, p) <= HULL_INSIDE_EPS)
        {
            ++i;
            continue;
        }
        add_edge(t.v[0], t.v[1]);
        add_edge(t.v[1], t.v[2]);
        add_edge(t.v[2], t.v[0]);
        triangles[i] = triangles.back();
        triangles.pop_back();
    }
    for (const std::pair<int, int> &edge : edges)
        add_triangle(p, edge.first, edge.second);
}

// jb_mp_s: 0x1011C450
void hull_builder::remove_inside()
{
    for (size_t i = 0; i < outside.size();)
    {
        bool inside = true;
        for (size_t t = 0; t < triangles.size() && inside; ++t)
            inside = distance(triangles[t], outside[i]) <= HULL_INSIDE_EPS;
        if (inside)
        {
            outside[i] = outside.back();
            outside.pop_back();
        }
        else
            ++i;
    }
}

// jb_mp_s: 0x1011C580
int phys_reduce_hull_points(phys_vec3 *points, int count, float eps, int maxCount)
{
    if (count <= 3)
        return count;
    hull_builder hull;
    hull.points = points;
    for (int i = 0; i < count; ++i)
        hull.outside.push_back(i);
    if (!hull.find_first_triangle())
        return count < maxCount ? count : maxCount;
    hull.add_triangle(hull.result[0], hull.result[1], hull.result[2]);
    hull.add_triangle(hull.result[1], hull.result[0], hull.result[2]);

    float totalVolume = 0.0f;
    while ((int)hull.result.size() < maxCount && !hull.outside.empty())
    {
        int best = -1;
        float bestVolume = 0.0f;
        for (size_t i = 0; i < hull.triangles.size();)
        {
            const int p = hull.support(hull.triangles[i].n);
            if (p < 0 || hull.distance(hull.triangles[i], hull.outside[p]) <= HULL_INSIDE_EPS)
            {
                hull.triangles[i] = hull.triangles.back(); // final: nothing is outside of it
                hull.triangles.pop_back();
                continue;
            }
            const float volume = hull.expansion_volume(hull.outside[p]);
            if (volume > bestVolume)
            {
                bestVolume = volume;
                best = p;
            }
            ++i;
        }
        if (best < 0)
            break;
        const float gain = totalVolume <= 0.00009999999747378752 ? 100000.0f : bestVolume / totalVolume;
        if (eps > gain)
            break;
        totalVolume += bestVolume;
        hull.expand(hull.outside[best]);
        hull.take(best);
        hull.remove_inside();
    }

    std::vector<phys_vec3> result;
    for (int i : hull.result)
        result.push_back(points[i]);
    for (size_t i = 0; i < result.size(); ++i)
        points[i] = result[i];
    return (int)result.size();
}

} // namespace qos
