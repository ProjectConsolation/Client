#include "cl_mapview.h"

#include <database/db_connect.h>
#include <database/zone/zone_registry.h>
#include <gfx_d3d/r_gfx.h>
#include <gfx_d3d/r_init.h>
#include <gfx_d3d/r_rendercmds.h>
#include <gfx_d3d/scene/r_scene.h>
#include <qcommon/cm_public.h>
#include <qcommon/com_base.h>
#include <xanim/xanim_math.h>

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

namespace qos
{

static bool s_isViewing;
static float s_viewOrigin[3];
static float s_viewAngles[3];

// The first spawn point of the map's entities.
static bool FindSpawnPoint(const char *entities)
{
    for (const char *entity = strchr(entities, '{'); entity; entity = strchr(entity + 1, '{'))
    {
        const char *end = strchr(entity, '}');
        const std::string text(entity, end ? (size_t)(end - entity) : strlen(entity));
        const size_t name = text.find("\"classname\" \"mp_");
        const size_t origin = text.find("\"origin\" \"");
        if (name == std::string::npos || text.find("spawn", name) == std::string::npos || origin == std::string::npos)
            continue;
        if (sscanf_s(text.c_str() + origin, "\"origin\" \"%f %f %f", &s_viewOrigin[0], &s_viewOrigin[1], &s_viewOrigin[2]) != 3)
            continue;
        const size_t angles = text.find("\"angles\" \"");
        if (angles != std::string::npos)
            sscanf_s(text.c_str() + angles, "\"angles\" \"%f %f", &s_viewAngles[0], &s_viewAngles[1]);
        s_viewOrigin[2] += 60.0f; // the eyes of someone who stands
        return true;
    }
    return false;
}

void CL_StartMapView(const char *map)
{
    const XZoneInfo zone[] = { { map, 1, 0 } }; // beside the menus' zone: nothing leaves
    R_SyncRenderThread();
    DB_LoadZones(zone, 1, false);
    const std::string name = std::string("maps/mp/") + map + ".d3dbsp";
    uint32_t collisionChecksum = 0;
    CM_LoadMap(name.c_str(), &collisionChecksum);
    int32_t checksum = 0;
    R_LoadWorld(name.c_str(), &checksum);
    if (!FindSpawnPoint(CM_EntityString()))
        throw std::runtime_error("The map has no spawn point");
    base::Print(0, "Looking at %s from %.0f %.0f %.0f\n", map, s_viewOrigin[0], s_viewOrigin[1], s_viewOrigin[2]);
    s_isViewing = true;
}

bool CL_IsMapViewActive()
{
    return s_isViewing;
}

void CL_DrawMapView(int32_t time)
{
    R_BeginSceneFrame();
    R_ClearScene(0);
    GfxSceneView view;
    R_InitSceneView(&view, (int32_t)vidConfig.displayWidth, (int32_t)vidConfig.displayHeight, 65.0f);
    view.time = time;
    const float angles[3] = { s_viewAngles[0], s_viewAngles[1] + (float)(time % 36000) * 0.01f, 0.0f };
    memcpy(view.viewOrigin, s_viewOrigin, sizeof(view.viewOrigin));
    anim_math::AnglesToAxis(angles, view.viewAxis);
    R_RenderScene(&view);
}

} // namespace qos
