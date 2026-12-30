// Players come, spawn and leave.

#include "g_dvars.h"
#include "g_local.h"

#include "bgame/bg_math.h"
#include "bgame/bg_dvars.h"
#include "bgame/bg_public.h"
#include "server/net_host.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

// ---- where a player looks from ----

// jb_mp_s: 0x10273FA0
void G_AddLeanToPosition(float *position, float viewYaw, float leanFrac, float viewRoll, float leanDist)
{
    if (leanFrac == 0.0f)
        return;
    const float lean = (2.0f - std::fabs(leanFrac)) * leanFrac;
    const float angles[3] = { 0.0f, viewYaw, lean * viewRoll };
    float right[3];
    AngleVectors(angles, nullptr, right, nullptr);
    Vec3Mad(position, lean * leanDist, right, position);
}

// jb_mp_s: 0x104145F0
void G_GetPlayerViewOrigin(const playerState_t *ps, float *origin)
{
    if (ps->eFlags & EF_TURRET_ACTIVE)
    {
        if (!G_DObjGetWorldTagPos(&g_entities[ps->viewlocked_entNum], SL_FindString("tag_player"), origin))
            G_Error("\x15G_GetPlayerViewOrigin: Couldn't find [tag_player] on turret\n");
        return;
    }
    const gentity_t *const ent = &g_entities[ps->clientNum];
    const DObjAnimMat *const mat
        = G_GetEntDObj(ent) ? G_DObjGetLocalTagMatrix(ent, SL_FindString("tag_camera")) : nullptr;
    if (mat)
    {
        const float angles[3] = { 0.0f, ps->viewangles[1], 0.0f };
        float axis[3][3];
        float right[3];
        AngleVectors(angles, axis[0], right, axis[2]);
        Vec3Scale(right, -1.0f, axis[1]);
        for (int32_t i = 0; i < 3; ++i)
            origin[i] = ps->origin[i] + mat->trans[0] * axis[0][i] + mat->trans[1] * axis[1][i]
                + mat->trans[2] * axis[2][i];
        return;
    }
    Vec3Copy(ps->origin, origin);
    origin[2] += ps->viewHeightCurrent;
    G_AddLeanToPosition(origin, ps->viewangles[1], ps->leanf, 16.0f, 20.0f);
}

void G_GetPlayerViewDirection(const gentity_t *ent, float *forward, float *right, float *up)
{
    AngleVectors(ent->client->ps.viewangles, forward, right, up);
}

// Turns a player. A lying one only as far as his body allows. jb_mp_s: 0x10413F50
void SetClientViewAngle(gentity_t *ent, const float *angles)
{
    playerState_t &ps = ent->client->ps;
    float newAngles[3];
    Vec3Copy(angles, newAngles);
    if ((ps.pm_flags & PMF_PRONE) && !(ps.eFlags & EF_TURRET_ACTIVE))
    {
        const float yawCap = bgv.bg_prone_yawcap.value;
        const float yaw = AngleNormalize180(AngleNormalize180(ps.proneDirection - newAngles[1]));
        if (yaw > yawCap || yaw < -yawCap)
        {
            const float excess = yaw > yawCap ? yaw - yawCap : yaw + yawCap;
            ps.delta_angles[1] += excess;
            newAngles[1] = AngleNormalize360(excess > 0.0f ? ps.proneDirection - yawCap : ps.proneDirection + yawCap);
        }
        constexpr float PITCH_CAP = 45.0f;
        const float pitch = AngleNormalize180(AngleNormalize180(ps.proneTorsoPitch - newAngles[0]));
        if (pitch > PITCH_CAP || pitch < -PITCH_CAP)
        {
            const float excess = pitch > PITCH_CAP ? pitch - PITCH_CAP : pitch + PITCH_CAP;
            ps.delta_angles[0] += excess;
            newAngles[0]
                = AngleNormalize180(excess > 0.0f ? ps.proneTorsoPitch - PITCH_CAP : ps.proneTorsoPitch + PITCH_CAP);
        }
    }
    for (int32_t i = 0; i < 3; ++i)
        ps.delta_angles[i] = AngleNormalize180(newAngles[i] - (float)ent->client->sess.cmd.angles[i] * 0.0054931640625f);
    Vec3Copy(newAngles, ent->r.currentAngles);
    Vec3Copy(newAngles, ps.viewangles);
}

// ---- names ----

