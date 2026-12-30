#pragma once

// Everything the server's game needs from the rest of the engine, like the imports of the older id engines. The game
// calls nothing else, so that it can run alone (game_check.cpp). G_SetImports refuses a table with holes.

#include "database/zone/load_weapon.h"
#include "qcommon/cm_public.h"
#include "qcommon/state_structs.h"

#include <cstddef>
#include <cstdint>

namespace qos
{

enum gameDvarType_t : int32_t
{
    GAME_DVAR_BOOL,
    GAME_DVAR_INT,
    GAME_DVAR_FLOAT,
    GAME_DVAR_STRING,
    GAME_DVAR_VEC3,
    GAME_DVAR_COLOR, // 4 bytes
};

// Flags as in docs/DVARS.md, but only those that the game itself uses.
enum gameDvarFlags_t : uint32_t
{
    GAME_DVAR_CODINFO = 0x100,
    GAME_DVAR_SCRIPTINFO = 0x400,
    GAME_DVAR_EXTERNAL = 0x4000,
};

struct GameDvar
{
    const char *name;
    gameDvarType_t type;
    const char *defaultValue; // as text
    float minimum;            // int and float; no limits when both are 0
    float maximum;
    uint32_t flags;           // as in docs/DVARS.md
    const char *description;
    // Kept up to date by the engine after registerDvar.
    struct
    {
        bool enabled;
        int32_t integer;
        float value;
        float vector[3];
        const char *string;
    } current;
};

struct gclient_t;

struct gameImport_t
{
    // ---- general ----

    void (*print)(int32_t channel, const char *text);
    void (*printWarning)(int32_t channel, const char *text);
    void (*error)(const char *text); // Com_Error(ERR_DROP), must not return
    int32_t (*milliseconds)();
    void (*addCommand)(const char *text); // Cbuf_AddText

    // ---- dvars ----

    void (*registerDvar)(GameDvar *dvar);
    bool (*dvarExists)(const char *name);
    const char *(*dvarString)(const char *name); // the value as text, "" for an unknown dvar
    void (*dvarSet)(const char *name, const char *value);
    void (*dvarRegisterExternal)(const char *name, const char *value, uint32_t flags, const char *description);
    void (*dvarAddFlags)(const char *name, uint32_t flags);

    // ---- log file ----

    bool (*logOpen)(const char *name); // the file of g_log
    void (*logWrite)(const char *text);
    void (*logClose)();

    // ---- the server ----

    void (*sendServerCommand)(int32_t clientNum, int32_t type, const char *text); // -1: to all. type: 1 reliable
    void (*setConfigstring)(int32_t index, const char *text);
    const char *(*getConfigstring)(int32_t index);
    void (*getUserinfo)(int32_t clientNum, char *buffer, int32_t size);
    void (*getUsercmd)(int32_t clientNum, usercmd_t *cmd);
    void (*dropClient)(int32_t clientNum, const char *reason);
    bool (*isLocalClient)(int32_t clientNum);
    int32_t (*getGuid)(int32_t clientNum);
    int32_t (*getPing)(int32_t clientNum);
    int32_t (*addTestClient)(); // the client number, -1 when there is no slot
    int32_t (*getStat)(int32_t clientNum, int32_t index);
    const char *(*getBuyableItemName)(int32_t index); // of the weapon store
    void (*setStat)(int32_t clientNum, int32_t index, int32_t value);
    bool (*inSnapshot)(const float *origin, int32_t entNum); // he would get the entity. SV_InSnapshot
    void (*freeClientScriptPers)(); // new arrays "pers" for all clients, 0x102EF400
    // The state a client had some time ago. *time is changed to the time that was found. SV_GetArchivedClientInfo,
    // 0x102F3010.
    bool (*getArchivedClientInfo)(int32_t clientNum, int32_t *archiveTime, playerState_t *ps, clientState_t *cs);
    void (*locateGameData)(); // after num_entities changed: SV_LocateGameData
    bool (*mapExists)(const char *name);

    // ---- assets ----

    const char *(*loadRawFile)(const char *name); // null when there is none
    bool (*soundAliasExists)(const char *name);
    int32_t (*animLength)(const char *name); // ms

    // ---- the common part of client and server (src/bgame) ----

    void (*Pmove)(pmove_t *pm);
    void (*playerStateToEntityState)(playerState_t *ps, entityState_t *s, bool snap, bool handler);
    void (*evaluateTrajectory)(const trajectory_t *tr, int32_t atTime, float *result);
    void (*evaluateTrajectoryDelta)(const trajectory_t *tr, int32_t atTime, float *result);
    int32_t (*getNumWeapons)(); // with weapon 0
    const WeaponDef *(*getWeaponDef)(int32_t weapon); // of weapon 0 ("none") too
    // Looks the weapon up, and loads it when load is set. 0: none.
    int32_t (*getWeaponIndexForName)(const char *name, bool load);
    bool (*takePlayerWeapon)(playerState_t *ps, int32_t weapon); // with the alternate modes
    int32_t (*getMaxPickupableAmmo)(const playerState_t *ps, int32_t weapon);
    int32_t (*getTotalAmmoReserve)(const playerState_t *ps, int32_t weapon);
    int32_t (*getSpeed)(const playerState_t *ps, int32_t time);
    float (*getOverallDamageMultiplier)(const playerState_t *ps); // of the player type, 0x101E6280
    void (*abortTraversal)(playerState_t *ps);                      // lets go of a ladder, 0x101F6010
    void (*exitCoverDead)(playerState_t *ps, uint32_t buttons);     // Cover_ExitDead, 0x101FD150
    void (*exitAimDownSight)(playerState_t *ps);                    // PM_ExitAimDownSight, 0x1021D0E0
    void (*getSpreadForWeapon)(const playerState_t *ps, const WeaponDef *weapDef, float *minSpread, float *maxSpread);
    // The camera behind a player in cover: where it is, and the point it turns around. 0x10202560
    void (*getCoverView)(const playerState_t *ps, const float *forward, const float *right, const float *up,
        float *origin, float *anchor);
    // The place of a client at a time in the past, from the old frames of the server. SV_GetClientPositionAtTime
    bool (*getClientPositionAtTime)(int32_t clientNum, int32_t gameTime, float *position);
    // A bullet hits a dynamic entity. drawType: 0 model, 1 brush. 0x102EDD70
    void (*damageDynEntity)(int32_t id, int32_t drawType, const float *hitPos, const float *dir, int32_t damage);
    // The body of an entity that moves with the physics, at the start of its trajectory. null: it could not be made, and
    // the reason was printed. 0x1016C3D0
    void *(*createEntityPhysics)(const entityState_t *s, const char *classname);
    void (*destroyEntityPhysics)(void *body);
    bool (*getEntityPhysicsPose)(void *body, float *origin, float axis[3][3]); // false: it has come to rest
    // The solid ones with this targetname no longer stand in the way on the server. 0x10457BE0
    void (*startDynEntPhysics)(const char *targetname);
    bool (*setFireType)(playerState_t *ps, int32_t fireType); // BG_SetFireType. false: the weapon does not have it
    // BG_AnimScriptEvent: starts the animation of an event of the player. Returns its length in ms, or -1.
    int32_t (*animScriptEvent)(playerState_t *ps, int32_t event, bool isContinue, bool force);
};

// The tables of the engine. Every member must be set, or it is an error.
void G_SetImports(const gameImport_t &imports);
extern gameImport_t gi;

} // namespace qos
