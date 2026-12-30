#include "cl_gameconsole.h"

#include <client/cl_keys.h>
#include <client/cl_public.h>
#include <gfx_d3d/r_gfx.h>
#include <gfx_d3d/r_init.h>
#include <gfx_d3d/r_rendercmds.h>
#include <qcommon/com_base.h>
#include <win32/win_input.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace qos
{

static constexpr size_t MAX_CONSOLE_LINES = 8192;
static constexpr size_t MAX_CONSOLE_HISTORY = 64;
static constexpr size_t MAX_CONSOLE_INPUT = 1000;
static constexpr int32_t MAX_CONSOLE_HINTS = 24;
static constexpr const char *CONSOLE_PROMPT = "SUQOS: Consolation >";

// The colours of the mod
static constexpr float s_conWhite[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
static constexpr float s_conRed[4] = { 0.85f, 0.15f, 0.15f, 1.0f };
static constexpr float s_conInputBox[4] = { 0.20f, 0.20f, 0.20f, 0.90f };
static constexpr float s_conHintBox[4] = { 0.30f, 0.30f, 0.30f, 1.0f };
static constexpr float s_conBar[4] = { 0.50f, 0.50f, 0.50f, 0.60f };
static constexpr float s_conOutput[4] = { 0.25f, 0.25f, 0.25f, 0.85f };
static constexpr float s_conDvar[4] = { 1.0f, 1.0f, 0.8f, 1.0f };
static constexpr float s_conCommand[4] = { 0.72f, 0.84f, 1.0f, 1.0f };
static constexpr float s_conInactive[4] = { 0.8f, 0.8f, 0.8f, 1.0f };

struct ConsoleState
{
    bool isOpen = false;
    bool showsOutput = true;
    bool isKeyDown = false; // the key that opens and closes it: it types no letter and does not repeat
    std::string input;
    size_t cursor = 0;
    std::vector<std::string> history;
    size_t historyIndex = 0; // history.size(): the line that is typed
    int32_t scroll = 0;      // lines up from the newest
    float wrapWidth = 0.0f;
    std::deque<std::string> lines;
    std::string typed;        // the input without what up and down put in its place
    int32_t matchIndex = -1;  // of completion.matches, chosen with up and down
    bool walksHistory = false;
};

// What can stand at the end of the typed line
enum class CompletionKind : uint8_t
{
    Names, // dvars and commands
    Dvars, // behind set, reset and so on
    Maps,
    Values, // of a dvar
};

struct ConsoleCompletion
{
    std::string line; // the typed line this is for
    CompletionKind kind = CompletionKind::Names;
    std::string before; // the line up to the word
    std::string word;
    std::string dvar; // for Values
    std::vector<std::string> matches;
    bool isExact = false; // the first match is the word, or there is only one
};
static ConsoleCompletion s_completion;
static ConsoleState s_con;
static dvar_s *s_outputHeightScale;
static dvar_s *s_consoleScale;

// Printed since the last frame
static std::mutex s_newTextMutex;
static std::string s_newLine;
static std::deque<std::string> s_newLines;

void Console_AddText(int32_t severity, const char *text)
{
    std::lock_guard lock(s_newTextMutex);
    if (s_newLine.empty() && severity == 3 && *text != '^')
        s_newLine = "^1";
    for (; *text; ++text)
    {
        if (*text == '\n')
        {
            s_newLines.push_back(std::move(s_newLine));
            s_newLine.clear();
            if (s_newLines.size() > MAX_CONSOLE_LINES)
                s_newLines.pop_front();
        }
        else if (*text == '\t')
            s_newLine += "    ";
        else if ((uint8_t)*text >= ' ')
            s_newLine += *text;
    }
}

bool Console_IsOpen()
{
    return s_con.isOpen;
}

static void SetInput(const std::string &text)
{
    s_con.input = text.substr(0, MAX_CONSOLE_INPUT);
    s_con.cursor = s_con.input.size();
}

// The line was typed or changed by hand.
static void InputWasEdited()
{
    s_con.typed = s_con.input;
    s_con.matchIndex = -1;
    s_con.walksHistory = false;
}

static void ToggleConsole()
{
    s_con.isOpen = !s_con.isOpen;
    s_con.scroll = 0;
    SetInput("");
    InputWasEdited();
    s_con.historyIndex = s_con.history.size();
    Key_SetCatchers(s_con.isOpen ? Key_GetCatchers() | KEYCATCH_CONSOLE : Key_GetCatchers() & ~KEYCATCH_CONSOLE);
}

static std::string WithoutColors(const std::string &line)
{
    std::string plain;
    for (size_t i = 0; i < line.size(); ++i)
    {
        if (line[i] == '^' && i + 1 < line.size() && line[i + 1] >= '0' && line[i + 1] <= '9')
            ++i;
        else
            plain += line[i];
    }
    return plain;
}

// jb_mp_s: 0x103137F0
static void ClearConsole_f()
{
    s_con.lines.clear();
    s_con.scroll = 0;
    std::lock_guard lock(s_newTextMutex);
    s_newLines.clear();
}

static void DumpConsole_f()
{
    std::string name = base::Command_ArgCount() > 1 ? base::Command_Arg(1) : "condump.txt";
    if (name.find_first_of("/\\:*?\"<>|") != std::string::npos)
    {
        base::Print(0, "USAGE: condump [file name]\n");
        return;
    }
    if (name.find('.') == std::string::npos)
        name += ".txt";
    const std::string path = std::string(base::HomeFolder()) + "/" + name;
    FILE *const file = fopen(path.c_str(), "w");
    if (!file)
    {
        base::PrintError(0, "ERROR: couldn't open %s.\n", path.c_str());
        return;
    }
    for (const std::string &line : s_con.lines)
        fprintf(file, "%s\n", WithoutColors(line).c_str());
    {
        std::lock_guard lock(s_newTextMutex); // not shown yet
        for (const std::string &line : s_newLines)
            fprintf(file, "%s\n", WithoutColors(line).c_str());
    }
    fclose(file);
    base::Print(0, "Dumped console text to %s.\n", path.c_str());
}

void Console_Init()
{
    base::DvarDef def;
    def.name = "con_outputHeightScale";
    def.type = base::DvarType::Float;
    def.reset.vector[0] = 0.72f;
    def.floatMin = 0.2f;
    def.floatMax = 0.98f;
    def.flags = 0x1; // archived
    def.description = "Height scale for the console output pane";
    s_outputHeightScale = base::Dvar_Register(def);
    def.name = "con_scale";
    def.reset.vector[0] = 1.0f;
    def.floatMin = 0.5f;
    def.floatMax = 3.0f;
    def.description = "Size of the console text";
    s_consoleScale = base::Dvar_Register(def);
    base::Command_Add("toggleconsole", ToggleConsole);
    base::Command_Add("condump", DumpConsole_f);
    base::Command_Add("clear", ClearConsole_f);
}

// ---- typing ----

static bool IsOneOf(const std::string &word, std::initializer_list<const char *> names)
{
    return std::any_of(names.begin(), names.end(), [&](const char *name) { return !_stricmp(word.c_str(), name); });
}

static std::vector<std::string> ValuesOf(const std::string &dvarName)
{
    const dvar_s *const dvar = base::Dvar_Find(dvarName.c_str());
    if (dvar && base::Dvar_TypeOf(dvar) == base::DvarType::Bool)
        return { "0", "1" };
    std::vector<std::string> values;
    for (int32_t i = 0; dvar && i < base::Dvar_EnumCount(dvar); ++i)
        values.push_back(base::Dvar_EnumName(dvar, i));
    return values;
}

static const ConsoleCompletion &GetCompletion()
{
    ConsoleCompletion &c = s_completion;
    if (c.line == s_con.typed)
        return c;
    c = ConsoleCompletion();
    c.line = s_con.typed;

    // The words before the one that is typed
    std::vector<std::string> words;
    size_t start = std::min(c.line.size(), c.line.find_first_not_of("/\\ "));
    while (true)
    {
        const size_t end = c.line.find(' ', start);
        if (end == std::string::npos)
            break;
        words.push_back(c.line.substr(start, end - start));
        start = std::min(c.line.size(), c.line.find_first_not_of(' ', end));
    }
    c.before = c.line.substr(0, start);
    c.word = c.line.substr(start);

    const bool isSet = !words.empty()
        && IsOneOf(words[0], { "set", "seta", "sets", "setu", "reset", "toggle", "togglep", "setfromdvar" });
    std::vector<std::string> offered;
    if (words.empty())
    {
        if (!c.word.empty())
            c.matches = base::Console_FindNames(c.word.c_str());
    }
    else if (isSet && words.size() == 1)
    {
        c.kind = CompletionKind::Dvars;
        if (!c.word.empty())
            c.matches = base::Console_FindNames(c.word.c_str(), true);
    }
    else if (words.size() == 1 && IsOneOf(words[0], { "map", "devmap" }))
    {
        c.kind = CompletionKind::Maps;
        offered = base::Console_FindMaps();
    }
    else if (words.size() == (isSet ? 2u : 1u))
    {
        c.kind = CompletionKind::Values;
        c.dvar = words.back();
        offered = ValuesOf(c.dvar);
    }
    for (const std::string &name : offered)
        if (!_strnicmp(name.c_str(), c.word.c_str(), c.word.size()))
            c.matches.push_back(name);
    c.isExact = !c.matches.empty() && (c.matches.size() == 1 || !_stricmp(c.matches[0].c_str(), c.word.c_str()));
    return c;
}

static void CompleteInput()
{
    if (s_con.matchIndex >= 0)
    {
        SetInput(s_con.input + " ");
        InputWasEdited();
        return;
    }
    const ConsoleCompletion &completion = GetCompletion();
    if (completion.matches.empty())
        return;
    std::string common = completion.matches[0];
    if (completion.matches.size() == 1)
        common += ' ';
    else
    {
        for (const std::string &name : completion.matches)
        {
            size_t same = 0;
            while (same < common.size() && same < name.size() && tolower((uint8_t)common[same]) == tolower((uint8_t)name[same]))
                ++same;
            common.resize(same);
        }
        // Names that only contain the word have nothing in common with it.
        if (common.size() < completion.word.size())
        {
            common.clear();
            for (const std::string &name : completion.matches)
            {
                if (_strnicmp(name.c_str(), completion.word.c_str(), completion.word.size()))
                    break;
                if (common.empty())
                    common = name;
                size_t same = 0;
                while (same < common.size() && same < name.size() && tolower((uint8_t)common[same]) == tolower((uint8_t)name[same]))
                    ++same;
                common.resize(same);
            }
        }
        if (common.empty())
            return;
    }
    SetInput(completion.before + common);
    InputWasEdited();
}

// Up and down go through the names that match, as long as there are few enough to show.
static bool MoveInMatches(int32_t delta)
{
    const ConsoleCompletion &completion = GetCompletion();
    const int32_t count = (int32_t)completion.matches.size();
    if (s_con.walksHistory || s_con.typed.empty() || count < 2 || count > MAX_CONSOLE_HINTS)
        return false;
    if (s_con.matchIndex < 0)
        s_con.matchIndex = delta > 0 ? 0 : count - 1;
    else
        s_con.matchIndex = (s_con.matchIndex + delta + count) % count;
    SetInput(completion.before + completion.matches[(size_t)s_con.matchIndex]);
    return true;
}

static void InsertText(const std::string &text)
{
    if (s_con.input.size() + text.size() > MAX_CONSOLE_INPUT)
        return;
    s_con.input.insert(s_con.cursor, text);
    s_con.cursor += text.size();
    InputWasEdited();
}

static void PasteClipboard()
{
    if (!OpenClipboard(nullptr))
        return;
    if (const HANDLE data = GetClipboardData(CF_TEXT))
    {
        if (const char *text = (const char *)GlobalLock(data))
        {
            std::string line = text;
            line.resize(std::min(line.size(), line.find_first_of("\r\n")));
            InsertText(line);
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
}

static void ExecuteInput()
{
    std::string line = s_con.input;
    line.erase(0, line.find_first_not_of("/\\ "));
    SetInput("");
    InputWasEdited();
    s_con.scroll = 0;
    if (line.empty())
        return;
    if (s_con.history.empty() || s_con.history.back() != line)
        s_con.history.push_back(line);
    if (s_con.history.size() > MAX_CONSOLE_HISTORY)
        s_con.history.erase(s_con.history.begin());
    s_con.historyIndex = s_con.history.size();
    base::Print(0, "]%s\n", line.c_str());
    base::Command_AddText((line + "\n").c_str());
}

static void MoveInHistory(int32_t delta)
{
    const int32_t index = (int32_t)s_con.historyIndex + delta;
    if (index < 0 || index > (int32_t)s_con.history.size())
        return;
    s_con.historyIndex = (size_t)index;
    SetInput(s_con.historyIndex < s_con.history.size() ? s_con.history[s_con.historyIndex] : "");
    InputWasEdited();
    s_con.walksHistory = s_con.historyIndex < s_con.history.size();
}

static void HandleKey(int32_t key)
{
    constexpr int32_t page = 12;
    switch (key)
    {
    case K_ENTER:
    case K_KP_ENTER: ExecuteInput(); break;
    case K_ESCAPE: ToggleConsole(); break;
    case K_TAB:
        if (GetKeyState(VK_SHIFT) < 0)
            s_con.showsOutput = !s_con.showsOutput;
        else
            CompleteInput();
        break;
    case K_BACKSPACE:
        if (s_con.cursor > 0)
            s_con.input.erase(--s_con.cursor, 1);
        InputWasEdited();
        break;
    case K_DEL:
        s_con.input.erase(s_con.cursor, 1);
        InputWasEdited();
        break;
    case K_LEFTARROW: s_con.cursor -= s_con.cursor > 0; break;
    case K_RIGHTARROW: s_con.cursor += s_con.cursor < s_con.input.size(); break;
    case K_HOME: s_con.cursor = 0; break;
    case K_END: s_con.cursor = s_con.input.size(); break;
    case K_UPARROW:
        if (!MoveInMatches(-1))
            MoveInHistory(-1);
        break;
    case K_DOWNARROW:
        if (!MoveInMatches(1))
            MoveInHistory(1);
        break;
    case K_PGUP: s_con.scroll += page; break;
    case K_PGDN: s_con.scroll = std::max(0, s_con.scroll - page); break;
    case K_MWHEELUP: s_con.scroll += 3; break;
    case K_MWHEELDOWN: s_con.scroll = std::max(0, s_con.scroll - 3); break;
    default: break;
    }
}

void Console_LostFocus()
{
    s_con.isKeyDown = false;
}

bool Console_HandleInput(const InputEvent &event)
{
    if (event.kind != InputEvent::Kind::Key)
        return s_con.isOpen;
    if (event.key == '~')
    {
        if (event.down && !s_con.isKeyDown)
            ToggleConsole();
        s_con.isKeyDown = event.down;
        return true;
    }
    // The letter it sends depends on the keyboard.
    if (event.key & K_CHAR_FLAG && s_con.isKeyDown)
        return true;
    if (!s_con.isOpen)
        return false;
    if (event.key & K_CHAR_FLAG)
    {
        constexpr int32_t ctrlV = 22;
        const int32_t letter = event.key & ~K_CHAR_FLAG;
        if (letter == ctrlV)
            PasteClipboard();
        else if (letter >= ' ' && letter != 127)
            InsertText(std::string(1, (char)letter));
    }
    else if (event.down)
        HandleKey(event.key);
    else
        Key_RunBinding(event.key, false, event.time); // what the key had started before the console was opened
    return true;
}

// ---- drawing ----

struct ConsolePen
{
    const Font_s *font;
    const Material *white;
    float scale;
    float lineHeight;

    float Width(const std::string &text) const
    {
        return text.empty() ? 0.0f : (float)R_TextWidth(text.c_str(), INT32_MAX, font) * scale;
    }

    void Text(float x, float top, const std::string &text, const float *color) const
    {
        if (!text.empty())
            R_AddCmdDrawText(text.c_str(), INT32_MAX, font, std::floor(x), std::floor(top + lineHeight * 0.85f), scale,
                scale, 0.0f, color, ITEM_TEXTSTYLE_NORMAL);
    }

    void Box(float x, float y, float w, float h, const float *color) const
    {
        const float dark[4] = { color[0] * 0.5f, color[1] * 0.5f, color[2] * 0.5f, color[3] };
        R_AddCmdDrawStretchPic(x, y, w, h, 0.0f, 0.0f, 0.0f, 0.0f, color, white);
        R_AddCmdDrawStretchPic(x, y, 2.0f, h, 0.0f, 0.0f, 0.0f, 0.0f, dark, white);
        R_AddCmdDrawStretchPic(x + w - 2.0f, y, 2.0f, h, 0.0f, 0.0f, 0.0f, 0.0f, dark, white);
        R_AddCmdDrawStretchPic(x, y, w, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, dark, white);
        R_AddCmdDrawStretchPic(x, y + h - 2.0f, w, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, dark, white);
    }
};

// A line that is too long goes on in the next one with the same colour.
static void WrapLine(const ConsolePen &pen, std::string text, float width, std::vector<std::string> *lines)
{
    while (true)
    {
        size_t count = text.size();
        while (count > 1 && pen.Width(text.substr(0, count)) > width)
            count = std::max<size_t>(1, std::min(count - 1, (size_t)((float)count * width / pen.Width(text.substr(0, count)))));
        if (count > 1 && count < text.size() && text[count - 1] == '^')
            --count;
        lines->push_back(text.substr(0, count));
        if (count >= text.size())
            return;
        std::string color;
        for (size_t i = 0; i + 1 < count; ++i)
            if (text[i] == '^' && text[i + 1] >= '0' && text[i + 1] <= '9')
                color = text.substr(i, 2);
        text = color + text.substr(count);
    }
}

static void AddWrappedLine(const ConsolePen &pen, std::string text, float width)
{
    std::vector<std::string> lines;
    WrapLine(pen, std::move(text), width, &lines);
    if (s_con.scroll)
        s_con.scroll += (int32_t)lines.size(); // stays where the reader is
    s_con.lines.insert(s_con.lines.end(), lines.begin(), lines.end());
    while (s_con.lines.size() > MAX_CONSOLE_LINES)
        s_con.lines.pop_front();
}

static void DrawOutput(const ConsolePen &pen, float x, float y, float w, float h)
{
    constexpr float margin = 6.0f, barWidth = 10.0f;
    pen.Box(x, y, w, h, s_conOutput);
    const int32_t room = std::max(1, (int32_t)((h - 2.0f * margin) / pen.lineHeight) - 1);
    const int32_t count = (int32_t)s_con.lines.size();
    s_con.scroll = std::clamp(s_con.scroll, 0, std::max(0, count - room));
    const int32_t last = count - s_con.scroll;
    const int32_t first = std::max(0, last - room);
    for (int32_t i = first; i < last; ++i)
        pen.Text(x + margin, y + margin + (float)(i - first) * pen.lineHeight, s_con.lines[(size_t)i], s_conWhite);
    pen.Text(x + margin, y + h - margin - pen.lineHeight, "SUQOS: Consolation   " __DATE__ " " __TIME__ "   x64", s_conRed);

    const float barX = x + w - margin - barWidth;
    const float barHeight = h - 2.0f * margin;
    pen.Box(barX, y + margin, barWidth, barHeight, s_conBar);
    const float part = count > room ? (float)room / (float)count : 1.0f;
    const float slider = std::max(barWidth, barHeight * part);
    const float place = count > room ? (float)first / (float)(count - room) : 0.0f;
    pen.Box(barX, y + margin + (barHeight - slider) * place, barWidth, slider, s_conRed);
}

struct HintLine
{
    std::string text;
    const float *color;
    std::string value; // in a column of its own
    const float *valueColor = s_conWhite;
};

static void DrawHintBox(const ConsolePen &pen, float x, float y, float w, const std::vector<HintLine> &lines, int32_t chosen)
{
    constexpr float margin = 6.0f;
    float valueColumn = 300.0f * pen.scale;
    for (const HintLine &line : lines)
        if (!line.value.empty())
            valueColumn = std::max(valueColumn, pen.Width(line.text) + 20.0f);
    pen.Box(x, y, w, pen.lineHeight * (float)lines.size() + 2.0f * margin, s_conHintBox);
    for (size_t i = 0; i < lines.size(); ++i)
    {
        const float top = y + margin + (float)i * pen.lineHeight;
        if ((int32_t)i == chosen)
            R_AddCmdDrawStretchPic(x + 2.0f, top, w - 4.0f, pen.lineHeight, 0.0f, 0.0f, 0.0f, 0.0f, s_conBar, pen.white);
        pen.Text(x + margin, top, lines[i].text, lines[i].color);
        pen.Text(x + margin + valueColumn, top, lines[i].value, lines[i].valueColor);
    }
}

static void AddTextLines(const ConsolePen &pen, const std::string &text, float width, const float *color, std::vector<HintLine> *lines)
{
    std::vector<std::string> wrapped;
    for (size_t start = 0; start < text.size();)
    {
        const size_t end = std::min(text.size(), text.find('\n', start));
        WrapLine(pen, text.substr(start, end - start), width, &wrapped);
        start = end + 1;
    }
    for (std::string &line : wrapped)
        lines->push_back({ std::move(line), color, "" });
}

static void DrawHints(const ConsolePen &pen, float x, float y, float w)
{
    const ConsoleCompletion &completion = GetCompletion();
    const std::vector<std::string> &matches = completion.matches;
    const bool showsValues = completion.kind == CompletionKind::Values;
    std::vector<HintLine> lines;
    if (showsValues || (completion.isExact && completion.kind != CompletionKind::Maps))
    {
        const std::string &name = showsValues ? completion.dvar : matches[0];
        if (!base::Dvar_Find(name.c_str()))
        {
            if (!showsValues)
                DrawHintBox(pen, x, y, w, { { name, s_conCommand, "" } }, -1);
            return;
        }
        lines.push_back({ name, s_conDvar, base::Dvar_Text(name.c_str()) });
        if (const std::string latched = base::Dvar_LatchedText(name.c_str()); !latched.empty())
            lines.push_back({ "  latched value", s_conInactive, latched });
        lines.push_back({ "  default", s_conInactive, base::Dvar_DefaultText(name.c_str()), s_conInactive });
        lines.push_back({ "", s_conInactive, "" });
        const float width = w - 20.0f;
        AddTextLines(pen, base::Dvar_Description(name.c_str()), width, s_conWhite, &lines);
        AddTextLines(pen, base::Dvar_DomainText(name.c_str()), width, s_conInactive, &lines);
        DrawHintBox(pen, x, y, w, lines, -1);
        return;
    }
    if (matches.empty())
        return;
    const size_t count = std::min(matches.size(), (size_t)MAX_CONSOLE_HINTS);
    for (size_t i = 0; i < count; ++i)
    {
        const bool isDvar = completion.kind != CompletionKind::Maps && base::Dvar_Find(matches[i].c_str());
        lines.push_back({ matches[i], isDvar ? s_conDvar : s_conCommand,
            isDvar ? base::Dvar_Text(matches[i].c_str()) : "", s_conInactive });
    }
    if (matches.size() > count)
        lines.push_back({ "and " + std::to_string(matches.size() - count) + " more", s_conInactive, "" });
    DrawHintBox(pen, x, y, w, lines, s_con.matchIndex);
}

void Console_Draw()
{
    if (!s_con.isOpen)
        return;
    int32_t width, height;
    R_GetDisplaySize(&width, &height);
    ConsolePen pen;
    pen.font = R_RegisterFont("fonts/consolefont");
    pen.white = Material_RegisterHandle("white");
    if (!pen.font || !pen.white)
        return;
    base::DvarValue consoleScale;
    base::Dvar_Read(s_consoleScale, &consoleScale);
    pen.scale = std::max(1.0f, (float)height / 1080.0f) * consoleScale.vector[0];
    pen.lineHeight = std::ceil((float)R_TextHeight(pen.font) * pen.scale) + 2.0f;

    constexpr float margin = 6.0f, border = 8.0f;
    const float x = border, w = (float)width - 2.0f * border;
    const float wrapWidth = w - 40.0f;
    std::deque<std::string> added;
    {
        std::lock_guard lock(s_newTextMutex);
        added.swap(s_newLines);
    }
    for (std::string &line : added)
        AddWrappedLine(pen, std::move(line), wrapWidth);

    const float inputHeight = pen.lineHeight + 2.0f * margin;
    pen.Box(x, border, w, inputHeight, s_conInputBox);
    pen.Text(x + margin, border + margin, CONSOLE_PROMPT, s_conRed);
    const float inputX = x + margin + pen.Width(CONSOLE_PROMPT) + 10.0f;
    // A long line shows its end
    size_t start = 0;
    while (start < s_con.cursor && inputX + pen.Width(s_con.input.substr(start, s_con.cursor - start)) > x + w - 20.0f)
        ++start;
    pen.Text(inputX, border + margin, s_con.input.substr(start), s_conWhite);
    if (base::Milliseconds() / 400 % 2)
        R_AddCmdDrawStretchPic(inputX + pen.Width(s_con.input.substr(start, s_con.cursor - start)), border + margin, 2.0f,
            pen.lineHeight, 0.0f, 0.0f, 0.0f, 0.0f, s_conWhite, pen.white);

    const float below = border + inputHeight + 4.0f;
    if (s_con.showsOutput)
    {
        base::DvarValue scale;
        base::Dvar_Read(s_outputHeightScale, &scale);
        DrawOutput(pen, x, below, w, std::max(80.0f, ((float)height - below - border) * scale.vector[0]));
    }
    DrawHints(pen, inputX - margin, below, w - (inputX - margin - x));
}

} // namespace qos
