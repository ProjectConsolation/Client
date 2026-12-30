#include "ui_playlists.h"

#include <database/zone/load_menu.h>
#include <database/zone/zone_registry.h>
#include <qcommon/com_base.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace qos
{

static Playlist s_playlists[MAX_PLAYLISTS];                    // 0x11384508
static PlaylistGameType s_gameTypes[MAX_PLAYLIST_GAMETYPES];   // 0x113C6F88
static int32_t s_gameTypeCount;                                // 0x1055AF00, + 1
static int32_t s_version;                                      // 0x11370494
static bool s_isLoaded;

template <size_t Size>
static void CopyPlaylistText(char (&to)[Size], const std::string &from)
{
    strncpy_s(to, from.c_str(), _TRUNCATE);
}

// ---- reading the file ----

enum class PlaylistBlock
{
    None,
    GameType,
    Playlist,
};

struct PlaylistReader
{
    std::vector<std::string> words;
    int32_t line = 0;
    PlaylistBlock block = PlaylistBlock::None;
    int32_t id = 0;
    bool hasName = false, hasDescription = false; // in the language of the player

    PlaylistGameType &GameType() { return s_gameTypes[s_gameTypeCount - 1]; }
    Playlist &List() { return s_playlists[id]; }
    bool Has(size_t count) const { return words.size() >= count; }
};

// Words end at blanks, in quotes at the next quote. A map's line has commas.
static std::vector<std::string> SplitPlaylistLine(const std::string &line, bool isMapLine)
{
    std::vector<std::string> words;
    for (size_t i = 0; i < line.size();)
    {
        if ((uint8_t)line[i] <= ' ' || (isMapLine && line[i] == ','))
        {
            ++i;
            continue;
        }
        if (line.compare(i, 2, "//") == 0)
            break;
        if (line[i] == '"')
        {
            const size_t end = std::min(line.find('"', i + 1), line.size());
            words.push_back(line.substr(i + 1, end - i - 1));
            i = end + 1;
            continue;
        }
        const size_t start = i;
        while (i < line.size() && (uint8_t)line[i] > ' ' && !(isMapLine && line[i] == ','))
            ++i;
        words.push_back(line.substr(start, i - start));
    }
    return words;
}

static void PlaylistError(const PlaylistReader &reader, const char *text)
{
    base::Print(16, "Playlist error: line %i: %s\n", reader.line, text);
}

static void ReadGameTypeLine(PlaylistReader &reader)
{
    if (!reader.Has(2))
        return PlaylistError(reader, "Expected gametype name after gametype command");
    if (s_gameTypeCount >= MAX_PLAYLIST_GAMETYPES)
        return base::Print(16, "Playlist error: line %i: More than %i gametypes specified in playlist\n", reader.line, s_gameTypeCount);
    if (s_gameTypeCount && !reader.GameType().script[0])
        base::PrintError(16, "Playlist error: gametype %s has no script definition\n", reader.GameType().displayName);
    if (s_gameTypeCount && !reader.GameType().displayName[0])
        base::PrintError(16, "Playlist error: gametype %s has no localized name\n", reader.GameType().name);
    ++s_gameTypeCount;
    reader.GameType() = {};
    CopyPlaylistText(reader.GameType().name, reader.words[1]);
    reader.block = PlaylistBlock::GameType;
    reader.hasName = false;
}

static void ReadPlaylistLine(PlaylistReader &reader)
{
    if (!reader.Has(2))
        return PlaylistError(reader, "Expected playlist number after playlist command");
    const int32_t id = atoi(reader.words[1].c_str());
    reader.block = PlaylistBlock::Playlist;
    if (id < 0 || id >= MAX_PLAYLISTS)
        return base::Print(16, "Playlist error: line %i: Invalid playlist number %i after playlist command\n", reader.line, id);
    reader.id = id;
    reader.hasName = reader.hasDescription = false;
    reader.List() = {};
    reader.List().maxParty = 1;
}

static bool IsPlayerLanguage(const std::string &language)
{
    return !_stricmp(language.c_str(), base::LanguageFolder());
}

// name <language> "text". English stands in for a language that is missing.
static void ReadNameLine(PlaylistReader &reader)
{
    if (!reader.Has(2))
        return base::Print(16, "Playlist error: Expected language name after name command\n");
    const bool isPlayers = IsPlayerLanguage(reader.words[1]);
    if (!isPlayers && (reader.hasName || _stricmp(reader.words[1].c_str(), "english")))
        return;
    if (!reader.Has(3))
        return PlaylistError(reader, "Expected name after name command");
    reader.hasName |= isPlayers;
    if (reader.block == PlaylistBlock::GameType)
        CopyPlaylistText(reader.GameType().displayName, reader.words[2]);
    else if (reader.block == PlaylistBlock::Playlist)
        CopyPlaylistText(reader.List().name, reader.words[2]);
}

static void ReadDescriptionLine(PlaylistReader &reader)
{
    if (!reader.Has(2))
        return PlaylistError(reader, "Expected language name after description command");
    const bool isPlayers = IsPlayerLanguage(reader.words[1]);
    if (!isPlayers && (reader.hasDescription || _stricmp(reader.words[1].c_str(), "english")))
        return;
    if (!reader.Has(3))
        return PlaylistError(reader, "Expected playlist description after description <language> command");
    reader.hasDescription |= isPlayers;
    std::string text = reader.words[2];
    for (size_t at; (at = text.find("\\n")) != std::string::npos;)
        text.replace(at, 2, "\n");
    CopyPlaylistText(reader.List().description, text);
}

// rule and set: a dvar and its value, for the start of the match.
static void ReadRuleLine(PlaylistReader &reader)
{
    std::string rule;
    for (size_t i = 1; i < reader.words.size(); ++i)
        rule += (i > 1 ? " " : "") + reader.words[i];
    if (reader.block == PlaylistBlock::None)
        return PlaylistError(reader, "'rule' found outside of any gametype or playlist block");
    const bool isGameType = reader.block == PlaylistBlock::GameType;
    char(&rules)[1024] = isGameType ? reader.GameType().rules : reader.List().rules;
    if (strlen(rules) + rule.size() + 1 >= sizeof(rules))
    {
        base::PrintError(16, "Adding '%s' to %s rules would exceed %i bytes of rules buffer space\n", rule.c_str(),
            isGameType ? reader.GameType().name : reader.List().name, (int32_t)sizeof(rules));
        return;
    }
    if (rules[0])
        strcat_s(rules, ";");
    strcat_s(rules, rule.c_str());
}

// jb_mp_s: 0x102E1B70
static int32_t ReadPlaylistNumber(const PlaylistReader &reader, int32_t minimum, int32_t maximum)
{
    const char *const name = reader.words[0].c_str();
    if (!reader.Has(2))
    {
        base::PrintError(16, "Playlist error: line %i: Expected '%s' number after '%s' command\n", reader.line, name, name);
        return minimum;
    }
    const int32_t value = atoi(reader.words[1].c_str());
    if (value < minimum)
        base::PrintError(16, "Playlist error: line %i: '%s' number (%i) must be >= %i, \n", reader.line, name, minimum, minimum);
    else if (value > maximum)
        base::PrintError(16, "Playlist error: line %i: '%s' number (%i) must be <= %i, \n", reader.line, name, maximum, maximum);
    return value;
}

static void ReadMapLine(PlaylistReader &reader, const std::string &line)
{
    reader.words = SplitPlaylistLine(line, true);
    Playlist &list = reader.List();
    if (list.entryCount >= MAX_PLAYLIST_ENTRIES)
    {
        base::PrintError(16, "line %i: Exceeded max entries %d in playlist %i\n", reader.line, MAX_PLAYLIST_ENTRIES, reader.id);
        return;
    }
    PlaylistEntry entry{};
    if (reader.Has(3))
    {
        CopyPlaylistText(entry.map, reader.words[0]);
        CopyPlaylistText(entry.gameType, reader.words[1]);
        entry.weight = atoi(reader.words[2].c_str());
    }
    if (entry.weight <= 0)
    {
        base::PrintError(16, "line %i: Invalid line in playlist %i\n", reader.line, reader.id);
        return;
    }
    list.entries[list.entryCount++] = entry;
}

static void ReadPlaylistFlag(PlaylistReader &reader, const std::string &command)
{
    if (reader.block != PlaylistBlock::Playlist)
        return PlaylistError(reader, ("Stray '" + command + "' line outside of playlist block").c_str());
    Playlist &list = reader.List();
    if (command == "ranked")
        list.isRanked = true;
    else if (command == "quickmatch")
        list.isQuickMatch = true;
    else if (command == "unlockxp")
        list.unlockXp = ReadPlaylistNumber(reader, 0, INT32_MAX);
    else if (command == "maxparty")
        list.maxParty = ReadPlaylistNumber(reader, 1, 12);
    else
        list.dlcFlags |= 1 << (ReadPlaylistNumber(reader, 1, INT32_MAX) + 1);
}

static void ReadPlaylistCommand(PlaylistReader &reader, const std::string &line)
{
    std::string command = reader.words[0];
    std::transform(command.begin(), command.end(), command.begin(), [](char c) { return (char)tolower((uint8_t)c); });
    if (command == "version")
    {
        s_version = reader.Has(2) ? atoi(reader.words[1].c_str()) : -1;
        if (s_version < 0)
            PlaylistError(reader, "Invalid version number after version command");
    }
    else if (command == "gametype")
        ReadGameTypeLine(reader);
    else if (command == "playlist")
        ReadPlaylistLine(reader);
    else if (command == "script")
    {
        if (reader.block != PlaylistBlock::GameType)
            PlaylistError(reader, "Stray 'script' line outside of gametype block");
        else if (!reader.Has(2))
            PlaylistError(reader, "Expected script name after script command");
        else
            CopyPlaylistText(reader.GameType().script, reader.words[1]);
    }
    else if (command == "rule" || command == "set")
        ReadRuleLine(reader);
    else if (command == "name")
        ReadNameLine(reader);
    else if (command == "description")
        ReadDescriptionLine(reader);
    else if (command == "teambased")
    {
        if (reader.block == PlaylistBlock::GameType)
            reader.GameType().isTeamBased = true;
        else
            PlaylistError(reader, "found 'teambased' flag outside of gametype definition.");
    }
    else if (command == "ranked" || command == "quickmatch" || command == "unlockxp" || command == "maxparty" || command == "dlc")
        ReadPlaylistFlag(reader, command);
    else
        ReadMapLine(reader, line);
}

// jb_mp_s: 0x102E1D60
static void Playlist_ParsePlaylists(const char *text)
{
    memset(s_playlists, 0, sizeof(s_playlists));
    memset(s_gameTypes, 0, sizeof(s_gameTypes));
    s_gameTypeCount = 0;
    PlaylistReader reader;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        ++reader.line;
        reader.words = SplitPlaylistLine(line, false);
        if (!reader.words.empty())
            ReadPlaylistCommand(reader, line);
    }
}

