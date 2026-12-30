// The server's frame, its packets and command queues (sv_main_mp.cpp), and what the game code asks it (sv_game.cpp).

#include "net_session.h"
#include "sv_local.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

static bool s_killServer; // 0x112EBE24
static const char *s_killReason; // 0x112EBE28

// ---------------------------------------------------------------------------------------------------------------------
// Reliable commands

static svscmd_info_t &CommandSlot(client_t *client, int32_t sequence)
{
    return client->reliableCommandInfo[sequence & (MAX_RELIABLE_COMMANDS - 1)];
}

// Throws away what was not sent yet and may be ignored. jb_mp_s: 0x102F8BE0
static void CullIgnorableServerCommands(client_t *client)
{
    int32_t to = client->reliableSent + 1;
    for (int32_t from = to; from <= client->reliableSequence; ++from)
    {
        const svscmd_info_t &info = CommandSlot(client, from);
        if (!info.type)
            continue;
        if ((from & (MAX_RELIABLE_COMMANDS - 1)) != (to & (MAX_RELIABLE_COMMANDS - 1)))
            CommandSlot(client, to) = info;
        ++to;
    }
    client->reliableSequence = to - 1;
}

// jb_mp_s: 0x102F8C50
static bool IsFirstTokenEqual(const char *a, const char *b)
{
    const size_t lengthA = strcspn(a, " ");
    const size_t lengthB = strcspn(b, " ");
    return lengthA == lengthB && !strncmp(a, b, lengthA);
}

// A command that was not sent yet and that the new one makes useless, -1 for none. jb_mp_s: 0x102F8D20
static int32_t FindReplaceableCommand(client_t *client, const char *text)
{
    for (int32_t i = client->reliableSent + 1; i <= client->reliableSequence; ++i)
    {
        const svscmd_info_t &info = CommandSlot(client, i);
        if (!info.type || info.cmd[0] != text[0] || (text[0] >= 'x' && text[0] <= 'z'))
            continue;
        if (!strcmp(text + 1, info.cmd + 1))
            return i;
        switch (text[0])
        {
        // One value for the whole client.
        case 'A': case 'C': case 'D': case 'a': case 'b': case 'o': case 'p': case 'q': case 'r': case 't':
            return i;
        // The same configstring or dvar.
        case 'd': case 'v':
            if (text[1] && info.cmd[1] && IsFirstTokenEqual(info.cmd + 2, text + 2))
                return i;
            break;
        }
    }
    return -1;
}

// jb_mp_s: 0x102F99B0
void SV_AddServerCommand(client_t *client, svscmd_type type, const char *text)
{
    if (client->bIsTestClient)
        return;
    // A client that is far behind gets only what it needs.
    if (client->reliableSequence - client->reliableAcknowledge >= MAX_RELIABLE_COMMANDS / 2
        || client->state != CS_ACTIVE)
    {
        CullIgnorableServerCommands(client);
        if (type == SV_CMD_CAN_IGNORE)
            return;
    }

    const int32_t replaced = FindReplaceableCommand(client, text);
    if (replaced < 0)
        ++client->reliableSequence;
    else
    {
        for (int32_t i = replaced; i < client->reliableSequence; ++i)
            CommandSlot(client, i) = CommandSlot(client, i + 1);
    }

    char overflow[64];
    if (client->reliableSequence - client->reliableAcknowledge == MAX_RELIABLE_COMMANDS + 1)
    {
        Net_Printf(NET_CHANNEL_SERVER, "===== pending server commands =====\n");
        for (int32_t i = client->reliableAcknowledge + 1; i <= client->reliableSequence; ++i)
        {
            const svscmd_info_t &info = CommandSlot(client, i);
            Net_Printf(NET_CHANNEL_SERVER, "cmd %5d: %8d: %s\n", i, info.time, info.cmd);
        }
        Net_Printf(NET_CHANNEL_SERVER, "cmd %5d: %8d: %s\n", client->reliableSequence + 1, svs->time, text);
        NET_OutOfBandPrint(NS_SERVER, client->netchan.remoteAddress, "disconnect");
        if (client->state != CS_ZOMBIE && !client->dropReason)
            client->dropReason = "EXE_SERVERCOMMANDOVERFLOW";
        type = SV_CMD_RELIABLE;
        Net_Sprintf(overflow, "%c \"EXE_SERVERCOMMANDOVERFLOW\"", 'w');
        text = overflow;
    }

    svscmd_info_t &info = CommandSlot(client, client->reliableSequence);
    MSG_WriteReliableCommandToBuffer(text, info.cmd);
    info.time = svs->time;
    info.type = type;
}

