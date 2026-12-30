#pragma once
#include "scr_stringlist.h"
#include <cstdint>

struct OpcodeLookup
{
    const char *codePos;
    uint32_t sourcePosIndex;
    uint32_t sourcePosCount;
    int profileTime;
    int profileBuiltInTime;
    int profileUsage;
};

struct Scr_SourcePos_t
{
    uint32_t bufferIndex;
    int lineNum;
    uint32_t sourcePos;
};
static_assert(sizeof(Scr_SourcePos_t) == 0xC);

struct SourceBufferInfo
{
    const char *codePos;
    char *buf;
    const char *sourceBuf;
    int len;
    int sortedIndex;
    bool archive;

    int time;
    int avgTime;
    int maxTime;
    float totalTime;
    float totalBuiltIn;
};

struct SourceLookup
{
    uint32_t sourcePos;
    int type;
};
static_assert(sizeof(SourceLookup) == 8);

struct SaveSourceBufferInfo
{
    char *sourceBuf;
    int len;
};

struct scrParserGlob_t
{
    OpcodeLookup *opcodeLookup;
    uint32_t opcodeLookupMaxLen;
    uint32_t opcodeLookupLen;
    SourceLookup *sourcePosLookup;
    uint32_t sourcePosLookupMaxLen;
    uint32_t sourcePosLookupLen;
    uint32_t sourceBufferLookupMaxLen;
    const uint8_t *currentCodePos;
    uint32_t currentSourcePosCount;
    SaveSourceBufferInfo *saveSourceBufferLookup;
    uint32_t saveSourceBufferLookupLen;
    int delayedSourceIndex;
    int threadStartSourceIndex;
};

struct scrParserPub_t
{
    SourceBufferInfo *sourceBufferLookup;
    uint32_t sourceBufferLookupLen;
    const char *scriptfilename;
    const char *sourceBuf;
};

void __cdecl Scr_InitOpcodeLookup();
void __cdecl Scr_ShutdownOpcodeLookup();
void __cdecl AddOpcodePos(uint32_t sourcePos, int type);
void __cdecl RemoveOpcodePos();
void __cdecl AddThreadStartOpcodePos(uint32_t sourcePos);
const char *__cdecl Scr_GetOpcodePosOfType(
    uint32_t bufferIndex,
    uint32_t startSourcePos,
    uint32_t endSourcePos,
    int type,
    uint32_t *sourcePos);
uint32_t __cdecl Scr_GetClosestSourcePosOfType(uint32_t bufferIndex, uint32_t sourcePos, int type);
uint32_t __cdecl Scr_GetPrevSourcePos(const char *codePos, uint32_t index);

uint32_t __cdecl Scr_GetLineNum(uint32_t bufferIndex, uint32_t sourcePos);
int __cdecl Scr_GetSourcePosOfType(const char *codePos, int type, Scr_SourcePos_t *pos);
void __cdecl Scr_AddSourceBufferInternal(
    const char *extFilename,
    const char *codePos,
    char *sourceBuf,
    int len,
    bool doEolFixup,
    bool archive);

char *__cdecl Scr_AddSourceBuffer(const char *filename, char *extFilename, const char *codePos, bool archive);
uint32_t __cdecl Scr_GetSourcePos(
    uint32_t bufferIndex,
    uint32_t sourcePos,
    char *outBuf,
    uint32_t outBufLen);
uint32_t __cdecl Scr_GetSourceBuffer(const char *codePos);
void __cdecl Scr_PrintPrevCodePos(int channel, char *codePos, uint32_t index);
const char *__cdecl Scr_PrevCodePosFileName(char *codePos);
const char *__cdecl Scr_PrevCodePosFunctionName(char *codePos);
bool __cdecl Scr_PrevCodePosFileNameMatches(char *codePos, const char *fileName);
void __cdecl Scr_PrintPrevCodePosSpreadSheet(int channel, char *codePos, bool summary, bool functionSummary);
void __cdecl Scr_PrintFunctionPosSpreadSheet(
    int channel,
    const char *filename,
    const char *buf,
    uint32_t sourcePos);
void __cdecl Scr_GetCodePos(const char *codePos, uint32_t index, char *outBuf, uint32_t outBufLen);
void __cdecl Scr_GetFileAndLine(const char *codePos, char **filename, int *linenum);
void __cdecl Scr_AddProfileTime(const char *codePos, int time, int builtInTime);
void CompileError(uint32_t sourcePos, const char *msg, ...);
void CompileError2(char *codePos, const char *msg, ...);
void __cdecl RuntimeError(char *codePos, uint32_t index, const char *msg, const char *dialogMessage);

extern scrParserGlob_t scrParserGlob;
extern scrParserPub_t scrParserPub;
extern char g_EndPos;
extern bool g_loadedImpureScript;

bool __cdecl Scr_LoadedImpureScript();
void __cdecl Scr_SetLoadedImpureScript(bool loadedImpureScript);
