#include "botlib/control/ai.h"
#include "botlib/control/walk_tuning.h"
#include "botlib/navgen/navgen.h"
#include "botlib/waypoints/waypoints.h"
#include <cmath>
#include <cstring>

namespace qos::bots
{
    static void ProbeLine(const PlayerView& self, float travelYaw, float heightAboveFeet,
                          float outStart[3], float outEnd[3])
    {
        const float rad = travelYaw / radToDeg;
        outStart[0] = self.eye[0];
        outStart[1] = self.eye[1];
        outStart[2] = self.feetZ + heightAboveFeet;
        outEnd[0] = outStart[0] + std::cos(rad) * Ledge::probeReach;
        outEnd[1] = outStart[1] + std::sin(rad) * Ledge::probeReach;
        outEnd[2] = outStart[2];
    }


    static bool BlockedAheadAt(const PlayerView& self, float travelYaw, float heightAboveFeet)
    {
        float start[3];
        float end[3];
        ProbeLine(self, travelYaw, heightAboveFeet, start, end);

        const Bounds bounds = { { 0.0f, 0.0f, 0.0f }, { 6.0f, 6.0f, 6.0f } };

        trace_t trace = {};
        BotTrace(&trace, start, end, &bounds, MASK_DEADSOLID);
        return trace.fraction < 1.0f;
    }


    static float ClearanceAt(const PlayerView& self, float yawDeg, float heightAboveFeet, float reach)
    {
        const float rad = yawDeg / radToDeg;
        const float start[3] = { self.eye[0], self.eye[1], self.feetZ + heightAboveFeet };
        const float end[3] = { start[0] + std::cos(rad) * reach, start[1] + std::sin(rad) * reach, start[2] };
        const Bounds bounds = { { 0.0f, 0.0f, 0.0f }, { 4.0f, 4.0f, 4.0f } };
        trace_t trace = {};
        BotTrace(&trace, start, end, &bounds, MASK_DEADSOLID);
        return trace.fraction * reach;
    }


    static bool BlockedAhead(const PlayerView& self, float travelYaw)
    {
        return BlockedAheadAt(self, travelYaw, 40.0f);
    }


    static int PickSteerSide(const PlayerView& self, float travelYaw, int lastSide)
    {
        const bool leftClear = !BlockedAhead(self, travelYaw + Steer::angleDeg);
        const bool rightClear = !BlockedAhead(self, travelYaw - Steer::angleDeg);
        if (leftClear != rightClear)
        {
            return leftClear ? 1 : -1;
        }
        if (lastSide == 0)
        {
            return (NextRand() & 1u) ? 1 : -1;
        }
        return leftClear ? lastSide : -lastSide;
    }


    static bool LowBlockerAhead(const PlayerView& self, float travelYaw)
    {
        const bool lowBlocked = BlockedAheadAt(self, travelYaw, 24.0f) || BlockedAheadAt(self, travelYaw, 40.0f);
        return lowBlocked && !BlockedAheadAt(self, travelYaw, 62.0f);
    }


    static bool MantleFaceAhead(const PlayerView& self, float travelYaw)
    {
        float start[3];
        float end[3];
        ProbeLine(self, travelYaw, 0.0f, start, end);
        return navgen::MantleFaceAhead(start, end, nullptr);
    }

    static int PickLadderShuffleSide(const PlayerView& self, float facingYaw)
    {
        const float rad = facingYaw / radToDeg;
        const float rightX = std::sin(rad);
        const float rightY = -std::cos(rad);
        const Bounds bounds = { { 0.0f, 0.0f, 0.0f }, { 12.0f, 12.0f, 4.0f } };
        for (const float offset : Ladder::shuffleOffsets)
        {
            for (int side = 1; side >= -1; side -= 2)
            {
                const float shift = offset * static_cast<float>(side);
                const float start[3] = { self.eye[0] + rightX * shift, self.eye[1] + rightY * shift, self.eye[2] };
                const float end[3] = { start[0], start[1], start[2] + Ladder::headroomUnits };
                trace_t trace = {};
                BotTrace(&trace, start, end, &bounds, MASK_DEADSOLID);
                if (trace.fraction >= 1.0f)
                {
                    return side;
                }
            }
        }
        return 0;
    }


    static bool IsClimberAbove(int clientNum, const PlayerView& self)
    {
        const int numClients = BotMaxClients();
        for (int other = 0; other < numClients; ++other)
        {
            if (other == clientNum)
            {
                continue;
            }
            const PlayerView view = ReadPlayerView(other);
            if (!view.isPlaying)
            {
                continue;
            }
            const float rise = view.feetZ - self.feetZ;
            if (DistanceSq2D(view.eye, self.eye) < Ladder::climberAboveUnits * Ladder::climberAboveUnits && rise > 0.0f
                && rise < Ladder::climberAboveRise)
            {
                return true;
            }
        }
        return false;
    }


    static bool ClearWalkTo(const PlayerView& self, const float* point);
    static bool IsNodeAvoided(const BotState& bot, int node, int now);


    static int PickWalkableStart(BotState& bot, const PlayerView& self, const float* feet, int preferred, int now)
    {
        if (ClearWalkTo(self, waypoints::Origin(preferred)))
        {
            return preferred;
        }
        int candidates[RouteSmoothing::startCandidateCount];
        float candidateSq[RouteSmoothing::startCandidateCount];
        int count = 0;
        for (int n = 0; n < waypoints::Count(); ++n)
        {
            if (n == preferred || waypoints::ChildCount(n) == 0 || IsNodeAvoided(bot, n, now))
            {
                continue;
            }
            const float distanceSq = GraphDistanceSq(feet, waypoints::Origin(n));
            if (distanceSq > RouteSmoothing::startSearchSq)
            {
                continue;
            }
            if (count == RouteSmoothing::startCandidateCount && distanceSq >= candidateSq[count - 1])
            {
                continue;
            }
            int slot = count;
            if (count == RouteSmoothing::startCandidateCount)
            {
                slot = RouteSmoothing::startCandidateCount - 1;
            }
            while (slot > 0 && candidateSq[slot - 1] > distanceSq)
            {
                candidates[slot] = candidates[slot - 1];
                candidateSq[slot] = candidateSq[slot - 1];
                --slot;
            }
            candidates[slot] = n;
            candidateSq[slot] = distanceSq;
            if (count < RouteSmoothing::startCandidateCount)
            {
                ++count;
            }
        }
        for (int k = 0; k < count; ++k)
        {
            if (ClearWalkTo(self, waypoints::Origin(candidates[k])))
            {
                return candidates[k];
            }
        }
        return preferred;
    }


    static bool ClearWalkTo(const PlayerView& self, const float* point)
    {
        static const float bodyHeights[3] = { 24.0f, 44.0f, 62.0f };
        const Bounds bounds = { { 0.0f, 0.0f, 0.0f }, { 18.0f, 18.0f, 8.0f } };

        for (const float height : bodyHeights)
        {
            const float start[3] = { self.eye[0], self.eye[1], self.feetZ + height };
            const float end[3] = { point[0], point[1], point[2] + height };
            trace_t trace = {};
            BotTrace(&trace, start, end, &bounds, MASK_DEADSOLID);
            if (trace.fraction < 1.0f)
            {
                return false;
            }
        }
        return true;
    }


    static void ApplyNodeStance(int node, BotInput& input)
    {
        switch (waypoints::TypeOf(node))
        {
        case waypoints::NodeCrouch:
            input.buttons |= BUTTON_CROUCH;
            break;
        case waypoints::NodeProne:
            input.buttons |= tuning.prone != 0 ? BUTTON_PRONE : BUTTON_CROUCH;
            break;
        case waypoints::NodeClimb:
            input.buttons |= BUTTON_JUMP;
            break;
        default:
            break;
        }
    }


    static bool PickLookPoint(int clientNum, const PlayerView& self, float travelYaw, float out[3])
    {
        BotState& bot = bots[clientNum];
        bool keepsLook = false;
        if (debugTick >= bot.lookRecheckTick && bot.lookNode > bot.pathIndex && bot.lookNode < bot.pathLength)
        {
            const float* current = waypoints::Origin(bot.path[bot.lookNode]);
            const float currentHead[3] = { current[0], current[1], current[2] + Vision::coverEyeRise };
            const float currentYaw = std::atan2(current[1] - self.eye[1], current[0] - self.eye[0]) * radToDeg;
            keepsLook = std::fabs(AngleDelta(travelYaw, currentYaw)) < WalkLook::coneDeg
                && SightLine(self.eye, currentHead, clientNum);
            if (keepsLook)
            {
                bot.lookRecheckTick = debugTick + WalkLook::recheckFrames;
            }
        }
        if (!keepsLook
            && (debugTick >= bot.lookRecheckTick || bot.lookNode <= bot.pathIndex || bot.lookNode >= bot.pathLength))
        {
            bot.lookRecheckTick = debugTick + WalkLook::recheckFrames;
            bot.lookNode = -1;

            const int low = bot.pathIndex + 1;
            int high = bot.pathIndex + WalkLook::aheadNodes;
            if (high > bot.pathLength - 1)
            {
                high = bot.pathLength - 1;
            }
            while (high > low && DistanceSq2D(self.eye, waypoints::Origin(bot.path[high])) > WalkLook::maxSq)
            {
                --high;
            }
            for (int attempt = 0; attempt < WalkLook::traces && high >= low; ++attempt)
            {
                const float* origin = waypoints::Origin(bot.path[high]);
                const float head[3] = { origin[0], origin[1], origin[2] + Vision::coverEyeRise };
                const float toYaw = std::atan2(origin[1] - self.eye[1], origin[0] - self.eye[0]) * radToDeg;
                const bool isAlongRoute = std::fabs(AngleDelta(travelYaw, toYaw)) < WalkLook::coneDeg;
                if (isAlongRoute && SightLine(self.eye, head, clientNum))
                {
                    bot.lookNode = high;
                    break;
                }
                if (high == low)
                {
                    break;
                }
                high = low + (high - low) / 2;
            }
        }

        if (bot.lookNode < 0)
        {
            return false;
        }
        const float* origin = waypoints::Origin(bot.path[bot.lookNode]);
        out[0] = origin[0];
        out[1] = origin[1];
        out[2] = origin[2] + Vision::coverEyeRise;
        return true;
    }


