#include "net_udp.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#pragma comment(lib, "ws2_32.lib")

namespace qos
{

// Every datagram between two games starts with the size of the part that XNet encrypts. Voice is behind that part.
// The DLL drops the word when it reads. Broadcasts do not have it.
constexpr size_t SIZE_WORD = 2;
constexpr size_t MAX_DATAGRAM = 65507;
constexpr int32_t MAX_PORT_TRIES = 10;

static NetDvar net_ip = NetDvarString("net_ip", "localhost", NET_DVAR_LATCH, "Network IP address");
// SUQOS: DEVIATION - the DLL's default is 1000 with its bytes swapped, and it opens 1000 whatever the value is.
static NetDvar net_port = NetDvarInt("net_port", "1000", 0, 65535, NET_DVAR_LATCH, "Network port");

// SUQOS: DEVIATION - XNet encrypted everything. Here each datagram is in the envelope of the Client mod's xlive.dll, so that
// games with that file can be reached: these 56 bytes, then what the DLL gives to XSocketSendTo.
#pragma pack(push, 1)
struct NetEnvelope
{
    char magic[8];
    uint32_t length; // of what follows
    NetXnAddr sender;
    NetSessionId session;
};
#pragma pack(pop)
static_assert(sizeof(NetEnvelope) == 56);
static constexpr char ENVELOPE_MAGIC[8] = { 'C', 'S', 'L', 'N', 'E', 'T', '0', '1' };

struct NetPeer
{
    NetXnAddr address;
    NetSessionId session;
};
static std::map<std::pair<uint32_t, uint16_t>, NetPeer> s_peers; // by IP and port
constexpr size_t MAX_PEERS = 256;

static SOCKET s_gameSocket = INVALID_SOCKET;      // 0x10557690
static SOCKET s_broadcastSocket = INVALID_SOCKET; // 0x10557694
static uint16_t s_gamePort;
static bool s_started;
static bool s_enabled;

static const char *SocketError(int32_t error)
{
    static char text[32];
    Net_Sprintf(text, "%i", error);
    return text;
}

static SOCKET OpenSocket(uint32_t address, uint16_t port, bool shared)
{
    const SOCKET socketHandle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socketHandle == INVALID_SOCKET)
    {
        Net_PrintWarning(NET_CHANNEL_SYSTEM, "WARNING: UDP_OpenSocket: socket: %s\n", SocketError(WSAGetLastError()));
        return INVALID_SOCKET;
    }
    const BOOL yes = TRUE;
    setsockopt(socketHandle, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char *>(&yes), sizeof(yes));
    if (shared)
        setsockopt(socketHandle, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&yes), sizeof(yes));

    sockaddr_in name = {};
    name.sin_family = AF_INET;
    name.sin_addr.s_addr = address;
    name.sin_port = htons(port);
    u_long nonBlocking = 1;
    if (bind(socketHandle, reinterpret_cast<const sockaddr *>(&name), sizeof(name))
        || ioctlsocket(socketHandle, FIONBIO, &nonBlocking))
    {
        closesocket(socketHandle);
        return INVALID_SOCKET;
    }
    return socketHandle;
}

static void CloseSocket(SOCKET &socketHandle)
{
    if (socketHandle != INVALID_SOCKET)
        closesocket(socketHandle);
    socketHandle = INVALID_SOCKET;
}

