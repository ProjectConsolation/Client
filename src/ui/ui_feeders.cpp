// The lists behind list boxes and movies (feeders), the server browser, player profiles, maps and game types,
// and owner draws.

#include "ui_local.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace qos
{

inline constexpr int32_t MAX_DISPLAY_SERVERS = 128;
inline constexpr int32_t MAX_PLAYER_ROWS = 64;
inline constexpr int32_t MAX_PLAYER_PROFILES = 64;

// The feeders that are not made here belong to the party, playlist, leaderboard and unlock code.
enum UiFeeder : int32_t
{
    FEEDER_MAPS = 1,
    FEEDER_SERVERS = 2,
    FEEDER_PLAYER_LIST = 7,
    FEEDER_SERVERSTATUS = 13, // nothing in the DLL fills it
    FEEDER_LOBBY_MEMBERS_TALKING = 18,
    FEEDER_PLAYER_PROFILES = 24,
    FEEDER_PARTY_MEMBERS_TALKING = 25,
    FEEDER_PLAYLISTS = 28,
    FEEDER_GAMETYPES = 29,
    FEEDER_LEADERBOARD = 30,
};

struct ServerBrowser
{
    int32_t displayServers[MAX_DISPLAY_SERVERS];
    int32_t numDisplayServers;
    int32_t currentServer;
    int32_t numPlayersOnServers;
    int32_t serverCount;
    int32_t sortKey;
    int32_t sortDir;
    bool refreshActive;
    int32_t refreshTime;
    int32_t nextDisplayRefresh;
};
static ServerBrowser g_browser;

struct PlayerList
{
    int32_t count;
    char names[MAX_PLAYER_ROWS][32];
    int32_t clientNums[MAX_PLAYER_ROWS];
    int32_t refreshTime;
    int32_t selected;
};
static PlayerList g_players;

struct ProfileList
{
    int32_t count;
    const char *names[MAX_PLAYER_PROFILES];
    int32_t sorted[MAX_PLAYER_PROFILES];
    bool ascending;
};
static ProfileList g_profiles;

int32_t uiMapCount;
UiMapInfo uiMaps[UI_MAX_MAPS];
int32_t uiGameTypeCount;
UiGameTypeInfo uiGameTypes[UI_MAX_GAMETYPES];

// ---- Game types and maps ----

// jb_mp_s: 0x102DB6F0, 0x102DBBF0
void UI_LoadGameTypes()
{
    uiGameTypeCount = 0;
    const RawFile *list = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, "maps/mp/gametypes/_gametypes.txt");
    const char *text = list ? list->buffer : nullptr;
    char token[UI_MAX_TOKEN];
    while (text)
    {
        Com_ParseToken(&text, true, token);
        if (!text)
            break;
        if (uiGameTypeCount == UI_MAX_GAMETYPES)
        {
            UI_Printf(UI_CHANNEL_UI, "Too many game type scripts found! Only loading the first %i\n",
                UI_MAX_GAMETYPES - 1);
            break;
        }
        UiGameTypeInfo *info = &uiGameTypes[uiGameTypeCount++];
        UI_StringCopy(info->name, token, sizeof(info->name));
        UI_StringCopy(info->displayName, info->name, sizeof(info->displayName));
        const char *fileName = va_ui("maps/mp/gametypes/%s.txt", token);
        const RawFile *file = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, fileName);
        if (!file || !file->buffer)
        {
            UI_PrintError("menu file not found: %s, using default\n", fileName);
            continue;
        }
        const char *fileText = file->buffer;
        Com_ParseToken(&fileText, true, token);
        UI_StringCopy(info->displayName, token, sizeof(info->displayName));
    }
    if (!uiGameTypeCount)
        UI_Error(UI_ERR_FATAL, "\x15No game type scripts found in maps/mp/gametypes folder");
}

// jb_mp_s: 0x102CB6C0, 0x102CBA30. mp/jbmaps.arena: blocks of keys and values in braces.
void UI_UpdateArenas()
{
    uiMapCount = 0;
    const RawFile *file = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, "mp/jbmaps.arena");
    if (!file || !file->buffer)
    {
        UI_PrintError("file not found: %s\n", "mp/jbmaps.arena");
        return;
    }
    const char *text = file->buffer;
    char key[UI_MAX_TOKEN];
    char value[UI_MAX_TOKEN];
    for (;;)
    {
        Com_ParseToken(&text, true, key);
        if (!key[0])
            return;
        if (strcmp(key, "{"))
        {
            UI_Printf(UI_CHANNEL_UI, "Missing { in info file\n");
            return;
        }
        if (uiMapCount == 64) // the DLL holds 64 blocks
        {
            UI_Printf(UI_CHANNEL_UI, "Max infos exceeded\n");
            return;
        }
        UiMapInfo *map = &uiMaps[uiMapCount++];
        memset(map, 0, sizeof(*map));
        for (;;)
        {
            Com_ParseToken(&text, true, key);
            if (!key[0])
            {
                UI_Printf(UI_CHANNEL_UI, "Unexpected end of info file\n");
                break;
            }
            if (!strcmp(key, "}"))
                break;
            Com_ParseToken(&text, false, value);
            if (!value[0])
                UI_StringCopy(value, "<NULL>", sizeof(value));
            if (UI_StringEqual(key, "map"))
                UI_StringCopy(map->loadName, value, sizeof(map->loadName));
            else if (UI_StringEqual(key, "longname"))
                UI_StringCopy(map->displayName, value, sizeof(map->displayName));
        }
    }
}

