// The life of a game: start, frames, end.

#include "g_dvars.h"
#include "g_local.h"
#include "g_public.h"

#include "DynEntity/dynentity.h"
#include "bgame/bg_math.h"
#include "bgame/bg_playertypes.h"
#include "bgame/bg_public.h"
#include "ik/ik.h"
#include "server/net_host.h"
#include "xanim/xanim.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

level_locals_t level; // 0x11A34458
bool g_scriptsRunning;
static bool s_logEnabled;

constexpr uint32_t EF_FREE_AT_TIME2 = 0x10000;
constexpr int32_t EVENT_VALID_MSEC = 300;

// ---- text ----

const char *va(const char *fmt, ...)
{
    static char buffers[4][1024];
    static int32_t next;
    char *const buffer = buffers[next++ & 3];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffers[0]), fmt, args);
    va_end(args);
    return buffer;
}

void G_Error(const char *fmt, ...)
{
    char text[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    gi.error(text);
    abort(); // it must not come back
}

void G_Printf(const char *fmt, ...)
{
    char text[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    gi.print(15, text);
}

void G_PrintWarning(const char *fmt, ...)
{
    char text[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    gi.printWarning(15, text);
}

// jb_mp_s: 0x101AA340
void G_LogPrintf(const char *fmt, ...)
{
    if (!s_logEnabled)
        return;
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    char line[1100];
    const int32_t seconds = level.time / 1000;
    snprintf(line, sizeof(line), "%3i:%i%i %s", seconds / 60, seconds % 60 / 10, seconds % 60 % 10, text);
    gi.logWrite(line);
}

// ---- the functions of the entities ----

static void Touch_Nothing(gentity_t *, gentity_t *, gentity_t *)
{
}

static void G_FreeEntityThink(gentity_t *ent)
{
    G_FreeEntity(ent);
}

// jb_mp_s: 0x1015CF30
static void G_PlayerCloneThink(gentity_t *ent)
{
    ent->s.lerp.eFlags &= ~0x80000u;
    ent->r.contents = CONTENTS_CORPSE;
    ent->r.svFlags = 0;
}

static void Vehicle_NotWritten(gentity_t *)
{
    G_Error("SUQOS: vehicles are not written yet (0x1016D000, 0x10184B80)");
}

// By entityHandlerIndex_t. jb_mp_s: 0x10554600
const entityHandler_t entityHandlers[ENT_HANDLER_COUNT] = {
    {},
    { .touch = Touch_Multi },
    { .use = hurt_use },
    { .touch = hurt_touch, .use = hurt_use },
    { .use = Use_trigger_damage, .pain = Pain_trigger_damage, .die = Die_trigger_damage },
    { .reached = Reached_ScriptMover, .blocked = Blocked_ScriptMover },
    { .reached = Reached_ScriptMover },
    { .think = G_ExplodeMissile,
        .touch = Touch_Item_Auto,
        .methodOfDeath = MOD_GRENADE,
        .splashMethodOfDeath = MOD_GRENADE_SPLASH },
    { .think = G_TimedObjectThink },
    { .think = G_ExplodeMissile, .methodOfDeath = MOD_PROJECTILE, .splashMethodOfDeath = MOD_PROJECTILE_SPLASH },
    { .die = player_die, .controller = G_PlayerController },
    { .die = player_die },
    { .controller = G_PlayerController },
    { .think = G_PlayerCloneThink },
    { .think = turret_think_init, .use = turret_use, .controller = turret_controller },
    { .think = turret_think, .use = turret_use, .controller = turret_controller },
    { .think = DroppedItemClearOwner, .touch = Touch_Item_Auto },
    { .think = FinishSpawningItem, .touch = Touch_Item_Auto },
    { .touch = Touch_Item_Auto },
    { .use = Touch_Nothing },
    { .reached = Reached_ScriptMover },
    { .think = G_FreeEntityThink },
    { .think = Vehicle_NotWritten },
    { .think = Vehicle_NotWritten },
};

// jb_mp_s: 0x101ABF50
void G_RunThink(gentity_t *ent)
{
    if (ent->nextthink <= 0 || ent->nextthink > level.time)
        return;
    ent->nextthink = 0;
    const auto think = entityHandlers[ent->handler].think;
    if (!think)
        G_Error("\x15NULL ent->think");
    think(ent);
}

// ---- start and end ----

// jb_mp_s: 0x101ACA10
void G_InitGame(int32_t levelTime, uint32_t randomSeed, bool restart, bool savepersist)
{
    G_Printf("------- Game Initialization -------\n");
    G_Printf("gamename: %s\n", "James Bond");
    G_Printf("gamedate: %s\n", "Oct 15 2008");

    level = {};
    level.initializing = 1;
    level.time = levelTime;
    level.startTime = levelTime;
    level.currentEntityThink = -1;
    level.scriptPrintChannel = 24;
    srand(randomSeed);
    Scr_SetRandomSeed(randomSeed);
    GScr_LoadConsts();
    bgs = &level_bgs;
    if (!restart || !savepersist)
        G_RegisterDvars();
    G_ProcessIPBans();
    G_SetupWeaponDef();

    const bool wantsLog = g_log.current.string && *g_log.current.string;
    s_logEnabled = wantsLog && gi.logOpen(g_log.current.string);
    if (s_logEnabled)
    {
        G_LogPrintf("------------------------------------------------------------\n");
        G_LogPrintf("InitGame: %s\n", Dvar_InfoString((uint16_t)(NET_DVAR_SERVERINFO | NET_DVAR_SCRIPTINFO)));
    }
    else if (wantsLog)
    {
        G_PrintWarning("WARNING: Couldn't open logfile: %s\n", g_log.current.string);
    }
    else
    {
        G_Printf("Not logging to disk.\n");
    }

    if (!restart)
        GScr_LoadScripts();
    G_InitBgs(restart);

    char mapWinner[MAX_INFO_STRING];
    Net_StrCpy(mapWinner, gi.getConfigstring(CS_MULTI_MAPWINNER));
    Info_SetValueForKey(mapWinner, "winner", "0");
    gi.setConfigstring(CS_MULTI_MAPWINNER, mapWinner);

    memset((void *)g_entities, 0, sizeof(g_entities));
    level.gentities = g_entities;
    level.gentitySize = sizeof(gentity_t);
    level.maxclients = std::clamp(atoi(gi.dvarString("sv_maxclients")), 1, com_playerSlots);
    memset((void *)g_clients, 0, sizeof(g_clients));
    level.clients = g_clients;
    for (int32_t i = 0; i < level.maxclients; ++i)
        g_entities[i].client = &g_clients[i];
    level.num_entities = com_playerSlots + com_corpseSlots;
    level.firstFreeEnt = nullptr;
    level.lastFreeEnt = nullptr;

    BG_LoadPlayerTypes();
    for (int32_t i = 0; i < level.maxclients; ++i)
        g_clients[i].ps.curPlayerType = 1;
    gi.locateGameData();
    G_ConnectCollision();
    G_ParseHitLocDmgTable();
    G_InitTurrets();
    DynEntSv_InitEntities();
    G_InitCustomCameras();
    G_SpawnEntitiesFromString();
    G_setfog("0");
    G_InitObjectives();
    Missile_InitAttractors();
    gi.setConfigstring(CS_REDCROSSHAIRS, va("%i", g_redCrosshairs.current.enabled ? 1 : 0));

    Scr_FreeEntityList();
    G_Printf("-----------------------------------\n");
    Scr_InitSystem();
    g_scriptsRunning = true;
    Scr_SetLoading(true);
    Scr_AllocGameVariable();
    GScr_RunCustomScripts(true);
    G_LoadStructs();
    Scr_LoadGameType();
    Scr_LoadLevel();
    Scr_StartupGameType();
    for (corpseInfo_t &corpse : g_scr_data.playerCorpseInfo)
        corpse.entnum = -1;

    bgs = nullptr;
    GScr_RunCustomScripts(false);
    level.initializing = 0;
    SaveRegisteredWeapons();
    SaveRegisteredItems();
}

// jb_mp_s: 0x101AB0B0
void G_ShutdownGame(bool freeScripts)
{
    G_Printf("==== ShutdownGame (%d) ====\n", freeScripts ? 1 : 0);
    if (s_logEnabled)
    {
        G_LogPrintf("ShutdownGame:\n");
        G_LogPrintf("------------------------------------------------------------\n");
        gi.logClose();
        s_logEnabled = false;
    }
    bgs = nullptr;
    G_ShutdownBgs();
    G_FreeEntities();
    HudElem_DestroyAll();
    if (g_scriptsRunning && !level.savepersist)
        gi.freeClientScriptPers();
    Scr_FreeEntityList();
    if (g_scriptsRunning)
    {
        Scr_ShutdownSystem();
        if (!level.savepersist)
            Scr_FreeGameVariable();
        g_scriptsRunning = false;
    }
    IK_Shutdown(); // the client game's states go too
    if (freeScripts)
    {
        GScr_FreeScripts();
        Scr_FreeScripts();
    }
}

// jb_mp_s: 0x101AA440
void ExitLevel()
{
    gi.addCommand("map_rotate\n");
    level.teamScores[TEAM_AXIS] = 0;
    level.teamScores[TEAM_ALLIES] = 0;
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        clientSession_t &sess = g_clients[i].sess;
        if (sess.connected == CON_CONNECTED)
        {
            sess.score = 0;
            sess.connected = CON_CONNECTING; // so that the scripts of the next map see a new connection
        }
    }
    G_LogPrintf("ExitLevel: executed\n");
}

// Players who connect are last, then spectators; the others by score. jb_mp_s: 0x101AA090
static int SortRanks(const void *a, const void *b)
{
    const clientSession_t &first = g_clients[*(const int32_t *)a].sess;
    const clientSession_t &second = g_clients[*(const int32_t *)b].sess;
    const bool firstConnects = first.connected == CON_CONNECTING;
    const bool secondConnects = second.connected == CON_CONNECTING;
    if (firstConnects != secondConnects)
        return firstConnects ? 1 : -1;
    const bool firstWatches = first.cs.team == TEAM_SPECTATOR;
    const bool secondWatches = second.cs.team == TEAM_SPECTATOR;
    if (firstWatches != secondWatches)
        return firstWatches ? 1 : -1;
    if (firstWatches)
        return *(const int32_t *)a < *(const int32_t *)b ? -1 : 1;
    if (first.score != second.score)
        return first.score > second.score ? -1 : 1;
    if (first.deaths != second.deaths)
        return first.deaths < second.deaths ? -1 : 1;
    return 0;
}

// jb_mp_s: 0x101AA270
void CalculateRanks()
{
    level.numConnectedClients = 0;
    level.numVotingClients = 0;
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        const clientSession_t &sess = g_clients[i].sess;
        if (sess.connected == CON_DISCONNECTED)
            continue;
        level.sortedClients[level.numConnectedClients++] = i;
        if (sess.cs.team != TEAM_SPECTATOR && sess.connected == CON_CONNECTED)
            ++level.numVotingClients;
    }
    qsort(level.sortedClients, (size_t)level.numConnectedClients, sizeof(level.sortedClients[0]), SortRanks);
    level.bUpdateScoresForIntermission = 1;
}

// ---- what every client gets ----

void G_InitObjectives()
{
    for (objective_t &objective : level.objectives)
    {
        objective = {};
        objective.entNum = ENTITYNUM_NONE;
    }
}

// jb_mp_s: 0x101A9FE0
void G_UpdateObjectiveToClients()
{
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        if (!g_entities[i].r.inuse)
            continue;
        gclient_t &client = g_clients[i];
        for (int32_t j = 0; j < MAX_OBJECTIVES; ++j)
        {
            const objective_t &objective = level.objectives[j];
            if (objective.state != OBJST_EMPTY && (!objective.teamNum || objective.teamNum == client.sess.cs.team))
                client.ps.objective[j] = objective;
            else
                client.ps.objective[j].state = OBJST_EMPTY;
        }
    }
}

