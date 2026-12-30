#include "dobj.h"

#include "anim_player.h"
#include "xanim_math.h"
#include "xmodel.h"

#include <atomic>
#include <cassert>
#include <cstdlib>
#include <thread>

namespace qos
{

using namespace anim_math;

constexpr int CON_CHANNEL_ANIM = 19;

static uint16_t s_noDuplicateParts;
static std::atomic<uint32_t> s_nextUniqueId;

void DObjInit()
{
    const uint8_t empty[sizeof(uint32_t) * DOBJ_MAX_PART_BITS + 1] = {};
    s_noDuplicateParts = XAnim_InternBlob(empty, sizeof(empty));
}

// jb_mp_s: 0x10349730
void DObjShutdown()
{
    XAnim_ReleaseBlob(s_noDuplicateParts);
    s_noDuplicateParts = 0;
}

DObjLock::DObjLock(DObj_s *obj) : m_obj(obj)
{
    if (!m_obj)
        return;
    std::atomic_ref<int32_t> locked(m_obj->locked);
    for (int32_t expected = 0; !locked.compare_exchange_weak(expected, 1); expected = 0)
        std::this_thread::yield();
}

DObjLock::~DObjLock()
{
    if (m_obj)
        std::atomic_ref<int32_t>(m_obj->locked).store(0);
}

// ---- printing ----

static const char *DObjPrintName(const char *name)
{
    return name ? name : "(null)";
}

// jb_mp_s: 0x103491A0
static void DObjDumpCreationInfo(const DObjModel_s *dobjModels, uint32_t numModels)
{
    int32_t boneIndex = 0;
    for (uint32_t i = 0; i < numModels; ++i)
    {
        const XModel *model = dobjModels[i].model;
        XAnim_Print(CON_CHANNEL_ANIM, "Model '%s':\n", model->name);
        for (int32_t bone = 0; bone < model->numBones; ++bone)
            XAnim_Print(CON_CHANNEL_ANIM, "Bone %d: '%s'\n", boneIndex++,
                        DObjPrintName(XAnim_ScriptString(model->boneNames[bone])));
    }
}

// jb_mp_s: 0x10349230
void DObjDumpInfo(const DObj_s *obj)
{
    if (!obj)
    {
        XAnim_Print(CON_CHANNEL_ANIM, "No Dobj\n");
        return;
    }
    XAnim_Print(CON_CHANNEL_ANIM, "\nModels:\n");
    int32_t boneIndex = 0;
    for (int32_t i = 0; i < obj->numModels; ++i)
    {
        XAnim_Print(CON_CHANNEL_ANIM, "%d: '%s'\n", boneIndex, obj->models[i]->name);
        boneIndex += obj->models[i]->numBones;
    }
    XAnim_Print(CON_CHANNEL_ANIM, "\nBones:\n");
    for (int32_t i = 0; i < obj->numBones; ++i)
        XAnim_Print(CON_CHANNEL_ANIM, "Bone %d: '%s'\n", i, DObjPrintName(DObjGetBoneName(obj, i)));
    if (obj->duplicateParts)
    {
        XAnim_Print(CON_CHANNEL_ANIM, "\nPart duplicates:\n");
        for (const uint8_t *pos = DObjGetDuplicateParts(obj)->pairs; *pos; pos += 2)
            XAnim_Print(CON_CHANNEL_ANIM, "%d ('%s') -> %d ('%s')\n", pos[0] - 1,
                        DObjPrintName(DObjGetBoneName(obj, pos[0] - 1)), pos[1] - 1,
                        DObjPrintName(DObjGetBoneName(obj, pos[1] - 1)));
    }
    else
    {
        XAnim_Print(CON_CHANNEL_ANIM, "\nNo part duplicates.\n");
    }
    XAnim_Print(CON_CHANNEL_ANIM, "\n");
}

// ---- making and freeing ----

// Hangs the models on each other and finds the bones they have in common.
// jb_mp_s: 0x103493C0 (the name GetLowercaseStringOfSize there is wrong)
static void DObjCreateDuplicateParts(DObj_s *obj, const DObjModel_s *dobjModels, uint32_t numModels)
{
    if (numModels > (uint32_t)DOBJ_MAX_SUBMODELS)
        XAnim_Error("dobj has %u models, more than %d", numModels, DOBJ_MAX_SUBMODELS);

    struct
    {
        uint32_t partBits[DOBJ_MAX_PART_BITS];
        uint8_t pairs[2 * DOBJ_MAX_PARTS + 1];
    } duplicateParts = {};
    static_assert(offsetof(decltype(duplicateParts), pairs) == offsetof(DObjDuplicateParts, pairs));

    XModel *models[DOBJ_MAX_SUBMODELS];
    uint8_t modelParents[DOBJ_MAX_SUBMODELS];
    int32_t firstBone[DOBJ_MAX_SUBMODELS];
    int32_t boneCount = 0;
    uint32_t pairsLength = 0;

    // The nearest model before this one that has the bone.
    const auto findBone = [&](uint32_t before, uint32_t name, uint8_t *index) {
        for (int32_t i = (int32_t)before - 1; i >= 0; --i)
        {
            if (XModelGetBoneIndex(models[i], name, firstBone[i], index))
                return true;
        }
        return false;
    };

    for (uint32_t i = 0; i < numModels; ++i)
    {
        const DObjModel_s *dobjModel = &dobjModels[i];
        XModel *model = dobjModel->model;
        firstBone[i] = boneCount;
        models[i] = model;
        modelParents[i] = NO_BONEINDEX;
        boneCount += model->numBones;
        if (boneCount > DOBJ_MAX_PARTS)
        {
            DObjDumpCreationInfo(dobjModels, numModels);
            XAnim_Error("dobj for xmodel '%s' has more than %d bones (see console for details)", models[0]->name,
                        DOBJ_MAX_PARTS);
        }
        if (dobjModel->ignoreCollision)
            obj->ignoreCollision |= 1u << i;
        if (!i)
            continue;

        const char *boneName = XAnim_ScriptString(dobjModel->boneName);
        if (boneName && *boneName)
        {
            if (!findBone(i, dobjModel->boneName, &modelParents[i]))
                XAnim_PrintWarning(CON_CHANNEL_ANIM,
                                   "WARNING: Part '%s' not found in model '%s' or any of its descendants\n", boneName,
                                   models[0]->name);
            continue;
        }
        bool rootMeld = false;
        for (int32_t bone = 0; bone < model->numBones; ++bone)
        {
            uint8_t original;
            if (!findBone(i, model->boneNames[bone], &original))
                continue;
            if (!bone)
                rootMeld = true;
            const int32_t duplicate = firstBone[i] + bone;
            PartBits_Set(duplicateParts.partBits, (uint32_t)duplicate);
            duplicateParts.pairs[pairsLength++] = (uint8_t)(duplicate + 1);
            duplicateParts.pairs[pairsLength++] = (uint8_t)(original + 1);
        }
        if (!rootMeld)
            XAnim_PrintWarning(CON_CHANNEL_ANIM,
                               "WARNING: Attempting to meld model, but root part '%s' of model '%s' not found in model "
                               "'%s' or any of its descendants\n",
                               DObjPrintName(XAnim_ScriptString(model->boneNames[0])), model->name, models[0]->name);
    }

    obj->numModels = (uint8_t)numModels;
    obj->numBones = (uint8_t)boneCount;
    obj->models = (XModel **)malloc(numModels * (sizeof(XModel *) + 1));
    memcpy(obj->models, models, numModels * sizeof(XModel *));
    memcpy(&obj->models[numModels], modelParents, numModels);

    if (pairsLength)
    {
        const uint32_t size = (uint32_t)offsetof(DObjDuplicateParts, pairs) + pairsLength + 1;
        // Kept as in the DLL, though a byte is too small for more than 115 pairs; the blob knows its own size.
        obj->duplicatePartsSize = (uint8_t)size;
        obj->duplicateParts = XAnim_InternBlob(&duplicateParts, size);
    }
    else
    {
        obj->duplicatePartsSize = (uint8_t)offsetof(DObjDuplicateParts, pairs) + 1;
        obj->duplicateParts = s_noDuplicateParts;
    }
}

// jb_mp_s: 0x103479D0
static void DObjComputeBounds(DObj_s *obj)
{
    float radius = 0.0f;
    for (int32_t i = 0; i < obj->numModels; ++i)
        radius += obj->models[i]->radius;
    obj->radius = radius;
}

void DObjSetTree(DObj_s *obj, XAnimTree_s *tree)
{
    obj->tree = tree;
    if (tree && tree->children)
        XAnimResetAnimMap(obj, tree->children);
}

// jb_mp_s: 0x10349DD0
void DObjCreate(const DObjModel_s *dobjModels, uint32_t numModels, XAnimTree_s *tree, DObj_s *obj, uint32_t entnum)
{
    assert(numModels > 0 && s_noDuplicateParts);
    memset(&obj->skel, 0, sizeof(obj->skel));
    obj->duplicatePartsSize = 0;
    obj->duplicateParts = 0;
    obj->ignoreCollision = 0;
    obj->locked = 0;
    obj->entnum = (uint16_t)entnum;
    obj->fadeMask = 0;
    obj->fadeAlpha = 1.0f;
    obj->uniqueId = s_nextUniqueId++;
    obj->sceneFlags = 0;
    memset(obj->hidePartBits, 0, sizeof(obj->hidePartBits));
    Vec3Clear(obj->offsetTrans);
    Vec3Clear(obj->offsetAngles);
    DObjCreateDuplicateParts(obj, dobjModels, numModels);
    DObjComputeBounds(obj);
    DObjSetTree(obj, tree);
    obj->player = nullptr;
    obj->flags = 0;
    obj->localClientIndex = -1;
}

// jb_mp_s: 0x10349EB0
void DObjCreateExt(const DObjModel_s *dobjModels, uint32_t numModels, XAnimTree_s *tree, DObj_s *obj, uint32_t entnum,
                   bool isServer, bool isLocalPlayer, int32_t localClientIndex)
{
    DObjCreate(dobjModels, numModels, tree, obj, entnum);
    if (isServer)
        obj->flags |= DOBJ_FLAG_SERVER;
    if (isLocalPlayer)
        obj->flags |= DOBJ_FLAG_LOCAL_PLAYER;
    obj->localClientIndex = (int16_t)localClientIndex;
}

// jb_mp_s: 0x10349A50
void DObjFree(DObj_s *obj)
{
    free(obj->models);
    obj->models = nullptr;
    obj->numModels = 0;
    obj->tree = nullptr;
    DObjFreePlayer(obj);
    if (obj->duplicateParts != s_noDuplicateParts)
        XAnim_ReleaseBlob(obj->duplicateParts);
    obj->duplicatePartsSize = 0;
    obj->duplicateParts = 0;
}

// jb_mp_s: 0x103478D0
void DObjGetCreateParms(const DObj_s *obj, DObjModel_s *dobjModels, uint16_t *numModels, XAnimTree_s **tree,
                        uint16_t *entnum)
{
    *numModels = obj->numModels;
    *tree = obj->tree;
    *entnum = obj->entnum;
    const uint8_t *modelParents = DObjGetModelParents(obj);
    int32_t firstBone[DOBJ_MAX_SUBMODELS];
    int32_t boneIndex = 0;
    for (int32_t i = 0; i < obj->numModels; ++i)
    {
        firstBone[i] = boneIndex;
        boneIndex += obj->models[i]->numBones;
        dobjModels[i].model = obj->models[i];
        dobjModels[i].boneName = 0;
        dobjModels[i].ignoreCollision = (obj->ignoreCollision & (1u << i)) != 0;
        const int32_t parent = modelParents[i];
        if (parent == NO_BONEINDEX)
            continue;
        for (int32_t m = i - 1; m >= 0; --m)
        {
            if (parent >= firstBone[m])
            {
                dobjModels[i].boneName = obj->models[m]->boneNames[parent - firstBone[m]];
                break;
            }
        }
    }
}

// jb_mp_s: 0x10349C80
void DObjArchive(DObj_s *obj)
{
    DObjModel_s dobjModels[DOBJ_MAX_SUBMODELS];
    SavedDObj saved = {};
    DObjGetCreateParms(obj, dobjModels, &saved.numModels, &saved.tree, &saved.entnum);
    saved.player = DObjHasPlayer(obj) ? DObjUnattachPlayer(obj) : nullptr;
    saved.models = obj->models;
    saved.isServer = (obj->flags & DOBJ_FLAG_SERVER) != 0 || obj->localClientIndex < 0;
    saved.isLocalPlayer = (obj->flags & DOBJ_FLAG_LOCAL_PLAYER) != 0;
    saved.localClientIndex = obj->localClientIndex;
    memcpy(saved.hidePartBits, obj->hidePartBits, sizeof(saved.hidePartBits));
    for (uint32_t i = 0; i < saved.numModels; ++i)
    {
        saved.boneNames[i] = dobjModels[i].boneName;
        if (dobjModels[i].ignoreCollision)
            saved.ignoreCollision |= 1u << i;
    }
    obj->models = nullptr;
    DObjFree(obj);
    memcpy(obj, &saved, sizeof(saved));
}

// jb_mp_s: 0x10349F00
void DObjUnarchive(DObj_s *obj)
{
    SavedDObj saved;
    memcpy(&saved, obj, sizeof(saved));
    DObjModel_s dobjModels[DOBJ_MAX_SUBMODELS];
    for (uint32_t i = 0; i < saved.numModels; ++i)
    {
        dobjModels[i].model = saved.models[i];
        dobjModels[i].boneName = saved.boneNames[i];
        dobjModels[i].ignoreCollision = (saved.ignoreCollision & (1u << i)) != 0;
    }
    free(saved.models);
    DObjCreateExt(dobjModels, saved.numModels, saved.tree, obj, saved.entnum, saved.isServer, saved.isLocalPlayer,
                  saved.localClientIndex);
    memcpy(obj->hidePartBits, saved.hidePartBits, sizeof(obj->hidePartBits));
    if (saved.player)
        DObjAttachPlayer(obj, saved.player);
}

// ---- the animation player ----

// jb_mp_s: 0x10347BF0
bool DObjHasOffset(const DObj_s *obj)
{
    return Vec3Dot(obj->offsetAngles, obj->offsetAngles) != 0.0f || Vec3Dot(obj->offsetTrans, obj->offsetTrans) != 0.0f;
}

// jb_mp_s: 0x10349960
void DObjCreatePlayer(DObj_s *obj)
{
    if (obj->player)
        return;
    DObjPlayer *player = new DObjPlayer{};
    player->player = new Player::AnimationPlayer(obj);
    player->active = true;
    obj->player = player;
}

// jb_mp_s: 0x10349890
void DObjFreePlayer(DObj_s *obj)
{
    if (!obj->player)
        return;
    delete obj->player->player;
    delete obj->player;
    obj->player = nullptr;
}

// jb_mp_s: 0x10349780
DObjPlayer *DObjUnattachPlayer(DObj_s *obj)
{
    if (!obj)
        return nullptr;
    DObjPlayer *player = obj->player;
    obj->player = nullptr;
    if (player)
    {
        Vec3Copy(obj->offsetAngles, player->angles);
        Vec3Copy(obj->offsetTrans, player->trans);
        if (player->player)
            player->player->DetachFromDObj();
    }
    return player;
}

// jb_mp_s: 0x10349AE0
void DObjAttachPlayer(DObj_s *obj, DObjPlayer *player)
{
    if (!obj)
        return;
    DObjFreePlayer(obj);
    obj->player = player;
    if (!player)
        return;
    if (player->player)
        player->player->AttachToDObj(obj);
    Vec3Copy(player->angles, obj->offsetAngles);
    Vec3Copy(player->trans, obj->offsetTrans);
}

// Wii: 0x933A8
bool DObjIsSceneAnim(const DObj_s *obj)
{
    return DObjHasPlayer(obj) && obj->player->isSceneAnim;
}

// Wii: 0x93314
void DObjSetSceneAnim(DObj_s *obj, bool sceneAnim)
{
    if (!DObjHasPlayer(obj))
        return;
    obj->player->isSceneAnim = sceneAnim;
    if (!sceneAnim && obj->player->freeWithSceneAnim)
        DObjFreePlayer(obj);
}

// ---- bones ----

// jb_mp_s: 0x10347840
const char *DObjGetName(const DObj_s *obj)
{
    return obj->models[0]->name;
}

// jb_mp_s: 0x10347D00
const char *DObjGetBoneName(const DObj_s *obj, int32_t boneIndex)
{
    for (int32_t i = 0; i < obj->numModels; ++i)
    {
        const XModel *model = obj->models[i];
        if (boneIndex < model->numBones)
            return XAnim_ScriptString(model->boneNames[boneIndex]);
        boneIndex -= model->numBones;
    }
    return nullptr;
}

const char *DObjGetModelParentBoneName(const DObj_s *obj, int32_t modelIndex)
{
    const uint8_t parent = DObjGetModelParents(obj)[modelIndex];
    return parent == NO_BONEINDEX ? nullptr : DObjGetBoneName(obj, parent);
}

static bool DObjFindBone(const DObj_s *obj, const char *modelName, uint32_t name, uint8_t *index)
{
    if (*index == NO_BONEINDEX)
        return false;
    const auto isModel = [=](const XModel *model) { return !modelName || !_stricmp(modelName, model->name); };
    if (*index < obj->numBones)
    {
        // Is it still where it was?
        int32_t bone = *index;
        for (int32_t i = 0; i < obj->numModels; ++i)
        {
            const XModel *model = obj->models[i];
            if (bone < model->numBones)
            {
                if (model->boneNames[bone] == name && isModel(model))
                    return true;
                break;
            }
            bone -= model->numBones;
        }
    }
    int32_t firstBone = 0;
    for (int32_t i = 0; i < obj->numModels; ++i)
    {
        const XModel *model = obj->models[i];
        if (isModel(model) && XModelGetBoneIndex(model, name, firstBone, index))
            return true;
        firstBone += model->numBones;
    }
    *index = NO_BONEINDEX;
    return false;
}

// jb_mp_s: 0x10347710
bool DObjGetBoneIndex(const DObj_s *obj, uint32_t name, uint8_t *index)
{
    return DObjFindBone(obj, nullptr, name, index);
}

// jb_mp_s: 0x10347DF0
bool DObjGetModelBoneIndex(const DObj_s *obj, const char *modelName, uint32_t name, uint8_t *index)
{
    return DObjFindBone(obj, modelName, name, index);
}

// jb_mp_s: 0x10347620
bool DObjGetModelBoneIndex(const DObj_s *obj, int32_t modelIndex, uint32_t name, uint8_t *index)
{
    int32_t firstBone = 0;
    for (int32_t i = 0; i < obj->numModels; ++i)
    {
        if (i == modelIndex)
        {
            if (XModelGetBoneIndex(obj->models[i], name, firstBone, index))
                return true;
            break;
        }
        firstBone += obj->models[i]->numBones;
    }
    *index = NO_BONEINDEX;
    return false;
}

// jb_mp_s: 0x10345340
void DObjGetBoneInfo(const DObj_s *obj, XBoneInfo **boneInfo)
{
    for (int32_t i = 0; i < obj->numModels; ++i)
    {
        for (int32_t bone = 0; bone < obj->models[i]->numBones; ++bone)
            *boneInfo++ = &obj->models[i]->boneInfo[bone];
    }
}

void DObjGetHidePartBits(const DObj_s *obj, uint32_t *partBits)
{
    memcpy(partBits, obj->hidePartBits, sizeof(obj->hidePartBits));
}

void DObjSetHidePartBits(DObj_s *obj, const uint32_t *partBits)
{
    memcpy(obj->hidePartBits, partBits, sizeof(obj->hidePartBits));
}

// The bone that boneIndex takes its place from, or -1.
static int32_t DObjGetParentBone(const DObj_s *obj, const DObjDuplicateParts *duplicateParts, int32_t modelIndex,
                                 int32_t localBoneIndex, int32_t boneIndex)
{
    if (PartBits_Test(duplicateParts->partBits, boneIndex))
    {
        const uint8_t *pos = duplicateParts->pairs;
        while (*pos && pos[0] - 1 != boneIndex)
            pos += 2;
        return pos[1] - 1;
    }
    const XModel *model = obj->models[modelIndex];
    const int32_t child = localBoneIndex - model->numRootBones;
    if (child >= 0)
        return boneIndex - model->parentList[child];
    const uint8_t modelParent = DObjGetModelParents(obj)[modelIndex];
    return modelParent == NO_BONEINDEX ? -1 : modelParent;
}

// jb_mp_s: 0x10345A70
void DObjCompleteHierarchyBits(const DObj_s *obj, uint32_t *partBits)
{
    const DObjDuplicateParts *duplicateParts = DObjGetDuplicateParts(obj);
    partBits[0] |= HIGH_BIT;
    // A parent always comes before its child, so one way down is enough.
    int32_t firstBone = obj->numBones;
    for (int32_t m = obj->numModels - 1; m >= 0; --m)
    {
        firstBone -= obj->models[m]->numBones;
        for (int32_t local = obj->models[m]->numBones - 1; local >= 0; --local)
        {
            const int32_t bone = firstBone + local;
            if (!PartBits_Test(partBits, bone))
                continue;
            const int32_t parent = DObjGetParentBone(obj, duplicateParts, m, local, bone);
            if (parent >= 0)
                PartBits_Set(partBits, parent);
        }
    }
}

// jb_mp_s: 0x1034A070
void DObjGetHierarchyBits(const DObj_s *obj, int32_t boneIndex, uint32_t *partBits)
{
    memset(partBits, 0, DOBJ_MAX_PART_BITS * sizeof(uint32_t));
    if (boneIndex >= obj->numBones)
        return;
    partBits[0] = HIGH_BIT;
    if (g_dobjSkelHooks.isIKEntity && g_dobjSkelHooks.isIKEntity(obj) && g_dobjSkelHooks.setIKPartBits)
        g_dobjSkelHooks.setIKPartBits(obj, partBits);
    const DObjDuplicateParts *duplicateParts = DObjGetDuplicateParts(obj);
    while (boneIndex >= 0)
    {
        PartBits_Set(partBits, boneIndex);
        int32_t model = 0;
        int32_t local = boneIndex;
        while (local >= obj->models[model]->numBones)
            local -= obj->models[model++]->numBones;
        boneIndex = DObjGetParentBone(obj, duplicateParts, model, local, boneIndex);
    }
}

// jb_mp_s: 0x1034A1F0
void DObjGetBasePoseMatrix(const DObj_s *obj, uint8_t boneIndex, DObjAnimMat *outMat)
{
    if (boneIndex < obj->models[0]->numBones)
    {
        *outMat = obj->models[0]->baseMat[boneIndex];
        return;
    }
    DObjAnimMat mat[DOBJ_MAX_PARTS];
    uint32_t partBits[DOBJ_MAX_PART_BITS];
    DObjGetHierarchyBits(obj, boneIndex, partBits);
    DObjCalcBaseSkel(obj, mat, partBits);
    *outMat = mat[boneIndex];
}

// jb_mp_s: 0x10347B00
float DObjGetBoneAlpha(const DObj_s *obj, int32_t boneIndex)
{
    int32_t firstBone = 0;
    for (int32_t i = 0; i < obj->numModels; ++i)
    {
        const int32_t nextBone = firstBone + obj->models[i]->numBones;
        if (boneIndex >= firstBone && boneIndex < nextBone)
            return (obj->fadeMask & (1u << i)) ? obj->fadeAlpha : 1.0f;
        firstBone = nextBone;
    }
    return 1.0f;
}

// ---- bounds and collision ----

void DObjGetBounds(const DObj_s *obj, float *mins, float *maxs)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        mins[i] = -obj->radius;
        maxs[i] = obj->radius;
    }
}

