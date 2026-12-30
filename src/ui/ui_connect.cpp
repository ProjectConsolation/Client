#include "ui_connect.h"
#include "ui_ingame_settings.h"

#include <gamepad/gamepad_connect.h>
#include <cgame/cg_connect.h>
#include <client/cl_keys.h>
#include <client/cl_leaderboards.h>
#include <client/cl_party.h>
#include <client/cl_public.h>
#include <database/db_consolation.h>
#include <database/zone/zone_registry.h>
#include <gfx_d3d/r_gfx.h>
#include <gfx_d3d/r_init.h>
#include <gfx_d3d/r_rendercmds.h>
#include <cgame/cg_buyable_items.h>
#include <qcommon/com_base.h>
#include <qcommon/com_errors.h>
#include <qcommon/com_configure.h>
#include <qcommon/live_storage.h>
#include <server/net_host.h>
#include <server/net_session.h>
#include <sound/snd_public.h>
#include <stringed/stringed_hooks.h>
#include <ui/ui_consolation_connect.h>
#include <ui/ui_playlists.h>
#include <ui/ui_public.h>
#include <ui/scaleform/sf_public.h>
#include <win32/win_input.h>

#include <cfloat>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

static bool s_overstrike;

static UiSystemImports SystemImports()
{
    UiSystemImports sys{};
    sys.print = [](int32_t channel, const char *text) { base::Print(channel, "%s", text); };
    sys.printWarning = [](int32_t channel, const char *text) { base::PrintWarning(channel, "%s", text); };
    sys.printError = [](const char *text) { base::PrintError(0, "%s", text); };
    sys.error = [](int32_t code, const char *text) {
        if (code == UI_ERR_FATAL)
            throw FatalError(text);
        throw std::runtime_error(text);
    };
    sys.milliseconds = base::Milliseconds;
    sys.localize = SEH_StringEd_GetString;
    sys.addCommand = [](int32_t, const char *text) { base::Command_AddText(text); };
    sys.insertCommand = [](int32_t, const char *text) { base::Command_InsertText(text); };
    sys.executeNow = [](int32_t, int32_t, const char *text) { base::Command_ExecuteNow(text); };
    sys.commandArgCount = base::Command_ArgCount;
    sys.commandArg = base::Command_Arg;
    // No stock menu shows the list of profiles; the profile in use is com_playerProfile.
    sys.listProfiles = [](const char **names, int32_t maxCount) {
        if (maxCount > 0)
            names[0] = base::Dvar_Text("com_playerProfile");
        return maxCount > 0 ? 1 : 0;
    };
    sys.createProfile = [](const char *) { return false; };
    sys.deleteProfile = [](const char *) { return false; };
    sys.loadProfile = [](int32_t, const char *) {};
    sys.installedLanguage = SEH_GetInstalledLanguage;
    // jb_mp_s: 0x103F5B90
    sys.decimalSeparator = []() -> int32_t {
        switch ((int32_t)base::Dvar_Number("loc_language"))
        {
        case 1: case 2: case 3: case 4: case 6: case 7: case 14:
            return ',';
        default:
            return '.';
        }
    };
    return sys;
}

