// What the scripts of the movies ask of the game: getURL("FSCommand:<command>", argument).
// Table of names: 0x10561780, functions: 0x10002280 (1 to 5) and 0x1040F9F0 (from 6).

#include "sf_local.h"

#include "sf_render.h"

#include "gfx_d3d/r_cinematic.h"
#include "gfx_d3d/r_gfx.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace qos
{

using gfx::avm1::GameValue;
using gfx::avm1::Player;

constexpr float NO_FEEDER = -1.0f;

class SfCommands final : public gfx::avm1::Avm1Game
{
public:
    explicit SfCommands(SfPlayStream *stream) : stream_(stream) {}

    void FsCommand(Player &player, const std::string &command, const std::string &argument) override;

    using Function = void (SfCommands::*)(Player &player, const char *argument);
    struct Entry
    {
        const char *name;
        Function function; // null: does nothing
    };

private:
    static const Entry s_commands[];

    UiMovieEvent MakeEvent(UiMovieEventType type) const
    {
        UiMovieEvent event{};
        event.type = type;
        event.localClientNum = stream_->localClientNum;
        return event;
    }

    void RunGameScript(Player &, const char *argument);
    void GetDvar(Player &player, const char *argument);
    void Translate(Player &player, const char *argument);
    void TranslateIcons(Player &player, const char *argument);
    void GetLauncherInfo(Player &player, const char *);
    void FeederStart(Player &, const char *argument);
    void FeederStop(Player &, const char *);
    void Close(Player &, const char *argument);
    void FeederGetInfo(Player &, const char *argument);
    void ShowGamerCard(Player &, const char *argument);
    void KickPlayer(Player &, const char *argument);
    void ApplyPlaylist(Player &player, const char *argument);
    void TextureSwap(Player &, const char *argument);
    void GetRecommendedPlayers(Player &player, const char *);
    void AreWeLobbyHost(Player &player, const char *);
    void AreWePartyHost(Player &player, const char *);
    void FeederSelect(Player &, const char *argument);
    void KeyBinding(Player &player, const char *argument);
    void GetBindings(Player &player, const char *argument);
    void GetBindingKeycode(Player &player, const char *);
    void GetArray(Player &player, const char *argument);
    void GetRecommended(Player &player, const char *);
    void QuickKill(Player &, const char *argument);
    void PlayVideo(Player &, const char *argument);
    void PauseVideo(Player &, const char *argument);
    void LoopVideo(Player &, const char *argument);
    void NoLoopVideo(Player &, const char *argument);
    void RestartVideo(Player &, const char *argument);
    void StreamVideo(Player &, const char *argument);
    void StreamVideoNoLoop(Player &, const char *argument);
    void StopStreamVideo(Player &, const char *);
    void IsSystemUiActive(Player &player, const char *);
    void IsSignedIn(Player &player, const char *);

    SfPlayStream *stream_;
    float activeFeeder_ = NO_FEEDER; // 0x1056181C. Nothing reads it in the DLL.
};

const SfCommands::Entry SfCommands::s_commands[] = {
    { "none", nullptr },
    { "run_game_script", &SfCommands::RunGameScript },
    { "set_dvar", &SfCommands::RunGameScript }, // the argument is a menu script: "setDvar" name "value"
    { "get_dvar", &SfCommands::GetDvar },
    { "translate", &SfCommands::Translate },
    { "translate_icons", &SfCommands::TranslateIcons },
    { "get_launcher_info", &SfCommands::GetLauncherInfo },
    { "feeder_start", &SfCommands::FeederStart },
    { "feeder_stop", &SfCommands::FeederStop },
    { "close", &SfCommands::Close },
    { "feeder_get_info", &SfCommands::FeederGetInfo },
    { "show_gamer_card", &SfCommands::ShowGamerCard },
    { "kick_player", &SfCommands::KickPlayer },
    { "apply_playlist", &SfCommands::ApplyPlaylist },
    { "texture_swap", &SfCommands::TextureSwap },
    { "getrecommendedplayers", &SfCommands::GetRecommendedPlayers },
    { "arewelobbyhost", &SfCommands::AreWeLobbyHost },
    { "arewepartyhost", &SfCommands::AreWePartyHost },
    { "feeder_select", &SfCommands::FeederSelect },
    { "key_binding", &SfCommands::KeyBinding },
    { "get_bindings", &SfCommands::GetBindings },
    { "get_binding_keycode", &SfCommands::GetBindingKeycode },
    { "get_array", &SfCommands::GetArray },
    { "get_recommended", &SfCommands::GetRecommended },
    { "mem_reset", nullptr },
    { "request_data", nullptr }, // sends the menus an event 25, which they do not know (0x1040F160, 0x102E1370)
    { "quickkill", &SfCommands::QuickKill },
    { "play_video", &SfCommands::PlayVideo },
    { "pause_video", &SfCommands::PauseVideo },
    { "loop_video", &SfCommands::LoopVideo },
    { "noloop_video", &SfCommands::NoLoopVideo },
    { "restart_video", &SfCommands::RestartVideo },
    { "attach_video", nullptr },
    { "stream_video", &SfCommands::StreamVideo },
    { "stream_video_noloop", &SfCommands::StreamVideoNoLoop },
    { "stop_stream_video", &SfCommands::StopStreamVideo },
    { "is_sysui_active", &SfCommands::IsSystemUiActive },
    { "is_signed_in", &SfCommands::IsSignedIn },
    { "test", nullptr },
};

// jb_mp_s: 0x10002280. A command that is not in the table is ignored, as in the DLL (set_late_dvar is one).
void SfCommands::FsCommand(Player &player, const std::string &command, const std::string &argument)
{
    constexpr size_t getDvar = 3, lastPrinted = 5;
    for (size_t i = 1; i < std::size(s_commands); ++i)
    {
        const Entry &entry = s_commands[i];
        if (_stricmp(entry.name, command.c_str()))
            continue;
        if (entry.function)
            (this->*entry.function)(player, argument.c_str());
        if (i <= lastPrinted && i != getDvar)
            SF_Printf(SF_CHANNEL_UI, "SCALEFORM: ActionScript command: %s, argument: %s \n", command.c_str(), argument.c_str());
        return;
    }
}

// jb_mp_s: 0x1040D9C0, 0x1040D990
void SfCommands::RunGameScript(Player &, const char *argument)
{
    UiMovieEvent event = MakeEvent(SF_EVENT_SCRIPT);
    event.text = argument;
    g_sfHost.handleEvent(&event);
}

// jb_mp_s: 0x1040C860
void SfCommands::GetDvar(Player &player, const char *argument)
{
    const char *text = g_sfHost.dvarText(argument);
    player.SetVariable(std::string("_global.dvars.") + argument, g_sfHost.dvarIsString(argument) ? SF_ToUtf8(text) : std::string(text));
}

// jb_mp_s: 0x1040DC10
void SfCommands::Translate(Player &player, const char *argument)
{
    player.SetVariable(std::string("_global.dvars.strings.") + argument, SF_ToUtf8(g_sfHost.localizeMessage(argument)));
}

// jb_mp_s: 0x1040D9F0
void SfCommands::TranslateIcons(Player &player, const char *argument)
{
    const std::string source = g_sfHost.localizeMessage(*argument == '@' ? argument + 1 : argument);
    std::string text;
    for (size_t at = 0; at < source.size();)
    {
        const size_t begin = source.find("[[{", at);
        const size_t end = begin == std::string::npos ? begin : source.find("}]]", begin);
        if (end == std::string::npos)
        {
            text += SF_ToUtf8(source.c_str() + at);
            break;
        }
        text += SF_ToUtf8(source.substr(at, begin - at).c_str());
        const std::string command = source.substr(begin + 3, end - begin - 3);
        UiMovieEvent event = MakeEvent(SF_EVENT_GET_BINDING_TEXT);
        event.text = command.c_str();
        g_sfHost.handleEvent(&event);
        text += SF_ToUtf8(event.bindingText);
        at = end + 3;
    }
    player.SetVariable(std::string("_global.dvars.strings.") + argument, text);
}

// jb_mp_s: 0x1040EA00
void SfCommands::GetLauncherInfo(Player &player, const char *)
{
    player.Invoke("as.shared.GlobalFunctions.SetDvar", { "launchScreen", "mpmainmenu" });
    g_sfHost.addCommandText("set cin_firstRunDone 1\n");
}

void SfCommands::FeederStart(Player &, const char *argument)
{
    activeFeeder_ = (float)atof(argument);
}

void SfCommands::FeederStop(Player &, const char *)
{
    activeFeeder_ = NO_FEEDER;
}

// jb_mp_s: 0x1040F830
void SfCommands::Close(Player &, const char *argument)
{
    UiMovieEvent event = MakeEvent(SF_EVENT_CLOSE_MENU);
    event.text = argument;
    g_sfHost.handleEvent(&event);
}

// jb_mp_s: 0x1040F7A0. "<feeder> <columns> <first row> <rows>"; the columns are not used.
void SfCommands::FeederGetInfo(Player &, const char *argument)
{
    UiMovieEvent event = MakeEvent(SF_EVENT_FEEDER_DATA);
    int columns = 0, start = 0, rows = 0;
    sscanf(argument, "%f %d %d %d", &event.feeder, &columns, &start, &rows);
    event.movie = stream_;
    event.index = start;
    event.count = rows;
    g_sfHost.handleEvent(&event);
}

// jb_mp_s: 0x1040F6E0. "p<index>": of the party, else of the lobby.
void SfCommands::ShowGamerCard(Player &, const char *argument)
{
    UiMovieEvent event = MakeEvent(SF_EVENT_GAMERCARD);
    event.party = *argument == 'p';
    event.index = *argument ? atoi(argument + 1) : 0;
    g_sfHost.handleEvent(&event);
}

// jb_mp_s: 0x1040F6A0
void SfCommands::KickPlayer(Player &, const char *argument)
{
    UiMovieEvent event = MakeEvent(SF_EVENT_KICK);
    event.index = atoi(argument);
    g_sfHost.handleEvent(&event);
}

// jb_mp_s: 0x1040F860
void SfCommands::ApplyPlaylist(Player &player, const char *argument)
{
    UiMovieEvent event = MakeEvent(SF_EVENT_PLAYLIST_RULES);
    event.index = atoi(argument);
    g_sfHost.handleEvent(&event);
    const char *description = g_sfHost.playlistDescription(event.index);
    player.Invoke("as.frontend.GlobalFunctions.SetPlaylistDesc", { description ? SF_ToUtf8(description) : std::string(), GameValue() });
}

// "<index>=<material>". jb_mp_s: 0x1040E330
void SfCommands::TextureSwap(Player &, const char *argument)
{
    const char *equals = strchr(argument, '=');
    const char *name = equals ? equals + 1 : "";
    sf::Render_SwapImage(atoi(argument), *name ? Material_RegisterHandle(name) : rgp.defaultMaterial);
}

// jb_mp_s: 0x1040E120
void SfCommands::GetRecommendedPlayers(Player &player, const char *)
{
    const int32_t speed = g_sfHost.uploadBitsPerSecond();
    const int players = speed < 128000 ? 2 : speed <= 192000 ? 4 : speed <= 256000 ? 6 : speed <= 384000 ? 10 : 12;
    player.SetVariable("_global.liveRecommendedPlayers", players);
}

// jb_mp_s: 0x1040E0D0
void SfCommands::AreWeLobbyHost(Player &player, const char *)
{
    player.SetVariable("_global.islobbyhost", g_sfHost.isLobbyHost() ? 1 : 0);
}

// jb_mp_s: 0x1040E080
void SfCommands::AreWePartyHost(Player &player, const char *)
{
    player.SetVariable("_global.ispartyhost", g_sfHost.isPartyHost() ? 1 : 0);
}

// "<feeder> <index>". jb_mp_s: 0x1040F730
void SfCommands::FeederSelect(Player &, const char *argument)
{
    UiMovieEvent event = MakeEvent(SF_EVENT_FEEDER_SELECTION);
    int index = 0;
    sscanf(argument, "%f %d", &event.feeder, &index);
    event.movie = stream_;
    event.index = index;
    g_sfHost.handleEvent(&event);
}

// jb_mp_s: 0x1040F5F0
void SfCommands::KeyBinding(Player &player, const char *argument)
{
    UiMovieEvent event = MakeEvent(SF_EVENT_GET_KEY_BINDING);
    event.index = atoi(argument);
    g_sfHost.handleEvent(&event);
    player.SetArrayElement("_global.dvars.keybindings", (uint32_t)event.index, SF_ToUtf8(event.binding ? event.binding : ""));
}

// The arrays commandname and commandbindings grow by one for each new command; the dvar counts them.
// jb_mp_s: 0x1040F410
void SfCommands::GetBindings(Player &player, const char *argument)
{
    UiMovieEvent event = MakeEvent(SF_EVENT_GET_BINDING_TEXT);
    event.text = argument;
    g_sfHost.handleEvent(&event);
    const uint32_t count = (uint32_t)atoi(g_sfHost.dvarText("commandBindIndex"));
    uint32_t index = 0;
    for (; index < count; ++index)
    {
        GameValue name;
        player.GetArrayElement("_global.dvars.commandname", index, name);
        if (name.kind == GameValue::Kind::Text && !_stricmp(argument, name.text.c_str()))
            break;
    }
    if (index == count)
        g_sfHost.setDvar("commandBindIndex", std::to_string(count + 1).c_str());
    player.SetArrayElement("_global.dvars.commandbindings", index, SF_ToUtf8(event.bindingText));
    player.SetArrayElement("_global.dvars.commandname", index, argument);
}

// Meant to be two keys each for forward, back, left and right. The DLL asks the menus with an event 21, which they do
// not know, so all are 0. jb_mp_s: 0x1040F190
void SfCommands::GetBindingKeycode(Player &player, const char *)
{
    for (uint32_t i = 0; i < 8; ++i)
        player.SetArrayElement("_global.dvars.lockpickAlternate", i, 0);
}

// jb_mp_s: 0x1040F010
void SfCommands::GetArray(Player &player, const char *argument)
{
    const int32_t count = g_sfHost.dvarEnumCount(argument);
    for (int32_t i = 0; i < count; ++i)
        player.SetArrayElement(std::string("_global.dvars.") + argument, (uint32_t)i, g_sfHost.dvarEnumText(argument, i));
}

// jb_mp_s: 0x1040F930
void SfCommands::GetRecommended(Player &player, const char *)
{
    const char *name, *value;
    for (int32_t i = 0; g_sfHost.recommendedSetting(i, &name, &value); ++i)
    {
        player.SetArrayElement("_global.dvars.optimizedNames", (uint32_t)i, name);
        player.SetArrayElement("_global.dvars.optimizedValues", (uint32_t)i, value);
    }
}

// The state of a take-down in single player (0x1040E2A0, dword_105618DC). Nothing in this client reads it.
void SfCommands::QuickKill(Player &, const char *) {}

static void ReportMissingVideo(bool found, const char *name)
{
    if (!found)
        SF_Printf(SF_CHANNEL_UI, "SCALEFORM: No such bink movie: %s \n", name);
}

void SfCommands::PlayVideo(Player &, const char *argument)
{
    ReportMissingVideo(R_MovieVideo_Pause(argument, false), argument);
}

void SfCommands::PauseVideo(Player &, const char *argument)
{
    ReportMissingVideo(R_MovieVideo_Pause(argument, true), argument);
}

// jb_mp_s: 0x1040E990
void SfCommands::LoopVideo(Player &, const char *argument)
{
    ReportMissingVideo(R_MovieVideo_SetLooping(argument, true), argument);
}

void SfCommands::NoLoopVideo(Player &, const char *argument)
{
    ReportMissingVideo(R_MovieVideo_SetLooping(argument, false), argument);
}

// jb_mp_s: 0x1040E940
void SfCommands::RestartVideo(Player &, const char *argument)
{
    ReportMissingVideo(R_MovieVideo_Restart(argument), argument);
}

constexpr uint32_t STREAM_VIDEO_FLAG = 0x100; // not tested anywhere

void SfCommands::StreamVideo(Player &, const char *argument)
{
    R_Cinematic_StartPlayback(argument, STREAM_VIDEO_FLAG | CINEMATIC_LOOPING);
}

void SfCommands::StreamVideoNoLoop(Player &, const char *argument)
{
    R_Cinematic_StartPlayback(argument, STREAM_VIDEO_FLAG);
}

void SfCommands::StopStreamVideo(Player &, const char *)
{
    R_Cinematic_StopPlayback();
}

// jb_mp_s: 0x1040E190
void SfCommands::IsSystemUiActive(Player &player, const char *)
{
    player.Invoke("as.shared.GlobalFunctions.SetDvar", { "is_sysui_active", g_sfHost.isSystemUiActive() });
}

// jb_mp_s: 0x1040E6D0
void SfCommands::IsSignedIn(Player &player, const char *)
{
    player.Invoke("as.shared.GlobalFunctions.SetDvar", { "is_signed_in", g_sfHost.isSignedIn() });
}

std::unique_ptr<gfx::avm1::Avm1Game> SF_MakeCommandHandler(SfPlayStream *stream)
{
    return std::make_unique<SfCommands>(stream);
}

} // namespace qos
