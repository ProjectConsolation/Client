#pragma once

// The renderer's dvars. Each is a plain struct here, so that the renderer can run without the engine;
// GfxHost::registerDvar connects it to the engine's dvar of the same name.

#include <cstdint>

namespace qos
{

// The DLL's dvar types.
enum GfxDvarType : uint8_t
{
    GFX_DVAR_TYPE_BOOL = 0,
    GFX_DVAR_TYPE_FLOAT = 1,
    GFX_DVAR_TYPE_FLOAT_2 = 2,
    GFX_DVAR_TYPE_FLOAT_3 = 3,
    GFX_DVAR_TYPE_FLOAT_4 = 4,
    GFX_DVAR_TYPE_INT = 5,
    GFX_DVAR_TYPE_ENUM = 6,
    GFX_DVAR_TYPE_STRING = 7,
    GFX_DVAR_TYPE_COLOR = 8, // 4 floats as registered; the engine's dvar keeps 4 bytes
};

union GfxDvarValue
{
    bool enabled;
    int32_t integer;
    float value;
    float vector[4];
    const char *string;
};

struct GfxDvar
{
    const char *name;
    const char *description;
    uint16_t flags;
    uint16_t flags2; // the DLL's second flag word, at dvar + 10
    GfxDvarType type;
    bool modified; // set by whoever changes current, cleared by the renderer
    int32_t enumCount;
    const char *const *enumNames;
    float floatMin;
    float floatMax;
    int32_t intMin;
    int32_t intMax;
    GfxDvarValue reset;
    // The engine keeps this up to date for a connected dvar.
    GfxDvarValue current;
};

struct GfxDvars
{
#define GFX_DVAR_BOOL(name, ...) GfxDvar name;
#define GFX_DVAR_INT(name, ...) GfxDvar name;
#define GFX_DVAR_FLOAT(name, ...) GfxDvar name;
#define GFX_DVAR_VEC(name, ...) GfxDvar name;
#define GFX_DVAR_COLOR(name, ...) GfxDvar name;
#define GFX_DVAR_STRING(name, ...) GfxDvar name;
#define GFX_DVAR_ENUM(name, ...) GfxDvar name;
#include "r_dvar_list.inc"
#undef GFX_DVAR_BOOL
#undef GFX_DVAR_INT
#undef GFX_DVAR_FLOAT
#undef GFX_DVAR_VEC
#undef GFX_DVAR_COLOR
#undef GFX_DVAR_STRING
#undef GFX_DVAR_ENUM

    // Registered when the adapter is known (0x103BE330, 0x103BE750).
    GfxDvar r_mode;
    GfxDvar r_displayRefresh;
    GfxDvar r_rendererPreference;
    GfxDvar r_rendererInUse;

    // Owned by other systems of the DLL, used by the renderer.
    GfxDvar r_fullscreen;          // main window
    GfxDvar vid_xpos;              // main window
    GfxDvar vid_ypos;              // main window
    GfxDvar r_smp_backend_allowed; // 0x103F9900
    GfxDvar wideScreen;            // 0x103F6920
};

extern GfxDvars rdv;

void R_RegisterDvars();
// For dvars whose values are only known at run time. names must stay valid.
void R_RegisterEnumDvar(GfxDvar *dvar, const char *name, const char *const *names, int32_t count, int32_t value,
    uint16_t flags, uint16_t flags2, const char *description);
const char *R_GetEnumDvarString(const GfxDvar &dvar);
// Changes a dvar from the renderer and tells the engine.
void R_SetDvarBool(GfxDvar *dvar, bool value);
void R_SetDvarInt(GfxDvar *dvar, int32_t value);
// True once after each change.
bool R_CheckDvarModified(GfxDvar *dvar);

} // namespace qos
