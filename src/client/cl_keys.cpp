#include "cl_keys.h"

#include <gamepad/mapping/key.h>
#include <qcommon/com_base.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace qos
{

struct KeyNameEntry
{
    const char *name;
    int32_t key;
};
// jb_mp_s: 0x1055C550
static const KeyNameEntry s_keyNames[] = {
    { "TAB", K_TAB }, { "ENTER", K_ENTER }, { "ESCAPE", K_ESCAPE }, { "SPACE", K_SPACE }, { "BACKSPACE", K_BACKSPACE },
    { "UPARROW", K_UPARROW }, { "DOWNARROW", K_DOWNARROW }, { "LEFTARROW", K_LEFTARROW }, { "RIGHTARROW", K_RIGHTARROW },
    { "ALT", K_ALT }, { "CTRL", K_CTRL }, { "SHIFT", K_SHIFT }, { "CAPSLOCK", K_CAPSLOCK },
    { "F1", 167 }, { "F2", 168 }, { "F3", 169 }, { "F4", 170 }, { "F5", 171 }, { "F6", 172 }, { "F7", 173 }, { "F8", 174 },
    { "F9", 175 }, { "F10", 176 }, { "F11", 177 }, { "F12", 178 },
    { "INS", K_INS }, { "DEL", K_DEL }, { "PGDN", K_PGDN }, { "PGUP", K_PGUP }, { "HOME", K_HOME }, { "END", K_END },
    { "MOUSE1", K_MOUSE1 }, { "MOUSE2", K_MOUSE2 }, { "MOUSE3", K_MOUSE3 }, { "MOUSE4", K_MOUSE4 }, { "MOUSE5", K_MOUSE5 },
    { "MWHEELUP", K_MWHEELUP }, { "MWHEELDOWN", K_MWHEELDOWN },
    { "AUX1", 207 }, { "AUX2", 208 }, { "AUX3", 209 }, { "AUX4", 210 }, { "AUX5", 211 }, { "AUX6", 212 }, { "AUX7", 213 },
    { "AUX8", 214 }, { "AUX9", 215 }, { "AUX10", 216 }, { "AUX11", 217 }, { "AUX12", 218 }, { "AUX13", 219 },
    { "AUX14", 220 }, { "AUX15", 221 }, { "AUX16", 222 },
    { "KP_HOME", K_KP_HOME }, { "KP_UPARROW", K_KP_UPARROW }, { "KP_PGUP", K_KP_PGUP }, { "KP_LEFTARROW", K_KP_LEFTARROW },
    { "KP_5", K_KP_5 }, { "KP_RIGHTARROW", K_KP_RIGHTARROW }, { "KP_END", K_KP_END }, { "KP_DOWNARROW", K_KP_DOWNARROW },
    { "KP_PGDN", K_KP_PGDN }, { "KP_ENTER", K_KP_ENTER }, { "KP_INS", K_KP_INS }, { "KP_DEL", K_KP_DEL },
    { "KP_SLASH", K_KP_SLASH }, { "KP_MINUS", K_KP_MINUS }, { "KP_PLUS", K_KP_PLUS }, { "KP_NUMLOCK", K_KP_NUMLOCK },
    { "KP_STAR", K_KP_STAR }, { "KP_EQUALS", 199 }, { "PAUSE", K_PAUSE }, { "SEMICOLON", ';' }, { "COMMAND", 150 },
    // The letters of other languages, by their Latin-1 codes
    { "181", 128 }, { "191", 129 }, { "223", 130 }, { "224", 131 }, { "225", 132 }, { "228", 133 }, { "229", 134 },
    { "230", 135 }, { "231", 136 }, { "232", 137 }, { "233", 138 }, { "236", 139 }, { "241", 140 }, { "242", 141 },
    { "243", 142 }, { "246", 143 }, { "248", 144 }, { "249", 145 }, { "250", 146 }, { "252", 147 },
};

static std::string s_bindings[KEY_COUNT];
static bool s_isBound[KEY_COUNT];

static int32_t s_catchers;
static bool s_isQuickMessageOpen; // byte_11A7AB88

int32_t Key_GetCatchers()
{
    return s_catchers;
}

// jb_mp_s: 0x10318540, 0x10318560
void Key_SetCatchers(int32_t catchers)
{
    s_catchers = catchers;
    if (!(catchers & 0x10))
        s_isQuickMessageOpen = false;
}

void Key_SetQuickMessageOpen(bool open)
{
    s_isQuickMessageOpen = open;
}

bool Key_IsHudBehindMenu()
{
    return s_catchers & 0x10 && !s_isQuickMessageOpen;
}

// jb_mp_s: 0x103185A0, the names that are not translated
const char *Key_Name(int32_t key)
{
    if (key == -1)
        return "<KEY NOT FOUND>";
    if (key < 0 || key >= KEY_COUNT)
        return "<OUT OF RANGE>";
    if (key > 32 && key < 127 && key != '"' && key != ';')
    {
        static char letter[KEY_COUNT][2];
        letter[key][0] = (char)toupper(key);
        return letter[key];
    }
    for (const KeyNameEntry &entry : s_keyNames)
        if (entry.key == key)
            return entry.name;
    if (const auto button = gamepad::mapping::key_from_keynum(key))
        return gamepad::mapping::key_name(*button);
    static char text[KEY_COUNT][5];
    snprintf(text[key], sizeof(text[key]), "0x%02x", key);
    return text[key];
}

// What a text shows for a key: the reference of its name, or the letter. The foreign letters 128 to 147 follow each other
// in the order of the keyboard code. jb_mp_s: 0x102FFFE0, 0x1055C850, 0x1055CB50
const char *Key_DisplayName(int32_t key)
{
    static const KeyNameEntry s_references[] = {
    { "KEY_TAB", 9 }, { "KEY_ENTER", 13 }, { "KEY_ESCAPE", 27 }, { "KEY_SPACE", 32 }, { "KEY_BACKSPACE", 127 },
    { "KEY_UPARROW", 154 }, { "KEY_DOWNARROW", 155 }, { "KEY_LEFTARROW", 156 }, { "KEY_RIGHTARROW", 157 },
    { "KEY_ALT", 158 }, { "KEY_CTRL", 159 }, { "KEY_SHIFT", 160 }, { "KEY_CAPSLOCK", 151 }, { "KEY_F1", 167 },
    { "KEY_F2", 168 }, { "KEY_F3", 169 }, { "KEY_F4", 170 }, { "KEY_F5", 171 }, { "KEY_F6", 172 }, { "KEY_F7", 173 },
    { "KEY_F8", 174 }, { "KEY_F9", 175 }, { "KEY_F10", 176 }, { "KEY_F11", 177 }, { "KEY_F12", 178 }, { "KEY_INS", 161 },
    { "KEY_DEL", 162 }, { "KEY_PGDN", 163 }, { "KEY_PGUP", 164 }, { "KEY_HOME", 165 }, { "KEY_END", 166 },
    { "KEY_MOUSE1", 200 }, { "KEY_MOUSE2", 201 }, { "KEY_MOUSE3", 202 }, { "KEY_MOUSE4", 203 }, { "KEY_MOUSE5", 204 },
    { "KEY_MWHEELUP", 206 }, { "KEY_MWHEELDOWN", 205 }, { "KEY_AUX1", 207 }, { "KEY_AUX2", 208 }, { "KEY_AUX3", 209 },
    { "KEY_AUX4", 210 }, { "KEY_AUX5", 211 }, { "KEY_AUX6", 212 }, { "KEY_AUX7", 213 }, { "KEY_AUX8", 214 },
    { "KEY_AUX9", 215 }, { "KEY_AUX10", 216 }, { "KEY_AUX11", 217 }, { "KEY_AUX12", 218 }, { "KEY_AUX13", 219 },
    { "KEY_AUX14", 220 }, { "KEY_AUX15", 221 }, { "KEY_AUX16", 222 }, { "KEY_KP_HOME", 182 }, { "KEY_KP_UPARROW", 183 },
    { "KEY_KP_PGUP", 184 }, { "KEY_KP_LEFTARROW", 185 }, { "KEY_KP_5", 186 }, { "KEY_KP_RIGHTARROW", 187 },
    { "KEY_KP_END", 188 }, { "KEY_KP_DOWNARROW", 189 }, { "KEY_KP_PGDN", 190 }, { "KEY_KP_ENTER", 191 },
    { "KEY_KP_INS", 192 }, { "KEY_KP_DEL", 193 }, { "KEY_KP_SLASH", 194 }, { "KEY_KP_MINUS", 195 }, { "KEY_KP_PLUS", 196 },
    { "KEY_KP_NUMLOCK", 197 }, { "KEY_KP_STAR", 198 }, { "KEY_KP_EQUALS", 199 }, { "KEY_PAUSE", 153 },
    { "KEY_COMMAND", 150 },
    };
    static const char *const s_frenchDigits[10] = { "\xE0", "&", "\xE9", "\"", "'", "(", "-", "\xE8", "_", "\xE7" };
    static const char s_foreignLetters[] = "\xB5\xBF\xDF\xE0\xE1\xE4\xE5\xE6\xE7\xE8\xE9\xEC\xF1\xF2\xF3\xF6\xF8\xF9\xFA\xFC";
    constexpr int32_t LANGUAGE_FRENCH = 1, FIRST_FOREIGN_LETTER = 128;
    if (key >= '0' && key <= '9' && (int32_t)base::Dvar_Number("loc_language") == LANGUAGE_FRENCH)
        return s_frenchDigits[key - '0'];
    if (key == ';')
        return ";";
    if (key >= FIRST_FOREIGN_LETTER && key < FIRST_FOREIGN_LETTER + (int32_t)sizeof(s_foreignLetters) - 1)
    {
        static char letter[2];
        letter[0] = s_foreignLetters[key - FIRST_FOREIGN_LETTER];
        return letter;
    }
    for (const KeyNameEntry &entry : s_references)
        if (entry.key == key)
            return entry.name;
    return Key_Name(key);
}

// jb_mp_s: 0x10318B80. A single letter is taken as it is; bind makes it lower case.
int32_t Key_FromName(const char *name)
{
    if (!name || !*name)
        return -1;
    if (!name[1])
        return (int8_t)*name;
    if (name[0] == '0' && name[1] == 'x' && strlen(name) == 4)
        return (int32_t)strtol(name + 2, nullptr, 16);
    for (const KeyNameEntry &entry : s_keyNames)
        if (!_stricmp(entry.name, name))
            return entry.key;
    if (const auto button = gamepad::mapping::key_from_name(name))
        return (int32_t)*button;
    return -1;
}

const char *Key_GetBinding(int32_t key)
{
    return key >= 0 && key < KEY_COUNT && s_isBound[key] ? s_bindings[key].c_str() : nullptr;
}

void Key_SetBinding(int32_t key, const char *binding)
{
    if (key < 0 || key >= KEY_COUNT)
        return;
    const std::string copy = binding ? binding : "";
    s_bindings[key] = copy;
    s_isBound[key] = !copy.empty();
    base::Config_MarkChanged();
}

// jb_mp_s: 0x10318A50, 0x10318D80
std::string Key_WriteBindings()
{
    std::string text;
    for (int32_t key = 0; key < KEY_COUNT; ++key)
    {
        if (!s_isBound[key])
            continue;
        std::string line = std::string("bind ") + Key_Name(key) + " \"";
        for (const char letter : s_bindings[key])
        {
            if (letter == '"')
                line += '\\';
            line += letter;
        }
        line += "\"\n";
        // SUQOS: DEVIATION - the DLL ends a line that has no room in the middle.
        if (text.size() + line.size() > 8188)
            break;
        text += line;
    }
    return text;
}

// jb_mp_s: CL_KeyEvent
void Key_RunBinding(int32_t key, bool down, int32_t time)
{
    static bool s_isDown[KEY_COUNT];
    if (key < 0 || key >= KEY_COUNT)
        return;
    const bool isRepeat = down && s_isDown[key];
    if (!down && !s_isDown[key])
        return;
    s_isDown[key] = down;
    const char *binding = Key_GetBinding(key);
    if (!binding || isRepeat)
        return;
    // A binding can have several commands; only those with + have an end.
    const std::string all = binding;
    for (size_t start = 0; start <= all.size();)
    {
        const size_t end = std::min(all.find(';', start), all.size());
        std::string command = all.substr(start, end - start);
        command.erase(0, command.find_first_not_of(' '));
        start = end + 1;
        if (command.empty())
            continue;
        if (command[0] == '+')
        {
            char text[1100];
            snprintf(text, sizeof(text), "%c%s %i %i\n", down ? '+' : '-', command.c_str() + 1, key, time);
            base::Command_AddText(text);
        }
        else if (down)
            base::Command_AddText((command + "\n").c_str());
    }
}

// jb_mp_s: 0x10319D00
static void Bind_f()
{
    const int32_t count = base::Command_ArgCount();
    if (count < 2)
    {
        base::Print(0, "bind <key> [command] : attach a command to a key\n");
        return;
    }
    int32_t key = Key_FromName(base::Command_Arg(1));
    if (key == -1)
    {
        base::Print(0, "\"%s\" isn't a valid key\n", base::Command_Arg(1));
        return;
    }
    key = tolower(key) & 0xFF; // the DLL has no limit for a letter above 127
    if (count == 2)
    {
        if (const char *binding = Key_GetBinding(key))
            base::Print(0, "\"%s\" = \"%s\"\n", base::Command_Arg(1), binding);
        else
            base::Print(0, "\"%s\" is not bound\n", base::Command_Arg(1));
        return;
    }
    std::string text;
    for (int32_t i = 2; i < count; ++i)
    {
        const std::string word = base::Command_Arg(i);
        const bool isQuoted = count > 3 && word.find(' ') != std::string::npos;
        text += (i > 2 ? " " : "") + (isQuoted ? '"' + word + '"' : word);
    }
    if (text.size() > 1023)
        text.resize(1023);
    Key_SetBinding(key, text.c_str());
}

// jb_mp_s: 0x1031A020
static void Unbind_f()
{
    if (base::Command_ArgCount() != 2)
    {
        base::Print(0, "unbind <key> : remove commands from a key\n");
        return;
    }
    const int32_t key = Key_FromName(base::Command_Arg(1));
    if (key == -1)
        base::Print(0, "\"%s\" isn't a valid key\n", base::Command_Arg(1));
    else
        Key_SetBinding(key & 0xFF, nullptr);
}

static void UnbindAll_f()
{
    for (int32_t key = 0; key < KEY_COUNT; ++key)
        Key_SetBinding(key, nullptr);
}

static void BindList_f()
{
    for (int32_t key = 0; key < KEY_COUNT; ++key)
        if (s_isBound[key])
            base::Print(0, "%s \"%s\"\n", Key_Name(key), s_bindings[key].c_str());
}

void Key_AddCommands()
{
    base::Command_Add("bind", Bind_f);
    base::Command_Add("unbind", Unbind_f);
    base::Command_Add("unbindall", UnbindAll_f);
    base::Command_Add("bindlist", BindList_f);
}

} // namespace qos
