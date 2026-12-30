// Small entities, and the turrets, which no stock multiplayer map has.

#include "g_local.h"

#include "bgame/bg_math.h"
#include "database/zone/zone_registry.h"
#include "universal/snap_float.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

void SP_info_null(gentity_t *ent)
{
    G_FreeEntity(ent);
}

void SP_info_notnull(gentity_t *ent)
{
    G_SetOrigin(ent, ent->r.currentOrigin);
}

// One of the map's primary lights, which scripts can move and change. jb_mp_s: 0x1017D240
void SP_light(gentity_t *ent)
{
    int32_t number = 0;
    const bool isPrimary = G_SpawnInt("pl#", "0", &number);
    const ComWorld *const world = isPrimary && cm ? DB_FindXAsset<ComWorld>(ASSET_TYPE_COMWORLD, cm->name) : nullptr;
    if (!world || number <= 0 || (uint32_t)number >= (uint32_t)world->primaryLightCount)
    {
        G_FreeEntity(ent);
        return;
    }
    const ComPrimaryLight &light = world->lights[number];
    ent->s.index = number;

    // The brightest channel is the intensity.
    const float intensity = std::fmax(std::fmax(light.color[0], light.color[1]), light.color[2]);
    int32_t (&data)[11] = ent->s.lerp.u.anonymous.data;
    uint8_t color[4];
    for (int32_t i = 0; i < 3; ++i)
    {
        const float channel = intensity != 0.0f ? light.color[i] * (1.0f / intensity) : 1.0f;
        color[i] = (uint8_t)std::clamp(SnapFloatToInt(channel * 255.0f), 0, 255);
    }
    color[3] = (uint8_t)light.exponent;
    memcpy(&data[0], color, sizeof(color));
    memcpy(&data[1], &intensity, sizeof(intensity));
    memcpy(&data[2], &light.radius, sizeof(light.radius));
    memcpy(&data[3], &light.cosHalfFovOuter, sizeof(light.cosHalfFovOuter));
    memcpy(&data[4], &light.cosHalfFovInner, sizeof(light.cosHalfFovInner));

    const float dir[3] = { -light.dir[0], -light.dir[1], -light.dir[2] };
    float angles[3];
    vectoangles(dir, angles);
    G_SetAngle(ent, angles);
    G_SetOrigin(ent, light.origin);
    for (int32_t i = 0; i < 3; ++i)
    {
        ent->r.mins[i] = -light.radius;
        ent->r.maxs[i] = light.radius;
    }
    ent->s.eType = ET_PRIMARY_LIGHT;
    ent->handler = ENT_HANDLER_PRIMARY_LIGHT;
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x1017D010
void TeleportPlayer(gentity_t *player, const float *origin, const float *angles)
{
    playerState_t &ps = player->client->ps;
    const bool wasLinked = player->r.linked;
    SV_UnlinkEntity(player);
    Vec3Copy(origin, ps.origin);
    ps.origin[2] += 1.0f;
    ps.eFlags ^= EF_TELEPORT_BIT;
    SetClientViewAngle(player, angles);
    if (!player->tagInfo)
        player->r.currentAngles[0] = 0.0f;
    gi.playerStateToEntityState(&ps, &player->s, true, true);
    Vec3Copy(ps.origin, player->r.currentOrigin);
    if (wasLinked)
        SV_LinkEntity(player);
}

// ---- turrets ----

void G_InitTurrets()
{
}

// jb_mp_s: 0x1017ECE0
void SP_turret(gentity_t *ent)
{
    const char *weaponInfo;
    if (!G_SpawnString("weaponinfo", "", &weaponInfo))
        G_Error("\x15" "no weaponinfo specified for turret");
    G_SpawnTurret(ent, weaponInfo);
}

// jb_mp_s: 0x1017E710
void G_SpawnTurret(gentity_t *ent, const char *weaponInfo)
{
    ent->s.weapon = gi.getWeaponIndexForName(weaponInfo, level.initializing != 0);
    if (!ent->s.weapon)
        G_Error("\x15" "bad weaponinfo '%s' specified for turret", weaponInfo);
    if (gi.getWeaponDef(ent->s.weapon)->weapClass != WEAPCLASS_TURRET)
        Scr_Error(va("G_SpawnTurret: weapon '%s' isn't a turret. This usually indicates that the weapon failed to load.",
            weaponInfo));
    ent->s.eType = ET_MG42;
    ent->handler = ENT_HANDLER_TURRET;
    ent->r.contents = CONTENTS_SOLID;
    SV_LinkEntity(ent);
}

void G_FreeTurret(gentity_t *ent)
{
    delete ent->pTurretInfo;
    ent->pTurretInfo = nullptr;
}

void G_ClientStopUsingTurret(gentity_t *ent)
{
    if (!ent)
        return;
    ent->active = 0;
    ent->r.ownerNum = ENTITYNUM_NONE;
    if (ent->pTurretInfo)
        ent->pTurretInfo->flags &= ~1u;
}

void turret_think_init(gentity_t *ent)
{
    ent->nextthink = level.time + 50;
}

void turret_think(gentity_t *)
{
}

void turret_think_client(gentity_t *)
{
}

void turret_use(gentity_t *, gentity_t *, gentity_t *)
{
}

void turret_controller(const gentity_t *, uint32_t *)
{
}

bool G_IsTurretUsable(const gentity_t *ent, const gentity_t *)
{
    return ent && !ent->active && ent->pTurretInfo;
}

} // namespace qos
