#pragma once

// The UDP sockets (xenon_net.cpp of the DLL, without XNet).

#include "net_chan.h"
#include "net_session.h"

#include <vector>

namespace qos
{

// Registers net_ip and net_port, opens both sockets and makes them the transport. false: no port was free.
bool NET_Init();
void NET_Shutdown();
void NET_Config(bool enable); // opens or closes the sockets
void NET_Restart_f(const NetArgs &args);
uint16_t NET_GamePort(); // the port the game socket has, 0 when it is closed

// The XNADDR that the packets of this address bring. false: none came yet.
bool NET_GetPeerXnAddr(const netadr_t &adr, NetXnAddr *address);
void NET_SetPeerSession(const netadr_t &adr, const NetSessionId &session); // goes with all that is sent to it

// Peers that are not reached by their address: datagrams to 240.0.0.<peer> go through the relay (Steam). The addresses of that
// net belong to nobody.
constexpr uint8_t NET_RELAY_NET = 240;
struct NetRelay
{
    bool (*send)(uint8_t peer, uint16_t port, std::span<const uint8_t> datagram) = nullptr; // the port of the peer
    bool (*receive)(uint8_t *peer, uint16_t *port, std::vector<uint8_t> *datagram) = nullptr;
};
void NET_SetRelay(const NetRelay &relay);

} // namespace qos
