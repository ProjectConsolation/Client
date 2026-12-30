// The play streams: movies that the menus show. docs/SCALEFORM.md
//
// The multiplayer client has one, "cmfrontend"; its script loads the movie of each screen.
// SUQOS: DEVIATION - the DLL also has code for streams 1 to 3 (objectives, scope and tutorial: 0x1040E3C0, 0x1040DF70,
// 0x1040E1D0) and for some calls of stream 0 that belong to single player. Nothing in this client loads those streams
// (SF_LoadMovie has one caller) or sets those flags, so they are left out.

#include "sf_local.h"

#include "sf_render.h"

#include "gfx_d3d/r_cinematic.h"
#include "gfx_d3d/r_rendercmds.h"
#include "ui/gfx/avm1/avm1_fonts.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace qos
{

using gfx::avm1::GameValue;

SfHost g_sfHost;

// Text that starts with '@' is a reference; "@#<n>#<reference>" also sets the space between letters.
// jb_mp_s: 0x10002370 (SFStringLocalizer)
class SfTranslator final : public gfx::movie::Translator
{
public:
    bool Translate(const std::string &utf8, std::string &out) override
    {
        if (utf8.empty() || utf8[0] != '@')
            return false;
        size_t reference = 1;
        std::string spacing;
        const bool isSpaced = utf8.size() > 1 && utf8[1] == '#';
        if (isSpaced)
        {
            const size_t end = std::min(utf8.find('#', 2), utf8.size());
            spacing = utf8.substr(2, end - 2);
            reference = std::min(end + 1, utf8.size());
        }
        out = SF_ToUtf8(g_sfHost.localizeMessage(utf8.c_str() + reference));
        if (isSpaced)
            out = "<font letterSpacing=\"" + spacing + "\">" + out + "</font>";
        return true;
    }
};

enum class SfAnswer
{
    None,
    Failure,
    Success,
};

// What the game wants to tell the movies. SF_PreAdvance sends it.
struct SfNews
{
    std::string screen;  // 0x11A761B8
    std::string title;   // 0x106CDA48
    std::string message; // 0x106CC7D0
    bool showsWorkingDialog = false; // 0x106CC7CC
    bool hidesWorkingDialog = false; // 0x106CBCC4
    bool signInChanged = false;      // 0x11A7609A
    bool clearsAnswer = false;       // 0x106CC7CE
    SfAnswer answer = SfAnswer::None; // 0x105618D4
    int32_t refreshCountdown = 0;    // 0x11A761D8
    bool systemUiClosed = false;     // 0x106CBCC1
    int32_t systemUiResult = 0;      // 0x106CDA40
    bool forcesShutdown = false;     // 0x106CC7CF
    bool startsPhone = false;        // 0x106CDA45
};

struct SfGlob
{
    // CRITSECT 0x114DAF58: the render thread draws the movies while the main thread loads.
    std::recursive_mutex lock;
    std::thread::id mainThread;
    bool isRunning = false;     // + 5156
    int32_t advanceDepth = 0;   // scripts are running
    bool stopsAfterAdvance = false;
    bool commandsRegistered = false; // 0x1055A316
    std::vector<std::unique_ptr<SfPlayStream>> streams; // 0x11A761E0. The menus keep pointers
    bool resumesOnStart[SF_MAX_PLAY_STREAMS] = {};      // + 5157
    gfx::movie::FontLibrary fonts;
    SfTranslator translator;
    SfNews news;
};
static SfGlob sf_glob;

bool SF_SetHost(const SfHost &host)
{
    void *const *functions = reinterpret_cast<void *const *>(&host);
    for (size_t i = 0; i < sizeof(host) / sizeof(void *); ++i)
        if (!functions[i])
            return false;
    g_sfHost = host;
    return true;
}

void SF_Printf(int32_t channel, const char *fmt, ...)
{
    char text[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    g_sfHost.print(channel, text);
}

// ---- texts ----

enum GameLanguage : int32_t
{
    LANGUAGE_RUSSIAN = 6,
    LANGUAGE_POLISH = 7,
    LANGUAGE_KOREAN = 8,
    LANGUAGE_TAIWANESE = 9,
    LANGUAGE_JAPANESE = 10,
    LANGUAGE_CHINESE = 11,
};

// The DLL reads these from a table (0x11A76224). SUQOS: DEVIATION - here it is the code page of Windows, assumed to be
// the same. For all other languages a letter is its own Unicode number.
static UINT GetCodePage()
{
    switch (g_sfHost.languageIndex())
    {
    case LANGUAGE_RUSSIAN: return 1251;
    case LANGUAGE_POLISH: return 1250;
    case LANGUAGE_KOREAN: return 949;
    case LANGUAGE_TAIWANESE: return 950;
    case LANGUAGE_JAPANESE: return 932;
    case LANGUAGE_CHINESE: return 936;
    default: return 28591; // ISO 8859-1
    }
}

std::string SF_ToUtf8(const char *text)
{
    if (!text || !*text)
        return {};
    const int length = (int)strlen(text);
    std::wstring wide((size_t)length, 0);
    wide.resize((size_t)MultiByteToWideChar(GetCodePage(), 0, text, length, wide.data(), length));
    std::string utf8(wide.size() * 3, 0);
    utf8.resize((size_t)WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), utf8.data(), (int)utf8.size(), nullptr, nullptr));
    return utf8;
}

