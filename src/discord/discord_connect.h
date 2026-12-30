#pragma once

// Discord of the Client mod: what the player does is shown in his Discord profile, and the menu opens the server of
// the project. cl_discordRichPresence turns the first off.

namespace qos
{

void Discord_Init(); // after the configs were read
void Discord_Shutdown();
void Discord_Frame();

} // namespace qos
