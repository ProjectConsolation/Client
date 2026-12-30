#include "ragdoll.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// The commands of ragdoll.cfg.

namespace qos
{

RagdollDef ragdollDefs[RAGDOLL_MAX_DEFS];

constexpr float RADIANS = 0.01745329238474369f;
constexpr float PI = 3.14159274f;

static const char *arg(int32_t argc, const char *const *argv, int32_t i) { return i < argc ? argv[i] : ""; }
static float number(int32_t argc, const char *const *argv, int32_t i) { return (float)atof(arg(argc, argv, i)); }

static bool same(const char *a, const char *b, size_t count = SIZE_MAX)
{
    for (; count; --count, ++a, ++b)
    {
        if (tolower((uint8_t)*a) != tolower((uint8_t)*b))
            return false;
        if (!*a)
            break;
    }
    return true;
}

static RagdollDef *definition(const char *text)
{
    const uint32_t index = (uint32_t)atoi(text);
    return index < RAGDOLL_MAX_DEFS ? &ragdollDefs[index] : nullptr;
}

// jb_mp_s: 0x10448E10
static void Ragdoll_Clear_f(int32_t argc, const char *const *argv)
{
    RagdollDef *def = argc < 2 ? nullptr : definition(argv[1]);
    if (!def)
        return;
    *def = RagdollDef{};
    Ragdoll_RestartAll();
}

// jb_mp_s: 0x104491E0
static bool parse_geom_type(int32_t argc, const char *const *argv, RagdollBoneDef *bone)
{
    static const char *const types[] = {"n", "box", "brushmodel", "brush", "cyl", "cap"};
    if (argc < 10)
    {
        Ragdoll_Print("Ragdoll: Missing geom type arg %d\n", 10);
        return false;
    }
    const char *text = arg(argc, argv, 10);
    for (int32_t i = 0; i < 6; ++i)
    {
        if (same(types[i], text, strlen(types[i])))
        {
            bone->geomType = i;
            return true;
        }
    }
    Ragdoll_Print("Ragdoll: Unknown bone geom type %s\n", text);
    return false;
}

// jb_mp_s: 0x10449680
static void Ragdoll_Bone_f(int32_t argc, const char *const *argv)
{
    RagdollDef *def = argc < 12 ? nullptr : definition(argv[1]);
    if (!def)
        return;
    if (def->numBones >= RAGDOLL_MAX_BONES)
    {
        Ragdoll_Print("Ragdoll: Too many ragdoll bones, max %d\n", RAGDOLL_MAX_BONES);
        return;
    }
    RagdollBoneDef *bone = &def->boneDefs[def->numBones];
    for (int32_t i = 0; i < 2; ++i)
    {
        bone->animBoneNames[i] = 0;
        snprintf(bone->animBoneTextNames[i], sizeof(bone->animBoneTextNames[i]), "%s", argv[2 + i]);
    }
    bone->radius = number(argc, argv, 4);
    bone->percent = number(argc, argv, 5);
    bone->mass = number(argc, argv, 6) * 0.001000000047497451f;
    bone->friction = number(argc, argv, 7);
    bone->parentBone = atoi(argv[8]);
    if (bone->parentBone != -1 && (uint32_t)bone->parentBone >= (uint32_t)def->numBones)
    {
        Ragdoll_Print("Ragdoll: Child bones must come after parent bones: %d\n", bone->parentBone);
        return;
    }
    bone->mirror = atoi(argv[9]) != 0;
    if (!parse_geom_type(argc, argv, bone))
        return;
    bone->buoyancy = number(argc, argv, 11);
    if (std::fabs(bone->mass) < 0.000001f)
    {
        Ragdoll_Print("Ragdoll: Bone %d validation failed\n", def->numBones);
        return;
    }
    ++def->numBones;
    Ragdoll_RestartAll();
}

// jb_mp_s: 0x10449060
static void Ragdoll_Selfpair_f(int32_t argc, const char *const *argv)
{
    RagdollDef *def = argc < 4 ? nullptr : definition(argv[1]);
    if (!def)
        return;
    if (def->numSelfPairs >= RAGDOLL_MAX_SELF_PAIRS)
    {
        Ragdoll_Print("Ragdoll: Too many ragdoll self collision pairs, max %d\n", RAGDOLL_MAX_SELF_PAIRS);
        return;
    }
    for (int32_t i = 0; i < 2; ++i)
    {
        const uint8_t bone = (uint8_t)atoi(argv[2 + i]);
        def->selfPairs[def->numSelfPairs][i] = bone;
        if (bone >= def->numBones) // SUQOS: DEVIATION - the DLL lets the first bone that is not there through and would crash
        {
            Ragdoll_Print("Ragdoll: Bad self collision pair bone %d\n", bone);
            return;
        }
    }
    ++def->numSelfPairs;
    Ragdoll_RestartAll();
}

// jb_mp_s: 0x10449150
static bool parse_joint_type(int32_t argc, const char *const *argv, RagdollJointDef *joint)
{
    static const char *const types[] = {"none", "hinge", "swivel"};
    const char *text = arg(argc, argv, 3);
    for (int32_t i = 0; i < 3; ++i)
    {
        if (same(types[i], text))
        {
            joint->type = (RagdollJointType)i;
            return true;
        }
    }
    Ragdoll_Print("Ragdoll: Unknown joint type %s\n", text);
    return false;
}

// jb_mp_s: 0x104495A0
static void Ragdoll_Joint_f(int32_t argc, const char *const *argv)
{
    RagdollDef *def = argc < 4 ? nullptr : definition(argv[1]);
    if (!def)
        return;
    if (def->numJoints >= RAGDOLL_MAX_JOINTS)
    {
        Ragdoll_Print("Ragdoll: Too many ragdoll joints, max %d\n", RAGDOLL_MAX_JOINTS);
        return;
    }
    RagdollJointDef *joint = &def->jointDefs[def->numJoints];
    const uint32_t bone = (uint32_t)atoi(argv[2]);
    joint->bone = (uint8_t)bone;
    if (bone >= (uint32_t)def->numBones)
    {
        Ragdoll_Print("Ragdoll: Joint referenced nonexistent bone\n");
        return;
    }
    if (!bone)
    {
        Ragdoll_Print("Ragdoll: Joint referenced bone with no parent (0)\n");
        return;
    }
    if (!parse_joint_type(argc, argv, joint))
        return;
    ++def->numJoints;
    Ragdoll_RestartAll();
}

// jb_mp_s: 0x10449280
static bool parse_axis(int32_t argc, const char *const *argv, float *axis)
{
    const char *text = arg(argc, argv, 3);
    const bool negative = *text == '-';
    if (negative)
        ++text;
    static const char *const names[] = {"x", "y", "z", "n"}; // n: none
    for (int32_t i = 0; i < 4; ++i)
    {
        if (!same(names[i], text))
            continue;
        for (int32_t j = 0; j < 3; ++j)
            axis[j] = i == j ? negative ? -1.0f : 1.0f : 0.0f;
        return true;
    }
    Ragdoll_Print("Ragdoll: Unknown bone axis %s\n", text);
    return false;
}

static float clamp_angle(float angle) { return angle < -PI ? -PI : angle > PI ? PI : angle; }

// jb_mp_s: 0x10449390
static void Ragdoll_Limit_f(int32_t argc, const char *const *argv)
{
    RagdollDef *def = argc < 7 ? nullptr : definition(argv[1]);
    if (!def)
        return;
    if (def->numJoints >= RAGDOLL_MAX_JOINTS)
    {
        Ragdoll_Print("Ragdoll: Too many ragdoll joints, max %d\n", RAGDOLL_MAX_JOINTS);
        return;
    }
    const int32_t index = atoi(argv[2]);
    if ((uint32_t)index >= (uint32_t)def->numJoints)
    {
        Ragdoll_Print("Ragdoll: Angular limit added to nonexistent joint %d\n", index);
        return;
    }
    RagdollJointDef *joint = &def->jointDefs[index];
    const int32_t axis = joint->numLimitAxes;
    if (axis >= RAGDOLL_MAX_LIMIT_AXES)
    {
        Ragdoll_Print("Ragdoll: Too many limit axes for joint %d, max %d\n", index, RAGDOLL_MAX_LIMIT_AXES);
        return;
    }
    if (!parse_axis(argc, argv, joint->limitAxes[axis]))
        return;
    joint->axisFriction[axis] = number(argc, argv, 4);
    joint->minAngles[axis] = clamp_angle(number(argc, argv, 5) * RADIANS);
    joint->maxAngles[axis] = clamp_angle(number(argc, argv, 6) * RADIANS);
    ++joint->numLimitAxes;
    Ragdoll_RestartAll();
}

// Bones that go back to the pose of the model while the ragdoll runs. The DLL reads them, but no ragdoll ever has any
// (0x101CC4CE sets their count to 0), and the stock ragdoll.cfg names none.
// jb_mp_s: 0x10448F60 and 0x10448E70
static void Ragdoll_BaseLerpBone_f(int32_t, const char *const *)
{
}

const RagdollCommand ragdollCommands[] = {
    {"ragdoll_clear", Ragdoll_Clear_f},
    {"ragdoll_bone", Ragdoll_Bone_f},
    {"ragdoll_baselerp_bone", Ragdoll_BaseLerpBone_f},
    {"ragdoll_pin_bone", Ragdoll_BaseLerpBone_f},
    {"ragdoll_joint", Ragdoll_Joint_f},
    {"ragdoll_limit", Ragdoll_Limit_f},
    {"ragdoll_selfpair", Ragdoll_Selfpair_f},
};
const int32_t ragdollCommandCount = (int32_t)(sizeof(ragdollCommands) / sizeof(ragdollCommands[0]));

} // namespace qos
