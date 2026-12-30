// Full-screen effects after the scene: colours, depth of field, glow, blur, and the way to the frame buffer.

#include "r_scene_local.h"

#include <algorithm>

namespace qos
{

void RB_ResolveScene()
{
    GfxCodeImage &resolved = gfxCmdBufSourceState.input.codeImages[TEXTURE_SRC_CODE_RESOLVED_SCENE];
    if (resolved.image)
        return;
    RB_EndSurfaceIfNeeded();
    const GfxImage *image = gfxRenderTargets[R_RENDERTARGET_RESOLVED_SCENE].image;
    R_CopyRenderTargetToImage(&gfxCmdBufState, image);
    resolved.image = image;
}

// After something was drawn that the image does not have.
static void RB_ForgetResolvedScene()
{
    gfxCmdBufSourceState.input.codeImages[TEXTURE_SRC_CODE_RESOLVED_SCENE].image = nullptr;
}

// ---- film ----

struct ColorMatrix // colours are rows: out = in * m; the last row is added
{
    float m[4][3];
};

static ColorMatrix MultiplyColorMatrix(const ColorMatrix &a, const ColorMatrix &b)
{
    ColorMatrix out;
    for (int32_t row = 0; row < 4; ++row)
        for (int32_t k = 0; k < 3; ++k)
            out.m[row][k] = a.m[row][0] * b.m[0][k] + a.m[row][1] * b.m[1][k] + a.m[row][2] * b.m[2][k] + (row == 3 ? b.m[3][k] : 0.0f);
    return out;
}

static const ColorMatrix s_rgbToXyz = { { { 0.412424f, 0.212656f, 0.0193324f }, { 0.357579f, 0.715158f, 0.119193f },
    { 0.180464f, 0.0721856f, 0.950444f } } };
static const ColorMatrix s_xyzToRgb = { { { 3.24071f, -0.969258f, 0.0556352f }, { -1.53726f, 1.87599f, -0.203996f },
    { -0.498571f, 0.0415557f, 1.05707f } } };
static const ColorMatrix s_xyzToCone = { { { 0.8951f, -0.7502f, 0.0389f }, { 0.2664f, 1.7135f, -0.0685f }, { -0.1614f, 0.0367f, 1.0296f } } };
static const ColorMatrix s_coneToXyz = { { { 0.986993f, 0.432305f, -0.008529f }, { -0.147054f, 0.51836f, 0.040043f },
    { 0.159963f, 0.049291f, 0.968487f } } };
static const ColorMatrix s_rgbToHue = { { { 0.816497f, 0.0f, 0.534511f }, { -0.408248f, 0.707107f, 1.055512f },
    { -0.408248f, -0.707107f, 0.142048f } } };
static const ColorMatrix s_hueToRgb = { { { 0.846789f, -0.377956f, -0.377956f }, { -0.372928f, 0.334179f, -1.080035f },
    { 0.57735f, 0.57735f, 0.57735f } } };

// The white of a black body, from 2000 to 10000 kelvin in steps of 500. 0x1055D7C8
static const float s_whitePoints[17][3] = { { 0.5267f, 0.4133f, 0.06f }, { 0.477f, 0.4137f, 0.1093f }, { 0.4369f, 0.4041f, 0.159f },
    { 0.4053f, 0.3907f, 0.204f }, { 0.3805f, 0.3768f, 0.2428f }, { 0.3608f, 0.3636f, 0.2756f }, { 0.3451f, 0.3516f, 0.3032f },
    { 0.3325f, 0.3411f, 0.3265f }, { 0.3221f, 0.3318f, 0.3461f }, { 0.3135f, 0.3237f, 0.3628f }, { 0.3064f, 0.3166f, 0.377f },
    { 0.3004f, 0.3103f, 0.3893f }, { 0.2952f, 0.3048f, 0.4f }, { 0.2908f, 0.3f, 0.4093f }, { 0.2869f, 0.2956f, 0.4174f },
    { 0.2836f, 0.2918f, 0.4246f }, { 0.2807f, 0.2884f, 0.431f } };
constexpr int32_t DAYLIGHT_WHITE_POINT = 9; // 6500

static void ToConeResponse(const float *xyz, float *out)
{
    for (int32_t k = 0; k < 3; ++k)
        out[k] = xyz[0] * s_xyzToCone.m[0][k] + xyz[1] * s_xyzToCone.m[1][k] + xyz[2] * s_xyzToCone.m[2][k];
}

static ColorMatrix GetTemperatureMatrix(float colorTemp)
{
    const float position = std::clamp((colorTemp - 2000.0f) / 500.0f, 0.0f, 16.0f);
    const int32_t index = std::min((int32_t)position, 15);
    const float fraction = position - (float)index;
    float white[3];
    for (int32_t i = 0; i < 3; ++i)
        white[i] = s_whitePoints[index][i] + (s_whitePoints[index + 1][i] - s_whitePoints[index][i]) * fraction;
    float cone[3], daylight[3];
    ToConeResponse(white, cone);
    ToConeResponse(s_whitePoints[DAYLIGHT_WHITE_POINT], daylight);
    ColorMatrix scale{};
    for (int32_t i = 0; i < 3; ++i)
        scale.m[i][i] = cone[i] / daylight[i];
    const ColorMatrix toCone = MultiplyColorMatrix(s_rgbToXyz, s_xyzToCone);
    const ColorMatrix toXyz = MultiplyColorMatrix(MultiplyColorMatrix(toCone, scale), s_coneToXyz);
    return MultiplyColorMatrix(toXyz, s_xyzToRgb);
}

// jb_mp_s: 0x103757F0
static ColorMatrix GetFilmMatrix(const GfxFilm &film)
{
    ColorMatrix matrix = MultiplyColorMatrix(GetTemperatureMatrix(film.colorTemp), s_rgbToHue);
    const float angle = film.hue * 0.0174531993f;
    const float sinHue = sinf(angle), cosHue = cosf(angle);
    for (float(&row)[3] : matrix.m)
    {
        const float x = row[0], y = row[1];
        row[0] = x * cosHue - y * sinHue;
        row[1] = x * sinHue + y * cosHue;
    }
    matrix = MultiplyColorMatrix(matrix, s_hueToRgb);
    static const float luminance[3] = { 0.212656f, 0.715158f, 0.0721856f };
    for (float(&row)[3] : matrix.m)
    {
        const float gray = Dot3(row, luminance) * (1.0f - film.saturation);
        for (float &value : row)
            value = gray + value * film.saturation;
    }
    for (int32_t k = 0; k < 3; ++k)
    {
        const float levelScale = 1.0f / (film.whiteLevel[k] - film.blackLevel[k]);
        const float scale = levelScale * film.contrast;
        const float offset = -film.blackLevel[k] * scale + (1.0f - film.contrast) * 0.5f + film.brightness;
        for (int32_t row = 0; row < 4; ++row)
            matrix.m[row][k] *= scale;
        matrix.m[3][k] += offset;
        if (!film.invert)
            continue;
        for (int32_t row = 0; row < 4; ++row)
            matrix.m[row][k] = -matrix.m[row][k];
        matrix.m[3][k] += 1.0f;
    }
    return matrix;
}

// jb_mp_s: 0x10378EA0, 0x103757F0
void RB_SetFilmConstants(const GfxFilm *film)
{
    GfxCmdBufSourceState *source = &gfxCmdBufSourceState;
    const float threshold = rdv.r_filmTweakThreshold.current.enabled ? 1.0f : 0.0f;
    if (!film || !film->enabled)
    {
        R_SetCodeConstant(source, CONST_SRC_CODE_COLOR_MATRIX_R, 1.0f, 0.0f, 0.0f, 0.0f);
        R_SetCodeConstant(source, CONST_SRC_CODE_COLOR_MATRIX_G, 0.0f, 1.0f, 0.0f, 0.0f);
        R_SetCodeConstant(source, CONST_SRC_CODE_COLOR_MATRIX_B, 0.0f, 0.0f, 1.0f, 0.0f);
        R_SetCodeConstant(source, CONST_SRC_CODE_POSTFX_CONTROL0, 0.0f, 0.0f, 0.0f, 0.0f);
        R_SetCodeConstant(source, CONST_SRC_CODE_COLOR_TINT_BASE, 1.0f, 1.0f, 1.0f, threshold);
        R_SetCodeConstant(source, CONST_SRC_CODE_COLOR_BIAS, 0.0f, 0.0f, 0.0f, 0.0f);
        R_SetCodeConstant(source, CONST_SRC_CODE_COLOR_TINT_DELTA, 0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }
    const ColorMatrix matrix = GetFilmMatrix(*film);
    for (int32_t k = 0; k < 3; ++k)
        R_SetCodeConstant(source, CONST_SRC_CODE_COLOR_MATRIX_R + k, matrix.m[0][k], matrix.m[1][k], matrix.m[2][k], matrix.m[3][k]);

    // Which tint applies at which brightness.
    constexpr float epsilon = 0.00001f;
    const float *range = film->tintRange;
    const float darkEnd = range[0] >= range[1] ? range[0] + epsilon : range[1];
    const float middleEnd = std::max(darkEnd, range[2]);
    const float lightStart = middleEnd >= range[3] ? middleEnd + epsilon : range[3];
    const float darkScale = 1.0f / darkEnd - range[0]; // as in the DLL, not 1 / (darkEnd - range[0])
    const float lightScale = 1.0f / (lightStart - middleEnd);
    R_SetCodeConstant(source, CONST_SRC_CODE_POSTFX_CONTROL0, darkScale, lightScale, -range[0] * darkScale, -middleEnd * lightScale);
    const float *dark = film->darkTint, *middle = film->middleTint, *light = film->lightTint;
    R_SetCodeConstant(source, CONST_SRC_CODE_COLOR_TINT_BASE, dark[0], dark[1], dark[2],
        rdv.r_filmTweakDarkLightVisual.current.enabled ? 2.0f : threshold);
    R_SetCodeConstant(source, CONST_SRC_CODE_COLOR_BIAS, middle[0] - dark[0], middle[1] - dark[1], middle[2] - dark[2], 0.0f);
    R_SetCodeConstant(source, CONST_SRC_CODE_COLOR_TINT_DELTA, light[0] - middle[0], light[1] - middle[1], light[2] - middle[2], 0.0f);
}

// ---- depth of field ----

static bool HasDepthOfField(const GfxDepthOfField &dof)
{
    return dof.viewModelEnd > dof.viewModelStart || dof.nearEnd > dof.nearStart || dof.farEnd > dof.farStart;
}

// How much of the strongest blur a radius (at 480 lines) is. jb_mp_s: 0x10375780
static float GetBlurFraction(const GfxDepthOfField &dof, float radius)
{
    const float pixels = radius * 480.0f / (float)vidConfig.sceneHeight;
    return powf(pixels / std::max(dof.nearBlur, 4.0f), rdv.r_dof_bias.current.value);
}

// (From 0x1037C200)
static void RB_SetDepthOfFieldConstants(const GfxDepthOfField &dof)
{
    GfxCmdBufSourceState *source = &gfxCmdBufSourceState;
    const float zNear = rdv.r_znear.current.value;
    float scene[4] = {};
    if (std::max(zNear, dof.nearStart) < dof.nearEnd)
    {
        scene[0] = 1.0f / (dof.nearStart - dof.nearEnd);
        scene[2] = dof.nearEnd / (dof.nearEnd - dof.nearStart);
    }
    if (std::max(zNear, dof.farStart) < dof.farEnd)
    {
        scene[1] = 1.0f / (dof.farEnd - dof.farStart);
        scene[3] = dof.farStart / (dof.farStart - dof.farEnd);
    }
    R_UpdateCodeConstant(source, CONST_SRC_CODE_DOF_EQUATION_SCENE, scene[0], scene[1], scene[2], scene[3]);
    float viewModelScale = 0.0f, viewModelBias = 0.0f;
    if (dof.viewModelStart < dof.viewModelEnd)
    {
        viewModelScale = 1.0f / (dof.viewModelStart - dof.viewModelEnd);
        viewModelBias = dof.viewModelEnd / (dof.viewModelEnd - dof.viewModelStart);
    }
    R_UpdateCodeConstant(source, CONST_SRC_CODE_DOF_EQUATION_VIEWMODEL_AND_FAR_BLUR, viewModelScale, DEPTH_RANGE_SPLIT, viewModelBias,
        powf(dof.farBlur / dof.nearBlur, rdv.r_dof_bias.current.value));
    R_UpdateCodeConstant(source, CONST_SRC_CODE_DOF_ROW_DELTA, 0.0f, 1.0f / (float)vidConfig.sceneHeight, 0.0f, 0.0f);

    // From the sharp picture over a small and a medium blur to the large one.
    const float smallFraction = GetBlurFraction(dof, 1.4f);
    const float mediumFraction = GetBlurFraction(dof, 3.6f);
    const float middle = mediumFraction - smallFraction;
    const float rest = 1.0f - mediumFraction;
    R_UpdateCodeConstant(source, CONST_SRC_CODE_DOF_LERP_SCALE, -1.0f / smallFraction, -1.0f / middle, -1.0f / rest, 1.0f / rest);
    R_UpdateCodeConstant(source, CONST_SRC_CODE_DOF_LERP_BIAS, 1.0f, mediumFraction / middle, 1.0f / rest, -mediumFraction / rest);
}

// jb_mp_s: 0x1037B900
static void RB_MakeDepthOfFieldImages(float nearBlur)
{
    RB_SetRenderTarget(R_RENDERTARGET_POST_EFFECT_1);
    RB_FullscreenFilter(rgp.dofDownsampleMaterial);
    RB_GaussianFilterImage(std::max(nearBlur, 4.0f) * 0.25f, R_RENDERTARGET_POST_EFFECT_1, R_RENDERTARGET_POST_EFFECT_0);
    RB_SetRenderTarget(R_RENDERTARGET_PINGPONG_0);
    RB_FullscreenFilter(rgp.dofNearCocMaterial);
    RB_SetRenderTarget(R_RENDERTARGET_POST_EFFECT_1);
    R_SetCodeImageTexture(&gfxCmdBufSourceState, TEXTURE_SRC_CODE_FEEDBACK, gfxRenderTargets[R_RENDERTARGET_PINGPONG_0].image);
    RB_FullscreenFilter(rgp.smallBlurMaterial);
}

// Colours and depth of field in one step. jb_mp_s: 0x1037C200
static void RB_ApplyColorAndDepthOfField(const GfxViewInfo &viewInfo)
{
    RB_ResolveScene();
    const Material *material = rgp.postFxColorMaterial;
    if (HasDepthOfField(viewInfo.dof))
    {
        RB_SetDepthOfFieldConstants(viewInfo.dof);
        RB_MakeDepthOfFieldImages(viewInfo.dof.nearBlur);
        material = viewInfo.film.enabled ? rgp.postFxDofColorMaterial : rgp.postFxDofMaterial;
    }
    RB_SetRenderTarget(R_RENDERTARGET_SCENE_BUFFER_NO_MSAA);
    if (viewInfo.film.enabled || !HasDepthOfField(viewInfo.dof))
        RB_SetFilmConstants(&viewInfo.film);
    RB_DrawFullScreenColoredQuad(material, 0.0f, 0.0f, 1.0f, 1.0f, COLOR_WHITE);
    RB_ForgetResolvedScene();
}

// ---- glow ----

// Draws the bright parts out from a point of the screen, in four steps. jb_mp_s: 0x10363AC0, 0x10362E00
static void RB_RadialFilterImage(const float *center, float expansion, GfxRenderTargetId source, GfxRenderTargetId dest)
{
    constexpr int32_t passCount = 4;
    GfxRenderTargetId from = source;
    for (int32_t i = 0; i < passCount; ++i)
    {
        const GfxRenderTargetId to = i == passCount - 1 ? dest : i & 1 ? R_RENDERTARGET_PINGPONG_1 : R_RENDERTARGET_PINGPONG_0;
        R_SetCodeImageTexture(&gfxCmdBufSourceState, TEXTURE_SRC_CODE_FEEDBACK, gfxRenderTargets[from].image);
        RB_SetRenderTarget(to);
        R_SetCodeConstant(&gfxCmdBufSourceState, CONST_SRC_CODE_FILTER_TAP_0, center[0], center[1], (float)i, expansion);
        RB_DrawFullScreenColoredQuad(rgp.glowGodraysMaterial, 0.0f, 0.0f, 1.0f, 1.0f, COLOR_WHITE);
        from = to;
    }
}

// isSecond: the other of the two glows, that is coloured and hidden by what is near.
// jb_mp_s: 0x1037C9F0, 0x10363EE0, 0x10363DF0, 0x1037BB60, 0x1037BAC0
static void RB_ApplyGlow(const GfxViewInfo &viewInfo, const GfxGlow &glow, bool isSecond)
{
    if (!glow.enabled || !rdv.r_glow.current.enabled)
        return;
    GfxCmdBufSourceState *source = &gfxCmdBufSourceState;
    RB_ResolveScene();
    RB_SetFilmConstants(&viewInfo.film);
    if (glow.bloomIntensity != 0.0f)
        R_UpdateCodeConstant(source, CONST_SRC_CODE_GLOW_SETUP, glow.bloomCutoff, 1.0f / (1.0f - glow.bloomCutoff), 0.0f, glow.bloomDesaturation);
    if (glow.radius == 0.0f && glow.rayExpansion == 0.0f)
        return;

    R_SetCodeImageTexture(source, TEXTURE_SRC_CODE_FEEDBACK, gfxRenderTargets[R_RENDERTARGET_RESOLVED_SCENE].image);
    RB_SetRenderTarget(R_RENDERTARGET_POST_EFFECT_SRC);
    RB_DrawFullScreenColoredQuad(isSecond ? rgp.godraysZBufferMaterial : rgp.glowConsistentSetupMaterial, 0.0f, 0.0f, 1.0f, 1.0f, COLOR_WHITE);
    GfxRenderTargetId rays = R_RENDERTARGET_POST_EFFECT_SRC, blurred = R_RENDERTARGET_POST_EFFECT_SRC;
    if (glow.rayExpansion > 0.0f)
    {
        RB_RadialFilterImage(glow.godraysPos, glow.rayExpansion, R_RENDERTARGET_POST_EFFECT_SRC, R_RENDERTARGET_POST_EFFECT_GODRAYS);
        rays = blurred = R_RENDERTARGET_POST_EFFECT_GODRAYS;
    }
    else if (glow.radius != 0.0f)
    {
        const float scale = (float)gfxRenderTargets[R_RENDERTARGET_POST_EFFECT_0].width / (float)gfxRenderTargets[R_RENDERTARGET_RESOLVED_SCENE].width;
        if (RB_GaussianFilterImage(glow.radius * scale, R_RENDERTARGET_POST_EFFECT_SRC, R_RENDERTARGET_POST_EFFECT_0))
            blurred = R_RENDERTARGET_POST_EFFECT_0;
    }

    RB_SetRenderTarget(R_RENDERTARGET_SCENE_BUFFER_NO_MSAA);
    R_SetCodeImageTexture(source, TEXTURE_SRC_CODE_POST_EFFECT_GODRAYS, gfxRenderTargets[rays].image);
    R_SetCodeImageTexture(source, TEXTURE_SRC_CODE_FEEDBACK, gfxRenderTargets[blurred].image);
    if (isSecond)
        R_SetCodeConstant(source, CONST_SRC_CODE_GLOW_APPLY, glow.godraysTint[0] * glow.rayIntensity, glow.godraysTint[1] * glow.rayIntensity,
            glow.godraysTint[2] * glow.rayIntensity, glow.bloomIntensity);
    else
        R_SetCodeConstant(source, CONST_SRC_CODE_GLOW_APPLY, 0.0f, 0.0f, glow.unknown_1C * glow.rayIntensity, glow.bloomIntensity);
    RB_FullscreenFilter(isSecond ? rgp.godraysTestMaterial : rgp.glowApplyBloomMaterial);
    RB_ForgetResolvedScene();
}

// ---- motion blur ----

struct MotionBlurView // the camera of the last frame, 0x11147638
{
    float origin[3];
    float forward[3];
    GfxMatrix inverseViewProjection;
    bool isValid; // 0x11A76233
};
static MotionBlurView s_lastView;

// Where a corner has moved to on the screen: a direction and how far to blur.
struct MotionBlurVertex
{
    float dir[2];
    float amount;
};

static uint32_t PackScreenDirection(const float *dir)
{
    const uint32_t x = (uint8_t)(int32_t)(dir[0] * 127.0 + 127.5);
    const uint32_t y = (uint8_t)(int32_t)(dir[1] * 127.0 + 127.5);
    return x | y << 8 | 127u << 16 | 63u << 24;
}

// The corners and the middle of the view. Texture coordinates go from the upper left. jb_mp_s: 0x103B7040
static void RB_DrawMotionBlurQuad(float x, float y, float width, float height, const MotionBlurVertex vertices[5])
{
    static const uint16_t quadIndices[12] = { 3, 0, 4, 4, 0, 1, 1, 2, 4, 4, 2, 3 };
    static const float corners[5][2] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f }, { 0.5f, 0.5f } };
    RB_SetTessTechnique(rgp.motionBlurMaterial, TECHNIQUE_UNLIT);
    RB_CheckTessOverflow(5, 12);
    for (int32_t i = 0; i < 12; ++i)
        tess.indices[tess.indexCount + i] = (uint16_t)(tess.vertexCount + quadIndices[i]);
    for (int32_t i = 0; i < 5; ++i)
    {
        GfxVertex &vertex = tess.verts[tess.vertexCount + i];
        RB_SetTessVertex(&vertex, x + width * corners[i][0], y + height * corners[i][1], 0.0f, vertices[i].amount, COLOR_WHITE,
            corners[i][0], corners[i][1]);
        vertex.normal = PackScreenDirection(vertices[i].dir);
    }
    tess.vertexCount += 5;
    tess.indexCount += 12;
}

