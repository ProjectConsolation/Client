#include "db_consolation.h"

#include <database/db_connect.h>
#include <database/db_loosefiles.h>
#include <database/zone/zone_assets.h>
#include <database/zone/zone_registry.h>
#include <qcommon/com_playerprofile.h>
#include <qcommon/com_base.h>
#include <qcommon/qcommon.h>
#include <database/zone/load_menu.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <memory>
#include <regex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace qos
{

static bool HasConsolationZone(const char *name)
{
    std::error_code error;
    return std::filesystem::exists(std::string(base::GameFolder()) + "\\consolation\\zone\\" + name + ".ff", error);
}

bool DB_UsesConsolation()
{
    static const bool uses = [] {
        const dvar_t *const dvar = ::Dvar_RegisterBool("fs_consolation", true, DVAR_ARCHIVE,
            "Use the menus, scripts and zones of Project Consolation; needs a restart");
        ::Dvar_AddConfigFlags(dvar, DVAR_CONFIG_MACHINE);
        return dvar->current.enabled && HasConsolationZone("common_consolation");
    }();
    return uses;
}

// The mod's get_pending_patch_zones. The flags are those of common_mp.
void DB_LoadConsolationZones()
{
    if (!DB_UsesConsolation())
        return;
    XZoneInfo zones[3];
    uint32_t count = 0;
    for (const char *name : { "common_consolation", "patch_consolation", "csl_dlc01_wp" })
        if (HasConsolationZone(name))
            zones[count++] = { name, 0x11, 0 };
    DB_LoadZones(zones, count, false);
}

// ---- menus ----

// The text and the lines around the countdown before a match, in one row with its number.
static void AdjustWarmupMenu(menuDef_t *menu)
{
    itemDef_s *label = nullptr, *upper = nullptr, *lower = nullptr;
    for (int32_t i = 0; i < menu->itemCount; ++i)
    {
        itemDef_s *const item = menu->items[i];
        const rectDef_s &rect = item->window.rectClient;
        if (item->text && !strcmp(item->text, "@MPUI_MATCH_STARTS_IN_COLON"))
            label = item;
        if (rect.x == -82.0f && rect.w == 854.0f && rect.y == 416.0f && rect.h == 2.0f)
            upper = item;
        if (rect.x == -82.0f && rect.w == 854.0f && rect.y == 445.0f && rect.h == 1.0f)
            lower = item;
    }
    if (!label || !upper || !lower || label->window.rectClient.y != 415.0f)
        return;
    label->window.rect = label->window.rectClient = { 66.0f, 146.0f, 220.0f, 28.0f, 0, 2 };
    label->textAlignMode = 8;
    label->textaligny = 0.0f;
    memset(label->textRect, 0, sizeof(label->textRect));
    upper->window.rect.y = upper->window.rectClient.y = 386.0f;
    lower->window.rect.y = lower->window.rectClient.y = 415.0f;
}

// "Reload" and "NO AMMO" below the crosshair (CG_DrawReloadHint). The item copies what the ammo has.
static void AddReloadHint(menuDef_t *menu)
{
    constexpr int32_t OWNERDRAW_AMMO_CLIP = 119, OWNERDRAW_RELOAD_HINT = 123;
    const itemDef_s *source = nullptr;
    for (int32_t i = 0; i < menu->itemCount; ++i)
    {
        if (menu->items[i]->window.ownerDraw == OWNERDRAW_RELOAD_HINT)
            return;
        if (menu->items[i]->window.ownerDraw == OWNERDRAW_AMMO_CLIP)
            source = menu->items[i];
    }
    if (!source)
        return;
    static itemDef_s hint;
    static std::vector<itemDef_s *> items;
    hint = *source;
    hint.window.name = "cslReloadHint";
    hint.window.ownerDraw = OWNERDRAW_RELOAD_HINT;
    hint.window.ownerDrawFlags = 0;
    hint.window.rect = hint.window.rectClient = { -100.0f, 60.0f, 200.0f, 20.0f, 2, 2 };
    hint.window.background = nullptr;
    hint.window.foreColor[3] = 1.0f;
    hint.forecolorAExp = {};
    hint.rectXExp = hint.rectYExp = hint.rectWExp = hint.rectHExp = {};
    hint.textExp = hint.materialExp = {};
    hint.textalignx = hint.textaligny = 0.0f;
    hint.textAlignMode = 1;
    hint.textscale = 0.3f;
    hint.textStyle = 3;
    hint.text = nullptr;
    hint.typeData = {};
    hint.parent = menu;
    items.assign(menu->items, menu->items + menu->itemCount);
    items.push_back(&hint);
    menu->items = items.data();
    ++menu->itemCount;
}

void DB_AdjustConsolationMenus()
{
    if (!DB_IsZoneLoaded("common_consolation"))
        return;
    DB_EnumXAssets(ASSET_TYPE_MENU, [](void *asset, void *) {
        menuDef_t *const menu = (menuDef_t *)asset;
        if (!menu->window.name || !menu->items)
            return;
        if (!strcmp(menu->window.name, "warmup"))
            AdjustWarmupMenu(menu);
        else if (!strcmp(menu->window.name, "weaponinfo"))
            AddReloadHint(menu);
    }, nullptr, false);
}

// ---- scripts ----

// Scripts that patch_consolation has under consolation/scripts/, so that no zone loaded later replaces them.
static const char *const s_replacedScripts[] = {
    "maps/mp/gametypes/_tweakables.gsc",
    "maps/mp/gametypes/_globallogic.gsc",
    "maps/mp/gametypes/_killcam.gsc",
    "maps/mp/gametypes/_damagefeedback.gsc",
    "maps/mp/gametypes/_persistence_util.gsc",
};

// The file as the zones have it, not what DB_FindConsolationRawFile makes of it.
static thread_local bool s_isFindingOriginal;

static const RawFile *FindRawFile(const std::string &name)
{
    s_isFindingOriginal = true;
    const auto *const file = (const RawFile *)DB_FindXAssetHeader(ASSET_TYPE_RAWFILE, name.c_str(), false);
    s_isFindingOriginal = false;
    return file && file->buffer && file->len > 0 ? file : nullptr;
}

struct ChangedRawFile
{
    std::string name;
    std::string text;
    RawFile file;
};

static const RawFile *KeepChangedFile(const std::string &name, std::string text)
{
    static std::unordered_map<std::string, std::unique_ptr<ChangedRawFile>> files; // by text: maps differ
    std::unique_ptr<ChangedRawFile> &kept = files[name + ":" + text];
    if (!kept)
    {
        kept = std::make_unique<ChangedRawFile>();
        kept->name = name;
        kept->text = std::move(text);
        kept->file = {};
        kept->file.name = kept->name.c_str();
        kept->file.len = (int32_t)kept->text.size();
        kept->file.buffer = kept->text.c_str();
    }
    return &kept->file;
}

// The delay before a respawn is 0 unless somebody set it: a config made by the stock game has its 5.
static const RawFile *WithRespawnDefault(const std::string &name, const RawFile *file)
{
    std::string text = file->buffer;
    const std::string signature = "registerTweakable( category, name, dvar, value )";
    const size_t start = text.find(signature);
    const size_t brace = start == std::string::npos ? start : text.find('{', start + signature.size());
    if (brace == std::string::npos || text.find("migrate legacy stock respawn default") != std::string::npos)
        return file;
    text.insert(brace + 1,
        "\n\t// Consolation: migrate legacy stock respawn default.\n"
        "\tif ( category == \"player\" && name == \"respawndelay\" && dvar == \"scr_player_respawndelay\""
        " && getDvar( dvar ) == \"5\" )\n\t\tsetDvar( dvar, 0 );\n");
    return KeepChangedFile(name, std::move(text));
}

// The stock scripts place the looping sounds of a map only for developers. The mod plays them for everybody.
static const RawFile *WithAmbientSounds(const std::string &name, const std::string &map, const RawFile *script)
{
    const std::string placementName = "maps/createfx/" + map + "_fx.gsc";
    const RawFile *placements = FindRawFile("consolation/scripts/" + placementName);
    if (!placements)
        placements = FindRawFile(placementName);
    if (!placements)
        return script;
    std::string text = script->buffer;
    std::string placed = placements->buffer;
    std::erase(text, '\r');
    std::erase(placed, '\r');
    const std::string entry = "main()\n{";
    const size_t main = text.find(entry);
    if (main == std::string::npos || text.find("consolationAmbientLoops") != std::string::npos)
        return script;

    static const std::regex record(
        R"re(ent\s*=\s*maps\\mp\\_createfx::createLoopSound\(\);\s*ent\.v\[\s*"origin"\s*\]\s*=\s*(\(\s*[-+0-9.eE]+\s*,\s*[-+0-9.eE]+\s*,\s*[-+0-9.eE]+\s*\))\s*;\s*ent\.v\[\s*"angles"\s*\]\s*=\s*\(\s*[-+0-9.eE]+\s*,\s*[-+0-9.eE]+\s*,\s*[-+0-9.eE]+\s*\)\s*;\s*ent\.v\[\s*"soundalias"\s*\]\s*=\s*"([A-Za-z0-9_]+)"\s*;)re");
    std::string body;
    int32_t count = 0;
    for (std::sregex_iterator it(placed.begin(), placed.end(), record), end; it != end; ++it)
    {
        const std::string alias = (*it)[2].str();
        if (DB_IsXAssetDefault(ASSET_TYPE_SOUND, alias.c_str()))
            continue;
        if (++count > 128)
            return script;
        body += "\tent = spawn(\"script_origin\", " + (*it)[1].str() + ");\n\tent playLoopSound(\"" + alias + "\");\n";
    }
    if (!count)
        return script;
    text.insert(main + entry.size(), "\n\tconsolationAmbientLoops();");
    text += "\nconsolationAmbientLoops()\n{\n"
            "\tif (isdefined(level.consolationAmbientLoops)) return;\n"
            "\tlevel.consolationAmbientLoops = true;\n"
            "\tif (getdvarint(\"developer_script\") && getdvar(\"clientSideEffects\") != \"1\") return;\n"
        + body + "}\n";
    base::Print(0, "%s: %i looping sounds\n", map.c_str(), count);
    return KeepChangedFile(name, std::move(text));
}

// Stock scripts start these threads at every spawn and never end them. With 63 players the script variables are used up
// after some minutes. From end_threads_at_death of the mod.
static const RawFile *WithThreadsThatEnd(const std::string &name)
{
    static constexpr struct
    {
        const char *file;
        const char *functions[4];
    } endless[] = {
        { "maps/mp/gametypes/_battlechatter_mp.gsc", { "claymoreTracking", "proxmineTracking", "reloadTracking", "grenadeTracking" } },
        { "common_scripts/ambientpackage.gsc", { "initPlayer" } },
    };
    for (const auto &entry : endless)
    {
        const RawFile *const file = name == entry.file ? FindRawFile(name) : nullptr;
        if (!file)
            continue;
        std::string text = file->buffer;
        for (const char *function : entry.functions)
        {
            const size_t start = function ? text.find("\n" + std::string(function) + "()") : std::string::npos;
            const size_t brace = start == std::string::npos ? start : text.find('{', start);
            if (brace != std::string::npos)
                text.insert(brace + 1, " self endon( \"death\" ); self endon( \"disconnect\" );");
        }
        return KeepChangedFile(name, std::move(text));
    }
    return nullptr;
}

// ---- game types and loose files ----

static constexpr char GAMETYPE_FOLDER[] = "maps/mp/gametypes/";
static constexpr char GAMETYPE_LIST[] = "maps/mp/gametypes/_gametypes.txt";

static void AddGameType(std::vector<std::string> *types, std::string type)
{
    std::transform(type.begin(), type.end(), type.begin(), [](char c) { return (char)tolower((unsigned char)c); });
    if (!type.empty() && type[0] != '_' && type != "menu" && std::find(types->begin(), types->end(), type) == types->end())
        types->push_back(std::move(type));
}

// The game types of the zones patch_*, such as gun game, and those of players come after the stock ones. menu stays the last:
// the lists leave out the last one.
static const RawFile *MakeGameTypeList()
{
    std::vector<std::string> types;
    std::string text;
    if (!DB_ReadLooseFile(GAMETYPE_LIST, &text))
    {
        const RawFile *const file = FindRawFile(GAMETYPE_LIST);
        if (!file)
            return nullptr;
        text = file->buffer;
    }
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        line = line.substr(0, line.find("//"));
        line.erase(std::remove_if(line.begin(), line.end(), [](unsigned char c) { return isspace(c); }), line.end());
        AddGameType(&types, line);
    }
    DB_EnumXAssets(ASSET_TYPE_RAWFILE, [](void *asset, void *data) {
        const RawFile *const file = (const RawFile *)asset;
        const std::string name = file->name ? file->name : "";
        const size_t start = sizeof(GAMETYPE_FOLDER) - 1;
        if (name.starts_with(GAMETYPE_FOLDER) && name.ends_with(".txt") && file->len > 0)
            AddGameType((std::vector<std::string> *)data, name.substr(start, name.size() - start - 4));
    }, &types, false);
    for (const std::string &name : DB_FindLooseFiles("maps/mp/gametypes", ".txt"))
        AddGameType(&types, name.substr(sizeof(GAMETYPE_FOLDER) - 1));
    std::string list;
    for (const std::string &type : types)
        list += type + "\n";
    return KeepChangedFile(GAMETYPE_LIST, list + "menu");
}

