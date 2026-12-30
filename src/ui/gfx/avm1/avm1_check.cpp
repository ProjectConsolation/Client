// Offline check of the AVM1 player: loads movies, runs their scripts for some frames with a stand-in for the game, and
// says what went wrong. No window, no engine.
//
//   avm1_check [--frames N] [--fonts folder] [--trace] [--commands] [--invoke path] movie.gfx ...
//
// Only its own build target defines AVM1_CHECK, so the engine's build of this folder skips it.

#ifdef AVM1_CHECK

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../gfx_host.h"
#include "avm1_fonts.h"
#include "avm1_player.h"

static std::set<std::string> s_warnings;

namespace gfx
{
    static std::string Format(const char *fmt, va_list args)
    {
        char text[4096];
        std::vsnprintf(text, sizeof(text), fmt, args);
        return text;
    }

    void Host_Print(const char *fmt, ...)
    {
        va_list args;
        va_start(args, fmt);
        std::printf("%s\n", Format(fmt, args).c_str());
        va_end(args);
    }

    void Host_Warning(const char *fmt, ...)
    {
        va_list args;
        va_start(args, fmt);
        s_warnings.insert(Format(fmt, args));
        va_end(args);
    }

    void Host_Error(const char *fmt, ...)
    {
        va_list args;
        va_start(args, fmt);
        std::printf("FATAL: %s\n", Format(fmt, args).c_str());
        va_end(args);
        std::fflush(stdout);
        std::exit(2);
    }

    int32_t Host_Milliseconds()
    {
        using namespace std::chrono;
        return int32_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    }

    bool Host_ReadFile(const char *name, const uint8_t **data, size_t *size)
    {
        std::ifstream file(name, std::ios::binary);
        if (!file)
            return false;
        const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        uint8_t *copy = new uint8_t[bytes.size() + 1];
        std::copy(bytes.begin(), bytes.end(), copy);
        *data = copy;
        *size = bytes.size();
        return true;
    }

    void Host_FreeFile(const uint8_t *data) { delete[] data; }
}

using gfx::avm1::GameValue;
using gfx::avm1::Player;

// Answers the commands the way the game does, from a table of dvars that starts empty.
class DummyGame final : public gfx::avm1::Avm1Game
{
public:
    void FsCommand(Player &player, const std::string &command, const std::string &argument) override
    {
        commands[command]++;
        if (printCommands)
            std::printf("  > %s %s\n", command.c_str(), argument.c_str());
        if (command == "get_dvar")
            player.SetVariable("_global.dvars." + argument, dvars[argument]);
        else if (command == "set_dvar")
            SetDvar(argument);
        else if (command == "translate" || command == "translate_icons")
            player.SetVariable("_global.dvars.strings." + argument, argument);
        else if (command == "arewelobbyhost")
            player.SetVariable("_global.islobbyhost", 0.0);
        else if (command == "arewepartyhost")
            player.SetVariable("_global.ispartyhost", 0.0);
        else if (command == "getrecommendedplayers")
            player.SetVariable("_global.liveRecommendedPlayers", 6.0);
        else if (command == "key_binding")
            player.SetArrayElement("_global.dvars.keybindings", uint32_t(std::atoi(argument.c_str())), "KEY");
        else if (command == "is_sysui_active" || command == "is_signed_in")
            player.Invoke("as.shared.GlobalFunctions.SetDvar", {command, false});
        else if (command == "get_launcher_info")
            player.Invoke("as.shared.GlobalFunctions.SetDvar", {"launchScreen", "mpmainmenu"});
    }

    bool ExternalCall(Player &, const std::string &name, const std::vector<GameValue> &, GameValue &) override
    {
        commands["(external) " + name]++;
        return false;
    }

    void Trace(Player &, const std::string &text) override
    {
        if (printTrace)
            std::printf("  trace: %s\n", text.c_str());
    }

    std::map<std::string, int> commands;
    std::map<std::string, std::string> dvars;
    bool printTrace = false;
    bool printCommands = false;

private:
    // "setDvar" name "value"
    void SetDvar(const std::string &text)
    {
        const size_t name = text.find(' ');
        const size_t value = name == std::string::npos ? name : text.find(" \"", name + 1);
        if (value == std::string::npos)
            return;
        const size_t end = text.rfind('"');
        dvars[text.substr(name + 1, value - name - 1)] =
            end > value + 2 ? text.substr(value + 2, end - value - 2) : std::string();
    }
};

struct Options
{
    int frames = 30;
    bool trace = false;
    bool commands = false;
    std::vector<std::string> invokes;
    std::string fonts; // where cmfont1_glyphs.gfx and the others are; they come from ui_sf_mp.ff
};

// Returns whether the movie ran without a problem of ours: anything unknown, uncaught or fatal.
static bool Check(const std::string &path, const Options &options)
{
    s_warnings.clear();
    DummyGame game;
    game.printTrace = options.trace;
    game.printCommands = options.commands;
    gfx::movie::FontLibrary fonts;
    Player player(game);
    if (!options.fonts.empty() && !gfx::avm1::LoadMenuFonts(fonts, options.fonts, 0))
        std::printf("  the fonts are not all in %s\n", options.fonts.c_str());
    player.SetFontLibrary(&fonts);
    std::printf("%s\n", path.c_str());
    bool good = player.Load(path);
    if (good)
    {
        player.SetVariable("_global.xbox", true); // the game does this as well, on the PC too
        for (int i = 0; i < options.frames; i++)
            player.Advance(1.0 / 30.0);
        for (const std::string &invoke : options.invokes)
        {
            const bool found = player.Invoke(invoke);
            std::printf("  invoke %s: %s\n", invoke.c_str(), found ? "done" : "no such method");
            for (int i = 0; i < options.frames; i++)
                player.Advance(1.0 / 30.0);
        }
        const auto &s = player.Machine().statistics;
        std::printf("  %u frames, %llu instructions, %u unknown opcodes, %u uncaught errors, %u reports\n",
                    player.FrameCount(), static_cast<unsigned long long>(s.instructions), s.unknownOpcodes,
                    s.uncaughtErrors, s.reports);
        good = s.unknownOpcodes == 0 && s.uncaughtErrors == 0;
    }
    for (const auto &[command, count] : game.commands)
        std::printf("  command %s x%d\n", command.c_str(), count);
    for (const std::string &warning : s_warnings)
        std::printf("  %s\n", warning.c_str());
    return good;
}

int main(int argc, char **argv)
{
    Options options;
    std::vector<std::string> movies;
    for (int i = 1; i < argc; i++)
    {
        if (!std::strcmp(argv[i], "--frames") && i + 1 < argc)
            options.frames = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--invoke") && i + 1 < argc)
            options.invokes.push_back(argv[++i]);
        else if (!std::strcmp(argv[i], "--fonts") && i + 1 < argc)
            options.fonts = argv[++i];
        else if (!std::strcmp(argv[i], "--trace"))
            options.trace = true;
        else if (!std::strcmp(argv[i], "--commands"))
            options.commands = true;
        else
            movies.push_back(argv[i]);
    }
    if (movies.empty())
    {
        std::printf("usage: avm1_check [--frames N] [--fonts folder] [--trace] [--commands] [--invoke path] movie.gfx ...\n");
        return 1;
    }
    int bad = 0;
    for (const std::string &movie : movies)
        bad += !Check(movie, options);
    std::printf("%zu movies, %d with problems\n", movies.size(), bad);
    return bad ? 1 : 0;
}

#endif