// ---- streams ----

// jb_mp_s: 0x1040C1C0, the end
static std::string GetStreamName(const std::string &fileName)
{
    const size_t slash = fileName.find_last_of("/\\");
    const size_t begin = slash == std::string::npos ? 0 : slash + 1;
    return fileName.substr(begin, fileName.find('.', begin) - begin);
}

// jb_mp_s: 0x1040CFB0, 0x1040C1C0. The player tries .gfx and then .swf.
static SfPlayStream *SF_LoadMovie(const char *name, int32_t localClientNum)
{
    if (sf_glob.streams.size() == SF_MAX_PLAY_STREAMS)
        return nullptr;
    sf::Render_ClearSwappedImages();
    std::unique_ptr<SfPlayStream> stream = std::make_unique<SfPlayStream>();
    stream->fileName = std::string("scaleform/") + name + ".gfx";
    stream->name = GetStreamName(stream->fileName);
    stream->localClientNum = localClientNum;
    stream->game = SF_MakeCommandHandler(stream.get());
    stream->player = std::make_unique<gfx::avm1::Player>(*stream->game);
    stream->player->SetFontLibrary(&sf_glob.fonts);
    stream->player->SetTranslator(&sf_glob.translator);
    if (!stream->player->Load(stream->fileName))
        return nullptr;
    // The DLL makes the movie with initFirstFrame (0x1040C2AF): its scripts exist before the first news.
    stream->player->Advance(0.0, 0);
    stream->index = (int32_t)sf_glob.streams.size();
    stream->player->SetVariable("_global.xbox", true); // on the PC too
    SF_GetMovieSize(stream.get(), &stream->viewWidth, &stream->viewHeight);
    sf_glob.streams.push_back(std::move(stream));
    return sf_glob.streams.back().get();
}

SfPlayStream *SF_GetMovie(const char *name)
{
    for (const std::unique_ptr<SfPlayStream> &stream : sf_glob.streams)
        if (stream->name == name)
            return stream.get();
    return nullptr;
}

void SF_GetMovieSize(const SfPlayStream *stream, int32_t *width, int32_t *height)
{
    const gfx::movie::Rect &frame = stream->player->GetMovie()->Def().frameRect;
    *width = (int32_t)(frame.Width() / gfx::movie::TwipsPerPixel);
    *height = (int32_t)(frame.Height() / gfx::movie::TwipsPerPixel);
}

constexpr uint32_t PAUSED_INTERVAL = 50;

void SF_ResumeMovieNum(int32_t index)
{
    if (index < 0 || index >= SF_MAX_PLAY_STREAMS)
        return;
    if (!sf_glob.isRunning)
    {
        sf_glob.resumesOnStart[index] = true;
        return;
    }
    if ((size_t)index >= sf_glob.streams.size())
        return;
    SfPlayStream &stream = *sf_glob.streams[index];
    stream.isPaused = false;
    stream.lastTime = (uint32_t)g_sfHost.milliseconds();
    stream.nextTime = stream.lastTime + PAUSED_INTERVAL;
}

static void SF_PauseMovieNum(int32_t index)
{
    if (index < 0 || index >= SF_MAX_PLAY_STREAMS)
        return;
    if (!sf_glob.isRunning)
        sf_glob.resumesOnStart[index] = false;
    else if ((size_t)index < sf_glob.streams.size())
        sf_glob.streams[index]->isPaused = true;
}

