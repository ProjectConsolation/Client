// What a player does with each command and each frame.

#include "g_dvars.h"
#include "g_local.h"

#include "bgame/bg_dvars.h"
#include "bgame/bg_math.h"
#include "bgame/bg_playertypes.h"
#include "bgame/bg_public.h"
#include "bgame/bg_weapons.h"
#include "xanim/xanim_math.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

constexpr uint32_t EF_CONNECTION_INTERRUPTED = 0x80; // my name: no command for a second
constexpr uint32_t EF_COMPASS_PING = 0x400000;       // my names
constexpr uint32_t EF_COMPASS_PING_SEEN = 0x800000;
constexpr uint32_t OTHER_FLAG_FOLLOWS = 0x2;         // he sees through another player
constexpr uint32_t OTHER_FLAG_PLAYS = 0x4;
constexpr uint32_t OTHER_FLAG_SPECTATOR = 0x8;
constexpr uint32_t OTHER_FLAG_CAN_CYCLE = 0x10;

// ---- small parts ----

// jb_mp_s: 0x101942D0
void G_SetClientContents(gentity_t *ent)
{
    const gclient_t &client = *ent->client;
    if (client.noclip || client.ufo || client.sess.sessionState == SESS_STATE_DEAD)
        ent->r.contents = 0;
    else
        ent->r.contents = CONTENTS_BODY;
}

// jb_mp_s: 0x10194270
bool GetFollowPlayerState(int32_t clientNum, playerState_t *ps)
{
    const playerState_t &from = g_clients[clientNum].ps;
    if (!(from.otherFlags & OTHER_FLAG_PLAYS))
        return false;
    *ps = from;
    memset(ps->hud.current, 0, sizeof(ps->hud.current));
    return true;
}

int32_t G_GetClientArchiveTime(int32_t clientNum)
{
    return g_clients[clientNum].sess.archiveTime;
}

void G_SetClientArchiveTime(int32_t clientNum, int32_t time)
{
    g_clients[clientNum].sess.archiveTime = time;
}

clientState_t *G_GetClientState(int32_t clientNum)
{
    return &g_clients[clientNum].sess.cs;
}

// The recoil of a shot, while the movement runs. jb_mp_s: 0x101943B0
void G_PlayerEvent(int32_t clientNum, int32_t event)
{
    if (event != EV_FIRE_WEAPON && event != EV_FIRE_WEAPON_LASTSHOT && event != EV_FIRE_WEAPON_MG42)
        return;
    float viewKick[3];
    BG_WeaponFireRecoil(&g_clients[clientNum].ps, g_clients[clientNum].vGunSpeed, viewKick);
}

// jb_mp_s: 0x10194AB0, 0x1020FDF0
static void G_SetEntityFromPlayer(gentity_t *ent)
{
    gi.playerStateToEntityState(&ent->client->ps, &ent->s, true, true);
    // The DLL also sets velocity, time and duration, but before the call, which clears them: with g_smoothClients on or
    // off, a player is only seen between two snapshots, never ahead of them.
    if (g_smoothClients.current.enabled)
        ent->s.lerp.pos.trType = TR_LINEAR_STOP;
}

// ---- touching ----

static void G_NotifyTouch(gentity_t *ent, gentity_t *other)
{
    Scr_AddEntity(other);
    Scr_Notify(ent, SL_FindString("touch"), 1);
}

// Who hears of it first depends on the caller.
static void G_TouchEntities(gentity_t *ent, gentity_t *other, bool otherFirst)
{
    if (g_scriptsRunning)
    {
        G_NotifyTouch(otherFirst ? other : ent, otherFirst ? ent : other);
        G_NotifyTouch(otherFirst ? ent : other, otherFirst ? other : ent);
    }
    if (const auto touch = entityHandlers[other->handler].touch)
        touch(other, ent, 1);
    if (const auto touch = entityHandlers[ent->handler].touch)
        touch(ent, other, 1);
}

