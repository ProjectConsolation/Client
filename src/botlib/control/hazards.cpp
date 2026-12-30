#include "botlib/control/ai.h"
#include "botlib/control/objectives.h"
#include "botlib/waypoints/waypoints.h"
#include <cmath>
#include <cstring>

namespace qos::bots
{
    struct HazardLimits
    {
        static constexpr int hazards = 96;
        static constexpr int smokes  = 16;
    };

    struct GrenadeDanger
    {
        static constexpr float noticeUnits  = 350.0f;
        static constexpr float riseUnits    = 150.0f;
        static constexpr int   fleeWindowMs = 3000;
    };

    struct ExplosiveDanger
    {
        static constexpr float sightUnits = 700.0f;
        static constexpr float heatUnits  = 220.0f;
        static constexpr float heat       = 600.0f;
        static constexpr int   memoryMs   = 60000;
    };

    struct HazardScan
    {
        static constexpr float riseUnits     = 100.0f;
        static constexpr float sightRise     = 8.0f;
        static constexpr int   heatRebuildMs = 500;
        static constexpr int   sightCheckMs  = 250;
    };

    struct SmokeCloud
    {
        static constexpr int   lifeMs = 30000;
        static constexpr float radius = 250.0f;
    };

    struct ExplosiveTarget
    {
        static constexpr float shotMinUnits  = 320.0f;
        static constexpr float shotMaxUnits  = 1200.0f;
        static constexpr float teammateUnits = 250.0f;
        static constexpr float aimRise       = 4.0f;
    };

    enum HazardKind
    {
        HazardGrenade = 0,
        HazardExplosive,
    };

    struct Hazard
    {
        int entity;
        int kind;
        int team;
        int owner;
        float origin[3];
        int explodeTime;
    };

    struct Smoke
    {
        int entity;
        float origin[3];
        int startTime;
        int endTime;
    };

    static Hazard hazards[HazardLimits::hazards] = {};
    static int hazardCount = 0;
    static Smoke smokes[HazardLimits::smokes] = {};
    static int smokeCount = 0;
    static int knownUntil[BotLimits::teams][MAX_GENTITIES] = {};
    static int sightCheckTime[MAX_GENTITIES] = {};
    static float hazardHeat[BotLimits::teams][waypoints::nodeCap] = {};
    static bool hasHazardHeat[BotLimits::teams] = {};
    static int heatBuiltTime = 0;


    static bool HasPrefix(const char* name, const char* prefix)
    {
        return name && _strnicmp(name, prefix, std::strlen(prefix)) == 0;
    }


    static int OwnerOf(const gentity_t* entity)
    {
        const int owner = entity->r.ownerNum;
        if (owner == ENTITYNUM_NONE)
        {
            return -1;
        }
        return owner;
    }


    static void NoteSmoke(int entity, const float* origin, int explodeTime, int now)
    {
        for (int i = 0; i < smokeCount; ++i)
        {
            if (smokes[i].entity == entity && smokes[i].startTime + serverFrameMs * 2 >= now)
            {
                smokes[i].origin[0] = origin[0];
                smokes[i].origin[1] = origin[1];
                smokes[i].origin[2] = origin[2];
                smokes[i].startTime = explodeTime;
                smokes[i].endTime = explodeTime + SmokeCloud::lifeMs;
                return;
            }
        }
        if (smokeCount >= HazardLimits::smokes)
        {
            return;
        }
        Smoke& smoke = smokes[smokeCount];
        smoke.entity = entity;
        smoke.origin[0] = origin[0];
        smoke.origin[1] = origin[1];
        smoke.origin[2] = origin[2];
        smoke.startTime = explodeTime;
        smoke.endTime = explodeTime + SmokeCloud::lifeMs;
        ++smokeCount;
    }


    static void DropOldSmokes(int now)
    {
        int kept = 0;
        for (int i = 0; i < smokeCount; ++i)
        {
            if (smokes[i].endTime > now)
            {
                smokes[kept] = smokes[i];
                ++kept;
            }
        }
        smokeCount = kept;
    }


