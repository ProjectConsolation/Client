// Loading the scripts, the callbacks into them, and the functions they call.

#include "g_dvars.h"
#include "g_local.h"

#include "EffectsCore/fx_system.h"
#include "bgame/bg_math.h"
#include "database/zone/load_menu.h"
#include "database/zone/zone_registry.h"
#include "qcommon/msg_netfields.h"
#include "server/net_host.h"
#include "xanim/xanim_math.h"
#include "universal/snap_float.h"

#include <string>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace qos
{

using namespace anim_math;

scr_data_t g_scr_data;


static const float vec3_origin[3]{};
static constexpr float RAD_TO_DEG = 57.295779513f;
static constexpr float DEG_TO_RAD = 0.017453292f;

// ---- what is missing ----

static MissingBuiltin s_missing[256];
static int32_t s_missingCount;

void Scr_MissingBuiltin(const char *name, uint32_t address)
{
    int32_t i = 0;
    while (i < s_missingCount && s_missing[i].address != address)
        ++i;
    if (i == s_missingCount && s_missingCount < (int32_t)std::size(s_missing))
        s_missing[s_missingCount++] = { name, address, 0 };
    if (i < s_missingCount)
        ++s_missing[i].calls;
    Scr_Error(va("SUQOS: the builtin '%s' (0x%08X) is not written yet", name, address));
}

int32_t Scr_GetMissingBuiltins(const MissingBuiltin **list)
{
    *list = s_missing;
    return s_missingCount;
}

// ---- names ----

const char *const g_modNames[MOD_NUM] = { "MOD_UNKNOWN", "MOD_PISTOL_BULLET", "MOD_RIFLE_BULLET", "MOD_GRENADE",
    "MOD_GRENADE_SPLASH", "MOD_PROJECTILE", "MOD_PROJECTILE_SPLASH", "MOD_MELEE", "MOD_HEAD_SHOT", "MOD_QK_NORMAL",
    "MOD_QK_SPECIAL", "MOD_PROXMINE", "MOD_COLLATERAL", "MOD_CONCUSSION_GRENADE", "MOD_FLASHBANG", "MOD_CRUSH",
    "MOD_TELEFRAG", "MOD_FALLING", "MOD_SUICIDE", "MOD_TRIGGER_HURT", "MOD_EXPLOSIVE", "MOD_IMPACT",
    "MOD_FORCE_EXPLOSION" };

// jb_mp_s: 0x10553198
extern const char *const g_hintStrings[] = { "", "HINT_NOICON", "HINT_ACTIVATE", "HINT_ACTIVATE_HOLD",
    "HINT_QUICKKILL", "HINT_QUICKKILL2", "HINT_BUTTON_INTERACTION", "HINT_BUTTON_GREY", "HINT_MELEE",
    "HINT_PHONE_DOWNLOAD", "HINT_PHONE_UPLOAD", "HINT_PHONE_ELECPICK", "HINT_PHONE_MECHPICK", "HINT_DOOR",
    "HINT_MOVEBODY", "HINT_MOVEBODY_DRAG", "HINT_JUMP", "HINT_COVER_ENTER", "HINT_COVER_EXIT",
    "HINT_COVER_CORNER_TRANS", "HINT_COVER_CORNER_TRANS", "HINT_COVER_DASH", "HINT_COVER_DASH_COPLANAR", "HINT_CLIMB",
    nullptr };

int32_t G_IndexForMeansOfDeath(const char *name)
{
    for (int32_t i = 0; i < MOD_NUM; ++i)
    {
        if (_stricmp(name, g_modNames[i]) == 0)
            return i;
    }
    G_PrintWarning("Unknown means of death \"%s\"\n", name);
    return MOD_UNKNOWN;
}

// jb_mp_s: 0x1016E810
int32_t G_MeansOfDeathFromScriptParam(uint32_t index)
{
    return G_IndexForMeansOfDeath(SL_ConvertToString(Scr_GetConstString(index)));
}

team_t G_TeamFromString(const char *name)
{
    if (strcmp(name, "allies") == 0)
        return TEAM_ALLIES;
    if (strcmp(name, "axis") == 0)
        return TEAM_AXIS;
    return (team_t)-1;
}

// ---- loading ----

static int32_t GScr_LoadScriptAndLabel(const char *filename, const char *label, bool required)
{
    if (!Scr_LoadScript(filename))
    {
        if (required)
            G_Error("\x15"
                    "Could not find script '%s'",
                filename);
        return 0;
    }
    const int32_t handle = Scr_GetFunctionHandle(filename, label);
    if (!handle && required)
        G_Error("\x15"
                "Could not find label '%s' in script '%s'",
            label, filename);
    return handle;
}

// jb_mp_s: 0x101A8A70
static void GScr_LoadGameTypeScript()
{
    const char *const callbacks = "maps/mp/gametypes/_callbacksetup";
    g_scr_data.gametypeMain = GScr_LoadScriptAndLabel(va("maps/mp/gametypes/%s", g_gametype.current.string), "main", true);
    g_scr_data.startupgametype = GScr_LoadScriptAndLabel(callbacks, "CodeCallback_StartGameType", true);
    g_scr_data.playerconnect = GScr_LoadScriptAndLabel(callbacks, "CodeCallback_PlayerConnect", true);
    g_scr_data.playerdisconnect = GScr_LoadScriptAndLabel(callbacks, "CodeCallback_PlayerDisconnect", true);
    g_scr_data.playerdamage = GScr_LoadScriptAndLabel(callbacks, "CodeCallback_PlayerDamage", true);
    g_scr_data.playerkilled = GScr_LoadScriptAndLabel(callbacks, "CodeCallback_PlayerKilled", true);
    g_scr_data.playerlaststand = GScr_LoadScriptAndLabel(callbacks, "CodeCallback_PlayerLastStand", true);
}

// SUQOS: DEVIATION - the custom scripts of the Client mod. (gsc.cpp there)
std::vector<std::string> (*g_findCustomScripts)();
static std::vector<int32_t> s_customMains, s_customInits;

static void GScr_LoadCustomScripts()
{
    s_customMains.clear();
    s_customInits.clear();
    if (!g_findCustomScripts)
        return;
    for (const std::string &name : g_findCustomScripts())
    {
        if (!Scr_LoadScript(name.c_str()))
            continue;
        if (const int32_t handle = Scr_GetFunctionHandle(name.c_str(), "main"))
            s_customMains.push_back(handle);
        if (const int32_t handle = Scr_GetFunctionHandle(name.c_str(), "init"))
            s_customInits.push_back(handle);
        G_Printf("Loaded the custom script %s\n", name.c_str());
    }
}

void GScr_RunCustomScripts(bool isStart)
{
    for (const int32_t handle : isStart ? s_customMains : s_customInits)
        Scr_FreeThread(Scr_ExecThread(handle, 0));
}

// jb_mp_s: 0x101A8D90
void GScr_LoadScripts()
{
    Scr_BeginLoadScripts();
    g_scr_data.delete_ = GScr_LoadScriptAndLabel("codescripts/delete", "main", true);
    g_scr_data.initstructs = GScr_LoadScriptAndLabel("codescripts/struct", "initstructs", true);
    g_scr_data.createstruct = GScr_LoadScriptAndLabel("codescripts/struct", "createstruct", true);
    GScr_LoadGameTypeScript();
    GScr_LoadCustomScripts();
    // The script of the map does not have to exist.
    g_scr_data.levelscript = GScr_LoadScriptAndLabel(va("maps/mp/%s", gi.dvarString("mapname")), "main", false);

    Scr_PostCompileScripts();
    for (uint32_t i = 0; i < SCR_CLASS_COUNT; ++i)
        Scr_SetClassMap(i);
    GScr_AddFieldsForEntity();
    GScr_AddFieldsForHudElems();
    Scr_AddFieldsForRadiant(); // the keys of map entities, for G_SetEntityScriptVariable
    Scr_EndLoadScripts();
}

// jb_mp_s: 0x10197860
void GScr_FreeScripts()
{
    for (corpseInfo_t &corpse : g_scr_data.playerCorpseInfo)
    {
        if (corpse.entnum >= 0)
        {
            G_FreeEntity(&g_entities[corpse.entnum]);
            corpse.entnum = -1;
        }
    }
    for (uint32_t i = 0; i < SCR_CLASS_COUNT; ++i)
        Scr_RemoveClassMap(i);
}

static void Scr_RunMain(int32_t handle)
{
    Scr_FreeThread(Scr_ExecThread(handle, 0));
}

void Scr_LoadGameType()
{
    Scr_RunMain(g_scr_data.gametypeMain);
}

void Scr_LoadLevel()
{
    if (g_scr_data.levelscript)
        Scr_RunMain(g_scr_data.levelscript);
}

void Scr_StartupGameType()
{
    Scr_RunMain(g_scr_data.startupgametype);
}

// ---- callbacks ----

void Scr_PlayerConnect(gentity_t *self)
{
    Scr_FreeThread((uint16_t)Scr_ExecEntThread(self, g_scr_data.playerconnect, 0));
}

void Scr_PlayerDisconnect(gentity_t *self)
{
    Scr_FreeThread((uint16_t)Scr_ExecEntThread(self, g_scr_data.playerdisconnect, 0));
}

static void Scr_AddVectorOrUndefined(const float *vector)
{
    if (vector)
        Scr_AddVector(vector);
    else
        Scr_AddUndefined();
}

static const char *Scr_WeaponName(int32_t weapon)
{
    return weapon < 0 ? "none" : gi.getWeaponDef(weapon)->szInternalName;
}

static void Scr_AddMeansOfDeath(int32_t mod)
{
    Scr_AddString(mod >= 0 && mod < MOD_NUM ? g_modNames[mod] : "badMOD");
}

// The last parameter goes first. jb_mp_s: 0x101A1CD0
void Scr_PlayerDamage(gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int32_t damage, int32_t dflags,
    int32_t meansOfDeath, int32_t weapon, const float *point, const float *dir, hitLocation_t hitLoc,
    int32_t timeOffset)
{
    Scr_AddInt(timeOffset);
    Scr_AddString(G_GetHitLocationString(hitLoc));
    Scr_AddVectorOrUndefined(dir);
    Scr_AddVectorOrUndefined(point);
    Scr_AddString(Scr_WeaponName(weapon));
    Scr_AddMeansOfDeath(meansOfDeath);
    Scr_AddInt(dflags);
    Scr_AddInt(damage);
    Scr_AddEntity(attacker);
    Scr_AddEntity(inflictor);
    Scr_FreeThread((uint16_t)Scr_ExecEntThread(self, g_scr_data.playerdamage, 10));
}

// jb_mp_s: 0x101A1B50
void Scr_PlayerKilled(gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int32_t damage, int32_t meansOfDeath,
    int32_t weapon, const float *dir, hitLocation_t hitLoc, int32_t psTimeOffset, int32_t deathAnimDuration)
{
    Scr_AddInt(deathAnimDuration);
    Scr_AddInt(psTimeOffset);
    Scr_AddString(G_GetHitLocationString(hitLoc));
    Scr_AddVectorOrUndefined(dir);
    Scr_AddString(Scr_WeaponName(weapon));
    Scr_AddMeansOfDeath(meansOfDeath);
    Scr_AddInt(damage);
    Scr_AddEntity(attacker);
    Scr_AddEntity(inflictor);
    Scr_FreeThread((uint16_t)Scr_ExecEntThread(self, g_scr_data.playerkilled, 9));
}

// ---- messages ----

static const char *Scr_GetPlayerMessageName(uint32_t index)
{
    const gentity_t *const ent = Scr_GetEntity(index);
    if (!ent->client)
        Scr_ParamError(index, "Entity is not a player");
    const clientState_t &cs = ent->client->sess.cs;
    return cs.clanAbbrev[0] ? va("[%s]%s^7", cs.clanAbbrev, cs.name) : va("%s^7", cs.name);
}

// Joins the parameters. A reference to a text starts with character 20, plain text and names with 21.
// jb_mp_s: 0x101A52F0
void Scr_ConstructMessageString(int32_t firstParmIndex, int32_t lastParmIndex, const char *errorContext, char *string,
    uint32_t stringLimit)
{
    uint32_t used = 0;
    bool prevWasLocalized = true;
    for (int32_t parm = firstParmIndex; parm <= lastParmIndex; ++parm)
    {
        const uint32_t index = (uint32_t)parm;
        const int32_t type = Scr_GetType(index);
        const char *token;
        bool localized = false;
        if (type == SCR_VAR_ISTRING)
        {
            token = Scr_GetIString(index);
            localized = true;
        }
        else if (type == SCR_VAR_POINTER && Scr_GetPointerType(index) == SCR_VAR_ENTITY)
        {
            token = Scr_GetPlayerMessageName(index);
        }
        else
        {
            token = Scr_GetString(index);
            bool hasLetters = false;
            for (const char *c = token; *c && !hasLetters; ++c)
            {
                if (*c >= 20 && *c <= 22)
                    Scr_ParamError(index, va("bad escape character (%i) present in string", *c));
                hasLetters = isalpha((uint8_t)*c) != 0;
            }
            if (hasLetters && loc_warnings.current.enabled)
            {
                if (loc_warningsAsErrors.current.enabled)
                    G_Error("non-localized %s strings are not allowed to have letters in them: \"%s\"", errorContext,
                        token);
                gi.printWarning(17, va("WARNING: Non-localized %s string is not allowed to have letters in it. Must be "
                                       "changed over to a localized string: \"%s\"\n",
                                        errorContext, token));
            }
        }
        const uint32_t length = (uint32_t)strlen(token);
        if (used + length + 1 >= stringLimit)
            Scr_ParamError(index, va("%s is too long. Max length is %i\n", errorContext, stringLimit));
        if (localized)
        {
            if (used)
                string[used++] = 20;
            prevWasLocalized = true;
        }
        else
        {
            // Two literals in a row have nothing between them: "&&1 of &&2" with 1 and 22 gives "122 of &&2".
            if (prevWasLocalized && length)
                string[used++] = 21;
            prevWasLocalized = false;
        }
        for (uint32_t i = 0; i < length; ++i)
            string[used++] = token[i] >= 20 && token[i] <= 22 ? '.' : token[i];
    }
    string[used] = 0;
}

static void Scr_GetMessage(uint32_t firstParam, const char *errorContext, char (&message)[1024])
{
    Scr_ConstructMessageString((int32_t)firstParam, (int32_t)Scr_GetNumParam() - 1, errorContext, message,
        sizeof(message));
}

static void Scr_RequireLoading(const char *name, const char *where = "gametype or level")
{
    if (!level.initializing)
        Scr_Error(va("%s must be called before any wait statements in the %s script\n", name, where));
}

static const char *Scr_GetStringParam(uint32_t index)
{
    return SL_ConvertToString(Scr_GetConstString(index));
}

// ---- debug ----

static bool s_printChannelsOff; // 0x11A34414: g_NoScriptSpam

// jb_mp_s: 0x101A15B0
static void Scr_Print()
{
    if (s_printChannelsOff)
        return;
    for (uint32_t i = 0; i < Scr_GetNumParam(); ++i)
        gi.print(level.scriptPrintChannel, Scr_GetDebugString(i));
}

// jb_mp_s: 0x101A17E0
static void Scr_PrintLn()
{
    Scr_Print();
    if (!s_printChannelsOff)
        gi.print(level.scriptPrintChannel, "\n");
}

// The channel is only stored: the DLL looks it up in the list of the console.
// jb_mp_s: 0x101A1600
static void GScr_PrintChannelSet()
{
    if (Scr_GetNumParam() != 1)
        Scr_Error("illegal call to setprintchannel()");
    const int32_t previous = level.scriptPrintChannel;
    if (Scr_GetType(0) == SCR_VAR_INTEGER)
        level.scriptPrintChannel = Scr_GetInt(0);
    Scr_AddInt(previous);
}

// Only drawn when the program has a buffer for debug lines, which the game alone does not.
static void Scr_DebugDraw()
{
}

static void Scr_Nothing()
{
}

// jb_mp_s: 0x101994A0
static void AssertCmd()
{
    if (!Scr_GetInt(0))
        Scr_Error("assert fail");
}

// jb_mp_s: 0x101A13E0
static void AssertExCmd()
{
    if (!Scr_GetInt(0))
        Scr_Error(va("assert fail: %s", Scr_GetString(1)));
}

// jb_mp_s: 0x101A1380
static void AssertMsgCmd()
{
    Scr_Error(va("assert fail: %s", Scr_GetString(0)));
}

// ---- types ----

// jb_mp_s: 0x10199450
static void GScr_IsDefined()
{
    const int32_t type = Scr_GetType(0);
    if (type != SCR_VAR_POINTER)
    {
        Scr_AddInt(type != SCR_VAR_UNDEFINED);
        return;
    }
    const uint32_t pointerType = Scr_GetPointerType(0);
    Scr_AddInt(pointerType < SCR_VAR_DEAD_THREAD && pointerType != SCR_VAR_DEAD_ENTITY);
}

// jb_mp_s: 0x10199400
static void GScr_IsString()
{
    Scr_AddInt(Scr_GetType(0) == SCR_VAR_STRING);
}

// jb_mp_s: 0x101993D0
static void GScr_IsArray()
{
    Scr_AddInt(Scr_GetType(0) == SCR_VAR_POINTER && Scr_GetPointerType(0) == SCR_VAR_ARRAY);
}

static const gentity_t *Scr_GetOptionalEntity(uint32_t index)
{
    if (Scr_GetType(index) != SCR_VAR_POINTER || Scr_GetPointerType(index) != SCR_VAR_ENTITY)
        return nullptr;
    return Scr_GetEntity(index);
}

// jb_mp_s: 0x1019A820
static void GScr_IsAlive()
{
    const gentity_t *const ent = Scr_GetOptionalEntity(0);
    Scr_AddInt(ent && ent->health > 0);
}

// jb_mp_s: 0x10199B60
static void GScr_IsPlayer()
{
    const gentity_t *const ent = Scr_GetOptionalEntity(0);
    Scr_AddInt(ent && ent->client);
}

// jb_mp_s: 0x10197CC0
static void GScr_IsPlayerNumber()
{
    const int32_t number = Scr_GetInt(0);
    Scr_AddInt(number >= 0 && number < com_playerSlots && g_entities[number].client);
}

// jb_mp_s: 0x10197D20
static void GScr_IsRemovedEntity()
{
    Scr_AddInt(Scr_GetType(0) == SCR_VAR_POINTER && Scr_GetPointerType(0) == SCR_VAR_DEAD_ENTITY);
}

// jb_mp_s: 0x101A03E0
static void GScr_CastInt()
{
    switch (Scr_GetType(0))
    {
    case SCR_VAR_STRING:
        Scr_AddInt(atoi(Scr_GetString(0)));
        break;
    case SCR_VAR_FLOAT:
        Scr_AddInt((int32_t)Scr_GetFloat(0));
        break;
    case SCR_VAR_INTEGER:
        Scr_AddInt(Scr_GetInt(0));
        break;
    default:
        Scr_ParamError(0, va("cannot cast %s to int", Scr_GetTypeName(0)));
    }
}

// jb_mp_s: 0x1019FA40
static void GScr_GetArrayKeys()
{
    if (Scr_GetPointerType(0) != SCR_VAR_ARRAY)
        Scr_ParamError(0, va("Parameter (%s) must be an array", Scr_GetTypeName(0)));
    Scr_AddArrayKeys(Scr_GetObject(0));
}

// jb_mp_s: 0x1019F9D0
static void GScr_StringToFloat()
{
    Scr_AddFloat((float)atof(Scr_GetString(0)));
}

// ---- dvars ----

// jb_mp_s: 0x101A1340
static void GScr_GetDvar()
{
    Scr_AddString(gi.dvarString(Scr_GetStringParam(0)));
}

// jb_mp_s: 0x101A1260
static void GScr_GetDvarInt()
{
    Scr_AddInt(atoi(gi.dvarString(Scr_GetStringParam(0))));
}

// jb_mp_s: 0x101A11E0
static void GScr_GetDvarFloat()
{
    Scr_AddFloat((float)atof(gi.dvarString(Scr_GetStringParam(0))));
}

// jb_mp_s: 0x101A12D0
static void GScr_GetDvarVector()
{
    float value[3]{};
    sscanf_s(gi.dvarString(Scr_GetStringParam(0)), "%f %f %f", &value[0], &value[1], &value[2]);
    Scr_AddVector(value);
}

const char *CleanDvarValue(const char *text, char *buffer, size_t size)
{
    size_t i = 0;
    for (; text[i] && i + 1 < size; ++i)
        buffer[i] = text[i] == '\x92' || text[i] == '"' ? '\'' : text[i];
    buffer[i] = 0;
    return buffer;
}

static bool Dvar_IsValidName(const char *name)
{
    if (!name[0])
        return false;
    for (const char *c = name; *c; ++c)
    {
        if (!isalnum((uint8_t)*c) && *c != '_')
            return false;
    }
    return true;
}

// The value of parameter index, a localized string or anything that has a text.
static const char *Scr_GetDvarValue(uint32_t index, char (&message)[1024])
{
    if (Scr_GetType(index) != SCR_VAR_ISTRING)
        return Scr_GetString(index);
    Scr_ConstructMessageString((int32_t)index, (int32_t)Scr_GetNumParam() - 1, "Dvar Value", message, sizeof(message));
    return message;
}

// jb_mp_s: 0x101A7580
static void GScr_SetDvar()
{
    const char *const name = Scr_GetStringParam(0);
    char message[1024];
    char value[1024];
    if (Scr_GetType(1) == SCR_VAR_ISTRING)
        Scr_ConstructMessageString(1, (int32_t)Scr_GetNumParam() - 1, "Dvar Value", message, sizeof(message));
    CleanDvarValue(Scr_GetType(1) == SCR_VAR_ISTRING ? message : Scr_GetString(1), value, sizeof(value));
    if (!Dvar_IsValidName(name))
        Scr_Error(va("Dvar %s has an invalid dvar name", name));
    if (gi.dvarExists(name))
        gi.dvarSet(name, value);
    else
        gi.dvarRegisterExternal(name, value, GAME_DVAR_EXTERNAL, "External Dvar");
    if (Scr_GetNumParam() > 2 && Scr_GetInt(2))
        gi.dvarAddFlags(name, GAME_DVAR_SCRIPTINFO);
}

// jb_mp_s: 0x101A5740
static void GScr_MakeDvarServerInfo()
{
    const char *const name = Scr_GetStringParam(0);
    if (gi.dvarExists(name))
    {
        gi.dvarAddFlags(name, GAME_DVAR_CODINFO);
        return;
    }
    char message[1024];
    char value[1024];
    CleanDvarValue(Scr_GetDvarValue(1, message), value, sizeof(value));
    gi.dvarRegisterExternal(name, value, GAME_DVAR_EXTERNAL | GAME_DVAR_CODINFO, "Script defined user info dvar");
}

// ---- time and random numbers ----

// jb_mp_s: 0x10199380
static void GScr_GetTime()
{
    Scr_AddInt(level.time);
}

// jb_mp_s: 0x10199120
static void GScr_GetStartTime()
{
    Scr_AddInt(level.startTime);
}

static uint32_t s_randomSeed; // 0x105587D4

void Scr_SetRandomSeed(uint32_t seed)
{
    s_randomSeed = seed;
}

// 0 to 32767
static int32_t Scr_Rand()
{
    s_randomSeed = s_randomSeed * 214013 + 2531011;
    return (int32_t)(s_randomSeed >> 17);
}

// jb_mp_s: 0x10199080
static void Scr_RandomInt()
{
    const int32_t limit = Scr_GetInt(0);
    if (limit <= 0)
    {
        G_Printf("RandomInt parm: %d  ", limit);
        Scr_Error("RandomInt parm must be positive integer.\n");
    }
    Scr_AddInt((int32_t)(((int64_t)Scr_Rand() * limit) >> 15));
}

// jb_mp_s: 0x10198FE0
static void Scr_RandomFloat()
{
    Scr_AddFloat(Scr_GetFloat(0) * (float)Scr_Rand() / 32768.0f);
}

// jb_mp_s: 0x10198EF0
static void Scr_RandomIntRange()
{
    const int32_t minimum = Scr_GetInt(0);
    const int32_t maximum = Scr_GetInt(1);
    if (maximum <= minimum)
    {
        G_Printf("RandomIntRange parms: %d %d ", minimum, maximum);
        Scr_Error("RandomIntRange range must be positive integer.\n");
    }
    Scr_AddInt(minimum + (int32_t)(((int64_t)(maximum - minimum) * Scr_Rand()) >> 15));
}

// jb_mp_s: 0x10198DD0
static void Scr_RandomFloatRange()
{
    const float minimum = Scr_GetFloat(0);
    const float maximum = Scr_GetFloat(1);
    if (maximum <= minimum)
        Scr_Error("Scr_RandomFloatRange range must be positive float.\n");
    Scr_AddFloat((float)(((double)maximum - minimum) * Scr_Rand() * 0.000030517578125 + minimum));
}

// ---- numbers ----

template <float (*Function)(float)>
static void GScr_DegreesFunction()
{
    Scr_AddFloat(Function(Scr_GetFloat(0) * DEG_TO_RAD));
}

template <float (*Function)(float)>
static void GScr_ArcFunction()
{
    const float value = Scr_GetFloat(0);
    if (value > 1.0f || value < -1.0f)
        Scr_Error(va("%g out of range", value));
    Scr_AddFloat(Function(value) * RAD_TO_DEG);
}

template <float (*Function)(float)>
static void GScr_FloatFunction()
{
    Scr_AddFloat(Function(Scr_GetFloat(0)));
}

static float FloatSin(float value) { return std::sin(value); }
static float FloatCos(float value) { return std::cos(value); }
static float FloatTan(float value) { return std::tan(value); }
static float FloatAsin(float value) { return std::asin(value); }
static float FloatAcos(float value) { return std::acos(value); }
static float FloatAbs(float value) { return std::fabs(value); }
static float FloatFloor(float value) { return std::floor(value); }
static float FloatCeil(float value) { return std::ceil(value); }
static float FloatSqrt(float value) { return std::sqrt(value); }

static void GScr_Atan()
{
    Scr_AddFloat(std::atan(Scr_GetFloat(0)) * RAD_TO_DEG);
}

static void GScr_Min()
{
    const float a = Scr_GetFloat(0);
    const float b = Scr_GetFloat(1);
    Scr_AddFloat(a < b ? a : b);
}

static void GScr_Max()
{
    const float a = Scr_GetFloat(0);
    const float b = Scr_GetFloat(1);
    Scr_AddFloat(a > b ? a : b);
}

// ---- vectors ----

static float Vec3Length(const float *v)
{
    return std::sqrt(Vec3Dot(v, v));
}

static void Scr_GetDelta(float *delta)
{
    float a[3];
    float b[3];
    Scr_GetVector(0, a);
    Scr_GetVector(1, b);
    Vec3Sub(a, b, delta);
}

static void Scr_Distance()
{
    float delta[3];
    Scr_GetDelta(delta);
    Scr_AddFloat(Vec3Length(delta));
}

static void Scr_Distance2D()
{
    float delta[3];
    Scr_GetDelta(delta);
    Scr_AddFloat(std::sqrt(delta[0] * delta[0] + delta[1] * delta[1]));
}

static void Scr_DistanceSquared()
{
    float delta[3];
    Scr_GetDelta(delta);
    Scr_AddFloat(Vec3Dot(delta, delta));
}

static void Scr_Length()
{
    float v[3];
    Scr_GetVector(0, v);
    Scr_AddFloat(Vec3Length(v));
}

static void Scr_LengthSquared()
{
    float v[3];
    Scr_GetVector(0, v);
    Scr_AddFloat(Vec3Dot(v, v));
}

// 1: the second place is nearer to the first than the third is.
static void Scr_Closer()
{
    float reference[3];
    float a[3];
    float b[3];
    Scr_GetVector(0, reference);
    Scr_GetVector(1, a);
    Scr_GetVector(2, b);
    Vec3Sub(a, reference, a);
    Vec3Sub(b, reference, b);
    Scr_AddInt(Vec3Dot(a, a) < Vec3Dot(b, b));
}

static void Scr_VectorDot()
{
    float a[3];
    float b[3];
    Scr_GetVector(0, a);
    Scr_GetVector(1, b);
    Scr_AddFloat(Vec3Dot(a, b));
}

// From the line through the first two to the third. jb_mp_s: 0x1019F040
static void GScr_VectorFromLineToPoint()
{
    float first[3];
    float second[3];
    float point[3];
    Scr_GetVector(0, first);
    Scr_GetVector(1, second);
    Scr_GetVector(2, point);
    float line[3];
    Vec3Sub(second, first, line);
    const float lengthSq = Vec3Dot(line, line);
    if (lengthSq == 0.0f)
        Scr_ParamError(0, "The two points on the line must be different from each other");
    Vec3Sub(point, first, point);
    Vec3Mad(point, -(Vec3Dot(point, line) / lengthSq), line, point);
    Scr_AddVector(point);
}

// jb_mp_s: 0x1019EDF0
static void GScr_PointOnSegmentNearestToPoint()
{
    float first[3];
    float second[3];
    float point[3];
    Scr_GetVector(0, first);
    Scr_GetVector(1, second);
    Scr_GetVector(2, point);
    float line[3];
    Vec3Sub(second, first, line);
    const float lengthSq = Vec3Dot(line, line);
    if (lengthSq == 0.0f)
        Scr_ParamError(0, "Line segment must not have zero length");
    Vec3Sub(point, first, point);
    const float fraction = Vec3Dot(point, line) / lengthSq;
    if (fraction < 0.0f)
        Scr_AddVector(first);
    else if (fraction > 1.0f)
        Scr_AddVector(second);
    else
    {
        Vec3Mad(first, fraction, line, point);
        Scr_AddVector(point);
    }
}

// jb_mp_s: 0x1019F7B0
static void GScr_GetBrushModelCenter()
{
    const gentity_t *const ent = Scr_GetEntity(0);
    float center[3];
    for (int32_t i = 0; i < 3; ++i)
        center[i] = (ent->r.absmin[i] + ent->r.absmax[i]) * 0.5f;
    Scr_AddVector(center);
}

// jb_mp_s: 0x1019FD80
static void GScr_GetNumParts()
{
    Scr_AddInt(DB_FindXAsset<XModel>(ASSET_TYPE_XMODEL, Scr_GetStringParam(0))->numBones);
}

// jb_mp_s: 0x1019FC90
static void GScr_GetPartName()
{
    const XModel *const model = DB_FindXAsset<XModel>(ASSET_TYPE_XMODEL, Scr_GetStringParam(0));
    const int32_t index = Scr_GetInt(1);
    if (index < 0 || index >= model->numBones)
        Scr_ParamError(1, va("index out of range (0 - %d)", model->numBones - 1));
    if (!model->boneNames[index])
        Scr_ParamError(0, "bad model");
    Scr_AddConstString(model->boneNames[index]);
}

// jb_mp_s: 0x1019ECD0
static void Scr_VectorNormalize()
{
    if (Scr_GetNumParam() != 1)
        Scr_Error("wrong number of arguments to vectornormalize!");
    float v[3];
    Scr_GetVector(0, v);
    const float length = Vec3Length(v);
    if (length > 0.0f)
        Vec3Scale(v, 1.0f / length, v);
    Scr_AddVector(v);
}

// jb_mp_s: 0x1019EC60
static void Scr_VectorToAngles()
{
    if (Scr_GetNumParam() != 1)
        Scr_Error("wrong number of arguments to vectortoangle!");
    float v[3];
    float angles[3];
    Scr_GetVector(0, v);
    G_VectoAngles(v, angles);
    Scr_AddVector(angles);
}

static void Scr_VectorLerp()
{
    if (Scr_GetNumParam() != 3)
        Scr_Error("wrong number of arguments to vectorlerp");
    float from[3];
    float to[3];
    Scr_GetVector(0, from);
    Scr_GetVector(1, to);
    const float lerp = Scr_GetFloat(2);
    for (int32_t i = 0; i < 3; ++i)
        from[i] += (to[i] - from[i]) * lerp;
    Scr_AddVector(from);
}

// Axis 0 is forward, 1 left, 2 up.
static void Scr_AddAngleVector(int32_t axisIndex, float scale)
{
    float angles[3];
    float axis[3][3];
    Scr_GetVector(0, angles);
    AnglesToAxis(angles, axis);
    Vec3Scale(axis[axisIndex], scale, axis[axisIndex]);
    Scr_AddVector(axis[axisIndex]);
}

static void Scr_AnglesToForward()
{
    Scr_AddAngleVector(0, 1.0f);
}

static void Scr_AnglesToRight()
{
    Scr_AddAngleVector(1, -1.0f);
}

static void Scr_AnglesToUp()
{
    Scr_AddAngleVector(2, 1.0f);
}

// jb_mp_s: 0x1019E4E0
static void Scr_CombineAngles()
{
    float first[3];
    float second[3];
    Scr_GetVector(0, first);
    Scr_GetVector(1, second);
    float firstAxis[3][3];
    float secondAxis[3][3];
    float combined[3][3];
    AnglesToAxis(first, firstAxis);
    AnglesToAxis(second, secondAxis);
    MatrixMultiply(secondAxis, firstAxis, combined);
    float angles[3];
    G_AxisToAngles(combined, angles);
    Scr_AddVector(angles);
}

// ---- strings ----

static void Scr_IsSubStr()
{
    const char *const text = Scr_GetString(0);
    Scr_AddInt(strstr(text, Scr_GetString(1)) != nullptr);
}

// jb_mp_s: 0x101A0200
static void Scr_GetSubStr()
{
    const char *const source = Scr_GetString(0);
    const int32_t start = Scr_GetInt(1);
    const int32_t end = Scr_GetNumParam() > 2 ? Scr_GetInt(2) : 0x7FFFFFFF;
    char buffer[1024];
    int32_t length = 0;
    // SUQOS: DEVIATION - the DLL does not compare start with the length and reads behind the string.
    if (start >= 0 && start <= (int32_t)strlen(source))
    {
        for (int32_t i = start; i < end && source[i]; ++i)
        {
            if (length >= (int32_t)sizeof(buffer) - 1)
                Scr_Error("string too long");
            buffer[length++] = source[i];
        }
    }
    buffer[length] = 0;
    Scr_AddString(buffer);
}

// jb_mp_s: 0x101A0130
static void Scr_ToLower()
{
    const char *const source = Scr_GetString(0);
    char buffer[1024];
    for (size_t i = 0; i < sizeof(buffer); ++i)
    {
        buffer[i] = (char)tolower((uint8_t)source[i]);
        if (!source[i])
        {
            Scr_AddString(buffer);
            return;
        }
    }
    Scr_Error("string too long");
}

// jb_mp_s: 0x1019FF90
static void Scr_StrTok()
{
    const char *text = Scr_GetString(0);
    const char *const delimiters = Scr_GetString(1);
    Scr_MakeArray();
    char token[1024];
    size_t length = 0;
    for (;; ++text)
    {
        if (*text && !strchr(delimiters, *text))
        {
            if (length >= sizeof(token) - 1)
                Scr_Error("string too long");
            token[length++] = *text;
            continue;
        }
        if (length)
        {
            token[length] = 0;
            Scr_AddString(token);
            Scr_AddArray();
            length = 0;
        }
        if (!*text)
            break;
    }
}

// The cell of the first row whose search column has the value; "" when there is none.
// jb_mp_s: 0x1019FDF0
static void Scr_TableLookup()
{
    if (Scr_GetNumParam() < 3)
        Scr_Error("USAGE: tableLookup( filename, searchColumnNum, searchValue, returnValueColumnNum )\n");
    const auto *const table = DB_FindXAsset<StringTable>(ASSET_TYPE_STRINGTABLE, Scr_GetStringParam(0));
    const int32_t searchColumn = Scr_GetInt(1);
    const char *const value = Scr_GetStringParam(2);
    const int32_t resultColumn = Scr_GetInt(3);
    if (table && searchColumn >= 0 && searchColumn < table->columnCount && resultColumn >= 0
        && resultColumn < table->columnCount)
    {
        for (int32_t row = 0; row < table->rowCount; ++row)
        {
            const char *const *const cells = &table->values[row * table->columnCount];
            if (cells[searchColumn] && _stricmp(cells[searchColumn], value) == 0)
            {
                Scr_AddString(cells[resultColumn] ? cells[resultColumn] : "");
                return;
            }
        }
    }
    Scr_AddString("");
}

// ---- messages to players ----

static void Scr_MakeGameMessage(int32_t clientNum, char command)
{
    char message[1024];
    Scr_GetMessage(0, "Game Message", message);
    gi.sendServerCommand(clientNum, G_CMD_CAN_IGNORE, va("%c \"%s\"", command, message));
}

// jb_mp_s: 0x101A82E0
static void GScr_IPrintLn()
{
    Scr_MakeGameMessage(-1, 'f');
}

// jb_mp_s: 0x101A82C0
static void GScr_IPrintLnBold()
{
    Scr_MakeGameMessage(-1, 'g');
}

// jb_mp_s: 0x101A59D0
static void GScr_Announcement()
{
    char message[1024];
    Scr_GetMessage(0, "Announcement", message);
    gi.sendServerCommand(-1, G_CMD_CAN_IGNORE, va("%c \"%s\" 2", 'c', message));
}

// jb_mp_s: 0x101A5950
static void GScr_ClientAnnouncement()
{
    const gentity_t *const ent = Scr_GetEntity(0);
    char message[1024];
    Scr_GetMessage(1, "Announcement", message);
    gi.sendServerCommand(ent->s.number, G_CMD_CAN_IGNORE, va("%c \"%s\" 2", 'c', message));
}

// jb_mp_s: 0x101A6D10
static void Scr_FakeObjective()
{
    const gentity_t *const ent = Scr_GetEntity(0);
    char message[1024];
    Scr_GetMessage(1, "Fake Objective String", message);
    gi.sendServerCommand(ent->s.number, G_CMD_RELIABLE, va("%c \"%s\"", 'k', message));
}

// jb_mp_s: 0x1019A140
static void Scr_SetBlur()
{
    const gentity_t *const ent = Scr_GetEntity(0);
    const float blur = Scr_GetFloat(1);
    const float time = Scr_GetFloat(2);
    if (time < 0.0f)
        Scr_ParamError(2, "Time must be positive");
    if (blur < 0.0f)
        Scr_ParamError(1, "Blur value must be greater than 0");
    gi.sendServerCommand(ent->s.number, G_CMD_RELIABLE,
        va("%c %i %f %i %i", 'Q', (int32_t)(time * 1000.0), blur, 0, 1));
}

// ---- objectives ----

static int32_t Scr_GetObjectiveIndex()
{
    const int32_t index = Scr_GetInt(0);
    if (index < 0 || index >= MAX_OBJECTIVES)
        Scr_ParamError(0, va("index %i is an illegal objective index. Valid indexes are 0 to %i\n", index,
                              MAX_OBJECTIVES - 1));
    return index;
}

static void ClearObjective_OnEntity(objective_t *objective)
{
    if (objective->entNum != ENTITYNUM_NONE)
    {
        gentity_t &ent = g_entities[objective->entNum];
        if (ent.r.inuse)
            ent.r.svFlags &= ~SVF_OBJECTIVE;
    }
    objective->entNum = ENTITYNUM_NONE;
}

static objectiveState_t Scr_GetObjectiveState(uint32_t index)
{
    const char *const name = SL_ConvertToString(Scr_GetConstLowercaseString(index));
    if (strcmp(name, "empty") == 0)
        return OBJST_EMPTY;
    if (strcmp(name, "active") == 0)
        return OBJST_ACTIVE;
    if (strcmp(name, "invisible") == 0)
        return OBJST_INVISIBLE;
    if (strcmp(name, "current") == 0)
        return OBJST_CURRENT;
    Scr_ParamError(index, va("Illegal objective state \"%s\". Valid states are \"empty\", \"invisible\", \"current\", "
                             "\"active\"\n",
                              name));
}

static void Scr_GetObjectiveOrigin(objective_t *objective, uint32_t index)
{
    float origin[3];
    Scr_GetVector(index, origin);
    for (int32_t i = 0; i < 3; ++i)
        objective->origin[i] = (float)(int32_t)origin[i];
}

static void SetObjectiveIcon(objective_t *objective, uint32_t index)
{
    const char *const shaderName = Scr_GetStringParam(index);
    for (const char *c = shaderName; *c; ++c)
    {
        if ((uint8_t)*c <= 31 || (uint8_t)*c >= 127)
            Scr_ParamError(index, va("Illegal character '%c'(ascii %i) in objective icon name: %s\n", *c, (uint8_t)*c,
                                      shaderName));
    }
    if (strlen(shaderName) >= 64)
        Scr_ParamError(index, va("Objective icon name is too long (> %i): %s\n", 63, shaderName));
    objective->icon = G_MaterialIndex(shaderName);
}

// jb_mp_s: 0x101A7A40
static void Scr_Objective_Add()
{
    const uint32_t count = Scr_GetNumParam();
    if (count < 2)
        Scr_Error("objective_add needs at least the first two parameters out of its parameter list of: index state "
                  "[string] [position]\n");
    objective_t &objective = level.objectives[Scr_GetObjectiveIndex()];
    ClearObjective_OnEntity(&objective);
    objective.state = Scr_GetObjectiveState(1);
    if (count >= 3)
    {
        Scr_GetObjectiveOrigin(&objective, 2);
        if (count >= 4)
            SetObjectiveIcon(&objective, 3);
    }
    objective.teamNum = TEAM_FREE;
}

// jb_mp_s: 0x1019A680
static void Scr_Objective_Delete()
{
    objective_t &objective = level.objectives[Scr_GetObjectiveIndex()];
    ClearObjective_OnEntity(&objective);
    objective.state = OBJST_EMPTY;
    Vec3Clear(objective.origin);
    objective.teamNum = 0;
    objective.icon = 0;
}

// jb_mp_s: 0x101A0AB0
static void Scr_Objective_State()
{
    objective_t &objective = level.objectives[Scr_GetObjectiveIndex()];
    objective.state = Scr_GetObjectiveState(1);
    if (objective.state == OBJST_EMPTY || objective.state == OBJST_INVISIBLE)
        ClearObjective_OnEntity(&objective);
}

// jb_mp_s: 0x101A79C0
static void Scr_Objective_Icon()
{
    SetObjectiveIcon(&level.objectives[Scr_GetObjectiveIndex()], 1);
}

// jb_mp_s: 0x1019A5A0
static void Scr_Objective_Position()
{
    objective_t &objective = level.objectives[Scr_GetObjectiveIndex()];
    ClearObjective_OnEntity(&objective);
    Scr_GetObjectiveOrigin(&objective, 1);
}

// jb_mp_s: 0x1019A4E0
static void Scr_Objective_OnEntity()
{
    objective_t &objective = level.objectives[Scr_GetObjectiveIndex()];
    ClearObjective_OnEntity(&objective);
    gentity_t *const ent = Scr_GetEntity(1);
    ent->r.svFlags |= SVF_OBJECTIVE;
    objective.entNum = ent->s.number;
}

// The named ones become current; those that were become active. jb_mp_s: 0x1019A410
static void Scr_Objective_Current()
{
    bool makeCurrent[MAX_OBJECTIVES]{};
    for (uint32_t i = 0; i < Scr_GetNumParam(); ++i)
    {
        const int32_t index = Scr_GetInt(i);
        if (index < 0 || index >= MAX_OBJECTIVES)
            Scr_ParamError(i, va("index %i is an illegal objective index. Valid indexes are 0 to %i\n", index,
                                  MAX_OBJECTIVES - 1));
        makeCurrent[index] = true;
    }
    for (int32_t i = 0; i < MAX_OBJECTIVES; ++i)
    {
        if (makeCurrent[i])
            level.objectives[i].state = OBJST_CURRENT;
        else if (level.objectives[i].state == OBJST_CURRENT)
            level.objectives[i].state = OBJST_ACTIVE;
    }
}

// jb_mp_s: 0x1019F480
static void GScr_Objective_Team()
{
    objective_t &objective = level.objectives[Scr_GetObjectiveIndex()];
    const char *const name = Scr_GetStringParam(1);
    if (strcmp(name, "none") == 0)
    {
        objective.teamNum = TEAM_FREE;
        return;
    }
    const team_t team = G_TeamFromString(name);
    if ((int32_t)team < 0)
        Scr_ParamError(1, va("Illegal team string '%s'. Must be allies, axis, or none.", name));
    objective.teamNum = team;
}

// ---- traces ----

// jb_mp_s: 0x101A0480
static void Scr_BulletTrace()
{
    float start[3];
    float end[3];
    Scr_GetVector(0, start);
    Scr_GetVector(1, end);
    const uint32_t mask = Scr_GetInt(2) ? (uint32_t)MASK_SHOT : (uint32_t)MASK_SHOT_NO_CHARACTERS;
    const gentity_t *const ignore = Scr_GetNumParam() > 3 ? Scr_GetOptionalEntity(3) : nullptr;
    trace_t trace;
    G_LocationalTrace(&trace, start, end, ignore ? ignore->s.number : ENTITYNUM_NONE, mask, nullptr);

    float position[3];
    for (int32_t i = 0; i < 3; ++i)
        position[i] = start[i] + (end[i] - start[i]) * trace.fraction;
    const int32_t hitEntNum = Trace_GetEntityHitId(&trace);

    // The keys are put in this order; the newest key comes first in getArrayKeys.
    Scr_MakeArray();
    const auto addKey = [](const char *key) { Scr_AddArrayStringIndexed(SL_FindString(key)); };
    Scr_AddFloat(trace.fraction);
    addKey("fraction");
    Scr_AddVector(position);
    addKey("position");
    if (hitEntNum == ENTITYNUM_NONE || hitEntNum == ENTITYNUM_WORLD)
        Scr_AddUndefined();
    else
        Scr_AddEntity(&g_entities[hitEntNum]);
    addKey("entity");
    if (trace.fraction < 1.0f)
    {
        Scr_AddVector(trace.normal);
        addKey("normal");
        const int32_t type = SURF_TYPEINDEX(trace.surfaceFlags);
        Scr_AddString(type ? Com_SurfaceTypeToName(type) : "default");
        addKey("surfacetype");
        return;
    }
    float dir[3];
    Vec3Sub(end, start, dir);
    const float length = Vec3Length(dir);
    if (length > 0.0f)
        Vec3Scale(dir, 1.0f / length, dir);
    Scr_AddVector(dir);
    addKey("normal");
    Scr_AddString("none");
    addKey("surfacetype");
}

static void Scr_TracePassed(bool sight)
{
    float start[3];
    float end[3];
    Scr_GetVector(0, start);
    Scr_GetVector(1, end);
    const bool characters = Scr_GetInt(2) != 0;
    const uint32_t mask = sight ? (characters ? 0x2801803u : 0x801803u)
                                : (characters ? (uint32_t)MASK_SHOT : (uint32_t)MASK_SHOT_NO_CHARACTERS);
    const gentity_t *const ignore = Scr_GetNumParam() > 3 ? Scr_GetOptionalEntity(3) : nullptr;
    const int32_t ignored = ignore ? ignore->s.number : ENTITYNUM_NONE;
    // The smoke of the effects takes sight away too.
    Scr_AddInt(sight ? G_SightTrace(start, end, ignored, mask) && FX_GetVisibility(start, end) >= 0.2f
                     : G_LocationalTracePassed(start, end, ignored, ENTITYNUM_NONE, mask, nullptr));
}

// jb_mp_s: 0x1019A350
static void Scr_BulletTracePassed()
{
    Scr_TracePassed(false);
}

// jb_mp_s: 0x1019A260
static void Scr_SightTracePassed()
{
    Scr_TracePassed(true);
}

static void Scr_AddTraceEnd(const float *mins, const float *maxs, uint32_t mask)
{
    float start[3];
    float end[3];
    Scr_GetVector(0, start);
    Scr_GetVector(1, end);
    trace_t trace;
    G_TraceCapsule(&trace, start, mins, maxs, end, ENTITYNUM_NONE, mask);
    float result[3];
    for (int32_t i = 0; i < 3; ++i)
        result[i] = start[i] + (end[i] - start[i]) * trace.fraction;
    Scr_AddVector(result);
}

static constexpr float playerMins[3] = { -15.0f, -15.0f, 0.0f };
static constexpr float playerMaxs[3] = { 15.0f, 15.0f, 70.0f };

// jb_mp_s: 0x1019F370
static void Scr_PhysicsTrace()
{
    Scr_AddTraceEnd(vec3_origin, vec3_origin, 0x820011);
}

// jb_mp_s: 0x1019F260
static void Scr_PlayerPhysicsTrace()
{
    Scr_AddTraceEnd(playerMins, playerMaxs, 0x820011);
}

// jb_mp_s: 0x10199170
static void GScr_PositionWouldTelefrag()
{
    float origin[3];
    Scr_GetVector(0, origin);
    float mins[3];
    float maxs[3];
    Vec3Add(origin, playerMins, mins);
    Vec3Add(origin, playerMaxs, maxs);
    int32_t list[MAX_GENTITIES];
    const int32_t count = CM_AreaEntities(mins, maxs, list, MAX_GENTITIES, CONTENTS_BODY);
    for (int32_t i = 0; i < count; ++i)
    {
        const gclient_t *const client = g_entities[list[i]].client;
        if (client && client->ps.pm_type < PM_DEAD)
        {
            Scr_AddInt(1);
            return;
        }
    }
    Scr_AddInt(0);
}

// jb_mp_s: 0x101A4420
static void GScr_GetNorthYaw()
{
    Scr_AddFloat((float)atof(gi.getConfigstring(CS_NORTHYAW)));
}

// ---- precaching ----

// jb_mp_s: 0x101A4610
static void Scr_PrecacheModel()
{
    Scr_RequireLoading("precacheModel");
    const char *const name = Scr_GetStringParam(0);
    if (!name[0])
        Scr_ParamError(0, "Model name string is empty");
    G_ModelIndex(name);
}

// jb_mp_s: 0x101A66D0
static void Scr_PrecacheShellShock()
{
    Scr_RequireLoading("precacheShellShock");
    const char *const name = Scr_GetStringParam(0);
    if (!gi.loadRawFile(va("shock/%s.shock", name)))
        G_Error("\x15"
                "Couldn't find shell shock %s -- see console",
            name);
    G_ShellShockIndex(name);
}

// jb_mp_s: 0x101A78E0
static void Scr_PrecacheItem()
{
    Scr_RequireLoading("precacheItem");
    const char *const name = Scr_GetStringParam(0);
    const int32_t weapon = gi.getWeaponIndexForName(name, true);
    if (!weapon && strcmp(name, "none") != 0)
        Scr_ParamError(0, va("unknown item '%s'", name));
    RegisterItem(weapon);
}

// jb_mp_s: 0x1019D8E0
static void Scr_GetWeaponNameForLoadout()
{
    Scr_AddString(gi.getBuyableItemName(Scr_GetInt(0)));
}

// The weapons and grenades of mp/buyableitems.txt; gadgets and attachments are no items. The DLL reads the file into the
// table of the weapon store (CG_ParseBuyableItems, 0x102AEB20) and goes through that. jb_mp_s: 0x101A77D0
static void Scr_PrecacheAllBuyableItems()
{
    // The DLL's text names the other function.
    Scr_RequireLoading("precacheItem");
    const char *text = gi.loadRawFile("mp/buyableitems.txt");
    std::string word, key, type;
    for (; text && *text;)
    {
        if (text[0] == '/' && text[1] == '/')
        {
            while (*text && *text != '\n')
                ++text;
            continue;
        }
        if ((uint8_t)*text <= ' ')
        {
            ++text;
            continue;
        }
        const char *const start = text;
        while ((uint8_t)*text > ' ')
            ++text;
        word.assign(start, text);
        if (key == "type")
            type = word;
        else if (key == "name" && type != "Gadget" && type != "Attachment")
        {
            const int32_t weapon = gi.getWeaponIndexForName(word.c_str(), true);
            if (!weapon)
                Scr_Error(va("unknown item '%s'", word.c_str()));
            RegisterItem(weapon);
        }
        key = key == "type" || key == "name" ? "" : word;
    }
}

// jb_mp_s: 0x101A6620
static void Scr_PrecacheShader()
{
    Scr_RequireLoading("precacheShader");
    const char *const name = Scr_GetStringParam(0);
    if (!name[0])
        Scr_ParamError(0, "Shader name string is empty");
    G_MaterialIndex(name);
}

// jb_mp_s: 0x101A65B0
static void Scr_PrecacheString()
{
    Scr_RequireLoading("precacheString");
    const char *const string = Scr_GetIString(0);
    if (string[0])
        G_LocalizedStringIndex(string);
}

// Puts a name into the first free slot of its config strings. false: all are taken.
static bool Scr_PrecacheSlot(int32_t start, int32_t count, const char *name, int32_t firstSlot)
{
    for (int32_t i = firstSlot; i < firstSlot + count; ++i)
    {
        const char *const text = gi.getConfigstring(start + i);
        if (_stricmp(text, name) == 0)
            return true;
        if (!text[0])
        {
            gi.setConfigstring(start + i, name);
            return true;
        }
    }
    return false;
}

// jb_mp_s: 0x101A4FD0
static void GScr_PrecacheMenu()
{
    if (!Scr_PrecacheSlot(CS_SCRIPT_MENUS, CS_SCRIPT_MENUS_COUNT, Scr_GetStringParam(0), 0))
        Scr_Error(va("Too many menus precached. Max allowed menus is %i", CS_SCRIPT_MENUS_COUNT));
}

// jb_mp_s: 0x101A4CE0
static void GScr_PrecacheStatusIcon()
{
    if (!Scr_PrecacheSlot(CS_STATUS_ICONS, CS_STATUS_ICONS_COUNT, Scr_GetStringParam(0), 0))
        Scr_Error(va("Too many player status icons precached. Max allowed is %i", CS_STATUS_ICONS_COUNT));
}

// jb_mp_s: 0x101A4A40
static void GScr_PrecacheHeadIcon()
{
    if (!Scr_PrecacheSlot(CS_HEAD_ICONS, CS_HEAD_ICONS_COUNT, Scr_GetStringParam(0), 0))
        Scr_Error(va("Too many player head icons precached. Max allowed is %i", CS_HEAD_ICONS_COUNT));
}

static int32_t Scr_FindSlot(int32_t start, int32_t count, const char *name)
{
    for (int32_t i = 0; i < count; ++i)
    {
        if (_stricmp(gi.getConfigstring(start + i), name) == 0)
            return i;
    }
    return -1;
}

// jb_mp_s: 0x101A47A0
static void GScr_PrecacheLocationSelector()
{
    if (!Scr_PrecacheSlot(CS_LOCATION_SELECTORS, 3, Scr_GetStringParam(0), 0))
        Scr_Error(va("Too many location selectors precached. Max allowed is %i", 3));
}

// The number is one more than the slot. jb_mp_s: 0x101A46C0
int32_t GScr_GetLocSelIndex(const char *name)
{
    if (!name[0])
        return 0;
    const int32_t index = Scr_FindSlot(CS_LOCATION_SELECTORS, 3, name);
    if (index < 0)
        Scr_Error(va("Location selector '%s' was not precached\n", name));
    return index + 1;
}

// jb_mp_s: 0x101A4EA0
int32_t GScr_GetScriptMenuIndex(const char *name)
{
    const int32_t index = Scr_FindSlot(CS_SCRIPT_MENUS, CS_SCRIPT_MENUS_COUNT, name);
    if (index < 0)
        Scr_Error(va("Menu '%s' was not precached\n", name));
    return index;
}

// The number is one more than the slot: 0 is no icon. jb_mp_s: 0x101A4C00
int32_t GScr_GetStatusIconIndex(const char *name)
{
    if (!name[0])
        return 0;
    const int32_t index = Scr_FindSlot(CS_STATUS_ICONS, CS_STATUS_ICONS_COUNT, name);
    if (index < 0)
        Scr_Error(va("Status icon '%s' was not precached\n", name));
    return index + 1;
}

// jb_mp_s: 0x101A4960
int32_t GScr_GetHeadIconIndex(const char *name)
{
    if (!name[0])
        return 0;
    const int32_t index = Scr_FindSlot(CS_HEAD_ICONS, CS_HEAD_ICONS_COUNT, name);
    if (index < 0)
        Scr_Error(va("Head icon '%s' was not precached\n", name));
    return index + 1;
}

// ---- effects ----

[[noreturn]] static void Scr_FxParamError(uint32_t index, const char *errorString)
{
    Scr_ParamError(index, errorString);
}

static void Scr_GetFxDirection(uint32_t index, const char *zeroError, float *dir)
{
    Scr_GetVector(index, dir);
    const float length = Vec3Length(dir);
    if (length == 0.0f)
        Scr_FxParamError(index, zeroError);
    Vec3Scale(dir, 1.0f / length, dir);
}

// The parameters from index on: forward and up, both optional.
static void Scr_GetFxAngles(uint32_t index, const char *forwardError, const char *upError, float *angles)
{
    const uint32_t given = Scr_GetNumParam() > index ? Scr_GetNumParam() - index : 0;
    if (given == 0)
    {
        angles[0] = 270.0f;
        angles[1] = 0.0f;
        angles[2] = 0.0f;
        return;
    }
    float axis[3][3];
    Scr_GetFxDirection(index, forwardError, axis[0]);
    if (given == 1)
    {
        G_VectoAngles(axis[0], angles);
        return;
    }
    Scr_GetFxDirection(index + 1, upError, axis[2]);
    // left = up x forward, then up again so that the three are at right angles
    axis[1][0] = axis[2][1] * axis[0][2] - axis[2][2] * axis[0][1];
    axis[1][1] = axis[2][2] * axis[0][0] - axis[2][0] * axis[0][2];
    axis[1][2] = axis[2][0] * axis[0][1] - axis[2][1] * axis[0][0];
    const float length = Vec3Length(axis[1]);
    if (length > 0.0f)
        Vec3Scale(axis[1], 1.0f / length, axis[1]);
    axis[2][0] = axis[0][1] * axis[1][2] - axis[0][2] * axis[1][1];
    axis[2][1] = axis[0][2] * axis[1][0] - axis[0][0] * axis[1][2];
    axis[2][2] = axis[0][0] * axis[1][1] - axis[0][1] * axis[1][0];
    G_AxisToAngles(axis, angles);
}

// jb_mp_s: 0x101A64A0
static void Scr_LoadFX()
{
    const char *const name = Scr_GetStringParam(0);
    if (!name[0])
        Scr_ParamError(0, "effect name string is empty");
    if (_strnicmp(name, "fx/", 3) == 0)
        Scr_ParamError(0, "effect name should start after the 'fx' folder.");
    const int32_t index = G_FindConfigstringIndex(name, CS_EFFECT_NAMES, CS_EFFECT_NAMES_COUNT, level.initializing != 0,
        "effect");
    if (!index && !level.initializing)
        Scr_Error("loadFx must be called before any wait statements in the level script, or on an already loaded "
                  "effect\n");
    Scr_AddInt(index);
}

// jb_mp_s: 0x101A6230
static void Scr_PlayFX()
{
    const uint32_t count = Scr_GetNumParam();
    if (count < 2 || count > 4)
        Scr_Error("Incorrect number of parameters");
    const int32_t fxId = Scr_GetInt(0);
    float origin[3];
    float angles[3];
    Scr_GetVector(1, origin);
    Scr_GetFxAngles(2, "playFx called with (0 0 0) forward direction", "playFx called with (0 0 0) up direction",
        angles);
    gentity_t *const ent = G_TempEntity(origin, EV_PLAY_FX);
    ent->s.eventParm = (uint8_t)fxId;
    Vec3Copy(angles, ent->s.lerp.apos.trBase);
}

// jb_mp_s: 0x101A4020
static void Scr_PlayFXOnTag()
{
    if (Scr_GetNumParam() != 3)
        Scr_Error("Incorrect number of parameters");
    const int32_t fxId = Scr_GetInt(0);
    if (fxId <= 0 || fxId >= CS_EFFECT_NAMES_COUNT)
        Scr_ParamError(0, va("effect id %i is invalid\n", fxId));
    gentity_t *const ent = Scr_GetEntity(1);
    if (!ent->model)
        Scr_ParamError(1, "cannot play fx on entity with no model");
    const scrString_t tag = Scr_GetConstLowercaseString(2);
    const char *const tagName = SL_ConvertToString(tag);
    if (strchr(tagName, '"'))
        Scr_ParamError(2, "cannot use \" characters in tag names\n");
    if (G_GetBoneIndex(ent, tag) < 0)
        Scr_ParamError(2, va("tag '%s' does not exist on entity with model '%s'", tagName, G_ModelName(ent->model)));
    const int32_t index = G_FindConfigstringIndex(va("%02d%s", fxId, tagName), CS_EFFECT_TAGS, CS_EFFECT_TAGS_COUNT,
        true, nullptr);
    G_AddEvent(ent, EV_PLAY_FX_ON_TAG, index);
}

static gentity_t *Scr_SpawnFxEntity(entityType_t type, int32_t fxId, const float *origin, const float *angles)
{
    gentity_t *const ent = G_Spawn();
    ent->r.svFlags |= SVF_BROADCAST;
    ent->s.eType = type;
    ent->s.eventParm = 1;
    ent->s.un2.anonymous = -1;
    ent->s.un1.eventParm2 = (uint8_t)fxId;
    G_SetOrigin(ent, origin);
    Vec3Copy(angles, ent->s.lerp.apos.trBase);
    return ent;
}

// jb_mp_s: 0x101A5C10
static void Scr_SpawnFX()
{
    const uint32_t count = Scr_GetNumParam();
    if (count < 2 || count > 4)
        Scr_Error("Incorrect number of parameters");
    const int32_t fxId = Scr_GetInt(0);
    float origin[3];
    float angles[3];
    Scr_GetVector(1, origin);
    Scr_GetFxAngles(2, "spawnFx called with (0 0 0) forward direction", "spawnFx called with (0 0 0) up direction",
        angles);
    gentity_t *const ent = Scr_SpawnFxEntity(ET_FX, fxId, origin, angles);
    SV_LinkEntity(ent);
    Scr_AddEntity(ent);
}

// jb_mp_s: 0x101A5EE0
static void Scr_PlayLoopedFX()
{
    const uint32_t count = Scr_GetNumParam();
    if (count < 3 || count > 6)
        Scr_Error("Incorrect number of parameters");
    const int32_t fxId = Scr_GetInt(0);
    const int32_t repeat = SnapFloatToInt(Scr_GetFloat(1) * 1000.0f);
    if (repeat <= 0)
        Scr_FxParamError(1, "playLoopedFx called with repeat < 0.001 seconds");
    float origin[3];
    float angles[3];
    Scr_GetVector(2, origin);
    const float cullDist = count > 3 ? Scr_GetFloat(3) : 0.0f;
    Scr_GetFxAngles(4, "playLoopedFx called with (0 0 0) forward direction",
        "playLoopedFx called with (0 0 0) up direction", angles);
    gentity_t *const ent = Scr_SpawnFxEntity(ET_LOOP_FX, fxId, origin, angles);
    ent->s.lerp.u.loopFx.cullDist = cullDist;
    ent->s.lerp.u.loopFx.period = repeat;
    SV_LinkEntity(ent);
    Scr_AddEntity(ent);
}

// jb_mp_s: 0x10199D80
static void Scr_TriggerFX()
{
    const uint32_t count = Scr_GetNumParam();
    if (!count || count > 2)
        Scr_Error("Incorrect number of parameters");
    gentity_t *const ent = Scr_GetEntity(0);
    if (ent->s.eType != ET_FX)
        Scr_ParamError(0, "entity wasn't created with 'newFx'");
    ent->s.time2 = count == 2 ? SnapFloatToInt(Scr_GetFloat(1) * 1000.0f) : level.time;
}

// jb_mp_s: 0x101A2FA0
static void GScr_Earthquake()
{
    const float scale = Scr_GetFloat(0);
    const int32_t duration = SnapFloatToInt(Scr_GetFloat(1) * 1000.0f);
    float source[3];
    Scr_GetVector(2, source);
    const float radius = Scr_GetFloat(3);
    if (scale <= 0.0f)
        Scr_ParamError(0, "Scale must be greater than 0");
    if (duration <= 0)
        Scr_ParamError(1, "duration must be greater than 0");
    if (radius <= 0.0f)
        Scr_ParamError(3, "Radius must be greater than 0");
    const float secondScale = Scr_GetNumParam() > 4 ? Scr_GetFloat(4) * scale : scale;
    gentity_t *const ent = G_TempEntity(source, EV_EARTHQUAKE);
    ent->s.lerp.u.earthquake.scale = scale;
    ent->s.lerp.u.earthquake.radius = radius;
    ent->s.lerp.u.earthquake.duration = duration;
    ent->s.lerp.u.earthquake.unknown_0C = secondScale;
}

// jb_mp_s: 0x101A3EC0
static void Scr_PhysicsExplosionSphere()
{
    if (Scr_GetNumParam() != 4)
        Scr_Error("Incorrect number of parameters");
    float origin[3];
    Scr_GetVector(0, origin);
    const float outerRadius = Scr_GetFloat(1);
    const float innerRadius = Scr_GetFloat(2);
    if (outerRadius < 0.0f)
        Scr_ParamError(1, "Radius is negative");
    if (innerRadius < 0.0f)
        Scr_ParamError(2, "Radius is negative"); // the same text for the inner radius, as in the DLL
    if (innerRadius > outerRadius)
        Scr_ParamError(2, "Inner radius is outside the outer radius");
    const float force = Scr_GetFloat(3);
    gentity_t *const ent = G_TempEntity(origin, EV_PHYS_EXPLOSION_SPHERE);
    ent->s.lerp.u.physicsJitter.innerRadius = innerRadius;
    ent->s.lerp.u.physicsJitter.outerRadius = outerRadius;
    ent->s.lerp.u.physicsJitter.minDisplacement = force;
}

static gentity_t *Scr_SpawnPhysicsEvent(uint32_t paramCount, entity_event_t event)
{
    if (Scr_GetNumParam() != paramCount)
        Scr_Error("Incorrect number of parameters");
    float origin[3];
    Scr_GetVector(0, origin);
    const float outerRadius = Scr_GetFloat(1);
    const float innerRadius = Scr_GetFloat(2);
    if (outerRadius < 0.0f)
        Scr_ParamError(1, "Radius is negative");
    if (innerRadius < 0.0f)
        Scr_ParamError(2, "Radius is negative");
    if (innerRadius > outerRadius)
        Scr_Error("Inner radius is outside the outer radius");
    gentity_t *const ent = G_TempEntity(origin, event);
    ent->s.lerp.u.physicsJitter.innerRadius = innerRadius;
    ent->s.lerp.u.physicsJitter.outerRadius = outerRadius;
    return ent;
}

// jb_mp_s: 0x101A3A10
static void Scr_PhysicsExplosionCylinder()
{
    Scr_SpawnPhysicsEvent(4, EV_PHYS_EXPLOSION_CYLINDER)->s.lerp.u.physicsJitter.minDisplacement = Scr_GetFloat(3);
}

// jb_mp_s: 0x101A3D20
static void Scr_PhysicsRadiusJolt()
{
    float force[3];
    gentity_t *const ent = Scr_SpawnPhysicsEvent(4, EV_PHYS_EXPLOSION_JOLT);
    Scr_GetVector(3, force);
    if (force[0] == 0.0f && force[1] == 0.0f && force[2] == 0.0f)
        force[0] = 1.1754944e-38f;
    memcpy(&ent->s.lerp.u.physicsJitter.minDisplacement, force, sizeof(force));
}

// jb_mp_s: 0x101A3B70
static void Scr_PhysicsRadiusJitter()
{
    gentity_t *const ent = Scr_SpawnPhysicsEvent(5, EV_PHYS_JITTER);
    const float minimum = Scr_GetFloat(3);
    const float maximum = Scr_GetFloat(4);
    if (minimum > maximum)
        Scr_Error("Maximum jitter is less than minimum jitter");
    ent->s.lerp.u.physicsJitter.minDisplacement = minimum;
    ent->s.lerp.u.physicsJitter.maxDisplacement = maximum;
}

// jb_mp_s: 0x101A44C0
static void Scr_GrenadeExplosionEffect()
{
    static constexpr float up[3] = { 0.0f, 0.0f, 1.0f };
    float origin[3];
    Scr_GetVector(0, origin);
    origin[2] += 1.0f;
    gentity_t *const ent = G_TempEntity(origin, EV_GRENADE_EXPLODE);
    ent->s.eventParm = bg_math::DirToByte(up);
    const float end[3] = { origin[0], origin[1], origin[2] - 17.0f };
    trace_t trace;
    G_TraceCapsule(&trace, origin, vec3_origin, vec3_origin, end, ENTITYNUM_NONE, 0x811);
    ent->s.surfType = SURF_TYPEINDEX(trace.surfaceFlags);
}

// jb_mp_s: 0x101A5A40 and 0x101A3830
static void Scr_SetExpFog()
{
    const uint32_t count = Scr_GetNumParam();
    if (count != 6 && count != 7)
        Scr_Error("Incorrect number of parameters\nUSAGE: setExpFog(<startDist>, <halfwayDist>, <red>, <green>, "
                  "<blue>, <transition time>, [<max fog>])\n");
    const float startDist = Scr_GetFloat(0);
    if (startDist < 0.0f)
        Scr_Error("setExpFog: startDist must be greater or equal to 0");
    const float halfwayDist = Scr_GetFloat(1);
    if (halfwayDist <= 0.0f)
        Scr_Error("setExpFog: halfwayDist must be greater than 0");
    const float density = 0.69314718f / halfwayDist;
    const float color[3] = { Scr_GetFloat(2), Scr_GetFloat(3), Scr_GetFloat(4) };
    const float time = Scr_GetFloat(5);
    float maxFog = 1.0f;
    if (count == 7)
    {
        maxFog = Scr_GetFloat(6);
        if (maxFog < 0.0f || maxFog > 1.0f)
            Scr_Error("setExpFog: max fog must be between 0 and 1 inclusive");
    }
    for (const float component : color)
    {
        if (component < 0.0f || component > 1.0f)
            Scr_Error("setExpFog: red/green/blue color components must be in the range [0, 1]");
    }
    if (time < 0.0f)
        Scr_Error("setExpFog: transition time must be >= 0 seconds");
    G_setfog(va("%g %g %g %g %g %g %.0f", startDist, density, maxFog, color[0], color[1], color[2], time * 1000.0f));
}

static void Scr_VisionSet(const char *function, int32_t first, int32_t last)
{
    const uint32_t count = Scr_GetNumParam();
    if (count < 1 || count > 2)
        Scr_Error(va("USAGE: %s( <visionset name>, <transition time> )\n", function));
    const int32_t duration = count == 2 ? SnapFloatToInt(Scr_GetFloat(1) * 1000.0f) : 1000;
    const char *const name = Scr_GetStringParam(0);
    for (int32_t i = first; i <= last; ++i)
        gi.setConfigstring(i, va("\"%s\" %i", name, duration));
}

// jb_mp_s: 0x101A3740
static void Scr_VisionSetNaked()
{
    Scr_VisionSet("VisionSetNaked", CS_VISIONSET_ALLIES, CS_VISIONSET_AXIS);
}

// jb_mp_s: 0x101A3670
static void Scr_VisionSetAllied()
{
    Scr_VisionSet("VisionSetAllied", CS_VISIONSET_ALLIES, CS_VISIONSET_ALLIES);
}

// jb_mp_s: 0x101A35A0
static void Scr_VisionSetAxis()
{
    Scr_VisionSet("VisionSetAxis", CS_VISIONSET_AXIS, CS_VISIONSET_AXIS);
}

// jb_mp_s: 0x101A34D0
static void Scr_VisionSetNight()
{
    Scr_VisionSet("VisionSetNight", CS_VISIONSET_NIGHT, CS_VISIONSET_NIGHT);
}

// jb_mp_s: 0x101A3400
static void Scr_VisionSetDarkness()
{
    Scr_VisionSet("VisionSetDarkness", CS_VISIONSET_FLAGGED, CS_VISIONSET_FLAGGED);
}

// jb_mp_s: 0x101A3350
static void Scr_VisionSetSecondary()
{
    const uint32_t count = Scr_GetNumParam();
    if (count != 1 && count != 2)
        Scr_Error("USAGE: VisionSetSecondary( <ratio>, [<visionset name>] )\n");
    if (count == 2)
        gi.setConfigstring(CS_VISIONSET_SECONDARY, va("\"%s\"", Scr_GetStringParam(1)));
    gi.dvarSet("cg_secondaryVisionSet", va("%.9g", Scr_GetFloat(0)));
}

// ---- music ----

static int32_t Scr_GetMusicTrack(uint32_t index)
{
    const int32_t track = Scr_GetInt(index);
    if (track < 0 || track > 1)
        Scr_ParamError(index, va("invalid trackIndex '%d', must be either '%d' or '%d'", track, 0, 1));
    return track;
}

static int32_t Scr_GetMusicFade(uint32_t index, const char *function)
{
    const int32_t fade = Scr_GetNumParam() > index ? SnapFloatToInt(Scr_GetFloat(index) * 1000.0f) : 0;
    if (fade < 0)
        Scr_Error(va("%s: fade time must be >= 0\n", function));
    return fade;
}

// jb_mp_s: 0x1019FE90
static void Scr_MusicPlay()
{
    if (Scr_GetNumParam() != 2 && Scr_GetNumParam() != 3)
        Scr_Error("USAGE: musicPlay(aliasname, trackIndex, [fadetime]);\n");
    const int32_t track = Scr_GetMusicTrack(1);
    const int32_t fade = Scr_GetMusicFade(2, "musicPlay");
    gi.sendServerCommand(-1, G_CMD_RELIABLE, va("%c %s %i %i", 'o', Scr_GetStringParam(0), track, fade));
}

// jb_mp_s: 0x1019A060
static void Scr_MusicStop()
{
    if (Scr_GetNumParam() != 1 && Scr_GetNumParam() != 2)
        Scr_Error("USAGE: musicStop(trackIndex, [fadetime]);\n");
    const int32_t track = Scr_GetMusicTrack(0);
    gi.sendServerCommand(-1, G_CMD_RELIABLE, va("%c %i %i", 'p', track, Scr_GetMusicFade(1, "musicStop")));
}

// jb_mp_s: 0x10198020
static void Scr_SoundFade()
{
    const float volume = Scr_GetFloat(0);
    const int32_t fade = Scr_GetNumParam() > 1 ? (int32_t)(Scr_GetFloat(1) * 1000.0) : 0;
    gi.sendServerCommand(-1, G_CMD_RELIABLE, va("%c %f %i\n", 'q', volume, fade));
}

// ---- the map ----

// jb_mp_s: 0x101A2950
static void GScr_SetMiniMap()
{
    if (Scr_GetNumParam() != 5)
        Scr_Error("Expecting 5 arguments");
    const char *const material = Scr_GetStringParam(0);
    const float upperLeft[2] = { Scr_GetFloat(1), Scr_GetFloat(2) };
    const float lowerRight[2] = { Scr_GetFloat(3), Scr_GetFloat(4) };
    // The DLL gives sin and cos the number as it is, without making radians of it.
    const float north = (float)atof(gi.getConfigstring(CS_NORTHYAW));
    const float sine = std::sin(north);
    const float cosine = std::cos(north);
    const float delta[2] = { lowerRight[0] - upperLeft[0], lowerRight[1] - upperLeft[1] };
    level.compassMapWorldSize[0] = sine * delta[0] - cosine * delta[1];
    level.compassMapWorldSize[1] = -delta[0] * cosine - delta[1] * sine;
    if (level.compassMapWorldSize[0] < 0.0f || level.compassMapWorldSize[1] < 0.0f)
        Scr_Error("lower-right X and Y coordinates must be both south and east of upper-left X and Y coordinates in "
                  "terms of the northyaw");
    level.compassMapUpperLeft[0] = upperLeft[0];
    level.compassMapUpperLeft[1] = upperLeft[1];
    gi.setConfigstring(CS_MINIMAP,
        va("\"%s\" %f %f %f %f", material, upperLeft[0], upperLeft[1], lowerRight[0], lowerRight[1]));
}

// jb_mp_s: 0x101A5680
static void GScr_SetMapCenter()
{
    if (Scr_GetNumParam() != 1)
        Scr_Error("Expected 1 argument to setMapCenter()");
    float center[3];
    Scr_GetVector(0, center);
    gi.setConfigstring(CS_MAPCENTER, va("%f %f %f", center[0], center[1], center[2]));
}

// The effects of the water around the players: splash, feet, standing and wading.
// jb_mp_s: 0x101A2910, 0x101A28D0, 0x101A2890, 0x101A2850
template <int32_t Effect>
static void Scr_SetWaterEffect()
{
    gi.setConfigstring(CS_CUSTOM_IMPACTS + Effect, Scr_GetString(0));
}

// ---- entities ----

// spawn( classname, origin[, spawnflags] ). jb_mp_s: 0x101A8690
static void GScr_Spawn()
{
    const scrString_t classname = Scr_GetConstString(0);
    float origin[3];
    Scr_GetVector(1, origin);
    const int32_t spawnflags = Scr_GetNumParam() > 2 ? Scr_GetInt(2) : 0;
    gentity_t *const ent = G_Spawn();
    Scr_SetString(&ent->classname, classname);
    G_SetOrigin(ent, origin);
    ent->spawnflags = spawnflags;
    if (!G_CallSpawnEntity(ent))
        Scr_Error(va("unable to spawn \"%s\" entity", SL_ConvertToString(classname)));
    Scr_AddEntity(ent);
}

// spawnplane( player, classname, origin[, spawnflags] ): the map shows it in the colour of the player's team.
// jb_mp_s: 0x101A8530
static void GScr_SpawnPlane()
{
    const gentity_t *const owner = Scr_GetEntity(0);
    const scrString_t classname = Scr_GetConstString(1);
    float origin[3];
    Scr_GetVector(2, origin);
    const int32_t spawnflags = Scr_GetNumParam() > 3 ? Scr_GetInt(3) : 0;
    if (!owner->client) // SUQOS: DEVIATION - the DLL reads the team from a wrong address.
        Scr_ParamError(0, "not a player entity");
    gentity_t *const ent = G_Spawn();
    Scr_SetString(&ent->classname, classname);
    Vec3Copy(origin, ent->r.currentOrigin);
    ent->spawnflags = spawnflags;
    const bool spawned = G_CallSpawnEntity(ent);
    ent->s.eType = ET_PLANE;
    ent->s.lerp.u.vehicle.team = owner->client->sess.cs.team;
    if (!spawned)
        Scr_Error(va("unable to spawn \"%s\" entity", SL_ConvertToString(classname)));
    Scr_AddEntity(ent);
}

// jb_mp_s: 0x101A8200
static void GScr_SpawnTurret()
{
    const scrString_t classname = Scr_GetConstString(0);
    float origin[3];
    Scr_GetVector(1, origin);
    const char *const weapon = Scr_GetStringParam(2);
    gentity_t *const ent = G_Spawn();
    Scr_SetString(&ent->classname, classname);
    Vec3Copy(origin, ent->r.currentOrigin);
    G_SpawnTurret(ent, weapon);
    Scr_AddEntity(ent);
}

// jb_mp_s: 0x101A73B0
static void GScr_PrecacheTurret()
{
    if (!level.initializing)
        Scr_Error("precacheTurret must be called before any wait statements in the level script\n");
    gi.getWeaponIndexForName(Scr_GetStringParam(0), true);
}

// spawnhelicopter( owner, origin, angles, vehicle info, model ). Multiplayer has no vehicle info, not even the default
// one, so in the DLL this always ends the game with the error below. jb_mp_s: 0x101A8860, 0x101698D0
static void GScr_SpawnHelicopter()
{
    Scr_GetEntity(0);
    float value[3];
    Scr_GetVector(1, value);
    Scr_GetVector(2, value);
    const char *const info = Scr_GetStringParam(3);
    Scr_GetConstString(4);
    Vehicle_SpawnError(info);
}

// jb_mp_s: 0x101A8820. The method form (0x101A87E0) uses the entity as inflictor.
void Scr_RadiusDamageInternal(gentity_t *inflictor)
{
    float origin[3];
    Scr_GetVector(0, origin);
    const float range = Scr_GetFloat(1);
    const float maxDamage = Scr_GetFloat(2);
    const float minDamage = Scr_GetFloat(3);
    gentity_t *attacker = G_WorldEntity();
    int32_t mod = MOD_EXPLOSIVE;
    int32_t weapon = -1;
    const uint32_t count = Scr_GetNumParam();
    if (count > 4 && Scr_GetType(4) != SCR_VAR_UNDEFINED)
        attacker = Scr_GetEntity(4);
    if (count > 5 && Scr_GetType(5) != SCR_VAR_UNDEFINED)
        mod = G_MeansOfDeathFromScriptParam(5);
    if (count > 6 && Scr_GetType(6) != SCR_VAR_UNDEFINED)
        weapon = G_GetWeaponIndexForName(Scr_GetStringParam(6));
    level.bPlayerIgnoreRadiusDamage = level.bPlayerIgnoreRadiusDamageLatched;
    G_RadiusDamage(origin, inflictor, attacker, maxDamage, minDamage, range, 1.0f, nullptr, nullptr, mod, weapon);
    level.bPlayerIgnoreRadiusDamage = 0;
}

static void GScr_RadiusDamage()
{
    Scr_RadiusDamageInternal(nullptr);
}

// jb_mp_s: 0x10198010
static void GScr_SetPlayerIgnoreRadiusDamage()
{
    level.bPlayerIgnoreRadiusDamageLatched = Scr_GetInt(0);
}

// jb_mp_s: 0x101A6C10
static void GScr_Obituary()
{
    const int32_t weapon = G_GetWeaponIndexForName(Scr_GetStringParam(2));
    const int32_t mod = G_MeansOfDeathFromScriptParam(3);
    const gentity_t *const victim = Scr_GetEntity(0);
    const gentity_t *const attacker = Scr_GetOptionalEntity(1);
    gentity_t *const ent = G_TempEntity(vec3_origin, EV_OBITUARY);
    ent->s.otherEntityNum = victim->s.number;
    ent->s.attackerEntityNum = attacker ? attacker->s.number : ENTITYNUM_WORLD;
    ent->r.svFlags = SVF_BROADCAST;
    switch (mod)
    {
    case MOD_GRENADE:
    case MOD_MELEE:
    case MOD_HEAD_SHOT:
    case MOD_CRUSH:
    case MOD_FALLING:
    case MOD_SUICIDE:
    case MOD_IMPACT:
        ent->s.eventParm = mod | 0x80;
        break;
    default:
        ent->s.eventParm = weapon;
        break;
    }
}

static void Scr_GetEntByNum()
{
    const int32_t number = Scr_GetInt(0);
    if (number >= 0 && number < MAX_GENTITIES && g_entities[number].r.inuse)
        Scr_AddEntity(&g_entities[number]);
}

static void GScr_WorldEntNumber()
{
    Scr_AddInt(ENTITYNUM_WORLD);
}

// ---- weapons ----

void Scr_VerifyWeaponIndex(int32_t weaponIndex, const char *weaponName)
{
    if (weaponIndex)
        return;
    if (_stricmp(weaponName, "none") == 0)
        Scr_ParamError(0, va("Weapon name \"%s\" is not valid.\n", weaponName));
    Scr_ParamError(0, va("Unknown weapon name \"%s\": script may need to call PreCacheItem(\"%s\") during level "
                         "init.\n",
                          weaponName, weaponName));
}

static const WeaponDef *Scr_GetWeaponParam(int32_t *weapon)
{
    *weapon = gi.getWeaponIndexForName(Scr_GetStringParam(0), false);
    return gi.getWeaponDef(*weapon);
}

static const WeaponDef *Scr_GetVerifiedWeaponParam()
{
    const char *const name = Scr_GetStringParam(0);
    const int32_t weapon = gi.getWeaponIndexForName(name, false);
    Scr_VerifyWeaponIndex(weapon, name);
    return gi.getWeaponDef(weapon);
}

static void GScr_WeaponClipSize()
{
    int32_t weapon;
    const WeaponDef *const weapDef = Scr_GetWeaponParam(&weapon);
    Scr_AddInt(weapon ? weapDef->iClipSize : 0);
}

static void GScr_WeaponIsSemiAuto()
{
    int32_t weapon;
    const WeaponDef *const weapDef = Scr_GetWeaponParam(&weapon);
    Scr_AddInt(weapon && weapDef->fireType == WEAPON_FIRETYPE_SINGLESHOT);
}

static void GScr_WeaponIsBoltAction()
{
    int32_t weapon;
    const WeaponDef *const weapDef = Scr_GetWeaponParam(&weapon);
    Scr_AddInt(weapon && weapDef->bBoltAction != 0);
}

// jb_mp_s: 0x10556614
static const char *const s_weaponClassNames[WEAPCLASS_NUM] = { "unarmed", "rifle", "mg", "smg", "spread", "pistol",
    "grenade", "rocketlauncher", "turret", "non-player", "item", "taser", "phone" };
static const char *const s_weaponTypeNames[WEAPTYPE_NUM] = { "bullet", "grenade", "projectile", "binoculars" };
// jb_mp_s: 0x1055670C
static const char *const s_weaponInventoryNames[WEAPINVENTORYCOUNT] = { "primary", "offhand", "item", "altmode",
    "sidearm", "power" };

static void GScr_WeaponClass()
{
    int32_t weapon;
    const WeaponDef *const weapDef = Scr_GetWeaponParam(&weapon);
    Scr_AddString(weapon ? s_weaponClassNames[weapDef->weapClass] : "none");
}

static void GScr_WeaponType()
{
    int32_t weapon;
    const WeaponDef *const weapDef = Scr_GetWeaponParam(&weapon);
    Scr_AddString(weapon ? s_weaponTypeNames[weapDef->weapType] : "none");
}

static void GScr_WeaponInventoryType()
{
    Scr_AddString(s_weaponInventoryNames[Scr_GetVerifiedWeaponParam()->inventoryType]);
}

static void GScr_WeaponStartAmmo()
{
    Scr_AddInt(Scr_GetVerifiedWeaponParam()->iStartAmmo);
}

static void GScr_WeaponFireTime()
{
    Scr_AddFloat((float)Scr_GetVerifiedWeaponParam()->iFireTime * 0.001f);
}

static void GScr_IsWeaponClipOnly()
{
    Scr_AddInt(Scr_GetVerifiedWeaponParam()->bClipOnly != 0);
}

// jb_mp_s: 0x101A74C0
static void GScr_GetWeaponModel()
{
    const char *name = Scr_GetStringParam(0);
    if (!name[0])
        name = "defaultweapon_mp";
    const int32_t weapon = G_GetWeaponIndexForName(name);
    if (!weapon && _stricmp(name, "none") != 0)
        gi.print(17, va("unknown weapon '%s' in getWeaponModel\n", name));
    const XModel *const model = weapon ? gi.getWeaponDef(weapon)->worldModel : nullptr;
    Scr_AddString(model ? model->name : "");
}

// ---- the match ----

static team_t Scr_GetScoreTeam(uint32_t index)
{
    const char *const name = Scr_GetStringParam(index);
    const team_t team = G_TeamFromString(name);
    if ((int32_t)team < 0)
        Scr_ParamError(index, va("Illegal team string '%s'. Must be allies, or axis.", name));
    return team;
}

static team_t Scr_GetTeamOrNone(uint32_t index)
{
    const char *const name = Scr_GetStringParam(index);
    if (strcmp(name, "none") == 0)
        return TEAM_FREE;
    const team_t team = G_TeamFromString(name);
    if ((int32_t)team < 0)
        Scr_ParamError(index, va("Illegal team string '%s'. Must be allies, axis, or none.", name));
    return team;
}

// 0: nobody, 1 and more: a client, -1 and -2: a team.
static void Scr_SetWinner(int32_t winner)
{
    char info[MAX_INFO_STRING];
    Net_StrCpy(info, gi.getConfigstring(CS_MULTI_MAPWINNER));
    const char *const text = va("%i", winner);
    if (_stricmp(Info_ValueForKey(info, "winner"), text) == 0)
        return;
    Info_SetValueForKey(info, "winner", text);
    gi.setConfigstring(CS_MULTI_MAPWINNER, info);
}

// jb_mp_s: 0x101A3290
static void GScr_SetWinningPlayer()
{
    Scr_SetWinner(Scr_GetEntity(0)->s.number + 1);
}

// jb_mp_s: 0x101A3160
static void GScr_SetWinningTeam()
{
    Scr_SetWinner(-(int32_t)Scr_GetTeamOrNone(0));
}

// These four have nothing to do in the PC game but to pass a command on.
template <int Command>
static void GScr_PartyCommand()
{
    static const char *const commands[] = { "xstartparty", "xstopparty", "xstopprivateparty", "xstartprivateparty",
        "xstartpartyhost" };
    gi.addCommand(commands[Command]);
}

// setArchive and matchEnd do nothing in the DLL.
static void GScr_Nothing()
{
}

// jb_mp_s: 0x1019FC00
static void GScr_LoadMap()
{
    if (!Scr_GetNumParam())
        return;
    const char *const name = Scr_GetStringParam(0);
    if (level.finished)
        Scr_Error(level.finished == 2 ? "map already called" : "exitlevel already called");
    level.finished = 2;
    level.savepersist = Scr_GetNumParam() > 1 ? Scr_GetInt(1) : 0;
    gi.addCommand(va("map %s\n", name));
}

// jb_mp_s: 0x1019FB20
static void GScr_IsValidGameType()
{
    if (Scr_GetNumParam())
        Scr_AddInt(Scr_IsValidGameType(Scr_GetStringParam(0)) ? 1 : 0);
}

// SUQOS: DEVIATION - only a match of the online service has teams from its party; for all others the DLL gives 0 too.
// jb_mp_s: 0x101998D0
static void GScr_GetAssignedTeam()
{
    if (Scr_GetNumParam() != 1)
        Scr_Error("getAssignedTeam [player]");
    Scr_GetEntity(0);
    Scr_AddInt(0);
}

// jb_mp_s: 0x1019FBB0
static void GScr_AllClientsPrint()
{
    if (Scr_GetNumParam())
        gi.sendServerCommand(-1, G_CMD_CAN_IGNORE, va("%c \"%s\"", 'e', Scr_GetStringParam(0)));
}

// jb_mp_s: 0x1019FAB0
static void GScr_ClientPrint()
{
    if (!Scr_GetNumParam())
        return;
    const gentity_t *const ent = Scr_GetEntity(0);
    gi.sendServerCommand(ent->s.number, G_CMD_CAN_IGNORE, va("%c \"%s\"", 'e', Scr_GetStringParam(1)));
}

// ---- votes ----

static void Scr_SetVoteNumber(int32_t configstring, int32_t value)
{
    gi.setConfigstring(configstring, va("%i", value));
}

// Each of them sends those that come after it again. jb_mp_s: 0x101A2C80
static void GScr_SetVoteString()
{
    if (!Scr_GetNumParam())
        return;
    gi.setConfigstring(CS_VOTE_STRING, Scr_GetStringParam(0));
    Scr_SetVoteNumber(CS_VOTE_TIME, level.voteTime);
    Scr_SetVoteNumber(CS_VOTE_YES, level.voteYes);
    Scr_SetVoteNumber(CS_VOTE_NO, level.voteNo);
}

// jb_mp_s: 0x101A2C20
static void GScr_SetVoteTime()
{
    if (!Scr_GetNumParam())
        return;
    Scr_SetVoteNumber(CS_VOTE_TIME, Scr_GetInt(0));
    Scr_SetVoteNumber(CS_VOTE_YES, level.voteYes);
    Scr_SetVoteNumber(CS_VOTE_NO, level.voteNo);
}

// jb_mp_s: 0x101A2BE0
static void GScr_SetVoteYesCount()
{
    if (!Scr_GetNumParam())
        return;
    Scr_SetVoteNumber(CS_VOTE_YES, Scr_GetInt(0));
    Scr_SetVoteNumber(CS_VOTE_NO, level.voteNo);
}

// jb_mp_s: 0x101A2BB0
static void GScr_SetVoteNoCount()
{
    if (Scr_GetNumParam())
        Scr_SetVoteNumber(CS_VOTE_NO, Scr_GetInt(0));
}

// ---- scores ----

// jb_mp_s: 0x1019E340
static void GScr_GetTeamScore()
{
    Scr_AddInt(level.teamScores[Scr_GetScoreTeam(0)]);
}

// jb_mp_s: 0x1019E2A0
static void GScr_SetTeamScore()
{
    const team_t team = Scr_GetScoreTeam(0);
    level.teamScores[team] = Scr_GetInt(1);
    gi.sendServerCommand(-1, G_CMD_CAN_IGNORE, va("%c %i", team == TEAM_ALLIES ? 'H' : 'G', level.teamScores[team]));
    level.bUpdateScoresForIntermission = 1;
}

// jb_mp_s: 0x1019E260
static void GScr_SetClientNameMode()
{
    const char *const mode = Scr_GetStringParam(0);
    if (strcmp(mode, "auto_change") == 0)
        level.manualNameChange = 0;
    else if (strcmp(mode, "manual_change") == 0)
        level.manualNameChange = 1;
    else
        Scr_Error("Unknown mode");
}

// jb_mp_s: 0x101A5860
static void GScr_UpdateClientNames()
{
    if (!level.manualNameChange)
        Scr_Error("Only works in [manual_change] mode");
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        gclient_t &client = g_clients[i];
        if (client.sess.connected != CON_CONNECTED || strcmp(client.sess.cs.name, client.sess.newnetname) == 0)
            continue;
        snprintf(client.sess.cs.name, sizeof(client.sess.cs.name), "%s", client.sess.newnetname);
        ClientUserinfoChanged(i);
    }
}

