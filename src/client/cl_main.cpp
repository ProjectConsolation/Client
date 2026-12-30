// The connection to a server, from the first packet to the disconnect (cl_main_mp.cpp).

#include "cl_local.h"

#include "server/net_udp.h"
#include "server/sv_public.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

std::unique_ptr<clientActive_t> cl;
std::unique_ptr<clientConnection_t> clc;
clientStatic_t cls;
CLGame cl_game;
CLEngine cl_engine;

// jb_mp_s: 0x10320BE0
NetDvar cl_timeout =
    NetDvarFloat("cl_timeout", "10", 0, 3600, 0, "Seconds with no received packets until a timeout occurs");
NetDvar cl_connectTimeout =
    NetDvarFloat("cl_connectTimeout", "40", 0, 3600, 0, "Timeout time in seconds while connecting to a server");
NetDvar cl_connectionAttempts = NetDvarInt("cl_connectionAttempts", "5", 0, NET_DVAR_INT_MAX, 0,
    "Maximum number of connection attempts before aborting");
NetDvar cl_shownet = NetDvarInt("cl_shownet", "0", -2, 4, 0, "Display network debugging information");
NetDvar cl_shownuments = NetDvarBool("cl_shownuments", false, 0, "Show the number of entities");
NetDvar cl_showServerCommands =
    NetDvarBool("cl_showServerCommands", false, 0, "Enable debugging information for server commands");
NetDvar cl_showSend = NetDvarBool("cl_showSend", false, 0, "Enable debugging information for sent commands");
NetDvar cl_showTimeDelta = NetDvarBool("cl_showTimeDelta", false, 0, "Enable debugging information for time delta");
NetDvar cl_yawspeed = NetDvarFloat("cl_yawspeed", "30", -NET_DVAR_ANY, NET_DVAR_ANY, 0,
    "Max yaw speed in degrees for game pad and keyboard");
NetDvar cl_pitchspeed =
    NetDvarFloat("cl_pitchspeed", "10", -NET_DVAR_ANY, NET_DVAR_ANY, 0, "Max pitch speed in degrees for game pad");
NetDvar cl_anglespeedkey = NetDvarFloat("cl_anglespeedkey", "1.5", 0, NET_DVAR_ANY, 0,
    "Multiplier for max angle speed for game pad and keyboard");
NetDvar cl_maxpackets = NetDvarInt("cl_maxpackets", "30", 15, 100, 0, "Maximum number of packets sent per frame");
NetDvar cl_packetdup = NetDvarInt("cl_packetdup", "2", 0, 5, 0, "Enable packet duplication");
NetDvar cl_mouseAccel = NetDvarFloat("cl_mouseAccel", "0", 0, 100, NET_DVAR_ARCHIVE, "Mouse acceleration");
NetDvar cl_freelook = NetDvarBool("cl_freelook", true, NET_DVAR_ARCHIVE, "Enable looking with mouse");
NetDvar cl_showMouseRate =
    NetDvarBool("cl_showmouserate", false, 0, "Print mouse rate debugging information to the console");
NetDvar cl_bypassMouseInput =
    NetDvarBool("cl_bypassMouseInput", false, 0, "Bypass UI mouse input and send directly to the game");
NetDvar cl_ingame = NetDvarBool("cl_ingame", false, NET_DVAR_ROM, "True if the game is active");
NetDvar m_pitch = NetDvarFloat("m_pitch", "0.022", -1, 1, 0, "Default pitch");
NetDvar m_yaw = NetDvarFloat("m_yaw", "0.022", -1, 1, 0, "Default yaw");
NetDvar m_forward = NetDvarFloat("m_forward", "0.25", -1, 1, 0, "Forward speed in units per second");
NetDvar m_side = NetDvarFloat("m_side", "0.25", -1, 1, 0, "Sideways motion in units per second");
NetDvar m_filter = NetDvarBool("m_filter", false, 0, "Allow mouse movement smoothing");
NetDvar input_viewSensitivity =
    NetDvarFloat("input_viewSensitivity", "5", 0.01, 30, NET_DVAR_ARCHIVE, "Mouse sensitivity");
NetDvar input_invertPitch = NetDvarBool("input_invertPitch", false, NET_DVAR_ARCHIVE, "Invert gamepad pitch");
static NetDvar cl_systemlink = NetDvarBool("systemlink", false, 0, "Current game is a system link game");
static NetDvar cl_splitscreen = NetDvarBool("splitscreen", false, 0, "Current game is a splitscreen game");
static NetDvar cl_onlinegame = NetDvarBool("onlinegame", false, 0,
    "Current game is an online game with stats, custom classes, unlocks");
static NetDvar cl_maxPing = NetDvarInt("cl_maxPing", "800", 20, 2000, 0, "Maximum ping for the client");
static NetDvar cl_name = NetDvarString("name", "Unknown Soldier", NET_DVAR_USERINFO, "Player name");
static NetDvar cl_rate =
    NetDvarInt("rate", "20000", 1000, NET_DVAR_INT_MAX, NET_DVAR_USERINFO, "Player's preferred baud rate");
static NetDvar cl_snaps = NetDvarInt("snaps", "20", 1, 30, NET_DVAR_USERINFO, "Snapshot rate");

