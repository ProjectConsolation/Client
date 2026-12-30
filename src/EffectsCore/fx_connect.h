#pragma once

namespace qos
{

// Connects the effects with the rest of the program.
void FX_ConnectHooks();    // dvars, traces, bones, sounds. After the raw files, before the first map
void FX_ConnectRenderer(); // where they are drawn

} // namespace qos