// jb_mp_s: 0x102F9B70
void SV_SendServerCommand(client_t *client, svscmd_type type, const char *format, ...)
{
    char text[MAX_BIG_INFO_STRING];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    if (client)
    {
        SV_AddServerCommand(client, type, text);
        return;
    }
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        if (svs->clients[i].state >= CS_CLIENTLOADING)
            SV_AddServerCommand(&svs->clients[i], type, text);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Queries

// jb_mp_s: 0x102F91D0
static void SVC_Info(const netadr_t &from, const NetArgs &args)
{
    const int32_t privateClients = sv_privateClients.Int();
    const int32_t maxClients = sv_maxclients.Int();
    int32_t privateUsed = 0;
    int32_t used = 0;
    for (int32_t i = 0; i < maxClients; ++i)
    {
        if (svs->clients[i].state < CS_CONNECTED)
            continue;
        ++used;
        if (i < privateClients)
            ++privateUsed;
    }

    char info[MAX_INFO_STRING] = "";
    const auto setInt = [&](const char *key, int32_t value) {
        char text[16];
        Net_Sprintf(text, "%i", value);
        Info_SetValueForKey(info, key, text);
    };
    Info_SetValueForKey(info, "challenge", args[1]);
    setInt("protocol", msg_protocolVersion);
    Info_SetValueForKey(info, "hostname", sv_hostname.String());
    Info_SetValueForKey(info, "mapname", sv_mapname.String());
    if (used)
        setInt("clients", used);
    if (privateUsed + maxClients - privateClients > 0)
        setInt("sv_maxclients", privateUsed + maxClients - privateClients);
    Info_SetValueForKey(info, "gametype", g_gametype.String());
    if (sv_minPing.Int())
        setInt("minPing", sv_minPing.Int());
    if (sv_maxPing.Int())
        setInt("maxPing", sv_maxPing.Int());
    const char *game = net_host.dvarString("fs_game");
    if (*game)
        Info_SetValueForKey(info, "game", game);
    if (sv_disableClientConsole.Enabled())
        setInt("con_disabled", 1);
    if (const int32_t friendlyFire = SV_DvarInt("scr_friendlyfire"))
        setInt("ff", friendlyFire);
    if (const int32_t killcam = SV_DvarInt("scr_killcam"))
        setInt("kc", killcam);
    setInt("hw", SV_DvarInt("dedicated") ? 2 : 6);

    // Without a session nobody can join.
    if (!Net_HasSession())
        return;
    NetSessionInfo session = Net_GetSession();
    session.host = Net_GetIdentity().address;
    uint32_t key[4];
    memcpy(key, &session.key, sizeof(key));
    uint64_t id;
    memcpy(&id, &session.id, sizeof(id));
    char text[73];
    Net_Sprintf(text, "%08x%08x%08x%08x", key[0], key[1], key[2], key[3]);
    Info_SetValueForKey(info, "xnkey", text);
    char idText[17];
    Net_IdToString(id, idText);
    Info_SetValueForKey(info, "xnkid", idText);
    NET_XnAddrToString(session.host, text);
    Info_SetValueForKey(info, "xnaddr", text);
    setInt("pslots", maxClients);
    setInt("pused", used);
    setInt("prslots", privateClients);
    setInt("prused", privateUsed);
    Net_IdToString(Net_GetSessionNonce(), idText);
    Info_SetValueForKey(info, "nonce", idText);

    char response[MAX_INFO_STRING + 16];
    Net_Sprintf(response, "infoResponse\n%s", static_cast<const char *>(info));
    NET_OutOfBandPrint(NS_SERVER, from, response);
}

// jb_mp_s: 0x102F97D0
static void SVC_Status(const netadr_t &from, const NetArgs &args)
{
    char info[MAX_INFO_STRING];
    Net_StrCpy(info, Dvar_InfoString(NET_DVAR_SERVERINFO | NET_DVAR_SCRIPTINFO));
    Info_SetValueForKey(info, "challenge", args[1]);

    char response[MAX_BIG_INFO_STRING];
    int32_t length = Net_Sprintf(response, "statusResponse\n%s\n", static_cast<const char *>(info));
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        const client_t &client = svs->clients[i];
        if (client.state < CS_CONNECTED)
            continue;
        length += Net_Sprintf(response + length, static_cast<int32_t>(sizeof(response)) - length, "%i %i \"%s\"\n",
            sv_gameInitialized ? sv_game.clientScore(i) : 0, client.ping, client.name);
    }
    NET_OutOfBandPrint(NS_SERVER, from, response);
}

