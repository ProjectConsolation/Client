// suqos_menucheck: runs the menus of the stock zones without a window.
//   suqos_menucheck <game folder> [-language <folder>] [-map <name>]... [-draw <menu>] [-key <number>]...
// "-draw hud" lists the hud menus instead.
// It loads the start-up zones through the registry (and the maps, when named), goes through UI_Init and the screens,
// and then for every menu of every menu file: evaluates all expressions, runs onOpen, draws the menu and looks at
// all other scripts. Reported are unknown commands, operators, feeders, owner draws and menus, and every message of
// the menu code, each with the menu and the item.
// -draw prints the draw calls of one menu, after the keys of -key.

#include "ui_public.h"

#include "database/zone/zone_registry.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

void Zone_Error(const char *fmt, ...)
{
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    throw std::runtime_error(text);
}

void DB_SetDumpFunction(XAssetType, DumpFn)
{
}

static const char *s_gameFolder;
static const char *s_language = "english";
static std::string s_where = "start";
static std::set<std::string> s_seen;
static int32_t s_failures;
static int32_t s_notes;
static bool s_printDraws;
static int32_t s_drawCalls;
static int32_t s_time = 1000;

static void Report(bool failure, const char *kind, const char *text)
{
    const size_t length = strcspn(text, "\r\n");
    const std::string line = std::string(kind) + ": " + std::string(text, length) + "  [" + s_where + "]";
    if (!s_seen.insert(line).second)
        return;
    printf("%s %s\n", failure ? "FAIL" : "note", line.c_str());
    ++(failure ? s_failures : s_notes);
}

static void ReportUi(UiReportKind kind, const char *text)
{
    static const char *const names[] = { "unknown command", "unknown operator", "expression", "unknown feeder",
        "unknown owner draw", "menu not found" };
    Report(kind != UI_REPORT_MENU, names[kind], text);
}

// ---- Dvars ----

struct Dvar
{
    std::string value;
    UiDvarType type = UI_DVAR_STRING;
};
static std::map<std::string, Dvar> s_dvars;
static std::set<std::string> s_unknownDvars;

static std::string LowerCase(const char *text)
{
    std::string lower;
    for (; *text; ++text)
        lower += (char)tolower((uint8_t)*text);
    return lower;
}

static Dvar *FindDvar(const char *name)
{
    const auto found = s_dvars.find(LowerCase(name));
    return found == s_dvars.end() ? nullptr : &found->second;
}

static void SetDvar(const char *name, const char *value)
{
    const std::string copy = value; // it can be the text of the same dvar
    s_dvars[LowerCase(name)].value = copy;
}

static UiDvarImports MakeDvarImports()
{
    UiDvarImports dvar{};
    dvar.registerDvar = [](const UiDvarDef &def) {
        if (!FindDvar(def.name))
            s_dvars[LowerCase(def.name)].value = def.defaultValue;
        s_dvars[LowerCase(def.name)].type = def.type;
    };
    dvar.exists = [](const char *name) { return FindDvar(name) != nullptr; };
    dvar.type = [](const char *name) {
        const Dvar *found = FindDvar(name);
        return found ? found->type : UI_DVAR_STRING;
    };
    dvar.getNumber = [](const char *name) { return atof(uii.dvar.getString(name)); };
    dvar.getString = [](const char *name) -> const char * {
        if (const Dvar *found = FindDvar(name))
            return found->value.c_str();
        s_unknownDvars.insert(LowerCase(name));
        return "";
    };
    dvar.set = SetDvar;
    dvar.enumCount = [](const char *) { return 0; };
    dvar.enumString = [](const char *, int32_t) { return ""; };
    return dvar;
}

// ---- System, keys, sound ----

static std::map<int32_t, std::string> s_bindings;
static int32_t s_catchers;
static bool s_overstrike;

