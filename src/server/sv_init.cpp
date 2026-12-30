// Server start, map change and restart, configstrings, shutdown (sv_init_mp.cpp).

#include "net_session.h"
#include "sv_local.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

std::unique_ptr<serverStatic_t> svs;
server_t sv;
bool sv_gameInitialized;
int32_t sv_serverId_value;
SVGame sv_game;
SVWorld sv_world;
SVEngine sv_engine;

static NetDvar sv_running = NetDvarBool("sv_running", false, NET_DVAR_ROM, "Server is running");

// jb_mp_s: 0x102F72B0
NetDvar g_gametype =
    NetDvarString("g_gametype", "dm", NET_DVAR_SERVERINFO | NET_DVAR_LATCH, "Current game type");
static NetDvar sv_keywords = NetDvarString("sv_keywords", "", NET_DVAR_SERVERINFO, "Server keywords");
static NetDvar sv_protocol =
    NetDvarInt("protocol", "47", 47, 48, NET_DVAR_SERVERINFO | NET_DVAR_ROM, "Protocol version");
NetDvar sv_mapname = NetDvarString("mapname", "", NET_DVAR_SERVERINFO | NET_DVAR_ROM, "Current map name");
NetDvar sv_mapcrc = NetDvarInt("mapcrc", "0", NET_DVAR_INT_MIN, NET_DVAR_INT_MAX, NET_DVAR_SYSTEMINFO | NET_DVAR_ROM,
    "crc of the map file");
NetDvar sv_privateClients = NetDvarInt("sv_privateClients", "1", 1, 12, NET_DVAR_SERVERINFO,
    "Maximum number of private clients allowed on the server");
NetDvar sv_maxclients = NetDvarInt("sv_maxclients", "12", 1, MAX_CLIENTS, NET_DVAR_SERVERINFO | NET_DVAR_SAVED | NET_DVAR_LATCH,
    "Maximum number of clients on the server");
NetDvar sv_privateClientsForClients = NetDvarInt("sv_privateClientsForClients", "0", 0, 12, NET_DVAR_SERVERINFO,
    "The # of private clients (we send this to clients)");
NetDvar sv_maxHappyPingTime = NetDvarInt("sv_maxHappyPingTime", "400", 0, 999, 0,
    "Max ping that a player can have that we consider acceptable when calculating if the server is swamped");
NetDvar sv_endGameIfISuck =
    NetDvarBool("sv_endGameIfISuck", true, 0, "End the match if most of the players are lagged out");
NetDvar sv_hostname = NetDvarString("sv_hostname", "JBHost", NET_DVAR_SERVERINFO, "Host name of the server");
static NetDvar sv_clientSideBullets = NetDvarBool("sv_clientSideBullets", true, NET_DVAR_SYSTEMINFO,
    "If true, clients will synthesize tracers and bullet impacts");
NetDvar sv_maxRate = NetDvarInt("sv_maxRate", "0", 0, 25000, 0, "Maximum bit rate");
NetDvar sv_minPing = NetDvarInt("sv_minPing", "0", 0, 999, 0, "Minimum ping allowed on the server");
NetDvar sv_maxPing = NetDvarInt("sv_maxPing", "0", 0, 999, 0, "Maximum ping allowed on the server");
NetDvar sv_floodProtect = NetDvarBool("sv_floodProtect", true, 0,
    "Prevent malicious lagging by flooding the server with commands");
NetDvar sv_showCommands = NetDvarBool("sv_showCommands", false, 0, "Print client commands in the log file");
NetDvar sv_disableClientConsole = NetDvarBool("sv_disableClientConsole", false, NET_DVAR_SERVERINFO,
    "Disallow remote clients from accessing the console");
NetDvar sv_cheats =
    NetDvarBool("sv_cheats", true, NET_DVAR_SYSTEMINFO | NET_DVAR_INIT, "Enable cheats on the server");
