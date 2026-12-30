// The fx_* dvars.

#include "fx_system.h"

namespace qos
{

FxDvars fx_dvars;

constexpr uint32_t FX_DVAR_ARCHIVE = 0x1;
constexpr uint32_t FX_DVAR_CHEAT = 0x80;

const FxDvarDef fx_dvarDefs[FX_DVAR_COUNT] = {
    { "fx_enable", "Toggles all effects processing", FX_DVAR_CHEAT, &fx_dvars.enable, nullptr, 1.0f },
    { "fx_draw", "Toggles drawing of effects after processing", FX_DVAR_CHEAT, &fx_dvars.draw, nullptr, 1.0f },
    { "fx_draw_sprite_effect", "Toggles drawing of sprite portion of effects", FX_DVAR_CHEAT,
        &fx_dvars.drawSpriteEffect, nullptr, 1.0f },
    { "fx_draw_nonsprite_effect", "Toggles drawing of nonsprite portion of effects", FX_DVAR_CHEAT,
        &fx_dvars.drawNonSpriteEffect, nullptr, 1.0f },
    { "fx_draw_trails_effect", "Toggles drawing of effect trails", FX_DVAR_CHEAT, &fx_dvars.drawTrailsEffect, nullptr,
        1.0f },
    { "fx_cull", "Toggles culling of effects on the CPU", 0, &fx_dvars.cull, nullptr, 1.0f },
    { "fx_marks", "Toggles whether bullet hits leave marks", FX_DVAR_ARCHIVE, &fx_dvars.marks, nullptr, 1.0f },
    { "fx_marks_smodels", "Toggles whether bullet hits leave marks on static models", FX_DVAR_ARCHIVE,
        &fx_dvars.marksSmodels, nullptr, 1.0f },
    { "fx_marks_ents", "Toggles whether bullet hits leave marks on entities", FX_DVAR_ARCHIVE, &fx_dvars.marksEnts,
        nullptr, 1.0f },
    { "fx_freeze", "Freeze effects", FX_DVAR_CHEAT, &fx_dvars.freeze, nullptr, 0.0f },
    { "fx_debugBolt", "Debug effects bolt", FX_DVAR_CHEAT, nullptr, &fx_dvars.debugBolt, 0.0f, 0.0f, 100.0f },
    { "fx_count", "Debug effects count", FX_DVAR_CHEAT, &fx_dvars.count, nullptr, 0.0f },
    { "fx_visMinTraceDist", "Minimum visibility trace size", FX_DVAR_CHEAT, nullptr, &fx_dvars.visMinTraceDist, 80.0f,
        0.0f, 1000.0f },
    { "fx_profile", "Turn on FX profiling", FX_DVAR_CHEAT, &fx_dvars.profile, nullptr, 0.0f },
    { "fx_drawClouds", "Toggles the drawing of particle clouds", FX_DVAR_CHEAT, &fx_dvars.drawClouds, nullptr, 1.0f },
};

// jb_mp_s: 0x1045A0D0
void FX_RegisterDvars()
{
    for (const FxDvarDef &def : fx_dvarDefs)
    {
        if (def.boolValue)
            *def.boolValue = def.reset != 0.0f;
        else
            *def.floatValue = def.reset;
        if (fx_hooks.registerDvar)
            fx_hooks.registerDvar(def);
    }
}

} // namespace qos
