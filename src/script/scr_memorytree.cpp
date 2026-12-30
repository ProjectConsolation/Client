#include <universal/q_shared.h>
#include "scr_memorytree.h"
#include "scr_stringlist.h"

#include <win32/win_local.h>
#include <qcommon/qcommon.h>
#include <cstdint>
#include "scr_vm.h"
#include "scr_animtree.h"
#include "scr_parser.h"
#include "scr_main.h"
#include <universal/com_memory.h>
#include <universal/com_files.h>
#include "scr_parsetree.h"
#include <qcommon/threads.h>
#include "scr_compiler.h"
#include <setjmp.h>
#include <universal/assertive.h>
#include <Windows.h>
#include <mutex>

scrMemTreePub_t scrMemTreePub;
int marker_scr_memorytree;

scrMemTreeGlob_t scrMemTreeGlob;

static int MT_GetFreeNodeCount();

static void MT_Error(const char *funcName, int numBytes)
{

    Com_PrintError(CON_CHANNEL_ERROR, "%s: failed allocation of %d bytes for script usage (%d of %d nodes free)\n",
                   funcName, numBytes, MT_GetFreeNodeCount(), MEMORY_NODE_COUNT);
    if (com_errorEntered)
        Sys_Error("%s: failed allocation of %d bytes for script usage while handling an error", funcName, numBytes);
    if (!Sys_IsServerThread())
        Com_Error(ERR_DROP, "\x15%s: failed allocation of %d bytes for script usage", funcName, numBytes);
    else
        Sys_Error("failed memory allocation for script usage");
}

void MT_Reset()
{
    memset(scrMemTreeGlob.searchStart, 0, sizeof(scrMemTreeGlob.searchStart));
    memset(scrMemTreeGlob.searchSkip, 0, sizeof(scrMemTreeGlob.searchSkip));
}

void MT_Init()
{
    scrMemTreePub.mt_buffer = (char *)scrMemTreeGlob.nodes;
    memset(scrMemTreeGlob.freeBits, 0xFF, sizeof(scrMemTreeGlob.freeBits));
    scrMemTreeGlob.freeBits[0] &= ~0x80000000;
    scrMemTreeGlob.sizeMasks[0] = 0x80000000;
    scrMemTreeGlob.sizeMasks[1] = 0xC0000000;
    scrMemTreeGlob.sizeMasks[2] = 0xF0000000;
    scrMemTreeGlob.sizeMasks[3] = 0xFF000000;
    scrMemTreeGlob.sizeMasks[4] = 0xFFFF0000;
    memset(scrMemTreeGlob.searchStart, 0, sizeof(scrMemTreeGlob.searchStart) + sizeof(scrMemTreeGlob.searchSkip));
}

void* MT_Alloc(int numBytes, mtType_t type)
{
    return &scrMemTreeGlob.nodes[MT_AllocIndex(numBytes, type)];
}

static __forceinline bool MT_ClaimInWord(uint32_t word, uint32_t bits, uint32_t runStarts, uint32_t sizeMask, uint32_t *bit)
{
    *bit = CountLeadingZeros(runStarts);
    return *bit != 32
        && InterlockedCompareExchange((volatile LONG *)&scrMemTreeGlob.freeBits[word], bits & ~(sizeMask >> *bit), bits) == (LONG)bits;
}

static __forceinline bool MT_WordsAreFree(uint32_t word, uint32_t wordCount)
{
    for (uint32_t freeCount = 0; freeCount < wordCount; ++freeCount)
    {
        if (~scrMemTreeGlob.freeBits[word])
            return false;
        word = (word + 1) & MEMORY_NODE_WORD_MASK;
    }
    return true;
}

