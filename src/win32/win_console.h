#pragma once

// SUQOS: DEVIATION - a console window of its own beside the game, after console.cpp of the Client mod: what the server
// and the game print, and a line for commands. Off until win_console is 1.

#include <cstdint>

namespace qos
{

void Win_OpenConsole(); // shows what was printed before, too
void Win_ConsoleFrame(); // takes what was typed
// Takes a line from any thread, also before the window is there. severity as in Console_AddText
void Win_ConsoleAddText(int32_t severity, const char *text);

} // namespace qos