static UiSystemImports MakeSystemImports()
{
    UiSystemImports sys{};
    sys.print = [](int32_t, const char *text) { Report(false, "print", text); };
    sys.printWarning = [](int32_t, const char *text) { Report(false, "warning", text); };
    sys.printError = [](const char *text) { Report(true, "error", text); };
    sys.error = [](int32_t, const char *text) { throw std::runtime_error(text); };
    sys.milliseconds = [] { return s_time; };
    sys.localize = [](const char *reference) -> const char * {
        const LocalizeEntry *entry =
            (const LocalizeEntry *)DB_FindXAssetHeader(ASSET_TYPE_LOCALIZE_ENTRY, reference, false);
        return entry ? entry->value : nullptr;
    };
    sys.addCommand = [](int32_t, const char *) {};
    sys.insertCommand = [](int32_t, const char *) {};
    sys.executeNow = [](int32_t, int32_t, const char *) {};
    sys.commandArgCount = [] { return 1; };
    sys.commandArg = [](int32_t) { return ""; };
    sys.listProfiles = [](const char **names, int32_t) {
        names[0] = "player";
        return 1;
    };
    sys.createProfile = [](const char *) { return true; };
    sys.deleteProfile = [](const char *) { return true; };
    sys.loadProfile = [](int32_t, const char *) {};
    sys.installedLanguage = [](int32_t) { return 0; };
    sys.decimalSeparator = []() -> int32_t { return '.'; };
    return sys;
}

static UiKeyImports MakeKeyImports()
{
    UiKeyImports key{};
    key.getCatchers = [] { return s_catchers; };
    key.setCatchers = [](int32_t catchers) { s_catchers = catchers; };
    key.clearStates = [](int32_t) {};
    key.allowQuickMessageInput = [](bool) {};
    key.getOverstrikeMode = [](int32_t) { return s_overstrike; };
    key.setOverstrikeMode = [](int32_t, bool overstrike) { s_overstrike = overstrike; };
    key.getBinding = [](int32_t, int32_t number) -> const char * {
        const auto found = s_bindings.find(number);
        return found == s_bindings.end() ? nullptr : found->second.c_str();
    };
    key.setBinding = [](int32_t, int32_t number, const char *binding) {
        const std::string copy = binding;
        s_bindings[number] = copy;
    };
    key.showsKey = [](int32_t) { return true; };
    key.commandForDevice = [](const char *command) { return command; };
    key.keyName = [](int32_t number) -> const char * { return va_ui("KEY%i", number); };
    key.setMousePosition = [](int32_t, int32_t) {};
    key.showCursor = [](bool) {};
    return key;
}

static UiSoundImports MakeSoundImports()
{
    UiSoundImports sound{};
    sound.playByName = [](int32_t, const char *) {};
    sound.stopBus = [](const char *) {};
    sound.fadeAll = [](float, int32_t) {};
    return sound;
}

// ---- Drawing ----

static void PrintDraw(const char *fmt, ...)
{
    ++s_drawCalls;
    if (!s_printDraws)
        return;
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    printf("  [%s]\n", s_where.c_str());
}

static std::string ColorText(const float *color)
{
    if (!color)
        return "white";
    char text[64];
    snprintf(text, sizeof(text), "(%.2f %.2f %.2f %.2f)", color[0], color[1], color[2], color[3]);
    return text;
}

static int32_t GlyphWidth(const Font_s *font, uint8_t letter)
{
    const Glyph *dot = nullptr;
    for (int32_t i = 0; i < font->glyphCount; ++i)
    {
        if (font->glyphs[i].letter == letter)
            return font->glyphs[i].dx;
        if (font->glyphs[i].letter == '.')
            dot = &font->glyphs[i];
    }
    return dot ? dot->dx : 0;
}

static bool IsColorCode(const char *text)
{
    return text[0] == '^' && text[1] >= '0' && text[1] <= '9';
}

static int32_t TextWidth(const char *text, int32_t maxChars, Font_s *font)
{
    if (maxChars <= 0)
        maxChars = INT32_MAX;
    int32_t width = 0;
    int32_t widest = 0;
    for (int32_t count = 0; *text && count < maxChars;)
    {
        if (IsColorCode(text))
        {
            text += 2;
            continue;
        }
        if (*text == '\r' || *text == '\n')
        {
            width = 0;
        }
        else
        {
            width += GlyphWidth(font, (uint8_t)*text);
            if (width > widest)
                widest = width;
            ++count;
        }
        ++text;
    }
    return widest;
}

// The rule of 0x1037CE60 for one-byte letters
static const char *TextLineWrap(const char *text, int32_t bufferSize, int32_t pixels, Font_s *font, float scale)
{
    const char *start = text;
    const char *lastBreak = nullptr;
    int32_t width = 0;
    while (*text)
    {
        const char *letterStart = text;
        const uint8_t letter = (uint8_t)*text++;
        if (letter == '\r')
        {
            width = 0;
            continue;
        }
        if (letter == '\n')
            return text;
        if (IsColorCode(letterStart))
        {
            ++text;
            lastBreak = letterStart;
        }
        else
        {
            width += GlyphWidth(font, letter);
            if (isspace(letter))
                lastBreak = letterStart;
        }
        if (lastBreak && (float)width * scale > (float)pixels)
            return lastBreak;
        if (text - start > bufferSize)
            return lastBreak ? lastBreak : letterStart;
    }
    return text;
}

