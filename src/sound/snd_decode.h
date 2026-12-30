#pragma once

// The sounds of the zones and packs as samples. No engine, no device.

#include <cstdint>
#include <vector>

namespace qos
{

struct MssSound;
struct SoundFile;

// The file was found when: pack != SOUND_PACK_NONE.
struct SoundPackEntry
{
    int32_t pack;
    uint32_t offset;
    uint32_t size;
};
SoundPackEntry SoundFile_GetPackEntry(const SoundFile &file, int32_t language);
// Reads main/bxpack<pack>.bin of the game folder. The caller frees the data (free). Null: not there.
uint8_t *SoundPack_Read(const char *gameFolder, const SoundPackEntry &entry);

// IMA ADPCM (what every stock sound is) and PCM of 8 or 16 bits, to 16 bits. False for another format or bad sizes.
bool MssSound_Decode(const MssSound &sound, std::vector<int16_t> *samples);

struct Mp3Frame
{
    uint32_t offset;
    uint32_t size;
    uint32_t sampleCount; // of each channel
    uint32_t rate;
    uint32_t channels;
};
// Finds the next frame at or behind offset by its header. A frame at the end of the file may be cut.
bool Mp3_NextFrame(const uint8_t *file, uint32_t size, uint32_t offset, Mp3Frame *frame);

struct Mp3Range
{
    uint32_t begin;
    uint32_t end;
};
// The whole frames that lie between the two places. Empty (0, 0) when there are none.
Mp3Range Mp3_FindFrames(const uint8_t *file, uint32_t size, uint32_t begin, uint32_t end);

struct Mp3Info
{
    uint32_t frameCount;
    uint32_t sampleCount; // of each channel
    uint32_t rate;
    uint32_t channels;
    uint32_t begin;       // of the first frame
    uint32_t end;         // of the last frame
    uint32_t junk;        // bytes between frames
};
bool Mp3_GetInfo(const uint8_t *file, uint32_t size, Mp3Info *info);
// Decodes a part of the file. Counts the frames the decoder gave nothing for.
bool Mp3_Decode(const uint8_t *file, uint32_t size, std::vector<int16_t> *samples, uint32_t *badFrames);

} // namespace qos
