// suqos_netcheck: compares the message coders with the DLL's.
//   suqos_netcheck [vectors.bin]
// The vectors are made by work/agent_state/make_vectors.py, which runs the DLL's own code on random structs.
// Every case is encoded here and compared with the DLL's message, then the DLL's message is decoded here and
// compared with what the DLL decoded from it.

#include "msg_netfields.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

static int32_t g_warnings;

void Com_Printf(int channel, const char *fmt, ...)
{
    (void)channel;
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
}

// The vectors have player states whose prediction is missing on purpose, each gives a warning.
void Com_PrintWarning(int channel, const char *fmt, ...)
{
    (void)channel;
    (void)fmt;
    ++g_warnings;
}

namespace qos
{

enum VectorKind : uint32_t
{
    VECTOR_ENTITY = 1,
    VECTOR_ARCHIVED_ENTITY = 2,
    VECTOR_CLIENT = 3,
    VECTOR_PLAYERSTATE = 4,
    VECTOR_USERCMD = 5,
    VECTOR_HUFFMAN = 6,     // to: plain data, decoded: what the DLL gets back
    VECTOR_DEFAULT_CMD = 7, // from: player state, decoded: user command
    VECTOR_HASH = 8,        // from: string, key: its hash
    VECTOR_KIND_COUNT = 9,
};

static const char *const kindNames[VECTOR_KIND_COUNT] = {
    "none", "entity", "archived entity", "client", "player state", "user command", "huffman", "default command", "hash",
};

enum VectorFlags : uint32_t
{
    VECTOR_FORCE = 0x1,
    VECTOR_ARCHIVED = 0x2,
    VECTOR_CLIENT_ARCHIVE = 0x4,
    VECTOR_IGNORE_XOR = 0x8,
    VECTOR_HAVE_PREDICTION = 0x10,
    VECTOR_REMOVED = 0x20,
};

// In front of each case in the file. from, to, message and decoded follow it.
struct VectorHeader
{
    VectorKind kind;
    int32_t time;
    float serverMapCenter[3];
    float clientMapCenter[3];
    int32_t number;
    int32_t lastEntityRef;      // before the case
    int32_t lastEntityRefAfter; // the same if nothing was sent
    uint32_t flags;
    int32_t key;
    int32_t startBits; // written in front of the case, so that bits and bytes interleave in every way
    int32_t bit;       // msg_t::bit after writing
    int32_t readcount; // after reading
    int32_t readBit;
    float predictedOrigin[3];
    int32_t predictedOriginServerTime;
    ClientPredictedState_t prediction;
    uint32_t fromSize; // 0: nullptr
    uint32_t toSize;
    uint32_t messageSize;
    uint32_t decodedSize;
};
static_assert(sizeof(VectorHeader) == 136);

constexpr uint32_t START_BITS_VALUE = 0x2A;
constexpr int32_t MAX_REPORTS = 20;

struct Vector
{
    VectorHeader header;
    int32_t index;
    const uint8_t *from;
    const uint8_t *to;
    const uint8_t *message;
    const uint8_t *decoded;
};

struct Totals
{
    int32_t cases;
    int32_t encodeErrors;
    int32_t decodeErrors;
};

static Totals totals[VECTOR_KIND_COUNT];
static int32_t reportCount;

// A struct of a case, aligned, and null when the case has none.
template <typename T> class Object
{
public:
    Object(const uint8_t *data, uint32_t size)
    {
        if (size == 0)
            return;
        object = std::make_unique<T>();
        std::memcpy(object.get(), data, std::min<size_t>(size, sizeof(T)));
    }

    const T *Get() const
    {
        return object.get();
    }

private:
    std::unique_ptr<T> object;
};

static void Report(const Vector &vector, const char *what, const std::string &detail)
{
    if (reportCount++ < MAX_REPORTS)
        printf("case %d, %s: %s: %s\n", vector.index, kindNames[vector.header.kind], what, detail.c_str());
}

static std::string Format(const char *fmt, ...)
{
    char text[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    return text;
}

// ---- names of fields ----

static std::string FieldName(std::span<const NetField> fields, size_t offset)
{
    for (const NetField &field : fields)
    {
        const size_t start = static_cast<size_t>(field.offset);
        if (offset >= start && offset < start + sizeof(int32_t))
            return field.name;
    }
    return Format("offset 0x%X", static_cast<uint32_t>(offset));
}

static std::string HudElemName(const char *list, size_t offset)
{
    return Format("%s[%d].", list, static_cast<int32_t>(offset / sizeof(hudelem_t)))
        + FieldName(MSG_GetHudElemFields(), offset % sizeof(hudelem_t));
}

static std::string PlayerFieldName(size_t offset)
{
    struct IntArray
    {
        const char *name;
        size_t offset;
        size_t size;
    };
    static const IntArray arrays[] = {
        {"stats", offsetof(playerState_t, stats), sizeof(playerState_t::stats)},
        {"ammo", offsetof(playerState_t, ammo), sizeof(playerState_t::ammo)},
        {"ammoclip", offsetof(playerState_t, ammoclip), sizeof(playerState_t::ammoclip)},
        {"ammoshown", offsetof(playerState_t, ammoshown), sizeof(playerState_t::ammoshown)},
    };
    for (const IntArray &array : arrays)
    {
        if (offset >= array.offset && offset < array.offset + array.size)
            return Format("%s[%d]", array.name, static_cast<int32_t>((offset - array.offset) / sizeof(int32_t)));
    }

    constexpr size_t objectives = offsetof(playerState_t, objective);
    if (offset >= objectives && offset < objectives + sizeof(playerState_t::objective))
    {
        const size_t local = offset - objectives;
        const size_t member = local % sizeof(objective_t);
        return Format("objective[%d].", static_cast<int32_t>(local / sizeof(objective_t)))
            + (member < sizeof(int32_t) ? "state" : FieldName(MSG_GetObjectiveFields(), member));
    }

    constexpr size_t hud = offsetof(playerState_t, hud);
    constexpr size_t listSize = sizeof(hudelem_t) * MAX_HUDELEMS;
    if (offset >= hud + listSize)
        return HudElemName("hud.archival", offset - hud - listSize);
    if (offset >= hud)
        return HudElemName("hud.current", offset - hud);

    return FieldName(MSG_GetPlayerStateFields(), offset);
}

static std::string UsercmdFieldName(size_t offset)
{
    struct Member
    {
        size_t offset;
        const char *name;
    };
    static const Member members[] = {
        {offsetof(usercmd_t, serverTime), "serverTime"},
        {offsetof(usercmd_t, buttons), "buttons"},
        {offsetof(usercmd_t, weapon), "weapon"},
        {offsetof(usercmd_t, phoneMode), "phoneMode"},
        {offsetof(usercmd_t, unknown_0B), "unknown_0B"},
        {offsetof(usercmd_t, offHandIndex), "offHandIndex"},
        {offsetof(usercmd_t, unknown_0E), "unknown_0E"},
        {offsetof(usercmd_t, angles), "angles[0]"},
        {offsetof(usercmd_t, angles) + 4, "angles[1]"},
        {offsetof(usercmd_t, angles) + 8, "angles[2]"},
        {offsetof(usercmd_t, forwardmove), "forwardmove"},
        {offsetof(usercmd_t, unknown_1D), "unknown_1D"},
        {offsetof(usercmd_t, rightmove), "rightmove"},
        {offsetof(usercmd_t, playerType), "playerType"},
        {offsetof(usercmd_t, unknown_20), "unknown_20"},
        {offsetof(usercmd_t, meleeChargeYaw), "meleeChargeYaw"},
        {offsetof(usercmd_t, meleeChargeDist), "meleeChargeDist"},
        {offsetof(usercmd_t, unknown_29), "unknown_29"},
    };
    const char *name = "";
    for (const Member &member : members)
    {
        if (offset >= member.offset)
            name = member.name;
    }
    return name;
}

static std::string StructFieldName(const Vector &vector, size_t offset)
{
    switch (vector.header.kind)
    {
    case VECTOR_ENTITY:
    {
        if (offset < sizeof(int32_t))
            return "number";
        const Object<entityState_t> decoded(vector.decoded, vector.header.decodedSize);
        const NetFieldList &list = MSG_GetStateFieldListForEntityType(decoded.Get()->eType);
        return std::string(list.name) + " " + FieldName(list.fields, offset);
    }
    case VECTOR_ARCHIVED_ENTITY:
        return offset < sizeof(int32_t) ? "number" : FieldName(MSG_GetArchivedEntityFields(), offset);
    case VECTOR_CLIENT:
        return offset < sizeof(int32_t) ? "clientIndex" : FieldName(MSG_GetClientStateFields(), offset);
    case VECTOR_PLAYERSTATE:
        return PlayerFieldName(offset);
    case VECTOR_USERCMD:
    case VECTOR_DEFAULT_CMD:
        return UsercmdFieldName(offset);
    default:
        return Format("byte %d", static_cast<int32_t>(offset));
    }
}

// ---- comparing ----

static bool CompareDecoded(const Vector &vector, const char *what, const void *decoded, size_t size)
{
    if (size != vector.header.decodedSize)
    {
        Report(vector, what, Format("%d bytes, the DLL has %u", static_cast<int32_t>(size), vector.header.decodedSize));
        return false;
    }

    const uint8_t *const ours = static_cast<const uint8_t *>(decoded);
    const uint8_t *const end = ours + size;
    const uint8_t *const difference = std::mismatch(ours, end, vector.decoded).first;
    if (difference == end)
        return true;

    // The value of the dword around it is easier to read than the byte.
    const size_t offset = difference - ours;
    const size_t start = std::min(offset & ~size_t{3}, size >= 4 ? size - 4 : 0);
    uint32_t ourValue = 0;
    uint32_t dllValue = 0;
    std::memcpy(&ourValue, ours + start, std::min<size_t>(size, 4));
    std::memcpy(&dllValue, vector.decoded + start, std::min<size_t>(size, 4));
    Report(vector, what,
        StructFieldName(vector, offset)
            + Format(" (0x%X) is 0x%08X, the DLL has 0x%08X", static_cast<uint32_t>(offset), ourValue, dllValue));
    return false;
}

static bool CompareMessage(const Vector &vector, const msg_t &msg)
{
    const VectorHeader &header = vector.header;
    const uint8_t *const end = msg.data + std::min<int32_t>(msg.cursize, header.messageSize);
    const uint8_t *const difference = std::mismatch(static_cast<const uint8_t *>(msg.data), end, vector.message).first;

    if (difference != end || msg.cursize != static_cast<int32_t>(header.messageSize) || msg.bit != header.bit
        || msg.overflowed != 0)
    {
        std::string detail = Format("%d bytes, bit %d, the DLL has %u bytes, bit %d", msg.cursize, msg.bit,
            header.messageSize, header.bit);
        if (difference != end)
        {
            const size_t offset = difference - msg.data;
            detail += Format("; byte %d is 0x%02X, the DLL has 0x%02X", static_cast<int32_t>(offset), *difference,
                vector.message[offset]);
        }
        if (msg.overflowed != 0)
            detail += "; overflowed";
        Report(vector, "encode", detail);
        return false;
    }

    if (msg.lastEntityRef != header.lastEntityRefAfter)
    {
        Report(vector, "encode",
            Format("lastEntityRef is %d, the DLL has %d", msg.lastEntityRef, header.lastEntityRefAfter));
        return false;
    }
    return true;
}

static bool CompareReadPosition(const Vector &vector, const msg_t &msg)
{
    const VectorHeader &header = vector.header;
    if (msg.readcount == header.readcount && msg.bit == header.readBit && msg.overflowed == 0)
        return true;
    Report(vector, "decode",
        Format("read to byte %d, bit %d%s, the DLL to byte %d, bit %d", msg.readcount, msg.bit,
            msg.overflowed ? ", overflowed" : "", header.readcount, header.readBit));
    return false;
}

// ---- the cases ----

static std::vector<uint8_t> writeBuffer(MAX_MSGLEN);

static msg_t BeginWriting(const Vector &vector)
{
    msg_t msg;
    MSG_Init(&msg, writeBuffer.data(), MAX_MSGLEN);
    msg.lastEntityRef = vector.header.lastEntityRef;
    MSG_WriteBits(&msg, START_BITS_VALUE, vector.header.startBits);
    return msg;
}

// Reads what is in front of the struct. The message is copied, msg_t has no const data.
static msg_t BeginReading(const Vector &vector, std::vector<uint8_t> &storage, bool messageOfDll, const msg_t &written)
{
    const uint8_t *const data = messageOfDll ? vector.message : written.data;
    const size_t size = messageOfDll ? vector.header.messageSize : static_cast<size_t>(written.cursize);
    storage.assign(data, data + size);

    msg_t msg;
    MSG_InitReadOnly(&msg, storage.data(), static_cast<int32_t>(size));
    msg.lastEntityRef = vector.header.lastEntityRef;
    MSG_ReadBits(&msg, vector.header.startBits);
    return msg;
}

static const ClientPredictedState_t *FindPrediction(void *context, int32_t serverTime)
{
    const VectorHeader &header = *static_cast<const VectorHeader *>(context);
    const bool found = (header.flags & VECTOR_HAVE_PREDICTION) != 0 && header.prediction.serverTime <= serverTime;
    return found ? &header.prediction : nullptr;
}

template <typename T> struct Coder;

template <> struct Coder<entityState_t>
{
    static constexpr int32_t indexBits = GENTITYNUM_BITS;
    static constexpr bool listBit = false;

    static void Write(const VectorHeader &header, msg_t *msg, const entityState_t *from, const entityState_t *to)
    {
        MSG_WriteEntity(msg, header.time, from, to, (header.flags & VECTOR_FORCE) != 0);
    }
    static bool Read(const VectorHeader &header, msg_t *msg, const entityState_t *from, entityState_t *to, int32_t number)
    {
        return MSG_ReadDeltaEntity(msg, header.time, from, to, number);
    }
};

template <> struct Coder<archivedEntity_t>
{
    static constexpr int32_t indexBits = GENTITYNUM_BITS;
    static constexpr bool listBit = false;

    static void Write(const VectorHeader &header, msg_t *msg, const archivedEntity_t *from, const archivedEntity_t *to)
    {
        MSG_WriteDeltaArchivedEntity(msg, header.time, from, to);
    }
    static bool Read(
        const VectorHeader &header, msg_t *msg, const archivedEntity_t *from, archivedEntity_t *to, int32_t number)
    {
        return MSG_ReadDeltaArchivedEntity(msg, header.time, from, to, number);
    }
};

template <> struct Coder<clientState_t>
{
    static constexpr int32_t indexBits = CLIENTNUM_NET_BITS;
    static constexpr bool listBit = true;

    static void Write(const VectorHeader &header, msg_t *msg, const clientState_t *from, const clientState_t *to)
    {
        MSG_WriteDeltaClient(msg, header.time, from, to, (header.flags & VECTOR_FORCE) != 0);
    }
    static bool Read(const VectorHeader &header, msg_t *msg, const clientState_t *from, clientState_t *to, int32_t number)
    {
        return MSG_ReadDeltaClient(msg, header.time, from, to, number);
    }
};

template <typename T>
static bool DecodeIndexed(const Vector &vector, const char *what, const T *from, bool messageOfDll, const msg_t &written)
{
    const VectorHeader &header = vector.header;
    std::vector<uint8_t> storage;
    msg_t msg = BeginReading(vector, storage, messageOfDll, written);

    if constexpr (Coder<T>::listBit)
    {
        if (MSG_ReadBit(&msg) != 1)
        {
            Report(vector, what, "the list ends");
            return false;
        }
    }
    const int32_t number = MSG_ReadEntityIndex(&msg, Coder<T>::indexBits);
    if (number != header.number)
    {
        Report(vector, what, Format("the index is %d, the DLL has %d", number, header.number));
        return false;
    }

    const auto decoded = std::make_unique<T>();
    const bool removed = Coder<T>::Read(header, &msg, from, decoded.get(), number);
    const bool removedInDll = (header.flags & VECTOR_REMOVED) != 0;
    if (removed != removedInDll)
    {
        Report(vector, what, removed ? "removed, not in the DLL" : "not removed, in the DLL it is");
        return false;
    }
    if (!removed && !CompareDecoded(vector, what, decoded.get(), sizeof(T)))
        return false;
    return !messageOfDll || CompareReadPosition(vector, msg);
}

template <typename T> static void CheckIndexed(const Vector &vector, Totals *total)
{
    const VectorHeader &header = vector.header;
    const Object<T> from(vector.from, header.fromSize);
    const Object<T> to(vector.to, header.toSize);
    const bool nothingSent = header.lastEntityRefAfter == header.lastEntityRef;

    msg_t msg = BeginWriting(vector);
    Coder<T>::Write(header, &msg, from.Get(), to.Get());
    if (!CompareMessage(vector, msg))
    {
        ++total->encodeErrors;
        if (!nothingSent) // names the field that was sent wrongly
            DecodeIndexed<T>(vector, "our own message", from.Get(), false, msg);
    }

    if (!nothingSent && !DecodeIndexed<T>(vector, "decode", from.Get(), true, msg))
        ++total->decodeErrors;
}

static bool DecodePlayerstate(
    const Vector &vector, const char *what, const playerState_t *from, bool messageOfDll, const msg_t &written)
{
    VectorHeader header = vector.header;
    std::vector<uint8_t> storage;
    msg_t msg = BeginReading(vector, storage, messageOfDll, written);

    const auto decoded = std::make_unique<playerState_t>();
    MSG_ReadDeltaPlayerstate(&msg, header.time, from, decoded.get(), (header.flags & VECTOR_IGNORE_XOR) != 0,
        FindPrediction, &header);
    if (!CompareDecoded(vector, what, decoded.get(), sizeof(*decoded)))
        return false;
    return !messageOfDll || CompareReadPosition(vector, msg);
}

static void CheckPlayerstate(const Vector &vector, Totals *total)
{
    const VectorHeader &header = vector.header;
    const Object<playerState_t> from(vector.from, header.fromSize);
    const Object<playerState_t> to(vector.to, header.toSize);

    SnapshotInfo_t info{};
    std::memcpy(info.predictedOrigin, header.predictedOrigin, sizeof(info.predictedOrigin));
    info.predictedOriginServerTime = header.predictedOriginServerTime;
    info.archived = (header.flags & VECTOR_ARCHIVED) != 0;
    info.clientArchive = (header.flags & VECTOR_CLIENT_ARCHIVE) != 0;

    msg_t msg = BeginWriting(vector);
    MSG_WriteDeltaPlayerstate(info, &msg, header.time, from.Get(), to.Get());
    if (!CompareMessage(vector, msg))
    {
        ++total->encodeErrors;
        DecodePlayerstate(vector, "our own message", from.Get(), false, msg);
    }
    if (!DecodePlayerstate(vector, "decode", from.Get(), true, msg))
        ++total->decodeErrors;
}

static bool DecodeUsercmd(const Vector &vector, const char *what, const usercmd_t *from, bool messageOfDll, const msg_t &written)
{
    std::vector<uint8_t> storage;
    msg_t msg = BeginReading(vector, storage, messageOfDll, written);

    usercmd_t decoded{};
    MSG_ReadDeltaUsercmdKey(&msg, vector.header.key, from, &decoded);
    if (!CompareDecoded(vector, what, &decoded, sizeof(decoded)))
        return false;
    return !messageOfDll || CompareReadPosition(vector, msg);
}

static void CheckUsercmd(const Vector &vector, Totals *total)
{
    const Object<usercmd_t> from(vector.from, vector.header.fromSize);
    const Object<usercmd_t> to(vector.to, vector.header.toSize);

    msg_t msg = BeginWriting(vector);
    MSG_WriteDeltaUsercmdKey(&msg, vector.header.key, from.Get(), to.Get());
    if (!CompareMessage(vector, msg))
    {
        ++total->encodeErrors;
        DecodeUsercmd(vector, "our own message", from.Get(), false, msg);
    }
    if (!DecodeUsercmd(vector, "decode", from.Get(), true, msg))
        ++total->decodeErrors;
}

static void CheckHuffman(const Vector &vector, Totals *total)
{
    const VectorHeader &header = vector.header;
    const int32_t compressed = MSG_WriteBitsCompress(
        vector.to, static_cast<int32_t>(header.toSize), writeBuffer.data(), static_cast<int32_t>(writeBuffer.size()));
    if (compressed != static_cast<int32_t>(header.messageSize)
        || std::memcmp(writeBuffer.data(), vector.message, header.messageSize) != 0)
    {
        ++total->encodeErrors;
        Report(vector, "encode", Format("%d bytes, the DLL has %u, or their contents differ", compressed, header.messageSize));
    }

    const int32_t size = MSG_ReadBitsCompress(vector.message, static_cast<int32_t>(header.messageSize),
        writeBuffer.data(), static_cast<int32_t>(writeBuffer.size()));
    if (size < 0)
        Report(vector, "decode", "does not fit");
    if (size < 0 || !CompareDecoded(vector, "decode", writeBuffer.data(), size))
        ++total->decodeErrors;
}

static void CheckDefaultCmd(const Vector &vector, Totals *total)
{
    const Object<playerState_t> ps(vector.from, vector.header.fromSize);
    usercmd_t cmd;
    MSG_SetDefaultUserCmd(ps.Get(), &cmd);
    if (!CompareDecoded(vector, "command", &cmd, sizeof(cmd)))
        ++total->decodeErrors;
}

static void CheckHash(const Vector &vector, Totals *total)
{
    const int32_t hash = Com_HashKey(reinterpret_cast<const char *>(vector.from), 32);
    if (hash != vector.header.key)
    {
        ++total->encodeErrors;
        Report(vector, "hash", Format("0x%08X, the DLL has 0x%08X", hash, vector.header.key));
    }
}

// The sizes that must be right before a case can be read as structs.
static bool SizesAreRight(const VectorHeader &header)
{
    const auto check = [&header](size_t size, bool fromOptional, bool toOptional) {
        return (header.fromSize == size || (fromOptional && header.fromSize == 0))
            && (header.toSize == size || (toOptional && header.toSize == 0))
            && (header.decodedSize == size || header.decodedSize == 0);
    };
    const bool removed = (header.flags & VECTOR_REMOVED) != 0;

    switch (header.kind)
    {
    case VECTOR_ENTITY:
        return check(sizeof(entityState_t), false, removed);
    case VECTOR_ARCHIVED_ENTITY:
        return check(sizeof(archivedEntity_t), false, false);
    case VECTOR_CLIENT:
        return check(sizeof(clientState_t), !removed, removed);
    case VECTOR_PLAYERSTATE:
        return check(sizeof(playerState_t), true, false) && header.decodedSize != 0;
    case VECTOR_USERCMD:
        return check(sizeof(usercmd_t), false, false) && header.decodedSize != 0;
    case VECTOR_HUFFMAN:
        return header.toSize != 0;
    case VECTOR_DEFAULT_CMD:
        return header.fromSize == sizeof(playerState_t) && header.decodedSize == sizeof(usercmd_t);
    case VECTOR_HASH:
        return header.fromSize != 0;
    default:
        return false;
    }
}

static void CheckVector(const Vector &vector)
{
    Totals *const total = &totals[vector.header.kind];
    ++total->cases;
    MSG_SetServerMapCenter(vector.header.serverMapCenter);
    MSG_SetClientMapCenter(vector.header.clientMapCenter);

    switch (vector.header.kind)
    {
    case VECTOR_ENTITY:
        CheckIndexed<entityState_t>(vector, total);
        break;
    case VECTOR_ARCHIVED_ENTITY:
        CheckIndexed<archivedEntity_t>(vector, total);
        break;
    case VECTOR_CLIENT:
        CheckIndexed<clientState_t>(vector, total);
        break;
    case VECTOR_PLAYERSTATE:
        CheckPlayerstate(vector, total);
        break;
    case VECTOR_USERCMD:
        CheckUsercmd(vector, total);
        break;
    case VECTOR_HUFFMAN:
        CheckHuffman(vector, total);
        break;
    case VECTOR_DEFAULT_CMD:
        CheckDefaultCmd(vector, total);
        break;
    default:
        CheckHash(vector, total);
        break;
    }
}

static bool ReadFile(const char *path, std::vector<uint8_t> *data)
{
    FILE *const file = std::fopen(path, "rb");
    if (!file)
        return false;

    uint8_t block[65536];
    size_t size;
    while ((size = std::fread(block, 1, sizeof(block), file)) != 0)
        data->insert(data->end(), block, block + size);
    std::fclose(file);
    return true;
}

// Returns false if the file is damaged.
static bool CheckVectors(const std::vector<uint8_t> &data)
{
    constexpr char magic[] = {'Q', 'N', 'V', '1'};
    if (data.size() < sizeof(magic) || std::memcmp(data.data(), magic, sizeof(magic)) != 0)
        return false;

    size_t position = sizeof(magic);
    for (int32_t index = 0; position < data.size(); ++index)
    {
        Vector vector{};
        vector.index = index;
        if (data.size() - position < sizeof(vector.header))
            return false;
        std::memcpy(&vector.header, data.data() + position, sizeof(vector.header));
        position += sizeof(vector.header);

        const VectorHeader &header = vector.header;
        const uint64_t size =
            uint64_t{header.fromSize} + header.toSize + header.messageSize + header.decodedSize;
        if (size > data.size() - position || !SizesAreRight(header))
            return false;

        vector.from = data.data() + position;
        vector.to = vector.from + header.fromSize;
        vector.message = vector.to + header.toSize;
        vector.decoded = vector.message + header.messageSize;
        position += static_cast<size_t>(size);
        CheckVector(vector);
    }
    return true;
}

static int Main(const char *path)
{
    std::vector<uint8_t> data;
    if (!ReadFile(path, &data))
    {
        printf("cannot read %s\n", path);
        return 2;
    }
    const bool complete = CheckVectors(data);
    if (!complete)
        printf("%s is not a vector file or is damaged\n", path);

    if (reportCount > MAX_REPORTS)
        printf("... and %d more\n", reportCount - MAX_REPORTS);

    Totals sum{};
    printf("%-16s %7s %7s %7s\n", "", "cases", "encode", "decode");
    for (int32_t kind = VECTOR_ENTITY; kind < VECTOR_KIND_COUNT; ++kind)
    {
        const Totals &total = totals[kind];
        printf("%-16s %7d %7d %7d\n", kindNames[kind], total.cases, total.encodeErrors, total.decodeErrors);
        sum.cases += total.cases;
        sum.encodeErrors += total.encodeErrors;
        sum.decodeErrors += total.decodeErrors;
    }
    printf("%-16s %7d %7d %7d  (warnings %d)\n", "total", sum.cases, sum.encodeErrors, sum.decodeErrors, g_warnings);

    const bool good = complete && sum.cases != 0 && sum.encodeErrors == 0 && sum.decodeErrors == 0;
    printf("%s\n", good ? "all equal to the DLL" : "NOT equal to the DLL");
    return good ? 0 : 1;
}


} // namespace qos

int main(int argc, char **argv)
{
    return qos::Main(argc > 1 ? argv[1] : "work/agent_state/vectors.bin");
}
