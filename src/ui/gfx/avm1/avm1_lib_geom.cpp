// flash.geom, flash.display.BitmapData and Color.

#include <algorithm>
#include <cmath>

#include "avm1_lib.h"

namespace gfx::avm1
{
    static double Field(Vm &vm, Object *o, const char *name) { return vm.ToNumber(vm.Get(o, name)); }

    // ---------------------------------------------------------------------- Point

    Object *NewPoint(Vm &vm, double x, double y)
    {
        Object *o = vm.Make<Object>(vm.protos.point);
        vm.Set(o, vm.names.x, Value(x));
        vm.Set(o, vm.names.y, Value(y));
        return o;
    }

    static Value PointNew(Call &c)
    {
        if (Object *o = c.constructing ? SelfObject(c) : nullptr)
        {
            c.vm.Set(o, c.vm.names.x, c.Count() ? c.args[0] : Value(0));
            c.vm.Set(o, c.vm.names.y, c.Count() ? c.Arg(1) : Value(0));
        }
        return Value();
    }

    static Value PointAdd(Call &c, double sign)
    {
        Object *a = SelfObject(c), *b = c.Arg(0).AsObject();
        if (!a || !b)
            return Value();
        return Value(NewPoint(c.vm, Field(c.vm, a, "x") + sign * Field(c.vm, b, "x"),
                              Field(c.vm, a, "y") + sign * Field(c.vm, b, "y")));
    }

    // ---------------------------------------------------------------------- Rectangle

    struct Box
    {
        double x = 0, y = 0, width = 0, height = 0;
        double Right() const { return x + width; }
        double Bottom() const { return y + height; }
        bool Empty() const { return !(width > 0 && height > 0); }
    };

    static Box ReadBox(Vm &vm, Object *o)
    {
        return o ? Box{Field(vm, o, "x"), Field(vm, o, "y"), Field(vm, o, "width"), Field(vm, o, "height")} : Box{};
    }

    static void WriteBox(Vm &vm, Object *o, const Box &b)
    {
        vm.Set(o, vm.names.x, Value(b.x));
        vm.Set(o, vm.names.y, Value(b.y));
        vm.Set(o, vm.names.width, Value(b.width));
        vm.Set(o, vm.names.height, Value(b.height));
    }

    Object *NewRectangle(Vm &vm, double x, double y, double width, double height)
    {
        Object *o = vm.Make<Object>(vm.protos.rectangle);
        WriteBox(vm, o, {x, y, width, height});
        return o;
    }

    static Value RectangleOf(Vm &vm, const Box &b) { return Value(NewRectangle(vm, b.x, b.y, b.width, b.height)); }

    static Value RectangleNew(Call &c)
    {
        if (Object *o = c.constructing ? SelfObject(c) : nullptr)
        {
            static const char *const names[] = {"x", "y", "width", "height"};
            for (size_t i = 0; i < 4; i++)
                c.vm.Set(o, names[i], c.Count() ? c.Arg(i) : Value(0));
        }
        return Value();
    }

    static Box Intersect(const Box &a, const Box &b)
    {
        Box r;
        r.x = std::max(a.x, b.x);
        r.y = std::max(a.y, b.y);
        r.width = std::min(a.Right(), b.Right()) - r.x;
        r.height = std::min(a.Bottom(), b.Bottom()) - r.y;
        return r.Empty() ? Box{} : r;
    }

    static Box Unite(const Box &a, const Box &b)
    {
        if (a.Empty())
            return b;
        if (b.Empty())
            return a;
        Box r;
        r.x = std::min(a.x, b.x);
        r.y = std::min(a.y, b.y);
        r.width = std::max(a.Right(), b.Right()) - r.x;
        r.height = std::max(a.Bottom(), b.Bottom()) - r.y;
        return r;
    }

    static bool Contains(const Box &b, double x, double y)
    {
        return x >= b.x && x < b.Right() && y >= b.y && y < b.Bottom();
    }