// Triggers and items. jb_mp_s: 0x10194C00
void G_TouchTriggers(gentity_t *ent)
{
    constexpr uint32_t CONTENTS_TOUCHED = 0x405C0008;
    const playerState_t &ps = ent->client->ps;
    if (ps.pm_type > PM_NORMAL_LINKED)
        return;
    float mins[3];
    float maxs[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        mins[i] = ent->r.absmin[i] - 20.0f;
        maxs[i] = ent->r.absmax[i] + 20.0f;
    }
    int32_t list[MAX_GENTITIES];
    const int32_t count = CM_AreaEntities(mins, maxs, list, MAX_GENTITIES, CONTENTS_TOUCHED);

    Vec3Add(ps.origin, ent->r.mins, mins);
    Vec3Add(ps.origin, ent->r.maxs, maxs);
    // At least as high as wide.
    const float width = std::fmax(maxs[0] - mins[0], maxs[1] - mins[1]);
    const float height = maxs[2] - mins[2];
    if (width > height)
    {
        const float grow = (width - height) * 0.5f;
        mins[2] -= grow;
        maxs[2] += grow;
    }
    for (int32_t i = 0; i < count; ++i)
    {
        gentity_t *const hit = &g_entities[list[i]];
        if (!entityHandlers[hit->handler].touch && !entityHandlers[ent->handler].touch)
            continue;
        if (hit->s.eType == ET_ITEM ? BG_PlayerTouchesItem(&ps, &hit->s, level.time) : SV_EntityContact(mins, maxs, hit))
            G_TouchEntities(ent, hit, true);
    }
}

// What he ran into. jb_mp_s: 0x10195010
static void ClientImpacts(gentity_t *ent, const pmove_t &pm)
{
    for (int32_t i = 0; i < pm.numtouch; ++i)
    {
        int32_t first = 0;
        while (pm.touchents[first] != pm.touchents[i])
            ++first;
        if (first == i)
            G_TouchEntities(ent, &g_entities[pm.touchents[i]], false);
    }
}

// Two players in the same place push each other away. true: they do. jb_mp_s: 0x10194400
static bool StuckInClient(gentity_t *self)
{
    const auto isSolidPlayer = [](const gentity_t &ent) {
        return (ent.client->ps.otherFlags & OTHER_FLAG_PLAYS) && ent.client->sess.sessionState == SESS_STATE_PLAYING
            && (ent.r.contents == CONTENTS_BODY || ent.r.contents == CONTENTS_CORPSE);
    };
    if (!isSolidPlayer(*self))
        return false;
    gentity_t *hit = nullptr;
    for (int32_t i = 0; i < level.maxclients && !hit; ++i)
    {
        gentity_t &ent = g_entities[i];
        if (!ent.r.inuse || &ent == self || !isSolidPlayer(ent) || ent.health <= 0)
            continue;
        bool overlaps = true;
        for (int32_t j = 0; j < 3; ++j)
            overlaps &= ent.r.absmin[j] <= self->r.absmax[j] && self->r.absmin[j] <= ent.r.absmax[j];
        const float x = ent.r.currentOrigin[0] - self->r.currentOrigin[0];
        const float y = ent.r.currentOrigin[1] - self->r.currentOrigin[1];
        const float reach = ent.r.maxs[0] + self->r.maxs[0];
        if (overlaps && x * x + y * y <= reach * reach)
            hit = &ent;
    }
    if (!hit)
        return false;

    float dir[2] = { hit->r.currentOrigin[0] - self->r.currentOrigin[0] + G_crandom(),
        hit->r.currentOrigin[1] - self->r.currentOrigin[1] + G_crandom() };
    Vec2Normalize(dir);
    playerState_t &hitPs = hit->client->ps;
    playerState_t &selfPs = self->client->ps;
    const float ejectSpeed = (float)g_playerCollisionEjectSpeed.current.integer;
    float hitSpeed = Vec2Length(hitPs.velocity) > 0.0f ? ejectSpeed : 0.0f;
    float selfSpeed = Vec2Length(selfPs.velocity) > 0.0f ? ejectSpeed : 0.0f;
    if (hitSpeed < 0.0001f && selfSpeed < 0.0001f)
    {
        hitSpeed = (float)hitPs.speed;
        selfSpeed = (float)selfPs.speed;
    }
    hitPs.velocity[0] = hitSpeed * dir[0];
    hitPs.velocity[1] = hitSpeed * dir[1];
    hitPs.pm_time = 300;
    hitPs.pm_flags |= PMF_TIME_HARDLANDING;
    selfPs.velocity[0] = -selfSpeed * dir[0];
    selfPs.velocity[1] = -selfSpeed * dir[1];
    selfPs.pm_time = 300;
    selfPs.pm_flags |= PMF_TIME_HARDLANDING;
    return true;
}

// ---- events of the movement ----

// Throws back a live grenade. jb_mp_s: 0x101951B0
static void AttemptLiveGrenadePickup(gentity_t *ent)
{
    playerState_t &ps = ent->client->ps;
    gentity_t *const grenade = &g_entities[ps.cursorHintEntIndex];
    if (grenade->s.eType != ET_MISSILE)
        return;
    const WeaponDef *const weapDef = gi.getWeaponDef(grenade->s.index);
    if ((!weapDef->bCanThrowBack && !weapDef->bCanReclaim) || !(grenade->s.un2.anonymous & 0xFFFF)
        || !ps.throwBackGrenadeTimeLeft)
        return;
    const auto touch = entityHandlers[grenade->handler].touch;
    if (!touch)
        return;
    ps.throwBackGrenadeOwner = grenade->parent ? grenade->parent->s.number : ENTITYNUM_WORLD;
    ps.grenadeTimeLeft = ps.throwBackGrenadeTimeLeft;
    ps.offHandIndex = grenade->s.index;
    Scr_AddString(weapDef->szInternalName);
    Scr_Notify(ent, SL_FindString("grenade_pullback"), 1);
    touch(grenade, ent, 0);
}