static UiDvarImports DvarImports()
{
    UiDvarImports dvar{};
    dvar.registerDvar = [](const UiDvarDef &def) {
        base::DvarDef engine;
        engine.name = def.name;
        engine.type = (base::DvarType)def.type;
        engine.flags = def.flags;
        engine.configFlags = def.flagsPC;
        engine.description = def.description ? def.description : "";
        const float minimum = def.minimum ? (float)atof(def.minimum) : -FLT_MAX;
        const float maximum = def.maximum ? (float)atof(def.maximum) : FLT_MAX;
        engine.floatMin = minimum;
        engine.floatMax = maximum;
        engine.intMin = def.minimum ? atoi(def.minimum) : INT32_MIN;
        engine.intMax = def.maximum ? atoi(def.maximum) : INT32_MAX;
        engine.reset.enabled = atoi(def.defaultValue) != 0;
        engine.reset.integer = atoi(def.defaultValue);
        engine.reset.string = def.defaultValue;
        sscanf_s(def.defaultValue, "%f %f %f %f", &engine.reset.vector[0], &engine.reset.vector[1],
            &engine.reset.vector[2], &engine.reset.vector[3]);
        base::Dvar_Register(engine);
    };
    dvar.exists = [](const char *name) { return base::Dvar_Find(name) != nullptr; };
    dvar.type = [](const char *name) {
        const dvar_s *found = base::Dvar_Find(name);
        return found ? (UiDvarType)base::Dvar_TypeOf(found) : UI_DVAR_STRING;
    };
    dvar.getString = base::Dvar_Text;
    dvar.getNumber = base::Dvar_Number;
    dvar.set = base::Dvar_SetText;
    dvar.enumCount = [](const char *name) {
        const dvar_s *found = base::Dvar_Find(name);
        return found ? base::Dvar_EnumCount(found) : 0;
    };
    dvar.enumString = [](const char *name, int32_t index) {
        const dvar_s *found = base::Dvar_Find(name);
        return found ? base::Dvar_EnumName(found, index) : "";
    };
    return dvar;
}

static UiKeyImports KeyImports()
{
    UiKeyImports key{};
    key.getCatchers = Key_GetCatchers;
    key.setCatchers = Key_SetCatchers;
    key.clearStates = [](int32_t) { Input_Clear(); };
    key.allowQuickMessageInput = Key_SetQuickMessageOpen;
    key.getOverstrikeMode = [](int32_t) { return s_overstrike; };
    key.setOverstrikeMode = [](int32_t, bool overstrike) { s_overstrike = overstrike; };
    key.getBinding = [](int32_t, int32_t number) { return Key_GetBinding(number); };
    key.setBinding = [](int32_t, int32_t number, const char *binding) { Key_SetBinding(number, binding); };
    key.keyName = [](int32_t number) {
        const char *const picture = Gamepad_KeyText(number);
        return picture ? picture : Key_DisplayName(number);
    };
    key.showsKey = Gamepad_ShowsKey;
    key.commandForDevice = Gamepad_CommandFor;
    key.setMousePosition = [](int32_t x, int32_t y) {
        POINT point = { x, y };
        if (GetForegroundWindow() == R_GetWindow() && ClientToScreen(R_GetWindow(), &point))
            SetCursorPos(point.x, point.y);
    };
    key.showCursor = [](bool) {}; // the window never shows the cursor of Windows
    return key;
}

static UiSoundImports SoundImports()
{
    UiSoundImports sound{};
    sound.playByName = [](int32_t localClientNum, const char *alias) {
        if (SND_IsInitialized())
            SND_PlayLocalSoundAliasByName(localClientNum, alias, SND_SYSTEM_UI);
    };
    sound.stopBus = [](const char *bus) {
        if (SND_IsInitialized())
            SND_StopSoundBus(0, bus);
    };
    sound.fadeAll = [](float volume, int32_t milliseconds) {
        if (SND_IsInitialized())
            SND_FadeAllSounds(volume, milliseconds);
    };
    return sound;
}

static UiRenderImports RenderImports()
{
    UiRenderImports render{};
    render.drawStretchPic = [](float x, float y, float w, float h, float s0, float t0, float s1, float t1,
                                const float *color, Material *material, int32_t) {
        R_AddCmdDrawStretchPic(x, y, w, h, s0, t0, s1, t1, color, material);
    };
    render.drawQuadPic = [](const float(*verts)[2], const float *color, Material *material) {
        R_AddCmdDrawQuadPic(verts, color, material);
    };
    render.drawText = [](const char *text, int32_t maxChars, Font_s *font, float x, float y, float xScale, float yScale,
                          float rotation, const float *color, int32_t style) {
        R_AddCmdDrawText(text, maxChars, font, x, y, xScale, yScale, rotation, color, style);
    };
    render.drawTextWithCursor = [](const char *text, int32_t maxChars, Font_s *font, float x, float y, float xScale,
                                    float yScale, float rotation, const float *color, int32_t style, int32_t cursorPos,
                                    int32_t cursorChar) {
        R_AddCmdDrawTextWithCursor(text, maxChars, font, x, y, xScale, yScale, rotation, color, style, cursorPos,
            (char)cursorChar);
    };
    render.textWidth = [](const char *text, int32_t maxChars, Font_s *font) { return R_TextWidth(text, maxChars, font); };
    render.textLineWrap = [](const char *text, int32_t bufferSize, int32_t pixels, Font_s *font, float scale) {
        return R_TextLineWrapPosition(text, bufferSize, pixels, font, scale);
    };
    render.registerMaterial = Material_RegisterHandle;
    render.registerFont = R_RegisterFont;
    render.loadedFraction = DB_GetLoadedFraction;
    render.displaySize = [](int32_t *width, int32_t *height, float *aspect) {
        R_GetDisplaySize(width, height);
        *aspect = vidConfig.aspectRatioWindow;
    };
    return render;
}

