#pragma once

#include <universal/com_memory.h>
#include "scr_variable.h"

static const char *var_typename[] =
{
    "undefined",
    "object",
    "string",
    "localized string",
    "vector",
    "float",
    "int",
    "codepos",
    "precodepos",
    "function",
    "stack",
    "animation",
    "developer codepos",
    "include codepos",
    "thread",
    "thread",
    "thread",
    "thread",
    "struct",
    "removed entity",
    "entity",
    "array",
    "removed thread",
};
static_assert(ARRAY_COUNT(var_typename) == VAR_COUNT);

struct scrVarPub_t
{
    char* fieldBuffer;
    uint16_t canonicalStrCount;
    bool developer_script;
    bool evaluate;
    uint32_t time;
    uint32_t timeArrayId;
    uint32_t pauseArrayId;
    uint32_t notifyArrayId;
    uint32_t stackArrayId;
    uint32_t levelId;
    uint32_t gameId;
    uint32_t animId;
    uint32_t freeEntList;
    uint32_t tempVariable;
    uint32_t numChildVariables[VARIABLELIST_PARENT_LIST_COUNT];
    bool bInited;
    uint16_t savecount;
    uint16_t savecountMark;
    uint32_t entId;
    uint32_t entFieldName;
    uint32_t checksum;
    HunkUser* programHunkUser;
    const char* endScriptBuffer;
    const char* programBuffer;
    uint16_t saveIdMap[VARIABLELIST_PARENT_SIZE];
    uint16_t saveIdMapRev[VARIABLELIST_PARENT_SIZE];
};
static_assert(offsetof(scrVarPub_t, time) == 0xC && offsetof(scrVarPub_t, timeArrayId) == 0x10);
static_assert(offsetof(scrVarPub_t, numChildVariables) == 0x34);

struct scrVarDev_t
{
    bool developer;
    const char* error_message;
    int error_index;
    bool errorDialog; // com_scripterrordialog: a fatal script error goes to Com_Error
    bool bScriptProfile;
    float scriptProfileMinTime;
    bool bScriptProfileBuiltin;
    float scriptProfileBuiltinMinTime;
    uint32_t numScriptThreads;
    uint32_t numScriptValues;
    uint32_t numScriptObjects;
    const char* varUsagePos;
    int ext_threadcount;
    int totalObjectRefCount;
    volatile uint32_t totalVectorRefCount;
};

struct PrecacheEntry
{
    uint16_t filename;
    bool include;

    uint32_t sourcePos;
};
static_assert(sizeof(PrecacheEntry) == 0x8);

extern scrVarPub_t scrVarPub;
extern scrVarDev_t scrVarDev;

#define Scr_IsDeveloper() (scrVarDev.developer)
#define Scr_StoreErrorIndex(index) ((void)(scrVarDev.error_index = (index)))
#define Scr_StoreErrorMessage(message) ((void)(scrVarDev.error_message = (message)))
extern scrVarDebugPub_t scrVarDebugPubBuf;

int Scr_IsInOpcodeMemory(char const* pos);
bool Scr_IsIdentifier(char const* token);

int Scr_GetFunctionHandle(char const*, char const*);
uint32_t SL_TransferToCanonicalString(uint32_t);
uint32_t SL_GetCanonicalString(char const*);

void Scr_BeginLoadAnimTrees(int);
int Scr_ScanFile(unsigned char*, int);
uint32_t Scr_LoadScriptInternal(char const*, struct PrecacheEntry*, int);
uint32_t Scr_LoadScript(char const*);
void Scr_PostCompileScripts(void);
void Scr_EndLoadScripts(void);
void Scr_PrecacheAnimTrees(void* (__cdecl*)(int), int);
void Scr_EndLoadAnimTrees(void);
void Scr_FreeScripts(unsigned char);
void __cdecl Scr_InitProgramHunkUser();
void __cdecl Scr_ShutdownProgramHunkUser();
void Scr_BeginLoadScripts(void);

#define SCR_DEV_COUNT(expr) ((void)(expr))

#define SCR_SET_VAR_USAGE_POS(pos) ((void)(scrVarDev.varUsagePos = (pos)))

extern scrVarDebugPub_t *scrVarDebugPub;
