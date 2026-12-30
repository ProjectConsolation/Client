#include "phys_main.h"

#include <cfloat>

namespace qos
{

PhysDvars physDvars;

// jb_mp_s: 0x101CB730, 0x101C17C0, 0x102EC5E0, 0x10426C50, 0x102EC740 and 0x101D3DC0.
// What the DLL registers but never reads is not here: see docs/PHYSICS.md.
const PhysDvarInfo physDvarInfos[] = {
    {"phys_gravity", PhysDvarInfo::FLOAT, &physDvars.gravity, -FLT_MAX, FLT_MAX, 0, "Physics gravity in units/sec^2."},
    {"phys_bulletUpBias", PhysDvarInfo::FLOAT, &physDvars.bulletUpBias, 0.0f, 2.0f, 0, "Up Bias for the direction of the bullet impact."},
    {"phys_bulletSpinScale", PhysDvarInfo::FLOAT, &physDvars.bulletSpinScale, 0.0099999998f, 100.0f, 0,
     "Scale of the effective offset from the center of mass for the bullet impacts."},
    {"phys_entityCollision", PhysDvarInfo::BOOL, &physDvars.entityCollision, 0.0f, 1.0f, 0, "Enable to turn on entity collision."},
    {"phys_ragdoll_joint_damp_scale", PhysDvarInfo::FLOAT, &physDvars.ragdollJointDampScale, 0.0f, FLT_MAX, 0,
     "Sets the phys joint damp for ragdolls."},
    {"phys_dragLinear", PhysDvarInfo::FLOAT, &physDvars.dragLinear, 0.0f, FLT_MAX, 0, "The amount of linear drag, applied globally"},
    {"phys_dragAngular", PhysDvarInfo::FLOAT, &physDvars.dragAngular, 0.0f, FLT_MAX, 0, "The amount of angular drag, applied globally"},
    {"phys_impact_intensity_limit", PhysDvarInfo::FLOAT, &physDvars.impactIntensityLimit, 0.0f, FLT_MAX, 0,
     "Lower limit for the intensity of the impact sounds that the engine triggers."},
    {"phys_impact_silence_window", PhysDvarInfo::FLOAT, &physDvars.impactSilenceWindow, 0.0f, 10.0f, 0,
     "The length of the silence window. When a body triggers an impact sound it will not trigger new sounds for the duration of this "
     "silence window."},
    {"phys_impact_distance_cutoff", PhysDvarInfo::FLOAT, &physDvars.impactDistanceCutoff, 0.0f, FLT_MAX, 0,
     "Disable effects that are further than distance_cutoff value. Uses the distance /in inches/ to the closes active player."},
    {"phys_impact_fx", PhysDvarInfo::BOOL, &physDvars.impactFx, 0.0f, 1.0f, 0, "Enable/Disable the physics impact effects."},
    {"phys_reeval_frequency", PhysDvarInfo::FLOAT, &physDvars.reevalFrequency, 0.0f, FLT_MAX, 0,
     "Controls how often the engine reevalutes the piority of the physics object. If the object has low priority /its too far or smth/ we "
     "dont play effect."},
    {"phys_impact_max_pfx_per_frame", PhysDvarInfo::INT, &physDvars.impactMaxPfxPerFrame, 0.0f, 200.0f, 0,
     "Maximum number of particle effects spawned on physics object impact. The value is per frame."},

    {"dynEnt_bulletForce", PhysDvarInfo::FLOAT, &physDvars.bulletForce, 0.0f, 1000000.0f, 128, "Force applied from bullet hit"},
    {"dynEnt_explodeForce", PhysDvarInfo::FLOAT, &physDvars.explodeForce, 0.0f, 1000000.0f, 128, "Force applied from explosion hit"},
    {"dynEnt_explodeUpbias", PhysDvarInfo::FLOAT, &physDvars.explodeUpbias, 0.0f, 2.0f, 128,
     "Upward bias applied to force directions from explosion hits"},
    {"dynEnt_explodeSpinScale", PhysDvarInfo::FLOAT, &physDvars.explodeSpinScale, 0.0f, 100.0f, 128,
     "Scale of the random offset from the center of mass for explosion forces."},
    {"dynEnt_explodeMinForce", PhysDvarInfo::FLOAT, &physDvars.explodeMinForce, 0.0f, FLT_MAX, 128,
     "Force below which dynents won't even bother waking up"},
    {"dynEnt_explodeMaxEnts", PhysDvarInfo::INT, &physDvars.explodeMaxEnts, 0.0f, 4096.0f, 128,
     "The maximum number of dynents that can be awakened by one explosion"},
    {"dynEnt_damageRadiusScale", PhysDvarInfo::FLOAT, &physDvars.damageRadiusScale, 0.0f, 1.0f, 384,
     "Scale applied to radius for radius damage"},
    {"dynEntPieces_velocity", PhysDvarInfo::VEC3, physDvars.piecesVelocity, -1000.0f, 1000.0f, 128, "Initial breakable pieces velocity"},
    {"dynEntPieces_angularVelocity", PhysDvarInfo::VEC3, physDvars.piecesAngularVelocity, -180.0f, 180.0f, 128,
     "Initial breakable pieces angular velocity"},
    {"dynEntPieces_impactForce", PhysDvarInfo::FLOAT, &physDvars.piecesImpactForce, 0.0f, 1000000.0f, 128,
     "Force applied when breakable is destroyed"},

    {"ragdoll_enable", PhysDvarInfo::BOOL, &physDvars.ragdollEnable, 0.0f, 1.0f, 0, "Turn on ragdoll death animations"},
    {"ragdoll_max_life", PhysDvarInfo::INT, &physDvars.ragdollMaxLife, 0.0f, 2147483647.0f, 128, "Max lifetime of a ragdoll system in msec"},
    {"ragdoll_explode_force", PhysDvarInfo::FLOAT, &physDvars.ragdollExplodeForce, 0.0f, 60000.0f, 128, "Explosive force applied to ragdolls"},
    {"ragdoll_explode_upbias", PhysDvarInfo::FLOAT, &physDvars.ragdollExplodeUpbias, 0.0f, 2.0f, 128,
     "Upwards bias applied to ragdoll explosion effects"},
    {"ragdoll_bullet_upbias", PhysDvarInfo::FLOAT, &physDvars.ragdollBulletUpbias, 0.0f, 2.0f, 128,
     "Upward bias applied to ragdoll bullet effects"},
    {"ragdoll_hitBoneForceScale", PhysDvarInfo::FLOAT, &physDvars.ragdollHitBoneForceScale, 1.0f, 100.0f, 128,
     "force scale applied to ragdoll hit bone"},
    {"ragdoll_bullet_force_min", PhysDvarInfo::FLOAT, &physDvars.ragdollBulletForceMin, 0.0f, 1000.0f, 128, "force min value"},
    {"ragdoll_bullet_force_max", PhysDvarInfo::FLOAT, &physDvars.ragdollBulletForceMax, 1001.0f, 10000.0f, 128, "force max value"},
    {"ragdoll_bullet_distance_min", PhysDvarInfo::FLOAT, &physDvars.ragdollBulletDistanceMin, 1.0f, 100.0f, 128,
     "ragdoll death distance to attacker min value"},
    {"ragdoll_bullet_distance_max", PhysDvarInfo::FLOAT, &physDvars.ragdollBulletDistanceMax, 101.0f, 10000.0f, 128,
     "ragdoll death distance to attacker max value"},
    {"ragdoll_baselerp_time", PhysDvarInfo::INT, &physDvars.ragdollBaselerpTime, 100.0f, 6000.0f, 128,
     "Default time ragdoll baselerp bones take to reach the base pose"},
    {"ragdoll_jointlerp_time", PhysDvarInfo::INT, &physDvars.ragdollJointlerpTime, 100.0f, 6000.0f, 128,
     "Default time taken to lerp down ragdoll joint friction"},
    {"ragdoll_filter_tau", PhysDvarInfo::FLOAT, &physDvars.ragdollFilterTau, 0.0f, 1.0f, 128,
     "Ragdoll low pass filter constant (values nearer to 1 reduce jitter but cause sponginess)"},
    {"ragdoll_jitter_scale", PhysDvarInfo::FLOAT, &physDvars.ragdollJitterScale, 0.0f, 10.0f, 128,
     "Scale up or down the effect of physics jitter on ragdolls"},
    {"ragdoll_self_collision_scale", PhysDvarInfo::FLOAT, &physDvars.ragdollSelfCollisionScale, 0.1f, 10.0f, 128,
     "Scale the size of the collision capsules used to prevent ragdoll limbs from interpenetrating"},
};
const int32_t physDvarInfoCount = (int32_t)(sizeof(physDvarInfos) / sizeof(physDvarInfos[0]));

} // namespace qos