constexpr int32_t RETRANSMIT_TIMEOUT = 3000;
constexpr int32_t STATS_TIMEOUT = 100;
constexpr int32_t LONG_AGO = -99999;

void CL_SetGame(const CLGame &game)
{
    static_assert(sizeof(CLGame) % sizeof(void *) == 0);
    const void *functions[sizeof(CLGame) / sizeof(void *)];
    memcpy(functions, &game, sizeof(game));
    for (const void *function : functions)
    {
        if (!function)
            Net_Error(NET_ERR_FATAL, "CL_SetGame: a function is missing");
    }
    cl_game = game;
}

void CL_SetEngine(const CLEngine &engine)
{
    static_assert(sizeof(CLEngine) % sizeof(void *) == 0);
    const void *functions[sizeof(CLEngine) / sizeof(void *)];
    memcpy(functions, &engine, sizeof(engine));
    for (const void *function : functions)
    {
        if (!function)
            Net_Error(NET_ERR_FATAL, "CL_SetEngine: a function is missing");
    }
    cl_engine = engine;
}

int32_t CL_DvarInt(const char *name)
{
    return atoi(net_host.dvarString(name));
}

bool CL_DvarBool(const char *name)
{
    return CL_DvarInt(name) != 0;
}

void CL_SetCinematicState(bool plays)
{
    if (clc->state <= CA_LOGO)
        clc->state = plays ? CA_CINEMATIC : CA_DISCONNECTED;
}

void CL_SetLogoState(bool shows)
{
    if (clc->state <= CA_LOGO)
        clc->state = shows ? CA_LOGO : CA_DISCONNECTED;
}

connstate_t CL_GetConnectionState()
{
    return clc ? clc->state : CA_DISCONNECTED;
}

bool CL_IsInitialized()
{
    return cls.initialized;
}

// True once for each map. In 0x1044F670
bool CL_IsNewMapAwaited()
{
    if (cls.awaitsMap && cls.menusClosedForMap)
        return false;
    cls.menusClosedForMap = cls.awaitsMap;
    return cls.awaitsMap;
}

bool CL_IsLocalServer()
{
    return !Net_StrICmp(cls.servername, "localhost");
}

const char *CL_ServerName()
{
    return cls.servername;
}

const char *CL_ServerMessage()
{
    return clc->serverMessage;
}

int32_t CL_ConnectPacketCount()
{
    return clc->connectPacketCount;
}

int32_t CL_GetLocalClientNum()
{
    return clc->clientNum;
}

// ---------------------------------------------------------------------------------------------------------------------
// Commands to the server

// jb_mp_s: 0x1031D720
void CL_AddReliableCommand(const char *command)
{
    if (clc->reliableSequence - clc->reliableAcknowledge > MAX_RELIABLE_COMMANDS)
        Net_Error(NET_ERR_DROP, "EXE_ERR_CLIENT_CMD_OVERFLOW");
    ++clc->reliableSequence;
    MSG_WriteReliableCommandToBuffer(
        command, clc->reliableCommands[clc->reliableSequence & (MAX_RELIABLE_COMMANDS - 1)]);
}

// jb_mp_s: 0x1031D850
void CL_ForwardCommandToServer(const char *text)
{
    const NetArgs args(text);
    if (*args[0] == '-')
        return;
    if (clc->state < CA_CONNECTED || *args[0] == '+')
    {
        Net_Printf(NET_CHANNEL_CLIENT, "Unknown command \"%s\"\n", args[0]);
        return;
    }
    CL_AddReliableCommand(args.Count() > 1 ? text : args[0]);
}

// jb_mp_s: 0x1031D7C0
static void CL_ForwardToServer_f(const NetArgs &args)
{
    if (clc->state != CA_ACTIVE)
    {
        Net_Printf(NET_CHANNEL_DONTFILTER, "Not connected to a server.\n");
        return;
    }
    if (args.Count() < 2)
        return;
    char text[MAX_STRING_CHARS];
    args.Join(1, text, sizeof(text));
    CL_AddReliableCommand(text);
}

// Dvar_InfoString for the user info: the dvars and what the profile and Xbox LIVE know of the player.
// jb_mp_s: 0x103ED3E0
static void GetUserinfo(char (&userinfo)[MAX_INFO_STRING])
{
    const NetIdentity &identity = Net_GetIdentity();
    Net_StrCpy(userinfo, Dvar_InfoString(NET_DVAR_USERINFO));
    if (identity.name[0])
        Info_SetValueForKey(userinfo, "name", identity.name);
    Info_SetValueForKey(userinfo, "clanAbbrev", identity.clanAbbrev);
    char text[73];
    char xuid[17];
    Net_IdToString(identity.xuid, xuid);
    Info_SetValueForKey(userinfo, "xuid", xuid);
    Net_Sprintf(text, "%i", identity.natType);
    Info_SetValueForKey(userinfo, "natType", text);
    // SUQOS: DEVIATION - for a SUQOS server. The original gets it from XNet, and ignores the key.
    NET_XnAddrToString(identity.address, text);
    Info_SetValueForKey(userinfo, "xnaddr", text);
}

