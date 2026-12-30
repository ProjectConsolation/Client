// Finding servers on the local network, and connecting to an address (cl_parse_mp.cpp and cl_main_mp.cpp of the
// original; connectIP is from the Client mod).

#include "cl_local.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

constexpr int32_t MAX_LOCAL_SERVERS = 128;

static CLServerInfo s_servers[MAX_LOCAL_SERVERS]; // 0x11255DA8
static int32_t s_serverCount;                     // 0x11255DA0

int32_t CL_GetServerCount()
{
    return s_serverCount;
}

CLServerInfo *CL_GetServer(int32_t index)
{
    return index >= 0 && index < s_serverCount ? &s_servers[index] : nullptr;
}

// jb_mp_s: 0x102FFD90
void CL_SetServerVisible(int32_t index, bool visible)
{
    if (index >= 0 && index < MAX_LOCAL_SERVERS)
        s_servers[index].visible = visible;
}

// jb_mp_s: 0x1031D8B0
void CL_FindLocalServers()
{
    Net_Printf(NET_CHANNEL_DONTFILTER, "Scanning for servers on the local network...\n");
    s_serverCount = 0;
    for (CLServerInfo &server : s_servers)
    {
        const bool visible = server.visible;
        server = {};
        server.visible = visible;
    }
    static constexpr char request[] = "getinfo xxx";
    netadr_t adr = {};
    adr.type = NA_BROADCAST;
    adr.port = NET_SwapPort(NET_BROADCAST_PORT);
    for (int32_t i = 0; i < 2; ++i)
        NET_OutOfBandData(NS_CLIENT1, adr, {reinterpret_cast<const uint8_t *>(request), sizeof(request) - 1});
}

static bool ReadSession(const char *info, NetSessionInfo *session)
{
    if (!NET_StringToXnAddr(Info_ValueForKey(info, "xnaddr"), &session->host))
        return false;
    const uint64_t id = Net_StringToId(Info_ValueForKey(info, "xnkid"));
    memcpy(&session->id, &id, sizeof(id));
    uint32_t key[4] = {};
    sscanf_s(Info_ValueForKey(info, "xnkey"), "%8x%8x%8x%8x", &key[0], &key[1], &key[2], &key[3]);
    memcpy(&session->key, key, sizeof(key));
    return true;
}

// jb_mp_s: 0x1030E9C0
static void SetServerInfo(CLServerInfo *server, const char *info)
{
    const auto number = [info](const char *key) { return atoi(Info_ValueForKey(info, key)); };
    server->publicSlots = number("pslots");
    server->publicUsed = number("pused");
    server->privateSlots = number("prslots");
    server->privateUsed = number("prused");
    server->nonce = Net_StringToId(Info_ValueForKey(info, "nonce"));
    server->clients = number("clients");
    server->maxClients = number("sv_maxclients");
    server->netType = number("nettype");
    server->minPing = number("minping");
    server->maxPing = number("maxping");
    server->friendlyFire = number("ff");
    server->killcam = number("kc");
    server->hardware = number("hw");
    server->mod = number("mod");
    server->ping = 1; // the DLL does not measure it for these
    Net_StrCpy(server->hostName, Info_ValueForKey(info, "hostname"));
    Net_StrCpy(server->mapName, Info_ValueForKey(info, "mapname"));
    Net_StrCpy(server->game, Info_ValueForKey(info, "game"));
    Net_StrCpy(server->gameType, Info_ValueForKey(info, "gametype"));
}

// jb_mp_s: 0x1030EC90
void CL_ServerInfoPacket(const netadr_t &from, msg_t *msg, int32_t)
{
    char info[MAX_STRING_CHARS];
    MSG_ReadString(msg, info);
    const char *debugProtocol = net_host.dvarString("debug_protocol");
    const int32_t protocol = *debugProtocol ? atoi(debugProtocol) : msg_protocolVersion;
    if (atoi(Info_ValueForKey(info, "protocol")) != protocol)
        return;
    if (CL_CheckDirectQuery(from, info))
        return;

    NetSessionInfo session;
    if (!ReadSession(info, &session))
        return;
    // SUQOS: DEVIATION - XNet made an address of the XNADDR. Here it is where the answer came from; a host does not know its
    // own.
    if (from.type == NA_IP)
    {
        memcpy(session.host.ip, from.ip, sizeof(session.host.ip));
        memcpy(session.host.ipOnline, from.ip, sizeof(session.host.ipOnline));
        session.host.portOnline = from.port;
    }
    for (int32_t i = 0; i < s_serverCount; ++i)
    {
        if (!memcmp(&s_servers[i].session.host, &session.host, sizeof(session.host)))
            return;
    }
    if (s_serverCount == MAX_LOCAL_SERVERS)
    {
        Net_DPrintf(NET_CHANNEL_CLIENT, "MAX_OTHER_SERVERS hit, dropping infoResponse\n");
        return;
    }
    CLServerInfo *server = &s_servers[s_serverCount++];
    server->session = session;
    server->adr = from;
    SetServerInfo(server, info);
    Net_Printf(NET_CHANNEL_CLIENT, "xenoninfo: %s %s\n", NET_AdrToString(from), server->hostName);
}

