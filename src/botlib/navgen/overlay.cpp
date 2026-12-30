#include "botlib/navgen/internal.h"
#include "botlib/navgen/navgen.h"
#include "botlib/navgen/overlay.h"
#include "botlib/botcontrol.h"
#include "botlib/waypoints/waypoints.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace renderer
{
    struct Color
    {
        float r;
        float g;
        float b;
        float a;
    };
}

namespace qos::bots::navgen
{
    static BotDvar* showNodesDvar = nullptr;
    static BotDvar* showNodesRangeDvar = nullptr;

    void RegisterOverlayDvars()
    {
        showNodesDvar = BotRegisterInt(
            "bots_shownodes", 0, 0, 8,
            "0 off; 1 the graph; 2 the raw graph coloured by remove stage; 3 coverage (holes, seeds); 4 the nearest bot's route; "
            "6 the real walls around you, cut at your eye height; 7 areas (white yours, green in sight of yours, grey hidden); "
            "8 the wall rays of each node");
        showNodesRangeDvar = BotRegisterInt(
            "bots_shownodes_range", 1500, 250, 50000,
            "how far from the camera bots_shownodes draws, in units");
    }


    struct OverlayStyle
    {
        static constexpr float labelRangeSq     = 700.0f * 700.0f;
        static constexpr float nodeSizePx       = 10.0f;
        static constexpr float markSizePx       = 14.0f;
        static constexpr float linkThicknessPx  = 1.5f;
        static constexpr float routeThicknessPx = 3.0f;
        static constexpr float drawLift         = 12.0f;
    };

    struct OverlayCaps
    {
        static constexpr int markCap    = 150;
        static constexpr int lineCap    = 520;
        static constexpr int labelCap   = 40;
        static constexpr int labelChars = 24;
    };

    static const renderer::Color colorStand  = { 0.3f, 1.0f, 0.3f, 1.0f };
    static const renderer::Color colorCrouch = { 1.0f, 1.0f, 0.2f, 1.0f };
    static const renderer::Color colorOther  = { 0.4f, 0.7f, 1.0f, 1.0f };
    static const renderer::Color colorTwoWay = { 1.0f, 1.0f, 1.0f, 0.7f };
    static const renderer::Color colorOneWay = { 1.0f, 0.55f, 0.1f, 1.0f };
    static const renderer::Color colorMantle = { 1.0f, 0.25f, 0.25f, 1.0f };
    static const renderer::Color colorDrop   = { 0.35f, 0.55f, 1.0f, 1.0f };
    static const renderer::Color colorLadder = { 0.2f, 1.0f, 1.0f, 1.0f };
    static const renderer::Color colorJump   = { 1.0f, 0.85f, 0.2f, 1.0f };
    static const renderer::Color colorLabel  = { 1.0f, 1.0f, 1.0f, 1.0f };
    static const renderer::Color colorSeed   = { 1.0f, 0.9f, 0.1f, 1.0f };
    static const renderer::Color colorRoute  = { 1.0f, 0.5f, 0.0f, 1.0f };
    static const renderer::Color colorProtected = { 1.0f, 0.4f, 1.0f, 1.0f };
    static const renderer::Color colorWallSolid = { 1.0f, 0.25f, 0.2f, 0.9f };
    static const renderer::Color colorWallThin = { 1.0f, 0.85f, 0.2f, 0.9f };
    static const renderer::Color colorWallConceal = { 0.3f, 0.9f, 1.0f, 0.9f };
    static const renderer::Color colorAreaHere = { 1.0f, 1.0f, 1.0f, 1.0f };
    static const renderer::Color colorAreaSeen = { 0.3f, 1.0f, 0.3f, 1.0f };
    static const renderer::Color colorAreaHidden = { 0.45f, 0.45f, 0.45f, 0.8f };
    static constexpr float radiansPerDegree = 0.017453293f;

    struct WallDraw
    {
        static constexpr int   maxEdges        = 4096;
        static constexpr float sliceRangeUnits = 1500.0f;
        static constexpr float floorLift       = 2.0f;
        static constexpr float headRise        = 72.0f;
        static constexpr float units           = 96.0f;
        static constexpr float rise            = 30.0f;
        static constexpr float rangeSq         = 1200.0f * 1200.0f;
        static constexpr float solidShare      = 0.25f;
        static constexpr float concealShare    = 0.9f;
    };

