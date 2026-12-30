#include "msg_netfields.h"

#include <array>
#include <bit>
#include <cstring>
#include <iterator>

#include <emmintrin.h>

// The base's print functions (common.cpp).
void Com_Printf(int channel, const char *fmt, ...);
void Com_PrintWarning(int channel, const char *fmt, ...);

// The coders below were compared with the DLL's own code, byte for byte, through a Python model of them
// (work/agent_state/codec.py, codec_test.py).

namespace qos
{

constexpr int PRINT_CHANNEL_SYSTEM = 16; // the DLL's number

// ---- net field tables ----

// Refuses to compile when a struct in state_structs.h does not match the offset in the DLL's table.
static constexpr NetField CheckedField(const char *name, size_t member, int32_t offset, int32_t bits, uint8_t changeHints)
{
    return member == static_cast<size_t>(offset) ? NetField{name, offset, bits, changeHints}
                                                 : throw "the member is not at the offset of the DLL's table";
}

#define QOS_FIELD(type, member, offset, bits, hints)                                                                   \
    CheckedField(#member, __builtin_offsetof(type, member), offset, bits, hints)
// For the names in the DLL's tables that run past the end of their array.
#define QOS_FIELD_RAW(name, offset, bits, hints) NetField{name, offset, bits, hints}

// jb_mp_s: 0x104BDB70
constexpr NetField entityStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -98, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, -92, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, -91, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, -90, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[0], 0x54, 32, 0),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 0),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 32, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 0),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 0),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 0),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 0),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[1], 0x58, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[2], 0x5C, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[3], 0x60, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[4], 0x64, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[5], 0x68, 32, 0),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 0),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 0),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 0),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 0),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 0),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[6], 0x6C, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[7], 0x70, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[8], 0x74, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[10], 0x7C, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[0], 0xDC, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 1),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(entityStateFields) == 70);

// jb_mp_s: 0x104BDFD0
constexpr NetField eventEntityStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, -92, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, -91, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, -90, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[0], 0x54, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[1], 0x58, 32, 0),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[2], 0x5C, 32, 0),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 0),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -98, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 0),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 0),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[3], 0x60, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[4], 0x64, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[5], 0x68, 32, 1),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 1),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 1),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 1),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 1),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 1),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 1),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 1),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[6], 0x6C, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[7], 0x70, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[8], 0x74, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[10], 0x7C, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[0], 0xDC, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 1),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(eventEntityStateFields) == 70);

// jb_mp_s: 0x104BE430
constexpr NetField playerEntityStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, -92, 2),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, -91, 2),
    QOS_FIELD(entityState_t, lerp.u.player.movementDir, 0x58, -8, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, lerp.u.player.coverStateFlags, 0x5C, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.player.layerCoverStateFlags, 0x60, 21, 0),
    QOS_FIELD(entityState_t, lerp.u.player.modelYaw, 0x64, 0, 0),
    QOS_FIELD(entityState_t, lerp.u.player.walkAnimFrac, 0x68, 0, 0),
    QOS_FIELD(entityState_t, lerp.u.player.weaponTime, 0x6C, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.player.launchTime, 0x70, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.player.clipRotateStart, 0x78, -97, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, -90, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -83, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 0),
    QOS_FIELD(entityState_t, lerp.u.player.leanf, 0x54, -84, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 0),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 24, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 1),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 1),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 1),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 1),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 1),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 1),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 1),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 1),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 1),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 1),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, 32, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 1),
    QOS_FIELD_RAW("lerp.u.anonymous.data[11]", 0x80, 32, 1),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 1),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 1),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 1),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 1),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 1),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 1),
    QOS_FIELD(entityState_t, un3.anonymous.data[0], 0xDC, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 0),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(playerEntityStateFields) == 70);

// jb_mp_s: 0x104BE890
constexpr NetField playerShadowEntityStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, -92, 2),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, -91, 2),
    QOS_FIELD(entityState_t, lerp.u.player.movementDir, 0x58, -8, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, lerp.u.player.coverStateFlags, 0x5C, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.player.layerCoverStateFlags, 0x60, 21, 0),
    QOS_FIELD(entityState_t, lerp.u.player.modelYaw, 0x64, 0, 0),
    QOS_FIELD(entityState_t, lerp.u.player.walkAnimFrac, 0x68, 0, 0),
    QOS_FIELD(entityState_t, lerp.u.player.weaponTime, 0x6C, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.player.launchTime, 0x70, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.player.clipRotateStart, 0x78, -97, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, -90, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -83, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 0),
    QOS_FIELD(entityState_t, lerp.u.player.leanf, 0x54, -84, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 0),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 24, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 1),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 1),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 1),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 1),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 1),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 1),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 1),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 1),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 1),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 1),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, 32, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 1),
    QOS_FIELD_RAW("lerp.u.anonymous.data[11]", 0x80, 32, 1),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 1),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 1),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 1),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 1),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 1),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 1),
    QOS_FIELD(entityState_t, un3.anonymous.data[0], 0xDC, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(playerShadowEntityStateFields) == 69);

// jb_mp_s: 0x104BECE0
constexpr NetField corpseEntityStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -98, 0),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, -92, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, -91, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, -90, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 0),
    QOS_FIELD(entityState_t, lerp.u.player.movementDir, 0x58, -8, 1),
    QOS_FIELD(entityState_t, lerp.u.player.coverStateFlags, 0x5C, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.player.layerCoverStateFlags, 0x60, 21, 1),
    QOS_FIELD(entityState_t, lerp.u.player.modelYaw, 0x64, 0, 1),
    QOS_FIELD(entityState_t, lerp.u.player.walkAnimFrac, 0x68, 0, 1),
    QOS_FIELD(entityState_t, lerp.u.player.weaponTime, 0x6C, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.player.launchTime, 0x70, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[10], 0x7C, 32, 1),
    QOS_FIELD_RAW("lerp.u.anonymous.data[11]", 0x80, 32, 1),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 1),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 1),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 1),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 1),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 1),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 1),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 1),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 1),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 1),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 1),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 1),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 1),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 1),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 1),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 1),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 1),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 1),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 1),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 1),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 1),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 1),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 1),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.player.leanf, 0x54, 0, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 1),
    QOS_FIELD(entityState_t, un2, 0xF8, 32, 1),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 1),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 1),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 1),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 1),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 1),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 1),
    QOS_FIELD(entityState_t, un3.anonymous.data[0], 0xDC, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 1),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(corpseEntityStateFields) == 70);

// jb_mp_s: 0x104BF140
constexpr NetField vehicleEntityStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, -92, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, -91, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.gunYaw, 0x62, 16, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, -90, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 0),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -98, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.materialTime, 0x5C, -97, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.gunPitch, 0x60, 16, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 32, 0),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 0),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 0),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.bodyPitch, 0x54, 16, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.bodyRoll, 0x56, 16, 0),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 0),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.steerYaw, 0x58, 16, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.wheelRot, 0x5A, 16, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[7], 0x70, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[8], 0x74, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[10], 0x7C, 32, 1),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 1),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 1),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 1),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 1),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 1),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.vehicle.team, 0x6C, 2, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 1),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(vehicleEntityStateFields) == 70);

// jb_mp_s: 0x104BF5A0
constexpr NetField helicopterEntityStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, -92, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.gunPitch, 0x60, 16, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, -91, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, -90, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.gunYaw, 0x62, 16, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 32, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, un1.helicopterStage, 0xF4, 3, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.team, 0x6C, 2, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -98, 0),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.materialTime, 0x5C, -97, 0),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 0),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 0),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.bodyPitch, 0x54, 16, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.bodyRoll, 0x56, 16, 0),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 0),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[7], 0x70, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[8], 0x74, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[10], 0x7C, 32, 1),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 1),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 1),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 1),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 1),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 1),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 1),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.steerYaw, 0x58, 16, 0),
    QOS_FIELD(entityState_t, lerp.u.vehicle.wheelRot, 0x5A, 16, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 1),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(helicopterEntityStateFields) == 70);

// jb_mp_s: 0x104BFA00
constexpr NetField planeStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, 0, 2),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, 0, 2),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, 0, 2),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 2),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 2),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 2),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 2),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 2),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 2),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 2),
    QOS_FIELD(entityState_t, lerp.u.vehicle.team, 0x6C, 2, 2),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[0], 0x54, 32, 0),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 32, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 0),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 0),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 0),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 0),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -98, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[1], 0x58, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[2], 0x5C, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[3], 0x60, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[4], 0x64, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[5], 0x68, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[6], 0x6C, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[7], 0x70, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[8], 0x74, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 1),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 1),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 1),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 1),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 1),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 1),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 1),
    QOS_FIELD(entityState_t, un3.anonymous.data[0], 0xDC, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 1),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(planeStateFields) == 70);

// jb_mp_s: 0x104BFE60
constexpr NetField itemEntityStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, -90, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, -91, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, -92, 0),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 2),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 2),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 2),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 2),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 2),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, -97, 2),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 2),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 2),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -98, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[0], 0x54, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[1], 0x58, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[2], 0x5C, 32, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 0),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 0),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 0),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 32, 0),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 1),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[3], 0x60, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[4], 0x64, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[5], 0x68, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[6], 0x6C, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[7], 0x70, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[8], 0x74, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[10], 0x7C, 32, 1),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 1),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 1),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 1),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 1),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 1),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 1),
    QOS_FIELD(entityState_t, un3.anonymous.data[0], 0xDC, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 1),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(itemEntityStateFields) == 70);

// jb_mp_s: 0x104C02C0
constexpr NetField soundBlendEntityStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, -92, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, -91, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, -90, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 0),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -98, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 32, 0),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 0),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 0),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 0),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 0),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, lerp.u.soundBlend.lerp, 0x54, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[1], 0x58, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[2], 0x5C, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[3], 0x60, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[4], 0x64, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[5], 0x68, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[6], 0x6C, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[7], 0x70, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[8], 0x74, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[10], 0x7C, 32, 1),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 1),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 1),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 1),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 1),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 1),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 1),
    QOS_FIELD(entityState_t, un3.anonymous.data[0], 0xDC, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 1),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(soundBlendEntityStateFields) == 70);

// jb_mp_s: 0x104C0720
constexpr NetField loopFxEntityStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, -92, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, -91, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, -90, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, lerp.u.loopFx.cullDist, 0x54, 0, 0),
    QOS_FIELD(entityState_t, lerp.u.loopFx.period, 0x58, 32, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 0),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -98, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 32, 0),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 0),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 0),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 0),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 0),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[2], 0x5C, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[3], 0x60, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[4], 0x64, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[5], 0x68, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[6], 0x6C, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[7], 0x70, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[8], 0x74, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[10], 0x7C, 32, 1),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 1),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 1),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 1),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 1),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 1),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 1),
    QOS_FIELD(entityState_t, un3.anonymous.data[0], 0xDC, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 1),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(loopFxEntityStateFields) == 70);

// jb_mp_s: 0x104C0B80
constexpr NetField missileEntityStateFields[] = {
    QOS_FIELD(entityState_t, eType, 0x4, 8, 1),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, -91, 0),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, -92, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, -97, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, -90, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, -96, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 0),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -98, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, -100, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 0),
    QOS_FIELD(entityState_t, lerp.u.missile.launchTime, 0x54, -97, 0),
    QOS_FIELD(entityState_t, lerp.u.missile.fuseTime, 0x58, -97, 0),
    QOS_FIELD(entityState_t, lerp.u.missile.blinkStart, 0x5C, -97, 0),
    QOS_FIELD(entityState_t, lerp.u.missile.blinkRate, 0x60, 24, 0),
    QOS_FIELD(entityState_t, lerp.u.missile.pinTime, 0x64, -97, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, -94, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, -93, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 0),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 1, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 0),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 0),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 0),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 1),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 1),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 1),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 1),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 1),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 1),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 1),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 1),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 1),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD_RAW("un3.anonymous.data[4]", 0xEC, 32, 0),
    QOS_FIELD_RAW("un3.anonymous.data[5]", 0xF0, 32, 0),
    QOS_FIELD_RAW("un3.anonymous.data[6]", 0xF4, 32, 0),
    QOS_FIELD_RAW("un3.anonymous.data[7]", 0xF8, 32, 0),
    QOS_FIELD_RAW("un3.anonymous.data[8]", 0xFC, 32, 0),
    QOS_FIELD_RAW("un3.anonymous.data[9]", 0x100, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 1),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[10], 0x7C, 32, 0),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(missileEntityStateFields) == 70);