static float FastInvSqrt(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    bits = 0x5F3759DF - (uint32_t)((int32_t)bits >> 1);
    float guess;
    memcpy(&guess, &bits, sizeof(guess));
    return (1.5f - value * 0.5f * guess * guess) * guess;
}

// Points in front of the last camera are drawn towards where the camera of now sees them. jb_mp_s: 0x10378FF0
static void RB_DrawMotionBlur(const GfxViewInfo &viewInfo)
{
    const GfxViewParms &viewParms = viewInfo.viewParms;
    const GfxMotionBlurState &state = viewInfo.motionBlur;
    if (s_lastView.isValid)
    {
        float maxAmount = rdv.r_motionblur_maxBlurAmt.current.value * 0.001f;
        const float *envMotion = rdv.r_motionblur_envMotionVector.current.vector;
        if (state.isFalling)
        {
            maxAmount = rdv.r_motionblur_fall_maxBlurAmt.current.value; // not scaled, as in the DLL
            envMotion = state.fallMotionVector;
        }
        if (state.isDashingToCover)
            maxAmount *= rdv.r_motionblur_coverdash_maxBlurAmtScale.current.value;

        static const float screenCorners[5][2] = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f }, { 0.0f, 0.0f } };
        const float distance = rdv.r_motionblur_dist.current.value;
        const auto &fromClip = s_lastView.inverseViewProjection.m;
        const auto &toClip = viewParms.viewProjectionMatrix.m;
        float points[5][3] = {};
        for (int32_t i = 0; i < 4; ++i)
        {
            const float *corner = screenCorners[i];
            float world[4], dir[3];
            for (int32_t k = 0; k < 4; ++k)
                world[k] = corner[0] * fromClip[0][k] + corner[1] * fromClip[1][k] + fromClip[3][k];
            for (int32_t k = 0; k < 3; ++k)
                dir[k] = world[k] / world[3] - s_lastView.origin[k];
            const float scale = FastInvSqrt(Dot3(dir, dir));
            for (int32_t k = 0; k < 3; ++k)
            {
                points[i][k] = dir[k] * scale * distance + s_lastView.origin[k] - envMotion[k];
                points[4][k] += points[i][k] * 0.25f;
            }
        }

        const float *origin = viewParms.origin;
        float moved[3];
        for (int32_t k = 0; k < 3; ++k)
            moved[k] = origin[k] - (s_lastView.origin[k] - envMotion[k]);
        const float speed = sqrtf(Dot3(moved, moved)) * 0.001f;
        const float moveFraction = speed < maxAmount ? speed / maxAmount : 1.0f;
        const float turn = Dot3(viewParms.axis[0], s_lastView.forward);
        float strength = 1.0f;
        if (turn < 0.99999f)
            strength = (1.0f - moveFraction) * std::min((1.0f - turn) * 102.75f, 1.0f) + moveFraction;
        strength *= 0.5f;

        MotionBlurVertex vertices[5];
        for (int32_t i = 0; i < 5; ++i)
        {
            const float *point = points[i];
            const float w = point[0] * toClip[0][3] + point[1] * toClip[1][3] + point[2] * toClip[2][3] + toClip[3][3];
            for (int32_t k = 0; k < 2; ++k)
                vertices[i].dir[k] = screenCorners[i][k]
                    - (point[0] * toClip[0][k] + point[1] * toClip[1][k] + point[2] * toClip[2][k] + toClip[3][k]) / w;
            const float length = sqrtf(vertices[i].dir[0] * vertices[i].dir[0] + vertices[i].dir[1] * vertices[i].dir[1]);
            if (length != 0.0f)
            {
                vertices[i].dir[0] /= length;
                vertices[i].dir[1] /= length;
            }
            vertices[i].amount = std::min(length * strength, maxAmount);
        }

        RB_ResolveScene();
        GfxCmdBufSourceState *source = &gfxCmdBufSourceState;
        const float farEnd = rdv.r_motionblur_farEnd.current.value;
        const float farScale = 1.0f / (rdv.r_motionblur_farStart.current.value - farEnd);
        const float nearStart = rdv.r_motionblur_nearStart.current.value;
        const float nearScale = 1.0f / (rdv.r_motionblur_nearEnd.current.value - nearStart);
        R_SetCodeConstant(source, CONST_SRC_CODE_MOTION_BLUR_PARAMS, farScale, -farEnd * farScale, nearScale, -nearStart * nearScale);
        R_SetCodeConstant(source, CONST_SRC_CODE_MOTION_BLUR_PARAMS1, std::min((1.0f - turn) * 6565.7798f, 1.0f), 0.0f, 0.0f, 0.0f);
        RB_Set2D();
        const GfxViewport &viewport = source->sceneViewport;
        RB_DrawMotionBlurQuad((float)viewport.x, (float)viewport.y, (float)viewport.width, (float)viewport.height, vertices);
        RB_EndTessSurface();
        RB_ForgetResolvedScene();
    }
    s_lastView.inverseViewProjection = viewParms.inverseViewProjectionMatrix;
    Copy3(viewParms.origin, s_lastView.origin);
    Copy3(viewParms.axis[0], s_lastView.forward);
    s_lastView.isValid = true;
}