    static bool TryFindRevealPoint(int clientNum, float out[3])
    {
        const BotState& bot = bots[clientNum];
        const int here = AreaOfClient(clientNum);
        if (here < 0 || bot.pathIndex + 1 >= bot.pathLength)
        {
            return false;
        }
        int beyondArea = -1;
        for (int k = bot.pathIndex; k < bot.pathLength && k <= bot.pathIndex + Reveal::lookNodes; ++k)
        {
            const int area = waypoints::AreaOf(bot.path[k]);
            if (area >= 0 && area != here)
            {
                beyondArea = area;
                break;
            }
        }
        if (beyondArea < 0)
        {
            return false;
        }

        const float* corner = waypoints::Origin(bot.path[bot.pathIndex]);
        const float* ahead = waypoints::Origin(bot.path[bot.pathIndex + 1]);
        const float cornerYaw = std::atan2(ahead[1] - corner[1], ahead[0] - corner[0]) * radToDeg;
        const float minSq = Reveal::minUnits * Reveal::minUnits;
        const float maxSq = Reveal::maxUnits * Reveal::maxUnits;
        const int areaCount = waypoints::AreaCount();
        int best = -1;
        float bestSq = 0.0f;
        for (int area = 0; area < areaCount; ++area)
        {
            if (!waypoints::AreasSee(beyondArea, area) || waypoints::AreasSee(here, area))
            {
                continue;
            }
            const waypoints::AreaInfo* info = waypoints::AreaAt(area);
            if (info->memberCount < Reveal::minMembers)
            {
                continue;
            }
            const float* origin = waypoints::Origin(info->node);
            const float distanceSq = DistanceSq2D(corner, origin);
            if (distanceSq < minSq || distanceSq > maxSq || (best >= 0 && distanceSq >= bestSq))
            {
                continue;
            }
            const float yaw = std::atan2(origin[1] - corner[1], origin[0] - corner[0]) * radToDeg;
            if (std::fabs(AngleDelta(cornerYaw, yaw)) > Reveal::coneDeg)
            {
                continue;
            }
            best = area;
            bestSq = distanceSq;
        }
        if (best < 0)
        {
            return false;
        }
        const float* origin = waypoints::Origin(waypoints::AreaAt(best)->node);
        const float cornerEye[3] = { corner[0], corner[1], corner[2] + waypoints::standEyeRise };
        const float targetEye[3] = { origin[0], origin[1], origin[2] + waypoints::standEyeRise };
        if (navgen::TryFindOccludingEdge(cornerEye, targetEye, out))
        {
            out[2] = corner[2];
            return true;
        }
        out[0] = origin[0];
        out[1] = origin[1];
        out[2] = origin[2];
        return true;
    }


    static float GlanceYaw(int clientNum, const PlayerView& self, float baseYaw, int now)
    {
        BotState& bot = bots[clientNum];
        if (now < bot.glanceUntilTime)
        {
            return bot.glanceYawDeg;
        }
        if (now < bot.glanceNextTime)
        {
            return 0.0f;
        }

        bot.glanceNextTime = now + IrandMs(Glance::gapMinMs, Glance::gapMaxMs);
        if (!RollPercent(ScaleByTrait(tuning.glance, 100 - bot.personality.sightDiscipline)))
        {
            return 0.0f;
        }

        float threatYaw = 0.0f;
        if (RollPercent(threatGlancePercentBySkill[bot.skillIndex])
            && (TryGetThreatLookYaw(clientNum, self, &threatYaw) || TryGetFrontYaw(self.team, self.eye, &threatYaw)))
        {
            const float threatOffset = AngleDelta(baseYaw, threatYaw);
            if (std::fabs(threatOffset) > ThreatGlance::minDeg && std::fabs(threatOffset) < ThreatGlance::maxDeg
                && IsViewOpen(clientNum, self, threatYaw, ThreatGlance::openUnits) && IsPlayableToward(self, threatYaw))
            {
                bot.glanceYawDeg = threatOffset;
                bot.glanceUntilTime = now + IrandMs(ThreatGlance::holdMinMs, ThreatGlance::holdMaxMs);
                return bot.glanceYawDeg;
            }
        }

        float side = 1.0f;
        if ((NextRand() & 1u) != 0)
        {
            side = -1.0f;
        }
        bool isShoulder = RollPercent(ScaleByTrait(ShoulderCheck::percent, disciplineBySkill[bot.skillIndex]));
        float frontYaw = 0.0f;
        if (isShoulder && self.team != 0 && TryGetFrontYaw(self.team, self.eye, &frontYaw)
            && std::fabs(AngleDelta(baseYaw, frontYaw)) < ShoulderCheck::frontSafeDeg)
        {
            isShoulder = false;
        }
        float amount = Flrand(Glance::yawMinDeg, Glance::yawMaxDeg);
        int holdMs = IrandMs(Glance::holdMinMs, Glance::holdMaxMs);
        if (isShoulder)
        {
            amount = Flrand(ShoulderCheck::yawMinDeg, ShoulderCheck::yawMaxDeg);
            holdMs = IrandMs(ShoulderCheck::holdMinMs, ShoulderCheck::holdMaxMs);
        }
        if (!IsViewOpen(clientNum, self, baseYaw + side * amount, Glance::openUnits) || !IsPlayableToward(self, baseYaw + side * amount))
        {
            side = -side;
            if (!IsViewOpen(clientNum, self, baseYaw + side * amount, Glance::openUnits) || !IsPlayableToward(self, baseYaw + side * amount))
            {
                if (amount <= Glance::fallbackDeg)
                {
                    return 0.0f;
                }
                amount = Glance::fallbackDeg;
                if (!IsViewOpen(clientNum, self, baseYaw + side * amount, Glance::openUnits))
                {
                    side = -side;
                    if (!IsViewOpen(clientNum, self, baseYaw + side * amount, Glance::openUnits))
                    {
                        return 0.0f;
                    }
                }
            }
        }
        bot.glanceYawDeg = side * amount;
        bot.glanceUntilTime = now + holdMs;
        if (isShoulder)
        {
            BotLog("glance client %d checks its shoulder", clientNum);
        }
        return bot.glanceYawDeg;
    }


    static bool IsAlert(int clientNum, const PlayerView& self, int now)
    {
        BotState& bot = bots[clientNum];
        const Personality& personality = bot.personality;

        if (personality.caution < Alert::cautionMin)
        {
            return false;
        }
        const int alertUnits = tuning.adsWalk * (75 + personality.caution / 2) / 100;
        if (alertUnits <= 0)
        {
            return false;
        }
        if (debugTick < bot.alertCheckTick)
        {
            return now < bot.alertSightedUntilTime;
        }
        bot.alertCheckTick = debugTick + Alert::checkFrames;

        float spot[3] = { 0.0f, 0.0f, 0.0f };
        bool hasSpot = false;
        if (bot.task.kind == TaskHunt && bot.pathTaskKind == TaskHunt && bot.task.client >= 0)
        {
            if (bot.huntKnownClient == bot.task.client && bot.huntKnownTime != 0 && now - bot.huntKnownTime < SharedTiming::alertMs)
            {
                spot[0] = bot.huntKnownPos[0];
                spot[1] = bot.huntKnownPos[1];
                spot[2] = bot.huntKnownPos[2];
                hasSpot = true;
            }
        }
        else if (bot.task.kind == TaskPush && bot.pathTaskKind == TaskPush && bot.task.source
                 && std::strcmp(bot.task.source, "opening") != 0 && std::strcmp(bot.task.source, "hazard") != 0)
        {
            spot[0] = bot.task.point[0];
            spot[1] = bot.task.point[1];
            spot[2] = bot.task.point[2];
            hasSpot = true;
        }
        else if (now < bot.alertUntilTime)
        {
            spot[0] = bot.lastSeenPos[0];
            spot[1] = bot.lastSeenPos[1];
            spot[2] = bot.lastSeenPos[2];
            hasSpot = true;
        }
        if (!hasSpot)
        {
            return now < bot.alertSightedUntilTime;
        }

        const float alertSq = static_cast<float>(alertUnits) * static_cast<float>(alertUnits);
        if (DistanceSq2D(self.eye, spot) > alertSq
            || ConeDot(self.eye, spot, bot.input.angles[1], bot.input.angles[0]) < Alert::aheadDot)
        {
            return now < bot.alertSightedUntilTime;
        }

        static const float spotRises[2] = { 0.0f, Vision::coverEyeRise };
        for (const float rise : spotRises)
        {
            const float probe[3] = { spot[0], spot[1], spot[2] + rise };
            if (SightLine(self.eye, probe, clientNum))
            {
                bot.alertSightedUntilTime = now + Alert::holdMs;
                break;
            }
        }
        return now < bot.alertSightedUntilTime;
    }


    static void WalkAimed(int clientNum, BotInput& input)
    {
        if (bots[clientNum].personality.isQuickscoper)
        {
            return;
        }
        const playerState_t* playerState = PlayerStateOf(clientNum);
        const WeaponInfo weapon = ReadWeapon(playerState);

        input.forward = static_cast<signed char>(static_cast<float>(input.forward) * Alert::walkScale);
        input.right = static_cast<signed char>(static_cast<float>(input.right) * Alert::walkScale);
        input.buttons &= ~BUTTON_SPRINT;
        bots[clientNum].wasSlow = true;

        if (weapon.index && CanAds(weapon, 1.0e9f))
        {
            input.buttons |= BUTTON_ADS;
        }
    }


    static bool MaySprint(int clientNum, int now, bool isStraight)
    {
        BotState& bot = bots[clientNum];
        if (bot.personality.isMeleeOnly && now >= bot.noSprintUntilTime)
        {
            if (now >= bot.sprintWindowEndTime)
            {
                bot.wantSprint = RollPercent(Sprint::meleePercent);
                bot.sprintWindowEndTime = now + IrandMs(Sprint::windowMinMs, Sprint::windowMaxMs);
            }
            return bot.wantSprint;
        }
        const bool isSprinting = (PlayerStateOf(clientNum)->pm_flags & PMF_SPRINTING) != 0;
        if ((!isStraight && !isSprinting) || now < bot.noSprintUntilTime)
        {
            return false;
        }
        if (now >= bot.sprintWindowEndTime)
        {
            bot.wantSprint = RollPercent(bot.personality.sprintPercent * tuning.sprint / 100);
            bot.sprintWindowEndTime = now + (bot.wantSprint
                ? IrandMs(Sprint::windowMinMs, Sprint::windowMaxMs)
                : IrandMs(Sprint::restMinMs, Sprint::restMaxMs));
        }
        return bot.wantSprint;
    }


    static int BodySide(int clientNum, const PlayerView& self, float travelYaw)
    {
        const float rad = travelYaw / radToDeg;
        const float forwardX = std::cos(rad);
        const float forwardY = std::sin(rad);

        const int numClients = BotMaxClients();
        for (int i = 0; i < numClients; ++i)
        {
            if (i == clientNum)
            {
                continue;
            }
            const PlayerView other = ReadPlayerView(i);
            if (!other.isPlaying)
            {
                continue;
            }

            const float dx = other.eye[0] - self.eye[0];
            const float dy = other.eye[1] - self.eye[1];
            const float distSq = dx * dx + dy * dy;
            if (distSq > Steer::bodyAheadDistSq || distSq < 1.0f || std::fabs(other.feetZ - self.feetZ) > 72.0f)
            {
                continue;
            }

            const float dist = std::sqrt(distSq);
            if ((dx * forwardX + dy * forwardY) / dist < Steer::bodyAheadDot)
            {
                continue;
            }

            const float cross = forwardX * dy - forwardY * dx;
            return cross > 0.0f ? -1 : 1;
        }
        return 0;
    }