static UiClientImports ClientImports()
{
    UiClientImports client{};
    client.controllerIndex = [](int32_t) { return 0; };
    client.connectionState = [] { return 0; };
    client.configString = [](int32_t) { return ""; };
    client.scriptMainMenu = [] { return ""; };
    client.isIngame = [] { return false; };
    client.uiActiveOverride = [] { return false; };
    client.getStat = [](int32_t, int32_t stat) { return LiveStorage_GetStat(stat); };
    client.setStat = [](int32_t, int32_t stat, int32_t value) { LiveStorage_SetStat(stat, value); };
    client.isFlashbanged = [] { return false; };
    client.isScoped = [](int32_t) { return false; };
    client.isInKillcam = [] { return false; };
    client.isSelectingLocation = [] { return false; };
    client.isDead = [](int32_t) { return false; };
    client.nightvision = [](int32_t) { return false; };
    client.clipAmmo = [](int32_t) { return 0; };
    client.aimsJavelin = [](int32_t) { return false; };
    client.team = [](int32_t) { return 0; };
    client.teamName = [](int32_t) { return ""; };
    client.otherTeamName = [](int32_t) { return ""; };
    client.teamScore = [](int32_t) { return 0; };
    client.isWritingSave = [] { return false; };
    client.makeLoadout = CG_MakeLoadoutResponse;
    client.drawGameMessageWindow = [](int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, Font_s *, float,
                                       const float *, int32_t, int32_t, int32_t) {};
    client.ownerDraw = [](int32_t, const rectDef_s &, float, float, int32_t, int32_t, Font_s *, float, const float *,
                           Material *, int32_t, int32_t, const rectDef_s &) {};
    client.connectionInfo = [](int32_t *state, int32_t *packets, const char **server, const char **message) {
        *state = 0;
        *packets = 0;
        *server = "";
        *message = "";
    };
    client.isServerListPlayer = [](int32_t, char *, int32_t) { return false; };
    client.maxClients = [] { return 12; };
    return client;
}

// jb_mp_s: 0x10152860
static void MakeConnectText(const CLServerInfo &server, char (&text)[192])
{
    char address[73];
    NET_XnAddrToString(server.session.host, address);
    uint32_t key[4];
    uint32_t id[2];
    memcpy(key, &server.session.key, sizeof(key));
    memcpy(id, &server.session.id, sizeof(id));
    char nonce[17];
    Net_IdToString(server.nonce, nonce);
    snprintf(text, sizeof(text), "%s %08x%08x%08x%08x %08x%08x %i %i %s", address, key[0], key[1], key[2], key[3], id[0], id[1],
        server.publicSlots, server.privateSlots, nonce);
}

