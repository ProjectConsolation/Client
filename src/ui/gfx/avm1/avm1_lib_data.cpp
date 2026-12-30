// String, Number, Array and Date.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <limits>
#include <numeric>

#include "avm1_lib.h"

namespace gfx::avm1
{
    constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
    constexpr double Infinity = std::numeric_limits<double>::infinity();

    // ---------------------------------------------------------------------- String

    static String SelfText(Call &c) { return String(c.vm.ToText(Unbox(c.self))); }

    // A position argument as slice() and splice() take it: negative counts from the end.
    static uint32_t FromEnd(double at, uint32_t length)
    {
        if (std::isnan(at))
            return 0;
        at = std::trunc(at);
        if (at < 0)
            at += length;
        return uint32_t(std::clamp(at, 0.0, double(length)));
    }

    static uint32_t Clamped(double at, uint32_t length)
    {
        return std::isnan(at) ? 0 : uint32_t(std::clamp(std::trunc(at), 0.0, double(length)));
    }

    static size_t ByteAt(const String &s, uint32_t character)
    {
        if (s.ascii)
            return std::min<size_t>(character, s.text.size());
        size_t at = 0;
        for (; character > 0 && at < s.text.size(); character--)
            NextUtf8(s.text, at);
        return at;
    }

    static uint32_t CharacterAt(const String &s, size_t byte)
    {
        if (s.ascii)
            return uint32_t(byte);
        uint32_t n = 0;
        for (size_t at = 0; at < byte; n++)
            NextUtf8(s.text, at);
        return n;
    }

    // jb_mp_s: 0x100F6B10
    static Value StringIndexOf(Call &c)
    {
        if (!c.Count())
            return Value(-1);
        const String s = SelfText(c);
        const std::string wanted = c.vm.ToText(c.Arg(0));
        const size_t from = ByteAt(s, Clamped(NumberArg(c, 1, 0.0), s.Length()));
        const size_t at = s.text.find(wanted, from);
        return Value(at == std::string::npos ? -1 : int(CharacterAt(s, at)));
    }

    // jb_mp_s: 0x100F6DE0
    static Value StringLastIndexOf(Call &c)
    {
        const String s = SelfText(c);
        const std::string wanted = c.vm.ToText(c.Arg(0));
        const size_t from = c.Has(1) ? ByteAt(s, Clamped(c.vm.ToNumber(c.args[1]), s.Length())) : std::string::npos;
        const size_t at = s.text.rfind(wanted, from);
        return Value(at == std::string::npos ? -1 : int(CharacterAt(s, at)));
    }

    // jb_mp_s: 0x100F72C0, 0x100F7450
    static Value StringSplit(Call &c)
    {
        const String s = SelfText(c);
        ArrayObject *list = c.vm.NewArray();
        const size_t limit = c.Has(1) ? size_t(std::max(0, c.vm.ToInt32(c.args[1]))) : SIZE_MAX;
        if (!c.Has(0))
        {
            list->items.push_back(c.vm.Str(s.text));
            return Value(list);
        }
        const std::string separator = c.vm.ToText(c.args[0]);
        if (separator.empty())
        {
            // The limit is not looked at.
            for (size_t at = 0; at < s.text.size();)
            {
                const size_t begin = at;
                NextUtf8(s.text, at);
                list->items.push_back(c.vm.Str(s.text.substr(begin, at - begin)));
            }
            return Value(list);
        }
        for (size_t at = 0; list->items.size() < limit;)
        {
            const size_t end = s.text.find(separator, at);
            list->items.push_back(c.vm.Str(s.text.substr(at, end == std::string::npos ? end : end - at)));
            if (end == std::string::npos)
                break;
            at = end + separator.size();
        }
        return Value(list);
    }