// jb_mp_s: 0x101AAD10
void SendScoreboardMessageToAllIntermissionClients()
{
    if (!level.bUpdateScoresForIntermission)
        return;
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        if (g_clients[i].sess.connected == CON_CONNECTED && g_clients[i].ps.pm_type == PM_INTERMISSION)
            SendScoreboard(&g_entities[i]);
    }
    level.bUpdateScoresForIntermission = 0;
}

// Whom a player aims at, for the name and the red crosshair. jb_mp_s: 0x1015CAD0
static void G_UpdateIdentClient(gentity_t *ent)
{
    gclient_t *const client = ent->client;
    int32_t &ident = client->ps.stats[STAT_IDENT_CLIENT_NUM];
    ident = -1;
    if (!g_redCrosshairs.current.enabled)
        return;
    const bool isPlaying = client->sess.sessionState == SESS_STATE_PLAYING;
    if (isPlaying && client->sess.cs.team == TEAM_FREE)
        return;
    float start[3];
    float end[3];
    float forward[3];
    G_GetPlayerViewOrigin(&client->ps, start);
    AngleVectors(client->ps.viewangles, forward, nullptr, nullptr);
    if (!isPlaying && client->ps.viewHeightCurrent < 8.0f)
        start[2] += 8.0f - client->ps.viewHeightCurrent;
    Vec3Mad(start, 8192.0, forward, end);
    trace_t trace;
    G_TraceCapsule(&trace, start, vec3_origin, vec3_origin, end, client->ps.clientNum, 0x2000001);
    if (trace.hitType == TRACE_HITTYPE_ENTITY && trace.hitId < com_playerSlots && g_entities[trace.hitId].client)
        ident = trace.hitId;
}