    static const renderer::Color colorByStage[RemoveStageCount] = {
        { 0.3f, 1.0f, 0.3f, 1.0f },
        { 0.6f, 0.6f, 0.6f, 0.9f },
        { 1.0f, 1.0f, 0.3f, 1.0f },
        { 1.0f, 0.6f, 0.2f, 1.0f },
        { 1.0f, 0.3f, 0.3f, 1.0f },
        { 1.0f, 0.3f, 1.0f, 1.0f },
        { 0.3f, 1.0f, 1.0f, 1.0f },
        { 0.6f, 0.2f, 0.8f, 1.0f },
    };

    static const renderer::Color colorByHoleKind[4] = {
        { 1.0f, 0.2f, 0.2f, 1.0f },
        { 0.4f, 0.6f, 1.0f, 1.0f },
        { 0.6f, 0.6f, 0.6f, 1.0f },
        { 0.7f, 0.3f, 0.9f, 1.0f },
    };

    struct OverlayMark
    {
        float x;
        float y;
        float size;
        unsigned int color;
    };

    struct OverlayLine
    {
        float fromX;
        float fromY;
        float toX;
        float toY;
        float thickness;
        unsigned int color;
    };

    struct OverlayLabel
    {
        float x;
        float y;
        unsigned int color;
        char text[OverlayCaps::labelChars];
    };

    struct OverlayFrame
    {
        int markCount;
        int lineCount;
        int labelCount;
        OverlayMark marks[OverlayCaps::markCap];
        OverlayLine lines[OverlayCaps::lineCap];
        OverlayLabel labels[OverlayCaps::labelCap];
    };

    static OverlayFrame overlayFrame;

    static int projectionStamp = 0;
    static int projectedStamp[NavLimits::rawNodes];
    static bool isProjected[NavLimits::rawNodes];
    static float projectedScreen[NavLimits::rawNodes][2];

    struct Overlay
    {
        const OverlayView* view;
        const float* camera;
        float width;
        float height;
        float rangeSq;
        OverlayFrame* frame;
    };

    static unsigned int PackColor(const renderer::Color& color)
    {
        const auto r = static_cast<unsigned int>(color.r * 255.0f);
        const auto g = static_cast<unsigned int>(color.g * 255.0f);
        const auto b = static_cast<unsigned int>(color.b * 255.0f);
        const auto a = static_cast<unsigned int>(color.a * 255.0f);
        return (a << 24) | (b << 16) | (g << 8) | r;
    }

    static float DistanceSqTo(const Overlay& overlay, const float* world)
    {
        const float dx = world[0] - overlay.camera[0];
        const float dy = world[1] - overlay.camera[1];
        const float dz = world[2] - overlay.camera[2];
        return dx * dx + dy * dy + dz * dz;
    }

    static bool Project(const Overlay& overlay, const float* world, float out[2])
    {
        const OverlayView& view = *overlay.view;
        const float lifted[3] = { world[0] - view.vieworg[0], world[1] - view.vieworg[1],
                                  world[2] + OverlayStyle::drawLift - view.vieworg[2] };
        float along[3];
        for (int axis = 0; axis < 3; ++axis)
        {
            along[axis] = lifted[0] * view.viewaxis[axis][0] + lifted[1] * view.viewaxis[axis][1]
                + lifted[2] * view.viewaxis[axis][2];
        }
        if (along[0] < 1.0f)
        {
            return false;
        }
        out[0] = (1.0f - along[1] / (view.tanHalfFovX * along[0])) * overlay.width * 0.5f;
        out[1] = (1.0f - along[2] / (view.tanHalfFovY * along[0])) * overlay.height * 0.5f;
        const float margin = 64.0f;
        return out[0] > -margin && out[0] < overlay.width + margin && out[1] > -margin && out[1] < overlay.height + margin;
    }

    static bool ProjectNode(const Overlay& overlay, int index, const float* world, float out[2])
    {
        if (index < 0 || index >= NavLimits::rawNodes)
        {
            return Project(overlay, world, out);
        }
        if (projectedStamp[index] != projectionStamp)
        {
            projectedStamp[index] = projectionStamp;
            isProjected[index] = Project(overlay, world, projectedScreen[index]);
        }
        out[0] = projectedScreen[index][0];
        out[1] = projectedScreen[index][1];
        return isProjected[index];
    }