    // jb_mp_s: 0x100F7A80. A start behind the end of the text gives nothing, even when the two are swapped.
    static Value Substring(Call &c)
    {
        const String s = SelfText(c);
        const uint32_t length = s.Length();
        if (c.Has(1) && NumberArg(c, 0, 0.0) >= length)
            return c.vm.Str("");
        uint32_t begin = Clamped(NumberArg(c, 0, 0.0), length);
        uint32_t end = Clamped(NumberArg(c, 1, length), length);
        if (begin > end)
            std::swap(begin, end);
        return c.vm.Str(s.Slice(begin, end));
    }

    // jb_mp_s: 0x100F7900
    static Value Substr(Call &c)
    {
        const String s = SelfText(c);
        const uint32_t length = s.Length();
        const uint32_t begin = FromEnd(NumberArg(c, 0, 0.0), length);
        const double count = std::trunc(NumberArg(c, 1, length));
        if (!(count > 0))
            return c.vm.Str("");
        return c.vm.Str(s.Slice(begin, uint32_t(std::min(double(length), begin + count))));
    }

    // jb_mp_s: 0x100F70E0
    static Value StringSlice(Call &c)
    {
        const String s = SelfText(c);
        const double length = s.Length();
        const auto position = [&](size_t i, double otherwise) {
            const double at = std::trunc(NumberArg(c, i, otherwise));
            return at < 0 ? at + length : at;
        };
        // How many characters to take comes from the positions as asked for, also when the text has no such start.
        const double begin = position(0, 0.0), count = position(1, length) - begin;
        if (!(count > 0) || begin >= length)
            return c.vm.Str("");
        const double from = std::max(begin, 0.0);
        return c.vm.Str(s.Slice(uint32_t(from), uint32_t(std::min(from + count, length))));
    }

    // ---------------------------------------------------------------------- Array

    static ArrayObject *SelfArray(Call &c)
    {
        Object *o = SelfObject(c);
        return o && o->type == ObjectType::Array ? static_cast<ArrayObject *>(o) : nullptr;
    }

    static Value ArrayNew(Call &c)
    {
        ArrayObject *a = c.constructing ? SelfArray(c) : nullptr;
        if (!a)
            a = c.vm.NewArray();
        if (c.Count() == 1 && c.args[0].IsNumber())
        {
            if (c.args[0].d >= 0 && c.args[0].d <= ArrayObject::MaxLength)
                a->items.assign(size_t(c.args[0].d), Value::Hole());
        }
        else
            a->items.assign(c.args.begin(), c.args.end());
        return Value(a);
    }

    // jb_mp_s: 0x100D1850
    static Value ArrayPush(Call &c)
    {
        ArrayObject *a = SelfArray(c);
        if (!a)
            return Value();
        a->items.insert(a->items.end(), c.args.begin(), c.args.end());
        return Value(uint32_t(a->items.size()));
    }

    // jb_mp_s: 0x100D17C0
    static Value ArrayPop(Call &c)
    {
        ArrayObject *a = SelfArray(c);
        if (!a || a->items.empty())
            return Value();
        const Value v = a->At(a->items.size() - 1);
        a->items.pop_back();
        return v;
    }

    // jb_mp_s: 0x100D1990
    static Value ArrayShift(Call &c)
    {
        ArrayObject *a = SelfArray(c);
        if (!a || a->items.empty())
            return Value();
        const Value v = a->At(0);
        a->items.erase(a->items.begin());
        return v;
    }

    // jb_mp_s: 0x100D2AD0
    static Value ArrayUnshift(Call &c)
    {
        ArrayObject *a = SelfArray(c);
        if (!a)
            return Value();
        a->items.insert(a->items.begin(), c.args.begin(), c.args.end());
        return Value(uint32_t(a->items.size()));
    }

    static std::string Join(Vm &vm, const ArrayObject *a, const std::string &separator, int depth)
    {
        std::string out;
        if (depth > 32)
            return out;
        for (size_t i = 0; i < a->items.size(); i++)
        {
            if (i)
                out += separator;
            const Value v = a->At(i);
            if (v.IsObject() && v.o->type == ObjectType::Array)
                out += Join(vm, static_cast<ArrayObject *>(v.o), ",", depth + 1);
            else
                out += vm.ToText(v);
        }
        return out;
    }

