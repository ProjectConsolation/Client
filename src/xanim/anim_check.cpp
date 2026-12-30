// suqos_animcheck: evaluates the animations of the stock zones without a window.
//   suqos_animcheck <game folder> [-map <name>]
//   suqos_animcheck <game folder> [-map <name>] -pose <model> <animation> <time 0 to 1>
// The first form plays every loaded animation on the model that has most of its bones, at several times, and checks
// the results. The second prints a skeleton. Exit code 1: something is wrong.

#include "anim_player.h"
#include "database/zone/zone_assets.h"
#include "database/zone/zone_registry.h"
#include "database/zone/zone_stream.h"
#include "dobj.h"
#include "anim_record.h"
#include "qcommon/check_record.h"
#include "xanim.h"
#include "xmodel.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <vector>

namespace qos
{

// The loader's error function belongs to the program that uses it.
void Zone_Error(const char *fmt, ...)
{
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    throw std::runtime_error(text);
}

void DB_SetDumpFunction(XAssetType, DumpFn)
{
}

static const char *g_gameFolder;
static uint32_t g_failures;
static uint32_t g_openLoops;

static void Fail(const char *fmt, ...)
{
    if (++g_failures > 100)
        return;
    va_list args;
    va_start(args, fmt);
    printf("FAIL ");
    vprintf(fmt, args);
    printf("\n");
    va_end(args);
}

static void *Check_Alloc(size_t size)
{
    return calloc(1, size);
}

static void Check_Free(void *memory, size_t)
{
    free(memory);
}

// One model with one animation, played by a tree whose root has the animation as its only child.
class TestObject
{
public:
    TestObject(XModel *model, const char *animName) : m_mats(DOBJ_MAX_PARTS)
    {
        m_anims = XAnimCreateAnims("check", 2, Check_Alloc);
        XAnimBlend(m_anims, 0, "root", 1, 1, 0);
        XAnimCreate(m_anims, 1, animName);
        XAnimSetupSyncNodes(m_anims);
        m_tree = XAnimCreateTree(m_anims, Check_Alloc);
        const DObjModel_s dobjModel = {model, 0, false};
        DObjCreate(&dobjModel, 1, m_tree, &m_obj, 0);
        XAnimSetCompleteGoalWeight(&m_obj, 1, 1.0f, 0.0f, 1.0f, 0, 0, true);
    }

    ~TestObject()
    {
        DObjFree(&m_obj);
        XAnimFreeTree(m_tree, Check_Free);
        XAnimFreeList(m_anims);
        free(m_anims);
    }

    // Local rotations and translations.
    const std::vector<DObjAnimMat> &Local(float time)
    {
        uint32_t partBits[DOBJ_MAX_PART_BITS];
        Start(time, partBits);
        DObjCalcAnim(&m_obj, partBits);
        return m_mats;
    }

    const std::vector<DObjAnimMat> &Skeleton(float time)
    {
        uint32_t partBits[DOBJ_MAX_PART_BITS];
        Start(time, partBits);
        DObjCalcSkel(&m_obj, partBits);
        return m_mats;
    }

    DObj_s m_obj = {};
    XAnim_s *m_anims;
    XAnimTree_s *m_tree;

private:
    void Start(float time, uint32_t *partBits)
    {
        XAnimSetTime(m_tree, 1, time);
        DObjSkelClear(&m_obj);
        DObjCreateSkel(&m_obj, m_mats.data(), 1);
        memset(partBits, 0, DOBJ_MAX_PART_BITS * sizeof(uint32_t));
        for (uint32_t i = 0; i < m_obj.numBones; ++i)
            PartBits_Set(partBits, i);
    }

    std::vector<DObjAnimMat> m_mats;
};

static bool IsFinite(const DObjAnimMat &mat)
{
    for (const float value : mat.quat)
        if (!std::isfinite(value))
            return false;
    for (const float value : mat.trans)
        if (!std::isfinite(value))
            return false;
    return std::isfinite(mat.transWeight);
}

static float VecLength(const float *v)
{
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

static float QuatLength(const float *quat)
{
    return sqrtf(quat[0] * quat[0] + quat[1] * quat[1] + quat[2] * quat[2] + quat[3] * quat[3]);
}

// Degrees between two rotations.
static float QuatAngle(const float *a, const float *b)
{
    const float dot = fabsf(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]) / (QuatLength(a) * QuatLength(b));
    return 2.0f * acosf(std::min(dot, 1.0f)) * 57.29578f;
}

static std::vector<void *> GetAssets(XAssetType type)
{
    std::vector<void *> assets(8192);
    const int32_t count = DB_GetAllXAssetOfType(type, assets.data(), (int32_t)assets.size());
    assets.resize(count);
    return assets;
}

// Finds the model that has most of the bones of an animation.
class ModelFinder
{
public:
    ModelFinder() : m_models(GetAssets(ASSET_TYPE_XMODEL)), m_bones(m_models.size())
    {
        for (size_t i = 0; i < m_models.size(); ++i)
        {
            const XModel *model = (const XModel *)m_models[i];
            m_bones[i].insert(model->boneNames, model->boneNames + model->numBones);
        }
    }