// ---- poison ----

static float SmoothStep(float x)
{
    return (x * -2.0f + 3.0f) * x * x;
}

// A picture that sways and doubles. jb_mp_s: 0x1037A3E0
static void RB_DrawPoison(const GfxViewInfo &viewInfo)
{
    constexpr float pi = 3.1415927f;
    GfxCmdBufSourceState *source = &gfxCmdBufSourceState;
    const float time = viewInfo.sceneDef.floatTime;
    const float pulse = rdv.r_poisonFX_pulse.current.value;
    // The first half of the pulse brings in the slow movement, the second half replaces it by a fast one.
    const float slow = SmoothStep(std::min(pulse, 1.0f));
    const float fast = SmoothStep(std::max(pulse - 1.0f, 0.0f));
    const float notFast = 1.0f - fast;
    const auto wave = [&](float period, float phase) { return sinf(time / period * pi * 2.0f + phase); };
    const float warpX = rdv.r_poisonFX_warpX.current.value, warpY = rdv.r_poisonFX_warpY.current.value;
    const float x = wave(5.0f, 0.0f) * warpX * fast + wave(10.0f, 0.0f) * warpX * notFast * slow;
    const float y = wave(4.225f, pi * 0.5f) * warpY * fast + wave(8.45f, pi * 0.5f) * warpY * notFast * slow;
    R_UpdateCodeConstant(source, CONST_SRC_CODE_POSTFX_CONTROL0, x, y, 1.0f / (1.0f - x) * 0.5f, 1.0f / (1.0f - y) * 0.5f);

    const float angle = rdv.r_poisonFX_dvisionA.current.value * 0.017453292f;
    // Shocks, each second time only.
    const auto shock = [&](float rate, float size) {
        const float phase = time * rate;
        return (int32_t)phase & 1 ? 0.0f : sinf(phase * pi) * size;
    };
    float shiftX = slow * (shock(0.25f, 3.25f) * notFast) + shock(0.5f, 3.75f) * fast + cosf(angle) * rdv.r_poisonFX_dvisionX.current.value;
    shiftX = (cosf(time / 12.0f * pi * 2.0f) * 1.25f * slow + shiftX) / (float)viewInfo.sceneViewport.width;
    const float shiftY = sinf(angle) * rdv.r_poisonFX_dvisionY.current.value / (float)viewInfo.sceneViewport.height;
    R_UpdateCodeConstant(source, CONST_SRC_CODE_POSTFX_CONTROL1, shiftX + 0.5f, shiftY + 0.5f, 0.5f - shiftX, 0.5f - shiftY);
    RB_ResolveScene();
    RB_DrawFullScreenColoredQuad(rgp.poisonMaterial, 0.0f, 0.0f, 1.0f, 1.0f, COLOR_WHITE);
    RB_ForgetResolvedScene();
}

