#pragma once

// The state of the back end: what is bound to the device, and the constants, images and matrices that the
// shader arguments of a pass read.

#include "r_gfx.h"

#include <cstddef>
#include <cstdint>

namespace qos
{

// SUQOS: DEVIATION - cg_vm_fov of the Client mod. 0: the view model has the field of view of the world.
struct GfxViewModelFov
{
    float fov;
    float adsFraction; // 1: aimed down the sight, where the field of view of the game stays
};
extern GfxViewModelFov g_viewModelFov;

struct GfxMatrix
{
    float m[4][4];
};
static_assert(sizeof(GfxMatrix) == 64);

struct GfxViewport
{
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
};

struct GfxScaledPlacement
{
    float quat[4];
    float origin[3];
    float scale;
};
static_assert(sizeof(GfxScaledPlacement) == 32);

struct GfxViewParms // 512 bytes in the DLL
{
    GfxMatrix viewMatrix;                  // 0
    GfxMatrix projectionMatrix;            // 64
    GfxMatrix viewProjectionMatrix;        // 128
    GfxMatrix inverseViewProjectionMatrix; // 192
    float inverseViewProjectionRows[4][4]; // 256: the last one with rows and columns swapped
    float unknown_140[32];                 // 320
    float origin[4];                       // 448
    float axis[3][3];                      // 464
    float depthHackNearClip;               // 500
    float unknown_1F8[2];                  // 504
};
static_assert(sizeof(GfxViewParms) == 512);
static_assert(offsetof(GfxViewParms, depthHackNearClip) == 500);

struct GfxSceneDef
{
    int32_t time;
    float floatTime;
    float viewOffset[3];
    float unknown_14;
};
static_assert(sizeof(GfxSceneDef) == 24);

struct GfxCodeImage
{
    uint8_t samplerState;
    const GfxImage *image;
    const char *name; // for the error when the image is missing; null when it has none in the DLL
};

struct GfxBackEndData;

struct GfxCmdBufInput // 0x720 bytes in the DLL
{
    float consts[CONST_SRC_CODE_COUNT][4];
    GfxCodeImage codeImages[TEXTURE_SRC_CODE_COUNT];
    const GfxBackEndData *data;
};

enum GfxViewMode : int32_t
{
    VIEW_MODE_NONE = 0,
    VIEW_MODE_3D = 1,
    VIEW_MODE_2D = 2,
    VIEW_MODE_IDENTITY = 3,
};

enum GfxViewportBehavior : int32_t
{
    GFX_USE_VIEWPORT_FOR_VIEW = 0,
    GFX_USE_VIEWPORT_FULL = 1,
};

enum GfxDepthRangeType : int32_t
{
    GFX_DEPTH_RANGE_FULL = -1,
    GFX_DEPTH_RANGE_SCENE = 0,     // 0.015625 to 1
    GFX_DEPTH_RANGE_VIEWMODEL = 2, // 0 to 0.015625
};

constexpr float DEPTH_RANGE_SPLIT = 0.015625f;

struct GfxCmdBufSourceState // 0x1300 bytes in the DLL
{
    GfxMatrix matrices[CODE_MATRIX_COUNT];           // 0
    GfxCmdBufInput input;                            // 2048
    GfxViewParms viewParms;                          // 3872: relative to eyeOffset
    GfxMatrix shadowLookupMatrix;                    // 4384
    const GfxMatrix *shadowLookupMatrixSource;       // 4448
    uint16_t constVersions[CONST_SRC_TOTAL_COUNT];   // 4452
    uint16_t matrixVersions[CODE_MATRIX_TYPE_COUNT]; // 4692
    float eyeOffset[4];                              // 4708
    int32_t shadowableLightForShadowLookupMatrix;    // 4724
    const GfxScaledPlacement *objectPlacement;       // 4728
    const GfxViewParms *viewParms3D;                 // 4732
    uint32_t depthHackFlags;                         // 4736: 2 for the view model
    int32_t lightmapIndex;                           // 4740: 31 for none
    GfxScaledPlacement skinnedPlacement;             // 4744
    int32_t cameraView;                              // 4776
    GfxViewMode viewMode;                            // 4780
    GfxSceneDef sceneDef;                            // 4784
    GfxViewport sceneViewport;                       // 4808
    float materialTime;                              // 4824
    GfxViewportBehavior viewportBehavior;            // 4828
    int32_t renderTargetWidth;                       // 4832
    int32_t renderTargetHeight;                      // 4836
    bool viewportIsDirty;                            // 4840
    int32_t shadowableLightIndex;                    // 4844
    GfxRenderTargetId renderTarget2D;                // 4848
};

struct GfxDrawPrimArgs
{
    int32_t vertexCount;
    int32_t triCount;
    int32_t baseIndex;
};

struct GfxCmdBufPrimState // at 84
{
    IDirect3DDevice9 *device;
    IDirect3DIndexBuffer9 *indexBuffer;
    int32_t vertDeclType; // MaterialVertexDeclType
    struct
    {
        uint32_t stride;
        IDirect3DVertexBuffer9 *vb;
        uint32_t offset;
    } streams[3];
    IDirect3DVertexDeclaration9 *vertexDecl;
};

// What was last written to a shader register: the argument and the version of its value.
struct GfxShaderConstantState
{
    uint32_t arg;
    uint32_t version;
};

constexpr uint32_t MAX_SAMPLERS = 16;
constexpr uint32_t VERTEX_SHADER_CONST_STATES = 64;
constexpr uint32_t PIXEL_SHADER_CONST_STATES = 256;

struct GfxCmdBufState // 0xAE0 bytes in the DLL
{
    uint8_t samplerState[MAX_SAMPLERS];          // 0
    const GfxImage *samplerTexture[MAX_SAMPLERS]; // 16
    GfxCmdBufSourceState *source;                // 80
    GfxCmdBufPrimState prim;                     // 84
    const Material *material;                    // 136
    int32_t techType;                            // 140
    const MaterialTechnique *technique;          // 144
    const MaterialPass *pass;                    // 148
    uint16_t passIndex;                          // 152
    uint16_t shadowmapPolygonOffset;             // 154: which sm_*polygonOffset dvars apply
    int32_t depthRangeType;                      // 156
    float depthRangeNear;                        // 160
    float depthRangeFar;                         // 164
    GfxShaderConstantState vertexShaderConstState[VERTEX_SHADER_CONST_STATES]; // 168
    GfxShaderConstantState pixelShaderConstState[PIXEL_SHADER_CONST_STATES];   // 680
    uint8_t alphaRef;                            // 2728
    uint32_t refStateBits[2];                    // 2732
    uint32_t activeStateBits[2];                 // 2740
    const MaterialPixelShader *pixelShader;      // 2748
    const MaterialVertexShader *vertexShader;    // 2752
    GfxViewport viewport;                        // 2756
    GfxRenderTargetId renderTargetId;            // 2772
};

extern GfxCmdBufSourceState gfxCmdBufSourceState; // 0x11054A10
extern GfxCmdBufState gfxCmdBufState;             // 0x11055D10
extern GfxCmdBufInput gfxCmdBufInput;             // 0x110567F0: a copy of the source's input, taken each frame

// The state bits of a pass.
enum GfxStateBits0 : uint32_t
{
    GFXS0_SRCBLEND_RGB_MASK = 0x0000000F,
    GFXS0_SRCBLEND_RGB_SHIFT = 0,
    GFXS0_DSTBLEND_RGB_MASK = 0x000000F0,
    GFXS0_DSTBLEND_RGB_SHIFT = 4,
    GFXS0_BLENDOP_RGB_MASK = 0x00000700, // 0: no blending
    GFXS0_BLENDOP_RGB_SHIFT = 8,
    GFXS0_BLEND_RGB_MASK = 0x000007FF,
    GFXS0_ATEST_DISABLE = 0x00000800,
    GFXS0_ATEST_GT_0 = 0x00001000,
    GFXS0_ATEST_LT_128 = 0x00002000,
    GFXS0_ATEST_GE_128 = 0x00003000,
    GFXS0_ATEST_MASK = 0x00003000,
    GFXS0_CULL_SHIFT = 14, // 1: none, 2: back, 3: front
    GFXS0_CULL_MASK = 0x0000C000,
    GFXS0_SRCBLEND_ALPHA_MASK = 0x000F0000,
    GFXS0_SRCBLEND_ALPHA_SHIFT = 16,
    GFXS0_DSTBLEND_ALPHA_MASK = 0x00F00000,
    GFXS0_DSTBLEND_ALPHA_SHIFT = 20,
    GFXS0_BLENDOP_ALPHA_MASK = 0x07000000, // 0: as the colours
    GFXS0_BLENDOP_ALPHA_SHIFT = 24,
    GFXS0_BLEND_ALPHA_MASK = 0x07FF0000,
    GFXS0_COLORWRITE_RGB = 0x08000000,
    GFXS0_COLORWRITE_ALPHA = 0x10000000,
    GFXS0_COLORWRITE_MASK = 0x18000000,
    GFXS0_POLYMODE_LINE = 0x80000000,
};

enum GfxStateBits1 : uint32_t
{
    GFXS1_DEPTHWRITE = 0x00000001,
    GFXS1_DEPTHTEST_DISABLE = 0x00000002,
    GFXS1_DEPTHTEST_SHIFT = 2, // always, less, equal, less or equal
    GFXS1_DEPTHTEST_MASK = 0x0000000C,
    GFXS1_POLYGON_OFFSET_SHIFT = 4,
    GFXS1_POLYGON_OFFSET_MASK = 0x00000030, // 3: shadow map
    GFXS1_POLYGON_OFFSET_SHADOWMAP = 0x00000030,
    GFXS1_STENCIL_FRONT_ENABLE = 0x00000040,
    GFXS1_STENCIL_BACK_ENABLE = 0x00000080,
    GFXS1_STENCIL_FRONT_PASS_SHIFT = 8,
    GFXS1_STENCIL_FRONT_FAIL_SHIFT = 11,
    GFXS1_STENCIL_FRONT_ZFAIL_SHIFT = 14,
    GFXS1_STENCIL_FRONT_FUNC_SHIFT = 17,
    GFXS1_STENCIL_FRONT_OPS_MASK = 0x0001FF00,
    GFXS1_STENCIL_FRONT_FUNC_MASK = 0x000E0000,
    GFXS1_STENCIL_FRONT_MASK = 0x000FFF00,
    GFXS1_STENCIL_BACK_PASS_SHIFT = 20,
    GFXS1_STENCIL_BACK_FAIL_SHIFT = 23,
    GFXS1_STENCIL_BACK_ZFAIL_SHIFT = 26,
    GFXS1_STENCIL_BACK_FUNC_SHIFT = 29,
    GFXS1_STENCIL_BACK_OPS_MASK = 0x1FF00000,
    GFXS1_STENCIL_BACK_FUNC_MASK = 0xE0000000,
};

void R_InitCmdBufSourceState(GfxCmdBufSourceState *source, const GfxCmdBufInput *input, int32_t cameraView);
void R_InitCmdBufState(GfxCmdBufState *state);
void R_BeginCmdBufInput(); // 0x103AE7F0: both states for a new device
void R_BeginFrameState(const GfxBackEndData *data);
void RB_InitCodeImages();
void RB_InitImages();

// Constants
void R_SetCodeConstant(GfxCmdBufSourceState *source, int32_t constant, float x, float y, float z, float w);
void R_SetCodeConstantFromVec4(GfxCmdBufSourceState *source, int32_t constant, const float *value);
// Only marks the constant as changed when it is.
void R_UpdateCodeConstant(GfxCmdBufSourceState *source, int32_t constant, float x, float y, float z, float w);
void R_SetCodeImageTexture(GfxCmdBufSourceState *source, MaterialTextureSource codeTexture, const GfxImage *image);
const float *R_GetCodeMatrix(GfxCmdBufSourceState *source, uint32_t sourceIndex, uint32_t firstRow);

// Views
void R_Set2D(GfxCmdBufSourceState *source);
void R_Set3D(GfxCmdBufSourceState *source);
void R_SetIdentity(GfxCmdBufSourceState *source, const GfxViewParms *identityViewParms);
void R_SetObjectPlacement(GfxCmdBufSourceState *source, const GfxScaledPlacement *placement);
void R_SetGameTime(GfxCmdBufSourceState *source, float gameTime);
void R_SetViewParmsForScene(GfxCmdBufSourceState *source, const GfxSceneDef *sceneDef, const GfxViewParms *viewParms);
void R_SetViewportValues(GfxCmdBufSourceState *source, int32_t x, int32_t y, int32_t width, int32_t height);
GfxViewport R_GetViewport(const GfxCmdBufSourceState *source);
void R_UpdateViewport(GfxCmdBufSourceState *source, const GfxViewport *viewport);
void R_SetViewport(GfxCmdBufState *state, const GfxViewport *viewport);
void R_HW_SetViewport(IDirect3DDevice9 *device, const GfxViewport *viewport, float nearValue, float farValue);
void R_ChangeDepthRange(GfxCmdBufState *state, GfxDepthRangeType type);

// Targets
void R_SetRenderTargetSize(GfxCmdBufSourceState *source, GfxRenderTargetId target);
void R_SetRenderTarget(GfxCmdBufState *state, GfxRenderTargetId target);
void R_ClearScreen(IDirect3DDevice9 *device, uint32_t whichToClear, const float *color, float depth, uint8_t stencil);
void R_CopyRenderTargetToImage(GfxCmdBufState *state, const GfxImage *image); // 0x103B3410

// Samplers, state bits and shaders
void R_SetSampler(uint32_t samplerIndex, GfxCmdBufState *state, uint8_t samplerState, const GfxImage *image);
void R_UnbindImage(GfxCmdBufState *state, const GfxImage *image);
void R_UnbindAllImages(GfxCmdBufState *state);
void R_ClearAllStreamSources(GfxCmdBufPrimState *prim);
void R_DisableSamplers(); // 0x103AE740
void R_SetState(GfxCmdBufState *state, uint32_t stateBits0);
void R_SetState1(GfxCmdBufState *state, uint32_t stateBits1);
void R_HW_SetAlphaAntiAliasingState(IDirect3DDevice9 *device, uint32_t stateBits0);
void R_SetPixelShader(GfxCmdBufState *state, const MaterialPixelShader *pixelShader);
void R_SetVertexShader(GfxCmdBufState *state, const MaterialVertexShader *vertexShader);

// Passes. The order for one is: R_SetupPass, R_SetupPassCriticalPixelShaderArgs, the streams,
// R_SetupPassPerObjectArgs, R_SetupPassPerPrimArgs, the draw calls.
void R_SetupPass(uint32_t passIndex, GfxCmdBufState *state, bool forceBlend);
void R_SetupPassCriticalPixelShaderArgs(GfxCmdBufState *state);
void R_SetupPassPerObjectArgs(GfxCmdBufState *state);
void R_SetupPassPerPrimArgs(GfxCmdBufState *state);

// Drawing
void R_SetIndices(GfxCmdBufPrimState *prim, IDirect3DIndexBuffer9 *indexBuffer);
void R_SetStreams(GfxCmdBufPrimState *prim, uint32_t stream, IDirect3DVertexBuffer9 *vb, uint32_t offset, uint32_t stride);
void R_DrawIndexedPrimitive(GfxCmdBufPrimState *prim, const GfxDrawPrimArgs *args);

// Math
void MatrixIdentity44(GfxMatrix *out);
void MatrixMultiply44(const GfxMatrix &in1, const GfxMatrix &in2, GfxMatrix *out);
void MatrixTranspose44(const GfxMatrix &in, GfxMatrix *out);
void MatrixInverse44(const GfxMatrix &in, GfxMatrix *out);
void MatrixForPlacement(const GfxScaledPlacement &placement, GfxMatrix *out);

} // namespace qos
