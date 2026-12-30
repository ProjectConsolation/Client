#include "net_chan.h"

#include <atomic>
#include <cstdlib>
#include <cstring>

namespace qos
{

static NetDvar showpackets = NetDvarInt("showpackets", "0", 0, 2, 0, "Show packets");
static NetDvar showdrop = NetDvarBool("showdrop", false, 0, "Show dropped packets");
static NetDvar packetDebug = NetDvarBool("packetDebug", false, 0, "Enable packet debugging information");
static NetDvar net_profile = NetDvarInt("net_profile", "0", 0, 2, 0, "Profile network performance");
static NetDvar net_showprofile = NetDvarInt("net_showprofile", "0", 0, 3, 0, "Show network profiling display");
static NetDvar net_lanauthorize = NetDvarBool("net_lanauthorize", false, 0, "Authorise CD keys when using a LAN");
static NetDvar msg_printEntityNums = NetDvarBool("msg_printEntityNums", false, 0, "Print entity numbers");
static NetDvar msg_dumpEnts = NetDvarBool("msg_dumpEnts", false, 0, "Print snapshot entity info");
static NetDvar msg_hudelemspew = NetDvarBool("msg_hudelemspew", false, 0, "Debug hudelem fields changing");
// Registered again by the client with the same values.
static NetDvar systemlink = NetDvarBool("systemlink", false, 0, "Current game is a system link game");

static NetTransport s_transport;

// Names: 0x1055FA74
static const char *SocketName(netsrc_t sock)
{
    return sock == NS_SERVER ? "server" : "client1";
}

static bool ShowPackets(const netadr_t &adr)
{
    return showpackets.Int() && (showpackets.Int() > 1 || adr.type != NA_LOOPBACK);
}

static bool ShowDrops(const netadr_t &adr)
{
    return showdrop.Enabled() || ShowPackets(adr);
}

// jb_mp_s: 0x103F3A00
void Netchan_Init()
{
    for (NetDvar *dvar : {&showpackets, &showdrop, &packetDebug, &net_profile, &net_showprofile, &net_lanauthorize,
             &msg_printEntityNums, &msg_dumpEnts, &msg_hudelemspew, &systemlink})
        dvar->Register();
}

void NET_SetTransport(const NetTransport &transport)
{
    s_transport = transport;
}

bool Sys_GetPacket(netadr_t *from, msg_t *msg)
{
    return s_transport.receive && s_transport.receive(from, msg);
}

// ---------------------------------------------------------------------------------------------------------------------
// Addresses

// jb_mp_s: 0x103F2BC0, 0x103F28B0
bool NET_CompareAdr(const netadr_t &a, const netadr_t &b)
{
    if (a.type != b.type)
        return false;
    if (a.type == NA_LOOPBACK)
        return true;
    if (a.type != NA_IP)
    {
        Net_Printf(NET_CHANNEL_SYSTEM, "NET_CompareAdrSigned: bad address type\n");
        return true;
    }
    return a.port == b.port && !memcmp(a.ip, b.ip, sizeof(a.ip));
}

// jb_mp_s: 0x103F2C20, 0x103F2990
bool NET_CompareBaseAdr(const netadr_t &a, const netadr_t &b)
{
    if (a.type != b.type)
        return false;
    if (a.type == NA_LOOPBACK || a.type == NA_BOT)
        return a.port == b.port;
    if (a.type != NA_IP)
    {
        Net_Printf(NET_CHANNEL_SYSTEM, "NET_CompareBaseAdrSigned: bad address type\n");
        return true;
    }
    return !memcmp(a.ip, b.ip, sizeof(a.ip));
}

// jb_mp_s: 0x103F2310
bool NET_IsLocalAddress(const netadr_t &adr)
{
    return adr.type == NA_LOOPBACK || adr.type == NA_BOT;
}

// jb_mp_s: 0x10243E40
bool Sys_IsLANAddress(const netadr_t &adr)
{
    if (NET_IsLocalAddress(adr))
        return true;
    return adr.type == NA_IP && systemlink.Enabled();
}

uint16_t NET_SwapPort(uint16_t port)
{
    return static_cast<uint16_t>(port << 8 | port >> 8);
}

// jb_mp_s: 0x103F2470
const char *NET_AdrToString(const netadr_t &adr)
{
    static thread_local char texts[4][64];
    static thread_local uint32_t textIndex;
    char (&text)[64] = texts[++textIndex % 4];
    if (adr.type == NA_LOOPBACK)
        Net_StrCpy(text, "loopback");
    else if (adr.type == NA_IP)
    {
        Net_Sprintf(text, "%i.%i.%i.%i:%i", static_cast<int32_t>(adr.ip[0]), static_cast<int32_t>(adr.ip[1]),
            static_cast<int32_t>(adr.ip[2]), static_cast<int32_t>(adr.ip[3]),
            static_cast<int32_t>(NET_SwapPort(adr.port)));
    }
    else
        Net_StrCpy(text, "unknown");
    return text;
}

// jb_mp_s: 0x103F2770. Names are not looked up, there too.
bool NET_StringToAdr(const char *text, netadr_t *adr)
{
    *adr = {};
    if (!strcmp(text, "localhost"))
    {
        *adr = NET_LoopbackAdr();
        return true;
    }

    adr->type = NA_BAD;
    const char *end = text;
    uint8_t ip[4];
    for (int32_t i = 0; i < 4; ++i)
    {
        if (*end < '0' || *end > '9')
            return false;
        char *next;
        const unsigned long part = strtoul(end, &next, 10);
        if (part > 255 || *next != (i < 3 ? '.' : *next))
            return false;
        ip[i] = static_cast<uint8_t>(part);
        end = i < 3 ? next + 1 : next;
    }
    unsigned long port = NET_GAME_PORT;
    if (*end == ':')
    {
        char *next;
        port = strtoul(end + 1, &next, 10);
        if (next == end + 1)
            return false;
        end = next;
    }
    if (*end || !port || port > 0xFFFF || (ip[0] & ip[1] & ip[2] & ip[3]) == 255)
        return false;

    adr->type = NA_IP;
    memcpy(adr->ip, ip, sizeof(ip));
    adr->port = NET_SwapPort(static_cast<uint16_t>(port));
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// The loopback

struct LoopbackPacket
{
    uint8_t data[NET_LOOPBACK_PACKET_SIZE];
    int32_t size;
    int32_t port; // of the sender: a local client's number
};

struct Loopback // 0x10777EE0, one for the client and one for the server
{
    LoopbackPacket packets[NET_LOOPBACK_PACKETS];
    std::atomic<int32_t> get;
    std::atomic<int32_t> send;
};
static Loopback s_loopbacks[NS_MAXCLIENTS + 1];

struct ForwardedPacket
{
    netadr_t from;
    uint8_t data[NET_LOOPBACK_PACKET_SIZE];
    int32_t size;
};
static ForwardedPacket s_forwarded[NET_LOOPBACK_PACKETS]; // 0x10781DF0
static std::atomic<int32_t> s_forwardedGet;
static std::atomic<int32_t> s_forwardedSend;

// The oldest packets are lost when nobody read them in time.
static bool NextWaitingPacket(std::atomic<int32_t> &get, const std::atomic<int32_t> &send, int32_t *index)
{
    if (send - get > NET_LOOPBACK_PACKETS)
        get = send - NET_LOOPBACK_PACKETS;
    if (get >= send)
        return false;
    *index = get & (NET_LOOPBACK_PACKETS - 1);
    return true;
}

static void SetReceived(msg_t *msg, const uint8_t *data, int32_t size)
{
    memcpy(msg->data, data, size);
    msg->cursize = size;
}

// jb_mp_s: 0x103F2620
void NET_SendLoopPacket(netsrc_t from, std::span<const uint8_t> data, const netadr_t &to)
{
    if (data.size() > NET_LOOPBACK_PACKET_SIZE)
    {
        // The DLL writes over the next packet here.
        Net_PrintWarning(NET_CHANNEL_SYSTEM, "NET_SendLoopPacket: packet of %i bytes dropped\n",
            static_cast<int32_t>(data.size()));
        return;
    }
    Loopback &loop = s_loopbacks[from == NS_SERVER ? to.port : NS_SERVER];
    LoopbackPacket &packet = loop.packets[loop.send & (NET_LOOPBACK_PACKETS - 1)];
    memcpy(packet.data, data.data(), data.size());
    packet.size = static_cast<int32_t>(data.size());
    packet.port = from == NS_SERVER ? 0 : from;
    ++loop.send;
}

// jb_mp_s: 0x103F26C0
bool NET_GetLoopPacket(netsrc_t to, netadr_t *from, msg_t *msg)
{
    Loopback &loop = s_loopbacks[to];
    int32_t index;
    if (!NextWaitingPacket(loop.get, loop.send, &index))
        return false;
    const LoopbackPacket &packet = loop.packets[index];
    SetReceived(msg, packet.data, packet.size);
    *from = NET_LoopbackAdr(packet.port);
    ++loop.get;
    return true;
}

// jb_mp_s: 0x103F25C0
void NET_ForwardToClient(const netadr_t &from, const msg_t &msg)
{
    if (msg.cursize > NET_LOOPBACK_PACKET_SIZE)
        return;
    ForwardedPacket &packet = s_forwarded[s_forwardedSend & (NET_LOOPBACK_PACKETS - 1)];
    packet.from = from;
    memcpy(packet.data, msg.data, msg.cursize);
    packet.size = msg.cursize;
    ++s_forwardedSend;
}

// jb_mp_s: 0x103F2530
bool NET_GetForwardedPacket(netadr_t *from, msg_t *msg)
{
    int32_t index;
    if (!NextWaitingPacket(s_forwardedGet, s_forwardedSend, &index))
        return false;
    SetReceived(msg, s_forwarded[index].data, s_forwarded[index].size);
    *from = s_forwarded[index].from;
    ++s_forwardedGet;
    return true;
}

void NET_ClearLocalPackets()
{
    for (Loopback &loop : s_loopbacks)
        loop.get = loop.send.load();
    s_forwardedGet = s_forwardedSend.load();
}

// ---------------------------------------------------------------------------------------------------------------------
// The bandwidth display

static netProfileInfo_t s_outOfBandProfiles[2]; // 0x11255560 client, 0x129FE03C server
static int32_t s_profilingMode;                 // 0x11A761F8: 0 off, 1 client, 2 server

bool NetProf_IsEnabled()
{
    return s_profilingMode != 0;
}

netProfileInfo_t *NetProf_OutOfBand(netsrc_t sock)
{
    return &s_outOfBandProfiles[sock == NS_SERVER];
}

// jb_mp_s: 0x103F2B20
void NetProf_PrepProfiling(netProfileInfo_t *prof)
{
    if (net_profile.Int())
    {
        if (s_profilingMode)
            return;
        s_profilingMode = atoi(net_host.dvarString("sv_running")) && net_profile.Int() == 2 ? 2 : 1;
        Net_Printf(NET_CHANNEL_SYSTEM, "Net Profiling turned on: %s\n", s_profilingMode == 2 ? "Server" : "Client");
        *prof = {};
    }
    else if (s_profilingMode)
    {
        s_profilingMode = 0;
        Net_Printf(NET_CHANNEL_SYSTEM, "Net Profiling turned off\n");
        *prof = {};
    }
}

// jb_mp_s: 0x103F2410
void NetProf_AddPacket(netProfileStream_t *stream, int32_t size, bool fragment)
{
    stream->iCurrPacket = (stream->iCurrPacket + 1) % static_cast<int32_t>(std::size(stream->packets));
    stream->packets[stream->iCurrPacket] = {net_host.milliseconds(), size, fragment};
}

// Fills in the numbers the display shows. Not compared with the DLL: CoD4's NetProf_UpdateStatistics.
void NetProf_UpdateStatistics(netProfileStream_t *stream)
{
    const int32_t now = net_host.milliseconds();
    if (now - stream->iLastBPSCalcTime < 100)
        return;
    stream->iLastBPSCalcTime = now;
    stream->iBytesPerSecond = 0;
    stream->iCountedPackets = 0;
    stream->iCountedFragments = 0;
    stream->iLargestPacket = 0;
    stream->iSmallestPacket = 0;
    for (const netProfilePacket_t &packet : stream->packets)
    {
        if (!packet.iTime || now - packet.iTime > 1000)
            continue;
        stream->iBytesPerSecond += packet.iSize;
        ++stream->iCountedPackets;
        stream->iCountedFragments += packet.bFragment != 0;
        if (packet.iSize > stream->iLargestPacket)
            stream->iLargestPacket = packet.iSize;
        if (!stream->iSmallestPacket || packet.iSize < stream->iSmallestPacket)
            stream->iSmallestPacket = packet.iSize;
    }
    stream->iFragmentPercentage =
        stream->iCountedPackets ? 100 * stream->iCountedFragments / stream->iCountedPackets : 0;
}

static void ProfileSent(netchan_t *chan, int32_t size, bool fragment)
{
    if (!s_profilingMode)
        return;
    NetProf_AddPacket(&chan->prof.send, size, fragment);
    if (net_showprofile.Int() & 2)
        Net_Printf(NET_CHANNEL_SYSTEM, "[%s] send%s: %i\n", SocketName(chan->sock), fragment ? " fragment" : "", size);
}

static void ProfileOutOfBand(netsrc_t sock, int32_t size)
{
    if (!net_profile.Int())
        return;
    netProfileInfo_t *prof = NetProf_OutOfBand(sock);
    NetProf_PrepProfiling(prof);
    NetProf_AddPacket(&prof->send, size, false);
}

// ---------------------------------------------------------------------------------------------------------------------
// Sending

bool NET_IsOutOfBand(const msg_t &msg)
{
    return msg.cursize >= 4 && !memcmp(msg.data, "\xFF\xFF\xFF\xFF", 4);
}

// jb_mp_s: 0x103F3280
bool NET_SendPacket(netsrc_t sock, std::span<const uint8_t> data, const netadr_t &to)
{
    if (showpackets.Int() && data.size() >= 4 && !memcmp(data.data(), "\xFF\xFF\xFF\xFF", 4))
    {
        Net_Printf(NET_CHANNEL_SYSTEM, "[%s] send packet %4i\n", SocketName(sock), static_cast<int32_t>(data.size()));
    }
    if (to.type == NA_LOOPBACK)
    {
        NET_SendLoopPacket(sock, data, to);
        return true;
    }
    if (to.type == NA_BOT || to.type == NA_BAD)
        return false;
    return s_transport.send && s_transport.send(to, data);
}

// SUQOS: DEVIATION - the DLL builds these in one static buffer of 128 KB. No packet can be longer than a datagram,
// so this one is of that size and on the stack.
constexpr size_t MAX_OUT_OF_BAND = MAX_OUT_OF_BAND_DATAGRAM - 2;
static_assert(MAX_OUT_OF_BAND > BIG_INFO_STRING);

struct OutOfBandPacket
{
    uint8_t data[MAX_OUT_OF_BAND] = {0xFF, 0xFF, 0xFF, 0xFF};
    size_t size = 4;

    bool Add(const void *bytes, size_t length)
    {
        if (length > sizeof(data) - size)
        {
            Net_DPrintf(NET_CHANNEL_SYSTEM, "OOB Packet is %i bytes - too large to send\n",
                static_cast<int32_t>(length));
            return false;
        }
        memcpy(data + size, bytes, length);
        size += length;
        return true;
    }
    std::span<const uint8_t> Bytes() const { return {data, size}; }
};

// jb_mp_s: 0x103F3620
bool NET_OutOfBandPrint(netsrc_t sock, const netadr_t &to, const char *text)
{
    if (ShowPackets(to))
        Net_DPrintf(NET_CHANNEL_SYSTEM, "OOB Print->%s: %s\n", NET_AdrToString(to), text);
    OutOfBandPacket packet;
    if (!packet.Add(text, strlen(text)))
        return false;
    const bool sent = NET_SendPacket(sock, packet.Bytes(), to);
    ProfileOutOfBand(sock, static_cast<int32_t>(packet.size));
    return sent;
}

// jb_mp_s: 0x103F34F0
bool NET_OutOfBandData(netsrc_t sock, const netadr_t &to, std::span<const uint8_t> data)
{
    if (ShowPackets(to))
    {
        Net_DPrintf(NET_CHANNEL_SYSTEM, "OOB Data->%s: %i bytes\n", NET_AdrToString(to),
            static_cast<int32_t>(data.size() + 4));
    }
    OutOfBandPacket packet;
    if (!packet.Add(data.data(), data.size()))
        return false;
    const bool sent = NET_SendPacket(sock, packet.Bytes(), to);
    ProfileOutOfBand(sock, static_cast<int32_t>(packet.size));
    return sent;
}

// jb_mp_s: 0x103F31A0, 0x103F3090
bool NET_OutOfBandVoiceData(netsrc_t sock, const netadr_t &to, std::span<const uint8_t> data)
{
    OutOfBandPacket packet;
    if (!packet.Add(data.data(), data.size()))
        return false;
    if (ShowPackets(to))
        Net_Printf(NET_CHANNEL_SYSTEM, "[%s] send voice packet %4i\n", SocketName(sock),
            static_cast<int32_t>(packet.size));

    bool sent;
    if (to.type == NA_LOOPBACK)
    {
        NET_SendLoopPacket(sock, packet.Bytes(), to);
        sent = true;
    }
    else if (to.type == NA_BOT || to.type == NA_BAD)
        sent = false;
    else
        sent = s_transport.sendVoice && s_transport.sendVoice(to, packet.Bytes());
    ProfileOutOfBand(sock, static_cast<int32_t>(packet.size));
    return sent;
}

// ---------------------------------------------------------------------------------------------------------------------
// The netchan

// jb_mp_s: 0x103F3000
void Netchan_Setup(netsrc_t sock, netchan_t *chan, const netadr_t &adr, uint8_t *outgoingBuffer,
    int32_t outgoingBufferSize, uint8_t *incomingBuffer, int32_t incomingBufferSize)
{
    *chan = {};
    chan->sock = sock;
    chan->remoteAddress = adr;
    chan->incomingSequence = 0;
    chan->outgoingSequence = 1;
    chan->unsentBuffer = outgoingBuffer;
    chan->unsentBufferSize = outgoingBufferSize;
    chan->fragmentBuffer = incomingBuffer;
    chan->fragmentBufferSize = incomingBufferSize;
    NetProf_PrepProfiling(&chan->prof);
}

// jb_mp_s: 0x103F3360
bool Netchan_TransmitNextFragment(netchan_t *chan)
{
    NetProf_PrepProfiling(&chan->prof);

    int32_t length = chan->unsentLength - chan->unsentFragmentStart;
    if (length > FRAGMENT_SIZE)
        length = FRAGMENT_SIZE;

    uint8_t data[MAX_PACKETLEN];
    msg_t msg;
    MSG_Init(&msg, data, sizeof(data));
    MSG_WriteLong(&msg, static_cast<int32_t>(chan->outgoingSequence | FRAGMENT_BIT));
    MSG_WriteLong(&msg, chan->unsentFragmentStart);
    MSG_WriteShort(&msg, length);
    MSG_WriteData(&msg, chan->unsentBuffer + chan->unsentFragmentStart, length);
    const bool sent = NET_SendPacket(chan->sock, {data, static_cast<size_t>(msg.cursize)}, chan->remoteAddress);
    ProfileSent(chan, msg.cursize, true);
    if (ShowPackets(chan->remoteAddress))
    {
        Net_Printf(NET_CHANNEL_SYSTEM, "[%s] send %4i : s=%i fragment=%i,%i\n", SocketName(chan->sock), msg.cursize,
            chan->outgoingSequence, chan->unsentFragmentStart, length);
    }

    chan->unsentFragmentStart += length;
    // The end of a message is a fragment that is not full. It can be empty.
    if (chan->unsentFragmentStart == chan->unsentLength && length != FRAGMENT_SIZE)
    {
        ++chan->outgoingSequence;
        chan->unsentFragments = 0;
    }
    return sent;
}

// jb_mp_s: 0x103F37D0
bool Netchan_Transmit(netchan_t *chan, std::span<const uint8_t> data)
{
    const int32_t length = static_cast<int32_t>(data.size());
    if (length > MAX_MSGLEN || length > chan->unsentBufferSize)
        Net_Error(NET_ERR_DROP, "\025Netchan_Transmit: length = %i", length);
    chan->unsentFragmentStart = 0;

    if (length >= FRAGMENT_SIZE)
    {
        chan->unsentFragments = 1;
        chan->unsentLength = length;
        memcpy(chan->unsentBuffer, data.data(), length);
        Netchan_TransmitNextFragment(chan);
        return true;
    }

    NetProf_PrepProfiling(&chan->prof);
    uint8_t packet[MAX_PACKETLEN];
    msg_t msg;
    MSG_Init(&msg, packet, sizeof(packet));
    MSG_WriteLong(&msg, chan->outgoingSequence);
    ++chan->outgoingSequence;
    MSG_WriteData(&msg, data.data(), length);
    const bool sent = NET_SendPacket(chan->sock, {packet, static_cast<size_t>(msg.cursize)}, chan->remoteAddress);
    ProfileSent(chan, msg.cursize, false);
    if (ShowPackets(chan->remoteAddress))
    {
        Net_Printf(NET_CHANNEL_SYSTEM, "[%s] send->%s (%4i bytes) : s=%i ack=%i\n", SocketName(chan->sock),
            NET_AdrToString(chan->remoteAddress), msg.cursize, chan->outgoingSequence - 1, chan->incomingSequence);
    }
    return sent;
}

// jb_mp_s: 0x103F2C80
bool Netchan_Process(netchan_t *chan, msg_t *msg)
{
    NetProf_PrepProfiling(&chan->prof);

    MSG_BeginReading(msg);
    int32_t sequence = MSG_ReadLong(msg);
    const bool fragment = sequence < 0;
    int32_t fragmentStart = 0;
    int32_t fragmentLength = 0;
    if (fragment)
    {
        sequence &= 0x7FFFFFFF;
        fragmentStart = MSG_ReadLong(msg);
        fragmentLength = MSG_ReadShort(msg);
    }
    if (s_profilingMode)
    {
        NetProf_AddPacket(&chan->prof.recieve, msg->cursize, fragment);
        if (net_showprofile.Int() & 2)
        {
            Net_Printf(NET_CHANNEL_SYSTEM, "[%s] recieve%s: %i\n", SocketName(chan->sock), fragment ? " fragment" : "",
                msg->cursize);
        }
    }

    if (ShowPackets(chan->remoteAddress))
    {
        if (fragment)
        {
            Net_Printf(NET_CHANNEL_SYSTEM, "[%s] recv %4i : s=%i fragment=%i,%i\n", SocketName(chan->sock),
                msg->cursize, sequence, fragmentStart, fragmentLength);
        }
        else
        {
            Net_Printf(NET_CHANNEL_SYSTEM, "[%s] recv %4i : s=%i\n", SocketName(chan->sock), msg->cursize, sequence);
        }
    }

    // Old packets and copies.
    if (sequence <= chan->incomingSequence)
    {
        if (ShowDrops(chan->remoteAddress))
        {
            Net_Printf(NET_CHANNEL_SYSTEM, "[%s] %s: Out of order packet %i at %i\n", SocketName(chan->sock),
                NET_AdrToString(chan->remoteAddress), sequence, chan->incomingSequence);
        }
        return false;
    }

    chan->dropped = sequence - chan->incomingSequence - 1;
    if (chan->dropped > 0 && ShowDrops(chan->remoteAddress))
    {
        Net_Printf(NET_CHANNEL_SYSTEM, "[%s] %s: Dropped %i packets at %i\n", SocketName(chan->sock),
            NET_AdrToString(chan->remoteAddress), chan->dropped, sequence);
    }

    if (!fragment)
    {
        chan->incomingSequence = sequence;
        return true;
    }

    if (sequence != chan->fragmentSequence)
    {
        chan->fragmentSequence = sequence;
        chan->fragmentLength = 0;
    }
    // One that is missing loses the message.
    if (fragmentStart != chan->fragmentLength)
    {
        if (ShowDrops(chan->remoteAddress))
        {
            Net_Printf(NET_CHANNEL_SYSTEM, "%s:Dropped a message fragment\n",
                NET_AdrToString(chan->remoteAddress));
        }
        return false;
    }
    if (fragmentLength < 0 || msg->readcount + fragmentLength > msg->cursize
        || chan->fragmentLength + fragmentLength > chan->fragmentBufferSize)
    {
        if (ShowDrops(chan->remoteAddress))
            Net_Printf(NET_CHANNEL_SYSTEM, "%s:illegal fragment length\n", NET_AdrToString(chan->remoteAddress));
        return false;
    }

    memcpy(chan->fragmentBuffer + chan->fragmentLength, msg->data + msg->readcount, fragmentLength);
    chan->fragmentLength += fragmentLength;
    if (fragmentLength == FRAGMENT_SIZE)
        return false;

    // SUQOS: DEVIATION - the DLL compares without the 4 bytes of the sequence and can write behind the buffer.
    if (chan->fragmentLength + 4 > msg->maxsize)
    {
        Net_Printf(NET_CHANNEL_SYSTEM, "%s:fragmentLength %i > msg->maxsize\n", NET_AdrToString(chan->remoteAddress),
            chan->fragmentLength);
        return false;
    }

    // The whole message, as if it had come in one packet.
    memcpy(msg->data, &sequence, 4);
    memcpy(msg->data + 4, chan->fragmentBuffer, chan->fragmentLength);
    msg->cursize = chan->fragmentLength + 4;
    chan->fragmentLength = 0;
    MSG_BeginReading(msg);
    MSG_ReadLong(msg);
    chan->incomingSequence = sequence;
    return true;
}

} // namespace qos
