#include "db_connect.h"
#include "db_consolation.h"

#include <EffectsCore/fx_system.h>
#include <client/cl_scrn.h>
#include <database/zone/load_menu.h>
#include <database/zone/zone_assets.h>
#include <database/zone/zone_registry.h>
#include <gfx_d3d/r_gfx.h>
#include <gfx_d3d/r_rendercmds.h>
#include <gfx_d3d/r_assets.h>
#include <qcommon/com_base.h>
#include <win32/win_window.h>

#include <cstdarg>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace qos
{

// ---- what the zone loader asks of the program ----

// The database thread catches this, and DB_SyncXAssets reports it on the main thread.
void Zone_Error(const char *fmt, ...)
{
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    throw std::runtime_error(text);
}

void DB_SetDumpFunction(XAssetType, DumpFn) {}

void DB_ConnectHost()
{
    DBHooks hooks;
    hooks.print = [](int channel, const char *text) { base::Print(channel, "%s", text); };
    hooks.error = [](const char *text) { throw std::runtime_error(text); };
    hooks.basePath = base::GameFolder;
    hooks.languageFolder = base::LanguageFolder;
    hooks.unbindRenderer = R_UnbindAssets;
    hooks.pumpWhileWaiting = [] {
        Win_PumpMessages();
        SCR_UpdateScreen();
    };
    hooks.extraZoneFolder = [] { return std::string(base::GameFolder()) + "\\consolation\\zone"; };
    hooks.replaceRawFile = DB_FindConsolationRawFile;
    DB_SetHooks(hooks);
}

// ---- loading ----

static void MakeImage(void *asset, void *)
{
    GfxImage *image = (GfxImage *)asset;
    if (image->texture.loadDef && !Image_HasTexture(image))
        Load_Texture(image);
}

static void MakeTechniqueSet(void *asset, void *)
{
    Load_CreateTechniqueSetObjects((MaterialTechniqueSet *)asset);
}

static void RemapTechniqueSet(void *asset, void *)
{
    Material_RemapTechniqueSet((MaterialTechniqueSet *)asset);
}

// The DLL makes the Direct3D objects as the assets load; here it is done when the zones are in.
static void MakeGraphicsObjects()
{
    DB_EnumXAssets(ASSET_TYPE_IMAGE, MakeImage, nullptr, true);
    DB_EnumXAssets(ASSET_TYPE_TECHNIQUE_SET, MakeTechniqueSet, nullptr, true);
    DB_EnumXAssets(ASSET_TYPE_TECHNIQUE_SET, RemapTechniqueSet, nullptr, true);
    Material_DirtyTechniqueSetOverrides();
}

void DB_LoadZones(const XZoneInfo *zones, uint32_t count, bool localized)
{
    DB_LoadXAssets(zones, count, localized);
    DB_SyncXAssets();
    DB_AdjustConsolationMenus();
    MakeGraphicsObjects();
}

// jb_mp_s: 0x103BECE0
void DB_LoadGraphicsZones()
{
    const XZoneInfo code[] = { { "code_post_gfx_mp", 0, 0 } };
    DB_LoadZones(code, 1, true);
    const XZoneInfo common[] = { { "common_mp", 17, 0 }, { "ui_mp", 34, 0 } };
    DB_LoadZones(common, 2, true);
    DB_LoadConsolationZones();
}

void DB_LoadLoadScreen(const char *map)
{
    const std::string name = std::string(map) + "_load";
    const XZoneInfo zone[] = { { name.c_str(), 4, 12 } };
    R_SyncRenderThread();
    DB_LoadZones(zone, 1, false);
}

void DB_LoadMapZone(const char *map)
{
    // SUQOS: DEVIATION - the DLL uses 2, 2 and drops ui_mp here. Our menus cannot lose their zone yet, so the map gets
    // the bit that the DLL never gives out: only the map before leaves.
    const XZoneInfo zone[] = { { map, 8, 8 } };
    R_SyncRenderThread();
    DB_LoadZones(zone, 1, false);
    FX_ResolveAllEffectDefs();
}

// ---- reading ----

// Null when the text is not there.
const char *DB_Localize(const char *reference)
{
    const LocalizeEntry *entry = (const LocalizeEntry *)DB_FindXAssetHeader(ASSET_TYPE_LOCALIZE_ENTRY, reference, false);
    return entry ? entry->value : nullptr;
}

// Null when there is no such file in the zones.
const char *DB_ReadRawFile(const char *name)
{
    const RawFile *file = (const RawFile *)DB_FindXAssetHeader(ASSET_TYPE_RAWFILE, name, false);
    return file ? file->buffer : nullptr;
}

} // namespace qos
