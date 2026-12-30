#pragma once

#include <cstdint>

namespace qos
{

// The numbers of the config strings. Those that this program sends by name are here; "my name" marks the ones whose name
// in the original is not known.
enum configString_t : int32_t
{
    CS_SERVERINFO = 0,
    CS_GAME_VERSION = 2, // "cod"
    CS_MESSAGE = 3,
    CS_SCORES1 = 4,
    CS_SCORES2 = 5,
    CS_FOGVARS = 9,
    CS_MOTD = 10, // CS_MAPCENTER = 12: msg_netfields.h
    CS_GAMEENDTIME = 11,
    CS_MAP_CENTER = 12,
    CS_VOTE_TIME = 13,
    CS_VOTE_STRING = 14,
    CS_VOTE_YES = 15,
    CS_VOTE_NO = 16,
    CS_MAP_NAME = 17, // my name: what a hud element of type mapname shows
    CS_GAMETYPE_NAME = 18, // my name
    CS_MULTI_MAPWINNER = 19,
    CS_CODINFO = 20, // 160 names, then 160 values
    CS_CODINFO_VALUES = 180,
    CS_REDCROSSHAIRS = 340,
    CS_PLAYERINFO = 341, // 12, of the players of an online game
    CS_ONLINE_KEYS = 365, // 12
    CS_ONLINE_NONCE = 377,
    CS_HINT_STRINGS = 379, // this one uses index 0
    CS_HINT_STRINGS_COUNT = 32,
    CS_LOCALIZED_STRINGS = 411, // 256
    CS_LOCALIZED_STRINGS_COUNT = 256,
    CS_NORTHYAW = 667,
    CS_MINIMAP = 668,
    CS_VISIONSET_ALLIES = 669, // my name: for everyone but team 1
    CS_VISIONSET_AXIS = 670, // my name: for team 1
    CS_VISIONSET_NIGHT = 671,
    CS_VISIONSET_FLAGGED = 672, // my name
    CS_VISIONSET_SECONDARY = 673, // my name: mixed in by cg_secondaryVisionSet
    CS_LOCATION_SELECTORS = 674, // my name: the material of the location selector, by its flag 2
    CS_MODELS = 677, // 256
    CS_MODELS_COUNT = 256,
    CS_SOUND_ALIASES = 933, // 256
    CS_SOUND_ALIASES_COUNT = 256,
    CS_EFFECT_NAMES = 1189, // 120
    CS_EFFECT_NAMES_COUNT = 120,
    CS_EFFECT_TAGS = 1309,
    CS_EFFECT_TAGS_COUNT = 256,
    CS_SHELLSHOCKS = 1565, // 16
    CS_SHELLSHOCKS_COUNT = 16,
    CS_SCRIPT_MENUS = 1581, // 32
    CS_SCRIPT_MENUS_COUNT = 32,
    CS_SERVER_MATERIALS = 1613, // 128
    CS_SERVER_MATERIALS_COUNT = 128,
    CS_ITEMS = 1741, // the names of all weapons, separated by spaces
    CS_STATUS_ICONS = 1742, // 8
    CS_STATUS_ICONS_COUNT = 8,
    CS_HEAD_ICONS = 1750, // 15
    CS_HEAD_ICONS_COUNT = 15,
    CS_TAGS = 1765,
    CS_TAGS_COUNT = 64,
    CS_WEAPONS = 1829, // my name: which weapons are used, a hex digit for four of them
    CS_DESTRUCTIBLEDEFS = 1830, // this one uses index 0
    CS_DESTRUCTIBLEDEFS_COUNT = 64,
    CS_CUSTOM_IMPACTS = 1894, // my name: 8 effects
};

} // namespace qos