// jb_mp_s: 0x1031D780
static void CheckUserinfo()
{
    if (clc->state < CA_CONNECTING || CL_DvarInt("cl_paused")
        || !(net_host.dvarModifiedFlags() & NET_DVAR_USERINFO))
        return;
    char userinfo[MAX_INFO_STRING];
    GetUserinfo(userinfo);
    char command[MAX_STRING_CHARS + 16];
    Net_Sprintf(command, "userinfo \"%s\"", static_cast<const char *>(userinfo));
    CL_AddReliableCommand(command);
    net_host.clearDvarModifiedFlags(NET_DVAR_USERINFO);
}

// ---------------------------------------------------------------------------------------------------------------------
// Connecting

// jb_mp_s: 0x1031CC90
void CL_ClearState()
{
    memset(cl.get(), 0, sizeof(clientActive_t));
    cl->playerType = 1;
    cl->cgameFOVSensitivityScale = 1.0f; // until the client game sets it
}

// A stats packet that was never sent, or the one that went out first. -1: none. jb_mp_s: 0x1031C960
static int32_t NextStatsPacket()
{
    int32_t oldest = -1;
    for (int32_t i = 0; i < STATS_PACKETS; ++i)
    {
        if (!(clc->statPacketsToSend & 1 << i))
            continue;
        if (!clc->statPacketSendTime[i])
            return i;
        if (oldest < 0 || clc->statPacketSendTime[i] < clc->statPacketSendTime[oldest])
            oldest = i;
    }
    return oldest;
}

static void SendStats()
{
    const int32_t packet = NextStatsPacket();
    if (packet < 0)
        return;
    uint8_t data[MAX_CLIENT_MSGLEN];
    msg_t msg;
    MSG_Init(&msg, data, sizeof(data));
    MSG_WriteString(&msg, "stats");
    MSG_WriteByte(&msg, packet);
    const int32_t start = STATS_PACKET * packet;
    MSG_WriteData(&msg, cl_engine.playerStats() + start,
        STATS_BYTES - start < STATS_PACKET ? STATS_BYTES - start : STATS_PACKET);
    clc->statPacketSendTime[packet] = cls.realtime;
    clc->lastPacketSentTime = cls.realtime;
    if (!NET_OutOfBandData(NS_CLIENT1, clc->serverAddress, {data, static_cast<size_t>(msg.cursize)}))
        Net_Error(NET_ERR_DROP, "EXE_DISCONNECTED");
}

static void SendConnect()
{
    char userinfo[MAX_INFO_STRING];
    GetUserinfo(userinfo);
    const auto setInt = [&](const char *key, int32_t value) {
        char text[16];
        Net_Sprintf(text, "%i", value);
        Info_SetValueForKey(userinfo, key, text);
    };
    setInt("protocol", msg_protocolVersion);
    setInt("challenge", clc->challenge);
    setInt("invited", cls.invited);

    char packet[MAX_INFO_STRING + 16];
    const int32_t length = Net_Sprintf(packet, "connect \"%s\"", static_cast<const char *>(userinfo));
    if (!NET_OutOfBandData(NS_CLIENT1, clc->serverAddress,
            {reinterpret_cast<const uint8_t *>(packet), static_cast<size_t>(length)}))
        Net_Error(NET_ERR_DROP, "EXE_DISCONNECTED");
    net_host.clearDvarModifiedFlags(NET_DVAR_USERINFO);
}

// Sends the packet of this state again until there is an answer. jb_mp_s: 0x1031ED30
void CL_CheckForResend()
{
    if (clc->state == CA_SENDINGSTATS)
    {
        if (cls.realtime - clc->lastPacketSentTime < STATS_TIMEOUT)
            return;
    }
    else if (clc->state == CA_CHALLENGING || clc->state == CA_CONNECTING)
    {
        if (cls.realtime - clc->connectTime < RETRANSMIT_TIMEOUT)
            return;
    }
    else
        return;

    ++clc->connectPacketCount;
    clc->connectTime = cls.realtime;
    if (clc->state == CA_SENDINGSTATS)
        SendStats();
    else if (clc->state == CA_CONNECTING)
        SendConnect();
    else if (!NET_OutOfBandPrint(NS_CLIENT1, clc->serverAddress, "getchallenge"))
        Net_Error(NET_ERR_DROP, "EXE_DISCONNECTED");
}

static void SetConnecting(connstate_t state, const netadr_t &adr, const NetSessionInfo &session, int32_t connectTime)
{
    clc->state = state;
    clc->serverAddress = adr;
    clc->connectTime = connectTime;
    clc->connectPacketCount = 0;
    cl->timeoutCount = 0;
    cls.session = session;
}