static UiRenderImports MakeRenderImports()
{
    UiRenderImports render{};
    render.drawStretchPic = [](float x, float y, float w, float h, float s0, float t0, float s1, float t1,
                                const float *color, Material *material, int32_t) {
        PrintDraw("pic   %7.1f %7.1f %7.1f %7.1f  st %g %g %g %g  %s '%s'", x, y, w, h, s0, t0, s1, t1,
            ColorText(color).c_str(), material ? material->name : "<none>");
    };
    render.drawQuadPic = [](const float(*verts)[2], const float *color, Material *) {
        PrintDraw("quad  (%.1f %.1f) (%.1f %.1f) (%.1f %.1f) (%.1f %.1f)  %s", verts[0][0], verts[0][1], verts[1][0],
            verts[1][1], verts[2][0], verts[2][1], verts[3][0], verts[3][1], ColorText(color).c_str());
    };
    render.drawText = [](const char *text, int32_t, Font_s *font, float x, float y, float xScale, float yScale, float,
                          const float *color, int32_t style) {
        PrintDraw("text  %7.1f %7.1f  scale %.3f %.3f  %s style %i %s \"%s\"", x, y, xScale, yScale, font->fontName,
            style, ColorText(color).c_str(), text);
    };
    render.drawTextWithCursor = [](const char *text, int32_t, Font_s *font, float x, float y, float xScale,
                                    float yScale, float, const float *color, int32_t style, int32_t cursorPos,
                                    int32_t cursorChar) {
        PrintDraw("edit  %7.1f %7.1f  scale %.3f %.3f  %s style %i %s \"%s\" cursor %i '%c'", x, y, xScale, yScale,
            font->fontName, style, ColorText(color).c_str(), text, cursorPos, cursorChar);
    };
    render.textWidth = TextWidth;
    render.textLineWrap = TextLineWrap;
    render.registerMaterial = [](const char *name) -> Material * {
        if (!*name)
            return nullptr;
        Material *material = DB_FindXAsset<Material>(ASSET_TYPE_MATERIAL, name);
        if (!material || DB_IsXAssetDefault(ASSET_TYPE_MATERIAL, name))
            Report(false, "material missing", name);
        return material;
    };
    render.registerFont = [](const char *name) -> Font_s * {
        Font_s *font = DB_FindXAsset<Font_s>(ASSET_TYPE_FONT, name);
        if (!font)
            throw std::runtime_error(std::string("no font ") + name);
        return font;
    };
    render.loadedFraction = [] { return 0.5f; };
    render.displaySize = [](int32_t *width, int32_t *height, float *aspect) {
        *width = 1280;
        *height = 720;
        *aspect = 16.0f / 9.0f;
    };
    return render;
}

static char s_movie;
static UiMovieImports MakeMovieImports()
{
    UiMovieImports movie{};
    movie.find = [](const char *) -> void * { return &s_movie; };
    movie.getSize = [](void *, int32_t *width, int32_t *height) {
        *width = 640;
        *height = 480;
    };
    movie.draw = [](void *, float x, float y, float w, float h) {
        PrintDraw("movie %7.1f %7.1f %7.1f %7.1f", x, y, w, h);
    };
    movie.advance = [](int32_t, void *) {};
    movie.keyEvent = [](void *, int32_t, bool) { return false; };
    movie.mouseMove = [](void *, float, float) { return false; };
    movie.beginFeederData = [](void *, float, int32_t) {};
    movie.addFeederItem = [](void *, float, const char *, bool) {};
    movie.endFeederData = [](void *, float) {};
    movie.start = [](int32_t) {};
    movie.stop = [] {};
    movie.gotoScreen = [](const char *screen, const char *, const char *) {
        printf("     %s: movie screen %s\n", s_where.c_str(), screen);
    };
    movie.reconnecting = [] {};
    movie.gettingDataClosed = [] {};
    return movie;
}

// ---- Client, servers, party ----