// jb_mp_s: 0x103477D0
int32_t DObjGetContents(const DObj_s *obj)
{
    int32_t contents = 0;
    for (int32_t i = 0; i < obj->numModels; ++i)
        contents |= obj->models[i]->contents;
    return contents;
}

// jb_mp_s: 0x10347800
bool DObjHasContents(const DObj_s *obj, int32_t contentmask)
{
    return (DObjGetContents(obj) & contentmask) != 0;
}

// jb_mp_s: 0x10347F80
void DObjTracelinePartBits(const DObj_s *obj, uint32_t *partBits)
{
    memset(partBits, 0, DOBJ_MAX_PART_BITS * sizeof(uint32_t));
    int32_t bone = 0;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        const XModel *model = obj->models[m];
        const bool ignore = (obj->ignoreCollision & (1u << m)) != 0;
        for (int32_t i = 0; i < model->numBones; ++i, ++bone)
        {
            if (!ignore && model->boneInfo[i].radiusSquared != 0.0f && !PartBits_Test(obj->hidePartBits, bone))
                PartBits_Set(partBits, bone);
        }
    }
    DObjCompleteHierarchyBits(obj, partBits);
}

// jb_mp_s: 0x10347F00
void DObjGeomTracelinePartBits(const DObj_s *obj, int32_t contentmask, uint32_t *partBits)
{
    memset(partBits, 0, DOBJ_MAX_PART_BITS * sizeof(uint32_t));
    int32_t firstBone = 0;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        XModelTraceLineAnimatedPartBits(obj, m, firstBone, contentmask, partBits);
        firstBone += obj->models[m]->numBones;
    }
    DObjCompleteHierarchyBits(obj, partBits);
}

