// suqos_zonecheck: loads zones without a window or a renderer and reports whether they were read exactly.
//   suqos_zonecheck <file.ff>... [-counts] [-dump <type> [name part]]
//   suqos_zonecheck -session <game folder> <map>...
// The second form runs the asset registry the way the game does: the start-up zones, then each map in turn.

#include "zone_assets.h"
#include "zone_file.h"
#include "zone_registry.h"

#include <cstdarg>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

int32_t Load_XAssetList(ZoneReader *reader);
extern int32_t g_zoneAssetIndex;
extern int32_t g_zoneAssetType;

static std::map<int32_t, uint32_t> g_assetCounts;
static DumpFn g_dumpFunctions[ASSET_TYPE_COUNT];
static int32_t g_dumpType = -1;
static std::string g_dumpFilter;
static std::string g_lastAsset;

void Zone_Error(const char *fmt, ...)
{
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    throw std::runtime_error(text);
}

void DB_SetDumpFunction(XAssetType type, DumpFn dump)
{
    g_dumpFunctions[type] = dump;
}

static void *CheckXAsset(XAssetType type, const void *asset, size_t size, const char *name)
{
    if (!name)
        Zone_Error("%s without a name", DB_GetXAssetTypeName(type));
    for (const char *c = name; *c; ++c)
    {
        // French text uses the upper half, so only control characters are wrong in a name.
        if ((uint8_t)*c < 0x20)
            Zone_Error("%s with a bad name", DB_GetXAssetTypeName(type));
    }
    void *kept = Zone_Alloc(size);
    memcpy(kept, asset, size);
    ++g_assetCounts[type];
    g_lastAsset = std::string(DB_GetXAssetTypeName(type)) + " '" + name + "'";
    if (type == g_dumpType && strstr(name, g_dumpFilter.c_str()))
    {
        printf("--- %s '%s'\n", DB_GetXAssetTypeName(type), name);
        if (g_dumpFunctions[type])
            g_dumpFunctions[type](kept, stdout);
    }
    return kept;
}

static bool CheckZone(const char *path, bool counts)
{
    const char *name = path;
    for (const char *c = path; *c; ++c)
        if (*c == '\\' || *c == '/')
            name = c + 1;
    g_assetCounts.clear();
    g_lastAsset.clear();
    g_zoneAssetIndex = -1;
    char report[256]{};
    bool ok = false;
    ZoneMemory memory;
    try
    {
        ZoneFile file(path);
        if (!file.IsOpen())
            Zone_Error("cannot open the file");
        const XFileHeader header = file.ReadHeader();
        DB_InitStreams(header, &file, &memory);
        const int32_t assets = Load_XAssetList(&file);
        const ZoneResult result = DB_EndStreams(report, sizeof(report));
        ok = result != ZoneResult::Bad;
        printf("%s %s: %d assets, %s\n", result == ZoneResult::Exact ? "OK   " : ok ? "ROOM " : "FAIL ", name, assets, report);
    }
    catch (const std::exception &error)
    {
        printf("FAIL %s: asset %d (%s): %s; last kept: %s\n", name, g_zoneAssetIndex,
            g_zoneAssetIndex < 0 ? "-" : DB_GetXAssetTypeName(g_zoneAssetType), error.what(), g_lastAsset.c_str());
    }
    DB_FreeStreams();
    Zone_FreeMemory(&memory);
    if (counts)
        for (const auto &[type, count] : g_assetCounts)
            printf("     %-16s %u\n", DB_GetXAssetTypeName(type), count);
    return ok;
}

static const char *g_sessionFolder;

static void PrintStats(const char *when)
{
    const DBStats stats = DB_GetStats();
    printf("%s: %u zones, %.1f MB, %u assets, %u defaults, %u overrides\n", when, stats.zones,
        (double)stats.zoneMemory / (1 << 20), stats.assets, stats.defaults, stats.overrides);
    for (int32_t type = 0; type < ASSET_TYPE_COUNT; ++type)
    {
        const uint32_t pool = DB_GetXAssetHandler(type).poolSize;
        if (stats.used[type] * 10 > pool * 9 && pool > 2)
            printf("     %s: %u of %u\n", DB_GetXAssetTypeName(type), stats.used[type], pool);
    }
}