static std::map<int32_t, int32_t> s_stats;
static UiClientImports MakeClientImports()
{
    UiClientImports client{};
    client.controllerIndex = [](int32_t) { return 0; };
    client.connectionState = [] { return 10; };
    client.configString = [](int32_t) { return ""; };
    client.scriptMainMenu = [] { return "main"; };
    client.isIngame = [] { return true; };
    client.uiActiveOverride = [] { return false; };
    client.getStat = [](int32_t, int32_t stat) { return s_stats[stat]; };
    client.setStat = [](int32_t, int32_t stat, int32_t value) { s_stats[stat] = value; };
    client.isFlashbanged = [] { return false; };
    client.isScoped = [](int32_t) { return false; };
    client.isInKillcam = [] { return false; };
    client.isSelectingLocation = [] { return false; };
    client.isDead = [](int32_t) { return false; };
    client.nightvision = [](int32_t) { return false; };
    client.clipAmmo = [](int32_t) { return 30; };
    client.aimsJavelin = [](int32_t) { return false; };
    client.team = [](int32_t) { return 1; };
    client.teamName = [](int32_t) { return "TEAM_AXIS"; };
    client.otherTeamName = [](int32_t) { return "TEAM_ALLIES"; };
    client.teamScore = [](int32_t team) { return team * 10; };
    client.isWritingSave = [] { return false; };
    client.makeLoadout = [](char *text, int32_t size) { snprintf(text, (size_t)size, "class/default_mp"); };
    client.drawGameMessageWindow = [](int32_t, int32_t window, int32_t x, int32_t y, int32_t, int32_t, Font_s *,
                                       float, const float *, int32_t, int32_t, int32_t mode) {
        PrintDraw("game messages %i at %i %i mode %i", window, x, y, mode);
    };
    client.ownerDraw = [](int32_t, const rectDef_s &rect, float, float, int32_t ownerDraw, int32_t, Font_s *, float,
                           const float *, Material *, int32_t, int32_t, const rectDef_s &) {
        PrintDraw("hud owner draw %i  %.1f %.1f %.1f %.1f", ownerDraw, rect.x, rect.y, rect.w, rect.h);
    };
    client.connectionInfo = [](int32_t *state, int32_t *packets, const char **server, const char **message) {
        *state = 4;
        *packets = 1;
        *server = "10.0.0.1";
        *message = "";
    };
    client.isServerListPlayer = [](int32_t clientNum, char *name, int32_t size) {
        snprintf(name, (size_t)size, "^1Player %i", clientNum);
        return clientNum < 3;
    };
    client.maxClients = [] { return 12; };
    return client;
}

static UiServerInfo s_servers[3] = {
    { "10.0.0.2:28960", "Beta", "mp_sauna", "", "war", 4, 12, 40, 0, 0 },
    { "10.0.0.3:28960", "^2Alpha", "mp_docks", "", "dm", 2, 8, 20, 0, 0 },
    { "10.0.0.4:28960", "Gamma", "mp_siena", "", "", 0, 12, 90, 0, 0 },
};
static bool s_serverVisible[128];
static UiServerListImports MakeServerImports()
{
    UiServerListImports servers{};
    servers.count = [] { return 3; };
    servers.get = [](int32_t index) -> const UiServerInfo * {
        return index >= 0 && index < 3 ? &s_servers[index] : nullptr;
    };
    servers.isVisible = [](int32_t index) { return s_serverVisible[index]; };
    servers.setVisible = [](int32_t index, bool visible) { s_serverVisible[index] = visible; };
    servers.resetPings = [] {};
    return servers;
}

static UiPartyImports MakePartyImports()
{
    UiPartyImports party{};
    party.inLobby = [] { return false; };
    party.inPrivateParty = [] { return false; };
    party.isPrivatePartyHost = [] { return false; };
    party.isPrivatePartyHostInLobby = [] { return false; };
    party.privatePartyMembers = [] { return 0; };
    party.isPrivateMatch = [] { return false; };
    party.isStartingOnline = [] { return false; };
    party.enterScreen = [](int32_t, int32_t) {};
    party.selectMember = [](int32_t, int32_t, bool) {};
    party.toggleMute = [](int32_t) {};
    party.showGamerCard = [](int32_t) {};
    party.canKick = [] { return false; };
    party.kick = [] {};
    party.selectedName = [] { return "player"; };
    party.feederCount = [](int32_t, int32_t) { return 2; };
    party.feederText = [](int32_t, itemDef_s *, int32_t feeder, int32_t index, int32_t column, Material **) {
        return va_ui("feeder %i row %i column %i", feeder, index, column);
    };
    party.feederSelection = [](int32_t, int32_t, int32_t) {};
    party.feederIsSelf = [](int32_t, int32_t, int32_t index) { return index == 0; };
    party.feederTalkState = [](int32_t, int32_t, int32_t) { return "s"; };
    party.leaderboardType = [] { return 0; };
    party.canUsePlaylist = [](int32_t, bool) { return true; };
    party.clampCursor = [](int32_t, itemDef_s *) { return false; };
    party.ownerDraw = [](int32_t, int32_t ownerDraw, const rectDef_s &rect, Font_s *, float, const float *, int32_t,
                          int32_t) { PrintDraw("party owner draw %i  %.1f %.1f", ownerDraw, rect.x, rect.y); };
    party.refreshLeaderboards = [] {};
    party.viewGamerCard = [] {};
    party.maxPlayers = [] { return 12; };
    party.playlistGameTypeCount = [] { return 0; };
    party.playlistGameType = [](int32_t, const char **name, const char **displayName) {
        *name = "";
        *displayName = "";
    };
    return party;
}

