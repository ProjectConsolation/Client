// One client: joining, its messages and commands, leaving (sv_client_mp.cpp).

#include "net_session.h"
#include "net_udp.h"
#include "sv_local.h"

#include <cstdlib>
#include <cstring>

namespace qos
{

// ---------------------------------------------------------------------------------------------------------------------
// Joining

// jb_mp_s: 0x102EF210
void SV_GetChallenge(const netadr_t &from)
{
    challenge_t *oldest = svs->challenges;
    challenge_t *challenge = nullptr;
    for (challenge_t &entry : svs->challenges)
    {
        if (entry.adr.type != NA_BOT && !entry.connected && NET_CompareAdr(from, entry.adr))
        {
            challenge = &entry;
            break;
        }
        if (entry.time < oldest->time)
            oldest = &entry;
    }
    if (!challenge)
    {
        challenge = oldest;
        *challenge = {};
        challenge->adr = from;
        challenge->challenge = static_cast<int32_t>(Net_Random()); // two times rand() and svs.time in the DLL
        challenge->time = svs->time;
        challenge->firstTime = svs->time;
    }
    challenge->pingTime = svs->time;

    char text[64];
    Net_Sprintf(text, "challengeResponse %i", challenge->challenge);
    NET_OutOfBandPrint(NS_SERVER, from, text);
}

static void Reject(const netadr_t &to, const char *text)
{
    NET_OutOfBandPrint(NS_SERVER, to, text);
}

// SUQOS: DEVIATION - the port is part of a client's address here. The DLL compares only the address, which XNet
// makes different for each machine.
static bool IsClientAddress(const client_t &client, const netadr_t &adr)
{
    return NET_CompareBaseAdr(client.netchan.remoteAddress, adr) && client.netchan.remoteAddress.port == adr.port;
}

// jb_mp_s: 0x102F9110
client_t *SV_FindClientByAddress(const netadr_t &from)
{
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        client_t &client = svs->clients[i];
        if (client.state != CS_FREE && IsClientAddress(client, from))
            return &client;
    }
    return nullptr;
}

// The challenge the client was given, or nullptr. Its ping is the time the answer took.
static challenge_t *FindChallenge(const netadr_t &from, int32_t number)
{
    for (challenge_t &entry : svs->challenges)
    {
        if (entry.adr.type == from.type && NET_CompareAdr(from, entry.adr) && entry.challenge == number)
            return &entry;
    }
    return nullptr;
}

