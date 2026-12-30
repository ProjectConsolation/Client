#include <gamepad/driver/dualsense_edge.h>

namespace qos::gamepad::driver
{
bool decode_dualsense_edge(
    span<const byte> report, connection link, raw_sample &raw, canonical_sample &canonical) noexcept
{
    return decode_dualsense(report, link, raw, canonical, true);
}

bool dualsense_edge_driver::poll(raw_sample &raw, canonical_sample &canonical) noexcept
{
    return read_and_decode(raw, canonical, true);
}
} // namespace qos::gamepad::driver