// ---- The menus ----

struct Totals
{
    int32_t menus;
    int32_t items;
    int32_t expressions;
    int32_t scripts;
    int32_t itemTypes[32];
    int32_t operators[NUM_OPERATORS];
};
static Totals s_totals;

static std::string MenuName(const menuDef_t *menu)
{
    return menu->window.name ? menu->window.name : "unnamed menu";
}

static std::string ExpressionText(const statement_s &statement, bool *known)
{
    std::string text;
    *known = true;
    for (int32_t i = 0; i < statement.numEntries; ++i)
    {
        const expressionEntry *entry = statement.entries[i];
        if (entry->type == EET_OPERATOR)
        {
            const int32_t op = entry->data.op;
            if (op < 0 || op >= NUM_OPERATORS)
            {
                Report(true, "unknown operator", va_ui("%i", op));
                *known = false;
                continue;
            }
            ++s_totals.operators[op];
            text += std::string(g_expOperatorNames[op]) + " ";
        }
        else if (entry->data.operand.dataType == VAL_STRING)
        {
            text += std::string("\"") + entry->data.operand.internals.string + "\" ";
        }
        else if (entry->data.operand.dataType == VAL_FLOAT)
        {
            text += std::to_string(entry->data.operand.internals.floatVal) + " ";
        }
        else
        {
            text += std::to_string(entry->data.operand.internals.intVal) + " ";
        }
    }
    return text;
}

static void CheckExpression(const char *what, const statement_s &statement)
{
    if (!statement.numEntries)
        return;
    const std::string oldWhere = s_where;
    s_where += std::string(" ") + what;
    ++s_totals.expressions;
    bool known;
    const std::string text = ExpressionText(statement, &known);
    Operand result;
    if (known && !EvaluateExpression(0, &statement, &result))
        Report(true, "expression without a result", text.c_str());
    s_where = oldWhere;
}

// ---- The hud ----

static void ListHudMenus()
{
    for (int32_t i = 0; i < cgContext.menuCount; ++i)
    {
        const menuDef_t *const menu = cgContext.Menus[i];
        printf("hud menu %s, %.0f %.0f, %d items, flags %x\n", menu->window.name, menu->window.rect.x, menu->window.rect.y,
            menu->itemCount, menu->window.dynamicFlags[0]);
        for (int32_t k = 0; k < menu->itemCount; ++k)
        {
            const itemDef_s *const item = menu->items[k];
            const rectDef_s &rect = item->window.rect;
            printf("  type %d ownerdraw %d style %d, %.0f %.0f %.0f %.0f align %d %d, material %s, text %s, name %s\n",
                item->type, item->window.ownerDraw, item->window.style, rect.x, rect.y, rect.w, rect.h, rect.horzAlign,
                rect.vertAlign, item->window.background ? item->window.background->name : "-",
                item->text ? item->text : "-", item->window.name ? item->window.name : "-");
            bool known;
            if (item->visibleExp.numEntries)
                printf("    visible when %s\n", ExpressionText(item->visibleExp, &known).c_str());
            const float *const c = item->window.foreColor, *const b = item->window.backColor;
            printf("    flags %x %x, fore %g %g %g %g, back %g %g %g %g, dvar %s\n", item->window.staticFlags,
                item->window.dynamicFlags[0], c[0], c[1], c[2], c[3], b[0], b[1], b[2], b[3], item->dvarTest ? item->dvarTest : "-");
        }
    }
}