// jb_mp_s: 0x1019E180
static void GScr_GetTeamPlayersAlive()
{
    const team_t team = Scr_GetScoreTeam(0);
    int32_t count = 0;
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        const gentity_t &ent = g_entities[i];
        if (ent.r.inuse && ent.client && ent.client->sess.cs.team == team && ent.health > 0)
            ++count;
    }
    Scr_AddInt(count);
}

// jb_mp_s: 0x101A09A0
static void GScr_LogPrint()
{
    char text[1024];
    size_t used = 0;
    for (uint32_t i = 0; i < Scr_GetNumParam(); ++i)
    {
        const char *const part = Scr_GetString(i);
        const size_t length = strlen(part);
        if (used + length >= sizeof(text))
            break;
        memcpy(&text[used], part, length);
        used += length;
    }
    text[used] = 0;
    G_LogPrintf("%s", text);
}

static void Scr_BeginEndLevel(int32_t how)
{
    if (level.finished == 1)
        Scr_Error("map_restart already called");
    if (level.finished)
        Scr_Error("exitlevel already called");
    level.finished = how;
    level.savepersist = Scr_GetNumParam() ? Scr_GetInt(0) : 0;
}

// jb_mp_s: 0x10197C40
static void GScr_MapRestart()
{
    Scr_BeginEndLevel(1);
    gi.addCommand("fast_restart\n");
}

