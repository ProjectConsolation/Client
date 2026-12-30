#include "gfx_sweep.h"

#include <algorithm>
#include <cmath>

namespace gfx::movie
{

    constexpr double Epsilon = 1e-4;

    struct Segment
    {
        double x0, y0, x1, y1;
        double slope;
        int winding;

        double XAt(double y) const { return x0 + (y - y0) * slope; }
    };

    struct Span
    {
        int left, right;
        double yStart;
    };

    struct Sweeper
    {
        std::vector<Segment> segs;
        FillRule rule;
        std::vector<MeshVertex> &out;

        std::vector<int> active;
        std::vector<double> xa, xb;
        std::vector<Span> open, next;

        Sweeper(FillRule r, std::vector<MeshVertex> &o) : rule(r), out(o) {}

        bool Inside(int winding) const { return rule == FillRule::NonZero ? winding != 0 : (winding & 1) != 0; }

        void EmitTrapezoid(const Span &span, double yEnd)
        {
            const Segment &l = segs[span.left];
            const Segment &r = segs[span.right];
            const double y0 = span.yStart, y1 = yEnd;
            if (y1 - y0 < Epsilon * 0.01)
                return;
            const MeshVertex lt{float(l.XAt(y0)), float(y0)};
            const MeshVertex rt{float(r.XAt(y0)), float(y0)};
            const MeshVertex lb{float(l.XAt(y1)), float(y1)};
            const MeshVertex rb{float(r.XAt(y1)), float(y1)};

            if (rt.x - lt.x > 0.0f)
            {
                out.push_back(lt);
                out.push_back(rt);
                out.push_back(rb);
            }
            if (rb.x - lb.x > 0.0f)
            {
                out.push_back(lt);
                out.push_back(rb);
                out.push_back(lb);
            }
        }

        void EmitBand(double yTop, double yBot)
        {
            const double yMid = 0.5 * (yTop + yBot);
            std::sort(active.begin(), active.end(),
                      [&](int a, int b) { return segs[a].XAt(yMid) < segs[b].XAt(yMid); });

            next.clear();
            int winding = 0;
            int leftSeg = -1;
            for (int idx : active)
            {
                const bool wasInside = Inside(winding);
                winding += segs[idx].winding;
                const bool isInside = Inside(winding);
                if (!wasInside && isInside)
                    leftSeg = idx;
                else if (wasInside && !isInside)
                {

                    Span span{leftSeg, idx, yTop};
                    for (Span &o : open)
                    {
                        if (o.left == leftSeg && o.right == idx)
                        {
                            span.yStart = o.yStart;
                            o.left = -1;
                            break;
                        }
                    }
                    next.push_back(span);
                }
            }
            for (const Span &o : open)
                if (o.left >= 0)
                    EmitTrapezoid(o, yTop);
            open.swap(next);
        }

        void FlushOpen(double y)
        {
            for (const Span &o : open)
                if (o.left >= 0)
                    EmitTrapezoid(o, y);
            open.clear();
        }

        double FirstCrossing(double yTop, double yBot)
        {
            const size_t n = active.size();
            xa.resize(n);
            xb.resize(n);

            std::sort(active.begin(), active.end(), [&](int a, int b) {
                const double ta = segs[a].XAt(yTop), tb = segs[b].XAt(yTop);
                if (std::fabs(ta - tb) > Epsilon)
                    return ta < tb;
                return segs[a].XAt(yBot) < segs[b].XAt(yBot);
            });
            for (size_t i = 0; i < n; i++)
            {
                xa[i] = segs[active[i]].XAt(yTop);
                xb[i] = segs[active[i]].XAt(yBot);
            }

            double first = yBot;
            for (size_t i = 0; i + 1 < n; i++)
            {
                const double dTop = xa[i + 1] - xa[i];
                const double dBot = xb[i + 1] - xb[i];
                if (dBot >= -Epsilon)
                    continue;
                const double t = dTop / (dTop - dBot);
                const double y = yTop + t * (yBot - yTop);
                if (y > yTop + Epsilon && y < first)
                    first = y;
            }
            return first < yBot - Epsilon ? first : yBot;
        }

        void Run()
        {
            std::vector<double> ys;
            ys.reserve(segs.size() * 2);
            for (const Segment &s : segs)
            {
                ys.push_back(s.y0);
                ys.push_back(s.y1);
            }
            std::sort(ys.begin(), ys.end());

            size_t count = 0;
            for (double y : ys)
                if (count == 0 || y - ys[count - 1] > Epsilon)
                    ys[count++] = y;
            ys.resize(count);

            std::vector<int> order(segs.size());
            for (size_t i = 0; i < segs.size(); i++)
                order[i] = int(i);
            std::sort(order.begin(), order.end(), [&](int a, int b) { return segs[a].y0 < segs[b].y0; });

            size_t nextSeg = 0;
            for (size_t k = 0; k + 1 < ys.size(); k++)
            {
                double yTop = ys[k];
                const double yBot = ys[k + 1];
                active.erase(std::remove_if(active.begin(), active.end(),
                                            [&](int i) { return segs[i].y1 <= yTop + Epsilon; }),
                             active.end());
                while (nextSeg < order.size() && segs[order[nextSeg]].y0 <= yTop + Epsilon)
                {
                    if (segs[order[nextSeg]].y1 > yTop + Epsilon)
                        active.push_back(order[nextSeg]);
                    nextSeg++;
                }
                if (active.empty())
                {
                    FlushOpen(yTop);
                    continue;
                }

                while (yTop < yBot - Epsilon)
                {
                    const double yEnd = FirstCrossing(yTop, yBot);
                    EmitBand(yTop, yEnd);
                    yTop = yEnd;
                }
            }
            FlushOpen(ys.empty() ? 0.0 : ys.back());
        }
    };

    bool SweepFill(const std::vector<SweepEdge> &edges, FillRule rule, std::vector<MeshVertex> &out)
    {
        Sweeper sweeper(rule, out);
        sweeper.segs.reserve(edges.size());
        for (const SweepEdge &e : edges)
        {
            if (!std::isfinite(e.x0) || !std::isfinite(e.y0) || !std::isfinite(e.x1) || !std::isfinite(e.y1))
                return false;
            if (std::fabs(e.y1 - e.y0) < Epsilon)
                continue;
            Segment s;
            if (e.y0 < e.y1)
            {
                s = {e.x0, e.y0, e.x1, e.y1, 0.0, +1};
            }
            else
            {
                s = {e.x1, e.y1, e.x0, e.y0, 0.0, -1};
            }
            s.slope = (s.x1 - s.x0) / (s.y1 - s.y0);
            sweeper.segs.push_back(s);
        }
        if (!sweeper.segs.empty())
            sweeper.Run();
        return true;
    }
}
