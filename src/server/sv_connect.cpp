#include "sv_connect.h"

#include <client/cl_connect.h>
#include <client/cl_public.h>
#include <client/cl_scrn.h>
#include <database/db_connect.h>
#include <database/zone/zone_registry.h>
#include <gfx_d3d/r_rendercmds.h>
#include <qcommon/cm_public.h>
#include <qcommon/cm_world.h>
#include <qcommon/com_base.h>
#include <server/sv_public.h>
#include <ui/ui_public.h>

#include <windows.h>

#include <string>

namespace qos
{

static SVWorld MakeWorld()
{
    SVWorld world;
    world.load = [](const char *bspName, uint32_t *checksum) {
        CM_LoadMap(bspName, checksum);
        CM_LinkWorld();
    };
    world.pointCluster = [](const float *point) { return CM_LeafCluster(CM_PointLeafnum(point)); };
    world.clusterPVS = CM_ClusterPVS;
    world.isBoxInPVS = CM_IsBoxInPVS;
    return world;
}

static std::string s_endReason; // why the last game ended, for the menu
static bool s_gameHasEnded;

static void EndGame(const char *reason)
{
    s_endReason = reason ? reason : "";
    s_gameHasEnded = true;
}

static SVEngine MakeServerEngine()
{
    SVEngine engine;
    engine.syncThreads = R_SyncRenderThread;
    engine.loadLoadScreenZone = DB_LoadLoadScreen;
    engine.initLoad = UI_SetMap;
    engine.syncZones = DB_SyncXAssets;
    engine.clientMapLoading = CL_MapLoading;
    engine.clientShutdownAll = CL_StopGame;
    engine.restart = [] {}; // Com_Restart empties the hunk, which these systems do not use
    engine.clientStartHunkUsers = SCR_UpdateScreen;
    engine.loadMapZone = DB_LoadMapZone;
    engine.loadIngameMenus = [] { UI_LoadIngameMenus(0); };
    engine.clientDisconnect = CL_Disconnect;
    engine.shutdownInternal = EndGame;
    engine.sleep = [](int32_t milliseconds) { Sleep((DWORD)milliseconds); };
    engine.partySlot = [](const netadr_t &) { return -1; };
    engine.isPartyHost = [] { return false; };
    engine.partyClientJoined = [](int32_t, const netadr_t &, uint64_t, const char *, const char *, int32_t) {};
    engine.partyClientLeft = [](int32_t) {};
    engine.serverStopped = [] {};
    return engine;
}

void SV_ConnectEngine()
{
    SV_SetWorld(MakeWorld());
    SV_SetEngine(MakeServerEngine());
}

void SV_FinishEndedGame()
{
    if (!s_gameHasEnded)
        return;
    s_gameHasEnded = false;
    CL_StopGame();
    if (!s_endReason.empty())
        base::Print(0, "The game has ended: %s\n", s_endReason.c_str());
    UI_SetActiveMenu(0, UI_GetMenuScreen());
}

} // namespace qos