    XModel *Find(const XAnimParts *parts, uint32_t *matches) const
    {
        XModel *best = nullptr;
        *matches = 0;
        for (size_t i = 0; i < m_models.size(); ++i)
        {
            uint32_t count = 0;
            for (int32_t part = 0; part < parts->boneCount[PART_TYPE_ALL]; ++part)
                count += m_bones[i].count(parts->names[part]) != 0;
            if (count > *matches)
            {
                *matches = count;
                best = (XModel *)m_models[i];
            }
        }
        return best;
    }

private:
    std::vector<void *> m_models;
    std::vector<std::unordered_set<uint32_t>> m_bones;
};

// ---- an animation's own arrays ----

// The arrays must be used up to their last element, and every bone must have one rotation and one translation.
static void CheckArrays(const XAnimParts *parts)
{
    const char *name = parts->name;
    uint32_t rotations = 0, translations = 0;
    for (int32_t i = 0; i < 5; ++i)
        rotations += parts->boneCount[i];
    for (int32_t i = 5; i < 9; ++i)
        translations += parts->boneCount[i];
    const uint32_t all = parts->boneCount[PART_TYPE_ALL];
    if (rotations != all || translations != all)
    {
        Fail("%s: %u rotations and %u translations for %u bones", name, rotations, translations, all);
        return;
    }

    const bool bigIndices = parts->numframes >= 0x100;
    uint32_t bytes = 0, shorts = 0, ints = 0, randomBytes = 0, randomShorts = 0, indices = 0;
    const auto readKeys = [&]() -> uint32_t {
        const uint32_t size = (uint16_t)parts->dataShort[shorts++];
        uint32_t first, last;
        if (!bigIndices)
        {
            first = parts->dataByte[bytes];
            last = parts->dataByte[bytes + size];
            bytes += size + 1;
        }
        else if (size < 64)
        {
            first = (uint16_t)parts->dataShort[shorts];
            last = (uint16_t)parts->dataShort[shorts + size];
            shorts += size + 1;
        }
        else
        {
            first = parts->indices._2[indices];
            last = parts->indices._2[indices + size];
            shorts += ((size - 1) >> 8) + 2;
            indices += size + 1;
        }
        if (first != 0 || last != parts->numframes)
            Fail("%s: key times go from %u to %u of %u", name, first, last, parts->numframes);
        return size + 1;
    };
    std::vector<bool> seen(all, false);
    const auto readPart = [&] {
        const uint32_t part = parts->dataByte[bytes++];
        if (part >= all || seen[part])
            Fail("%s: part %u of %u is wrong or there twice", name, part, all);
        else
            seen[part] = true;
    };
    for (int32_t i = 0; i < parts->boneCount[1]; ++i)
        randomShorts += 2 * readKeys();
    for (int32_t i = 0; i < parts->boneCount[2]; ++i)
        randomShorts += 4 * readKeys();
    shorts += 2 * parts->boneCount[3] + 4 * parts->boneCount[4];
    for (int32_t i = 0; i < parts->boneCount[5]; ++i, ints += 6)
    {
        readPart();
        randomBytes += 3 * readKeys();
    }
    for (int32_t i = 0; i < parts->boneCount[6]; ++i, ints += 6)
    {
        readPart();
        randomShorts += 3 * readKeys();
    }
    for (int32_t i = 0; i < parts->boneCount[7]; ++i, ints += 3)
        readPart();
    for (int32_t i = 0; i < parts->boneCount[8]; ++i)
        readPart();

    if (bytes != parts->dataByteCount || shorts != parts->dataShortCount || ints != parts->dataIntCount ||
        randomBytes != parts->randomDataByteCount || randomShorts != parts->randomDataShortCount ||
        (bigIndices && indices != parts->indexCount))
        Fail("%s: used %u/%u bytes, %u/%u shorts, %u/%u ints, %u/%u key bytes, %u/%u key shorts, %u/%u indices", name,
             bytes, parts->dataByteCount, shorts, parts->dataShortCount, ints, parts->dataIntCount, randomBytes,
             parts->randomDataByteCount, randomShorts, parts->randomDataShortCount, indices, parts->indexCount);
}

static void CheckDelta(const XAnimParts *parts)
{
    if (!parts->bDelta)
        return;
    float rot[2], trans[3];
    for (const float time : {0.0f, 0.3f, 0.8f, 1.0f})
    {
        XExtGetTrajAbsFromXAnim(parts, rot, trans, time);
        const float length = sqrtf(rot[0] * rot[0] + rot[1] * rot[1]);
        if (!(length >= 0.6f && length <= 1.01f) || !std::isfinite(VecLength(trans)))
        {
            Fail("%s: the delta at %g is wrong (length %g)", parts->name, time, length);
            return;
        }
    }
    // The way between two times must be as long as the distance of their absolute positions.
    float start[3], end[3], relRot[2], relative[3], way[3];
    XExtGetTrajAbsFromXAnim(parts, rot, start, 0.0f);
    XExtGetTrajAbsFromXAnim(parts, rot, end, 0.5f);
    XExtGetTrajRelFromXAnim(parts, relRot, relative, 0.5f, 0.0f);
    for (int32_t i = 0; i < 3; ++i)
        way[i] = end[i] - start[i];
    const float expected = VecLength(way);
    const float got = VecLength(relative);
    if (!(fabsf(expected - got) <= 0.01f + 0.001f * expected))
        Fail("%s: the relative delta is %g long, not %g", parts->name, got, expected);
}

static bool HasEndNotify(const XAnimParts *parts)
{
    for (int32_t i = 0; i < parts->notifyCount; ++i)
        if (parts->notify[i].time == 1.0f)
            return true;
    return false;
}

// ---- playing it ----

static bool CheckPosesAt(TestObject &object, const XAnimParts *parts, const XModel *model, float time)
{
    const std::vector<DObjAnimMat> &local = object.Local(time);
    for (int32_t bone = 0; bone < object.m_obj.numBones; ++bone)
    {
        const float length = QuatLength(local[bone].quat);
        // Keys are unit quaternions in 16 bits; the mix of two keys is shorter.
        if (!IsFinite(local[bone]) || length < 0.6f || length > 1.01f)
        {
            Fail("%s on %s: bone %d at %g has a quaternion of length %g", parts->name, model->name, bone, time, length);
            return false;
        }
    }
    const std::vector<DObjAnimMat> &skeleton = object.Skeleton(time);
    for (int32_t bone = 0; bone < object.m_obj.numBones; ++bone)
    {
        const DObjAnimMat &mat = skeleton[bone];
        const float length = QuatLength(mat.quat);
        if (!IsFinite(mat) || length == 0.0f || fabsf(mat.transWeight * length * length - 2.0f) > 0.001f ||
            VecLength(mat.trans) > 20000.0f)
        {
            Fail("%s on %s: bone %d of the skeleton at %g is broken", parts->name, model->name, bone, time);
            return false;
        }
    }
    return true;
}

// The last frame of a loop is its first one again. Root motion is in the delta parts, not in the bones.
static void CheckLoop(TestObject &object, const XAnimParts *parts, const XModel *model)
{
    const std::vector<DObjAnimMat> first = object.Local(0.0f);
    const std::vector<DObjAnimMat> last = object.Local(0.999999f);
    float worstAngle = 0.0f, worstDistance = 0.0f;
    for (int32_t bone = 0; bone < object.m_obj.numBones; ++bone)
    {
        worstAngle = std::max(worstAngle, QuatAngle(first[bone].quat, last[bone].quat));
        for (int32_t i = 0; i < 3; ++i)
            worstDistance = std::max(worstDistance, fabsf(first[bone].trans[i] - last[bone].trans[i]));
    }
    // An artist can have made one that jumps, so this is only listed and not a failure.
    if ((worstAngle > 3.0f || worstDistance > 1.0f) && ++g_openLoops <= 40)
        printf("open loop: %s on %s: %.2f degrees, %.3f units\n", parts->name, model->name, worstAngle, worstDistance);
}

static void CheckAllAnims(const ModelFinder &finder)
{
    static constexpr float times[] = {0.0f, 0.1f, 0.25f, 0.4999f, 0.5f, 0.77f, 0.9f, 0.99f, 0.9999f, 1.0f};
    uint32_t played = 0, withoutModel = 0, loops = 0, withoutEnd = 0, allBones = 0, foundBones = 0;
    for (const void *asset : GetAssets(ASSET_TYPE_XANIMPARTS))
    {
        const XAnimParts *parts = (const XAnimParts *)asset;
        CheckArrays(parts);
        CheckDelta(parts);
        withoutEnd += !HasEndNotify(parts);
        uint32_t matches;
        XModel *model = finder.Find(parts, &matches);
        allBones += parts->boneCount[PART_TYPE_ALL];
        foundBones += matches;
        if (!model)
        {
            ++withoutModel;
            continue;
        }
        ++played;
        TestObject object(model, parts->name);
        const uint32_t infoIndex = XAnimGetInfoIndex(object.m_tree, 1);
        if (!infoIndex)
        {
            Fail("%s: did not start", parts->name);
            continue;
        }
        const uint32_t mapCount = XAnim_GetAnimToModel(g_xAnimInfo[infoIndex].animToModel)->boneCount;
        if (mapCount != parts->boneCount[PART_TYPE_ALL])
            Fail("%s: the bone map has %u of %u bones", parts->name, mapCount, parts->boneCount[PART_TYPE_ALL]);
        bool good = true;
        for (const float time : times)
        {
            if (good && !(parts->bLoop && time == 1.0f))
                good = CheckPosesAt(object, parts, model, time);
        }
        if (good && parts->bLoop && parts->numframes)
        {
            ++loops;
            CheckLoop(object, parts, model);
        }
    }
    printf("%u animations played, %u without a model; %u of %u bones found\n", played, withoutModel, foundBones,
           allBones);
    printf("%u loops, %u of them jump; %u animations without a notify at the end\n", loops, g_openLoops, withoutEnd);
}

// ---- models without an animation ----

// The base pose of the zone must come out of the bones' own offsets.
static void CheckBasePoses()
{
    uint32_t bones = 0;
    float worst = 0.0f;
    const std::vector<void *> models = GetAssets(ASSET_TYPE_XMODEL);
    for (void *asset : models)
    {
        XModel *model = (XModel *)asset;
        if (!model->numBones || model->numBones > DOBJ_MAX_PARTS)
        {
            Fail("%s has %u bones", model->name, model->numBones);
            continue;
        }
        DObj_s obj = {};
        const DObjModel_s dobjModel = {model, 0, false};
        DObjCreate(&dobjModel, 1, nullptr, &obj, 0);
        std::vector<DObjAnimMat> mats(DOBJ_MAX_PARTS);
        uint32_t partBits[DOBJ_MAX_PART_BITS];
        memset(partBits, 0xFF, sizeof(partBits));
        DObjCalcBaseSkel(&obj, mats.data(), partBits);
        for (int32_t bone = 0; bone < model->numBones; ++bone, ++bones)
        {
            const DObjAnimMat &expected = model->baseMat[bone];
            float difference = 0.0f;
            for (int32_t i = 0; i < 3; ++i)
                difference = std::max(difference, fabsf(expected.trans[i] - mats[bone].trans[i]));
            worst = std::max(worst, difference);
            if (!IsFinite(mats[bone]) || difference > 0.1f || QuatAngle(expected.quat, mats[bone].quat) > 0.5f)
            {
                Fail("%s: bone %d is at %g %g %g, not at %g %g %g", model->name, bone, mats[bone].trans[0],
                     mats[bone].trans[1], mats[bone].trans[2], expected.trans[0], expected.trans[1],
                     expected.trans[2]);
                break;
            }
        }
        DObjFree(&obj);
    }
    printf("%zu models: %u bones in the base pose, the worst is off by %g units\n", models.size(), bones, worst);
}

// A hit must have a normal and lie on the line.
static void CheckTraces()
{
    uint32_t traces = 0, hits = 0;
    uint8_t priorityMap[256];
    memset(priorityMap, 2, sizeof(priorityMap));
    for (void *asset : GetAssets(ASSET_TYPE_XMODEL))
    {
        XModel *model = (XModel *)asset;
        DObj_s obj = {};
        const DObjModel_s dobjModel = {model, 0, false};
        DObjCreate(&dobjModel, 1, nullptr, &obj, 0);
        std::vector<DObjAnimMat> mats(DOBJ_MAX_PARTS);
        DObjCreateSkel(&obj, mats.data(), 1);
        uint32_t partBits[DOBJ_MAX_PART_BITS];
        DObjTracelinePartBits(&obj, partBits);
        DObjCalcSkel(&obj, partBits);
        for (int32_t bone = 0; bone < model->numBones; ++bone)
        {
            const float radius = sqrtf(model->boneInfo[bone].radiusSquared);
            if (radius == 0.0f)
                continue;
            const float *origin = mats[bone].trans;
            const float reach = radius + VecLength(model->boneInfo[bone].offset) + 8.0f;
            const float start[3] = {origin[0], origin[1], origin[2] + reach};
            const float end[3] = {origin[0], origin[1], origin[2] - reach};
            DObjTrace_s trace = {};
            trace.fraction = 1.0f;
            DObjTraceline(&obj, start, end, priorityMap, &trace);
            ++traces;
            if (trace.fraction == 1.0f)
                continue;
            ++hits;
            const float normalLength = VecLength(trace.normal);
            if (!(trace.fraction >= 0.0f && trace.fraction < 1.0f) || !(fabsf(normalLength - 1.0f) <= 0.01f))
                Fail("%s: the trace of bone %d gives %g with a normal of length %g", model->name, bone, trace.fraction,
                     normalLength);
        }
        DObjFree(&obj);
    }
    printf("%u lines through the origins of bones, %u hit a box\n", traces, hits);
    if (traces && !hits)
        Fail("no line hits a bone");
}

// ---- time and the player ----

static uint32_t g_serverNotifies;

// Plays an animation from its start to its end in steps and counts what it reports.
static void CheckNotifies(const ModelFinder &finder)
{
    g_xanimHooks.serverNotify = [](uint32_t, uint32_t, uint32_t) { ++g_serverNotifies; };
    const uint32_t name = Zone_InternString("anim_notetrack");
    uint32_t checked = 0;
    for (const void *asset : GetAssets(ASSET_TYPE_XANIMPARTS))
    {
        const XAnimParts *parts = (const XAnimParts *)asset;
        uint32_t matches;
        XModel *model = finder.Find(parts, &matches);
        if (!model || parts->bLoop || !parts->numframes || parts->frequency == 0.0f || !HasEndNotify(parts))
            continue;
        TestObject object(model, parts->name);
        object.m_obj.entnum = 1;
        g_serverNotifies = 0;
        XAnimSetCompleteGoalWeight(&object.m_obj, 1, 1.0f, 0.0f, 1.0f, name, 0, true);
        const int32_t steps = (int32_t)(1.0f / parts->frequency / 0.05f) + 3;
        for (int32_t i = 0; i < steps; ++i)
        {
            DObjInitServerTime(&object.m_obj, 0.05f);
            for (int32_t part = 0; part < 100 && DObjUpdateServerInfo(&object.m_obj, 0.05f); ++part)
            {
            }
        }
        // More is right: what is at the end comes again while the animation stands there.
        if (g_serverNotifies < parts->notifyCount)
            Fail("%s: %u of %u notetracks were reported", parts->name, g_serverNotifies, parts->notifyCount);
        if (!XAnimHasFinished(object.m_tree, 1))
            Fail("%s: did not finish", parts->name);
        ++checked;
    }
    g_xanimHooks.serverNotify = nullptr;
    printf("%u animations played to their end with notetracks\n", checked);
}

// The player and a tree must give the same skeleton for one animation.
static void CheckPlayer(const ModelFinder &finder)
{
    uint32_t checked = 0;
    const std::vector<void *> anims = GetAssets(ASSET_TYPE_XANIMPARTS);
    for (size_t i = 0; i < anims.size(); i += 7)
    {
        const XAnimParts *parts = (const XAnimParts *)anims[i];
        uint32_t matches;
        XModel *model = finder.Find(parts, &matches);
        // Those with more notetracks can have cuts, which only the player knows.
        if (!model || !parts->numframes || parts->frequency == 0.0f || parts->notifyCount > 1)
            continue;
        TestObject object(model, parts->name);
        constexpr float time = 0.4f;
        const std::vector<DObjAnimMat> expected = object.Skeleton(time);
        DObjCreatePlayer(&object.m_obj);
        Player::AnimDesc desc;
        desc.name = parts->name;
        object.m_obj.player->player->PlayAnim(desc, 0.0f, 0.0f, 1.0f, true, false, time / parts->frequency);
        const std::vector<DObjAnimMat> &got = object.Skeleton(time);
        for (int32_t bone = 0; bone < object.m_obj.numBones; ++bone)
        {
            float distance = 0.0f;
            for (int32_t k = 0; k < 3; ++k)
                distance = std::max(distance, fabsf(expected[bone].trans[k] - got[bone].trans[k]));
            if (!(distance <= 0.05f) || QuatAngle(expected[bone].quat, got[bone].quat) > 0.2f)
            {
                Fail("%s: bone %d of the player is off by %g units", parts->name, bone, distance);
                break;
            }
        }
        ++checked;
    }
    printf("%u animations compared between the player and a tree\n", checked);
}

// ---- the record for the comparison with the DLL ----

static RecordFile s_record;
static std::vector<uint32_t> s_reported; // what the notify hook got in this step
static uint32_t s_random = 0x51B0D007;

static float Random(float low, float high)
{
    s_random ^= s_random << 13;
    s_random ^= s_random >> 17;
    s_random ^= s_random << 5;
    return low + (high - low) * (float)((double)s_random / 4294967296.0);
}

static uint32_t RandomIndex(size_t count)
{
    return std::min((uint32_t)Random(0.0f, (float)count), (uint32_t)count - 1);
}

// Trees like those of the players (legs, torso, one added on top), with random animations, weights and times.
class RecordedTree
{
public:
    static constexpr uint32_t FIRST_LEAF = 4;
    static constexpr uint32_t LEAVES = 3; // of each of the three nodes
    static constexpr uint32_t SIZE = FIRST_LEAF + 3 * LEAVES;

