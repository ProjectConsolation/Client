#pragma once

// What a brush, triangle or material is made of. The values are those of the DLL's table at 0x10558310.

#include <cstdint>

namespace qos
{

enum SurfaceContents : uint32_t
{
    CONTENTS_NONE = 0,
    CONTENTS_SOLID = 0x1,
    CONTENTS_FOLIAGE = 0x2,
    CONTENTS_NONCOLLIDING = 0x4,
    CONTENTS_GLASS = 0x10,
    CONTENTS_WATER = 0x20,
    CONTENTS_CANSHOOTCLIP = 0x40,
    CONTENTS_MISSILECLIP = 0x80,
    CONTENTS_VEHICLECLIP = 0x200,
    CONTENTS_ITEMCLIP = 0x400,
    CONTENTS_SKY = 0x800,
    CONTENTS_AI_NOSIGHT = 0x1000,
    CONTENTS_CLIPSHOT = 0x2000,
    CONTENTS_PLAYERCLIP = 0x10000,
    CONTENTS_MONSTERCLIP = 0x20000,
    CONTENTS_MANTLE = 0x1000000, // ladders and things to climb
    CONTENTS_BODY = 0x2000000,   // a living player; not in the table, used by SV_LinkEntity
    CONTENTS_DETAIL = 0x8000000,
    CONTENTS_STRUCTURAL = 0x10000000, // the traces that look for cover hit only this
    CONTENTS_TRANSLUCENT = 0x20000000, // not in the table; on materials that can be seen through and on clips
    CONTENTS_DARKNESS = 0x80000000,
};

enum SurfaceFlags : uint32_t
{
    SURF_NONE = 0,
    SURF_NODAMAGE = 0x1,
    SURF_SLICK = 0x2,
    SURF_SKY = 0x4,
    SURF_LADDER = 0x8,
    SURF_NOIMPACT = 0x10,
    SURF_NOMARKS = 0x20,
    SURF_NODRAW = 0x80,
    SURF_NOLIGHTMAP = 0x400,
    SURF_NOSTEPS = 0x2000,
    SURF_NONSOLID = 0x4000,
    SURF_ALPHASHADOW = 0x10000,
    SURF_NODLIGHT = 0x20000,
    SURF_NOCASTSHADOW = 0x40000,
    SURF_TYPE_MASK = 0x1F00000,
    SURF_MANTLE = 0x2000000,
    SURF_PLAYERCOVER = 0x8000000,
    SURF_DARKNESS = 0x10000000,
    SURF_MASSIVE = 0x20000000,
    SURF_PORTAL = 0x80000000,
};

constexpr int32_t SURF_TYPE_SHIFT = 20;

enum SurfaceType : int32_t
{
    SURF_TYPE_DEFAULT,
    SURF_TYPE_BARK,
    SURF_TYPE_BRICK,
    SURF_TYPE_CARPET,
    SURF_TYPE_CLOTH,
    SURF_TYPE_CONCRETE,
    SURF_TYPE_DIRT,
    SURF_TYPE_FLESH,
    SURF_TYPE_FOLIAGE,
    SURF_TYPE_GLASS,
    SURF_TYPE_GRASS,
    SURF_TYPE_GRAVEL,
    SURF_TYPE_ICE,
    SURF_TYPE_METAL,
    SURF_TYPE_MUD,
    SURF_TYPE_PAPER,
    SURF_TYPE_PLASTER,
    SURF_TYPE_ROCK,
    SURF_TYPE_SAND,
    SURF_TYPE_SNOW,
    SURF_TYPE_WATER,
    SURF_TYPE_WOOD,
    SURF_TYPE_ASPHALT,
    SURF_TYPE_CERAMIC,
    SURF_TYPE_PLASTIC,
    SURF_TYPE_RUBBER,
    SURF_TYPE_CUSHION,
    SURF_TYPE_FRUIT,
    SURF_TYPE_PAINTEDMETAL,
    SURF_TYPE_METALGRATE,
    SURF_TYPE_COUNT,
};

// The masks of the game's traces that have a plain meaning. docs/COLLISION.md lists the others with their users.
enum TraceMask : uint32_t
{
    MASK_PLAYERSOLID = 0x2810011,
    MASK_DEADSOLID = 0x810011, // the same without other players
    MASK_SHOT = 0x2806831,
    MASK_COVER = CONTENTS_STRUCTURAL,
    MASK_MANTLE = CONTENTS_MANTLE,
};

struct infoParm_t
{
    const char *name;
    int32_t clearSolid;
    uint32_t surfaceFlags;
    uint32_t contents;
    uint32_t toolFlags;
};

constexpr int32_t INFOPARM_COUNT = 60;
extern const infoParm_t infoParms[INFOPARM_COUNT]; // the first SURF_TYPE_COUNT - 1 are the surface types from 1

constexpr int32_t SURF_TYPEINDEX(uint32_t surfaceFlags)
{
    return (int32_t)((surfaceFlags & SURF_TYPE_MASK) >> SURF_TYPE_SHIFT);
}

const char *Com_SurfaceTypeToName(int32_t type);
int32_t Com_SurfaceTypeFromName(const char *name); // -1: no such type

} // namespace qos