// jb_mp_s: 0x102DB2B0
const char *UI_GetMapDisplayName(const char *map)
{
    for (int32_t i = 0; i < uiMapCount; ++i)
        if (UI_StringEqual(map, uiMaps[i].loadName))
            return UI_SafeTranslateString(uiMaps[i].displayName);
    return map;
}

// jb_mp_s: 0x102D95F0. The first map with whose name the text begins.
const char *UI_GetMapDisplayNameFromPartialLoadNameMatch(const char *map, int32_t *length)
{
    for (int32_t i = 0; i < uiMapCount; ++i)
    {
        *length = (int32_t)strlen(uiMaps[i].loadName);
        if (!UI_StringCompareN(map, uiMaps[i].loadName, *length))
            return uiMaps[i].displayName;
    }
    return nullptr;
}

// jb_mp_s: 0x102D9A20
const char *UI_GetGameTypeDisplayName(const char *gameType)
{
    for (int32_t i = 0; i < uiGameTypeCount; ++i)
        if (UI_StringEqual(gameType, uiGameTypes[i].name))
            return uiGameTypes[i].displayName;
    return gameType;
}

// ---- Servers ----

static int32_t NetSource()
{
    return UI_DvarInt("ui_netSource");
}

// Only the local source has servers.
static int32_t ServerCount()
{
    return NetSource() == 0 ? uii.servers.count() : 0;
}

static const UiServerInfo *GetServer(int32_t index)
{
    return NetSource() == 0 ? uii.servers.get(index) : nullptr;
}

// jb_mp_s: 0x102FFDD0. Only the letters count.
static void CleanHostName(const char *name, char (&out)[32])
{
    size_t length = 0;
    for (; *name && length < sizeof(out) - 1; ++name)
        if (isalpha((uint8_t)*name))
            out[length++] = *name;
    out[length] = 0;
}

// jb_mp_s: 0x10300110
static int32_t CompareHostNames(const char *a, const char *b)
{
    char cleanA[32];
    char cleanB[32];
    CleanHostName(a, cleanA);
    CleanHostName(b, cleanB);
    const int32_t result = UI_StringCompare(cleanA, cleanB);
    return result ? result : UI_StringCompare(a, b);
}

// jb_mp_s: 0x10300170. Equal entries are ordered by ping, game type and name, always upwards.
static int32_t CompareServers(int32_t sortKey, bool descending, int32_t indexA, int32_t indexB)
{
    const UiServerInfo *a = GetServer(indexA);
    const UiServerInfo *b = GetServer(indexB);
    if (!a || !b)
        return 0;
    int32_t result = 0;
    switch (sortKey)
    {
    case 0:
        result = CompareHostNames(a->hostName, b->hostName);
        break;
    case 1:
    {
        char mapA[256];
        UI_StringCopy(mapA, UI_GetMapDisplayName(a->mapName), sizeof(mapA));
        result = UI_StringCompare(mapA, UI_GetMapDisplayName(b->mapName));
        break;
    }
    case 2:
        result = a->clients - b->clients;
        break;
    case 3:
        result = UI_StringCompare(a->gameType, b->gameType);
        break;
    case 4:
        break;
    default:
        return 0;
    }
    if (!result)
    {
        if (sortKey != 4)
            descending = false;
        result = a->ping - b->ping;
        if (!result)
            result = UI_StringCompare(a->gameType, b->gameType);
        if (!result)
            result = CompareHostNames(a->hostName, b->hostName);
    }
    return descending ? -result : result;
}

static void SortDisplayServers()
{
    std::stable_sort(g_browser.displayServers, g_browser.displayServers + g_browser.numDisplayServers,
        [](int32_t a, int32_t b) { return CompareServers(g_browser.sortKey, g_browser.sortDir != 0, a, b) < 0; });
}

// The sorting of the last visit stays, only the first start sets it: by ping.
void UI_InitServerSort()
{
    if (g_browser.sortKey == 4)
        return;
    g_browser.sortKey = 4;
    SortDisplayServers();
}

void UI_SortServers(int32_t column)
{
    if (column == g_browser.sortKey)
        g_browser.sortDir = !g_browser.sortDir;
    g_browser.sortKey = column;
    SortDisplayServers();
}

