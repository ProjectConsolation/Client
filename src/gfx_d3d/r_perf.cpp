#include "r_perf.h"

#include "rb_backend.h"

#include <qcommon/com_base.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

namespace qos
{

using PerfClock = std::chrono::steady_clock;

constexpr int32_t MIN_PERF_FRAMES = 30, MAX_PERF_FRAMES = 4096;

static std::mutex s_perfLock;
static bool s_isPerfActive;
static size_t s_perfFrames;
static PerfClock::time_point s_perfBefore, s_perfLast;
static std::vector<double> s_perfIntervals, s_perfPresents;
static int32_t s_perfFailures;

// On the render thread.
static void WatchPresent(bool isBefore, bool isShown)
{
    if (isBefore)
    {
        s_perfBefore = PerfClock::now();
        return;
    }
    std::lock_guard lock(s_perfLock);
    if (!s_isPerfActive)
        return;
    const PerfClock::time_point now = PerfClock::now();
    if (!isShown)
    {
        ++s_perfFailures;
        return;
    }
    if (s_perfLast != PerfClock::time_point{})
    {
        s_perfIntervals.push_back(std::chrono::duration<double, std::milli>(now - s_perfLast).count());
        s_perfPresents.push_back(std::chrono::duration<double, std::milli>(now - s_perfBefore).count());
    }
    s_perfLast = now;
    s_isPerfActive = s_perfIntervals.size() < s_perfFrames;
}

static void PrintPerfSummary(const char *name, std::vector<double> times)
{
    std::sort(times.begin(), times.end());
    double sum = 0.0;
    for (const double time : times)
        sum += time;
    const auto at = [&](double part) { return times[std::min((size_t)(part * (double)times.size()), times.size() - 1)]; };
    base::Print(0, "gfxperf: %s mean=%.3f p50=%.3f p95=%.3f p99=%.3f max=%.3f ms\n", name, sum / (double)times.size(), at(0.5), at(0.95),
        at(0.99), times.back());
}

static void ReportPerf()
{
    std::lock_guard lock(s_perfLock);
    s_isPerfActive = false;
    if (s_perfIntervals.empty())
        return base::Print(0, "gfxperf: no frames; use gfxperf start first\n");
    double sum = 0.0;
    for (const double time : s_perfIntervals)
        sum += time;
    base::Print(0, "gfxperf: %i frames, %i failed, %.1f fps\n", (int32_t)s_perfIntervals.size(), s_perfFailures,
        1000.0 * (double)s_perfIntervals.size() / sum);
    PrintPerfSummary("frame", s_perfIntervals);
    PrintPerfSummary("inside Present", s_perfPresents);
    base::Print(0, "gfxperf: com_maxfps=%s r_vsync=%s r_aaSamples=%s\n", base::Dvar_Text("com_maxfps"), base::Dvar_Text("r_vsync"),
        base::Dvar_Text("r_aaSamples"));
}

void R_Perf_f()
{
    const char *const action = base::Command_ArgCount() > 1 ? base::Command_Arg(1) : "report";
    if (!strcmp(action, "report") || !strcmp(action, "stop"))
        return ReportPerf();
    const int32_t frames = base::Command_ArgCount() > 2 ? atoi(base::Command_Arg(2)) : 600;
    if (strcmp(action, "start") || frames < MIN_PERF_FRAMES || frames > MAX_PERF_FRAMES)
        return base::Print(0, "usage: gfxperf start [frames: 30..4096] | stop | report\n");
    std::lock_guard lock(s_perfLock);
    s_perfIntervals.clear();
    s_perfPresents.clear();
    s_perfLast = {};
    s_perfFailures = 0;
    s_perfFrames = (size_t)frames;
    s_isPerfActive = true;
    rb_watchPresent = WatchPresent;
    base::Print(0, "gfxperf: recording up to %i frames; auto-stops, then use gfxperf report\n", frames);
}

} // namespace qos
