#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "gfx_types.h"

namespace gfx::movie
{
    class Stream
    {
    public:
        Stream() = default;
        Stream(const uint8_t *data, size_t size) : data_(data), size_(size) {}

        size_t Position() const { return pos_; }
        size_t Size() const { return size_; }
        size_t Remaining() const { return pos_ < size_ ? size_ - pos_ : 0; }
        const uint8_t *Data() const { return data_; }
        const uint8_t *Current() const { return data_ + std::min(pos_, size_); }
        bool Overrun() const { return overrun_; }

        void Seek(size_t pos);
        void Skip(size_t count);

        uint8_t U8();
        uint16_t U16();
        uint32_t U32();
        int16_t S16() { return int16_t(U16()); }
        int32_t S32() { return int32_t(U32()); }
        float Fixed8();
        float Fixed16();
        float Float32();
        uint32_t EncodedU32();

        std::string String();
        std::string LengthString();
        Rect ReadRect();
        Matrix ReadMatrix();
        ColorTransform ReadCxform(bool withAlpha);
        Rgba ReadRgb();
        Rgba ReadRgba();
        Rgba ReadArgb();

        uint32_t Ub(int bits);
        int32_t Sb(int bits);
        float Fb(int bits);
        bool Flag() { return Ub(1) != 0; }
        void Align() { bitCount_ = 0; }

    private:
        bool Need(size_t count);

        const uint8_t *data_ = nullptr;
        size_t size_ = 0;
        size_t pos_ = 0;
        bool overrun_ = false;
        uint8_t bitBuffer_ = 0;
        int bitCount_ = 0;
    };
}
