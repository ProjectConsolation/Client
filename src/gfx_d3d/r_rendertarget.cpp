#include "r_gfx.h"

#include <algorithm>
#include <cstdio>

namespace qos
{

GfxRenderTarget gfxRenderTargets[R_RENDERTARGET_NONE + 1];

// jb_mp_s: 0x1038E1F0
const char *R_DescribeFormat(D3DFORMAT format)
{
    static thread_local char text[32];
    switch (format)
    {
    case D3DFMT_A8R8G8B8:
    case D3DFMT_A8B8G8R8: return "24-bit color with 8-bit alpha";
    case D3DFMT_R5G6B5: return "16-bit color";
    case D3DFMT_A1R5G5B5: return "15-bit color with 1-bit alpha";
    case D3DFMT_D16_LOCKABLE:
    case D3DFMT_D16: return "16-bit depth without stencil";
    case D3DFMT_D15S1: return "15-bit depth with 1-bit stencil";
    case D3DFMT_D24S8: return "24-bit depth with 8-bit stencil";
    case D3DFMT_D24X8: return "24-bit depth without stencil";
    default: break;
    }
    snprintf(text, sizeof(text), "unknown format 0x%08x", (uint32_t)format);
    return text;
}

// jb_mp_s: 0x103BD940, 0x1038E1A0
D3DFORMAT R_GetDepthStencilFormat()
{
    const bool canUseD24FS8 = SUCCEEDED(dx.d3d9->CheckDeviceFormat(dx.adapterIndex, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8,
                                  D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D24FS8))
        && SUCCEEDED(dx.d3d9->CheckDepthStencilMatch(dx.adapterIndex, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_D24FS8));
    return canUseD24FS8 ? D3DFMT_D24FS8 : D3DFMT_D24S8;
}

// jb_mp_s: 0x1038E110
static void R_AssignRenderTarget(GfxRenderTargetId dest, GfxRenderTargetId source)
{
    gfxRenderTargets[dest] = gfxRenderTargets[source];
    if (gfxRenderTargets[dest].surface.color)
        gfxRenderTargets[dest].surface.color->AddRef();
    if (gfxRenderTargets[dest].surface.depthStencil)
        gfxRenderTargets[dest].surface.depthStencil->AddRef();
}

// Depth buffers are as large as the desktop, so that they fit any window. jb_mp_s: 0x1038E380
static void R_GetFrameBufferDepthStencilRes(uint32_t *width, uint32_t *height)
{
    if (vidConfig.isFullscreen)
    {
        *width = vidConfig.displayWidth;
        *height = vidConfig.displayHeight;
        return;
    }
    *width = (uint32_t)std::max(GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CXSCREEN));
    *height = (uint32_t)std::max(GetSystemMetrics(SM_CYVIRTUALSCREEN), GetSystemMetrics(SM_CYSCREEN));
}

// jb_mp_s: 0x1038E3F0
static void R_InitFrameBufferTarget()
{
    GfxRenderTarget &target = gfxRenderTargets[R_RENDERTARGET_FRAME_BUFFER];
    target.image = nullptr;
    target.width = vidConfig.displayWidth;
    target.height = vidConfig.displayHeight;
    const HRESULT hr = dx.device->GetSwapChain(0, &dx.windows[0].swapChain);
    if (FAILED(hr))
        R_Error(GFX_ERR_FATAL, "Couldn't get an interface to the swap chain: %s\n", R_ErrorDescription(hr));
    dx.device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &target.surface.color);

    uint32_t width, height;
    R_GetFrameBufferDepthStencilRes(&width, &height);
    const HRESULT depthResult = dx.device->CreateDepthStencilSurface(width, height, dx.depthStencilFormat, dx.multiSampleType,
        dx.multiSampleQuality, FALSE, &target.surface.depthStencil, nullptr);
    if (FAILED(depthResult))
        R_Error(GFX_ERR_FATAL, "Couldn't create a %i x %i depth-stencil surface: %s\n", width, height, R_ErrorDescription(depthResult));
}

// jb_mp_s: 0x1038E4F0
static IDirect3DSurface9 *R_GetSingleSampleDepthStencilSurface()
{
    if (!dx.singleSampleDepthStencilSurface && dx.multiSampleType == D3DMULTISAMPLE_NONE)
        dx.singleSampleDepthStencilSurface = gfxRenderTargets[R_RENDERTARGET_FRAME_BUFFER].surface.depthStencil;
    if (dx.singleSampleDepthStencilSurface)
    {
        dx.singleSampleDepthStencilSurface->AddRef();
        return dx.singleSampleDepthStencilSurface;
    }
    uint32_t width, height;
    R_GetFrameBufferDepthStencilRes(&width, &height);
    const HRESULT hr = dx.device->CreateDepthStencilSurface(width, height, dx.depthStencilFormat, D3DMULTISAMPLE_NONE, 0,
        FALSE, &dx.singleSampleDepthStencilSurface, nullptr);
    if (FAILED(hr))
        R_Error(GFX_ERR_FATAL, "Couldn't create a %i x %i depth-stencil surface: %s\n", width, height, R_ErrorDescription(hr));
    return dx.singleSampleDepthStencilSurface;
}