// jb_mp_s: 0x102DB350, 0x102D90A0
static void InsertServer(int32_t server)
{
    if (g_browser.numDisplayServers >= MAX_DISPLAY_SERVERS)
        return;
    int32_t offset = 0;
    int32_t length = g_browser.numDisplayServers;
    while (length > 0)
    {
        const int32_t middle = length >> 1;
        const int32_t result = CompareServers(g_browser.sortKey, g_browser.sortDir != 0, server,
            g_browser.displayServers[offset + middle]);
        if (!result)
        {
            offset += middle;
            break;
        }
        if (result > 0)
            offset += middle;
        length -= middle;
        if (middle <= 0)
        {
            // One entry is left: before or behind it.
            if (result > 0)
                ++offset;
            break;
        }
    }
    if (g_browser.numDisplayServers && offset <= g_browser.currentServer)
        ++g_browser.currentServer;
    for (int32_t i = g_browser.numDisplayServers++; i > offset; --i)
        g_browser.displayServers[i] = g_browser.displayServers[i - 1];
    g_browser.displayServers[offset] = server;
}

static void ShowAllServers()
{
    if (NetSource() == 0)
        for (int32_t i = 0; i < MAX_DISPLAY_SERVERS; ++i)
            uii.servers.setVisible(i, true);
}

// jb_mp_s: 0x102DD670. force 0: only when it is time; 1: from the start; 2: now.
void UI_BuildServerDisplayList(UiContext *dc, int32_t force)
{
    if (!force && dc->realTime <= g_browser.nextDisplayRefresh)
        return;
    if (force == 2)
        force = 0;
    const int32_t count = ServerCount();
    if (force)
    {
        g_browser.numDisplayServers = 0;
        g_browser.numPlayersOnServers = 0;
        g_browser.serverCount = count;
        if (g_browser.currentServer >= 0)
            Menu_SetFeederSelection(dc, nullptr, FEEDER_SERVERS, 0);
        ShowAllServers();
    }
    if (NetSource() == 0 && !count)
    {
        g_browser.numDisplayServers = 0;
        g_browser.numPlayersOnServers = 0;
        g_browser.serverCount = count;
        g_browser.nextDisplayRefresh = dc->realTime + 500;
        return;
    }
    SortDisplayServers();
    for (int32_t i = 0; i < count && i < MAX_DISPLAY_SERVERS; ++i)
    {
        const UiServerInfo *server = GetServer(i);
        if (!server || !uii.servers.isVisible(i) || server->ping <= 0)
            continue;
        g_browser.numPlayersOnServers += server->clients;
        if (UI_StringCompareN(server->address, "000.000.000.000", 15))
            InsertServer(i);
        uii.servers.setVisible(i, false); // it is in the list now
    }
    g_browser.refreshTime = dc->realTime;
}

// jb_mp_s: 0x102DD970
static void UpdateDisplayServers()
{
    const int32_t count = ServerCount();
    if (g_browser.serverCount == count)
        return;
    g_browser.serverCount = count;
    if (g_browser.numDisplayServers)
    {
        g_browser.currentServer = 0;
        UI_BuildServerDisplayList(&uiContext, 1);
    }
}

// jb_mp_s: 0x102DAA90
static void StopServerRefresh()
{
    if (!g_browser.refreshActive)
        return;
    g_browser.refreshActive = false;
    UI_Printf(UI_CHANNEL_UI, "%d servers listed in browser with %d players.\n", g_browser.numDisplayServers,
        g_browser.numPlayersOnServers);
    const int32_t hidden = ServerCount() - g_browser.numDisplayServers;
    if (hidden > 0)
        UI_Printf(UI_CHANNEL_UI, "%d servers not listed (filtered out by game browser settings)\n", hidden);
}

// jb_mp_s: 0x102DDAB0
void UI_DoServerRefresh(UiContext *dc)
{
    if (!g_browser.refreshActive)
        return;
    const bool waiting = NetSource() == 0 && ServerCount() == 0;
    if (dc->realTime < g_browser.refreshTime && waiting)
        return;
    UpdateDisplayServers();
    if (!waiting)
    {
        UI_BuildServerDisplayList(dc, 2);
        StopServerRefresh();
    }
    UI_BuildServerDisplayList(dc, 0);
}

// jb_mp_s: 0x102DF530. full: ask the network; else only the pings are measured again.
void UI_StartServerRefresh(int32_t localClientNum, bool full)
{
    static const char *const months[12] = { "EXE_MONTH_ABV_JANUARY", "EXE_MONTH_ABV_FEBRUARY", "EXE_MONTH_ABV_MARCH",
        "EXE_MONTH_ABV_APRIL", "EXE_MONTH_ABV_MAY", "EXE_MONTH_ABV_JUN", "EXE_MONTH_ABV_JULY",
        "EXE_MONTH_ABV_AUGUST", "EXE_MONTH_ABV_SEPTEMBER", "EXE_MONTH_ABV_OCTOBER", "EXE_MONTH_ABV_NOVEMBER",
        "EXE_MONTH_ABV_DECEMBER" };
    const int32_t source = NetSource();
    const time_t now = time(nullptr);
    tm local{};
    localtime_s(&local, &now);
    uii.dvar.set(va_ui("ui_lastServerRefresh_%i", source),
        va_ui("%s %i, %i   %i:%02i", UI_SafeTranslateString(months[local.tm_mon]), local.tm_mday,
            local.tm_year + 1900, local.tm_hour, local.tm_min));

    const int32_t realTime = uiContext.realTime;
    g_browser.refreshActive = true;
    if (!full)
    {
        if (source == 0)
            uii.servers.resetPings();
        g_browser.refreshTime = realTime + 1000;
        return;
    }
    g_browser.nextDisplayRefresh = realTime + 1000;
    g_browser.numDisplayServers = 0;
    g_browser.numPlayersOnServers = 0;
    g_browser.serverCount = ServerCount();
    ShowAllServers();
    if (source == 0)
    {
        uii.servers.resetPings();
        uii.sys.executeNow(localClientNum, uii.client.controllerIndex(localClientNum), "localservers\n");
        g_browser.refreshTime = realTime + 1000;
    }
    else
    {
        g_browser.refreshTime = realTime + 5000;
    }
}

