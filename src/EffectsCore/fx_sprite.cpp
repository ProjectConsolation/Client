// EffectsCore/fx_sprite.cpp of the original

#include "fx_sprite.h"

#include "fx_draw.h"
#include "fx_math.h"
#include "fx_system.h"

#include <cstring>

namespace qos
{

static struct
{
    int32_t count;
    FxSprite sprites[FX_SPRITE_LIMIT];
} g_spriteInfo; // jb_mp_s: 0x115D6480

// jb_mp_s: 0x102527C0
void FX_Sprite_Begin()
{
    g_spriteInfo.count = 0;
}

// jb_mp_s: 0x10252780
void FX_Sprite_Add(const FxSprite &sprite)
{
    if (g_spriteInfo.count != FX_SPRITE_LIMIT)
        g_spriteInfo.sprites[g_spriteInfo.count++] = sprite;
}

// jb_mp_s: 0x10252A20. side points to the left and up to the top of the picture, both as long as its radius.
static void FX_Sprite_GenerateQuad(Material *material, const float *origin, const float *side, const float *up,
    const float *viewDir, const uint8_t *color)
{
    uint16_t baseVertex = 0;
    GfxPackedVertex *const verts = fx_renderer.reserveCodeMeshVerts(4, &baseVertex);
    uint16_t *const indices = verts ? fx_renderer.reserveCodeMeshIndices(6) : nullptr;
    if (!indices)
        return;
    static constexpr uint16_t QUAD[6] = { 0, 1, 3, 3, 1, 2 };
    for (int32_t i = 0; i < 6; ++i)
        indices[i] = (uint16_t)(baseVertex + QUAD[i]);
    fx_renderer.addCodeMeshDrawSurf(material, indices, 6, 0, 0, "");

    static constexpr float SIDE[4] = { 1.0f, -1.0f, -1.0f, 1.0f };
    static constexpr float UP[4] = { 1.0f, 1.0f, -1.0f, -1.0f };
    for (int32_t i = 0; i < 4; ++i)
    {
        GfxPackedVertex *const vert = &verts[i];
        for (int32_t j = 0; j < 3; ++j)
        {
            vert->xyz[j] = side[j] * SIDE[i] + up[j] * UP[i] + origin[j];
            vert->normal[j] = (uint8_t)(int32_t)(-viewDir[j] * 127.0 + 127.5);
            // The DLL packs the side as long as it is, so with a radius above 1 this is no direction any more.
            vert->tangent[j] = (uint8_t)(int32_t)(-side[j] * 127.0 + 127.5);
        }
        vert->binormalSign = 1.0f;
        vert->color[0] = color[2];
        vert->color[1] = color[1];
        vert->color[2] = color[0];
        vert->color[3] = color[3];
        vert->texCoord[0] = SIDE[i] > 0.0f ? 0.0f : 1.0f;
        vert->texCoord[1] = UP[i] > 0.0f ? 0.0f : 1.0f;
        vert->normal[3] = 63;
        vert->tangent[3] = 63;
    }
}

// jb_mp_s: 0x10253200, with 0x10252ED0
static void FX_Sprite_GenerateSprite(const FxCamera &camera, float tanHalfFovY, const FxSprite &sprite)
{
    float delta[3];
    Vec3Sub(sprite.origin, camera.origin, delta);
    const float dist = Vec3Dot(delta, camera.axis[0]);
    float radius = sprite.radius;
    if (sprite.flags & FX_SPRITE_CONSTANT_SIZE)
    {
        if (dist < 0.000001)
            return;
        radius = 2.0f * sprite.radius * dist * tanHalfFovY;
    }
    else if (sprite.minScreenRadius > 0.0f)
    {
        if (dist < 0.000001)
            return;
        const float screenRadius = sprite.radius / tanHalfFovY / (dist + dist);
        if (sprite.minScreenRadius > screenRadius)
            radius = sprite.minScreenRadius / screenRadius * sprite.radius;
    }
    float origin[3], side[3], up[3];
    Vec3Copy(sprite.origin, origin);
    if (sprite.flags & FX_SPRITE_RAISED)
        origin[2] += radius;
    Vec3Scale(camera.axis[1], radius, side);
    Vec3Scale(camera.axis[2], radius, up);
    FX_Sprite_GenerateQuad(sprite.material, origin, side, up, camera.axis[0], sprite.color);
}

// jb_mp_s: 0x10253400
void FX_Sprite_GenerateVerts(const FxCamera &camera, float tanHalfFovY)
{
    if (!fx_renderer.reserveCodeMeshVerts || !fx_renderer.reserveCodeMeshIndices || !fx_renderer.addCodeMeshDrawSurf)
        return;
    for (int32_t i = 0; i < g_spriteInfo.count; ++i)
        FX_Sprite_GenerateSprite(camera, tanHalfFovY, g_spriteInfo.sprites[i]);
}

} // namespace qos