// jb_mp_s: 0x101A21C0
static void GScr_ExitLevel()
{
    Scr_BeginEndLevel(3);
    ExitLevel();
}

// jb_mp_s: 0x101A87C0
static void GScr_AddTestClient()
{
    const int32_t clientNum = gi.addTestClient();
    if (clientNum >= 0)
        Scr_AddEntity(&g_entities[clientNum]);
}

static void GScr_KickPlayer()
{
    gi.addCommand(va("tempBanClient %i\n", Scr_GetInt(0)));
}

static void GScr_BanPlayer()
{
    gi.addCommand(va("banClient %i\n", Scr_GetInt(0)));
}

static int32_t s_playerTeamRankTeam[MAX_CLIENTS]; // 0x11A3BC24
static int32_t s_playerTeamRankRank[MAX_CLIENTS]; // 0x11A3BBF4

// jb_mp_s: 0x101999B0
static void GScr_SetPlayerTeamRank()
{
    if (Scr_GetNumParam() != 3)
        Scr_Error("setPlayerTeamRank [entity] [team] [rank]");
    const gentity_t *const ent = Scr_GetEntity(0);
    const int32_t team = Scr_GetInt(1);
    const int32_t rank = Scr_GetInt(2);
    if (!ent->client)
        Scr_Error("setPlayerTeamRank Error: param 1 is not an entity");
    if (team < 0)
        Scr_Error("setPlayerTeamRank Error: param 2 must be >= 0");
    if (rank < 0 || rank > 10)
        Scr_Error("setPlayerTeamRank Error: param 3 needs to be in the range of 0..10");
    s_playerTeamRankTeam[ent->s.number] = team;
    s_playerTeamRankRank[ent->s.number] = rank;
}

