#pragma once

#include <cstdint>

namespace qos
{

// Gives the loose objects of the maps what they ask of the program.
void DynEnt_ConnectHooks(); // before the first map
// By the script string of its targetname; ENTITYNUM_NONE when there is none. The client's bgs_t::findEntityByTargetname too.
int32_t CG_FindEntityByTargetname(int32_t localClientNum, uint32_t targetname);

} // namespace qos
