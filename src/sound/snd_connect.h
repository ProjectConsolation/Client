#pragma once

namespace qos
{

// Gives the sound its dvars and what it asks of the program.
void SND_ConnectHost();  // before SND_Init
void SND_UpdateDvars();  // once a frame

} // namespace qos
