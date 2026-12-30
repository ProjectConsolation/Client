#include "gfx_tessellate.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <unordered_map>

namespace gfx::movie
{
    constexpr double Pi = 3.14159265358979323846;

    struct DPoint
    {
        double x, y;
    };

    static inline DPoint operator+(DPoint a, DPoint b) { return {a.x + b.x, a.y + b.y}; }
    static inline DPoint operator-(DPoint a, DPoint b) { return {a.x - b.x, a.y - b.y}; }
    static inline DPoint operator*(DPoint a, double s) { return {a.x * s, a.y * s}; }
    static inline double Dot(DPoint a, DPoint b) { return a.x * b.x + a.y * b.y; }
    static inline double Cross(DPoint a, DPoint b) { return a.x * b.y - a.y * b.x; }
    static inline double Length(DPoint a) { return std::sqrt(Dot(a, a)); }
    static inline DPoint Perp(DPoint a) { return {-a.y, a.x}; }
    static inline bool Same(DPoint a, DPoint b) { return std::fabs(a.x - b.x) < 1e-3 && std::fabs(a.y - b.y) < 1e-3; }

    static void FlattenEdge(DPoint start, const PathEdge &e, double tolerance, std::vector<DPoint> &out)
    {
        const DPoint anchor{e.anchorX, e.anchorY};
        if (!e.curve)
        {
            out.push_back(anchor);
            return;
        }
        const DPoint control{e.controlX, e.controlY};

        const DPoint dd = start - control * 2.0 + anchor;
        const double deviation = Length(dd) * 0.25;
        int steps = int(std::ceil(std::sqrt(deviation / tolerance)));
        steps = std::clamp(steps, 1, 64);
        for (int i = 1; i < steps; i++)
        {
            const double t = double(i) / steps;
            const double u = 1.0 - t;
            out.push_back({u * u * start.x + 2 * u * t * control.x + t * t * anchor.x,
                           u * u * start.y + 2 * u * t * control.y + t * t * anchor.y});
        }
        out.push_back(anchor);
    }

    static std::vector<DPoint> FlattenPath(const ShapePath &path, double tolerance)
    {
        std::vector<DPoint> pts;
        pts.reserve(path.edges.size() + 1);
        DPoint cur{path.startX, path.startY};
        pts.push_back(cur);
        for (const PathEdge &e : path.edges)
        {
            FlattenEdge(cur, e, tolerance, pts);
            cur = {e.anchorX, e.anchorY};
        }
        return pts;
    }

    static void AddPolyline(std::vector<SweepEdge> &edges, const std::vector<DPoint> &pts, bool reverse)
    {
        for (size_t i = 0; i + 1 < pts.size(); i++)
        {
            const DPoint a = pts[i], b = pts[i + 1];
            if (reverse)
                edges.push_back({b.x, b.y, a.x, a.y});
            else
                edges.push_back({a.x, a.y, b.x, b.y});
        }
    }

    static void AddPolygon(std::vector<SweepEdge> &edges, const std::vector<DPoint> &poly)
    {
        if (poly.size() < 3)
            return;
        double area = 0.0;
        for (size_t i = 0; i < poly.size(); i++)
            area += Cross(poly[i], poly[(i + 1) % poly.size()]);
        if (std::fabs(area) < 1e-9)
            return;
        const size_t n = poly.size();
        for (size_t i = 0; i < n; i++)
        {
            const DPoint a = area > 0 ? poly[i] : poly[n - 1 - i];
            const DPoint b = area > 0 ? poly[(i + 1) % n] : poly[(2 * n - 2 - i) % n];
            edges.push_back({a.x, a.y, b.x, b.y});
        }
    }

    static double ArcStep(double radius, double tolerance)
    {
        if (radius <= tolerance)
            return Pi / 2;
        const double step = 2.0 * std::acos(1.0 - tolerance / radius);
        return std::clamp(step, 2 * Pi / 128, Pi / 4);
    }

