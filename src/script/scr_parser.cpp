#include <universal/q_shared.h>
#include "scr_host.h"
#include "scr_parser.h"
#include <universal/assertive.h>
#include "scr_main.h"
#include <universal/com_memory.h>
#include <universal/com_files.h>
#include <qcommon/qcommon.h>
#include <qcommon/threads.h>
#include "scr_vm.h"
#include "scr_compiler.h"

#include <algorithm>
#include "scr_parsetree.h"

#include <string>
#include <unordered_map>
#include "scr_stringlist.h"
#include "scr_animtree.h"
#include "scr_yacc.h"

static char *__cdecl Scr_ReadFile_FastFile(const char *filename, const char *extFilename, const char *codePos, bool archive);

static char *__cdecl Scr_ReadFile(const char *filename, char *extFilename, const char *codePos, bool archive);

static void __cdecl Scr_PrintSourcePosSummary(int channel, const char *filename);

static void __cdecl Scr_PrintSourcePosSpreadSheet(int channel, const char *filename, const char *buf, uint32_t sourcePos);

static void __cdecl Scr_PrintSourcePos(int channel, const char *filename, const char *buf, uint32_t sourcePos);

static scrStringDebugGlob_t *Scr_IgnoreLeaks();

static void __cdecl Scr_GetTextSourcePos(const char *buf, char *codePos, char *line);

static OpcodeLookup *__cdecl Scr_GetSourcePosOpcodeLookup(const char *codePos);

static OpcodeLookup *__cdecl Scr_GetPrevSourcePosOpcodeLookup(const char *codePos);

static SourceBufferInfo *__cdecl Scr_GetNewSourceBuffer();

static uint32_t __cdecl Scr_GetLineNumInternal(const char *buf, uint32_t sourcePos, const char **startLine, int *col);

static uint32_t __cdecl Scr_GetLineInfo(const char *buf, uint32_t sourcePos, int *col, char *line);

static uint32_t __cdecl Scr_GetFunctionInfo(const char *buf, uint32_t sourcePos, char *line);

static void __cdecl Scr_CopyFormattedLine(char *line, const char *rawLine);

static void __cdecl RuntimeErrorInternal(int channel, char *codePos, uint32_t index, const char *msg);

scrParserGlob_t scrParserGlob;
scrParserPub_t scrParserPub;

char g_EndPos;
bool g_loadedImpureScript;

void __cdecl Scr_InitOpcodeLookup()
{
    iassert(!scrParserGlob.opcodeLookup);
    iassert(!scrParserGlob.sourcePosLookup);
    iassert(!scrParserPub.sourceBufferLookup);

    if (Scr_IsDeveloper())
    {
        scrParserGlob.delayedSourceIndex = -1;
        scrParserGlob.opcodeLookupMaxLen = 0x40000;
        scrParserGlob.opcodeLookupLen = 0;
        scrParserGlob.opcodeLookup = (OpcodeLookup *)Hunk_AllocDebugMem(sizeof(OpcodeLookup) * 0x40000, "Scr_InitOpcodeLookup");
        memset(scrParserGlob.opcodeLookup, 0, sizeof(OpcodeLookup) * scrParserGlob.opcodeLookupMaxLen);
        scrParserGlob.sourcePosLookupMaxLen = 0x40000;
        scrParserGlob.sourcePosLookupLen = 0;
        scrParserGlob.sourcePosLookup = (SourceLookup *)Hunk_AllocDebugMem(sizeof(SourceLookup) * 0x40000, "Scr_InitOpcodeLookup");
        scrParserGlob.currentCodePos = 0;
        scrParserGlob.currentSourcePosCount = 0;
        scrParserGlob.sourceBufferLookupMaxLen = 256;
        scrParserPub.sourceBufferLookupLen = 0;
        scrParserPub.sourceBufferLookup = (SourceBufferInfo *)Hunk_AllocDebugMem(sizeof(SourceBufferInfo) * 256, "Scr_InitOpcodeLookup");
    }
}

void __cdecl Scr_ShutdownOpcodeLookup()
{
    uint32_t i;
    uint32_t ia;

    if (scrParserGlob.opcodeLookup)
    {
        Hunk_FreeDebugMem(scrParserGlob.opcodeLookup);
        scrParserGlob.opcodeLookup = 0;
    }
    if (scrParserGlob.sourcePosLookup)
    {
        Hunk_FreeDebugMem(scrParserGlob.sourcePosLookup);
        scrParserGlob.sourcePosLookup = 0;
    }
    if (scrParserPub.sourceBufferLookup)
    {
        for (i = 0; i < scrParserPub.sourceBufferLookupLen; ++i)
            Hunk_FreeDebugMem(scrParserPub.sourceBufferLookup[i].buf);
        Hunk_FreeDebugMem(scrParserPub.sourceBufferLookup);
        scrParserPub.sourceBufferLookup = 0;
    }
    if (scrParserGlob.saveSourceBufferLookup)
    {
        for (ia = 0; ia < scrParserGlob.saveSourceBufferLookupLen; ++ia)
        {
            if (scrParserGlob.saveSourceBufferLookup[ia].sourceBuf)
                Hunk_FreeDebugMem(scrParserGlob.saveSourceBufferLookup[ia].sourceBuf);
        }
        Hunk_FreeDebugMem(scrParserGlob.saveSourceBufferLookup);
        scrParserGlob.saveSourceBufferLookup = 0;
    }
}

