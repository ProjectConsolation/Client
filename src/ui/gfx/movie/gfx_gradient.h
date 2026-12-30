#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "gfx_character.h"

namespace gfx::movie
{
    // A gradient is drawn as a picture. The numbers of a pixel are A8R8G8B8.
    struct GradientImage
    {
        uint64_t id = 0; // never used twice
        int width = 0;
        int height = 0;
        std::vector<uint32_t> pixels;
    };

    std::array<uint32_t, 256> BuildGradientRamp(const Gradient &gradient);

    // Made at the first use and kept. The spread mode changes nothing: Scaleform always pads.
    std::shared_ptr<const GradientImage> GetGradientImage(FillType type, const Gradient &gradient);

    // From the gradient's square to the whole picture (0 to 1).
    Matrix GradientToImage(FillType type, const GradientImage &image);
}
