#pragma once

#include "steam_api.h"

namespace qos
{

// The boards of the Client mod: one Steam leaderboard for each list of the game.
void SteamBoards_Start();
void SteamBoards_Frame();
void SteamBoards_OnCallback(int32_t callback, const void *data, steam::ApiCall call, bool hasFailed);
void SteamBoards_PrintStatus();

} // namespace qos