// jb_mp_s: 0x1031F120
void CL_MapLoading()
{
    if (!cls.initialized)
        return;
    cl_engine.fadeOutSounds();
    cl_engine.setKeyCatchers(0);
    cls.awaitsMap = true;
    cls.menusClosedForMap = false;
    // The command map alone starts a system link game.
    if (!cl_onlinegame.Enabled() && !cl_systemlink.Enabled() && !cl_splitscreen.Enabled())
        cl_systemlink.Set(1);

    if (clc->state >= CA_CONNECTED && CL_IsLocalServer())
    {
        // The next map of our own server.
        clc->state = CA_CONNECTED;
        clc->serverMessage[0] = 0;
        memset(&cl->gameState, 0, sizeof(cl->gameState));
        clc->lastPacketSentTime = -9999; // at once
    }
    else
    {
        net_host.setDvar("nextmap", "");
        CL_Disconnect();
        Net_StrCpy(cls.servername, "localhost");
        cl_engine.closeMenus();
        cls.invited = true;
        SetConnecting(CA_CONNECTING, NET_LoopbackAdr(), Net_GetSession(), cls.realtime - RETRANSMIT_TIMEOUT);
        CL_CheckForResend();
    }
    cl_engine.stopSounds();
}

// jb_mp_s: 0x103206E0, 0x10311330
void CL_ConnectToServer(const NetSessionInfo &session, const netadr_t &adr)
{
    if (adr.type == NA_BAD)
        Net_Error(NET_ERR_DROP, "EXE_HOSTUNREACH");
    CL_CancelDirectQuery();
    cl_engine.stopSounds();
    clc->serverMessage[0] = 0;
    cls.awaitsMap = false;
    if (SV_IsRunning())
        SV_KillServer(nullptr);
    SV_Frame(0);
    cl_engine.fadeOutSounds();
    CL_Disconnect();
    if (NET_IsSameMachine(session.host, Net_GetIdentity().address))
        Net_StrCpy(cls.servername, "localhost");
    else
        Net_StrCpy(cls.servername, NET_AdrToString(adr)); // "Remote Xbox 360" in the DLL
    cls.mapPreloaded = false;
    SetConnecting(CA_CHALLENGING, adr, session, LONG_AGO);
    NET_SetPeerSession(adr, session.id);
    Net_Printf(NET_CHANNEL_CLIENT, "%s resolved to %s\n", cls.servername, NET_AdrToString(adr));
    cl_engine.closeMenus();
    cl_engine.setKeyCatchers(cl_engine.getKeyCatchers() & KEYCATCH_CONSOLE);
}

// jb_mp_s: 0x103115E0
static void CL_Connect_f(const NetArgs &args)
{
    if (args.Count() != 7)
    {
        Net_Printf(NET_CHANNEL_DONTFILTER,
            "usage: connect [xnaddr] [xnkey] [xnkid] [numPublicSlots] [numPrivateSlots] [nonce]\n");
        return;
    }
    NetSessionInfo session = {};
    if (!NET_StringToXnAddr(args[1], &session.host))
    {
        Net_Printf(NET_CHANNEL_DONTFILTER, "connect: bad xnaddr\n");
        return;
    }
    uint32_t key[4] = {};
    sscanf_s(args[2], "%8x%8x%8x%8x", &key[0], &key[1], &key[2], &key[3]);
    memcpy(&session.key, key, sizeof(key));
    const uint64_t id = Net_StringToId(args[3]);
    memcpy(&session.id, &id, sizeof(id));
    // The numbers of places and the nonce were for XSessionCreate.
    CL_ConnectToServer(session, NET_XnAddrToAdr(session.host));
}

// SUQOS: DEVIATION - "connectIP <address>[:port]" of the Client mod.
static void CL_ConnectIP_f(const NetArgs &args)
{
    netadr_t adr;
    if (args.Count() == 2 && !Net_StrICmp(args[1], "cancel"))
    {
        CL_CancelDirectQuery();
        return;
    }
    if (args.Count() != 2 || !NET_StringToAdr(args[1], &adr) || adr.type != NA_IP)
    {
        Net_Printf(NET_CHANNEL_DONTFILTER, "connectIP <IPv4>:<port> (default port 1000); connectIP cancel\n");
        return;
    }
    CL_ConnectToAddress(adr);
}

// jb_mp_s: 0x1031D6C0
static void CL_Reconnect_f(const NetArgs &)
{
    if (!cls.servername[0] || CL_IsLocalServer())
    {
        Net_Printf(NET_CHANNEL_DONTFILTER, "Can't reconnect to localhost.\n");
        return;
    }
    // The DLL runs "connect" with a name that its own connect refuses.
    const NetSessionInfo session = cls.session;
    netadr_t adr;
    if (NET_StringToAdr(cls.servername, &adr))
        CL_ConnectToServer(session, adr);
}

// ---------------------------------------------------------------------------------------------------------------------
// The end of a connection

// jb_mp_s: 0x1031E1E0
void CL_Disconnect()
{
    if (!cls.initialized)
        return;
    const bool wasConnected = clc->state >= CA_CHALLENGING;
    if (clc->state >= CA_CONNECTED && clc->reliableSequence - clc->reliableAcknowledge <= MAX_RELIABLE_COMMANDS)
    {
        // Three times, because we do not wait for an answer.
        cls.disconnecting = true;
        CL_AddReliableCommand("disconnect");
        for (int32_t i = 0; i < 3; ++i)
            CL_WritePacket();
        cls.disconnecting = false;
    }
    CL_ClearState();
    CL_ClearVoice();
    if (clc->state >= CA_CONNECTED)
        memset(clc.get(), 0, sizeof(clientConnection_t));
    clc->state = CA_DISCONNECTED;
    if (!wasConnected)
        return;
    cl_engine.setKeyCatchers(cl_engine.getKeyCatchers() & KEYCATCH_CONSOLE);
    net_host.setDvar("sv_disableClientConsole", "0");
    if (!cl_onlinegame.Enabled() && !SV_IsRunning())
    {
        Net_Printf(NET_CHANNEL_CLIENT, "CL_Disconnect was called, calling Party_StopParty\n");
        cl_engine.stopParty();
    }
}