    static void AddLabel(Overlay& overlay, float x, float y, const renderer::Color& color, const char* text)
    {
        OverlayFrame& frame = *overlay.frame;
        if (frame.labelCount >= OverlayCaps::labelCap)
        {
            return;
        }
        OverlayLabel& label = frame.labels[frame.labelCount++];
        label.x = x;
        label.y = y;
        label.color = PackColor(color);
        _snprintf_s(label.text, sizeof(label.text), _TRUNCATE, "%s", text);
    }

    static void AddMark(Overlay& overlay, const float* screen, float sizePx, const renderer::Color& color,
                        const char* label, float distanceSq)
    {
        OverlayFrame& frame = *overlay.frame;
        if (frame.markCount >= OverlayCaps::markCap)
        {
            return;
        }
        OverlayMark& mark = frame.marks[frame.markCount++];
        mark.x = screen[0];
        mark.y = screen[1];
        mark.size = sizePx;
        mark.color = PackColor(color);
        if (label && distanceSq < OverlayStyle::labelRangeSq)
        {
            AddLabel(overlay, screen[0] + sizePx * 0.5f + 2.0f, screen[1] - 7.0f, colorLabel, label);
        }
    }

    static void AddLine(Overlay& overlay, const float* fromScreen, const float* toScreen, const renderer::Color& color,
                        float thickness)
    {
        OverlayFrame& frame = *overlay.frame;
        if (frame.lineCount >= OverlayCaps::lineCap)
        {
            return;
        }
        OverlayLine& line = frame.lines[frame.lineCount++];
        line.fromX = fromScreen[0];
        line.fromY = fromScreen[1];
        line.toX = toScreen[0];
        line.toY = toScreen[1];
        line.thickness = thickness;
        line.color = PackColor(color);
    }

    static void DrawMark(Overlay& overlay, const float* world, float sizePx, const renderer::Color& color,
                         const char* label, float distanceSq)
    {
        float screen[2];
        if (!Project(overlay, world, screen))
        {
            return;
        }
        AddMark(overlay, screen, sizePx, color, label, distanceSq);
    }

    static void DrawLink(Overlay& overlay, const float* from, const float* to, const renderer::Color& color,
                         float thickness)
    {
        float fromScreen[2];
        float toScreen[2];
        if (!Project(overlay, from, fromScreen) || !Project(overlay, to, toScreen))
        {
            return;
        }
        AddLine(overlay, fromScreen, toScreen, color, thickness);
    }

    static bool IsOverlayFull(const Overlay& overlay)
    {
        return overlay.frame->markCount >= OverlayCaps::markCap && overlay.frame->lineCount >= OverlayCaps::lineCap;
    }

    static const renderer::Color& LinkColor(waypoints::LinkKind kind, bool isTwoWay)
    {
        if (kind == waypoints::LinkMantle)
        {
            return colorMantle;
        }
        if (kind == waypoints::LinkDrop)
        {
            return colorDrop;
        }
        if (kind == waypoints::LinkLadder)
        {
            return colorLadder;
        }
        if (kind == waypoints::LinkJump)
        {
            return colorJump;
        }
        if (isTwoWay)
        {
            return colorTwoWay;
        }
        return colorOneWay;
    }

    struct DrawCandidate
    {
        float distanceSq;
        int node;
    };

    static bool NearerFirst(const DrawCandidate& a, const DrawCandidate& b)
    {
        return a.distanceSq < b.distanceSq;
    }

