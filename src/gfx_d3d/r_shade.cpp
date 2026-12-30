// Setting up a pass: state bits, vertex declaration, shaders and their arguments.
//
// The arguments of a pass come in three groups (per draw call, per object, stable), each sorted by type.
// A register that already has the right value is not written again: the state remembers for each register
// which argument was written, and the version of the constant it had.

#include "r_state.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace qos
{

static constexpr GfxShaderConstantState CONST_STATE_UNKNOWN = { 0xFFFFFFFF, 0xFFFFFFFF };

// jb_mp_s: 0x1010F4A0
void R_SetPixelShader(GfxCmdBufState *state, const MaterialPixelShader *pixelShader)
{
    if (state->pixelShader == pixelShader)
        return;
    state->prim.device->SetPixelShader(pixelShader ? (IDirect3DPixelShader9 *)pixelShader->prog.ps : nullptr);
    state->pixelShader = pixelShader;
}

// jb_mp_s: 0x1010F4C0
void R_SetVertexShader(GfxCmdBufState *state, const MaterialVertexShader *vertexShader)
{
    if (state->vertexShader == vertexShader)
        return;
    state->prim.device->SetVertexShader(vertexShader ? (IDirect3DVertexShader9 *)vertexShader->prog.vs : nullptr);
    state->vertexShader = vertexShader;
}

// jb_mp_s: 0x1010F570
static void R_SetVertexDeclaration(GfxCmdBufPrimState *prim, const MaterialVertexDeclaration *vertexDecl)
{
    IDirect3DVertexDeclaration9 *decl = vertexDecl ? (IDirect3DVertexDeclaration9 *)vertexDecl->decl[prim->vertDeclType] : nullptr;
    if (prim->vertexDecl == decl)
        return;
    prim->device->SetVertexDeclaration(decl);
    prim->vertexDecl = decl;
}

static uint32_t PackArgument(const MaterialShaderArgument &arg)
{
    const MaterialArgumentCodeConst &codeConst = arg.u.codeConst;
    return codeConst.index | codeConst.firstRow << 16 | (uint32_t)codeConst.rowCount << 24;
}

static uint32_t GetCodeConstVersion(const GfxCmdBufSourceState *source, uint32_t constant)
{
    if (constant < CONST_SRC_FIRST_CODE_MATRIX)
        return source->constVersions[constant];
    return source->matrixVersions[(constant - CONST_SRC_FIRST_CODE_MATRIX) >> 2];
}

// True when the registers have the value. Otherwise notes that they are about to get it.
// jb_mp_s: 0x10380FD0, 0x10380F40 (vertex), 0x10380EA0 (pixel)
static bool R_IsShaderConstantUpToDate(GfxShaderConstantState *constState, const GfxCmdBufSourceState *source,
    const MaterialShaderArgument &arg)
{
    const uint32_t packed = PackArgument(arg);
    const uint32_t constant = arg.u.codeConst.index;
    const uint32_t version = GetCodeConstVersion(source, constant);
    GfxShaderConstantState *first = &constState[arg.dest];
    if (first->arg == packed && first->version == version)
        return true;
    *first = { packed, version };
    if (constant >= CONST_SRC_FIRST_CODE_MATRIX)
        for (uint32_t row = 1; row < arg.u.codeConst.rowCount; ++row)
            first[row] = CONST_STATE_UNKNOWN;
    return false;
}

static const float *R_GetCodeConstant(GfxCmdBufSourceState *source, const MaterialArgumentCodeConst &codeConst)
{
    if (codeConst.index < CONST_SRC_FIRST_CODE_MATRIX)
        return source->input.consts[codeConst.index];
    return R_GetCodeMatrix(source, codeConst.index, codeConst.firstRow);
}

// jb_mp_s: 0x10381240
static void R_SetVertexShaderConstantFromCode(GfxCmdBufState *state, const MaterialShaderArgument &arg)
{
    if (R_IsShaderConstantUpToDate(state->vertexShaderConstState, state->source, arg))
        return;
    state->prim.device->SetVertexShaderConstantF(arg.dest, R_GetCodeConstant(state->source, arg.u.codeConst), arg.u.codeConst.rowCount);
}

// jb_mp_s: 0x10381030
static void R_SetPixelShaderConstantFromCode(GfxCmdBufState *state, const MaterialShaderArgument &arg)
{
    if (R_IsShaderConstantUpToDate(state->pixelShaderConstState, state->source, arg))
        return;
    state->prim.device->SetPixelShaderConstantF(arg.dest, R_GetCodeConstant(state->source, arg.u.codeConst), arg.u.codeConst.rowCount);
}

// SUQOS: DEVIATION - for the two searches below: the DLL does not check that the entry exists.
static const float *GetMaterialConstant(const Material *material, uint32_t nameHash)
{
    for (int32_t i = 0; i < material->constantCount; ++i)
        if (material->constantTable[i].nameHash == nameHash)
            return material->constantTable[i].literal;
    R_Error(GFX_ERR_DROP, "Material '%s' has no constant for the hash 0x%08x\n", material->name, nameHash);
}

static const MaterialTextureDef *GetMaterialTexture(const Material *material, uint32_t nameHash)
{
    for (int32_t i = 0; i < material->textureCount; ++i)
        if (material->textureTable[i].nameHash == nameHash)
            return &material->textureTable[i];
    R_Error(GFX_ERR_DROP, "Material '%s' has no texture for the hash 0x%08x\n", material->name, nameHash);
}

static bool HasAnyImageOverride()
{
    return rdv.r_colorMap.current.integer != 1 || rdv.r_normalMap.current.integer != 1 || rdv.r_specularMap.current.integer != 1;
}

static const GfxImage *GetReplacementImage(int32_t mode, const GfxImage *image)
{
    switch (mode)
    {
    case 0: return rgp.blackImage;
    case 1: return image;
    case 2: return rgp.whiteImage;
    default: return rgp.grayImage;
    }
}

// The dvars that replace all colour, normal or specular maps. jb_mp_s: 0x10380DE0
static const GfxImage *R_OverrideImage(const GfxImage *image, const MaterialTextureDef *texture)
{
    if (image->mapType != MAPTYPE_2D)
        return image;
    switch (texture->semantic)
    {
    case TS_NORMAL_MAP: return rdv.r_normalMap.current.integer ? image : rgp.identityNormalMapImage;
    case TS_SPECULAR_MAP: return GetReplacementImage(rdv.r_specularMap.current.integer, image);
    default: break;
    }
    if (texture->semantic == TS_COLOR_MAP || (texture->semantic >= 12 && texture->semantic <= 27))
        return GetReplacementImage(rdv.r_colorMap.current.integer, image);
    return image;
}

// jb_mp_s: 0x1036FA50, 0x10420C20, 0x1036F9A0, 0x1036FB40, 0x1036FD80, 0x1036FE40, 0x1036FED0
static void Water_FFT1D(complex_s *data, int32_t n)
{
    for (int32_t i = 1, j = 0; i < n; ++i)
    {
        int32_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(data[i], data[j]);
    }
    constexpr float TwoPi = 6.283185307179586f;
    for (int32_t len = 2; len <= n; len <<= 1)
    {
        const float angle = -TwoPi / (float)len;
        const float wLenRe = cosf(angle);
        const float wLenIm = sinf(angle);
        for (int32_t i = 0; i < n; i += len)
        {
            float wRe = 1.0f, wIm = 0.0f;
            for (int32_t j = 0; j < len / 2; ++j)
            {
                const complex_s u = data[i + j];
                const complex_s vRaw = data[i + j + len / 2];
                const complex_s v = { vRaw.real * wRe - vRaw.imag * wIm, vRaw.real * wIm + vRaw.imag * wRe };
                data[i + j] = { u.real + v.real, u.imag + v.imag };
                data[i + j + len / 2] = { u.real - v.real, u.imag - v.imag };
                const float nextRe = wRe * wLenRe - wIm * wLenIm;
                wIm = wRe * wLenIm + wIm * wLenRe;
                wRe = nextRe;
            }
        }
    }
}

static void R_UploadWaterTexture(water_t *water, float floatTime)
{
    if (!water || water->floatTime == floatTime)
        return;
    water->floatTime = floatTime;
    if (!rdv.r_drawWater.current.enabled || !water->image || !water->H0 || !water->wTerm || water->M <= 0 || water->N <= 0)
        return;
    const int32_t count = water->M * water->N;
    std::vector<complex_s> fft(count);
    for (int32_t i = 0; i < count; ++i)
    {
        if (water->wTerm[i] != 0.0f)
        {
            const float angle = water->wTerm[i] * floatTime;
            fft[i].real = water->H0[i].real * cosf(angle);
            fft[i].imag = water->H0[i].imag * sinf(angle);
        }
    }
    for (int32_t y = 0; y < water->N; ++y)
        Water_FFT1D(&fft[y * water->M], water->M);
    std::vector<complex_s> col(water->N);
    for (int32_t x = 0; x < water->M; ++x)
    {
        for (int32_t y = 0; y < water->N; ++y)
            col[y] = fft[y * water->M + x];
        Water_FFT1D(col.data(), water->N);
        for (int32_t y = 0; y < water->N; ++y)
            fft[y * water->M + x] = col[y];
    }
    std::vector<uint8_t> pixels(count);
    const float invScale = 1.0f / (float)count;
    for (int32_t i = 0; i < count; ++i)
    {
        const float mag = std::min(sqrtf(fft[i].real * fft[i].real + fft[i].imag * fft[i].imag) * invScale, 1.0f);
        pixels[i] = (uint8_t)(mag * 255.999f);
    }
    Image_UploadData(water->image, D3DFMT_L8, (D3DCUBEMAP_FACES)0, 0, pixels.data());
    int32_t w = water->M, h = water->N;
    uint32_t mip = 1;
    std::vector<uint8_t> nextPixels;
    while (w > 1 || h > 1)
    {
        const int32_t nw = std::max(w >> 1, 1);
        const int32_t nh = std::max(h >> 1, 1);
        nextPixels.resize((size_t)nw * nh);
        if (w > 1 && h > 1)
        {
            for (int32_t y = 0; y < nh; ++y)
                for (int32_t x = 0; x < nw; ++x)
                    nextPixels[(size_t)y * nw + x] = (uint8_t)((pixels[(size_t)(y * 2) * w + x * 2]
                        + pixels[(size_t)(y * 2) * w + x * 2 + 1]
                        + pixels[(size_t)(y * 2 + 1) * w + x * 2]
                        + pixels[(size_t)(y * 2 + 1) * w + x * 2 + 1]) >> 2);
        }
        else
        {
            for (int32_t i = 0; i < nw * nh; ++i)
                nextPixels[i] = (uint8_t)((pixels[(size_t)i * 2] + pixels[(size_t)i * 2 + 1]) >> 1);
        }
        pixels.swap(nextPixels);
        w = nw;
        h = nh;
        Image_UploadData(water->image, D3DFMT_L8, (D3DCUBEMAP_FACES)0, mip++, pixels.data());
    }
}

// jb_mp_s: 0x10381720
static void R_SetPixelSamplerFromMaterial(const MaterialShaderArgument &arg, GfxCmdBufState *state)
{
    const MaterialTextureDef *texture = GetMaterialTexture(state->material, arg.u.nameHash);
    const GfxImage *image = nullptr;
    if (texture->semantic == TS_WATER_MAP)
    {
        water_t *water = texture->u.water->map;
        R_UploadWaterTexture(water, state->source->sceneDef.floatTime);
        image = water->image;
    }
    else
    {
        image = texture->u.image;
    }
    if (HasAnyImageOverride())
        image = R_OverrideImage(image, texture);
    R_SetSampler(arg.dest, state, texture->samplerState, image);
}

static void R_SetPixelSamplerFromCode(const MaterialShaderArgument &arg, GfxCmdBufState *state, uint32_t whiteFallback)
{
    const GfxCodeImage &codeImage = state->source->input.codeImages[arg.u.codeSampler];
    const GfxImage *image = codeImage.image;
    if (!image)
    {
        if (arg.u.codeSampler != whiteFallback)
            R_Error(GFX_ERR_DROP, "Tried to use '%s' when it isn't valid\n", codeImage.name ? codeImage.name : "");
        image = rgp.whiteImage;
    }
    R_SetSampler(arg.dest, state, codeImage.samplerState, image);
}

// jb_mp_s: 0x10381450
void R_SetupPassPerPrimArgs(GfxCmdBufState *state)
{
    const MaterialPass *pass = state->pass;
    for (int32_t i = 0; i < pass->perPrimArgCount; ++i)
    {
        const MaterialShaderArgument &arg = pass->args[i];
        if (arg.type == MTL_ARG_CODE_VERTEX_CONST)
            R_SetVertexShaderConstantFromCode(state, arg);
        else if (arg.type == MTL_ARG_CODE_PIXEL_CONST)
            R_SetPixelShaderConstantFromCode(state, arg);
    }
}

// jb_mp_s: 0x103812A0
void R_SetupPassPerObjectArgs(GfxCmdBufState *state)
{
    const MaterialPass *pass = state->pass;
    const MaterialShaderArgument *args = pass->args + pass->perPrimArgCount;
    for (int32_t i = 0; i < pass->perObjArgCount; ++i)
    {
        const MaterialShaderArgument &arg = args[i];
        switch (arg.type)
        {
        case MTL_ARG_CODE_VERTEX_CONST: R_SetVertexShaderConstantFromCode(state, arg); break;
        case MTL_ARG_CODE_PIXEL_SAMPLER: R_SetPixelSamplerFromCode(arg, state, TEXTURE_SRC_CODE_LIGHTMAP_SECONDARY); break;
        case MTL_ARG_CODE_PIXEL_CONST: R_SetPixelShaderConstantFromCode(state, arg); break;
        default: break;
        }
    }
}

// The current frame of an animated texture becomes the material's colour map.
static void R_UpdateMaterialAnimation(const GfxCmdBufSourceState *source, const Material *material)
{
    if (!material->animFrameCount)
        return;
    MaterialTextureDef *textures = material->textureTable;
    const int32_t frame = (int32_t)(source->sceneDef.floatTime * material->animFps) % material->animFrameCount;
    textures[material->colorMapIndex].u = textures[frame].u;
}

// The stable arguments of the vertex shader and the textures. jb_mp_s: 0x103817B0
static void R_SetPassShaderStableArguments(GfxCmdBufState *state)
{
    const MaterialPass *pass = state->pass;
    const MaterialShaderArgument *args = pass->args + pass->perPrimArgCount + pass->perObjArgCount;
    IDirect3DDevice9 *device = state->prim.device;
    R_UpdateMaterialAnimation(state->source, state->material);
    for (int32_t i = 0; i < pass->stableArgCount; ++i)
    {
        const MaterialShaderArgument &arg = args[i];
        switch (arg.type)
        {
        case MTL_ARG_MATERIAL_VERTEX_CONST:
            state->vertexShaderConstState[arg.dest] = CONST_STATE_UNKNOWN;
            device->SetVertexShaderConstantF(arg.dest, GetMaterialConstant(state->material, arg.u.nameHash), 1);
            break;
        case MTL_ARG_LITERAL_VERTEX_CONST:
            state->vertexShaderConstState[arg.dest] = CONST_STATE_UNKNOWN;
            device->SetVertexShaderConstantF(arg.dest, arg.u.literalConst, 1);
            break;
        case MTL_ARG_MATERIAL_PIXEL_SAMPLER: R_SetPixelSamplerFromMaterial(arg, state); break;
        case MTL_ARG_CODE_VERTEX_CONST: R_SetVertexShaderConstantFromCode(state, arg); break;
        case MTL_ARG_CODE_PIXEL_SAMPLER: R_SetPixelSamplerFromCode(arg, state, TEXTURE_SRC_CODE_FLOATZ); break;
        default: break; // set by R_SetupPassCriticalPixelShaderArgs
        }
    }
}

// The stable arguments of the pixel shader. jb_mp_s: 0x10381510, 0x103810D0
void R_SetupPassCriticalPixelShaderArgs(GfxCmdBufState *state)
{
    const MaterialPass *pass = state->pass;
    const MaterialShaderArgument *args = pass->args + pass->perPrimArgCount + pass->perObjArgCount;
    IDirect3DDevice9 *device = state->prim.device;
    for (int32_t i = 0; i < pass->stableArgCount; ++i)
    {
        const MaterialShaderArgument &arg = args[i];
        switch (arg.type)
        {
        case MTL_ARG_CODE_PIXEL_CONST: R_SetPixelShaderConstantFromCode(state, arg); break;
        case MTL_ARG_MATERIAL_PIXEL_CONST:
            state->pixelShaderConstState[arg.dest] = CONST_STATE_UNKNOWN;
            device->SetPixelShaderConstantF(arg.dest, GetMaterialConstant(state->material, arg.u.nameHash), 1);
            break;
        case MTL_ARG_LITERAL_PIXEL_CONST:
            state->pixelShaderConstState[arg.dest] = CONST_STATE_UNKNOWN;
            device->SetPixelShaderConstantF(arg.dest, arg.u.literalConst, 1);
            break;
        default: break;
        }
    }
}

// jb_mp_s: 0x103819D0
void R_SetupPass(uint32_t passIndex, GfxCmdBufState *state, bool forceBlend)
{
    const MaterialPass *pass = &state->technique->passArray[passIndex];
    const Material *material = state->material;
    state->passIndex = (uint16_t)passIndex;
    state->pass = pass;

    const GfxStateBits &stateBits = material->stateBitsTable[material->stateBitsEntry[state->techType] + passIndex];
    uint32_t stateBits0 = stateBits.loadBits[0];
    // Fading surfaces are blended by their alpha.
    if (forceBlend && !(stateBits0 & GFXS0_BLENDOP_RGB_MASK))
        stateBits0 = (stateBits0 & 0xF800F800) | 0x01280165;
    R_SetState(state, stateBits0);
    R_SetState1(state, stateBits.loadBits[1]);

    R_SetVertexDeclaration(&state->prim, pass->vertexDecl);
    if (!pass->vertexDecl || !pass->vertexDecl->decl[state->prim.vertDeclType])
        R_Error(GFX_ERR_FATAL, "Vertex type %i doesn't have the information used by shader %s in material %s\n",
            state->prim.vertDeclType, pass->vertexShader->name, material->name);
    R_SetPixelShader(state, pass->pixelShader);
    R_SetVertexShader(state, pass->vertexShader);
    R_SetPassShaderStableArguments(state);
}

// ---- drawing ----

// jb_mp_s: 0x1010F710
void R_SetIndices(GfxCmdBufPrimState *prim, IDirect3DIndexBuffer9 *indexBuffer)
{
    if (prim->indexBuffer == indexBuffer)
        return;
    prim->indexBuffer = indexBuffer;
    prim->device->SetIndices(indexBuffer);
}

// jb_mp_s: 0x10384DB0
static void R_SetStreamSource(GfxCmdBufPrimState *prim, uint32_t stream, IDirect3DVertexBuffer9 *vb, uint32_t offset, uint32_t stride)
{
    prim->streams[stream] = { stride, vb, offset };
    prim->device->SetStreamSource(stream, vb, offset, stride);
}

void R_SetStreams(GfxCmdBufPrimState *prim, uint32_t stream, IDirect3DVertexBuffer9 *vb, uint32_t offset, uint32_t stride)
{
    const auto &current = prim->streams[stream];
    if (current.vb != vb || current.offset != offset || current.stride != stride)
        R_SetStreamSource(prim, stream, vb, offset, stride);
}

// jb_mp_s: 0x10111F50
void R_ClearAllStreamSources(GfxCmdBufPrimState *prim)
{
    for (uint32_t stream = 0; stream < 3; ++stream)
        R_SetStreams(prim, stream, nullptr, 0, 0);
}

// jb_mp_s: 0x10384BE0
void R_DrawIndexedPrimitive(GfxCmdBufPrimState *prim, const GfxDrawPrimArgs *args)
{
    prim->device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, args->vertexCount, args->baseIndex, args->triCount);
}

} // namespace qos