// jb_mp_s: 0x104C0FE0
constexpr NetField archivedEntityFields[] = {
    QOS_FIELD(archivedEntity_t, absmin[1], 0x12C, 0, 0),
    QOS_FIELD(archivedEntity_t, absmax[1], 0x138, 0, 0),
    QOS_FIELD(archivedEntity_t, absmin[0], 0x128, 0, 0),
    QOS_FIELD(archivedEntity_t, absmax[0], 0x134, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[1], 0x1C, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[0], 0x18, 0, 0),
    QOS_FIELD(archivedEntity_t, absmax[2], 0x13C, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trBase[2], 0x20, 0, 0),
    QOS_FIELD(archivedEntity_t, absmin[2], 0x130, 0, 0),
    QOS_FIELD(entityState_t, groundEntityNum, 0x90, 10, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[1], 0x40, 0, 0),
    QOS_FIELD(entityState_t, eType, 0x4, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[0], 0x3C, 0, 0),
    QOS_FIELD(entityState_t, clientNum, 0xA0, NETF_ENTITY_CLIENT, 0),
    QOS_FIELD(entityState_t, lerp.apos.trBase[2], 0x44, 0, 0),
    QOS_FIELD(entityState_t, lerp.useCount, 0x80, 6, 0),
    QOS_FIELD(entityState_t, lerp.eFlags, 0x8, -83, 0),
    QOS_FIELD(archivedEntity_t, svFlags, 0x11C, 32, 0),
    QOS_FIELD(entityState_t, events[0], 0xB8, 8, 0),
    QOS_FIELD(entityState_t, eventSequence, 0xB4, 8, 0),
    QOS_FIELD(entityState_t, index, 0x9C, 10, 0),
    QOS_FIELD(entityState_t, events[1], 0xBC, -94, 0),
    QOS_FIELD(entityState_t, events[2], 0xC0, -94, 0),
    QOS_FIELD(entityState_t, events[3], 0xC4, -94, 0),
    QOS_FIELD(entityState_t, weapon, 0xD8, 8, 0),
    QOS_FIELD(entityState_t, lerp.pos.trType, 0xC, 8, 0),
    QOS_FIELD(entityState_t, lerp.apos.trType, 0x30, 8, 0),
    QOS_FIELD(entityState_t, iHeadIcon, 0xA4, 4, 0),
    QOS_FIELD(entityState_t, iHeadIconTeam, 0xA8, 2, 0),
    QOS_FIELD(entityState_t, solid, 0xAC, 24, 0),
    QOS_FIELD(entityState_t, eventParms[0], 0xC8, -93, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[1], 0x58, 32, 0),
    QOS_FIELD(entityState_t, lerp.pos.trTime, 0x10, -97, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[0], 0x24, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[1], 0x28, 0, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDelta[2], 0x2C, 0, 0),
    QOS_FIELD(entityState_t, otherEntityNum, 0x88, 10, 0),
    QOS_FIELD(entityState_t, eventParms[1], 0xCC, -93, 0),
    QOS_FIELD(entityState_t, surfType, 0x98, 8, 0),
    QOS_FIELD(entityState_t, eventParm, 0xB0, -93, 0),
    QOS_FIELD(entityState_t, eventParms[2], 0xD0, -93, 0),
    QOS_FIELD(entityState_t, un1, 0xF4, 8, 0),
    QOS_FIELD(entityState_t, eventParms[3], 0xD4, 8, 0),
    QOS_FIELD(entityState_t, lerp.pos.trDuration, 0x14, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trTime, 0x34, -97, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[0], 0x48, 0, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[2], 0x50, 0, 0),
    QOS_FIELD(archivedEntity_t, clientMask[0], 0x120, 32, 0),
    QOS_FIELD(archivedEntity_t, clientMask[1], 0x124, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDelta[1], 0x4C, 0, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[0], 0x54, 32, 0),
    QOS_FIELD(entityState_t, attackerEntityNum, 0x8C, 10, 0),
    QOS_FIELD(entityState_t, time2, 0x84, -97, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[2], 0x5C, 32, 0),
    QOS_FIELD(entityState_t, un2, 0xF8, 32, 0),
    QOS_FIELD(entityState_t, lerp.apos.trDuration, 0x38, 32, 0),
    QOS_FIELD(entityState_t, loopSound, 0x94, 24, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[3], 0x60, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[4], 0x64, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[5], 0x68, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[6], 0x6C, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[7], 0x70, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[8], 0x74, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[9], 0x78, 32, 0),
    QOS_FIELD(entityState_t, lerp.u.anonymous.data[10], 0x7C, 32, 0),
    QOS_FIELD(entityState_t, partBits[0], 0xFC, 32, 0),
    QOS_FIELD(entityState_t, partBits[1], 0x100, 32, 0),
    QOS_FIELD(entityState_t, partBits[2], 0x104, 32, 0),
    QOS_FIELD(entityState_t, partBits[3], 0x108, 32, 0),
    QOS_FIELD(entityState_t, partBits[4], 0x10C, 32, 0),
    QOS_FIELD(entityState_t, partBits[5], 0x110, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[0], 0xDC, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[1], 0xE0, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[2], 0xE4, 32, 0),
    QOS_FIELD(entityState_t, un3.anonymous.data[3], 0xE8, 32, 0),
    QOS_FIELD(entityState_t, travAnimSpeedScale, 0xEC, 0, 0),
    QOS_FIELD(entityState_t, travAnimXfer, 0xF0, 32, 0),
    QOS_FIELD(entityState_t, target, 0x114, 16, 1),
    QOS_FIELD(entityState_t, targetName, 0x118, 16, 1),
};
static_assert(std::size(archivedEntityFields) == 79);
static_assert(offsetof(archivedEntity_t, s) == 0);

// jb_mp_s: 0x104C14D0
constexpr NetField clientStateFields[] = {
    QOS_FIELD(clientState_t, modelindex, 0x8, 8, 0),
    QOS_FIELD(clientState_t, name[0], 0x6C, 32, 0),
    QOS_FIELD(clientState_t, rankIcon, 0x90, 7, 0),
    QOS_FIELD(clientState_t, team, 0x4, 2, 0),
    QOS_FIELD(clientState_t, name[4], 0x70, 32, 0),
    QOS_FIELD(clientState_t, name[8], 0x74, 32, 0),
    QOS_FIELD(clientState_t, perks, 0x94, 32, 0),
    QOS_FIELD(clientState_t, voiceConnectivityBits, 0x98, 12, 0),
    QOS_FIELD(clientState_t, voicePipeBits, 0xAC, 12, 0),
    QOS_FIELD(clientState_t, name[12], 0x78, 32, 0),
    QOS_FIELD(clientState_t, maxSprintTimeMultiplier, 0x8C, 0, 0),
    QOS_FIELD(clientState_t, name[16], 0x7C, 32, 0),
    QOS_FIELD(clientState_t, name[20], 0x80, 32, 0),
    QOS_FIELD(clientState_t, name[24], 0x84, 32, 0),
    QOS_FIELD(clientState_t, name[28], 0x88, 32, 0),
    QOS_FIELD(clientState_t, clanAbbrev[0], 0x9C, 32, 0),
    QOS_FIELD(clientState_t, clanAbbrev[4], 0xA0, 32, 0),
    QOS_FIELD(clientState_t, attachedVehEntNum, 0xA4, 10, 0),
    QOS_FIELD(clientState_t, attachedVehSlotIndex, 0xA8, 2, 0),
    QOS_FIELD(clientState_t, attachTagIndex[0], 0x3C, 6, 0),
    QOS_FIELD(clientState_t, attachTagIndex[1], 0x40, 6, 0),
    QOS_FIELD(clientState_t, attachTagIndex[2], 0x44, 6, 0),
    QOS_FIELD(clientState_t, attachTagIndex[3], 0x48, 6, 0),
    QOS_FIELD(clientState_t, attachTagIndex[4], 0x4C, 6, 0),
    QOS_FIELD(clientState_t, attachTagIndex[5], 0x50, 6, 0),
    QOS_FIELD(clientState_t, attachTagIndex[6], 0x54, 6, 0),
    QOS_FIELD(clientState_t, attachTagIndex[7], 0x58, 6, 0),
    QOS_FIELD(clientState_t, attachTagIndex[8], 0x5C, 6, 0),
    QOS_FIELD(clientState_t, attachTagIndex[9], 0x60, 6, 0),
    QOS_FIELD(clientState_t, attachTagIndex[10], 0x64, 6, 0),
    QOS_FIELD(clientState_t, attachTagIndex[11], 0x68, 6, 0),
    QOS_FIELD(clientState_t, attachModelIndex[0], 0xC, 8, 0),
    QOS_FIELD(clientState_t, attachModelIndex[1], 0x10, 8, 0),
    QOS_FIELD(clientState_t, attachModelIndex[2], 0x14, 8, 0),
    QOS_FIELD(clientState_t, attachModelIndex[3], 0x18, 8, 0),
    QOS_FIELD(clientState_t, attachModelIndex[4], 0x1C, 8, 0),
    QOS_FIELD(clientState_t, attachModelIndex[5], 0x20, 8, 0),
    QOS_FIELD(clientState_t, attachModelIndex[6], 0x24, 8, 0),
    QOS_FIELD(clientState_t, attachModelIndex[7], 0x28, 8, 0),
    QOS_FIELD(clientState_t, attachModelIndex[8], 0x2C, 8, 0),
    QOS_FIELD(clientState_t, attachModelIndex[9], 0x30, 8, 0),
    QOS_FIELD(clientState_t, attachModelIndex[10], 0x34, 8, 0),
    QOS_FIELD(clientState_t, attachModelIndex[11], 0x38, 8, 0),
};
static_assert(std::size(clientStateFields) == 43);

