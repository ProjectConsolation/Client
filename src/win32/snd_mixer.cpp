#include "snd_mixer.h"

#include <sound/snd_voice.h>

#include <universal/q_shared.h>

#include <minimp3/minimp3.h>

#include <Windows.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <XAudio2.h>
#include <XAudio2fx.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#undef min
#undef max

constexpr uint32_t OUTPUT_BUFFER_COUNT = 4;
constexpr uint32_t MAX_BLOCK_FRAMES = 480;
constexpr uint32_t MAX_RATE_RATIO = 16;
constexpr uint32_t MP3_SEEK_PREROLL = 10;
constexpr uint32_t VOICE_TAIL_FRAMES = 4;
constexpr float PI = 3.14159265358979f;

class CriticalSectionLock
{
public:
    explicit CriticalSectionLock(CRITICAL_SECTION *section) : section_(section) { EnterCriticalSection(section_); }
    ~CriticalSectionLock() { LeaveCriticalSection(section_); }
    CriticalSectionLock(const CriticalSectionLock &) = delete;
    CriticalSectionLock &operator=(const CriticalSectionLock &) = delete;

private:
    CRITICAL_SECTION *section_;
};

struct MixLock
{
    CRITICAL_SECTION section;
    MixLock() { InitializeCriticalSection(&section); }
};

static MixLock s_mixLock;

enum class VoiceState
{
    Done,
    Stopped,
    Playing,
};

struct Biquad
{
    float b0, b1, b2, a1, a2;
};

struct Mp3Stream
{
    uint8_t *file = nullptr;
    uint32_t fileSize = 0;
    std::vector<uint32_t> frameOffsets;
    uint32_t samplesPerFrame = 0;
    uint32_t skipSamples = 0;
    uint32_t decodedFrame = UINT32_MAX;
    mp3dec_t decoder;
    int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    uint32_t pcmChannels = 0;
    uint32_t pcmSamples = 0;
};

struct SndMixerVoice
{
    VoiceState state = VoiceState::Done;
    SndMixerSound sound = {};
    uint8_t *file = nullptr;
    Mp3Stream *mp3 = nullptr;
    uint32_t cursor = 0;
    int32_t loopCount = 1;
    int32_t rate = 0;
    float left = 1.0f;
    float right = 1.0f;
    float dry = 1.0f;
    float wet = 0.0f;
    float scales[SND_MIXER_SPEAKER_COUNT];
    bool is3D = false;
    float position[3] = {};

    bool hasEq = false;
    float eqLerp = 1.0f;
    SndEqParams eq[SND_EQ_SET_COUNT][SND_EQ_BAND_COUNT] = {};
    Biquad biquads[SND_EQ_SET_COUNT][SND_EQ_BAND_COUNT] = {};
    float biquadState[SND_EQ_SET_COUNT][2][SND_EQ_BAND_COUNT][2] = {};

    float history[2][4] = {};
    uint64_t phase = 0;
    uint32_t tailFrames = 0;

    bool gainsValid = false;
    float dryGains[2][SND_MIXER_SPEAKER_COUNT] = {};
    float wetGains[2][2] = {};

    SndMixerVoice() { std::fill(std::begin(scales), std::end(scales), 1.0f); }
    ~SndMixerVoice()
    {
        delete mp3;
        free(file);
    }
};

static std::vector<SndMixerVoice *> s_voices;
static int32_t s_rate = 44100;
static int32_t s_speakerCount = 2;
static int32_t s_roomType = 0;
static std::atomic<int32_t> s_cpuPercent;

static void DecodeMp3Frame(Mp3Stream *mp3, uint32_t frameIndex)
{
    const uint32_t offset = mp3->frameOffsets[frameIndex];
    mp3dec_frame_info_t info;
    mp3->pcmSamples = (uint32_t)mp3dec_decode_frame(
        &mp3->decoder, mp3->file + offset, (int)(mp3->fileSize - offset), mp3->pcm, &info);
    mp3->pcmChannels = (uint32_t)info.channels;
    mp3->decodedFrame = frameIndex;
}

static void SelectMp3Frame(Mp3Stream *mp3, uint32_t frameIndex)
{
    if (mp3->decodedFrame == frameIndex)
        return;
    if (frameIndex == 0 || mp3->decodedFrame != frameIndex - 1)
    {
        mp3dec_init(&mp3->decoder);
        for (uint32_t i = frameIndex > MP3_SEEK_PREROLL ? frameIndex - MP3_SEEK_PREROLL : 0; i < frameIndex; ++i)
            DecodeMp3Frame(mp3, i);
    }
    DecodeMp3Frame(mp3, frameIndex);
}

static uint32_t ReadMp3(Mp3Stream *mp3, uint32_t cursor, float *const out[2], uint32_t channelCount, uint32_t frameCount)
{
    const uint32_t sample = cursor + mp3->skipSamples;
    const uint32_t frameIndex = sample / mp3->samplesPerFrame;
    const uint32_t first = sample % mp3->samplesPerFrame;
    const uint32_t count = std::min(frameCount, mp3->samplesPerFrame - first);
    if (frameIndex >= mp3->frameOffsets.size())
    {
        for (uint32_t channel = 0; channel < channelCount; ++channel)
            std::fill_n(out[channel], count, 0.0f);
        return count;
    }

    SelectMp3Frame(mp3, frameIndex);
    for (uint32_t channel = 0; channel < channelCount; ++channel)
    {
        const uint32_t source = std::min(channel, std::max(mp3->pcmChannels, 1u) - 1);
        for (uint32_t i = 0; i < count; ++i)
            out[channel][i] = first + i < mp3->pcmSamples ? mp3->pcm[(first + i) * mp3->pcmChannels + source] / 32768.0f : 0.0f;
    }
    return count;
}

static uint32_t ReadPcm(const SndMixerSound &sound, uint32_t cursor, float *const out[2], uint32_t frameCount)
{
    const uint32_t count = std::min(frameCount, sound.frameCount - cursor);
    for (uint32_t channel = 0; channel < sound.channels; ++channel)
    {
        if (sound.bits == 16)
        {
            const int16_t *in = (const int16_t *)sound.data + (size_t)cursor * sound.channels + channel;
            for (uint32_t i = 0; i < count; ++i)
                out[channel][i] = in[i * sound.channels] / 32768.0f;
        }
        else
        {
            const uint8_t *in = (const uint8_t *)sound.data + (size_t)cursor * sound.channels + channel;
            for (uint32_t i = 0; i < count; ++i)
                out[channel][i] = ((int32_t)in[i * sound.channels] - 128) / 128.0f;
        }
    }
    return count;
}

