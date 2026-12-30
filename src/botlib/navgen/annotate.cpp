#include "botlib/navgen/internal.h"

#include <Windows.h>
#include "botlib/navgen/navgen.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace qos::bots::navgen
{
    struct WallProbe
    {
        static constexpr float reachUnits      = waypoints::wallReachUnit * waypoints::wallReachOpen;
        static constexpr float shareUnits      = 96.0f;
        static constexpr float backUnits       = 48.0f;
        static constexpr int   penetrateType   = 3;
        static constexpr float depthScale      = 2.0f;
        static constexpr float fenceSightUnits = 500.0f;
    };

    struct AreaBuild
    {
        static constexpr float radiusStart  = 128.0f;
        static constexpr float radiusGrowth = 1.25f;
        static constexpr float riseMax      = 48.0f;
        static constexpr int   target       = 2048;
        static constexpr int   attempts     = 10;
    };

    static constexpr unsigned short noArea = 0xFFFF;
    static constexpr float fullTurnRad = 6.2831853f;

    struct WallbangPairing
    {
        static constexpr float pairUnits      = 700.0f;
        static constexpr float riseUnits      = 160.0f;
        static constexpr float chestRise      = 40.0f;
        static constexpr int   drawnShareByte = 253;
    };

    struct AnnotationHeader
    {
        char magic[4];
        int revision;
        int graphRevision;
        unsigned int graphStamp;
        int nodeCount;
        int areaCount;
    };

    struct AnnotationData
    {
        std::vector<waypoints::NodeWalls> walls;
        std::vector<unsigned short> nodeAreas;
        std::vector<waypoints::AreaInfo> areas;
        std::vector<unsigned char> vis;
        std::vector<waypoints::AreaWallbang> wallbangs;
    };

    static float SightReachFraction(const float* from, const float* to)
    {
        trace_t trace = {};
        const Bounds bounds = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
        ++traceCount;
        BotTrace(&trace, from, to, &bounds, MASK_BOT_SIGHT_GLASS);
        float fraction = trace.fraction;
        if (trace.startsolid != 0)
        {
            fraction = 0.0f;
        }
        return fraction;
    }

    static bool AreaSight(const float* from, const float* to)
    {
        traceCount += 1;
        if (G_LocationalTracePassed(from, to, ENTITYNUM_NONE, ENTITYNUM_NONE, MASK_BOT_SIGHT_GLASS, nullptr) == 0)
        {
            return false;
        }
        const float dx = to[0] - from[0];
        const float dy = to[1] - from[1];
        const float dz = to[2] - from[2];
        if (dx * dx + dy * dy + dz * dz < WallProbe::fenceSightUnits * WallProbe::fenceSightUnits)
        {
            return true;
        }
        traceCount += 1;
        return G_LocationalTracePassed(from, to, ENTITYNUM_NONE, ENTITYNUM_NONE, CONTENTS_MISSILECLIP, nullptr) != 0;
    }

    static void ProbeWallLevel(const float* eye, unsigned char* reach, unsigned char* share)
    {
        for (int direction = 0; direction < waypoints::wallDirections; ++direction)
        {
            const float yaw = fullTurnRad * static_cast<float>(direction) / static_cast<float>(waypoints::wallDirections);
            const float dirX = std::cos(yaw);
            const float dirY = std::sin(yaw);
            const float end[3] = { eye[0] + dirX * WallProbe::reachUnits, eye[1] + dirY * WallProbe::reachUnits, eye[2] };
            const float fraction = SightReachFraction(eye, end);
            if (fraction >= 1.0f)
            {
                reach[direction] = waypoints::wallReachOpen;
                share[direction] = waypoints::wallShareFull;
                continue;
            }
            const float units = fraction * WallProbe::reachUnits;
            int reachSteps = static_cast<int>(units / waypoints::wallReachUnit);
            if (reachSteps > waypoints::wallReachOpen - 1)
            {
                reachSteps = waypoints::wallReachOpen - 1;
            }
            reach[direction] = static_cast<unsigned char>(reachSteps);
            if (units > WallProbe::shareUnits)
            {
                share[direction] = waypoints::wallShareFull;
                continue;
            }
            const float beyond[3] = { eye[0] + dirX * (units + WallProbe::backUnits), eye[1] + dirY * (units + WallProbe::backUnits), eye[2] };
            float passed = PenetrationShare(beyond, eye, WallProbe::penetrateType, WallProbe::depthScale);
            if (passed < 0.0f)
            {
                passed = 0.0f;
            }
            if (passed > 1.0f)
            {
                passed = 1.0f;
            }
            share[direction] = static_cast<unsigned char>(passed * static_cast<float>(waypoints::wallShareFull - 1) + 0.5f);
        }
    }

    static void ProbeWalls(int node, waypoints::NodeWalls* out)
    {
        const float* origin = waypoints::Origin(node);
        const float standEye[3] = { origin[0], origin[1], origin[2] + waypoints::standEyeRise };
        const float crouchEye[3] = { origin[0], origin[1], origin[2] + waypoints::crouchEyeRise };
        ProbeWallLevel(standEye, out->standReach, out->standShare);
        ProbeWallLevel(crouchEye, out->crouchReach, out->crouchShare);
    }

    static float Distance2Of(const float* a, const float* b)
    {
        const float dx = b[0] - a[0];
        const float dy = b[1] - a[1];
        return std::sqrt(dx * dx + dy * dy);
    }

    static float DistanceSq3Of(const float* a, const float* b)
    {
        const float dx = b[0] - a[0];
        const float dy = b[1] - a[1];
        const float dz = b[2] - a[2];
        return dx * dx + dy * dy + dz * dz;
    }

    static bool GrowAreas(float radius, std::vector<unsigned short>& nodeAreas, std::vector<waypoints::AreaInfo>& areas)
    {
        const int count = waypoints::Count();
        nodeAreas.assign(count, noArea);
        areas.clear();
        std::vector<int> frontier;
        frontier.reserve(1024);
        for (int seed = 0; seed < count; ++seed)
        {
            if (nodeAreas[seed] != noArea || waypoints::ChildCount(seed) == 0)
            {
                continue;
            }
            if (static_cast<int>(areas.size()) >= waypoints::maxAreas)
            {
                return false;
            }
            const unsigned short area = static_cast<unsigned short>(areas.size());
            const float* seedOrigin = waypoints::Origin(seed);
            frontier.clear();
            frontier.push_back(seed);
            nodeAreas[seed] = area;
            for (std::size_t head = 0; head < frontier.size(); ++head)
            {
                const int node = frontier[head];
                for (int c = 0; c < waypoints::ChildCount(node); ++c)
                {
                    const int child = waypoints::ChildAt(node, c);
                    if (nodeAreas[child] != noArea || waypoints::ChildCount(child) == 0)
                    {
                        continue;
                    }
                    if (waypoints::KindOf(node, child) != waypoints::LinkWalk)
                    {
                        continue;
                    }
                    const float* childOrigin = waypoints::Origin(child);
                    if (Distance2Of(seedOrigin, childOrigin) > radius || std::fabs(childOrigin[2] - seedOrigin[2]) > AreaBuild::riseMax)
                    {
                        continue;
                    }
                    nodeAreas[child] = area;
                    frontier.push_back(child);
                }
            }
            waypoints::AreaInfo info = {};
            info.node = seed;
            info.farNode = seed;
            info.memberCount = static_cast<int>(frontier.size());
            areas.push_back(info);
        }
        return static_cast<int>(areas.size()) <= AreaBuild::target;
    }

    static void PickAreaSamples(const std::vector<unsigned short>& nodeAreas, std::vector<waypoints::AreaInfo>& areas)
    {
        const int count = waypoints::Count();
        const int areaCount = static_cast<int>(areas.size());
        std::vector<float> sums(static_cast<std::size_t>(areaCount) * 3, 0.0f);
        for (int n = 0; n < count; ++n)
        {
            const int area = nodeAreas[n];
            if (area >= areaCount)
            {
                continue;
            }
            const float* origin = waypoints::Origin(n);
            for (int k = 0; k < 3; ++k)
            {
                sums[area * 3 + k] += origin[k];
            }
        }
        std::vector<float> bestSq(areaCount, 1.0e30f);
        for (int n = 0; n < count; ++n)
        {
            const int area = nodeAreas[n];
            if (area >= areaCount)
            {
                continue;
            }
            const float members = static_cast<float>(areas[area].memberCount);
            const float mean[3] = { sums[area * 3] / members, sums[area * 3 + 1] / members, sums[area * 3 + 2] / members };
            const float distanceSq = DistanceSq3Of(mean, waypoints::Origin(n));
            if (distanceSq < bestSq[area])
            {
                bestSq[area] = distanceSq;
                areas[area].node = n;
            }
        }
        std::vector<float> farSq(areaCount, -1.0f);
        for (int n = 0; n < count; ++n)
        {
            const int area = nodeAreas[n];
            if (area >= areaCount)
            {
                continue;
            }
            const float distanceSq = DistanceSq3Of(waypoints::Origin(areas[area].node), waypoints::Origin(n));
            if (distanceSq > farSq[area])
            {
                farSq[area] = distanceSq;
                areas[area].farNode = n;
            }
        }
    }

    static void EyeOf(int node, float out[3])
    {
        const float* origin = waypoints::Origin(node);
        out[0] = origin[0];
        out[1] = origin[1];
        out[2] = origin[2] + waypoints::standEyeRise;
    }

    static bool AreasInSight(const std::vector<waypoints::AreaInfo>& areas, const std::vector<float>& eyes, int a, int b)
    {
        if (AreaSight(&eyes[a * 6], &eyes[b * 6]))
        {
            return true;
        }
        if (areas[a].farNode == areas[a].node && areas[b].farNode == areas[b].node)
        {
            return false;
        }
        return AreaSight(&eyes[a * 6 + 3], &eyes[b * 6 + 3]);
    }

    static void ProbeWallbangRow(int a, const std::vector<waypoints::AreaInfo>& areas,
                                 std::vector<waypoints::AreaWallbang>& out, int* probed)
    {
        const int areaCount = static_cast<int>(areas.size());
        const float pairSq = WallbangPairing::pairUnits * WallbangPairing::pairUnits;
        float eyeA[3];
        EyeOf(areas[a].node, eyeA);
        const float feetZ = waypoints::Origin(areas[a].node)[2];
        for (int b = a + 1; b < areaCount && static_cast<int>(out.size()) < waypoints::maxWallbangPairs; ++b)
        {
            const float* originB = waypoints::Origin(areas[b].node);
            if (std::fabs(originB[2] - feetZ) > WallbangPairing::riseUnits)
            {
                continue;
            }
            const float dx = originB[0] - eyeA[0];
            const float dy = originB[1] - eyeA[1];
            if (dx * dx + dy * dy > pairSq || waypoints::AreasSee(a, b))
            {
                continue;
            }
            const float chestB[3] = { originB[0], originB[1], originB[2] + WallbangPairing::chestRise };
            ++*probed;
            const int shareByte = static_cast<int>(PenetrationShare(eyeA, chestB, WallProbe::penetrateType, WallProbe::depthScale)
                * static_cast<float>(waypoints::wallShareFull) + 0.5f);
            if (shareByte <= 0 || shareByte >= WallbangPairing::drawnShareByte)
            {
                continue;
            }
            waypoints::AreaWallbang pair = {};
            pair.low = static_cast<unsigned short>(a);
            pair.high = static_cast<unsigned short>(b);
            pair.share = static_cast<unsigned char>(shareByte);
            if (shareByte > waypoints::wallShareFull)
            {
                pair.share = static_cast<unsigned char>(waypoints::wallShareFull);
            }
            out.push_back(pair);
        }
    }

    static void ReportTenth(const char* what, int done, int total, int* reportedTenth)
    {
        const int tenth = static_cast<int>((static_cast<long long>(done) * 10) / total);
        if (tenth > *reportedTenth)
        {
            *reportedTenth = tenth;
            Report("navgen: %s %d%%, %d traces...\n", what, tenth * 10, traceCount);
        }
    }

    static int BuildWallbangs(const std::vector<waypoints::AreaInfo>& areas, std::vector<waypoints::AreaWallbang>& out)
    {
        out.clear();
        const int areaCount = static_cast<int>(areas.size());
        int probed = 0;
        int reportedTenth = 0;
        for (int a = 0; a < areaCount && static_cast<int>(out.size()) < waypoints::maxWallbangPairs; ++a)
        {
            ProbeWallbangRow(a, areas, out, &probed);
            ReportTenth("wallbangs", a + 1, areaCount, &reportedTenth);
        }
        return probed;
    }

    static bool InstallSolidWallbangs(std::vector<waypoints::AreaWallbang>& pairs)
    {
        std::size_t kept = 0;
        for (std::size_t k = 0; k < pairs.size(); ++k)
        {
            if (pairs[k].share < WallbangPairing::drawnShareByte)
            {
                pairs[kept] = pairs[k];
                ++kept;
            }
        }
        pairs.resize(kept);
        return waypoints::InstallWallbangs(pairs.data(), static_cast<int>(pairs.size()));
    }

    static void FileNameForAnnotations(const char* mapName, char* out, int outSize)
    {
        _snprintf_s(out, outSize, _TRUNCATE, "waypoints_%s.kwv", mapName);
    }

    static void SaveAnnotations(const char* mapName, const AnnotationData& data)
    {
        char fileName[96];
        FileNameForAnnotations(mapName, fileName, sizeof(fileName));
        char savePath[MAX_PATH * 2];
        if (!TryGetWaypointsPath(mapName, fileName, savePath, sizeof(savePath)))
        {
            Report("navgen: no Bots\\Waypoints folder for %s\n", fileName);
            return;
        }
        FILE* file = nullptr;
        if (fopen_s(&file, savePath, "wb") != 0 || !file)
        {
            Report("navgen: cannot open %s for writing\n", savePath);
            return;
        }
        AnnotationHeader header = {};
        header.magic[0] = 'K';
        header.magic[1] = 'W';
        header.magic[2] = 'V';
        header.magic[3] = '1';
        header.revision = annotationRevision;
        header.graphRevision = LoadedRevision();
        header.graphStamp = static_cast<unsigned int>(LoadedStamp());
        header.nodeCount = static_cast<int>(data.walls.size());
        header.areaCount = static_cast<int>(data.areas.size());
        std::fwrite(&header, sizeof(header), 1, file);
        std::fwrite(data.walls.data(), sizeof(waypoints::NodeWalls), data.walls.size(), file);
        std::fwrite(data.nodeAreas.data(), sizeof(unsigned short), data.nodeAreas.size(), file);
        if (!data.areas.empty())
        {
            std::fwrite(data.areas.data(), sizeof(waypoints::AreaInfo), data.areas.size(), file);
            std::fwrite(data.vis.data(), 1, data.vis.size(), file);
        }
        const int wallbangCount = static_cast<int>(data.wallbangs.size());
        std::fwrite(&wallbangCount, sizeof(wallbangCount), 1, file);
        if (wallbangCount > 0)
        {
            std::fwrite(data.wallbangs.data(), sizeof(waypoints::AreaWallbang), data.wallbangs.size(), file);
        }
        std::fclose(file);
        Report("navgen: saved %s (%d nodes, %d areas, %d wallbang pairs)\n", savePath, header.nodeCount, header.areaCount,
               wallbangCount);
    }

    bool TryLoadAnnotations(const char* mapName)
    {
        waypoints::ClearAnnotations();
        if (!mapName || !*mapName || !waypoints::IsLoaded() || LoadedStamp() == 0)
        {
            return false;
        }
        char fileName[96];
        FileNameForAnnotations(mapName, fileName, sizeof(fileName));
        char loadPath[MAX_PATH * 2];
        if (!TryGetWaypointsPath(mapName, fileName, loadPath, sizeof(loadPath)))
        {
            return false;
        }
        FILE* file = nullptr;
        if (fopen_s(&file, loadPath, "rb") != 0 || !file)
        {
            return false;
        }

        AnnotationHeader header = {};
        const bool hasHeader = std::fread(&header, sizeof(header), 1, file) == 1;
        const bool isKnownRevision = header.revision == annotationRevision || header.revision == annotationRevisionNoWallbangs;
        const bool isMatch = hasHeader && std::memcmp(header.magic, "KWV1", 4) == 0 && isKnownRevision
            && header.graphRevision == LoadedRevision() && header.graphStamp == static_cast<unsigned int>(LoadedStamp())
            && header.nodeCount == waypoints::Count() && header.areaCount >= 0 && header.areaCount <= waypoints::maxAreas;
        if (!isMatch)
        {
            std::fclose(file);
            Report("navgen: %s does not match the graph in use, rebuilding it\n", fileName);
            return false;
        }

        AnnotationData data;
        data.walls.resize(header.nodeCount);
        data.nodeAreas.resize(header.nodeCount);
        data.areas.resize(header.areaCount);
        data.vis.resize(waypoints::AreaVisBytes(header.areaCount));
        bool isRead = std::fread(data.walls.data(), sizeof(waypoints::NodeWalls), data.walls.size(), file) == data.walls.size()
            && std::fread(data.nodeAreas.data(), sizeof(unsigned short), data.nodeAreas.size(), file) == data.nodeAreas.size();
        if (isRead && header.areaCount > 0)
        {
            isRead = std::fread(data.areas.data(), sizeof(waypoints::AreaInfo), data.areas.size(), file) == data.areas.size()
                && std::fread(data.vis.data(), 1, data.vis.size(), file) == data.vis.size();
        }
        const bool hasWallbangs = header.revision == annotationRevision;
        if (isRead && hasWallbangs)
        {
            int wallbangCount = 0;
            isRead = std::fread(&wallbangCount, sizeof(wallbangCount), 1, file) == 1 && wallbangCount >= 0
                && wallbangCount <= waypoints::maxWallbangPairs;
            if (isRead)
            {
                data.wallbangs.resize(wallbangCount);
                isRead = std::fread(data.wallbangs.data(), sizeof(waypoints::AreaWallbang), data.wallbangs.size(), file)
                    == data.wallbangs.size();
            }
        }
        std::fclose(file);
        if (!isRead)
        {
            Report("navgen: %s is cut short, rebuilding it\n", fileName);
            return false;
        }
        for (const waypoints::AreaInfo& info : data.areas)
        {
            if (info.node < 0 || info.node >= header.nodeCount || info.farNode < 0 || info.farNode >= header.nodeCount)
            {
                Report("navgen: %s names a node outside the graph, rebuilding it\n", fileName);
                return false;
            }
        }
        if (!waypoints::InstallAnnotations(data.walls.data(), data.nodeAreas.data(), header.nodeCount, data.areas.data(),
                                           header.areaCount, data.vis.data()))
        {
            return false;
        }

        if (!hasWallbangs)
        {
            const int startMs = NowMs();
            const int startTraces = traceCount;
            const int probed = BuildWallbangs(data.areas, data.wallbangs);
            waypoints::InstallWallbangs(data.wallbangs.data(), static_cast<int>(data.wallbangs.size()));
            SaveAnnotations(mapName, data);
            Report("navgen: %s had no wallbang table: %d pairs probed, %d kept, %d ms, %d traces\n", fileName, probed,
                   static_cast<int>(data.wallbangs.size()), NowMs() - startMs, traceCount - startTraces);
        }
        else if (!InstallSolidWallbangs(data.wallbangs))
        {
            Report("navgen: %s has a wallbang table out of order, rebuilding it\n", fileName);
            return false;
        }
        Report("navgen: loaded %s: walls for %d nodes, %d areas, %d wallbang pairs\n", fileName, header.nodeCount,
               header.areaCount, waypoints::WallbangCount());
        return true;
    }


    struct AnnotationJobPace
    {
        static constexpr int sliceMs              = 20;
        static constexpr int visibilityCheckEvery = 64;
    };

    enum AnnotationPhase
    {
        AnnotateIdle = 0,
        AnnotateWalls,
        AnnotateVisibility,
        AnnotateWallbangs,
    };

    struct AnnotationJob
    {
        AnnotationPhase phase;
        char mapName[64];
        unsigned long stamp;
        int nodeCount;
        int startMs;
        int startTraces;
        int sliceStartMs;
        int busyMs;
        int frames;
        int wallsMs;
        int areasMs;
        int wallbangsMs;
        int nextNode;
        int visA;
        int visB;
        long long visBit;
        long long visibleCount;
        int wallbangA;
        int probed;
        int reportedTenth;
        float radius;
        std::vector<float> eyes;
        AnnotationData data;
    };

    static AnnotationJob job = {};

    void CancelAnnotation()
    {
        job.phase = AnnotateIdle;
        job.data = AnnotationData();
        job.eyes.clear();
        job.eyes.shrink_to_fit();
    }

    bool IsAnnotating()
    {
        return job.phase != AnnotateIdle;
    }

    void StartAnnotation(const char* mapName)
    {
        CancelAnnotation();
        const int count = waypoints::Count();
        if (count <= 0 || !mapName || !*mapName)
        {
            return;
        }
        RefreshSightBlockers(mapName);

        _snprintf_s(job.mapName, sizeof(job.mapName), _TRUNCATE, "%s", mapName);
        job.stamp = LoadedStamp();
        job.nodeCount = count;
        job.startMs = NowMs();
        job.startTraces = traceCount;
        job.busyMs = 0;
        job.frames = 0;
        job.wallsMs = 0;
        job.areasMs = 0;
        job.wallbangsMs = 0;
        job.nextNode = 0;
        job.data.walls.resize(count);
        job.phase = AnnotateWalls;
        Report("navgen: annotating %s a slice at a time (%d ms a frame), bots use the graph meanwhile\n",
               mapName, AnnotationJobPace::sliceMs);
    }

    static void BeginVisibility()
    {
        const int phaseStart = NowMs();
        float radius = AreaBuild::radiusStart;
        for (int attempt = 0; attempt < AreaBuild::attempts; ++attempt)
        {
            if (GrowAreas(radius, job.data.nodeAreas, job.data.areas))
            {
                break;
            }
            radius *= AreaBuild::radiusGrowth;
        }
        if (static_cast<int>(job.data.areas.size()) > waypoints::maxAreas)
        {
            job.data.areas.resize(waypoints::maxAreas);
        }
        PickAreaSamples(job.data.nodeAreas, job.data.areas);

        const int areaCount = static_cast<int>(job.data.areas.size());
        job.data.vis.assign(waypoints::AreaVisBytes(areaCount), 0);
        job.eyes.assign(static_cast<std::size_t>(areaCount) * 6, 0.0f);
        for (int a = 0; a < areaCount; ++a)
        {
            EyeOf(job.data.areas[a].node, &job.eyes[a * 6]);
            EyeOf(job.data.areas[a].farNode, &job.eyes[a * 6 + 3]);
        }
        job.radius = radius;
        job.visA = 0;
        job.visB = 1;
        job.visBit = 0;
        job.visibleCount = 0;
        job.reportedTenth = 0;
        job.areasMs += NowMs() - phaseStart;
        job.phase = AnnotateVisibility;
    }

    static void StepWalls(int deadline)
    {
        const int phaseStart = NowMs();
        while (job.nextNode < job.nodeCount && NowMs() < deadline)
        {
            const int n = job.nextNode++;
            if (waypoints::ChildCount(n) == 0)
            {
                std::memset(&job.data.walls[n], waypoints::wallReachOpen, sizeof(waypoints::NodeWalls));
                continue;
            }
            ProbeWalls(n, &job.data.walls[n]);
            if ((n + 1) % 2000 == 0)
            {
                Report("navgen: walls %d of %d nodes, %d traces...\n", n + 1, job.nodeCount, traceCount);
            }
        }
        job.wallsMs += NowMs() - phaseStart;
        if (job.nextNode >= job.nodeCount)
        {
            BeginVisibility();
        }
    }

    static void StepVisibility(int deadline)
    {
        const int phaseStart = NowMs();
        const int areaCount = static_cast<int>(job.data.areas.size());
        int checked = 0;
        while (job.visA < areaCount)
        {
            while (job.visB < areaCount)
            {
                if (AreasInSight(job.data.areas, job.eyes, job.visA, job.visB))
                {
                    const long long bit = job.visBit;
                    const std::size_t byte = static_cast<std::size_t>(bit >> 3);
                    job.data.vis[byte] = static_cast<unsigned char>(job.data.vis[byte] | (1 << (bit & 7)));
                    ++job.visibleCount;
                }
                ++job.visB;
                ++job.visBit;
                if ((++checked % AnnotationJobPace::visibilityCheckEvery) == 0 && NowMs() >= deadline)
                {
                    job.areasMs += NowMs() - phaseStart;
                    return;
                }
            }
            ++job.visA;
            job.visB = job.visA + 1;
            ReportTenth("area visibility", job.visA, areaCount, &job.reportedTenth);
        }
        job.areasMs += NowMs() - phaseStart;

        waypoints::InstallAnnotations(job.data.walls.data(), job.data.nodeAreas.data(), job.nodeCount,
                                      job.data.areas.data(), areaCount, job.data.vis.data());
        job.data.wallbangs.clear();
        job.wallbangA = 0;
        job.probed = 0;
        job.reportedTenth = 0;
        job.phase = AnnotateWallbangs;
    }

    static void FinishAnnotation()
    {
        ReportBegin(job.mapName, true);
        waypoints::InstallWallbangs(job.data.wallbangs.data(), static_cast<int>(job.data.wallbangs.size()));
        SaveAnnotations(job.mapName, job.data);
        const long long areaCount = static_cast<long long>(job.data.areas.size());
        const long long pairs = areaCount * (areaCount - 1) / 2;
        Report("navgen: annotated %s over %d ms and %d frames (%d ms of work): walls for %d nodes in %d ms; "
               "%d areas (radius %.0f), %lld of %lld pairs in sight, %d ms; %d wallbang pairs of %d probed, %d ms; %d traces\n",
               job.mapName, NowMs() - job.startMs, job.frames, job.busyMs + NowMs() - job.sliceStartMs,
               job.nodeCount, job.wallsMs, static_cast<int>(areaCount), job.radius, job.visibleCount, pairs, job.areasMs,
               static_cast<int>(job.data.wallbangs.size()), job.probed, job.wallbangsMs, traceCount - job.startTraces);
        ReportEnd();
        CancelAnnotation();
    }

    static void StepWallbangs(int deadline)
    {
        const int phaseStart = NowMs();
        const int areaCount = static_cast<int>(job.data.areas.size());
        while (job.wallbangA < areaCount && static_cast<int>(job.data.wallbangs.size()) < waypoints::maxWallbangPairs)
        {
            ProbeWallbangRow(job.wallbangA, job.data.areas, job.data.wallbangs, &job.probed);
            ++job.wallbangA;
            ReportTenth("wallbangs", job.wallbangA, areaCount, &job.reportedTenth);
            if (NowMs() >= deadline)
            {
                job.wallbangsMs += NowMs() - phaseStart;
                return;
            }
        }
        job.wallbangsMs += NowMs() - phaseStart;
        FinishAnnotation();
    }

    void StepAnnotation(const char* mapName)
    {
        if (job.phase == AnnotateIdle)
        {
            return;
        }
        if (!mapName || std::strcmp(mapName, job.mapName) != 0 || waypoints::Count() != job.nodeCount
            || LoadedStamp() != job.stamp)
        {
            Report("navgen: annotating %s stopped, the graph in use changed\n", job.mapName);
            CancelAnnotation();
            return;
        }

        job.sliceStartMs = NowMs();
        ++job.frames;
        const int deadline = job.sliceStartMs + AnnotationJobPace::sliceMs;
        while (job.phase != AnnotateIdle && NowMs() < deadline)
        {
            if (job.phase == AnnotateWalls)
            {
                StepWalls(deadline);
            }
            else if (job.phase == AnnotateVisibility)
            {
                StepVisibility(deadline);
            }
            else if (job.phase == AnnotateWallbangs)
            {
                StepWallbangs(deadline);
            }
        }
        if (job.phase != AnnotateIdle)
        {
            job.busyMs += NowMs() - job.sliceStartMs;
        }
    }
}