// jb_mp_s: 0x1031E840
void CL_Disconnect_f(const NetArgs &)
{
    const bool wasConnected = clc->state > CA_LOGO;
    CL_Disconnect();
    cl_engine.stopParty();
    if (wasConnected)
        Net_Error(NET_ERR_DISCONNECT, "PLATFORM_DISCONNECTED_FROM_SERVER");
}

// jb_mp_s: 0x1031F810
[[noreturn]] static void ServerTimedOut()
{
    const bool drop = !cl_onlinegame.Enabled() || CL_DvarBool("xblive_rankedmatch") || clc->state >= CA_ACTIVE;
    Net_Error(drop ? NET_ERR_DROP : NET_ERR_DISCONNECT, "EXE_ERR_SERVER_TIMEOUT");
}

// Too long means in more than a few frames, so that a breakpoint or a long load does not count.
// jb_mp_s: 0x1031F8D0
static void CheckTimeout()
{
    if (clc->state < CA_CHALLENGING)
    {
        cl->timeoutCount = 0;
        return;
    }
    const auto isSilent = [](const NetDvar &seconds) {
        return clc->lastPacketTime > 0
            && static_cast<float>(cls.realtime - clc->lastPacketTime) > seconds.Float() * 1000.0f;
    };
    const bool paused = CL_DvarInt("cl_paused") && CL_DvarInt("sv_paused");
    const bool connecting = clc->state >= CA_CONNECTING && clc->state <= CA_PRIMED;
    if ((!paused && clc->state == CA_ACTIVE && isSilent(cl_timeout)) || (connecting && isSilent(cl_connectTimeout)))
    {
        if (++cl->timeoutCount > 5)
            ServerTimedOut();
        return;
    }
    if (clc->state == CA_CHALLENGING && !clc->lastPacketTime
        && clc->connectPacketCount > cl_connectionAttempts.Int())
    {
        if (++cl->timeoutCount > 2)
            ServerTimedOut();
        return;
    }
    cl->timeoutCount = 0;
}

[[noreturn]] static void DisconnectError(const char *reason) // 0x1031F890
{
    char text[MAX_STRING_CHARS];
    char reasonText[MAX_STRING_CHARS];
    Net_StrCpy(reasonText, cl_engine.localize(reason));
    const char *format = cl_engine.localize("EXE_SERVERDISCONNECTREASON");
    // The text has the reason at &&1.
    const char *place = strstr(format, "&&1");
    if (place)
    {
        Net_Sprintf(text, "%.*s%s%s", static_cast<int32_t>(place - format), format,
            static_cast<const char *>(reasonText), place + 3);
    }
    else
        Net_StrCpy(text, format);
    Net_Error(NET_ERR_SERVERDISCONNECT, "%s", static_cast<const char *>(text));
}

// jb_mp_s: 0x1031F9E0
static void DisconnectPacket(const netadr_t &from, const char *reason)
{
    if (clc->state < CA_CHALLENGING || !NET_CompareAdr(from, clc->netchan.remoteAddress))
        return;
    if (*reason)
        DisconnectError(reason);
    Net_Error(NET_ERR_DROP, "EXE_SERVER_DISCONNECTED");
}

// ---------------------------------------------------------------------------------------------------------------------
// Out of band packets

static void SetupNetchan(const netadr_t &from)
{
    Netchan_Setup(NS_CLIENT1, &clc->netchan, from, clc->netchanOutgoingBuffer, sizeof(clc->netchanOutgoingBuffer),
        clc->netchanIncomingBuffer, sizeof(clc->netchanIncomingBuffer));
}

static bool IsFromServer(const netadr_t &from) // of the connection that is being made
{
    return NET_CompareBaseAdr(from, clc->serverAddress);
}

// jb_mp_s: 0x1031F600
static void SetupForNewServerMap(const char *map, const char *gametype)
{
    Net_Printf(NET_CHANNEL_CLIENT, "Server changing map %s, gametype %s\n", map, gametype);
    // SUQOS: DEVIATION - the map is loaded when the gamestate comes, not already here (cl_useMapPreloading).
    cls.mapPreloaded = false;
    cls.awaitsMap = true;
    cls.menusClosedForMap = false;
    cl_engine.setMap(map, gametype);
    cl_engine.updateScreen();
}

