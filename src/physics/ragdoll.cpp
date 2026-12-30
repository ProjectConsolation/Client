#include "ragdoll.h"

#include "DynEntity/dynentity.h"
#include "xanim/anim_player.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace qos
{

RagdollHooks ragdollHooks;
Ragdoll ragdollBodies[RAGDOLL_MAX_BODIES];

constexpr float FORCE_SCALE = 0.001000000047497451f;
constexpr float FRICTION_WHILE_STARTING = 1.0f;

void Ragdoll_Print(const char *fmt, ...)
{
    if (!ragdollHooks.print)
        return;
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    ragdollHooks.print(text);
}

static const RagdollDef &definition(const Ragdoll *body) { return ragdollDefs[body->def]; }

static DObj_s *body_dobj(const Ragdoll *body)
{
    return ragdollHooks.getDObj ? ragdollHooks.getDObj(body->localClientNum, body->entnum) : nullptr;
}

// ---- rotations ----

// A mirrored bone is turned by 180 degrees about its z axis: quat * (0, 0, 1, 0).
// jb_mp_s: 0x101CC520
static void mirror_quat(float *quat)
{
    const float q[4] = {quat[0], quat[1], quat[2], quat[3]};
    quat[0] = q[1];
    quat[1] = -q[0];
    quat[2] = q[3];
    quat[3] = -q[2];
}

static void normalize_quat(float *q)
{
    const float length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (length == 0.0f)
        return;
    for (int32_t i = 0; i < 4; ++i)
        q[i] *= 1.0f / length;
}

// Between -1 and 1. The seed is that of the DLL.
static float ragdoll_random()
{
    static uint32_t seed = 0x89ABCDEF;
    seed = seed * 214013 + 2531011;
    return (float)(seed >> 17) * 2.0f * 0.000030517578125f - 1.0f;
}

static phys_vec3 near_center(const PhysObj *obj)
{
    phys_vec3 p = obj->rb->m_mat.w;
    p.x += ragdoll_random();
    p.y += ragdoll_random();
    p.z += ragdoll_random();
    return p;
}

// ---- making the bodies ----

// jb_mp_s: 0x101D3900
static bool bind_definition(RagdollDef *def)
{
    if (!def->numBones)
        return false;
    if (def->bound)
        return true;
    if (!ragdollHooks.getString)
        return false;
    for (int32_t i = 0; i < def->numBones; ++i)
    {
        RagdollBoneDef &bone = def->boneDefs[i];
        for (int32_t j = 0; j < 2; ++j)
        {
            if (!strcmp(bone.animBoneTextNames[j], "none"))
                bone.animBoneNames[j] = 0;
            else if (!(bone.animBoneNames[j] = ragdollHooks.getString(bone.animBoneTextNames[j])))
                return false;
        }
    }
    def->bound = true;
    return true;
}

static bool find_bone(const DObj_s *obj, uint32_t name, uint8_t *index)
{
    *index = 0;
    return DObjGetBoneIndex(obj, name, index) && *index != 0xFF;
}

// jb_mp_s: 0x101CCE70
static bool has_all_bones(const Ragdoll *body)
{
    const RagdollDef &def = definition(body);
    const DObj_s *obj = body_dobj(body);
    if (!obj)
        return false;
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        uint8_t index;
        if (!find_bone(obj, def.boneDefs[i].animBoneNames[0], &index))
            return false;
        if (def.boneDefs[i].animBoneNames[1] && !find_bone(obj, def.boneDefs[i].animBoneNames[1], &index))
            return false;
    }
    return true;
}

