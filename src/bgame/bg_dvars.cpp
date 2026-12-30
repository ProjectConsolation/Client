#include "bg_dvars.h"

#include <cfloat>
#include <climits>
#include <cstring>

namespace qos
{

BGDvars bgv;

static void BG_SetupDvar(BGDvar *dvar, BGDvarType type, const char *name, uint32_t flags, const char *description)
{
    *dvar = {};
    dvar->name = name;
    dvar->description = description;
    dvar->flags = flags;
    dvar->type = type;
    dvar->count = 1;
}

static void BG_SetupDvarBool(BGDvar *dvar, const char *name, bool value, uint32_t flags, const char *description)
{
    BG_SetupDvar(dvar, BG_DVAR_TYPE_BOOL, name, flags, description);
    dvar->enabled = value;
}

static void BG_SetupDvarInt(BGDvar *dvar, const char *name, int32_t value, int32_t min, int32_t max, uint32_t flags,
    const char *description)
{
    BG_SetupDvar(dvar, BG_DVAR_TYPE_INT, name, flags, description);
    dvar->intMin = min;
    dvar->intMax = max;
    dvar->integer = value;
}

static void BG_SetupDvarVec(BGDvar *dvar, const char *name, int32_t count, float x, float y, float z, float w,
    float min, float max, uint32_t flags, const char *description)
{
    BG_SetupDvar(dvar, count == 1 ? BG_DVAR_TYPE_FLOAT : BG_DVAR_TYPE_VEC, name, flags, description);
    dvar->count = count;
    dvar->floatMin = min;
    dvar->floatMax = max;
    dvar->vector[0] = x;
    dvar->vector[1] = y;
    dvar->vector[2] = z;
    dvar->vector[3] = w;
}

static void BG_SetupDvarString(BGDvar *dvar, const char *name, const char *value, uint32_t flags,
    const char *description)
{
    BG_SetupDvar(dvar, BG_DVAR_TYPE_STRING, name, flags, description);
    dvar->string = value;
}

template <int32_t N>
static void BG_SetupDvarEnum(BGDvar *dvar, const char *name, int32_t value, uint32_t flags, const char *description,
    const char *const (&names)[N])
{
    BG_SetupDvar(dvar, BG_DVAR_TYPE_ENUM, name, flags, description);
    dvar->enumNames = names;
    dvar->count = N;
    dvar->intMax = N - 1;
    dvar->integer = value;
}

static BGDvar *const bg_allDvars[] = {
#define BG_DVAR_BOOL(name, ...) &bgv.name,
#define BG_DVAR_INT(name, ...) &bgv.name,
#define BG_DVAR_FLOAT(name, ...) &bgv.name,
#define BG_DVAR_VEC(name, ...) &bgv.name,
#define BG_DVAR_STRING(name, ...) &bgv.name,
#define BG_DVAR_ENUM(name, ...) &bgv.name,
#include "bg_dvar_list.inc"
#include "bg_dvar_list_mod.inc"
#undef BG_DVAR_BOOL
#undef BG_DVAR_INT
#undef BG_DVAR_FLOAT
#undef BG_DVAR_VEC
#undef BG_DVAR_STRING
#undef BG_DVAR_ENUM
};

// jb_mp_s: 0x10210800, 0x101DB630, 0x102130B0, 0x101EFAC0, 0x10207D00
void BG_RegisterDvars(const BGDvarHooks &hooks)
{
#define BG_DVAR_BOOL(name, value, flags, desc) BG_SetupDvarBool(&bgv.name, #name, value, flags, desc);
#define BG_DVAR_INT(name, value, min, max, flags, desc) \
    BG_SetupDvarInt(&bgv.name, #name, value, min, max, flags, desc);
#define BG_DVAR_FLOAT(name, value, min, max, flags, desc) \
    BG_SetupDvarVec(&bgv.name, #name, 1, value, 0.0f, 0.0f, 0.0f, min, max, flags, desc);
#define BG_DVAR_VEC(name, count, x, y, z, w, min, max, flags, desc) \
    BG_SetupDvarVec(&bgv.name, #name, count, x, y, z, w, min, max, flags, desc);
#define BG_DVAR_STRING(name, value, flags, desc) BG_SetupDvarString(&bgv.name, #name, value, flags, desc);
#define BG_DVAR_ENUM(name, value, flags, desc, ...) \
    { \
        static const char *const names[] = { __VA_ARGS__ }; \
        BG_SetupDvarEnum(&bgv.name, #name, value, flags, desc, names); \
    }
#include "bg_dvar_list.inc"
#include "bg_dvar_list_mod.inc"
#undef BG_DVAR_BOOL
#undef BG_DVAR_INT
#undef BG_DVAR_FLOAT
#undef BG_DVAR_VEC
#undef BG_DVAR_STRING
#undef BG_DVAR_ENUM

    if (hooks.registerDvar)
    {
        for (BGDvar *dvar : bg_allDvars)
            hooks.registerDvar(dvar);
    }
}

BGDvar *BG_FindDvar(const char *name)
{
    for (BGDvar *dvar : bg_allDvars)
    {
        if (dvar->name && !std::strcmp(dvar->name, name))
            return dvar;
    }
    return nullptr;
}

} // namespace qos
