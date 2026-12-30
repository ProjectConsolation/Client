#include "snd_decode.h"

#include <database/zone/load_weapon.h>
#include <minimp3/minimp3.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

constexpr int32_t FORMAT_PCM = 1;
constexpr int32_t FORMAT_IMA_ADPCM = 17;

SoundPackEntry SoundFile_GetPackEntry(const SoundFile &file, int32_t language)
{
    if (language < 0 || language >= SOUND_LANGUAGE_COUNT)
        return { SOUND_PACK_NONE, 0, 0 };
    return { file.pack[language], file.packOffset[language], file.packSize[language] };
}

uint8_t *SoundPack_Read(const char *gameFolder, const SoundPackEntry &entry)
{
    if (!entry.size)
        return nullptr;
    char path[1024];
    snprintf(path, sizeof(path), "%s/main/bxpack%03d.bin", gameFolder, entry.pack);
    FILE *file = nullptr;
    if (fopen_s(&file, path, "rb") || !file)
        return nullptr;
    uint8_t *data = nullptr;
    if (!_fseeki64(file, entry.offset, SEEK_SET))
    {
        data = (uint8_t *)malloc(entry.size);
        if (data && fread(data, 1, entry.size, file) != entry.size)
        {
            free(data);
            data = nullptr;
        }
    }
    fclose(file);
    return data;
}

static const int16_t s_imaSteps[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
    1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132,
    7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};
