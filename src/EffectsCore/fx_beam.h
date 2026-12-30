#pragma once

// Beams: flat strips between two points that turn to the viewer. The tracers of bullets are beams.

#include <cstdint>

namespace qos
{

struct Material;
struct FxCamera;

constexpr int32_t FX_BEAM_LIMIT = 96; // in one frame

struct FxBeam
{
    float begin[3];
    float end[3];
    uint8_t beginColor[4];
    uint8_t endColor[4];
    float beginRadius;
    float endRadius;
    Material *material;
    int32_t segmentCount;
    float wiggleDist; // how far the segments leave the straight line, like a screw
};

void FX_Beam_Begin();                // no beams
void FX_Beam_Add(const FxBeam &beam); // for this frame
void FX_Beam_GenerateVerts(const FxCamera &camera);

} // namespace qos
