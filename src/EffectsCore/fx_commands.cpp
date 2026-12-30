// The commands fxSetTestPosition and fxTest.

#include "fx_system.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

// 0x1148FD40
struct FxTestInfo
{
    char name[64];
    float origin[3];
    int32_t msecLastPlayed;
    int32_t msecRestart; // the DLL stores it and never plays the effect again
};
static FxTestInfo fx_test;

template <typename... Args>
static void FX_Printf(const char *format, Args... args)
{
    if (!fx_hooks.print)
        return;
    char text[256];
    snprintf(text, sizeof(text), format, args...);
    fx_hooks.print(text);
}

// jb_mp_s: 0x102A0D90
void CG_FxSetTestPosition(const FxTestView &view)
{
    for (int32_t i = 0; i < 3; ++i)
        fx_test.origin[i] = view.forward[i] * 100.0f + view.origin[i];
    FX_Printf("\n\nFX Testing position set to: (%f, %f, %f)\n\n", fx_test.origin[0], fx_test.origin[1],
        fx_test.origin[2]);
}

// jb_mp_s: 0x102A1140
static void CG_PlayTestFx(int32_t msecNow)
{
    static constexpr float axis[3][3] = { { 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } };
    if (const FxEffectDef *def = FX_Register(fx_test.name))
        FX_PlayOrientedEffect(def, msecNow, fx_test.origin, axis);
    fx_test.msecLastPlayed = msecNow;
}

// jb_mp_s: 0x102A1690
void CG_FxTest(const FxTestView &view, int32_t argc, const char *const *argv)
{
    if (argc < 2)
        FX_Printf("Must supply filename from base path.  Optional restart time.\n");
    snprintf(fx_test.name, sizeof(fx_test.name), "%s", argc > 1 ? argv[1] : "");
    if (!strncmp(fx_test.name, "fx/", 3))
    {
        FX_Printf("Fx path [%s] must not inclue \"fx/\" \n", fx_test.name);
        return;
    }
    FX_Printf("Spawning Fx %s\n", fx_test.name);
    CG_PlayTestFx(view.msecNow);
    fx_test.msecRestart = argc == 3 ? (int32_t)(atof(argv[2]) * 1000.0) : 0;
}

} // namespace qos
