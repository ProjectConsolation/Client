#pragma once

// The tessellator: collects triangles of one material and draws them when the material changes or the
// buffer is full.

#include "r_state.h"

#include <cstdint>

namespace qos
{

constexpr int32_t MAX_TESS_VERTS = 5450;
constexpr int32_t MAX_TESS_INDICES = 0x100000;
constexpr int32_t DYNAMIC_VERTEX_BUFFER_SIZE = 0x140000;  // bytes
constexpr int32_t DYNAMIC_INDEX_BUFFER_COUNT = 0x300000;  // indices

struct materialCommands_t // 0x10E29C00
{
    GfxVertex verts[MAX_TESS_VERTS];
    uint16_t indices[MAX_TESS_INDICES];
    int32_t indexCount;
    int32_t vertexCount;
};
extern materialCommands_t tess;

struct GfxDynamicVertexBuffer
{
    int32_t used;
    int32_t total;
    IDirect3DVertexBuffer9 *buffer;
};

struct GfxDynamicIndexBuffer
{
    int32_t used;
    int32_t total;
    IDirect3DIndexBuffer9 *buffer;
};

struct GfxBuffers // 0x11057288
{
    GfxDynamicVertexBuffer dynamicVertexBuffer;
    GfxDynamicIndexBuffer dynamicIndexBuffer;
};
extern GfxBuffers gfxBuf;

IDirect3DVertexBuffer9 *R_AllocDynamicVertexBuffer(int32_t sizeInBytes);
IDirect3DIndexBuffer9 *R_AllocDynamicIndexBuffer(int32_t sizeInBytes);
void R_CreateDynamicBuffers();
void R_DestroyDynamicBuffers();

// Draws what was collected before if material or technique differ.
void RB_SetTessTechnique(const Material *material, int32_t techType);
void RB_EndTessSurface();
void RB_EndSurfaceIfNeeded();
void RB_CheckTessOverflow(int32_t vertexCount, int32_t indexCount);

struct GfxQuadCorner
{
    float x, y;
    float s, t;
};
// Two triangles: 3 0 2 and 2 0 1.
void RB_AddQuad2D(const GfxQuadCorner corners[4], uint32_t color);
void RB_SetTessVertex(GfxVertex *vertex, float x, float y, float z, float w, uint32_t color, float s, float t);

} // namespace qos