// jb_mp_s: 0x102EFD10
void SV_DirectConnect(const netadr_t &from, const NetArgs &args)
{
    Net_DPrintf(NET_CHANNEL_SERVER, "SV_DirectConnect()\n");
    char userinfo[MAX_INFO_STRING];
    Net_StrCpy(userinfo, args[1]);

    const int32_t protocol = atoi(Info_ValueForKey(userinfo, "protocol"));
    if (protocol != msg_protocolVersion)
    {
        char text[64];
        Net_Sprintf(text, "error\nEXE_SERVER_IS_DIFFERENT_VER\025%s\n", "1.0");
        Reject(from, text);
        Net_DPrintf(NET_CHANNEL_SERVER, "    rejected connect from protocol version %i (should be %i)\n", protocol,
            msg_protocolVersion);
        return;
    }
    const int32_t challengeNumber = atoi(Info_ValueForKey(userinfo, "challenge"));
    const uint64_t xuid = Net_StringToId(Info_ValueForKey(userinfo, "xuid"));

    const int32_t maxClients = sv_maxclients.Int();
    for (int32_t i = 0; i < maxClients; ++i)
    {
        // Free places count too, with the address of their last client.
        const client_t &client = svs->clients[i];
        if (!IsClientAddress(client, from) || !client.lastConnectTime)
            continue;
        if (svs->time - client.lastConnectTime < 1000 * sv_reconnectlimit.Int())
        {
            Net_DPrintf(NET_CHANNEL_SERVER, "%s:reconnect rejected : too soon\n", NET_AdrToString(from));
            return;
        }
        break;
    }

    int32_t guid = 0;
    challenge_t *challenge = nullptr;
    if (!NET_IsLocalAddress(from))
    {
        challenge = FindChallenge(from, challengeNumber);
        if (!challenge)
        {
            Reject(from, "error\nEXE_BAD_CHALLENGE");
            return;
        }
        guid = challenge->guid;
        if (!challenge->firstPing)
            challenge->firstPing = svs->time - challenge->pingTime;
        const int32_t ping = challenge->firstPing;
        const int32_t index = static_cast<int32_t>(challenge - svs->challenges);
        Net_Printf(NET_CHANNEL_SERVER, "Client %i connecting with %i challenge ping from %s\n", index, ping,
            NET_AdrToString(from));
        challenge->connected = 1;
        if (!Sys_IsLANAddress(from))
        {
            if (sv_minPing.Int() && ping < sv_minPing.Int())
            {
                Reject(from, "error\nEXE_ERR_HIGH_PING_ONLY");
                Net_DPrintf(NET_CHANNEL_SERVER, "Client %i rejected on a too low ping\n", index);
                return;
            }
            if (sv_maxPing.Int() && ping > sv_maxPing.Int())
            {
                Reject(from, "error\nEXE_ERR_LOW_PING_ONLY");
                Net_DPrintf(NET_CHANNEL_SERVER, "Client %i rejected on a too high ping: %i\n", index, ping);
                return;
            }
        }
    }

    // A player that comes back gets the old place, a member of the party the one of the party.
    client_t *client = nullptr;
    int32_t slot = 0; // after the loop: the place it found, or their number
    while (slot < maxClients && (svs->clients[slot].state == CS_FREE || !xuid || svs->mapXuid[slot] != xuid))
        ++slot;
    if (slot < maxClients)
        client = &svs->clients[slot];
    if (!client)
    {
        const int32_t partySlot = sv_engine.partySlot(from);
        if (partySlot >= 0 && partySlot < maxClients)
            client = &svs->clients[partySlot];
    }
    if (client)
    {
        Net_Printf(NET_CHANNEL_SERVER, "%s:reconnect\n", NET_AdrToString(from));
        if (client->state >= CS_CONNECTED)
            SV_FreeClient(client);
    }
    else
    {
        if (SV_DvarBool("onlinegame") && SV_DvarBool("xblive_rankedmatch"))
        {
            Reject(from, "error\nEXE_SERVERISFULL");
            Net_DPrintf(NET_CHANNEL_SERVER,
                "Rejected a connection - player wasn't in the party and this is a ranked match.\n");
            return;
        }
        // The first place is the host's, the private ones are for invited players.
        const char *invited = Info_ValueForKey(userinfo, "invited");
        if (*invited == '1')
            slot = NET_IsLocalAddress(from) ? 0 : 1;
        else
        {
            Net_Printf(NET_CHANNEL_SERVER, "Not invited (invited is '%s')\n", invited);
            slot = sv_privateClients.Int();
        }
        while (slot < maxClients && svs->clients[slot].state != CS_FREE)
            ++slot;
        if (slot >= maxClients)
        {
            Reject(from, "error\nEXE_SERVERISFULL");
            Net_DPrintf(NET_CHANNEL_SERVER, "Rejected a connection.\n");
            return;
        }
        client = &svs->clients[slot];
    }

    const int32_t clientNum = ClientNum(client);
    memset(client, 0, sizeof(*client));
    client->gentity = SV_GentityNum(clientNum);
    sv_game.initScriptPers(clientNum, &client->scriptId);
    client->challenge = challengeNumber;
    client->guid = guid;
    Netchan_Setup(NS_SERVER, &client->netchan, from, client->netchanOutgoingBuffer,
        sizeof(client->netchanOutgoingBuffer), client->netchanIncomingBuffer, sizeof(client->netchanIncomingBuffer));
    svs->mapXuid[clientNum] = 0;
    Net_StrCpy(client->userinfo, userinfo);

    if (const char *denied = sv_game.clientConnect(clientNum, client->scriptId))
    {
        char text[MAX_STRING_CHARS];
        Net_Sprintf(text, "error\n%s", denied);
        Reject(from, text);
        Net_DPrintf(NET_CHANNEL_SERVER, "Game rejected a connection: %s.\n", denied);
        sv_game.freeScriptPers(&client->scriptId);
        return;
    }

    sv_game.clientState(clientNum)->voiceConnectivityBits = 1; // the DLL takes a party member's bits
    Net_Printf(NET_CHANNEL_SERVER, "Going from CS_FREE to CS_CONNECTED for %s (num %i guid %i)\n", client->name,
        clientNum, client->guid);
    client->state = CS_CONNECTED;
    client->nextSnapshotTime = svs->time;
    client->lastPacketTime = svs->time;
    client->lastConnectTime = svs->time;
    SV_UserinfoChanged(client);
    // The entry with the number of the client's place, not the client's challenge (0x102F04B8): the ping of the first
    // try stays with the address.
    svs->challenges[slot].firstPing = 0;
    NET_OutOfBandPrint(NS_SERVER, from, "connectResponse");
    client->gamestateMessageNum = -1;
}