    // ---------------------------------------------------------------------- Matrix

    static void WriteMatrix(Vm &vm, Object *o, const movie::Matrix &m)
    {
        vm.Set(o, "a", Value(m.a));
        vm.Set(o, "b", Value(m.b));
        vm.Set(o, "c", Value(m.c));
        vm.Set(o, "d", Value(m.d));
        vm.Set(o, "tx", Value(m.tx / TwipsPerPixel));
        vm.Set(o, "ty", Value(m.ty / TwipsPerPixel));
    }

    Object *NewMatrix(Vm &vm, const movie::Matrix &m)
    {
        Object *o = vm.Make<Object>(vm.protos.matrix);
        WriteMatrix(vm, o, m);
        return o;
    }

    movie::Matrix ReadMatrix(Vm &vm, const Value &v)
    {
        Object *o = v.AsObject();
        if (!o)
            return {};
        return {float(Field(vm, o, "a")),
                float(Field(vm, o, "b")),
                float(Field(vm, o, "c")),
                float(Field(vm, o, "d")),
                float(Field(vm, o, "tx") * TwipsPerPixel),
                float(Field(vm, o, "ty") * TwipsPerPixel)};
    }

    static Value MatrixNew(Call &c)
    {
        if (Object *o = c.constructing ? SelfObject(c) : nullptr)
        {
            static const char *const names[] = {"a", "b", "c", "d", "tx", "ty"};
            for (size_t i = 0; i < 6; i++)
                c.vm.Set(o, names[i], c.Count() ? c.Arg(i) : Value(i == 0 || i == 3 ? 1 : 0));
        }
        return Value();
    }

    // Puts `with` after what the matrix does already.
    static Value MatrixThen(Call &c, const movie::Matrix &with)
    {
        if (Object *o = SelfObject(c))
            WriteMatrix(c.vm, o, with * ReadMatrix(c.vm, Value(o)));
        return Value();
    }

    static movie::Matrix Rotation(double angle)
    {
        const float s = float(std::sin(angle)), k = float(std::cos(angle));
        return {k, s, -s, k, 0.0f, 0.0f};
    }

    static Value MatrixBox(Call &c, bool gradient)
    {
        Object *o = SelfObject(c);
        if (!o)
            return Value();
        // A gradient is defined on a square of 1638.4 pixels around the origin.
        const double unit = gradient ? 1638.4 : 1.0;
        const double width = NumberArg(c, 0, 1.0), height = NumberArg(c, 1, 1.0);
        movie::Matrix m = Rotation(NumberArg(c, 2, 0.0)) * movie::Matrix::Scale(float(width / unit), float(height / unit));
        // createGradientBox places the box's corner, not its middle.
        m.tx = float((NumberArg(c, 3, 0.0) + (gradient ? width / 2.0 : 0.0)) * TwipsPerPixel);
        m.ty = float((NumberArg(c, 4, 0.0) + (gradient ? height / 2.0 : 0.0)) * TwipsPerPixel);
        WriteMatrix(c.vm, o, m);
        return Value();
    }

    static Value MatrixPoint(Call &c, bool translate)
    {
        Object *o = SelfObject(c), *point = c.Arg(0).AsObject();
        if (!o || !point)
            return Value();
        const double x = Field(c.vm, point, "x"), y = Field(c.vm, point, "y");
        const double tx = translate ? Field(c.vm, o, "tx") : 0.0, ty = translate ? Field(c.vm, o, "ty") : 0.0;
        return Value(NewPoint(c.vm, Field(c.vm, o, "a") * x + Field(c.vm, o, "c") * y + tx,
                              Field(c.vm, o, "b") * x + Field(c.vm, o, "d") * y + ty));
    }

    // ---------------------------------------------------------------------- ColorTransform

    static const char *const Multipliers[] = {"redMultiplier", "greenMultiplier", "blueMultiplier", "alphaMultiplier"};
    static const char *const Offsets[] = {"redOffset", "greenOffset", "blueOffset", "alphaOffset"};

