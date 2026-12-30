#pragma once

#include "scr_parsetree.h"

#define MAX_PRECACHE_ENTRIES 1024

enum : __int32
{
    SOURCE_TYPE_NONE = 0,
    SOURCE_TYPE_BREAKPOINT = 0x1,
    SOURCE_TYPE_CALL = 0x2,
    SOURCE_TYPE_CALL_POINTER = 0x4,
    SOURCE_TYPE_THREAD_START = 0x8,
    SOURCE_TYPE_BUILTIN_CALL = 0x10,
    SOURCE_TYPE_NOTIFY = 0x20,
    SOURCE_TYPE_GETFUNCTION = 0x40,
    SOURCE_TYPE_WAIT = 0x80,
};
enum : __int32
{
    SCR_DEV_NO = 0x0,
    SCR_DEV_YES = 0x1,
    SCR_DEV_IGNORE = 0x2,
    SCR_DEV_EVALUATE = 0x3,
};

enum : __int32
{
    SCR_ABORT_NONE = 0x0,
    SCR_ABORT_CONTINUE = 0x1,
    SCR_ABORT_BREAK = 0x2,
    SCR_ABORT_RETURN = 0x3,
    SCR_ABORT_MAX = 0x3,
};

enum scr_builtin_type_t
{
    BUILTIN_ANY = 0x0,
    BUILTIN_DEVELOPER_ONLY = 0x1,
};

struct CaseStatementInfo
{
    uint32_t name;
    const char *codePos;
    uint32_t sourcePos;
    CaseStatementInfo *next;
};

struct BreakStatementInfo
{
    char *codePos;
    const char *nextCodePos;
    BreakStatementInfo *next;
};

struct ContinueStatementInfo
{
    char *codePos;
    const char *nextCodePos;
    ContinueStatementInfo *next;
};

struct VariableCompileValue
{
    VariableValue value;
    sval_u sourcePos;
};

#define VALUE_STACK_SIZE 32

struct scrCompileGlob_t
{
    uint8_t *codePos;
    uint8_t *prevOpcodePos;
    uint32_t fileId;
    uint32_t threadId;
    int cumulOffset;
    int prevCumulOffset;
    int maxOffset;
    int maxCallOffset;
    bool bConstRefCount;
    bool in_developer_thread;

    uint32_t developer_thread_sourcePos;
    bool firstThread[2];

    CaseStatementInfo *currentCaseStatement;
    bool bCanBreak;

    BreakStatementInfo *currentBreakStatement;
    bool bCanContinue;

    ContinueStatementInfo *currentContinueStatement;
    scr_block_s **breakChildBlocks;
    int *breakChildCount;
    scr_block_s *breakBlock;
    scr_block_s **continueChildBlocks;
    int *continueChildCount;
    bool forceNotCreate;

    struct PrecacheEntry *precachescriptList;
    VariableCompileValue value_start[VALUE_STACK_SIZE];
};

#define SCR_FUNC_TABLE_SIZE 1024

struct scrCompilePub_t
{
    int value_count;
    int far_function_count;
    uint32_t loadedscripts;
    uint32_t scripts;

    uint32_t scriptsCount;

    uint32_t builtinFunc;
    uint32_t builtinMeth;
    uint16_t canonicalStrings[65536];
    const char *in_ptr;
    bool parseBufStarted;
    const char *parseBuf;
    uint16_t canonicalOrigin;
    bool script_loading;
    bool allowedBreakpoint;
    int developer_statement;
    unsigned char *opcodePos;
    uint32_t programLen;
    int func_table_size;
    uintptr_t func_table[SCR_FUNC_TABLE_SIZE];
};

void __cdecl Scr_CompileStatement(sval_u parseData);
void __cdecl ScriptCompile(
    sval_u val,
    uint32_t fileId,
    uint32_t fileCountId,
    uint32_t scriptId,
    struct PrecacheEntry *entries,
    int entriesCount);

extern scrCompilePub_t scrCompilePub;
extern scrCompileGlob_t scrCompileGlob;

uint32_t __cdecl Scr_GetBuiltin(sval_u func_name);