void __cdecl AddOpcodePos(uint32_t sourcePos, int type)
{
    uint32_t sourcePosLookupIndex;
    OpcodeLookup *opcodeLookup;
    SourceLookup *sourcePosLookup;
    SourceLookup *newSourcePosLookup;
    OpcodeLookup *newOpcodeLookup;

    if (Scr_IsDeveloper())
    {
        if (scrCompilePub.developer_statement == 2)
        {
            iassert(!scrVarPub.developer_script);
        }
        else if (scrCompilePub.developer_statement != 3)
        {
            if (!scrCompilePub.allowedBreakpoint)
                type &= ~1u;

            iassert(scrParserGlob.opcodeLookup);
            iassert(scrParserGlob.opcodeLookupMaxLen);
            iassert(scrParserGlob.sourcePosLookup);
            iassert(scrCompilePub.opcodePos);

            if (scrParserGlob.opcodeLookupLen >= scrParserGlob.opcodeLookupMaxLen)
            {
                scrParserGlob.opcodeLookupMaxLen *= 2;

                iassert(scrParserGlob.opcodeLookupLen < scrParserGlob.opcodeLookupMaxLen);

                newOpcodeLookup = (OpcodeLookup *)Hunk_AllocDebugMem(sizeof(OpcodeLookup) * scrParserGlob.opcodeLookupMaxLen);
                memcpy(newOpcodeLookup, scrParserGlob.opcodeLookup, sizeof(OpcodeLookup) * scrParserGlob.opcodeLookupLen);
                Hunk_FreeDebugMem();
                scrParserGlob.opcodeLookup = newOpcodeLookup;
            }

            if (scrParserGlob.sourcePosLookupLen >= scrParserGlob.sourcePosLookupMaxLen)
            {
                scrParserGlob.sourcePosLookupMaxLen *= 2;

                iassert(scrParserGlob.sourcePosLookupLen < scrParserGlob.sourcePosLookupMaxLen);

                newSourcePosLookup = (SourceLookup *)Hunk_AllocDebugMem(sizeof(SourceLookup) * scrParserGlob.sourcePosLookupMaxLen);
                memcpy(newSourcePosLookup, scrParserGlob.sourcePosLookup, sizeof(SourceLookup) * scrParserGlob.sourcePosLookupLen);
                Hunk_FreeDebugMem();
                scrParserGlob.sourcePosLookup = (SourceLookup *)newSourcePosLookup;
            }
            if (scrParserGlob.currentCodePos == scrCompilePub.opcodePos)
            {
                iassert(scrParserGlob.currentSourcePosCount);

                opcodeLookup = &scrParserGlob.opcodeLookup[--scrParserGlob.opcodeLookupLen];

                iassert(opcodeLookup->sourcePosIndex + scrParserGlob.currentSourcePosCount == scrParserGlob.sourcePosLookupLen);
                iassert(opcodeLookup->codePos == (char *)scrParserGlob.currentCodePos);
            }
            else
            {
                scrParserGlob.currentSourcePosCount = 0;
                scrParserGlob.currentCodePos = scrCompilePub.opcodePos;
                opcodeLookup = &scrParserGlob.opcodeLookup[scrParserGlob.opcodeLookupLen];
                opcodeLookup->sourcePosIndex = scrParserGlob.sourcePosLookupLen;
                opcodeLookup->codePos = (const char *)scrParserGlob.currentCodePos;
            }
            sourcePosLookupIndex = scrParserGlob.currentSourcePosCount + opcodeLookup->sourcePosIndex;
            sourcePosLookup = &scrParserGlob.sourcePosLookup[sourcePosLookupIndex];
            sourcePosLookup->sourcePos = sourcePos;
            if (sourcePos == -1)
            {
                iassert(scrParserGlob.delayedSourceIndex == -1);
                iassert(type & SOURCE_TYPE_BREAKPOINT);
                scrParserGlob.delayedSourceIndex = sourcePosLookupIndex;
            }
            else if (sourcePos == -2)
            {
                scrParserGlob.threadStartSourceIndex = sourcePosLookupIndex;
            }
            else if (scrParserGlob.delayedSourceIndex >= 0 && (type & 1) != 0)
            {
                scrParserGlob.sourcePosLookup[scrParserGlob.delayedSourceIndex].sourcePos = sourcePos;
                scrParserGlob.delayedSourceIndex = -1;
            }
            sourcePosLookup->type |= type;
            opcodeLookup->sourcePosCount = ++scrParserGlob.currentSourcePosCount;
            ++scrParserGlob.opcodeLookupLen;
            ++scrParserGlob.sourcePosLookupLen;
        }
    }
}

void __cdecl RemoveOpcodePos()
{
    OpcodeLookup *opcodeLookup;

    if (Scr_IsDeveloper())
    {
        if (scrCompilePub.developer_statement == 2)
        {
            iassert(!scrVarPub.developer_script);
        }
        else
        {
            iassert(scrParserGlob.opcodeLookup);
            iassert(scrParserGlob.opcodeLookupMaxLen);
            iassert(scrParserGlob.sourcePosLookup);
            iassert(scrCompilePub.opcodePos);
            iassert(scrParserGlob.sourcePosLookupLen);

            --scrParserGlob.sourcePosLookupLen;

            iassert(scrParserGlob.opcodeLookupLen);
            --scrParserGlob.opcodeLookupLen;

            iassert(scrParserGlob.currentSourcePosCount);
            --scrParserGlob.currentSourcePosCount;

            opcodeLookup = &scrParserGlob.opcodeLookup[scrParserGlob.opcodeLookupLen];
            iassert(scrParserGlob.currentCodePos == scrCompilePub.opcodePos);
            iassert(opcodeLookup->sourcePosIndex + scrParserGlob.currentSourcePosCount == scrParserGlob.sourcePosLookupLen);
            iassert(opcodeLookup->codePos == (char *)scrParserGlob.currentCodePos);

            if (!scrParserGlob.currentSourcePosCount)
                scrParserGlob.currentCodePos = 0;

            opcodeLookup->sourcePosCount = scrParserGlob.currentSourcePosCount;
        }
    }
}

