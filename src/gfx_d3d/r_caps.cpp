#include "r_caps.h"
#include "r_host.h"

#include <cstddef>
#include <iterator>

namespace qos
{

enum DxCapsResponse : int32_t
{
    DX_CAPS_RESPONSE_QUIT = 0,
    DX_CAPS_RESPONSE_WARN = 1,
    DX_CAPS_RESPONSE_INFO = 2,
    DX_CAPS_RESPONSE_FORBID_SM3 = 3,
};

struct DxCapsCheckBits
{
    size_t offset;
    uint32_t setBits;   // fails when one of these is set
    uint32_t clearBits; // fails when one of these is not set
    DxCapsResponse response;
    const char *message;
};

struct DxCapsCheckInt
{
    size_t offset;
    uint32_t min;
    uint32_t max;
    DxCapsResponse response;
    const char *message;
};

// 0x104BA3D8
static const DxCapsCheckBits s_capsCheckBits[] = {
    { offsetof(D3DCAPS9, Caps2), 0, 0x20000000, DX_CAPS_RESPONSE_QUIT, "doesn't support dynamic textures" },
    { offsetof(D3DCAPS9, Caps2), 0, 0x20000, DX_CAPS_RESPONSE_WARN, "doesn't support fullscreen gamma" },
    { offsetof(D3DCAPS9, Caps3), 0, 0x20, DX_CAPS_RESPONSE_QUIT, "doesn't support alpha blending" },
    { offsetof(D3DCAPS9, Caps3), 0, 0x100, DX_CAPS_RESPONSE_WARN, "doesn't accelerate dynamic textures" },
    { offsetof(D3DCAPS9, PresentationIntervals), 0, 0x80000000, DX_CAPS_RESPONSE_WARN, "doesn't support immediate frame buffer swapping" },
    { offsetof(D3DCAPS9, PresentationIntervals), 0, 0x1, DX_CAPS_RESPONSE_WARN, "doesn't support vertical sync" },
    { offsetof(D3DCAPS9, DevCaps), 0, 0x8000, DX_CAPS_RESPONSE_QUIT, "is not at least DirectX 7 compliant" },
    { offsetof(D3DCAPS9, DevCaps), 0, 0x10400, DX_CAPS_RESPONSE_WARN, "doesn't accelerate transform and lighting" },
    { offsetof(D3DCAPS9, DevCaps), 0, 0x80000, DX_CAPS_RESPONSE_WARN, "doesn't accelerate rasterization" },
    { offsetof(D3DCAPS9, PrimitiveMiscCaps), 0, 0x2, DX_CAPS_RESPONSE_QUIT, "can't disable depth buffer writes" },
    { offsetof(D3DCAPS9, PrimitiveMiscCaps), 0, 0x80, DX_CAPS_RESPONSE_QUIT, "can't disable individual color channel writes" },
    { offsetof(D3DCAPS9, PrimitiveMiscCaps), 0, 0x800, DX_CAPS_RESPONSE_QUIT, "doesn't support frame buffer blending ops beside add" },
    { offsetof(D3DCAPS9, PrimitiveMiscCaps), 0, 0x20000, DX_CAPS_RESPONSE_QUIT, "doesn't support separate alpha blend, glow will be disabled" },
    { offsetof(D3DCAPS9, PrimitiveMiscCaps), 0, 0x70, DX_CAPS_RESPONSE_QUIT, "doesn't support all face culling modes" },
    { offsetof(D3DCAPS9, RasterCaps), 0, 0x2000000, DX_CAPS_RESPONSE_INFO, "doesn't support high-quality polygon offset" },
    { offsetof(D3DCAPS9, ZCmpCaps), 0, 0x8D, DX_CAPS_RESPONSE_QUIT, "doesn't support the required depth comparison modes" },
    { offsetof(D3DCAPS9, SrcBlendCaps), 0, 0x3FF, DX_CAPS_RESPONSE_QUIT, "doesn't support the required frame buffer source blend modes" },
    { offsetof(D3DCAPS9, DestBlendCaps), 0, 0x3FF, DX_CAPS_RESPONSE_QUIT, "doesn't support the required frame buffer destination blend modes" },
    { offsetof(D3DCAPS9, AlphaCmpCaps), 0, 0xD2, DX_CAPS_RESPONSE_QUIT, "doesn't support the required alpha comparison modes" },
    { offsetof(D3DCAPS9, TextureCaps), 0, 0x4, DX_CAPS_RESPONSE_QUIT, "doesn't support alpha in textures" },
    { offsetof(D3DCAPS9, TextureCaps), 0, 0x800, DX_CAPS_RESPONSE_QUIT, "doesn't support cubemap textures" },
    { offsetof(D3DCAPS9, TextureCaps), 0, 0x4000, DX_CAPS_RESPONSE_QUIT, "doesn't support mipmapped textures" },
    { offsetof(D3DCAPS9, TextureCaps), 0x2, 0x100, DX_CAPS_RESPONSE_QUIT, "doesn't support restricted use of non-power-of-2 textures" },
    { offsetof(D3DCAPS9, TextureCaps), 0, 0x1, DX_CAPS_RESPONSE_WARN, "doesn't support perspective correct texturing" },
    { offsetof(D3DCAPS9, TextureCaps), 0x20, 0, DX_CAPS_RESPONSE_QUIT, "doesn't support non-square textures" },
    { offsetof(D3DCAPS9, TextureFilterCaps), 0, 0x3030300, DX_CAPS_RESPONSE_QUIT, "doesn't support the required texture filtering modes" },
    { offsetof(D3DCAPS9, CubeTextureFilterCaps), 0, 0x3000300, DX_CAPS_RESPONSE_QUIT, "doesn't support the required cubemap texture filtering modes" },
    { offsetof(D3DCAPS9, TextureAddressCaps), 0, 0x4, DX_CAPS_RESPONSE_QUIT, "doesn't support texture clamping" },
    { offsetof(D3DCAPS9, TextureAddressCaps), 0, 0x1, DX_CAPS_RESPONSE_QUIT, "doesn't support texture wrapping" },
    { offsetof(D3DCAPS9, StencilCaps), 0, 0x1FF, DX_CAPS_RESPONSE_INFO, "doesn't support the required stencil operations" },
    { offsetof(D3DCAPS9, DevCaps2), 0, 0x1, DX_CAPS_RESPONSE_QUIT, "doesn't support vertex stream offsets" },
    { offsetof(D3DCAPS9, StretchRectFilterCaps), 0, 0x200, DX_CAPS_RESPONSE_WARN, "doesn't support linear filtering when copying and shrinking the frame buffer" },
    { offsetof(D3DCAPS9, DeclTypes), 0, 0x1, DX_CAPS_RESPONSE_QUIT, "doesn't support UBYTE4N vertex data" },
};
static_assert(std::size(s_capsCheckBits) == 33);

// 0x104BA698
static const DxCapsCheckInt s_capsCheckInt[] = {
    { offsetof(D3DCAPS9, MaxTextureBlendStages), 8, 0xFFFFFFFF, DX_CAPS_RESPONSE_QUIT, "doesn't support enough texture coordinates for the DirectX 9 code path" },
    { offsetof(D3DCAPS9, MaxSimultaneousTextures), 8, 0xFFFFFFFF, DX_CAPS_RESPONSE_QUIT, "doesn't support enough textures for the DirectX 9 code path" },
    { offsetof(D3DCAPS9, MaxStreams), 1, 0xFFFFFFFF, DX_CAPS_RESPONSE_QUIT, "is not a DirectX 9 driver" },
    { offsetof(D3DCAPS9, VertexShaderVersion), 0xFFFE0200, 0xFFFEFFFF, DX_CAPS_RESPONSE_QUIT, "doesn't support vertex shader 2.0 or better" },
    { offsetof(D3DCAPS9, PixelShaderVersion), 0xFFFF0200, 0xFFFFFFFF, DX_CAPS_RESPONSE_QUIT, "doesn't support pixel shader 2.0 or better" },
    { offsetof(D3DCAPS9, VertexShaderVersion), 0xFFFE0300, 0xFFFEFFFF, DX_CAPS_RESPONSE_FORBID_SM3, "doesn't support vertex shader 3.0 or better" },
    { offsetof(D3DCAPS9, PixelShaderVersion), 0xFFFF0300, 0xFFFFFFFF, DX_CAPS_RESPONSE_FORBID_SM3, "doesn't support pixel shader 3.0 or better" },
};
static_assert(std::size(s_capsCheckInt) == 7);

// jb_mp_s.dll's offsets, to be sure that the fields above are the ones it reads.
static_assert(offsetof(D3DCAPS9, StretchRectFilterCaps) == 244 && offsetof(D3DCAPS9, DeclTypes) == 236);
static_assert(offsetof(D3DCAPS9, DevCaps2) == 212 && offsetof(D3DCAPS9, MaxTextureBlendStages) == 148);
static_assert(offsetof(D3DCAPS9, VertexShaderVersion) == 196 && offsetof(D3DCAPS9, PixelShaderVersion) == 204);

// jb_mp_s: 0x10454F00
static void R_RespondToMissingCaps(DxCapsResponse response, const char *message, uint32_t *availableRenderers)
{
    const auto print = response == DX_CAPS_RESPONSE_WARN ? R_PrintWarning : R_Printf;
    print(CON_CHANNEL_GFX, "Video card or driver %s.\n", message);
    if (response == DX_CAPS_RESPONSE_QUIT)
        R_Error(GFX_ERR_FATAL, "Video card or driver %s.\n", message);
    if (response == DX_CAPS_RESPONSE_FORBID_SM3)
    {
        *availableRenderers &= ~2u;
        // The DLL's text says 2.0 although it is 3.0 that is dropped.
        print(CON_CHANNEL_GFX, "  Shader model 2.0 rendering path will not be available.\n");
    }
}

// jb_mp_s: 0x10454F70
uint32_t R_CheckDxCaps(const D3DCAPS9 &caps)
{
    const auto getCap = [&caps](size_t offset) { return *(const uint32_t *)((const uint8_t *)&caps + offset); };
    uint32_t availableRenderers = 3;
    for (const DxCapsCheckBits &check : s_capsCheckBits)
    {
        const uint32_t value = getCap(check.offset);
        // The DLL's order of tests: a check passes when all clearBits are set, unless a setBits test fails.
        const bool missing = (~value & check.clearBits) != 0;
        const bool unwanted = (value & check.setBits) != 0;
        if (check.clearBits && !missing)
            continue;
        if (check.setBits && !unwanted)
            continue;
        R_RespondToMissingCaps(check.response, check.message, &availableRenderers);
    }
    for (const DxCapsCheckInt &check : s_capsCheckInt)
    {
        const uint32_t value = getCap(check.offset);
        if (value < check.min || value > check.max)
            R_RespondToMissingCaps(check.response, check.message, &availableRenderers);
    }
    return availableRenderers;
}

} // namespace qos
