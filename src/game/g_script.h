#pragma once

// The script engine as the game sees it. The engine's own headers bring the base's IW4 structs with them, so only
// g_script.cpp includes them; this is the whole surface between the two.

#include <cstdint>
#include <string>
#include <vector>

namespace qos
{

struct XAnim_s;

using scrString_t = uint16_t; // a string of the script engine; 0 is none

// Same layout as the engine's: it is passed on by a cast of the handlers.
struct scr_entref_t
{
    uint16_t entnum;
    uint16_t classnum; // scrClassnum_t
};
static_assert(sizeof(scr_entref_t) == 4);

enum scrClassnum_t : uint32_t
{
    SCR_CLASS_ENTITY = 0,
    SCR_CLASS_HUDELEM = 1,
    SCR_CLASS_PATHNODE = 2,
    SCR_CLASS_VEHICLENODE = 3,
    SCR_CLASS_COUNT = 4,
};

enum scrVartype_t : int32_t
{
    SCR_VAR_UNDEFINED = 0,
    SCR_VAR_POINTER = 1,
    SCR_VAR_STRING = 2,
    SCR_VAR_ISTRING = 3,
    SCR_VAR_VECTOR = 4,
    SCR_VAR_FLOAT = 5,
    SCR_VAR_INTEGER = 6,
    SCR_VAR_DEAD_ENTITY = 0x13,
    SCR_VAR_ENTITY = 0x14,
    SCR_VAR_ARRAY = 0x15,
    SCR_VAR_DEAD_THREAD = 0x16,
};

// Where a client's field numbers start in the class of the entities.
constexpr int32_t SCR_CLIENT_FIELD_BASE = 0xC000;

// The names of scripts that run beside those of the game: their main before the structs of the map are made, their init
// when the game type has started. From the program; may be null.
extern std::vector<std::string> (*g_findCustomScripts)();

// ---- strings ----

scrString_t SL_GetString(const char *text, uint32_t user);
scrString_t SL_GetLowercaseString(const char *text, uint32_t user);
scrString_t SL_FindString(const char *text);
scrString_t SL_FindLowercaseString(const char *text);
const char *SL_ConvertToString(scrString_t string); // null for 0
void SL_AddRefToString(scrString_t string);
void SL_RemoveRefToString(scrString_t string);
void SL_ShutdownSystem(uint32_t user);
// The new string gets a reference, the old one loses its own.
void Scr_SetString(scrString_t *to, scrString_t from);

// ---- parameters of the builtin that runs ----

uint32_t Scr_GetNumParam();
int32_t Scr_GetType(uint32_t index);
const char *Scr_GetTypeName(uint32_t index);
uint32_t Scr_GetPointerType(uint32_t index);
int32_t Scr_GetInt(uint32_t index);
float Scr_GetFloat(uint32_t index);
const char *Scr_GetString(uint32_t index);
const char *Scr_GetIString(uint32_t index);
const char *Scr_GetDebugString(uint32_t index);
scrString_t Scr_GetConstString(uint32_t index);
scrString_t Scr_GetConstStringIncludeNull(uint32_t index);
scrString_t Scr_GetConstLowercaseString(uint32_t index);
void Scr_GetVector(uint32_t index, float *value);
scr_entref_t Scr_GetEntityRef(uint32_t index);
uint32_t Scr_GetObject(uint32_t index);
const XAnim_s *Scr_GetAnim(uint32_t index, uint32_t *animIndex); // the tree, and the number in it

// ---- results, and parameters of what is called ----

void Scr_AddUndefined();
void Scr_AddBool(bool value);
void Scr_AddInt(int32_t value);
void Scr_AddFloat(float value);
void Scr_AddString(const char *value);
void Scr_AddIString(const char *value);
void Scr_AddConstString(scrString_t value);
void Scr_AddVector(const float *value);
void Scr_AddEntityNum(uint32_t entnum, uint32_t classnum);
void Scr_AddObject(uint32_t id);
void Scr_AddAnim(const XAnim_s *anims, uint32_t animIndex);
void Scr_AddStruct();
void Scr_MakeArray();
void Scr_AddArray(); // moves the last value into the array under it
void Scr_AddArrayStringIndexed(scrString_t key); // the same with a key
void Scr_AddArrayKeys(uint32_t arrayId);

// ---- errors ----

// They leave the builtin (longjmp), so nothing that needs a destructor may be alive.
[[noreturn]] void Scr_Error(const char *text);
[[noreturn]] void Scr_ParamError(uint32_t index, const char *text);
[[noreturn]] void Scr_ObjectError(const char *text);
[[noreturn]] void G_ScriptErrorReturned(); // g_utils.cpp: ends the game with an error

// ---- threads and notifies ----

void Scr_NotifyNum(uint32_t entnum, uint32_t classnum, scrString_t name, uint32_t paramcount);
void Scr_NotifyLevel(scrString_t name, uint32_t paramcount);
uint16_t Scr_ExecThread(int32_t handle, uint32_t paramcount);
uint16_t Scr_ExecEntThreadNum(uint32_t entnum, uint32_t classnum, int32_t handle, uint32_t paramcount);
void Scr_AddExecThread(int32_t handle, uint32_t paramcount); // its result is then read with Scr_GetObject(0)
void Scr_FreeThread(uint16_t thread);
void Scr_RunCurrentThreads();
void Scr_IncTime();
void Scr_ResetTimeout();

// ---- entities and fields ----

void Scr_FreeEntityNum(uint32_t entnum, uint32_t classnum);
void Scr_FreeEntityList();
void Scr_AddClassField(uint32_t classnum, const char *name, uint32_t offset);
int32_t Scr_GetFieldOffset(uint32_t classnum, const char *name); // -1: no such field
uint32_t Scr_FindField(const char *name, int32_t *type);         // a field that a script has used
void Scr_SetDynamicEntityField(uint32_t entnum, uint32_t classnum, uint32_t field);
void Scr_SetStructField(uint32_t structId, uint32_t field);

// The arrays "pers" of the clients. They live as long as the players stay.
uint16_t Scr_AllocArray();
void Scr_ReleaseObject(uint16_t id);

// ---- the life of the script system ----

void Scr_BeginLoadScripts();
bool Scr_LoadScript(const char *name);
int32_t Scr_GetFunctionHandle(const char *script, const char *function);
void Scr_PostCompileScripts();
void Scr_AddFieldsForRadiant();
void Scr_EndLoadScripts(); // with the animation trees
void Scr_FreeScripts();
void Scr_InitSystem();
void Scr_ShutdownSystem();
bool Scr_IsSystemActive();
void Scr_SetLoading(bool loading);
void Scr_AllocGameVariable();
void Scr_FreeGameVariable();
void Scr_SetClassMap(uint32_t classnum);
void Scr_RemoveClassMap(uint32_t classnum);

void Scr_ConnectGame(); // gives the script engine the functions and fields of the game

struct ScriptUsage
{
    uint32_t objects;
    uint32_t values;
    uint32_t threads;
};
ScriptUsage Scr_GetUsage();

} // namespace qos
