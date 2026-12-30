// Connects the game with the server (src/server), the movement (src/bgame) and the script engine.

#include "g_import.h"
#include "g_public.h"
#include "g_script.h"

#include "DynEntity/dynentity.h"
#include "bgame/bg_cover.h"
#include "bgame/bg_local.h"
#include "bgame/bg_playertypes.h"
#include "bgame/bg_public.h"
#include "bgame/bg_weapons.h"
#include "cgame/cg_buyable_items.h"
#include "database/db_consolation.h"
#include "database/db_loosefiles.h"
#include "database/zone/load_menu.h"
#include "database/zone/load_model.h"
#include "database/zone/zone_registry.h"
#include "physics/phys_main.h"
#include "qcommon/cm_public.h"
#include "qcommon/cm_surfaceflags.h"
#include "qcommon/com_base.h"
#include "server/sv_local.h"
#include "ui/ui_public.h"
#include "xanim/dobj.h"
#include "xanim/dobj_management.h"
#include "xanim/xanim.h"
#include "xanim/xanim_math.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>

namespace qos
{

using namespace bg_math;

// From g_local.h and the files of the game. That header has names that the server uses for other things.
void G_PlayerEvent(int32_t clientNum, int32_t event);
void G_TraceCapsule(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
    int32_t passEntityNum, uint32_t contentmask);

// ---- dvars ----

struct ConnectedDvar
{
    GameDvar *dvar;
    const NetDvarValue *value;
};
static std::vector<ConnectedDvar> s_dvars;

static void ReadDvar(const ConnectedDvar &connected)
{
    GameDvar &dvar = *connected.dvar;
    switch (dvar.type)
    {
    case GAME_DVAR_BOOL:
        dvar.current.enabled = connected.value->enabled;
        dvar.current.integer = connected.value->enabled;
        break;
    case GAME_DVAR_INT:
        dvar.current.integer = connected.value->integer;
        break;
    case GAME_DVAR_FLOAT:
        dvar.current.value = connected.value->value;
        break;
    case GAME_DVAR_STRING:
        dvar.current.string = connected.value->string;
        break;
    default:
        Net_Error(NET_ERR_DROP, "the game has no use for the type of the dvar %s", dvar.name);
    }
}

// The values of the engine for the next call into the game.
static void ReadDvars()
{
    for (const ConnectedDvar &connected : s_dvars)
        ReadDvar(connected);
}

static void RegisterDvar(GameDvar *dvar)
{
    static const NetDvarType types[] = { NET_DVAR_BOOL, NET_DVAR_INT, NET_DVAR_FLOAT, NET_DVAR_STRING };
    if (dvar->type > GAME_DVAR_STRING)
        Net_Error(NET_ERR_DROP, "the dvar %s has a type that the server does not know", dvar->name);
    const bool isInt = dvar->type == GAME_DVAR_INT;
    const bool hasLimits = dvar->minimum != 0.0f || dvar->maximum != 0.0f;
    const double lowest = isInt ? NET_DVAR_INT_MIN : -NET_DVAR_ANY;
    const double highest = isInt ? NET_DVAR_INT_MAX : NET_DVAR_ANY;
    NetDvarDef def{};
    def.name = dvar->name;
    def.type = types[dvar->type];
    def.defaultValue = dvar->defaultValue;
    def.minimum = hasLimits ? dvar->minimum : lowest;
    def.maximum = hasLimits && dvar->maximum < highest ? dvar->maximum : highest;
    def.flags = (uint16_t)dvar->flags;
    def.description = dvar->description;
    const ConnectedDvar connected{ dvar, net_host.registerDvar(def) };
    ReadDvar(connected);
    for (const ConnectedDvar &other : s_dvars)
    {
        if (other.dvar == dvar)
            return;
    }
    s_dvars.push_back(connected);
}

static bool DvarExists(const char *name)
{
    // The host can only look for one by its flags.
    static const char *wanted;
    static bool found;
    wanted = name;
    found = false;
    net_host.visitDvars(0xFFFF, [](const char *other, const char *) {
        if (_stricmp(other, wanted) == 0)
            found = true;
    });
    return found || *net_host.dvarString(name);
}

static void RegisterExternalDvar(const char *name, const char *value, uint32_t flags, const char *description)
{
    NetDvarDef def{};
    def.name = name;
    def.type = NET_DVAR_STRING;
    def.defaultValue = value;
    def.flags = (uint16_t)flags;
    def.description = description;
    net_host.registerDvar(def);
    net_host.setDvar(name, value);
}

// ---- the server ----

static void GetUserinfo(int32_t clientNum, char *buffer, int32_t size)
{
    char userinfo[MAX_INFO_STRING];
    SV_GetUserinfo(clientNum, userinfo);
    Net_StrCpy(buffer, userinfo, size);
}

static void LocateGameData()
{
    int32_t count;
    int32_t size;
    void *const entities = G_GetEntityArray(&count, &size);
    SV_LocateGameData((svEntityHead_t *)entities, count, size);
}

// A new array pers for all who are connected. jb_mp_s: 0x102EF400
static void FreeClientScriptPers()
{
    if (!svs)
        return;
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        client_t &client = svs->clients[i];
        if (client.state < CS_CONNECTED)
            continue;
        if (client.scriptId)
            Scr_ReleaseObject(client.scriptId);
        client.scriptId = Scr_AllocArray();
    }
}

