#include "zone_stream.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace qos
{

uint8_t *g_streamPos;
uint32_t g_streamPosIndex;

struct StreamPosInfo
{
    uint8_t *pos;
    uint32_t index;
    size_t wideTempSize;
};

struct StreamWideRange
{
    uint32_t offset;
    uint32_t diskStride;
    uint32_t count;
    uint32_t wideStride;
    uint8_t *wide;
};

struct StreamBlock
{
    uint8_t *data;
    uint32_t size;
};

static StreamBlock g_streamBlocks[XFILE_BLOCK_COUNT];
static uint8_t *g_streamPosArray[XFILE_BLOCK_COUNT];
static StreamPosInfo g_streamPosStack[64];
static uint32_t g_streamPosStackIndex;
static std::vector<StreamWideRange> g_streamWide[XFILE_BLOCK_COUNT];
static std::vector<const void *> g_streamPointers;

static ZoneReader *g_zoneReader;
static ZoneMemory *g_zoneMemory;

static constexpr size_t ZONE_CHUNK_SIZE = 4 << 20;

static constexpr size_t WIDE_TEMP_SIZE = 1 << 20;
alignas(16) static uint8_t g_wideTemp[WIDE_TEMP_SIZE];
static size_t g_wideTempSize;

static std::vector<uint32_t> g_zoneScriptStrings;
// SUQOS: DEVIATION - the DLL gives a zone's strings back when it is unloaded. They repeat from map to map,
// so they are kept, and the assets' strings need no marking.
static std::deque<std::string> g_scriptStrings(1);
static std::unordered_map<std::string, uint32_t> g_scriptStringIndex;

void *Zone_Alloc(size_t size)
{
    ZoneMemory &memory = *g_zoneMemory;
    size = (size + 15) & ~(size_t)15;
    if (size > memory.left)
    {
        const size_t chunkSize = std::max(size, ZONE_CHUNK_SIZE);
        void *chunk = calloc(1, chunkSize);
        if (!chunk)
            Zone_Error("out of memory (%zu bytes)", chunkSize);
        memory.chunks.push_back(chunk);
        memory.total += chunkSize;
        // A large block of its own leaves the rest of the current chunk in use.
        if (size >= ZONE_CHUNK_SIZE)
            return chunk;
        memory.pos = (uint8_t *)chunk;
        memory.left = chunkSize;
    }
    void *result = memory.pos;
    memory.pos += size;
    memory.left -= size;
    return result;
}

void Zone_FreeMemory(ZoneMemory *memory)
{
    for (void *chunk : memory->chunks)
        free(chunk);
    *memory = ZoneMemory();
}

void DB_InitStreams(const XFileHeader &header, ZoneReader *reader, ZoneMemory *memory)
{
    DB_FreeStreams();
    g_zoneReader = reader;
    g_zoneMemory = memory;
    for (uint32_t i = 0; i < XFILE_BLOCK_COUNT; ++i)
    {
        g_streamBlocks[i].size = header.blockSize[i];
        g_streamBlocks[i].data = (uint8_t *)Zone_Alloc((size_t)header.blockSize[i] + 16);
        g_streamPosArray[i] = g_streamBlocks[i].data;
    }
    g_wideTempSize = 0;
    g_streamPosIndex = XFILE_BLOCK_TEMP;
    g_streamPos = g_streamPosArray[XFILE_BLOCK_TEMP];
    g_streamPosStackIndex = 0;
}

void DB_FreeStreams()
{
    for (std::vector<StreamWideRange> &ranges : g_streamWide)
        ranges.clear();
    g_streamPointers.clear();
    g_zoneScriptStrings.clear();
    g_zoneReader = nullptr;
    g_zoneMemory = nullptr;
}

static uint32_t DB_BlockOffset(uint32_t index, const uint8_t *pos)
{
    return (uint32_t)(pos - g_streamBlocks[index].data);
}

ZoneResult DB_EndStreams(char *report, size_t reportSize)
{
    g_streamPosArray[g_streamPosIndex] = g_streamPos;
    const bool atEnd = g_zoneReader->IsAtEnd();
    bool full = true;
    int length = snprintf(report, reportSize, "%s", atEnd ? "all data read" : "DATA LEFT OVER");
    // The temp block only has to be large enough, so it is not compared.
    for (uint32_t i = XFILE_BLOCK_RUNTIME; i < XFILE_BLOCK_COUNT; ++i)
    {
        const uint32_t used = DB_BlockOffset(i, g_streamPosArray[i]);
        if (used != g_streamBlocks[i].size)
            full = false;
        if (length > 0 && (size_t)length < reportSize)
            length += snprintf(report + length, reportSize - length, " b%u %u/%u", i, used, g_streamBlocks[i].size);
    }
    if (g_streamPosStackIndex || !atEnd)
        return ZoneResult::Bad;
    return full ? ZoneResult::Exact : ZoneResult::SpareRoom;
}

static void DB_SetStreamIndex(uint32_t index)
{
    if (index == g_streamPosIndex)
        return;
    g_streamPosArray[g_streamPosIndex] = g_streamPos;
    g_streamPosIndex = index;
    g_streamPos = g_streamPosArray[index];
}

// jb_mp_s: 0x103CA670
void DB_PushStreamPos(uint32_t index)
{
    if (g_streamPosStackIndex >= std::size(g_streamPosStack))
        Zone_Error("zone stream stack overflow");
    StreamPosInfo &entry = g_streamPosStack[g_streamPosStackIndex++];
    entry.index = g_streamPosIndex;
    DB_SetStreamIndex(index);
    entry.pos = g_streamPos;
    entry.wideTempSize = g_wideTempSize;
}

// jb_mp_s: 0x103CA610
void DB_PopStreamPos()
{
    if (!g_streamPosStackIndex)
        Zone_Error("zone stream stack underflow");
    const StreamPosInfo &entry = g_streamPosStack[--g_streamPosStackIndex];
    if (g_streamPosIndex == XFILE_BLOCK_TEMP)
    {
        g_streamPos = entry.pos;
        g_wideTempSize = entry.wideTempSize;
    }
    DB_SetStreamIndex(entry.index);
}

uint8_t *DB_AllocStreamPos(int32_t alignmentMask)
{
    // Alignment is of the 32-bit position; the blocks start on 16 bytes here and in the DLL.
    const uint32_t offset = DB_BlockOffset(g_streamPosIndex, g_streamPos);
    g_streamPos = g_streamBlocks[g_streamPosIndex].data + ((offset + alignmentMask) & ~(uint32_t)alignmentMask);
    return g_streamPos;
}

void DB_IncStreamPos(size_t size)
{
    const uint32_t offset = DB_BlockOffset(g_streamPosIndex, g_streamPos);
    if (size > (size_t)g_streamBlocks[g_streamPosIndex].size - std::min(offset, g_streamBlocks[g_streamPosIndex].size))
        Zone_Error("block %u overrun: %zu bytes at %u of %u", g_streamPosIndex, size, offset,
            g_streamBlocks[g_streamPosIndex].size);
    g_streamPos += size;
}

// jb_mp_s: 0x103CA6E0
DiskPtr *DB_InsertPointer()
{
    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    DiskPtr *slot = (DiskPtr *)DB_AllocStreamPos(3);
    DB_IncStreamPos(sizeof(DiskPtr));
    *slot = 0;
    DB_PopStreamPos();
    return slot;
}

void *DB_AllocWide(size_t size)
{
    size = (size + 15) & ~(size_t)15;
    if (g_streamPosIndex != XFILE_BLOCK_TEMP)
        return Zone_Alloc(size);
    if (size > WIDE_TEMP_SIZE - g_wideTempSize)
        Zone_Error("out of temp memory for zone structs (%zu bytes)", size);
    void *wide = &g_wideTemp[g_wideTempSize];
    g_wideTempSize += size;
    memset(wide, 0, size);
    return wide;
}

void DB_RegisterWide(const void *disk, size_t diskStride, void *wide, size_t wideStride, size_t count)
{
    if (g_streamPosIndex == XFILE_BLOCK_TEMP || !count)
        return;
    const uint32_t offset = DB_BlockOffset(g_streamPosIndex, (const uint8_t *)disk);
    std::vector<StreamWideRange> &ranges = g_streamWide[g_streamPosIndex];
    ranges.push_back({ offset, (uint32_t)diskStride, (uint32_t)count, (uint32_t)wideStride, (uint8_t *)wide });
}

static constexpr uint32_t STREAM_POINTER_TAG = 0xC0000000;

void DB_SetPointer(DiskPtr *slot, const void *pointer)
{
    if (!pointer)
    {
        *slot = 0;
        return;
    }
    *slot = STREAM_POINTER_TAG | (uint32_t)g_streamPointers.size();
    g_streamPointers.push_back(pointer);
}

static uint8_t *DB_OffsetToBlock(DiskPtr disk, uint32_t size, uint32_t *blockIndex, uint32_t *blockOffset)
{
    const uint32_t index = (disk - 1) >> 29;
    const uint32_t offset = (disk - 1) & 0x1FFFFFFF;
    if (index >= XFILE_BLOCK_COUNT || (uint64_t)offset + size > g_streamBlocks[index].size)
        Zone_Error("bad zone offset 0x%08X", disk);
    // Data that is not loaded yet cannot be named: such an offset means the reader lost its place.
    const uint8_t *used = index == g_streamPosIndex ? g_streamPos : g_streamPosArray[index];
    if (offset >= DB_BlockOffset(index, used))
        Zone_Error("zone offset 0x%08X is ahead of the stream", disk);
    if (blockIndex)
        *blockIndex = index;
    if (blockOffset)
        *blockOffset = offset;
    return &g_streamBlocks[index].data[offset];
}

void *DB_ConvertOffsetToPointer(DiskPtr offset)
{
    return DB_OffsetToBlock(offset, 1, nullptr, nullptr);
}

void *DB_ConvertOffsetToAlias(DiskPtr offset)
{
    const DiskPtr token = *(const DiskPtr *)DB_OffsetToBlock(offset, sizeof(DiskPtr), nullptr, nullptr);
    if (!token)
        return nullptr;
    const uint32_t pointerIndex = token & ~STREAM_POINTER_TAG;
    if ((token & STREAM_POINTER_TAG) != STREAM_POINTER_TAG || pointerIndex >= g_streamPointers.size())
        Zone_Error("zone alias 0x%08X names a slot without a pointer (0x%08X)", offset, token);
    return (void *)g_streamPointers[pointerIndex];
}

void *DB_ConvertOffsetToWide(DiskPtr offset)
{
    uint32_t blockIndex, blockOffset;
    DB_OffsetToBlock(offset, 1, &blockIndex, &blockOffset);
    const std::vector<StreamWideRange> &ranges = g_streamWide[blockIndex];
    auto range = std::upper_bound(ranges.begin(), ranges.end(), blockOffset,
        [](uint32_t value, const StreamWideRange &other) { return value < other.offset; });
    if (range != ranges.begin())
    {
        --range;
        const uint32_t structIndex = (blockOffset - range->offset) / range->diskStride;
        if (structIndex < range->count && range->offset + structIndex * range->diskStride == blockOffset)
            return range->wide + (size_t)structIndex * range->wideStride;
    }
    Zone_Error("zone offset 0x%08X names no loaded struct", offset);
}

void Load_Stream(void *ptr, size_t size)
{
    if (ptr != g_streamPos)
        Zone_Error("zone struct is not at the stream position");
    if (!size)
        return;
    DB_IncStreamPos(size);
    if (g_streamPosIndex == XFILE_BLOCK_RUNTIME)
        memset(ptr, 0, size);
    else
        g_zoneReader->Read(ptr, size);
}

// jb_mp_s: 0x103CA470
static const char *Load_XStringCustom()
{
    char *string = (char *)g_streamPos;
    char *pos = string;
    do
    {
        DB_IncStreamPos(1);
        g_zoneReader->Read(pos, 1);
    } while (*pos++);
    return string;
}

void Load_XString(DiskPtr disk, const char **str)
{
    if (!disk)
        *str = nullptr;
    else if (disk == DISK_PTR_INLINE)
        *str = Load_XStringCustom();
    else
        *str = (const char *)DB_ConvertOffsetToPointer(disk);
}

// jb_mp_s: 0x103CA500
uint32_t Load_TempString(DiskPtr disk)
{
    const char *string;
    Load_XString(disk, &string);
    return string ? Zone_InternString(string) : 0;
}

static ZoneStringTable s_stringTable;

void Zone_SetStringTable(const ZoneStringTable &table)
{
    s_stringTable = table;
}

uint32_t Zone_InternString(const char *string)
{
    if (s_stringTable.intern)
        return s_stringTable.intern(string);
    const auto [entry, added] = g_scriptStringIndex.try_emplace(string, (uint32_t)g_scriptStrings.size());
    if (added)
        g_scriptStrings.emplace_back(string);
    return entry->second;
}

const char *Zone_ScriptString(uint32_t string)
{
    if (s_stringTable.text)
        return string ? s_stringTable.text(string) : "";
    return string < g_scriptStrings.size() ? g_scriptStrings[string].c_str() : "<bad script string>";
}

// jb_mp_s: 0x103DDF10, 0x103D3B80
void Load_ScriptStringList(DiskPtr strings, int32_t count)
{
    if (!strings)
        return;
    DB_AllocStreamPos(3);
    const DiskPtr *list = Load_Disk<DiskPtr>(count);
    g_zoneScriptStrings.resize(count);
    for (int32_t i = 0; i < count; ++i)
        g_zoneScriptStrings[i] = Load_TempString(list[i]);
}

void Load_ScriptStringArray(uint16_t *strings, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
    {
        if (!strings[i] && g_zoneScriptStrings.empty())
            continue;
        if (strings[i] >= g_zoneScriptStrings.size())
            Zone_Error("zone script string %u of %zu", strings[i], g_zoneScriptStrings.size());
        strings[i] = (uint16_t)g_zoneScriptStrings[strings[i]];
    }
}

} // namespace qos
