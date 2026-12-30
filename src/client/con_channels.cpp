// The channels that messages are printed on, and which of them each window shows.

#include "con_channels.h"

#include <qcommon/cmd.h>
#include <qcommon/qcommon.h>
#include <universal/q_shared.h>

#include <cstring>

constexpr int32_t MAX_CHANNELS = 256;
constexpr int32_t GAME_WINDOW_COUNT = 4;

struct PrintChannel
{
    char name[32];
    bool allowScript;
};

// 0x11260C08
struct PrintChannelGlob
{
    PrintChannel channels[MAX_CHANNELS];
    bool isShown[CON_DEST_COUNT][MAX_CHANNELS]; // bits in the DLL
};
static PrintChannelGlob pcGlob;

// jb_mp_s: 0x1055CCC0
static const char *const s_builtinChannels[] = {
    "dontfilter", "error", "gamenotify", "boldgame", "subtitle", "obituary", "logfile_only", "console_only", "gfx",
    "sound", "files", "devgui", "profile", "ui", "client", "server", "system", "playerweap", "ai", "anim", "physics",
    "fx", "leaderboards", "parserscript", "script", "massive",
};
static_assert(ARRAY_COUNT(s_builtinChannels) == CON_BUILTIN_CHANNEL_COUNT);

// jb_mp_s: 0x1031AD40
bool Con_OpenChannel(const char *name, bool allowScript)
{
    for (PrintChannel &channel : pcGlob.channels)
    {
        if (!channel.name[0])
        {
            I_strncpyz(channel.name, name, sizeof(channel.name));
            channel.allowScript = allowScript;
            return true;
        }
        if (!I_strnicmp(channel.name, name, sizeof(channel.name)))
            return true;
    }
    return false;
}

bool Con_IsChannelOpen(uint32_t channel)
{
    return channel < MAX_CHANNELS && pcGlob.channels[channel].name[0];
}

const char *Con_GetChannelName(uint32_t channel)
{
    return pcGlob.channels[channel].name;
}

// jb_mp_s: 0x1031AF20
bool Con_GetChannel(const char *name, int32_t *channel)
{
    for (int32_t i = 0; i < MAX_CHANNELS; ++i)
    {
        if (!pcGlob.channels[i].name[0] || I_stricmp(name, pcGlob.channels[i].name))
            continue;
        *channel = i;
        return true;
    }
    return false;
}

// jb_mp_s: 0x1031AC60. flags: bits 5 to 9 are the kind of error of the message.
bool Con_IsChannelVisible(print_msg_dest_t dest, int32_t channel, int32_t flags)
{
    if (!Con_IsChannelOpen((uint32_t)channel))
        return false;
    // The small console shows what the large one does, without the messages of the game.
    if (dest == CON_DEST_MINICON)
    {
        if (channel == CON_CHANNEL_GAMENOTIFY || channel == CON_CHANNEL_BOLDGAME || channel == CON_CHANNEL_SUBTITLE)
            return false;
        dest = CON_DEST_CONSOLE;
    }
    if (dest == CON_DEST_CONSOLE && channel == CON_CHANNEL_DONT_FILTER)
        return true;
    if (pcGlob.isShown[dest][channel])
        return true;
    const int32_t error = flags >> 5 & 0x1F;
    return (error == 2 || error == 3) && pcGlob.isShown[dest][CON_CHANNEL_ERROR];
}

// jb_mp_s: 0x1031B070. channelName can have wildcards. Channel 0 is not touched.
static void Con_FilterShowChannel(print_msg_dest_t dest, const char *channelName, bool show)
{
    int32_t count = 0;
    for (int32_t i = 1; i < MAX_CHANNELS; ++i)
    {
        const PrintChannel &channel = pcGlob.channels[i];
        if (!channel.name[0] || I_stricmpwild(channelName, channel.name) || pcGlob.isShown[dest][i] == show)
            continue;
        pcGlob.isShown[dest][i] = show;
        Com_Printf(CON_CHANNEL_DONT_FILTER, show ? "Adding channel: %s\n" : "Hiding channel: %s\n", channel.name);
        ++count;
    }
    if (!count)
        Com_Printf(CON_CHANNEL_DONT_FILTER, "No channels added or hidden\n");
}