static uint32_t ReadVoice(SndMixerVoice *voice, float *left, float *right, uint32_t frameCount)
{
    uint32_t done = 0;
    while (done < frameCount)
    {
        if (voice->cursor >= voice->sound.frameCount)
        {
            if (!voice->sound.frameCount || voice->loopCount == 1)
                break;
            if (voice->loopCount > 1)
                --voice->loopCount;
            voice->cursor = 0;
        }
        float *const out[2] = { left + done, right + done };
        const uint32_t wanted = std::min(frameCount - done, voice->sound.frameCount - voice->cursor);
        const uint32_t count = voice->mp3 ? ReadMp3(voice->mp3, voice->cursor, out, voice->sound.channels, wanted)
                                          : ReadPcm(voice->sound, voice->cursor, out, wanted);
        voice->cursor += count;
        done += count;
    }
    return done;
}

static Biquad MakeBiquad(const SndEqParams &params, float sampleRate)
{
    const float freq = std::clamp(params.freq, 10.0f, sampleRate * 0.45f);
    const float w = 2.0f * PI * freq / sampleRate;
    const float cosW = cosf(w);
    const float alpha = sinf(w) / (2.0f * std::max(params.q, 0.01f));
    const float a = powf(10.0f, params.gain / 40.0f);
    const float shelf = 2.0f * sqrtf(a) * alpha;

    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a0 = 1.0f, a1 = 0.0f, a2 = 0.0f;
    switch (params.type)
    {
    case qos::SND_EQTYPE_LOWPASS:
        b1 = 1.0f - cosW;
        b0 = b2 = b1 * 0.5f;
        a0 = 1.0f + alpha;
        a1 = -2.0f * cosW;
        a2 = 1.0f - alpha;
        break;
    case qos::SND_EQTYPE_HIGHPASS:
        b1 = -(1.0f + cosW);
        b0 = b2 = b1 * -0.5f;
        a0 = 1.0f + alpha;
        a1 = -2.0f * cosW;
        a2 = 1.0f - alpha;
        break;
    case qos::SND_EQTYPE_LOWSHELF:
        b0 = a * ((a + 1.0f) - (a - 1.0f) * cosW + shelf);
        b1 = 2.0f * a * ((a - 1.0f) - (a + 1.0f) * cosW);
        b2 = a * ((a + 1.0f) - (a - 1.0f) * cosW - shelf);
        a0 = (a + 1.0f) + (a - 1.0f) * cosW + shelf;
        a1 = -2.0f * ((a - 1.0f) + (a + 1.0f) * cosW);
        a2 = (a + 1.0f) + (a - 1.0f) * cosW - shelf;
        break;
    case qos::SND_EQTYPE_HIGHSHELF:
        b0 = a * ((a + 1.0f) + (a - 1.0f) * cosW + shelf);
        b1 = -2.0f * a * ((a - 1.0f) + (a + 1.0f) * cosW);
        b2 = a * ((a + 1.0f) + (a - 1.0f) * cosW - shelf);
        a0 = (a + 1.0f) - (a - 1.0f) * cosW + shelf;
        a1 = 2.0f * ((a - 1.0f) - (a + 1.0f) * cosW);
        a2 = (a + 1.0f) - (a - 1.0f) * cosW - shelf;
        break;
    case qos::SND_EQTYPE_BELL:
        b0 = 1.0f + alpha * a;
        b1 = -2.0f * cosW;
        b2 = 1.0f - alpha * a;
        a0 = 1.0f + alpha / a;
        a1 = b1;
        a2 = 1.0f - alpha / a;
        break;
    }
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

static void UpdateBiquads(SndMixerVoice *voice)
{
    for (int32_t set = 0; set < SND_EQ_SET_COUNT; ++set)
    {
        for (int32_t band = 0; band < SND_EQ_BAND_COUNT; ++band)
        {
            if (voice->eq[set][band].enabled)
                voice->biquads[set][band] = MakeBiquad(voice->eq[set][band], (float)s_rate);
        }
    }
}

static void ApplyEq(SndMixerVoice *voice, uint32_t channel, float *samples, uint32_t frameCount)
{
    const float setWeights[SND_EQ_SET_COUNT] = { voice->eqLerp, 1.0f - voice->eqLerp };
    for (uint32_t i = 0; i < frameCount; ++i)
    {
        float mixed = 0.0f;
        for (int32_t set = 0; set < SND_EQ_SET_COUNT; ++set)
        {
            if (setWeights[set] == 0.0f)
                continue;
            float sample = samples[i];
            for (int32_t band = 0; band < SND_EQ_BAND_COUNT; ++band)
            {
                if (!voice->eq[set][band].enabled)
                    continue;
                const Biquad &biquad = voice->biquads[set][band];
                float *state = voice->biquadState[set][channel][band];
                const float out = biquad.b0 * sample + state[0];
                state[0] = biquad.b1 * sample - biquad.a1 * out + state[1] + 1e-20f;
                state[1] = biquad.b2 * sample - biquad.a2 * out;
                sample = out;
            }
            mixed += sample * setWeights[set];
        }
        samples[i] = mixed;
    }
}

static const int32_t s_outputSpeakers[4][SND_MIXER_SPEAKER_COUNT] = {
    { SND_MIXER_FRONT_CENTER },
    { SND_MIXER_FRONT_LEFT, SND_MIXER_FRONT_RIGHT },
    { SND_MIXER_FRONT_LEFT, SND_MIXER_FRONT_RIGHT, SND_MIXER_BACK_LEFT, SND_MIXER_BACK_RIGHT },
    { SND_MIXER_FRONT_LEFT, SND_MIXER_FRONT_RIGHT, SND_MIXER_FRONT_CENTER, SND_MIXER_LOW_FREQUENCY, SND_MIXER_BACK_LEFT,
        SND_MIXER_BACK_RIGHT },
};

static const int32_t *GetOutputSpeakers()
{
    return s_outputSpeakers[s_speakerCount == 1 ? 0 : s_speakerCount == 2 ? 1 : s_speakerCount == 4 ? 2 : 3];
}

static void Pan3D(const float *position, float *gains)
{
    std::fill_n(gains, (int32_t)SND_MIXER_SPEAKER_COUNT, 0.0f);
    gains[SND_MIXER_FRONT_CENTER] = 1.0f;
    gains[SND_MIXER_LOW_FREQUENCY] = 1.0f;
    const float x = position[0], y = position[1], z = position[2];
    const float length = sqrtf(x * x + y * y + z * z);
    if (s_speakerCount <= 2)
    {
        const float pan = length > 0.001f ? x / length : 0.0f;
        gains[SND_MIXER_FRONT_LEFT] = cosf((pan + 1.0f) * PI * 0.25f);
        gains[SND_MIXER_FRONT_RIGHT] = sinf((pan + 1.0f) * PI * 0.25f);
        return;
    }

    static const struct
    {
        int32_t speaker;
        float quadAngle;
        float surroundAngle;
    } ring[] = {
        { SND_MIXER_FRONT_LEFT, -45.0f, -30.0f },
        { SND_MIXER_FRONT_RIGHT, 45.0f, 30.0f },
        { SND_MIXER_BACK_RIGHT, 135.0f, 110.0f },
        { SND_MIXER_BACK_LEFT, 225.0f, 250.0f },
    };
    const auto ringAngle = [](uint32_t i) { return s_speakerCount == 4 ? ring[i].quadAngle : ring[i].surroundAngle; };
    float angle = atan2f(x, z) * (180.0f / PI);
    if (angle < ringAngle(0))
        angle += 360.0f;
    const float horizontal = length > 0.001f ? sqrtf(x * x + z * z) / length : 0.0f;
    for (uint32_t i = 0; i < ARRAY_COUNT(ring); ++i)
    {
        const uint32_t next = (i + 1) % ARRAY_COUNT(ring);
        const float from = ringAngle(i);
        const float to = next ? ringAngle(next) : ringAngle(0) + 360.0f;
        float power[2] = {};
        if (angle >= from && angle < to)
        {
            const float turn = (angle - from) / (to - from) * PI * 0.5f;
            power[0] = cosf(turn) * cosf(turn);
            power[1] = sinf(turn) * sinf(turn);
        }
        gains[ring[i].speaker] += power[0];
        gains[ring[next].speaker] += power[1];
    }
    for (const auto &entry : ring)
        gains[entry.speaker] = sqrtf(gains[entry.speaker] * horizontal + 0.25f * (1.0f - horizontal));
}

static void CalcVoiceGains(const SndMixerVoice *voice, float dryGains[2][SND_MIXER_SPEAKER_COUNT], float wetGains[2][2])
{
    memset(dryGains, 0, sizeof(float) * 2 * SND_MIXER_SPEAKER_COUNT);
    memset(wetGains, 0, sizeof(float) * 2 * 2);
    const int32_t *speakers = GetOutputSpeakers();
    if (voice->is3D)
    {

        const float levels[2] = { voice->sound.channels == 1 ? voice->left + voice->right : voice->left, voice->right };
        float pan[SND_MIXER_SPEAKER_COUNT];
        Pan3D(voice->position, pan);
        for (uint32_t channel = 0; channel < voice->sound.channels; ++channel)
        {
            for (int32_t output = 0; output < s_speakerCount; ++output)
            {
                const int32_t speaker = speakers[output];
                const float scale = s_speakerCount == 1 ? 1.0f : voice->scales[speaker];
                dryGains[channel][output] = levels[channel] * voice->dry * pan[speaker] * scale;
            }
            wetGains[channel][0] = wetGains[channel][1] = levels[channel] * voice->wet * 0.70710678f;
        }
        return;
    }

    static const float leftShare[SND_MIXER_SPEAKER_COUNT] = { 1.0f, 0.0f, 0.5f, 0.5f, 1.0f, 0.0f };
    const bool mono = voice->sound.channels == 1;
    for (int32_t output = 0; output < s_speakerCount; ++output)
    {
        const int32_t speaker = speakers[output];
        const float scale = s_speakerCount == 1 ? 1.0f : voice->scales[speaker];
        const float left = voice->left * leftShare[speaker] * voice->dry * scale;
        const float right = voice->right * (1.0f - leftShare[speaker]) * voice->dry * scale;
        dryGains[0][output] = mono ? left + right : left;
        dryGains[1][output] = mono ? 0.0f : right;
    }
    wetGains[0][0] = voice->left * voice->wet;
    wetGains[mono ? 0 : 1][1] = voice->right * voice->wet;
}

static void AddRamped(float *mix, uint32_t stride, const float *samples, uint32_t frameCount, float from, float to)
{
    if (from == 0.0f && to == 0.0f)
        return;
    const float step = (to - from) / (float)frameCount;
    for (uint32_t i = 0; i < frameCount; ++i)
        mix[i * stride] += samples[i] * (from + step * (float)(i + 1));
}

static void MixVoice(SndMixerVoice *voice, float *dry, float *wet, uint32_t frameCount)
{
    static float input[2][MAX_BLOCK_FRAMES * MAX_RATE_RATIO + 1];
    float block[2][MAX_BLOCK_FRAMES];

    const double ratio = std::clamp((double)voice->rate / s_rate, 0.0, (double)(MAX_RATE_RATIO - 1));
    const uint64_t step = (uint64_t)(ratio * 4294967296.0);
    const uint32_t inputCount = (uint32_t)((voice->phase + step * frameCount) >> 32);
    const uint32_t readCount = ReadVoice(voice, input[0], input[1], inputCount);
    if (readCount < inputCount)
    {
        for (uint32_t channel = 0; channel < voice->sound.channels; ++channel)
            std::fill(input[channel] + readCount, input[channel] + inputCount, 0.0f);
        voice->tailFrames += inputCount - readCount;
    }

    for (uint32_t channel = 0; channel < voice->sound.channels; ++channel)
    {
        float *history = voice->history[channel];
        const float *next = input[channel];
        uint64_t phase = voice->phase;
        for (uint32_t i = 0; i < frameCount; ++i)
        {
            const float t = (float)(uint32_t)phase * (1.0f / 4294967296.0f);
            const float c1 = 0.5f * (history[2] - history[0]);
            const float c2 = history[0] - 2.5f * history[1] + 2.0f * history[2] - 0.5f * history[3];
            const float c3 = 0.5f * (history[3] - history[0]) + 1.5f * (history[1] - history[2]);
            block[channel][i] = ((c3 * t + c2) * t + c1) * t + history[1];
            for (phase = (uint32_t)phase + step; phase >> 32; phase -= 1ull << 32)
            {
                history[0] = history[1];
                history[1] = history[2];
                history[2] = history[3];
                history[3] = *next++;
            }
        }
        if (channel + 1 == voice->sound.channels)
            voice->phase = phase;
        if (voice->hasEq)
            ApplyEq(voice, channel, block[channel], frameCount);
    }

    float dryGains[2][SND_MIXER_SPEAKER_COUNT];
    float wetGains[2][2];
    CalcVoiceGains(voice, dryGains, wetGains);
    if (!voice->gainsValid)
    {
        memcpy(voice->dryGains, dryGains, sizeof(dryGains));
        memcpy(voice->wetGains, wetGains, sizeof(wetGains));
        voice->gainsValid = true;
    }
    for (uint32_t channel = 0; channel < voice->sound.channels; ++channel)
    {
        for (int32_t output = 0; output < s_speakerCount; ++output)
            AddRamped(dry + output, (uint32_t)s_speakerCount, block[channel], frameCount, voice->dryGains[channel][output], dryGains[channel][output]);
        for (int32_t output = 0; output < 2; ++output)
            AddRamped(wet + output, 2, block[channel], frameCount, voice->wetGains[channel][output], wetGains[channel][output]);
    }
    memcpy(voice->dryGains, dryGains, sizeof(dryGains));
    memcpy(voice->wetGains, wetGains, sizeof(wetGains));

    if (voice->tailFrames >= VOICE_TAIL_FRAMES)
        voice->state = VoiceState::Done;
}

static void ResetPlayback(SndMixerVoice *voice)
{
    memset(voice->history, 0, sizeof(voice->history));
    memset(voice->biquadState, 0, sizeof(voice->biquadState));
    voice->phase = 0;
    voice->tailFrames = 0;
    voice->gainsValid = false;
}

void SND_MixerRender(float *dry, float *wet, uint32_t frameCount)
{
    CriticalSectionLock lock(&s_mixLock.section);
    memset(dry, 0, sizeof(float) * frameCount * s_speakerCount);
    memset(wet, 0, sizeof(float) * frameCount * 2);
    for (uint32_t done = 0; done < frameCount;)
    {
        const uint32_t count = std::min(frameCount - done, MAX_BLOCK_FRAMES);
        for (SndMixerVoice *voice : s_voices)
        {
            if (voice->state == VoiceState::Playing)
                MixVoice(voice, dry + (size_t)done * s_speakerCount, wet + (size_t)done * 2, count);
        }
        done += count;
    }
    for (uint32_t i = 0; i < frameCount * s_speakerCount; ++i)
        dry[i] = std::clamp(dry[i], -1.0f, 1.0f);
}

SndMixerVoice *SND_VoiceCreate()
{
    SndMixerVoice *voice = new SndMixerVoice;
    CriticalSectionLock lock(&s_mixLock.section);
    s_voices.push_back(voice);
    return voice;
}

void SND_VoiceDestroy(SndMixerVoice *voice)
{
    if (!voice)
        return;
    {
        CriticalSectionLock lock(&s_mixLock.section);
        s_voices.erase(std::remove(s_voices.begin(), s_voices.end(), voice), s_voices.end());
    }
    delete voice;
}

void SND_VoiceSetSound(SndMixerVoice *voice, const SndMixerSound *sound)
{
    CriticalSectionLock lock(&s_mixLock.section);
    voice->sound = *sound;
    voice->cursor = 0;
    voice->rate = (int32_t)sound->rate;
    voice->state = VoiceState::Stopped;
    ResetPlayback(voice);
}

void SND_VoiceResume(SndMixerVoice *voice)
{
    CriticalSectionLock lock(&s_mixLock.section);
    if (voice->state == VoiceState::Stopped)
        voice->state = VoiceState::Playing;
}

void SND_VoiceStop(SndMixerVoice *voice)
{
    CriticalSectionLock lock(&s_mixLock.section);
    if (voice->state == VoiceState::Playing)
        voice->state = VoiceState::Stopped;
}

void SND_VoiceEnd(SndMixerVoice *voice)
{
    CriticalSectionLock lock(&s_mixLock.section);
    voice->state = VoiceState::Done;
}

bool SND_VoiceIsDone(const SndMixerVoice *voice)
{
    CriticalSectionLock lock(&s_mixLock.section);
    return voice->state == VoiceState::Done;
}

uint32_t SND_VoiceGetChannels(const SndMixerVoice *voice)
{
    return voice->sound.channels;
}

void SND_VoiceSetLevels(SndMixerVoice *voice, float left, float right)
{
    CriticalSectionLock lock(&s_mixLock.section);
    voice->left = left;
    voice->right = right;
}

void SND_VoiceSetSpeakerScales(SndMixerVoice *voice, const int32_t *speakers, const float *scales, int32_t count)
{
    CriticalSectionLock lock(&s_mixLock.section);
    for (int32_t i = 0; i < count; ++i)
    {
        if ((uint32_t)speakers[i] < SND_MIXER_SPEAKER_COUNT)
            voice->scales[speakers[i]] = scales[i];
    }
}

void SND_VoiceSetReverbLevels(SndMixerVoice *voice, float dry, float wet)
{
    CriticalSectionLock lock(&s_mixLock.section);
    voice->dry = dry;
    voice->wet = wet;
}

void SND_VoiceSetRate(SndMixerVoice *voice, int32_t rate)
{
    CriticalSectionLock lock(&s_mixLock.section);
    voice->rate = std::max(rate, 0);
}

int32_t SND_VoiceGetRate(const SndMixerVoice *voice)
{
    return voice->rate;
}

void SND_VoiceSetLoopCount(SndMixerVoice *voice, int32_t count)
{
    CriticalSectionLock lock(&s_mixLock.section);
    voice->loopCount = count;
}

void SND_VoiceSetMsPosition(SndMixerVoice *voice, int32_t msec)
{
    CriticalSectionLock lock(&s_mixLock.section);
    const int64_t frame = (int64_t)std::max(msec, 0) * voice->sound.rate / 1000;
    voice->cursor = (uint32_t)std::min(frame, (int64_t)voice->sound.frameCount);
    ResetPlayback(voice);
}

void SND_VoiceGetMsPosition(const SndMixerVoice *voice, int32_t *totalMsec, int32_t *currentMsec)
{
    CriticalSectionLock lock(&s_mixLock.section);
    const uint32_t rate = std::max(voice->sound.rate, 1u);
    if (totalMsec)
        *totalMsec = (int32_t)((uint64_t)voice->sound.frameCount * 1000 / rate);
    if (currentMsec)
        *currentMsec = (int32_t)((uint64_t)voice->cursor * 1000 / rate);
}

void SND_VoiceSetEq(SndMixerVoice *voice, const SndEqParams (*eq)[SND_EQ_BAND_COUNT], float lerp)
{
    CriticalSectionLock lock(&s_mixLock.section);
    if (!eq)
    {
        voice->hasEq = false;
        return;
    }
    bool changed = !voice->hasEq || voice->eqLerp != lerp;
    for (int32_t set = 0; set < SND_EQ_SET_COUNT && !changed; ++set)
    {
        for (int32_t band = 0; band < SND_EQ_BAND_COUNT && !changed; ++band)
        {
            const SndEqParams &now = voice->eq[set][band];
            const SndEqParams &wanted = eq[set][band];
            changed = now.enabled != wanted.enabled || now.type != wanted.type || now.gain != wanted.gain
                || now.freq != wanted.freq || now.q != wanted.q;
        }
    }
    if (!changed)
        return;
    if (!voice->hasEq)
        memset(voice->biquadState, 0, sizeof(voice->biquadState));
    voice->hasEq = true;
    voice->eqLerp = lerp;
    memcpy(voice->eq, eq, sizeof(voice->eq));
    UpdateBiquads(voice);
}

static uint32_t ReadBigEndian32(const uint8_t *data)
{
    return (uint32_t)data[0] << 24 | (uint32_t)data[1] << 16 | (uint32_t)data[2] << 8 | data[3];
}

static bool OpenMp3(SndMixerVoice *voice, uint8_t *file, uint32_t fileSize)
{
    uint32_t offset = 0;
    uint32_t taggedSamples = 0;
    uint32_t delay = 0;
    if (fileSize > 40 && !memcmp(file, "ID3", 3))
    {
        offset = ((file[6] & 0x7F) << 21 | (file[7] & 0x7F) << 14 | (file[8] & 0x7F) << 7 | (file[9] & 0x7F)) + 10;
        if (!memcmp(file + 10, "PRIV", 4))
        {
            const uint32_t count = ReadBigEndian32(file + 20);
            if (count == 0x80000001)
            {
                delay = file[30] << 8 | file[31];
                const uint32_t unused = delay + (file[32] << 8 | file[33]);
                const uint32_t total = ReadBigEndian32(file + 24);
                taggedSamples = total > unused ? total - unused : 0;
            }
            else if (count < 0x80000000)
            {
                taggedSamples = count;
            }
        }
    }

    Mp3Stream *mp3 = new Mp3Stream;
    mp3->file = file;
    mp3->fileSize = fileSize;
    mp3dec_init(&mp3->decoder);
    uint32_t rate = 0;
    uint32_t channels = 0;
    while (offset < fileSize)
    {
        mp3dec_frame_info_t info;
        const int samples = mp3dec_decode_frame(&mp3->decoder, file + offset, (int)(fileSize - offset), nullptr, &info);
        if (samples > 0)
        {
            if (mp3->frameOffsets.empty())
            {
                rate = (uint32_t)info.hz;
                channels = (uint32_t)info.channels;
                mp3->samplesPerFrame = (uint32_t)samples;
            }
            mp3->frameOffsets.push_back(offset + (uint32_t)info.frame_offset);
        }
        if (info.frame_bytes <= 0)
            break;
        offset += (uint32_t)info.frame_bytes;
    }
    if (mp3->frameOffsets.empty() || !rate || channels < 1 || channels > 2)
    {
        delete mp3;
        return false;
    }

    const uint32_t allSamples = (uint32_t)mp3->frameOffsets.size() * mp3->samplesPerFrame;
    mp3->skipSamples = delay < allSamples ? delay : 0;
    voice->mp3 = mp3;
    voice->sound.data = nullptr;
    voice->sound.rate = rate;
    voice->sound.channels = channels;
    voice->sound.bits = 16;
    voice->sound.frameCount = allSamples - mp3->skipSamples;
    if (taggedSamples && taggedSamples < voice->sound.frameCount)
        voice->sound.frameCount = taggedSamples;
    return true;
}

static const int8_t s_imaIndexTable[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
static const int16_t s_imaStepTable[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
    118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
    6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767 };

struct ImaChannel
{
    int predictor;
    int stepIndex;
};

static int16_t SND_DecodeImaNibble(ImaChannel *channel, int nibble)
{
    const int step = s_imaStepTable[channel->stepIndex];
    int diff = step >> 3;
    if (nibble & 1)
        diff += step >> 2;
    if (nibble & 2)
        diff += step >> 1;
    if (nibble & 4)
        diff += step;
    channel->predictor = std::clamp(nibble & 8 ? channel->predictor - diff : channel->predictor + diff, -32768, 32767);
    channel->stepIndex = std::clamp(channel->stepIndex + s_imaIndexTable[nibble & 7], 0, 88);
    return (int16_t)channel->predictor;
}

static void SND_DecodeImaAdpcm(const uint8_t *data, uint32_t dataSize, uint32_t blockSize, uint32_t channelCount, int16_t *pcm, uint32_t frameCount)
{
    const uint32_t groupSize = 4 * channelCount;
    uint32_t frame = 0;
    for (; dataSize >= groupSize && frame < frameCount; data += blockSize, dataSize -= std::min(blockSize, dataSize))
    {
        ImaChannel channels[2];
        for (uint32_t i = 0; i < channelCount; ++i)
        {
            const uint8_t *header = &data[4 * i];
            channels[i].predictor = (int16_t)(header[0] | (header[1] << 8));
            channels[i].stepIndex = std::min((int)header[2], 88);
            pcm[frame * channelCount + i] = (int16_t)channels[i].predictor;
        }
        ++frame;
        const uint32_t groupCount = std::min(blockSize, dataSize) / groupSize;
        for (uint32_t group = 1; group < groupCount && frame < frameCount; ++group)
        {
            const uint32_t groupFrames = std::min(frameCount - frame, 8u);
            for (uint32_t i = 0; i < channelCount; ++i)
            {
                const uint8_t *bytes = &data[group * groupSize + 4 * i];
                for (uint32_t sample = 0; sample < groupFrames; ++sample)
                    pcm[(frame + sample) * channelCount + i] = SND_DecodeImaNibble(&channels[i], bytes[sample / 2] >> (sample & 1 ? 4 : 0) & 0xF);
            }
            frame += groupFrames;
        }
    }
}

static bool OpenWave(SndMixerVoice *voice, const uint8_t *file, uint32_t fileSize)
{
    if (fileSize < 12 || memcmp(file, "RIFF", 4) || memcmp(file + 8, "WAVE", 4))
        return false;
    WAVEFORMATEX format = {};
    uint32_t samplesPerBlock = 0;
    for (uint32_t offset = 12; offset + 8 <= fileSize;)
    {
        uint32_t size;
        memcpy(&size, file + offset + 4, sizeof(size));
        const uint8_t *chunk = file + offset + 8;
        const uint32_t left = fileSize - offset - 8;
        if (!memcmp(file + offset, "fmt ", 4))
        {
            memcpy(&format, chunk, std::min({ size, left, (uint32_t)sizeof(format) }));
            if (size >= 20 && left >= 20)
                samplesPerBlock = chunk[18] | chunk[19] << 8;
        }
        else if (!memcmp(file + offset, "data", 4) && format.nChannels)
        {
            size = std::min(size, left);
            if (format.nChannels > 2 || !format.nBlockAlign || !format.nSamplesPerSec)
                return false;
            voice->sound.rate = format.nSamplesPerSec;
            voice->sound.channels = format.nChannels;
            if (format.wFormatTag == WAVE_FORMAT_PCM && (format.wBitsPerSample == 8 || format.wBitsPerSample == 16))
            {
                voice->sound.data = chunk;
                voice->sound.bits = format.wBitsPerSample;
                voice->sound.frameCount = size / format.nBlockAlign;
                return true;
            }
            if (format.wFormatTag == WAVE_FORMAT_IMA_ADPCM && samplesPerBlock)
            {
                const uint32_t frameCount = (size + format.nBlockAlign - 1) / format.nBlockAlign * samplesPerBlock;
                int16_t *pcm = (int16_t *)calloc(frameCount, sizeof(int16_t) * format.nChannels);
                if (!pcm)
                    return false;
                SND_DecodeImaAdpcm(chunk, size, format.nBlockAlign, format.nChannels, pcm, frameCount);
                free(voice->file);
                voice->file = (uint8_t *)pcm;
                voice->sound.data = pcm;
                voice->sound.bits = 16;
                voice->sound.frameCount = frameCount;
                return true;
            }
            return false;
        }
        if (size > left)
            break;
        offset += 8 + size + (size & 1);
    }
    return false;
}

SndMixerVoice *SND_VoiceOpenStream(uint8_t *file, uint32_t fileSize)
{
    SndMixerVoice *voice = new SndMixerVoice;
    voice->file = file;
    if (!OpenWave(voice, file, fileSize) && !OpenMp3(voice, file, fileSize))
    {
        delete voice;
        return nullptr;
    }
    voice->rate = (int32_t)voice->sound.rate;
    voice->state = VoiceState::Stopped;
    CriticalSectionLock lock(&s_mixLock.section);
    s_voices.push_back(voice);
    return voice;
}

static std::atomic<bool> s_deviceLost;
static std::atomic<bool> s_cinematicDeviceLost;
static std::wstring s_deviceId;

class EngineCallback : public IXAudio2EngineCallback
{
public:
    explicit EngineCallback(std::atomic<bool> *lost) : lost_(lost) {}
    void __stdcall OnProcessingPassStart() override {}
    void __stdcall OnProcessingPassEnd() override {}
    void __stdcall OnCriticalError(HRESULT) override { *lost_ = true; }

private:
    std::atomic<bool> *lost_;
};

class DeviceNotifications : public IMMNotificationClient
{
public:
    HRESULT __stdcall QueryInterface(REFIID riid, void **object) override
    {
        if (!object)
            return E_INVALIDARG;
        if (riid != __uuidof(IUnknown) && riid != __uuidof(IMMNotificationClient))
        {
            *object = nullptr;
            return E_NOINTERFACE;
        }
        *object = this;
        return S_OK;
    }
    ULONG __stdcall AddRef() override { return 2; }
    ULONG __stdcall Release() override { return 1; }
    HRESULT __stdcall OnDeviceStateChanged(LPCWSTR deviceId, DWORD newState) override
    {
        if (newState != DEVICE_STATE_ACTIVE && deviceId && s_deviceId == deviceId)
            s_deviceLost = true;
        return S_OK;
    }
    HRESULT __stdcall OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT __stdcall OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    HRESULT __stdcall OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR deviceId) override
    {
        if (flow == eRender && role == eConsole && (!deviceId || s_deviceId != deviceId))
            s_deviceLost = true;
        return S_OK;
    }
    HRESULT __stdcall OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
};

class OutputCallback : public IXAudio2VoiceCallback
{
public:
    void __stdcall OnVoiceProcessingPassStart(UINT32) override {}
    void __stdcall OnVoiceProcessingPassEnd() override {}
    void __stdcall OnStreamEnd() override {}
    void __stdcall OnBufferStart(void *) override {}
    void __stdcall OnBufferEnd(void *context) override;
    void __stdcall OnLoopEnd(void *) override {}
    void __stdcall OnVoiceError(void *, HRESULT) override { s_deviceLost = true; }
};

static EngineCallback s_engineCallback(&s_deviceLost);
static EngineCallback s_cinematicEngineCallback(&s_cinematicDeviceLost);
static DeviceNotifications s_deviceNotifications;
static OutputCallback s_outputCallback;

static bool s_isOpen;
static SndMixerOutput s_wantedOutput;
static int32_t s_reopenTime;
static HMODULE s_xaudio2Module;
static IMMDeviceEnumerator *s_deviceEnumerator;
static IXAudio2 *s_xaudio2;
static IXAudio2MasteringVoice *s_masteringVoice;
static IXAudio2SubmixVoice *s_reverbVoice;
static IXAudio2SourceVoice *s_dryVoice;
static IXAudio2SourceVoice *s_wetVoice;
static float s_dryBuffers[OUTPUT_BUFFER_COUNT][MAX_BLOCK_FRAMES * SND_MIXER_SPEAKER_COUNT];
static float s_wetBuffers[OUTPUT_BUFFER_COUNT][MAX_BLOCK_FRAMES * 2];

static IXAudio2 *s_cinematicXAudio2;
static IXAudio2MasteringVoice *s_cinematicMasteringVoice;

static const XAUDIO2FX_REVERB_I3DL2_PARAMETERS s_rooms[26] = {
    XAUDIO2FX_I3DL2_PRESET_GENERIC,
    XAUDIO2FX_I3DL2_PRESET_PADDEDCELL,
    XAUDIO2FX_I3DL2_PRESET_ROOM,
    XAUDIO2FX_I3DL2_PRESET_BATHROOM,
    XAUDIO2FX_I3DL2_PRESET_LIVINGROOM,
    XAUDIO2FX_I3DL2_PRESET_STONEROOM,
    XAUDIO2FX_I3DL2_PRESET_AUDITORIUM,
    XAUDIO2FX_I3DL2_PRESET_CONCERTHALL,
    XAUDIO2FX_I3DL2_PRESET_CAVE,
    XAUDIO2FX_I3DL2_PRESET_ARENA,
    XAUDIO2FX_I3DL2_PRESET_HANGAR,
    XAUDIO2FX_I3DL2_PRESET_CARPETEDHALLWAY,
    XAUDIO2FX_I3DL2_PRESET_HALLWAY,
    XAUDIO2FX_I3DL2_PRESET_STONECORRIDOR,
    XAUDIO2FX_I3DL2_PRESET_ALLEY,
    XAUDIO2FX_I3DL2_PRESET_FOREST,
    XAUDIO2FX_I3DL2_PRESET_CITY,
    XAUDIO2FX_I3DL2_PRESET_MOUNTAINS,
    XAUDIO2FX_I3DL2_PRESET_QUARRY,
    XAUDIO2FX_I3DL2_PRESET_PLAIN,
    XAUDIO2FX_I3DL2_PRESET_PARKINGLOT,
    XAUDIO2FX_I3DL2_PRESET_SEWERPIPE,
    XAUDIO2FX_I3DL2_PRESET_UNDERWATER,
    { 100, -1000, 0, 0.0f, 8.39f, 1.39f, -115, 0.002f, 985, 0.030f, 100.0f, 100.0f, 5000.0f },
    { 100, -1000, -400, 0.0f, 17.23f, 0.56f, -1713, 0.020f, -613, 0.030f, 100.0f, 100.0f, 5000.0f },
    { 100, -1000, -151, 0.0f, 7.56f, 0.91f, -626, 0.020f, 774, 0.030f, 100.0f, 100.0f, 5000.0f },
};

static uint32_t GetBlockFrames()
{
    return (uint32_t)s_rate / 100;
}

static bool SubmitBlock(uint32_t bufferIndex)
{
    LARGE_INTEGER start, end, frequency;
    QueryPerformanceCounter(&start);
    const uint32_t frameCount = GetBlockFrames();
    SND_MixerRender(s_dryBuffers[bufferIndex], s_wetBuffers[bufferIndex], frameCount);

    XAUDIO2_BUFFER buffer = {};
    buffer.AudioBytes = frameCount * (uint32_t)s_speakerCount * sizeof(float);
    buffer.pAudioData = (const BYTE *)s_dryBuffers[bufferIndex];
    buffer.pContext = (void *)(uintptr_t)bufferIndex;
    bool submitted = SUCCEEDED(s_dryVoice->SubmitSourceBuffer(&buffer));
    if (s_wetVoice)
    {
        buffer.AudioBytes = frameCount * 2 * sizeof(float);
        buffer.pAudioData = (const BYTE *)s_wetBuffers[bufferIndex];
        buffer.pContext = nullptr;
        submitted &= SUCCEEDED(s_wetVoice->SubmitSourceBuffer(&buffer));
    }
    QueryPerformanceCounter(&end);
    QueryPerformanceFrequency(&frequency);
    s_cpuPercent = (int32_t)((end.QuadPart - start.QuadPart) * 100 * 100 / frequency.QuadPart);
    return submitted;
}

void __stdcall OutputCallback::OnBufferEnd(void *context)
{
    if (!s_deviceLost && !SubmitBlock((uint32_t)(uintptr_t)context))
        s_deviceLost = true;
}

static IXAudio2 *CreateEngine()
{

    if (!s_xaudio2Module)
        s_xaudio2Module = LoadLibraryExW(L"XAudio2_7.DLL", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    IXAudio2 *xaudio2 = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(XAudio2), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IXAudio2), (void **)&xaudio2)))
        return nullptr;
    if (FAILED(xaudio2->Initialize(0, XAUDIO2_DEFAULT_PROCESSOR)))
    {
        xaudio2->Release();
        return nullptr;
    }
    return xaudio2;
}