// jb_mp_s: 0x102EF0C0
void SV_ReceiveStats(const netadr_t &from, msg_t *msg)
{
    client_t *client = SV_FindClientByAddress(from);
    if (!client)
    {
        Net_PrintWarning(NET_CHANNEL_SERVER, "Received stats packet from unknown remote client %s\n",
            NET_AdrToString(from));
        return;
    }
    const int32_t packet = MSG_ReadByte(msg);
    // SUQOS: DEVIATION - the DLL lets 7 through, which is behind the end of the stats.
    if (packet < 0 || packet >= STATS_PACKET_COUNT)
    {
        Net_PrintWarning(NET_CHANNEL_SERVER, "Invalid stat packet %i of stats data\n", packet);
        return;
    }
    Net_Printf(NET_CHANNEL_SERVER, "Received packet %i of stats data\n", packet);
    const int32_t start = STATS_PACKET_BYTES * packet;
    const int32_t size = MAX_STATS_BYTES - start < STATS_PACKET_BYTES ? MAX_STATS_BYTES - start : STATS_PACKET_BYTES;
    MSG_ReadData(msg, client->stats + start, size);
    client->statPacketsReceived |= 1 << packet;
    client->lastPacketTime = svs->time;

    char text[32];
    Net_Sprintf(text, "statResponse %i", ~client->statPacketsReceived & ALL_STATS_PACKETS);
    NET_OutOfBandPrint(NS_SERVER, from, text);
}

// SUQOS: DEVIATION - there are only strings for 12 players: others have no voice.
static void SetClientConfigstring(int32_t firstIndex, int32_t clientNum, const char *text)
{
    if (clientNum < STOCK_MAX_CLIENTS)
        SV_SetConfigstring(firstIndex + clientNum, text);
}

// SUQOS: DEVIATION - the DLL asks XNet for the XNADDR behind the client's address. Here the client's packets tell it, and
// the address the server sees is filled in.
NetXnAddr SV_GetClientXnAddr(const client_t &client)
{
    const netadr_t &adr = client.netchan.remoteAddress;
    if (adr.type == NA_LOOPBACK)
        return Net_GetIdentity().address;
    NetXnAddr address{};
    if (!NET_GetPeerXnAddr(adr, &address))
        NET_StringToXnAddr(Info_ValueForKey(client.userinfo, "xnaddr"), &address);
    memcpy(address.ipOnline, adr.ip, sizeof(address.ipOnline));
    address.portOnline = adr.port;
    return address;
}

