#pragma once

// What the script engine calls of the game and the engine. Each must be there before the first script loads.

#include "scr_vm.h"

struct XAnim_s;

struct ScrHost
{
    // A raw file of the loaded zones, which ends with 0. Null when there is none.
    const char *(*readRawFile)(const char *name);

    // The functions and methods of the game. *name becomes the table's own string, *type 1 for developers only.
    void (*(*getFunction)(const char **name, int32_t *type))();
    void (*(*getMethod)(const char **name, int32_t *type))(scr_entref_t);
    // The fields of entities and hud elements that the game has in its own structs. set: the value is parameter 0; false
    // when the field also has to be kept by the scripts. get: adds the value with Scr_Add...
    bool (*setObjectField)(uint32_t classnum, int32_t entnum, int32_t offset);
    void (*getObjectField)(uint32_t classnum, int32_t entnum, int32_t offset);

    // Animation trees: src/xanim. Its XAnim_s is another struct than the base's, so nobody here looks into it.
    XAnim_s *(*createAnims)(const char *name, uint32_t size, void *(*alloc)(int size));
    void (*blendAnim)(XAnim_s *anims, uint32_t index, const char *name, uint32_t children, uint32_t count, uint32_t flags);
    void (*createAnim)(XAnim_s *anims, uint32_t index, const char *name);
    void (*setupSyncNodes)(XAnim_s *anims);
    const char *(*animDebugName)(const XAnim_s *anims, uint32_t index);
    XAnim_s *(*getTreeAnims)(const XAnimTree_s *tree);
    const char *(*animTreeName)(const XAnim_s *anims);
};
extern ScrHost scr_host;

XAnim_s *Scr_CreateAnims(const char *name, uint32_t size, void *(__cdecl *alloc)(int));
void Scr_BlendAnim(XAnim_s *anims, uint32_t index, const char *name, uint32_t children, uint32_t count, uint32_t flags);
void Scr_CreateAnim(XAnim_s *anims, uint32_t index, const char *name);
void Scr_SetupSyncNodes(XAnim_s *anims);
char *Scr_AnimDebugName(const XAnim_s *anims, uint32_t index);