NetDvar sv_serverid = NetDvarInt("sv_serverid", "0", NET_DVAR_INT_MIN, NET_DVAR_INT_MAX,
    NET_DVAR_SYSTEMINFO | NET_DVAR_ROM, "Server identification");
NetDvar sv_fps = NetDvarInt("sv_fps", "10", 10, 1000, 0, "Server frames per second");
NetDvar sv_timeout = NetDvarInt("sv_timeout", "240", 0, 1800, 0, "seconds without any message");
NetDvar sv_connectTimeout = NetDvarInt("sv_connectTimeout", "45", 0, 1800, 0,
    "seconds without any message when a client is loading");
NetDvar sv_zombietime = NetDvarInt("sv_zombietime", "2", 0, 1800, 0, "seconds to sync messages after disconnect");
NetDvar sv_reconnectlimit =
    NetDvarInt("sv_reconnectlimit", "3", 0, 1800, 0, "minimum seconds between connect messages");
NetDvar sv_padPackets = NetDvarInt("sv_padPackets", "0", 0, NET_DVAR_INT_MAX, 0, "add nop bytes to messages");
static NetDvar sv_allowedClan1 = NetDvarString("sv_allowedClan1", "", 0, "Allow this clan to join the server");
static NetDvar sv_allowedClan2 = NetDvarString("sv_allowedClan2", "", 0, "Allow this clan to join the server");
NetDvar sv_packet_info = NetDvarBool("sv_packet_info", false, 0, "Enable packet info debugging information");
NetDvar sv_showAverageBPS =
    NetDvarBool("sv_showAverageBPS", false, 0, "Show average bytes per second for net debugging");
static NetDvar sv_kickBanTime = NetDvarFloat("sv_kickBanTime", "300", 0, 3600, 0,
    "Time in seconds for a player to be banned from the server after being kicked");
NetDvar sv_botsPressAttackBtn =
    NetDvarBool("sv_botsPressAttackBtn", true, 0, "Allow testclients to press attack button");
static NetDvar sv_mapRotation = NetDvarString("sv_mapRotation", "", 0, "List of maps for the server to play");
static NetDvar sv_mapRotationCurrent =
    NetDvarString("sv_mapRotationCurrent", "", 0, "Current map in the map rotation");
NetDvar sv_debugRate = NetDvarBool("sv_debugRate", false, 0, "Enable snapshot rate debugging info");
NetDvar sv_debugReliableCmds =
    NetDvarBool("sv_debugReliableCmds", false, 0, "Enable debugging information for 'reliable' commands");
static NetDvar sv_drawBulletTrace =
    NetDvarInt("sv_drawBulletTrace", "0", 0, 1000, 0, "Draw bullet traces for this number of frames.");
NetDvar nextmap = NetDvarString("nextmap", "", 0, "Next map to play");
static NetDvar sv_smp = NetDvarBool("sv_smp", true, NET_DVAR_CHEAT, "Enable server multithreading");
static NetDvar sv_network_fps = NetDvarInt("sv_network_fps", "100", 20, 200, NET_DVAR_CHEAT,
    "Number of times per second the server checks for net messages");
NetDvar sv_clientArchive = NetDvarBool("sv_clientArchive", true, 0,
    "Have the clients archive data to save bandwidth on the server");

template <typename Table> static Table CheckedTable(const Table &table, const char *name)
{
    static_assert(sizeof(Table) % sizeof(void *) == 0);
    const void *functions[sizeof(Table) / sizeof(void *)];
    memcpy(functions, &table, sizeof(table));
    for (const void *function : functions)
    {
        if (!function)
            Net_Error(NET_ERR_FATAL, "%s: a function is missing", name);
    }
    return table;
}

void SV_SetGame(const SVGame &game)
{
    sv_game = CheckedTable(game, "SV_SetGame");
}

void SV_SetWorld(const SVWorld &world)
{
    sv_world = CheckedTable(world, "SV_SetWorld");
}

void SV_SetEngine(const SVEngine &engine)
{
    sv_engine = CheckedTable(engine, "SV_SetEngine");
}