    static bool TeamSees(int team, const float* point, float rangeUnits)
    {
        const int numClients = BotMaxClients();
        for (int k = 0; k < numClients && k <= clientLimit; ++k)
        {
            const PlayerView viewer = ReadPlayerView(k);
            if (!viewer.isPlaying || (team != 0 && viewer.team != team))
            {
                continue;
            }
            if (DistanceSq2D(viewer.eye, point) > rangeUnits * rangeUnits)
            {
                continue;
            }
            if (SightLine(viewer.eye, point, k))
            {
                return true;
            }
        }
        return false;
    }


    static void UpdateKnowledge(int now)
    {
        for (int i = 0; i < hazardCount; ++i)
        {
            const Hazard& hazard = hazards[i];
            if (hazard.kind == HazardGrenade || now < sightCheckTime[hazard.entity])
            {
                continue;
            }
            sightCheckTime[hazard.entity] = now + HazardScan::sightCheckMs;
            const float point[3] = { hazard.origin[0], hazard.origin[1], hazard.origin[2] + HazardScan::sightRise };
            for (int team = 1; team < BotLimits::teams; ++team)
            {
                if (TeamSees(team, point, ExplosiveDanger::sightUnits))
                {
                    knownUntil[team][hazard.entity] = now + ExplosiveDanger::memoryMs;
                }
            }
            if (!IsTeamBased() && TeamSees(0, point, ExplosiveDanger::sightUnits))
            {
                knownUntil[0][hazard.entity] = now + ExplosiveDanger::memoryMs;
            }
        }
    }


    static bool IsHostileTo(const Hazard& hazard, int team, int clientNum)
    {
        if (team != 0 && hazard.team != 0)
        {
            return hazard.team != team;
        }
        return hazard.owner != clientNum;
    }


    static void AddHeatAround(int team, const float* origin, float radius, float amount)
    {
        const int count = waypoints::Count();
        const float radiusSq = radius * radius;
        for (int node = 0; node < count; ++node)
        {
            const float* nodeOrigin = waypoints::Origin(node);
            const float distanceSq = DistanceSq2D(nodeOrigin, origin);
            if (distanceSq > radiusSq || std::fabs(nodeOrigin[2] - origin[2]) > HazardScan::riseUnits)
            {
                continue;
            }
            hazardHeat[team][node] += amount * (1.0f - std::sqrt(distanceSq) / radius);
            hasHazardHeat[team] = true;
        }
    }


    static void RebuildHazardHeat(int now)
    {
        const int count = waypoints::Count();
        for (int team = 0; team < BotLimits::teams; ++team)
        {
            if (hasHazardHeat[team])
            {
                std::memset(hazardHeat[team], 0, sizeof(float) * count);
            }
            hasHazardHeat[team] = false;
        }
        if (!waypoints::IsLoaded())
        {
            return;
        }
        for (int team = 0; team < BotLimits::teams; ++team)
        {
            for (int i = 0; i < hazardCount; ++i)
            {
                const Hazard& hazard = hazards[i];
                if (hazard.kind == HazardGrenade || knownUntil[team][hazard.entity] < now)
                {
                    continue;
                }
                AddHeatAround(team, hazard.origin, ExplosiveDanger::heatUnits, ExplosiveDanger::heat);
            }
        }
    }