    static void WriteColorTransform(Vm &vm, Object *o, const movie::ColorTransform &t)
    {
        for (int i = 0; i < 4; i++)
        {
            vm.Set(o, Multipliers[i], Value(t.mult[i]));
            vm.Set(o, Offsets[i], Value(t.add[i]));
        }
    }

    Object *NewColorTransform(Vm &vm, const movie::ColorTransform &t)
    {
        Object *o = vm.Make<Object>(vm.protos.colorTransform);
        WriteColorTransform(vm, o, t);
        return o;
    }

    movie::ColorTransform ReadColorTransform(Vm &vm, const Value &v)
    {
        movie::ColorTransform t;
        if (Object *o = v.AsObject())
        {
            for (int i = 0; i < 4; i++)
            {
                t.mult[i] = float(Field(vm, o, Multipliers[i]));
                t.add[i] = float(Field(vm, o, Offsets[i]));
            }
        }
        return t;
    }

    static Value ColorTransformNew(Call &c)
    {
        if (Object *o = c.constructing ? SelfObject(c) : nullptr)
        {
            for (size_t i = 0; i < 4; i++)
            {
                c.vm.Set(o, Multipliers[i], c.Has(i) ? c.args[i] : Value(1));
                c.vm.Set(o, Offsets[i], c.Has(4 + i) ? c.args[4 + i] : Value(0));
            }
        }
        return Value();
    }

    static Value RgbOf(const movie::ColorTransform &t)
    {
        return Value((int(t.add[0]) & 255) << 16 | (int(t.add[1]) & 255) << 8 | (int(t.add[2]) & 255));
    }

    static movie::ColorTransform SolidColor(uint32_t rgb, movie::ColorTransform t)
    {
        for (int i = 0; i < 3; i++)
        {
            t.mult[i] = 0.0f;
            t.add[i] = float((rgb >> (16 - 8 * i)) & 255);
        }
        return t;
    }

    static Value SetRgb(Call &c)
    {
        if (Object *o = SelfObject(c))
            WriteColorTransform(c.vm, o,
                                SolidColor(uint32_t(c.vm.ToInt32(c.Arg(0))), ReadColorTransform(c.vm, Value(o))));
        return Value();
    }

    // ---------------------------------------------------------------------- Transform and Color

    static Node *TargetOf(Call &c, std::string_view className)
    {
        Object *o = SelfObject(c);
        if (!o || o->type != ObjectType::Native || className != static_cast<NativeObject *>(o)->className)
            return nullptr;
        return c.vm.NodeOf(static_cast<NativeObject *>(o)->target);
    }

    static Node *TransformNode(Call &c) { return TargetOf(c, "Transform"); }
    static Node *ColorNode(Call &c) { return TargetOf(c, "Color"); }

    static const char *const ColorPercents[] = {"ra", "ga", "ba", "aa"};
    static const char *const ColorOffsets[] = {"rb", "gb", "bb", "ab"};

    static Value ColorGetTransform(Call &c)
    {
        Node *node = ColorNode(c);
        if (!node)
            return Value();
        const movie::ColorTransform t = c.vm.GetHost().ColorOf(node);
        Object *o = c.vm.NewObject();
        for (int i = 0; i < 4; i++)
        {
            c.vm.Set(o, ColorPercents[i], Value(t.mult[i] * 100.0));
            c.vm.Set(o, ColorOffsets[i], Value(t.add[i]));
        }
        return Value(o);
    }

    static Value ColorSetTransform(Call &c)
    {
        Node *node = ColorNode(c);
        Object *o = c.Arg(0).AsObject();
        if (!node || !o)
            return Value();
        movie::ColorTransform t = c.vm.GetHost().ColorOf(node);
        for (int i = 0; i < 4; i++)
        {
            const Value percent = c.vm.Get(o, ColorPercents[i]), offset = c.vm.Get(o, ColorOffsets[i]);
            if (!percent.IsNullish())
                t.mult[i] = float(c.vm.ToNumber(percent) / 100.0);
            if (!offset.IsNullish())
                t.add[i] = float(c.vm.ToNumber(offset));
        }
        c.vm.GetHost().SetColor(node, t);
        return Value();
    }