// jb_mp_s: 0x10300110. Only letters count, unless they are the same.
static int32_t CompareHostNames(const char *a, const char *b)
{
    char cleanA[32];
    char cleanB[32];
    const auto clean = [](const char *from, char *to) {
        for (; *from; ++from)
        {
            if (isalpha(static_cast<uint8_t>(*from)))
                *to++ = *from;
        }
        *to = 0;
    };
    clean(a, cleanA);
    clean(b, cleanB);
    const int32_t result = Net_StrICmp(cleanA, cleanB);
    return result ? result : Net_StrICmp(a, b);
}

// jb_mp_s: 0x10300170
static int32_t CompareServers(const CLServerInfo &a, const CLServerInfo &b, int32_t key, bool descending)
{
    int32_t result = 0;
    if (key == 0)
        result = CompareHostNames(a.hostName, b.hostName);
    else if (key == 1)
    {
        char nameA[64];
        Net_StrCpy(nameA, cl_engine.mapDisplayName(a.mapName));
        result = Net_StrICmp(nameA, cl_engine.mapDisplayName(b.mapName));
    }
    else if (key == 2)
        result = a.clients - b.clients;
    else if (key == 3)
        result = Net_StrICmp(a.gameType, b.gameType);
    if (!result)
    {
        if (key != 4)
            descending = false;
        result = a.ping - b.ping;
        if (!result)
            result = Net_StrICmp(a.gameType, b.gameType);
        if (!result)
            result = CompareHostNames(a.hostName, b.hostName);
    }
    return descending ? -result : result;
}

void CL_SortServers(int32_t key, bool descending, int32_t *order, int32_t count)
{
    std::stable_sort(order, order + count, [=](int32_t a, int32_t b) {
        const CLServerInfo *serverA = CL_GetServer(a);
        const CLServerInfo *serverB = CL_GetServer(b);
        return serverA && serverB && CompareServers(*serverA, *serverB, key, descending) < 0;
    });
}

// ---------------------------------------------------------------------------------------------------------------------
// connectIP. The address answers "getinfo" like a server on the local network, which gives the session.

constexpr int32_t DIRECT_QUERY_RESEND = 500;
constexpr int32_t DIRECT_QUERY_TIMEOUT = 5000;

struct DirectQuery
{
    bool active;
    netadr_t adr;
    char challenge[16];
    int32_t startTime;
    int32_t sendTime;
};
static DirectQuery s_query;

void CL_CancelDirectQuery()
{
    s_query.active = false;
}

static void SendDirectQuery()
{
    char text[32];
    Net_Sprintf(text, "getinfo %s", static_cast<const char *>(s_query.challenge));
    NET_OutOfBandPrint(NS_CLIENT1, s_query.adr, text);
    s_query.sendTime = net_host.milliseconds();
}

void CL_ConnectToAddress(const netadr_t &adr)
{
    s_query = {};
    s_query.active = true;
    s_query.adr = adr;
    s_query.startTime = net_host.milliseconds();
    Net_Sprintf(s_query.challenge, "%08x", Net_Random());
    Net_Printf(NET_CHANNEL_CLIENT, "[connectIP] querying %s\n", NET_AdrToString(adr));
    SendDirectQuery();
}

void CL_UpdateDirectQuery()
{
    if (!s_query.active)
        return;
    const int32_t now = net_host.milliseconds();
    if (now - s_query.startTime >= DIRECT_QUERY_TIMEOUT)
    {
        s_query.active = false;
        Net_PrintWarning(NET_CHANNEL_CLIENT, "[connectIP] timed out waiting for host session information\n");
    }
    else if (now - s_query.sendTime >= DIRECT_QUERY_RESEND)
        SendDirectQuery();
}

bool CL_CheckDirectQuery(const netadr_t &from, const char *info)
{
    if (!s_query.active || !NET_CompareAdr(from, s_query.adr)
        || strcmp(Info_ValueForKey(info, "challenge"), s_query.challenge))
        return false;
    s_query.active = false;
    NetSessionInfo session;
    if (!ReadSession(info, &session))
    {
        Net_PrintWarning(NET_CHANNEL_CLIENT,
            "[connectIP] host returned invalid or missing QoS session information\n");
        return true;
    }
    CL_ConnectToServer(session, from);
    return true;
}

} // namespace qos
