#include "r_connect.h"
#include "universal/snap_float.h"

#include <EffectsCore/fx_draw.h>
#include <EffectsCore/fx_system.h>
#include <cgame/cg_connect.h>
#include <cgame/cg_local.h>
#include <client/cl_public.h>
#include <client/cl_scrn.h>
#include <database/db_connect.h>
#include <database/db_consolation.h>
#include <database/zone/zone_registry.h>
#include <gfx_d3d/r_assets.h>
#include <gfx_d3d/r_gfx.h>
#include <gfx_d3d/r_host.h>
#include <gfx_d3d/r_image_override.h>
#include <gfx_d3d/r_init.h>
#include <gfx_d3d/r_perf.h>
#include <gfx_d3d/r_screenshot.h>
#include <gfx_d3d/scene/r_scene.h>
#include <qcommon/cm_public.h>
#include <qcommon/cm_world.h>
#include <gfx_d3d/r_cinematic.h>
#include <qcommon/com_base.h>
#include <qcommon/com_errors.h>
#include <qcommon/com_playerprofile.h>
#include <qcommon/qcommon.h>
#include <stringed/stringed_hooks.h>
#include <ui/scaleform/sf_connect.h>
#include <universal/com_files.h>
#include <win32/win_library.h>
#include <win32/win_localize.h>
#include <win32/win_window.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

static bool s_isAlwaysWindowed; // -windowed

// ---- dvars ----

struct GfxDvarLink
{
    GfxDvar *dvar;
    dvar_s *engine;
};
static std::vector<GfxDvarLink> s_gfxDvars;
static std::deque<std::vector<const char *>> s_enumLists;

static void ReadGfxDvar(const GfxDvarLink &link)
{
    base::DvarValue value;
    base::Dvar_Read(link.engine, &value);
    GfxDvarValue &current = link.dvar->current;
    switch (link.dvar->type)
    {
    case GFX_DVAR_TYPE_BOOL: current.enabled = value.enabled; break;
    case GFX_DVAR_TYPE_INT:
    case GFX_DVAR_TYPE_ENUM: current.integer = value.integer; break;
    case GFX_DVAR_TYPE_STRING: current.string = value.string; break;
    case GFX_DVAR_TYPE_FLOAT: current.value = value.vector[0]; break;
    default: memcpy(current.vector, value.vector, sizeof(current.vector)); break;
    }
}

static void RegisterGfxDvar(GfxDvar *dvar)
{
    base::DvarDef def;
    def.name = dvar->name;
    def.type = (base::DvarType)dvar->type;
    def.flags = dvar->flags;
    def.configFlags = dvar->flags2;
    def.description = dvar->description;
    def.floatMin = dvar->floatMin;
    def.floatMax = dvar->floatMax;
    def.intMin = dvar->intMin;
    def.intMax = dvar->intMax;
    switch (dvar->type)
    {
    case GFX_DVAR_TYPE_BOOL: def.reset.enabled = dvar->reset.enabled; break;
    case GFX_DVAR_TYPE_INT: def.reset.integer = dvar->reset.integer; break;
    case GFX_DVAR_TYPE_ENUM:
    {
        def.reset.integer = dvar->reset.integer;
        std::vector<const char *> &names = s_enumLists.emplace_back(dvar->enumNames, dvar->enumNames + dvar->enumCount);
        names.push_back(nullptr);
        def.enumNames = names.data();
        break;
    }
    case GFX_DVAR_TYPE_STRING: def.reset.string = dvar->reset.string; break;
    case GFX_DVAR_TYPE_FLOAT: def.reset.vector[0] = dvar->reset.value; break;
    default: memcpy(def.reset.vector, dvar->reset.vector, sizeof(def.reset.vector)); break;
    }
    const GfxDvarLink link = { dvar, base::Dvar_Register(def) };
    ReadGfxDvar(link);
    s_gfxDvars.push_back(link);
}