bool SV_DvarBool(const char *name)
{
    return SV_DvarInt(name) != 0;
}

int32_t SV_DvarInt(const char *name)
{
    return atoi(net_host.dvarString(name));
}

bool SV_IsRunning()
{
    return sv_running.Enabled();
}

// jb_mp_s: 0x102F72B0
void SV_Init()
{
    SV_AddOperatorCommands();
    for (NetDvar *dvar : {&sv_running, &g_gametype, &sv_keywords, &sv_protocol, &sv_mapname, &sv_mapcrc,
             &sv_privateClients, &sv_maxclients, &sv_privateClientsForClients, &sv_maxHappyPingTime,
             &sv_endGameIfISuck, &sv_hostname, &sv_clientSideBullets, &sv_maxRate, &sv_minPing, &sv_maxPing,
             &sv_floodProtect, &sv_showCommands, &sv_disableClientConsole, &sv_cheats, &sv_serverid, &sv_fps,
             &sv_timeout, &sv_connectTimeout, &sv_zombietime, &sv_reconnectlimit, &sv_padPackets, &sv_allowedClan1,
             &sv_allowedClan2, &sv_packet_info, &sv_showAverageBPS, &sv_kickBanTime, &sv_botsPressAttackBtn,
             &sv_mapRotation, &sv_mapRotationCurrent, &sv_debugRate, &sv_debugReliableCmds, &sv_drawBulletTrace,
             &nextmap, &sv_smp, &sv_network_fps, &sv_clientArchive})
        dvar->Register();
    sv_protocol.Set(msg_protocolVersion);
}

// ---------------------------------------------------------------------------------------------------------------------
// Configstrings

// SUQOS: DEVIATION - of the Client mod: a part may not begin with a letter that the client's tokenizer throws away there.
// The DLL cuts anywhere, which joins two names of the weapon list ("Weapon index mismatch").
static int32_t GetPartLength(const char *value, int32_t maxPart)
{
    for (int32_t length = maxPart; length > 0; --length)
        if ((uint8_t)value[length] > ' ' && value[length] != '/')
            return length;
    return maxPart;
}

// jb_mp_s: 0x102F6080
void SV_SetConfigstring(int32_t index, const char *value)
{
    if (static_cast<uint32_t>(index) >= MAX_CONFIGSTRINGS)
        Net_Error(NET_ERR_DROP, "\025SV_SetConfigstring: bad index %i\n", index);
    if (!value)
        value = "";
    std::string &stored = sv.configstrings[index];
    if (stored == value)
        return;

    stored = value;
    if (index >= SV_CS_FIRST_LOWERCASE)
    {
        for (char &c : stored)
            c = static_cast<char>(tolower(static_cast<uint8_t>(c)));
    }
    if (index == CS_MAPCENTER)
    {
        // The DLL sets this in the script function setMapCenter, together with the configstring.
        float center[3] = {};
        sscanf_s(value, "%f %f %f", &center[0], &center[1], &center[2]);
        MSG_SetServerMapCenter(center);
    }
    if (sv.state != SS_GAME && !sv.restarting)
        return;

    // The clients get the string as it was given. A long one goes in pieces.
    char number[16];
    const int32_t maxPart = MAX_STRING_CHARS - 4 - Net_Sprintf(number, "%i", index);
    const int32_t length = static_cast<int32_t>(strlen(value));
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        client_t *client = &svs->clients[i];
        if (client->state < CS_CLIENTLOADING)
            continue;
        if (length <= maxPart)
        {
            SV_SendServerCommand(client, SV_CMD_RELIABLE, "%c %i %s", 'd', index, value);
            continue;
        }
        for (int32_t sent = 0; sent < length;)
        {
            const int32_t left = length - sent;
            const char command = !sent ? 'x' : left <= maxPart ? 'z' : 'y';
            const int32_t partLength = left <= maxPart ? left : GetPartLength(value + sent, maxPart);
            char part[MAX_STRING_CHARS];
            Net_StrCpy(part, value + sent, partLength + 1);
            sent += partLength;
            SV_SendServerCommand(client, SV_CMD_RELIABLE, "%c %i %s", command, index, part);
        }
    }
}

