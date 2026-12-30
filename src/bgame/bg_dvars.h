#pragma once

// The dvars of the shared game code. Each is a plain struct here, so that the code can run without the engine;
// BGDvarHooks connects it to the engine's dvar of the same name.

#include <cstdint>

namespace qos
{

enum BGDvarType : uint8_t
{
    BG_DVAR_TYPE_BOOL,
    BG_DVAR_TYPE_INT,
    BG_DVAR_TYPE_FLOAT,
    BG_DVAR_TYPE_VEC, // count floats
    BG_DVAR_TYPE_STRING,
    BG_DVAR_TYPE_ENUM, // integer is the index into enumNames
};

struct BGDvar
{
    const char *name;
    const char *description;
    uint32_t flags; // the DLL's, see docs/DVARS.md
    BGDvarType type;
    int32_t count;
    const char *const *enumNames;
    int32_t intMin;
    int32_t intMax;
    float floatMin;
    float floatMax;
    // The engine keeps the value up to date. A string must stay valid until it is replaced.
    union
    {
        bool enabled;
        int32_t integer;
        float value;
        float vector[4];
        const char *string;
    };
};

struct BGDvars
{
#define BG_DVAR_BOOL(name, ...) BGDvar name;
#define BG_DVAR_INT(name, ...) BGDvar name;
#define BG_DVAR_FLOAT(name, ...) BGDvar name;
#define BG_DVAR_VEC(name, ...) BGDvar name;
#define BG_DVAR_STRING(name, ...) BGDvar name;
#define BG_DVAR_ENUM(name, ...) BGDvar name;
#include "bg_dvar_list.inc"
#include "bg_dvar_list_mod.inc"
#undef BG_DVAR_BOOL
#undef BG_DVAR_INT
#undef BG_DVAR_FLOAT
#undef BG_DVAR_VEC
#undef BG_DVAR_STRING
#undef BG_DVAR_ENUM
};
extern BGDvars bgv;

struct BGDvarHooks
{
    // Registers the dvar with the engine, which writes the current value into it now and after every change.
    void (*registerDvar)(BGDvar *dvar) = nullptr;
};

// Sets every dvar to its default and registers it. Jump_RegisterDvars, BG_RegisterDvars, MoveBody_RegisterDvars,
// Traversal_RegisterDvars and Cover_RegisterDvars of the DLL in one.
void BG_RegisterDvars(const BGDvarHooks &hooks);
BGDvar *BG_FindDvar(const char *name); // null: not one of these

} // namespace qos
