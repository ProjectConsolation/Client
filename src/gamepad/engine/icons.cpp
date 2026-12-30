#include <gamepad/engine/icons.h>

#include <gamepad/runtime.h>

#include <database/zone/load_render.h>
#include <database/zone/zone_registry.h>
#include <gfx_d3d/r_gfx.h>

#include <cstring>
#include <map>

namespace qos::gamepad::engine
{
// Buttons in the order of mapping::all_engine_keys, first those of an Xbox pad and then those of a PlayStation pad.
static constexpr const char *s_iconNames[] = {
    "a", "b", "x", "y", "lb", "rb", "start", "back", "ls", "rs", "lt", "rt", "up", "down", "left", "right"};
static constexpr size_t ICON_COUNT = std::size(s_iconNames);

mapping::glyph_family displayed_icon_family(const runtime &rt) noexcept
{
    const char *const choice = read(rt.dvars().controller_icons, "auto");
    optional<mapping::glyph_family> forced;
    if (!_stricmp(choice, "xbox"))
        forced = mapping::glyph_family::xbox;
    else if (!_stricmp(choice, "ps3"))
        forced = mapping::glyph_family::playstation;
    return mapping::glyph_family_for(rt.latest().family, forced);
}

// SUQOS: DEVIATION - the Client mod puts a number of its own into the text; here it is the text icon of the game,
// whose material is written as R_EncodeTextMaterial writes it.
const char *displayed_button_icon(const runtime &rt, mapping::engine_key key) noexcept
{
    const size_t index = mapping::key_index(key);
    if (index >= ICON_COUNT)
        return nullptr;
    const bool isXbox = displayed_icon_family(rt) == mapping::glyph_family::xbox;
    static std::map<string, string> icons;
    const string name = string("qos_controller_") + (isXbox ? "xbox_" : "ps3_") + s_iconNames[index];
    string &icon = icons[name];
    if (!icon.empty())
        return icon.c_str();
    Material *const material = (Material *)DB_FindXAssetHeader(ASSET_TYPE_MATERIAL, name.c_str(), false);
    if (!material)
        return nullptr;
    char text[4 + TEXT_ICON_BYTES] = {'^', 1, 48, 48};
    R_EncodeTextMaterial(&text[4], material);
    icon.assign(text, 1 + TEXT_ICON_BYTES);
    return icon.c_str();
}
} // namespace qos::gamepad::engine
