#include "steam_relay.h"

#include <qcommon/com_base.h>
#include <server/net_udp.h>

#include <algorithm>
#include <cstring>
#include <deque>

namespace qos::steam
{

#pragma pack(push, 1)
struct RelayFrame // in front of each datagram
{
    char magic[8];
    SteamId lobby;
    uint16_t sourcePort;
    uint16_t destinationPort;
    uint32_t size;
};
#pragma pack(pop)
static_assert(sizeof(RelayFrame) == 24);
static constexpr char FRAME_MAGIC[8] = { 'C', 'S', 'L', 'P', '2', 'P', '0', '1' };
constexpr size_t MAX_RELAY_PAYLOAD = 65507;

struct RelayPeer
{
    SteamId id = 0;
    NetXnAddr identity{}; // from the data of the lobby, which only he can write
    bool hasIdentity = false;
};

static constexpr size_t MAX_RELAY_PEERS = 18;
static RelayPeer s_peers[MAX_RELAY_PEERS]; // a player keeps his place, which is his address, while the lobby lasts
static SteamId s_lobby, s_host;
static std::deque<RelayMessage> s_waiting;
static uint64_t s_sent, s_received, s_rejected, s_failed;

static RelayPeer *FindPeer(SteamId player)
{
    for (RelayPeer &peer : s_peers)
        if (player && peer.id == player)
            return &peer;
    return nullptr;
}

static bool CanTalkTo(SteamId player)
{
    return s_lobby && FindPeer(player) && (GetOwnId() == s_host || player == s_host);
}

static bool SendToPeer(uint8_t number, uint16_t port, std::span<const uint8_t> datagram)
{
    if (number < 1 || number > MAX_RELAY_PEERS || datagram.empty() || datagram.size() > MAX_RELAY_PAYLOAD)
        return false;
    const RelayPeer &peer = s_peers[number - 1];
    if (!CanTalkTo(peer.id))
        return false;
    RelayFrame frame{};
    memcpy(frame.magic, FRAME_MAGIC, sizeof(frame.magic));
    frame.lobby = s_lobby;
    frame.sourcePort = NET_GamePort();
    frame.destinationPort = port;
    frame.size = (uint32_t)datagram.size();
    std::vector<uint8_t> data(sizeof(frame) + datagram.size());
    memcpy(data.data(), &frame, sizeof(frame));
    memcpy(data.data() + sizeof(frame), datagram.data(), datagram.size());
    const bool isSent = SendRelay(peer.id, data);
    ++(isSent ? s_sent : s_failed);
    return true; // lost, like on the way
}

// The sender in the envelope of the packet must be who the lobby says he is.
static bool HasTrueSender(const RelayPeer &peer, std::span<const uint8_t> datagram)
{
    constexpr size_t senderOffset = 12;
    NetXnAddr sender;
    if (!peer.hasIdentity || datagram.size() < senderOffset + sizeof(sender) || memcmp(datagram.data(), "CSLNET01", 8))
        return false;
    memcpy(&sender, datagram.data() + senderOffset, sizeof(sender));
    return NET_IsSameMachine(sender, peer.identity);
}

static bool ReceiveFromPeer(uint8_t *number, uint16_t *port, std::vector<uint8_t> *datagram)
{
    if (s_waiting.empty())
        for (RelayMessage &message : ReceiveRelay())
            s_waiting.push_back(std::move(message));
    while (!s_waiting.empty())
    {
        const RelayMessage message = std::move(s_waiting.front());
        s_waiting.pop_front();
        const RelayPeer *const peer = FindPeer(message.from);
        RelayFrame frame;
        if (message.data.size() <= sizeof(frame) || !peer || !CanTalkTo(message.from))
        {
            ++s_rejected;
            continue;
        }
        memcpy(&frame, message.data.data(), sizeof(frame));
        const std::span<const uint8_t> payload = std::span(message.data).subspan(sizeof(frame));
        if (memcmp(frame.magic, FRAME_MAGIC, sizeof(frame.magic)) || frame.lobby != s_lobby || !frame.sourcePort
            || frame.destinationPort != NET_GamePort() || frame.size != payload.size() || !HasTrueSender(*peer, payload))
        {
            ++s_rejected;
            continue;
        }
        *number = (uint8_t)(peer - s_peers + 1);
        *port = frame.sourcePort;
        datagram->assign(payload.begin(), payload.end());
        ++s_received;
        return true;
    }
    return false;
}

void Relay_Start()
{
    NET_SetRelay({ SendToPeer, ReceiveFromPeer });
}

void Relay_Stop()
{
    Relay_SetLobby(0, 0, {});
    NET_SetRelay({});
}

void Relay_SetLobby(SteamId lobby, SteamId host, const std::vector<SteamId> &members)
{
    const bool isNew = lobby != s_lobby;
    s_lobby = lobby;
    s_host = host;
    for (RelayPeer &peer : s_peers)
    {
        if (peer.id && (isNew || std::find(members.begin(), members.end(), peer.id) == members.end()))
        {
            AcceptRelay(peer.id, false);
            peer = {};
        }
    }
    if (isNew)
        s_waiting.clear();
    for (const SteamId member : members)
    {
        if (member == GetOwnId())
            continue;
        RelayPeer *peer = FindPeer(member);
        if (!peer)
        {
            RelayPeer *const free = std::find_if(std::begin(s_peers), std::end(s_peers), [](const RelayPeer &other) { return !other.id; });
            if (free == std::end(s_peers))
                continue;
            peer = free;
            peer->id = member;
        }
        // Once it is known it stays: nobody becomes another during a match.
        if (!peer->hasIdentity)
        {
            const std::string text = GetLobbyMemberData(lobby, member, "csl_native_identity");
            uint8_t bytes[sizeof(NetXnAddr)];
            bool isValid = text.size() == 2 * sizeof(bytes);
            for (size_t i = 0; isValid && i < sizeof(bytes); ++i)
            {
                char *end;
                const std::string digits = text.substr(2 * i, 2);
                bytes[i] = (uint8_t)strtoul(digits.c_str(), &end, 16);
                isValid = !*end;
            }
            if (isValid)
            {
                memcpy(&peer->identity, bytes, sizeof(bytes));
                const bool isTaken = std::any_of(std::begin(s_peers), std::end(s_peers), [&](const RelayPeer &other) {
                    return &other != peer && other.hasIdentity && other.identity.xuid == peer->identity.xuid;
                });
                peer->hasIdentity = peer->identity.xuid && !isTaken && peer->identity.xuid != Net_GetIdentity().address.xuid;
            }
        }
    }
}

bool Relay_IsMember(SteamId player)
{
    return FindPeer(player) != nullptr;
}

std::string Relay_GetAddress(SteamId player, uint16_t port)
{
    const RelayPeer *const peer = FindPeer(player);
    return peer ? std::to_string(NET_RELAY_NET) + ".0.0." + std::to_string(peer - s_peers + 1) + ":" + std::to_string(port) : "";
}

std::string Relay_GetOwnIdentity()
{
    static constexpr char digits[] = "0123456789abcdef";
    const NetXnAddr &address = Net_GetIdentity().address;
    std::string text;
    for (size_t i = 0; i < sizeof(address); ++i)
    {
        const uint8_t byte = reinterpret_cast<const uint8_t *>(&address)[i];
        text += digits[byte >> 4];
        text += digits[byte & 15];
    }
    return text;
}

void Relay_PrintStatus()
{
    base::Print(0, "Steam transport: sent=%llu received=%llu rejected=%llu failed=%llu\n", s_sent, s_received, s_rejected, s_failed);
    for (const RelayPeer &peer : s_peers)
        if (peer.id)
            base::Print(0, "Steam transport: peer=%llu connected=%i known=%i\n", peer.id, IsRelayConnected(peer.id), peer.hasIdentity);
}

} // namespace qos::steam