// jb_mp_s: 0x101959E0
static void HandleClientEvent(gentity_t *ent, int32_t event, int32_t parm)
{
    gclient_t *const client = ent->client;
    switch (event)
    {
    case EV_EMPTY_OFFHAND:
    case EV_SWITCH_OFFHAND:
        if (client->ps.cursorHintEntIndex)
            AttemptLiveGrenadePickup(ent);
        return;
    case EV_RELOAD_START_NOTIFY:
        Scr_Notify(ent, SL_FindString("reload_start"), 0);
        return;
    case EV_RELOAD_ADDAMMO:
        Scr_Notify(ent, SL_FindString("reload"), 0);
        return;
    case EV_PULLBACK_WEAPON:
    case EV_PREP_OFFHAND:
        Scr_AddString(gi.getWeaponDef(parm)->szInternalName);
        Scr_Notify(ent, SL_FindString("grenade_pullback"), 1);
        return;
    case EV_FIRE_WEAPON:
    case EV_FIRE_WEAPON_LASTSHOT:
    case EV_FIRE_WEAPON_MG42:
        FireWeapon(ent, g_antilag.current.enabled ? client->lastServerTime : level.time);
        return;
    case EV_FIRE_MELEE:
        FireWeaponMelee(ent, level.time);
        return;
    case EV_USE_OFFHAND:
        G_UseOffHand(ent);
        return;
    case EV_GRENADE_SUICIDE:
        if (!(ent->flags & (FL_GODMODE | FL_DEMI_GODMODE)))
        {
            ent->health = 0;
            client->ps.stats[STAT_HEALTH] = 0;
            const int32_t ownerNum = client->ps.throwBackGrenadeOwner;
            if (ownerNum == ENTITYNUM_NONE)
            {
                player_die(ent, ent, ent, 100000, nullptr, MOD_SUICIDE, 0, nullptr, HITLOC_NONE, 0);
            }
            else
            {
                gentity_t *const owner = &g_entities[ownerNum];
                player_die(ent, owner, owner, 100000, nullptr, MOD_GRENADE, 0, nullptr, HITLOC_NONE, 0);
            }
        }
        return;
    case EV_DETONATE:
        Scr_Notify(ent, SL_FindString("detonate"), 0);
        return;
    default:
        break;
    }
    if (event < EV_LANDING_PAIN_DEFAULT || event > EV_LANDING_PAIN_METALGRATE || ent->s.eType != ET_PLAYER)
        return;
    const float fraction = parm < 100 ? (float)parm * 0.01f : 1.1f;
    if (fraction == 0.0f)
        return;
    const int32_t damage = (int32_t)((float)client->ps.stats[STAT_MAX_HEALTH] * fraction);
    G_Damage(ent, nullptr, nullptr, nullptr, nullptr, damage, 0, MOD_FALLING, -1, HITLOC_NONE, 0, 0, 0);
}

// jb_mp_s: 0x10195C30
static void ClientEvents(gentity_t *ent, int32_t oldEventSequence)
{
    const playerState_t &ps = ent->client->ps;
    oldEventSequence = std::max(oldEventSequence, ps.eventSequence - MAX_EVENTS);
    if (oldEventSequence > ps.eventSequence + 64)
        oldEventSequence -= 256; // the counter began again
    for (int32_t i = oldEventSequence; i < ps.eventSequence; ++i)
        HandleClientEvent(ent, ps.events[i & (MAX_EVENTS - 1)], ps.eventParms[i & (MAX_EVENTS - 1)]);
}

// ---- commands ----

// false: he was thrown out. jb_mp_s: 0x10195740
static bool ClientInactivityTimer(gclient_t *client)
{
    const int32_t clientNum = (int32_t)(client - g_clients);
    if (!g_inactivity.current.integer)
    {
        // When it is switched on he has a minute.
        client->inactivityTime = level.time + 60000;
        client->inactivityWarning = 0;
        return true;
    }
    const usercmd_t &cmd = client->sess.cmd;
    if (cmd.forwardmove || cmd.rightmove || (cmd.buttons & (BUTTON_ATTACK | BUTTON_JUMP)))
    {
        client->inactivityWarning = 0;
        client->inactivityTime = level.time + 1000 * g_inactivity.current.integer;
        return true;
    }
    if (client->sess.localClient)
        return true;
    if (level.time > client->inactivityTime)
    {
        gi.dropClient(clientNum, "GAME_DROPPEDFORINACTIVITY");
        return false;
    }
    if (level.time > client->inactivityTime - 10000 && !client->inactivityWarning)
    {
        client->inactivityWarning = 1;
        gi.sendServerCommand(clientNum, G_CMD_CAN_IGNORE, va("%c \"GAME_INACTIVEDROPWARNING\"", 'c'));
    }
    return true;
}

