#pragma once

// The playlists of "Play online": which maps, game types and rules a search is for. ui_playlists.cpp of the DLL.

#include <cstdint>

namespace qos
{

constexpr int32_t MAX_PLAYLISTS = 32;
constexpr int32_t MAX_PLAYLIST_ENTRIES = 128;
constexpr int32_t MAX_PLAYLIST_GAMETYPES = 32;

struct PlaylistEntry
{
    char map[32];
    char gameType[16];
    int32_t weight;
    int32_t remaining; // how often it can still be chosen in this round
};
static_assert(sizeof(PlaylistEntry) == 56);

struct Playlist
{
    char name[64];
    char description[256];
    char rules[1024];
    PlaylistEntry entries[MAX_PLAYLIST_ENTRIES];
    int32_t entryCount;
    int32_t unlockXp;
    int32_t maxParty;
    int32_t dlcFlags;
    bool isRanked;
    bool isQuickMatch;
};
static_assert(sizeof(Playlist) == 8532);

struct PlaylistGameType
{
    char script[16];
    char name[16];
    char displayName[64];
    char rules[1024];
    bool isTeamBased;
};
static_assert(sizeof(PlaylistGameType) == 1121);

void Playlist_Load();     // playlists.info of the zones
bool Playlist_IsLoaded(); // 0x115FB9A8
int32_t Playlist_GetVersion();
int32_t Playlist_GetCount();              // those with maps
int32_t Playlist_GetId(int32_t number);   // of the shown ones, which the dvar playlist counts
const Playlist &Playlist_Get(int32_t id);
int32_t Playlist_GetSelectedId();         // of the dvar playlist
int32_t Playlist_GetGameTypeCount();
const PlaylistGameType &Playlist_GetGameType(int32_t index);
int32_t Playlist_ChooseEntry(int32_t lastEntry); // by weight, not the last one again; -1 for any
int32_t Playlist_GetNextEntry(int32_t entry);
void Playlist_ChooseQuickMatch();         // sets the dvar playlist
void Playlist_RunRules(int32_t entry);    // sets the map, the game type and all rules
void Playlist_AddCommands();

} // namespace qos
