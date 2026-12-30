#pragma once

// What the files of this folder share.
//   sf_main.cpp         play streams, fonts, texts, input, what the game tells the movies
//   sf_commands.cpp     what the movies ask of the game
//   sf_files.cpp        files and messages of the player (src/ui/gfx/gfx_host.h)
//   sf_render.cpp       drawing
//   sf_glyph_cache.cpp  glyphs with outlines

#include "sf_public.h"

#include "ui/gfx/avm1/avm1_player.h"

#include <memory>
#include <string>

namespace qos
{

extern SfHost g_sfHost;

constexpr int32_t SF_MAX_PLAY_STREAMS = 8;
constexpr int32_t SF_CHANNEL_UI = 13;
constexpr int32_t SF_CHANNEL_SYSTEM = 16;

struct SfPlayStream // 644 bytes at 0x11A761E0 + 4
{
    std::string name;     // 0: what the menus call it
    std::string fileName; // 256
    int32_t index = 0;    // 628
    int32_t localClientNum = 0; // 560
    std::unique_ptr<gfx::avm1::Avm1Game> game;
    std::unique_ptr<gfx::avm1::Player> player; // 552
    float speed = 1.0f;      // 584
    int32_t viewWidth = 0;   // of the last picture; at first the size of the movie
    int32_t viewHeight = 0;
    int32_t mouseX = 0;      // 592
    int32_t mouseY = 0;      // 596
    uint32_t startTime = 0;  // 604
    uint32_t lastTime = 0;   // 608
    uint32_t nextTime = 0;   // 612
    uint32_t advanceCount = 0; // 616
    bool isPaused = false;   // 620
};

void SF_Printf(int32_t channel, const char *fmt, ...);

// The game's 8-bit text (of the language's code page) as UTF-8. jb_mp_s: 0x103C9AA0
std::string SF_ToUtf8(const char *text);

// The commands of the scripts. jb_mp_s: 0x10002280, 0x1040F9F0
std::unique_ptr<gfx::avm1::Avm1Game> SF_MakeCommandHandler(SfPlayStream *stream);

} // namespace qos
