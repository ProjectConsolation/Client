#include "r_init.h"

#include "r_cinematic.h"
#include "r_caps.h"
#include "rb_backend.h"
#include "rb_tess.h"

#include "database/zone/zone_registry.h"
#include "universal/snap_float.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <utility>
#include <vector>

namespace qos
{

DxGlobals dx;
vidConfig_t vidConfig;
GfxMetrics gfxMetrics;
GfxConfiguration gfxCfg;
std::recursive_mutex g_dxDeviceLock;

static bool s_registered; // 0x10E271E9
static HWND s_window;     // 0x11A7622C

constexpr const char *WINDOW_CLASS = "JB_MP";
constexpr int32_t RETRY_COUNT = 20;
constexpr DWORD RETRY_DELAY = 100;

bool R_IsRegistered()
{
    return s_registered;
}

bool R_IsDeviceLost()
{
    return dx.deviceLost;
}

HWND R_GetWindow()
{
    return s_window;
}

void R_StoreGpuSyncOption()
{
    dx.gpuSync = rdv.r_multiGpu.current.enabled ? GPU_SYNC_OFF : rdv.r_gpuSync.current.integer;
}

// ---- gamma ----

// The ramp is always linear: r_gamma works in the shaders. jb_mp_s: 0x103BCEF0, 0x103B3370
void R_SetColorMappings()
{
    if (!vidConfig.deviceSupportsGamma)
        return;
    D3DGAMMARAMP ramp;
    for (int32_t i = 0; i < 256; ++i)
        ramp.red[i] = ramp.green[i] = ramp.blue[i] = (WORD)((double)((float)i / 255.0f) * 65535.0);
    dx.device->SetGammaRamp(dx.targetWindowIndex, D3DSGR_NO_CALIBRATION, &ramp);
}

// jb_mp_s: 0x103BCE40
void R_GammaCorrect(uint8_t *buffer, int32_t bufferSize)
{
    for (int32_t i = 0; i < bufferSize; ++i)
    {
        const uint32_t entry = (uint32_t)((double)((float)buffer[i] / 255.0f) * 65535.0);
        buffer[i] = (uint8_t)(255 * entry / 0xFFFF);
    }
}

// ---- adapter and modes ----

struct MonitorSearch
{
    int32_t countdown;
    HMONITOR monitor;
};

// jb_mp_s: 0x103BC8F0
static BOOL CALLBACK R_MonitorEnumCallback(HMONITOR monitor, HDC, LPRECT, LPARAM data)
{
    MonitorSearch *search = (MonitorSearch *)data;
    if (search->countdown-- != 1)
        return TRUE;
    search->monitor = monitor;
    return FALSE;
}

// jb_mp_s: 0x103BD2F0
static HMONITOR R_ChooseMonitor()
{
    if (rdv.r_fullscreen.current.enabled)
    {
        MonitorSearch search = { rdv.r_monitor.current.integer, nullptr };
        EnumDisplayMonitors(nullptr, nullptr, R_MonitorEnumCallback, (LPARAM)&search);
        if (search.monitor)
            return search.monitor;
    }
    const POINT point = { rdv.vid_xpos.current.integer, rdv.vid_ypos.current.integer };
    return MonitorFromPoint(point, MONITOR_DEFAULTTOPRIMARY);
}

// jb_mp_s: 0x103BD3F0
static uint32_t R_ChooseAdapter()
{
    const HMONITOR monitor = R_ChooseMonitor();
    uint32_t chosen = D3DADAPTER_DEFAULT;
    for (uint32_t adapter = 0; adapter < dx.d3d9->GetAdapterCount(); ++adapter)
        if (monitor && dx.d3d9->GetAdapterMonitor(adapter) == monitor)
            chosen = adapter;
    return chosen;
}

// jb_mp_s: 0x103BCB90
static bool R_GetMonitorDimensions(int32_t *width, int32_t *height)
{
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoA(dx.d3d9->GetAdapterMonitor(dx.adapterIndex), &info))
    {
        *width = info.rcMonitor.right - info.rcMonitor.left;
        *height = info.rcMonitor.bottom - info.rcMonitor.top;
        return true;
    }
    *width = GetSystemMetrics(SM_CXSCREEN);
    *height = GetSystemMetrics(SM_CYSCREEN);
    return *width > 0 && *height > 0;
}

// jb_mp_s: 0x103BC9A0
static bool R_IsModeBefore(const D3DDISPLAYMODE &a, const D3DDISPLAYMODE &b)
{
    if (a.Width != b.Width)
        return a.Width < b.Width;
    if (a.Height != b.Height)
        return a.Height < b.Height;
    return a.RefreshRate < b.RefreshRate;
}

// jb_mp_s: 0x103BC820
static int32_t R_ClosestRefreshRateForMode(int32_t width, int32_t height, int32_t hz)
{
    if (!dx.displayModeCount)
        return hz;
    const D3DDISPLAYMODE wanted = { (UINT)width, (UINT)height, (UINT)hz, D3DFMT_X8R8G8B8 };
    const D3DDISPLAYMODE *begin = dx.displayModes;
    const D3DDISPLAYMODE *end = begin + dx.displayModeCount;
    const D3DDISPLAYMODE *above = std::lower_bound(begin, end, wanted, R_IsModeBefore);
    if (above != end && above->Width == wanted.Width && above->Height == wanted.Height && above->RefreshRate == wanted.RefreshRate)
        return hz;
    // The next lower rate of this size, else whatever comes after.
    if (above != begin && above[-1].Width == wanted.Width && above[-1].Height == wanted.Height)
        return (int32_t)above[-1].RefreshRate;
    return (int32_t)(above != end ? above : end - 1)->RefreshRate;
}

