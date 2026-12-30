#pragma once

#include "scr_vm.h"

struct scr_animtree_t
{
    XAnim_s *anims;
};

#define MAX_XANIMTREE_NUM       0x80

struct scrAnimPub_t
{
    uint32_t animtrees;
    uint32_t animtree_node;
    uint32_t animTreeNames;
    scr_animtree_t xanim_lookup[2][MAX_XANIMTREE_NUM];
    uint32_t xanim_num[2];
    uint32_t animTreeIndex;
    bool animtree_loading;

};

struct scrAnimGlob_t
{
    const char *start;
    const char *pos;
    uint16_t using_xanim_lookup[2][MAX_XANIMTREE_NUM];
    int bAnimCheck;
};

static_assert(sizeof(scrAnimGlob_t) == 0x218);
static_assert(offsetof(scrAnimGlob_t, using_xanim_lookup) == 0x10);
static_assert(offsetof(scrAnimGlob_t, bAnimCheck) == 0x210);

void __cdecl SetAnimCheck(int bAnimCheck);
void __cdecl Scr_EmitAnimation(char *pos, uint32_t animName, uint32_t sourcePos);
int __cdecl Scr_GetAnimsIndex(const XAnim_s *anims);
XAnim_s *__cdecl Scr_GetAnims(uint32_t index);
void __cdecl Scr_UsingTree(const char *filename, uint32_t sourcePos);
void __cdecl Scr_LoadAnimTreeAtIndex(uint32_t index, void *(__cdecl *Alloc)(int), int user);
void __cdecl ConnectScriptToAnim(
    uint32_t names,
    uint32_t index,
    uint32_t filename,
    uint32_t name,
    int treeIndex);
int __cdecl Scr_CreateAnimationTree(
    uint32_t parentNode,
    uint32_t names,
    XAnim_s *anims,
    uint32_t childIndex,
    const char *parentName,
    uint32_t parentIndex,
    uint32_t filename,
    int treeIndex,
    uint16_t flags,
    int user);
bool __cdecl Scr_LoadAnimTreeInternal(const char *filename, uint32_t parentNode, uint32_t names);
bool __cdecl AnimTreeParseInternal(
    uint32_t parentNode,
    uint32_t names,
    bool bIncludeParent,
    bool bLoop,
    bool bComplete);
scr_animtree_t __cdecl Scr_FindAnimTree(const char *filename);
void __cdecl Scr_FindAnim(const char *filename, const char *animName, scr_anim_s *anim, int user);

extern scrAnimPub_t scrAnimPub;
