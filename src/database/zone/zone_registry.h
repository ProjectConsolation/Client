#pragma once

// The loaded assets: pools, names, overrides between zones, and loading and unloading of zones.
// It knows nothing of the renderer, sound or game: they connect through DBHooks.

#include "zone_assets.h"

#include <string>

namespace qos
{

// What the registry must know about an asset type. The table is in zone_asset_handlers.cpp.
struct XAssetHandler
{
    size_t size;        // of the 64-bit struct
    uint32_t poolSize;  // 0: the DLL does not load this type
    const char *(*getName)(const void *asset);
    void (*setName)(void *asset, const char *name);
    // Before an asset leaves: gives back what the engine made for it.
    void (*remove)(void *asset);
    // Before to gets the contents of from: carries over what must survive an override.
    void (*dynamicClone)(void *to, void *from, bool fromDefault);
};
const XAssetHandler &DB_GetXAssetHandler(int32_t type);
// Before the first zone is loaded. Null for what a type does not need. jb_mp_s: 0x1055EB90, 0x1055EC28
void DB_SetXAssetFunctions(int32_t type, void (*remove)(void *asset), void (*dynamicClone)(void *to, void *from, bool fromDefault));

struct XZoneInfo
{
    const char *name;
    int32_t allocFlags;
    int32_t freeFlags;
};

enum DBZoneFlags : int32_t
{
    // The loading bar: 0x10 marks the first part (up to 0.799) and 0x20 the second part of a two-zone load.
    DB_ZONE_PROGRESS_FIRST = 0x10,
    DB_ZONE_PROGRESS_SECOND = 0x20,
};

struct DBHooks
{
    void (*print)(int channel, const char *text) = nullptr;
    // Must not return.
    void (*error)(const char *text) = nullptr;
    const char *(*basePath)() = nullptr;       // folder with zone\, without a trailing slash
    const char *(*languageFolder)() = nullptr; // "english"
    // Around a change of assets that are in use: stop the renderer, keep the playing sounds, dobjs and effects.
    void (*beginArchive)() = nullptr;
    void (*endArchive)() = nullptr;
    // Before zones are unloaded: drop all bound textures and buffers.
    void (*unbindRenderer)() = nullptr;
    // While the main thread waits for the loader: window messages.
    void (*pumpWhileWaiting)() = nullptr;
    // SUQOS: DEVIATION - for the files of the Client mod. The folder with the zones that are not in zone\.
    std::string (*extraZoneFolder)() = nullptr;
    // The raw file to use in place of the named one, or null.
    const void *(*replaceRawFile)(const char *name) = nullptr;
};
void DB_SetHooks(const DBHooks &hooks);

// Unloads the zones named by the freeFlags, then loads the named zones on the database thread.
// localized: from zone\<language>\ instead of zone\. (The DLL's argument, often called "sync", means this.)
void DB_LoadXAssets(const XZoneInfo *zoneInfo, uint32_t zoneCount, bool localized);
// Waits for the database thread and links the assets that replace others. Main thread only.
void DB_SyncXAssets();
void DB_ShutdownXAssets();
bool DB_IsLoading();
float DB_GetLoadedFraction();
bool DB_IsZoneLoaded(const char *name);

// The asset, waiting for it while zones load. A missing one gives the type's default,
// or null for the types that have none.
void *DB_FindXAssetHeader(XAssetType type, const char *name, bool createDefault = true);
template <typename T>
T *DB_FindXAsset(XAssetType type, const char *name)
{
    return (T *)DB_FindXAssetHeader(type, name);
}
bool DB_IsXAssetDefault(XAssetType type, const char *name);
int32_t DB_GetAllXAssetOfType(XAssetType type, void **assets, int32_t maxCount);
// Changes with every asset of the type that comes or goes.
uint32_t DB_GetXAssetRevision(XAssetType type);
void DB_EnumXAssets(XAssetType type, void (*func)(void *asset, void *data), void *data, bool includeOverride);
void DB_ReleaseXAssets();
// Puts the contents of one model into another, under the old name.
void DB_ReplaceModel(const char *original, const char *replacement);

struct DBStats
{
    uint32_t zones;
    uint32_t assets;
    uint32_t defaults;
    uint32_t overrides;
    size_t zoneMemory;
    uint32_t used[ASSET_TYPE_COUNT];
};
DBStats DB_GetStats();

} // namespace qos
