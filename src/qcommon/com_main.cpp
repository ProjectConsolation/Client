// The program's start, frame loop and end: it connects the systems of src with each other and with the base.
// Order: docs/CORE_BOOT.md.

#include "com_main.h"

#include "com_consolation.h"
#include "com_frametime.h"
#include "live_storage.h"

#include <DynEntity/dynentity_connect.h>
#include <EffectsCore/fx_connect.h>
#include <discord/discord_connect.h>
#include <bgame/bg_animtree.h>
#include <bgame/bg_connect.h>
#include <cgame/cg_buyable_items.h>
#include <cgame/cg_connect.h>
#include <client/cl_leaderboards.h>
#include <client/cl_cinematic.h>
#include <client/cl_connect.h>
#include <client/cl_console.h>
#include <client/cl_events.h>
#include <botlib/bot_public.h>
#include <client/cl_gameconsole.h>
#include <client/cl_overlay.h>
#include <client/cl_progression.h>
#include <client/cl_keys.h>
#include <client/cl_mapview.h>
#include <client/cl_message.h>
#include <client/cl_public.h>
#include <client/cl_scrn.h>
#include <database/db_connect.h>
#include <database/db_consolation.h>
#include <database/db_loosefiles.h>
#include <database/zone/zone_registry.h>
#include <game/g_public.h>
#include <gamepad/gamepad_connect.h>
#include <gfx_d3d/r_assets.h>
#include <gfx_d3d/r_connect.h>
#include <gfx_d3d/r_init.h>
#include <gfx_d3d/r_rendercmds.h>
#include <gfx_d3d/r_screenshot.h>
#include <gfx_d3d/scene/r_scene.h>
#include <ik/ik_connect.h>
#include <physics/phys_connect.h>
#include <qcommon/cm_connect.h>
#include <qcommon/com_dvar_rest.h>
#include <qcommon/com_base.h>
#include <qcommon/com_errors.h>
#include <qcommon/com_commands.h>
#include <qcommon/com_playerprofile.h>
#include <qcommon/com_dvarwatch.h>
#include <qcommon/msg_netfields.h>
#include <script/scr_connect.h>
#include <server/net_connect.h>
#include <server/sv_connect.h>
#include <server/sv_public.h>
#include <sound/snd_connect.h>
#include <sound/snd_public.h>
#include <stringed/stringed_hooks.h>
#include <ui/ui_connect.h>
#include <qcommon/qcommon.h>
#include <steam/steam_connect.h>
#include <ui/ui_playlists.h>
#include <ui/ui_public.h>
#include <ui/scaleform/sf_public.h>
#include <win32/win_console.h>
#include <win32/win_watchdog.h>
#include <win32/win_window.h>
#include <xanim/dobj_management.h>
#include <xanim/xanim.h>
#include <xanim/xanim_connect.h>

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <string>
#include <utility>
#include <vector>

