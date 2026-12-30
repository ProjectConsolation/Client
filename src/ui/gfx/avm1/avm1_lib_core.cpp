// Object, Function, Boolean, Math, Error, AsBroadcaster, the global functions and the timers.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>

#include "avm1_lib.h"

namespace gfx::avm1
{
    constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
    constexpr double Infinity = std::numeric_limits<double>::infinity();

    FunctionObject *FunctionArg(const Call &c, size_t i)
    {
        const Value v = c.Arg(i);
        return v.IsObject() && v.o->type == ObjectType::Function ? static_cast<FunctionObject *>(v.o) : nullptr;
    }

    ArrayObject *ArrayArg(const Call &c, size_t i)
    {
        const Value v = c.Arg(i);
        return v.IsObject() && v.o->type == ObjectType::Array ? static_cast<ArrayObject *>(v.o) : nullptr;
    }

    double NumberArg(Call &c, size_t i, double otherwise)
    {
        return c.Has(i) ? c.vm.ToNumber(c.args[i]) : otherwise;
    }

    static Value TypeText(Vm &vm, Object *o)
    {
        if (o && o->type == ObjectType::Node)
        {
            const NodeObject *clip = static_cast<NodeObject *>(o);
            return vm.Str(clip->node ? vm.PathOf(clip->node) : clip->path);
        }
        return vm.Str(o && o->type == ObjectType::Function ? "[type Function]" : "[object Object]");
    }

    static Value ObjectNew(Call &c)
    {
        if (c.Has(0) && !c.Arg(0).IsNullish())
            return Value(c.vm.ToObject(c.Arg(0)));
        return c.constructing ? Value() : Value(c.vm.NewObject());
    }

    static Value AddProperty(Call &c)
    {
        Object *o = SelfObject(c);
        const Name *name = c.vm.NameOf(c.Arg(0));
        FunctionObject *getter = FunctionArg(c, 1);
        if (!o || !getter || name->text.empty())
            return Value(false);
        Property *p = o->properties.Find(name);
        if (!p)
            p = &o->properties.Add(name);
        p->accessor = true;
        p->getter = getter;
        p->setter = FunctionArg(c, 2);
        return Value(true);
    }

    static Value HasOwnProperty(Call &c)
    {
        Object *o = SelfObject(c);
        if (!o)
            return Value(false);
        const Name *name = c.vm.NameOf(c.Arg(0));
        Value ignored;
        return Value(o->properties.Find(name) != nullptr || o->GetOwn(c.vm, name, ignored));
    }

    static Value IsPropertyEnumerable(Call &c)
    {
        Object *o = SelfObject(c);
        const Property *p = o ? o->properties.Find(c.vm.NameOf(c.Arg(0))) : nullptr;
        return Value(p && !(p->flags & DontEnum));
    }

    static Value IsPrototypeOf(Call &c)
    {
        const Object *self = SelfObject(c);
        int depth = 0;
        const Value v = c.Arg(0);
        for (const Object *at = v.IsObject() ? c.vm.Live(v.o)->proto : nullptr; at && depth < 256; at = at->proto, depth++)
            if (at == self)
                return Value(true);
        return Value(false);
    }

    // jb_mp_s: 0x100B52C0
    static Value RegisterClassFn(Call &c)
    {
        const Value f = c.Arg(1);
        if (c.Count() < 2 || (!FunctionArg(c, 1) && f.kind != Kind::Null))
        {
            c.vm.Report("registerclass", "Object.registerClass(%s, ...): the second parameter should be a function or null",
                        c.vm.Describe(c.Arg(0)).c_str());
            return Value(false);
        }
        c.vm.RegisterClass(c.vm.ToText(c.Arg(0)), FunctionArg(c, 1));
        return Value(true);
    }

    // jb_mp_s: 0x100CAE20, 0x100CB0F0
    static Value FunctionApply(Call &c, bool array)
    {
        if (!c.self.IsObject() || c.self.o->type != ObjectType::Function)
            return Value();
        std::vector<Value> args;
        if (!array)
            args.assign(c.args.begin() + std::min<size_t>(1, c.Count()), c.args.end());
        else if (const ArrayObject *list = ArrayArg(c, 1))
            for (size_t i = 0; i < list->items.size(); i++)
                args.push_back(list->At(i));
        return c.vm.CallFunction(static_cast<FunctionObject *>(c.self.o), c.Arg(0), args);
    }

