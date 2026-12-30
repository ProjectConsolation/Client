#pragma once

// The party and the lobby of "Play online". partyhost.cpp, partycommon.cpp and partyui.cpp of the DLL.
// SUQOS: DEVIATION - Xbox LIVE is gone, so there are no other members: the player is always the host, and a private match is a
// match on this computer.

#include <cstdint>
#include <string>
#include <vector>

namespace qos
{

bool Party_InLobby();        // 0x111F3B4C
bool Party_InPrivateParty(); // 0x111D10BC
std::vector<std::string> Party_GetMembers(bool isLobby); // names; empty when there is no such party
void Party_SetStateChanged(); // the dvars of the lobby are set again: map, game type, number of players
void Party_AddCommands();
void Party_ShowError(const char *text); // on the screen of the online menu

// What a service with other players takes over. Each may be null; true: it did it.
struct PartyService
{
    bool (*findMatch)(); // with the chosen playlist
    void (*cancelFindMatch)();
    bool (*startMatch)(); // of the lobby
};
void Party_SetService(const PartyService &service);

} // namespace qos
