#pragma once

namespace qos
{

void CL_InitOverlay(); // the dvars; after the configs were read
// cg_drawFPS, and the Client mod's lines over the picture. Once a frame, over everything but the console.
void CL_DrawOverlay();

} // namespace qos
