#include "botlib/control/objectives.h"
#include "botlib/control/ai.h"
#include "botlib/control/state.h"
#include "botlib/waypoints/waypoints.h"
#include <cstdio>
#include <cstring>

namespace qos::bots
{
    struct ObjectiveLimits
    {
        static constexpr int points      = 16;
        static constexpr int useTriggers = 32;
    };


    struct ObjectiveScan
    {
        static constexpr int   gametypeRecheckFrames = 20;
        static constexpr int   refreshFrames         = 2;
        static constexpr float nodeMoveUnits         = 32.0f;
    };

    struct PlayerBox
    {
        static constexpr float halfWidth           = 15.0f;
        static constexpr float standRoomLiftUnits  = 4.0f;
        static constexpr float standRoomHalfHeight = 31.0f;
        static constexpr float touchMargin         = 2.0f;
    };

    struct UseTrigger
    {
        static constexpr float reach         = 128.0f;
        static constexpr float eyeRise       = 60.0f;
        static constexpr int   sightMask     = 0x11;
        static constexpr float matchUnits    = 64.0f;
        static constexpr float fallbackUnits = 512.0f;
        static constexpr float moveUnits     = 8.0f;
    };

    struct GametypeEntry
    {
        const char* name;
        Gametype gametype;
    };

    static const GametypeEntry gametypeNames[] = {
        { "as", GametypeAs },
        { "be", GametypeBe },
        { "dm", GametypeDm },
        { "koth", GametypeKoth },
        { "os", GametypeOs },
        { "tdm", GametypeTdm },
        { "vs", GametypeVs },
        { "gg", GametypeTdm },
    };

    struct IconRole
    {
        const char* name;
        int role;
        bool hasLabel;
        int ownerTeam = 0;
        int ownerRole = RoleNone;
    };

    static const IconRole iconRoles[] = {
        { "compass_point_neutral", RoleCapture, false },
        { "compass_point_mi6", RoleCapture, false, 2, RoleDefend },
        { "compass_point_org", RoleCapture, false, 1, RoleDefend },
        { "compass_point_num", RoleDefend, true, 2, RoleDefuse },
        { "compass_point_golden", RolePickup, false },
        { "compass_waypoint_captureneutral", RoleCapture, false, 1, RoleDefend },
    };

    static Gametype currentGametype = GametypeUnknown;
    static char gametypeName[16] = "";
    static int gametypeRecheckTick = -1;
    static int refreshTick = -1;

    static ObjectivePoint points[BotLimits::teams][ObjectiveLimits::points] = {};
    static int pointCounts[BotLimits::teams] = {};
    static int lastRoles[BotLimits::teams][MAX_OBJECTIVES] = {};

    static int slotNodes[MAX_OBJECTIVES] = {};
    static bool hasSlotNode[MAX_OBJECTIVES] = {};
    static float slotNodeOrigins[MAX_OBJECTIVES][3] = {};

    static int useTriggerEntities[ObjectiveLimits::useTriggers] = {};
    static int useTriggerCount = 0;
    static bool hasScannedUseTriggers = false;
    static int useTriggerNodes[ObjectiveLimits::useTriggers] = {};
    static bool hasTriggerNode[ObjectiveLimits::useTriggers] = {};
    static float useTriggerNodeCentres[ObjectiveLimits::useTriggers][3] = {};


    static void ReadGametype()
    {
        const char* name = g_gametype.String();
        if (!name || std::strcmp(name, gametypeName) == 0)
        {
            return;
        }

        _snprintf_s(gametypeName, sizeof(gametypeName), _TRUNCATE, "%s", name);
        currentGametype = GametypeUnknown;
        for (const GametypeEntry& entry : gametypeNames)
        {
            if (std::strcmp(entry.name, name) == 0)
            {
                currentGametype = entry.gametype;
                break;
            }
        }
        BotLog("gametype %s%s", gametypeName, IsObjectiveMode() ? " (objective mode)" : " (kills)");
    }