    // ASSetPropFlags(object, names, set, clear): names is null for all, a comma list or an array.
    // jb_mp_s: 0x10075B60
    static Value SetPropFlags(Call &c)
    {
        const Value target = c.Arg(0);
        if (!target.IsObject())
            return Value();
        Object *o = c.vm.Live(target.o);
        const uint8_t set = uint8_t(c.vm.ToInt32(c.Arg(2)) & 7);
        const uint8_t clear = uint8_t(c.vm.ToInt32(c.Arg(3)) & 7);
        const auto change = [&](Property &p) { p.flags = uint8_t((p.flags & ~clear) | set); };
        const Value which = c.Arg(1);
        if (!which.IsString() && !which.IsObject() && which.kind != Kind::Null)
            return Value();
        if (which.IsNullish())
        {
            for (Property &p : o->properties.All())
                change(p);
            return Value();
        }
        std::vector<const Name *> names;
        if (const ArrayObject *list = ArrayArg(c, 1))
            for (size_t i = 0; i < list->items.size(); i++)
                names.push_back(c.vm.NameOf(list->At(i)));
        else
        {
            const std::string text = c.vm.ToText(which);
            for (size_t at = 0; at <= text.size();)
            {
                const size_t end = std::min(text.find(',', at), text.size());
                names.push_back(c.vm.Intern(std::string_view(text).substr(at, end - at)));
                at = end + 1;
            }
        }
        for (const Name *name : names)
            if (Property *p = o->properties.Find(name))
                change(*p);
        return Value();
    }

    static Value ParseInt(Call &c)
    {
        const std::string text = c.vm.ToText(c.Arg(0));
        size_t at = 0;
        while (at < text.size() && (text[at] == ' ' || (text[at] >= '\t' && text[at] <= '\r')))
            at++;
        const bool negative = at < text.size() && text[at] == '-';
        if (at < text.size() && (text[at] == '-' || text[at] == '+'))
            at++;
        int radix = c.Has(1) ? c.vm.ToInt32(c.Arg(1)) : 0;
        const bool hex = text.compare(at, 2, "0x") == 0 || text.compare(at, 2, "0X") == 0;
        if (hex && (radix == 0 || radix == 16))
        {
            at += 2;
            radix = 16;
        }
        else if (radix == 0)
            radix = at + 1 < text.size() && text[at] == '0' && text.find_first_not_of("01234567", at) == std::string::npos
                        ? 8
                        : 10;
        if (radix < 2 || radix > 36)
            return Value(NaN);
        double value = 0.0;
        bool any = false;
        for (; at < text.size(); at++)
        {
            const char ch = text[at];
            const int digit = ch >= '0' && ch <= '9'   ? ch - '0'
                              : ch >= 'a' && ch <= 'z' ? ch - 'a' + 10
                              : ch >= 'A' && ch <= 'Z' ? ch - 'A' + 10
                                                       : 99;
            if (digit >= radix)
                break;
            value = value * radix + digit;
            any = true;
        }
        return Value(any ? (negative ? -value : value) : NaN);
    }

