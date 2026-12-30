#include <universal/q_shared.h>
#include "scr_main.h"
#include "scr_stringlist.h"

#include <universal/assertive.h>
#include "scr_compiler.h"
#include "scr_vm.h"
#include "scr_animtree.h"
#include "scr_parsetree.h"
#include "scr_yacc.h"
#include "scr_parser.h"
#include <universal/com_memory.h>
#include <universal/com_files.h>
#include "scr_memorytree.h"
#include <qcommon/threads.h>
#include <setjmp.h>

void __cdecl Scr_SetLoadedImpureScript(bool loadedImpureScript);

#undef GetObject

int Scr_IsInOpcodeMemory(char const* pos)
{
    iassert(scrVarPub.programBuffer);
    iassert(pos);
    return (uint32_t)(pos - scrVarPub.programBuffer) < scrCompilePub.programLen;
}

bool Scr_IsIdentifier(char const* token)
{
    while (*token)
    {
        if (!I_iscsym(*token))
            return false;
        ++token;
    }
    return true;
}

int __cdecl Scr_GetFunctionHandle(const char* filename, const char* name)
{
    iassert(scrCompilePub.scripts);
    iassert(strlen(filename) < MAX_QPATH);

    const uint32_t canonicalName = Scr_CreateCanonicalFilename(filename);
    const uint32_t filePtr = FindVariable(scrCompilePub.scripts, canonicalName);
    SL_RemoveRefToString(canonicalName);
    if (!filePtr)
        return 0;

    const uint32_t fileId = FindObject(scrCompilePub.scripts, filePtr);
    const uint32_t str = SL_FindLowercaseString(name);
    if (!str)
        return 0;

    const uint32_t posId = FindVariable(fileId, str);
    if (!posId)
        return 0;

    const char *codePos = Scr_EvalVariable(fileId, posId).u.codePosValue;
    const uint32_t offset = (uint32_t)(codePos - scrVarPub.programBuffer);
    if (offset >= scrCompilePub.programLen)
        return 0;
    return (int)offset;
}

static void SL_BeginLoadScripts()
{
    memset((uint8_t*)scrCompilePub.canonicalStrings, 0, sizeof(scrCompilePub.canonicalStrings));
    scrVarPub.canonicalStrCount = 0;
}

void SL_EndLoadScripts()
{
    scrCompilePub.canonicalOrigin = scrCompilePub.canonicalStrings[SL_FindString("origin")];
}

static __forceinline uint32_t SL_TransferToCanonicalString_Inline(uint32_t stringValue)
{
	iassert(stringValue);
	SL_TransferRefToUser(stringValue, 2u);

	uint16_t *canonicalString = &scrCompilePub.canonicalStrings[stringValue];
	const uint32_t canonicalStr = *canonicalString;
	if (canonicalStr)
		return canonicalStr;

	return *canonicalString = ++scrVarPub.canonicalStrCount;
}

uint32_t SL_TransferToCanonicalString(uint32_t stringValue)
{
	iassert(stringValue);
	SL_TransferRefToUser(stringValue, 2u);

	uint16_t *canonicalString = &scrCompilePub.canonicalStrings[stringValue];
	const uint32_t canonicalStr = *canonicalString;
	if (canonicalStr)
		return canonicalStr;

	return *canonicalString = ++scrVarPub.canonicalStrCount;
}

uint32_t __cdecl SL_GetCanonicalString(const char* str)
{
    const uint32_t canonicalStr = scrCompilePub.canonicalStrings[SL_FindString(str)];
    if (canonicalStr)
        return canonicalStr;
    return SL_TransferToCanonicalString_Inline(SL_GetString_(str, 0, MT_TYPE_CLASS));
}

void __cdecl Scr_InitProgramHunkUser()
{
    iassert(!scrVarPub.programHunkUser);
    scrVarPub.programHunkUser = Hunk_UserCreate(0x180000, "Scr_BeginLoadScripts", 1, 7);
}