// jb_mp_s: 0x103BE330
static void R_EnumDisplayModes()
{
    constexpr int32_t minWidth = 800, minHeight = 600, minRefreshRate = 60;
    const uint32_t available = dx.d3d9->GetAdapterModeCount(dx.adapterIndex, D3DFMT_X8R8G8B8);
    dx.displayModeCount = 0;
    for (uint32_t i = 0; i < available && dx.displayModeCount < MAX_DISPLAY_MODES; ++i)
    {
        D3DDISPLAYMODE &mode = dx.displayModes[dx.displayModeCount];
        if (FAILED(dx.d3d9->EnumAdapterModes(dx.adapterIndex, D3DFMT_X8R8G8B8, i, &mode)))
            continue;
        if (!mode.RefreshRate)
            mode.RefreshRate = minRefreshRate;
        ++dx.displayModeCount;
    }
    std::sort(dx.displayModes, dx.displayModes + dx.displayModeCount, R_IsModeBefore);

    std::vector<std::pair<int32_t, int32_t>> resolutions;
    std::vector<int32_t> refreshRates;
    for (uint32_t i = 0; i < dx.displayModeCount; ++i)
    {
        const std::pair<int32_t, int32_t> size = { (int32_t)dx.displayModes[i].Width, (int32_t)dx.displayModes[i].Height };
        if (size.first >= minWidth && size.second >= minHeight && (resolutions.empty() || resolutions.back() != size))
            resolutions.push_back(size);
        const int32_t rate = (int32_t)dx.displayModes[i].RefreshRate;
        const auto place = std::lower_bound(refreshRates.begin(), refreshRates.end(), rate);
        if (place == refreshRates.end() || *place != rate)
            refreshRates.insert(place, rate);
    }
    if (resolutions.empty())
    {
        char text[128];
        snprintf(text, sizeof(text), "No valid resolutions of %i x %i or above found", minWidth, minHeight);
        R_FatalInitError(text);
    }

    char *text = dx.modeText;
    size_t left = sizeof(dx.modeText);
    const auto addName = [&](const char **name, const char *format, auto... args) {
        const int32_t length = snprintf(text, left, format, args...);
        if (length < 0 || (size_t)length >= left)
            return false;
        *name = text;
        text += length + 1;
        left -= (size_t)length + 1;
        return true;
    };
    int32_t resolutionCount = 0;
    for (const auto &[width, height] : resolutions)
        if (addName(&dx.resolutionNameTable[resolutionCount], "%ix%i", width, height))
            ++resolutionCount;
    dx.resolutionNameTable[resolutionCount] = nullptr;
    R_RegisterEnumDvar(&rdv.r_mode, "r_mode", dx.resolutionNameTable, resolutionCount, 0, 0x21, 3, "Direct X resolution mode");
    if (const char *recommended = g_gfxHost.getRecommendedMode ? g_gfxHost.getRecommendedMode() : nullptr)
        for (int32_t i = 0; i < resolutionCount; ++i)
            if (!strcmp(dx.resolutionNameTable[i], recommended))
                R_SetDvarInt(&rdv.r_mode, i);

    int32_t rateCount = 0;
    int32_t defaultRate = 0;
    for (const int32_t rate : refreshRates)
    {
        if (!addName(&dx.refreshRateNameTable[rateCount], "%i Hz", rate))
            break;
        if (refreshRates[defaultRate] < minRefreshRate)
            defaultRate = rateCount;
        ++rateCount;
    }
    dx.refreshRateNameTable[rateCount] = nullptr;
    R_RegisterEnumDvar(&rdv.r_displayRefresh, "r_displayRefresh", dx.refreshRateNameTable, rateCount, defaultRate, 0x21, 1, "Refresh rate");
}

// ---- caps ----

static const char *const s_rendererNames[] = { "Shader model 2.0", "Shader model 3.0" }; // 0x1055E080