    // ----------------------------------------------------------------------

    static std::string Text(double d) { return NumberToText(d); }

    static void DefinePoint(Vm &vm, Object *geom)
    {
        Object *p = vm.protos.point = vm.NewObject();
        FunctionObject *point = vm.DefineClass(geom, "Point", PointNew, p);
        vm.DefineAccessor(p, "length", [](Call &c) {
            Object *o = SelfObject(c);
            return o ? Value(std::hypot(Field(c.vm, o, "x"), Field(c.vm, o, "y"))) : Value();
        }, nullptr);
        vm.DefineMethod(p, "add", [](Call &c) { return PointAdd(c, 1.0); });
        vm.DefineMethod(p, "subtract", [](Call &c) { return PointAdd(c, -1.0); });
        vm.DefineMethod(p, "clone", [](Call &c) {
            Object *o = SelfObject(c);
            return o ? Value(NewPoint(c.vm, Field(c.vm, o, "x"), Field(c.vm, o, "y"))) : Value();
        });
        vm.DefineMethod(p, "equals", [](Call &c) {
            Object *a = SelfObject(c), *b = c.Arg(0).AsObject();
            const bool same = a && b && Field(c.vm, a, "x") == Field(c.vm, b, "x") &&
                              Field(c.vm, a, "y") == Field(c.vm, b, "y");
            return Value(same);
        });
        vm.DefineMethod(p, "normalize", [](Call &c) {
            Object *o = SelfObject(c);
            if (!o)
                return Value();
            const double x = Field(c.vm, o, "x"), y = Field(c.vm, o, "y"), length = std::hypot(x, y);
            if (length > 0)
            {
                const double scale = c.vm.ToNumber(c.Arg(0)) / length;
                c.vm.Set(o, "x", Value(x * scale));
                c.vm.Set(o, "y", Value(y * scale));
            }
            return Value();
        });
        vm.DefineMethod(p, "offset", [](Call &c) {
            if (Object *o = SelfObject(c))
            {
                c.vm.Set(o, "x", Value(Field(c.vm, o, "x") + NumberArg(c, 0, 0.0)));
                c.vm.Set(o, "y", Value(Field(c.vm, o, "y") + NumberArg(c, 1, 0.0)));
            }
            return Value();
        });
        vm.DefineMethod(p, "toString", [](Call &c) {
            Object *o = SelfObject(c);
            return o ? c.vm.Str("(x=" + Text(Field(c.vm, o, "x")) + ", y=" + Text(Field(c.vm, o, "y")) + ")") : Value();
        });
        vm.DefineMethod(point, "distance", [](Call &c) {
            Object *a = c.Arg(0).AsObject(), *b = c.Arg(1).AsObject();
            if (!a || !b)
                return Value();
            return Value(std::hypot(Field(c.vm, a, "x") - Field(c.vm, b, "x"), Field(c.vm, a, "y") - Field(c.vm, b, "y")));
        });
        vm.DefineMethod(point, "interpolate", [](Call &c) {
            Object *a = c.Arg(0).AsObject(), *b = c.Arg(1).AsObject();
            if (!a || !b)
                return Value();
            const double f = c.vm.ToNumber(c.Arg(2));
            return Value(NewPoint(c.vm, Field(c.vm, b, "x") + f * (Field(c.vm, a, "x") - Field(c.vm, b, "x")),
                                  Field(c.vm, b, "y") + f * (Field(c.vm, a, "y") - Field(c.vm, b, "y"))));
        });
        vm.DefineMethod(point, "polar", [](Call &c) {
            const double length = c.vm.ToNumber(c.Arg(0)), angle = c.vm.ToNumber(c.Arg(1));
            return Value(NewPoint(c.vm, length * std::cos(angle), length * std::sin(angle)));
        });
    }