void UI_RunServerScript_Join(int32_t localClientNum)
{
    uii.dvar.set("cg_thirdPerson", "0");
    UpdateDisplayServers();
    if (g_browser.currentServer < 0 || g_browser.currentServer >= g_browser.numDisplayServers)
        return;
    const UiServerInfo *server = GetServer(g_browser.displayServers[g_browser.currentServer]);
    uii.sys.addCommand(localClientNum, va_ui("connect %s\n", server ? server->address : ""));
}

// ---- Players of the server ----

// jb_mp_s: 0x102D9B60
void UI_BuildPlayerList()
{
    g_players.count = 0;
    for (int32_t &clientNum : g_players.clientNums)
        clientNum = -1;
    const int32_t maxClients = uii.client.maxClients();
    for (int32_t i = 0; i < maxClients && g_players.count < MAX_PLAYER_ROWS; ++i)
    {
        char name[38];
        if (!uii.client.isServerListPlayer(i, name, sizeof(name)))
            continue;
        char *out = g_players.names[g_players.count];
        size_t length = 0;
        // I_CleanStr (0x10273550): no colours, only printable ASCII characters
        for (int32_t c = 0; name[c] && c < (int32_t)sizeof(g_players.names[0]) - 1; ++c)
        {
            if (name[c] == '^' && name[c + 1] >= '0' && name[c + 1] <= '9'
                && c + 1 < (int32_t)sizeof(g_players.names[0]) - 1)
                ++c;
            else if (name[c] >= ' ' && name[c] <= '~')
                out[length++] = name[c];
        }
        out[length] = 0;
        g_players.clientNums[g_players.count++] = i;
    }
}

void UI_RunServerScript_Vote(int32_t localClientNum, const char *vote)
{
    if (g_players.selected >= 0 && g_players.selected < g_players.count)
        uii.sys.addCommand(localClientNum, va_ui("callvote %s \"%s\"\n", vote, g_players.names[g_players.selected]));
}

// ---- Player profiles ----

// jb_mp_s: 0x102D9980
static int32_t FindProfile(const char *name)
{
    for (int32_t i = 0; i < g_profiles.count; ++i)
        if (UI_StringEqual(name, g_profiles.names[g_profiles.sorted[i]]))
            return i;
    return -1;
}

// jb_mp_s: 0x102DD9C0
static void SelectProfile(int32_t index)
{
    for (int32_t i = uiContext.openMenuCount - 1; i >= 0 && i < uiContext.openMenuCount; --i)
        if (Window_IsVisible(uiContext.localClientNum, &uiContext.menuStack[i]->window))
            Menu_SetFeederSelection(&uiContext, uiContext.menuStack[i], FEEDER_PLAYER_PROFILES, index);
}

// jb_mp_s: 0x102DEDC0
void PlayerProfile_Sort(int32_t selected)
{
    if (!g_profiles.count)
        return;
    for (int32_t i = 0; i < g_profiles.count; ++i)
        g_profiles.sorted[i] = i;
    std::stable_sort(g_profiles.sorted, g_profiles.sorted + g_profiles.count, [](int32_t a, int32_t b) {
        const int32_t result = UI_StringCompare(g_profiles.names[a], g_profiles.names[b]);
        return g_profiles.ascending ? result < 0 : result > 0;
    });
    SelectProfile(selected);
}

void PlayerProfile_ToggleSort()
{
    g_profiles.ascending = !g_profiles.ascending;
    PlayerProfile_Sort(0);
}

// jb_mp_s: 0x102DF2E0
void PlayerProfile_AddAll()
{
    g_profiles.ascending = true;
    g_profiles.count = uii.sys.listProfiles(g_profiles.names, MAX_PLAYER_PROFILES);
    PlayerProfile_Sort(0);
    UI_DvarSetInt("ui_playerProfileCount", g_profiles.count);
}

// jb_mp_s: 0x102DED90
void PlayerProfile_SelectActive()
{
    const int32_t index = FindProfile(uii.dvar.getString("com_playerProfile"));
    if (index >= 0 && index < g_profiles.count)
        SelectProfile(index);
}

