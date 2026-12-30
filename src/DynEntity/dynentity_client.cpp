#include "dynentity.h"
#include "physics/ragdoll.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace qos
{

constexpr int32_t MAX_FOUND_DYNENTS = 4096;
constexpr int32_t CLIENT_HIT_CONTENTS = 0x802013;

float g_defaultGravityDir[3] = {0.0f, 0.0f, -1.0f};
float g_defaultGravityScale = 1.0f;

static uint16_t s_freeIds[MAX_CREATED_DYNENTS];
static int32_t s_freeIdCount;
static int32_t s_modelCapacity; // of the arrays of the map
static std::string s_capacityMap; // the name of the map that s_modelCapacity is of

static bool is_first_client(int32_t localClientNum) { return !dynEntHooks.firstActiveClient || dynEntHooks.firstActiveClient() == localClientNum; }
static int32_t client_time() { return dynEntHooks.clientTime ? dynEntHooks.clientTime() : Phys_GetTime(); }
static void warn(const char *text)
{
    if (dynEntHooks.warning)
        dynEntHooks.warning(text);
}

// The same numbers each time, as the DLL's own generator gives.
// jb_mp_s: 0x10266CB0
static float random_range(float min, float max)
{
    static uint32_t s_seed = 0x89ABCDEF; // 0x105587D4, which the DLL shares with all other code
    s_seed = 214013u * s_seed + 2531011u;
    return min + (max - min) * (float)(s_seed >> 17) * 0.000030517578125f;
}

// ---- gravity ----

// jb_mp_s: 0x102E6510
uint32_t DynEnt_PackGravityDir(const float *dir)
{
    const float length = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
    const float scale = length <= 0.0f ? 1.0f : 1.0f / length;
    const auto pack = [scale](float v, int32_t half) { return (uint32_t)std::clamp(half - (int32_t)((double)(v * scale) * -half), 0, 2 * half); };
    return pack(dir[2], 511) | (pack(dir[1], 1023) << 10) | (pack(dir[0], 1023) << 21);
}

// jb_mp_s: 0x102E5870
void DynEnt_UnpackGravityDir(uint32_t packed, float *dir)
{
    dir[0] = (float)((int32_t)((packed >> 21) & 0x7FF) - 1023) * 0.0009775171056389809f;
    dir[1] = (float)((int32_t)((packed >> 10) & 0x7FF) - 1023) * 0.0009775171056389809f;
    dir[2] = (float)((int32_t)(packed & 0x3FF) - 511) * 0.001956947147846222f;
}

// ---- where they are ----

static GfxPlacement *client_pose(uint32_t id, DynEntityDrawType drawType) { return &DynEnt_GetClientEntity(id, drawType)->pose; }

// jb_mp_s: 0x102E7FC0 and 0x102E7ED0
static void link_client_entity(uint32_t id, DynEntityDrawType drawType)
{
    const DynEntityDef *def = DynEnt_GetEntityDef(id, drawType);
    const GfxPlacement *pose = client_pose(id, drawType);
    float mins[3];
    float maxs[3];
    Phys_GetDynEntBounds(def, mins, maxs);
    // The turned box.
    const phys_mat44 m = phys_pose_to_mat(pose->origin, pose->quat);
    const phys_vec3 *rows = &m.x;
    phys_vec3 absMins = m.w;
    phys_vec3 absMaxs = m.w;
    for (int32_t i = 0; i < 3; ++i)
    {
        for (int32_t k = 0; k < 3; ++k)
        {
            const float a = rows[i][k] * mins[i];
            const float b = rows[i][k] * maxs[i];
            absMins[k] += a < b ? a : b;
            absMaxs[k] += a < b ? b : a;
        }
    }
    DynEnt_LinkEntity(drawType == DYNENT_DRAW_BRUSH ? DYNENT_COLL_CLIENT_BRUSH : DYNENT_COLL_CLIENT_MODEL, id, &absMins.x, &absMaxs.x);
    if (dynEntHooks.linkToRenderer)
        dynEntHooks.linkToRenderer(id, drawType, pose, &absMins.x, &absMaxs.x);
}

// jb_mp_s: 0x102E73A0
static void unlink_client_entity(uint32_t id, DynEntityDrawType drawType)
{
    DynEnt_UnlinkEntity(drawType == DYNENT_DRAW_BRUSH ? DYNENT_COLL_CLIENT_BRUSH : DYNENT_COLL_CLIENT_MODEL, id);
    if (dynEntHooks.unlinkFromRenderer)
        dynEntHooks.unlinkFromRenderer(id, drawType);
}

// ---- physics ----

// jb_mp_s: 0x102E9BD0
PhysObj *DynEntCl_CreatePhysObj(const DynEntityDef *def, DynEntityClient *client, bool startTimer)
{
    if (client->flags & DYNENT_CL_NO_PHYSICS)
        return nullptr;
    const PhysPreset *preset = def->physPreset;
    if (!preset)
        return nullptr; // SUQOS: DEVIATION - the DLL reads from null
    PhysPreset fixedPreset;
    // A preset with this name leaves values open.
    if (preset->name && (uint8_t)preset->name[0] == 0x95)
    {
        fixedPreset = *preset;
        // jb_mp_s: 0x102E7420
        float mins[3];
        float maxs[3];
        Phys_GetDynEntBounds(def, mins, maxs);
        const float size[3] = {maxs[0] - mins[0], maxs[1] - mins[1], maxs[2] - mins[2]};
        Phys_FixPreset(&fixedPreset, Phys_GetDynEntSurfaceType(def), size);
        preset = &fixedPreset;
    }
    PhysObj *obj = Phys_ObjCreate(PHYS_WORLD_DYNENT, client->pose.origin, client->pose.quat, Phys_CreateDynEntGeom(def, false), preset, -1);
    if (!obj)
    {
        warn("DynEntCl_CreatePhysObj: Unable to create physics object.\n");
        return nullptr;
    }
    DynEnt_SetupConstraints(def, obj);
    client->flags |= DYNENT_CL_PHYSICS;
    client->physicsStartTime = startTimer ? client_time() : 0;
    float dir[3];
    if (client->gravityDir == DYNENT_DEFAULT_GRAVITY_DIR)
        memcpy(dir, g_defaultGravityDir, sizeof(dir));
    else
        DynEnt_UnpackGravityDir(client->gravityDir, dir);
    Phys_ObjSetGravityDir(obj, dir);
    float gravityScale = client->gravityScale != 1.0f ? client->gravityScale : g_defaultGravityScale;
    if (Phys_GetDynEntSurfaceType(def) == SURFACE_TYPE_FOLIAGE)
        gravityScale *= 0.5f;
    Phys_ObjSetGravityScale(obj, gravityScale); // straight down again; as the DLL
    return obj;
}

// jb_mp_s: 0x102E7D50
void DynEntCl_DestroyPhysObj(const DynEntityDef *def, DynEntityClient *client)
{
    if (client->physObj)
        Phys_ObjDestroy((PhysObj *)client->physObj);
    client->physObj = nullptr;
    DynEnt_ForgetConstraintObjects(def);
}

// The object, made or with its time for removal starting again. startTimer: false for a new one that is never removed.
static PhysObj *wake_up(const DynEntityDef *def, DynEntityClient *client, bool startTimer)
{
    if (!client->physObj)
        client->physObj = DynEntCl_CreatePhysObj(def, client, startTimer);
    else if (client_time() - client->physicsStartTime < def->removeDelay)
        client->physicsStartTime = client_time();
    return (PhysObj *)client->physObj;
}

// ---- start and end ----

static void reset_free_ids()
{
    const int32_t first = cm->dynEntCount[DYNENT_DRAW_MODEL];
    s_freeIdCount = std::clamp(s_modelCapacity - first, 0, MAX_CREATED_DYNENTS);
    for (int32_t i = 0; i < s_freeIdCount; ++i)
        s_freeIds[i] = (uint16_t)(first + i);
}

// jb_mp_s: 0x102E72C0
static uint16_t alloc_id()
{
    if (!s_freeIdCount)
        return DYNENT_NONE;
    int32_t lowest = 0;
    for (int32_t i = 1; i < s_freeIdCount; ++i)
    {
        if (s_freeIds[i] < s_freeIds[lowest])
            lowest = i;
    }
    const uint16_t id = s_freeIds[lowest];
    s_freeIds[lowest] = s_freeIds[--s_freeIdCount];
    if (id == cm->dynEntCount[DYNENT_DRAW_MODEL])
        ++cm->dynEntCount[DYNENT_DRAW_MODEL];
    return id;
}

// Models that appeared during the last game.
static void remove_created_entities()
{
    for (uint32_t id = cm->originalDynEntCount; id < cm->dynEntCount[DYNENT_DRAW_MODEL]; ++id)
    {
        DynEntCl_DestroyPhysObj(DynEnt_GetEntityDef(id, DYNENT_DRAW_MODEL), DynEnt_GetClientEntity(id, DYNENT_DRAW_MODEL));
        unlink_client_entity(id, DYNENT_DRAW_MODEL);
    }
    cm->dynEntCount[DYNENT_DRAW_MODEL] = cm->originalDynEntCount;
}

// jb_mp_s: 0x102E97D0
static void check_duplicates()
{
    std::vector<const DynEntityDef *> defs;
    for (int32_t drawType = 0; drawType < DYNENT_DRAW_COUNT; ++drawType)
    {
        for (uint32_t id = 0; id < cm->dynEntCount[drawType]; ++id)
            defs.push_back(DynEnt_GetEntityDef(id, (DynEntityDrawType)drawType));
    }
    for (size_t i = 0; i < defs.size(); ++i)
    {
        for (size_t k = i + 1; k < defs.size(); ++k)
        {
            const float *a = defs[i]->pose.origin;
            const float *b = defs[k]->pose.origin;
            bool same = true;
            for (int32_t axis = 0; axis < 3; ++axis)
                same = same && (a[axis] - b[axis]) * (a[axis] - b[axis]) <= 0.00002499999936844688f;
            if (!same)
                continue;
            const auto modelName = [](const DynEntityDef *def) { return def->xModel ? def->xModel->name : "brushmodel"; };
            const auto presetName = [](const DynEntityDef *def) { return def->physPreset ? def->physPreset->name : ""; };
            char text[512];
            snprintf(text, sizeof(text), "ERROR: Duplicate dynents at %g %g %g, %s with preset %s and %s with preset %s\n\n", b[0], b[1], b[2],
                     modelName(defs[i]), presetName(defs[i]), modelName(defs[k]), presetName(defs[k]));
            warn(text);
        }
    }
}

// jb_mp_s: 0x102EC2C0
void DynEntCl_InitEntities(int32_t localClientNum)
{
    if (!is_first_client(localClientNum) || !cm)
        return;
    // A map that is loaded again has the full count again, and another map can be at the same address.
    if (s_capacityMap != cm->name)
    {
        s_capacityMap = cm->name;
        s_modelCapacity = cm->dynEntCount[DYNENT_DRAW_MODEL];
    }
    g_defaultGravityDir[0] = 0.0f;
    g_defaultGravityDir[1] = 0.0f;
    g_defaultGravityDir[2] = -1.0f;

    // SUQOS: DEVIATION - the DLL destroys the objects after their memory was made new.
    for (int32_t drawType = 0; drawType < DYNENT_DRAW_COUNT; ++drawType)
    {
        for (uint32_t id = 0; id < cm->dynEntCount[drawType]; ++id)
        {
            DynEntityClient *client = DynEnt_GetClientEntity(id, (DynEntityDrawType)drawType);
            if (!Phys_IsInitialized())
                client->physObj = nullptr;
            DynEntCl_DestroyPhysObj(DynEnt_GetEntityDef(id, (DynEntityDrawType)drawType), client);
        }
    }
    Ragdoll_Shutdown();
    if (!Phys_InitCommon())
    {
        warn("DynEntCl_InitEntities: no memory for physics.\n");
        return;
    }
    Phys_InitImpactAliases();
    DynEntPieces_Reset();
    remove_created_entities();
    check_duplicates();

    for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
    {
        const DynEntityDrawType drawType = (DynEntityDrawType)type;
        const DynEntityCollType collType = drawType == DYNENT_DRAW_BRUSH ? DYNENT_COLL_CLIENT_BRUSH : DYNENT_COLL_CLIENT_MODEL;
        DynEnt_ClearCollWorld(collType);
        for (uint32_t id = 0; id < cm->dynEntCount[drawType]; ++id)
        {
            DynEntityDef *def = DynEnt_GetEntityDef(id, drawType);
            DynEntityClient *client = DynEnt_GetClientEntity(id, drawType);
            DynEntityColl *coll = DynEnt_GetEntityColl(collType, id);
            client->pose = def->pose;
            client->health = def->health;
            client->physicsStartTime = 0;
            client->gravityDir = DynEnt_PackGravityDir(g_defaultGravityDir);
            client->gravityScale = 1.0f;
            client->flags = DYNENT_CL_VISIBLE;
            if (DynEnt_GetEntityProps(def->type)->active)
                client->flags |= DYNENT_CL_ACTIVE;
            coll->sector = 0;
            coll->nextEntInSector = 0;
            link_client_entity(id, drawType);
            for (uint8_t &index : def->constraints)
            {
                if (index >= cm->constraintCount)
                    index = DYNENT_NO_CONSTRAINT;
            }
        }
    }
    DynEnt_ResetCreatedConstraints();
    // SUQOS: DEVIATION - the DLL does this in the loop above, where a constraint can wake up an entity that is not set up yet.
    for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
    {
        for (uint32_t id = 0; id < cm->dynEntCount[type]; ++id)
        {
            const DynEntityDef *def = DynEnt_GetEntityDef(id, (DynEntityDrawType)type);
            DynEntityClient *client = DynEnt_GetClientEntity(id, (DynEntityDrawType)type);
            if ((def->flags & DYNENT_DEF_START_PHYSICS) && !client->physObj)
                client->physObj = DynEntCl_CreatePhysObj(def, client, false);
        }
    }
    reset_free_ids();
}

// jb_mp_s: 0x102E8890
void DynEntCl_Shutdown(int32_t localClientNum)
{
    if (!cm || !is_first_client(localClientNum))
        return;
    remove_created_entities();
    for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
    {
        const DynEntityDrawType drawType = (DynEntityDrawType)type;
        for (uint32_t id = 0; id < cm->dynEntCount[drawType]; ++id)
        {
            DynEntityClient *client = DynEnt_GetClientEntity(id, drawType);
            if (client->physObj)
                DynEntCl_DestroyPhysObj(DynEnt_GetEntityDef(id, drawType), client);
            if (client->flags & DYNENT_CL_LINKED)
                unlink_client_entity(id, drawType);
        }
        DynEnt_ClearCollWorld(drawType == DYNENT_DRAW_BRUSH ? DYNENT_COLL_CLIENT_BRUSH : DYNENT_COLL_CLIENT_MODEL);
    }
    reset_free_ids();
}

// ---- each frame ----

static void splash(int32_t localClientNum, DynEntityClient *client, const float *newOrigin)
{
    constexpr uint32_t CONTENTS_WATER = 32;
    if ((client->flags & DYNENT_CL_SPLASHED) || !dynEntHooks.traceLine)
        return;
    trace_t trace{};
    trace.fraction = 1.0f;
    dynEntHooks.traceLine(&trace, client->pose.origin, newOrigin, CONTENTS_WATER);
    if (trace.startsolid || trace.fraction >= 1.0f)
        return;
    client->flags |= DYNENT_CL_SPLASHED;
    const phys_vec3 from(client->pose.origin);
    const phys_vec3 p = from + (phys_vec3(newOrigin) - from) * trace.fraction;
    if (dynEntHooks.playSplash)
        dynEntHooks.playSplash(localClientNum, &p.x, trace.normal, Phys_GetImpactAlias(17, SURFACE_TYPE_WATER));
}

static void update_entity(int32_t localClientNum, uint32_t id, DynEntityDrawType drawType, int32_t time)
{
    constexpr float MIN_MOVE_SQ = 0.00009999999747378752f;
    DynEntityDef *def = DynEnt_GetEntityDef(id, drawType);
    DynEntityClient *client = DynEnt_GetClientEntity(id, drawType);
    if (client->flags & DYNENT_CL_RELINK)
    {
        if (client->flags & DYNENT_CL_VISIBLE)
            link_client_entity(id, drawType);
        else
            unlink_client_entity(id, drawType);
        client->flags &= ~DYNENT_CL_RELINK;
    }
    PhysObj *obj = (PhysObj *)client->physObj;
    if ((client->flags & DYNENT_CL_PHYSICS) && obj)
    {
        if (Phys_ObjIsAsleep(obj) && !(client->flags & DYNENT_CL_LINKED_TO_ENTITY))
        {
            DynEntCl_DestroyPhysObj(def, client); // it stays where it is
            return;
        }
        float origin[3];
        Phys_ObjGetPose(obj, origin, client->pose.quat);
        DynEnt_UpdateConstraints(def, client);
        bool moved = false;
        for (int32_t i = 0; i < 3; ++i)
            moved = moved || (origin[i] - client->pose.origin[i]) * (origin[i] - client->pose.origin[i]) > MIN_MOVE_SQ;
        if (moved)
        {
            splash(localClientNum, client, origin);
            memcpy(client->pose.origin, origin, sizeof(origin));
            link_client_entity(id, drawType);
        }
    }
    if ((def->flags & DYNENT_DEF_REMOVE) && client->physicsStartTime > 0 && time - client->physicsStartTime >= def->removeDelay &&
        time - client->physicsStartTime - def->removeDelay >= def->removeTime)
    {
        if ((client->flags & DYNENT_CL_PHYSICS) && client->physObj)
            DynEntCl_DestroyPhysObj(def, client);
        client->flags &= ~(DYNENT_CL_ACTIVE | DYNENT_CL_VISIBLE);
        unlink_client_entity(id, drawType);
    }
}

// jb_mp_s: 0x102EC280 and 0x102EB980
void DynEntCl_ProcessEntities(int32_t localClientNum)
{
    if (!cm || !is_first_client(localClientNum))
        return;
    const int32_t time = client_time();
    Phys_RunToTime(time);
    for (int32_t drawType = 0; drawType < DYNENT_DRAW_COUNT; ++drawType)
    {
        const uint32_t count = cm->dynEntCount[drawType];
        for (uint32_t id = 0; id < count; ++id)
            update_entity(localClientNum, id, (DynEntityDrawType)drawType, time);
    }
}

// jb_mp_s: 0x1011E200
static void activate_entity(void *userdata)
{
    const DynEntityDef *def = (const DynEntityDef *)userdata;
    const DynEntityDrawType drawType = def->xModel ? DYNENT_DRAW_MODEL : DYNENT_DRAW_BRUSH;
    DynEntityClient *client = DynEnt_GetClientEntity(DynEnt_GetId(def, drawType), drawType);
    if (!client->physObj)
        client->physObj = DynEntCl_CreatePhysObj(def, client, false);
}

// jb_mp_s: the end of 0x101BD040
void DynEntCl_AddToEnvironment(const phys_vec3 &mins, const phys_vec3 &maxs, broad_phase_environment &env)
{
    static uint16_t s_list[MAX_FOUND_DYNENTS];
    for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
    {
        const DynEntityDrawType drawType = (DynEntityDrawType)type;
        const int32_t count = DynEntCl_AreaEntities(drawType, &mins.x, &maxs.x, -1, s_list, MAX_FOUND_DYNENTS);
        for (int32_t i = 0; i < count; ++i)
        {
            DynEntityDef *def = DynEnt_GetEntityDef(s_list[i], drawType);
            const DynEntityClient *client = DynEnt_GetClientEntity(s_list[i], drawType);
            if (!(def->flags & DYNENT_DEF_COLLIDE) || client->physObj)
                continue;
            const int32_t geomCount = def->physicsBrushModel ? Phys_CountBrushModelGeoms(def->physicsBrushModel, true)
                                      : def->xModel          ? Phys_CountModelGeoms(def->xModel)
                                                             : 1;
            Phys_AddStaticObject(env, def, phys_pose_to_mat(client->pose.origin, client->pose.quat), geomCount,
                                 [](const void *context) { return Phys_CreateDynEntGeom((const DynEntityDef *)context, true); }, def,
                                 activate_entity, def);
        }
    }
}

// ---- new entities ----

// jb_mp_s: 0x102E9ED0
uint16_t DynEntCl_CreateEntity(XModel *model, const float *origin, const float *quat, const float *hitPos, const float *hitDir, bool explosion)
{
    const uint16_t id = alloc_id();
    if (id == DYNENT_NONE)
        return DYNENT_NONE;
    DynEntityDef *def = DynEnt_GetEntityDef(id, DYNENT_DRAW_MODEL);
    *def = DynEntityDef{};
    def->type = DYNENT_TYPE_CLUTTER;
    memcpy(def->pose.origin, origin, sizeof(def->pose.origin));
    memcpy(def->pose.quat, quat, sizeof(def->pose.quat));
    def->xModel = model;
    def->physPreset = model->physPreset;
    def->flags = DYNENT_DEF_COLLIDE;
    memset(def->constraints, DYNENT_NO_CONSTRAINT, sizeof(def->constraints));
    if (model->physGeoms)
        memcpy(def->centerOfMass, model->physGeoms->centerOfMass, sizeof(def->centerOfMass));

    DynEntityClient *client = DynEnt_GetClientEntity(id, DYNENT_DRAW_MODEL);
    DynEntityColl *coll = DynEnt_GetEntityColl(DYNENT_COLL_CLIENT_MODEL, id);
    if (client->physObj)
        DynEntCl_DestroyPhysObj(def, client);
    client->pose = def->pose;
    client->health = def->health;
    client->physicsStartTime = 0;
    client->gravityDir = DynEnt_PackGravityDir(g_defaultGravityDir);
    client->gravityScale = 1.0f;
    client->flags = DYNENT_CL_VISIBLE | DYNENT_CL_ACTIVE;
    coll->sector = 0;
    coll->nextEntInSector = 0;
    link_client_entity(id, DYNENT_DRAW_MODEL);
    client->physObj = DynEntCl_CreatePhysObj(def, client, false);
    if (client->physObj)
        Phys_ObjBulletImpact((PhysObj *)client->physObj, hitPos, hitDir, explosion ? physDvars.explodeForce : physDvars.bulletForce,
                             def->physPreset->bulletForceScale);
    return id;
}

// ---- damage ----

static void play_destroy_effects(const DynEntityDef *def, const DynEntityClient *client, const float *hitPos, const float *hitDir)
{
    if (!def->destroyFx && !def->destroyPieces)
        return;
    const phys_mat44 m = phys_quat_to_mat(client->pose.quat);
    float axis[3][3];
    m.x.copy_to(axis[0]);
    m.y.copy_to(axis[1]);
    m.z.copy_to(axis[2]);
    if (def->destroyFx && dynEntHooks.playEffect)
        dynEntHooks.playEffect(def->destroyFx, client->pose.origin, axis);
    if (def->destroyPieces)
        DynEntPieces_SpawnPhysicsModels(def->destroyPieces, client->pose.origin, axis, hitPos, hitDir);
}

// Whether damage goes on from one entity to another: that one is untouched and still there.
static bool takes_damage(const DynEntityClient *client)
{
    return (client->flags & DYNENT_CL_ACTIVE) && (client->flags & DYNENT_CL_VISIBLE) && !(client->flags & DYNENT_CL_PHYSICS);
}
static DynEntityDrawType damage_draw_type(uint16_t damageDynEnt) { return damageDynEnt & DYNENT_ID_BRUSH ? DYNENT_DRAW_BRUSH : DYNENT_DRAW_MODEL; }

// A destroyed entity should take the one of damageDynEnt with it (DYNENT_DEF_CHAIN_DESTROY). But the DLL then looks at
// the flags of the destroyed one, which it has just cleared, so here that never happens. The server does it right and
// tells the clients.
// jb_mp_s: 0x102EA650
static void damage_entity(uint32_t id, DynEntityDrawType drawType, const float *hitPos, const float *hitDir, int32_t damage)
{
    const DynEntityDef *def = DynEnt_GetEntityDef(id, drawType);
    DynEntityClient *client = DynEnt_GetClientEntity(id, drawType);
    client->health -= damage;
    if (!DynEnt_GetEntityProps(def->type)->destroyable || client->health > 0)
        return;
    client->flags &= ~(DYNENT_CL_ACTIVE | DYNENT_CL_VISIBLE);
    unlink_client_entity(id, drawType);
    if (client->physObj)
        DynEntCl_DestroyPhysObj(def, client);
    play_destroy_effects(def, client, hitPos, hitDir);
}

// jb_mp_s: 0x102EA970
static void damage_event(int32_t localClientNum, uint32_t id, DynEntityDrawType drawType, const float *hitPos, const float *hitDir, int32_t damage)
{
    if (!is_first_client(localClientNum))
        return;
    const DynEntityDef *def = DynEnt_GetEntityDef(id, drawType);
    if (!(def->flags & DYNENT_DEF_CHAIN_DESTROY))
    {
        while (def->damageDynEnt != DYNENT_NONE && takes_damage(DynEnt_GetClientEntity(id, drawType)))
        {
            drawType = damage_draw_type(def->damageDynEnt);
            id = def->damageDynEnt & (uint16_t)~DYNENT_ID_BRUSH;
            def = DynEnt_GetEntityDef(id, drawType);
        }
    }
    damage_entity(id, drawType, hitPos, hitDir, damage);
}

// jb_mp_s: 0x102EA290
void DynEntCl_DestroyEvent(int32_t localClientNum, uint32_t id, DynEntityDrawType drawType, const float *hitPos, const float *hitDir)
{
    if (!cm || !is_first_client(localClientNum) || id >= cm->dynEntCount[drawType])
        return;
    const DynEntityDef *def = DynEnt_GetEntityDef(id, drawType);
    DynEntityClient *client = DynEnt_GetClientEntity(id, drawType);
    play_destroy_effects(def, client, hitPos, hitDir);
    if (!DynEnt_GetEntityProps(def->type)->usePhysics || !def->physPreset)
    {
        client->flags &= ~DYNENT_CL_VISIBLE;
        unlink_client_entity(id, drawType);
        return;
    }
    client->flags |= DYNENT_CL_ACTIVE;
    if (!client->physObj)
        client->physObj = DynEntCl_CreatePhysObj(def, client, true);
    if (client->physObj)
        Phys_ObjBulletImpact((PhysObj *)client->physObj, hitPos, hitDir, physDvars.bulletForce, def->physPreset->bulletForceScale);
}

// jb_mp_s: 0x102EB2B0
bool DynEntCl_BulletHitEvent(int32_t localClientNum, int32_t sourceEntity, const float *start, const float *end, int32_t damage, bool isMelee)
{
    const bool isLocalPlayer = dynEntHooks.isLocalPlayer && dynEntHooks.isLocalPlayer(sourceEntity);
    if (!cm || (!isLocalPlayer && !is_first_client(localClientNum)))
        return false;
    pointtrace_t clip{};
    memcpy(clip.extents.start, start, sizeof(clip.extents.start));
    memcpy(clip.extents.end, end, sizeof(clip.extents.end));
    CM_CalcTraceExtents(&clip.extents);
    clip.contentmask = CLIENT_HIT_CONTENTS;
    clip.locational = true;
    trace_t trace{};
    trace.fraction = 1.0f;
    DynEntCl_PointTrace(&clip, &trace);
    if (trace.hitType != TRACE_HITTYPE_DYNENT_MODEL && trace.hitType != TRACE_HITTYPE_DYNENT_BRUSH)
        return false;
    const DynEntityDrawType drawType = trace.hitType == TRACE_HITTYPE_DYNENT_BRUSH ? DYNENT_DRAW_BRUSH : DYNENT_DRAW_MODEL;
    const DynEntityDef *def = DynEnt_GetEntityDef(trace.hitId, drawType);
    DynEntityClient *client = DynEnt_GetClientEntity(trace.hitId, drawType);
    if (!(client->flags & DYNENT_CL_ACTIVE))
        return true;

    const phys_vec3 delta = phys_vec3(end) - phys_vec3(start);
    const phys_vec3 hitPos = phys_vec3(start) + delta * trace.fraction;
    if (dynEntHooks.playBulletImpact)
        dynEntHooks.playBulletImpact(localClientNum, sourceEntity, (int32_t)((trace.surfaceFlags >> 20) & 0x1F), &hitPos.x, trace.normal, isMelee);
    const float length = phys_abs(delta);
    const phys_vec3 dir = length > 0.0f ? delta * (1.0f / length) : delta;
    if (def->flags & DYNENT_DEF_NO_DAMAGE)
        return false;
    if (DynEnt_GetEntityProps(def->type)->usePhysics)
    {
        if (client->physObj && !isLocalPlayer)
            return false; // someone else's bullets do not push what already moves
        // As in the DLL, what someone else's bullet wakes up has no time at which it is removed.
        if (PhysObj *obj = wake_up(def, client, isLocalPlayer))
            Phys_ObjBulletImpact(obj, &hitPos.x, &dir.x, physDvars.bulletForce, def->physPreset->bulletForceScale);
    }
    if (damage)
        damage_event(localClientNum, trace.hitId, drawType, &hitPos.x, &dir.x, damage);
    return true;
}

// Five lines: the middle and the corners.
// jb_mp_s: 0x102EB7A0
void DynEntCl_MeleeEvent(int32_t localClientNum, int32_t entnum, const float *eye, const float axis[3][3], float range, float width, float height,
                         int32_t damage)
{
    static const float OFFSETS[5][2] = {{0.0f, 0.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}, {1.0f, -1.0f}, {-1.0f, -1.0f}};
    for (const float (&offset)[2] : OFFSETS)
    {
        float end[3];
        for (int32_t i = 0; i < 3; ++i)
            end[i] = eye[i] + axis[0][i] * range + axis[1][i] * (offset[0] * width) + axis[2][i] * (offset[1] * height);
        if (DynEntCl_BulletHitEvent(localClientNum, entnum, eye, end, damage, true))
            return;
    }
}

// ---- explosions ----

// The nearest ones when there are too many.
// jb_mp_s: 0x102E9AA0
static int32_t get_closest_entities(DynEntityDrawType drawType, const float *mins, const float *maxs, const float *origin, bool inCylinder,
                                    uint16_t *list)
{
    const int32_t count = DynEntCl_AreaEntities(drawType, mins, maxs, CLIENT_HIT_CONTENTS, list, MAX_FOUND_DYNENTS);
    if (count <= physDvars.explodeMaxEnts)
        return count;
    std::vector<std::pair<float, uint16_t>> sorted;
    for (int32_t i = 0; i < count; ++i)
        sorted.emplace_back(DynEnt_GetDistanceSq(DynEnt_GetEntityDef(list[i], drawType), client_pose(list[i], drawType)->origin, origin, inCylinder), list[i]);
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (int32_t i = 0; i < physDvars.explodeMaxEnts; ++i)
        list[i] = sorted[(size_t)i].second;
    return physDvars.explodeMaxEnts;
}

// jb_mp_s: 0x102EAB00
void DynEntCl_ExplosionEvent(int32_t localClientNum, const DynEntExplosion &explosion)
{
    static uint16_t s_list[MAX_FOUND_DYNENTS];
    const float outer = explosion.outerRadius;
    const float inner = explosion.innerRadius;
    if (!cm || !is_first_client(localClientNum) || outer == 0.0f)
        return;
    const phys_vec3 origin(explosion.origin);
    const float falloff = outer * outer > inner * inner ? 1.0f / (inner - outer) : 0.0f;
    const float reach = outer * 1.414213538169861f;
    phys_vec3 mins = origin - phys_vec3(reach, reach, reach);
    phys_vec3 maxs = origin + phys_vec3(reach, reach, reach);
    if (explosion.isCylinder)
    {
        mins.z = -FLT_MAX;
        maxs.z = FLT_MAX;
    }
    const phys_vec3 givenDir(explosion.direction);
    const bool hasDir = givenDir.x != 0.0f || givenDir.y != 0.0f || givenDir.z != 0.0f;
    for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
    {
        const DynEntityDrawType drawType = (DynEntityDrawType)type;
        const int32_t count = get_closest_entities(drawType, &mins.x, &maxs.x, explosion.origin, explosion.isCylinder, s_list);
        for (int32_t i = 0; i < count; ++i)
        {
            const uint16_t id = s_list[i];
            const DynEntityDef *def = DynEnt_GetEntityDef(id, drawType);
            DynEntityClient *client = DynEnt_GetClientEntity(id, drawType);
            if ((def->flags & DYNENT_DEF_NO_EXPLOSION) && !explosion.hitAll)
                continue;
            const float distanceSq = DynEnt_GetDistanceSq(def, client->pose.origin, explosion.origin, explosion.isCylinder);
            if (distanceSq >= outer * outer)
                continue;
            float strength = explosion.strength;
            if (distanceSq > inner * inner)
                strength *= (std::sqrt(distanceSq) - outer) * falloff;

            const float force = def->physPreset ? def->physPreset->explosiveForceScale * strength * physDvars.explodeForce : 0.0f;
            phys_vec3 position;
            phys_vec3 dir;
            if (force > 0.0f)
            {
                if (hasDir)
                    dir = givenDir;
                else
                {
                    if (physDvars.explodeMinForce > force)
                        continue;
                    dir = phys_vec3(client->pose.origin) - origin;
                    if (explosion.isCylinder)
                        dir.z = 0.0f;
                    float length = phys_abs(dir);
                    if (length > 0.0f)
                        dir *= 1.0f / length;
                    dir.z += physDvars.explodeUpbias;
                    length = phys_abs(dir);
                    if (length > 0.0f)
                        dir *= 1.0f / length;
                }
                PhysObj *obj = DynEnt_GetEntityProps(def->type)->usePhysics ? wake_up(def, client, true) : nullptr;
                if (obj)
                {
                    position = obj->rb->m_mat.w;
                    for (int32_t k = 0; k < 3; ++k)
                        position[k] += random_range(-1.0f, 1.0f) * physDvars.explodeSpinScale;
                    const phys_vec3 impulse = dir * force;
                    Phys_ObjAddForce(obj, &position.x, &impulse.x);
                }
            }
            const int32_t damage = (int32_t)((double)(explosion.innerDamage - explosion.outerDamage) * strength + explosion.outerDamage);
            if (damage > 0)
                damage_event(localClientNum, id, drawType, &position.x, &dir.x, damage);
        }
    }
}

} // namespace qos
