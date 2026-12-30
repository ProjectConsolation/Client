#pragma once

#include <cstdint>

namespace qos
{

// How the virtual 640x480 screen lies on the real one. 76 bytes, field for field as in the DLL.
struct ScreenPlacement
{
    float scaleVirtualToReal[2]; // 0x00: keeps the shape of a 4:3 screen
    float scaleVirtualToFull[2]; // 0x08: stretches to the whole viewport
    float scaleRealToVirtual[2]; // 0x10
    float virtualLeft;           // 0x18: 640 - scaleRealToVirtual[0] * the 4:3 width, 0 but for rounding
    float virtualViewableMin[2]; // 0x1C
    float virtualViewableMax[2]; // 0x24
    float realViewportSize[2];   // 0x2C
    float realViewableMin[2];    // 0x34
    float realViewableMax[2];    // 0x3C
    float subScreenLeft;         // 0x44: half the width that a 4:3 picture leaves free
    float unknown_48;            // always 1
};
static_assert(sizeof(ScreenPlacement) == 76);

// The values of horzAlign and vertAlign. Any other value is taken as 0.
enum ScreenAlign : int32_t
{
    ALIGN_SUBSCREEN = 0,  // horizontal: from the left edge of the centred 4:3 picture. Vertical: from the top
    ALIGN_MIN = 1,        // left / top
    ALIGN_CENTER = 2,
    ALIGN_MAX = 3,        // right / bottom
    ALIGN_FULLSCREEN = 4, // stretched
    ALIGN_NOSCALE = 5,    // real pixels
    ALIGN_TO640 = 6,      // from real pixels to virtual ones
    ALIGN_CENTER_SAFE = 7,
};

extern ScreenPlacement scrPlaceView[1];    // the picture of the local client
extern ScreenPlacement scrPlaceFull;       // the whole window
extern ScreenPlacement scrPlaceFullUnsafe; // 0x1127BAF0
// The scale of splitscreen huds. It is 1 on the PC, but the DLL still multiplies with it.
extern float cg_hudSplitscreenScale;
extern bool cg_hudSplitscreenOffsetsUseScale; // the dvar of that name

struct ScreenDisplay
{
    uint32_t width;
    uint32_t height;
    float aspectRatioDisplayPixel; // of one pixel, 1 for square ones
};
extern ScreenDisplay scrDisplay;

void ScrPlace_SetupFloatViewport(ScreenPlacement *place, float x, float y, float width, float height);
void ScrPlace_SetupViewport(ScreenPlacement *place, int32_t width, int32_t height);
void ScrPlace_SetupUnsafeViewport(int32_t width, int32_t height);
// Keeps the edges of the screen free of the hud: 1 uses all of it.
void ScrPlace_SetSafeArea(ScreenPlacement *place, float horizontal, float vertical);

float ScrPlace_ApplyX(const ScreenPlacement *place, float x, int32_t horzAlign);
float ScrPlace_ApplyY(const ScreenPlacement *place, float y, int32_t vertAlign);
void ScrPlace_ApplyRect(const ScreenPlacement *place, float *x, float *y, float *w, float *h, int32_t horzAlign,
    int32_t vertAlign);

} // namespace qos
