#include "xanim.h"

#include "anim_player.h"
#include "database/zone/zone_registry.h"
#include "database/zone/zone_stream.h"
#include "dobj.h"
#include "xanim_math.h"
#include "xmodel.h"

#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <unordered_map>

namespace qos
{

using namespace anim_math;

constexpr float MIN_WEIGHT = 0.001f;            // flt_10575F34
constexpr float NEARLY_ONE = 0.99999988f;       // the last time of an animation that does not loop
constexpr int CON_CHANNEL_ANIM = 19;

XAnimHooks g_xanimHooks;
XAnimInfo g_xAnimInfo[MAX_XANIM_INFO];

static std::mutex s_infoMutex; // the DLL's critical section 0x114DACB8
static uint32_t s_infoUsage;
static XAnimNotify_s s_notifyList[MAX_NOTIFYLIST];
static int32_t s_notifyListSize;
static uint16_t s_endNotetrackName;
static bool s_developer;

// ---- hooks ----

static void XAnim_VPrint(void (*print)(int, const char *), int channel, const char *fmt, va_list args)
{
    char text[4096];
    vsnprintf(text, sizeof(text), fmt, args);
    if (print)
        print(channel, text);
    else
        fputs(text, stdout);
}

void XAnim_Print(int channel, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    XAnim_VPrint(g_xanimHooks.print, channel, fmt, args);
    va_end(args);
}

void XAnim_PrintWarning(int channel, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    XAnim_VPrint(g_xanimHooks.printWarning ? g_xanimHooks.printWarning : g_xanimHooks.print, channel, fmt, args);
    va_end(args);
}

void XAnim_Error(const char *fmt, ...)
{
    char text[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    if (g_xanimHooks.error)
        g_xanimHooks.error(text);
    fprintf(stderr, "animation error: %s\n", text);
    abort();
}

const char *XAnim_ScriptString(uint32_t string)
{
    if (!string)
        return nullptr;
    return g_xanimHooks.scriptString ? g_xanimHooks.scriptString(string) : Zone_ScriptString(string);
}

static uint32_t XAnim_InternString(const char *text)
{
    return g_xanimHooks.internString ? g_xanimHooks.internString(text) : Zone_InternString(text);
}

static void XAnim_AddRefToString(uint32_t string)
{
    if (string && g_xanimHooks.addRefToString)
        g_xanimHooks.addRefToString(string);
}

static void XAnim_RemoveRefToString(uint32_t string)
{
    if (string && g_xanimHooks.removeRefToString)
        g_xanimHooks.removeRefToString(string);
}

XAnimParts *XAnimFindData(const char *name)
{
    if (g_xanimHooks.findAnim)
        return g_xanimHooks.findAnim(name);
    return DB_FindXAsset<XAnimParts>(ASSET_TYPE_XANIMPARTS, name);
}

static bool XAnimIsDefault(const char *name)
{
    if (g_xanimHooks.isDefaultAnim)
        return g_xanimHooks.isDefaultAnim(name);
    return DB_IsXAssetDefault(ASSET_TYPE_XANIMPARTS, name);
}

// ---- counted blobs ----

struct XAnimBlob
{
    std::string data;
    uint32_t refCount;
};

static std::mutex s_blobMutex;
static XAnimBlob *s_blobs[0x10000]; // handle 0 is not used; a blob does not move while it is held
static uint32_t s_blobCount;
static uint32_t s_nextBlob = 1;

static std::unordered_map<std::string, uint16_t> &XAnim_BlobTable()
{
    static std::unordered_map<std::string, uint16_t> table;
    return table;
}

uint16_t XAnim_InternBlob(const void *data, uint32_t size)
{
    std::string key((const char *)data, size);
    std::lock_guard lock(s_blobMutex);
    auto &table = XAnim_BlobTable();
    const auto found = table.find(key);
    if (found != table.end())
    {
        ++s_blobs[found->second]->refCount;
        return found->second;
    }
    if (s_blobCount >= 0xFFFF)
        XAnim_Error("exceeded maximum number of animation part maps");
    while (!s_nextBlob || s_blobs[s_nextBlob])
        s_nextBlob = (s_nextBlob + 1) & 0xFFFF;
    const uint16_t handle = (uint16_t)s_nextBlob;
    s_blobs[handle] = new XAnimBlob{key, 1};
    table.emplace(std::move(key), handle);
    ++s_blobCount;
    return handle;
}

void XAnim_AddRefToBlob(uint32_t handle)
{
    if (!handle)
        return;
    std::lock_guard lock(s_blobMutex);
    assert(s_blobs[handle]);
    ++s_blobs[handle]->refCount;
}

void XAnim_ReleaseBlob(uint32_t handle)
{
    if (!handle)
        return;
    std::lock_guard lock(s_blobMutex);
    XAnimBlob *blob = s_blobs[handle];
    assert(blob && blob->refCount);
    if (--blob->refCount)
        return;
    XAnim_BlobTable().erase(blob->data);
    s_blobs[handle] = nullptr;
    delete blob;
    --s_blobCount;
}

const void *XAnim_GetBlob(uint32_t handle)
{
    if (!handle)
        return nullptr;
    assert(handle < 0x10000 && s_blobs[handle]);
    return s_blobs[handle]->data.data();
}

uint32_t XAnim_GetBlobCount()
{
    return s_blobCount;
}

// ---- start and end ----

// jb_mp_s: 0x1034DC10
void XAnimInit()
{
    memset(g_xAnimInfo, 0, sizeof(g_xAnimInfo));
    // Info 0 is the head of the ring of free infos.
    for (uint32_t i = 0; i < MAX_XANIM_INFO; ++i)
    {
        g_xAnimInfo[i].prev = (uint16_t)((i + MAX_XANIM_INFO - 1) % MAX_XANIM_INFO);
        g_xAnimInfo[i].next = (uint16_t)((i + 1) % MAX_XANIM_INFO);
    }
    s_infoUsage = 0;
    s_notifyListSize = 0;
    s_endNotetrackName = (uint16_t)XAnim_InternString("end");
    s_developer = g_xanimHooks.developer;
}

void XAnimShutdown()
{
    XAnim_RemoveRefToString(s_endNotetrackName);
    s_endNotetrackName = 0;
}

uint32_t XAnimGetInfoUsage()
{
    return s_infoUsage;
}

// ---- building the trees ----

static const char *XAnimCopyName(const char *name)
{
    // Only with the developer dvar. XAnimFreeList gives them back.
    return _strdup(name);
}

// jb_mp_s: 0x1034D780
XAnim_s *XAnimCreateAnims(const char *debugName, uint32_t size, XAnimAllocFn alloc)
{
    // The DLL also lists anims that are on the hunk, to clear them with it; here the owner calls XAnimFreeList.
    const size_t bytes = offsetof(XAnim_s, entries) + size * sizeof(XAnimEntry);
    XAnim_s *anims = (XAnim_s *)alloc(bytes);
    memset(anims, 0, bytes);
    anims->size = size;
    if (s_developer)
    {
        anims->debugName = XAnimCopyName(debugName);
        anims->debugAnimNames = (const char **)calloc(size, sizeof(const char *));
    }
    return anims;
}

// jb_mp_s: 0x1034D930
void XAnimCreate(XAnim_s *anims, uint32_t animIndex, const char *name)
{
    assert(animIndex < anims->size);
    XAnimEntry *anim = &anims->entries[animIndex];
    anim->parts = XAnimFindData(name);
    anim->hasParts = 1;
    anim->numAnims = 0;
    if (anims->debugAnimNames)
        anims->debugAnimNames[animIndex] = XAnimCopyName(name);
}

// jb_mp_s: 0x1034D840
void XAnimBlend(XAnim_s *anims, uint32_t animIndex, const char *name, uint32_t children, uint32_t num, uint32_t flags)
{
    assert(animIndex < anims->size && children + num <= anims->size);
    XAnimEntry *anim = &anims->entries[animIndex];
    anim->numAnims = (uint16_t)num;
    anim->animParent.flags = (uint16_t)flags;
    anim->animParent.children = (uint16_t)children;
    for (uint32_t i = 0; i < num; ++i)
        anims->entries[children + i].parent = (uint16_t)animIndex;
    if (IsNodeAdditive(anim))
    {
        for (uint32_t parent = anim->parent; parent; parent = anims->entries[parent].parent)
        {
            if (IsNodeAdditive(&anims->entries[parent]))
                XAnim_Error("Do not nest additives");
        }
    }
    if (anims->debugAnimNames)
        anims->debugAnimNames[animIndex] = XAnimCopyName(name);
}

// jb_mp_s: 0x103500A0
static void XAnimFillInSyncNodes_r(XAnim_s *anims, uint32_t animIndex, bool loop)
{
    XAnimEntry *anim = &anims->entries[animIndex];
    if (IsLeafNode(anim))
    {
        if (anim->parts->bLoop == loop)
            return;
        if (XAnimIsDefault(anim->parts->name))
        {
            anim->parts = XAnimFindData("void_loop");
            if (!anim->parts)
                XAnim_Error("Cannot find 'xanim/%s'.\nThis is a default xanim file that you should have.\n", "void_loop");
        }
        else if (loop)
        {
            XAnim_Error("animation '%s' in '%s' cannot be sync looping and nonlooping",
                        XAnimGetAnimDebugName(anims, animIndex), anims->debugName ? anims->debugName : "");
        }
        else
        {
            XAnim_Error("animation '%s' in '%s' cannot be sync nonlooping and looping",
                        XAnimGetAnimDebugName(anims, animIndex), anims->debugName ? anims->debugName : "");
        }
        return;
    }
    if (anim->animParent.flags & (XANIM_LOOP_SYNC_TIME | XANIM_NONLOOP_SYNC_TIME))
    {
        int32_t count = 0;
        do
        {
            ++count;
            anim = &anims->entries[anim->animParent.children];
        } while (!IsLeafNode(anim));
        XAnim_Error("duplicate specification of animation sync in '%s', %d nodes above '%s'",
                    anims->debugName ? anims->debugName : "", count, XAnimGetAnimDebugName(anims, animIndex));
    }
    anim->animParent.flags |= loop ? XANIM_LOOP_SYNC_TIME : XANIM_NONLOOP_SYNC_TIME;
    const uint32_t numAnims = anim->numAnims;
    for (uint32_t i = 0; i < numAnims; ++i)
        XAnimFillInSyncNodes_r(anims, anim->animParent.children + i, loop);
}

// jb_mp_s: 0x10350210
static void XAnimSetupSyncNodes_r(XAnim_s *anims, uint32_t animIndex)
{
    XAnimEntry *anim = &anims->entries[animIndex];
    if (IsLeafNode(anim))
        return;
    const uint32_t numAnims = anim->numAnims;
    const uint32_t sync = anim->animParent.flags & (XANIM_LOOP_SYNC_TIME | XANIM_NONLOOP_SYNC_TIME);
    if (sync)
    {
        if (sync == (XANIM_LOOP_SYNC_TIME | XANIM_NONLOOP_SYNC_TIME))
            XAnim_Error("animation cannot be sync looping and sync nonlooping");
        anim->animParent.flags |= XANIM_SYNC_ROOT;
        for (uint32_t i = 0; i < numAnims; ++i)
            XAnimFillInSyncNodes_r(anims, anim->animParent.children + i, sync == XANIM_LOOP_SYNC_TIME);
    }
    else
    {
        for (uint32_t i = 0; i < numAnims; ++i)
            XAnimSetupSyncNodes_r(anims, anim->animParent.children + i);
    }
}

void XAnimSetupSyncNodes(XAnim_s *anims)
{
    XAnimSetupSyncNodes_r(anims, 0);
}

// jb_mp_s: 0x1034A980
void XAnimFreeList(XAnim_s *anims)
{
    free((void *)anims->debugName);
    anims->debugName = nullptr;
    if (anims->debugAnimNames)
    {
        for (uint32_t i = 0; i < anims->size; ++i)
            free((void *)anims->debugAnimNames[i]);
        free(anims->debugAnimNames);
        anims->debugAnimNames = nullptr;
    }
}

XAnimTree_s *XAnimCreateTree(XAnim_s *anims, XAnimAllocFn alloc)
{
    XAnimTree_s *tree = (XAnimTree_s *)alloc(sizeof(XAnimTree_s));
    memset(tree, 0, sizeof(*tree));
    tree->anims = anims;
    return tree;
}

void XAnimFreeTree(XAnimTree_s *tree, XAnimFreeFn free)
{
    XAnimClearTree(tree);
    if (free)
        free(tree, sizeof(XAnimTree_s));
}

// ---- infos ----

static void XAnimClearServerNotify(XAnimInfo *info)
{
    if (info->notifyName)
    {
        XAnim_RemoveRefToString(info->notifyName);
        info->notifyName = 0;
    }
    info->notifyIndex = -1;
}

static void XAnimInitInfo(XAnimInfo *info)
{
    memset(&info->state, 0, sizeof(info->state));
    info->notifyIndex = -1;
    info->notifyName = 0;
    info->notifyChild = 0;
    info->notifyType = 0;
}

// Puts a new info among its siblings, which are ordered by animIndex: before the ones that are equal, or after them.
// jb_mp_s: 0x1034A2F0
static uint32_t XAnimAllocInfoWithParent(XAnimTree_s *tree, uint32_t animToModel, uint32_t animIndex,
                                         uint32_t parentInfoIndex, bool after)
{
    uint32_t infoIndex;
    {
        std::lock_guard lock(s_infoMutex);
        infoIndex = g_xAnimInfo[0].next;
        if (infoIndex)
        {
            const uint16_t nextFree = g_xAnimInfo[infoIndex].next;
            g_xAnimInfo[0].next = nextFree;
            g_xAnimInfo[nextFree].prev = 0;
            ++s_infoUsage;
        }
    }
    if (!infoIndex)
        XAnim_Error("exceeded maximum number of anim info");

    uint16_t *head = parentInfoIndex ? &g_xAnimInfo[parentInfoIndex].children : &tree->children;
    uint32_t prev = 0;
    uint32_t next = *head;
    while (next && (after ? g_xAnimInfo[next].animIndex <= animIndex : g_xAnimInfo[next].animIndex < animIndex))
    {
        prev = next;
        next = g_xAnimInfo[next].next;
    }

    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    info->animIndex = (uint16_t)animIndex;
    info->prev = (uint16_t)prev;
    info->next = (uint16_t)next;
    info->children = 0;
    info->parent = (uint16_t)parentInfoIndex;
    info->animToModel = (uint16_t)animToModel;
    info->parts = nullptr;
    const XAnimEntry *anim = &tree->anims->entries[animIndex];
    if (IsLeafNode(anim))
        info->parts = anim->parts;
    else
        info->animParent = anim->animParent;
    if (next)
        g_xAnimInfo[next].prev = (uint16_t)infoIndex;
    if (prev)
        g_xAnimInfo[prev].next = (uint16_t)infoIndex;
    else
        *head = (uint16_t)infoIndex;
    return infoIndex;
}

// jb_mp_s: 0x1034E040
static void XAnimFreeInfo(XAnimTree_s *tree, uint32_t infoIndex)
{
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    if (info->animToModel)
    {
        XAnim_ReleaseBlob(info->animToModel);
        info->animToModel = 0;
    }
    else
    {
        while (info->children)
            XAnimFreeInfo(tree, info->children);
    }
    const uint16_t prev = info->prev;
    const uint16_t next = info->next;
    if (prev)
        g_xAnimInfo[prev].next = next;
    else if (info->parent)
        g_xAnimInfo[info->parent].children = next;
    else
        tree->children = next;
    if (next)
        g_xAnimInfo[next].prev = prev;
    XAnimClearServerNotify(info);
    info->prev = 0;

    std::lock_guard lock(s_infoMutex);
    info->next = g_xAnimInfo[0].next;
    g_xAnimInfo[g_xAnimInfo[0].next].prev = (uint16_t)infoIndex;
    g_xAnimInfo[0].next = (uint16_t)infoIndex;
    --s_infoUsage;
}

void XAnimClearTree(XAnimTree_s *tree)
{
    if (tree->children)
        XAnimFreeInfo(tree, tree->children);
}

// jb_mp_s: 0x1034A9F0
static void XAnimCloneAnimInfo(const XAnimInfo *from, XAnimInfo *to)
{
    to->state = from->state;
    to->notifyChild = from->notifyChild;
    to->notifyIndex = from->notifyIndex;
    to->notifyName = from->notifyName;
    to->notifyType = from->notifyType;
    XAnim_AddRefToString(to->notifyName);
}

// jb_mp_s: 0x1034B140
static void XAnimCloneAnimTree_r(XAnimTree_s *to, uint32_t fromInfoIndex, uint32_t toParentInfoIndex)
{
    const XAnimInfo *from = &g_xAnimInfo[fromInfoIndex];
    XAnim_AddRefToBlob(from->animToModel);
    const uint32_t toInfoIndex =
        XAnimAllocInfoWithParent(to, from->animToModel, from->animIndex, toParentInfoIndex, true);
    XAnimCloneAnimInfo(from, &g_xAnimInfo[toInfoIndex]);
    for (uint32_t child = from->children; child; child = g_xAnimInfo[child].next)
        XAnimCloneAnimTree_r(to, child, toInfoIndex);
}

// jb_mp_s: 0x1034E1C0
void XAnimCloneAnimTree(const XAnimTree_s *from, XAnimTree_s *to)
{
    XAnimClearTree(to);
    if (from->children)
        XAnimCloneAnimTree_r(to, from->children, 0);
}

// The info of an animation at or below infoIndex; nodes that are fading out behind a restarted copy are skipped.
// jb_mp_s: 0x1034A500
static uint32_t XAnimGetInfoIndex_r(uint32_t animIndex, uint32_t infoIndex)
{
    const XAnimInfo *info = &g_xAnimInfo[infoIndex];
    if (info->animIndex == animIndex)
        return infoIndex;
    uint32_t lastAnimIndex = 0;
    for (uint32_t child = info->children; child; child = g_xAnimInfo[child].next)
    {
        const uint32_t childAnimIndex = g_xAnimInfo[child].animIndex;
        if (childAnimIndex != lastAnimIndex)
        {
            const uint32_t found = XAnimGetInfoIndex_r(animIndex, child);
            if (found)
                return found;
            lastAnimIndex = childAnimIndex;
        }
    }
    return 0;
}

uint32_t XAnimGetInfoIndex(const XAnimTree_s *tree, uint32_t animIndex)
{
    return tree->children ? XAnimGetInfoIndex_r(animIndex, tree->children) : 0;
}

// jb_mp_s: 0x1034AB60
static uint32_t XAnimEnsureGoalWeightParent(DObj_s *obj, uint32_t animIndex)
{
    XAnimTree_s *tree = obj->tree;
    if (!animIndex)
    {
        if (tree->children)
            return tree->children;
        const uint32_t infoIndex = XAnimAllocInfoWithParent(tree, 0, 0, 0, false);
        XAnimInfo *info = &g_xAnimInfo[infoIndex];
        XAnimInitInfo(info);
        info->state.goalWeight = 1.0f;
        info->state.weight = 1.0f;
        info->state.goalTime = 0.0f;
        info->state.rate = 1.0f;
        return infoIndex;
    }
    const uint32_t parentInfoIndex = XAnimEnsureGoalWeightParent(obj, tree->anims->entries[animIndex].parent);
    for (uint32_t i = g_xAnimInfo[parentInfoIndex].children; i; i = g_xAnimInfo[i].next)
    {
        if (g_xAnimInfo[i].animIndex == animIndex)
            return i;
    }
    const uint32_t infoIndex = XAnimAllocInfoWithParent(tree, 0, animIndex, parentInfoIndex, false);
    XAnimInitInfo(&g_xAnimInfo[infoIndex]);
    return infoIndex;
}

// jb_mp_s: 0x1034DAC0
static uint32_t XAnimAllocInfoIndex(DObj_s *obj, uint32_t animIndex)
{
    XAnimTree_s *tree = obj->tree;
    if (!animIndex)
        return XAnimAllocInfoWithParent(tree, 0, 0, 0, false);
    const XAnimEntry *anim = &tree->anims->entries[animIndex];
    const uint32_t parentInfoIndex = XAnimEnsureGoalWeightParent(obj, anim->parent);
    uint32_t animToModel = 0;
    if (IsLeafNode(anim))
    {
        XModelNameMap modelMap[XANIM_MODEL_MAP_SIZE];
        XAnimInitModelMap(obj->models, obj->numModels, modelMap);
        animToModel = XAnimGetAnimMap(anim->parts, modelMap);
    }
    return XAnimAllocInfoWithParent(tree, animToModel, animIndex, parentInfoIndex, false);
}

// ---- which bone is which part ----

// jb_mp_s: 0x1034A8D0
void XAnimInitModelMap(XModel *const *models, uint32_t numModels, XModelNameMap *modelMap)
{
    memset(modelMap, 0, XANIM_MODEL_MAP_SIZE * sizeof(XModelNameMap));
    uint16_t boneIndex = 0;
    for (uint32_t i = 0; i < numModels; ++i)
    {
        const XModel *model = models[i];
        for (uint32_t bone = 0; bone < model->numBones; ++bone, ++boneIndex)
        {
            const uint16_t name = model->boneNames[bone];
            uint32_t hash = name & (XANIM_MODEL_MAP_SIZE - 1);
            while (modelMap[hash].name)
                hash = (hash + 1) & (XANIM_MODEL_MAP_SIZE - 1);
            modelMap[hash].name = name;
            modelMap[hash].index = boneIndex;
        }
    }
}

// jb_mp_s: 0x1034D9B0
uint16_t XAnimGetAnimMap(const XAnimParts *parts, const XModelNameMap *modelMap)
{
    struct
    {
        uint32_t partBits[DOBJ_MAX_PART_BITS];
        uint8_t boneCount;
        uint8_t boneIndex[256];
    } animToModel = {};
    static_assert(offsetof(decltype(animToModel), boneIndex) == XANIM_TO_XMODEL_HEADER);

    const uint32_t boneCount = parts->boneCount[PART_TYPE_ALL];
    for (uint32_t part = 0; part < boneCount; ++part)
    {
        const uint16_t name = parts->names[part];
        uint32_t hash = name & (XANIM_MODEL_MAP_SIZE - 1);
        while (modelMap[hash].name && modelMap[hash].name != name)
            hash = (hash + 1) & (XANIM_MODEL_MAP_SIZE - 1);
        if (modelMap[hash].name)
        {
            const uint16_t boneIndex = modelMap[hash].index;
            animToModel.boneIndex[part] = (uint8_t)boneIndex;
            PartBits_Set(animToModel.partBits, boneIndex);
        }
        else
        {
            animToModel.boneIndex[part] = PART_NOT_IN_MODEL;
        }
    }
    animToModel.boneCount = (uint8_t)boneCount;
    return XAnim_InternBlob(&animToModel, boneCount + XANIM_TO_XMODEL_HEADER);
}

// jb_mp_s: 0x1034DFD0, 0x1034DB50
static void XAnimResetAnimMap_r(const XModelNameMap *modelMap, uint32_t infoIndex)
{
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    if (info->animToModel)
    {
        const uint16_t oldMap = info->animToModel;
        info->animToModel = XAnimGetAnimMap(info->parts, modelMap);
        XAnim_ReleaseBlob(oldMap);
        return;
    }
    for (uint32_t child = info->children; child; child = g_xAnimInfo[child].next)
        XAnimResetAnimMap_r(modelMap, child);
}

// jb_mp_s: 0x1034E580
void XAnimResetAnimMap(const DObj_s *obj, uint32_t infoIndex)
{
    XModelNameMap modelMap[XANIM_MODEL_MAP_SIZE];
    XAnimInitModelMap(obj->models, obj->numModels, modelMap);
    XAnimResetAnimMap_r(modelMap, infoIndex);
}

// ---- questions about animations ----

const char *XAnimGetAnimName(const XAnim_s *anims, uint32_t animIndex)
{
    const XAnimEntry *anim = &anims->entries[animIndex];
    return IsLeafNode(anim) ? anim->parts->name : "";
}

// jb_mp_s: 0x1034D070
const char *XAnimGetAnimDebugName(const XAnim_s *anims, uint32_t animIndex)
{
    static thread_local char text[256];
    const XAnimEntry *anim = &anims->entries[animIndex];
    if (anims->debugAnimNames)
    {
        const char *name = anims->debugAnimNames[animIndex];
        if (!IsLeafNode(anim) || !XAnimIsDefault(anim->parts->name))
            return name ? name : "";
        snprintf(text, sizeof(text), "^3%s (missing)", name);
        return text;
    }
    if (IsLeafNode(anim))
        return anim->parts->name;
    snprintf(text, sizeof(text), "%i", animIndex);
    return text;
}

int32_t XAnimGetNumChildren(const XAnim_s *anims, uint32_t animIndex)
{
    return anims->entries[animIndex].numAnims;
}

uint32_t XAnimGetChildAt(const XAnim_s *anims, uint32_t animIndex, uint32_t childIndex)
{
    return anims->entries[animIndex].animParent.children + childIndex;
}

bool XAnimIsPrimitive(const XAnim_s *anims, uint32_t animIndex)
{
    return IsLeafNode(&anims->entries[animIndex]);
}

// jb_mp_s: 0x1034AA60
bool XAnimIsLooped(const XAnim_s *anims, uint32_t animIndex)
{
    const XAnimEntry *anim = &anims->entries[animIndex];
    if (IsLeafNode(anim))
        return anim->parts->bLoop;
    return (anim->animParent.flags & XANIM_LOOP_SYNC_TIME) != 0;
}

bool XAnimHasTime(const XAnim_s *anims, uint32_t animIndex)
{
    const XAnimEntry *anim = &anims->entries[animIndex];
    return IsLeafNode(anim) || (anim->animParent.flags & (XANIM_LOOP_SYNC_TIME | XANIM_NONLOOP_SYNC_TIME)) != 0;
}

// jb_mp_s: 0x1034A2A0
bool XAnimNotetrackExists(const XAnim_s *anims, uint32_t animIndex, uint32_t name)
{
    const XAnimParts *parts = anims->entries[animIndex].parts;
    if (!parts->notify)
        return false;
    for (uint32_t i = 0; i < parts->notifyCount; ++i)
    {
        if (parts->notify[i].name == name)
            return true;
    }
    return false;
}

// jb_mp_s: 0x1034E1F0
void XAnimAddNotetrackTimesToScriptArray(const XAnim_s *anims, uint32_t animIndex, uint32_t name)
{
    const XAnimParts *parts = anims->entries[animIndex].parts;
    if (!parts->notify)
        return;
    for (uint32_t i = 0; i < parts->notifyCount; ++i)
    {
        if (parts->notify[i].name == name && g_xanimHooks.addNotetrackTime)
            g_xanimHooks.addNotetrackTime(parts->notify[i].time);
    }
}

float XAnimGetLength(const XAnim_s *anims, uint32_t animIndex)
{
    const XAnimParts *parts = anims->entries[animIndex].parts;
    return (float)parts->numframes / parts->framerate;
}

int32_t XAnimGetLengthMsec(const XAnim_s *anims, uint32_t animIndex)
{
    return (int32_t)(XAnimGetLength(anims, animIndex) * 1000.0f);
}

// jb_mp_s: 0x1034C240
int32_t XAnimGetLengthMsec(const char *name)
{
    const XAnimParts *parts = XAnimFindData(name);
    return (int32_t)((double)parts->numframes / parts->framerate * 1000.0);
}

// ---- what plays ----

// jb_mp_s: 0x1034B310
float XAnimGetTime(const XAnimTree_s *tree, uint32_t animIndex)
{
    const uint32_t infoIndex = XAnimGetInfoIndex(tree, animIndex);
    return infoIndex ? g_xAnimInfo[infoIndex].state.currentAnimTime : 0.0f;
}

// jb_mp_s: 0x1034B2D0
float XAnimGetWeight(const XAnimTree_s *tree, uint32_t animIndex)
{
    const uint32_t infoIndex = XAnimGetInfoIndex(tree, animIndex);
    return infoIndex ? g_xAnimInfo[infoIndex].state.weight : 0.0f;
}

// jb_mp_s: 0x1034B260
bool XAnimHasFinished(const XAnimTree_s *tree, uint32_t animIndex)
{
    const uint32_t infoIndex = XAnimGetInfoIndex(tree, animIndex);
    if (!infoIndex)
        return true;
    const XAnimState &state = g_xAnimInfo[infoIndex].state;
    return state.oldTime > state.currentAnimTime || state.currentAnimTime == 1.0f ||
           state.cycleCount > state.oldCycleCount;
}

// jb_mp_s: 0x1034B210
void XAnimSetTime(XAnimTree_s *tree, uint32_t animIndex, float time)
{
    const uint32_t infoIndex = XAnimGetInfoIndex(tree, animIndex);
    if (!infoIndex)
        return;
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    info->state.currentAnimTime = time;
    info->state.cycleCount = 0;
    info->state.oldTime = time;
    info->state.oldCycleCount = 0;
    info->notifyIndex = -1;
}

void XAnimSetAnimRate(XAnimTree_s *tree, uint32_t animIndex, float rate)
{
    const uint32_t infoIndex = XAnimGetInfoIndex(tree, animIndex);
    if (infoIndex)
        g_xAnimInfo[infoIndex].state.rate = rate;
}

// jb_mp_s: 0x1034DF30
static void XAnimClearGoalWeightInternal(uint32_t infoIndex, float blendTime, bool forceBlendTime)
{
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    if (info->state.goalWeight != 0.0f || forceBlendTime)
        info->state.goalTime = blendTime;
    else if (blendTime - info->state.goalTime < 0.0f)
        info->state.goalTime = blendTime;
    info->state.goalWeight = 0.0f;
    if (blendTime == 0.0f)
    {
        info->state.weight = 0.0f;
        info->state.instantWeightChange = true;
    }
    XAnimClearServerNotify(info);
}

// jb_mp_s: 0x1034E430
static void XAnimClearTreeGoalWeightsInternal(uint32_t infoIndex, float blendTime, bool forceBlendTime)
{
    XAnimClearGoalWeightInternal(infoIndex, blendTime, forceBlendTime);
    uint32_t lastAnimIndex = 0;
    for (uint32_t child = g_xAnimInfo[infoIndex].children; child; child = g_xAnimInfo[child].next)
    {
        XAnimClearTreeGoalWeightsInternal(child, blendTime,
                                          forceBlendTime && lastAnimIndex != g_xAnimInfo[child].animIndex);
        lastAnimIndex = g_xAnimInfo[child].animIndex;
    }
}

// jb_mp_s: 0x1034E4D0
void XAnimClearGoalWeight(XAnimTree_s *tree, uint32_t animIndex, float blendTime)
{
    const uint32_t infoIndex = XAnimGetInfoIndex(tree, animIndex);
    if (infoIndex)
        XAnimClearGoalWeightInternal(infoIndex, blendTime, false);
}

// jb_mp_s: 0x1034EC10
void XAnimClearTreeGoalWeights(XAnimTree_s *tree, uint32_t animIndex, float blendTime)
{
    const uint32_t infoIndex = XAnimGetInfoIndex(tree, animIndex);
    if (infoIndex)
        XAnimClearTreeGoalWeightsInternal(infoIndex, blendTime, true);
}

// jb_mp_s: 0x1034F280
void XAnimClearTreeGoalWeightsStrict(XAnimTree_s *tree, uint32_t animIndex, float blendTime)
{
    const XAnimEntry *anim = &tree->anims->entries[animIndex];
    for (uint32_t i = 0; i < anim->numAnims; ++i)
        XAnimClearTreeGoalWeights(tree, anim->animParent.children + i, blendTime);
}

// Fades out the siblings of infoIndex, in the time its own weight needs.
// jb_mp_s: 0x1034E2A0
static void XAnimClearGoalWeightKnobInternal(XAnimTree_s *tree, uint32_t infoIndex, float goalWeight, float goalTime)
{
    const uint32_t parent = g_xAnimInfo[infoIndex].parent;
    const uint32_t firstChild = parent ? g_xAnimInfo[parent].children : tree->children;
    float largestWeightDiff = 0.0f;
    for (uint32_t child = firstChild; child; child = g_xAnimInfo[child].next)
    {
        float diff = g_xAnimInfo[child].state.weight;
        if (child == infoIndex)
            diff = fabsf(goalWeight - diff);
        if (largestWeightDiff - diff < 0.0f)
            largestWeightDiff = diff;
    }
    const float blendTime = largestWeightDiff * goalTime;
    for (uint32_t child = firstChild; child; child = g_xAnimInfo[child].next)
    {
        if (child != infoIndex)
            XAnimClearGoalWeightInternal(child, blendTime, false);
    }
}

// jb_mp_s: 0x1034ADC0
static void XAnimResetTimeInternal(XAnimInfo *info)
{
    info->state.currentAnimTime = 0.0f;
    info->state.cycleCount = 0;
    info->state.oldTime = 0.0f;
    info->state.oldCycleCount = 0;
    info->notifyIndex = -1;
}

static void XAnimResetTime(uint32_t infoIndex)
{
    XAnimResetTimeInternal(&g_xAnimInfo[infoIndex]);
    for (uint32_t child = g_xAnimInfo[infoIndex].children; child; child = g_xAnimInfo[child].next)
        XAnimResetTime(child);
}

// jb_mp_s: 0x1034ACF0
static uint32_t XAnimCloneInitTime(XAnimTree_s *tree, uint32_t infoIndex, uint32_t parentIndex)
{
    const XAnimInfo *from = &g_xAnimInfo[infoIndex];
    XAnim_AddRefToBlob(from->animToModel);
    const uint32_t toInfoIndex =
        XAnimAllocInfoWithParent(tree, from->animToModel, from->animIndex, parentIndex, false);
    XAnimInfo *to = &g_xAnimInfo[toInfoIndex];
    XAnimCloneAnimInfo(from, to);
    XAnimResetTimeInternal(to);
    to->state.weight = 0.0f;
    to->state.instantWeightChange = true;
    for (uint32_t child = from->children; child; child = g_xAnimInfo[child].next)
        XAnimCloneInitTime(tree, child, toInfoIndex);
    return toInfoIndex;
}

// Starts an animation again. While it is visible, a copy starts and the old one fades out behind it.
// jb_mp_s: 0x1034E5C0
static uint32_t XAnimInitTime(XAnimTree_s *tree, uint32_t infoIndex, float goalTime)
{
    const XAnimState &state = g_xAnimInfo[infoIndex].state;
    if (state.currentAnimTime == 0.0f && !state.cycleCount)
        return infoIndex;
    if (state.cycleCount != state.oldCycleCount)
        return infoIndex;
    if (goalTime == 0.0f || state.weight == 0.0f)
    {
        XAnimResetTime(infoIndex);
        return infoIndex;
    }
    const uint32_t toInfoIndex = XAnimCloneInitTime(tree, infoIndex, g_xAnimInfo[infoIndex].parent);
    XAnimClearTreeGoalWeightsInternal(infoIndex, goalTime, true);
    return toInfoIndex;
}

// jb_mp_s: 0x1034E990
static uint32_t XAnimRestart(XAnimTree_s *tree, uint32_t infoIndex, float goalTime)
{
    const uint32_t animIndex = g_xAnimInfo[infoIndex].animIndex;
    for (uint32_t i = infoIndex; i; i = g_xAnimInfo[i].parent)
    {
        const XAnimEntry *anim = &tree->anims->entries[g_xAnimInfo[i].animIndex];
        if (!IsLeafNode(anim) && (anim->animParent.flags & XANIM_SYNC_ROOT) != 0)
        {
            XAnimInitTime(tree, i, goalTime);
            return XAnimGetInfoIndex(tree, animIndex);
        }
    }
    if (g_xAnimInfo[infoIndex].animToModel)
        return XAnimInitTime(tree, infoIndex, goalTime);
    return infoIndex;
}

// jb_mp_s: 0x1034AAC0
static uint32_t XAnimGetDescendantWithGreatestWeight(uint32_t infoIndex)
{
    const XAnimInfo *info = &g_xAnimInfo[infoIndex];
    if (info->animToModel)
        return info->animIndex;
    uint32_t result = 0;
    float bestWeight = 0.0f;
    for (uint32_t child = info->children; child; child = g_xAnimInfo[child].next)
    {
        const float goalWeight = g_xAnimInfo[child].state.goalWeight;
        if (bestWeight < goalWeight)
        {
            const uint32_t test = XAnimGetDescendantWithGreatestWeight(child);
            if (test)
            {
                bestWeight = goalWeight;
                result = test;
            }
        }
    }
    return result;
}

// jb_mp_s: 0x1034DCB0
static int32_t XAnimSetGoalWeightNode(uint32_t infoIndex, float goalWeight, float goalTime, float rate,
                                      uint32_t notifyName, uint32_t notifyType)
{
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    XAnimState &state = info->state;
    XAnimClearServerNotify(info);
    if (!info->animIndex)
    {
        goalWeight = 1.0f;
        goalTime = 0.0f;
        rate = 1.0f;
    }
    if (goalTime == 0.0f)
    {
        state.weight = goalWeight;
        state.goalTime = 0.0f;
        state.instantWeightChange = true;
    }
    else
    {
        if (state.weight == 0.0f)
            state.weight = goalWeight * MIN_WEIGHT;
        const float weightDiff = state.weight - goalWeight;
        if (weightDiff == 0.0f || (state.goalWeight - goalWeight) * weightDiff > 0.0f)
            state.goalTime = goalTime;
        else if (goalTime - state.goalTime < 0.0f)
            state.goalTime = goalTime;
        if (goalWeight != 0.0f)
        {
            float needed;
            if (goalWeight >= state.weight)
                needed = (goalWeight - state.weight) / goalWeight * goalTime;
            else
                needed = weightDiff / state.weight * goalTime;
            if (state.goalTime - needed < 0.0f)
                state.goalTime = needed;
        }
    }
    state.goalWeight = goalWeight;
    state.rate = rate;
    info->notifyName = (uint16_t)notifyName;
    XAnim_AddRefToString(notifyName);
    info->notifyType = (uint16_t)notifyType;
    info->notifyChild = 0;
    if (notifyName && !info->animToModel &&
        (info->animParent.flags & (XANIM_LOOP_SYNC_TIME | XANIM_NONLOOP_SYNC_TIME)) != 0)
    {
        info->notifyChild = (uint16_t)XAnimGetDescendantWithGreatestWeight(infoIndex);
        if (!info->notifyChild)
            return 2;
    }
    return 0;
}

// jb_mp_s: 0x1034DE80
static int32_t XAnimSetCompleteGoalWeightNode(uint32_t infoIndex, float goalWeight, float goalTime, float rate,
                                              uint32_t notifyName, uint32_t notifyType)
{
    const int32_t error = XAnimSetGoalWeightNode(infoIndex, goalWeight, goalTime, rate, notifyName, notifyType);
    for (uint32_t parent = g_xAnimInfo[infoIndex].parent; parent; parent = g_xAnimInfo[parent].parent)
    {
        if (g_xAnimInfo[parent].state.goalWeight == 0.0f)
            XAnimSetGoalWeightNode(parent, 1.0f, goalTime, 1.0f, 0, 0);
    }
    return error;
}

// The info of an animation that is about to get a weight. 0: it does not play and would not get one.
static uint32_t XAnimPrepareInfo(DObj_s *obj, uint32_t animIndex, float goalWeight, float goalTime, bool restart,
                                 bool createWithoutWeight)
{
    uint32_t infoIndex = XAnimGetInfoIndex(obj->tree, animIndex);
    if (infoIndex)
        return restart ? XAnimRestart(obj->tree, infoIndex, goalTime) : infoIndex;
    if (goalWeight == 0.0f && !createWithoutWeight)
        return 0;
    infoIndex = XAnimAllocInfoIndex(obj, animIndex);
    XAnimInitInfo(&g_xAnimInfo[infoIndex]);
    return infoIndex;
}

static float XAnimClampGoalWeight(float goalWeight)
{
    return goalWeight < MIN_WEIGHT ? 0.0f : goalWeight;
}

// jb_mp_s: 0x1034F190
int32_t XAnimSetGoalWeight(DObj_s *obj, uint32_t animIndex, float goalWeight, float goalTime, float rate,
                           uint32_t notifyName, uint32_t notifyType, bool restart)
{
    goalWeight = XAnimClampGoalWeight(goalWeight);
    const uint32_t infoIndex = XAnimPrepareInfo(obj, animIndex, goalWeight, goalTime, restart, false);
    if (!infoIndex)
        return 0;
    return XAnimSetGoalWeightNode(infoIndex, goalWeight, goalTime, rate, notifyName, notifyType);
}

// jb_mp_s: 0x1034F0B0
int32_t XAnimSetCompleteGoalWeight(DObj_s *obj, uint32_t animIndex, float goalWeight, float goalTime, float rate,
                                   uint32_t notifyName, uint32_t notifyType, bool restart)
{
    goalWeight = XAnimClampGoalWeight(goalWeight);
    const uint32_t infoIndex = XAnimPrepareInfo(obj, animIndex, goalWeight, goalTime, restart, true);
    return XAnimSetCompleteGoalWeightNode(infoIndex, goalWeight, goalTime, rate, notifyName, notifyType);
}

// jb_mp_s: 0x1034EA50 (its callers never restart, so the DLL's copy has no such argument)
int32_t XAnimSetGoalWeightKnob(DObj_s *obj, uint32_t animIndex, float goalWeight, float goalTime, float rate,
                               uint32_t notifyName, uint32_t notifyType, bool restart)
{
    goalWeight = XAnimClampGoalWeight(goalWeight);
    const uint32_t infoIndex = XAnimPrepareInfo(obj, animIndex, goalWeight, goalTime, restart, true);
    XAnimClearGoalWeightKnobInternal(obj->tree, infoIndex, goalWeight, goalTime);
    return XAnimSetGoalWeightNode(infoIndex, goalWeight, goalTime, rate, notifyName, notifyType);
}

// jb_mp_s: 0x1034EB30 (rootIndex is always 0 there)
int32_t XAnimSetGoalWeightKnobAll(DObj_s *obj, uint32_t animIndex, uint32_t rootIndex, float goalWeight,
                                  float goalTime, float rate, uint32_t notifyName, uint32_t notifyType, bool restart)
{
    const int32_t error =
        XAnimSetGoalWeightKnob(obj, animIndex, goalWeight, goalTime, rate, notifyName, notifyType, restart);
    XAnimTree_s *tree = obj->tree;
    uint32_t infoIndex = XAnimGetInfoIndex(tree, animIndex);
    while ((infoIndex = g_xAnimInfo[infoIndex].parent) != 0)
    {
        if (g_xAnimInfo[infoIndex].animIndex == rootIndex)
            return error;
        if (restart)
            infoIndex = XAnimRestart(tree, infoIndex, goalTime);
        XAnimClearGoalWeightKnobInternal(tree, infoIndex, 1.0f, goalTime);
        XAnimSetGoalWeightNode(infoIndex, 1.0f, goalTime, 1.0f, 0, 0);
    }
    return 1;
}

// Not in the multiplayer DLL as a function of its own; from its parts, for the script functions.
int32_t XAnimSetCompleteGoalWeightKnob(DObj_s *obj, uint32_t animIndex, float goalWeight, float goalTime, float rate,
                                       uint32_t notifyName, uint32_t notifyType, bool restart)
{
    goalWeight = XAnimClampGoalWeight(goalWeight);
    const uint32_t infoIndex = XAnimPrepareInfo(obj, animIndex, goalWeight, goalTime, restart, true);
    XAnimClearGoalWeightKnobInternal(obj->tree, infoIndex, goalWeight, goalTime);
    return XAnimSetCompleteGoalWeightNode(infoIndex, goalWeight, goalTime, rate, notifyName, notifyType);
}

// The same.
int32_t XAnimSetCompleteGoalWeightKnobAll(DObj_s *obj, uint32_t animIndex, uint32_t rootIndex, float goalWeight,
                                          float goalTime, float rate, uint32_t notifyName, uint32_t notifyType,
                                          bool restart)
{
    const int32_t error =
        XAnimSetGoalWeightKnob(obj, animIndex, goalWeight, goalTime, rate, notifyName, notifyType, restart);
    XAnimTree_s *tree = obj->tree;
    uint32_t infoIndex = XAnimGetInfoIndex(tree, animIndex);
    while ((infoIndex = g_xAnimInfo[infoIndex].parent) != 0)
    {
        if (g_xAnimInfo[infoIndex].animIndex == rootIndex)
            return error;
        if (restart)
            infoIndex = XAnimRestart(tree, infoIndex, goalTime);
        XAnimClearGoalWeightKnobInternal(tree, infoIndex, 1.0f, goalTime);
        XAnimSetCompleteGoalWeightNode(infoIndex, 1.0f, goalTime, 1.0f, 0, 0);
    }
    return 1;
}

// jb_mp_s: 0x1034E8C0
static void XAnimCheckFreeInfo(XAnimTree_s *tree, uint32_t infoIndex, bool hasWeight)
{
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    if (info->state.weight == 0.0f)
        hasWeight = false;
    for (uint32_t child = info->children; child;)
    {
        const uint32_t next = g_xAnimInfo[child].next;
        XAnimCheckFreeInfo(tree, child, hasWeight);
        child = next;
    }
    if (!info->children && !hasWeight && info->state.goalWeight == 0.0f)
        XAnimFreeInfo(tree, infoIndex);
}

// ---- notetracks ----

// jb_mp_s: 0x1034A6D0
static int32_t XAnimGetNextNotifyIndex(const XAnimParts *parts, float time)
{
    int32_t best = -1; // cannot stay so in stock files: every notify list has "end" at 1
    float bestTime = 2.0f;
    for (int32_t i = 0; i < parts->notifyCount; ++i)
    {
        const float notifyTime = parts->notify[i].time;
        if (time <= notifyTime && bestTime > notifyTime)
        {
            bestTime = notifyTime;
            best = i;
        }
    }
    return best;
}

// jb_mp_s: 0x1034AA80
static void XAnimUpdateServerNotifyIndex(XAnimInfo *info, const XAnimParts *parts)
{
    if (info->state.currentAnimTime != 1.0f)
        info->notifyIndex = (int16_t)XAnimGetNextNotifyIndex(parts, info->state.currentAnimTime);
}

static const XAnimParts *XAnimGetParts(const XAnimTree_s *tree, const XAnimInfo *info)
{
    if (info->animToModel)
        return info->parts;
    if (info->notifyChild)
        return tree->anims->entries[info->notifyChild].parts;
    return nullptr;
}

// How far into the step dtime (in animation time) time is passed; 1 when it is not.
// jb_mp_s: 0x1034A600
static float XAnimGetNotifyFracLeaf(const XAnimState *state, const XAnimState *nextState, float time, float dtime)
{
    if (nextState->oldTime == 1.0f)
        return 1.0f;
    int32_t cycles = nextState->oldCycleCount - state->oldCycleCount;
    if (nextState->oldTime > nextState->currentAnimTime)
    {
        if (nextState->currentAnimTime > time)
            ++cycles;
        else if (time < nextState->oldTime)
            return 1.0f;
    }
    else if ((nextState->currentAnimTime <= time && nextState->currentAnimTime != 1.0f) || time < nextState->oldTime)
    {
        return 1.0f;
    }
    return (float)(((double)cycles + time - state->oldTime) / dtime);
}

// jb_mp_s: 0x1034AE30
static void XAnimAddClientNotify(uint32_t notetrackName, float frac, uint32_t notifyType)
{
    if (s_notifyListSize >= MAX_NOTIFYLIST)
    {
        // SUQOS: DEVIATION - the DLL writes past its list.
        XAnim_PrintWarning(CON_CHANNEL_ANIM, "too many client notetracks in one frame\n");
        return;
    }
    int32_t i = s_notifyListSize - 1;
    for (; i >= 0 && frac < s_notifyList[i].timeFrac; --i)
        s_notifyList[i + 1] = s_notifyList[i];
    XAnimNotify_s *notify = &s_notifyList[i + 1];
    notify->name = XAnim_ScriptString(notetrackName);
    notify->type = notifyType;
    notify->timeFrac = frac;
    ++s_notifyListSize;
}

// jb_mp_s: 0x1034B380
static bool XAnimProcessClientNotify(const XAnimInfo *info, float dtime)
{
    if (g_xanimHooks.isServerThread && g_xanimHooks.isServerThread())
        return false;
    // Unlike CoD4, notetracks of animations without a type (0) are listed too.
    const uint32_t notifyType = info->notifyType;
    const XAnimState *state = &info->state;
    const auto addNotify = [=](uint32_t name, float time) {
        XAnimAddClientNotify(name, XAnimGetNotifyFracLeaf(state, state, time, dtime), notifyType);
    };
    if (state->oldTime == 1.0f)
    {
        addNotify(s_endNotetrackName, 1.0f);
        return true;
    }
    if (!info->animToModel)
    {
        if (state->oldTime > state->currentAnimTime || state->currentAnimTime == 1.0f)
        {
            addNotify(s_endNotetrackName, 1.0f);
            return true;
        }
        return false;
    }

    const XAnimParts *parts = info->parts;
    const XAnimNotifyInfo *notify = parts->notify;
    const int32_t count = parts->notifyCount;
    int32_t i = XAnimGetNextNotifyIndex(parts, state->oldTime);
    if (i < 0)
        return false;
    const float currentTime = state->currentAnimTime;
    if (state->oldTime > currentTime)
    {
        // It passed the end and starts again.
        if (currentTime > notify[i].time)
        {
            for (; i < count && currentTime > notify[i].time; ++i)
                addNotify(notify[i].name, notify[i].time);
            return true;
        }
        if (state->oldTime > notify[i].time)
            return false;
        for (; i < count; ++i)
            addNotify(notify[i].name, notify[i].time);
        for (i = 0; i < count && currentTime > notify[i].time; ++i)
            addNotify(notify[i].name, notify[i].time);
        return true;
    }
    if (state->oldTime > notify[i].time)
        return false;
    if (currentTime == 1.0f)
    {
        for (; i < count; ++i)
            addNotify(notify[i].name, notify[i].time);
        return true;
    }
    if (notify[i].time >= currentTime)
        return false;
    for (; i < count && currentTime > notify[i].time; ++i)
        addNotify(notify[i].name, notify[i].time);
    return true;
}

static void NotifyServerNotetrack(const DObj_s *obj, uint32_t notifyName, uint32_t notetrackName)
{
    if (g_xanimHooks.serverNotify)
        g_xanimHooks.serverNotify(obj->entnum - 1u, notifyName, notetrackName);
}

// Reports the notetracks between the current time and time to the script of the entity.
// jb_mp_s: 0x1034F390
static bool XAnimProcessServerNotify(const DObj_s *obj, XAnimInfo *info, float time)
{
    if (!obj->entnum || !info->notifyName)
        return false;
    const uint32_t notifyName = info->notifyName;
    const float currentTime = info->state.currentAnimTime;
    if (currentTime == 1.0f)
    {
        NotifyServerNotetrack(obj, notifyName, s_endNotetrackName);
        return true;
    }
    const XAnimParts *parts = XAnimGetParts(obj->tree, info);
    if (parts && info->notifyIndex < 0)
        XAnimUpdateServerNotifyIndex(info, parts);
    if (!parts || info->notifyIndex < 0)
    {
        if (currentTime > time || time == 1.0f)
        {
            NotifyServerNotetrack(obj, notifyName, s_endNotetrackName);
            return true;
        }
        return false;
    }

    const XAnimNotifyInfo *notify = parts->notify;
    const int32_t count = parts->notifyCount;
    int32_t i = info->notifyIndex;
    if (currentTime > time)
    {
        if (time > notify[i].time)
        {
            for (; i < count && time > notify[i].time; ++i)
                NotifyServerNotetrack(obj, notifyName, notify[i].name);
            return true;
        }
        if (currentTime > notify[i].time)
            return false;
        for (; i < count; ++i)
            NotifyServerNotetrack(obj, notifyName, notify[i].name);
        for (i = 0; i < count && time > notify[i].time; ++i)
            NotifyServerNotetrack(obj, notifyName, notify[i].name);
        return true;
    }
    if (currentTime > notify[i].time)
        return false;
    if (time == 1.0f)
    {
        for (; i < count; ++i)
            NotifyServerNotetrack(obj, notifyName, notify[i].name);
        return true;
    }
    if (notify[i].time >= time)
        return false;
    for (; i < count && time > notify[i].time; ++i)
        NotifyServerNotetrack(obj, notifyName, notify[i].name);
    return true;
}

// jb_mp_s: 0x1034B6D0
static float XAnimGetNextServerNotifyFrac(const DObj_s *obj, XAnimInfo *info, const XAnimState *syncState,
                                          const XAnimState *nextSyncState, float dtime)
{
    if (!obj->entnum || !info->notifyName)
        return 1.0f;
    const XAnimParts *parts = XAnimGetParts(obj->tree, info);
    if (!parts)
        return XAnimGetNotifyFracLeaf(syncState, nextSyncState, 1.0f, dtime);
    if (info->notifyIndex < 0)
        XAnimUpdateServerNotifyIndex(info, parts);
    if (info->notifyIndex < 0)
        return XAnimGetNotifyFracLeaf(syncState, nextSyncState, 1.0f, dtime);
    return XAnimGetNotifyFracLeaf(syncState, nextSyncState, parts->notify[info->notifyIndex].time, dtime);
}

// jb_mp_s: 0x1034C980
static float XAnimGetServerNotifyFracSyncTotal(const DObj_s *obj, XAnimInfo *info, const XAnimState *syncState,
                                               const XAnimState *nextSyncState, float dtime)
{
    float minFrac = XAnimGetNextServerNotifyFrac(obj, info, syncState, nextSyncState, dtime);
    for (uint32_t child = info->children; child; child = g_xAnimInfo[child].next)
    {
        XAnimInfo *childInfo = &g_xAnimInfo[child];
        if (childInfo->state.weight != 0.0f && childInfo->state.goalWeight != 0.0f)
        {
            const float testFrac =
                XAnimGetServerNotifyFracSyncTotal(obj, childInfo, syncState, nextSyncState, dtime);
            if (minFrac > testFrac)
                minFrac = testFrac;
        }
    }
    return minFrac;
}

// ---- time ----

// The next time of an animation. The cycle count grows only when it loops.
static float XAnimAdvanceTime(float oldTime, float dtime, bool loop, int16_t *cycleCount)
{
    float time = oldTime + dtime;
    if (time < 1.0f)
        return time;
    if (!loop)
        return oldTime < NEARLY_ONE ? NEARLY_ONE : 1.0f; // it stands at the last frame once before it ends
    do
    {
        time -= 1.0f;
        ++*cycleCount;
    } while (time >= 1.0f);
    return time;
}

static bool XAnimTimeIsNewer(const XAnimState &state, float time, int16_t cycleCount)
{
    return state.currentAnimTime - time <= (float)(cycleCount - state.cycleCount);
}

// jb_mp_s: 0x1034C850
static float XAnimFindServerNoteTrackLeafNode(const DObj_s *obj, XAnimInfo *info, float dtime)
{
    const XAnimParts *parts = info->parts;
    const XAnimState &state = info->state;
    const float step = parts->frequency * state.rate * dtime;
    if (step == 0.0f)
        return 1.0f;
    int16_t cycleCount = state.oldCycleCount;
    const float time = XAnimAdvanceTime(state.oldTime, step, parts->bLoop, &cycleCount);
    if (!XAnimTimeIsNewer(state, time, cycleCount))
        return 1.0f;
    XAnimState nextState = {};
    nextState.oldTime = state.currentAnimTime;
    nextState.oldCycleCount = state.cycleCount;
    nextState.currentAnimTime = time;
    nextState.cycleCount = cycleCount;
    return XAnimGetNextServerNotifyFrac(obj, info, &state, &nextState, step);
}

// jb_mp_s: 0x1034CD10
static float XAnimFindServerNoteTrackSyncSubTree(const DObj_s *obj, XAnimInfo *info, float dtime)
{
    const XAnimState &state = info->state;
    int16_t cycleCount = state.oldCycleCount;
    const float time = XAnimAdvanceTime(state.oldTime, dtime,
                                        (info->animParent.flags & XANIM_NONLOOP_SYNC_TIME) == 0, &cycleCount);
    if (!XAnimTimeIsNewer(state, time, cycleCount))
        return 1.0f;
    XAnimState nextState = {};
    nextState.oldTime = state.currentAnimTime;
    nextState.oldCycleCount = state.cycleCount;
    nextState.currentAnimTime = time;
    nextState.cycleCount = cycleCount;
    return XAnimGetServerNotifyFracSyncTotal(obj, info, &state, &nextState, dtime);
}

// The steps per second of a synced node: its animations' own, by weight.
// jb_mp_s: 0x1034AFA0
static float XAnimGetAverageRateFrequency(uint32_t infoIndex)
{
    const XAnimInfo *info = &g_xAnimInfo[infoIndex];
    if (info->animToModel)
        return info->parts->frequency;
    float totalWeight = 0.0f;
    float totalDtime = 0.0f;
    for (uint32_t child = info->children; child; child = g_xAnimInfo[child].next)
    {
        const XAnimState &state = g_xAnimInfo[child].state;
        if (state.weight == 0.0f)
            continue;
        const float frequency = XAnimGetAverageRateFrequency(child);
        if (frequency == 0.0f)
            continue;
        totalWeight += state.weight;
        totalDtime = frequency * state.weight * state.rate + totalDtime;
    }
    return totalWeight == 0.0f ? 0.0f : totalDtime / totalWeight;
}

// jb_mp_s: 0x1034D4F0
float XAnimFindServerNoteTrack(const DObj_s *obj, uint32_t infoIndex, float dtime)
{
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    if (info->state.weight == 0.0f || info->state.goalWeight == 0.0f)
        return 1.0f;
    if (info->animToModel)
        return XAnimFindServerNoteTrackLeafNode(obj, info, dtime);
    if (info->animParent.flags & (XANIM_LOOP_SYNC_TIME | XANIM_NONLOOP_SYNC_TIME))
    {
        const float step = XAnimGetAverageRateFrequency(infoIndex) * info->state.rate * dtime;
        return step == 0.0f ? 1.0f : XAnimFindServerNoteTrackSyncSubTree(obj, info, step);
    }
    const float childDtime = info->state.rate * dtime;
    if (childDtime == 0.0f)
        return 1.0f;
    float minFrac = 1.0f;
    for (uint32_t child = info->children; child; child = g_xAnimInfo[child].next)
    {
        const float testFrac = XAnimFindServerNoteTrack(obj, child, childDtime);
        if (testFrac - minFrac < 0.0f)
            minFrac = testFrac;
    }
    return minFrac;
}

// jb_mp_s: 0x1034F6D0
static void XAnimUpdateTimeAndNotetrackLeaf(const DObj_s *obj, uint32_t infoIndex, float dtime, bool notify)
{
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    const XAnimParts *parts = info->parts;
    XAnimState &state = info->state;
    const float step = state.rate * parts->frequency * dtime;
    if (step == 0.0f)
        return;
    int16_t cycleCount = state.cycleCount;
    const float time = XAnimAdvanceTime(state.oldTime, step, parts->bLoop, &cycleCount);
    if (!XAnimTimeIsNewer(state, time, cycleCount))
        return;
    if (obj->flags & DOBJ_FLAG_RECORDED)
        notify = false;
    if (notify)
        XAnimProcessServerNotify(obj, info, time);
    state.currentAnimTime = time;
    state.cycleCount = cycleCount;
    info->notifyIndex = -1;
    if (notify)
        XAnimProcessClientNotify(info, step);
}

// jb_mp_s: 0x1034F830
static void XAnimUpdateInfoSync(const DObj_s *obj, uint32_t infoIndex, bool notify, const XAnimState *syncState,
                                float dtime)
{
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    XAnimState &state = info->state;
    if (state.weight == 0.0f)
    {
        XAnimCheckFreeInfo(obj->tree, infoIndex, false);
        return;
    }
    if (state.goalWeight == 0.0f || (obj->flags & DOBJ_FLAG_RECORDED) != 0)
        notify = false;
    if (state.oldTime != syncState->oldTime || state.oldCycleCount != syncState->oldCycleCount)
    {
        state.currentAnimTime = syncState->oldTime;
        state.cycleCount = syncState->oldCycleCount;
        state.oldTime = syncState->oldTime;
        state.oldCycleCount = syncState->oldCycleCount;
        info->notifyIndex = -1;
    }
    if (notify)
        XAnimProcessServerNotify(obj, info, syncState->currentAnimTime);
    state.currentAnimTime = syncState->currentAnimTime;
    state.cycleCount = syncState->cycleCount;
    info->notifyIndex = -1;
    if (notify)
        XAnimProcessClientNotify(info, dtime);
    for (uint32_t child = info->children; child;)
    {
        const uint32_t next = g_xAnimInfo[child].next;
        XAnimUpdateInfoSync(obj, child, notify, syncState, dtime);
        child = next;
    }
}

// jb_mp_s: 0x1034FA20
static void XAnimUpdateTimeAndNotetrackSyncSubTree(const DObj_s *obj, uint32_t infoIndex, float dtime, bool notify)
{
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    XAnimState &state = info->state;
    int16_t cycleCount = state.oldCycleCount;
    const float time = XAnimAdvanceTime(state.oldTime, dtime,
                                        (info->animParent.flags & XANIM_NONLOOP_SYNC_TIME) == 0, &cycleCount);
    if (!XAnimTimeIsNewer(state, time, cycleCount))
        return;
    if (obj->flags & DOBJ_FLAG_RECORDED)
        notify = false;
    if (notify)
        XAnimProcessServerNotify(obj, info, time);
    state.currentAnimTime = time;
    state.cycleCount = cycleCount;
    info->notifyIndex = -1;
    if (notify)
        XAnimProcessClientNotify(info, dtime);
    for (uint32_t child = info->children; child;)
    {
        const uint32_t next = g_xAnimInfo[child].next;
        XAnimUpdateInfoSync(obj, child, notify, &state, dtime);
        child = next;
    }
}

// jb_mp_s: 0x1034FB80
void XAnimUpdateTimeAndNotetrack(const DObj_s *obj, uint32_t infoIndex, float dtime, bool notify)
{
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    if (info->state.weight == 0.0f)
    {
        XAnimCheckFreeInfo(obj->tree, infoIndex, false);
        return;
    }
    if (info->state.goalWeight == 0.0f)
        notify = false;
    if (info->animToModel)
    {
        XAnimUpdateTimeAndNotetrackLeaf(obj, infoIndex, dtime, notify);
        return;
    }
    if (info->animParent.flags & (XANIM_LOOP_SYNC_TIME | XANIM_NONLOOP_SYNC_TIME))
    {
        const float step = XAnimGetAverageRateFrequency(infoIndex) * info->state.rate * dtime;
        if (step == 0.0f)
            XAnimCheckFreeInfo(obj->tree, infoIndex, true);
        else
            XAnimUpdateTimeAndNotetrackSyncSubTree(obj, infoIndex, step, notify);
        return;
    }
    const float childDtime = info->state.rate * dtime;
    if (childDtime == 0.0f)
    {
        XAnimCheckFreeInfo(obj->tree, infoIndex, true);
        return;
    }
    for (uint32_t child = info->children; child;)
    {
        const uint32_t next = g_xAnimInfo[child].next;
        XAnimUpdateTimeAndNotetrack(obj, child, childDtime, notify);
        child = next;
    }
}

// Ends the last step: moves the weights on and makes the current time the old one.
// jb_mp_s: 0x1034EC40
void XAnimUpdateOldTime(DObj_s *obj, uint32_t infoIndex, const XAnimState *syncState, float dtime,
                        bool parentHasWeight, bool *childHasTimeForParent)
{
    XAnimInfo *info = &g_xAnimInfo[infoIndex];
    XAnimState &state = info->state;
    if (parentHasWeight && dtime < state.goalTime)
    {
        state.weight = (state.goalWeight - state.weight) * dtime / state.goalTime + state.weight;
        if (state.weight < 0.0000010000001f)
            state.weight = state.goalWeight * MIN_WEIGHT;
        state.goalTime -= dtime;
    }
    else
    {
        state.weight = state.goalWeight;
        state.goalTime = 0.0f;
    }
    const bool hasWeight = parentHasWeight && state.weight != 0.0f;
    state.instantWeightChange = false;

    const bool isLeaf = info->animToModel != 0;
    const bool isSyncRoot = !isLeaf && (info->animParent.flags & XANIM_SYNC_ROOT) != 0;
    bool childHasTime = false;
    if (isLeaf)
    {
        childHasTime = info->parts->frequency != 0.0f;
    }
    else
    {
        if (isSyncRoot)
            syncState = &state;
        for (uint32_t child = info->children; child;)
        {
            const uint32_t next = g_xAnimInfo[child].next;
            XAnimUpdateOldTime(obj, child, syncState, dtime, hasWeight, &childHasTime);
            child = next;
        }
    }
    if (hasWeight && childHasTime)
    {
        *childHasTimeForParent = true;
    }
    else if (isSyncRoot)
    {
        XAnimInitTime(obj->tree, infoIndex, 0.0f);
    }
    else if (state.currentAnimTime != syncState->currentAnimTime || state.cycleCount != syncState->cycleCount)
    {
        state.currentAnimTime = syncState->currentAnimTime;
        state.cycleCount = syncState->cycleCount;
        info->notifyIndex = -1;
    }
    state.oldTime = state.currentAnimTime;
    state.oldCycleCount = state.cycleCount;
}

static void DObjUpdateTreeOldTime(DObj_s *obj, float dtime)
{
    XAnimTree_s *tree = obj->tree;
    if (!tree || !tree->children)
        return;
    XAnimState syncState = {};
    bool childHasTime = false;
    XAnimUpdateOldTime(obj, tree->children, &syncState, dtime, true, &childHasTime);
}

static void DObjUpdateTreeTime(DObj_s *obj, float dtime, bool notify)
{
    if (obj->tree && obj->tree->children)
        XAnimUpdateTimeAndNotetrack(obj, obj->tree->children, dtime, notify);
}

// jb_mp_s: 0x1034F2E0
void DObjInitServerTime(DObj_s *obj, float dtime)
{
    if (DObjHasPlayer(obj))
        obj->player->player->UpdateOldTime(dtime, false);
    else
        DObjUpdateTreeOldTime(obj, dtime);
}

// jb_mp_s: 0x1034FE50
void DObjUpdateClientInfo(DObj_s *obj, float dtime, bool notify)
{
    s_notifyListSize = 0;
    if (DObjHasPlayer(obj))
    {
        obj->player->player->Advance(dtime, true, notify);
        obj->player->player->UpdateOldTime(dtime, true);
        return;
    }
    DObjUpdateTreeOldTime(obj, dtime);
    DObjUpdateTreeTime(obj, dtime, notify);
}

// jb_mp_s: 0x1034D640
float XExtModifyDeltaXTreeForServerSignals(float dtime, const DObj_s *obj)
{
    if (!obj->tree || !obj->tree->children)
        return dtime;
    const float frac = XAnimFindServerNoteTrack(obj, obj->tree->children, dtime);
    return frac == 1.0f ? dtime : (float)((double)frac * dtime + 0.001);
}

// jb_mp_s: 0x1034FD60
bool DObjUpdateServerInfo(DObj_s *obj, float dtime)
{
    if (DObjHasPlayer(obj))
        return !obj->player->player->Advance(dtime, false, true);
    if (!obj->tree || !obj->tree->children)
        return false;
    const float frac = XAnimFindServerNoteTrack(obj, obj->tree->children, dtime);
    if (frac != 1.0f)
    {
        const float fracDtime = (float)((double)frac * dtime + 0.001);
        if (dtime >= fracDtime)
        {
            DObjUpdateTreeTime(obj, fracDtime, true);
            return true;
        }
    }
    DObjUpdateTreeTime(obj, dtime, true);
    return false;
}

// jb_mp_s: 0x1034A4B0
int32_t DObjGetClientNotifyList(const XAnimNotify_s **notifyList)
{
    *notifyList = s_notifyList;
    return s_notifyListSize;
}

// ---- taking over from another object ----

// jb_mp_s: 0x1034E660
static uint32_t XAnimTransfer_r(XAnimTree_s *to, uint32_t fromInfoIndex, uint32_t toInfoIndex,
                                uint32_t toParentInfoIndex)
{
    const XAnimInfo *from = &g_xAnimInfo[fromInfoIndex];
    if (!toInfoIndex || g_xAnimInfo[toInfoIndex].animIndex < from->animIndex)
    {
        XAnim_AddRefToBlob(from->animToModel);
        toInfoIndex = XAnimAllocInfoWithParent(to, from->animToModel, from->animIndex, toParentInfoIndex, false);
        XAnimInitInfo(&g_xAnimInfo[toInfoIndex]);
    }
    XAnimState &toState = g_xAnimInfo[toInfoIndex].state;
    toState.currentAnimTime = from->state.oldTime;
    toState.cycleCount = from->state.oldCycleCount;
    toState.goalWeight = from->state.goalWeight;
    toState.rate = from->state.rate;
    toState.goalTime = from->state.goalTime;
    if (from->state.instantWeightChange)
        toState.weight = from->state.weight;

    // Both lists are ordered by animIndex and walked from their ends.
    const auto lastOf = [](uint32_t infoIndex) {
        while (infoIndex && g_xAnimInfo[infoIndex].next)
            infoIndex = g_xAnimInfo[infoIndex].next;
        return infoIndex;
    };
    uint32_t toChild = lastOf(g_xAnimInfo[toInfoIndex].children);
    for (uint32_t fromChild = lastOf(from->children); fromChild; fromChild = g_xAnimInfo[fromChild].prev)
    {
        while (toChild && g_xAnimInfo[toChild].animIndex > g_xAnimInfo[fromChild].animIndex)
        {
            XAnimClearTreeGoalWeightsInternal(toChild, 0.0f, true);
            toChild = g_xAnimInfo[toChild].prev;
        }
        toChild = g_xAnimInfo[XAnimTransfer_r(to, fromChild, toChild, toInfoIndex)].prev;
    }
    for (; toChild; toChild = g_xAnimInfo[toChild].prev)
        XAnimClearTreeGoalWeightsInternal(toChild, 0.0f, true);
    return toInfoIndex;
}

// jb_mp_s: 0x1034EE30
void XAnimTransfer(const XAnimTree_s *from, XAnimTree_s *to)
{
    if (from->children)
        XAnimTransfer_r(to, from->children, to->children, 0);
    else if (to->children)
        XAnimClearTreeGoalWeightsInternal(to->children, 0.0f, true);
}

// jb_mp_s: 0x1034FF10
void DObjTransfer(DObj_s *toObj, const DObj_s *fromObj, float dtime)
{
    if (!toObj || !fromObj)
        return;
    if (DObjHasPlayer(fromObj))
    {
        if (!DObjHasPlayer(toObj))
            DObjCreatePlayer(toObj);
        DObjPlayer *toPlayer = toObj->player;
        const DObjPlayer *fromPlayer = fromObj->player;
        toPlayer->player->Advance(dtime, true, false);
        toPlayer->player->TransferFrom(*fromPlayer->player);
        toPlayer->active = fromPlayer->active;
        toPlayer->isSceneAnim = fromPlayer->isSceneAnim;
        toPlayer->freeWithSceneAnim = fromPlayer->freeWithSceneAnim;
        Vec3Copy(fromObj->offsetAngles, toObj->offsetAngles);
        Vec3Copy(fromObj->offsetTrans, toObj->offsetTrans);
        if (!fromObj->tree || !toObj->tree || toObj->tree->anims != fromObj->tree->anims)
            return;
    }
    else
    {
        DObjFreePlayer(toObj);
    }
    if (!fromObj->tree || !toObj->tree)
        return;
    DObjUpdateTreeOldTime(toObj, dtime);
    XAnimTransfer(fromObj->tree, toObj->tree);
    memcpy(toObj->hidePartBits, fromObj->hidePartBits, sizeof(toObj->hidePartBits));
}

// ---- delta motion ----

static bool XAnimIsRotZero(const XAnimSimpleRotPos &rotPos)
{
    return rotPos.rot[0] == 0.0f && rotPos.rot[1] == 0.0f;
}

static void XAnimSetNoDelta(float *rot, float *trans)
{
    rot[0] = 0.0f;
    rot[1] = 1.0f;
    Vec3Clear(trans);
}

static void XAnimGetRotPos(const XAnimSimpleRotPos &rotPos, float *rot, float *trans)
{
    if (XAnimIsRotZero(rotPos))
    {
        rot[0] = 0.0f;
        rot[1] = 1.0f;
    }
    else
    {
        rot[0] = rotPos.rot[0];
        rot[1] = rotPos.rot[1];
    }
    Vec3Copy(rotPos.pos, trans);
}

// Turns trans back by the rotation rot about z.
static void TransformToQuatRefFrame(const float *rot, float *trans)
{
    const float zz = rot[0] * rot[0];
    const float lengthSq = rot[1] * rot[1] + zz;
    if (lengthSq == 0.0f)
        return;
    const float scale = 2.0f / lengthSq;
    const float zw = rot[1] * rot[0] * scale;
    const float zz2 = zz * scale;
    const float x = (1.0f - zz2) * trans[0] + trans[1] * zw;
    trans[1] = trans[1] - (zw * trans[0] + zz2 * trans[1]);
    trans[0] = x;
}

// jb_mp_s: 0x1034B7A0
static void XAnimCalcAbsDeltaParts(const XAnimParts *parts, float weightScale, float time, XAnimSimpleRotPos *rotPos)
{
    float rot[2], pos[3];
    XAnim_CalcDeltaForTime(parts, time, rot, pos);
    const float rotScale = weightScale * SHORT_TO_QUAT;
    rotPos->rot[0] += rot[0] * rotScale;
    rotPos->rot[1] += rot[1] * rotScale;
    rotPos->posWeight += weightScale;
    Vec3Mad(rotPos->pos, weightScale, pos, rotPos->pos);
}

// The motion from time1 to time2, in the direction the object has at one of them (quatIndex: 0 time1, 1 time2).
// jb_mp_s: 0x1034B8E0
static void XAnimCalcRelDeltaParts(const XAnimParts *parts, float weightScale, float time1, float time2,
                                   XAnimSimpleRotPos *rotPos, int32_t quatIndex)
{
    float rot[2][2], pos1[3], pos2[3];
    XAnim_CalcDeltaForTime(parts, time1, rot[0], pos1);
    XAnim_CalcDeltaForTime(parts, time2, rot[1], pos2);
    if (parts->bLoop && time1 > time2)
    {
        // Once around: add what a whole cycle moves.
        const XAnimPartTrans *trans = parts->deltaPart->trans;
        if (trans && trans->size)
        {
            const XAnimPartTransFrames &frames = trans->u.frames;
            for (int32_t i = 0; i < 3; ++i)
            {
                float first, last;
                if (trans->smallTrans)
                {
                    first = frames.frames._1[0][i];
                    last = frames.frames._1[trans->size][i];
                }
                else
                {
                    first = frames.frames._2[0][i];
                    last = frames.frames._2[trans->size][i];
                }
                pos2[i] = (last - first) * frames.size[i] + pos2[i];
            }
        }
    }
    const float rotScale = weightScale * 9.313794180343393e-10f; // 1 / 32767^2
    rotPos->rot[0] += (rot[0][1] * rot[1][0] - rot[0][0] * rot[1][1]) * rotScale;
    rotPos->rot[1] += (rot[1][1] * rot[0][1] + rot[0][0] * rot[1][0]) * rotScale;
    float pos[3];
    Vec3Sub(pos2, pos1, pos);
    Vec3Scale(pos, weightScale, pos);
    TransformToQuatRefFrame(rot[quatIndex], pos);
    rotPos->posWeight += weightScale;
    Vec3Add(rotPos->pos, pos, rotPos->pos);
}

// jb_mp_s: 0x1034C280
void XAnimCalcDeltaTree(const DObj_s *obj, uint32_t infoIndex, float weightScale, XAnimDeltaInfo deltaInfo,
                        XAnimSimpleRotPos *rotPos)
{
    const XAnimInfo *info = &g_xAnimInfo[infoIndex];
    if (info->animToModel)
    {
        if (deltaInfo.bClear)
            *rotPos = {};
        const XAnimParts *parts = info->parts;
        if (!parts->bDelta)
            return;
        if (deltaInfo.bAbs)
            XAnimCalcAbsDeltaParts(parts, weightScale, info->state.currentAnimTime, rotPos);
        else
            XAnimCalcRelDeltaParts(parts, weightScale, info->state.oldTime, info->state.currentAnimTime, rotPos, 1);
        return;
    }

    const auto weightOf = [&](uint32_t i) {
        return deltaInfo.bUseGoalWeight ? g_xAnimInfo[i].state.goalWeight : g_xAnimInfo[i].state.weight;
    };
    const auto withWeight = [&](uint32_t i) {
        while (i && weightOf(i) == 0.0f)
            i = g_xAnimInfo[i].next;
        return i;
    };
    const uint32_t first = withWeight(info->children);
    if (!first)
    {
        if (deltaInfo.bClear)
            *rotPos = {};
        return;
    }
    const uint32_t second = withWeight(g_xAnimInfo[first].next);
    if (!second)
    {
        XAnimCalcDeltaTree(obj, first, weightScale, deltaInfo, rotPos);
        return;
    }

    XAnimSimpleRotPos blended = {};
    XAnimSimpleRotPos *sum = deltaInfo.bClear ? rotPos : &blended;
    XAnimDeltaInfo childInfo = deltaInfo;
    childInfo.bClear = true;
    childInfo.bNormQuat = true;
    XAnimCalcDeltaTree(obj, first, weightOf(first), childInfo, sum);
    childInfo.bClear = false;
    for (uint32_t child = second; child; child = withWeight(g_xAnimInfo[child].next))
        XAnimCalcDeltaTree(obj, child, weightOf(child), childInfo, sum);

    if (!deltaInfo.bNormQuat)
    {
        if (rotPos->posWeight != 0.0f)
            Vec3Scale(rotPos->pos, 1.0f / rotPos->posWeight, rotPos->pos);
        return;
    }
    const float lengthSq = sum->rot[0] * sum->rot[0] + sum->rot[1] * sum->rot[1];
    const float rotScale = lengthSq != 0.0f ? I_rsqrt(lengthSq) * weightScale : 0.0f;
    if (deltaInfo.bClear)
    {
        if (lengthSq != 0.0f)
        {
            rotPos->rot[0] *= rotScale;
            rotPos->rot[1] *= rotScale;
        }
        if (rotPos->posWeight != 0.0f)
        {
            Vec3Scale(rotPos->pos, weightScale / rotPos->posWeight, rotPos->pos);
            rotPos->posWeight = weightScale;
        }
    }
    else
    {
        if (lengthSq != 0.0f)
        {
            rotPos->rot[0] = sum->rot[0] * rotScale + rotPos->rot[0];
            rotPos->rot[1] = sum->rot[1] * rotScale + rotPos->rot[1];
        }
        if (sum->posWeight != 0.0f)
        {
            Vec3Mad(rotPos->pos, weightScale / sum->posWeight, sum->pos, rotPos->pos);
            rotPos->posWeight += weightScale;
        }
    }
}

// jb_mp_s: 0x1034BE10
void XExtGetTrajRelFromXAnim(const XAnimParts *parts, float *rot, float *trans, float time, float oldTime)
{
    XAnimSetNoDelta(rot, trans);
    if (!parts->bDelta)
        return;
    XAnimSimpleRotPos rotPos = {};
    XAnimCalcRelDeltaParts(parts, 1.0f, oldTime, time, &rotPos, 1);
    XAnimGetRotPos(rotPos, rot, trans);
}

// jb_mp_s: 0x1034BEE0
void XExtGetTrajAbsFromXAnim(const char *name, float *rot, float *trans, float time)
{
    XExtGetTrajAbsFromXAnim(XAnimFindData(name), rot, trans, time);
}

// jb_mp_s: 0x1034BD20
void XExtGetTrajAbsFromXAnim(const XAnimParts *parts, float *rot, float *trans, float time)
{
    XAnimSetNoDelta(rot, trans);
    if (!parts->bDelta)
        return;
    XAnimSimpleRotPos rotPos = {};
    XAnimCalcAbsDeltaParts(parts, 1.0f, time, &rotPos);
    // Either of the two, not both as elsewhere: half a turn exactly (w is 0) counts as no turn
    if (rotPos.rot[0] != 0.0f && rotPos.rot[1] != 0.0f)
    {
        rot[0] = rotPos.rot[0];
        rot[1] = rotPos.rot[1];
    }
    Vec3Copy(rotPos.pos, trans);
}

// jb_mp_s: 0x1034C130
void XAnimGetRelDelta(const XAnim_s *anims, uint32_t animIndex, float *rot, float *trans, float time1, float time2)
{
    const XAnimEntry *anim = &anims->entries[animIndex];
    XAnimSetNoDelta(rot, trans);
    if (!IsLeafNode(anim) || !anim->parts->bDelta)
        return;
    XAnimSimpleRotPos rotPos = {};
    XAnimCalcRelDeltaParts(anim->parts, 1.0f, time1, time2, &rotPos, 0);
    XAnimGetRotPos(rotPos, rot, trans);
}

// jb_mp_s: 0x1034C030
void XAnimGetAbsDelta(const XAnim_s *anims, uint32_t animIndex, float *rot, float *trans, float time)
{
    const XAnimEntry *anim = &anims->entries[animIndex];
    XAnimSetNoDelta(rot, trans);
    if (!IsLeafNode(anim) || !anim->parts->bDelta)
        return;
    XAnimSimpleRotPos rotPos = {};
    XAnimCalcAbsDeltaParts(anim->parts, 1.0f, time, &rotPos);
    XAnimGetRotPos(rotPos, rot, trans);
}

// jb_mp_s: 0x1034CA40 (absolute, by goal weight), 0x1034CB70 (relative)
void XExtGetTrajFromXTree(const DObj_s *obj, uint32_t animIndex, bool absolute, bool useGoalWeight, float *rot,
                          float *trans)
{
    XAnimSetNoDelta(rot, trans);
    const XAnimTree_s *tree = obj->tree;
    const uint32_t infoIndex =
        tree && tree->anims && animIndex < tree->anims->size ? XAnimGetInfoIndex(tree, animIndex) : 0;
    if (!infoIndex)
        return;
    const XAnimDeltaInfo deltaInfo = {true, false, absolute, useGoalWeight};
    XAnimSimpleRotPos rotPos = {};
    XAnimCalcDeltaTree(obj, infoIndex, 1.0f, deltaInfo, &rotPos);
    XAnimGetRotPos(rotPos, rot, trans);
}

// jb_mp_s: 0x1034CF40 (for animIndex 0 and goal weights)
void XAnimCalcDelta(DObj_s *obj, uint32_t animIndex, float *rot, float *trans, bool useGoalWeight)
{
    if (DObjHasPlayer(obj))
        obj->player->player->GetRelTraj(rot, trans);
    else
        XExtGetTrajFromXTree(obj, animIndex, false, useGoalWeight, rot, trans);
    // Only here one part that is 0 is enough: without a turn the length is gone too, and half a turn is none.
    if (!DObjHasPlayer(obj) && (rot[0] == 0.0f || rot[1] == 0.0f))
    {
        rot[0] = 0.0f;
        rot[1] = 1.0f;
    }
}

// jb_mp_s: 0x1034CE10
void XAnimCalcAbsDelta(DObj_s *obj, uint32_t animIndex, float *rot, float *trans)
{
    if (DObjHasPlayer(obj))
        obj->player->player->GetAbsTraj(rot, trans);
    else
        XExtGetTrajFromXTree(obj, animIndex, true, true, rot, trans);
}

// ---- an animation without a tree ----

void XExtSetupXAnimInfo(XAnimInfo *info, const DObj_s *obj, XAnimParts *parts)
{
    memset(info, 0, sizeof(*info));
    info->notifyIndex = -1;
    info->parts = parts;
    // jb_mp_s: 0x1034DA80
    XModelNameMap modelMap[XANIM_MODEL_MAP_SIZE];
    XAnimInitModelMap(obj->models, obj->numModels, modelMap);
    info->animToModel = XAnimGetAnimMap(parts, modelMap);
}

// jb_mp_s: 0x10344F50
void XExtCleanupXAnimInfo(XAnimInfo *info)
{
    XAnim_ReleaseBlob(info->animToModel);
    info->animToModel = 0;
}

// jb_mp_s: 0x1034F970
bool XExtProcessServerSignals(XAnimInfo *info, float dtime, const DObj_s *obj)
{
    if (info->state.oldTime == 1.0f || dtime == 0.0f)
        return false;
    const XAnimParts *parts = info->parts;
    float time = parts->frequency * dtime + info->state.oldTime;
    if (time >= 1.0f)
    {
        if (!parts->bLoop)
            return XAnimProcessServerNotify(obj, info, 1.0f);
        do
        {
            time -= 1.0f;
        } while (time >= 1.0f);
    }
    return XAnimProcessServerNotify(obj, info, time);
}

bool XExtProcessClientSignals(const XAnimInfo *info, float animDtime, const DObj_s *obj)
{
    return animDtime != 0.0f && !(obj->flags & DOBJ_FLAG_RECORDED) && XAnimProcessClientNotify(info, animDtime);
}

float XExtModifyDeltaForServerSignals(XAnimInfo *info, float dtime, const DObj_s *obj)
{
    const float fracDtime = (float)((double)XAnimFindServerNoteTrackLeafNode(obj, info, dtime) * dtime + 0.001);
    return fracDtime <= dtime ? fracDtime : dtime;
}

// ---- printing ----

static void Com_sprintfPos(char *buffer, int32_t bufferSize, int32_t *bufferPos, const char *fmt, ...)
{
    if (*bufferPos >= bufferSize)
        return;
    va_list args;
    va_start(args, fmt);
    const int written = vsnprintf(buffer + *bufferPos, (size_t)(bufferSize - *bufferPos), fmt, args);
    va_end(args);
    if (written > 0)
        *bufferPos = *bufferPos + written < bufferSize ? *bufferPos + written : bufferSize - 1;
}

// jb_mp_s: 0x1034D0E0
void XAnimDisplay(const XAnimTree_s *tree, uint32_t infoIndex, int32_t depth, char *buffer, int32_t bufferSize,
                  int32_t *bufferPos)
{
    const XAnimInfo *info = &g_xAnimInfo[infoIndex];
    const XAnimState &state = info->state;
    for (int32_t i = 0; i < depth; ++i)
        Com_sprintfPos(buffer, bufferSize, bufferPos, " ");
    const char *name = XAnimGetAnimDebugName(tree->anims, info->animIndex);
    const char *color = "";
    if (state.weight == 0.0f)
        color = "^0";
    else if (state.goalWeight > state.weight)
        color = "^4";
    else if (state.goalWeight < state.weight)
        color = "^1";
    const char *notifyName = XAnim_ScriptString(info->notifyName);

    if (info->animToModel)
    {
        float delta = state.currentAnimTime - state.oldTime;
        if (delta < 0.0f)
            delta += 1.0f;
        const float realTimeDelta = info->parts->frequency == 0.0f ? 0.0f : delta / info->parts->frequency;
        if (notifyName)
            Com_sprintfPos(buffer, bufferSize, bufferPos,
                           "%s%s: (weight) %.2f -> %.2f, (time) %.2f -> %.2f, (realtimedelta) %.2f, '%s'\n", color,
                           name, state.weight, state.goalWeight, state.oldTime, state.currentAnimTime, realTimeDelta,
                           notifyName);
        else
            Com_sprintfPos(buffer, bufferSize, bufferPos,
                           "%s%s: (weight) %.2f -> %.2f, (time) %.2f -> %.2f, (realtimedelta) %.2f\n", color, name,
                           state.weight, state.goalWeight, state.oldTime, state.currentAnimTime, realTimeDelta);
        return;
    }
    const bool hasTime = XAnimHasTime(tree->anims, info->animIndex);
    if (notifyName && hasTime)
        Com_sprintfPos(buffer, bufferSize, bufferPos, "%s%s: (weight) %.2f -> %.2f, (time) %.2f -> %.2f, '%s'\n",
                       color, name, state.weight, state.goalWeight, state.oldTime, state.currentAnimTime, notifyName);
    else if (notifyName)
        Com_sprintfPos(buffer, bufferSize, bufferPos, "%s%s: (weight) %.2f -> %.2f, '%s'\n", color, name,
                       state.weight, state.goalWeight, notifyName);
    else if (hasTime)
        Com_sprintfPos(buffer, bufferSize, bufferPos, "%s%s: (weight) %.2f -> %.2f, (time) %.2f -> %.2f\n", color,
                       name, state.weight, state.goalWeight, state.oldTime, state.currentAnimTime);
    else
        Com_sprintfPos(buffer, bufferSize, bufferPos, "%s%s: (weight) %.2f -> %.2f\n", color, name, state.weight,
                       state.goalWeight);
    for (uint32_t child = info->children; child; child = g_xAnimInfo[child].next)
        XAnimDisplay(tree, child, depth + 1, buffer, bufferSize, bufferPos);
}

// jb_mp_s: 0x1034D6B0
void DObjDisplayAnim(const DObj_s *obj, const char *header)
{
    if (!obj->tree || !obj->tree->children)
    {
        XAnim_Print(CON_CHANNEL_ANIM, "%sNO TREE\n", header);
        return;
    }
    char buffer[2048];
    int32_t bufferPos = 0;
    Com_sprintfPos(buffer, sizeof(buffer), &bufferPos, "%s", header);
    XAnimDisplay(obj->tree, obj->tree->children, 0, buffer, sizeof(buffer), &bufferPos);
    Com_sprintfPos(buffer, sizeof(buffer), &bufferPos, "\n");
    XAnim_Print(CON_CHANNEL_ANIM, "%s", buffer);
}

} // namespace qos