// jb_mp_s: 0x10348380
void DObjGeomTraceline(const DObj_s *obj, const float *localStart, const float *localEnd, int32_t contentmask,
                       DObjTrace_s *results)
{
    results->modelIndex = 0;
    results->partName = 0;
    results->partGroup = 0;
    XModelTrace trace = {};
    trace.fraction = results->fraction;
    const DObjAnimMat *boneMtxList = obj->skel.mat;
    if (boneMtxList)
    {
        int32_t firstBone = 0;
        for (int32_t m = 0; m < obj->numModels; ++m)
        {
            const XModel *model = obj->models[m];
            const int32_t partIndex = XModelTraceLineAnimated(obj, m, firstBone, &trace, boneMtxList + firstBone,
                                                              localStart, localEnd, contentmask);
            if (partIndex >= 0)
            {
                results->modelIndex = (uint16_t)m;
                results->partName = model->boneNames[partIndex];
            }
            firstBone += model->numBones;
        }
    }
    results->fraction = trace.fraction;
    results->surfaceflags = trace.surfaceFlags;
    Vec3Copy(trace.normal, results->normal);
}

// Into the space of a bone.
// jb_mp_s: 0x10348060
static void InvMatrixTransformVectorQuatTrans(const float axis[3][3], const float *trans, const float *in, float *out)
{
    float delta[3];
    Vec3Sub(in, trans, delta);
    MatrixTransposeTransformVector(delta, axis, out);
}

