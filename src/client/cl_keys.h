#pragma once

#include <cstdint>
#include <string>

namespace qos
{

// The DLL's key numbers (names at 0x10...: K_*). Letters are their lower-case ASCII codes.
enum KeyNum : int32_t
{
    K_TAB = 9, K_ENTER = 13, K_ESCAPE = 27, K_SPACE = 32, K_BACKSPACE = 127,
    K_CAPSLOCK = 151, K_PAUSE = 153, K_UPARROW = 154, K_DOWNARROW = 155, K_LEFTARROW = 156, K_RIGHTARROW = 157,
    K_ALT = 158, K_CTRL = 159, K_SHIFT = 160, K_INS = 161, K_DEL = 162, K_PGDN = 163, K_PGUP = 164, K_HOME = 165,
    K_END = 166, K_F1 = 167, K_F11 = 177, // to K_F15 = 181
    K_KP_HOME = 182, K_KP_UPARROW = 183, K_KP_PGUP = 184, K_KP_LEFTARROW = 185, K_KP_5 = 186, K_KP_RIGHTARROW = 187,
    K_KP_END = 188, K_KP_DOWNARROW = 189, K_KP_PGDN = 190, K_KP_ENTER = 191, K_KP_INS = 192, K_KP_DEL = 193,
    K_KP_SLASH = 194, K_KP_MINUS = 195, K_KP_PLUS = 196, K_KP_NUMLOCK = 197, K_KP_STAR = 198,
    K_MOUSE1 = 200, K_MOUSE2 = 201, K_MOUSE3 = 202, K_MOUSE4 = 203, K_MOUSE5 = 204,
    K_MWHEELDOWN = 205, K_MWHEELUP = 206,
    K_CHAR_FLAG = 1024, // a typed letter, not a key
    KEY_COUNT = 256,
};

// Who gets the keys: 0x10 the menus. keyCatchers, 0x11263620
int32_t Key_GetCatchers();
void Key_SetCatchers(int32_t catchers);
// The menu of the quick messages is up: the hud stays, whatever cl_hudDrawsBehindUI says. Ends with the menus' keys.
void Key_SetQuickMessageOpen(bool open);
bool Key_IsHudBehindMenu(); // a menu has the keys, and it is not that one

const char *Key_Name(int32_t key);     // "MOUSE1", "a"
const char *Key_DisplayName(int32_t key); // "KEY_MOUSE1", "A": to be translated
int32_t Key_FromName(const char *name); // -1 when unknown
const char *Key_GetBinding(int32_t key); // null when nothing is bound
void Key_SetBinding(int32_t key, const char *binding);
std::string Key_WriteBindings();        // the bind lines of the config
// Runs what is bound to the key: "+forward" gets the key and the time of the event, and "-forward" when it goes up.
void Key_RunBinding(int32_t key, bool down, int32_t time);
void Key_AddCommands(); // bind, unbind, unbindall, bindlist

} // namespace qos