enum RenderTargetUsage
{
    RENDERTARGET_USAGE_DEPTH,
    RENDERTARGET_USAGE_RENDER,
};

// jb_mp_s: 0x1038E5A0
static void R_InitRenderTargetImage(GfxProgImage imageProg, uint32_t width, uint32_t height, D3DFORMAT format,
    RenderTargetUsage usage, GfxRenderTargetId targetId)
{
    constexpr uint32_t flags = IMAGE_FLAG_RENDERTARGET | IMAGE_FLAG_NOPICMIP | IMAGE_FLAG_NOMIPMAPS;
    GfxImage *image = &g_progImages[imageProg];
    Image_SetupProg(imageProg, IMG_CATEGORY_RENDERTARGET, TS_2D);
    Image_Create2DTexture_PC(image, (uint16_t)width, (uint16_t)height, 1, flags, format);
    Image_TrackTexture(image, flags, format, (int32_t)width, (int32_t)height, 1);
    GfxRenderTarget &target = gfxRenderTargets[targetId];
    target.image = image;
    IDirect3DSurface9 **surface = usage == RENDERTARGET_USAGE_DEPTH ? &target.surface.depthStencil : &target.surface.color;
    ((IDirect3DTexture9 *)image->texture.basemap)->GetSurfaceLevel(0, surface);
    target.width = width;
    target.height = height;
}

// jb_mp_s: 0x1038E640
static void R_InitCameraRenderTarget(GfxProgImage imageProg, uint32_t width, uint32_t height, GfxRenderTargetId targetId)
{
    R_InitRenderTargetImage(imageProg, width, height, D3DFMT_A8R8G8B8, RENDERTARGET_USAGE_RENDER, targetId);
    dx.device->CreateDepthStencilSurface(width, height, dx.depthStencilFormat, D3DMULTISAMPLE_NONE, dx.multiSampleQuality,
        FALSE, &gfxRenderTargets[targetId].surface.depthStencil, nullptr);
}

// tileCount shadow maps below each other. jb_mp_s: 0x1038E750
static void R_InitShadowmapRenderTarget(GfxProgImage imageProg, uint32_t width, uint32_t tileCount, GfxRenderTargetId targetId)
{
    const uint32_t height = width * tileCount;
    // Hardware shadow maps are depth textures and need some colour target; others are colour textures and
    // need a depth buffer.
    const bool isColor = gfxMetrics.shadowmapBuildTechType != TECHNIQUE_BUILD_SHADOWMAP_DEPTH;
    R_InitRenderTargetImage(imageProg, width, height, gfxMetrics.shadowmapFormatPrimary,
        isColor ? RENDERTARGET_USAGE_RENDER : RENDERTARGET_USAGE_DEPTH, targetId);
    GfxRenderTargetSurface &surface = gfxRenderTargets[targetId].surface;
    if (isColor)
    {
        const HRESULT hr = dx.device->CreateDepthStencilSurface(width, height, gfxMetrics.shadowmapFormatSecondary,
            D3DMULTISAMPLE_NONE, 0, FALSE, &surface.depthStencil, nullptr);
        if (FAILED(hr))
            R_Error(GFX_ERR_FATAL, "Couldn't create a %i x %i depth-stencil surface: %s\n", width, height, R_ErrorDescription(hr));
    }
    else
    {
        const HRESULT hr = dx.device->CreateRenderTarget(width, height, gfxMetrics.shadowmapFormatSecondary, D3DMULTISAMPLE_NONE,
            0, FALSE, &surface.color, nullptr);
        if (FAILED(hr))
            R_Error(GFX_ERR_FATAL, "Couldn't create a %i x %i render target surface: %s\n", width, height, R_ErrorDescription(hr));
    }
}

// With the depth buffer that all targets of one sample share.
static void R_InitFullOrPartialRenderTarget(GfxProgImage imageProg, uint32_t width, uint32_t height, D3DFORMAT format,
    GfxRenderTargetId targetId)
{
    R_InitRenderTargetImage(imageProg, std::max(width, 1u), std::max(height, 1u), format, RENDERTARGET_USAGE_RENDER, targetId);
    gfxRenderTargets[targetId].surface.depthStencil = R_GetSingleSampleDepthStencilSurface();
}