    static void DefineRectangle(Vm &vm, Object *geom)
    {
        Object *r = vm.protos.rectangle = vm.NewObject();
        vm.DefineClass(geom, "Rectangle", RectangleNew, r);
        vm.DefineAccessor(r, "left", [](Call &c) { return Value(ReadBox(c.vm, SelfObject(c)).x); }, [](Call &c) {
            if (Object *o = SelfObject(c))
            {
                Box b = ReadBox(c.vm, o);
                const double x = c.vm.ToNumber(c.Arg(0));
                b.width += b.x - x;
                b.x = x;
                WriteBox(c.vm, o, b);
            }
            return Value();
        });
        vm.DefineAccessor(r, "top", [](Call &c) { return Value(ReadBox(c.vm, SelfObject(c)).y); }, [](Call &c) {
            if (Object *o = SelfObject(c))
            {
                Box b = ReadBox(c.vm, o);
                const double y = c.vm.ToNumber(c.Arg(0));
                b.height += b.y - y;
                b.y = y;
                WriteBox(c.vm, o, b);
            }
            return Value();
        });
        vm.DefineAccessor(r, "right", [](Call &c) { return Value(ReadBox(c.vm, SelfObject(c)).Right()); }, [](Call &c) {
            if (Object *o = SelfObject(c))
                c.vm.Set(o, "width", Value(c.vm.ToNumber(c.Arg(0)) - Field(c.vm, o, "x")));
            return Value();
        });
        vm.DefineAccessor(r, "bottom", [](Call &c) { return Value(ReadBox(c.vm, SelfObject(c)).Bottom()); }, [](Call &c) {
            if (Object *o = SelfObject(c))
                c.vm.Set(o, "height", Value(c.vm.ToNumber(c.Arg(0)) - Field(c.vm, o, "y")));
            return Value();
        });
        vm.DefineAccessor(r, "topLeft", [](Call &c) {
            const Box b = ReadBox(c.vm, SelfObject(c));
            return Value(NewPoint(c.vm, b.x, b.y));
        }, nullptr);
        vm.DefineAccessor(r, "bottomRight", [](Call &c) {
            const Box b = ReadBox(c.vm, SelfObject(c));
            return Value(NewPoint(c.vm, b.Right(), b.Bottom()));
        }, nullptr);
        vm.DefineAccessor(r, "size", [](Call &c) {
            const Box b = ReadBox(c.vm, SelfObject(c));
            return Value(NewPoint(c.vm, b.width, b.height));
        }, nullptr);
        vm.DefineMethod(r, "clone", [](Call &c) { return RectangleOf(c.vm, ReadBox(c.vm, SelfObject(c))); });
        vm.DefineMethod(r, "isEmpty", [](Call &c) { return Value(ReadBox(c.vm, SelfObject(c)).Empty()); });
        vm.DefineMethod(r, "setEmpty", [](Call &c) {
            if (Object *o = SelfObject(c))
                WriteBox(c.vm, o, {});
            return Value();
        });
        vm.DefineMethod(r, "contains", [](Call &c) {
            return Value(Contains(ReadBox(c.vm, SelfObject(c)), c.vm.ToNumber(c.Arg(0)), c.vm.ToNumber(c.Arg(1))));
        });
        vm.DefineMethod(r, "containsPoint", [](Call &c) {
            Object *at = c.Arg(0).AsObject();
            const bool inside = at && Contains(ReadBox(c.vm, SelfObject(c)), Field(c.vm, at, "x"), Field(c.vm, at, "y"));
            return Value(inside);
        });
        vm.DefineMethod(r, "containsRectangle", [](Call &c) {
            const Box a = ReadBox(c.vm, SelfObject(c)), b = ReadBox(c.vm, c.Arg(0).AsObject());
            return Value(!b.Empty() && b.x >= a.x && b.y >= a.y && b.Right() <= a.Right() && b.Bottom() <= a.Bottom());
        });
        vm.DefineMethod(r, "equals", [](Call &c) {
            const Box a = ReadBox(c.vm, SelfObject(c)), b = ReadBox(c.vm, c.Arg(0).AsObject());
            return Value(a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height);
        });
        vm.DefineMethod(r, "intersects", [](Call &c) {
            return Value(!Intersect(ReadBox(c.vm, SelfObject(c)), ReadBox(c.vm, c.Arg(0).AsObject())).Empty());
        });
        vm.DefineMethod(r, "intersection", [](Call &c) {
            return RectangleOf(c.vm, Intersect(ReadBox(c.vm, SelfObject(c)), ReadBox(c.vm, c.Arg(0).AsObject())));
        });
        vm.DefineMethod(r, "union", [](Call &c) {
            return RectangleOf(c.vm, Unite(ReadBox(c.vm, SelfObject(c)), ReadBox(c.vm, c.Arg(0).AsObject())));
        });
        vm.DefineMethod(r, "offset", [](Call &c) {
            if (Object *o = SelfObject(c))
            {
                Box b = ReadBox(c.vm, o);
                b.x += NumberArg(c, 0, 0.0);
                b.y += NumberArg(c, 1, 0.0);
                WriteBox(c.vm, o, b);
            }
            return Value();
        });
        vm.DefineMethod(r, "inflate", [](Call &c) {
            if (Object *o = SelfObject(c))
            {
                const Box b = ReadBox(c.vm, o);
                const double dx = NumberArg(c, 0, 0.0), dy = NumberArg(c, 1, 0.0);
                WriteBox(c.vm, o, {b.x - dx, b.y - dy, b.width + 2 * dx, b.height + 2 * dy});
            }
            return Value();
        });
        vm.DefineMethod(r, "toString", [](Call &c) {
            const Box b = ReadBox(c.vm, SelfObject(c));
            return c.vm.Str("(x=" + Text(b.x) + ", y=" + Text(b.y) + ", width=" + Text(b.width) +
                            ", height=" + Text(b.height) + ")");
        });
    }

