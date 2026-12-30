#include "cl_cinematic.h"

#include <client/cl_console.h>
#include <client/cl_public.h>
#include <gfx_d3d/r_cinematic.h>
#include <gfx_d3d/r_gfx.h>
#include <gfx_d3d/r_rendercmds.h>
#include <qcommon/com_base.h>
#include <sound/snd_public.h>
#include <ui/ui_public.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

namespace qos
{

static bool s_canSkip = true; // 0x1055320F

// jb_mp_s: 0x10454770
static void PlayCinematic(const char *name)
{
    constexpr uint32_t playbackFlags = 5;
    R_Cinematic_StartPlaybackNow(name, playbackFlags);
    UI_SetActiveMenu(0, 0);
    Con_ClearNotify();
    CL_SetCinematicState(true);
}

// jb_mp_s: 0x104546C0
static void StopCinematic()
{
    if (!s_canSkip && !R_Cinematic_IsFinished())
        return;
    R_Cinematic_StopPlayback();
    CL_SetCinematicState(false);
}

// jb_mp_s: 0x104547F0
static void CL_PlayCinematic_f()
{
    s_canSkip = true;
    const char *const name = base::Command_ArgCount() > 1 ? base::Command_Arg(1) : "";
    if (!*name)
    {
        base::Print(0, "No cinematic file specified: cinematic filename [1/2/3]\n");
        return;
    }
    if (!strncmp("legal", name, 5) || (!strncmp("atvi_treyarch", name, 13) && base::Dvar_Number("cin_firstRunDone") == 0))
        s_canSkip = false;
    if (base::Dvar_Number("cin_skipAllMovies") != 0)
    {
        base::Dvar_SetText("cin_skipAllMovies", "0");
        base::Dvar_SetText("nextmap", "");
        return;
    }
    PlayCinematic(name);
}

// jb_mp_s: 0x104548A0
static void CL_PlayUnskippableCinematic_f()
{
    CL_PlayCinematic_f();
    s_canSkip = false;
}

// jb_mp_s: 0x10442E80
static void CL_CinematicInGame_f()
{
    if (base::Command_ArgCount() == 2)
        R_Cinematic_StartPlayback(base::Command_Arg(1), 0);
    else
        base::Print(8, "Cinematic: command needs only \"filename\"\n");
}

// ---- the logo of the command bik: two pictures, one over the other ----

struct ClientLogo
{
    int32_t startTime;
    int32_t fadeIn, fadeOut, duration; // milliseconds
    Material *top, *bottom;
};
static ClientLogo s_logo; // 0x11255D7C

static int32_t LogoMilliseconds(int32_t arg)
{
    return (int32_t)std::lrint(strtod(base::Command_Arg(arg), nullptr) * 1000.0);
}

// jb_mp_s: 0x1031E5B0
static void CL_PlayLogo_f()
{
    if (base::Command_ArgCount() != 5)
    {
        base::Print(0, "USAGE: logo <image name> <fadein seconds> <full duration seconds> <fadeout seconds>\n");
        return;
    }
    const connstate_t state = CL_GetConnectionState();
    if (state == CA_CINEMATIC)
        StopCinematic();
    else if (state != CA_LOGO && state != CA_DISCONNECTED)
        return;
    CL_SetLogoState(true);
    UI_SetActiveMenu(0, 0);
    SND_StopSounds(SND_STOP_ALL);
    SND_FadeAllSounds(1.0f, 0);
    const std::string name = base::Command_Arg(1);
    s_logo.fadeIn = LogoMilliseconds(2);
    s_logo.fadeOut = LogoMilliseconds(4);
    s_logo.duration = LogoMilliseconds(3) + s_logo.fadeOut + s_logo.fadeIn;
    s_logo.top = Material_RegisterHandle((name + "1").c_str());
    s_logo.bottom = Material_RegisterHandle((name + "2").c_str());
    s_logo.startTime = base::Milliseconds() + 100;
}

// jb_mp_s: 0x1031D440
void CL_DrawLogo()
{
    const int32_t time = base::Milliseconds() - s_logo.startTime;
    float brightness = 1.0f;
    if (time < s_logo.fadeIn)
        brightness = (float)time / (float)s_logo.fadeIn;
    else if (time > s_logo.duration - s_logo.fadeOut)
        brightness = (float)(s_logo.duration - time) / (float)s_logo.fadeOut;
    brightness = std::clamp(brightness, 0.0f, 1.0f);
    const float color[4] = { brightness, brightness, brightness, 1.0f };
    const float width = (float)vidConfig.displayWidth, height = (float)vidConfig.displayHeight, split = height * 2.0f / 3.0f;
    R_AddCmdDrawStretchPic(0.0f, 0.0f, width, split, 0.0f, 0.0f, 1.0f, 1.0f, color, s_logo.top);
    R_AddCmdDrawStretchPic(0.0f, split, width, height - split, 0.0f, 0.0f, 1.0f, 1.0f, color, s_logo.bottom);
    if (time > s_logo.duration)
        CL_SetLogoState(false);
}

void CL_InitCinematics()
{
    base::Command_Add("bik", CL_PlayLogo_f);
    base::Command_Add("cinematic", CL_PlayCinematic_f);
    base::Command_Add("unskippablecinematic", CL_PlayUnskippableCinematic_f);
    base::Command_Add("cinematicingame", CL_CinematicInGame_f);
}

// jb_mp_s: 0x103F6830. Nothing in the DLL reads nextmap, so atvi_treyarch is never played.
void CL_PlayIntro()
{
    if (base::Base_IsUnattended())
        return;
    const bool isEu = base::Dvar_Number("notESRBRatings") != 0 && base::Dvar_Number("loc_language") <= 1;
    base::Command_AddText(isEu ? "cinematic legalEU\n" : "cinematic legal\n");
    base::Dvar_SetText("nextmap", "cinematic atvi_treyarch");
}

// jb_mp_s: 0x10454720, and in 0x103F9480
void CL_UpdateCinematic()
{
    if (CL_GetConnectionState() == CA_CINEMATIC && R_Cinematic_IsFinished())
        StopCinematic();
    if (CL_GetConnectionState() == CA_DISCONNECTED && !UI_IsFullscreen())
        UI_SetActiveMenu(0, UI_GetMenuScreen());
}

} // namespace qos