// jb_mp_s: 0x101D1460
static bool create_bone_object(Ragdoll *body, const RagdollBoneDef &def, RagdollBone *bone)
{
    const DObj_s *obj = body_dobj(body);
    if (!obj || !find_bone(obj, def.animBoneNames[0], &bone->animBones[0]))
        return false;
    bone->animBones[1] = 0;
    if (def.animBoneNames[1] && !find_bone(obj, def.animBoneNames[1], &bone->animBones[1]))
        return false;

    // The model as it was built, at the place of the entity.
    float origin[3];
    float angles[3];
    if (!ragdollHooks.getPose || !ragdollHooks.getPose(body->localClientNum, body->entnum, origin, angles))
        return false;
    phys_mat44 pose = phys_angles_to_mat(angles);
    pose.w = phys_vec3(origin);
    DObjAnimMat mat;
    DObjGetBasePoseMatrix(obj, bone->animBones[0], &mat);
    const phys_vec3 start = phys_full_multiply(pose, phys_vec3(mat.trans));
    float quat[4];
    phys_mat_to_quat(phys_multiply_rotation(pose, phys_quat_to_mat(mat.quat)), quat);
    if (def.mirror)
        mirror_quat(quat);
    phys_vec3 end = start;
    if (bone->animBones[1])
    {
        DObjGetBasePoseMatrix(obj, bone->animBones[1], &mat);
        end = phys_full_multiply(pose, phys_vec3(mat.trans));
    }

    const int32_t boneIndex = (int32_t)(bone - body->bones);
    bone->parentBone = def.parentBone;
    bone->length = phys_abs(end - start);
    // The numbers are those of the second definition: head, forearms and calves reach past their last joint.
    float extra = 0.0f;
    if (boneIndex == 5 || boneIndex == 7 || boneIndex == 9 || boneIndex == 11)
        extra = 1.0f;
    if (boneIndex == 3)
        extra = 3.0f;
    const int32_t axis = boneIndex ? 0 : 2;
    const float halfLength = bone->length * 0.5f + extra;
    bone->center[0] = 0.0f;
    bone->center[1] = 0.0f;
    bone->center[2] = 0.0f;
    bone->center[axis] = halfLength;

    PhysPreset preset{};
    preset.name = "ragdoll_bone";
    preset.mass = def.mass;
    preset.friction = def.friction;
    preset.bulletForceScale = 1.0f;
    preset.explosiveForceScale = 1.0f;
    gjk_base_t *geom = Phys_CreateCapsuleGeom(phys_vec3(bone->center), axis, def.radius, halfLength, (uintptr_t)bone);
    float position[3];
    start.copy_to(position);
    bone->obj = Phys_ObjCreate(PHYS_WORLD_RAGDOLL, position, quat, geom, &preset, -1);
    if (!bone->obj)
    {
        Ragdoll_Print("Ragdoll: Failed to create rigid body\n");
        return false;
    }
    float dir[3];
    if (body->gravityDir == DYNENT_DEFAULT_GRAVITY_DIR)
        memcpy(dir, g_defaultGravityDir, sizeof(dir));
    else
        DynEnt_UnpackGravityDir(body->gravityDir, dir);
    Phys_ObjSetGravityDir(bone->obj, dir);
    Phys_ObjSetGravityScale(bone->obj, body->gravityScale != 1.0f ? body->gravityScale : g_defaultGravityScale); // straight down again; as the DLL
    return true;
}

// The shapes become one group that does not collide with itself, but for the chosen pairs.
// jb_mp_s: 0x101D22E0
static bool create_objects(Ragdoll *body)
{
    const RagdollDef &def = definition(body);
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        if (!create_bone_object(body, def.boneDefs[i], &body->bones[i]))
            return false;
    }
    broad_phase_memory &bpm = *g_broad_phase;
    body->selfPairCount = 0;
    for (int32_t i = 0; i < def.numSelfPairs; ++i)
    {
        const PhysObj *a = body->bones[def.selfPairs[i][0]].obj;
        const PhysObj *b = body->bones[def.selfPairs[i][1]].obj;
        broad_phase_chosen_pair *pair = a && b ? bpm.m_chosen_pairs.add() : nullptr;
        if (!pair)
            continue;
        pair->m_bpi1 = static_cast<broad_phase_info *>(a->bpb);
        pair->m_bpi2 = static_cast<broad_phase_info *>(b->bpb);
        body->selfPairs[body->selfPairCount++] = pair;
    }
    body->bpg = bpm.create_bpg();
    if (!body->bpg)
        return false;
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        broad_phase_info *bpi = static_cast<broad_phase_info *>(body->bones[i].obj->bpb);
        bpm.m_sap.remove(bpi);
        bpi->m_surface_type = SURFACE_TYPE_RAGDOLL;
        bpi->m_owner = body;
        bpm.group_add(body->bpg, bpi);
        body->bones[i].obj->bpb = nullptr; // the group has it now
    }
    if (!bpm.m_sap.add(body->bpg))
        return false;
    body->bpg->m_flags |= broad_phase_base::BPG_FLAG_SWEEP;
    return true;
}

// jb_mp_s: 0x101CFEF0
static void destroy_objects(Ragdoll *body)
{
    for (int32_t i = 0; i < body->selfPairCount; ++i)
        g_broad_phase->m_chosen_pairs.remove(body->selfPairs[i]);
    body->selfPairCount = 0;
    if (body->bpg)
        g_broad_phase->destroy(body->bpg);
    body->bpg = nullptr;
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        Phys_ObjDestroy(body->bones[i].obj); // with its joints
        body->bones[i].obj = nullptr;
    }
}

// jb_mp_s: 0x101CA530
static rigid_body_constraint_ragdoll *create_hinge(const PhysObj *obj, const PhysObj *parent, const phys_vec3 &anchor, const phys_vec3 &axis,
                                                   const RagdollJointDef &def)
{
    rigid_body_constraint_ragdoll *joint = physics_system::create_constraint(g_physics_system->m_ragdolls, obj->rb, parent->rb);
    if (!joint)
    {
        Ragdoll_Print("Physics: Out of hinge joints (%d max)\n", 176);
        return nullptr;
    }
    const phys_mat44 &m1 = obj->rb->m_mat;
    const phys_mat44 &m2 = parent->rb->m_mat;
    joint->set(phys_full_inv_multiply(m1, anchor), phys_full_inv_multiply(m2, anchor));
    // The angle is that between the x axes of the bones, or between x and the z axis of the hips.
    const phys_vec3 ref(1.0f, 0.0f, 0.0f);
    const phys_vec3 parentRef = def.bone == 1 ? phys_vec3(0.0f, 0.0f, 1.0f) : ref;
    joint->set_hinge(phys_inv_multiply(m1, axis), phys_inv_multiply(m2, axis), ref, parentRef, def.minAngles[0], def.maxAngles[0]);
    joint->set_damp_k(def.axisFriction[0] * 15.0f);
    return joint;
}

