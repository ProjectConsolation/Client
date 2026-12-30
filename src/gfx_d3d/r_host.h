#pragma once

// What the renderer needs from the rest of the engine. Everything has a default, so the renderer can be
// tested alone (gfx_check.cpp).

#include "r_dvars.h"

#include "r_d3d.h"

namespace qos
{


// The DLL's print channel of the renderer.
constexpr int32_t CON_CHANNEL_GFX = 8;

enum GfxErrorCode : int32_t
{
    GFX_ERR_FATAL = 0,
    GFX_ERR_DROP = 1,
};

struct GfxBackEndData;

struct GfxHost
{
    void (*print)(int32_t channel, const char *text) = nullptr;
    void (*printWarning)(int32_t channel, const char *text) = nullptr;
    // Com_Error. Must not return.
    void (*error)(GfxErrorCode code, const char *text) = nullptr;
    // For errors after which the DLL shows a message box, opens its help page and exits.
    // Must not return. Without it the renderer does the same itself.
    void (*fatalInitError)(const char *title, const char *body) = nullptr;
    // Win_LocalizeRef: WIN_TITLE, WIN_DIRECTX_INIT_TITLE, WIN_DIRECTX_INIT_BODY.
    const char *(*localizeRef)(const char *ref) = nullptr;
    // Of the window. Null: that of the stock game.
    const char *windowTitle = nullptr;
    bool borderless = false; // a window without a border: r_borderless of the Client mod

    // Registers the dvar with the engine and connects it: the engine fills in current (which may differ
    // from reset by config or command line) and keeps it and modified up to date.
    void (*registerDvar)(GfxDvar *dvar) = nullptr;
    // The renderer changed current itself.
    void (*dvarChanged)(GfxDvar *dvar) = nullptr;

    // Loads code_post_gfx_mp, common_mp and ui_mp (0x103BECE0). Called on the main thread when the device
    // exists, before the render targets are made.
    void (*loadGraphicsAssets)() = nullptr;
    // Sys_SuggestedSpecs' memory in MB (dvar sys_sysMB).
    int32_t (*getSystemMemoryMB)() = nullptr;
    // The r_mode from the user's configuration when no graphics config was run (0x103F5F90). May be null.
    const char *(*getRecommendedMode)() = nullptr;

    // SEH_DecodeLetter (0x103C9940) for the languages with two-byte letters. Default: one byte.
    uint32_t (*decodeLetter)(uint8_t first, uint8_t second, int32_t *usedCount) = nullptr;
    // cls.realtime, for the blinking text cursor.
    int32_t (*getRealTime)() = nullptr;
    // The text colours ^8 and ^9 (0x10E291B8, 0x10E291B4), as RGBA bytes in memory order.
    uint32_t (*getTeamColor)(int32_t index) = nullptr;

    // Draws a Scaleform movie into the bound render target (0x104501F0). The renderer resets its state after.
    void (*drawScaleform)(IDirect3DDevice9 *device, void *player, int32_t x, int32_t y, int32_t width, int32_t height) = nullptr;

    // Draws the 3D views of the frame (0x10375050): RB_Draw3D of src/gfx_d3d/scene.
    void (*draw3D)(const GfxBackEndData *data) = nullptr;

    // Objects other systems keep on the device (Scaleform, cinematics, models, world). Around every reset
    // and at shutdown: release everything in D3DPOOL_DEFAULT, then make it again.
    void (*releaseDeviceObjects)() = nullptr;
    void (*createDeviceObjects)(IDirect3DDevice9 *device) = nullptr;

    // SCR_UpdateScreen on the render thread while the main thread is busy, for loading screens.
    void (*updateRemoteScreen)() = nullptr;
    // False while the client is fully connected and local updates are wanted (0x103BFF00).
    bool (*allowRemoteScreenUpdate)() = nullptr;
    // Window messages while the main thread waits.
    void (*pumpMessages)() = nullptr;

    WNDPROC windowProc = nullptr; // of the class "JB_MP"
    HINSTANCE instance = nullptr;

    // The stock game sets r_fullscreen each time it makes a window (0x103BE15B), so it never runs in a
    // window. When this is true the dvar decides.
    bool allowWindowed = false;
    // SUQOS: DEVIATION - of the Client mod: gets the width divided by the height and what the stock game makes of it, and
    // returns what is used. Null: the stock game, whose widest picture is 16:9.
    float (*adjustAspectRatio)(float automatic, float stock) = nullptr;
};

extern GfxHost g_gfxHost;
void R_SetHost(const GfxHost &host);

void R_Printf(int32_t channel, const char *fmt, ...);
void R_PrintWarning(int32_t channel, const char *fmt, ...);
[[noreturn]] void R_Error(GfxErrorCode code, const char *fmt, ...);
[[noreturn]] void R_FatalInitError(const char *text);
[[noreturn]] void R_FatalLockError(HRESULT hr);
const char *R_ErrorDescription(HRESULT hr);

} // namespace qos
