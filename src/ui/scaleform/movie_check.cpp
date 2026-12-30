// Offline check of the movies: starts "cmfrontend" the way the menus do, on a device whose window is never shown, and
// does what the command line says, in its order:
//
//   movie_check -game <game folder> [-language english] [-size 1280x720] [-out <folder>] [-bink <bink2w64.dll>]
//               [-zones a,b,c] [-consolation] [-realtime] [-commands]   options, anywhere
//               -run <frames>                 30 frames are a second
//               -screen <name>[|title|text]   SF_SwitchToScreen
//               -dvar <name>=<value>
//               -key <number>                 presses and releases a key of the engine
//               -move <x>,<y>  -click <x>,<y> of 640 x 480
//               -cinematic <video>            behind the movie, full screen
//               -shot <name>                  saves <out>\<name>.bmp
//
// Videos need -realtime, because Bink goes by the clock of Windows.
// The exit code is 0 when the movies ran without an error of ours. Only built with QOS_MOVIE_CHECK.

#ifdef QOS_MOVIE_CHECK

#include "sf_local.h"

#include "sf_render.h"

#include "database/zone/load_menu.h"
#include "database/zone/zone_registry.h"
#include "gfx_d3d/r_cinematic.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_rendercmds.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

struct MovieAction
{
    std::string kind;
    std::string value;
};

struct MovieCheck
{
    std::string game;
    std::string language = "english";
    std::string out;
    std::string bink;
    std::vector<std::string> zones = { "code_post_gfx_mp", "common_mp", "ui_mp", "ui_sf_mp" };
    std::vector<MovieAction> actions;
    GfxToolDeviceOptions device;
    bool usesConsolation = false;
    bool isSignedIn = false;
    bool isRealTime = false;
    bool printsCommands = false;

    std::map<std::string, std::string> dvars = { { "sf_enable", "1" }, { "commandBindIndex", "0" } };
    std::set<std::string> warnings;
    int32_t time = 1000; // milliseconds
    int32_t failures = 0;
    bool drawsCinematic = false;
};
static MovieCheck s_movieCheck;

static void Fail(const std::string &text)
{
    ++s_movieCheck.failures;
    printf("FAIL %s\n", text.c_str());
}

[[noreturn]] static void ThrowError(const char *text)
{
    throw std::runtime_error(text);
}

static void PrintText(int32_t channel, const char *text)
{
    const bool isCommand = !strncmp(text, "SCALEFORM: ActionScript command", 31);
    if (channel != CON_CHANNEL_GFX && (!isCommand || s_movieCheck.printsCommands))
        fputs(text, stdout);
}

static void PrintWarningOnce(int32_t, const char *text)
{
    if (s_movieCheck.warnings.insert(text).second)
        printf("warning: %s", text);
}

// "setDvar" name "value" is the only script that is run; the others are printed.
static void RunScript(const char *script)
{
    char name[256] = {}, value[1024] = {};
    if (sscanf(script, " %*[\"]setDvar%*[\"] %255s \"%1023[^\"]\"", name, value) >= 1
        || sscanf(script, " setDvar %255s \"%1023[^\"]\"", name, value) >= 1)
        s_movieCheck.dvars[name] = value;
    else
        printf("  script: %s\n", script);
}

static void HandleEvent(UiMovieEvent *event)
{
    switch (event->type)
    {
    case SF_EVENT_SCRIPT:
    case SF_EVENT_SCRIPT_2: RunScript(event->text); break;
    case SF_EVENT_GET_KEY_BINDING: event->binding = "+forward"; break;
    case SF_EVENT_GET_BINDING_TEXT: snprintf(event->bindingText, sizeof(event->bindingText), "KEY"); break;
    case SF_EVENT_FEEDER_DATA:
    {
        // Two rows, to see that lists work.
        UiMovieImports movie{};
        SF_FillMovieImports(&movie);
        movie.beginFeederData(event->movie, event->feeder, 2);
        movie.addFeederItem(event->movie, event->feeder, "first", true);
        movie.addFeederItem(event->movie, event->feeder, "second", true);
        movie.endFeederData(event->movie, event->feeder);
        break;
    }
    default: printf("  event %i: %s %i\n", event->type, event->text ? event->text : "", event->index); break;
    }
}

