#pragma once

#include <gamepad/mapping/glyph.h>
#include <gamepad/mapping/key.h>

namespace qos::gamepad
{
class runtime;
}

namespace qos::gamepad::engine
{
mapping::glyph_family displayed_icon_family(const runtime &) noexcept;
// The text that draws the picture of a button, null when there is no picture.
const char *displayed_button_icon(const runtime &, mapping::engine_key) noexcept;
} // namespace qos::gamepad::engine
