#pragma once

// The functions of steam_api64.dll that SUQOS uses. The file is not part of SUQOS: when it lies beside the exe it is loaded, else
// everything works without Steam. Declared here from the public interface; no SDK is needed to build.

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace qos::steam
{

using SteamId = uint64_t; // of a player or a lobby, 0 for none
using ApiCall = uint64_t; // a request whose answer comes later

enum class LobbyType : int32_t
{
    FriendsOnly = 1,
    Public = 2,
};

enum class PersonaState : int32_t
{
    Offline = 0,
    Online = 1,
    Busy = 2,
    Away = 3,
    Snooze = 4,
};

enum CallbackId : int32_t
{
    CALLBACK_LOBBY_INVITE_ACCEPTED = 333, // GameLobbyJoinRequested_t
    CALLBACK_LOBBY_ENTER = 504,
    CALLBACK_LOBBY_LIST = 510,
    CALLBACK_LOBBY_KICKED = 512,
    CALLBACK_LOBBY_CREATED = 513,
    CALLBACK_API_CALL_COMPLETED = 703,
    CALLBACK_BOARD_FOUND = 1104,      // LeaderboardFindResult_t
    CALLBACK_BOARD_DOWNLOADED = 1105, // LeaderboardScoresDownloaded_t
    CALLBACK_BOARD_UPLOADED = 1106,   // LeaderboardScoreUploaded_t
    CALLBACK_SESSION_REQUEST = 1251, // SteamNetworkingMessagesSessionRequest_t
};

#pragma pack(push, 8)
struct LobbyInviteAccepted
{
    SteamId lobby;
    SteamId by;
};
struct LobbyEnter
{
    SteamId lobby;
    uint32_t permissions;
    bool isLocked;
    uint32_t response; // 1 is success
};
struct LobbyList
{
    uint32_t count;
};
struct LobbyKicked
{
    SteamId lobby;
    SteamId admin;
    uint8_t byDisconnect;
};
struct LobbyCreated
{
    int32_t result; // 1 is success
    SteamId lobby;
};
struct BoardFound
{
    uint64_t board;
    bool isFound;
};
struct BoardDownloaded
{
    uint64_t board;
    uint64_t entries;
    int32_t count;
};
struct BoardUploaded
{
    bool isOk;
    uint64_t board;
    int32_t score;
    bool hasChanged;
    int32_t newRank;
    int32_t oldRank;
};
#pragma pack(pop)
static_assert(sizeof(BoardDownloaded) == 24 && sizeof(BoardUploaded) == 32);
static_assert(sizeof(LobbyEnter) == 24 && sizeof(LobbyCreated) == 16);

// Loads the library and signs in. error is why it did not work.
bool Start(std::string *error);
void Stop();
bool IsActive();
bool IsLoggedOn();
// Runs handler for all that has happened. An answer to a request has its number; data is one of the structs above.
void RunCallbacks(void (*handler)(int32_t callback, const void *data, ApiCall call, bool hasFailed));

uint32_t GetAppId();
SteamId GetOwnId();
std::string GetOwnName();
std::string GetName(SteamId player);
std::vector<SteamId> GetFriends();
bool IsFriend(SteamId player);
PersonaState GetFriendState(SteamId player);
// What he plays: the number of the program, 0 for none, and his lobby.
uint32_t GetFriendGame(SteamId player, SteamId *lobby);
std::string GetFriendPresence(SteamId player, const char *key);
void RequestFriendPresence(SteamId player);
void SetPresence(const char *key, const char *value); // null removes it
void ShowInviteDialog(SteamId lobby);

ApiCall RequestLobbyList(std::span<const std::pair<const char *, const char *>> filters, bool withPlace);
SteamId GetListedLobby(int32_t index);
ApiCall CreateLobby(LobbyType type, int32_t maxMembers);
ApiCall JoinLobby(SteamId lobby);
void LeaveLobby(SteamId lobby);
bool InviteToLobby(SteamId lobby, SteamId player);
std::vector<SteamId> GetLobbyMembers(SteamId lobby);
int32_t GetLobbyMemberCount(SteamId lobby); // of a listed lobby, too
int32_t GetLobbyMemberLimit(SteamId lobby);
void SetLobbyMemberLimit(SteamId lobby, int32_t limit);
SteamId GetLobbyOwner(SteamId lobby);
std::string GetLobbyData(SteamId lobby, const std::string &key);
bool SetLobbyData(SteamId lobby, const std::string &key, const std::string &value);
std::string GetLobbyMemberData(SteamId lobby, SteamId member, const char *key);
void SetLobbyMemberData(SteamId lobby, const char *key, const std::string &value);

// The leaderboards
enum class BoardRange : int32_t
{
    Global = 0,
    AroundPlayer = 1,
    Friends = 2,
};
struct BoardEntry
{
    SteamId player;
    int32_t rank;
    int32_t score;
    std::vector<int32_t> details;
};
ApiCall FindBoard(const char *name); // made when there is none; the highest score is first
ApiCall UploadBoardScore(uint64_t board, int32_t score, std::span<const int32_t> details);
ApiCall DownloadBoard(uint64_t board, BoardRange range, int32_t first, int32_t last);
bool GetBoardEntry(uint64_t entries, int32_t index, BoardEntry *entry);
int32_t GetBoardSize(uint64_t board);

// Datagrams between players through Steam's own servers. No player gets the address of another.
bool StartRelay();
bool IsRelayConnected(SteamId player);
void ConnectRelay(SteamId player);
void AcceptRelay(SteamId player, bool accept);
bool SendRelay(SteamId player, std::span<const uint8_t> data);
struct RelayMessage
{
    SteamId from;
    std::vector<uint8_t> data;
};
std::vector<RelayMessage> ReceiveRelay();
SteamId GetSessionRequester(const void *data); // of CALLBACK_SESSION_REQUEST

} // namespace qos::steam
