#pragma once

#include <windows.h>

namespace qos
{

// The window's messages, and whether the program goes on.
void Win_SetInstance(HINSTANCE instance);
HINSTANCE Win_GetInstance();
void Win_RegisterClass();
LRESULT CALLBACK Win_WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
void Win_PumpMessages();
bool Win_IsActive(); // the window is the one in front
void Win_Quit();     // after this frame
bool Win_HasQuit();

} // namespace qos