// jb_mp_s: 0x101C9C00
static rigid_body_constraint_ragdoll *create_swivel(const PhysObj *obj, const PhysObj *parent, const phys_vec3 &anchor, const phys_vec3 *axes,
                                                    const RagdollJointDef &def)
{
    rigid_body_constraint_ragdoll *joint = physics_system::create_constraint(g_physics_system->m_ragdolls, obj->rb, parent->rb);
    if (!joint)
    {
        Ragdoll_Print("Physics: Out of hinge joints (%d max)\n", 176);
        return nullptr;
    }
    const phys_mat44 &m1 = obj->rb->m_mat;
    const phys_mat44 &m2 = parent->rb->m_mat;
    joint->set(phys_full_inv_multiply(m1, anchor), phys_full_inv_multiply(m2, anchor));
    const float minAngle = def.minAngles[0] <= -1.2f ? -1.2f : def.minAngles[0];
    const float maxAngle = def.maxAngles[0] >= 1.2f ? 1.2f : def.maxAngles[0];
    joint->set_swivel(phys_inv_multiply(m1, axes[0]), phys_inv_multiply(m2, axes[0]), -phys_inv_multiply(m1, axes[1]),
                      -phys_inv_multiply(m2, axes[1]), minAngle, maxAngle);
    // Both cones are about the first axis, and only half of the range counts, wherever its middle is.
    for (int32_t i = 1; i < def.numLimitAxes; ++i)
        joint->add_joint_limit(phys_inv_multiply(m1, axes[0]), (def.maxAngles[i] - def.minAngles[i]) * 0.5f);
    return joint;
}

// jb_mp_s: 0x101D1190
static bool create_joint(Ragdoll *body, RagdollJointDef *def, rigid_body_constraint_ragdoll **joint)
{
    const RagdollBone &bone = body->bones[def->bone];
    if (!bone.obj || bone.parentBone < 0 || !body->bones[bone.parentBone].obj)
        return false;
    const PhysObj *parent = body->bones[bone.parentBone].obj;
    if (!def->numLimitAxes)
    {
        def->limitAxes[0][0] = 0.0f;
        def->limitAxes[0][1] = 0.0f;
        def->limitAxes[0][2] = 1.0f;
        def->axisFriction[0] = 0.0f;
        def->minAngles[0] = -1.57079637f;
        def->maxAngles[0] = 1.57079637f;
        def->numLimitAxes = 1;
    }
    const phys_mat44 pose = phys_full_multiply_mat(bone.obj->rb->m_mat, bone.obj->cg_to_rb);
    phys_vec3 axes[RAGDOLL_MAX_LIMIT_AXES];
    for (int32_t i = 0; i < def->numLimitAxes; ++i)
        axes[i] = phys_multiply(pose, phys_vec3(def->limitAxes[i]));
    if (def->type == RAGDOLL_JOINT_HINGE)
        *joint = create_hinge(bone.obj, parent, pose.w, axes[0], *def);
    else if (def->type == RAGDOLL_JOINT_SWIVEL)
        *joint = create_swivel(bone.obj, parent, pose.w, axes, *def);
    return true;
}

// jb_mp_s: 0x101D3520 and 0x101D2540
static bool create_physics(Ragdoll *body)
{
    bool ok = create_objects(body);
    for (int32_t i = 0; ok && i < body->numJoints; ++i)
        ok = create_joint(body, &ragdollDefs[body->def].jointDefs[i], &body->joints[i]);
    if (!ok)
    {
        destroy_objects(body);
        memset(body->joints, 0, sizeof(body->joints));
    }
    return ok;
}

// jb_mp_s: 0x101CFF80. The four points that could pin a ragdoll there are never made and left out.
static void remove_physics(Ragdoll *body)
{
    memset(body->joints, 0, sizeof(body->joints));
    destroy_objects(body);
}

// ---- poses ----

static void set_surface_type(Ragdoll *body, int32_t type)
{
    for (broad_phase_info *bpi = body->bpg ? body->bpg->m_list_bpi_head : nullptr; bpi; bpi = bpi->next_in_group())
        bpi->m_surface_type = type;
}

// The bones of the animation, without the ragdoll.
// jb_mp_s: 0x101D25B0 and 0x101D2220
static void snapshot_animation(Ragdoll *body)
{
    DObj_s *obj = body_dobj(body);
    if (!obj || !ragdollHooks.calcBone)
        return;
    const RagdollDef &def = definition(body);
    phys_vec3 offset;
    if (ragdollHooks.getSkelOffset)
        ragdollHooks.getSkelOffset(&offset.x);
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        const uint8_t bone = body->bones[i].animBones[0];
        ragdollHooks.calcBone(body->localClientNum, body->entnum, obj, bone);
        if (!obj->skel.mat)
            continue;
        const DObjAnimMat &mat = obj->skel.mat[bone];
        RagdollBoneOrientation &out = body->boneOrientations[i];
        memcpy(out.orientation, mat.quat, sizeof(out.orientation));
        (phys_vec3(mat.trans) + offset).copy_to(out.origin);
        if (def.boneDefs[i].mirror)
            mirror_quat(out.orientation);
    }
}