// ---- assets ----

static const char *LoadRawFile(const char *name)
{
    const auto *const file = (const RawFile *)DB_FindXAssetHeader(ASSET_TYPE_RAWFILE, name, false);
    return file ? file->buffer : nullptr;
}

static int32_t AnimLength(const char *name)
{
    const auto *const parts = (const XAnimParts *)DB_FindXAssetHeader(ASSET_TYPE_XANIMPARTS, name, false);
    return parts && parts->framerate > 0.0f ? (int32_t)((float)parts->numframes / parts->framerate * 1000.0f) : 0;
}

// The zone of the map in one of the language folders.
static bool MapExists(const char *name)
{
    namespace fs = std::filesystem;
    std::error_code error;
    const std::string basePath = net_host.dvarString("fs_basepath");
    const fs::path zones = fs::path(basePath.empty() ? "." : basePath) / "zone";
    for (const fs::directory_entry &folder : fs::directory_iterator(zones, error))
    {
        if (fs::exists(folder.path() / (std::string(name) + ".ff"), error))
            return true;
    }
    return false;
}

// ---- physicslaunch() ----

// jb_mp_s: 0x1016C3D0
static void *CreateEntityPhysics(const entityState_t *s, const char *classname)
{
    const trajectory_t &pos = s->lerp.pos;
    const trajectory_t &apos = s->lerp.apos;
    PhysPreset madePreset{};
    const PhysPreset *preset;
    gjk_base_t *geom;
    const char *name = classname;
    if (strcmp(name, "script_brushmodel") == 0)
    {
        const uint32_t brushModel = (uint32_t)s->index;
        float mins[3];
        float maxs[3];
        CM_ModelBounds(brushModel, mins, maxs);
        const float size[3] = { maxs[0] - mins[0], maxs[1] - mins[1], maxs[2] - mins[2] };
        Phys_MakeDefaultPreset(&madePreset, SURF_TYPEINDEX(CM_ModelSurfaceFlags(brushModel)), size);
        preset = &madePreset;
        geom = Phys_CreateBrushModelGeom(brushModel, (uintptr_t)s, false);
    }
    else
    {
        const DObj_s *const obj = Com_GetServerDObj(s->number);
        if (!obj) // SUQOS: DEVIATION - the DLL reads from null.
        {
            Net_PrintWarning(1, "Failed to create physics object for '%s'.  No model.\n", name);
            return nullptr;
        }
        const XModel *const model = obj->models[0];
        name = model->name;
        preset = model->physPreset;
        if (!preset)
        {
            Net_PrintWarning(1, "Failed to create physics object for '%s'.  No physics preset.\n", name);
            return nullptr;
        }
        geom = Phys_CreateModelGeom(model, (uintptr_t)s, false);
    }

    // ScriptMover_LaunchPhysics has put the angles in two of the numbers.
    const float angles[3] = { ShortToAngle((int16_t)apos.trTime), ShortToAngle((int16_t)(apos.trTime >> 16)),
        ShortToAngle((int16_t)apos.trDuration) };
    float quat[4];
    anim_math::AnglesToQuat(angles, quat);
    PhysObj *const body = Phys_ObjCreate(PHYS_WORLD_DYNENT, pos.trBase, quat, geom, preset, s->number);
    if (!body)
    {
        Net_PrintWarning(1, "Failed to create physics object for '%s'.\n", name);
        return nullptr;
    }
    if (body->refCount == 1)
    {
        float direction[3];
        Vec3Copy(apos.trDelta, direction);
        const float force = Vec3Normalize(direction);
        Phys_ObjBulletImpact(body, apos.trBase, direction, force, preset->bulletForceScale);
    }
    return body;
}

