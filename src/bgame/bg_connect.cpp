#include "bg_connect.h"

#include <bgame/bg_dvars.h>
#include <bgame/bg_public.h>
#include <bgame/bg_weapons.h>
#include <cgame/cg_connect.h>
#include <bgame/bg_playertypes.h>
#include <database/db_consolation.h>
#include <qcommon/com_dvarwatch.h>

#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>

namespace qos
{

void BG_RegisterEngineDvar(BGDvar *dvar)
{
    base::DvarDef def;
    def.name = dvar->name;
    def.description = dvar->description ? dvar->description : "";
    def.flags = dvar->flags & 0xFFFF;
    def.intMin = dvar->intMin;
    def.intMax = dvar->intMax;
    def.floatMin = dvar->floatMin;
    def.floatMax = dvar->floatMax;
    switch (dvar->type)
    {
    case BG_DVAR_TYPE_BOOL:
        def.type = base::DvarType::Bool;
        def.reset.enabled = dvar->enabled;
        base::Dvar_Watch(def, [dvar](const base::DvarValue &value) { dvar->enabled = value.enabled; });
        break;
    case BG_DVAR_TYPE_INT:
        def.type = base::DvarType::Int;
        def.reset.integer = dvar->integer;
        base::Dvar_Watch(def, [dvar](const base::DvarValue &value) { dvar->integer = value.integer; });
        break;
    case BG_DVAR_TYPE_ENUM:
        def.type = base::DvarType::Enum;
        def.reset.integer = dvar->integer;
        def.enumNames = dvar->enumNames;
        base::Dvar_Watch(def, [dvar](const base::DvarValue &value) { dvar->integer = value.integer; });
        break;
    case BG_DVAR_TYPE_FLOAT:
        def.type = base::DvarType::Float;
        def.reset.vector[0] = dvar->value;
        base::Dvar_Watch(def, [dvar](const base::DvarValue &value) { dvar->value = value.vector[0]; });
        break;
    case BG_DVAR_TYPE_VEC:
        def.type = (base::DvarType)dvar->count;
        memcpy(def.reset.vector, dvar->vector, sizeof(def.reset.vector));
        base::Dvar_Watch(def, [dvar](const base::DvarValue &value) { memcpy(dvar->vector, value.vector, sizeof(float) * dvar->count); });
        break;
    case BG_DVAR_TYPE_STRING:
    {
        def.type = base::DvarType::String;
        def.reset.string = dvar->string ? dvar->string : "";
        std::string *text = new std::string(); // as long as the dvar: for ever
        base::Dvar_Watch(def, [dvar, text](const base::DvarValue &value) {
            *text = value.string ? value.string : "";
            dvar->string = text->c_str();
        });
        break;
    }
    }
}

// SUQOS: DEVIATION - Client mod: sets all movement dvars at once. 0 stock, 1 like Call of Duty 4.
static int32_t bg_movementMode;

static void BG_RegisterMovementMode()
{
    static const char *const names[] = { "stock", "iw3", nullptr };
    base::DvarDef def;
    def.name = "pm_movement_mode";
    def.type = base::DvarType::Enum;
    def.enumNames = names;
    def.flags = 0x8;
    def.description = "Movement preset: stock or iw3";
    base::Dvar_Watch(def, [](const base::DvarValue &value) { bg_movementMode = value.integer; });
}

void BG_UpdateMovementMode(bool isRemoteClient)
{
    struct MovementPreset
    {
        const char *name;
        const char *iw3;
    };
    static constexpr MovementPreset presets[] = {
        { "pm_adsStopsSprint", "1" },
        { "pm_adsExitOnDamage", "0" },
        { "pm_allowProne", "1" },
        { "pm_allowCover", "0" },
        { "pm_mantleFirstPerson", "1" },
        { "pm_climbFirstPerson", "1" },
        { "pm_airborneBobScale", "0" },
    };
    static int32_t s_applied = 0; // the defaults are the stock preset
    if (isRemoteClient || bg_movementMode == s_applied)
        return; // the server's dvars rule
    s_applied = bg_movementMode;
    for (const MovementPreset &preset : presets)
        base::Dvar_SetText(preset.name, s_applied ? preset.iw3 : base::Dvar_DefaultText(preset.name).c_str());
}

void BG_ConnectHooks()
{
    BG_RegisterMovementMode();
    BGDvarHooks movement;
    movement.registerDvar = BG_RegisterEngineDvar;
    BG_RegisterDvars(movement);
    bg_usesConsolation = DB_UsesConsolation();

    BGHooks hooks;
    hooks.error = [](const char *text) { throw std::runtime_error(text); };
    hooks.print = [](int32_t channel, const char *text) { base::Print(channel, "%s", text); };
    hooks.dprint = [](int32_t channel, const char *text) {
        if (base::Dvar_Number("developer"))
            base::Print(channel, "%s", text);
    };
    BG_SetHooks(hooks);
    PmoveHandler client{};
    client.trace = CG_WorldTrace;
    BG_SetPmoveHandler(PMOVE_HANDLER_CLIENT, client);
}

} // namespace qos