// jb_mp_s: 0x102446C0, in 0x10244890
static bool OpenSockets()
{
    uint32_t address = INADDR_ANY;
    const char *ip = net_ip.String();
    if (*ip && Net_StrICmp(ip, "localhost"))
    {
        in_addr parsed;
        if (inet_pton(AF_INET, ip, &parsed) == 1)
            address = parsed.s_addr;
        else
            Net_PrintWarning(NET_CHANNEL_SYSTEM, "net_ip %s is not an address\n", ip);
    }

    // SUQOS: DEVIATION - takes the next free port, so that two games can run on one computer.
    const int32_t wanted = net_port.Int() ? net_port.Int() : NET_GAME_PORT;
    for (int32_t i = 0; i < MAX_PORT_TRIES && s_gameSocket == INVALID_SOCKET; ++i)
    {
        const int32_t port = wanted + i;
        if (port > 0xFFFF || port == NET_BROADCAST_PORT)
            continue;
        Net_Printf(NET_CHANNEL_SYSTEM, "Opening IP socket: %s:%i\n", ip, port);
        s_gameSocket = OpenSocket(address, static_cast<uint16_t>(port), false);
        s_gamePort = static_cast<uint16_t>(port);
    }
    if (s_gameSocket == INVALID_SOCKET)
    {
        s_gamePort = 0;
        return false;
    }
    // Everybody on this computer listens on the same port.
    s_broadcastSocket = OpenSocket(address, NET_BROADCAST_PORT, true);
    if (s_broadcastSocket == INVALID_SOCKET)
        Net_PrintWarning(NET_CHANNEL_SYSTEM, "Broadcast port %i is in use. Local games cannot find this one.\n",
            static_cast<int32_t>(NET_BROADCAST_PORT));
    return true;
}

static std::pair<uint32_t, uint16_t> PeerKey(const netadr_t &adr)
{
    uint32_t ip;
    memcpy(&ip, adr.ip, sizeof(ip));
    return { ip, adr.port };
}

static NetPeer *RememberPeer(const netadr_t &adr)
{
    const auto key = PeerKey(adr);
    if (!s_peers.contains(key) && s_peers.size() >= MAX_PEERS)
        s_peers.clear(); // they are learned again with the next packets
    return &s_peers[key];
}

bool NET_GetPeerXnAddr(const netadr_t &adr, NetXnAddr *address)
{
    const auto peer = s_peers.find(PeerKey(adr));
    if (adr.type != NA_IP || peer == s_peers.end() || !peer->second.address.xuid)
        return false;
    *address = peer->second.address;
    return true;
}

void NET_SetPeerSession(const netadr_t &adr, const NetSessionId &session)
{
    if (adr.type == NA_IP)
        RememberPeer(adr)->session = session;
}

static NetRelay s_relay;

void NET_SetRelay(const NetRelay &relay)
{
    s_relay = relay;
}

static std::vector<uint8_t> MakeEnvelope(const netadr_t &to, const uint8_t *data, size_t size)
{
    NetEnvelope envelope{};
    memcpy(envelope.magic, ENVELOPE_MAGIC, sizeof(envelope.magic));
    envelope.length = static_cast<uint32_t>(size);
    envelope.sender = Net_GetIdentity().address;
    if (const auto peer = s_peers.find(PeerKey(to)); to.type == NA_IP && peer != s_peers.end())
        envelope.session = peer->second.session;
    std::vector<uint8_t> datagram(sizeof(envelope) + size);
    memcpy(datagram.data(), &envelope, sizeof(envelope));
    memcpy(datagram.data() + sizeof(envelope), data, size);
    return datagram;
}

// Takes the envelope off. A datagram without one stays as it is. false: it is broken.
static bool OpenEnvelope(uint8_t *data, int32_t *size, netadr_t *from, bool isBroadcast)
{
    NetEnvelope envelope;
    if (*size < static_cast<int32_t>(sizeof(envelope.magic)) || memcmp(data, ENVELOPE_MAGIC, sizeof(envelope.magic)))
        return true;
    if (*size <= static_cast<int32_t>(sizeof(envelope)))
        return false;
    memcpy(&envelope, data, sizeof(envelope));
    *size -= static_cast<int32_t>(sizeof(envelope));
    const auto *const identity = reinterpret_cast<const uint8_t *>(&envelope.sender) + offsetof(NetXnAddr, machineId);
    if (envelope.length != static_cast<uint32_t>(*size)
        || std::all_of(identity, identity + sizeof(NetXnAddr) - offsetof(NetXnAddr, machineId), [](uint8_t b) { return !b; }))
        return false;
    // A broadcast does not come from the port of the game.
    if (isBroadcast && envelope.sender.portOnline)
        from->port = envelope.sender.portOnline;
    NetPeer *const peer = RememberPeer(*from);
    peer->address = envelope.sender;
    static constexpr NetSessionId none{};
    if (memcmp(&envelope.session, &none, sizeof(none)))
        peer->session = envelope.session;
    memmove(data, data + sizeof(envelope), *size);
    return true;
}

