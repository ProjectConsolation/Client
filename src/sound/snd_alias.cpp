#include "snd_local.h"

#include <database/zone/zone_registry.h>

#include <cstring>
#include <string>

namespace qos
{

// jb_mp_s: 0x10265F20, 0x10265F50
const snd_alias_list_t *Com_FindSoundAlias(const char *name)
{
    const snd_alias_list_t *list = DB_FindXAsset<snd_alias_list_t>(ASSET_TYPE_SOUND, name);
    return DB_IsXAssetDefault(ASSET_TYPE_SOUND, name) ? nullptr : list;
}

// jb_mp_s: 0x10265B50 - a generator of its own, 0 to 32767
static int32_t RandomForAliases()
{
    static uint32_t s_seed;
    s_seed = 214013 * s_seed + 2531011;
    return (int32_t)(s_seed >> 16 & 0x7FFF);
}

// jb_mp_s: 0x10265B90
// By probability. With more than two aliases the one that was played last is not taken again: the last of the
// list has the highest sequence, and when that comes up another one is drawn from the rest.
const snd_alias_t *Com_PickSoundAliasFromList(const snd_alias_list_t *list)
{
    if (!list)
        return nullptr;
    snd_alias_t *aliases = list->head;
    if (list->count == 1)
        return aliases;
    // SUQOS: DEVIATION - the DLL reads past an empty list
    if (list->count < 1 || !aliases)
        return nullptr;

    snd_alias_t *picked = &aliases[0];
    int32_t lastSequence = aliases[0].sequence;
    float sum = aliases[0].probability;
    for (int32_t i = 1; i < list->count; ++i)
    {
        sum += aliases[i].probability;
        if (aliases[i].probability * 32768.0f > (float)RandomForAliases() * sum)
            picked = &aliases[i];
        if (lastSequence < aliases[i].sequence)
            lastSequence = aliases[i].sequence;
    }
    if (list->count > 2 && picked->sequence == lastSequence)
    {
        sum = 0.0f;
        for (int32_t i = 0; i < list->count; ++i)
        {
            if (aliases[i].sequence == lastSequence)
                continue;
            sum += aliases[i].probability;
            if (aliases[i].probability * 32768.0f > (float)RandomForAliases() * sum)
                picked = &aliases[i];
        }
    }
    picked->sequence = lastSequence + 1;
    return picked;
}

// jb_mp_s: 0x10265FC0, 0x103027B0
const snd_alias_t *Com_PickSoundAlias(const char *name)
{
    return Com_PickSoundAliasFromList(Com_FindSoundAlias(name));
}

// jb_mp_s: 0x10265F80
bool Com_AliasNameRefersToSingleAlias(const char *name)
{
    const snd_alias_list_t *list = Com_FindSoundAlias(name);
    return list && list->count == 1;
}

// jb_mp_s: 0x10265E80
float Com_GetVolumeFalloffCurveValue(const SndCurve *curve, float fraction)
{
    for (int32_t i = 1; i < curve->knotCount; ++i)
    {
        const float *from = curve->knots[i - 1];
        const float *to = curve->knots[i];
        if (to[0] < fraction)
            continue;
        const float value = (fraction - from[0]) / (to[0] - from[0]) * (to[1] - from[1]) + from[1];
        if (value >= 0.0f)
            return value;
        break;
    }
    return curve->knotCount > 0 ? curve->knots[curve->knotCount - 1][1] : -1.0f;
}

// jb_mp_s: 0x10265FF0
const snd_alias_t *SND_GetAliasWithOffset(const char *name, int32_t offset)
{
    const snd_alias_list_t *list = Com_FindSoundAlias(name);
    if (!list || !list->count)
        SND_Error("SND_GetAliasWithOffset: could not find sound alias '%s' with offset %d", name, offset);
    return offset >= 0 && offset < list->count ? &list->head[offset] : list->head;
}

// jb_mp_s: 0x10266070
int32_t SND_GetAliasOffset(const snd_alias_t *alias)
{
    const snd_alias_list_t *list = Com_FindSoundAlias(alias->aliasName);
    if (list && alias >= list->head && alias < list->head + list->count)
        return (int32_t)(alias - list->head);
    return 0;
}

// The DLL keeps the alias list in place of the alias, and that has the name (0x103FE4B0).
static std::string s_savedNames[SND_MAX_CHANNELS][2];

// jb_mp_s: 0x103FE970
void DB_SaveSounds()
{
    for (int32_t i = 0; i < SND_MAX_CHANNELS; ++i)
    {
        snd_channel_info_t *chaninfo = &g_snd.chaninfo[i];
        if (chaninfo->alias0)
        {
            s_savedNames[i][0] = chaninfo->alias0->aliasName;
            chaninfo->aliasIndex0 = SND_GetAliasOffset(chaninfo->alias0);
        }
        if (chaninfo->alias1)
        {
            s_savedNames[i][1] = chaninfo->alias1->aliasName;
            chaninfo->aliasIndex1 = SND_GetAliasOffset(chaninfo->alias1);
        }
    }
}

static const snd_alias_t *FindSavedAlias(const std::string &name, int32_t offset)
{
    const snd_alias_list_t *list = Com_FindSoundAlias(name.c_str());
    if (!list || list->count < 1)
        return nullptr;
    return &list->head[offset < list->count ? offset : 0];
}

// jb_mp_s: 0x103FE920
void DB_LoadSounds()
{
    for (int32_t i = 0; i < SND_MAX_CHANNELS; ++i)
    {
        snd_channel_info_t *chaninfo = &g_snd.chaninfo[i];
        if (!chaninfo->alias0)
            continue;
        const snd_alias_t *alias0 = FindSavedAlias(s_savedNames[i][0], chaninfo->aliasIndex0);
        const snd_alias_t *alias1 = chaninfo->alias1 ? FindSavedAlias(s_savedNames[i][1], chaninfo->aliasIndex1) : nullptr;
        // SUQOS: DEVIATION - the DLL crashes when a playing sound's alias is gone
        if (!alias0 || (chaninfo->alias1 && !alias1))
        {
            SND_StopChannel(i);
            continue;
        }
        chaninfo->alias0 = alias0;
        chaninfo->alias1 = alias1;
    }
}

} // namespace qos