// Keeps the pose with the one before it, for the velocities.
// jb_mp_s: 0x101CD630
static void capture_pose(Ragdoll *body, int32_t msec)
{
    phys_mat44 *mats = body->captured[++body->captureCount & 1];
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        RagdollBoneOrientation &bone = body->boneOrientations[i];
        normalize_quat(bone.orientation);
        mats[i] = phys_quat_to_mat(bone.orientation);
        mats[i].w = phys_vec3(bone.origin);
    }
    body->captureDeltaT = (float)(msec / 1000.0);
}

// The way of the first step starts near the hips, so that no limb begins on the other side of a wall.
static void start_sweep_at(rigid_body *rb, const phys_vec3 &hips)
{
    phys_vec3 d = hips - rb->m_mat.w;
    d.z += 1.07099993133545f;
    const float length = phys_abs(d);
    rb->m_last_position = rb->m_mat.w;
    if (length > 1.0f)
        rb->m_last_position += d * ((length - 1.0f) / length);
}

// jb_mp_s: 0x101CDF60
static void tighten_joints(Ragdoll *body)
{
    float maxErrorSq = 0.0f;
    for (int32_t iteration = 0; iteration < 100 && body->numJoints > 0; ++iteration)
    {
        maxErrorSq = 0.0f;
        for (int32_t i = 0; i < body->numJoints; ++i)
        {
            if (!body->joints[i])
                continue;
            const float errorSq = body->joints[i]->pull_together();
            if (errorSq > maxErrorSq)
                maxErrorSq = errorSq;
        }
        if (!(maxErrorSq > 0.0000099999997f))
            break;
    }
}

// The pose and speed of the animation in its last two frames.
// jb_mp_s: 0x101CE390
static void start_from_captures(Ragdoll *body)
{
    const phys_mat44 *now = body->captured[body->captureCount & 1];
    const phys_mat44 *before = body->captured[(body->captureCount + 1) & 1];
    const phys_vec3 hips = before[0].w;
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        const PhysObj *obj = body->bones[i].obj;
        rigid_body *rb = obj->rb;
        const phys_mat44 toBody = phys_full_inverse(obj->cg_to_rb);
        const phys_mat44 mat = phys_full_multiply_mat(now[i], toBody);
        phys_vec3 tVel;
        phys_vec3 aVel;
        phys_calc_velocities(phys_full_multiply_mat(before[i], toBody), mat, body->captureDeltaT, tVel, aVel);
        rb->set_t_vel(tVel);
        rb->set_a_vel(aVel);
        rb->m_gravity_acc_vec = {};
        rb->m_mat = mat;
        start_sweep_at(rb, hips);
    }
    set_surface_type(body, SURFACE_TYPE_RAGDOLL_START);
    tighten_joints(body);
}

// jb_mp_s: 0x101CFB40
static void start_from_orientations(Ragdoll *body)
{
    const RagdollDef &def = definition(body);
    const phys_vec3 hips(body->boneOrientations[0].origin);
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        const RagdollBoneOrientation &bone = body->boneOrientations[i];
        PhysObj *obj = body->bones[i].obj;
        if (!obj)
            continue;
        float quat[4];
        memcpy(quat, bone.orientation, sizeof(quat));
        if (def.boneDefs[i].mirror)
            mirror_quat(quat);
        Phys_ObjSetPose(obj, bone.origin, quat);
        start_sweep_at(obj->rb, hips);
    }
    tighten_joints(body);
}

// jb_mp_s: 0x101D2830
static void snapshot_bodies(Ragdoll *body)
{
    if (body->state != RAGDOLL_TUNNEL_TEST && body->state != RAGDOLL_RUNNING)
        return;
    const RagdollDef &def = definition(body);
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        if (!body->bones[i].obj)
            continue;
        RagdollBoneOrientation &bone = body->boneOrientations[i];
        Phys_ObjGetPose(body->bones[i].obj, bone.origin, bone.orientation);
        if (def.boneDefs[i].mirror)
            mirror_quat(bone.orientation);
    }
}

// ---- forces ----

// Every bone gets its share. From the hit bone on, all get more: the DLL changes the share itself.
// jb_mp_s: 0x101CD380
static void launch(Ragdoll *body, const float *force, int32_t hitBone)
{
    float share = 1.0f / (float)body->numBones;
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        const PhysObj *obj = body->bones[i].obj;
        if (!obj)
            continue;
        const phys_vec3 point = near_center(obj);
        if (i == hitBone)
            share *= physDvars.ragdollHitBoneForceScale;
        obj->rb->add_force(point, phys_vec3(force) * (share * FORCE_SCALE), 1.0f);
    }
}

