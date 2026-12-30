#include "steam_api.h"

#include <win32/win_library.h>

#include <algorithm>
#include <cstring>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace qos::steam
{

using SteamInterface = void;

#pragma pack(push, 1)
struct RelayIdentity // SteamNetworkingIdentity
{
    int32_t type;
    int32_t size;
    SteamId id;
    uint8_t reserved[120];
};
#pragma pack(pop)
static_assert(sizeof(RelayIdentity) == 136);
constexpr int32_t RELAY_IDENTITY_STEAM_ID = 16;

struct RelayMessageData // SteamNetworkingMessage_t, as far as it is used
{
    const uint8_t *data;
    int32_t size;
    uint32_t connection;
    RelayIdentity from;
};

#pragma pack(push, 8)
struct CallbackMessage
{
    int32_t user;
    int32_t callback;
    const uint8_t *data;
    int32_t size;
};
struct ApiCallCompleted
{
    ApiCall call;
    int32_t callback;
    uint32_t size;
};
struct FriendGame // FriendGameInfo_t
{
    uint64_t game; // the number of the program is in the lowest 24 bits
    uint32_t ip;
    uint16_t port;
    uint16_t queryPort;
    SteamId lobby;
};
struct BoardEntryData // LeaderboardEntry_t
{
    SteamId player;
    int32_t rank;
    int32_t score;
    int32_t detailCount;
    uint64_t file;
};
#pragma pack(pop)
static_assert(sizeof(BoardEntryData) == 32);

constexpr int32_t BOARD_SORT_DESCENDING = 2;
constexpr int32_t BOARD_SHOW_NUMERIC = 1;
constexpr int32_t BOARD_FORCE_UPDATE = 2;
constexpr int32_t MAX_BOARD_DETAILS = 32;
constexpr int32_t RESULT_OK = 1;
constexpr int32_t FRIENDS_IMMEDIATE = 4;
constexpr int32_t RELATIONSHIP_FRIEND = 3;
constexpr int32_t RELAY_CHANNEL = 17;
constexpr int32_t SEND_UNRELIABLE_NO_NAGLE = 1;
constexpr int32_t SEND_RELIABLE = 8;
constexpr int32_t SEND_RESTART_BROKEN = 32;
constexpr int32_t RELAY_CONNECTED = 3;
constexpr int32_t CONFIG_ICE_ENABLE = 104;
constexpr int32_t DISTANCE_WORLDWIDE = 3;

// Every function: how it is called here, its name in the library, what it gives, what it takes.
#define STEAM_FUNCTIONS(X) \
    X(getPipe, "SteamAPI_GetHSteamPipe", int32_t, ()) \
    X(shutdown, "SteamAPI_Shutdown", void, ()) \
    X(dispatchInit, "SteamAPI_ManualDispatch_Init", void, ()) \
    X(dispatchFrame, "SteamAPI_ManualDispatch_RunFrame", void, (int32_t)) \
    X(nextCallback, "SteamAPI_ManualDispatch_GetNextCallback", bool, (int32_t, CallbackMessage *)) \
    X(freeCallback, "SteamAPI_ManualDispatch_FreeLastCallback", void, (int32_t)) \
    X(callResult, "SteamAPI_ManualDispatch_GetAPICallResult", bool, (int32_t, ApiCall, void *, int32_t, int32_t, bool *)) \
    X(isLoggedOn, "SteamAPI_ISteamUser_BLoggedOn", bool, (SteamInterface *)) \
    X(getSteamId, "SteamAPI_ISteamUser_GetSteamID", SteamId, (SteamInterface *)) \
    X(getAppId, "SteamAPI_ISteamUtils_GetAppID", uint32_t, (SteamInterface *)) \
    X(getPersonaName, "SteamAPI_ISteamFriends_GetPersonaName", const char *, (SteamInterface *)) \
    X(getFriendName, "SteamAPI_ISteamFriends_GetFriendPersonaName", const char *, (SteamInterface *, SteamId)) \
    X(getFriendCount, "SteamAPI_ISteamFriends_GetFriendCount", int32_t, (SteamInterface *, int32_t)) \
    X(getFriend, "SteamAPI_ISteamFriends_GetFriendByIndex", SteamId, (SteamInterface *, int32_t, int32_t)) \
    X(getRelationship, "SteamAPI_ISteamFriends_GetFriendRelationship", int32_t, (SteamInterface *, SteamId)) \
    X(getFriendState, "SteamAPI_ISteamFriends_GetFriendPersonaState", int32_t, (SteamInterface *, SteamId)) \
    X(getFriendGame, "SteamAPI_ISteamFriends_GetFriendGamePlayed", bool, (SteamInterface *, SteamId, FriendGame *)) \
    X(setPresence, "SteamAPI_ISteamFriends_SetRichPresence", bool, (SteamInterface *, const char *, const char *)) \
    X(getPresence, "SteamAPI_ISteamFriends_GetFriendRichPresence", const char *, (SteamInterface *, SteamId, const char *)) \
    X(requestPresence, "SteamAPI_ISteamFriends_RequestFriendRichPresence", void, (SteamInterface *, SteamId)) \
    X(showInvites, "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog", void, (SteamInterface *, SteamId)) \
    X(requestLobbies, "SteamAPI_ISteamMatchmaking_RequestLobbyList", ApiCall, (SteamInterface *)) \
    X(addTextFilter, "SteamAPI_ISteamMatchmaking_AddRequestLobbyListStringFilter", void, (SteamInterface *, const char *, const char *, int32_t)) \
    X(addPlaceFilter, "SteamAPI_ISteamMatchmaking_AddRequestLobbyListFilterSlotsAvailable", void, (SteamInterface *, int32_t)) \
    X(addDistanceFilter, "SteamAPI_ISteamMatchmaking_AddRequestLobbyListDistanceFilter", void, (SteamInterface *, int32_t)) \
    X(addCountFilter, "SteamAPI_ISteamMatchmaking_AddRequestLobbyListResultCountFilter", void, (SteamInterface *, int32_t)) \
    X(getLobby, "SteamAPI_ISteamMatchmaking_GetLobbyByIndex", SteamId, (SteamInterface *, int32_t)) \
    X(createLobby, "SteamAPI_ISteamMatchmaking_CreateLobby", ApiCall, (SteamInterface *, int32_t, int32_t)) \
    X(joinLobby, "SteamAPI_ISteamMatchmaking_JoinLobby", ApiCall, (SteamInterface *, SteamId)) \
    X(leaveLobby, "SteamAPI_ISteamMatchmaking_LeaveLobby", void, (SteamInterface *, SteamId)) \
    X(inviteUser, "SteamAPI_ISteamMatchmaking_InviteUserToLobby", bool, (SteamInterface *, SteamId, SteamId)) \
    X(getMemberCount, "SteamAPI_ISteamMatchmaking_GetNumLobbyMembers", int32_t, (SteamInterface *, SteamId)) \
    X(getMember, "SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex", SteamId, (SteamInterface *, SteamId, int32_t)) \
    X(getLobbyData, "SteamAPI_ISteamMatchmaking_GetLobbyData", const char *, (SteamInterface *, SteamId, const char *)) \
    X(setLobbyData, "SteamAPI_ISteamMatchmaking_SetLobbyData", bool, (SteamInterface *, SteamId, const char *, const char *)) \
    X(getMemberData, "SteamAPI_ISteamMatchmaking_GetLobbyMemberData", const char *, (SteamInterface *, SteamId, SteamId, const char *)) \
    X(setMemberData, "SteamAPI_ISteamMatchmaking_SetLobbyMemberData", void, (SteamInterface *, SteamId, const char *, const char *)) \
    X(setMemberLimit, "SteamAPI_ISteamMatchmaking_SetLobbyMemberLimit", bool, (SteamInterface *, SteamId, int32_t)) \
    X(getMemberLimit, "SteamAPI_ISteamMatchmaking_GetLobbyMemberLimit", int32_t, (SteamInterface *, SteamId)) \
    X(getOwner, "SteamAPI_ISteamMatchmaking_GetLobbyOwner", SteamId, (SteamInterface *, SteamId)) \
    X(findBoard, "SteamAPI_ISteamUserStats_FindOrCreateLeaderboard", ApiCall, (SteamInterface *, const char *, int32_t, int32_t)) \
    X(uploadScore, "SteamAPI_ISteamUserStats_UploadLeaderboardScore", ApiCall, \
        (SteamInterface *, uint64_t, int32_t, int32_t, const int32_t *, int32_t)) \
    X(downloadBoard, "SteamAPI_ISteamUserStats_DownloadLeaderboardEntries", ApiCall, (SteamInterface *, uint64_t, int32_t, int32_t, int32_t)) \
    X(getBoardEntry, "SteamAPI_ISteamUserStats_GetDownloadedLeaderboardEntry", bool, \
        (SteamInterface *, uint64_t, int32_t, BoardEntryData *, int32_t *, int32_t)) \
    X(getBoardSize, "SteamAPI_ISteamUserStats_GetLeaderboardEntryCount", int32_t, (SteamInterface *, uint64_t)) \
    X(sendMessage, "SteamAPI_ISteamNetworkingMessages_SendMessageToUser", int32_t, \
        (SteamInterface *, const RelayIdentity &, const void *, uint32_t, int32_t, int32_t)) \
    X(receiveMessages, "SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel", int32_t, (SteamInterface *, int32_t, RelayMessageData **, int32_t)) \
    X(acceptSession, "SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser", bool, (SteamInterface *, const RelayIdentity &)) \
    X(closeSession, "SteamAPI_ISteamNetworkingMessages_CloseSessionWithUser", bool, (SteamInterface *, const RelayIdentity &)) \
    X(getSessionState, "SteamAPI_ISteamNetworkingMessages_GetSessionConnectionInfo", int32_t, (SteamInterface *, const RelayIdentity &, void *, void *)) \
    X(releaseMessage, "SteamAPI_SteamNetworkingMessage_t_Release", void, (RelayMessageData *)) \
    X(setConfigInt, "SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueInt32", bool, (SteamInterface *, int32_t, int32_t)) \
    X(initRelayAccess, "SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess", void, (SteamInterface *))

struct SteamFunctions
{
#define STEAM_MEMBER(member, name, result, parameters) result(__cdecl *member) parameters;
    STEAM_FUNCTIONS(STEAM_MEMBER)
#undef STEAM_MEMBER
};

static SteamFunctions s_steam;
static HMODULE s_library;
static bool s_isActive;
static SteamInterface *s_user, *s_friends, *s_utils, *s_matchmaking, *s_messages, *s_networkUtils, *s_userStats;

template <typename Function>
static bool FindFunction(const char *name, Function *function)
{
    *function = reinterpret_cast<Function>(GetProcAddress(s_library, name));
    return *function != nullptr;
}

// The name of an interface has the number of its version, which goes up with the library.
static SteamInterface *FindInterface(const std::string &name, int32_t newest, int32_t oldest)
{
    for (int32_t version = newest; version >= oldest; --version)
    {
        char suffix[8];
        snprintf(suffix, sizeof(suffix), "_v%03d", version);
        SteamInterface *(__cdecl *get)();
        if (FindFunction((name + suffix).c_str(), &get))
            return get();
    }
    return nullptr;
}

static bool LoadLibraryFunctions(std::string *error)
{
    if (!s_library)
    {
        // One beside the exe goes first: it may be newer than the one in the exe.
        char exe[MAX_PATH];
        const std::string exePath(exe, GetModuleFileNameA(nullptr, exe, MAX_PATH));
        const std::string beside = exePath.substr(0, exePath.find_last_of('\\') + 1) + "steam_api64.dll";
        const std::string path = GetFileAttributesA(beside.c_str()) != INVALID_FILE_ATTRIBUTES ? beside
                                                                                             : Win_UnpackLibrary("STEAM_API64", "steam_api64.dll");
        s_library = LoadLibraryExA(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    }
    if (!s_library)
    {
        *error = "steam_api64.dll could not be loaded";
        return false;
    }
    const char *missing = nullptr;
#define STEAM_LOAD(member, name, result, parameters) \
    if (!FindFunction(name, &s_steam.member)) \
        missing = name;
    STEAM_FUNCTIONS(STEAM_LOAD)
#undef STEAM_LOAD
    if (missing)
        *error = std::string("this steam_api64.dll is too old, it has no ") + missing + ". One of Steamworks 1.57 or later is needed";
    return !missing;
}

static bool Initialize(std::string *error)
{
    char text[1024] = "Steam did not start";
    int32_t(__cdecl * initFlat)(char *);
    bool(__cdecl * init)();
    const bool isOk = FindFunction("SteamAPI_InitFlat", &initFlat) ? initFlat(text) == 0 : FindFunction("SteamAPI_Init", &init) && init();
    if (!isOk)
        *error = text;
    return isOk;
}

bool Start(std::string *error)
{
    if (s_isActive)
        return true;
    if (!LoadLibraryFunctions(error))
        return false;
    s_steam.dispatchInit();
    if (!Initialize(error))
        return false;
    s_user = FindInterface("SteamAPI_SteamUser", 29, 20);
    s_friends = FindInterface("SteamAPI_SteamFriends", 24, 17);
    s_utils = FindInterface("SteamAPI_SteamUtils", 16, 9);
    s_matchmaking = FindInterface("SteamAPI_SteamMatchmaking", 9, 9);
    s_messages = FindInterface("SteamAPI_SteamNetworkingMessages_SteamAPI", 2, 2);
    s_networkUtils = FindInterface("SteamAPI_SteamNetworkingUtils_SteamAPI", 8, 3);
    s_userStats = FindInterface("SteamAPI_SteamUserStats", 16, 11);
    if (!s_userStats || !s_user || !s_friends || !s_utils || !s_matchmaking || !s_messages || !s_networkUtils)
    {
        s_steam.shutdown();
        *error = "steam_api64.dll does not have the interfaces that are needed";
        return false;
    }
    s_isActive = true;
    return true;
}

void Stop()
{
    if (s_isActive)
        s_steam.shutdown();
    s_isActive = false;
}

bool IsActive()
{
    return s_isActive;
}

bool IsLoggedOn()
{
    return s_isActive && s_steam.isLoggedOn(s_user);
}

void RunCallbacks(void (*handler)(int32_t callback, const void *data, ApiCall call, bool hasFailed))
{
    if (!s_isActive)
        return;
    const int32_t pipe = s_steam.getPipe();
    s_steam.dispatchFrame(pipe);
    CallbackMessage message;
    while (s_isActive && s_steam.nextCallback(pipe, &message))
    {
        if (message.callback == CALLBACK_API_CALL_COMPLETED)
        {
            const ApiCallCompleted completed = *(const ApiCallCompleted *)message.data;
            std::vector<uint64_t> result(completed.size / sizeof(uint64_t) + 1);
            bool hasFailed = false;
            if (s_steam.callResult(pipe, completed.call, result.data(), (int32_t)completed.size, completed.callback, &hasFailed))
                handler(completed.callback, result.data(), completed.call, hasFailed);
        }
        else
        {
            handler(message.callback, message.data, 0, false);
        }
        s_steam.freeCallback(pipe);
    }
}

// ---- players ----

static std::string ToText(const char *text)
{
    return text ? text : "";
}

uint32_t GetAppId()
{
    return s_isActive ? s_steam.getAppId(s_utils) : 0;
}

SteamId GetOwnId()
{
    return s_isActive ? s_steam.getSteamId(s_user) : 0;
}

std::string GetOwnName()
{
    return s_isActive ? ToText(s_steam.getPersonaName(s_friends)) : "";
}

std::string GetName(SteamId player)
{
    return player == GetOwnId() ? GetOwnName() : ToText(s_steam.getFriendName(s_friends, player));
}

std::vector<SteamId> GetFriends()
{
    std::vector<SteamId> friends;
    if (!s_isActive)
        return friends;
    const int32_t count = std::clamp(s_steam.getFriendCount(s_friends, FRIENDS_IMMEDIATE), 0, 256);
    for (int32_t i = 0; i < count; ++i)
        if (const SteamId player = s_steam.getFriend(s_friends, i, FRIENDS_IMMEDIATE); IsFriend(player))
            friends.push_back(player);
    return friends;
}

bool IsFriend(SteamId player)
{
    return player && s_steam.getRelationship(s_friends, player) == RELATIONSHIP_FRIEND;
}

PersonaState GetFriendState(SteamId player)
{
    return (PersonaState)s_steam.getFriendState(s_friends, player);
}

uint32_t GetFriendGame(SteamId player, SteamId *lobby)
{
    FriendGame game{};
    *lobby = 0;
    if (!s_steam.getFriendGame(s_friends, player, &game))
        return 0;
    *lobby = game.lobby;
    return (uint32_t)(game.game & 0xFFFFFF);
}

std::string GetFriendPresence(SteamId player, const char *key)
{
    return ToText(s_steam.getPresence(s_friends, player, key));
}

void RequestFriendPresence(SteamId player)
{
    s_steam.requestPresence(s_friends, player);
}

void SetPresence(const char *key, const char *value)
{
    if (s_isActive)
        s_steam.setPresence(s_friends, key, value);
}

void ShowInviteDialog(SteamId lobby)
{
    s_steam.showInvites(s_friends, lobby);
}

// ---- lobbies ----

ApiCall RequestLobbyList(std::span<const std::pair<const char *, const char *>> filters, bool withPlace)
{
    constexpr int32_t EQUAL = 0, MAX_LOBBIES = 50;
    for (const auto &[key, value] : filters)
        s_steam.addTextFilter(s_matchmaking, key, value, EQUAL);
    if (withPlace)
        s_steam.addPlaceFilter(s_matchmaking, 1);
    s_steam.addDistanceFilter(s_matchmaking, DISTANCE_WORLDWIDE);
    s_steam.addCountFilter(s_matchmaking, MAX_LOBBIES);
    return s_steam.requestLobbies(s_matchmaking);
}

SteamId GetListedLobby(int32_t index)
{
    return s_steam.getLobby(s_matchmaking, index);
}

ApiCall CreateLobby(LobbyType type, int32_t maxMembers)
{
    return s_steam.createLobby(s_matchmaking, (int32_t)type, maxMembers);
}

ApiCall JoinLobby(SteamId lobby)
{
    return s_steam.joinLobby(s_matchmaking, lobby);
}

void LeaveLobby(SteamId lobby)
{
    s_steam.leaveLobby(s_matchmaking, lobby);
}

bool InviteToLobby(SteamId lobby, SteamId player)
{
    return s_steam.inviteUser(s_matchmaking, lobby, player);
}

std::vector<SteamId> GetLobbyMembers(SteamId lobby)
{
    std::vector<SteamId> members;
    const int32_t count = std::clamp(GetLobbyMemberCount(lobby), 0, 64);
    for (int32_t i = 0; i < count; ++i)
        if (const SteamId member = s_steam.getMember(s_matchmaking, lobby, i))
            members.push_back(member);
    return members;
}

int32_t GetLobbyMemberCount(SteamId lobby)
{
    return s_isActive && lobby ? s_steam.getMemberCount(s_matchmaking, lobby) : 0;
}

int32_t GetLobbyMemberLimit(SteamId lobby)
{
    return s_steam.getMemberLimit(s_matchmaking, lobby);
}

void SetLobbyMemberLimit(SteamId lobby, int32_t limit)
{
    s_steam.setMemberLimit(s_matchmaking, lobby, limit);
}

SteamId GetLobbyOwner(SteamId lobby)
{
    return s_isActive && lobby ? s_steam.getOwner(s_matchmaking, lobby) : 0;
}

std::string GetLobbyData(SteamId lobby, const std::string &key)
{
    return s_isActive && lobby ? ToText(s_steam.getLobbyData(s_matchmaking, lobby, key.c_str())) : "";
}

bool SetLobbyData(SteamId lobby, const std::string &key, const std::string &value)
{
    return s_isActive && lobby && s_steam.setLobbyData(s_matchmaking, lobby, key.c_str(), value.c_str());
}

std::string GetLobbyMemberData(SteamId lobby, SteamId member, const char *key)
{
    return s_isActive && lobby ? ToText(s_steam.getMemberData(s_matchmaking, lobby, member, key)) : "";
}

void SetLobbyMemberData(SteamId lobby, const char *key, const std::string &value)
{
    if (s_isActive && lobby)
        s_steam.setMemberData(s_matchmaking, lobby, key, value.c_str());
}

// ---- datagrams ----

static RelayIdentity MakeRelayIdentity(SteamId player)
{
    RelayIdentity identity{};
    identity.type = RELAY_IDENTITY_STEAM_ID;
    identity.size = sizeof(identity.id);
    identity.id = player;
    return identity;
}

bool StartRelay()
{
    if (!s_isActive || !s_steam.setConfigInt(s_networkUtils, CONFIG_ICE_ENABLE, 0)) // through Steam only, never direct
        return false;
    s_steam.initRelayAccess(s_networkUtils);
    return true;
}

bool IsRelayConnected(SteamId player)
{
    return s_isActive && s_steam.getSessionState(s_messages, MakeRelayIdentity(player), nullptr, nullptr) == RELAY_CONNECTED;
}

void ConnectRelay(SteamId player)
{
    const uint8_t hello = 0; // not a packet of the game
    s_steam.sendMessage(s_messages, MakeRelayIdentity(player), &hello, 1, SEND_RELIABLE | SEND_RESTART_BROKEN, RELAY_CHANNEL);
}

void AcceptRelay(SteamId player, bool accept)
{
    if (!s_isActive)
        return;
    if (accept)
        s_steam.acceptSession(s_messages, MakeRelayIdentity(player));
    else
        s_steam.closeSession(s_messages, MakeRelayIdentity(player));
}

bool SendRelay(SteamId player, std::span<const uint8_t> data)
{
    return s_isActive
        && s_steam.sendMessage(s_messages, MakeRelayIdentity(player), data.data(), (uint32_t)data.size(),
               SEND_UNRELIABLE_NO_NAGLE | SEND_RESTART_BROKEN, RELAY_CHANNEL)
            == RESULT_OK;
}

std::vector<RelayMessage> ReceiveRelay()
{
    std::vector<RelayMessage> messages;
    if (!s_isActive)
        return messages;
    RelayMessageData *batch[32];
    const int32_t count = s_steam.receiveMessages(s_messages, RELAY_CHANNEL, batch, (int32_t)std::size(batch));
    for (int32_t i = 0; i < count; ++i)
    {
        const RelayMessageData &message = *batch[i];
        if (message.size > 1 && message.from.type == RELAY_IDENTITY_STEAM_ID)
            messages.push_back({ message.from.id, std::vector<uint8_t>(message.data, message.data + message.size) });
        s_steam.releaseMessage(batch[i]);
    }
    return messages;
}

SteamId GetSessionRequester(const void *data)
{
    const RelayIdentity &identity = *(const RelayIdentity *)data;
    return identity.type == RELAY_IDENTITY_STEAM_ID ? identity.id : 0;
}

// ---- leaderboards ----

ApiCall FindBoard(const char *name)
{
    return s_isActive ? s_steam.findBoard(s_userStats, name, BOARD_SORT_DESCENDING, BOARD_SHOW_NUMERIC) : 0;
}

ApiCall UploadBoardScore(uint64_t board, int32_t score, std::span<const int32_t> details)
{
    return s_steam.uploadScore(s_userStats, board, BOARD_FORCE_UPDATE, score, details.data(), (int32_t)details.size());
}

ApiCall DownloadBoard(uint64_t board, BoardRange range, int32_t first, int32_t last)
{
    return s_steam.downloadBoard(s_userStats, board, (int32_t)range, first, last);
}

bool GetBoardEntry(uint64_t entries, int32_t index, BoardEntry *entry)
{
    BoardEntryData data{};
    int32_t details[MAX_BOARD_DETAILS]{};
    if (!s_steam.getBoardEntry(s_userStats, entries, index, &data, details, MAX_BOARD_DETAILS) || data.detailCount < 0
        || data.detailCount > MAX_BOARD_DETAILS)
        return false;
    *entry = { data.player, data.rank, data.score, { details, details + data.detailCount } };
    return true;
}

int32_t GetBoardSize(uint64_t board)
{
    return s_steam.getBoardSize(s_userStats, board);
}

} // namespace qos::steam
