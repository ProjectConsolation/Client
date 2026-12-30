#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace qos
{

struct Material;

constexpr int32_t LEADERBOARD_COUNT = 5; // kills, wins, xp, accuracy, mp_stats
constexpr int32_t LEADERBOARD_COLUMN_COUNT = 9;

struct LeaderboardRow
{
    uint64_t player = 0;
    bool isOwn = false;
    uint32_t rank = 0; // 0: not on the board
    int64_t rating = 0;
    std::string name;
    int64_t columns[LEADERBOARD_COLUMN_COUNT]{}; // from 1
};

struct LeaderboardAnswer
{
    bool isOk = false;
    int32_t total = 0; // rows of the whole board
    std::vector<LeaderboardRow> rows;
};

enum class LeaderboardQuery
{
    AroundPlayer,
    ByRank,
    Friends,
};

struct LeaderboardColumn
{
    int64_t value;
    bool isWide; // an integer of 64 bits in the original
};

// Who keeps the boards. A read is answered with LB_ReadComplete.
struct LeaderboardService
{
    bool (*read)(int32_t type, LeaderboardQuery query, int32_t firstRank, int32_t count);
    // columns[0] is the rating
    bool (*write)(int32_t type, const std::vector<LeaderboardColumn> &columns);
};

void LB_Init(); // when the zone with mp/playerStatsTable.csv is loaded
void LB_SetService(const LeaderboardService &service);
void LB_ReadComplete(int32_t type, LeaderboardQuery query, const LeaderboardAnswer &answer);
bool LB_UploadPlayerStats(int32_t localClientNum);

int32_t LB_GetType();
int32_t LB_GetRowCount(int32_t localClientNum);
const char *LB_GetText(int32_t localClientNum, int32_t row, int32_t column, Material **handle); // null while the rows come
void LB_SelectRow(int32_t row);
void LB_Refresh();
void LB_ClampCursor(int32_t visibleRows, int32_t *cursor, int32_t *firstRow);

} // namespace qos
