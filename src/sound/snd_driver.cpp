// src/win32/snd_driver.cpp of the original: the channels on the voices. Where the DLL calls Miles there is a call of
// snd_voice.h, which keeps Miles' rules for levels, panning and lengths.

#include "snd_local.h"
#include "snd_decode.h"
#include "universal/snap_float.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace qos
{

// jb_mp_s: 0x113ED3AC. The voices of 2D and 3D sounds stay; a stream has one while it plays.
static SndVoice *s_voices[SND_MAX_CHANNELS];

static int32_t GetOutputRate()
{
    switch (sndDvars.khz.current.integer)
    {
    case 11:
        return 11025;
    case 44:
        return 44100;
    case 22:
        return 22050;
    default:
        SND_Printf(CON_CHANNEL_SOUND, "invalid value %i for snd_khz, using 22 khz instead\n", sndDvars.khz.current.integer);
        return 22050;
    }
}

// jb_mp_s: 0x102C7E50, 0x102C7BE0, 0x102C7D90, 0x102C6DF0
bool SND_InitDriver()
{
    const int32_t rate = GetOutputRate();
    const bool stereo = sndDvars.stereo.current.enabled;
    SND_Printf(CON_CHANNEL_SOUND, "Attempting %i kHz %i bit %d channels sound\n", rate / 1000, sndDvars.bits.current.integer, stereo ? 2 : 1);
    if (!SND_VoicesOpen(rate, stereo))
    {
        SND_PrintError("ERROR: Couldn't initialize digital driver: %s\n", "no sound device");
        SND_Printf(CON_CHANNEL_SOUND, "Miles sound system initialization failed\n");
        return false;
    }
    g_snd.playbackRate = rate;
    g_snd.timescale = 1.0f;
    for (int32_t i = 0; i < SND_FIRST_STREAM_CHANNEL; ++i)
    {
        s_voices[i] = SND_VoiceCreate();
        if (!s_voices[i])
            SND_Error("MILES sound sample allocation failed on channel %i\n", i + 1);
    }
    for (auto &band : g_snd.eq)
        for (SndEqBand &params : band)
            params = { SND_EQTYPE_LOWPASS, 1.0f, 20000.0f, 1.0f, false };
    return true;
}

// jb_mp_s: 0x102C5920
void SND_ShutdownDriver()
{
    for (SndVoice *&voice : s_voices)
    {
        SND_VoiceDestroy(voice);
        voice = nullptr;
    }
    SND_VoicesClose();
}

bool SND_IsStreamChannelOpen(int32_t channel)
{
    return s_voices[channel] != nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// Equalizer

// jb_mp_s: 0x102C5240
static void SetVoiceEq(SndVoice *voice, int32_t bus)
{
    SndEqBand bands[SND_EQ_BANDS];
    for (int32_t band = 0; band < SND_EQ_BANDS; ++band)
        bands[band] = g_snd.eq[band][bus];
    SND_VoiceSetEq(voice, bands);
}

// jb_mp_s: 0x102C5840
void SND_DriverPostUpdate()
{
    for (int32_t i = 0; i < SND_MAX_CHANNELS; ++i)
        if (!SND_IsChannelFree(i))
            SetVoiceEq(s_voices[i], g_snd.chaninfo[i].bus);
    SND_VoicesUpdate(g_snd.time);
}

// jb_mp_s: 0x102C4FD0. The DLL has one set for each bus; the index of the set is only checked by the commands.
void SND_SetEqParams(int32_t bus, int32_t, int32_t band, SND_EQTYPE type, float gain, float freq, float q)
{
    g_snd.eq[band][bus] = { type, gain, freq, q, true };
}

// Wii: SND_DisableEq
void SND_DisableEq(int32_t bus, int32_t, int32_t band)
{
    g_snd.eq[band][bus].enabled = false;
}

// jb_mp_s: 0x102C6D00
void SND_PrintEqParams()
{
    SND_Printf(CON_CHANNEL_SOUND, "Current EQ Settings\n---------------\n");
    for (int32_t bus = 0; bus < g_snd.busCount; ++bus)
    {
        SND_Printf(CON_CHANNEL_SOUND, "+ %s\n", g_snd.buses[bus].name);
        for (int32_t band = 0; band < SND_EQ_BANDS; ++band)
        {
            const SndEqBand &params = g_snd.eq[band][bus];
            if (params.enabled)
                SND_Printf(CON_CHANNEL_SOUND, "\t%i %s %f Hz %f dB %f q\n", band, snd_eqTypeStrings[params.type], params.freq, params.gain,
                    params.q);
        }
    }
}

// jb_mp_s: 0x102C58F0
// The level of the whole reverb is the wet level at the start of a change and does not follow it. So a level's first
// room is not heard until something else changes the room, a shell shock for example. The DLL does this.
void SND_SetRoomtype(int32_t roomtype)
{
    SND_VoicesSetRoom(roomtype, g_snd.effect->wetlevel);
}

void SND_SetChannelReverbLevel(int32_t channel, float wet)
{
    SND_VoiceSetReverbLevel(s_voices[channel], wet);
}

// ---------------------------------------------------------------------------------------------------------------------
// Channels

// jb_mp_s: 0x102C5BD0
void SND_Stop2DChannel(int32_t channel)
{
    SND_VoiceEnd(s_voices[channel]);
    SND_ResetChannelInfo(channel);
}

// jb_mp_s: 0x102C5B80
void SND_Stop3DChannel(int32_t channel)
{
    SND_VoiceEnd(s_voices[channel]);
    SND_ResetChannelInfo(channel);
}

// jb_mp_s: 0x102C5B00
void SND_StopStreamChannel(int32_t channel)
{
    SND_VoiceDestroy(s_voices[channel]);
    s_voices[channel] = nullptr;
    SND_ResetChannelInfo(channel);
}

// Wii: SND_Pause2DChannel, SND_Pause3DChannel, SND_PauseStreamChannel
void SND_PauseChannel(int32_t channel)
{
    SND_VoiceStop(s_voices[channel]);
}

void SND_ResumeChannel(int32_t channel)
{
    SND_VoiceResume(s_voices[channel]);
}

// Wii: SND_Get2DChannelLength, SND_Get3DChannelLength, SND_GetStreamChannelLength
int32_t SND_GetChannelLength(int32_t channel)
{
    int32_t total;
    if (SND_IsStreamChannel(channel))
        SND_VoiceGetMsPosition(s_voices[channel], &total, nullptr);
    else
        SND_VoiceGetMsPositionAtRate(s_voices[channel], &total, nullptr);
    return total;
}

int32_t SND_GetChannelPlaybackRate(int32_t channel)
{
    return SND_VoiceGetRate(s_voices[channel]);
}

// jb_mp_s: 0x102C4D50 (2D), 0x102C4D20 (3D), 0x102C4CE0 (streams)
void SND_SetChannelPlaybackRate(int32_t channel, int32_t rate)
{
    SND_VoiceSetRate(s_voices[channel], rate);
}

// jb_mp_s: 0x102C4EE0 (2D), 0x102C4DE0 (streams), 0x103FDCB0 (3D)
float SND_GetChannelVolume(int32_t channel)
{
    float left, right;
    SND_VoiceGetLevels(s_voices[channel], &left, &right);
    if (SND_Is3DChannel(channel) || (!SND_IsStreamChannel(channel) && g_snd.chaninfo[channel].srcChannelCount == 2))
        return left;
    return left + right;
}

static float GetListenerDistance(const float *org)
{
    const float *listener = g_snd.listeners[SND_GetListenerIndexNearestToOrigin(org)].origin;
    const float x = listener[0] - org[0], y = listener[1] - org[1], z = listener[2] - org[2];
    return sqrtf(x * x + y * y + z * z);
}

// jb_mp_s: 0x102C5C20
static void SetVoice3DPosition(SndVoice *voice, const float *org)
{
    const snd_listener &listener = g_snd.listeners[SND_GetListenerIndexNearestToOrigin(org)];
    float place[3];
    for (int32_t i = 0; i < 3; ++i)
        place[i] = listener.axis[i][0] * (org[0] - listener.origin[0]) + listener.axis[i][1] * (org[1] - listener.origin[1])
            + listener.axis[i][2] * (org[2] - listener.origin[2]);
    // The second axis points to the left.
    SND_VoiceSet3DPosition(voice, -place[1], place[2], place[0]);
}

void SND_Set3DPosition(int32_t channel, const float *org)
{
    SetVoice3DPosition(s_voices[channel], org);
}

static float LerpAliases(float from, float to, float lerp)
{
    return (1.0f - lerp) * from + to * lerp;
}

// The volume of a channel before the distance and the panning.
static float GetVolume(const snd_alias_t *alias, float basevolume)
{
    return SND_GetLerpedSlavePercentage(alias) * SND_CalculateFinalBusVolume(alias) * basevolume * g_snd.volume;
}

static bool WaitsToStart(int32_t startDelay, int32_t bus)
{
    return startDelay || (g_snd.paused && g_snd.buses[bus].pausable);
}

// jb_mp_s: 0x102C5410
static void UpdateStartDelay(int32_t channel, int32_t frametime)
{
    snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    if (!chaninfo->startDelay)
        return;
    chaninfo->startDelay = std::max(chaninfo->startDelay - frametime, 0);
    if (!chaninfo->startDelay)
        SND_VoiceResume(s_voices[channel]);
}

// Where a sound starts, in msec.
static int32_t GetStartMsec(SndStartAliasInfo *info, int32_t totalMsec)
{
    const int32_t msec = info->fraction == 0.0f ? info->timeshift : SnapFloatToInt((float)totalMsec * info->fraction);
    if (msec)
        info->startDelay = 0;
    return msec;
}

// jb_mp_s: 0x102C6A80
// A loaded 2D sound is always played at its own pitch: the DLL does not use the alias's pitch here.
int32_t SND_StartAlias2DSample(SndStartAliasInfo info, int32_t *pChannel)
{
    const snd_alias_t *alias = info.alias0;
    const int32_t bus = SND_GetAliasBus(alias);
    const int32_t channel = SND_FindFree2DChannel(&info, bus);
    if (pChannel)
        *pChannel = channel;
    if (channel < 0)
        return -1;
    SndVoice *voice = s_voices[channel];
    if (!SND_VoiceSetSound(voice, alias->soundFile->u.loadSnd))
    {
        // SUQOS: DEVIATION - Miles would say so in AIL_last_error, which the DLL does not ask here
        SND_PrintError("Couldn't play sound '%s' from alias '%s'\n", alias->soundFile->name, alias->aliasName);
        return SND_SetPlaybackIdNotPlayed(channel);
    }
    const int32_t channels = alias->soundFile->u.loadSnd->channels;
    SetVoiceEq(voice, bus);
    const float volume = GetVolume(alias, info.volume) * (channels == 1 ? 0.5f : 1.0f);
    SND_VoiceSetLevels(voice, volume, volume);
    SND_VoiceSetLooping(voice, SND_IsAliasLooping(alias));
    SND_VoiceSetReverbLevel(voice, SND_GetReverbLevel(alias));
    int32_t totalMsec;
    SND_VoiceGetMsPosition(voice, &totalMsec, nullptr);
    if (info.timeshift >= totalMsec)
    {
        SND_VoiceEnd(voice);
        return SND_SetPlaybackIdNotPlayed(channel);
    }
    const int32_t startMsec = GetStartMsec(&info, totalMsec);
    SND_VoiceSetMsPosition(voice, startMsec);
    if (!WaitsToStart(info.startDelay, bus))
        SND_VoiceResume(voice);
    totalMsec = SND_IsAliasLooping(alias) ? 0 : totalMsec + info.startDelay;
    SND_SetChannelInfo(channel, &info);
    SND_SetSoundFileChannelInfo(channel, channels, (int32_t)alias->soundFile->u.loadSnd->rate, totalMsec, startMsec);
    const int32_t playbackId = SND_AcquirePlaybackId(channel, totalMsec);
    if (playbackId != -1)
        SND_AddVoice(bus);
    return playbackId;
}

// jb_mp_s: 0x102C6580
int32_t SND_StartAlias3DSample(SndStartAliasInfo info, int32_t *pChannel)
{
    const snd_alias_t *alias = info.alias0;
    const int32_t bus = SND_GetAliasBus(alias);
    const int32_t channel = SND_FindFree3DChannel(&info, bus);
    if (pChannel)
        *pChannel = channel;
    if (channel < 0)
        return -1;
    const float distMin = LerpAliases(alias->distMin, info.alias1->distMin, info.lerp);
    const float distMax = LerpAliases(alias->distMax, info.alias1->distMax, info.lerp);
    const MssSound *sound = alias->soundFile->u.loadSnd;
    SndVoice *voice = s_voices[channel];
    if (!SND_VoiceSetSound(voice, sound))
    {
        SND_PrintError("Couldn't play sound '%s' from alias '%s'\n", alias->soundFile->name, alias->aliasName);
        return SND_SetPlaybackIdNotPlayed(channel);
    }
    SetVoiceEq(voice, bus);
    const float volume =
        GetVolume(alias, info.volume) * SND_Attenuate(alias->volumeFalloffCurve, GetListenerDistance(info.org), distMin, distMax);
    SND_VoiceSetLevels(voice, volume, volume);
    SND_VoiceSet3DDistance(voice, alias->distMax);
    const float timescale = SND_GetBusTimescale(bus);
    const int32_t rate = SnapFloatToInt((float)SND_VoiceGetRate(voice) * info.pitch * timescale);
    SND_VoiceSetRate(voice, rate);
    SetVoice3DPosition(voice, info.org);
    SND_VoiceSetLooping(voice, SND_IsAliasLooping(alias));
    SND_VoiceSetReverbLevel(voice, SND_GetReverbLevel(alias));
    int32_t totalMsec = rate > 0 ? SnapFloatToInt((float)((double)(1000 * (int64_t)sound->samples) * timescale / rate)) : 0;
    if (info.timeshift >= totalMsec)
    {
        SND_VoiceEnd(voice);
        return SND_SetPlaybackIdNotPlayed(channel);
    }
    const int32_t startMsec = GetStartMsec(&info, totalMsec);
    // SUQOS: DEVIATION - the DLL gives the place in bytes to a function that takes msec, so a sound that does not start
    // at its beginning starts too late or not at all. Only a restored saved game has such a 3D sound.
    int32_t ownMsec;
    SND_VoiceGetMsPosition(voice, &ownMsec, nullptr);
    SND_VoiceSetMsPosition(voice, SnapFloatToInt((float)((double)startMsec / totalMsec * ownMsec)));
    if (!WaitsToStart(info.startDelay, bus))
        SND_VoiceResume(voice);
    totalMsec = SND_IsAliasLooping(alias) ? 0 : totalMsec + info.startDelay;
    SND_SetChannelInfo(channel, &info);
    SND_SetSoundFileChannelInfo(channel, sound->channels, (int32_t)sound->rate, totalMsec, startMsec);
    const int32_t playbackId = SND_AcquirePlaybackId(channel, totalMsec);
    if (playbackId != -1)
        SND_AddVoice(bus);
    return playbackId;
}

static uint8_t *LoadLooseFile(const std::string &name, uint32_t *size)
{
    return g_sndHost.loadFile ? g_sndHost.loadFile(name.c_str(), size) : nullptr;
}

static std::string StripExtension(const std::string &name)
{
    const size_t dot = name.find_last_of("./\\");
    return dot != std::string::npos && name[dot] == '.' ? name.substr(0, dot) : name;
}

// The part of 0x102C6F20 that opens the stream: from its pack, else the file sound/<dir>/<name>, .wav or .mp3.
// SUQOS: DEVIATION - the whole file is read here; Miles read it in pieces while it played. The largest are 8 MB.
static SndVoice *OpenStream(const snd_alias_t *alias, const char *filename)
{
    const SoundPackEntry entry = SoundFile_GetPackEntry(*alias->soundFile, g_sndHost.getLanguage ? g_sndHost.getLanguage() : 0);
    if (!sndDvars.q3fs.current.enabled && entry.pack != SOUND_PACK_NONE && g_sndHost.getGameFolder)
    {
        if (uint8_t *file = SoundPack_Read(g_sndHost.getGameFolder(), entry))
        {
            // Without the encoder's silence at both ends. The places are bytes of the file.
            const bool hasLoop = SND_IsAliasLooping(alias) && entry.size > 1152 + 576;
            if (SndVoice *voice = SND_VoiceOpenStream(file, entry.size, hasLoop ? 576 : 0, hasLoop ? entry.size - 1152 : 0))
                return voice;
        }
    }
    uint32_t size = 0;
    uint8_t *file = LoadLooseFile(filename, &size);
    if (!file)
        file = LoadLooseFile(StripExtension(filename) + ".wav", &size);
    if (!file)
        file = LoadLooseFile(StripExtension(filename) + ".mp3", &size);
    return file ? SND_VoiceOpenStream(file, size, 0, 0) : nullptr;
}

// jb_mp_s: 0x102C5DA0
// The place and the distance of a 3D stream. pan is the right level's share, always half.
static float Update3DStream(SndVoice *voice, const snd_channel_info_t *chaninfo)
{
    const snd_listener &listener = g_snd.listeners[SND_GetListenerIndexNearestToOrigin(chaninfo->org)];
    float delta[3];
    for (int32_t i = 0; i < 3; ++i)
        delta[i] = chaninfo->org[i] - listener.origin[i];
    float place[3];
    for (int32_t i = 0; i < 3; ++i)
        place[i] = listener.axis[i][0] * delta[0] + listener.axis[i][1] * delta[1] + listener.axis[i][2] * delta[2];
    float distance = sqrtf(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);
    if ((uint32_t)chaninfo->sndEnt < 1024 && g_sndHost.getEntityType && g_sndHost.getEntityType(chaninfo->sndEnt) == ET_ZONE_EMITTER)
    {
        // The direction stays that of the entity, the distance is that of the nearest place.
        const float ownDistance = distance;
        const SndZoneEmitter *emitter = SND_GetZoneEmitter(chaninfo->sndEnt);
        for (int32_t i = 0; i < emitter->pointCount; ++i)
        {
            float point[3];
            SND_GetZoneEmitterPoint(emitter, i, point);
            const float x = point[0] - listener.origin[0], y = point[1] - listener.origin[1], z = point[2] - listener.origin[2];
            distance = std::min(distance, sqrtf(x * x + y * y + z * z));
        }
        if (ownDistance > 0.0f)
            for (float &axis : place)
                axis *= distance / ownDistance;
    }
    SND_VoiceSet3DPosition(voice, -place[1], place[2], place[0]);
    const snd_alias_t *alias0 = chaninfo->alias0;
    const snd_alias_t *alias1 = chaninfo->alias1;
    return SND_Attenuate(alias0->volumeFalloffCurve, distance, LerpAliases(alias0->distMin, alias1->distMin, chaninfo->lerp),
        LerpAliases(alias0->distMax, alias1->distMax, chaninfo->lerp));
}

// jb_mp_s: 0x102C6F20
int32_t SND_StartAliasStreamOnChannel(SndStartAliasInfo info, int32_t channel)
{
    const snd_alias_t *alias = info.alias0;
    char name[128];
    SND_GetAliasFileName(alias, name, sizeof(name));
    if (!alias->soundFile->exists)
    {
        SND_DPrintf(CON_CHANNEL_SOUND, "Tried to play streamed sound '%s' from alias '%s', but it was not found at load time.\n", name,
            alias->aliasName);
        return SND_SetPlaybackIdNotPlayed(channel);
    }
    SND_VoiceDestroy(s_voices[channel]);
    char filename[256];
    snprintf(filename, sizeof(filename), "sound/%s", name);
    SndVoice *voice = s_voices[channel] = OpenStream(alias, filename);
    if (!voice)
    {
        SND_PrintError("Couldn't play stream '%s' from alias '%s' - %s\n", filename, alias->aliasName, "not found or not playable");
        return SND_SetPlaybackIdNotPlayed(channel);
    }
    const int32_t bus = SND_GetAliasBus(alias);
    const int32_t channels = (int32_t)SND_VoiceGetChannels(voice);
    SetVoiceEq(voice, bus);
    const int32_t baserate = SND_VoiceGetRate(voice);
    SND_VoiceSetRate(voice, SnapFloatToInt(info.pitch * (float)baserate * SND_GetBusTimescale(bus)));
    const float volume = GetVolume(alias, info.volume) * (channels == 1 ? 0.5f : 1.0f);
    SND_VoiceSetLevels(voice, volume, volume);
    SND_VoiceSetLooping(voice, SND_IsAliasLooping(alias));
    SND_VoiceSetReverbLevel(voice, SND_GetReverbLevel(alias));
    int32_t totalMsec;
    SND_VoiceGetMsPosition(voice, &totalMsec, nullptr);
    // SUQOS: DEVIATION - the DLL tests the length only after this, so its message for empty files never comes
    if (!totalMsec)
        SND_PrintError("ERROR: Sound file '%s' is zero length, invalid\n", filename);
    if (info.timeshift >= totalMsec)
        return SND_SetPlaybackIdNotPlayed(channel);
    const int32_t startMsec = GetStartMsec(&info, totalMsec);
    SND_VoiceSetMsPosition(voice, startMsec);
    if (!WaitsToStart(info.startDelay, bus))
        SND_VoiceResume(voice);
    totalMsec = SND_IsAliasLooping(alias) ? 0 : totalMsec + info.startDelay;
    snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    std::copy_n(info.org, 3, chaninfo->org);
    SND_SetChannelInfo(channel, &info);
    SND_SetSoundFileChannelInfo(channel, channels, baserate, totalMsec, startMsec);
    if (SND_IsAliasSpatialized(alias))
    {
        SND_VoiceSet3DDistance(voice, alias->distMax);
        const float volume3D = GetVolume(alias, info.volume * Update3DStream(voice, chaninfo));
        SND_VoiceSetLevels(voice, volume3D * 0.5f, volume3D * 0.5f);
    }
    const int32_t playbackId = SND_AcquirePlaybackId(channel, totalMsec);
    if (playbackId != -1)
        SND_AddVoice(bus);
    return playbackId;
}

// ---------------------------------------------------------------------------------------------------------------------
// The frame

// jb_mp_s: 0x102C7AF0
void SND_Update2DChannel(int32_t channel, int32_t frametime)
{
    const snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    if (chaninfo->paused)
        return;
    const snd_alias_t *alias = chaninfo->alias0;
    const float basevolume = chaninfo->basevolume; // before the fade of this frame
    if (!chaninfo->startDelay && SND_VoiceIsDone(s_voices[channel]))
    {
        SND_StopChannelAndPlayChainAlias(channel);
        return;
    }
    if (!SND_UpdateGoalVolume(channel, frametime))
        return;
    if (alias->chainAliasName && chaninfo->startTime + chaninfo->totalMsec - g_snd.time <= 0)
    {
        SND_StopChannelAndPlayChainAlias(channel);
        return;
    }
    const float volume = GetVolume(alias, basevolume);
    const float share = chaninfo->srcChannelCount == 2 ? 1.0f : 0.5f;
    SND_VoiceSetLevels(s_voices[channel], volume * share, volume * share);
    UpdateStartDelay(channel, frametime);
}

// jb_mp_s: 0x102C7820
void SND_Update3DChannel(int32_t channel, int32_t frametime)
{
    const snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    if (chaninfo->paused)
        return;
    const snd_alias_t *alias0 = chaninfo->alias0;
    const snd_alias_t *alias1 = chaninfo->alias1;
    const float basevolume = chaninfo->basevolume;
    if (!chaninfo->startDelay && SND_VoiceIsDone(s_voices[channel]))
    {
        SND_StopChannelAndPlayChainAlias(channel);
        return;
    }
    if (!SND_UpdateGoalVolume(channel, frametime))
        return;
    if (alias0->chainAliasName && chaninfo->startTime + chaninfo->totalMsec - g_snd.time <= 0)
    {
        SND_StopChannelAndPlayChainAlias(channel);
        return;
    }
    float org[3];
    SND_GetCurrent3DPosition(chaninfo->sndEnt, chaninfo->offset, org);
    SetVoice3DPosition(s_voices[channel], org);
    const float attenuation = SND_Attenuate(alias0->volumeFalloffCurve, GetListenerDistance(org),
        LerpAliases(alias0->distMin, alias1->distMin, chaninfo->lerp), LerpAliases(alias0->distMax, alias1->distMax, chaninfo->lerp));
    const float volume = GetVolume(alias0, attenuation * basevolume);
    SND_VoiceSetLevels(s_voices[channel], volume, volume);
    UpdateStartDelay(channel, frametime);
}

// jb_mp_s: 0x102C7690
// The chain alias of a stream starts when the stream is over, not by its length.
void SND_UpdateStreamChannel(int32_t channel, int32_t frametime)
{
    snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    if (chaninfo->paused)
        return;
    if (!chaninfo->startDelay && SND_VoiceIsDone(s_voices[channel]))
    {
        SND_StopChannelAndPlayChainAlias(channel);
        return;
    }
    if (!SND_UpdateGoalVolume(channel, frametime))
        return;
    const snd_alias_t *alias = chaninfo->alias0;
    float volume = chaninfo->basevolume;
    if (SND_IsAliasSpatialized(alias))
    {
        SND_GetCurrent3DPosition(chaninfo->sndEnt, chaninfo->offset, chaninfo->org);
        volume *= Update3DStream(s_voices[channel], chaninfo);
    }
    volume = GetVolume(alias, volume) * 0.5f;
    SND_VoiceSetLevels(s_voices[channel], volume, volume);
    UpdateStartDelay(channel, frametime);
}

// ---------------------------------------------------------------------------------------------------------------------
// Saved games

static float GetFractionPlayed(int32_t channel)
{
    int32_t total, current;
    SND_VoiceGetMsPosition(s_voices[channel], &total, &current);
    return total ? (float)current / (float)total : 0.0f;
}

// Miles' volume is not on the scale of the levels it is given back as: a restored sound starts louder than it was,
// until its first update. The DLL does this.
static void GetSavedVolume(int32_t channel, float *volume, float *pan)
{
    SND_VoiceGetVolumePan(s_voices[channel], volume, pan);
    *volume = g_snd.volume == 0.0f ? g_snd.chaninfo[channel].basevolume : *volume / g_snd.volume;
}

// jb_mp_s: 0x102C4BD0
void SND_Get2DChannelSaveInfo(int32_t channel, snd_save_2D_sample_t *info)
{
    info->fraction = GetFractionPlayed(channel);
    info->pitch = g_snd.chaninfo[channel].pitch;
    GetSavedVolume(channel, &info->volume, &info->pan);
}

// jb_mp_s: 0x102C4B20
// The place is in the listener's space, but it is taken as one of the world. The saved offset puts it right.
void SND_Get3DChannelSaveInfo(int32_t channel, snd_save_3D_sample_t *info)
{
    float pan;
    info->fraction = GetFractionPlayed(channel);
    info->pitch = g_snd.chaninfo[channel].pitch;
    GetSavedVolume(channel, &info->volume, &pan);
    SND_VoiceGet3DPosition(s_voices[channel], &info->org[0], &info->org[1], &info->org[2]);
}

// jb_mp_s: 0x102C54E0
void SND_GetStreamChannelSaveInfo(int32_t channel, snd_save_stream_t *info)
{
    const snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    info->fraction = GetFractionPlayed(channel);
    info->rate = SnapFloatToInt((float)SND_VoiceGetRate(s_voices[channel]) / SND_GetBusTimescale(SND_GetAliasBus(chaninfo->alias0)));
    info->basevolume = chaninfo->basevolume;
    GetSavedVolume(channel, &info->volume, &info->pan);
    std::copy_n(chaninfo->org, 3, info->org);
}

// jb_mp_s: 0x102C5620
void SND_Set2DChannelFromSaveInfo(int32_t channel, const snd_save_2D_sample_t *info)
{
    const float volume = info->volume * g_snd.volume;
    if (g_snd.chaninfo[channel].srcChannelCount == 2)
        SND_VoiceSetLevels(s_voices[channel], volume, volume);
    else
        SND_VoiceSetLevels(s_voices[channel], (1.0f - info->pan) * volume, volume * info->pan);
}

// jb_mp_s: 0x102C5450, and the rate at 0x10401300
void SND_SetStreamChannelFromSaveInfo(int32_t channel, const snd_save_stream_t *info)
{
    const float volume = info->volume * g_snd.volume;
    SND_VoiceSetLevels(s_voices[channel], (1.0f - info->pan) * volume, volume * info->pan);
    const snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    SND_VoiceSetRate(s_voices[channel],
        SnapFloatToInt(chaninfo->pitch * (float)info->rate * SND_GetBusTimescale(SND_GetAliasBus(chaninfo->alias0))));
}

} // namespace qos
