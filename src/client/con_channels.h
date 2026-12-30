#pragma once

// The channels that messages are printed on. CON_CHANNEL_... in qcommon.h are the numbers of the built-in ones.

#include <cstdint>

// Who shows messages. SUQOS: DEVIATION - in the DLL the console is 0 and the windows of the game are 3 to 6.
enum print_msg_dest_t : int32_t
{
    CON_DEST_GAME_FIRST = 0x0,
    CON_DEST_GAME_LAST = 0x3,
    CON_DEST_CONSOLE = 0x4,
    CON_DEST_MINICON = 0x5,
    CON_DEST_ERROR = 0x6,
    CON_DEST_COUNT = 0x7,
};

void Con_InitChannels();
bool Con_OpenChannel(const char *name, bool allowScript); // true also when it is open
bool Con_GetChannel(const char *name, int32_t *channel);
bool Con_IsChannelOpen(uint32_t channel);
bool Con_IsChannelVisible(print_msg_dest_t dest, int32_t channel, int32_t flags);
const char *Con_GetChannelName(uint32_t channel);