// jb_mp_s: 0x104C1780
constexpr NetField playerStateFields[] = {
    QOS_FIELD(playerState_t, commandTime, 0x0, -97, 0),
    QOS_FIELD(playerState_t, viewangles[1], 0x120, -87, 0),
    QOS_FIELD(playerState_t, viewangles[0], 0x11C, -87, 0),
    QOS_FIELD(playerState_t, viewangles[2], 0x124, -87, 0),
    QOS_FIELD(playerState_t, origin[0], 0x20, -88, 3),
    QOS_FIELD(playerState_t, origin[1], 0x24, -88, 3),
    QOS_FIELD(playerState_t, bobCycle, 0x8, 8, 3),
    QOS_FIELD(playerState_t, velocity[1], 0x30, -88, 3),
    QOS_FIELD(playerState_t, velocity[0], 0x2C, -88, 3),
    QOS_FIELD(playerState_t, movementDir, 0xB4, -8, 3),
    QOS_FIELD(playerState_t, eventSequence, 0xC0, 8, 0),
    QOS_FIELD(playerState_t, legsAnim, 0x94, 10, 0),
    QOS_FIELD(playerState_t, origin[2], 0x28, -88, 3),
    QOS_FIELD(playerState_t, aimSpreadScale, 0x10F4, -88, 0),
    QOS_FIELD(playerState_t, weaponTime, 0x40, -16, 0),
    QOS_FIELD(playerState_t, launchTime, 0x44, 32, 0),
    QOS_FIELD(playerState_t, velocity[2], 0x34, -88, 3),
    QOS_FIELD(playerState_t, pm_flags, 0xC, 25, 0),
    QOS_FIELD(playerState_t, weapAnim, 0x10F0, 10, 0),
    QOS_FIELD(playerState_t, weaponstate, 0xF4, 5, 0),
    QOS_FIELD(playerState_t, torsoTimer, 0x98, 16, 0),
    QOS_FIELD(playerState_t, events[0], 0xC4, 8, 0),
    QOS_FIELD(playerState_t, events[1], 0xC8, 8, 0),
    QOS_FIELD(playerState_t, events[2], 0xCC, 8, 0),
    QOS_FIELD(playerState_t, events[3], 0xD0, 8, 0),
    QOS_FIELD(playerState_t, holdBreathScale, 0xF5C, -88, 0),
    QOS_FIELD(playerState_t, sniperZoomIndex, 0xF64, 3, 0),
    QOS_FIELD(playerState_t, sniperZoomTime, 0xF68, 32, 0),
    QOS_FIELD(playerState_t, torsoAnim, 0x9C, 10, 0),
    QOS_FIELD(playerState_t, viewHeightCurrent, 0x12C, -88, 0),
    QOS_FIELD(playerState_t, sprintState.lastSprintStart, 0xF44, -97, 0),
    QOS_FIELD(playerState_t, eFlags, 0xBC, -83, 0),
    QOS_FIELD(playerState_t, sprintState.lastSprintEnd, 0xF48, -97, 0),
    QOS_FIELD(playerState_t, sprintState.lastSprintEmpty, 0xF4C, -97, 0),
    QOS_FIELD(playerState_t, viewHeightTarget, 0x128, -8, 0),
    QOS_FIELD(playerState_t, fWeaponPosFrac, 0xFC, -88, 0),
    QOS_FIELD(playerState_t, sprintState.sprintStartMaxLength, 0xF50, 14, 0),
    QOS_FIELD(playerState_t, weapon, 0xF0, 8, 0),
    QOS_FIELD(playerState_t, legsTimer, 0x90, 16, 0),
    QOS_FIELD(playerState_t, groundEntityNum, 0x80, 10, 0),
    QOS_FIELD(playerState_t, eventParms[0], 0xD4, 8, 0),
    QOS_FIELD(playerState_t, eventParms[2], 0xDC, 8, 0),
    QOS_FIELD(playerState_t, eventParms[3], 0xE0, 8, 0),
    QOS_FIELD(playerState_t, eventParms[1], 0xD8, 8, 0),
    QOS_FIELD(playerState_t, weaponDelay, 0x48, -16, 0),
    QOS_FIELD(playerState_t, weapons[0], 0xD84, 32, 0),
    QOS_FIELD(playerState_t, weapons[1], 0xD88, 32, 0),
    QOS_FIELD(playerState_t, weapons[2], 0xD8C, 32, 0),
    QOS_FIELD(playerState_t, weapons[3], 0xD90, 32, 0),
    QOS_FIELD(playerState_t, weaponold[0], 0xDA4, 32, 0),
    QOS_FIELD(playerState_t, delta_angles[1], 0x78, -100, 0),
    QOS_FIELD(playerState_t, viewHeightLerpTarget, 0x134, -8, 0),
    QOS_FIELD(playerState_t, damageTimer, 0xA8, 10, 0),
    QOS_FIELD(playerState_t, delta_angles[0], 0x74, -100, 0),
    QOS_FIELD(playerState_t, weapons[1], 0xD88, 32, 0),
    QOS_FIELD(playerState_t, weapons[2], 0xD8C, 32, 0),
    QOS_FIELD(playerState_t, weapons[3], 0xD90, 32, 0),
    QOS_FIELD(playerState_t, weapFlags, 0x10, 17, 0),
    QOS_FIELD(playerState_t, viewmodelIndex, 0x110, 8, 0),
    QOS_FIELD(playerState_t, offHandIndex, 0xEC, 8, 0),
    QOS_FIELD(playerState_t, otherFlags, 0x14, 5, 0),
    QOS_FIELD(playerState_t, clientNum, 0xE8, 8, 0),
    QOS_FIELD(playerState_t, throwBackGrenadeOwner, 0x58, 10, 0),
    QOS_FIELD(playerState_t, viewlocked_entNum, 0xF18, 16, 0),
    QOS_FIELD(playerState_t, speed, 0x70, 16, 0),
    QOS_FIELD(playerState_t, gravity, 0x68, 16, 0),
    QOS_FIELD(playerState_t, actionSlotType[0], 0x10C4, 3, 0),
    QOS_FIELD(playerState_t, actionSlotType[1], 0x10C8, 3, 0),
    QOS_FIELD(playerState_t, dofNearBlur, 0x1114, 0, 0),
    QOS_FIELD(playerState_t, dofFarBlur, 0x1118, 0, 0),
    QOS_FIELD(playerState_t, holdBreathTimer, 0xF60, 16, 0),
    QOS_FIELD(playerState_t, actionSlotParam[2], 0x10E0, 8, 0),
    QOS_FIELD(playerState_t, viewHeightLerpDown, 0x138, 1, 2),
    QOS_FIELD(playerState_t, actionSlotType[2], 0x10CC, 3, 0),
    QOS_FIELD(playerState_t, jumpTime, 0x88, 32, 0),
    QOS_FIELD(playerState_t, damageEvent, 0x150, 8, 0),
    QOS_FIELD(playerState_t, damageYaw, 0x154, 8, 0),
    QOS_FIELD(playerState_t, damageDuration, 0xAC, 16, 0),
    QOS_FIELD(playerState_t, damageTimer, 0xA8, 10, 0),
    QOS_FIELD(playerState_t, radarEnabled, 0xF34, 1, 2),
    QOS_FIELD(playerState_t, damagePitch, 0x158, 8, 0),
    QOS_FIELD(playerState_t, flinchYawAnim, 0xB0, 8, 0),
    QOS_FIELD(playerState_t, viewHeightLerpTime, 0x130, 32, 0),
    QOS_FIELD(playerState_t, pm_time, 0x18, -16, 0),
    QOS_FIELD(playerState_t, weaponShotCount, 0xF8, 3, 0),
    QOS_FIELD(playerState_t, weaponold[1], 0xDA8, 32, 0),
    QOS_FIELD(playerState_t, weaponold[2], 0xDAC, 32, 0),
    QOS_FIELD(playerState_t, cursorHintString, 0xF24, -8, 0),
    QOS_FIELD(playerState_t, pm_type, 0x4, 8, 0),
    QOS_FIELD(playerState_t, cursorHint, 0xF1C, 8, 0),
    QOS_FIELD(playerState_t, coverHint, 0xF20, 8, 0),
    QOS_FIELD(playerState_t, shellshockTime, 0x10FC, -97, 0),
    QOS_FIELD(playerState_t, jumpOriginZ, 0x8C, 0, 0),
    QOS_FIELD(playerState_t, shellshockDuration, 0x1100, 16, 2),
    QOS_FIELD(playerState_t, shellshockIndex, 0x10F8, 4, 0),
    QOS_FIELD(playerState_t, fTorsoPitch, 0xF54, 0, 0),
    QOS_FIELD(playerState_t, fWaistPitch, 0xF58, 0, 0),
    QOS_FIELD(playerState_t, grenadeTimeLeft, 0x54, -16, 0),
    QOS_FIELD(playerState_t, coverState.flags, 0xFC0, 32, 0),
    QOS_FIELD(playerState_t, coverState.layerFlags, 0xFC4, 21, 0),
    QOS_FIELD(playerState_t, coverState.prevMode, 0xFC8, 32, 0),
    QOS_FIELD(playerState_t, coverState.modeStartTime, 0xFCC, 32, 0),
    QOS_FIELD(playerState_t, coverState.lastDashTime, 0xFD0, 32, 0),
    QOS_FIELD(playerState_t, coverState.lastSprintDuration, 0xFD4, 32, 0),
    QOS_FIELD(playerState_t, coverState.exitCoverByDashHoldTime, 0xFD8, 32, 0),
    QOS_FIELD(playerState_t, coverState.timeRunningIntoAWall, 0xFE0, 32, 0),
    QOS_FIELD(playerState_t, coverState.fireDelayEndTime, 0xFE4, 32, 0),
    QOS_FIELD(playerState_t, coverState.pushAheadTimeLast, 0xFE8, 32, 0),
    QOS_FIELD(playerState_t, coverState.yawLerpTimeStart, 0xFF0, 32, 0),
    QOS_FIELD(playerState_t, coverState.yawLerpTimeEnd, 0xFF4, 32, 0),
    QOS_FIELD(playerState_t, coverState.modelYaw, 0xFF8, 0, 0),
    QOS_FIELD(playerState_t, coverState.walkAnimFracRate, 0xFFC, 0, 0),
    QOS_FIELD(playerState_t, coverState.walkAnimFrac, 0x1000, 0, 0),
    QOS_FIELD(playerState_t, coverState.nextSurfaceWidth, 0x1004, 0, 0),
    QOS_FIELD(playerState_t, coverState.lastViewYaw, 0x1008, 0, 0),
    QOS_FIELD(playerState_t, coverState.surfaceNormal[0], 0x100C, 0, 0),
    QOS_FIELD(playerState_t, coverState.surfaceNormal[1], 0x1010, 0, 0),
    QOS_FIELD(playerState_t, coverState.surfaceNormal[2], 0x1014, 0, 0),
    QOS_FIELD(playerState_t, coverState.nextSurfaceNormal[0], 0x1018, 0, 0),
    QOS_FIELD(playerState_t, coverState.nextSurfaceNormal[1], 0x101C, 0, 0),
    QOS_FIELD(playerState_t, coverState.nextSurfaceNormal[2], 0x1020, 0, 0),
    QOS_FIELD(playerState_t, coverState.nearestPos[0], 0x1024, -88, 0),
    QOS_FIELD(playerState_t, coverState.nearestPos[1], 0x1028, -88, 0),
    QOS_FIELD(playerState_t, coverState.nearestPos[2], 0x102C, -88, 0),
    QOS_FIELD(playerState_t, coverState.cornerPos[0], 0x1030, -88, 0),
    QOS_FIELD(playerState_t, coverState.cornerPos[1], 0x1034, -88, 0),
    QOS_FIELD(playerState_t, coverState.cornerPos[2], 0x1038, -88, 0),
    QOS_FIELD(playerState_t, coverState.aimAngleRangeMax, 0x103C, 16, 0),
    QOS_FIELD(playerState_t, coverState.aimAngleRangeMin, 0x1040, 16, 0),
    QOS_FIELD(playerState_t, coverState.dashSpeed, 0x1044, 16, 0),
    QOS_FIELD(playerState_t, coverState.cover_ex_flags, 0x1048, 32, 0),
    QOS_FIELD(playerState_t, coverState.force_cover_direction[0], 0x104C, 0, 0),
    QOS_FIELD(playerState_t, coverState.force_cover_direction[1], 0x1050, 0, 0),
    QOS_FIELD(playerState_t, coverState.force_cover_direction[2], 0x1054, 0, 0),
    QOS_FIELD(playerState_t, moveBodyState.corpseID, 0x1060, 10, 0),
    QOS_FIELD(playerState_t, customAnimState.yaw, 0x1068, 0, 0),
    QOS_FIELD(playerState_t, customAnimState.timer, 0x106C, 32, 0),
    QOS_FIELD(playerState_t, customAnimState.flags, 0x1070, 2, 0),
    QOS_FIELD(playerState_t, customAnimState.originEntity, 0x1074, 10, 0),
    QOS_FIELD(playerState_t, customAnimState.customAnim, 0x1078, 32, 0),
    QOS_FIELD(playerState_t, sprintState.sprintButtonUpRequired, 0xF3C, 1, 2),
    QOS_FIELD(playerState_t, proneTorsoPitch, 0xF10, 0, 0),
    QOS_FIELD(playerState_t, proneDirection, 0xF08, 0, 0),
    QOS_FIELD(playerState_t, sprintState.sprintDelay, 0xF40, 1, 2),
    QOS_FIELD(playerState_t, weaponrechamber[0], 0xDC4, 32, 0),
    QOS_FIELD(playerState_t, damageCount, 0x15C, 7, 0),
    QOS_FIELD(playerState_t, proneDirectionPitch, 0xF0C, 0, 0),
    QOS_FIELD(playerState_t, weaponRestrictKickTime, 0x60, -16, 0),
    QOS_FIELD(playerState_t, deltaTime, 0x1318, 32, 0),
    QOS_FIELD(playerState_t, throwBackGrenadeTimeLeft, 0x5C, -16, 0),
    QOS_FIELD(playerState_t, locationSelectionInfo, 0xF38, 8, 0),
    QOS_FIELD(playerState_t, travState.type, 0xF74, 4, 0),
    QOS_FIELD(playerState_t, travState.flags, 0xF94, 12, 0),
    QOS_FIELD(playerState_t, travState.vPos[0], 0xFA0, 0, 0),
    QOS_FIELD(playerState_t, travState.vPos[1], 0xFA4, 0, 0),
    QOS_FIELD(playerState_t, travState.vPos[2], 0xFA8, 0, 0),
    QOS_FIELD(playerState_t, travState.yaw, 0xFAC, 0, 0),
    QOS_FIELD(playerState_t, travState.anim, 0xF78, 4, 0),
    QOS_FIELD(playerState_t, travState.animModifier, 0xF7C, 32, 0),
    QOS_FIELD(playerState_t, travState.animTimer, 0xF80, 0, 0),
    QOS_FIELD(playerState_t, travState.animSpeedMult, 0xF84, 0, 0),
    QOS_FIELD(playerState_t, travState.animSpeedScale, 0xF88, 0, 0),
    QOS_FIELD(playerState_t, travState.animXfer, 0xF90, -4, 0),
    QOS_FIELD(playerState_t, travState.entityId, 0xF98, 10, 0),
    QOS_FIELD(playerState_t, travState.surfType, 0xF9C, 5, 0),
    QOS_FIELD(playerState_t, travState.timeStart, 0xFB0, 32, 0),
    QOS_FIELD(playerState_t, travState.anonymous[0], 0xFB4, 32, 0),
    QOS_FIELD(playerState_t, travState.anonymous[1], 0xFB8, 32, 0),
    QOS_FIELD(playerState_t, travState.anonymous[2], 0xFBC, 32, 0),
    QOS_FIELD(playerState_t, movementLinkEntityNumber, 0xF70, 10, 0),
    QOS_FIELD(playerState_t, foliageSoundTime, 0x64, -97, 0),
    QOS_FIELD(playerState_t, actionSlotParam[3], 0x10E4, 8, 0),
    QOS_FIELD(playerState_t, actionSlotType[3], 0x10D0, 3, 0),
    QOS_FIELD(playerState_t, delta_angles[2], 0x7C, -100, 0),
    QOS_FIELD(playerState_t, spreadOverride, 0x104, 6, 0),
    QOS_FIELD(playerState_t, spreadOverrideState, 0x108, 2, 0),
    QOS_FIELD(playerState_t, actionSlotParam[0], 0x10D8, 8, 0),
    QOS_FIELD(playerState_t, actionSlotParam[1], 0x10DC, 8, 0),
    QOS_FIELD(playerState_t, dofNearStart, 0x1104, 0, 0),
    QOS_FIELD(playerState_t, dofNearEnd, 0x1108, 0, 0),
    QOS_FIELD(playerState_t, dofFarStart, 0x110C, 0, 0),
    QOS_FIELD(playerState_t, dofFarEnd, 0x1110, 0, 0),
    QOS_FIELD(playerState_t, moveSpeedScaleMultiplier, 0xF6C, 0, 0),
    QOS_FIELD(playerState_t, iCompassPlayerInfo, 0xF30, 32, 0),
    QOS_FIELD(playerState_t, viewlocked, 0xF14, 2, 0),
    QOS_FIELD(playerState_t, viewAngleClampRange[1], 0x14C, 0, 0),
    QOS_FIELD(playerState_t, viewAngleClampBase[1], 0x144, 0, 0),
    QOS_FIELD(playerState_t, viewAngleClampRange[0], 0x148, 0, 0),
    QOS_FIELD(playerState_t, viewAngleClampBase[0], 0x140, 0, 0),
    QOS_FIELD(playerState_t, meleeChargeYaw, 0x10B8, -100, 0),
    QOS_FIELD(playerState_t, meleeChargeDist, 0x10BC, 8, 0),
    QOS_FIELD(playerState_t, curPlayerType, 0x10A8, 4, 0),
    QOS_FIELD(playerState_t, curFireType, 0x10C, 3, 0),
    QOS_FIELD(playerState_t, actionSlotParam[4], 0x10E8, 8, 0),
    QOS_FIELD(playerState_t, actionSlotType[4], 0x10D4, 3, 0),
    QOS_FIELD(playerState_t, loopSound, 0x1C, 24, 0),
    QOS_FIELD(playerState_t, scriptedAnim, 0x10B4, 32, 0),
    QOS_FIELD(playerState_t, perks, 0x10C0, 32, 0),
    QOS_FIELD(playerState_t, weaponrechamber[1], 0xDC8, 32, 0),
    QOS_FIELD(playerState_t, clipAngleStart, 0x1144, 8, 0),
    QOS_FIELD(playerState_t, clipAngleEnd, 0x1148, 8, 0),
    QOS_FIELD(playerState_t, clipRotateTime, 0x114C, 16, 0),
    QOS_FIELD(playerState_t, clipRotateStart, 0x1150, -97, 0),
    QOS_FIELD(playerState_t, weaponold[3], 0xDB0, 32, 0),
    QOS_FIELD(playerState_t, leanf, 0x6C, 0, 1),
    QOS_FIELD(playerState_t, viewHeightLerpPosAdj, 0x13C, 0, 1),
    QOS_FIELD(playerState_t, adsDelayTime, 0x100, 32, 1),
    QOS_FIELD(playerState_t, vSecurityCameraPos[0], 0x111C, 0, 0),
    QOS_FIELD(playerState_t, vSecurityCameraPos[1], 0x1120, 0, 0),
    QOS_FIELD(playerState_t, vSecurityCameraPos[2], 0x1124, 0, 0),
    QOS_FIELD(playerState_t, vSecurityCameraLookAtPos[0], 0x1128, 0, 0),
    QOS_FIELD(playerState_t, vSecurityCameraLookAtPos[1], 0x112C, 0, 0),
    QOS_FIELD(playerState_t, vSecurityCameraLookAtPos[2], 0x1130, 0, 0),
    QOS_FIELD(playerState_t, fSecurityCameraFov, 0x1134, 0, 0),
    QOS_FIELD(playerState_t, fSecurityCameraAspectRatio, 0x1138, 0, 0),
    QOS_FIELD(playerState_t, iNumHackedCameras, 0x113C, 0, 0),
    QOS_FIELD(playerState_t, iAllowVideoCamera, 0x1140, 0, 0),
};
static_assert(std::size(playerStateFields) == 217);

// jb_mp_s: 0x104C2510
constexpr NetField objectiveFields[] = {
    QOS_FIELD(objective_t, origin[0], 0x4, 0, 0),
    QOS_FIELD(objective_t, origin[1], 0x8, 0, 0),
    QOS_FIELD(objective_t, origin[2], 0xC, 0, 0),
    QOS_FIELD(objective_t, icon, 0x18, 12, 0),
    QOS_FIELD(objective_t, entNum, 0x10, 10, 0),
    QOS_FIELD(objective_t, teamNum, 0x14, 4, 0),
};
static_assert(std::size(objectiveFields) == 6);

