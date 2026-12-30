#pragma once

// The types and globals the files of the QoS renderer share.
// Offsets in comments are those of the 32-bit structs in jb_mp_s.dll.

#include "r_d3d.h"
#include "r_host.h"
#include "r_shader_consts.h"

#include "database/zone/load_render.h"

#include <cstddef>
#include <mutex>

namespace qos
{

// ---- vertex types ----

// Index into MaterialVertexDeclaration::decl. Streams of each: g_vertexTypeStreams in r_material.cpp.
// The DLL has no names for them; these follow what draws with them.
enum MaterialVertexDeclType : int32_t
{
    VERTDECL_GENERIC = 0, // GfxVertex: 2D, tessellated and marks
    VERTDECL_1 = 1,       // 40 bytes with a tangent, and a second stream with one float4
    VERTDECL_PACKED = 2,  // the same without the second stream
    VERTDECL_WORLD = 3,   // GfxWorldVertex; + MaterialTechniqueSet::worldVertFormat, up to 14
    VERTDECL_POS_TEX = 15,
    VERTDECL_16 = 16,
    VERTDECL_17 = 17,
    VERTDECL_18 = 18,
};

// The surface types of a GfxDrawSurf (bits 51-54), as vertex types: 0x104BA66C.
constexpr int32_t DRAWSURF_TYPE_COUNT = 11;
extern const int32_t g_surfTypeVertexDecl[DRAWSURF_TYPE_COUNT];

struct GfxVertex
{
    float xyzw[4];
    uint32_t color; // B, G, R, A in memory
    float texCoord[2];
    uint32_t normal; // PackedUnitVec
};
static_assert(sizeof(GfxVertex) == 32);

constexpr uint32_t PACKED_NORMAL_Z = 0x3FFE7F7F; // (0, 0, 1)
constexpr uint32_t COLOR_WHITE = 0xFFFFFFFF;

// ---- device ----

struct GfxConfiguration // 0x10E271C4, set by 0x1031DE60
{
    int32_t maxClientViews = 1;
    int32_t entCount = 1024;
    int32_t entnumNone = 1023;
    int32_t unknown_0C = 14;
    int32_t unknown_10 = 53;
    const char *codeFastFileName = "code_post_gfx_mp";
    const char *uiFastFileName = "ui_mp";
    const char *commonFastFileName = "common_mp";
};

struct vidConfig_t // 0x10E27190
{
    uint32_t sceneWidth;
    uint32_t sceneHeight;
    uint32_t displayWidth;
    uint32_t displayHeight;
    uint32_t displayFrequency;
    int32_t unknown_14;
    int32_t isFullscreen;
    float aspectRatioWindow;
    float aspectRatioScenePixel;
    float aspectRatioDisplayPixel;
    uint32_t maxTextureSize;
    uint32_t maxTextureMaps;
    bool deviceSupportsGamma;
};

struct GfxMetrics // 0x10E272E4
{
    uint16_t cubemapShotRes;
    uint16_t cubemapShotPixelBorder;
    bool hasAnisotropicMinFilter;
    bool hasAnisotropicMagFilter;
    int32_t maxAnisotropy;
    int32_t maxClipPlanes;
    bool hasHardwareShadowmap;
    D3DFORMAT shadowmapFormatPrimary;
    D3DFORMAT shadowmapFormatSecondary;
    MaterialTechniqueType shadowmapBuildTechType;
    uint8_t shadowmapSamplerState;
    bool slopeScaleDepthBias;
    bool canMipCubemaps;
    bool hasTransparencyMsaa;
};

struct GfxWindowParms
{
    HWND hwnd;
    int32_t hz;
    bool fullscreen;
    int32_t x;
    int32_t y;
    bool wideScreen;
    int32_t sceneWidth;
    int32_t sceneHeight;
    int32_t displayWidth;
    int32_t displayHeight;
    int32_t aaSamples;
};

struct GfxWindowTarget
{
    HWND hwnd;
    IDirect3DSwapChain9 *swapChain;
    int32_t width;
    int32_t height;
};

enum GfxGpuSync : int32_t
{
    GPU_SYNC_OFF = 0,
    GPU_SYNC_BEGINNING = 1,
    GPU_SYNC_BEFORE_PRESENT = 2,
    GPU_SYNC_ADAPTIVE = 3,
};

constexpr uint32_t MAX_DISPLAY_MODES = 256;

struct DxGlobals // 0x10E24500
{
    IDirect3D9 *d3d9;
    IDirect3DDevice9 *device;
    uint32_t adapterIndex;
    D3DFORMAT depthStencilFormat;
    uint32_t displayModeCount;
    D3DDISPLAYMODE displayModes[MAX_DISPLAY_MODES];
    const char *resolutionNameTable[MAX_DISPLAY_MODES + 1];
    const char *refreshRateNameTable[MAX_DISPLAY_MODES + 1];
    char modeText[5120];
    int32_t gpuSync; // GfxGpuSync
    D3DMULTISAMPLE_TYPE multiSampleType;
    uint32_t multiSampleQuality;
    int32_t sunSpriteSamples;
    IDirect3DSurface9 *singleSampleDepthStencilSurface;
    bool deviceLost;
    bool inScene;
    int32_t targetWindowIndex;
    int32_t windowCount;
    GfxWindowTarget windows[1];
    D3DPRESENT_PARAMETERS presentParameters;
    // GPU synchronization
    IDirect3DQuery9 *flushGpuQuery;
    bool flushGpuQueryIssued;
    int32_t gpuSyncDelay;
    // sampler filters, from the texture filter dvars
    D3DTEXTUREFILTERTYPE linearNonMippedMinFilter;
    D3DTEXTUREFILTERTYPE linearNonMippedMagFilter;
    D3DTEXTUREFILTERTYPE linearMippedMinFilter;
    D3DTEXTUREFILTERTYPE linearMippedMagFilter;
    D3DTEXTUREFILTERTYPE anisotropicMinFilter;
    D3DTEXTUREFILTERTYPE anisotropicMagFilter;
    int32_t linearMippedAnisotropy;
    int32_t anisotropyFor2x;
    int32_t anisotropyFor4x;
    int32_t mipFilterMode;
    float mipBias;
};

extern DxGlobals dx;
extern vidConfig_t vidConfig;
extern GfxMetrics gfxMetrics;
extern GfxConfiguration gfxCfg;
// CRITSECT_DXDEVICE (0x114DB000): objects are made on the database thread too.
extern std::recursive_mutex g_dxDeviceLock;

template <typename T>
void R_ReleaseCom(T *&object)
{
    if (object)
        object->Release();
    object = nullptr;
}

// ---- images made by the renderer ----

// The images of 0x11056F10, in the order of their names at 0x1055DD40.
enum GfxProgImage : int32_t
{
    IMAGE_PROG_SHADOW_COOKIE = 0,
    IMAGE_PROG_SHADOW_COOKIE_BLUR = 1,
    IMAGE_PROG_SHADOWMAP_SUN = 2,
    IMAGE_PROG_SHADOWMAP_SPOT = 3,
    IMAGE_PROG_SHADOWMAP_PLAYERSUN = 4,
    IMAGE_PROG_FLOATZ = 5,
    IMAGE_PROG_POST_EFFECT_SRC = 6,
    IMAGE_PROG_POST_EFFECT_GODRAYS = 7,
    IMAGE_PROG_POST_EFFECT_0 = 8,
    IMAGE_PROG_POST_EFFECT_1 = 9,
    IMAGE_PROG_PINGPONG_0 = 10,
    IMAGE_PROG_PINGPONG_1 = 11,
    IMAGE_PROG_RESOLVED_POST_SUN = 12,
    IMAGE_PROG_RESOLVED_SCENE = 13,
    IMAGE_PROG_SAVED_SCREEN = 14,
    IMAGE_PROG_RAW = 15,
    IMAGE_PROG_MODEL_LIGHTING_0 = 16,
    IMAGE_PROG_MODEL_LIGHTING_1 = 17,
    IMAGE_PROG_VIDEO_CAMERA = 18,
    IMAGE_PROG_VIDEO_CAMERA_FLOATZ = 19,
    IMAGE_PROG_VIDEO_CAMERA_MIRROR = 20,
    IMAGE_PROG_MOBILE_PHONE_SCREEN = 21,
    IMAGE_PROG_FRAME_BUFFER_0 = 22,
    IMAGE_PROG_FRAME_BUFFER_1 = 23,
    IMAGE_PROG_COUNT = 24,
};

extern GfxImage g_progImages[IMAGE_PROG_COUNT];

// The flags of Image_Setup.
enum ImageSetupFlags : uint32_t
{
    IMAGE_FLAG_NOPICMIP = 0x1,
    IMAGE_FLAG_NOMIPMAPS = 0x2,
    IMAGE_FLAG_CUBEMAP = 0x4,
    IMAGE_FLAG_VOLUMEMAP = 0x8,
    IMAGE_FLAG_DYNAMIC = 0x10000,
    IMAGE_FLAG_RENDERTARGET = 0x20000, // depth-stencil when the format is one
    IMAGE_FLAG_SYSTEMMEM = 0x40000,
};

// Creates the texture of an image from its loadDef; nothing happens when it has one already.
// jb_mp_s: 0x103ADD20 (called while the zone loads)
void Load_Texture(GfxImage *image);
void Image_Release(GfxImage *image);
size_t Image_GetTextureCount(); // that Direct3D has now
bool Image_HasTexture(const GfxImage *image);
void Image_SetupProg(GfxProgImage prog, uint8_t category, uint8_t semantic);
void Image_Setup(GfxImage *image, uint16_t width, uint16_t height, uint16_t depth, uint32_t flags, D3DFORMAT format);
void Image_Create2DTexture_PC(GfxImage *image, uint16_t width, uint16_t height, int32_t mipmapCount, uint32_t flags, D3DFORMAT format);
void Image_Create3DTexture_PC(GfxImage *image, uint16_t width, uint16_t height, uint16_t depth, int32_t mipmapCount, uint32_t flags, D3DFORMAT format);
void Image_CreateCubeTexture_PC(GfxImage *image, uint16_t edgeLength, int32_t mipmapCount, D3DFORMAT format);
void Image_TrackTexture(GfxImage *image, uint32_t flags, D3DFORMAT format, int32_t width, int32_t height, int32_t depth);
// Writes one mip level (of one face).
void Image_UploadData(const GfxImage *image, D3DFORMAT format, D3DCUBEMAP_FACES face, uint32_t mipLevel, const uint8_t *data);
uint32_t Image_GetCardMemoryAmountForMipLevel(D3DFORMAT format, uint32_t mipWidth, uint32_t mipHeight, uint32_t mipDepth);
void R_InitImages();
void R_SetPicmip();
void R_ImageList_f(bool all);
void R_SetTextureFilterDvars(); // 0x103AE5E0

// ---- render targets ----

enum GfxRenderTargetId : int32_t
{
    R_RENDERTARGET_SAVED_SCREEN = 0,
    R_RENDERTARGET_FRAME_BUFFER = 1,
    R_RENDERTARGET_SCENE = 2,
    R_RENDERTARGET_RESOLVED_POST_SUN = 3,
    R_RENDERTARGET_RESOLVED_SCENE = 4,
    R_RENDERTARGET_FLOAT_Z = 5,
    R_RENDERTARGET_DYNAMICSHADOWS = 6,
    R_RENDERTARGET_PINGPONG_0 = 7,
    R_RENDERTARGET_PINGPONG_1 = 8,
    R_RENDERTARGET_SHADOWCOOKIE = 9,
    R_RENDERTARGET_SHADOWCOOKIE_BLUR = 10,
    R_RENDERTARGET_POST_EFFECT_SRC = 11,
    R_RENDERTARGET_POST_EFFECT_GODRAYS = 12,
    R_RENDERTARGET_POST_EFFECT_0 = 13,
    R_RENDERTARGET_POST_EFFECT_1 = 14,
    R_RENDERTARGET_SHADOWMAP_SUN = 15,
    R_RENDERTARGET_SHADOWMAP_SPOT = 16,
    R_RENDERTARGET_SHADOWMAP_PLAYERSUN = 17,
    R_RENDERTARGET_TEXTURE_VIDEO_CAMERA = 18,
    R_RENDERTARGET_TEXTURE_VIDEO_CAMERA_FLOATZ = 19,
    R_RENDERTARGET_TEXTURE_VIDEO_CAMERA_MIRROR = 20,
    R_RENDERTARGET_TEXTURE_MOBILE_PHONE_SCREEN = 21,
    R_RENDERTARGET_STENCIL = 22, // never made
    R_RENDERTARGET_SCENE_BUFFER_NO_MSAA = 23,
    R_RENDERTARGET_COUNT = 24,
    R_RENDERTARGET_NONE = 25, // the state before the first one is bound
};

struct GfxRenderTargetSurface
{
    IDirect3DSurface9 *color;
    IDirect3DSurface9 *depthStencil;
};

struct GfxRenderTarget // 0x11147390
{
    GfxImage *image;
    GfxRenderTargetSurface surface;
    uint32_t width;
    uint32_t height;
};

extern GfxRenderTarget gfxRenderTargets[R_RENDERTARGET_NONE + 1];
// Whether a target is drawn to with the viewport of the scene (0) or all of it (1): 0x104BA818.
extern const int32_t g_renderTargetViewportBehavior[R_RENDERTARGET_COUNT];

const char *R_DescribeFormat(D3DFORMAT format);
D3DFORMAT R_GetDepthStencilFormat();
void R_InitRenderTargets();
void R_ShutdownRenderTargets();

// ---- registered assets ----

struct r_global_permanent_t // 0x10C4A2C8
{
    GfxImage *whiteImage;
    GfxImage *blackImage;
    GfxImage *grayImage;
    GfxImage *identityNormalMapImage;
    GfxImage *rawImage;
    GfxLightDef *dlightDef;