// The targets of the frame buffer. Returns its format. jb_mp_s: 0x1038E820
static D3DFORMAT R_InitFullscreenRenderTargets()
{
    R_InitFrameBufferTarget();
    R_AssignRenderTarget(R_RENDERTARGET_SCENE, R_RENDERTARGET_FRAME_BUFFER);
    R_Printf(CON_CHANNEL_GFX, "Requested frame buffer to be %s\n", R_DescribeFormat(D3DFMT_A8R8G8B8));
    D3DSURFACE_DESC desc;
    gfxRenderTargets[R_RENDERTARGET_FRAME_BUFFER].surface.color->GetDesc(&desc);
    R_Printf(CON_CHANNEL_GFX, "DirectX returned a frame buffer that is %s\n", R_DescribeFormat(desc.Format));

    R_InitFullOrPartialRenderTarget(IMAGE_PROG_RESOLVED_SCENE, vidConfig.sceneWidth, vidConfig.sceneHeight, desc.Format, R_RENDERTARGET_RESOLVED_SCENE);
    R_InitCameraRenderTarget(IMAGE_PROG_VIDEO_CAMERA, 512, 384, R_RENDERTARGET_TEXTURE_VIDEO_CAMERA);
    if (rdv.r_zFeather.current.enabled && gfxRenderTargets[R_RENDERTARGET_FLOAT_Z].surface.color)
        R_InitRenderTargetImage(IMAGE_PROG_VIDEO_CAMERA_FLOATZ, 512, 384, D3DFMT_R32F, RENDERTARGET_USAGE_RENDER, R_RENDERTARGET_TEXTURE_VIDEO_CAMERA_FLOATZ);
    R_InitCameraRenderTarget(IMAGE_PROG_VIDEO_CAMERA_MIRROR, 512, 384, R_RENDERTARGET_TEXTURE_VIDEO_CAMERA_MIRROR);
    R_InitCameraRenderTarget(IMAGE_PROG_MOBILE_PHONE_SCREEN, 240, 320, R_RENDERTARGET_TEXTURE_MOBILE_PHONE_SCREEN);
    R_AssignRenderTarget(R_RENDERTARGET_SCENE_BUFFER_NO_MSAA, R_RENDERTARGET_FRAME_BUFFER);
    return desc.Format;
}

// jb_mp_s: 0x1038E9A0
void R_InitRenderTargets()
{
    const D3DFORMAT format = R_InitFullscreenRenderTargets();
    if (rdv.r_zFeather.current.enabled)
        R_InitFullOrPartialRenderTarget(IMAGE_PROG_FLOATZ, vidConfig.sceneWidth, vidConfig.sceneHeight, D3DFMT_R32F, R_RENDERTARGET_FLOAT_Z);
    R_AssignRenderTarget(R_RENDERTARGET_DYNAMICSHADOWS, R_RENDERTARGET_RESOLVED_SCENE);
    R_AssignRenderTarget(R_RENDERTARGET_RESOLVED_POST_SUN, R_RENDERTARGET_RESOLVED_SCENE);
    R_InitRenderTargetImage(IMAGE_PROG_SAVED_SCREEN, std::max(vidConfig.displayWidth, 1u), std::max(vidConfig.displayHeight, 1u),
        format, RENDERTARGET_USAGE_RENDER, R_RENDERTARGET_SAVED_SCREEN);
    if (rdv.r_rendererInUse.current.integer != GFX_RENDERER_SHADER_2)
    {
        R_InitShadowmapRenderTarget(IMAGE_PROG_SHADOWMAP_SUN, 1024, 2, R_RENDERTARGET_SHADOWMAP_SUN);
        R_InitShadowmapRenderTarget(IMAGE_PROG_SHADOWMAP_PLAYERSUN, 512, 1, R_RENDERTARGET_SHADOWMAP_PLAYERSUN);
        R_InitShadowmapRenderTarget(IMAGE_PROG_SHADOWMAP_SPOT, 512, 4, R_RENDERTARGET_SHADOWMAP_SPOT);
    }
    const uint32_t width = vidConfig.sceneWidth / 4;
    const uint32_t height = vidConfig.sceneHeight / 4;
    R_InitFullOrPartialRenderTarget(IMAGE_PROG_POST_EFFECT_SRC, width, height, format, R_RENDERTARGET_POST_EFFECT_SRC);
    R_InitFullOrPartialRenderTarget(IMAGE_PROG_POST_EFFECT_GODRAYS, width, height, format, R_RENDERTARGET_POST_EFFECT_GODRAYS);
    R_InitFullOrPartialRenderTarget(IMAGE_PROG_POST_EFFECT_0, width, height, format, R_RENDERTARGET_POST_EFFECT_0);
    R_InitFullOrPartialRenderTarget(IMAGE_PROG_POST_EFFECT_1, width, height, format, R_RENDERTARGET_POST_EFFECT_1);
    R_InitFullOrPartialRenderTarget(IMAGE_PROG_PINGPONG_0, width, height, format, R_RENDERTARGET_PINGPONG_0);
    R_InitFullOrPartialRenderTarget(IMAGE_PROG_PINGPONG_1, width, height, format, R_RENDERTARGET_PINGPONG_1);
}

// jb_mp_s: 0x1038E2A0
void R_ShutdownRenderTargets()
{
    for (GfxRenderTarget &target : gfxRenderTargets)
    {
        R_ReleaseCom(target.surface.color);
        R_ReleaseCom(target.surface.depthStencil);
        if (target.image)
            Image_Release(target.image);
        target = {};
    }
    dx.singleSampleDepthStencilSurface = nullptr; // the targets had its references
}

} // namespace qos