// jb_mp_s: 0x104C2570
constexpr NetField hudElemFields[] = {
    QOS_FIELD(hudelem_t, color.rgba, 0x20, -85, 0),
    QOS_FIELD(hudelem_t, y, 0x8, -91, 0),
    QOS_FIELD(hudelem_t, x, 0x4, -92, 0),
    QOS_FIELD(hudelem_t, type, 0x0, 4, 0),
    QOS_FIELD(hudelem_t, fontScale, 0x10, -86, 0),
    QOS_FIELD(hudelem_t, alignScreen, 0x1C, 6, 0),
    QOS_FIELD(hudelem_t, width, 0x34, 10, 0),
    QOS_FIELD(hudelem_t, alignOrg, 0x18, 4, 0),
    QOS_FIELD(hudelem_t, materialIndex, 0x3C, 8, 0),
    QOS_FIELD(hudelem_t, height, 0x38, 10, 0),
    QOS_FIELD(hudelem_t, flags, 0x7C, 3, 0),
    QOS_FIELD(hudelem_t, sort, 0x78, 0, 0),
    QOS_FIELD(hudelem_t, value, 0x70, 0, 0),
    QOS_FIELD(hudelem_t, label, 0x30, 8, 0),
    QOS_FIELD(hudelem_t, fadeTime, 0x2C, 16, 0),
    QOS_FIELD(hudelem_t, fadeStartTime, 0x28, -97, 0),
    QOS_FIELD(hudelem_t, time, 0x68, -97, 0),
    QOS_FIELD(hudelem_t, fromColor.rgba, 0x24, 32, 0),
    QOS_FIELD(hudelem_t, text, 0x74, 8, 0),
    QOS_FIELD(hudelem_t, z, 0xC, -90, 0),
    QOS_FIELD(hudelem_t, scaleStartTime, 0x48, -97, 0),
    QOS_FIELD(hudelem_t, scaleTime, 0x4C, 16, 0),
    QOS_FIELD(hudelem_t, fromHeight, 0x44, 10, 0),
    QOS_FIELD(hudelem_t, fromWidth, 0x40, 10, 0),
    QOS_FIELD(hudelem_t, font, 0x14, 4, 0),
    QOS_FIELD(hudelem_t, moveStartTime, 0x60, -97, 0),
    QOS_FIELD(hudelem_t, moveTime, 0x64, 16, 0),
    QOS_FIELD(hudelem_t, fromX, 0x50, -99, 0),
    QOS_FIELD(hudelem_t, fromY, 0x54, -99, 0),
    QOS_FIELD(hudelem_t, fromAlignScreen, 0x5C, 6, 0),
    QOS_FIELD(hudelem_t, fromAlignOrg, 0x58, 4, 0),
    QOS_FIELD(hudelem_t, duration, 0x6C, 32, 0),
};
static_assert(std::size(hudElemFields) == 32);
#undef QOS_FIELD
#undef QOS_FIELD_RAW

// By entityType_t. jb_mp_s: 0x104C2B80
const NetFieldList stateFieldLists[] = {
    {"entityStateFields", entityStateFields},
    {"playerEntityStateFields", playerEntityStateFields},
    {"playerShadowEntityStateFields", playerShadowEntityStateFields},
    {"corpseEntityStateFields", corpseEntityStateFields},
    {"itemEntityStateFields", itemEntityStateFields},
    {"missileEntityStateFields", missileEntityStateFields},
    {"entityStateFields", entityStateFields},
    {"entityStateFields", entityStateFields},
    {"soundBlendEntityStateFields", soundBlendEntityStateFields},
    {"entityStateFields", entityStateFields},
    {"loopFxEntityStateFields", loopFxEntityStateFields},
    {"entityStateFields", entityStateFields},
    {"entityStateFields", entityStateFields},
    {"helicopterEntityStateFields", helicopterEntityStateFields},
    {"planeStateFields", planeStateFields},
    {"vehicleEntityStateFields", vehicleEntityStateFields},
    {"entityStateFields", entityStateFields},
    {"entityStateFields", entityStateFields},
    {"entityStateFields", entityStateFields},
    {"entityStateFields", entityStateFields},
    {"entityStateFields", entityStateFields},
    {"eventEntityStateFields", eventEntityStateFields},
};
static_assert(std::size(stateFieldLists) == ET_EVENTS + 1);

// The number the reader takes the width of an entity's last changed field from (0x103F09BE).
constexpr uint32_t ENTITY_LAST_CHANGED_MAX = 71;

// ---- Huffman ----

struct HuffmanCode
{
    uint16_t bits; // the first bit sent is the lowest
    uint8_t length;
};

// The DLL builds its tree at startup from the byte counts at 0x104C2770 (0x103EC8B0), and three pairs of nodes
// have equal weight, so the result depends on its qsort. These are the codes its own code produced.
// Symbol 256 is in the tree but is never sent.
constexpr HuffmanCode huffmanCodes[] = {
    {0x006, 3}, {0x003, 5}, {0x000, 5}, {0x033, 6}, {0x03F, 6}, {0x008, 5}, {0x02F, 6}, {0x00C, 6},
    {0x051, 7}, {0x062, 7}, {0x06D, 8}, {0x00F, 8}, {0x027, 8}, {0x0EB, 8}, {0x093, 8}, {0x01A, 7},
    {0x06C, 7}, {0x010, 7}, {0x0E9, 8}, {0x032, 8}, {0x070, 8}, {0x153, 9}, {0x0BD, 8}, {0x082, 8},
    {0x0B1, 8}, {0x08A, 8}, {0x04B, 8}, {0x1CF, 9}, {0x00B, 8}, {0x0B4, 8}, {0x021, 8}, {0x0A7, 8},
    {0x047, 7}, {0x1F7, 9}, {0x074, 7}, {0x0C4, 8}, {0x087, 9}, {0x11D, 9}, {0x197, 9}, {0x0C5, 9},
    {0x0EA, 8}, {0x102, 9}, {0x06A, 9}, {0x0E1, 9}, {0x0D0, 8}, {0x0E7, 9}, {0x097, 9}, {0x009, 9},
    {0x0DF, 8}, {0x019, 8}, {0x0A5, 8}, {0x065, 8}, {0x05D, 8}, {0x137, 9}, {0x1B7, 9}, {0x0D8, 8},
    {0x011, 8}, {0x0AA, 8}, {0x13D, 9}, {0x14A, 9}, {0x013, 9}, {0x02C, 8}, {0x099, 8}, {0x007, 8},
    {0x055, 7}, {0x064, 7}, {0x07D, 8}, {0x0CF, 9}, {0x030, 7}, {0x038, 8}, {0x11B, 9}, {0x077, 9},
    {0x018, 8}, {0x18B, 9}, {0x04F, 9}, {0x07C, 9}, {0x03B, 9}, {0x0AD, 8}, {0x034, 8}, {0x1C5, 9},
    {0x0DC, 8}, {0x34F, 10}, {0x058, 8}, {0x184, 9}, {0x05C, 9}, {0x0AC, 9}, {0x1E1, 9}, {0x14F, 10},
    {0x0B2, 8}, {0x10D, 9}, {0x0C9, 9}, {0x0CD, 9}, {0x16B, 9}, {0x07A, 9}, {0x08B, 9}, {0x167, 9},
    {0x01F, 8}, {0x19B, 9}, {0x177, 9}, {0x0FA, 9}, {0x06B, 9}, {0x19F, 10}, {0x0CA, 8}, {0x1CD, 9},
    {0x0F2, 8}, {0x050, 9}, {0x159, 9}, {0x0FC, 9}, {0x069, 8}, {0x03A, 9}, {0x179, 9}, {0x1ED, 9},
    {0x044, 8}, {0x045, 9}, {0x037, 9}, {0x131, 9}, {0x01D, 9}, {0x12B, 10}, {0x12A, 9}, {0x1FA, 9},
    {0x014, 8}, {0x157, 10}, {0x04D, 9}, {0x025, 9}, {0x15F, 9}, {0x0FB, 9}, {0x089, 8}, {0x085, 8},
    {0x001, 6}, {0x035, 8}, {0x078, 7}, {0x091, 8}, {0x0BA, 8}, {0x35B, 10}, {0x14D, 9}, {0x015, 9},
    {0x05A, 7}, {0x005, 9}, {0x029, 9}, {0x0A2, 9}, {0x0A4, 8}, {0x3E7, 10}, {0x0C2, 8}, {0x187, 9},
    {0x054, 8}, {0x161, 9}, {0x125, 9}, {0x16A, 9}, {0x1DB, 9}, {0x5E5, 11}, {0x15C, 9}, {0x150, 9},
    {0x0BB, 9}, {0x105, 9}, {0x0D7, 9}, {0x17A, 9}, {0x059, 9}, {0x313, 10}, {0x1A2, 9}, {0x057, 9},
    {0x0DD, 8}, {0x124, 9}, {0x0CB, 9}, {0x2F7, 10}, {0x1D3, 9}, {0x1AC, 9}, {0x022, 9}, {0x32B, 10},
    {0x079, 9}, {0x15B, 10}, {0x115, 9}, {0x357, 10}, {0x1FC, 9}, {0x1BB, 10}, {0x0A1, 9}, {0x0D4, 9},
    {0x017, 8}, {0x09C, 8}, {0x061, 9}, {0x1D4, 9}, {0x129, 9}, {0x113, 10}, {0x042, 8}, {0x0E5, 9},
    {0x0B7, 9}, {0x098, 8}, {0x149, 9}, {0x145, 9}, {0x18F, 9}, {0x072, 8}, {0x08F, 9}, {0x094, 8},
    {0x039, 7}, {0x07B, 8}, {0x02D, 8}, {0x1FB, 9}, {0x01C, 8}, {0x0F7, 10}, {0x049, 9}, {0x05B, 9},
    {0x0B8, 8}, {0x04A, 9}, {0x13A, 9}, {0x3BB, 10}, {0x13B, 9}, {0x1F9, 9}, {0x002, 9}, {0x02B, 9},
    {0x00A, 8}, {0x0F9, 9}, {0x1D7, 9}, {0x1A1, 9}, {0x024, 9}, {0x3E5, 10}, {0x084, 9}, {0x02A, 9},
    {0x095, 8}, {0x031, 9}, {0x03C, 9}, {0x39F, 10}, {0x1C9, 9}, {0x109, 9}, {0x0DB, 9}, {0x067, 9},
    {0x0F5, 8}, {0x075, 9}, {0x0AB, 9}, {0x03D, 9}, {0x1CB, 9}, {0x1E7, 10}, {0x13C, 9}, {0x0FD, 9},
    {0x004, 8}, {0x175, 9}, {0x1FD, 9}, {0x122, 9}, {0x0ED, 9}, {0x17C, 9}, {0x0D3, 9}, {0x0F0, 8},
    {0x0A9, 8}, {0x01B, 9}, {0x00D, 9}, {0x09B, 9}, {0x0BC, 8}, {0x053, 9}, {0x1AB, 9}, {0x09F, 9},
    {0x0D9, 8}, {0x05F, 9}, {0x08D, 8}, {0x071, 8}, {0x0F1, 8}, {0x0B5, 8}, {0x09D, 8}, {0x012, 6},
    {0x1E5, 11},};
static_assert(std::size(huffmanCodes) == 257);

// A child is the index of a node, or ~symbol. 0, the root, stands for "none" while building.
using HuffmanTree = std::array<std::array<int16_t, 2>, std::size(huffmanCodes) - 1>;

static constexpr HuffmanTree BuildHuffmanTree()
{
    HuffmanTree tree{};
    int16_t nodeCount = 1;

    for (int32_t symbol = 0; symbol < static_cast<int32_t>(std::size(huffmanCodes)); ++symbol)
    {
        const HuffmanCode code = huffmanCodes[symbol];
        int16_t node = 0;
        for (int32_t i = 0; i < code.length - 1; ++i)
        {
            int16_t &child = tree[node][(code.bits >> i) & 1];
            if (child == 0)
                child = nodeCount++;
            node = child;
        }
        tree[node][(code.bits >> (code.length - 1)) & 1] = static_cast<int16_t>(~symbol);
    }
    return tree;
}

constexpr HuffmanTree huffmanTree = BuildHuffmanTree();

// ---- numbers ----

constexpr double ANGLE_TO_SHORT = 182.04444885253906; // 0x105245F0, 65536 / 360 as a float
constexpr double SHORT_TO_ANGLE = 360.0 / 65536.0;    // 0x10524470
constexpr double ROUND_EPSILON = 1.0 / (1 << 30);     // 0x10524608
constexpr double FONTSCALE_MIN = 1.399999976158142;   // 0x10524DF8, 1.4f

constexpr uint32_t FLOAT_NEGATIVE_ZERO = 0x80000000;

static float AsFloat(uint32_t value)
{
    return std::bit_cast<float>(value);
}

static uint32_t AsBits(float value)
{
    return std::bit_cast<uint32_t>(value);
}

// cvttsd2si: out of range gives 0x80000000
static int32_t Truncate(double value)
{
    return _mm_cvttsd_si32(_mm_set_sd(value));
}

// jb_mp_s: 0x10006F10
static int32_t RoundToInt(float value)
{
    return _mm_cvtsd_si32(_mm_set_sd(value + ROUND_EPSILON));
}

static int32_t AngleToShort(double angle)
{
    return Truncate(angle * ANGLE_TO_SHORT) & 0xFFFF;
}

static uint32_t LoadDword(const void *base, int32_t offset)
{
    uint32_t value;
    std::memcpy(&value, static_cast<const uint8_t *>(base) + offset, sizeof(value));
    return value;
}

static void StoreDword(void *base, int32_t offset, uint32_t value)
{
    std::memcpy(static_cast<uint8_t *>(base) + offset, &value, sizeof(value));
}

// ---- map center ----

static float serverMapCenter[3];
static float clientMapCenter[3];

static int32_t MapCenterAxis(int32_t bits)
{
    switch (bits)
    {
    case NETF_ORIGIN_X:
        return 0;
    case NETF_ORIGIN_Y:
        return 1;
    default:
        return 2;
    }
}

// ---- messages ----

// Takes a new byte for the bits when the last one is used up.
static bool BeginWriteBit(msg_t *msg)
{
    if ((msg->bit & 7) != 0)
        return true;
    if (msg->cursize >= msg->maxsize)
    {
        msg->overflowed = 1;
        return false;
    }
    msg->bit = 8 * msg->cursize;
    msg->data[msg->cursize++] = 0;
    return true;
}

static uint8_t GetByte(const msg_t *msg, int32_t where)
{
    return where < msg->cursize ? msg->data[where] : msg->splitData[where - msg->cursize];
}

static bool CanRead(msg_t *msg, int32_t length)
{
    if (msg->readcount + length <= msg->cursize + msg->splitSize)
        return true;
    msg->overflowed = 1;
    return false;
}

template <typename T> static T ReadValue(msg_t *msg, T whenExhausted)
{
    if (!CanRead(msg, sizeof(T)))
        return whenExhausted;

    uint8_t bytes[sizeof(T)];
    for (uint8_t &byte : bytes)
        byte = GetByte(msg, msg->readcount++);
    return std::bit_cast<T>(bytes);
}

template <typename T> static void WriteValue(msg_t *msg, T value)
{
    MSG_WriteData(msg, &value, sizeof(value));
}

static void WriteBit(msg_t *msg, bool value)
{
    if (value)
        MSG_WriteBit1(msg);
    else
        MSG_WriteBit0(msg);
}

static void WriteStringOfSize(msg_t *msg, const char *string, size_t maxSize, const char *tooLong)
{
    const size_t length = std::strlen(string);
    if (length >= maxSize)
    {
        Com_Printf(PRINT_CHANNEL_SYSTEM, "%s", tooLong);
        MSG_WriteByte(msg, 0);
        return;
    }

    char clean[BIG_INFO_STRING];
    for (size_t i = 0; i < length; ++i)
        clean[i] = string[i] == '\x92' ? '\'' : string[i];
    clean[length] = '\0';
    MSG_WriteData(msg, clean, static_cast<int32_t>(length) + 1);
}

