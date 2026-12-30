// The voices on the base's mixer (src/win32/snd_mixer.h), which this only calls.

#include "snd_voice.h"

#include <win32/snd_mixer.h>

#include <algorithm>

namespace qos
{

static SndMixerVoice *Voice(void *voice)
{
    return (SndMixerVoice *)voice;
}

static const SndMixerVoice *Voice(const void *voice)
{
    return (const SndMixerVoice *)voice;
}

static bool Open(int32_t rate, bool stereo)
{
    return SND_MixerOpen(rate, stereo ? SND_MIXER_OUTPUT_SYSTEM : SND_MIXER_OUTPUT_MONO);
}

static void Close()
{
    SND_MixerClose();
}

static void Update(int32_t msec)
{
    SND_MixerUpdate(msec);
}

static int32_t GetSpeakerCount()
{
    return SND_MixerGetSpeakerCount();
}

static int32_t GetCpuPercent()
{
    return SND_MixerGetCpuPercent();
}

static void SetRoomType(int32_t roomType)
{
    SND_MixerSetRoomType(roomType);
}

// The mixer's levels stay at 1 and its speaker scales carry the gains.
static void SetOutput(void *voice, const SndVoiceOutput *output)
{
    static const int32_t speakers[SND_SPEAKER_COUNT] = {
        SND_MIXER_FRONT_LEFT,
        SND_MIXER_FRONT_RIGHT,
        SND_MIXER_FRONT_CENTER,
        SND_MIXER_LOW_FREQUENCY,
        SND_MIXER_BACK_LEFT,
        SND_MIXER_BACK_RIGHT,
    };
    // With one speaker the mixer does not look at the scales.
    float level = 1.0f;
    float wet = output->wet;
    if (SND_MixerGetSpeakerCount() == 1)
    {
        level = output->speakers[SND_SPEAKER_FRONT_CENTER];
        wet = level > 0.0f ? output->wet / level : 0.0f;
    }
    ::SND_VoiceSetSpeakerScales(Voice(voice), speakers, output->speakers, SND_SPEAKER_COUNT);
    ::SND_VoiceSetReverbLevels(Voice(voice), 1.0f, wet);
    ::SND_VoiceSetLevels(Voice(voice), level, level);
}

static void *CreateVoice()
{
    return ::SND_VoiceCreate();
}

static void *OpenStream(uint8_t *file, uint32_t size)
{
    return ::SND_VoiceOpenStream(file, size);
}

static void DestroyVoice(void *voice)
{
    ::SND_VoiceDestroy(Voice(voice));
}

static void SetSound(void *voice, const SndPcm *sound)
{
    const SndMixerSound mixerSound = { sound->samples, sound->frameCount, sound->rate, sound->channels, 16 };
    ::SND_VoiceSetSound(Voice(voice), &mixerSound);
}

static void Resume(void *voice)
{
    ::SND_VoiceResume(Voice(voice));
}

static void Stop(void *voice)
{
    ::SND_VoiceStop(Voice(voice));
}

static void End(void *voice)
{
    ::SND_VoiceEnd(Voice(voice));
}

static bool IsDone(const void *voice)
{
    return ::SND_VoiceIsDone(Voice(voice));
}

static uint32_t GetChannels(const void *voice)
{
    return ::SND_VoiceGetChannels(Voice(voice));
}

static int32_t GetRate(const void *voice)
{
    return ::SND_VoiceGetRate(Voice(voice));
}

static void SetRate(void *voice, int32_t rate)
{
    ::SND_VoiceSetRate(Voice(voice), rate);
}

static void SetLooping(void *voice, bool looping)
{
    ::SND_VoiceSetLoopCount(Voice(voice), looping ? 0 : 1);
}

static void GetMsPosition(const void *voice, int32_t *total, int32_t *current)
{
    ::SND_VoiceGetMsPosition(Voice(voice), total, current);
}

static void SetMsPosition(void *voice, int32_t msec)
{
    ::SND_VoiceSetMsPosition(Voice(voice), msec);
}

static void SetEq(void *voice, const SndEqBand *bands)
{
    ::SndEqParams params[SND_EQ_SET_COUNT][SND_EQ_BAND_COUNT] = {};
    static_assert(SND_EQ_BAND_COUNT == SND_EQ_BANDS);
    bool enabled = false;
    for (int32_t i = 0; i < SND_EQ_BANDS; ++i)
    {
        params[0][i] = { bands[i].type, bands[i].gain, bands[i].freq, bands[i].q, bands[i].enabled };
        enabled |= bands[i].enabled;
    }
    ::SND_VoiceSetEq(Voice(voice), enabled ? params : nullptr, 1.0f);
}

const SndVoiceBackend &SND_GetMixerBackend()
{
    static const SndVoiceBackend backend = {
        Open,
        Close,
        Update,
        GetSpeakerCount,
        GetCpuPercent,
        SetRoomType,
        CreateVoice,
        OpenStream,
        DestroyVoice,
        SetSound,
        Resume,
        Stop,
        End,
        IsDone,
        GetChannels,
        GetRate,
        SetRate,
        SetLooping,
        GetMsPosition,
        SetMsPosition,
        SetOutput,
        SetEq,
    };
    return backend;
}

} // namespace qos