// jb_mp_s: 0x10195850
static void SpectatorThink(gentity_t *ent, const usercmd_t *cmd)
{
    gclient_t *const client = ent->client;
    client->oldbuttons = client->buttons;
    client->buttons = client->sess.cmd.buttons;
    client->buttonsSinceLastFrame |= client->buttons & ~client->oldbuttons;
    if (client->sess.forceSpectatorClient < 0 && client->spectatorClient >= 0
        && ((client->buttons ^ client->oldbuttons) & BUTTON_MELEE))
        StopFollowing(ent);
    if ((client->buttons & BUTTON_ATTACK) && !(client->oldbuttons & BUTTON_ATTACK))
        Cmd_FollowCycle_f(ent, 1);
    else if ((client->buttons & BUTTON_ADS) && !(client->oldbuttons & BUTTON_ADS))
        Cmd_FollowCycle_f(ent, -1);
    if (client->ps.otherFlags & OTHER_FLAG_FOLLOWS)
        return;
    client->ps.pm_type = PM_SPECTATOR;
    client->ps.speed = atoi(gi.dvarString("clientSideEffects")) ? 0 : 400;
    pmove_t pm;
    memset((void *)&pm, 0, sizeof(pm));
    pm.ps = &client->ps;
    pm.cmd = *cmd;
    pm.tracemask = MASK_SPECTATOR;
    pm.handler = PMOVE_HANDLER_SERVER;
    gi.Pmove(&pm);
    Vec3Copy(client->ps.origin, ent->r.currentOrigin);
    SV_UnlinkEntity(ent);
}

// The place that he picked on the map, in the world.
static void G_ConfirmLocation(gentity_t *ent, const usercmd_t *cmd)
{
    const double x = level.compassMapWorldSize[0] * (((double)cmd->rightmove + 128.0) / 255.0);
    const double y = level.compassMapWorldSize[1] * (((double)cmd->forwardmove + 128.0) / 255.0);
    const float place[3]
        = { (float)(level.compassNorth[1] * x + level.compassMapUpperLeft[0] - level.compassNorth[0] * y),
              (float)(level.compassMapUpperLeft[1] - level.compassNorth[0] * x - level.compassNorth[1] * y), 0.0f };
    Scr_AddVector(place);
    Scr_Notify(ent, SL_FindString("confirm_location"), 1);
}

