#include "cl_leaderboards.h"

#include <cgame/cg_connect.h>
#include <database/zone/load_menu.h>
#include <database/zone/zone_registry.h>
#include <qcommon/com_base.h>
#include <qcommon/live_storage.h>
#include <universal/snap_float.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace qos
{

struct Leaderboard // 0x11610980, one for each type
{
    LeaderboardAnswer data;
    int32_t firstRow = 0;      // of data
    int32_t selectedRow = 0;
    int32_t fetchTime = 0;
    int32_t filter = 2;        // none that there is
    bool needsFetch = true;
    bool isFetching = false;
    bool isFilterNew = false;  // the list goes to the player's own row
};
static Leaderboard s_boards[LEADERBOARD_COUNT];
static LeaderboardService s_service;

enum LeaderboardFilter
{
    LB_FILTER_NONE,
    LB_FILTER_FRIENDS,
};

static const char *const s_typeNames[LEADERBOARD_COUNT] = { "kills", "wins", "xp", "accuracy", "mp_stats" }; // 0x10557498
static const char *const s_filterNames[] = { "none", "friends" };                                              // 0x1055748C
static constexpr int32_t s_xpColumns[LEADERBOARD_COUNT] = { 4, 4, 2, 3, 0 };                                    // 0x104B52D4
static constexpr int32_t s_prestigeColumns[LEADERBOARD_COUNT] = { 5, 5, 3, 4, 0 };                              // 0x104B57D4

void LB_SetService(const LeaderboardService &service)
{
    s_service = service;
}

int32_t LB_GetType()
{
    return std::clamp((int32_t)base::Dvar_Number("lb_type"), 0, LEADERBOARD_COUNT - 1);
}

static void SetGettingData(bool isGetting)
{
    base::Dvar_SetText("lb_isgettingdata", isGetting ? "1" : "0");
}

static int32_t GetMaxRows()
{
    return (int32_t)base::Dvar_Number("lb_maxrows");
}

// ---- reading ----

// jb_mp_s: 0x1023E5A0
static int32_t FindOwnRow(const Leaderboard &board)
{
    const auto &rows = board.data.rows;
    const auto own = std::find_if(rows.begin(), rows.end(), [](const LeaderboardRow &row) { return row.isOwn; });
    return own == rows.end() ? 0 : (int32_t)(own - rows.begin());
}

// jb_mp_s: 0x1023E5F0, 0x1023E3B0. Those without a rank go to the end and are cut off.
static void SortRows(Leaderboard *board)
{
    auto &rows = board->data.rows;
    std::stable_sort(rows.begin(), rows.end(), [](const LeaderboardRow &a, const LeaderboardRow &b) {
        return a.rank && (!b.rank || a.rank < b.rank);
    });
    rows.erase(std::find_if(rows.begin(), rows.end(), [](const LeaderboardRow &row) { return !row.rank; }), rows.end());
}

// jb_mp_s: 0x1023E510. The rows around this one are fetched when it is not among those that are here.
static bool MoveToRow(Leaderboard *board, int32_t row)
{
    if (board->filter != LB_FILTER_NONE)
    {
        board->firstRow = 0;
        return false;
    }
    const int32_t count = (int32_t)board->data.rows.size();
    if (!count || (row >= board->firstRow && row < board->firstRow + count))
        return false;
    board->firstRow = std::max(row - GetMaxRows() / 2 + 1, 0);
    return true;
}

static bool Fetch(int32_t type, LeaderboardQuery query, int32_t firstRank)
{
    return s_service.read && s_service.read(type, query, firstRank, GetMaxRows());
}

// jb_mp_s: 0x1023F110
static Leaderboard &UpdateBoard(int32_t type, int32_t row)
{
    Leaderboard &board = s_boards[type];
    if (board.isFetching)
        return board;
    const int32_t now = base::Milliseconds(), minRefresh = (int32_t)base::Dvar_Number("lb_minrefresh");
    const int32_t filter = (int32_t)base::Dvar_Number("lb_filter");
    const bool isFilterNew = board.filter != filter;
    const bool isOld = minRefresh && now - board.fetchTime >= 1000 * minRefresh;
    const bool hasMoved = !isFilterNew && MoveToRow(&board, row);
    if (!board.needsFetch && !isFilterNew && !hasMoved && !isOld)
        return board;
    board.filter = filter;
    if (filter == LB_FILTER_FRIENDS)
        board.isFetching = Fetch(type, LeaderboardQuery::Friends, 1);
    else if (isFilterNew)
        board.isFetching = Fetch(type, LeaderboardQuery::AroundPlayer, 1);
    else
        board.isFetching = Fetch(type, LeaderboardQuery::ByRank, board.firstRow + 1);
    if (board.isFetching)
    {
        board.fetchTime = now;
        board.isFilterNew = isFilterNew;
    }
    SetGettingData(board.isFetching);
    return board;
}

// jb_mp_s: 0x1023FC30, 0x1023FDD0
void LB_ReadComplete(int32_t type, LeaderboardQuery query, const LeaderboardAnswer &answer)
{
    Leaderboard &board = s_boards[type];
    board.isFetching = false;
    board.needsFetch = false;
    SetGettingData(false);
    if (!answer.isOk)
        return base::PrintError(22, "Reading of leaderboard %s failed\n", s_typeNames[type]);
    board.data = answer;
    if (board.filter == LB_FILTER_FRIENDS)
    {
        SortRows(&board);
        if (board.isFilterNew)
            board.selectedRow = FindOwnRow(board);
        return;
    }
    if (!board.isFilterNew)
        return;
    if (!board.data.rows.empty())
    {
        board.firstRow = (int32_t)board.data.rows[0].rank - 1;
        board.selectedRow = board.firstRow + FindOwnRow(board);
        return;
    }
    if (query == LeaderboardQuery::AroundPlayer)
    {
        base::Print(22, "Player not globally ranked, fetching from the top\n");
        board.isFetching = Fetch(type, LeaderboardQuery::ByRank, 1);
    }
    board.selectedRow = 0;
    board.firstRow = 0;
}

// ---- what the menu shows ----

// jb_mp_s: 0x1023F400
int32_t LB_GetRowCount(int32_t)
{
    const int32_t type = LB_GetType();
    const Leaderboard &board = UpdateBoard(type, s_boards[type].firstRow);
    if (board.isFetching || !board.data.isOk)
        return 0;
    return board.filter == LB_FILTER_FRIENDS ? (int32_t)board.data.rows.size() : board.data.total;
}

static const StringTable *FindRankTable()
{
    return (const StringTable *)DB_FindXAssetHeader(ASSET_TYPE_STRINGTABLE, "mp/rankTable.csv", false);
}

static const char *RankCell(const StringTable *table, int32_t row, int32_t column)
{
    if (row < 0 || row >= table->rowCount || column >= table->columnCount)
        return "";
    const char *const text = table->values[row * table->columnCount + column];
    return text ? text : "";
}

// jb_mp_s: 0x102FAE70
static int32_t GetRankForXp(int32_t xp)
{
    const StringTable *const table = FindRankTable();
    if (!table)
        return 0;
    int32_t low = 0, high = table->rowCount - 1, row = high / 2;
    while (high > low)
    {
        if (xp < atoi(RankCell(table, row, 2)))
            high = row - 1;
        else if (xp >= atoi(RankCell(table, row, 7)))
            low = row + 1;
        else
            break;
        row = low + (high - low) / 2;
    }
    return atoi(RankCell(table, row, 0));
}

// jb_mp_s: 0x102FB040
static const char *GetRankName(int32_t rank)
{
    const StringTable *const table = FindRankTable();
    const std::string number = std::to_string(rank);
    for (int32_t row = 0; table && row < table->rowCount; ++row)
        if (number == RankCell(table, row, 0))
            return RankCell(table, row, 14);
    return "";
}

static std::string Format(const char *format, auto... values)
{
    char text[32];
    snprintf(text, sizeof(text), format, values...);
    return text;
}

// The columns 4 to 7 of a list: its own values. jb_mp_s: 0x1023E8F0, 0x1023E830, 0x1023E6C0, 0x1023E640
static std::string FormatValue(int32_t type, const LeaderboardRow &row, int32_t column)
{
    const auto number = [&](int32_t index) { return Format("%i", (int32_t)row.columns[index]); };
    switch (type)
    {
    case 0: // kills, deaths, their ratio, streak
    case 1: // wins, losses, their ratio, streak
        if (column == 4)
            return Format("%i", (int32_t)row.rating);
        if (column == 6)
            return Format("%.2f", (double)((float)(int32_t)row.columns[2] / 1000.0f));
        if (column == 5 || column == 7)
            return number(column == 5 ? 1 : 3);
        break;
    case 2: // score, time
        if (column == 4)
            return Format("%i", (int32_t)row.rating);
        if (column == 5)
        {
            const int32_t minutes = SnapFloatToInt((float)(int32_t)row.columns[1] / 60.0f);
            if (minutes >= 1440)
                return Format("%id %02ih %02im", minutes / 1440, minutes % 1440 / 60, minutes % 60);
            return minutes < 60 ? Format("%02im", minutes) : Format("%02ih %02im", minutes / 60, minutes % 60);
        }
        break;
    case 3: // accuracy, hits, misses
        if (column == 4)
            return Format("%.2f%%", (double)row.rating * 0.009999999776482582);
        if (column == 5 || column == 6)
            return number(column == 5 ? 1 : 2);
        break;
    default:
        return ""; // SUQOS: DEVIATION - the DLL has no function for mp_stats and jumps to nowhere. No menu chooses it.
    }
    return "No Data";
}

// jb_mp_s: 0x1023F290
const char *LB_GetText(int32_t, int32_t row, int32_t column, Material **handle)
{
    static std::string text; // 0x11634DE8
    const int32_t type = LB_GetType();
    const Leaderboard &board = UpdateBoard(type, row);
    if (board.isFetching)
        return nullptr;
    // SUQOS: DEVIATION - the DLL reads on behind the rows when the board has changed in between.
    if (row < board.firstRow || row - board.firstRow >= (int32_t)board.data.rows.size())
        return "";
    const LeaderboardRow &entry = board.data.rows[(size_t)(row - board.firstRow)];
    switch (column)
    {
    case 0:
        text = Format("%i", (int32_t)entry.rank);
        break;
    case 1:
        if (handle)
            *handle = CL_GetRankIcon(GetRankForXp((int32_t)entry.columns[s_xpColumns[type]]), (int32_t)entry.columns[s_prestigeColumns[type]]);
        return "";
    case 2:
        text = GetRankName(GetRankForXp((int32_t)entry.columns[s_xpColumns[type]]));
        break;
    case 3:
        return entry.name.c_str();
    default:
        text = FormatValue(type, entry, column);
        break;
    }
    return text.c_str();
}

// jb_mp_s: 0x1023E390
void LB_SelectRow(int32_t row)
{
    s_boards[LB_GetType()].selectedRow = row;
}

// jb_mp_s: 0x1023E370
void LB_Refresh()
{
    s_boards[LB_GetType()].needsFetch = true;
}

// jb_mp_s: 0x1023E4A0
void LB_ClampCursor(int32_t visibleRows, int32_t *cursor, int32_t *firstRow)
{
    Leaderboard &board = s_boards[LB_GetType()];
    if (board.isFetching)
        return;
    const int32_t selected = board.selectedRow;
    *cursor = selected;
    if (board.isFilterNew)
    {
        *firstRow = std::max(selected - visibleRows / 2 + 1, 0);
        board.isFilterNew = false;
    }
    else if (*firstRow > selected)
    {
        *firstRow = selected;
    }
    else if (*firstRow <= selected - visibleRows)
    {
        *firstRow = selected - visibleRows + 1;
    }
}

// ---- writing ----

struct LeaderboardStat
{
    const char *name; // in mp/playerStatsTable.csv
    int32_t type;
    int32_t column; // 0: the rating
    bool isWide;
};

// jb_mp_s: 0x1023F4B0, 0x10554AB0. The columns as the reads ask for them, which is not their order in the DLL's writes.
static constexpr LeaderboardStat s_stats[] = {
    { "KILLS", 0, 0, true }, { "DEATHS", 0, 1, false }, { "KILL_STREAK", 0, 3, false }, { "KDRATIO", 0, 2, false },
    { "RANKXP", 0, 4, true }, { "PLEVEL", 0, 5, false },
    { "WINS", 1, 0, true }, { "LOSSES", 1, 1, false }, { "WIN_STREAK", 1, 3, false }, { "WLRATIO", 1, 2, false },
    { "RANKXP", 1, 4, true }, { "PLEVEL", 1, 5, false },
    { "SCORE", 2, 0, true }, { "TIME_PLAYED_TOTAL", 2, 1, false }, { "RANKXP", 2, 2, true }, { "PLEVEL", 2, 3, false },
    { "HITS", 3, 1, false }, { "MISSES", 3, 2, false }, { "ACCURACY", 3, 0, true }, { "RANKXP", 3, 3, true },
    { "PLEVEL", 3, 4, false },
    { "MONEY", 4, 0, true }, { "BOND_KILLS", 4, 1, false }, { "GAMES_PLAYED", 4, 2, false }, { "KOTH_GAMES_WON", 4, 3, false },
    { "GOLDEN_GUN_KILLS", 4, 4, false }, { "QUICK_KILLS", 4, 5, false }, { "BLIND_FIRE_KILLS", 4, 6, false },
    { "COVER_KILLS", 4, 7, false },
};
static_assert(std::size(s_stats) == 29);

// jb_mp_s: 0x1023ED40
bool LB_UploadPlayerStats(int32_t)
{
    if (!s_service.write)
    {
        base::Print(22, "Not in XBL game, not uploading any stats\n");
        return true;
    }
    if (LiveStorage_IsRankSet())
    {
        base::Print(22, "Upload blocked: rank was set by a console command\n");
        return true;
    }
    std::vector<LeaderboardColumn> boards[LEADERBOARD_COUNT];
    for (const LeaderboardStat &stat : s_stats)
    {
        auto &columns = boards[stat.type];
        if (columns.size() <= (size_t)stat.column)
            columns.resize((size_t)stat.column + 1);
        columns[(size_t)stat.column] = { LiveStorage_GetStatByName(stat.name), stat.isWide };
    }
    bool isOk = true;
    for (int32_t type = 0; type < LEADERBOARD_COUNT; ++type)
        isOk &= s_service.write(type, boards[type]);
    return isOk;
}

void LB_Init()
{
    base::Command_Add("lb_advancetype", [] { // jb_mp_s: 0x1023F480. Not to mp_stats
        base::Dvar_SetText("lb_type", s_typeNames[(LB_GetType() + 1) % 4]);
    });
    base::Command_Add("lb_advancefilter", [] { // jb_mp_s: 0x1023F450
        base::Dvar_SetText("lb_filter", s_filterNames[((int32_t)base::Dvar_Number("lb_filter") + 1) % 2]);
    });
}

} // namespace qos