struct ReadStringRules
{
    bool replacePercent;
    bool stopAtNewline;
};

static char *ReadStringOfSize(msg_t *msg, char *string, size_t size, ReadStringRules rules)
{
    for (size_t i = 0;; ++i)
    {
        int32_t c = MSG_ReadByte(msg);
        if (c == -1)
            c = 0;
        else if (c == '%' && rules.replacePercent)
            c = '.';
        else if (c == '\n' && rules.stopAtNewline)
            c = 0;

        if (i < size)
            string[i] = c == 0x92 ? '\'' : static_cast<char>(c);
        if (c == 0)
            break;
    }
    string[size - 1] = '\0';
    return string;
}

// ---- the encodings of a single field ----

// True for values that differ but would arrive the same. jb_mp_s: 0x10444000
static bool ValuesAreEqual(int32_t bits, uint32_t from, uint32_t to)
{
    switch (bits)
    {
    case NETF_ANGLE16_OR_ZERO:
    case NETF_ANGLE16:
        return AngleToShort(AsFloat(from)) == AngleToShort(AsFloat(to));
    case NETF_HUNDREDS:
        return static_cast<int32_t>(from) / 100 == static_cast<int32_t>(to) / 100;
    case NETF_ORIGIN_X:
    case NETF_ORIGIN_Y:
    case NETF_ORIGIN_Z:
        return RoundToInt(AsFloat(from)) == RoundToInt(AsFloat(to));
    default:
        return false;
    }
}

static bool FieldChanged(const NetField &field, const void *from, const void *to)
{
    const uint32_t fromValue = LoadDword(from, field.offset);
    const uint32_t toValue = LoadDword(to, field.offset);
    return fromValue != toValue && !ValuesAreEqual(field.bits, fromValue, toValue);
}

// jb_mp_s: 0x10444290
static void WriteDeltaTime(msg_t *msg, int32_t time, int32_t timeBase)
{
    if (static_cast<uint32_t>(time - timeBase) >= 0xFFFFFF01 || time == timeBase)
    {
        MSG_WriteBit0(msg);
        MSG_WriteBits(msg, timeBase - time, 8);
    }
    else
    {
        MSG_WriteBit1(msg);
        MSG_WriteLong(msg, time);
    }
}

// jb_mp_s: 0x103EF7A0
static int32_t ReadDeltaTime(msg_t *msg, int32_t timeBase)
{
    return MSG_ReadBit(msg) ? MSG_ReadLong(msg) : timeBase - MSG_ReadBits(msg, 8);
}

// jb_mp_s: 0x104441C0 (x, y), 0x10444110 (z)
static void WriteOriginFloat(msg_t *msg, int32_t bits, float value, float oldValue)
{
    const int32_t oldRounded = RoundToInt(oldValue);
    const int32_t rounded = RoundToInt(value);
    const int32_t delta = rounded - oldRounded + 64;

    if (delta >= 0 && delta < 128)
    {
        MSG_WriteBit0(msg);
        MSG_WriteBits(msg, delta, 7);
    }
    else
    {
        const int32_t base = Truncate(serverMapCenter[MapCenterAxis(bits)] + 0.5);
        MSG_WriteBit1(msg);
        MSG_WriteBits(msg, (rounded - base + 0x8000) ^ (oldRounded - base + 0x8000), 16);
    }
}

// jb_mp_s: 0x103EEFA0 (x, y), 0x103EEF20 (z)
static float ReadOriginFloat(msg_t *msg, int32_t bits, float oldValue)
{
    if (!MSG_ReadBit(msg))
        return static_cast<float>(static_cast<double>(MSG_ReadBits(msg, 7) - 64) + oldValue);

    const int32_t base = Truncate(clientMapCenter[MapCenterAxis(bits)] + 0.5);
    const int32_t sent = MSG_ReadBits(msg, 16);
    return static_cast<float>((sent ^ (Truncate(oldValue) - base + 0x8000)) + base - 0x8000);
}

// Flags: the index of the one bit that changed, or all bytes. jb_mp_s: 0x10443E20 (4 bytes), 0x10443ED0 (3)
static void WriteDeltaFlags(msg_t *msg, uint32_t oldFlags, uint32_t flags, int32_t byteCount)
{
    const uint32_t changed = oldFlags ^ flags;
    if (std::has_single_bit(changed))
    {
        MSG_WriteBit0(msg);
        MSG_WriteBits(msg, std::countr_zero(changed), 5);
        return;
    }

    MSG_WriteBit1(msg);
    for (int32_t i = 0; i < byteCount; ++i)
        MSG_WriteByte(msg, flags >> (8 * i));
}

// jb_mp_s: 0x103EF030 (4 bytes), 0x103EF0B0 (3)
static uint32_t ReadDeltaFlags(msg_t *msg, uint32_t oldFlags, int32_t byteCount)
{
    if (MSG_ReadBit(msg) != 1)
        return oldFlags ^ (1u << (MSG_ReadBits(msg, 5) & 31));

    uint32_t flags = 0;
    for (int32_t i = 0; i < byteCount; ++i)
        flags |= static_cast<uint32_t>(MSG_ReadByte(msg)) << (8 * i);
    return flags;
}

// Floats that are often whole numbers: a whole number in [-half, half) is sent in lowBits + 8 bits,
// anything else as a raw dword.
struct WholeFloatRange
{
    int32_t half;
    int32_t lowBits;
};

constexpr WholeFloatRange FLOAT_RANGE = {4096, 5};
constexpr WholeFloatRange HUD_COORD_RANGE = {2048, 4};

static void WriteDeltaWholeFloat(msg_t *msg, uint32_t oldBits, uint32_t bits, WholeFloatRange range, bool checkOldValue)
{
    const int32_t whole = Truncate(AsFloat(bits));
    const int32_t oldWhole = Truncate(AsFloat(oldBits));
    const auto inRange = [range](int32_t value) {
        return static_cast<uint32_t>(value) + range.half < 2u * range.half;
    };

    if (bits != FLOAT_NEGATIVE_ZERO && static_cast<float>(whole) == AsFloat(bits) && inRange(whole)
        && (!checkOldValue || inRange(oldWhole)))
    {
        const uint32_t delta = (static_cast<uint32_t>(whole) + range.half) ^ (static_cast<uint32_t>(oldWhole) + range.half);
        MSG_WriteBit0(msg);
        MSG_WriteBits(msg, delta, range.lowBits);
        MSG_WriteByte(msg, delta >> range.lowBits);
    }
    else
    {
        MSG_WriteBit1(msg);
        MSG_WriteLong(msg, oldBits ^ bits);
    }
}

static uint32_t ReadDeltaWholeFloat(msg_t *msg, uint32_t oldBits, WholeFloatRange range)
{
    if (MSG_ReadBit(msg))
        return MSG_ReadLong(msg) ^ oldBits;

    uint32_t delta = MSG_ReadBits(msg, range.lowBits);
    delta += static_cast<uint32_t>(MSG_ReadByte(msg)) << range.lowBits;
    const uint32_t oldWhole = static_cast<uint32_t>(Truncate(AsFloat(oldBits))) + range.half;
    return AsBits(static_cast<float>(static_cast<int32_t>((oldWhole ^ delta) - range.half)));
}

static void WriteDeltaColor(msg_t *msg, uint32_t oldValue, uint32_t value)
{
    const uint32_t oldAlpha = oldValue >> 24;
    const uint32_t alpha = value >> 24;
    const bool sameRgb = ((oldValue ^ value) & 0xFFFFFF) == 0;

    // A plain fade in or out.
    if (sameRgb && ((oldAlpha == 0xFF && alpha == 0) || (oldAlpha == 0 && alpha == 0xFF)))
    {
        MSG_WriteBit1(msg);
        return;
    }

    MSG_WriteBit0(msg);
    if (sameRgb)
    {
        MSG_WriteBit1(msg);
    }
    else
    {
        MSG_WriteBit0(msg);
        MSG_WriteByte(msg, value);
        MSG_WriteByte(msg, value >> 8);
        MSG_WriteByte(msg, value >> 16);
    }
    MSG_WriteBits(msg, alpha >> 3, 5);
}

// current: what the destination holds, the DLL leaves its rgb when the message says "same rgb".
static uint32_t ReadDeltaColor(msg_t *msg, uint32_t oldValue, uint32_t current)
{
    if (MSG_ReadBit(msg))
        return (oldValue & 0xFFFFFF) | (oldValue >> 24 ? 0 : 0xFF000000);

    uint32_t rgb = current & 0xFFFFFF;
    if (!MSG_ReadBit(msg))
    {
        rgb = MSG_ReadByte(msg) & 0xFF;
        rgb |= (MSG_ReadByte(msg) & 0xFF) << 8;
        rgb |= (MSG_ReadByte(msg) & 0xFF) << 16;
    }
    return rgb | static_cast<uint32_t>(MSG_ReadBits(msg, 5)) << 27;
}

static void WriteGroundEntity(msg_t *msg, uint32_t entityNum)
{
    WriteBit(msg, entityNum == ENTITYNUM_WORLD);
    if (entityNum == ENTITYNUM_WORLD)
        return;

    WriteBit(msg, entityNum == 0);
    if (entityNum == 0)
        return;

    MSG_WriteBits(msg, entityNum, 2);
    MSG_WriteByte(msg, entityNum >> 2);
}

// jb_mp_s: 0x103EF1B0
static int32_t ReadGroundEntity(msg_t *msg)
{
    if (MSG_ReadBit(msg) == 1)
        return ENTITYNUM_WORLD;
    if (MSG_ReadBit(msg) == 1)
        return 0;

    const int32_t low = MSG_ReadBits(msg, 2);
    return low | static_cast<int32_t>(static_cast<uint32_t>(MSG_ReadByte(msg)) << 2);
}

static void WriteDeltaInteger(msg_t *msg, uint32_t oldValue, uint32_t value, int32_t bits)
{
    if (value == 0)
    {
        MSG_WriteBit0(msg);
        return;
    }

    MSG_WriteBit1(msg);
    uint32_t delta = oldValue ^ value;
    int32_t bitCount = bits < 0 ? -bits : bits;
    if (const int32_t partial = bitCount & 7)
    {
        MSG_WriteBits(msg, delta, partial);
        delta >>= partial;
        bitCount -= partial;
    }
    for (; bitCount > 0; bitCount -= 8)
    {
        MSG_WriteByte(msg, delta);
        delta >>= 8;
    }
}

static uint32_t ReadDeltaInteger(msg_t *msg, uint32_t oldValue, int32_t bits)
{
    if (!MSG_ReadBit(msg))
        return 0;

    const int32_t bitCount = bits < 0 ? -bits : bits;
    int32_t bit = bitCount & 7;
    uint32_t delta = bit ? MSG_ReadBits(msg, bit) : 0;
    for (; bit < bitCount; bit += 8)
        delta |= static_cast<uint32_t>(MSG_ReadByte(msg)) << bit;

    const uint32_t mask = bitCount == 32 ? 0xFFFFFFFF : (1u << bitCount) - 1;
    uint32_t value = delta ^ (oldValue & mask);
    if (bits < 0 && (value & (1u << (bitCount - 1))) != 0)
        value |= ~mask;
    return value;
}

// noXor: against zero, and always marked as changed. jb_mp_s: 0x10444390
static void WriteDeltaField(
    msg_t *msg, int32_t time, const void *from, const void *to, const NetField &field, bool noXor = false)
{
    const uint32_t oldValue = noXor ? 0 : LoadDword(from, field.offset);
    const uint32_t value = LoadDword(to, field.offset);

    if (field.changeHints != NETF_HINT_ALWAYS)
    {
        const bool changed = noXor || (oldValue != value && !ValuesAreEqual(field.bits, oldValue, value));
        WriteBit(msg, changed);
        if (!changed)
            return;
    }

    switch (field.bits)
    {
    case NETF_FLOAT:
        if (AsFloat(value) == 0.0f)
        {
            MSG_WriteBit0(msg);
            WriteBit(msg, value == FLOAT_NEGATIVE_ZERO);
        }
        else
        {
            MSG_WriteBit1(msg);
            WriteDeltaWholeFloat(msg, oldValue, value, FLOAT_RANGE, true);
        }
        break;
    case NETF_FLOAT_ALWAYS:
        WriteDeltaWholeFloat(msg, oldValue, value, FLOAT_RANGE, false);
        break;
    case NETF_FLOAT_XOR:
        MSG_WriteLong(msg, oldValue ^ value);
        break;
    case NETF_FRACTION8:
        MSG_WriteByte(msg, Truncate(AsFloat(value) * 255.0));
        break;
    case NETF_HUD_COORD:
        if (value == 0)
        {
            MSG_WriteBit0(msg);
        }
        else
        {
            MSG_WriteBit1(msg);
            WriteDeltaWholeFloat(msg, oldValue, value, HUD_COORD_RANGE, false);
        }
        break;
    case NETF_ANGLE16_OR_ZERO:
        WriteBit(msg, value != 0);
        if (value != 0)
            MSG_WriteShort(msg, AngleToShort(AsFloat(value)));
        break;
    case NETF_ANGLE16:
        MSG_WriteShort(msg, AngleToShort(AsFloat(value)));
        break;
    case NETF_FONTSCALE:
        MSG_WriteBits(msg, RoundToInt(static_cast<float>((AsFloat(value) - FONTSCALE_MIN) * 10.0)), 5);
        break;
    case NETF_COLOR:
        WriteDeltaColor(msg, oldValue, value);
        break;
    case NETF_TIME:
        WriteDeltaTime(msg, value, time);
        break;
    case NETF_EFLAGS24:
        WriteDeltaFlags(msg, oldValue, value, 3);
        break;
    case NETF_EFLAGS32:
        WriteDeltaFlags(msg, oldValue, value, 4);
        break;
    case NETF_GROUND_ENTITY:
        WriteGroundEntity(msg, value);
        break;
    case NETF_EVENT:
    case NETF_EVENT_PARM:
        MSG_WriteByte(msg, value);
        break;
    case NETF_ORIGIN_X:
    case NETF_ORIGIN_Y:
    case NETF_ORIGIN_Z:
        WriteOriginFloat(msg, field.bits, AsFloat(value), AsFloat(oldValue));
        break;
    case NETF_HUNDREDS:
        MSG_WriteBits(msg, static_cast<int32_t>(value) / 100, 7);
        break;
    case NETF_ENTITY_CLIENT:
        WriteDeltaInteger(msg, oldValue, value, com_playerSlots > STOCK_MAX_CLIENTS ? 6 : 5);
        break;
    default:
        WriteDeltaInteger(msg, oldValue, value, field.bits);
        break;
    }
}