// jb_mp_s: 0x102DF170
void PlayerProfile_Create()
{
    char name[32];
    UI_StringCopy(name, uii.dvar.getString("ui_playerProfileNameNew"), sizeof(name));
    if (!name[0])
        return;
    uii.dvar.set("ui_playerProfileNameNew", "");
    if (g_profiles.count == MAX_PLAYER_PROFILES)
    {
        Menus_OpenByName(&uiContext, "profile_create_too_many_popmenu");
        return;
    }
    for (int32_t i = 0; i < g_profiles.count; ++i)
    {
        if (UI_StringEqual(name, g_profiles.names[i]))
        {
            Menus_OpenByName(&uiContext, "profile_exists_popmenu");
            return;
        }
    }
    if (!uii.sys.createProfile(name))
    {
        Menus_OpenByName(&uiContext, "profile_create_fail_popmenu");
        return;
    }
    // The DLL keeps names for good (String_Alloc, 0x102CC680), so does this.
    static char pool[MAX_PLAYER_PROFILES * 4][32];
    static uint32_t poolIndex;
    char *kept = pool[poolIndex++ % (sizeof(pool) / sizeof(pool[0]))];
    UI_StringCopy(kept, name, sizeof(pool[0]));
    g_profiles.names[g_profiles.count++] = kept;
    PlayerProfile_Sort(0);
    UI_DvarSetInt("ui_playerProfileCount", g_profiles.count);
    SelectProfile(FindProfile(name));
}

// jb_mp_s: 0x102DF0C0
void PlayerProfile_Delete()
{
    if (!g_profiles.count)
        return;
    char name[256];
    UI_StringCopy(name, uii.dvar.getString("ui_playerProfileSelected"), sizeof(name));
    int32_t row = FindProfile(name);
    if (row < 0 || !uii.sys.deleteProfile(name))
    {
        Menus_OpenByName(&uiContext, "profile_delete_fail_popmenu");
        return;
    }
    const int32_t index = g_profiles.sorted[row];
    --g_profiles.count;
    if (g_profiles.count)
    {
        g_profiles.names[index] = g_profiles.names[g_profiles.count];
        if (row == g_profiles.count)
            --row;
        PlayerProfile_Sort(row);
    }
    else
    {
        uii.dvar.set("ui_playerProfileSelected", "");
    }
    UI_DvarSetInt("ui_playerProfileCount", g_profiles.count);
}

// jb_mp_s: 0x102DFD00
void PlayerProfile_Load(int32_t localClientNum)
{
    const char *name = uii.dvar.getString("ui_playerProfileSelected");
    if (*name)
        uii.sys.loadProfile(localClientNum, name);
}

// ---- Feeders ----

static bool IsPartyFeeder(int32_t feeder)
{
    switch (feeder)
    {
    case 18: // lobby: names
    case 19: // lobby: talking
    case 22: // local players
    case 23:
    case 25: // private party: names
    case 26: // private party: talking
    case 27:
    case 28: // playlists
    case 30: // leaderboard
    case 32: // own team: names
    case 33:
    case 34: // other team: names
    case 35:
    case 36:
    case 37:
    case 38:
    case 39: // friends, always empty
    case 48:
    case 49:
    case 50:
    case 51:
        return true;
    default:
        return feeder >= 52 && feeder <= 63; // items to unlock and buy
    }
}

bool UI_IsKnownFeeder(float feeder)
{
    const int32_t number = (int32_t)feeder;
    if ((float)number != feeder)
        return false;
    switch (number)
    {
    case FEEDER_MAPS:
    case FEEDER_SERVERS:
    case FEEDER_PLAYER_LIST:
    case FEEDER_SERVERSTATUS:
    case FEEDER_PLAYER_PROFILES:
    case FEEDER_GAMETYPES:
        return true;
    default:
        return IsPartyFeeder(number);
    }
}

// jb_mp_s: 0x102DE840. Of the game's own game types the last one is not shown.
static int32_t GameTypeRowCount()
{
    const int32_t playlistTypes = uii.party.playlistGameTypeCount();
    return playlistTypes ? playlistTypes : uiGameTypeCount - 1;
}

int32_t UI_FeederCount(int32_t localClientNum, float feeder)
{
    if (!UI_IsKnownFeeder(feeder))
        return 0;
    switch ((int32_t)feeder)
    {
    case FEEDER_MAPS:
        return uiMapCount;
    case FEEDER_SERVERS:
        UpdateDisplayServers();
        return g_browser.numDisplayServers;
    case FEEDER_PLAYER_LIST:
        if (uiContext.realTime > g_players.refreshTime)
        {
            g_players.refreshTime = uiContext.realTime + 3000;
            UI_BuildPlayerList();
        }
        return g_players.count;
    case FEEDER_SERVERSTATUS:
        return 0;
    case FEEDER_PLAYER_PROFILES:
        return g_profiles.count;
    case FEEDER_GAMETYPES:
        return GameTypeRowCount();
    default:
        return uii.party.feederCount(localClientNum, (int32_t)feeder);
    }
}

