#pragma once

// The sound system of jb_mp_s.dll: src/snd.cpp and src/win32/snd_driver.cpp of the original, with the parts of
// universal/com_sndalias.cpp that play needs. Names are those of the Wii build. Main thread only.

#include <database/zone/load_weapon.h>

#include <cstdint>

namespace qos
{

constexpr int32_t SND_MAX_BUSES = 128;
constexpr int32_t SND_MAX_BUS_NAME = 32;
constexpr int32_t SND_MAX_LISTENERS = 2;
constexpr int32_t SND_MUSIC_TRACK_COUNT = 2;

// Not an entity: the sound stays where it was started.
constexpr int32_t SND_NO_ENTITY = 0xFFFF;
constexpr int32_t SND_ENTITY_WORLD = 1022;

constexpr int32_t CON_CHANNEL_SOUND = 9;

constexpr int32_t SNDALIASFLAG_GROUP_SHIFT = 3; // the groups a sound is master or slave of
constexpr int32_t SNDALIASFLAG_GROUP_MASK = 0x1F;
constexpr int32_t SNDALIASFLAG_TYPE_SHIFT = 8;
constexpr int32_t SNDALIASFLAG_TYPE_MASK = 3;
constexpr int32_t SNDALIASFLAG_PRIORITY_SHIFT = 10;
constexpr int32_t SNDALIASFLAG_PRIORITY_MASK = 0x1F;

inline int32_t SND_GetAliasBus(const snd_alias_t *alias)
{
    return alias->flags >> SNDALIASFLAG_BUS_SHIFT & SNDALIASFLAG_BUS_MASK;
}
inline snd_alias_type_t SND_GetAliasType(const snd_alias_t *alias)
{
    return (snd_alias_type_t)(alias->flags >> SNDALIASFLAG_TYPE_SHIFT & SNDALIASFLAG_TYPE_MASK);
}
inline int32_t SND_GetAliasPriority(const snd_alias_t *alias)
{
    return alias->flags >> SNDALIASFLAG_PRIORITY_SHIFT & SNDALIASFLAG_PRIORITY_MASK;
}
inline int32_t SND_GetAliasGroups(const snd_alias_t *alias)
{
    return alias->flags >> SNDALIASFLAG_GROUP_SHIFT & SNDALIASFLAG_GROUP_MASK;
}
inline bool SND_IsAliasLooping(const snd_alias_t *alias)
{
    return alias->flags & SNDALIASFLAG_LOOPING;
}
inline bool SND_IsAliasSpatialized(const snd_alias_t *alias)
{
    return alias->flags & SNDALIASFLAG_SPATIALIZED;
}

// SND_StopSounds: what goes on.
enum snd_stopsounds_arg_t : int32_t
{
    SND_STOP_ALL = 0,
    SND_KEEP_REVERB = 1,
    SND_KEEP_MUSIC = 2,
    SND_STOP_STREAMED = 4, // loaded sounds go on
    SND_KEEP_BUS_VOLUMES = 8,
};

// Who starts a sound. Only SND_SYSTEM_CGAME sounds are saved.
enum snd_alias_system_t : int32_t
{
    SND_SYSTEM_UI = 0,
    SND_SYSTEM_CGAME = 1,
};

// Names at 0x103FF180.
enum snd_enveffectsprio_t : int32_t
{
    SND_ENVEFFECTSPRIO_NONE = 0,
    SND_ENVEFFECTSPRIO_LEVEL = 1,
    SND_ENVEFFECTSPRIO_SHELLSHOCK = 2,
    SND_ENVEFFECTSPRIO_COUNT = 3,
};

// The volumes of a bus are the product of these.
constexpr int32_t SND_BUSVOLPRIO_SHELLSHOCK = 6;
constexpr int32_t SND_BUSVOLPRIO_COUNT = 7;

enum SndDvarType : int32_t
{
    SND_DVAR_BOOL,
    SND_DVAR_INT,
    SND_DVAR_FLOAT,
    SND_DVAR_ENUM,
};

struct SndDvar
{
    const char *name;
    SndDvarType type;
    uint16_t flags;
    uint16_t flags2; // the DLL ors these into the second flag word
    const char *description;
    union
    {
        bool enabled;
        int32_t integer;
        float value;
    } current;
    float min, max;            // int and float
    const char *const *values; // enum, ends with null
    bool modified;
};

using SndCommandFunction = void (*)(int32_t argc, const char *const *argv);

// What the sound system needs from the rest of the engine. Without a function it does the sensible least.
struct SndHost
{
    void (*print)(int32_t channel, const char *text) = nullptr;
    void (*printDeveloper)(int32_t channel, const char *text) = nullptr; // Com_DPrintf
    void (*printWarning)(int32_t channel, const char *text) = nullptr;
    void (*printError)(int32_t channel, const char *text) = nullptr;
    // Com_Error(ERR_DROP). Must not return.
    void (*error)(const char *text) = nullptr;