// jb_mp_s: 0x1015CE40
static void G_UpdateIdentClients()
{
    if (level.time - level.lastTeammateHealthTime <= 0)
        return;
    level.lastTeammateHealthTime = level.time;
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        if (g_entities[i].r.inuse && !(g_clients[i].ps.otherFlags & 2))
            G_UpdateIdentClient(&g_entities[i]);
    }
}

// ---- the frame ----

// "trigger" to the scripts, once for each trigger, then the scripts run, until all are told.
static void G_RunTriggers()
{
    memcpy(level.currentTriggerList, level.pendingTriggerList,
        sizeof(trigger_info_t) * (size_t)level.pendingTriggerListSize);
    level.currentTriggerListSize = level.pendingTriggerListSize;
    level.pendingTriggerListSize = 0;

    static int32_t notifiedPass[MAX_GENTITIES];
    memset(notifiedPass, 0, sizeof(notifiedPass));
    bool more = true;
    for (int32_t pass = 1; more; ++pass)
    {
        more = false;
        for (int32_t i = 0; i < level.currentTriggerListSize;)
        {
            trigger_info_t &info = level.currentTriggerList[i];
            gentity_t &ent = g_entities[info.entnum];
            const gentity_t &other = g_entities[info.otherEntnum];
            if (ent.useCount == info.useCount && other.useCount == info.otherUseCount)
            {
                if (notifiedPass[info.entnum] == pass)
                {
                    more = true;
                    ++i;
                    continue;
                }
                notifiedPass[info.entnum] = pass;
                Scr_AddEntity(&other);
                Scr_Notify(&ent, SL_FindString("trigger"), 1);
            }
            info = level.currentTriggerList[--level.currentTriggerListSize];
        }
        Scr_RunCurrentThreads();
    }
}

