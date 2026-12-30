#pragma once

#include "r_gfx.h"

namespace qos
{

// Direct3D, window, device and the graphics zones, once at startup. jb_mp_s: 0x103BEFD0
void R_InitOnce();
void R_MakeDedicated();
// The renderer's assets and state, after each R_Shutdown(false) and at startup. jb_mp_s: 0x103BF060
// The settings that need a new device: size, antialiasing, vertical sync, aspect ratio. Not while a frame is built.
bool R_RestartVideo();
void R_Init();
// destroyWindow: also release the device and the window. jb_mp_s: 0x103BDAB0
void R_Shutdown(bool destroyWindow);
bool R_IsRegistered();
HWND R_GetWindow();
// The size the next window will have. jb_mp_s: 0x103BEB40
void R_GetDisplaySize(int32_t *width, int32_t *height);

bool R_IsDeviceLost(); // jb_mp_s: 0x103BC770
// Handles a lost device. False while it cannot be reset yet. jb_mp_s: 0x103BDE40
bool R_RecoverLostDevice();
// After an error left a frame half done. jb_mp_s: 0x103BD290
void R_ComErrorCleanup();

void R_SetColorMappings();                                       // 0x103BCEF0
void R_GammaCorrect(uint8_t *buffer, int32_t bufferSize);        // 0x103BCE40
void R_StoreGpuSyncOption();

// For tools: a device on a hidden window, without a window of the game or full screen.
struct GfxToolDeviceOptions
{
    int32_t width = 640;
    int32_t height = 480;
    bool shaderModel3 = true;
};
bool R_InitForTool(const GfxToolDeviceOptions &options, void (*loadAssets)());

} // namespace qos
