#pragma once

#include "snd_public.h"
#include "snd_voice.h"

namespace qos
{

// The channel table: 2D, 3D and streamed sounds each have a part. The first two streams are the music tracks.
constexpr int32_t SND_MAX_2D_CHANNELS = 8;
constexpr int32_t SND_MAX_3D_CHANNELS = 32;
constexpr int32_t SND_MAX_STREAM_CHANNELS = 13;
constexpr int32_t SND_FIRST_3D_CHANNEL = SND_MAX_2D_CHANNELS;
constexpr int32_t SND_FIRST_STREAM_CHANNEL = SND_FIRST_3D_CHANNEL + SND_MAX_3D_CHANNELS;
constexpr int32_t SND_FIRST_FREE_STREAM_CHANNEL = SND_FIRST_STREAM_CHANNEL + SND_MUSIC_TRACK_COUNT;
constexpr int32_t SND_MAX_CHANNELS = SND_FIRST_STREAM_CHANNEL + SND_MAX_STREAM_CHANNELS;
static_assert(SND_MAX_CHANNELS == 53);

constexpr int32_t SND_GROUP_COUNT = 5;
constexpr int32_t SND_MAX_LENGTH_NOTIFIES = 4;
constexpr int32_t SND_MAX_ZONE_EMITTERS = 64;
constexpr int32_t SND_MAX_FX_SOUNDS = 32;
constexpr int32_t SND_MAX_PHYSICS_SOUNDS = 32;
constexpr int32_t ET_ZONE_EMITTER = 19;

// jb_mp_s: 0x106FB430, 148 bytes each
struct snd_channel_info_t
{
    bool isLoaded; // SFLS_LOADED (2) in the DLL, which has no other state in use
    int32_t srcChannelCount;
    int32_t baserate;
    int32_t endtime;
    int32_t sndEnt;
    int32_t bus;
    int32_t startDelay;
    int32_t startTime;
    int32_t looptime;
    int32_t totalMsec;
    int32_t playbackId;
    SndLengthNotify lengthNotifyFunction[SND_MAX_LENGTH_NOTIFIES];
    void *lengthNotifyData[SND_MAX_LENGTH_NOTIFIES];
    float basevolume;
    float goalvolume;
    float goalrate;
    float pitch;
    const snd_alias_t *alias0;
    const snd_alias_t *alias1;
    int32_t aliasIndex0; // between DB_SaveSounds and DB_LoadSounds
    int32_t aliasIndex1;
    float lerp;
    float org[3];
    float offset[3]; // in the space of the entity
    bool paused;
    bool master[SND_GROUP_COUNT];
    snd_alias_system_t system;
};

struct snd_listener
{
    float origin[3];
    float axis[3][3];
    int32_t clientNum;
    bool active;
};

// jb_mp_s: 0x106F8A2C, 84 bytes each
enum snd_voicelimit_t : int32_t
{
    SND_VOICELIMIT_SOFTEST = 0,
    SND_VOICELIMIT_OLDEST = 1,
    SND_VOICELIMIT_REJECT = 2,
};
struct snd_bus_t
{
    char name[SND_MAX_BUS_NAME + 1];
    char shockName[SND_MAX_BUS_NAME + 1];
    int32_t maxVoices;
    int32_t voiceCount;
    bool restricted; // an entity plays one sound on it
    bool pausable;
    bool timescaled;
    bool fullDryLevel; // parsed, but not used by the DLL: its dry level is always full
    bool muted;        // never set by the DLL
    bool isMusic;
    snd_voicelimit_t voiceLimit;
};

struct snd_busvolume_t
{
    float volume;
    float goalvolume;
    float goalrate;
};

struct snd_enveffect_t
{
    int32_t roomtype;
    float drylevel;
    float drygoal;
    float dryrate;
    float wetlevel;
    float wetgoal;
    float wetrate;
    bool active;
};

struct SndZoneEmitterPoint
{
    bool isEntity;
    int32_t entNum;
    float origin[3];
};
// jb_mp_s: 0x106FD2E4, 1292 bytes each. A sound that comes from the nearest of several places. Nothing in the
// multiplayer DLL fills these.
struct SndZoneEmitter
{
    char targetname[64]; // a script string in the DLL
    int32_t pointCount;
    // The DLL compares the distance to these many when a sound starts. The meaning of the second count is not known.
    int32_t unknown_008;
    SndZoneEmitterPoint points[64];
};

struct SndGlobals
{
    bool initialized;
    bool paused;
    int32_t playbackIdNum;
    int32_t playbackRate;
    float timescale;
    int32_t pausetime;
    int32_t cpu;