static int32_t GetDeviceSpeakerCount(IXAudio2 *xaudio2)
{
    XAUDIO2_DEVICE_DETAILS details;
    if (FAILED(xaudio2->GetDeviceDetails(0, &details)))
        return 2;
    const DWORD mask = details.OutputFormat.dwChannelMask;
    if ((mask & KSAUDIO_SPEAKER_5POINT1) == KSAUDIO_SPEAKER_5POINT1
        || (mask & KSAUDIO_SPEAKER_5POINT1_SURROUND) == KSAUDIO_SPEAKER_5POINT1_SURROUND)
        return 6;
    if ((mask & KSAUDIO_SPEAKER_QUAD) == KSAUDIO_SPEAKER_QUAD)
        return 4;
    return details.OutputFormat.Format.nChannels == 1 ? 1 : 2;
}

static int32_t GetWantedSpeakerCount(IXAudio2 *xaudio2)
{
    switch (s_wantedOutput)
    {
    case SND_MIXER_OUTPUT_MONO:
        return 1;
    case SND_MIXER_OUTPUT_QUAD:
        return 4;
    case SND_MIXER_OUTPUT_51:
        return 6;
    case SND_MIXER_OUTPUT_SYSTEM:
        return GetDeviceSpeakerCount(xaudio2);
    default:
        return 2;
    }
}