    static bool TryMatchIcon(const char* icon, const IconRole** outEntry, char* outLabel)
    {
        for (const IconRole& entry : iconRoles)
        {
            const std::size_t length = std::strlen(entry.name);
            if (std::strncmp(icon, entry.name, length) != 0)
            {
                continue;
            }
            const char* rest = icon + length;
            if (*rest == 0)
            {
                *outEntry = &entry;
                *outLabel = 0;
                return true;
            }
            if (entry.hasLabel && rest[0] == '_' && rest[1] != 0 && rest[2] == 0)
            {
                *outEntry = &entry;
                *outLabel = rest[1];
                return true;
            }
        }
        return false;
    }


    static const char* IconNameOf(int icon)
    {
        if (icon <= 0 || icon >= CS_SERVER_MATERIALS_COUNT)
        {
            return nullptr;
        }
        const char* const name = SV_GetConfigstringConst(CS_SERVER_MATERIALS + icon);
        return name && *name ? name : nullptr;
    }


    static bool TryGetObjectiveOrigin(const objective_t* objective, float* outOrigin, int* outCarrier)
    {
        *outCarrier = -1;
        const int entNum = objective->entNum;
        if (entNum == ENTITYNUM_NONE || entNum < 0 || entNum >= MAX_GENTITIES)
        {
            const float* origin = objective->origin;
            outOrigin[0] = origin[0];
            outOrigin[1] = origin[1];
            outOrigin[2] = origin[2];
            return true;
        }
        const gentity_t* entity = &g_entities[entNum];
        const bool isPlayer = entity->client != nullptr;
        if (isPlayer && entNum <= clientLimit)
        {
            const PlayerView carrier = ReadPlayerView(entNum);
            if (!carrier.isPlaying)
            {
                return false;
            }
            FeetOf(carrier, outOrigin);
            *outCarrier = entNum;
            return true;
        }
        const float* origin = entity->r.currentOrigin;
        outOrigin[0] = origin[0];
        outOrigin[1] = origin[1];
        outOrigin[2] = origin[2];
        return true;
    }


    static int NodeForSlot(int slot, const float* origin)
    {
        if (!waypoints::IsLoaded())
        {
            return -1;
        }
        const float dx = origin[0] - slotNodeOrigins[slot][0];
        const float dy = origin[1] - slotNodeOrigins[slot][1];
        const float dz = origin[2] - slotNodeOrigins[slot][2];
        if (hasSlotNode[slot] && dx * dx + dy * dy + dz * dz < ObjectiveScan::nodeMoveUnits * ObjectiveScan::nodeMoveUnits)
        {
            return slotNodes[slot];
        }
        hasSlotNode[slot] = true;
        slotNodes[slot] = waypoints::Nearest(origin);
        slotNodeOrigins[slot][0] = origin[0];
        slotNodeOrigins[slot][1] = origin[1];
        slotNodeOrigins[slot][2] = origin[2];
        return slotNodes[slot];
    }


    static bool IsUseTriggerClass(const char* classname)
    {
        return classname && std::strcmp(classname, "trigger_use") == 0;
    }


    static const char* EntityClassname(const gentity_t* entity)
    {
        const unsigned short classname = entity->classname;
        if (!classname)
        {
            return nullptr;
        }
        return SL_ConvertToString(classname);
    }


    static void ScanUseTriggers()
    {
        useTriggerCount = 0;
        const gentity_t* entities = g_entities;
        for (int number = 0; number < MAX_GENTITIES && useTriggerCount < ObjectiveLimits::useTriggers; ++number)
        {
            const char* classname = EntityClassname(&entities[number]);
            if (!IsUseTriggerClass(classname))
            {
                continue;
            }
            useTriggerEntities[useTriggerCount] = number;
            useTriggerNodes[useTriggerCount] = -1;
            hasTriggerNode[useTriggerCount] = false;
            ++useTriggerCount;
        }
        hasScannedUseTriggers = true;
        BotLog("objectives: %d use trigger(s) on the map", useTriggerCount);
    }