// jb_mp_s: 0x10195C90
void ClientThink_real(gentity_t *ent, usercmd_t *cmd)
{
    gclient_t *const client = ent->client;
    playerState_t &ps = client->ps;
    if (client->sess.connected != CON_CONNECTED)
        return;
    cmd->serverTime = std::clamp(cmd->serverTime, level.time - 1000, level.time + 200);
    int32_t msec = cmd->serverTime - ps.commandTime;
    if (msec < 1 && ps.clientNum == ent->s.number)
        return;
    msec = std::min(msec, 200);
    if (client->bFrozen)
        ps.pm_flags |= PMF_FROZEN;
    else
        ps.pm_flags &= ~(uint32_t)PMF_FROZEN;
    if (cmd->playerType != ps.curPlayerType)
    {
        ps.curPlayerType = cmd->playerType;
        client->playerType = cmd->playerType;
        G_SetPlayerTypeHealth(ent);
    }
    ps.phoneMode = (phoneMode_t)cmd->phoneMode;

    if (client->sess.sessionState == SESS_STATE_INTERMISSION)
    {
        client->oldbuttons = client->buttons;
        client->buttons = client->sess.cmd.buttons;
        client->buttonsSinceLastFrame |= client->buttons & ~client->oldbuttons;
        return;
    }
    if (client->sess.sessionState == SESS_STATE_SPECTATOR)
    {
        SpectatorThink(ent, cmd);
        return;
    }
    if (!ClientInactivityTimer(client))
        return;

    constexpr uint32_t USE_BUTTONS = BUTTON_USE | BUTTON_USE_RELOAD;
    client->oldbuttons = client->buttons;
    if (!client->useButtonDone)
        client->oldbuttons &= ~USE_BUTTONS;
    client->buttons = client->sess.cmd.buttons;
    if (!(client->buttons & USE_BUTTONS))
        client->useButtonDone = 0;
    client->latched_buttons = client->buttons & ~client->oldbuttons;
    client->buttonsSinceLastFrame |= client->latched_buttons;
    if (ps.locationSelectionInfo)
    {
        if (client->buttonsSinceLastFrame & BUTTON_LOC_CONFIRM)
            G_ConfirmLocation(ent, cmd);
        else if (client->buttonsSinceLastFrame & BUTTON_LOC_CANCEL)
            Scr_Notify(ent, SL_FindString("cancel_location"), 0);
        constexpr uint32_t STANCE_BUTTONS = BUTTON_PRONE | BUTTON_CROUCH | BUTTON_TEMP_STANCE;
        client->buttons &= STANCE_BUTTONS;
        client->latched_buttons &= STANCE_BUTTONS;
        client->buttonsSinceLastFrame &= STANCE_BUTTONS;
    }

    const int32_t oldEventSequence = ps.eventSequence;
    pmove_t pm;
    memset((void *)&pm, 0, sizeof(pm));
    pm.ps = &ps;
    pm.cmd = *cmd;
    pm.oldcmd = client->sess.oldcmd;
    pm.tracemask = ps.pm_type >= PM_DEAD ? (int32_t)MASK_DEADSOLID : (int32_t)MASK_PLAYERSOLID;
    pm.handler = PMOVE_HANDLER_SERVER;
    Vec3Copy(ps.origin, client->oldOrigin);
    ps.speed = BG_GetPlayerSpeed(&ps);
    if (ps.shellshockTime + ps.shellshockDuration - level.time <= 0)
        ps.pm_flags &= ~(uint32_t)PMF_SHELLSHOCKED;
    float gunAngles[3];
    Vec3Copy(ps.viewangles, gunAngles);
    BG_CalculateWeaponMovement_Sway(&ps, msec, client->swayViewAngles, client->swayOffset, client->swayAngles, 1.0f);
    const WeaponDef *const weapDef = gi.getWeaponDef(ps.weapon);
    if (weapDef->aimDownSight && ps.fWeaponPosFrac != 0.0f && !weapDef->overlayReticle)
    {
        // Turned by angles that are always 0 in the DLL: only their range changes
        float axis[3][3];
        anim_math::AnglesToAxis(gunAngles, axis);
        G_AxisToAngles(axis, gunAngles);
    }
    client->fGunPitch = gunAngles[0];
    client->fGunYaw = gunAngles[1];

    gi.Pmove(&pm);

    if (ps.eventSequence != oldEventSequence)
    {
        ent->eventTime = level.time;
        ent->r.eventTime = level.time;
    }
    G_SetEntityFromPlayer(ent);
    Vec3Copy(ent->s.lerp.pos.trBase, ent->r.currentOrigin);
    Vec3Copy(pm.mins, ent->r.mins);
    Vec3Copy(pm.maxs, ent->r.maxs);
    ClientEvents(ent, oldEventSequence);
    SV_LinkEntity(ent);
    Vec3Copy(ps.origin, ent->r.currentOrigin);
    ent->r.currentAngles[0] = 0.0f;
    ent->r.currentAngles[1] = ps.viewangles[1];
    ent->r.currentAngles[2] = 0.0f;
    ClientImpacts(ent, pm);
    if (ps.eventSequence != oldEventSequence)
        ent->eventTime = level.time;
    Player_UpdateActivate(ent);
}

// A command came from the client. jb_mp_s: 0x10196EC0
void ClientThink(int32_t clientNum)
{
    bgs_t *const savedBgs = bgs;
    bgs = &level_bgs;
    gentity_t *const ent = &g_entities[clientNum];
    clientSession_t &sess = ent->client->sess;
    sess.oldcmd = sess.cmd;
    gi.getUsercmd(clientNum, &sess.cmd);
    ent->client->lastCmdTime = level.time;
    if (!g_synchronousClients.current.enabled)
        ClientThink_real(ent, &sess.cmd);
    bgs = savedBgs;
}

