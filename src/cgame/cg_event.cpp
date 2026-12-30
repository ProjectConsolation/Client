// The events of entities: sounds, effects and what they do to the view. cgame/cg_event.cpp of the original.

#include "cg_local.h"
#include "cg_math.h"
#include "cg_text.h"


#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

// jb_mp_s: 0x10556758
static const char *const eventnames[] = {
#define CG_EVENT_NAME(name) #name,
// The events in the order of entity_event_t.
CG_EVENT_NAME(EV_NONE)
CG_EVENT_NAME(EV_FOLIAGE_SOUND)
CG_EVENT_NAME(EV_STOP_WEAPON_SOUND)
CG_EVENT_NAME(EV_SOUND_ALIAS)
CG_EVENT_NAME(EV_SOUND_ALIAS_AS_MASTER)
CG_EVENT_NAME(EV_STANCE_FORCE_STAND)
CG_EVENT_NAME(EV_STANCE_FORCE_CROUCH)
CG_EVENT_NAME(EV_STANCE_FORCE_PRONE)
CG_EVENT_NAME(EV_ITEM_PICKUP)
CG_EVENT_NAME(EV_AMMO_PICKUP)
CG_EVENT_NAME(EV_NOAMMO)
CG_EVENT_NAME(EV_NOAMMO_GRENADE)
CG_EVENT_NAME(EV_EMPTYCLIP)
CG_EVENT_NAME(EV_EMPTY_OFFHAND)
CG_EVENT_NAME(EV_RESET_ADS)
CG_EVENT_NAME(EV_RELOAD)
CG_EVENT_NAME(EV_RELOAD_FROM_EMPTY)
CG_EVENT_NAME(EV_RELOAD_START)
CG_EVENT_NAME(EV_RELOAD_END)
CG_EVENT_NAME(EV_RELOAD_START_NOTIFY)
CG_EVENT_NAME(EV_RELOAD_ADDAMMO)
CG_EVENT_NAME(EV_RAISE_WEAPON)
CG_EVENT_NAME(EV_FIRST_RAISE_WEAPON)
CG_EVENT_NAME(EV_PUTAWAY_WEAPON)
CG_EVENT_NAME(EV_WEAPON_ALT)
CG_EVENT_NAME(EV_WEAPON_SILENCER_ON)
CG_EVENT_NAME(EV_WEAPON_SILENCER_OFF)
CG_EVENT_NAME(EV_PULLBACK_WEAPON)
CG_EVENT_NAME(EV_FIRE_WEAPON)
CG_EVENT_NAME(EV_FIRE_WEAPON_LASTSHOT)
CG_EVENT_NAME(EV_RECHAMBER_WEAPON)
CG_EVENT_NAME(EV_EJECT_BRASS)
CG_EVENT_NAME(EV_DOOR_BASH)
CG_EVENT_NAME(EV_MELEE_SWIPE)
CG_EVENT_NAME(EV_FIRE_MELEE)
CG_EVENT_NAME(EV_PREP_OFFHAND)
CG_EVENT_NAME(EV_USE_OFFHAND)
CG_EVENT_NAME(EV_SWITCH_OFFHAND)
CG_EVENT_NAME(EV_MELEE_HIT)
CG_EVENT_NAME(EV_MELEE_MISS)
CG_EVENT_NAME(EV_MELEE_BLOOD)
CG_EVENT_NAME(EV_FIRE_WEAPON_MG42)
CG_EVENT_NAME(EV_FIRE_QUADBARREL_1)
CG_EVENT_NAME(EV_FIRE_QUADBARREL_2)
CG_EVENT_NAME(EV_BULLET_HIT)
CG_EVENT_NAME(EV_BULLET_HIT_CLIENT_SMALL)
CG_EVENT_NAME(EV_BULLET_HIT_CLIENT_LARGE)
CG_EVENT_NAME(EV_BULLET_HIT_CORPSE)
CG_EVENT_NAME(EV_DESTRUCTIBLE_HIT)
CG_EVENT_NAME(EV_GRENADE_BOUNCE)
CG_EVENT_NAME(EV_GRENADE_EXPLODE)
CG_EVENT_NAME(EV_ROCKET_EXPLODE)
CG_EVENT_NAME(EV_ROCKET_EXPLODE_NOMARKS)
CG_EVENT_NAME(EV_FLASHBANG_EXPLODE)
CG_EVENT_NAME(EV_CUSTOM_EXPLODE)
CG_EVENT_NAME(EV_CUSTOM_EXPLODE_NOMARKS)
CG_EVENT_NAME(EV_CHANGE_TO_DUD)
CG_EVENT_NAME(EV_DUD_EXPLODE)
CG_EVENT_NAME(EV_DUD_IMPACT)
CG_EVENT_NAME(EV_BULLET)
CG_EVENT_NAME(EV_PLAY_FX)
CG_EVENT_NAME(EV_PLAY_FX_ON_TAG)
CG_EVENT_NAME(EV_ATTACH_LIGHT_TO_TAG)
CG_EVENT_NAME(EV_DETACH_LIGHT)
CG_EVENT_NAME(EV_PHYS_EXPLOSION_SPHERE)
CG_EVENT_NAME(EV_PHYS_EXPLOSION_CYLINDER)
CG_EVENT_NAME(EV_PHYS_EXPLOSION_JOLT)
CG_EVENT_NAME(EV_PHYS_JITTER)
CG_EVENT_NAME(EV_EARTHQUAKE)
CG_EVENT_NAME(EV_GRENADE_SUICIDE)
CG_EVENT_NAME(EV_GRENADE_BLINK_WHILE_HOLDING)
CG_EVENT_NAME(EV_DETONATE)
CG_EVENT_NAME(EV_NIGHTVISION_WEAR)
CG_EVENT_NAME(EV_NIGHTVISION_REMOVE)
CG_EVENT_NAME(EV_OBITUARY)
CG_EVENT_NAME(EV_FOOTSTEP_SPRINT)
CG_EVENT_NAME(EV_FOOTSTEP_RUN)
CG_EVENT_NAME(EV_FOOTSTEP_WALK)
CG_EVENT_NAME(EV_FOOTSTEP_PRONE)
CG_EVENT_NAME(EV_FOOTSTEP_LADDER)
CG_EVENT_NAME(EV_JUMP)
CG_EVENT_NAME(EV_LANDING_DEFAULT)
CG_EVENT_NAME(EV_LANDING_BARK)
CG_EVENT_NAME(EV_LANDING_BRICK)
CG_EVENT_NAME(EV_LANDING_CARPET)
CG_EVENT_NAME(EV_LANDING_CLOTH)
CG_EVENT_NAME(EV_LANDING_CONCRETE)
CG_EVENT_NAME(EV_LANDING_DIRT)
CG_EVENT_NAME(EV_LANDING_FLESH)
CG_EVENT_NAME(EV_LANDING_FOLIAGE)
CG_EVENT_NAME(EV_LANDING_GLASS)
CG_EVENT_NAME(EV_LANDING_GRASS)
CG_EVENT_NAME(EV_LANDING_GRAVEL)
CG_EVENT_NAME(EV_LANDING_ICE)
CG_EVENT_NAME(EV_LANDING_METAL)
CG_EVENT_NAME(EV_LANDING_MUD)
CG_EVENT_NAME(EV_LANDING_PAPER)
CG_EVENT_NAME(EV_LANDING_PLASTER)
CG_EVENT_NAME(EV_LANDING_ROCK)
CG_EVENT_NAME(EV_LANDING_SAND)
CG_EVENT_NAME(EV_LANDING_SNOW)
CG_EVENT_NAME(EV_LANDING_WATER)
CG_EVENT_NAME(EV_LANDING_WOOD)
CG_EVENT_NAME(EV_LANDING_ASPHALT)
CG_EVENT_NAME(EV_LANDING_CERAMIC)
CG_EVENT_NAME(EV_LANDING_PLASTIC)
CG_EVENT_NAME(EV_LANDING_RUBBER)
CG_EVENT_NAME(EV_LANDING_CUSHION)
CG_EVENT_NAME(EV_LANDING_FRUIT)
CG_EVENT_NAME(EV_LANDING_PAINTEDMETAL)
CG_EVENT_NAME(EV_LANDING_METALGRATE)
CG_EVENT_NAME(EV_LANDING_PAIN_DEFAULT)
CG_EVENT_NAME(EV_LANDING_PAIN_BARK)
CG_EVENT_NAME(EV_LANDING_PAIN_BRICK)
CG_EVENT_NAME(EV_LANDING_PAIN_CARPET)
CG_EVENT_NAME(EV_LANDING_PAIN_CLOTH)
CG_EVENT_NAME(EV_LANDING_PAIN_CONCRETE)
CG_EVENT_NAME(EV_LANDING_PAIN_DIRT)
CG_EVENT_NAME(EV_LANDING_PAIN_FLESH)
CG_EVENT_NAME(EV_LANDING_PAIN_FOLIAGE)
CG_EVENT_NAME(EV_LANDING_PAIN_GLASS)
CG_EVENT_NAME(EV_LANDING_PAIN_GRASS)
CG_EVENT_NAME(EV_LANDING_PAIN_GRAVEL)
CG_EVENT_NAME(EV_LANDING_PAIN_ICE)
CG_EVENT_NAME(EV_LANDING_PAIN_METAL)
CG_EVENT_NAME(EV_LANDING_PAIN_MUD)
CG_EVENT_NAME(EV_LANDING_PAIN_PAPER)
CG_EVENT_NAME(EV_LANDING_PAIN_PLASTER)
CG_EVENT_NAME(EV_LANDING_PAIN_ROCK)
CG_EVENT_NAME(EV_LANDING_PAIN_SAND)
CG_EVENT_NAME(EV_LANDING_PAIN_SNOW)
CG_EVENT_NAME(EV_LANDING_PAIN_WATER)
CG_EVENT_NAME(EV_LANDING_PAIN_WOOD)
CG_EVENT_NAME(EV_LANDING_PAIN_ASPHALT)
CG_EVENT_NAME(EV_LANDING_PAIN_CERAMIC)
CG_EVENT_NAME(EV_LANDING_PAIN_PLASTIC)
CG_EVENT_NAME(EV_LANDING_PAIN_RUBBER)
CG_EVENT_NAME(EV_LANDING_PAIN_CUSHION)
CG_EVENT_NAME(EV_LANDING_PAIN_FRUIT)
CG_EVENT_NAME(EV_LANDING_PAIN_PAINTEDMETAL)
CG_EVENT_NAME(EV_LANDING_PAIN_METALGRATE)
CG_EVENT_NAME(EV_MATERIAL_TIME)
#undef CG_EVENT_NAME
};
static_assert(sizeof(eventnames) / sizeof(eventnames[0]) == EV_MAX_EVENTS);

