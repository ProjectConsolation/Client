#include "rb_backend.h"

#include "r_cinematic.h"
#include "r_init.h"
#include "rb_tess.h"

#include "database/zone/zone_registry.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <mutex>

#include <intrin.h>

namespace qos
{

constexpr float DEGREES_TO_RADIANS = 0.017453292f;

static GfxViewParms s_identityViewParms; // 0x10E27310

// jb_mp_s: 0x103BCCC0 (the parts for 2D)
void R_InitBackEndGlobals()
{
    s_identityViewParms = {};
    MatrixIdentity44(&s_identityViewParms.viewMatrix);
    MatrixIdentity44(&s_identityViewParms.projectionMatrix);
    MatrixIdentity44(&s_identityViewParms.viewProjectionMatrix);
    MatrixIdentity44(&s_identityViewParms.inverseViewProjectionMatrix);
}

// ---- GPU synchronization ----

bool R_CreateGpuFence()
{
    dx.flushGpuQueryIssued = false;
    const HRESULT hr = dx.device->CreateQuery(D3DQUERYTYPE_EVENT, &dx.flushGpuQuery);
    if (SUCCEEDED(hr))
        return true;
    R_Printf(CON_CHANNEL_GFX, "Event query creation failed: %s (0x%08x)\n", R_ErrorDescription(hr), (uint32_t)hr);
    return false;
}

void R_DestroyGpuFence()
{
    R_ReleaseCom(dx.flushGpuQuery);
    dx.flushGpuQueryIssued = false;
}

static bool IsGpuBusy()
{
    if (dx.flushGpuQueryIssued && dx.flushGpuQuery->GetData(nullptr, 0, D3DGETDATA_FLUSH) == S_FALSE)
        return true;
    dx.flushGpuQueryIssued = false;
    return false;
}

// jb_mp_s: 0x103BF1D0
static void R_FinishGpuSync()
{
    while (IsGpuBusy())
        YieldProcessor();
}

// jb_mp_s: 0x103B3260
static void R_InsertGpuFence()
{
    dx.flushGpuQuery->Issue(D3DISSUE_END);
    dx.flushGpuQueryIssued = true;
}

// jb_mp_s: 0x103B3C50
static void R_AdaptiveGpuSync()
{
    if (!IsGpuBusy())
    {
        dx.gpuSyncDelay = 127 * (std::max(dx.gpuSyncDelay - 20000, 0) / 128);
        return;
    }
    const uint32_t start = (uint32_t)__rdtsc();
    while (IsGpuBusy())
    {
        if ((int32_t)((uint32_t)__rdtsc() - start) < 0)
        {
            dx.flushGpuQueryIssued = false;
            break;
        }
        Sleep(1);
    }
    const int32_t elapsed = (int32_t)((uint32_t)__rdtsc() - start);
    if (elapsed >= 0)
        dx.gpuSyncDelay += elapsed / 32;
}

static bool UsesGpuSync()
{
    return rdv.r_smp_backend_allowed.current.enabled && !R_IsInRemoteScreenUpdate();
}

// ---- views and targets ----

void RB_Set2D()
{
    RB_EndSurfaceIfNeeded();
    R_Set2D(&gfxCmdBufSourceState);
}

void RB_Set3D()
{
    RB_EndSurfaceIfNeeded();
    R_Set3D(&gfxCmdBufSourceState);
}

// jb_mp_s: 0x103B4D90
void RB_SetIdentity()
{
    if (gfxCmdBufSourceState.viewMode == VIEW_MODE_IDENTITY)
        return;
    RB_EndSurfaceIfNeeded();
    R_SetIdentity(&gfxCmdBufSourceState, &s_identityViewParms);
}

void RB_SetRenderTarget(GfxRenderTargetId target)
{
    RB_EndSurfaceIfNeeded();
    R_SetRenderTargetSize(&gfxCmdBufSourceState, target);
    R_SetRenderTarget(&gfxCmdBufState, target);
}

static const GfxViewParms &GetViewParms3D()
{
    if (!gfxCmdBufSourceState.viewParms3D)
        R_Error(GFX_ERR_DROP, "3D drawing without a view");
    return *gfxCmdBufSourceState.viewParms3D;
}

// ---- pictures ----

// jb_mp_s: 0x103B7800
void RB_DrawStretchPic(const Material *material, float x, float y, float w, float h, float s0, float t0, float s1, float t1, uint32_t color)
{
    RB_SetTessTechnique(material, TECHNIQUE_UNLIT);
    const GfxQuadCorner corners[4] = { { x, y, s0, t0 }, { x + w, y, s1, t0 }, { x + w, y + h, s1, t1 }, { x, y + h, s0, t1 } };
    RB_AddQuad2D(corners, color);
}

// The texture turned by swapping its axes. jb_mp_s: 0x103B7470
static void RB_DrawStretchPicFlipST(const Material *material, float x, float y, float w, float h, float s0, float t0, float s1, float t1, uint32_t color)
{
    RB_SetTessTechnique(material, TECHNIQUE_UNLIT);
    const GfxQuadCorner corners[4] = { { x, y, s0, t0 }, { x + w, y, s0, t1 }, { x + w, y + h, s1, t1 }, { x, y + h, s1, t0 } };
    RB_AddQuad2D(corners, color);
}

// Turned around its first corner. jb_mp_s: 0x103B6DC0
void RB_DrawStretchPicRotate(const Material *material, float x, float y, float w, float h, float s0, float t0, float s1, float t1,
    float sinAngle, float cosAngle, uint32_t color)
{
    RB_SetTessTechnique(material, TECHNIQUE_UNLIT);
    const float wx = w * cosAngle, wy = w * sinAngle;
    const float hx = -h * sinAngle, hy = h * cosAngle;
    const GfxQuadCorner corners[4] = { { x, y, s0, t0 }, { x + wx, y + wy, s1, t0 }, { x + wx + hx, y + wy + hy, s1, t1 },
        { x + hx, y + hy, s0, t1 } };
    RB_AddQuad2D(corners, color);
}

// jb_mp_s: 0x103B8530
void RB_DrawFullScreenColoredQuad(const Material *material, float s0, float t0, float s1, float t1, uint32_t color)
{
    RB_Set2D();
    RB_DrawStretchPic(material, 0.0f, 0.0f, (float)gfxCmdBufSourceState.renderTargetWidth,
        (float)gfxCmdBufSourceState.renderTargetHeight, s0, t0, s1, t1, color);
    RB_EndTessSurface();
}

// jb_mp_s: 0x103B92C0
void RB_FullscreenFilter(const Material *material)
{
    R_UpdateCodeConstant(&gfxCmdBufSourceState, CONST_SRC_CODE_VIEWPORT_DIMENSIONS, 0.0f, 0.0f, 1.0f, 1.0f);
    RB_DrawFullScreenColoredQuad(material, 0.0f, 0.0f, 1.0f, 1.0f, COLOR_WHITE);
}

// ---- text ----

// ^0 to ^7, as R, G, B, A in memory. 0x104D8F48
static const uint32_t s_colorTable[8] = { 0xFF000000, 0xFF5C5CFF, 0xFF00FF00, 0xFF00FFFF, 0xFFFF0000, 0xFFFFFF00, 0xFFFF5CFF, 0xFFFFFFFF };

// jb_mp_s: 0x103B38C0
static uint32_t RB_LookupColor(char code)
{
    const int32_t index = code - '0';
    if (index < 8)
        return s_colorTable[index];
    return g_gfxHost.getTeamColor ? g_gfxHost.getTeamColor(index) : 0xFFFFFFFF;
}

static uint32_t GetColorForCode(char code, uint32_t textColor)
{
    if (code == '7')
        return textColor;
    const uint32_t rgba = RB_LookupColor(code);
    return (textColor & 0xFF000000) | (rgba & 0xFF) << 16 | (rgba & 0xFF00) | (rgba >> 16 & 0xFF);
}

// jb_mp_s: 0x103B3280
static uint32_t RB_GetGlowColor(uint32_t color)
{
    const auto scale = [](uint32_t channel) { return (uint32_t)((double)(channel & 0xFF) * 0.05999999865889549); };
    return (color & 0xFF000000) | scale(color >> 16) << 16 | scale(color >> 8) << 8 | scale(color);
}

struct PulseFXState
{
    bool visible = true;
    bool hideLastLetter = false;
    bool decaying = false;
    int32_t decayTimeElapsed = 0;
    int32_t maxLength;
    bool blink;
};

// jb_mp_s: 0x103B4520
static PulseFXState SetupPulseFXVars(const GfxDrawTextParms &parms)
{
    PulseFXState state;
    state.maxLength = parms.maxLength;
    state.blink = (parms.renderFlags & TEXT_RENDERFLAG_FX_DECODE) && parms.blink;
    if (!(parms.renderFlags & TEXT_RENDERFLAG_FX_DECODE))
        return state;
    const int32_t elapsed = gfxCmdBufSourceState.sceneDef.time - parms.fxBirthTime;
    const int32_t length = std::min(R_PrintStrlen(parms.text), parms.maxLength);
    if (elapsed > parms.fxDecayStartTime + parms.fxDecayDuration)
    {
        state.visible = false;
    }
    else if (elapsed <= parms.fxLetterTime * length)
    {
        if (!state.blink && parms.fxLetterTime > 0)
        {
            state.hideLastLetter = true;
            state.maxLength = elapsed / parms.fxLetterTime + 1;
        }
    }
    else if (elapsed > parms.fxDecayStartTime)
    {
        state.decaying = true;
        state.decayTimeElapsed = elapsed - parms.fxDecayStartTime;
    }
    return state;
}

// Turns a point around where the text starts.
struct TextRotation
{
    float startX, startY;
    float sinAngle, cosAngle;