uint32_t MT_AllocIndex(int numBytes, mtType_t type)
{
    const int size = MT_GetSize(numBytes);
    const uint32_t startWord = scrMemTreeGlob.searchStart[size];
    uint32_t word = startWord;
    uint32_t bit;

    switch (size)
    {
    case 0:
        for (;;)
        {
            const uint32_t bits = scrMemTreeGlob.freeBits[word];
            if (MT_ClaimInWord(word, bits, bits, 0x80000000, &bit))
                break;
            word = (word + 1) & MEMORY_NODE_WORD_MASK;
            if (word == startWord)
                goto failed;
        }
        break;
    case 1:
        for (;;)
        {
            const uint32_t bits = scrMemTreeGlob.freeBits[word];
            const uint32_t free2 = bits & (bits << 1);
            if (MT_ClaimInWord(word, bits, free2 & 0xAAAAAAAA, 0xC0000000, &bit))
                break;
            word = (word + 1) & MEMORY_NODE_WORD_MASK;
            if (word == startWord)
                goto failed;
        }
        break;
    case 2:
        for (;;)
        {
            const uint32_t bits = scrMemTreeGlob.freeBits[word];
            const uint32_t free2 = bits & (bits << 1);
            const uint32_t free4 = (free2 << 2) & free2;
            if (MT_ClaimInWord(word, bits, free4 & 0x88888888, 0xF0000000, &bit))
                break;
            word = (word + 1) & MEMORY_NODE_WORD_MASK;
            if (word == startWord)
                goto failed;
        }
        break;
    case 3:
        for (;;)
        {
            const uint32_t bits = scrMemTreeGlob.freeBits[word];
            uint32_t runs = bits & (bits << 1);
            runs &= runs << 2;
            runs &= runs << 4;
            if (MT_ClaimInWord(word, bits, runs & 0x80808080, 0xFF000000, &bit))
                break;
            word = (word + 1) & MEMORY_NODE_WORD_MASK;
            if (word == startWord)
                goto failed;
        }
        break;
    case 4:
        for (;;)
        {
            const uint32_t bits = scrMemTreeGlob.freeBits[word];
            uint32_t runs = bits & (bits << 1);
            runs &= runs << 2;
            runs &= runs << 4;
            runs &= runs << 8;
            if (MT_ClaimInWord(word, bits, runs & 0x80008000, 0xFFFF0000, &bit))
                break;
            word = (word + 1) & MEMORY_NODE_WORD_MASK;
            if (word == startWord)
                goto failed;
        }
        break;
    default:
    {

        const uint32_t wordCount = 1 << (size - MEMORY_NODE_WORD_SIZES);
        for (;;)
        {
            if (MT_WordsAreFree(word, wordCount))
            {
                uint32_t claimWord = word;
                uint32_t claimCount;
                for (claimCount = 0; ; ++claimCount)
                {
                    if (claimCount >= wordCount)
                    {
                        bit = 0;
                        goto found;
                    }
                    if (~InterlockedCompareExchange((volatile LONG *)&scrMemTreeGlob.freeBits[claimWord], 0, 0xFFFFFFFF))
                        break;
                    claimWord = (claimWord + 1) & MEMORY_NODE_WORD_MASK;
                }

                uint32_t releaseWord = word;
                for (uint32_t releaseCount = 0; releaseCount < claimCount; ++releaseCount)
                {
                    scrMemTreeGlob.freeBits[releaseWord] = 0xFFFFFFFF;
                    releaseWord = (releaseWord + 1) & MEMORY_NODE_WORD_MASK;
                }
            }
            word = (word + wordCount) & MEMORY_NODE_WORD_MASK;
            if (word == startWord)
                goto failed;
        }
    }
    }

found:
    scrMemTreeGlob.searchStart[size] = word;
    return bit + 32 * word;

failed:
    MT_Error("MT_AllocIndex", numBytes);
    return 0;
}

int32_t MT_Realloc(int oldNumBytes, int newNumbytes)
{
    return MT_GetSize(oldNumBytes) >= MT_GetSize(newNumbytes);
}

void MT_FreeIndex(uint32_t nodeNum, int numBytes)
{
    const int size = MT_GetSize(numBytes);
    const uint32_t word = nodeNum >> 5;

    if (size < MEMORY_NODE_WORD_SIZES)
    {
        const uint32_t nodeBits = scrMemTreeGlob.sizeMasks[size] >> (nodeNum & 31);
        uint32_t bits;
        do
        {
            bits = scrMemTreeGlob.freeBits[word];
        } while (InterlockedCompareExchange((volatile LONG *)&scrMemTreeGlob.freeBits[word], bits | nodeBits, bits) != (LONG)bits);
    }
    else
    {
        const uint32_t wordCount = 1 << (size - MEMORY_NODE_WORD_SIZES);
        uint32_t freeWord = word;
        for (uint32_t freeCount = 0; freeCount < wordCount; ++freeCount)
        {
            const uint32_t index = freeWord;
            freeWord = (freeWord + 1) & MEMORY_NODE_WORD_MASK;
            scrMemTreeGlob.freeBits[index] = 0xFFFFFFFF;
        }
    }

    const int behind = scrMemTreeGlob.searchStart[size] - word;
    if (behind > 0)
    {
        uint32_t skip = scrMemTreeGlob.searchSkip[size] + 8;
        if ((uint32_t)behind < skip)
        {
            scrMemTreeGlob.searchStart[size] = word;
            skip = 0;
        }
        scrMemTreeGlob.searchSkip[size] = skip;
    }
}

void MT_Free(byte* p, int numBytes)
{
    iassert(((MemoryNode*)p - scrMemTreeGlob.nodes >= 0 && (MemoryNode*)p - scrMemTreeGlob.nodes < MEMORY_NODE_COUNT));

    MT_FreeIndex((uint32_t)((MemoryNode *)p - scrMemTreeGlob.nodes), numBytes);
}

int MT_GetSize(int numBytes)
{
    iassert(numBytes > 0);

    if (numBytes < MEMORY_NODE_COUNT)
        return 32 - CountLeadingZeros((numBytes + 19) / 20 - 1);

    MT_Error("MT_GetSize: max allocation exceeded", numBytes);
    return 0;
}

static int MT_GetFreeNodeCount()
{
    int freeNodes = 0;
    for (int word = 0; word < MEMORY_NODE_WORD_COUNT; ++word)
    {
        for (uint32_t bits = scrMemTreeGlob.freeBits[word]; bits; bits &= bits - 1)
            ++freeNodes;
    }
    return freeNodes;
}

void MT_DumpTree()
{
    const int freeNodes = MT_GetFreeNodeCount();
    Com_Printf(CON_CHANNEL_PARSERSCRIPT, "********************************\n");
    Com_Printf(CON_CHANNEL_PARSERSCRIPT, "total memory alloc buckets: %d\n", MEMORY_NODE_COUNT - 1 - freeNodes);
    Com_Printf(CON_CHANNEL_PARSERSCRIPT, "total memory free buckets: %d\n", freeNodes);
    Com_Printf(CON_CHANNEL_PARSERSCRIPT, "********************************\n");
}

int __cdecl Scr_GetStringUsage()
{
    return MEMORY_NODE_COUNT - 1 - MT_GetFreeNodeCount();
}
