// The fields of players that the scripts read and write: player.sessionstate. jb_mp_s: 0x104B1D70

#include "g_local.h"

#include "bgame/bg_playertypes.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace qos
{

struct client_field_t
{
    const char *name;
    void (*setter)(gclient_t *client, const client_field_t *field);
    void (*getter)(gclient_t *client, const client_field_t *field);
};

static int32_t ClientNumOf(const gclient_t *client)
{
    return (int32_t)(client - g_clients);
}

static const char *StringParam()
{
    return SL_ConvertToString(Scr_GetConstString(0));
}

static const char *TeamName(int32_t team)
{
    return team == TEAM_AXIS ? "axis" : team == TEAM_ALLIES ? "allies" : team == TEAM_SPECTATOR ? "spectator" : "none";
}

// -1: none of them
static int32_t TeamFromName(const char *name)
{
    for (int32_t team = TEAM_FREE; team <= TEAM_SPECTATOR; ++team)
    {
        if (name && strcmp(name, TeamName(team)) == 0)
            return team;
    }
    return -1;
}

// jb_mp_s: 0x10446CC0
static void ClientScr_ReadOnly(gclient_t *, const client_field_t *field)
{
    Scr_Error(va("player field %s is read-only", field->name));
}

static void ClientScr_GetName(gclient_t *client, const client_field_t *)
{
    Scr_AddString(client->sess.cs.name);
}

// jb_mp_s: 0x104471B0
static void ClientScr_SetSessionTeam(gclient_t *client, const client_field_t *)
{
    const char *const name = StringParam();
    const int32_t team = TeamFromName(name);
    if (team < 0)
        Scr_Error(va("'%s' is an illegal sessionteam string. Must be allies, axis, none, or spectator.", name));
    client->sess.cs.team = (team_t)team;
    ClientUserinfoChanged(ClientNumOf(client));
    CalculateRanks();
}

// jb_mp_s: 0x10446C60
static void ClientScr_GetSessionTeam(gclient_t *client, const client_field_t *)
{
    Scr_AddString(TeamName(client->sess.cs.team));
}

static const char *const s_sessionStates[] = { "playing", "dead", "spectator", "intermission" };

// jb_mp_s: 0x10446DE0
static void ClientScr_SetSessionState(gclient_t *client, const client_field_t *)
{
    const char *const name = StringParam();
    int32_t state = 0;
    while (state < (int32_t)std::size(s_sessionStates) && (!name || strcmp(name, s_sessionStates[state]) != 0))
        ++state;
    if (state == (int32_t)std::size(s_sessionStates))
        Scr_Error(va("'%s' is an illegal sessionstate string. Must be playing, dead, spectator, or intermission.", name));
    if (state == SESS_STATE_INTERMISSION)
        client->ps.eFlags ^= EF_TELEPORT_BIT;
    client->sess.sessionState = (sessionState_t)state;
}

// jb_mp_s: 0x10446C00
static void ClientScr_GetSessionState(gclient_t *client, const client_field_t *)
{
    Scr_AddString(s_sessionStates[client->sess.sessionState]);
}

// The value of the script does not matter: the player type decides. jb_mp_s: 0x10446960
static void ClientScr_SetMaxHealth(gclient_t *client, const client_field_t *)
{
    const PlayerTypeDef *const type = BG_GetPlayerTypeDef(client->ps.curPlayerType);
    int32_t (&stats)[MAX_STATS] = client->ps.stats;
    client->sess.maxHealth = std::max(type ? type->maxHealth : stats[STAT_MAX_HEALTH], 1);
    stats[STAT_HEALTH] = std::min(stats[STAT_HEALTH], client->sess.maxHealth);
    g_entities[ClientNumOf(client)].health = stats[STAT_HEALTH];
    stats[STAT_MAX_HEALTH] = client->sess.maxHealth;
}

// jb_mp_s: 0x10446BE0
static void ClientScr_SetScore(gclient_t *client, const client_field_t *)
{
    client->sess.score = Scr_GetInt(0);
    CalculateRanks();
}

template <int32_t clientSession_t::*Member>
static void ClientScr_SetInt(gclient_t *client, const client_field_t *)
{
    client->sess.*Member = Scr_GetInt(0);
}

template <int32_t clientSession_t::*Member>
static void ClientScr_GetInt(gclient_t *client, const client_field_t *)
{
    Scr_AddInt(client->sess.*Member);
}

// jb_mp_s: 0x10447160
static void ClientScr_SetStatusIcon(gclient_t *client, const client_field_t *)
{
    client->sess.status_icon = GScr_GetStatusIconIndex(StringParam());
}

// jb_mp_s: 0x10447070
static void ClientScr_GetStatusIcon(gclient_t *client, const client_field_t *)
{
    const int32_t icon = client->sess.status_icon;
    Scr_AddString(icon ? gi.getConfigstring(CS_STATUS_ICONS + icon - 1) : "");
}

// jb_mp_s: 0x104470F0
static void ClientScr_SetHeadIcon(gclient_t *client, const client_field_t *)
{
    g_entities[ClientNumOf(client)].s.iHeadIcon = GScr_GetHeadIconIndex(StringParam());
}

// jb_mp_s: 0x10446FC0
static void ClientScr_GetHeadIcon(gclient_t *client, const client_field_t *)
{
    const int32_t icon = g_entities[ClientNumOf(client)].s.iHeadIcon;
    Scr_AddString(icon && icon <= CS_HEAD_ICONS_COUNT ? gi.getConfigstring(CS_HEAD_ICONS + icon - 1) : "");
}

// The test is the wrong way round in the DLL: "spectator" is the error, anything unknown is spectator.
// jb_mp_s: 0x10446D10
static void ClientScr_SetHeadIconTeam(gclient_t *client, const client_field_t *)
{
    const char *const name = StringParam();
    const int32_t team = TeamFromName(name);
    if (team == TEAM_SPECTATOR)
        Scr_Error(va("'%s' is an illegal head icon team string. Must be none, allies, axis, or spectator.", name));
    g_entities[ClientNumOf(client)].s.iHeadIconTeam = team < 0 ? (int32_t)TEAM_SPECTATOR : team;
}

// jb_mp_s: 0x10446B00
static void ClientScr_GetHeadIconTeam(gclient_t *client, const client_field_t *)
{
    Scr_AddString(TeamName(g_entities[ClientNumOf(client)].s.iHeadIconTeam));
}

// jb_mp_s: 0x104472C0
static void ClientScr_SetRankIcon(gclient_t *client, const client_field_t *)
{
    client->sess.cs.rankIcon = G_MaterialIndex(StringParam());
}

// jb_mp_s: 0x10446F40
static void ClientScr_GetRankIcon(gclient_t *client, const client_field_t *)
{
    const int32_t icon = client->sess.cs.rankIcon;
    Scr_AddString(icon ? gi.getConfigstring(CS_SERVER_MATERIALS + icon) : "");
}

// jb_mp_s: 0x10446B70
static void ClientScr_SetSpectatorClient(gclient_t *client, const client_field_t *)
{
    const int32_t clientNum = Scr_GetInt(0);
    if (clientNum < -1 || clientNum >= com_playerSlots)
        Scr_Error("spectatorclient can only be set to -1, or a valid client number");
    client->sess.forceSpectatorClient = clientNum;
}

// jb_mp_s: 0x10446AD0
static void ClientScr_SetArchiveTime(gclient_t *client, const client_field_t *)
{
    client->sess.archiveTime = (int32_t)(Scr_GetFloat(0) * 1000.0);
}

// jb_mp_s: 0x10446A60
static void ClientScr_GetArchiveTime(gclient_t *client, const client_field_t *)
{
    Scr_AddFloat((float)client->sess.archiveTime * 0.001f);
}

static void ClientScr_GetPers(gclient_t *client, const client_field_t *)
{
    Scr_AddObject(client->sess.scriptPersId);
}

static const client_field_t s_clientFields[] = {
    { "name", ClientScr_ReadOnly, ClientScr_GetName },
    { "sessionteam", ClientScr_SetSessionTeam, ClientScr_GetSessionTeam },
    { "sessionstate", ClientScr_SetSessionState, ClientScr_GetSessionState },
    { "maxhealth", ClientScr_SetMaxHealth, ClientScr_GetInt<&clientSession_t::maxHealth> },
    { "score", ClientScr_SetScore, ClientScr_GetInt<&clientSession_t::score> },
    { "deaths", ClientScr_SetInt<&clientSession_t::deaths>, ClientScr_GetInt<&clientSession_t::deaths> },
    { "statusicon", ClientScr_SetStatusIcon, ClientScr_GetStatusIcon },
    { "kills", ClientScr_SetInt<&clientSession_t::kills>, ClientScr_GetInt<&clientSession_t::kills> },
    { "assists", ClientScr_SetInt<&clientSession_t::assists>, ClientScr_GetInt<&clientSession_t::assists> },
    { "headicon", ClientScr_SetHeadIcon, ClientScr_GetHeadIcon },
    { "headiconteam", ClientScr_SetHeadIconTeam, ClientScr_GetHeadIconTeam },
    { "rankicon", ClientScr_SetRankIcon, ClientScr_GetRankIcon },
    { "spectatorclient", ClientScr_SetSpectatorClient, ClientScr_GetInt<&clientSession_t::forceSpectatorClient> },
    { "archivetime", ClientScr_SetArchiveTime, ClientScr_GetArchiveTime },
    // The getter is that of archivetime, in ms, as in the DLL. jb_mp_s: 0x10446A40, 0x104469F0
    { "psoffsettime", ClientScr_SetInt<&clientSession_t::psOffsetTime>, ClientScr_GetInt<&clientSession_t::archiveTime> },
    { "pers", ClientScr_ReadOnly, ClientScr_GetPers },
};

// jb_mp_s: 0x10446E90
void GScr_AddFieldsForClient()
{
    for (size_t i = 0; i < std::size(s_clientFields); ++i)
        Scr_AddClassField(SCR_CLASS_ENTITY, s_clientFields[i].name, (uint32_t)(i | SCR_CLIENT_FIELD_BASE));
}

// jb_mp_s: 0x10446F10
bool Scr_SetClientField(gclient_t *client, int32_t index)
{
    s_clientFields[index].setter(client, &s_clientFields[index]);
    return true;
}

// jb_mp_s: 0x10446EE0
void Scr_GetClientField(gclient_t *client, int32_t index)
{
    s_clientFields[index].getter(client, &s_clientFields[index]);
}

} // namespace qos