// jb_mp_s: 0x103BE750
static void R_PickRenderer(const D3DCAPS9 &caps)
{
    R_Printf(CON_CHANNEL_GFX, "Pixel shader version is %i.%i\n", D3DSHADER_VERSION_MAJOR(caps.PixelShaderVersion), D3DSHADER_VERSION_MINOR(caps.PixelShaderVersion));
    R_Printf(CON_CHANNEL_GFX, "Vertex shader version is %i.%i\n", D3DSHADER_VERSION_MAJOR(caps.VertexShaderVersion), D3DSHADER_VERSION_MINOR(caps.VertexShaderVersion));
    const uint32_t available = R_CheckDxCaps(caps);
    const int32_t best = available & 2 ? GFX_RENDERER_SHADER_3 : GFX_RENDERER_SHADER_2;
    R_RegisterEnumDvar(&rdv.r_rendererPreference, "r_rendererPreference", s_rendererNames, best + 1, best, 0x21, 3,
        "Preferred renderer; unsupported renderers will never be used.");
    R_RegisterEnumDvar(&rdv.r_rendererInUse, "r_rendererInUse", s_rendererNames, best + 1, best, 0x40, 0, "The renderer currently used");
    int32_t renderer = -1;
    for (int32_t i = 0; i < (int32_t)std::size(s_rendererNames); ++i)
    {
        if (!(available & (1u << i)))
            continue;
        renderer = i;
        R_Printf(CON_CHANNEL_GFX, "%s code path is available.\n", s_rendererNames[i]);
    }
    if (renderer < 0)
        R_Error(GFX_ERR_FATAL, "No valid rendering code path detected.\n");
    const int32_t preferred = rdv.r_rendererPreference.current.integer;
    if (available & (1u << preferred))
    {
        renderer = preferred;
        R_Printf(CON_CHANNEL_GFX, "Using %s code path because r_rendererPreference is set to %s.\n", s_rendererNames[renderer], s_rendererNames[renderer]);
    }
    else
    {
        R_Printf(CON_CHANNEL_GFX, "Using %s code path because the requested %s code path is unavailable.\n", s_rendererNames[renderer], s_rendererNames[preferred]);
    }
    R_SetDvarInt(&rdv.r_rendererInUse, renderer);
    R_SetDvarInt(&rdv.r_rendererPreference, renderer);
    const bool shaderModel3 = renderer == GFX_RENDERER_SHADER_3;
    R_SetDvarBool(&rdv.r_zFeather, shaderModel3);
    if (!shaderModel3)
    {
        R_SetDvarBool(&rdv.r_dof_enable, false);
        R_SetDvarBool(&rdv.sm_enable, false);
    }
}

// jb_mp_s: 0x103BCA50
static void R_SetShadowmapFormats()
{
    static const struct
    {
        D3DFORMAT depth, color;
    } formats[] = { { D3DFMT_D24S8, D3DFMT_R5G6B5 }, { D3DFMT_D24S8, D3DFMT_X8R8G8B8 }, { D3DFMT_D24S8, D3DFMT_A8R8G8B8 } };
    for (const auto &format : formats)
    {
        if (FAILED(dx.d3d9->CheckDepthStencilMatch(dx.adapterIndex, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, format.color, format.depth)))
            continue;
        if (FAILED(dx.d3d9->CheckDeviceFormat(dx.adapterIndex, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_TEXTURE, format.depth)))
            continue;
        gfxMetrics.hasHardwareShadowmap = true;
        gfxMetrics.shadowmapFormatPrimary = format.depth;
        gfxMetrics.shadowmapFormatSecondary = format.color;
        gfxMetrics.shadowmapBuildTechType = TECHNIQUE_BUILD_SHADOWMAP_DEPTH;
        gfxMetrics.shadowmapSamplerState = SAMPLER_CLAMP_U | SAMPLER_CLAMP_V | SAMPLER_FILTER_LINEAR;
        return;
    }
    gfxMetrics.hasHardwareShadowmap = false;
    gfxMetrics.shadowmapFormatPrimary = D3DFMT_R32F;
    gfxMetrics.shadowmapFormatSecondary = D3DFMT_D24X8;
    gfxMetrics.shadowmapBuildTechType = TECHNIQUE_BUILD_SHADOWMAP_COLOR;
    gfxMetrics.shadowmapSamplerState = SAMPLER_CLAMP_U | SAMPLER_CLAMP_V | SAMPLER_FILTER_NEAREST;
}

// jb_mp_s: 0x103BDA10
static D3DCAPS9 R_GetDeviceCaps()
{
    D3DCAPS9 caps{};
    for (int32_t attempt = 1;; ++attempt)
    {
        const HRESULT hr = dx.d3d9->GetDeviceCaps(dx.adapterIndex, D3DDEVTYPE_HAL, &caps);
        if (SUCCEEDED(hr))
            return caps;
        Sleep(RETRY_DELAY);
        if (attempt == RETRY_COUNT)
        {
            char text[256];
            snprintf(text, sizeof(text), "GetDeviceCaps failed: %s", R_ErrorDescription(hr));
            R_FatalInitError(text);
        }
    }
}

// jb_mp_s: 0x103BEB70
static void R_StoreDirect3DCaps()
{
    const D3DCAPS9 caps = R_GetDeviceCaps();
    R_PickRenderer(caps);
    vidConfig.maxTextureSize = std::min<uint32_t>(caps.MaxTextureWidth, caps.MaxTextureHeight);
    vidConfig.maxTextureMaps = caps.MaxSimultaneousTextures;
    vidConfig.deviceSupportsGamma = (caps.Caps2 & D3DCAPS2_FULLSCREENGAMMA) != 0;
    gfxMetrics.maxClipPlanes = std::min<int32_t>((int32_t)caps.MaxUserClipPlanes, 6);
    gfxMetrics.hasAnisotropicMinFilter = (caps.TextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC) != 0;
    gfxMetrics.hasAnisotropicMagFilter = (caps.TextureFilterCaps & D3DPTFILTERCAPS_MAGFANISOTROPIC) != 0;
    gfxMetrics.maxAnisotropy = (int32_t)caps.MaxAnisotropy;
    gfxMetrics.slopeScaleDepthBias = (caps.RasterCaps & D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS) != 0;
    gfxMetrics.canMipCubemaps = (caps.TextureCaps & D3DPTEXTURECAPS_MIPCUBEMAP) != 0;
    gfxMetrics.hasTransparencyMsaa = rdv.r_aaSamples.current.integer != 1
        && dx.d3d9->CheckDeviceFormat(dx.adapterIndex, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_SURFACE,
               (D3DFORMAT)MAKEFOURCC('S', 'S', 'A', 'A')) == D3D_OK;
    R_SetShadowmapFormats();
}

