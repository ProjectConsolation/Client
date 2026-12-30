#pragma once

// The client's own state. Offsets in comments are the DLL's.

#include "cl_public.h"

#include <memory>

namespace qos
{

constexpr int32_t STATS_BYTES = 8192;
constexpr int32_t STATS_PACKET = 1240;
constexpr int32_t STATS_PACKETS = 7;
constexpr int32_t PREDICTION_COUNT = 256;

struct outPacket_t
{
    int32_t cmdNumber;  // the last command in the message
    int32_t serverTime; // its time
    int32_t realtime;
};

// What a new gamestate clears. clientActive_t, 0x11A7AB80 (0x1FA9E4 bytes)
struct clientActive_t
{
    bool usingAds;             // 0x11A7AB8B
    int32_t timeoutCount;      // 0x11A7AB8C
    clSnapshot_t snap;         // 0x11A7AB90
    int32_t serverTime;        // 0x11A7DDE0: what is drawn
    int32_t oldServerTime;
    int32_t oldFrameServerTime;
    int32_t serverTimeDelta;   // 0x11A7DDEC: serverTime - realtime
    int32_t oldSnapServerTime;
    bool extrapolatedSnapshot;
    bool newSnapshots;
    gameState_t gameState;     // 0x11A7DDFC
    char mapname[64];          // 0x11A9FE00
    int32_t parseEntitiesNum;  // 0x11A9FE40: next in the ring
    int32_t parseClientsNum;
    int32_t mouseDx[2];
    int32_t mouseDy[2];
    int32_t mouseIndex;
    int32_t stanceHeld;        // 0x11A9FE5C: 1 the stance key is down, 2 +stance2 was tapped
    int32_t stance;            // 0 stand, 1 crouch, 2 prone
    int32_t stancePosition;    // when the key went down
    int32_t stanceTime;
    int32_t cgameUserCmdWeapon; // 0x11A9FE74
    int32_t cgameUserCmdOffHandIndex;
    float cgameFOVSensitivityScale;
    float cgameMaxPitchSpeed;
    float cgameMaxYawSpeed;
    float cgameKickAngles[3];
    float cgameOrigin[3];      // 0x11A9FE94
    float cgameVelocity[3];
    int32_t cgameBobCycle;
    int32_t cgameMovementDir;
    uint32_t cgameExtraButtons;
    int32_t cgamePredictedDataServerTime; // 0x11A9FEB8
    uint8_t playerType;        // 0x11A9FEBC
    float viewangles[3];       // 0x11A9FEC0
    int32_t serverId;          // 0x11A9FED0: sv_serverid
    usercmd_t cmds[CMD_BACKUP]; // 0x11ADFEE4
    int32_t cmdNumber;         // 0x11AE14E4
    ClientPredictedState_t predictions[PREDICTION_COUNT]; // 0x11AE14E8
    int32_t predictionIndex;   // 0x11AE38E8: the next one
    outPacket_t outPackets[PACKET_BACKUP];                // 0x11AE38EC
    clSnapshot_t snapshots[PACKET_BACKUP];                // 0x11AE3A6C
    entityState_t entityBaselines[MAX_GENTITIES];         // 0x11B483EC
    entityState_t parseEntities[MAX_PARSE_ENTITIES];      // 0x11B8F3EC
    clientState_t parseClients[MAX_PARSE_CLIENTS];        // 0x11C1D3EC
};

// What a disconnect clears. clientConnection_t, 0x111F45F8 (0x61570 bytes)
struct clientConnection_t
{
    connstate_t state;
    int32_t clientNum;          // 0x111F4600
    int32_t lastPacketSentTime;
    int32_t lastPacketTime;     // 0x111F4608
    netadr_t serverAddress;     // 0x111F460C
    int32_t connectTime;        // 0x111F4618: when the last connection packet went out
    int32_t connectPacketCount; // 0x111F461C
    char serverMessage[256];
    int32_t challenge;          // 0x111F4720
    int32_t checksumFeed;
    int32_t reliableSequence;   // 0x111F4728
    int32_t reliableAcknowledge;
    char reliableCommands[MAX_RELIABLE_COMMANDS][MAX_STRING_CHARS]; // 0x111F4730
    int32_t serverMessageSequence;                                  // 0x11214730
    int32_t serverCommandSequence;
    int32_t lastExecutedServerCommand;
    char serverCommands[MAX_RELIABLE_COMMANDS][MAX_STRING_CHARS]; // 0x1121473C
    int32_t timeDemoBaseTime; // 0x1123473C
    netchan_t netchan;        // 0x11234740
    uint8_t netchanOutgoingBuffer[MAX_CLIENT_MSGLEN];
    uint8_t netchanIncomingBuffer[MAX_MSGLEN]; // 0x11235560
    uint8_t statPacketsToSend;                 // 0x11255B48
    int32_t statPacketSendTime[STATS_PACKETS];
};

struct clientStatic_t // 0x11255C20
{
    char servername[256]; // 0x11255C28
    NetSessionInfo session; // 0x11255D28: of that server
    int32_t realFrametime; // 0x11255D70
    int32_t realtime;      // 0x11255D74
    bool initialized;      // 0x11A7AB81
    bool cgameInitialized; // 0x11A7AB89
    bool cgameCalled;      // 0x11A7AB8A
    bool invited;          // 0x11255B40
    bool mapPreloaded;     // 0x11A7AB82
    bool awaitsMap;        // 0x111CF14E: the server changes the map
    bool menusClosedForMap; // 0x10E271E7: done for that map
    bool disconnecting;    // a packet that cannot be sent is no error then
};

extern std::unique_ptr<clientActive_t> cl;
extern std::unique_ptr<clientConnection_t> clc;
extern clientStatic_t cls;
extern CLGame cl_game;
extern CLEngine cl_engine;

extern NetDvar cl_shownet, cl_shownuments, cl_showServerCommands, cl_showSend, cl_showTimeDelta, cl_nodelta,
    cl_maxpackets, cl_packetdup, cl_timeout, cl_connectTimeout, cl_connectionAttempts, cl_ingame, cl_mouseAccel,
    cl_freelook, cl_showMouseRate, cl_yawspeed, cl_pitchspeed, cl_anglespeedkey, cl_bypassMouseInput,
    cl_stanceHoldTime, m_pitch, m_yaw, m_forward, m_side, m_filter, input_viewSensitivity, input_invertPitch;
bool CL_DvarBool(const char *name);
int32_t CL_DvarInt(const char *name);

// ---- cl_main.cpp ----

void CL_ClearState();
void CL_InitCGame();
void CL_DownloadsComplete();
void CL_CheckForResend();
void CL_DispatchConnectionlessPacket(const netadr_t &from, const NetArgs &args, msg_t *msg, int32_t time);

// ---- cl_parse.cpp ----

void CL_ParseServerMessage(msg_t *msg);
void CL_SystemInfoChanged();

// ---- cl_cgame.cpp ----

void CL_SetCGameTime();
void CL_SavePredictedState();
const ClientPredictedState_t *CL_GetPredictedState(void *context, int32_t serverTime);

// ---- cl_input.cpp ----

void CL_InitInput();
void CL_CreateNewCommands();
bool CL_ReadyToSendPacket();
void CL_WritePacket();
void CL_ClearInput();
void CL_UpdateInputTime(); // the length of the frame for the keys

// ---- cl_voice.cpp ----

void CL_InitVoice();
void CL_VoicePacket(const netadr_t &from, msg_t *msg);
void CL_VoiceTestPacket(msg_t *msg);
void CL_RelayPacket(const netadr_t &from, const NetArgs &args, msg_t *msg);
void CL_WriteVoicePackets();
void CL_ClearVoice();

// ---- cl_serverlist.cpp ----

void CL_ServerInfoPacket(const netadr_t &from, msg_t *msg, int32_t time);
bool CL_CheckDirectQuery(const netadr_t &from, const char *info); // the answer to CL_ConnectToAddress
void CL_UpdateDirectQuery();
void CL_CancelDirectQuery();

} // namespace qos