static bool SendDatagram(const netadr_t &to, const uint8_t *payload, size_t payloadSize)
{
    const std::vector<uint8_t> datagram = MakeEnvelope(to, payload, payloadSize);
    const uint8_t *const data = datagram.data();
    const size_t size = datagram.size();
    if (to.type == NA_IP && to.ip[0] == NET_RELAY_NET)
        return s_relay.send && s_relay.send(to.ip[3], ntohs(to.port), datagram);
    sockaddr_in name = {};
    name.sin_family = AF_INET;
    if (to.type == NA_BROADCAST)
    {
        name.sin_addr.s_addr = INADDR_BROADCAST;
        name.sin_port = htons(NET_BROADCAST_PORT);
    }
    else
    {
        // SUQOS: DEVIATION - the DLL sends everything to port 1000 of the peer's XNet address.
        memcpy(&name.sin_addr, to.ip, sizeof(to.ip));
        name.sin_port = to.port;
    }
    const int32_t length = static_cast<int32_t>(size);
    const int32_t sent = sendto(s_gameSocket, reinterpret_cast<const char *>(data), length, 0,
        reinterpret_cast<const sockaddr *>(&name), sizeof(name));
    if (sent == SOCKET_ERROR)
    {
        const int32_t error = WSAGetLastError();
        if (error == WSAEWOULDBLOCK)
            return true; // lost, like on the way
        Net_Printf(NET_CHANNEL_SYSTEM, "Error trying to send packet, error %i\n", error);
        return error != WSAEHOSTUNREACH;
    }
    if (sent != length)
    {
        Net_Printf(NET_CHANNEL_SYSTEM,
            "Datagram socket sent less than a single datagram, tried to send %d but only sent %d.\n", length, sent);
    }
    return true;
}

static bool SendWithSizeWord(const netadr_t &to, std::span<const uint8_t> data, uint16_t encryptedSize)
{
    if (s_gameSocket == INVALID_SOCKET)
        return false;
    uint8_t datagram[MAX_OUT_OF_BAND_DATAGRAM];
    if (data.size() > sizeof(datagram) - SIZE_WORD)
        return false;
    memcpy(datagram, &encryptedSize, SIZE_WORD);
    memcpy(datagram + SIZE_WORD, data.data(), data.size());
    return SendDatagram(to, datagram, data.size() + SIZE_WORD);
}

// jb_mp_s: 0x10244600, 0x10244480, 0x10244360
static bool SendGameData(const netadr_t &to, std::span<const uint8_t> data)
{
    if (to.type == NA_BROADCAST)
        return s_gameSocket != INVALID_SOCKET && SendDatagram(to, data.data(), data.size());
    if (to.type != NA_IP)
        Net_Error(NET_ERR_DROP, "\025Sys_SendPacket: bad address type");
    return SendWithSizeWord(to, data, static_cast<uint16_t>(data.size()));
}

static bool SendVoice(const netadr_t &to, std::span<const uint8_t> data)
{
    if (to.type != NA_IP)
        Net_Error(NET_ERR_DROP, "\025Sys_SendVoiceDataPacket: bad address type");
    return SendWithSizeWord(to, data, 0);
}

