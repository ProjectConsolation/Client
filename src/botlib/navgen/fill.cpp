#include "botlib/navgen/internal.h"
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace qos::bots::navgen
{
    static constexpr int maxSpawnClasses = 32;
    static constexpr float sillDepth = 22.0f;


    struct SeedDrop
    {
        static constexpr float depth = 512.0f;
        static constexpr float max   = 96.0f;
    };

    static constexpr float directions[8][2] = {
        { 1.0f, 0.0f }, { -1.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, -1.0f },
        { 0.7071f, 0.7071f }, { 0.7071f, -0.7071f },
        { -0.7071f, 0.7071f }, { -0.7071f, -0.7071f },
    };


    float seedPositions[NavLimits::seeds][3];
    bool seedIsObjective[NavLimits::seeds];
    int seedCount = 0;
    int playerSeedCount = 0;

    enum SeedGate
    {
        SeedGateNone = 0,
        SeedGateNoFloor,
        SeedGateInClip,
        SeedGateSlope,
        SeedGateNoBodyFit,
        SeedGateHurt,
        SeedGateCap,
        SeedGateAbove,
        SeedGateFarBelow,
        SeedGateCount,
    };

    static constexpr float seedRiseFree = 1.0e9f;

    static int seedGateCounts[SeedGateCount];

    static const char* SeedGateName(int gate)
    {
        static const char* const nameTable[SeedGateCount] = {
            "placed", "no floor", "inside clip", "slope", "no body fit", "in a hurt volume", "raw node cap",
            "only floor is on something above it", "nearest floor is too far below",
        };
        return nameTable[gate];
    }


    static int fillCandidates = 0;
    static int fillExisting = 0;
    static int fillNoFloor = 0;
    static int fillNoFooting = 0;
    static int fillNoShoulder = 0;
    static int fillInHurt = 0;
    static int fillNoWay = 0;
    static int fillShoulderShifted = 0;
    static int fillDoorways = 0;
    static int fillReverseDrops = 0;
    static int fillPathFooted = 0;
    static int fillCeilingShifted = 0;
    static int fillJumpMantles = 0;
    static constexpr int pathFootedShown = 60;

    void ReportFillStats()
    {
        Report("navgen: fill candidates %d: %d onto existing nodes, %d no floor, %d no footing, "
               "%d no shoulder room (%d more placed off the lattice), %d in a hurt volume, %d neither walkable nor droppable, "
               "%d doorway(s) threaded, %d reverse drop(s), %d on path footing only, %d shifted beside a low ceiling\n",
               fillCandidates, fillExisting, fillNoFloor, fillNoFooting, fillNoShoulder, fillShoulderShifted,
               fillInHurt, fillNoWay, fillDoorways, fillReverseDrops, fillPathFooted, fillCeilingShifted);
        Report("navgen: fill links: %d hop(s), %d slide-down(s), %d ladder(s); mantle probe: %d face(s), "
               "%d without a mantle flag, %d walkable slope(s), %d with no floor up to the face, "
               "%d with a wall between the face and a deeper ledge, %d link(s) of which %d over, %d from a jump\n",
               statHopLinks, statSlideLinks, statLadderLinks, statMantleFaces, statMantleUnflagged,
               statMantleSlopes, statMantleNoApproach, statMantleWalled, statMantleLinks, statMantleOver,
               fillJumpMantles);
        Report("navgen: ladder probe: %d face(s) seen, %d without an exit floor, %d the body cannot climb or step off, %d link(s) of which %d need a jump to grab\n",
               statLadderFaces, statLadderNoTop, statLadderBlocked, statLadderLinks, statLadderJumpLinks);
    }


    struct SeedExtreme
    {
        bool isSet;
        char label[48];
        float origin[3];
        float floorZ;
    };
    static SeedExtreme lowestSeed;
    static SeedExtreme highestSeed;

    static void NoteSeedExtreme(const char* label, const float* origin, float floorZ)
    {
        SeedExtreme* const slots[2] = { &lowestSeed, &highestSeed };
        for (int i = 0; i < 2; ++i)
        {
            SeedExtreme& slot = *slots[i];
            if (slot.isSet && (i == 0 ? floorZ >= slot.floorZ : floorZ <= slot.floorZ))
            {
                continue;
            }
            slot.isSet = true;
            std::strncpy(slot.label, label, sizeof(slot.label) - 1);
            slot.label[sizeof(slot.label) - 1] = 0;
            slot.origin[0] = origin[0];
            slot.origin[1] = origin[1];
            slot.origin[2] = origin[2];
            slot.floorZ = floorZ;
        }
    }

    static void RecordSeedPosition(const float* origin, bool isObjective)
    {
        if (seedCount < NavLimits::seeds)
        {
            seedPositions[seedCount][0] = origin[0];
            seedPositions[seedCount][1] = origin[1];
            seedPositions[seedCount][2] = origin[2];
            seedIsObjective[seedCount] = isObjective;
            ++seedCount;
        }
    }

    static int AddNodeOutsideHurt(const GroundHit& ground, float x, float y)
    {
        const float point[3] = { x, y, ground.z };
        if (IsInHurtVolume(point))
        {
            ++fillInHurt;
            return -1;
        }
        return AddNode(ground, x, y);
    }


    static GroundHit FitBodyOnSlope(float x, float y, const GroundHit& ray)
    {
        GroundHit hit = ray;

        float slopeNormal = ray.rayNormalZ;
        if (slopeNormal < 0.35f)
        {
            slopeNormal = 0.35f;
        }
        const float slopeTan = std::sqrt(1.0f / (slopeNormal * slopeNormal) - 1.0f);
        const float lifts[2] = { 1.0f, 1.0f + Hull::halfWidth * slopeTan };
        static const float halfHeights[2] = { Hull::standHalfHeight, Hull::crouchHalfHeight };

        for (const float lift : lifts)
        {
            for (const float halfHeight : halfHeights)
            {
                const Bounds bounds = { { 0.0f, 0.0f, halfHeight }, { Hull::halfWidth, Hull::halfWidth, halfHeight } };
                const float start[3] = { x, y, ray.rayZ + lift };
                const float end[3] = { x, y, ray.rayZ - 2.0f };
                float normalZ = 0.0f;
                const float fraction = TraceWorld(start, end, &bounds, &normalZ);
                if (fraction < 0.001f || fraction >= 1.0f)
                {
                    continue;
                }

                hit.isValid = true;
                hit.needsCrouch = halfHeight == Hull::crouchHalfHeight;
                hit.z = start[2] + (end[2] - start[2]) * fraction;
                hit.normalZ = normalZ;
                return hit;
            }
        }
        return hit;
    }

    static GroundHit SnapSeed(float x, float y, float z, int* outGate)
    {
        const int missBefore = statRayMiss;
        const GroundHit ground = SnapToGround(x, y, z, SeedDrop::depth);
        if (ground.isValid)
        {
            *outGate = SeedGateNone;
            return ground;
        }
        if (ground.isSlope)
        {
            *outGate = SeedGateSlope;
            return FitBodyOnSlope(x, y, ground);
        }
        if (ground.isRayStartSolid)
        {
            *outGate = SeedGateInClip;
        }
        else if (statRayMiss != missBefore)
        {
            *outGate = SeedGateNoFloor;
        }
        else
        {
            *outGate = SeedGateNoBodyFit;
        }
        return ground;
    }

    static GroundHit SnapSeedUpTo(float x, float y, float z, float riseMax, int* outGate)
    {
        GroundHit ground = SnapSeed(x, y, z, outGate);
        if (ground.isValid && ground.z > z + riseMax)
        {
            ground.isValid = false;
            *outGate = SeedGateAbove;
        }
        else if (ground.isValid && ground.z < z - SeedDrop::max)
        {
            ground.isValid = false;
            *outGate = SeedGateFarBelow;
        }
        return ground;
    }

    static bool PlaceSeedNode(const float* origin, bool isSeed, bool isPlayerSeed, float riseMax, int* outGate,
                              float* outDrop)
    {
        *outDrop = 0.0f;
        float x = origin[0];
        float y = origin[1];
        int gate = SeedGateNone;
        GroundHit ground = SnapSeedUpTo(x, y, origin[2], riseMax, &gate);

        for (const float radius : Seeding::ringRadius)
        {
            for (const float* direction : directions)
            {
                if (ground.isValid)
                {
                    break;
                }
                const float ringX = origin[0] + direction[0] * radius;
                const float ringY = origin[1] + direction[1] * radius;
                int ringGate = SeedGateNone;
                const GroundHit ringGround = SnapSeedUpTo(ringX, ringY, origin[2], riseMax, &ringGate);
                if (ringGround.isValid)
                {
                    ground = ringGround;
                    x = ringX;
                    y = ringY;
                }
            }
        }
        if (!ground.isValid)
        {
            *outGate = gate;
            return false;
        }
        *outDrop = origin[2] - ground.z;

        const int existing = FindNearbyNode(x, y, ground.z);
        if (existing >= 0)
        {
            if (isSeed)
            {
                rawNodes[existing].isSeed = true;
            }
            if (isPlayerSeed)
            {
                rawNodes[existing].isPlayerSeed = true;
            }
            *outGate = SeedGateNone;
            return true;
        }

        const float point[3] = { x, y, ground.z };
        if (IsInHurtVolume(point))
        {
            *outGate = SeedGateHurt;
            return false;
        }
        const int added = AddNode(ground, x, y);
        if (added < 0)
        {
            *outGate = SeedGateCap;
            return false;
        }
        rawNodes[added].isSeed = isSeed;
        rawNodes[added].isPlayerSeed = isPlayerSeed;
        *outGate = SeedGateNone;
        return true;
    }


    void SeedGraph()
    {
        seedCount = 0;
        playerSeedCount = 0;
        lowestSeed = {};
        highestSeed = {};
        fillCandidates = 0;
        fillExisting = 0;
        fillNoFloor = 0;
        fillNoFooting = 0;
        fillNoShoulder = 0;
        fillInHurt = 0;
        fillNoWay = 0;
        fillShoulderShifted = 0;
        fillDoorways = 0;
        fillReverseDrops = 0;
        fillPathFooted = 0;
        fillCeilingShifted = 0;
        fillJumpMantles = 0;
        for (int gate = 0; gate < SeedGateCount; ++gate)
        {
            seedGateCounts[gate] = 0;
        }

        ScanWorldEntities();
        SuppressDynamicSolids(true);

        struct ClassCount
        {
            char name[48];
            int count;
        };
        ClassCount classCounts[maxSpawnClasses] = {};
        int classCount = 0;
        int spawnCount = 0;
        int spawnRefused = 0;
        int spawnsHanging = 0;

        for (int entity = 0; entity < MAX_GENTITIES; ++entity)
        {
            const gentity_t* raw = &g_entities[entity];
            const unsigned short classId = raw->classname;
            if (!classId)
            {
                continue;
            }
            const char* classname = ClassnameText(classId);
            if (std::strncmp(classname, "mp_", 3) != 0 || !std::strstr(classname, "spawn"))
            {
                continue;
            }

            int slot = -1;
            for (int i = 0; i < classCount; ++i)
            {
                if (std::strcmp(classCounts[i].name, classname) == 0)
                {
                    slot = i;
                    break;
                }
            }
            if (slot < 0 && classCount < maxSpawnClasses)
            {
                slot = classCount++;
                std::strncpy(classCounts[slot].name, classname, sizeof(classCounts[slot].name) - 1);
            }
            if (slot >= 0)
            {
                ++classCounts[slot].count;
            }

            const float* origin = raw->r.currentOrigin;
            ++spawnCount;

            int gate = SeedGateNone;
            float drop = 0.0f;
            const bool isPlaced = PlaceSeedNode(origin, true, false, seedRiseFree, &gate, &drop);
            const float dropped[3] = { origin[0], origin[1], origin[2] - drop };
            RecordSeedPosition(dropped, false);
            if (isPlaced)
            {
                NoteSeedExtreme(classname, origin, origin[2] - drop);
                if (drop > NavMove::stepUpMax)
                {
                    ++spawnsHanging;
                    ReportCapped(spawnsHanging - 1, 8,
                                 "navgen:   spawn %s at %.0f %.0f %.0f hangs %.0f above its floor, seeded and counted at the floor\n",
                                 classname, origin[0], origin[1], origin[2], drop);
                }
                continue;
            }
            ++spawnRefused;
            ++seedGateCounts[gate];
            ReportCapped(spawnRefused - 1, 8, "navgen:   spawn %s at %.0f %.0f %.0f refused: %s\n",
                         classname, origin[0], origin[1], origin[2], SeedGateName(gate));
        }

        int objectiveSeeds = 0;
        for (int i = 0; i < ObjectiveCount(); ++i)
        {
            const float* position = ObjectivePosition(i);

            int gate = SeedGateNone;
            float drop = 0.0f;
            const bool isPlaced = PlaceSeedNode(position, true, false, NavMove::stepUpMax, &gate, &drop);
            const float dropped[3] = { position[0], position[1], position[2] - drop };
            RecordSeedPosition(dropped, true);
            if (isPlaced)
            {
                NoteSeedExtreme(ObjectiveName(i), position, position[2] - drop);
                ++objectiveSeeds;
                continue;
            }
            Report("navgen:   objective %s at %.0f %.0f %.0f refused: %s\n",
                   ObjectiveName(i), position[0], position[1], position[2], SeedGateName(gate));
        }

        const int numClients = BotMaxClients();
        for (int i = 0; i < numClients; ++i)
        {
            const client_t* client = &svs->clients[i];
            if (client->state != CS_ACTIVE)
            {
                continue;
            }
            const gentity_t* entity = EntityOf(client);
            if (!entity)
            {
                continue;
            }
            const gclient_t* gclient = entity->client;
            if (!gclient || gclient->sess.sessionState != 0)
            {
                continue;
            }
            if (entity->health <= 0)
            {
                continue;
            }

            const playerState_t* playerState = SV_GetPlayerstateForClientNum(i);
            int gate = SeedGateNone;
            float drop = 0.0f;
            if (PlaceSeedNode(playerState->origin, false, true, seedRiseFree, &gate, &drop))
            {
                ++playerSeedCount;
            }
        }

        Report("navgen: %d seed node(s) from %d spawn(s), %d objective(s) and %d player(s); "
               "%d spawn(s) refused: %d no floor, %d inside clip, %d slope, %d no body fit, %d in a hurt volume, "
               "%d at the raw cap, %d over a void\n",
               rawCount, spawnCount, ObjectiveCount(), playerSeedCount, spawnRefused,
               seedGateCounts[SeedGateNoFloor], seedGateCounts[SeedGateInClip], seedGateCounts[SeedGateSlope],
               seedGateCounts[SeedGateNoBodyFit], seedGateCounts[SeedGateHurt], seedGateCounts[SeedGateCap],
               seedGateCounts[SeedGateFarBelow]);
        Report("navgen: %d spawn(s) hang more than a step above their floor; seeded and counted at the floor\n",
               spawnsHanging);
        for (int i = 0; i < classCount; ++i)
        {
            Report("navgen:   %d x %s\n", classCounts[i].count, classCounts[i].name);
        }
        Report("navgen: %d objective seed(s) from %d objective(s)\n", objectiveSeeds, ObjectiveCount());
        Report("navgen: %d player seed(s)\n", playerSeedCount);
        for (const SeedExtreme* slot : { &lowestSeed, &highestSeed })
        {
            if (slot->isSet)
            {
                Report("navgen: %s seed: %s at %.0f %.0f %.0f, on a floor at %.0f\n",
                       slot == &lowestSeed ? "lowest" : "highest", slot->label,
                       slot->origin[0], slot->origin[1], slot->origin[2], slot->floorZ);
            }
        }
    }


    static void MantleProbe(int nodeIndex, const float* from, float dirX, float dirY)
    {
        const MantleGeometry geometry = ProbeMantle(from, dirX, dirY);
        if (!geometry.isValid)
        {
            return;
        }

        const float sillX = from[0] + dirX * (geometry.faceDistance + geometry.ledgeDepth);
        const float sillY = from[1] + dirY * (geometry.faceDistance + geometry.ledgeDepth);
        const float* landing = geometry.landing;
        const float sillDx = landing[0] - sillX;
        const float sillDy = landing[1] - sillY;
        const bool isVault = geometry.isOver && (sillDx * sillDx + sillDy * sillDy) > 1.0f;

        int target = FindNearbyNodeWithin(landing[0], landing[1], landing[2], NodeDedup::ledgeHeight);
        if (target < 0)
        {
            const bool isSill = !isVault && geometry.ledgeDepth <= sillDepth;
            if (!isSill && !geometry.hasFooting)
            {
                ++fillNoFooting;
                return;
            }

            GroundHit ground = {};
            ground.isValid = true;
            ground.needsCrouch = geometry.needsCrouch;
            ground.z = landing[2];
            ground.rayZ = landing[2];
            ground.normalZ = geometry.ledgeNormalZ;
            ground.rayNormalZ = geometry.ledgeNormalZ;
            target = AddNodeOutsideHurt(ground, landing[0], landing[1]);
            if (target < 0)
            {
                return;
            }
        }
        if (target == nodeIndex || HasLink(nodeIndex, target))
        {
            return;
        }

        unsigned char flags = 0;
        if (isVault)
        {
            flags = RawLinkOver;
            ++statMantleOver;
        }
        if (geometry.needsJump)
        {
            flags |= RawLinkJumpFirst;
            ++fillJumpMantles;
        }
        AddLink(nodeIndex, target, waypoints::LinkMantle, flags);
        ++statMantleLinks;

        if (HasLink(target, nodeIndex) || LinkIfWalkable(target, nodeIndex))
        {
            return;
        }
        if (CanDrop(rawNodes[target].origin, rawNodes[nodeIndex].origin))
        {
            AddLink(target, nodeIndex, waypoints::LinkDrop);
            ++fillReverseDrops;
        }
    }


    static void LadderProbe(int nodeIndex, const float* from, float dirX, float dirY)
    {
        LadderHit ladder = {};
        if (!FindLadder(from, dirX, dirY, &ladder))
        {
            return;
        }

        int bottom = nodeIndex;
        if (Distance2(ladder.bottom, from) > NodeDedup::radius)
        {
            int foot = FindNearbyNode(ladder.bottom[0], ladder.bottom[1], from[2]);
            if (foot < 0)
            {
                const GroundHit ground = SnapToGround(ladder.bottom[0], ladder.bottom[1], from[2], 40.0f);
                if (!ground.isValid)
                {
                    return;
                }
                foot = AddNodeOutsideHurt(ground, ladder.bottom[0], ladder.bottom[1]);
                if (foot < 0)
                {
                    return;
                }
            }
            if (foot != nodeIndex && !HasLink(nodeIndex, foot))
            {
                if (!LinkIfWalkable(nodeIndex, foot))
                {
                    return;
                }
                LinkIfWalkable(foot, nodeIndex);
            }
            bottom = foot;
        }

        int top = FindNearbyNodeWithin(ladder.top[0], ladder.top[1], ladder.top[2], NodeDedup::ledgeHeight);
        if (top < 0)
        {
            GroundHit ground = SnapToGround(ladder.top[0], ladder.top[1], ladder.top[2], 20.0f);
            if (!ground.isValid || std::fabs(ground.z - ladder.top[2]) > NavMove::stepUpMax)
            {
                ground = {};
                ground.isValid = true;
                ground.z = ladder.top[2];
                ground.rayZ = ladder.top[2];
                ground.normalZ = NavMove::walkableNormal;
                ground.rayNormalZ = NavMove::walkableNormal;
            }
            top = AddNodeOutsideHurt(ground, ladder.top[0], ladder.top[1]);
            if (top < 0)
            {
                return;
            }
        }
        if (top == bottom || HasLink(bottom, top))
        {
            return;
        }

        AddLink(bottom, top, waypoints::LinkLadder);
        AddLink(top, bottom, waypoints::LinkLadder);
        ++statLadderLinks;
        if (ladder.needsJump)
        {
            ++statLadderJumpLinks;
        }
    }


    static void JoinNeighbour(int nodeIndex, int neighbour)
    {
        if (neighbour != nodeIndex && !HasLink(nodeIndex, neighbour))
        {
            LinkIfWalkable(nodeIndex, neighbour);
            LinkIfWalkable(neighbour, nodeIndex);
        }
    }


    static bool TryHop(int fromNode, int toNode)
    {
        const float* from = rawNodes[fromNode].origin;
        const float* to = rawNodes[toNode].origin;
        const float rise = to[2] - from[2];
        if (rise <= NavMove::stepUpMax || rise > NavMove::hopRiseMax || HasLink(fromNode, toNode))
        {
            return false;
        }
        if (!CanHop(from, to))
        {
            return false;
        }
        AddLink(fromNode, toNode, waypoints::LinkJump);
        ++statHopLinks;
        return true;
    }


    struct DoorProbe
    {
        static constexpr float offsets[6] = { 8.0f, -8.0f, 16.0f, -16.0f, 24.0f, -24.0f };
        static constexpr float depth      = 8.0f;
    };

    static bool TryDoorway(int nodeIndex, const float* from, const float* direction)
    {
        const Bounds bounds = { { 0.0f, 0.0f, Hull::standHalfHeight }, { Hull::halfWidth, Hull::halfWidth, Hull::standHalfHeight } };
        const float start[3] = { from[0], from[1], from[2] + NavMove::groundLift + NavMove::stepUpMax };
        const float end[3] = { from[0] + direction[0] * NavGrid::step, from[1] + direction[1] * NavGrid::step, start[2] };
        const float fraction = TraceWorld(start, end, &bounds, nullptr);
        if (fraction >= 1.0f)
        {
            return false;
        }
        const float wallDistance = fraction * NavGrid::step + Hull::halfWidth;
        if (wallDistance < 8.0f)
        {
            return false;
        }

        const float perpX = -direction[1];
        const float perpY = direction[0];
        for (const float offset : DoorProbe::offsets)
        {
            const float x = from[0] + perpX * offset + direction[0] * (wallDistance + DoorProbe::depth);
            const float y = from[1] + perpY * offset + direction[1] * (wallDistance + DoorProbe::depth);
            if (FindNearbyNode(x, y, from[2]) >= 0)
            {
                continue;
            }
            const GroundHit ground = SnapToGround(x, y, from[2], 40.0f);
            if (!ground.isValid)
            {
                continue;
            }
            const float threshold[3] = { x, y, ground.z };
            if (IsInHurtVolume(threshold))
            {
                continue;
            }
            unsigned char flags = 0;
            bool isHop = false;
            if (!CanWalk(from, threshold))
            {
                const float rise = ground.z - from[2];
                if (CanWalkCrouched(from, threshold))
                {
                    flags = RawLinkCrouch;
                }
                else if (rise > NavMove::stepUpMax && rise <= NavMove::hopRiseMax && CanHop(from, threshold))
                {
                    isHop = true;
                }
                else
                {
                    continue;
                }
            }

            const int added = AddNode(ground, x, y);
            if (added < 0)
            {
                return false;
            }
            if (isHop)
            {
                AddLink(nodeIndex, added, waypoints::LinkJump);
                ++statHopLinks;
            }
            else
            {
                AddLink(nodeIndex, added, waypoints::LinkWalk, flags);
            }
            LinkIfWalkable(added, nodeIndex);
            return true;
        }
        return false;
    }


    void ExpandNode(int nodeIndex)
    {
        const float* from = rawNodes[nodeIndex].origin;

        for (const float* direction : directions)
        {
            ++fillCandidates;
            MantleProbe(nodeIndex, from, direction[0], direction[1]);
            LadderProbe(nodeIndex, from, direction[0], direction[1]);

            float x = std::round((from[0] + direction[0] * NavGrid::step) / NavGrid::step) * NavGrid::step;
            float y = std::round((from[1] + direction[1] * NavGrid::step) / NavGrid::step) * NavGrid::step;

            const int existing = FindNearbyNode(x, y, from[2]);
            if (existing >= 0)
            {
                ++fillExisting;
                if (existing == nodeIndex || HasLink(nodeIndex, existing))
                {
                    continue;
                }
                if (LinkIfWalkable(nodeIndex, existing))
                {
                    if (!HasLink(existing, nodeIndex) && !LinkIfWalkable(existing, nodeIndex))
                    {
                        const float* reverse = rawNodes[existing].origin;
                        if (CanSlideDown(reverse, from) || CanDropDeep(reverse, from))
                        {
                            AddLink(existing, nodeIndex, waypoints::LinkDrop);
                            ++fillReverseDrops;
                        }
                    }
                }
                else if (!TryHop(nodeIndex, existing) && TryDoorway(nodeIndex, from, direction))
                {
                    ++fillDoorways;
                }

                const bool isParentOffLattice =
                    std::fabs(from[0] - std::round(from[0] / NavGrid::step) * NavGrid::step) >= 4.0f
                    || std::fabs(from[1] - std::round(from[1] / NavGrid::step) * NavGrid::step) >= 4.0f;
                if (isParentOffLattice)
                {
                    const GroundHit lattice = SnapToGround(x, y, from[2], 80.0f);
                    if (!lattice.isValid && lattice.isRayStartSolid)
                    {
                        float shiftedX = x;
                        float shiftedY = y;
                        const GroundHit shifted = SnapBesideSolid(x, y, from[2], from, &shiftedX, &shiftedY);
                        const int near = FindNearbyNode(shiftedX, shiftedY, shifted.z);
                        const bool isFree = near < 0
                            || (near == nodeIndex && std::fabs(shifted.z - from[2]) > NavMove::stepUpMax
                                && FindOtherNearbyNode(shiftedX, shiftedY, shifted.z, nodeIndex) < 0);
                        if (shifted.isValid && isFree)
                        {
                            const int added = AddNodeOutsideHurt(shifted, shiftedX, shiftedY);
                            if (added >= 0)
                            {
                                LinkIfWalkable(nodeIndex, added);
                                LinkIfWalkable(added, nodeIndex);
                                ++fillCeilingShifted;
                            }
                        }
                    }
                }
                continue;
            }

            GroundHit ground = SnapToGround(x, y, from[2], 80.0f);
            const bool isOffLatticeParent =
                std::fabs(from[0] - std::round(from[0] / NavGrid::step) * NavGrid::step) >= 4.0f
                || std::fabs(from[1] - std::round(from[1] / NavGrid::step) * NavGrid::step) >= 4.0f;
            bool isLatticePointLost = !ground.isValid && ground.isRayStartSolid;
            if (isOffLatticeParent)
            {
                if (!ground.isValid)
                {
                    isLatticePointLost = true;
                }
                else if (ground.z - from[2] > NavMove::hopRiseMax)
                {
                    isLatticePointLost = true;
                }
            }
            if (isLatticePointLost)
            {
                float shiftedX = x;
                float shiftedY = y;
                const GroundHit shifted = SnapBesideSolid(x, y, from[2], from, &shiftedX, &shiftedY);
                if (shifted.isValid)
                {
                    x = shiftedX;
                    y = shiftedY;
                    ground = shifted;
                    ++fillCeilingShifted;
                }
            }
            const bool isBankAhead = ground.isSlope;
            bool isDrop = false;
            if (!ground.isValid)
            {
                ground = SnapToGround(x, y, from[2] - 100.0f, 220.0f);
                isDrop = true;
            }

            for (float reach = 1.5f; !ground.isValid && reach <= 2.0f; reach += 0.5f)
            {
                x = from[0] + direction[0] * NavGrid::step * reach;
                y = from[1] + direction[1] * NavGrid::step * reach;
                ground = SnapToGround(x, y, from[2] - 100.0f, 220.0f);
                isDrop = true;
            }

            bool isSlide = false;
            if (!ground.isValid && isBankAhead)
            {
                for (int step = 3; step <= Seeding::slideReachSteps; ++step)
                {
                    x = from[0] + direction[0] * NavGrid::step * static_cast<float>(step);
                    y = from[1] + direction[1] * NavGrid::step * static_cast<float>(step);
                    ground = SnapToGround(x, y, from[2] - 100.0f, 220.0f);
                    if (ground.isValid)
                    {
                        isSlide = true;
                        break;
                    }
                    if (!ground.isSlope)
                    {
                        break;
                    }
                }
            }
            if (!ground.isValid)
            {
                if (TryDoorway(nodeIndex, from, direction))
                {
                    ++fillDoorways;
                }
                else
                {
                    ++fillNoFloor;
                }
                continue;
            }

            int lower = FindNearbyNode(x, y, ground.z);
            if (lower == nodeIndex && std::fabs(ground.z - from[2]) > NavMove::stepUpMax)
            {
                lower = FindOtherNearbyNode(x, y, ground.z, nodeIndex);
            }
            if (lower >= 0)
            {
                ++fillExisting;
                if (lower == nodeIndex)
                {
                    continue;
                }
                bool isJoined = HasLink(nodeIndex, lower);
                if (!isJoined)
                {
                    isJoined = LinkIfWalkable(nodeIndex, lower);
                }
                if (!HasLink(lower, nodeIndex))
                {
                    LinkIfWalkable(lower, nodeIndex);
                }
                if (!isJoined)
                {
                    isJoined = TryHop(nodeIndex, lower);
                }
                if (!isJoined && !isSlide && CanDropDeep(from, rawNodes[lower].origin))
                {
                    AddLink(nodeIndex, lower, waypoints::LinkDrop);
                    isJoined = true;
                }
                if (!isJoined && isBankAhead && CanSlideDown(from, rawNodes[lower].origin))
                {
                    AddLink(nodeIndex, lower, waypoints::LinkDrop);
                    ++statSlideLinks;
                    isJoined = true;
                }
                if (!isJoined && TryDoorway(nodeIndex, from, direction))
                {
                    ++fillDoorways;
                }
                continue;
            }

            if (!HasSolidFooting(x, y, ground.z))
            {
                if (!HasPathFooting(x, y, ground.z))
                {
                    ++fillNoFooting;
                    continue;
                }
                ++fillPathFooted;
                if (fillPathFooted <= pathFootedShown)
                {
                    ReportFile("navgen:   path footing admits %.0f %.0f %.0f (strict refused)\n", x, y, ground.z);
                }
            }
            float pushX = 0.0f;
            float pushY = 0.0f;
            if (!HasShoulderRoom(x, y, ground.z, ground.needsCrouch, &pushX, &pushY))
            {
                bool hasRoom = false;
                for (float push = 12.0f; push <= 24.0f && !hasRoom; push += 12.0f)
                {
                    const float shiftedX = x + pushX * push;
                    const float shiftedY = y + pushY * push;
                    const int neighbour = FindNearbyNode(shiftedX, shiftedY, ground.z);
                    if (neighbour >= 0)
                    {
                        JoinNeighbour(nodeIndex, neighbour);
                        break;
                    }
                    const GroundHit shifted = SnapToGround(shiftedX, shiftedY, from[2], 80.0f);
                    if (!shifted.isValid || !HasPathFooting(shiftedX, shiftedY, shifted.z)
                        || !HasShoulderRoom(shiftedX, shiftedY, shifted.z, shifted.needsCrouch))
                    {
                        continue;
                    }
                    const int landed = FindNearbyNode(shiftedX, shiftedY, shifted.z);
                    if (landed >= 0)
                    {
                        JoinNeighbour(nodeIndex, landed);
                        break;
                    }
                    x = shiftedX;
                    y = shiftedY;
                    ground = shifted;
                    hasRoom = true;
                }
                if (!hasRoom)
                {
                    ++fillNoShoulder;
                    continue;
                }
                ++fillShoulderShifted;
            }
            const float candidate[3] = { x, y, ground.z };
            if (IsInHurtVolume(candidate))
            {
                ++fillInHurt;
                continue;
            }

            bool isWalkable = false;
            unsigned char walkFlags = 0;
            if (!isDrop)
            {
                isWalkable = CanWalk(from, candidate);
                if (!isWalkable && CanWalkCrouched(from, candidate))
                {
                    isWalkable = true;
                    walkFlags = RawLinkCrouch;
                }
            }
            if (isWalkable)
            {
                const int added = AddNode(ground, x, y);
                if (added >= 0)
                {
                    AddLink(nodeIndex, added, waypoints::LinkWalk, walkFlags);
                    LinkIfWalkable(added, nodeIndex);
                }
                continue;
            }

            const float rise = ground.z - from[2];
            if (!isDrop && rise > NavMove::stepUpMax && rise <= NavMove::hopRiseMax && CanHop(from, candidate))
            {
                const int added = AddNode(ground, x, y);
                if (added >= 0)
                {
                    AddLink(nodeIndex, added, waypoints::LinkJump);
                    ++statHopLinks;
                    LinkIfWalkable(added, nodeIndex);
                }
                continue;
            }

            if (!isSlide && CanDrop(from, candidate))
            {
                const int added = AddNode(ground, x, y);
                if (added >= 0)
                {
                    AddLink(nodeIndex, added, waypoints::LinkDrop);
                    LinkIfWalkable(added, nodeIndex);
                }
                continue;
            }

            if (isBankAhead && CanSlideDown(from, candidate))
            {
                const int added = AddNode(ground, x, y);
                if (added >= 0)
                {
                    AddLink(nodeIndex, added, waypoints::LinkDrop);
                    ++statSlideLinks;
                }
                continue;
            }

            if (TryDoorway(nodeIndex, from, direction))
            {
                ++fillDoorways;
                continue;
            }
            ++fillNoWay;
        }
    }
}