    static void DefineMatrix(Vm &vm, Object *geom)
    {
        Object *m = vm.protos.matrix = vm.NewObject();
        vm.DefineClass(geom, "Matrix", MatrixNew, m);
        vm.DefineMethod(m, "identity", [](Call &c) {
            if (Object *o = SelfObject(c))
                WriteMatrix(c.vm, o, {});
            return Value();
        });
        vm.DefineMethod(m, "clone", [](Call &c) { return Value(NewMatrix(c.vm, ReadMatrix(c.vm, c.self))); });
        vm.DefineMethod(m, "concat", [](Call &c) { return MatrixThen(c, ReadMatrix(c.vm, c.Arg(0))); });
        vm.DefineMethod(m, "invert", [](Call &c) {
            if (Object *o = SelfObject(c))
                WriteMatrix(c.vm, o, ReadMatrix(c.vm, c.self).Inverse());
            return Value();
        });
        vm.DefineMethod(m, "rotate", [](Call &c) { return MatrixThen(c, Rotation(NumberArg(c, 0, 0.0))); });
        vm.DefineMethod(m, "scale", [](Call &c) {
            return MatrixThen(c, movie::Matrix::Scale(float(NumberArg(c, 0, 1.0)), float(NumberArg(c, 1, 1.0))));
        });
        vm.DefineMethod(m, "translate", [](Call &c) {
            return MatrixThen(c, movie::Matrix::Translation(float(NumberArg(c, 0, 0.0) * TwipsPerPixel),
                                                            float(NumberArg(c, 1, 0.0) * TwipsPerPixel)));
        });
        vm.DefineMethod(m, "createBox", [](Call &c) { return MatrixBox(c, false); });
        vm.DefineMethod(m, "createGradientBox", [](Call &c) { return MatrixBox(c, true); });
        vm.DefineMethod(m, "transformPoint", [](Call &c) { return MatrixPoint(c, true); });
        vm.DefineMethod(m, "deltaTransformPoint", [](Call &c) { return MatrixPoint(c, false); });
        vm.DefineMethod(m, "toString", [](Call &c) {
            Object *o = SelfObject(c);
            if (!o)
                return Value();
            std::string text = "(a=" + Text(Field(c.vm, o, "a"));
            for (const char *name : {"b", "c", "d", "tx", "ty"})
                text += std::string(", ") + name + "=" + Text(Field(c.vm, o, name));
            return c.vm.Str(text + ")");
        });
    }

