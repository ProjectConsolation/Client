// The functions of the client game through which nearly every sound goes

#include "snd_local.h"
#include "universal/snap_float.h"

#include <algorithm>

namespace qos
{

// jb_mp_s: 0x102BD280, 0x102BD3A0
static void CG_SubtitleSndLengthNotify(int32_t msec, void *data)
{
    const snd_alias_t *alias = (const snd_alias_t *)data;
    if (!msec || !alias->subtitle || !g_sndHost.printSubtitle)
        return;
    const float minTime = g_sndHost.getSubtitleMinTime ? g_sndHost.getSubtitleMinTime() : 0.0f;
    g_sndHost.printSubtitle(alias->subtitle, std::max(msec, SnapFloatToInt(minTime * 1000.0f)));
}

static int32_t AddSubtitle(int32_t playbackId, const snd_alias_t *alias)
{
    SND_AddLengthNotify(playbackId, const_cast<snd_alias_t *>(alias), CG_SubtitleSndLengthNotify);
    return playbackId;
}

// jb_mp_s: 0x102BD5F0
int32_t CG_PlaySoundAlias(int32_t sndEnt, const float *org, const snd_alias_list_t *list)
{
    const snd_alias_t *alias = list && list->aliasName ? Com_PickSoundAliasFromList(list) : nullptr;
    return alias ? AddSubtitle(SND_PlaySoundAlias(alias, sndEnt, org, 0, SND_SYSTEM_CGAME), alias) : -1;
}

// jb_mp_s: 0x102BD560
int32_t CG_PlaySoundAliasByName(int32_t sndEnt, const float *org, const char *name)
{
    const snd_alias_t *alias = name ? Com_PickSoundAlias(name) : nullptr;
    return alias ? AddSubtitle(SND_PlaySoundAlias(alias, sndEnt, org, 0, SND_SYSTEM_CGAME), alias) : -1;
}

// jb_mp_s: 0x102BD4E0
int32_t CG_PlaySoundAliasAsMasterByName(int32_t sndEnt, const float *org, const char *name)
{
    const snd_alias_t *alias = name ? Com_PickSoundAlias(name) : nullptr;
    return alias ? AddSubtitle(SND_PlaySoundAliasAsMaster(alias, sndEnt, org, 0, SND_SYSTEM_CGAME), alias) : -1;
}

// jb_mp_s: 0x102BD460
int32_t CG_FadeInSoundAliasByName(int32_t sndEnt, const float *org, int32_t fadetime, const char *name)
{
    const snd_alias_t *alias = name ? Com_PickSoundAlias(name) : nullptr;
    return alias ? AddSubtitle(SND_FadeInSoundAlias(alias, sndEnt, org, 0, fadetime, SND_SYSTEM_CGAME), alias) : -1;
}

// jb_mp_s: 0x102BCAF0
void CG_StopSoundAlias(int32_t sndEnt, const snd_alias_list_t *list)
{
    if (list && list->aliasName)
        SND_StopSoundAlias(sndEnt, list->aliasName);
}

} // namespace qos