void SF_PauseAllMovies()
{
    for (const std::unique_ptr<SfPlayStream> &stream : sf_glob.streams)
        stream->isPaused = true;
}

void SF_ResumeAllMovies()
{
    for (size_t i = 0; i < sf_glob.streams.size(); ++i)
        SF_ResumeMovieNum((int32_t)i);
}

// ---- console commands ----

// jb_mp_s: 0x1040CA20
static void SF_PauseMovie_f()
{
    SF_PauseMovieNum(g_sfHost.commandArgCount() > 1 ? atoi(g_sfHost.commandArg(1)) : 0);
}

// jb_mp_s: 0x1040CC50
static void SF_ResumeMovie_f()
{
    SF_ResumeMovieNum(g_sfHost.commandArgCount() > 1 ? atoi(g_sfHost.commandArg(1)) : 0);
}

// jb_mp_s: 0x1040DE30
static void SF_Open_f()
{
    sf_glob.news.screen = g_sfHost.commandArgCount() > 1 ? g_sfHost.commandArg(1) : "";
}

// SUQOS: DEVIATION - without sf_memstats (0x1040D380), which prints the memory pools of Scaleform.
static void RegisterCommands()
{
    if (sf_glob.commandsRegistered)
        return;
    sf_glob.commandsRegistered = true;
    g_sfHost.registerCommand("sf_pause_movie", SF_PauseMovie_f);
    g_sfHost.registerCommand("sf_resume_movie", SF_ResumeMovie_f);
    g_sfHost.registerCommand("sf_open", SF_Open_f);
}

// ---- start and end ----

bool SF_Init(int32_t localClientNum)
{
    if (!atoi(g_sfHost.dvarText("sf_enable")))
        return true;
    std::lock_guard lock(sf_glob.lock);
    if (sf_glob.isRunning)
        return true;
    RegisterCommands();
    sf_glob.mainThread = std::this_thread::get_id();

    // jb_mp_s: 0x1040E860
    // The start leaves these two alone, so they may be asked for before it.
    const std::string screen = std::move(sf_glob.news.screen);
    const bool signInChanged = sf_glob.news.signInChanged;
    sf_glob.news = {};
    sf_glob.news.screen = screen;
    sf_glob.news.signInChanged = signInChanged;
    R_MovieVideo_Open("bink_bkg_loop_1");
    // The DLL loads the fonts after the movie, which looks for them later than the player here.
    if (!gfx::avm1::LoadMenuFonts(sf_glob.fonts, "scaleform/", g_sfHost.languageIndex()))
        g_sfHost.printWarning(SF_CHANNEL_UI, "SCALEFORM: the glyphs of the fonts are not all there. Is ui_mp loaded?\n");
    const bool isLoaded = SF_LoadMovie("cmfrontend", localClientNum) != nullptr;

    sf_glob.isRunning = true;
    for (int32_t i = 0; i < (int32_t)sf_glob.streams.size(); ++i)
    {
        if (sf_glob.resumesOnStart[i])
            SF_ResumeMovieNum(i);
        else
            SF_PauseMovieNum(i);
        sf_glob.resumesOnStart[i] = false;
    }
    return isLoaded;
}

void SF_Shutdown()
{
    std::lock_guard lock(sf_glob.lock);
    if (!sf_glob.isRunning)
        return;
    if (sf_glob.advanceDepth) // a script asked for it
    {
        sf_glob.stopsAfterAdvance = true;
        return;
    }
    sf_glob.stopsAfterAdvance = false;
    sf_glob.isRunning = false;
    sf::Render_Shutdown(); // waits for the render thread
    R_MovieVideo_CloseAll();
    sf_glob.streams.clear();
    sf_glob.fonts.Clear();
    sf_glob.news.screen.clear();
}

// ---- what the game tells the movies ----

static bool InvokeAndTest(gfx::avm1::Player &player, const char *path)
{
    GameValue result;
    return player.Invoke(path, {}, &result) && result.kind == GameValue::Kind::Boolean && result.boolean;
}

