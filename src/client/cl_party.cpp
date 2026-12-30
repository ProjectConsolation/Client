#include "cl_party.h"

#include <client/cl_public.h>
#include <qcommon/com_base.h>
#include <server/net_session.h>
#include <server/sv_public.h>
#include <ui/ui_local.h>

#include <algorithm>

namespace qos
{

static PartyService s_service;
static bool s_hasPrivateParty;
static bool s_hasLobby;

bool Party_InLobby()
{
    return s_hasLobby;
}

bool Party_InPrivateParty()
{
    return s_hasPrivateParty;
}

std::vector<std::string> Party_GetMembers(bool isLobby)
{
    if (isLobby ? !s_hasLobby : !s_hasPrivateParty)
        return {};
    const NetIdentity &identity = Net_GetIdentity();
    return { identity.clanAbbrev[0] ? "[" + std::string(identity.clanAbbrev) + "]" + identity.name : identity.name };
}

static std::string ReplacePartyText(const char *reference, const std::string &first, const std::string &second)
{
    std::string text = UI_SafeTranslateString(reference);
    for (const auto &[mark, value] : { std::pair("&&1", first), std::pair("&&2", second) })
        if (const size_t at = text.find(mark); at != std::string::npos)
            text.replace(at, 3, value);
    return text;
}

// jb_mp_s: 0x10323EE0, 0x10323E50
static void SetMapAndGameTypeText()
{
    int32_t length = 0;
    const char *const map = UI_GetMapDisplayNameFromPartialLoadNameMatch(base::Dvar_Text("ui_mapname"), &length);
    const std::string mapText = map ? map : "";
    base::Dvar_SetText("party_mapname", mapText.c_str());
    base::Dvar_SetText("ui_mapname_text", mapText.c_str());
    const std::string gameType = UI_SafeTranslateString(UI_GetGameTypeDisplayName(base::Dvar_Text("ui_gametype")));
    base::Dvar_SetText("party_gametype", gameType.c_str());
    base::Dvar_SetText("ui_gametype_text", gameType.c_str());
}

// jb_mp_s: 0x10306350, 0x1030C2C0
void Party_SetStateChanged()
{
    if (!s_hasLobby && !s_hasPrivateParty)
        return;
    const std::string count = std::to_string(Party_GetMembers(s_hasLobby).size());
    base::Dvar_SetText("party_lobbyPlayerCount", ReplacePartyText("MENU_LOBBYPLAYERCOUNT", count, base::Dvar_Text("party_maxplayers")).c_str());
    base::Dvar_SetText("party_partyPlayerCount", ReplacePartyText("MENU_PARTYPLAYERCOUNT", count, Net_GetIdentity().name).c_str());
    base::Dvar_SetText("party_hostname", Net_GetIdentity().name);
    SetMapAndGameTypeText();
}

// ---- starting and stopping ----

// jb_mp_s: 0x10306B60
static void MakePlayerHost()
{
    base::Dvar_SetText("party_vetoButtonVisible", "1");
    base::Dvar_SetText("party_vetoPassed", "0");
    base::Dvar_SetText("party_host", "1");
    base::Dvar_SetText("party_editingsettings", "0");
    base::Dvar_SetText("onlinegameandhost", "1");
    base::Dvar_SetText("onlineunrankedgameandhost", base::Dvar_Number("xblive_rankedmatch") != 0.0 ? "0" : "1");
}

// jb_mp_s: 0x10310310
static void StartPrivateParty_f()
{
    base::Dvar_SetText("xblive_rankedmatch", "0");
    s_hasLobby = false;
    s_hasPrivateParty = true;
    MakePlayerHost();
    Party_SetStateChanged();
}

// jb_mp_s: 0x10326930
static void StopParty()
{
    base::Print(16, "Calling Party_StopParty()\n");
    const bool wasHost = s_hasLobby;
    s_hasLobby = false;
    for (const char *const name : { "party_vetoButtonVisible", "party_vetoPassed", "party_host", "onlinegameandhost", "onlineunrankedgameandhost",
             "party_timerVisible" })
        base::Dvar_SetText(name, "0");
    base::Dvar_SetText("party_hostname", "");
    base::Dvar_SetText("party_lobbyPlayerCount", "");
    if (wasHost && !s_hasPrivateParty)
        base::Command_AddText("xstartprivateparty\n");
}

// jb_mp_s: 0x1030FF90
static void StopParty_f()
{
    base::Print(14, "CL_Live_StopParty was called, calling Party_StopParty\n");
    StopParty();
}

// jb_mp_s: 0x10310000
static void StopPrivateParty_f()
{
    base::Print(14, "CL_Live_StopPrivateParty was called, calling Party_StopParty\n");
    s_hasPrivateParty = false;
    if (!s_hasLobby)
        base::Dvar_SetText("party_host", "0");
}

// jb_mp_s: 0x10310070, 0x10308DB0
static void StartPartyHost_f()
{
    base::Print(14, "CL_Live_StartPartyHost() was called, calling Party_StopParty\n");
    StopParty();
    base::Dvar_SetText("onlineunrankedgameandhost", "1");
    if (base::Dvar_Number("xblive_privatematch") != 0.0)
        base::Dvar_SetText("xblive_rankedmatch", "0");
    base::Dvar_SetText("g_gametype", base::Dvar_Text("ui_gametype"));
    s_hasLobby = true;
    MakePlayerHost();
    Party_SetStateChanged();
}

// jb_mp_s: 0x103102C0, 0x103095C0
static void PartyGo_f()
{
    if (s_service.startMatch && s_service.startMatch())
        return;
    if (base::Dvar_Number("xblive_privatematch") == 0.0 && Party_GetMembers(true).size() != 1)
        return base::PrintError(16, "Error, you're trying to use xpartygo when you shouldn't.  This is only for private match.\n");
    if (!s_hasLobby)
    {
        base::PrintWarning(16, "xpartygo failed: party system is currently inactive\n");
        return;
    }
    base::Dvar_SetText("cg_thirdPerson", "0");
    base::Dvar_SetText("g_gametype", base::Dvar_Text("ui_gametype"));
    base::Dvar_SetText("sv_maxclients", base::Dvar_Text("party_maxplayers"));
    if (!SV_IsRunning())
        base::Command_AddText((std::string("map ") + base::Dvar_Text("ui_mapname") + "\n").c_str());
}

// jb_mp_s: 0x10323000
static void LeaveMatchLobby_f()
{
    if (s_service.cancelFindMatch)
        s_service.cancelFindMatch();
    base::Command_AddText("xstopparty\n");
    base::Command_AddText("xblive_privatematch 0\n");
}

void Party_SetService(const PartyService &service)
{
    s_service = service;
}

// jb_mp_s: 0x1040E7F0
void Party_ShowError(const char *text)
{
    base::PrintWarning(14, "%s\n", text);
    base::Dvar_SetText("com_errorTitle", "@MPUI_ERROR_TITLE");
    base::Dvar_SetText("com_errorMessage", text);
    base::Command_AddText("sf_open mpxblivemain\n");
}

// Without a service there is nobody to search. jb_mp_s: 0x103101B0
static void StartParty_f()
{
    StopParty();
    if (!s_service.findMatch || !s_service.findMatch())
        Party_ShowError("@XBOXLIVE_CANTJOINSESSION");
}

// jb_mp_s: 0x10325190
static void SelectPlaylist_f()
{
    base::Command_AddText("party_timerVisible 0 \n");
    base::Command_AddText("sv_privateclients 1\n");
    base::Command_AddText("xstartparty\n");
}

// ---- places for friends ----

static void SetPrivateSlots(int32_t count)
{
    const int32_t maxPlayers = (int32_t)base::Dvar_Number("party_maxplayers");
    const int32_t used = std::max((int32_t)Party_GetMembers(true).size(), 1);
    base::Dvar_SetText("sv_privateClientsForClients", std::to_string(std::clamp(count, used, std::max(maxPlayers, used))).c_str());
}

static int32_t GetPrivateSlots()
{
    return (int32_t)base::Dvar_Number("sv_privateClientsForClients");
}

void Party_AddCommands()
{
    base::Command_Add("xstartprivateparty", StartPrivateParty_f);
    base::Command_Add("xstopprivateparty", StopPrivateParty_f);
    base::Command_Add("xstartpartyhost", StartPartyHost_f);
    base::Command_Add("xstartparty", StartParty_f);
    base::Command_Add("xstopparty", StopParty_f);
    base::Command_Add("xpartygo", PartyGo_f);
    base::Command_Add("party_leavematchlobby", LeaveMatchLobby_f);
    base::Command_Add("selectplaylist", SelectPlaylist_f);
    base::Command_Add("migrate", [] { // jb_mp_s: 0x1031DDD0. The player is alone, so there is no other host to look for
        if (!Party_InLobby() && !Party_InPrivateParty())
            base::Print(14, "Found no party or lobby to migrate\n");
    });
    base::Command_Add("xsessionupdate", Party_SetStateChanged);        // jb_mp_s: 0x1030FB90
    base::Command_Add("xupdatepartystate", Party_SetStateChanged);     // jb_mp_s: 0x1030FAE0
    base::Command_Add("xupdatepartyhoststate", Party_SetStateChanged); // jb_mp_s: 0x1030FAD0
    base::Command_Add("xincprivateslots", [] { SetPrivateSlots(GetPrivateSlots() + 1); }); // jb_mp_s: 0x1030F280
    base::Command_Add("xdecprivateslots", [] { SetPrivateSlots(GetPrivateSlots() - 1); }); // jb_mp_s: 0x1030F2D0
    base::Command_Add("xtogprivateslots", [] {                                             // jb_mp_s: 0x1030F250
        const int32_t maxPlayers = (int32_t)base::Dvar_Number("party_maxplayers");
        SetPrivateSlots(GetPrivateSlots() == maxPlayers ? 0 : maxPlayers);
    });
}

} // namespace qos
