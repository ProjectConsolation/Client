#pragma once

// Single pictures in the world that turn to the viewer: the icons over the heads of players and the waypoints.

#include <cstdint>

namespace qos
{

struct Material;
struct FxCamera;

constexpr int32_t FX_SPRITE_LIMIT = 44; // in one frame

enum FxSpriteFlags : uint32_t
{
    FX_SPRITE_RAISED = 1,        // the picture stands on its place, not around it
    FX_SPRITE_CONSTANT_SIZE = 2, // radius is a part of the height of the screen
};

struct FxSprite
{
    Material *material;
    float origin[3];
    uint8_t color[4]; // r, g, b, a
    float radius;
    float minScreenRadius; // 0: none
    uint32_t flags;        // FxSpriteFlags
};

void FX_Sprite_Begin();                    // no sprites
void FX_Sprite_Add(const FxSprite &sprite); // for this frame
void FX_Sprite_GenerateVerts(const FxCamera &camera, float tanHalfFovY);

} // namespace qos