// What the list of the games in the local network shows
static UiServerListImports ServerImports()
{
    UiServerListImports servers{};
    servers.count = CL_GetServerCount;
    servers.get = [](int32_t index) -> const UiServerInfo * { // 0x103002A0
        static UiServerInfo buffers[4]; // two are compared at a time
        static uint32_t next;
        const CLServerInfo *const server = CL_GetServer(index);
        if (!server)
            return nullptr;
        UiServerInfo &info = buffers[next++ % std::size(buffers)];
        info = {};
        MakeConnectText(*server, info.address);
        snprintf(info.hostName, sizeof(info.hostName), "%s", server->hostName);
        snprintf(info.mapName, sizeof(info.mapName), "%s", server->mapName);
        snprintf(info.game, sizeof(info.game), "%s", server->game);
        snprintf(info.gameType, sizeof(info.gameType), "%s", server->gameType);
        info.clients = server->clients;
        info.maxClients = server->maxClients;
        info.ping = server->ping;
        info.minPing = server->minPing;
        info.maxPing = server->maxPing;
        return &info;
    };
    servers.isVisible = [](int32_t index) {
        const CLServerInfo *const server = CL_GetServer(index);
        return server && server->visible;
    };
    servers.setVisible = CL_SetServerVisible;
    servers.resetPings = [] {
        for (int32_t i = 0; i < CL_GetServerCount(); ++i)
            CL_GetServer(i)->ping = -1;
    };
    return servers;
}

// The name of the player with his clan tag, as the lists of the party show it
static const char *OwnListName()
{
    static char text[38];
    const char *const clan = Net_GetIdentity().clanAbbrev;
    if (*clan)
        snprintf(text, sizeof(text), "[%s]%s", clan, Net_GetIdentity().name);
    else
        snprintf(text, sizeof(text), "%s", Net_GetIdentity().name);
    return text;
}

// The owner draws of XLive: who is signed in. The others are of talking players, and parties, which are not here. jb_mp_s: 0x102DAE50, 0x102DAD90
static void DrawPartyOwnerDraw(int32_t, int32_t ownerDraw, const rectDef_s &rect, Font_s *font, float scale, const float *color,
    int32_t textStyle, int32_t)
{
    constexpr int32_t UI_LOGGED_IN_USER = 272, UI_USER_NAME = 276;
    constexpr int32_t UI_PLAYLIST_NAME = 274, UI_PLAYLIST_DESCRIPTION = 275;
    if (ownerDraw == UI_PLAYLIST_NAME || ownerDraw == UI_PLAYLIST_DESCRIPTION)
    {
        const Playlist &list = Playlist_Get(Playlist_GetSelectedId());
        const char *const listText = ownerDraw == UI_PLAYLIST_NAME ? list.name : list.description;
        if (Playlist_IsLoaded() && listText[0])
            UI_DrawText(&scrPlaceFull, listText, INT32_MAX, font, rect.x, rect.y, rect.horzAlign, rect.vertAlign, scale, color, textStyle);
        return;
    }
    if (ownerDraw != UI_LOGGED_IN_USER && ownerDraw != UI_USER_NAME)
        return;
    const char *text = UI_SafeTranslateString("XBOXLIVE_NOTSIGNEDIN");
    if (Net_GetIdentity().name[0])
    {
        text = ownerDraw == UI_USER_NAME ? OwnListName()
            : UI_ReplaceConversionString(UI_SafeTranslateString("XBOXLIVE_SIGNEDINAS"), Net_GetIdentity().name);
    }
    UI_DrawText(&scrPlaceFull, text, INT32_MAX, font, rect.x, rect.y, rect.horzAlign, rect.vertAlign, scale, color, textStyle);
}

constexpr int32_t FEEDER_LOBBY = 18;
constexpr int32_t FEEDER_LOCAL_PLAYERS = 22;
constexpr int32_t FEEDER_PRIVATE_PARTY = 25; // without a party the player alone

constexpr int32_t FEEDER_PLAYLISTS = 28;
constexpr int32_t FEEDER_BOARD = 30;

static std::vector<const UiGameTypeInfo *> FindOtherGameTypes()
{
    std::vector<const UiGameTypeInfo *> others;
    for (int32_t i = 0; i < uiGameTypeCount - 1; ++i) // the last one is menu
    {
        bool isKnown = false;
        for (int32_t j = 0; j < Playlist_GetGameTypeCount(); ++j)
            isKnown |= !_stricmp(Playlist_GetGameType(j).name, uiGameTypes[i].name);
        if (!isKnown)
            others.push_back(&uiGameTypes[i]);
    }
    return others;
}

