#pragma once

// The zone stream of jb_mp_s.dll, read by a 64-bit program.
// A zone is written for 32-bit pointers. Every struct with pointers is read in its 32-bit form
// (<Name>Disk) at its place in the stream and copied into the 64-bit struct the game uses.
// Stream positions and alignment always follow the 32-bit data.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace qos
{

using DiskPtr = uint32_t;
constexpr DiskPtr DISK_PTR_INLINE = 0xFFFFFFFF; // the data follows in the stream
constexpr DiskPtr DISK_PTR_INSERT = 0xFFFFFFFE; // the same, and a slot for later aliases is reserved

enum XFileBlock : uint32_t
{
    XFILE_BLOCK_TEMP = 0,
    XFILE_BLOCK_RUNTIME = 1, // not in the file: zero filled
    XFILE_BLOCK_VIRTUAL = 2,
    XFILE_BLOCK_3 = 3, // 0 bytes in every stock zone
    XFILE_BLOCK_4 = 4, // 0 bytes in every stock zone
    XFILE_BLOCK_COUNT = 5,
};

constexpr uint32_t XFILE_VERSION = 470;

struct XFileHeader
{
    uint32_t version;
    uint32_t size; // of the inflated data
    uint32_t blockSize[XFILE_BLOCK_COUNT];
};
static_assert(sizeof(XFileHeader) == 28);

[[noreturn]] void Zone_Error(const char *fmt, ...);

// Everything a zone allocates. Freed as a whole when the zone is unloaded.
struct ZoneMemory
{
    std::vector<void *> chunks;
    uint8_t *pos = nullptr;
    size_t left = 0;
    size_t total = 0;
};
void Zone_FreeMemory(ZoneMemory *memory);

// Memory of the zone that is being loaded, zero filled.
void *Zone_Alloc(size_t size);

// Where the inflated bytes of a zone come from. Read fails with Zone_Error when they run out.
class ZoneReader
{
public:
    virtual ~ZoneReader() = default;
    virtual void Read(void *data, size_t size) = 0;
    virtual bool IsAtEnd() = 0;
};

void DB_InitStreams(const XFileHeader &header, ZoneReader *reader, ZoneMemory *memory);
enum class ZoneResult
{
    Exact,     // all of the data was read and every block is full, as in every stock zone
    SpareRoom, // all of the data was read, but the file asked for larger blocks (zones of other tools)
    Bad,       // data was left over, or the loaders did not end where they began
};
ZoneResult DB_EndStreams(char *report, size_t reportSize);
void DB_FreeStreams();

extern uint8_t *g_streamPos;
extern uint32_t g_streamPosIndex;

void DB_PushStreamPos(uint32_t index);
void DB_PopStreamPos();
uint8_t *DB_AllocStreamPos(int32_t alignmentMask);
void DB_IncStreamPos(size_t size);
DiskPtr *DB_InsertPointer();

// Memory for 64-bit structs. In the temp block it is given back by DB_PopStreamPos.
void *DB_AllocWide(size_t size);
// Remembers which 64-bit struct belongs to a 32-bit one, for later offsets to it.
void DB_RegisterWide(const void *disk, size_t diskStride, void *wide, size_t wideStride, size_t count);
// Stores a 64-bit pointer behind a 32-bit slot, for later aliases of that slot.
void DB_SetPointer(DiskPtr *slot, const void *pointer);

void *DB_ConvertOffsetToPointer(DiskPtr offset); // plain data (no pointers inside)
void *DB_ConvertOffsetToAlias(DiskPtr offset);   // the pointer that is stored at that offset
void *DB_ConvertOffsetToWide(DiskPtr offset);    // the 64-bit struct that was loaded at that offset

void Load_Stream(void *ptr, size_t size);

void Load_XString(DiskPtr disk, const char **str);
// A string that only lives while its asset is read. Returns the script string.
uint32_t Load_TempString(DiskPtr disk);
void Load_ScriptStringList(DiskPtr strings, int32_t count);
// Turns indices into the zone's script string list into script strings, in place.
void Load_ScriptStringArray(uint16_t *strings, int32_t count);
inline void Load_ScriptString(uint16_t *string) { Load_ScriptStringArray(string, 1); }

// The script strings of the zones (bone names, notes) must have the same numbers as those of the scripts, as in the DLL
// (SL_GetString with user 4). Set it before the first zone. Without it there is a table for the checkers.
struct ZoneStringTable
{
    uint32_t (*intern)(const char *string) = nullptr;
    const char *(*text)(uint32_t string) = nullptr;
};
void Zone_SetStringTable(const ZoneStringTable &table);
uint32_t Zone_InternString(const char *string);
const char *Zone_ScriptString(uint32_t string);

// Reads count structs in 32-bit form at the stream position.
template <typename Disk>
Disk *Load_Disk(int32_t count = 1)
{
    static_assert(std::is_trivially_copyable_v<Disk> && alignof(Disk) <= 4);
    Disk *disk = (Disk *)g_streamPos;
    Load_Stream(disk, sizeof(Disk) * (size_t)count);
    return disk;
}

// Data without pointers: used where it lies.
template <typename T>
T *Load_DataArray(int32_t count)
{
    static_assert(alignof(T) <= 4 && std::is_trivially_copyable_v<T>, "a type with pointers needs a Disk struct");
    T *data = (T *)g_streamPos;
    Load_Stream(data, sizeof(T) * (size_t)count);
    return data;
}

// For a pointer the DLL tests against -1 and otherwise treats as an offset.
template <typename T>
T *Load_Data(DiskPtr disk, int32_t alignmentMask, int32_t count)
{
    if (!disk)
        return nullptr;
    if (disk != DISK_PTR_INLINE)
        return (T *)DB_ConvertOffsetToPointer(disk);
    DB_AllocStreamPos(alignmentMask);
    return Load_DataArray<T>(count);
}

// For a pointer the DLL only tests against 0.
template <typename T>
T *Load_DataInline(DiskPtr disk, int32_t alignmentMask, int32_t count)
{
    if (!disk)
        return nullptr;
    DB_AllocStreamPos(alignmentMask);
    return Load_DataArray<T>(count);
}

// loadStruct(const Disk *disk, T *wide) copies the fields and loads what the pointers name, in the DLL's order.
template <typename T, typename Disk, typename LoadFn>
T *Load_StructArray(int32_t count, LoadFn loadStruct)
{
    Disk *disk = Load_Disk<Disk>(count);
    T *wide = (T *)DB_AllocWide(sizeof(T) * (size_t)count);
    DB_RegisterWide(disk, sizeof(Disk), wide, sizeof(T), (size_t)count);
    for (int32_t i = 0; i < count; ++i)
        loadStruct(&disk[i], &wide[i]);
    return wide;
}

template <typename T, typename Disk, typename LoadFn>
T *Load_StructPtr(DiskPtr disk, int32_t alignmentMask, int32_t count, LoadFn loadStruct)
{
    if (!disk)
        return nullptr;
    if (disk != DISK_PTR_INLINE)
        return (T *)DB_ConvertOffsetToWide(disk);
    DB_AllocStreamPos(alignmentMask);
    return Load_StructArray<T, Disk>(count, loadStruct);
}

template <typename T, typename Disk, typename LoadFn>
T *Load_StructInline(DiskPtr disk, int32_t alignmentMask, int32_t count, LoadFn loadStruct)
{
    if (!disk)
        return nullptr;
    DB_AllocStreamPos(alignmentMask);
    return Load_StructArray<T, Disk>(count, loadStruct);
}

// The common Load_<Asset>Ptr: temp block, -1 / -2 / alias, Load_<Asset>, Load_<Asset>Asset.
// loadAsset(T *asset) starts by reading its own Disk struct. addAsset(T *asset) returns the registered asset.
template <typename T, typename LoadFn, typename AddFn>
void Load_AssetPtr(DiskPtr *slot, T **asset, LoadFn loadAsset, AddFn addAsset)
{
    DB_PushStreamPos(XFILE_BLOCK_TEMP);
    const DiskPtr value = *slot;
    if (!value)
    {
        *asset = nullptr;
    }
    else if (value == DISK_PTR_INLINE || value == DISK_PTR_INSERT)
    {
        DB_AllocStreamPos(3);
        DiskPtr *inserted = value == DISK_PTR_INSERT ? DB_InsertPointer() : nullptr;
        T *header = (T *)DB_AllocWide(sizeof(T));
        loadAsset(header);
        *asset = addAsset(header);
        DB_SetPointer(slot, *asset);
        if (inserted)
            DB_SetPointer(inserted, *asset);
    }
    else
    {
        *asset = (T *)DB_ConvertOffsetToAlias(value);
        DB_SetPointer(slot, *asset);
    }
    DB_PopStreamPos();
}

} // namespace qos
