#include <gamepad/mapping/glyph.h>

namespace qos::gamepad::mapping
{
glyph_family glyph_family_for(gamepad::family device, optional<glyph_family> user_override) noexcept
{
    if (user_override)
        return *user_override;

    switch (device)
    {
    case gamepad::family::dualshock4:
    case gamepad::family::dualsense:
    case gamepad::family::dualsense_edge:
        return glyph_family::playstation;

    case gamepad::family::xbox:
        return glyph_family::xbox;
    case gamepad::family::unknown:
        return glyph_family::playstation;
    }

    return glyph_family::playstation;
}

} // namespace qos::gamepad::mapping