// ---- revive ----

static void RB_SetReviveConstants(int32_t bias, int32_t tintBase, int32_t tintDelta, float contrast, float brightness, float desaturation,
    const float *darkTint, const float *lightTint)
{
    GfxCmdBufSourceState *source = &gfxCmdBufSourceState;
    const float amount = std::max(desaturation, 0.00024414062f);
    const float scale = contrast * amount;
    const float offset = brightness + 0.5f - contrast * 0.5f;
    R_SetCodeConstant(source, bias, offset, offset, offset, 1.0f / amount - 1.0f);
    R_SetCodeConstant(source, tintBase, darkTint[0] * scale, darkTint[1] * scale, darkTint[2] * scale, 0.0f);
    R_SetCodeConstant(source, tintDelta, (lightTint[0] - darkTint[0]) * scale, (lightTint[1] - darkTint[1]) * scale,
        (lightTint[2] - darkTint[2]) * scale, 0.0f);
}

static void RB_DrawPartialFilter(const Material *material, const GfxViewport &viewport);

// jb_mp_s: 0x1037BBD0
static void RB_DrawRevive(const GfxViewInfo &viewInfo)
{
    const GfxReviveFx &revive = viewInfo.revive;
    GfxCmdBufSourceState *source = &gfxCmdBufSourceState;
    RB_ResolveScene();
    RB_GaussianFilterImage(revive.blurRadiusEdge, R_RENDERTARGET_RESOLVED_SCENE, R_RENDERTARGET_POST_EFFECT_0);
    RB_SetRenderTarget(R_RENDERTARGET_SCENE);
    RB_SetReviveConstants(CONST_SRC_CODE_COLOR_BIAS, CONST_SRC_CODE_COLOR_TINT_BASE, CONST_SRC_CODE_COLOR_TINT_DELTA, revive.contrastEdge,
        revive.brightnessEdge, revive.desaturationEdge, revive.darkTintEdge, revive.lightTintEdge);
    RB_SetReviveConstants(CONST_SRC_CODE_COLOR_BIAS1, CONST_SRC_CODE_COLOR_TINT_BASE1, CONST_SRC_CODE_COLOR_TINT_DELTA1,
        revive.contrastCenter, revive.brightnessCenter, revive.desaturationCenter, revive.darkTintCenter, revive.lightTintCenter);
    const float duration = revive.fadeDuration;
    const float fade = duration == 0.0f ? 0.0f : 1.0f - (duration - revive.unknown_22744 - revive.unknown_22740) / duration;
    const float thresholdScale = 1.0f / std::max(revive.highThreshold - revive.lowThreshold, 0.00001f);
    R_UpdateCodeConstant(source, CONST_SRC_CODE_FADE_EFFECT_AND_THRESHOLD, fade, thresholdScale, -(revive.lowThreshold * thresholdScale), 0.0f);
    R_SetCodeImageTexture(source, TEXTURE_SRC_CODE_FEEDBACK, gfxRenderTargets[R_RENDERTARGET_RESOLVED_SCENE].image);
    if (viewInfo.isFullDisplay)
        RB_FullscreenFilter(rgp.reviveFxMaterial);
    else
        RB_DrawPartialFilter(rgp.reviveFxMaterial, viewInfo.displayViewport);
    RB_ForgetResolvedScene();
}