// No spaces at the start, at most three together, no black. jb_mp_s: 0x10413B50
void ClientCleanName(const char *in, char *out, int32_t outSize)
{
    const int32_t maxLength = outSize - 1;
    int32_t length = 0;
    int32_t visible = 0;
    int32_t spaces = 0;
    while (const char c = *in++)
    {
        if (!length && c == ' ')
            continue;
        if (c == '^')
        {
            if (!*in)
                break;
            if (*in == '0')
            {
                ++in;
                continue;
            }
            if (length > maxLength - 2)
                break;
            out[length++] = c;
            out[length++] = *in++;
            continue;
        }
        if (c != ' ')
            spaces = 0;
        else if (++spaces > 3)
            continue;
        if (length > maxLength - 1)
            break;
        out[length++] = c;
        ++visible;
    }
    out[length] = 0;
    if (!visible)
        Net_StrCpy(out, "UnnamedPlayer", maxLength);
}

// jb_mp_s: 0x104149C0
void ClientUserinfoChanged(int32_t clientNum)
{
    gclient_t &client = g_clients[clientNum];
    clientSession_t &sess = client.sess;
    char userinfo[MAX_INFO_STRING];
    gi.getUserinfo(clientNum, userinfo, sizeof(userinfo));
    if (strchr(userinfo, '"') || strchr(userinfo, ';'))
        Net_StrCpy(userinfo, "\\name\\badinfo");
    sess.localClient = gi.isLocalClient(clientNum) ? 1 : 0;
    sess.predictItemPickup = atoi(Info_ValueForKey(userinfo, "cg_predictItems")) != 0;
    if (sess.connected == CON_CONNECTED && level.manualNameChange)
    {
        // The script decides about the new name.
        ClientCleanName(Info_ValueForKey(userinfo, "name"), sess.newnetname, sizeof(sess.newnetname));
    }
    else
    {
        ClientCleanName(Info_ValueForKey(userinfo, "name"), sess.cs.name, sizeof(sess.cs.name));
        Net_StrCpy(sess.newnetname, sess.cs.name);
        char abbreviation[8] = "";
        const char *const wanted = Info_ValueForKey(userinfo, "clanAbbrev");
        if (*wanted)
            ClientCleanName(wanted, abbreviation, 5);
        Net_StrCpy(sess.cs.clanAbbrev, abbreviation);
    }
    G_UpdateClientInfoName(clientNum, sess.cs.name, sess.cs.team);
}

// ---- connection ----

// jb_mp_s: 0x10414BC0
const char *ClientConnect(int32_t clientNum, uint16_t scriptPersId)
{
    gclient_t &client = g_clients[clientNum];
    gentity_t *const ent = &g_entities[clientNum];
    memset((void *)&client, 0, sizeof(client));
    G_ResetClientInfo(clientNum);
    clientSession_t &sess = client.sess;
    sess.connected = CON_CONNECTING;
    sess.scriptPersId = scriptPersId;
    sess.cs.team = TEAM_SPECTATOR;
    sess.sessionState = SESS_STATE_SPECTATOR;
    client.spectatorClient = -1;
    sess.forceSpectatorClient = -1;
    G_InitGentity(ent);
    ent->handler = ENT_HANDLER_NULL;
    ent->client = &client;
    ent->s.clientNum = clientNum;
    client.useHoldEntity = ENTITYNUM_NONE;
    sess.cs.clientIndex = clientNum;
    client.ps.clientNum = clientNum;
    sess.moveSpeedScaleMultiplier = 1.0f;
    client.ps.moveSpeedScaleMultiplier = 1.0f;
    ClientUserinfoChanged(clientNum);
    Scr_PlayerConnect(ent);
    CalculateRanks();
    return nullptr;
}

// jb_mp_s: 0x102EF480, the part of the game
void ClientBegin(int32_t clientNum)
{
    gclient_t &client = g_clients[clientNum];
    client.sess.connected = CON_CONNECTED;
    client.ps.pm_type = PM_SPECTATOR;
    CalculateRanks();
    Scr_Notify(&g_entities[clientNum], SL_FindString("begin"), 0);
}

