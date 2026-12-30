#include "phys_main.h"

#include <cstdlib>

namespace qos
{

PhysHooks physHooks;

constexpr size_t PHYS_MEMORY_SIZE = 32 * 1024 * 1024;
constexpr float FORCE_SCALE = 0.001000000047497451f; // forces are in pounds, masses in 1000 pounds
constexpr float MAX_OBJECT_VEL = 500.0f;

static void *s_memory;
static phys_memory_heap s_heap;
static physics_system s_system;
static phys_free_list<PhysObj> s_objects;
static int32_t s_time;
static bool s_isInitialized;

static void warn(const char *text)
{
    if (physHooks.warning)
        physHooks.warning(text);
}

phys_mat44 phys_angles_to_mat(const float *angles)
{
    constexpr float RADIANS = 0.017453292f;
    const float sp = std::sin(angles[0] * RADIANS), cp = std::cos(angles[0] * RADIANS);
    const float sy = std::sin(angles[1] * RADIANS), cy = std::cos(angles[1] * RADIANS);
    const float sr = std::sin(angles[2] * RADIANS), cr = std::cos(angles[2] * RADIANS);
    phys_mat44 m;
    m.x = {cp * cy, cp * sy, -sp};
    m.y = {sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp};
    m.z = {cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp};
    return m;
}

// ---- start and end ----

// jb_mp_s: 0x101CB720
static void collision_callback()
{
    s_system.collide();
    Phys_PlayImpactEffects();
}

// jb_mp_s: 0x101CB730 and 0x101BE3A0
bool Phys_InitCommon()
{
    if (s_isInitialized)
        Phys_Shutdown();
    s_time = 0;
    s_memory = malloc(PHYS_MEMORY_SIZE);
    if (!s_memory)
        return false;
    s_heap.set_buffer(s_memory, PHYS_MEMORY_SIZE);
    s_objects.init(&s_heap);
    physics_system_config config;
    config.broad_phase.query_environment = Phys_QueryEnvironment;
    if (!s_system.init(&s_heap, config))
    {
        free(s_memory);
        s_memory = nullptr;
        return false;
    }
    s_system.m_max_delta_t = 1.0f;
    s_system.m_max_vel_iters = 8;
    s_system.m_collision_callback = collision_callback;

    broad_phase_memory &bpm = s_system.m_broad_phase;
    bpm.surface_types(SURFACE_TYPE_OBJECT, SURFACE_TYPE_OBJECT) = {0.6f, 0.1f, 0};
    bpm.surface_types(SURFACE_TYPE_OBJECT, SURFACE_TYPE_RAGDOLL) = {0.6f, 0.1f, 0};
    bpm.surface_types(SURFACE_TYPE_RAGDOLL, SURFACE_TYPE_RAGDOLL) = {0.5f, 0.1f, 0};
    for (int type = 0; type < SURFACE_TYPE_OBJECT; ++type)
    {
        bpm.surface_types(type, SURFACE_TYPE_OBJECT) = {0.6f, 0.1f, 1};
        bpm.surface_types(type, SURFACE_TYPE_RAGDOLL) = {0.5f, 0.1f, 1};
        bpm.surface_types(type, SURFACE_TYPE_RAGDOLL_START) = {0.0f, 0.0f, 1};
    }
    s_isInitialized = true;
    return true;
}

void Phys_Shutdown()
{
    if (!s_isInitialized)
        return;
    s_isInitialized = false;
    Phys_ShutdownEntityBodies();
    Phys_ShutdownHulls();
    // The lists and tables point into the memory.
    s_objects.init(nullptr);
    g_physics_system = nullptr;
    g_broad_phase = nullptr;
    free(s_memory);
    s_memory = nullptr;
}

bool Phys_IsInitialized() { return s_isInitialized; }
int32_t Phys_GetTime() { return s_time; }

// ---- objects ----

// jb_mp_s: 0x101C91D0
static bool create_object_bpb(PhysObj *obj)
{
    broad_phase_memory &bpm = s_system.m_broad_phase;
    const auto createBpi = [&bpm, obj](const gjk_base_t *geom) {
        broad_phase_info *bpi = bpm.create_bpi();
        if (bpi)
        {
            bpi->set(obj->rb, &obj->rb->m_mat, &obj->cg_to_world, &obj->cg_to_rb, geom, SURFACE_TYPE_OBJECT);
            bpi->m_flags |= broad_phase_base::BPI_FLAG_CALC_CG_TO_WORLD;
        }
        return bpi;
    };
    const gjk_base_t *first = obj->geom->m_type == GJK_GEOM_LIST ? static_cast<const gjk_geom_list_t *>(obj->geom)->m_first_geom : obj->geom;
    if (obj->geom->m_type == GJK_GEOM_LIST && !(first && !first->m_next_geom))
    {
        broad_phase_group *bpg = bpm.create_bpg();
        if (!bpg)
            return false;
        obj->bpb = bpg;
        for (const gjk_base_t *geom = first; geom; geom = geom->m_next_geom)
        {
            broad_phase_info *bpi = createBpi(geom);
            if (!bpi)
                return false;
            bpm.group_add(bpg, bpi);
        }
    }
    else
    {
        obj->bpb = createBpi(first); // a list of one is no group either
        if (!obj->bpb)
            return false;
    }
    return bpm.m_sap.add(obj->bpb);
}

// jb_mp_s: 0x101CAA30, 0x101CB050 and 0x101CB1B0
PhysObj *Phys_ObjCreate(PhysWorld world, const float *position, const float *quat, gjk_base_t *geom, const PhysPreset *preset, int32_t id)
{
    if (!geom)
        return nullptr;
    if (id != -1)
    {
        for (PhysObj *obj = s_objects.m_first; obj; obj = obj->m_next_T_internal)
        {
            if (obj->id == id)
            {
                ++obj->refCount;
                phys_geom_destroy(geom); // SUQOS: DEVIATION - the DLL loses it
                return obj;
            }
        }
    }
    rigid_body *rb = s_system.m_rigid_bodies.add();
    if (!rb)
    {
        warn("Maximum number of physics bodies exceeded\n");
        phys_geom_destroy(geom); // SUQOS: DEVIATION - the DLL loses it, here and below
        return nullptr;
    }
    PhysObj *obj = s_objects.add();
    if (!obj)
    {
        s_system.destroy_rigid_body(rb);
        phys_geom_destroy(geom);
        warn("Maximum number of Phys User Data exceeded\n");
        return nullptr;
    }

    geom->comp_aabb_loc();
    const phys_vec3 center = (geom->m_aabb_mx_loc + geom->m_aabb_mn_loc) * 0.5f;
    obj->geom = geom;
    obj->cg_to_rb.w = -center;
    phys_mat44 rbToObject;
    rbToObject.w = center;
    const phys_mat44 pose = phys_pose_to_mat(position, quat);

    // jb_mp_s: 0x101C5530. A solid box of the size of the shape.
    const phys_vec3 size = geom->m_aabb_mx_loc - geom->m_aabb_mn_loc;
    const float volume = size.x * 0.0833333358f * size.y * size.z;
    const float xx = size.x * size.x * volume;
    const float yy = size.y * size.y * volume;
    const float zz = size.z * size.z * volume;
    const float density = preset->mass / (size.x * size.y * size.z);
    const phys_vec3 inertia((yy + zz) * density, (xx + zz) * density, (xx + yy) * density);
    rb->set(inertia, preset->mass, phys_full_multiply_mat(pose, rbToObject), {}, {}, world == PHYS_WORLD_RAGDOLL ? 1 : 2);
    rb->m_gravity_acc_vec = {0.0f, 0.0f, physDvars.gravity};
    rb->m_max_avel = 16.0f;
    rb->m_userdata = obj;

    obj->rb = rb;
    obj->id = id;
    obj->refCount = 1;
    obj->lastPose = pose;
    obj->timeSinceImpact = physDvars.impactSilenceWindow + 0.009999999776482582f;
    obj->timeSinceReeval = physDvars.reevalFrequency + 0.009999999776482582f;
    obj->cg_to_world = phys_full_multiply_mat(rb->m_mat, obj->cg_to_rb);
    if (!create_object_bpb(obj))
    {
        Phys_ObjDestroy(obj);
        warn("Maximum number of physics bodies exceeded\n");
        return nullptr;
    }
    return obj;
}

// jb_mp_s: 0x101C4850
static void release_geom(gjk_base_t *geom)
{
    const auto releaseHull = [](const gjk_base_t *g) {
        if (g->m_type == GJK_POLYGON_SOUP)
            Phys_ReleaseHull(static_cast<const gjk_hull_t *>(g)->m_hull);
    };
    releaseHull(geom);
    if (geom->m_type == GJK_GEOM_LIST)
    {
        for (const gjk_base_t *child = static_cast<const gjk_geom_list_t *>(geom)->m_first_geom; child; child = child->m_next_geom)
            releaseHull(child);
    }
    phys_geom_destroy(geom);
}

// jb_mp_s: 0x101C9A60
void Phys_ObjDestroy(PhysObj *obj)
{
    if (!obj || --obj->refCount > 0)
        return;
    s_system.m_broad_phase.destroy(obj->bpb);
    s_system.destroy_rigid_body(obj->rb);
    release_geom(obj->geom);
    s_objects.remove(obj);
}

static phys_mat44 object_pose(const PhysObj *obj) { return phys_full_multiply_mat(obj->rb->m_mat, obj->cg_to_rb); }

// The DLL can mix this with the pose before the last frame, but always asks for all of the new one.
// jb_mp_s: 0x101C96B0 and 0x101C95E0
void Phys_ObjGetPose(const PhysObj *obj, float *position, float *quat)
{
    const phys_mat44 pose = object_pose(obj);
    pose.w.copy_to(position);
    phys_mat_to_quat(pose, quat);
}

// jb_mp_s: 0x101C8B50
void Phys_ObjSetPose(PhysObj *obj, const float *position, const float *quat)
{
    phys_mat44 mat = phys_quat_to_mat(quat);
    mat.w = phys_vec3(position) - phys_multiply(mat, obj->cg_to_rb.w);
    obj->lastPose = mat;
    obj->rb->m_mat = mat;
    obj->rb->m_last_position = mat.w;
}

void Phys_ObjSetVelocity(PhysObj *obj, const float *velocity) { obj->rb->set_t_vel(phys_vec3(velocity)); }

// jb_mp_s: 0x101C8B00
void Phys_ObjSetAngularVelocity(PhysObj *obj, const float *velocity) { obj->rb->set_a_vel({velocity[2], velocity[0], velocity[1]}); }

void Phys_ObjAddConstraint(PhysObj *obj)
{
    ++obj->constraintCount;
    obj->rb->m_stable_min_contact_count = 0;
}

// jb_mp_s: 0x101C19E0
void Phys_ObjRemoveConstraint(PhysObj *obj)
{
    if (--obj->constraintCount == 0)
        obj->rb->m_stable_min_contact_count = 2;
}

bool Phys_ObjIsAsleep(const PhysObj *obj) { return (obj->rb->m_flags & rigid_body::FLAG_GROUP_STABLE) != 0; }

// ---- forces ----

// jb_mp_s: 0x101C8950
void Phys_ObjAddForce(PhysObj *obj, const float *position, const float *force)
{
    obj->rb->add_force(phys_vec3(position), phys_vec3(force) * FORCE_SCALE, 1.0f);
}

// jb_mp_s: 0x101C9040
void Phys_AdjustForBulletImpact(float *hitPos, float *hitDir, const float *centerOfMass)
{
    phys_vec3 dir(hitDir);
    dir.z += physDvars.bulletUpBias;
    const float length = phys_abs(dir);
    if (length > 0.0f)
        dir *= 1.0f / length;
    dir.copy_to(hitDir);
    const phys_vec3 pos(hitPos);
    (pos + (pos - phys_vec3(centerOfMass)) * physDvars.bulletSpinScale).copy_to(hitPos);
}

// jb_mp_s: 0x101C9390
void Phys_ObjBulletImpact(PhysObj *obj, const float *position, const float *direction, float force, float scale)
{
    float hitPos[3] = {position[0], position[1], position[2]};
    float hitDir[3] = {direction[0], direction[1], direction[2]};
    const phys_vec3 center = obj->rb->m_mat.w;
    Phys_AdjustForBulletImpact(hitPos, hitDir, &center.x);
    const phys_vec3 impulse = phys_vec3(hitDir) * (force * scale);
    Phys_ObjAddForce(obj, hitPos, &impulse.x);
}

// jb_mp_s: 0x101C1B80
void Phys_ObjSetGravityScale(PhysObj *obj, float scale) { obj->rb->m_gravity_acc_vec = {0.0f, 0.0f, physDvars.gravity * scale}; }

// As strong as before.
// jb_mp_s: 0x101C1C10
void Phys_ObjSetGravityDir(PhysObj *obj, const float *direction)
{
    const phys_vec3 dir(direction);
    const float length = phys_abs(dir);
    if (length > 0.0f)
        obj->rb->m_gravity_acc_vec = dir * (phys_abs(obj->rb->m_gravity_acc_vec) / length);
}

// ---- presets ----

// jb_mp_s: 0x10264610
static float surface_density(int32_t surfaceType)
{
    switch (surfaceType)
    {
    case 16:
        return 0.3f;
    case 21:
        return 0.5f;
    case 24:
        return 0.25f;
    case 25:
        return 0.6f;
    case 26:
        return 0.2f;
    case 27:
        return 0.15f;
    default:
        return 1.0f;
    }
}

static float preset_mass(int32_t surfaceType, const float *size)
{
    // The sum of the sides, not their product.
    const float mass = surface_density(surfaceType) * (size[0] + size[1] + size[2]);
    return (mass < 1.0f ? 1.0f : mass > 1000.0f ? 1000.0f : mass) * FORCE_SCALE;
}

static bool surface_floats(int32_t surfaceType) { return surfaceType == 21 || (surfaceType > 23 && surfaceType <= 27); }

// jb_mp_s: 0x101C8390
void Phys_FixPreset(PhysPreset *preset, int32_t surfaceType, const float *size)
{
    if (preset->bounce < 0.0f)
        preset->bounce = 0.25f;
    if (preset->canFloat < 0)
        preset->canFloat = surface_floats(surfaceType);
    if (preset->friction < 0.0f)
        preset->friction = 1.0f;
    if (preset->mass < 0.0f)
        preset->mass = preset_mass(surfaceType, size);
}

// jb_mp_s: 0x101C8480
void Phys_MakeDefaultPreset(PhysPreset *preset, int32_t surfaceType, const float *size)
{
    preset->type = 0;
    preset->mass = preset_mass(surfaceType, size);
    preset->bounce = 0.25f;
    preset->friction = 1.0f;
    preset->bulletForceScale = 1.0f;
    preset->explosiveForceScale = 1.0f;
    preset->canFloat = surface_floats(surfaceType);
}

// ---- the frame ----

// Whether a player is near enough to see and hear its impacts.
// jb_mp_s: 0x101C0D70
static void update_effect_priority(PhysObj *obj)
{
    if (obj->timeSinceReeval <= physDvars.reevalFrequency)
        return;
    obj->timeSinceReeval = 0.0f;
    obj->flags &= ~(uint32_t)PhysObj::FLAG_EFFECTS;
    for (int32_t client = 0; client < 4 && physHooks.getViewOrigin; ++client)
    {
        float view[3];
        if (!physHooks.getViewOrigin(client, view))
            continue;
        if (physDvars.impactDistanceCutoff * physDvars.impactDistanceCutoff > phys_abs_squared(phys_vec3(view) - obj->rb->m_mat.w))
        {
            obj->flags |= PhysObj::FLAG_EFFECTS;
            return;
        }
    }
}

// jb_mp_s: 0x10116890 and 0x101CB440. Buoyancy is never reached in multiplayer.
static void update_objects(float deltaT)
{
    for (PhysObj *obj = s_objects.m_first; obj; obj = obj->m_next_T_internal)
    {
        obj->lastPose = object_pose(obj);
        rigid_body *rb = obj->rb;
        if (obj->flags & PhysObj::FLAG_NO_DRAG)
        {
            rb->m_t_drag_coef = 0.0f;
            rb->m_a_drag_coef = 0.0f;
        }
        else
        {
            const float scale = rb->m_stable_energy_time <= 0.5f ? 1.0f : 10.0f;
            rb->m_t_drag_coef = physDvars.dragLinear * scale;
            rb->m_a_drag_coef = physDvars.dragAngular * scale;
        }
        obj->timeSinceImpact += deltaT;
        obj->timeSinceReeval += deltaT;
        update_effect_priority(obj);
    }
}

// The speeds, and what the impulses will add.
// jb_mp_s: 0x101C8600
static void clamp_velocities()
{
    for (rigid_body *rb = s_system.m_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
    {
        const float speedSq = phys_abs_squared(rb->m_t_vel);
        if (speedSq > MAX_OBJECT_VEL * MAX_OBJECT_VEL)
            rb->set_t_vel(rb->m_t_vel * (MAX_OBJECT_VEL / std::sqrt(speedSq)));
        const float added = phys_abs(rb->m_force_sum) * rb->m_inv_mass;
        if (added > MAX_OBJECT_VEL)
        {
            rb->m_force_sum *= MAX_OBJECT_VEL / added;
            rb->cap_force_sum();
        }
    }
}

// jb_mp_s: 0x101CB650
void Phys_RunToTime(int32_t time)
{
    if (!s_isInitialized)
        return;
    int32_t msec = time - s_time;
    if (msec >= 100)
        msec = 100;
    else if (msec <= 1)
        msec = 1;
    const float deltaT = (float)msec * 0.001000000047497451f;
    update_objects(deltaT);
    if (physHooks.prologUpdate)
        physHooks.prologUpdate(msec);
    Phys_UpdateEntityBodies();
    clamp_velocities();
    s_system.frame_advance(deltaT); // jb_mp_s: 0x101C9B70
    s_time = time;
    if (physHooks.epilogUpdate)
        physHooks.epilogUpdate(msec);
}

} // namespace qos
