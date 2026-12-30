#pragma once

// What the engine and the server call of the server's game. g_local.h has the same functions for the game itself.

#include "qcommon/cm_world.h"
#include "qcommon/state_structs.h"

#include <cstdint>

namespace qos
{

class NetArgs;

// Gives the server its game (SV_SetGame), the game its engine (G_SetImports) and the script engine its functions
// (scr_host). Once, after Net_SetHost and before the first map.
void G_ConnectServer();
void G_RegisterDvars(); // g_dvars.cpp

// BG_SetAnimHooks was called: from the next map on the players have animations. Without it they stand still.
void G_UsePlayerAnims(bool enabled);

// SUQOS: DEVIATION - the bots of the Client mod (src/botlib).
struct gentity_t;
struct GameBotHooks
{
    void (*runFrame)() = nullptr; // before each frame of the game
    void (*playerDied)(const gentity_t *self, const gentity_t *attacker, int32_t weapon) = nullptr;
};
void G_SetBotHooks(const GameBotHooks &hooks);
void G_NotifyBotsOfDeath(const gentity_t *self, const gentity_t *attacker, int32_t weapon);

// ---- for g_server.cpp ----

void G_InitGame(int32_t levelTime, uint32_t randomSeed, bool restart, bool savepersist);
void G_ShutdownGame(bool freeScripts);
void G_RunFrame(int32_t levelTime);
void G_RegisterWeapon(int32_t weapon);
const char *ClientConnect(int32_t clientNum, uint16_t scriptPersId);
void ClientBegin(int32_t clientNum);
void ClientDisconnect(int32_t clientNum);
void ClientUserinfoChanged(int32_t clientNum);
void ClientCommand(int32_t clientNum, const NetArgs &args);
void ClientThink(int32_t clientNum);
const CMEntityClusters &G_GetEntityClusters(int32_t entnum);
clientState_t *G_GetClientState(int32_t clientNum);
int32_t G_GetClientArchiveTime(int32_t clientNum);
void G_SetClientArchiveTime(int32_t clientNum, int32_t time);
void G_SetPerk(int32_t clientNum, const char *name);
void G_AddLeanToPosition(float *position, float viewYaw, float leanFrac, float viewRoll, float leanDist);
void Scr_ParseGameTypeList(); // before a map starts
bool Scr_IsValidGameType(const char *name);
const char *Scr_GetRandomGameType();
bool ConsoleCommand(const NetArgs &args); // of the server's console. false: it is not one of the game
// jb_mp_s: 0x10194310
void G_SetLastServerTime(int32_t clientNum, int32_t serverTime);
playerState_t *G_GetPlayerState(int32_t clientNum);
bool GetFollowPlayerState(int32_t clientNum, playerState_t *ps);
int32_t G_GetClientScore(int32_t clientNum);
float G_GetFogOpaqueDistSqrd();
bool G_GetSavePersist();
void G_ClearSavePersist();
void G_NotifySwamped();
void *G_GetEntityArray(int32_t *count, int32_t *size);
bool G_IsMousetrapEntity(int32_t entnum);

// The strings that the code shares with the scripts. For the server and for the client game.
void GScr_LoadConsts();

} // namespace qos
