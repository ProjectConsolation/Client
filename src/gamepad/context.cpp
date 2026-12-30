#include <gamepad/context.h>

namespace qos::gamepad
{
void context::report(severity level, facility origin, errc code, device_id device, string message) const
{
    gamepad::report(diagnostics_, level, origin, code, device, move(message));
}

void context::report(severity level, facility origin, errc code, string message) const
{
    gamepad::report(diagnostics_, level, origin, code, move(message));
}
} // namespace qos::gamepad