    RecordedTree(XModel *model, const std::vector<const XAnimParts *> &anims, bool isServer)
        : m_isServer(isServer), m_mats(DOBJ_MAX_PARTS)
    {
        WriteModel(s_record, model);
        std::vector<const XAnimParts *> kinds[2]; // loops or not
        for (const XAnimParts *const parts : anims)
            kinds[parts->bLoop ? 1 : 0].push_back(parts);

        m_anims = XAnimCreateAnims("record", SIZE, Check_Alloc);
        const bool hasAdditive = Random(0.0f, 1.0f) < 0.5f;
        XAnimBlend(m_anims, 0, "root", 1, hasAdditive ? 3 : 2, 0);
        uint32_t nodes[3][2] = {}; // flags, used
        const XAnimParts *leaves[3 * LEAVES] = {};
        for (uint32_t node = 0; node < 3; ++node)
        {
            uint32_t flags = 0;
            const std::vector<const XAnimParts *> *from = &anims;
            const float kind = Random(0.0f, 1.0f);
            if (kind < 0.25f && !kinds[1].empty())
            {
                flags = XANIM_LOOP_SYNC_TIME;
                from = &kinds[1];
            }
            else if (kind < 0.4f && !kinds[0].empty())
            {
                flags = XANIM_NONLOOP_SYNC_TIME;
                from = &kinds[0];
            }
            if (node == 2)
                flags |= XANIM_ADDITIVE;
            nodes[node][0] = flags;
            nodes[node][1] = node < 2 || hasAdditive;
            XAnimBlend(m_anims, 1 + node, "node", FIRST_LEAF + node * LEAVES, LEAVES, flags);
            for (uint32_t i = 0; i < LEAVES; ++i)
            {
                const XAnimParts *const parts = (*from)[RandomIndex(from->size())];
                leaves[node * LEAVES + i] = parts;
                WriteAnim(s_record, parts);
            }
        }
        for (uint32_t i = 0; i < 3 * LEAVES; ++i)
            XAnimCreate(m_anims, FIRST_LEAF + i, leaves[i]->name);
        XAnimSetupSyncNodes(m_anims);
        m_tree = XAnimCreateTree(m_anims, Check_Alloc);
        const DObjModel_s dobjModel = { model, 0, false };
        DObjCreateExt(&dobjModel, 1, m_tree, &m_obj, ENTNUM, isServer, false, isServer ? -1 : 0);
        m_obj.entnum = ENTNUM;

        const uint32_t head[3] = { isServer, hasAdditive, SIZE };
        s_record.Write("TREE", head, sizeof(head));
        s_record.WriteString(model->name);
        s_record.Write("TNOD", nodes, sizeof(nodes));
        for (const XAnimParts *const parts : leaves)
            s_record.WriteString(parts->name);
        s_record.Write("TEND", nullptr, 0);
    }