    // jb_mp_s: 0x100D1650
    static Value ArrayJoin(Call &c)
    {
        const ArrayObject *a = SelfArray(c);
        return a ? c.vm.Str(Join(c.vm, a, c.Has(0) ? c.vm.ToText(c.args[0]) : ",", 0)) : Value();
    }

    static Value ArrayConcat(Call &c)
    {
        const ArrayObject *a = SelfArray(c);
        ArrayObject *out = c.vm.NewArray();
        if (a)
            out->items = a->items;
        for (size_t i = 0; i < c.Count(); i++)
        {
            if (const ArrayObject *other = ArrayArg(c, i))
                out->items.insert(out->items.end(), other->items.begin(), other->items.end());
            else
                out->items.push_back(c.args[i]);
        }
        return Value(out);
    }

    // jb_mp_s: 0x100D1A20
    static Value ArraySlice(Call &c)
    {
        const ArrayObject *a = SelfArray(c);
        ArrayObject *out = c.vm.NewArray();
        if (!a)
            return Value(out);
        const uint32_t length = uint32_t(a->items.size());
        const uint32_t begin = FromEnd(NumberArg(c, 0, 0.0), length), end = FromEnd(NumberArg(c, 1, length), length);
        if (begin < end)
            out->items.assign(a->items.begin() + begin, a->items.begin() + end);
        return Value(out);
    }

    // jb_mp_s: 0x100D2670
    static Value ArraySplice(Call &c)
    {
        ArrayObject *a = SelfArray(c);
        if (!a || !c.Count())
            return Value();
        const uint32_t length = uint32_t(a->items.size());
        const uint32_t begin = FromEnd(c.vm.ToNumber(c.args[0]), length);
        const uint32_t count = Clamped(NumberArg(c, 1, length), length - begin);
        ArrayObject *removed = c.vm.NewArray();
        removed->items.assign(a->items.begin() + begin, a->items.begin() + begin + count);
        a->items.erase(a->items.begin() + begin, a->items.begin() + begin + count);
        if (c.Count() > 2)
            a->items.insert(a->items.begin() + begin, c.args.begin() + 2, c.args.end());
        return Value(removed);
    }

    enum SortFlags : int
    {
        CaseInsensitive = 1,
        Descending = 2,
        UniqueSort = 4,
        ReturnIndexedArray = 8,
        Numeric = 16,
    };

    static int CompareValues(Vm &vm, const Value &a, const Value &b, int flags)
    {
        int order = 0;
        if (flags & Numeric)
        {
            const double x = vm.ToNumber(a), y = vm.ToNumber(b);
            order = x < y ? -1 : x > y ? 1 : 0;
        }
        else
        {
            std::string x = vm.ToText(a), y = vm.ToText(b);
            if (flags & CaseInsensitive)
            {
                x = ToLower(x);
                y = ToLower(y);
            }
            order = x.compare(y);
        }
        return (flags & Descending) ? -order : order;
    }

    // A merge sort of our own: a script's compare function may be inconsistent, which std::sort does not survive.
    template <typename Less> static void MergeSort(std::vector<uint32_t> &order, Less less)
    {
        std::vector<uint32_t> other(order.size());
        for (size_t width = 1; width < order.size(); width *= 2)
        {
            for (size_t begin = 0; begin < order.size(); begin += 2 * width)
            {
                const size_t middle = std::min(begin + width, order.size()), end = std::min(begin + 2 * width, order.size());
                size_t a = begin, b = middle;
                for (size_t out = begin; out < end; out++)
                    other[out] = a < middle && (b >= end || !less(order[b], order[a])) ? order[a++] : order[b++];
            }
            order.swap(other);
        }
    }