namespace qos
{

struct ComOptions
{
    bool windowed = false;
    bool dedicated = false;
    std::string viewMap;
    std::vector<std::pair<int32_t, std::string>> commandsAt; // for test runs: -at <frame> "<command>"
    bool sound = true;
    int32_t frames = 0;     // ends after that many, 0: never
    std::string screenshot; // of the last frame, a .bmp
};
static ComOptions s_options;
static int32_t s_frameCount;
static bool s_endsNormally;

// Takes our own options out of the line, wherever they stand: the rest would else belong to the + in front of them.
static void Com_ParseOptions(char *commandLine)
{
    struct Word
    {
        std::string text;
        char *begin, *end;
    };
    std::vector<Word> words;
    Word word;
    bool quoted = false;
    for (char *c = commandLine;; ++c)
    {
        if (word.text.empty() && !quoted)
            word.begin = c;
        if (*c == '"')
            quoted = !quoted;
        else if (*c && (quoted || *c != ' '))
            word.text += *c;
        else
        {
            word.end = c;
            if (!word.text.empty())
                words.push_back(word);
            word.text.clear();
        }
        if (!*c)
            break;
    }
    for (size_t i = 0; i < words.size(); ++i)
    {
        const auto value = [&](size_t number) { return words[i + number].text; };
        const std::string &option = words[i].text;
        const size_t left = words.size() - i - 1;
        size_t values = 0;
        if (option == "-windowed")
            s_options.windowed = true;
        else if (option == "-dedicated")
            s_options.dedicated = true;
        else if (option == "-nosound")
            s_options.sound = false;
        else if (option == "-frames" && left)
            s_options.frames = atoi(value(values = 1).c_str());
        else if (option == "-watchdog" && left)
            Watchdog_Start(atoi(value(values = 1).c_str()));
        else if (option == "-at" && left > 1)
            s_options.commandsAt.emplace_back(atoi(value(1).c_str()), value(values = 2));
        else if (option == "-viewmap" && left)
            s_options.viewMap = value(values = 1);
        else if (option == "-screenshot" && left)
            s_options.screenshot = value(values = 1);
        else
            continue;
        std::fill(words[i].begin, words[i + values].end, ' ');
        i += values;
    }
}

static bool Com_IsDedicated()
{
    return s_options.dedicated || (com_dedicated && com_dedicated->current.integer != 0);
}

// The console window beside the game, for the server.
static void OpenServerConsole()
{
    const dvar_t *const console = ::Dvar_RegisterBool(
        "win_console", false, DVAR_ARCHIVE, "Open a console window beside the game; needs a restart");
    ::Dvar_AddConfigFlags(console, DVAR_CONFIG_MACHINE);
    if (Com_IsDedicated() || console->current.enabled)
        Win_OpenConsole();
}

static void Com_Startup()
{
    Key_AddCommands();
    Message_AddCommands();
    Com_RegisterRestDvars();
    Con_InitMessageWindows();
    base::Command_Add("quit", Win_Quit);
    Scr_ShareStrings();
    DB_ConnectHost();
    const XZoneInfo configuration[] = { { "configuration_mp", 0, 0 } };
    DB_LoadXAssets(configuration, 1, false);
    DB_SyncXAssets();
    base::Base_SetRawFileReader(DB_ReadRawFile);
    base::Config_InitProfiles([] {
        if (DB_UsesConsolation())
            Com_UseConsolationDvars();
    });
    if (DB_UsesConsolation())
        base::Base_SetLooseFileReader(DB_ReadLooseFile);
    OpenServerConsole();
    Console_Init();
    const bool dedicated = Com_IsDedicated();
    R_ConnectHost(s_options.windowed);
    UI_ConnectImports();
    if (dedicated)
    {
        R_MakeDedicated();
    }
    else
    {
        CL_InitOverlay();
        CL_InitMouse();
        Win_RegisterClass();
        R_InitOnce();
        R_Init();
        R_InitScene();
        SCR_SetupViewport();

        if (s_options.sound)
        {
            SND_ConnectHost();
            if (!SND_Init())
                base::PrintWarning(0, "The sound did not start\n");
        }
        UI_Init(0);
        SF_OnSignInChanged(); // jb_mp_s: 0x1024C2C0, Live_InitSigninState
        UI_SetActiveMenu(0, UI_GetMenuScreen());
    }
    base::Print(0, "--- Common Initialization Complete ---\n");
    BG_ConnectHooks();
    Phys_ConnectHooks();
    DynEnt_ConnectHooks();
    FX_ConnectHooks();
    FX_ConnectRenderer();
    CM_ConnectHooks();
    XAnim_ConnectHooks();
    XAnimInit();
    DObjInit();
    Com_InitDObj();
    base::Base_InitScripts();
    Scr_ConnectHost();
    IK_ConnectHooks();
    if (DB_UsesConsolation())
        msg_protocolVersion = PROTOCOL_CONSOLATION;
    Net_Connect();
    CG_ConnectImports();
    BG_ConnectPlayerAnims();
    G_ConnectServer();
    Bots_Connect();
    G_UsePlayerAnims(true);
    Net_Start();
    if (!dedicated)
        Gamepad_Init();
    if (DB_UsesConsolation())
    {
        Discord_Init();
        Steam_Init();
    }
    base::Command_Add("playerinfo", CG_PrintPlayer);
    if (base::Base_IsUnattended()) // for test runs: presses a key
    {
        base::Command_Add("testkey", [] {
            const int32_t key = Key_FromName(base::Command_Arg(1));
            CL_KeyEvent(key, true, base::Milliseconds());
            CL_KeyEvent(key, false, base::Milliseconds());
        });
    }
    LiveStorage_Init();
    LB_Init();
    Playlist_Load();
    GamerProfile_Init();
    CG_ParseBuyableItems();
    if (DB_UsesConsolation())
        CL_AddProgressionCommands();
    if (!dedicated)
        CL_InitCinematics();
    Com_AddCommands();
    if (!dedicated)
        CL_PlayIntro();
    base::Base_AddStartupCommands();
    if (!dedicated && !s_options.viewMap.empty())
        CL_StartMapView(s_options.viewMap.c_str());
}

static void Com_Frame()
{
    const bool dedicated = Com_IsDedicated();
    base::Config_WriteIfChanged(Key_WriteBindings);
    const int32_t realMsec = Com_WaitForFrame([] {
        Win_PumpMessages();
        Win_ConsoleFrame();
    });
    if (!dedicated)
    {
        CL_HandleInput();
        Gamepad_Frame();
    }
    if (DB_UsesConsolation())
    {
        Discord_Frame();
        Steam_Frame();
    }
    for (const auto &[frame, command] : s_options.commandsAt)
        if (frame == s_frameCount)
            base::Command_AddText((command + "\n").c_str());
    base::Command_ExecuteBuffer();
    LiveStorage_Frame();
    if (!dedicated)
    {
        R_UpdateDvars();
        SND_UpdateDvars();
    }
    base::Dvar_UpdateWatched();
    BG_UpdateMovementMode(CL_GetConnectionState() != CA_DISCONNECTED && !SV_IsRunning());
    const int32_t msec = Com_ModifyMsec(realMsec, SV_IsRunning());
    if (!dedicated)
        CL_UpdateCinematic();
    Net_ServerFrame(msec);
    if (!dedicated)
    {
        CL_RunOncePerFrame(msec);
        // Once more, so that a key that went down during the server's frame counts in this one. (0x103F9659)
        Win_PumpMessages();
        CL_HandleInput();
        base::Command_ExecuteBuffer();
        Net_ClientFrame(msec);
    }
    else
    {
        Win_PumpMessages();
        base::Command_ExecuteBuffer();
        Net_DedicatedFrame();
    }

    const bool isLast = s_options.frames && s_frameCount + 1 >= s_options.frames;
    if (!dedicated)
    {
        SCR_DrawScreen(base::Milliseconds());
        CL_EndGameFrame();
        std::string shotPath = R_TakeScreenshotRequest();
        if (isLast && !s_options.screenshot.empty())
            shotPath = s_options.screenshot;
        if (shotPath.empty())
        {
            R_EndFrame();
        }
        else
        {
            // After the swap the contents of the frame buffer are gone, so this frame is saved and not shown.
            R_EndFrameWithoutSwap();
            R_SyncRenderThread();
            R_SaveScreenshot(shotPath.c_str());
        }
    }
    ++s_frameCount;
    IK_BeginFrame();
    Watchdog_FrameDone();
    if (isLast)
        Win_Quit();
    Com_WaitForFrameEnd();
}

// Ends the match after an error and goes back to the menu.
// jb_mp_s: 0x103F8C30
static void Com_ReturnToMenu(const std::exception &error, bool isNotice)
{
    static int32_t lastTime, count;
    const int32_t now = base::Milliseconds();
    count = now - lastTime < 100 ? count + 1 : 0;
    lastTime = now;
    if (count > 3)
        throw FatalError(error.what());
    ++s_frameCount; // or a command of -at would run again
    const char *const text = DB_Localize(error.what());
    if (isNotice)
        base::Print(0, "%s\n", text ? text : error.what());
    else
        base::PrintError(0, "The match has ended: %s\n", text ? text : error.what());
    base::Command_ResetAfterError();
    if (!Com_IsDedicated())
        R_AbortRenderCommands();
    const bool hadServer = SV_IsRunning();
    SV_Shutdown("EXE_SERVERQUIT");
    CL_Disconnect();
    if (hadServer)
        SV_FinishEndedGame();
    CL_StopGame();
    // The movie of the menu shows the error. A notice is not shown. jb_mp_s: 0x103F8C30, 0x103F7760
    if (!isNotice)
        base::Dvar_SetText("com_errorMessage", SEH_LocalizeTextMessage(error.what(), "error message", LOCMSG_SAFE));
    if (!Com_IsDedicated())
        UI_SetActiveMenu(0, UI_GetMenuScreen());
}

static void Com_Shutdown()
{
    Discord_Shutdown();
    Steam_Shutdown();
    if (!Com_IsDedicated())
        Gamepad_Shutdown();
    LiveStorage_Shutdown();
    Net_Stop();
    if (!Com_IsDedicated())
    {
        UI_Shutdown();
        if (s_options.sound)
            SND_Shutdown();
        R_UnloadWorld();
        R_ShutdownScene();
        R_Shutdown(true);
    }
    R_DisconnectAssets();
    DB_ShutdownXAssets();
}

int Com_Main(HINSTANCE instance, char *commandLine)
{
    Win_SetInstance(instance);
    Com_ParseOptions(commandLine);
    base::Base_SetPrintSink([](int32_t severity, const char *text) {
        Console_AddText(severity, text);
        Win_ConsoleAddText(severity, text);
    });
    base::Base_Init(commandLine);
    // The log says what ended the program also when no handler gets to run.
    std::set_terminate([] {
        const char *text = "unknown";
        try
        {
            if (std::current_exception())
                std::rethrow_exception(std::current_exception());
        }
        catch (const std::exception &error)
        {
            text = error.what();
        }
        catch (...)
        {
        }
        base::Print(0, "TERMINATED: %s\n", text);
        abort();
    });
    // Windows would end the program here without a word.
    _set_invalid_parameter_handler([](const wchar_t *, const wchar_t *, const wchar_t *, unsigned int, uintptr_t) {
        base::Base_ReportExit("A runtime function got a wrong argument");
        TerminateProcess(GetCurrentProcess(), 5);
    });
    atexit([] {
        if (!s_endsNormally)
            base::Base_ReportExit("exit was called");
    });
    try
    {
        Com_Startup();
        while (!Win_HasQuit())
        {
            try
            {
                Com_Frame();
            }
            catch (const FatalError &)
            {
                throw;
            }
            catch (const MatchEndedError &error)
            {
                Com_ReturnToMenu(error, error.isNotice);
            }
            catch (const std::exception &error)
            {
                Com_ReturnToMenu(error, false);
            }
        }
        if (!Com_IsDedicated() && CL_GetConnectionState() == CA_ACTIVE)
            CG_PrintPlayer();
        base::Print(0, "%i frames\n", s_frameCount);
        Com_Shutdown();
        s_endsNormally = true;
    }
    catch (const std::exception &error)
    {
        base::Print(0, "ERROR: %s\n", error.what());
        base::Base_FatalError(error.what());
    }
    return 0;
}

} // namespace qos
