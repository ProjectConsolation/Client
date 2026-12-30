#include "avm1_value.h"

#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace gfx::avm1
{
    constexpr double NaN = std::numeric_limits<double>::quiet_NaN();

    bool IsAscii(std::string_view s)
    {
        for (const char c : s)
            if (uint8_t(c) >= 0x80)
                return false;
        return true;
    }

    void AppendUtf8(std::string &out, uint32_t cp)
    {
        if (cp < 0x80)
            out += char(cp);
        else if (cp < 0x800)
        {
            out += char(0xC0 | (cp >> 6));
            out += char(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            out += char(0xE0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
        else
        {
            out += char(0xF0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 0x3F));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
    }

    uint32_t NextUtf8(std::string_view s, size_t &at)
    {
        const uint8_t c = uint8_t(s[at++]);
        int more = 0;
        uint32_t cp = c;
        if (c >= 0xF0)
            cp = c & 0x07, more = 3;
        else if (c >= 0xE0)
            cp = c & 0x0F, more = 2;
        else if (c >= 0xC0)
            cp = c & 0x1F, more = 1;
        for (; more > 0 && at < s.size() && (uint8_t(s[at]) & 0xC0) == 0x80; more--)
            cp = (cp << 6) | (uint8_t(s[at++]) & 0x3F);
        return cp;
    }

    // Case mapping for the alphabets the game ships: Latin-1, Latin Extended-A, Greek and Cyrillic.
    static uint32_t UpperOf(uint32_t c)
    {
        if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) ||
            (c >= 0x430 && c <= 0x44F))
            return c - 32;
        if (c == 0xFF)
            return 0x178;
        if ((c >= 0x100 && c <= 0x137 && c != 0x131) || (c >= 0x14A && c <= 0x177))
            return c & ~1u;
        if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E))
            return (c & 1) ? c : c - 1;
        if (c >= 0x450 && c <= 0x45F)
            return c - 80;
        return c;
    }

    static uint32_t LowerOf(uint32_t c)
    {
        if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) ||
            (c >= 0x410 && c <= 0x42F))
            return c + 32;
        if (c == 0x178)
            return 0xFF;
        if ((c >= 0x100 && c <= 0x137 && c != 0x130) || (c >= 0x14A && c <= 0x177))
            return c | 1u;
        if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E))
            return (c & 1) ? c + 1 : c;
        if (c >= 0x400 && c <= 0x40F)
            return c + 80;
        return c;
    }

    template <typename Fn> static std::string MapText(std::string_view s, Fn map)
    {
        std::string out;
        out.reserve(s.size());
        for (size_t at = 0; at < s.size();)
            AppendUtf8(out, map(NextUtf8(s, at)));
        return out;
    }

    std::string ToUpper(std::string_view s) { return MapText(s, UpperOf); }
    std::string ToLower(std::string_view s) { return MapText(s, LowerOf); }

    std::string EscapeHtml(std::string_view s)
    {
        std::string out;
        out.reserve(s.size());
        for (const char c : s)
        {
            switch (c)
            {
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '&': out += "&amp;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default: out += c;
            }
        }
        return out;
    }

    String::String(std::string utf8) : text(std::move(utf8)), ascii(IsAscii(text)) {}

    uint32_t String::Length() const
    {
        if (ascii)
            return uint32_t(text.size());
        uint32_t n = 0;
        for (const char c : text)
            n += (uint8_t(c) & 0xC0) != 0x80;
        return n;
    }

    std::string String::Slice(uint32_t begin, uint32_t end) const
    {
        if (begin >= end)
            return {};
        if (ascii)
            return begin >= text.size() ? std::string() : text.substr(begin, end - begin);
        size_t at = 0, first = text.size();
        for (uint32_t i = 0; at < text.size() && i < end; i++)
        {
            if (i == begin)
                first = at;
            NextUtf8(text, at);
        }
        return first < at ? text.substr(first, at - first) : std::string();
    }

    // jb_mp_s: 0x100EAFF0, 0x100EB160
    std::string NumberToText(double d, int radix)
    {
        if (std::isnan(d))
            return "NaN";
        if (std::isinf(d))
            return d < 0 ? "-Infinity" : "Infinity";
        char buffer[64];
        if (radix == 2 || radix == 8 || radix == 16)
        {
            // The bits of the int, so -1 is all ones.
            const auto end = std::to_chars(buffer, buffer + sizeof(buffer), uint32_t(NumberToInt32(d)), radix);
            return std::string(buffer, end.ptr);
        }
        std::snprintf(buffer, sizeof(buffer), "%.14g", d);
        std::string out = buffer;
        // The C library of the original writes exponents with three digits: 1e-007.
        if (const size_t e = out.find('e'); e != std::string::npos)
            while (out.size() < e + 5)
                out.insert(e + 2, 1, '0');
        return out;
    }

    // jb_mp_s: 0x100CB4B0
    double TextToNumber(std::string_view s)
    {
        const std::string copy(s.substr(0, s.find('\0')));
        const char *text = copy.c_str();
        char *end = nullptr;
        double value = 0.0;
        // Whole numbers go through a 32-bit int, which stops at its largest and smallest value.
        if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
            value = std::strtol(text, &end, 16);
        else if (std::strcspn(text, ".Ee") != copy.size())
            value = std::strtod(text, &end);
        else
        {
            const char *digits = text + (text[0] == '-' || text[0] == '+');
            const bool octal = digits[0] == '0' && std::strspn(digits, "01234567") == std::strlen(digits);
            value = std::strtol(digits, &end, octal ? 8 : 10);
            if (text[0] == '-')
                value = double(-int64_t(value));
        }
        return end != text && !*end ? value : NaN;
    }

    // The state of 0x100EACA0, filled by 0x100EABC0 from the time of the start.
    struct RandomState
    {
        uint32_t numbers[8];
        uint32_t carry = 362436;
        uint32_t index = 7;

        RandomState()
        {
            using namespace std::chrono;
            uint32_t seed = uint32_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count()) * 1000;
            if (!seed)
                seed = 1; // 0 would stay 0
            for (uint32_t &number : numbers)
            {
                seed ^= seed << 13;
                seed ^= seed >> 17;
                seed ^= seed << 5;
                number = seed;
            }
        }
    };

    // jb_mp_s: 0x100EACA0
    uint32_t NextRandom()
    {
        static RandomState state;
        state.index = (state.index + 1) & 7;
        const uint64_t product = 716514398ull * state.numbers[state.index] + state.carry;
        state.carry = uint32_t(product >> 32);
        uint32_t sum = uint32_t(product) + state.carry;
        if (sum < state.carry)
        {
            sum++;
            state.carry++;
        }
        return state.numbers[state.index] = 0xFFFFFFFEu - sum;
    }

    // jb_mp_s: 0x100CC460
    int32_t NumberToInt32(double d)
    {
        if (!std::isfinite(d))
            return 0;
        if (d >= -2147483648.0 && d <= 2147483647.0)
            return int32_t(d);
        const double wrapped = std::fmod(std::trunc(d), 4294967296.0);
        return int32_t(uint32_t(int64_t(wrapped)));
    }
}
