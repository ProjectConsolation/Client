#pragma once

// The windows on the screen in which messages appear and fade: kills, chat, bold messages, subtitles.

#include <cstdint>

namespace qos
{

struct Font_s;
struct Material;

// Channels of the messages: con_channels.cpp
enum ConMessageChannel : int32_t
{
    CON_CHANNEL_GAME_NOTIFY = 2,
    CON_CHANNEL_BOLD_GAME = 3,
    CON_CHANNEL_SUBTITLES = 4,
    CON_CHANNEL_OBITUARIES = 5,
};

enum ConMessageFlags : int32_t
{
    CON_MESSAGE_TYPEWRITER = 1,
    CON_MESSAGE_STEADY = 2,    // my name: the letters do not flicker
    CON_MESSAGE_COMPLETED = 4, // my name: con_typewriter_color_completed
    CON_MESSAGE_FAILED = 8,    // my name: con_typewriter_color_failed
};

void Con_InitMessageWindows();
void Con_ClearNotify();
void Con_TimeNudged(int32_t delta);
void Con_TimeJumped();

// duration in ms, 0: that of the window. width in pixels of the font, 0: that of the console.
void CL_ConsolePrint(int32_t channel, const char *text, int32_t duration, int32_t width, int32_t flags);
void CL_DeathMessagePrint(const char *attacker, char attackerColor, const char *target, char targetColor,
    Material *icon, float iconWidth, float iconHeight, bool horzFlipIcon);
// The item of a hud menu. mode: 0 down, 1 up from the bottom, newest last; 2 down, newest first; 3 up
void Con_DrawGameMessageWindow(int32_t window, int32_t x, int32_t y, int32_t horzAlign, int32_t vertAlign, Font_s *font,
    float textScale, const float *color, int32_t textStyle, int32_t textAlignMode, int32_t mode);

} // namespace qos
