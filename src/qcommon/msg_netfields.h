#pragma once

// The network encoding of Quantum of Solace: messages, the net field tables, the delta coders built on them,
// and the packet framing constants. The wire format is described in docs/NET_PROTOCOL.md.

#include "state_structs.h"

#include <span>

namespace qos
{

constexpr int32_t PROTOCOL_STOCK = 47;
// SUQOS: DEVIATION - of the Client mod: the commands of a player carry the exact movement of a stick and not only
// four directions. Both sides of a connection must have the same.
constexpr int32_t PROTOCOL_CONSOLATION = 48;
extern int32_t msg_protocolVersion; // before the client and the server start

constexpr int32_t MAX_MSGLEN = 0x20000;
constexpr int32_t MAX_CLIENT_MSGLEN = 2048;
constexpr int32_t MAX_STRING_CHARS = 1024;
constexpr int32_t BIG_INFO_STRING = 8192;
constexpr int32_t MAX_PACKET_USERCMDS = 32;
constexpr int32_t MAX_RELIABLE_COMMANDS = 128;
constexpr int32_t CLIENTNUM_NET_BITS = 4; // 6 in a match with more than 12 players
inline int32_t MSG_ClientNumBits() { return com_playerSlots > STOCK_MAX_CLIENTS ? 6 : CLIENTNUM_NET_BITS; }
constexpr int32_t CONFIGSTRING_NET_BITS = 11;
constexpr int32_t CLC_OP_BITS = 3;

// ---- opcodes ----

// Name table: 0x1055BC20
enum svc_ops_e : uint8_t
{
    svc_nop = 0,
    svc_gamestate = 1,
    svc_configstring = 2,
    svc_baseline = 3,
    svc_dynentstate = 4, // neither sent nor read
    svc_destructiblestate = 5,
    svc_serverCommand = 6,
    svc_snapshot = 7,
    svc_EOF = 8,
};

enum clc_ops_e : uint8_t
{
    clc_move = 0,
    clc_moveNoDelta = 1,
    clc_clientCommand = 2,
    clc_EOF = 3,
};

// ---- packet framing ----

constexpr int32_t FRAGMENT_SIZE = 1250;
constexpr int32_t MAX_PACKETLEN = 1264;
constexpr uint32_t FRAGMENT_BIT = 0x80000000;
constexpr uint32_t OUT_OF_BAND_HEADER = 0xFFFFFFFF;

enum netadrtype_t : int32_t
{
    NA_BOT = 0,
    NA_BAD = 1,
    NA_LOOPBACK = 2,
    NA_BROADCAST = 3,
    NA_IP = 4,
};

enum netsrc_t : int32_t
{
    NS_CLIENT1 = 0,
    NS_SERVER = 1,
    NS_MAXCLIENTS = 1,
};

struct netadr_t
{
    netadrtype_t type;
    uint8_t ip[4];
    uint16_t port; // network byte order
};
static_assert(sizeof(netadr_t) == 0xC);

struct netProfilePacket_t
{
    int32_t iTime;
    int32_t iSize;
    int32_t bFragment;
};

struct netProfileStream_t
{
    netProfilePacket_t packets[60];
    int32_t iCurrPacket; // 0x2D0
    int32_t iBytesPerSecond;
    int32_t iLastBPSCalcTime;
    int32_t iCountedPackets;
    int32_t iCountedFragments;
    int32_t iFragmentPercentage;
    int32_t iLargestPacket;
    int32_t iSmallestPacket;
};
static_assert(sizeof(netProfileStream_t) == 0x2F0);

struct netProfileInfo_t
{
    netProfileStream_t send;
    netProfileStream_t recieve;
};

// Netchan_Setup, jb_mp_s: 0x103F3000. There is no qport: a client is found by its address (0x102F9110).
struct netchan_t
{
    int32_t outgoingSequence; // starts at 1
    netsrc_t sock;
    int32_t dropped;
    int32_t incomingSequence;
    netadr_t remoteAddress; // 0x10
    int32_t fragmentSequence; // 0x1C
    int32_t fragmentLength;
    uint8_t *fragmentBuffer; // 0x24
    int32_t fragmentBufferSize;
    int32_t unsentFragments; // 0x2C
    int32_t unsentFragmentStart;
    int32_t unsentLength;
    uint8_t *unsentBuffer; // 0x38
    int32_t unsentBufferSize;
    netProfileInfo_t prof; // 0x40
};
static_assert(sizeof(netchan_t) == 0x630); // 0x620 in the DLL

// ---- messages ----

struct msg_t
{
    int32_t overflowed;
    int32_t readOnly;
    uint8_t *data;      // 0x8
    uint8_t *splitData; // 0xC: continues data from cursize on
    int32_t maxsize;    // 0x10
    int32_t cursize;
    int32_t splitSize;
    int32_t readcount;
    int32_t bit; // 0x20: bits and bytes interleave; a new bit byte is taken when (bit & 7) == 0
    int32_t lastEntityRef;
};
static_assert(sizeof(msg_t) == 0x30); // 0x28 in the DLL

void MSG_Init(msg_t *msg, uint8_t *data, int32_t length);
void MSG_InitReadOnly(msg_t *msg, uint8_t *data, int32_t length);
void MSG_InitReadOnlySplit(msg_t *msg, uint8_t *data, int32_t length, uint8_t *splitData, int32_t splitLength);
void MSG_BeginReading(msg_t *msg);
void MSG_Discard(msg_t *msg);
int32_t MSG_GetUsedBitCount(const msg_t *msg);
void MSG_ClearLastReferencedEntity(msg_t *msg);

void MSG_WriteBit0(msg_t *msg);
void MSG_WriteBit1(msg_t *msg);
void MSG_WriteBits(msg_t *msg, uint32_t value, int32_t bits);
void MSG_WriteByte(msg_t *msg, int32_t value);
void MSG_WriteShort(msg_t *msg, int32_t value);
void MSG_WriteLong(msg_t *msg, int32_t value);
void MSG_WriteInt64(msg_t *msg, uint64_t value);
void MSG_WriteData(msg_t *msg, const void *data, int32_t length);
void MSG_WriteString(msg_t *msg, const char *string);
void MSG_WriteBigString(msg_t *msg, const char *string);

// These return -1 when the message is exhausted, and set overflowed.
int32_t MSG_ReadBit(msg_t *msg);
int32_t MSG_ReadBits(msg_t *msg, int32_t bits);
int32_t MSG_ReadByte(msg_t *msg);
int32_t MSG_ReadShort(msg_t *msg);
int32_t MSG_ReadLong(msg_t *msg);
uint64_t MSG_ReadInt64(msg_t *msg); // 0 when exhausted
void MSG_ReadData(msg_t *msg, void *data, int32_t length);
char *MSG_ReadString(msg_t *msg, char (&string)[MAX_STRING_CHARS]);
char *MSG_ReadStringLine(msg_t *msg, char (&string)[MAX_STRING_CHARS]);
char *MSG_ReadBigString(msg_t *msg, char (&string)[BIG_INFO_STRING]);

// Copies a server or client command into a reliable command slot, with the characters the DLL replaces.
void MSG_WriteReliableCommandToBuffer(const char *command, char (&buffer)[MAX_STRING_CHARS]);

// The static Huffman code around every message body. Both return the number of bytes written,
// or -1 if they do not fit.
int32_t MSG_WriteBitsCompress(const uint8_t *from, int32_t fromSize, uint8_t *to, int32_t toSize);
int32_t MSG_ReadBitsCompress(const uint8_t *from, int32_t fromSize, uint8_t *to, int32_t toSize);

// ---- net fields ----

// NetField::bits. 0 and the negative values have encodings of their own. Any other value is a bit count,
// negated for a signed number.
enum netFieldBits_t : int32_t
{
    NETF_FLOAT = 0,
    NETF_ENTITY_CLIENT = -82, // not in the DLL: 5 bits, or 6 with more than 12 players
    NETF_EFLAGS32 = -83,
    NETF_FRACTION8 = -84,
    NETF_COLOR = -85,
    NETF_FONTSCALE = -86,
    NETF_ANGLE16 = -87,
    NETF_FLOAT_XOR = -88,
    NETF_FLOAT_ALWAYS = -89, // no field uses it
    NETF_ORIGIN_Z = -90,
    NETF_ORIGIN_Y = -91,
    NETF_ORIGIN_X = -92,
    NETF_EVENT_PARM = -93,
    NETF_EVENT = -94,
    NETF_HUNDREDS = -95, // no field uses it
    NETF_GROUND_ENTITY = -96,
    NETF_TIME = -97,
    NETF_EFLAGS24 = -98,
    NETF_HUD_COORD = -99,
    NETF_ANGLE16_OR_ZERO = -100,
};

enum netFieldHint_t : uint8_t
{
    NETF_HINT_NONE = 0,
    NETF_HINT_RARE = 1,     // no effect on the encoding
    NETF_HINT_ALWAYS = 2,   // no changed bit, always sent
    NETF_HINT_PREDICTED = 3, // sent without xor, and only when the client could not predict it
};

struct NetField
{
    const char *name;
    int32_t offset;
    int32_t bits;
    uint8_t changeHints;
};

struct NetFieldList
{
    const char *name;
    std::span<const NetField> fields;
};

const NetFieldList &MSG_GetStateFieldListForEntityType(int32_t eType);
std::span<const NetField> MSG_GetArchivedEntityFields();
std::span<const NetField> MSG_GetClientStateFields();
std::span<const NetField> MSG_GetPlayerStateFields();
std::span<const NetField> MSG_GetObjectiveFields();
std::span<const NetField> MSG_GetHudElemFields();

// Configstring 12, "x y z". Coordinates that move far are sent relative to it. The DLL has one copy for the
// server (0x1136C324, used to write) and one for the client (0x11255D94, used to read).
constexpr int32_t CS_MAPCENTER = 12;
void MSG_SetServerMapCenter(const float center[3]);
void MSG_SetClientMapCenter(const float center[3]);

// ---- entities and clients ----

int32_t MSG_ReadEntityIndex(msg_t *msg, int32_t indexBits);
void MSG_WriteEntityIndex(msg_t *msg, int32_t index, int32_t indexBits);

// The index of an entity or archived entity is read by the caller with MSG_ReadEntityIndex, ENTITYNUM_NONE ends
// the list. In front of a client's index is one bit, 0 ends the list.
// time is that of the snapshot. The writers send nothing if nothing changed, unless force is set;
// with to == nullptr they send that from is gone. The readers return true for an entity that is gone.
void MSG_WriteEntity(msg_t *msg, int32_t time, const entityState_t *from, const entityState_t *to, bool force);
bool MSG_ReadDeltaEntity(msg_t *msg, int32_t time, const entityState_t *from, entityState_t *to, int32_t number);

void MSG_WriteDeltaArchivedEntity(msg_t *msg, int32_t time, const archivedEntity_t *from, const archivedEntity_t *to);
bool MSG_ReadDeltaArchivedEntity(
    msg_t *msg, int32_t time, const archivedEntity_t *from, archivedEntity_t *to, int32_t number);

// from == nullptr: against zeros
void MSG_WriteDeltaClient(msg_t *msg, int32_t time, const clientState_t *from, const clientState_t *to, bool force);
bool MSG_ReadDeltaClient(msg_t *msg, int32_t time, const clientState_t *from, clientState_t *to, int32_t number);

// ---- the player ----

struct SnapshotInfo_t
{
    float predictedOrigin[3]; // client_t 0x630: what the client said it predicted, and for which command time
    int32_t predictedOriginServerTime;
    bool archived; // the frame goes into the archive or comes from it
    bool clientArchive; // sv_clientArchive. Without it the predicted fields are always sent
};

// from == nullptr: against zeros
void MSG_WriteDeltaPlayerstate(
    const SnapshotInfo_t &info, msg_t *msg, int32_t time, const playerState_t *from, const playerState_t *to);

// What the client keeps of its last 256 predictions, clientActive_t 0x66968.
struct ClientPredictedState_t
{
    int32_t serverTime;
    float origin[3];
    float velocity[3];
    int32_t bobCycle;
    int32_t movementDir;
};
static_assert(sizeof(ClientPredictedState_t) == 0x24);

// The newest prediction at or before serverTime (CL_GetPredictedOriginForServerTime, 0x1030C590), or nullptr.
using PredictedStateLookup = const ClientPredictedState_t *(*)(void *context, int32_t serverTime);

// predictedFieldsIgnoreXor: true for a snapshot from a server, false for an archived one.
// Returns false if the server left the predicted fields to the client and the client does not have them;
// those of from are used then.
bool MSG_ReadDeltaPlayerstate(msg_t *msg, int32_t time, const playerState_t *from, playerState_t *to,
    bool predictedFieldsIgnoreXor, PredictedStateLookup lookup, void *lookupContext);

// ---- user commands ----

int32_t Com_HashKey(const char *string, int32_t maxLength);

// Both ends xor the commands with this: the checksum feed of the gamestate, the last message the client got and
// the last server command it got.
int32_t MSG_GetUsercmdKey(int32_t checksumFeed, int32_t messageAcknowledge, const char *lastServerCommand);

// The baseline of a packet's first command. ps is that of the server's frame or the client's last snapshot.
void MSG_SetDefaultUserCmd(const playerState_t *ps, usercmd_t *cmd);
void MSG_WriteDeltaUsercmdKey(msg_t *msg, int32_t key, const usercmd_t *from, const usercmd_t *to);
void MSG_ReadDeltaUsercmdKey(msg_t *msg, int32_t key, const usercmd_t *from, usercmd_t *to);

} // namespace qos
