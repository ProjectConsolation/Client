#pragma once

#include <cstdint>

namespace qos
{

void SCR_SetupViewport(); // after R_Init
// All of a frame's picture: the game, the videos and the menus. Between it and the swap is CL_EndGameFrame.
void SCR_DrawScreen(int32_t time);
// The loading picture, while this thread is busy with a map. Between frames only.
void SCR_UpdateScreen();
// The sound of a frame. With a view of the game it comes after the view is built, which has started the looping sounds
// that go on; else before the menus are drawn.
void CL_UpdateSound();

} // namespace qos