    template <typename Compare> static Value SortWith(Call &c, ArrayObject *a, int flags, Compare compare)
    {
        const std::vector<Value> items = a->items;
        std::vector<uint32_t> order(items.size());
        std::iota(order.begin(), order.end(), 0u);
        const auto at = [&](uint32_t i) { return items[i].IsHole() ? Value() : items[i]; };
        MergeSort(order, [&](uint32_t x, uint32_t y) { return compare(at(x), at(y)) < 0; });
        if (flags & UniqueSort)
            for (size_t i = 1; i < order.size(); i++)
                if (compare(at(order[i - 1]), at(order[i])) == 0)
                    return Value(0);
        if (flags & ReturnIndexedArray)
        {
            ArrayObject *out = c.vm.NewArray();
            for (const uint32_t i : order)
                out->items.push_back(Value(i));
            return Value(out);
        }
        for (size_t i = 0; i < order.size(); i++)
            a->items[i] = items[order[i]];
        return Value(a);
    }

    static Value ArraySort(Call &c)
    {
        ArrayObject *a = SelfArray(c);
        if (!a)
            return Value();
        if (FunctionObject *f = FunctionArg(c, 0))
        {
            const int flags = c.vm.ToInt32(c.Arg(1));
            return SortWith(c, a, flags, [&](const Value &x, const Value &y) {
                const Value args[] = {x, y};
                const double order = c.vm.ToNumber(c.vm.CallFunction(f, Value(), args));
                return (flags & Descending) ? -order : order;
            });
        }
        const int flags = c.vm.ToInt32(c.Arg(0));
        return SortWith(c, a, flags,
                        [&](const Value &x, const Value &y) { return CompareValues(c.vm, x, y, flags); });
    }

    static Value ArraySortOn(Call &c)
    {
        ArrayObject *a = SelfArray(c);
        if (!a || !c.Count())
            return Value();
        std::vector<const Name *> fields;
        std::vector<int> flags;
        if (const ArrayObject *list = ArrayArg(c, 0))
            for (size_t i = 0; i < list->items.size(); i++)
                fields.push_back(c.vm.NameOf(list->At(i)));
        else
            fields.push_back(c.vm.NameOf(c.args[0]));
        const ArrayObject *perField = ArrayArg(c, 1);
        for (size_t i = 0; i < fields.size(); i++)
            flags.push_back(c.vm.ToInt32(perField ? perField->At(i) : c.Arg(1)));
        const int common = flags.empty() ? 0 : flags[0];
        return SortWith(c, a, common, [&](const Value &x, const Value &y) {
            for (size_t i = 0; i < fields.size(); i++)
                if (const int order = CompareValues(c.vm, c.vm.Get(x, fields[i]), c.vm.Get(y, fields[i]), flags[i]))
                    return order;
            return 0;
        });
    }

    // ---------------------------------------------------------------------- Number

    static Value NumberNew(Call &c)
    {
        const double d = c.Count() ? c.vm.ToNumber(c.args[0]) : 0.0;
        return c.constructing ? Value(c.vm.Make<BoxedObject>(c.vm.protos.number, Value(d))) : Value(d);
    }

    static Value StringNew(Call &c)
    {
        const Value s = c.vm.Str(c.Count() ? c.vm.ToText(c.args[0]) : "");
        return c.constructing ? Value(c.vm.Make<BoxedObject>(c.vm.protos.string, s)) : s;
    }

    // ---------------------------------------------------------------------- Date