// What a player did since the last frame. jb_mp_s: 0x101AAEE0
static void G_ClientDoPerFrameNotifies(gentity_t *ent)
{
    gclient_t *const client = ent->client;
    playerState_t &ps = client->ps;
    if (ps.weapon != client->lastWeapon)
    {
        Scr_AddString(gi.getWeaponDef(ps.weapon)->szInternalName);
        Scr_Notify(ent, SL_FindString("weapon_change"), 1);
        client->lastWeapon = ps.weapon;
    }
    const bool firing = ps.weaponstate == WEAPON_FIRING && ps.pm_type < PM_DEAD;
    if (firing != client->previouslyFiring)
    {
        Scr_Notify(ent, SL_FindString(firing ? "begin_firing" : "end_firing"), 0);
        client->previouslyFiring = firing;
    }
    const bool nightVision = (ps.weapFlags & PWF_NIGHTVISION_ON) != 0;
    if (nightVision != client->previouslyUsingNightVision)
    {
        client->previouslyUsingNightVision = nightVision;
        Scr_Notify(ent, SL_FindString(nightVision ? "night_vision_on" : "night_vision_off"), 0);
    }
    if (!ps.curPlayerType)
        ps.curPlayerType = 1;
}

// jb_mp_s: 0x101ABED0
static void G_UpdateAnimNotifies(gentity_t *ent)
{
    while (ent->r.inuse && !(ent->flags & FL_NO_AUTO_ANIM_UPDATE))
    {
        DObj_s *const obj = G_GetEntDObj(ent);
        if (!obj || !DObjUpdateServerInfo(obj, (float)level.frametime * 0.001f))
            return;
        Scr_RunCurrentThreads();
    }
}