    static bool TryGetUseTriggerBounds(int trigger, float* mins, float* maxs)
    {
        if (trigger < 0 || trigger >= useTriggerCount)
        {
            return false;
        }
        const gentity_t* entity = &g_entities[useTriggerEntities[trigger]];
        const char* classname = EntityClassname(entity);
        if (!IsUseTriggerClass(classname))
        {
            hasScannedUseTriggers = false;
            return false;
        }
        for (int axis = 0; axis < 3; ++axis)
        {
            mins[axis] = entity->r.absmin[axis];
            maxs[axis] = entity->r.absmax[axis];
        }
        return true;
    }


    static int FindUseTrigger(const float* origin)
    {
        if (!hasScannedUseTriggers)
        {
            ScanUseTriggers();
        }
        int best = -1;
        float bestSq = UseTrigger::fallbackUnits * UseTrigger::fallbackUnits;
        for (int trigger = 0; trigger < useTriggerCount; ++trigger)
        {
            float mins[3];
            float maxs[3];
            if (!TryGetUseTriggerBounds(trigger, mins, maxs))
            {
                continue;
            }
            const bool isNear = origin[0] > mins[0] - UseTrigger::matchUnits && origin[0] < maxs[0] + UseTrigger::matchUnits
                && origin[1] > mins[1] - UseTrigger::matchUnits && origin[1] < maxs[1] + UseTrigger::matchUnits
                && origin[2] > mins[2] - UseTrigger::matchUnits && origin[2] < maxs[2] + UseTrigger::matchUnits;
            float distanceSq = 0.0f;
            for (int axis = 0; axis < 3; ++axis)
            {
                const float offset = origin[axis] - (mins[axis] + maxs[axis]) * 0.5f;
                distanceSq += offset * offset;
            }
            if (isNear)
            {
                distanceSq *= 0.01f;
            }
            if (distanceSq < bestSq)
            {
                best = trigger;
                bestSq = distanceSq;
            }
        }
        return best;
    }


    static void NoteRoleChange(int team, const ObjectivePoint& point)
    {
        if (lastRoles[team][point.slot] == point.role)
        {
            return;
        }
        lastRoles[team][point.slot] = point.role;
        char labelText = '-';
        if (point.label)
        {
            labelText = point.label;
        }
        BotLog("objective team %d slot %d %s %c at %.0f %.0f %.0f carrier %d node %d trigger %d", team, point.slot,
            RoleName(point.role), labelText, point.origin[0], point.origin[1], point.origin[2], point.carrier,
            point.node, point.trigger);
    }


    static void ReadLiveObjectives()
    {
        bool isSeen[BotLimits::teams][MAX_OBJECTIVES] = {};
        for (int team = 0; team < BotLimits::teams; ++team)
        {
            pointCounts[team] = 0;
        }

        for (int slot = 0; slot < MAX_OBJECTIVES; ++slot)
        {
            const objective_t* objective = &level.objectives[slot];
            const int state = objective->state;
            if (state != OBJST_ACTIVE && state != OBJST_CURRENT)
            {
                continue;
            }
            const char* iconName = IconNameOf(objective->icon);
            if (!iconName)
            {
                continue;
            }
            const IconRole* entry = nullptr;
            char label = 0;
            if (!TryMatchIcon(iconName, &entry, &label))
            {
                continue;
            }

            ObjectivePoint point = {};
            point.slot = slot;
            point.role = entry->role;
            point.label = label;
            point.node = -1;
            point.trigger = -1;
            if (!TryGetObjectiveOrigin(objective, point.origin, &point.carrier))
            {
                continue;
            }
            if (point.role == RolePickup && point.carrier >= 0)
            {
                point.role = RoleKill;
            }
            if (point.carrier < 0)
            {
                point.node = NodeForSlot(slot, point.origin);
            }
            if (entry->ownerRole == RoleDefuse)
            {
                point.trigger = FindUseTrigger(point.origin);
            }

            const int team = objective->teamNum;
            for (int viewer = 0; viewer < BotLimits::teams; ++viewer)
            {
                if ((team != 0 && team != viewer) || pointCounts[viewer] >= ObjectiveLimits::points)
                {
                    continue;
                }
                ObjectivePoint& seen = points[viewer][pointCounts[viewer]];
                seen = point;
                if (entry->ownerTeam != 0 && entry->ownerTeam == viewer)
                {
                    seen.role = entry->ownerRole;
                }
                ++pointCounts[viewer];
                isSeen[viewer][slot] = true;
                NoteRoleChange(viewer, seen);
            }
        }

        for (int team = 0; team < BotLimits::teams; ++team)
        {
            for (int slot = 0; slot < MAX_OBJECTIVES; ++slot)
            {
                if (!isSeen[team][slot] && lastRoles[team][slot] != RoleNone)
                {
                    lastRoles[team][slot] = RoleNone;
                    BotLog("objective team %d slot %d gone", team, slot);
                }
            }
        }
    }