// jb_mp_s: 0x102F9F70
static void ConnectionlessPacket(netadr_t from, msg_t *msg)
{
    MSG_BeginReading(msg);
    MSG_ReadLong(msg);
    netProfileInfo_t *prof = NetProf_OutOfBand(NS_SERVER);
    NetProf_PrepProfiling(prof);
    if (NetProf_IsEnabled())
        NetProf_AddPacket(&prof->recieve, msg->cursize, false);

    char line[MAX_STRING_CHARS];
    MSG_ReadStringLine(msg, line);
    const NetArgs args(line);
    const char *command = args[0];
    if (sv_packet_info.Enabled())
        Net_Printf(NET_CHANNEL_SERVER, "SV packet %s : %s\n", NET_AdrToString(from), command);

    if (!Net_StrICmp(command, "getstatus"))
        SVC_Status(from, args);
    else if (!Net_StrICmp(command, "getinfo"))
    {
        static constexpr uint8_t none[4] = {};
        if (from.type == NA_IP && !memcmp(from.ip, none, sizeof(none)))
            from.type = NA_BROADCAST;
        if (SV_DvarBool("systemlink") && !SV_DvarBool("splitscreen"))
            SVC_Info(from, args);
    }
    else if (!Net_StrICmp(command, "getchallenge"))
        SV_GetChallenge(from);
    else if (!Net_StrICmp(command, "connect"))
        SV_DirectConnect(from, args);
    else if (!Net_StrICmp(command, "stats"))
        SV_ReceiveStats(from, msg);
    else if (Net_StrICmp(command, "disconnect"))
        NET_ForwardToClient(from, *msg); // for the client of this program: voice, party, server list
}

// jb_mp_s: 0x102FA9D0
void SV_PacketEvent(const netadr_t &from, msg_t *msg)
{
    if (NET_IsOutOfBand(*msg))
    {
        ConnectionlessPacket(from, msg);
        return;
    }
    client_t *client = SV_FindClientByAddress(from);
    if (!client)
    {
        NET_OutOfBandPrint(NS_SERVER, from, "disconnect");
        return;
    }
    if (!Netchan_Process(&client->netchan, msg))
        return;

    client->serverId = MSG_ReadByte(msg);
    client->messageAcknowledge = MSG_ReadLong(msg);
    if (client->messageAcknowledge < 0)
    {
        Net_Printf(NET_CHANNEL_SERVER, "Invalid reliableAcknowledge message from %s - reliableAcknowledge is %i\n",
            client->name, client->messageAcknowledge);
        return;
    }
    client->reliableAcknowledge = MSG_ReadLong(msg);
    if (client->reliableSequence - client->reliableAcknowledge >= MAX_RELIABLE_COMMANDS)
    {
        Net_Printf(NET_CHANNEL_SERVER,
            "Out of range reliableAcknowledge message from %s - cl->reliableSequence is %i, reliableAcknowledge is "
            "%i\n",
            client->name, client->reliableSequence, client->reliableAcknowledge);
        client->reliableAcknowledge = client->reliableSequence;
        return;
    }
    if (client->state == CS_ZOMBIE)
        return;
    client->lastPacketTime = svs->time;
    SV_ExecuteClientMessage(client, msg);
}