// jb_mp_s: 0x10196CA0
void G_RunClient(gentity_t *ent)
{
    gclient_t *const client = ent->client;
    if (g_synchronousClients.current.enabled)
    {
        client->sess.cmd.serverTime = level.time;
        ClientThink_real(ent, &client->sess.cmd);
    }
    if (client->noclip)
        return;
    playerState_t &ps = client->ps;
    if (!ent->tagInfo)
    {
        if (ps.pm_type == PM_NORMAL_LINKED)
            ps.pm_type = PM_NORMAL;
        else if (ps.pm_type == PM_DEAD_LINKED)
            ps.pm_type = PM_DEAD;
        return;
    }
    ps.pm_type = client->sess.sessionState == SESS_STATE_DEAD ? PM_DEAD_LINKED : PM_NORMAL_LINKED;
    float parentAxis[4][3];
    G_CalcTagParentAxis(ent, parentAxis);
    const float *const offset = ent->tagInfo->axis[3];
    float origin[3];
    for (int32_t i = 0; i < 3; ++i)
        origin[i] = offset[0] * parentAxis[0][i] + offset[1] * parentAxis[1][i] + offset[2] * parentAxis[2][i]
            + parentAxis[3][i];
    G_SetOrigin(ent, origin);
    G_SetAngle(ent, ent->r.currentAngles);
    trajectory_t &pos = ent->s.lerp.pos;
    trajectory_t &apos = ent->s.lerp.apos;
    pos.trType = TR_INTERPOLATE;
    pos.trTime = 0;
    pos.trDuration = 0;
    Vec3Clear(pos.trDelta);
    apos.trType = TR_INTERPOLATE;
    apos.trTime = 0;
    apos.trDuration = 0;
    Vec3Clear(apos.trDelta);
    SV_LinkEntity(ent);
    Vec3Copy(ent->r.currentOrigin, ps.origin);
}

// ---- the end of the frame ----

// The view shakes from the damage of this frame. jb_mp_s: 0x10194810
static void P_DamageFeedback(gentity_t *ent)
{
    gclient_t *const client = ent->client;
    playerState_t &ps = client->ps;
    if (ps.pm_type >= PM_DEAD)
        return;
    ps.damageCount = 0;
    if (client->damage_blood <= 0 || client->sess.maxHealth <= 0)
        return;
    const int32_t percent = std::min(100 * client->damage_blood / client->sess.maxHealth, 127);
    ps.aimSpreadScale = std::fmin(ps.aimSpreadScale + (float)percent, 255.0f);
    const float kick
        = std::fmin(std::fmax(bgv.bg_viewKickScale.value * (float)percent, bgv.bg_viewKickMin.value), bgv.bg_viewKickMax.value);
    if (client->damage_fromWorld)
    {
        client->v_dmg_roll = 0.0f;
        client->v_dmg_pitch = -kick;
        ps.damagePitch = 255;
        ps.damageYaw = 255;
        client->damage_fromWorld = 0;
    }
    else
    {
        float angles[3];
        float forward[3];
        float right[3];
        vectoangles(client->damage_from, angles);
        AngleVectors(ps.viewangles, forward, right, nullptr);
        client->v_dmg_roll = Vec3Dot(client->damage_from, right) * kick;
        client->v_dmg_pitch = Vec3Dot(client->damage_from, forward) * kick;
        ps.damagePitch = (int32_t)(angles[0] / 360.0 * 256.0);
        ps.damageYaw = (int32_t)(angles[1] / 360.0 * 256.0);
    }
    ++ps.damageEvent;
    client->damageTime = level.time - 20;
    ps.damageCount = percent;
    client->damage_blood = 0;
}

// The place of one player who is not in the snapshot, for the compass. 0: none. In turns. jb_mp_s: 0x10413CC0
static int32_t G_GetCompassPlayerInfo(const gentity_t *ent, int32_t lastEntityNum, const float *origin)
{
    const team_t team = ent->client->sess.cs.team;
    if (team == TEAM_SPECTATOR)
        return 0;
    const bool showEnemies = atoi(gi.dvarString("g_compassShowEnemies")) || level.teamHasRadar[team];
    if (team == TEAM_FREE && !showEnemies)
        return 0;
    const int32_t start = lastEntityNum == ENTITYNUM_NONE ? 0 : lastEntityNum + 1;
    const gentity_t *found = nullptr;
    for (int32_t i = 0; i < com_playerSlots && !found; ++i)
    {
        const gentity_t &other = g_entities[(i + start) % com_playerSlots];
        if (other.r.inuse && other.client && other.client->sess.sessionState == SESS_STATE_PLAYING
            && (other.client->sess.cs.team == team || showEnemies) && &other != ent
            && !gi.inSnapshot(origin, other.s.number))
            found = &other;
    }
    if (!found)
        return 0;
    int32_t x = (int32_t)((double)(found->r.currentOrigin[0] - origin[0]) + 0.5);
    int32_t y = (int32_t)((double)(found->r.currentOrigin[1] - origin[1]) + 0.5);
    const auto scaleFor = [](int32_t value) {
        return value > 1024 ? 1024.0f / (float)value : value < -1022 ? -1022.0f / (float)value : 1.0f;
    };
    const float scaleX = scaleFor(x);
    const float scaleY = scaleFor(y);
    if (scaleX < 1.0f || scaleY < 1.0f)
    {
        if (scaleY > scaleX)
            y = (int32_t)((double)y * scaleX);
        else if (scaleX > scaleY)
            x = (int32_t)((double)x * scaleY);
    }
    x = std::clamp(x, -1022, 1024);
    y = std::clamp(y, -1022, 1024);
    return (found->s.number & 0x3F) | ((((x + 2) / 4 + 255) << 6) & 0x7FC0) | ((((y + 2) / 4 + 255) << 15) & 0xFF8000)
        | (int32_t)((uint32_t)(int32_t)(found->r.currentAngles[1] * 0.7111111283302307) << 24);
}

