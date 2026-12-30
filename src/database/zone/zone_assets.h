#pragma once

// What the asset families of the zone loader share. Each family owns its structs (load_<family>.h).

#include "zone_stream.h"

#include <cstdio>

namespace qos
{

// The order of the DLL's name table at 0x1055E3D8.
enum XAssetType : int32_t
{
    ASSET_TYPE_XMODELPIECES = 0,
    ASSET_TYPE_PHYSPRESET = 1,
    ASSET_TYPE_PHYSCONSTRAINTS = 2,
    ASSET_TYPE_DESTRUCTIBLEDEF = 3,
    ASSET_TYPE_XANIMPARTS = 4,
    ASSET_TYPE_XMODEL = 5,
    ASSET_TYPE_MATERIAL = 6,
    ASSET_TYPE_TECHNIQUE_SET = 7,
    ASSET_TYPE_IMAGE = 8,
    ASSET_TYPE_SOUND = 9,
    ASSET_TYPE_SOUND_CURVE = 10,
    ASSET_TYPE_CLIPMAP = 11,
    ASSET_TYPE_CLIPMAP_PVS = 12,
    ASSET_TYPE_COMWORLD = 13,
    ASSET_TYPE_GAMEWORLD_SP = 14,
    ASSET_TYPE_GAMEWORLD_MP = 15,
    ASSET_TYPE_MAP_ENTS = 16,
    ASSET_TYPE_GFXWORLD = 17,
    ASSET_TYPE_LIGHT_DEF = 18,
    ASSET_TYPE_UI_MAP = 19, // not loaded by the DLL
    ASSET_TYPE_FONT = 20,
    ASSET_TYPE_MENULIST = 21,
    ASSET_TYPE_MENU = 22,
    ASSET_TYPE_LOCALIZE_ENTRY = 23,
    ASSET_TYPE_WEAPON = 24,
    ASSET_TYPE_SNDDRIVER_GLOBALS = 25, // not loaded by the DLL
    ASSET_TYPE_FX = 26,
    ASSET_TYPE_IMPACT_FX = 27,
    ASSET_TYPE_AITYPE = 28,      // not loaded by the DLL
    ASSET_TYPE_MPTYPE = 29,      // not loaded by the DLL
    ASSET_TYPE_CHARACTER = 30,   // not loaded by the DLL
    ASSET_TYPE_XMODELALIAS = 31, // not loaded by the DLL
    ASSET_TYPE_RAWFILE = 32,
    ASSET_TYPE_STRINGTABLE = 33,
    ASSET_TYPE_XMLTREE = 34,
    ASSET_TYPE_SCENE_ANIMATION = 35,
    ASSET_TYPE_CUTSCENE = 36,
    ASSET_TYPE_CUSTOM_CAMERA = 37,
    ASSET_TYPE_COUNT = 38,
};

const char *DB_GetXAssetTypeName(int32_t type);

// Family "model"
struct XModelPieces;
struct PhysPreset;
struct PhysConstraints;
struct DestructibleDef;
struct XAnimParts;
struct XModel;
void Load_XModelPiecesPtr(DiskPtr *slot, XModelPieces **pieces);
void Load_PhysPresetPtr(DiskPtr *slot, PhysPreset **preset);
void Load_PhysConstraintsPtr(DiskPtr *slot, PhysConstraints **constraints);
void Load_DestructibleDefPtr(DiskPtr *slot, DestructibleDef **def);
void Load_XAnimPartsPtr(DiskPtr *slot, XAnimParts **parts);
void Load_XModelPtr(DiskPtr *slot, XModel **model);

// Family "render"
struct Material;
struct MaterialTechniqueSet;
struct GfxImage;
struct GfxLightDef;
struct Font_s;
struct GfxWorld;
void Load_MaterialHandle(DiskPtr *slot, Material **material);
void Load_MaterialTechniqueSetPtr(DiskPtr *slot, MaterialTechniqueSet **techniqueSet);
void Load_GfxImagePtr(DiskPtr *slot, GfxImage **image);
void Load_GfxLightDefPtr(DiskPtr *slot, GfxLightDef **lightDef);
void Load_FontHandle(DiskPtr *slot, Font_s **font);
void Load_GfxWorldPtr(DiskPtr *slot, GfxWorld **world);

// Family "world"
struct clipMap_t;
struct ComWorld;
struct GameWorldSp;
struct GameWorldMp;
struct MapEnts;
void Load_clipMap_ptr(DiskPtr *slot, clipMap_t **clipMap);
void Load_ComWorldPtr(DiskPtr *slot, ComWorld **world);
void Load_GameWorldSpPtr(DiskPtr *slot, GameWorldSp **world);
void Load_GameWorldMpPtr(DiskPtr *slot, GameWorldMp **world);
void Load_MapEntsPtr(DiskPtr *slot, MapEnts **mapEnts);

// Family "weapon" (with sound)
struct WeaponDef;
struct snd_alias_list_t;
struct SndCurve;
void Load_WeaponDefPtr(DiskPtr *slot, WeaponDef **weapon);
void Load_snd_alias_list_ptr(DiskPtr *slot, snd_alias_list_t **sound);
void Load_SndCurvePtr(DiskPtr *slot, SndCurve **curve);
// A sound that is only named in the zone and found when the data is used (SndAliasCustom).
// Reads the reference and leaves the name in *name.
void Load_SndAliasCustom(DiskPtr *slot, const char **name);

// Family "menu"
struct MenuList;
struct menuDef_t;
struct LocalizeEntry;
struct RawFile;
struct StringTable;
void Load_MenuListPtr(DiskPtr *slot, MenuList **menuList);
void Load_menuDef_ptr(DiskPtr *slot, menuDef_t **menu);
void Load_LocalizeEntryPtr(DiskPtr *slot, LocalizeEntry **localize);
void Load_RawFilePtr(DiskPtr *slot, RawFile **rawFile);
void Load_StringTablePtr(DiskPtr *slot, StringTable **table);

// Family "fx" (with xml, scene animations, cutscenes and cameras)
struct FxEffectDef;
struct FxImpactTable;
struct XmlTree;
struct SceneAnimResource;
struct CutsceneResource;
struct CustomCameraList;
void Load_FxEffectDefHandle(DiskPtr *slot, FxEffectDef **fx);
void Load_FxImpactTablePtr(DiskPtr *slot, FxImpactTable **table);
void Load_XmlTreePtr(DiskPtr *slot, XmlTree **tree);
void Load_SceneAnimResourcePtr(DiskPtr *slot, SceneAnimResource **anim);
void Load_CutsceneResourcePtr(DiskPtr *slot, CutsceneResource **cutscene);
void Load_CustomCameraListPtr(DiskPtr *slot, CustomCameraList **cameras);

// Keeps a loaded asset and returns where it now lives. name is the name the DLL files it under.
void *DB_RegisterXAsset(XAssetType type, const void *asset, size_t size, const char *name);
// Where DB_AddXAsset sends the assets: the registry, or a tool that only looks at one zone.
using RegisterFn = void *(*)(XAssetType type, const void *asset, size_t size, const char *name);
extern RegisterFn g_registerXAsset;
template <typename T>
T *DB_AddXAsset(XAssetType type, T *asset, const char *name)
{
    return (T *)g_registerXAsset(type, asset, sizeof(T), name);
}

// Prints the fields of one asset, for checking a layout by eye.
using DumpFn = void (*)(const void *asset, FILE *out);
void DB_SetDumpFunction(XAssetType type, DumpFn dump);

void Dump_RegisterModel();
void Dump_RegisterRender();
void Dump_RegisterWorld();
void Dump_RegisterWeapon();
void Dump_RegisterMenu();
void Dump_RegisterFx();

} // namespace qos
