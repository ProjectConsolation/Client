#include "phys_main.h"

#include <cstdio>

// Effects where things hit each other hard, and the table of impact sounds.

namespace qos
{

constexpr int MATERIAL_COUNT = 10;
static const char *const MATERIAL_NAMES[MATERIAL_COUNT] = {"hard", "soft", "metal", "glass", "water", "wood", "foliage", "flesh", "plastic", "ceramic"};
static const uint8_t SURFACE_TYPE_MATERIALS[30] = {1, 0, 0, 1, 1, 0, 0, 7, 6, 3, 1, 0, 0, 2, 1, 1, 1, 0, 1, 1, 4, 5, 0, 9, 8, 1, 1, 1, 2, 1};

static const void *s_impactAliases[MATERIAL_COUNT * (MATERIAL_COUNT + 1) / 2];

static const void *find_alias(const char *name) { return physHooks.findSoundAlias ? physHooks.findSoundAlias(name) : nullptr; }

static const void *&alias_of(int a, int b) { return a < b ? s_impactAliases[a + b * (b + 1) / 2] : s_impactAliases[b + a * (a + 1) / 2]; }

// jb_mp_s: 0x101C0ED0
void Phys_InitImpactAliases()
{
    const void *defaultAlias = find_alias("impact_default");
    if (!defaultAlias)
        defaultAlias = find_alias("bodyfall_asphalt_large");
    for (int i = 0; i < MATERIAL_COUNT; ++i)
    {
        for (int j = i; j < MATERIAL_COUNT; ++j)
        {
            char name[64];
            snprintf(name, sizeof(name), "impact_%s_%s", MATERIAL_NAMES[i], MATERIAL_NAMES[j]);
            const void *alias = find_alias(name);
            if (!alias)
            {
                snprintf(name, sizeof(name), "impact_%s_%s", MATERIAL_NAMES[j], MATERIAL_NAMES[i]);
                alias = find_alias(name);
            }
            alias_of(i, j) = alias ? alias : defaultAlias;
        }
    }
}

// jb_mp_s: 0x101C0E90
const void *Phys_GetImpactAlias(int32_t surfaceType1, int32_t surfaceType2)
{
    if ((uint32_t)surfaceType1 >= 30 || (uint32_t)surfaceType2 >= 30)
        return nullptr;
    return alias_of(SURFACE_TYPE_MATERIALS[surfaceType1], SURFACE_TYPE_MATERIALS[surfaceType2]);
}

// jb_mp_s: 0x101C1060
void Phys_PlayImpactEffects()
{
    if (!physDvars.impactFx)
        return;
    int32_t played = 0;
    for (rigid_body_constraint_contact *rbc = g_physics_system->m_contacts.m_first; rbc; rbc = rbc->m_next_T_internal)
    {
        PhysObj *obj = (PhysObj *)rbc->b1->m_userdata;
        if (!obj || !(obj->timeSinceImpact > physDvars.impactSilenceWindow) || !(obj->flags & PhysObj::FLAG_EFFECTS))
            continue;
        // Of each manifold the first point, with its place in the body as if the body was not turned.
        const contact_point_info *hardest = nullptr;
        float intensity = 0.0f;
        for (const contact_point_info *cpi = rbc->m_list_contact_point_info; cpi; cpi = cpi->m_next_link)
        {
            const float speed =
                phys_dot(cpi->m_normal, rbc->b1->get_point_vel(cpi->m_list_b1_r_loc[0]) - rbc->b2->get_point_vel(cpi->m_list_b2_r_loc[0]));
            if (speed > intensity)
            {
                intensity = speed;
                hardest = cpi;
            }
        }
        if (!hardest || !(intensity > physDvars.impactIntensityLimit))
            continue;

        obj->timeSinceImpact = 0.0f;
        if (!rbc->b2->is_environment_rigid_body())
        {
            if (PhysObj *other = (PhysObj *)rbc->b2->m_userdata)
                other->timeSinceImpact = 0.0f;
        }
        if (physDvars.impactMaxPfxPerFrame <= played || !physHooks.playImpactEffect)
            continue;
        // The DLL takes bits 20 to 24 of both surface types, but they are not shifted any more, so it always
        // plays the effect of type 0.
        const phys_vec3 origin = phys_full_multiply(rbc->b2->m_mat, hardest->m_list_b2_r_loc[0]);
        if (physHooks.playImpactEffect(0, &origin.x, &hardest->m_normal.x))
            ++played;
    }
}

} // namespace qos
