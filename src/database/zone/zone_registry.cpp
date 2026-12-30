#include "zone_registry.h"

#include "zone_file.h"

#include <string>
#include <unordered_set>
#include <windows.h>

#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdarg>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace qos
{

int32_t Load_XAssetList(ZoneReader *reader);

static constexpr uint32_t ASSET_HASH_SIZE = 20000;
static constexpr uint32_t ASSET_ENTRY_COUNT = 20000; // entry 0 is not used: it ends the lists
static constexpr uint32_t MAX_ZONES = 32;
static constexpr uint32_t MAX_COPY_INFO = 1024;

struct XAssetEntry
{
    XAssetType type;
    void *header;
    uint8_t zoneIndex; // 0: a default asset
    bool inUse;
    uint16_t nextHash;
    uint16_t nextOverride;
    uint16_t nextFree;
};

// Zone names stay at their index while the zone is loaded; g_zones is the load order.
struct XZoneName
{
    char name[64];
    int32_t flags;
};

struct XZone
{
    uint16_t index;
    int32_t flags;
    ZoneMemory memory;
};

struct XAssetPool
{
    std::unique_ptr<uint8_t[]> data;
    std::vector<uint32_t> free;
    std::atomic<uint32_t> revision = 0;
};

// A read and write lock the owner may take again, like the DLL's (0x1010E740, 0x1010E840, 0x1010E960).
// Readers may nest: a waiting writer does not hold them up.
class DBLock
{
public:
    void LockWrite()
    {
        const DWORD thread = GetCurrentThreadId();
        if (m_writer.load() == thread)
        {
            ++m_writeCount;
            return;
        }
        for (;;)
        {
            DWORD none = 0;
            if (m_writer.compare_exchange_strong(none, thread))
            {
                if (!m_readers.load())
                    break;
                m_writer.store(0);
            }
            SwitchToThread();
        }
        m_writeCount = 1;
    }
    void UnlockWrite()
    {
        if (!--m_writeCount)
            m_writer.store(0);
    }
    void LockRead()
    {
        const DWORD thread = GetCurrentThreadId();
        for (;;)
        {
            ++m_readers;
            const DWORD writer = m_writer.load();
            if (!writer || writer == thread)
                return;
            --m_readers;
            SwitchToThread();
        }
    }
    void UnlockRead() { --m_readers; }

private:
    std::atomic<DWORD> m_writer{ 0 };
    std::atomic<int32_t> m_readers{ 0 };
    int32_t m_writeCount = 0;
};

struct DBReadScope
{
    explicit DBReadScope(DBLock &lock) : lock(lock) { lock.LockRead(); }
    ~DBReadScope() { lock.UnlockRead(); }
    DBLock &lock;
};

struct DBWriteScope
{
    explicit DBWriteScope(DBLock &lock) : lock(lock) { lock.LockWrite(); }
    ~DBWriteScope() { lock.UnlockWrite(); }
    DBLock &lock;
};

static DBHooks g_hooks;
static DBLock g_dbLock;
static bool g_zoneInited;
static XAssetPool g_pools[ASSET_TYPE_COUNT];
static XAssetEntry g_assetEntryPool[ASSET_ENTRY_COUNT];
static uint16_t g_freeAssetEntryHead;
static uint16_t db_hashTable[ASSET_HASH_SIZE];
static uint32_t g_defaultAssetCount;
static XZoneName g_zoneNames[MAX_ZONES + 1]; // 0 is the default assets' zone
static std::vector<std::unique_ptr<XZone>> g_zones;
static uint32_t g_zoneIndex; // the zone that is being loaded
static std::vector<uint16_t> g_copyInfo;

struct PendingZone
{
    std::string name;
    int32_t flags;
    bool localized;
};

static std::thread g_databaseThread;
static std::mutex g_pendingMutex;
static std::condition_variable g_pendingChanged;
static std::vector<PendingZone> g_pendingZones;
static std::atomic<uint32_t> g_loadingAssets;
static std::atomic<bool> g_databaseStop;
static std::string g_loadError; // written by the database thread before g_loadingAssets becomes 0
static bool g_postLoaded = true; // the main thread has linked everything the last load brought

static std::atomic<int64_t> g_loadedSize;
static std::atomic<int64_t> g_totalSize;
static std::atomic<float> g_progressBase;
static std::atomic<float> g_progressScale{ 1.0f };

void DB_SetHooks(const DBHooks &hooks)
{
    g_hooks = hooks;
}

static void DB_Print(int channel, const char *fmt, ...)
{
    if (!g_hooks.print)
        return;
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    g_hooks.print(channel, text);
}

[[noreturn]] static void DB_Error(const char *fmt, ...)
{
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    if (g_hooks.error)
        g_hooks.error(text);
    throw std::runtime_error(text);
}

static bool DB_IsDatabaseThread()
{
    return std::this_thread::get_id() == g_databaseThread.get_id();
}

static const char *DB_GetEntryName(const XAssetEntry &entry)
{
    return DB_GetXAssetHandler(entry.type).getName(entry.header);
}

// jb_mp_s: 0x103DEFF0
static uint32_t DB_HashForName(int32_t type, const char *name)
{
    uint32_t hash = (uint32_t)type;
    for (; *name; ++name)
    {
        // The DLL's tolower gets a signed char: letters above 127 stay as they are.
        int32_t c = (int8_t)*name;
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        hash = 31 * hash + (uint32_t)(c == '\\' ? '/' : c);
    }
    return hash % ASSET_HASH_SIZE;
}

// jb_mp_s: 0x103DFA20
static uint16_t DB_FindXAssetEntry(int32_t type, const char *name)
{
    for (uint16_t index = db_hashTable[DB_HashForName(type, name)]; index; index = g_assetEntryPool[index].nextHash)
    {
        const XAssetEntry &entry = g_assetEntryPool[index];
        if (entry.type == type && !_stricmp(DB_GetEntryName(entry), name))
            return index;
    }
    return 0;
}

// jb_mp_s: 0x103DFA90
static void DB_InitPools()
{
    for (int32_t type = 0; type < ASSET_TYPE_COUNT; ++type)
    {
        const XAssetHandler &handler = DB_GetXAssetHandler(type);
        if (!handler.poolSize)
            continue;
        XAssetPool &pool = g_pools[type];
        pool.data = std::make_unique<uint8_t[]>(handler.size * handler.poolSize);
        pool.free.resize(handler.poolSize);
        // The DLL gives out the first slot first.
        for (uint32_t i = 0; i < handler.poolSize; ++i)
            pool.free[i] = handler.poolSize - 1 - i;
    }
    g_freeAssetEntryHead = 1;
    for (uint32_t i = 1; i < ASSET_ENTRY_COUNT; ++i)
        g_assetEntryPool[i].nextFree = (uint16_t)(i + 1 < ASSET_ENTRY_COUNT ? i + 1 : 0);
}

static void DB_FreeXAssetHeader(int32_t type, void *header)
{
    const XAssetHandler &handler = DB_GetXAssetHandler(type);
    XAssetPool &pool = g_pools[type];
    pool.free.push_back((uint32_t)(((uint8_t *)header - pool.data.get()) / handler.size));
    ++pool.revision;
}

static void DB_FreeXAssetEntry(uint16_t index)
{
    XAssetEntry &entry = g_assetEntryPool[index];
    DB_FreeXAssetHeader(entry.type, entry.header);
    entry = XAssetEntry();
    entry.nextFree = g_freeAssetEntryHead;
    g_freeAssetEntryHead = index;
}

// jb_mp_s: 0x103DFFD0, 0x103E0070
static uint16_t DB_AllocXAssetEntry(XAssetType type, uint8_t zoneIndex)
{
    const uint16_t index = g_freeAssetEntryHead;
    if (!index)
        DB_Error("Could not allocate asset - increase XASSET_ENTRY_POOL_SIZE");
    const XAssetHandler &handler = DB_GetXAssetHandler(type);
    XAssetPool &pool = g_pools[type];
    if (pool.free.empty())
        DB_Error("Exceeded limit of %d '%s' assets.\n", handler.poolSize, DB_GetXAssetTypeName(type));
    XAssetEntry &entry = g_assetEntryPool[index];
    g_freeAssetEntryHead = entry.nextFree;
    entry = XAssetEntry();
    entry.type = type;
    entry.header = pool.data.get() + handler.size * pool.free.back();
    pool.free.pop_back();
    ++pool.revision;
    entry.zoneIndex = zoneIndex;
    return index;
}

static const char *const g_defaultAssetName[ASSET_TYPE_COUNT] = {
    "", "default", "default", "", "void", "void", "$default", "default", "$white", "null", "default", "", "", "", "",
    "", "", "", "light_dynamic", "", "fonts/consolefont", "ui/default.menu", "default_menu", "CGAME_UNKNOWN",
    "defaultweapon_mp", "", "misc/missing_fx", "default", "", "", "", "", "", "mp/defaultStringTable.csv", "", "", "",
    "",
};

// The default as its zone brought it, below any override.
// jb_mp_s: 0x103DF990
static const void *DB_FindXAssetDefaultHeaderInternal(int32_t type)
{
    uint16_t index = DB_FindXAssetEntry(type, g_defaultAssetName[type]);
    if (!index)
        return nullptr;
    while (g_assetEntryPool[index].nextOverride)
        index = g_assetEntryPool[index].nextOverride;
    return g_assetEntryPool[index].header;
}

static const char *DB_KeepName(const char *name)
{
    static std::unordered_set<std::string> names; // their addresses never change
    return names.emplace(name).first->c_str();
}

// jb_mp_s: 0x103E0120
static uint16_t DB_CreateDefaultEntry(XAssetType type, const char *name)
{
    const void *defaultHeader = DB_FindXAssetDefaultHeaderInternal(type);
    if (!defaultHeader)
    {
        if (type == ASSET_TYPE_CLIPMAP || type == ASSET_TYPE_CLIPMAP_PVS)
            DB_Error("Couldn't find the bsp for this map.  Please build the fast file associated with %s and try again.",
                name);
        // SUQOS: DEVIATION - the DLL shows "disconnected from server" here.
        DB_Error("Could not load default asset '%s' for asset type '%s'.\nTried to load asset '%s'.",
            g_defaultAssetName[type], DB_GetXAssetTypeName(type), name);
    }
    ++g_defaultAssetCount;
    const uint16_t index = DB_AllocXAssetEntry(type, 0);
    XAssetEntry &entry = g_assetEntryPool[index];
    const XAssetHandler &handler = DB_GetXAssetHandler(type);
    memcpy(entry.header, defaultHeader, handler.size);
    uint16_t &hash = db_hashTable[DB_HashForName(type, name)];
    entry.nextHash = hash;
    hash = index;
    handler.setName(entry.header, DB_KeepName(name));
    entry.inUse = true;
    return index;
}

// jb_mp_s: 0x103DF350
static void DB_CloneXAssetEntry(const XAssetEntry &from, XAssetEntry *to)
{
    const XAssetHandler &handler = DB_GetXAssetHandler(from.type);
    if (handler.dynamicClone)
        handler.dynamicClone(to->header, from.header, to->zoneIndex == 0);
    memcpy(to->header, from.header, handler.size);
    to->zoneIndex = from.zoneIndex;
}

static int32_t DB_GetEntryZoneFlags(const XAssetEntry &entry)
{
    return g_zoneNames[entry.zoneIndex].flags;
}

// An asset keeps its address for as long as its name is known: an override changes the contents in place
// and puts the old contents behind it. Returns the entry of the name.
// jb_mp_s: 0x103E0640
static uint16_t DB_LinkXAssetEntry(uint16_t newIndex, bool allowOverride)
{
    XAssetEntry &newEntry = g_assetEntryPool[newIndex];
    const char *name = DB_GetEntryName(newEntry);
    const uint16_t index = DB_FindXAssetEntry(newEntry.type, name);
    if (!index)
    {
        uint16_t &hash = db_hashTable[DB_HashForName(newEntry.type, name)];
        newEntry.nextHash = hash;
        hash = newIndex;
        return newIndex;
    }
    XAssetEntry &entry = g_assetEntryPool[index];
    if (entry.zoneIndex)
    {
        if (!*g_defaultAssetName[newEntry.type] && newEntry.type != ASSET_TYPE_RAWFILE
            && newEntry.type != ASSET_TYPE_MAP_ENTS && newEntry.type != ASSET_TYPE_CUTSCENE
            && newEntry.type != ASSET_TYPE_SCENE_ANIMATION)
            DB_Error("Attempting to override asset '%s' from zone '%s' with zone '%s'", name,
                g_zoneNames[entry.zoneIndex].name, g_zoneNames[newEntry.zoneIndex].name);
        if (DB_GetEntryZoneFlags(newEntry) < DB_GetEntryZoneFlags(entry))
        {
            uint16_t *link = &entry.nextOverride;
            while (*link && DB_GetEntryZoneFlags(newEntry) < DB_GetEntryZoneFlags(g_assetEntryPool[*link]))
                link = &g_assetEntryPool[*link].nextOverride;
            newEntry.nextOverride = *link;
            *link = newIndex;
            return index;
        }
    }
    if (!allowOverride)
    {
        // The asset may be in use: the main thread links it in DB_PostLoadXZone.
        if (g_copyInfo.size() >= MAX_COPY_INFO)
            DB_Error("g_copyInfo exceeded");
        g_copyInfo.push_back(newIndex);
        return index;
    }
    if (entry.zoneIndex)
    {
        const size_t size = DB_GetXAssetHandler(entry.type).size;
        newEntry.nextOverride = entry.nextOverride;
        entry.nextOverride = newIndex;
        const std::vector<uint8_t> old((uint8_t *)entry.header, (uint8_t *)entry.header + size);
        const uint8_t oldZoneIndex = entry.zoneIndex;
        DB_CloneXAssetEntry(newEntry, &entry);
        memcpy(newEntry.header, old.data(), size);
        newEntry.zoneIndex = oldZoneIndex;
        return index;
    }
    --g_defaultAssetCount;
    DB_CloneXAssetEntry(newEntry, &entry);
    DB_FreeXAssetEntry(newIndex);
    return index;
}

void *DB_RegisterXAsset(XAssetType type, const void *asset, size_t size, const char *name)
{
    const XAssetHandler &handler = DB_GetXAssetHandler(type);
    if (size != handler.size || !handler.poolSize)
        Zone_Error("%s: %zu bytes, the pool has %zu", DB_GetXAssetTypeName(type), size, handler.size);
    if (!name)
        Zone_Error("%s without a name", DB_GetXAssetTypeName(type));
    DBWriteScope lock(g_dbLock);
    // ",name" stands for an asset of another zone.
    if (*name == ',')
    {
        uint16_t index = DB_FindXAssetEntry(type, name + 1);
        if (!index)
            index = DB_CreateDefaultEntry(type, name + 1);
        return g_assetEntryPool[index].header;
    }
    const uint16_t index = DB_AllocXAssetEntry(type, (uint8_t)g_zoneIndex);
    memcpy(g_assetEntryPool[index].header, asset, size);
    return g_assetEntryPool[DB_LinkXAssetEntry(index, false)].header;
}

// jb_mp_s: 0x103E0390
static void DB_UnloadXZone(uint32_t zoneIndex, bool createDefault)
{
    for (uint16_t &hash : db_hashTable)
    {
        uint16_t *link = &hash;
        while (*link)
        {
            const uint16_t index = *link;
            XAssetEntry &entry = g_assetEntryPool[index];
            const XAssetHandler &handler = DB_GetXAssetHandler(entry.type);
            if (entry.zoneIndex == zoneIndex)
            {
                if (handler.remove)
                    handler.remove(entry.header);
                if (entry.nextOverride)
                {
                    const uint16_t overrideIndex = entry.nextOverride;
                    XAssetEntry &below = g_assetEntryPool[overrideIndex];
                    DB_CloneXAssetEntry(below, &entry);
                    entry.nextOverride = below.nextOverride;
                    DB_FreeXAssetEntry(overrideIndex);
                }
                else
                {
                    const void *defaultHeader = createDefault ? DB_FindXAssetDefaultHeaderInternal(entry.type) : nullptr;
                    // The default itself may be what is being unloaded.
                    if (!defaultHeader || defaultHeader == entry.header)
                    {
                        *link = entry.nextHash;
                        DB_FreeXAssetEntry(index);
                        continue;
                    }
                    ++g_defaultAssetCount;
                    const char *name = DB_KeepName(handler.getName(entry.header));
                    entry.zoneIndex = 0;
                    memcpy(entry.header, defaultHeader, handler.size);
                    handler.setName(entry.header, name);
                }
            }
            uint16_t *overrideLink = &entry.nextOverride;
            while (*overrideLink)
            {
                const uint16_t overrideIndex = *overrideLink;
                XAssetEntry &below = g_assetEntryPool[overrideIndex];
                if (below.zoneIndex == zoneIndex)
                {
                    if (handler.remove)
                        handler.remove(below.header);
                    *overrideLink = below.nextOverride;
                    DB_FreeXAssetEntry(overrideIndex);
                }
                else
                {
                    overrideLink = &below.nextOverride;
                }
            }
            link = &entry.nextHash;
        }
    }
}

// Defaults that nothing asked for since the last DB_ReleaseXAssets go; the others lose the contents of an
// unloaded zone's default.
// jb_mp_s: 0x103E0240
static void DB_FreeUnusedResources()
{
    for (uint16_t &hash : db_hashTable)
    {
        uint16_t *link = &hash;
        while (*link)
        {
            const uint16_t index = *link;
            XAssetEntry &entry = g_assetEntryPool[index];
            if (entry.zoneIndex || entry.inUse)
            {
                link = &entry.nextHash;
                continue;
            }
            --g_defaultAssetCount;
            *link = entry.nextHash;
            DB_FreeXAssetEntry(index);
        }
    }
}

// jb_mp_s: 0x103DFE00
static void DB_FreeXZoneMemory(XZone *zone)
{
    DB_Print(16, "Unloaded fastfile %s\n", g_zoneNames[zone->index].name);
    Zone_FreeMemory(&zone->memory);
    g_zoneNames[zone->index] = XZoneName();
}

static void DB_BeginArchive()
{
    if (g_hooks.beginArchive)
        g_hooks.beginArchive();
}

static void DB_EndArchive()
{
    if (g_hooks.endArchive)
        g_hooks.endArchive();
}

// jb_mp_s: 0x103E1510
static void DB_PostLoadXZone()
{
    if (g_postLoaded)
        return;
    if (!g_copyInfo.empty())
    {
        DB_BeginArchive();
        {
            DBWriteScope lock(g_dbLock);
            for (const uint16_t index : g_copyInfo)
                DB_LinkXAssetEntry(index, true);
            g_copyInfo.clear();
        }
        DB_EndArchive();
    }
    g_postLoaded = true;
}

// The database thread's part of 0x103E17B0 and 0x103DDFF0.
static bool DB_TryLoadXFile(const PendingZone &pending)
{
    const char *base = g_hooks.basePath ? g_hooks.basePath() : ".";
    const char *language = g_hooks.languageFolder ? g_hooks.languageFolder() : "english";
    // SUQOS: DEVIATION - the DLL looks for patch_mp on the console's update drive first.
    const bool localized = pending.localized || !_stricmp(pending.name.c_str(), "patch_mp");
    std::string path = std::string(base) + "\\zone\\" + (localized ? std::string(language) + "\\" : std::string())
        + pending.name + ".ff";
    if (g_hooks.extraZoneFolder && GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        const std::string extra = g_hooks.extraZoneFolder() + "\\" + pending.name + ".ff";
        if (GetFileAttributesA(extra.c_str()) != INVALID_FILE_ATTRIBUTES)
            path = extra;
    }
    ZoneFile file(path.c_str());
    if (!file.IsOpen())
    {
        const bool expected = path.find("_load") != std::string::npos || !_stricmp(pending.name.c_str(), "patch_mp");
        DB_Print(10, "%s: Could not find zone '%s'\n", expected ? "WARNING" : "ERROR", path.c_str());
        return false;
    }

    XZone *zone;
    {
        DBWriteScope lock(g_dbLock);
        uint32_t index = 1;
        while (index <= MAX_ZONES && *g_zoneNames[index].name)
            ++index;
        if (index > MAX_ZONES)
            Zone_Error("Max zone count exceeded");
        snprintf(g_zoneNames[index].name, sizeof(g_zoneNames[index].name), "%s", pending.name.c_str());
        g_zoneNames[index].flags = pending.flags;
        g_zones.push_back(std::make_unique<XZone>());
        zone = g_zones.back().get();
        zone->index = (uint16_t)index;
        zone->flags = pending.flags;
        g_zoneIndex = index;
    }

    constexpr float FIRST_PART = 0.79905063f;
    const float progressBase = pending.flags & DB_ZONE_PROGRESS_SECOND ? FIRST_PART : 0.0f;
    const float progressEnd = pending.flags & DB_ZONE_PROGRESS_FIRST ? FIRST_PART : 1.0f;
    g_loadedSize = 0;
    // The DLL only follows zones of at least 1 MB. SUQOS: DEVIATION - 8 is the flag of our maps, see DB_LoadMapZone.
    constexpr int32_t followedFlags = 0x32 | 8;
    g_totalSize = (pending.flags & followedFlags) && file.GetFileSize() >= 0x100000 ? file.GetFileSize() : 0;
    g_progressBase = progressBase;
    g_progressScale = progressEnd - progressBase;
    file.SetProgress(&g_loadedSize);

    const XFileHeader header = file.ReadHeader();
    DB_InitStreams(header, &file, &zone->memory);
    Load_XAssetList(&file);
    char report[256];
    const ZoneResult result = DB_EndStreams(report, sizeof(report));
    DB_FreeStreams();
    if (result == ZoneResult::Bad)
        Zone_Error("Zone '%s' was not read exactly (%s)", pending.name.c_str(), report);
    DB_Print(10, "Loaded zone '%s'\n", pending.name.c_str());
    return true;
}

static void DB_DatabaseThread()
{
    SetThreadDescription(GetCurrentThread(), L"Database");
    for (;;)
    {
        std::vector<PendingZone> zones;
        {
            std::unique_lock lock(g_pendingMutex);
            g_pendingChanged.wait(lock, [] { return g_databaseStop || !g_pendingZones.empty(); });
            if (g_databaseStop)
                return;
            zones.swap(g_pendingZones);
        }
        for (const PendingZone &zone : zones)
        {
            // After an error the rest is not loaded: DB_SyncXAssets reports it.
            if (g_loadError.empty())
            {
                try
                {
                    DB_TryLoadXFile(zone);
                }
                catch (const std::exception &error)
                {
                    DB_FreeStreams();
                    g_loadError = error.what();
                }
            }
            --g_loadingAssets;
        }
    }
}

bool DB_IsLoading()
{
    return g_loadingAssets != 0;
}

// jb_mp_s: 0x103DDC80
float DB_GetLoadedFraction()
{
    const int64_t total = g_totalSize;
    float fraction = total ? (float)((double)g_loadedSize / (double)total) : 0.0f;
    fraction = fraction < 0.0f ? 0.0f : fraction > 1.0f ? 1.0f : fraction;
    return g_progressBase + g_progressScale * fraction;
}

// jb_mp_s: 0x103E1600
void DB_SyncXAssets()
{
    while (g_loadingAssets)
    {
        if (g_hooks.pumpWhileWaiting)
            g_hooks.pumpWhileWaiting();
        Sleep(1);
    }
    if (!g_loadError.empty())
    {
        std::string error;
        error.swap(g_loadError);
        DB_Error("%s", error.c_str());
    }
    DB_PostLoadXZone();
}

// jb_mp_s: 0x103E1CF0
void DB_LoadXAssets(const XZoneInfo *zoneInfo, uint32_t zoneCount, bool localized)
{
    if (!g_zoneInited)
    {
        g_zoneInited = true;
        DB_InitPools();
    }
    DB_SyncXAssets();

    int32_t freeFlags = 0;
    for (uint32_t i = 0; i < zoneCount; ++i)
        freeFlags |= zoneInfo[i].freeFlags;
    bool unload = false;
    for (const std::unique_ptr<XZone> &zone : g_zones)
        unload |= (zone->flags & freeFlags) != 0;
    if (unload)
    {
        if (g_hooks.unbindRenderer)
            g_hooks.unbindRenderer();
        DB_BeginArchive();
        {
            DBWriteScope lock(g_dbLock);
            // The newest first, in the order of the request.
            for (uint32_t i = 0; i < zoneCount; ++i)
                for (size_t zone = g_zones.size(); zone-- > 0;)
                    if (g_zones[zone]->flags & zoneInfo[i].freeFlags)
                        DB_UnloadXZone(g_zones[zone]->index, true);
            DB_FreeUnusedResources();
            for (size_t zone = g_zones.size(); zone-- > 0;)
            {
                if (!(g_zones[zone]->flags & freeFlags))
                    continue;
                DB_FreeXZoneMemory(g_zones[zone].get());
                g_zones.erase(g_zones.begin() + (ptrdiff_t)zone);
            }
        }
        DB_EndArchive();
    }

    // jb_mp_s: 0x103E1BD0
    std::vector<PendingZone> pending;
    for (uint32_t i = 0; i < zoneCount; ++i)
    {
        if (!zoneInfo[i].name)
            continue;
        if (g_zones.size() + pending.size() >= MAX_ZONES)
            DB_Error("Max zone count exceeded");
        DB_Print(16, "Loading fastfile %s\n", zoneInfo[i].name);
        pending.push_back({ zoneInfo[i].name, zoneInfo[i].allocFlags, localized });
    }
    if (pending.empty())
        return;
    if (!g_databaseThread.joinable())
        g_databaseThread = std::thread(DB_DatabaseThread);
    g_postLoaded = false;
    g_loadingAssets = (uint32_t)pending.size();
    {
        std::lock_guard lock(g_pendingMutex);
        g_pendingZones = std::move(pending);
    }
    g_pendingChanged.notify_one();
}

// jb_mp_s: 0x103E1700
void DB_ShutdownXAssets()
{
    if (g_databaseThread.joinable())
    {
        while (g_loadingAssets)
            Sleep(1);
        g_databaseStop = true;
        g_pendingChanged.notify_one();
        g_databaseThread.join();
        g_databaseStop = false;
    }
    g_loadError.clear();
    if (!g_zoneInited)
        return;
    if (g_hooks.unbindRenderer)
        g_hooks.unbindRenderer();
    DBWriteScope lock(g_dbLock);
    for (const uint16_t index : g_copyInfo)
        DB_FreeXAssetEntry(index);
    g_copyInfo.clear();
    g_postLoaded = true;
    for (size_t zone = g_zones.size(); zone-- > 0;)
        DB_UnloadXZone(g_zones[zone]->index, false);
    for (uint16_t &hash : db_hashTable)
    {
        while (hash)
        {
            const uint16_t index = hash;
            hash = g_assetEntryPool[index].nextHash;
            DB_FreeXAssetEntry(index);
        }
    }
    g_defaultAssetCount = 0;
    for (size_t zone = g_zones.size(); zone-- > 0;)
        DB_FreeXZoneMemory(g_zones[zone].get());
    g_zones.clear();
}

bool DB_IsZoneLoaded(const char *name)
{
    DBReadScope lock(g_dbLock);
    for (const std::unique_ptr<XZone> &zone : g_zones)
        if (!_stricmp(g_zoneNames[zone->index].name, name))
            return true;
    return false;
}

// jb_mp_s: 0x103DFEA0
static void DB_PrintMissing(XAssetType type, const char *name, uint32_t waited)
{
    if (waited > 100)
        DB_Print(10, "Waited %i msec for missing asset.\n", waited);
    if (type == ASSET_TYPE_SOUND)
        DB_Print(10, "Missing soundalias \"%s\".\n", name);
    else
        DB_Print(10, "Could not load %s \"%s\".\n", DB_GetXAssetTypeName(type), name);
}

// jb_mp_s: 0x103E1EE0
void *DB_FindXAssetHeader(XAssetType type, const char *name, bool createDefault)
{
    if (type == ASSET_TYPE_RAWFILE && g_hooks.replaceRawFile && !DB_IsDatabaseThread())
        if (const void *replacement = g_hooks.replaceRawFile(name))
            return (void *)replacement;
    uint32_t waited = 0;
    for (;;)
    {
        uint16_t index;
        {
            DBReadScope lock(g_dbLock);
            index = DB_FindXAssetEntry(type, name);
        }
        if (!index && type == ASSET_TYPE_DESTRUCTIBLEDEF)
            return nullptr;
        if (!index && type == ASSET_TYPE_LOCALIZE_ENTRY)
        {
            DB_Print(0, "Missing asset : name = '%s', type = ASSET_TYPE_LOCALIZE_ENTRY\n", name);
            return nullptr;
        }
        // A default may still be replaced by the zones that are loading.
        if (index && (g_assetEntryPool[index].zoneIndex || g_postLoaded || DB_IsDatabaseThread()))
        {
            g_assetEntryPool[index].inUse = true;
            if (waited)
                DB_Print(10, "Waited %i msec for asset '%s' of type '%s'.\n", waited, name, DB_GetXAssetTypeName(type));
            return g_assetEntryPool[index].header;
        }
        if (g_postLoaded || DB_IsDatabaseThread())
            break;
        if (!g_loadingAssets)
        {
            DB_SyncXAssets();
            continue;
        }
        if (g_hooks.pumpWhileWaiting)
            g_hooks.pumpWhileWaiting();
        Sleep(1);
        ++waited;
    }

    if (createDefault && waited)
        DB_PrintMissing(type, name, waited);
    if (type == ASSET_TYPE_PHYSCONSTRAINTS || type == ASSET_TYPE_RAWFILE || !createDefault)
        return nullptr;
    DBWriteScope lock(g_dbLock);
    uint16_t index = DB_FindXAssetEntry(type, name);
    if (!index)
        index = DB_CreateDefaultEntry(type, name);
    g_assetEntryPool[index].inUse = true;
    return g_assetEntryPool[index].header;
}

// jb_mp_s: 0x103DFC00
bool DB_IsXAssetDefault(XAssetType type, const char *name)
{
    DBReadScope lock(g_dbLock);
    const uint16_t index = DB_FindXAssetEntry(type, name);
    return !index || !g_assetEntryPool[index].zoneIndex;
}

// jb_mp_s: 0x103DFBA0
int32_t DB_GetAllXAssetOfType(XAssetType type, void **assets, int32_t maxCount)
{
    int32_t count = 0;
    DBReadScope lock(g_dbLock);
    for (const uint16_t hash : db_hashTable)
    {
        for (uint16_t index = hash; index; index = g_assetEntryPool[index].nextHash)
        {
            if (g_assetEntryPool[index].type != type)
                continue;
            if (assets && count < maxCount)
                assets[count] = g_assetEntryPool[index].header;
            ++count;
        }
    }
    return count;
}

// The DLL has a flag for materials alone, set by the functions of their pool (0x103DF090, 0x103DF0B0).
uint32_t DB_GetXAssetRevision(XAssetType type)
{
    return g_pools[type].revision;
}

// jb_mp_s: 0x103DFCA0
void DB_EnumXAssets(XAssetType type, void (*func)(void *asset, void *data), void *data, bool includeOverride)
{
    DBReadScope lock(g_dbLock);
    for (const uint16_t hash : db_hashTable)
    {
        for (uint16_t index = hash; index; index = g_assetEntryPool[index].nextHash)
        {
            if (g_assetEntryPool[index].type != type)
                continue;
            func(g_assetEntryPool[index].header, data);
            if (!includeOverride)
                continue;
            for (uint16_t below = g_assetEntryPool[index].nextOverride; below;
                 below = g_assetEntryPool[below].nextOverride)
                func(g_assetEntryPool[below].header, data);
        }
    }
}

// jb_mp_s: 0x103DF1E0
void DB_ReleaseXAssets()
{
    DB_SyncXAssets();
    DBWriteScope lock(g_dbLock);
    for (const uint16_t hash : db_hashTable)
        for (uint16_t index = hash; index; index = g_assetEntryPool[index].nextHash)
            g_assetEntryPool[index].inUse = false;
}

// jb_mp_s: 0x103E2280
void DB_ReplaceModel(const char *original, const char *replacement)
{
    void *to = DB_FindXAssetHeader(ASSET_TYPE_XMODEL, original);
    void *from = DB_FindXAssetHeader(ASSET_TYPE_XMODEL, replacement);
    const XAssetHandler &handler = DB_GetXAssetHandler(ASSET_TYPE_XMODEL);
    const char *name = handler.getName(to);
    memmove(to, from, handler.size);
    handler.setName(to, name);
}

DBStats DB_GetStats()
{
    DBStats stats{};
    DBReadScope lock(g_dbLock);
    stats.zones = (uint32_t)g_zones.size();
    stats.defaults = g_defaultAssetCount;
    for (const std::unique_ptr<XZone> &zone : g_zones)
        stats.zoneMemory += zone->memory.total;
    for (const uint16_t hash : db_hashTable)
    {
        for (uint16_t index = hash; index; index = g_assetEntryPool[index].nextHash)
        {
            ++stats.assets;
            ++stats.used[g_assetEntryPool[index].type];
            for (uint16_t below = g_assetEntryPool[index].nextOverride; below;
                 below = g_assetEntryPool[below].nextOverride)
                ++stats.overrides;
        }
    }
    return stats;
}

} // namespace qos