// jb_mp_s: 0x1040EA50
static void SF_PreAdvanceMain(gfx::avm1::Player &player)
{
    SfNews &news = sf_glob.news;
    if (news.signInChanged)
    {
        const char *state = !g_sfHost.isSignedIn() ? "sf_logged_out" : g_sfHost.isOnline() ? "sf_logged_in" : "sf_logged_offline";
        news.signInChanged = false;
        // XUserGetSigninState: 0 not signed in, 1 locally, 2 to Live
        g_sfHost.setDvar("live_signedin_state", !g_sfHost.isSignedIn() ? "0" : g_sfHost.isOnline() ? "2" : "1");
        player.Invoke("as.frontend.GlobalFunctions.updateMainMenuFromC", { state });
    }
    if (!news.screen.empty())
    {
        GameValue screen(std::move(news.screen)), title(""), message("");
        news.screen.clear();
        if (!news.showsWorkingDialog)
        {
            title = GameValue(SF_ToUtf8(news.title.c_str()));
            message = GameValue(SF_ToUtf8(news.message.c_str()));
        }
        GameValue result;
        player.Invoke("as.frontend.GlobalFunctions.JumpToScreen", { screen, title, message }, &result);
        // The movie keeps a message that it cannot show yet for the next time.
        if (result.kind == GameValue::Kind::Boolean && result.boolean && !news.showsWorkingDialog)
        {
            news.title.clear();
            news.message.clear();
        }
    }
    if (news.hidesWorkingDialog)
    {
        news.hidesWorkingDialog = false;
        player.Invoke("as.frontend.GlobalFunctions.HideWorkingDialog");
    }
    if (news.showsWorkingDialog)
    {
        news.showsWorkingDialog = false;
        const std::vector<GameValue> args = { news.title, news.message, GameValue() }; // the DLL counts 3 and fills in 2
        news.title.clear();
        news.message.clear();
        player.Invoke("as.frontend.GlobalFunctions.ShowWorkingDialog", args);
    }
    if (news.clearsAnswer)
    {
        news.clearsAnswer = false;
        player.Invoke("as.frontend.GlobalFunctions.ClearGameResponseCallback");
    }
    if (news.answer != SfAnswer::None)
    {
        const std::vector<GameValue> args = { news.answer == SfAnswer::Success, SF_ToUtf8(news.message.c_str()) };
        news.answer = SfAnswer::None;
        news.message.clear();
        player.Invoke("as.frontend.GlobalFunctions.GameResponseCallback", args);
    }
    if (news.refreshCountdown > 0 && --news.refreshCountdown == 0)
        player.Invoke("as.frontend.GlobalFunctions.RefreshDynamicFields");
    if (news.systemUiClosed)
    {
        const int32_t result = news.systemUiResult;
        news.systemUiClosed = false;
        news.systemUiResult = 0;
        player.Invoke("as.shared.GlobalFunctions.ScreenSendEvent", { "sys_ui_closed", result });
    }
    if (news.forcesShutdown)
    {
        news.forcesShutdown = false;
        player.Invoke("as.ingame.GlobalFunctions.force_shutdown");
    }
    if (news.startsPhone && InvokeAndTest(player, "as.ingame.GlobalFunctions.phone_inloading"))
        news.startsPhone = false; // else it is tried again
}

void SF_SwitchToScreen(const char *screen, const char *title, const char *text)
{
    constexpr size_t maxScreen = 0x1F, maxTitle = 0x100, maxText = 0x1000;
    SF_ResumeAllMovies();
    SfNews &news = sf_glob.news;
    news.screen = std::string(screen ? screen : "").substr(0, maxScreen);
    if (title)
        news.title = std::string(title).substr(0, maxTitle);
    if (text)
        news.message = std::string(text).substr(0, maxText);
}

void SF_ShowReconnecting()
{
    sf_glob.news.title = "  ";
    sf_glob.news.message = "@MPUI_PARTYRECONNECT";
    sf_glob.news.showsWorkingDialog = true;
}

void SF_HideWorkingDialog()
{
    sf_glob.news.hidesWorkingDialog = true;
}

void SF_OnSignInChanged()
{
    sf_glob.news.signInChanged = true;
}

void SF_AnswerScreen(bool success)
{
    sf_glob.news.answer = success ? SfAnswer::Success : SfAnswer::Failure;
}

void SF_ClearAnswerScreen()
{
    sf_glob.news.clearsAnswer = true;
}

void SF_OnDvarChanged()
{
    sf_glob.news.refreshCountdown = 3;
}

void SF_OnSystemUiClosed(int32_t result)
{
    sf_glob.news.systemUiClosed = true;
    sf_glob.news.systemUiResult = result;
}