// jb_mp_s: 0x10195270
static void IntermissionClientEndFrame(gentity_t *ent)
{
    playerState_t &ps = ent->client->ps;
    ent->r.svFlags = (uint8_t)((ent->r.svFlags & ~(SVF_NOCLIENT | SVF_BODY)) | SVF_NOCLIENT);
    ent->takedamage = false;
    ent->r.contents = 0;
    ps.otherFlags &= ~(OTHER_FLAG_PLAYS | OTHER_FLAG_SPECTATOR | OTHER_FLAG_CAN_CYCLE);
    ps.eFlags &= ~(uint32_t)(EF_IN_MENU | EF_FIRING);
    ps.pm_type = PM_INTERMISSION;
    ps.viewmodelIndex = 0;
    ent->s.eType = ET_INVISIBLE;
    gi.setConfigstring(4, va("%i", level.teamScores[TEAM_AXIS]));
    gi.setConfigstring(5, va("%i", level.teamScores[TEAM_ALLIES]));
}

// Watching a player: his state, also from some time ago, becomes that of the watcher. jb_mp_s: 0x10195570
static void SpectatorClientEndFrame(gentity_t *ent)
{
    gclient_t *const client = ent->client;
    playerState_t &ps = client->ps;
    ent->r.svFlags = (uint8_t)((ent->r.svFlags & ~(SVF_NOCLIENT | SVF_BODY)) | SVF_NOCLIENT);
    ent->takedamage = false;
    ent->r.contents = 0;
    ent->s.eType = ET_INVISIBLE;
    ps.otherFlags &= ~OTHER_FLAG_PLAYS;
    ps.viewmodelIndex = 0;
    client->fGunPitch = 0.0f;
    client->fGunYaw = 0.0f;

    static playerState_t followedPs;
    static clientState_t followedCs;
    bool found = false;
    if (client->sess.forceSpectatorClient >= 0)
    {
        client->spectatorClient = client->sess.forceSpectatorClient;
        for (;;)
        {
            client->sess.archiveTime = std::max(client->sess.archiveTime, 0);
            found = gi.getArchivedClientInfo(
                client->sess.forceSpectatorClient, &client->sess.archiveTime, &followedPs, &followedCs);
            if (found)
                break;
            if (!client->sess.archiveTime)
            {
                client->sess.forceSpectatorClient = -1;
                client->spectatorClient = -1;
                break;
            }
            client->sess.archiveTime -= 50;
        }
    }
    if (!found && client->spectatorClient >= 0)
        found = gi.getArchivedClientInfo(
            client->spectatorClient, &client->sess.archiveTime, &followedPs, &followedCs);
    if (!found)
    {
        StopFollowing(ent);
        ps.otherFlags = (ps.otherFlags & ~(OTHER_FLAG_SPECTATOR | OTHER_FLAG_CAN_CYCLE)) | OTHER_FLAG_SPECTATOR;
        return;
    }
    const uint32_t flags = (followedPs.eFlags & ~(uint32_t)EF_VOTED) | (ps.eFlags & EF_VOTED);
    ps = followedPs;
    HudElem_UpdateClient(client, ent->s.number, HUDELEM_UPDATE_CURRENT);
    ps.eFlags = flags;
    ps.otherFlags = (ps.otherFlags & ~(OTHER_FLAG_FOLLOWS | OTHER_FLAG_PLAYS)) | OTHER_FLAG_FOLLOWS;
    if (client->sess.forceSpectatorClient < 0)
        ps.otherFlags |= OTHER_FLAG_SPECTATOR | OTHER_FLAG_CAN_CYCLE;
    else
        ps.otherFlags &= ~(OTHER_FLAG_SPECTATOR | OTHER_FLAG_CAN_CYCLE);
}