const char *CG_GetEventName(int32_t event)
{
    return event >= 0 && event < EV_MAX_EVENTS ? eventnames[event] : "?";
}

// ---- sounds ----

// jb_mp_s: 0x102BD650
void CG_PlayEntitySoundAlias(int32_t entnum, const snd_alias_list_t *list)
{
    if (list)
        cgi.playSound(entnum, CG_GetEntity(entnum)->nextState.lerp.pos.trBase, list);
}

void CG_PlayEntitySoundAliasByName(int32_t entnum, const char *name)
{
    if (name && name[0])
        CG_PlayEntitySoundAlias(entnum, CG_FindSound(name));
}

static void CG_PlayWorldSound(const float *origin, const snd_alias_list_t *list)
{
    if (list)
        cgi.playSound(ENTITYNUM_WORLD, origin, list);
}

static void CG_PlayWorldSoundByName(const float *origin, const char *name)
{
    if (name && name[0])
        CG_PlayWorldSound(origin, CG_FindSound(name));
}

// The player's own sound if it is him and the weapon has one, else the one for the others.
static void CG_PlayWeaponSound(int32_t entnum, bool isPlayerView, const char *sound, const char *playerSound)
{
    if (isPlayerView && playerSound && playerSound[0])
        sound = playerSound;
    CG_PlayEntitySoundAliasByName(entnum, sound);
}

// jb_mp_s: 0x10421AE0
static void CG_StopWeaponSound(int32_t entnum, bool isPlayerView, const WeaponDef *weapDef, int32_t weaponstate)
{
    auto stop = [entnum](const char *name) {
        if (name && name[0])
            cgi.stopSoundByName(entnum, name);
    };
    if (weaponstate < WEAPON_RELOADING || weaponstate > WEAPON_RELOAD_END)
        return;
    if (isPlayerView)
        cgi.stopSoundBus(entnum, "wpn_rld_plyr");
    if (weaponstate == WEAPON_RELOADING || weaponstate == WEAPON_RELOADING_INTERUPT)
    {
        stop(isPlayerView ? weapDef->reloadEmptySoundPlayer : weapDef->reloadEmptySound);
        stop(isPlayerView ? weapDef->reloadSoundPlayer : weapDef->reloadSound);
    }
    else if (weaponstate == WEAPON_RELOAD_END)
    {
        stop(isPlayerView ? weapDef->reloadEndSoundPlayer : weapDef->reloadEndSound);
    }
    else
    {
        stop(isPlayerView ? weapDef->reloadStartSoundPlayer : weapDef->reloadStartSound);
    }
}