void __cdecl AddThreadStartOpcodePos(uint32_t sourcePos)
{
    SourceLookup *sourcePosLookup;

    if (Scr_IsDeveloper())
    {
        if (scrCompilePub.developer_statement == 2)
        {
            iassert(!scrVarPub.developer_script);
        }
        else
        {
            iassert(scrParserGlob.threadStartSourceIndex >= 0);
            sourcePosLookup = &scrParserGlob.sourcePosLookup[scrParserGlob.threadStartSourceIndex];
            sourcePosLookup->sourcePos = sourcePos;
            iassert(!sourcePosLookup->type);
            sourcePosLookup->type = SOURCE_TYPE_THREAD_START;
            scrParserGlob.threadStartSourceIndex = -1;
        }
    }
}

const char *__cdecl Scr_GetOpcodePosOfType(
    uint32_t bufferIndex,
    uint32_t startSourcePos,
    uint32_t endSourcePos,
    int type,
    uint32_t *sourcePos)
{
    const char *codePos;
    SourceBufferInfo *v7;
    uint32_t j;
    signed int sourcePosCount;
    uint32_t firstSourcePos;
    int k;
    SourceLookup *sourcePosLookup;
    SourceBufferInfo *sourceBufData;
    const char *startBufferCodePos;
    const char *firstOpcodePos;
    const char *opcodePos;

    sourceBufData = &scrParserPub.sourceBufferLookup[bufferIndex];
    if (bufferIndex + 1 >= scrParserPub.sourceBufferLookupLen)
        v7 = 0;
    else
        v7 = &scrParserPub.sourceBufferLookup[bufferIndex + 1];
    startBufferCodePos = sourceBufData->codePos;
    if (sourceBufData->codePos)
    {
        firstOpcodePos = 0;
        firstSourcePos = 0;
        if (v7)
            codePos = v7->codePos;
        else
            codePos = 0;
        for (j = 0; j < scrParserGlob.opcodeLookupLen; ++j)
        {
            sourcePosCount = scrParserGlob.opcodeLookup[j].sourcePosCount;
            for (k = 0; k < sourcePosCount; ++k)
            {
                opcodePos = scrParserGlob.opcodeLookup[j].codePos;
                if (opcodePos >= startBufferCodePos)
                {
                    if (opcodePos <= codePos - 1)
                    {
                        sourcePosLookup = &scrParserGlob.sourcePosLookup[k + scrParserGlob.opcodeLookup[j].sourcePosIndex];
                        if ((type & sourcePosLookup->type) == type
                            && sourcePosLookup->sourcePos >= startSourcePos
                            && sourcePosLookup->sourcePos < endSourcePos
                            && (!firstOpcodePos || scrParserGlob.opcodeLookup[j].codePos < firstOpcodePos))
                        {
                            firstOpcodePos = scrParserGlob.opcodeLookup[j].codePos;
                            firstSourcePos = sourcePosLookup->sourcePos;
                        }
                    }
                    else if (!v7)
                    {
                        MyAssertHandler(".\\script\\scr_parser.cpp", 347, 0, "%s", "nextSourceBufData");
                    }
                }
            }
        }
        *sourcePos = firstSourcePos;
        return firstOpcodePos;
    }
    else
    {
        *sourcePos = 0;
        return 0;
    }
}

uint32_t __cdecl Scr_GetClosestSourcePosOfType(uint32_t bufferIndex, uint32_t sourcePos, int type)
{
    const char *codePos;
    SourceBufferInfo *v5;
    uint32_t j;
    signed int sourcePosCount;
    int k;
    SourceLookup *sourcePosLookup;
    SourceBufferInfo *sourceBufData;
    const char *startBufferCodePos;
    uint32_t bestSourcePos;
    const char *opcodePos;

    bestSourcePos = 0;
    sourceBufData = &scrParserPub.sourceBufferLookup[bufferIndex];
    if (bufferIndex + 1 >= scrParserPub.sourceBufferLookupLen)
        v5 = 0;
    else
        v5 = &scrParserPub.sourceBufferLookup[bufferIndex + 1];
    startBufferCodePos = sourceBufData->codePos;
    if (!sourceBufData->codePos)
        return 0;
    if (v5)
        codePos = v5->codePos;
    else
        codePos = 0;
    for (j = 0; j < scrParserGlob.opcodeLookupLen; ++j)
    {
        sourcePosCount = scrParserGlob.opcodeLookup[j].sourcePosCount;
        for (k = 0; k < sourcePosCount; ++k)
        {
            opcodePos = scrParserGlob.opcodeLookup[j].codePos;
            if (opcodePos >= startBufferCodePos)
            {
                if (opcodePos <= codePos - 1)
                {
                    sourcePosLookup = &scrParserGlob.sourcePosLookup[k + scrParserGlob.opcodeLookup[j].sourcePosIndex];
                    if ((type & sourcePosLookup->type) == type
                        && sourcePosLookup->sourcePos >= bestSourcePos
                        && sourcePosLookup->sourcePos <= sourcePos)
                    {
                        bestSourcePos = sourcePosLookup->sourcePos;
                    }
                }
                else if (!v5)
                {
                    MyAssertHandler(".\\script\\scr_parser.cpp", 407, 0, "%s", "nextSourceBufData");
                }
            }
        }
    }
    return bestSourcePos;
}

uint32_t __cdecl Scr_GetPrevSourcePos(const char *codePos, uint32_t index)
{
    return scrParserGlob.sourcePosLookup[index + Scr_GetPrevSourcePosOpcodeLookup(codePos)->sourcePosIndex].sourcePos;
}

