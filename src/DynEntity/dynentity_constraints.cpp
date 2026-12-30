#include "dynentity.h"

#include <cstring>

// What holds dynamic entities to each other, to the world or to an entity: points, ropes and hinges.

namespace qos
{

constexpr float DEGREES = 0.01745329238474369f;

DynEntityPhysConstraint g_createdConstraints[MAX_CREATED_CONSTRAINTS];

// ---- the list ----

DynEntityPhysConstraint *DynEnt_GetConstraint(uint8_t index)
{
    if (index == DYNENT_NO_CONSTRAINT)
        return nullptr;
    if (index < cm->constraintCount)
        return &cm->constraints[index];
    const int32_t created = index - cm->constraintCount;
    return created < MAX_CREATED_CONSTRAINTS ? &g_createdConstraints[created] : nullptr;
}

void DynEnt_ResetCreatedConstraints()
{
    for (DynEntityPhysConstraint &constraint : g_createdConstraints)
        constraint = DynEntityPhysConstraint{};
}

void DynEnt_DestroyConstraintObject(DynEntityPhysConstraint *constraint)
{
    if (!constraint->constraint)
        return;
    switch (constraint->type)
    {
    case CONSTRAINT_POINT:
        g_physics_system->m_points.remove((rigid_body_constraint_point *)constraint->constraint);
        break;
    case CONSTRAINT_DISTANCE:
        g_physics_system->m_distances.remove((rigid_body_constraint_distance *)constraint->constraint);
        break;
    case CONSTRAINT_HINGE:
        g_physics_system->m_hinges.remove((rigid_body_constraint_hinge *)constraint->constraint);
        break;
    default:
        break;
    }
    constraint->constraint = nullptr;
}

// When the bodies go, the physics system removes the objects itself.
// jb_mp_s: 0x102E7D50, its end
void DynEnt_ForgetConstraintObjects(const DynEntityDef *def)
{
    for (const uint8_t index : def->constraints)
    {
        if (DynEntityPhysConstraint *constraint = DynEnt_GetConstraint(index))
            constraint->constraint = nullptr;
    }
}

// ---- making the objects ----

static int32_t damage_taken(const DynEntityDef *def, const DynEntityClient *client) { return def->health <= 0 ? 0 : def->health - client->health; }

// The entity at the other end, null for the world. Fills in its client state.
static DynEntityDef *other_entity(const DynEntityPhysConstraint &constraint, const DynEntityDef *def, DynEntityClient **client)
{
    int32_t end = -1;
    for (int32_t i = 0; i < 2; ++i)
    {
        if (constraint.dynEntId[i] != -1 && DynEnt_GetEntityDef((uint16_t)constraint.dynEntId[i], (DynEntityDrawType)constraint.drawType[i]) == def)
        {
            end = i;
            break;
        }
    }
    if (end < 0)
        return nullptr;
    const int32_t other = end ^ 1;
    if (constraint.dynEntId[other] == -1)
        return nullptr;
    *client = DynEnt_GetClientEntity((uint16_t)constraint.dynEntId[other], (DynEntityDrawType)constraint.drawType[other]);
    return DynEnt_GetEntityDef((uint16_t)constraint.dynEntId[other], (DynEntityDrawType)constraint.drawType[other]);
}

static bool entity_mat(int32_t entnum, phys_mat44 *mat)
{
    float origin[3];
    float angles[3];
    if (!dynEntHooks.getEntityPose || !dynEntHooks.getEntityPose(entnum, origin, angles))
        return false;
    *mat = phys_angles_to_mat(angles);
    mat->w = phys_vec3(origin);
    return true;
}

// A point of the world as seen from the body of an object. The DLL does not look at how the object is turned.
static phys_vec3 to_body(const PhysObj *obj, const phys_vec3 &p) { return p - obj->cg_to_world.w + obj->cg_to_rb.w; }

// jb_mp_s: 0x102E66D0
void DynEnt_SetupConstraints(const DynEntityDef *def, PhysObj *obj)
{
    const DynEntityClient *client = nullptr;
    for (const uint8_t index : def->constraints)
    {
        DynEntityPhysConstraint *constraint = DynEnt_GetConstraint(index);
        if (!constraint || constraint->constraint)
            continue;
        for (int32_t i = 0; i < 2; ++i)
        {
            if (constraint->dynEntId[i] != -1 && DynEnt_GetEntityDef((uint16_t)constraint->dynEntId[i], (DynEntityDrawType)constraint->drawType[i]) == def)
                client = DynEnt_GetClientEntity((uint16_t)constraint->dynEntId[i], (DynEntityDrawType)constraint->drawType[i]);
        }
        if (constraint->minHealth && client && constraint->minHealth < damage_taken(def, client))
            continue;

        DynEntityClient *otherClient = nullptr;
        const DynEntityDef *otherDef = other_entity(*constraint, def, &otherClient);
        PhysObj *other = nullptr;
        if (otherDef)
        {
            if (constraint->minHealth && constraint->minHealth < damage_taken(otherDef, otherClient))
                continue;
            if (!otherClient->physObj)
            {
                constraint->constraint = constraint; // so that the other one does not come back here
                otherClient->physObj = DynEntCl_CreatePhysObj(otherDef, otherClient, false);
                constraint->constraint = nullptr;
            }
            other = (PhysObj *)otherClient->physObj;
        }

        phys_vec3 p(constraint->origin);
        phys_mat44 entityMat;
        if (constraint->entityNum != ENTITYNUM_NONE && entity_mat(constraint->entityNum, &entityMat))
            p = phys_full_multiply(entityMat, p);
        rigid_body *b2 = other ? other->rb : &g_physics_system->m_environment_rigid_body;
        const phys_vec3 b2_r = other ? to_body(other, p) : p;
        switch (constraint->type)
        {
        case CONSTRAINT_POINT:
            if (rigid_body_constraint_point *point = physics_system::create_constraint(g_physics_system->m_points, obj->rb, b2))
            {
                point->m_b1_r_loc = to_body(obj, p);
                point->m_b2_r_loc = b2_r;
                Phys_ObjAddConstraint(obj);
                constraint->constraint = point;
            }
            break;
        case CONSTRAINT_DISTANCE: // to the centre of mass
            if (rigid_body_constraint_distance *distance = physics_system::create_constraint(g_physics_system->m_distances, obj->rb, b2))
            {
                distance->set({}, b2_r, 0.0f, constraint->distance);
                Phys_ObjAddConstraint(obj);
                constraint->constraint = distance;
            }
            break;
        case CONSTRAINT_HINGE:
            if (rigid_body_constraint_hinge *hinge = physics_system::create_constraint(g_physics_system->m_hinges, obj->rb, b2))
            {
                // The DLL turns the axes with the pose of the map where one would expect against it. That is only
                // right for things that are not turned in the map; kept.
                const phys_mat44 axes = phys_angles_to_mat(constraint->angles);
                const phys_mat44 pose = phys_quat_to_mat(def->pose.quat);
                const phys_mat44 otherPose = other ? phys_quat_to_mat(otherDef->pose.quat) : phys_mat44();
                hinge->set(to_body(obj, p), b2_r, phys_multiply(pose, axes.z), phys_multiply(otherPose, axes.z), phys_multiply(pose, axes.x),
                           phys_multiply(otherPose, axes.x), constraint->minAngle * DEGREES, constraint->maxAngle * DEGREES, constraint->damp);
                Phys_ObjAddConstraint(obj);
                constraint->constraint = hinge;
            }
            break;
        default:
            break;
        }
    }
}

// ---- each frame ----

// Moves the end that is on an entity.
// jb_mp_s: 0x102E74C0
static void follow_entity(const DynEntityDef *def, const DynEntityClient *client, DynEntityPhysConstraint *constraint)
{
    if (!constraint->constraint || !client->physObj)
        return;
    DynEntityClient *otherClient = nullptr;
    const DynEntityDef *otherDef = other_entity(*constraint, def, &otherClient);
    if (otherDef && constraint->minHealth && constraint->minHealth < damage_taken(otherDef, otherClient))
        otherDef = nullptr;
    const PhysObj *other = otherDef ? (const PhysObj *)otherClient->physObj : nullptr;

    phys_vec3 p(constraint->origin);
    phys_mat44 entityMat;
    if (entity_mat(constraint->entityNum, &entityMat))
        p = phys_full_multiply(entityMat, p);
    else
        constraint->entityNum = ENTITYNUM_NONE;
    if (other)
        p = to_body(other, p);
    if (constraint->type == CONSTRAINT_POINT)
        ((rigid_body_constraint_point *)constraint->constraint)->m_b2_r_loc = p;
    else if (constraint->type == CONSTRAINT_DISTANCE)
        ((rigid_body_constraint_distance *)constraint->constraint)->m_b2_r_loc = p;
    else if (constraint->type == CONSTRAINT_HINGE)
    {
        const phys_mat44 axes = phys_angles_to_mat(constraint->angles);
        const phys_mat44 turn = other ? phys_quat_to_mat(otherDef->pose.quat) : entityMat; // the identity when the entity is gone
        // jb_mp_s: 0x101B9950
        ((rigid_body_constraint_hinge *)constraint->constraint)->set_b2(p, phys_multiply(turn, axes.z), phys_multiply(turn, axes.x));
    }
}

// Breaks what does not hold any more.
// jb_mp_s: 0x102E7C40
void DynEnt_UpdateConstraints(const DynEntityDef *def, const DynEntityClient *client)
{
    const int32_t damage = damage_taken(def, client);
    if (!damage && !(client->flags & DYNENT_CL_LINKED_TO_ENTITY))
        return;
    for (const uint8_t index : def->constraints)
    {
        DynEntityPhysConstraint *constraint = DynEnt_GetConstraint(index);
        if (!constraint || !constraint->constraint)
            continue;
        if (damage && constraint->minHealth && constraint->minHealth < damage)
        {
            Phys_ObjRemoveConstraint((PhysObj *)client->physObj);
            DynEnt_DestroyConstraintObject(constraint);
        }
        else if (constraint->entityNum != ENTITYNUM_NONE)
            follow_entity(def, client, constraint);
    }
}

// ---- at run time ----

// jb_mp_s: 0x102E7200
bool DynEnt_AddConstraint(DynEntityDef *def, DynEntityClient *client, const DynEntityPhysConstraint &constraint)
{
    uint8_t *slot = nullptr;
    for (uint8_t &index : def->constraints)
    {
        if (index == DYNENT_NO_CONSTRAINT)
        {
            slot = &index;
            break;
        }
    }
    if (!slot)
        return false;
    for (int32_t i = 0; i < MAX_CREATED_CONSTRAINTS; ++i)
    {
        DynEntityPhysConstraint &created = g_createdConstraints[i];
        if (created.inUse)
            continue;
        if (cm->constraintCount + i >= DYNENT_NO_CONSTRAINT)
            return false;
        created = constraint;
        created.constraint = nullptr;
        created.inUse = 1;
        *slot = (uint8_t)(cm->constraintCount + i);
        if (created.entityNum != ENTITYNUM_NONE)
            client->flags |= DYNENT_CL_LINKED_TO_ENTITY;
        if (client->physObj)
            DynEnt_SetupConstraints(def, (PhysObj *)client->physObj);
        return true;
    }
    return false;
}

// jb_mp_s: 0x102E57C0
void DynEnt_RemoveCreatedConstraints(DynEntityDef *def, uint32_t targetnameHash)
{
    for (uint8_t &index : def->constraints)
    {
        if (index == DYNENT_NO_CONSTRAINT || index < cm->constraintCount)
            continue;
        DynEntityPhysConstraint *constraint = DynEnt_GetConstraint(index);
        if (!constraint || constraint->targetnameHash != targetnameHash)
            continue;
        index = DYNENT_NO_CONSTRAINT;
        constraint->inUse = 0;
        DynEnt_DestroyConstraintObject(constraint);
    }
}

// Keeps the place in the world while the constraint changes from one entity to another.
// jb_mp_s: 0x102E58F0
void DynEnt_LinkConstraintToEntity(DynEntityDef *def, DynEntityClient *client, uint32_t targetnameHash, int32_t entnum)
{
    client->flags &= ~DYNENT_CL_LINKED_TO_ENTITY;
    for (const uint8_t index : def->constraints)
    {
        if (index == DYNENT_NO_CONSTRAINT || index < cm->constraintCount)
            continue;
        DynEntityPhysConstraint *constraint = DynEnt_GetConstraint(index);
        if (!constraint)
            continue;
        if (constraint->targetnameHash == targetnameHash)
        {
            phys_mat44 mat;
            phys_vec3 p(constraint->origin);
            if (constraint->entityNum != entnum && constraint->entityNum != ENTITYNUM_NONE && entity_mat(constraint->entityNum, &mat))
                p = phys_full_multiply(mat, p);
            constraint->entityNum = entnum;
            if (entnum != ENTITYNUM_NONE && entity_mat(entnum, &mat))
                p = phys_full_inv_multiply(mat, p);
            p.copy_to(constraint->origin);
        }
        if (constraint->entityNum != ENTITYNUM_NONE)
            client->flags |= DYNENT_CL_LINKED_TO_ENTITY;
    }
}

} // namespace qos
