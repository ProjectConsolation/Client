// After steam_leaderboards.cpp of the Client mod, with the same boards and the same form of the values in them.

#include "steam_leaderboards.h"

#include "steam_connect.h"

#include <client/cl_leaderboards.h>
#include <qcommon/com_base.h>

#include <algorithm>
#include <deque>

namespace qos
{

using namespace steam;

constexpr int32_t DETAIL_MAGIC = 0x43534C31; // "1LSC"
constexpr int32_t DETAIL_VERSION = 3;
constexpr int32_t DETAIL_HEADER = 4; // magic, version, count, a bit for each wide value
constexpr int32_t FIRST_VIEW = 10;   // the numbers of the lists on Xbox LIVE
constexpr int32_t REQUEST_TIMEOUT = 60000;
constexpr size_t MAX_BOARD_REQUESTS = 32;
constexpr int32_t UPLOAD_PERIOD = 600000; // Steam takes ten uploads in ten minutes
constexpr size_t UPLOADS_PER_PERIOD = 10;

enum class BoardStep
{
    Waiting,
    Finding,
    Moving, // the rows or the score
};

struct BoardRequest
{
    int32_t type;
    bool isUpload;
    LeaderboardQuery query;
    int32_t firstRank;
    int32_t count;
    int32_t score;
    std::vector<int32_t> details;

