// src/snd.cpp of the original

#include "snd_local.h"
#include "universal/snap_float.h"

#include <algorithm>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace qos
{

SndGlobals g_snd;
SndHost g_sndHost;
SndDvars sndDvars;

struct SndFXSound
{
    const snd_alias_t *alias;
    int32_t sndEnt;
    float org[3];
};
static SndFXSound s_fxSounds[SND_MAX_FX_SOUNDS];
static int32_t s_fxSoundCount;

struct SndPhysicsSound
{
    const snd_alias_list_t *list;
    float org[3];
};
static SndPhysicsSound s_physicsSounds[SND_MAX_PHYSICS_SOUNDS];
static int32_t s_physicsSoundCount;
static std::mutex s_physicsLock;

void SND_SetHost(const SndHost &host)
{
    g_sndHost = host;
}

static void Print(void (*print)(int32_t, const char *), int32_t channel, const char *fmt, va_list args)
{
    if (!print)
        return;
    char text[4096];
    vsnprintf(text, sizeof(text), fmt, args);
    print(channel, text);
}

void SND_Printf(int32_t channel, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Print(g_sndHost.print, channel, fmt, args);
    va_end(args);
}

void SND_DPrintf(int32_t channel, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Print(g_sndHost.printDeveloper, channel, fmt, args);
    va_end(args);
}

void SND_PrintWarning(int32_t channel, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Print(g_sndHost.printWarning ? g_sndHost.printWarning : g_sndHost.print, channel, fmt, args);
    va_end(args);
}

void SND_PrintError(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Print(g_sndHost.printError ? g_sndHost.printError : g_sndHost.print, CON_CHANNEL_SOUND, fmt, args);
    va_end(args);
}

void SND_Error(const char *fmt, ...)
{
    char text[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    if (g_sndHost.error)
        g_sndHost.error(text);
    fprintf(stderr, "%s", text);
    abort();
}

bool SND_NamesEqual(const char *a, const char *b)
{
    return !_stricmp(a, b);
}

float SND_Random()
{
    return (float)rand() / 32768.0f;
}

const char *SND_GetAliasFileName(const snd_alias_t *alias, char *name, int32_t size)
{
    snprintf(name, (size_t)size, "%s\\%s", alias->soundFile->dir, alias->soundFile->name);
    return name;
}

static int32_t GetMilliseconds()
{
    return g_sndHost.milliseconds ? g_sndHost.milliseconds() : 0;
}

static bool IsClientActive()
{
    return !g_sndHost.isClientActive || g_sndHost.isClientActive();
}

static float Lerp(float from, float to, float fraction)
{
    return (1.0f - fraction) * from + to * fraction;
}

static float DistanceSquared(const float *a, const float *b)
{
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}

// ---------------------------------------------------------------------------------------------------------------------
// Channels

bool SND_Is3DChannel(int32_t channel)
{
    return channel >= SND_FIRST_3D_CHANNEL && channel < SND_FIRST_STREAM_CHANNEL;
}

bool SND_IsStreamChannel(int32_t channel)
{
    return channel >= SND_FIRST_STREAM_CHANNEL;
}

// Wii: SND_Is2DChannelFree, SND_Is3DChannelFree, SND_IsStreamChannelFree. jb_mp_s: 0x102C5010, inlined for the rest
bool SND_IsChannelFree(int32_t channel)
{
    if (SND_IsStreamChannel(channel) && !SND_IsStreamChannelOpen(channel))
        return true;
    const snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    return !chaninfo->paused && !chaninfo->startDelay && !chaninfo->alias0;
}

// jb_mp_s: 0x103FC820
void SND_StopChannel(int32_t channel)
{
    if (SND_IsStreamChannel(channel))
        SND_StopStreamChannel(channel);
    else if (SND_Is3DChannel(channel))
        SND_Stop3DChannel(channel);
    else
        SND_Stop2DChannel(channel);
}

// Wii: SND_ResetChannelInfo. jb_mp_s: inlined in 0x102C5B00, 0x102C5B80, 0x102C5BD0
void SND_ResetChannelInfo(int32_t channel)
{
    snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    chaninfo->paused = false;
    chaninfo->startDelay = 0;
    chaninfo->isLoaded = false;
    chaninfo->alias0 = nullptr;
    --g_snd.buses[chaninfo->bus].voiceCount;
}

// Wii: SND_AddVoice
void SND_AddVoice(int32_t bus)
{
    ++g_snd.buses[bus].voiceCount;
}

// The orientation of the world for what is not an entity.
static void GetEntityOrientation(int32_t sndEnt, float *origin, float (*axis)[3])
{
    // SUQOS: DEVIATION - the DLL takes entity 0xFFFF from behind its table; only sounds that are not in 3D have it
    if (g_sndHost.getEntityOrientation && sndEnt != SND_NO_ENTITY)
    {
        g_sndHost.getEntityOrientation(sndEnt, origin, axis);
        return;
    }
    for (int32_t i = 0; i < 3; ++i)
    {
        origin[i] = 0.0f;
        for (int32_t k = 0; k < 3; ++k)
            axis[i][k] = i == k ? 1.0f : 0.0f;
    }
}

static bool IsBusPaused(int32_t bus)
{
    return g_snd.paused && g_snd.buses[bus].pausable;
}

// jb_mp_s: 0x103FCBC0
void SND_SetChannelInfo(int32_t channel, const SndStartAliasInfo *info)
{
    snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    if (info->sndEnt == SND_NO_ENTITY || !SND_IsAliasSpatialized(info->alias0))
    {
        chaninfo->offset[0] = chaninfo->offset[1] = chaninfo->offset[2] = 0.0f;
    }
    else
    {
        float origin[3], axis[3][3];
        GetEntityOrientation(info->sndEnt, origin, axis);
        for (int32_t i = 0; i < 3; ++i)
            chaninfo->offset[i] = axis[i][0] * (info->org[0] - origin[0]) + axis[i][1] * (info->org[1] - origin[1])
                + axis[i][2] * (info->org[2] - origin[2]);
    }
    chaninfo->sndEnt = info->sndEnt;
    chaninfo->bus = SND_GetAliasBus(info->alias0);
    chaninfo->basevolume = info->volume;
    chaninfo->goalvolume = info->goalvolume;
    chaninfo->goalrate = info->goalrate;
    chaninfo->pitch = info->pitch;
    chaninfo->alias0 = info->alias0;
    chaninfo->alias1 = info->alias1;
    chaninfo->lerp = info->lerp;
    chaninfo->startDelay = info->startDelay;
    chaninfo->looptime = g_snd.looptime;
    chaninfo->paused = IsBusPaused(chaninfo->bus);
    chaninfo->system = info->system;
    chaninfo->startTime = g_snd.time + chaninfo->startDelay;
    std::copy(std::begin(info->master), std::end(info->master), chaninfo->master);
    std::fill(std::begin(chaninfo->lengthNotifyFunction), std::end(chaninfo->lengthNotifyFunction), nullptr);
    std::fill(std::begin(chaninfo->lengthNotifyData), std::end(chaninfo->lengthNotifyData), nullptr);
}

// jb_mp_s: 0x103FA880
void SND_SetSoundFileChannelInfo(int32_t channel, int32_t srcChannelCount, int32_t baserate, int32_t totalMsec, int32_t startMsec)
{
    snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    chaninfo->isLoaded = true;
    chaninfo->srcChannelCount = srcChannelCount;
    chaninfo->baserate = baserate;
    chaninfo->endtime = totalMsec + g_snd.time - startMsec;
}

// jb_mp_s: 0x103FAB10
int32_t SND_AcquirePlaybackId(int32_t channel, int32_t totalMsec)
{
    snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    if (SND_IsAliasLooping(chaninfo->alias0))
    {
        chaninfo->totalMsec = 0;
        chaninfo->playbackId = 0;
    }
    else
    {
        chaninfo->totalMsec = totalMsec;
        chaninfo->playbackId = g_snd.playbackIdNum;
        g_snd.playbackIdNum = g_snd.playbackIdNum == INT_MAX ? 1 : g_snd.playbackIdNum + 1;
    }
    return chaninfo->playbackId;
}

// Wii: SND_SetPlaybackIdNotPlayed
int32_t SND_SetPlaybackIdNotPlayed(int32_t channel)
{
    g_snd.chaninfo[channel].playbackId = -1;
    return -1;
}

static const snd_channel_info_t *FindPlayback(int32_t playbackId)
{
    for (const snd_channel_info_t &chaninfo : g_snd.chaninfo)
        if (chaninfo.playbackId == playbackId)
            return &chaninfo;
    return nullptr;
}

// jb_mp_s: 0x103FAA30
bool SND_GetKnownLength(int32_t playbackId, int32_t *msec)
{
    *msec = 0;
    if (playbackId == -1 || !playbackId)
        return true;
    const snd_channel_info_t *chaninfo = FindPlayback(playbackId);
    if (!chaninfo || chaninfo->totalMsec < 0)
        return false;
    *msec = chaninfo->totalMsec;
    return true;
}

// jb_mp_s: 0x103FAA80
bool SND_AddLengthNotify(int32_t playbackId, void *data, SndLengthNotify notify)
{
    if (playbackId == -1 || !playbackId)
    {
        notify(0, data);
        return true;
    }
    snd_channel_info_t *chaninfo = const_cast<snd_channel_info_t *>(FindPlayback(playbackId));
    if (!chaninfo)
        return false;
    if (chaninfo->totalMsec >= 0)
    {
        notify(chaninfo->totalMsec, data);
        return true;
    }
    for (int32_t i = 0; i < SND_MAX_LENGTH_NOTIFIES; ++i)
    {
        if (chaninfo->lengthNotifyFunction[i])
            continue;
        chaninfo->lengthNotifyFunction[i] = notify;
        chaninfo->lengthNotifyData[i] = data;
        break;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Places

// jb_mp_s: 0x103FCE20
void SND_GetCurrent3DPosition(int32_t sndEnt, const float *offset, float *org)
{
    float origin[3], axis[3][3];
    GetEntityOrientation(sndEnt, origin, axis);
    float place[3];
    for (int32_t i = 0; i < 3; ++i)
        place[i] = origin[i] + axis[0][i] * offset[0] + axis[1][i] * offset[1] + axis[2][i] * offset[2];
    std::copy_n(place, 3, org);
}

// jb_mp_s: 0x103FD0F0
SndZoneEmitter *SND_GetZoneEmitter(int32_t sndEnt)
{
    const char *targetname = g_sndHost.getEntityTargetname ? g_sndHost.getEntityTargetname(sndEnt) : nullptr;
    if (!targetname || !*targetname)
    {
        const float none[3]{};
        float org[3];
        SND_GetCurrent3DPosition(sndEnt, none, org);
        SND_Error("SND_GetZoneEmitter: Zone Emitter coordinates could not be found for entity w/ empty targetname at origin %g %g %g.\n",
            org[0], org[1], org[2]);
    }
    for (SndZoneEmitter &emitter : g_snd.zoneEmitters)
        if (!strcmp(emitter.targetname, targetname))
            return &emitter;
    SND_Error("SND_GetZoneEmitter: Zone Emitter coordinates could not be found for entity w/ targetname '%s'.\n", targetname);
}

// jb_mp_s: 0x103FCF90
void SND_GetZoneEmitterPoint(const SndZoneEmitter *emitter, int32_t index, float *origin)
{
    const SndZoneEmitterPoint &point = emitter->points[index];
    if (point.isEntity)
    {
        const float none[3]{};
        SND_GetCurrent3DPosition(point.entNum, none, origin);
    }
    else
    {
        std::copy_n(point.origin, 3, origin);
    }
}

// jb_mp_s: 0x103FB970
void SND_SetListener(int32_t localClientNum, int32_t clientNum, const float *origin, const float (*axis)[3])
{
    if (!g_snd.initialized)
        return;
    snd_listener *listener = &g_snd.listeners[localClientNum];
    memcpy(listener->axis, axis, sizeof(listener->axis));
    std::copy_n(origin, 3, listener->origin);
    listener->clientNum = clientNum;
    listener->active = true;
    if (g_snd.listeners[1].active)
        memcpy(g_snd.listeners[1].axis, axis, sizeof(g_snd.listeners[1].axis));
}

// Wii: SND_DisconnectListener
void SND_DisconnectListener(int32_t localClientNum)
{
    g_snd.listeners[localClientNum] = {};
}

// jb_mp_s: 0x103FABE0
bool SND_AnyActiveListeners()
{
    return g_snd.listeners[0].active || g_snd.listeners[1].active;
}

// jb_mp_s: 0x103FBA50
int32_t SND_GetListenerIndexNearestToOrigin(const float *origin)
{
    float distances[SND_MAX_LISTENERS];
    for (int32_t i = 0; i < SND_MAX_LISTENERS; ++i)
        distances[i] = g_snd.listeners[i].active ? DistanceSquared(g_snd.listeners[i].origin, origin) : FLT_MAX;
    if (!g_snd.listeners[1].active)
        return 0;
    if (distances[1] > (float)(g_snd.secondListenerRadius * g_snd.secondListenerRadius))
        distances[1] = FLT_MAX;
    return distances[0] > distances[1];
}

// ---------------------------------------------------------------------------------------------------------------------
// Volumes

// Wii: SND_Attenuate. jb_mp_s: inlined in 0x102C5DA0, 0x102C6580, 0x102C7820, 0x103FDCB0
float SND_Attenuate(const SndCurve *curve, float radius, float mindist, float maxdist)
{
    const float distance = radius - mindist;
    if (distance <= 0.0f)
        return 1.0f;
    if (maxdist == mindist)
        return 0.0f;
    const float fraction = distance / (maxdist - mindist);
    return fraction < 1.0f ? Com_GetVolumeFalloffCurveValue(curve, fraction) : 0.0f;
}

// jb_mp_s: 0x103FA950
// How much a slave is turned down while a master of one of its groups plays.
float SND_GetLerpedSlavePercentage(const snd_alias_t *alias)
{
    if (alias->slavePercentage == -1.0f)
        return 1.0f;
    float slaveLerp = 0.0f;
    for (int32_t group = 0; group < SND_GROUP_COUNT; ++group)
        if (SND_GetAliasGroups(alias) >> group & 1)
            slaveLerp = std::max(slaveLerp, g_snd.slaveLerp[group]);
    return 1.0f - (1.0f - alias->slavePercentage) * slaveLerp;
}

// jb_mp_s: 0x103FB890
float SND_CalculateFinalBusVolume(const snd_alias_t *alias)
{
    const int32_t index = SND_GetAliasBus(alias);
    const snd_bus_t &bus = g_snd.buses[index];
    if (bus.muted)
        return 0.0f;
    float volume = 1.0f;
    for (const auto &volumes : g_snd.busVolumes)
        volume *= volumes[index].volume;
    if (bus.isMusic)
        volume *= sndDvars.musicvolume.current.value;
    return volume;
}

// jb_mp_s: 0x103FAC20
float SND_GetBusTimescale(int32_t bus)
{
    return g_snd.buses[bus].timescaled ? g_snd.timescale : 1.0f;
}

// jb_mp_s: inlined in 0x103FB1B0 and the start functions
float SND_GetReverbLevel(const snd_alias_t *alias)
{
    if (!alias)
        return g_snd.effect->wetlevel;
    return sndDvars.enableReverb.current.enabled ? g_snd.effect->wetlevel * alias->reverbPercentage : 0.0f;
}

// jb_mp_s: 0x103FDCB0
// How loud a channel is, without the master volume. Which sound has to make room depends on it.
static float GetChannelVolumeForPriority(int32_t channel)
{
    if (g_snd.volume == 0.0f)
        return 0.0f;
    const snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    const float volume = SND_GetChannelVolume(channel) / g_snd.volume;
    if (!SND_Is3DChannel(channel) && !(SND_IsStreamChannel(channel) && SND_IsAliasSpatialized(chaninfo->alias0)))
        return volume;
    float org[3];
    SND_GetCurrent3DPosition(chaninfo->sndEnt, chaninfo->offset, org);
    const float distance = sqrtf(DistanceSquared(g_snd.listeners[SND_GetListenerIndexNearestToOrigin(org)].origin, org));
    const snd_alias_t *alias = chaninfo->alias0;
    return SND_Attenuate(alias->volumeFalloffCurve, distance, alias->distMin, alias->distMax) * volume;
}

// jb_mp_s: 0x103FC980
bool SND_UpdateGoalVolume(int32_t channel, int32_t frametime)
{
    snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    if (channel == SND_FIRST_STREAM_CHANNEL || channel == SND_FIRST_STREAM_CHANNEL + 1)
        chaninfo->looptime = g_snd.looptime;
    if (chaninfo->goalrate == 0.0f)
        return true;
    float volume = (float)frametime * chaninfo->goalrate + chaninfo->basevolume;
    if (chaninfo->goalrate > 0.0f)
    {
        if (volume >= chaninfo->goalvolume)
        {
            volume = chaninfo->goalvolume;
            chaninfo->goalrate = 0.0f;
        }
    }
    else if (chaninfo->goalvolume >= volume)
    {
        volume = chaninfo->goalvolume;
        chaninfo->goalrate = 0.0f;
        if (chaninfo->goalvolume == 0.0f)
        {
            SND_StopChannel(channel);
            return false;
        }
    }
    chaninfo->basevolume = volume;
    return true;
}

// jb_mp_s: 0x103FC460
void SND_FadeAllSounds(float volume, int32_t fadetime)
{
    g_snd.fadeGoal = volume;
    g_snd.fadeRate = volume - g_snd.fadeVolume;
    if (fadetime)
        g_snd.fadeRate /= (float)fadetime;
    else if (volume == 0.0f)
        SND_StopSounds(SND_STOP_ALL);
}

// jb_mp_s: 0x103FB570
void SND_SetBusVolumes(int32_t priority, const float *volumes, int32_t fadetime)
{
    if (!IsClientActive())
        return;
    fadetime = std::max(fadetime, 1);
    for (int32_t i = 0; i < g_snd.busCount; ++i)
    {
        snd_busvolume_t *volume = &g_snd.busVolumes[priority][i];
        volume->goalvolume = volumes[i];
        volume->goalrate = (volumes[i] - volume->volume) / (float)fadetime;
    }
}

// jb_mp_s: 0x103FB4E0
void SND_DeactivateBusVolumes(int32_t priority, int32_t fadetime)
{
    if (!g_snd.initialized || !IsClientActive())
        return;
    fadetime = std::max(fadetime, 1);
    for (int32_t i = 0; i < g_snd.busCount; ++i)
    {
        snd_busvolume_t *volume = &g_snd.busVolumes[priority][i];
        volume->goalvolume = 1.0f;
        volume->goalrate = (1.0f - volume->volume) / (float)fadetime;
    }
}

int32_t SND_GetBusCount()
{
    return g_snd.busCount;
}

const char *SND_GetBusName(int32_t bus)
{
    return g_snd.buses[bus].name;
}

const char *SND_GetBusShockName(int32_t bus)
{
    return g_snd.buses[bus].shockName;
}

// jb_mp_s: 0x103FC850
int32_t SND_GetBusFromName(const char *name)
{
    for (int32_t i = 0; i < g_snd.busCount; ++i)
        if (SND_NamesEqual(name, g_snd.buses[i].name))
            return i;
    return -1;
}

// ---------------------------------------------------------------------------------------------------------------------
// The room

// jb_mp_s: 0x103FF210
void SND_SetEnvironmentEffects(int32_t priority, const char *roomstring, float drylevel, float wetlevel, int32_t fademsec)
{
    if (!IsClientActive() || !g_snd.initialized)
        return;
    snd_enveffect_t *effect = &g_snd.envEffects[priority];
    effect->active = true;
    effect->roomtype = SND_RoomtypeFromString(roomstring);
    fademsec = std::max(fademsec, 1);
    // From where the current effect is now.
    effect->drygoal = drylevel;
    effect->drylevel = g_snd.effect->drylevel;
    effect->dryrate = (drylevel - g_snd.effect->drylevel) / (float)fademsec;
    effect->wetgoal = wetlevel;
    effect->wetlevel = g_snd.effect->wetlevel;
    effect->wetrate = (wetlevel - g_snd.effect->wetlevel) / (float)fademsec;
    if (effect != g_snd.effect)
    {
        for (int32_t i = priority + 1; i < SND_ENVEFFECTSPRIO_COUNT; ++i)
            if (g_snd.envEffects[i].active)
                return;
        g_snd.effect = effect;
    }
    SND_SetRoomtype(effect->roomtype);
}

// jb_mp_s: 0x103FB3D0
void SND_DeactivateEnvironmentEffects(int32_t priority, int32_t fademsec)
{
    if (!IsClientActive())
        return;
    snd_enveffect_t *effect = &g_snd.envEffects[priority];
    effect->active = false;
    if (effect != g_snd.effect)
        return;
    int32_t next = priority - 1;
    while (next >= 0 && !g_snd.envEffects[next].active)
        --next;
    // SUQOS: DEVIATION - the DLL goes on without a check; effect 0 is always active
    if (next < 0)
        next = 0;
    fademsec = std::max(fademsec, 1);
    g_snd.effect = &g_snd.envEffects[next];
    SND_SetRoomtype(g_snd.effect->roomtype);
    g_snd.effect->drylevel = effect->drylevel;
    g_snd.effect->dryrate = (g_snd.effect->drygoal - effect->drylevel) / (float)fademsec;
    g_snd.effect->wetlevel = effect->wetlevel;
    g_snd.effect->wetrate = (g_snd.effect->wetgoal - effect->wetlevel) / (float)fademsec;
}

// Wii: SND_UpdateReverbs. jb_mp_s: 0x103FB1B0
static void SND_UpdateReverbs()
{
    for (int32_t i = 0; i < SND_MAX_CHANNELS; ++i)
        if (!SND_IsChannelFree(i))
            SND_SetChannelReverbLevel(i, SND_GetReverbLevel(g_snd.chaninfo[i].alias0));
}

static void UpdateLevel(float *level, float goal, float *rate, int32_t frametime)
{
    if (*rate == 0.0f)
        return;
    *level += (float)frametime * *rate;
    if (*rate >= 0.0f ? *level >= goal : goal >= *level)
    {
        *level = goal;
        *rate = 0.0f;
    }
}

// Wii: SND_UpdateRoomEffects. jb_mp_s: 0x103FBDF0
static void SND_UpdateRoomEffects(int32_t frametime)
{
    snd_enveffect_t *effect = g_snd.effect;
    if (effect->dryrate == 0.0f && effect->wetrate == 0.0f)
        return;
    UpdateLevel(&effect->drylevel, effect->drygoal, &effect->dryrate, frametime);
    UpdateLevel(&effect->wetlevel, effect->wetgoal, &effect->wetrate, frametime);
    SND_UpdateReverbs();
}

// ---------------------------------------------------------------------------------------------------------------------
// Making room for a new sound

// Wii: SND_ReplaceEntityBus. jb_mp_s: 0x103FCB10
// On a restricted bus an entity has one sound: the new one takes the place of the old.
static int32_t SND_ReplaceEntityBus(const SndStartAliasInfo *info, int32_t bus, int32_t first, int32_t count)
{
    for (int32_t i = first; i < first + count; ++i)
    {
        if (g_snd.chaninfo[i].sndEnt != info->sndEnt || g_snd.chaninfo[i].bus != bus || SND_IsChannelFree(i))
            continue;
        SND_StopChannel(i);
        return i;
    }
    return -1;
}

// jb_mp_s: 0x103FE820
// The bus has all its voices: ends the oldest or the softest that is in this part of the table.
static int32_t ReplaceBusVoice(int32_t bus, int32_t first, int32_t count)
{
    int32_t found = -1;
    int32_t oldest = -1;
    float softest = 2.0f;
    for (int32_t i = first; i < first + count; ++i)
    {
        if (g_snd.chaninfo[i].bus != bus || SND_IsChannelFree(i))
            continue;
        if (g_snd.buses[bus].voiceLimit != SND_VOICELIMIT_SOFTEST)
        {
            const int32_t age = g_snd.time - g_snd.chaninfo[i].startTime;
            if (age <= oldest)
                continue;
            oldest = age;
        }
        else
        {
            const float volume = GetChannelVolumeForPriority(i);
            if (softest <= volume)
                continue;
            softest = volume;
        }
        found = i;
    }
    if (found >= 0)
        SND_StopChannel(found);
    return found;
}

// jb_mp_s: 0x103FE510
// All channels are taken: the softest sound whose priority is not above the new one's. Each step of priority
// counts as much as a volume of 0.05.
static int32_t FindReplaceableChannel(const SndStartAliasInfo *info, int32_t first, int32_t count)
{
    const int32_t priority = SND_GetAliasPriority(info->alias0);
    int32_t channels[SNDALIASFLAG_PRIORITY_MASK + 1];
    float volumes[SNDALIASFLAG_PRIORITY_MASK + 1]{};
    std::fill(std::begin(channels), std::end(channels), -1);
    for (int32_t i = first; i < first + count; ++i)
    {
        if (!g_snd.chaninfo[i].alias0)
            continue;
        const int32_t channelPriority = SND_GetAliasPriority(g_snd.chaninfo[i].alias0);
        if (channelPriority > priority)
            continue;
        const float volume = GetChannelVolumeForPriority(i);
        if (channels[channelPriority] == -1 || volumes[channelPriority] > volume)
        {
            channels[channelPriority] = i;
            volumes[channelPriority] = volume;
        }
    }
    int32_t best = -1;
    int32_t bestPriority = -1;
    float bestVolume = -1.0f;
    for (int32_t i = 0; i <= priority; ++i)
    {
        if (channels[i] == -1 || (best != -1 && bestVolume <= (float)(i - bestPriority) * 0.05f + volumes[i]))
            continue;
        best = channels[i];
        bestPriority = i;
        bestVolume = volumes[i];
    }
    return best;
}

// The part the three searches share: found is true when the answer needs no free channel.
static int32_t ReplaceForBus(const SndStartAliasInfo *info, int32_t bus, int32_t first, int32_t count, bool *found)
{
    *found = true;
    if (g_snd.buses[bus].voiceCount >= g_snd.buses[bus].maxVoices)
        return g_snd.buses[bus].voiceLimit == SND_VOICELIMIT_REJECT ? -1 : ReplaceBusVoice(bus, first, count);
    if (g_snd.buses[bus].restricted)
    {
        const int32_t channel = SND_ReplaceEntityBus(info, bus, first, count);
        if (channel >= 0)
            return channel;
    }
    for (int32_t i = first; i < first + count; ++i)
        if (SND_IsChannelFree(i))
            return i;
    *found = false;
    return -1;
}

static int32_t FindFreeSampleChannel(const SndStartAliasInfo *info, int32_t bus, int32_t first, int32_t count)
{
    bool found;
    int32_t channel = ReplaceForBus(info, bus, first, count, &found);
    if (found)
        return channel;
    channel = FindReplaceableChannel(info, first, count);
    if (channel >= 0)
        SND_StopChannel(channel);
    return channel;
}

// jb_mp_s: 0x103FECC0
int32_t SND_FindFree2DChannel(const SndStartAliasInfo *info, int32_t bus)
{
    return FindFreeSampleChannel(info, bus, 0, SND_MAX_2D_CHANNELS);
}

// jb_mp_s: 0x103FEC00
int32_t SND_FindFree3DChannel(const SndStartAliasInfo *info, int32_t bus)
{
    return FindFreeSampleChannel(info, bus, SND_FIRST_3D_CHANNEL, SND_MAX_3D_CHANNELS);
}

// jb_mp_s: 0x103FE990
int32_t SND_FindFreeStreamChannel(const SndStartAliasInfo *info, int32_t bus)
{
    constexpr int32_t COUNT = SND_MAX_STREAM_CHANNELS - SND_MUSIC_TRACK_COUNT;
    bool found;
    int32_t channel = ReplaceForBus(info, bus, SND_FIRST_FREE_STREAM_CHANNEL, COUNT, &found);
    if (found)
        return channel;
    channel = FindReplaceableChannel(info, SND_FIRST_FREE_STREAM_CHANNEL, COUNT);
    if (channel < 0)
        return channel;
    // The same sound does not lose its place to one farther away.
    const snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    const float playing = DistanceSquared(g_snd.listeners[SND_GetListenerIndexNearestToOrigin(chaninfo->org)].origin, chaninfo->org);
    const float wanted = DistanceSquared(g_snd.listeners[SND_GetListenerIndexNearestToOrigin(info->org)].origin, info->org);
    if (chaninfo->alias0 == info->alias0 && wanted > playing)
        return -1;
    SND_StopChannel(channel);
    return channel;
}

// ---------------------------------------------------------------------------------------------------------------------
// Starting sounds

// jb_mp_s: 0x103FA8F0
static void SetMaster(SndStartAliasInfo *info, bool asMaster)
{
    for (int32_t group = 0; group < SND_GROUP_COUNT; ++group)
        info->master[group] = info->alias0->slavePercentage == -1.0f && (SND_GetAliasGroups(info->alias0) >> group & 1);
    if (asMaster)
        info->master[0] = true;
}

// jb_mp_s: 0x103FFDF0
int32_t SND_StartAliasStream(const SndStartAliasInfo *info, int32_t *pChannel)
{
    const int32_t channel = SND_FindFreeStreamChannel(info, SND_GetAliasBus(info->alias0));
    if (pChannel)
        *pChannel = channel;
    if (channel < 0 || !sndDvars.enableStream.current.enabled)
        return 0;
    if (SND_IsAliasSpatialized(info->alias0) && !SND_AnyActiveListeners())
        SND_Error("attempted to play spatialized alias '%s' while there is no active listener. Most likely this means you tried to play a "
                  "spatialized sound while not in a level.\n",
            info->alias0->aliasName);
    return SND_StartAliasStreamOnChannel(*info, channel);
}

// Wii: SND_StartAliasSample. jb_mp_s: 0x103FF340
int32_t SND_StartAliasSample(const SndStartAliasInfo *info, int32_t *pChannel)
{
    const snd_alias_t *alias = info->alias0;
    if (!alias->soundFile->u.loadSnd)
    {
        char name[128];
        SND_DPrintf(CON_CHANNEL_SOUND, "Tried to play sound '%s' from alias '%s', but it was not successfully loaded.\n",
            SND_GetAliasFileName(alias, name, sizeof(name)), alias->aliasName);
        if (pChannel)
            *pChannel = -1;
        return 0;
    }
    if (!SND_IsAliasSpatialized(alias))
        return sndDvars.enable2D.current.enabled ? SND_StartAlias2DSample(*info, pChannel) : 0;
    if (!sndDvars.enable3D.current.enabled)
        return 0;
    if (!SND_AnyActiveListeners())
        SND_Error("attempted to play spatialized alias '%s' while there is no active listener. Most likely this means you tried to play a "
                  "spatialized sound while not in a level.\n",
            alias->aliasName);
    return SND_StartAlias3DSample(*info, pChannel);
}

// jb_mp_s: 0x103FE090
bool SND_ValidateSoundAliasBlend(const snd_alias_t *alias0, const snd_alias_t *alias1, bool report)
{
    if (alias0 == alias1)
        return true;
    const char *problem = nullptr;
    const int32_t difference = alias0->flags ^ alias1->flags;
    if (alias0->soundFile != alias1->soundFile)
        problem = "they don't use the same sound file";
    else if (alias0->volumeFalloffCurve != alias1->volumeFalloffCurve)
        problem = "they do not have the same volume falloff curve";
    else if (difference & SNDALIASFLAG_LOOPING)
        problem = "they do not have the same looping status";
    else if (difference & SNDALIASFLAG_TYPE_MASK << SNDALIASFLAG_TYPE_SHIFT)
        problem = "they are not both loaded or both streamed";
    else if (difference & SNDALIASFLAG_SPATIALIZED)
        problem = "they don't have the same spatialized setting";
    else if (difference & SNDALIASFLAG_PRIORITY_MASK << SNDALIASFLAG_PRIORITY_SHIFT)
        problem = "they don't use the same priority";
    else if (difference & SNDALIASFLAG_BUS_MASK << SNDALIASFLAG_BUS_SHIFT)
        problem = "they don't use the same bus";
    else if (difference & SNDALIASFLAG_GROUP_MASK << SNDALIASFLAG_GROUP_SHIFT)
        problem = "thier master/slave groupings differ";
    else if (alias0->reverbPercentage != alias1->reverbPercentage)
        problem = "they don't use the same wetlevel setting";
    else if (alias0->slavePercentage != alias1->slavePercentage)
        problem = "they do not have the same slave percentages.";
    else if (alias0->startDelay != alias1->startDelay)
        problem = "they do not have the same start delay.";
    else if (SND_IsAliasLooping(alias0) && (alias0->pitchMin != alias0->pitchMax || alias1->pitchMin != alias1->pitchMax))
        problem = "they are looping and at least one of them has a random pitch";
    else if (SND_IsAliasLooping(alias0) && (alias0->volMin != alias0->volMax || alias1->volMin != alias1->volMax))
        problem = "they are looping and at least one of them has a random volume";
    else if (!alias0->secondaryAliasName != !alias1->secondaryAliasName)
        problem = "only one has a secondary alias.";
    if (problem)
    {
        if (report)
            SND_Error("tried to blend between sound aliases '%s' and '%s', but %s\n", alias0->aliasName, alias1->aliasName, problem);
        return false;
    }
    if (!alias0->secondaryAliasName)
        return true;
    const snd_alias_t *secondaries[2];
    const char *const names[2] = { alias0->secondaryAliasName, alias1->secondaryAliasName };
    for (int32_t i = 0; i < 2; ++i)
    {
        secondaries[i] = Com_PickSoundAlias(names[i]);
        if (secondaries[i])
            continue;
        if (report)
            SND_Error("tried to blend between sound aliases '%s' and '%s', but couldn't find the alias for the secondary named '%s'.\n",
                alias0->aliasName, alias1->aliasName, names[i]);
        return false;
    }
    return SND_ValidateSoundAliasBlend(secondaries[0], secondaries[1], report);
}

// jb_mp_s: 0x103FD390
// A sound beyond its distance does not start.
static bool IsAliasInRange(const snd_alias_t *alias0, const snd_alias_t *alias1, float lerp, int32_t sndEnt, const float *org)
{
    if (!SND_IsAliasSpatialized(alias0))
        return true;
    const float maxDist = Lerp(alias0->distMax, alias1->distMax, lerp);
    const float *listener = g_snd.listeners[SND_GetListenerIndexNearestToOrigin(org)].origin;
    if ((uint32_t)sndEnt < 1024 && g_sndHost.getEntityType && g_sndHost.getEntityType(sndEnt) == ET_ZONE_EMITTER)
    {
        const SndZoneEmitter *emitter = SND_GetZoneEmitter(sndEnt);
        for (int32_t i = 0; i < emitter->unknown_008; ++i)
        {
            float point[3];
            SND_GetZoneEmitterPoint(emitter, i, point);
            if (maxDist * maxDist >= DistanceSquared(listener, point))
                return true;
        }
        return false;
    }
    return maxDist * maxDist >= DistanceSquared(listener, org);
}

// jb_mp_s: 0x103FB650
static void ContinueChannel(int32_t channel, float lerp, int32_t fadetime)
{
    snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    if (chaninfo->lerp != lerp)
    {
        chaninfo->basevolume = Lerp(chaninfo->alias0->volMin, chaninfo->alias1->volMin, lerp);
        SND_SetChannelPlaybackRate(channel,
            SnapFloatToInt((float)chaninfo->baserate * chaninfo->pitch * SND_GetBusTimescale(SND_GetAliasBus(chaninfo->alias0))));
        chaninfo->lerp = lerp;
    }
    if (fadetime < 0 && chaninfo->goalrate >= 0.0f)
    {
        chaninfo->goalvolume = 0.0f;
        chaninfo->goalrate = chaninfo->basevolume / (float)fadetime;
    }
    else if (fadetime > 0 && chaninfo->goalrate < 0.0f)
    {
        chaninfo->goalvolume = Lerp(chaninfo->alias0->volMin, chaninfo->alias1->volMin, lerp);
        chaninfo->goalrate = chaninfo->goalvolume / (float)fadetime;
    }
    chaninfo->looptime = g_snd.looptime;
}

// jb_mp_s: 0x103FC650
// A looping sound that plays already only gets its new place and volume. In the DLL's order: 3D, 2D, streams.
static bool SND_ContinueLoopingSound(
    const snd_alias_t *alias0, const snd_alias_t *alias1, float lerp, int32_t sndEnt, const float *org, int32_t fadetime)
{
    const auto find = [&](int32_t first, int32_t count)
    {
        for (int32_t i = first; i < first + count; ++i)
        {
            const snd_channel_info_t *chaninfo = &g_snd.chaninfo[i];
            // The names are compared by address: the same alias list, whichever of its aliases.
            if (chaninfo->sndEnt == sndEnt && !SND_IsChannelFree(i) && SND_IsAliasLooping(chaninfo->alias0)
                && chaninfo->alias0->aliasName == alias0->aliasName && chaninfo->alias1->aliasName == alias1->aliasName)
                return i;
        }
        return -1;
    };
    int32_t channel = find(SND_FIRST_3D_CHANNEL, SND_MAX_3D_CHANNELS);
    if (channel >= 0)
    {
        ContinueChannel(channel, lerp, fadetime);
        SND_Set3DPosition(channel, org);
        return true;
    }
    channel = find(0, SND_MAX_2D_CHANNELS);
    if (channel >= 0)
    {
        ContinueChannel(channel, lerp, fadetime);
        return true;
    }
    channel = find(SND_FIRST_STREAM_CHANNEL, SND_MAX_STREAM_CHANNELS);
    if (channel < 0)
        return false;
    ContinueChannel(channel, lerp, fadetime);
    std::copy_n(org, 3, g_snd.chaninfo[channel].org);
    return true;
}

// jb_mp_s: 0x103FFEF0, the part after 0x104001FD
// The file "null.wav" plays nothing, but it ends other sounds as if it did.
static void PlayNullSound(const SndStartAliasInfo *info, int32_t bus)
{
    int32_t first = 0;
    int32_t count = SND_MAX_2D_CHANNELS;
    if (SND_GetAliasType(info->alias0) == SAT_STREAMED || SND_GetAliasType(info->alias0) == SAT_PRIMED)
    {
        first = SND_FIRST_FREE_STREAM_CHANNEL;
        count = SND_MAX_STREAM_CHANNELS - SND_MUSIC_TRACK_COUNT;
    }
    else if (SND_IsAliasSpatialized(info->alias0))
    {
        first = SND_FIRST_3D_CHANNEL;
        count = SND_MAX_3D_CHANNELS;
    }
    if (g_snd.buses[bus].voiceCount >= g_snd.buses[bus].maxVoices)
    {
        if (g_snd.buses[bus].voiceLimit != SND_VOICELIMIT_REJECT)
            ReplaceBusVoice(bus, first, count);
    }
    else if (g_snd.buses[bus].restricted)
    {
        SND_ReplaceEntityBus(info, bus, first, count);
    }
}

// False: the secondary must not be used with this alias.
static bool CheckSecondaryLooping(const snd_alias_t *alias0, const snd_alias_t *secondary)
{
    if (!SND_IsAliasLooping(secondary))
        return true;
    if (!SND_IsAliasLooping(alias0))
    {
        SND_PrintError("Error: a non-looping alias cannot have a looping secondary alias.\nAlias sequence: '%s'->'%s'\n", alias0->aliasName,
            alias0->secondaryAliasName);
        return false;
    }
    if (Com_AliasNameRefersToSingleAlias(alias0->secondaryAliasName))
        return true;
    SND_PrintError("Error: a looping alias cannot have a looping secondary aliasName that refers to multiple aliases.\n"
                   "Alias sequence: '%s'->'%s'\n",
        alias0->aliasName, alias0->secondaryAliasName);
    return false;
}

// jb_mp_s: 0x103FFEF0
int32_t SND_PlaySoundAliasInternal(const snd_alias_t *alias0, const snd_alias_t *alias1, float lerp, int32_t sndEnt, const float *org,
    int32_t timeshift, int32_t fadetime, bool asMaster, snd_alias_system_t system)
{
    if (!g_snd.initialized)
        return -1;
    int32_t playbackId = -1;
    const bool hasOtherSecondary = alias0->secondaryAliasName && alias0 != alias1 && alias1->secondaryAliasName
        && !SND_NamesEqual(alias0->secondaryAliasName, alias1->secondaryAliasName);
    if (IsAliasInRange(alias0, alias1, lerp, sndEnt, org))
    {
        if (SND_ContinueLoopingSound(alias0, alias1, lerp, sndEnt, org, fadetime))
        {
            if (!alias0->secondaryAliasName)
                return 0;
            const snd_alias_t *secondary0 = Com_PickSoundAlias(alias0->secondaryAliasName);
            const snd_alias_t *secondary1 = secondary0;
            if (hasOtherSecondary)
            {
                secondary1 = Com_PickSoundAlias(alias1->secondaryAliasName);
                if (!secondary1 || !SND_IsAliasLooping(secondary1))
                    secondary1 = secondary0;
            }
            if (secondary0 && SND_IsAliasLooping(secondary0))
                SND_PlaySoundAliasInternal(secondary0, secondary1, lerp, sndEnt, org, timeshift, fadetime, asMaster, system);
            return 0;
        }

        SndStartAliasInfo info{};
        info.alias0 = alias0;
        info.alias1 = alias1;
        info.lerp = lerp;
        info.sndEnt = sndEnt;
        std::copy_n(org, 3, info.org);
        const float volMin = Lerp(alias0->volMin, alias1->volMin, lerp);
        const float volMax = Lerp(alias0->volMax, alias1->volMax, lerp);
        const float pitchMin = Lerp(alias0->pitchMin, alias1->pitchMin, lerp);
        const float pitchMax = Lerp(alias0->pitchMax, alias1->pitchMax, lerp);
        info.volume = SND_Random() * (volMax - volMin) + volMin;
        info.pitch = SND_Random() * (pitchMax - pitchMin) + pitchMin;
        info.timeshift = timeshift;
        info.startDelay = alias0->startDelay;
        info.system = system;
        SetMaster(&info, asMaster);
        if (fadetime > 0)
        {
            info.goalvolume = info.volume;
            info.goalrate = info.volume / (float)fadetime;
            info.volume = 0.0f;
        }
        if (!alias0->soundFile)
            return -1;
        if (!*alias0->soundFile->dir && SND_NamesEqual("null.wav", alias0->soundFile->name))
        {
            PlayNullSound(&info, SND_GetAliasBus(alias0));
            return -1;
        }
        switch (SND_GetAliasType(alias0))
        {
        case SAT_LOADED:
            playbackId = SND_StartAliasSample(&info, nullptr);
            break;
        case SAT_STREAMED:
        case SAT_PRIMED:
            playbackId = SND_StartAliasStream(&info, nullptr);
            break;
        default:
            break;
        }
    }

    if (!alias0->secondaryAliasName)
        return playbackId;
    const snd_alias_t *secondary0 = Com_PickSoundAlias(alias0->secondaryAliasName);
    if (!secondary0)
    {
        SND_PrintError("Error: unable to find '%s' alias\n", alias0->secondaryAliasName);
        return playbackId;
    }
    // A wrong one is only reported, and played all the same.
    CheckSecondaryLooping(alias0, secondary0);
    const snd_alias_t *secondary1 = secondary0;
    if (hasOtherSecondary)
    {
        secondary1 = Com_PickSoundAlias(alias1->secondaryAliasName);
        // SUQOS: DEVIATION - the DLL goes on without an alias when it does not find this one, and crashes
        if (!secondary1 || !CheckSecondaryLooping(alias0, secondary1))
            secondary1 = secondary0;
    }
    const snd_alias_t *next = secondary0;
    for (int32_t depth = 0; next && next->secondaryAliasName && depth < 10; ++depth)
    {
        if (SND_NamesEqual(alias0->aliasName, next->secondaryAliasName))
        {
            SND_PrintError("Error: Infinite recursion in secondary aliases sequenced together.\nAlias sequence start: '%s'->'%s'\n",
                alias0->aliasName, alias0->secondaryAliasName);
            return -1;
        }
        next = Com_PickSoundAlias(next->secondaryAliasName);
    }
    SND_PlaySoundAliasInternal(secondary0, secondary1, lerp, sndEnt, org, timeshift, fadetime, asMaster, system);
    return playbackId;
}

// jb_mp_s: 0x10400C50
int32_t SND_PlaySoundAlias(const snd_alias_t *alias, int32_t sndEnt, const float *org, int32_t timeshift, snd_alias_system_t system)
{
    return alias ? SND_PlaySoundAliasInternal(alias, alias, 0.0f, sndEnt, org, timeshift, 0, false, system) : -1;
}

// jb_mp_s: 0x10400C20
int32_t SND_PlaySoundAliasAsMaster(const snd_alias_t *alias, int32_t sndEnt, const float *org, int32_t timeshift, snd_alias_system_t system)
{
    return alias ? SND_PlaySoundAliasInternal(alias, alias, 0.0f, sndEnt, org, timeshift, 0, true, system) : -1;
}

// jb_mp_s: 0x10400BF0
int32_t SND_FadeInSoundAlias(
    const snd_alias_t *alias, int32_t sndEnt, const float *org, int32_t timeshift, int32_t fadetime, snd_alias_system_t system)
{
    return alias ? SND_PlaySoundAliasInternal(alias, alias, 0.0f, sndEnt, org, timeshift, fadetime, false, system) : -1;
}

// jb_mp_s: 0x10400BB0
int32_t SND_PlayBlendedSoundAliases(const snd_alias_t *alias0, const snd_alias_t *alias1, float lerp, int32_t sndEnt, const float *org,
    int32_t timeshift, snd_alias_system_t system)
{
    if (!alias0 || !alias1)
        return -1;
    SND_ValidateSoundAliasBlend(alias0, alias1, true);
    return SND_PlaySoundAliasInternal(alias0, alias1, lerp, sndEnt, org, timeshift, 0, false, system);
}

// Wii: SND_PlayLocalSoundAlias. The DLL has it only inside 0x104025D0. The entity there is 0.
int32_t SND_PlayLocalSoundAlias(int32_t localClientNum, const snd_alias_t *alias, snd_alias_system_t system)
{
    return SND_PlaySoundAlias(alias, 0, g_snd.listeners[localClientNum].origin, 0, system);
}

// jb_mp_s: 0x104025D0
int32_t SND_PlayLocalSoundAliasByName(int32_t localClientNum, const char *name, snd_alias_system_t system)
{
    return name ? SND_PlayLocalSoundAlias(localClientNum, Com_PickSoundAlias(name), system) : -1;
}

// jb_mp_s: 0x10400CD0
void SND_StopChannelAndPlayChainAlias(int32_t channel)
{
    const snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    const char *chainName = chaninfo->alias0->chainAliasName;
    if (!chainName)
    {
        SND_StopChannel(channel);
        return;
    }
    const int32_t sndEnt = chaninfo->sndEnt;
    float org[3];
    SND_GetCurrent3DPosition(sndEnt, chaninfo->offset, org);
    const snd_alias_t *chain = Com_PickSoundAlias(chainName);
    if (chain == chaninfo->alias0)
    {
        SND_PrintError("Soundalias \"%s\" is trying to chain to itself - check sound .csv files and correct.\n", chainName);
        SND_StopChannel(channel);
        return;
    }
    SND_StopChannel(channel);
    SND_PlaySoundAlias(chain, sndEnt, org, 0, SND_SYSTEM_CGAME);
}

// ---------------------------------------------------------------------------------------------------------------------
// Music

// jb_mp_s: 0x103FFB00
static void SND_StartBackground(
    int32_t localClientNum, int32_t track, const snd_alias_t *alias, int32_t fadetime, float fraction, snd_alias_system_t system)
{
    const bool paused = g_sndHost.isPaused && g_sndHost.isPaused();
    if (paused != g_snd.paused)
        paused ? SND_PauseSounds() : SND_UnpauseSounds();

    char name[128];
    if (SND_IsAliasSpatialized(alias))
        SND_Error("alias %s sound %s played as an music track is spatialized\n", alias->aliasName, SND_GetAliasFileName(alias, name, sizeof(name)));
    if (SND_GetAliasType(alias) != SAT_STREAMED && SND_GetAliasType(alias) != SAT_PRIMED)
        SND_Error("alias %s sound %s played as an music track is not streamed; type must be 'streamed'\n", alias->aliasName,
            SND_GetAliasFileName(alias, name, sizeof(name)));

    SndStartAliasInfo info{};
    info.alias0 = alias;
    info.alias1 = alias;
    info.sndEnt = SND_NO_ENTITY;
    info.volume = (alias->volMax - alias->volMin) * SND_Random() + alias->volMin;
    info.pitch = (alias->pitchMax - alias->pitchMin) * SND_Random() + alias->pitchMin;
    const int32_t channel = SND_FIRST_STREAM_CHANNEL + track;
    if (!SND_IsChannelFree(channel))
        SND_StopStreamChannel(channel);
    std::copy_n(g_snd.listeners[localClientNum].origin, 3, info.org);
    info.fraction = fraction;
    info.startDelay = alias->startDelay;
    info.system = system;
    SetMaster(&info, false);
    if (fadetime > 0)
    {
        info.goalvolume = info.volume;
        info.goalrate = info.volume / (float)fadetime;
        info.volume = 0.0f;
    }
    if (sndDvars.enableStream.current.enabled)
        SND_StartAliasStreamOnChannel(info, channel);
}

// jb_mp_s: 0x103FFEB0
// Does nothing while the track is in use: a script stops it first, or takes the other one for a crossfade.
void SND_PlayMusicAlias(int32_t localClientNum, const snd_alias_t *alias, int32_t track, int32_t fadetime, snd_alias_system_t system)
{
    if (g_snd.initialized && alias && SND_IsChannelFree(SND_FIRST_STREAM_CHANNEL + track))
        SND_StartBackground(localClientNum, track, alias, fadetime, 0.0f, system);
}

// jb_mp_s: 0x103FCA20, 0x103FC4C0
void SND_StopMusic(int32_t track, int32_t fadetime)
{
    const int32_t channel = SND_FIRST_STREAM_CHANNEL + track;
    if (!g_snd.initialized || SND_IsChannelFree(channel))
        return;
    if (!fadetime)
    {
        SND_StopStreamChannel(channel);
        return;
    }
    snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    if (chaninfo->basevolume > 0.0f)
    {
        chaninfo->goalrate = -chaninfo->basevolume / (float)fadetime;
        chaninfo->goalvolume = 0.0f;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Sounds of effects and physics

// Wii: SND_InitFXSounds. jb_mp_s: 0x103FA6E0
void SND_InitFXSounds()
{
    s_fxSoundCount = 0;
}

// jb_mp_s: 0x103FEE50
void SND_AddPlayFXSoundAlias(const snd_alias_t *alias, int32_t sndEnt, const float *org)
{
    if (s_fxSoundCount == SND_MAX_FX_SOUNDS)
    {
        SND_PrintError("ERROR: too many FX sounds %d\n", SND_MAX_FX_SOUNDS);
        return;
    }
    SndFXSound *sound = &s_fxSounds[s_fxSoundCount++];
    sound->alias = alias;
    sound->sndEnt = sndEnt;
    std::copy_n(org, 3, sound->org);
}

// Wii: SND_PlayFXSounds. jb_mp_s: 0x10400C80
void SND_PlayFXSounds()
{
    for (int32_t i = 0; i < s_fxSoundCount; ++i)
        SND_PlaySoundAlias(s_fxSounds[i].alias, s_fxSounds[i].sndEnt, s_fxSounds[i].org, 0, SND_SYSTEM_CGAME);
}

void SND_AddPhysicsSound(const snd_alias_list_t *list, const float *org)
{
    std::lock_guard<std::mutex> lock(s_physicsLock);
    if (s_physicsSoundCount == SND_MAX_PHYSICS_SOUNDS)
        return;
    SndPhysicsSound *sound = &s_physicsSounds[s_physicsSoundCount++];
    sound->list = list;
    std::copy_n(org, 3, sound->org);
}

// Wii: SND_UpdatePhysics. jb_mp_s: 0x10401B00
static void SND_UpdatePhysics()
{
    std::lock_guard<std::mutex> lock(s_physicsLock);
    const int32_t count = s_physicsSoundCount;
    s_physicsSoundCount = 0;
    for (int32_t i = 0; i < count; ++i)
        SND_PlaySoundAlias(Com_PickSoundAliasFromList(s_physicsSounds[i].list), SND_ENTITY_WORLD, s_physicsSounds[i].org, 0, SND_SYSTEM_CGAME);
}

// ---------------------------------------------------------------------------------------------------------------------
// Stopping sounds

// jb_mp_s: 0x103FC550
// The original's test is the wrong way round (on the Wii too): the sound of this name plays on, and all others of the
// entity end. A reload that is broken off ends them so.
void SND_StopSoundAlias(int32_t sndEnt, const char *aliasName)
{
    if (!g_snd.initialized)
        return;
    for (int32_t i = 0; i < SND_MAX_CHANNELS; ++i)
    {
        const snd_channel_info_t *chaninfo = &g_snd.chaninfo[i];
        if (chaninfo->sndEnt != sndEnt || SND_IsChannelFree(i))
            continue;
        if ((chaninfo->alias0 && !SND_NamesEqual(chaninfo->alias0->aliasName, aliasName))
            || (chaninfo->alias1 && !SND_NamesEqual(chaninfo->alias1->aliasName, aliasName)))
            SND_StopChannel(i);
    }
}

// jb_mp_s: 0x103FCA30
void SND_StopSoundBus(int32_t sndEnt, const char *busName)
{
    if (!g_snd.initialized)
        return;
    const int32_t bus = SND_GetBusFromName(busName);
    if (bus < 0)
        return;
    for (int32_t i = 0; i < SND_MAX_CHANNELS; ++i)
    {
        const snd_channel_info_t *chaninfo = &g_snd.chaninfo[i];
        if (chaninfo->sndEnt == sndEnt && !SND_IsChannelFree(i) && chaninfo->alias0 && SND_GetAliasBus(chaninfo->alias0) == bus)
            SND_StopChannel(i);
    }
}

// jb_mp_s: 0x103FC2A0
// A looping sound that fades out is left to its fade.
void SND_StopOldLoopingSounds()
{
    if (!g_snd.initialized || g_snd.paused)
        return;
    const auto stopPart = [](int32_t first, int32_t count)
    {
        for (int32_t i = first; i < first + count; ++i)
        {
            const snd_channel_info_t *chaninfo = &g_snd.chaninfo[i];
            if (SND_IsChannelFree(i) || !SND_IsAliasLooping(chaninfo->alias0))
                continue;
            if ((chaninfo->goalrate >= 0.0f || chaninfo->goalvolume != 0.0f) && chaninfo->looptime != g_snd.looptime)
                SND_StopChannel(i);
        }
    };
    stopPart(SND_FIRST_3D_CHANNEL, SND_MAX_3D_CHANNELS);
    stopPart(0, SND_MAX_2D_CHANNELS);
    stopPart(SND_FIRST_STREAM_CHANNEL, SND_MAX_STREAM_CHANNELS);
    g_snd.looptime = g_snd.time;
}

// jb_mp_s: 0x103FBBD0
void SND_StopSounds(int32_t which)
{
    if (!g_snd.initialized)
        return;
    if (!(which & SND_STOP_STREAMED))
        for (int32_t i = 0; i < SND_FIRST_STREAM_CHANNEL; ++i)
            if (!SND_IsChannelFree(i))
                SND_StopChannel(i);
    for (int32_t i = SND_FIRST_STREAM_CHANNEL; i < SND_MAX_CHANNELS; ++i)
        if (!SND_IsChannelFree(i) && !(which & SND_KEEP_MUSIC && i < SND_FIRST_FREE_STREAM_CHANNEL))
            SND_StopStreamChannel(i);
    if (!(which & SND_KEEP_REVERB))
        for (int32_t i = SND_ENVEFFECTSPRIO_LEVEL; i < SND_ENVEFFECTSPRIO_COUNT; ++i)
            SND_DeactivateEnvironmentEffects(i, 0);
    if (!(which & SND_KEEP_BUS_VOLUMES))
        for (int32_t i = 1; i < SND_BUSVOLPRIO_COUNT; ++i)
            SND_DeactivateBusVolumes(i, 0);
    for (auto &band : g_snd.eq)
        for (int32_t i = 0; i < g_snd.busCount; ++i)
            band[i].enabled = false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Pause

// Wii: SND_PauseSounds. jb_mp_s: 0x103FA580
void SND_PauseSounds()
{
    if (!g_snd.initialized || g_snd.paused)
        return;
    for (int32_t i = 0; i < SND_MAX_CHANNELS; ++i)
    {
        snd_channel_info_t *chaninfo = &g_snd.chaninfo[i];
        if (SND_IsChannelFree(i) || !g_snd.buses[SND_GetAliasBus(chaninfo->alias0)].pausable)
            continue;
        SND_PauseChannel(i);
        chaninfo->paused = true;
    }
    g_snd.paused = true;
    g_snd.pausetime = g_snd.time;
}

// Wii: SND_UnpauseSounds. jb_mp_s: 0x103FA420
void SND_UnpauseSounds()
{
    if (!g_snd.initialized || !g_snd.paused)
        return;
    const int32_t timeshift = g_snd.time - g_snd.pausetime;
    for (int32_t i = 0; i < SND_MAX_CHANNELS; ++i)
    {
        snd_channel_info_t *chaninfo = &g_snd.chaninfo[i];
        if (!chaninfo->paused || (SND_IsStreamChannel(i) && !SND_IsStreamChannelOpen(i)))
            continue;
        if (!chaninfo->startDelay)
            SND_ResumeChannel(i);
        chaninfo->endtime += timeshift;
        chaninfo->startTime += timeshift;
        chaninfo->paused = false;
    }
    g_snd.paused = false;
    g_snd.pausetime = 0;
}

// Wii: SND_UpdatePause. jb_mp_s: 0x103FB5E0
static void SND_UpdatePause()
{
    const bool paused = g_sndHost.isPaused && g_sndHost.isPaused();
    if (paused == g_snd.paused)
        return;
    if (paused)
        SND_PauseSounds();
    else
        SND_UnpauseSounds();
}

// ---------------------------------------------------------------------------------------------------------------------
// The frame

// Wii: SND_UpdateMasterVolumes. jb_mp_s: 0x103FC120
static void SND_UpdateMasterVolumes(int32_t frametime)
{
    for (auto &volumes : g_snd.busVolumes)
    {
        for (int32_t i = 0; i < g_snd.busCount; ++i)
        {
            if (IsBusPaused(i))
                continue;
            snd_busvolume_t *volume = &volumes[i];
            volume->volume += (float)frametime * volume->goalrate;
            if (volume->goalrate >= 0.0f ? volume->volume > volume->goalvolume : volume->goalvolume > volume->volume)
            {
                volume->volume = volume->goalvolume;
                volume->goalrate = 0.0f;
            }
        }
    }
    if (g_snd.fadeRate == 0.0f)
    {
        if (!sndDvars.volume.modified)
            return;
    }
    else
    {
        g_snd.fadeVolume += (float)frametime * g_snd.fadeRate;
        if (g_snd.fadeRate >= 0.0f ? g_snd.fadeVolume > g_snd.fadeGoal : g_snd.fadeGoal > g_snd.fadeVolume)
        {
            g_snd.fadeVolume = g_snd.fadeGoal;
            g_snd.fadeRate = 0.0f;
        }
        if (g_snd.fadeVolume == 0.0f && g_snd.fadeRate == 0.0f)
            SND_StopSounds(SND_STOP_ALL);
    }
    sndDvars.volume.modified = false;
    g_snd.volume = sndDvars.volume.current.value * g_snd.fadeVolume * 0.75f;
}

// Wii: SND_UpdateTimeScale. jb_mp_s: 0x103FAEC0
// The only change of pitch while a sound plays. The DLL sets no speeds, so there is no Doppler effect.
static void SND_UpdateTimeScale()
{
    float timescale = g_sndHost.getTimescale ? g_sndHost.getTimescale() : 1.0f;
    if (timescale <= 0.0f)
        timescale = 1.0f;
    if (timescale == g_snd.timescale)
        return;
    const float change = timescale / g_snd.timescale;
    g_snd.timescale = timescale;
    for (int32_t i = 0; i < SND_MAX_CHANNELS; ++i)
    {
        if (SND_IsChannelFree(i) || !g_snd.buses[SND_GetAliasBus(g_snd.chaninfo[i].alias0)].timescaled)
            continue;
        SND_SetChannelPlaybackRate(i, SnapFloatToInt((float)SND_GetChannelPlaybackRate(i) * change));
    }
}

// Wii: SND_UpdateSlaveLerp. jb_mp_s: 0x103FBF20
static void SND_UpdateSlaveLerp(int32_t frametime, int32_t group)
{
    bool masterPlays = false;
    for (int32_t i = 0; i < SND_MAX_CHANNELS && !masterPlays; ++i)
        masterPlays = !SND_IsChannelFree(i) && !g_snd.chaninfo[i].startDelay && g_snd.chaninfo[i].master[group];
    float *lerp = &g_snd.slaveLerp[group];
    const int32_t fadeTime = sndDvars.slaveFadeTime.current.integer;
    if (!fadeTime)
    {
        *lerp = masterPlays ? 1.0f : 0.0f;
        return;
    }
    const float step = (float)frametime / (float)fadeTime;
    *lerp = std::clamp(masterPlays ? *lerp + step : *lerp - step, 0.0f, 1.0f);
}

// Wii: SND_UpdateAllChannels. jb_mp_s: 0x10402790
static void SND_UpdateAllChannels(int32_t frametime)
{
    for (int32_t group = 0; group < SND_GROUP_COUNT; ++group)
        SND_UpdateSlaveLerp(frametime, group);
    for (int32_t i = SND_FIRST_3D_CHANNEL; i < SND_FIRST_STREAM_CHANNEL; ++i)
        if (!SND_IsChannelFree(i))
            SND_Update3DChannel(i, frametime);
    for (int32_t i = SND_FIRST_STREAM_CHANNEL; i < SND_MAX_CHANNELS; ++i)
        if (!SND_IsChannelFree(i))
            SND_UpdateStreamChannel(i, frametime);
    for (int32_t i = 0; i < SND_MAX_2D_CHANNELS; ++i)
        if (!SND_IsChannelFree(i))
            SND_Update2DChannel(i, frametime);
}

// jb_mp_s: 0x10402A30
void SND_Update()
{
    if (!g_snd.initialized)
        return;
    // com_statmon's warning about the CPU use is the caller's: SND_GetSoundOverlay gives the number.
    g_snd.cpu = SND_VoicesCpuPercent();
    const int32_t time = GetMilliseconds();
    const int32_t frametime = time - g_snd.time;
    g_snd.time = time;
    SND_UpdatePause();
    SND_UpdateMasterVolumes(frametime);
    if (!g_snd.paused)
    {
        SND_UpdateTimeScale();
        SND_UpdateRoomEffects(frametime);
    }
    SND_UpdateAllChannels(frametime);
    SND_UpdatePhysics();
    SND_DriverPostUpdate();
    DebugDrawWorldSounds(sndDvars.draw3D.current.integer);
}

// ---------------------------------------------------------------------------------------------------------------------
// Start and end

static void RegisterDvar(SndDvar *dvar, const char *name, SndDvarType type, uint16_t flags, uint16_t flags2, const char *description)
{
    dvar->name = name;
    dvar->type = type;
    dvar->flags = flags;
    dvar->flags2 = flags2;
    dvar->description = description;
    if (g_sndHost.registerDvar)
        g_sndHost.registerDvar(dvar);
}

static void RegisterBool(SndDvar *dvar, const char *name, bool value, uint16_t flags, uint16_t flags2, const char *description)
{
    *dvar = {};
    dvar->current.enabled = value;
    RegisterDvar(dvar, name, SND_DVAR_BOOL, flags, flags2, description);
}

static void RegisterInt(
    SndDvar *dvar, const char *name, int32_t value, int32_t min, int32_t max, uint16_t flags, uint16_t flags2, const char *description)
{
    *dvar = {};
    dvar->current.integer = value;
    dvar->min = (float)min;
    dvar->max = (float)max;
    RegisterDvar(dvar, name, SND_DVAR_INT, flags, flags2, description);
}

static void RegisterFloat(
    SndDvar *dvar, const char *name, float value, float min, float max, uint16_t flags, uint16_t flags2, const char *description)
{
    *dvar = {};
    dvar->current.value = value;
    dvar->min = min;
    dvar->max = max;
    RegisterDvar(dvar, name, SND_DVAR_FLOAT, flags, flags2, description);
}

// jb_mp_s: 0x104035F0, 0x102C7E50
void SND_InitDvars()
{
    static const char *const snd_draw3D_names[] = { "Off", "Targets", "Names", "Verbose", nullptr };
    RegisterBool(&sndDvars.errorOnMissing, "snd_errorOnMissing", false, 0, 1, "Cause a Com_Error if a sound file is missing.");
    RegisterInt(&sndDvars.khz, "snd_khz", 44, 11, 44, 32, 1, "The game sound frequency.");
    RegisterInt(&sndDvars.bits, "snd_bits", 16, 8, 16, 32, 1, "The game sound bit rate.");
    RegisterBool(&sndDvars.stereo, "snd_stereo", true, 32, 1, "Sets whether to use stereo or mono");
    RegisterFloat(&sndDvars.volume, "snd_volume", 1.0f, 0.0f, 1.0f, 1, 1, "Game sound master volume");
    RegisterFloat(&sndDvars.musicvolume, "snd_musicvolume", 1.0f, 0.0f, 1.0f, 0, 1,
        "Music volume (final music volume is additionally affected by snd_volume");
    RegisterInt(&sndDvars.slaveFadeTime, "snd_slaveFadeTime", 500, 0, 5000, 128, 1,
        "The amount of time in milliseconds for a 'slave' sound\nto fade its volumes when a master sound starts or stops");
    RegisterBool(&sndDvars.enable2D, "snd_enable2D", true, 128, 0, "Enable 2D sounds");
    RegisterBool(&sndDvars.enable3D, "snd_enable3D", true, 128, 0, "Enable 3D sounds");
    RegisterBool(&sndDvars.enableStream, "snd_enableStream", true, 128, 0, "Enable streamed sounds");
    RegisterBool(&sndDvars.enableReverb, "snd_enableReverb", true, 128, 0, "Enable sound reverberation");
    RegisterBool(&sndDvars.enableEq, "snd_enableEq", true, 128, 0, "Enable equalization filter");
    RegisterInt(&sndDvars.levelFadeTime, "snd_levelFadeTime", 250, 0, 5000, 128, 1,
        "The amout of time in milliseconds for all audio to fade in at the start of a level");
    RegisterBool(&sndDvars.drawEqEnts, "snd_drawEqEnts", false, 128, 0,
        "Show which ents can have EQ turned on/off, which ones are on (green) and off (magenta)");
    sndDvars.draw3D = {};
    sndDvars.draw3D.values = snd_draw3D_names;
    RegisterDvar(&sndDvars.draw3D, "snd_draw3D", SND_DVAR_ENUM, 128, 0, "Draw the position and info of world sounds");
    RegisterBool(&sndDvars.touchStreamFilesOnLoad, "snd_touchStreamFilesOnLoad", false, 0, 1, "Check whether stream sound files exist while loading");
    RegisterBool(&sndDvars.q3fs, "mss_q3fs", false, 32, 0, "Miles stream sounds use IWDS");
}

// jb_mp_s: 0x104035F0
bool SND_Init()
{
    SND_Printf(CON_CHANNEL_SOUND, "\n------- sound system initialization -------\n");
    SND_InitDvars();
    g_snd = {};
    g_snd.timescale = 1.0f;
    snd_enveffect_t *none = &g_snd.envEffects[SND_ENVEFFECTSPRIO_NONE];
    none->drylevel = 1.0f;
    none->drygoal = 1.0f;
    none->active = true;
    g_snd.effect = none;
    SND_LoadBusFile();
    g_snd.playbackIdNum = 1;
    g_snd.fadeVolume = 1.0f;
    g_snd.fadeGoal = 1.0f;
    for (auto &volumes : g_snd.busVolumes)
        for (int32_t i = 0; i < g_snd.busCount; ++i)
            volumes[i] = { 1.0f, 1.0f, 0.0f };
    g_snd.time = GetMilliseconds();
    g_snd.looptime = g_snd.time;
    g_snd.volume = sndDvars.volume.current.value * 0.75f;
    s_physicsSoundCount = 0;
    if (!SND_InitDriver())
        return false;
    g_snd.initialized = true;
    SND_AddCommands();
    SND_Printf(CON_CHANNEL_SOUND, "------- sound system successfully initialized -------\n");
    // The DLL starts the voice chat's two playback devices here (0x115F6078, 0x115F4D88). They are DirectSound's and
    // do not pass through the mixer, so there is no volume for them here.
    return true;
}

// jb_mp_s: 0x103FC8C0
void SND_Shutdown()
{
    if (!g_snd.initialized)
        return;
    SND_StopSounds(SND_STOP_ALL);
    SND_ShutdownDriver();
    g_snd = {};
    g_snd.effect = &g_snd.envEffects[SND_ENVEFFECTSPRIO_NONE];
    SND_RemoveCommands();
}

bool SND_IsInitialized()
{
    return g_snd.initialized;
}

// jb_mp_s: 0x102C1800, only its lines for sound
void SND_MapInit()
{
    SND_FadeAllSounds(1.0f, 0);
    SND_MapShutdown();
}

// jb_mp_s: 0x103FA2A0
void SND_MapShutdown()
{
    std::fill(std::begin(g_snd.zoneEmitters), std::end(g_snd.zoneEmitters), SndZoneEmitter{});
}

// ---------------------------------------------------------------------------------------------------------------------
// The overlay

// Wii: SND_GetSoundOverlay. jb_mp_s: 0x103FE050, with 0x103FAD40 (2D), 0x103FD5C0 (streams), 0x103FD960 (3D)
int32_t SND_GetSoundOverlay(snd_overlay_type_t type, snd_overlay_info_t *info, int32_t maxCount, int32_t *cpu)
{
    if (cpu)
        *cpu = g_snd.cpu;
    const int32_t first = type == SND_OVERLAY_2D ? 0 : type == SND_OVERLAY_3D ? SND_FIRST_3D_CHANNEL : SND_FIRST_STREAM_CHANNEL;
    const int32_t channels =
        type == SND_OVERLAY_2D ? SND_MAX_2D_CHANNELS : type == SND_OVERLAY_3D ? SND_MAX_3D_CHANNELS : SND_MAX_STREAM_CHANNELS;
    const int32_t count = std::min(channels, maxCount);
    for (int32_t i = 0; i < count; ++i)
    {
        const snd_channel_info_t *chaninfo = &g_snd.chaninfo[first + i];
        info[i].pszSampleName[0] = '\0';
        if (SND_IsChannelFree(first + i) || !chaninfo->isLoaded)
            continue;
        SND_GetAliasFileName(chaninfo->alias0, info[i].pszSampleName, sizeof(info[i].pszSampleName));
        snprintf(info[i].aliasName, sizeof(info[i].aliasName), "%s", chaninfo->alias0->aliasName);
        info[i].fPitch = (float)SND_GetChannelPlaybackRate(first + i) / (float)chaninfo->baserate;
        info[i].fBaseVolume = chaninfo->basevolume;
        info[i].fCurVolume = SND_GetChannelVolume(first + i);
        if (g_snd.volume != 0.0f)
            info[i].fCurVolume /= g_snd.volume;
        info[i].dist = -1;
        if (!SND_IsAliasSpatialized(chaninfo->alias0))
            continue;
        float org[3];
        SND_GetCurrent3DPosition(chaninfo->sndEnt, chaninfo->offset, org);
        info[i].dist = (int32_t)sqrtf(DistanceSquared(g_snd.listeners[SND_GetListenerIndexNearestToOrigin(org)].origin, org));
    }
    return count;
}

} // namespace qos