enum equipmentSound_t : int32_t
{
    EQUIPMENT_WALK,
    EQUIPMENT_RUN,
    EQUIPMENT_SPRINT,
};

// jb_mp_s: 0x10421C50
static void CG_PlayEquipmentSound(int32_t entnum, bool isPlayerView, equipmentSound_t type)
{
    const snd_alias_list_t *list;
    if (type == EQUIPMENT_RUN)
        list = isPlayerView ? cgSounds.runningEquipmentSoundPlayer : cgSounds.runningEquipmentSound;
    else if (type == EQUIPMENT_SPRINT)
        list = isPlayerView ? cgSounds.sprintingEquipmentSoundPlayer : cgSounds.sprintingEquipmentSound;
    else
        list = isPlayerView ? cgSounds.walkingEquipmentSoundPlayer : cgSounds.walkingEquipmentSound;
    CG_PlayEntitySoundAlias(entnum, list);
}

// ---- kill messages ----

// A name with the clan tag in front.
static void CG_GetClientDisplayName(int32_t clientNum, char *name, int32_t size)
{
    const clientInfo_t *ci = &cg.bgs.clientinfo[clientNum];
    strncpy_s(name, size, ci->clanAbbrev[0] ? CG_va("[%s]%s", ci->clanAbbrev, ci->name) : ci->name, _TRUNCATE);
}

// The colour of a name in the kill messages: '7' white, '8' the own team, '9' the other.
static char CG_GetTeamNameColor(team_t team)
{
    const team_t own = cg.bgs.clientinfo[cg.clientNum].team;
    if ((team != TEAM_AXIS && team != TEAM_ALLIES) || (own != TEAM_AXIS && own != TEAM_ALLIES))
        return '7';
    return own == team ? '8' : '9';
}

// jb_mp_s: 0x10421CC0
void CG_Obituary(int32_t localClientNum, const entityState_t *ent)
{
    const int32_t target = ent->otherEntityNum;
    const int32_t attacker = ent->attackerEntityNum;
    int32_t mod = 0;
    Material *icon = nullptr;
    bool flipped = false;
    float iconWidth = 1.4f;
    float iconHeight = 1.4f;
    if (ent->eventParm & 0x80)
    {
        mod = ent->eventParm & ~0x80;
    }
    else
    {
        const WeaponDef *weapDef = cgi.getWeaponDef(ent->eventParm);
        icon = weapDef->killIcon;
        if (icon)
        {
            flipped = weapDef->flipKillIcon != 0;
            if (weapDef->killIconRatio)
            {
                iconWidth = 2.8f;
                if (weapDef->killIconRatio != 1)
                    iconHeight = 0.7f;
            }
        }
    }
    if (!icon)
        icon = CG_RegisterMaterial("killicondied");

    const char *modIcon = nullptr;
    switch (mod) // the means of death
    {
    case 7:
    case 21:
        modIcon = "killiconmelee";
        break;
    case 8:
        modIcon = "killiconheadshot";
        break;
    case 15:
        modIcon = "killiconcrush";
        break;
    case 17:
        modIcon = "killiconfalling";
        break;
    case 18:
        modIcon = "killiconsuicide";
        break;
    case 19:
        modIcon = "killicondied";
        break;
    default:
        break;
    }
    if (modIcon)
    {
        icon = CG_RegisterMaterial(modIcon);
        iconWidth = 1.4f;
    }

    if (target < 0 || target >= com_playerSlots)
        CG_Error("CG_Obituary: target out of range");
    const clientInfo_t *victim = &cg.bgs.clientinfo[target];
    if (!victim->infoValid || !cg.bgs.clientinfo[cg.clientNum].infoValid)
        return;
    // The team before this snapshot: a player who dies because he changed sides still has the colour of the old one.
    char targetName[37];
    CG_GetClientDisplayName(target, targetName, sizeof(targetName));

    char attackerName[37]{};
    char attackerColor = '7';
    const clientInfo_t *killer = nullptr;
    int32_t killerNum = ENTITYNUM_WORLD;
    if (attacker >= 0 && attacker < com_playerSlots)
    {
        killer = &cg.bgs.clientinfo[attacker];
        if (!killer->infoValid)
            return;
        killerNum = attacker;
        CG_GetClientDisplayName(attacker, attackerName, sizeof(attackerName));
        attackerColor = CG_GetTeamNameColor(killer->oldteam);
    }

    const int32_t viewer = cg.nextSnap->ps.clientNum;
    const bool teamKill = killer && killer->oldteam != TEAM_FREE && victim->oldteam == killer->oldteam;
    const char *text = nullptr;
    if (killerNum == target)
    {
        attackerName[0] = 0;
    }
    else if (killerNum == viewer)
    {
        text = teamKill ? CG_va("CGAME_YOUKILLED\x15^1&&2^7 %s^7\x14%s", targetName, "CGAME_TEAMMATE")
                        : CG_va("CGAME_YOUKILLED\x15%s", targetName);
    }
    else if (target == viewer && killer)
    {
        text = teamKill ? CG_va("CGAME_YOUWEREKILLED\x15^1&&2^7 %s^7\x14%s", attackerName, "CGAME_TEAMMATE")
                        : CG_va("CGAME_YOUWEREKILLED\x15%s", attackerName);
    }
    if (cg.inKillCam)
        return;
    if (text)
        CG_PriorityCenterPrint(localClientNum, text, 2);
    cgi.killMessage(localClientNum, attackerName, attackerColor, targetName, CG_GetTeamNameColor(victim->oldteam), icon,
        iconWidth, iconHeight, flipped);
}

// ---- effects ----

// The effect looks along the direction of the event.
static void CG_AxisFromEventDir(int32_t eventParm, float (*axis)[3])
{
    cgi.byteToDir((uint8_t)eventParm, axis[0]);
    PerpendicularVector(axis[0], axis[2]);
    Vec3Cross(axis[2], axis[0], axis[1]);
}

static void CG_PlayEffectAt(const FxEffectDef *def, const float *origin, const float (*axis)[3])
{
    if (def)
        cgi.playOrientedEffect(def, cg.oldTime, origin, axis);
}