const char *SV_GetConfigstringConst(int32_t index)
{
    if (static_cast<uint32_t>(index) >= MAX_CONFIGSTRINGS)
        Net_Error(NET_ERR_DROP, "\025SV_GetConfigstring: bad index %i\n", index);
    return sv.configstrings[index].c_str();
}

// jb_mp_s: 0x102F6020
void SV_GetConfigstring(int32_t index, char *buffer, int32_t size)
{
    Net_StrCpy(buffer, SV_GetConfigstringConst(index), size);
}

// A dvar for the clients: its name in one configstring, its value in another. jb_mp_s: 0x102F64C0
void SV_SetConfigValueForKey(const char *key, const char *value)
{
    std::string name = key;
    for (char &c : name)
        c = static_cast<char>(tolower(static_cast<uint8_t>(c)));

    int32_t i = 0;
    for (; i < SV_CS_CODINFO_COUNT; ++i)
    {
        const std::string &stored = sv.configstrings[SV_CS_CODINFO + i];
        if (stored.empty())
        {
            SV_SetConfigstring(SV_CS_CODINFO + i, name.c_str());
            break;
        }
        if (!Net_StrICmp(stored.c_str(), name.c_str()))
            break;
    }
    if (i == SV_CS_CODINFO_COUNT)
    {
        Net_Printf(NET_CHANNEL_SERVER, "Overflow at config string start value of %i: key values printed below\n",
            static_cast<int32_t>(SV_CS_CODINFO));
        for (i = 0; i < SV_CS_CODINFO_COUNT; ++i)
        {
            Net_Printf(NET_CHANNEL_SERVER, "%i: %i ( %s )\n", SV_CS_CODINFO + i, i,
                sv.configstrings[SV_CS_CODINFO + i].c_str());
        }
        Net_Error(NET_ERR_DROP, "\025SV_SetConfigValueForKey: overflow");
    }
    SV_SetConfigstring(SV_CS_CODINFO_VALUES + i, value);
}

static void SetCodInfo()
{
    net_host.visitDvars(
        NET_DVAR_CODINFO, [](const char *name, const char *value) { SV_SetConfigValueForKey(name, value); });
}

// jb_mp_s: 0x102F6600
void SV_SaveSystemInfo()
{
    SV_SetConfigstring(SV_CS_SYSTEMINFO, Dvar_InfoString_Big(NET_DVAR_SYSTEMINFO));
    net_host.clearDvarModifiedFlags(NET_DVAR_SYSTEMINFO);
    SV_SetConfigstring(SV_CS_SERVERINFO, Dvar_InfoString(NET_DVAR_SERVERINFO | NET_DVAR_SCRIPTINFO));
    net_host.clearDvarModifiedFlags(NET_DVAR_SERVERINFO | NET_DVAR_SCRIPTINFO);
    SetCodInfo();
    net_host.clearDvarModifiedFlags(NET_DVAR_CODINFO);
}

// jb_mp_s: in 0x102FA950
void SV_UpdateInfoConfigstrings()
{
    const uint32_t modified = net_host.dvarModifiedFlags();
    if (modified & (NET_DVAR_SERVERINFO | NET_DVAR_SCRIPTINFO))
    {
        SV_SetConfigstring(SV_CS_SERVERINFO, Dvar_InfoString(NET_DVAR_SERVERINFO | NET_DVAR_SCRIPTINFO));
        net_host.clearDvarModifiedFlags(NET_DVAR_SERVERINFO | NET_DVAR_SCRIPTINFO);
    }
    if (modified & NET_DVAR_SYSTEMINFO)
    {
        SV_SetConfigstring(SV_CS_SYSTEMINFO, Dvar_InfoString_Big(NET_DVAR_SYSTEMINFO));
        net_host.clearDvarModifiedFlags(NET_DVAR_SYSTEMINFO);
    }
    if (modified & NET_DVAR_CODINFO)
    {
        SetCodInfo();
        net_host.clearDvarModifiedFlags(NET_DVAR_CODINFO);
    }
}