static OpcodeLookup *__cdecl Scr_GetPrevSourcePosOpcodeLookup(const char *codePos)
{
    uint32_t low;
    uint32_t middle;
    uint32_t high;

    iassert(Scr_IsInOpcodeMemory(codePos));
    iassert(scrParserGlob.opcodeLookup);

    low = 0;
    high = scrParserGlob.opcodeLookupLen - 1;

    while (low <= high)
    {
        middle = (high + low) / 2;

        if (codePos < scrParserGlob.opcodeLookup[middle].codePos)
        {
            high = middle - 1;
        }
        else
        {
            low = middle + 1;

            if (middle + 1 == scrParserGlob.opcodeLookupLen || codePos < scrParserGlob.opcodeLookup[low].codePos)
                return &scrParserGlob.opcodeLookup[middle];
        }
    }
    if (!alwaysfails)
        MyAssertHandler(".\\script\\scr_parser.cpp", 450, 0, "unreachable");
    return 0;
}

uint32_t __cdecl Scr_GetLineNum(uint32_t bufferIndex, uint32_t sourcePos)
{
    const char *startLine;
    int col;

    iassert(scrVarDev.developer);

    return Scr_GetLineNumInternal(scrParserPub.sourceBufferLookup[bufferIndex].sourceBuf, sourcePos, &startLine, &col);
}

static uint32_t __cdecl Scr_GetLineNumInternal(const char *buf, uint32_t sourcePos, const char **startLine, int *col)
{
    uint32_t lineNum;

    iassert(buf);

    *startLine = buf;
    lineNum = 0;
    while (sourcePos)
    {
        if (!*buf)
        {
            *startLine = buf + 1;
            ++lineNum;
        }
        ++buf;
        --sourcePos;
    }
    *col = buf - *startLine;
    return lineNum;
}

static uint32_t __cdecl Scr_GetFunctionLineNumInternal(const char *buf, uint32_t sourcePos, const char **startLine)
{
    uint32_t lineNum;
    uint32_t functionLine;
    const char *functionStartLine;

    iassert(buf);

    *startLine = buf;
    lineNum = 0;
    functionLine = 0;
    functionStartLine = buf;
    while (sourcePos)
    {
        if (!*buf)
        {
            if (buf[1] == 123)
            {
                functionLine = lineNum;
                functionStartLine = *startLine;
            }
            *startLine = buf + 1;
            ++lineNum;
        }
        ++buf;
        --sourcePos;
    }
    *startLine = functionStartLine;
    return functionLine;
}

int __cdecl Scr_GetSourcePosOfType(const char *codePos, int type, Scr_SourcePos_t *pos)
{
    OpcodeLookup *SourcePosOpcodeLookup;
    uint32_t index;

    if (type)
        SourcePosOpcodeLookup = Scr_GetSourcePosOpcodeLookup(codePos);
    else
        SourcePosOpcodeLookup = Scr_GetPrevSourcePosOpcodeLookup(codePos);
    if (SourcePosOpcodeLookup)
    {
        for (index = 0; index < SourcePosOpcodeLookup->sourcePosCount; ++index)
        {
            if ((type & scrParserGlob.sourcePosLookup[index + SourcePosOpcodeLookup->sourcePosIndex].type) == type)
            {
                pos->sourcePos = scrParserGlob.sourcePosLookup[index + SourcePosOpcodeLookup->sourcePosIndex].sourcePos;
                pos->bufferIndex = Scr_GetSourceBuffer(codePos);
                pos->lineNum = Scr_GetLineNum(pos->bufferIndex, pos->sourcePos);
                return 1;
            }
        }
    }
    pos->sourcePos = 0;
    pos->bufferIndex = 0;
    pos->lineNum = 0;
    return 0;
}

static OpcodeLookup *__cdecl Scr_GetSourcePosOpcodeLookup(const char *codePos)
{
    int low;
    int middle;
    int high;

    iassert(Scr_IsInOpcodeMemory(codePos));
    iassert(scrParserGlob.opcodeLookup);

    low = 0;
    high = scrParserGlob.opcodeLookupLen - 1;
    while (low <= high)
    {
        middle = (high + low) / 2;
        if (codePos < scrParserGlob.opcodeLookup[middle].codePos)
        {
            high = middle - 1;
        }
        else
        {
            if (codePos == scrParserGlob.opcodeLookup[middle].codePos)
                return &scrParserGlob.opcodeLookup[middle];
            low = middle + 1;
        }
    }
    return 0;
}

void __cdecl Scr_AddSourceBufferInternal(
    const char *extFilename,
    const char *codePos,
    char *sourceBuf,
    int len,
    bool doEolFixup,
    bool archive)
{
    SourceBufferInfo *newBuffer;
    const char *source;
    char *buf;
    char c;
    char count;
    int i;
    int j;
    char *tmp;
    size_t size;
    char *dest;

    if (scrParserPub.sourceBufferLookup)
    {
        size = strlen(extFilename) + 1;
        dest = (char *)Hunk_AllocDebugMem(size + len + 2);
        strcpy(dest, extFilename);

        if (sourceBuf)
            source = &dest[size];
        else
            source = 0;

        buf = sourceBuf;
        tmp = (char *)source;

        if (doEolFixup)
        {
            for (i = 0; i <= len; ++i)
            {
                c = *buf++;

                if (c == 10 || c == 13 && *buf != 10)
                    *tmp = 0;
                else
                    *tmp = c;

                ++tmp;
            }
        }
        else
        {
            for (j = 0; j <= len; ++j)
            {
                count = *buf++;
                *tmp++ = count;
            }
        }

        newBuffer = Scr_GetNewSourceBuffer();
        newBuffer->codePos = codePos;
        newBuffer->buf = dest;
        newBuffer->sourceBuf = source;
        newBuffer->len = len;
        newBuffer->sortedIndex = -1;
        newBuffer->archive = archive;

        if (source)
            scrParserPub.sourceBuf = source;
    }
    else
    {
        scrParserPub.sourceBuf = 0;
    }
}