// jb_mp_s: 0x10197A30
static void GScr_SendRanks()
{
    int32_t count = 0;
    for (const gclient_t &client : g_clients)
        count += client.sess.connected == CON_CONNECTED;
    char message[1024];
    int32_t used = snprintf(message, sizeof(message), "%c %i ", 'L', count);
    for (int32_t i = 0; i < com_playerSlots; ++i)
    {
        if (g_clients[i].sess.connected == CON_CONNECTED)
            used += snprintf(&message[used], sizeof(message) - (size_t)used, "%i %i %i ", i, s_playerTeamRankTeam[i],
                s_playerTeamRankRank[i]);
    }
    gi.sendServerCommand(-1, G_CMD_RELIABLE, message);
    memset(s_playerTeamRankTeam, 0, sizeof(s_playerTeamRankTeam));
    memset(s_playerTeamRankRank, 0, sizeof(s_playerTeamRankRank));
}

static void Scr_ChangeVoicePipe(const char *name, bool enable)
{
    if (Scr_GetNumParam() != 2)
        Scr_Error(va("%s [entity] [entity]", name));
    const int32_t first = Scr_GetEntity(0)->s.number;
    const int32_t second = Scr_GetEntity(1)->s.number;
    if (first >= com_playerSlots || second >= com_playerSlots)
        Scr_Error("entity must be a player entity");
    uint32_t &firstBits = g_clients[first].sess.cs.voicePipeBits;
    uint32_t &secondBits = g_clients[second].sess.cs.voicePipeBits;
    firstBits = enable ? firstBits | 1u << second : firstBits & ~(1u << second);
    secondBits = enable ? secondBits | 1u << first : secondBits & ~(1u << first);
}