// jb_mp_s: 0x103BEC80
static bool R_PreCreateWindow()
{
    if (dx.d3d9)
        return true;
    R_Printf(CON_CHANNEL_GFX, "Getting Direct3D 9 interface...\n");
    dx.d3d9 = Direct3DCreate9(D3D_SDK_VERSION);
    if (!dx.d3d9)
    {
        R_Printf(CON_CHANNEL_GFX, "Direct3D 9 failed to initialize\n");
        return false;
    }
    dx.adapterIndex = R_ChooseAdapter();
    R_StoreDirect3DCaps();
    return true;
}

// ---- window ----

// jb_mp_s: 0x103BCDD0
static bool R_GetCustomMode(int32_t *width, int32_t *height)
{
    if (sscanf(rdv.r_customMode.current.string ? rdv.r_customMode.current.string : "", "%ix%i", width, height) != 2)
        return false;
    int32_t monitorWidth, monitorHeight;
    return !R_GetMonitorDimensions(&monitorWidth, &monitorHeight) || (*width <= monitorWidth && *height <= monitorHeight);
}

static void R_KeepWindowReachable(int32_t &x, int32_t &y, int32_t width)
{
    const RECT titleBar{ x + 64, y + 8, x + std::max(width - 64, 65), y + 24 };
    if (MonitorFromRect(&titleBar, MONITOR_DEFAULTTONULL))
        return;

    RECT workArea{};
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &workArea, 0);
    R_Printf(CON_CHANNEL_GFX, "Saved window position (%d, %d) is on no monitor; opening on the main one\n", x, y);
    x = workArea.left;
    y = workArea.top;
}

// jb_mp_s: 0x103BE060
static GfxWindowParms R_GetWindowParms()
{
    GfxWindowParms parms{};
    R_SetDvarBool(&rdv.r_fullscreen, !g_gfxHost.allowWindowed);
    parms.fullscreen = rdv.r_fullscreen.current.enabled;
    // SUQOS: DEVIATION - the mod has its own resolutions in full screen too.
    if ((parms.fullscreen && !g_gfxHost.adjustAspectRatio) || !R_GetCustomMode(&parms.displayWidth, &parms.displayHeight))
        sscanf(R_GetEnumDvarString(rdv.r_mode), "%ix%i", &parms.displayWidth, &parms.displayHeight);
    parms.x = rdv.vid_xpos.current.integer;
    parms.y = rdv.vid_ypos.current.integer;
    if (!parms.fullscreen && !g_gfxHost.borderless)
        R_KeepWindowReachable(parms.x, parms.y, parms.displayWidth);
    // SUQOS: DEVIATION - a window without a border covers the monitor, as in the Client mod.
    if (!parms.fullscreen && g_gfxHost.borderless)
    {
        MONITORINFO monitor{ sizeof(monitor) };
        if (GetMonitorInfoA(MonitorFromPoint({ parms.x, parms.y }, MONITOR_DEFAULTTONEAREST), &monitor))
        {
            parms.x = monitor.rcMonitor.left;
            parms.y = monitor.rcMonitor.top;
            parms.displayWidth = monitor.rcMonitor.right - monitor.rcMonitor.left;
            parms.displayHeight = monitor.rcMonitor.bottom - monitor.rcMonitor.top;
        }
    }
    parms.wideScreen = (float)parms.displayWidth / (float)parms.displayHeight > 1.5f;
    R_SetDvarBool(&rdv.wideScreen, parms.wideScreen);
    parms.sceneWidth = parms.displayWidth;
    parms.sceneHeight = parms.displayHeight;
    parms.hz = 60;
    if (parms.fullscreen)
    {
        int32_t hz = 60;
        sscanf(R_GetEnumDvarString(rdv.r_displayRefresh), "%i Hz", &hz);
        parms.hz = R_ClosestRefreshRateForMode(parms.displayWidth, parms.displayHeight, hz);
    }
    parms.hwnd = s_window;
    parms.aaSamples = rdv.r_aaSamples.current.integer;
    return parms;
}

// jb_mp_s: 0x103BEB40
void R_GetDisplaySize(int32_t *width, int32_t *height)
{
    const GfxWindowParms parms = R_GetWindowParms();
    *width = parms.displayWidth;
    *height = parms.displayHeight;
}