    void ScanHazards()
    {
        const int now = ServerTimeMs();
        hazardCount = 0;
        const gentity_t* entities = g_entities;
        for (int number = 0; number < MAX_GENTITIES; ++number)
        {
            const gentity_t* entity = &entities[number];
            if (entity->r.linked == 0 || entity->client != nullptr)
            {
                knownUntil[0][number] = 0;
                knownUntil[1][number] = 0;
                knownUntil[2][number] = 0;
                continue;
            }
            int kind = -1;
            int team = 0;
            int owner = -1;
            int explodeTime = 0;
            const int eType = entity->s.eType;
            if (eType == ET_MISSILE)
            {
                const char* name = WeaponNameOf(entity->s.weapon);
                explodeTime = entity->nextthink;
                team = entity->missile.team;
                owner = OwnerOf(entity);
                if (HasPrefix(name, "frag_grenade"))
                {
                    kind = HazardGrenade;
                }
                else if (HasPrefix(name, "proxmine"))
                {
                    kind = HazardExplosive;
                }
                else if (HasPrefix(name, "smoke_grenade"))
                {
                    NoteSmoke(number, entity->r.currentOrigin, explodeTime, now);
                }
            }
            if (kind < 0 || hazardCount >= HazardLimits::hazards)
            {
                continue;
            }
            Hazard& hazard = hazards[hazardCount];
            hazard.entity = number;
            hazard.kind = kind;
            hazard.team = 0;
            if (team > 0 && team < BotLimits::teams)
            {
                hazard.team = team;
            }
            hazard.owner = -1;
            if (owner >= 0 && owner <= clientLimit)
            {
                hazard.owner = owner;
            }
            const float* origin = entity->r.currentOrigin;
            hazard.origin[0] = origin[0];
            hazard.origin[1] = origin[1];
            hazard.origin[2] = origin[2];
            hazard.explodeTime = explodeTime;
            ++hazardCount;
        }
        DropOldSmokes(now);
        UpdateKnowledge(now);
        if (now - heatBuiltTime >= HazardScan::heatRebuildMs || now < heatBuiltTime)
        {
            heatBuiltTime = now;
            RebuildHazardHeat(now);
        }
    }


    void ForgetHazards()
    {
        hazardCount = 0;
        smokeCount = 0;
        std::memset(knownUntil, 0, sizeof(knownUntil));
        std::memset(sightCheckTime, 0, sizeof(sightCheckTime));
        for (int team = 0; team < BotLimits::teams; ++team)
        {
            hasHazardHeat[team] = false;
        }
        std::memset(hazardHeat, 0, sizeof(hazardHeat));
        heatBuiltTime = 0;
    }


    const float* HazardHeat(int team)
    {
        if (team < 0 || team >= BotLimits::teams || !hasHazardHeat[team])
        {
            return nullptr;
        }
        return hazardHeat[team];
    }


    bool TryGetGrenadeThreat(int clientNum, const PlayerView& self, float* outOrigin)
    {
        const int now = ServerTimeMs();
        float feet[3];
        FeetOf(self, feet);
        bool isFound = false;
        float bestSq = GrenadeDanger::noticeUnits * GrenadeDanger::noticeUnits;
        for (int i = 0; i < hazardCount; ++i)
        {
            const Hazard& hazard = hazards[i];
            if (hazard.kind != HazardGrenade || hazard.owner == clientNum || !IsHostileTo(hazard, self.team, clientNum))
            {
                continue;
            }
            const int fuseLeft = hazard.explodeTime - now;
            if (fuseLeft < 0 || fuseLeft > GrenadeDanger::fleeWindowMs || std::fabs(hazard.origin[2] - feet[2]) > GrenadeDanger::riseUnits)
            {
                continue;
            }
            const float distanceSq = DistanceSq2D(feet, hazard.origin);
            if (distanceSq < bestSq)
            {
                bestSq = distanceSq;
                outOrigin[0] = hazard.origin[0];
                outOrigin[1] = hazard.origin[1];
                outOrigin[2] = hazard.origin[2];
                isFound = true;
            }
        }
        return isFound;
    }