// The XUID, address and NAT type of the clients that stay over a map change. jb_mp_s: 0x102F62E0
static void SetClientIdConfigstrings()
{
    for (int32_t i = 0; i < STOCK_MAX_CLIENTS; ++i)
    {
        if (!svs->mapXuid[i])
            continue;
        const client_t &client = svs->clients[i];
        char text[73];
        Net_Sprintf(text, "%i", client.natType);
        Net_Printf(NET_CHANNEL_SERVER, "Setting client %i NATTYPE to %s\n", i, text);
        SV_SetConfigstring(SV_CS_CLIENT_NATTYPE + i, text);
        NET_XnAddrToString(SV_GetClientXnAddr(client), text);
        SV_SetConfigstring(SV_CS_CLIENT_XNADDR + i, text);
        char xuid[17];
        Net_IdToString(svs->mapXuid[i], xuid);
        Net_Printf(NET_CHANNEL_SERVER, "Setting client %i XUID to %s\n", i, xuid);
        SV_SetConfigstring(SV_CS_CLIENT_XUID + i, xuid);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Start

// jb_mp_s: 0x102F5700
void SV_SetGametype()
{
    char gametype[64];
    // A latched value counts from here on.
    g_gametype.Register();
    if (sv_running.Enabled() && sv_game.savePersist())
        Net_StrCpy(gametype, sv.gametype);
    else
        Net_StrCpy(gametype, g_gametype.String());

    // Online the DLL refuses "random" with fewer than 4 players. That is a matter of its playlists.
    if (!gametype[0] || !Net_StrICmp(gametype, "random"))
        Net_StrCpy(gametype, sv_game.randomGameType());
    for (char &c : gametype)
        c = static_cast<char>(tolower(static_cast<uint8_t>(c)));
    if (!sv_game.isValidGameType(gametype))
    {
        Net_Printf(NET_CHANNEL_SERVER, "g_gametype %s is not a valid gametype, defaulting to dm\n", gametype);
        Net_StrCpy(gametype, "dm");
    }
    g_gametype.Set(gametype);
}

// jb_mp_s: 0x102F5C20
void SV_ClearServer()
{
    sv.state = SS_DEAD;
    sv.timeResidual = 0;
    sv.restarting = false;
    sv.startFrameTime = 0;
    sv.checksumFeed = 0;
    for (std::string &configstring : sv.configstrings)
        configstring.clear();
    memset(sv.svEntities, 0, sizeof(sv.svEntities));
    sv.gentities = nullptr;
    sv.gentitySize = 0;
    sv.entityCount = 0;
    memset(sv.bpsWindow, 0, sizeof(sv.bpsWindow));
    sv.bpsWindowSteps = sv.bpsTotalBytes = sv.bpsMaxBytes = 0;
    memset(sv.ubpsWindow, 0, sizeof(sv.ubpsWindow));
    sv.ubpsTotalBytes = sv.ubpsMaxBytes = 0;
    sv.ucompAve = 0;
    sv.ucompNum = 0;
    sv.gametype[0] = 0;
    memset(sv.swampedFrames, 0, sizeof(sv.swampedFrames));
    sv.swampedIndex = 0;
    static constexpr float noCenter[3] = {};
    MSG_SetServerMapCenter(noCenter);
}

// jb_mp_s: 0x102F5EB0
static void StartupServer()
{
    // SUQOS: DEVIATION - the clients have places for all at any time, so sv_maxclients can change without copying
    // them (SV_ChangeMaxClients, 0x102F5D00).
    svs = std::make_unique<serverStatic_t>();
    sv_maxclients.Register();
    sv_maxclients.ClearModified();
    svs->numSnapshotEntities = NUM_SNAPSHOT_ENTITIES;
    svs->numSnapshotClients = NUM_SNAPSHOT_CLIENTS;
    svs->initialized = true;
    sv_running.Set(1);
}

// jb_mp_s: 0x102F5D00
static void ChangeMaxClients()
{
    int32_t used = 0;
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        if (svs->clients[i].state >= CS_CONNECTED)
            used = i + 1;
    }
    sv_maxclients.Register();
    sv_maxclients.ClearModified();
    if (sv_maxclients.Int() < used)
        sv_maxclients.Set(used);
    for (int32_t i = sv_maxclients.Int(); i < MAX_CLIENTS; ++i)
        memset(&svs->clients[i], 0, sizeof(svs->clients[i]));
}

// jb_mp_s: 0x102F5690
void SV_ShutdownGameProgs()
{
    sv_engine.syncThreads();
    sv.state = SS_DEAD;
    if (!sv_gameInitialized)
        return;
    sv_game.shutdown(true);
    sv_gameInitialized = false;
}

// jb_mp_s: 0x102F5920
static void InitGameProgs(int32_t randomSeed, bool restart, bool savePersist)
{
    sv_game.init(svs->time, randomSeed, restart, savePersist);
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
        svs->clients[i].gentity = nullptr;
}

// Three frames for the entities to settle, then their baselines.
static void SettleGame()
{
    for (int32_t i = 0; i < 3; ++i)
    {
        svs->time += 100;
        SV_RunFrame();
    }
}

// jb_mp_s: 0x102F5A80
void SV_CreateBaseline()
{
    for (int32_t i = 1; i < sv.entityCount; ++i)
    {
        svEntityHead_t *entity = SV_GentityNum(i);
        if (!entity->linked || entity->svFlags & SVENT_NOBASELINE)
            continue;
        entity->s.number = i;
        archivedEntity_t &baseline = sv.svEntities[i].baseline;
        baseline.s = entity->s;
        baseline.svFlags = entity->svFlags;
        memcpy(baseline.clientMask, entity->clientMask, sizeof(baseline.clientMask));
        memcpy(baseline.absmin, entity->absmin, sizeof(baseline.absmin));
        memcpy(baseline.absmax, entity->absmax, sizeof(baseline.absmax));
        if (entity->s.clientNum >= com_playerSlots)
            entity->s.clientNum = com_playerSlots;
    }
}

static void SetServerId(int32_t id)
{
    sv_serverId_value = id;
    sv_serverid.Set(id);
}

// jb_mp_s: 0x102F6940
void SV_SpawnServer(const char *mapArgument, bool mapIsPreloaded)
{
    // The caller's text can belong to a dvar that changes below.
    char map[64];
    Net_StrCpy(map, mapArgument);

    sv_engine.syncThreads();
    if (!mapIsPreloaded)
        sv_engine.loadLoadScreenZone(map);
    sv_game.parseGameTypeList();
    SV_SetGametype();
    if (!mapIsPreloaded)
    {
        sv_engine.initLoad(map, g_gametype.String());
        sv_engine.syncZones();
    }

    bool savePersist = false;
    if (sv_running.Enabled())
    {
        savePersist = sv_game.savePersist();
        for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
        {
            const client_t &client = svs->clients[i];
            if (client.state < CS_CLIENTLOADING)
                continue;
            char text[MAX_STRING_CHARS];
            Net_Sprintf(text, "loadingnewmap\n%s\n%s", static_cast<const char *>(map), g_gametype.String());
            NET_OutOfBandPrint(NS_SERVER, client.netchan.remoteAddress, text);
        }
        sv_engine.sleep(250); // so that it is there before we stop answering
    }

    sv_mapname.Set(map);
    if (!mapIsPreloaded)
    {
        if (!SV_DvarInt("dedicated"))
            sv_engine.clientMapLoading();
        sv_engine.clientShutdownAll();
    }

    SV_ShutdownGameProgs();
    Net_Printf(NET_CHANNEL_SERVER, "------ Server Initialization ------\n");
    Net_Printf(NET_CHANNEL_SERVER, "Server: %s\n", map);
    SV_ClearServer();
    if (!mapIsPreloaded)
        sv_engine.restart();

    if (sv_running.Enabled())
        ChangeMaxClients();
    else
        StartupServer();
    Com_SetPlayerSlots(sv_maxclients.Int());
    sv_privateClientsForClients.Set(sv_privateClients.Int());
    Net_StrCpy(sv.gametype, g_gametype.String());
    sv.checksumFeed = static_cast<int32_t>(Net_Random());

    if (!mapIsPreloaded)
    {
        sv_engine.clientStartHunkUsers();
        sv_engine.loadMapZone(map);
    }
    sv_engine.loadIngameMenus();

    svs->nextSnapshotEntities = 0;
    svs->nextSnapshotClients = 0;
    SV_ResetArchive();
    svs->snapFlagServerBit ^= SNAPFLAG_SERVERCOUNT;
    nextmap.Set("map_restart");
    net_host.setDvar("cl_paused", "0");

    char bspName[80];
    Net_Sprintf(bspName, "maps/mp/%s.d3dbsp", static_cast<const char *>(map));
    uint32_t checksum = 0;
    sv_world.load(bspName, &checksum);
    sv_mapcrc.Set(static_cast<int32_t>(checksum));

    // The high half byte is never 0, so that a client that is new has another number.
    int32_t serverId = static_cast<uint8_t>(sv_serverId_value + 0x10);
    if (!(serverId & 0xF0))
        serverId += 0x10;
    SetServerId(serverId);
    sv.startFrameTime = net_host.milliseconds();

    sv.state = SS_LOADING;
    sv_gameInitialized = true;
    InitGameProgs(net_host.milliseconds(), false, savePersist);

    if (SV_DvarBool("systemlink") || SV_DvarBool("onlinegame"))
    {
        if (!Net_HasSession())
            Net_StartSession();
    }
    const NetIdentity &identity = Net_GetIdentity();
    char hostname[48];
    if (identity.clanAbbrev[0])
    {
        Net_Sprintf(hostname, "[%s]%s", static_cast<const char *>(identity.clanAbbrev),
            static_cast<const char *>(identity.name));
    }
    else
        Net_StrCpy(hostname, identity.name);
    sv_hostname.Set(hostname);

    SettleGame();
    SV_CreateBaseline();

    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        client_t *client = &svs->clients[i];
        if (client->state < CS_CONNECTED)
            continue;
        if (const char *denied = sv_game.clientConnect(i, client->scriptId))
            SV_DropClient(client, denied, true);
        else
            client->state = CS_CONNECTED; // it gets a new gamestate with its next message
    }

    SetClientIdConfigstrings();
    char nonce[17];
    Net_IdToString(Net_GetSessionNonce(), nonce);
    SV_SetConfigstring(SV_CS_SESSION_NONCE, nonce);
    SV_SaveSystemInfo();
    sv.state = SS_GAME;
    Net_Printf(NET_CHANNEL_SERVER, "-----------------------------------\n");
}

