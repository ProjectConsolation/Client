#pragma once

#include <gamepad/support/types.h>
#include <gamepad/support/utility.h>

#include <gamepad/clock.h>
#include <gamepad/sample/sample.h>
#include <gamepad/device/id.h>
#include <gamepad/device/identity.h>

namespace qos::gamepad
{
// One ordered, timestamped unit of input in the pipeline.
//
// A frame binds a canonical sample to the facts a consumer needs to order and
// measure it: which device produced it, over which link, its per-device
// sequence number, and the two instants on the single clock that bound its
// journey. The sequence is monotonically increasing per device; the ring and
// consumers rely on it to order frames and to detect drops. timing.acquired
// is stamped by the producer; timing.consumed is stamped by the consumer when
// it reads the frame, so latency () is meaningful only after consumption.
//
struct input_frame
{
    device_id device{};
    gamepad::family family{gamepad::family::unknown};
    connection link{connection::unknown};
    uint64_t sequence{0};
    latency_span timing{};
    canonical_sample state{};
};

ostream &operator<<(ostream &, const input_frame &);
} // namespace qos::gamepad