    static void DrawFinalGraph(Overlay& overlay)
    {
        static DrawCandidate candidates[NavLimits::finalNodes];
        int candidateCount = 0;
        const int count = waypoints::Count();
        for (int i = 0; i < count && candidateCount < NavLimits::finalNodes; ++i)
        {
            if (waypoints::ChildCount(i) == 0)
            {
                continue;
            }
            const float distanceSq = DistanceSqTo(overlay, waypoints::Origin(i));
            if (distanceSq > overlay.rangeSq)
            {
                continue;
            }
            candidates[candidateCount].distanceSq = distanceSq;
            candidates[candidateCount].node = i;
            ++candidateCount;
        }
        std::sort(candidates, candidates + candidateCount, NearerFirst);

        for (int slot = 0; slot < candidateCount && !IsOverlayFull(overlay); ++slot)
        {
            const int i = candidates[slot].node;
            const float* origin = waypoints::Origin(i);
            float screen[2];
            if (!ProjectNode(overlay, i, origin, screen))
            {
                continue;
            }
            const unsigned char type = waypoints::TypeOf(i);
            const renderer::Color* color = &colorOther;
            if (type == waypoints::NodeStand)
            {
                color = &colorStand;
            }
            else if (type == waypoints::NodeCrouch)
            {
                color = &colorCrouch;
            }
            char label[16];
            _snprintf_s(label, sizeof(label), _TRUNCATE, "%d", i);
            AddMark(overlay, screen, OverlayStyle::nodeSizePx, *color, label, candidates[slot].distanceSq);

            for (int c = 0; c < waypoints::ChildCount(i); ++c)
            {
                const int child = waypoints::ChildAt(i, c);
                const waypoints::LinkKind kind = waypoints::KindOf(i, child);
                const bool isTwoWay = kind == waypoints::LinkWalk && waypoints::HasChild(child, i)
                    && waypoints::KindOf(child, i) == waypoints::LinkWalk;
                if (isTwoWay && child < i)
                {
                    continue;
                }
                float childScreen[2];
                if (!ProjectNode(overlay, child, waypoints::Origin(child), childScreen))
                {
                    continue;
                }
                AddLine(overlay, screen, childScreen, LinkColor(kind, isTwoWay), OverlayStyle::linkThicknessPx);
            }
        }
    }

    static void DrawRawGraph(Overlay& overlay)
    {
        static DrawCandidate candidates[NavLimits::rawNodes];
        int candidateCount = 0;
        for (int i = 0; i < rawCount && candidateCount < NavLimits::rawNodes; ++i)
        {
            const float distanceSq = DistanceSqTo(overlay, rawNodes[i].origin);
            if (distanceSq > overlay.rangeSq)
            {
                continue;
            }
            candidates[candidateCount].distanceSq = distanceSq;
            candidates[candidateCount].node = i;
            ++candidateCount;
        }
        std::sort(candidates, candidates + candidateCount, NearerFirst);

        for (int slot = 0; slot < candidateCount && !IsOverlayFull(overlay); ++slot)
        {
            const int i = candidates[slot].node;
            const RawNode& node = rawNodes[i];
            float screen[2];
            if (!ProjectNode(overlay, i, node.origin, screen))
            {
                continue;
            }
            const renderer::Color* color = &colorStand;
            if (node.removed)
            {
                unsigned char stage = node.removedBy;
                if (stage >= RemoveStageCount)
                {
                    stage = RemovedNever;
                }
                color = &colorByStage[stage];
            }
            else if (IsProtectedRaw(i))
            {
                color = &colorProtected;
            }
            else if (node.type == waypoints::NodeCrouch)
            {
                color = &colorCrouch;
            }
            char label[16];
            _snprintf_s(label, sizeof(label), _TRUNCATE, "r%d", i);
            AddMark(overlay, screen, OverlayStyle::nodeSizePx, *color, label, candidates[slot].distanceSq);

            for (int c = 0; c < node.linkCount; ++c)
            {
                const int target = node.links[c];
                const waypoints::LinkKind kind = static_cast<waypoints::LinkKind>(node.linkKind[c]);
                const bool isTwoWay = kind == waypoints::LinkWalk && HasLink(target, i)
                    && LinkKindOf(target, i) == waypoints::LinkWalk;
                if (isTwoWay && target < i)
                {
                    continue;
                }
                float targetScreen[2];
                if (!ProjectNode(overlay, target, rawNodes[target].origin, targetScreen))
                {
                    continue;
                }
                AddLine(overlay, screen, targetScreen, LinkColor(kind, isTwoWay), OverlayStyle::linkThicknessPx);
            }
        }
    }

    static void DrawCoverage(Overlay& overlay)
    {
        for (int i = 0; i < HoleCount(); ++i)
        {
            float centre[3];
            int cells = 0;
            int kind = 0;
            HoleAt(i, centre, &cells, &kind);
            const float distanceSq = DistanceSqTo(overlay, centre);
            if (distanceSq > overlay.rangeSq * 4.0f)
            {
                continue;
            }
            char label[24];
            _snprintf_s(label, sizeof(label), _TRUNCATE, "h%d %dc", i, cells);
            DrawMark(overlay, centre, OverlayStyle::markSizePx, colorByHoleKind[kind], label, 0.0f);
        }
        for (int s = 0; s < seedCount; ++s)
        {
            const float distanceSq = DistanceSqTo(overlay, seedPositions[s]);
            if (distanceSq > overlay.rangeSq)
            {
                continue;
            }
            DrawMark(overlay, seedPositions[s], OverlayStyle::markSizePx * 0.6f, colorSeed, "s", distanceSq);
        }
    }