// jb_mp_s: 0x101CD9C0
static void explode(Ragdoll *body, bool isCylinder, const phys_vec3 &origin, float innerRadius, float outerRadius, const phys_vec3 &impulse,
                    float scale)
{
    const float outerSq = outerRadius * outerRadius;
    const float innerSq = innerRadius * innerRadius;
    const float invRange = outerSq > innerSq ? 1.0f / (outerSq - innerSq) : 0.0f;
    const float share = 1.0f / (float)body->numBones;
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        const PhysObj *obj = body->bones[i].obj;
        if (!obj)
            continue;
        const phys_vec3 point = near_center(obj);
        phys_vec3 dir = point - origin;
        const float distanceSq = phys_abs_squared(dir);
        if (distanceSq >= outerSq)
            continue;
        phys_vec3 force = impulse * share;
        if (impulse.x == 0.0f && impulse.y == 0.0f && impulse.z == 0.0f)
        {
            if (isCylinder)
                dir.z = 0.0f;
            float length = phys_abs(dir);
            if (length > 0.0f)
                dir *= 1.0f / length;
            dir.z += physDvars.ragdollExplodeUpbias;
            length = phys_abs(dir);
            if (length > 0.0f)
                dir *= 1.0f / length;
            const float falloff = distanceSq > innerSq ? (outerSq - distanceSq) * invRange : 1.0f;
            force = dir * (physDvars.ragdollExplodeForce * scale * falloff * share);
        }
        obj->rb->add_force(point, force * FORCE_SCALE, 1.0f);
    }
}

// jb_mp_s: 0x101CF9B0
void Ragdoll_ExplosionEvent(bool isCylinder, const float *origin, float innerRadius, float outerRadius, const float *impulse, float scale)
{
    if (outerRadius == 0.0f)
        return;
    for (Ragdoll &body : ragdollBodies)
    {
        if (!body.inUse)
            continue;
        phys_vec3 d = phys_vec3(body.boneOrientations[0].origin) - phys_vec3(origin);
        if (isCylinder)
            d.z = 0.0f;
        if (phys_abs_squared(d) >= outerRadius * outerRadius)
            continue;
        if (body.state == RAGDOLL_RUNNING)
        {
            body.stateMsec = 0;
            body.stateFrames = 0;
            body.stableTime = 0;
        }
        if (body.state != RAGDOLL_IDLE || Ragdoll_NewState(&body, RAGDOLL_RUNNING))
            explode(&body, isCylinder, phys_vec3(origin), innerRadius, outerRadius, phys_vec3(impulse), scale);
    }
}

// ---- states ----

// jb_mp_s: 0x101D0040
static bool enter_dead(Ragdoll *body, RagdollState, RagdollState)
{
    remove_physics(body);
    const int32_t references = body->references;
    *body = Ragdoll{};
    body->inUse = true;
    body->references = references;
    // SUQOS: DEVIATION - the DLL leaves these at 0, which would pull a restarted ragdoll sideways. It never restarts one.
    body->gravityDir = DYNENT_DEFAULT_GRAVITY_DIR;
    body->gravityScale = 1.0f;
    return true;
}

// jb_mp_s: 0x101CC4B0
static bool exit_dead(Ragdoll *body, RagdollState, RagdollState)
{
    const RagdollDef &def = definition(body);
    body->numBones = def.numBones;
    body->numJoints = def.numJoints;
    return true;
}

// jb_mp_s: 0x101D1040
static bool exit_dobj_wait(Ragdoll *body, RagdollState, RagdollState newState)
{
    if (newState == RAGDOLL_DEAD)
        return true;
    const RagdollDef &def = definition(body);
    const DObj_s *obj = body_dobj(body);
    if (!obj)
        return false;
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        RagdollBone &bone = body->bones[i];
        bone.parentBone = def.boneDefs[i].parentBone;
        bone.animBones[1] = 0;
        if (!find_bone(obj, def.boneDefs[i].animBoneNames[0], &bone.animBones[0]))
            return false;
        // SUQOS: DEVIATION - "none" is let through, as everywhere else in the DLL; no stock definition has it.
        if (def.boneDefs[i].animBoneNames[1] && !find_bone(obj, def.boneDefs[i].animBoneNames[1], &bone.animBones[1]))
            return false;
    }
    return true;
}

// jb_mp_s: 0x101D3640
static bool enter_tunnel_test(Ragdoll *body, RagdollState, RagdollState)
{
    if (!create_physics(body))
    {
        Ragdoll_NewState(body, RAGDOLL_DEAD);
        Ragdoll_Print("Ragdoll failed to create.\n");
        return true;
    }
    start_from_captures(body);
    Ragdoll_NewState(body, RAGDOLL_RUNNING);
    if (body->hasLaunch)
        launch(body, body->launchForce, body->launchBone);
    return true;
}

// jb_mp_s: 0x101D2AA0
static bool enter_idle(Ragdoll *body, RagdollState, RagdollState)
{
    // The state is the new one already, so this is all there is of the pose: that of the last frame.
    remove_physics(body);
    return true;
}

// jb_mp_s: 0x101D35E0
static bool exit_idle(Ragdoll *body, RagdollState, RagdollState newState)
{
    body->mode = RAGDOLL_MODE_FREE;
    if (newState < RAGDOLL_VELOCITY_CAPTURE)
        return true;
    if (!has_all_bones(body) || body->state < RAGDOLL_TUNNEL_TEST || !create_physics(body))
        return false;
    start_from_orientations(body);
    return true;
}

