#pragma once

#include <gamepad/support/types.h>
#include <gamepad/support/utility.h>

#include <gamepad/mapping/key.h>
#include <gamepad/device/identity.h>

namespace qos::gamepad::mapping
{
// The controller family a glyph is drawn for.
//
// This is the family presented to the user, which is a rendering choice: a
// user may prefer Xbox glyphs while holding a DualSense. Glyph selection
// depends on this, never on the key name or the physical device, which is why
// it lives in the mapping layer rather than the driver.
//
enum class glyph_family : uint8_t
{
    xbox,
    playstation,
};

// Choose the glyph family to present for a physical device family, honoring a
// user override when one is set. PlayStation devices default to PlayStation
// glyphs; only XInput-class devices default to Xbox glyphs.
//
glyph_family glyph_family_for(gamepad::family device, optional<glyph_family> user_override) noexcept;

} // namespace qos::gamepad::mapping