    static double Now()
    {
        using namespace std::chrono;
        return double(duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
    }

    struct DateParts
    {
        double year = 1970, month = 0, day = 1, hours = 0, minutes = 0, seconds = 0, milliseconds = 0;
        int weekday = 0;
    };

    static double DaysFromCivil(double year, double month)
    {
        year += std::floor(month / 12.0);
        month = month - std::floor(month / 12.0) * 12.0;
        const double y = month < 2 ? year - 1 : year;
        const double era = std::floor(y / 400.0);
        const double yearOfEra = y - era * 400.0;
        const double shifted = std::fmod(month + 10.0, 12.0);
        const double dayOfYear = std::floor((153.0 * shifted + 2.0) / 5.0);
        return era * 146097.0 + yearOfEra * 365.0 + std::floor(yearOfEra / 4.0) - std::floor(yearOfEra / 100.0) +
               dayOfYear - 719468.0;
    }

    static double TimeOf(const DateParts &p)
    {
        return (DaysFromCivil(p.year, p.month) + p.day - 1.0) * 86400000.0 + p.hours * 3600000.0 + p.minutes * 60000.0 +
               p.seconds * 1000.0 + p.milliseconds;
    }

    static DateParts PartsOf(double time)
    {
        DateParts p;
        const double days = std::floor(time / 86400000.0);
        double rest = time - days * 86400000.0;
        p.hours = std::floor(rest / 3600000.0);
        rest -= p.hours * 3600000.0;
        p.minutes = std::floor(rest / 60000.0);
        rest -= p.minutes * 60000.0;
        p.seconds = std::floor(rest / 1000.0);
        p.milliseconds = rest - p.seconds * 1000.0;
        p.weekday = int(std::fmod(std::fmod(days + 4.0, 7.0) + 7.0, 7.0));
        const double z = days + 719468.0;
        const double era = std::floor(z / 146097.0);
        const double dayOfEra = z - era * 146097.0;
        const double yearOfEra = std::floor(
            (dayOfEra - std::floor(dayOfEra / 1460.0) + std::floor(dayOfEra / 36524.0) - std::floor(dayOfEra / 146096.0)) /
            365.0);
        const double dayOfYear = dayOfEra - (365.0 * yearOfEra + std::floor(yearOfEra / 4.0) - std::floor(yearOfEra / 100.0));
        const double shifted = std::floor((5.0 * dayOfYear + 2.0) / 153.0);
        p.day = dayOfYear - std::floor((153.0 * shifted + 2.0) / 5.0) + 1.0;
        p.month = std::fmod(shifted + 2.0, 12.0);
        p.year = yearOfEra + era * 400.0 + (p.month < 2 ? 1.0 : 0.0);
        return p;
    }

    // Local time minus UTC, in milliseconds.
    static double ZoneOffset(double utc)
    {
        const std::time_t seconds = std::time_t(std::floor(utc / 1000.0));
        std::tm local{};
#ifdef _WIN32
        if (localtime_s(&local, &seconds))
            return 0.0;
#else
        if (!localtime_r(&seconds, &local))
            return 0.0;
#endif
        DateParts p;
        p.year = local.tm_year + 1900;
        p.month = local.tm_mon;
        p.day = local.tm_mday;
        p.hours = local.tm_hour;
        p.minutes = local.tm_min;
        p.seconds = local.tm_sec;
        return TimeOf(p) - std::floor(utc / 1000.0) * 1000.0;
    }

    static DateObject *SelfDate(Call &c)
    {
        Object *o = SelfObject(c);
        return o && o->type == ObjectType::Date ? static_cast<DateObject *>(o) : nullptr;
    }

    static Value DateNew(Call &c)
    {
        DateObject *d = c.constructing ? SelfDate(c) : nullptr;
        if (!d)
            return c.vm.Str(NumberToText(Now()));
        if (!c.Count())
            d->time = Now();
        else if (c.Count() == 1)
            d->time = c.vm.ToNumber(c.args[0]);
        else
        {
            DateParts p;
            p.year = c.vm.ToNumber(c.args[0]);
            if (p.year >= 0 && p.year < 100)
                p.year += 1900;
            p.month = c.vm.ToNumber(c.args[1]);
            p.day = NumberArg(c, 2, 1);
            p.hours = NumberArg(c, 3, 0);
            p.minutes = NumberArg(c, 4, 0);
            p.seconds = NumberArg(c, 5, 0);
            p.milliseconds = NumberArg(c, 6, 0);
            const double local = TimeOf(p);
            d->time = local - ZoneOffset(local);
        }
        return Value();
    }

    template <double (*Pick)(const DateParts &), bool Utc> static Value DateGet(Call &c)
    {
        const DateObject *d = SelfDate(c);
        if (!d || !std::isfinite(d->time))
            return Value(NaN);
        return Value(Pick(PartsOf(Utc ? d->time : d->time + ZoneOffset(d->time))));
    }

    template <double DateParts::*First, double DateParts::*Second, double DateParts::*Third, bool Utc>
    static Value DateSet(Call &c)
    {
        DateObject *d = SelfDate(c);
        if (!d)
            return Value(NaN);
        const double offset = Utc ? 0.0 : ZoneOffset(d->time);
        DateParts p = PartsOf(d->time + offset);
        p.*First = std::trunc(NumberArg(c, 0, p.*First));
        if (c.Has(1))
            p.*Second = std::trunc(c.vm.ToNumber(c.args[1]));
        if (c.Has(2))
            p.*Third = std::trunc(c.vm.ToNumber(c.args[2]));
        d->time = TimeOf(p) - offset;
        return Value(d->time);
    }

    static double YearOf(const DateParts &p) { return p.year; }
    static double ShortYearOf(const DateParts &p) { return p.year - 1900; }
    static double MonthOf(const DateParts &p) { return p.month; }
    static double DayOf(const DateParts &p) { return p.day; }
    static double WeekdayOf(const DateParts &p) { return p.weekday; }
    static double HoursOf(const DateParts &p) { return p.hours; }
    static double MinutesOf(const DateParts &p) { return p.minutes; }
    static double SecondsOf(const DateParts &p) { return p.seconds; }
    static double MillisecondsOf(const DateParts &p) { return p.milliseconds; }

    template <bool Utc> static void DefineDateParts(Vm &vm, Object *date, const char *zone)
    {
        const auto name = [zone](const char *verb, const char *part) { return std::string(verb) + zone + part; };
        const auto method = [&](const std::string &text, NativeFn fn) { vm.DefineMethod(date, text.c_str(), fn); };
        method(name("get", "FullYear"), DateGet<YearOf, Utc>);
        method(name("get", "Year"), DateGet<ShortYearOf, Utc>);
        method(name("get", "Month"), DateGet<MonthOf, Utc>);
        method(name("get", "Date"), DateGet<DayOf, Utc>);
        method(name("get", "Day"), DateGet<WeekdayOf, Utc>);
        method(name("get", "Hours"), DateGet<HoursOf, Utc>);
        method(name("get", "Minutes"), DateGet<MinutesOf, Utc>);
        method(name("get", "Seconds"), DateGet<SecondsOf, Utc>);
        method(name("get", "Milliseconds"), DateGet<MillisecondsOf, Utc>);
        method(name("set", "FullYear"), DateSet<&DateParts::year, &DateParts::month, &DateParts::day, Utc>);
        method(name("set", "Month"), DateSet<&DateParts::month, &DateParts::day, &DateParts::day, Utc>);
        method(name("set", "Date"), DateSet<&DateParts::day, &DateParts::day, &DateParts::day, Utc>);
        method(name("set", "Hours"), DateSet<&DateParts::hours, &DateParts::minutes, &DateParts::seconds, Utc>);
        method(name("set", "Minutes"),
               DateSet<&DateParts::minutes, &DateParts::seconds, &DateParts::milliseconds, Utc>);
        method(name("set", "Seconds"),
               DateSet<&DateParts::seconds, &DateParts::milliseconds, &DateParts::milliseconds, Utc>);
        method(name("set", "Milliseconds"),
               DateSet<&DateParts::milliseconds, &DateParts::milliseconds, &DateParts::milliseconds, Utc>);
    }

    static Value DateToString(Call &c)
    {
        const DateObject *d = SelfDate(c);
        if (!d || !std::isfinite(d->time))
            return c.vm.Str("Invalid Date");
        static const char *const days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
        static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                             "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        const double offset = ZoneOffset(d->time);
        const DateParts p = PartsOf(d->time + offset);
        const int zone = int(offset / 60000.0);
        char text[96];
        std::snprintf(text, sizeof(text), "%s %s %2d %02d:%02d:%02d GMT%+03d%02d %d", days[p.weekday],
                      months[int(p.month)], int(p.day), int(p.hours), int(p.minutes), int(p.seconds), zone / 60,
                      std::abs(zone % 60), int(p.year));
        return c.vm.Str(text);
    }

    // ----------------------------------------------------------------------

    void Vm::DefineTextAndNumbers()
    {
        Object *g = global_;

        protos.string = NewObject();
        FunctionObject *string = DefineClass(g, "String", StringNew, protos.string);
        DefineMethod(string, "fromCharCode", [](Call &c) {
            std::string text;
            for (const Value &v : c.args)
                AppendUtf8(text, uint32_t(c.vm.ToInt32(v)) & 0xFFFF);
            return c.vm.Str(std::move(text));
        });
        DefineMethod(protos.string, "toString", [](Call &c) { return c.vm.Str(SelfText(c).text); });
        DefineMethod(protos.string, "valueOf", [](Call &c) { return Unbox(c.self); });
        DefineMethod(protos.string, "toUpperCase", [](Call &c) { return c.vm.Str(ToUpper(SelfText(c).text)); });
        DefineMethod(protos.string, "toLowerCase", [](Call &c) { return c.vm.Str(ToLower(SelfText(c).text)); });
        DefineMethod(protos.string, "charAt", [](Call &c) {
            const double at = std::trunc(NumberArg(c, 0, 0.0));
            return c.vm.Str(at >= 0 && at < 4294967295.0 ? SelfText(c).Slice(uint32_t(at), uint32_t(at) + 1) : "");
        });
        DefineMethod(protos.string, "charCodeAt", [](Call &c) {
            const double at = std::trunc(NumberArg(c, 0, 0.0));
            const std::string one = at >= 0 && at < 4294967295.0 ? SelfText(c).Slice(uint32_t(at), uint32_t(at) + 1) : "";
            size_t position = 0;
            return one.empty() ? Value(NaN) : Value(NextUtf8(one, position));
        });
        DefineMethod(protos.string, "concat", [](Call &c) {
            std::string text = SelfText(c).text;
            for (const Value &v : c.args)
                text += c.vm.ToText(v);
            return c.vm.Str(std::move(text));
        });
        DefineMethod(protos.string, "indexOf", StringIndexOf);
        DefineMethod(protos.string, "lastIndexOf", StringLastIndexOf);
        DefineMethod(protos.string, "split", StringSplit);
        DefineMethod(protos.string, "substring", Substring);
        DefineMethod(protos.string, "substr", Substr);
        DefineMethod(protos.string, "slice", StringSlice);

        protos.number = NewObject();
        FunctionObject *number = DefineClass(g, "Number", NumberNew, protos.number);
        Define(number, "MAX_VALUE", Value(std::numeric_limits<double>::max()), Builtin | ReadOnly);
        Define(number, "MIN_VALUE", Value(std::numeric_limits<double>::denorm_min()), Builtin | ReadOnly);
        Define(number, "NaN", Value(NaN), Builtin | ReadOnly);
        Define(number, "NEGATIVE_INFINITY", Value(-Infinity), Builtin | ReadOnly);
        Define(number, "POSITIVE_INFINITY", Value(Infinity), Builtin | ReadOnly);
        DefineMethod(protos.number, "toString", [](Call &c) {
            return c.vm.Str(NumberToText(c.vm.ToNumber(Unbox(c.self)), c.Has(0) ? c.vm.ToInt32(c.args[0]) : 10));
        });
        DefineMethod(protos.number, "valueOf", [](Call &c) { return Unbox(c.self); });

        protos.array = NewObject();
        FunctionObject *array = DefineClass(g, "Array", ArrayNew, protos.array, [](Vm &vm, Object *proto) -> Object * {
            return vm.Make<ArrayObject>(proto);
        });
        Define(array, "CASEINSENSITIVE", Value(int(CaseInsensitive)), Builtin | ReadOnly);
        Define(array, "DESCENDING", Value(int(Descending)), Builtin | ReadOnly);
        Define(array, "UNIQUESORT", Value(int(UniqueSort)), Builtin | ReadOnly);
        Define(array, "RETURNINDEXEDARRAY", Value(int(ReturnIndexedArray)), Builtin | ReadOnly);
        Define(array, "NUMERIC", Value(int(Numeric)), Builtin | ReadOnly);
        DefineMethod(protos.array, "push", ArrayPush);
        DefineMethod(protos.array, "pop", ArrayPop);
        DefineMethod(protos.array, "shift", ArrayShift);
        DefineMethod(protos.array, "unshift", ArrayUnshift);
        DefineMethod(protos.array, "join", ArrayJoin);
        const NativeFn arrayText = [](Call &c) {
            const ArrayObject *a = SelfArray(c);
            return a ? c.vm.Str(Join(c.vm, a, ",", 0)) : Value();
        };
        DefineMethod(protos.array, "toString", arrayText);
        DefineMethod(protos.array, "valueOf", arrayText);
        DefineMethod(protos.array, "concat", ArrayConcat);
        DefineMethod(protos.array, "slice", ArraySlice);
        DefineMethod(protos.array, "splice", ArraySplice);
        DefineMethod(protos.array, "sort", ArraySort);
        DefineMethod(protos.array, "sortOn", ArraySortOn);
        DefineMethod(protos.array, "reverse", [](Call &c) {
            if (ArrayObject *a = SelfArray(c))
                std::reverse(a->items.begin(), a->items.end());
            return c.self;
        });

        protos.date = NewObject();
        FunctionObject *date = DefineClass(g, "Date", DateNew, protos.date, [](Vm &vm, Object *proto) -> Object * {
            return vm.Make<DateObject>(proto);
        });
        DefineMethod(date, "UTC", [](Call &c) {
            DateParts p;
            p.year = NumberArg(c, 0, 1970);
            if (p.year >= 0 && p.year < 100)
                p.year += 1900;
            p.month = NumberArg(c, 1, 0);
            p.day = NumberArg(c, 2, 1);
            p.hours = NumberArg(c, 3, 0);
            p.minutes = NumberArg(c, 4, 0);
            p.seconds = NumberArg(c, 5, 0);
            p.milliseconds = NumberArg(c, 6, 0);
            return Value(TimeOf(p));
        });
        DefineDateParts<false>(*this, protos.date, "");
        DefineDateParts<true>(*this, protos.date, "UTC");
        DefineMethod(protos.date, "getTime", [](Call &c) {
            const DateObject *d = SelfDate(c);
            return Value(d ? d->time : NaN);
        });
        DefineMethod(protos.date, "valueOf", [](Call &c) {
            const DateObject *d = SelfDate(c);
            return Value(d ? d->time : NaN);
        });
        DefineMethod(protos.date, "setTime", [](Call &c) {
            DateObject *d = SelfDate(c);
            if (d)
                d->time = NumberArg(c, 0, NaN);
            return Value(d ? d->time : NaN);
        });
        DefineMethod(protos.date, "setYear", [](Call &c) {
            DateObject *d = SelfDate(c);
            if (!d)
                return Value(NaN);
            const double offset = ZoneOffset(d->time);
            DateParts p = PartsOf(d->time + offset);
            p.year = NumberArg(c, 0, p.year);
            if (p.year >= 0 && p.year < 100)
                p.year += 1900;
            d->time = TimeOf(p) - offset;
            return Value(d->time);
        });
        DefineMethod(protos.date, "getTimezoneOffset", [](Call &c) {
            const DateObject *d = SelfDate(c);
            return Value(d ? -ZoneOffset(d->time) / 60000.0 : NaN);
        });
        DefineMethod(protos.date, "toString", DateToString);
    }
}