    void Apply(float x, float y, float *outX, float *outY) const
    {
        const float dx = x - startX, dy = y - startY;
        *outX = cosAngle * dx + startX - sinAngle * dy;
        *outY = cosAngle * dy + startY + sinAngle * dx;
    }
};

// jb_mp_s: 0x103B7D30
static void RB_DrawGlyph(const Material *material, const Glyph *glyph, float x, float y, float w, float h, const TextRotation &rotation, uint32_t color)
{
    float rotatedX, rotatedY;
    rotation.Apply(x, y, &rotatedX, &rotatedY);
    RB_DrawStretchPicRotate(material, rotatedX, rotatedY, w, h, glyph->s0, glyph->t0, glyph->s1, glyph->t1,
        rotation.sinAngle, rotation.cosAngle, color);
}

// jb_mp_s: 0x103B85F0
static void RB_DrawCursor(const GfxDrawTextParms &parms, float x, float y, const TextRotation &rotation, uint32_t color)
{
    const int32_t time = g_gfxHost.getRealTime ? g_gfxHost.getRealTime() : 0;
    if ((time / 256) & 1)
        return;
    const Glyph *glyph = R_GetCharacterGlyph(parms.font, (uint8_t)parms.cursorLetter);
    float rotatedX, rotatedY;
    rotation.Apply(x, y, &rotatedX, &rotatedY);
    RB_DrawStretchPicRotate(parms.font->material, rotatedX, rotatedY + (float)glyph->y0 * parms.yScale,
        (float)glyph->pixelWidth * parms.xScale, (float)glyph->pixelHeight * parms.yScale, glyph->s0, glyph->t0, glyph->s1,
        glyph->t1, rotation.sinAngle, rotation.cosAngle, color);
}

// icon: the text behind the ^. Returns the width. jb_mp_s: 0x103B7D90
static float RB_DrawHudIcon(const char *icon, float x, float y, const GfxDrawTextParms &parms, const TextRotation &rotation, uint32_t color)
{
    const bool flipped = icon[0] != 1;
    const int32_t pixelHeight = parms.font->pixelHeight;
    const float w = (float)((pixelHeight * (icon[1] - 16) + 16) / 32) * parms.xScale;
    const float h = (float)((pixelHeight * (icon[2] - 16) + 16) / 32) * parms.yScale;
    float rotatedX, rotatedY;
    rotation.Apply(x, y, &rotatedX, &rotatedY);
    RB_DrawStretchPicRotate(R_DecodeTextMaterial(&icon[3]), rotatedX, rotatedY - ((float)pixelHeight * parms.yScale + h) * 0.5f,
        w, h, flipped ? 1.0f : 0.0f, 0.0f, flipped ? 0.0f : 1.0f, 1.0f, rotation.sinAngle, rotation.cosAngle, color);
    return w;
}

enum TextPass : int32_t
{
    TEXT_PASS_LETTERS = 0,
    TEXT_PASS_GLOW = 1,
};

static void RB_DrawTextPass(const GfxDrawTextParms &parms, const PulseFXState &fx, TextPass passType, const TextRotation &rotation)
{
    const Font_s *font = parms.font;
    const uint32_t flags = parms.renderFlags;
    const float xScale = parms.xScale, yScale = parms.yScale;
    const bool monospace = (flags & TEXT_RENDERFLAG_FORCEMONOSPACE) != 0;
    const float monospaceWidth = monospace ? (float)R_GetCharacterGlyph(font, 'o')->dx : 0.0f;
    const float padding = flags & TEXT_RENDERFLAG_PADDING ? parms.padding * xScale : 0.0f;
    float x = rotation.startX, y = rotation.startY;
    uint32_t color = parms.color;
    int32_t position = 0; // colour codes count too
    int32_t remaining = fx.maxLength;
    const char *text = parms.text;
    while (*text && remaining)
    {
        const uint32_t letter = R_ReadCharFromString(&text);
        if (letter == '^' && R_IsColorCode(text))
        {
            color = GetColorForCode(*text++, parms.color);
            position += 2;
            continue;
        }
        if (fx.hideLastLetter && remaining == 1)
            continue; // nothing more is drawn, but colour codes still apply to the cursor
        if (letter == '^' && (*text == 1 || *text == 2))
        {
            x += RB_DrawHudIcon(text, x, y, parms, rotation, color) + padding;
            text += TEXT_ICON_BYTES;
            ++position;
            --remaining;
            continue;
        }
        if (letter == '\n')
        {
            x = rotation.startX;
            y += (float)font->pixelHeight * yScale;
            continue;
        }
        if (letter == '\r')
        {
            x = rotation.startX;
            continue;
        }

        const Glyph *glyph = R_GetCharacterGlyph(font, letter);
        const float glyphX = x + (float)glyph->x0 * xScale;
        const float glyphY = y + (float)glyph->y0 * yScale;
        const float w = (float)glyph->pixelWidth * xScale;
        const float h = (float)glyph->pixelHeight * yScale;
        uint32_t letterColor = color;
        if (fx.decaying)
        {
            const float alpha = 1.0f - (float)fx.decayTimeElapsed / (float)parms.fxDecayDuration;
            letterColor = (color & 0x00FFFFFF) | (uint32_t)R_FloatToByte(alpha) << 24;
        }
        if (passType == TEXT_PASS_LETTERS)
        {
            if (flags & TEXT_RENDERFLAG_DROPSHADOW)
            {
                const float offset = flags & TEXT_RENDERFLAG_GLOW_FORCE_COLOR ? 2.0f : 1.0f;
                RB_DrawGlyph(font->material, glyph, glyphX + offset, glyphY + offset, w, h, rotation, parms.color & 0xFF000000);
            }
            RB_DrawGlyph(font->material, glyph, glyphX, glyphY, w, h, rotation, letterColor);
            if ((flags & TEXT_RENDERFLAG_CURSOR) && position == parms.cursorPos)
                RB_DrawCursor(parms, glyphX, y, rotation, letterColor);
        }
        else
        {
            static const float offsets[4][2] = { { -1.0f, -1.0f }, { -1.0f, 1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f } }; // 0x104D8F70
            const uint32_t glowColor = flags & TEXT_RENDERFLAG_GLOW_FORCE_COLOR
                ? (letterColor & 0xFF000000) | (parms.glowForcedColor & 0x00FFFFFF)
                : RB_GetGlowColor(letterColor);
            // The DLL does not scale these two.
            const float resizeX = (float)glyph->pixelWidth * -0.75f * 0.5f;
            const float resizeY = (float)glyph->pixelHeight * -0.125f * 0.5f;
            for (const float *offset : offsets)
                RB_DrawGlyph(font->glowMaterial, glyph, glyphX + resizeX + offset[0] * 2.0f * xScale,
                    glyphY + resizeY + offset[1] * 2.0f * yScale, w * 1.75f, h * 1.125f, rotation, glowColor);
        }
        x += (monospace ? monospaceWidth : (float)glyph->dx) * xScale + padding;
        ++position;
        --remaining;
    }
    if ((flags & TEXT_RENDERFLAG_CURSOR) && position == parms.cursorPos)
        RB_DrawCursor(parms, x, y, rotation, parms.color);
}

// jb_mp_s: 0x103B8730
void RB_DrawText2D(const GfxDrawTextParms &parms)
{
    const PulseFXState fx = SetupPulseFXVars(parms);
    if (!fx.visible)
        return;
    const int32_t elapsed = gfxCmdBufSourceState.sceneDef.time - parms.fxBirthTime;
    if (fx.blink && elapsed < 400 && elapsed % 60 > 30)
        return;
    const TextRotation rotation = { parms.x - parms.xScale * 0.5f, parms.y - parms.yScale * 0.5f, parms.sinAngle, parms.cosAngle };
    RB_DrawTextPass(parms, fx, TEXT_PASS_LETTERS, rotation);
    if (parms.renderFlags & TEXT_RENDERFLAG_GLOW)
        RB_DrawTextPass(parms, fx, TEXT_PASS_GLOW, rotation);
}

// ---- commands ----

// jb_mp_s: 0x103B4C60
static void RB_SetMaterialColorCmd(const GfxCmdSetMaterialColor *cmd)
{
    RB_EndSurfaceIfNeeded();
    R_SetCodeConstantFromVec4(&gfxCmdBufSourceState, CONST_SRC_CODE_MATERIAL_COLOR, cmd->color);
}

static void SetSavedScreenTime(int32_t screenTimerId)
{
    if (screenTimerId < 0 || screenTimerId >= (int32_t)std::size(rgp.savedScreenTimes))
        R_Error(GFX_ERR_DROP, "Saved screen %i does not exist\n", screenTimerId);
    rgp.savedScreenTimes[screenTimerId] = gfxCmdBufSourceState.sceneDef.time;
}

// jb_mp_s: 0x103B4D00
static void RB_SaveScreenCmd(const GfxCmdSaveScreen *cmd)
{
    RB_EndSurfaceIfNeeded();
    R_CopyRenderTargetToImage(&gfxCmdBufState, gfxRenderTargets[R_RENDERTARGET_SAVED_SCREEN].image);
    SetSavedScreenTime(cmd->screenTimerId);
}

// jb_mp_s: 0x103B4CC0 (it copies nothing)
static void RB_SaveScreenSectionCmd(const GfxCmdSaveScreenSection *cmd)
{
    RB_EndSurfaceIfNeeded();
    SetSavedScreenTime(cmd->screenTimerId);
}

// jb_mp_s: 0x103B4D40
static void RB_ClearScreenCmd(const GfxCmdClearScreen *cmd)
{
    RB_EndSurfaceIfNeeded();
    R_ClearScreen(gfxCmdBufState.prim.device, cmd->whichToClear, cmd->color, cmd->depth, cmd->stencil);
}

// jb_mp_s: 0x103B4C10
static void RB_SetViewportCmd(const GfxCmdSetViewport *cmd)
{
    RB_EndSurfaceIfNeeded();
    const GfxViewport &viewport = cmd->viewport;
    R_SetViewportValues(&gfxCmdBufSourceState, viewport.x, viewport.y, viewport.width, viewport.height);
}

// jb_mp_s: 0x103B6A00
static void RB_StretchPicRotateXYCmd(const GfxCmdStretchPicRotateXY *cmd)
{
    RB_SetTessTechnique(cmd->material, TECHNIQUE_UNLIT);
    const float halfW = cmd->w * 0.5f, halfH = cmd->h * 0.5f;
    const float centerX = cmd->x + halfW, centerY = cmd->y + halfH;
    const float angle = cmd->rotation * DEGREES_TO_RADIANS;
    const float cosAngle = cosf(angle), sinAngle = sinf(angle);
    const float wx = cosAngle * halfW, wy = sinAngle * halfW;
    const float hx = -halfH * sinAngle, hy = cosAngle * halfH;
    const GfxQuadCorner corners[4] = {
        { centerX - wx - hx, centerY - wy - hy, cmd->s0, cmd->t0 },
        { centerX + wx - hx, centerY + wy - hy, cmd->s1, cmd->t0 },
        { centerX + wx + hx, centerY + wy + hy, cmd->s1, cmd->t1 },
        { centerX - wx + hx, centerY - wy + hy, cmd->s0, cmd->t1 },
    };
    RB_AddQuad2D(corners, cmd->color);
}

// jb_mp_s: 0x103B6650
static void RB_StretchPicRotateSTCmd(const GfxCmdStretchPicRotateST *cmd)
{
    RB_SetTessTechnique(cmd->material, TECHNIQUE_UNLIT);
    const float angle = cmd->rotation * DEGREES_TO_RADIANS;
    const float cosRadius = cosf(angle) * cmd->radiusST, sinRadius = sinf(angle) * cmd->radiusST;
    const float sx = cosRadius * cmd->scaleFinalS, tx = sinRadius * cmd->scaleFinalT;
    const float sy = -sinRadius * cmd->scaleFinalS, ty = cosRadius * cmd->scaleFinalT;
    const float s = cmd->centerS, t = cmd->centerT;
    const float x = cmd->x, y = cmd->y, w = cmd->w, h = cmd->h;
    const GfxQuadCorner corners[4] = {
        { x, y, s - sx - sy, t - tx - ty },
        { x + w, y, s + sx - sy, t + tx - ty },
        { x + w, y + h, s + sx + sy, t + tx + ty },
        { x, y + h, s - sx + sy, t - tx + ty },
    };
    RB_AddQuad2D(corners, cmd->color);
}

// jb_mp_s: 0x103B41F0, 0x103B3D30
static void RB_StretchRawCmd(const GfxCmdStretchRaw *cmd)
{
    std::lock_guard lock(g_dxDeviceLock);
    IDirect3DDevice9 *device = gfxCmdBufState.prim.device;
    IDirect3DSurface9 *surface = nullptr;
    if (FAILED(device->CreateOffscreenPlainSurface(cmd->cols, cmd->rows, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &surface, nullptr)))
        return;
    D3DLOCKED_RECT rect;
    if (SUCCEEDED(surface->LockRect(&rect, nullptr, D3DLOCK_DISCARD)))
    {
        const uint8_t *source = cmd->data;
        for (int32_t row = 0; row < cmd->rows; ++row)
        {
            uint32_t *dest = (uint32_t *)((uint8_t *)rect.pBits + (ptrdiff_t)rect.Pitch * row);
            for (int32_t col = 0; col < cmd->cols; ++col, source += 4)
                dest[col] = source[2] | source[1] << 8 | source[0] << 16 | (uint32_t)source[3] << 24;
        }
        surface->UnlockRect();
        const RECT destRect = { cmd->x, cmd->y, cmd->x + cmd->w, cmd->y + cmd->h };
        device->StretchRect(surface, nullptr, gfxRenderTargets[R_RENDERTARGET_FRAME_BUFFER].surface.color, &destRect, D3DTEXF_LINEAR);
    }
    surface->Release();
}

// jb_mp_s: 0x103B6490
static void RB_DrawQuadPicCmd(const GfxCmdDrawQuadPic *cmd)
{
    RB_SetTessTechnique(cmd->material, TECHNIQUE_UNLIT);
    const GfxQuadCorner corners[4] = {
        { cmd->verts[0][0], cmd->verts[0][1], 0.0f, 0.0f },
        { cmd->verts[1][0], cmd->verts[1][1], 1.0f, 0.0f },
        { cmd->verts[2][0], cmd->verts[2][1], 1.0f, 1.0f },
        { cmd->verts[3][0], cmd->verts[3][1], 0.0f, 1.0f },
    };
    RB_AddQuad2D(corners, cmd->color);
}

// jb_mp_s: 0x103B9360
static void RB_DrawText2DCmd(const GfxCmdDrawText2D *cmd)
{
    const float angle = cmd->rotation * DEGREES_TO_RADIANS;
    GfxDrawTextParms parms{};
    parms.text = cmd->text;
    parms.x = cmd->x;
    parms.y = cmd->y;
    parms.font = cmd->font;
    parms.xScale = cmd->xScale;
    parms.yScale = cmd->yScale;
    parms.sinAngle = sinf(angle);
    parms.cosAngle = cosf(angle);
    parms.color = cmd->color;
    parms.maxLength = cmd->maxChars;
    parms.renderFlags = cmd->renderFlags;
    parms.cursorPos = cmd->cursorPos;
    parms.cursorLetter = cmd->cursorLetter;
    parms.padding = cmd->padding;
    parms.glowForcedColor = cmd->glowForceColor;
    parms.fxBirthTime = cmd->fxBirthTime;
    parms.fxLetterTime = cmd->fxLetterTime;
    parms.fxDecayStartTime = cmd->fxDecayStartTime;
    parms.fxDecayDuration = cmd->fxDecayDuration;
    parms.blink = cmd->blink;
    RB_DrawText2D(parms);
}

// Four corners: 0, s, s and t, t (as in RB_AddQuad2D).
static void RB_AddQuad(const float corners[4][4], const float st[4][2], const uint32_t colors[4], const uint16_t order[6])
{
    RB_CheckTessOverflow(4, 6);
    const int32_t first = tess.vertexCount;
    for (int32_t i = 0; i < 6; ++i)
        tess.indices[tess.indexCount + i] = (uint16_t)(first + order[i]);
    for (int32_t i = 0; i < 4; ++i)
        RB_SetTessVertex(&tess.verts[first + i], corners[i][0], corners[i][1], corners[i][2], corners[i][3], colors[i], st[i][0], st[i][1]);
    tess.vertexCount += 4;
    tess.indexCount += 6;
}

static const uint16_t s_quadOrder[6] = { 3, 0, 2, 2, 0, 1 };
static const uint16_t s_flatOrder[6] = { 1, 0, 2, 2, 0, 3 };
static const float s_stripST[4][2] = { { 0.0f, 0.0f }, { 0.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, 0.0f } };

// jb_mp_s: 0x103B85B0, 0x103B79E0, 0x103B4E80
static void RB_DrawText3DCmd(const GfxCmdDrawText3D *cmd)
{
    RB_Set3D();
    RB_SetTessTechnique(cmd->font->material, TECHNIQUE_UNLIT);
    const float *xStep = cmd->xPixelStep, *yStep = cmd->yPixelStep;
    float origin[3];
    for (int32_t i = 0; i < 3; ++i)
        origin[i] = cmd->org[i] - xStep[i] * 0.5f - yStep[i] * 0.5f;
    const uint32_t colors[4] = { cmd->color, cmd->color, cmd->color, cmd->color };
    for (const char *text = cmd->text; *text;)
    {
        const Glyph *glyph = R_GetCharacterGlyph(cmd->font, R_ReadCharFromString(&text));
        float corners[4][4];
        for (int32_t i = 0; i < 3; ++i)
        {
            const float corner = origin[i] + xStep[i] * (float)glyph->x0 + yStep[i] * (float)glyph->y0;
            const float w = xStep[i] * (float)glyph->pixelWidth, h = yStep[i] * (float)glyph->pixelHeight;
            corners[0][i] = corner;
            corners[1][i] = corner + w;
            corners[2][i] = corner + w + h;
            corners[3][i] = corner + h;
            origin[i] += xStep[i] * (float)glyph->dx;
        }
        for (float *corner : corners)
            corner[3] = 1.0f;
        const float st[4][2] = { { glyph->s0, glyph->t0 }, { glyph->s1, glyph->t0 }, { glyph->s1, glyph->t1 }, { glyph->s0, glyph->t1 } };
        RB_AddQuad(corners, st, colors, s_quadOrder);
    }
    RB_EndSurfaceIfNeeded();
}

static void DrawSavedScreen(const Material *material, float s0, float t0, float ds, float dt, uint32_t color)
{
    R_SetCodeImageTexture(&gfxCmdBufSourceState, TEXTURE_SRC_CODE_FEEDBACK, gfxRenderTargets[R_RENDERTARGET_SAVED_SCREEN].image);
    RB_DrawStretchPic(material, 0.0f, 0.0f, (float)gfxCmdBufSourceState.renderTargetWidth * ds,
        (float)gfxCmdBufSourceState.renderTargetHeight * dt, s0, t0, s0 + ds, t0 + dt, color);
}

// jb_mp_s: 0x103B8100
static void RB_BlendSavedScreenBlurredCmd(const GfxCmdBlendSavedScreenBlurred *cmd)
{
    RB_EndSurfaceIfNeeded();
    if (cmd->screenTimerId < 0 || cmd->screenTimerId >= (int32_t)std::size(rgp.savedScreenTimes))
        R_Error(GFX_ERR_DROP, "Saved screen %i does not exist\n", cmd->screenTimerId);
    const int32_t elapsed = gfxCmdBufSourceState.sceneDef.time - rgp.savedScreenTimes[cmd->screenTimerId];
    if (elapsed < 0 || elapsed >= cmd->fadeMsec)
        return;
    const float alpha = std::min(powf(0.01f, (float)elapsed / (float)cmd->fadeMsec), 0.99f);
    DrawSavedScreen(rgp.shellShockBlurredMaterial, cmd->s0, cmd->t0, cmd->ds, cmd->dt, (uint32_t)R_FloatToByte(alpha) << 24 | 0x00FFFFFF);
}

// jb_mp_s: 0x103B7FB0
static void RB_BlendSavedScreenFlashedCmd(const GfxCmdBlendSavedScreenFlashed *cmd)
{
    RB_EndSurfaceIfNeeded();
    const uint32_t whiteout = R_FloatToByte(cmd->intensityWhiteout);
    const uint32_t screengrab = R_FloatToByte(cmd->intensityScreengrab);
    DrawSavedScreen(rgp.shellShockFlashedMaterial, cmd->s0, cmd->t0, cmd->ds, cmd->dt,
        whiteout | whiteout << 8 | whiteout << 16 | screengrab << 24);
}

static void TransformPoint(const float *point, const GfxMatrix &matrix, float *out)
{
    for (int32_t i = 0; i < 4; ++i)
        out[i] = point[0] * matrix.m[0][i] + point[1] * matrix.m[1][i] + point[2] * matrix.m[2][i] + matrix.m[3][i];
}

// jb_mp_s: 0x103B7F70, 0x103B61B0, 0x103B5D50
static void RB_DrawPointsCmd(const GfxCmdDrawPoints *cmd)
{
    if (cmd->dimensions == 2)
    {
        RB_SetTessTechnique(rgp.whiteMaterial, TECHNIQUE_UNLIT);
        const float half = (float)cmd->size * 0.5f;
        for (int32_t i = 0; i < cmd->pointCount; ++i)
        {
            const float x = cmd->verts[i].xyz[0], y = cmd->verts[i].xyz[1], z = cmd->verts[i].xyz[2];
            const float corners[4][4] = { { x - half, y - half, z, 1.0f }, { x - half, y + half, z, 1.0f },
                { x + half, y + half, z, 1.0f }, { x + half, y - half, z, 1.0f } };
            const uint32_t color = cmd->verts[i].color;
            const uint32_t colors[4] = { color, color, color, color };
            RB_AddQuad(corners, s_stripST, colors, s_flatOrder);
        }
        return;
    }
    const GfxMatrix &viewProjection = GetViewParms3D().viewProjectionMatrix;
    RB_SetTessTechnique(rgp.pointMaterial, TECHNIQUE_UNLIT);
    RB_SetIdentity();
    const float sizeX = (float)cmd->size / (float)gfxCmdBufSourceState.renderTargetWidth;
    const float sizeY = (float)cmd->size / (float)gfxCmdBufSourceState.renderTargetHeight;
    for (int32_t i = 0; i < cmd->pointCount; ++i)
    {
        float p[4];
        TransformPoint(cmd->verts[i].xyz, viewProjection, p);
        const float dx = p[3] * sizeX, dy = p[3] * sizeY, z = p[2] - p[3] * 0.001f;
        const float corners[4][4] = { { p[0] - dx, p[1] - dy, z, p[3] }, { p[0] - dx, p[1] + dy, z, p[3] },
            { p[0] + dx, p[1] + dy, z, p[3] }, { p[0] + dx, p[1] - dy, z, p[3] } };
        const uint32_t color = cmd->verts[i].color;
        const uint32_t colors[4] = { color, color, color, color };
        RB_AddQuad(corners, s_stripST, colors, s_quadOrder);
    }
    RB_EndSurfaceIfNeeded();
}

static void Normalize2D(float *x, float *y)
{
    const float length = sqrtf(*x * *x + *y * *y);
    if (length == 0.0f)
        return;
    *x /= length;
    *y /= length;
}

void RB_DrawLines2D(const GfxPointVertex (*lines)[2], int32_t count)
{
    RB_SetTessTechnique(rgp.whiteMaterial, TECHNIQUE_UNLIT);
    for (int32_t i = 0; i < count; ++i)
    {
        const GfxPointVertex &a = lines[i][0], &b = lines[i][1];
        float dx = b.xyz[1] - a.xyz[1], dy = a.xyz[0] - b.xyz[0];
        Normalize2D(&dx, &dy);
        dx *= 0.5f;
        dy *= 0.5f;
        const float corners[4][4] = { { a.xyz[0] - dx, a.xyz[1] - dy, a.xyz[2], 1.0f }, { b.xyz[0] - dx, b.xyz[1] - dy, b.xyz[2], 1.0f },
            { b.xyz[0] + dx, b.xyz[1] + dy, b.xyz[2], 1.0f }, { a.xyz[0] + dx, a.xyz[1] + dy, a.xyz[2], 1.0f } };
        const uint32_t colors[4] = { a.color, b.color, b.color, a.color };
        RB_AddQuad(corners, s_stripST, colors, s_flatOrder);
    }
}

// jb_mp_s: 0x103B7F20, 0x103B52D0
static void RB_DrawLinesCmd(const GfxCmdDrawLines *cmd)
{
    if (cmd->dimensions == 2)
        return RB_DrawLines2D(cmd->verts, cmd->lineCount); // whatever width says
    const GfxMatrix &viewProjection = GetViewParms3D().viewProjectionMatrix;
    RB_SetTessTechnique(rgp.lineMaterial, TECHNIQUE_UNLIT);
    RB_SetIdentity();
    const float widthX = (float)cmd->width / (float)gfxCmdBufSourceState.renderTargetWidth;
    const float widthY = (float)cmd->width / (float)gfxCmdBufSourceState.renderTargetHeight;
    for (int32_t i = 0; i < cmd->lineCount; ++i)
    {
        float a[4], b[4];
        TransformPoint(cmd->verts[i][0].xyz, viewProjection, a);
        TransformPoint(cmd->verts[i][1].xyz, viewProjection, b);
        float dx = b[1] * a[3] - b[3] * a[1], dy = b[3] * a[0] - b[0] * a[3];
        Normalize2D(&dx, &dy);
        dx *= widthX;
        dy *= widthY;
        const float corners[4][4] = { { a[0] - dx * a[3], a[1] - dy * a[3], a[2], a[3] }, { b[0] - dx * b[3], b[1] - dy * b[3], b[2], b[3] },
            { b[0] + dx * b[3], b[1] + dy * b[3], b[2], b[3] }, { a[0] + dx * a[3], a[1] + dy * a[3], a[2], a[3] } };
        const uint32_t colorA = cmd->verts[i][0].color, colorB = cmd->verts[i][1].color;
        const uint32_t colors[4] = { colorA, colorB, colorB, colorA };
        RB_AddQuad(corners, s_stripST, colors, s_quadOrder);
    }
    RB_EndSurfaceIfNeeded();
}

static uint32_t PackNormal(const float *normal)
{
    const auto pack = [](float value) { return (uint32_t)(uint8_t)(int32_t)(value * 127.0 + 127.5); };
    return pack(normal[0]) | pack(normal[1]) << 8 | pack(normal[2]) << 16 | 0x3Fu << 24;
}

// jb_mp_s: 0x103B7EC0, 0x103B5120
static void RB_DrawTrianglesCmd(const GfxCmdDrawTriangles *cmd)
{
    RB_Set3D();
    RB_SetTessTechnique(cmd->material, cmd->techType);
    RB_CheckTessOverflow(cmd->vertexCount, cmd->indexCount);
    const int32_t count = cmd->vertexCount;
    const float *xyzw = (const float *)(cmd + 1);
    const float *normals = xyzw + 4 * count;
    const uint32_t *colors = (const uint32_t *)(normals + 3 * count);
    const float *st = (const float *)(colors + count);
    const uint16_t *indices = (const uint16_t *)(st + 2 * count);
    for (int32_t i = 0; i < cmd->indexCount; ++i)
        tess.indices[tess.indexCount + i] = (uint16_t)(tess.vertexCount + indices[i]);
    for (int32_t i = 0; i < count; ++i)
    {
        GfxVertex *vertex = &tess.verts[tess.vertexCount + i];
        RB_SetTessVertex(vertex, xyzw[4 * i], xyzw[4 * i + 1], xyzw[4 * i + 2], xyzw[4 * i + 3], colors[i], st[2 * i], st[2 * i + 1]);
        vertex->normal = PackNormal(&normals[3 * i]);
    }
    tess.indexCount += cmd->indexCount;
    tess.vertexCount += count;
    RB_EndSurfaceIfNeeded();
}

// jb_mp_s: 0x103B4BB0
static void RB_ProjectionSetCmd(const GfxCmdProjectionSet *cmd)
{
    if (cmd->projection == 0)
        RB_Set2D();
    else if (cmd->projection == 1)
        RB_Set3D();
}

// jb_mp_s: 0x103B4E00
static void RB_DrawScaleformCmd(const GfxCmdDrawScaleform *cmd)
{
    RB_EndSurfaceIfNeeded();
    if (cmd->player && !g_gfxHost.drawScaleform)
        R_Error(GFX_ERR_DROP, "There is no player for Scaleform movies\n");
    if (cmd->player && cmd->wholeDisplay)
        g_gfxHost.drawScaleform(gfxCmdBufState.prim.device, cmd->player, 0, 0, (int32_t)vidConfig.displayWidth, (int32_t)vidConfig.displayHeight);
    else if (cmd->player)
        g_gfxHost.drawScaleform(gfxCmdBufState.prim.device, cmd->player, cmd->x, cmd->y, cmd->w, cmd->h);
    // The movie changed the device behind the state's back.
    const GfxRenderTargetId target = gfxCmdBufState.renderTargetId;
    R_InitCmdBufState(&gfxCmdBufState);
    // SUQOS: DEVIATION - the DLL leaves target and viewport to the next frame. This way pictures after a movie work too.
    RB_SetRenderTarget(target);
    R_Set2D(&gfxCmdBufSourceState);
}

static void RB_ExecuteCommand(const GfxCmdHeader *header, uint16_t id)
{
    switch (id)
    {
    case RC_SET_MATERIAL_COLOR: RB_SetMaterialColorCmd((const GfxCmdSetMaterialColor *)header); break;
    case RC_SAVE_SCREEN: RB_SaveScreenCmd((const GfxCmdSaveScreen *)header); break;
    case RC_SAVE_SCREEN_SECTION: RB_SaveScreenSectionCmd((const GfxCmdSaveScreenSection *)header); break;
    case RC_CLEAR_SCREEN: RB_ClearScreenCmd((const GfxCmdClearScreen *)header); break;
    case RC_SET_VIEWPORT: RB_SetViewportCmd((const GfxCmdSetViewport *)header); break;
    case RC_STRETCH_PIC: // 0x103B82F0
    {
        const GfxCmdStretchPic *cmd = (const GfxCmdStretchPic *)header;
        RB_DrawStretchPic(cmd->material, cmd->x, cmd->y, cmd->w, cmd->h, cmd->s0, cmd->t0, cmd->s1, cmd->t1, cmd->color);
        break;
    }
    case RC_STRETCH_PIC_FLIP_ST: // 0x103B8290
    {
        const GfxCmdStretchPic *cmd = (const GfxCmdStretchPic *)header;
        RB_DrawStretchPicFlipST(cmd->material, cmd->x, cmd->y, cmd->w, cmd->h, cmd->s0, cmd->t0, cmd->s1, cmd->t1, cmd->color);
        break;
    }
    case RC_STRETCH_PIC_ROTATE_XY: RB_StretchPicRotateXYCmd((const GfxCmdStretchPicRotateXY *)header); break;
    case RC_STRETCH_PIC_ROTATE_ST: RB_StretchPicRotateSTCmd((const GfxCmdStretchPicRotateST *)header); break;
    case RC_STRETCH_RAW: RB_StretchRawCmd((const GfxCmdStretchRaw *)header); break;
    case RC_DRAW_QUAD_PIC: RB_DrawQuadPicCmd((const GfxCmdDrawQuadPic *)header); break;
    case RC_DRAW_FULL_SCREEN_COLORED_QUAD: // 0x103B86B0
    {
        const GfxCmdDrawFullScreenColoredQuad *cmd = (const GfxCmdDrawFullScreenColoredQuad *)header;
        RB_DrawFullScreenColoredQuad(cmd->material, cmd->s0, cmd->t0, cmd->s1, cmd->t1, cmd->color);
        break;
    }
    case RC_DRAW_TEXT_2D: RB_DrawText2DCmd((const GfxCmdDrawText2D *)header); break;
    case RC_DRAW_TEXT_3D: RB_DrawText3DCmd((const GfxCmdDrawText3D *)header); break;
    case RC_BLEND_SAVED_SCREEN_BLURRED: RB_BlendSavedScreenBlurredCmd((const GfxCmdBlendSavedScreenBlurred *)header); break;
    case RC_BLEND_SAVED_SCREEN_FLASHED: RB_BlendSavedScreenFlashedCmd((const GfxCmdBlendSavedScreenFlashed *)header); break;
    case RC_DRAW_POINTS: RB_DrawPointsCmd((const GfxCmdDrawPoints *)header); break;
    case RC_DRAW_LINES: RB_DrawLinesCmd((const GfxCmdDrawLines *)header); break;
    case RC_DRAW_TRIANGLES: RB_DrawTrianglesCmd((const GfxCmdDrawTriangles *)header); break;
    case RC_PROJECTION_SET: RB_ProjectionSetCmd((const GfxCmdProjectionSet *)header); break;
    case RC_DRAW_SCALEFORM: RB_DrawScaleformCmd((const GfxCmdDrawScaleform *)header); break;
    default: R_Error(GFX_ERR_DROP, "Unknown render command %i\n", id);
    }
}

// jb_mp_s: 0x103B4B30
void RB_ExecuteRenderCommandsLoop(const uint8_t *cmds, uint16_t layerBit)
{
    for (;;)
    {
        const GfxCmdHeader *header = (const GfxCmdHeader *)cmds;
        const uint16_t id = header->id & (uint16_t)~RC_LAYER_BIT;
        if (id == RC_END_OF_LIST)
            break;
        if ((header->id & RC_LAYER_BIT) == layerBit || id == RC_PROJECTION_SET)
            RB_ExecuteCommand(header, id);
        cmds += header->byteCount;
    }
    RB_EndSurfaceIfNeeded();
}

// ---- frames ----

// jb_mp_s: 0x103B40F0
static void RB_UpdateBackEndDvarOptions()
{
    bool filterChanged = false;
    for (GfxDvar *dvar : { &rdv.r_texFilterAnisoMax, &rdv.r_texFilterDisable, &rdv.r_texFilterAnisoMin, &rdv.r_texFilterMipMode,
             &rdv.r_texFilterMipBias })
        filterChanged |= R_CheckDvarModified(dvar);
    if (filterChanged)
        R_SetTextureFilterDvars();
    if (R_CheckDvarModified(&rdv.r_outdoorFeather))
    {
        const float feather = rdv.r_outdoorFeather.current.value;
        R_SetCodeConstant(&gfxCmdBufSourceState, CONST_SRC_CODE_OUTDOOR_FEATHER_PARMS, feather, feather, feather, feather);
    }
    if (R_CheckDvarModified(&rdv.r_aaAlpha) && gfxMetrics.hasTransparencyMsaa)
        R_HW_SetAlphaAntiAliasingState(gfxCmdBufState.prim.device, gfxCmdBufState.activeStateBits[0]);
    // 0x104BC6B0
    static const float debugShaderConsts[5][4] = { { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f },
        { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } };
    R_SetCodeConstantFromVec4(&gfxCmdBufSourceState, CONST_SRC_CODE_DEBUG_BUMPMAP, debugShaderConsts[rdv.r_debugShader.current.integer]);
}

// jb_mp_s: 0x103B4470
static void RB_BeginFrame()
{
    if (UsesGpuSync() && dx.gpuSync == GPU_SYNC_BEGINNING)
    {
        R_FinishGpuSync();
        R_InsertGpuFence();
    }
    dx.inScene = true;
    dx.device->BeginScene();
    RB_Cinematic_UpdateFrame();
    tess.indexCount = 0;
    tess.vertexCount = 0;
}

// jb_mp_s: 0x103B9460
static void RB_DrawFrame(const GfxBackEndData *data)
{
    R_BeginFrameState(data);
    if (rdv.r_skipBackEnd.current.enabled)
    {
        static const float black[4] = {};
        R_ClearScreen(dx.device, D3DCLEAR_TARGET, black, 0.0f, 0);
        R_UnbindAllImages(&gfxCmdBufState);
        return;
    }
    R_UnbindAllImages(&gfxCmdBufState);
    if (data->viewInfoCount)
    {
        if (!g_gfxHost.draw3D)
            R_Error(GFX_ERR_DROP, "There is a 3D view, but nothing that draws it\n");
        g_gfxHost.draw3D(data);
    }
    R_InitCmdBufState(&gfxCmdBufState);
    RB_SetRenderTarget(gfxCmdBufSourceState.renderTarget2D);
    gfxCmdBufSourceState.sceneViewport = { 0, 0, (int32_t)vidConfig.displayWidth, (int32_t)vidConfig.displayHeight };
    RB_ExecuteRenderCommandsLoop(data->commands.cmds, 0);
    R_InitCmdBufState(&gfxCmdBufState);
    R_UnbindAllImages(&gfxCmdBufState);
}

// jb_mp_s: 0x103B95A0
void RB_ExecuteRenderCommands(const GfxBackEndData *data)
{
    if (dx.deviceLost)
        return;
    const HRESULT hr = dx.device->TestCooperativeLevel();
    if (hr == D3DERR_DEVICELOST || hr == D3DERR_DEVICENOTRESET)
    {
        dx.deviceLost = true;
        return;
    }
    std::lock_guard lock(g_dxDeviceLock);
    RB_UpdateBackEndDvarOptions();
    RB_BeginFrame();
    RB_DrawFrame(data);
    R_SetIndices(&gfxCmdBufState.prim, nullptr);
    R_ClearAllStreamSources(&gfxCmdBufState.prim);
    dx.device->EndScene();
    dx.inScene = false;
    if (!UsesGpuSync())
        return;
    if (dx.gpuSync == GPU_SYNC_ADAPTIVE)
    {
        R_AdaptiveGpuSync();
        R_InsertGpuFence();
        return;
    }
    dx.gpuSyncDelay = 0;
    if (dx.gpuSync == GPU_SYNC_BEFORE_PRESENT)
    {
        R_FinishGpuSync();
        R_InsertGpuFence();
    }
}

void (*rb_watchPresent)(bool isBefore, bool isShown);

// jb_mp_s: 0x103B4670, 0x103B3810
// SUQOS: DEVIATION - without the overlay of Games for Windows Live.
void RB_SwapBuffers()
{
    if (dx.deviceLost)
        return;
    if (DB_IsLoading())
        Sleep(16); // leaves the device to the thread that loads
    if (rb_watchPresent)
        rb_watchPresent(true, true);
    const HRESULT hr = dx.windows[dx.targetWindowIndex].swapChain->Present(nullptr, nullptr, nullptr, nullptr, 0);
    if (rb_watchPresent)
        rb_watchPresent(false, SUCCEEDED(hr));
    if (hr == D3DERR_DEVICELOST)
        dx.deviceLost = true;
    else if (FAILED(hr))
        R_Error(GFX_ERR_FATAL, "Direct3DDevice9::Present failed: %s\n", R_ErrorDescription(hr));
    gfxBuf.dynamicIndexBuffer.used = 0;
    gfxCmdBufSourceState.viewMode = VIEW_MODE_NONE;
    const bool ignoreChanged = R_CheckDvarModified(&rdv.r_ignorehwgamma);
    if ((R_CheckDvarModified(&rdv.r_gamma) || ignoreChanged) && !rdv.r_ignorehwgamma.current.enabled)
        R_SetColorMappings();
}

} // namespace qos