// jb_mp_s: 0x103BD690
static bool R_CreateGameWindow(GfxWindowParms *parms)
{
    if (parms->hwnd && IsWindow(parms->hwnd))
    {
        DestroyWindow(parms->hwnd);
        parms->hwnd = nullptr;
    }
    DWORD exStyle = 0;
    DWORD style = g_gfxHost.borderless ? WS_POPUP : WS_SYSMENU | WS_CAPTION;
    if (parms->fullscreen)
    {
        R_Printf(CON_CHANNEL_GFX, "Attempting %i x %i fullscreen with 32 bpp at %i hz\n", parms->displayWidth, parms->displayHeight, parms->hz);
        exStyle = WS_EX_TOPMOST;
        style = WS_POPUP;
    }
    else
    {
        R_Printf(CON_CHANNEL_GFX, "Attempting %i x %i window at (%i, %i)\n", parms->displayWidth, parms->displayHeight, parms->x, parms->y);
    }
    RECT rect = { 0, 0, parms->displayWidth, parms->displayHeight };
    AdjustWindowRectEx(&rect, style, FALSE, exStyle);
    char title[50] = "";
    if (g_gfxHost.localizeRef)
        snprintf(title, sizeof(title), "%s", g_gfxHost.localizeRef("WIN_TITLE"));
    if (g_gfxHost.windowTitle)
        strcpy_s(title, g_gfxHost.windowTitle);
    else if (title[0])
        strncat_s(title, " Multiplayer", _TRUNCATE);
    else
        strcpy_s(title, "JB_MP");
    parms->hwnd = CreateWindowExA(exStyle, WINDOW_CLASS, title, style, parms->x, parms->y, rect.right - rect.left,
        rect.bottom - rect.top, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
    s_window = parms->hwnd;
    if (parms->hwnd)
    {
        R_Printf(CON_CHANNEL_GFX, "Game window successfully created.\n");
        return true;
    }
    char message[256] = "";
    FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, GetLastError(), 0, message, sizeof(message), nullptr);
    R_Printf(CON_CHANNEL_GFX, "Couldn't create a window: %s.\n", message);
    return false;
}

// Asks for less after a failure. False when nothing is left to give up. jb_mp_s: 0x103BDF70
static bool R_ReduceWindowSettings()
{
    if (rdv.r_aaSamples.current.integer > 1)
        R_SetDvarInt(&rdv.r_aaSamples, rdv.r_aaSamples.current.integer - 1);
    else if (rdv.r_displayRefresh.current.integer > 0 && vidConfig.displayFrequency > 60)
        R_SetDvarInt(&rdv.r_displayRefresh, rdv.r_displayRefresh.current.integer - 1);
    else if (rdv.r_mode.current.integer > 0 && (vidConfig.displayWidth > 640 || vidConfig.displayHeight > 480))
        R_SetDvarInt(&rdv.r_mode, rdv.r_mode.current.integer - 1);
    else
        return false;
    return true;
}

// ---- device ----

// Of the Client mod, for more than the 4 samples of the DLL: colour and depth must both have them, quality is 0.
static bool R_SupportsSamples(int32_t samples, bool windowed)
{
    for (const D3DFORMAT format : { D3DFMT_A8R8G8B8, dx.depthStencilFormat })
    {
        DWORD qualityLevels = 0;
        if (FAILED(dx.d3d9->CheckDeviceMultiSampleType(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, format, windowed,
                (D3DMULTISAMPLE_TYPE)samples, &qualityLevels))
            || !qualityLevels)
        {
            return false;
        }
    }
    return true;
}

// jb_mp_s: 0x103BCC20
static void R_SetupAntiAliasing(const GfxWindowParms &parms)
{
    dx.multiSampleType = D3DMULTISAMPLE_NONE;
    dx.multiSampleQuality = 0;
    constexpr int32_t STOCK_MAX_SAMPLES = 4;
    if (parms.aaSamples > STOCK_MAX_SAMPLES)
    {
        int32_t supported = parms.aaSamples;
        while (supported > 1 && !R_SupportsSamples(supported, !parms.fullscreen))
            --supported;
        dx.multiSampleType = supported > 1 ? (D3DMULTISAMPLE_TYPE)supported : D3DMULTISAMPLE_NONE;
        R_Printf(CON_CHANNEL_GFX, "Anti-aliasing: %i samples asked for, %i used\n", parms.aaSamples, supported);
        return;
    }
    for (int32_t samples = parms.aaSamples; samples > 1; --samples)
    {
        DWORD qualityLevels = 0;
        if (FAILED(dx.d3d9->CheckDeviceMultiSampleType(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_A8R8G8B8, !parms.fullscreen,
                (D3DMULTISAMPLE_TYPE)samples, &qualityLevels)))
            continue;
        dx.multiSampleType = (D3DMULTISAMPLE_TYPE)samples;
        dx.multiSampleQuality = qualityLevels - 1;
        return;
    }
}

// jb_mp_s: 0x103BCFB0
static D3DPRESENT_PARAMETERS R_GetPresentParameters(const GfxWindowParms &parms)
{
    R_SetupAntiAliasing(parms);
    D3DPRESENT_PARAMETERS present{};
    present.BackBufferWidth = parms.displayWidth;
    present.BackBufferHeight = parms.displayHeight;
    present.BackBufferFormat = D3DFMT_A8R8G8B8;
    present.BackBufferCount = 1;
    present.MultiSampleType = dx.multiSampleType;
    present.MultiSampleQuality = dx.multiSampleQuality;
    present.SwapEffect = D3DSWAPEFFECT_DISCARD;
    present.EnableAutoDepthStencil = FALSE;
    present.AutoDepthStencilFormat = dx.depthStencilFormat;
    present.PresentationInterval = rdv.r_vsync.current.enabled ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
    present.hDeviceWindow = parms.hwnd;
    present.Windowed = !parms.fullscreen;
    present.FullScreen_RefreshRateInHz = parms.fullscreen ? parms.hz : 0;
    dx.presentParameters = present;
    return present;
}