    static void DrawBotPath(Overlay& overlay)
    {
        const short* path = nullptr;
        int length = 0;
        int index = 0;
        const int client = bots::NearestBotPath(overlay.camera, &path, &length, &index);
        if (client < 0 || !path)
        {
            return;
        }
        const int count = waypoints::Count();
        for (int k = index; k < length; ++k)
        {
            const int node = path[k];
            if (node < 0 || node >= count)
            {
                break;
            }
            char label[16];
            _snprintf_s(label, sizeof(label), _TRUNCATE, "p%d", k - index);
            DrawMark(overlay, waypoints::Origin(node), OverlayStyle::markSizePx * 0.7f, colorRoute, label, 0.0f);
            if (k + 1 < length && path[k + 1] >= 0 && path[k + 1] < count)
            {
                DrawLink(overlay, waypoints::Origin(node), waypoints::Origin(path[k + 1]), colorRoute, OverlayStyle::routeThicknessPx);
            }
        }
    }

    static void DrawRealWalls(Overlay& overlay)
    {
        if (!HasWallGeometry())
        {
            return;
        }
        static WallEdge edges[WallDraw::maxEdges];
        float radius = std::sqrt(overlay.rangeSq);
        if (radius > WallDraw::sliceRangeUnits)
        {
            radius = WallDraw::sliceRangeUnits;
        }
        const float feet[3] = { overlay.camera[0], overlay.camera[1], overlay.camera[2] - waypoints::standEyeRise };
        float groundZ = feet[2];
        const int groundNode = waypoints::Nearest(feet);
        if (groundNode >= 0)
        {
            groundZ = waypoints::Origin(groundNode)[2];
        }
        const float eyeZ = groundZ + waypoints::standEyeRise;
        const float floorZ = groundZ + WallDraw::floorLift - OverlayStyle::drawLift;
        const float headZ = groundZ + WallDraw::headRise - OverlayStyle::drawLift;
        const int count = SliceWallsNear(overlay.camera, radius, eyeZ, edges, WallDraw::maxEdges);
        for (int i = 0; i < count && !IsOverlayFull(overlay); ++i)
        {
            const float floorFrom[3] = { edges[i].from[0], edges[i].from[1], floorZ };
            const float floorTo[3] = { edges[i].to[0], edges[i].to[1], floorZ };
            const float headFrom[3] = { edges[i].from[0], edges[i].from[1], headZ };
            const float headTo[3] = { edges[i].to[0], edges[i].to[1], headZ };
            DrawLink(overlay, floorFrom, floorTo, colorWallSolid, OverlayStyle::linkThicknessPx);
            DrawLink(overlay, headFrom, headTo, colorWallSolid, OverlayStyle::linkThicknessPx);
            DrawLink(overlay, floorFrom, headFrom, colorWallSolid, OverlayStyle::linkThicknessPx);
        }
    }

    static void DrawWallRays(Overlay& overlay)
    {
        if (!waypoints::HasWalls())
        {
            return;
        }
        static DrawCandidate candidates[NavLimits::finalNodes];
        int candidateCount = 0;
        const int count = waypoints::Count();
        float rangeSq = overlay.rangeSq;
        if (rangeSq > WallDraw::rangeSq)
        {
            rangeSq = WallDraw::rangeSq;
        }
        for (int i = 0; i < count && candidateCount < NavLimits::finalNodes; ++i)
        {
            if (waypoints::ChildCount(i) == 0 || !waypoints::WallsOf(i))
            {
                continue;
            }
            const float distanceSq = DistanceSqTo(overlay, waypoints::Origin(i));
            if (distanceSq > rangeSq)
            {
                continue;
            }
            candidates[candidateCount].distanceSq = distanceSq;
            candidates[candidateCount].node = i;
            ++candidateCount;
        }
        std::sort(candidates, candidates + candidateCount, NearerFirst);

        for (int slot = 0; slot < candidateCount && !IsOverlayFull(overlay); ++slot)
        {
            const int node = candidates[slot].node;
            const float* origin = waypoints::Origin(node);
            const waypoints::NodeWalls* walls = waypoints::WallsOf(node);
            const float centre[3] = { origin[0], origin[1], origin[2] + WallDraw::rise - OverlayStyle::drawLift };
            DrawMark(overlay, centre, 5.0f, colorLabel, nullptr, candidates[slot].distanceSq);
            for (int direction = 0; direction < waypoints::wallDirections; ++direction)
            {
                if (walls->standReach[direction] == waypoints::wallReachOpen)
                {
                    continue;
                }
                const float reachUnits = static_cast<float>(walls->standReach[direction]) * waypoints::wallReachUnit;
                if (reachUnits > WallDraw::units)
                {
                    continue;
                }
                const float share = static_cast<float>(walls->standShare[direction])
                    / static_cast<float>(waypoints::wallShareFull - 1);
                const renderer::Color* color = &colorWallThin;
                if (share <= WallDraw::solidShare)
                {
                    color = &colorWallSolid;
                }
                else if (share >= WallDraw::concealShare)
                {
                    color = &colorWallConceal;
                }
                const float yaw = static_cast<float>(direction) * waypoints::wallDirectionDeg * radiansPerDegree;
                const float end[3] = { centre[0] + std::cos(yaw) * reachUnits, centre[1] + std::sin(yaw) * reachUnits, centre[2] };
                DrawLink(overlay, centre, end, *color, OverlayStyle::linkThicknessPx);
            }
        }
    }

