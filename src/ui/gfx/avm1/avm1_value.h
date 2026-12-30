#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace gfx::avm1
{
    class Vm;
    class Object;
    class Marker;

    // Everything the collector owns. Cells are only freed between scripts, never while one is running.
    class Cell
    {
    public:
        virtual ~Cell() = default;
        virtual void Trace(Marker &) const {}

        Cell *next = nullptr;
        bool marked = false;
    };

    class String;

    // An interned property name. Names live as long as the VM, so they compare by address.
    struct Name
    {
        static constexpr uint32_t NotIndex = 0xFFFFFFFFu;

        std::string text;
        uint32_t index = NotIndex; // the array index, when the text is a canonical one
        String *string = nullptr;  // the same text as a value
        bool isPath = false;       // has a '.', '/' or ':'
    };

    class String final : public Cell
    {
    public:
        explicit String(std::string utf8);

        const std::string text;
        const bool ascii;
        mutable const Name *name = nullptr;

        // Lengths and positions are in characters, not bytes.
        uint32_t Length() const;
        std::string Slice(uint32_t begin, uint32_t end) const;
    };

    enum class Kind : uint8_t
    {
        Undefined,
        Null,
        Boolean,
        Number,
        String,
        Object,
        Hole, // a missing array element; never leaves ArrayObject
    };

    struct Value
    {
        Kind kind = Kind::Undefined;
        bool integer = false; // a number that the original keeps as an int; it compares differently
        union
        {
            bool b;
            double d;
            String *s;
            Object *o;
        };

        Value() : d(0.0) {}
        Value(bool x) : kind(Kind::Boolean), b(x) {}
        Value(double x) : kind(Kind::Number), d(x) {}
        Value(int x) : Value(double(x)) { integer = true; }
        Value(uint32_t x) : Value(double(x)) { integer = true; }
        Value(float x) : Value(double(x)) {}
        Value(String *x) : kind(x ? Kind::String : Kind::Undefined) { s = x; }
        Value(Object *x) : kind(x ? Kind::Object : Kind::Undefined) { o = x; }
        Value(const char *) = delete;
        Value(const void *) = delete;

        static Value Null()
        {
            Value v;
            v.kind = Kind::Null;
            return v;
        }
        static Value Hole()
        {
            Value v;
            v.kind = Kind::Hole;
            return v;
        }

        bool IsUndefined() const { return kind == Kind::Undefined; }
        bool IsNullish() const { return kind <= Kind::Null; }
        bool IsBoolean() const { return kind == Kind::Boolean; }
        bool IsNumber() const { return kind == Kind::Number; }
        bool IsString() const { return kind == Kind::String; }
        bool IsObject() const { return kind == Kind::Object; }
        bool IsHole() const { return kind == Kind::Hole; }
        Object *AsObject() const { return kind == Kind::Object ? o : nullptr; }
    };

    using Args = std::span<const Value>;

    // Text helpers. All text in the VM is UTF-8.
    bool IsAscii(std::string_view s);
    void AppendUtf8(std::string &out, uint32_t codePoint);
    uint32_t NextUtf8(std::string_view s, size_t &at);
    std::string ToUpper(std::string_view utf8);
    std::string ToLower(std::string_view utf8);
    std::string EscapeHtml(std::string_view utf8);

    // Number <-> text, by the SWF 7+ rules. A radix other than 10 prints the integer part only.
    std::string NumberToText(double d, int radix = 10);
    double TextToNumber(std::string_view s);
    int32_t NumberToInt32(double d);
    uint32_t NextRandom();
}