static void GfxDvarChanged(GfxDvar *dvar)
{
    for (const GfxDvarLink &link : s_gfxDvars)
    {
        if (link.dvar != dvar)
            continue;
        base::DvarValue value;
        value.enabled = dvar->current.enabled;
        value.integer = dvar->current.integer;
        if (dvar->type == GFX_DVAR_TYPE_STRING)
            value.string = dvar->current.string;
        else if (dvar->type == GFX_DVAR_TYPE_FLOAT)
            value.vector[0] = dvar->current.value;
        else if (dvar->type != GFX_DVAR_TYPE_BOOL && dvar->type != GFX_DVAR_TYPE_INT && dvar->type != GFX_DVAR_TYPE_ENUM)
            memcpy(value.vector, dvar->current.vector, sizeof(value.vector));
        base::Dvar_Write(link.engine, value);
        return;
    }
}

void R_UpdateDvars()
{
    for (const GfxDvarLink &link : s_gfxDvars)
    {
        if (!base::Dvar_TakeModified(link.engine))
            continue;
        ReadGfxDvar(link);
        link.dvar->modified = true;
    }
}

// ---- the host ----

// The size of the desktop, or else of the same shape and with the nearest height. Null when gfxConfig.cfg has set one.
// jb_mp_s: 0x103BE578, 0x103F5F90
static const char *RecommendedMode()
{
    const dvar_s *wasExecuted = base::Dvar_Find("gfxConfigWasExecuted");
    base::DvarValue value;
    base::Dvar_Read(wasExecuted, &value);
    if (value.enabled)
        return nullptr;
    value.enabled = true;
    base::Dvar_Write((dvar_s *)wasExecuted, value);
    // SUQOS: DEVIATION - a window keeps the size it was asked for.
    if (g_gfxHost.allowWindowed)
        return nullptr;

    DEVMODEA desktop{};
    desktop.dmSize = sizeof(desktop);
    EnumDisplaySettingsA(nullptr, ENUM_REGISTRY_SETTINGS, &desktop);
    const int32_t desktopHeight = (int32_t)desktop.dmPelsHeight;
    const auto shape = [](int32_t width, int32_t height) { return SnapFloatToInt((float)height * 16.0f / (float)width); };
    const int32_t desktopShape = shape((int32_t)desktop.dmPelsWidth, desktopHeight);
    const char *best = nullptr;
    int32_t bestHeight = 0;
    for (const char *const *name = dx.resolutionNameTable; *name; ++name)
    {
        int32_t width, height;
        if (sscanf_s(*name, "%ix%i", &width, &height) != 2)
            continue;
        if (height == desktopHeight && width == (int32_t)desktop.dmPelsWidth)
            return *name;
        if (shape(width, height) == desktopShape
            && (!best || std::abs(height - desktopHeight) < std::abs(bestHeight - desktopHeight)))
        {
            best = *name;
            bestHeight = height;
        }
    }
    return best;
}

static const char *UnpackBinkLibrary()
{
    static std::string path;
    if (path.empty())
        path = Win_UnpackLibrary("BINK2W64", "bink2w64.dll");
    return path.c_str();
}

static void ConnectCinematics()
{
    CinematicHost host;
    host.gameFolder = base::GameFolder;
    host.languageFolder = base::LanguageFolder;
    host.languageIndex = [] { return (int32_t)Win_GetLocalizationLanguage(); };
    host.volume = [] { return (float)base::Dvar_Number("snd_volume"); };
    host.binkLibrary = UnpackBinkLibrary;
    static const dvar_s *s_menuWineTint;
    s_menuWineTint = ::Dvar_RegisterBool("ui_menuWineTint", true, DVAR_ARCHIVE,
        "Wine red background of the menus; only with the files of Project Consolation");
    host.tintsMenuVideo = [] {
        return s_menuWineTint->current.enabled && DB_UsesConsolation() && CL_GetConnectionState() != CA_ACTIVE;
    };
    R_Cinematic_SetHost(host);
}