static bool GetEntityPhysicsPose(void *body, float *origin, float axis[3][3])
{
    float quat[4];
    Phys_ObjGetPose((const PhysObj *)body, origin, quat);
    anim_math::ConvertQuatToMat(quat, 2.0f, axis);
    return !Phys_ObjIsAsleep((const PhysObj *)body);
}

// ---- the log ----

static intptr_t s_logFile;

static bool OpenLog(const char *name)
{
    s_logFile = base::OpenLogFile(name);
    return s_logFile != 0;
}

static void CloseLog()
{
    base::CloseLogFile(s_logFile);
    s_logFile = 0;
}

static gameImport_t MakeImports()
{
    gameImport_t imports{};
    imports.print = net_host.print;
    imports.printWarning = net_host.printWarning;
    imports.error = [](const char *text) { Net_Error(NET_ERR_DROP, "%s", text); };
    imports.milliseconds = net_host.milliseconds;
    imports.addCommand = net_host.addCommandText;
    imports.registerDvar = RegisterDvar;
    imports.dvarExists = DvarExists;
    imports.dvarString = net_host.dvarString;
    imports.dvarSet = [](const char *name, const char *value) {
        net_host.setDvar(name, value);
        ReadDvars();
    };
    imports.dvarRegisterExternal = RegisterExternalDvar;
    imports.dvarAddFlags = [](const char *name, uint32_t flags) {
        const std::string value = net_host.dvarString(name);
        NetDvarDef def{};
        def.name = name;
        def.type = NET_DVAR_STRING;
        def.defaultValue = value.c_str();
        def.flags = (uint16_t)flags;
        def.description = "External Dvar";
        net_host.registerDvar(def); // an existing one keeps its value and gets the flags
    };
    imports.logOpen = OpenLog;
    imports.logWrite = [](const char *text) { base::WriteLogFile(s_logFile, text); };
    imports.logClose = CloseLog;

    imports.sendServerCommand = [](int32_t clientNum, int32_t type, const char *text) {
        SV_GameSendServerCommand(clientNum, (svscmd_type)type, text);
    };
    imports.setConfigstring = SV_SetConfigstring;
    imports.getConfigstring = SV_GetConfigstringConst;
    imports.getUserinfo = GetUserinfo;
    imports.getUsercmd = SV_GetUsercmd;
    imports.dropClient = SV_GameDropClient;
    imports.isLocalClient = SV_IsLocalClient;
    imports.getGuid = [](int32_t clientNum) {
        return clientNum >= 0 && clientNum < sv_maxclients.Int() ? svs->clients[clientNum].guid : 0;
    };
    imports.getPing = SV_GetClientPing;
    imports.addTestClient = SV_AddTestClient;
    imports.getStat = SV_GetClientStat;
    imports.getBuyableItemName = CG_GetBuyableItemName;
    imports.setStat = SV_SetClientStat;
    imports.inSnapshot = SV_InSnapshot;
    imports.freeClientScriptPers = FreeClientScriptPers;
    imports.getArchivedClientInfo = SV_GetArchivedClientInfo;
    imports.locateGameData = LocateGameData;
    imports.mapExists = MapExists;
    imports.getClientPositionAtTime = SV_GetClientPositionAtTime;

    imports.loadRawFile = LoadRawFile;
    imports.soundAliasExists
        = [](const char *name) { return DB_FindXAssetHeader(ASSET_TYPE_SOUND, name, false) != nullptr; };
    imports.animLength = AnimLength;

    imports.Pmove = [](pmove_t *pm) { Pmove(pm, false); };
    imports.playerStateToEntityState = [](playerState_t *ps, entityState_t *s, bool snap, bool handler) {
        BG_PlayerStateToEntityState(ps, s, snap, handler ? PMOVE_HANDLER_SERVER : PMOVE_HANDLER_CLIENT);
    };
    imports.evaluateTrajectory = BG_EvaluateTrajectory;
    imports.evaluateTrajectoryDelta = BG_EvaluateTrajectoryDelta;
    imports.getNumWeapons = BG_GetNumWeapons;
    imports.getWeaponDef = [](int32_t weapon) { return BG_GetWeaponDef((uint32_t)weapon); };
    imports.getWeaponIndexForName = [](const char *name, bool load) {
        return load ? BG_GetWeaponIndexForName(name, G_RegisterWeapon) : BG_FindWeaponIndexForName(name);
    };
    imports.takePlayerWeapon = [](playerState_t *ps, int32_t weapon) { return BG_TakePlayerWeapon(ps, weapon, true); };
    imports.getMaxPickupableAmmo = BG_GetMaxPickupableAmmo;
    imports.getTotalAmmoReserve = BG_GetTotalAmmoReserve;
    imports.getSpeed = [](const playerState_t *ps, int32_t) { return BG_GetPlayerSpeed(ps); };
    imports.getOverallDamageMultiplier = BG_GetPlayerOverallDamageMultiplier;
    imports.abortTraversal = [](playerState_t *ps) { Traversal_Hit(ps, -1); };
    imports.exitCoverDead = [](playerState_t *ps, uint32_t buttons) { Cover_ExitDead(ps, -1, buttons); };
    imports.exitAimDownSight = PM_ExitAimDownSight;
    imports.getSpreadForWeapon = BG_GetSpreadForWeapon;
    imports.getCoverView = Cover_GetCameraPos;
    imports.damageDynEntity = [](int32_t id, int32_t drawType, const float *hitPos, const float *dir, int32_t damage) {
        if (id != DYNENT_NONE)
            DynEntSv_Damage((uint32_t)id, (DynEntityDrawType)drawType, hitPos, dir, damage, false);
    };
    imports.createEntityPhysics = CreateEntityPhysics;
    imports.destroyEntityPhysics = [](void *body) { Phys_ObjDestroy((PhysObj *)body); };
    imports.getEntityPhysicsPose = GetEntityPhysicsPose;
    imports.startDynEntPhysics = DynEntSv_StartPhysics;
    imports.setFireType = [](playerState_t *ps, int32_t fireType) { return BG_SetFireType(ps, (uint32_t)fireType); };
    imports.animScriptEvent = [](playerState_t *ps, int32_t event, bool isContinue, bool force) {
        return BG_AnimScriptEvent(ps, (scriptAnimEventTypes_t)event, isContinue, force);
    };
    return imports;
}

