#pragma once

// Who a game is on the network: what XNADDR, XSESSION_INFO and the XUID were for the DLL. docs/CONNECTION.md.

#include "net_host.h"

namespace qos
{

struct netadr_t;

// These go over the wire as they are. The XUID is not at a multiple of 8 in a NetSessionInfo.
#pragma pack(push, 1)

// XNADDR. The packets and configstrings have it as 72 hex digits, nine dwords.
struct NetXnAddr
{
    uint8_t ip[4];         // on the local network
    uint8_t ipOnline[4];   // seen from outside; 0 when it is not known
    uint16_t portOnline;   // of the game socket, network order
    uint8_t machineId[6];  // XNet: the ethernet address. SUQOS: random, made once
    uint64_t xuid;         // XNet: 20 bytes about the console
    uint8_t unused[12];
};
static_assert(sizeof(NetXnAddr) == 36);

struct NetSessionId // XNKID
{
    uint8_t bytes[8];
};

struct NetSessionKey // XNKEY
{
    uint8_t bytes[16];
};

// XSESSION_INFO
struct NetSessionInfo
{
    NetSessionId id;
    NetXnAddr host;
    NetSessionKey key;
};
static_assert(sizeof(NetSessionInfo) == 60);
static_assert(offsetof(NetXnAddr, xuid) == 16);
#pragma pack(pop)

struct NetIdentity
{
    uint64_t xuid;
    NetXnAddr address;
    int32_t natType; // 1 open, 2 moderate, 3 strict
    char name[32];   // of the signed-in player
    char clanAbbrev[5];
};

// Set once at the start and when the game socket opens.
void Net_SetIdentity(const NetIdentity &identity);
const NetIdentity &Net_GetIdentity();
// Two addresses name the same machine when all but the IP parts agree: the shim of the Client mod does the same.
bool NET_IsSameMachine(const NetXnAddr &a, const NetXnAddr &b);
netadr_t NET_XnAddrToAdr(const NetXnAddr &address); // the online IP when there is one
void NET_XnAddrToString(const NetXnAddr &address, char (&text)[73]);
bool NET_StringToXnAddr(const char *text, NetXnAddr *address);

// The session this program hosts. A new one has a new random id, key and nonce.
void Net_StartSession();
void Net_EndSession();
bool Net_HasSession();
const NetSessionInfo &Net_GetSession();
uint64_t Net_GetSessionNonce();
uint32_t Net_Random(); // for ids and challenges, from the system's generator

} // namespace qos
