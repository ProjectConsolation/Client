#pragma once

namespace qos
{

struct BGDvar;

void BG_RegisterEngineDvar(BGDvar *dvar); // and keeps its value up to date
// Gives the shared game code (movement, weapons) its dvars and what it asks of the program.
void BG_ConnectHooks(); // after the raw files, before the first map
// Expands pm_movement_mode when it changed. Once a frame.
void BG_UpdateMovementMode(bool isRemoteClient);

} // namespace qos