    BoardStep step = BoardStep::Waiting;
    ApiCall call = 0;
    uint64_t board = 0;
    int32_t startTime = 0;
};
static std::deque<BoardRequest> s_requests;
static std::deque<int32_t> s_uploadTimes;
static std::string s_status = "Idle";

static bool Enqueue(BoardRequest request)
{
    if (s_requests.size() >= MAX_BOARD_REQUESTS)
        return false;
    request.startTime = base::Milliseconds();
    s_requests.push_back(std::move(request));
    return true;
}

static bool ReadBoard(int32_t type, LeaderboardQuery query, int32_t firstRank, int32_t count)
{
    return IsLoggedOn() && Enqueue({ .type = type, .query = query, .firstRank = std::clamp(firstRank, 1, 1000000), .count = std::clamp(count, 1, 100) });
}

static bool WriteBoard(int32_t type, const std::vector<LeaderboardColumn> &columns)
{
    BoardRequest request{ .type = type, .isUpload = true };
    request.score = (int32_t)std::clamp<int64_t>(columns[0].value, 0, INT32_MAX);
    int32_t wideMask = 0;
    for (size_t i = 1; i < columns.size(); ++i)
        wideMask |= columns[i].isWide ? 1 << (i - 1) : 0;
    request.details = { DETAIL_MAGIC, DETAIL_VERSION, (int32_t)columns.size() - 1, wideMask };
    for (size_t i = 1; i < columns.size(); ++i)
    {
        request.details.push_back((int32_t)columns[i].value);
        request.details.push_back((int32_t)(columns[i].value >> 32));
    }
    // The values are totals, so a newer upload replaces one that has not begun.
    for (BoardRequest &waiting : s_requests)
    {
        if (waiting.isUpload && waiting.type == type && waiting.step == BoardStep::Waiting)
        {
            waiting.score = request.score;
            waiting.details = std::move(request.details);
            return true;
        }
    }
    return Enqueue(std::move(request));
}

// Older versions of the mod wrote the values in another order.
static bool ParseEntry(const BoardEntry &entry, int32_t type, LeaderboardRow *row)
{
    const std::vector<int32_t> &details = entry.details;
    if ((int32_t)details.size() < DETAIL_HEADER || details[0] != DETAIL_MAGIC || (details[1] != 2 && details[1] != 3) || details[2] < 0
        || details[2] >= LEADERBOARD_COLUMN_COUNT || (int32_t)details.size() != DETAIL_HEADER + 2 * details[2])
        return false;
    row->player = entry.player;
    row->isOwn = entry.player == GetOwnId();
    row->rank = (uint32_t)entry.rank;
    row->rating = entry.score;
    row->name = Steam_ToSafeLabel(GetName(entry.player), 15);
    const auto value = [&](int32_t index) {
        const size_t at = (size_t)(DETAIL_HEADER + 2 * (index - 1));
        return (int64_t)((uint64_t)(uint32_t)details[at] | (uint64_t)(uint32_t)details[at + 1] << 32);
    };
    for (int32_t i = 1; i <= details[2]; ++i)
        row->columns[i] = value(i);
    if (details[1] == 2 && type <= 1)
        std::swap(row->columns[2], row->columns[3]);
    if (details[1] == 2 && type == 3)
    {
        if (details[2] < 2)
            return false;
        row->columns[1] = entry.score;
        row->columns[2] = value(1);
        row->rating = details[6];
    }
    return true;
}

static void FinishRequest(const LeaderboardAnswer &answer)
{
    const BoardRequest request = std::move(s_requests.front());
    s_requests.pop_front();
    s_status = answer.isOk ? "Steam leaderboard operation completed" : "Steam leaderboard operation failed";
    base::Print(22, "[leaderboards] view=%i %s\n", request.type + FIRST_VIEW, s_status.c_str());
    if (!request.isUpload)
        LB_ReadComplete(request.type, request.query, answer);
}

static void OnBoardFound(BoardRequest *request, uint64_t board)
{
    request->board = board;
    request->step = BoardStep::Moving;
    if (request->isUpload)
    {
        request->call = UploadBoardScore(board, request->score, request->details);
        s_uploadTimes.push_back(base::Milliseconds());
    }
    else if (request->query == LeaderboardQuery::AroundPlayer)
    {
        request->call = DownloadBoard(board, BoardRange::AroundPlayer, -(request->count / 2), (request->count - 1) / 2);
    }
    else
    {
        request->call = DownloadBoard(board, request->query == LeaderboardQuery::Friends ? BoardRange::Friends : BoardRange::Global,
            request->firstRank, request->firstRank + request->count - 1);
    }
    if (!request->call)
        FinishRequest({});
}

static LeaderboardAnswer ReadAnswer(const BoardRequest &request, const BoardDownloaded &downloaded)
{
    LeaderboardAnswer answer;
    answer.total = std::max(GetBoardSize(request.board), 0);
    const int32_t limit = request.query == LeaderboardQuery::Friends ? 50 : request.count;
    for (int32_t i = 0; i < std::min(downloaded.count, limit); ++i)
    {
        BoardEntry entry;
        LeaderboardRow row;
        if (!GetBoardEntry(downloaded.entries, i, &entry) || !ParseEntry(entry, request.type, &row))
            return {};
        answer.rows.push_back(std::move(row));
    }
    answer.isOk = true;
    return answer;
}

void SteamBoards_OnCallback(int32_t callback, const void *data, ApiCall call, bool hasFailed)
{
    if (!call || s_requests.empty() || s_requests.front().call != call)
        return;
    BoardRequest &request = s_requests.front();
    if (hasFailed)
        return FinishRequest({});
    if (callback == CALLBACK_BOARD_FOUND)
    {
        const auto &found = *(const BoardFound *)data;
        if (found.isFound)
            OnBoardFound(&request, found.board);
        else
            FinishRequest({});
    }
    else if (callback == CALLBACK_BOARD_DOWNLOADED)
    {
        FinishRequest(ReadAnswer(request, *(const BoardDownloaded *)data));
    }
    else if (callback == CALLBACK_BOARD_UPLOADED)
    {
        LeaderboardAnswer answer;
        answer.isOk = ((const BoardUploaded *)data)->isOk;
        FinishRequest(answer);
    }
}

void SteamBoards_Frame()
{
    if (s_requests.empty())
        return;
    const int32_t now = base::Milliseconds();
    if (s_requests.front().step == BoardStep::Waiting)
    {
        if (!IsLoggedOn())
            return;
        while (!s_uploadTimes.empty() && now - s_uploadTimes.front() >= UPLOAD_PERIOD)
            s_uploadTimes.pop_front();
        if (s_requests.front().isUpload && s_uploadTimes.size() >= UPLOADS_PER_PERIOD)
        {
            const auto read = std::find_if(s_requests.begin(), s_requests.end(), [](const BoardRequest &request) { return !request.isUpload; });
            if (read == s_requests.end())
            {
                s_status = "Waiting for Steam upload rate limit";
                return;
            }
            BoardRequest next = std::move(*read);
            s_requests.erase(read);
            s_requests.push_front(std::move(next));
        }
        BoardRequest &request = s_requests.front();
        request.step = BoardStep::Finding;
        request.startTime = now;
        request.call = FindBoard(("consolation_qos_v1_view_" + std::to_string(request.type + FIRST_VIEW)).c_str());
        if (!request.call)
            FinishRequest({});
    }
    else if (now - s_requests.front().startTime > REQUEST_TIMEOUT)
    {
        FinishRequest({});
        s_status = "Steam leaderboard request timed out";
    }
}

void SteamBoards_PrintStatus()
{
    base::Print(0, "[leaderboards] %s; queued=%i; app=%u; %s\n", s_status.c_str(), (int32_t)s_requests.size(), GetAppId(),
        IsLoggedOn() ? "Steam ready" : "Steam unavailable");
}

void SteamBoards_Start()
{
    LB_SetService({ ReadBoard, WriteBoard });
}

} // namespace qos