// The zones and flags of the DLL's own calls: start-up 0x103F9900, map 0x103094C0, back to the menu 0x103F7530.
static int RunSession(const std::vector<const char *> &maps)
{
    DBHooks hooks;
    hooks.print = [](int, const char *text) { printf("  %s", text); };
    hooks.basePath = [] { return g_sessionFolder; };
    DB_SetHooks(hooks);
    try
    {
        const XZoneInfo configuration[] = { { "configuration_mp", 0, 0 } };
        DB_LoadXAssets(configuration, 1, false);
        DB_SyncXAssets();
        const XZoneInfo code[] = { { "code_post_gfx_mp", 0, 0 } };
        DB_LoadXAssets(code, 1, true);
        DB_SyncXAssets();
        const XZoneInfo common[] = { { "common_mp", 17, 0 }, { "ui_mp", 34, 0 } };
        DB_LoadXAssets(common, 2, true);
        DB_SyncXAssets();
        PrintStats("start-up");
        for (const char *map : maps)
        {
            const std::string load = std::string(map) + "_load";
            const XZoneInfo loadScreen[] = { { load.c_str(), 4, 12 } };
            DB_LoadXAssets(loadScreen, 1, false);
            DB_SyncXAssets();
            const XZoneInfo level[] = { { map, 2, 2 } };
            DB_LoadXAssets(level, 1, false);
            const std::string bsp = std::string("maps/mp/") + map + ".d3dbsp";
            // Waits for the zone, like the game.
            const void *world = DB_FindXAssetHeader(ASSET_TYPE_GFXWORLD, bsp.c_str());
            DB_SyncXAssets();
            printf("%s: gfx_map %s, clipmap %s\n", map, world ? "found" : "MISSING",
                DB_FindXAssetHeader(ASSET_TYPE_CLIPMAP_PVS, bsp.c_str()) ? "found" : "MISSING");
            PrintStats(map);
        }
        const XZoneInfo menu[] = { { "ui_mp", 2, 14 } };
        DB_LoadXAssets(menu, 1, true);
        DB_SyncXAssets();
        PrintStats("back in the menu");
        DB_ShutdownXAssets();
        PrintStats("shut down");
    }
    catch (const std::exception &error)
    {
        printf("FAIL session: %s\n", error.what());
        DB_ShutdownXAssets();
        return 1;
    }
    return 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    using namespace qos;
    std::vector<const char *> files;
    bool counts = false;
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "-counts"))
        {
            counts = true;
        }
        else if (!strcmp(argv[i], "-session") && i + 1 < argc)
        {
            g_sessionFolder = argv[++i];
        }
        else if (!strcmp(argv[i], "-dump") && i + 1 < argc)
        {
            ++i;
            for (int32_t type = 0; type < ASSET_TYPE_COUNT; ++type)
                if (!strcmp(argv[i], DB_GetXAssetTypeName(type)))
                    g_dumpType = type;
            if (g_dumpType < 0)
            {
                printf("unknown asset type %s\n", argv[i]);
                return 2;
            }
            if (i + 1 < argc && argv[i + 1][0] != '-' && !strstr(argv[i + 1], ".ff"))
                g_dumpFilter = argv[++i];
        }
        else
        {
            files.push_back(argv[i]);
        }
    }
    if (g_sessionFolder)
        return RunSession(files);
    g_registerXAsset = CheckXAsset;
    Dump_RegisterModel();
    Dump_RegisterRender();
    Dump_RegisterWorld();
    Dump_RegisterWeapon();
    Dump_RegisterMenu();
    Dump_RegisterFx();
    int failed = 0;
    for (const char *file : files)
        failed += !CheckZone(file, counts);
    return failed ? 1 : 0;
}