static SfHost MakeSfHost()
{
    SfHost host{};
    host.print = PrintText;
    host.printWarning = PrintWarningOnce;
    host.error = ThrowError;
    host.milliseconds = [] { return s_movieCheck.time; };
    host.gameFolder = [] { return s_movieCheck.game.c_str(); };
    host.languageIndex = [] { return 0; };
    host.useConsolationMovies = [] { return s_movieCheck.usesConsolation; };
    host.localizeMessage = [](const char *reference) -> const char * {
        const LocalizeEntry *entry = (const LocalizeEntry *)DB_FindXAssetHeader(ASSET_TYPE_LOCALIZE_ENTRY, reference, false);
        return entry ? entry->value : reference;
    };
    host.dvarIsString = [](const char *) { return false; };
    host.dvarText = [](const char *name) -> const char * {
        const auto found = s_movieCheck.dvars.find(name);
        return found == s_movieCheck.dvars.end() ? "" : found->second.c_str();
    };
    host.dvarEnumCount = [](const char *) { return 0; };
    host.dvarEnumText = [](const char *, int32_t) { return ""; };
    host.setDvar = [](const char *name, const char *value) { s_movieCheck.dvars[name] = value; };
    host.addCommandText = [](const char *text) { printf("  command: %s", text); };
    host.registerCommand = [](const char *, void (*)()) {};
    host.commandArgCount = [] { return 0; };
    host.commandArg = [](int32_t) { return ""; };
    host.handleEvent = HandleEvent;
    host.isSignedIn = [] { return s_movieCheck.isSignedIn; };
    host.isOnline = [] { return s_movieCheck.isSignedIn; };
    host.isSystemUiActive = [] { return false; };
    host.isLobbyHost = [] { return false; };
    host.isPartyHost = [] { return false; };
    host.uploadBitsPerSecond = [] { return 1000000; };
    host.playlistDescription = [](int32_t) -> const char * { return nullptr; };
    host.recommendedSetting = [](int32_t, const char **, const char **) { return false; };
    return host;
}

// ---- zones ----

static void MakeImage(void *asset, void *)
{
    GfxImage *image = (GfxImage *)asset;
    if (image->texture.loadDef && !Image_HasTexture(image))
        Load_Texture(image);
}

static void MakeTechniqueSet(void *asset, void *)
{
    Load_CreateTechniqueSetObjects((MaterialTechniqueSet *)asset);
}

static void RemapTechniqueSet(void *asset, void *)
{
    Material_RemapTechniqueSet((MaterialTechniqueSet *)asset);
}

static void LoadZones()
{
    for (const std::string &zone : s_movieCheck.zones)
    {
        const std::string folder = s_movieCheck.game + "\\zone\\";
        const auto exists = [](const std::string &path) { return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES; };
        const bool isLocalized = exists(folder + s_movieCheck.language + "\\" + zone + ".ff");
        if (!isLocalized && !exists(folder + zone + ".ff"))
        {
            Fail("zone " + zone + " not found");
            continue;
        }
        const XZoneInfo info = { zone.c_str(), 1, 0 };
        DB_LoadXAssets(&info, 1, isLocalized);
        DB_SyncXAssets();
    }
    DB_EnumXAssets(ASSET_TYPE_IMAGE, MakeImage, nullptr, true);
    DB_EnumXAssets(ASSET_TYPE_TECHNIQUE_SET, MakeTechniqueSet, nullptr, true);
    DB_EnumXAssets(ASSET_TYPE_TECHNIQUE_SET, RemapTechniqueSet, nullptr, true);
}

// ---- running ----

static SfPlayStream *GetStream()
{
    return SF_GetMovie("cmfrontend");
}

static void RunFrames(int32_t count)
{
    constexpr int32_t frameTime = 33;
    for (int32_t i = 0; i < count; ++i)
    {
        s_movieCheck.time += frameTime;
        if (s_movieCheck.isRealTime)
            Sleep(frameTime);
        R_BeginFrame();
        R_AddCmdClearScreen(1.0f);
        R_AddCmdProjectionSet2D();
        if (R_Cinematic_IsNextReady()) // stream_video
        {
            R_Cinematic_StartNextPlayback();
            s_movieCheck.drawsCinematic = true;
        }
        if (s_movieCheck.drawsCinematic)
            R_Cinematic_DrawFullScreen();
        if (SfPlayStream *stream = GetStream())
        {
            SF_AdvancePlayStream(s_movieCheck.time, stream);
            SF_DrawPlayStream(stream, 0.0f, 0.0f, (float)vidConfig.displayWidth, (float)vidConfig.displayHeight);
        }
        R_EndFrameWithoutSwap();
    }
}