    static void SteerToward(int clientNum, const PlayerView& self, const float* point,
                            BotInput& input, bool allowTurn)
    {
        BotState& bot = bots[clientNum];
        const float dx = point[0] - self.eye[0];
        const float dy = point[1] - self.eye[1];
        const float directYaw = std::atan2(dy, dx) * radToDeg;
        float yaw = directYaw;

        const int bodySide = BodySide(clientNum, self, directYaw);
        if (bodySide != 0)
        {
            bot.steerSide = bodySide;
            bot.steerFrames = Steer::sidestepFrames;
            bot.stuckFrames = 0;
        }

        const bool mayProbe = ((debugTick + clientNum) % 3) == 0;
        if (bot.steerFrames > 0)
        {
            --bot.steerFrames;
            yaw += static_cast<float>(bot.steerSide) * Steer::angleDeg;
        }
        else if (mayProbe && BlockedAhead(self, directYaw))
        {
            bot.steerSide = PickSteerSide(self, directYaw, bot.steerSide);
            bot.steerFrames = Steer::framesMin
                + static_cast<int>(NextRand() % static_cast<unsigned int>(Steer::framesSpan));
            yaw += static_cast<float>(bot.steerSide) * Steer::angleDeg;
        }

        if (mayProbe)
        {
            if (LowBlockerAhead(self, yaw))
            {
                if (debugTick >= bot.jumpPulseUntilTick)
                {
                    BotLog("hop client %d at %.0f %.0f %.0f yaw %.0f", clientNum,
                        self.eye[0], self.eye[1], self.feetZ, yaw);
                }
                bot.jumpPulseUntilTick = debugTick + 12;
            }
        }

        if (allowTurn)
        {
            TurnView(clientNum, input, directYaw, 0.0f, "steer");
        }
        MoveTowards(yaw, input.angles[1], input);

        const int now = ServerTimeMs();
        if (debugTick < bot.jumpPulseUntilTick)
        {
            if (((debugTick + clientNum) % 12) < 6)
            {
                input.buttons |= BUTTON_JUMP;
            }
        }
        else if (allowTurn && IsAlert(clientNum, self, now))
        {
            WalkAimed(clientNum, input);
        }
        else if (MaySprint(clientNum, now, bot.steerFrames == 0))
        {
            input.buttons |= BUTTON_SPRINT;
        }

        bot.wasWalking = true;
        bot.wasProne = false;
    }


    static void AvoidNode(BotState& bot, int node, int now)
    {
        bot.avoidNodes[bot.avoidNodeNext] = node;
        bot.avoidNodeTimes[bot.avoidNodeNext] = now + Stuck::avoidNodeMs;
        bot.avoidNodeNext = (bot.avoidNodeNext + 1) % BotLimits::avoidNodes;
    }


    static bool IsNodeAvoided(const BotState& bot, int node, int now)
    {
        for (int k = 0; k < BotLimits::avoidNodes; ++k)
        {
            if (bot.avoidNodes[k] == node && now < bot.avoidNodeTimes[k])
            {
                return true;
            }
        }
        return false;
    }


    static const char* LinkLabel(int from, int to)
    {
        if (from < 0)
        {
            return "offlink";
        }
        return waypoints::KindName(waypoints::KindOf(from, to));
    }


    static bool HandleStuck(int clientNum, const PlayerView& self, BotInput& input)
    {
        BotState& bot = bots[clientNum];
        const int now = ServerTimeMs();

        const float sdx = self.eye[0] - bot.lastStuckPos[0];
        const float sdy = self.eye[1] - bot.lastStuckPos[1];
        if ((sdx * sdx + sdy * sdy) < Rescue::spotSq && now - bot.lastStuckTime < Rescue::windowMs)
        {
            ++bot.stuckRepeat;
        }
        else
        {
            bot.stuckRepeat = 0;
        }
        bot.lastStuckPos[0] = self.eye[0];
        bot.lastStuckPos[1] = self.eye[1];
        bot.lastStuckTime = now;
        bot.stuckFrames = 0;
        bot.ladderFootJumps = 0;

        const bool isPursuing = bot.pursuitUntilTime > now;
        const bool isPathless = bot.isOffGraph || isPursuing;
        float hopYaw = input.angles[1];
        const int rescueBar = isPathless ? Rescue::repeatsOffGraph : Rescue::repeats;
        if (bot.stuckRepeat >= rescueBar)
        {
            BotLog("rescue client %d trapped at %.0f %.0f %.0f%s", clientNum,
                self.eye[0], self.eye[1], self.feetZ, bot.isOffGraph ? " offgraph" : "");
            RescueBot(clientNum);
            return false;
        }

        if (!isPathless && bot.pathIndex < bot.pathLength)
        {
            const int target = bot.path[bot.pathIndex];
            const float* origin = waypoints::Origin(target);
            hopYaw = std::atan2(origin[1] - self.eye[1], origin[0] - self.eye[0]) * radToDeg;
            AvoidNode(bot, target, now);

            const float toNodeX = origin[0] - self.eye[0];
            const float toNodeY = origin[1] - self.eye[1];
            if (toNodeX * toNodeX + toNodeY * toNodeY > Stuck::heatMinUnits * Stuck::heatMinUnits)
            {
                AddStuckHeat(target);
            }

            int from = -1;
            if (bot.pathIndex > 0)
            {
                from = bot.path[bot.pathIndex - 1];
                AddLinkTrap(from, target);
            }
            BotLog("stuck client %d at %.0f %.0f %.0f node %d at %.0f %.0f %.0f %s from %d repeat %d", clientNum,
                self.eye[0], self.eye[1], self.feetZ, target, origin[0], origin[1], origin[2],
                LinkLabel(from, target), from, bot.stuckRepeat);
        }
        else
        {
            BotLog("stuck client %d at %.0f %.0f %.0f %s repeat %d", clientNum,
                self.eye[0], self.eye[1], self.feetZ,
                bot.isOffGraph ? "offgraph" : (isPursuing ? "pursuit" : "parked"), bot.stuckRepeat);
        }

        if (isPursuing)
        {
            bot.pursuitUntilTime = 0;
            bot.huntPauseUntilTime = now + JitterMs(SharedTiming::huntPauseMs);
        }

        bot.steerSide = bot.steerSide >= 0 ? -1 : 1;
        bot.steerFrames = Steer::framesMin;

        DropPath(bot);
        if (LowBlockerAhead(self, hopYaw))
        {
            input.buttons |= BUTTON_JUMP;
        }
        if (bot.stuckRepeat >= Escape::repeatMin)
        {
            float bestClearance = -1.0f;
            for (int k = 0; k < Escape::directions; ++k)
            {
                const float yaw = hopYaw + 180.0f + static_cast<float>(k) * (360.0f / Escape::directions);
                float clearance = ClearanceAt(self, yaw, Escape::probeHeight, Escape::probeUnits);
                if (std::fabs(AngleDelta(hopYaw, yaw)) < 45.0f)
                {
                    clearance *= 0.5f;
                }
                if (clearance > bestClearance)
                {
                    bestClearance = clearance;
                    bot.escapeYaw = yaw;
                }
            }
            bot.escapeUntilTime = now + Escape::durationMs;
            bot.escapeJumps = (bot.stuckRepeat % 2) == 0;
            const char* jumpNote = "";
            if (bot.escapeJumps)
            {
                jumpNote = " jumping";
            }
            BotLog("escape client %d backs out toward %.0f (%.0f clear)%s", clientNum, bot.escapeYaw, bestClearance, jumpNote);
        }
        return true;
    }


    static bool CoastOrWait(BotState& bot, BotInput& input)
    {
        if (debugTick >= bot.coastUntilTick)
        {
            return false;
        }
        MoveTowards(bot.lastTravelYaw, input.angles[1], input);
        bot.wasWalking = true;
        bot.navMode = "coast";
        return true;
    }