// jb_mp_s: 0x10199820
static void GScr_EnableVoicePipe()
{
    Scr_ChangeVoicePipe("enablevoicepipe", true);
}

// jb_mp_s: 0x10199770
static void GScr_DisableVoicePipe()
{
    Scr_ChangeVoicePipe("disablevoicepipe", false);
}

// jb_mp_s: 0x1019DAA0
static void GScr_SetTeamRadar()
{
    const team_t team = Scr_GetTeamOrNone(0);
    level.teamHasRadar[team] = Scr_GetInt(1) != 0;
}

// jb_mp_s: 0x1019D9F0
static void GScr_GetTeamRadar()
{
    Scr_AddInt(level.teamHasRadar[Scr_GetTeamOrNone(0)]);
}

static void GScr_IsSplitscreen()
{
    Scr_AddInt(0);
}

// jb_mp_s: 0x1019FB90
static void GScr_MapExists()
{
    Scr_AddInt(gi.mapExists(Scr_GetStringParam(0)));
}

// jb_mp_s: 0x101A0D60
static void ScrCmd_SoundExists()
{
    Scr_AddInt(gi.soundAliasExists(Scr_GetStringParam(0)));
}

static void GScr_ResetTimeout()
{
    Scr_ResetTimeout();
}

// These two always fail: no entity counts as an effect for them. jb_mp_s: 0x10199CA0, 0x10199BE0
template <uint32_t ParamCount>
static void Scr_SetFxTint()
{
    if (Scr_GetNumParam() != ParamCount)
        Scr_Error("Incorrect number of parameters");
    Scr_GetEntity(0);
    Scr_ParamError(0, "Not an effects entity");
}

