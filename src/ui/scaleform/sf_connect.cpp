#include "sf_connect.h"

#include <database/db_consolation.h>
#include <gfx_d3d/r_host.h>
#include <qcommon/com_base.h>
#include <qcommon/com_configure.h>
#include <stringed/stringed_hooks.h>
#include <client/cl_party.h>
#include <ui/ui_playlists.h>
#include <ui/ui_public.h>
#include <ui/scaleform/sf_public.h>

#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace qos
{

void SF_ConnectHost(GfxHost *gfxHost)
{
    SfHost host{};
    host.print = [](int32_t channel, const char *text) {
        if (!DB_UsesConsolation() || !strstr(text, "ActionScript command")) // the mod prints none of them
            base::Print(channel, "%s", text);
    };
    host.printWarning = [](int32_t channel, const char *text) { base::PrintWarning(channel, "%s", text); };
    host.error = [](const char *text) { throw std::runtime_error(text); };
    host.milliseconds = base::Milliseconds;
    host.gameFolder = base::GameFolder;
    host.languageIndex = [] { return (int32_t)base::Dvar_Number("loc_language"); };
    host.useConsolationMovies = DB_UsesConsolation;
    host.localizeMessage = [](const char *message) -> const char * {
        if (DB_UsesConsolation())
        {
            static const char *const texts[][2] = {
                { "MENU_WLGUIDE", "DISCORD" },
                { "MENU_WLGUIDE_INSTR", "Join the Discord for Project: Consolation updates!" },
                { "XBOXLIVE_XBOXLIVE", "PLAY ONLINE" },
                { "XBOXLIVE_XBOXLIVE_INSTR", "Play online multiplayer." },
            };
            for (const auto &[name, text] : texts)
                if (!strcmp(message, name))
                    return text;
        }
        return SEH_LocalizeTextMessage(message, "scaleform translator", LOCMSG_SAFE);
    };
    host.dvarIsString = [](const char *name) {
        const dvar_s *found = base::Dvar_Find(name);
        return found && base::Dvar_TypeOf(found) == base::DvarType::String;
    };
    host.dvarText = base::Dvar_Text;
    host.dvarEnumCount = [](const char *name) {
        const dvar_s *found = base::Dvar_Find(name);
        return found ? base::Dvar_EnumCount(found) : 0;
    };
    host.dvarEnumText = [](const char *name, int32_t index) {
        const dvar_s *found = base::Dvar_Find(name);
        return found ? base::Dvar_EnumName(found, index) : "";
    };
    host.setDvar = base::Dvar_SetText;
    host.addCommandText = base::Command_AddText;
    host.registerCommand = base::Command_Add;
    host.commandArgCount = base::Command_ArgCount;
    host.commandArg = base::Command_Arg;
    host.handleEvent = UI_ScaleformHandleEvent;
    // SUQOS: DEVIATION - Games for Windows Live is gone. The player always counts as signed in and online, as with the
    // Client mod's xlive.dll (xlive_XUserGetSigninState).
    host.isSignedIn = [] { return true; };
    host.isOnline = [] { return true; };
    host.isSystemUiActive = [] { return false; };
    host.isLobbyHost = Party_InLobby;
    host.isPartyHost = Party_InPrivateParty;
    host.uploadBitsPerSecond = [] { return 0; };
    host.playlistDescription = [](int32_t playlist) -> const char * { // jb_mp_s: 0x102E2C90
        return Playlist_IsLoaded() ? Playlist_Get(Playlist_GetId(playlist)).description : nullptr;
    };
    host.recommendedSetting = [](int32_t index, const char **name, const char **value) {
        static std::vector<std::pair<std::string, std::string>> settings;
        if (!index)
            settings = Com_GetRecommendedSettings();
        if (index < 0 || index >= (int32_t)settings.size())
            return false;
        *name = settings[(size_t)index].first.c_str();
        *value = settings[(size_t)index].second.c_str();
        return true;
    };
    if (!SF_SetHost(host))
        throw std::runtime_error("The movies miss a function of the engine");
    SF_FillGfxHost(gfxHost);
}

} // namespace qos