// jb_mp_s: 0x10422160
void CG_PlayBoltedEffect(const FxEffectDef *def, int32_t entnum, uint32_t tagName)
{
    const DObj_s *obj = CG_GetClientDObj(entnum);
    uint8_t boneIndex = 0xFE;
    if (obj && DObjGetBoneIndex(obj, tagName, &boneIndex))
        cgi.playBoltedEffect(def, cg.oldTime, entnum, boneIndex);
}

// The tag is looked for in one model of the entity. jb_mp_s: 0x104220F0, 0x10421A30
void CG_PlayBoltedEffectOnModel(const FxEffectDef *def, int32_t entnum, const XModel *model, uint32_t tagName)
{
    const DObj_s *obj = CG_GetClientDObj(entnum);
    if (!obj)
        return;
    int32_t modelIndex = -1;
    for (int32_t i = 0; i < obj->numModels && modelIndex < 0; ++i)
    {
        if (obj->models[i] == model)
            modelIndex = i;
    }
    uint8_t boneIndex = 0xFE;
    if (DObjGetModelBoneIndex(obj, modelIndex, tagName, &boneIndex))
        cgi.playBoltedEffect(def, cg.oldTime, entnum, boneIndex);
}

// The script function playFx. jb_mp_s: 0x10421BF0
static void CG_PlayFx(const centity_t *cent)
{
    const int32_t index = cent->nextState.eventParm;
    if (index < 1 || index >= MAX_GAME_EFFECTS)
    {
        CG_PrintError(CON_CHANNEL_CLIENT, "ERROR: CG_PlayFx called with invalid effect id %i\n", index);
        return;
    }
    float axis[3][3];
    AnglesToAxis(cent->nextState.lerp.apos.trBase, axis);
    CG_PlayEffectAt(cgs.fxs[index], cent->pose.origin, axis);
}

// "<number: 3 digits><tag>", what an effect or a light is tied to.
static bool CG_ParseEffectTag(int32_t eventParm, int32_t *number, const char **tag)
{
    const char *text = CG_ConfigString(CS_EFFECT_TAGS + eventParm);
    if (std::strlen(text) < 3)
        return false;
    *number = 100 * (text[0] - '0') + 10 * (text[1] - '0') + text[2] - '0';
    *tag = text + 3;
    return true;
}

// The script function playFxOnTag. jb_mp_s: 0x104221F0
static void CG_PlayFxOnTag(const centity_t *cent)
{
    int32_t index;
    const char *tag;
    if (CG_ParseEffectTag(cent->nextState.eventParm, &index, &tag) && index >= 0 && index < MAX_GAME_EFFECTS
        && cgs.fxs[index])
    {
        CG_PlayBoltedEffect(cgs.fxs[index], cent->nextState.number, cgi.internString(tag));
    }
}

// jb_mp_s: 0x10422010
static void CG_AttachLightToTag(const centity_t *cent)
{
    int32_t light;
    const char *tag;
    if (!CG_ParseEffectTag(cent->nextState.eventParm, &light, &tag))
        return;
    const DObj_s *obj = CG_GetClientDObj(cent->nextState.number);
    uint8_t boneIndex = 0xFE;
    const bool found = obj && DObjGetBoneIndex(obj, cgi.internString(tag), &boneIndex);
    cgi.attachLight(light, cent->nextState.number, found ? boneIndex : -1);
}

// jb_mp_s: 0x10294C70
void CG_ImpactEffectForWeapon(uint32_t weapon, int32_t surfType, uint32_t impactFlags, const FxEffectDef **outEffect,
    const snd_alias_list_t **outSound)
{
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    const int32_t isExit = impactFlags & IMPACTEFFECT_EXIT ? 1 : 0;
    int32_t entryIndex;
    *outEffect = nullptr;
    *outSound = nullptr;
    switch (weapDef->impactType)
    {
    case 1:
        entryIndex = isExit;
        *outSound = isExit ? cgSounds.bulletExitSmallSound[surfType] : cgSounds.bulletHitSmallSound[surfType];
        break;
    case 2:
        entryIndex = 2 + isExit;
        *outSound = isExit ? cgSounds.bulletExitLargeSound[surfType] : cgSounds.bulletHitLargeSound[surfType];
        break;
    case 3:
        entryIndex = 6 + isExit;
        *outSound = isExit ? cgSounds.bulletExitAPSound[surfType] : cgSounds.bulletHitAPSound[surfType];
        break;
    case 4:
        entryIndex = 4 + isExit;
        *outSound = isExit ? cgSounds.shotgunExitSound[surfType] : cgSounds.shotgunHitSound[surfType];
        break;
    case 5:
        entryIndex = 8;
        if (weapDef->bounceSound)
            *outSound = CG_FindSound(weapDef->bounceSound[surfType]);
        break;
    case 6:
        entryIndex = 9;
        *outSound = cgSounds.grenadeExplodeSound[surfType];
        break;
    case 7:
        entryIndex = 10;
        *outSound = cgSounds.rocketExplodeSound[surfType];
        break;
    case 8:
        entryIndex = 11;
        *outSound = CG_FindSound(weapDef->projDudSound);
        break;
    default:
        return;
    }
    const FxImpactEntry &entry = cgMedia.fx->table[entryIndex];
    if (surfType != SURF_TYPE_FLESH)
    {
        *outEffect = entry.nonflesh[surfType];
        return;
    }
    const int32_t headshot = impactFlags & IMPACTEFFECT_HEADSHOT ? 2 : 0;
    *outEffect = entry.flesh[headshot | (impactFlags & IMPACTEFFECT_FATAL ? 1 : 0)];
}

enum explosionKind_t : int32_t
{
    EXPLOSION_GRENADE,
    EXPLOSION_ROCKET,
    EXPLOSION_CUSTOM,
};

