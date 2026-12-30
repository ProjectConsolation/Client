#pragma once

// The one interface between the sound system and what makes the sound.
//   snd_driver.cpp -> SND_Voice*   what the DLL asks of Miles, with Miles' own level and panning rules (snd_voice.cpp)
//   snd_voice.cpp  -> SndVoiceBackend   the mixer (snd_voice_mixer.cpp) or a tool without a device (sound_check.cpp)

#include <cstdint>

namespace qos
{

struct MssSound;

enum SndSpeaker : int32_t
{
    SND_SPEAKER_FRONT_LEFT = 0,
    SND_SPEAKER_FRONT_RIGHT = 1,
    SND_SPEAKER_FRONT_CENTER = 2,
    SND_SPEAKER_LOW_FREQUENCY = 3,
    SND_SPEAKER_BACK_LEFT = 4,
    SND_SPEAKER_BACK_RIGHT = 5,
    SND_SPEAKER_COUNT = 6,
};

// Names at 0x1055FE34.
enum SND_EQTYPE : int32_t
{
    SND_EQTYPE_LOWPASS = 0,
    SND_EQTYPE_HIGHPASS = 1,
    SND_EQTYPE_LOWSHELF = 2,
    SND_EQTYPE_HIGHSHELF = 3,
    SND_EQTYPE_BELL = 4,
    SND_EQTYPE_COUNT = 5,
};

constexpr int32_t SND_EQ_BANDS = 3;

struct SndEqBand
{
    SND_EQTYPE type;
    float gain; // dB
    float freq; // Hz
    float q;
    bool enabled;
};

struct SndPcm
{
    const int16_t *samples; // interleaved; must live until the voice ends or gets another sound
    uint32_t frameCount;
    uint32_t rate;
    uint32_t channels;
};

// What a voice plays with. A mono source goes to each speaker with its gain. Of a stereo source the left channel
// goes to the left speakers, the right one to the right speakers, and half of each to the center and the subwoofer.
struct SndVoiceOutput
{
    float speakers[SND_SPEAKER_COUNT];
    float wet; // into the room's reverb, both sides
};

// All functions are called on the main thread.
struct SndVoiceBackend
{
    // stereo: the speakers Windows is set up for; else mono.
    bool (*open)(int32_t rate, bool stereo);
    void (*close)();
    void (*update)(int32_t msec);
    int32_t (*getSpeakerCount)(); // 1, 2, 4 or 6
    int32_t (*getCpuPercent)();
    void (*setRoomType)(int32_t roomType);

    void *(*createVoice)();
    // Takes the file (malloc). Null when it cannot be played. The voice waits for resume.
    void *(*openStream)(uint8_t *file, uint32_t size);
    void (*destroyVoice)(void *voice);
    void (*setSound)(void *voice, const SndPcm *sound); // rewinds, resets the rate and waits for resume
    void (*resume)(void *voice);
    void (*stop)(void *voice); // keeps the place
    void (*end)(void *voice);
    bool (*isDone)(const void *voice);
    uint32_t (*getChannels)(const void *voice);
    int32_t (*getRate)(const void *voice);
    void (*setRate)(void *voice, int32_t rate);
    void (*setLooping)(void *voice, bool looping);
    // In milliseconds of the sound at its own rate.
    void (*getMsPosition)(const void *voice, int32_t *total, int32_t *current);
    void (*setMsPosition)(void *voice, int32_t msec);
    void (*setOutput)(void *voice, const SndVoiceOutput *output);
    void (*setEq)(void *voice, const SndEqBand *bands); // SND_EQ_BANDS of them
};

const SndVoiceBackend &SND_GetMixerBackend(); // snd_voice_mixer.cpp
void SND_SetVoiceBackend(const SndVoiceBackend &backend);

struct SndVoice;

bool SND_VoicesOpen(int32_t rate, bool stereo);
void SND_VoicesClose();
void SND_VoicesUpdate(int32_t msec);
bool SND_VoicesAreOpen();
int32_t SND_VoicesCpuPercent();
// AIL_set_room_type and AIL_set_digital_master_reverb_levels(1, wet).
void SND_VoicesSetRoom(int32_t roomType, float masterWet);

SndVoice *SND_VoiceCreate();
// loopStart, loopEnd: the part of the file that repeats, in bytes like AIL_set_stream_loop_block; loopEnd 0: no loop.
SndVoice *SND_VoiceOpenStream(uint8_t *file, uint32_t size, uint32_t loopStart, uint32_t loopEnd);
void SND_VoiceDestroy(SndVoice *voice);
bool SND_VoiceSetSound(SndVoice *voice, const MssSound *sound);
void SND_VoiceResume(SndVoice *voice);
void SND_VoiceStop(SndVoice *voice);
void SND_VoiceEnd(SndVoice *voice);
bool SND_VoiceIsDone(const SndVoice *voice);
uint32_t SND_VoiceGetChannels(const SndVoice *voice);
int32_t SND_VoiceGetRate(const SndVoice *voice);
void SND_VoiceSetRate(SndVoice *voice, int32_t rate);
void SND_VoiceSetLooping(SndVoice *voice, bool looping);
// The length and the place, at the rate the sound was made for.
void SND_VoiceGetMsPosition(const SndVoice *voice, int32_t *total, int32_t *current);
// The same at the rate it is played with, as AIL_sample_ms_position counts loaded sounds.
void SND_VoiceGetMsPositionAtRate(const SndVoice *voice, int32_t *total, int32_t *current);
void SND_VoiceSetMsPosition(SndVoice *voice, int32_t msec);
void SND_VoiceSetLevels(SndVoice *voice, float left, float right);
void SND_VoiceGetLevels(const SndVoice *voice, float *left, float *right);
void SND_VoiceGetVolumePan(const SndVoice *voice, float *volume, float *pan);
void SND_VoiceSetReverbLevel(SndVoice *voice, float wet);
// In the listener's space: x to the right, y up, z to the front, in inches.
void SND_VoiceSet3DPosition(SndVoice *voice, float x, float y, float z);
void SND_VoiceGet3DPosition(const SndVoice *voice, float *x, float *y, float *z);
void SND_VoiceSet3DDistance(SndVoice *voice, float maxDist); // silent beyond it
void SND_VoiceSetEq(SndVoice *voice, const SndEqBand *bands);

// Miles 7.2c's level rules, for the voices and the check program.
struct SndMilesLevels
{
    float left;
    float right;
    float volume; // of the center, the subwoofer and the reverb
    float pan;
};
SndMilesLevels SND_MilesSetLevels(float left, float right);
// The gain of each speaker for a sound at a place. position null: no 3D.
void SND_MilesPan(const float *position, float maxDist, int32_t speakerCount, float *gains);

} // namespace qos