    static void DefineColorTransform(Vm &vm, Object *geom)
    {
        Object *t = vm.protos.colorTransform = vm.NewObject();
        vm.DefineClass(geom, "ColorTransform", ColorTransformNew, t);
        vm.DefineAccessor(t, "rgb", [](Call &c) { return RgbOf(ReadColorTransform(c.vm, c.self)); }, SetRgb);
        vm.DefineMethod(t, "concat", [](Call &c) {
            Object *o = SelfObject(c);
            if (o && c.Arg(0).IsObject())
                WriteColorTransform(c.vm, o, ReadColorTransform(c.vm, c.self) * ReadColorTransform(c.vm, c.Arg(0)));
            return Value();
        });
        vm.DefineMethod(t, "toString", [](Call &c) {
            const movie::ColorTransform v = ReadColorTransform(c.vm, c.self);
            std::string text = "(";
            for (int i = 0; i < 4; i++)
                text += std::string(i ? ", " : "") + Multipliers[i] + "=" + Text(v.mult[i]);
            for (int i = 0; i < 4; i++)
                text += std::string(", ") + Offsets[i] + "=" + Text(v.add[i]);
            return c.vm.Str(text + ")");
        });
    }

    static void DefineTransform(Vm &vm, Object *geom)
    {
        Object *x = vm.protos.transform = vm.NewObject();
        vm.DefineClass(geom, "Transform", [](Call &c) {
            if (Object *o = c.constructing ? SelfObject(c) : nullptr; o && o->type == ObjectType::Native)
                static_cast<NativeObject *>(o)->target = c.Arg(0);
            return Value();
        }, x, [](Vm &machine, Object *proto) -> Object * { return machine.Make<NativeObject>(proto, "Transform"); });
        vm.DefineAccessor(x, "matrix", [](Call &c) {
            Node *node = TransformNode(c);
            return node ? Value(NewMatrix(c.vm, c.vm.GetHost().MatrixOf(node))) : Value();
        }, [](Call &c) {
            if (Node *node = TransformNode(c); node && c.Arg(0).IsObject())
                c.vm.GetHost().SetMatrix(node, ReadMatrix(c.vm, c.Arg(0)));
            return Value();
        });
        vm.DefineAccessor(x, "concatenatedMatrix", [](Call &c) {
            Node *node = TransformNode(c);
            return node ? Value(NewMatrix(c.vm, c.vm.GetHost().GlobalMatrixOf(node))) : Value();
        }, nullptr);
        vm.DefineAccessor(x, "colorTransform", [](Call &c) {
            Node *node = TransformNode(c);
            return node ? Value(NewColorTransform(c.vm, c.vm.GetHost().ColorOf(node))) : Value();
        }, [](Call &c) {
            if (Node *node = TransformNode(c); node && c.Arg(0).IsObject())
                c.vm.GetHost().SetColor(node, ReadColorTransform(c.vm, c.Arg(0)));
            return Value();
        });
        vm.DefineAccessor(x, "concatenatedColorTransform", [](Call &c) {
            movie::ColorTransform all;
            for (Node *node = TransformNode(c); node; node = c.vm.GetHost().ParentOf(node))
                all = c.vm.GetHost().ColorOf(node) * all;
            return Value(NewColorTransform(c.vm, all));
        }, nullptr);
        vm.DefineAccessor(x, "pixelBounds", [](Call &c) {
            Node *node = TransformNode(c);
            if (!node)
                return Value();
            Host &host = c.vm.GetHost();
            const movie::Rect local = host.LocalBounds(node);
            const movie::Rect b = local.IsEmpty() ? movie::Rect{} : host.GlobalMatrixOf(node).ApplyRect(local);
            return Value(NewRectangle(c.vm, b.xMin / TwipsPerPixel, b.yMin / TwipsPerPixel, b.Width() / TwipsPerPixel,
                                      b.Height() / TwipsPerPixel));
        }, nullptr);
    }

