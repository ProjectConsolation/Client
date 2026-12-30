#pragma once

#include <cstddef>

#include "botlib/bot_game.h"

namespace qos::bots
{
    // For the game and the server
    void Install(int maxPlayers);
    int DesiredBotCount();
    void SetDesiredBotCount(int count);
    void RunFrame();
    bool Think(client_t* client);
    void OnPlayerDie(const gentity_t* self, const gentity_t* attacker, int weapon);

    int DesiredFillCount();

    int ReadDvar(const BotDvar* dvar);
    unsigned int NextRand();
    void BotLog(const char* format, ...);
    const char* TuningHelp(const char* name);

    struct TuningInfo
    {
        const char* name;
        int minValue;
        int maxValue;
        const char* help;
        BotDvar* dvar;
    };

    int TuningCount();
    TuningInfo TuningAt(int index);

    bool BotsPath(const char* file, char* out, std::size_t outSize);
    bool TryGetWaypointsPath(const char* mapName, const char* file, char* out, std::size_t outSize);

    int NearestBotPath(const float* origin, const short** outPath, int* outLength, int* outIndex);
}
