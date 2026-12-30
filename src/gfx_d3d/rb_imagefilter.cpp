// Blurring an image: a list of passes between the two quarter size targets.

#include "rb_backend.h"
#include "rb_tess.h"
#include "universal/snap_float.h"

#include <algorithm>
#include <cmath>

namespace qos
{

constexpr int32_t MAX_FILTER_PASSES = 32;
constexpr int32_t MAX_FILTER_TAPS = 8;
// The widest blur of one pass with 2 and with 8 taps, and the narrowest worth a pass.
constexpr float MAX_RADIUS_2_TAPS = 1.3895605f;
constexpr float MAX_RADIUS_8_TAPS = 6.4977503f;
constexpr float MIN_RADIUS = 0.32950512f;

struct GfxImageFilterPass
{
    const Material *material;
    int32_t destWidth;
    int32_t destHeight;
    int32_t tapCount; // each is used on both sides
    float taps[MAX_FILTER_TAPS][4]; // offset, unused, weight
};

// Pairs of neighbouring pixels share a tap between them. Returns the number of taps that matter.
// jb_mp_s: 0x10363020
static int32_t RB_GaussianFilterPoints1D(float pixels, int32_t sourceSize, int32_t destSize, int32_t tapLimit, float *offsets, float *weights)
{
    const float size = (float)sourceSize;
    const float start = SnapFloatToInt(size / (float)destSize) & 1 ? 0.0f : 0.5f;
    const float exponent = -0.5f / (pixels * pixels);
    float total = 0.0f;
    for (int32_t i = 0; i < tapLimit; ++i)
    {
        const float offset0 = (float)(2 * i) + start;
        const float offset1 = (float)(2 * i + 1) + start;
        float weight0 = expf(offset0 * offset0 * exponent);
        const float weight1 = expf(offset1 * offset1 * exponent);
        if (i == 0 && start == 0.0f)
            weight0 *= 0.5f; // the pixel in the middle belongs to both sides
        weights[i] = weight0 + weight1;
        offsets[i] = weights[i] == 0.0f ? (offset0 + offset1) * 0.5f / size
                                        : (weight1 * offset1 + weight0 * offset0) / (weights[i] * size);
        total += weights[i];
    }
    if (total <= 0.005f)
    {
        weights[0] = 0.5f;
        return 1;
    }
    int32_t tapCount = tapLimit;
    for (int32_t i = tapLimit - 1; i >= 0; --i)
    {
        weights[i] *= 0.5f / total;
        if (weights[i] < 0.01f)
            tapCount = i + 1;
    }
    return tapCount;
}

// 2 by 2 taps on each side. jb_mp_s: 0x10363350
static void RB_GaussianFilterPoints2D(float radius, int32_t sourceWidth, int32_t sourceHeight, int32_t destWidth, int32_t destHeight, GfxImageFilterPass *pass)
{
    float offsetsX[2], weightsX[2], offsetsY[2], weightsY[2];
    RB_GaussianFilterPoints1D(radius, sourceWidth, destWidth, 2, offsetsX, weightsX);
    RB_GaussianFilterPoints1D(radius, sourceHeight, destHeight, 2, offsetsY, weightsY);
    float(*tap)[4] = pass->taps;
    for (int32_t y = 0; y < 2; ++y)
    {
        for (int32_t x = 0; x < 2; ++x)
        {
            const float weight = weightsX[x] * weightsY[y];
            for (const float side : { -1.0f, 1.0f })
            {
                (*tap)[0] = offsetsX[x] * side;
                (*tap)[1] = offsetsY[y];
                (*tap)[2] = 0.0f;
                (*tap)[3] = weight;
                ++tap;
            }
        }
    }
    pass->tapCount = MAX_FILTER_TAPS;
    pass->material = rgp.symmetricFilterMaterial[MAX_FILTER_TAPS - 1];
    pass->destWidth = destWidth;
    pass->destHeight = destHeight;
}

// jb_mp_s: 0x10363470
static void RB_GaussianFilterAxis(float radius, const int32_t size[2], int32_t axis, GfxImageFilterPass *pass)
{
    float offsets[MAX_FILTER_TAPS], weights[MAX_FILTER_TAPS];
    pass->tapCount = RB_GaussianFilterPoints1D(radius, size[axis], size[axis], MAX_FILTER_TAPS, offsets, weights);
    pass->material = rgp.symmetricFilterMaterial[pass->tapCount - 1];
    for (int32_t i = 0; i < MAX_FILTER_TAPS; ++i)
    {
        pass->taps[i][axis] = offsets[i];
        pass->taps[i][1 - axis] = 0.0f;
        pass->taps[i][2] = 0.0f;
        pass->taps[i][3] = weights[i];
    }
    pass->destWidth = size[0];
    pass->destHeight = size[1];
}

// jb_mp_s: 0x103636C0
static int32_t RB_GenerateGaussianFilterChain(float radiusX, float radiusY, int32_t sourceWidth, int32_t sourceHeight,
    int32_t destWidth, int32_t destHeight, GfxImageFilterPass *passes)
{
    const int32_t size[2] = { destWidth, destHeight };
    constexpr float squared2Taps = MAX_RADIUS_2_TAPS * MAX_RADIUS_2_TAPS;
    constexpr float squared8Taps = MAX_RADIUS_8_TAPS * MAX_RADIUS_8_TAPS;
    int32_t count = 0;
    if (sourceWidth != destWidth || sourceHeight != destHeight)
    {
        if (std::max(radiusX, radiusY) > MAX_RADIUS_2_TAPS)
        {
            // What this pass blurs is taken off; the rest is in pixels of the destination.
            // SUQOS: DEVIATION - the DLL takes the root of a negative number when only one radius is that large.
            radiusX = sqrtf(std::max(radiusX * radiusX - squared2Taps, 0.0f)) * (float)destWidth / (float)sourceWidth;
            radiusY = sqrtf(std::max(radiusY * radiusY - squared2Taps, 0.0f)) * (float)destHeight / (float)sourceHeight;
        }
        else
        {
            radiusX /= 4096.0f;
            radiusY /= 4096.0f;
        }
        RB_GaussianFilterPoints2D(MAX_RADIUS_2_TAPS, sourceWidth, sourceHeight, destWidth, destHeight, &passes[count++]);
    }
    while (count < MAX_FILTER_PASSES && (radiusX >= MIN_RADIUS || radiusY >= MIN_RADIUS))
    {
        const float average = (radiusX + radiusY) * 0.5f;
        if (fabsf(radiusX - radiusY) < MIN_RADIUS && average <= MAX_RADIUS_2_TAPS)
        {
            RB_GaussianFilterPoints2D(average, destWidth, destHeight, destWidth, destHeight, &passes[count++]);
            break;
        }
        const int32_t axis = radiusX > radiusY ? 0 : 1;
        float &radius = axis == 0 ? radiusX : radiusY;
        const float passRadius = std::min(radius, MAX_RADIUS_8_TAPS);
        radius = radius > MAX_RADIUS_8_TAPS ? sqrtf(radius * radius - squared8Taps) : 0.0f;
        RB_GaussianFilterAxis(passRadius, size, axis, &passes[count++]);
    }
    return count;
}

// jb_mp_s: 0x103639A0, 0x10363600, 0x10362FA0
static void RB_FilterImage(const GfxImageFilterPass *passes, int32_t passCount, const GfxImage *source, GfxRenderTargetId dest)
{
    RB_EndSurfaceIfNeeded();
    for (int32_t i = 0; i < passCount; ++i)
    {
        const GfxImageFilterPass &pass = passes[i];
        // Pass 0 draws to ping-pong 0, pass 1 to 1 and so on; the last one to the destination.
        const GfxImage *image = i == 0 ? source : gfxRenderTargets[i & 1 ? R_RENDERTARGET_PINGPONG_0 : R_RENDERTARGET_PINGPONG_1].image;
        const GfxRenderTargetId target = i == passCount - 1 ? dest
            : i & 1                                         ? R_RENDERTARGET_PINGPONG_1
                                                            : R_RENDERTARGET_PINGPONG_0;
        R_SetCodeImageTexture(&gfxCmdBufSourceState, TEXTURE_SRC_CODE_FEEDBACK, image);
        RB_SetRenderTarget(target);
        for (int32_t tap = 0; tap < pass.tapCount; ++tap)
            R_SetCodeConstantFromVec4(&gfxCmdBufSourceState, CONST_SRC_CODE_FILTER_TAP_0 + tap, pass.taps[tap]);
        R_Set2D(&gfxCmdBufSourceState);
        RB_DrawStretchPic(pass.material, 0.0f, 0.0f, (float)pass.destWidth, (float)pass.destHeight, 0.0f, 0.0f, 1.0f, 1.0f, COLOR_WHITE);
        RB_EndTessSurface();
    }
}

// Returns false when the radius is too small for a pass; dest is as it was then. jb_mp_s: 0x10363D20, 0x10363B40
bool RB_GaussianFilterImage(float blurRadius, GfxRenderTargetId source, GfxRenderTargetId dest)
{
    const float radiusY = (float)gfxCmdBufSourceState.sceneViewport.height * blurRadius / 480.0f;
    const float radiusX = vidConfig.aspectRatioScenePixel * radiusY;
    const GfxRenderTarget &from = gfxRenderTargets[source];
    const GfxRenderTarget &to = gfxRenderTargets[dest];
    GfxImageFilterPass passes[MAX_FILTER_PASSES];
    const int32_t passCount = RB_GenerateGaussianFilterChain(radiusX, radiusY, (int32_t)from.width, (int32_t)from.height,
        (int32_t)to.width, (int32_t)to.height, passes);
    RB_FilterImage(passes, passCount, from.image, dest);
    return passCount != 0;
}

// jb_mp_s: 0x1037B680
void RB_BlurScreen(float blurRadius)
{
    const float minRadius = 1440.0f / (float)gfxCmdBufSourceState.sceneViewport.height;
    uint32_t color = COLOR_WHITE;
    if (blurRadius < minRadius)
    {
        // A small blur is a larger one, blended.
        color = (uint32_t)R_FloatToByte(blurRadius / minRadius) << 24 | 0x00FFFFFF;
        blurRadius = minRadius;
    }
    RB_EndSurfaceIfNeeded();
    R_CopyRenderTargetToImage(&gfxCmdBufState, gfxRenderTargets[R_RENDERTARGET_RESOLVED_SCENE].image);
    RB_GaussianFilterImage(blurRadius, R_RENDERTARGET_RESOLVED_SCENE, R_RENDERTARGET_POST_EFFECT_0);
    RB_SetRenderTarget(R_RENDERTARGET_SCENE);
    R_SetCodeImageTexture(&gfxCmdBufSourceState, TEXTURE_SRC_CODE_FEEDBACK, gfxRenderTargets[R_RENDERTARGET_POST_EFFECT_0].image);
    RB_DrawFullScreenColoredQuad(rgp.feedbackBlendMaterial, 0.0f, 0.0f, 1.0f, 1.0f, color);
}

} // namespace qos
