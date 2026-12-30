#include "dynentity.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace qos
{

constexpr int32_t MAX_FOUND_DYNENTS = 4096;
constexpr int32_t SERVER_HIT_CONTENTS = 0x802011;

// jb_mp_s: 0x102EC780
void DynEntSv_InitEntities()
{
    if (!cm)
        return;
    for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
    {
        const DynEntityDrawType drawType = (DynEntityDrawType)type;
        const DynEntityCollType collType = (DynEntityCollType)(DYNENT_COLL_SERVER_MODEL + type);
        DynEnt_ClearCollWorld(collType);
        for (uint32_t id = 0; id < cm->dynEntCount[collType]; ++id)
        {
            const DynEntityDef *def = DynEnt_GetEntityDef(id, drawType);
            DynEntityServer *server = DynEnt_GetServerEntity(id, drawType);
            DynEntityColl *coll = DynEnt_GetEntityColl(collType, id);
            server->pose = def->pose;
            server->flags = DYNENT_SV_ACTIVE;
            server->health = def->health;
            coll->sector = 0;
            coll->nextEntInSector = 0;
            const float radius = DynEnt_GetRadius(def);
            float mins[3];
            float maxs[3];
            for (int32_t i = 0; i < 3; ++i)
            {
                mins[i] = server->pose.origin[i] - radius;
                maxs[i] = server->pose.origin[i] + radius;
            }
            DynEnt_LinkEntity(collType, id, mins, maxs);
        }
    }
}

// Their place is known only to the clients from here on. In jb_mp_s: 0x10457BE0
void DynEntSv_StartPhysics(const char *targetname)
{
    if (!cm)
        return;
    const uint32_t hash = DynEnt_HashName(targetname);
    for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
    {
        const DynEntityDrawType drawType = (DynEntityDrawType)type;
        const DynEntityCollType collType = (DynEntityCollType)(DYNENT_COLL_SERVER_MODEL + type);
        for (uint32_t id = 0; id < cm->dynEntCount[collType]; ++id)
        {
            const DynEntityDef *def = DynEnt_GetEntityDef(id, drawType);
            if (def->targetnameHash != hash || def->type != DYNENT_TYPE_SOLID)
                continue;
            DynEntityServer *server = DynEnt_GetServerEntity(id, drawType);
            server->flags &= ~DYNENT_SV_ACTIVE;
            server->health = 0;
            DynEnt_UnlinkEntity(collType, id);
        }
    }
}

static DynEntityDrawType damage_draw_type(uint16_t damageDynEnt) { return damageDynEnt & DYNENT_ID_BRUSH ? DYNENT_DRAW_BRUSH : DYNENT_DRAW_MODEL; }

// jb_mp_s: 0x102EDC30. The entity type is not looked at: on the server everything can break.
static void damage_entity(uint32_t id, DynEntityDrawType drawType, const float *hitPos, const float *hitDir, int32_t damage)
{
    DynEntityServer *server = DynEnt_GetServerEntity(id, drawType);
    server->health -= damage;
    if (server->health > 0)
        return;
    server->flags &= ~DYNENT_SV_ACTIVE;
    DynEnt_UnlinkEntity((DynEntityCollType)(DYNENT_COLL_SERVER_MODEL + drawType), id);
    if (dynEntHooks.sendServerCommand)
    {
        char text[256];
        snprintf(text, sizeof(text), "%c %d %d %1.2f %1.2f %1.2f %1.2f %1.2f %1.2f", 'j', (int)id, (int)drawType, hitPos[0], hitPos[1], hitPos[2],
                 hitDir[0], hitDir[1], hitDir[2]);
        dynEntHooks.sendServerCommand(text);
    }
    // And the ones that go with it.
    const DynEntityDef *def = DynEnt_GetEntityDef(id, drawType);
    if (!(def->flags & DYNENT_DEF_CHAIN_DESTROY))
        return;
    while (def->damageDynEnt != DYNENT_NONE)
    {
        const DynEntityDrawType nextType = damage_draw_type(def->damageDynEnt);
        const uint32_t next = def->damageDynEnt & (uint16_t)~DYNENT_ID_BRUSH;
        const DynEntityServer *nextServer = DynEnt_GetServerEntity(next, nextType);
        if (!(nextServer->flags & DYNENT_SV_ACTIVE))
            return;
        damage_entity(next, nextType, hitPos, hitDir, nextServer->health);
        def = DynEnt_GetEntityDef(next, nextType);
    }
}

// jb_mp_s: 0x102EDD70
void DynEntSv_Damage(uint32_t id, DynEntityDrawType drawType, const float *hitPos, const float *hitDir, int32_t damage, bool explosion)
{
    if (!cm || id >= cm->dynEntCount[DYNENT_COLL_SERVER_MODEL + drawType])
        return;
    const DynEntityDef *def = DynEnt_GetEntityDef(id, drawType);
    if ((explosion && (def->flags & DYNENT_DEF_NO_EXPLOSION)) || (def->flags & DYNENT_DEF_NO_DAMAGE))
        return;
    if (!(def->flags & DYNENT_DEF_CHAIN_DESTROY))
    {
        while (def->damageDynEnt != DYNENT_NONE)
        {
            const DynEntityDrawType nextType = damage_draw_type(def->damageDynEnt);
            const uint32_t next = def->damageDynEnt & (uint16_t)~DYNENT_ID_BRUSH;
            if (!(DynEnt_GetServerEntity(next, nextType)->flags & DYNENT_SV_ACTIVE))
                break;
            id = next;
            drawType = nextType;
            def = DynEnt_GetEntityDef(id, drawType);
        }
    }
    damage_entity(id, drawType, hitPos, hitDir, damage);
}

// jb_mp_s: 0x102E31C0 and inlined in 0x102EDE70
static bool in_cone(const phys_vec3 &fromOrigin, const float *coneDirection, float coneAngleCos)
{
    if (!coneDirection || coneAngleCos == -1.0f)
        return true;
    const float length = phys_abs(fromOrigin);
    return length < 0.00001f || phys_dot(phys_vec3(coneDirection), fromOrigin) / length > coneAngleCos;
}

// jb_mp_s: 0x102EDE70
void DynEntSv_RadiusDamage(const float *origin, float radius, float innerDamage, float outerDamage, const float *coneDirection, float coneAngleCos)
{
    static uint16_t s_list[MAX_FOUND_DYNENTS];
    radius *= physDvars.damageRadiusScale;
    if (!cm || radius == 0.0f)
        return;
    const phys_vec3 center(origin);
    const float reach = radius * 1.414213538169861f;
    const phys_vec3 mins = center - phys_vec3(reach, reach, reach);
    const phys_vec3 maxs = center + phys_vec3(reach, reach, reach);
    for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
    {
        const DynEntityDrawType drawType = (DynEntityDrawType)type;
        const int32_t count = DynEntSv_AreaEntities(drawType, &mins.x, &maxs.x, SERVER_HIT_CONTENTS, s_list, MAX_FOUND_DYNENTS);
        for (int32_t i = 0; i < count; ++i)
        {
            const DynEntityServer *server = DynEnt_GetServerEntity(s_list[i], drawType);
            // As in the DLL, one that another one of this loop has already broken is broken again.
            const float distanceSq = DynEnt_GetDistanceSq(DynEnt_GetEntityDef(s_list[i], drawType), server->pose.origin, origin, false);
            const phys_vec3 delta = phys_vec3(server->pose.origin) - center;
            if (distanceSq >= radius * radius || !in_cone(delta, coneDirection, coneAngleCos))
                continue;
            const int32_t damage = (int32_t)((1.0f - std::sqrt(distanceSq) / radius) * (innerDamage - outerDamage) + outerDamage);
            const float length = phys_abs(delta);
            const phys_vec3 dir = length > 0.0f ? delta * (1.0f / length) : delta;
            DynEntSv_Damage(s_list[i], drawType, server->pose.origin, &dir.x, damage, true);
        }
    }
}

} // namespace qos