// Says how many different colours the picture has: 1 means that nothing was drawn.
static void SaveScreenshot(const std::string &name)
{
    IDirect3DSurface9 *source = gfxRenderTargets[R_RENDERTARGET_FRAME_BUFFER].surface.color;
    D3DSURFACE_DESC desc;
    source->GetDesc(&desc);
    IDirect3DSurface9 *copy = nullptr;
    D3DLOCKED_RECT rect{};
    HRESULT hr = dx.device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr);
    if (SUCCEEDED(hr))
        hr = dx.device->GetRenderTargetData(source, copy);
    if (SUCCEEDED(hr))
        hr = copy->LockRect(&rect, nullptr, D3DLOCK_READONLY);
    if (FAILED(hr))
    {
        R_ReleaseCom(copy);
        Fail(std::string("cannot read the frame buffer: ") + R_ErrorDescription(hr));
        return;
    }
    BITMAPINFOHEADER info{};
    info.biSize = sizeof(info);
    info.biWidth = (LONG)desc.Width;
    info.biHeight = -(LONG)desc.Height;
    info.biPlanes = 1;
    info.biBitCount = 32;
    BITMAPFILEHEADER header{};
    header.bfType = 0x4D42; // BM
    header.bfOffBits = sizeof(header) + sizeof(info);
    header.bfSize = header.bfOffBits + desc.Width * desc.Height * 4;
    std::set<uint32_t> colors;
    const std::string path = s_movieCheck.out + "\\" + name + ".bmp";
    if (FILE *file = fopen(path.c_str(), "wb"))
    {
        fwrite(&header, sizeof(header), 1, file);
        fwrite(&info, sizeof(info), 1, file);
        for (UINT y = 0; y < desc.Height; ++y)
        {
            const uint32_t *row = (const uint32_t *)((const uint8_t *)rect.pBits + (ptrdiff_t)rect.Pitch * y);
            for (UINT x = 0; x < desc.Width; ++x)
                colors.insert(row[x] & 0xFFFFFF);
            fwrite(row, sizeof(uint32_t), desc.Width, file);
        }
        fclose(file);
        printf("%s: %zu colours\n", path.c_str(), colors.size());
    }
    else
    {
        Fail("cannot write " + path);
    }
    copy->UnlockRect();
    copy->Release();
    if (colors.size() == 1)
        Fail(name + ": nothing was drawn");
}

static void PressKey(int32_t key)
{
    SfPlayStream *stream = GetStream();
    SF_PlayStreamHandleKey(stream, key, true);
    RunFrames(2);
    SF_PlayStreamHandleKey(stream, key, false);
    RunFrames(2);
}

static void MoveMouse(const std::string &value)
{
    float x = 0.0f, y = 0.0f;
    if (sscanf(value.c_str(), "%f,%f", &x, &y) != 2)
        ThrowError("a position is <x>,<y>");
    SF_PlayStreamMouseMove(GetStream(), x, y);
    RunFrames(2);
}

static void SwitchScreen(const std::string &value)
{
    const size_t first = value.find('|');
    const size_t second = first == std::string::npos ? first : value.find('|', first + 1);
    if (second == std::string::npos)
        SF_SwitchToScreen(value.c_str(), nullptr, nullptr);
    else
        SF_SwitchToScreen(value.substr(0, first).c_str(), value.substr(first + 1, second - first - 1).c_str(),
            value.substr(second + 1).c_str());
}

static void DoAction(const MovieAction &action)
{
    constexpr int32_t leftButton = 200;
    const std::string &value = action.value;
    printf("%s %s\n", action.kind.c_str(), value.c_str());
    if (action.kind == "-run")
        RunFrames(atoi(value.c_str()));
    else if (action.kind == "-screen")
        SwitchScreen(value);
    else if (action.kind == "-dvar")
        s_movieCheck.dvars[value.substr(0, value.find('='))] = value.substr(std::min(value.find('='), value.size() - 1) + 1);
    else if (action.kind == "-key")
        PressKey(atoi(value.c_str()));
    else if (action.kind == "-move")
        MoveMouse(value);
    else if (action.kind == "-click")
    {
        MoveMouse(value);
        PressKey(leftButton);
    }
    else if (action.kind == "-cinematic")
    {
        R_Cinematic_StartPlaybackNow(value.c_str(), CINEMATIC_LOOPING);
        s_movieCheck.drawsCinematic = true;
    }
    else if (action.kind == "-shot")
        SaveScreenshot(value);
}

static void RunMovies()
{
    SF_OnSignInChanged();
    if (!SF_Init(0))
    {
        Fail("cmfrontend could not be loaded");
        return;
    }
    SF_ResumeMovieNum(0);
    for (const MovieAction &action : s_movieCheck.actions)
        DoAction(action);
    if (SfPlayStream *stream = GetStream())
    {
        const auto &statistics = stream->player->Machine().statistics;
        printf("%u frames, %u unknown opcodes, %u uncaught errors, %u reports, %zu warnings\n", stream->player->FrameCount(),
            statistics.unknownOpcodes, statistics.uncaughtErrors, statistics.reports, s_movieCheck.warnings.size());
        if (statistics.unknownOpcodes || statistics.uncaughtErrors)
            Fail("the scripts had errors");
    }
    SF_Shutdown();
}

