#include "net_session.h"

#include "net_chan.h"

#include <cstdio>
#include <cstring>
#include <random>

namespace qos
{

static NetIdentity s_identity;
static NetSessionInfo s_session;
static uint64_t s_nonce;
static bool s_hasSession;

uint32_t Net_Random()
{
    static thread_local std::random_device device;
    return device();
}

void Net_SetIdentity(const NetIdentity &identity)
{
    s_identity = identity;
}

const NetIdentity &Net_GetIdentity()
{
    return s_identity;
}

bool NET_IsSameMachine(const NetXnAddr &a, const NetXnAddr &b)
{
    return !memcmp(a.machineId, b.machineId, sizeof(a.machineId)) && a.xuid == b.xuid;
}

netadr_t NET_XnAddrToAdr(const NetXnAddr &address)
{
    static constexpr uint8_t none[4] = {};
    netadr_t adr = {};
    adr.type = NA_IP;
    memcpy(adr.ip, memcmp(address.ipOnline, none, sizeof(none)) ? address.ipOnline : address.ip, sizeof(adr.ip));
    adr.port = address.portOnline ? address.portOnline : NET_SwapPort(NET_GAME_PORT);
    if (!memcmp(adr.ip, none, sizeof(none)))
        adr.type = NA_BAD;
    return adr;
}

// jb_mp_s: 0x103F21F0
void NET_XnAddrToString(const NetXnAddr &address, char (&text)[73])
{
    uint32_t words[9];
    memcpy(words, &address, sizeof(words));
    for (int32_t i = 0; i < 9; ++i)
        Net_Sprintf(text + 8 * i, 9, "%08x", words[i]);
}

// jb_mp_s: 0x103F21B0
bool NET_StringToXnAddr(const char *text, NetXnAddr *address)
{
    uint32_t words[9] = {};
    const int32_t count = sscanf_s(text, "%8x%8x%8x%8x%8x%8x%8x%8x%8x", &words[0], &words[1], &words[2], &words[3],
        &words[4], &words[5], &words[6], &words[7], &words[8]);
    memcpy(address, words, sizeof(words));
    return count == 9;
}

void Net_StartSession()
{
    uint32_t random[8];
    for (uint32_t &value : random)
        value = Net_Random();
    memcpy(&s_session.id, &random[0], sizeof(s_session.id));
    s_session.id.bytes[0] &= 0x1F; // the kind of a system link session
    memcpy(&s_session.key, &random[2], sizeof(s_session.key));
    memcpy(&s_nonce, &random[6], sizeof(s_nonce));
    s_session.host = s_identity.address;
    s_hasSession = true;
}

void Net_EndSession()
{
    s_session = {};
    s_nonce = 0;
    s_hasSession = false;
}

bool Net_HasSession()
{
    return s_hasSession;
}

const NetSessionInfo &Net_GetSession()
{
    return s_session;
}

uint64_t Net_GetSessionNonce()
{
    return s_nonce;
}

} // namespace qos