void SF_ForceShutdownIngameMenu()
{
    sf_glob.news.forcesShutdown = true;
}

void SF_StartPhone()
{
    sf_glob.news.startsPhone = true;
}

// ---- running ----

static void RunMovie(uint32_t time, SfPlayStream *stream)
{
    constexpr double maxSeconds = 0.1;
    constexpr int catchUp = 2;
    const double seconds = std::min((double)(int32_t)(time - stream->lastTime) / 1000.0, maxSeconds);
    stream->lastTime = time;
    ++stream->advanceCount;
    gfx::avm1::Player &player = *stream->player;
    player.MouseMove((float)stream->mouseX, (float)stream->mouseY);
    if (stream->index == 0)
        SF_PreAdvanceMain(player);
    if (stream->isPaused)
        stream->nextTime = time + PAUSED_INTERVAL;
    else
        stream->nextTime = time + (uint32_t)std::max(0, (int32_t)(player.Advance(stream->speed * seconds, catchUp) * 1000.0));
}

void SF_AdvancePlayStream(int32_t time, SfPlayStream *stream)
{
    if (std::this_thread::get_id() != sf_glob.mainThread) // 0x102DF3E0
        return;
    std::lock_guard lock(sf_glob.lock);
    uint32_t now = (uint32_t)time;
    if (!stream->startTime)
        stream->startTime = stream->lastTime = stream->nextTime = now;
    if (time == -1 || now < stream->lastTime)
        now = (uint32_t)g_sfHost.milliseconds();
    if (stream->nextTime >= now)
        return;
    ++sf_glob.advanceDepth;
    RunMovie(now, stream);
    --sf_glob.advanceDepth;
    if (sf_glob.stopsAfterAdvance && !sf_glob.advanceDepth)
        SF_Shutdown();
}

void SF_DrawPlayStream(SfPlayStream *stream, float x, float y, float w, float h)
{
    std::lock_guard lock(sf_glob.lock);
    const auto isStream = [stream](const std::unique_ptr<SfPlayStream> &other) { return other.get() == stream; };
    if (std::none_of(sf_glob.streams.begin(), sf_glob.streams.end(), isStream)) // it ended in SF_AdvancePlayStream
        return;
    const int32_t left = (int32_t)x, top = (int32_t)y, width = (int32_t)w, height = (int32_t)h;
    gfx::avm1::Player &player = *stream->player;
    stream->viewWidth = width;
    stream->viewHeight = height;
    player.SetViewport(width, height);
    sf::RecordedMovie *movie = sf::Render_BeginMovie();
    player.Display(sf::Render_GetRecorder(), gfx::movie::Matrix::Translation((float)left, (float)top) * player.ViewMatrix());
    sf::Render_EndMovie();
    R_AddCmdDrawScaleform(movie, (float)left, (float)top, (float)width, (float)height);
}

// ---- input ----

struct SfKey
{
    int32_t key;
    int32_t flashKey;
};
// Letters, digits and what is not here keep their number; letters are upper case.
static const SfKey s_flashKeys[] = {
    { 44, 188 }, { 45, 189 }, { 46, 190 }, { 59, 186 }, { 61, 187 },               // , - . ; =
    { 127, 8 }, { 151, 20 }, { 154, 38 }, { 155, 40 }, { 156, 37 }, { 157, 39 },   // Backspace, Caps Lock, arrows
    { 158, 18 }, { 159, 17 }, { 160, 16 },                                         // Alt, Ctrl, Shift
    { 161, 45 }, { 162, 46 }, { 163, 34 }, { 164, 33 }, { 165, 36 }, { 166, 35 },  // Ins, Del, PgDn, PgUp, Home, End
    { 167, 112 }, { 168, 113 }, { 169, 114 }, { 170, 115 }, { 171, 116 }, { 172, 117 }, { 173, 118 }, { 174, 119 },
    { 175, 120 }, { 176, 121 }, { 177, 122 }, { 178, 123 }, { 179, 124 }, { 180, 125 }, { 181, 126 }, // F1 to F15
    { 182, 103 }, { 183, 104 }, { 184, 105 }, { 185, 100 }, { 186, 101 }, { 187, 102 }, { 188, 97 }, { 189, 98 },
    { 190, 99 }, { 191, 108 }, { 192, 96 }, { 193, 110 }, { 194, 111 }, { 195, 109 }, { 196, 107 }, { 197, 144 },
    { 198, 106 }, // keypad
};

