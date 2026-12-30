#pragma once

#include "r_rendercmds.h"

#include <cstdint>

namespace qos
{

// Draws the frame (0x103B95A0), then shows it (0x103B4670).
void RB_ExecuteRenderCommands(const GfxBackEndData *data);
void RB_SwapBuffers();
extern void (*rb_watchPresent)(bool isBefore, bool isShown); // called around Present; for gfxperf
// The commands of one layer. jb_mp_s: 0x103B4B30
void RB_ExecuteRenderCommandsLoop(const uint8_t *cmds, uint16_t layerBit);
void R_InitBackEndGlobals();
bool R_CreateGpuFence();
void R_DestroyGpuFence();

// Drawing, used by the commands and by the full-screen effects.
void RB_DrawStretchPic(const Material *material, float x, float y, float w, float h, float s0, float t0, float s1, float t1, uint32_t color);
void RB_DrawStretchPicRotate(const Material *material, float x, float y, float w, float h, float s0, float t0, float s1, float t1,
    float sinAngle, float cosAngle, uint32_t color);
void RB_DrawFullScreenColoredQuad(const Material *material, float s0, float t0, float s1, float t1, uint32_t color);
void RB_FullscreenFilter(const Material *material);
void RB_SetRenderTarget(GfxRenderTargetId target); // with its size
void RB_Set2D(); // after drawing what was collected
void RB_Set3D();
void RB_SetIdentity();
// One pixel wide, on the screen. jb_mp_s: 0x103B59B0
void RB_DrawLines2D(const GfxPointVertex (*lines)[2], int32_t count);

struct GfxDrawTextParms
{
    const char *text;
    float x, y;
    const Font_s *font;
    float xScale, yScale;
    float sinAngle, cosAngle;
    uint32_t color;
    int32_t maxLength;
    uint32_t renderFlags;
    int32_t cursorPos;
    char cursorLetter;
    float padding;
    uint32_t glowForcedColor;
    int32_t fxBirthTime;
    int32_t fxLetterTime;
    int32_t fxDecayStartTime;
    int32_t fxDecayDuration;
    bool blink;
};
void RB_DrawText2D(const GfxDrawTextParms &parms);

// Blur (rb_imagefilter.cpp). blurRadius is in pixels of a screen 480 high.
bool RB_GaussianFilterImage(float blurRadius, GfxRenderTargetId source, GfxRenderTargetId dest);
void RB_BlurScreen(float blurRadius);

} // namespace qos
