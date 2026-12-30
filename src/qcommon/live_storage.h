#pragma once

// The player's stats (XP, money, challenges) and what the profile of XLive keeps: loadouts and bought items.
// com_storage.cpp and com_gamerprofile.cpp of the original.
// SUQOS: DEVIATION - both are files in the folder of the player's profile, mpdata and mpprofile. The first time they start
// as copies of what the Client mod's xlive.dll has in the game folder, which is only read.

#include <cstdint>

namespace qos
{

constexpr int32_t PLAYER_STAT_DATA_SIZE = 8192;
constexpr int32_t PLAYER_STAT_BYTE_COUNT = 2000; // stats 0 to 1999 are bytes, the others up to 3497 integers
constexpr int32_t PLAYER_STAT_COUNT = 3498;

void LiveStorage_Init(); // when the zone with mp/stats_init.cfg is loaded
int32_t LiveStorage_GetStat(int32_t index);
void LiveStorage_SetStat(int32_t index, int32_t value);
int32_t LiveStorage_FindStat(const char *name); // the index in mp/playerStatsTable.csv, -1 when there is none
int32_t LiveStorage_GetStatByName(const char *name);
// The mod keeps players who set their rank by a command off the leaderboards, until they reset their stats.
void LiveStorage_MarkRankSet();
bool LiveStorage_IsRankSet();
const uint8_t *LiveStorage_GetStatData();            // PLAYER_STAT_DATA_SIZE bytes, for the server

constexpr int32_t LOADOUT_SLOT_COUNT = 6;
constexpr int32_t LOADOUT_ITEM_COUNT = 7;

struct GamerLoadouts // 0x115FB438
{
    int32_t slots[LOADOUT_SLOT_COUNT][LOADOUT_ITEM_COUNT]; // the dvars cg_slot1PrimaryWeapon...
    uint32_t ownedItems[4];                                // a bit for each BuyableItem::unlockIndex
};
static_assert(sizeof(GamerLoadouts) == 184);

void GamerProfile_Init(); // after LiveStorage_Init and the dvars of the client game
uint32_t *GamerProfile_GetOwnedItems();
void GamerProfile_MarkChanged();
void LiveStorage_Frame();    // writes what has changed, now and then
void LiveStorage_Shutdown(); // writes the rest

} // namespace qos