// jb_mp_s: 0x103EFBD0
static void ReadDeltaField(msg_t *msg, int32_t time, const void *from, void *to, const NetField &field, bool noXor = false)
{
    const uint32_t oldValue = noXor ? 0 : LoadDword(from, field.offset);
    if (field.changeHints != NETF_HINT_ALWAYS && !MSG_ReadBit(msg))
    {
        StoreDword(to, field.offset, oldValue);
        return;
    }

    uint32_t value;
    switch (field.bits)
    {
    case NETF_FLOAT:
        if (MSG_ReadBit(msg))
            value = ReadDeltaWholeFloat(msg, oldValue, FLOAT_RANGE);
        else
            value = static_cast<uint32_t>(MSG_ReadBit(msg)) << 31;
        break;
    case NETF_FLOAT_ALWAYS:
        value = ReadDeltaWholeFloat(msg, oldValue, FLOAT_RANGE);
        break;
    case NETF_FLOAT_XOR:
        value = MSG_ReadLong(msg) ^ oldValue;
        break;
    case NETF_FRACTION8:
        value = AsBits(static_cast<float>(MSG_ReadByte(msg) / 255.0));
        break;
    case NETF_HUD_COORD:
        value = MSG_ReadBit(msg) ? ReadDeltaWholeFloat(msg, oldValue, HUD_COORD_RANGE) : 0;
        break;
    case NETF_ANGLE16_OR_ZERO:
        value = MSG_ReadBit(msg) ? AsBits(static_cast<float>(MSG_ReadShort(msg) * SHORT_TO_ANGLE)) : 0;
        break;
    case NETF_ANGLE16:
        value = AsBits(static_cast<float>(MSG_ReadShort(msg) * SHORT_TO_ANGLE));
        break;
    case NETF_FONTSCALE:
        value = AsBits(static_cast<float>(MSG_ReadBits(msg, 5) / 10.0 + FONTSCALE_MIN));
        break;
    case NETF_COLOR:
        value = ReadDeltaColor(msg, oldValue, LoadDword(to, field.offset));
        break;
    case NETF_TIME:
        value = ReadDeltaTime(msg, time);
        break;
    case NETF_EFLAGS24:
        value = ReadDeltaFlags(msg, oldValue, 3);
        break;
    case NETF_EFLAGS32:
        value = ReadDeltaFlags(msg, oldValue, 4);
        break;
    case NETF_GROUND_ENTITY:
        value = ReadGroundEntity(msg);
        break;
    case NETF_EVENT:
    case NETF_EVENT_PARM:
        value = MSG_ReadByte(msg);
        break;
    case NETF_ORIGIN_X:
    case NETF_ORIGIN_Y:
    case NETF_ORIGIN_Z:
        value = AsBits(ReadOriginFloat(msg, field.bits, AsFloat(oldValue)));
        break;
    case NETF_HUNDREDS:
        value = 100 * MSG_ReadBits(msg, 7);
        break;
    case NETF_ENTITY_CLIENT:
        value = ReadDeltaInteger(msg, oldValue, com_playerSlots > STOCK_MAX_CLIENTS ? 6 : 5);
        break;
    default:
        value = ReadDeltaInteger(msg, oldValue, field.bits);
        break;
    }
    StoreDword(to, field.offset, value);
}

static void CopyFields(std::span<const NetField> fields, const void *from, void *to)
{
    for (const NetField &field : fields)
        StoreDword(to, field.offset, LoadDword(from, field.offset));
}

// ---- structs with an index ----

// The index is the first dword of the struct. listBit: a 1 in front, for lists that end with a 0.
// jb_mp_s: 0x10444C80, and without listBit 0x10444A50
static void WriteDeltaStruct(msg_t *msg, int32_t time, const void *from, const void *to, bool force,
    std::span<const NetField> fields, int32_t indexBits, bool listBit)
{
    size_t lastChanged = 0;
    for (size_t i = 0; i < fields.size(); ++i)
    {
        if (FieldChanged(fields[i], from, to))
            lastChanged = i + 1;
    }
    if (lastChanged == 0 && !force)
        return;

    if (listBit)
        MSG_WriteBit1(msg);
    MSG_WriteEntityIndex(msg, static_cast<int32_t>(LoadDword(to, 0)), indexBits);
    MSG_WriteBit0(msg); // not removed
    WriteBit(msg, lastChanged != 0);
    if (lastChanged == 0)
        return;

    MSG_WriteBits(msg, static_cast<uint32_t>(lastChanged), std::bit_width(static_cast<uint32_t>(fields.size())));
    for (const NetField &field : fields.first(lastChanged))
        WriteDeltaField(msg, time, from, to, field);
}

static void WriteRemoved(msg_t *msg, const void *from, int32_t indexBits, bool listBit)
{
    if (listBit)
        MSG_WriteBit1(msg);
    MSG_WriteEntityIndex(msg, static_cast<int32_t>(LoadDword(from, 0)), indexBits);
    MSG_WriteBit1(msg);
}

// jb_mp_s: 0x103F0B30
static bool ReadDeltaStruct(msg_t *msg, int32_t time, const void *from, void *to, size_t size, int32_t number,
    std::span<const NetField> fields)
{
    if (MSG_ReadBit(msg) == 1)
        return true;
    if (!MSG_ReadBit(msg))
    {
        std::memcpy(to, from, size);
        return false;
    }

    // -1 when the message is exhausted
    const uint32_t lastChanged = MSG_ReadBits(msg, std::bit_width(static_cast<uint32_t>(fields.size())));
    if (lastChanged > fields.size())
    {
        msg->overflowed = 1;
        return false;
    }

    StoreDword(to, 0, number);
    for (const NetField &field : fields.first(lastChanged))
        ReadDeltaField(msg, time, from, to, field);
    CopyFields(fields.subspan(lastChanged), from, to);
    return false;
}

// ---- parts of the player state ----

// jb_mp_s: 0x10444310
static bool ShouldSendPlayerField(const NetField &field, const SnapshotInfo_t &info, const playerState_t *from,
    const playerState_t *to, bool sendPredictedFields)
{
    // The client knows its own view angles unless something else moves them.
    if (field.bits == NETF_ANGLE16)
    {
        return info.archived || (to->otherFlags & 2) != 0 || ((from->eFlags ^ to->eFlags) & EF_TELEPORT_BIT) != 0
            || to->viewlocked_entNum != ENTITYNUM_NONE || to->pm_type == PM_INTERMISSION;
    }
    if (field.changeHints == NETF_HINT_PREDICTED && !info.archived)
        return sendPredictedFields;
    return FieldChanged(field, from, to);
}

// The ammo arrays are sent as plain shorts, in blocks of 16: one bit, and if it is set a mask of the changed values.
constexpr int32_t SHORTS_PER_BLOCK = 16;

static uint32_t ChangedMask(const int32_t *from, const int32_t *to)
{
    uint32_t mask = 0;
    for (int32_t i = 0; i < SHORTS_PER_BLOCK; ++i)
    {
        if (from[i] != to[i])
            mask |= 1u << i;
    }
    return mask;
}

static void WriteChangedShorts(msg_t *msg, const int32_t *from, const int32_t *to, int32_t count)
{
    for (int32_t block = 0; block < count; block += SHORTS_PER_BLOCK)
    {
        const uint32_t mask = ChangedMask(from + block, to + block);
        WriteBit(msg, mask != 0);
        if (mask == 0)
            continue;

        MSG_WriteShort(msg, mask);
        for (int32_t i = 0; i < SHORTS_PER_BLOCK; ++i)
        {
            if ((mask & (1u << i)) != 0)
                MSG_WriteShort(msg, to[block + i]);
        }
    }
}

static void ReadChangedShorts(msg_t *msg, int32_t *to, int32_t count)
{
    for (int32_t block = 0; block < count; block += SHORTS_PER_BLOCK)
    {
        if (!MSG_ReadBit(msg))
            continue;

        const uint32_t mask = MSG_ReadShort(msg);
        for (int32_t i = 0; i < SHORTS_PER_BLOCK; ++i)
        {
            if ((mask & (1u << i)) != 0)
                to[block + i] = MSG_ReadShort(msg);
        }
    }
}

constexpr int32_t AMMO_SENT = 64;

static void WriteDeltaStats(msg_t *msg, const playerState_t *from, const playerState_t *to)
{
    uint32_t mask = 0;
    for (int32_t i = 0; i < MAX_STATS; ++i)
    {
        if (from->stats[i] != to->stats[i])
            mask |= 1u << i;
    }
    WriteBit(msg, mask != 0);
    if (mask == 0)
        return;

    MSG_WriteBits(msg, mask, MAX_STATS);
    for (int32_t i = 0; i < STAT_IDENT_CLIENT_NUM; ++i)
    {
        if ((mask & (1u << i)) != 0)
            MSG_WriteShort(msg, to->stats[i]);
    }
    if ((mask & (1u << STAT_IDENT_CLIENT_NUM)) != 0)
        MSG_WriteBits(msg, to->stats[STAT_IDENT_CLIENT_NUM], 4);
    if ((mask & (1u << STAT_SPAWN_COUNT)) != 0)
        MSG_WriteByte(msg, to->stats[STAT_SPAWN_COUNT]);
}

static void ReadDeltaStats(msg_t *msg, playerState_t *to)
{
    if (!MSG_ReadBit(msg))
        return;

    const uint32_t mask = MSG_ReadBits(msg, MAX_STATS);
    for (int32_t i = 0; i < STAT_IDENT_CLIENT_NUM; ++i)
    {
        if ((mask & (1u << i)) != 0)
            to->stats[i] = MSG_ReadShort(msg);
    }
    if ((mask & (1u << STAT_IDENT_CLIENT_NUM)) != 0)
        to->stats[STAT_IDENT_CLIENT_NUM] = MSG_ReadBits(msg, 4);
    if ((mask & (1u << STAT_SPAWN_COUNT)) != 0)
        to->stats[STAT_SPAWN_COUNT] = MSG_ReadByte(msg);
}

// jb_mp_s: 0x10444EC0
static void WriteDeltaObjective(msg_t *msg, int32_t time, const objective_t *from, const objective_t *to)
{
    bool changed = false;
    for (const NetField &field : objectiveFields)
        changed = changed || FieldChanged(field, from, to);

    WriteBit(msg, changed);
    if (!changed)
        return;
    for (const NetField &field : objectiveFields)
        WriteDeltaField(msg, time, from, to, field);
}

// jb_mp_s: 0x103F0CA0
static void ReadDeltaObjective(msg_t *msg, int32_t time, const objective_t *from, objective_t *to)
{
    if (MSG_ReadBit(msg))
    {
        for (const NetField &field : objectiveFields)
            ReadDeltaField(msg, time, from, to, field);
    }
    else
    {
        CopyFields(objectiveFields, from, to);
    }
}

// jb_mp_s: 0x10444940
static void WriteDeltaHudElems(msg_t *msg, int32_t time, const hudelem_t *from, const hudelem_t *to)
{
    int32_t count = 0;
    while (count < MAX_HUDELEMS && to[count].type != HE_TYPE_FREE)
        ++count;
    MSG_WriteBits(msg, count, 5);

    for (int32_t i = 0; i < count; ++i)
    {
        // Unlike in the other structs this is an index, so the first field is always looked at.
        size_t lastChanged = 0;
        for (size_t k = 0; k < std::size(hudElemFields); ++k)
        {
            if (FieldChanged(hudElemFields[k], &from[i], &to[i]))
                lastChanged = k;
        }
        MSG_WriteBits(msg, static_cast<uint32_t>(lastChanged), 5);
        for (size_t k = 0; k <= lastChanged; ++k)
            WriteDeltaField(msg, time, &from[i], &to[i], hudElemFields[k]);
    }
}

// jb_mp_s: 0x103F0840
static void ReadDeltaHudElems(msg_t *msg, int32_t time, const hudelem_t *from, hudelem_t *to)
{
    const std::span<const NetField> fields = hudElemFields;
    const int32_t count = MSG_ReadBits(msg, 5) & 31;

    for (int32_t i = 0; i < count; ++i)
    {
        const size_t sentCount = static_cast<size_t>(MSG_ReadBits(msg, 5) & 31) + 1;
        for (const NetField &field : fields.first(sentCount))
            ReadDeltaField(msg, time, &from[i], &to[i], field);
        CopyFields(fields.subspan(sentCount), &from[i], &to[i]);
    }
    std::memset(to + count, 0, sizeof(hudelem_t) * (MAX_HUDELEMS - count));
}

// ---- user commands ----

enum moveFlags_t : uint32_t
{
    MOVE_FORWARD = 1,
    MOVE_BACK = 2,
    MOVE_RIGHT = 4,
    MOVE_LEFT = 8,
};

static uint32_t MoveFlags(const usercmd_t &cmd)
{
    uint32_t flags = 0;
    if (cmd.forwardmove > 10)
        flags = MOVE_FORWARD;
    else if (cmd.forwardmove < -10)
        flags = MOVE_BACK;
    if (cmd.rightmove > 10)
        flags |= MOVE_RIGHT;
    else if (cmd.rightmove < -10)
        flags |= MOVE_LEFT;
    return flags;
}

int32_t msg_protocolVersion = PROTOCOL_STOCK;

static uint32_t PackMove(const usercmd_t &cmd)
{
    return static_cast<uint8_t>(cmd.forwardmove) | static_cast<uint32_t>(static_cast<uint8_t>(cmd.rightmove)) << 8;
}

static int8_t MoveAxis(uint32_t flags, uint32_t positive, uint32_t negative)
{
    if ((flags & positive) != 0)
        return 127;
    return (flags & negative) != 0 ? -127 : 0;
}

// jb_mp_s: 0x103EECA0
static void WriteDeltaKey(msg_t *msg, uint32_t key, uint32_t oldValue, uint32_t value, int32_t bits)
{
    WriteBit(msg, oldValue != value);
    if (oldValue != value)
        MSG_WriteBits(msg, value ^ key, bits);
}

static uint32_t ReadDeltaKey(msg_t *msg, uint32_t key, uint32_t oldValue, int32_t bits)
{
    if (!MSG_ReadBit(msg))
        return oldValue;
    return MSG_ReadBits(msg, bits) ^ (key & ((1u << bits) - 1));
}

// jb_mp_s: 0x103EEC10
static void WriteDeltaKeyByte(msg_t *msg, uint32_t key, uint8_t oldValue, uint8_t value)
{
    WriteBit(msg, oldValue != value);
    if (oldValue != value)
        MSG_WriteByte(msg, value ^ key);
}

static uint8_t ReadDeltaKeyByte(msg_t *msg, uint32_t key, uint8_t oldValue)
{
    return MSG_ReadBit(msg) ? static_cast<uint8_t>(MSG_ReadByte(msg) ^ key) : oldValue;
}