// jb_mp_s: 0x10240690
void Playlist_Load()
{
    // SUQOS: DEVIATION - the DLL got them from Xbox LIVE. The Client mod has its own in patch_consolation.
    const RawFile *file = nullptr;
    for (const char *const name : { "consolation/playlists.info", "playlists.info" })
        if (!file || !file->buffer)
            file = (const RawFile *)DB_FindXAssetHeader(ASSET_TYPE_RAWFILE, name, false);
    if (!file || !file->buffer)
        return base::Print(16, "Unable to find file 'playlists.info'\n");
    Playlist_ParsePlaylists(file->buffer);
    s_isLoaded = true;
    if (const int32_t selected = (int32_t)base::Dvar_Number("playlist"); selected < 0 || selected >= Playlist_GetCount())
        base::Dvar_SetText("playlist", "0");
}

bool Playlist_IsLoaded()
{
    return s_isLoaded;
}

int32_t Playlist_GetVersion()
{
    return s_version;
}

// ---- what is in it ----

// jb_mp_s: 0x102E1800
int32_t Playlist_GetCount()
{
    return (int32_t)std::count_if(std::begin(s_playlists), std::end(s_playlists), [](const Playlist &list) { return list.entryCount != 0; });
}

// jb_mp_s: 0x102E1A20. SUQOS: DEVIATION - a number that is too large gives the first one, not the count of them.
int32_t Playlist_GetId(int32_t number)
{
    for (int32_t id = 0; id < MAX_PLAYLISTS; ++id)
        if (s_playlists[id].entryCount && !number--)
            return id;
    return 0;
}

