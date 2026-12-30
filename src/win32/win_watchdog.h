#pragma once

#include <cstdint>

namespace qos
{

// For test runs (-watchdog <seconds>): when no frame ends for that long, the stacks of all threads go to
// SUQOS_error.txt and the program ends.
void Watchdog_Start(int32_t seconds);
void Watchdog_FrameDone();

} // namespace qos