    static bool RunNavigation(int clientNum, const PlayerView& self, BotInput& input, bool allowTurn)
    {
        BotState& bot = bots[clientNum];
        if (!waypoints::IsLoaded())
        {
            bot.navMode = "nograph";
            return false;
        }

        const int now = ServerTimeMs();
        float feet[3];
        FeetOf(self, feet);

        const float movedX = self.eye[0] - bot.lastOrigin[0];
        const float movedY = self.eye[1] - bot.lastOrigin[1];
        bot.lastOrigin[0] = self.eye[0];
        bot.lastOrigin[1] = self.eye[1];

        const bool wasWalking = bot.wasWalking;
        const bool wasSlow = bot.wasSlow;
        bot.wasWalking = false;
        bot.wasSlow = false;
        float stuckBarSq = Stuck::moveSq;
        if (bot.wasProne)
        {
            stuckBarSq = Stuck::proneMoveSq;
        }
        else if (wasSlow)
        {
            stuckBarSq = Stuck::slowMoveSq;
        }
        const bool isStunned = IsShellshocked(clientNum, now);
        if (!wasWalking || self.isOnLadder || self.isMantling || isStunned)
        {
            bot.stuckFrames = 0;
        }
        else if ((movedX * movedX + movedY * movedY) < stuckBarSq)
        {
            ++bot.stuckFrames;
        }
        else
        {
            bot.stuckFrames = 0;
        }

        if (debugTick < bot.stanceGraceUntilTick)
        {
            bot.stuckFrames = 0;
        }

        if (bot.stuckFrames > Stuck::frameLimit && bot.pathIndex > 0 && bot.pathIndex < bot.pathLength
            && bot.ladderFootJumps < Ladder::footJumpLimit && now - bot.ladderJumpTime > Ladder::jumpGapMs
            && waypoints::KindOf(bot.path[bot.pathIndex - 1], bot.path[bot.pathIndex]) == waypoints::LinkLadder
            && waypoints::Origin(bot.path[bot.pathIndex])[2] > self.feetZ + Ladder::footJumpRise)
        {
            bot.stuckFrames = 0;
            ++bot.ladderFootJumps;
            bot.ladderJumpTime = now;
            BotLog("ladder client %d stopped at the foot of node %d, backs up for a run-up", clientNum,
                bot.path[bot.pathIndex]);
        }

        if (bot.stuckFrames > Stuck::frameLimit && !HandleStuck(clientNum, self, input))
        {
            return false;
        }

        if (now < bot.escapeUntilTime && !self.isOnLadder)
        {
            bot.navMode = "escape";
            MoveTowards(bot.escapeYaw, input.angles[1], input);
            if (bot.escapeJumps && ((debugTick + clientNum) % 4) == 0)
            {
                input.buttons |= BUTTON_JUMP;
            }
            bot.wasWalking = true;
            return true;
        }

        if (IsHolding(clientNum))
        {
            bot.navMode = "hold";
            return false;
        }

        bot.isNearFollowMate = false;
        if (bot.task.kind == TaskFollow && bot.task.client >= 0)
        {
            const PlayerView mate = ReadPlayerView(bot.task.client);
            const float mateDistSq = DistanceSq2D(self.eye, mate.eye);
            bot.isNearFollowMate = mate.isPlaying && mateDistSq < FollowDistance::calmUnits * FollowDistance::calmUnits;
            if (mate.isPlaying && mateDistSq < FollowDistance::standoffUnits * FollowDistance::standoffUnits)
            {
                DropPath(bot);
                bot.isFollowWaiting = true;
                bot.navMode = "wait";
                return false;
            }
        }

        if (bot.pursuitUntilTime > now)
        {
            if (DistanceSq2D(self.eye, bot.pursuitPoint) > Arrive::pursuitSq)
            {
                bot.navMode = "pursue";
                SteerToward(clientNum, self, bot.pursuitPoint, input, allowTurn);
                return true;
            }
            BotLog("pursuit client %d arrived at %.0f %.0f %.0f", clientNum,
                self.eye[0], self.eye[1], self.feetZ);
            bot.pursuitUntilTime = 0;
        }
        else if (bot.pursuitUntilTime != 0)
        {
            BotLog("pursuit client %d timed out at %.0f %.0f %.0f", clientNum,
                self.eye[0], self.eye[1], self.feetZ);
            bot.pursuitUntilTime = 0;
        }

        if (bot.isOffGraph)
        {
            if (debugTick >= bot.offGraphRecheckTick)
            {
                bot.offGraphRecheckTick = debugTick + OffGraph::recheckFrames;
                const int nearest = waypoints::Nearest(feet);
                if (nearest >= 0)
                {
                    bot.offGraphNode = nearest;
                    if (GraphDistanceSq(feet, waypoints::Origin(nearest)) <= OffGraph::distSq)
                    {
                        BotLog("ongraph client %d at %.0f %.0f %.0f node %d", clientNum,
                            self.eye[0], self.eye[1], self.feetZ, nearest);
                        bot.isOffGraph = false;
                        DropPath(bot);
                    }
                }
            }
            if (bot.isOffGraph)
            {
                bot.navMode = "offgraph";
                SteerToward(clientNum, self, waypoints::Origin(bot.offGraphNode), input, allowTurn);
                return true;
            }
        }

        if (ReplanTask(clientNum, self, now) && wasWalking)
        {
            bot.coastUntilTick = debugTick + Steer::coastFrames;
        }

        const bool needsPath = bot.pathLength <= 0 || bot.pathIndex >= bot.pathLength;
        if (needsPath)
        {
            bot.navMode = "wait";
            if (debugTick < bot.repathNotBeforeTick)
            {
                return CoastOrWait(bot, input);
            }

            if (pathBuiltThisFrame)
            {
                return CoastOrWait(bot, input);
            }
            pathBuiltThisFrame = true;
            bot.repathNotBeforeTick = debugTick + RouteSmoothing::repathGapFrames;

            int start = PickStartNode(feet, input.angles[1], true);
            if (start < 0)
            {
                return false;
            }
            start = PickWalkableStart(bot, self, feet, start, now);

            if (GraphDistanceSq(feet, waypoints::Origin(start)) > OffGraph::distSq)
            {
                bot.isOffGraph = true;
                bot.offGraphNode = start;
                bot.offGraphRecheckTick = debugTick + OffGraph::recheckFrames;
                const float* origin = waypoints::Origin(start);
                BotLog("offgraph client %d at %.0f %.0f %.0f nearest node %d at %.0f %.0f %.0f", clientNum,
                    self.eye[0], self.eye[1], self.feetZ, start, origin[0], origin[1], origin[2]);
                bot.navMode = "offgraph";
                SteerToward(clientNum, self, origin, input, allowTurn);
                return true;
            }

            if (IsNodeAvoided(bot, start, now))
            {
                int alternate = -1;
                float alternateBest = 0.0f;
                for (int n = 0; n < waypoints::Count(); ++n)
                {
                    if (waypoints::ChildCount(n) == 0 || IsNodeAvoided(bot, n, now))
                    {
                        continue;
                    }
                    const float distanceSq = GraphDistanceSq(feet, waypoints::Origin(n));
                    if (alternate < 0 || distanceSq < alternateBest)
                    {
                        alternate = n;
                        alternateBest = distanceSq;
                    }
                }
                if (alternate >= 0)
                {
                    start = alternate;
                }
            }

            int goal = -1;
            const char* goalKind = "roam";
            const GoalKind goalChoice = ChooseGoal(clientNum, self, feet, start, &goal, &goalKind);
            if (goalChoice == GoalPursuit)
            {
                bot.navMode = "pursue";
                SteerToward(clientNum, self, bot.pursuitPoint, input, allowTurn);
                return true;
            }
            if (goalChoice == GoalNone || goal < 0)
            {
                return false;
            }

            const float exposureScale = static_cast<float>(bot.personality.caution) / Sneak::exposureCautionDivisor;
            RouteWatch watch;
            const bool hasWatch = TryGetRouteWatch(clientNum, goal, &watch);
            const float* heatPenalty = HeatPenalty(self.team, bot.lanePenaltyScale, exposureScale, &watch);
            int trapCount = 0;
            const waypoints::LinkTrap* traps = LinkTraps(&trapCount);
            bot.pathLength = waypoints::FindPath(start, goal, bot.path, BotLimits::pathNodes, heatPenalty, traps, trapCount);
            ++pathFinds;
            if (bot.pathLength > 0 && IsRouteDead(bot.path, bot.pathLength))
            {
                BotLog("deadroute client %d %s from node %d to node %d: only a dead link reaches it", clientNum, goalKind,
                    start, goal);
                bot.pathLength = 0;
            }
            if (bot.pathLength <= 0)
            {
                waypoints::SetLadderDescent(true);
                bot.pathLength = waypoints::FindPath(start, goal, bot.path, BotLimits::pathNodes, heatPenalty, traps, trapCount);
                waypoints::SetLadderDescent(false);
                ++pathFinds;
                if (bot.pathLength > 0 && IsRouteDead(bot.path, bot.pathLength))
                {
                    bot.pathLength = 0;
                }
                if (bot.pathLength > 0)
                {
                    BotLog("ladderdown client %d %s from node %d: the only way on is down a ladder", clientNum, goalKind,
                        start);
                }
            }

            if (bot.pathLength <= 0)
            {
                BotLog("noroute client %d %s from node %d to node %d", clientNum, goalKind, start, goal);
                OnGoalFailed(clientNum, "no route");
            }
            for (int attempt = 0; attempt < 2 && bot.pathLength <= 0; ++attempt)
            {
                goal = PickRoamGoal(clientNum, self, feet, start);
                goalKind = "roam";
                bot.pathLength = 0;
                if (goal >= 0)
                {
                    bot.pathLength = waypoints::FindPath(start, goal, bot.path, BotLimits::pathNodes, heatPenalty, traps, trapCount);
                }
                if (attempt == 0 && bot.pathLength > 0 && IsRouteDead(bot.path, bot.pathLength))
                {
                    bot.pathLength = 0;
                }
                ++pathFinds;
            }

            for (int trim = 0; trim < 3 && bot.pathLength >= 2; ++trim)
            {
                const float* first = waypoints::Origin(bot.path[0]);
                const float* second = waypoints::Origin(bot.path[1]);
                const float linkX = second[0] - first[0];
                const float linkY = second[1] - first[1];
                const float linkLengthSq = linkX * linkX + linkY * linkY;
                if (linkLengthSq < 1.0f)
                {
                    break;
                }
                const float along = ((feet[0] - first[0]) * linkX + (feet[1] - first[1]) * linkY) / linkLengthSq;
                if (along <= 0.05f || std::fabs(second[2] - self.feetZ) > 40.0f)
                {
                    break;
                }
                if (waypoints::KindOf(bot.path[0], bot.path[1]) != waypoints::LinkWalk)
                {
                    break;
                }
                for (int n = 1; n < bot.pathLength; ++n)
                {
                    bot.path[n - 1] = bot.path[n];
                }
                --bot.pathLength;
            }

            for (int n = 0; n < bot.pathLength; ++n)
            {
                AddHeat(self.team, bot.path[n], RouteHeat::plan);
            }

            bot.pathIndex = 0;
            bot.approachBestSq = 0.0f;
            bot.approachStall = 0;
            bot.pathTaskSerial = bot.task.serial;
            bot.pathTaskKind = bot.task.kind;
            bot.goalNode = bot.pathLength > 0 ? goal : -1;

            bot.huntReplanTime = now + tuning.huntReplan + clientNum * 137;

            if (bot.pathLength <= 0)
            {
                bot.navMode = "noroute";
                if (((debugTick + clientNum) % 20) == 0)
                {
                    BotLog("noroute client %d at %.0f %.0f %.0f from node %d", clientNum,
                        self.eye[0], self.eye[1], self.feetZ, start);
                }
                return false;
            }

            if (hasWatch)
            {
                int inSight = 0;
                for (int n = 0; n < bot.pathLength; ++n)
                {
                    if (waypoints::AreasSee(watch.area, waypoints::AreaOf(bot.path[n])))
                    {
                        ++inSight;
                    }
                }
                BotLog("path client %d from node %d to %d len %d %s, around the sight of area %d (%d nodes in it)",
                    clientNum, start, goal, bot.pathLength, goalKind, watch.area, inSight);
            }
            else
            {
                BotLog("path client %d from node %d to %d len %d %s", clientNum, start, goal,
                    bot.pathLength, goalKind);
            }
        }

        int node = 0;
        float dx = 0.0f;
        float dy = 0.0f;
        float dz = 0.0f;
        float nodeDistSq = 0.0f;
        for (;;)
        {
            if (bot.pathIndex >= bot.pathLength)
            {
                OnGoalReached(clientNum);
                DropPath(bot);
                bot.navMode = IsHolding(clientNum) ? "hold" : "parked";
                if (wasWalking && !IsHolding(clientNum) && now >= bot.arriveLookUntilTime && bot.task.kind != TaskNone)
                {
                    bot.coastUntilTick = debugTick + Steer::coastFrames;
                    return CoastOrWait(bot, input);
                }
                return false;
            }

            node = bot.path[bot.pathIndex];
            const float* nodeOrigin = waypoints::Origin(node);
            dx = nodeOrigin[0] - self.eye[0];
            dy = nodeOrigin[1] - self.eye[1];

            dz = nodeOrigin[2] - self.feetZ;
            nodeDistSq = dx * dx + dy * dy;
            const bool leadsToLadder = bot.pathIndex + 1 < bot.pathLength
                && waypoints::KindOf(node, bot.path[bot.pathIndex + 1]) == waypoints::LinkLadder;

            bool isClimbEntry = false;
            bool isPastClimbMiddle = true;
            float arriveDz = 40.0f;
            if (bot.pathIndex > 0)
            {
                const int previousNode = bot.path[bot.pathIndex - 1];
                const waypoints::LinkKind entryKind = waypoints::KindOf(previousNode, node);
                if (entryKind == waypoints::LinkMantle || entryKind == waypoints::LinkJump)
                {
                    isClimbEntry = true;
                    const float* previous = waypoints::Origin(previousNode);
                    arriveDz = std::fabs(nodeOrigin[2] - previous[2]) * 0.5f;
                    if (arriveDz < Arrive::climbDz)
                    {
                        arriveDz = Arrive::climbDz;
                    }
                    if (arriveDz > 40.0f)
                    {
                        arriveDz = 40.0f;
                    }
                    const float linkX = nodeOrigin[0] - previous[0];
                    const float linkY = nodeOrigin[1] - previous[1];
                    const float linkLengthSq = linkX * linkX + linkY * linkY;
                    if (linkLengthSq > 1.0f)
                    {
                        const float fromX = self.eye[0] - previous[0];
                        const float fromY = self.eye[1] - previous[1];
                        isPastClimbMiddle = (fromX * linkX + fromY * linkY) / linkLengthSq > 0.5f;
                    }
                }
            }

            float arriveSq = Arrive::radiusSq;
            if (leadsToLadder)
            {
                arriveSq = Arrive::ladderFootSq;
            }
            bool isStairStep = false;
            if (bot.pathIndex + 1 < bot.pathLength
                && waypoints::KindOf(node, bot.path[bot.pathIndex + 1]) == waypoints::LinkWalk)
            {
                const float* stairNext = waypoints::Origin(bot.path[bot.pathIndex + 1]);
                const float rise = std::fabs(stairNext[2] - nodeOrigin[2]);
                const float run = std::sqrt(DistanceSq2D(nodeOrigin, stairNext));
                isStairStep = rise > Arrive::stairRiseMin && rise > run * Arrive::stairSlopeMin;
            }
            if (isStairStep && arriveDz > Arrive::stairDz)
            {
                arriveDz = Arrive::stairDz;
            }
            const bool isBelowNode = dz > Arrive::belowNodeDz + std::sqrt(nodeDistSq) * Arrive::belowNodeSlope;
            bool arrived = nodeDistSq < arriveSq && std::fabs(dz) < arriveDz && isPastClimbMiddle && !isBelowNode;

            if (!arrived && !leadsToLadder && isPastClimbMiddle && !isBelowNode && bot.pathIndex + 1 < bot.pathLength)
            {
                const float* next = waypoints::Origin(bot.path[bot.pathIndex + 1]);
                const bool isOnClimbTop = (!isClimbEntry && !isStairStep) || std::fabs(dz) < arriveDz;
                if (std::fabs(next[2] - self.feetZ) < 100.0f && isOnClimbTop)
                {
                    arrived = DistanceSq2D(self.eye, next) < DistanceSq2D(nodeOrigin, next)
                        && ClearWalkTo(self, next);
                }
            }

            if (!arrived && !isBelowNode && bot.pathIndex > 0 && std::fabs(dz) < arriveDz)
            {
                const float* previous = waypoints::Origin(bot.path[bot.pathIndex - 1]);
                const float linkX = nodeOrigin[0] - previous[0];
                const float linkY = nodeOrigin[1] - previous[1];
                const float linkLengthSq = linkX * linkX + linkY * linkY;
                if (linkLengthSq > 1.0f)
                {
                    const float fromX = self.eye[0] - previous[0];
                    const float fromY = self.eye[1] - previous[1];
                    const float along = (fromX * linkX + fromY * linkY) / linkLengthSq;
                    const float lateralSq = fromX * fromX + fromY * fromY - along * along * linkLengthSq;
                    arrived = along > 1.0f && lateralSq < (100.0f * 100.0f);
                }
            }

            if (!arrived)
            {
                break;
            }
            AddHeat(self.team, node, RouteHeat::visit);
            ++bot.pathIndex;
            bot.approachBestSq = 0.0f;
            bot.approachStall = 0;
        }

        const float* nodeOrigin = waypoints::Origin(node);
        bot.navMode = "path";

        if (bot.pathIndex > 0 && dz > Arrive::fellBelowRouteDz && !self.isOnLadder)
        {
            const int previousNode = bot.path[bot.pathIndex - 1];
            const float* previousOrigin = waypoints::Origin(previousNode);
            const waypoints::LinkKind kind = waypoints::KindOf(previousNode, node);
            if ((kind == waypoints::LinkWalk || kind == waypoints::LinkJump || kind == waypoints::LinkMantle)
                && previousOrigin[2] - self.feetZ > Arrive::fellBelowRouteDz)
            {
                BotLog("fell client %d at %.0f %.0f %.0f under the %s %d -> %d, replanning", clientNum,
                    self.eye[0], self.eye[1], self.feetZ, waypoints::KindName(kind), previousNode, node);
                DropPath(bot);
                return false;
            }
        }

        float progressSq = nodeDistSq;
        if (self.isOnLadder)
        {
            progressSq += dz * dz;
        }
        int stallLimit = 40;
        if (self.isOnLadder
            || (bot.pathIndex > 0 && waypoints::KindOf(bot.path[bot.pathIndex - 1], node) == waypoints::LinkLadder))
        {
            stallLimit = 80;
        }
        if (bot.approachBestSq == 0.0f || progressSq < bot.approachBestSq - 16.0f)
        {
            bot.approachBestSq = progressSq;
            bot.approachStall = 0;
        }
        else if (isStunned || self.isMantling)
        {
            bot.approachStall = 0;
        }
        else if (++bot.approachStall > stallLimit)
        {
            AvoidNode(bot, node, now);
            if (nodeDistSq > Stuck::heatMinUnits * Stuck::heatMinUnits)
            {
                AddStuckHeat(node);
            }

            int from = -1;
            if (bot.pathIndex > 0)
            {
                from = bot.path[bot.pathIndex - 1];
                AddLinkTrap(from, node);
            }
            BotLog("stall client %d at %.0f %.0f %.0f node %d at %.0f %.0f %.0f %s from %d", clientNum,
                self.eye[0], self.eye[1], self.feetZ, node, nodeOrigin[0], nodeOrigin[1], nodeOrigin[2],
                LinkLabel(from, node), from);
            bot.approachStall = 0;
            bot.approachBestSq = 0.0f;
            DropPath(bot);
            if (LowBlockerAhead(self, std::atan2(dy, dx) * radToDeg))
            {
                input.buttons |= BUTTON_JUMP;
            }
            bot.wasWalking = true;
            return true;
        }

        bool isFirstNode = bot.pathIndex == 0;
        waypoints::LinkKind linkKind = isFirstNode
            ? waypoints::LinkWalk
            : waypoints::KindOf(bot.path[bot.pathIndex - 1], node);
        bool isClimbLink = linkKind != waypoints::LinkWalk;

        float steerX = dx;
        float steerY = dy;
        bool isSmoothSteer = false;
        if (tuning.smooth != 0 && !isClimbLink)
        {
            if (debugTick >= bot.smoothRecheckTick)
            {
                bot.smoothRecheckTick = debugTick + RouteSmoothing::recheckFrames;
                bot.smoothNode = -1;
                int last = bot.pathIndex + RouteSmoothing::lookNodes;
                if (last > bot.pathLength - 1)
                {
                    last = bot.pathLength - 1;
                }
                for (int k = bot.pathIndex + 1; k <= last; ++k)
                {
                    const float* candidate = waypoints::Origin(bot.path[k]);
                    if (waypoints::KindOf(bot.path[k - 1], bot.path[k]) != waypoints::LinkWalk
                        || (waypoints::FlagsOf(bot.path[k - 1], bot.path[k]) & waypoints::linkCrouch) != 0
                        || std::fabs(candidate[2] - self.feetZ) > RouteSmoothing::flatDz
                        || DistanceSq2D(self.eye, candidate) > RouteSmoothing::reachSq
                        || !ClearWalkTo(self, candidate))
                    {
                        break;
                    }
                    bot.smoothNode = k;
                }
            }
            if (bot.smoothNode > bot.pathIndex && bot.smoothNode < bot.pathLength)
            {
                const float* smoothOrigin = waypoints::Origin(bot.path[bot.smoothNode]);
                const float steerDistSq = DistanceSq2D(self.eye, smoothOrigin);
                bool advanced = false;
                while (bot.pathIndex < bot.smoothNode
                       && steerDistSq < DistanceSq2D(waypoints::Origin(bot.path[bot.pathIndex]), smoothOrigin))
                {
                    ++bot.pathIndex;
                    bot.approachBestSq = 0.0f;
                    bot.approachStall = 0;
                    advanced = true;
                }
                if (advanced)
                {
                    node = bot.path[bot.pathIndex];
                    nodeOrigin = waypoints::Origin(node);
                    dx = nodeOrigin[0] - self.eye[0];
                    dy = nodeOrigin[1] - self.eye[1];
                    dz = nodeOrigin[2] - self.feetZ;
                    nodeDistSq = dx * dx + dy * dy;
                    isFirstNode = false;
                    linkKind = waypoints::LinkWalk;
                    isClimbLink = false;
                }
                steerX = smoothOrigin[0] - self.eye[0];
                steerY = smoothOrigin[1] - self.eye[1];
                isSmoothSteer = true;
            }
        }

        float lineOffset = 0.0f;
        if (!isSmoothSteer && !isClimbLink && bot.pathIndex > 0)
        {
            const float* lineFrom = waypoints::Origin(bot.path[bot.pathIndex - 1]);
            const float segX = nodeOrigin[0] - lineFrom[0];
            const float segY = nodeOrigin[1] - lineFrom[1];
            const float segLength = std::sqrt(segX * segX + segY * segY);
            if (segLength > 1.0f)
            {
                const float relX = self.eye[0] - lineFrom[0];
                const float relY = self.eye[1] - lineFrom[1];
                const float along = (relX * segX + relY * segY) / segLength;
                lineOffset = std::fabs(relX * segY - relY * segX) / segLength;
                if (lineOffset > RouteSmoothing::lineHoldUnits)
                {
                    float carrot = along + RouteSmoothing::lineLookAheadUnits;
                    if (carrot > segLength)
                    {
                        carrot = segLength;
                    }
                    if (carrot < 0.0f)
                    {
                        carrot = 0.0f;
                    }
                    steerX = lineFrom[0] + segX / segLength * carrot - self.eye[0];
                    steerY = lineFrom[1] + segY / segLength * carrot - self.eye[1];
                }
            }
        }
        const float yaw = std::atan2(steerY, steerX) * radToDeg;

        float ladderAxisYaw = yaw;
        float ladderLateral = 0.0f;
        bool hasLadderAxis = false;
        if (linkKind == waypoints::LinkLadder && bot.pathIndex > 0)
        {
            const float* foot = waypoints::Origin(bot.path[bot.pathIndex - 1]);
            const float axisX = nodeOrigin[0] - foot[0];
            const float axisY = nodeOrigin[1] - foot[1];
            const float axisLength = std::sqrt(axisX * axisX + axisY * axisY);
            if (axisLength > 1.0f)
            {
                const float unitX = axisX / axisLength;
                const float unitY = axisY / axisLength;
                ladderLateral = (self.eye[0] - foot[0]) * -unitY + (self.eye[1] - foot[1]) * unitX;
                ladderAxisYaw = std::atan2(unitY, unitX) * radToDeg;
                hasLadderAxis = true;
            }
        }

        bool isLadderUp = true;
        if (bot.pathIndex > 0)
        {
            isLadderUp = nodeOrigin[2] >= waypoints::Origin(bot.path[bot.pathIndex - 1])[2];
        }
        else if (self.isOnLadder)
        {
            isLadderUp = nodeOrigin[2] >= self.feetZ - Ladder::downSlack;
        }
        if (self.isOnLadder)
        {
            const playerState_t* climber = PlayerStateOf(clientNum);
            const float normalRad = climber->travState.yaw / radToDeg;
            const float ladderVec[2] = { std::cos(normalRad), std::sin(normalRad) };
            if (ladderVec[0] * ladderVec[0] + ladderVec[1] * ladderVec[1] > 0.01f)
            {
                if (now - bot.ladderFacingTime > Ladder::regrabMs)
                {
                    bot.ladderBestZ = self.feetZ;
                    bot.ladderStallFrames = 0;
                    bot.ladderShuffleUntilTime = 0;
                    bot.ladderShuffles = 0;
                    bot.ladderShuffleSide = 0;
                }
                bot.ladderFacingYaw = std::atan2(-ladderVec[1], -ladderVec[0]) * radToDeg;
                bot.ladderFacingTime = now;
                ladderAxisYaw = bot.ladderFacingYaw;
                ladderLateral = 0.0f;
                hasLadderAxis = true;
                if (bot.ladderShuffles == 0 && isLadderUp && linkKind == waypoints::LinkLadder)
                {
                    const float facingRad = bot.ladderFacingYaw / radToDeg;
                    const float offColumn = (self.eye[0] - nodeOrigin[0]) * -std::sin(facingRad)
                        + (self.eye[1] - nodeOrigin[1]) * std::cos(facingRad);
                    if (std::fabs(offColumn) <= Ladder::centreMaxUnits)
                    {
                        ladderLateral = offColumn;
                    }
                }
                if (std::fabs(self.feetZ - bot.ladderBestZ) > Ladder::climbMinRise)
                {
                    bot.ladderBestZ = self.feetZ;
                    bot.ladderStallFrames = 0;
                }
                else if (climber->travState.anim != LadderStateUp && climber->travState.anim != LadderStateDown)
                {
                    bot.ladderStallFrames = 0;
                }
                else if (++bot.ladderStallFrames > Ladder::stallLimit && now >= bot.ladderShuffleUntilTime && isLadderUp)
                {
                    bot.ladderStallFrames = 0;
                    ++bot.ladderShuffles;
                    const bool isGivingUp = bot.ladderShuffles > Ladder::shuffleLimit && bot.pathIndex > 0
                        && linkKind == waypoints::LinkLadder && !IsClimberAbove(clientNum, self);
                    int shuffleMs = Ladder::shuffleMs;
                    if (isGivingUp)
                    {
                        bot.ladderShuffleSide = 0;
                        KillLinkTrap(bot.path[bot.pathIndex - 1], node);
                        bot.approachStall = 1000;
                        BotLog("ladder client %d gives up at %.0f %.0f %.0f, link %d -> %d is blocked both ways", clientNum,
                            self.eye[0], self.eye[1], self.feetZ, bot.path[bot.pathIndex - 1], node);
                    }
                    else if (bot.ladderShuffleSide != 0)
                    {
                        bot.ladderShuffleSide = -bot.ladderShuffleSide;
                        shuffleMs = Ladder::shuffleMs * 2;
                    }
                    else
                    {
                        bot.ladderShuffleSide = PickLadderShuffleSide(self, bot.ladderFacingYaw);
                    }
                    if (bot.ladderShuffleSide != 0)
                    {
                        bot.ladderShuffleUntilTime = now + shuffleMs;
                        const char* sideName = "left";
                        if (bot.ladderShuffleSide > 0)
                        {
                            sideName = "right";
                        }
                        BotLog("ladder client %d blocked at %.0f %.0f %.0f, shuffles %s", clientNum, self.eye[0],
                            self.eye[1], self.feetZ, sideName);
                    }
                }
            }
        }
        else if (linkKind == waypoints::LinkLadder && isLadderUp && now - bot.ladderFacingTime < Ladder::exitMs)
        {
            ladderAxisYaw = bot.ladderFacingYaw;
            ladderLateral = 0.0f;
            hasLadderAxis = true;
        }

        if (((debugTick + clientNum) % 3) == 0)
        {
            bot.isInNarrowGap = false;
            bot.isInHall = false;
            bot.gapCorrectionDeg = 0.0f;
            if (!isClimbLink && !self.isOnLadder)
            {
                const float left = ClearanceAt(self, yaw + 90.0f, NarrowGap::probeHeight, NarrowGap::probeReach);
                const float right = ClearanceAt(self, yaw - 90.0f, NarrowGap::probeHeight, NarrowGap::probeReach);
                const bool isWalledBothSides = left < NarrowGap::probeReach && right < NarrowGap::probeReach;
                if (isWalledBothSides && left + right < NarrowGap::width)
                {
                    bot.isInNarrowGap = true;
                    bot.gapCorrectionDeg = std::atan2((left - right) * 0.5f, NarrowGap::lookAheadUnits) * radToDeg;
                }
                else if (isWalledBothSides && left + right < NarrowGap::hallWidth)
                {
                    bot.isInHall = true;
                    bot.gapCorrectionDeg = std::atan2((left - right) * 0.5f, NarrowGap::lookAheadUnits) * radToDeg;
                }
                else if (std::fabs(dz) <= RouteSmoothing::flatDz && nodeDistSq > WallKeep::keepNodeSq)
                {
                    if (right < WallKeep::keepUnits && left > right)
                    {
                        bot.gapCorrectionDeg = std::atan2(WallKeep::keepUnits - right, WallKeep::lookAheadUnits) * radToDeg;
                    }
                    else if (left < WallKeep::keepUnits && right > left)
                    {
                        bot.gapCorrectionDeg = -std::atan2(WallKeep::keepUnits - left, WallKeep::lookAheadUnits) * radToDeg;
                    }
                }
                if (!bot.isInNarrowGap && bot.gapCorrectionDeg > WallKeep::maxCorrectionDeg)
                {
                    bot.gapCorrectionDeg = WallKeep::maxCorrectionDeg;
                }
                if (!bot.isInNarrowGap && bot.gapCorrectionDeg < -WallKeep::maxCorrectionDeg)
                {
                    bot.gapCorrectionDeg = -WallKeep::maxCorrectionDeg;
                }
            }
        }

        const int bodySide = BodySide(clientNum, self, yaw);
        const bool isQueuing = bodySide != 0 && bot.isInNarrowGap;
        if (bodySide != 0)
        {
            bot.stuckFrames = 0;
            if (!isQueuing)
            {
                bot.steerSide = bodySide;
                bot.steerFrames = Steer::sidestepFrames;
            }
        }

        float travelYaw = yaw;
        if (self.isOnLadder)
        {
            bot.steerFrames = 0;
        }
        else if (bot.steerFrames > 0)
        {
            --bot.steerFrames;
            travelYaw = yaw + static_cast<float>(bot.steerSide) * Steer::angleDeg;
        }
        else if (!isClimbLink && std::fabs(dz) <= 20.0f + 0.6f * std::sqrt(nodeDistSq)
                 && ((debugTick + clientNum) % 3) == 0 && BlockedAhead(self, yaw))
        {
            bot.steerSide = PickSteerSide(self, yaw, bot.steerSide);
            bot.steerFrames = Steer::pathFrames;
            travelYaw = yaw + static_cast<float>(bot.steerSide) * Steer::angleDeg;
        }
        const bool isSidestepping = travelYaw != yaw;
        if (hasLadderAxis)
        {
            travelYaw = ladderAxisYaw - std::atan2(ladderLateral, Ladder::centerUnits) * radToDeg;
            if (!self.isOnLadder && bot.ladderJumpTime > 0)
            {
                const int jumpAge = now - bot.ladderJumpTime;
                if (jumpAge >= 0 && jumpAge < 200)
                {
                    travelYaw = ladderAxisYaw + 180.0f;
                }
                else if (jumpAge >= 280 && jumpAge < 360)
                {
                    input.buttons |= BUTTON_JUMP;
                }
            }
            if (self.isOnLadder && now < bot.ladderShuffleUntilTime)
            {
                travelYaw = ladderAxisYaw - 90.0f * static_cast<float>(bot.ladderShuffleSide);
            }
        }
        else if (!isSidestepping && (bot.isInNarrowGap || bot.isInHall || lineOffset < RouteSmoothing::lineHoldUnits))
        {
            travelYaw += bot.gapCorrectionDeg;
        }

        const bool isAlert = IsAlert(clientNum, self, now);

        bool isStraight = true;
        int aheadIndex = bot.pathIndex + Sprint::lookNodes;
        if (aheadIndex > bot.pathLength - 1)
        {
            aheadIndex = bot.pathLength - 1;
        }
        if (aheadIndex > bot.pathIndex)
        {
            const float* farNode = waypoints::Origin(bot.path[aheadIndex]);
            const float farX = farNode[0] - self.eye[0];
            const float farY = farNode[1] - self.eye[1];
            const float farLength = std::sqrt(farX * farX + farY * farY);
            const float nodeLength = std::sqrt(nodeDistSq);
            if (farLength > 1.0f && nodeLength > 1.0f)
            {
                isStraight = (farX * dx + farY * dy) / (farLength * nodeLength) >= Sprint::straightDot;
            }
        }
        if (now >= bot.sneakCheckTime)
        {
            bot.sneakCheckTime = now + Sneak::checkMs;
            const bool isEnemyNear = !bot.personality.isMeleeOnly && IsKnownEnemyNear(clientNum, self, Sneak::rangeUnits);
            if (isEnemyNear && !bot.isSneaking && !bot.hasSneakRoll)
            {
                bot.hasSneakRoll = true;
                bot.isSneaking = RollPercent(Sneak::basePercent + bot.personality.caution / 2);
                bot.sneakCrouched = bot.isSneaking && RollPercent(ScaleByTrait(Sneak::crouchPercent * tuning.stance / 100,
                    bot.personality.caution));
                if (bot.isSneaking)
                {
                    BotLog("sneak client %d walks: a known enemy is within %.0f", clientNum, Sneak::rangeUnits);
                }
            }
            if (!isEnemyNear)
            {
                bot.isSneaking = false;
                bot.hasSneakRoll = false;
            }
        }
        const bool wantsSprint = !isAlert && !isClimbLink && !self.isOnLadder
            && !isSidestepping && !isQueuing && debugTick >= bot.cornerSlowUntilTick && now >= bot.pauseUntilTime
            && !bot.isNearFollowMate && !bot.isSneaking && MaySprint(clientNum, now, isStraight);

        const bool isClimbing = self.isOnLadder || linkKind == waypoints::LinkLadder;
        const bool isAtClimbUp = (linkKind == waypoints::LinkMantle || linkKind == waypoints::LinkJump)
            && nodeDistSq < Ledge::climbFaceReachSq && bot.turnCount == 0;
        bool isRouteLook = false;
        float routeLookYaw = 0.0f;
        if ((allowTurn || isAtClimbUp) && !isClimbing)
        {
            float lookYaw = yaw;
            float lookPitch = 0.0f;
            const bool mayLead = !isClimbLink && bot.pathIndex + 1 < bot.pathLength;
            if (mayLead)
            {
                float lookPoint[3];
                if (PickLookPoint(clientNum, self, yaw, lookPoint))
                {
                    const float lookX = lookPoint[0] - self.eye[0];
                    const float lookY = lookPoint[1] - self.eye[1];
                    const float lookZ = lookPoint[2] - self.eye[2];
                    lookYaw = std::atan2(lookY, lookX) * radToDeg;
                    lookPitch = -std::atan2(lookZ, std::sqrt(lookX * lookX + lookY * lookY)) * radToDeg;
                    if (std::fabs(lookPitch) < WalkPitch::deadbandDeg)
                    {
                        lookPitch = 0.0f;
                    }
                    float lookLead = AngleDelta(yaw, lookYaw);
                    if (lookLead > WalkLook::leadDeg)
                    {
                        lookLead = WalkLook::leadDeg;
                    }
                    if (lookLead < -WalkLook::leadDeg)
                    {
                        lookLead = -WalkLook::leadDeg;
                    }
                    lookYaw = yaw + lookLead;
                }
                else
                {
                    const float* ahead = waypoints::Origin(bot.path[bot.pathIndex + 1]);
                    if (bot.cornerPathIndex != bot.pathIndex)
                    {
                        bot.cornerPathIndex = bot.pathIndex;
                        bot.hasRevealPoint = false;
                        const int cornerChance = ScaleByTrait(
                            ScaleByTrait(Corner::slowPercent, disciplineBySkill[bot.skillIndex]), bot.personality.caution);
                        if (!bot.personality.isQuickscoper && !bot.personality.isNoob && RollPercent(cornerChance))
                        {
                            bot.cornerSlowUntilTick = debugTick + Corner::slowFrames + bot.personality.caution / 20;
                            bot.hasRevealPoint = TryFindRevealPoint(clientNum, bot.revealPoint);
                            if (bot.hasRevealPoint)
                            {
                                BotLog("corner client %d slows at node %d and pre-aims where %.0f %.0f %.0f comes into view",
                                    clientNum, node, bot.revealPoint[0], bot.revealPoint[1], bot.revealPoint[2]);
                            }
                            else
                            {
                                BotLog("corner client %d slows and pre-aims at node %d", clientNum, node);
                            }
                        }
                    }
                    const bool isCornerSlow = debugTick < bot.cornerSlowUntilTick;
                    const float* aimAt = ahead;
                    if (isCornerSlow && bot.hasRevealPoint)
                    {
                        aimAt = bot.revealPoint;
                    }
                    const float aheadX = aimAt[0] - self.eye[0];
                    const float aheadY = aimAt[1] - self.eye[1];
                    const float aheadZ = aimAt[2] - self.feetZ;
                    const float aheadYaw = std::atan2(aheadY, aheadX) * radToDeg;
                    float leadLimit = WalkLook::leadMaxDeg;
                    if (isCornerSlow)
                    {
                        leadLimit = Corner::leadDeg;
                    }
                    float lead = AngleDelta(yaw, aheadYaw);
                    if (lead > leadLimit)
                    {
                        lead = leadLimit;
                    }
                    if (lead < -leadLimit)
                    {
                        lead = -leadLimit;
                    }
                    lookYaw = yaw + lead;
                    lookPitch = -std::atan2(aheadZ, std::sqrt(aheadX * aheadX + aheadY * aheadY)) * radToDeg;
                }

                if (wantsSprint)
                {
                    float offset = AngleDelta(travelYaw, lookYaw)
                        + std::sin(static_cast<float>(now) * 0.0018f + bot.personality.wobblePhase) * Sprint::headWanderDeg;
                    const float limit = Sprint::alignDeg * 0.6f;
                    if (offset > limit)
                    {
                        offset = limit;
                    }
                    if (offset < -limit)
                    {
                        offset = -limit;
                    }
                    lookYaw = travelYaw + offset;
                }
                if (!isAlert && !wantsSprint)
                {
                    lookYaw += GlanceYaw(clientNum, self, lookYaw, now);
                }
                if (!isAlert)
                {
                    if (now >= bot.walkPitchNextTime)
                    {
                        bot.walkPitchNextTime = now + IrandMs(WalkPitch::gapMinMs, WalkPitch::gapMaxMs);
                        const float unsteadiness = static_cast<float>(100 - bot.personality.sightDiscipline) / 100.0f;
                        const float scale = WalkPitch::steadyShare + (1.0f - WalkPitch::steadyShare) * unsteadiness;
                        bot.walkPitchDeg = Flrand(WalkPitch::minDeg, WalkPitch::maxDeg) * scale;
                    }
                    lookPitch += bot.walkPitchDeg;
                }
            }

            if (!isAlert && !wantsSprint && bot.task.kind == TaskHunt && bot.huntKnownClient == bot.task.client
                && bot.huntKnownTime != 0 && now - bot.huntKnownTime < HuntFace::knownMs)
            {
                if (bot.threatFaceClient != bot.task.client)
                {
                    bot.threatFaceClient = bot.task.client;
                    bot.facesThreat = RollPercent(huntFacePercentBySkill[bot.skillIndex]);
                }
                const float threatX = bot.huntKnownPos[0] - self.eye[0];
                const float threatY = bot.huntKnownPos[1] - self.eye[1];
                const float threatYaw = std::atan2(threatY, threatX) * radToDeg;
                if (bot.facesThreat && threatX * threatX + threatY * threatY < HuntFace::rangeSq
                    && std::fabs(AngleDelta(travelYaw, threatYaw)) < HuntFace::maxOffDeg
                    && IsViewOpen(clientNum, self, threatYaw, HuntFace::openUnits))
                {
                    lookYaw = threatYaw;
                    lookPitch = 0.0f;
                }
            }
            isRouteLook = true;
            routeLookYaw = lookYaw;
            TurnView(clientNum, input, lookYaw, lookPitch, "route");
        }

        if (isClimbing && (allowTurn || self.isOnLadder))
        {
            float climbPitch = -std::atan2(dz, std::sqrt(nodeDistSq)) * radToDeg;
            if (self.isOnLadder)
            {
                climbPitch = Ladder::climbPitchDeg;
                if (!isLadderUp)
                {
                    climbPitch = -Ladder::climbPitchDeg;
                }
            }
            TurnView(clientNum, input, ladderAxisYaw, climbPitch, "climb");
        }

        if (now >= bot.pauseNextTime)
        {
            bot.pauseNextTime = now + IrandMs(Pause::gapMinMs, Pause::gapMaxMs);
            if (allowTurn && !isAlert && !isClimbing && !bot.personality.isQuickscoper
                && !bot.isInNarrowGap && !bot.isInHall && std::fabs(dz) <= RouteSmoothing::flatDz
                && RollPercent(ScaleByTrait(Pause::chancePercent, 100 - bot.personality.aggression)))
            {
                bot.pauseUntilTime = now + IrandMs(Pause::minMs, Pause::maxMs);
                bot.pauseCrouched = RollPercent(Pause::crouchPercent * tuning.stance / 100);
                if (bot.pauseCrouched && bot.pauseUntilTime < now + Pause::crouchMinMs)
                {
                    bot.pauseUntilTime = now + Pause::crouchMinMs + IrandMs(0, Pause::crouchSpreadMs);
                }
                if (now >= bot.glanceUntilTime)
                {
                    const float side = (NextRand() & 1u) ? 1.0f : -1.0f;
                    bot.glanceYawDeg = side * Flrand(Pause::glanceMinDeg, Pause::glanceMaxDeg);
                    bot.glanceUntilTime = bot.pauseUntilTime;
                }
                BotLog("pause client %d stops for %d ms at %.0f %.0f %.0f", clientNum, bot.pauseUntilTime - now,
                    self.eye[0], self.eye[1], self.feetZ);
            }
        }
        if (now < bot.pauseUntilTime)
        {
            input.forward = 0;
            input.right = 0;
            input.buttons &= ~BUTTON_SPRINT;
            if (bot.pauseCrouched)
            {
                input.buttons |= BUTTON_CROUCH;
            }
            bot.wasWalking = false;
            bot.navMode = "pause";
            return true;
        }

        MoveTowards(travelYaw, input.angles[1], input);
        bot.lastTravelYaw = travelYaw;
        bool isTurningInPlace = false;
        const float viewOffTravelDeg = std::fabs(AngleDelta(input.angles[1], travelYaw));
        if (isRouteLook && !isAlert && !isClimbLink && !self.isOnLadder && !isSidestepping
            && std::fabs(AngleDelta(routeLookYaw, travelYaw)) < TurnFirst::lookDeg)
        {
            if (viewOffTravelDeg > TurnFirst::stopDeg)
            {
                input.forward = 0;
                input.right = 0;
                isTurningInPlace = true;
            }
            else if (viewOffTravelDeg > TurnFirst::slowDeg)
            {
                input.forward = static_cast<signed char>(static_cast<float>(input.forward) * TurnFirst::walkScale);
                input.right = static_cast<signed char>(static_cast<float>(input.right) * TurnFirst::walkScale);
                bot.wasSlow = true;
            }
        }
        if (isQueuing)
        {
            input.forward = static_cast<signed char>(static_cast<float>(input.forward) * WalkScale::queue);
            input.right = static_cast<signed char>(static_cast<float>(input.right) * WalkScale::queue);
        }
        if (now >= bot.walkScaleNextTime)
        {
            bot.walkScaleNextTime = now + IrandMs(WalkScale::gapMinMs, WalkScale::gapMaxMs);
            bot.walkScale = Flrand(WalkScale::min, 1.0f);
        }
        if (bot.walkScale > 0.0f)
        {
            input.forward = static_cast<signed char>(static_cast<float>(input.forward) * bot.walkScale);
            input.right = static_cast<signed char>(static_cast<float>(input.right) * bot.walkScale);
        }
        if (debugTick < bot.cornerSlowUntilTick)
        {
            input.forward = static_cast<signed char>(static_cast<float>(input.forward) * Corner::walkScale);
            input.right = static_cast<signed char>(static_cast<float>(input.right) * Corner::walkScale);
            bot.wasSlow = true;
        }
        if (bot.isSneaking && bot.sneakCrouched && !isClimbLink && !self.isOnLadder)
        {
            input.buttons |= BUTTON_CROUCH;
            input.buttons &= ~BUTTON_SPRINT;
            bot.wasSlow = true;
        }
        if ((debugTick < bot.cornerSlowUntilTick || bot.isSneaking) && !isClimbLink && !self.isOnLadder)
        {
            const WeaponInfo heldWeapon = ReadWeapon(PlayerStateOf(clientNum));
            if (heldWeapon.index && (heldWeapon.weapClass == weapClassRifle || heldWeapon.weapClass == weapClassMg))
            {
                input.buttons |= BUTTON_ADS;
                bot.wasSlow = true;
            }
        }

        ApplyNodeStance(node, input);
        if (bot.pathIndex > 0)
        {
            ApplyNodeStance(bot.path[bot.pathIndex - 1], input);

            if ((waypoints::FlagsOf(bot.path[bot.pathIndex - 1], node) & waypoints::linkCrouch) != 0)
            {
                input.buttons |= BUTTON_CROUCH;
            }
        }
        if ((input.buttons & BUTTON_CROUCH) != 0)
        {
            bot.wasSlow = true;
        }

        if (isAlert)
        {
            if (allowTurn)
            {
                WalkAimed(clientNum, input);
            }
            if (!bot.wasAlert && bot.crouchEndTime <= now
                && RollPercent(ScaleByTrait(CasualCrouch::chancePercent, bot.personality.caution)))
            {
                bot.crouchEndTime = now + IrandMs(CasualCrouch::holdMinMs, CasualCrouch::holdMaxMs);
                BotLog("alert client %d creeps crouched", clientNum);
            }
            if (bot.crouchEndTime > now)
            {
                input.buttons |= BUTTON_CROUCH;
            }
        }
        else if (wantsSprint && (input.buttons & (BUTTON_CROUCH | BUTTON_PRONE | BUTTON_JUMP)) == 0
                 && viewOffTravelDeg < TurnFirst::slowDeg)
        {
            input.buttons |= BUTTON_SPRINT;
            if (viewOffTravelDeg < Sprint::alignDeg)
            {
                input.forward = 127;
                input.right = 0;
            }
        }
        bot.wasAlert = isAlert;

        const bool isClimbUpLink = linkKind == waypoints::LinkMantle || linkKind == waypoints::LinkJump;
        const bool mayJump = !self.isOnLadder && (isFirstNode || isClimbUpLink);
        bool wantsClimb = dz > 20.0f;
        float jumpReach = 80.0f;
        if (isClimbUpLink)
        {
            wantsClimb = true;
            const float* previous = waypoints::Origin(bot.path[bot.pathIndex - 1]);
            const float linkLength = std::sqrt(DistanceSq2D(previous, nodeOrigin));
            if (linkLength + Ledge::climbReachMargin > jumpReach)
            {
                jumpReach = linkLength + Ledge::climbReachMargin;
            }
        }
        if (mayJump && wantsClimb && nodeDistSq < jumpReach * jumpReach
            && (BlockedAheadAt(self, yaw, Ledge::lowFaceProbeHeight) || BlockedAhead(self, yaw))
            && (linkKind != waypoints::LinkMantle || MantleFaceAhead(self, yaw)))
        {
            if (bot.lastAssistLogNode != node)
            {
                bot.lastAssistLogNode = node;
                const char* climbLabel = "mantle";
                if (linkKind == waypoints::LinkJump)
                {
                    climbLabel = "jump";
                }
                BotLog("%s client %d at %.0f %.0f %.0f node %d dz %.0f", climbLabel, clientNum,
                    self.eye[0], self.eye[1], self.feetZ, node, dz);
            }
            if (((debugTick + clientNum) % 12) < 6)
            {
                input.buttons |= BUTTON_JUMP;
                input.buttons &= ~(BUTTON_CROUCH | BUTTON_PRONE);
            }
            input.buttons &= ~BUTTON_SPRINT;
            if (linkKind == waypoints::LinkMantle)
            {
                input.buttons &= ~BUTTON_ADS;
            }
        }

        const bool mayHop = !self.isOnLadder && (isFirstNode || linkKind == waypoints::LinkDrop);
        const float* rimVelocity = PlayerStateOf(clientNum)->velocity;
        const float rimSpeedSq = rimVelocity[0] * rimVelocity[0] + rimVelocity[1] * rimVelocity[1];
        const bool isHeldAtRim = mayHop && dz < -40.0f && nodeDistSq < (Ledge::dropRimUnits * Ledge::dropRimUnits)
            && input.forward > 0 && rimSpeedSq < Ledge::dropRimSpeed * Ledge::dropRimSpeed;
        if (isHeldAtRim)
        {
            ++bot.rimHeldFrames;
        }
        else
        {
            bot.rimHeldFrames = 0;
        }
        if (mayHop && dz < -40.0f && nodeDistSq < (160.0f * 160.0f)
            && ((debugTick + clientNum) % 8) == 0
            && (BlockedAhead(self, yaw) || BlockedAheadAt(self, yaw, 20.0f) || bot.approachStall > 8
                || bot.rimHeldFrames > Ledge::dropRimHeldFrames))
        {
            if (bot.lastAssistLogNode != node)
            {
                bot.lastAssistLogNode = node;
                BotLog("drop client %d at %.0f %.0f %.0f node %d dz %.0f", clientNum,
                    self.eye[0], self.eye[1], self.feetZ, node, dz);
            }
            input.buttons |= BUTTON_JUMP;
            input.buttons &= ~(BUTTON_CROUCH | BUTTON_PRONE);
        }

        if (tuning.hop > 0 && !isClimbLink && !self.isOnLadder && !isAlert && now >= bot.hopCheckTime
            && std::fabs(dz) < Hop::maxRise && nodeDistSq > Hop::clearUnits * Hop::clearUnits
            && rimSpeedSq > Hop::minSpeed * Hop::minSpeed && (input.buttons & (BUTTON_CROUCH | BUTTON_PRONE)) == 0)
        {
            bot.hopCheckTime = now + Hop::checkMs;
            if (RollPercent(Hop::percent * tuning.hop / 100) && !BlockedAhead(self, yaw) && !BlockedAheadAt(self, yaw, 20.0f))
            {
                input.buttons |= BUTTON_JUMP;
                BotLog("hop client %d jumps on the run at %.0f %.0f %.0f", clientNum, self.eye[0], self.eye[1], self.feetZ);
            }
        }

        if (bot.pathIndex + 1 < bot.pathLength
            && waypoints::KindOf(node, bot.path[bot.pathIndex + 1]) == waypoints::LinkLadder)
        {
            bot.noSprintUntilTime = now + Ladder::approachNoSprintMs;
            input.buttons &= ~BUTTON_SPRINT;
        }
        if (isClimbing)
        {
            input.buttons &= ~(BUTTON_CROUCH | BUTTON_PRONE | BUTTON_SPRINT);
            bot.noSprintUntilTime = now + Ladder::approachNoSprintMs;
            if (self.isOnLadder)
            {
                input.buttons &= ~BUTTON_JUMP;
                if (!isLadderUp)
                {
                    input.forward = -127;
                    input.right = 0;
                }
                const bool isGoalOffLadder = linkKind != waypoints::LinkLadder && std::fabs(dz) < Ladder::leaveRise;
                if (isGoalOffLadder)
                {
                    ++bot.ladderLeaveFrames;
                }
                else
                {
                    bot.ladderLeaveFrames = 0;
                }
                if (bot.ladderLeaveFrames > Ladder::leaveFrames)
                {
                    input.forward = -127;
                    input.right = 0;
                    if (((debugTick + clientNum) % 6) == 0)
                    {
                        input.buttons |= BUTTON_JUMP;
                    }
                    if (bot.ladderLeaveFrames == Ladder::leaveFrames + 1)
                    {
                        BotLog("ladder client %d lets go at %.0f %.0f %.0f, node %d is not up the ladder", clientNum,
                            self.eye[0], self.eye[1], self.feetZ, node);
                    }
                }
            }
            else if (linkKind == waypoints::LinkLadder && !isLadderUp)
            {
                input.buttons |= BUTTON_USE;
            }
            else if (bot.approachStall > 30 && dz > 20.0f && nodeDistSq < (120.0f * 120.0f)
                     && BlockedAhead(self, yaw) && now - bot.ladderJumpTime > Ladder::jumpGapMs)
            {
                bot.ladderJumpTime = now;
                BotLog("ladder client %d backs up for the grab at node %d, %.0f up", clientNum, node, dz);
            }
        }

        bot.wasWalking = !isTurningInPlace;
        const bool isProne = (input.buttons & BUTTON_PRONE) != 0;
        if (isProne != bot.wasProne)
        {
            bot.stanceGraceUntilTick = debugTick + Stuck::stanceGraceFrames;
        }
        bot.wasProne = isProne;
        return true;
    }