// jb_mp_s: 0x101AC1F0
void G_RunFrameForEntity(gentity_t *ent)
{
    if (ent->processedFrame == level.framenum)
        return;
    ent->processedFrame = level.framenum;
    if (ent->tagInfo)
        G_RunFrameForEntity(ent->tagInfo->parent);

    LoopSound &loopSound = ent->s.loopSound;
    if (loopSound.soundAlias && (int16_t)loopSound.fadeTime < 0)
    {
        // Negative: it fades out.
        const int16_t left = (int16_t)(level.time + (int16_t)loopSound.fadeTime - level.previousTime);
        loopSound.fadeTime = (uint16_t)left;
        if (left >= 0)
            loopSound = {};
    }
    if ((ent->s.lerp.eFlags & EF_FREE_AT_TIME2) && level.time > ent->s.time2)
    {
        G_FreeEntity(ent);
        return;
    }
    if (level.time - ent->eventTime > EVENT_VALID_MSEC)
    {
        if (ent->freeAfterEvent)
        {
            G_FreeEntity(ent);
            return;
        }
        if (ent->unlinkAfterEvent)
        {
            ent->unlinkAfterEvent = 0;
            SV_UnlinkEntity(ent);
        }
    }
    if (ent->freeAfterEvent)
        return;

    switch (ent->s.eType)
    {
    case ET_MISSILE:
        G_RunMissile(ent);
        return;
    case ET_ITEM:
        if (ent->tagInfo)
        {
            G_GeneralLink(ent);
            G_RunThink(ent);
        }
        else
        {
            G_RunItem(ent);
        }
        return;
    case ET_PLAYER_CORPSE:
        G_RunCorpse(ent);
        return;
    default:
        break;
    }
    if (ent->physicsObject)
    {
        G_RunItem(ent);
        return;
    }
    if (ent->s.eType == ET_SCRIPTMOVER || ent->s.eType == ET_PLANE || ent->s.eType == ET_PRIMARY_LIGHT)
    {
        G_RunMover(ent);
        return;
    }
    if (ent->client)
    {
        G_RunClient(ent);
        return;
    }
    if (ent->s.eType == ET_GENERAL && ent->tagInfo)
        G_GeneralLink(ent);
    G_RunThink(ent);
}