    static Value ParseFloat(Call &c)
    {
        const std::string text = c.vm.ToText(c.Arg(0));
        const size_t first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos)
            return Value(NaN);
        const size_t end = text.find_first_not_of("0123456789+-.eE", first);
        const std::string number = text.substr(first, end == std::string::npos ? end : end - first);
        char *stopped = nullptr;
        const double d = std::strtod(number.c_str(), &stopped);
        return Value(stopped == number.c_str() ? NaN : d);
    }

    static std::string Escape(std::string_view text)
    {
        static const char hex[] = "0123456789ABCDEF";
        std::string out;
        for (const char c : text)
        {
            if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
                out += c;
            else
            {
                out += '%';
                out += hex[uint8_t(c) >> 4];
                out += hex[uint8_t(c) & 15];
            }
        }
        return out;
    }

    static int HexDigit(char c)
    {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    }

    static std::string Unescape(std::string_view text)
    {
        std::string out;
        for (size_t i = 0; i < text.size(); i++)
        {
            if (text[i] == '%' && i + 2 < text.size() && HexDigit(text[i + 1]) >= 0 && HexDigit(text[i + 2]) >= 0)
            {
                out += char(HexDigit(text[i + 1]) * 16 + HexDigit(text[i + 2]));
                i += 2;
            }
            else
                out += text[i] == '+' ? ' ' : text[i];
        }
        return out;
    }

    static std::string UnescapeHtml(std::string text)
    {
        static const std::pair<const char *, const char *> entities[] = {
            {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&nbsp;", " "}, {"&amp;", "&"}};
        for (const auto &[entity, plain] : entities)
            for (size_t at = 0; (at = text.find(entity, at)) != std::string::npos; at++)
                text.replace(at, std::char_traits<char>::length(entity), plain);
        return text;
    }

    // setInterval(function, ms, ...) and setInterval(object, "method", ms, ...).
    static Value StartTimer(Call &c, bool repeat)
    {
        if (FunctionObject *f = FunctionArg(c, 0))
        {
            if (c.Count() < 2)
                return Value();
            return Value(c.vm.AddTimer(f, Value(), nullptr, c.vm.ToNumber(c.args[1]), repeat, c.args.subspan(2)));
        }
        const Value target = c.Arg(0);
        if (!target.IsObject() || c.Count() < 3)
        {
            c.vm.Report("badtimer", "setInterval without a function to call");
            return Value();
        }
        return Value(c.vm.AddTimer(nullptr, target, c.vm.NameOf(c.args[1]), c.vm.ToNumber(c.args[2]), repeat,
                                   c.args.subspan(3)));
    }

    static Value StopTimer(Call &c)
    {
        const double id = c.vm.ToNumber(c.Arg(0));
        if (id > 0)
            c.vm.RemoveTimer(uint32_t(id));
        return Value();
    }

    // ---------------------------------------------------------------------- AsBroadcaster

    static ArrayObject *Listeners(Vm &vm, Object *o, bool make)
    {
        Property *p = o->properties.Find(vm.names.listeners);
        if (p && p->value.IsObject() && p->value.o->type == ObjectType::Array)
            return static_cast<ArrayObject *>(p->value.o);
        if (!make)
            return nullptr;
        ArrayObject *list = vm.NewArray();
        vm.Define(o, "_listeners", Value(list), DontEnum);
        return list;
    }

    static bool RemoveListenerFrom(Vm &vm, ArrayObject *list, const Value &listener)
    {
        for (size_t i = 0; i < list->items.size(); i++)
        {
            if (vm.LooselyEqual(list->items[i], listener))
            {
                list->items.erase(list->items.begin() + ptrdiff_t(i));
                return true;
            }
        }
        return false;
    }

    Value AddListener(Call &c)
    {
        Object *o = SelfObject(c);
        if (!o || !c.Arg(0).IsObject())
            return Value(false);
        ArrayObject *list = Listeners(c.vm, o, true);
        RemoveListenerFrom(c.vm, list, c.Arg(0));
        list->items.push_back(c.Arg(0));
        return Value(true);
    }

    Value RemoveListener(Call &c)
    {
        Object *o = SelfObject(c);
        ArrayObject *list = o ? Listeners(c.vm, o, false) : nullptr;
        return Value(list && RemoveListenerFrom(c.vm, list, c.Arg(0)));
    }

    static Value BroadcastMessage(Call &c)
    {
        Object *o = SelfObject(c);
        const ArrayObject *list = o ? Listeners(c.vm, o, false) : nullptr;
        if (!list || c.Count() < 1)
            return Value();
        const Name *event = c.vm.NameOf(c.args[0]);
        const std::vector<Value> listeners = list->items;
        for (const Value &listener : listeners)
            if (listener.IsObject())
                c.vm.CallMember(listener.o, event, c.args.subspan(1));
        return Value(!listeners.empty());
    }

    void MakeBroadcaster(Vm &vm, Object *o)
    {
        vm.DefineMethod(o, "addListener", AddListener);
        vm.DefineMethod(o, "removeListener", RemoveListener);
        vm.DefineMethod(o, "broadcastMessage", BroadcastMessage);
        Listeners(vm, o, true);
    }

    // ---------------------------------------------------------------------- Math

    template <double (*F)(double)> static Value MathOf(Call &c) { return Value(F(c.vm.ToNumber(c.Arg(0)))); }
    static double Round(double d) { return std::floor(d + 0.5); }

    // Two numbers, never more. When one is NaN the second one is the answer. jb_mp_s: 0x10073450, 0x10073380
    static Value MathMin(Call &c)
    {
        const double a = c.vm.ToNumber(c.Arg(0)), b = c.vm.ToNumber(c.Arg(1));
        return Value(b > a ? a : b);
    }

    static Value MathMax(Call &c)
    {
        const double a = c.vm.ToNumber(c.Arg(0)), b = c.vm.ToNumber(c.Arg(1));
        return Value(a > b ? a : b);
    }

    // ----------------------------------------------------------------------

    void Vm::DefineCore()
    {
        Object *g = global_;
        Define(g, "NaN", Value(NaN));
        Define(g, "Infinity", Value(Infinity));

        FunctionObject *object = DefineClass(g, "Object", ObjectNew, protos.object);
        DefineMethod(object, "registerClass", RegisterClassFn);
        DefineMethod(protos.object, "addProperty", AddProperty);
        DefineMethod(protos.object, "hasOwnProperty", HasOwnProperty);
        DefineMethod(protos.object, "isPropertyEnumerable", IsPropertyEnumerable);
        DefineMethod(protos.object, "isPrototypeOf", IsPrototypeOf);
        DefineMethod(protos.object, "toString", [](Call &c) { return TypeText(c.vm, SelfObject(c)); });
        DefineMethod(protos.object, "valueOf", [](Call &c) { return c.self; });
        DefineMethod(protos.object, "watch", [](Call &c) {
            c.vm.Missing("Object.watch");
            return Value(false);
        });
        DefineMethod(protos.object, "unwatch", [](Call &c) {
            c.vm.Missing("Object.unwatch");
            return Value(false);
        });

        DefineClass(g, "Function", [](Call &) { return Value(); }, protos.function);
        DefineMethod(protos.function, "call", [](Call &c) { return FunctionApply(c, false); });
        DefineMethod(protos.function, "apply", [](Call &c) { return FunctionApply(c, true); });

        protos.boolean = NewObject();
        DefineClass(g, "Boolean", [](Call &c) {
            const Value b = c.Count() ? Value(c.vm.ToBoolean(c.args[0])) : Value();
            return c.constructing ? Value(c.vm.Make<BoxedObject>(c.vm.protos.boolean, Value(c.vm.ToBoolean(b)))) : b;
        }, protos.boolean);
        DefineMethod(protos.boolean, "toString", [](Call &c) { return c.vm.Str(c.vm.ToBoolean(Unbox(c.self)) ? "true" : "false"); });
        DefineMethod(protos.boolean, "valueOf", [](Call &c) { return Unbox(c.self); });

        protos.error = NewObject();
        DefineClass(g, "Error", [](Call &c) {
            if (Object *o = c.constructing ? SelfObject(c) : nullptr)
                if (c.Has(0))
                    c.vm.Set(o, c.vm.names.message, c.vm.Str(c.vm.ToText(c.args[0])));
            return Value();
        }, protos.error);
        Define(protos.error, "message", Str("Error"));
        Define(protos.error, "name", Str("Error"));
        DefineMethod(protos.error, "toString", [](Call &c) { return c.vm.Get(c.self, c.vm.names.message); });

        FunctionObject *broadcaster = DefineClass(g, "AsBroadcaster", [](Call &) { return Value(); }, NewObject());
        DefineMethod(broadcaster, "initialize", [](Call &c) {
            const Value o = c.Arg(0);
            if (o.IsObject())
                MakeBroadcaster(c.vm, c.vm.Live(o.o));
            return Value();
        });
        DefineMethod(broadcaster, "addListener", AddListener);
        DefineMethod(broadcaster, "removeListener", RemoveListener);
        DefineMethod(broadcaster, "broadcastMessage", BroadcastMessage);

        Object *math = NewObject();
        Define(g, "Math", Value(math));
        Define(math, "PI", Value(std::numbers::pi), Builtin | ReadOnly);
        Define(math, "E", Value(std::numbers::e), Builtin | ReadOnly);
        Define(math, "LN2", Value(std::numbers::ln2), Builtin | ReadOnly);
        Define(math, "LN10", Value(std::numbers::ln10), Builtin | ReadOnly);
        Define(math, "LOG2E", Value(std::numbers::log2e), Builtin | ReadOnly);
        Define(math, "LOG10E", Value(std::numbers::log10e), Builtin | ReadOnly);
        Define(math, "SQRT2", Value(std::numbers::sqrt2), Builtin | ReadOnly);
        Define(math, "SQRT1_2", Value(std::numbers::sqrt2 / 2.0), Builtin | ReadOnly);
        DefineMethod(math, "abs", MathOf<std::fabs>);
        DefineMethod(math, "acos", MathOf<std::acos>);
        DefineMethod(math, "asin", MathOf<std::asin>);
        DefineMethod(math, "atan", MathOf<std::atan>);
        DefineMethod(math, "ceil", MathOf<std::ceil>);
        DefineMethod(math, "cos", MathOf<std::cos>);
        DefineMethod(math, "exp", MathOf<std::exp>);
        DefineMethod(math, "floor", MathOf<std::floor>);
        DefineMethod(math, "log", MathOf<std::log>);
        DefineMethod(math, "round", MathOf<Round>);
        DefineMethod(math, "sin", MathOf<std::sin>);
        DefineMethod(math, "sqrt", MathOf<std::sqrt>);
        DefineMethod(math, "tan", MathOf<std::tan>);
        DefineMethod(math, "min", MathMin);
        DefineMethod(math, "max", MathMax);
        DefineMethod(math, "atan2", [](Call &c) {
            return Value(std::atan2(c.vm.ToNumber(c.Arg(0)), c.vm.ToNumber(c.Arg(1))));
        });
        DefineMethod(math, "pow", [](Call &c) {
            return Value(std::pow(c.vm.ToNumber(c.Arg(0)), c.vm.ToNumber(c.Arg(1))));
        });
        DefineMethod(math, "random", [](Call &) { return Value(NextRandom() / 4294967295.0); }); // jb_mp_s: 0x100735E0

        DefineMethod(g, "ASSetPropFlags", SetPropFlags);
        DefineMethod(g, "ASnative", [](Call &c) {
            c.vm.Missing("ASnative");
            return Value();
        });
        DefineMethod(g, "isNaN", [](Call &c) { return Value(bool(std::isnan(c.vm.ToNumber(c.Arg(0))))); });
        DefineMethod(g, "isFinite", [](Call &c) { return Value(bool(std::isfinite(c.vm.ToNumber(c.Arg(0))))); });
        DefineMethod(g, "parseInt", ParseInt);
        DefineMethod(g, "parseFloat", ParseFloat);
        DefineMethod(g, "escape", [](Call &c) { return c.vm.Str(Escape(c.vm.ToText(c.Arg(0)))); });
        DefineMethod(g, "unescape", [](Call &c) { return c.vm.Str(Unescape(c.vm.ToText(c.Arg(0)))); });
        DefineMethod(g, "escapeSpecialHTML", [](Call &c) { return c.vm.Str(EscapeHtml(c.vm.ToText(c.Arg(0)))); });
        DefineMethod(g, "unescapeSpecialHTML", [](Call &c) { return c.vm.Str(UnescapeHtml(c.vm.ToText(c.Arg(0)))); });
        DefineMethod(g, "setInterval", [](Call &c) { return StartTimer(c, true); });
        DefineMethod(g, "setTimeout", [](Call &c) { return StartTimer(c, false); });
        DefineMethod(g, "clearInterval", StopTimer);
        DefineMethod(g, "clearTimeout", StopTimer);
        DefineMethod(g, "updateAfterEvent", [](Call &) { return Value(); });
        DefineMethod(g, "trace", [](Call &c) {
            c.vm.GetHost().Trace(c.vm.ToText(c.Arg(0)));
            return Value();
        });
        DefineMethod(g, "getTimer", [](Call &c) { return Value(std::floor(c.vm.GetHost().Milliseconds())); });
        DefineMethod(g, "getVersion", [](Call &c) { return c.vm.Str("WIN 8,0,0,0"); });
    }
}
