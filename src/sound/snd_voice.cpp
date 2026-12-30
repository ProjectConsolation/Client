#include "snd_voice.h"
#include "snd_decode.h"

#include <database/zone/load_weapon.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace qos
{

struct SndVoice
{
    void *voice = nullptr;
    std::vector<int16_t> pcm; // of a loaded sound
    SndMilesLevels levels{ 1.0f, 1.0f, 1.0f, 0.5f };
    float wet = 0.0f;
    bool is3D = false;
    float position[3]{};
    float maxDist = 0.0f;
    int32_t baseRate = 0;
};

static SndVoiceBackend s_backend;
static bool s_open;
static float s_masterWet = 1.0f;
static std::vector<SndVoice *> s_voices;

void SND_SetVoiceBackend(const SndVoiceBackend &backend)
{
    s_backend = backend;
}

// mss32.dll 7.2c: 0x2112CD60 (AIL_set_sample_volume_levels). The volume and pan are what AIL_set_sample_volume_pan would
// have needed for the same two levels: left = v * (1 - pan) ^ 0.3, right = v * pan ^ 0.3.
SndMilesLevels SND_MilesSetLevels(float left, float right)
{
    constexpr float EPSILON = 0.0001f;
    SndMilesLevels levels{ left, right, 0.0f, 0.5f };
    if (left > EPSILON)
    {
        const float ratio = powf(right / left, 10.0f / 3.0f);
        levels.pan = ratio / (1.0f + ratio);
        levels.volume = levels.pan < EPSILON ? left : right * powf(levels.pan, -0.3f);
    }
    else if (right > EPSILON)
    {
        levels.pan = 1.0f;
        levels.volume = right;
    }
    return levels;
}

struct SpeakerPlace
{
    SndSpeaker speaker;
    float direction[3]; // right, up, front; all 0: it has none
};

constexpr float DIAGONAL = 0.70710677f;
// mss32.dll 7.2c: 0x21132F82, by the number of speakers.
static const SpeakerPlace s_stereo[] = {
    { SND_SPEAKER_FRONT_LEFT, { -DIAGONAL, 0.0f, DIAGONAL } },
    { SND_SPEAKER_FRONT_RIGHT, { DIAGONAL, 0.0f, DIAGONAL } },
};
static const SpeakerPlace s_quad[] = {
    { SND_SPEAKER_FRONT_LEFT, { -DIAGONAL, 0.0f, DIAGONAL } },
    { SND_SPEAKER_FRONT_RIGHT, { DIAGONAL, 0.0f, DIAGONAL } },
    { SND_SPEAKER_BACK_LEFT, { -DIAGONAL, 0.0f, -DIAGONAL } },
    { SND_SPEAKER_BACK_RIGHT, { DIAGONAL, 0.0f, -DIAGONAL } },
};
static const SpeakerPlace s_surround[] = {
    { SND_SPEAKER_FRONT_LEFT, { -DIAGONAL, 0.0f, DIAGONAL } },
    { SND_SPEAKER_FRONT_RIGHT, { DIAGONAL, 0.0f, DIAGONAL } },
    { SND_SPEAKER_FRONT_CENTER, { 0.0f, 0.0f, 1.0f } },
    { SND_SPEAKER_LOW_FREQUENCY, { 0.0f, 0.0f, 0.0f } },
    { SND_SPEAKER_BACK_LEFT, { -DIAGONAL, 0.0f, -DIAGONAL } },
    { SND_SPEAKER_BACK_RIGHT, { DIAGONAL, 0.0f, -DIAGONAL } },
};
static const SpeakerPlace s_mono[] = { { SND_SPEAKER_FRONT_CENTER, { 0.0f, 0.0f, 1.0f } } };

// mss32.dll 7.2c: 0x2112A650, 0x2112A440. The rolloff factor of the DLL is 0, so the distance only cuts.
void SND_MilesPan(const float *position, float maxDist, int32_t speakerCount, float *gains)
{
    constexpr float FALLOFF_POWER = 3.0f;
    constexpr float PI = 3.1415927f;
    std::fill_n(gains, (int32_t)SND_SPEAKER_COUNT, 0.0f);
    const SpeakerPlace *places = speakerCount == 1 ? s_mono : speakerCount == 2 ? s_stereo : speakerCount == 4 ? s_quad : s_surround;
    if (speakerCount != 1 && speakerCount != 2 && speakerCount != 4)
        speakerCount = (int32_t)SND_SPEAKER_COUNT;
    if (!position)
    {
        for (int32_t i = 0; i < speakerCount; ++i)
            gains[places[i].speaker] = 1.0f;
        return;
    }
    const float distance = sqrtf(position[0] * position[0] + position[1] * position[1] + position[2] * position[2]);
    if (maxDist > 0.0f && distance > maxDist)
        return;
    if (distance <= 0.0001f)
    {
        for (int32_t i = 0; i < speakerCount; ++i)
            gains[places[i].speaker] = sqrtf(1.0f / (float)speakerCount);
        return;
    }

    float weights[SND_SPEAKER_COUNT]{};
    float sum = 0.0f;
    for (int32_t i = 0; i < speakerCount; ++i)
    {
        const float *direction = places[i].direction;
        if (direction[0] == 0.0f && direction[2] == 0.0f)
            continue;
        const float cosine =
            (direction[0] * position[0] + direction[1] * position[1] + direction[2] * position[2]) / distance;
        weights[i] = cosine > 0.9999f ? PI : cosine < -0.9999f ? 0.0f : PI - acosf(cosine);
        sum += weights[i];
    }
    for (int32_t i = 0; i < speakerCount; ++i)
    {
        const float *direction = places[i].direction;
        float gain;
        if (direction[0] == 0.0f && direction[2] == 0.0f)
            gain = sqrtf(1.0f / (float)speakerCount);
        else
            gain = sum > 0.0f ? sqrtf(powf(weights[i], FALLOFF_POWER) / sum) : 0.0f;
        gains[places[i].speaker] = std::clamp(gain / sqrtf(FALLOFF_POWER), 0.0f, 1.0f);
    }
}

// mss32.dll 7.2c: 0x2112F8E1 to 0x2112FC4C. The table at 0x2115B520 gives each speaker one of the levels.
static void UpdateOutput(SndVoice *voice)
{
    if (!voice->voice)
        return;
    SndVoiceOutput output;
    SND_MilesPan(voice->is3D ? voice->position : nullptr, voice->maxDist, s_backend.getSpeakerCount(), output.speakers);
    output.speakers[SND_SPEAKER_FRONT_LEFT] *= voice->levels.left;
    output.speakers[SND_SPEAKER_FRONT_RIGHT] *= voice->levels.right;
    // One speaker plays the left level.
    output.speakers[SND_SPEAKER_FRONT_CENTER] *= s_backend.getSpeakerCount() == 1 ? voice->levels.left : voice->levels.volume;
    output.speakers[SND_SPEAKER_LOW_FREQUENCY] *= voice->levels.volume;
    output.speakers[SND_SPEAKER_BACK_LEFT] *= voice->levels.left;
    output.speakers[SND_SPEAKER_BACK_RIGHT] *= voice->levels.right;
    output.wet = voice->levels.volume * voice->wet * s_masterWet;
    s_backend.setOutput(voice->voice, &output);
}

bool SND_VoicesOpen(int32_t rate, bool stereo)
{
    s_open = s_backend.open && s_backend.open(rate, stereo);
    return s_open;
}

void SND_VoicesClose()
{
    while (!s_voices.empty())
        SND_VoiceDestroy(s_voices.back());
    if (s_open)
        s_backend.close();
    s_open = false;
    s_masterWet = 1.0f;
}

void SND_VoicesUpdate(int32_t msec)
{
    const int32_t speakerCount = s_backend.getSpeakerCount();
    s_backend.update(msec);
    // Another output device can have other speakers.
    if (speakerCount != s_backend.getSpeakerCount())
        for (SndVoice *voice : s_voices)
            UpdateOutput(voice);
}

bool SND_VoicesAreOpen()
{
    return s_open;
}

int32_t SND_VoicesCpuPercent()
{
    return s_backend.getCpuPercent();
}

void SND_VoicesSetRoom(int32_t roomType, float masterWet)
{
    s_backend.setRoomType(roomType);
    s_masterWet = masterWet;
    for (SndVoice *voice : s_voices)
        UpdateOutput(voice);
}

SndVoice *SND_VoiceCreate()
{
    void *handle = s_backend.createVoice();
    if (!handle)
        return nullptr;
    SndVoice *voice = new SndVoice;
    voice->voice = handle;
    s_voices.push_back(voice);
    return voice;
}

SndVoice *SND_VoiceOpenStream(uint8_t *file, uint32_t size, uint32_t loopStart, uint32_t loopEnd)
{
    if (loopEnd > loopStart && loopEnd <= size)
    {
        // Miles jumps from loopEnd back to loopStart. The decoder then goes on at the next whole frame, so the loop is
        // the frames that lie in the block.
        // SUQOS: DEVIATION - the first pass starts at the block too, the mixer has no loop points. The DLL plays the
        // frame or two in front of it once: the silence the encoder put there.
        const Mp3Range range = Mp3_FindFrames(file, size, loopStart, loopEnd);
        if (range.end > range.begin)
        {
            memmove(file, file + range.begin, range.end - range.begin);
            size = range.end - range.begin;
        }
    }
    void *handle = s_backend.openStream(file, size);
    if (!handle)
        return nullptr;
    SndVoice *voice = new SndVoice;
    voice->voice = handle;
    voice->baseRate = s_backend.getRate(handle);
    s_voices.push_back(voice);
    return voice;
}

void SND_VoiceDestroy(SndVoice *voice)
{
    if (!voice)
        return;
    s_backend.destroyVoice(voice->voice);
    s_voices.erase(std::remove(s_voices.begin(), s_voices.end(), voice), s_voices.end());
    delete voice;
}

// AIL_set_sample_info. The sound is decoded here, so it may be unloaded while it plays.
bool SND_VoiceSetSound(SndVoice *voice, const MssSound *sound)
{
    s_backend.end(voice->voice);
    if (!MssSound_Decode(*sound, &voice->pcm))
        return false;
    const SndPcm pcm = { voice->pcm.data(), (uint32_t)(voice->pcm.size() / (uint32_t)sound->channels), sound->rate,
        (uint32_t)sound->channels };
    s_backend.setSound(voice->voice, &pcm);
    voice->baseRate = (int32_t)sound->rate;
    voice->is3D = false;
    voice->maxDist = 0.0f;
    return true;
}

void SND_VoiceResume(SndVoice *voice)
{
    s_backend.resume(voice->voice);
}

void SND_VoiceStop(SndVoice *voice)
{
    s_backend.stop(voice->voice);
}

void SND_VoiceEnd(SndVoice *voice)
{
    s_backend.end(voice->voice);
}

bool SND_VoiceIsDone(const SndVoice *voice)
{
    return s_backend.isDone(voice->voice);
}

uint32_t SND_VoiceGetChannels(const SndVoice *voice)
{
    return s_backend.getChannels(voice->voice);
}

int32_t SND_VoiceGetRate(const SndVoice *voice)
{
    return s_backend.getRate(voice->voice);
}

void SND_VoiceSetRate(SndVoice *voice, int32_t rate)
{
    s_backend.setRate(voice->voice, rate);
}

void SND_VoiceSetLooping(SndVoice *voice, bool looping)
{
    s_backend.setLooping(voice->voice, looping);
}

void SND_VoiceGetMsPosition(const SndVoice *voice, int32_t *total, int32_t *current)
{
    int32_t totalMsec = 0, currentMsec = 0;
    s_backend.getMsPosition(voice->voice, &totalMsec, &currentMsec);
    if (total)
        *total = totalMsec;
    if (current)
        *current = currentMsec;
}

// mss32.dll 7.2c: 0x2112E8F0
void SND_VoiceGetMsPositionAtRate(const SndVoice *voice, int32_t *total, int32_t *current)
{
    int32_t totalMsec, currentMsec;
    SND_VoiceGetMsPosition(voice, &totalMsec, &currentMsec);
    const int32_t rate = SND_VoiceGetRate(voice);
    const double scale = rate > 0 ? (double)voice->baseRate / rate : 0.0;
    if (total)
        *total = (int32_t)(totalMsec * scale);
    if (current)
        *current = (int32_t)(currentMsec * scale);
}

void SND_VoiceSetMsPosition(SndVoice *voice, int32_t msec)
{
    s_backend.setMsPosition(voice->voice, msec);
}

void SND_VoiceSetLevels(SndVoice *voice, float left, float right)
{
    voice->levels = SND_MilesSetLevels(left, right);
    UpdateOutput(voice);
}

void SND_VoiceGetLevels(const SndVoice *voice, float *left, float *right)
{
    if (left)
        *left = voice->levels.left;
    if (right)
        *right = voice->levels.right;
}

// mss32.dll 7.2c: AIL_sample_volume_pan, 0x211168E0
void SND_VoiceGetVolumePan(const SndVoice *voice, float *volume, float *pan)
{
    if (volume)
        *volume = powf(voice->levels.volume, 0.6f);
    if (pan)
        *pan = voice->levels.pan;
}

void SND_VoiceSetReverbLevel(SndVoice *voice, float wet)
{
    if (voice->wet == wet)
        return;
    voice->wet = wet;
    UpdateOutput(voice);
}

void SND_VoiceSet3DPosition(SndVoice *voice, float x, float y, float z)
{
    voice->is3D = true;
    voice->position[0] = x;
    voice->position[1] = y;
    voice->position[2] = z;
    UpdateOutput(voice);
}

void SND_VoiceGet3DPosition(const SndVoice *voice, float *x, float *y, float *z)
{
    *x = voice->position[0];
    *y = voice->position[1];
    *z = voice->position[2];
}

void SND_VoiceSet3DDistance(SndVoice *voice, float maxDist)
{
    voice->maxDist = maxDist;
}

void SND_VoiceSetEq(SndVoice *voice, const SndEqBand *bands)
{
    s_backend.setEq(voice->voice, bands);
}

} // namespace qos