    ~RecordedTree()
    {
        DObjFree(&m_obj);
        XAnimFreeTree(m_tree, Check_Free);
        XAnimFreeList(m_anims);
        free(m_anims);
    }

    void Operate()
    {
        struct
        {
            int32_t kind;
            uint32_t anim;
            uint32_t root;
            float goal, blend, rate;
            uint32_t notifyName, notifyType;
            int32_t restart;
            int32_t result;
        } op = {};
        op.kind = 1 + (int32_t)RandomIndex(9);
        op.anim = RandomIndex(3) ? FIRST_LEAF + RandomIndex(3 * LEAVES) : 1 + RandomIndex(3);
        op.goal = RandomIndex(3) ? 1.0f : Random(0.0f, 1.0f);
        op.blend = RandomIndex(4) ? Random(0.0f, 0.5f) : 0.0f;
        op.rate = RandomIndex(2) ? 1.0f : Random(0.1f, 2.0f);
        op.notifyName = RandomIndex(2) ? Zone_InternString("anim_notetrack") : 0;
        op.notifyType = RandomIndex(3);
        op.restart = (int32_t)RandomIndex(2);
        if (op.kind == 3 || op.kind == 4)
            op.notifyType = op.restart = 0; // the DLL's function has these two built in
        switch (op.kind)
        {
        case 1:
            op.result = XAnimSetCompleteGoalWeight(&m_obj, op.anim, op.goal, op.blend, op.rate, op.notifyName,
                op.notifyType, op.restart != 0);
            break;
        case 2:
            op.result = XAnimSetGoalWeight(&m_obj, op.anim, op.goal, op.blend, op.rate, op.notifyName, op.notifyType,
                op.restart != 0);
            break;
        case 3:
            op.result = XAnimSetGoalWeightKnob(&m_obj, op.anim, op.goal, op.blend, op.rate, op.notifyName,
                op.notifyType, op.restart != 0);
            break;
        case 4:
            op.result = XAnimSetGoalWeightKnobAll(&m_obj, op.anim, op.root, op.goal, op.blend, op.rate, op.notifyName,
                op.notifyType, op.restart != 0);
            break;
        case 5:
            XAnimClearGoalWeight(m_tree, op.anim, op.blend);
            break;
        case 6:
            XAnimClearTreeGoalWeights(m_tree, op.anim, op.blend);
            break;
        case 7:
            XAnimClearTreeGoalWeightsStrict(m_tree, op.anim, op.blend);
            break;
        case 8:
        {
            // Only for a leaf that plays, and not at the end of a loop
            op.anim = FIRST_LEAF + RandomIndex(3 * LEAVES);
            if (!XAnimGetInfoIndex(m_tree, op.anim))
                return;
            const uint32_t node = 1 + (op.anim - FIRST_LEAF) / LEAVES;
            if (m_anims->entries[node].animParent.flags & (XANIM_LOOP_SYNC_TIME | XANIM_NONLOOP_SYNC_TIME))
                return;
            XAnimSetTime(m_tree, op.anim, op.goal = Random(0.0f, 0.999f));
            break;
        }
        default:
            if (!XAnimGetInfoIndex(m_tree, op.anim))
                return;
            XAnimSetAnimRate(m_tree, op.anim, op.rate);
            break;
        }
        s_record.Write("OPER", &op, sizeof(op));
    }