    int NearestBotPath(const float* origin, const short** outPath, int* outLength, int* outIndex)
    {
        int best = -1;
        float bestSq = 0.0f;
        const int numClients = BotMaxClients();
        for (int i = 0; i < numClients && i <= clientLimit; ++i)
        {
            if (bots[i].pathLength <= 0 || bots[i].pathIndex >= bots[i].pathLength)
            {
                continue;
            }
            const PlayerView view = ReadPlayerView(i);
            if (!view.isPlaying)
            {
                continue;
            }
            const float distanceSq = DistanceSq2D(view.eye, origin);
            if (best < 0 || distanceSq < bestSq)
            {
                best = i;
                bestSq = distanceSq;
            }
        }
        if (best < 0)
        {
            return -1;
        }
        *outPath = bots[best].path;
        *outLength = bots[best].pathLength;
        *outIndex = bots[best].pathIndex;
        return best;
    }


    static bool TryYield(int clientNum, const PlayerView& self, BotInput& input, int now)
    {
        BotState& bot = bots[clientNum];
        if (now < bot.yieldUntilTime)
        {
            MoveTowards(bot.yieldYaw, input.angles[1], input);
            input.buttons &= ~BUTTON_SPRINT;
            bot.navMode = "yield";
            return true;
        }
        if (self.team == 0)
        {
            return false;
        }
        const float* selfVelocity = PlayerStateOf(clientNum)->velocity;
        if (selfVelocity[0] * selfVelocity[0] + selfVelocity[1] * selfVelocity[1] > YieldToMate::stillSpeedSq)
        {
            return false;
        }

        const int numClients = BotMaxClients();
        for (int other = 0; other < numClients; ++other)
        {
            if (other == clientNum)
            {
                continue;
            }
            const PlayerView mate = ReadPlayerView(other);
            if (!mate.isPlaying || mate.team != self.team || std::fabs(mate.feetZ - self.feetZ) > YieldToMate::heightUnits
                || DistanceSq2D(mate.eye, self.eye) > YieldToMate::rangeSq)
            {
                continue;
            }
            const float* mateVelocity = PlayerStateOf(other)->velocity;
            const float mateSpeed = std::sqrt(mateVelocity[0] * mateVelocity[0] + mateVelocity[1] * mateVelocity[1]);
            if (mateSpeed < YieldToMate::mateSpeed)
            {
                continue;
            }
            const float toUsX = self.eye[0] - mate.eye[0];
            const float toUsY = self.eye[1] - mate.eye[1];
            const float toUsLength = std::sqrt(toUsX * toUsX + toUsY * toUsY);
            if (toUsLength < 1.0f)
            {
                continue;
            }
            const float heading = (mateVelocity[0] * toUsX + mateVelocity[1] * toUsY) / (mateSpeed * toUsLength);
            if (heading < YieldToMate::headingDot)
            {
                continue;
            }

            const float travelYaw = std::atan2(mateVelocity[1], mateVelocity[0]) * radToDeg;
            float side = -1.0f;
            if (mateVelocity[0] * toUsY - mateVelocity[1] * toUsX >= 0.0f)
            {
                side = 1.0f;
            }
            float yieldYaw = travelYaw + side * 90.0f;
            if (ClearanceAt(self, yieldYaw, NarrowGap::probeHeight, YieldToMate::stepUnits) < YieldToMate::stepUnits)
            {
                yieldYaw = travelYaw - side * 90.0f;
                if (ClearanceAt(self, yieldYaw, NarrowGap::probeHeight, YieldToMate::stepUnits) < YieldToMate::stepUnits)
                {
                    yieldYaw = travelYaw;
                }
            }
            bot.yieldYaw = yieldYaw;
            bot.yieldUntilTime = now + YieldToMate::durationMs;
            BotLog("yield client %d steps aside for client %d at %.0f %.0f %.0f", clientNum, other,
                self.eye[0], self.eye[1], self.feetZ);
            MoveTowards(bot.yieldYaw, input.angles[1], input);
            input.buttons &= ~BUTTON_SPRINT;
            bot.navMode = "yield";
            return true;
        }
        return false;
    }