    // Only what TextField.setImageSubstitutions needs.
    static void DefineBitmapData(Vm &vm, Object *display)
    {
        Object *b = vm.protos.bitmapData = vm.NewObject();
        FunctionObject *bitmap = vm.DefineClass(display, "BitmapData", [](Call &c) {
            c.vm.Missing("new BitmapData");
            return Value();
        }, b, [](Vm &machine, Object *proto) -> Object * { return machine.Make<NativeObject>(proto, "BitmapData"); });
        vm.DefineMethod(bitmap, "loadBitmap", [](Call &c) {
            const std::string linkage = c.vm.ToText(c.Arg(0));
            int width = 0, height = 0;
            if (!c.vm.GetHost().FindBitmap(linkage, width, height))
            {
                c.vm.Report("bitmap:" + linkage, "BitmapData.loadBitmap: no bitmap is exported as \"%s\"", linkage.c_str());
                return Value();
            }
            NativeObject *made = c.vm.Make<NativeObject>(c.vm.protos.bitmapData, "BitmapData");
            made->text = linkage;
            c.vm.Define(made, "width", Value(width), Builtin | ReadOnly);
            c.vm.Define(made, "height", Value(height), Builtin | ReadOnly);
            return Value(made);
        });
        vm.DefineMethod(b, "dispose", [](Call &) { return Value(); });
    }

    static void DefineColor(Vm &vm)
    {
        Object *k = vm.protos.color = vm.NewObject();
        vm.DefineClass(vm.Global(), "Color", [](Call &c) {
            if (Object *o = c.constructing ? SelfObject(c) : nullptr; o && o->type == ObjectType::Native)
                static_cast<NativeObject *>(o)->target = c.vm.ValueOf(c.vm.NodeOf(c.Arg(0)));
            return Value();
        }, k, [](Vm &machine, Object *proto) -> Object * { return machine.Make<NativeObject>(proto, "Color"); });
        vm.DefineMethod(k, "setRGB", [](Call &c) {
            if (Node *node = ColorNode(c))
                c.vm.GetHost().SetColor(node, SolidColor(uint32_t(c.vm.ToInt32(c.Arg(0))), c.vm.GetHost().ColorOf(node)));
            return Value();
        });
        vm.DefineMethod(k, "getRGB", [](Call &c) {
            Node *node = ColorNode(c);
            return node ? RgbOf(c.vm.GetHost().ColorOf(node)) : Value();
        });
        vm.DefineMethod(k, "getTransform", ColorGetTransform);
        vm.DefineMethod(k, "setTransform", ColorSetTransform);
    }

    void Vm::DefineGeometry()
    {
        Object *flash = NewObject(), *geom = NewObject(), *display = NewObject(), *external = NewObject();
        Define(global_, "flash", Value(flash));
        Define(flash, "geom", Value(geom));
        Define(flash, "display", Value(display));
        Define(flash, "external", Value(external));
        DefinePoint(*this, geom);
        DefineRectangle(*this, geom);
        DefineMatrix(*this, geom);
        DefineColorTransform(*this, geom);
        DefineTransform(*this, geom);
        DefineBitmapData(*this, display);
        DefineColor(*this);
    }
}