static WAVEFORMATEXTENSIBLE GetFloatFormat(int32_t channels)
{
    WAVEFORMATEXTENSIBLE format = {};
    format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    format.Format.nChannels = (WORD)channels;
    format.Format.nSamplesPerSec = (DWORD)s_rate;
    format.Format.wBitsPerSample = 32;
    format.Format.nBlockAlign = (WORD)(channels * sizeof(float));
    format.Format.nAvgBytesPerSec = format.Format.nSamplesPerSec * format.Format.nBlockAlign;
    format.Format.cbSize = sizeof(format) - sizeof(format.Format);
    format.Samples.wValidBitsPerSample = 32;
    format.dwChannelMask = channels == 1 ? SPEAKER_FRONT_CENTER
        : channels == 2                  ? KSAUDIO_SPEAKER_STEREO
        : channels == 4                  ? KSAUDIO_SPEAKER_QUAD
                                         : KSAUDIO_SPEAKER_5POINT1;

    format.SubFormat = { WAVE_FORMAT_IEEE_FLOAT, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
    return format;
}

static void SetReverbRoom()
{
    if (!s_reverbVoice)
        return;
    XAUDIO2FX_REVERB_PARAMETERS params;
    ReverbConvertI3DL2ToNative(&s_rooms[(uint32_t)s_roomType < ARRAY_COUNT(s_rooms) ? s_roomType : 0], &params);
    s_reverbVoice->SetEffectParameters(0, &params, sizeof(params));
}

static void OpenReverb()
{
    if (s_rate < XAUDIO2FX_REVERB_MIN_FRAMERATE || s_rate > XAUDIO2FX_REVERB_MAX_FRAMERATE)
        return;
    IUnknown *effect = nullptr;
    if (FAILED(XAudio2CreateReverb(&effect)))
        return;
    XAUDIO2_EFFECT_DESCRIPTOR descriptor = { effect, TRUE, 2 };
    const XAUDIO2_EFFECT_CHAIN chain = { 1, &descriptor };
    const HRESULT result = s_xaudio2->CreateSubmixVoice(&s_reverbVoice, 2, (UINT32)s_rate, 0, 0, nullptr, &chain);
    effect->Release();
    if (FAILED(result))
    {
        s_reverbVoice = nullptr;
        return;
    }
    const WAVEFORMATEXTENSIBLE format = GetFloatFormat(2);
    XAUDIO2_SEND_DESCRIPTOR send = { 0, s_reverbVoice };
    const XAUDIO2_VOICE_SENDS sends = { 1, &send };
    if (FAILED(s_xaudio2->CreateSourceVoice(&s_wetVoice, &format.Format, XAUDIO2_VOICE_NOPITCH, 1.0f, nullptr, &sends)))
    {
        s_wetVoice = nullptr;
        s_reverbVoice->DestroyVoice();
        s_reverbVoice = nullptr;
        return;
    }
    SetReverbRoom();
}

static void CloseOutput()
{
    if (!s_xaudio2)
        return;
    s_xaudio2->StopEngine();

    if (s_dryVoice)
        s_dryVoice->DestroyVoice();
    if (s_wetVoice)
        s_wetVoice->DestroyVoice();
    if (s_reverbVoice)
        s_reverbVoice->DestroyVoice();
    if (s_masteringVoice)
        s_masteringVoice->DestroyVoice();
    s_dryVoice = nullptr;
    s_wetVoice = nullptr;
    s_reverbVoice = nullptr;
    s_masteringVoice = nullptr;
    s_xaudio2->UnregisterForCallbacks(&s_engineCallback);
    s_xaudio2->Release();
    s_xaudio2 = nullptr;
}

static void UpdateDeviceId()
{
    s_deviceId.clear();
    IMMDevice *device = nullptr;
    if (!s_deviceEnumerator || FAILED(s_deviceEnumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)))
        return;
    LPWSTR id = nullptr;
    if (SUCCEEDED(device->GetId(&id)) && id)
    {
        s_deviceId = id;
        CoTaskMemFree(id);
    }
    device->Release();
}

