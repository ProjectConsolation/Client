#include "live_storage.h"

#include <client/cl_public.h>
#include <database/db_connect.h>
#include <database/zone/load_menu.h>
#include <database/zone/zone_registry.h>
#include <qcommon/com_base.h>

#include <zlib/zlib.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace qos
{

struct PlayerStatData // 0x1160BFB0
{
    uint32_t checksum; // of all that follows
    uint8_t bytes[PLAYER_STAT_BYTE_COUNT];
    int32_t numbers[PLAYER_STAT_COUNT - PLAYER_STAT_BYTE_COUNT];
    uint8_t unknown_1F3C[PLAYER_STAT_DATA_SIZE - 0x1F3C - 4];
    uint32_t rankMark; // of the mod: the rank was set by a command
};
static_assert(sizeof(PlayerStatData) == PLAYER_STAT_DATA_SIZE);

static PlayerStatData s_stats;
static bool s_hasStats;       // 0x116101C8
static bool s_statsChanged;   // 0x116101C9
static bool s_profileChanged; // 0x115FB435
static GamerLoadouts s_loadouts;
static std::string s_profileText; // as it was saved

// ---- files ----

static std::vector<uint8_t> ReadWholeFile(const std::string &path)
{
    std::vector<uint8_t> data;
    FILE *file = nullptr;
    if (fopen_s(&file, path.c_str(), "rb") || !file)
        return data;
    uint8_t buffer[4096];
    for (size_t count; (count = fread(buffer, 1, sizeof(buffer), file)) > 0;)
        data.insert(data.end(), buffer, buffer + count);
    fclose(file);
    return data;
}

// Into a new file first, so that the old one is whole until the new one is.
static bool WriteWholeFile(const std::string &path, const void *data, size_t size)
{
    const std::string temporary = path + ".new";
    FILE *file = nullptr;
    if (fopen_s(&file, temporary.c_str(), "wb") || !file)
        return false;
    const bool isWritten = fwrite(data, size, 1, file) == 1;
    fclose(file);
    std::error_code error;
    if (isWritten)
        std::filesystem::rename(temporary, path, error);
    return isWritten && !error;
}

// The newest file with this path below storage/profiles/<player>/ in the game folder.
static std::vector<uint8_t> ReadModFile(const char *pathInProfile)
{
    std::filesystem::path newest;
    std::filesystem::file_time_type newestTime;
    std::error_code error;
    for (const auto &entry : std::filesystem::directory_iterator(std::string(base::GameFolder()) + "/storage/profiles", error))
    {
        const std::filesystem::path path = entry.path() / pathInProfile;
        const auto time = std::filesystem::last_write_time(path, error);
        if (!error && (newest.empty() || time > newestTime))
        {
            newest = path;
            newestTime = time;
        }
    }
    if (newest.empty())
        return {};
    base::Print(16, "Imported a copy of %s\n", newest.string().c_str());
    return ReadWholeFile(newest.string());
}

// ---- stats ----

// jb_mp_s: 0x10404160
static uint32_t GetStatChecksum()
{
    return (uint32_t)crc32(0, s_stats.bytes, (uInt)(sizeof(s_stats) - sizeof(s_stats.checksum)));
}

// jb_mp_s: 0x1023FF50
static void SaveStats()
{
    if (!s_hasStats || !s_statsChanged)
        return;
    s_stats.checksum = GetStatChecksum();
    if (!WriteWholeFile(base::ProfileFilePath("mpdata"), &s_stats, sizeof(s_stats)))
        base::PrintWarning(16, "Error writing stats\n");
    s_statsChanged = false;
}

// jb_mp_s: 0x10240990
static void ResetStats()
{
    constexpr int32_t STAT_VERSION_INDEX = 299;
    memset(&s_stats, 0, sizeof(s_stats));
    base::Command_ExecuteNow("exec mp/stats_init.cfg");
    s_stats.checksum = GetStatChecksum();
    LiveStorage_SetStat(STAT_VERSION_INDEX, (int32_t)base::Dvar_Number("stat_version"));
    s_statsChanged = false;
}

constexpr uint32_t RANK_IS_SET = 0x50525343; // "CSRP"

void LiveStorage_MarkRankSet()
{
    s_stats.rankMark = RANK_IS_SET;
    s_statsChanged = true;
}

bool LiveStorage_IsRankSet()
{
    return s_hasStats && s_stats.rankMark == RANK_IS_SET;
}

// jb_mp_s: 0x102403D0
int32_t LiveStorage_GetStat(int32_t index)
{
    if (!s_hasStats || index < 0 || index >= PLAYER_STAT_COUNT)
        return 0;
    return index < PLAYER_STAT_BYTE_COUNT ? s_stats.bytes[index] : s_stats.numbers[index - PLAYER_STAT_BYTE_COUNT];
}

// jb_mp_s: 0x102402D0
void LiveStorage_SetStat(int32_t index, int32_t value)
{
    if (!s_hasStats)
    {
        base::Print(14, "Tried to set stat index %i before we have downloaded player stats\n", index);
        return;
    }
    if (index < 0 || index >= PLAYER_STAT_COUNT)
        return;
    if (index < PLAYER_STAT_BYTE_COUNT && (uint32_t)value > UINT8_MAX)
    {
        base::PrintError(14, "Trying to set index %i (which is a byte value) to invalid value %i\n", index, value);
        return;
    }
    const int32_t old = LiveStorage_GetStat(index);
    if (old == value)
        return;
    if (base::Dvar_Number("debugStats") != 0)
        base::Print(14, "Setting stat %i from %i to %i\n", index, old, value);
    if (index < PLAYER_STAT_BYTE_COUNT)
        s_stats.bytes[index] = (uint8_t)value;
    else
        s_stats.numbers[index - PLAYER_STAT_BYTE_COUNT] = value;
    s_statsChanged = true;
}

// jb_mp_s: 0x102404F0
int32_t LiveStorage_FindStat(const char *name)
{
    const auto *const table = (const StringTable *)DB_FindXAssetHeader(ASSET_TYPE_STRINGTABLE, "mp/playerStatsTable.csv", false);
    for (int32_t row = 0; table && row < table->rowCount; ++row)
    {
        const char *const *cells = &table->values[row * table->columnCount];
        if (cells[1] && !_stricmp(cells[1], name))
            return atoi(cells[0]);
    }
    return -1;
}

int32_t LiveStorage_GetStatByName(const char *name)
{
    return LiveStorage_GetStat(LiveStorage_FindStat(name));
}

const uint8_t *LiveStorage_GetStatData()
{
    s_stats.checksum = GetStatChecksum();
    return (const uint8_t *)&s_stats;
}

static int32_t StatArg(int32_t arg)
{
    return arg < base::Command_ArgCount() ? atoi(base::Command_Arg(arg)) : 0;
}

// jb_mp_s: 0x10240F70
static void StatSet_f()
{
    if (base::Command_ArgCount() < 2)
    {
        base::Print(16, "statset usage: statset <index> <value>\n");
        return;
    }
    const connstate_t state = CL_GetConnectionState();
    if (state > CA_DISCONNECTED && state != CA_SENDINGSTATS)
    {
        base::PrintError(16, "Trying to set client stat number %i while connected to a server (clcState = %i)!\n", StatArg(1), state);
        return;
    }
    LiveStorage_SetStat(StatArg(1), StatArg(2));
}

void LiveStorage_Init()
{
    base::Command_Add("statAdd", [] { // jb_mp_s: 0x10240600
        if (base::Command_ArgCount() < 2)
            base::Print(16, "statadd usage: statadd <index> <amount_to_add>\n");
        else if (StatArg(2))
            LiveStorage_SetStat(StatArg(1), LiveStorage_GetStat(StatArg(1)) + StatArg(2));
    });
    base::Command_Add("statSub", [] { // jb_mp_s: 0x10240570
        if (base::Command_ArgCount() < 2)
            base::Print(16, "statsub usage: statsub <index> <amount_to_subtract>\n");
        else if (StatArg(2))
            LiveStorage_SetStat(StatArg(1), LiveStorage_GetStat(StatArg(1)) - StatArg(2));
    });
    base::Command_Add("statSet", StatSet_f);
    base::Command_Add("statGet", [] { // jb_mp_s: 0x10240470
        base::Print(16, "Stat %i: %i\n", StatArg(1), LiveStorage_GetStat(StatArg(1)));
    });
    base::Command_Add("statGetInDvar", [] { // jb_mp_s: 0x102407C0
        if (base::Command_ArgCount() < 2)
            base::Print(16, "statgetindvar usage: statgetindvar <index> <dvar>\n");
        else if (base::Command_ArgCount() > 2)
            base::Dvar_SetText(base::Command_Arg(2), std::to_string(LiveStorage_GetStat(StatArg(1))).c_str());
    });
    base::Command_Add("uploadStats", SaveStats);
    base::Command_Add("resetStats", [] { // jb_mp_s: 0x1031F7D0
        ResetStats();
        s_statsChanged = true;
        SaveStats();
    });

    s_hasStats = true;
    std::vector<uint8_t> data = ReadWholeFile(base::ProfileFilePath("mpdata"));
    const bool isImported = data.empty();
    if (isImported)
        data = ReadModFile("title_storage/3/mpdata");
    if (data.size() != sizeof(s_stats))
    {
        base::Print(16, "No stats found, zeroing out stats buffer\n");
        ResetStats();
        return;
    }
    memcpy(&s_stats, data.data(), sizeof(s_stats));
    if (s_stats.checksum != GetStatChecksum())
        base::Print(16, "Stats had a checksum of %u but we expected a checksum of %u\n", s_stats.checksum, GetStatChecksum());
    s_statsChanged = isImported;
}

// ---- profile ----

// The values of the DLL's profile that are saved nowhere else: they have no ARCHIVE flag. Those of its lists that have one
// (sensitivity, volume, cover hints, gamepad) are in the config. The text has room for 700 bytes, so the motd is last.
// 0x10557630, 0x10557644, 0x10557678, 0x10557684, 0x1055CEA4
static const char *const s_profileDvars[] = { "playlist", "clanName", "customclass1", "customclass2", "customclass3",
    "customclass4", "customclass5", "snd_musicvolume", "r_displaybrightness", "r_displaycontrast", "cg_drawcenterdot",
    "aim_autoaim_enabled", "aim_lockon_enabled", "aim_slowdown_enabled", "motd" };
static const char *const s_loadoutParts[LOADOUT_ITEM_COUNT] = { "PrimaryWeapon", "SecondaryWeapon", "Grenade", "Gadget1",
    "Gadget2", "PrimaryAttachment", "SecondaryAttachment" };

constexpr size_t PROFILE_TEXT_SIZE = 700;
constexpr size_t PROFILE_DATA_SIZE = 1000;

static std::string LoadoutDvarName(int32_t slot, int32_t item)
{
    return "cg_slot" + std::to_string(slot + 1) + s_loadoutParts[item];
}

// jb_mp_s: 0x102423F0
static std::string MakeProfileText()
{
    std::string text;
    for (const char *name : s_profileDvars)
        if (base::Dvar_Find(name))
            text += std::string("set ") + name + " \"" + base::Dvar_Text(name) + "\"\n";
    text.resize(std::min(text.size(), PROFILE_TEXT_SIZE - 1));
    return text;
}

// jb_mp_s: 0x10241930
static void ReadLoadoutDvars()
{
    for (int32_t slot = 0; slot < LOADOUT_SLOT_COUNT; ++slot)
    {
        for (int32_t item = 0; item < LOADOUT_ITEM_COUNT; ++item)
        {
            const int32_t value = (int32_t)base::Dvar_Number(LoadoutDvarName(slot, item).c_str());
            s_profileChanged |= s_loadouts.slots[slot][item] != value;
            s_loadouts.slots[slot][item] = value;
        }
    }
}

// jb_mp_s: 0x102439B0, 0x10242720, 0x10242580
static void SaveProfile()
{
    ReadLoadoutDvars();
    const std::string text = MakeProfileText();
    if (!s_profileChanged && text == s_profileText)
        return;
    uint8_t data[PROFILE_DATA_SIZE] = {};
    memcpy(data, text.data(), text.size());
    memcpy(&data[PROFILE_TEXT_SIZE], &s_loadouts, sizeof(s_loadouts));
    if (!WriteWholeFile(base::ProfileFilePath("mpprofile"), data, sizeof(data)))
        base::PrintWarning(16, "Couldn't write the loadouts and bought items\n");
    s_profileText = text;
    s_profileChanged = false;
}

// jb_mp_s: 0x102435D0 (the first case), 0x102433B0
static void LoadProfile()
{
    std::vector<uint8_t> data = ReadWholeFile(base::ProfileFilePath("mpprofile"));
    if (data.empty())
    {
        data = ReadModFile("settings/41560829/63E83FFD.bin");
        s_profileChanged = !data.empty();
    }
    if (data.size() < PROFILE_TEXT_SIZE + sizeof(s_loadouts))
    {
        ReadLoadoutDvars();
        s_profileText = MakeProfileText();
        s_profileChanged = true;
        return;
    }
    data[PROFILE_TEXT_SIZE - 1] = 0;
    base::Command_ExecuteNow((const char *)data.data());
    memcpy(&s_loadouts, &data[PROFILE_TEXT_SIZE], sizeof(s_loadouts));
    for (int32_t slot = 0; slot < LOADOUT_SLOT_COUNT; ++slot)
        for (int32_t item = 0; item < LOADOUT_ITEM_COUNT; ++item)
            base::Dvar_SetText(LoadoutDvarName(slot, item).c_str(), std::to_string(s_loadouts.slots[slot][item]).c_str());
    s_profileText = MakeProfileText();
}

void GamerProfile_Init()
{
    LoadProfile();
    base::Command_Add("updategamerprofile", SaveProfile);     // jb_mp_s: 0x1030FD10
    base::Command_Add("updatedvarsfromprofile", LoadProfile); // jb_mp_s: 0x1030FB50
}

uint32_t *GamerProfile_GetOwnedItems()
{
    return s_loadouts.ownedItems;
}

void GamerProfile_MarkChanged()
{
    s_profileChanged = true;
}

void LiveStorage_Frame()
{
    constexpr int32_t PROFILE_INTERVAL = 1000, STATS_INTERVAL = 15000;
    static int32_t s_lastProfileTime, s_lastStatsTime;
    const int32_t now = base::Milliseconds();
    if (now - s_lastProfileTime >= PROFILE_INTERVAL)
    {
        s_lastProfileTime = now;
        SaveProfile();
    }
    if (now - s_lastStatsTime >= STATS_INTERVAL)
    {
        s_lastStatsTime = now;
        SaveStats();
    }
}

void LiveStorage_Shutdown()
{
    SaveProfile();
    SaveStats();
}

} // namespace qos
