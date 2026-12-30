// The virtual 640x480 screen. The DLL computes in double and rounds each result to float; so does this file.

#include "screen_placement.h"

#include <algorithm>

namespace qos
{

ScreenPlacement scrPlaceView[1];
ScreenPlacement scrPlaceFull;
ScreenPlacement scrPlaceFullUnsafe;
float cg_hudSplitscreenScale = 1.0f;
bool cg_hudSplitscreenOffsetsUseScale = true;
ScreenDisplay scrDisplay{ 640, 480, 1.0f };

// The PC has no safe area: the fraction of the screen that is kept free is 0 (the Wii has two dvars for it).
static constexpr float SAFE_AREA_BORDER = 0.0f;

// jb_mp_s: 0x1030E2C0
static void ScrPlace_CalcSafeAreaOffsets(float viewportX, float viewportY, float viewportWidth, float viewportHeight,
    float horzAspectScale, float *realViewableMin, float *realViewableMax, float *virtualViewableMin,
    float *virtualViewableMax)
{
    const float displayWidth = (float)scrDisplay.width;
    const float displayHeight = (float)scrDisplay.height;
    const float borderX = displayWidth * (SAFE_AREA_BORDER * 0.5f);
    const float borderY = displayHeight * (SAFE_AREA_BORDER * 0.5f);
    const float displayRight = displayWidth - borderX;
    const float displayBottom = displayHeight - borderY;

    const float left = viewportX - borderX < 0.0f ? borderX : viewportX;
    const float top = viewportY - borderY < 0.0f ? borderY : viewportY;
    float right = viewportX + viewportWidth;
    if (displayRight - right < 0.0f)
        right = displayRight;
    float bottom = viewportY + viewportHeight;
    if (displayBottom - bottom < 0.0f)
        bottom = displayBottom;

    realViewableMin[0] = left - viewportX;
    realViewableMin[1] = top - viewportY;
    realViewableMax[0] = right - viewportX;
    realViewableMax[1] = bottom - viewportY;

    const double toVirtualX = 640.0 / viewportWidth;
    const double toVirtualY = 480.0 / viewportHeight;
    virtualViewableMin[0] = (float)((double)realViewableMin[0] * horzAspectScale * toVirtualX);
    virtualViewableMin[1] = (float)(realViewableMin[1] * toVirtualY);
    virtualViewableMax[0] = (float)((double)realViewableMax[0] * horzAspectScale * toVirtualX);
    virtualViewableMax[1] = (float)(realViewableMax[1] * toVirtualY);
}

// jb_mp_s: 0x1030E4E0
// Unlike CoD4 it does not limit the 4:3 width to the width of the viewport, so on a screen that is narrower
// than 4:3 subScreenLeft is negative.
void ScrPlace_SetupFloatViewport(ScreenPlacement *place, float x, float y, float width, float height)
{
    place->realViewportSize[0] = width;
    place->realViewportSize[1] = height;
    const float adjustedRealWidth = (float)(height * 1.333333373069763 / scrDisplay.aspectRatioDisplayPixel);
    const float horzAspectScale = (float)((double)width / adjustedRealWidth);
    ScrPlace_CalcSafeAreaOffsets(x, y, width, height, horzAspectScale, place->realViewableMin, place->realViewableMax,
        place->virtualViewableMin, place->virtualViewableMax);
    place->scaleVirtualToReal[0] = (float)(adjustedRealWidth / 640.0);
    place->scaleVirtualToReal[1] = (float)(height / 480.0);
    place->scaleVirtualToFull[0] = (float)(width / 640.0);
    place->scaleVirtualToFull[1] = (float)(height / 480.0);
    place->scaleRealToVirtual[0] = (float)(640.0 / adjustedRealWidth);
    place->scaleRealToVirtual[1] = (float)(480.0 / height);
    const float unusedWidth = (float)((double)width - adjustedRealWidth);
    place->subScreenLeft = (float)(unusedWidth * 0.5);
    place->virtualLeft = (float)(640.0 - (double)place->scaleRealToVirtual[0] * adjustedRealWidth);
    place->unknown_48 = 1.0f;
}

// jb_mp_s: 0x1030E680
void ScrPlace_SetupViewport(ScreenPlacement *place, int32_t width, int32_t height)
{
    ScrPlace_SetupFloatViewport(place, 0.0f, 0.0f, (float)width, (float)height);
}

// jb_mp_s: 0x1030E640
void ScrPlace_SetupUnsafeViewport(int32_t width, int32_t height)
{
    ScrPlace_SetupFloatViewport(&scrPlaceFullUnsafe, 0.0f, 0.0f, (float)width, (float)height);
}

// SUQOS: DEVIATION - safeArea_horizontal and safeArea_vertical of the Client mod.
void ScrPlace_SetSafeArea(ScreenPlacement *place, float horizontal, float vertical)
{
    const float fractions[2] = { std::clamp(horizontal, 0.0f, 1.0f), std::clamp(vertical, 0.0f, 1.0f) };
    for (int32_t axis = 0; axis < 2; ++axis)
    {
        const float size = place->realViewportSize[axis];
        const float inset = size * (1.0f - fractions[axis]) * 0.5f;
        place->realViewableMin[axis] = inset;
        place->realViewableMax[axis] = size - inset;
        place->virtualViewableMin[axis] = inset * place->scaleRealToVirtual[axis];
        place->virtualViewableMax[axis] = (size - inset) * place->scaleRealToVirtual[axis];
    }
}

static float ApplyX(const ScreenPlacement *place, double x, int32_t horzAlign)
{
    switch (horzAlign)
    {
    case ALIGN_MIN:
        return (float)(place->scaleVirtualToReal[0] * x + place->realViewableMin[0]);
    case ALIGN_CENTER:
        return (float)(place->scaleVirtualToReal[0] * x + place->realViewportSize[0] * 0.5);
    case ALIGN_MAX:
        return (float)(place->scaleVirtualToReal[0] * x + place->realViewableMax[0]);
    case ALIGN_FULLSCREEN:
        return (float)(place->scaleVirtualToFull[0] * x);
    case ALIGN_NOSCALE:
        return (float)x;
    case ALIGN_TO640:
        return (float)(place->scaleRealToVirtual[0] * x + place->virtualLeft);
    case ALIGN_CENTER_SAFE:
        return (float)(((double)place->realViewableMax[0] + place->realViewableMin[0]) * 0.5
            + place->scaleVirtualToReal[0] * x);
    default:
        return (float)(place->scaleVirtualToReal[0] * x + place->subScreenLeft + place->virtualLeft);
    }
}

static float ApplyY(const ScreenPlacement *place, double y, int32_t vertAlign)
{
    switch (vertAlign)
    {
    case ALIGN_MIN:
        return (float)(place->scaleVirtualToReal[1] * y + place->realViewableMin[1]);
    case ALIGN_CENTER:
        return (float)(place->scaleVirtualToReal[1] * y + place->realViewportSize[1] * 0.5);
    case ALIGN_MAX:
        return (float)(place->scaleVirtualToReal[1] * y + place->realViewableMax[1]);
    case ALIGN_FULLSCREEN:
        return (float)(place->scaleVirtualToFull[1] * y);
    case ALIGN_NOSCALE:
        return (float)y;
    case ALIGN_TO640:
        return (float)(place->scaleRealToVirtual[1] * y);
    case ALIGN_CENTER_SAFE:
        return (float)(((double)place->realViewableMax[1] + place->realViewableMin[1]) * 0.5
            + place->scaleVirtualToReal[1] * y);
    default:
        return (float)(place->scaleVirtualToReal[1] * y);
    }
}

static float ApplyHudScale(float value)
{
    return (float)((double)value * cg_hudSplitscreenScale);
}

// jb_mp_s: 0x1030DDD0
float ScrPlace_ApplyX(const ScreenPlacement *place, float x, int32_t horzAlign)
{
    return ApplyX(place, cg_hudSplitscreenOffsetsUseScale ? ApplyHudScale(x) : x, horzAlign);
}

// jb_mp_s: 0x1030DC80
float ScrPlace_ApplyY(const ScreenPlacement *place, float y, int32_t vertAlign)
{
    return ApplyY(place, cg_hudSplitscreenOffsetsUseScale ? ApplyHudScale(y) : y, vertAlign);
}

static float SizeScale(const ScreenPlacement *place, int32_t axis, int32_t align)
{
    switch (align)
    {
    case ALIGN_FULLSCREEN:
        return place->scaleVirtualToFull[axis];
    case ALIGN_NOSCALE:
        return 1.0f;
    case ALIGN_TO640:
        return place->scaleRealToVirtual[axis];
    default:
        return place->scaleVirtualToReal[axis];
    }
}

// jb_mp_s: 0x1030DF40
void ScrPlace_ApplyRect(const ScreenPlacement *place, float *x, float *y, float *w, float *h, int32_t horzAlign,
    int32_t vertAlign)
{
    *x = ScrPlace_ApplyX(place, *x, horzAlign);
    *y = ScrPlace_ApplyY(place, *y, vertAlign);
    // The size always gets the hud scale, whatever the dvar says.
    *w = (float)((double)ApplyHudScale(*w) * SizeScale(place, 0, horzAlign));
    *h = (float)((double)ApplyHudScale(*h) * SizeScale(place, 1, vertAlign));
}

} // namespace qos