// jb_mp_s: 0x103F9800
void SV_PacketEventLoop()
{
    static uint8_t data[MAX_MSGLEN];
    netadr_t from;
    msg_t msg;
    MSG_Init(&msg, data, sizeof(data));
    while (SV_IsRunning() && Sys_GetPacket(&from, &msg))
        SV_PacketEvent(from, &msg);
    while (NET_GetLoopPacket(NS_SERVER, &from, &msg))
    {
        if (SV_IsRunning())
            SV_PacketEvent(from, &msg);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The frame

// The average of the last 32 messages. jb_mp_s: 0x102F8FE0
static void CalcPings()
{
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        client_t &client = svs->clients[i];
        if (client.state != CS_ACTIVE)
        {
            client.ping = 999;
            continue;
        }
        if (!client.gentity)
        {
            Net_DPrintf(NET_CHANNEL_SERVER, "Giving %s a 999 ping - not a gentity\n", client.name);
            client.ping = 999;
            continue;
        }
        int32_t total = 0;
        int32_t count = 0;
        for (const clientSnapshot_t &frame : client.frames)
        {
            if (frame.messageAcked > 0)
            {
                ++count;
                total += frame.messageAcked - frame.messageSent;
            }
        }
        if (!count)
        {
            if (client.netchan.remoteAddress.type != NA_BOT)
                Net_DPrintf(NET_CHANNEL_SERVER, "Giving %s a 999 ping - !count:\n", client.name);
            client.ping = 999;
            continue;
        }
        client.ping = total / count;
        if (client.ping > 999)
        {
            Net_DPrintf(NET_CHANNEL_SERVER, "Giving %s a 999 ping - >999 calculated ping:\n", client.name);
            client.ping = 999;
        }
    }
}

// Do more of the players lag than not? jb_mp_s: 0x102F8B70
static bool IsSwamped()
{
    int32_t happy = 0;
    int32_t unhappy = 0;
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        const client_t &client = svs->clients[i];
        if (client.state == CS_ACTIVE && client.netchan.remoteAddress.type == NA_IP)
            ++(client.ping >= sv_maxHappyPingTime.Int() ? unhappy : happy);
    }
    return happy + unhappy >= 3 && happy < unhappy;
}

// More than half of the 200 entries. jb_mp_s: 0x102F8B10
static bool ShouldEndSwampedGame()
{
    if (SV_DvarBool("xblive_privatematch") || !sv_endGameIfISuck.Enabled())
        return false;
    int32_t count = 0;
    for (const bool swamped : sv.swampedFrames)
        count += swamped;
    return count > SWAMPED_FRAME_COUNT / 2;
}

static void CheckSwamped() // in 0x102FABE0
{
    if (IsSwamped())
    {
        // Nothing takes an entry back, so 101 bad frames that are not at the same places are enough.
        sv.swampedFrames[sv.swampedIndex] = true;
        if (ShouldEndSwampedGame())
        {
            sv_game.notifySwamped();
            net_host.addCommandText("xpartymigrateafterround\n");
        }
    }
    sv.swampedIndex = (sv.swampedIndex + 1) % SWAMPED_FRAME_COUNT;
}

// jb_mp_s: 0x102F9D60
static void CheckTimeouts()
{
    const int32_t dropPoint = svs->time - 1000 * sv_timeout.Int();
    const int32_t connectDropPoint = svs->time - 1000 * sv_connectTimeout.Int();
    const int32_t zombiePoint = svs->time - 1000 * sv_zombietime.Int();
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        client_t *client = &svs->clients[i];
        if (client->lastPacketTime > svs->time) // the time started again
            client->lastPacketTime = svs->time;
        if (client->bIsTestClient)
            continue;
        if (client->state == CS_ZOMBIE && client->lastPacketTime < zombiePoint)
        {
            Net_DPrintf(NET_CHANNEL_SERVER, "Going from CS_ZOMBIE to CS_FREE for client #%i\n", i);
            client->state = CS_FREE;
            client->lastPacketTime = 0;
            svs->mapXuid[i] = 0;
            sv_engine.partyClientLeft(i);
        }
        else if ((client->state == CS_ACTIVE && client->lastPacketTime < dropPoint)
            || (client->state >= CS_CONNECTED && client->lastPacketTime < connectDropPoint))
        {
            // The time for loading also counts for a client that plays, so the smaller of the two is used.
            if (++client->timeoutCount > 5)
                SV_DropClient(client, "EXE_TIMEDOUT", true);
        }
        else
            client->timeoutCount = 0;
        // The DLL also removes members of the lobby that have not connected here. That is the party's work.
    }
}