// Looks at the first word of each command. The scripts themselves only run for onOpen.
static void CheckScript(const char *what, const char *script)
{
    if (!script || !*script)
        return;
    const std::string oldWhere = s_where;
    s_where += std::string(" ") + what;
    ++s_totals.scripts;
    const char *text = script;
    char token[UI_MAX_TOKEN];
    bool first = true;
    for (;;)
    {
        const char *before = text;
        Com_ParseToken(&text, false, token);
        if (!text)
            break;
        if (text == before)
        {
            Report(true, "line break in a script", script);
            break;
        }
        if (token[0] == ';' && !token[1])
        {
            first = true;
            continue;
        }
        if (!first)
            continue;
        first = false;
        if (!Script_IsCommand(token) && !UI_StringEqual(token, "uiScript"))
            Report(true, "unknown command", token);
    }
    s_where = oldWhere;
}

static void CheckKeys(const char *what, const ItemKeyHandler *handler)
{
    for (; handler; handler = handler->next)
        CheckScript(what, handler->action);
}

static void CheckItem(const menuDef_t *menu, const itemDef_s *item, int32_t index)
{
    s_where = MenuName(menu) + "/" + (item->window.name ? item->window.name : "#" + std::to_string(index));
    ++s_totals.items;
    if (item->type >= 0 && item->type < 32)
        ++s_totals.itemTypes[item->type];
    if (item->parent != menu)
        Report(true, "item", "parent is not the menu");
    if (!UI_IsKnownOwnerDraw(item->window.ownerDraw))
        Report(true, "unknown owner draw", va_ui("%i", item->window.ownerDraw));
    if (item->type == ITEM_TYPE_LISTBOX && !UI_IsKnownFeeder(item->special))
        Report(true, "unknown feeder", va_ui("%g", item->special));
    CheckExpression("visible", item->visibleExp);
    CheckExpression("text", item->textExp);
    CheckExpression("material", item->materialExp);
    CheckExpression("rect x", item->rectXExp);
    CheckExpression("rect y", item->rectYExp);
    CheckExpression("rect w", item->rectWExp);
    CheckExpression("rect h", item->rectHExp);
    CheckExpression("forecolor a", item->forecolorAExp);
    CheckScript("mouseEnterText", item->mouseEnterText);
    CheckScript("mouseExitText", item->mouseExitText);
    CheckScript("mouseEnter", item->mouseEnter);
    CheckScript("mouseExit", item->mouseExit);
    CheckScript("action", item->action);
    CheckScript("accept", item->onAccept);
    CheckScript("onFocus", item->onFocus);
    CheckScript("leaveFocus", item->leaveFocus);
    CheckKeys("execKey", item->onKey);
    if (item->type == ITEM_TYPE_LISTBOX && item->typeData.listBox)
        CheckScript("doubleClick", item->typeData.listBox->doubleClick);
}

static void CheckMenu(menuDef_t *menu)
{
    s_where = MenuName(menu);
    ++s_totals.menus;
    CheckExpression("visible", menu->visibleExp);
    CheckExpression("rect x", menu->rectXExp);
    CheckExpression("rect y", menu->rectYExp);
    CheckScript("onOpen", menu->onOpen);
    CheckScript("onClose", menu->onClose);
    CheckScript("onESC", menu->onESC);
    CheckKeys("execKey", menu->onKey);
    for (int32_t i = 0; i < menu->itemCount; ++i)
        CheckItem(menu, menu->items[i], i);

    s_where = MenuName(menu) + " open";
    Menus_CloseAll(&uiContext);
    Menus_Open(&uiContext, menu, true);
    s_where = MenuName(menu) + " paint";
    UI_UpdateTime(s_time += 50);
    menu->window.dynamicFlags[0] |= WINDOW_VISIBLE;
    Menu_Paint(&uiContext, menu);
    s_where = MenuName(menu) + " close";
    Menus_CloseAll(&uiContext);
}

static void PrintStack()
{
    printf("     %s: ", s_where.c_str());
    for (int32_t i = 0; i < uiContext.openMenuCount; ++i)
        printf("%s ", uiContext.menuStack[i]->window.name);
    printf("(catchers %x)\n", s_catchers);
}

