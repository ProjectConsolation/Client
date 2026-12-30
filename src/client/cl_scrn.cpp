#include "cl_scrn.h"

#include <botlib/bot_public.h>
#include <cgame/cg_connect.h>
#include <client/cl_cinematic.h>
#include <client/cl_gameconsole.h>
#include <client/cl_keys.h>
#include <client/cl_mapview.h>
#include <client/cl_overlay.h>
#include <client/cl_public.h>
#include <database/zone/zone_registry.h>
#include <gfx_d3d/r_cinematic.h>
#include <gfx_d3d/r_host.h>
#include <gfx_d3d/r_init.h>
#include <gfx_d3d/r_rendercmds.h>
#include <qcommon/com_base.h>
#include <sound/snd_public.h>
#include <ui/screen_placement.h>
#include <ui/ui_ingame_settings.h>
#include <ui/ui_public.h>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace qos
{

void SCR_SetupViewport()
{
    int32_t width, height;
    R_GetDisplaySize(&width, &height);
    scrDisplay.width = (uint32_t)width;
    scrDisplay.height = (uint32_t)height;
    scrDisplay.aspectRatioDisplayPixel = 1.0f;
    ScrPlace_SetupViewport(&scrPlaceView[0], width, height);
    ScrPlace_SetupViewport(&scrPlaceFull, width, height);
    ScrPlace_SetupUnsafeViewport(width, height);
}

// ^8 and ^9 in a text: the own team and the other. The renderer reads them on its own thread.
static std::atomic<uint32_t> s_teamColors[2] = { 0xFFFFFFFFu, 0xFFFFFFFFu }; // 0x10E291B8, 0x10E291B4: red is the lowest byte

// jb_mp_s: 0x103026D0
static void UpdateTeamColors()
{
    static const char *const names[2] = { "g_TeamColor_MyTeam", "g_TeamColor_EnemyTeam" };
    for (int32_t i = 0; i < 2; ++i)
    {
        const dvar_s *const dvar = base::Dvar_Find(names[i]);
        const bool isColor = dvar && base::Dvar_TypeOf(dvar) == base::DvarType::Color;
        base::DvarValue value;
        if (isColor)
            base::Dvar_Read(dvar, &value);
        uint32_t packed = 0xFF000000u;
        for (int32_t j = 0; j < 3; ++j)
            packed |= (uint32_t)(isColor ? std::lrint(std::clamp(value.vector[j], 0.0f, 1.0f) * 255.0f) : 255) << j * 8;
        s_teamColors[i] = packed;
    }
    g_gfxHost.getTeamColor = [](int32_t index) -> uint32_t {
        return index == 8 || index == 9 ? s_teamColors[index - 8].load() : 0xFFFFFFFFu;
    };
}

// jb_mp_s: 0x1031DE40, inlined in 0x10311F70 and 0x103C7960
void CL_UpdateSound()
{
    SND_PlayFXSounds();
    SND_StopOldLoopingSounds();
    SND_Update();
}

// The picture of the map that loads. The menus of the old game end with it. jb_mp_s: 0x1044F670
static void CG_DrawInformation()
{
    if (CL_IsNewMapAwaited())
    {
        CG_CloseScriptMenu(0, false);
        UI_CloseAllMenus();
        if (SND_IsInitialized())
            SND_StopSounds(SND_STOP_ALL);
    }
    if (DB_GetLoadedFraction() > 0.0f)
        UI_DrawMapLevelshot(0);
}

// jb_mp_s: 0x10454720; behind the menus 0x102DBB90, the videos that stream_video asks for
static void DrawVideo()
{
    if (R_Cinematic_IsNextReady())
        R_Cinematic_StartNextPlayback();
    if (R_Cinematic_IsFinished())
        R_Cinematic_StopPlayback();
    if (R_Cinematic_IsInProgress())
        R_Cinematic_DrawFullScreen();
}

// in 0x102DFB60
static void RefreshMenus()
{
    if (CL_GetConnectionState() == CA_DISCONNECTED)
        R_Cinematic_ResumeMenuVideo();
    DrawVideo();
    UI_Refresh(0);
}

// jb_mp_s: 0x10311BC0, 0x103119A0
static void DrawMenus(connstate_t state, bool hasGameView)
{
    const auto haveKeys = [] { return (Key_GetCatchers() & KEYCATCH_UI) != 0; };
    // Without a game the keys are always for the menus. In CL_Frame (0x1031FA80), 0x1031CDE0
    if (state == CA_DISCONNECTED || UI_IsFullscreen())
        Key_SetCatchers(Key_GetCatchers() | KEYCATCH_UI);
    if (hasGameView)
    {
        // In a match the menus are only there while they have the keys.
        if (haveKeys() || UI_IsScoreboardOpen())
        {
            RefreshMenus();
            CG_DrawScoreboard();
        }
        return;
    }
    // A menu that covers the screen covers the loading picture, too.
    if (!UI_IsFullscreen())
    {
        if (state == CA_DISCONNECTED && SND_IsInitialized())
            SND_StopSounds(SND_STOP_ALL);
        if (state >= CA_CHALLENGING && state < CA_ACTIVE)
        {
            RefreshMenus();
            CG_DrawInformation();
            UI_DrawConnectScreen(0);
            return;
        }
    }
    if (haveKeys())
        RefreshMenus();
}

void SCR_DrawScreen(int32_t time)
{
    UpdateTeamColors();
    UI_UpdateTime(time);
    R_BeginFrame();
    SND_InitFXSounds();
    bool hasView = CL_IsMapViewActive();
    if (hasView)
        CL_DrawMapView(time);
    const bool hasGameView = !hasView && CG_DrawGameView();
    hasView |= hasGameView;
    if (!hasGameView)
        CL_UpdateSound();
    R_AddCmdProjectionSet2D();
    // jb_mp_s: 0x103119A0. The 2D commands come after the 3D views: this would erase them.
    const connstate_t state = CL_GetConnectionState();
    if (!hasView && state != CA_ACTIVE)
        R_AddCmdClearScreen(1.0f);
    if (state == CA_CINEMATIC)
        DrawVideo();
    if (state == CA_LOGO)
        CL_DrawLogo();
    if (!CL_IsMapViewActive())
    {
        UI_UpdateIngameSettings();
        DrawMenus(state, hasGameView);
    }
    if (state == CA_ACTIVE)
        Bots_DrawOverlay();
    CL_DrawOverlay();
    Console_Draw();
}

// jb_mp_s: 0x10312260
void SCR_UpdateScreen()
{
    if (!R_IsRegistered())
        return;
    constexpr int32_t interval = 33;
    static bool s_isUpdating; // 0x11A76357
    static int32_t s_lastTime;
    const connstate_t state = CL_GetConnectionState();
    const int32_t now = base::Milliseconds();
    if (s_isUpdating || state < CA_CONNECTING || state >= CA_ACTIVE || now - s_lastTime < interval)
        return;
    s_isUpdating = true;
    s_lastTime = now;
    SCR_DrawScreen(now);
    R_EndFrame();
    // Whoever loads goes on with changing what the picture is made of
    R_SyncRenderThread();
    s_isUpdating = false;
}

} // namespace qos