// ---- animations ----

// jb_mp_s: 0x1019A750
static void GScr_GetAnimLength()
{
    uint32_t anim;
    const XAnim_s *const anims = Scr_GetAnim(0, &anim);
    if (!XAnimIsPrimitive(anims, anim))
        Scr_ParamError(0, "non-primitive animation has no concept of length");
    Scr_AddFloat(XAnimGetLength(anims, anim));
}

// jb_mp_s: 0x1019F8B0
static void GScr_AnimHasNotetrack()
{
    uint32_t anim;
    const XAnim_s *const anims = Scr_GetAnim(0, &anim);
    Scr_AddInt(XAnimNotetrackExists(anims, anim, Scr_GetConstString(1)));
}

// jb_mp_s: 0x1019F870
static void GScr_GetNotetrackTimes()
{
    uint32_t anim;
    const XAnim_s *const anims = Scr_GetAnim(0, &anim);
    const scrString_t name = Scr_GetConstString(1);
    Scr_MakeArray();
    XAnimAddNotetrackTimesToScriptArray(anims, anim, name);
}

// ( animation[, start[, end]] ), from 0 to 1
static void GetAnimDelta(float *rot, float *trans)
{
    float start = 0.0f;
    float end = 1.0f;
    if (Scr_GetNumParam() != 1)
    {
        if (Scr_GetNumParam() != 2)
        {
            end = Scr_GetFloat(2);
            if (end < 0.0f || end > 1.0f)
                Scr_ParamError(2, "end time must be between 0 and 1");
        }
        start = Scr_GetFloat(1);
        if (start < 0.0f || start > 1.0f)
            Scr_ParamError(1, "start time must be between 0 and 1");
    }
    uint32_t anim;
    const XAnim_s *const anims = Scr_GetAnim(0, &anim);
    XAnimGetRelDelta(anims, anim, rot, trans, start, end);
}

