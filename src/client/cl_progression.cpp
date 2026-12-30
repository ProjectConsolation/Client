// After progression.cpp of the Client mod.

#include "cl_progression.h"

#include <cgame/cg_buyable_items.h>
#include <client/cl_public.h>
#include <qcommon/com_base.h>
#include <qcommon/live_storage.h>

#include <cstdlib>
#include <cstring>
#include <iterator>

namespace qos
{

struct PlayerRank
{
    const char *id;
    const char *name;
    int32_t minXp;
};
static constexpr PlayerRank s_ranks[] = {
    { "PVT", "Private", 0 },
    { "PFC", "Private First Class", 100 },
    { "LCPL", "Lance Corporal", 400 },
    { "CPL", "Corporal", 1000 },
    { "SGT", "Sergeant", 2000 },
    { "SSGT", "Staff Sergeant", 3500 },
    { "GYSGT", "Gunnery Sergeant", 5500 },
    { "MSGT", "Master Sergeant", 8000 },
    { "MGYSGT", "Master Gunnery Sergeant", 11000 },
    { "2NDLT", "Second Lieutenant", 15500 },
    { "1STLT", "First Lieutenant", 21500 },
    { "CAPT", "Captain", 29500 },
    { "MAJ", "Major", 40000 },
    { "LTCOL", "Lieutenant Colonel", 53500 },
    { "COL", "Colonel", 70500 },
    { "BGEN", "Brigadier General", 94500 },
    { "MAJGEN", "Major General", 125500 },
    { "LTGEN", "Lieutenant General", 167500 },
    { "GEN", "General", 233000 },
};
constexpr int32_t RANK_COUNT = (int32_t)std::size(s_ranks);

static bool IsOutsideMatch(const char *command)
{
    if (CL_GetConnectionState() <= CA_CINEMATIC)
        return true;
    base::PrintError(0, "%s: leave the current match first.\n", command);
    return false;
}

static int32_t GetRankForXp(int32_t xp)
{
    int32_t rank = 0;
    while (rank + 1 < RANK_COUNT && xp >= s_ranks[rank + 1].minXp)
        ++rank;
    return rank;
}

static void SetRank(int32_t rank)
{
    const int32_t xpStat = LiveStorage_FindStat("RANKXP");
    const int32_t oldXp = LiveStorage_GetStat(xpStat);
    if (xpStat < 0 || oldXp == s_ranks[rank].minXp)
        return;
    LiveStorage_MarkRankSet();
    LiveStorage_SetStat(xpStat, s_ranks[rank].minXp);
    base::Command_ExecuteNow("uploadStats");
    base::Print(0, "Rank set to %d %s (%d XP). To restore the previous XP: statset %d %d; uploadStats\n", rank + 1,
        s_ranks[rank].name, s_ranks[rank].minXp, xpStat, oldXp);
    base::Print(0, "Leaderboard uploads are now disabled for this profile until its stats are reset.\n");
}

static void Rank_f()
{
    const int32_t xp = LiveStorage_GetStat(LiveStorage_FindStat("RANKXP"));
    if (base::Command_ArgCount() < 2)
    {
        const int32_t rank = GetRankForXp(xp);
        base::Print(0, "Current rank: %d %s (%s), %d XP\nusage: rank <1-%d or abbreviation>\n", rank + 1, s_ranks[rank].name,
            s_ranks[rank].id, xp, RANK_COUNT);
        for (int32_t i = 0; i < RANK_COUNT; ++i)
            base::Print(0, "  %2d  %-7s %s (%d XP)\n", i + 1, s_ranks[i].id, s_ranks[i].name, s_ranks[i].minXp);
        return;
    }
    const char *const wanted = base::Command_Arg(1);
    int32_t rank = atoi(wanted) - 1;
    for (int32_t i = 0; i < RANK_COUNT; ++i)
        if (!_stricmp(wanted, s_ranks[i].id))
            rank = i;
    if (rank < 0 || rank >= RANK_COUNT)
        base::PrintError(0, "rank: expected 1-%d or an abbreviation; run rank without arguments for the list.\n", RANK_COUNT);
    else if (IsOutsideMatch("rank"))
        SetRank(rank);
}

static void UnlockAll_f()
{
    if (!IsOutsideMatch("unlockall"))
        return;
    const int32_t unlocked = CG_OwnAllBuyableItems();
    base::Print(0, "Unlocked %d of %d weapon store items.\n", unlocked, CG_GetBuyableItemCount());
    if (LiveStorage_GetStat(LiveStorage_FindStat("RANKXP")) < s_ranks[RANK_COUNT - 1].minXp)
        SetRank(RANK_COUNT - 1);
    else
        base::Print(0, "Already at the maximum rank.\n");
}

void CL_AddProgressionCommands()
{
    base::Command_Add("rank", Rank_f);
    base::Command_Add("unlockall", UnlockAll_f);
}

} // namespace qos