static SourceBufferInfo *__cdecl Scr_GetNewSourceBuffer()
{
    char *newSourceBufferInfo;

    iassert(scrParserPub.sourceBufferLookup);
    iassert(scrParserGlob.sourceBufferLookupMaxLen);

    if (scrParserPub.sourceBufferLookupLen >= scrParserGlob.sourceBufferLookupMaxLen)
    {
        scrParserGlob.sourceBufferLookupMaxLen *= 2;

        iassert(scrParserPub.sourceBufferLookupLen < scrParserGlob.sourceBufferLookupMaxLen);

        newSourceBufferInfo = (char *)Hunk_AllocDebugMem(sizeof(SourceBufferInfo) * scrParserGlob.sourceBufferLookupMaxLen);
        Com_Memcpy(newSourceBufferInfo, (char *)scrParserPub.sourceBufferLookup, sizeof(SourceBufferInfo) * scrParserPub.sourceBufferLookupLen);
        Hunk_FreeDebugMem();
        scrParserPub.sourceBufferLookup = (SourceBufferInfo *)newSourceBufferInfo;
    }
    return &scrParserPub.sourceBufferLookup[scrParserPub.sourceBufferLookupLen++];
}

char *__cdecl Scr_AddSourceBuffer(const char *filename, char *extFilename, const char *codePos, bool archive)
{
    char v5;
    const char *source;
    char c;
    SaveSourceBufferInfo *saveSourceBuffer;
    int len;
    char *dest;
    int i;
    char *sourceBuf;

    if (!archive || !scrParserGlob.saveSourceBufferLookup)
        return Scr_ReadFile(filename, extFilename, codePos, archive);

    iassert(scrParserGlob.saveSourceBufferLookupLen > 0);

    saveSourceBuffer = &scrParserGlob.saveSourceBufferLookup[--scrParserGlob.saveSourceBufferLookupLen];
    len = saveSourceBuffer->len;
    iassert(len >= -1);
    if (len >= 0)
    {
        sourceBuf = (char *)Hunk_AllocateTempMemoryHigh(len + 1, "Scr_AddSourceBuffer1");
        source = saveSourceBuffer->sourceBuf;
        dest = sourceBuf;
        for (i = 0; i < len; ++i)
        {
            c = *source++;
            if (c)
                v5 = c;
            else
                v5 = 10;
            *dest++ = v5;
        }
        *dest = 0;
        if (saveSourceBuffer->sourceBuf)
            Hunk_FreeDebugMem();
        Scr_AddSourceBufferInternal(extFilename, codePos, sourceBuf, len, 1, archive);
    }
    else
    {
        sourceBuf = 0;
        Scr_AddSourceBufferInternal(extFilename, codePos, 0, len, 1, archive);
    }
    return sourceBuf;
}

static char *__cdecl Scr_ReadFile(const char *filename, char *extFilename, const char *codePos, bool archive)
{
    return Scr_ReadFile_FastFile(filename, extFilename, codePos, archive);
}

#define SCR_READFILE_FASTFILE_LINKAGE static __declspec(noinline)

// jb_mp_s: 0x1022DC00. Scripts only come from the fastfiles.
SCR_READFILE_FASTFILE_LINKAGE char *__cdecl Scr_ReadFile_FastFile(const char *filename, const char *extFilename, const char *codePos, bool archive)
{
    const char *text = scr_host.readRawFile(extFilename);
    if (!text)
    {
        Scr_AddSourceBufferInternal(extFilename, codePos, 0, -1, 1, archive);
        return 0;
    }
    const size_t size = strlen(text) + 1;
    char *sourceBuf = (char *)Hunk_AllocateTempMemoryHigh((int)size, "Scr_ReadFile");
    memcpy(sourceBuf, text, size);
    Scr_AddSourceBufferInternal(extFilename, codePos, sourceBuf, (int)size - 1, 1, archive);
    return sourceBuf;
}

uint32_t __cdecl Scr_GetSourcePos(
    uint32_t bufferIndex,
    uint32_t sourcePos,
    char *outBuf,
    uint32_t outBufLen)
{
    uint32_t lineNum;
    char line[1024];
    int col;

    iassert(scrVarDev.developer);

    lineNum = Scr_GetLineInfo(scrParserPub.sourceBufferLookup[bufferIndex].sourceBuf, sourcePos, &col, line);

    if (scrParserGlob.saveSourceBufferLookup)
        Com_sprintf(
            outBuf,
            outBufLen,
            "%s // %s%s, line %d",
            line,
            scrParserPub.sourceBufferLookup[bufferIndex].buf,
            " (savegame)",
            lineNum + 1);
    else
        Com_sprintf(
            outBuf,
            outBufLen,
            "%s // %s%s, line %d",
            line,
            scrParserPub.sourceBufferLookup[bufferIndex].buf,
            "",
            lineNum + 1);

    return lineNum;
}

static uint32_t __cdecl Scr_GetLineInfo(const char *buf, uint32_t sourcePos, int *col, char *line)
{
    const char *startLine;
    uint32_t lineNum;

    lineNum = Scr_GetLineNumInternal(buf, sourcePos, &startLine, col);
    Scr_CopyFormattedLine(line, startLine);
    return lineNum;
}

static void __cdecl Scr_CopyFormattedLine(char *line, const char *rawLine)
{
    char v2;
    int len;
    int i;

    len = strlen(rawLine);
    if (len >= 1024)
        len = 1023;
    for (i = 0; i < len; ++i)
    {
        if (rawLine[i] == 9)
            v2 = 32;
        else
            v2 = rawLine[i];
        line[i] = v2;
    }
    if (line[len - 1] == 13)
        line[len - 1] = 0;
    line[len] = 0;
}

// jb_mp_s: 0x1022D320
uint32_t __cdecl Scr_GetSourceBuffer(const char *codePos)
{
    uint32_t bufferIndex;

    iassert(Scr_IsInOpcodeMemory(codePos));
    iassert(scrParserPub.sourceBufferLookupLen > 0);

    for (bufferIndex = scrParserPub.sourceBufferLookupLen - 1;
        bufferIndex
        && (!scrParserPub.sourceBufferLookup[bufferIndex].codePos
            || scrParserPub.sourceBufferLookup[bufferIndex].codePos > codePos);
        --bufferIndex)
    {
        ;
    }
    return bufferIndex;
}