// ---- all of them ----

// The picture of a view that is smaller than the target. jb_mp_s: 0x103B8350
static void RB_DrawPartialFilter(const Material *material, const GfxViewport &viewport)
{
    RB_EndSurfaceIfNeeded();
    RB_Set2D();
    GfxCmdBufSourceState *source = &gfxCmdBufSourceState;
    const float targetWidth = (float)source->renderTargetWidth, targetHeight = (float)source->renderTargetHeight;
    const float width = (float)viewport.width, height = (float)viewport.height;
    const float s0 = (float)viewport.x / targetWidth, t0 = (float)viewport.y / targetHeight;
    const float s1 = width / targetWidth + s0, t1 = height / targetHeight + t0;
    R_UpdateCodeConstant(source, CONST_SRC_CODE_VIEWPORT_DIMENSIONS, s0, t0, 1.0f / (s1 - s0), 1.0f / (t1 - t0));
    RB_DrawStretchPic(material, 0.0f, 0.0f, width, height, s0, t0, s1, t1, COLOR_WHITE);
    RB_EndTessSurface();
}

// (From 0x10373F20)
void RB_DrawFilmOnly(const GfxViewInfo *viewInfo)
{
    const GfxViewport &viewport = viewInfo->displayViewport;
    R_SetViewportValues(&gfxCmdBufSourceState, viewport.x, viewport.y, viewport.width, viewport.height);
    if (!viewInfo->film.enabled)
        return;
    RB_ResolveScene();
    RB_SetFilmConstants(&viewInfo->film);
    RB_DrawPartialFilter(rgp.postFxColorMaterial, viewport);
}

