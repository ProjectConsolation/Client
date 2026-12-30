// After steam_matchmaking.cpp of the Client mod, with the same names in the lobby's data, so that both see each other.

#include "steam_connect.h"

#include "steam_leaderboards.h"
#include "steam_relay.h"

#include <client/cl_leaderboards.h>
#include <client/cl_party.h>
#include <client/cl_public.h>
#include <qcommon/com_base.h>
#include <qcommon/live_storage.h>
#include <server/net_udp.h>
#include <server/sv_public.h>
#include <ui/ui_local.h>
#include <ui/ui_playlists.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace qos
{

using namespace steam;

static constexpr char LOBBY_PRODUCT[] = "project-consolation";
static constexpr char LOBBY_PROTOCOL[] = "qos-pc-1.1-lobby-v3-auth";
constexpr int32_t MAX_LOBBY_MEMBERS = 18;
constexpr int32_t FRIEND_ROWS = 8;
constexpr int32_t MAX_BROWSER_ROWS = 50;

enum class LobbyRequest
{
    None,
    Create,     // by command, or for a match that runs
    CreateFind, // for a search that found nothing
    Join,
    JoinFind,
    List,
    ListBrowser,
    ListFind,
    ListResolve, // after a lobby of our own was made: did somebody else make one at the same time?
};

struct LobbyFriend
{
    SteamId id;
    SteamId lobby;
    std::string name;
    std::string status;
    bool isOnline;
};

struct SteamLobby
{
    LobbyRequest request = LobbyRequest::None;
    ApiCall call = 0;
    SteamId id = 0;
    bool isLeaving = false; // when the request is done
    bool isPlaylist = false;
    bool isAutomatic = false; // made for a match that was started otherwise
    bool isWaiting = false;   // we are the host and wait for players
    bool isPublished = false; // the match that runs
    bool wasRunning = false;
    int32_t launchTime = 0;
    int32_t waitTime = 0;    // since when we wait for the host's match
    int32_t resolveTime = 0; // when the ListResolve is due
    std::string epoch;       // of the match that we joined

    // the search
    bool isFinding = false;
    int32_t findTime = 0;
    int32_t findPlaylist = 0;
    std::vector<SteamId> candidates;

    // the vote and the countdown
    int32_t hostEntry = -1;
    int32_t voteEntries[2]{ -1, -1 };
    uint64_t voteRound = 0;
    int32_t openTime = 0;
    int32_t startTime = 0; // 0: no countdown
};
static SteamLobby s_lobby;

static std::vector<LobbyFriend> s_friends;
static SteamId s_selectedFriend;
static int32_t s_firstFriend;
static std::string s_friendNotice;
static int32_t s_friendNoticeTime;
static std::vector<SteamId> s_browserRows;
static uint64_t s_browserRevision;
static int32_t s_nextStartTime, s_nextPollTime, s_lastAutoTime = -30000;
static std::string s_lastError;
static bool s_hasRelay;
static bool s_isStopped;
static bool s_wasPublicMatch;

// ---- helpers ----

std::string Steam_ToSafeLabel(const std::string &text, size_t maxLength)
{
    std::string label;
    for (const char c : text)
        if ((uint8_t)c >= 32 && c != 127 && !strchr("^|\";", c) && label.size() < maxLength)
            label += c;
    return label;
}

// The name of a map or a game type goes into a command, so nothing else may be in it.
static bool IsSafeToken(const std::string &text, size_t maxLength)
{
    return !text.empty() && text.size() < maxLength
        && std::all_of(text.begin(), text.end(), [](char c) { return isalnum((uint8_t)c) || c == '_' || c == '-'; });
}

static void SetDvar(const std::string &name, const std::string &value)
{
    if (value != base::Dvar_Text(name.c_str()))
        base::Dvar_SetText(name.c_str(), value.c_str());
}

static bool IsDvarOn(const char *name)
{
    return base::Dvar_Number(name) != 0.0;
}

static bool IsOwnLobby()
{
    return s_lobby.id && GetLobbyOwner(s_lobby.id) == GetOwnId();
}

static bool IsInMatch()
{
    return CL_GetConnectionState() >= CA_CHALLENGING || SV_IsRunning();
}

static std::string LobbyText(const char *key)
{
    return GetLobbyData(s_lobby.id, key);
}

static bool IsReady()
{
    if (!IsLoggedOn())
        base::PrintWarning(0, "To access online services, you must be signed into Steam. Use steam_init to retry after signing in.\n");
    else if (s_lobby.request != LobbyRequest::None)
        base::PrintWarning(0, "Steam: lobby operation already pending.\n");
    else if (!s_hasRelay)
        base::PrintWarning(0, "Steam gameplay unavailable: the relay did not start.\n");
    else
        return true;
    return false;
}

static bool BeginRequest(LobbyRequest request, ApiCall call)
{
    if (!call)
    {
        base::PrintError(0, "Steam: lobby request could not be submitted.\n");
        return false;
    }
    s_lobby.request = request;
    s_lobby.call = call;
    return true;
}

static const Playlist &GetFindPlaylist()
{
    return Playlist_Get(s_lobby.findPlaylist);
}

// ---- leaving ----

static void LeaveNow()
{
    if (s_lobby.id)
    {
        if (IsOwnLobby())
        {
            SetLobbyData(s_lobby.id, "csl_game_ready", "0");
            SetLobbyData(s_lobby.id, "csl_host_state", "closed");
        }
        LeaveLobby(s_lobby.id);
    }
    SetPresence("csl_lobby", nullptr);
    Relay_SetLobby(0, 0, {});
    const uint64_t voteRound = s_lobby.voteRound;
    s_lobby = {};
    s_lobby.voteRound = voteRound;
    SetDvar("csl_public_match", "0");
    SetDvar("csl_lobby_active", "0");
}

static void Leave()
{
    if (s_lobby.request != LobbyRequest::None)
    {
        s_lobby.isLeaving = true; // an answer that comes later must not leave us in a lobby that nobody knows of
        SetDvar("csl_lobby_active", "0");
        return;
    }
    LeaveNow();
}

static void EndFind(const char *error)
{
    s_lobby.isFinding = false;
    s_lobby.candidates.clear();
    Party_ShowError(error);
}

static void FailLobby(const char *error)
{
    Leave();
    Party_ShowError(error);
}

// ---- requests ----

static void RequestList(LobbyRequest request)
{
    const std::pair<const char *, const char *> filters[] = { { "csl_product", LOBBY_PRODUCT }, { "csl_protocol", LOBBY_PROTOCOL },
        { "csl_server_kind", "dedicated" } };
    const bool isDedicatedOnly = request == LobbyRequest::ListBrowser && !IsDvarOn("ui_browserShowNonDedicated");
    BeginRequest(request, RequestLobbyList({ filters, isDedicatedOnly ? 3u : 2u }, request != LobbyRequest::ListBrowser));
}

static void Create(LobbyType type, LobbyRequest request)
{
    if (IsReady() && !s_lobby.id)
        BeginRequest(request, CreateLobby(type, MAX_LOBBY_MEMBERS));
}

static void Join(SteamId lobby, LobbyRequest request)
{
    if (IsReady() && !s_lobby.id && lobby)
        BeginRequest(request, JoinLobby(lobby));
}

// ---- hosting a playlist ----

static bool PublishVotes(bool chooseAgain)
{
    if (chooseAgain)
        s_lobby.hostEntry = Playlist_ChooseEntry(-1);
    const Playlist &list = GetFindPlaylist();
    if (s_lobby.hostEntry < 0 || s_lobby.hostEntry >= list.entryCount)
        return false;
    s_lobby.voteEntries[0] = s_lobby.voteEntries[1] = s_lobby.hostEntry;
    for (int32_t i = 0; i < list.entryCount; ++i)
    {
        if (i != s_lobby.hostEntry && list.entries[i].weight > 0)
        {
            s_lobby.voteEntries[1] = i;
            break;
        }
    }
    for (int32_t choice = 0; choice < 2; ++choice)
    {
        const PlaylistEntry &entry = list.entries[s_lobby.voteEntries[choice]];
        const std::string number = std::to_string(choice);
        if (!IsSafeToken(entry.map, 32) || !IsSafeToken(entry.gameType, 16)
            || !SetLobbyData(s_lobby.id, "csl_vote_map" + number, entry.map)
            || !SetLobbyData(s_lobby.id, "csl_vote_mode" + number, entry.gameType))
            return false;
    }
    const PlaylistEntry &chosen = list.entries[s_lobby.hostEntry];
    return SetLobbyData(s_lobby.id, "csl_map", chosen.map) && SetLobbyData(s_lobby.id, "csl_gametype", chosen.gameType)
        && SetLobbyData(s_lobby.id, "csl_vote_round", std::to_string(++s_lobby.voteRound));
}

static void WaitForPlayers()
{
    Playlist_RunRules(s_lobby.hostEntry); // the rules have the number of players and the times
    SetLobbyData(s_lobby.id, "csl_host_state", "waiting");
    s_lobby.isFinding = false;
    s_lobby.isWaiting = true;
    s_lobby.openTime = base::Milliseconds();
    s_lobby.startTime = 0;
}

static void CountVotes(int32_t (&counts)[2])
{
    counts[0] = counts[1] = 0;
    const std::string round = LobbyText("csl_vote_round");
    for (const SteamId member : GetLobbyMembers(s_lobby.id))
    {
        const std::string ballot = GetLobbyMemberData(s_lobby.id, member, "csl_vote");
        for (int32_t choice = 0; choice < 2; ++choice)
            counts[choice] += ballot == round + ":" + std::to_string(choice);
    }
}

static bool StartMatch()
{
    if (!s_lobby.id || LobbyText("csl_vote_round").empty())
        return false;
    if (!IsOwnLobby() || !s_lobby.isWaiting || SV_IsRunning() || s_lobby.request != LobbyRequest::None)
    {
        base::PrintWarning(0, "Steam: only the waiting Find Match host can use steam_match_start.\n");
        return true;
    }
    int32_t votes[2];
    CountVotes(votes);
    s_lobby.hostEntry = s_lobby.voteEntries[votes[1] > votes[0]];
    const PlaylistEntry &entry = GetFindPlaylist().entries[s_lobby.hostEntry];
    Playlist_RunRules(s_lobby.hostEntry);
    SetLobbyData(s_lobby.id, "csl_map", entry.map);
    SetLobbyData(s_lobby.id, "csl_gametype", entry.gameType);
    SetLobbyData(s_lobby.id, "csl_host_state", "starting");
    SetLobbyData(s_lobby.id, "csl_timer_visible", "0");
    s_lobby.isWaiting = false;
    s_lobby.startTime = 0;
    s_lobby.launchTime = base::Milliseconds();
    // The match itself is one of the system link; the lobby is only how the players find it.
    SetDvar("csl_public_match", "1");
    base::Command_AddText("xstopparty; xstopprivateparty; systemlink 1; onlinegame 0; splitscreen 0; xblive_privatematch 0; "
                          "xblive_rankedmatch 0; uiscript \"uiScript StartServer\"\n");
    return true;
}

static void UpdateCountdown()
{
    if (!s_lobby.isWaiting || !IsOwnLobby() || SV_IsRunning())
        return;
    const int32_t minimum = (int32_t)base::Dvar_Number("party_minplayers"), maximum = (int32_t)base::Dvar_Number("party_maxplayers");
    const int32_t gameTime = (int32_t)base::Dvar_Number("party_gameStartTimerLength");
    const int32_t waitTime = (int32_t)base::Dvar_Number("party_pregameStartTimerLength") + gameTime;
    const int32_t now = base::Milliseconds();
    const bool isAllowed = IsDvarOn("sv_autostart") && GetLobbyMemberCount(s_lobby.id) >= minimum && !IsDvarOn("party_editingsettings")
        && now - s_lobby.openTime >= (int32_t)base::Dvar_Number("party_minLobbyTime") * 1000;
    if (!isAllowed)
        s_lobby.startTime = 0;
    else if (!s_lobby.startTime)
        s_lobby.startTime = now + waitTime * 1000;
    const int32_t seconds = s_lobby.startTime ? std::max((s_lobby.startTime - now + 999) / 1000, 0) : 0;
    SetLobbyMemberLimit(s_lobby.id, std::clamp(maximum, 1, MAX_LOBBY_MEMBERS));
    SetLobbyData(s_lobby.id, "csl_minplayers", std::to_string(minimum));
    SetLobbyData(s_lobby.id, "csl_autostart", IsDvarOn("sv_autostart") ? "1" : "0");
    SetLobbyData(s_lobby.id, "csl_timer", std::to_string(seconds));
    SetLobbyData(s_lobby.id, "csl_timer_visible", s_lobby.startTime && seconds <= gameTime ? "1" : "0");
    if (s_lobby.startTime && now >= s_lobby.startTime)
        StartMatch();
}

// ---- searching ----

static bool IsLobbyOfPlaylist(SteamId lobby)
{
    const std::string state = GetLobbyData(lobby, "csl_host_state");
    if (GetLobbyOwner(lobby) == GetOwnId() || GetLobbyData(lobby, "csl_product") != LOBBY_PRODUCT
        || GetLobbyData(lobby, "csl_protocol") != LOBBY_PROTOCOL || GetLobbyData(lobby, "csl_server_kind") != "listen"
        || (GetLobbyData(lobby, "csl_game_ready") != "1" && state != "starting" && state != "waiting"))
        return false;
    const std::string map = GetLobbyData(lobby, "csl_map"), gameType = GetLobbyData(lobby, "csl_gametype");
    const Playlist &list = GetFindPlaylist();
    return std::any_of(list.entries, list.entries + list.entryCount,
        [&](const PlaylistEntry &entry) { return entry.weight > 0 && map == entry.map && gameType == entry.gameType; });
}

static bool FindMatch()
{
    if (!IsActive())
        return false;
    if (!IsReady())
        Party_ShowError("Sign into Steam and wait for any pending lobby operation before searching.");
    else if (s_lobby.id || SV_IsRunning())
        Party_ShowError("Leave your Steam lobby and stop your own match before using Find Match.");
    else if (!Playlist_IsLoaded() || !Playlist_Get(Playlist_GetSelectedId()).entryCount)
        Party_ShowError("The selected playlist is unavailable. Reload the playlists and try again.");
    else
    {
        s_lobby.isFinding = true;
        s_lobby.findTime = base::Milliseconds();
        s_lobby.findPlaylist = Playlist_GetSelectedId();
        s_lobby.candidates.clear();
        base::Print(0, "Steam Find Match: searching for running hosts in %s.\n", GetFindPlaylist().name);
        RequestList(LobbyRequest::ListFind);
        if (s_lobby.request == LobbyRequest::None)
            EndFind("Steam could not submit the lobby search. Please try again.");
    }
    return true;
}

static void CancelFind()
{
    if (s_lobby.isFinding && !s_lobby.isPlaylist)
        Leave();
}

static void JoinNextCandidate()
{
    while (s_lobby.isFinding && !s_lobby.candidates.empty())
    {
        const SteamId candidate = s_lobby.candidates.front();
        s_lobby.candidates.erase(s_lobby.candidates.begin());
        if (IsLobbyOfPlaylist(candidate))
        {
            Join(candidate, LobbyRequest::JoinFind);
            if (s_lobby.request != LobbyRequest::None)
                return;
        }
    }
    if (!s_lobby.isFinding)
        return;
    s_lobby.hostEntry = Playlist_ChooseEntry(-1);
    base::Print(0, "Steam Find Match: no host found; creating a public lobby.\n");
    Create(LobbyType::Public, LobbyRequest::CreateFind);
    if (s_lobby.request == LobbyRequest::None)
        EndFind("Could not create the Steam host lobby. Check your Steam connection.");
}

// Two players who search at the same time both make a lobby. The one with the lower number stays, and one with a match before all.
static void ResolveHosts(const std::vector<SteamId> &lobbies)
{
    SteamId best = 0, bestOwner = 0;
    bool isBestRunning = false;
    for (const SteamId lobby : lobbies)
    {
        if (!IsLobbyOfPlaylist(lobby))
            continue;
        const SteamId owner = GetLobbyOwner(lobby);
        const bool isRunning = GetLobbyData(lobby, "csl_game_ready") == "1";
        if (!owner || (!isRunning && owner > GetOwnId()))
            continue;
        if (!best || (isRunning && !isBestRunning) || (isRunning == isBestRunning && owner < bestOwner))
        {
            best = lobby;
            bestOwner = owner;
            isBestRunning = isRunning;
        }
    }
    if (!best)
        return WaitForPlayers();
    LeaveLobby(s_lobby.id);
    s_lobby.id = 0;
    s_lobby.isPlaylist = false;
    Join(best, LobbyRequest::JoinFind);
    if (s_lobby.request == LobbyRequest::None)
        EndFind("Could not join the selected Steam host. Please retry.");
}

// ---- answers ----

static const char *GetServerKind()
{
    return IsDvarOn("dedicated") ? "dedicated" : "listen";
}

static void OnLobbyCreated(const LobbyCreated &answer, bool hasFailed, LobbyRequest request)
{
    if (hasFailed || answer.result != 1)
    {
        base::PrintError(0, "Steam: lobby creation failed (%i).\n", hasFailed ? -1 : answer.result);
        if (request == LobbyRequest::CreateFind)
            EndFind("Steam could not create a match lobby. Please try again.");
        return;
    }
    s_lobby.id = answer.lobby;
    if (s_lobby.isLeaving)
        return LeaveNow();
    if (!SetLobbyData(s_lobby.id, "csl_product", LOBBY_PRODUCT) || !SetLobbyData(s_lobby.id, "csl_protocol", LOBBY_PROTOCOL)
        || !SetLobbyData(s_lobby.id, "csl_server_kind", GetServerKind()) || !SetLobbyData(s_lobby.id, "csl_game_ready", "0")
        || !SetLobbyData(s_lobby.id, "name", "Project: Consolation"))
        return FailLobby("Steam could not publish the host lobby metadata.");
    if (request != LobbyRequest::CreateFind)
        return;
    s_lobby.isPlaylist = true;
    if (!PublishVotes(false) || !SetLobbyData(s_lobby.id, "csl_host_state", "starting")
        || !SetLobbyData(s_lobby.id, "csl_game_port", std::to_string(NET_GamePort())))
        return FailLobby("Could not publish the map vote.");
    s_lobby.resolveTime = base::Milliseconds() + 5000;
}

static void OnLobbyEntered(const LobbyEnter &answer, bool hasFailed, LobbyRequest request)
{
    if (hasFailed || answer.response != 1)
    {
        base::PrintError(0, "Steam: lobby join failed (%u).\n", hasFailed ? 0u : answer.response);
        if (request == LobbyRequest::JoinFind)
            JoinNextCandidate();
        return;
    }
    s_lobby.id = answer.lobby;
    if (s_lobby.isLeaving)
        return LeaveNow();
    if (request == LobbyRequest::JoinFind && !IsLobbyOfPlaylist(s_lobby.id))
    {
        LeaveLobby(s_lobby.id);
        s_lobby.id = 0;
        return JoinNextCandidate();
    }
    if (LobbyText("csl_product") != LOBBY_PRODUCT || LobbyText("csl_protocol") != LOBBY_PROTOCOL)
    {
        LeaveNow();
        base::PrintError(0, "Steam: incompatible lobby; left without connecting to gameplay.\n");
        return;
    }
    s_lobby.isPlaylist = !LobbyText("csl_vote_round").empty();
    s_lobby.isFinding = false;
    s_lobby.candidates.clear();
    s_lobby.waitTime = base::Milliseconds();
    SetDvar("csl_public_match", s_lobby.isPlaylist ? "1" : "0");
    base::Print(0, "Steam: lobby joined.\n");
}

static bool IsLobbyForBrowser(SteamId lobby)
{
    const std::string kind = GetLobbyData(lobby, "csl_server_kind");
    return GetLobbyOwner(lobby) != GetOwnId() && GetLobbyData(lobby, "csl_product") == LOBBY_PRODUCT
        && GetLobbyData(lobby, "csl_protocol") == LOBBY_PROTOCOL && GetLobbyData(lobby, "csl_game_ready") == "1"
        && GetLobbyData(lobby, "csl_host_state") == "running" && (kind == "listen" || kind == "dedicated")
        && IsSafeToken(GetLobbyData(lobby, "csl_map"), 32) && IsSafeToken(GetLobbyData(lobby, "csl_gametype"), 16);
}

static void ShowBrowserRows(const std::vector<SteamId> &lobbies)
{
    s_browserRows.clear();
    for (const SteamId lobby : lobbies)
    {
        if (!IsLobbyForBrowser(lobby) || s_browserRows.size() >= MAX_BROWSER_ROWS)
            continue;
        const std::string row = Steam_ToSafeLabel(GetName(GetLobbyOwner(lobby))) + "|" + GetLobbyData(lobby, "csl_map") + "|"
            + std::to_string(GetLobbyMemberCount(lobby)) + "/" + std::to_string(GetLobbyMemberLimit(lobby)) + "|"
            + GetLobbyData(lobby, "csl_gametype");
        SetDvar("csl_browser_row" + std::to_string(s_browserRows.size()), row);
        s_browserRows.push_back(lobby);
    }
    SetDvar("csl_browser_count", std::to_string(s_browserRows.size()));
}

static void OnLobbyList(uint32_t count, bool hasFailed, LobbyRequest request)
{
    std::vector<SteamId> lobbies;
    for (uint32_t i = 0; !hasFailed && i < std::min(count, 50u); ++i)
        if (const SteamId lobby = GetListedLobby((int32_t)i))
            lobbies.push_back(lobby);
    if (s_lobby.isLeaving)
        return LeaveNow();
    if (hasFailed)
    {
        base::PrintWarning(0, "Steam: lobby search failed.\n");
        if (s_lobby.isFinding)
            s_lobby.id ? FailLobby("Steam host reservation search failed. Please retry.") : EndFind("Steam lobby search failed. Please try again.");
        return;
    }
    if (request == LobbyRequest::ListBrowser)
        ShowBrowserRows(lobbies);
    else if (request == LobbyRequest::ListResolve)
        ResolveHosts(lobbies);
    else if (request == LobbyRequest::ListFind)
    {
        s_lobby.candidates = lobbies;
        JoinNextCandidate();
    }
    else
    {
        base::Print(0, "Steam: %u matching Consolation lobbies.\n", (uint32_t)lobbies.size());
        for (const SteamId lobby : lobbies)
            base::Print(0, "  %llu (%i/%i members)\n", lobby, GetLobbyMemberCount(lobby), GetLobbyMemberLimit(lobby));
    }
}

static void OnCallback(int32_t callback, const void *data, ApiCall call, bool hasFailed)
{
    SteamBoards_OnCallback(callback, data, call, hasFailed);
    if (callback == CALLBACK_SESSION_REQUEST)
    {
        const SteamId player = GetSessionRequester(data);
        AcceptRelay(player, Relay_IsMember(player) && (IsOwnLobby() || player == GetLobbyOwner(s_lobby.id)));
    }
    else if (callback == CALLBACK_LOBBY_INVITE_ACCEPTED)
    {
        if (IsInMatch() || s_lobby.id)
            base::PrintWarning(0, "Steam: leave your current lobby or match before you accept an invitation.\n");
        else
            Join(((const LobbyInviteAccepted *)data)->lobby, LobbyRequest::Join);
    }
    else if (callback == CALLBACK_LOBBY_KICKED && ((const LobbyKicked *)data)->lobby == s_lobby.id)
    {
        base::PrintWarning(0, "Steam: lobby membership lost.\n");
        LeaveNow();
    }
    if (!call || call != s_lobby.call)
        return;
    const LobbyRequest request = s_lobby.request;
    s_lobby.request = LobbyRequest::None;
    s_lobby.call = 0;
    if (callback == CALLBACK_LOBBY_CREATED)
        OnLobbyCreated(*(const LobbyCreated *)data, hasFailed, request);
    else if (callback == CALLBACK_LOBBY_ENTER)
        OnLobbyEntered(*(const LobbyEnter *)data, hasFailed, request);
    else if (callback == CALLBACK_LOBBY_LIST)
        OnLobbyList(((const LobbyList *)data)->count, hasFailed, request);
}

// ---- the match of the lobby ----

static void PublishMatch()
{
    if (!IsOwnLobby())
        return;
    if (!SV_IsRunning())
    {
        if (s_lobby.isPublished)
            SetLobbyData(s_lobby.id, "csl_game_ready", "0");
        s_lobby.isPublished = false;
        return;
    }
    s_lobby.launchTime = 0;
    SetLobbyData(s_lobby.id, "csl_map", base::Dvar_Text("mapname"));
    SetLobbyData(s_lobby.id, "csl_gametype", base::Dvar_Text("g_gametype"));
    SetLobbyData(s_lobby.id, "csl_server_kind", GetServerKind());
    SetLobbyData(s_lobby.id, "csl_host_state", "running");
    if (s_lobby.isPublished || !NET_GamePort())
        return;
    s_lobby.isPublished = SetLobbyData(s_lobby.id, "csl_game_port", std::to_string(NET_GamePort()))
        && SetLobbyData(s_lobby.id, "csl_game_epoch", std::to_string(GetTickCount64())) && SetLobbyData(s_lobby.id, "csl_game_ready", "1");
}

static void JoinMatchOfHost()
{
    if (!s_lobby.id || IsOwnLobby() || SV_IsRunning() || LobbyText("csl_game_ready") != "1")
        return;
    const SteamId host = GetLobbyOwner(s_lobby.id);
    const int32_t port = atoi(LobbyText("csl_game_port").c_str());
    const std::string epoch = LobbyText("csl_game_epoch"), address = Relay_GetAddress(host, (uint16_t)port);
    if (port <= 0 || port > 0xFFFF || address.empty() || epoch == s_lobby.epoch)
        return;
    if (!IsRelayConnected(host))
        return ConnectRelay(host); // the question for the session only waits five seconds
    s_lobby.epoch = epoch;
    s_lobby.waitTime = 0;
    base::Print(0, "Steam: joining the host's match.\n");
    base::Command_AddText(("connectIP " + address + "\n").c_str());
}

static void UpdateMatch()
{
    const int32_t now = base::Milliseconds();
    const bool isRunning = SV_IsRunning();
    if (s_lobby.resolveTime && now >= s_lobby.resolveTime && s_lobby.request == LobbyRequest::None)
    {
        s_lobby.resolveTime = 0;
        RequestList(LobbyRequest::ListResolve);
    }
    if (s_lobby.isFinding && now - s_lobby.findTime >= 20000 && !s_lobby.id)
        EndFind("Steam search timed out. Check your connection and try Find Match again.");
    // After a match the lobby stays for the next vote.
    if (s_lobby.wasRunning && !isRunning && IsOwnLobby())
    {
        if (!s_lobby.isPlaylist)
            SetLobbyData(s_lobby.id, "csl_host_state", "waiting");
        else if (PublishVotes(true))
            WaitForPlayers();
        else
            FailLobby("Could not prepare the next lobby vote.");
    }
    s_lobby.wasRunning = isRunning;
    PublishMatch();
    JoinMatchOfHost();
    UpdateCountdown();
    if (s_lobby.launchTime && now - s_lobby.launchTime >= 60000)
        FailLobby("The native match did not start. Check the selected map files and console log.");
    if (LobbyText("csl_host_state") == "waiting")
        s_lobby.waitTime = now;
    if (s_lobby.id && !IsOwnLobby() && s_lobby.waitTime && now - s_lobby.waitTime >= 60000)
        FailLobby("The Steam host did not publish a running match. Please retry Find Match.");
    if (isRunning && !s_lobby.id && IsDvarOn("steam_autoLobby") && now - s_lastAutoTime >= 30000 && IsLoggedOn()
        && s_lobby.request == LobbyRequest::None && !IsDvarOn("xblive_privatematch"))
    {
        s_lastAutoTime = now;
        s_lobby.isAutomatic = true;
        Create(LobbyType::Public, LobbyRequest::Create);
    }
}

// ---- what the movies show ----

static std::string GetClanTag(SteamId member)
{
    const std::string raw = member == GetOwnId()
        ? base::Dvar_Text("clanName")
        : (s_lobby.id ? GetLobbyMemberData(s_lobby.id, member, "csl_clan") : "");
    const std::string tag = Steam_ToSafeLabel(raw, 4);
    return tag.find_first_not_of(' ') != std::string::npos ? tag : "";
}

static std::string GetLobbyClanPrefix(SteamId member)
{
    const std::string tag = GetClanTag(member);
    return tag.empty() ? tag : "[" + tag + "]";
}

static std::string GetMemberLabel(SteamId member)
{
    const std::string shown = GetLobbyMemberData(s_lobby.id, member, "csl_display_name");
    std::string label = Steam_ToSafeLabel(shown.empty() ? GetName(member) : shown);
    if (label.empty())
        label = "Player";
    label = GetLobbyClanPrefix(member) + label;
    if (s_lobby.id && member == GetLobbyOwner(s_lobby.id))
        label += " (HOST)";
    return label;
}

static void ShowRoster()
{
    std::vector<SteamId> members;
    if (IsLoggedOn())
        members = s_lobby.id ? GetLobbyMembers(s_lobby.id) : std::vector{ GetOwnId() };
    for (size_t i = 0; i < MAX_LOBBY_MEMBERS; ++i)
    {
        const std::string label = i < members.size() ? GetMemberLabel(members[i]) : "";
        SetDvar("csl_roster_name" + std::to_string(i), label);
        SetDvar("csl_lobby_member" + std::to_string(i), label);
    }
    SetDvar("csl_roster_count", std::to_string(members.size()));
    SetDvar("csl_roster_active", members.empty() ? "0" : "1");
    SetDvar("csl_party_count", members.empty() ? "0" : "1");
    SetDvar("csl_party_name0", members.empty() ? "" : GetLobbyClanPrefix(GetOwnId()) + Steam_ToSafeLabel(GetOwnName()));
}

// The movie would translate a reference that is alone in its text, but not two in one.
static std::string TranslateLabel(const char *reference)
{
    return UI_SafeTranslateString(reference[0] == '@' ? reference + 1 : reference);
}

static void ShowLobby()
{
    if (!s_lobby.id || !s_lobby.isPlaylist)
        return SetDvar("csl_lobby_active", "0");
    const std::string state = LobbyText("csl_host_state");
    if (state == "closed" && !IsInMatch())
    {
        Leave();
        base::Command_AddText("party_leavematchlobby; sf_open mpxblivemain\n");
        return;
    }
    if (!IsDvarOn("csl_lobby_active"))
        base::Command_AddText("sf_open mpxblobbymatch\n");
    SetDvar("csl_lobby_active", "1");
    int32_t votes[2];
    CountVotes(votes);
    for (int32_t i = 0; i < 2; ++i)
    {
        const std::string number = std::to_string(i);
        const std::string map = LobbyText(("csl_vote_map" + number).c_str()), gameType = LobbyText(("csl_vote_mode" + number).c_str());
        const bool isValid = IsSafeToken(map, 32) && IsSafeToken(gameType, 16);
        SetDvar("csl_lobby_vote_map" + number, isValid ? map : "");
        SetDvar("csl_lobby_vote" + number,
            isValid ? TranslateLabel(UI_GetMapDisplayName(map.c_str())) + "\n" + TranslateLabel(UI_GetGameTypeDisplayName(gameType.c_str()))
                    : "");
        SetDvar("csl_lobby_vote_count" + number, std::to_string(votes[i]));
    }
    SetDvar("csl_lobby_owner", IsOwnLobby() ? "1" : "0");
    SetDvar("csl_lobby_can_start", IsOwnLobby() && s_lobby.isWaiting && !SV_IsRunning() ? "1" : "0");
    SetDvar("csl_lobby_state", state == "closed" ? "Host left"
            : state == "running"                 ? "Game in progress"
            : state != "waiting"                 ? "Starting game..."
            : LobbyText("csl_timer_visible") == "1" ? "Time left: " + Steam_ToSafeLabel(LobbyText("csl_timer")) + "s"
            : LobbyText("csl_autostart") == "1"  ? "Waiting for players..."
                                                 : "Waiting for host...");
}

static SteamId GetLobbyOfFriend(SteamId player)
{
    const std::string text = GetFriendPresence(player, "csl_lobby");
    if (!text.empty() && text.size() <= 20 && std::all_of(text.begin(), text.end(), [](char c) { return isdigit((uint8_t)c); }))
        return strtoull(text.c_str(), nullptr, 10);
    SteamId lobby;
    return GetFriendGame(player, &lobby) == GetAppId() ? lobby : 0;
}

static std::string GetFriendStatus(const LobbyFriend &player, PersonaState state)
{
    if (!player.isOnline)
        return "Offline";
    if (player.lobby)
        return "Project Consolation";
    SteamId lobby;
    if (const uint32_t game = GetFriendGame(player.id, &lobby))
    {
        const std::string title = Steam_ToSafeLabel(GetFriendPresence(player.id, "game_name"));
        return title.empty() ? "In game (" + std::to_string(game) + ")" : title;
    }
    return state == PersonaState::Busy ? "Busy" : state == PersonaState::Away || state == PersonaState::Snooze ? "Away" : "Online";
}

static void ShowFriends()
{
    if (!IsDvarOn("csl_friends_scaleform"))
        return;
    s_friends.clear();
    if (IsLoggedOn())
    {
        for (const SteamId id : GetFriends())
        {
            const PersonaState state = GetFriendState(id);
            LobbyFriend player{ id, GetLobbyOfFriend(id), Steam_ToSafeLabel(GetName(id)), "", state != PersonaState::Offline };
            player.status = GetFriendStatus(player, state);
            s_friends.push_back(std::move(player));
        }
    }
    std::sort(s_friends.begin(), s_friends.end(), [](const LobbyFriend &a, const LobbyFriend &b) {
        return a.isOnline != b.isOnline ? a.isOnline : a.name != b.name ? a.name < b.name : a.id < b.id;
    });
    s_firstFriend = std::clamp(s_firstFriend, 0, std::max((int32_t)s_friends.size() - FRIEND_ROWS, 0));
    const LobbyFriend *selected = nullptr;
    for (const LobbyFriend &player : s_friends)
        if (player.id == s_selectedFriend)
            selected = &player;
    const bool hasNotice = base::Milliseconds() < s_friendNoticeTime;
    SetDvar("csl_friends_status", !IsLoggedOn() ? "Sign into Steam to view friends."
            : hasNotice           ? s_friendNotice
            : s_friends.empty()   ? "No Steam friends found."
                                  : std::to_string(s_friends.size()) + " Steam friends - select a friend below");
    SetDvar("csl_friends_count", std::to_string(s_friends.size()));
    SetDvar("csl_friends_first", std::to_string(s_firstFriend));
    SetDvar("csl_friends_selected", selected ? "SELECTED: " + selected->name : "SELECT A FRIEND");
    for (int32_t row = 0; row < FRIEND_ROWS; ++row)
    {
        const std::string number = std::to_string(row);
        const LobbyFriend *const player = s_firstFriend + row < (int32_t)s_friends.size() ? &s_friends[s_firstFriend + row] : nullptr;
        SetDvar("csl_friends_id" + number, player ? std::to_string(player->id) : "");
        SetDvar("csl_friends_state" + number, player ? player->status : "");
        SetDvar("csl_friends_friend" + number, player ? (player == selected ? "> " : "  ") + player->name : "");
    }
}

// ---- commands ----

static void NoticeFriend(const char *text)
{
    s_friendNotice = text;
    s_friendNoticeTime = base::Milliseconds() + 5000;
    ShowFriends();
}

// The movie of the friends calls it with "scaleform" when it opens.
static void Friends_f()
{
    if (base::Command_ArgCount() != 2 || strcmp(base::Command_Arg(1), "scaleform"))
    {
        if (IsInMatch())
            return base::PrintWarning(0, "Friends: open from a frontend/lobby, not during map loading or gameplay.\n");
        return base::Command_AddText("sf_open cslfriends\n");
    }
    SetDvar("csl_friends_scaleform", "1");
    s_firstFriend = 0;
    if (IsLoggedOn())
        for (const SteamId player : GetFriends())
            RequestFriendPresence(player);
    ShowFriends();
}

static void InviteFriend_f()
{
    if (!IsLoggedOn())
        NoticeFriend("Sign into Steam first.");
    else if (!IsFriend(s_selectedFriend))
        NoticeFriend("Select a current Steam friend first.");
    else if (!s_lobby.id || s_lobby.request != LobbyRequest::None)
        NoticeFriend("Join or create a Steam lobby before inviting friends.");
    else
        NoticeFriend(InviteToLobby(s_lobby.id, s_selectedFriend) ? "Steam invitation requested." : "Steam could not send the invitation.");
}

static void JoinFriend_f()
{
    if (!IsLoggedOn())
        return NoticeFriend("Sign into Steam first.");
    if (!IsFriend(s_selectedFriend))
        return NoticeFriend("Select a current Steam friend first.");
    if (s_lobby.id || SV_IsRunning() || s_lobby.request != LobbyRequest::None)
        return NoticeFriend("Leave your current lobby/match before joining a friend.");
    const SteamId lobby = GetLobbyOfFriend(s_selectedFriend);
    if (!lobby)
        return NoticeFriend("This friend has no joinable Steam lobby.");
    SetDvar("csl_friends_scaleform", "0");
    Join(lobby, LobbyRequest::Join);
}

static void BrowserRefresh_f()
{
    s_browserRows.clear();
    SetDvar("csl_browser_count", "0");
    SetDvar("csl_browser_revision", std::to_string(++s_browserRevision));
    if (IsReady())
        RequestList(LobbyRequest::ListBrowser);
}

static void BrowserJoin_f()
{
    const size_t row = base::Command_ArgCount() == 3 ? (size_t)strtoul(base::Command_Arg(2), nullptr, 10) : SIZE_MAX;
    if (row >= s_browserRows.size() || strtoull(base::Command_Arg(1), nullptr, 10) != s_browserRevision || !IsLobbyForBrowser(s_browserRows[row]))
        return base::PrintWarning(0, "Server Browser: stale selection; refresh and select again.\n");
    if (GetLobbyMemberCount(s_browserRows[row]) >= GetLobbyMemberLimit(s_browserRows[row]))
        return base::PrintWarning(0, "Server Browser: this lobby is full.\n");
    Join(s_browserRows[row], LobbyRequest::Join);
}

static void Status_f()
{
    if (!IsActive())
        return base::Print(0, "Steam inactive%s%s; offline play unchanged. Use steam_init.\n", s_lastError.empty() ? "" : ": ", s_lastError.c_str());
    base::Print(0, "Steam: app=%u user=%llu online=%i lobby=%llu members=%i\n", GetAppId(), GetOwnId(), IsLoggedOn(), s_lobby.id,
        GetLobbyMemberCount(s_lobby.id));
    Relay_PrintStatus();
}

static void TryStart()
{
    s_nextStartTime = base::Milliseconds() + 5000;
    // The mod's number: Spacewar, which Valve gives to all for trying things out.
    if (!GetEnvironmentVariableA("SteamAppId", nullptr, 0) && !GetEnvironmentVariableA("SteamGameId", nullptr, 0)
        && GetFileAttributesA("steam_appid.txt") == INVALID_FILE_ATTRIBUTES)
        SetEnvironmentVariableA("SteamAppId", "480");
    std::string error;
    if (Start(&error))
    {
        s_hasRelay = StartRelay();
        Relay_Start();
        SteamBoards_Start();
        s_lastError.clear();
        base::Print(0, "Steam initialized for App ID %u.\n", GetAppId());
    }
    else if (error != s_lastError)
    {
        s_lastError = error;
        base::Print(0, "Steam online services unavailable: %s. Offline and system link play are not affected.\n", error.c_str());
    }
}

static void RegisterSteamDvar(const char *name, bool value, const char *description, bool isSaved)
{
    base::DvarDef dvar;
    dvar.name = name;
    dvar.type = base::DvarType::Bool;
    dvar.reset.enabled = value;
    dvar.flags = isSaved ? 1 : 0;
    dvar.description = description;
    base::Dvar_Register(dvar);
}

void Steam_Init()
{
    RegisterSteamDvar("steam_enabled", true, "Use Steam for lobbies and friends when steam_api64.dll lies beside SUQOS.exe", true);
    RegisterSteamDvar("ui_browserShowNonDedicated", true,
        "Include player-hosted/listen servers in the browser; 0 shows dedicated servers only.", true);
    RegisterSteamDvar("csl_public_match", false, "Internal Steam public-match progression policy; not a transport flag.", false);
    RegisterSteamDvar("steam_useSteamName", true, "Use the Steam persona in lobbies and freeze it for each match.", true);
    RegisterSteamDvar("sv_autostart", false,
        "Start automatically after native minimum-player, lobby-time and countdown requirements.", true);
    RegisterSteamDvar("steam_autoLobby", true, "Automatically advertise hosted matches through Steam.", true);
    for (const char *const name : { "csl_friends_scaleform", "csl_friends_count", "csl_friends_first", "csl_browser_count", "csl_browser_available",
             "csl_browser_revision", "csl_lobby_active", "csl_roster_active", "csl_roster_count", "csl_party_count" })
        base::Dvar_SetText(name, "0");
    base::Dvar_SetText("csl_friends_status", "Sign into Steam to view friends.");
    base::Dvar_SetText("csl_friends_selected", "SELECT A FRIEND");

    base::Command_Add("steam_init", TryStart);
    base::Command_Add("steam_status", Status_f);
    base::Command_Add("steam_leaderboards_status", SteamBoards_PrintStatus);
    base::Command_Add("steam_transport_status", Relay_PrintStatus);
    base::Command_Add("steam_friends", Friends_f);
    base::Command_Add("xshowfriendslist", Friends_f); // jb_mp_s: 0x103105E0
    base::Command_Add("steam_friends_close", [] { SetDvar("csl_friends_scaleform", "0"); });
    base::Command_Add("steam_friends_refresh", ShowFriends);
    base::Command_Add("steam_friends_scroll", [] {
        s_firstFriend = base::Command_ArgCount() == 2 ? atoi(base::Command_Arg(1)) : 0;
        ShowFriends();
    });
    base::Command_Add("steam_friends_page", [] {
        s_firstFriend += base::Command_ArgCount() == 2 && !strcmp(base::Command_Arg(1), "prev") ? -FRIEND_ROWS : FRIEND_ROWS;
        ShowFriends();
    });
    base::Command_Add("steam_friend_select", [] {
        s_selectedFriend = base::Command_ArgCount() == 2 ? strtoull(base::Command_Arg(1), nullptr, 10) : 0;
        ShowFriends();
    });
    base::Command_Add("steam_friend_invite", InviteFriend_f);
    base::Command_Add("steam_friend_join", JoinFriend_f);
    base::Command_Add("steam_find_match", [] {
        if (!FindMatch())
            Party_ShowError("Steam is not available. Offline and System Link play remain available.");
    });
    base::Command_Add("steam_match_cancel", CancelFind);
    base::Command_Add("steam_match_start", [] { StartMatch(); });
    base::Command_Add("steam_match_vote", [] {
        const int32_t choice = base::Command_ArgCount() == 2 ? atoi(base::Command_Arg(1)) : 0;
        if (choice != 1 && choice != 2)
            return base::Print(0, "Usage: steam_match_vote <1|2>\n");
        if (LobbyText("csl_host_state") == "waiting")
            SetLobbyMemberData(s_lobby.id, "csl_vote", LobbyText("csl_vote_round") + ":" + std::to_string(choice - 1));
    });
    base::Command_Add("steam_lobby_create", [] {
        const bool isPublic = base::Command_ArgCount() >= 2 && !strcmp(base::Command_Arg(1), "public");
        Create(isPublic ? LobbyType::Public : LobbyType::FriendsOnly, LobbyRequest::Create);
    });
    base::Command_Add("steam_lobby_list", [] {
        if (IsReady())
            RequestList(LobbyRequest::List);
    });
    base::Command_Add("steam_lobby_join", [] {
        if (base::Command_ArgCount() != 2)
            return base::Print(0, "Usage: steam_lobby_join <decimal lobby SteamID>\n");
        Join(strtoull(base::Command_Arg(1), nullptr, 10), LobbyRequest::Join);
    });
    base::Command_Add("steam_lobby_leave", Leave);
    base::Command_Add("steam_lobby_invite", Friends_f);
    base::Command_Add("steam_overlay_invite", [] {
        if (s_lobby.id)
            ShowInviteDialog(s_lobby.id);
        else
            base::PrintWarning(0, "Steam: create or join a lobby first.\n");
    });
    base::Command_Add("steam_browser_refresh", BrowserRefresh_f);
    base::Command_Add("steam_browser_filter", [] {
        SetDvar("ui_browserShowNonDedicated", IsDvarOn("ui_browserShowNonDedicated") ? "0" : "1");
        BrowserRefresh_f();
    });
    base::Command_Add("steam_browser_join", BrowserJoin_f);
    Party_SetService({ FindMatch, CancelFind, StartMatch });
}

static void Poll()
{
    SetDvar("csl_browser_available", s_hasRelay && IsLoggedOn() ? "1" : "0");
    if (!IsLoggedOn())
    {
        Relay_SetLobby(0, 0, {});
        return;
    }
    if (IsDvarOn("steam_useSteamName") && !IsInMatch())
        SetDvar("name", Steam_ToSafeLabel(GetOwnName(), 15));
    if (s_lobby.id)
    {
        const auto setOwn = [](const char *key, const std::string &value) {
            if (GetLobbyMemberData(s_lobby.id, GetOwnId(), key) != value)
                SetLobbyMemberData(s_lobby.id, key, value);
        };
        setOwn("csl_native_identity", Relay_GetOwnIdentity());
        setOwn("csl_display_name", base::Dvar_Text("name"));
        setOwn("csl_clan", GetClanTag(GetOwnId()));
        setOwn("csl_rankxp", std::to_string(LiveStorage_GetStatByName("RANKXP")));
        Relay_SetLobby(s_lobby.id, GetLobbyOwner(s_lobby.id), GetLobbyMembers(s_lobby.id));
    }
    SetPresence("csl_lobby", s_lobby.id ? std::to_string(s_lobby.id).c_str() : nullptr);
    UpdateMatch();
    ShowRoster();
    ShowLobby();
    ShowFriends();
}

void Steam_Frame()
{
    const int32_t now = base::Milliseconds();
    if (s_isStopped || !IsDvarOn("steam_enabled"))
        return;
    if (!IsActive())
    {
        if (now >= s_nextStartTime && !base::Base_IsUnattended())
            TryStart();
        return;
    }
    RunCallbacks(OnCallback);
    SteamBoards_Frame();
    // Our own totals after each public match. (The DLL does it when the script says sendLeaderboards.)
    const bool isPublicMatch = IsDvarOn("csl_public_match") && CL_GetConnectionState() == CA_ACTIVE;
    if (s_wasPublicMatch && !isPublicMatch)
        LB_UploadPlayerStats(0);
    s_wasPublicMatch = isPublicMatch;
    if (now >= s_nextPollTime)
    {
        s_nextPollTime = now + 1000;
        Poll();
    }
}

void Steam_Shutdown()
{
    s_isStopped = true;
    if (!IsActive())
        return;
    LeaveNow();
    Relay_Stop();
    Stop();
}

} // namespace qos