static const char *ServerItemText(int32_t index, int32_t column)
{
    // The DLL reads a server again only for another column or after 5 seconds. A movie or list box asks for the
    // columns in turn, so each row gets its own server.
    static UiServerInfo server;
    static int32_t lastColumn = -1;
    static int32_t lastTime;
    static char text[38];
    UpdateDisplayServers();
    if (index < 0 || index >= g_browser.numDisplayServers)
        return "";
    if (lastColumn != column || lastTime > uiContext.realTime + 5000)
    {
        const UiServerInfo *current = GetServer(g_browser.displayServers[index]);
        server = current ? *current : UiServerInfo{};
        lastColumn = column;
        lastTime = uiContext.realTime;
    }
    switch (column)
    {
    case 0:
        UI_StringCopy(text, server.hostName, sizeof(text));
        return server.ping > 0 ? text : ""; // the DLL asks for a key "addr" that no server has
    case 1:
        return UI_GetMapDisplayName(server.mapName);
    case 2:
        UI_StringCopy(text, va_ui("%i (%i)", server.clients, server.maxClients), sizeof(text));
        return text;
    case 3:
        return server.gameType[0] ? UI_SafeTranslateString(UI_GetGameTypeDisplayName(server.gameType)) : "?";
    case 4:
        return server.ping > 0 ? va_ui("%i", server.ping) : "...";
    default:
        return "";
    }
}

// jb_mp_s: 0x102DDB10
const char *UI_FeederItemText(int32_t localClientNum, itemDef_s *item, float feeder, int32_t index, int32_t column,
    Material **handle)
{
    *handle = nullptr;
    if (!UI_IsKnownFeeder(feeder))
        return "";
    const bool valid = index >= 0;
    switch ((int32_t)feeder)
    {
    case FEEDER_MAPS:
        if (valid && index < uiMapCount && column == 0)
            return UI_SafeTranslateString(uiMaps[index].displayName);
        return valid && index < uiMapCount && column == 1 ? uiMaps[index].loadName : "";
    case FEEDER_SERVERS:
        return ServerItemText(index, column);
    case FEEDER_PLAYER_LIST:
        return valid && index < g_players.count ? g_players.names[index] : "";
    case FEEDER_SERVERSTATUS:
        return "";
    case FEEDER_PLAYER_PROFILES:
        return valid && index < g_profiles.count ? g_profiles.names[g_profiles.sorted[index]] : "";
    case FEEDER_GAMETYPES:
        if (!valid || index >= GameTypeRowCount() || column > 1)
            return "";
        if (uii.party.playlistGameTypeCount())
        {
            const char *name = "";
            const char *displayName = "";
            uii.party.playlistGameType(index, &name, &displayName);
            return column ? name : displayName;
        }
        return column ? uiGameTypes[index].name : UI_SafeTranslateString(uiGameTypes[index].displayName);
    default:
        return uii.party.feederText(localClientNum, item, (int32_t)feeder, index, column, handle);
    }
}

// jb_mp_s: 0x102DB920
void UI_FeederItemColor(int32_t localClientNum, const itemDef_s *item, float feeder, int32_t index, float *color)
{
    const listBoxDef_s *listBox = Item_GetListBoxDef(item);
    const int32_t number = (int32_t)feeder;
    if ((number == 18 || number == 25 || number == 32 || number == 34)
        && uii.party.feederIsSelf(localClientNum, number, index))
        UI_DvarColor("ui_playerPartyColor", color);
    else if (number == FEEDER_PLAYLISTS && listBox && !uii.party.canUsePlaylist(localClientNum, false))
        memcpy(color, listBox->disableColor, sizeof(float) * 4);
    else
        memcpy(color, item->window.foreColor, sizeof(float) * 4);
}

// jb_mp_s: 0x102DC860
void UI_FeederSelection(int32_t localClientNum, float feeder, int32_t index)
{
    if (!UI_IsKnownFeeder(feeder))
        return;
    switch ((int32_t)feeder)
    {
    case FEEDER_MAPS:
        if (index < 0 || index >= uiMapCount)
            break;
        uii.dvar.set("ui_mapname", uiMaps[index].loadName);
        uii.dvar.set("ui_mapname_text", uiMaps[index].displayName);
        break;
    case FEEDER_SERVERS:
        if (g_browser.numDisplayServers > 0)
            g_browser.currentServer = index;
        break;
    case FEEDER_PLAYER_LIST:
        g_players.selected = index;
        break;
    case FEEDER_SERVERSTATUS:
        break;
    case FEEDER_PLAYER_PROFILES:
        if (index >= 0 && index < g_profiles.count)
            uii.dvar.set("ui_playerProfileSelected", g_profiles.names[g_profiles.sorted[index]]);
        break;
    case FEEDER_GAMETYPES:
    {
        if (index < 0 || index >= GameTypeRowCount())
            break;
        const char *name = uiGameTypes[index].name;
        const char *displayName;
        if (uii.party.playlistGameTypeCount())
            uii.party.playlistGameType(index, &name, &displayName);
        else
            displayName = UI_SafeTranslateString(uiGameTypes[index].displayName);
        uii.dvar.set("ui_gametype", name);
        uii.dvar.set("ui_gametype_text", displayName);
        uii.dvar.set("ui_custommodeName", "");
        break;
    }
    default:
        uii.party.feederSelection(localClientNum, (int32_t)feeder, index);
        break;
    }
}

