#include "r_assets.h"

#include "r_gfx.h"
#include "r_rendercmds.h"
#include "r_state.h"

#include "database/zone/zone_registry.h"
#include "scene/r_scene.h"

namespace qos
{

static void RemoveModel(void *model) // jb_mp_s: 0x103DFB10
{
    R_ReleaseModelBuffers((XModel *)model);
}

static void RemoveTechniqueSet(void *techniqueSet) // jb_mp_s: 0x103DF7D0
{
    Material_ReleaseTechniqueSet((MaterialTechniqueSet *)techniqueSet);
}

static void RemoveImage(void *image) // jb_mp_s: 0x103DF140
{
    Image_Release((GfxImage *)image);
}

// jb_mp_s: 0x103DF170
static void KeepTechniqueSet(void *to, void *from, bool)
{
    ((MaterialTechniqueSet *)from)->remappedTechniqueSet = (MaterialTechniqueSet *)to;
}

void R_ConnectAssets()
{
    DB_SetXAssetFunctions(ASSET_TYPE_XMODEL, RemoveModel, nullptr);
    DB_SetXAssetFunctions(ASSET_TYPE_TECHNIQUE_SET, RemoveTechniqueSet, KeepTechniqueSet);
    DB_SetXAssetFunctions(ASSET_TYPE_IMAGE, RemoveImage, nullptr);
}

void R_DisconnectAssets()
{
    for (const int32_t type : { ASSET_TYPE_XMODEL, ASSET_TYPE_TECHNIQUE_SET, ASSET_TYPE_IMAGE })
        DB_SetXAssetFunctions(type, nullptr, nullptr);
}

void R_UnbindAssets()
{
    R_SyncRenderThread();
    R_DisableSamplers();
}

} // namespace qos