// jb_mp_s: 0x101D0070
static void update_dobj_wait(Ragdoll *body, int32_t)
{
    if (body->stateFrames > 3)
    {
        Ragdoll_Print("Ragdoll activation timed out waiting for dobj 0x%x\n", 0);
        Ragdoll_NewState(body, RAGDOLL_DEAD);
    }
    else if (has_all_bones(body))
        Ragdoll_NewState(body, RAGDOLL_VELOCITY_CAPTURE);
}

// jb_mp_s: 0x101D34C0
static void update_velocity_capture(Ragdoll *body, int32_t msec)
{
    snapshot_animation(body);
    capture_pose(body, msec);
    if (body->captureCount == 2)
    {
        body->velCaptureMsec = body->stateMsec;
        Ragdoll_NewState(body, RAGDOLL_TUNNEL_TEST);
    }
}

// jb_mp_s: 0x101CCA50
static void let_go(Ragdoll *body)
{
    body->mode = RAGDOLL_MODE_FREE;
    for (int32_t i = 0; i < body->numBones; ++i)
        body->bones[i].obj->rb->m_gravity_acc_vec = {0.0f, 0.0f, -800.0f};
    set_surface_type(body, SURFACE_TYPE_RAGDOLL);
}

// While the animation runs, the bodies get its speeds. They collide without friction meanwhile.
// jb_mp_s: 0x101D2AE0
static void follow_animation(Ragdoll *body, int32_t msec)
{
    if (body->mode == RAGDOLL_MODE_FREE)
        return;
    if (body->mode == RAGDOLL_MODE_START)
    {
        body->mode = RAGDOLL_MODE_ANIM;
        return;
    }
    constexpr float FADE_START = 0.60000002f;
    DObj_s *obj = body_dobj(body);
    if (!obj || !obj->player || !obj->player->active || !obj->player->player || body->launchIsFree)
    {
        let_go(body);
        return;
    }
    const float time = obj->player->player->GetBaseAnimTime();
    if (time > 0.949999988079071 || (body->mode > RAGDOLL_MODE_ANIM && time < FADE_START))
    {
        let_go(body);
        return;
    }
    if (time > FADE_START)
        body->mode = RAGDOLL_MODE_ANIM_FADING;

    // The bones are calculated as if there were no ragdoll: it does not move any before RAGDOLL_TUNNEL_TEST.
    const RagdollState state = body->state;
    body->state = RAGDOLL_VELOCITY_CAPTURE;
    DObjClearSkel(obj);
    snapshot_animation(body);
    body->state = state;
    capture_pose(body, msec);
    DObjClearSkel(obj);

    const phys_mat44 *now = body->captured[body->captureCount & 1];
    const phys_mat44 *before = body->captured[(body->captureCount + 1) & 1];
    float fade = (time - 0.6000000238418579f) * 4.0f / 0.3499999642372131f;
    fade = fade < 0.0f ? 0.0f : fade > 1.0f ? 1.0f : fade;
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        const PhysObj *physObj = body->bones[i].obj;
        rigid_body *rb = physObj->rb;
        const phys_mat44 toBody = phys_full_inverse(physObj->cg_to_rb);
        const phys_mat44 from = phys_full_multiply_mat(before[i], toBody);
        phys_vec3 tVel;
        phys_vec3 aVel;
        phys_calc_velocities(from, phys_full_multiply_mat(now[i], toBody), body->captureDeltaT, tVel, aVel);
        if (body->mode != RAGDOLL_MODE_ANIM)
            rb->m_gravity_acc_vec = {0.0f, 0.0f, fade * -800.0f};
        else if (i < 3)
        {
            // The torso also goes down to where the animation has it.
            phys_vec3 toPose;
            phys_vec3 unused;
            phys_calc_velocities(rb->m_mat, from, body->captureDeltaT, toPose, unused);
            const float limit = body->captureDeltaT * 200.0f;
            if (toPose.z < 0.0f)
                tVel.z += toPose.z < -limit ? -limit : toPose.z;
        }
        rb->m_force_sum = (tVel - rb->m_t_vel) * (1.0f / rb->m_inv_mass);
        rb->cap_force_sum();
        rb->set_torque_sum(rb->get_inertia_multiply(aVel - rb->m_a_vel));
    }
}

// Joints are loose while the animation leads and get stiffer afterwards.
// jb_mp_s: 0x101CC890
static void update_friction(Ragdoll *body)
{
    const RagdollDef &def = definition(body);
    const bool isFree = body->mode == RAGDOLL_MODE_FREE;
    float lerp = (float)body->stateMsec / (float)physDvars.ragdollJointlerpTime;
    lerp = lerp < 0.0f ? 0.0f : lerp > 1.0f ? 1.0f : lerp;
    const float scale = lerp + FRICTION_WHILE_STARTING;
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        if (isFree)
            body->bones[i].obj->flags &= ~(uint32_t)PhysObj::FLAG_NO_DRAG;
        else
            body->bones[i].obj->flags |= PhysObj::FLAG_NO_DRAG;
    }
    for (int32_t i = 0; i < body->numJoints; ++i)
    {
        const RagdollJointDef &joint = def.jointDefs[i];
        if (!body->joints[i] || joint.type == RAGDOLL_JOINT_NONE)
            continue;
        float friction = 0.0f;
        if (isFree)
        {
            friction = joint.axisFriction[0] * scale;
            if (joint.type == RAGDOLL_JOINT_SWIVEL && joint.axisFriction[1] * scale >= friction)
                friction = joint.axisFriction[1] * scale;
        }
        body->joints[i]->set_damp_k(friction * physDvars.ragdollJointDampScale);
    }
}