// jb_mp_s: 0x1031FC70
void CL_DispatchConnectionlessPacket(const netadr_t &from, const NetArgs &args, msg_t *msg, int32_t time)
{
    const char *command = args[0];
    const auto is = [command](const char *name) { return !Net_StrICmp(command, name); };
    if (is("v"))
        CL_VoicePacket(from, msg);
    else if (is("vt"))
        CL_VoiceTestPacket(msg);
    else if (is("relay"))
        CL_RelayPacket(from, args, msg);
    else if (cl_engine.partyPacket(from, args, msg))
        return;
    else if (is("challengeResponse"))
    {
        if (clc->state != CA_CHALLENGING)
        {
            Net_Printf(NET_CHANNEL_CLIENT, "Unwanted challenge response received.  Ignored.\n");
            return;
        }
        // SUQOS: DEVIATION - the DLL takes the answer of anybody and goes on with that address.
        if (!IsFromServer(from))
            return;
        clc->challenge = args.Int(1);
        clc->state = CA_CONNECTING;
        clc->connectPacketCount = 0;
        clc->connectTime = LONG_AGO;
        clc->serverAddress = from;
        Net_DPrintf(NET_CHANNEL_CLIENT, "challenge: %d\n", clc->challenge);
    }
    else if (is("connectResponse"))
    {
        if (clc->state >= CA_CONNECTED)
        {
            Net_Printf(NET_CHANNEL_CLIENT, "Dup connect received.  Ignored.\n");
            return;
        }
        if (clc->state != CA_CONNECTING)
        {
            Net_Printf(NET_CHANNEL_CLIENT, "connectResponse packet while not connecting.  Ignored.\n");
            return;
        }
        if (!IsFromServer(from))
            return;
        SetupNetchan(from);
        clc->lastPacketTime = cls.realtime;
        clc->state = CA_SENDINGSTATS;
        memset(clc->statPacketSendTime, 0, sizeof(clc->statPacketSendTime));
        clc->statPacketsToSend = (1 << STATS_PACKETS) - 1;
        clc->lastPacketSentTime = -9999;
    }
    else if (is("statResponse"))
    {
        if (clc->state != CA_SENDINGSTATS)
        {
            Net_Printf(NET_CHANNEL_CLIENT,
                clc->state > CA_SENDINGSTATS ? "Dup statResponse received.  Ignored.\n"
                                             : "statResponse packet while not syncing stats.  Ignored.\n");
            return;
        }
        if (!IsFromServer(from))
            return;
        SetupNetchan(from);
        clc->statPacketsToSend = args.Int(1) & ((1 << STATS_PACKETS) - 1);
        if (!clc->statPacketsToSend)
            clc->state = CA_CONNECTED;
        clc->lastPacketTime = cls.realtime;
        clc->lastPacketSentTime = -9999;
    }
    else if (is("infoResponse"))
        CL_ServerInfoPacket(from, msg, time);
    else if (is("disconnect"))
        DisconnectPacket(from, args[1]);
    else if (is("echo"))
        NET_OutOfBandPrint(NS_CLIENT1, from, args[1]);
    else if (is("print"))
    {
        char text[BIG_INFO_STRING];
        MSG_ReadBigString(msg, text);
        Net_StrCpy(clc->serverMessage, text);
    }
    else if (is("error"))
    {
        if (clc->state == CA_DISCONNECTED || !IsFromServer(from))
            return;
        char text[BIG_INFO_STRING];
        MSG_ReadBigString(msg, text);
        Net_Error(NET_ERR_DROP, "%s", static_cast<const char *>(text));
    }
    else if (is("loadingnewmap"))
    {
        if (!IsFromServer(from))
            return;
        char map[MAX_STRING_CHARS];
        char gametype[MAX_STRING_CHARS];
        MSG_ReadStringLine(msg, map);
        MSG_ReadStringLine(msg, gametype);
        SetupForNewServerMap(map, gametype);
        clc->state = CA_CONNECTED;
    }
    // statusResponse and keyAuthorize are read and ignored by the DLL.
}

// jb_mp_s: 0x103203E0
static void ConnectionlessPacket(const netadr_t &from, msg_t *msg, int32_t time)
{
    MSG_BeginReading(msg);
    MSG_ReadLong(msg);
    netProfileInfo_t *prof = NetProf_OutOfBand(NS_CLIENT1);
    NetProf_PrepProfiling(prof);
    if (NetProf_IsEnabled())
        NetProf_AddPacket(&prof->recieve, msg->cursize, false);
    char line[MAX_STRING_CHARS];
    MSG_ReadStringLine(msg, line);
    if (CL_DvarInt("showpackets"))
        Net_Printf(NET_CHANNEL_SYSTEM, "recv: %s->'%s'\n", NET_AdrToString(from), line);
    CL_DispatchConnectionlessPacket(from, NetArgs(line), msg, time);
}

