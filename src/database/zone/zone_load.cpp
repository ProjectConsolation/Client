#include "zone_assets.h"

namespace qos
{

RegisterFn g_registerXAsset = DB_RegisterXAsset;

struct XAssetDisk
{
    int32_t type;
    DiskPtr header;
};
static_assert(sizeof(XAssetDisk) == 8);

struct XAssetListDisk
{
    int32_t stringCount;
    DiskPtr strings;
    int32_t assetCount;
    DiskPtr assets;
};
static_assert(sizeof(XAssetListDisk) == 16);

static const char *const g_assetNames[ASSET_TYPE_COUNT] = {
    "xmodelpieces", "physpreset", "physconstraints", "destructibledef", "xanim", "xmodel", "material", "techset",
    "image", "sound", "sndcurve", "col_map_sp", "col_map_mp", "com_map", "game_map_sp", "game_map_mp", "map_ents",
    "gfx_map", "lightdef", "ui_map", "font", "menufile", "menu", "localize", "weapon", "snddriverglobals", "fx",
    "impactfx", "aitype", "mptype", "character", "xmodelalias", "rawfile", "stringtable", "xmltree",
    "scene_animation", "cutscene", "custom_camera",
};

const char *DB_GetXAssetTypeName(int32_t type)
{
    return (uint32_t)type < ASSET_TYPE_COUNT ? g_assetNames[type] : "<bad asset type>";
}

// jb_mp_s: 0x103DD0A0
static void Load_XAssetHeader(int32_t type, DiskPtr *slot, void **header)
{
    switch (type)
    {
    case ASSET_TYPE_PHYSPRESET: Load_PhysPresetPtr(slot, (PhysPreset **)header); break;
    case ASSET_TYPE_PHYSCONSTRAINTS: Load_PhysConstraintsPtr(slot, (PhysConstraints **)header); break;
    case ASSET_TYPE_DESTRUCTIBLEDEF: Load_DestructibleDefPtr(slot, (DestructibleDef **)header); break;
    case ASSET_TYPE_XANIMPARTS: Load_XAnimPartsPtr(slot, (XAnimParts **)header); break;
    case ASSET_TYPE_XMODEL: Load_XModelPtr(slot, (XModel **)header); break;
    case ASSET_TYPE_MATERIAL: Load_MaterialHandle(slot, (Material **)header); break;
    case ASSET_TYPE_TECHNIQUE_SET: Load_MaterialTechniqueSetPtr(slot, (MaterialTechniqueSet **)header); break;
    case ASSET_TYPE_IMAGE: Load_GfxImagePtr(slot, (GfxImage **)header); break;
    case ASSET_TYPE_SOUND: Load_snd_alias_list_ptr(slot, (snd_alias_list_t **)header); break;
    case ASSET_TYPE_SOUND_CURVE: Load_SndCurvePtr(slot, (SndCurve **)header); break;
    case ASSET_TYPE_CLIPMAP:
    case ASSET_TYPE_CLIPMAP_PVS: Load_clipMap_ptr(slot, (clipMap_t **)header); break;
    case ASSET_TYPE_COMWORLD: Load_ComWorldPtr(slot, (ComWorld **)header); break;
    case ASSET_TYPE_GAMEWORLD_SP: Load_GameWorldSpPtr(slot, (GameWorldSp **)header); break;
    case ASSET_TYPE_GAMEWORLD_MP: Load_GameWorldMpPtr(slot, (GameWorldMp **)header); break;
    case ASSET_TYPE_MAP_ENTS: Load_MapEntsPtr(slot, (MapEnts **)header); break;
    case ASSET_TYPE_GFXWORLD: Load_GfxWorldPtr(slot, (GfxWorld **)header); break;
    case ASSET_TYPE_LIGHT_DEF: Load_GfxLightDefPtr(slot, (GfxLightDef **)header); break;
    case ASSET_TYPE_FONT: Load_FontHandle(slot, (Font_s **)header); break;
    case ASSET_TYPE_MENULIST: Load_MenuListPtr(slot, (MenuList **)header); break;
    case ASSET_TYPE_MENU: Load_menuDef_ptr(slot, (menuDef_t **)header); break;
    case ASSET_TYPE_LOCALIZE_ENTRY: Load_LocalizeEntryPtr(slot, (LocalizeEntry **)header); break;
    case ASSET_TYPE_WEAPON: Load_WeaponDefPtr(slot, (WeaponDef **)header); break;
    case ASSET_TYPE_FX: Load_FxEffectDefHandle(slot, (FxEffectDef **)header); break;
    case ASSET_TYPE_IMPACT_FX: Load_FxImpactTablePtr(slot, (FxImpactTable **)header); break;
    case ASSET_TYPE_RAWFILE: Load_RawFilePtr(slot, (RawFile **)header); break;
    case ASSET_TYPE_STRINGTABLE: Load_StringTablePtr(slot, (StringTable **)header); break;
    case ASSET_TYPE_XMLTREE: Load_XmlTreePtr(slot, (XmlTree **)header); break;
    case ASSET_TYPE_SCENE_ANIMATION: Load_SceneAnimResourcePtr(slot, (SceneAnimResource **)header); break;
    case ASSET_TYPE_CUTSCENE: Load_CutsceneResourcePtr(slot, (CutsceneResource **)header); break;
    case ASSET_TYPE_CUSTOM_CAMERA: Load_CustomCameraListPtr(slot, (CustomCameraList **)header); break;
    default:
        // The DLL reads nothing for these, and no stock zone has one.
        Zone_Error("asset type %d (%s) has no loader", type, DB_GetXAssetTypeName(type));
    }
}

int32_t g_zoneAssetIndex;
int32_t g_zoneAssetType;

// jb_mp_s: 0x103DDFF0 (from the asset list on), 0x103DDF10, 0x103DDF80
int32_t Load_XAssetList(ZoneReader *reader)
{
    // The list itself is read into a global, not into a block.
    XAssetListDisk list;
    reader->Read(&list, sizeof(list));

    g_zoneAssetIndex = -1;
    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_ScriptStringList(list.strings, list.stringCount);
    DB_PopStreamPos();

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    if (list.assets)
    {
        DB_AllocStreamPos(3);
        XAssetDisk *assets = Load_Disk<XAssetDisk>(list.assetCount);
        for (int32_t i = 0; i < list.assetCount; ++i)
        {
            g_zoneAssetIndex = i;
            g_zoneAssetType = assets[i].type;
            void *header;
            Load_XAssetHeader(assets[i].type, &assets[i].header, &header);
        }
    }
    DB_PopStreamPos();
    return list.assetCount;
}

} // namespace qos