    static void DrawAreas(Overlay& overlay)
    {
        const int areaCount = waypoints::AreaCount();
        if (areaCount == 0)
        {
            return;
        }
        const int here = waypoints::AreaOf(waypoints::Nearest(overlay.camera));
        for (int area = 0; area < areaCount && !IsOverlayFull(overlay); ++area)
        {
            const waypoints::AreaInfo* info = waypoints::AreaAt(area);
            if (!info)
            {
                continue;
            }
            const float* origin = waypoints::Origin(info->node);
            const float distanceSq = DistanceSqTo(overlay, origin);
            if (distanceSq > overlay.rangeSq * 4.0f)
            {
                continue;
            }
            const renderer::Color* color = &colorAreaHidden;
            if (area == here)
            {
                color = &colorAreaHere;
            }
            else if (here >= 0 && waypoints::AreasSee(here, area))
            {
                color = &colorAreaSeen;
            }
            char label[16];
            _snprintf_s(label, sizeof(label), _TRUNCATE, "a%d", area);
            DrawMark(overlay, origin, OverlayStyle::markSizePx, *color, label, 0.0f);
        }
    }

    bool DrawOverlay(const OverlayPainter& painter, const OverlayView& camera, float width, float height)
    {
        const int mode = DvarInteger(showNodesDvar);
        if (mode == 0 || sv.state != 2 || !waypoints::IsLoaded())
        {
            return false;
        }

        const OverlayView* const view = &camera;
        if (!(view->tanHalfFovX > 0.0f) || !(view->tanHalfFovY > 0.0f))
        {
            return false;
        }

        OverlayFrame& frame = overlayFrame;
        frame.markCount = 0;
        frame.lineCount = 0;
        frame.labelCount = 0;
        ++projectionStamp;

        const float range = static_cast<float>(DvarInteger(showNodesRangeDvar));
        Overlay overlay = {};
        overlay.view = view;
        overlay.camera = view->vieworg;
        overlay.width = width;
        overlay.height = height;
        overlay.rangeSq = range * range;
        overlay.frame = &frame;

        if (mode == 6)
        {
            DrawRealWalls(overlay);
        }
        else if (mode == 7)
        {
            DrawAreas(overlay);
        }
        else if (mode == 8)
        {
            DrawWallRays(overlay);
        }
        else if (mode == 2)
        {
            DrawRawGraph(overlay);
        }
        else if (mode == 4)
        {
            DrawBotPath(overlay);
        }
        else
        {
            if (mode == 3)
            {
                DrawCoverage(overlay);
            }
            DrawFinalGraph(overlay);
        }

        for (int i = 0; i < frame.lineCount; ++i)
        {
            const OverlayLine& line = frame.lines[i];
            painter.line(line.fromX, line.fromY, line.toX, line.toY, line.thickness, line.color);
        }
        for (int i = 0; i < frame.markCount; ++i)
        {
            const OverlayMark& mark = frame.marks[i];
            painter.mark(mark.x, mark.y, mark.size, mark.color);
        }
        for (int i = 0; i < frame.labelCount; ++i)
        {
            const OverlayLabel& label = frame.labels[i];
            painter.label(label.x, label.y, label.color, label.text);
        }
        return true;
    }
}
