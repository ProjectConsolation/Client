#pragma once

#include <cmath>
#include <cstdint>
#include <algorithm>

namespace gfx::movie
{
    constexpr float TwipsPerPixel = 20.0f;

    struct Point
    {
        float x = 0.0f;
        float y = 0.0f;
    };

    struct Rect
    {
        float xMin = 0.0f;
        float yMin = 0.0f;
        float xMax = 0.0f;
        float yMax = 0.0f;

        float Width() const { return xMax - xMin; }
        float Height() const { return yMax - yMin; }
        bool IsEmpty() const { return xMax <= xMin || yMax <= yMin; }

        static Rect Empty() { return {1e30f, 1e30f, -1e30f, -1e30f}; }
        void Add(float x, float y)
        {
            xMin = std::min(xMin, x);
            yMin = std::min(yMin, y);
            xMax = std::max(xMax, x);
            yMax = std::max(yMax, y);
        }
        void Add(const Rect &r)
        {
            if (r.IsEmpty())
                return;
            Add(r.xMin, r.yMin);
            Add(r.xMax, r.yMax);
        }
    };

    struct Rgba
    {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        uint8_t a = 255;

        bool operator==(const Rgba &o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
    };

    struct Matrix
    {
        float a = 1.0f;
        float b = 0.0f;
        float c = 0.0f;
        float d = 1.0f;
        float tx = 0.0f;
        float ty = 0.0f;

        static Matrix Identity() { return {}; }
        static Matrix Translation(float x, float y) { return {1.0f, 0.0f, 0.0f, 1.0f, x, y}; }
        static Matrix Scale(float sx, float sy) { return {sx, 0.0f, 0.0f, sy, 0.0f, 0.0f}; }

        Point Apply(Point p) const { return {a * p.x + c * p.y + tx, b * p.x + d * p.y + ty}; }
        Point ApplyVector(Point p) const { return {a * p.x + c * p.y, b * p.x + d * p.y}; }

        Matrix operator*(const Matrix &m) const
        {
            return {a * m.a + c * m.b,        b * m.a + d * m.b,        a * m.c + c * m.d,
                    b * m.c + d * m.d,        a * m.tx + c * m.ty + tx, b * m.tx + d * m.ty + ty};
        }

        float Determinant() const { return a * d - b * c; }

        // jb_mp_s: 0x100DDF40 (inlined there), GMatrix2D::SetInverse
        Matrix Inverse() const
        {
            const float det = Determinant();
            if (det == 0.0f)
                return Translation(-tx, -ty);
            const float inv = 1.0f / det;
            Matrix r;
            r.a = d * inv;
            r.b = -b * inv;
            r.c = -c * inv;
            r.d = a * inv;
            r.tx = -(r.a * tx + r.c * ty);
            r.ty = -(r.b * tx + r.d * ty);
            return r;
        }

        float ScaleX() const { return std::sqrt(a * a + b * b); }
        float ScaleY() const { return std::sqrt(c * c + d * d); }

        Rect ApplyRect(const Rect &r) const
        {
            Rect out = Rect::Empty();
            if (r.IsEmpty())
                return out;
            const Point corners[4] = {{r.xMin, r.yMin}, {r.xMax, r.yMin}, {r.xMax, r.yMax}, {r.xMin, r.yMax}};
            for (const Point &p : corners)
            {
                const Point q = Apply(p);
                out.Add(q.x, q.y);
            }
            return out;
        }
    };

    struct ColorTransform
    {
        float mult[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        float add[4] = {0.0f, 0.0f, 0.0f, 0.0f};

        static ColorTransform Identity() { return {}; }

        bool IsIdentity() const
        {
            for (int i = 0; i < 4; i++)
                if (mult[i] != 1.0f || add[i] != 0.0f)
                    return false;
            return true;
        }

        ColorTransform operator*(const ColorTransform &inner) const
        {
            ColorTransform r;
            for (int i = 0; i < 4; i++)
            {
                r.mult[i] = mult[i] * inner.mult[i];
                r.add[i] = mult[i] * inner.add[i] + add[i];
            }
            return r;
        }

        Rgba Apply(Rgba c) const
        {
            const float in[4] = {float(c.r), float(c.g), float(c.b), float(c.a)};
            uint8_t out[4];
            for (int i = 0; i < 4; i++)
                out[i] = uint8_t(std::clamp(in[i] * mult[i] + add[i], 0.0f, 255.0f));
            return {out[0], out[1], out[2], out[3]};
        }
    };

    enum class BlendMode : uint8_t
    {
        Normal = 1,
        Layer = 2,
        Multiply = 3,
        Screen = 4,
        Lighten = 5,
        Darken = 6,
        Difference = 7,
        Add = 8,
        Subtract = 9,
        Invert = 10,
        Alpha = 11,
        Erase = 12,
        Overlay = 13,
        HardLight = 14,
    };
}