    void Advance(float seconds)
    {
        s_reported.clear();
        s_record.Write("STEP", &seconds, sizeof(seconds));
        if (m_isServer)
        {
            DObjInitServerTime(&m_obj, seconds);
            for (int32_t i = 0; i < 100 && DObjUpdateServerInfo(&m_obj, seconds); ++i)
            {
            }
        }
        else
        {
            DObjUpdateClientInfo(&m_obj, seconds, true);
            const XAnimNotify_s *list;
            const int32_t count = DObjGetClientNotifyList(&list);
            for (int32_t i = 0; i < count; ++i)
            {
                s_reported.push_back(Zone_InternString(list[i].name));
                s_reported.push_back(list[i].type);
                uint32_t time;
                memcpy(&time, &list[i].timeFrac, sizeof(time));
                s_reported.push_back(time);
            }
        }
        s_record.Write("NOTE", s_reported.data(), s_reported.size() * sizeof(uint32_t));

        float values[SIZE][2];
        for (uint32_t i = 0; i < SIZE; ++i)
        {
            values[i][0] = XAnimGetWeight(m_tree, i);
            values[i][1] = XAnimHasTime(m_anims, i) ? XAnimGetTime(m_tree, i) : 0.0f;
        }
        s_record.Write("VALS", values, sizeof(values));
        float delta[5];
        XAnimCalcDelta(&m_obj, 0, delta, delta + 2, true);
        s_record.Write("DELT", delta, sizeof(delta));

        uint32_t partBits[DOBJ_MAX_PART_BITS] = {};
        for (uint32_t i = 0; i < m_obj.numBones; ++i)
            PartBits_Set(partBits, i);
        std::fill(m_mats.begin(), m_mats.end(), DObjAnimMat{});
        DObjSkelClear(&m_obj);
        DObjCreateSkel(&m_obj, m_mats.data(), 1);
        DObjCalcAnim(&m_obj, partBits);
        s_record.Write("LOCL", m_mats.data(), m_obj.numBones * sizeof(DObjAnimMat));
        DObjCalcSkel(&m_obj, partBits);
        s_record.Write("SKEL", m_mats.data(), m_obj.numBones * sizeof(DObjAnimMat));
    }

private:
    static constexpr uint32_t ENTNUM = 1;