// jb_mp_s: 0x1022D690
void __cdecl Scr_PrintPrevCodePos(int channel, char *codePos, uint32_t index)
{
    uint32_t PrevSourcePos;
    uint32_t bufferIndex;

    if (!codePos || codePos == &g_EndPos)
        return;

    {
        if (Scr_IsDeveloper())
        {
            if (scrVarPub.programBuffer && Scr_IsInOpcodeMemory(codePos))
            {
                bufferIndex = Scr_GetSourceBuffer(codePos - 1);
                PrevSourcePos = Scr_GetPrevSourcePos(codePos - 1, index);
                Scr_PrintSourcePos(
                    channel,
                    scrParserPub.sourceBufferLookup[bufferIndex].buf,
                    scrParserPub.sourceBufferLookup[bufferIndex].sourceBuf,
                    PrevSourcePos);
                return;
            }
        }
        else if (Scr_IsInOpcodeMemory(codePos - 1))
        {
            Com_PrintMessage(channel, va("@ %d\n", codePos - scrVarPub.programBuffer), 0);
            return;
        }
        Com_PrintMessage(channel, va("%s\n\n", codePos), 0);
    }
}

// jb_mp_s: 0x1022D5F0
static void __cdecl Scr_PrintSourcePos(int channel, const char *filename, const char *buf, uint32_t sourcePos)
{
    const char *v6;
    uint32_t lineNum;
    char line[1024];
    int col;

    if (!filename)
        MyAssertHandler(".\\script\\scr_parser.cpp", 956, 0, "%s", "filename");
    lineNum = Scr_GetLineInfo(buf, sourcePos, &col, line);
    if (scrParserGlob.saveSourceBufferLookup)
        v6 = " (savegame)";
    else
        v6 = "";
    Com_PrintMessage(channel, va("(file '%s'%s, line %d)\n", filename, v6, lineNum + 1), 0);
    Com_PrintMessage(channel, va("%s\n", line), 0);
}

const char *__cdecl Scr_PrevCodePosFileName(char *codePos)
{
    iassert(scrVarDev.developer);
    if (!codePos)
        return "<frozen thread>";
    if (codePos == &g_EndPos)
        return "<removed thread>";
    if (scrVarPub.programBuffer && Scr_IsInOpcodeMemory(codePos))
        return scrParserPub.sourceBufferLookup[Scr_GetSourceBuffer(codePos - 1)].buf;
    return codePos;
}

const char *__cdecl Scr_PrevCodePosFunctionName(char *codePos)
{
    uint32_t PrevSourcePos;
    uint32_t bufferIndex;
    const char *startLine;

    iassert(scrVarDev.developer);
    if (!codePos)
        return "<frozen thread>";
    if (codePos == &g_EndPos)
        return "<removed thread>";
    if (!scrVarPub.programBuffer || !Scr_IsInOpcodeMemory(codePos))
        return "<unknown>";
    bufferIndex = Scr_GetSourceBuffer(codePos - 1);
    PrevSourcePos = Scr_GetPrevSourcePos(codePos - 1, 0);
    Scr_GetFunctionLineNumInternal(scrParserPub.sourceBufferLookup[bufferIndex].sourceBuf, PrevSourcePos, &startLine);
    return startLine;
}

bool __cdecl Scr_PrevCodePosFileNameMatches(char *codePos, const char *fileName)
{
    const char *codePosFileName;

    if (!fileName)
        MyAssertHandler(".\\script\\scr_parser.cpp", 1149, 0, "%s", "fileName");
    iassert(scrVarDev.developer);
    codePosFileName = Scr_PrevCodePosFileName(codePos);
    return codePosFileName && I_stristr(codePosFileName, fileName) != 0;
}

void __cdecl Scr_PrintPrevCodePosSpreadSheet(int channel, char *codePos, bool summary, bool functionSummary)
{
    uint32_t PrevSourcePos;
    uint32_t bufferIndex;

    iassert(scrVarDev.developer);
    if (codePos)
    {
        if (codePos == &g_EndPos)
        {
            Com_PrintMessage(channel, "<removed thread>\n", 0);
        }
        else if (scrVarPub.programBuffer && Scr_IsInOpcodeMemory(codePos))
        {
            bufferIndex = Scr_GetSourceBuffer(codePos - 1);
            if (summary)
            {
                Scr_GetPrevSourcePos(codePos - 1, 0);
                Scr_PrintSourcePosSummary(channel, scrParserPub.sourceBufferLookup[bufferIndex].buf);
            }
            else
            {
                PrevSourcePos = Scr_GetPrevSourcePos(codePos - 1, 0);
                if (functionSummary)
                    Scr_PrintFunctionPosSpreadSheet(
                        channel,
                        scrParserPub.sourceBufferLookup[bufferIndex].buf,
                        scrParserPub.sourceBufferLookup[bufferIndex].sourceBuf,
                        PrevSourcePos);
                else
                    Scr_PrintSourcePosSpreadSheet(
                        channel,
                        scrParserPub.sourceBufferLookup[bufferIndex].buf,
                        scrParserPub.sourceBufferLookup[bufferIndex].sourceBuf,
                        PrevSourcePos);
            }
        }
        else
        {
            Com_PrintMessage(channel, va("%s\n", codePos), 0);
        }
    }
    else
    {
        Com_PrintMessage(channel, "<frozen thread>\n", 0);
    }
}