const Playlist &Playlist_Get(int32_t id)
{
    return s_playlists[id];
}

int32_t Playlist_GetSelectedId()
{
    return Playlist_GetId((int32_t)base::Dvar_Number("playlist"));
}

int32_t Playlist_GetGameTypeCount()
{
    return s_gameTypeCount;
}

const PlaylistGameType &Playlist_GetGameType(int32_t index)
{
    return s_gameTypes[index];
}

// jb_mp_s: 0x102E1B10
static const PlaylistGameType *Playlist_FindGametype(const char *name)
{
    for (int32_t i = 0; i < s_gameTypeCount; ++i)
        if (!_stricmp(s_gameTypes[i].name, name))
            return &s_gameTypes[i];
    base::PrintError(16, "Unknown gametype name %s\n", name);
    return nullptr;
}

// ---- choosing ----

// jb_mp_s: 0x102E1700
static int32_t GetRemainingWeight(const Playlist &list, int32_t lastEntry)
{
    int32_t total = 0;
    for (int32_t i = 0; i < list.entryCount; ++i)
        if (i != lastEntry)
            total += list.entries[i].remaining;
    return total;
}

// jb_mp_s: 0x102E1C80, 0x102E18A0, 0x102E1740. Each entry comes as often as its weight says before all begin again.
int32_t Playlist_ChooseEntry(int32_t lastEntry)
{
    Playlist &list = s_playlists[Playlist_GetSelectedId()];
    if (!list.entryCount)
    {
        base::PrintError(16, "Playlist %s has no entries\n", list.name);
        return -1;
    }
    int32_t total = GetRemainingWeight(list, lastEntry);
    if (!total)
    {
        for (int32_t i = 0; i < list.entryCount; ++i)
            list.entries[i].remaining = list.entries[i].weight;
        total = GetRemainingWeight(list, lastEntry);
    }
    const int32_t chosenWeight = (int32_t)((int64_t)rand() * total >> 15);
    int32_t chosen = 0;
    for (int32_t i = 0, weight = 0; i < list.entryCount; ++i)
    {
        if (i == lastEntry)
            continue;
        weight += list.entries[i].remaining;
        if (chosenWeight < weight)
        {
            chosen = i;
            break;
        }
    }
    if (list.entries[chosen].remaining)
        --list.entries[chosen].remaining;
    else
        base::PrintWarning(16, "Trying to mark playlistId %i, entry %i as played but it's already reached its quota for this playlist\n",
            Playlist_GetSelectedId(), chosen);
    return chosen;
}