// jb_mp_s: 0x1037C9F0
void RB_DrawPostEffects(const GfxViewInfo *viewInfo)
{
    RB_ApplyColorAndDepthOfField(*viewInfo);
    RB_ApplyGlow(*viewInfo, viewInfo->glow, false);
    RB_ApplyGlow(*viewInfo, viewInfo->glow2, true);
    const GfxMotionBlurState &motionBlur = viewInfo->motionBlur;
    if (motionBlur.isAllowed
        && (motionBlur.isFalling || motionBlur.isDashingToCover || rdv.r_motionblur_enable.current.enabled))
        RB_DrawMotionBlur(*viewInfo);
    else
        s_lastView.isValid = false;
    if (rdv.r_poisonFX_enable.current.enabled)
        RB_DrawPoison(*viewInfo);
    if (viewInfo->revive.enabled || rdv.r_reviveFX_enable.current.enabled)
        RB_DrawRevive(*viewInfo);
    const float blur = rdv.r_blur.current.value;
    if (blur > 0.0f || viewInfo->blurRadius > 0.0f)
    {
        RB_BlurScreen(sqrtf(blur * blur + viewInfo->blurRadius * viewInfo->blurRadius));
        RB_ForgetResolvedScene();
    }
}

// The finished view goes to the frame buffer, which can have another size. jb_mp_s: 0x10379F90
void RB_FinishView(const GfxViewInfo *)
{
    RB_EndSurfaceIfNeeded();
    RB_ForgetResolvedScene(); // the sun may have been drawn since
    RB_ResolveScene();
    RB_SetRenderTarget(R_RENDERTARGET_FRAME_BUFFER);
    R_SetViewportValues(&gfxCmdBufSourceState, 0, 0, (int32_t)vidConfig.displayWidth, (int32_t)vidConfig.displayHeight);
    RB_Set2D();
    R_SetCodeImageTexture(&gfxCmdBufSourceState, TEXTURE_SRC_CODE_FEEDBACK, gfxRenderTargets[R_RENDERTARGET_RESOLVED_SCENE].image);
    RB_DrawStretchPic(rgp.feedbackReplaceMaterial, 0.0f, 0.0f, (float)vidConfig.displayWidth, (float)vidConfig.displayHeight, 0.0f, 0.0f, 1.0f, 1.0f,
        COLOR_WHITE);
    RB_EndTessSurface();
}

} // namespace qos
