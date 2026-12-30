#pragma once

// A DObj is an animated thing made of one or more models. Its bones are those of its models one after another.
// Layouts and limits are those of jb_mp_s.dll 1.1; offsets in comments are of the 32-bit struct (188 bytes).

#include "xanim.h"

#include <cstring>

namespace qos
{

namespace Player
{
class AnimationPlayer;
}

enum DObjFlags : uint16_t
{
    DOBJ_FLAG_SERVER = 0x1,
    DOBJ_FLAG_LOCAL_PLAYER = 0x2,
    DOBJ_FLAG_RECORDED = 0x4, // plays without notifies
    // Its skeleton is made by the owner before the renderer takes it. The renderer then takes the bones that are there.
    DOBJ_FLAG_POSED = 0x8,
};

struct DSkelPartBits
{
    uint32_t anim[DOBJ_MAX_PART_BITS];    // has a local rotation and translation in mat
    uint32_t control[DOBJ_MAX_PART_BITS]; // its rotation is in the space of the object, not of the parent
    uint32_t skel[DOBJ_MAX_PART_BITS];    // mat is final
};

struct DSkel
{
    DSkelPartBits partBits;
    int32_t timeStamp;
    DObjAnimMat *mat; // one for each bone, from the owner's frame memory
};

struct DObjPlayer
{
    Player::AnimationPlayer *player;
    bool active;            // 0x04
    bool isSceneAnim;       // 0x05
    bool freeWithSceneAnim; // 0x06
    float trans[3];         // 0x08, the offset of the object while the player is away from it
    float angles[3];
};

// Who sees the object. (0x102B3170; 0x103AB450, 0x103C7620)
enum DObjSceneFlags : uint32_t
{
    DOBJ_SCENE_PLAYER = 1,      // can have the player's shadow map
    DOBJ_SCENE_NO_SHADOW = 2,   // only for the camera
    DOBJ_SCENE_SHADOW_ONLY = 4, // not for the camera
    DOBJ_SCENE_NO_DYNAMIC_LIGHTS = 8, // (0x10399AC0)
};

struct DObj_s
{
    XAnimTree_s *tree;
    DObjPlayer *player;
    uint16_t duplicateParts; // 0x08, DObjDuplicateParts handle
    uint16_t entnum;         // entity number + 1; 0: none
    uint8_t duplicatePartsSize;
    uint8_t numModels;
    uint8_t numBones;
    uint8_t pad_0F;
    uint32_t ignoreCollision; // 0x10, a bit for each model
    int32_t locked;           // 0 or 1, see DObjLock
    DSkel skel;       // 0x18
    float radius;     // 0x68
    uint32_t fadeMask; // a bit for each model
    float fadeAlpha;
    uint32_t materialTime;
    uint32_t unknown_78;
    uint32_t uniqueId; // 0x7C, new with every DObjCreate
    uint32_t sceneFlags; // 0x80, DObjSceneFlags. Set by CG_Player, read by the renderer
    uint32_t hidePartBits[DOBJ_MAX_PART_BITS]; // 0x84
    float offsetTrans[3];                      // 0x9C
    float offsetAngles[3];                     // 0xA8
    int16_t localClientIndex;                  // 0xB4, negative on the server
    uint16_t flags;                            // DObjFlags
    XModel **models; // 0xB8, numModels, followed by one byte for each: the parent bone or NO_BONEINDEX
};

struct DObjModel_s
{
    XModel *model;
    uint16_t boneName; // the bone it hangs on; 0: its bones join those of the same name in the models before it
    bool ignoreCollision;
};

struct DObjTrace_s
{
    float fraction;
    int32_t surfaceflags;
    float normal[3];
    uint16_t modelIndex; // 0x14
    uint16_t partName;
    uint16_t partGroup;
};

// Bones that are the same as a bone of an earlier model.
struct DObjDuplicateParts
{
    uint32_t partBits[DOBJ_MAX_PART_BITS];
    uint8_t pairs[1]; // bone + 1, original bone + 1; ends with 0
};
static_assert(offsetof(DObjDuplicateParts, pairs) == 24);

inline const DObjDuplicateParts *DObjGetDuplicateParts(const DObj_s *obj)
{
    return (const DObjDuplicateParts *)XAnim_GetBlob(obj->duplicateParts);
}
inline const uint8_t *DObjGetModelParents(const DObj_s *obj)
{
    return (const uint8_t *)&obj->models[obj->numModels];
}

// ---- making and freeing ----

void DObjInit();
void DObjShutdown();
void DObjCreate(const DObjModel_s *dobjModels, uint32_t numModels, XAnimTree_s *tree, DObj_s *obj, uint32_t entnum);
void DObjCreateExt(const DObjModel_s *dobjModels, uint32_t numModels, XAnimTree_s *tree, DObj_s *obj, uint32_t entnum,
                   bool isServer, bool isLocalPlayer, int32_t localClientIndex);
// The tree is left alone.
void DObjFree(DObj_s *obj);
void DObjSetTree(DObj_s *obj, XAnimTree_s *tree);
void DObjGetCreateParms(const DObj_s *obj, DObjModel_s *dobjModels, uint16_t *numModels, XAnimTree_s **tree,
                        uint16_t *entnum);
void DObjDumpInfo(const DObj_s *obj);

// While zones are exchanged an object is only a list of its models. Its bones are looked up again afterwards,
// because the new models can be different.
struct SavedDObj
{
    uint16_t boneNames[DOBJ_MAX_SUBMODELS];
    XModel **models;
    uint32_t ignoreCollision;
    uint16_t numModels;
    uint16_t entnum;
    bool isServer;
    bool isLocalPlayer;
    int32_t localClientIndex;
    XAnimTree_s *tree;
    DObjPlayer *player;
    uint32_t hidePartBits[DOBJ_MAX_PART_BITS];
};
static_assert(sizeof(SavedDObj) <= offsetof(DObj_s, models));
void DObjArchive(DObj_s *obj);
void DObjUnarchive(DObj_s *obj);

// ---- the animation player ----

inline bool DObjHasPlayer(const DObj_s *obj)
{
    return obj && obj->player && obj->player->active && obj->player->player;
}
void DObjCreatePlayer(DObj_s *obj);
void DObjFreePlayer(DObj_s *obj);
// Takes the player out, with the offset; it can be put on another object.
DObjPlayer *DObjUnattachPlayer(DObj_s *obj);
void DObjAttachPlayer(DObj_s *obj, DObjPlayer *player);
bool DObjIsSceneAnim(const DObj_s *obj);
void DObjSetSceneAnim(DObj_s *obj, bool sceneAnim);
bool DObjHasOffset(const DObj_s *obj);

// ---- bones ----

const char *DObjGetName(const DObj_s *obj);
const char *DObjGetBoneName(const DObj_s *obj, int32_t boneIndex);
const char *DObjGetModelParentBoneName(const DObj_s *obj, int32_t modelIndex);
// index: the bone where the name was last found, or 254. NO_BONEINDEX when it is known to be missing.
bool DObjGetBoneIndex(const DObj_s *obj, uint32_t name, uint8_t *index);
bool DObjGetModelBoneIndex(const DObj_s *obj, const char *modelName, uint32_t name, uint8_t *index);
bool DObjGetModelBoneIndex(const DObj_s *obj, int32_t modelIndex, uint32_t name, uint8_t *index);
void DObjGetBoneInfo(const DObj_s *obj, XBoneInfo **boneInfo);
void DObjGetHidePartBits(const DObj_s *obj, uint32_t *partBits);
void DObjSetHidePartBits(DObj_s *obj, const uint32_t *partBits);
// The bone and everything it hangs on.
void DObjGetHierarchyBits(const DObj_s *obj, int32_t boneIndex, uint32_t *partBits);
// Adds the parents of all bones in partBits.
void DObjCompleteHierarchyBits(const DObj_s *obj, uint32_t *partBits);
void DObjGetBasePoseMatrix(const DObj_s *obj, uint8_t boneIndex, DObjAnimMat *outMat);

// ---- fading ----

float DObjGetBoneAlpha(const DObj_s *obj, int32_t boneIndex);
inline void DObjSetFadeMask(DObj_s *obj, uint32_t mask)
{
    obj->fadeMask = mask;
}
inline void DObjSetFadeAlpha(DObj_s *obj, float alpha)
{
    obj->fadeAlpha = alpha;
}

// ---- skeleton ----

// The owner gives memory for numBones matrices and a time stamp; the pose is then built bone by bone on demand.
inline size_t DObjGetAllocSkelSize(const DObj_s *obj)
{
    return obj->numBones * sizeof(DObjAnimMat);
}
inline bool DObjSkelExists(const DObj_s *obj, int32_t timeStamp)
{
    return obj->skel.mat && obj->skel.timeStamp == timeStamp;
}
void DObjCreateSkel(DObj_s *obj, DObjAnimMat *mat, int32_t timeStamp);
void DObjClearSkel(DObj_s *obj); // forgets the bones, keeps the memory
void DObjSkelClear(DObj_s *obj);
bool DObjSkelAreBonesUpToDate(const DObj_s *obj, const uint32_t *partBits);
void DObjSkelSetSkel(DObj_s *obj, const uint32_t *partBits);
bool DObjSetRotTransIndex(DObj_s *obj, const uint32_t *partBits, int32_t boneIndex);
bool DObjSetSkelRotTransIndex(DObj_s *obj, const uint32_t *partBits, int32_t boneIndex);
bool DObjSetControlRotTransIndex(DObj_s *obj, const uint32_t *partBits, int32_t boneIndex, bool local);
// Before DObjCalcSkel: replaces what the animation does with a bone. Angles are in degrees.
void DObjSetLocalTag(DObj_s *obj, const uint32_t *partBits, uint32_t boneIndex, const float *trans,
                     const float *angles);
void DObjSetControlTagAngles(DObj_s *obj, const uint32_t *partBits, uint32_t boneIndex, const float *angles,
                             const float *trans);
void DObjSetControlTagQuat(DObj_s *obj, const uint32_t *partBits, uint32_t boneIndex, const float *quat);

// Local rotations from the animations; bones without one get the pose of the model.
// The hidden parameter of the DLL, the bits that stay, is 0: every bone that is not up to date yet.
void DObjCalcAnim(DObj_s *obj, const uint32_t *partBits);
// Final matrices of the bones in partBits, which must have their parents in it. The lock of the object must be held.
void DObjCalcSkel(DObj_s *obj, const uint32_t *partBits);
void DObjCalcBaseAnim(const DObj_s *obj, DObjAnimMat *mat, const uint32_t *partBits);
void DObjCalcBaseSkel(const DObj_s *obj, DObjAnimMat *mat, const uint32_t *partBits);

// Hands from inverse kinematics, between the first model and those that hang on it (0x1033CA80).
struct DObjSkelHooks
{
    bool (*isIKEntity)(const DObj_s *obj) = nullptr;
    void (*setIKPartBits)(const DObj_s *obj, uint32_t *partBits) = nullptr;
    // True: IK before the bones are chained, where that is possible (ik_optimization, 0x10330540).
    bool (*isOptimized)() = nullptr;
    void (*process)(DObj_s *obj, bool beforeLocal, const uint32_t *partBits) = nullptr;
    void (*freeEntity)(int32_t entnum, bool isServer) = nullptr;
};
extern DObjSkelHooks g_dobjSkelHooks;

class DObjLock
{
public:
    explicit DObjLock(DObj_s *obj);
    ~DObjLock();
    DObjLock(const DObjLock &) = delete;
    DObjLock &operator=(const DObjLock &) = delete;

private:
    DObj_s *m_obj;
};

// ---- bounds and collision ----

void DObjGetBounds(const DObj_s *obj, float *mins, float *maxs);
int32_t DObjGetContents(const DObj_s *obj);
bool DObjHasContents(const DObj_s *obj, int32_t contentmask);
// Bones needed for the traces, with their parents.
void DObjTracelinePartBits(const DObj_s *obj, uint32_t *partBits);
void DObjGeomTracelinePartBits(const DObj_s *obj, int32_t contentmask, uint32_t *partBits);
// Against the box of each bone, in the space of the object. priorityMap: for each hit location, 0 and 1 are no hit
// and take the parent's; a higher value wins over a nearer hit. trace->fraction must be set.
void DObjTraceline(const DObj_s *obj, const float *start, const float *end, const uint8_t *priorityMap,
                   DObjTrace_s *trace);
// Against the triangles of the models.
void DObjGeomTraceline(const DObj_s *obj, const float *localStart, const float *localEnd, int32_t contentmask,
                       DObjTrace_s *results);

// ---- the renderer ----

struct DObjSkelMat
{
    float axis[3][4];
    float origin[4];
};
static_assert(sizeof(DObjSkelMat) == 64);

// What moves a vertex from the bind pose of the model to the pose of the object.
void DObjSkelMat_FromAnimMat(const DObjAnimMat *baseMat, const DObjAnimMat *boneMat, DObjSkelMat *out);
void DObjGetSkelMats(const DObj_s *obj, const uint32_t *partBits, DObjSkelMat *skelMats);
// Number of surfaces and all bones they use. lods: the LOD of each model, negative for none.
int32_t DObjGetSurfaces(const DObj_s *obj, uint32_t *partBits, const int8_t *lods);
// The box around the bones that are in partBits, moved by viewOffset.
void DObjGetSkelBounds(const DObj_s *obj, const uint32_t *partBits, const float *offset, float *mins, float *maxs);

} // namespace qos
