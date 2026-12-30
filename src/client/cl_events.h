#pragma once

#include <cstdint>

namespace qos
{

// Gives the keys and the mouse to the menus or to the player.
void CL_InitMouse(); // m_rawInput; after the configs were read
// A key, from the keyboard, the mouse or a gamepad: to the menus or to its command. time is that of the event.
void CL_KeyEvent(int32_t key, bool down, int32_t time);
void CL_UpdateMouse(); // what the mouse has moved goes to the player
void CL_HandleInput(); // once a frame, after the window's messages

} // namespace qos
