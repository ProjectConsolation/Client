// src/snd.cpp of the original: saved games. The multiplayer client has the code but nothing that calls it.

#include "snd_local.h"

#include <algorithm>
#include <cstring>

namespace qos
{

void SndArchive::WriteString(const char *string)
{
    WriteData(string, (int32_t)strlen(string) + 1);
}

void SndArchive::ReadString(char *string, int32_t size)
{
    for (int32_t i = 0;; ++i)
    {
        char c;
        ReadData(&c, 1);
        if (i < size)
            string[i] = c;
        else if (c)
            SND_Error("Trying to read corrupted file");
        if (!c)
            return;
    }
}

template <typename T>
static void Write(SndArchive *archive, const T &value)
{
    archive->WriteData(&value, sizeof(value));
}

template <typename T>
static T Read(SndArchive *archive)
{
    T value;
    archive->ReadData(&value, sizeof(value));
    return value;
}

// jb_mp_s: 0x10403480
static void WriteAlias(SndArchive *archive, const snd_alias_t *alias)
{
    archive->WriteString(alias->aliasName);
    Write(archive, (uint16_t)SND_GetAliasOffset(alias));
}

// jb_mp_s: 0x103FFE70
static const snd_alias_t *ReadAlias(SndArchive *archive)
{
    char name[256];
    archive->ReadString(name, sizeof(name));
    if (!*name)
        return nullptr;
    return SND_GetAliasWithOffset(name, Read<uint16_t>(archive));
}

// jb_mp_s: 0x104034D0
static void SND_SaveChanInfo(const snd_channel_info_t *chaninfo, SndArchive *archive)
{
    Write(archive, (uint16_t)chaninfo->sndEnt);
    Write(archive, (uint8_t)chaninfo->bus);
    for (const bool master : chaninfo->master)
        Write(archive, (uint8_t)master);
    Write(archive, chaninfo->startDelay);
    Write(archive, chaninfo->startTime);
    Write(archive, chaninfo->basevolume);
    Write(archive, chaninfo->goalvolume);
    Write(archive, chaninfo->goalrate);
    Write(archive, chaninfo->lerp);
    Write(archive, chaninfo->offset);
}

// jb_mp_s: 0x10400530
static void SND_RestoreChanInfo(snd_channel_info_t *chaninfo, SndArchive *archive)
{
    *chaninfo = {};
    chaninfo->sndEnt = Read<uint16_t>(archive);
    chaninfo->bus = Read<uint8_t>(archive);
    for (bool &master : chaninfo->master)
        master = Read<uint8_t>(archive) != 0;
    chaninfo->startDelay = Read<int32_t>(archive);
    chaninfo->startTime = Read<int32_t>(archive);
    chaninfo->basevolume = Read<float>(archive);
    chaninfo->goalvolume = Read<float>(archive);
    chaninfo->goalrate = Read<float>(archive);
    chaninfo->lerp = Read<float>(archive);
    archive->ReadData(chaninfo->offset, sizeof(chaninfo->offset));
}

static bool IsSaved(int32_t channel)
{
    return !SND_IsChannelFree(channel) && g_snd.chaninfo[channel].system == SND_SYSTEM_CGAME;
}

template <typename T>
static void SaveChannel(int32_t channel, const T &info, SndArchive *archive)
{
    const snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    WriteAlias(archive, chaninfo->alias0);
    WriteAlias(archive, chaninfo->alias1);
    SND_SaveChanInfo(chaninfo, archive);
    Write(archive, info);
}

// jb_mp_s: 0x10403D10
static void SND_SaveStreamChannel(int32_t channel, SndArchive *archive)
{
    const bool isMusic = channel < SND_FIRST_FREE_STREAM_CHANNEL;
    if (!IsSaved(channel) || (!isMusic && !SND_GetChannelLength(channel)))
    {
        // The two music tracks have a place of their own.
        // SUQOS: DEVIATION - the DLL writes nothing for a track the menus play, and could not read its file again
        if (isMusic)
            archive->WriteString("");
        return;
    }
    snd_save_stream_t info;
    SND_GetStreamChannelSaveInfo(channel, &info);
    SaveChannel(channel, info, archive);
}

// jb_mp_s: 0x10403F80
void SND_Save(SndArchive *archive)
{
    for (int32_t i = 1; i < SND_BUSVOLPRIO_COUNT; ++i)
        Write(archive, g_snd.busVolumes[i]);
    for (int32_t i = SND_ENVEFFECTSPRIO_LEVEL; i < SND_ENVEFFECTSPRIO_COUNT; ++i)
        Write(archive, g_snd.envEffects[i]);
    int32_t emitterCount = 0;
    while (emitterCount < SND_MAX_ZONE_EMITTERS && *g_snd.zoneEmitters[emitterCount].targetname)
        ++emitterCount;
    Write(archive, emitterCount);
    for (int32_t i = 0; i < emitterCount; ++i)
        Write(archive, g_snd.zoneEmitters[i]);
    for (const auto &band : g_snd.eq)
        archive->WriteData(band, (int32_t)sizeof(SndEqBand) * g_snd.busCount);

    if (g_snd.initialized)
    {
        // jb_mp_s: 0x10403ED0
        for (int32_t i = SND_FIRST_3D_CHANNEL; i < SND_FIRST_STREAM_CHANNEL; ++i)
        {
            if (!IsSaved(i) || !SND_GetChannelLength(i) || !SND_GetChannelPlaybackRate(i))
                continue;
            snd_save_3D_sample_t info;
            SND_Get3DChannelSaveInfo(i, &info);
            SaveChannel(i, info, archive);
        }
    }
    archive->WriteString("");
    if (g_snd.initialized)
    {
        // jb_mp_s: 0x10403E20
        for (int32_t i = 0; i < SND_MAX_2D_CHANNELS; ++i)
        {
            if (!IsSaved(i) || !SND_GetChannelLength(i) || !SND_GetChannelPlaybackRate(i))
                continue;
            snd_save_2D_sample_t info;
            SND_Get2DChannelSaveInfo(i, &info);
            SaveChannel(i, info, archive);
        }
    }
    archive->WriteString("");
    if (g_snd.initialized)
        for (int32_t i = SND_FIRST_STREAM_CHANNEL; i < SND_MAX_CHANNELS; ++i)
            SND_SaveStreamChannel(i, archive);
    archive->WriteString("");
}

static bool IsStreamed(const snd_alias_t *alias)
{
    return SND_GetAliasType(alias) == SAT_STREAMED || SND_GetAliasType(alias) == SAT_PRIMED;
}

// The sound files may have changed since the game was saved.
static bool CanRestoreSample(const snd_alias_t *alias0, const snd_alias_t *alias1)
{
    return alias1 && SND_GetAliasType(alias0) == SAT_LOADED && SND_GetAliasType(alias1) == SAT_LOADED && alias0->soundFile->u.loadSnd
        && alias0->soundFile->u.loadSnd == alias1->soundFile->u.loadSnd && SND_ValidateSoundAliasBlend(alias0, alias1, false);
}

static SndStartAliasInfo GetStartInfo(const snd_alias_t *alias0, const snd_alias_t *alias1, const snd_channel_info_t &chaninfo, float fraction)
{
    SndStartAliasInfo info{};
    info.alias0 = alias0;
    info.alias1 = alias1;
    info.lerp = chaninfo.lerp;
    info.sndEnt = chaninfo.sndEnt;
    info.volume = chaninfo.basevolume;
    info.goalvolume = chaninfo.goalvolume;
    info.goalrate = chaninfo.goalrate;
    info.pitch = 1.0f;
    info.fraction = fraction;
    info.startDelay = chaninfo.startDelay;
    info.system = SND_SYSTEM_CGAME;
    return info;
}

static void RestoreOffset(int32_t channel, const snd_channel_info_t &chaninfo)
{
    std::copy(std::begin(chaninfo.offset), std::end(chaninfo.offset), g_snd.chaninfo[channel].offset);
}

// jb_mp_s: 0x10401740. False: there are no more.
static bool SND_Restore3DChannel(SndArchive *archive)
{
    const snd_alias_t *alias0 = ReadAlias(archive);
    if (!alias0)
        return false;
    const snd_alias_t *alias1 = ReadAlias(archive);
    snd_channel_info_t chaninfo;
    SND_RestoreChanInfo(&chaninfo, archive);
    const snd_save_3D_sample_t saved = Read<snd_save_3D_sample_t>(archive);
    if (!CanRestoreSample(alias0, alias1) || !sndDvars.enable3D.current.enabled)
        return true;
    SndStartAliasInfo info = GetStartInfo(alias0, alias1, chaninfo, saved.fraction);
    std::copy(std::begin(saved.org), std::end(saved.org), info.org);
    std::copy(std::begin(chaninfo.master), std::end(chaninfo.master), info.master);
    info.pitch = saved.pitch;
    int32_t channel;
    SND_StartAlias3DSample(info, &channel);
    if (channel >= 0)
        RestoreOffset(channel, chaninfo);
    return true;
}

// jb_mp_s: 0x10401390
static bool SND_Restore2DChannel(SndArchive *archive)
{
    const snd_alias_t *alias0 = ReadAlias(archive);
    if (!alias0)
        return false;
    const snd_alias_t *alias1 = ReadAlias(archive);
    snd_channel_info_t chaninfo;
    SND_RestoreChanInfo(&chaninfo, archive);
    const snd_save_2D_sample_t saved = Read<snd_save_2D_sample_t>(archive);
    if (!CanRestoreSample(alias0, alias1) || !sndDvars.enable2D.current.enabled)
        return true;
    SndStartAliasInfo info = GetStartInfo(alias0, alias1, chaninfo, saved.fraction);
    std::copy(std::begin(chaninfo.master), std::end(chaninfo.master), info.master);
    info.pitch = saved.pitch;
    int32_t channel;
    SND_StartAlias2DSample(info, &channel);
    if (channel >= 0)
    {
        SND_Set2DChannelFromSaveInfo(channel, &saved);
        RestoreOffset(channel, chaninfo);
    }
    return true;
}

// jb_mp_s: 0x10400F40. channel -1: any but the music tracks.
static bool SND_RestoreStreamChannel(int32_t channel, SndArchive *archive)
{
    const snd_alias_t *alias0 = ReadAlias(archive);
    if (!alias0)
        return false;
    const snd_alias_t *alias1 = ReadAlias(archive);
    snd_channel_info_t chaninfo;
    SND_RestoreChanInfo(&chaninfo, archive);
    const snd_save_stream_t saved = Read<snd_save_stream_t>(archive);
    if (!alias1 || !IsStreamed(alias0) || !IsStreamed(alias1) || !SND_ValidateSoundAliasBlend(alias0, alias1, false))
        return true;
    SndStartAliasInfo info = GetStartInfo(alias0, alias1, chaninfo, saved.fraction);
    std::copy(std::begin(saved.org), std::end(saved.org), info.org);
    info.volume = saved.basevolume;
    if (channel < 0)
    {
        // Without its groups: a restored master stream turns no slaves down. The DLL does this.
        SND_StartAliasStream(&info, &channel);
    }
    else
    {
        if (!sndDvars.enableStream.current.enabled)
            return true;
        std::copy(std::begin(chaninfo.master), std::end(chaninfo.master), info.master);
        SND_StartAliasStreamOnChannel(info, channel);
    }
    if (channel >= 0 && !SND_IsChannelFree(channel))
    {
        SND_SetStreamChannelFromSaveInfo(channel, &saved);
        RestoreOffset(channel, chaninfo);
    }
    return true;
}

// jb_mp_s: 0x104028A0
void SND_Restore(SndArchive *archive)
{
    if (!g_snd.initialized)
        return;
    for (int32_t i = 1; i < SND_BUSVOLPRIO_COUNT; ++i)
        archive->ReadData(g_snd.busVolumes[i], sizeof(g_snd.busVolumes[i]));
    for (int32_t i = SND_ENVEFFECTSPRIO_LEVEL; i < SND_ENVEFFECTSPRIO_COUNT; ++i)
        archive->ReadData(&g_snd.envEffects[i], sizeof(g_snd.envEffects[i]));
    const int32_t emitterCount = Read<int32_t>(archive);
    if (emitterCount < 0 || emitterCount > SND_MAX_ZONE_EMITTERS)
        SND_Error("Trying to read corrupted file");
    for (int32_t i = 0; i < emitterCount; ++i)
        archive->ReadData(&g_snd.zoneEmitters[i], sizeof(g_snd.zoneEmitters[i]));
    for (auto &band : g_snd.eq)
        archive->ReadData(band, (int32_t)sizeof(SndEqBand) * g_snd.busCount);

    for (int32_t i = 0; i < SND_ENVEFFECTSPRIO_COUNT; ++i)
        if (g_snd.envEffects[i].active)
            g_snd.effect = &g_snd.envEffects[i];
    SND_SetRoomtype(g_snd.effect->roomtype);
    while (SND_Restore3DChannel(archive))
        ;
    while (SND_Restore2DChannel(archive))
        ;
    for (int32_t i = 0; i < SND_MUSIC_TRACK_COUNT; ++i)
        SND_RestoreStreamChannel(SND_FIRST_STREAM_CHANNEL + i, archive);
    while (SND_RestoreStreamChannel(-1, archive))
        ;
}

} // namespace qos
