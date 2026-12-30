#include "gfx_stream.h"

#include <cstring>

namespace gfx::movie
{
    bool Stream::Need(size_t count)
    {
        bitCount_ = 0;
        if (pos_ + count > size_)
        {
            overrun_ = true;
            pos_ = size_;
            return false;
        }
        return true;
    }

    void Stream::Seek(size_t pos)
    {
        bitCount_ = 0;
        if (pos > size_)
        {
            overrun_ = true;
            pos = size_;
        }
        pos_ = pos;
    }

    void Stream::Skip(size_t count)
    {
        if (Need(count))
            pos_ += count;
    }

    uint8_t Stream::U8()
    {
        if (!Need(1))
            return 0;
        return data_[pos_++];
    }

    uint16_t Stream::U16()
    {
        if (!Need(2))
            return 0;
        const uint16_t v = uint16_t(data_[pos_] | (data_[pos_ + 1] << 8));
        pos_ += 2;
        return v;
    }

    uint32_t Stream::U32()
    {
        if (!Need(4))
            return 0;
        const uint32_t v = uint32_t(data_[pos_]) | (uint32_t(data_[pos_ + 1]) << 8) | (uint32_t(data_[pos_ + 2]) << 16) |
                           (uint32_t(data_[pos_ + 3]) << 24);
        pos_ += 4;
        return v;
    }

    float Stream::Fixed8()
    {
        return float(S16()) / 256.0f;
    }

    float Stream::Fixed16()
    {
        return float(S32()) / 65536.0f;
    }

    float Stream::Float32()
    {
        const uint32_t bits = U32();
        float f;
        std::memcpy(&f, &bits, sizeof(f));
        return f;
    }

    uint32_t Stream::EncodedU32()
    {
        uint32_t result = 0;
        for (int i = 0; i < 5; i++)
        {
            const uint8_t b = U8();
            result |= uint32_t(b & 0x7F) << (7 * i);
            if (!(b & 0x80))
                break;
        }
        return result;
    }

    std::string Stream::String()
    {
        bitCount_ = 0;
        const size_t start = pos_;
        while (pos_ < size_ && data_[pos_] != 0)
            pos_++;
        std::string s(reinterpret_cast<const char *>(data_ + start), pos_ - start);
        if (pos_ < size_)
            pos_++;
        else
            overrun_ = true;
        return s;
    }

    std::string Stream::LengthString()
    {
        const uint8_t length = U8();
        if (!Need(length))
            return {};
        std::string s(reinterpret_cast<const char *>(data_ + pos_), length);
        pos_ += length;
        return s;
    }

    uint32_t Stream::Ub(int bits)
    {
        uint32_t v = 0;
        for (int i = 0; i < bits; i++)
        {
            if (bitCount_ == 0)
            {
                if (pos_ >= size_)
                {
                    overrun_ = true;
                    return 0;
                }
                bitBuffer_ = data_[pos_++];
                bitCount_ = 8;
            }
            bitCount_--;
            v = (v << 1) | ((bitBuffer_ >> bitCount_) & 1);
        }
        return v;
    }

    int32_t Stream::Sb(int bits)
    {
        if (bits == 0)
            return 0;
        uint32_t v = Ub(bits);
        if (bits < 32 && (v & (1u << (bits - 1))))
            v |= ~0u << bits;
        return int32_t(v);
    }

    float Stream::Fb(int bits)
    {
        return float(Sb(bits)) / 65536.0f;
    }

    Rect Stream::ReadRect()
    {
        Align();
        const int bits = int(Ub(5));
        Rect r;
        r.xMin = float(Sb(bits));
        r.xMax = float(Sb(bits));
        r.yMin = float(Sb(bits));
        r.yMax = float(Sb(bits));
        Align();
        return r;
    }

    Matrix Stream::ReadMatrix()
    {
        Align();
        Matrix m;
        if (Flag())
        {
            const int bits = int(Ub(5));
            m.a = Fb(bits);
            m.d = Fb(bits);
        }
        if (Flag())
        {
            const int bits = int(Ub(5));
            m.b = Fb(bits);
            m.c = Fb(bits);
        }
        const int bits = int(Ub(5));
        m.tx = float(Sb(bits));
        m.ty = float(Sb(bits));
        Align();
        return m;
    }

    ColorTransform Stream::ReadCxform(bool withAlpha)
    {
        Align();
        ColorTransform cx;
        const bool hasAdd = Flag();
        const bool hasMult = Flag();
        const int bits = int(Ub(4));
        const int channels = withAlpha ? 4 : 3;
        if (hasMult)
            for (int i = 0; i < channels; i++)
                cx.mult[i] = float(Sb(bits)) / 256.0f;
        if (hasAdd)
            for (int i = 0; i < channels; i++)
                cx.add[i] = float(Sb(bits));
        Align();
        return cx;
    }

    Rgba Stream::ReadRgb()
    {
        Rgba c;
        c.r = U8();
        c.g = U8();
        c.b = U8();
        c.a = 255;
        return c;
    }

    Rgba Stream::ReadRgba()
    {
        Rgba c;
        c.r = U8();
        c.g = U8();
        c.b = U8();
        c.a = U8();
        return c;
    }

    Rgba Stream::ReadArgb()
    {
        Rgba c;
        c.a = U8();
        c.r = U8();
        c.g = U8();
        c.b = U8();
        return c;
    }
}
