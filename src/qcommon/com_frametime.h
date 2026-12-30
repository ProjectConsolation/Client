#pragma once

// The time of a frame: com_maxfps, timescale and fixedtime. common.cpp of the original.

#include <cstdint>

namespace qos
{

// Waits until the frame may start. Returns its time in ms, before timescale. pump is called while it waits.
int32_t Com_WaitForFrame(void (*pump)());
void Com_WaitForFrameEnd(); // the last thing of a frame
int32_t Com_FrameTime(); // com_frameTime: when this frame began. It stands still until the next one.
int32_t Com_ModifyMsec(int32_t msec, bool serverRuns);
float Com_GetTimescale(); // of the last frame: what Com_ModifyMsec made of a ms

} // namespace qos