static const RawFile *FindLooseRawFile(const std::string &path)
{
    if (!path.ends_with(".gsc") && !path.starts_with(GAMETYPE_FOLDER))
        return nullptr;
    std::string text;
    return DB_ReadLooseFile(path, &text) ? KeepChangedFile(path, std::move(text)) : nullptr;
}

// The maps of the downloaded content follow the stock ones.
static const RawFile *WithExtraMaps(const std::string &path)
{
    std::string extra;
    const RawFile *const file = DB_ReadLooseFile("mp/csl_dlc01.arena", &extra) ? FindRawFile(path) : nullptr;
    return file && extra.size() <= 8192 ? KeepChangedFile(path, std::string(file->buffer) + "\n" + extra) : nullptr;
}

const void *DB_FindConsolationRawFile(const char *name)
{
    if (s_isFindingOriginal)
        return nullptr;
    std::string path = name;
    std::replace(path.begin(), path.end(), '\\', '/');
    std::transform(path.begin(), path.end(), path.begin(), [](char c) { return (char)tolower((unsigned char)c); });
    if (base::Dvar_Number("sv_maxclients") > 12.0)
    {
        if (const RawFile *const file = WithThreadsThatEnd(path))
            return file;
    }
    // Asked only for files that come after gfxConfig.cfg, which holds the dvar.
    if ((!path.starts_with("scaleform/") && !path.starts_with("maps/mp/") && !path.ends_with(".gsc") && path != "mp/jbmaps.arena")
        || !DB_UsesConsolation())
        return nullptr;
    if (path == GAMETYPE_LIST)
        return MakeGameTypeList();
    if (path == "mp/jbmaps.arena")
        return WithExtraMaps(path);
    if (const RawFile *const file = FindLooseRawFile(path))
        return file;
    if (path.starts_with("scaleform/"))
        return FindRawFile("consolation/" + path);
    for (const char *script : s_replacedScripts)
    {
        if (path != script)
            continue;
        const RawFile *const file = FindRawFile("consolation/scripts/" + path);
        return file && path == "maps/mp/gametypes/_tweakables.gsc" ? WithRespawnDefault(path, file) : file;
    }
    if (path.starts_with("maps/mp/mp_") && path.ends_with("_fx.gsc"))
    {
        const RawFile *const bundled = FindRawFile("consolation/scripts/" + path);
        // Only the 12 stock maps are in the zone.
        return bundled ? WithAmbientSounds(path, path.substr(8, path.size() - 15), bundled) : nullptr;
    }
    return nullptr;
}

} // namespace qos
