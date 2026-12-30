// suqos_physmapcheck: the physics on real maps, without a window.
//   suqos_physmapcheck <game folder> [map]...
// Drops shapes at the spawn points, lets every dynamic entity of the map fall and makes ragdolls of a player model.
// Nothing may leave the map, get stuck in a brush or give a number that is none, and nearly everything must come to rest.
// Built from src/physics without phys_check.cpp, src/DynEntity, and the zone loader, src/qcommon/cm_* and
// src/xanim without their checks.

#include "phys_dll_check.h"
#include "ragdoll.h"

#include "DynEntity/dynentity.h"
#include "database/zone/load_menu.h"
#include "database/zone/zone_registry.h"
#include "database/zone/zone_stream.h"
#include "qcommon/cm_public.h"
#include "qcommon/cm_world.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace qos
{

constexpr int32_t FRAME_MSEC = 16;

static const char *const s_allMaps[] = {
    "mp_MiamiConcourse", "mp_barge", "mp_constructionsite", "mp_docks", "mp_ecohotel", "mp_embassy",
    "mp_facility", "mp_italia", "mp_rooftop", "mp_sauna", "mp_sciencecenter", "mp_siena",
};
static const char *s_gameFolder;
static int32_t s_time;
static int32_t s_failures;
static std::vector<phys_vec3> s_spawns;

static void report(bool ok, const char *what)
{
    printf("  %s %s\n", ok ? "OK  " : "FAIL", what);
    s_failures += !ok;
}

static bool is_finite(const phys_vec3 &v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

static bool has_ground(const phys_vec3 &p)
{
    const phys_vec3 start(p.x, p.y, p.z + 1.0f);
    const phys_vec3 end(p.x, p.y, p.z - 262144.0f);
    const float zero[3] = {};
    trace_t trace{};
    CM_BoxTrace(&trace, &start.x, &end.x, zero, zero, 0, PHYS_CONTENTS_MASK);
    return trace.fraction < 1.0f;
}

static bool is_in_brush(const phys_vec3 &p) { return (CM_PointContents(&p.x, 0) & PHYS_CONTENTS_MASK) != 0; }

static std::string entity_value(const std::string &entity, const char *key)
{
    const std::string quoted = std::string("\"") + key + "\"";
    size_t at = entity.find(quoted);
    if (at == std::string::npos || (at = entity.find('"', at + quoted.size())) == std::string::npos)
        return "";
    return entity.substr(at + 1, entity.find('"', at + 1) - at - 1);
}

static void find_spawns()
{
    s_spawns.clear();
    const std::string text = CM_EntityString();
    for (size_t open = text.find('{'); open != std::string::npos; open = text.find('{', open + 1))
    {
        const std::string entity = text.substr(open, text.find('}', open) - open);
        const std::string classname = entity_value(entity, "classname");
        phys_vec3 p;
        if (classname.compare(0, 3, "mp_") || classname.find("_spawn") == std::string::npos ||
            sscanf_s(entity_value(entity, "origin").c_str(), "%f %f %f", &p.x, &p.y, &p.z) != 3)
            continue;
        s_spawns.push_back(p);
    }
}

// ---- what lies where ----

struct tally
{
    int32_t count = 0;
    int32_t bad = 0;    // not a number
    int32_t lost = 0;   // nothing below
    int32_t inside = 0; // of a brush
    int32_t awake = 0;

    void add(const phys_vec3 &p, bool asleep)
    {
        ++count;
        if (!is_finite(p))
        {
            ++bad;
            return;
        }
        if (is_in_brush(p))
        {
            if (++inside <= 3)
                printf("    in a brush at %g %g %g\n", p.x, p.y, p.z);
        }
        else if (!has_ground(p) && ++lost <= 3)
            printf("    nothing below %g %g %g; ground above it within 16 units: %s\n", p.x, p.y, p.z, has_ground({p.x, p.y, p.z + 16.0f}) ? "yes" : "no");
        awake += !asleep;
    }

    void print(const char *what) const
    {
        char text[256];
        snprintf(text, sizeof(text), "%s: %d, of them %d not a number, %d lost, %d in a brush, %d still awake", what, count, bad, lost,
                 inside, awake);
        report(!bad && !lost && !inside && awake * 10 <= count, text);
    }
};

static void run(int32_t msec, void (*frame)() = nullptr)
{
    for (const int32_t end = s_time + msec; s_time < end;)
    {
        s_time += FRAME_MSEC;
        DynEntCl_ProcessEntities(0);
        if (frame)
            frame();
    }
}

// ---- shapes ----

static void check_shapes()
{
    static const char *const names[] = {"boxes", "capsules", "tall boxes"};
    PhysPreset preset{};
    preset.name = "check";
    preset.mass = 0.05f;
    preset.friction = 1.0f;
    preset.bulletForceScale = 1.0f;
    preset.explosiveForceScale = 1.0f;
    for (int32_t shape = 0; shape < 3; ++shape)
    {
        std::vector<PhysObj *> objects;
        for (size_t i = 0; i < s_spawns.size() && i < 48; ++i)
        {
            const uintptr_t id = (uintptr_t)&s_spawns[i];
            gjk_base_t *geom = nullptr;
            const float boxMins[3] = {-8.0f, -8.0f, -8.0f};
            const float boxMaxs[3] = {8.0f, 8.0f, 8.0f};
            const float tallMins[3] = {-4.0f, -6.0f, -16.0f};
            const float tallMaxs[3] = {4.0f, 6.0f, 16.0f};
            if (shape == 0)
                geom = Phys_CreateBoxGeom(boxMins, boxMaxs, id, DEFAULT_SURFACE_TYPE, false);
            else if (shape == 1)
                geom = Phys_CreateCapsuleGeom({}, 0, 4.0f, 8.0f, id);
            else
                geom = Phys_CreateBoxGeom(tallMins, tallMaxs, id, DEFAULT_SURFACE_TYPE, false);
            const phys_vec3 p = s_spawns[i] + phys_vec3(0.0f, 0.0f, 40.0f);
            const float quat[4] = {0.2f, 0.1f, 0.0f, 0.9746794f};
            if (PhysObj *obj = Phys_ObjCreate(PHYS_WORLD_FX, &p.x, quat, geom, &preset, -1))
                objects.push_back(obj);
        }
        run(20000);
        tally t;
        for (const PhysObj *obj : objects)
            t.add(obj->rb->m_mat.w, Phys_ObjIsAsleep(obj));
        t.print(names[shape]);
        for (PhysObj *obj : objects)
            Phys_ObjDestroy(obj);
    }
}

// ---- dynamic entities ----

// How far it is from a point to the map, along the axes.
static void trace_neighbours(const phys_vec3 &start, const float *mins, const float *maxs)
{
    static const char *const names[] = {"+x", "-x", "+y", "-y", "+z", "-z"};
    const float zero[3] = {};
    printf("      half size %g %g %g; free from the start:", (maxs[0] - mins[0]) * 0.5f, (maxs[1] - mins[1]) * 0.5f, (maxs[2] - mins[2]) * 0.5f);
    for (int32_t i = 0; i < 6; ++i)
    {
        phys_vec3 end = start;
        end[i / 2] += i & 1 ? -100.0f : 100.0f;
        trace_t trace{};
        CM_BoxTrace(&trace, &start.x, &end.x, zero, zero, 0, PHYS_CONTENTS_MASK);
        printf(" %s %g", names[i], trace.startsolid ? 0.0f : trace.fraction * 100.0f);
    }
    printf("\n");
}

static uint32_t hash_poses()
{
    uint32_t hash = 2166136261u;
    for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
    {
        for (uint32_t id = 0; id < cm->dynEntCount[type]; ++id)
        {
            const GfxPlacement &pose = DynEnt_GetClientEntity(id, (DynEntityDrawType)type)->pose;
            const uint8_t *bytes = (const uint8_t *)&pose;
            for (size_t i = 0; i < sizeof(pose); ++i)
                hash = (hash ^ bytes[i]) * 16777619u;
        }
    }
    return hash;
}

// Those that rest lose their object, so what is left is awake.
static void check_dynents()
{
    constexpr int32_t MAX_AT_ONCE = 300;
    uint32_t hashes[2];
    for (uint32_t &hash : hashes)
    {
        s_time = 0;
        DynEntCl_InitEntities(0);
        int32_t started = 0;
        int32_t withPhysics = 0;
        std::vector<std::pair<uint32_t, DynEntityDrawType>> all;
        for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
        {
            for (uint32_t id = 0; id < cm->dynEntCount[type]; ++id)
            {
                const DynEntityDef *def = DynEnt_GetEntityDef(id, (DynEntityDrawType)type);
                DynEntityClient *client = DynEnt_GetClientEntity(id, (DynEntityDrawType)type);
                if (!DynEnt_GetEntityProps(def->type)->usePhysics || !def->physPreset)
                    continue;
                ++withPhysics;
                if (!client->physObj && started < MAX_AT_ONCE)
                    client->physObj = DynEntCl_CreatePhysObj(def, client, false);
                if (!client->physObj)
                    continue;
                ++started;
                all.push_back({id, (DynEntityDrawType)type});
            }
        }
        run(20000);
        hash = hash_poses();
        if (&hash != &hashes[0])
            continue;
        printf("  %d + %d dynamic entities, %d with physics, %d constraints\n", cm->dynEntCount[0], cm->dynEntCount[1], withPhysics,
               cm->constraintCount);
        tally t;
        for (const auto &[id, type] : all)
        {
            const DynEntityDef *def = DynEnt_GetEntityDef(id, type);
            const DynEntityClient *client = DynEnt_GetClientEntity(id, type);
            float mins[3];
            float maxs[3];
            Phys_GetDynEntBounds(def, mins, maxs);
            const phys_vec3 center = (phys_vec3(mins) + phys_vec3(maxs)) * 0.5f;
            const phys_vec3 start = phys_full_multiply(phys_pose_to_mat(def->pose.origin, def->pose.quat), center);
            const phys_vec3 end = phys_full_multiply(phys_pose_to_mat(client->pose.origin, client->pose.quat), center);
            const PhysObj *obj = (const PhysObj *)client->physObj;
            const bool startsInside = is_in_brush(start);
            if (startsInside || is_in_brush(end) || obj)
            {
                const float speed = obj ? phys_abs(obj->rb->m_t_vel) : 0.0f;
                printf("    %s %u (%s, %g x %g x %g): center from %g %g %g%s to %g %g %g%s, speed %g, %d contacts\n",
                       type == DYNENT_DRAW_MODEL ? "model" : "brush", id, def->xModel ? def->xModel->name : "", maxs[0] - mins[0], maxs[1] - mins[1],
                       maxs[2] - mins[2], start.x, start.y, start.z, startsInside ? " (in a brush)" : "", end.x, end.y, end.z,
                       is_in_brush(end) ? " (in a brush)" : "", speed, obj ? obj->rb->m_contact_count : 0);
                trace_neighbours(start, mins, maxs);
            }
            if (startsInside) // the map puts it there
                printf("    note: it starts in a brush and is not counted\n");
            else
                t.add(end, !obj);
        }
        t.print("dynamic entities");
    }
    report(hashes[0] == hashes[1], "the same again gives the same");
}

// ---- ragdolls ----

static DObj_s s_dobj;
static std::vector<DObjAnimMat> s_mats(DOBJ_MAX_PARTS);
static phys_vec3 s_places[RAGDOLL_MAX_BODIES];

static void load_ragdoll_file()
{
    const RawFile *file = (const RawFile *)DB_FindXAssetHeader(ASSET_TYPE_RAWFILE, "ragdoll.cfg", false);
    if (!file)
        throw std::runtime_error("no ragdoll.cfg");
    std::string text(file->buffer, file->len);
    for (size_t at = 0; at < text.size();)
    {
        size_t end = text.find('\n', at);
        end = end == std::string::npos ? text.size() : end;
        std::string line = text.substr(at, end - at);
        at = end + 1;
        line = line.substr(0, line.find("//"));
        std::vector<std::string> words;
        for (size_t i = 0; i < line.size();)
        {
            const size_t start = line.find_first_not_of(" \t\r", i);
            if (start == std::string::npos)
                break;
            i = line.find_first_of(" \t\r", start);
            i = i == std::string::npos ? line.size() : i;
            words.push_back(line.substr(start, i - start));
        }
        if (words.empty())
            continue;
        std::vector<const char *> argv;
        for (const std::string &word : words)
            argv.push_back(word.c_str());
        for (int32_t i = 0; i < ragdollCommandCount; ++i)
        {
            if (words[0] == ragdollCommands[i].name)
                ragdollCommands[i].function((int32_t)argv.size(), argv.data());
        }
    }
    printf("ragdoll.cfg: %d and %d bones, %d and %d joints\n", ragdollDefs[0].numBones, ragdollDefs[1].numBones, ragdollDefs[0].numJoints,
           ragdollDefs[1].numJoints);
}

static bool dobj_has_bones(const DObj_s *obj)
{
    for (int32_t i = 0; i < ragdollDefs[1].numBones; ++i)
    {
        for (const char *name : ragdollDefs[1].boneDefs[i].animBoneTextNames)
        {
            uint8_t index = 0;
            if (!DObjGetBoneIndex(obj, Zone_InternString(name), &index))
                return false;
        }
    }
    return true;
}

static bool model_has_bone(const XModel *model, uint32_t name)
{
    for (int32_t i = 0; i < model->numBones; ++i)
    {
        if (model->boneNames[i] == name)
            return true;
    }
    return false;
}

// A body, and a head when the body has none.
static bool make_player()
{
    std::vector<void *> models(4096);
    models.resize(DB_GetAllXAssetOfType(ASSET_TYPE_XMODEL, models.data(), (int32_t)models.size()));
    const uint32_t root = Zone_InternString("mainroot");
    for (int32_t count = 1; count <= 2; ++count)
    {
        for (void *body : models)
        {
            XModel *model = (XModel *)body;
            if (!model_has_bone(model, root))
                continue;
            for (void *other : models)
            {
                const DObjModel_s parts[2] = {{model, 0, false}, {(XModel *)other, 0, false}};
                if (count == 2 && model->numBones + parts[1].model->numBones >= DOBJ_MAX_PARTS)
                    continue;
                DObjCreate(parts, count, nullptr, &s_dobj, 0);
                if (dobj_has_bones(&s_dobj))
                {
                    printf("  ragdolls of %s%s%s\n", model->name, count == 2 ? " with " : "", count == 2 ? parts[1].model->name : "");
                    return true;
                }
                DObjFree(&s_dobj);
                if (count == 1)
                    break;
            }
        }
    }
    // What there is, to find out why.
    for (void *body : models)
    {
        const XModel *model = (const XModel *)body;
        if (!model_has_bone(model, root))
            continue;
        printf("    %s, %d bones, without", model->name, model->numBones);
        for (int32_t i = 0; i < ragdollDefs[1].numBones; ++i)
        {
            for (const char *name : ragdollDefs[1].boneDefs[i].animBoneTextNames)
            {
                if (!model_has_bone(model, Zone_InternString(name)))
                    printf(" %s", name);
            }
        }
        printf("\n");
    }
    return false;
}

enum start_kind
{
    START_FREE,
    START_BEHIND_MAP,
    START_BEHIND_MODEL, // a static one
    START_KIND_COUNT
};
static const char *const s_startNames[START_KIND_COUNT] = {"with room", "with a limb behind the map", "with a limb behind a static model"};
static start_kind s_startKinds[RAGDOLL_MAX_BODIES];
// How far each body is from where the animation has it after the first step. 1.6 of it is the speed.
static float s_heldBack[RAGDOLL_MAX_BODIES][RAGDOLL_MAX_BONES];

// What is between the hips and a bone in the pose that the ragdoll starts in. The arms are spread in it.
static start_kind find_start_kind(int32_t entnum)
{
    float origin[3];
    float angles[3];
    ragdollHooks.getPose(0, entnum, origin, angles);
    phys_mat44 pose = phys_angles_to_mat(angles);
    pose.w = phys_vec3(origin);
    phys_vec3 hips;
    start_kind kind = START_FREE;
    for (int32_t i = 0; i < ragdollDefs[1].numBones; ++i)
    {
        const RagdollBoneDef &bone = ragdollDefs[1].boneDefs[i];
        for (int32_t k = 0; k < 2; ++k)
        {
            uint8_t index = 0;
            DObjAnimMat mat;
            if (!DObjGetBoneIndex(&s_dobj, Zone_InternString(bone.animBoneTextNames[k]), &index))
                continue;
            DObjGetBasePoseMatrix(&s_dobj, index, &mat);
            const phys_vec3 p = phys_full_multiply(pose, phys_vec3(mat.trans));
            if (!i && !k)
                hips = p;
            const float mins[3] = {-bone.radius, -bone.radius, -bone.radius};
            const float maxs[3] = {bone.radius, bone.radius, bone.radius};
            trace_t trace{};
            CM_BoxTrace(&trace, &hips.x, &p.x, mins, maxs, 0, PHYS_CONTENTS_MASK);
            if (trace.startsolid || trace.fraction < 1.0f)
                return START_BEHIND_MAP;
            trace = {};
            trace.fraction = 1.0f;
            CM_PointTraceStaticModels(&trace, &hips.x, &p.x, PHYS_CONTENTS_MASK);
            if (trace.fraction < 1.0f)
                kind = START_BEHIND_MODEL;
        }
    }
    return kind;
}

static const char *joint_name(int32_t joint) { return ragdollDefs[1].boneDefs[ragdollDefs[1].jointDefs[joint].bone].animBoneTextNames[0]; }

// One joint in one frame.
struct joint_sample
{
    int32_t time;
    float gap;
    float speeds[2];
    int32_t contacts[2];
    RagdollMode mode;
};
static std::vector<joint_sample> s_joints[RAGDOLL_MAX_BODIES][RAGDOLL_MAX_JOINTS];

static void measure_joints()
{
    for (int32_t n = 0; n < RAGDOLL_MAX_BODIES; ++n)
    {
        const Ragdoll &body = ragdollBodies[n];
        if (!body.inUse || body.state != RAGDOLL_RUNNING)
            continue;
        for (int32_t i = 0; s_joints[n][0].empty() && i < body.numBones; ++i)
        {
            const PhysObj *obj = body.bones[i].obj;
            const phys_mat44 wanted = phys_full_multiply_mat(body.captured[body.captureCount & 1][i], phys_full_inverse(obj->cg_to_rb));
            s_heldBack[n][i] = phys_abs(obj->rb->m_mat.w - wanted.w);
        }
        for (int32_t i = 0; i < body.numJoints; ++i)
        {
            const rigid_body_constraint_ragdoll *joint = body.joints[i];
            const float gap = phys_abs(phys_full_multiply(joint->b1->m_mat, joint->m_b1_r_loc) - phys_full_multiply(joint->b2->m_mat, joint->m_b2_r_loc));
            s_joints[n][i].push_back({s_time, gap, {phys_abs(joint->b1->m_t_vel), phys_abs(joint->b2->m_t_vel)},
                                      {joint->b1->m_contact_count, joint->b2->m_contact_count}, body.mode});
        }
    }
}

// How far joints come apart over all ragdolls of a map.
struct joint_tally
{
    int32_t limits[RAGDOLL_MAX_JOINTS][3] = {}; // frames with more than 0.5, 1 and 3 units
    int32_t frames = 0;
    float worst[RAGDOLL_MAX_JOINTS] = {};
    float worstAtRest = 0.0f;
    int32_t worstAtRestJoint = 0;
    int32_t timedOut = 0; // ended by their age, not at rest
    int32_t count[START_KIND_COUNT] = {};
    float peak[START_KIND_COUNT] = {};
    std::string story[START_KIND_COUNT]; // of the largest peak
    int32_t longest[START_KIND_COUNT] = {}; // frames in a row with more than 1 unit
    std::string large; // all ragdolls with more than 2 units

    void add_and_clear()
    {
        for (int32_t n = 0; n < RAGDOLL_MAX_BODIES; ++n)
        {
            const int32_t kind = s_startKinds[n];
            if (s_joints[n][0].empty())
                continue;
            ++count[kind];
            const bool isTimeOut = s_joints[n][0].back().time > 9900;
            timedOut += isTimeOut;
            for (int32_t i = 0; i < RAGDOLL_MAX_JOINTS; ++i)
            {
                const std::vector<joint_sample> &samples = s_joints[n][i];
                int32_t inRow = 0;
                float largest = 0.0f;
                int32_t largestTime = 0;
                for (size_t k = 0; k < samples.size(); ++k)
                {
                    const float gap = samples[k].gap;
                    limits[i][0] += gap > 0.5f;
                    limits[i][1] += gap > 1.0f;
                    limits[i][2] += gap > 3.0f;
                    frames += !i;
                    inRow = gap > 1.0f ? inRow + 1 : 0;
                    longest[kind] = inRow > longest[kind] ? inRow : longest[kind];
                    worst[i] = gap > worst[i] ? gap : worst[i];
                    if (gap > largest)
                    {
                        largest = gap;
                        largestTime = samples[k].time;
                    }
                    if (gap > peak[kind])
                    {
                        peak[kind] = gap;
                        story[kind] = tell(n, i, samples, k);
                    }
                }
                if (largest > 2.0f)
                {
                    const RagdollDef &def = ragdollDefs[1];
                    const int32_t bone = def.jointDefs[i].bone;
                    char text[256];
                    snprintf(text, sizeof(text), "      %-10s %7.3f at %5d ms, held back at the start: %6.2f, its parent %6.2f; started %s\n", joint_name(i),
                             largest, largestTime, s_heldBack[n][bone], s_heldBack[n][def.boneDefs[bone].parentBone], s_startNames[kind]);
                    large += text;
                }
                if (!samples.empty() && !isTimeOut && samples.back().gap > worstAtRest)
                {
                    worstAtRest = samples.back().gap;
                    worstAtRestJoint = i;
                }
                s_joints[n][i].clear();
            }
        }
    }

    static std::string tell(int32_t n, int32_t joint, const std::vector<joint_sample> &samples, size_t at)
    {
        char text[256];
        snprintf(text, sizeof(text), "    peak: ragdoll %d, joint %s\n", n, joint_name(joint));
        std::string story = text;
        for (size_t k = at < 5 ? 0 : at - 5; k < samples.size() && k < at + 12; ++k)
        {
            const joint_sample &s = samples[k];
            snprintf(text, sizeof(text), "      %5d ms  mode %d  gap %7.3f  speeds %7.1f %7.1f  contacts %d %d\n", s.time, s.mode, s.gap, s.speeds[0],
                     s.speeds[1], s.contacts[0], s.contacts[1]);
            story += text;
        }
        return story;
    }

    void print() const
    {
        printf("    joints, frames of %d with a gap of more than 0.5 / 1 / 3, and the largest:\n", frames);
        for (int32_t i = 0; i < ragdollDefs[1].numJoints; ++i)
            printf("      %-10s %6d %6d %6d  %7.3f\n", joint_name(i), limits[i][0], limits[i][1], limits[i][2], worst[i]);
        printf("    joints with more than 2 units:\n%s", large.empty() ? "      none\n" : large.c_str());
        for (int32_t kind = 0; kind < START_KIND_COUNT; ++kind)
        {
            printf("    %d ragdolls that start %s: %g apart at most, more than 1 unit for %d frames in a row at most\n%s", count[kind],
                   s_startNames[kind], peak[kind], longest[kind], story[kind].c_str());
        }
        printf("    %d ragdolls ended by their age\n", timedOut);
    }
};

// Spawn points of different modes can be 1 to 6 units apart. Ragdolls that start inside each other tear their joints up
// to 15 units apart, which says nothing about one alone.
static std::vector<phys_vec3> spread_spawns(float distance, size_t maxCount)
{
    std::vector<phys_vec3> places;
    for (const phys_vec3 &p : s_spawns)
    {
        bool isFree = places.size() < maxCount;
        for (const phys_vec3 &other : places)
            isFree = isFree && phys_abs_squared(p - other) >= distance * distance;
        if (isFree)
            places.push_back(p);
    }
    return places;
}

static void check_ragdolls()
{
    ragdollHooks.getDObj = [](int32_t, int32_t) { return &s_dobj; };
    ragdollHooks.getPose = [](int32_t, int32_t entnum, float *origin, float *angles) {
        s_places[entnum].copy_to(origin);
        angles[0] = angles[2] = 0.0f;
        angles[1] = (float)entnum * 40.0f;
        return true;
    };
    // The pose the model was built in, moving forward.
    ragdollHooks.calcBone = [](int32_t clientNum, int32_t entnum, DObj_s *obj, uint8_t bone) {
        float origin[3];
        float angles[3];
        ragdollHooks.getPose(clientNum, entnum, origin, angles);
        phys_mat44 pose = phys_angles_to_mat(angles);
        pose.w = phys_vec3(origin) + pose.x * ((float)s_time * 0.1f);
        DObjAnimMat mat;
        DObjGetBasePoseMatrix(obj, bone, &mat);
        phys_full_multiply(pose, phys_vec3(mat.trans)).copy_to(mat.trans);
        phys_mat_to_quat(phys_multiply_rotation(pose, phys_quat_to_mat(mat.quat)), mat.quat);
        obj->skel.mat = s_mats.data();
        s_mats[bone] = mat;
    };
    tally t;
    int32_t idle = 0;
    joint_tally joints;
    const std::vector<phys_vec3> spawns = spread_spawns(110.0f, 48); // farther than two arms reach
    for (size_t first = 0; first < spawns.size(); first += RAGDOLL_MAX_BODIES)
    {
        s_time = 0;
        DynEntCl_InitEntities(0);
#ifdef PHYS_CHECK_MANY_ITERATIONS
        g_physics_system->m_max_vel_iters = 400;
        g_physics_system->m_max_vel_pos_iters = 400;
#endif
        std::vector<Ragdoll *> bodies;
        for (size_t i = first; i < spawns.size() && i < first + RAGDOLL_MAX_BODIES; ++i)
        {
            const int32_t entnum = (int32_t)(i - first);
            s_places[entnum] = spawns[i] + phys_vec3(0.0f, 0.0f, 4.0f);
            s_startKinds[entnum] = find_start_kind(entnum);
            if (Ragdoll *body = Ragdoll_CreateForDObj(0, entnum, false, false, nullptr))
                bodies.push_back(body);
        }
        run(12000, measure_joints);
        for (const Ragdoll *body : bodies)
        {
            idle += body->state == RAGDOLL_IDLE;
            for (int32_t i = 0; i < body->numBones; ++i)
                t.add(phys_vec3(body->boneOrientations[i].origin), body->state == RAGDOLL_IDLE);
            if (body->state == RAGDOLL_DEAD)
                report(false, "a ragdoll was not made");
        }
        Ragdoll_Shutdown();
        joints.add_and_clear();
    }
    t.print("bones of ragdolls");
    joints.print();
    // What is left is what the solver of the DLL does not finish: with its 9 and 5 passes and its tolerance up to 0.63,
    // and with 400 passes 0.03 at most, on all maps. There is no limit to test against
    // in the normal build, but with 400 passes nothing may be left.
    char text[160];
    snprintf(text, sizeof(text), "joints when the ragdolls stop: %g apart at most, %s; %d ended", joints.worstAtRest, joint_name(joints.worstAtRestJoint), idle);
#ifdef PHYS_CHECK_MANY_ITERATIONS
    report(joints.worstAtRest < 0.1f, text);
#else
    printf("  note %s\n", text);
#endif
    // A guess, not from the DLL.
    snprintf(text, sizeof(text), "joints on the way, started with room: %g apart at most", joints.peak[0]);
    report(joints.peak[0] < 6.0f, text);
}

// ---- the maps ----

static void check_map(const char *map)
{
    const std::string load = std::string(map) + "_load";
    const XZoneInfo loadScreen[] = {{load.c_str(), 4, 12}};
    DB_LoadXAssets(loadScreen, 1, false);
    DB_SyncXAssets();
    const XZoneInfo level[] = {{map, 2, 2}};
    DB_LoadXAssets(level, 1, false);
    DB_SyncXAssets();
    printf("%s\n", map);
    uint32_t checksum;
    CM_LoadMap((std::string("maps/mp/") + map + ".d3dbsp").c_str(), &checksum);
    CM_LinkWorld();
    find_spawns();

    s_time = 0;
    DynEntCl_InitEntities(0);
    check_shapes();
    check_dynents();
    if (make_player()) // for each map, since a part of it can come from the map
    {
        check_ragdolls();
        DObjFree(&s_dobj);
    }
    else
        report(false, "no model has the bones of ragdoll.cfg");

    Ragdoll_Shutdown();
    DynEntCl_Shutdown(0);
    Phys_Shutdown();
    CM_Shutdown();
}

static int run_checks(const std::vector<const char *> &maps)
{
    DBHooks dbHooks;
    dbHooks.basePath = [] { return s_gameFolder; };
    DB_SetHooks(dbHooks);
    CMHooks cmHooks;
    cmHooks.error = [](const char *text) { throw std::runtime_error(text); };
    CM_SetHooks(cmHooks);
    const auto print = [](const char *text) { printf("    %s", text); };
    physHooks.warning = print;
    physHooks.addDynEnts = DynEntCl_AddToEnvironment;
    physHooks.prologUpdate = Ragdoll_PrologUpdate;
    physHooks.epilogUpdate = Ragdoll_Update;
    dynEntHooks.warning = print;
    dynEntHooks.firstActiveClient = [] { return 0; };
    dynEntHooks.clientTime = [] { return s_time; };
    ragdollHooks.print = print;
    ragdollHooks.getString = [](const char *name) { return Zone_InternString(name); };
    try
    {
        const XZoneInfo configuration[] = {{"configuration_mp", 0, 0}};
        DB_LoadXAssets(configuration, 1, false);
        DB_SyncXAssets();
        const XZoneInfo code[] = {{"code_post_gfx_mp", 0, 0}};
        DB_LoadXAssets(code, 1, true);
        DB_SyncXAssets();
        const XZoneInfo common[] = {{"common_mp", 17, 0}, {"ui_mp", 34, 0}};
        DB_LoadXAssets(common, 2, true);
        DB_SyncXAssets();
        XAnimInit();
        DObjInit();
        load_ragdoll_file();
        for (const char *map : maps)
            check_map(map);
    }
    catch (const std::exception &error)
    {
        printf("FAIL: %s\n", error.what());
        ++s_failures;
    }
    DB_ShutdownXAssets();
    printf("%d failures\n", s_failures);
    return s_failures ? 1 : 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    using namespace qos;
    if (argc < 2)
    {
        printf("suqos_physmapcheck <game folder> [map]...\nsuqos_physmapcheck compare <file>\n");
        return 2;
    }
    if (argc == 3 && !strcmp(argv[1], "compare"))
        return Phys_WriteDllCases(argv[2]);
    s_gameFolder = argv[1];
    std::vector<const char *> maps(argv + 2, argv + argc);
    if (maps.empty())
        maps.assign(std::begin(s_allMaps), std::end(s_allMaps));
    return run_checks(maps);
}