// Everything but the map again. jb_mp_s: 0x102F8000
void SV_MapRestart(bool fastRestart)
{
    sv_engine.syncThreads();
    if (!sv_running.Enabled())
    {
        Net_Printf(NET_CHANNEL_DONTFILTER, "Server is not running.\n");
        return;
    }

    SV_SetGametype();
    Net_StrCpy(sv.gametype, g_gametype.String());
    const bool savePersist = sv_game.savePersist();

    // The DLL compares with the game type it just copied, so a new one does not count (0x102F8056).
    if (sv_maxclients.IsModified() || !fastRestart)
    {
        sv_game.clearSavePersist();
        char map[64];
        Net_StrCpy(map, sv_mapname.String());
        for (char &c : map)
        {
            if (c == '\\' || c == ':')
                c = '/';
        }
        SV_SpawnServer(map, false);
        return;
    }
    // Twice in a frame does nothing.
    if (net_host.milliseconds() == sv.startFrameTime)
        return;

    SV_ResetArchive();
    svs->snapFlagServerBit ^= SNAPFLAG_SERVERCOUNT;
    SetServerId((sv_serverId_value & 0xF0) + ((sv_serverId_value + 1) & 0xF));
    sv.startFrameTime = net_host.milliseconds();
    sv.state = SS_LOADING;
    sv.restarting = true;
    SetClientIdConfigstrings();

    sv_engine.syncThreads();
    sv_game.shutdown(false);
    InitGameProgs(net_host.milliseconds(), true, savePersist);
    SettleGame();

    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        client_t *client = &svs->clients[i];
        if (client->state < CS_CONNECTED)
            continue;
        SV_AddServerCommand(client, SV_CMD_RELIABLE, savePersist ? "n" : "B");
        if (const char *denied = sv_game.clientConnect(i, client->scriptId))
        {
            SV_DropClient(client, denied, true);
            Net_Printf(NET_CHANNEL_DONTFILTER, "SV_MapRestart_f: dropped client %i - denied!\n", i);
        }
        else if (client->state == CS_ACTIVE)
        {
            const usercmd_t cmd = client->lastUsercmd;
            SV_ClientEnterWorld(client, &cmd);
        }
    }
    sv.state = SS_GAME;
    sv.restarting = false;
}