// jb_mp_s: 0x102EF550
void SV_UserinfoChanged(client_t *client)
{
    const int32_t clientNum = ClientNum(client);
    const netadr_t &adr = client->netchan.remoteAddress;
    Net_StrCpy(client->name, Info_ValueForKey(client->userinfo, "name"));
    Net_StrCpy(client->clanAbbrev, Info_ValueForKey(client->userinfo, "clanAbbrev"));

    if (Sys_IsLANAddress(adr) && SV_DvarInt("dedicated") != 2)
        client->rate = 99999;
    else
    {
        const char *rate = Info_ValueForKey(client->userinfo, "rate");
        client->rate = 5000;
        if (*rate)
        {
            client->rate = atoi(rate);
            if (client->rate < 1000)
                client->rate = 1000;
            else if (client->rate > 90000)
                client->rate = 90000;
        }
    }
    client->snapshotMsec = SV_DvarBool("onlinegame") ? 100 : 50;
    if (adr.type == NA_BOT)
        return;

    client->natType = atoi(Info_ValueForKey(client->userinfo, "natType"));
    const char *xuidText = Info_ValueForKey(client->userinfo, "xuid");
    uint64_t &knownXuid = svs->mapXuid[clientNum];
    if (!*xuidText)
    {
        knownXuid = 0;
        SetClientConfigstring(SV_CS_CLIENT_XUID, clientNum, nullptr);
        SetClientConfigstring(SV_CS_CLIENT_XNADDR, clientNum, nullptr);
        SetClientConfigstring(SV_CS_CLIENT_NATTYPE, clientNum, nullptr);
        Net_Printf(NET_CHANNEL_SERVER, "Player '%s' logged out of Xbox Live\n", client->name);
        return;
    }

    const uint64_t xuid = Net_StringToId(xuidText);
    if (xuid == knownXuid)
        return;
    if (knownXuid)
    {
        Net_PrintWarning(NET_CHANNEL_SERVER,
            "Unregistering xuid %llx because %llx has gotten their clientNum (%i)\n", knownXuid, xuid, clientNum);
        sv_engine.partyClientLeft(clientNum);
    }
    knownXuid = xuid;

    char text[73];
    Net_Sprintf(text, "%i", client->natType);
    Net_Printf(NET_CHANNEL_SERVER, "Setting client %i NATTYPE to %s\n", clientNum, text);
    SetClientConfigstring(SV_CS_CLIENT_NATTYPE, clientNum, text);

    NET_XnAddrToString(SV_GetClientXnAddr(*client), text);
    SetClientConfigstring(SV_CS_CLIENT_XNADDR, clientNum, text);
    Net_Printf(NET_CHANNEL_SERVER, "Setting client %i XUID to %s\n", clientNum, xuidText);
    SetClientConfigstring(SV_CS_CLIENT_XUID, clientNum, xuidText);
    if (xuid)
        sv_engine.partyClientJoined(clientNum, adr, xuid, client->name, client->userinfo, client->natType);
}

// jb_mp_s: 0x102F0580
void SV_SendClientGameState(client_t *client)
{
    // What is left of an older message goes first, all at once.
    while (client->state != CS_FREE && client->netchan.unsentFragments)
    {
        if (!SV_Netchan_TransmitNextFragment(client) && client->netchan.remoteAddress.type != NA_BOT)
        {
            SV_DropClient(client, "EXE_TRANSMITERROR", false);
            return;
        }
    }

    if (client->bIsTestClient)
    {
        memset(client->stats, 0, sizeof(client->stats));
        client->statPacketsReceived = ALL_STATS_PACKETS;
    }
    if (client->statPacketsReceived != ALL_STATS_PACKETS)
    {
        SV_DropClient(client, "EXE_NEEDSTATS", true);
        return;
    }

    Net_DPrintf(NET_CHANNEL_SERVER, "SV_SendClientGameState() for %s\n", client->name);
    Net_DPrintf(NET_CHANNEL_SERVER, "Going from CS_CONNECTED to CS_CLIENTLOADING for %s\n", client->name);
    client->state = CS_CLIENTLOADING;
    client->unknown_85AF8 = 0;
    // Until the client has this message its commands are not for this map.
    client->gamestateMessageNum = client->netchan.outgoingSequence;

    msg_t msg;
    MSG_Init(&msg, SV_MessageBuffer(), MAX_MSGLEN);
    MSG_ClearLastReferencedEntity(&msg);
    MSG_WriteLong(&msg, client->lastClientCommand);
    SV_UpdateServerCommandsToClient(client, &msg);
    MSG_WriteByte(&msg, svc_gamestate);
    MSG_WriteLong(&msg, client->reliableSequence);

    MSG_WriteByte(&msg, svc_configstring);
    for (int32_t i = 0; i < MAX_CONFIGSTRINGS; ++i)
    {
        if (sv.configstrings[i].empty())
            continue;
        MSG_WriteBit1(&msg);
        MSG_WriteBits(&msg, i, CONFIGSTRING_NET_BITS);
        MSG_WriteBigString(&msg, sv.configstrings[i].c_str());
    }
    MSG_WriteBit0(&msg);

    static constexpr entityState_t none{};
    for (const svEntity_t &entity : sv.svEntities)
    {
        if (!entity.baseline.s.number)
            continue;
        MSG_WriteByte(&msg, svc_baseline);
        MSG_ClearLastReferencedEntity(&msg);
        MSG_WriteEntity(&msg, 0, &none, &entity.baseline.s, true);
    }
    MSG_WriteByte(&msg, svc_EOF);
    MSG_WriteLong(&msg, ClientNum(client));
    MSG_WriteLong(&msg, sv.checksumFeed);
    MSG_WriteByte(&msg, svc_destructiblestate);
    sv_game.writeDestructibles(&msg);
    MSG_WriteByte(&msg, svc_EOF);

    Net_DPrintf(NET_CHANNEL_SERVER, "Sending %i bytes in gamestate to client: %i\n", msg.cursize, ClientNum(client));
    SV_SendMessageToClient(&msg, client);
}

