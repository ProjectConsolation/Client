#pragma once
#include "scr_variable.h"

#include "scr_yacc.h"

#define LOCAL_VAR_STACK_SIZE 64
#define MAX_SWITCH_CASES 1024

struct scr_block_s
{
    int abortLevel;
    int localVarsCreateCount;
    int localVarsPublicCount;
    int localVarsCount;
    uint8_t localVarsInitBits[8];
    uint32_t localVars[LOCAL_VAR_STACK_SIZE];
};
static_assert(sizeof(scr_block_s) == 0x118);

union sval_u
{
    Enum_t type;
    uint32_t stringValue;
    uint32_t idValue;
    float floatValue;
    int intValue;
    sval_u *node;
    uint32_t sourcePosValue;
    const char *codePosValue;
    const char *debugString;
    scr_block_s *block;
};
static_assert_x86(sizeof(sval_u) == 0x4);

sval_u __cdecl node1_(int val1);
sval_u __cdecl node_pos(uint32_t pos);
void __cdecl Scr_InitAllocNodeUser();
void __cdecl Scr_ShutdownAllocNodeUser();
void __cdecl Scr_InitAllocNode();
void __cdecl Scr_ShutdownAllocNode();
sval_u node2_(sval_u val1, sval_u val2);
sval_u __cdecl node0(Enum_t type);
sval_u __cdecl node1(Enum_t type, sval_u val2);
sval_u __cdecl node2(Enum_t type, sval_u val1, sval_u val2);
sval_u __cdecl node3(Enum_t type, sval_u val1, sval_u val2, sval_u val3);
sval_u __cdecl node4(Enum_t type, sval_u val1, sval_u val2, sval_u val3, sval_u val4);
sval_u __cdecl node5(Enum_t type, sval_u val1, sval_u val2, sval_u val3, sval_u val4, sval_u val5);
sval_u __cdecl node6(Enum_t type, sval_u val1, sval_u val2, sval_u val3, sval_u val4, sval_u val5, sval_u val6);
sval_u __cdecl node7(Enum_t type, sval_u val1, sval_u val2, sval_u val3, sval_u val4, sval_u val5, sval_u val6, sval_u val7);
sval_u __cdecl node8(Enum_t type, sval_u val1, sval_u val2, sval_u val3, sval_u val4, sval_u val5, sval_u val6, sval_u val7, sval_u val8);

inline sval_u __cdecl node0(int type)
{
	return node0((Enum_t)type);
}
inline sval_u __cdecl node1(int type, sval_u val2)
{
	return node1((Enum_t)type, val2);
}
inline sval_u __cdecl node2(int type, sval_u val1, sval_u val2)
{
	return node2((Enum_t)type, val1, val2);
}
inline sval_u __cdecl node3(int type, sval_u val1, sval_u val2, sval_u val3)
{
	return node3((Enum_t)type, val1, val2, val3);
}
inline sval_u __cdecl node4(int type, sval_u val1, sval_u val2, sval_u val3, sval_u val4)
{
	return node4((Enum_t)type, val1, val2, val3, val4);
}
inline sval_u __cdecl node5(int type, sval_u val1, sval_u val2, sval_u val3, sval_u val4, sval_u val5)
{
	return node5((Enum_t)type, val1, val2, val3, val4, val5);
}
inline sval_u __cdecl node6(int type, sval_u val1, sval_u val2, sval_u val3, sval_u val4, sval_u val5, sval_u val6)
{
	return node6((Enum_t)type, val1, val2, val3, val4, val5, val6);
}
inline sval_u __cdecl node7(int type, sval_u val1, sval_u val2, sval_u val3, sval_u val4, sval_u val5, sval_u val6, sval_u val7)
{
	return node7((Enum_t)type, val1, val2, val3, val4, val5, val6, val7);
}
inline sval_u __cdecl node8(int type, sval_u val1, sval_u val2, sval_u val3, sval_u val4, sval_u val5, sval_u val6, sval_u val7, sval_u val8)
{
	return node8((Enum_t)type, val1, val2, val3, val4, val5, val6, val7, val8);
}

sval_u linked_list_end(sval_u val);
sval_u prepend_node(sval_u val1, sval_u val2);
sval_u append_node(sval_u val1, sval_u val2);

