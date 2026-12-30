#include "dynentity.h"
#include "physics/ragdoll.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

// The reliable server command that scripts use to control the physics of things with a targetname.
// docs/PHYSICS.md has the table.

namespace qos
{

// jb_mp_s: 0x10273210
uint32_t DynEnt_HashName(const char *name)
{
    int32_t hash = 0;
    for (int32_t i = 0; name[i]; ++i)
        hash = (int32_t)((uint32_t)hash + (uint32_t)((119 + i) * (int32_t)(char)tolower((uint8_t)name[i])));
    return hash == -1 ? 0u : (uint32_t)hash;
}

struct command_args
{
    int32_t argc;
    const char *const *argv;

    const char *str(int32_t i) const { return i < argc ? argv[i] : ""; }
    float num(int32_t i) const { return (float)atof(str(i)); }
    int32_t integer(int32_t i) const { return atoi(str(i)); }
    uint32_t hash(int32_t i) const { return DynEnt_HashName(str(i)); }
    void vec(int32_t i, float *v) const
    {
        for (int32_t k = 0; k < 3; ++k)
            v[k] = num(i + k);
    }
    phys_vec3 dir(int32_t i) const
    {
        float v[3];
        vec(i, v);
        const phys_vec3 d(v);
        const float length = phys_abs(d);
        return length > 0.0f ? d * (1.0f / length) : d;
    }
};

template <typename Func>
static void for_each_entity(Func func)
{
    for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
    {
        for (uint32_t id = 0; id < cm->dynEntCount[type]; ++id)
            func(DynEnt_GetEntityDef(id, (DynEntityDrawType)type), DynEnt_GetClientEntity(id, (DynEntityDrawType)type));
    }
}

template <typename Func>
static void for_each_named(uint32_t targetnameHash, Func func)
{
    for_each_entity([&](DynEntityDef *def, DynEntityClient *client) {
        if (def->targetnameHash == targetnameHash)
            func(def, client);
    });
}

static PhysObj *object_of(const DynEntityClient *client) { return client->flags & DYNENT_CL_PHYSICS ? (PhysObj *)client->physObj : nullptr; }

// Where the entity with this targetname keeps its object.
static PhysObj **entity_slot(const char *targetname, int32_t *entnum)
{
    *entnum = dynEntHooks.findEntity ? dynEntHooks.findEntity(targetname) : -1;
    return *entnum >= 0 && dynEntHooks.entityPhysObj ? dynEntHooks.entityPhysObj(*entnum) : nullptr;
}
static PhysObj *entity_object(const char *targetname, int32_t *entnum)
{
    PhysObj **slot = entity_slot(targetname, entnum);
    return slot && *slot != PHYS_OBJ_STOPPED ? *slot : nullptr;
}

// ---- physics on and off ----

static void start_physics(const command_args &args)
{
    for_each_named(args.hash(2), [](DynEntityDef *def, DynEntityClient *client) {
        if (!object_of(client))
            client->physObj = DynEntCl_CreatePhysObj(def, client, false);
    });
    int32_t entnum;
    PhysObj **slot = entity_slot(args.str(2), &entnum);
    if (slot && *slot == PHYS_OBJ_STOPPED)
        *slot = nullptr; // the client game makes a new one
}

static void stop_physics(const command_args &args)
{
    for_each_named(args.hash(2), [](DynEntityDef *def, DynEntityClient *client) {
        if (object_of(client))
            DynEntCl_DestroyPhysObj(def, client);
    });
    int32_t entnum;
    PhysObj **slot = entity_slot(args.str(2), &entnum);
    if (slot && *slot && *slot != PHYS_OBJ_STOPPED)
    {
        Phys_ObjDestroy(*slot);
        *slot = PHYS_OBJ_STOPPED;
    }
}

// ---- forces and gravity ----

static void add_force(const command_args &args)
{
    float force[3];
    args.vec(3, force);
    for_each_named(args.hash(2), [&force](DynEntityDef *, DynEntityClient *client) {
        if (PhysObj *obj = object_of(client))
            Phys_ObjAddForce(obj, client->pose.origin, force);
    });
    int32_t entnum;
    PhysObj *obj = entity_object(args.str(2), &entnum);
    float origin[3];
    float angles[3];
    if (obj && dynEntHooks.getEntityPose && dynEntHooks.getEntityPose(entnum, origin, angles))
        Phys_ObjAddForce(obj, origin, force);
}

static void set_gravity_dir(const command_args &args)
{
    const phys_vec3 dir = args.dir(3);
    for_each_named(args.hash(2), [&dir](DynEntityDef *, DynEntityClient *client) {
        client->gravityDir = DynEnt_PackGravityDir(&dir.x);
        if (PhysObj *obj = object_of(client))
            Phys_ObjSetGravityDir(obj, &dir.x);
    });
    int32_t entnum;
    if (PhysObj *obj = entity_object(args.str(2), &entnum))
        Phys_ObjSetGravityDir(obj, &dir.x);
}

static void set_gravity_scale(const command_args &args)
{
    const float scale = args.num(3);
    for_each_named(args.hash(2), [scale](DynEntityDef *, DynEntityClient *client) {
        client->gravityScale = scale;
        if (PhysObj *obj = object_of(client))
            Phys_ObjSetGravityScale(obj, scale);
    });
    int32_t entnum;
    if (PhysObj *obj = entity_object(args.str(2), &entnum))
        Phys_ObjSetGravityScale(obj, scale);
}

// all: also what has a gravity of its own.
static void set_default_gravity_dir(const command_args &args)
{
    args.dir(2).copy_to(g_defaultGravityDir);
    const bool all = args.integer(5) != 0;
    for_each_entity([all](DynEntityDef *, DynEntityClient *client) {
        if (!all && client->gravityDir != DYNENT_DEFAULT_GRAVITY_DIR)
            return;
        client->gravityDir = DYNENT_DEFAULT_GRAVITY_DIR;
        if (PhysObj *obj = object_of(client))
            Phys_ObjSetGravityDir(obj, g_defaultGravityDir);
    });
    Ragdoll_FollowDefaultGravityDir(all);
}

static void set_default_gravity_scale(const command_args &args)
{
    g_defaultGravityScale = args.num(2);
    const bool all = args.integer(5) != 0;
    for_each_entity([all](DynEntityDef *, DynEntityClient *client) {
        if (!all && client->gravityScale != 1.0f)
            return;
        client->gravityScale = 1.0f;
        if (PhysObj *obj = object_of(client))
            Phys_ObjSetGravityScale(obj, g_defaultGravityScale);
    });
    Ragdoll_FollowDefaultGravityScale(all);
}

// ---- constraints ----

// Of the map: they can be attached again.
static void remove_map_constraint(uint8_t &index)
{
    if (DynEntityPhysConstraint *constraint = DynEnt_GetConstraint(index))
        DynEnt_DestroyConstraintObject(constraint);
    index = DYNENT_NO_CONSTRAINT;
}

static void remove_constraint(const command_args &args)
{
    const uint32_t name = args.hash(3);
    for_each_named(args.hash(2), [name](DynEntityDef *def, DynEntityClient *) {
        DynEnt_RemoveCreatedConstraints(def, name);
        for (uint8_t &index : def->constraints)
        {
            if (index != DYNENT_NO_CONSTRAINT && index < cm->constraintCount && cm->constraints[index].targetnameHash == name)
                remove_map_constraint(index);
        }
    });
}

static void remove_all_constraints(const command_args &args)
{
    for_each_named(args.hash(2), [](DynEntityDef *def, DynEntityClient *) {
        for (uint8_t &index : def->constraints)
        {
            if (index == DYNENT_NO_CONSTRAINT)
                continue;
            if (index < cm->constraintCount)
                remove_map_constraint(index);
            else if (const DynEntityPhysConstraint *constraint = DynEnt_GetConstraint(index))
                DynEnt_RemoveCreatedConstraints(def, constraint->targetnameHash);
        }
    });
}

// skipId, skipType: an entity that does not count.
static bool find_named(uint32_t targetnameHash, int16_t *id, uint8_t *drawType, int16_t skipId = -1, uint8_t skipType = 0)
{
    for (int32_t type = 0; type < DYNENT_DRAW_COUNT; ++type)
    {
        for (uint32_t i = 0; i < cm->dynEntCount[type]; ++i)
        {
            if (skipId >= 0 && (uint32_t)skipId == i && skipType == type)
                continue;
            if (DynEnt_GetEntityDef(i, (DynEntityDrawType)type)->targetnameHash == targetnameHash)
            {
                *id = (int16_t)i;
                *drawType = (uint8_t)type;
                return true;
            }
        }
    }
    return false;
}

// A constraint that the map has for this entity.
static void attach_map_constraint(const command_args &args)
{
    const uint32_t name = args.hash(3);
    int16_t id;
    uint8_t type;
    if (!find_named(args.hash(2), &id, &type))
        return;
    const DynEntityDrawType drawType = (DynEntityDrawType)type;
    DynEntityDef *def = DynEnt_GetEntityDef((uint16_t)id, drawType);
    uint8_t *slot = nullptr;
    for (uint8_t &index : def->constraints)
    {
        const DynEntityPhysConstraint *constraint = DynEnt_GetConstraint(index);
        if (constraint && constraint->targetnameHash == name)
            return;
        if (index == DYNENT_NO_CONSTRAINT && !slot)
            slot = &index;
    }
    if (!slot)
        return;
    for (int32_t i = 0; i < cm->constraintCount && i < DYNENT_NO_CONSTRAINT; ++i)
    {
        const DynEntityPhysConstraint &constraint = cm->constraints[i];
        if (constraint.targetnameHash != name || constraint.drawType[0] != type || constraint.dynEntId[0] != id)
            continue;
        *slot = (uint8_t)i;
        if (PhysObj *obj = (PhysObj *)DynEnt_GetClientEntity((uint16_t)id, drawType)->physObj)
            DynEnt_SetupConstraints(def, obj);
        return;
    }
}

// secondArg: where the name of the other entity is; without it the other end is the world.
// entityArg: where the number of the entity is that it hangs on, or 1023. minHealth is stack rubbish in the DLL; here 0.
static void create_constraint(const command_args &args, DynEntityPhysConstraint &constraint, int32_t entityArg, int32_t secondArg)
{
    constraint.targetnameHash = args.hash(3);
    args.vec(4, constraint.origin);
    constraint.entityNum = args.integer(entityArg);
    constraint.dynEntId[0] = -1;
    constraint.dynEntId[1] = -1;
    if (!find_named(args.hash(2), &constraint.dynEntId[0], &constraint.drawType[0]))
        return;
    if (args.argc > secondArg && args.hash(secondArg))
        find_named(args.hash(secondArg), &constraint.dynEntId[1], &constraint.drawType[1], constraint.dynEntId[0], constraint.drawType[0]);
    const DynEntityDrawType drawType = (DynEntityDrawType)constraint.drawType[0];
    const uint16_t id = (uint16_t)constraint.dynEntId[0];
    DynEnt_AddConstraint(DynEnt_GetEntityDef(id, drawType), DynEnt_GetClientEntity(id, drawType), constraint);
}

static void create_point(const command_args &args)
{
    DynEntityPhysConstraint constraint{};
    constraint.type = CONSTRAINT_POINT;
    create_constraint(args, constraint, 7, 8);
}

static void create_distance(const command_args &args)
{
    DynEntityPhysConstraint constraint{};
    constraint.type = CONSTRAINT_DISTANCE;
    constraint.distance = args.num(7);
    create_constraint(args, constraint, 8, 9);
}

static void create_hinge(const command_args &args)
{
    DynEntityPhysConstraint constraint{};
    constraint.type = CONSTRAINT_HINGE;
    args.vec(7, constraint.angles);
    constraint.minAngle = args.num(10);
    constraint.maxAngle = args.num(11);
    constraint.damp = args.num(12);
    create_constraint(args, constraint, 13, 14);
}

static void link_constraint(const command_args &args)
{
    int16_t id;
    uint8_t type;
    if (find_named(args.hash(2), &id, &type))
        DynEnt_LinkConstraintToEntity(DynEnt_GetEntityDef((uint16_t)id, (DynEntityDrawType)type),
                                      DynEnt_GetClientEntity((uint16_t)id, (DynEntityDrawType)type), args.hash(3), args.integer(4));
}

// jb_mp_s: 0x104569C0
void DynEnt_ServerCommand(int32_t localClientNum, int32_t argc, const char *const *argv)
{
    if (!cm || (dynEntHooks.firstActiveClient && dynEntHooks.firstActiveClient() != localClientNum))
        return;
    const command_args args = {argc, argv};
    switch (args.str(1)[0])
    {
    case 'a':
        return start_physics(args);
    case 'b':
        return stop_physics(args);
    case 'c':
        return add_force(args);
    case 'd':
        return set_gravity_dir(args);
    case 'e':
        return set_gravity_scale(args);
    case 'f':
        return remove_constraint(args);
    case 'g':
        return remove_all_constraints(args);
    case 'h':
        return attach_map_constraint(args);
    case 'i':
        return create_point(args);
    case 'j':
        return create_distance(args);
    case 'k':
        return create_hinge(args);
    case 'l':
        return link_constraint(args);
    case 'm':
        return set_default_gravity_dir(args);
    case 'n':
        return set_default_gravity_scale(args);
    default:
        if (dynEntHooks.warning)
            dynEntHooks.warning("Unknown physics command\n");
        return;
    }
}

} // namespace qos