// jb_mp_s: 0x1031B220. Names with spaces or commas between them.
static void Con_InitChannelsForDestFromList(print_msg_dest_t dest, const char *channelNames)
{
    Con_FilterShowChannel(dest, "*", false);
    for (const char *name = channelNames; *name;)
    {
        const size_t length = strcspn(name, " ,");
        if (length)
        {
            char channelName[256];
            if (length + 1 > sizeof(channelName))
                Com_Error(ERR_DROP, "Channel name too long in specified list: \"%s\"\n", channelNames);
            I_strncpyz(channelName, name, (int)length + 1);
            Con_FilterShowChannel(dest, channelName, true);
        }
        name += length;
        if (*name)
            ++name;
    }
}

// jb_mp_s: 0x1031B320
static void Con_InitGameMsgChannels()
{
    // The dvar system keeps the pointers.
    static char names[GAME_WINDOW_COUNT][25];
    static char descriptions[GAME_WINDOW_COUNT][91];
    static const char *const defaults[GAME_WINDOW_COUNT] = { "gamenotify obituary", "boldgame", "subtitle", "" };
    const dvar_t *filters[GAME_WINDOW_COUNT];
    for (int32_t i = 0; i < GAME_WINDOW_COUNT; ++i)
    {
        Com_sprintf(names[i], sizeof(names[i]), "con_gameMsgWindow%dFilter", i);
        Com_sprintf(descriptions[i], sizeof(descriptions[i]),
            "Space-separated list of console channels that should be displayed in game message window %d", i);
        filters[i] = Dvar_RegisterString(
            names[i], (char *)defaults[i], DVAR_ARCHIVE | DVAR_SERVERINFO | DVAR_LATCH, descriptions[i]);
    }
    for (int32_t i = 0; i < GAME_WINDOW_COUNT; ++i)
        Con_InitChannelsForDestFromList((print_msg_dest_t)(CON_DEST_GAME_FIRST + i), filters[i]->current.string);
}

// ---- Commands ----

// jb_mp_s: 0x1031B010
static void Con_ChannelList_f()
{
    for (int32_t i = 1; i < MAX_CHANNELS; ++i)
        if (pcGlob.channels[i].name[0])
            Com_Printf(CON_CHANNEL_DONT_FILTER, "%s\n", pcGlob.channels[i].name);
}

// jb_mp_s: 0x1031AF90
static void Con_FilterList_f()
{
    for (int32_t i = 1; i < MAX_CHANNELS; ++i)
        if (pcGlob.channels[i].name[0] && pcGlob.isShown[CON_DEST_CONSOLE][i])
            Com_Printf(CON_CHANNEL_DONT_FILTER, "%s\n", pcGlob.channels[i].name);
}

// jb_mp_s: 0x1031B170
static void Con_FilterFromCommand(bool show)
{
    const int32_t argc = Cmd_Argc();
    if (argc < 2)
    {
        Com_Printf(
            CON_CHANNEL_DONT_FILTER, "USAGE: %s <channel>\n<channel> may include wildcards */?\n", Cmd_Argv(0));
        return;
    }
    for (int32_t i = 1; i < argc; ++i)
        Con_FilterShowChannel(CON_DEST_CONSOLE, Cmd_Argv(i), show);
    dvar_modifiedFlags |= DVAR_ARCHIVE;
}

// jb_mp_s: 0x1031B210
static void Con_FilterAdd_f()
{
    Con_FilterFromCommand(true);
}

// jb_mp_s: 0x1031B200
static void Con_FilterRemove_f()
{
    Con_FilterFromCommand(false);
}

// jb_mp_s: 0x1031B3B0
void Con_InitChannels()
{
    pcGlob = {};
    for (const char *name : s_builtinChannels)
        Con_OpenChannel(name, false);
    pcGlob.channels[CON_CHANNEL_SCRIPT].allowScript = true;

    const dvar_t *const filter = Dvar_RegisterString(
        "con_default_console_filter", "*", DVAR_NOFLAG, "Default channel filter for the console destination.");
    Con_FilterShowChannel(CON_DEST_CONSOLE, filter->current.string, true);
    Con_FilterShowChannel(CON_DEST_MINICON, "std", true);
    Con_FilterShowChannel(CON_DEST_MINICON, "error", true);
    Con_FilterShowChannel(CON_DEST_ERROR, "error", true);
    Con_InitGameMsgChannels();

    static cmd_function_s channelList, filterAdd, filterRemove, filterList;
    Cmd_AddCommandInternal("con_channellist", Con_ChannelList_f, &channelList);
    Cmd_AddCommandInternal("con_showchannel", Con_FilterAdd_f, &filterAdd);
    Cmd_AddCommandInternal("con_hidechannel", Con_FilterRemove_f, &filterRemove);
    Cmd_AddCommandInternal("con_visiblechannellist", Con_FilterList_f, &filterList);
}
