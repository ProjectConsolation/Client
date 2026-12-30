#pragma once

namespace qos
{

struct GfxHost;

// Gives the movies and the videos what they ask of the program, and the renderer their part.
void SF_ConnectHost(GfxHost *gfxHost); // before R_SetHost

} // namespace qos
