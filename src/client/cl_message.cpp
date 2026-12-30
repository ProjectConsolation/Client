// The line in which the player types what he says: chatmodepublic and chatmodeteam. cl_keys.cpp and cl_console.cpp of the
// original.

#include "cl_message.h"

#include <client/cl_keys.h>
#include <client/cl_public.h>
#include <database/zone/load_render.h>
#include <gfx_d3d/r_gfx.h>
#include <gfx_d3d/r_rendercmds.h>
#include <qcommon/com_base.h>
#include <stringed/stringed_hooks.h>
#include <ui/screen_placement.h>
#include <ui/ui_public.h>
#include <win32/win_input.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

namespace qos
{

constexpr int32_t MAX_EDIT_LINE = 256;
constexpr float CHAT_SCALE = 10.0f / 48.0f;
constexpr int32_t CHAT_WIDTH_PUBLIC = 588;
constexpr int32_t CHAT_WIDTH_TEAM = 543; // the prompt is longer

struct field_t
{
    int32_t cursor;
    int32_t scroll;
    int32_t drawWidth; // letters that are to be seen
    int32_t width;     // of the 640 of the screen
    char buffer[MAX_EDIT_LINE];
};

static field_t s_chatField; // 0x112634F8
static bool s_isTeamChat;   // 0x11263610
static bool s_overstrike;   // 0x11263614

static Font_s *ChatFont()
{
    return UI_GetFontHandle(0, CHAT_SCALE);
}

// Moves the seen part of the line so that the cursor is in it. jb_mp_s: 0x10318E70
static void Field_AdjustScroll(field_t &field)
{
    const Font_s *const font = ChatFont();
    const float scale = (float)(CHAT_SCALE * 48.0 / (float)font->pixelHeight);
    const float width = (float)field.width;
    const auto textWidth = [&](const char *text, int32_t maxChars) { return (float)R_TextWidth(text, maxChars, font) * scale; };
    const int32_t length = (int32_t)std::strlen(field.buffer);
    if (width > textWidth(field.buffer, 0))
    {
        field.scroll = 0;
        field.drawWidth = length;
        return;
    }
    while (field.scroll > 0 && textWidth(field.buffer + field.scroll - 1, 0) < width)
        --field.scroll;
    while (true)
    {
        const float toCursor = textWidth(field.buffer + field.scroll, 0) - textWidth(field.buffer + field.cursor, 0);
        if (toCursor < 0.0f || field.cursor < field.scroll)
        {
            if (!field.scroll)
                break;
            --field.scroll;
        }
        else if (toCursor >= width)
            ++field.scroll;
        else
            break;
    }
    const int32_t left = length - field.scroll;
    field.drawWidth = field.cursor - field.scroll;
    while (field.drawWidth < left && textWidth(field.buffer + field.scroll, field.drawWidth + 1) < width)
        ++field.drawWidth;
}

static void Field_Clear(field_t &field)
{
    field.cursor = 0;
    field.scroll = 0;
    field.drawWidth = MAX_EDIT_LINE;
    std::memset(field.buffer, 0, sizeof(field.buffer));
}

// A typed letter, or Ctrl with one. jb_mp_s: 0x10319410
static void Field_CharEvent(field_t &field, int32_t letter)
{
    constexpr int32_t CTRL_A = 1, CTRL_C = 3, CTRL_E = 5, CTRL_H = 8;
    const int32_t length = (int32_t)std::strlen(field.buffer);
    switch (letter)
    {
    case CTRL_C:
        Field_Clear(field);
        break;
    case CTRL_H: // backspace
        if (field.cursor > 0)
        {
            std::memmove(&field.buffer[field.cursor - 1], &field.buffer[field.cursor], (size_t)(length - field.cursor + 1));
            --field.cursor;
        }
        break;
    case CTRL_A:
        field.cursor = 0;
        field.scroll = 0;
        return;
    case CTRL_E:
        field.cursor = length;
        break;
    default:
        // Ctrl+V is 22: the DLL has a function for it that does nothing (0x10319580).
        if (letter < ' ')
            return;
        if (s_overstrike)
        {
            if (field.cursor == MAX_EDIT_LINE - 1)
                return;
        }
        else
        {
            if (length == MAX_EDIT_LINE - 1)
                return;
            std::memmove(&field.buffer[field.cursor + 1], &field.buffer[field.cursor], (size_t)(length - field.cursor + 1));
        }
        field.buffer[field.cursor++] = (char)letter;
        if (field.cursor == length + 1)
            field.buffer[field.cursor] = 0;
        break;
    }
    Field_AdjustScroll(field);
}

// jb_mp_s: 0x10319660
static void Field_KeyDownEvent(field_t &field, int32_t key)
{
    const int32_t length = (int32_t)std::strlen(field.buffer);
    const bool isCtrlDown = GetKeyState(VK_CONTROL) < 0;
    const auto isWord = [&](int32_t index) { return std::isalnum((uint8_t)field.buffer[index]) != 0; };
    if ((key == K_INS || key == K_KP_INS) && GetKeyState(VK_SHIFT) < 0)
    {
        // Pastes, but not in the retail DLL.
    }
    else if (key == K_DEL)
    {
        if (field.cursor < length)
            std::memmove(&field.buffer[field.cursor], &field.buffer[field.cursor + 1], (size_t)(length - field.cursor));
    }
    else if (key == K_RIGHTARROW)
    {
        if (field.cursor < length)
            ++field.cursor;
        if (isCtrlDown)
        {
            while (field.cursor < length && isWord(field.cursor))
                ++field.cursor;
            while (field.cursor < length && !isWord(field.cursor))
                ++field.cursor;
        }
    }
    else if (key == K_LEFTARROW)
    {
        if (field.cursor > 0)
            --field.cursor;
        while (isCtrlDown && field.cursor > 0 && isWord(field.cursor - 1))
            --field.cursor;
        field.scroll = std::min(field.scroll, field.cursor);
    }
    else if (key == K_HOME || (isCtrlDown && std::tolower(key) == 'a'))
        field.cursor = 0;
    else if (key == K_END || (isCtrlDown && std::tolower(key) == 'e'))
        field.cursor = length;
    else if (key == K_INS)
        s_overstrike = !s_overstrike;
    Field_AdjustScroll(field);
}

static void CloseChat()
{
    Key_SetCatchers(Key_GetCatchers() & ~KEYCATCH_MESSAGE);
    Field_Clear(s_chatField);
}

// A key while the line is open. jb_mp_s: 0x10319B70 (Message_Key), 0x1031A1D0 (CL_CharEvent)
void Message_Key(int32_t key)
{
    if (key & K_CHAR_FLAG)
    {
        Field_CharEvent(s_chatField, key & ~K_CHAR_FLAG);
        return;
    }
    if (key == K_ESCAPE)
    {
        CloseChat();
        return;
    }
    if (key != K_ENTER && key != K_KP_ENTER)
    {
        Field_KeyDownEvent(s_chatField, key);
        return;
    }
    if (s_chatField.buffer[0] && CL_GetConnectionState() == CA_ACTIVE)
    {
        char command[1024];
        std::snprintf(command, sizeof(command), s_isTeamChat ? "say_team \"\x15%s\"\n" : "say \"\x15%s\"\n", s_chatField.buffer);
        CL_AddReliableCommand(command);
    }
    CloseChat();
}

static void ToggleChat(bool isTeam)
{
    s_isTeamChat = isTeam;
    Key_SetCatchers(Key_GetCatchers() ^ KEYCATCH_MESSAGE);
    Field_Clear(s_chatField);
    s_chatField.width = isTeam ? CHAT_WIDTH_TEAM : CHAT_WIDTH_PUBLIC;
}

// jb_mp_s: 0x10313D70
static void ChatModePublic_f()
{
    ToggleChat(false);
}

// jb_mp_s: 0x10313D00
static void ChatModeTeam_f()
{
    ToggleChat(true);
}

void Message_AddCommands()
{
    base::Command_Add("chatmodepublic", ChatModePublic_f);
    base::Command_Add("chatmodeteam", ChatModeTeam_f);
}

// jb_mp_s: 0x10315F40; the line: 0x10319590, 0x10319140
void Con_DrawSay(int32_t x, int32_t y)
{
    if (!(Key_GetCatchers() & KEYCATCH_MESSAGE))
        return;
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    constexpr int32_t alignLeft = 1, alignTop = 1;
    constexpr int32_t maxChars = 0x7FFFFFFF;
    const Font_s *const font = ChatFont();
    const float height = (float)font->pixelHeight;
    const float scale = (float)(9.999999761581421 / height);

    const std::string prompt = std::string(SEH_SafeTranslateString(s_isTeamChat ? "EXE_SAYTEAM" : "EXE_SAY")) + ": ";
    float realX = (float)x, realY = (float)(y + (int32_t)(height * scale)), scaleX = scale, scaleY = scale;
    ScrPlace_ApplyRect(&scrPlaceView[0], &realX, &realY, &scaleX, &scaleY, alignLeft, alignTop);
    R_AddCmdDrawText(prompt.c_str(), maxChars, font, realX, realY, scaleX, scaleY, 0.0f, white, ITEM_TEXTSTYLE_SHADOWED);

    if (!s_chatField.drawWidth)
        s_chatField.drawWidth = MAX_EDIT_LINE;
    realX = (float)((int32_t)((float)R_TextWidth(prompt.c_str(), 0, font) * scale) + x);
    scaleX = scaleY = (float)(CHAT_SCALE * 48.0 / height);
    realY = height * scaleY + (float)y;
    ScrPlace_ApplyRect(&scrPlaceView[0], &realX, &realY, &scaleX, &scaleY, alignLeft, alignTop);
    R_AddCmdDrawTextWithCursor(s_chatField.buffer + s_chatField.scroll, s_chatField.drawWidth, font, realX, realY, scaleX,
        scaleY, 0.0f, white, ITEM_TEXTSTYLE_SHADOWED, s_chatField.cursor - s_chatField.scroll, s_overstrike ? '_' : '|');
}

} // namespace qos