// jb_mp_s: 0x102EF480
void SV_ClientEnterWorld(client_t *client, const usercmd_t *cmd)
{
    Net_DPrintf(NET_CHANNEL_SERVER, "Going from CS_CLIENTLOADING to CS_ACTIVE for %s\n", client->name);
    client->state = CS_ACTIVE;
    const int32_t clientNum = ClientNum(client);
    client->gentity = SV_GentityNum(clientNum);
    client->gentity->s.number = clientNum;
    client->deltaMessage = -1;
    client->nextSnapshotTime = svs->time; // a snapshot at once
    client->lastUsercmd = *cmd;
    sv_game.clientBegin(clientNum);
}

// ---------------------------------------------------------------------------------------------------------------------
// Leaving

// jb_mp_s: 0x102EFA50
void SV_FreeClient(client_t *client)
{
    const int32_t clientNum = ClientNum(client);
    if (sv.state == SS_GAME)
        sv_game.clientDisconnect(clientNum);
    SV_SetUserinfo(clientNum, "");
    sv_game.freeScriptPers(&client->scriptId);
}

// jb_mp_s: 0x102F0520
void SV_FreeClients()
{
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        if (svs->clients[i].state >= CS_CONNECTED)
            SV_FreeClient(&svs->clients[i]);
    }
}