// jb_mp_s: 0x101AC360
void G_RunFrame(int32_t levelTime)
{
    ++level.framenum;
    level.previousTime = level.time;
    level.frametime = levelTime - level.time;
    level.time = levelTime;
    bgs = &level_bgs;
    G_SetBgsTime();

    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        if (g_entities[i].r.inuse && !g_clients[i].noclip)
            G_TouchTriggers(&g_entities[i]);
    }
    for (int32_t i = 0; i < level.num_entities; ++i)
    {
        if (!g_entities[i].r.inuse)
            continue;
        if (DObj_s *const obj = G_GetEntDObj(&g_entities[i]))
            DObjInitServerTime(obj, (float)level.frametime * 0.001f);
    }
    G_RunTriggers();
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        if (g_entities[i].r.inuse)
            G_ClientDoPerFrameNotifies(&g_entities[i]);
    }
    for (int32_t i = 0; i < level.num_entities; ++i)
        G_UpdateAnimNotifies(&g_entities[i]);
    Scr_RunCurrentThreads();
    Scr_FreeEntityList();
    Scr_IncTime();

    G_ResetSkelCache();
    for (level.currentEntityThink = 0; level.currentEntityThink < level.num_entities; ++level.currentEntityThink)
    {
        gentity_t *const ent = &g_entities[level.currentEntityThink];
        if (ent->r.inuse)
            G_RunFrameForEntity(ent);
    }
    level.currentEntityThink = -1;

    G_UpdateObjectiveToClients();
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        if (g_entities[i].r.inuse)
            HudElem_UpdateClient(&g_clients[i], g_entities[i].s.number, HUDELEM_UPDATE_ARCHIVAL_AND_CURRENT);
    }
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        if (g_entities[i].r.inuse)
            ClientEndFrame(&g_entities[i]);
    }
    G_UpdateIdentClients();
    if (g_oldVoting.current.enabled)
        CheckVote();
    SendScoreboardMessageToAllIntermissionClients();
    if (g_listEntity.current.enabled)
    {
        for (int32_t i = 0; i < MAX_GENTITIES; ++i)
            G_Printf("%4i: %s\n", i,
                g_entities[i].classname ? SL_ConvertToString(g_entities[i].classname) : "");
        gi.dvarSet("g_listEntity", "0");
    }
    if (level.registerWeapons)
        SaveRegisteredWeapons();
    if (level.bRegisterItems)
        SaveRegisteredItems();
    bgs = nullptr;
}

// ---- for the server ----

void G_SetLastServerTime(int32_t clientNum, int32_t serverTime)
{
    serverTime = std::max(serverTime, level.time - 1000);
    int32_t &last = g_clients[clientNum].lastServerTime;
    if (serverTime >= last || level.time <= serverTime)
        last = serverTime;
}

playerState_t *G_GetPlayerState(int32_t clientNum)
{
    return &g_clients[clientNum].ps;
}

int32_t G_GetClientScore(int32_t clientNum)
{
    return g_clients[clientNum].sess.score;
}

float G_GetFogOpaqueDistSqrd()
{
    return level.fFogOpaqueDistSqrd;
}

bool G_GetSavePersist()
{
    return level.savepersist != 0;
}

void G_ClearSavePersist()
{
    level.savepersist = 0;
}

void G_NotifySwamped()
{
    if (g_scriptsRunning)
        Scr_NotifyLevel(SL_FindString("host_sucks_end_game"), 0);
}

void *G_GetEntityArray(int32_t *count, int32_t *size)
{
    *count = level.num_entities;
    *size = (int32_t)sizeof(gentity_t);
    return g_entities;
}

} // namespace qos
