#pragma once

namespace qos
{

// Gives the renderer its dvars and what it asks of the program.
void R_ConnectHost(bool alwaysWindowed); // before R_InitOnce
void R_UpdateDvars();              // once a frame

} // namespace qos