static void __cdecl Scr_PrintSourcePosSpreadSheet(int channel, const char *filename, const char *buf, uint32_t sourcePos)
{
    const char *v5;
    uint32_t lineNum;
    char line[1024];
    int col;

    if (!filename)
        MyAssertHandler(".\\script\\scr_parser.cpp", 975, 0, "%s", "filename");
    lineNum = Scr_GetLineInfo(buf, sourcePos, &col, line);
    if (scrParserGlob.saveSourceBufferLookup)
        v5 = "(savegame)";
    else
        v5 = "";
    Com_PrintMessage(channel, va("%s%s\t%d\t%s\t%d\n", filename, v5, lineNum + 1, line, col), 0);
}

void __cdecl Scr_PrintFunctionPosSpreadSheet(
    int channel,
    const char *filename,
    const char *buf,
    uint32_t sourcePos)
{
    const char *v5;
    uint32_t lineNum;
    char line[1024];

    if (!filename)
        MyAssertHandler(".\\script\\scr_parser.cpp", 988, 0, "%s", "filename");
    lineNum = Scr_GetFunctionInfo(buf, sourcePos, line);
    if (scrParserGlob.saveSourceBufferLookup)
        v5 = "(savegame)";
    else
        v5 = "";
    Com_PrintMessage(channel, va("%s%s\t%d\t%s\n", filename, v5, lineNum + 1, line), 0);
}

static uint32_t __cdecl Scr_GetFunctionInfo(const char *buf, uint32_t sourcePos, char *line)
{
    const char *startLine;
    uint32_t lineNum;

    lineNum = Scr_GetFunctionLineNumInternal(buf, sourcePos, &startLine);
    Scr_CopyFormattedLine(line, startLine);
    return lineNum;
}

static void __cdecl Scr_PrintSourcePosSummary(int channel, const char *filename)
{
    const char *v3;

    if (!filename)
        MyAssertHandler(".\\script\\scr_parser.cpp", 998, 0, "%s", "filename");
    if (scrParserGlob.saveSourceBufferLookup)
        v3 = "(savegame)";
    else
        v3 = "";
    Com_PrintMessage(channel, va("%s%s\t\n", filename, v3), 0);
}

void __cdecl Scr_GetCodePos(const char *codePos, uint32_t index, char *outBuf, uint32_t outBufLen)
{
    Scr_SourcePos_t pos;

    if (Scr_IsDeveloper())
    {
        Scr_GetSourcePosOfType(codePos, 4, &pos);
        Scr_GetSourcePos(pos.bufferIndex, pos.sourcePos, outBuf, outBufLen);
    }
    else
    {
        iassert(Scr_IsInOpcodeMemory( codePos ));
        Com_sprintf(outBuf, outBufLen, "@ %d", codePos - scrVarPub.programBuffer);
    }
}

void __cdecl Scr_GetFileAndLine(const char *codePos, char **filename, int *linenum)
{
    uint32_t bufferIndex;
    OpcodeLookup *opcodeLookup;
    uint32_t sourcePos;

    iassert(Scr_IsInOpcodeMemory( codePos ));
    opcodeLookup = Scr_GetPrevSourcePosOpcodeLookup(codePos);
    if (opcodeLookup)
    {
        sourcePos = scrParserGlob.sourcePosLookup[opcodeLookup->sourcePosIndex].sourcePos;
        bufferIndex = Scr_GetSourceBuffer(codePos);
        *linenum = Scr_GetLineNum(bufferIndex, sourcePos) + 1;
        *filename = scrParserPub.sourceBufferLookup[bufferIndex].buf;
    }
    else
    {
        *linenum = 0;
        *filename = (char *)"";
    }
}

void __cdecl Scr_AddProfileTime(const char *codePos, int time, int builtInTime)
{
    uint32_t low;
    uint32_t middle;
    uint32_t high;

    if (time < 0)
        MyAssertHandler(".\\script\\scr_parser.cpp", 1240, 0, "%s\n\t(time) = %i", "(time >= 0)", time);
    if (builtInTime > time)
        MyAssertHandler(".\\script\\scr_parser.cpp", 1241, 0, "builtInTime <= time\n\t%i, %i", builtInTime, time);
    iassert(Scr_IsInOpcodeMemory( codePos ));
    if (!scrParserGlob.opcodeLookup)
        MyAssertHandler(".\\script\\scr_parser.cpp", 1243, 0, "%s", "scrParserGlob.opcodeLookup");
    low = 0;
    high = scrParserGlob.opcodeLookupLen - 1;
    while (low <= high)
    {
        middle = (high + low) >> 1;
        if (codePos <= scrParserGlob.opcodeLookup[middle].codePos)
        {
            high = middle - 1;
        }
        else
        {
            low = middle + 1;
            if (middle + 1 >= scrParserGlob.opcodeLookupLen)
                MyAssertHandler(".\\script\\scr_parser.cpp", 1253, 0, "%s", "low < scrParserGlob.opcodeLookupLen");
            if (codePos <= scrParserGlob.opcodeLookup[low].codePos)
            {
                scrParserGlob.opcodeLookup[middle].profileTime += time;
                scrParserGlob.opcodeLookup[middle].profileBuiltInTime += builtInTime;
                ++scrParserGlob.opcodeLookup[middle].profileUsage;
                return;
            }
        }
    }
    if (!alwaysfails)
        MyAssertHandler(".\\script\\scr_parser.cpp", 1268, 0, "unreachable");
}

bool __cdecl Scr_LoadedImpureScript()
{
    return g_loadedImpureScript;
}

void __cdecl Scr_SetLoadedImpureScript(bool loadedImpureScript)
{
    g_loadedImpureScript = loadedImpureScript;
}

