#pragma once

struct HINSTANCE__;

namespace qos
{

// Runs the game until it ends. Returns the exit code.
int Com_Main(HINSTANCE__ *instance, char *commandLine);

} // namespace qos