// jb_mp_s: 0x10321FF0
bool CL_PacketEvent(const netadr_t &from, msg_t *msg, int32_t time)
{
    if (NET_IsOutOfBand(*msg))
    {
        ConnectionlessPacket(from, msg, time);
        return true;
    }
    if (clc->state < CA_CONNECTED)
    {
        Net_DPrintf(NET_CHANNEL_CLIENT, "%s: Got msg sequence but clc->state is < CA_CONNECTED\n",
            NET_AdrToString(from));
        return false;
    }
    if (msg->cursize < 4)
    {
        Net_Printf(NET_CHANNEL_CLIENT, "%s: Runt packet\n", NET_AdrToString(from));
        return true;
    }
    // SUQOS: DEVIATION - on XNet only members of the session can send. Here everybody can.
    if (!NET_CompareAdr(from, clc->netchan.remoteAddress))
        return false;
    clc->lastPacketTime = cls.realtime;
    if (!Netchan_Process(&clc->netchan, msg))
        return false;

    const int32_t oldMessageSequence = clc->serverMessageSequence;
    const int32_t oldAcknowledge = clc->reliableAcknowledge;
    clc->serverMessageSequence = clc->netchan.incomingSequence;
    clc->reliableAcknowledge = MSG_ReadLong(msg);
    if (clc->reliableAcknowledge < clc->reliableSequence - MAX_RELIABLE_COMMANDS)
    {
        clc->reliableAcknowledge = clc->reliableSequence;
        return false;
    }
    CL_ParseServerMessage(msg);
    if (!msg->overflowed)
        return true;
    Net_DPrintf(NET_CHANNEL_CLIENT, "ignoring illegible message\n");
    clc->serverMessageSequence = oldMessageSequence;
    clc->reliableAcknowledge = oldAcknowledge;
    return false;
}

// jb_mp_s: 0x103F91E0
void CL_PacketEventLoop()
{
    static uint8_t data[MAX_MSGLEN];
    netadr_t from;
    msg_t msg;
    MSG_Init(&msg, data, sizeof(data));
    if (!cls.initialized)
        return;
    while (NET_GetLoopPacket(NS_CLIENT1, &from, &msg))
        CL_PacketEvent(from, &msg, net_host.milliseconds());
    while (NET_GetForwardedPacket(&from, &msg))
        CL_PacketEvent(from, &msg, net_host.milliseconds());
    while (!SV_IsRunning() && Sys_GetPacket(&from, &msg)) // otherwise the server reads the socket
        CL_PacketEvent(from, &msg, net_host.milliseconds());
}

// ---------------------------------------------------------------------------------------------------------------------
// The map

void CL_ShutdownCGame() // in 0x1031E930
{
    if (!cls.cgameCalled)
        return;
    cl_game.shutdown();
    cls.cgameCalled = false;
    cls.cgameInitialized = false;
}

static void GetServerMap(char (&map)[64], char (&gametype)[64])
{
    const char *info = CL_GetConfigString(SV_CS_SERVERINFO);
    Net_StrCpy(map, Info_ValueForKey(info, "mapname"));
    Net_StrCpy(gametype, Info_ValueForKey(info, "g_gametype"));
}

// jb_mp_s: 0x103039A0
void CL_InitCGame()
{
    const int32_t start = net_host.milliseconds();
    cl_engine.fadeOutSounds();
    char map[64];
    char gametype[64];
    GetServerMap(map, gametype);
    if (!SV_IsRunning())
        net_host.setDvar("mapname", map);
    Net_Sprintf(cl->mapname, "maps/mp/%s.d3dbsp", static_cast<const char *>(map));
    if (!SV_IsRunning() && !cls.mapPreloaded)
        cl_engine.loadMapZone(map);
    clc->state = CA_LOADING;
    Net_Printf(NET_CHANNEL_CLIENT, "Setting state to CA_LOADING in CL_InitCGame\n");
    cls.cgameCalled = true;
    cls.awaitsMap = false;
    cl_game.init(clc->serverMessageSequence, clc->lastExecutedServerCommand, clc->clientNum);
    cls.cgameInitialized = true;
    // SUQOS: DEVIATION - the DLL waits for the adverts here, at most 3 seconds.
    clc->state = CA_PRIMED;
    Net_Printf(NET_CHANNEL_CLIENT, "CL_InitCGame: %5.2f seconds\n", (net_host.milliseconds() - start) / 1000.0);
    cl_engine.clearMessages();
}

// jb_mp_s: 0x10320530
void CL_DownloadsComplete()
{
    clc->state = CA_LOADING;
    Net_Printf(NET_CHANNEL_CLIENT, "Setting state to CA_LOADING in CL_DownloadsComplete\n");
    if (SV_IsRunning() || cls.mapPreloaded)
    {
        if (cls.cgameInitialized)
            return;
    }
    else
    {
        char map[64];
        char gametype[64];
        GetServerMap(map, gametype);
        cl_engine.loadLoadScreen(map, gametype);
        cl_engine.updateScreen();
        CL_ShutdownCGame();
        cl_engine.restartForMap();
        cl_engine.updateScreen();
    }
    net_host.setDvar("cl_paused", "0");
    CL_InitCGame();
    for (int32_t i = 0; i < 3; ++i)
        CL_WritePacket();
}

// ---------------------------------------------------------------------------------------------------------------------
// The frame

// jb_mp_s: 0x1031F6A0
void CL_RunOncePerFrame(int32_t msec)
{
    cls.realtime += msec;
    cls.realFrametime = msec;
    CL_UpdateInputTime();
}