    Material *defaultMaterial;
    Material *whiteMaterial;
    Material *additiveMaterial;
    Material *glareBlindMaterial;
    Material *pointMaterial;
    Material *lineMaterial;
    Material *lineMaterialNoDepth;
    Material *clearAlphaStencilMaterial;
    Material *depthPrepassMaterial;
    Material *shadowClearMaterial;
    Material *shadowCookieOverlayMaterial;
    Material *shadowCookieBlurMaterial;
    Material *shadowCasterMaterial;
    Material *shadowOverlayMaterial;
    Material *stencilShadowMaterial;
    Material *stencilDisplayMaterial;
    Material *floatZDisplayMaterial;
    Material *shellShockBlurredMaterial;
    Material *shellShockFlashedMaterial;
    Material *colorChannelMixerMaterial;
    Material *frameColorDebugMaterial;
    Material *frameAlphaDebugMaterial;
    Material *feedbackBlendMaterial;
    Material *feedbackFilmBlendMaterial;
    Material *feedbackReplaceMaterial;
    Material *cinematicMaterial;
    Material *dofDownsampleMaterial;
    Material *dofNearCocMaterial;
    Material *smallBlurMaterial;
    Material *postFxDofMaterial;
    Material *postFxDofColorMaterial;
    Material *reviveFxMaterial;
    Material *motionBlurMaterial;
    Material *postFxColorMaterial;
    Material *glowConsistentSetupMaterial;
    Material *glowApplyBloomMaterial;
    Material *godraysStencilMaterial;
    Material *godraysAlphaMaterial;
    Material *godraysZBufferMaterial;
    Material *godraysTestMaterial;
    Material *poisonMaterial;
    Material *resampleMsaaMaterial;
    Material *upscaleXMaterial;
    Material *upscaleYMaterial;
    Material *gammaSmpte240mMaterial;
    Material *gammaRec709Material;
    Material *gammaSrgbMaterial;
    Material *gammaUserMaterial;
    Material *ssaoMaterial;
    Material *glowGodraysMaterial;
    Material *symmetricFilterMaterial[8];
    Material *pixelCostAddDepthAlwaysMaterial;
    Material *pixelCostAddDepthDisableMaterial;
    Material *pixelCostAddDepthEqualMaterial;
    Material *pixelCostAddDepthLessMaterial;
    Material *pixelCostAddDepthWriteMaterial;
    Material *pixelCostAddNoDepthWriteMaterial;
    Material *pixelCostColorCodeMaterial;