static void CheckScreens()
{
    static const int32_t screens[] = { UIMENU_NONE, UIMENU_MAIN, UIMENU_INGAME, UIMENU_PREGAME, UIMENU_WM_QUICKMESSAGE,
        UIMENU_SCOREBOARD, UIMENU_SYSTEMLINKJOINGAME, UIMENU_PARTY, UIMENU_GAMELOBBY, UIMENU_PRIVATELOBBY,
        UIMENU_ONLINE, UIMENU_WEAPONCAROUSEL, UIMENU_EXESWITCH };
    for (int32_t screen : screens)
    {
        s_where = "screen " + std::to_string(screen);
        UI_SetActiveMenu(0, screen);
        PrintStack();
        UI_Refresh(0);
        UI_CloseAllMenus();
    }
}

static void CheckPlacement()
{
    struct Case
    {
        int32_t width;
        int32_t height;
        float left; // of the 4:3 picture
    };
    static const Case cases[] = { { 640, 480, 0.0f }, { 1280, 720, 160.0f }, { 1920, 1080, 240.0f },
        { 3440, 1440, 760.0f } };
    for (const Case &test : cases)
    {
        s_where = "placement " + std::to_string(test.width) + "x" + std::to_string(test.height);
        scrDisplay = { (uint32_t)test.width, (uint32_t)test.height, 1.0f };
        ScreenPlacement place;
        ScrPlace_SetupViewport(&place, test.width, test.height);
        float x = 0.0f;
        float y = 0.0f;
        float w = 640.0f;
        float h = 480.0f;
        ScrPlace_ApplyRect(&place, &x, &y, &w, &h, ALIGN_SUBSCREEN, ALIGN_SUBSCREEN);
        const float expectedWidth = (float)test.height * 4.0f / 3.0f;
        const auto differs = [](float a, float b) { return a - b > 0.01f || b - a > 0.01f; };
        if (differs(x, test.left) || differs(w, expectedWidth) || differs(h, (float)test.height))
            Report(true, "wrong rect", va_ui("%g %g %g %g", x, y, w, h));
        x = 0.0f;
        w = 640.0f;
        y = 0.0f;
        h = 480.0f;
        ScrPlace_ApplyRect(&place, &x, &y, &w, &h, ALIGN_FULLSCREEN, ALIGN_FULLSCREEN);
        if (differs(x, 0.0f) || differs(w, (float)test.width))
            Report(true, "wrong full rect", va_ui("%g %g %g %g", x, y, w, h));
    }
}