// jb_mp_s: 0x1022DD40
void CompileError(uint32_t sourcePos, const char *msg, ...)
{
    char line[1024];
    char text[1024];
    int col;
    va_list va;

    va_start(va, msg);
    _vsnprintf(text, 0x400u, msg, va);
    if (scrVarPub.evaluate)
    {
        if (!scrVarDev.error_message)
            Scr_StoreErrorMessage(::va("%s", text));
    }
    else
    {
        Scr_IgnoreLeaks();
        Scr_ShutdownAllocNode();
        Com_PrintError(CON_CHANNEL_PARSERSCRIPT, "\n");
        Com_PrintError(CON_CHANNEL_PARSERSCRIPT, "******* script compile error *******\n");
        if (Scr_IsDeveloper())
        {
            if (!scrParserPub.sourceBuf)
                MyAssertHandler(".\\script\\scr_parser.cpp", 1578, 0, "%s", "scrParserPub.sourceBuf");
            Com_PrintError(CON_CHANNEL_PARSERSCRIPT, "%s: ", text);
            Scr_PrintSourcePos(CON_CHANNEL_PARSERSCRIPT, scrParserPub.scriptfilename, scrParserPub.sourceBuf, sourcePos);
            Scr_GetLineInfo(scrParserPub.sourceBuf, sourcePos, &col, line);
        }
        else
        {
            Com_PrintError(CON_CHANNEL_PARSERSCRIPT, "%s\n", text);
            line[0] = 0;
        }
        Com_Printf(CON_CHANNEL_PARSERSCRIPT, "************************************\n");
        Com_Error(ERR_SCRIPT_DROP, "\x15" "script compile error\n%s\n%s\n(see console for details)\n", text, line);
    }
}

static scrStringDebugGlob_t *Scr_IgnoreLeaks()
{
    scrStringDebugGlob_t *result = NULL;

    if (scrStringDebugGlob)
    {
        result = scrStringDebugGlob;
        scrStringDebugGlob->ignoreLeaks = 1;
    }
    scrVarDebugPub = 0;
    return result;
}

// jb_mp_s: 0x1022DC70
void CompileError2(char *codePos, const char *msg, ...)
{
    char line[1024];
    char text[1024];
    va_list va;

    va_start(va, msg);
    if (scrVarPub.evaluate)
        MyAssertHandler(".\\script\\scr_parser.cpp", 1595, 0, "%s", "!scrVarPub.evaluate");
    iassert(Scr_IsInOpcodeMemory( codePos ));
    Scr_IgnoreLeaks();
    Com_PrintError(CON_CHANNEL_PARSERSCRIPT, "\n");
    Com_PrintError(CON_CHANNEL_PARSERSCRIPT, "******* script compile error *******\n");
    _vsnprintf(text, 0x400u, msg, va);
    Com_PrintError(CON_CHANNEL_PARSERSCRIPT, "%s: ", text);
    Scr_PrintPrevCodePos(CON_CHANNEL_PARSERSCRIPT, codePos, 0);
    Com_Printf(CON_CHANNEL_PARSERSCRIPT, "************************************\n");
    Scr_GetTextSourcePos(scrParserPub.sourceBuf, codePos, line);
    Com_Error(ERR_SCRIPT_DROP, "\x15" "script compile error\n%s\n%s\n(see console for details)\n", text, line);
}

static void __cdecl Scr_GetTextSourcePos(const char *buf, char *codePos, char *line)
{
    uint32_t PrevSourcePos;
    uint32_t bufferIndex;
    int col;

    if (Scr_IsDeveloper()
        && codePos
        && codePos != &g_EndPos
        && scrVarPub.programBuffer
        && Scr_IsInOpcodeMemory(codePos))
    {
        bufferIndex = Scr_GetSourceBuffer(codePos - 1);
        PrevSourcePos = Scr_GetPrevSourcePos(codePos - 1, 0);
        Scr_GetLineInfo(scrParserPub.sourceBufferLookup[bufferIndex].sourceBuf, PrevSourcePos, &col, line);
    }
    else
    {
        *line = 0;
    }
}

// jb_mp_s: 0x1022D7C0
void __cdecl RuntimeError(char *codePos, uint32_t index, const char *msg, const char *dialogMessage)
{
    if (!Scr_IsDeveloper() && !scrVmPub.terminal_error)
        return;

    if (scrVmPub.debugCode)
    {
        Com_Printf(CON_CHANNEL_PARSERSCRIPT, "%s\n", msg);
        if (!scrVmPub.terminal_error)
            return;
    }
    else
    {
        const bool abort_on_error = scrVmPub.abort_on_error || scrVmPub.terminal_error;

        RuntimeErrorInternal(CON_CHANNEL_PARSERSCRIPT, codePos, index, msg);

        if (!abort_on_error)
            return;
    }

    if (scrVmPub.terminal_error)
        Scr_IgnoreLeaks();

    if (scrVarDev.errorDialog)
        Com_Error(
            scrVmPub.terminal_error ? ERR_SCRIPT_DROP : ERR_SCRIPT,
            "\x15" "script runtime error\n(see console for details)\n%s%s%s",
            msg,
            dialogMessage ? "\n" : "",
            dialogMessage ? dialogMessage : "");
}

// jb_mp_s: 0x1022D730
static void __cdecl RuntimeErrorInternal(int channel, char *codePos, uint32_t index, const char *msg)
{
    int i;

    iassert(Scr_IsInOpcodeMemory( codePos ));
    Com_PrintError(channel, "\n******* script runtime error *******\n%s: ", msg);
    Scr_PrintPrevCodePos(channel, codePos, index);
    if (scrVmPub.function_count)
    {
        for (i = scrVmPub.function_count - 1; i >= 1; --i)
        {
            Com_PrintError(channel, "called from:\n");
            Scr_PrintPrevCodePos(
                channel,
                (char *)scrVmPub.function_frame_start[i].fs.pos,
                scrVmPub.function_frame_start[i].fs.localId == 0);
        }
        Com_PrintError(channel, "started from:\n");
        Scr_PrintPrevCodePos(channel, (char *)scrVmPub.function_frame_start[0].fs.pos, 1u);
    }
    Com_PrintError(channel, "************************************\n");
}
