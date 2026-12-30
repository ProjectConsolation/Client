#include "rb_tess.h"

#include <cstdio>
#include <cstring>
#include <mutex>

namespace qos
{

materialCommands_t tess;
GfxBuffers gfxBuf;

// ---- dynamic buffers ----

// jb_mp_s: 0x103AD390
IDirect3DVertexBuffer9 *R_AllocDynamicVertexBuffer(int32_t sizeInBytes)
{
    std::lock_guard lock(g_dxDeviceLock);
    IDirect3DVertexBuffer9 *buffer = nullptr;
    const HRESULT hr = dx.device->CreateVertexBuffer(sizeInBytes, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &buffer, nullptr);
    if (FAILED(hr))
    {
        char text[256];
        snprintf(text, sizeof(text), "DirectX didn't create a %i-byte dynamic vertex buffer: %s\n", sizeInBytes, R_ErrorDescription(hr));
        R_FatalInitError(text);
    }
    return buffer;
}

// jb_mp_s: 0x103AD200
IDirect3DIndexBuffer9 *R_AllocDynamicIndexBuffer(int32_t sizeInBytes)
{
    std::lock_guard lock(g_dxDeviceLock);
    IDirect3DIndexBuffer9 *buffer = nullptr;
    const HRESULT hr = dx.device->CreateIndexBuffer(sizeInBytes, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &buffer, nullptr);
    if (FAILED(hr))
    {
        char text[256];
        snprintf(text, sizeof(text), "Couldn't create a %i-byte dynamic index buffer: %s", sizeInBytes, R_ErrorDescription(hr));
        R_FatalInitError(text);
    }
    return buffer;
}

// jb_mp_s: 0x103AD6B0
void R_CreateDynamicBuffers()
{
    gfxBuf.dynamicVertexBuffer = { 0, DYNAMIC_VERTEX_BUFFER_SIZE, R_AllocDynamicVertexBuffer(DYNAMIC_VERTEX_BUFFER_SIZE) };
    gfxBuf.dynamicIndexBuffer = { 0, DYNAMIC_INDEX_BUFFER_COUNT, R_AllocDynamicIndexBuffer(DYNAMIC_INDEX_BUFFER_COUNT * (int32_t)sizeof(uint16_t)) };
    // The DLL also makes two buffers of 10240000 bytes for skinned vertices here: RB_InitSceneBuffers.
}

// jb_mp_s: 0x103AD0A0
void R_DestroyDynamicBuffers()
{
    R_ReleaseCom(gfxBuf.dynamicIndexBuffer.buffer);
    R_ReleaseCom(gfxBuf.dynamicVertexBuffer.buffer);
}

// Returns the first index. jb_mp_s: 0x10381640
static int32_t R_SetIndexData(GfxCmdBufPrimState *prim, const uint16_t *indices, int32_t triCount)
{
    GfxDynamicIndexBuffer &ib = gfxBuf.dynamicIndexBuffer;
    const int32_t indexCount = 3 * triCount;
    if (ib.used + indexCount > ib.total)
        ib.used = 0;
    const int32_t baseIndex = ib.used;
    void *data;
    const HRESULT hr = ib.buffer->Lock(sizeof(uint16_t) * baseIndex, sizeof(uint16_t) * indexCount, &data, ib.used ? D3DLOCK_NOOVERWRITE : D3DLOCK_DISCARD);
    if (FAILED(hr))
        R_FatalLockError(hr);
    memcpy(data, indices, sizeof(uint16_t) * indexCount);
    ib.buffer->Unlock();
    R_SetIndices(prim, ib.buffer);
    ib.used += indexCount;
    return baseIndex;
}

// Returns the offset of the data. jb_mp_s: 0x103815D0
static int32_t R_SetVertexData(const void *data, int32_t vertexCount, int32_t stride)
{
    GfxDynamicVertexBuffer &vb = gfxBuf.dynamicVertexBuffer;
    const int32_t size = vertexCount * stride;
    if (vb.used + size > vb.total)
        vb.used = 0;
    void *dest;
    const HRESULT hr = vb.buffer->Lock(vb.used, size, &dest, vb.used ? D3DLOCK_NOOVERWRITE : D3DLOCK_DISCARD);
    if (FAILED(hr))
        R_FatalLockError(hr);
    memcpy(dest, data, size);
    vb.buffer->Unlock();
    const int32_t offset = vb.used;
    vb.used += size;
    return offset;
}

// ---- tessellator ----

// jb_mp_s: 0x103BA350
static void R_DrawTessTechnique(GfxCmdBufState *state, const GfxDrawPrimArgs *args)
{
    const int32_t offset = R_SetVertexData(tess.verts, tess.vertexCount, sizeof(GfxVertex));
    for (uint32_t passIndex = 0; passIndex < state->technique->passCount; ++passIndex)
    {
        R_SetupPass(passIndex, state, false);
        R_SetupPassCriticalPixelShaderArgs(state);
        R_SetStreams(&state->prim, 0, gfxBuf.dynamicVertexBuffer.buffer, offset, sizeof(GfxVertex));
        R_SetStreams(&state->prim, 1, nullptr, 0, 0);
        R_SetStreams(&state->prim, 2, nullptr, 0, 0);
        R_SetupPassPerObjectArgs(state);
        R_SetupPassPerPrimArgs(state);
        R_DrawIndexedPrimitive(&state->prim, args);
    }
}

// jb_mp_s: 0x103BA4A0
void RB_EndTessSurface()
{
    if (gfxCmdBufSourceState.viewportIsDirty)
    {
        const GfxViewport viewport = R_GetViewport(&gfxCmdBufSourceState);
        R_SetViewport(&gfxCmdBufState, &viewport);
        R_UpdateViewport(&gfxCmdBufSourceState, &viewport);
    }
    if (tess.indexCount)
    {
        GfxDrawPrimArgs args;
        args.vertexCount = tess.vertexCount;
        args.triCount = tess.indexCount / 3;
        args.baseIndex = R_SetIndexData(&gfxCmdBufState.prim, tess.indices, args.triCount);
        R_DrawTessTechnique(&gfxCmdBufState, &args);
    }
    tess.indexCount = 0;
    tess.vertexCount = 0;
}

void RB_EndSurfaceIfNeeded()
{
    if (tess.indexCount)
        RB_EndTessSurface();
}

// jb_mp_s: 0x103BA590
void RB_SetTessTechnique(const Material *material, int32_t techType)
{
    // SUQOS: DEVIATION - the technique is looked up again even for the same material, because the DLL's
    // 3D code would have cleared it.
    if (gfxCmdBufState.material == material && gfxCmdBufState.techType == techType && gfxCmdBufState.technique)
        return;
    RB_EndSurfaceIfNeeded();
    gfxCmdBufState.material = material;
    gfxCmdBufState.techType = techType;
    gfxCmdBufState.prim.vertDeclType = VERTDECL_GENERIC;
    gfxCmdBufState.technique = Material_GetTechnique(material, techType);
    if (!gfxCmdBufState.technique)
        R_Error(GFX_ERR_DROP, "Material '%s' has no technique %i\n", material->name, techType);
}

// jb_mp_s: 0x1010F740
void RB_CheckTessOverflow(int32_t vertexCount, int32_t indexCount)
{
    if (tess.vertexCount + vertexCount > MAX_TESS_VERTS || tess.indexCount + indexCount > MAX_TESS_INDICES)
        RB_EndTessSurface();
}

void RB_SetTessVertex(GfxVertex *vertex, float x, float y, float z, float w, uint32_t color, float s, float t)
{
    *vertex = { { x, y, z, w }, color, { s, t }, PACKED_NORMAL_Z };
}

void RB_AddQuad2D(const GfxQuadCorner corners[4], uint32_t color)
{
    RB_CheckTessOverflow(4, 6);
    const uint16_t first = (uint16_t)tess.vertexCount;
    uint16_t *indices = &tess.indices[tess.indexCount];
    indices[0] = first + 3;
    indices[1] = first;
    indices[2] = first + 2;
    indices[3] = first + 2;
    indices[4] = first;
    indices[5] = first + 1;
    for (int32_t i = 0; i < 4; ++i)
        RB_SetTessVertex(&tess.verts[tess.vertexCount + i], corners[i].x, corners[i].y, 0.0f, 1.0f, color, corners[i].s, corners[i].t);
    tess.vertexCount += 4;
    tess.indexCount += 6;
}

} // namespace qos