// jb_mp_s: 0x101D35C0
static void update_running_prolog(Ragdoll *body, int32_t msec)
{
    follow_animation(body, msec);
    update_friction(body);
}

// The parts about water of the DLL are left out: no map has any, see docs/PHYSICS.md.
// jb_mp_s: 0x101CC720
static bool check_idle(Ragdoll *body, int32_t msec)
{
    if (body->stateMsec > physDvars.ragdollMaxLife)
        return true;
    int32_t stable = 0;
    for (int32_t i = 0; i < body->numBones; ++i)
        stable += (body->bones[i].obj->rb->m_flags & rigid_body::FLAG_STABLE) != 0;
    if ((float)stable <= (float)body->numBones * 0.75f)
        body->stableTime = 0;
    else
        body->stableTime += msec;
    return body->stableTime > 250;
}

// jb_mp_s: 0x101D3580
static void update_running_epilog(Ragdoll *body, int32_t msec)
{
    snapshot_bodies(body);
    if (check_idle(body, msec))
        Ragdoll_NewState(body, RAGDOLL_IDLE);
}

struct ragdoll_state_functions
{
    bool (*enter)(Ragdoll *body, RagdollState oldState, RagdollState newState);
    bool (*exit)(Ragdoll *body, RagdollState oldState, RagdollState newState);
    void (*prolog)(Ragdoll *body, int32_t msec);
    void (*epilog)(Ragdoll *body, int32_t msec);
};

// jb_mp_s: 0x10554E98
static const ragdoll_state_functions s_states[RAGDOLL_NUM_STATES] = {
    {enter_dead, exit_dead, nullptr, nullptr},
    {nullptr, exit_dobj_wait, update_dobj_wait, nullptr},
    {nullptr, nullptr, update_velocity_capture, nullptr},
    {enter_tunnel_test, nullptr, nullptr, nullptr},
    {nullptr, nullptr, update_running_prolog, update_running_epilog},
    {enter_idle, exit_idle, nullptr, nullptr},
};

// jb_mp_s: 0x101CC3E0
bool Ragdoll_NewState(Ragdoll *body, RagdollState state)
{
    const RagdollState old = body->state;
    if (old == state)
        return true;
    if (s_states[old].exit && !s_states[old].exit(body, old, state))
        return false;
    body->state = state;
    if (s_states[state].enter && !s_states[state].enter(body, old, state))
    {
        body->state = old;
        return false;
    }
    body->stateFrames = 0;
    body->stateMsec = 0;
    body->stableTime = 0;
    return true;
}

// jb_mp_s: 0x101CC390 and 0x101CC340
static void update_body(Ragdoll *body, int32_t msec, void (*ragdoll_state_functions::*function)(Ragdoll *, int32_t))
{
    RagdollState state;
    do
    {
        state = body->state;
        if (s_states[state].*function)
            (s_states[state].*function)(body, msec);
    } while (state != body->state);
    body->stateMsec += msec;
    ++body->stateFrames;
}

static bool is_active() { return physDvars.ragdollEnable && !(ragdollHooks.isPaused && ragdollHooks.isPaused()); }

// jb_mp_s: 0x101D00D0
void Ragdoll_PrologUpdate(int32_t msec)
{
    if (!is_active())
        return;
    for (Ragdoll &body : ragdollBodies)
    {
        if (body.inUse)
            update_body(&body, msec, &ragdoll_state_functions::prolog);
    }
}

// Like the prolog it adds the time of the frame to stateMsec, so all times of the states run twice as fast. As the DLL.
// jb_mp_s: 0x101CC6E0
void Ragdoll_Update(int32_t msec)
{
    if (!is_active())
        return;
    for (Ragdoll &body : ragdollBodies)
    {
        if (body.inUse)
            update_body(&body, msec, &ragdoll_state_functions::epilog);
    }
}

void Ragdoll_RestartAll()
{
    for (Ragdoll &body : ragdollBodies)
    {
        if (body.inUse && body.state >= RAGDOLL_VELOCITY_CAPTURE)
            Ragdoll_NewState(&body, RAGDOLL_DOBJ_WAIT);
    }
}

// ---- for the client game ----

// jb_mp_s: 0x101D3B50 and 0x101D3740
static Ragdoll *unused_body()
{
    for (Ragdoll &body : ragdollBodies)
    {
        if (body.inUse)
            continue;
        body = Ragdoll{};
        body.inUse = true;
        body.references = 1;
        body.gravityDir = DYNENT_DEFAULT_GRAVITY_DIR;
        body.gravityScale = 1.0f;
        return &body;
    }
    return nullptr;
}