static bool OpenOutput()
{

    if (s_deviceEnumerator)
        s_deviceEnumerator->UnregisterEndpointNotificationCallback(&s_deviceNotifications);
    UpdateDeviceId();
    s_deviceLost = false;
    if (s_deviceEnumerator)
        s_deviceEnumerator->RegisterEndpointNotificationCallback(&s_deviceNotifications);

    s_xaudio2 = CreateEngine();
    if (!s_xaudio2)
        return false;
    s_xaudio2->RegisterForCallbacks(&s_engineCallback);
    const int32_t speakerCount = GetWantedSpeakerCount(s_xaudio2);
    if (FAILED(s_xaudio2->CreateMasteringVoice(&s_masteringVoice, (UINT32)speakerCount, (UINT32)s_rate)))
    {
        s_masteringVoice = nullptr;
        CloseOutput();
        return false;
    }
    {
        CriticalSectionLock lock(&s_mixLock.section);
        s_speakerCount = speakerCount;
        for (SndMixerVoice *voice : s_voices)
            voice->gainsValid = false;
    }
    const WAVEFORMATEXTENSIBLE format = GetFloatFormat(speakerCount);
    if (FAILED(s_xaudio2->CreateSourceVoice(&s_dryVoice, &format.Format, XAUDIO2_VOICE_NOPITCH, 1.0f, &s_outputCallback)))
    {
        s_dryVoice = nullptr;
        CloseOutput();
        return false;
    }
    OpenReverb();
    for (uint32_t bufferIndex = 0; bufferIndex < OUTPUT_BUFFER_COUNT; ++bufferIndex)
        SubmitBlock(bufferIndex);
    if (s_wetVoice)
        s_wetVoice->Start(0);
    if (FAILED(s_dryVoice->Start(0)))
    {
        CloseOutput();
        return false;
    }
    return true;
}