// jb_mp_s: 0x102E2CE0
int32_t Playlist_GetNextEntry(int32_t entry)
{
    const Playlist &list = s_playlists[Playlist_GetSelectedId()];
    return list.entryCount ? (entry + 1) % list.entryCount : -1;
}

// jb_mp_s: 0x102E2D90, 0x102E1790, 0x102E2D30
void Playlist_ChooseQuickMatch()
{
    std::vector<int32_t> numbers;
    for (int32_t number = 0; number < Playlist_GetCount(); ++number)
        if (s_playlists[Playlist_GetId(number)].isQuickMatch)
            numbers.push_back(number);
    if (numbers.empty())
        return base::PrintError(16, "No Playlists have 'quickmatch' enabled.\n");
    const int32_t chosen = (int32_t)((float)rand() * (float)numbers.size() * 0.000030517578125f);
    base::Dvar_SetText("playlist", std::to_string(numbers[chosen]).c_str());
}

// jb_mp_s: 0x102E2AA0
void Playlist_RunRules(int32_t entry)
{
    if (!s_isLoaded)
        return;
    const Playlist &list = s_playlists[Playlist_GetSelectedId()];
    if (entry > list.entryCount)
        entry = list.entryCount - 1;
    if (entry < 0)
        return;
    const PlaylistEntry &chosen = list.entries[entry];
    const PlaylistGameType *const gameType = Playlist_FindGametype(chosen.gameType);
    base::Dvar_SetText("xblive_rankedmatch", list.isRanked ? "1" : "0");
    base::Dvar_SetText("ui_mapname", chosen.map);
    base::Dvar_SetText("ui_gametype", gameType ? gameType->script : chosen.gameType);
    base::Command_ExecuteNow("exec default_xboxlive.cfg");
    base::Command_ExecuteNow(list.rules);
    if (gameType)
    {
        base::Command_ExecuteNow(gameType->rules);
        base::Dvar_SetText("party_teambased", gameType->isTeamBased ? "1" : "0");
    }
}

// ---- commands ----

static int32_t s_currentEntry; // of the lobby, 0x111F45E4

static void RunEntry(int32_t entry)
{
    s_currentEntry = std::max(entry, 0);
    Playlist_RunRules(s_currentEntry);
}

void Playlist_AddCommands()
{
    base::Command_Add("runplaylistrules", [] { Playlist_RunRules(0); }); // jb_mp_s: 0x103252D0
    base::Command_Add("xplaylistcyclegame", [] {                        // jb_mp_s: 0x10310570
        if (base::Dvar_Number("xblive_privatematch") == 0.0)
            RunEntry(Playlist_GetNextEntry(s_currentEntry));
    });
    base::Command_Add("xplaylistquicklist", [] { // jb_mp_s: 0x10310610
        Playlist_ChooseQuickMatch();
        RunEntry(Playlist_ChooseEntry(-1));
    });
    base::Command_Add("xplaylistchoosegame", [] { RunEntry(Playlist_ChooseEntry(-1)); }); // jb_mp_s: 0x1030FC90
    base::Command_Add("xplaylistchoosenextplaylist", [] { RunEntry(Playlist_ChooseEntry(s_currentEntry)); }); // jb_mp_s: 0x1030FD00
}

} // namespace qos