static UiPartyImports PartyImports()
{
    UiPartyImports party{};
    party.inLobby = Party_InLobby;
    party.inPrivateParty = Party_InPrivateParty;
    party.isPrivatePartyHost = Party_InPrivateParty;
    party.isPrivatePartyHostInLobby = [] { return Party_InLobby() && Party_InPrivateParty(); };
    party.privatePartyMembers = [] { return (int32_t)Party_GetMembers(false).size(); };
    party.isPrivateMatch = [] { return base::Dvar_Number("xblive_privatematch") != 0.0; };
    party.isStartingOnline = [] { return false; };
    party.enterScreen = [](int32_t, int32_t) {};
    party.selectMember = [](int32_t, int32_t, bool) {};
    party.toggleMute = [](int32_t) {};
    party.showGamerCard = [](int32_t) {};
    party.canKick = [] { return false; };
    party.kick = [] {};
    party.selectedName = [] { return ""; };
    party.feederCount = [](int32_t, int32_t feeder) {
        int32_t count = feeder == FEEDER_LOCAL_PLAYERS || feeder == FEEDER_PRIVATE_PARTY;
        if (feeder == FEEDER_PLAYLISTS)
            return Playlist_GetCount();
        if (feeder == FEEDER_LOBBY)
            return (int32_t)Party_GetMembers(true).size();
        if (feeder == FEEDER_BOARD)
            return LB_GetRowCount(0);
        CG_GetStoreFeederCount((float)feeder, &count);
        return count;
    };
    party.feederText = [](int32_t client, itemDef_s *, int32_t feeder, int32_t index, int32_t column, Material **handle) {
        if (feeder == FEEDER_BOARD)
            return LB_GetText(client, index, column, handle);
        const bool isOwnName = (feeder == FEEDER_LOCAL_PLAYERS && !index) || feeder == FEEDER_PRIVATE_PARTY;
        if (feeder == FEEDER_PLAYLISTS && index >= 0 && index < Playlist_GetCount())
            return Playlist_Get(Playlist_GetId(index)).name;
        const char *text = isOwnName || (feeder == FEEDER_LOBBY && Party_InLobby()) ? OwnListName() : "";
        CG_GetStoreFeederText((float)feeder, index, (uint32_t)column, &text);
        return text;
    };
    party.feederSelection = [](int32_t, int32_t feeder, int32_t index) {
        if (feeder == FEEDER_PLAYLISTS) // jb_mp_s: in 0x102DC860
            base::Dvar_SetText("playlist", std::to_string(index < Playlist_GetCount() ? index : 0).c_str());
        else if (feeder == FEEDER_BOARD)
            LB_SelectRow(index);
    };
    party.feederIsSelf = [](int32_t, int32_t, int32_t) { return false; };
    party.feederTalkState = [](int32_t, int32_t, int32_t) -> const char * { return nullptr; };
    party.leaderboardType = LB_GetType;
    party.canUsePlaylist = [](int32_t, bool) { // jb_mp_s: 0x102D9770
        return Playlist_IsLoaded() && Playlist_Get(Playlist_GetSelectedId()).unlockXp <= 0;
    };
    party.clampCursor = [](int32_t localClientNum, itemDef_s *item) { // in 0x102DEE10
        if ((int32_t)item->special == FEEDER_BOARD)
        {
            if (listBoxDef_s *const listBox = Item_GetListBoxDef(item))
                LB_ClampCursor(Item_ListBox_Viewmax(item), &item->cursorPos[localClientNum], &listBox->startPos[localClientNum]);
            return true;
        }
        if ((int32_t)item->special != FEEDER_PLAYLISTS)
            return false;
        int32_t &cursor = item->cursorPos[localClientNum];
        const int32_t count = Playlist_GetCount();
        cursor = !count ? 0 : cursor < count ? (int32_t)base::Dvar_Number("playlist") : count - 1;
        return true;
    };
    party.ownerDraw = DrawPartyOwnerDraw;
    party.refreshLeaderboards = LB_Refresh;
    party.viewGamerCard = [] {};
    party.maxPlayers = [] { return 12; };
    // SUQOS: DEVIATION - game types that are in no playlist, such as those of players, follow.
    party.playlistGameTypeCount = [] {
        const int32_t count = Playlist_GetGameTypeCount();
        return count ? count + (int32_t)FindOtherGameTypes().size() : 0;
    };
    party.playlistGameType = [](int32_t index, const char **name, const char **displayName) {
        const int32_t count = Playlist_GetGameTypeCount();
        if (index < count)
        {
            *name = Playlist_GetGameType(index).name;
            *displayName = Playlist_GetGameType(index).displayName;
            return;
        }
        const std::vector<const UiGameTypeInfo *> others = FindOtherGameTypes();
        const UiGameTypeInfo &other = *others[(size_t)(index - count)];
        *name = other.name;
        *displayName = UI_SafeTranslateString(other.displayName);
    };
    return party;
}