// jb_mp_s: 0x1019E3E0
static void GScr_GetMoveDelta()
{
    float rot[2];
    float trans[3];
    GetAnimDelta(rot, trans);
    Scr_AddVector(trans);
}

// jb_mp_s: 0x10199E80
static void GScr_GetAngleDelta()
{
    float rot[2];
    float trans[3];
    GetAnimDelta(rot, trans);
    const float zz = (float)((double)rot[0] * rot[0]);
    const float lengthSq = (float)((double)rot[1] * rot[1] + zz);
    const float scale = (float)(2.0 / lengthSq);
    const float cosine = (float)(1.0 - (double)scale * zz);
    const float sine = (float)((double)rot[0] * rot[1] * scale);
    Scr_AddFloat((float)(bg_math::FloatAtan2(sine, cosine) * 57.2957763671875));
}

// ---- loose things and the physics ----

// They live on the clients, which find them by the hash of the name. All of these go to everyone, unreliable.
static void SendPhysicsCommand(char command, const char *arguments)
{
    gi.sendServerCommand(-1, G_CMD_CAN_IGNORE, va("%c %c %s", 'S', command, arguments));
}

// jb_mp_s: 0x104585E0, 0x10457BE0
static void Scr_DynEnt_StartPhysics()
{
    const char *const name = Scr_GetStringParam(0);
    SendPhysicsCommand('a', name);
    gi.startDynEntPhysics(name);
    // The DLL then launches the entity with this name in entityState_t::targetName, but nothing ever sets that.
}

// Those with one or two names. jb_mp_s: 0x104585A0, 0x104583A0 and 0x104583E0, 0x10458340
template <char Command, bool WithConstraint>
static void Scr_DynEnt_Command()
{
    const char *const constraint = WithConstraint ? Scr_GetStringParam(1) : "";
    const char *const name = Scr_GetStringParam(0);
    SendPhysicsCommand(Command, WithConstraint ? va("%s %s", name, constraint) : name);
}

// dynent_addforce, dynent_changegravitydir( name, vector ). jb_mp_s: 0x10458520, 0x104584A0
template <char Command>
static void Scr_DynEnt_VectorCommand()
{
    float value[3];
    Scr_GetVector(1, value);
    SendPhysicsCommand(Command, va("%s %1.2f %1.2f %1.2f", Scr_GetStringParam(0), value[0], value[1], value[2]));
}

// jb_mp_s: 0x10458440
static void Scr_DynEnt_ChangeGravityScale()
{
    const char *const name = Scr_GetStringParam(0);
    SendPhysicsCommand('e', va("%s %1.2f", name, Scr_GetFloat(1)));
}

// The end of the three commands below: the entity it hangs on, and the second thing if there is one.
static const char *ConstraintEnd(int32_t entnum, uint32_t otherParam)
{
    if (Scr_GetNumParam() > otherParam)
    {
        const char *const other = Scr_GetStringParam(otherParam);
        if (*other)
            return va("%d %s", entnum, other);
    }
    return va("%d", entnum);
}

template <bool ToEntity>
static int32_t ConstraintEntity(uint32_t param)
{
    return ToEntity ? Scr_GetEntity(param)->s.number : ENTITYNUM_NONE;
}

// ( name, constraint, origin[, entity][, other name] ). jb_mp_s: 0x104582B0, 0x10458090, 0x104567C0
template <bool ToEntity>
static void Scr_DynEnt_CreatePointConstraint()
{
    float origin[3];
    Scr_GetVector(2, origin);
    const char *const end = ConstraintEnd(ConstraintEntity<ToEntity>(3), ToEntity ? 4 : 3);
    const char *const constraint = Scr_GetStringParam(1);
    SendPhysicsCommand('i', va("%s %s %1.2f %1.2f %1.2f %s", Scr_GetStringParam(0), constraint, origin[0], origin[1],
        origin[2], end));
}

// ( name, constraint, origin, distance[, entity][, other name] ). jb_mp_s: 0x10458210, 0x10457FE0, 0x10456700
template <bool ToEntity>
static void Scr_DynEnt_CreateDistanceConstraint()
{
    float origin[3];
    Scr_GetVector(2, origin);
    const char *const end = ConstraintEnd(ConstraintEntity<ToEntity>(4), ToEntity ? 5 : 4);
    const char *const constraint = Scr_GetStringParam(1);
    const char *const name = Scr_GetStringParam(0);
    SendPhysicsCommand('j', va("%s %s %1.2f %1.2f %1.2f %1.2f %s", name, constraint, origin[0], origin[1], origin[2],
        Scr_GetFloat(3), end));
}

// ( name, constraint, origin, axis, least angle, greatest angle, damp[, entity][, other name] )
// jb_mp_s: 0x10458130, 0x10457F00, 0x104565A0
template <bool ToEntity>
static void Scr_DynEnt_CreateHingeConstraint()
{
    float origin[3];
    float axis[3];
    Scr_GetVector(2, origin);
    Scr_GetVector(3, axis);
    const char *const end = ConstraintEnd(ConstraintEntity<ToEntity>(7), ToEntity ? 8 : 7);
    const char *const constraint = Scr_GetStringParam(1);
    const char *const name = Scr_GetStringParam(0);
    const float last = Scr_GetFloat(6);
    const float second = Scr_GetFloat(5);
    const float first = Scr_GetFloat(4);
    SendPhysicsCommand('k', va("%s %s %1.2f %1.2f %1.2f %1.2f %1.2f %1.2f %1.2f %1.2f %1.2f %s", name, constraint,
        origin[0], origin[1], origin[2], axis[0], axis[1], axis[2], first, second, last, end));
}

// jb_mp_s: 0x10457E90
static void Scr_DynEnt_LinkConstraintToEntity()
{
    const int32_t entnum = Scr_GetNumParam() > 2 ? Scr_GetEntity(2)->s.number : ENTITYNUM_NONE;
    const char *const constraint = Scr_GetStringParam(1);
    SendPhysicsCommand('l', va("%s %s %d", Scr_GetStringParam(0), constraint, entnum));
}

// The second parameter of these two has no effect: the DLL prints the address of the text "0" or "1" with %d, which
// is never 0.
// jb_mp_s: 0x10457E00
static void Scr_Phys_ChangeDefaultGravityDir()
{
    float direction[3];
    Scr_GetVector(0, direction);
    if (Scr_GetNumParam() > 1)
        Scr_GetInt(1);
    SendPhysicsCommand('m', va("%1.2f %1.2f %1.2f %d", direction[0], direction[1], direction[2], 1));
}

// jb_mp_s: 0x10457D90
static void Scr_Phys_ChangeDefaultGravityScale()
{
    if (Scr_GetNumParam() > 1)
        Scr_GetInt(1);
    SendPhysicsCommand('n', va("%1.2f %d", Scr_GetFloat(0), 1));
}

