#pragma once
#include <cstddef>
#include <cstdint>

enum mtType_t : int
{
    MT_TYPE_EMPTY = 0,
    MT_TYPE_THREAD = 1,
    MT_TYPE_VECTOR = 2,
    MT_TYPE_ANIM_NOTETRACK = 3,
    MT_TYPE_ANIM_TREE = 4,
    MT_TYPE_SMALL_ANIM_TREE = 5,
    MT_TYPE_SIMPLE_ANIM_TREE = 6,
    MT_TYPE_EXTERNAL = 7,
    MT_TYPE_TEMP = 8,
    MT_TYPE_SURFACE = 9,
    MT_TYPE_ANIM_PART = 10,
    MT_TYPE_MODEL_PART = 11,
    MT_TYPE_MODEL_PART_MAP = 12,
    MT_TYPE_MODEL_DUPLICATE_PARTS = 13,
    MT_TYPE_MODEL_LIST = 14,
    MT_TYPE_SCRIPT_PARSE = 15,
    MT_TYPE_SCRIPT_STRING = 16,
    MT_TYPE_CLASS = 17,
    MT_TYPE_TAG_INFO = 18,
    MT_TYPE_ANIMSCRIPTED = 19,
    MT_TYPE_CONFIG_STRING = 20,
    MT_TYPE_DEBUGGER_STRING = 21,
    MT_TYPE_GENERIC = 22,

    MT_TYPE_COUNT = 23
};

struct MemoryNode
{
    uint16_t prev;
    uint16_t next;
    uint32_t padding[4];
};
static_assert(sizeof(MemoryNode) == 20);

#define MEMORY_NODE_BITS 16
#define MEMORY_NODE_COUNT 0x10000
#define MEMORY_NODE_WORD_COUNT (MEMORY_NODE_COUNT / 32)
#define MEMORY_NODE_WORD_MASK (MEMORY_NODE_WORD_COUNT - 1)

#define MEMORY_NODE_WORD_SIZES 5

struct __declspec(align(128)) scrMemTreeGlob_t
{
    MemoryNode nodes[MEMORY_NODE_COUNT];
    uint32_t freeBits[MEMORY_NODE_WORD_COUNT];
    uint32_t sizeMasks[MEMORY_NODE_WORD_SIZES];
    uint32_t searchStart[MEMORY_NODE_BITS + 1];
    uint32_t searchSkip[MEMORY_NODE_BITS + 1];
};
static_assert(sizeof(scrMemTreeGlob_t) == 0x142100);
static_assert(offsetof(scrMemTreeGlob_t, freeBits) == 0x140000);
static_assert(offsetof(scrMemTreeGlob_t, sizeMasks) == 0x142000);
static_assert(offsetof(scrMemTreeGlob_t, searchStart) == 0x142014);
static_assert(offsetof(scrMemTreeGlob_t, searchSkip) == 0x142058);

void MT_DumpTree(void);
void MT_FreeIndex(uint32_t nodeNum, int numBytes);

void MT_Free(unsigned char* p, int numBytes);
int32_t MT_Realloc(int oldNumBytes, int newNumbytes);

void MT_Reset(void);
void MT_Init(void);
uint32_t MT_AllocIndex(int numBytes, mtType_t type);
void* MT_Alloc(int numBytes, mtType_t type);

int MT_GetSize(int numBytes);

extern scrMemTreeGlob_t scrMemTreeGlob;