// jb_mp_s: 0x103BD850
static HRESULT R_CreateDeviceInternal(HWND hwnd, DWORD behavior, D3DPRESENT_PARAMETERS *present)
{
    for (;;)
    {
        R_Printf(CON_CHANNEL_GFX, "Creating Direct3D device...\n");
        HRESULT hr = E_FAIL;
        for (int32_t attempt = 0; attempt < RETRY_COUNT; ++attempt)
        {
            hr = dx.d3d9->CreateDevice(dx.adapterIndex, D3DDEVTYPE_HAL, hwnd, behavior, present, &dx.device);
            if (SUCCEEDED(hr))
                return hr;
            Sleep(RETRY_DELAY);
        }
        if (dx.adapterIndex == D3DADAPTER_DEFAULT)
            return hr;
        dx.adapterIndex = D3DADAPTER_DEFAULT;
    }
}

// jb_mp_s: 0x103BD940
static bool R_CreateDevice(const GfxWindowParms &parms)
{
    dx.depthStencilFormat = R_GetDepthStencilFormat();
    D3DPRESENT_PARAMETERS present = R_GetPresentParameters(parms);
    // SUQOS: DEVIATION - the DLL leaves out D3DCREATE_MULTITHREADED without the render thread, but zones are
    // loaded on a thread of their own that makes textures and shaders.
    const HRESULT hr = R_CreateDeviceInternal(parms.hwnd,
        D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE | D3DCREATE_MULTITHREADED, &present);
    if (SUCCEEDED(hr))
    {
        dx.deviceLost = false;
        return true;
    }
    R_Printf(CON_CHANNEL_GFX, "Couldn't create a Direct3D device: %s\n", R_ErrorDescription(hr));
    return false;
}

// jb_mp_s: 0x103BD100
static void R_StoreWindowSettings(const GfxWindowParms &parms)
{
    vidConfig.sceneWidth = parms.sceneWidth;
    vidConfig.sceneHeight = parms.sceneHeight;
    vidConfig.displayWidth = parms.displayWidth;
    vidConfig.displayHeight = parms.displayHeight;
    vidConfig.displayFrequency = parms.hz;
    vidConfig.isFullscreen = parms.fullscreen;
    switch (rdv.r_aspectRatio.current.integer)
    {
    case 0:
    {
        int32_t width, height;
        if (!vidConfig.isFullscreen || !R_GetMonitorDimensions(&width, &height))
        {
            width = (int32_t)vidConfig.displayWidth;
            height = (int32_t)vidConfig.displayHeight;
        }
        const int32_t sixteenths = SnapFloatToInt((float)height * 16.0f / (float)width);
        vidConfig.aspectRatioWindow = sixteenths < 10 ? 16.0f / 9.0f : sixteenths == 10 ? 1.6f : sixteenths <= 12 ? 4.0f / 3.0f : 1.25f;
        break;
    }
    case 1: vidConfig.aspectRatioWindow = 4.0f / 3.0f; break;
    case 2: vidConfig.aspectRatioWindow = 1.6f; break;
    case 3: vidConfig.aspectRatioWindow = 16.0f / 9.0f; break;
    default: break;
    }
    if (g_gfxHost.adjustAspectRatio)
        vidConfig.aspectRatioWindow = g_gfxHost.adjustAspectRatio(
            (float)vidConfig.displayWidth / (float)vidConfig.displayHeight, vidConfig.aspectRatioWindow);
    vidConfig.aspectRatioScenePixel = (float)vidConfig.sceneHeight * vidConfig.aspectRatioWindow / (float)vidConfig.sceneWidth;
    vidConfig.aspectRatioDisplayPixel = (float)vidConfig.displayHeight * vidConfig.aspectRatioWindow / (float)vidConfig.displayWidth;
}

// jb_mp_s: 0x103BDB50
static bool R_CreateForInitOrReset()
{
    R_Printf(CON_CHANNEL_GFX, "Initializing render targets...\n");
    R_InitRenderTargets();
    R_Printf(CON_CHANNEL_GFX, "Initializing dynamic buffers...\n");
    R_CreateDynamicBuffers();
    R_Printf(CON_CHANNEL_GFX, "Creating Direct3D queries...\n");
    if (!R_CreateGpuFence())
        return false;
    // The meshes (0x103C0C00), the particle cloud buffer (0x103AD410) and the queries for the sun are made by the scene,
    // in createDeviceObjects. There is no static model cache (0x10392400).
    R_Cinematic_CreateDeviceObjects();
    if (g_gfxHost.createDeviceObjects)
        g_gfxHost.createDeviceObjects(dx.device);
    return true;
}

// jb_mp_s: 0x103BD440
static void R_ReleaseForShutdownOrReset()
{
    R_Cinematic_ReleaseDeviceObjects();
    if (g_gfxHost.releaseDeviceObjects)
        g_gfxHost.releaseDeviceObjects();
    if (dx.device)
    {
        dx.device->SetIndices(nullptr);
        for (UINT stream = 0; stream < 3; ++stream)
            dx.device->SetStreamSource(stream, nullptr, 0, 0);
        dx.device->SetPixelShader(nullptr);
        dx.device->SetVertexShader(nullptr);
        for (DWORD sampler = 0; sampler < MAX_SAMPLERS; ++sampler)
            dx.device->SetTexture(sampler, nullptr);
    }
    for (GfxWindowTarget &window : dx.windows)
        R_ReleaseCom(window.swapChain);
    R_ShutdownRenderTargets();
    R_DestroyDynamicBuffers();
    R_DestroyGpuFence();
}