// jb_mp_s: 0x102EFB30
void SV_DropClient(client_t *client, const char *reason, bool tellThem)
{
    const clientConnectState_t oldState = client->state;
    if (oldState == CS_ZOMBIE)
        return;
    client->dropReason = nullptr;
    char name[32];
    Net_StrCpy(name, client->name);
    Net_DPrintf(NET_CHANNEL_SERVER, "Going to CS_ZOMBIE from %i for %s\n", static_cast<int32_t>(oldState), name);

    SV_FreeClient(client);
    client->state = CS_ZOMBIE;
    if (!client->gentity && client->netchan.remoteAddress.type == NA_IP)
    {
        for (challenge_t &challenge : svs->challenges)
        {
            if (challenge.adr.type == NA_IP && NET_CompareAdr(client->netchan.remoteAddress, challenge.adr))
            {
                challenge.connected = 0;
                break;
            }
        }
    }

    SV_SendServerCommand(nullptr, SV_CMD_CAN_IGNORE, "%c \"\025%s^7 \024%s%s\"", 'e', name, "\024",
        Net_StrICmp(reason, "EXE_DISCONNECTED") ? reason : "EXE_LEFTGAME");
    Net_Printf(NET_CHANNEL_SERVER, "%i:%s %s\n", ClientNum(client), name, reason);
    if (!tellThem)
        return;
    if (oldState == CS_ACTIVE)
        SV_SendServerCommand(client, SV_CMD_RELIABLE, "%c \"%s\"", 'w', reason);
    else
    {
        char text[MAX_STRING_CHARS];
        Net_Sprintf(text, "disconnect %s", reason);
        NET_OutOfBandPrint(NS_SERVER, client->netchan.remoteAddress, text);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Commands

static void UpdateUserinfo(client_t *client, const NetArgs &args) // 0x102EFAC0
{
    Net_StrCpy(client->userinfo, args[1]);
    SV_UserinfoChanged(client);
    sv_game.clientUserinfoChanged(ClientNum(client));
}

static void Disconnect(client_t *client, const NetArgs &) // 0x102F0560
{
    SV_DropClient(client, "EXE_DISCONNECTED", true);
}

struct ClientCommand
{
    const char *name;
    void (*function)(client_t *client, const NetArgs &args);
};
static constexpr ClientCommand clientCommands[] = {
    // 0x1055B004
    {"userinfo", UpdateUserinfo},
    {"disconnect", Disconnect},
};

// jb_mp_s: 0x102F0F70
static void ExecuteClientCommand(client_t *client, const char *text, bool toGame)
{
    const NetArgs args(text);
    for (const ClientCommand &command : clientCommands)
    {
        if (!strcmp(args[0], command.name))
        {
            command.function(client, args);
            return;
        }
    }
    if (toGame && sv.state == SS_GAME)
        sv_game.clientCommand(ClientNum(client), args);
}

// false: the client is gone. jb_mp_s: 0x102F1050
static bool ReadClientCommand(client_t *client, msg_t *msg)
{
    const int32_t sequence = MSG_ReadLong(msg);
    char text[MAX_STRING_CHARS];
    MSG_ReadString(msg, text);
    if (sequence <= client->lastClientCommand)
        return true; // again, because our answer did not come through
    if (sv_showCommands.Enabled())
        Net_Printf(NET_CHANNEL_SERVER, "clientCommand: %i : %s\n", sequence, text);
    if (sequence > client->lastClientCommand + 1)
    {
        Net_Printf(NET_CHANNEL_SERVER, "Client %s lost %i clientCommands\n", client->name,
            sequence - client->lastClientCommand + 1);
        SV_DropClient(client, "EXE_LOSTRELIABLECOMMANDS", true);
        return false;
    }

    const bool limited = strncmp(text, "team ", 5) && strncmp(text, "score ", 6) && strncmp(text, "mr ", 3);
    bool toGame = true;
    if (client->state >= CS_ACTIVE && client->netchan.remoteAddress.type != NA_LOOPBACK && sv_floodProtect.Enabled()
        && svs->time < client->nextReliableTime && limited)
    {
        toGame = false;
        Net_DPrintf(NET_CHANNEL_SERVER, "client text ignored for %s: %s\n", client->name, text);
    }
    if (limited)
        client->nextReliableTime = svs->time + 800;

    ExecuteClientCommand(client, text, toGame);
    client->lastClientCommand = sequence;
    Net_StrCpy(client->lastClientCommandString, text);
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Movement

// jb_mp_s: 0x102F0BD0
void SV_ClientThink(client_t *client, const usercmd_t *cmd)
{
    if (cmd->serverTime - svs->time > 20000)
    {
        Net_PrintWarning(NET_CHANNEL_SERVER,
            "Invalid command time %i from client %s, current server time is %i", cmd->serverTime, client->name,
            svs->time);
        return;
    }
    client->lastUsercmd = *cmd;
    if (client->state != CS_ACTIVE)
        return;
    const int32_t clientNum = ClientNum(client);
    sv_game.setLastServerTime(clientNum, cmd->serverTime);
    sv_game.clientThink(clientNum);
}

// jb_mp_s: 0x102F0C90
static void SV_UserMove(client_t *client, msg_t *msg, bool delta)
{
    client->deltaMessage = delta ? client->messageAcknowledge : -1;
    if (client->reliableSequence - client->reliableAcknowledge >= MAX_RELIABLE_COMMANDS)
        return;

    const int32_t cmdCount = MSG_ReadByte(msg);
    if (cmdCount < 1)
    {
        Net_Printf(NET_CHANNEL_SERVER, "cmdCount < 1\n");
        return;
    }
    if (cmdCount > MAX_PACKET_USERCMDS)
    {
        Net_Printf(NET_CHANNEL_SERVER, "cmdCount > MAX_PACKET_USERCMDS\n");
        return;
    }

    const int32_t key = MSG_GetUsercmdKey(sv.checksumFeed, client->messageAcknowledge,
        client->reliableCommandInfo[client->reliableAcknowledge & (MAX_RELIABLE_COMMANDS - 1)].cmd);
    const playerState_t *ps = sv_game.playerState(ClientNum(client));
    usercmd_t nullCmd;
    MSG_SetDefaultUserCmd(ps, &nullCmd);

    const auto hasWeapon = [&](int32_t weapon) {
        return weapon >= 0 && weapon < sv_game.weaponCount()
            && ps->weapons[weapon / 32] & 1u << (weapon % 32);
    };
    usercmd_t cmds[MAX_PACKET_USERCMDS] = {};
    const usercmd_t *oldCmd = &nullCmd;
    for (int32_t i = 0; i < cmdCount; ++i)
    {
        usercmd_t *cmd = &cmds[i];
        MSG_ReadDeltaUsercmdKey(msg, key, oldCmd, cmd);
        if (!hasWeapon(cmd->weapon))
            cmd->weapon = static_cast<uint8_t>(ps->weapon);
        if (!hasWeapon(cmd->offHandIndex))
            cmd->offHandIndex = static_cast<uint8_t>(ps->offHandIndex);
        oldCmd = cmd;
    }
    const int32_t origin[3] = {MSG_ReadLong(msg), MSG_ReadLong(msg), MSG_ReadLong(msg)};
    memcpy(client->predictedOrigin, origin, sizeof(origin));
    client->predictedOriginServerTime = MSG_ReadLong(msg);

    clientSnapshot_t &frame = client->frames[client->messageAcknowledge & (PACKET_BACKUP - 1)];
    if (frame.messageAcked <= 0)
        frame.messageAcked = net_host.milliseconds();

    if (client->state == CS_CLIENTLOADING)
        SV_ClientEnterWorld(client, &cmds[0]);
    if (client->state != CS_ACTIVE)
    {
        client->deltaMessage = -1;
        return;
    }
    // Commands are sent more than once. Only those that are newer count.
    const int32_t lastTime = cmds[cmdCount - 1].serverTime;
    for (int32_t i = 0; i < cmdCount; ++i)
    {
        if (cmds[i].serverTime <= lastTime && cmds[i].serverTime > client->lastUsercmd.serverTime)
            SV_ClientThink(client, &cmds[i]);
    }
}

// jb_mp_s: 0x102F1280
void SV_ExecuteClientMessage(client_t *client, msg_t *msg)
{
    uint8_t data[MAX_CLIENT_MSGLEN];
    msg_t body;
    MSG_Init(&body, data, sizeof(data));
    const int32_t size =
        MSG_ReadBitsCompress(msg->data + msg->readcount, msg->cursize - msg->readcount, data, sizeof(data));
    // SUQOS: DEVIATION - the DLL writes on behind its buffer.
    if (size < 0)
    {
        Net_PrintWarning(NET_CHANNEL_SERVER, "Message of client %i is too long\n", ClientNum(client));
        return;
    }
    body.cursize = size;

    if (client->serverId != sv_serverId_value && !client->downloadName[0])
    {
        if ((client->serverId ^ sv_serverId_value) & 0xF0)
        {
            // From another map. If it has seen a message after the gamestate, that one is lost.
            if (client->messageAcknowledge > client->gamestateMessageNum)
            {
                Net_DPrintf(NET_CHANNEL_SERVER, "%s : dropped gamestate, resending\n", client->name);
                SV_SendClientGameState(client);
            }
        }
        else if (client->state == CS_CLIENTLOADING)
        {
            // From before a restart of this map.
            const usercmd_t cmd = client->lastUsercmd;
            SV_ClientEnterWorld(client, &cmd);
        }
        return;
    }

    int32_t command;
    while ((command = MSG_ReadBits(&body, CLC_OP_BITS)) == clc_clientCommand)
    {
        if (!ReadClientCommand(client, &body) || client->state == CS_ZOMBIE)
            return;
    }
    if (command == clc_move || command == clc_moveNoDelta)
        SV_UserMove(client, &body, command == clc_move);
    else if (command != clc_EOF)
    {
        Net_PrintWarning(NET_CHANNEL_SERVER, "WARNING: bad command byte %i for client %i\n", command,
            ClientNum(client));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Test clients

// jb_mp_s: 0x102F09A0
int32_t SV_AddTestClient()
{
    static uint16_t botPort; // 0x12B2C340

    int32_t free = 0;
    while (free < sv_maxclients.Int() && svs->clients[free].state != CS_FREE)
        ++free;
    if (free == sv_maxclients.Int())
        return -1;

    char xuid[17];
    Net_IdToString(static_cast<uint32_t>(rand()), xuid);
    const uint32_t part = (rand() & 0xFF) * 0x01010101u;
    char address[73];
    for (int32_t i = 0; i < 9; ++i)
        Net_Sprintf(address + 8 * i, 9, "%08x", part);
    char text[MAX_STRING_CHARS];
    Net_Sprintf(text,
        "connect \"\\cg_predictItems\\1\\cl_anonymous\\0\\color\\4\\head\\default\\model\\multi\\snaps\\20\\rate\\5000"
        "\\name\\bot%d\\xuid\\%s\\xnaddr\\%s\\natType\\2\\protocol\\%d\"",
        static_cast<int32_t>(botPort), static_cast<const char *>(xuid), static_cast<const char *>(address),
        msg_protocolVersion);

    const netadr_t adr = {NA_BOT, {}, botPort++};
    SV_DirectConnect(adr, NetArgs(text));
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        client_t *client = &svs->clients[i];
        if (client->state == CS_FREE || !NET_CompareBaseAdr(client->netchan.remoteAddress, adr))
            continue;
        client->bIsTestClient = 1;
        SV_SendClientGameState(client);
        static constexpr usercmd_t cmd{};
        SV_ClientEnterWorld(client, &cmd);
        return i;
    }
    return -1;
}

static bool (*sv_botThink)(client_t *client);

void SV_SetBotThink(bool (*think)(client_t *client))
{
    sv_botThink = think;
}

// The DLL leaves serverTime at 0. jb_mp_s: 0x102FA590
void SV_BotUserMove(client_t *client)
{
    if (!client->gentity)
        return;
    if (sv_botThink && sv_botThink(client))
        return;
    const int32_t clientNum = ClientNum(client);
    usercmd_t cmd = {};
    cmd.weapon = static_cast<uint8_t>(sv_game.playerState(clientNum)->weapon);
    if (!sv_game.getArchiveTime(clientNum))
    {
        const auto random = [] { return static_cast<float>(rand() * (1.0 / 32768.0)); };
        if (random() < 0.5f && sv_botsPressAttackBtn.Enabled())
            cmd.buttons |= BUTTON_ATTACK;
        if (random() < 0.5f)
            cmd.buttons |= BUTTON_USE | BUTTON_USE_RELOAD;
        if (random() < 0.33f)
            cmd.forwardmove = 127;
        else if (random() < 0.5f)
            cmd.forwardmove = -127;
        if (random() < 0.33f)
            cmd.rightmove = 127;
        else if (random() < 0.5f)
            cmd.rightmove = -127;
        for (int32_t &angle : cmd.angles)
        {
            if (random() < 0.33f)
                angle = static_cast<int32_t>((random() * 2.0 - 1.0) * 360.0);
        }
    }
    client->deltaMessage = client->netchan.outgoingSequence - 1;
    SV_ClientThink(client, &cmd);
}

} // namespace qos