    // Registers the dvar with the engine, sets current, and keeps it and modified up to date.
    void (*registerDvar)(SndDvar *dvar) = nullptr;
    void (*addCommand)(const char *name, SndCommandFunction function) = nullptr;
    void (*removeCommand)(const char *name) = nullptr;

    int32_t (*milliseconds)() = nullptr; // Sys_Milliseconds
    // com_fixedtime when it is not 0, else com_timescale (0x103FAEC0).
    float (*getTimescale)() = nullptr;
    // The device is lost while the program is in the background, or cl_paused is set (0x103FB5E0).
    bool (*isPaused)() = nullptr;
    // clients[0].active: reverb and bus volumes only change in a game.
    bool (*isClientActive)() = nullptr;

    // The place of an entity as the client draws it (cg_entities lerpOrigin and lerpAngles). Default: the world's.
    void (*getEntityOrientation)(int32_t sndEnt, float *origin, float (*axis)[3]) = nullptr;
    int32_t (*getEntityType)(int32_t sndEnt) = nullptr;
    const char *(*getEntityTargetname)(int32_t sndEnt) = nullptr; // null: it has none

    // The folder with main\ and zone\, without a trailing slash.
    const char *(*getGameFolder)() = nullptr;
    // loc_language: the index into the languages of SoundFile.
    int32_t (*getLanguage)() = nullptr;
    // Reads "sound/..." from the search paths into malloc'd memory. Null when there is no such file.
    uint8_t *(*loadFile)(const char *name, uint32_t *size) = nullptr;

    // CL_SubtitlePrint at the width of cg_subtitleWidthStandard or cg_subtitleWidthWidescreen, and cg_subtitleMinTime.
    void (*printSubtitle)(const char *text, int32_t msec) = nullptr;
    float (*getSubtitleMinTime)() = nullptr; // seconds

