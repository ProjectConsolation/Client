#pragma once

#include <windows.h>
#include <cstdint>

namespace qos
{

struct InputEvent
{
    enum class Kind : uint8_t { Key, MouseMove };
    Kind kind;
    int32_t key;
    bool down;
    int32_t x, y; // in the window
    int32_t time; // of the message
};

// From the window procedure. True when the message was one of input.
bool Input_WindowMessage(HWND window, uint32_t message, uint64_t wParam, int64_t lParam);
bool Input_Next(InputEvent *event); // oldest first
void Input_Clear();
// The movement of the mouse itself, without the speed and acceleration that Windows adds.
void Input_UseRawMouse(HWND window, bool use);
void Input_TakeRawMouse(int32_t *dx, int32_t *dy); // since the last call

} // namespace qos