// Events 50 to 52, 54 and 55 of 0x10422280
static void CG_Explosion(int32_t localClientNum, const centity_t *cent, const WeaponDef *weapDef, uint32_t weapon,
    explosionKind_t kind)
{
    static const float noImpulse[3]{};
    const entityState_t *s = &cent->nextState;
    const float *origin = cent->pose.origin;
    const float radius = (float)weapDef->iExplosionRadius;
    cgi.physicsExplosion(localClientNum, false, origin, kind == EXPLOSION_GRENADE ? 0.0f : radius, radius, noImpulse,
        1.0f, weapDef->iExplosionInnerDamage, weapDef->iExplosionOuterDamage, s->lerp.u.anonymous.data[5] != 0);
    float axis[3][3];
    CG_AxisFromEventDir(s->eventParm, axis);
    const FxEffectDef *effect;
    const snd_alias_list_t *sound;
    CG_ImpactEffectForWeapon(weapon, s->surfType, 0, &effect, &sound);
    CG_PlayEffectAt(effect, origin, axis);
    CG_PlayWorldSound(origin, sound);
    if (kind != EXPLOSION_CUSTOM)
    {
        CG_PlayEffectAt(weapDef->projExplosionEffect, origin, axis);
        CG_PlayWorldSoundByName(origin, weapDef->projExplosionSound);
        return;
    }
    // Smoke: it begins when the grenade did, so that it looks the same for someone who comes later.
    const int32_t startTime = s->lerp.u.missile.launchTime;
    const float *base = s->lerp.pos.trBase;
    if (weapDef->projExplosionEffect)
    {
        CG_Printf(CON_CHANNEL_CLIENT, "Playing smoke grenade at %i at ( %f, %f, %f )\n", startTime, base[0], base[1],
            base[2]);
        cgi.playOrientedEffect(weapDef->projExplosionEffect, startTime, base, axis);
    }
    if (!(s->lerp.eFlags & 0x10000) || cg.time - startTime < 200)
        CG_PlayWorldSoundByName(origin, weapDef->projExplosionSound);
}

// A grenade that failed. Events 57 and 58 of 0x10422280
static void CG_DudEvent(const centity_t *cent, const WeaponDef *weapDef, bool explodes)
{
    const int32_t surfType = cent->nextState.surfType;
    const float *origin = cent->pose.origin;
    float axis[3][3];
    CG_AxisFromEventDir(cent->nextState.eventParm, axis);
    CG_PlayWorldSound(origin, cgSounds.bulletHitLargeSound[surfType]);
    CG_PlayEffectAt(cgMedia.fx->table[11].nonflesh[surfType], origin, axis);
    if (explodes)
    {
        CG_PlayEffectAt(weapDef->projExplosionEffect, origin, axis);
        CG_PlayWorldSoundByName(origin, weapDef->projExplosionSound);
    }
    CG_PlayEffectAt(weapDef->projDudEffect, origin, axis);
    CG_PlayWorldSoundByName(origin, weapDef->projDudSound);
}

// A cooked grenade in the hand: the beeps come faster and faster. Event 70 of 0x10422280
static void CG_GrenadeBlinkWhileHolding(centity_t *cent)
{
    const int32_t weapon = cent->nextState.eventParm;
    if (weapon < 1 || weapon >= MAX_WEAPONS)
        return;
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    if (!weapDef->projBeepSound && !weapDef->projBeepEffect)
    {
        if (weapDef->projActivateEffect && !cent->projActivated)
        {
            cent->projActivated = true;
            cg.pendingFireEffect = weapDef->projActivateEffect;
        }
        return;
    }
    const int32_t startTime = cent->nextState.lerp.u.player.launchTime;
    const float fraction = (float)(cg.time - startTime) / (float)weapDef->fuseTime;
    const int32_t interval = 500 - (int32_t)(fraction * 450.0);
    if (interval + startTime >= cg.time || interval + cent->lastBeepTime > cg.time)
        return;
    cent->lastBeepTime = cg.time;
    CG_PlayEntitySoundAliasByName(cent->nextState.number, weapDef->projBeepSound);
    if (weapDef->projBeepEffect)
        cg.pendingFireEffect = weapDef->projBeepEffect;
}

// ---- the dispatcher ----

static bool CG_IsLocalClientEvent(int32_t event, int32_t clientNum)
{
    if (clientNum == cg.predictedPlayerState.clientNum)
        return true;
    cgi.printDeveloper(CON_CHANNEL_EVENTS, CG_va("Event %s just for client %i was sent to other clients\n",
        CG_GetEventName(event), clientNum));
    return false;
}

// Events 81 to 140
static void CG_LandingEvent(const centity_t *cent, int32_t event, int32_t clientNum, bool isPlayerView)
{
    const int32_t entnum = cent->nextState.number;
    const int32_t eventParm = cent->nextState.eventParm;
    const bool pain = event >= EV_LANDING_PAIN_DEFAULT;
    const int32_t surfType = event - (pain ? EV_LANDING_PAIN_DEFAULT : EV_LANDING_DEFAULT);
    CG_PlayEntitySoundAlias(entnum,
        isPlayerView ? cgSounds.landSoundPlayer[surfType] : cgSounds.landSound[surfType]);
    if (pain)
        CG_PlayEntitySoundAlias(entnum, cgSounds.landDmgSound);
    if (clientNum != cg.predictedPlayerState.clientNum)
        return;
    int32_t drop = eventParm;
    if (pain)
    {
        // The event has the damage in percent. The height of the fall is made from it.
        const double minHeight = cgv.bg_fallDamageMinHeight.value;
        const float height = (float)((cgv.bg_fallDamageMaxHeight.value - minHeight)
                * ((float)eventParm * 0.009999999776482582)
            + minHeight);
        if (height <= 12.0f)
            return;
        drop = (int32_t)((height - 12.0) / 26.0 * 4.0 + 4.0);
        if (drop <= 0)
            return;
        if (drop > 24)
            drop = 24;
    }
    cg.landChange = -(float)drop;
    cg.landTime = cg.time;
}

static void CG_FootstepEvent(int32_t entnum, int32_t event, int32_t surfType, bool isPlayerView)
{
    if (surfType < 0 || surfType >= 2 * CG_SURFACE_SOUNDS)
        return;
    const snd_alias_list_t *list;
    equipmentSound_t equipment = EQUIPMENT_WALK;
    switch (event)
    {
    case EV_FOOTSTEP_SPRINT:
        list = isPlayerView ? cgSounds.stepSprintSoundPlayer[surfType] : cgSounds.stepSprintSound[surfType];
        equipment = EQUIPMENT_SPRINT;
        break;
    case EV_FOOTSTEP_RUN:
    case EV_JUMP:
        list = isPlayerView ? cgSounds.stepRunSoundPlayer[surfType] : cgSounds.stepRunSound[surfType];
        equipment = EQUIPMENT_RUN;
        break;
    case EV_FOOTSTEP_WALK:
        list = isPlayerView ? cgSounds.stepWalkSoundPlayer[surfType] : cgSounds.stepWalkSound[surfType];
        break;
    case EV_FOOTSTEP_PRONE:
        list = isPlayerView ? cgSounds.stepProneSoundPlayer[surfType] : cgSounds.stepProneSound[surfType];
        break;
    default:
        list = isPlayerView ? cgSounds.stepLadderSoundPlayer[surfType] : cgSounds.stepLadderSound[surfType];
        break;
    }
    if (cgv.cg_footsteps.enabled || event == EV_JUMP)
        CG_PlayEntitySoundAlias(entnum, list);
    CG_PlayEquipmentSound(entnum, isPlayerView, equipment);
}

