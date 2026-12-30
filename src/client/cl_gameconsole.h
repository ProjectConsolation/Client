#pragma once

// SUQOS: DEVIATION - the console in the window, after game_console.cpp of the Client mod. The stock game has none.
// The key left of 1 opens it, Shift+Tab hides and shows what was printed.

#include <cstdint>

namespace qos
{

struct InputEvent;

void Console_Init(); // the command toggleconsole and the dvars; after the configs were read
// Takes a line from any thread. severity: 0 normal, 2 a warning, 3 an error
void Console_AddText(int32_t severity, const char *text);
bool Console_IsOpen();
void Console_LostFocus(); // the end of a pressed key was not seen
bool Console_HandleInput(const InputEvent &event); // true: nobody else gets it
void Console_Draw(); // over everything else

} // namespace qos
