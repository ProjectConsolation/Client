#include "load_fx.h"
#include "load_menu.h"
#include "load_model.h"
#include "load_render.h"
#include "load_weapon.h"
#include "load_world.h"
#include "zone_registry.h"

#include <cstddef>

namespace qos
{

// Nearly every asset starts with its name.
template <size_t NameOffset>
static const char *GetName(const void *asset)
{
    return *(const char *const *)((const uint8_t *)asset + NameOffset);
}

template <size_t NameOffset>
static void SetName(void *asset, const char *name)
{
    *(const char **)((uint8_t *)asset + NameOffset) = name;
}

template <typename T, size_t NameOffset = 0>
static constexpr XAssetHandler MakeHandler(uint32_t poolSize)
{
    return { sizeof(T), poolSize, GetName<NameOffset>, SetName<NameOffset>, nullptr, nullptr };
}

static constexpr XAssetHandler NOT_LOADED = { 0, 0, nullptr, nullptr, nullptr, nullptr };

// Pool sizes: 0x1055E800.
static XAssetHandler g_assetHandlers[ASSET_TYPE_COUNT] = {
    MakeHandler<XModelPieces>(64),
    MakeHandler<PhysPreset>(128),
    MakeHandler<PhysConstraints>(64),
    MakeHandler<DestructibleDef>(64),
    MakeHandler<XAnimParts>(4096),
    MakeHandler<XModel>(640),
    MakeHandler<Material>(1626),
    MakeHandler<MaterialTechniqueSet>(1024),
    MakeHandler<GfxImage, offsetof(GfxImage, name)>(2800),
    MakeHandler<snd_alias_list_t>(10000),
    MakeHandler<SndCurve>(64),
    MakeHandler<clipMap_t>(1),
    MakeHandler<clipMap_t>(1),
    MakeHandler<ComWorld>(1),
    MakeHandler<GameWorldSp>(1),
    MakeHandler<GameWorldMp>(1),
    MakeHandler<MapEnts>(2),
    MakeHandler<GfxWorld>(1),
    MakeHandler<GfxLightDef>(32),
    NOT_LOADED, // ui_map
    MakeHandler<Font_s>(32),
    MakeHandler<MenuList>(128),
    MakeHandler<menuDef_t>(256),
    MakeHandler<LocalizeEntry, offsetof(LocalizeEntry, name)>(6144),
    MakeHandler<WeaponDef>(256),
    NOT_LOADED, // snddriverglobals
    MakeHandler<FxEffectDef>(340),
    MakeHandler<FxImpactTable>(4),
    NOT_LOADED, // aitype
    NOT_LOADED, // mptype
    NOT_LOADED, // character
    NOT_LOADED, // xmodelalias
    MakeHandler<RawFile>(1024),
    MakeHandler<StringTable>(5),
    MakeHandler<XmlTree, offsetof(XmlTree, name)>(1024),
    MakeHandler<SceneAnimResource>(2048),
    MakeHandler<CutsceneResource>(2048),
    MakeHandler<CustomCameraList>(32),
};

const XAssetHandler &DB_GetXAssetHandler(int32_t type)
{
    return g_assetHandlers[type];
}

void DB_SetXAssetFunctions(int32_t type, void (*remove)(void *asset), void (*dynamicClone)(void *to, void *from, bool fromDefault))
{
    g_assetHandlers[type].remove = remove;
    g_assetHandlers[type].dynamicClone = dynamicClone;
}

} // namespace qos
