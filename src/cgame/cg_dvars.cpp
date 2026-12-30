#include "cg_dvars.h"

#include "bgame/bg_playertypes.h"
#include "cg_import.h"

#include <cfloat>
#include <climits>
#include <cstring>

namespace qos
{

CgDvars cgv;

static CgDvar *const cg_allDvars[] = {
#define CG_DVAR_BOOL(name, ...) &cgv.name,
#define CG_DVAR_INT(name, ...) &cgv.name,
#define CG_DVAR_FLOAT(name, ...) &cgv.name,
#define CG_DVAR_VEC(name, ...) &cgv.name,
#define CG_DVAR_COLOR(name, ...) &cgv.name,
#define CG_DVAR_STRING(name, ...) &cgv.name,
#define CG_DVAR_ENUM(name, ...) &cgv.name,
#include "cg_dvar_list.inc"
#include "cg_dvar_list_other.inc"
#include "cg_dvar_list_mod.inc"
#undef CG_DVAR_BOOL
#undef CG_DVAR_INT
#undef CG_DVAR_FLOAT
#undef CG_DVAR_VEC
#undef CG_DVAR_COLOR
#undef CG_DVAR_STRING
#undef CG_DVAR_ENUM
};

static CgDvar *CG_SetupDvar(CgDvar *dvar, CgDvarType type, const char *name, bool owned, uint16_t flags,
    uint16_t flags2, const char *description)
{
    *dvar = {};
    dvar->name = name;
    dvar->description = description;
    dvar->flags = flags;
    dvar->flags2 = flags2;
    dvar->type = type;
    dvar->owned = owned;
    dvar->count = 1;
    return dvar;
}

static void CG_SetupDvarVec(CgDvar *dvar, int32_t count, float x, float y, float z, float w, float min, float max)
{
    dvar->count = count;
    dvar->vector[0] = x;
    dvar->vector[1] = y;
    dvar->vector[2] = z;
    dvar->vector[3] = w;
    dvar->floatMin = min;
    dvar->floatMax = max;
}

static void CG_SetupDvars()
{
    bool owned = true;
#define CG_DVAR_BOOL(name, value, flags, flags2, desc) \
    CG_SetupDvar(&cgv.name, CG_DVAR_TYPE_BOOL, #name, owned, flags, flags2, desc)->enabled = value;
#define CG_DVAR_INT(name, value, min, max, flags, flags2, desc) \
    CG_SetupDvar(&cgv.name, CG_DVAR_TYPE_INT, #name, owned, flags, flags2, desc)->integer = value; \
    cgv.name.intMin = min; \
    cgv.name.intMax = max;
#define CG_DVAR_FLOAT(name, value, min, max, flags, flags2, desc) \
    CG_SetupDvarVec(CG_SetupDvar(&cgv.name, CG_DVAR_TYPE_FLOAT, #name, owned, flags, flags2, desc), 1, value, 0.0f, \
        0.0f, 0.0f, min, max);
#define CG_DVAR_VEC(name, count, x, y, z, w, min, max, flags, flags2, desc) \
    CG_SetupDvarVec(CG_SetupDvar(&cgv.name, CG_DVAR_TYPE_VEC, #name, owned, flags, flags2, desc), count, x, y, z, w, \
        min, max);
#define CG_DVAR_COLOR(name, r, g, b, a, flags, flags2, desc) \
    CG_SetupDvarVec(CG_SetupDvar(&cgv.name, CG_DVAR_TYPE_COLOR, #name, owned, flags, flags2, desc), 4, r, g, b, a, \
        0.0f, 1.0f);
#define CG_DVAR_STRING(name, value, flags, flags2, desc) \
    CG_SetupDvar(&cgv.name, CG_DVAR_TYPE_STRING, #name, owned, flags, flags2, desc)->string = value;
#define CG_DVAR_ENUM(name, value, names, flags, flags2, desc) \
    CG_SetupDvar(&cgv.name, CG_DVAR_TYPE_ENUM, #name, owned, flags, flags2, desc)->integer = value; \
    cgv.name.enumNames = names;
#include "cg_dvar_list.inc"
#include "cg_dvar_list_mod.inc"
    owned = false;
#include "cg_dvar_list_other.inc"
#undef CG_DVAR_BOOL
#undef CG_DVAR_INT
#undef CG_DVAR_FLOAT
#undef CG_DVAR_VEC
#undef CG_DVAR_COLOR
#undef CG_DVAR_STRING
#undef CG_DVAR_ENUM
}

// jb_mp_s: 0x102BE860, 0x10292F00, 0x10287F30, 0x102858B0, 0x1028FCD0, 0x1029EC30, 0x102A70A0, 0x102ACFD0, 0x1018C510,
// 0x101A9E30
void CG_RegisterDvars()
{
    CG_SetupDvars();
    if (bg_usesConsolation)
    {
        // 2: the camera behind the player, also with cg_viewPersBond
        cgv.cg_thirdPerson.type = CG_DVAR_TYPE_INT;
        cgv.cg_thirdPerson.integer = 1;
        cgv.cg_thirdPerson.intMax = 2;
    }
    for (CgDvar *dvar : cg_allDvars)
        cgi.registerDvar(dvar);
}

int32_t CG_GetThirdPersonMode()
{
    const CgDvar &dvar = cgv.cg_thirdPerson;
    return dvar.type == CG_DVAR_TYPE_INT ? dvar.integer : dvar.enabled;
}

CgDvar *CG_FindDvar(const char *name)
{
    for (CgDvar *dvar : cg_allDvars)
    {
        if (dvar->name && !std::strcmp(dvar->name, name))
            return dvar;
    }
    return nullptr;
}

int32_t CG_GetDvarCount()
{
    return (int32_t)(sizeof(cg_allDvars) / sizeof(cg_allDvars[0]));
}

CgDvar *CG_GetDvar(int32_t index)
{
    return cg_allDvars[index];
}

} // namespace qos
