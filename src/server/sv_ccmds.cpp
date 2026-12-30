// The commands of the server's owner (sv_ccmds_mp.cpp).

#include "sv_local.h"

#include <cstring>

namespace qos
{

static bool CheckRunning()
{
    if (SV_IsRunning())
        return true;
    Net_Printf(NET_CHANNEL_DONTFILTER, "Server is not running.\n");
    return false;
}

// The text without colour codes and unprintable characters.
static void CleanName(char *name)
{
    char *to = name;
    for (const char *from = name; *from; ++from)
    {
        if (from[0] == '^' && from[1] && from[1] != '^' && from[1] >= '0' && from[1] <= '@')
            ++from;
        else if (*from >= ' ' && *from <= '~')
            *to++ = *from;
    }
    *to = 0;
}

// jb_mp_s: 0x102F7B10
static client_t *GetPlayerByName(const NetArgs &args)
{
    if (!SV_IsRunning())
        return nullptr;
    if (args.Count() < 2)
    {
        Net_Printf(NET_CHANNEL_DONTFILTER, "No player specified.\n");
        return nullptr;
    }
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        client_t *client = &svs->clients[i];
        if (client->state == CS_FREE)
            continue;
        char clean[64];
        Net_StrCpy(clean, client->name);
        CleanName(clean);
        if (!Net_StrICmp(client->name, args[1]) || !Net_StrICmp(clean, args[1]))
            return client;
    }
    Net_Printf(NET_CHANNEL_DONTFILTER, "Player %s is not on the server\n", args[1]);
    return nullptr;
}

// jb_mp_s: 0x102F78E0
static void SV_Status_f(const NetArgs &)
{
    if (!CheckRunning())
        return;
    Net_Printf(NET_CHANNEL_DONTFILTER, "map: %s\n", sv_mapname.String());
    Net_Printf(NET_CHANNEL_DONTFILTER,
        "num score ping guid   name            lastmsg address               qport rate\n");
    Net_Printf(NET_CHANNEL_DONTFILTER,
        "--- ----- ---- ------ --------------- ------- --------------------- ----- -----\n");
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        const client_t &client = svs->clients[i];
        if (client.state == CS_FREE)
            continue;
        char ping[8];
        if (client.state == CS_CONNECTED)
            Net_StrCpy(ping, "CNCT");
        else if (client.state == CS_ZOMBIE)
            Net_StrCpy(ping, "ZMBI");
        else
            Net_Sprintf(ping, "%4i", client.ping < 9999 ? client.ping : 9999);
        char name[64];
        Net_StrCpy(name, client.name);
        CleanName(name);
        const int32_t padding = 16 - static_cast<int32_t>(strlen(name));
        // The qport column stays empty, there too.
        Net_Printf(NET_CHANNEL_DONTFILTER, "%3i %5i %s %6i %s^7%*s%7i %-22s %5i\n", i, sv_game.clientScore(i), ping,
            client.guid, client.name, padding > 0 ? padding : 0, "", svs->time - client.lastPacketTime,
            NET_AdrToString(client.netchan.remoteAddress), client.rate);
    }
    Net_Printf(NET_CHANNEL_DONTFILTER, "\n");
}

// jb_mp_s: 0x102F7C30
static void SV_SetPerk_f(const NetArgs &args)
{
    if (const client_t *client = GetPlayerByName(args))
        sv_game.setPerk(ClientNum(client), args[2]);
}

// jb_mp_s: 0x102F7CF0
static void SV_DumpUser_f(const NetArgs &args)
{
    if (!CheckRunning())
        return;
    if (args.Count() != 2)
    {
        Net_Printf(NET_CHANNEL_DONTFILTER, "Usage: info <userid>\n");
        return;
    }
    const client_t *client = GetPlayerByName(args);
    if (!client)
        return;
    Net_Printf(NET_CHANNEL_DONTFILTER, "userinfo\n");
    Net_Printf(NET_CHANNEL_DONTFILTER, "--------\n");
    Info_Print(client->userinfo);
}

// jb_mp_s: 0x102F7D60
static void SV_Systeminfo_f(const NetArgs &)
{
    Net_Printf(NET_CHANNEL_DONTFILTER, "System info settings:\n");
    Info_Print(Dvar_InfoString(NET_DVAR_SYSTEMINFO));
}

// jb_mp_s: 0x102F7D80
static void SV_Serverinfo_f(const NetArgs &)
{
    Net_Printf(NET_CHANNEL_DONTFILTER, "Server info settings:\n");
    Info_Print(Dvar_InfoString(NET_DVAR_SERVERINFO | NET_DVAR_SCRIPTINFO));
}