// jb_mp_s: 0x102FA8E0
void SV_RunFrame()
{
    sv_game.runFrame(svs->time);
}

static void BotFrame() // 0x102FA870
{
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        client_t *client = &svs->clients[i];
        if (client->state != CS_FREE && client->netchan.remoteAddress.type == NA_BOT)
            SV_BotUserMove(client);
    }
}

// The counters must not wrap. The map starts again long before. jb_mp_s: 0x102FA210
static bool CheckOverflow()
{
    const char *reason;
    if (svs->time > 0x70000000)
        reason = "EXE_SERVERRESTARTTIMEWRAP";
    else if (svs->nextSnapshotEntities >= COUNTER_LIMIT - svs->numSnapshotEntities
        || svs->nextCachedSnapshotEntities >= COUNTER_LIMIT - NUM_CACHED_ENTITIES
        || svs->nextCachedSnapshotClients >= COUNTER_LIMIT - NUM_CACHED_CLIENTS
        || svs->nextArchivedSnapshotFrames >= COUNTER_LIMIT - NUM_ARCHIVED_FRAMES
        || svs->nextArchivedSnapshotBuffer >= COUNTER_LIMIT - ARCHIVE_BUFFER_SIZE
        || svs->nextCachedSnapshotFrames >= COUNTER_LIMIT - NUM_CACHED_FRAMES
        || svs->nextSnapshotClients >= COUNTER_LIMIT - svs->numSnapshotClients)
        reason = "EXE_SERVERRESTARTMISC";
    else
        return false;
    char command[80];
    Net_Sprintf(command, "map %s\n", sv_mapname.String());
    sv_engine.shutdownInternal(reason);
    net_host.addCommandText(command);
    return true;
}

// The server only pauses for its one player. jb_mp_s: 0x102F9C30
static bool CheckPaused()
{
    if (!SV_DvarInt("cl_paused"))
        return false;
    int32_t count = 0;
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
        count += svs->clients[i].state >= CS_CONNECTED;
    const bool paused = count <= 1;
    net_host.setDvar("sv_paused", paused ? "1" : "0");
    return paused;
}

// One frame of the server thread (0x102FABE0).
// SUQOS: DEVIATION - on the main thread. The DLL does the same work in the same order on a thread of its own and
// lets the client run meanwhile; with sv_smp 0 it waits for that thread.
static void RunServerFrame()
{
    CalcPings();
    CheckSwamped();
    // SV_PreFrame, 0x102FA950
    BotFrame();
    SV_UpdateInfoConfigstrings();
    SV_RunFrame();
    // SV_PostFrame, 0x102FA1F0
    CheckTimeouts();
    SV_SendClientMessages();
    SV_PacketEventLoop();
}

// jb_mp_s: 0x102FA500, 0x102FA460
void SV_Frame(int32_t msec)
{
    if (s_killServer)
    {
        const char *reason = s_killReason && *s_killReason ? s_killReason : "EXE_SERVERKILLED";
        s_killServer = false;
        s_killReason = nullptr;
        sv_engine.shutdownInternal(reason);
        return;
    }
    if (!SV_IsRunning())
        return;
    // SUQOS: DEVIATION - the DLL's server thread looks for packets sv_network_fps times a second.
    SV_PacketEventLoop();
    if (!SV_IsRunning() || CheckPaused())
        return;

    const int32_t frameMsec = 1000 / sv_fps.Int();
    sv.timeResidual += msec;
    if (sv.timeResidual < frameMsec || CheckOverflow())
        return;
    while (SV_IsRunning() && sv.timeResidual >= frameMsec)
    {
        sv.timeResidual -= frameMsec;
        svs->time += frameMsec;
        RunServerFrame();
    }
}

void SV_KillServer(const char *reason)
{
    s_killServer = true;
    s_killReason = reason;
}

// ---------------------------------------------------------------------------------------------------------------------
// For the game code

