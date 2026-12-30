#pragma once

namespace qos
{

// The files and animation trees of the script engine (src/script/scr_host.h). The game adds its functions and fields.
void Scr_ConnectHost();
// Zones and scripts get one table of strings. Before the first zone.
void Scr_ShareStrings();

} // namespace qos