// False when Direct3D does not take the settings; then there is no usable device.
static bool R_ResetDeviceWith(const GfxWindowParms &parms)
{
    D3DPRESENT_PARAMETERS present = R_GetPresentParameters(parms);
    R_ReleaseForShutdownOrReset();
    for (;;)
    {
        const HRESULT hr = dx.device->Reset(&present);
        if (SUCCEEDED(hr))
            break;
        if (hr == D3DERR_INVALIDCALL)
            return false;
        // The device can be lost again while the user switches between windows.
        if (g_gfxHost.pumpMessages)
            g_gfxHost.pumpMessages();
        Sleep(1);
    }
    dx.deviceLost = false;
    return true;
}

static void R_FinishReset()
{
    if (!R_CreateForInitOrReset())
        R_FatalInitError("Couldn't reinitialize after a lost Direct3D device");
    R_BeginFrameState(nullptr);
    gfxCmdBufSourceState.sceneViewport = { 0, 0, (int32_t)vidConfig.displayWidth, (int32_t)vidConfig.displayHeight };
    RB_SetRenderTarget(R_RENDERTARGET_FRAME_BUFFER);
}

static GfxWindowParms R_GetCurrentWindowParms()
{
    GfxWindowParms parms{};
    parms.hwnd = dx.windows[0].hwnd;
    parms.hz = (int32_t)vidConfig.displayFrequency;
    parms.fullscreen = vidConfig.isFullscreen != 0;
    parms.sceneWidth = parms.displayWidth = dx.windows[0].width;
    parms.sceneHeight = parms.displayHeight = dx.windows[0].height;
    parms.aaSamples = rdv.r_aaSamples.current.integer;
    return parms;
}

// jb_mp_s: 0x103BDCB0
static void R_ResetDevice()
{
    if (!R_ResetDeviceWith(R_GetCurrentWindowParms()))
        R_FatalInitError("Couldn't reset a lost Direct3D device");
    R_FinishReset();
}