    float volume; // of the voices: snd_volume and the fade
    float fadeVolume;
    float fadeGoal;
    float fadeRate;
    snd_busvolume_t busVolumes[SND_BUSVOLPRIO_COUNT][SND_MAX_BUSES];
    float slaveLerp[SND_GROUP_COUNT];
    snd_enveffect_t envEffects[SND_ENVEFFECTSPRIO_COUNT];
    snd_enveffect_t *effect;

    snd_listener listeners[SND_MAX_LISTENERS];
    // The second listener only hears what is this near; the DLL never sets it.
    int32_t secondListenerRadius;
    int32_t time;
    int32_t looptime;

    int32_t busCount;
    snd_bus_t buses[SND_MAX_BUSES];
    snd_channel_info_t chaninfo[SND_MAX_CHANNELS];
    SndEqBand eq[SND_EQ_BANDS][SND_MAX_BUSES];
    SndZoneEmitter zoneEmitters[SND_MAX_ZONE_EMITTERS];
};
extern SndGlobals g_snd;
extern SndHost g_sndHost;

struct SndDvars
{
    SndDvar errorOnMissing;
    SndDvar khz;
    SndDvar bits;
    SndDvar stereo;
    SndDvar volume;
    SndDvar musicvolume;
    SndDvar slaveFadeTime;
    SndDvar enable2D;
    SndDvar enable3D;
    SndDvar enableStream;
    SndDvar enableReverb;
    SndDvar enableEq; // not read by the DLL
    SndDvar levelFadeTime;
    SndDvar drawEqEnts;
    SndDvar draw3D;
    SndDvar touchStreamFilesOnLoad;
    SndDvar q3fs; // mss_q3fs
};
extern SndDvars sndDvars;

// jb_mp_s: the struct SND_PlaySoundAlias fills for the start functions, 68 bytes
struct SndStartAliasInfo
{
    const snd_alias_t *alias0;
    const snd_alias_t *alias1;
    float lerp;
    int32_t sndEnt;
    float org[3];
    float volume;
    float goalvolume;
    float goalrate;
    float pitch;
    int32_t timeshift;
    float fraction;
    int32_t startDelay;
    bool master[SND_GROUP_COUNT];
    snd_alias_system_t system;
};

struct snd_save_2D_sample_t
{
    float fraction;
    float pitch;
    float volume;
    float pan;
};
struct snd_save_3D_sample_t
{
    float fraction;
    float pitch;
    float volume;
    float org[3];
};
struct snd_save_stream_t
{
    float fraction;
    int32_t rate;
    float basevolume;
    float volume;
    float pan;
    float org[3];
};

extern const char *const snd_roomStrings[];
extern const char *const snd_eqTypeStrings[];

void SND_Printf(int32_t channel, const char *fmt, ...);
void SND_DPrintf(int32_t channel, const char *fmt, ...);
void SND_PrintWarning(int32_t channel, const char *fmt, ...);
void SND_PrintError(const char *fmt, ...); // Com_PrintError on the sound channel
[[noreturn]] void SND_Error(const char *fmt, ...);
bool SND_NamesEqual(const char *a, const char *b); // without case
float SND_Random();                                // 0 to just under 1, the C library's
const char *SND_GetAliasFileName(const snd_alias_t *alias, char *name, int32_t size); // "dir\name"

// snd.cpp
int32_t SND_PlaySoundAliasInternal(const snd_alias_t *alias0, const snd_alias_t *alias1, float lerp, int32_t sndEnt, const float *org,
    int32_t timeshift, int32_t fadetime, bool asMaster, snd_alias_system_t system);
bool SND_ValidateSoundAliasBlend(const snd_alias_t *alias0, const snd_alias_t *alias1, bool report);
bool SND_IsChannelFree(int32_t channel);
bool SND_IsStreamChannel(int32_t channel);
bool SND_Is3DChannel(int32_t channel);
void SND_StopChannel(int32_t channel);
void SND_StopChannelAndPlayChainAlias(int32_t channel);
int32_t SND_FindFree2DChannel(const SndStartAliasInfo *info, int32_t bus);
int32_t SND_FindFree3DChannel(const SndStartAliasInfo *info, int32_t bus);
int32_t SND_FindFreeStreamChannel(const SndStartAliasInfo *info, int32_t bus);
int32_t SND_StartAliasStream(const SndStartAliasInfo *info, int32_t *pChannel);
int32_t SND_StartAliasSample(const SndStartAliasInfo *info, int32_t *pChannel);
void SND_SetChannelInfo(int32_t channel, const SndStartAliasInfo *info);
void SND_SetSoundFileChannelInfo(int32_t channel, int32_t srcChannelCount, int32_t baserate, int32_t totalMsec, int32_t startMsec);
void SND_ResetChannelInfo(int32_t channel);
int32_t SND_AcquirePlaybackId(int32_t channel, int32_t totalMsec);
int32_t SND_SetPlaybackIdNotPlayed(int32_t channel);
void SND_AddVoice(int32_t bus);
bool SND_UpdateGoalVolume(int32_t channel, int32_t frametime); // false: it was stopped
void SND_GetCurrent3DPosition(int32_t sndEnt, const float *offset, float *org);
int32_t SND_GetListenerIndexNearestToOrigin(const float *origin);
float SND_Attenuate(const SndCurve *curve, float radius, float mindist, float maxdist);
float SND_GetLerpedSlavePercentage(const snd_alias_t *alias);
float SND_CalculateFinalBusVolume(const snd_alias_t *alias);
float SND_GetBusTimescale(int32_t bus);
float SND_GetReverbLevel(const snd_alias_t *alias);
void SND_GetZoneEmitterPoint(const SndZoneEmitter *emitter, int32_t index, float *origin);
SndZoneEmitter *SND_GetZoneEmitter(int32_t sndEnt);
void SND_PauseSounds();
void SND_UnpauseSounds();
void SND_InitDvars();
int32_t SND_RoomtypeFromString(const char *string);

// snd_bus.cpp
void SND_LoadBusFile();
void SND_ParseBusFile(const char *text);
void SND_AddCommands();
void SND_RemoveCommands();

// snd_draw.cpp
void DebugDrawWorldSounds(int32_t mode);

// snd_driver.cpp
bool SND_InitDriver();
void SND_ShutdownDriver();
void SND_DriverPostUpdate();
void SND_SetRoomtype(int32_t roomtype);
bool SND_IsStreamChannelOpen(int32_t channel);
void SND_Stop2DChannel(int32_t channel);
void SND_Stop3DChannel(int32_t channel);
void SND_StopStreamChannel(int32_t channel);
void SND_PauseChannel(int32_t channel);
void SND_ResumeChannel(int32_t channel);
int32_t SND_StartAlias2DSample(SndStartAliasInfo info, int32_t *pChannel);
int32_t SND_StartAlias3DSample(SndStartAliasInfo info, int32_t *pChannel);
int32_t SND_StartAliasStreamOnChannel(SndStartAliasInfo info, int32_t channel);
int32_t SND_GetChannelLength(int32_t channel);
int32_t SND_GetChannelPlaybackRate(int32_t channel);
void SND_SetChannelPlaybackRate(int32_t channel, int32_t rate);
float SND_GetChannelVolume(int32_t channel); // the levels as set, with the master volume
void SND_SetChannelReverbLevel(int32_t channel, float wet);
void SND_Set3DPosition(int32_t channel, const float *org);
void SND_Update2DChannel(int32_t channel, int32_t frametime);
void SND_Update3DChannel(int32_t channel, int32_t frametime);
void SND_UpdateStreamChannel(int32_t channel, int32_t frametime);
void SND_SetEqParams(int32_t bus, int32_t eqIndex, int32_t band, SND_EQTYPE type, float gain, float freq, float q);
void SND_DisableEq(int32_t bus, int32_t eqIndex, int32_t band);
void SND_PrintEqParams();
void SND_Get2DChannelSaveInfo(int32_t channel, snd_save_2D_sample_t *info);
void SND_Get3DChannelSaveInfo(int32_t channel, snd_save_3D_sample_t *info);
void SND_GetStreamChannelSaveInfo(int32_t channel, snd_save_stream_t *info);
void SND_Set2DChannelFromSaveInfo(int32_t channel, const snd_save_2D_sample_t *info);
void SND_SetStreamChannelFromSaveInfo(int32_t channel, const snd_save_stream_t *info);

} // namespace qos
