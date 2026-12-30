// The commands of the Client mod's movies (consolation\scaleform). After menu_file.cpp of the mod.

#include "ui_consolation_connect.h"

#include <qcommon/com_base.h>

#include <cstring>

namespace qos
{

// The places a movie can go to. The mod's own menu files (csl_*) are not loaded here, only its movies.
static constexpr struct
{
    const char *name;
    const char *commands;
} s_menuRoutes[] = {
    { "options", "sf_open cmoptions\n" },
    { "stats", "sf_open mpaccompleads\n" },
    { "rules", "sf_open mpsysoptions\n" },
    { "main", "sf_open mpmainmenu\n" },
    { "host", "set csl_browser_online 0; nosplitscreen; xsignin; systemlink 1; splitscreen 0; xblive_rankedmatch 0; onlinegame 0; "
              "exec default_systemlink.cfg; set ui_mptype 1; sf_open mpsyssetup\n" },
    { "join", "set csl_browser_online 0; nosplitscreen; xsignin; systemlink 1; splitscreen 0; xblive_rankedmatch 0; onlinegame 0; "
              "exec default_systemlink.cfg; set ui_mptype 1; sf_open mpsysjoin\n" },
    { "browserlocal", "set csl_browser_online 0\n" },
    { "browseronline", "set csl_browser_online 1; sf_open mpsysjoin\n" },
};

static void MenuRoute_f()
{
    const char *const route = base::Command_ArgCount() == 2 ? base::Command_Arg(1) : "";
    if (!_stricmp(route, "browserback"))
    {
        base::Command_AddText(base::Dvar_Number("csl_browser_online") ? "sf_open mpxblivemain\n" : "sf_open mpmainmenu\n");
        return;
    }
    for (const auto &[name, commands] : s_menuRoutes)
    {
        if (!_stricmp(route, name))
        {
            base::Command_AddText(commands);
            return;
        }
    }
    base::Print(0, "usage: cslMenuRoute <options|host|join|stats|rules|main|browseronline|browserlocal|browserback>\n");
}

// The movie cslclantag: "prepare" fills its field, "apply_scaleform" takes the text of the field.
static void ClanTag_f()
{
    const char *const action = base::Command_ArgCount() > 1 ? base::Command_Arg(1) : "";
    if (!_stricmp(action, "prepare"))
    {
        base::Dvar_SetText("ui_clanTagInput", base::Dvar_Text("clanName"));
        base::Dvar_SetText("ui_clanTagAccepted", "0");
    }
    else if (!_stricmp(action, "apply_scaleform"))
    {
        base::Dvar_SetText("clanName", base::Dvar_Text("ui_clanTagInput"));
        base::Dvar_SetText("ui_clanTagAccepted", "1");
    }
    else
    {
        base::Print(0, "usage: csl_clantag <prepare|apply_scaleform>\n");
    }
}

void UI_AddConsolationCommands()
{
    base::Command_Add("cslMenuRoute", MenuRoute_f);
    base::Command_Add("csl_clantag", ClanTag_f);
}

} // namespace qos
