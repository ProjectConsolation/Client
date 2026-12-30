#pragma once

#include <string>

namespace qos
{

// The Steam lobbies, friends and server browser of the Client mod.
void Steam_Init(); // after the menus and the network; without steam_api64.dll only the commands are there
void Steam_Frame();
void Steam_Shutdown();
std::string Steam_ToSafeLabel(const std::string &text, size_t maxLength = 48); // without what a command or the console would read

} // namespace qos