// jb_mp_s: 0x102447E0
static int32_t ReceiveFrom(SOCKET socketHandle, uint8_t *data, int32_t size, netadr_t *from)
{
    if (socketHandle == INVALID_SOCKET)
        return 0;
    for (;;)
    {
        sockaddr_in name = {};
        int nameLength = sizeof(name);
        const int32_t received = recvfrom(socketHandle, reinterpret_cast<char *>(data), size, 0,
            reinterpret_cast<sockaddr *>(&name), &nameLength);
        if (received == SOCKET_ERROR)
        {
            const int32_t error = WSAGetLastError();
            // SUQOS: DEVIATION - both tell of other packets: a peer that closed its port, and one that is too long.
            if (error == WSAECONNRESET || error == WSAEMSGSIZE)
                continue;
            if (error != WSAEWOULDBLOCK)
                Net_Error(NET_ERR_DROP, "Failed to recvfrom() socket, error %s.\n", SocketError(error));
            return 0;
        }
        from->type = NA_IP;
        memcpy(from->ip, &name.sin_addr, sizeof(from->ip));
        from->port = name.sin_port;
        return received;
    }
}

static int32_t ReceiveFromRelay(uint8_t (&data)[MAX_DATAGRAM], netadr_t *from)
{
    uint8_t peer;
    uint16_t port;
    std::vector<uint8_t> datagram;
    if (!s_relay.receive || !s_relay.receive(&peer, &port, &datagram) || datagram.size() > sizeof(data))
        return 0;
    *from = { NA_IP, { NET_RELAY_NET, 0, 0, peer }, htons(port) };
    memcpy(data, datagram.data(), datagram.size());
    return static_cast<int32_t>(datagram.size());
}

// jb_mp_s: 0x10244B70, 0x10244AA0
static bool Receive(netadr_t *from, msg_t *msg)
{
    if (!s_enabled)
        return false;
    uint8_t datagram[MAX_DATAGRAM];
    for (;;)
    {
        size_t offset = SIZE_WORD;
        int32_t size = ReceiveFromRelay(datagram, from);
        if (size <= 0)
            size = ReceiveFrom(s_gameSocket, datagram, sizeof(datagram), from);
        if (size <= 0)
        {
            offset = 0;
            size = ReceiveFrom(s_broadcastSocket, datagram, sizeof(datagram), from);
            if (size <= 0)
                return false;
            // The original sends its broadcasts from that port, and wants the answer on the game port.
            if (from->port == htons(NET_BROADCAST_PORT))
                from->port = htons(NET_GAME_PORT);
            if (!OpenEnvelope(datagram, &size, from, true))
                continue;
        }
        else if (!OpenEnvelope(datagram, &size, from, false))
        {
            continue;
        }
        const int32_t length = size - static_cast<int32_t>(offset);
        if (length <= 0 || length > msg->maxsize)
            continue;
        memcpy(msg->data, datagram + offset, length);
        msg->cursize = length;
        return true;
    }
}

uint16_t NET_GamePort()
{
    return s_gamePort;
}

// jb_mp_s: 0x10244AF0
void NET_Config(bool enable)
{
    if (enable == s_enabled)
        return;
    s_enabled = enable;
    if (!enable)
    {
        CloseSocket(s_gameSocket);
        CloseSocket(s_broadcastSocket);
        s_gamePort = 0;
        s_peers.clear();
        return;
    }
    if (!s_started)
    {
        WSADATA data;
        const int32_t error = WSAStartup(MAKEWORD(2, 2), &data);
        if (error)
            Net_Error(NET_ERR_FATAL, "WSAStartup\tfailed,\terror %d.\n", error);
        s_started = true;
    }
    if (!OpenSockets())
    {
        // SUQOS: DEVIATION - the DLL stops the game with an error. Local play works without the network.
        Net_PrintWarning(NET_CHANNEL_SYSTEM, "WARNING: Couldn't allocate IP port\n");
        s_enabled = false;
    }
}

void NET_Restart_f(const NetArgs &)
{
    NET_Config(false);
    NET_Config(true);
}

// jb_mp_s: 0x10244890
bool NET_Init()
{
    net_ip.Register();
    net_port.Register();
    NET_Config(true);
    NetTransport transport;
    transport.send = SendGameData;
    transport.sendVoice = SendVoice;
    transport.receive = Receive;
    NET_SetTransport(transport);
    return s_enabled;
}

void NET_Shutdown()
{
    NET_SetTransport({});
    NET_Config(false);
    if (s_started)
        WSACleanup();
    s_started = false;
}

} // namespace qos