    void RefreshObjectives()
    {
        if (gametypeRecheckTick < 0 || debugTick - gametypeRecheckTick >= ObjectiveScan::gametypeRecheckFrames)
        {
            gametypeRecheckTick = debugTick;
            ReadGametype();
        }

        if (refreshTick >= 0 && debugTick - refreshTick < ObjectiveScan::refreshFrames)
        {
            return;
        }
        refreshTick = debugTick;
        if (currentGametype == GametypeUnknown)
        {
            for (int team = 0; team < BotLimits::teams; ++team)
            {
                pointCounts[team] = 0;
            }
            return;
        }
        ReadLiveObjectives();
    }


    void ForgetObjectives()
    {
        for (int team = 0; team < BotLimits::teams; ++team)
        {
            pointCounts[team] = 0;
            for (int slot = 0; slot < MAX_OBJECTIVES; ++slot)
            {
                lastRoles[team][slot] = RoleNone;
            }
        }
        for (int slot = 0; slot < MAX_OBJECTIVES; ++slot)
        {
            hasSlotNode[slot] = false;
        }
        useTriggerCount = 0;
        hasScannedUseTriggers = false;
        gametypeName[0] = 0;
        currentGametype = GametypeUnknown;
        gametypeRecheckTick = -1;
        refreshTick = -1;
    }


    Gametype CurrentGametype()
    {
        return currentGametype;
    }


    const char* GametypeName()
    {
        return gametypeName[0] ? gametypeName : "?";
    }


    const char* RoleName(int role)
    {
        static const char* const names[RoleCount] = {
            "none", "capture", "defend", "defuse", "pickup", "kill",
        };
        if (role < 0 || role >= RoleCount)
        {
            return "?";
        }
        return names[role];
    }


    bool IsTeamBased()
    {
        return currentGametype != GametypeDm && currentGametype != GametypeOs && currentGametype != GametypeAs;
    }


    bool IsObjectiveMode()
    {
        switch (currentGametype)
        {
        case GametypeKoth:
        case GametypeAs:
        case GametypeBe:
        case GametypeVs:
            return true;
        default:
            return false;
        }
    }


    int ObjectiveCount(int team)
    {
        if (team < 0 || team >= BotLimits::teams)
        {
            return 0;
        }
        return pointCounts[team];
    }


    const ObjectivePoint& ObjectiveAt(int team, int index)
    {
        return points[team][index];
    }


    const ObjectivePoint* FindObjective(int team, int slot)
    {
        for (int i = 0; i < ObjectiveCount(team); ++i)
        {
            if (points[team][i].slot == slot)
            {
                return &points[team][i];
            }
        }
        return nullptr;
    }


    bool TryGetCompassCarrier(int team, int clientNum, float* outFeet)
    {
        for (int i = 0; i < ObjectiveCount(team); ++i)
        {
            const ObjectivePoint& point = points[team][i];
            if (point.role == RoleKill && point.carrier == clientNum)
            {
                outFeet[0] = point.origin[0];
                outFeet[1] = point.origin[1];
                outFeet[2] = point.origin[2];
                return true;
            }
        }
        return false;
    }


    static bool HasUseSight(const float* from, const float* to)
    {
        static const float pointSize[3] = { 0.0f, 0.0f, 0.0f };
        return G_TraceCapsuleComplete(from, pointSize, pointSize, to, ENTITYNUM_NONE, UseTrigger::sightMask);
    }