// jb_mp_s: 0x102DEE10. Keeps the selection on the server that was chosen while the list grows.
static void OverrideServerCursor(int32_t client, itemDef_s *item)
{
    listBoxDef_s *listBox = Item_GetListBoxDef(item);
    if (!listBox)
        return;
    int32_t *cursorPos = &item->cursorPos[client];
    int32_t *startPos = &listBox->startPos[client];
    int32_t *endPos = &listBox->endPos[client];
    if (!*endPos)
    {
        *cursorPos = -1;
        return;
    }
    if (*cursorPos < *startPos)
        *cursorPos = *startPos;
    if (*cursorPos >= *endPos)
        *cursorPos = *endPos - 1;
    if (g_browser.currentServer >= g_browser.numDisplayServers)
        g_browser.currentServer = g_browser.numDisplayServers > 1 ? g_browser.numDisplayServers - 1 : 0;
    if (g_browser.currentServer < 0 || *cursorPos < *startPos || *cursorPos > *endPos)
        return;
    const int32_t delta = g_browser.currentServer - *cursorPos;
    const int32_t maxScroll = Item_ListBox_MaxScroll(client, item);
    int32_t start = *startPos + delta;
    if (start >= maxScroll)
        start = maxScroll;
    *endPos += delta;
    *startPos = start <= 0 ? 0 : start;
    *cursorPos = g_browser.currentServer;
}

void UI_OverrideCursorPos(int32_t localClientNum, itemDef_s *item)
{
    if (!UI_IsKnownFeeder(item->special))
        return;
    const int32_t feeder = (int32_t)item->special;
    if (feeder == FEEDER_SERVERS)
    {
        OverrideServerCursor(localClientNum, item);
    }
    else if (feeder == FEEDER_GAMETYPES)
    {
        const int32_t count = uii.party.playlistGameTypeCount();
        if (!count)
            item->cursorPos[localClientNum] = 0; // so in the DLL: the rows of the game itself are not counted here
        else if (item->cursorPos[localClientNum] >= count)
            item->cursorPos[localClientNum] = count - 1;
    }
    else if (IsPartyFeeder(feeder))
    {
        uii.party.clampCursor(localClientNum, item);
    }
}

// ---- Feeders of the movies ----

// jb_mp_s: 0x102D42B0. A leaderboard always sends six values.
static void SendLeaderboardRow(int32_t client, itemDef_s *item, void *movie, float feeder, int32_t row)
{
    const int32_t type = uii.party.leaderboardType();
    if (type < 0 || type > 3)
        return;
    static const int32_t columns[6] = { 0, 3, 4, 5, 6, 7 };
    const int32_t used = type == 2 ? 4 : type == 3 ? 5 : 6;
    for (int32_t i = 0; i < 6; ++i)
    {
        Material *handle;
        const char *text = i < used ? UI_FeederItemText(client, item, feeder, row, columns[i], &handle) : "";
        uii.movie.addFeederItem(movie, feeder, text ? text : "", i == 1);
    }
}

// jb_mp_s: 0x102D4970. count 0: all rows.
void UI_SendFeederToMovie(UiContext *dc, void *movie, float feeder, int32_t start, int32_t count)
{
    const int32_t client = dc->localClientNum;
    const int32_t total = UI_FeederCount(client, feeder);
    const int32_t end = count > 0 ? start + count : total;
    if (!UI_IsKnownFeeder(feeder))
        UI_Report(UI_REPORT_FEEDER, "%g", feeder);
    itemDef_s item{}; // the DLL gives an unset one
    const auto send = [&](int32_t row, int32_t column, bool wide) {
        Material *handle;
        const char *text = UI_FeederItemText(client, &item, feeder, row, column, &handle);
        uii.movie.addFeederItem(movie, feeder, text ? text : "", wide);
    };
    uii.movie.beginFeederData(movie, feeder, total);
    for (int32_t row = start; row < total && row < end; ++row)
    {
        const int32_t number = (int32_t)feeder;
        if (number == FEEDER_LEADERBOARD)
        {
            SendLeaderboardRow(client, &item, movie, feeder, row);
            continue;
        }
        send(row, 0, true);
        switch (number)
        {
        case FEEDER_MAPS:
        case FEEDER_GAMETYPES:
            send(row, 1, true);
            break;
        case FEEDER_SERVERS:
            send(row, 1, true);
            send(row, 2, false);
            send(row, 3, true);
            break;
        case FEEDER_LOBBY_MEMBERS_TALKING:
        case FEEDER_PARTY_MEMBERS_TALKING:
            if (const char *state = uii.party.feederTalkState(client, number, row))
                uii.movie.addFeederItem(movie, feeder, state, false);
            break;
        case 52:
        case 53:
        case 54:
        case 55:
        case 63:
            send(row, 1, false);
            send(row, 2, false);
            break;
        case 56:
        case 57:
        case 58:
        case 59:
        case 60:
        case 61:
        case 62:
            send(row, 1, true);
            send(row, 2, false);
            send(row, 3, false);
            break;
        default:
            break;
        }
    }
    uii.movie.endFeederData(movie, feeder);
}