void __cdecl Scr_ShutdownProgramHunkUser()
{
    Hunk_UserDestroy(scrVarPub.programHunkUser);
    scrVarPub.programHunkUser = 0;
}

static __forceinline void Scr_BeginLoadAnimTrees_Inline(int user)
{
    SCR_SET_VAR_USAGE_POS("<script compile variable>");
    iassert(!scrAnimPub.animtree_loading);
    scrAnimPub.animtree_loading = 1;
    scrAnimPub.xanim_num[user] = 0;
    scrAnimPub.xanim_lookup[user][0].anims = 0;
    iassert(!scrAnimPub.animtrees);
    scrAnimPub.animtrees = Scr_AllocArray();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrAnimPub.animtrees];
    scrAnimPub.animtree_node = 0;
    scrCompilePub.developer_statement = 0;
}

void __cdecl Scr_BeginLoadAnimTrees(int user)
{
    Scr_BeginLoadAnimTrees_Inline(user);
}

int __cdecl Scr_ScanFile(unsigned char *buf, int max_size)
{
    char c = '*';
    int n;

    for (n = 0; n < max_size; n++)
    {
        c = *scrCompilePub.in_ptr++;
        if (!c || c == '\n')
            break;
        buf[n] = c;
    }
    if (c == '\n')
    {
        buf[n++] = c;
    }
    else if (!c)
    {
        if (scrCompilePub.parseBufStarted)
        {
            --scrCompilePub.in_ptr;
        }
        else
        {
            scrCompilePub.in_ptr = scrCompilePub.parseBuf;
            scrCompilePub.parseBufStarted = true;
        }
    }
    return n;
}

static __forceinline uint32_t Scr_LoadScriptInternal_Inline(const char *filename, PrecacheEntry *entries, int entriesCount)
{
    iassert(scrCompilePub.script_loading);
    iassert(strlen(filename) < MAX_QPATH);

    Hunk_CheckTempMemoryHighClear();

    const uint32_t name = Scr_CreateCanonicalFilename(filename);

    if (FindVariable(scrCompilePub.loadedscripts, name))
    {
        SL_RemoveRefToString(name);
        const uint32_t filePtr = FindVariable(scrCompilePub.scripts, name);
        if (filePtr)
            return FindObject(scrCompilePub.scripts, filePtr);
        return 0;
    }

    const uint32_t scriptId = GetNewVariable(scrCompilePub.loadedscripts, name);
    SL_RemoveRefToString(name);
    char extFilename[64];
    Com_sprintf(extFilename, 64, "%s.gsc", SL_ConvertToString(name));
    const char *oldSourceBuf = scrParserPub.sourceBuf;
    char *sourceBuffer = Scr_AddSourceBuffer(SL_ConvertToString(name), extFilename, TempMalloc(0), 1);
    if (!sourceBuffer)
        return 0;

    const uint32_t oldAnimTreeNames = scrAnimPub.animTreeNames;
    scrAnimPub.animTreeNames = 0;
    scrCompilePub.far_function_count = 0;
    Scr_InitAllocNode();

    const char *oldFilename = scrParserPub.scriptfilename;
    scrParserPub.scriptfilename = extFilename;
    scrCompilePub.parseBuf = sourceBuffer;
    scrCompilePub.in_ptr = "+";
    scrCompilePub.parseBufStarted = false;
    sval_u parseData;
    ScriptParse(&parseData, 0);
    scrCompilePub.parseBuf = 0;
    const uint32_t fileId = GetObject(scrCompilePub.scripts, GetVariable(scrCompilePub.scripts, name));

    const uint32_t fileCountId = GetObject(scrCompilePub.scriptsCount, GetVariable(scrCompilePub.scriptsCount, name));
    ScriptCompile(parseData, fileId, fileCountId, scriptId, entries, entriesCount);
    RemoveVariable(scrCompilePub.scriptsCount, name);
    scrParserPub.scriptfilename = oldFilename;
    scrParserPub.sourceBuf = oldSourceBuf;
    scrAnimPub.animTreeNames = oldAnimTreeNames;
    Hunk_CheckTempMemoryHighClear();
    return fileId;
}

