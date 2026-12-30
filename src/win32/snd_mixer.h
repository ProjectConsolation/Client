#pragma once

#include <cstdint>

struct IXAudio2;
struct SndMixerVoice;

enum SndMixerOutput : int32_t
{
    SND_MIXER_OUTPUT_SYSTEM,
    SND_MIXER_OUTPUT_MONO,
    SND_MIXER_OUTPUT_STEREO,
    SND_MIXER_OUTPUT_QUAD,
    SND_MIXER_OUTPUT_51,
};

enum SndMixerSpeaker : int32_t
{
    SND_MIXER_FRONT_LEFT,
    SND_MIXER_FRONT_RIGHT,
    SND_MIXER_FRONT_CENTER,
    SND_MIXER_LOW_FREQUENCY,
    SND_MIXER_BACK_LEFT,
    SND_MIXER_BACK_RIGHT,
    SND_MIXER_SPEAKER_COUNT,
};

struct SndMixerSound
{
    const void *data;
    uint32_t frameCount;
    uint32_t rate;
    uint32_t channels;
    uint32_t bits;
};

constexpr int32_t SND_EQ_SET_COUNT = 2;
constexpr int32_t SND_EQ_BAND_COUNT = 3;

struct SndEqParams
{
    int32_t type;
    float gain;
    float freq;
    float q;
    bool enabled;
};
static_assert(sizeof(SndEqParams) == 0x14);

bool SND_MixerOpen(int32_t rate, SndMixerOutput output);
void SND_MixerClose();

void SND_MixerUpdate(int32_t msec);
int32_t SND_MixerGetSpeakerCount();
int32_t SND_MixerGetCpuPercent();
void SND_MixerSetRoomType(int32_t roomType);

void SND_MixerRender(float *dry, float *wet, uint32_t frameCount);

SndMixerVoice *SND_VoiceCreate();

SndMixerVoice *SND_VoiceOpenStream(uint8_t *file, uint32_t fileSize);
void SND_VoiceDestroy(SndMixerVoice *voice);

void SND_VoiceSetSound(SndMixerVoice *voice, const SndMixerSound *sound);
void SND_VoiceResume(SndMixerVoice *voice);
void SND_VoiceStop(SndMixerVoice *voice);
void SND_VoiceEnd(SndMixerVoice *voice);
bool SND_VoiceIsDone(const SndMixerVoice *voice);
uint32_t SND_VoiceGetChannels(const SndMixerVoice *voice);

void SND_VoiceSetLevels(SndMixerVoice *voice, float left, float right);

void SND_VoiceSetSpeakerScales(SndMixerVoice *voice, const int32_t *speakers, const float *scales, int32_t count);
void SND_VoiceSetReverbLevels(SndMixerVoice *voice, float dry, float wet);

void SND_VoiceSetRate(SndMixerVoice *voice, int32_t rate);
int32_t SND_VoiceGetRate(const SndMixerVoice *voice);
void SND_VoiceSetLoopCount(SndMixerVoice *voice, int32_t count);
void SND_VoiceSetMsPosition(SndMixerVoice *voice, int32_t msec);
void SND_VoiceGetMsPosition(const SndMixerVoice *voice, int32_t *totalMsec, int32_t *currentMsec);

void SND_VoiceSetEq(SndMixerVoice *voice, const SndEqParams (*eq)[SND_EQ_BAND_COUNT], float lerp);