// ---- Owner draws ----

enum UiOwnerDraw : int32_t
{
    CG_OWNERDRAW_FIRST = 5, // to 179: drawn by the client game
    CG_OWNERDRAW_LAST = 179,
    UI_SERVERREFRESHDATE = 247,
    UI_KEYBINDSTATUS = 250,
    UI_LOCALTALKING = 266,
    UI_TALKER1 = 267, // to 270
    UI_PARTYSTATUS = 271,
    UI_LOGGEDINUSER = 272,
    UI_RESERVEDSLOTS = 273,
    UI_PLAYLISTNAME = 274,
    UI_PLAYLISTDESCRIPTION = 275,
    UI_USERNAME = 276,
};

bool UI_IsKnownOwnerDraw(int32_t ownerDraw)
{
    return !ownerDraw || (ownerDraw >= CG_OWNERDRAW_FIRST && ownerDraw <= CG_OWNERDRAW_LAST)
        || ownerDraw == UI_SERVERREFRESHDATE || ownerDraw == UI_KEYBINDSTATUS
        || (ownerDraw >= UI_LOCALTALKING && ownerDraw <= UI_USERNAME);
}

static const char *KeyBindStatusText()
{
    return UI_SafeTranslateString(Display_KeyBindPending() ? "EXE_KEYWAIT" : "EXE_KEYCHANGE");
}

static const char *LastRefreshText()
{
    return uii.dvar.getString(va_ui("ui_lastServerRefresh_%i", NetSource()));
}

// jb_mp_s: 0x102DB210
int32_t UI_OwnerDrawWidth(int32_t ownerDraw, Font_s *font, float scale)
{
    if (ownerDraw == UI_SERVERREFRESHDATE)
        return UI_TextWidth(LastRefreshText(), 0, font, scale);
    if (ownerDraw == UI_KEYBINDSTATUS)
        return UI_TextWidth(KeyBindStatusText(), 0, font, scale);
    return 0;
}

static void DrawOwnerText(int32_t client, const rectDef_s &rect, float x, const char *text, Font_s *font, float scale,
    const float *color, int32_t textStyle)
{
    UI_DrawText(&scrPlaceView[client], text, INT32_MAX, font, x, rect.y, rect.horzAlign, rect.vertAlign, scale, color,
        textStyle);
}

// jb_mp_s: 0x102DAF60
static void DrawServerRefreshDate(int32_t client, const rectDef_s &rect, Font_s *font, float scale,
    const float *color, int32_t textStyle)
{
    if (!g_browser.refreshActive)
    {
        char date[64];
        UI_StringCopy(date, LastRefreshText(), sizeof(date));
        DrawOwnerText(client, rect, rect.x,
            UI_ReplaceConversionString(UI_SafeTranslateString("EXE_REFRESHTIME"), date), font, scale, color,
            textStyle);
        return;
    }
    float lowLight[4];
    for (int32_t i = 0; i < 4; ++i)
        lowLight[i] = color[i] * 0.8f;
    float pulse[4];
    LerpColor(color, lowLight, pulse, sinf((float)(uiContext.realTime / 75)) * 0.5f + 0.5f);
    DrawOwnerText(client, rect, rect.x,
        UI_ReplaceConversionInt(UI_SafeTranslateString("EXE_GETTINGINFOFORSERVERS"), ServerCount()), font, scale,
        pulse, textStyle);
}

// jb_mp_s: 0x102DC230
void UI_OwnerDraw(int32_t localClientNum, const rectDef_s &itemRect, float textX, float textY, int32_t ownerDraw,
    int32_t align, Font_s *font, float scale, const float *color, Material *material, int32_t textStyle,
    int32_t textAlignMode, const rectDef_s &parentRect)
{
    if (uii.client.isIngame())
        uii.client.ownerDraw(localClientNum, itemRect, textX, textY, ownerDraw, align, font, scale, color, material,
            textStyle, textAlignMode, parentRect);
    if (!UI_IsKnownOwnerDraw(ownerDraw))
        UI_Report(UI_REPORT_OWNERDRAW, "%i", ownerDraw);
    rectDef_s rect = itemRect;
    rect.x += textX;
    rect.y += textY;
    switch (ownerDraw)
    {
    case UI_SERVERREFRESHDATE:
        DrawServerRefreshDate(localClientNum, rect, font, scale, color, textStyle);
        break;
    case UI_KEYBINDSTATUS: // 0x102DAF00
        DrawOwnerText(localClientNum, rect, rect.x, KeyBindStatusText(), font, scale, color, textStyle);
        break;
    case UI_RESERVEDSLOTS: // 0x102DA740
        DrawOwnerText(localClientNum, rect, rect.w + rect.x + 2.0f, va_ui("%i", uii.party.maxPlayers() - 1), font,
            scale, color, textStyle);
        break;
    default:
        if (ownerDraw >= UI_LOCALTALKING && ownerDraw <= UI_USERNAME)
            uii.party.ownerDraw(localClientNum, ownerDraw, rect, font, scale, color, textStyle, textAlignMode);
        break;
    }
}

} // namespace qos