// ---- vid_restart and the resolutions of the Client mod ----

// SUQOS: DEVIATION - the stock game is always full screen. With the Client mod r_fullscreen and r_borderless decide, else
// win_windowed.
static void UpdateWindowSettings()
{
    bool isWindowed;
    if (DB_UsesConsolation())
        isWindowed = !::Dvar_RegisterBool("r_fullscreen", true, DVAR_ROM, "Display game full screen")->current.enabled;
    else
    {
        const dvar_t *const windowed = ::Dvar_RegisterBool("win_windowed", false, DVAR_ARCHIVE | DVAR_LATCH,
            "Run the game in a window; needs vid_restart. The size is r_mode");
        ::Dvar_AddConfigFlags(windowed, DVAR_CONFIG_MACHINE);
        isWindowed = windowed->current.enabled;
    }
    g_gfxHost.allowWindowed = s_isAlwaysWindowed || isWindowed;
    const dvar_t *const borderless = ::Dvar_RegisterBool("r_borderless", false, DVAR_ARCHIVE, "Do not use a border in windowed mode");
    ::Dvar_AddConfigFlags(borderless, DVAR_CONFIG_MACHINE);
    g_gfxHost.borderless = !s_isAlwaysWindowed && borderless->current.enabled;
}

static void VidRestart_f()
{
    for (const char *name : { "r_fullscreen", "win_windowed" })
        if (const dvar_s *const dvar = ::Dvar_FindVar(name); dvar && ::Dvar_HasLatchedValue(dvar))
            ::Dvar_SetVariant((dvar_s *)dvar, dvar->latched, DVAR_SOURCE_INTERNAL);
    UpdateWindowSettings();
    for (const GfxDvarLink &link : s_gfxDvars)
        if (::Dvar_HasLatchedValue(link.engine))
            ::Dvar_SetVariant(link.engine, link.engine->latched, DVAR_SOURCE_INTERNAL);
    R_UpdateDvars();
    R_RestartVideo();
    SCR_SetupViewport();
}

static const dvar_s *s_customAspectEnable;
static const dvar_s *s_customAspect;

static float AdjustAspectRatio(float automatic, float stock)
{
    if (s_customAspectEnable->current.enabled)
        return s_customAspect->current.value;
    // The stock game takes everything that is wider for 16:9.
    return rdv.r_aspectRatio.current.integer == 0 && automatic > 16.0f / 9.0f ? automatic : stock;
}

static void SetCustomResolution_f()
{
    int32_t width = 0, height = 0;
    char rest;
    const bool isValid = base::Command_ArgCount() == 2
        && sscanf_s(base::Command_Arg(1), "%ix%i%c", &width, &height, &rest, 1) == 2 && width > 0 && width <= 16384
        && height > 0 && height <= 16384 && (float)width / (float)height >= 1.333f && (float)width / (float)height <= 7.0f;
    if (!isValid)
    {
        base::Print(0, "setcustomres <width>x<height>: from 4:3 to 63:9, for example 3440x1440\n");
        return;
    }
    char text[128];
    snprintf(text, sizeof(text), "seta r_customMode %ix%i; seta r_aspectRatioCustomEnable 1; seta r_aspectRatioCustom %f; vid_restart\n",
        width, height, (float)width / (float)height);
    base::Command_AddText(text);
}

static void GfxInfo_f()
{
    base::Print(0, "gfxinfo: D3D9, anti-aliasing: r_aaSamples %s, used %i, quality %u, depth format %u\n",
        base::Dvar_Text("r_aaSamples"), std::max<int32_t>(dx.multiSampleType, 1), dx.multiSampleQuality, dx.depthStencilFormat);
    base::Print(0, "gfxinfo: anisotropic filter: r_texFilterAnisoMin %s, r_texFilterAnisoMax %s\n",
        base::Dvar_Text("r_texFilterAnisoMin"), base::Dvar_Text("r_texFilterAnisoMax"));
}

