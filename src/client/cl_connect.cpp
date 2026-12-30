#include "cl_connect.h"
#include "cl_console.h"

#include <gfx_d3d/r_cinematic.h>
#include <qcommon/com_frametime.h>
#include <qcommon/live_storage.h>

#include <aim_assist/aim_assist.h>
#include <gamepad/gamepad_connect.h>
#include <client/cl_events.h>
#include <client/cl_keys.h>
#include <client/cl_public.h>
#include <client/cl_scrn.h>
#include <database/db_connect.h>
#include <gfx_d3d/r_rendercmds.h>
#include <gfx_d3d/scene/r_scene.h>
#include <qcommon/com_base.h>
#include <qcommon/com_dvarwatch.h>
#include <server/net_host.h>
#include <server/net_session.h>
#include <server/net_udp.h>
#include <sound/snd_public.h>
#include <stringed/stringed_hooks.h>
#include <ui/ui_local.h>
#include <ui/ui_public.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>

namespace qos
{

// CL_ShutdownAll: everything that points into the old map
void CL_StopGame()
{
    CL_ShutdownCGame();
    if (SND_IsInitialized())
        SND_StopSounds(0);
    R_SyncRenderThread();
    R_UnloadWorld();
}

static CLEngine MakeClientEngine()
{
    CLEngine engine;
    engine.frameTime = Com_FrameTime;
    engine.updateMouse = CL_UpdateMouse;
    engine.timescale = Com_GetTimescale;
    engine.getKeyCatchers = Key_GetCatchers;
    engine.setKeyCatchers = Key_SetCatchers;
    engine.updateAim = AimAssist_UpdateMouseInput;
    engine.addGamepadMove = Gamepad_ApplyMove;
    engine.isGamepadInUse = Gamepad_IsInUse;
    engine.timeNudged = Con_TimeNudged;
    engine.timeJumped = Con_TimeJumped;
    engine.clearMessages = Con_ClearNotify;
    engine.stopSounds = [] {
        if (SND_IsInitialized())
            SND_StopSounds(0);
    };
    engine.fadeOutSounds = [] {
        if (SND_IsInitialized())
            SND_FadeAllSounds(0.0f, 500);
    };
    engine.closeMenus = [] {
        UI_CloseAllMenus();
        R_Cinematic_SuspendMenuVideo();
    };
    engine.openScoreboard = [](bool open) { // 0x102FD6B0, 0x102FD650
        if (open)
            UI_SetActiveMenu(0, UI_SCOREBOARD_MENU);
        else if (UI_IsScoreboardOpen())
            UI_SetActiveMenu(0, UI_NO_MENU);
    };
    engine.updateScreen = SCR_UpdateScreen;
    engine.loadLoadScreen = [](const char *map, const char *gametype) {
        UI_SetMap(map, gametype);
        DB_LoadLoadScreen(map);
    };
    engine.mapDisplayName = UI_GetMapDisplayName;
    engine.setMap = UI_SetMap;
    engine.restartForMap = CL_StopGame;
    engine.loadMapZone = DB_LoadMapZone;
    engine.localize = SEH_SafeTranslateString;
    engine.stopParty = [] {};
    engine.partyPacket = [](const netadr_t &, const NetArgs &, msg_t *) { return false; };
    engine.incomingVoice = [](int32_t, const uint8_t (&)[10]) {};
    engine.shouldSendVoice = [](int32_t) { return false; };
    engine.isMuted = [](int32_t) { return false; };
    engine.playerStats = LiveStorage_GetStatData;
    return engine;
}

void CL_ConnectEngine()
{
    CL_SetEngine(MakeClientEngine());
}

// At most four letters; no colours and no control characters. jb_mp_s: 0x1031DF00
static std::string CleanClanName(const char *name)
{
    std::string clean;
    for (; *name && clean.size() < sizeof(NetIdentity::clanAbbrev) - 1; ++name)
    {
        if (*name == '^')
            clean += ' ';
        else if ((uint8_t)*name >= ' ')
            clean += *name;
    }
    return clean;
}

// The name and the clan tag go to the server when they change. For the DLL they are of the profile of Xbox LIVE.
static void UpdateIdentityNames()
{
    NetIdentity identity = Net_GetIdentity();
    const char *const name = base::Dvar_Text("name");
    const std::string clan = CleanClanName(base::Dvar_Text("clanName"));
    const std::string shownName = std::string(*name ? name : "Player").substr(0, sizeof(identity.name) - 1);
    if (shownName == identity.name && clan == identity.clanAbbrev)
        return;
    Net_StrCpy(identity.name, shownName.c_str());
    Net_StrCpy(identity.clanAbbrev, clan.c_str());
    Net_SetIdentity(identity);
    base::Dvar_AddModifiedFlags(NET_DVAR_USERINFO);
}

// Made once and kept in the config: a number that means nothing, as the Client mod's xlive.dll does it (E000...).
void CL_SetIdentity()
{
    base::DvarDef def;
    def.name = "net_playerId";
    def.type = base::DvarType::String;
    def.flags = 1; // archive
    def.description = "The number of this player for other games";
    dvar_s *dvar = base::Dvar_Register(def);
    base::DvarValue value;
    base::Dvar_Read(dvar, &value);
    uint64_t id = value.string ? strtoull(value.string, nullptr, 16) : 0;
    if (!id)
    {
        std::random_device random;
        id = 0xE000000000000000ull | ((uint64_t)(random() & 0xFFFFFF) << 32) | random();
        char text[17];
        snprintf(text, sizeof(text), "%016llX", (unsigned long long)id);
        base::Dvar_SetText("net_playerId", text);
        base::Config_MarkChanged();
    }
    NetIdentity identity{};
    identity.xuid = id;
    identity.address.xuid = id;
    identity.address.portOnline = NET_SwapPort(NET_GamePort());
    for (size_t i = 0; i < sizeof(identity.address.machineId); ++i)
        identity.address.machineId[i] = (uint8_t)(id >> (8 * i));
    identity.natType = 1;
    Net_SetIdentity(identity);
    base::DvarDef clanName;
    clanName.name = "clanName";
    clanName.type = base::DvarType::String;
    clanName.description = "Your clan abbreviation";
    base::Dvar_Watch(clanName, [](const base::DvarValue &) { UpdateIdentityNames(); });
}

} // namespace qos