static const int8_t s_imaIndexes[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

struct ImaChannel
{
    int32_t predictor;
    int32_t stepIndex;
};

static int16_t DecodeImaNibble(ImaChannel *channel, uint32_t nibble)
{
    const int32_t step = s_imaSteps[channel->stepIndex];
    int32_t difference = step >> 3;
    if (nibble & 4)
        difference += step;
    if (nibble & 2)
        difference += step >> 1;
    if (nibble & 1)
        difference += step >> 2;
    channel->predictor = std::clamp(nibble & 8 ? channel->predictor - difference : channel->predictor + difference, -32768, 32767);
    channel->stepIndex = std::clamp(channel->stepIndex + s_imaIndexes[nibble & 7], 0, 88);
    return (int16_t)channel->predictor;
}

// Blocks of a header for each channel (first sample, step index), then groups of 4 bytes for each channel.
static bool DecodeImaAdpcm(const MssSound &sound, std::vector<int16_t> *samples)
{
    const uint32_t channels = (uint32_t)sound.channels;
    const uint32_t groupSize = 4 * channels;
    if (sound.blockSize < groupSize || sound.dataLen < groupSize || !sound.samples)
        return false;
    samples->assign((size_t)sound.samples * channels, 0);
    uint32_t frame = 0;
    for (uint32_t offset = 0; offset + groupSize <= sound.dataLen && frame < sound.samples; offset += sound.blockSize)
    {
        const uint8_t *block = sound.data + offset;
        const uint32_t blockSize = std::min(sound.blockSize, sound.dataLen - offset);
        ImaChannel state[2];
        for (uint32_t channel = 0; channel < channels; ++channel)
        {
            const uint8_t *header = &block[4 * channel];
            state[channel].predictor = (int16_t)(header[0] | header[1] << 8);
            state[channel].stepIndex = std::min((int32_t)header[2], 88);
            (*samples)[(size_t)frame * channels + channel] = (int16_t)state[channel].predictor;
        }
        ++frame;
        for (uint32_t group = groupSize; group + groupSize <= blockSize && frame < sound.samples; group += groupSize)
        {
            const uint32_t count = std::min(sound.samples - frame, 8u);
            for (uint32_t channel = 0; channel < channels; ++channel)
            {
                const uint8_t *bytes = &block[group + 4 * channel];
                for (uint32_t i = 0; i < count; ++i)
                {
                    const uint32_t nibble = bytes[i / 2] >> (i & 1 ? 4 : 0) & 0xF;
                    (*samples)[((size_t)frame + i) * channels + channel] = DecodeImaNibble(&state[channel], nibble);
                }
            }
            frame += count;
        }
    }
    return true;
}

static bool DecodePcm(const MssSound &sound, std::vector<int16_t> *samples)
{
    if (sound.bits == 16)
    {
        samples->resize(sound.dataLen / (2 * (uint32_t)sound.channels) * (uint32_t)sound.channels);
        memcpy(samples->data(), sound.data, samples->size() * sizeof(int16_t));
    }
    else if (sound.bits == 8)
    {
        samples->resize(sound.dataLen / (uint32_t)sound.channels * (uint32_t)sound.channels);
        for (size_t i = 0; i < samples->size(); ++i)
            (*samples)[i] = (int16_t)(((int32_t)sound.data[i] - 128) * 256);
    }
    return !samples->empty();
}

bool MssSound_Decode(const MssSound &sound, std::vector<int16_t> *samples)
{
    samples->clear();
    if (!sound.data || !sound.dataLen || !sound.rate || sound.channels < 1 || sound.channels > 2)
        return false;
    if (sound.format == FORMAT_IMA_ADPCM)
        return DecodeImaAdpcm(sound, samples);
    if (sound.format == FORMAT_PCM)
        return DecodePcm(sound, samples);
    return false;
}

static bool ParseMp3Header(const uint8_t *header, Mp3Frame *frame)
{
    static const uint16_t bitrates[2][16] = {
        { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 }, // MPEG 1
        { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 },     // MPEG 2 and 2.5
    };
    static const uint32_t rates[4] = { 44100, 48000, 32000, 0 };
    if (header[0] != 0xFF || (header[1] & 0xE0) != 0xE0)
        return false;
    const uint32_t version = header[1] >> 3 & 3; // 3: 1, 2: 2, 0: 2.5
    const uint32_t layer = header[1] >> 1 & 3;   // 1: layer III
    const uint32_t bitrate = bitrates[version == 3 ? 0 : 1][header[2] >> 4];
    uint32_t rate = rates[header[2] >> 2 & 3];
    if (version == 1 || layer != 1 || !bitrate || !rate)
        return false;
    rate >>= version == 3 ? 0 : version == 2 ? 1 : 2;
    frame->rate = rate;
    frame->channels = (header[3] >> 6) == 3 ? 1 : 2;
    frame->sampleCount = version == 3 ? 1152 : 576;
    frame->size = frame->sampleCount / 8 * bitrate * 1000 / rate + (header[2] >> 1 & 1);
    return true;
}

bool Mp3_NextFrame(const uint8_t *file, uint32_t size, uint32_t offset, Mp3Frame *frame)
{
    for (; (uint64_t)offset + 4 <= size; ++offset)
    {
        if (!ParseMp3Header(&file[offset], frame))
            continue;
        // The next frame must follow, or the file must end.
        const uint64_t next = (uint64_t)offset + frame->size;
        Mp3Frame following;
        if (next + 4 <= size
            && (!ParseMp3Header(&file[next], &following) || following.rate != frame->rate || following.channels != frame->channels))
            continue;
        frame->offset = offset;
        return true;
    }
    return false;
}

Mp3Range Mp3_FindFrames(const uint8_t *file, uint32_t size, uint32_t begin, uint32_t end)
{
    Mp3Range range{};
    Mp3Frame frame;
    for (uint32_t offset = begin; Mp3_NextFrame(file, size, offset, &frame) && frame.offset + frame.size <= end;
         offset = frame.offset + frame.size)
    {
        if (!range.end)
            range.begin = frame.offset;
        range.end = frame.offset + frame.size;
    }
    return range;
}

bool Mp3_GetInfo(const uint8_t *file, uint32_t size, Mp3Info *info)
{
    *info = {};
    Mp3Frame frame;
    for (uint32_t offset = 0; Mp3_NextFrame(file, size, offset, &frame); offset = frame.offset + frame.size)
    {
        if (!info->frameCount)
        {
            info->begin = frame.offset;
            info->rate = frame.rate;
            info->channels = frame.channels;
        }
        else
        {
            info->junk += frame.offset - offset;
        }
        ++info->frameCount;
        info->sampleCount += frame.sampleCount;
        info->end = frame.offset + frame.size;
    }
    return info->frameCount != 0;
}

bool Mp3_Decode(const uint8_t *file, uint32_t size, std::vector<int16_t> *samples, uint32_t *badFrames)
{
    samples->clear();
    *badFrames = 0;
    mp3dec_t decoder;
    mp3dec_init(&decoder);
    static int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    for (uint32_t offset = 0; offset < size;)
    {
        mp3dec_frame_info_t info;
        const int count = mp3dec_decode_frame(&decoder, file + offset, (int)(size - offset), pcm, &info);
        if (info.frame_bytes <= 0)
            break;
        if (count > 0)
            samples->insert(samples->end(), pcm, pcm + (size_t)count * info.channels);
        else
            ++*badFrames;
        offset += (uint32_t)info.frame_bytes;
    }
    return !samples->empty();
}

} // namespace qos