static int32_t GetFlashKey(int32_t key)
{
    if (key >= 'a' && key <= 'z')
        return key - 'a' + 'A';
    for (const SfKey &entry : s_flashKeys)
        if (entry.key == key)
            return entry.flashKey;
    return key;
}

void SF_PlayStreamHandleKey(SfPlayStream *stream, int32_t key, bool down)
{
    constexpr int32_t enter = 13, backspace = 127, firstMouseButton = 200, mouseButtonCount = 3;
    if (key > 255) // typed characters
        return;
    std::lock_guard lock(sf_glob.lock);
    gfx::avm1::Player &player = *stream->player;
    const int32_t code = GetFlashKey(key);
    // SUQOS: DEVIATION - the DLL sends the place of the mouse only behind the key. The menus take a mouse button as a
    // key for the entry that the mouse is on, so a quick click went to the entry that it had just left.
    if (key >= firstMouseButton && key < firstMouseButton + mouseButtonCount)
        player.MouseMove((float)stream->mouseX, (float)stream->mouseY);
    const uint32_t character = key == enter || key == backspace ? (uint32_t)code : 0;
    if (down)
        player.KeyDown(code, character);
    else
        player.KeyUp(code, character);
    const int32_t button = key - firstMouseButton;
    if (button < 0 || button >= mouseButtonCount)
        return;
    player.MouseMove((float)stream->mouseX, (float)stream->mouseY);
    if (down)
        player.MouseDown(button);
    else
        player.MouseUp(button);
}

// The picture of a movie covers the whole window, so its viewport is the window.
void SF_PlayStreamMouseMove(SfPlayStream *stream, float x, float y)
{
    stream->mouseX = (int32_t)(x / 640.0f * (float)stream->viewWidth);
    stream->mouseY = (int32_t)(y / 480.0f * (float)stream->viewHeight);
}

// ---- connections ----

static SfPlayStream *AsStream(void *movie)
{
    return static_cast<SfPlayStream *>(movie);
}

void SF_FillMovieImports(UiMovieImports *movie)
{
    movie->find = [](const char *name) -> void * { return SF_GetMovie(name); };
    movie->getSize = [](void *stream, int32_t *width, int32_t *height) { SF_GetMovieSize(AsStream(stream), width, height); };
    movie->draw = [](void *stream, float x, float y, float w, float h) { SF_DrawPlayStream(AsStream(stream), x, y, w, h); };
    movie->advance = [](int32_t time, void *stream) { SF_AdvancePlayStream(time, AsStream(stream)); };
    movie->keyEvent = [](void *stream, int32_t key, bool down) {
        SF_PlayStreamHandleKey(AsStream(stream), key, down);
        return false; // what the DLL answers for every key
    };
    movie->mouseMove = [](void *stream, float x, float y) {
        SF_PlayStreamMouseMove(AsStream(stream), x, y);
        return false;
    };
    // jb_mp_s: 0x1040DF10, 0x1040E5B0 (wide), 0x1040DEC0, 0x1040DE80
    movie->beginFeederData = [](void *stream, float feeder, int32_t count) {
        AsStream(stream)->player->Invoke("as.shared.GlobalFunctions.BeginFeederData", { (double)feeder, count });
    };
    movie->addFeederItem = [](void *stream, float feeder, const char *text, bool wide) {
        AsStream(stream)->player->Invoke("as.shared.GlobalFunctions.AddFeederItem",
            { (double)feeder, wide ? SF_ToUtf8(text) : std::string(text) });
    };
    movie->endFeederData = [](void *stream, float feeder) {
        AsStream(stream)->player->Invoke("as.shared.GlobalFunctions.EndFeederData", { (double)feeder });
    };
    movie->start = [](int32_t localClientNum) {
        SF_Init(localClientNum);
        SF_ResumeMovieNum(0);
    };
    movie->stop = SF_Shutdown;
    movie->gotoScreen = SF_SwitchToScreen;
    movie->reconnecting = SF_ShowReconnecting;
    movie->gettingDataClosed = SF_HideWorkingDialog;
}

void SF_FillGfxHost(GfxHost *host)
{
    host->drawScaleform = sf::RB_DrawMovie;
    host->releaseDeviceObjects = sf::RB_ReleaseDeviceObjects;
}

} // namespace qos