// The functions in the order of the DLL, with the address of its handler. jb_mp_s: 0x10553568
static const ScriptFunction s_functions[] = {
    { "createprintchannel", Scr_Nothing, 0x101A1730, true },
    { "setprintchannel", GScr_PrintChannelSet, 0x101A1600, true },
    { "print", Scr_Print, 0x101A15B0, true },
    { "println", Scr_PrintLn, 0x101A17E0, true },
    { "iprintln", GScr_IPrintLn, 0x101A82E0, false },
    { "iprintlnbold", GScr_IPrintLnBold, 0x101A82C0, false },
    { "print3d", Scr_DebugDraw, 0x101A1450, true },
    { "line", Scr_DebugDraw, 0x10199630, true },
    { "sphere", Scr_DebugDraw, 0x101994F0, true },
    { "logstring", Scr_Nothing, 0x101976E0, false },
    { "getent", Scr_GetEnt, 0x10187950, false },
    { "getentarray", Scr_GetEntArray, 0x10187850, false },
    { "entsearch", Scr_EntSearch, 0x10187460, false },
    { "spawn", GScr_Spawn, 0x101A8690, false },
    { "spawnplane", GScr_SpawnPlane, 0x101A8530, false },
    { "spawnturret", GScr_SpawnTurret, 0x101A8200, false },
    { "precacheturret", GScr_PrecacheTurret, 0x101A73B0, false },
    { "spawnstruct", Scr_AddStruct, 0x10235840, false },
    { "spawnhelicopter", GScr_SpawnHelicopter, 0x101A8860, false },
    { "assert", AssertCmd, 0x101994A0, true },
    { "assertex", AssertExCmd, 0x101A13E0, true },
    { "assertmsg", AssertMsgCmd, 0x101A1380, true },
    { "isdefined", GScr_IsDefined, 0x10199450, false },
    { "isstring", GScr_IsString, 0x10199400, false },
    { "isarray", GScr_IsArray, 0x101993D0, false },
    { "isalive", GScr_IsAlive, 0x1019A820, false },
    { "getdvar", GScr_GetDvar, 0x101A1340, false },
    { "getdvarint", GScr_GetDvarInt, 0x101A1260, false },
    { "getdvarfloat", GScr_GetDvarFloat, 0x101A11E0, false },
    { "getdvarvector", GScr_GetDvarVector, 0x101A12D0, false },
    { "setdvar", GScr_SetDvar, 0x101A7580, false },
    { "gettime", GScr_GetTime, 0x10199380, false },
    { "getentbynum", Scr_GetEntByNum, 0x101A11A0, true },
    { "getweaponmodel", GScr_GetWeaponModel, 0x101A74C0, false },
    { "getanimlength", GScr_GetAnimLength, 0x1019A750, false },
    { "animhasnotetrack", GScr_AnimHasNotetrack, 0x1019F8B0, false },
    { "getnotetracktimes", GScr_GetNotetrackTimes, 0x1019F870, false },
    { "getbrushmodelcenter", GScr_GetBrushModelCenter, 0x1019F7B0, false },
    { "objective_add", Scr_Objective_Add, 0x101A7A40, false },
    { "objective_delete", Scr_Objective_Delete, 0x1019A680, false },
    { "objective_state", Scr_Objective_State, 0x101A0AB0, false },
    { "objective_icon", Scr_Objective_Icon, 0x101A79C0, false },
    { "objective_position", Scr_Objective_Position, 0x1019A5A0, false },
    { "objective_onentity", Scr_Objective_OnEntity, 0x1019A4E0, false },
    { "objective_current", Scr_Objective_Current, 0x1019A410, false },
    { "fake_objective", Scr_FakeObjective, 0x101A6D10, false },
    { "missile_createattractorent", Scr_MissileCreateAttractor<true, true>, 0x10175150, false },
    { "missile_createattractororigin", Scr_MissileCreateAttractor<true, false>, 0x10174F80, false },
    { "missile_createrepulsorent", Scr_MissileCreateAttractor<false, true>, 0x10175070, false },
    { "missile_createrepulsororigin", Scr_MissileCreateAttractor<false, false>, 0x10174E90, false },
    { "missile_deleteattractor", Scr_MissileDeleteAttractor, 0x10174E10, false },
    { "bullettrace", Scr_BulletTrace, 0x101A0480, false },
    { "bullettracepassed", Scr_BulletTracePassed, 0x1019A350, false },
    { "sighttracepassed", Scr_SightTracePassed, 0x1019A260, false },
    { "physicstrace", Scr_PhysicsTrace, 0x1019F370, false },
    { "playerphysicstrace", Scr_PlayerPhysicsTrace, 0x1019F260, false },
    { "getmovedelta", GScr_GetMoveDelta, 0x1019E3E0, false },
    { "getangledelta", GScr_GetAngleDelta, 0x10199E80, false },
    { "getnorthyaw", GScr_GetNorthYaw, 0x101A4420, false },
    { "randomint", Scr_RandomInt, 0x10199080, false },
    { "randomfloat", Scr_RandomFloat, 0x10198FE0, false },
    { "randomintrange", Scr_RandomIntRange, 0x10198EF0, false },
    { "randomfloatrange", Scr_RandomFloatRange, 0x10198DD0, false },
    { "sin", GScr_DegreesFunction<FloatSin>, 0x10198D60, false },
    { "cos", GScr_DegreesFunction<FloatCos>, 0x10198CE0, false },
    { "tan", GScr_DegreesFunction<FloatTan>, 0x10198BF0, false },
    { "asin", GScr_ArcFunction<FloatAsin>, 0x10198B20, false },
    { "acos", GScr_ArcFunction<FloatAcos>, 0x10198A50, false },
    { "atan", GScr_Atan, 0x101989D0, false },
    { "int", GScr_CastInt, 0x101A03E0, false },
    { "abs", GScr_FloatFunction<FloatAbs>, 0x10198970, false },
    { "min", GScr_Min, 0x101988E0, false },
    { "max", GScr_Max, 0x10198850, false },
    { "floor", GScr_FloatFunction<FloatFloor>, 0x101987A0, false },
    { "ceil", GScr_FloatFunction<FloatCeil>, 0x10198720, false },
    { "sqrt", GScr_FloatFunction<FloatSqrt>, 0x101986B0, false },
    { "weaponfiretime", GScr_WeaponFireTime, 0x101A68F0, false },
    { "isweaponcliponly", GScr_IsWeaponClipOnly, 0x101A6880, false },
    { "vectorfromlinetopoint", GScr_VectorFromLineToPoint, 0x1019F040, false },
    { "pointonsegmentnearesttopoint", GScr_PointOnSegmentNearestToPoint, 0x1019EDF0, false },
    { "distance", Scr_Distance, 0x101985B0, false },
    { "distance2d", Scr_Distance2D, 0x101984E0, false },
    { "distancesquared", Scr_DistanceSquared, 0x101983F0, false },
    { "length", Scr_Length, 0x10198360, false },
    { "lengthsquared", Scr_LengthSquared, 0x101982D0, false },
    { "closer", Scr_Closer, 0x10198150, false },
    { "vectordot", Scr_VectorDot, 0x101980A0, false },
    { "vectornormalize", Scr_VectorNormalize, 0x1019ECD0, false },
    { "vectortoangles", Scr_VectorToAngles, 0x1019EC60, false },
    { "vectorlerp", Scr_VectorLerp, 0x1019EB50, false },
    { "anglestoup", Scr_AnglesToUp, 0x1019E9E0, false },
    { "anglestoright", Scr_AnglesToRight, 0x1019E860, false },
    { "anglestoforward", Scr_AnglesToForward, 0x1019E770, false },
    { "combineangles", Scr_CombineAngles, 0x1019E4E0, false },
    { "issubstr", Scr_IsSubStr, 0x101A0350, false },
    { "getsubstr", Scr_GetSubStr, 0x101A0200, false },
    { "tolower", Scr_ToLower, 0x101A0130, false },
    { "strtok", Scr_StrTok, 0x1019FF90, false },
    { "setblur", Scr_SetBlur, 0x1019A140, false },
    { "musicplay", Scr_MusicPlay, 0x1019FE90, false },
    { "musicstop", Scr_MusicStop, 0x1019A060, false },
    { "soundfade", Scr_SoundFade, 0x10198020, false },
    { "precachemodel", Scr_PrecacheModel, 0x101A4610, false },
    { "precacheshellshock", Scr_PrecacheShellShock, 0x101A66D0, false },
    { "precacheitem", Scr_PrecacheItem, 0x101A78E0, false },
    { "precacheallbuyableitems", Scr_PrecacheAllBuyableItems, 0x101A77D0, false },
    { "precacheshader", Scr_PrecacheShader, 0x101A6620, false },
    { "precachestring", Scr_PrecacheString, 0x101A65B0, false },
    { "precacherumble", Scr_Nothing, 0x10197590, false },
    { "loadfx", Scr_LoadFX, 0x101A64A0, false },
    { "playfx", Scr_PlayFX, 0x101A6230, false },
    { "playfxontag", Scr_PlayFXOnTag, 0x101A4020, false },
    { "playloopedfx", Scr_PlayLoopedFX, 0x101A5EE0, false },
    { "spawnfx", Scr_SpawnFX, 0x101A5C10, false },
    { "triggerfx", Scr_TriggerFX, 0x10199D80, false },
    { "setfxtintcolor", Scr_SetFxTint<4>, 0x10199CA0, false },
    { "setfxtintalpha", Scr_SetFxTint<2>, 0x10199BE0, false },
    { "physicsexplosionsphere", Scr_PhysicsExplosionSphere, 0x101A3EC0, false },
    { "physicsexplosioncylinder", Scr_PhysicsExplosionCylinder, 0x101A3A10, false },
    { "physicsjolt", Scr_PhysicsRadiusJolt, 0x101A3D20, false },
    { "physicsjitter", Scr_PhysicsRadiusJitter, 0x101A3B70, false },
    { "setexpfog", Scr_SetExpFog, 0x101A5A40, false },
    { "grenadeexplosioneffect", Scr_GrenadeExplosionEffect, 0x101A44C0, false },
    { "radiusdamage", GScr_RadiusDamage, 0x101A8820, false },
    { "setplayerignoreradiusdamage", GScr_SetPlayerIgnoreRadiusDamage, 0x10198010, false },
    { "getnumparts", GScr_GetNumParts, 0x1019FD80, false },
    { "getpartname", GScr_GetPartName, 0x1019FC90, false },
    { "earthquake", GScr_Earthquake, 0x101A2FA0, false },
    { "newhudelem", GScr_NewHudElem, 0x1015C030, false },
    { "newclienthudelem", GScr_NewClientHudElem, 0x1015BF60, false },
    { "newteamhudelem", GScr_NewTeamHudElem, 0x1015BE70, false },
    { "resettimeout", GScr_ResetTimeout, 0x10234C20, false },
    { "weaponfiretime", GScr_WeaponFireTime, 0x101A68F0, false },
    { "weaponclipsize", GScr_WeaponClipSize, 0x101A6BA0, false },
    { "weaponissemiauto", GScr_WeaponIsSemiAuto, 0x101A6B30, false },
    { "weaponisboltaction", GScr_WeaponIsBoltAction, 0x101A6AC0, false },
    { "weapontype", GScr_WeaponType, 0x101A6A50, false },
    { "weaponclass", GScr_WeaponClass, 0x101A69E0, false },
    { "weaponinventorytype", GScr_WeaponInventoryType, 0x101A6810, false },
    { "weaponstartammo", GScr_WeaponStartAmmo, 0x101A6770, false },
    { "isremovedentity", GScr_IsRemovedEntity, 0x10197D20, false },
    { "isplayer", GScr_IsPlayer, 0x10199B60, false },
    { "isplayernumber", GScr_IsPlayerNumber, 0x10197CC0, false },
    { "setwinningplayer", GScr_SetWinningPlayer, 0x101A3290, false },
    { "setwinningteam", GScr_SetWinningTeam, 0x101A3160, false },
    { "announcement", GScr_Announcement, 0x101A59D0, false },
    { "clientannouncement", GScr_ClientAnnouncement, 0x101A5950, false },
    { "getteamscore", GScr_GetTeamScore, 0x1019E340, false },
    { "setteamscore", GScr_SetTeamScore, 0x1019E2A0, false },
    { "setclientnamemode", GScr_SetClientNameMode, 0x1019E260, false },
    { "updateclientnames", GScr_UpdateClientNames, 0x101A5860, false },
    { "getteamplayersalive", GScr_GetTeamPlayersAlive, 0x1019E180, false },
    { "objective_team", GScr_Objective_Team, 0x1019F480, false },
    { "logprint", GScr_LogPrint, 0x101A09A0, false },
    { "worldentnumber", GScr_WorldEntNumber, 0x10199340, false },
    { "obituary", GScr_Obituary, 0x101A6C10, false },
    { "positionwouldtelefrag", GScr_PositionWouldTelefrag, 0x10199170, false },
    { "getstarttime", GScr_GetStartTime, 0x10199120, false },
    { "precachemenu", GScr_PrecacheMenu, 0x101A4FD0, false },
    { "precachestatusicon", GScr_PrecacheStatusIcon, 0x101A4CE0, false },
    { "precacheheadicon", GScr_PrecacheHeadIcon, 0x101A4A40, false },
    { "precachelocationselector", GScr_PrecacheLocationSelector, 0x101A47A0, false },
    { "map_restart", GScr_MapRestart, 0x10197C40, false },
    { "exitlevel", GScr_ExitLevel, 0x101A21C0, false },
    { "addtestclient", GScr_AddTestClient, 0x101A87C0, false },
    { "makedvarserverinfo", GScr_MakeDvarServerInfo, 0x101A5740, false },
    { "setarchive", GScr_Nothing, 0x10197530, false },
    { "allclientsprint", GScr_AllClientsPrint, 0x1019FBB0, false },
    { "clientprint", GScr_ClientPrint, 0x1019FAB0, false },
    { "mapexists", GScr_MapExists, 0x1019FB90, false },
    { "isvalidgametype", GScr_IsValidGameType, 0x1019FB20, false },
    { "matchend", GScr_Nothing, 0x101974F0, false },
    { "setplayerteamrank", GScr_SetPlayerTeamRank, 0x101999B0, false },
    { "sendranks", GScr_SendRanks, 0x10197A30, false },
    { "endparty", Scr_Nothing, 0x101974E0, false },
    { "setteamradar", GScr_SetTeamRadar, 0x1019DAA0, false },
    { "getteamradar", GScr_GetTeamRadar, 0x1019D9F0, false },
    { "getassignedteam", GScr_GetAssignedTeam, 0x101998D0, false },
    { "enablevoicepipe", GScr_EnableVoicePipe, 0x10199820, false },
    { "disablevoicepipe", GScr_DisableVoicePipe, 0x10199770, false },
    { "setvotestring", GScr_SetVoteString, 0x101A2C80, false },
    { "setvotetime", GScr_SetVoteTime, 0x101A2C20, false },
    { "setvoteyescount", GScr_SetVoteYesCount, 0x101A2BE0, false },
    { "setvotenocount", GScr_SetVoteNoCount, 0x101A2BB0, false },
    { "openfile", Scr_Nothing, 0x10197580, true },
    { "closefile", Scr_Nothing, 0x10197570, true },
    { "fprintln", Scr_Nothing, 0x10197750, true },
    { "fprintfields", Scr_Nothing, 0x10197740, true },
    { "freadln", Scr_Nothing, 0x10197550, true },
    { "fgetarg", Scr_Nothing, 0x10197540, true },
    { "kick", GScr_KickPlayer, 0x10197C10, false },
    { "ban", GScr_BanPlayer, 0x10197BE0, false },
    { "map", GScr_LoadMap, 0x1019FC00, false },
    { "playrumbleonposition", Scr_Nothing, 0x10197520, false },
    { "playrumblelooponposition", Scr_Nothing, 0x10197510, false },
    { "stopallrumbles", Scr_Nothing, 0x10197500, false },
    { "soundexists", ScrCmd_SoundExists, 0x101A0D60, false },
    { "issplitscreen", GScr_IsSplitscreen, 0x10197BD0, false },
    { "setminimap", GScr_SetMiniMap, 0x101A2950, false },
    { "setmapcenter", GScr_SetMapCenter, 0x101A5680, false },
    { "getarraykeys", GScr_GetArrayKeys, 0x1019FA40, false },
    { "searchforonlinegames", GScr_PartyCommand<0>, 0x10197900, false },
    { "quitlobby", GScr_PartyCommand<1>, 0x101978F0, false },
    { "quitparty", GScr_PartyCommand<2>, 0x101978E0, false },
    { "startparty", GScr_PartyCommand<3>, 0x101978D0, false },
    { "startprivatematch", GScr_PartyCommand<4>, 0x101978C0, false },
    { "visionsetnaked", Scr_VisionSetNaked, 0x101A3740, false },
    { "visionsetallied", Scr_VisionSetAllied, 0x101A3670, false },
    { "visionsetaxis", Scr_VisionSetAxis, 0x101A35A0, false },
    { "visionsetnight", Scr_VisionSetNight, 0x101A34D0, false },
    { "visionsetdarkness", Scr_VisionSetDarkness, 0x101A3400, false },
    { "visionsetsecondary", Scr_VisionSetSecondary, 0x101A3350, false },
    { "tablelookup", Scr_TableLookup, 0x1019FDF0, false },
    { "stringtofloat", GScr_StringToFloat, 0x1019F9D0, false },
    { "setwatersplashfx", Scr_SetWaterEffect<0>, 0x101A2910, false },
    { "setwaterfootsplashfx", Scr_SetWaterEffect<1>, 0x101A28D0, false },
    { "setwaterwadeidlefx", Scr_SetWaterEffect<2>, 0x101A2890, false },
    { "setwaterwadefx", Scr_SetWaterEffect<3>, 0x101A2850, false },
    { "getgameweaponnameforloadoutnum", Scr_GetWeaponNameForLoadout, 0x1019D8E0, false },
    { "dynent_startphysics", Scr_DynEnt_StartPhysics, 0x104585E0, false },
    { "dynent_stopphysics", Scr_DynEnt_Command<'b', false>, 0x104585A0, false },
    { "dynent_addforce", Scr_DynEnt_VectorCommand<'c'>, 0x10458520, false },
    { "dynent_changegravitydir", Scr_DynEnt_VectorCommand<'d'>, 0x104584A0, false },
    { "dynent_changegravityscale", Scr_DynEnt_ChangeGravityScale, 0x10458440, false },
    { "dynent_removeconstraint", Scr_DynEnt_Command<'f', true>, 0x104583E0, false },
    { "dynent_removeallconstraints", Scr_DynEnt_Command<'g', false>, 0x104583A0, false },
    { "dynent_reattachstaticconstraint", Scr_DynEnt_Command<'h', true>, 0x10458340, false },
    { "dynent_createdynamicpointconstraint", Scr_DynEnt_CreatePointConstraint<false>, 0x104582B0, false },
    { "dynent_createdynamicdistanceconstraint", Scr_DynEnt_CreateDistanceConstraint<false>, 0x10458210, false },
    { "dynent_createdynamichingeconstraint", Scr_DynEnt_CreateHingeConstraint<false>, 0x10458130, false },
    { "dynent_createdynamicentitypointconstraint", Scr_DynEnt_CreatePointConstraint<true>, 0x10458090, false },
    { "dynent_createdynamicentitydistanceconstraint", Scr_DynEnt_CreateDistanceConstraint<true>, 0x10457FE0, false },
    { "dynent_createdynamicentityhingeconstraint", Scr_DynEnt_CreateHingeConstraint<true>, 0x10457F00, false },
    { "dynent_linkdynamicconstrainttoentity", Scr_DynEnt_LinkConstraintToEntity, 0x10457E90, false },
    { "phys_changedefaultgravitydir", Scr_Phys_ChangeDefaultGravityDir, 0x10457E00, false },
    { "phys_changedefaultgravityscale", Scr_Phys_ChangeDefaultGravityScale, 0x10457D90, false },
};

// jb_mp_s: 0x10197460
void (*Scr_GetFunction(const char **name, int32_t *type))()
{
    for (const ScriptFunction &function : s_functions)
    {
        if (strcmp(*name, function.name) != 0)
            continue;
        *name = function.name;
        *type = function.developerOnly;
        return function.handler;
    }
    return nullptr;
}

// jb_mp_s: 0x101976F0
void (*Scr_GetMethod(const char **name, int32_t *type))(scr_entref_t entref)
{
    *type = 0;
    // The first list that has the name wins. Only the last one passes on that a method is for developers.
    for (const auto getMethod : { Player_GetMethod, ScriptEnt_GetMethod, HudElem_GetMethod, Helicopter_GetMethod })
    {
        if (const ScriptMethod *const method = getMethod(*name))
        {
            *name = method->name;
            return method->handler;
        }
    }
    if (const ScriptMethod *const method = Entity_GetMethod(*name))
    {
        *name = method->name;
        *type = method->developerOnly;
        return method->handler;
    }
    return nullptr;
}

} // namespace qos