// jb_mp_s: 0x1031FA80
void CL_Frame(int32_t)
{
    if (!cls.initialized)
        return;
    if (!cl->playerType)
        cl->playerType = 1;
    CL_WriteVoicePackets();
    CheckUserinfo();
    CL_CheckForResend();
    CL_UpdateDirectQuery();
    CheckTimeout();
    if (cl_ingame.Enabled() != (clc->state == CA_ACTIVE)) // 0x1031CC50
        cl_ingame.Set(clc->state == CA_ACTIVE);
    CL_SetCGameTime();
    // In the game the commands are made with the frame that is drawn.
    if (clc->state >= CA_CONNECTED && clc->state != CA_ACTIVE)
        CL_CreateNewCommands();
    if (clc->state >= CA_CONNECTED && clc->state < CA_ACTIVE && CL_ReadyToSendPacket())
        CL_WritePacket();
}

void CL_EndGameFrame()
{
    if (clc->state == CA_ACTIVE && CL_ReadyToSendPacket())
        CL_WritePacket();
}

// ---------------------------------------------------------------------------------------------------------------------
// Start and end

static void CL_Configstrings_f(const NetArgs &) // 0x1031D170
{
    if (clc->state != CA_ACTIVE)
    {
        Net_Printf(NET_CHANNEL_DONTFILTER, "Not connected to a server.\n");
        return;
    }
    for (int32_t i = 0; i < MAX_CONFIGSTRINGS; ++i)
    {
        if (cl->gameState.stringOffsets[i])
            Net_Printf(NET_CHANNEL_DONTFILTER, "%4i: %s\n", i, CL_GetConfigString(i));
    }
}

static void CL_Clientinfo_f(const NetArgs &) // 0x1031D650
{
    Net_Printf(NET_CHANNEL_DONTFILTER, "--------- Client Information ---------\n");
    Net_Printf(NET_CHANNEL_DONTFILTER, "state: %i\n", static_cast<int32_t>(clc->state));
    Net_Printf(NET_CHANNEL_DONTFILTER, "Server: %s\n", cls.servername);
    Net_Printf(NET_CHANNEL_DONTFILTER, "User info settings:\n");
    char userinfo[MAX_INFO_STRING];
    GetUserinfo(userinfo);
    Info_Print(userinfo);
    Net_Printf(NET_CHANNEL_DONTFILTER, "--------------------------------------\n");
}

static void CL_LocalServers_f(const NetArgs &)
{
    CL_FindLocalServers();
}

static void CL_ShowIP_f(const NetArgs &) // 0x1031D0D0
{
    const NetXnAddr &address = Net_GetIdentity().address;
    Net_Printf(NET_CHANNEL_SYSTEM, "IP: %i.%i.%i.%i\n", static_cast<int32_t>(address.ip[0]),
        static_cast<int32_t>(address.ip[1]), static_cast<int32_t>(address.ip[2]),
        static_cast<int32_t>(address.ip[3]));
}

// The part of 0x10320BE0 that is about the network and the input.
void CL_InitDvars()
{
    if (!cl)
        cl = std::make_unique<clientActive_t>();
    if (!clc)
        clc = std::make_unique<clientConnection_t>();
    CL_ClearState();
    for (NetDvar *dvar : {&cl_timeout, &cl_connectTimeout, &cl_connectionAttempts, &cl_shownet, &cl_shownuments,
             &cl_showServerCommands, &cl_showSend, &cl_showTimeDelta, &cl_yawspeed, &cl_pitchspeed,
             &cl_anglespeedkey, &cl_maxpackets, &cl_packetdup, &cl_mouseAccel, &cl_freelook, &cl_showMouseRate,
             &cl_bypassMouseInput, &cl_ingame, &m_pitch, &m_yaw, &m_forward, &m_side, &m_filter,
             &input_viewSensitivity, &input_invertPitch, &cl_systemlink, &cl_splitscreen, &cl_onlinegame,
             &cl_maxPing, &cl_name, &cl_rate, &cl_snaps})
        dvar->Register();
    CL_InitInput();
    CL_InitVoice();
    net_host.addCommand("cmd", CL_ForwardToServer_f);
    net_host.addCommand("configstrings", CL_Configstrings_f);
    net_host.addCommand("clientinfo", CL_Clientinfo_f);
    net_host.addCommand("disconnect", CL_Disconnect_f);
    net_host.addCommand("connect", CL_Connect_f);
    net_host.addCommand("connectIP", CL_ConnectIP_f);
    net_host.addCommand("connect_direct", CL_ConnectIP_f); // the old name in the mod
    net_host.addCommand("reconnect", CL_Reconnect_f);
    net_host.addCommand("localservers", CL_LocalServers_f);
    net_host.addCommand("showip", CL_ShowIP_f);
}

// jb_mp_s: 0x1031E050
void CL_Init()
{
    Net_Printf(NET_CHANNEL_CLIENT, "----- Client Initialization -----\n");
    CL_ClearState();
    memset(clc.get(), 0, sizeof(clientConnection_t));
    cls = {};
    CL_ClearInput();
    cls.initialized = true;
    Net_Printf(NET_CHANNEL_CLIENT, "----- Client Initialization Complete -----\n");
}

// jb_mp_s: 0x1031E980
void CL_Shutdown()
{
    if (!cls.initialized)
        return;
    Net_Printf(NET_CHANNEL_CLIENT, "----- CL_Shutdown -----\n");
    CL_Disconnect();
    CL_ShutdownCGame();
    cls.initialized = false;
    Net_Printf(NET_CHANNEL_CLIENT, "-----------------------\n");
}

} // namespace qos