    bool IsSmokeBlocked(const float* from, const float* to)
    {
        if (smokeCount == 0)
        {
            return false;
        }
        const int now = ServerTimeMs();
        const float lineX = to[0] - from[0];
        const float lineY = to[1] - from[1];
        const float lineZ = to[2] - from[2];
        const float lengthSq = lineX * lineX + lineY * lineY + lineZ * lineZ;
        for (int i = 0; i < smokeCount; ++i)
        {
            const Smoke& smoke = smokes[i];
            if (now < smoke.startTime || now >= smoke.endTime)
            {
                continue;
            }
            const float centreX = smoke.origin[0] - from[0];
            const float centreY = smoke.origin[1] - from[1];
            const float centreZ = smoke.origin[2] + SmokeCloud::radius * 0.5f - from[2];
            float along = 0.0f;
            if (lengthSq > 0.0f)
            {
                along = (centreX * lineX + centreY * lineY + centreZ * lineZ) / lengthSq;
            }
            if (along < 0.0f)
            {
                along = 0.0f;
            }
            if (along > 1.0f)
            {
                along = 1.0f;
            }
            const float offsetX = centreX - lineX * along;
            const float offsetY = centreY - lineY * along;
            const float offsetZ = centreZ - lineZ * along;
            if (offsetX * offsetX + offsetY * offsetY + offsetZ * offsetZ < SmokeCloud::radius * SmokeCloud::radius)
            {
                return true;
            }
        }
        return false;
    }


    static bool IsTeammateNearPoint(int clientNum, int team, const float* point, float rangeUnits)
    {
        if (team == 0)
        {
            return false;
        }
        const int numClients = BotMaxClients();
        for (int k = 0; k < numClients && k <= clientLimit; ++k)
        {
            if (k == clientNum)
            {
                continue;
            }
            const PlayerView other = ReadPlayerView(k);
            if (!other.isPlaying || other.team != team)
            {
                continue;
            }
            float feet[3];
            FeetOf(other, feet);
            if (DistanceSq2D(feet, point) < rangeUnits * rangeUnits && std::fabs(feet[2] - point[2]) < HazardScan::riseUnits)
            {
                return true;
            }
        }
        return false;
    }


    bool TryGetHazardShot(int clientNum, const PlayerView& self, int skipEntity, HazardShot* out)
    {
        const int now = ServerTimeMs();
        int lane = 0;
        if (IsTeamBased() && self.team > 0 && self.team < BotLimits::teams)
        {
            lane = self.team;
        }
        bool isFound = false;
        float bestSq = 0.0f;
        for (int i = 0; i < hazardCount; ++i)
        {
            const Hazard& hazard = hazards[i];
            if (hazard.kind == HazardGrenade || hazard.entity == skipEntity || knownUntil[lane][hazard.entity] < now
                || !IsHostileTo(hazard, self.team, clientNum))
            {
                continue;
            }
            const float point[3] = { hazard.origin[0], hazard.origin[1], hazard.origin[2] + ExplosiveTarget::aimRise };
            const float dx = point[0] - self.eye[0];
            const float dy = point[1] - self.eye[1];
            const float dz = point[2] - self.eye[2];
            const float distanceSq = dx * dx + dy * dy + dz * dz;
            if (distanceSq > ExplosiveTarget::shotMaxUnits * ExplosiveTarget::shotMaxUnits || (isFound && distanceSq >= bestSq))
            {
                continue;
            }
            if (distanceSq < ExplosiveTarget::shotMinUnits * ExplosiveTarget::shotMinUnits
                || IsTeammateNearPoint(clientNum, self.team, hazard.origin, ExplosiveTarget::teammateUnits))
            {
                continue;
            }
            if (G_LocationalTracePassed(self.eye, point, hazard.entity, clientNum, MASK_BOT_SIGHT_GLASS, nullptr) == 0
                || navgen::IsRenderBlocked(self.eye, point))
            {
                continue;
            }
            isFound = true;
            bestSq = distanceSq;
            out->entity = hazard.entity;
            out->point[0] = point[0];
            out->point[1] = point[1];
            out->point[2] = point[2];
        }
        return isFound;
    }


    bool TryGetHazardPoint(int entity, float* out)
    {
        for (int i = 0; i < hazardCount; ++i)
        {
            const Hazard& hazard = hazards[i];
            if (hazard.entity == entity && hazard.kind != HazardGrenade)
            {
                out[0] = hazard.origin[0];
                out[1] = hazard.origin[1];
                out[2] = hazard.origin[2] + ExplosiveTarget::aimRise;
                return true;
            }
        }
        return false;
    }
}
