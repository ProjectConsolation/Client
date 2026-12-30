// Beams. EffectsCore/fx_beam.cpp of the original.

#include "fx_beam.h"

#include "fx_draw.h"
#include "fx_math.h"
#include "fx_system.h"

#include <cmath>
#include <cstring>

namespace qos
{

static struct
{
    FxBeam beams[FX_BEAM_LIMIT];
    int32_t count;
} g_beamInfo; // jb_mp_s: 0x115D6A80

// jb_mp_s: 0x1024FF30
void FX_Beam_Begin()
{
    g_beamInfo.count = 0;
}

// jb_mp_s: 0x1024FF00
void FX_Beam_Add(const FxBeam &beam)
{
    if (g_beamInfo.count != FX_BEAM_LIMIT)
        g_beamInfo.beams[g_beamInfo.count++] = beam;
}

// The direction that the line from begin to end has on the screen, as a direction in the world. false: it is wholly
// behind the viewer. The DLL goes through a clip matrix and its inverse; the field of view falls out of the result.
// jb_mp_s: 0x102511B0, 0x10250B60, 0x102510E0
static bool FX_GenerateBeam_GetFlatDelta(const FxCamera &camera, const float *begin, const float *end, float *flatDelta)
{
    constexpr float NEAR_PLANE = 1.0f;
    float points[2][3]; // forward, left, up
    for (int32_t i = 0; i < 3; ++i)
    {
        float toBegin[3], toEnd[3];
        Vec3Sub(begin, camera.origin, toBegin);
        Vec3Sub(end, camera.origin, toEnd);
        points[0][i] = Vec3Dot(toBegin, camera.axis[i]);
        points[1][i] = Vec3Dot(toEnd, camera.axis[i]);
    }
    if (points[0][0] < NEAR_PLANE && points[1][0] < NEAR_PLANE)
        return false;
    for (int32_t i = 0; i < 2; ++i)
    {
        float *behind = points[i];
        const float *other = points[1 - i];
        if (behind[0] >= NEAR_PLANE)
            continue;
        const float fraction = (NEAR_PLANE - behind[0]) / (other[0] - behind[0]);
        behind[1] += (other[1] - behind[1]) * fraction;
        behind[2] += (other[2] - behind[2]) * fraction;
        behind[0] = NEAR_PLANE;
    }
    const float left = points[1][1] / points[1][0] - points[0][1] / points[0][0];
    const float up = points[1][2] / points[1][0] - points[0][2] / points[0][0];
    for (int32_t i = 0; i < 3; ++i)
        flatDelta[i] = camera.axis[1][i] * left + camera.axis[2][i] * up;
    const float length = std::sqrt(Vec3Dot(flatDelta, flatDelta));
    if (length != 0.0f)
        Vec3Scale(flatDelta, 1.0f / length, flatDelta);
    return true;
}

static void SetVertex(GfxPackedVertex *vert, const float *pos, const uint8_t *color, float s, float t)
{
    // Constants of the DLL: every vertex of a beam has them
    static constexpr uint32_t PACKED_NORMAL = 0x3FFE7F7F;
    static constexpr uint32_t PACKED_TANGENT = 0x3F7F7FFE;
    std::memcpy(vert->xyz, pos, sizeof(vert->xyz));
    vert->binormalSign = 1.0f;
    std::memcpy(vert->color, color, sizeof(vert->color));
    vert->texCoord[0] = s;
    vert->texCoord[1] = t;
    std::memcpy(vert->normal, &PACKED_NORMAL, sizeof(vert->normal));
    std::memcpy(vert->tangent, &PACKED_TANGENT, sizeof(vert->tangent));
}

// jb_mp_s: 0x10251990. false: the buffers of the frame are full.
static bool FX_GenerateBeam(const FxCamera &camera, const FxBeam &beam)
{
    static constexpr float WIGGLE[8][2] = { { 0.0f, 1.0f }, { 0.71f, 0.71f }, { 1.0f, 0.0f }, { 0.71f, -0.71f },
        { 0.0f, -1.0f }, { -0.71f, -0.71f }, { -1.0f, 0.0f }, { -0.71f, 0.71f } }; // jb_mp_s: 0x104FE5E0
    const int32_t segmentCount = beam.segmentCount;
    float flatDelta[3];
    if (!FX_GenerateBeam_GetFlatDelta(camera, beam.begin, beam.end, flatDelta))
        return true;
    // SUQOS: DEVIATION - the DLL divides 0 by 0 here and gives the renderer places that are no numbers; nothing is seen
    if (segmentCount <= 0)
        return true;

    // A triangle at each end, two for each segment between
    const int32_t indexCount = 3 * (2 * segmentCount + 2);
    uint16_t baseVertex = 0;
    uint32_t argOffset = 0;
    uint16_t *const indices = fx_renderer.reserveCodeMeshIndices(indexCount);
    GfxPackedVertex *verts = indices ? fx_renderer.reserveCodeMeshVerts(2 * segmentCount + 4, &baseVertex) : nullptr;
    float(*const args)[4] = verts ? fx_renderer.reserveCodeMeshArgs(2, &argOffset) : nullptr;
    if (!args)
        return false;
    uint16_t *index = indices;
    const auto addTriangle = [&](int32_t a, int32_t b, int32_t c) {
        *index++ = (uint16_t)(baseVertex + a);
        *index++ = (uint16_t)(baseVertex + b);
        *index++ = (uint16_t)(baseVertex + c);
    };
    addTriangle(0, 2, 1);
    for (int32_t i = 0; i < segmentCount; ++i)
    {
        addTriangle(2 * i + 2, 2 * i + 4, 2 * i + 1);
        addTriangle(2 * i + 1, 2 * i + 4, 2 * i + 3);
    }
    addTriangle(2 * segmentCount + 1, 2 * segmentCount + 2, 2 * segmentCount + 3);
    fx_renderer.addCodeMeshDrawSurf(beam.material, indices, (uint32_t)indexCount, argOffset, 2, "Beam");

    float side[3], delta[3], dir[3];
    Vec3Cross(flatDelta, camera.axis[0], side);
    const float sideLength = std::sqrt(Vec3Dot(side, side));
    if (sideLength != 0.0f)
        Vec3Scale(side, 1.0f / sideLength, side);
    Vec3Sub(beam.end, beam.begin, delta);
    const float length = std::sqrt(Vec3Dot(delta, delta));
    Vec3Scale(delta, length != 0.0f ? 1.0f / length : 0.0f, dir);
    args[0][0] = dir[0];
    args[0][1] = dir[1];
    args[0][2] = dir[2];
    args[0][3] = -Vec3Dot(dir, beam.begin);
    args[1][0] = beam.begin[0];
    args[1][1] = beam.begin[1];
    args[1][2] = beam.begin[2];
    args[1][3] = 1.0f;

    float pos[3];
    Vec3Mad(beam.begin, -beam.beginRadius, flatDelta, pos);
    SetVertex(verts++, pos, beam.beginColor, 0.0f, 0.0f);
    for (int32_t i = 0; i <= segmentCount; ++i)
    {
        const float fraction = (float)i / (float)segmentCount;
        const float wiggleSide = WIGGLE[i & 7][0] * beam.wiggleDist;
        const float wiggleAlong = WIGGLE[i & 7][1] * beam.wiggleDist;
        uint8_t color[4];
        for (int32_t j = 0; j < 4; ++j)
            color[j] = (uint8_t)(int32_t)((double)(beam.endColor[j] - beam.beginColor[j]) * fraction + beam.beginColor[j]);
        for (int32_t j = 0; j < 3; ++j)
            pos[j] = delta[j] * fraction + beam.begin[j] + side[j] * wiggleSide + flatDelta[j] * wiggleAlong;
        const float radius = (beam.endRadius - beam.beginRadius) * fraction + beam.beginRadius;
        float edge[3];
        Vec3Mad(pos, -radius, side, edge);
        SetVertex(verts++, edge, color, 0.0f, 1.0f);
        Vec3Mad(pos, radius, side, edge);
        SetVertex(verts++, edge, color, 1.0f, 0.0f);
    }
    Vec3Mad(beam.end, beam.endRadius, flatDelta, pos);
    SetVertex(verts, pos, beam.endColor, 1.0f, 1.0f);
    return true;
}

// jb_mp_s: 0x10251990
void FX_Beam_GenerateVerts(const FxCamera &camera)
{
    if (!fx_renderer.reserveCodeMeshVerts || !fx_renderer.reserveCodeMeshIndices || !fx_renderer.reserveCodeMeshArgs
        || !fx_renderer.addCodeMeshDrawSurf)
        return;
    for (int32_t i = 0; i < g_beamInfo.count; ++i)
    {
        if (!FX_GenerateBeam(camera, g_beamInfo.beams[i]))
            return;
    }
}

} // namespace qos