// Of a player who is in the game.
static void PlayingClientEndFrame(gentity_t *ent, bool modelChanged)
{
    gclient_t *const client = ent->client;
    playerState_t &ps = client->ps;
    ent->takedamage = true;
    ent->r.svFlags = (uint8_t)((ent->r.svFlags & ~SVF_NOCLIENT) | SVF_BODY);
    ps.otherFlags = (ps.otherFlags & ~(OTHER_FLAG_SPECTATOR | OTHER_FLAG_CAN_CYCLE)) | OTHER_FLAG_PLAYS;
    ps.viewmodelIndex = client->sess.viewmodelIndex;
    G_SetClientContents(ent);
    client->dropWeaponTime = 0;
    if (client->compassPingTime <= level.time)
        ps.eFlags &= ~EF_COMPASS_PING;
    if (client->noclip)
    {
        ps.pm_type = PM_NOCLIP;
    }
    else if (client->ufo)
    {
        ps.pm_type = PM_UFO;
    }
    else if (client->sess.sessionState == SESS_STATE_DEAD)
    {
        ps.pm_type = ent->tagInfo ? PM_DEAD_LINKED : PM_DEAD;
        ent->r.svFlags = (uint8_t)((ent->r.svFlags & ~(SVF_NOCLIENT | SVF_BODY)) | SVF_NOCLIENT);
        ent->takedamage = false;
    }
    else if (client->unknown_34B4[0])
    {
        ps.pm_type = PM_LASTSTAND;
    }
    else
    {
        ps.pm_type = ent->tagInfo ? PM_NORMAL_LINKED : PM_NORMAL;
    }
    ps.speed = BG_GetPlayerSpeed(&ps);
    client->currentAimSpreadScale = ps.aimSpreadScale / 255.0f;
    Player_UpdateLookAtEntity(ent);
    Player_UpdateCursorHints(ent);
    P_DamageFeedback(ent);
    if (level.time - client->lastCmdTime > 1000)
        ent->s.lerp.eFlags |= EF_CONNECTION_INTERRUPTED;
    else
        ent->s.lerp.eFlags &= ~EF_CONNECTION_INTERRUPTED;
    ps.stats[STAT_HEALTH] = ent->health;
    ps.radarEnabled = level.teamHasRadar[client->sess.cs.team];
    ps.loopSound = ent->s.loopSound;
    G_SetEntityFromPlayer(ent);
    if (ent->health > 0 && StuckInClient(ent))
        ent->r.contents = CONTENTS_CORPSE;

    float viewOrigin[3];
    G_GetPlayerViewOrigin(&ps, viewOrigin);
    ps.iCompassPlayerInfo = G_GetCompassPlayerInfo(ent, client->iLastCompassPlayerInfoEnt, viewOrigin);
    if (ps.iCompassPlayerInfo)
    {
        client->iLastCompassPlayerInfoEnt = ps.iCompassPlayerInfo & 0x3F;
        if (g_entities[client->iLastCompassPlayerInfoEnt].s.lerp.eFlags & EF_COMPASS_PING)
            ps.eFlags |= EF_COMPASS_PING_SEEN;
        else
            ps.eFlags &= ~EF_COMPASS_PING_SEEN;
    }
    else
    {
        client->iLastCompassPlayerInfoEnt = ENTITYNUM_NONE;
    }
    if (ent->s.eType != ET_PLAYER)
        return;
    ent->handler = ent->health > 0 ? ENT_HANDLER_CLIENT : ENT_HANDLER_CLIENT_DEAD;
    G_UpdatePlayerModel(ent, modelChanged);
    if ((ps.otherFlags & OTHER_FLAG_PLAYS) && (ps.eFlags & EF_TURRET_ACTIVE))
        turret_think_client(ent);
}

// jb_mp_s: 0x10196700
void ClientEndFrame(gentity_t *ent)
{
    gclient_t *const client = ent->client;
    playerState_t &ps = client->ps;
    ps.deltaTime = 0;
    ps.gravity = (int32_t)g_gravity.current.value;
    ps.moveSpeedScaleMultiplier = client->sess.moveSpeedScaleMultiplier;
    const bool modelChanged = G_UpdateClientInfo(ent);
    if (client->sess.connected == CON_CONNECTED)
    {
        if (client->sess.sessionState == SESS_STATE_INTERMISSION)
        {
            IntermissionClientEndFrame(ent);
        }
        else if (client->sess.sessionState == SESS_STATE_SPECTATOR)
        {
            SpectatorClientEndFrame(ent);
        }
        else if (ps.clientNum != ent->s.number)
        {
            // He has the state of the one he watched: he starts in that place.
            const float origin[3] = { (float)(int32_t)ps.origin[0], (float)(int32_t)ps.origin[1],
                (float)(int32_t)ps.origin[2] };
            float angles[3];
            Vec3Copy(ps.viewangles, angles);
            ClientSpawn(ent, origin, angles);
        }
        else
        {
            PlayingClientEndFrame(ent, modelChanged);
        }
    }
    client->buttonsSinceLastFrame = 0;
}

} // namespace qos
