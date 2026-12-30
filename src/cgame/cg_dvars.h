#pragma once

// The dvars of the client game, and those of other systems that it reads. Each is a plain struct, so that the client
// game can run alone (cgame_check.cpp); cgi.registerDvar connects it to the engine's dvar of the same name.

#include <cstdint>

namespace qos
{

enum CgDvarType : uint8_t
{
    CG_DVAR_TYPE_BOOL,
    CG_DVAR_TYPE_INT,
    CG_DVAR_TYPE_FLOAT,
    CG_DVAR_TYPE_VEC,   // count floats
    CG_DVAR_TYPE_COLOR, // 4 floats as registered; the engine's dvar keeps 4 bytes
    CG_DVAR_TYPE_STRING,
    CG_DVAR_TYPE_ENUM,  // integer is the index into enumNames
};

struct CgDvar
{
    const char *name;
    const char *description;
    uint16_t flags;  // as in docs/DVARS.md
    uint16_t flags2; // the DLL's second flag word
    CgDvarType type;
    bool owned; // registered by the client game; the others are only read
    int32_t count;
    const char *enumNames; // separated by '|'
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

struct CgDvars
{
#define CG_DVAR_BOOL(name, ...) CgDvar name;
#define CG_DVAR_INT(name, ...) CgDvar name;
#define CG_DVAR_FLOAT(name, ...) CgDvar name;
#define CG_DVAR_VEC(name, ...) CgDvar name;
#define CG_DVAR_COLOR(name, ...) CgDvar name;
#define CG_DVAR_STRING(name, ...) CgDvar name;
#define CG_DVAR_ENUM(name, ...) CgDvar name;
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
extern CgDvars cgv;

// Sets every dvar to its default and gives it to the engine. CG_RegisterDvars, CG_CompassRegisterDvars,
// CG_AmmoCounterRegisterDvars, CG_OffhandRegisterDvars, CG_RegisterVisionSetsDvars, CG_VehRegisterDvars,
// CG_RegisterScoreboardDvars, CG_AntiBurnInHUD_RegisterDvars, CustomCamera_RegisterDvars and CG_WaterFx_RegisterDvars
// of the DLL in one.
void CG_RegisterDvars();
// cg_thirdPerson: 0, 1 or, with the Client mod, CAMERA_CLASSIC
constexpr int32_t CAMERA_CLASSIC = 2;
int32_t CG_GetThirdPersonMode();
CgDvar *CG_FindDvar(const char *name); // null: the client game does not know it
int32_t CG_GetDvarCount();
CgDvar *CG_GetDvar(int32_t index);

} // namespace qos
