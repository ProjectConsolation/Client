#include "gfx_gradient.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <map>

namespace gfx::movie
{
    static uint32_t PackColor(Rgba c)
    {
        return uint32_t(c.a) << 24 | uint32_t(c.r) << 16 | uint32_t(c.g) << 8 | c.b;
    }

    // jb_mp_s: 0x100DC770
    static uint8_t LerpGamma(uint8_t from, uint8_t to, int step, int steps, float gamma)
    {
        const auto toLinear = [gamma](uint8_t v) { return int(std::floor(float(std::pow(v / 255.0, gamma) * 65535.0 + 0.5))); };
        const int a = toLinear(from), b = toLinear(to);
        const double mixed = uint16_t(a + step * (b - a) / steps) / 65535.0;
        return uint8_t(int(std::floor(float(std::pow(mixed, 1.0f / gamma) * 255.0 + 0.5))));
    }

    // jb_mp_s: 0x100DC8D0
    std::array<uint32_t, 256> BuildGradientRamp(const Gradient &gradient)
    {
        std::array<uint32_t, 256> ramp;
        const std::vector<GradientRecord> &records = gradient.records;
        if (records.size() < 2)
        {
            ramp.fill(records.empty() ? 0xFF000000 : PackColor(records.front().color));
            return ramp;
        }
        const bool linear = gradient.interpolation == InterpolationMode::LinearRgb;
        constexpr float Gamma = 2.17f;

        const int first = records.front().ratio;
        std::fill_n(ramp.begin(), first, PackColor(records.front().color));
        uint32_t last = PackColor(records.front().color);
        int end = first;
        for (size_t i = 1; i < records.size(); i++)
        {
            // A record that goes back starts again at the end of the first one.
            const Rgba &from = records[i - 1].color, &to = records[i].color;
            const int begin = end;
            end = std::max<int>(records[i].ratio, begin);
            const int steps = end - begin;
            for (int step = 1; step <= steps; step++)
            {
                const auto mix = [step, steps](uint8_t a, uint8_t b) { return uint8_t(a + step * (int(b) - a) / steps); };
                Rgba c;
                c.r = linear ? LerpGamma(from.r, to.r, step, steps, Gamma) : mix(from.r, to.r);
                c.g = linear ? LerpGamma(from.g, to.g, step, steps, Gamma) : mix(from.g, to.g);
                c.b = linear ? LerpGamma(from.b, to.b, step, steps, Gamma) : mix(from.b, to.b);
                c.a = mix(from.a, to.a);
                last = PackColor(c);
                ramp[size_t(begin + step - 1)] = last;
            }
        }
        std::fill(ramp.begin() + end, ramp.end(), last);
        return ramp;
    }

    // jb_mp_s: 0x100DCC30
    static int GradientImageSize(FillType type, const Gradient &gradient)
    {
        static constexpr int sizes[] = {16, 16, 32, 32, 64, 64, 64, 128, 128, 128, 128, 128, 128, 256, 256, 256, 256, 256}; // 0x104BD2E0
        float slope = 0.0f;
        for (size_t i = 1; i < gradient.records.size(); i++)
        {
            const GradientRecord &a = gradient.records[i - 1], &b = gradient.records[i];
            const float run = float(b.ratio) - float(a.ratio);
            if (run <= 0.0f)
                continue;
            for (const int rise : {a.color.r - b.color.r, a.color.g - b.color.g, a.color.b - b.color.b, a.color.a - b.color.a})
                slope = std::max(slope, float(std::abs(rise)) / run);
        }
        if (slope == 0.0f)
            return 64;
        if (gradient.interpolation == InterpolationMode::LinearRgb)
            slope *= 1.5f;
        if (type == FillType::FocalGradient)
            if (const float focal = std::fabs(gradient.focalPoint); focal > 0.5f)
                slope /= 1.01f - focal;
        slope = std::max(slope, 0.0f);
        const size_t index = size_t(std::sqrt((slope + 0.18f) * 5.0f));
        return sizes[std::min(index, std::size(sizes) - 1)];
    }

    // jb_mp_s: 0x100DD280
    static std::shared_ptr<const GradientImage> MakeGradientImage(FillType type, const Gradient &gradient)
    {
        static uint64_t s_nextId = 0;
        auto image = std::make_shared<GradientImage>();
        image->id = ++s_nextId;
        const std::array<uint32_t, 256> ramp = BuildGradientRamp(gradient);
        if (type == FillType::LinearGradient)
        {
            image->width = 256;
            image->height = 1;
            image->pixels.assign(ramp.begin(), ramp.end());
            return image;
        }

        const int size = GradientImageSize(type, gradient);
        image->width = image->height = size;
        image->pixels.assign(size_t(size) * size_t(size), ramp[255]);
        const float half = float(size) * 0.5f;
        const float radius = half - 1.0f;

        float focalX = type == FillType::FocalGradient ? gradient.focalPoint * radius : 0.0f;
        float power = radius * radius - focalX * focalX;
        if (power == 0.0f) // the focal point lies on the circle: 0x100DC650
        {
            focalX += focalX >= 0.0f ? -1.0f : 1.0f;
            power = radius * radius - focalX * focalX;
        }
        const float scale = radius / power;

        for (int y = 1; y < size - 1; y++)
            for (int x = 1; x < size - 1; x++)
            {
                const double dy = float(y) - half + 0.5f;
                const double dx = float(x) - half + 0.5f - focalX;
                double distance;
                if (type == FillType::RadialGradient)
                    distance = std::sqrt(dx * dx + dy * dy);
                else
                {
                    const double cross = focalX * dy;
                    const double root = std::fabs((dx * dx + dy * dy) * radius * radius - cross * cross);
                    distance = (std::sqrt(root) + focalX * dx) * scale;
                }
                const int index = int(std::floor(distance * 256.0 / radius + 0.5));
                image->pixels[size_t(y) * size_t(size) + size_t(x)] = ramp[size_t(std::clamp(index, 0, 255))];
            }
        return image;
    }

    std::shared_ptr<const GradientImage> GetGradientImage(FillType type, const Gradient &gradient)
    {
        static std::map<std::vector<uint8_t>, std::shared_ptr<const GradientImage>> s_images;
        constexpr size_t ImageLimit = 512;

        std::vector<uint8_t> key{uint8_t(type), uint8_t(gradient.interpolation)};
        if (type == FillType::FocalGradient)
        {
            const uint8_t *const bytes = reinterpret_cast<const uint8_t *>(&gradient.focalPoint);
            key.insert(key.end(), bytes, bytes + sizeof(gradient.focalPoint));
        }
        for (const GradientRecord &r : gradient.records)
            key.insert(key.end(), {r.ratio, r.color.r, r.color.g, r.color.b, r.color.a});

        const auto known = s_images.find(key);
        if (known != s_images.end())
            return known->second;
        // A morphing gradient makes a new picture for every step.
        if (s_images.size() >= ImageLimit)
            s_images.clear();
        return s_images.emplace(std::move(key), MakeGradientImage(type, gradient)).first->second;
    }

    // jb_mp_s: 0x100DDF40
    Matrix GradientToImage(FillType type, const GradientImage &image)
    {
        if (type == FillType::LinearGradient)
            return Matrix{1.0f / 32768.0f, 0.0f, 0.0f, 1.0f / 128.0f, 0.5f, 0.0f};
        // The divisor is a whole number in the DLL.
        const float perPixel = 1.0f / float(0x8000 / (image.width - 2));
        return Matrix{perPixel / image.width, 0.0f, 0.0f, perPixel / image.height, 0.5f, 0.5f};
    }
}
