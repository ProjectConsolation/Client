#include "botlib/navgen/internal.h"
#include "botlib/navgen/navgen.h"
#include "botlib/botcontrol.h"
#include "botlib/bot_game.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos::bots::navgen
{
    enum PendingEdit
    {
        PendingNone = 0,
        PendingDelNode,
        PendingKillLink,
        PendingAddLink,
        PendingAddNode,
        PendingProbe,
        PendingWorldCheck,
        PendingSetNode,
        PendingMoveNode,
        PendingVerify,
    };

    static std::atomic<int> pendingEdit{ PendingNone };
    static int pendingA = 0;
    static int pendingB = 0;
    static float pendingPoint[3] = { 0.0f, 0.0f, 0.0f };
    static int pendingProbeMode = 0;
    static int pendingKind = waypoints::LinkWalk;
    static bool pendingForce = false;
    static unsigned char pendingType = waypoints::NodeStand;

    static bool ParseLinkKind(const char* text, int* outKind)
    {
        for (int kind = 0; kind < 5; ++kind)
        {
            if (std::strcmp(text, waypoints::KindName(kind)) == 0)
            {
                *outKind = kind;
                return true;
            }
        }
        return false;
    }

    static unsigned int EntryBitsFor(int kind)
    {
        if (kind == waypoints::LinkMantle)
        {
            return waypoints::linkMantle;
        }
        if (kind == waypoints::LinkDrop)
        {
            return waypoints::linkDrop;
        }
        if (kind == waypoints::LinkLadder)
        {
            return waypoints::linkLadder;
        }
        if (kind == waypoints::LinkJump)
        {
            return waypoints::linkJump;
        }
        return 0;
    }

    static const char* Verdict(bool passed)
    {
        if (passed)
        {
            return "ok";
        }
        return "FAILED";
    }

    static void DescribeLink(int from, int to, char* out, int outSize)
    {
        if (!waypoints::HasChild(from, to))
        {
            _snprintf_s(out, outSize, _TRUNCATE, "none");
            return;
        }
        const unsigned int flags = waypoints::FlagsOf(from, to);
        const char* crouch = "";
        if (flags & waypoints::linkCrouch)
        {
            crouch = " crouch";
        }
        const char* glass = "";
        if (flags & waypoints::linkGlass)
        {
            glass = " glass";
        }
        _snprintf_s(out, outSize, _TRUNCATE, "%s%s%s", waypoints::KindName(waypoints::KindOf(from, to)), crouch, glass);
    }

    static int HostClient()
    {
        const int numClients = BotMaxClients();
        for (int i = 0; i < numClients; ++i)
        {
            const client_t* client = &svs->clients[i];
            if (client->state != 0 && client->bIsTestClient == 0)
            {
                return i;
            }
        }
        return 0;
    }

    static const float* HostOrigin()
    {
        const playerState_t* playerState =
            SV_GetPlayerstateForClientNum(HostClient());
        return playerState->origin;
    }


    static int EditArgCount()
    {
        return BotArgCount();
    }

    static const char* EditArg(int index)
    {
        return BotArg(index);
    }

    static void DelNode_f()
    {
        if (EditArgCount() < 2)
        {
            Report("usage: bots_delnode <node>\n");
            return;
        }
        pendingA = std::atoi(EditArg(1));
        pendingEdit = PendingDelNode;
    }

    static void KillLink_f()
    {
        if (EditArgCount() < 3)
        {
            Report("usage: bots_killlink <a> <b>\n");
            return;
        }
        pendingA = std::atoi(EditArg(1));
        pendingB = std::atoi(EditArg(2));
        pendingEdit = PendingKillLink;
    }

    static void AddLink_f()
    {
        const int argc = EditArgCount();
        if (argc < 3)
        {
            Report("usage: bots_addlink <a> <b> [walk|mantle|drop|ladder|jump] [force]\n");
            return;
        }
        pendingA = std::atoi(EditArg(1));
        pendingB = std::atoi(EditArg(2));
        pendingKind = waypoints::LinkWalk;
        pendingForce = false;
        for (int i = 3; i < argc; ++i)
        {
            if (std::strcmp(EditArg(i), "force") == 0)
            {
                pendingForce = true;
            }
            else if (!ParseLinkKind(EditArg(i), &pendingKind))
            {
                Report("navgen: unknown link kind %s (walk, mantle, drop, ladder or jump)\n", EditArg(i));
                return;
            }
        }
        pendingEdit = PendingAddLink;
    }

    static void AddNode_f()
    {
        pendingEdit = PendingAddNode;
    }

    static void Probe_f()
    {
        const int argc = EditArgCount();
        pendingProbeMode = 0;
        pendingA = static_cast<int>(NavGrid::step);
        if (argc >= 5)
        {
            pendingProbeMode = 2;
            pendingA = std::atoi(EditArg(1));
            pendingPoint[0] = static_cast<float>(std::atof(EditArg(2)));
            pendingPoint[1] = static_cast<float>(std::atof(EditArg(3)));
            pendingPoint[2] = static_cast<float>(std::atof(EditArg(4)));
            if (argc >= 6 && std::strcmp(EditArg(5), "march") == 0)
            {
                pendingProbeMode = 3;
            }
        }
        else if (argc == 3)
        {
            pendingProbeMode = 1;
            pendingA = std::atoi(EditArg(1));
            pendingB = std::atoi(EditArg(2));
        }
        else if (argc == 2)
        {
            pendingA = std::atoi(EditArg(1));
            if (pendingA < 8)
            {
                pendingA = 8;
            }
        }
        pendingEdit = PendingProbe;
    }

    static void WorldCheck_f()
    {
        pendingA = 2000;
        if (EditArgCount() >= 2)
        {
            pendingA = std::atoi(EditArg(1));
        }
        pendingEdit = PendingWorldCheck;
    }

    static void SetNode_f()
    {
        if (EditArgCount() < 3)
        {
            Report("usage: bots_setnode <node> stand|crouch\n");
            return;
        }
        const char* stance = EditArg(2);
        if (std::strcmp(stance, "stand") == 0)
        {
            pendingType = waypoints::NodeStand;
        }
        else if (std::strcmp(stance, "crouch") == 0)
        {
            pendingType = waypoints::NodeCrouch;
        }
        else
        {
            Report("navgen: unknown stance %s (stand or crouch)\n", stance);
            return;
        }
        pendingA = std::atoi(EditArg(1));
        pendingEdit = PendingSetNode;
    }

    static void MoveNode_f()
    {
        if (EditArgCount() < 2)
        {
            Report("usage: bots_movenode <node> (moves it to your feet)\n");
            return;
        }
        pendingA = std::atoi(EditArg(1));
        pendingEdit = PendingMoveNode;
    }

    static void Verify_f()
    {
        pendingEdit = PendingVerify;
    }


    struct MapQueue
    {
        static constexpr int maxMaps      = 32;
        static constexpr int settleFrames = 40;
        static constexpr int hostWaitMs   = 30000;
    };

    static char queueMaps[MapQueue::maxMaps][32];
    static int queueCount = 0;
    static int queueIndex = 0;
    static int queueSettle = 0;
    static int queueArrivedMs = 0;
    static std::atomic<bool> isQueueActive{ false };
    static bool isQueueAnnotating = false;

    static const char* const stockMaps[12] = {
        "mp_miamiconcourse", "mp_barge", "mp_constructionsite", "mp_docks", "mp_ecohotel", "mp_embassy",
        "mp_facility", "mp_italia", "mp_rooftop", "mp_sauna", "mp_sciencecenter", "mp_siena",
    };

    static void StartGenQueue()
    {
        queueIndex = 0;
        queueSettle = 0;
        isQueueAnnotating = false;
        isQueueActive = queueCount > 0;
        if (!isQueueActive)
        {
            return;
        }
        Report("navgen: gen queue: %d map(s), starting with %s; bots held at 0 until it is done\n",
               queueCount, queueMaps[0]);
        char command[64];
        _snprintf_s(command, sizeof(command), _TRUNCATE, "map %s\n", queueMaps[0]);
        BotCommandText(command);
    }

    static void GenQueue_f()
    {
        const int argc = EditArgCount();
        if (argc < 2)
        {
            Report("usage: bots_genqueue <map> [map...] | stop\n");
            return;
        }
        if (std::strcmp(EditArg(1), "stop") == 0)
        {
            isQueueActive = false;
            Report("navgen: gen queue stopped at %d of %d\n", queueIndex, queueCount);
            return;
        }
        isQueueActive = false;
        queueCount = 0;
        for (int i = 1; i < argc && queueCount < MapQueue::maxMaps; ++i)
        {
            std::strncpy(queueMaps[queueCount], EditArg(i), sizeof(queueMaps[queueCount]) - 1);
            queueMaps[queueCount][sizeof(queueMaps[queueCount]) - 1] = 0;
            ++queueCount;
        }
        StartGenQueue();
    }

    static void GenAll_f()
    {
        isQueueActive = false;
        queueCount = 0;
        for (const char* map : stockMaps)
        {
            std::strncpy(queueMaps[queueCount], map, sizeof(queueMaps[queueCount]) - 1);
            queueMaps[queueCount][sizeof(queueMaps[queueCount]) - 1] = 0;
            ++queueCount;
        }
        StartGenQueue();
    }

    bool IsGenQueueActive()
    {
        return isQueueActive;
    }

    static void AdvanceGenQueue();

    void RunGenQueue(const char* mapName)
    {
        if (!isQueueActive || !mapName || !*mapName)
        {
            return;
        }
        if (_stricmp(mapName, queueMaps[queueIndex]) != 0)
        {
            queueSettle = 0;
            return;
        }
        if (isQueueAnnotating)
        {
            if (IsAnnotating())
            {
                return;
            }
            isQueueAnnotating = false;
            AdvanceGenQueue();
            return;
        }
        if (queueSettle == 0)
        {
            queueArrivedMs = NowMs();
        }
        if (++queueSettle < MapQueue::settleFrames)
        {
            return;
        }
        const client_t& hostClient = svs->clients[HostClient()];
        const bool isHostInGame = hostClient.state == CS_ACTIVE && hostClient.bIsTestClient == 0;
        const int waited = NowMs() - queueArrivedMs;
        if (!isHostInGame && waited < MapQueue::hostWaitMs)
        {
            return;
        }
        if (!isHostInGame)
        {
            Report("navgen: gen queue: the host client is not in game after %d ms, generating %s anyway\n",
                   waited, mapName);
        }
        queueSettle = -1000000;

        Generate(mapName, "gen queue");
        isQueueAnnotating = true;
    }

    static void AdvanceGenQueue()
    {
        ++queueIndex;
        queueSettle = 0;
        if (queueIndex >= queueCount)
        {
            isQueueActive = false;
            Report("navgen: gen queue done: %d map(s); Bots\\navgen_summary.log has one line each\n", queueCount);
            return;
        }
        Report("navgen: gen queue: %d of %d done, loading %s\n", queueIndex, queueCount, queueMaps[queueIndex]);
        char command[64];
        _snprintf_s(command, sizeof(command), _TRUNCATE, "map %s\n", queueMaps[queueIndex]);
        BotCommandText(command);
    }


    void RegisterCommands()
    {
        const auto add = AddBotCommand;
        add("bots_delnode", DelNode_f);
        add("bots_killlink", KillLink_f);
        add("bots_addlink", AddLink_f);
        add("bots_addnode", AddNode_f);
        add("bots_probe", Probe_f);
        add("bots_worldcheck", WorldCheck_f);
        add("bots_setnode", SetNode_f);
        add("bots_movenode", MoveNode_f);
        add("bots_verify", Verify_f);
        add("bots_genqueue", GenQueue_f);
        add("bots_genall", GenAll_f);
    }


    struct LandingSlack
    {
        static constexpr float xy = 40.0f;
        static constexpr float z  = 36.0f;
    };

    static bool PassesKindTest(int kind, const float* from, const float* to, unsigned int* outFlags)
    {
        *outFlags = 0;
        const float dx = to[0] - from[0];
        const float dy = to[1] - from[1];
        const float run = std::sqrt(dx * dx + dy * dy);
        float dirX = 1.0f;
        float dirY = 0.0f;
        if (run > 1.0f)
        {
            dirX = dx / run;
            dirY = dy / run;
        }

        if (kind == waypoints::LinkWalk)
        {
            if (CanWalk(from, to))
            {
                return true;
            }
            if (CanWalkCrouched(from, to))
            {
                *outFlags = waypoints::linkCrouch;
                return true;
            }
            return false;
        }

        if (kind == waypoints::LinkMantle)
        {
            const MantleGeometry geometry = ProbeMantle(from, dirX, dirY);
            if (!geometry.isValid)
            {
                return false;
            }
            const float missXy = Distance2(geometry.landing, to);
            const float missZ = geometry.landing[2] - to[2];
            const bool lands = missXy <= LandingSlack::xy && std::fabs(missZ) <= LandingSlack::z;
            if (probeVerbose)
            {
                const char* closeness = "too far";
                if (lands)
                {
                    closeness = "close enough";
                }
                Report("navgen:     mantle: landing is %.0f xy / %+.0f z from the target, %s\n", missXy, missZ, closeness);
            }
            if (lands)
            {
                *outFlags = waypoints::linkMantle;
            }
            return lands;
        }

        if (kind == waypoints::LinkDrop)
        {
            if (!CanDrop(from, to))
            {
                return false;
            }
            *outFlags = waypoints::linkDrop;
            return true;
        }

        if (kind == waypoints::LinkJump)
        {
            if (!CanHop(from, to))
            {
                return false;
            }
            *outFlags = waypoints::linkJump;
            return true;
        }

        if (kind == waypoints::LinkLadder)
        {
            LadderHit ladder = {};
            if (!FindLadder(from, dirX, dirY, &ladder))
            {
                return false;
            }
            const float missXy = Distance2(ladder.top, to);
            const float missZ = ladder.top[2] - to[2];
            const bool lands = missXy <= LandingSlack::xy && std::fabs(missZ) <= LandingSlack::z;
            if (probeVerbose)
            {
                const char* closeness = "too far";
                if (lands)
                {
                    closeness = "close enough";
                }
                Report("navgen:     ladder: top is %.0f xy / %+.0f z from the target, %s\n", missXy, missZ, closeness);
            }
            if (lands)
            {
                *outFlags = waypoints::linkLadder;
            }
            return lands;
        }
        return false;
    }

    static bool ProbeTest(const char* label, int kind, const float* from, const float* to)
    {
        Report("navgen:   %s:\n", label);
        unsigned int flags = 0;
        const bool passed = PassesKindTest(kind, from, to, &flags);
        const char* attribute = "";
        if (flags & waypoints::linkCrouch)
        {
            attribute = " (crouched)";
        }
        Report("navgen:   %s: %s%s\n", label, Verdict(passed), attribute);
        return passed;
    }

    static void ProbePair(const float* from, const float* to, int nodeA, int nodeB)
    {
        char labelA[24] = "you";
        char labelB[24] = "the point";
        if (nodeA >= 0)
        {
            _snprintf_s(labelA, sizeof(labelA), _TRUNCATE, "node %d", nodeA);
        }
        if (nodeB >= 0)
        {
            _snprintf_s(labelB, sizeof(labelB), _TRUNCATE, "node %d", nodeB);
        }

        probeVerbose = true;
        Report("navgen: probe %s (%.0f %.0f %.0f) -> %s (%.0f %.0f %.0f): %.0f xy, %+.0f z\n",
               labelA, from[0], from[1], from[2], labelB, to[0], to[1], to[2],
               Distance2(from, to), to[2] - from[2]);
        if (nodeA >= 0 && nodeB >= 0)
        {
            char there[32];
            char back[32];
            DescribeLink(nodeA, nodeB, there, sizeof(there));
            DescribeLink(nodeB, nodeA, back, sizeof(back));
            Report("navgen:   live graph: %d -> %d %s, %d -> %d %s\n", nodeA, nodeB, there, nodeB, nodeA, back);
        }

        float rayZ = 0.0f;
        float rayNormalZ = 0.0f;
        if (GroundRay(to[0], to[1], to[2] + NavMove::snapReachUp, NavMove::snapReachUp + 80.0f, &rayZ, &rayNormalZ))
        {
            Report("navgen:   ground ray at the target: floor %.1f (%+.1f from its z), normal %.2f\n",
                   rayZ, rayZ - to[2], rayNormalZ);
        }
        else
        {
            Report("navgen:   ground ray at the target: no floor from %.0f above to 80 below\n", NavMove::snapReachUp);
        }

        const GroundHit ground = SnapToGround(to[0], to[1], to[2], 80.0f);
        const char* crouch = "";
        if (ground.needsCrouch)
        {
            crouch = " (crouch)";
        }
        Report("navgen:   snap at the target: %s%s, floor %.1f (%+.1f), normal %.2f\n",
               Verdict(ground.isValid), crouch, ground.z, ground.z - to[2], ground.normalZ);
        Report("navgen:   footing: %s (strict: %s)\n", Verdict(HasPathFooting(to[0], to[1], to[2])),
               Verdict(HasSolidFooting(to[0], to[1], to[2])));
        Report("navgen:   shoulder room:\n");
        Report("navgen:   shoulder room: %s\n", Verdict(HasShoulderRoom(to[0], to[1], to[2], ground.needsCrouch)));

        ProbeTest("walk there", waypoints::LinkWalk, from, to);
        ProbeTest("walk back", waypoints::LinkWalk, to, from);
        ProbeTest("drop there", waypoints::LinkDrop, from, to);
        ProbeTest("drop back", waypoints::LinkDrop, to, from);
        ProbeTest("mantle there", waypoints::LinkMantle, from, to);
        ProbeTest("mantle back", waypoints::LinkMantle, to, from);
        ProbeTest("hop there", waypoints::LinkJump, from, to);
        ProbeTest("hop back", waypoints::LinkJump, to, from);
        Report("navgen:   hop over there:\n");
        Report("navgen:   hop over there: %s\n", Verdict(CanHopOver(from, to)));
        Report("navgen:   hop over back:\n");
        Report("navgen:   hop over back: %s\n", Verdict(CanHopOver(to, from)));
        {
            Report("navgen:   door there:\n");
            DoorPath path = {};
            const bool isDoor = FindDoorPath(from, to, true, &path);
            const char* how = "";
            if (isDoor && path.isFarDrop)
            {
                how = " (drops at the end, one way)";
            }
            else if (isDoor && path.canReturn)
            {
                how = " (both ways)";
            }
            else if (isDoor)
            {
                how = " (one way)";
            }
            Report("navgen:   door there: %s%s\n", Verdict(isDoor), how);
        }

        Report("navgen:   slide there:\n");
        Report("navgen:   slide there: %s\n", Verdict(CanSlideDown(from, to)));
        Report("navgen:   slide back:\n");
        Report("navgen:   slide back: %s\n", Verdict(CanSlideDown(to, from)));

        ProbeTest("ladder there", waypoints::LinkLadder, from, to);
        ProbeTest("ladder back", waypoints::LinkLadder, to, from);
        probeVerbose = false;
    }

    static bool IsLiveNode(int node)
    {
        return waypoints::IsLoaded() && node >= 0 && node < waypoints::Count();
    }

    static void RunProbe()
    {
        if (pendingProbeMode == 0)
        {
            const playerState_t* playerState =
                SV_GetPlayerstateForClientNum(HostClient());
            const float* origin = playerState->origin;
            const float yaw = playerState->viewangles[1];
            const float rad = yaw / 57.295776f;
            const float distance = static_cast<float>(pendingA);

            const float from[3] = { origin[0], origin[1], origin[2] };
            const float cx = from[0] + std::cos(rad) * distance;
            const float cy = from[1] + std::sin(rad) * distance;
            Report("navgen: probe %.0f ahead at yaw %.0f\n", distance, yaw);

            GroundHit ground = SnapToGround(cx, cy, from[2], 80.0f);
            if (!ground.isValid)
            {
                ground = SnapToGround(cx, cy, from[2] - 100.0f, 220.0f);
                if (!ground.isValid)
                {
                    Report("navgen:   snap FAILED at %.0f %.0f: no floor from 80 below you to 320 below\n", cx, cy);
                    return;
                }
                Report("navgen:   deep snap (drops): floor %.1f (%+.1f)\n", ground.z, ground.z - from[2]);
            }

            const float to[3] = { cx, cy, ground.z };
            ProbePair(from, to, -1, -1);
            return;
        }

        if (!IsLiveNode(pendingA))
        {
            Report("navgen: probe: no node %d in the active graph\n", pendingA);
            return;
        }
        const float* from = waypoints::Origin(pendingA);
        if (pendingProbeMode == 1)
        {
            if (!IsLiveNode(pendingB))
            {
                Report("navgen: probe: no node %d in the active graph\n", pendingB);
                return;
            }
            ProbePair(from, waypoints::Origin(pendingB), pendingA, pendingB);
            return;
        }
        if (pendingProbeMode == 3)
        {
            char line[320] = "";
            Report("navgen: march from node %d (%.0f %.0f %.0f) toward %.0f %.0f %.0f, a lattice step at a time:\n",
                   pendingA, from[0], from[1], from[2], pendingPoint[0], pendingPoint[1], pendingPoint[2]);
            MarchFromNode(from, pendingA, pendingPoint[0], pendingPoint[1], pendingPoint[2], line, sizeof(line));
            Report("navgen:   march: %s\n", line);
            return;
        }
        ProbePair(from, pendingPoint, pendingA, -1);
    }


    static void ApplyAddLink(const char* mapName)
    {
        const int a = pendingA;
        const int b = pendingB;
        const int kind = pendingKind;
        if (!IsLiveNode(a) || !IsLiveNode(b) || a == b)
        {
            Report("navgen: addlink: bad node id (%d, %d)\n", a, b);
            return;
        }

        const float* from = waypoints::Origin(a);
        const float* to = waypoints::Origin(b);
        const char* forced = "";
        if (pendingForce)
        {
            forced = " (forced)";
        }
        Report("navgen: addlink %d -> %d as %s%s\n", a, b, waypoints::KindName(kind), forced);

        probeVerbose = true;
        unsigned int flagsAToB = waypoints::linkIndexMask;
        unsigned int flagsBToA = waypoints::linkIndexMask;
        unsigned int earned = 0;
        const bool passesThere = PassesKindTest(kind, from, to, &earned);
        Report("navgen:   %s there: %s\n", waypoints::KindName(kind), Verdict(passesThere));
        if (passesThere)
        {
            flagsAToB = earned;
        }
        else if (pendingForce)
        {
            flagsAToB = EntryBitsFor(kind);
        }

        if (kind == waypoints::LinkWalk)
        {
            unsigned int earnedBack = 0;
            const bool passesBack = PassesKindTest(kind, to, from, &earnedBack);
            Report("navgen:   walk back: %s\n", Verdict(passesBack));
            if (passesBack)
            {
                flagsBToA = earnedBack;
            }
            else if (pendingForce)
            {
                flagsBToA = 0;
            }
        }
        else if (kind == waypoints::LinkLadder)
        {
            flagsBToA = flagsAToB;
        }
        probeVerbose = false;

        if (flagsAToB == waypoints::linkIndexMask && flagsBToA == waypoints::linkIndexMask)
        {
            Report("navgen: addlink refused: the %s test failed; add force to write it anyway\n", waypoints::KindName(kind));
            return;
        }
        if (!waypoints::EditAddLinkKind(a, b, flagsAToB, flagsBToA))
        {
            Report("navgen: addlink failed (a node is at the link cap of %d)\n", waypoints::maxFileLinks);
            return;
        }

        SaveActiveGraph(mapName);
        const char* ways = "one way";
        if (flagsAToB != waypoints::linkIndexMask && flagsBToA != waypoints::linkIndexMask)
        {
            ways = "both ways";
        }
        Report("navgen: link %d -> %d written %s and saved\n", a, b, ways);
    }


    static constexpr int verifyConsoleCap = 40;

    static void VerifyGraph()
    {
        if (!waypoints::IsLoaded())
        {
            Report("navgen: verify: no graph loaded\n");
            return;
        }

        const int tracesBefore = traceCount;
        int checked[5] = {};
        int failed[5] = {};
        int failures = 0;
        const int count = waypoints::Count();
        for (int i = 0; i < count; ++i)
        {
            for (int c = 0; c < waypoints::ChildCount(i); ++c)
            {
                const int child = waypoints::ChildAt(i, c);
                const int kind = waypoints::KindOf(i, child);
                const float* from = waypoints::Origin(i);
                const float* to = waypoints::Origin(child);
                ++checked[kind];

                unsigned int flags = 0;
                if (PassesKindTest(kind, from, to, &flags))
                {
                    continue;
                }
                ++failed[kind];
                ReportCapped(failures, verifyConsoleCap,
                             "navgen:   %s %d -> %d FAILED: %.0f %.0f %.0f -> %.0f %.0f %.0f\n",
                             waypoints::KindName(kind), i, child, from[0], from[1], from[2], to[0], to[1], to[2]);
                ++failures;
            }
        }

        Report("navgen: verify: %d link(s) checked, %d failed: walk %d of %d, mantle %d of %d, drop %d of %d, "
               "ladder %d of %d, jump %d of %d; %d traces\n",
               checked[0] + checked[1] + checked[2] + checked[3] + checked[4], failures,
               failed[0], checked[0], failed[1], checked[1], failed[2], checked[2],
               failed[3], checked[3], failed[4], checked[4], traceCount - tracesBefore);
        const char* stale = "";
        if (IsLoadedStale())
        {
            stale = " (stale)";
        }
        Report("navgen: file gen rev %d, generator %d%s\n", LoadedRevision(), generatorRevision, stale);
    }


    void ApplyQueuedEdits(const char* mapName)
    {
        if (!pendingEdit || !mapName || !*mapName)
        {
            return;
        }
        const int editType = pendingEdit.exchange(PendingNone);

        if (editType == PendingProbe || editType == PendingWorldCheck
            || editType == PendingVerify || editType == PendingAddLink)
        {
            ReportBegin(mapName, true);
            if (editType == PendingProbe)
            {
                RunProbe();
            }
            else if (editType == PendingWorldCheck)
            {
                CheckWorldReader(pendingA);
            }
            else if (editType == PendingVerify)
            {
                VerifyGraph();
            }
            else
            {
                ApplyAddLink(mapName);
            }
            ReportEnd();
            return;
        }

        bool applied = false;
        switch (editType)
        {
        case PendingDelNode:
            applied = waypoints::EditDeleteNode(pendingA);
            break;
        case PendingKillLink:
            applied = waypoints::EditRemoveLink(pendingA, pendingB);
            break;
        case PendingAddNode:
        {
            const int added = waypoints::EditAddNode(HostOrigin());
            applied = added >= 0;
            if (applied)
            {
                Report("navgen: added node %d at your feet\n", added);
            }
            break;
        }
        case PendingSetNode:
            applied = waypoints::EditSetType(pendingA, pendingType);
            break;
        case PendingMoveNode:
            applied = waypoints::EditMoveNode(pendingA, HostOrigin());
            if (applied)
            {
                Report("navgen: moved node %d to your feet\n", pendingA);
            }
            break;
        default:
            break;
        }

        if (applied)
        {
            SaveActiveGraph(mapName);
            Report("navgen: edit applied and saved\n");
        }
        else
        {
            Report("navgen: edit failed (bad id, or no graph loaded)\n");
        }
    }
}
