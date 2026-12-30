// The message windows. The console's own window is the base's; the mini console and the error window, which only
// developers of the original could open, are not here.

#include "cl_console.h"

#include "cl_keys.h"
#include "cl_local.h"
#include "cl_public.h"
#include "con_channels.h"
#include "universal/snap_float.h"

#include <gfx_d3d/r_gfx.h>
#include <gfx_d3d/r_rendercmds.h>
#include <qcommon/com_base.h>
#include <sound/snd_public.h>
#include <ui/screen_placement.h>
#include <ui/ui_local.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace qos
{

constexpr int32_t CON_GAME_WINDOWS = 4;
constexpr int32_t CON_WINDOW_LINES = 12; // the largest line count, 9, and the padding
constexpr int32_t CON_WINDOW_PADDING = 3;
constexpr int32_t CON_WINDOW_TEXT = 2048;
constexpr int32_t CON_LINE_LETTERS = 512;
constexpr int32_t CON_CONSOLE_WIDTH = 620; // of a text without its own width
constexpr char CON_DEFAULT_COLOR = '7';

struct ConMessage
{
    int32_t startTime;
    int32_t endTime;
};

struct ConMessageLine
{
    int32_t messageIndex;
    int32_t textBufPos;
    int32_t textBufSize;
    int32_t typingStartTime;
    int32_t lastTypingSoundTime;
    int32_t flags;
};

// Both arrays and the text are rings. 0x11278FDC, 52 bytes
struct ConMessageWindow
{
    ConMessageLine lines[CON_WINDOW_LINES];
    ConMessage messages[CON_WINDOW_LINES];
    char text[CON_WINDOW_TEXT];
    int32_t lineCount;
    int32_t scrollTime;
    int32_t fadeIn;
    int32_t fadeOut;
    int32_t textBufPos;
    int32_t firstLineIndex;
    int32_t activeLineCount;
    int32_t messageIndex;

    int32_t LineIndex(int32_t number) const { return (number + firstLineIndex) % lineCount; }
    ConMessageLine &Line(int32_t number) { return lines[LineIndex(number)]; }
    ConMessage &MessageOf(const ConMessageLine &line) { return messages[line.messageIndex]; }
    void Clear() { textBufPos = messageIndex = firstLineIndex = activeLineCount = 0; }
};

struct ConWindowDvars
{
    dvar_s *messageTime;
    dvar_s *lineCount;
    dvar_s *scrollTime;
    dvar_s *fadeInTime;
    dvar_s *fadeOutTime;
};

static struct
{
    ConMessageWindow windows[CON_GAME_WINDOWS];
    char line[CON_LINE_LETTERS]; // what is not in a window yet
    int32_t lineLength;
    int32_t prevChannel;
    bool isPrinting;
    ConWindowDvars dvars[CON_GAME_WINDOWS];
    dvar_s *printSpeed;
    dvar_s *decayStartTime;
    dvar_s *decayDuration;
    dvar_s *colorUpdated;
    dvar_s *colorCompleted;
    dvar_s *colorFailed;
    dvar_s *deathMessageWidth;
} s_messages;

static int32_t DvarInt(const dvar_s *dvar)
{
    return *(const int32_t *)base::Dvar_Current(dvar);
}

static float DvarFloat(const dvar_s *dvar)
{
    return *(const float *)base::Dvar_Current(dvar);
}

static int32_t DvarMilliseconds(const dvar_s *dvar)
{
    return SnapFloatToInt((float)(DvarFloat(dvar) * 1000.0));
}

// ---- start ----

static dvar_s *RegisterWindowFloat(const char *name, const char *description, int32_t window, float value)
{
    // The base keeps both texts.
    char fullName[64], fullDescription[128];
    std::snprintf(fullName, sizeof(fullName), "con_gameMsgWindow%d%s", window, name);
    std::snprintf(fullDescription, sizeof(fullDescription), "%s game message window %d", description, window);
    base::DvarDef def;
    def.name = _strdup(fullName);
    def.type = base::DvarType::Float;
    def.reset.vector[0] = value;
    def.floatMax = FLT_MAX;
    def.description = _strdup(fullDescription);
    return base::Dvar_Register(def);
}

static dvar_s *RegisterInt(const char *name, int32_t value, int32_t low, int32_t high, const char *description)
{
    base::DvarDef def;
    def.name = name;
    def.type = base::DvarType::Int;
    def.reset.integer = value;
    def.intMin = low;
    def.intMax = high;
    def.description = description;
    return base::Dvar_Register(def);
}

static dvar_s *RegisterColor(const char *name, float r, float g, float b, const char *description)
{
    base::DvarDef def;
    def.name = name;
    def.type = base::DvarType::Vec4;
    def.reset.vector[0] = r;
    def.reset.vector[1] = g;
    def.reset.vector[2] = b;
    def.reset.vector[3] = 1.0f;
    def.floatMax = 1.0f;
    def.description = description;
    return base::Dvar_Register(def);
}

// jb_mp_s: 0x10314090 and 0x10313470, the parts for the game windows
void Con_InitMessageWindows()
{
    static const float messageTimes[CON_GAME_WINDOWS] = { 5.0f, 8.0f, 5.0f, 5.0f };
    static const int32_t lineCounts[CON_GAME_WINDOWS] = { 4, 5, 7, 5 };
    for (int32_t i = 0; i < CON_GAME_WINDOWS; ++i)
    {
        ConWindowDvars &dvars = s_messages.dvars[i];
        dvars.messageTime = RegisterWindowFloat("MsgTime", "On screen time for game messages in seconds in", i, messageTimes[i]);
        char name[64], description[128];
        std::snprintf(name, sizeof(name), "con_gameMsgWindow%dLineCount", i);
        std::snprintf(description, sizeof(description),
            "Maximum number of lines of text visible at once in game message window %d", i);
        dvars.lineCount = RegisterInt(_strdup(name), lineCounts[i], 1, 9, _strdup(description));
        dvars.scrollTime = RegisterWindowFloat("ScrollTime",
            "Time to scroll messages when the oldest message is removed in", i, 0.25f);
        dvars.fadeInTime = RegisterWindowFloat("FadeInTime", "Time to fade in new messages in", i, 0.25f);
        dvars.fadeOutTime = RegisterWindowFloat("FadeOutTime", "Time to fade out old messages in", i, 0.5f);

        ConMessageWindow &window = s_messages.windows[i];
        window = {};
        window.lineCount = DvarInt(dvars.lineCount) + CON_WINDOW_PADDING;
        window.scrollTime = DvarMilliseconds(dvars.scrollTime);
        window.fadeIn = DvarMilliseconds(dvars.fadeInTime);
        window.fadeOut = DvarMilliseconds(dvars.fadeOutTime);
    }
    s_messages.printSpeed = RegisterInt("con_typewriter_printspeed", 50, 0, INT32_MAX,
        "Time (in milliseconds) to print each letter in the line.");
    s_messages.decayStartTime = RegisterInt("con_typewriter_decaystarttime", 6000, 0, INT32_MAX,
        "Time (in milliseconds) to spend between the build and disolve phases.");
    s_messages.decayDuration = RegisterInt("con_typewriter_decayduration", 700, 0, INT32_MAX,
        "Time (in milliseconds) to spend disolving the line away.");
    s_messages.colorUpdated = RegisterColor("con_typewriter_color_updated", 0.86f, 0.86f, 0.86f,
        "Color of typewritten \"updated objective\" text.");
    s_messages.colorCompleted = RegisterColor("con_typewriter_color_completed", 0.86f, 0.86f, 0.86f,
        "Color of typewritten \"completed objective\" text.");
    s_messages.colorFailed = RegisterColor("con_typewriter_color_failed", 0.46f, 0.15f, 0.15f,
        "Color of typewritten \"failed objective\" text.");
    s_messages.deathMessageWidth = RegisterInt("cl_deathMessageWidth", 320, 1, 640, "Pixel width of the obituary area");
}

// jb_mp_s: 0x10313B20
void Con_ClearNotify()
{
    for (ConMessageWindow &window : s_messages.windows)
        window.Clear();
}

// ---- time ----

// The clock was moved a little: messages move with it. jb_mp_s: 0x10313B90, 0x10313090
void Con_TimeNudged(int32_t delta)
{
    const int32_t now = CL_GetServerTime();
    for (ConMessageWindow &window : s_messages.windows)
    {
        int32_t last = -1;
        for (int32_t i = 0; i < window.activeLineCount; ++i)
        {
            const ConMessageLine &line = window.Line(i);
            if (line.messageIndex == last)
                continue;
            last = line.messageIndex;
            ConMessage &message = window.MessageOf(line);
            const int32_t duration = message.endTime - message.startTime;
            message.startTime = std::clamp(message.startTime + delta, 0, std::max(now + 1000, 0));
            message.endTime = message.startTime + duration;
        }
    }
}

// The clock starts anew: every message gets its full time again. jb_mp_s: 0x10313C00
void Con_TimeJumped()
{
    const int32_t now = CL_GetServerTime();
    for (ConMessageWindow &window : s_messages.windows)
    {
        for (int32_t i = 0; i < window.activeLineCount; ++i)
        {
            ConMessage &message = window.MessageOf(window.Line(i));
            message.endTime += now - message.startTime;
            message.startTime = now;
        }
    }
}

// ---- typewriter ----

// The letters without colour codes. jb_mp_s: 0x10314BE0
static int32_t CountPrintedLetters(const ConMessageWindow &window, const ConMessageLine &line)
{
    constexpr int32_t mask = CON_WINDOW_TEXT - 1;
    int32_t letters = 0;
    for (int32_t i = 0; i < line.textBufSize; ++letters)
    {
        const char letters2[3] = { window.text[(i + line.textBufPos) & mask], window.text[(i + 1 + line.textBufPos) & mask], 0 };
        const char *pos = letters2;
        const uint32_t letter = R_ReadCharFromString(&pos);
        i += (int32_t)(pos - letters2);
        const char next = window.text[(i + line.textBufPos) & mask];
        if (letter == '^' && next >= '0' && next <= '9')
            ++i;
    }
    return letters;
}

static int32_t TypingTime(const ConMessageWindow &window, const ConMessageLine &line)
{
    return CountPrintedLetters(window, line) * DvarInt(s_messages.printSpeed);
}

// A line starts when the last one that is typed is complete. jb_mp_s: 0x10315380, 0x10312F70
static int32_t GetNextTypingTime(ConMessageWindow &window)
{
    constexpr int32_t pause = 150;
    constexpr int32_t shortest = 250;
    const int32_t now = CL_GetServerTime();
    for (int32_t i = window.activeLineCount - 1; i >= 0; --i)
    {
        const ConMessageLine &line = window.Line(i);
        if (line.flags & CON_MESSAGE_TYPEWRITER)
            return std::max(line.typingStartTime + TypingTime(window, line) + pause, now + shortest);
    }
    return now + shortest;
}

// jb_mp_s: 0x10317660
static void TypewriterSounds(const ConMessageWindow &window, ConMessageLine &line)
{
    const int32_t now = CL_GetServerTime();
    const int32_t elapsed = now - line.typingStartTime;
    const int32_t lastSound = line.lastTypingSoundTime - line.typingStartTime;
    const int32_t typingTime = TypingTime(window, line);
    const int32_t decayStart = std::max(DvarInt(s_messages.decayStartTime), typingTime);
    const int32_t speed = DvarInt(s_messages.printSpeed);
    const char *sound = nullptr;
    if (elapsed > decayStart)
        sound = lastSound < decayStart ? "ui_pulse_text_delete" : nullptr;
    else if (elapsed <= typingTime && speed)
        sound = lastSound < elapsed / speed * speed ? "ui_pulse_text_type" : nullptr;
    if (!sound)
        return;
    SND_PlayLocalSoundAliasByName(0, sound, SND_SYSTEM_UI);
    line.lastTypingSoundTime = now;
}

// ---- new messages ----

static bool IsWindowOfChannel(int32_t window, int32_t channel, int32_t flags)
{
    return Con_IsChannelVisible((print_msg_dest_t)(CON_DEST_GAME_FIRST + window), channel, flags);
}

// jb_mp_s: 0x10313690
static void FreeOldestLine(ConMessageWindow &window)
{
    --window.activeLineCount;
    if (++window.firstLineIndex == window.lineCount)
        window.firstLineIndex = 0;
}

// jb_mp_s: 0x103147C0
static void CopyLineText(ConMessageWindow &window, ConMessageLine &line)
{
    constexpr int32_t mask = CON_WINDOW_TEXT - 1;
    while (window.activeLineCount)
    {
        const int32_t oldest = window.lines[window.firstLineIndex].textBufPos;
        const int32_t start = window.textBufPos;
        const int32_t end = (start + s_messages.lineLength + 1) & mask;
        const bool isInWay = end < start ? oldest >= start || oldest < end : oldest >= start && oldest < end;
        if (!isInWay)
            break;
        FreeOldestLine(window);
    }
    line.textBufPos = window.textBufPos;
    line.textBufSize = s_messages.lineLength;
    for (int32_t i = 0; i < s_messages.lineLength; ++i)
        window.text[(window.textBufPos + i) & mask] = s_messages.line[i];
    window.textBufPos = (window.textBufPos + s_messages.lineLength) & mask;
    window.text[window.textBufPos] = '\n';
    window.textBufPos = (window.textBufPos + 1) & mask;
}

// jb_mp_s: 0x103155A0
static void AddLineToWindow(ConMessageWindow &window, int32_t flags, bool isComplete)
{
    const int32_t now = CL_GetServerTime();
    ConMessageLine &line = window.Line(window.activeLineCount);
    line.messageIndex = window.messageIndex;
    line.typingStartTime = 0;
    line.lastTypingSoundTime = 0;
    line.flags = flags;
    if (flags & CON_MESSAGE_TYPEWRITER)
    {
        line.typingStartTime = GetNextTypingTime(window);
        // As in the DLL: the length is that of the text that this place of the ring had before.
        const int32_t shown = std::max(TypingTime(window, line), DvarInt(s_messages.decayStartTime));
        window.MessageOf(line).endTime += shown + DvarInt(s_messages.decayDuration) + line.typingStartTime - now;
    }
    CopyLineText(window, line);
    if (!isComplete)
        return;
    if (window.activeLineCount == window.lineCount)
        FreeOldestLine(window);
    ++window.activeLineCount;
    // Lines over the number that is shown fade out early.
    const int32_t tooMany = window.activeLineCount + CON_WINDOW_PADDING - window.lineCount;
    if (tooMany > 0)
    {
        ConMessage &message = window.MessageOf(window.Line(tooMany - 1));
        message.endTime = std::min(message.endTime, now + window.fadeOut);
    }
}

// jb_mp_s: 0x10315780
static void Linefeed(int32_t channel, int32_t flags, bool isComplete)
{
    for (int32_t i = 0; i < CON_GAME_WINDOWS; ++i)
    {
        if (IsWindowOfChannel(i, channel, flags))
            AddLineToWindow(s_messages.windows[i], flags, isComplete);
    }
    if (isComplete)
        s_messages.lineLength = 0;
}

// jb_mp_s: 0x10314A50
static void StartMessage(int32_t channel, int32_t duration, int32_t flags)
{
    const int32_t now = CL_GetServerTime();
    for (int32_t i = 0; i < CON_GAME_WINDOWS; ++i)
    {
        if (!IsWindowOfChannel(i, channel, flags))
            continue;
        ConMessageWindow &window = s_messages.windows[i];
        window.messageIndex = (window.messageIndex + 1) % window.lineCount;
        ConMessage &message = window.messages[window.messageIndex];
        message.startTime = now;
        message.endTime = now + std::max(duration ? duration : DvarMilliseconds(s_messages.dvars[i].messageTime), 0);
    }
}

static void AppendLetters(const char *letters, int32_t count)
{
    // SUQOS: DEVIATION - the DLL writes past its buffer when a word is longer than a line.
    count = std::min(count, CON_LINE_LETTERS - s_messages.lineLength);
    memcpy(s_messages.line + s_messages.lineLength, letters, count);
    s_messages.lineLength += count;
}

// Null: the rest of the text fits. jb_mp_s: 0x10315300
static const char *FindLineEnd(const char *text, int32_t room, int32_t width, const Font_s *font, float scale, bool skipSpaces)
{
    while (skipSpaces && *text == ' ')
        ++text;
    const char *const end = R_TextLineWrapPosition(text, room, width, font, scale);
    return *end ? end : nullptr;
}

// Breaks the text into lines. jb_mp_s: 0x10315900
static void AddText(int32_t channel, const char *text, int32_t duration, int32_t width, int32_t flags)
{
    const bool isGameMessage
        = channel == CON_CHANNEL_GAME_NOTIFY || channel == CON_CHANNEL_BOLD_GAME || channel == CON_CHANNEL_SUBTITLES;
    StartMessage(channel, duration, flags);
    if (channel != s_messages.prevChannel && s_messages.lineLength)
        Linefeed(s_messages.prevChannel, flags, true);

    // The DLL can give messages of sf_objectiveupdate_duration to a movie, but only with the cheat sf_enable_ingame.
    const Font_s *font;
    float scale = 1.0f;
    if (isGameMessage)
    {
        font = UI_GetFontHandle(channel == CON_CHANNEL_BOLD_GAME ? 4 : 0, 0.33333334f);
        scale = (float)(16.00000047683716 / font->pixelHeight);
    }
    else
    {
        font = R_RegisterFont("fonts/consoleFont");
    }
    if (!width)
        width = CON_CONSOLE_WIDTH;

    const char *lineEnd = FindLineEnd(text, CON_LINE_LETTERS - s_messages.lineLength, width, font, scale, false);
    if ((text == lineEnd && s_messages.lineLength) || s_messages.lineLength == CON_LINE_LETTERS)
    {
        Linefeed(channel, flags, true);
        lineEnd = FindLineEnd(text, CON_LINE_LETTERS, width, font, scale, false);
    }
    char color = CON_DEFAULT_COLOR;
    bool isAfterBreak = false; // the spaces at the start of a broken line go
    while (*text)
    {
        const char *const start = text;
        const uint32_t letter = R_ReadCharFromString(&text);
        if (letter == '\n')
        {
            if (!lineEnd)
                lineEnd = text;
        }
        else if (letter == '^' && R_IsColorCode(text))
        {
            color = *text++;
            AppendLetters(start, 2);
            isAfterBreak = false;
        }
        else if (letter == '^' && (*text == 1 || *text == 2))
        {
            text += TEXT_ICON_BYTES;
            AppendLetters(start, 1 + TEXT_ICON_BYTES);
            isAfterBreak = false;
        }
        else if (letter != ' ' || !isAfterBreak)
        {
            AppendLetters(start, (int32_t)(text - start));
            isAfterBreak = false;
        }
        if (text != lineEnd)
            continue;
        Linefeed(channel, flags, true);
        if (letter != '\n')
        {
            isAfterBreak = true;
            if (color != CON_DEFAULT_COLOR)
            {
                const char code[2] = { '^', color };
                AppendLetters(code, 2);
            }
        }
        lineEnd = FindLineEnd(text, CON_LINE_LETTERS - s_messages.lineLength, width, font, scale, isAfterBreak);
    }
    if (s_messages.lineLength)
        Linefeed(channel, flags, isGameMessage);
    s_messages.prevChannel = channel;
}

// jb_mp_s: 0x10315D20. The text is in the log, too.
void CL_ConsolePrint(int32_t channel, const char *text, int32_t duration, int32_t width, int32_t flags)
{
    if (base::Dvar_Number("cl_noprint") || s_messages.isPrinting)
        return;
    s_messages.isPrinting = true;
    AddText(channel, text, duration, width, flags);
    s_messages.isPrinting = false;
    if (channel != CON_CHANNEL_OBITUARIES) // it has an icon in it
        base::Print(0, "%s\n", text);
}

// jb_mp_s: 0x10314980, 0x10314030
static void AppendIcon(std::string &text, const Material *icon, float width, float height, bool horzFlip)
{
    const auto size = [](float value) { return (char)(std::clamp(SnapFloatToInt((float)(value * 32.0)), 16, 127) + 16); };
    char code[1 + TEXT_ICON_BYTES] = { '^', (char)(horzFlip ? 2 : 1), size(width), size(height) };
    R_EncodeTextMaterial(&code[4], icon);
    text.append(code, sizeof(code));
}

// "<attacker> <icon> <target>". jb_mp_s: 0x10315D90
void CL_DeathMessagePrint(const char *attacker, char attackerColor, const char *target, char targetColor,
    Material *icon, float iconWidth, float iconHeight, bool horzFlipIcon)
{
    std::string text;
    if (*attacker)
        text = std::string("^") + attackerColor + attacker + "^7 ";
    AppendIcon(text, icon, iconWidth, iconHeight, horzFlipIcon);
    text += std::string(" ^") + targetColor + target + "\n";
    CL_ConsolePrint(CON_CHANNEL_OBITUARIES, text.c_str(), 0, DvarInt(s_messages.deathMessageWidth), 0);
    base::Print(0, "%s killed %s\n", *attacker ? attacker : "-", target);
}

// ---- picture ----

struct ConWindowDraw
{
    ConMessageWindow &window;
    int32_t x;
    int32_t charHeight;
    int32_t horzAlign, vertAlign;
    const Font_s *font;
    const float *color;
    int32_t textStyle;
    int32_t textAlignMode;

    void DrawLine(ConMessageLine &line, int32_t y, float alpha) const;
    void DrawOldToNew(int32_t y, bool isUpwards) const;
    void DrawNewToOld(int32_t y, bool isUpwards) const;
};

// jb_mp_s: 0x10317720
void ConWindowDraw::DrawLine(ConMessageLine &line, int32_t y, float alpha) const
{
    if (CL_GetServerTime() < line.typingStartTime)
        return;
    const bool isTyped = line.flags & CON_MESSAGE_TYPEWRITER;
    const Font_s *const lineFont = isTyped ? UI_GetFontHandle(6, 0.0f) : font;
    const float textScale = (float)(charHeight / 48.0);
    const float scale = (float)(textScale * 48.0 / lineFont->pixelHeight);
    int32_t left = x;
    const int32_t alignX = textAlignMode & 3;
    if (alignX)
    {
        const double width = (double)scale * R_ConsoleTextWidth(window.text, CON_WINDOW_TEXT, line.textBufPos, line.textBufSize, lineFont);
        left += alignX == 1 ? (int32_t)(width * -0.5) : alignX == 2 ? -(int32_t)width : 0;
    }
    const int32_t alignY = textAlignMode & 0xC;
    const double height = (double)lineFont->pixelHeight * scale;
    if (alignY == 4)
        y += (int32_t)height;
    else if (alignY == 8)
        y += (int32_t)(height * 0.5);
    float realX = (float)left, realY = (float)y, scaleX = scale, scaleY = scale;
    ScrPlace_ApplyRect(&scrPlaceView[0], &realX, &realY, &scaleX, &scaleY, horzAlign, vertAlign);
    if (isTyped)
    {
        const dvar_s *const typedColor = line.flags & CON_MESSAGE_COMPLETED ? s_messages.colorCompleted
            : line.flags & CON_MESSAGE_FAILED                               ? s_messages.colorFailed
                                                                            : s_messages.colorUpdated;
        TypewriterSounds(window, line);
        R_AddCmdDrawConsoleTextPulseFX(window.text, CON_WINDOW_TEXT, line.textBufPos, line.textBufSize, lineFont, realX, realY,
            scaleX, scaleY, (const float *)base::Dvar_Current(typedColor), textStyle, line.typingStartTime,
            DvarInt(s_messages.printSpeed), DvarInt(s_messages.decayStartTime), DvarInt(s_messages.decayDuration),
            !(line.flags & CON_MESSAGE_STEADY));
        return;
    }
    const float lineColor[4] = { color[0], color[1], color[2], color[3] * alpha };
    R_AddCmdDrawConsoleText(window.text, CON_WINDOW_TEXT, line.textBufPos, line.textBufSize, lineFont, realX, realY, scaleX,
        scaleY, lineColor, textStyle);
}

// Modes 0 and 3: the oldest line is at y. A line that ends moves the others into its place. jb_mp_s: 0x103179C0
void ConWindowDraw::DrawOldToNew(int32_t y, bool isUpwards) const
{
    const int32_t now = CL_GetServerTime();
    if (isUpwards)
        y -= charHeight;
    for (int32_t i = 0; i < window.activeLineCount; ++i)
    {
        ConMessageLine &line = window.Line(i);
        const ConMessage &message = window.MessageOf(line);
        if (now > message.endTime)
            continue;
        const int32_t left = message.endTime - now;
        const int32_t scrolled = window.scrollTime - left;
        if (scrolled > 0)
        {
            const int32_t shift = SnapFloatToInt((float)((double)scrolled / window.scrollTime * charHeight));
            y += isUpwards ? shift : -shift;
        }
        float alpha = left < window.fadeOut ? (float)left / (float)window.fadeOut : 1.0f;
        const int32_t age = now - message.startTime;
        if (window.fadeIn && age < window.fadeIn)
            alpha *= (float)age / (float)window.fadeIn;
        DrawLine(line, y, std::max(alpha, 0.0f));
        y += isUpwards ? -charHeight : charHeight;
    }
}

// Modes 1 and 2: the newest line is at y and pushes the others away. jb_mp_s: 0x10317BE0
void ConWindowDraw::DrawNewToOld(int32_t y, bool isUpwards) const
{
    const int32_t now = CL_GetServerTime();
    while (window.activeLineCount && now >= window.MessageOf(window.lines[window.firstLineIndex]).endTime) // 0x10313F70
        FreeOldestLine(window);
    if (!isUpwards)
        y -= charHeight;
    for (int32_t i = 0; i < window.activeLineCount; ++i)
    {
        const int32_t age = now - window.MessageOf(window.Line(i)).startTime;
        if (age >= window.scrollTime)
            continue;
        const float frac = std::clamp((float)(1.0 - (double)age / window.scrollTime), 0.0f, 1.0f);
        const int32_t shift = SnapFloatToInt((float)charHeight * frac);
        y += isUpwards ? shift : -shift;
    }
    for (int32_t i = window.activeLineCount - 1; i >= 0; --i)
    {
        y += isUpwards ? -charHeight : charHeight;
        ConMessageLine &line = window.Line(i);
        const ConMessage &message = window.MessageOf(line);
        if (now >= message.endTime)
            continue;
        const int32_t left = message.endTime - now;
        const int32_t age = now - message.startTime;
        float alpha = left < window.fadeOut ? (float)left / (float)window.fadeOut : 1.0f;
        if (window.fadeIn >= window.scrollTime)
        {
            if (window.fadeIn && age < window.fadeIn)
                alpha *= (float)age / (float)window.fadeIn;
        }
        else if (age < window.scrollTime)
        {
            // It appears only when the others have made room.
            const int32_t sinceRoom = age + window.fadeIn - window.scrollTime;
            alpha = sinceRoom > 0 ? alpha * (float)sinceRoom / (float)window.fadeIn : 0.0f;
        }
        DrawLine(line, y, std::max(alpha, 0.0f));
    }
}

// jb_mp_s: 0x103181F0, 0x10317EF0
void Con_DrawGameMessageWindow(int32_t window, int32_t x, int32_t y, int32_t horzAlign, int32_t vertAlign, Font_s *font,
    float textScale, const float *color, int32_t textStyle, int32_t textAlignMode, int32_t mode)
{
    if (base::Dvar_Number("cl_paused"))
        return;
    if (cl->snap.ps.pm_type != PM_INTERMISSION && !base::Dvar_Number("cl_hudDrawsBehindUI") && Key_IsHudBehindMenu())
        return;
    const ConWindowDraw draw = { s_messages.windows[window], x, SnapFloatToInt((float)(textScale * 48.0)), horzAlign, vertAlign,
        font, color, textStyle, textAlignMode };
    if (mode == 0 || mode == 3)
        draw.DrawOldToNew(y, mode == 3);
    else
        draw.DrawNewToOld(y, mode == 1);
}

} // namespace qos