    DObj_s m_obj = {};
    XAnim_s *m_anims;
    XAnimTree_s *m_tree;
    bool m_isServer;
    std::vector<DObjAnimMat> m_mats;
};

static void RecordTrees(const ModelFinder &finder, const char *fileName, int32_t count)
{
    s_record.OpenFile(fileName);
    const uint32_t endName = Zone_InternString("end");
    s_record.Write("SEND", &endName, sizeof(endName));
    g_xanimHooks.serverNotify = [](uint32_t entnum, uint32_t notifyName, uint32_t notetrackName) {
        s_reported.insert(s_reported.end(), { entnum, notifyName, notetrackName });
    };
    std::vector<std::pair<XModel *, std::vector<const XAnimParts *>>> sets;
    for (const void *const asset : GetAssets(ASSET_TYPE_XANIMPARTS))
    {
        const XAnimParts *const parts = (const XAnimParts *)asset;
        uint32_t matches;
        XModel *const model = finder.Find(parts, &matches);
        if (!model || !parts->numframes || parts->frequency == 0.0f)
            continue;
        auto set = std::find_if(sets.begin(), sets.end(), [model](const auto &entry) { return entry.first == model; });
        if (set == sets.end())
            set = sets.insert(sets.end(), { model, {} });
        set->second.push_back(parts);
    }
    std::sort(sets.begin(), sets.end(), [](const auto &a, const auto &b) { return a.second.size() > b.second.size(); });
    for (int32_t i = 0; i < count && !sets.empty(); ++i)
    {
        // Mostly the models with many animations: those are the players
        const auto &[model, anims] = sets[RandomIndex(std::max<size_t>(1, i % 4 ? sets.size() / 8 : sets.size()))];
        RecordedTree tree(model, anims, i % 2 == 0);
        for (int32_t step = 0; step < 40; ++step)
        {
            for (uint32_t ops = step ? RandomIndex(3) : 4; ops; --ops)
                tree.Operate();
            tree.Advance(RandomIndex(5) ? 0.05f : Random(0.001f, 0.4f));
        }
    }
    g_xanimHooks.serverNotify = nullptr;
    std::fclose(s_record.file);
    printf("%d trees recorded with %d kinds of models\n", count, (int32_t)sets.size());
}

// ---- main ----

static void PrintPose(const char *modelName, const char *animName, float time)
{
    if (DB_IsXAssetDefault(ASSET_TYPE_XMODEL, modelName) || DB_IsXAssetDefault(ASSET_TYPE_XANIMPARTS, animName))
    {
        Fail("model %s or animation %s is not loaded", modelName, animName);
        return;
    }
    TestObject object(DB_FindXAsset<XModel>(ASSET_TYPE_XMODEL, modelName), animName);
    const XAnimParts *parts = object.m_anims->entries[1].parts;
    printf("%s on %s at %g: %u frames, %g per second, %u bones, loop %d, delta %d\n", animName, modelName, time,
           parts->numframes, parts->framerate, parts->boneCount[PART_TYPE_ALL], parts->bLoop, parts->bDelta);
    const std::vector<DObjAnimMat> &mats = object.Skeleton(time);
    for (int32_t bone = 0; bone < object.m_obj.numBones; ++bone)
    {
        const DObjAnimMat &mat = mats[bone];
        printf("%3d %-28s %9.3f %9.3f %9.3f   %7.4f %7.4f %7.4f %7.4f\n", bone, DObjGetBoneName(&object.m_obj, bone),
               mat.trans[0], mat.trans[1], mat.trans[2], mat.quat[0], mat.quat[1], mat.quat[2], mat.quat[3]);
    }
}

// As the game starts up, see zone_check.cpp.
static void LoadZones(const char *map)
{
    DBHooks hooks;
    hooks.print = [](int, const char *text) { printf("  %s", text); };
    hooks.basePath = [] { return g_gameFolder; };
    DB_SetHooks(hooks);
    const XZoneInfo configuration[] = {{"configuration_mp", 0, 0}};
    DB_LoadXAssets(configuration, 1, false);
    DB_SyncXAssets();
    const XZoneInfo code[] = {{"code_post_gfx_mp", 0, 0}};
    DB_LoadXAssets(code, 1, true);
    DB_SyncXAssets();
    const XZoneInfo common[] = {{"common_mp", 17, 0}};
    DB_LoadXAssets(common, 1, true);
    DB_SyncXAssets();
    if (map)
    {
        const XZoneInfo level[] = {{map, 2, 2}};
        DB_LoadXAssets(level, 1, false);
        DB_SyncXAssets();
    }
}

static int RunCheck(const char *map, const char *model, const char *anim, float time, const char *record, int32_t count)
{
    try
    {
        g_xanimHooks.error = [](const char *text) { throw std::runtime_error(text); };
        LoadZones(map);
        XAnimInit();
        DObjInit();
        const uint32_t blobs = XAnim_GetBlobCount();
        if (model)
        {
            PrintPose(model, anim, time);
        }
        else
        {
            const ModelFinder finder;
            CheckBasePoses();
            CheckAllAnims(finder);
            CheckTraces();
            CheckNotifies(finder);
            CheckPlayer(finder);
            if (record)
                RecordTrees(finder, record, count);
        }
        if (XAnimGetInfoUsage())
            Fail("%u anim infos were not given back", XAnimGetInfoUsage());
        if (XAnim_GetBlobCount() != blobs)
            Fail("%u part maps were not given back", XAnim_GetBlobCount() - blobs);
        DObjShutdown();
        XAnimShutdown();
    }
    catch (const std::exception &error)
    {
        Fail("%s", error.what());
    }
    DB_ShutdownXAssets();
    printf("%u failures\n", g_failures);
    return g_failures ? 1 : 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    const char *map = nullptr, *model = nullptr, *anim = nullptr;
    const char *record = nullptr;
    int32_t count = 0;
    float time = 0.0f;
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "-map") && i + 1 < argc)
        {
            map = argv[++i];
        }
        else if (!strcmp(argv[i], "-pose") && i + 3 < argc)
        {
            model = argv[++i];
            anim = argv[++i];
            time = (float)atof(argv[++i]);
        }
        else if (!strcmp(argv[i], "-record") && i + 2 < argc)
        {
            record = argv[++i];
            count = atoi(argv[++i]);
        }
        else
        {
            qos::g_gameFolder = argv[i];
        }
    }
    if (!qos::g_gameFolder)
    {
        printf("suqos_animcheck <game folder> [-map <name>] [-pose <model> <animation> <time>] [-record <file> <trees>]\n");
        return 2;
    }
    return qos::RunCheck(map, model, anim, time, record, count);
}
