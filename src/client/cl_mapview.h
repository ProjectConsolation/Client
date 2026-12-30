#pragma once

#include <cstdint>

namespace qos
{

// -viewmap <map>, for test runs: a map without a server or a player, seen from one of its spawn points while the camera
// turns. Not a part of the game.
void CL_StartMapView(const char *map);
bool CL_IsMapViewActive();
void CL_DrawMapView(int32_t time);

} // namespace qos
