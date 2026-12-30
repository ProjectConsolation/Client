#pragma once

// The client (src/client_mp of the original): the connection to a server, snapshots, user commands and the server
// list. What the client game asks from it, and what the engine calls. docs/CONNECTION.md, docs/NET_PROTOCOL.md.

#include "server/net_chan.h"
#include "server/net_session.h"

namespace qos
{

enum connstate_t : int32_t
{
    CA_DISCONNECTED = 0,
    CA_CINEMATIC = 1,
    CA_LOGO = 2,
    CA_CHALLENGING = 3, // sends getchallenge
    CA_CONNECTING = 4,  // sends connect
    CA_CONNECTED = 5,   // waits for the gamestate
    CA_SENDINGSTATS = 6, // comes before CA_CONNECTED
    CA_WAITINGFORADS = 7, // my name. SUQOS has no adverts and does not stay in it
    CA_LOADING = 8,
    CA_PRIMED = 9, // waits for the first snapshot
    CA_ACTIVE = 10,
};

constexpr int32_t CMD_BACKUP = 128;
constexpr int32_t MAX_GAMESTATE_CHARS = 0x20000;

struct gameState_t
{
    int32_t stringOffsets[MAX_CONFIGSTRINGS];
    char stringData[MAX_GAMESTATE_CHARS];
    int32_t dataCount;
};
static_assert(sizeof(gameState_t) == 0x22004);

// Bits of the key catchers.
enum keyCatcher_t : int32_t
{
    KEYCATCH_CONSOLE = 0x1,
    KEYCATCH_LOCATION_SELECTION = 0x8,
    KEYCATCH_UI = 0x10,
    KEYCATCH_MESSAGE = 0x20, // the line for what the player says: cl_message.cpp
};

// AimAssist_UpdateMouseInput, jb_mp_s: 0x1027B9D0. It changes the view angles.
struct CLAimAssist
{
    float deltaTime; // in seconds
    uint32_t buttons;
    float viewAngles[3];
    float meleeChargeYaw;
    uint8_t meleeChargeDist;
};

// What the client calls in the client game. CL_SetGame refuses a table with holes.
struct CLGame
{
    // CG_Init, with the collision map when no server runs here. Returns when the map is ready.
    void (*init)(int32_t serverMessageNum, int32_t serverCommandSequence, int32_t clientNum) = nullptr;
    void (*shutdown)() = nullptr;
    int32_t (*time)() = nullptr;             // cg.time
    int32_t (*buttonsBlockedUntil)() = nullptr; // no buttons are sent before this cg.time (0x12A86C08)
    // The predicted player state, for the keys whose meaning depends on it. Never null once init ran.
    const playerState_t *(*predictedPlayerState)() = nullptr;
    // Can the weapon change its scope while it aims (0x1021A310)?
    bool (*canUseAltScope)() = nullptr;
    void (*setAltScope)(bool pressed) = nullptr; // byte_12A574B4
    bool (*isAltScope)() = nullptr;
    bool (*isDrivingVehicle)() = nullptr; // the client's attachedVehEntNum and slot 0 (0x102FBC80)
    void (*vehicleViewAngles)(float *pitch, float *yaw) = nullptr; // 0x11C75560, 0x11C7555C
    // 0x102B0EB0, before each command. openedTime is when +weaponmenu came, 0 when the menu is no longer waiting for
    // a long press. The function sets it to 0 after 375 ms.
    void (*updateWeaponMenu)(int32_t *openedTime) = nullptr;
    void (*openWeaponMenu)() = nullptr;             // 0x102B0450, +weaponmenu
    void (*closeWeaponMenu)(bool wasLong) = nullptr; // -weaponmenu: 0x102AFD50 after a long press, else 0x10299420
    void (*blockWeaponSelection)(int32_t milliseconds) = nullptr; // before nextfiretype (0x12A86C14)
    // The state of broken objects at the end of a gamestate.
    void (*readDestructibles)(msg_t *msg) = nullptr;
};
void CL_SetGame(const CLGame &game);

struct CLEngine
{
    int32_t (*frameTime)() = nullptr;     // com_frameTime: the same during a whole frame
    void (*updateMouse)() = nullptr;      // IN_Frame, before each command of the game
    float (*timescale)() = nullptr;       // com_timescaleValue
    int32_t (*getKeyCatchers)() = nullptr;
    void (*setKeyCatchers)(int32_t catchers) = nullptr;
    void (*updateAim)(CLAimAssist *aim) = nullptr;
    // SUQOS: DEVIATION - the gamepad of the Client mod
    void (*addGamepadMove)(usercmd_t *cmd, float *viewAngles, float seconds) = nullptr;
    bool (*isGamepadInUse)() = nullptr;
    void (*timeNudged)(int32_t delta) = nullptr; // Con_TimeNudged
    void (*timeJumped)() = nullptr;              // Con_TimeJumped
    void (*clearMessages)() = nullptr;           // the console's message windows, on a restart
    void (*stopSounds)() = nullptr;              // SND_StopSounds, all
    void (*fadeOutSounds)() = nullptr;
    void (*closeMenus)() = nullptr;              // UI_CloseAllMenus
    void (*openScoreboard)(bool open) = nullptr; // +scores, -scores
    void (*updateScreen)() = nullptr;            // SCR_UpdateScreen
    // A map that the server of another program plays. 0x1031F510 and in 0x10320530, 0x103039A0
    void (*loadLoadScreen)(const char *map, const char *gametype) = nullptr;
    const char *(*mapDisplayName)(const char *map) = nullptr;        // UI_GetMapDisplayName
    void (*setMap)(const char *map, const char *gametype) = nullptr; // UI_SetMap
    void (*restartForMap)() = nullptr;           // CL_ShutdownAll, Com_Restart, CL_InitRenderer
    void (*loadMapZone)(const char *map) = nullptr;
    const char *(*localize)(const char *reference) = nullptr; // SEH_SafeTranslateString
    void (*stopParty)() = nullptr; // after a disconnect: Party_StopParty of the lobby and the party
    // An out of band command that is not the client's: party commands. false: unknown.
    bool (*partyPacket)(const netadr_t &from, const NetArgs &args, msg_t *msg) = nullptr;
    void (*incomingVoice)(int32_t talker, const uint8_t (&frame)[10]) = nullptr; // Voice_IncomingVoiceData
    bool (*shouldSendVoice)(int32_t clientNum) = nullptr; // CL_ShouldSendPeerVoiceData, 0x102B1560
    bool (*isMuted)(int32_t clientNum) = nullptr;
    // The stats of the player: 8192 bytes (docs/CORE_BOOT.md, 5).
    const uint8_t *(*playerStats)() = nullptr;
};
void CL_SetEngine(const CLEngine &engine);

// ---- called by the engine ----

void CL_InitDvars();  // CL_InitOnceForAllClients, with the commands and those of the keys
void CL_Init();
void CL_Shutdown();
bool CL_IsInitialized();
void CL_RunOncePerFrame(int32_t msec); // cls.realtime
void CL_Frame(int32_t msec);
// The end of a frame in the game: a message goes out when it is time. Con_IsConsoleVisible, 0x10311BC0
void CL_EndGameFrame();
void CL_PacketEventLoop(); // Com_ClientPacketEvent, 0x103F91E0
bool CL_PacketEvent(const netadr_t &from, msg_t *msg, int32_t time);
void CL_MouseEvent(int32_t dx, int32_t dy); // when the menus do not use the mouse
void CL_Disconnect();
void CL_Disconnect_f(const NetArgs &args);
// The server of this program starts a map: CL_MapLoading, 0x1031F120
void CL_MapLoading();
// CL_ConnectFromParty, 0x103206E0, and the end of the command connect, 0x10311330
void CL_ConnectToServer(const NetSessionInfo &session, const netadr_t &adr);
// "connectIP" of the Client mod: asks for the session and connects.
void CL_ConnectToAddress(const netadr_t &adr);
connstate_t CL_GetConnectionState();
void CL_SetLogoState(bool shows);      // CA_LOGO, the same
void CL_SetCinematicState(bool plays); // CA_CINEMATIC; only when there is no connection
bool CL_IsLocalServer();
bool CL_IsNewMapAwaited(); // true once for each: the time to close the menus
const char *CL_ServerName();
const char *CL_ServerMessage(); // the last "print"
int32_t CL_ConnectPacketCount();
void CL_AddReliableCommand(const char *command);
void CL_ForwardCommandToServer(const char *text); // a command nobody knows
void CL_ShutdownCGame();
int32_t CL_GetLocalClientNum(); // clc.clientNum

// ---- called by the client game ----

void CL_SetPlayerType(int32_t type); // for the current user command and all after it
int32_t CL_GetPlayerType();
void CL_CreateGameCommand(); // before each prediction, 0x102FFD30
const char *CL_GetConfigString(int32_t index);
void CL_GetCurrentSnapshotNumber(int32_t *snapshotNumber, int32_t *serverTime);
// false: it is too old, or was never there.
bool CL_GetSnapshot(int32_t snapshotNumber, snapshot_t *snapshot);
// false: the client game has nothing to do with this one. The arguments are from CL_GetServerCommandArgs.
bool CL_CGameNeedsServerCommand(int32_t serverCommandNumber);
const NetArgs &CL_GetServerCommandArgs();
int32_t CL_GetServerCommandSequence();
int32_t CL_GetCurrentCmdNumber();
bool CL_GetUserCmd(int32_t cmdNumber, usercmd_t *cmd); // false: too old
int32_t CL_GetServerTime(); // the time to draw
void CL_SetUserCmdWeapons(int32_t weapon, int32_t offHandIndex);
void CL_SetUserCmdOrigin(const float *origin, const float *velocity, int32_t bobCycle, int32_t movementDir,
    int32_t serverTime); // of the prediction
void CL_SetUserCmdAimValues(const float *kickAngles);
void CL_SetFOVSensitivityScale(float scale);
void CL_CapTurnRate(float maxPitchSpeed, float maxYawSpeed); // degrees per second, 0: no limit
void CL_SetExtraButtons(uint32_t buttons); // for the next command
void CL_SetViewAngle(int32_t axis, float angle);
const float *CL_GetViewAngles();
void CL_SetADS(bool ads);
void CL_SetStance(int32_t stance); // 0 stand, 1 crouch, 2 prone
void CL_ResetStance();
int32_t CL_GetStance();
int32_t CL_GetPing();
bool CL_IsBreathHeld(); // +holdbreath

// ---- voice ----

constexpr int32_t VOICE_FRAME_BYTES = 10;
// One frame of the voice codec from the microphone.
void CL_AddVoiceFrame(const uint8_t (&frame)[VOICE_FRAME_BYTES]);

// ---- the list of local servers ----

struct CLServerInfo // 208 bytes at 0x11255DA8
{
    NetSessionInfo session;
    netadr_t adr;
    int32_t publicSlots;
    int32_t publicUsed;
    int32_t privateSlots;
    int32_t privateUsed;
    uint64_t nonce;
    int32_t netType;
    int32_t clients;
    int32_t maxClients;
    bool dirty;
    bool visible;
    int32_t friendlyFire;
    int32_t killcam;
    int32_t hardware;
    int32_t mod;
    int32_t minPing;
    int32_t maxPing;
    int32_t ping;
    char hostName[32];
    char mapName[32];
    char game[24];
    char gameType[16];
};
void CL_FindLocalServers(); // the command localservers
int32_t CL_GetServerCount();
CLServerInfo *CL_GetServer(int32_t index); // null out of range
void CL_SetServerVisible(int32_t index, bool visible); // also of a place that is still empty: the next server there gets it
void CL_SortServers(int32_t key, bool descending, int32_t *order, int32_t count); // 0 name, 1 map, 2 clients, 3 type, 4 ping

} // namespace qos