// jb_mp_s: 0x10348480
void DObjTraceline(const DObj_s *obj, const float *start, const float *end, const uint8_t *priorityMap,
                   DObjTrace_s *trace)
{
    trace->surfaceflags = 0;
    trace->modelIndex = 0;
    trace->partName = 0;
    trace->partGroup = 0;
    Vec3Clear(trace->normal);
    float delta[3];
    Vec3Sub(end, start, delta);
    const float deltaLengthSq = Vec3Dot(delta, delta);
    if (deltaLengthSq == 0.0f || !obj->skel.mat)
        return;
    const float invDeltaLengthSq = 1.0f / deltaLengthSq;
    const float startFraction = trace->fraction;
    const uint8_t *modelParents = DObjGetModelParents(obj);
    const uint8_t *pos = DObjGetDuplicateParts(obj)->pairs;

    uint32_t bestPriority = 2;
    const DObjAnimMat *hitMat = nullptr;
    int32_t hitAxis = -1;
    // As in the DLL this is not kept apart for the best hit: a later box that is entered but not hit changes it.
    float hitSign = 0.0f;
    uint16_t partGroups[DOBJ_MAX_PARTS];

    int32_t bone = 0;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        const XModel *model = obj->models[m];
        const bool ignoreCollision = (obj->ignoreCollision & (1u << m)) != 0;
        for (int32_t local = 0; local < model->numBones; ++local, ++bone)
        {
            // The hit location of a bone that has none of its own is that of its parent.
            uint16_t partGroup = model->partClassification[local];
            uint32_t priority = priorityMap[partGroup];
            const bool isDuplicate = bone == pos[0] - 1;
            if (isDuplicate)
                pos += 2;
            if (priority == 1)
            {
                if (isDuplicate)
                    partGroup = partGroups[pos[-1] - 1];
                else if (local >= model->numRootBones)
                    partGroup = partGroups[bone - model->parentList[local - model->numRootBones]];
                else
                    partGroup = modelParents[m] == NO_BONEINDEX ? 0 : partGroups[modelParents[m]];
                priority = priorityMap[partGroup];
            }
            partGroups[bone] = partGroup;

            const XBoneInfo *info = &model->boneInfo[local];
            if (ignoreCollision || info->radiusSquared == 0.0f || PartBits_Test(obj->hidePartBits, bone) ||
                bestPriority > priority)
                continue;

            // First the sphere around the bone.
            const DObjAnimMat *mat = &obj->skel.mat[bone];
            float axis[3][3], center[3], nearest[3];
            ConvertQuatToMat(mat->quat, mat->transWeight, axis);
            MatrixTransformVector(info->offset, axis, center);
            Vec3Add(center, mat->trans, center);
            Vec3Sub(start, center, nearest);
            const float along = -Vec3Dot(nearest, delta) * invDeltaLengthSq;
            if (along >= 1.0f)
                Vec3Sub(end, center, nearest);
            else if (along > 0.0f)
                Vec3Mad(nearest, along, delta, nearest);
            const float inside = info->radiusSquared - Vec3Dot(nearest, nearest);
            if (inside <= 0.0f)
                continue;
            const bool samePriority = bestPriority == priority;
            if (samePriority && along - sqrtf(inside * invDeltaLengthSq) >= trace->fraction)
                continue;

            // Then its box.
            float localStart[3], localEnd[3];
            InvMatrixTransformVectorQuatTrans(axis, mat->trans, start, localStart);
            InvMatrixTransformVectorQuatTrans(axis, mat->trans, end, localEnd);
            float enter = 0.0f;
            float leave = samePriority ? trace->fraction : startFraction;
            bool startsInside = true;
            bool endsInside = true;
            bool missed = false;
            int32_t enterAxis = hitAxis;
            for (int32_t side = 0; side < 2 && !missed; ++side)
            {
                const float sign = side ? 1.0f : -1.0f;
                for (int32_t i = 0; i < 3 && !missed; ++i)
                {
                    const float startDist = (localStart[i] - info->bounds[side][i]) * sign;
                    const float endDist = (localEnd[i] - info->bounds[side][i]) * sign;
                    const float length = startDist - endDist;
                    if (startDist > 0.0f)
                    {
                        if (endDist > 0.0f)
                        {
                            missed = true;
                            break;
                        }
                        startsInside = false;
                        if (startDist > length * enter)
                        {
                            enter = startDist / length;
                            if (enter >= leave)
                            {
                                missed = true;
                                break;
                            }
                            hitSign = sign;
                            enterAxis = i;
                        }
                    }
                    else if (endDist > 0.0f)
                    {
                        endsInside = false;
                        if (startDist > length * leave)
                        {
                            leave = startDist / length;
                            missed = enter >= leave;
                        }
                    }
                }
            }
            if (missed)
                continue;
            if (startsInside)
            {
                if (!endsInside || start[0] * delta[0] + start[1] * delta[1] >= 0.0f)
                    continue;
                // The whole line is in the box and goes towards the middle of the object.
                trace->fraction = 0.0f;
                trace->modelIndex = (uint16_t)m;
                trace->partName = model->boneNames[local];
                trace->partGroup = partGroup;
                const float length = sqrtf(start[0] * start[0] + start[1] * start[1]);
                trace->normal[0] = length == 0.0f ? 0.0f : start[0] / length;
                trace->normal[1] = length == 0.0f ? 0.0f : start[1] / length;
                return;
            }
            if (samePriority && enter >= trace->fraction)
                continue;
            bestPriority = priority;
            trace->fraction = enter;
            trace->modelIndex = (uint16_t)m;
            trace->partName = model->boneNames[local];
            trace->partGroup = partGroup;
            hitAxis = enterAxis;
            hitMat = mat;
        }
    }
    if (hitMat && hitAxis >= 0)
    {
        float axis[3][3];
        ConvertQuatToMat(hitMat->quat, hitMat->transWeight, axis);
        Vec3Scale(axis[hitAxis], hitSign, trace->normal);
    }
}

} // namespace qos