    bool IsInsideUseTrigger(int trigger, const float* feet)
    {
        float mins[3];
        float maxs[3];
        if (!TryGetUseTriggerBounds(trigger, mins, maxs))
        {
            return false;
        }
        const float eye[3] = { feet[0], feet[1], feet[2] + UseTrigger::eyeRise };
        const float centre[3] = { (mins[0] + maxs[0]) * 0.5f, (mins[1] + maxs[1]) * 0.5f, (mins[2] + maxs[2]) * 0.5f };
        const float dx = centre[0] - eye[0];
        const float dy = centre[1] - eye[1];
        const float dz = centre[2] - eye[2];
        const float useReach = UseTrigger::reach - PlayerBox::touchMargin;
        return dx * dx + dy * dy + dz * dz < useReach * useReach && HasUseSight(eye, centre);
    }


    bool TryGetUseTriggerCentre(int trigger, float* out)
    {
        float mins[3];
        float maxs[3];
        if (!TryGetUseTriggerBounds(trigger, mins, maxs))
        {
            return false;
        }
        out[0] = (mins[0] + maxs[0]) * 0.5f;
        out[1] = (mins[1] + maxs[1]) * 0.5f;
        out[2] = mins[2];
        return true;
    }


    static bool HasStandingRoom(const float* origin)
    {
        const float start[3] = { origin[0], origin[1], origin[2] + PlayerBox::standRoomLiftUnits };
        const Bounds bounds = { { 0.0f, 0.0f, PlayerBox::standRoomHalfHeight }, { PlayerBox::halfWidth, PlayerBox::halfWidth, PlayerBox::standRoomHalfHeight } };
        trace_t trace = {};
        BotTrace(&trace, start, start, &bounds, MASK_DEADSOLID);
        return trace.startsolid == 0 && trace.allsolid == 0;
    }


    int UseTriggerNode(int trigger)
    {
        float centre[3];
        if (!waypoints::IsLoaded() || !TryGetUseTriggerCentre(trigger, centre))
        {
            return -1;
        }
        const float dx = centre[0] - useTriggerNodeCentres[trigger][0];
        const float dy = centre[1] - useTriggerNodeCentres[trigger][1];
        const float dz = centre[2] - useTriggerNodeCentres[trigger][2];
        if (hasTriggerNode[trigger] && dx * dx + dy * dy + dz * dz < UseTrigger::moveUnits * UseTrigger::moveUnits)
        {
            return useTriggerNodes[trigger];
        }
        hasTriggerNode[trigger] = true;

        int best = -1;
        float bestSq = 0.0f;
        int bestBlocked = -1;
        float bestBlockedSq = 0.0f;
        for (int node = 0; node < waypoints::Count(); ++node)
        {
            if (waypoints::ChildCount(node) == 0 || !IsInsideUseTrigger(trigger, waypoints::Origin(node)))
            {
                continue;
            }
            const float distanceSq = DistanceSq2D(waypoints::Origin(node), centre);
            if (!HasStandingRoom(waypoints::Origin(node)))
            {
                if (bestBlocked < 0 || distanceSq < bestBlockedSq)
                {
                    bestBlocked = node;
                    bestBlockedSq = distanceSq;
                }
                continue;
            }
            if (best < 0 || distanceSq < bestSq)
            {
                best = node;
                bestSq = distanceSq;
            }
        }
        if (best < 0)
        {
            best = bestBlocked;
        }
        else if (bestBlocked >= 0 && bestBlockedSq < bestSq)
        {
            BotLog("objectives: use trigger %d skips node %d, no standing room there", trigger, bestBlocked);
        }
        useTriggerNodes[trigger] = best;
        useTriggerNodeCentres[trigger][0] = centre[0];
        useTriggerNodeCentres[trigger][1] = centre[1];
        useTriggerNodeCentres[trigger][2] = centre[2];
        BotLog("objectives: use trigger %d (entity %d) node %d", trigger, useTriggerEntities[trigger], best);
        return best;
    }
}