static void CloseCinematicEngine()
{
    if (!s_cinematicXAudio2)
        return;
    if (s_cinematicMasteringVoice)
        s_cinematicMasteringVoice->DestroyVoice();
    s_cinematicMasteringVoice = nullptr;
    s_cinematicXAudio2->UnregisterForCallbacks(&s_cinematicEngineCallback);
    s_cinematicXAudio2->Release();
    s_cinematicXAudio2 = nullptr;
}

bool SND_MixerOpen(int32_t rate, SndMixerOutput output)
{
    SND_MixerClose();
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (!s_deviceEnumerator
        && FAILED(CoCreateInstance(
            __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **)&s_deviceEnumerator)))
        s_deviceEnumerator = nullptr;
    s_rate = rate;
    s_wantedOutput = output;
    s_isOpen = OpenOutput();
    return s_isOpen;
}

void SND_MixerClose()
{
    CloseOutput();
    CloseCinematicEngine();
    if (s_deviceEnumerator)
    {
        s_deviceEnumerator->UnregisterEndpointNotificationCallback(&s_deviceNotifications);
        s_deviceEnumerator->Release();
        s_deviceEnumerator = nullptr;
    }
    s_isOpen = false;
}

void SND_MixerUpdate(int32_t msec)
{
    if (!s_isOpen || (s_xaudio2 && !s_deviceLost) || msec - s_reopenTime < 500)
        return;
    s_reopenTime = msec;
    CloseOutput();
    OpenOutput();
}

int32_t SND_MixerGetSpeakerCount()
{
    return s_speakerCount;
}

int32_t SND_MixerGetCpuPercent()
{
    return s_cpuPercent;
}

void SND_MixerSetRoomType(int32_t roomType)
{
    s_roomType = roomType;
    SetReverbRoom();
}

