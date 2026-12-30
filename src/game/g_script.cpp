// The only file of the game that sees the headers of the script engine.

#include "g_script.h"

#include <universal/q_shared.h>
#include <qcommon/qcommon.h>
#include <script/scr_animtree.h>
#include <script/scr_compiler.h>
#include <script/scr_host.h>
#include <script/scr_main.h>
#include <script/scr_stringlist.h>
#include <script/scr_variable.h>
#include <script/scr_vm.h>

#include <cstdlib>

#undef GetObject

namespace qos
{

static_assert(SCR_VAR_DEAD_ENTITY == (int32_t)::VAR_DEAD_ENTITY && SCR_VAR_ARRAY == (int32_t)::VAR_ARRAY);
static_assert(SCR_VAR_INTEGER == (int32_t)::VAR_INTEGER && SCR_VAR_DEAD_THREAD == (int32_t)::VAR_DEAD_THREAD);
static_assert(sizeof(::scr_entref_t) == sizeof(scr_entref_t));

// ---- strings ----

scrString_t SL_GetString(const char *text, uint32_t user)
{
    return (scrString_t)::SL_GetString(text, user);
}

scrString_t SL_GetLowercaseString(const char *text, uint32_t user)
{
    return (scrString_t)::SL_GetLowercaseString(text, user);
}

scrString_t SL_FindString(const char *text)
{
    return (scrString_t)::SL_FindString(text);
}

scrString_t SL_FindLowercaseString(const char *text)
{
    return (scrString_t)::SL_FindLowercaseString(text);
}

const char *SL_ConvertToString(scrString_t string)
{
    return string ? ::SL_ConvertToString(string) : nullptr;
}

void SL_AddRefToString(scrString_t string)
{
    ::SL_AddRefToString(string);
}

void SL_RemoveRefToString(scrString_t string)
{
    ::SL_RemoveRefToString(string);
}

void SL_ShutdownSystem(uint32_t user)
{
    ::SL_ShutdownSystem(user);
}

void Scr_SetString(scrString_t *to, scrString_t from)
{
    ::Scr_SetString(to, from);
}

// ---- parameters ----

uint32_t Scr_GetNumParam()
{
    return ::Scr_GetNumParam();
}

int32_t Scr_GetType(uint32_t index)
{
    return ::Scr_GetType(index);
}

const char *Scr_GetTypeName(uint32_t index)
{
    return ::Scr_GetTypeName(index);
}

uint32_t Scr_GetPointerType(uint32_t index)
{
    return ::Scr_GetPointerType(index);
}

int32_t Scr_GetInt(uint32_t index)
{
    return ::Scr_GetInt(index);
}

float Scr_GetFloat(uint32_t index)
{
    return ::Scr_GetFloat(index);
}

const char *Scr_GetString(uint32_t index)
{
    return ::Scr_GetString(index);
}

const char *Scr_GetIString(uint32_t index)
{
    return ::Scr_GetIString(index);
}

const char *Scr_GetDebugString(uint32_t index)
{
    return ::Scr_GetDebugString(index);
}

scrString_t Scr_GetConstString(uint32_t index)
{
    return (scrString_t)::Scr_GetConstString(index);
}

scrString_t Scr_GetConstStringIncludeNull(uint32_t index)
{
    return (scrString_t)::Scr_GetConstStringIncludeNull(index);
}

scrString_t Scr_GetConstLowercaseString(uint32_t index)
{
    return (scrString_t)::Scr_GetConstLowercaseString(index);
}

void Scr_GetVector(uint32_t index, float *value)
{
    ::Scr_GetVector(index, value);
}

scr_entref_t Scr_GetEntityRef(uint32_t index)
{
    const ::scr_entref_t entref = ::Scr_GetEntityRef(index);
    return { entref.entnum, entref.classnum };
}

uint32_t Scr_GetObject(uint32_t index)
{
    return ::Scr_GetObject(index);
}

const XAnim_s *Scr_GetAnim(uint32_t index, uint32_t *animIndex)
{
    const ::scr_anim_s anim = ::Scr_GetAnim(index, nullptr);
    *animIndex = anim.index;
    return (const XAnim_s *)::Scr_GetAnims(anim.tree);
}

// ---- results ----

void Scr_AddUndefined()
{
    ::Scr_AddUndefined();
}

void Scr_AddBool(bool value)
{
    ::Scr_AddBool(value);
}

void Scr_AddInt(int32_t value)
{
    ::Scr_AddInt(value);
}

void Scr_AddFloat(float value)
{
    ::Scr_AddFloat(value);
}

void Scr_AddString(const char *value)
{
    ::Scr_AddString(value);
}

void Scr_AddIString(const char *value)
{
    ::Scr_AddIString(value);
}

void Scr_AddConstString(scrString_t value)
{
    ::Scr_AddConstString(value);
}

void Scr_AddVector(const float *value)
{
    ::Scr_AddVector(value);
}

void Scr_AddEntityNum(uint32_t entnum, uint32_t classnum)
{
    ::Scr_AddEntityNum(entnum, classnum);
}

void Scr_AddObject(uint32_t id)
{
    ::Scr_AddObject(id);
}

void Scr_AddAnim(const XAnim_s *anims, uint32_t animIndex)
{
    ::scr_anim_s anim{};
    anim.index = (uint16_t)animIndex;
    anim.tree = (uint16_t)::Scr_GetAnimsIndex((const ::XAnim_s *)anims);
    ::Scr_AddAnim(anim);
}

void Scr_AddStruct()
{
    ::Scr_AddStruct();
}

void Scr_MakeArray()
{
    ::Scr_MakeArray();
}

void Scr_AddArray()
{
    ::Scr_AddArray();
}

void Scr_AddArrayStringIndexed(scrString_t key)
{
    ::Scr_AddArrayStringIndexed(key);
}

void Scr_AddArrayKeys(uint32_t arrayId)
{
    ::Scr_AddArrayKeys(arrayId);
}

// ---- errors ----

void Scr_Error(const char *text)
{
    ::Scr_Error(text);
    G_ScriptErrorReturned();
}

void Scr_ParamError(uint32_t index, const char *text)
{
    ::Scr_ParamError(index, text);
    G_ScriptErrorReturned();
}

void Scr_ObjectError(const char *text)
{
    ::Scr_ObjectError(text);
    G_ScriptErrorReturned();
}

// ---- threads and notifies ----

void Scr_NotifyNum(uint32_t entnum, uint32_t classnum, scrString_t name, uint32_t paramcount)
{
    ::Scr_NotifyNum(entnum, classnum, name, paramcount);
}

void Scr_NotifyLevel(scrString_t name, uint32_t paramcount)
{
    ::Scr_NotifyLevel(name, paramcount);
}

uint16_t Scr_ExecThread(int32_t handle, uint32_t paramcount)
{
    return ::Scr_ExecThread(handle, paramcount);
}

uint16_t Scr_ExecEntThreadNum(uint32_t entnum, uint32_t classnum, int32_t handle, uint32_t paramcount)
{
    return ::Scr_ExecEntThreadNum(entnum, classnum, handle, paramcount);
}

void Scr_AddExecThread(int32_t handle, uint32_t paramcount)
{
    ::Scr_AddExecThread(handle, paramcount);
}

void Scr_FreeThread(uint16_t thread)
{
    ::Scr_FreeThread(thread);
}

void Scr_RunCurrentThreads()
{
    ::Scr_RunCurrentThreads();
}

void Scr_IncTime()
{
    ::Scr_IncTime();
}

void Scr_ResetTimeout()
{
    ::Scr_ResetTimeout();
}

// ---- entities and fields ----

void Scr_FreeEntityNum(uint32_t entnum, uint32_t classnum)
{
    ::Scr_FreeEntityNum(entnum, classnum);
}

void Scr_FreeEntityList()
{
    ::Scr_FreeEntityList();
}

void Scr_AddClassField(uint32_t classnum, const char *name, uint32_t offset)
{
    ::Scr_AddClassField(classnum, const_cast<char *>(name), offset); // it does not write to it
}

int32_t Scr_GetFieldOffset(uint32_t classnum, const char *name)
{
    return ::Scr_GetOffset(classnum, name);
}

uint32_t Scr_FindField(const char *name, int32_t *type)
{
    int engineType = 0;
    const uint32_t field = ::Scr_FindField(name, &engineType);
    *type = engineType;
    return field;
}

void Scr_SetDynamicEntityField(uint32_t entnum, uint32_t classnum, uint32_t field)
{
    ::Scr_SetDynamicEntityField(entnum, classnum, field);
}

void Scr_SetStructField(uint32_t structId, uint32_t field)
{
    ::Scr_SetStructField(structId, field);
}

uint16_t Scr_AllocArray()
{
    return (uint16_t)::Scr_AllocArray();
}

void Scr_ReleaseObject(uint16_t id)
{
    ::RemoveRefToObject(id);
}

// ---- the life of the script system ----

void Scr_BeginLoadScripts()
{
    ::Scr_BeginLoadScripts();
}

bool Scr_LoadScript(const char *name)
{
    return ::Scr_LoadScript(name) != 0;
}

int32_t Scr_GetFunctionHandle(const char *script, const char *function)
{
    return ::Scr_GetFunctionHandle(script, function);
}

static void *__cdecl Scr_AllocAnimTree(int size)
{
    // The trees live until the next map; the engine has no way to give single ones back.
    return calloc(1, (size_t)size);
}

// jb_mp_s: 0x10234A60
void Scr_AddFieldsForRadiant()
{
    ::Scr_AddFields("radiant", "txt");
}

// Before the fields are added: they lie behind the program in the same memory.
void Scr_PostCompileScripts()
{
    ::Scr_PostCompileScripts();
}

void Scr_EndLoadScripts()
{
    ::Scr_EndLoadScripts();
    ::Scr_PrecacheAnimTrees(Scr_AllocAnimTree, 1);
    ::Scr_EndLoadAnimTrees();
}

void Scr_FreeScripts()
{
    ::Scr_FreeScripts(1);
}

void Scr_InitSystem()
{
    ::Scr_InitSystem(1);
}

void Scr_ShutdownSystem()
{
    ::Scr_ShutdownSystem(1);
}

bool Scr_IsSystemActive()
{
    return ::Scr_IsSystemActive(1) != 0;
}

void Scr_SetLoading(bool loading)
{
    ::Scr_SetLoading(loading);
}

void Scr_AllocGameVariable()
{
    ::Scr_AllocGameVariable();
}

void Scr_FreeGameVariable()
{
    ::Scr_FreeGameVariable();
}

void Scr_SetClassMap(uint32_t classnum)
{
    ::Scr_SetClassMap(classnum);
}

void Scr_RemoveClassMap(uint32_t classnum)
{
    ::Scr_RemoveClassMap(classnum);
}

ScriptUsage Scr_GetUsage()
{
    return { ::scrVarDev.numScriptObjects, ::scrVarDev.numScriptValues, ::scrVarDev.numScriptThreads };
}

// ---- what the engine calls ----

// g_scr_main.cpp, g_spawn.cpp and g_hudelem.cpp
void (*Scr_GetFunction(const char **name, int32_t *type))();
void (*Scr_GetMethod(const char **name, int32_t *type))(scr_entref_t entref);
bool Scr_SetEntityField(int32_t entnum, int32_t offset);
void Scr_GetEntityField(int32_t entnum, int32_t offset);
bool Scr_SetHudElemField(int32_t entnum, int32_t offset);
void Scr_GetHudElemField(int32_t entnum, int32_t offset);

static bool SetObjectField(uint32_t classnum, int32_t entnum, int32_t offset)
{
    if (classnum == SCR_CLASS_ENTITY)
        return Scr_SetEntityField(entnum, offset);
    return classnum != SCR_CLASS_HUDELEM || Scr_SetHudElemField(entnum, offset);
}

static void GetObjectField(uint32_t classnum, int32_t entnum, int32_t offset)
{
    if (classnum == SCR_CLASS_ENTITY)
        Scr_GetEntityField(entnum, offset);
    else if (classnum == SCR_CLASS_HUDELEM)
        Scr_GetHudElemField(entnum, offset);
}

void Scr_ConnectGame()
{
    ::scr_host.getFunction = Scr_GetFunction;
    ::scr_host.getMethod = [](const char **name, int32_t *type) {
        return (void (*)(::scr_entref_t))Scr_GetMethod(name, type);
    };
    ::scr_host.setObjectField = SetObjectField;
    ::scr_host.getObjectField = GetObjectField;
}

} // namespace qos
