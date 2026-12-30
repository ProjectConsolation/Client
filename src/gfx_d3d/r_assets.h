#pragma once

namespace qos
{

// What Direct3D made for an asset goes when its zone does.
void R_ConnectAssets();
void R_DisconnectAssets(); // after R_Shutdown, before the last zones go
void R_UnbindAssets();     // before zones go

} // namespace qos