    static void AddArc(std::vector<DPoint> &poly, DPoint center, double radius, double a0, double a1, double tolerance)
    {
        const double step = ArcStep(radius, tolerance);
        const int steps = std::max(1, int(std::ceil(std::fabs(a1 - a0) / step)));
        for (int i = 0; i <= steps; i++)
        {
            const double a = a0 + (a1 - a0) * i / steps;
            poly.push_back({center.x + std::cos(a) * radius, center.y + std::sin(a) * radius});
        }
    }

    static void AddCircle(std::vector<SweepEdge> &edges, DPoint center, double radius, double tolerance)
    {
        std::vector<DPoint> poly;
        AddArc(poly, center, radius, 0.0, 2 * Pi, tolerance);
        poly.pop_back();
        AddPolygon(edges, poly);
    }

    static void AddCap(std::vector<SweepEdge> &edges, DPoint p, DPoint dirOut, double halfWidth, CapStyle cap,
                double tolerance)
    {

        switch (cap)
        {
        case CapStyle::Round:
            AddCircle(edges, p, halfWidth, tolerance);
            break;
        case CapStyle::Square:
        {
            const DPoint n = Perp(dirOut) * halfWidth;
            const DPoint e = dirOut * halfWidth;
            AddPolygon(edges, {p + n, p + n + e, p - n + e, p - n});
            break;
        }
        case CapStyle::None:
        default:
            break;
        }
    }

    static void AddJoin(std::vector<SweepEdge> &edges, DPoint p, DPoint d0, DPoint d1, double halfWidth,
                 const LineStyle &style, double tolerance)
    {
        const double cross = Cross(d0, d1);
        const double dot = Dot(d0, d1);
        if (std::fabs(cross) < 1e-9 && dot > 0)
            return;

        const double side = cross > 0 ? -1.0 : 1.0;
        const DPoint n0 = Perp(d0) * (side * halfWidth);
        const DPoint n1 = Perp(d1) * (side * halfWidth);
        const DPoint a = p + n0, b = p + n1;

        JoinStyle join = style.join;
        if (join == JoinStyle::Miter)
        {

            const double cosHalf = std::sqrt(std::max(0.0, (1.0 + dot) * 0.5));
            if (cosHalf < 1e-6 || 1.0 / cosHalf > std::max(1.0, double(style.miterLimit)))
                join = JoinStyle::Bevel;
            else
            {
                DPoint mid = n0 + n1;
                const double len = Length(mid);
                if (len < 1e-9)
                    join = JoinStyle::Bevel;
                else
                {
                    const DPoint m = p + mid * (halfWidth / (len * cosHalf));
                    AddPolygon(edges, {p, a, m, b});
                    return;
                }
            }
        }
        if (join == JoinStyle::Bevel)
        {
            AddPolygon(edges, {p, a, b});
            return;
        }

        const double a0 = std::atan2(n0.y, n0.x);
        double a1 = std::atan2(n1.y, n1.x);
        while (a1 - a0 > Pi)
            a1 -= 2 * Pi;
        while (a1 - a0 < -Pi)
            a1 += 2 * Pi;
        std::vector<DPoint> poly{p};
        AddArc(poly, p, halfWidth, a0, a1, tolerance);
        AddPolygon(edges, poly);
    }