static void VideoInfo_f()
{
    for (const char *name : { "r_fullscreen", "r_vsync", "com_maxfps" })
        base::Print(0, "%s: %s%s%s\n", name, base::Dvar_Text(name), base::Dvar_LatchedText(name).empty() ? "" : ", latched: ",
            base::Dvar_LatchedText(name).c_str());
    base::Print(0, "display %ux%u, scene %ux%u, %s, %u Hz\n", vidConfig.displayWidth, vidConfig.displayHeight,
        vidConfig.sceneWidth, vidConfig.sceneHeight, vidConfig.isFullscreen ? "fullscreen" : "windowed", vidConfig.displayFrequency);
    if (base::Dvar_Number("r_vsync") != 0)
        base::Print(0, "VSync can hold the frame rate at the refresh rate of the display. r_vsync 0; vid_restart turns it off.\n");
}

// The sun of the map as the dvars have it, as a file for the map compiler. jb_mp_s: 0x10370D50, 0x10370CD0
static void SaveSun_f()
{
    // jb_mp_s: 0x1055D768
    static const char *const names[] = { "r_sunsprite_shader", "r_sunsprite_size", "r_sunflare_shader", "r_sunflare_min_size",
        "r_sunflare_min_angle", "r_sunflare_max_size", "r_sunflare_max_angle", "r_sunflare_max_alpha", "r_sunflare_fadein",
        "r_sunflare_fadeout", "r_sunblind_min_angle", "r_sunblind_max_angle", "r_sunblind_max_darken", "r_sunblind_fadein",
        "r_sunblind_fadeout", "r_sunglare_min_angle", "r_sunglare_max_angle", "r_sunglare_max_lighten", "r_sunglare_fadein",
        "r_sunglare_fadeout", "r_sun_fx_position" };
    constexpr size_t MAX_SIZE = 0x2000;
    if (base::Command_ArgCount() != 2)
    {
        base::Print(8, "USAGE: r_savesun <sunname>\n  sunname must not have an extension\n");
        return;
    }
    std::string text;
    for (const char *name : names)
        text += std::string(name) + " \"" + base::Dvar_Text(name) + "\"\n";
    if (text.size() > MAX_SIZE)
        return;
    const std::string path = std::string("sun/") + base::Command_Arg(1) + ".sun";
    FS_WriteFileToLocation(path.c_str(), FS_LOCATION_GAME, text.data(), (uint32_t)text.size());
}

static void UltrawideInfo_f()
{
    base::Print(0, "dumpultrawide: enabled=%d custom=%.6f display=%ux%u scene=%ux%u window=%.6f displayPixel=%.6f scenePixel=%.6f\n",
        s_customAspectEnable->current.enabled, s_customAspect->current.value, vidConfig.displayWidth, vidConfig.displayHeight,
        vidConfig.sceneWidth, vidConfig.sceneHeight, vidConfig.aspectRatioWindow, vidConfig.aspectRatioDisplayPixel,
        vidConfig.aspectRatioScenePixel);
}