static int32_t RunCheck(const std::vector<const char *> &maps, const char *drawMenu, const std::vector<int32_t> &keys)
{
    DBHooks hooks;
    hooks.print = [](int, const char *text) { printf("  %s", text); };
    hooks.basePath = [] { return s_gameFolder; };
    hooks.languageFolder = [] { return s_language; };
    DB_SetHooks(hooks);
    UiImports imports{ MakeSystemImports(), MakeDvarImports(), MakeKeyImports(), MakeSoundImports(),
        MakeRenderImports(), MakeMovieImports(), MakeClientImports(), MakeServerImports(), MakePartyImports() };
    if (!UI_SetImports(imports))
        return 1;
    g_uiReport = ReportUi;

    CheckPlacement();
    scrDisplay = { 1280, 720, 1.0f };
    ScrPlace_SetupViewport(&scrPlaceView[0], 1280, 720);
    ScrPlace_SetupViewport(&scrPlaceFull, 1280, 720);
    ScrPlace_SetupUnsafeViewport(1280, 720);

    const XZoneInfo code[] = { { "code_post_gfx_mp", 1, 0 } };
    DB_LoadXAssets(code, 1, true);
    DB_SyncXAssets();
    const XZoneInfo configuration[] = { { "configuration_mp", 1, 0 } };
    DB_LoadXAssets(configuration, 1, false);
    DB_SyncXAssets();
    s_where = "boot";
    UI_InitBootMenus();
    PrintStack();
    const XZoneInfo common[] = { { "common_mp", 2, 0 }, { "ui_mp", 4, 0 } };
    DB_LoadXAssets(common, 2, true);
    DB_SyncXAssets();

    s_where = "UI_Init";
    UI_Init(0);
    UI_LoadIngameMenus(0);
    UI_LoadHudMenus(0);
    printf("%d maps, %d game types, %d menus, %d hud menus\n", uiMapCount, uiGameTypeCount, uiContext.menuCount,
        cgContext.menuCount);
    if (drawMenu && !std::strcmp(drawMenu, "hud"))
    {
        ListHudMenus();
        return 0;
    }
    UI_SetActiveMenu(0, UI_GetMenuScreen());
    PrintStack();
    UI_MouseEvent(640, 360);
    CheckScreens();

    for (const char *map : maps)
    {
        s_where = map;
        const std::string load = std::string(map) + "_load";
        const XZoneInfo level[] = { { load.c_str(), 8, 8 }, { map, 8, 0 } };
        DB_LoadXAssets(level, 2, false);
        DB_SyncXAssets();
        UI_SetMap(map, "war");
        UI_DrawMapLevelshot(0);
        UI_CloseAllMenus();
    }

    // Every menu of every file, once
    std::vector<MenuList *> lists;
    DB_EnumXAssets(
        ASSET_TYPE_MENULIST, [](void *asset, void *data) { ((std::vector<MenuList *> *)data)->push_back((MenuList *)asset); },
        &lists, false);
    Menus_CloseAll(&uiContext);
    uiContext.menuCount = 0;
    std::set<const menuDef_t *> known;
    for (const MenuList *list : lists)
    {
        for (int32_t i = 0; i < list->menuCount; ++i)
        {
            menuDef_t *menu = list->menus[i];
            if (!known.insert(menu).second)
                continue;
            if (uiContext.menuCount == UI_MAX_MENUS)
                throw std::runtime_error("more menus than a context holds");
            uiContext.Menus[uiContext.menuCount++] = menu;
        }
    }
    UI_StartServerRefresh(0, true);
    UI_BuildServerDisplayList(&uiContext, 1);

    if (drawMenu)
    {
        menuDef_t *menu = Menus_FindByName(&uiContext, drawMenu);
        if (!menu)
        {
            printf("no menu '%s'\n", drawMenu);
            return 2;
        }
        s_where = drawMenu;
        Menus_Open(&uiContext, menu, true);
        s_catchers |= UI_KEYCATCH_UI;
        for (int32_t key : keys)
        {
            UI_KeyEvent(0, key, true);
            UI_KeyEvent(0, key, false);
        }
        PrintStack();
        s_printDraws = true;
        UI_UpdateTime(s_time += 50);
        UI_Refresh(0);
        s_printDraws = false;
        return s_failures ? 1 : 0;
    }

    const std::vector<menuDef_t *> menus(uiContext.Menus, uiContext.Menus + uiContext.menuCount);
    for (menuDef_t *menu : menus)
    {
        try
        {
            CheckMenu(menu);
        }
        catch (const std::exception &error)
        {
            Report(true, "stopped", error.what());
            uiContext.openMenuCount = 0;
        }
    }

    printf("%zu menu files, %d menus, %d items, %d expressions, %d scripts, %d draw calls\n", lists.size(),
        s_totals.menus, s_totals.items, s_totals.expressions, s_totals.scripts, s_drawCalls);
    printf("item types:");
    for (int32_t i = 0; i < 32; ++i)
        if (s_totals.itemTypes[i])
            printf(" %d:%d", i, s_totals.itemTypes[i]);
    printf("\noperators:");
    for (int32_t i = 0; i < NUM_OPERATORS; ++i)
        if (s_totals.operators[i])
            printf(" %s:%d", g_expOperatorNames[i], s_totals.operators[i]);
    printf("\ndvars that are read but made by others:");
    for (const std::string &name : s_unknownDvars)
        printf(" %s", name.c_str());
    printf("\n%s: %d failures, %d notes\n", s_failures ? "FAIL" : "OK", s_failures, s_notes);
    UI_Shutdown();
    return s_failures ? 1 : 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    using namespace qos;
    std::vector<const char *> maps;
    std::vector<int32_t> keys;
    const char *drawMenu = nullptr;
    for (int i = 1; i < argc; ++i)
    {
        const bool hasValue = i + 1 < argc;
        if (!strcmp(argv[i], "-language") && hasValue)
            s_language = argv[++i];
        else if (!strcmp(argv[i], "-map") && hasValue)
            maps.push_back(argv[++i]);
        else if (!strcmp(argv[i], "-draw") && hasValue)
            drawMenu = argv[++i];
        else if (!strcmp(argv[i], "-key") && hasValue)
            keys.push_back(atoi(argv[++i]));
        else
            s_gameFolder = argv[i];
    }
    if (!s_gameFolder)
    {
        printf("suqos_menucheck <game folder> [-language <folder>] [-map <name>]... [-draw <menu>] [-key <number>]...\n");
        return 2;
    }
    int result;
    try
    {
        result = RunCheck(maps, drawMenu, keys);
    }
    catch (const std::exception &error)
    {
        printf("FAIL at %s: %s\n", s_where.c_str(), error.what());
        result = 1;
    }
    DB_ShutdownXAssets();
    return result;
}