// jb_mp_s: 0x10422280
void CG_EntityEvent(int32_t localClientNum, centity_t *cent, int32_t event)
{
    if (!event)
    {
        if (cgv.cg_debugevents.enabled)
            CG_Printf(CON_CHANNEL_EVENTS, "CG_EntityEvent:ZERO EVENT\n");
        return;
    }
    const entityState_t *s = &cent->nextState;
    const int32_t entnum = s->number;
    const float *origin = cent->pose.origin;
    const int32_t eventParm = s->eventParm;
    const bool isPlayerView = CG_IsPlayerFollowed() && entnum == cg.nextSnap->ps.clientNum;
    if (cgv.cg_debugevents.enabled)
    {
        CG_Printf(CON_CHANNEL_EVENTS, "ent:%3i  event:%3i ", entnum, event);
        CG_Printf(CON_CHANNEL_EVENTS, "CG_EntityEvent:%s\n", CG_GetEventName(event));
    }
    const int32_t weapon = isPlayerView ? cg.predictedPlayerState.weapon : s->weapon;
    const int32_t clientNum = s->clientNum >= 0 && s->clientNum < com_playerSlots ? s->clientNum : 0;
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);

    if (event >= EV_LANDING_DEFAULT && event <= EV_LANDING_PAIN_METALGRATE)
    {
        CG_LandingEvent(cent, event, clientNum, isPlayerView);
        return;
    }
    CG_WaterFxEvent(cent, event);

    switch (event)
    {
    case EV_FOLIAGE_SOUND:
        CG_PlayEntitySoundAlias(entnum, cgSounds.foliageMovement);
        return;
    case EV_STOP_WEAPON_SOUND:
        CG_StopWeaponSound(entnum, isPlayerView, weapDef, eventParm);
        return;
    case EV_SOUND_ALIAS:
        if (eventParm)
            cgi.playSoundByName(entnum, s->lerp.pos.trBase, CG_ConfigString(CS_SOUND_ALIASES + eventParm));
        return;
    case EV_SOUND_ALIAS_AS_MASTER:
        if (eventParm)
            cgi.playSoundAsMasterByName(entnum, s->lerp.pos.trBase, CG_ConfigString(CS_SOUND_ALIASES + eventParm));
        return;
    case EV_STANCE_FORCE_STAND:
    case EV_STANCE_FORCE_CROUCH:
    case EV_STANCE_FORCE_PRONE:
        if (CG_IsLocalClientEvent(event, clientNum))
            cgi.setStance(localClientNum, event - EV_STANCE_FORCE_STAND);
        return;
    case EV_ITEM_PICKUP:
    case EV_AMMO_PICKUP:
    {
        if (eventParm < 1 || eventParm >= MAX_WEAPONS)
            return;
        const WeaponDef *itemDef = cgi.getWeaponDef(eventParm);
        if (event == EV_ITEM_PICKUP)
            CG_PlayWeaponSound(entnum, isPlayerView, itemDef->pickupSound, itemDef->pickupSoundPlayer);
        else
            CG_PlayWeaponSound(entnum, isPlayerView, itemDef->ammoPickupSound, itemDef->ammoPickupSoundPlayer);
        if (!isPlayerView || itemDef->weapClass == WEAPCLASS_ITEM)
            return;
        if (itemDef->inventoryType == WEAPINVENTORY_OFFHAND)
        {
            if (!cg.equippedOffHand)
                CG_SetEquippedOffHand(localClientNum, eventParm);
        }
        else if (!cg.weaponSelect)
        {
            CG_SelectWeaponIndex(localClientNum, eventParm);
        }
        return;
    }
    case EV_NOAMMO:
        if (!weapDef->bClipOnly && !weapDef->cancelAutoHolsterWhenEmpty)
            CG_PlayWeaponSound(entnum, isPlayerView, weapDef->emptyFireSound, weapDef->emptyFireSoundPlayer);
        if (isPlayerView)
            CG_OutOfAmmoChange(localClientNum);
        return;
    case EV_NOAMMO_GRENADE:
        if (isPlayerView)
            CG_CycleWeapOffhand(localClientNum, false, true);
        return;
    case EV_EMPTYCLIP:
    case EV_RELOAD_START_NOTIFY:
    case EV_RELOAD_ADDAMMO:
    case EV_BULLET_HIT_CORPSE:
    case EV_GRENADE_SUICIDE:
        return;
    case EV_EMPTY_OFFHAND:
        if (!CG_IsLocalClientEvent(event, clientNum) || !isPlayerView)
            return;
        CG_MenuShowNotify(localClientNum, MENU_SHOW_OFFHAND);
        CG_SelectAvailableOffHand(localClientNum);
        return;
    case EV_RESET_ADS:
        if (CG_IsLocalClientEvent(event, clientNum) && isPlayerView)
            cgi.resetAds();
        return;
    // A reload whose sound is missing takes that of the other kind.
    case EV_RELOAD:
        if (isPlayerView && weapDef->reloadSoundPlayer)
            CG_PlayEntitySoundAliasByName(entnum, weapDef->reloadSoundPlayer);
        else if (isPlayerView && weapDef->reloadEmptySoundPlayer)
            CG_PlayEntitySoundAliasByName(entnum, weapDef->reloadEmptySoundPlayer);
        else
            CG_PlayEntitySoundAliasByName(entnum,
                weapDef->reloadSound ? weapDef->reloadSound : weapDef->reloadEmptySound);
        return;
    case EV_RELOAD_FROM_EMPTY:
        if (isPlayerView && weapDef->reloadEmptySoundPlayer)
            CG_PlayEntitySoundAliasByName(entnum, weapDef->reloadEmptySoundPlayer);
        else if (isPlayerView && weapDef->reloadSoundPlayer)
            CG_PlayEntitySoundAliasByName(entnum, weapDef->reloadSoundPlayer);
        else
            CG_PlayEntitySoundAliasByName(entnum,
                weapDef->reloadEmptySound ? weapDef->reloadEmptySound : weapDef->reloadSound);
        return;
    case EV_RELOAD_START:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->reloadStartSound, weapDef->reloadStartSoundPlayer);
        return;
    case EV_RELOAD_END:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->reloadEndSound, weapDef->reloadEndSoundPlayer);
        return;
    case EV_RAISE_WEAPON:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->raiseSound, weapDef->raiseSoundPlayer);
        return;
    case EV_FIRST_RAISE_WEAPON:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->firstRaiseSound, weapDef->firstRaiseSoundPlayer);
        return;
    case EV_PUTAWAY_WEAPON:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->putawaySound, weapDef->putawaySoundPlayer);
        return;
    case EV_WEAPON_ALT:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->altSwitchSound, weapDef->altSwitchSoundPlayer);
        return;
    case EV_WEAPON_SILENCER_ON:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->silencerAttachSound, weapDef->silencerAttachSoundPlayer);
        return;
    case EV_WEAPON_SILENCER_OFF:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->silencerDetachSound, weapDef->silencerDetachSoundPlayer);
        return;
    case EV_PULLBACK_WEAPON:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->pullbackSound, weapDef->pullbackSoundPlayer);
        return;
    case EV_FIRE_WEAPON:
    case EV_FIRE_WEAPON_LASTSHOT:
        CG_FireWeapon(localClientNum, cent, event, CG_GetFlashTag(cent), weapon, &cg.predictedPlayerState);
        return;
    case EV_RECHAMBER_WEAPON:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->rechamberSound, weapDef->rechamberSoundPlayer);
        return;
    case EV_EJECT_BRASS:
        // That of the own weapon comes when the view of this frame is known.
        if (isPlayerView)
            cg.pendingBrassEvents = (uint32_t)eventParm;
        else
            CG_EjectWeaponBrass(localClientNum, s, event, (uint32_t)eventParm);
        return;
    case EV_DOOR_BASH:
        CG_PlayEntitySoundAlias(entnum, cgSounds.hitDoorBashable);
        return;
    case EV_MELEE_SWIPE:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->meleeSwipeSound, weapDef->meleeSwipeSoundPlayer);
        return;
    case EV_FIRE_MELEE:
        cgi.dynEntMeleeEvent(localClientNum, entnum);
        return;
    case EV_PREP_OFFHAND:
        if (CG_IsLocalClientEvent(event, clientNum) && isPlayerView)
            CG_PlayEntitySoundAliasByName(entnum, cgi.getWeaponDef(eventParm)->pullbackSound);
        return;
    case EV_USE_OFFHAND:
        if (CG_IsLocalClientEvent(event, clientNum) && isPlayerView)
            CG_UseOffHand(localClientNum, cent, (uint32_t)eventParm);
        return;
    case EV_SWITCH_OFFHAND:
        if (CG_IsLocalClientEvent(event, clientNum) && isPlayerView)
            CG_SetEquippedOffHand(localClientNum, eventParm);
        return;
    case EV_MELEE_HIT:
        if (weapDef->meleeHitSound)
            CG_PlayEntitySoundAliasByName(s->otherEntityNum, weapDef->meleeHitSound);
        else
            CG_PlayEntitySoundAlias(s->otherEntityNum, cgSounds.meleeHit);
        if (cg.clientNum == s->otherEntityNum)
            CG_StartShakeCamera(0.5f, 750, origin, 1000.0f);
        return;
    case EV_MELEE_MISS:
    {
        const snd_alias_list_t *list =
            weapDef->meleeMissSound ? CG_FindSound(weapDef->meleeMissSound) : cgSounds.meleeHitOther;
        if (list)
            cgi.playSound(s->otherEntityNum, origin, list);
        return;
    }
    case EV_MELEE_BLOOD:
        CG_IsLocalClientEvent(event, clientNum); // only the message
        return;
    case EV_FIRE_WEAPON_MG42:
    {
        CG_StartShakeCamera(0.05f, 100, origin, 100.0f);
        CG_FireWeapon(localClientNum, cent, event, cgi.internString("tag_flash"), weapon, &cg.nextSnap->ps);
        const centity_t *gunner = CG_GetEntity(eventParm);
        if (gunner->nextValid && gunner->nextState.eType == ET_PLAYER && cg.nextSnap->ps.viewlocked_entNum != entnum)
            CG_CompassAddWeaponPingInfo(gunner, origin, 50);
        return;
    }
    case EV_FIRE_QUADBARREL_1:
        CG_FireWeapon(localClientNum, cent, event, cgi.internString("tag_flash"), weapon, &cg.nextSnap->ps);
        CG_FireWeapon(localClientNum, cent, event, cgi.internString("tag_flash_11"), weapon, &cg.nextSnap->ps);
        return;
    case EV_FIRE_QUADBARREL_2:
        CG_FireWeapon(localClientNum, cent, event, cgi.internString("tag_flash_2"), weapon, &cg.nextSnap->ps);
        CG_FireWeapon(localClientNum, cent, event, cgi.internString("tag_flash_22"), weapon, &cg.nextSnap->ps);
        return;
    case EV_BULLET_HIT:
    {
        float normal[3];
        cgi.byteToDir((uint8_t)eventParm, normal);
        CG_BulletHitEvent(localClientNum, s->otherEntityNum, s->groundEntityNum, (uint32_t)s->weapon,
            (const float *)&s->lerp.u, origin, normal, s->surfType, (uint8_t)s->un1.eventParm2);
        return;
    }
    case EV_BULLET_HIT_CLIENT_SMALL:
    case EV_BULLET_HIT_CLIENT_LARGE:
        CG_BulletHitClientEvent(localClientNum, s->otherEntityNum, (const float *)&s->lerp.u, origin, s->surfType,
            event);
        return;
    case EV_DESTRUCTIBLE_HIT: // jb_mp_s: 0x1029C420
        cgi.destructibleHit(s->otherEntityNum, s->lerp.pos.trBase, s->lerp.pos.trDelta, s->lerp.u.anonymous.data[1]);
        return;
    case EV_GRENADE_BOUNCE:
    {
        if (weapDef->bounceSound)
            CG_PlayWorldSoundByName(origin, weapDef->bounceSound[s->surfType]);
        float axis[3][3];
        CG_AxisFromEventDir(eventParm, axis);
        CG_PlayEffectAt(cgMedia.fx->table[8].nonflesh[s->surfType], origin, axis);
        return;
    }
    case EV_GRENADE_EXPLODE:
        CG_Explosion(localClientNum, cent, weapDef, weapon, EXPLOSION_GRENADE);
        return;
    case EV_ROCKET_EXPLODE:
    case EV_ROCKET_EXPLODE_NOMARKS:
        if (event == EV_ROCKET_EXPLODE_NOMARKS)
            cg.nomarks = 1;
        CG_Explosion(localClientNum, cent, weapDef, weapon, EXPLOSION_ROCKET);
        cg.nomarks = 0;
        return;
    case EV_FLASHBANG_EXPLODE:
    {
        float axis[3][3];
        CG_AxisFromEventDir(eventParm, axis);
        CG_PlayEffectAt(weapDef->projExplosionEffect, origin, axis);
        CG_PlayWorldSoundByName(origin, weapDef->projExplosionSound);
        return;
    }
    case EV_CUSTOM_EXPLODE:
    case EV_CUSTOM_EXPLODE_NOMARKS:
        if (event == EV_CUSTOM_EXPLODE_NOMARKS)
            cg.nomarks = 1;
        CG_Explosion(localClientNum, cent, weapDef, weapon, EXPLOSION_CUSTOM);
        cg.nomarks = 0;
        return;
    case EV_CHANGE_TO_DUD:
    {
        cg.nomarks = 1;
        float axis[3][3];
        CG_AxisFromEventDir(eventParm, axis);
        CG_PlayEffectAt(cgMedia.fx->table[11].nonflesh[0], origin, axis);
        cg.nomarks = 0;
        return;
    }
    case EV_DUD_EXPLODE:
        CG_DudEvent(cent, weapDef, true);
        return;
    case EV_DUD_IMPACT:
        CG_DudEvent(cent, weapDef, false);
        return;
    case EV_PLAY_FX:
        CG_PlayFx(cent);
        return;
    case EV_PLAY_FX_ON_TAG:
        CG_PlayFxOnTag(cent);
        return;
    case EV_ATTACH_LIGHT_TO_TAG:
        CG_AttachLightToTag(cent);
        return;
    case EV_DETACH_LIGHT:
        cgi.attachLight(s->index, -1, 0xFE);
        return;
    case EV_PHYS_EXPLOSION_SPHERE:
    case EV_PHYS_EXPLOSION_CYLINDER:
    {
        static const float noImpulse[3]{};
        const float *data = (const float *)&s->lerp.u;
        const int32_t *ints = s->lerp.u.anonymous.data;
        cgi.physicsExplosion(localClientNum, event == EV_PHYS_EXPLOSION_CYLINDER, origin, data[0], data[1], noImpulse,
            data[2], ints[3], ints[4], ints[5] != 0);
        return;
    }
    case EV_PHYS_EXPLOSION_JOLT:
    {
        const float *data = (const float *)&s->lerp.u;
        cgi.physicsExplosion(localClientNum, true, origin, data[0], data[1], data + 2, 1.0f, 0, 0, false);
        return;
    }
    case EV_EARTHQUAKE:
        CG_StartShakeCamera(s->lerp.u.earthquake.scale, s->lerp.u.earthquake.duration, origin,
            s->lerp.u.earthquake.radius);
        return;
    case EV_GRENADE_BLINK_WHILE_HOLDING:
        CG_GrenadeBlinkWhileHolding(cent);
        return;
    case EV_DETONATE:
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->detonateSound, weapDef->detonateSoundPlayer);
        return;
    case EV_NIGHTVISION_WEAR:
        // Without an animation for it there is no notetrack that plays the sound.
        if (isPlayerView && !weapDef->szXAnims[WEAP_ANIM_NIGHTVISION_WEAR][0])
            cgi.playSound(cg.nextSnap->ps.clientNum, cg.nextSnap->ps.origin, cgSounds.nightVisionOn);
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->nightVisionWearSound, weapDef->nightVisionWearSoundPlayer);
        return;
    case EV_NIGHTVISION_REMOVE:
        if (isPlayerView && !weapDef->szXAnims[WEAP_ANIM_NIGHTVISION_REMOVE][0])
            cgi.playSound(cg.nextSnap->ps.clientNum, cg.nextSnap->ps.origin, cgSounds.nightVisionOff);
        CG_PlayWeaponSound(entnum, isPlayerView, weapDef->nightVisionRemoveSound,
            weapDef->nightVisionRemoveSoundPlayer);
        return;
    case EV_OBITUARY:
        CG_Obituary(localClientNum, s);
        return;
    case EV_FOOTSTEP_SPRINT:
    case EV_FOOTSTEP_RUN:
    case EV_FOOTSTEP_WALK:
    case EV_FOOTSTEP_PRONE:
    case EV_FOOTSTEP_LADDER:
    case EV_JUMP:
        CG_FootstepEvent(entnum, event, eventParm, isPlayerView);
        return;
    case EV_MATERIAL_TIME:
        // The materials of the entity begin their animation now, or stop it. jb_mp_s: 0x10421990
        if (DObj_s *obj = CG_GetClientDObj(entnum))
            obj->materialTime = eventParm ? (uint32_t)cgi.milliseconds() : 0;
        return;
    default: // EV_BULLET and EV_PHYS_JITTER too: the DLL has no case for them
        CG_Error("Unknown event: '%s'", CG_GetEventName(event));
    }
}

