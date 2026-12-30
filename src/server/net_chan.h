#pragma once

// Addresses, the loopback, out of band packets and the netchan: sequenced messages cut into fragments.
// Wire format: docs/NET_PROTOCOL.md. netchan_t, netadr_t and msg_t are in msg_netfields.h.
// net_udp.cpp is the transport for real sockets.

#include "net_host.h"
#include "qcommon/msg_netfields.h"

#include <span>

namespace qos
{

constexpr uint16_t NET_GAME_PORT = 1000;       // net_port, and where every packet of the DLL goes to
constexpr uint16_t NET_BROADCAST_PORT = 1001;  // net_port + 1, for broadcasts
constexpr int32_t NET_LOOPBACK_PACKETS = 16;
constexpr size_t MAX_OUT_OF_BAND_DATAGRAM = 8192 + 128; // the longest is a statusResponse
constexpr int32_t NET_LOOPBACK_PACKET_SIZE = MAX_PACKETLEN;

// Carries whole datagrams. Only called for addresses of the types NA_BROADCAST and NA_IP.
struct NetTransport
{
    // data is without the size word in front (net_udp.cpp adds it). false: the packet could not be sent.
    bool (*send)(const netadr_t &to, std::span<const uint8_t> data) = nullptr;
    // The same for voice, which goes in the part of the packet that is not encrypted on XNet.
    bool (*sendVoice)(const netadr_t &to, std::span<const uint8_t> data) = nullptr;
    // One waiting packet into msg (cursize is set). false: nothing is waiting.
    bool (*receive)(netadr_t *from, msg_t *msg) = nullptr;
};
void NET_SetTransport(const NetTransport &transport); // without one there is only the loopback
bool Sys_GetPacket(netadr_t *from, msg_t *msg);

// ---- addresses ----

bool NET_CompareAdr(const netadr_t &a, const netadr_t &b);     // with the port
bool NET_CompareBaseAdr(const netadr_t &a, const netadr_t &b); // an IP without its port
bool NET_IsLocalAddress(const netadr_t &adr);                  // the loopback or a test client
bool Sys_IsLANAddress(const netadr_t &adr);
const char *NET_AdrToString(const netadr_t &adr); // valid until 4 more calls
// "localhost" or "1.2.3.4:port". The port is NET_GAME_PORT when there is none.
bool NET_StringToAdr(const char *text, netadr_t *adr);
constexpr netadr_t NET_LoopbackAdr(int32_t localClientNum = 0)
{
    return {NA_LOOPBACK, {}, static_cast<uint16_t>(localClientNum)};
}
uint16_t NET_SwapPort(uint16_t port); // host to network order and back

// ---- the loopback ----

void NET_SendLoopPacket(netsrc_t from, std::span<const uint8_t> data, const netadr_t &to);
bool NET_GetLoopPacket(netsrc_t to, netadr_t *from, msg_t *msg);

// The server reads the socket while it runs. An out of band packet that is no server command goes to the client
// of the same program through this queue.
void NET_ForwardToClient(const netadr_t &from, const msg_t &msg);
bool NET_GetForwardedPacket(netadr_t *from, msg_t *msg);
void NET_ClearLocalPackets(); // the loopback and the queue

// ---- sending ----

bool NET_SendPacket(netsrc_t sock, std::span<const uint8_t> data, const netadr_t &to);
// A line of text without its 0.
bool NET_OutOfBandPrint(netsrc_t sock, const netadr_t &to, const char *text);
bool NET_OutOfBandData(netsrc_t sock, const netadr_t &to, std::span<const uint8_t> data);
bool NET_OutOfBandVoiceData(netsrc_t sock, const netadr_t &to, std::span<const uint8_t> data);
bool NET_IsOutOfBand(const msg_t &msg);

// ---- the netchan ----

void Netchan_Init();
void Netchan_Setup(netsrc_t sock, netchan_t *chan, const netadr_t &adr, uint8_t *outgoingBuffer,
    int32_t outgoingBufferSize, uint8_t *incomingBuffer, int32_t incomingBufferSize);
// Sends a message, or the first fragment of a long one. The rest goes with Netchan_TransmitNextFragment as long as
// unsentFragments is set. No other message may be sent before that.
bool Netchan_Transmit(netchan_t *chan, std::span<const uint8_t> data);
bool Netchan_TransmitNextFragment(netchan_t *chan);
// Reads the header. true: msg has a whole message and is behind its header. The sequence is
// chan->incomingSequence.
bool Netchan_Process(netchan_t *chan, msg_t *msg);

// ---- the bandwidth display (net_profile) ----

void NetProf_PrepProfiling(netProfileInfo_t *prof);
void NetProf_AddPacket(netProfileStream_t *stream, int32_t size, bool fragment);
void NetProf_UpdateStatistics(netProfileStream_t *stream);
bool NetProf_IsEnabled();
netProfileInfo_t *NetProf_OutOfBand(netsrc_t sock); // packets that belong to no netchan

} // namespace qos