// SUQOS: DEVIATION - the DLL ends the renderer, the sound and the match for vid_restart (0x1031FBE0) and starts them
// again. The device can be reset instead, and everything goes on.
bool R_RestartVideo()
{
    const int32_t remoteUpdates = R_EndAllRemoteScreenUpdates();
    R_SyncRenderThread();
    bool isDone;
    {
        std::lock_guard lock(g_dxDeviceLock);
        const GfxWindowParms old = R_GetCurrentWindowParms();
        GfxWindowParms parms = R_GetWindowParms();
        parms.hwnd = old.hwnd;
        const auto resize = [](const GfxWindowParms &size) {
            if (size.fullscreen)
                return;
            RECT rect = { 0, 0, size.displayWidth, size.displayHeight };
            AdjustWindowRectEx(&rect, (DWORD)GetWindowLongA(size.hwnd, GWL_STYLE), FALSE, (DWORD)GetWindowLongA(size.hwnd, GWL_EXSTYLE));
            SetWindowPos(size.hwnd, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        };
        resize(parms);
        isDone = R_ResetDeviceWith(parms);
        if (!isDone)
        {
            R_PrintWarning(CON_CHANNEL_GFX, "Direct3D can't show %i x %i with these settings.\n", parms.displayWidth, parms.displayHeight);
            parms = old;
            resize(parms);
            if (!R_ResetDeviceWith(parms))
                R_FatalInitError("Couldn't go back to the old video settings");
        }
        dx.windows[0].width = parms.displayWidth;
        dx.windows[0].height = parms.displayHeight;
        R_StoreWindowSettings(parms);
        R_FinishReset();
        Material_OverrideTechniqueSets();
    }
    for (int32_t i = 0; i < remoteUpdates; ++i)
        R_BeginRemoteScreenUpdate();
    R_Printf(CON_CHANNEL_GFX, "Video settings: %i x %i, aspect ratio %.3f\n", vidConfig.displayWidth, vidConfig.displayHeight,
        vidConfig.aspectRatioWindow);
    return isDone;
}

// jb_mp_s: 0x103BDE40
bool R_RecoverLostDevice()
{
    if (dx.device->TestCooperativeLevel() == D3DERR_DEVICELOST)
        return false;
    const int32_t remoteUpdates = R_EndAllRemoteScreenUpdates();
    R_SyncRenderThread();
    R_Printf(CON_CHANNEL_GFX, "Recovering lost device...\n");
    {
        std::lock_guard lock(g_dxDeviceLock);
        R_ResetDevice();
        Material_OverrideTechniqueSets();
    }
    for (int32_t i = 0; i < remoteUpdates; ++i)
        R_BeginRemoteScreenUpdate();
    R_Printf(CON_CHANNEL_GFX, "Finished recovering lost device.\n");
    return true;
}

// ---- start and end ----

// jb_mp_s: 0x103BED70, 0x103BEDE0
static bool R_InitHardware(const GfxWindowParms &parms)
{
    if (!R_CreateDevice(parms))
        return false;
    R_SetPicmip();
    if (g_gfxHost.loadGraphicsAssets)
        g_gfxHost.loadGraphicsAssets();
    R_StoreGpuSyncOption();
    R_StoreWindowSettings(parms);
    if (!R_CreateForInitOrReset())
        return false;
    R_Printf(CON_CHANNEL_GFX, "Setting initial state...\n");
    R_BeginCmdBufInput();
    rdv.r_gamma.modified = true;
    dx.windows[0].hwnd = parms.hwnd;
    dx.windows[0].width = parms.displayWidth;
    dx.windows[0].height = parms.displayHeight;
    dx.windowCount = 1;
    dx.targetWindowIndex = 0;
    return true;
}

// jb_mp_s: 0x103BDFD0
static void R_InitSystems()
{
    R_SetPicmip();
    R_InitImages();
    RB_InitImages();
    Image_SetupProg(IMAGE_PROG_RAW, IMG_CATEGORY_RAW, TS_2D);
    rgp.rawImage = &g_progImages[IMAGE_PROG_RAW];
    Material_Init();
    rgp.dlightDef = DB_FindXAsset<GfxLightDef>(ASSET_TYPE_LIGHT_DEF, "light_dynamic");
    s_registered = true;
}

static void R_CreateWindowAndDevice()
{
    if (!R_PreCreateWindow())
        R_FatalInitError("Couldn't initialize renderer");
    R_EnumDisplayModes();
    GfxWindowParms parms;
    for (;;)
    {
        parms = R_GetWindowParms();
        if (R_CreateGameWindow(&parms) && R_InitHardware(parms))
            break;
        R_StoreWindowSettings(parms); // what R_ReduceWindowSettings looks at
        if (!R_ReduceWindowSettings())
            R_FatalInitError("Couldn't initialize renderer");
    }
    ShowWindow(parms.hwnd, SW_SHOW);
}

static void R_InitCommon()
{
    R_InitBackEndGlobals();
    R_InitRenderCommands();
    Material_DirtyTechniqueSetOverrides();
}

// jb_mp_s: 0x103BEFD0
void R_InitOnce()
{
    R_RegisterDvars();
    R_InitCommon();
    if (!dx.device)
        R_CreateWindowAndDevice();
}

void R_MakeDedicated()
{
    R_RegisterDvars();
    R_InitCommon();
    if (g_gfxHost.loadGraphicsAssets)
        g_gfxHost.loadGraphicsAssets();
}

// jb_mp_s: 0x103BF060
void R_Init()
{
    R_Printf(CON_CHANNEL_GFX, "----- R_Init -----\n");
    if (!dx.device)
        R_InitOnce();
    R_InitCommon();
    R_InitSystems();
    R_InitRenderThread();
    // For 3D (0x1039B020, 0x1038B2E0): R_InitScene.
}

// jb_mp_s: 0x103BD5F0
static void R_ShutdownDirect3D()
{
    R_ReleaseForShutdownOrReset();
    R_ReleaseCom(dx.device);
    R_ReleaseCom(dx.d3d9);
    dx.windowCount = 0;
    dx.windows[0].hwnd = nullptr;
    gfxCmdBufState.prim.device = nullptr;
}

// jb_mp_s: 0x103BDAB0
void R_Shutdown(bool destroyWindow)
{
    R_EndAllRemoteScreenUpdates();
    R_SyncRenderThread();
    s_registered = false;
    R_DisableSamplers();
    if (!destroyWindow)
        return;
    R_ShutdownRenderThread();
    R_ShutdownDirect3D();
    R_ShutdownRenderCommands();
}

// jb_mp_s: 0x103BD290
void R_ComErrorCleanup()
{
    R_AbortRenderCommands();
    if (dx.inScene)
    {
        dx.device->EndScene();
        dx.inScene = false;
    }
}

// ---- tools ----

bool R_InitForTool(const GfxToolDeviceOptions &options, void (*loadAssets)())
{
    R_RegisterDvars();
    R_InitCommon();
    rdv.r_smp_backend_allowed.current.enabled = false;
    rdv.r_fullscreen.current.enabled = false;
    rdv.r_vsync.current.enabled = false;
    if (!R_PreCreateWindow())
        return false;
    if (!options.shaderModel3)
    {
        R_SetDvarInt(&rdv.r_rendererInUse, GFX_RENDERER_SHADER_2);
        R_SetDvarBool(&rdv.r_zFeather, false);
    }
    WNDCLASSA windowClass{};
    windowClass.lpfnWndProc = DefWindowProcA;
    windowClass.hInstance = GetModuleHandleA(nullptr);
    windowClass.lpszClassName = WINDOW_CLASS;
    RegisterClassA(&windowClass);
    GfxWindowParms parms{};
    parms.displayWidth = parms.sceneWidth = options.width;
    parms.displayHeight = parms.sceneHeight = options.height;
    parms.hz = 60;
    parms.aaSamples = 1;
    // Never shown.
    parms.hwnd = CreateWindowExA(0, WINDOW_CLASS, "gfx_check", WS_POPUP, 0, 0, options.width, options.height, nullptr, nullptr,
        windowClass.hInstance, nullptr);
    if (!parms.hwnd)
        return false;
    s_window = parms.hwnd;
    g_gfxHost.loadGraphicsAssets = loadAssets;
    if (!R_InitHardware(parms))
        return false;
    R_InitSystems();
    R_InitRenderThread(); // makes no thread here, but notes which one is the main one
    return true;
}

} // namespace qos