    static void StrokePolyline(std::vector<SweepEdge> &edges, std::vector<DPoint> pts, const LineStyle &style,
                        double halfWidth, double tolerance)
    {

        size_t count = 0;
        for (const DPoint &p : pts)
            if (count == 0 || !Same(p, pts[count - 1]))
                pts[count++] = p;
        pts.resize(count);
        if (pts.empty())
            return;
        if (pts.size() == 1)
        {

            if (style.startCap == CapStyle::Round)
                AddCircle(edges, pts[0], halfWidth, tolerance);
            else if (style.startCap == CapStyle::Square)
            {
                const DPoint p = pts[0];
                const double h = halfWidth;
                AddPolygon(edges, {{p.x - h, p.y - h}, {p.x + h, p.y - h}, {p.x + h, p.y + h}, {p.x - h, p.y + h}});
            }
            return;
        }
        const bool closed = pts.size() > 2 && Same(pts.front(), pts.back()) && !style.noClose;

        std::vector<DPoint> dirs(pts.size() - 1);
        for (size_t i = 0; i + 1 < pts.size(); i++)
        {
            const DPoint d = pts[i + 1] - pts[i];
            dirs[i] = d * (1.0 / Length(d));
            const DPoint n = Perp(dirs[i]) * halfWidth;
            AddPolygon(edges, {pts[i] + n, pts[i + 1] + n, pts[i + 1] - n, pts[i] - n});
        }
        for (size_t i = 1; i + 1 < pts.size(); i++)
            AddJoin(edges, pts[i], dirs[i - 1], dirs[i], halfWidth, style, tolerance);
        if (closed)
            AddJoin(edges, pts.front(), dirs.back(), dirs.front(), halfWidth, style, tolerance);
        else
        {
            AddCap(edges, pts.front(), dirs.front() * -1.0, halfWidth, style.startCap, tolerance);
            AddCap(edges, pts.back(), dirs.back(), halfWidth, style.endCap, tolerance);
        }
    }

    static int64_t PointKey(DPoint p)
    {
        return (int64_t(std::llround(p.x)) << 32) ^ int64_t(uint32_t(int32_t(std::llround(p.y))));
    }

    static void AddBatch(ShapeMesh &out, std::vector<SweepEdge> &edges, FillRule rule, MeshBatch batch)
    {
        if (!edges.empty() && !SweepFill(edges, rule, batch.triangles))
            out.failedBatches++;
        if (batch.triangles.empty() && batch.lines.empty())
            return;
        for (const MeshVertex &v : batch.triangles)
            out.bounds.Add(v.x, v.y);
        for (const auto &line : batch.lines)
            for (const MeshVertex &v : line)
                out.bounds.Add(v.x, v.y);
        out.batches.push_back(std::move(batch));
    }

    static void AddStroke(std::vector<SweepEdge> &edges, MeshBatch &batch, const std::vector<DPoint> &polyline,
                          const LineStyle &style, float tolerance)
    {
        if (polyline.empty())
            return;
        std::vector<MeshVertex> &line = batch.lines.emplace_back();
        for (const DPoint &p : polyline)
            line.push_back({float(p.x), float(p.y)});
        if (style.width)
            StrokePolyline(edges, polyline, style, style.width * 0.5, tolerance);
    }

    template <typename T> static T Lerp(T a, T b, float t) { return T(a + (b - a) * t); }