static void ConsoleText(const NetArgs &args, int32_t first, char (&text)[MAX_STRING_CHARS]) // 0x102F7850
{
    Net_StrCpy(text, "console: ");
    const int32_t length = static_cast<int32_t>(strlen(text));
    args.Join(first, text + length, MAX_STRING_CHARS - length);
}

// jb_mp_s: 0x102F7E80
static void SV_ConSay_f(const NetArgs &args)
{
    if (!CheckRunning() || args.Count() < 2)
        return;
    char text[MAX_STRING_CHARS];
    ConsoleText(args, 1, text);
    SV_SendServerCommand(nullptr, SV_CMD_CAN_IGNORE, "%c \"\025%s\"", 'h', text);
}

// jb_mp_s: 0x102F7DB0
static void SV_ConTell_f(const NetArgs &args)
{
    if (!CheckRunning() || args.Count() < 3)
        return;
    const int32_t clientNum = args.Int(1);
    if (clientNum < 0 || clientNum >= sv_maxclients.Int() || svs->clients[clientNum].state != CS_ACTIVE)
        return;
    char text[MAX_STRING_CHARS];
    ConsoleText(args, 2, text);
    SV_SendServerCommand(&svs->clients[clientNum], SV_CMD_CAN_IGNORE, "%c \"\025%s\"", 'h', text);
}

// In jb_mp_s: 0x103F52D0
bool SV_GameCommand(const char *text)
{
    return SV_IsRunning() && sv.state == SS_GAME && sv_game.consoleCommand(NetArgs(text));
}

// jb_mp_s: 0x102F82B0
static void SV_Map_f(const NetArgs &args)
{
    if (args.Count() < 2 || !*args[1])
        return;
    if (!*net_host.dvarString("com_playerProfile"))
    {
        Net_Printf(NET_CHANNEL_DONTFILTER, "Can't load a map without a player profile selected.\n");
        return;
    }
    char map[64];
    if (!Net_StrICmp(args[1], "random"))
    {
        static const char *const stockMaps[] = { "mp_barge", "mp_castle", "mp_docks", "mp_eco", "mp_embassy",
            "mp_icehotel", "mp_miamiconcourse", "mp_opera", "mp_rooftop", "mp_sauna", "mp_sciencecenter", "mp_siena" };
        Net_StrCpy(map, stockMaps[std::rand() % 12]);
    }
    else
        Net_StrCpy(map, args[1]);
    char *name = map;
    for (char *c = map; *c; ++c)
    {
        if (*c == '\\')
            *c = '/';
        if (*c == '/')
            name = c + 1;
    }
    SV_SpawnServer(name, SV_DvarBool("useSvMapPreloading") && sv_engine.isPartyHost());
    net_host.setDvar("sv_cheats", Net_StrICmp(args[0], "devmap") ? "0" : "1");
}

// jb_mp_s: 0x102F84E0, 0x102F84D0
static void SV_MapRestart_f(const NetArgs &)
{
    SV_MapRestart(false);
}

static void SV_FastRestart_f(const NetArgs &)
{
    SV_MapRestart(true);
}

// jb_mp_s: 0x102F7FD0
static void SV_KillServer_f(const NetArgs &)
{
    sv_engine.shutdownInternal("EXE_SERVERKILLED");
}

static void SV_Nothing_f(const NetArgs &)
{
}

// jb_mp_s: 0x102F84F0. scriptUsage and stringUsage belong to the script engine.
void SV_AddOperatorCommands()
{
    static bool added; // 0x12BB9D00
    if (added)
        return;
    added = true;
    net_host.addCommand("heartbeat", SV_Nothing_f);
    net_host.addCommand("status", SV_Status_f);
    net_host.addCommand("serverinfo", SV_Serverinfo_f);
    net_host.addCommand("systeminfo", SV_Systeminfo_f);
    net_host.addCommand("dumpuser", SV_DumpUser_f);
    net_host.addCommand("map_restart", SV_MapRestart_f);
    net_host.addCommand("fast_restart", SV_FastRestart_f);
    net_host.addCommand("map", SV_Map_f);
    net_host.addCommand("map_rotate", SV_Nothing_f);         // empty in the DLL
    net_host.addCommand("gameCompleteStatus", SV_Nothing_f); // empty in the DLL
    net_host.addCommand("devmap", SV_Map_f);
    net_host.addCommand("killserver", SV_KillServer_f);
    net_host.addCommand("setPerk", SV_SetPerk_f);
    if (SV_DvarInt("dedicated"))
    {
        net_host.addCommand("say", SV_ConSay_f);
        net_host.addCommand("tell", SV_ConTell_f);
    }
}

} // namespace qos
