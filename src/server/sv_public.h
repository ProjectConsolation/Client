#pragma once

// The server (src/server_mp of the original): what the engine calls, and what the game code gets from it.
// How a game connects: docs/CONNECTION.md. The messages: docs/NET_PROTOCOL.md.

#include "net_chan.h"
#include "qcommon/cm_world.h"

namespace qos
{

// ---- configstrings ----

// Only those the server and the client fill or read themselves. The game code has the others (g_local.h).
enum svConfigString_t : int32_t
{
    SV_CS_SERVERINFO = 0,
    SV_CS_SYSTEMINFO = 1,
    // CS_MAPCENTER = 12, see msg_netfields.h
    SV_CS_CODINFO = 20,         // names of dvars
    SV_CS_CODINFO_VALUES = 180, // and their values
    SV_CS_CODINFO_COUNT = 160,
    SV_CS_CLIENT_XNADDR = 341, // for each of the 12 clients
    SV_CS_CLIENT_NATTYPE = 353,
    SV_CS_CLIENT_XUID = 365,
    SV_CS_SESSION_NONCE = 377,
    SV_CS_FIRST_LOWERCASE = 667, // from here on they are stored in lower case
};

// ---- the game ----

// The part of svFlags_t (g_local.h) that decides who gets an entity.
enum svEntityFlags_t : uint8_t
{
    SVENT_NOCLIENT = 0x1,
    SVENT_BROADCAST = 0x8,
    SVENT_OBJECTIVE = 0x10, // like broadcast
    SVENT_NOBASELINE = 0x80,
};

// The start of gentity_t (g_local.h: s and r up to the angles). The server knows no more of an entity.
struct svEntityHead_t
{
    entityState_t s;
    uint8_t linked; // 0x11C
    uint8_t bmodel;
    uint8_t svFlags;
    uint8_t unknown_11F;
    int32_t clientMask[2]; // 0x120: a set bit hides the entity from that client
    int32_t inuse;
    int32_t broadcastTime; // 0x12C: until then it is sent to all, -1 for always
    float mins[3];         // 0x130
    float maxs[3];         // 0x13C
    uint32_t contents;     // 0x148
    float absmin[3];       // 0x14C
    float absmax[3];       // 0x158
    float currentOrigin[3]; // 0x164
    float currentAngles[3]; // 0x170
};
static_assert(offsetof(svEntityHead_t, linked) == 0x11C);
static_assert(offsetof(svEntityHead_t, broadcastTime) == 0x12C);
static_assert(offsetof(svEntityHead_t, mins) == 0x130);
static_assert(offsetof(svEntityHead_t, contents) == 0x148);
static_assert(offsetof(svEntityHead_t, absmin) == 0x14C);
static_assert(offsetof(svEntityHead_t, currentOrigin) == 0x164);
static_assert(sizeof(svEntityHead_t) == 0x17C);

// What the server calls in the game code. SV_SetGame refuses a table with holes.
struct SVGame
{
    void (*init)(int32_t levelTime, int32_t randomSeed, bool restart, bool savePersist) = nullptr; // G_InitGame
    void (*shutdown)(bool freeScripts) = nullptr;                                            // G_ShutdownGame
    void (*runFrame)(int32_t levelTime) = nullptr;                                           // G_RunFrame
    // null: accepted. Otherwise why not.
    const char *(*clientConnect)(int32_t clientNum, uint16_t scriptPersId) = nullptr;
    void (*clientBegin)(int32_t clientNum) = nullptr; // the client is in the world now. In 0x102EF480
    void (*clientDisconnect)(int32_t clientNum) = nullptr;
    void (*clientUserinfoChanged)(int32_t clientNum) = nullptr;
    void (*clientCommand)(int32_t clientNum, const NetArgs &args) = nullptr;
    bool (*consoleCommand)(const NetArgs &args) = nullptr; // 0x10454DE0. false: it is not one of the game
    void (*clientThink)(int32_t clientNum) = nullptr; // it gets the command with SV_GetUsercmd
    // The commandTime of the last user command, for the lag compensation (0x10194310).
    void (*setLastServerTime)(int32_t clientNum, int32_t serverTime) = nullptr;
    const CMEntityClusters &(*entityClusters)(int32_t entNum) = nullptr; // where SV_LinkEntity put it
    playerState_t *(*playerState)(int32_t clientNum) = nullptr;
    clientState_t *(*clientState)(int32_t clientNum) = nullptr;
    // How long ago the frame is that this client watches (kill cam). 0: the present.
    int32_t (*getArchiveTime)(int32_t clientNum) = nullptr;
    void (*setArchiveTime)(int32_t clientNum, int32_t time) = nullptr;
    int32_t (*clientScore)(int32_t clientNum) = nullptr;
    int32_t (*weaponCount)() = nullptr; // weapon numbers are below it; 0 is no weapon
    void (*setPerk)(int32_t clientNum, const char *perk) = nullptr; // the command setPerk
    void (*notifySwamped)() = nullptr; // level notify: most players lag, the match ends
    float (*fogOpaqueDistSqrd)() = nullptr; // FLT_MAX: no fog
    void (*parseGameTypeList)() = nullptr;
    bool (*isValidGameType)(const char *name) = nullptr;
    const char *(*randomGameType)() = nullptr;
    bool (*savePersist)() = nullptr;        // level.savePersist, asked before the game is shut down
    void (*clearSavePersist)() = nullptr;
    void (*initScriptPers)(int32_t clientNum, uint16_t *scriptPersId) = nullptr; // a new array pers for a client
    void (*freeScriptPers)(uint16_t *scriptPersId) = nullptr;                    // sets it to 0
    // The state of broken objects at the end of a gamestate (Destructible_WriteGameState).
    void (*writeDestructibles)(msg_t *msg) = nullptr;
};
void SV_SetGame(const SVGame &game);

// ---- the world ----

struct SVWorld
{
    void (*load)(const char *bspName, uint32_t *checksum) = nullptr; // CM_LoadMap, com_map, CM_LinkWorld
    int32_t (*pointCluster)(const float *point) = nullptr;          // CM_LeafCluster(CM_PointLeafnum)
    const uint8_t *(*clusterPVS)(int32_t cluster) = nullptr;
    bool (*isBoxInPVS)(const float *absmin, const float *absmax, const uint8_t *pvs) = nullptr; // CM_IsBoxInPVS
};
void SV_SetWorld(const SVWorld &world);

// ---- the engine around it ----

// The steps of a map start that belong to others, in the order SV_SpawnServer calls them.
struct SVEngine
{
    void (*syncThreads)() = nullptr;                          // Com_SyncThreads
    void (*loadLoadScreenZone)(const char *map) = nullptr;    // <map>_load with 4, 12, and the bar back to 0
    void (*initLoad)(const char *map, const char *gametype) = nullptr; // CL_InitLoad
    void (*syncZones)() = nullptr;                            // DB_SyncXAssets
    void (*clientMapLoading)() = nullptr;                     // CL_MapLoading
    void (*clientShutdownAll)() = nullptr;                    // CL_ShutdownAll
    void (*restart)() = nullptr;                              // Com_Restart
    void (*clientStartHunkUsers)() = nullptr;                 // CL_InitRenderer, the UI, one screen update
    void (*loadMapZone)(const char *map) = nullptr;           // <map> with 2, 2
    void (*loadIngameMenus)() = nullptr;                      // ui_mp/ingame.txt
    void (*clientDisconnect)() = nullptr;                     // CL_Disconnect of the local client
    void (*shutdownInternal)(const char *reason) = nullptr;   // Com_ShutdownInternal, the menu comes back
    void (*sleep)(int32_t milliseconds) = nullptr;
    // Party. -1: not a member.
    int32_t (*partySlot)(const netadr_t &adr) = nullptr;
    bool (*isPartyHost)() = nullptr;
    void (*partyClientJoined)(int32_t clientNum, const netadr_t &adr, uint64_t xuid, const char *name,
        const char *userinfo, int32_t natType) = nullptr;
    void (*partyClientLeft)(int32_t clientNum) = nullptr;
    void (*serverStopped)() = nullptr; // the lobby of a system link game goes with its server
};
void SV_SetEngine(const SVEngine &engine);

// ---- called by the engine ----

void SV_Init();
bool SV_GameCommand(const char *text); // a command that nobody else knows. false: nor does the game
void SV_Frame(int32_t msec);
// Packets that wait on the loopback and, while the server runs, on the socket.
void SV_PacketEventLoop();
void SV_PacketEvent(const netadr_t &from, msg_t *msg);
void SV_SpawnServer(const char *map, bool mapIsPreloaded);
void SV_MapRestart(bool fastRestart);
void SV_Shutdown(const char *reason);
bool SV_IsRunning();
// Asks for the end of the server at the next SV_Frame. Without a reason it is "EXE_SERVERKILLED".
void SV_KillServer(const char *reason);
struct client_t;
// SUQOS: DEVIATION - moves a test client instead of SV_BotUserMove when it returns true (src/botlib).
void SV_SetBotThink(bool (*think)(client_t *client));
int32_t SV_AddTestClient(); // the client number, -1 when it did not work

// ---- called by the game ----

void SV_LocateGameData(svEntityHead_t *gentities, int32_t entityCount, int32_t gentitySize);
int32_t SV_GetTime(); // svs.time
enum svscmd_type : int32_t
{
    SV_CMD_CAN_IGNORE = 0, // thrown away for a client that is behind
    SV_CMD_RELIABLE = 1,
};
void SV_GameSendServerCommand(int32_t clientNum, svscmd_type type, const char *text); // -1: all
void SV_GameDropClient(int32_t clientNum, const char *reason);
void SV_SetConfigstring(int32_t index, const char *value);
void SV_GetConfigstring(int32_t index, char *buffer, int32_t size);
const char *SV_GetConfigstringConst(int32_t index);
void SV_SetConfigValueForKey(const char *key, const char *value);
void SV_GetUserinfo(int32_t clientNum, char (&buffer)[MAX_INFO_STRING]);
void SV_SetUserinfo(int32_t clientNum, const char *value);
void SV_GetUsercmd(int32_t clientNum, usercmd_t *cmd);
int32_t SV_GetClientPing(int32_t clientNum);
bool SV_IsLocalClient(int32_t clientNum);
bool SV_IsTestClient(int32_t clientNum);
uint64_t SV_GetClientXuid(int32_t clientNum);
bool SV_InSnapshot(const float *origin, int32_t entNum);
// The player state and the clientState_t of a client some time ago. archiveTime changes to the time that was found.
bool SV_GetArchivedClientInfo(int32_t clientNum, int32_t *archiveTime, playerState_t *ps, clientState_t *cs);
bool SV_GetCurrentClientInfo(int32_t clientNum, playerState_t *ps, clientState_t *cs);
bool SV_GetClientPositionAtTime(int32_t clientNum, int32_t gametime, float *position);
int32_t SV_GetClientStat(int32_t clientNum, int32_t index); // the first 2000 are bytes
void SV_SetClientStat(int32_t clientNum, int32_t index, int32_t value);

} // namespace qos