// jb_mp_s: 0x10414470
void ClientDisconnect(int32_t clientNum)
{
    gclient_t &client = g_clients[clientNum];
    gentity_t *const ent = &g_entities[clientNum];
    if (g_scriptsRunning)
    {
        Scr_AddString("disconnect");
        Scr_AddString("-1");
        Scr_Notify(ent, SL_FindString("menuresponse"), 2);
    }
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        const gclient_t &other = g_clients[i];
        if (other.sess.connected != CON_DISCONNECTED && other.sess.sessionState == SESS_STATE_SPECTATOR
            && other.spectatorClient == clientNum)
            StopFollowing(&g_entities[i]);
    }
    G_FreeClientAnims(clientNum);
    HudElem_ClientDisconnect(ent);
    if (g_scriptsRunning)
        Scr_PlayerDisconnect(ent);
    G_FreeEntity(ent);
    client.sess.connected = CON_DISCONNECTED;
    memset(&client.sess.cs, 0, sizeof(client.sess.cs));
    CalculateRanks();
}

// ---- spawning ----

// jb_mp_s: 0x10414D30
void ClientSpawn(gentity_t *ent, const float *origin, const float *angles)
{
    gclient_t *const client = ent->client;
    const int32_t clientNum = ent->s.number;
    if ((client->ps.otherFlags & 4) && (client->ps.eFlags & EF_TURRET_ACTIVE))
        G_ClientStopUsingTurret(&g_entities[client->ps.viewlocked_entNum]);
    G_EntUnlink(ent);
    if (ent->r.linked)
        SV_UnlinkEntity(ent);
    ent->s.lerp.useCount = ent->useCount + 1;
    ent->s.groundEntityNum = ENTITYNUM_NONE;
    Scr_SetString(&ent->classname, SL_FindString("player"));
    ent->r.svFlags |= SVF_NOCLIENT;
    ent->clipmask = (int32_t)MASK_PLAYERSOLID;
    ent->takedamage = false;
    G_SetClientContents(ent);
    ent->handler = ENT_HANDLER_CLIENT_SPECTATOR;
    ent->flags = FL_SUPPORTS_LINKTO;
    static const float playerMins[3] = { -15.0f, -15.0f, 0.0f };
    static const float playerMaxs[3] = { 15.0f, 15.0f, 70.0f };
    Vec3Copy(playerMins, ent->r.mins);
    Vec3Copy(playerMaxs, ent->r.maxs);

    // Only the session goes on.
    const uint32_t keptFlags = client->ps.eFlags & (EF_TELEPORT_BIT | EF_VOTED);
    const int32_t spawnCount = client->ps.stats[STAT_SPAWN_COUNT];
    const clientSession_t savedSess = client->sess;
    memset((void *)client, 0, sizeof(*client));
    client->sess = savedSess;
    playerState_t &ps = client->ps;
    ps.eFlags = keptFlags;
    client->sess.cs.clientIndex = clientNum;
    ps.clientNum = clientNum;
    ps.stats[STAT_SPAWN_COUNT] = spawnCount + 1;
    ps.stats[STAT_MAX_HEALTH] = client->sess.maxHealth;
    client->spectatorClient = -1;
    client->useHoldEntity = ENTITYNUM_NONE;
    client->sess.cs.attachedVehEntNum = ENTITYNUM_NONE;
    ps.viewlocked_entNum = ENTITYNUM_NONE;
    gi.getUsercmd(clientNum, &client->sess.cmd);
    ps.eFlags ^= EF_TELEPORT_BIT;
    ps.dofNearBlur = 5.0f;
    ps.dofFarBlur = 1.5f;
    ps.throwBackGrenadeOwner = ENTITYNUM_NONE;
    ps.viewHeightTarget = 60;
    ps.viewHeightCurrent = 60.0f;
    ps.viewHeightLerpTime = 0;
    ps.viewHeightLerpPosAdj = 0.0f;
    ps.spreadOverride = 0;
    ps.spreadOverrideState = 0;
    ps.throwBackGrenadeTimeLeft = 0;
    G_SetOrigin(ent, origin);
    Vec3Copy(origin, ps.origin);
    ps.pm_flags |= PMF_RESPAWNED;
    SetClientViewAngle(ent, angles);
    client->buttons = client->sess.cmd.buttons;
    client->inactivityTime = level.time + 1000 * g_inactivity.current.integer;

    level.clientIsSpawning = 1;
    client->lastSpawnTime = level.time;
    client->sess.cmd.serverTime = level.time;
    client->sess.cmd.buttons &= ~(uint32_t)(BUTTON_PRONE | BUTTON_CROUCH);
    ps.commandTime = level.time - 100;
    ClientEndFrame(ent);
    ClientThink_real(ent, &client->sess.cmd);
    level.clientIsSpawning = 0;
    gi.playerStateToEntityState(&ps, &ent->s, true, true);
}

} // namespace qos
