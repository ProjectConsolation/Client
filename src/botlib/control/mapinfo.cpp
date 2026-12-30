#include "botlib/control/ai.h"
#include "botlib/control/objectives.h"
#include "botlib/waypoints/waypoints.h"
#include <cmath>
#include <cstring>

namespace qos::bots
{
    struct MapSpawns
    {
        static constexpr int   cap          = 256;
        static constexpr float teamCapUnits = 2500.0f;
        static constexpr float jitterUnits  = 400.0f;
    };

    struct SpawnPoint
    {
        float origin[3];
        int team;
        bool isStart;
    };

    static SpawnPoint spawns[MapSpawns::cap] = {};
    static int spawnCount = 0;
    static bool hasScannedSpawns = false;
    static char spawnGametype[16] = "";


    static const char* SpawnPrefixFor(Gametype gametype)
    {
        switch (gametype)
        {
        case GametypeTdm:
        case GametypeKoth:
            return "mp_tdm_spawn";
        default:
            return nullptr;
        }
    }


    static void ScanSpawns()
    {
        spawnCount = 0;
        hasScannedSpawns = true;
        const char* prefix = SpawnPrefixFor(CurrentGametype());
        if (!prefix)
        {
            return;
        }
        const std::size_t prefixLength = std::strlen(prefix);
        const gentity_t* entities = g_entities;
        for (int number = 0; number < MAX_GENTITIES && spawnCount < MapSpawns::cap; ++number)
        {
            const gentity_t* entity = &entities[number];
            const unsigned short classId = entity->classname;
            if (!classId)
            {
                continue;
            }
            const char* classname = SL_ConvertToString(classId);
            if (!classname || std::strncmp(classname, prefix, prefixLength) != 0)
            {
                continue;
            }
            const char* rest = classname + prefixLength;
            SpawnPoint& spawn = spawns[spawnCount];
            spawn.team = 0;
            if (std::strstr(rest, "_axis"))
            {
                spawn.team = 1;
            }
            else if (std::strstr(rest, "_allies"))
            {
                spawn.team = 2;
            }
            spawn.isStart = std::strstr(rest, "_start") != nullptr;
            const float* origin = entity->r.currentOrigin;
            spawn.origin[0] = origin[0];
            spawn.origin[1] = origin[1];
            spawn.origin[2] = origin[2];
            ++spawnCount;
        }
        BotLog("mapinfo: %d spawn point(s) for %s", spawnCount, GametypeName());
    }


    void RefreshMapInfo()
    {
        if (std::strcmp(spawnGametype, GametypeName()) != 0)
        {
            std::strncpy(spawnGametype, GametypeName(), sizeof(spawnGametype) - 1);
            spawnGametype[sizeof(spawnGametype) - 1] = 0;
            hasScannedSpawns = false;
        }
        if (!hasScannedSpawns && CurrentGametype() != GametypeUnknown)
        {
            ScanSpawns();
        }
    }


    void ForgetMapInfo()
    {
        spawnCount = 0;
        hasScannedSpawns = false;
        spawnGametype[0] = 0;
    }


    bool TryGetEnemySpawnGoal(const PlayerView& self, float* out)
    {
        if (spawnCount == 0 || self.team == 0)
        {
            return false;
        }
        int enemyTeam = 1;
        if (self.team == 1)
        {
            enemyTeam = 2;
        }
        const bool isOpening = IsOpening(ServerTimeMs());
        const int numClients = BotMaxClients();
        bool hasStarts = false;
        for (int i = 0; i < spawnCount; ++i)
        {
            if (spawns[i].isStart && spawns[i].team == enemyTeam)
            {
                hasStarts = true;
            }
        }
        const bool wantsStart = isOpening && hasStarts;

        int best = -1;
        float bestScore = 0.0f;
        for (int i = 0; i < spawnCount; ++i)
        {
            const SpawnPoint& spawn = spawns[i];
            if ((spawn.team != 0 && spawn.team != enemyTeam) || spawn.isStart != wantsStart)
            {
                continue;
            }
            float nearestMate = MapSpawns::teamCapUnits;
            for (int k = 0; k < numClients && k <= clientLimit; ++k)
            {
                const PlayerView other = ReadPlayerView(k);
                if (!other.isPlaying || other.team != self.team)
                {
                    continue;
                }
                float otherFeet[3];
                FeetOf(other, otherFeet);
                const float distance = std::sqrt(DistanceSq2D(otherFeet, spawn.origin));
                if (distance < nearestMate)
                {
                    nearestMate = distance;
                }
            }
            const float score = nearestMate + Flrand(0.0f, MapSpawns::jitterUnits);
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
        out[0] = spawns[best].origin[0];
        out[1] = spawns[best].origin[1];
        out[2] = spawns[best].origin[2];
        return true;
    }
}
