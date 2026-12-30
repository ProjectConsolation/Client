#pragma once

#include <cstdint>

namespace gfx::avm1
{
    // SWF 3 to 8 actions. Codes of 0x80 and up are followed by a 16-bit length and that many bytes.
    enum class Op : uint8_t
    {
        End = 0x00,
        NextFrame = 0x04,
        PreviousFrame = 0x05,
        Play = 0x06,
        Stop = 0x07,
        ToggleQuality = 0x08,
        StopSounds = 0x09,
        Add = 0x0A,
        Subtract = 0x0B,
        Multiply = 0x0C,
        Divide = 0x0D,
        Equals = 0x0E,
        Less = 0x0F,
        And = 0x10,
        Or = 0x11,
        Not = 0x12,
        StringEquals = 0x13,
        StringLength = 0x14,
        StringExtract = 0x15,
        Pop = 0x17,
        ToInteger = 0x18,
        GetVariable = 0x1C,
        SetVariable = 0x1D,
        SetTarget2 = 0x20,
        StringAdd = 0x21,
        GetProperty = 0x22,
        SetProperty = 0x23,
        CloneSprite = 0x24,
        RemoveSprite = 0x25,
        Trace = 0x26,
        StartDrag = 0x27,
        EndDrag = 0x28,
        StringLess = 0x29,
        Throw = 0x2A,
        CastOp = 0x2B,
        ImplementsOp = 0x2C,
        RandomNumber = 0x30,
        MBStringLength = 0x31,
        CharToAscii = 0x32,
        AsciiToChar = 0x33,
        GetTime = 0x34,
        MBStringExtract = 0x35,
        MBCharToAscii = 0x36,
        MBAsciiToChar = 0x37,
        Delete = 0x3A,
        Delete2 = 0x3B,
        DefineLocal = 0x3C,
        CallFunction = 0x3D,
        Return = 0x3E,
        Modulo = 0x3F,
        NewObject = 0x40,
        DefineLocal2 = 0x41,
        InitArray = 0x42,
        InitObject = 0x43,
        TypeOf = 0x44,
        TargetPath = 0x45,
        Enumerate = 0x46,
        Add2 = 0x47,
        Less2 = 0x48,
        Equals2 = 0x49,
        ToNumber = 0x4A,
        ToString = 0x4B,
        PushDuplicate = 0x4C,
        StackSwap = 0x4D,
        GetMember = 0x4E,
        SetMember = 0x4F,
        Increment = 0x50,
        Decrement = 0x51,
        CallMethod = 0x52,
        NewMethod = 0x53,
        InstanceOf = 0x54,
        Enumerate2 = 0x55,
        BitAnd = 0x60,
        BitOr = 0x61,
        BitXor = 0x62,
        BitLShift = 0x63,
        BitRShift = 0x64,
        BitURShift = 0x65,
        StrictEquals = 0x66,
        Greater = 0x67,
        StringGreater = 0x68,
        Extends = 0x69,
        GotoFrame = 0x81,
        GetURL = 0x83,
        StoreRegister = 0x87,
        ConstantPool = 0x88,
        WaitForFrame = 0x8A,
        SetTarget = 0x8B,
        GotoLabel = 0x8C,
        WaitForFrame2 = 0x8D,
        DefineFunction2 = 0x8E,
        Try = 0x8F,
        With = 0x94,
        Push = 0x96,
        Jump = 0x99,
        GetURL2 = 0x9A,
        DefineFunction = 0x9B,
        If = 0x9D,
        Call = 0x9E,
        GotoFrame2 = 0x9F,
    };

    enum class PushType : uint8_t
    {
        String,
        Float,
        Null,
        Undefined,
        Register,
        Boolean,
        Double,
        Integer,
        Constant8,
        Constant16,
    };

    // DefineFunction2's flags. The preloaded values go to registers 1, 2, ... in this order.
    enum FunctionFlags : uint16_t
    {
        PreloadThis = 0x0001,
        SuppressThis = 0x0002,
        PreloadArguments = 0x0004,
        SuppressArguments = 0x0008,
        PreloadSuper = 0x0010,
        SuppressSuper = 0x0020,
        PreloadRoot = 0x0040,
        PreloadParent = 0x0080,
        PreloadGlobal = 0x0100,
    };

    // Reads little-endian data and never runs past the end: past it everything reads as zero.
    class CodeReader
    {
    public:
        CodeReader(const uint8_t *data, uint32_t size, uint32_t at = 0) : data_(data), size_(size), at_(at) {}

        uint32_t At() const { return at_; }
        const uint8_t *Here() const { return data_ + (at_ < size_ ? at_ : size_); }
        void Seek(uint32_t at) { at_ = at; }
        void Skip(uint32_t count) { at_ += count; }

        uint8_t U8() { return at_ < size_ ? data_[at_++] : (at_++, uint8_t(0)); }
        uint16_t U16()
        {
            const uint16_t low = U8();
            return uint16_t(low | (uint16_t(U8()) << 8));
        }
        int16_t S16() { return int16_t(U16()); }
        uint32_t U32()
        {
            const uint32_t low = U16();
            return low | (uint32_t(U16()) << 16);
        }
        // Up to the terminating zero, which is skipped.
        const char *Text(uint32_t &length);

    private:
        const uint8_t *data_;
        uint32_t size_;
        uint32_t at_;
    };
}
