#pragma once

// The server's own state. Offsets in comments are the DLL's.

#include "net_session.h"
#include "sv_public.h"

#include <memory>
#include <string>

namespace qos
{

// ---- clients ----

enum clientConnectState_t : int32_t
{
    CS_FREE = 0,
    CS_ZOMBIE = 1, // dropped; stays until sv_zombietime for the last messages
    CS_CONNECTED = 2, // sends its stats; gets the gamestate with its first message
    CS_CLIENTLOADING = 3,
    CS_ACTIVE = 4,
};

struct svscmd_info_t
{
    char cmd[MAX_STRING_CHARS];
    int32_t time;
    int32_t type;
};
static_assert(sizeof(svscmd_info_t) == 1032);

constexpr int32_t MAX_STATS_BYTES = 8192;
constexpr int32_t STATS_PACKET_BYTES = 1240;
constexpr int32_t STATS_PACKET_COUNT = 7;
constexpr uint8_t ALL_STATS_PACKETS = (1 << STATS_PACKET_COUNT) - 1;

struct client_t // 0xA8314
{
    clientConnectState_t state;
    int32_t sendAsActive;
    int32_t deltaMessage; // the last snapshot it has, -1: it wants one that is no delta
    int32_t rateDelayed;
    netchan_t netchan; // 0x10
    float predictedOrigin[3]; // 0x630
    int32_t predictedOriginServerTime;
    const char *dropReason; // 0x640: dropped with this after the next message
    char userinfo[MAX_INFO_STRING];
    svscmd_info_t reliableCommandInfo[MAX_RELIABLE_COMMANDS]; // 0xA44
    int32_t reliableSequence;    // 0x20E44: last command added
    int32_t reliableAcknowledge; // last one the client has
    int32_t reliableSent;        // last one that went out in a message
    int32_t messageAcknowledge;  // 0x20E50
    int32_t gamestateMessageNum; // -1: no gamestate was sent
    int32_t challenge;
    usercmd_t lastUsercmd;       // 0x20E5C
    int32_t lastClientCommand;   // 0x20E88
    char lastClientCommandString[MAX_STRING_CHARS];
    svEntityHead_t *gentity;     // 0x2128C
    char name[32];
    char clanAbbrev[5];          // 0x212B0
    char downloadName[64];       // 0x212B5: nothing sets it
    int32_t unknown_212F8[24];   // to 0x21358: downloads in CoD4; not used
    int32_t nextReliableTime;    // 0x21358: chat is thrown away before that
    int32_t lastPacketTime;
    int32_t lastConnectTime;     // 0x21360
    int32_t nextSnapshotTime;
    int32_t timeoutCount;
    clientSnapshot_t frames[PACKET_BACKUP]; // 0x2136C
    int32_t ping;                // 0x85AEC
    int32_t rate;                // bytes per second
    int32_t snapshotMsec;        // 100 online, 50 otherwise
    int32_t unknown_85AF8;       // set to 0 with a gamestate (CoD4: pureAuthentic)
    uint8_t netchanOutgoingBuffer[MAX_MSGLEN];
    uint8_t netchanIncomingBuffer[MAX_CLIENT_MSGLEN]; // 0xA5AFC
    int32_t guid;                // 0xA62FC
    uint16_t scriptId;           // the script array pers
    int32_t bIsTestClient;       // 0xA6304
    int32_t serverId;            // of its last message
    int32_t natType;             // 0xA630C
    uint8_t stats[MAX_STATS_BYTES];
    uint8_t statPacketsReceived; // 0xA8310: a bit for each
};
static_assert(offsetof(client_t, netchan) == 0x10);

// ---- the archive of old frames ----

constexpr int32_t NUM_ARCHIVED_FRAMES = 1200;
constexpr int32_t ARCHIVE_BUFFER_SIZE = 0x200000;
constexpr int32_t NUM_CACHED_FRAMES = 512;
constexpr int32_t NUM_CACHED_ENTITIES = 576;
constexpr int32_t NUM_CACHED_CLIENTS = 144 * 8; // 144 in the DLL

struct archivedSnapshot_s
{
    int32_t start; // counts on and on; modulo the size of the buffer
    int32_t size;
};

// ---- the server that stays over map changes ----

constexpr int32_t MAX_CHALLENGES = 1024;
constexpr int32_t NUM_SNAPSHOT_ENTITIES = 32256 * 4; // 32256 in the DLL
constexpr int32_t NUM_SNAPSHOT_CLIENTS = 32 * MAX_CLIENTS * MAX_CLIENTS;

struct challenge_t
{
    netadr_t adr;
    int32_t challenge;
    int32_t time;
    int32_t pingTime;
    int32_t firstTime;
    int32_t firstPing;
    int32_t connected;
    int32_t guid;
};
static_assert(sizeof(challenge_t) == 40);

struct serverStatic_t // 0x11C75580 to 0x129FE70C
{
    cachedSnapshot_t cachedSnapshotFrames[NUM_CACHED_FRAMES];
    archivedEntity_t cachedSnapshotEntities[NUM_CACHED_ENTITIES]; // 0x11C78D80
    bool initialized;
    int32_t time;               // 0x11CA5D84
    int32_t snapFlagServerBit;  // SNAPFLAG_SERVERCOUNT or 0
    client_t clients[MAX_CLIENTS];
    int32_t numSnapshotEntities; // of the ring, 0x11CA5D90
    int32_t numSnapshotClients;
    int32_t nextSnapshotEntities;
    int32_t nextSnapshotClients;
    entityState_t snapshotEntities[NUM_SNAPSHOT_ENTITIES]; // 0x11CA5DA0
    clientState_t snapshotClients[NUM_SNAPSHOT_CLIENTS];   // 0x125625A0
    int32_t nextArchivedSnapshotFrames;                    // 0x126285A0
    archivedSnapshot_s archivedSnapshotFrames[NUM_ARCHIVED_FRAMES];
    uint8_t archivedSnapshotBuffer[ARCHIVE_BUFFER_SIZE]; // 0x1262AB24
    int32_t nextArchivedSnapshotBuffer;                  // 0x1282AB24
    int32_t nextCachedSnapshotEntities;
    int32_t nextCachedSnapshotClients;
    int32_t nextCachedSnapshotFrames;
    cachedClient_t cachedSnapshotClients[NUM_CACHED_CLIENTS]; // 0x1282AB34
    challenge_t challenges[MAX_CHALLENGES];                   // 0x129F403C
    uint64_t mapXuid[MAX_CLIENTS];                            // 0x129FE6A0: the XUID of each client
};

// The counters wrap long before an int does.
constexpr int32_t COUNTER_LIMIT = 0x7FFFFFFE;

// ---- the server of one map ----

enum serverState_t : int32_t
{
    SS_DEAD = 0,
    SS_LOADING = 1,
    SS_GAME = 2,
};

// 0x1A0 bytes in the DLL, with the clusters and the sector. Those are at the game and the collision here.
struct svEntity_t
{
    archivedEntity_t baseline; // 0x4
};

constexpr int32_t SWAMPED_FRAME_COUNT = 200;
constexpr int32_t BPS_WINDOW_COUNT = 20;

struct server_t // 0x112828F0
{
    serverState_t state;
    int32_t timeResidual; // 0x112828F4: ms that no frame has simulated yet
    bool restarting;      // 0x112828FC
    int32_t startFrameTime; // 0x11282900: com_frameTime of the last (re)start
    int32_t checksumFeed;
    std::string configstrings[MAX_CONFIGSTRINGS]; // 0x11282D0A, script strings in the DLL
    svEntity_t svEntities[MAX_GENTITIES];         // 0x11283D0C
    uint8_t *gentities;                           // 0x112EBD0C
    int32_t gentitySize;
    int32_t entityCount;
    int32_t bpsWindow[BPS_WINDOW_COUNT];     // 0x112EBD28
    int32_t bpsWindowSteps;                  // 0x112EBD78
    int32_t bpsTotalBytes;                   // 0x112EBD7C
    int32_t bpsMaxBytes;
    int32_t ubpsWindow[BPS_WINDOW_COUNT];    // 0x112EBD84
    int32_t ubpsTotalBytes;                  // 0x112EBDD4
    int32_t ubpsMaxBytes;
    float ucompAve; // 0x112EBDDC
    int32_t ucompNum;
    char gametype[64];                       // 0x112EBDE4
    bool swampedFrames[SWAMPED_FRAME_COUNT]; // 0x112EBE2C
    int32_t swampedIndex;                    // 0x112EBEF4
};

extern std::unique_ptr<serverStatic_t> svs; // from the first SV_SpawnServer to SV_Shutdown
extern server_t sv;
extern bool sv_gameInitialized; // 0x1134BF94
extern int32_t sv_serverId_value; // 0x11A7650C: high half byte the map, low half byte the restart
extern SVGame sv_game;
extern SVWorld sv_world;
extern SVEngine sv_engine;

inline int32_t ClientNum(const client_t *client)
{
    return static_cast<int32_t>(client - svs->clients);
}
inline svEntityHead_t *SV_GentityNum(int32_t number)
{
    return reinterpret_cast<svEntityHead_t *>(sv.gentities + static_cast<ptrdiff_t>(number) * sv.gentitySize);
}

// ---- dvars (SV_Init) ----

extern NetDvar g_gametype, sv_mapname, sv_mapcrc, sv_serverid, sv_privateClients, sv_maxclients, sv_hostname, sv_maxRate,
    sv_minPing, sv_maxPing, sv_floodProtect, sv_showCommands, sv_disableClientConsole, sv_cheats, sv_fps, sv_timeout,
    sv_connectTimeout, sv_zombietime, sv_reconnectlimit, sv_padPackets, sv_packet_info, sv_showAverageBPS,
    sv_botsPressAttackBtn, sv_debugRate, sv_debugReliableCmds, sv_clientArchive, sv_maxHappyPingTime,
    sv_endGameIfISuck, sv_privateClientsForClients, nextmap;
bool SV_DvarBool(const char *name); // a dvar of another system: false when there is none
int32_t SV_DvarInt(const char *name);

// ---- sv_client.cpp ----

void SV_GetChallenge(const netadr_t &from);
void SV_DirectConnect(const netadr_t &from, const NetArgs &args);
void SV_ReceiveStats(const netadr_t &from, msg_t *msg);
void SV_DropClient(client_t *client, const char *reason, bool tellThem);
void SV_FreeClient(client_t *client);
void SV_FreeClients();
void SV_SendClientGameState(client_t *client);
void SV_ClientEnterWorld(client_t *client, const usercmd_t *cmd);
void SV_ClientThink(client_t *client, const usercmd_t *cmd);
NetXnAddr SV_GetClientXnAddr(const client_t &client);
void SV_UserinfoChanged(client_t *client);
void SV_ExecuteClientMessage(client_t *client, msg_t *msg);
void SV_BotUserMove(client_t *client);

// ---- sv_main.cpp ----

void SV_AddServerCommand(client_t *client, svscmd_type type, const char *text);
// client nullptr: to all that load or play
void SV_SendServerCommand(client_t *client, svscmd_type type, const char *format, ...);
client_t *SV_FindClientByAddress(const netadr_t &from);
void SV_RunFrame();

// ---- sv_snapshot.cpp ----

void SV_SendMessageToClient(msg_t *msg, client_t *client);
void SV_UpdateServerCommandsToClient(client_t *client, msg_t *msg);
void SV_WriteSnapshotToClient(client_t *client, msg_t *msg);
bool SV_Netchan_TransmitNextFragment(client_t *client);
void SV_SendClientMessages();
void SV_ArchiveSnapshot(msg_t *msg);
void SV_ResetArchive();
uint8_t *SV_MessageBuffer(); // MAX_MSGLEN bytes for the message that is being built

// ---- sv_init.cpp ----

void SV_SetGametype();
void SV_ClearServer();
void SV_ShutdownGameProgs();
void SV_SaveSystemInfo();
void SV_UpdateInfoConfigstrings(); // those whose dvars changed
void SV_CreateBaseline();

// ---- sv_ccmds.cpp ----

void SV_AddOperatorCommands();

} // namespace qos