// The new events of an entity. A temporary entity has one, its type. jb_mp_s: 0x104241C0
void CG_CheckEvents(int32_t localClientNum, centity_t *cent)
{
    entityState_t *s = &cent->nextState;
    if (s->eType > ET_EVENTS)
    {
        if (cent->previousEventSequence)
            return;
        cent->previousEventSequence = 1;
        CG_CalcEntityLerpPositions(localClientNum, cent);
        CG_EntityEvent(localClientNum, cent, s->eType - ET_EVENTS);
        return;
    }
    if (!s->eventSequence)
    {
        cent->previousEventSequence = 0;
        return;
    }
    if (cent->previousEventSequence > s->eventSequence + 64)
        cent->previousEventSequence -= 256;
    if (s->eventSequence - cent->previousEventSequence > MAX_EVENTS)
        cent->previousEventSequence = s->eventSequence - MAX_EVENTS;
    if (cent->previousEventSequence < s->eventSequence)
    {
        CG_CalcEntityLerpPositions(localClientNum, cent);
        const int32_t oldEventParm = s->eventParm;
        for (int32_t i = cent->previousEventSequence; i != s->eventSequence; ++i)
        {
            const int32_t slot = i & (MAX_EVENTS - 1);
            s->eventParm = s->eventParms[slot];
            CG_EntityEvent(localClientNum, cent, s->events[slot]);
        }
        s->eventParm = oldEventParm;
    }
    cent->previousEventSequence = s->eventSequence;
}

} // namespace qos