static void ConnectVideoCommands()
{
    base::Command_Add("r_savesun", SaveSun_f);
    base::Command_Add("vid_restart", VidRestart_f);
    base::Command_Add("imagelist", [] { R_ImageList_f(base::Command_ArgCount() == 2 && !_stricmp(base::Command_Arg(1), "all")); });
    R_AddScreenshotCommands();
    if (!DB_UsesConsolation())
        return;
    R_InitImageOverrides(std::string(base::GameFolder()) + "/consolation");
    base::Command_Add("gfxinfo", GfxInfo_f);
    base::Command_Add("gfxperf", R_Perf_f);
    base::Command_Add("dumpultrawide", UltrawideInfo_f);
    base::Command_Add("videoInfo", VideoInfo_f);
    s_customAspectEnable = ::Dvar_RegisterBool("r_aspectRatioCustomEnable", false, DVAR_ARCHIVE,
        "Use r_aspectRatioCustom; needs vid_restart");
    s_customAspect = ::Dvar_RegisterFloat("r_aspectRatioCustom", 16.0f / 9.0f, 4.0f / 3.0f, 7.0f, DVAR_ARCHIVE,
        "Width of the screen divided by its height; needs vid_restart");
    base::Command_Add("setcustomres", SetCustomResolution_f);
    base::Command_Add("clearcustomres", [] {
        base::Command_AddText("seta r_customMode disabled; seta r_aspectRatioCustomEnable 0; vid_restart\n");
    });
}

void R_ConnectHost(bool alwaysWindowed)
{
    R_ConnectAssets();
    ConnectVideoCommands();
    ConnectCinematics();
    s_isAlwaysWindowed = alwaysWindowed;
    GfxHost host;
    host.print = [](int32_t channel, const char *text) { base::Print(channel, "%s", text); };
    host.printWarning = [](int32_t channel, const char *text) { base::PrintWarning(channel, "%s", text); };
    host.error = [](GfxErrorCode code, const char *text) {
        if (code == GFX_ERR_FATAL)
            throw FatalError(text);
        throw std::runtime_error(text);
    };
    host.fatalInitError = [](const char *title, const char *body) {
        throw FatalError(std::string(title) + "\n" + body);
    };
    host.localizeRef = base::LocalizeRef;
    host.decodeLetter = SEH_DecodeLetter;
    host.registerDvar = RegisterGfxDvar;
    host.dvarChanged = GfxDvarChanged;
    host.loadGraphicsAssets = DB_LoadGraphicsZones;
    host.getRecommendedMode = RecommendedMode;
    host.getSystemMemoryMB = base::SystemMemoryMB;
    host.getRealTime = base::Milliseconds;
    host.pumpMessages = Win_PumpMessages;
    host.windowProc = Win_WindowProc;
    host.instance = Win_GetInstance();
    host.windowTitle = "SUQOS: Consolation"; // SUQOS: DEVIATION - its own name
    if (DB_UsesConsolation())
        host.adjustAspectRatio = AdjustAspectRatio;
    SF_ConnectHost(&host);
    host.draw3D = RB_Draw3D;
    static void (*releaseMovieObjects)();
    releaseMovieObjects = host.releaseDeviceObjects; // from SF_ConnectHost
    host.releaseDeviceObjects = [] {
        releaseMovieObjects();
        R_ReleaseSceneDeviceObjects();
    };
    host.createDeviceObjects = [](IDirect3DDevice9 *) { R_CreateSceneDeviceObjects(); };
    R_SetHost(host);
    UpdateWindowSettings();

    g_sceneHost.calcPose = CG_CalcScenePose;
    g_sceneHost.getMarkEntity = [](uint32_t entnum, GfxSceneHost::MarkEntity *out) {
        centity_t &cent = cg_entities[entnum];
        if (!cent.nextValid)
            return false;
        *out = { CG_GetClientDObj((int32_t)entnum), &cent.pose, cent.pose.origin };
        return out->obj != nullptr;
    };
    g_sceneHost.isLowQuality = [] { return base::Dvar_Number("sf_bx_alt_vid_quality") != 0.0; };
    g_sceneHost.generateEffects = [] {
        FxGenerateVertsCmd cmd{};
        FX_FillGenerateVertsCmd(&cmd);
        FX_GenerateVerts(&cmd);
    };
    g_sceneHost.lightGridSightTrace = [](const float *start, const float *end) {
        static const float zero[3] = {};
        return CM_BoxSightTrace(0, start, end, zero, zero, 0, 0x2001) == 0;
    };
}

} // namespace qos