// jb_mp_s: 0x101D3B90 and 0x101D38A0
Ragdoll *Ragdoll_CreateForDObj(int32_t localClientNum, int32_t entnum, bool reset, bool share, const float *force)
{
    constexpr int32_t DEFINITION = 1; // the DLL never takes the first one
    if (!Phys_IsInitialized() || !bind_definition(&ragdollDefs[DEFINITION]))
        return nullptr;
    Ragdoll *body = nullptr;
    for (Ragdoll &other : ragdollBodies)
    {
        if (share && other.inUse && other.entnum == entnum && other.state != RAGDOLL_DEAD)
        {
            body = &other;
            ++body->references;
            break;
        }
    }
    if (!body)
        body = unused_body();
    if (!body)
        return nullptr;
    if (reset)
        Ragdoll_NewState(body, RAGDOLL_DEAD);
    if (body->state == RAGDOLL_DEAD)
    {
        body->entnum = entnum;
        body->localClientNum = localClientNum;
        body->def = DEFINITION;
        Ragdoll_NewState(body, RAGDOLL_DOBJ_WAIT);
    }
    body->localClientNum = localClientNum;
    body->hasLaunch = force != nullptr;
    if (force)
        memcpy(body->launchForce, force, sizeof(body->launchForce));
    // SUQOS: DEVIATION - 0x102B6240 leaves these two of the five values it hands over unset, so in the DLL they are
    // whatever was on the stack.
    body->launchIsFree = false;
    body->launchBone = -1;
    return body;
}

// jb_mp_s: 0x1044A3C0, the part about ragdolls
void Ragdoll_Release(Ragdoll *body)
{
    if (!body || !body->inUse)
        return;
    if (body->references > 1)
    {
        --body->references;
        return;
    }
    Ragdoll_NewState(body, RAGDOLL_DEAD);
    body->inUse = false;
}

void Ragdoll_Shutdown()
{
    for (Ragdoll &body : ragdollBodies)
    {
        body.references = 0;
        Ragdoll_Release(&body);
    }
}

// jb_mp_s: 0x102B7C60, its end
void Ragdoll_GetRootOrigin(const Ragdoll *body, float *origin)
{
    if (body->state >= RAGDOLL_TUNNEL_TEST)
        memcpy(origin, body->boneOrientations[0].origin, sizeof(body->boneOrientations[0].origin));
}

// jb_mp_s: 0x101CCAE0
void Ragdoll_DoControllers(const Ragdoll *body, DObj_s *obj, const uint32_t *partBits)
{
    if (!body || body->state < RAGDOLL_TUNNEL_TEST || !obj->skel.mat)
        return;
    phys_vec3 offset;
    if (ragdollHooks.getSkelOffset)
        ragdollHooks.getSkelOffset(&offset.x);
    for (int32_t i = 0; i < body->numBones; ++i)
    {
        const uint8_t bone = body->bones[i].animBones[0];
        const uint32_t bit = 0x80000000u >> (bone & 31);
        const int32_t word = bone >> 5;
        if (partBits[word] & bit)
        {
            if (obj->skel.partBits.anim[word] & bit)
                continue;
            obj->skel.partBits.skel[word] |= bit;
            obj->skel.partBits.anim[word] |= bit;
        }
        const RagdollBoneOrientation &from = body->boneOrientations[i];
        DObjAnimMat &mat = obj->skel.mat[bone];
        (phys_vec3(from.origin) - offset).copy_to(mat.trans);
        memcpy(mat.quat, from.orientation, sizeof(mat.quat));
        const float lengthSq = mat.quat[0] * mat.quat[0] + mat.quat[1] * mat.quat[1] + mat.quat[2] * mat.quat[2] + mat.quat[3] * mat.quat[3];
        if (lengthSq == 0.0f)
            mat.quat[3] = 1.0f;
        mat.transWeight = lengthSq == 0.0f ? 2.0f : 2.0f / lengthSq;
    }
}

// ---- gravity ----

// jb_mp_s: 0x101D3D80 and 0x101D3CB0
void Ragdoll_FollowDefaultGravityDir(bool all)
{
    for (Ragdoll &body : ragdollBodies)
    {
        if (!body.inUse || (!all && body.gravityDir != DYNENT_DEFAULT_GRAVITY_DIR))
            continue;
        body.gravityDir = DYNENT_DEFAULT_GRAVITY_DIR;
        for (int32_t i = 0; i < body.numBones; ++i)
        {
            if (body.bones[i].obj)
                Phys_ObjSetGravityDir(body.bones[i].obj, g_defaultGravityDir);
        }
    }
}

// jb_mp_s: 0x101D3C60 and 0x101D3A80
void Ragdoll_FollowDefaultGravityScale(bool all)
{
    for (Ragdoll &body : ragdollBodies)
    {
        if (!body.inUse || (!all && body.gravityScale != 1.0f))
            continue;
        body.gravityScale = 1.0f;
        for (int32_t i = 0; i < body.numBones; ++i)
        {
            if (body.bones[i].obj)
                Phys_ObjSetGravityScale(body.bones[i].obj, g_defaultGravityScale);
        }
    }
}

} // namespace qos