// ---- what the server calls ----

extern bgs_t level_bgs;

// While the game runs, the shared code works on the state of the server.
class ServerBgs
{
public:
    ServerBgs()
        : m_saved(bgs)
    {
        bgs = &level_bgs;
        ReadDvars();
    }
    ~ServerBgs() { bgs = m_saved; }
    ServerBgs(const ServerBgs &) = delete;
    ServerBgs &operator=(const ServerBgs &) = delete;

private:
    bgs_t *m_saved;
};

static GameBotHooks g_botHooks;

void G_SetBotHooks(const GameBotHooks &hooks)
{
    g_botHooks = hooks;
}

void G_NotifyBotsOfDeath(const gentity_t *self, const gentity_t *attacker, int32_t weapon)
{
    if (g_botHooks.playerDied)
        g_botHooks.playerDied(self, attacker, weapon);
}

static SVGame MakeGame()
{
    g_findCustomScripts = [] {
        std::vector<std::string> names;
        if (DB_UsesConsolation())
            for (const char *const folder : { "scripts", "scripts/mp" })
                for (std::string &name : DB_FindLooseFiles(folder, ".gsc"))
                    names.push_back(std::move(name));
        return names;
    };
    SVGame game;
    game.init = [](int32_t levelTime, int32_t randomSeed, bool restart, bool savePersist) {
        ReadDvars();
        G_InitGame(levelTime, (uint32_t)randomSeed, restart, savePersist);
    };
    game.shutdown = [](bool isEnd) {
        G_ShutdownGame(isEnd);
        if (isEnd)
            BG_ReleaseWeaponTable(WEAPON_TABLE_SERVER);
    };
    game.runFrame = [](int32_t levelTime) {
        ReadDvars();
        if (g_botHooks.runFrame)
        {
            const ServerBgs serverBgs;
            g_botHooks.runFrame();
        }
        G_RunFrame(levelTime);
    };
    game.clientConnect = [](int32_t clientNum, uint16_t scriptPersId) {
        const ServerBgs serverBgs;
        return ClientConnect(clientNum, scriptPersId);
    };
    game.clientBegin = [](int32_t clientNum) {
        const ServerBgs serverBgs;
        ClientBegin(clientNum);
    };
    game.clientDisconnect = [](int32_t clientNum) {
        const ServerBgs serverBgs;
        ClientDisconnect(clientNum);
    };
    game.clientUserinfoChanged = ClientUserinfoChanged;
    game.clientCommand = [](int32_t clientNum, const NetArgs &args) {
        const ServerBgs serverBgs;
        ClientCommand(clientNum, args);
    };
    game.consoleCommand = ConsoleCommand;
    game.clientThink = [](int32_t clientNum) {
        const ServerBgs serverBgs;
        ClientThink(clientNum);
    };
    game.setLastServerTime = G_SetLastServerTime;
    game.entityClusters = G_GetEntityClusters;
    game.playerState = G_GetPlayerState;
    game.clientState = G_GetClientState;
    game.getArchiveTime = G_GetClientArchiveTime;
    game.setArchiveTime = G_SetClientArchiveTime;
    game.clientScore = G_GetClientScore;
    game.weaponCount = BG_GetNumWeapons;
    game.setPerk = G_SetPerk;
    game.notifySwamped = G_NotifySwamped;
    game.fogOpaqueDistSqrd = G_GetFogOpaqueDistSqrd;
    game.parseGameTypeList = Scr_ParseGameTypeList;
    game.isValidGameType = Scr_IsValidGameType;
    game.randomGameType = Scr_GetRandomGameType;
    game.savePersist = G_GetSavePersist;
    game.clearSavePersist = G_ClearSavePersist;
    game.initScriptPers = [](int32_t, uint16_t *scriptPersId) { *scriptPersId = Scr_AllocArray(); };
    game.freeScriptPers = [](uint16_t *scriptPersId) {
        if (*scriptPersId)
            Scr_ReleaseObject(*scriptPersId);
        *scriptPersId = 0;
    };
    // No stock multiplayer map has a destructible: only the end of the list. docs/NET_PROTOCOL.md
    game.writeDestructibles = [](msg_t *msg) { MSG_WriteShort(msg, ENTITYNUM_NONE); };
    return game;
}

void G_ConnectServer()
{
    G_SetImports(MakeImports());
    // What animations tell the scripts of an entity.
    g_xanimHooks.serverNotify = [](uint32_t entnum, uint32_t notifyName, uint32_t notetrackName) {
        Scr_AddConstString((scrString_t)notetrackName);
        Scr_NotifyNum(entnum, SCR_CLASS_ENTITY, (scrString_t)notifyName, 1);
    };
    g_xanimHooks.addNotetrackTime = [](float time) {
        Scr_AddFloat(time);
        Scr_AddArray();
    };
    g_xanimHooks.isServerThread = [] { return bgs && bgs->anim_user != 0; };
    SV_SetGame(MakeGame());
    Scr_ConnectGame();
    PmoveHandler handler{};
    handler.trace = G_TraceCapsule;
    handler.playerEvent = G_PlayerEvent;
    BG_SetPmoveHandler(PMOVE_HANDLER_SERVER, handler);
    G_RegisterDvars();
}

} // namespace qos
