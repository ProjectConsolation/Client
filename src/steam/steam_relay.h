#pragma once

// Carries the packets of the game between the members of a Steam lobby. steam_transport.cpp of the Client mod; the format is its.

#include "steam_api.h"

namespace qos::steam
{

void Relay_Start(); // the network code can use it from then on
void Relay_Stop();
// Once a frame. Only the host and a member talk to each other. Without a lobby nobody is let in.
void Relay_SetLobby(SteamId lobby, SteamId host, const std::vector<SteamId> &members);
bool Relay_IsMember(SteamId player);
std::string Relay_GetAddress(SteamId player, uint16_t port); // for connectIP; "" when he is no member
std::string Relay_GetOwnIdentity();                          // for the lobby: 72 hex digits
void Relay_PrintStatus();

} // namespace qos::steam