    static Rgba LerpColor(Rgba a, Rgba b, float t)
    {
        auto ch = [t](uint8_t x, uint8_t y) { return uint8_t(std::lround(x + (float(y) - float(x)) * t)); };
        return {ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b), ch(a.a, b.a)};
    }

    static FillStyle LerpFill(const FillStyle &a, const FillStyle &b, float t)
    {
        FillStyle f = a;
        f.color = LerpColor(a.color, b.color, t);
        f.matrix.a = Lerp(a.matrix.a, b.matrix.a, t);
        f.matrix.b = Lerp(a.matrix.b, b.matrix.b, t);
        f.matrix.c = Lerp(a.matrix.c, b.matrix.c, t);
        f.matrix.d = Lerp(a.matrix.d, b.matrix.d, t);
        f.matrix.tx = Lerp(a.matrix.tx, b.matrix.tx, t);
        f.matrix.ty = Lerp(a.matrix.ty, b.matrix.ty, t);
        f.gradient.focalPoint = Lerp(a.gradient.focalPoint, b.gradient.focalPoint, t);
        for (size_t i = 0; i < f.gradient.records.size() && i < b.gradient.records.size(); i++)
        {
            f.gradient.records[i].ratio = uint8_t(
                std::lround(Lerp(float(a.gradient.records[i].ratio), float(b.gradient.records[i].ratio), t)));
            f.gradient.records[i].color = LerpColor(a.gradient.records[i].color, b.gradient.records[i].color, t);
        }
        return f;
    }

    void TessellatePaths(const std::vector<FillStyle> &fills, const std::vector<LineStyle> &lines,
                         const std::vector<ShapePath> &paths, FillRule rule, float tolerance, ShapeMesh &out)
    {
        std::vector<std::vector<DPoint>> flat(paths.size());
        for (size_t i = 0; i < paths.size(); i++)
            flat[i] = FlattenPath(paths[i], tolerance);

        std::set<int> groups;
        for (const ShapePath &p : paths)
            groups.insert(p.group);

        std::vector<SweepEdge> edges;
        for (int group : groups)
        {

            std::set<int> fillIds;
            for (const ShapePath &p : paths)
                if (p.group == group && p.fill0 != p.fill1)
                {
                    if (p.fill0 >= 0)
                        fillIds.insert(p.fill0);
                    if (p.fill1 >= 0)
                        fillIds.insert(p.fill1);
                }
            for (int fillId : fillIds)
            {
                if (fillId >= int(fills.size()))
                {
                    out.missingStyles++;
                    continue;
                }
                edges.clear();
                std::unordered_map<int64_t, int> balance;
                for (size_t i = 0; i < paths.size(); i++)
                {
                    const ShapePath &p = paths[i];
                    if (p.group != group || p.fill0 == p.fill1)
                        continue;
                    const bool forward = p.fill1 == fillId;
                    const bool backward = p.fill0 == fillId;
                    if (!forward && !backward)
                        continue;
                    AddPolyline(edges, flat[i], backward);
                    const int64_t first = PointKey(flat[i].front()), last = PointKey(flat[i].back());
                    balance[forward ? first : last]++;
                    balance[forward ? last : first]--;
                }
                for (const auto &kv : balance)
                    if (kv.second != 0)
                    {
                        out.openContours++;
                        break;
                    }
                MeshBatch batch;
                batch.fill = fills[fillId];
                batch.styleIndex = fillId;
                AddBatch(out, edges, rule, std::move(batch));
            }

            std::set<int> lineIds;
            for (const ShapePath &p : paths)
                if (p.group == group && p.line >= 0)
                    lineIds.insert(p.line);
            for (int lineId : lineIds)
            {
                if (lineId >= int(lines.size()))
                {
                    out.missingStyles++;
                    continue;
                }
                const LineStyle &style = lines[lineId];

                MeshBatch batch;
                batch.stroke = true;
                batch.styleIndex = lineId;
                batch.strokeWidth = style.width;
                if (style.hasFill)
                    batch.fill = style.fill;
                else
                    batch.fill.color = style.color;
                edges.clear();
                std::vector<DPoint> polyline;
                for (size_t i = 0; i < paths.size(); i++)
                {
                    const ShapePath &p = paths[i];
                    if (p.group != group || p.line != lineId)
                        continue;

                    if (!polyline.empty() && Same(polyline.back(), flat[i].front()))
                        polyline.insert(polyline.end(), flat[i].begin() + 1, flat[i].end());
                    else
                    {
                        AddStroke(edges, batch, polyline, style, tolerance);
                        polyline = flat[i];
                    }
                }
                AddStroke(edges, batch, polyline, style, tolerance);
                AddBatch(out, edges, FillRule::NonZero, std::move(batch));
            }
        }
    }

    void TessellateShape(const ShapeDef &shape, float tolerance, ShapeMesh &out)
    {
        TessellatePaths(shape.fillStyles, shape.lineStyles, shape.paths,
                        shape.usesFillWindingRule ? FillRule::NonZero : FillRule::EvenOdd, tolerance, out);
    }

    void InterpolateMorph(const MorphShapeDef &morph, float t, std::vector<FillStyle> &fills,
                          std::vector<LineStyle> &lines, std::vector<ShapePath> &paths)
    {
        fills.clear();
        lines.clear();
        paths.clear();
        for (size_t i = 0; i < morph.startFills.size(); i++)
            fills.push_back(LerpFill(morph.startFills[i], morph.endFills[i], t));
        for (size_t i = 0; i < morph.startLines.size(); i++)
        {
            const LineStyle &a = morph.startLines[i];
            const LineStyle &b = morph.endLines[i];
            LineStyle l = a;
            l.width = uint16_t(std::lround(Lerp(float(a.width), float(b.width), t)));
            l.color = LerpColor(a.color, b.color, t);
            if (a.hasFill)
                l.fill = LerpFill(a.fill, b.fill, t);
            lines.push_back(l);
        }

        struct EndEdge
        {
            DPoint start;
            PathEdge edge;
        };
        std::vector<EndEdge> endEdges;
        for (const ShapePath &p : morph.endPaths)
        {
            DPoint cur{p.startX, p.startY};
            for (const PathEdge &e : p.edges)
            {
                endEdges.push_back({cur, e});
                cur = {e.anchorX, e.anchorY};
            }
        }

        size_t k = 0;
        for (const ShapePath &sp : morph.startPaths)
        {
            ShapePath p = sp;
            p.edges.clear();
            DPoint cur{sp.startX, sp.startY};
            for (size_t i = 0; i < sp.edges.size(); i++)
            {
                const PathEdge &a = sp.edges[i];
                EndEdge b{cur, a};
                if (k < endEdges.size())
                    b = endEdges[k];
                k++;
                if (i == 0)
                {
                    p.startX = Lerp(sp.startX, float(b.start.x), t);
                    p.startY = Lerp(sp.startY, float(b.start.y), t);
                }

                auto control = [](DPoint start, const PathEdge &e) {
                    return e.curve ? DPoint{e.controlX, e.controlY}
                                   : DPoint{(start.x + e.anchorX) * 0.5, (start.y + e.anchorY) * 0.5};
                };
                PathEdge e;
                e.curve = a.curve || b.edge.curve;
                const DPoint ca = control(cur, a), cb = control(b.start, b.edge);
                e.controlX = float(Lerp(ca.x, cb.x, t));
                e.controlY = float(Lerp(ca.y, cb.y, t));
                e.anchorX = Lerp(a.anchorX, b.edge.anchorX, t);
                e.anchorY = Lerp(a.anchorY, b.edge.anchorY, t);
                p.edges.push_back(e);
                cur = {a.anchorX, a.anchorY};
            }
            paths.push_back(std::move(p));
        }
    }

    void TessellateMorphShape(const MorphShapeDef &morph, float ratio, float tolerance, ShapeMesh &out)
    {
        std::vector<FillStyle> fills;
        std::vector<LineStyle> lines;
        std::vector<ShapePath> paths;
        InterpolateMorph(morph, std::clamp(ratio, 0.0f, 1.0f), fills, lines, paths);
        TessellatePaths(fills, lines, paths, FillRule::EvenOdd, tolerance, out);
    }

    void TessellateGlyph(const FontGlyph &glyph, float tolerance, std::vector<MeshVertex> &out)
    {
        std::vector<SweepEdge> edges;
        for (const ShapePath &p : glyph.paths)
        {
            if (p.fill0 < 0 && p.fill1 < 0)
                continue;
            if (p.fill0 == p.fill1)
                continue;
            AddPolyline(edges, FlattenPath(p, tolerance), false);
        }
        SweepFill(edges, FillRule::EvenOdd, out);
    }
}