// jb_mp_s: 0x103EF240
static void WriteDeltaKeyShort(msg_t *msg, uint32_t key, int32_t oldValue, int32_t value)
{
    const bool changed = static_cast<uint16_t>(oldValue) != static_cast<uint16_t>(value);
    WriteBit(msg, changed);
    if (changed)
        MSG_WriteShort(msg, value ^ key);
}

static uint16_t ReadDeltaKeyShort(msg_t *msg, uint32_t key, int32_t oldValue)
{
    return static_cast<uint16_t>(MSG_ReadBit(msg) ? MSG_ReadShort(msg) ^ key : oldValue);
}

// What is sent of the two move axes, by the protocol.
static uint32_t EncodeMove(const usercmd_t &cmd)
{
    return msg_protocolVersion == PROTOCOL_CONSOLATION ? PackMove(cmd) : MoveFlags(cmd);
}

// What the short and the full form have in common.
static void WriteUsercmdView(msg_t *msg, uint32_t key, const usercmd_t *from, const usercmd_t *to)
{
    WriteDeltaKeyShort(msg, key, from->angles[0], to->angles[0]);
    WriteDeltaKeyShort(msg, key, from->angles[1], to->angles[1]);
    if (msg_protocolVersion == PROTOCOL_CONSOLATION)
        WriteDeltaKey(msg, key & 0xFFFF, EncodeMove(*from), EncodeMove(*to), 16);
    else
        WriteDeltaKey(msg, key, EncodeMove(*from), EncodeMove(*to), 4);
    WriteDeltaKeyByte(msg, key, from->playerType, to->playerType);
}

static void ReadUsercmdView(msg_t *msg, uint32_t key, const usercmd_t *from, usercmd_t *to)
{
    to->angles[0] = ReadDeltaKeyShort(msg, key, from->angles[0]);
    to->angles[1] = ReadDeltaKeyShort(msg, key, from->angles[1]);
    if (msg_protocolVersion == PROTOCOL_CONSOLATION)
    {
        const uint32_t move = ReadDeltaKey(msg, key, PackMove(*from), 16);
        to->forwardmove = static_cast<int8_t>(move & 0xFF);
        to->rightmove = static_cast<int8_t>(move >> 8 & 0xFF);
    }
    else
    {
        const uint32_t moveFlags = ReadDeltaKey(msg, key, MoveFlags(*from), 4);
        to->forwardmove = MoveAxis(moveFlags, MOVE_FORWARD, MOVE_BACK);
        to->rightmove = MoveAxis(moveFlags, MOVE_RIGHT, MOVE_LEFT);
    }
    to->playerType = ReadDeltaKeyByte(msg, key, from->playerType);
}


// ---- net field tables ----

const NetFieldList &MSG_GetStateFieldListForEntityType(int32_t eType)
{
    return stateFieldLists[eType >= 0 && eType < ET_EVENTS ? eType : ET_EVENTS];
}

std::span<const NetField> MSG_GetArchivedEntityFields()
{
    return archivedEntityFields;
}

std::span<const NetField> MSG_GetClientStateFields()
{
    return clientStateFields;
}

std::span<const NetField> MSG_GetPlayerStateFields()
{
    return playerStateFields;
}

std::span<const NetField> MSG_GetObjectiveFields()
{
    return objectiveFields;
}

std::span<const NetField> MSG_GetHudElemFields()
{
    return hudElemFields;
}

void MSG_SetServerMapCenter(const float center[3])
{
    std::memcpy(serverMapCenter, center, sizeof(serverMapCenter));
}

void MSG_SetClientMapCenter(const float center[3])
{
    std::memcpy(clientMapCenter, center, sizeof(clientMapCenter));
}

// ---- messages ----

// jb_mp_s: 0x103F0D90
void MSG_Init(msg_t *msg, uint8_t *data, int32_t length)
{
    *msg = {};
    msg->data = data;
    msg->maxsize = length;
}

void MSG_InitReadOnly(msg_t *msg, uint8_t *data, int32_t length)
{
    MSG_Init(msg, data, length);
    msg->readOnly = 1;
    msg->cursize = length;
}

// Inlined in the DLL, for example at 0x102F1F10.
void MSG_InitReadOnlySplit(msg_t *msg, uint8_t *data, int32_t length, uint8_t *splitData, int32_t splitLength)
{
    MSG_Init(msg, data, length + splitLength);
    msg->readOnly = 1;
    msg->cursize = length;
    msg->splitData = splitData;
    msg->splitSize = splitLength;
}

void MSG_BeginReading(msg_t *msg)
{
    msg->overflowed = 0;
    msg->readcount = 0;
    msg->bit = 0;
}

// jb_mp_s: 0x103EEBC0
void MSG_Discard(msg_t *msg)
{
    msg->overflowed = 1;
    msg->cursize = msg->readcount;
    msg->splitSize = 0;
}

int32_t MSG_GetUsedBitCount(const msg_t *msg)
{
    return 8 * (msg->cursize + msg->splitSize) - (-msg->bit & 7);
}

// jb_mp_s: 0x103EE820
void MSG_ClearLastReferencedEntity(msg_t *msg)
{
    msg->lastEntityRef = -1;
}

// jb_mp_s: 0x103EEB00
void MSG_WriteBit0(msg_t *msg)
{
    if (BeginWriteBit(msg))
        ++msg->bit;
}

// jb_mp_s: 0x103EEAB0
void MSG_WriteBit1(msg_t *msg)
{
    if (!BeginWriteBit(msg))
        return;
    msg->data[msg->bit >> 3] |= 1 << (msg->bit & 7);
    ++msg->bit;
}

// jb_mp_s: 0x103EEB30
void MSG_WriteBits(msg_t *msg, uint32_t value, int32_t bits)
{
    if (msg->maxsize - msg->cursize < 4)
    {
        msg->overflowed = 1;
        return;
    }
    for (int32_t i = 0; i < bits; ++i)
        WriteBit(msg, ((value >> i) & 1) != 0);
}

// jb_mp_s: 0x103EEA90
void MSG_WriteByte(msg_t *msg, int32_t value)
{
    WriteValue(msg, static_cast<uint8_t>(value));
}

void MSG_WriteShort(msg_t *msg, int32_t value)
{
    WriteValue(msg, static_cast<uint16_t>(value));
}

// jb_mp_s: 0x103EED30
void MSG_WriteLong(msg_t *msg, int32_t value)
{
    WriteValue(msg, value);
}

// jb_mp_s: 0x103EEA20
void MSG_WriteInt64(msg_t *msg, uint64_t value)
{
    WriteValue(msg, value);
}

// jb_mp_s: 0x103EEA60
void MSG_WriteData(msg_t *msg, const void *data, int32_t length)
{
    if (msg->cursize + length > msg->maxsize)
    {
        msg->overflowed = 1;
        return;
    }
    std::memcpy(msg->data + msg->cursize, data, length);
    msg->cursize += length;
}

// jb_mp_s: 0x103F0730
void MSG_WriteString(msg_t *msg, const char *string)
{
    WriteStringOfSize(msg, string, MAX_STRING_CHARS, "MSG_WriteString: MAX_STRING_CHARS");
}

// jb_mp_s: 0x103F0620
void MSG_WriteBigString(msg_t *msg, const char *string)
{
    WriteStringOfSize(msg, string, BIG_INFO_STRING, "MSG_WriteString: BIG_INFO_STRING");
}

// jb_mp_s: 0x103EEDE0
int32_t MSG_ReadBit(msg_t *msg)
{
    if ((msg->bit & 7) == 0)
    {
        if (!CanRead(msg, 1))
            return -1;
        msg->bit = 8 * msg->readcount++;
    }
    const int32_t value = GetByte(msg, msg->bit >> 3) >> (msg->bit & 7);
    ++msg->bit;
    return value & 1;
}

// jb_mp_s: 0x103EEE50
int32_t MSG_ReadBits(msg_t *msg, int32_t bits)
{
    uint32_t value = 0;
    for (int32_t i = 0; i < bits; ++i)
    {
        const int32_t bit = MSG_ReadBit(msg);
        if (bit < 0)
            return -1;
        value |= static_cast<uint32_t>(bit) << i;
    }
    return static_cast<int32_t>(value);
}

// jb_mp_s: 0x103EECF0
int32_t MSG_ReadByte(msg_t *msg)
{
    return CanRead(msg, 1) ? GetByte(msg, msg->readcount++) : -1;
}

// jb_mp_s: 0x103EF690
int32_t MSG_ReadShort(msg_t *msg)
{
    return ReadValue<int16_t>(msg, -1);
}

// jb_mp_s: 0x103EF5E0
int32_t MSG_ReadLong(msg_t *msg)
{
    return ReadValue<int32_t>(msg, -1);
}

// jb_mp_s: 0x103EF4C0
uint64_t MSG_ReadInt64(msg_t *msg)
{
    return ReadValue<uint64_t>(msg, 0);
}

// jb_mp_s: 0x103EE980
void MSG_ReadData(msg_t *msg, void *data, int32_t length)
{
    if (!CanRead(msg, length))
    {
        std::memset(data, 0xFF, length);
        return;
    }
    uint8_t *const bytes = static_cast<uint8_t *>(data);
    for (int32_t i = 0; i < length; ++i)
        bytes[i] = GetByte(msg, msg->readcount++);
}

// jb_mp_s: 0x103EF450
char *MSG_ReadString(msg_t *msg, char (&string)[MAX_STRING_CHARS])
{
    return ReadStringOfSize(msg, string, sizeof(string), {.replacePercent = false, .stopAtNewline = false});
}

// jb_mp_s: 0x103EF350
char *MSG_ReadStringLine(msg_t *msg, char (&string)[MAX_STRING_CHARS])
{
    return ReadStringOfSize(msg, string, sizeof(string), {.replacePercent = true, .stopAtNewline = true});
}

// jb_mp_s: 0x103EF3D0
char *MSG_ReadBigString(msg_t *msg, char (&string)[BIG_INFO_STRING])
{
    return ReadStringOfSize(msg, string, sizeof(string), {.replacePercent = true, .stopAtNewline = false});
}

// jb_mp_s: 0x10445E90
void MSG_WriteReliableCommandToBuffer(const char *command, char (&buffer)[MAX_STRING_CHARS])
{
    const size_t length = std::strlen(command);
    if (length >= MAX_STRING_CHARS)
    {
        Com_PrintWarning(PRINT_CHANNEL_SYSTEM,
            "WARNING: Reliable command is too long (%i/%i) and will be truncated: '%s'\n", static_cast<int>(length),
            MAX_STRING_CHARS, command);
    }
    if (length == 0)
        Com_PrintWarning(PRINT_CHANNEL_SYSTEM, "WARNING: Empty reliable command\n");

    size_t i = 0;
    for (; i < length && i < MAX_STRING_CHARS - 1; ++i)
    {
        if (command[i] == '\x92')
            buffer[i] = '\'';
        else
            buffer[i] = command[i] == '%' ? '.' : command[i];
    }
    buffer[i] = '\0';
}

// SUQOS: DEVIATION - the DLL does not know the size of the destination.
// jb_mp_s: 0x103EF730
int32_t MSG_WriteBitsCompress(const uint8_t *from, int32_t fromSize, uint8_t *to, int32_t toSize)
{
    int32_t bit = 0;
    for (int32_t i = 0; i < fromSize; ++i)
    {
        const HuffmanCode code = huffmanCodes[from[i]];
        if (bit + code.length > 8 * toSize)
            return -1;
        for (int32_t k = 0; k < code.length; ++k, ++bit)
        {
            if ((bit & 7) == 0)
                to[bit >> 3] = 0;
            to[bit >> 3] |= ((code.bits >> k) & 1) << (bit & 7);
        }
    }
    return (bit + 7) >> 3;
}

// The size of the original is not sent: the padding of the last byte can give a byte too many, which nothing
// reads because of the EOF in front of it.
// SUQOS: DEVIATION - the DLL does not know the size of the destination, and lets the last code run into whatever
// follows the packet in memory. Here the missing bits are 0.
// jb_mp_s: 0x103EED80
int32_t MSG_ReadBitsCompress(const uint8_t *from, int32_t fromSize, uint8_t *to, int32_t toSize)
{
    const int32_t bitCount = 8 * fromSize;
    int32_t written = 0;
    for (int32_t bit = 0; bit < bitCount;)
    {
        int32_t node = 0;
        do
        {
            const int32_t value = bit < bitCount ? (from[bit >> 3] >> (bit & 7)) & 1 : 0;
            node = huffmanTree[node][value];
            ++bit;
        } while (node > 0);

        if (written >= toSize)
            return -1;
        to[written++] = static_cast<uint8_t>(~node);
    }
    return written;
}

// ---- entities and clients ----

// jb_mp_s: 0x10443F80
void MSG_WriteEntityIndex(msg_t *msg, int32_t index, int32_t indexBits)
{
    const int32_t delta = index - msg->lastEntityRef;
    msg->lastEntityRef = index;

    WriteBit(msg, delta == 1);
    if (delta == 1)
        return;

    if (indexBits == GENTITYNUM_BITS)
    {
        WriteBit(msg, delta >= 16);
        if (delta < 16)
        {
            MSG_WriteBits(msg, delta, 4);
            return;
        }
    }
    MSG_WriteBits(msg, index, indexBits);
}

// jb_mp_s: 0x103F00B0
int32_t MSG_ReadEntityIndex(msg_t *msg, int32_t indexBits)
{
    if (MSG_ReadBit(msg))
        ++msg->lastEntityRef;
    else if (indexBits != GENTITYNUM_BITS || MSG_ReadBit(msg))
        msg->lastEntityRef = MSG_ReadBits(msg, indexBits);
    else
        msg->lastEntityRef += MSG_ReadBits(msg, 4);
    return msg->lastEntityRef;
}

// jb_mp_s: 0x10446070, 0x10445DE0
void MSG_WriteEntity(msg_t *msg, int32_t time, const entityState_t *from, const entityState_t *to, bool force)
{
    if (!to)
    {
        WriteRemoved(msg, from, GENTITYNUM_BITS, false);
        return;
    }
    WriteDeltaStruct(
        msg, time, from, to, force, MSG_GetStateFieldListForEntityType(to->eType).fields, GENTITYNUM_BITS, false);
}

