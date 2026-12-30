#include "r_dvars.h"
#include "r_host.h"

#include <algorithm>
#include <cfloat>
#include <climits>
#include <iterator>

namespace qos
{

GfxDvars rdv;

static const char *const r_texFilterMipMode_names[] = { "Unchanged", "Force Trilinear", "Force Bilinear", "Force Mipmaps Off" };
static const char *const r_debugShader_names[] = { "none", "normal", "basisTangent", "basisBinormal", "basisNormal" };
static const char *const r_gpuSync_names[] = { "off", "beginning", "beforePresent", "adaptive" };
static const char *const r_lightMap_names[] = { "Black", "Unchanged", "White", "Gray" };
static const char *const r_normalMap_names[] = { "Flat", "Unchanged" };
static const char *const r_aaAlpha_names[] = { "off", "dither (fast)", "supersample (nice)" };
static const char *const r_showTess_names[] = { "off", "tech", "techset", "material", "vertexshader", "pixelshader" };
static const char *const r_showFbColorDebug_names[] = { "None", "Screen", "Feedback" };
static const char *const r_forceLod_names[] = { "high", "medium", "low", "lowest", "none" };
static const char *const sm_showOverlay_names[] = { "off", "sun", "spot" };
static const char *const r_aspectRatio_names[] = { "auto", "standard", "wide 16:10", "wide 16:9" };

static void ConnectDvar(GfxDvar *dvar)
{
    dvar->modified = false;
    dvar->current = dvar->reset;
    if (g_gfxHost.registerDvar)
        g_gfxHost.registerDvar(dvar);
}

static void InitDvar(GfxDvar *dvar, GfxDvarType type, const char *name, uint16_t flags, uint16_t flags2, const char *description)
{
    *dvar = {};
    dvar->type = type;
    dvar->name = name;
    dvar->flags = flags;
    dvar->flags2 = flags2;
    dvar->description = description;
}

static void RegisterBool(GfxDvar *dvar, const char *name, bool value, uint16_t flags, uint16_t flags2, const char *description)
{
    InitDvar(dvar, GFX_DVAR_TYPE_BOOL, name, flags, flags2, description);
    dvar->reset.enabled = value;
    ConnectDvar(dvar);
}

static void RegisterInt(GfxDvar *dvar, const char *name, int32_t value, int32_t min, int32_t max, uint16_t flags,
    uint16_t flags2, const char *description)
{
    InitDvar(dvar, GFX_DVAR_TYPE_INT, name, flags, flags2, description);
    dvar->reset.integer = value;
    dvar->intMin = min;
    dvar->intMax = max;
    ConnectDvar(dvar);
}

static void RegisterVector(GfxDvar *dvar, GfxDvarType type, const char *name, float x, float y, float z, float w,
    float min, float max, uint16_t flags, uint16_t flags2, const char *description)
{
    InitDvar(dvar, type, name, flags, flags2, description);
    dvar->reset.vector[0] = x;
    dvar->reset.vector[1] = y;
    dvar->reset.vector[2] = z;
    dvar->reset.vector[3] = w;
    dvar->floatMin = min;
    dvar->floatMax = max;
    ConnectDvar(dvar);
}

static void RegisterString(GfxDvar *dvar, const char *name, const char *value, uint16_t flags, uint16_t flags2, const char *description)
{
    InitDvar(dvar, GFX_DVAR_TYPE_STRING, name, flags, flags2, description);
    dvar->reset.string = value;
    ConnectDvar(dvar);
}

void R_RegisterEnumDvar(GfxDvar *dvar, const char *name, const char *const *names, int32_t count, int32_t value,
    uint16_t flags, uint16_t flags2, const char *description)
{
    InitDvar(dvar, GFX_DVAR_TYPE_ENUM, name, flags, flags2, description);
    dvar->enumNames = names;
    dvar->enumCount = count;
    dvar->reset.integer = value;
    ConnectDvar(dvar);
    // The number of modes can shrink between two runs.
    if (dvar->current.integer < 0 || dvar->current.integer >= count)
        dvar->current.integer = value;
}

const char *R_GetEnumDvarString(const GfxDvar &dvar)
{
    if (!dvar.enumCount)
        return "";
    return dvar.enumNames[std::clamp(dvar.current.integer, 0, dvar.enumCount - 1)];
}

void R_SetDvarBool(GfxDvar *dvar, bool value)
{
    if (dvar->current.enabled == value)
        return;
    dvar->current.enabled = value;
    dvar->modified = true;
    if (g_gfxHost.dvarChanged)
        g_gfxHost.dvarChanged(dvar);
}

void R_SetDvarInt(GfxDvar *dvar, int32_t value)
{
    if (dvar->current.integer == value)
        return;
    dvar->current.integer = value;
    dvar->modified = true;
    if (g_gfxHost.dvarChanged)
        g_gfxHost.dvarChanged(dvar);
}

bool R_CheckDvarModified(GfxDvar *dvar)
{
    if (!dvar->modified)
        return false;
    dvar->modified = false;
    return true;
}

// jb_mp_s: 0x103AF210, 0x10370D90
void R_RegisterDvars()
{
#define GFX_DVAR_BOOL(name, value, flags, flags2, description) \
    RegisterBool(&rdv.name, #name, value, flags, flags2, description);
#define GFX_DVAR_INT(name, value, min, max, flags, flags2, description) \
    RegisterInt(&rdv.name, #name, value, min, max, flags, flags2, description);
#define GFX_DVAR_FLOAT(name, value, min, max, flags, flags2, description) \
    RegisterVector(&rdv.name, GFX_DVAR_TYPE_FLOAT, #name, value, 0.0f, 0.0f, 0.0f, min, max, flags, flags2, description);
#define GFX_DVAR_VEC(name, count, x, y, z, w, min, max, flags, flags2, description) \
    RegisterVector(&rdv.name, (GfxDvarType)(GFX_DVAR_TYPE_FLOAT + (count) - 1), #name, x, y, z, w, min, max, flags, flags2, description);
#define GFX_DVAR_COLOR(name, r, g, b, a, flags, flags2, description) \
    RegisterVector(&rdv.name, GFX_DVAR_TYPE_COLOR, #name, r, g, b, a, 0.0f, 1.0f, flags, flags2, description);
#define GFX_DVAR_STRING(name, value, flags, flags2, description) \
    RegisterString(&rdv.name, #name, value, flags, flags2, description);
#define GFX_DVAR_ENUM(name, names, value, flags, flags2, description) \
    R_RegisterEnumDvar(&rdv.name, #name, names, (int32_t)std::size(names), value, flags, flags2, description);
#include "r_dvar_list.inc"

    // Registered by other systems of the DLL, with these values.
    RegisterBool(&rdv.r_fullscreen, "r_fullscreen", true, 0x40, 0, "Display game full screen");
    RegisterInt(&rdv.vid_xpos, "vid_xpos", 3, -4096, 4096, 0, 0, "Game window horizontal position");
    RegisterInt(&rdv.vid_ypos, "vid_ypos", 22, -4096, 4096, 0, 0, "game window vertical position");
    RegisterBool(&rdv.r_smp_backend_allowed, "r_smp_backend_allowed", true, 0x10, 0,
        "Allow process renderer back end in a separate thread");
    RegisterBool(&rdv.wideScreen, "wideScreen", true, 0x40, 0,
        "True if the game video is running in 16x9 aspect, false if 4x3.");
}

} // namespace qos
