// The commands that a client sends, the chat, the votes and the scoreboard.

#include "g_dvars.h"
#include "g_local.h"

#include "bgame/bg_math.h"
#include "bgame/bg_public.h"
#include "server/net_host.h"
#include "universal/q_parse.h"
#include "universal/snap_float.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace qos
{

using namespace bg_math;

// ---- text to one client ----

static int32_t ClientNumOf(const gentity_t *ent)
{
    return (int32_t)(ent - g_entities);
}

static void G_TellClient(const gentity_t *ent, const char *text)
{
    gi.sendServerCommand(ClientNumOf(ent), G_CMD_CAN_IGNORE, va("%c \"%s\"", 'e', text));
}

static void G_TellAll(const char *text)
{
    gi.sendServerCommand(-1, G_CMD_CAN_IGNORE, va("%c \"%s\"", 'e', text));
}

static bool Is(const char *a, const char *b)
{
    return _stricmp(a, b) == 0;
}

// ---- the game types ----

struct GameTypeScript // the DLL also keeps whether it has teams and its greatest number of players, and never asks
{
    char pszScript[64];
    char pszName[64];
};

static GameTypeScript s_gameTypeScripts[32]; // 0x11A37248
static int32_t s_gameTypeScriptCount;        // 0x11A37244

// jb_mp_s: 0x101A2510
void Scr_ParseGameTypeList()
{
    memset(s_gameTypeScripts, 0, sizeof(s_gameTypeScripts));
    s_gameTypeScriptCount = 0;
    const char *text = gi.loadRawFile("maps/mp/gametypes/_gametypes.txt");
    if (!text)
        return;
    for (;;)
    {
        const char *const token = Com_Parse(&text)->token;
        if (!text)
            return;
        if (s_gameTypeScriptCount == (int32_t)std::size(s_gameTypeScripts))
        {
            G_Printf("Too many game type scripts found! Only loading the first %i\n", 31);
            return;
        }
        GameTypeScript &type = s_gameTypeScripts[s_gameTypeScriptCount++];
        Net_StrCpy(type.pszScript, token);
        _strlwr_s(type.pszScript);
        const char *const path = va("maps/mp/gametypes/%s.txt", type.pszScript);
        const char *description = gi.loadRawFile(path);
        if (!description || !*description)
        {
            G_PrintWarning("WARNING: Could not load GameType description file %s for gametype %s\n", path, type.pszScript);
            Net_StrCpy(type.pszName, type.pszScript);
        }
        else if (strlen(description) >= 1024)
        {
            G_PrintWarning("WARNING: GameType description file %s is too big to load.\n", path);
            Net_StrCpy(type.pszName, type.pszScript);
        }
        else
        {
            Net_StrCpy(type.pszName, Com_Parse(&description)->token);
        }
    }
}

// null: there is none. jb_mp_s: 0x101977D0
const char *Scr_GetGameTypeNameForScript(const char *script)
{
    for (int32_t i = 0; i < s_gameTypeScriptCount; ++i)
    {
        if (Is(s_gameTypeScripts[i].pszScript, script))
            return s_gameTypeScripts[i].pszName;
    }
    return nullptr;
}

// For g_gametype "random". The DLL asks the same list of the menus. jb_mp_s: 0x102E1670
const char *Scr_GetRandomGameType()
{
    if (!s_gameTypeScriptCount)
        G_Error("\x15No game type scripts found in maps/mp/gametypes folder");
    return s_gameTypeScripts[(uint32_t)(s_gameTypeScriptCount * rand()) >> 15].pszScript;
}

// jb_mp_s: 0x10197830
bool Scr_IsValidGameType(const char *name)
{
    return Is(name, "random") || Scr_GetGameTypeNameForScript(name);
}

// ---- the scoreboard ----

// jb_mp_s: 0x10192360
void SendScoreboard(gentity_t *ent)
{
    constexpr int32_t MAX_SCORES_TEXT = 1400;
    char scores[MAX_SCORES_TEXT + 1] = "";
    int32_t length = 0;
    int32_t count = 0;
    for (; count < level.numConnectedClients; ++count)
    {
        const int32_t clientNum = level.sortedClients[count];
        const clientSession_t &sess = g_clients[clientNum].sess;
        const int32_t ping = sess.connected == CON_CONNECTING ? -1 : gi.getPing(clientNum);
        char line[128];
        const int32_t size = snprintf(line, sizeof(line), " %i %i %i %i %i %i %i", clientNum, sess.score, ping, sess.deaths,
            sess.status_icon, sess.kills, sess.assists);
        if (length + size > MAX_SCORES_TEXT)
        {
            G_PrintWarning("Scoreboard message too large: %i\n", length + size);
            break;
        }
        memcpy(scores + length, line, (size_t)size + 1);
        length += size;
    }
    int32_t limit = atoi(gi.dvarString(va("scr_%s_scorelimit", g_gametype.current.string)));
    if (!limit)
        limit = atoi(gi.dvarString(va("scr_%s_roundlimit", g_gametype.current.string)));
    char text[1500];
    snprintf(text, sizeof(text), "%c %i %i %i %i%s", 'b', count, level.teamScores[TEAM_AXIS],
        level.teamScores[TEAM_ALLIES], limit, scores);
    gi.sendServerCommand(ClientNumOf(ent), G_CMD_RELIABLE, text);
}

// ---- watching ----

// Back to his own view, a little behind the player he watched. jb_mp_s: 0x101919F0
void StopFollowing(gentity_t *ent)
{
    constexpr uint32_t OTHER_FLAG_FOLLOWS = 0x2;
    gclient_t *const client = ent->client;
    playerState_t &ps = client->ps;
    client->sess.forceSpectatorClient = -1;
    client->spectatorClient = -1;
    if (!(ps.otherFlags & OTHER_FLAG_FOLLOWS))
        return;
    float start[3] = { ps.origin[0], ps.origin[1], ps.origin[2] + ps.viewHeightCurrent };
    G_AddLeanToPosition(start, ps.viewangles[1], ps.leanf, 16.0f, 20.0f);
    float forward[3];
    float up[3];
    AngleVectors(ps.viewangles, forward, nullptr, up);
    float end[3];
    Vec3Mad(start, -40.0, forward, end);
    Vec3Mad(end, 10.0, up, end);
    const float angles[3] = { ps.viewangles[0] + 15.0f, ps.viewangles[1], ps.viewangles[2] };
    static const float mins[3] = { -8.0f, -8.0f, -8.0f };
    static const float maxs[3] = { 8.0f, 8.0f, 8.0f };
    trace_t trace;
    G_TraceCapsule(&trace, start, mins, maxs, end, ENTITYNUM_NONE, 0x810011);
    float origin[3];
    Vec3Lerp(start, end, trace.fraction, origin);

    ps.eFlags &= ~(uint32_t)EF_TURRET_ACTIVE;
    ps.pm_flags &= ~(uint32_t)(PMF_SIGHT_AIMING | PMF_SHELLSHOCKED);
    ps.otherFlags &= ~OTHER_FLAG_FOLLOWS;
    ps.viewlocked = 0;
    ps.viewlocked_entNum = ENTITYNUM_NONE;
    ps.fWeaponPosFrac = 0.0f;
    ps.clientNum = ClientNumOf(ent);
    G_SetOrigin(ent, origin);
    Vec3Copy(origin, ps.origin);
    SetClientViewAngle(ent, angles);
    if (!ent->tagInfo)
        ent->r.currentAngles[0] = 0.0f;
    ps.shellshockIndex = 0;
    ps.shellshockTime = 0;
    ps.shellshockDuration = 0;
}

// To the next (1) or previous (-1) player who can be watched. jb_mp_s: 0x101938D0
bool Cmd_FollowCycle_f(gentity_t *ent, int32_t dir)
{
    if (dir != 1 && dir != -1)
        G_Error("\x15"
                "Cmd_FollowCycle_f: bad dir %i",
            dir);
    gclient_t *const client = ent->client;
    if (client->sess.sessionState != SESS_STATE_SPECTATOR || client->sess.forceSpectatorClient >= 0)
        return false;
    static playerState_t ps;
    clientState_t cs;
    int32_t clientNum = client->spectatorClient < 0 ? 0 : client->spectatorClient;
    const int32_t original = clientNum;
    do
    {
        clientNum += dir;
        if (clientNum >= level.maxclients)
            clientNum = 0;
        else if (clientNum < 0)
            clientNum = level.maxclients - 1;
        // allowSpectateTeam of the scripts changes nothing: the PC game never looks at noSpectate.
        if (gi.getArchivedClientInfo(clientNum, &client->sess.archiveTime, &ps, &cs))
        {
            client->spectatorClient = clientNum;
            client->sess.sessionState = SESS_STATE_SPECTATOR;
            return true;
        }
    } while (clientNum != original);
    return false;
}

// ---- cheats ----

// jb_mp_s: 0x101922D0
static bool CheatsOk(const gentity_t *ent)
{
    if (!atoi(gi.dvarString("sv_cheats")))
    {
        G_TellClient(ent, "GAME_CHEATSNOTENABLED");
        return false;
    }
    if (ent->health <= 0)
    {
        G_TellClient(ent, "GAME_MUSTBEALIVECOMMAND");
        return false;
    }
    return true;
}

// jb_mp_s: 0x101929A0, 0x10192940, 0x101928E0
static void ToggleFlag(gentity_t *ent, uint32_t flag, const char *on, const char *off)
{
    if (!CheatsOk(ent))
        return;
    ent->flags ^= flag;
    G_TellClient(ent, ent->flags & flag ? on : off);
}

// jb_mp_s: 0x10192870, 0x10192800
static void ToggleMode(gentity_t *ent, int32_t *mode, const char *on, const char *off)
{
    if (!CheatsOk(ent))
        return;
    *mode = !*mode;
    G_TellClient(ent, *mode ? on : off);
}

static bool StartsWithWord(const char *text, const char *word)
{
    return _strnicmp(text, word, strlen(word)) == 0;
}

// jb_mp_s: 0x10193A60
static void Cmd_Give_f(gentity_t *ent, const NetArgs &args)
{
    if (!CheatsOk(ent))
        return;
    playerState_t &ps = ent->client->ps;
    const int32_t amount = atoi(args[2]);
    char name[1024];
    args.Join(1, name, sizeof(name)); // with the amount: "give all 5" and "give p99_mp 5" find nothing, as in the DLL
    if (!*name)
        return;
    const bool all = Is(name, "all");
    if (all || StartsWithWord(name, "health"))
    {
        ent->health = amount ? ent->health + amount : ps.stats[STAT_MAX_HEALTH];
        if (!all)
            return;
    }
    if (all || Is(name, "weapons"))
    {
        for (int32_t weapon = 1; weapon < gi.getNumWeapons(); ++weapon)
        {
            if (!gi.getWeaponDef(weapon)->gunXModel)
                continue;
            gi.takePlayerWeapon(&ps, weapon);
            G_GivePlayerWeapon(&ps, weapon);
        }
        if (!all)
            return;
    }
    if (all || StartsWithWord(name, "ammo"))
    {
        if (!amount)
        {
            for (int32_t weapon = 1; weapon < gi.getNumWeapons(); ++weapon)
                Add_Ammo(ent, weapon, 998, true);
        }
        else if (ps.weapon)
        {
            Add_Ammo(ent, ps.weapon, amount, true);
        }
        return; // after "all" the DLL looks for "allammo", which it is not
    }
    if (StartsWithWord(name, "allammo") && amount)
    {
        for (int32_t weapon = 1; weapon < gi.getNumWeapons(); ++weapon)
            Add_Ammo(ent, weapon, amount, true);
        return;
    }

    level.initializing = 1; // so that it may be loaded now
    if (const int32_t weapon = G_GetWeaponIndexForName(name))
    {
        gentity_t *const item = G_Spawn();
        Vec3Copy(ent->r.currentOrigin, item->r.currentOrigin);
        const scrString_t classname
            = SL_GetLowercaseString(va("weapon_%s", gi.getWeaponDef(weapon)->szInternalName), 0);
        Scr_SetString(&item->classname, classname);
        SL_RemoveRefToString(classname); // the entity has a reference of its own
        G_SpawnItem(item, weapon);
        item->active = 1;
        Touch_Item(item, ent, 0);
        item->active = 0;
        if (item->r.inuse)
            G_FreeEntity(item);
    }
    level.initializing = 0;
}

// Takes from the pouch first, then from the clip.
static void Take_Ammo(playerState_t &ps, int32_t weapon, int32_t amount)
{
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    int32_t &pouch = ps.ammo[weapDef->iAmmoIndex];
    int32_t &clip = ps.ammoclip[weapDef->iClipIndex];
    pouch -= amount;
    if (pouch >= 0)
        return;
    clip = std::max(clip + pouch, 0);
    pouch = 0;
}

// jb_mp_s: 0x10192A00
static void Cmd_Take_f(gentity_t *ent, const NetArgs &args)
{
    if (!CheatsOk(ent))
        return;
    playerState_t &ps = ent->client->ps;
    const int32_t amount = atoi(args[2]);
    char name[1024];
    args.Join(1, name, sizeof(name)); // with the amount: "give all 5" and "give p99_mp 5" find nothing, as in the DLL
    if (!*name)
        return;
    const bool all = Is(name, "all");
    if (all || StartsWithWord(name, "health"))
    {
        ent->health = amount ? std::max(ent->health - amount, 1) : 1;
        if (!all)
            return;
    }
    if (all || Is(name, "weapons"))
    {
        for (int32_t weapon = 1; weapon < gi.getNumWeapons(); ++weapon)
            gi.takePlayerWeapon(&ps, weapon);
        if (ps.weapon)
        {
            ps.weapon = 0;
            G_SelectWeaponIndex(ClientNumOf(ent), 0);
        }
        if (!all)
            return;
    }
    if (all || StartsWithWord(name, "ammo"))
    {
        if (!amount)
        {
            for (int32_t weapon = 1; weapon < gi.getNumWeapons(); ++weapon)
            {
                ps.ammo[gi.getWeaponDef(weapon)->iAmmoIndex] = 0;
                ps.ammoclip[gi.getWeaponDef(weapon)->iClipIndex] = 0;
            }
        }
        else if (ps.weapon)
        {
            Take_Ammo(ps, ps.weapon, amount);
        }
        return;
    }
    if (StartsWithWord(name, "allammo") && amount)
    {
        for (int32_t weapon = 1; weapon < gi.getNumWeapons(); ++weapon)
            Take_Ammo(ps, weapon, amount);
    }
}

// jb_mp_s: 0x101939F0
static void Cmd_Kill_f(gentity_t *ent)
{
    if (ent->client->sess.sessionState != SESS_STATE_PLAYING)
        return;
    ent->flags &= ~(uint32_t)(FL_GODMODE | FL_DEMI_GODMODE);
    ent->health = 0;
    ent->client->ps.stats[STAT_HEALTH] = 0;
    player_die(ent, ent, ent, 100000, nullptr, MOD_SUICIDE, 0, nullptr, HITLOC_NONE, 0);
}

// jb_mp_s: 0x10191EC0
static void Cmd_SetViewpos_f(gentity_t *ent, const NetArgs &args)
{
    if (!atoi(gi.dvarString("sv_cheats")))
    {
        G_TellClient(ent, "GAME_CHEATSNOTENABLED");
        return;
    }
    if (args.Count() < 4 || args.Count() > 6)
    {
        G_TellClient(ent, "GAME_USAGE\x15: setviewpos x y z yaw");
        return;
    }
    const float origin[3] = { (float)atof(args[1]), (float)atof(args[2]),
        (float)atof(args[3]) - ent->client->ps.viewHeightCurrent };
    const float angles[3] = { args.Count() > 5 ? (float)atof(args[5]) : 0.0f,
        args.Count() > 4 ? (float)atof(args[4]) : 0.0f, 0.0f };
    TeleportPlayer(ent, origin, angles);
}

// ---- the fire mode ----

// jb_mp_s: 0x10191950
static void Cmd_FireType_f(gentity_t *ent, const NetArgs &args)
{
    if (args.Count() != 2)
    {
        gi.print(0, "Usage: firetype [mode]\n");
        return;
    }
    if (ent->client->ps.weapon && !gi.setFireType(&ent->client->ps, atoi(args[1])))
        gi.print(0, "Invalid fire type for this weapon.\n");
}

// jb_mp_s: 0x101918D0
static void Cmd_NextFireType_f(gentity_t *ent)
{
    playerState_t &ps = ent->client->ps;
    if (!ps.weapon || gi.getWeaponDef(ps.weapon)->weapClass == WEAPCLASS_PHONE)
        return;
    const int32_t current = ps.curFireType;
    int32_t fireType = current + 1;
    for (int32_t tries = 0; tries <= WEAPON_FIRETYPECOUNT; ++tries)
    {
        if (fireType >= WEAPON_FIRETYPECOUNT)
            fireType = 0;
        if (gi.setFireType(&ps, fireType))
            return;
        if (++fireType == current)
            return;
    }
}

// The DLL does not look whether the weapon has the mode. jb_mp_s: 0x10191780
static void Cmd_PrevFireType_f(gentity_t *ent)
{
    playerState_t &ps = ent->client->ps;
    if (ps.weapon)
        ps.curFireType = ps.curFireType ? ps.curFireType - 1 : WEAPON_FIRETYPECOUNT - 1;
}

// ---- chat ----

// jb_mp_s: 0x101920E0
static void G_SayTo(const gentity_t *ent, const gentity_t *other, sayMode_t mode, char color, const char *teamName,
    const char *name, const char *message)
{
    if (!other->r.inuse || !other->client || other->client->sess.connected != CON_CONNECTED
        || (mode == SAY_TEAM && !OnSameTeam(ent, other)))
        return;
    const clientSession_t &from = ent->client->sess;
    const clientSession_t &to = other->client->sess;
    // The dead only talk to the dead.
    if (!g_deadChat.current.enabled && from.sessionState != SESS_STATE_PLAYING
        && to.sessionState == SESS_STATE_PLAYING)
        return;
    const char *teamColor = "";
    if (from.cs.team == TEAM_AXIS || from.cs.team == TEAM_ALLIES)
        teamColor = from.cs.team == to.cs.team ? "^8" : "^9";
    char state[64];
    if (from.cs.team == TEAM_SPECTATOR)
        snprintf(state, sizeof(state), "\x15(\x14"
                                       "GAME_SPECTATOR\x15)");
    else if (from.sessionState != SESS_STATE_PLAYING)
        snprintf(state, sizeof(state), "\x15%s(\x14"
                                       "GAME_DEAD\x15)",
            teamColor);
    else
        snprintf(state, sizeof(state), "\x15%s", teamColor);
    char header[128];
    if (mode == SAY_TEAM)
        snprintf(header, sizeof(header), "%s(\x14%s\x15)%s%s: ", state, teamName, name, "^7");
    else if (mode == SAY_TELL)
        snprintf(header, sizeof(header), "%s[%s]%s: ", state, name, "^7");
    else
        snprintf(header, sizeof(header), "%s%s%s: ", state, name, "^7");
    gi.sendServerCommand(ClientNumOf(other), G_CMD_CAN_IGNORE,
        va("%c \"\x15%s%c%c%s\"", mode == SAY_TEAM ? 'i' : 'h', header, '^', color, message));
}

// I_CleanStr. jb_mp_s: 0x10273550
void G_CleanString(char *text)
{
    char *to = text;
    for (const char *from = text; *from; ++from)
    {
        if (from[0] == '^' && from[1] && from[1] != '^' && from[1] >= '0' && from[1] <= '9')
            ++from;
        else if (*from >= ' ' && *from != 0x7F)
            *to++ = *from;
    }
    *to = 0;
}

// target null: to all, or to his team. jb_mp_s: 0x10192620
void G_Say(gentity_t *ent, gentity_t *target, sayMode_t mode, const char *text)
{
    const clientSession_t &sess = ent->client->sess;
    if (mode == SAY_TEAM && sess.cs.team != TEAM_AXIS && sess.cs.team != TEAM_ALLIES)
        mode = SAY_ALL;
    char name[64];
    Net_StrCpy(name, sess.cs.name);
    G_CleanString(name);
    const int32_t clientNum = ClientNumOf(ent);
    const char *teamName = "";
    char color = '7';
    if (mode == SAY_TEAM)
    {
        G_LogPrintf("sayteam;%d;%d;%s;%s\n", gi.getGuid(clientNum), clientNum, name, text);
        teamName = sess.cs.team == TEAM_AXIS ? "GAME_OPFOR" : "GAME_MARINES";
        color = '5';
    }
    else if (mode == SAY_TELL)
    {
        color = '3';
    }
    else
    {
        G_LogPrintf("say;%d;%d;%s;%s\n", gi.getGuid(clientNum), clientNum, name, text);
    }
    char message[150];
    Net_StrCpy(message, text);
    if (target)
    {
        G_SayTo(ent, target, mode, color, teamName, name, message);
        return;
    }
    if (atoi(gi.dvarString("dedicated")))
        G_Printf("%s%s\n", name, message);
    for (int32_t i = 0; i < level.maxclients; ++i)
        G_SayTo(ent, &g_entities[i], mode, color, teamName, name, message);
}

// ---- menus ----

// An answer of a menu to the scripts. jb_mp_s: 0x10192DD0
static void Cmd_MenuResponse_f(gentity_t *ent, const NetArgs &args)
{
    char menu[1024] = "";
    char response[1024] = "bad";
    if (args.Count() == 4)
    {
        // Of a map that is over.
        if (atoi(args[1]) != atoi(gi.dvarString("sv_serverId")))
            return;
        const int32_t menuIndex = atoi(args[2]);
        Net_StrCpy(menu, args[2]);
        if (menuIndex >= 0 && menuIndex < CS_SCRIPT_MENUS_COUNT)
            Net_StrCpy(menu, gi.getConfigstring(CS_SCRIPT_MENUS + menuIndex));
        Net_StrCpy(response, args[3]);
    }
    Scr_AddString(response);
    Scr_AddString(menu);
    Scr_Notify(ent, SL_FindString("menuresponse"), 2);
}

// ---- votes ----

static void SetVoteCounts()
{
    gi.setConfigstring(CS_VOTE_YES, va("%i", level.voteYes));
    gi.setConfigstring(CS_VOTE_NO, va("%i", level.voteNo));
}

// jb_mp_s: 0x10192F20
static void Cmd_Vote_f(gentity_t *ent, const NetArgs &args)
{
    gclient_t *const client = ent->client;
    const char answer = args[1][0];
    const bool isYes = answer == 'y' || answer == 'Y' || answer == '1';
    if (!g_oldVoting.current.enabled)
    {
        Scr_AddString(isYes ? "yes" : "no");
        Scr_Notify(ent, SL_FindString("vote"), 1);
        return;
    }
    if (!level.voteTime)
        return G_TellClient(ent, "GAME_NOVOTEINPROGRESS");
    if (client->ps.eFlags & EF_VOTED)
        return G_TellClient(ent, "GAME_VOTEALREADYCAST");
    if (client->sess.cs.team == TEAM_SPECTATOR)
        return G_TellClient(ent, "GAME_NOSPECTATORVOTE");
    G_TellClient(ent, "GAME_VOTECAST");
    client->ps.eFlags |= EF_VOTED;
    ++(isYes ? level.voteYes : level.voteNo);
    SetVoteCounts();
}

// false: the arguments are wrong, and he was told. Fills voteString and voteDisplayString.
static bool ParseVote(gentity_t *ent, const char *command, char (&first)[256], char (&second)[256])
{
    char (&voteString)[1024] = level.voteString;
    char (&display)[1024] = level.voteDisplayString;
    if (Is(command, "typemap"))
    {
        if (!Scr_IsValidGameType(first))
        {
            G_TellClient(ent, "GAME_INVALIDGAMETYPE");
            return false;
        }
        if (Is(first, g_gametype.current.string))
            first[0] = 0;
        if (Is(second, gi.dvarString("mapname")))
            second[0] = 0;
        if (!first[0] && !second[0])
        {
            G_TellClient(ent, "GAME_TYPEMAP_NOCHANGE");
            return false;
        }
        if (first[0] && second[0])
        {
            Net_Sprintf(voteString, "g_gametype %s; map %s", first, second);
            Net_Sprintf(display, "GAME_VOTE_GAMETYPE\x14%s\x15 - \x14GAME_VOTE_MAP\x15%s",
                Scr_GetGameTypeNameForScript(first), second);
        }
        else if (first[0])
        {
            Net_Sprintf(voteString, "g_gametype %s; map_restart", first);
            Net_Sprintf(display, "GAME_VOTE_GAMETYPE\x14%s", Scr_GetGameTypeNameForScript(first));
        }
        else
        {
            Net_Sprintf(voteString, "map %s", second);
            Net_Sprintf(display, "GAME_VOTE_MAP\x15%s", second);
        }
        return true;
    }
    if (Is(command, "g_gametype"))
    {
        if (!Scr_IsValidGameType(first))
        {
            G_TellClient(ent, "GAME_INVALIDGAMETYPE");
            return false;
        }
        Net_Sprintf(voteString, "%s %s; map_restart", command, first);
        Net_Sprintf(display, "GAME_VOTE_GAMETYPE\x14%s", Scr_GetGameTypeNameForScript(first));
        return true;
    }
    if (Is(command, "map_restart"))
    {
        Net_Sprintf(voteString, "fast_restart");
        Net_Sprintf(display, "GAME_VOTE_MAPRESTART");
        return true;
    }
    if (Is(command, "map_rotate"))
    {
        Net_Sprintf(voteString, "%s", command);
        Net_Sprintf(display, "GAME_VOTE_NEXTMAP");
        return true;
    }
    if (Is(command, "map"))
    {
        Net_Sprintf(voteString, "%s %s", command, first);
        Net_Sprintf(display, "GAME_VOTE_MAP\x15%s", first);
        return true;
    }
    return false;
}

// jb_mp_s: 0x10193180
static void Cmd_CallVote_f(gentity_t *ent, const NetArgs &args)
{
    gclient_t *const client = ent->client;
    if (!g_allowVote.current.enabled)
        return G_TellClient(ent, "GAME_VOTINGNOTENABLED");
    if (g_oldVoting.current.enabled)
    {
        if (level.voteTime)
            return G_TellClient(ent, "GAME_VOTEALREADYINPROGRESS");
        if (client->sess.voteCount >= 3)
            return G_TellClient(ent, "GAME_MAXVOTESCALLED");
        if (client->sess.cs.team == TEAM_SPECTATOR)
            return G_TellClient(ent, "GAME_NOSPECTATORCALLVOTE");
    }
    char command[256];
    char first[256];
    char second[256];
    Net_StrCpy(command, args[1]);
    Net_StrCpy(first, args[2]);
    Net_StrCpy(second, args[3]);
    if (strchr(command, ';') || strchr(first, ';') || strchr(second, ';'))
        return G_TellClient(ent, "GAME_INVALIDVOTESTRING");
    if (!g_oldVoting.current.enabled)
    {
        Scr_AddString(first);
        Scr_AddString(command);
        Scr_Notify(ent, SL_FindString("call_vote"), 2);
        return;
    }
    if (!Is(command, "map_restart") && !Is(command, "map_rotate") && !Is(command, "typemap") && !Is(command, "map")
        && !Is(command, "g_gametype"))
    {
        G_TellClient(ent, "GAME_INVALIDVOTESTRING");
        G_TellClient(ent, "GAME_VOTECOMMANDSARE\x15 map_restart, map_rotate, map <mapname>, g_gametype <typename>, "
                          "typemap <typename> <mapname>, kick <player>, clientkick <clientnum>, "
                          "tempBanUser <player>, tempBanClient <clientNum>");
        return;
    }
    if (level.voteExecuteTime)
    {
        level.voteExecuteTime = 0;
        gi.addCommand(va("%s\n", level.voteString));
    }
    if (!ParseVote(ent, command, first, second))
        return;
    G_TellAll(va("GAME_CALLEDAVOTE\x15%s", client->sess.cs.name));
    level.voteTime = level.time + 30000;
    level.voteYes = 1;
    level.voteNo = 0;
    for (int32_t i = 0; i < level.maxclients; ++i)
        g_clients[i].ps.eFlags &= ~(uint32_t)EF_VOTED;
    client->ps.eFlags |= EF_VOTED;
    gi.setConfigstring(CS_VOTE_TIME, va("%i", level.voteTime));
    gi.setConfigstring(CS_VOTE_STRING, level.voteDisplayString);
    SetVoteCounts();
}

// jb_mp_s: 0x101ABFB0
void CheckVote()
{
    if (level.voteExecuteTime && level.voteExecuteTime < level.time)
    {
        level.voteExecuteTime = 0;
        gi.addCommand(va("%s\n", level.voteString));
    }
    if (!level.voteTime)
        return;
    bool passed;
    if (level.time < level.voteTime)
    {
        const int32_t needed = level.numVotingClients / 2 + 1;
        passed = level.voteYes >= needed;
        if (!passed && level.voteNo <= level.numVotingClients - needed)
            return;
    }
    else
    {
        const float abstained = (float)(level.numVotingClients - level.voteNo - level.voteYes)
            * g_voteAbstainWeight.current.value;
        passed = level.voteYes > SnapFloatToIntUp(abstained) + level.voteNo;
    }
    G_TellAll(passed ? "GAME_VOTEPASSED" : "GAME_VOTEFAILED");
    if (passed)
        level.voteExecuteTime = level.time + 3000;
    level.voteTime = 0;
    gi.setConfigstring(CS_VOTE_TIME, "");
}

// ---- fog ----

// near, far, density, colour, transition time. jb_mp_s: 0x101937E0
void G_setfog(const char *fogstring)
{
    constexpr float NO_FOG = 3.4028234663852886e38f; // 0x7F7FFFFF
    gi.setConfigstring(9, fogstring);
    level.fFogOpaqueDist = NO_FOG;
    level.fFogOpaqueDistSqrd = NO_FOG;
    float nearDist;
    float farDist;
    float density;
    float color[4];
    int32_t transitionTime;
    if (sscanf_s(fogstring, "%f %f %f %f %f %f %f %i", &nearDist, &farDist, &density, &color[0], &color[1], &color[2],
            &color[3], &transitionTime)
            == 8
        && density >= 1.0f)
    {
        level.fFogOpaqueDist = farDist - nearDist + nearDist;
        level.fFogOpaqueDistSqrd = level.fFogOpaqueDist * level.fFogOpaqueDist;
    }
}

// ---- the table ----

// jb_mp_s: 0x10193D10
static void RunClientCommand(int32_t clientNum, const NetArgs &args)
{
    gentity_t *const ent = &g_entities[clientNum];
    gclient_t *const client = ent->client;
    if (!client)
        return;
    const char *const command = args[0];
    if (Is(command, "say") || Is(command, "say_team"))
    {
        if (args.Count() < 2)
            return;
        char text[1024];
        args.Join(1, text, sizeof(text));
        G_Say(ent, nullptr, Is(command, "say") ? SAY_ALL : SAY_TEAM, text);
        return;
    }
    if (Is(command, "score"))
        return SendScoreboard(ent);
    if (client->ps.pm_type == PM_INTERMISSION)
        return;
    if (Is(command, "mr"))
        Cmd_MenuResponse_f(ent, args);
    else if (Is(command, "give"))
        Cmd_Give_f(ent, args);
    else if (Is(command, "take"))
        Cmd_Take_f(ent, args);
    else if (Is(command, "god"))
        ToggleFlag(ent, FL_GODMODE, "GAME_GODMODE_ON", "GAME_GODMODE_OFF");
    else if (Is(command, "demigod"))
        ToggleFlag(ent, FL_DEMI_GODMODE, "GAME_DEMI_GODMODE_ON", "GAME_DEMI_GODMODE_OFF");
    else if (Is(command, "notarget"))
        ToggleFlag(ent, FL_NOTARGET, "GAME_NOTARGETON", "GAME_NOTARGETOFF");
    else if (Is(command, "noclip"))
        ToggleMode(ent, &client->noclip, "GAME_NOCLIPON", "GAME_NOCLIPOFF");
    else if (Is(command, "ufo"))
        ToggleMode(ent, &client->ufo, "GAME_UFOON", "GAME_UFOOFF");
    else if (Is(command, "kill"))
        Cmd_Kill_f(ent);
    else if (Is(command, "follownext"))
        Cmd_FollowCycle_f(ent, 1);
    else if (Is(command, "followprev"))
        Cmd_FollowCycle_f(ent, -1);
    else if (Is(command, "where"))
        G_TellClient(ent, va("\x15(%i %i %i)", (int32_t)ent->r.currentOrigin[0], (int32_t)ent->r.currentOrigin[1],
                              (int32_t)ent->r.currentOrigin[2]));
    else if (Is(command, "callvote"))
        Cmd_CallVote_f(ent, args);
    else if (Is(command, "vote"))
        Cmd_Vote_f(ent, args);
    else if (Is(command, "setviewpos"))
        Cmd_SetViewpos_f(ent, args);
    else if (Is(command, "entitycount"))
    {
        if (atoi(gi.dvarString("sv_cheats")))
            gi.print(0, va("entity count = %i\n", level.num_entities));
    }
    else if (Is(command, "printentities"))
        G_PrintEntities();
    else if (Is(command, "firetype"))
        Cmd_FireType_f(ent, args);
    else if (Is(command, "nextfiretype"))
        Cmd_NextFireType_f(ent);
    else if (Is(command, "prevfiretype"))
        Cmd_PrevFireType_f(ent);
    else
        G_TellClient(ent, va("GAME_UNKNOWNCLIENTCOMMAND\x15%s", command));
}

void ClientCommand(int32_t clientNum, const NetArgs &args)
{
    bgs_t *const savedBgs = bgs;
    bgs = &level_bgs;
    RunClientCommand(clientNum, args);
    bgs = savedBgs;
}

} // namespace qos