// The type is the first field of every table and is read first, because it chooses the table for the rest.
// jb_mp_s: 0x103F0950
bool MSG_ReadDeltaEntity(msg_t *msg, int32_t time, const entityState_t *from, entityState_t *to, int32_t number)
{
    if (MSG_ReadBit(msg) == 1)
        return true;
    if (!MSG_ReadBit(msg))
    {
        *to = *from;
        return false;
    }

    // -1 when the message is exhausted
    const uint32_t lastChanged = MSG_ReadBits(msg, std::bit_width(ENTITY_LAST_CHANGED_MAX));
    to->number = number;
    ReadDeltaField(msg, time, from, to, entityStateFields[0]);

    const std::span<const NetField> fields = MSG_GetStateFieldListForEntityType(to->eType).fields;
    if (lastChanged > fields.size())
    {
        msg->overflowed = 1;
        return false;
    }

    for (size_t i = 1; i < lastChanged; ++i)
        ReadDeltaField(msg, time, from, to, fields[i]);
    CopyFields(fields.subspan(lastChanged), from, to);
    return false;
}

// jb_mp_s: 0x10445DB0
void MSG_WriteDeltaArchivedEntity(
    msg_t *msg, int32_t time, const archivedEntity_t *from, const archivedEntity_t *to)
{
    WriteDeltaStruct(msg, time, from, to, true, archivedEntityFields, GENTITYNUM_BITS, false);
}

bool MSG_ReadDeltaArchivedEntity(
    msg_t *msg, int32_t time, const archivedEntity_t *from, archivedEntity_t *to, int32_t number)
{
    return ReadDeltaStruct(msg, time, from, to, sizeof(*to), number, archivedEntityFields);
}

// jb_mp_s: 0x10445F30
void MSG_WriteDeltaClient(msg_t *msg, int32_t time, const clientState_t *from, const clientState_t *to, bool force)
{
    const clientState_t zero{};
    if (!from)
        from = &zero;

    if (to)
        WriteDeltaStruct(msg, time, from, to, force, clientStateFields, MSG_ClientNumBits(), true);
    else
        WriteRemoved(msg, from, MSG_ClientNumBits(), true);
}

// jb_mp_s: 0x103F1560
bool MSG_ReadDeltaClient(msg_t *msg, int32_t time, const clientState_t *from, clientState_t *to, int32_t number)
{
    const clientState_t zero{};
    return ReadDeltaStruct(msg, time, from ? from : &zero, to, sizeof(*to), number, clientStateFields);
}

// ---- the player ----

// jb_mp_s: 0x10444FA0
void MSG_WriteDeltaPlayerstate(
    const SnapshotInfo_t &info, msg_t *msg, int32_t time, const playerState_t *from, const playerState_t *to)
{
    static const playerState_t zero{};
    if (!from)
        from = &zero;

    // The client predicts its origin. If it said what it had for this command and is right, it can fill in the
    // predicted fields itself.
    bool sendPredictedFields = true;
    if (!info.archived && info.clientArchive && info.predictedOriginServerTime == to->commandTime)
    {
        const float x = to->origin[0] - info.predictedOrigin[0];
        const float y = to->origin[1] - info.predictedOrigin[1];
        const float z = to->origin[2] - info.predictedOrigin[2];
        sendPredictedFields = !(x * x + y * y + z * z <= 0.01f);
    }
    WriteBit(msg, sendPredictedFields);

    const std::span<const NetField> fields = playerStateFields;
    size_t lastChanged = 0;
    for (size_t i = 0; i < fields.size(); ++i)
    {
        if (ShouldSendPlayerField(fields[i], info, from, to, sendPredictedFields))
            lastChanged = i + 1;
    }
    MSG_WriteBits(msg, static_cast<uint32_t>(lastChanged), std::bit_width(static_cast<uint32_t>(fields.size())));

    for (const NetField &field : fields.first(lastChanged))
    {
        if (field.changeHints == NETF_HINT_ALWAYS
            || ShouldSendPlayerField(field, info, from, to, sendPredictedFields))
        {
            const bool noXor = !info.archived && field.changeHints == NETF_HINT_PREDICTED;
            WriteDeltaField(msg, time, from, to, field, noXor);
        }
        else
        {
            MSG_WriteBit0(msg);
        }
    }

    WriteDeltaStats(msg, from, to);

    const bool ammoChanged = std::memcmp(from->ammo, to->ammo, AMMO_SENT * sizeof(to->ammo[0])) != 0;
    WriteBit(msg, ammoChanged);
    if (ammoChanged)
        WriteChangedShorts(msg, from->ammo, to->ammo, AMMO_SENT);
    WriteChangedShorts(msg, from->ammoclip, to->ammoclip, MAX_WEAPONS);
    WriteChangedShorts(msg, from->ammoshown, to->ammoshown, MAX_WEAPONS);

    const bool objectivesChanged = std::memcmp(from->objective, to->objective, sizeof(to->objective)) != 0;
    WriteBit(msg, objectivesChanged);
    if (objectivesChanged)
    {
        for (int32_t i = 0; i < MAX_OBJECTIVES; ++i)
        {
            MSG_WriteBits(msg, to->objective[i].state, 3);
            WriteDeltaObjective(msg, time, &from->objective[i], &to->objective[i]);
        }
    }

    const bool hudChanged = std::memcmp(&from->hud, &to->hud, sizeof(to->hud)) != 0;
    WriteBit(msg, hudChanged);
    if (hudChanged)
    {
        WriteDeltaHudElems(msg, time, from->hud.archival, to->hud.archival);
        WriteDeltaHudElems(msg, time, from->hud.current, to->hud.current);
    }
}

// jb_mp_s: 0x103F0DF0
bool MSG_ReadDeltaPlayerstate(msg_t *msg, int32_t time, const playerState_t *from, playerState_t *to,
    bool predictedFieldsIgnoreXor, PredictedStateLookup lookup, void *lookupContext)
{
    static const playerState_t zero{};
    if (!from)
        from = &zero;
    *to = *from;

    const bool predictedFieldsSent = MSG_ReadBit(msg) > 0;
    const std::span<const NetField> fields = playerStateFields;
    size_t lastChanged = static_cast<uint32_t>(MSG_ReadBits(msg, std::bit_width(static_cast<uint32_t>(fields.size()))));
    if (lastChanged > fields.size())
    {
        // SUQOS: DEVIATION - the DLL reads fields from behind the table, or none if the message is exhausted.
        msg->overflowed = 1;
        lastChanged = 0;
    }

    for (const NetField &field : fields.first(lastChanged))
    {
        const bool noXor =
            predictedFieldsIgnoreXor && predictedFieldsSent && field.changeHints == NETF_HINT_PREDICTED;
        ReadDeltaField(msg, time, from, to, field, noXor);
    }
    CopyFields(fields.subspan(lastChanged), from, to);

    bool predictionFound = true;
    if (!predictedFieldsSent)
    {
        if (const ClientPredictedState_t *const predicted = lookup ? lookup(lookupContext, to->commandTime) : nullptr)
        {
            std::memcpy(to->origin, predicted->origin, sizeof(to->origin));
            std::memcpy(to->velocity, predicted->velocity, sizeof(to->velocity));
            to->bobCycle = predicted->bobCycle;
            to->movementDir = predicted->movementDir;
        }
        else
        {
            Com_PrintWarning(
                PRINT_CHANNEL_SYSTEM, "Unable to find the origin we sent, delta is not going to work");
            std::memcpy(to->origin, from->origin, sizeof(to->origin));
            std::memcpy(to->velocity, from->velocity, sizeof(to->velocity));
            to->bobCycle = from->bobCycle;
            to->movementDir = from->movementDir;
            predictionFound = false;
        }
    }

    ReadDeltaStats(msg, to);

    if (MSG_ReadBit(msg))
        ReadChangedShorts(msg, to->ammo, AMMO_SENT);
    ReadChangedShorts(msg, to->ammoclip, MAX_WEAPONS);
    ReadChangedShorts(msg, to->ammoshown, MAX_WEAPONS);

    if (MSG_ReadBit(msg))
    {
        for (int32_t i = 0; i < MAX_OBJECTIVES; ++i)
        {
            to->objective[i].state = static_cast<objectiveState_t>(MSG_ReadBits(msg, 3));
            ReadDeltaObjective(msg, time, &from->objective[i], &to->objective[i]);
        }
    }

    if (MSG_ReadBit(msg))
    {
        ReadDeltaHudElems(msg, time, from->hud.archival, to->hud.archival);
        ReadDeltaHudElems(msg, time, from->hud.current, to->hud.current);
    }
    return predictionFound;
}

// ---- user commands ----

// jb_mp_s: 0x1026E380
int32_t Com_HashKey(const char *string, int32_t maxLength)
{
    int32_t hash = 0;
    for (int32_t i = 0; i < maxLength && string[i] != '\0'; ++i)
        hash += string[i] * (i + 119);
    return hash ^ ((hash ^ (hash >> 10)) >> 10);
}

// SV_UserMove (0x102F0C90), CL_WritePacket (0x102FD030)
int32_t MSG_GetUsercmdKey(int32_t checksumFeed, int32_t messageAcknowledge, const char *lastServerCommand)
{
    return checksumFeed ^ messageAcknowledge ^ Com_HashKey(lastServerCommand, 32);
}

// jb_mp_s: 0x103EE890
void MSG_SetDefaultUserCmd(const playerState_t *ps, usercmd_t *cmd)
{
    *cmd = {};
    cmd->weapon = static_cast<uint8_t>(ps->weapon);
    cmd->offHandIndex = static_cast<uint8_t>(ps->offHandIndex);
    for (int32_t i = 0; i < 2; ++i)
        cmd->angles[i] = AngleToShort(static_cast<double>(ps->viewangles[i]) - ps->delta_angles[i]);

    if ((ps->otherFlags & 4) == 0)
        return;

    if ((ps->eFlags & EF_PRONE) != 0)
        cmd->buttons |= BUTTON_PRONE;
    else if ((ps->eFlags & EF_CROUCHING) != 0)
        cmd->buttons |= BUTTON_CROUCH;
    if ((ps->pm_flags & PMF_WALKING) != 0)
        cmd->buttons |= BUTTON_WALK;
    if (ps->fWeaponPosFrac != 0.0f)
        cmd->buttons |= BUTTON_ADS;
    if ((ps->pm_flags & PMF_SPRINTING) != 0)
        cmd->buttons |= BUTTON_SPRINT;
    cmd->playerType = static_cast<uint8_t>(ps->curPlayerType);
    cmd->phoneMode = static_cast<uint8_t>(ps->phoneMode);
}

// A bit equal to the key's lowest bit says "nothing changed", a second one says "only the short form".
// jb_mp_s: 0x103EF7D0
void MSG_WriteDeltaUsercmdKey(msg_t *msg, int32_t key, const usercmd_t *from, const usercmd_t *to)
{
    const uint32_t timeDelta = static_cast<uint32_t>(to->serverTime) - from->serverTime;
    if (timeDelta < 256)
    {
        MSG_WriteBit1(msg);
        MSG_WriteByte(msg, timeDelta);
    }
    else
    {
        MSG_WriteBit0(msg);
        MSG_WriteLong(msg, to->serverTime);
    }

    const uint32_t changedButtons = from->buttons ^ to->buttons;
    const bool shortForm = (changedButtons & ~BUTTON_ATTACK) == 0 && from->weapon == to->weapon
        && from->offHandIndex == to->offHandIndex && from->angles[2] == to->angles[2]
        && from->meleeChargeYaw == to->meleeChargeYaw && from->meleeChargeDist == to->meleeChargeDist;

    // A change of playerType alone is not noticed. The DLL has it so.
    if (shortForm && from->angles[0] == to->angles[0] && from->angles[1] == to->angles[1]
        && (changedButtons & BUTTON_ATTACK) == 0 && EncodeMove(*from) == EncodeMove(*to))
    {
        MSG_WriteBits(msg, key, 1);
        return;
    }

    MSG_WriteBits(msg, key ^ 1, 1);
    if (shortForm)
    {
        MSG_WriteBits(msg, key, 1);
        key ^= to->serverTime;
        MSG_WriteBits(msg, to->buttons ^ key, 1);
        WriteUsercmdView(msg, key, from, to);
        return;
    }

    MSG_WriteBits(msg, key ^ 1, 1);
    MSG_WriteBits(msg, to->buttons ^ key, 1);
    WriteUsercmdView(msg, key, from, to);

    key ^= to->serverTime;
    WriteDeltaKeyShort(msg, key, from->angles[2], to->angles[2]);
    WriteDeltaKey(msg, key, from->buttons >> 1, to->buttons >> 1, 30);
    WriteDeltaKey(msg, key, from->weapon, to->weapon, 8);
    WriteDeltaKey(msg, key, from->offHandIndex, to->offHandIndex, 8);
    if ((to->buttons & BUTTON_MELEE) != 0)
    {
        WriteDeltaKeyShort(msg, key, AngleToShort(from->meleeChargeYaw), AngleToShort(to->meleeChargeYaw));
        WriteDeltaKey(msg, key, from->meleeChargeDist, to->meleeChargeDist, 8);
    }
}

// The DLL also checks weapon and offHandIndex, but 8 bits cannot be out of range.
// jb_mp_s: 0x103F0170
void MSG_ReadDeltaUsercmdKey(msg_t *msg, int32_t key, const usercmd_t *from, usercmd_t *to)
{
    *to = *from;
    to->serverTime = MSG_ReadBit(msg) ? from->serverTime + MSG_ReadByte(msg) : MSG_ReadLong(msg);

    if (MSG_ReadBits(msg, 1) == (key & 1))
        return;

    const bool shortForm = MSG_ReadBits(msg, 1) == (key & 1);
    if (shortForm)
        key ^= to->serverTime;

    const uint32_t attack = MSG_ReadBits(msg, 1) ^ (key & 1);
    to->buttons = (to->buttons & ~BUTTON_ATTACK) | attack;
    ReadUsercmdView(msg, key, from, to);
    if (shortForm)
        return;

    key ^= to->serverTime;
    to->angles[2] = ReadDeltaKeyShort(msg, key, from->angles[2]);
    to->buttons = (to->buttons & BUTTON_ATTACK) | ReadDeltaKey(msg, key, from->buttons >> 1, 30) << 1;
    to->weapon = static_cast<uint8_t>(ReadDeltaKey(msg, key, from->weapon, 8));
    to->offHandIndex = static_cast<uint8_t>(ReadDeltaKey(msg, key, from->offHandIndex, 8));
    if ((to->buttons & BUTTON_MELEE) != 0)
    {
        int32_t yaw = AngleToShort(from->meleeChargeYaw);
        if (MSG_ReadBit(msg))
            yaw = MSG_ReadShort(msg) ^ static_cast<int16_t>(key);
        to->meleeChargeYaw = static_cast<float>(yaw * SHORT_TO_ANGLE);
        to->meleeChargeDist = static_cast<uint8_t>(ReadDeltaKey(msg, key, from->meleeChargeDist, 8));
    }

    if (to->buttons >= 0x80000000)
    {
        Com_PrintWarning(PRINT_CHANNEL_SYSTEM, "client sent an invalid buttons value %i\n",
            static_cast<int>(to->buttons));
        to->buttons = from->buttons;
    }
}

} // namespace qos