    int32_t savedScreenTimes[4]; // 0x10C4A3F0
};
extern r_global_permanent_t rgp;

// ---- materials ----

// Create the Direct3D objects of a technique set, or of all its parts that have none yet.
// jb_mp_s: 0x103B2990, 0x103B2920, 0x103B2890 (called while the zone loads)
void Load_CreateTechniqueSetObjects(MaterialTechniqueSet *techniqueSet);
void Load_CreateMaterialVertexShader(MaterialVertexShader *shader);
void Load_CreateMaterialPixelShader(MaterialPixelShader *shader);
void Load_BuildVertexDecl(MaterialVertexDeclaration *vertexDecl);
void Material_ReleaseTechniqueSet(MaterialTechniqueSet *techniqueSet);
// 2D materials for the default ones and the technique sets for the current options.
void Material_Init();
Material *Material_RegisterHandle(const char *name);
void Material_DirtyTechniqueSetOverrides();
bool Material_AreTechniqueSetOverridesDirty();
void Material_OverrideTechniqueSets();
// How often Material_OverrideTechniqueSets changed something: the order of the materials is old then.
uint32_t Material_GetOverrideCount();
void Material_RemapTechniqueSet(MaterialTechniqueSet *techniqueSet);
// The technique set of a material for the current options.
inline MaterialTechnique *Material_GetTechnique(const Material *material, int32_t techType)
{
    const MaterialTechniqueSet *techniqueSet = material->techniqueSet;
    if (techniqueSet->remappedTechniqueSet)
        techniqueSet = techniqueSet->remappedTechniqueSet;
    return techniqueSet->techniques[techType];
}

// ---- fonts ----

Font_s *R_RegisterFont(const char *name);
int32_t R_TextWidth(const char *text, int32_t maxChars, const Font_s *font);
// Reads a text that lies in a ring of charPoolSize (a power of 2) characters.
int32_t R_ConsoleTextWidth(const char *textPool, int32_t charPoolSize, int32_t firstChar, int32_t charCount, const Font_s *font);
int32_t R_TextHeight(const Font_s *font);
const char *R_TextLineWrapPosition(const char *text, int32_t bufferSize, int32_t pixelsAvailable, const Font_s *font, float scale);
const Glyph *R_GetCharacterGlyph(const Font_s *font, uint32_t letter);
// SEH_ReadCharFromString and SEH_PrintStrlen
uint32_t R_ReadCharFromString(const char **text);
int32_t R_PrintStrlen(const char *text);
bool R_IsColorCode(const char *afterCaret);

// Icons in a text (^\x01 and ^\x02) carry their material in 4 bytes.
constexpr int32_t TEXT_ICON_BYTES = 7;
void R_EncodeTextMaterial(char out[4], const Material *material);
Material *R_DecodeTextMaterial(const char *in);

// ---- colours ----

// Floats R, G, B, A to a D3DCOLOR. jb_mp_s: 0x1010F5B0
uint32_t R_ConvertColorToBytes(const float *color);
uint8_t R_FloatToByte(float value); // 0x1010F330

} // namespace qos