    // For snd_draw3D. colors are RGBA, frames is how long it stays.
    void (*addDebugLine)(const float *start, const float *end, const float *color, int32_t frames) = nullptr;
    void (*addDebugString)(const float *origin, const float *color, float scale, const char *text, int32_t frames) = nullptr;
};
void SND_SetHost(const SndHost &host);

// universal/com_sndalias.cpp
const snd_alias_list_t *Com_FindSoundAlias(const char *name); // null when there is none
const snd_alias_t *Com_PickSoundAliasFromList(const snd_alias_list_t *list);
const snd_alias_t *Com_PickSoundAlias(const char *name);
bool Com_AliasNameRefersToSingleAlias(const char *name);
float Com_GetVolumeFalloffCurveValue(const SndCurve *curve, float fraction);
const snd_alias_t *SND_GetAliasWithOffset(const char *name, int32_t offset);
int32_t SND_GetAliasOffset(const snd_alias_t *alias);

// Life
bool SND_Init();
void SND_Shutdown();
bool SND_IsInitialized();
void SND_Update();
void SND_StopSounds(int32_t which); // snd_stopsounds_arg_t
void SND_MapInit();     // the sound part of CG_Init's reset (0x102C1800): fade in, no zone emitters
void SND_MapShutdown(); // forgets the zone emitters

// Playing. The result is a playback id: -1 when it did not play, 0 for a looping sound.
int32_t SND_PlaySoundAlias(const snd_alias_t *alias, int32_t sndEnt, const float *org, int32_t timeshift, snd_alias_system_t system);
int32_t SND_PlaySoundAliasAsMaster(const snd_alias_t *alias, int32_t sndEnt, const float *org, int32_t timeshift, snd_alias_system_t system);
int32_t SND_FadeInSoundAlias(const snd_alias_t *alias, int32_t sndEnt, const float *org, int32_t timeshift, int32_t fadetime, snd_alias_system_t system);
// Two aliases of the same file with other volumes and pitches; lerp 1 is alias1. Reports the ones that do not fit.
int32_t SND_PlayBlendedSoundAliases(const snd_alias_t *alias0, const snd_alias_t *alias1, float lerp, int32_t sndEnt, const float *org, int32_t timeshift, snd_alias_system_t system);
int32_t SND_PlayLocalSoundAlias(int32_t localClientNum, const snd_alias_t *alias, snd_alias_system_t system);
int32_t SND_PlayLocalSoundAliasByName(int32_t localClientNum, const char *name, snd_alias_system_t system);
void SND_StopSoundAlias(int32_t sndEnt, const char *aliasName);
void SND_StopSoundBus(int32_t sndEnt, const char *busName);
// A looping sound must be played again each frame. Before the frame's sounds are started this ends the others.
void SND_StopOldLoopingSounds();

// Music has two tracks of its own, so one can fade in while the other fades out.
void SND_PlayMusicAlias(int32_t localClientNum, const snd_alias_t *alias, int32_t track, int32_t fadetime, snd_alias_system_t system);
void SND_StopMusic(int32_t track, int32_t fadetime);

// Sounds of effects are kept, and started together once a frame.
void SND_InitFXSounds();
void SND_AddPlayFXSoundAlias(const snd_alias_t *alias, int32_t sndEnt, const float *org);
void SND_PlayFXSounds();
// The same for physics, from any thread.
void SND_AddPhysicsSound(const snd_alias_list_t *list, const float *org);

// The length of a started sound. False when it is over or was never played; 0 for looping and unplayed sounds.
bool SND_GetKnownLength(int32_t playbackId, int32_t *msec);
using SndLengthNotify = void (*)(int32_t msec, void *data);
bool SND_AddLengthNotify(int32_t playbackId, void *data, SndLengthNotify notify);

// How the client game plays: picks the alias and shows its subtitle for as long as it lasts. The DLL also asks
// CG_ShouldPlaySoundOnLocalClient (0x102BC8F0), which is always true with one local client.
int32_t CG_PlaySoundAlias(int32_t sndEnt, const float *org, const snd_alias_list_t *list);
int32_t CG_PlaySoundAliasByName(int32_t sndEnt, const float *org, const char *name);
int32_t CG_PlaySoundAliasAsMasterByName(int32_t sndEnt, const float *org, const char *name);
int32_t CG_FadeInSoundAliasByName(int32_t sndEnt, const float *org, int32_t fadetime, const char *name);
void CG_StopSoundAlias(int32_t sndEnt, const snd_alias_list_t *list);

// Listeners
void SND_SetListener(int32_t localClientNum, int32_t clientNum, const float *origin, const float (*axis)[3]);
void SND_DisconnectListener(int32_t localClientNum);
bool SND_AnyActiveListeners();

// Volumes and effects
void SND_FadeAllSounds(float volume, int32_t fadetime);
int32_t SND_GetBusCount();
const char *SND_GetBusName(int32_t bus);
const char *SND_GetBusShockName(int32_t bus);
int32_t SND_GetBusFromName(const char *name); // -1: unknown
void SND_SetBusVolumes(int32_t priority, const float *volumes, int32_t fadetime); // SND_GetBusCount() volumes
void SND_DeactivateBusVolumes(int32_t priority, int32_t fadetime);
void SND_SetEnvironmentEffects(int32_t priority, const char *roomstring, float drylevel, float wetlevel, int32_t fademsec);
void SND_DeactivateEnvironmentEffects(int32_t priority, int32_t fademsec);

// Around a zone change (DBHooks::beginArchive and endArchive): the playing sounds keep their place in their lists,
// which may move. A stock map change stops all sounds before.
void DB_SaveSounds();
void DB_LoadSounds();

// Saved games
struct SndArchive
{
    virtual ~SndArchive() = default;
    virtual void WriteData(const void *data, int32_t size) = 0;
    virtual void ReadData(void *data, int32_t size) = 0;
    void WriteString(const char *string);
    void ReadString(char *string, int32_t size);
};
void SND_Save(SndArchive *archive);
void SND_Restore(SndArchive *archive);

// CG_DrawSoundOverlay
enum snd_overlay_type_t : int32_t
{
    SND_OVERLAY_3D = 0,
    SND_OVERLAY_STREAM = 1,
    SND_OVERLAY_2D = 2,
};
struct snd_overlay_info_t
{
    char pszSampleName[128]; // empty: the channel is free
    char aliasName[64];
    float fBaseVolume;
    float fCurVolume;
    int32_t dist; // -1: not in 3D
    float fPitch;
};
int32_t SND_GetSoundOverlay(snd_overlay_type_t type, snd_overlay_info_t *info, int32_t maxCount, int32_t *cpu);

} // namespace qos