// ---- command line ----

static bool ParseOptions(int argc, char **argv)
{
    static const std::set<std::string> actionNames = { "-run", "-screen", "-dvar", "-key", "-move", "-click", "-cinematic", "-shot" };
    MovieCheck &check = s_movieCheck;
    for (int i = 1; i < argc; ++i)
    {
        const std::string option = argv[i];
        if (option == "-consolation")
        {
            check.usesConsolation = true;
            continue;
        }
        if (option == "-realtime")
        {
            check.isRealTime = true;
            continue;
        }
        if (option == "-signedin")
        {
            check.isSignedIn = true;
            continue;
        }
        if (option == "-commands")
        {
            check.printsCommands = true;
            continue;
        }
        if (++i >= argc)
            return false;
        const std::string value = argv[i];
        if (option == "-game")
            check.game = value;
        else if (option == "-language")
            check.language = value;
        else if (option == "-out")
            check.out = value;
        else if (option == "-bink")
            check.bink = value;
        else if (option == "-size")
        {
            if (sscanf(value.c_str(), "%ix%i", &check.device.width, &check.device.height) != 2)
                return false;
        }
        else if (option == "-zones")
        {
            for (size_t start = 0; start < value.size();)
            {
                const size_t end = std::min(value.find(',', start), value.size());
                check.zones.push_back(value.substr(start, end - start));
                start = end + 1;
            }
        }
        else if (actionNames.count(option) && !value.empty())
            check.actions.push_back({ option, value });
        else
            return false;
    }
    bool needsFolder = false;
    for (const MovieAction &action : check.actions)
        needsFolder |= action.kind == "-shot";
    return !check.game.empty() && (!needsFolder || !check.out.empty());
}

static void DatabaseError(const char *text)
{
    printf("FAIL database: %s\n", text);
    fflush(stdout);
    std::_Exit(1);
}

static int RunMovieCheck()
{
    DBHooks databaseHooks;
    databaseHooks.print = [](int, const char *text) { fputs(text, stdout); };
    databaseHooks.error = DatabaseError;
    databaseHooks.basePath = [] { return s_movieCheck.game.c_str(); };
    databaseHooks.languageFolder = [] { return s_movieCheck.language.c_str(); };
    DB_SetHooks(databaseHooks);

    GfxHost gfxHost;
    gfxHost.print = PrintText;
    gfxHost.printWarning = PrintWarningOnce;
    gfxHost.error = [](GfxErrorCode, const char *text) { ThrowError(text); };
    gfxHost.fatalInitError = [](const char *, const char *) { ThrowError("Direct3D failed"); };
    gfxHost.allowWindowed = true;
    SF_FillGfxHost(&gfxHost);
    R_SetHost(gfxHost);

    CinematicHost cinematicHost;
    cinematicHost.gameFolder = [] { return s_movieCheck.game.c_str(); };
    cinematicHost.languageFolder = [] { return s_movieCheck.language.c_str(); };
    cinematicHost.volume = [] { return 0.0f; };
    if (!s_movieCheck.bink.empty())
        cinematicHost.binkLibrary = [] { return s_movieCheck.bink.c_str(); };
    R_Cinematic_SetHost(cinematicHost);

    try
    {
        if (!SF_SetHost(MakeSfHost()))
            Fail("the host has a hole");
        else if (!R_InitForTool(s_movieCheck.device, LoadZones))
            Fail("Direct3D 9 could not be started");
        else
            RunMovies();
    }
    catch (const std::exception &error)
    {
        Fail(error.what());
    }
    printf("%s: %i failures\n", s_movieCheck.failures ? "FAIL" : "OK", s_movieCheck.failures);
    fflush(stdout);
    return s_movieCheck.failures ? 1 : 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    qos::s_movieCheck.device.width = 1280;
    qos::s_movieCheck.device.height = 720;
    if (!qos::ParseOptions(argc, argv))
    {
        printf("movie_check -game <game folder> [-language english] [-size 1280x720] [-out <folder>] [-bink <bink2w64.dll>]\n"
               "            [-zones a,b,c] [-consolation] [-realtime] [-commands]\n"
               "            [-run <frames> | -screen <name>[|title|text] | -dvar <name>=<value> | -key <number> | -move <x>,<y> |\n"
               "             -click <x>,<y> | -cinematic <video> | -shot <name>]...\n");
        return 2;
    }
    const int result = qos::RunMovieCheck();
    // Without unwinding the database thread and the device: the process ends here.
    std::_Exit(result);
}

#endif // QOS_MOVIE_CHECK
