#pragma once

// Animation trees: which animations of a character run, how far they are and how they are mixed.
// Layouts and limits are those of jb_mp_s.dll 1.1; offsets in comments are of the 32-bit struct.

#include "database/zone/load_model.h"

#include <cstddef>
#include <cstdint>

namespace qos
{

struct DObj_s;

// 192 bones. Part bits have bone 0 as the highest bit of the first value.
constexpr int32_t DOBJ_MAX_PARTS = 192;
constexpr int32_t DOBJ_MAX_PART_BITS = DOBJ_MAX_PARTS / 32;
constexpr int32_t DOBJ_MAX_SUBMODELS = 32;
constexpr uint32_t HIGH_BIT = 0x80000000u;
constexpr uint8_t NO_BONEINDEX = 255;
constexpr uint8_t PART_NOT_IN_MODEL = 191; // of XAnimToXModel::boneIndex; its bit is always ignored

constexpr uint32_t MAX_XANIM_INFO = 4096;
constexpr int32_t MAX_XANIM_CALC_MATS = 1152;
constexpr uint32_t XANIM_MODEL_MAP_SIZE = 512;
constexpr int32_t MAX_NOTIFYLIST = 128;

inline bool PartBits_Test(const uint32_t *bits, uint32_t bone)
{
    return (bits[bone >> 5] & (HIGH_BIT >> (bone & 31))) != 0;
}
inline void PartBits_Set(uint32_t *bits, uint32_t bone)
{
    bits[bone >> 5] |= HIGH_BIT >> (bone & 31);
}

enum XAnimFlags : uint16_t
{
    XANIM_LOOP_SYNC_TIME = 0x1,
    XANIM_NONLOOP_SYNC_TIME = 0x2,
    XANIM_SYNC_ROOT = 0x4,
    XANIM_COMPLETE = 0x8,
    XANIM_ADDITIVE = 0x10,
};

struct XAnimParent
{
    uint16_t flags; // XAnimFlags
    uint16_t children;
};

struct XAnimEntry
{
    uint16_t hasParts; // 1 once XAnimCreate has set the animation
    uint16_t numAnims; // 0: an animation, otherwise a node with this many children
    uint16_t parent;
    uint16_t unknown_06;
    union
    {
        XAnimParts *parts;
        XAnimParent animParent;
    };
};

struct XAnim_s
{
    const char *debugName;
    uint32_t size;
    const char **debugAnimNames;
    XAnimEntry entries[1]; // size
};

struct XAnimTree_s
{
    XAnim_s *anims;
    uint16_t children; // the root in g_xAnimInfo; 0 when nothing plays
};

struct XAnimState
{
    float currentAnimTime; // 0 to 1; below 1 when looping
    float oldTime;
    int16_t cycleCount;
    int16_t oldCycleCount;
    float goalTime; // seconds until goalWeight
    float goalWeight;
    float weight;
    float rate;
    bool instantWeightChange;
};
static_assert(sizeof(XAnimState) == 32);

struct XAnimInfo
{
    uint16_t notifyChild; // the anim whose notetracks a synced node reports
    int16_t notifyIndex;  // next notetrack; -1: to be found
    uint16_t notifyName;  // script string
    uint16_t notifyType;
    uint16_t prev; // 0x08
    uint16_t next;
    uint16_t children;
    uint16_t parent;
    uint16_t animIndex;   // 0x10
    uint16_t animToModel; // XAnimToXModel handle; 0: a node
    union                 // 0x14
    {
        XAnimParts *parts;
        XAnimParent animParent;
    };
    XAnimState state; // 0x18
};
static_assert(offsetof(XAnimInfo, animToModel) == 0x12);

extern XAnimInfo g_xAnimInfo[MAX_XANIM_INFO];

struct XAnimSimpleRotPos
{
    float rot[2]; // z and w
    float posWeight;
    float pos[3];
};

struct XAnimDeltaInfo
{
    bool bClear;
    bool bNormQuat;
    bool bAbs;
    bool bUseGoalWeight;
};

struct XAnimNotify_s
{
    const char *name;
    uint32_t type;
    float timeFrac; // of the frame
};

struct XModelNameMap
{
    uint16_t name;
    uint16_t index;
};

// Which bone of the object each part of an animation moves.
struct XAnimToXModel
{
    uint32_t partBits[DOBJ_MAX_PART_BITS];
    uint8_t boneCount;
    uint8_t boneIndex[1]; // boneCount
};
constexpr uint32_t XANIM_TO_XMODEL_HEADER = 25;
static_assert(offsetof(XAnimToXModel, boneIndex) == XANIM_TO_XMODEL_HEADER);

struct XAnimCalcAnimInfo
{
    DObjAnimMat rotTransArray[MAX_XANIM_CALC_MATS];
    uint32_t animPartBits[DOBJ_MAX_PART_BITS]; // 0x9000
    uint32_t ignorePartBits[DOBJ_MAX_PART_BITS];
};
static_assert(offsetof(XAnimCalcAnimInfo, ignorePartBits) == 36888);

// What the animation code needs from the rest of the engine.
struct XAnimHooks
{
    // Channel 19 is the DLL's animation channel.
    void (*print)(int channel, const char *text) = nullptr;
    void (*printWarning)(int channel, const char *text) = nullptr;
    // Drops the game; must not return.
    void (*error)(const char *text) = nullptr;
    // Script strings. The defaults use the zone loader's table, which has no reference counts.
    const char *(*scriptString)(uint32_t string) = nullptr;
    uint32_t (*internString)(const char *text) = nullptr;
    void (*addRefToString)(uint32_t string) = nullptr;
    void (*removeRefToString)(uint32_t string) = nullptr;
    XAnimParts *(*findAnim)(const char *name) = nullptr;
    bool (*isDefaultAnim)(const char *name) = nullptr;
    // The curves with which the animations of cover fade in. Without it they are straight.
    float (*getBlendGraphValue)(int32_t graph, float frac) = nullptr; // 0x1027AA30
    // Scr_Notify on entity entnum with one constant string argument.
    void (*serverNotify)(uint32_t entnum, uint32_t notifyName, uint32_t notetrackName) = nullptr;
    // Scr_AddFloat to the array that is being returned.
    void (*addNotetrackTime)(float time) = nullptr;
    // level_bgs->anim_user of this thread is the server: it makes no client notifies.
    bool (*isServerThread)() = nullptr;
    // Dvar "developer" is set: keeps the names of animations. Read by XAnimInit.
    bool developer = false;
};
extern XAnimHooks g_xanimHooks;

void XAnim_Print(int channel, const char *fmt, ...);
void XAnim_PrintWarning(int channel, const char *fmt, ...);
[[noreturn]] void XAnim_Error(const char *fmt, ...);
const char *XAnim_ScriptString(uint32_t string); // null for 0

// The DLL keeps XAnimToXModel and the melded parts of a DObj as script strings of a given size.
// Here they have their own table: equal contents share one handle, and handles are counted.
uint16_t XAnim_InternBlob(const void *data, uint32_t size);
void XAnim_AddRefToBlob(uint32_t handle);
void XAnim_ReleaseBlob(uint32_t handle);
const void *XAnim_GetBlob(uint32_t handle);
uint32_t XAnim_GetBlobCount();
inline const XAnimToXModel *XAnim_GetAnimToModel(uint32_t handle)
{
    return (const XAnimToXModel *)XAnim_GetBlob(handle);
}

void XAnimInit();
void XAnimShutdown();
uint32_t XAnimGetInfoUsage();

// ---- building the trees ----

using XAnimAllocFn = void *(*)(size_t size);
using XAnimFreeFn = void (*)(void *memory, size_t size);

XAnim_s *XAnimCreateAnims(const char *debugName, uint32_t size, XAnimAllocFn alloc);
void XAnimCreate(XAnim_s *anims, uint32_t animIndex, const char *name);
void XAnimBlend(XAnim_s *anims, uint32_t animIndex, const char *name, uint32_t children, uint32_t num,
                uint32_t flags);
void XAnimSetupSyncNodes(XAnim_s *anims);
void XAnimFreeList(XAnim_s *anims);
XAnimTree_s *XAnimCreateTree(XAnim_s *anims, XAnimAllocFn alloc);
void XAnimFreeTree(XAnimTree_s *tree, XAnimFreeFn free);
void XAnimClearTree(XAnimTree_s *tree);
void XAnimCloneAnimTree(const XAnimTree_s *from, XAnimTree_s *to);
// Makes to play what from plays, keeping the infos both have.
void XAnimTransfer(const XAnimTree_s *from, XAnimTree_s *to);

// ---- questions about animations ----

inline bool IsLeafNode(const XAnimEntry *anim)
{
    return anim->numAnims == 0;
}
inline bool IsNodeAdditive(const XAnimEntry *anim)
{
    return !IsLeafNode(anim) && (anim->animParent.flags & XANIM_ADDITIVE) != 0;
}
inline XAnim_s *XAnimGetAnims(const XAnimTree_s *tree)
{
    return tree->anims;
}
const char *XAnimGetAnimName(const XAnim_s *anims, uint32_t animIndex);
const char *XAnimGetAnimDebugName(const XAnim_s *anims, uint32_t animIndex);
int32_t XAnimGetNumChildren(const XAnim_s *anims, uint32_t animIndex);
uint32_t XAnimGetChildAt(const XAnim_s *anims, uint32_t animIndex, uint32_t childIndex);
bool XAnimIsPrimitive(const XAnim_s *anims, uint32_t animIndex);
bool XAnimIsLooped(const XAnim_s *anims, uint32_t animIndex);
bool XAnimHasTime(const XAnim_s *anims, uint32_t animIndex);
bool XAnimNotetrackExists(const XAnim_s *anims, uint32_t animIndex, uint32_t name);
void XAnimAddNotetrackTimesToScriptArray(const XAnim_s *anims, uint32_t animIndex, uint32_t name);
float XAnimGetLength(const XAnim_s *anims, uint32_t animIndex);
int32_t XAnimGetLengthMsec(const XAnim_s *anims, uint32_t animIndex);
int32_t XAnimGetLengthMsec(const char *name);

// ---- what plays ----

uint32_t XAnimGetInfoIndex(const XAnimTree_s *tree, uint32_t animIndex);
float XAnimGetTime(const XAnimTree_s *tree, uint32_t animIndex);
float XAnimGetWeight(const XAnimTree_s *tree, uint32_t animIndex);
bool XAnimHasFinished(const XAnimTree_s *tree, uint32_t animIndex);
XAnimParts *XAnimFindData(const char *name);
void XAnimSetTime(XAnimTree_s *tree, uint32_t animIndex, float time);
void XAnimSetAnimRate(XAnimTree_s *tree, uint32_t animIndex, float rate);

// The weight reaches goalWeight over goalTime seconds. 0, or 1 or 2 when the script call was wrong.
int32_t XAnimSetGoalWeight(DObj_s *obj, uint32_t animIndex, float goalWeight, float goalTime, float rate,
                           uint32_t notifyName, uint32_t notifyType, bool restart);
// Also sets the parents that have no weight to 1.
int32_t XAnimSetCompleteGoalWeight(DObj_s *obj, uint32_t animIndex, float goalWeight, float goalTime, float rate,
                                   uint32_t notifyName, uint32_t notifyType, bool restart);
// Also fades the siblings out.
int32_t XAnimSetGoalWeightKnob(DObj_s *obj, uint32_t animIndex, float goalWeight, float goalTime, float rate,
                               uint32_t notifyName, uint32_t notifyType, bool restart);
// The same for every parent below rootIndex.
int32_t XAnimSetGoalWeightKnobAll(DObj_s *obj, uint32_t animIndex, uint32_t rootIndex, float goalWeight,
                                  float goalTime, float rate, uint32_t notifyName, uint32_t notifyType, bool restart);
int32_t XAnimSetCompleteGoalWeightKnob(DObj_s *obj, uint32_t animIndex, float goalWeight, float goalTime, float rate,
                                       uint32_t notifyName, uint32_t notifyType, bool restart);
int32_t XAnimSetCompleteGoalWeightKnobAll(DObj_s *obj, uint32_t animIndex, uint32_t rootIndex, float goalWeight,
                                          float goalTime, float rate, uint32_t notifyName, uint32_t notifyType,
                                          bool restart);
void XAnimClearGoalWeight(XAnimTree_s *tree, uint32_t animIndex, float blendTime);
void XAnimClearTreeGoalWeights(XAnimTree_s *tree, uint32_t animIndex, float blendTime);
// Only the children of animIndex.
void XAnimClearTreeGoalWeightsStrict(XAnimTree_s *tree, uint32_t animIndex, float blendTime);

// ---- time ----

void DObjInitServerTime(DObj_s *obj, float dtime);
void DObjUpdateClientInfo(DObj_s *obj, float dtime, bool notify);
// True when it stopped at a notetrack: call it again with what is left of the frame.
bool DObjUpdateServerInfo(DObj_s *obj, float dtime);
int32_t DObjGetClientNotifyList(const XAnimNotify_s **notifyList);
void DObjTransfer(DObj_s *toObj, const DObj_s *fromObj, float dtime);

void XAnimUpdateOldTime(DObj_s *obj, uint32_t infoIndex, const XAnimState *syncState, float dtime,
                        bool parentHasWeight, bool *childHasTimeForParent);
void XAnimUpdateTimeAndNotetrack(const DObj_s *obj, uint32_t infoIndex, float dtime, bool notify);
// The part of dtime until the next notetrack the server must report; 1 when there is none.
float XAnimFindServerNoteTrack(const DObj_s *obj, uint32_t infoIndex, float dtime);

// ---- delta motion ----

// rot is the z and w of a quaternion and is not normalized.
void XAnimGetRelDelta(const XAnim_s *anims, uint32_t animIndex, float *rot, float *trans, float time1, float time2);
void XAnimGetAbsDelta(const XAnim_s *anims, uint32_t animIndex, float *rot, float *trans, float time);
void XAnimCalcDelta(DObj_s *obj, uint32_t animIndex, float *rot, float *trans, bool useGoalWeight);
void XAnimCalcAbsDelta(DObj_s *obj, uint32_t animIndex, float *rot, float *trans);
void XAnimCalcDeltaTree(const DObj_s *obj, uint32_t infoIndex, float weightScale, XAnimDeltaInfo deltaInfo,
                        XAnimSimpleRotPos *rotPos);

// ---- the same work for an animation that is not in a tree (the animation player) ----

void XExtSetupXAnimInfo(XAnimInfo *info, const DObj_s *obj, XAnimParts *parts);
void XExtCleanupXAnimInfo(XAnimInfo *info);
// The normalized pose of one animation; sets the bits of its bones in matBits.
void XExtCalcPose(const DObj_s *obj, const XAnimInfo *info, const uint32_t *ignorePartBits, DObjAnimMat *mats,
                  uint32_t *matBits);
// The pose of the whole tree of obj. Bones that no animation moves are not in matBits.
void XExtGetAnimPoseFromXAnimTree(const DObj_s *obj, const uint32_t *ignorePartBits, DObjAnimMat *mats,
                                  uint32_t *matBits);
bool XExtProcessServerSignals(XAnimInfo *info, float dtime, const DObj_s *obj);
// animDtime: the step in animation time.
bool XExtProcessClientSignals(const XAnimInfo *info, float animDtime, const DObj_s *obj);
float XExtModifyDeltaForServerSignals(XAnimInfo *info, float dtime, const DObj_s *obj);
float XExtModifyDeltaXTreeForServerSignals(float dtime, const DObj_s *obj);
void XExtGetTrajRelFromXAnim(const XAnimParts *parts, float *rot, float *trans, float time, float oldTime);
void XExtGetTrajAbsFromXAnim(const char *name, float *rot, float *trans, float time);
void XExtGetTrajAbsFromXAnim(const XAnimParts *parts, float *rot, float *trans, float time);
void XExtGetTrajFromXTree(const DObj_s *obj, uint32_t animIndex, bool absolute, bool useGoalWeight, float *rot,
                          float *trans);

// ---- poses (xanim_calc.cpp) ----

// Adds one animation at the time of info, weighted, to the bones. Quaternions are left unnormalized.
void XAnimCalcLeaf(const XAnimInfo *info, float weightScale, DObjAnimMat *rotTransArray, XAnimCalcAnimInfo *animInfo);
void XAnimCalc(const DObj_s *obj, const XAnimInfo *info, float weightScale, bool clear, bool normQuat,
               XAnimCalcAnimInfo *animInfo, int32_t rotTransArrayIndex, DObjAnimMat *rotTransArray);
void XAnimClearRotTransArray(int32_t numBones, DObjAnimMat *rotTransArray, const uint32_t *ignorePartBits);
void XAnimNormalizeRotScaleTransArray(int32_t numBones, const uint32_t *ignorePartBits, float weightScale,
                                      DObjAnimMat *rotTransArray);
// rot: z and w times 32767.
void XAnim_CalcDeltaForTime(const XAnimParts *parts, float time, float *rotDelta, float *posDelta);

// ---- which bone is which part ----

void XAnimInitModelMap(XModel *const *models, uint32_t numModels, XModelNameMap *modelMap);
uint16_t XAnimGetAnimMap(const XAnimParts *parts, const XModelNameMap *modelMap);
// After the models of an object changed.
void XAnimResetAnimMap(const DObj_s *obj, uint32_t infoIndex);

// ---- printing ----

void XAnimDisplay(const XAnimTree_s *tree, uint32_t infoIndex, int32_t depth, char *buffer, int32_t bufferSize,
                  int32_t *bufferPos);
void DObjDisplayAnim(const DObj_s *obj, const char *header);

} // namespace qos
