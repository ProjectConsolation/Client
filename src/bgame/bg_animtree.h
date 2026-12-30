#pragma once

namespace qos
{

// Builds the animation tree of the players from animtrees/multiplayer.atr. Client and server each get their own, and
// both numbers its animations the same way.
void BG_ConnectPlayerAnims(); // before the first map

} // namespace qos