uint32_t __cdecl Scr_LoadScriptInternal(const char *filename, PrecacheEntry *entries, int entriesCount)
{
    return Scr_LoadScriptInternal_Inline(filename, entries, entriesCount);
}

uint32_t __cdecl Scr_LoadScript(const char *filename)
{
    PrecacheEntry entries[MAX_PRECACHE_ENTRIES];

    return Scr_LoadScriptInternal_Inline(filename, &entries[0], 0);
}

void __cdecl Scr_PostCompileScripts()
{
    iassert(scrCompilePub.programLen == static_cast<uint>(TempMalloc(0) - scrVarPub.programBuffer));
    iassert(!scrAnimPub.animTreeNames);
}

static __forceinline void Scr_EndLoadScripts_Inline()
{
    SL_EndLoadScripts();
    SL_ShutdownSystem(2);
    scrCompilePub.script_loading = 0;
    if (!scrCompilePub.loadedscripts)
        MyAssertHandler(".\\script\\scr_main.cpp", 415, 0, "%s", "scrCompilePub.loadedscripts");
    ClearObject(scrCompilePub.loadedscripts);
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrCompilePub.loadedscripts];
    RemoveRefToObject(scrCompilePub.loadedscripts);
    scrCompilePub.loadedscripts = 0;
    if (!scrCompilePub.scripts)
        MyAssertHandler(".\\script\\scr_main.cpp", 429, 0, "%s", "scrCompilePub.scripts");
    ClearObject(scrCompilePub.scripts);
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrCompilePub.scripts];
    RemoveRefToObject(scrCompilePub.scripts);
    scrCompilePub.scripts = 0;

    iassert(scrCompilePub.scriptsCount);
    ClearObject(scrCompilePub.scriptsCount);
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrCompilePub.scriptsCount];
    RemoveRefToObject(scrCompilePub.scriptsCount);
    scrCompilePub.scriptsCount = 0;
    if (!scrCompilePub.builtinFunc)
        MyAssertHandler(".\\script\\scr_main.cpp", 438, 0, "%s", "scrCompilePub.builtinFunc");
    ClearObject(scrCompilePub.builtinFunc);
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrCompilePub.builtinFunc];
    RemoveRefToObject(scrCompilePub.builtinFunc);
    scrCompilePub.builtinFunc = 0;
    if (!scrCompilePub.builtinMeth)
        MyAssertHandler(".\\script\\scr_main.cpp", 447, 0, "%s", "scrCompilePub.builtinMeth");
    ClearObject(scrCompilePub.builtinMeth);
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrCompilePub.builtinMeth];
    RemoveRefToObject(scrCompilePub.builtinMeth);
    scrCompilePub.builtinMeth = 0;
    MT_Reset();
}

void __cdecl Scr_EndLoadScripts()
{
    Scr_EndLoadScripts_Inline();
}

void __cdecl Scr_PrecacheAnimTrees(void *(__cdecl *Alloc)(int), int user)
{
    uint32_t i;

    for (i = 1; i <= scrAnimPub.xanim_num[user]; ++i)
        Scr_LoadAnimTreeAtIndex(i, Alloc, user);
}

static __forceinline void Scr_EndLoadAnimTrees_Inline()
{
    iassert(scrAnimPub.animtrees);
    ClearObject(scrAnimPub.animtrees);
    if (scrVarDebugPub)
        --scrVarDebugPub->extRefCount[scrAnimPub.animtrees];
    RemoveRefToObject(scrAnimPub.animtrees);
    scrAnimPub.animtrees = 0;
    if (scrAnimPub.animtree_node)
        RemoveRefToObject(scrAnimPub.animtree_node);
    SL_ShutdownSystem(2);
    if (scrVarPub.programBuffer && !scrVarPub.endScriptBuffer)
        scrVarPub.endScriptBuffer = TempMalloc(0);
    scrAnimPub.animtree_loading = 0;
    SCR_SET_VAR_USAGE_POS(0);
}

