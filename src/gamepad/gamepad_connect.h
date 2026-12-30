#pragma once

// The gamepad of the Client mod. gpad_enabled turns it off.

#include <cstdint>

namespace qos
{

struct usercmd_t;

void Gamepad_Init(); // after the configs were read and the menus loaded
void Gamepad_Shutdown();
void Gamepad_Frame(); // before the commands of the frame run
void Gamepad_ApplyMove(usercmd_t *cmd, float *viewAngles, float seconds);
bool Gamepad_IsInUse(); // the player holds the gamepad and not the mouse
void Gamepad_NoteOtherInput(); // a key or the mouse
// The keys that a text shows belong to what the player uses. A gamepad has other commands for some actions.
bool Gamepad_ShowsKey(int32_t key);
const char *Gamepad_CommandFor(const char *command);
const char *Gamepad_KeyText(int32_t key); // the picture of a button; null for other keys

} // namespace qos