// ---------------------------------------------------------------------------------------------------------------------
// The end

// Two messages for each client, because nobody will send it again. jb_mp_s: 0x102F6690
static void SendDisconnect(const char *reason)
{
    for (int32_t round = 0; round < 2; ++round)
    {
        for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
        {
            client_t *client = &svs->clients[i];
            if (client->state == CS_FREE)
                continue;
            if (client->state == CS_ACTIVE && Net_StrICmp(reason, "hostquit"))
                SV_SendServerCommand(client, SV_CMD_CAN_IGNORE, "%c \"%s\"", 'e', reason);
            if (client->state == CS_ACTIVE)
                SV_SendServerCommand(client, SV_CMD_RELIABLE, "%c \"%s\"", 'w', reason);
            else if (client->state >= CS_CONNECTED)
            {
                char text[MAX_STRING_CHARS];
                Net_Sprintf(text, "disconnect %s", reason);
                NET_OutOfBandPrint(NS_SERVER, client->netchan.remoteAddress, text);
            }

            client->nextSnapshotTime = -1;
            msg_t msg;
            MSG_Init(&msg, SV_MessageBuffer(), MAX_MSGLEN);
            MSG_WriteLong(&msg, client->lastClientCommand);
            if (client->state == CS_ACTIVE || client->state == CS_ZOMBIE)
            {
                SV_UpdateServerCommandsToClient(client, &msg);
                SV_WriteSnapshotToClient(client, &msg);
            }
            SV_SendMessageToClient(&msg, client);
        }
    }
}

// jb_mp_s: 0x102F6860
void SV_Shutdown(const char *reason)
{
    if (!svs || !sv_running.Enabled())
        return;
    sv_engine.syncThreads();
    Net_Printf(NET_CHANNEL_SERVER, "----- Server Shutdown -----\n");
    SendDisconnect(reason);
    SV_ShutdownGameProgs();
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i) // 0x102F65B0
    {
        if (svs->clients[i].state >= CS_CONNECTED)
            SV_DropClient(&svs->clients[i], "EXE_DISCONNECTED", true);
    }
    SV_FreeClients();
    SV_ClearServer();
    sv_running.Set(0);
    sv_engine.clientDisconnect();
    svs.reset();
    Net_EndSession();
    sv_engine.serverStopped();
    Net_Printf(NET_CHANNEL_SERVER, "---------------------------\n");
}

} // namespace qos