void __cdecl Scr_EndLoadAnimTrees()
{
    Scr_EndLoadAnimTrees_Inline();
}

void __cdecl Scr_FreeScripts(uint8_t sys)
{
    if (sys != 1)
        MyAssertHandler(".\\script\\scr_main.cpp", 498, 0, "%s", "sys == SCR_SYS_GAME");
    Hunk_CheckTempMemoryClear();
    if (scrCompilePub.script_loading)
    {
        scrCompilePub.script_loading = 0;
        Scr_EndLoadScripts_Inline();
    }
    if (scrAnimPub.animtree_loading)
    {
        scrAnimPub.animtree_loading = 0;
        Scr_EndLoadAnimTrees_Inline();
    }

    SL_ShutdownSystem(1);
    Scr_ShutdownOpcodeLookup();
    Hunk_UserReset(scrVarPub.programHunkUser);
    scrVarPub.programBuffer = 0;
    scrCompilePub.programLen = 0;
    scrVarPub.endScriptBuffer = 0;
    scrVarPub.checksum = 0;
}

void __cdecl Scr_BeginLoadScripts()
{
    LargeLocalReset();
    MT_Reset();
    SCR_SET_VAR_USAGE_POS("<script compile variable>");
    if (scrCompilePub.script_loading)
        MyAssertHandler(".\\script\\scr_main.cpp", 156, 0, "%s", "!scrCompilePub.script_loading");
    scrCompilePub.script_loading = 1;

    Scr_InitOpcodeLookup();
    if (scrCompilePub.loadedscripts)
        MyAssertHandler(".\\script\\scr_main.cpp", 164, 0, "%s", "!scrCompilePub.loadedscripts");
    scrCompilePub.loadedscripts = Scr_AllocArray();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrCompilePub.loadedscripts];
    if (scrCompilePub.scripts)
        MyAssertHandler(".\\script\\scr_main.cpp", 184, 0, "%s", "!scrCompilePub.scripts");
    scrCompilePub.scripts = Scr_AllocArray();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrCompilePub.scripts];

    iassert(!scrCompilePub.scriptsCount);
    scrCompilePub.scriptsCount = Scr_AllocArray();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrCompilePub.scriptsCount];

    if (scrCompilePub.builtinFunc)
        MyAssertHandler(".\\script\\scr_main.cpp", 191, 0, "%s", "!scrCompilePub.builtinFunc");
    scrCompilePub.builtinFunc = Scr_AllocArray();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrCompilePub.builtinFunc];
    if (scrCompilePub.builtinMeth)
        MyAssertHandler(".\\script\\scr_main.cpp", 198, 0, "%s", "!scrCompilePub.builtinMeth");
    scrCompilePub.builtinMeth = Scr_AllocArray();
    if (scrVarDebugPub)
        ++scrVarDebugPub->extRefCount[scrCompilePub.builtinMeth];
    TempMemoryReset(scrVarPub.programHunkUser);
    scrVarPub.programBuffer = TempMalloc(0);
    if (((uintptr_t)scrVarPub.programBuffer & 0x1F) != 0)
        MyAssertHandler(
            ".\\script\\scr_main.cpp",
            209,
            0,
            "%s\n\t((int)scrVarPub.programBuffer) = %i",
            "(!((int)scrVarPub.programBuffer & 31))",
            scrVarPub.programBuffer);
    scrCompilePub.programLen = 0;
    scrVarPub.endScriptBuffer = 0;
    SL_BeginLoadScripts();
    scrVarPub.fieldBuffer = 0;
    scrCompilePub.value_count = 0;
    Scr_ClearErrorMessage();
    scrCompilePub.func_table_size = 0;
    scrAnimPub.animTreeNames = 0;
    Scr_SetLoadedImpureScript(0);
    Scr_BeginLoadAnimTrees_Inline(1);
}