    void Idle(int clientNum, const PlayerView& self, BotInput& input, bool allowTurn)
    {
        BotState& bot = bots[clientNum];
        const int now = ServerTimeMs();
        if (TryYield(clientNum, self, input, now))
        {
            return;
        }
        if (allowTurn && now < bot.arriveLookUntilTime && !IsHolding(clientNum))
        {
            input.forward = 0;
            input.right = 0;
            input.buttons &= ~BUTTON_SPRINT;
            bot.wasWalking = false;
            bot.navMode = "look";
            const float phase = static_cast<float>(now - bot.arriveLookStartTime)
                * (6.2831853f / static_cast<float>(Arrive::sweepPeriodMs));
            TurnView(clientNum, input, bot.arriveLookYaw + bot.sweepSign * std::sin(phase) * Arrive::sweepDeg, 0.0f, "arrive");
            return;
        }
        if (RunNavigation(clientNum, self, input, allowTurn))
        {
            return;
        }
        input.forward = 0;
        input.right = 0;
        if (HoldView(clientNum, self, input, allowTurn))
        {
            return;
        }

        const Task& task = bot.task;
        if (allowTurn && task.kind == TaskFollow && task.client >= 0 && ReadPlayerView(task.client).isPlaying)
        {
            if (now >= bot.followLookNextTime)
            {
                bot.followLookNextTime = now + IrandMs(FollowLook::minMs, FollowLook::maxMs);
                bot.followLookYaw = PickLookYaw(clientNum, self);
            }
            TurnView(clientNum, input, bot.followLookYaw, 0.0f, "follow");
        }
    }
}