// The settings of the graphics menu go to the best for this computer; they count when the player applies them.
// jb_mp_s: 0x103202D0
static void GetRecommended_f()
{
    for (const auto &[name, value] : Com_GetRecommendedSettings())
        base::Dvar_SetText(("ui_" + name).c_str(), value.c_str());
    base::Dvar_SetText("ui_showApply", "1");
    base::Dvar_SetText("ui_needVidRestart", "1");
}

// Those of the DLL's CL_Init (0x10320BE0) that open menus or change what they show.
void UI_AddCommands()
{
    UI_AddIngameSettingsCommands();
    Playlist_AddCommands();
    Party_AddCommands();
    base::Command_Add("toggleMenu", UI_ToggleMenu_f);
    base::Command_Add("openmenu", UI_OpenMenu_f);
    base::Command_Add("closemenu", UI_CloseMenu_f);
    base::Command_Add("uiscript", UI_RunScript_f);
    base::Command_Add("ui_enumeratesaved", [] {}); // empty in the DLL
    base::Command_Add("selectStringTableEntryInDvar", CL_SelectStringTableEntryInDvar_f);
    base::Command_Add("uisetmapfromdvars", UI_SetMapFromDvars);
    base::Command_Add("getRecommended", GetRecommended_f);
    // The screens of the movies that need a signed-in player wait for the answer. He always is. jb_mp_s: 0x1024BCF0, 0x1024BC40
    base::Command_Add("xsignin", [] { SF_AnswerScreen(true); });
    base::Command_Add("xsigninlive", [] { SF_AnswerScreen(true); });
    // The stock menus run these too. There is no split screen, and the store is read when its zone is loaded.
    for (const char *const name : { "nosplitscreen", "splitscreencontrols", "precacheweapons" })
        base::Command_Add(name, [] {});
}

// A menu that takes the place of another keeps what is shown and hidden; its items by their names. jb_mp_s: 0x103DF510
static void KeepMenuState(void *to, void *from, bool)
{
    constexpr int32_t WINDOW_HAS_FOCUS = 2;
    const auto *const old = (const menuDef_t *)to;
    auto *const menu = (menuDef_t *)from;
    std::copy_n(old->window.dynamicFlags, 4, menu->window.dynamicFlags);
    for (int32_t i = 0; i < menu->itemCount; ++i)
    {
        windowDef_t &window = menu->items[i]->window;
        for (int32_t &flags : window.dynamicFlags)
            flags &= ~WINDOW_HAS_FOCUS;
        for (int32_t k = 0; window.name && k < old->itemCount; ++k)
        {
            const windowDef_t &oldWindow = old->items[k]->window;
            if (!oldWindow.name || strcmp(oldWindow.name, window.name))
                continue;
            std::copy_n(oldWindow.dynamicFlags, 4, window.dynamicFlags);
            break;
        }
    }
}

void UI_ConnectImports()
{
    DB_SetXAssetFunctions(ASSET_TYPE_MENU, nullptr, KeepMenuState);
    UiImports imports{};
    imports.sys = SystemImports();
    imports.dvar = DvarImports();
    imports.key = KeyImports();
    imports.sound = SoundImports();
    imports.render = RenderImports();
    SF_FillMovieImports(&imports.movie);
    imports.client = ClientImports();
    CG_FillMenuImports(&imports.client);
    imports.servers = ServerImports();
    imports.party = PartyImports();
    if (!UI_SetImports(imports))
        throw std::runtime_error("The menus miss a function of the engine");
    UI_AddCommands();
    if (DB_UsesConsolation())
        UI_AddConsolationCommands();
}

} // namespace qos
