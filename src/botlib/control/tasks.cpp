#include "botlib/control/tasks.h"
#include "botlib/control/tasks_tuning.h"
#include "botlib/control/ai.h"
#include "botlib/control/objectives.h"
#include "botlib/waypoints/waypoints.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace qos::bots
{
    static bool RollHoldProne(int clientNum, const Task& task, int now);

    const char* TaskName(int kind)
    {
        switch (kind)
        {
        case TaskNone:
            return "none";
        case TaskRoam:
            return "roam";
        case TaskHunt:
            return "hunt";
        case TaskPush:
            return "push";
        case TaskCover:
            return "cover";
        case TaskHold:
            return "hold";
        case TaskFollow:
            return "follow";
        case TaskCapture:
            return "capture";
        case TaskDefend:
            return "defend";
        case TaskDefuse:
            return "defuse";
        case TaskPickup:
            return "pickup";
        default:
            return "?";
        }
    }


    static Task MakeTask(int kind, int priority, const char* source)
    {
        Task task = {};
        task.kind = kind;
        task.priority = priority;
        task.source = source;
        return task;
    }


    static bool TimesFromArrival(int kind)
    {
        return kind == TaskHold || kind == TaskDefend || kind == TaskCapture || kind == TaskCover
            || kind == TaskDefuse;
    }


    static void LogTask(int clientNum, const Task& task, const char* how)
    {
        const int now = ServerTimeMs();
        switch (task.kind)
        {
        case TaskHunt:
        case TaskFollow:
            BotLog("task client %d %s %s client %d for %d ms (%s)", clientNum, how, TaskName(task.kind),
                task.client, task.until ? task.until - now : 0, task.source);
            break;
        case TaskPush:
        case TaskCover:
            BotLog("task client %d %s %s at %.0f %.0f %.0f (%s)", clientNum, how, TaskName(task.kind),
                task.point[0], task.point[1], task.point[2], task.source);
            break;
        case TaskHold:
        case TaskDefend:
            BotLog("task client %d %s %s node %d look %.0f for %d ms (%s)", clientNum, how, TaskName(task.kind),
                task.node, task.lookYaw, task.until, task.source);
            break;
        case TaskCapture:
        case TaskDefuse:
            BotLog("task client %d %s %s slot %d (%s) node %d (%s)", clientNum, how, TaskName(task.kind),
                task.objective, RoleName(task.objectiveRole), task.node, task.source);
            break;
        default:
            BotLog("task client %d %s %s%s (%s)", clientNum, how, TaskName(task.kind),
                task.node >= 0 ? " to a chosen node" : "", task.source);
            break;
        }
    }


    static void SetTask(int clientNum, const Task& task, const char* how)
    {
        BotState& bot = bots[clientNum];
        bot.task = task;
        bot.task.serial = ++bot.taskSerial;
        bot.task.stage = 0;
        bot.taskStartTime = ServerTimeMs();
        if (task.kind == TaskFollow)
        {
            bot.followLookNextTime = 0;
        }
        LogTask(clientNum, bot.task, how);
    }


    static void EndTask(int clientNum, const char* why)
    {
        BotState& bot = bots[clientNum];
        if (bot.task.kind == TaskNone)
        {
            return;
        }
        BotLog("task client %d ends %s (%s)", clientNum, TaskName(bot.task.kind), why);
        const int endTime = ServerTimeMs();
        if (bot.task.kind == TaskPickup && std::strcmp(why, "item gone") != 0 && std::strcmp(why, "ammo up") != 0)
        {
            bot.pickupAvoidEntity = bot.task.entity;
            bot.pickupAvoidUntil = endTime + TaskTiming::failedTargetAvoidMs;
        }
        bot.task = Task{};

        if (bot.interrupted.kind == TaskNone)
        {
            return;
        }
        Task resumed = bot.interrupted;
        bot.interrupted = Task{};
        const int now = ServerTimeMs();
        const bool hasTime = resumed.until == 0 || resumed.stage == 0 || resumed.until > now + 3000;
        if (hasTime)
        {
            if (resumed.stage == 1 && TimesFromArrival(resumed.kind))
            {
                resumed.until = resumed.until - now;
            }
            SetTask(clientNum, resumed, "resumes");
        }
    }


    static void Queue(BotState& bot, const Task& task)
    {
        if (bot.queueCount < BotLimits::queuedTasks)
        {
            bot.queue[bot.queueCount] = task;
            ++bot.queueCount;
        }
    }


    static bool PopQueue(int clientNum)
    {
        BotState& bot = bots[clientNum];
        if (bot.queueCount == 0)
        {
            return false;
        }

        Task next = bot.queue[0];
        for (int i = 1; i < bot.queueCount; ++i)
        {
            bot.queue[i - 1] = bot.queue[i];
        }
        --bot.queueCount;

        if (next.until > 0 && !TimesFromArrival(next.kind))
        {
            next.until += ServerTimeMs();
        }
        SetTask(clientNum, next, "starts");
        return true;
    }


    static int HoldDurationMs(const Personality& personality, bool isSniper)
    {
        const int base = isSniper ? IrandMs(HoldTask::sniperMinMs, HoldTask::sniperMaxMs) : IrandMs(HoldTask::minMs, HoldTask::maxMs);
        return base * (50 + personality.caution) / 100;
    }


    static bool MakeHoldTask(int clientNum, const float* around, float minUnits, float maxUnits,
                             int durationMs, const char* source, Task* out)
    {
        float lookYaw = 0.0f;
        const int node = PickHoldNode(clientNum, around, minUnits, maxUnits, &lookYaw);
        if (node < 0)
        {
            return false;
        }
        *out = MakeTask(TaskHold, PriorityPlan, source);
        out->node = node;
        out->lookYaw = lookYaw;
        out->until = durationMs;
        return true;
    }


    static int PickFollowTarget(int clientNum, const PlayerView& self)
    {
        if (self.team == 0)
        {
            return -1;
        }
        const int numClients = BotMaxClients();
        const float pickSq = FollowTask::pickUnits * FollowTask::pickUnits;
        int candidates[clientLimit + 1];
        int weights[clientLimit + 1];
        int count = 0;
        int totalWeight = 0;
        for (int k = 0; k < numClients && count <= clientLimit; ++k)
        {
            if (k == clientNum)
            {
                continue;
            }
            const PlayerView mate = ReadPlayerView(k);
            if (!mate.isPlaying || mate.team != self.team || DistanceSq2D(self.eye, mate.eye) > pickSq)
            {
                continue;
            }

            if (bots[k].task.kind == TaskFollow && bots[k].task.client == clientNum)
            {
                continue;
            }
            candidates[count] = k;
            weights[count] = IsHuman(k) ? 3 : 1;
            totalWeight += weights[count];
            ++count;
        }
        if (count == 0)
        {
            return -1;
        }
        int roll = static_cast<int>(NextRand() % static_cast<unsigned int>(totalWeight));
        for (int k = 0; k < count; ++k)
        {
            roll -= weights[k];
            if (roll < 0)
            {
                return candidates[k];
            }
        }
        return candidates[count - 1];
    }


    static int DrawNodeInBand(const PlayerView& self, const float* feet, float minUnits, float maxUnits, int tries)
    {
        if (!waypoints::IsLoaded() || waypoints::Count() == 0)
        {
            return -1;
        }
        const float* heat = HeatPenalty(self.team);
        const float minSq = minUnits * minUnits;
        const float maxSq = maxUnits * maxUnits;
        int best = -1;
        float bestHeat = 0.0f;
        for (int attempt = 0; attempt < tries; ++attempt)
        {
            const int node = static_cast<int>(NextRand() % static_cast<unsigned int>(waypoints::Count()));
            if (!IsLaneNode(node))
            {
                continue;
            }
            const float distanceSq = DistanceSq2D(feet, waypoints::Origin(node));
            if (distanceSq < minSq || distanceSq > maxSq)
            {
                continue;
            }
            const float nodeHeat = heat ? heat[node] : 0.0f;
            if (best < 0 || nodeHeat < bestHeat)
            {
                best = node;
                bestHeat = nodeHeat;
            }
        }
        return best;
    }


    static bool IsObjectiveTask(const Task& task)
    {
        return task.kind == TaskCapture || task.kind == TaskDefend || task.kind == TaskDefuse;
    }


    static void StartsNow(Task& task, int now)
    {
        if (task.until > 0 && !TimesFromArrival(task.kind))
        {
            task.until += now;
        }
    }


    static int CountOnObjective(int clientNum, int team, const ObjectivePoint& point)
    {
        const int numClients = BotMaxClients();
        int count = 0;
        for (int k = 0; k < numClients && k <= clientLimit; ++k)
        {
            if (k == clientNum || !bots[k].input.isActive)
            {
                continue;
            }
            if (ReadPlayerView(k).team != team)
            {
                continue;
            }
            const BotState& otherBot = bots[k];
            for (int q = -1; q < otherBot.queueCount; ++q)
            {
                const Task* candidate = &otherBot.task;
                if (q >= 0)
                {
                    candidate = &otherBot.queue[q];
                }
                const Task& other = *candidate;
                const bool isOnSlot = IsObjectiveTask(other) && other.objective == point.slot;
                const bool isOnCarrier = point.carrier >= 0 && other.client == point.carrier
                    && (other.kind == TaskHunt || other.kind == TaskFollow);
                if (isOnSlot || isOnCarrier)
                {
                    ++count;
                    break;
                }
            }
        }
        return count;
    }


    static bool IsAmongNearest(int clientNum, int team, const float* feet, const float* origin, int count)
    {
        const float distanceSq = DistanceSq2D(feet, origin);
        const int numClients = BotMaxClients();
        int closer = 0;
        for (int k = 0; k < numClients && k <= clientLimit; ++k)
        {
            if (k == clientNum || !bots[k].input.isActive)
            {
                continue;
            }
            const PlayerView other = ReadPlayerView(k);
            if (!other.isPlaying || other.team != team)
            {
                continue;
            }
            float otherFeet[3];
            FeetOf(other, otherFeet);
            if (DistanceSq2D(otherFeet, origin) < distanceSq)
            {
                ++closer;
            }
        }
        return closer < count;
    }


    static bool IsBond(int clientNum)
    {
        return PlayerStateOf(clientNum)->curPlayerType == ObjectiveTask::bondPlayerType;
    }


    static void ObjectiveWeight(const ObjectivePoint& point, int clientNum, float* outWeight, int* outCrowdMax)
    {
        *outWeight = 0.0f;
        *outCrowdMax = 0;
        switch (point.role)
        {
        case RoleDefuse:
            *outWeight = 100.0f;
            *outCrowdMax = 3;
            break;
        case RolePickup:
            *outWeight = 80.0f;
            *outCrowdMax = 1;
            break;
        case RoleKill:
            if (point.carrier != clientNum)
            {
                *outWeight = 70.0f;
                *outCrowdMax = 3;
            }
            break;
        case RoleCapture:
            if (CurrentGametype() != GametypeBe || IsBond(clientNum))
            {
                *outWeight = 60.0f;
                *outCrowdMax = 3;
            }
            break;
        case RoleDefend:
            *outWeight = 30.0f;
            *outCrowdMax = 2;
            break;
        default:
            break;
        }
    }


    static bool MakeObjectiveDefend(int clientNum, const ObjectivePoint& point, int priority, Task* out)
    {
        float lookYaw = 0.0f;
        const int node = PickDefendNode(clientNum, point.origin, Defend::spotMinUnits, Defend::spotMaxUnits, &lookYaw);
        if (node < 0)
        {
            return false;
        }
        Task defend = MakeTask(TaskDefend, priority, "objective");
        defend.node = node;
        defend.lookYaw = lookYaw;
        defend.until = Defend::holdMs;
        defend.objective = point.slot;
        defend.objectiveRole = point.role;
        *out = defend;
        return true;
    }


    static bool MakeObjectiveTask(int clientNum, const ObjectivePoint& point, Task* out)
    {
        switch (point.role)
        {
        case RoleDefuse:
        {
            int node = UseTriggerNode(point.trigger);
            if (node < 0)
            {
                node = point.node;
            }
            if (node < 0 || point.trigger < 0)
            {
                return false;
            }
            Task use = MakeTask(TaskDefuse, PriorityCarry, "objective");
            use.objective = point.slot;
            use.objectiveRole = point.role;
            use.node = node;
            use.until = UseTask::holdMs;
            use.point[0] = point.origin[0];
            use.point[1] = point.origin[1];
            use.point[2] = point.origin[2];
            *out = use;
            return true;
        }
        case RoleCapture:
        case RolePickup:
        {
            if (point.node < 0)
            {
                return false;
            }
            Task capture = MakeTask(TaskCapture, PriorityObjective, "objective");
            capture.objective = point.slot;
            capture.objectiveRole = point.role;
            capture.node = point.node;
            capture.until = ObjectiveTask::captureStayMs;
            if (point.role == RolePickup)
            {
                capture.until = Pickup::holdMs;
            }
            capture.point[0] = point.origin[0];
            capture.point[1] = point.origin[1];
            capture.point[2] = point.origin[2];
            *out = capture;
            return true;
        }
        case RoleDefend:
            return MakeObjectiveDefend(clientNum, point, PriorityObjective, out);
        case RoleKill:
        {
            Task hunt = MakeTask(TaskHunt, PriorityObjective, "carrier");
            hunt.client = point.carrier;
            hunt.until = ObjectiveTask::carrierMs;
            hunt.objective = point.slot;
            hunt.objectiveRole = point.role;
            *out = hunt;
            return true;
        }
        default:
            return false;
        }
    }


    static bool PickObjectiveTask(int clientNum, const PlayerView& self, Task* out)
    {
        const int team = self.team;
        if (!IsObjectiveMode() || ObjectiveCount(team) == 0)
        {
            return false;
        }

        float feet[3];
        FeetOf(self, feet);
        int best = -1;
        float bestScore = 0.0f;
        for (int i = 0; i < ObjectiveCount(team); ++i)
        {
            const ObjectivePoint& point = ObjectiveAt(team, i);
            float weight = 0.0f;
            int crowdMax = 0;
            ObjectiveWeight(point, clientNum, &weight, &crowdMax);
            if (weight <= 0.0f)
            {
                continue;
            }
            const int crowd = CountOnObjective(clientNum, team, point);
            if (crowd >= crowdMax)
            {
                continue;
            }
            const float distance = std::sqrt(DistanceSq2D(feet, point.origin));
            const float score = weight / (1.0f + distance / ObjectiveTask::farUnits) / (1.0f + static_cast<float>(crowd))
                * Flrand(0.8f, 1.2f);
            if (best < 0 || score > bestScore)
            {
                best = i;
                bestScore = score;
            }
        }
        if (best < 0)
        {
            return false;
        }
        return MakeObjectiveTask(clientNum, ObjectiveAt(team, best), out);
    }


    static const char* ObjectiveEndReason(const PlayerView& self, const Task& task)
    {
        if (task.kind == TaskHunt)
        {
            float carrierFeet[3];
            if (!TryGetCompassCarrier(self.team, task.client, carrierFeet))
            {
                return "carrier gone";
            }
            return nullptr;
        }
        const ObjectivePoint* point = FindObjective(self.team, task.objective);
        if (!point)
        {
            return "objective gone";
        }
        if (point->role != task.objectiveRole)
        {
            return "objective changed";
        }
        return nullptr;
    }


    static int UrgencyRank(int role)
    {
        if (role == RoleDefuse)
        {
            return 3;
        }
        if (role == RoleKill || role == RolePickup)
        {
            return 2;
        }
        return 0;
    }


    static void CheckObjectiveUrgency(int clientNum, const PlayerView& self)
    {
        BotState& bot = bots[clientNum];
        const int now = ServerTimeMs();
        if (now < bot.objectiveCheckTime || !IsObjectiveMode())
        {
            return;
        }
        bot.objectiveCheckTime = now + JitterMs(ObjectiveTask::checkMs);
        const int team = self.team;
        const Task& current = bot.task;

        if (IsUsingObjective(clientNum))
        {
            return;
        }
        float feet[3];
        FeetOf(self, feet);
        const int currentRank = UrgencyRank(current.objectiveRole);
        for (int i = 0; i < ObjectiveCount(team); ++i)
        {
            const ObjectivePoint& point = ObjectiveAt(team, i);
            const int rank = UrgencyRank(point.role);
            if (rank == 0 || rank <= currentRank)
            {
                continue;
            }
            const bool isOnIt = (IsObjectiveTask(current) && current.objective == point.slot)
                || (point.carrier >= 0 && current.client == point.carrier);
            if (isOnIt)
            {
                continue;
            }
            float weight = 0.0f;
            int crowdMax = 0;
            ObjectiveWeight(point, clientNum, &weight, &crowdMax);
            if (crowdMax <= 0 || CountOnObjective(clientNum, team, point) >= crowdMax
                || !IsAmongNearest(clientNum, team, feet, point.origin, crowdMax))
            {
                continue;
            }
            Task task;
            if (MakeObjectiveTask(clientNum, point, &task))
            {
                StartsNow(task, now);
                if (RequestTask(clientNum, task))
                {
                    BotLog("objective client %d answers %s slot %d", clientNum, RoleName(point.role), point.slot);
                    return;
                }
            }
        }
    }


    static void CheckWeaponPickup(int clientNum, const PlayerView& self)
    {
        BotState& bot = bots[clientNum];
        const int now = ServerTimeMs();
        const bool isBusy = bot.task.kind == TaskPickup || bot.targetClient >= 0 || IsUsingObjective(clientNum);
        if (now < bot.pickupCheckTime || isBusy)
        {
            return;
        }
        bot.pickupCheckTime = now + JitterMs(Pickup::checkMs);
        bool isDry = false;
        if (!IsLowOnAmmo(PlayerStateOf(clientNum), &isDry))
        {
            return;
        }
        WeaponPickup pickup = {};
        if (!TryFindWeaponPickup(clientNum, self, &pickup))
        {
            return;
        }
        const int node = waypoints::Nearest(pickup.origin);
        if (node < 0)
        {
            return;
        }
        int priority = PriorityHelp;
        const char* dryNote = "";
        if (isDry)
        {
            priority = PriorityLost;
            dryNote = ", dry";
        }
        const char* source = "ammo";
        if (pickup.isSwap)
        {
            source = "swap";
        }
        Task task = MakeTask(TaskPickup, priority, source);
        task.entity = pickup.entity;
        task.isSwap = pickup.isSwap;
        task.node = node;
        task.point[0] = pickup.origin[0];
        task.point[1] = pickup.origin[1];
        task.point[2] = pickup.origin[2];
        task.until = now + Pickup::taskMs;
        if (RequestTask(clientNum, task))
        {
            if (pickup.isSwap)
            {
                bot.pickupAvoidWeapon = FirstHeldRealWeapon(PlayerStateOf(clientNum));
                bot.pickupAvoidWeaponUntil = now + TaskTiming::failedTargetAvoidMs;
            }
            BotLog("pickup client %d goes for item %d (%s%s) at %.0f %.0f %.0f", clientNum, pickup.entity,
                source, dryNote, pickup.origin[0], pickup.origin[1], pickup.origin[2]);
        }
    }


    void PlanLife(int clientNum, const PlayerView& self)
    {
        BotState& bot = bots[clientNum];
        const Personality& personality = bot.personality;
        const int now = ServerTimeMs();
        float feet[3];
        FeetOf(self, feet);

        bot.queueCount = 0;
        bot.task = Task{};
        bot.interrupted = Task{};
        bot.taskPickNotBeforeTime = 0;
        bot.lanePenaltyScale = Flrand(RoamStyle::laneScaleMin, RoamStyle::laneScaleMax);

        const int roamBias = RoamStyle::biasByArchetype[personality.archetype];
        bot.isRoamer = tuning.type == 1 && RollPercent(tuning.roam * roamBias / 100);

        float openingPoint[3];
        const bool hasOpening = IsOpening(now) && PickOpeningPoint(feet, self.team, openingPoint);
        if (hasOpening)
        {
            Task opening = MakeTask(TaskPush, PriorityPlan, "opening");
            opening.point[0] = openingPoint[0];
            opening.point[1] = openingPoint[1];
            opening.point[2] = openingPoint[2];
            Queue(bot, opening);
        }

        if (bot.hasDeathPos && bot.lastAttacker >= 0 && RollPercent(ScaleByTrait(tuning.revenge, personality.aggression)))
        {
            const int killer = bot.lastAttacker;
            if (IsEnemy(self, ReadPlayerView(killer)))
            {
                if (tuning.type == 1 && !bot.isRoamer)
                {
                    Task hunt = MakeTask(TaskHunt, PriorityPlan, "revenge");
                    hunt.client = killer;
                    hunt.until = HuntTask::revengeMinMs
                        + static_cast<int>(NextRand() % static_cast<unsigned int>(HuntTask::revengeSpanMs));
                    Queue(bot, hunt);
                    bot.huntKnownClient = killer;
                    bot.huntKnownPos[0] = bot.deathPos[0];
                    bot.huntKnownPos[1] = bot.deathPos[1];
                    bot.huntKnownPos[2] = bot.deathPos[2];
                    bot.huntKnownTime = now;
                    bot.huntDriftYaw = Flrand(0.0f, 6.2831853f);
                }
                else
                {
                    Task push = MakeTask(TaskPush, PriorityPlan, "revenge");
                    push.point[0] = bot.deathPos[0];
                    push.point[1] = bot.deathPos[1];
                    push.point[2] = bot.deathPos[2];
                    Queue(bot, push);
                }
                BotLog("revenge client %d goes after client %d", clientNum, killer);
            }
        }
        bot.hasDeathPos = false;
        bot.lastAttacker = -1;

        Task objective;
        if (IsObjectiveMode() && RollPercent(personality.objectiveDrive) && PickObjectiveTask(clientNum, self, &objective))
        {
            Queue(bot, objective);
        }

        switch (personality.archetype)
        {
        case ArchetypeCamper:
        {
            Task hold;
            if (MakeHoldTask(clientNum, feet, HoldTask::searchMinUnits, HoldTask::searchMaxUnits,
                             HoldDurationMs(personality, true), "plan", &hold))
            {
                Queue(bot, hold);
            }
            break;
        }
        case ArchetypeAnchor:
        {
            const float* holdAround = feet;
            if (hasOpening)
            {
                holdAround = openingPoint;
            }
            Task hold;
            if (MakeHoldTask(clientNum, holdAround, HoldTask::searchMinUnits, HoldTask::searchMaxUnits,
                             HoldDurationMs(personality, false), "plan", &hold))
            {
                Queue(bot, hold);
            }
            break;
        }
        case ArchetypeFlanker:
        {
            const int far = DrawNodeInBand(self, feet, FlankRoam::minUnits, FlankRoam::maxUnits, FlankRoam::tries);
            if (far >= 0)
            {
                Task flank = MakeTask(TaskRoam, PriorityPlan, "flank");
                flank.node = far;
                Queue(bot, flank);
            }
            break;
        }
        case ArchetypeSniper:
        {
            if (!personality.isQuickscoper)
            {
                Task hold;
                if (MakeHoldTask(clientNum, feet, HoldTask::searchMinUnits, HoldTask::searchMaxUnits,
                                 HoldDurationMs(personality, true), "plan", &hold))
                {
                    Queue(bot, hold);
                }
            }
            break;
        }
        case ArchetypeSupport:
        {
            const int mate = PickFollowTarget(clientNum, self);
            if (mate >= 0)
            {
                Task follow = MakeTask(TaskFollow, PriorityPlan, "plan");
                follow.client = mate;
                follow.until = IrandMs(FollowTask::minMs, FollowTask::maxMs);
                Queue(bot, follow);
            }
            break;
        }
        default:
            break;
        }

        if (debugOn)
        {
            char plan[128] = "";
            for (int i = 0; i < bot.queueCount; ++i)
            {
                _snprintf_s(plan + std::strlen(plan), sizeof(plan) - std::strlen(plan), _TRUNCATE, "%s%s",
                    i ? ", " : "", TaskName(bot.queue[i].kind));
            }
            BotLog("plan client %d %s%s lane %.2f: %s", clientNum, ArchetypeName(personality.archetype),
                bot.isRoamer ? " roamer" : "", bot.lanePenaltyScale, bot.queueCount ? plan : "the picker's draw");
        }
        (void)now;
    }


    static bool TryStartSpawnPush(int clientNum, const PlayerView& self, int now)
    {
        const Personality& personality = bots[clientNum].personality;
        float spawnGoal[3];
        if (!RollPercent(SpawnPush::basePercent + personality.aggression / 4) || !TryGetEnemySpawnGoal(self, spawnGoal))
        {
            return false;
        }
        Task push = MakeTask(TaskPush, PriorityPlan, "spawns");
        push.point[0] = spawnGoal[0];
        push.point[1] = spawnGoal[1];
        push.point[2] = spawnGoal[2];
        push.until = now + JitterMs(SpawnPush::durationMs);
        SetTask(clientNum, push, "starts");
        return true;
    }


    static void PickTask(int clientNum, const PlayerView& self)
    {
        BotState& bot = bots[clientNum];
        const Personality& personality = bot.personality;
        const int now = ServerTimeMs();
        float feet[3];
        FeetOf(self, feet);

        Task objective;
        if (IsObjectiveMode() && RollPercent(personality.objectiveDrive) && PickObjectiveTask(clientNum, self, &objective))
        {
            StartsNow(objective, now);
            SetTask(clientNum, objective, "starts");
            return;
        }

        const bool isSniper = personality.archetype == ArchetypeSniper;
        const bool holdsLong = isSniper && !personality.isQuickscoper;
        int holdChance = HoldTask::pickBasePercent + personality.caution / 3;
        if (personality.isQuickscoper)
        {
            holdChance = 0;
            if (isSniper)
            {
                holdChance = HoldTask::quickscoperPercent;
            }
        }
        if (personality.archetype == ArchetypeAnchor)
        {
            holdChance = HoldTask::anchorBasePercent + personality.caution / 2;
        }
        bool holdsLongHere = holdsLong;
        if (personality.archetype == ArchetypeCamper)
        {
            holdChance = HoldTask::anchorBasePercent + personality.caution / 2 + HoldTask::camperExtraPercent;
            holdsLongHere = true;
        }
        if (RollPercent(holdChance))
        {
            Task hold;
            if (MakeHoldTask(clientNum, feet, HoldTask::searchMinUnits, HoldTask::searchMaxUnits,
                             HoldDurationMs(personality, holdsLongHere), "picked", &hold))
            {
                SetTask(clientNum, hold, "starts");
                return;
            }
        }

        if (RollPercent(personality.teamplay / 5))
        {
            const int mate = PickFollowTarget(clientNum, self);
            if (mate >= 0)
            {
                Task follow = MakeTask(TaskFollow, PriorityPlan, "picked");
                follow.client = mate;
                follow.until = now + IrandMs(FollowTask::minMs, FollowTask::maxMs);
                SetTask(clientNum, follow, "starts");
                return;
            }
        }

        const bool mayHunt = tuning.type == 1 && !bot.isRoamer && now >= bot.huntPauseUntilTime;
        if (mayHunt)
        {
            const int enemy = PickHuntTarget(clientNum, self);
            if (enemy >= 0)
            {
                Task hunt = MakeTask(TaskHunt, PriorityPlan, "picked");
                hunt.client = enemy;
                hunt.until = now + SharedTiming::huntRetargetMinMs
                    + static_cast<int>(NextRand() % static_cast<unsigned int>(HuntTask::retargetSpanMs));
                SetTask(clientNum, hunt, "starts");
                BotLog("hunt client %d picks client %d%s", clientNum, enemy, IsHuman(enemy) ? " (player)" : "");
                return;
            }

            if (TryStartSpawnPush(clientNum, self, now))
            {
                return;
            }

            Task stopgap = MakeTask(TaskRoam, PriorityPlan, "stopgap");
            stopgap.until = now + JitterMs(Stopgap::roamMs);
            if (bot.stopgapGoal >= 0 && bot.stopgapGoal < waypoints::Count()
                && DistanceSq2D(self.eye, waypoints::Origin(bot.stopgapGoal)) > Stopgap::keepSq)
            {
                stopgap.node = bot.stopgapGoal;
            }
            SetTask(clientNum, stopgap, "starts");
            return;
        }

        if (TryStartSpawnPush(clientNum, self, now))
        {
            return;
        }

        Task roam = MakeTask(TaskRoam, PriorityPlan, "picked");
        SetTask(clientNum, roam, "starts");
    }


    void TickTasks(int clientNum, const PlayerView& self)
    {
        BotState& bot = bots[clientNum];
        const int now = ServerTimeMs();

        if (!bot.lifePlanned)
        {
            bot.lifePlanned = true;
            PlanLife(clientNum, self);
        }

        if (bot.pendingHelpTime != 0 && now >= bot.pendingHelpTime)
        {
            bot.pendingHelpTime = 0;
            const int attacker = bot.pendingHelpAttacker;
            if (attacker >= 0 && IsEnemy(self, ReadPlayerView(attacker)))
            {
                bool isAnswered = false;
                if (tuning.type == 1 && !bot.isRoamer)
                {
                    isAnswered = RequestHunt(clientNum, attacker, now + HuntTask::helpMs, PriorityHelp, "help");
                    if (isAnswered)
                    {
                        bot.huntKnownClient = attacker;
                        bot.huntKnownPos[0] = bot.pendingHelpPoint[0];
                        bot.huntKnownPos[1] = bot.pendingHelpPoint[1];
                        bot.huntKnownPos[2] = bot.pendingHelpPoint[2];
                        bot.huntKnownTime = now;
                        bot.huntDriftYaw = Flrand(0.0f, 6.2831853f);
                    }
                }
                else
                {
                    isAnswered = RequestPush(clientNum, bot.pendingHelpPoint, PriorityHelp, "help");
                }
                if (isAnswered)
                {
                    BotLog("help client %d answers client %d against client %d", clientNum, bot.pendingHelpFrom, attacker);
                }
            }
        }

        const int forced = ForcedTargetFor(clientNum, self);
        if (forced >= 0 && !(bot.task.kind == TaskHunt && bot.task.client == forced))
        {
            RequestHunt(clientNum, forced, now + HuntTask::forcedMs, PriorityHelp, "forced");
        }

        if (bot.task.objectiveRole != RoleNone)
        {
            const char* reason = ObjectiveEndReason(self, bot.task);
            if (reason)
            {
                EndTask(clientNum, reason);
            }
        }
        CheckObjectiveUrgency(clientNum, self);
        CheckWeaponPickup(clientNum, self);

        Task& task = bot.task;

        switch (task.kind)
        {
        case TaskHunt:
        {
            const PlayerView hunted = task.client >= 0 ? ReadPlayerView(task.client) : PlayerView{};
            const bool isGone = task.client < 0 || task.client == clientNum || !IsEnemy(self, hunted)
                || (tuning.ignoreHumans != 0 && IsHuman(task.client));
            if (!isGone && now < task.until)
            {
                break;
            }

            const bool hasKnownSpot = bot.huntKnownClient == task.client && bot.huntKnownTime != 0
                && now - bot.huntKnownTime < SharedTiming::intelMaxAgeMs && DistanceSq2D(self.eye, bot.huntKnownPos) > TaskTiming::carryOnMinSq;
            const float knownSpot[3] = { bot.huntKnownPos[0], bot.huntKnownPos[1], bot.huntKnownPos[2] };
            if (isGone)
            {
                EndTask(clientNum, "target gone");
            }
            else
            {
                EndTask(clientNum, "re-roll");
            }
            if (hasKnownSpot && bot.task.kind == TaskNone)
            {
                Task carryOn = MakeTask(TaskPush, PriorityPlan, "carry on");
                carryOn.point[0] = knownSpot[0];
                carryOn.point[1] = knownSpot[1];
                carryOn.point[2] = knownSpot[2];
                SetTask(clientNum, carryOn, "starts");
            }
            break;
        }
        case TaskFollow:
        {
            const PlayerView mate = task.client >= 0 ? ReadPlayerView(task.client) : PlayerView{};
            if (task.client < 0 || task.client == clientNum || !mate.isPlaying
                || (self.team != 0 && mate.team != self.team))
            {
                EndTask(clientNum, "teammate gone");
            }
            else if (task.client < clientNum && bots[task.client].task.kind == TaskFollow
                     && bots[task.client].task.client == clientNum)
            {
                EndTask(clientNum, "mutual follow");
            }
            else if (now >= task.until)
            {
                EndTask(clientNum, "time");
            }
            break;
        }
        case TaskRoam:
        case TaskPush:
            if (task.until != 0 && now >= task.until)
            {
                EndTask(clientNum, "time");
            }
            break;
        case TaskPickup:
        {
            float itemOrigin[3];
            bool isDry = false;
            if (!IsWeaponPickupThere(task.entity, itemOrigin))
            {
                EndTask(clientNum, "item gone");
            }
            else if (!IsLowOnAmmo(PlayerStateOf(clientNum), &isDry))
            {
                EndTask(clientNum, "ammo up");
            }
            else if (now >= task.until)
            {
                EndTask(clientNum, "time");
            }
            break;
        }
        case TaskCover:
        case TaskHold:
        case TaskDefend:
        case TaskCapture:
        case TaskDefuse:
            if (task.stage == 1 && now >= task.until)
            {
                EndTask(clientNum, "time");
            }
            else if (task.stage == 0 && now - bot.taskStartTime > TaskTiming::overdueMs)
            {
                EndTask(clientNum, "overdue");
            }
            break;
        default:
            break;
        }

        if (bot.task.kind != TaskNone || now < bot.taskPickNotBeforeTime)
        {
            return;
        }
        if (!PopQueue(clientNum))
        {
            PickTask(clientNum, self);
        }
    }


    bool RequestTask(int clientNum, const Task& task)
    {
        BotState& bot = bots[clientNum];
        const Task& current = bot.task;
        if (current.kind != TaskNone && task.priority < current.priority)
        {
            return false;
        }
        if (IsUsingObjective(clientNum) && task.priority < PriorityCover)
        {
            return false;
        }

        const bool isSpell = current.kind == TaskHold || current.kind == TaskFollow
            || current.kind == TaskCapture || current.kind == TaskDefend
            || current.kind == TaskDefuse;
        const bool isResumable = current.priority == PriorityPlan || current.priority == PriorityObjective
            || current.priority == PriorityCarry;
        if (current.kind != TaskNone && isResumable && task.priority > current.priority && isSpell)
        {
            bot.interrupted = current;
        }
        SetTask(clientNum, task, "takes over");
        return true;
    }


    bool RequestPush(int clientNum, const float* point, int priority, const char* source)
    {
        Task push = MakeTask(TaskPush, priority, source);
        push.point[0] = point[0];
        push.point[1] = point[1];
        push.point[2] = point[2];
        return RequestTask(clientNum, push);
    }


    bool RequestCoverAt(int clientNum, const float* point, float lookYaw)
    {
        Task cover = MakeTask(TaskCover, PriorityCover, "cover");
        cover.point[0] = point[0];
        cover.point[1] = point[1];
        cover.point[2] = point[2];
        cover.lookYaw = lookYaw;
        cover.until = bots[clientNum].personality.archetype == ArchetypeSniper
            ? CoverTask::sniperHoldMs
            : CoverTask::holdMs;
        return RequestTask(clientNum, cover);
    }


    bool RequestHunt(int clientNum, int client, int untilTime, int priority, const char* source)
    {
        BotState& bot = bots[clientNum];
        if (bot.task.kind == TaskHunt && bot.task.client == client)
        {
            if (untilTime > bot.task.until)
            {
                bot.task.until = untilTime;
            }
            return true;
        }
        Task hunt = MakeTask(TaskHunt, priority, source);
        hunt.client = client;
        hunt.until = untilTime;
        return RequestTask(clientNum, hunt);
    }


    void OnGoalReached(int clientNum)
    {
        BotState& bot = bots[clientNum];
        Task& task = bot.task;
        const int now = ServerTimeMs();
        if (task.stage == 1)
        {
            return;
        }

        switch (task.kind)
        {
        case TaskRoam:
        case TaskPush:
            if (task.kind == TaskRoam)
            {
                bot.stopgapGoal = -1;
            }
            if (TryContinueSearch(clientNum))
            {
                break;
            }
            if (bot.goalNode >= 0 && !bot.personality.isMeleeOnly
                && RollPercent(HoldTask::arrivalPercent + bot.personality.caution / 4))
            {
                task.kind = TaskHold;
                task.node = bot.goalNode;
                task.stage = 1;
                task.source = "arrival";
                task.until = now + IrandMs(HoldTask::arrivalMinMs, HoldTask::arrivalMaxMs) * (50 + bot.personality.caution) / 100;
                task.lookYaw = PickLookYaw(clientNum, ReadPlayerView(clientNum));
                bot.holdCrouched = RollPercent(bot.personality.caution * tuning.stance / 100);
                bot.holdProne = RollHoldProne(clientNum, task, now);
                bot.holdSweepStartTime = now;
                bot.holdGlanceNextTime = now + IrandMs(HoldGlance::gapMinMs, HoldGlance::gapMaxMs);
                bot.holdGlanceUntilTime = 0;
                BotLog("hold client %d stops at node %d for %d ms on arrival", clientNum, task.node, task.until - now);
                break;
            }
            if (RollPercent(ArriveLook::percent))
            {
                bot.arriveLookUntilTime = now + IrandMs(ArriveLook::minMs, ArriveLook::maxMs);
                bot.arriveLookStartTime = now;
                bot.arriveLookYaw = PickLookYaw(clientNum, ReadPlayerView(clientNum));
                bot.sweepSign = (NextRand() & 1u) ? 1.0f : -1.0f;
            }
            EndTask(clientNum, "arrived");
            break;
        case TaskPickup:
            task.stage = 1;
            task.lookYaw = PickLookYaw(clientNum, ReadPlayerView(clientNum));
            BotLog("pickup client %d at node %d for item %d", clientNum, task.node, task.entity);
            break;
        case TaskCover:
            task.stage = 1;
            task.until = now + (task.until > 0 ? task.until : CoverTask::holdMs);
            BotLog("cover client %d holds at %.0f %.0f %.0f", clientNum, task.point[0], task.point[1], task.point[2]);
            break;
        case TaskHold:
        case TaskDefend:
        case TaskCapture:
        case TaskDefuse:
            task.stage = 1;
            task.until = now + (task.until > 0 ? task.until : HoldTask::minMs);
            if (task.kind == TaskCapture || task.kind == TaskDefuse)
            {
                task.lookYaw = PickLookYaw(clientNum, ReadPlayerView(clientNum));
            }
            bot.holdCrouched = (task.kind == TaskHold || task.kind == TaskDefend)
                && RollPercent(bot.personality.caution * tuning.stance / 100);
            bot.holdProne = (task.kind == TaskHold || task.kind == TaskDefend) && RollHoldProne(clientNum, task, now);
            bot.holdSweepStartTime = now;
            bot.holdGlanceNextTime = now + IrandMs(HoldGlance::gapMinMs, HoldGlance::gapMaxMs);
            bot.holdGlanceUntilTime = 0;
            {
                const char* stanceNote = "";
                if (bot.holdProne)
                {
                    stanceNote = " prone";
                }
                else if (bot.holdCrouched)
                {
                    stanceNote = " crouched";
                }
                BotLog("%s client %d at node %d for %d ms%s", TaskName(task.kind), clientNum, task.node,
                    task.until - now, stanceNote);
            }
            break;
        default:
            break;
        }
    }


    void OnKillConfirmed(int clientNum)
    {
        BotState& bot = bots[clientNum];
        Task& task = bot.task;
        if ((task.kind != TaskHold && task.kind != TaskDefend) || task.stage != 1 || task.node < 0)
        {
            return;
        }
        if (bot.holdKillsNode != task.node)
        {
            bot.holdKillsNode = task.node;
            bot.holdKills = 0;
        }
        ++bot.holdKills;
        int killLimit = Relocate::kills;
        if (bot.personality.archetype == ArchetypeSniper)
        {
            killLimit = Relocate::killsSniper;
        }
        if (bot.holdKills < killLimit || !RollPercent(Relocate::basePercent + bot.personality.caution / 2))
        {
            return;
        }
        const float* origin = waypoints::Origin(task.node);
        bot.relocateFrom[0] = origin[0];
        bot.relocateFrom[1] = origin[1];
        bot.relocateFrom[2] = origin[2];
        bot.hasRelocateFrom = true;
        bot.holdKills = 0;
        const int now = ServerTimeMs();
        task.until = now + IrandMs(Relocate::delayMinMs, Relocate::delayMaxMs);
        BotLog("relocate client %d leaves node %d after %d kills from it", clientNum, task.node, killLimit);
    }

    void OnGoalFailed(int clientNum, const char* reason)
    {
        BotState& bot = bots[clientNum];
        const int now = ServerTimeMs();
        if (bot.task.kind == TaskRoam)
        {
            bot.stopgapGoal = -1;
        }
        if (bot.task.kind == TaskHunt)
        {
            bot.huntPauseUntilTime = now + JitterMs(SharedTiming::huntPauseMs);
        }
        EndTask(clientNum, reason);
        bot.taskPickNotBeforeTime = now + JitterMs(TaskTiming::restMs);
    }


    bool IsHolding(int clientNum)
    {
        const Task& task = bots[clientNum].task;
        if (task.stage != 1)
        {
            return false;
        }
        return task.kind == TaskCover || task.kind == TaskHold || task.kind == TaskDefend || task.kind == TaskCapture
            || task.kind == TaskDefuse || task.kind == TaskPickup;
    }


    static bool RollHoldProne(int clientNum, const Task& task, int now)
    {
        const BotState& bot = bots[clientNum];
        if (tuning.prone == 0 || tuning.stance == 0 || task.until - now < HoldTask::proneMinMs || bot.personality.isQuickscoper
            || bot.personality.isMeleeOnly)
        {
            return false;
        }
        if (!RollPercent(ScaleByTrait(HoldTask::pronePercent * tuning.stance / 100, bot.personality.caution)))
        {
            return false;
        }
        const PlayerView self = ReadPlayerView(clientNum);
        const float yawRad = task.lookYaw / radToDeg;
        const float proneEye[3] = { self.eye[0], self.eye[1], self.feetZ + HoldTask::proneEyeRise };
        const float ahead[3] = { proneEye[0] + std::cos(yawRad) * HoldTask::proneViewUnits,
                                 proneEye[1] + std::sin(yawRad) * HoldTask::proneViewUnits, proneEye[2] };
        return G_LocationalTracePassed(proneEye, ahead, clientNum, ENTITYNUM_NONE, MASK_BOT_SIGHT_GLASS, nullptr) != 0;
    }


    bool HoldView(int clientNum, const PlayerView& self, BotInput& input, bool allowTurn)
    {
        if (!IsHolding(clientNum))
        {
            return false;
        }
        BotState& bot = bots[clientNum];
        const Task& task = bot.task;
        const Personality& personality = bot.personality;
        const int now = ServerTimeMs();

        if (task.kind == TaskCover)
        {
            if (allowTurn)
            {
                TurnView(clientNum, input, task.lookYaw, 0.0f, "cover");
            }
            input.buttons |= BUTTON_CROUCH;
            return true;
        }

        const WeaponInfo weapon = ReadWeapon(PlayerStateOf(clientNum));
        const bool isSightGun = (weapon.weapClass == weapClassSniper && !personality.isQuickscoper)
            || weapon.weapClass == weapClassRifle || weapon.weapClass == weapClassMg;
        const bool isObjectiveSpot = task.kind == TaskCapture || task.kind == TaskDefuse
            || task.kind == TaskPickup;
        const bool isScoped = !isObjectiveSpot && weapon.index && isSightGun;
        float sweep = HoldSweep::deg;
        if (isObjectiveSpot)
        {
            sweep = HoldSweep::captureDeg;
        }
        else if (isScoped)
        {
            sweep = HoldSweep::scopedDeg;
        }
        const float phase = static_cast<float>(now - bot.holdSweepStartTime) * (6.2831853f / static_cast<float>(HoldSweep::periodMs));
        float yaw = task.lookYaw + std::sin(phase) * sweep
            + std::sin(phase * HoldSweep::harmonic + personality.wobblePhase) * sweep * HoldSweep::harmonicShare;
        const bool isPressingUse = IsUsingObjective(clientNum);
        if (isPressingUse)
        {
            yaw = task.lookYaw;
        }
        if (!isScoped && !isPressingUse)
        {
            if (now < bot.holdGlanceUntilTime)
            {
                yaw += bot.holdGlanceYawDeg;
            }
            else if (now >= bot.holdGlanceNextTime)
            {
                bot.holdGlanceNextTime = now + IrandMs(HoldGlance::gapMinMs, HoldGlance::gapMaxMs);
                if (!isObjectiveSpot)
                {
                    bot.holdCrouched = RollPercent(personality.caution);
                }
                if (RollPercent(100 - personality.sightDiscipline))
                {
                    float side = 1.0f;
                    if ((NextRand() & 1u) != 0)
                    {
                        side = -1.0f;
                    }
                    const float amount = Flrand(HoldGlance::yawMinDeg, HoldGlance::yawMaxDeg);
                    if (!IsViewOpen(clientNum, self, task.lookYaw + side * amount, HoldGlance::openUnits))
                    {
                        side = -side;
                    }
                    if (IsViewOpen(clientNum, self, task.lookYaw + side * amount, HoldGlance::openUnits))
                    {
                        bot.holdGlanceYawDeg = side * amount;
                        bot.holdGlanceUntilTime = now + IrandMs(HoldGlance::holdMinMs, HoldGlance::holdMaxMs);
                    }
                }
            }
        }

        if (allowTurn)
        {
            TurnView(clientNum, input, yaw, 0.0f, "hold");
        }
        if (bot.holdProne)
        {
            input.buttons |= BUTTON_PRONE;
            input.buttons &= ~BUTTON_CROUCH;
        }
        else if (bot.holdCrouched)
        {
            input.buttons |= BUTTON_CROUCH;
        }
        if (isScoped)
        {
            input.buttons |= BUTTON_ADS;
        }
        (void)self;
        return true;
    }


    int TaskHuntClient(int clientNum)
    {
        const Task& task = bots[clientNum].task;
        return task.kind == TaskHunt ? task.client : -1;
    }


    int HuntersOf(int clientNum, int enemy)
    {
        const int numClients = BotMaxClients();
        int hunters = 0;
        for (int k = 0; k < numClients; ++k)
        {
            if (k == clientNum || !bots[k].input.isActive || bots[k].isRoamer)
            {
                continue;
            }
            if (TaskHuntClient(k) == enemy)
            {
                ++hunters;
            }
        }
        return hunters;
    }


    bool IsHoldSpotTaken(int clientNum, const float* origin)
    {
        const int numClients = BotMaxClients();
        const float spreadSq = HoldTask::spreadUnits * HoldTask::spreadUnits;
        for (int k = 0; k < numClients; ++k)
        {
            if (k == clientNum || !bots[k].input.isActive)
            {
                continue;
            }
            const Task& other = bots[k].task;
            if ((other.kind != TaskHold && other.kind != TaskDefend) || other.node < 0)
            {
                continue;
            }
            if (DistanceSq2D(waypoints::Origin(other.node), origin) < spreadSq)
            {
                return true;
            }
        }
        return false;
    }


    static void StepToward(const PlayerView& self, const float* point, BotInput& input)
    {
        const float yaw = std::atan2(point[1] - self.eye[1], point[0] - self.eye[0]) * radToDeg;
        MoveTowards(yaw, input.angles[1], input);
        input.buttons &= ~(BUTTON_CROUCH | BUTTON_PRONE | BUTTON_SPRINT);
    }


    static bool IsUseInProgress(int clientNum)
    {
        return g_entities[clientNum].tagInfo != nullptr;
    }


    static void BackToRoute(BotState& bot, Task& task, int now)
    {
        if (task.stage == 1 && TimesFromArrival(task.kind) && task.until > now)
        {
            task.until -= now;
        }
        task.stage = 0;
        DropPath(bot);
    }


    static bool RunPickupAction(int clientNum, const PlayerView& self, BotInput& input)
    {
        BotState& bot = bots[clientNum];
        Task& task = bot.task;
        const int now = ServerTimeMs();
        float itemOrigin[3];
        const bool isFighting = bot.targetClient >= 0 && bot.noTraceTime == 0;
        if (isFighting || !IsWeaponPickupThere(task.entity, itemOrigin))
        {
            bot.useStartTime = 0;
            return false;
        }
        float feet[3];
        FeetOf(self, feet);
        const float distanceSq = DistanceSq2D(feet, itemOrigin);
        if (distanceSq > ObjectiveTask::approachMaxUnits * ObjectiveTask::approachMaxUnits)
        {
            bot.useStartTime = 0;
            BackToRoute(bot, task, now);
            return false;
        }
        float reach = Pickup::itemTouchUnits;
        if (task.isSwap)
        {
            reach = Pickup::swapReachUnits;
        }
        if (distanceSq > reach * reach)
        {
            bot.useStartTime = 0;
            StepToward(self, itemOrigin, input);
            return true;
        }
        if (!task.isSwap)
        {
            return false;
        }

        input.forward = 0;
        input.right = 0;
        if (now < bot.useRetryTime)
        {
            input.buttons &= ~BUTTON_USE;
            return true;
        }
        if (bot.useStartTime == 0)
        {
            bot.useStartTime = now;
            BotLog("pickup client %d presses use on item %d", clientNum, task.entity);
        }
        if (now - bot.useStartTime > Pickup::swapPressMs)
        {
            bot.useStartTime = 0;
            bot.useRetryTime = now + UseTask::releaseMs;
            input.buttons &= ~BUTTON_USE;
            return true;
        }
        input.buttons = BUTTON_USE;
        return true;
    }


    bool RunObjectiveAction(int clientNum, const PlayerView& self, BotInput& input)
    {
        BotState& bot = bots[clientNum];
        Task& task = bot.task;
        const int now = ServerTimeMs();
        if (task.kind == TaskPickup && task.stage == 1)
        {
            return RunPickupAction(clientNum, self, input);
        }
        const bool isUseTask = task.kind == TaskDefuse;
        if (isUseTask && task.stage == 0 && (bot.targetClient < 0 || bot.noTraceTime != 0))
        {
            const ObjectivePoint* early = FindObjective(self.team, task.objective);
            float earlyFeet[3];
            FeetOf(self, earlyFeet);
            if (early && early->trigger >= 0 && IsInsideUseTrigger(early->trigger, earlyFeet))
            {
                BotLog("%s client %d is inside the trigger short of node %d, starts there", TaskName(task.kind), clientNum,
                    task.node);
                OnGoalReached(clientNum);
                DropPath(bot);
                bot.navMode = "hold";
            }
        }
        if (task.stage != 1 || (!isUseTask && task.kind != TaskCapture))
        {
            bot.useStartTime = 0;
            bot.useInsideSince = 0;
            return false;
        }

        float feet[3];
        FeetOf(self, feet);
        const bool isFighting = bot.targetClient >= 0 && bot.noTraceTime == 0;
        const ObjectivePoint* point = FindObjective(self.team, task.objective);

        if (!isUseTask)
        {
            float spot[3] = { task.point[0], task.point[1], task.point[2] };
            if (point && point->carrier < 0)
            {
                spot[0] = point->origin[0];
                spot[1] = point->origin[1];
                spot[2] = point->origin[2];
            }
            float touchUnits = ObjectiveTask::captureTouchUnits;
            if (task.objectiveRole == RolePickup || CurrentGametype() == GametypeBe)
            {
                touchUnits = Pickup::touchUnits;
            }
            const float distanceSq = DistanceSq2D(feet, spot);
            if (isFighting || distanceSq <= touchUnits * touchUnits || distanceSq > ObjectiveTask::approachMaxUnits * ObjectiveTask::approachMaxUnits)
            {
                return false;
            }
            StepToward(self, spot, input);
            return true;
        }

        if (!point || point->trigger < 0)
        {
            bot.useStartTime = 0;
            bot.useInsideSince = 0;
            return false;
        }
        if (!IsInsideUseTrigger(point->trigger, feet))
        {
            bot.useStartTime = 0;
            bot.useInsideSince = 0;
            float centre[3];
            if (isFighting || !TryGetUseTriggerCentre(point->trigger, centre))
            {
                return false;
            }
            if (DistanceSq2D(feet, centre) > ObjectiveTask::approachMaxUnits * ObjectiveTask::approachMaxUnits)
            {
                BackToRoute(bot, task, now);
                return false;
            }
            StepToward(self, centre, input);
            return true;
        }

        if (bot.useInsideSince == 0)
        {
            bot.useInsideSince = now;
        }
        if (isFighting && (bot.useStartTime == 0 || now - bot.useStartTime < UseTask::fightMs))
        {
            if (bot.useStartTime != 0)
            {
                BotLog("use client %d lets go of %s to fight", clientNum, TaskName(task.kind));
            }
            bot.useStartTime = 0;
            return false;
        }

        input.forward = 0;
        input.right = 0;
        if (now - bot.useInsideSince < UseTask::settleMs || now < bot.useRetryTime)
        {
            input.buttons &= ~(BUTTON_USE | BUTTON_SPRINT);
            return true;
        }

        const bool isUseInProgress = IsUseInProgress(clientNum);
        if (bot.useStartTime == 0)
        {
            bot.useStartTime = now;
            BotLog("use client %d holds use for %s slot %d", clientNum, TaskName(task.kind), task.objective);
        }
        if (!isUseInProgress && now - bot.useStartTime > UseTask::retryMs)
        {
            BotLog("use client %d is not linked to the trigger after %d ms, lets go to press again", clientNum, now - bot.useStartTime);
            bot.useStartTime = 0;
            bot.useRetryTime = now + UseTask::releaseMs;
            input.buttons &= ~BUTTON_USE;
            return true;
        }
        input.buttons = BUTTON_USE;
        return true;
    }


    bool IsUsingObjective(int clientNum)
    {
        return bots[clientNum].useStartTime != 0;
    }


    const char* TaskLabel(int clientNum)
    {
        static char label[48];
        const Task& task = bots[clientNum].task;
        switch (task.kind)
        {
        case TaskNone:
            return "-";
        case TaskHunt:
            _snprintf_s(label, sizeof(label), _TRUNCATE, "hunt:%d", task.client);
            return label;
        case TaskFollow:
            _snprintf_s(label, sizeof(label), _TRUNCATE, "follow:%d", task.client);
            return label;
        case TaskHold:
        case TaskDefend:
        case TaskCapture:
        case TaskDefuse:
            _snprintf_s(label, sizeof(label), _TRUNCATE, "%s:%d%s", TaskName(task.kind), task.node, task.stage ? "*" : "");
            return label;
        case TaskCover:
            return task.stage ? "cover*" : "cover";
        default:
            return TaskName(task.kind);
        }
    }
}
