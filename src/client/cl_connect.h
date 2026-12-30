#pragma once

namespace qos
{

// Gives the client what it asks of the program.
void CL_ConnectEngine();
void CL_StopGame();    // CL_ShutdownAll: everything that points into the old map
void CL_SetIdentity(); // who this player is for other games. After NET_Init

} // namespace qos