// jb_mp_s: 0x102F4490
void SV_LocateGameData(svEntityHead_t *gentities, int32_t entityCount, int32_t gentitySize)
{
    sv.gentities = reinterpret_cast<uint8_t *>(gentities);
    sv.gentitySize = gentitySize;
    sv.entityCount = entityCount;
}

int32_t SV_GetTime()
{
    return svs->time;
}

static bool IsClientNum(int32_t clientNum)
{
    return clientNum >= 0 && clientNum < sv_maxclients.Int();
}

// jb_mp_s: 0x102F55B0
void SV_GameSendServerCommand(int32_t clientNum, svscmd_type type, const char *text)
{
    if (clientNum == -1)
        SV_SendServerCommand(nullptr, type, "%s", text);
    else if (IsClientNum(clientNum))
        SV_SendServerCommand(&svs->clients[clientNum], type, "%s", text);
}

// jb_mp_s: 0x102F58F0
void SV_GameDropClient(int32_t clientNum, const char *reason)
{
    if (IsClientNum(clientNum))
        SV_DropClient(&svs->clients[clientNum], reason, true);
}

// jb_mp_s: 0x102F5F30
void SV_GetUserinfo(int32_t clientNum, char (&buffer)[MAX_INFO_STRING])
{
    if (!IsClientNum(clientNum))
        Net_Error(NET_ERR_DROP, "\025SV_GetUserinfo: bad index %i\n", clientNum);
    Net_StrCpy(buffer, svs->clients[clientNum].userinfo);
}

// jb_mp_s: 0x102F5F90
void SV_SetUserinfo(int32_t clientNum, const char *value)
{
    if (!IsClientNum(clientNum))
        Net_Error(NET_ERR_DROP, "\025SV_SetUserinfo: bad index %i\n", clientNum);
    client_t &client = svs->clients[clientNum];
    Net_StrCpy(client.userinfo, value ? value : "");
    Net_StrCpy(client.name, Info_ValueForKey(client.userinfo, "name"));
}

// jb_mp_s: 0x102F4430
void SV_GetUsercmd(int32_t clientNum, usercmd_t *cmd)
{
    *cmd = svs->clients[clientNum].lastUsercmd;
}

int32_t SV_GetClientPing(int32_t clientNum)
{
    return svs->clients[clientNum].ping;
}

// jb_mp_s: 0x102F4540
bool SV_IsLocalClient(int32_t clientNum)
{
    return NET_IsLocalAddress(svs->clients[clientNum].netchan.remoteAddress);
}

bool SV_IsTestClient(int32_t clientNum)
{
    return svs->clients[clientNum].bIsTestClient != 0;
}

uint64_t SV_GetClientXuid(int32_t clientNum)
{
    return svs->mapXuid[clientNum];
}

// The stats: a checksum of 4 bytes, 2000 bytes (0 to 1999), 1498 dwords (2000 to 3497).
constexpr int32_t STAT_BYTES = 2000;
constexpr int32_t STAT_COUNT = 3498;
constexpr int32_t STATS_HEADER = 4;

int32_t SV_GetClientStat(int32_t clientNum, int32_t index)
{
    const uint8_t *stats = svs->clients[clientNum].stats + STATS_HEADER;
    if (index < 0 || index >= STAT_COUNT)
        return 0;
    if (index < STAT_BYTES)
        return stats[index];
    int32_t value;
    memcpy(&value, stats + STAT_BYTES + 4 * (index - STAT_BYTES), sizeof(value));
    return value;
}

// jb_mp_s: 0x102EF390
void SV_SetClientStat(int32_t clientNum, int32_t index, int32_t value)
{
    if (index < 0 || index >= STAT_COUNT)
        return;
    if (index < STAT_BYTES)
        value = static_cast<uint8_t>(value);
    if (SV_GetClientStat(clientNum, index) == value)
        return;
    client_t *client = &svs->clients[clientNum];
    uint8_t *stats = client->stats + STATS_HEADER;
    if (index < STAT_BYTES)
        stats[index] = static_cast<uint8_t>(value);
    else
        memcpy(stats + STAT_BYTES + 4 * (index - STAT_BYTES), &value, sizeof(value));
    SV_SendServerCommand(client, SV_CMD_RELIABLE, "%c %i %i", 'M', index, value);
}

} // namespace qos
