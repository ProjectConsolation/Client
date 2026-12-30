// MovieClip, and the members that clips and text fields share.

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

#include "avm1_lib.h"

namespace gfx::avm1
{
    constexpr double DegreesPerRadian = 180.0 / std::numbers::pi;

    enum class Member : uint8_t
    {
        X,
        Y,
        XScale,
        YScale,
        CurrentFrame,
        TotalFrames,
        Alpha,
        Visible,
        Width,
        Height,
        Rotation,
        Target,
        FramesLoaded,
        InstanceName,
        DropTarget,
        Url,
        HighQuality,
        FocusRect,
        SoundBufferTime,
        Quality,
        XMouse,
        YMouse,
        Parent,
        Root,
        LockRoot,
        Transform,
        BlendMode,
        CacheAsBitmap,
        Filters,
        Scale9Grid,
        TopmostLevel,
        HitTestDisable,
        NoAdvance,
    };

    static const std::unordered_map<std::string_view, Member> &Members()
    {
        static const std::unordered_map<std::string_view, Member> table = {
            {"_x", Member::X},
            {"_y", Member::Y},
            {"_xscale", Member::XScale},
            {"_yscale", Member::YScale},
            {"_currentframe", Member::CurrentFrame},
            {"_totalframes", Member::TotalFrames},
            {"_alpha", Member::Alpha},
            {"_visible", Member::Visible},
            {"_width", Member::Width},
            {"_height", Member::Height},
            {"_rotation", Member::Rotation},
            {"_target", Member::Target},
            {"_framesloaded", Member::FramesLoaded},
            {"_name", Member::InstanceName},
            {"_droptarget", Member::DropTarget},
            {"_url", Member::Url},
            {"_highquality", Member::HighQuality},
            {"_focusrect", Member::FocusRect},
            {"_soundbuftime", Member::SoundBufferTime},
            {"_quality", Member::Quality},
            {"_xmouse", Member::XMouse},
            {"_ymouse", Member::YMouse},
            {"_parent", Member::Parent},
            {"_root", Member::Root},
            {"_lockroot", Member::LockRoot},
            {"transform", Member::Transform},
            {"blendMode", Member::BlendMode},
            {"cacheAsBitmap", Member::CacheAsBitmap},
            {"filters", Member::Filters},
            {"scale9Grid", Member::Scale9Grid},
            {"topmostLevel", Member::TopmostLevel},
            {"hitTestDisable", Member::HitTestDisable},
            {"noAdvance", Member::NoAdvance},
        };
        return table;
    }

    static const char *const BlendModes[] = {"normal", "normal",     "layer", "multiply", "screen", "lighten", "darken",
                                             "difference", "add", "subtract", "invert", "alpha", "erase", "overlay",
                                             "hardlight"};

    // ---------------------------------------------------------------------- geometry

    static bool SameMatrix(const movie::Matrix &a, const movie::Matrix &b)
    {
        return a.a == b.a && a.b == b.b && a.c == b.c && a.d == b.d && a.tx == b.tx && a.ty == b.ty;
    }

    // jb_mp_s: 0x100BEC20, 0x100BEE10
    static NodeObject::Geometry &GeometryOf(Vm &vm, NodeObject *o)
    {
        const movie::Matrix m = vm.GetHost().MatrixOf(o->node);
        if (o->geometryKnown && SameMatrix(m, o->geometryMatrix))
            return o->geometry;
        NodeObject::Geometry &g = o->geometry;
        g.x = int(m.tx);
        g.y = int(m.ty);
        g.xScale = std::sqrt(double(m.a * m.a + m.b * m.b)) * 100.0;
        g.yScale = std::sqrt(double(m.c * m.c + m.d * m.d)) * 100.0;
        g.rotation = std::atan2(double(m.b), double(m.a)) * DegreesPerRadian;
        g.original = m;
        o->geometryMatrix = m;
        o->geometryKnown = true;
        return g;
    }

    static void ApplyMatrix(Vm &vm, NodeObject *o, const movie::Matrix &m)
    {
        o->geometryMatrix = m;
        vm.GetHost().SetMatrix(o->node, m);
    }

    // jb_mp_s: 0x100BEED0
    static movie::Matrix ScaleAndRotate(const movie::Matrix &m, double xScale, double yScale, double angle)
    {
        const float c = float(std::cos(angle)), s = float(std::sin(angle));
        movie::Matrix out = m;
        out.a = (m.a * c - m.b * s) * float(xScale);
        out.c = (m.c * c - m.d * s) * float(yScale);
        out.b = (m.a * s + m.b * c) * float(xScale);
        out.d = (m.c * s + m.d * c) * float(yScale);
        return out;
    }

    // The original matrix, turned and stretched to what the geometry says, at the place where the object is now.
    static movie::Matrix MatrixOfGeometry(const NodeObject::Geometry &g, const movie::Matrix &now, bool absolute)
    {
        movie::Matrix m = g.original;
        m.tx = now.tx;
        m.ty = now.ty;
        const auto factor = [absolute](double percent, double length) {
            const double f = length == 0.0 ? 0.0 : percent / (length * 100.0);
            return absolute ? std::fabs(f) : f;
        };
        const double x = factor(g.xScale, std::sqrt(double(m.a * m.a + m.b * m.b)));
        const double y = factor(g.yScale, std::sqrt(double(m.c * m.c + m.d * m.d)));
        return ScaleAndRotate(m, x, y, g.rotation / DegreesPerRadian - std::atan2(double(m.b), double(m.a)));
    }

    // A width or height is reached by stretching the original, so an object that is 0 wide can grow again. One without
    // content becomes 0 wide for good.
    static void SetExtent(Vm &vm, NodeObject *o, double pixels, bool width)
    {
        NodeObject::Geometry &g = GeometryOf(vm, o);
        const movie::Matrix now = vm.GetHost().MatrixOf(o->node);
        movie::Matrix turned = g.original;
        turned.tx = now.tx;
        turned.ty = now.ty;
        turned = ScaleAndRotate(turned, 1.0, 1.0,
                                g.rotation / DegreesPerRadian - std::atan2(double(turned.b), double(turned.a)));
        const movie::Rect box = vm.GetHost().BoundsIn(o->node, turned);
        const float have = width ? box.xMax - box.xMin : box.yMax - box.yMin;
        const double ratio = std::fabs(have) <= 0.000001f ? 0.0 : float(pixels * TwipsPerPixel) / have;
        const movie::Matrix &from = g.original;
        const double length = width ? std::sqrt(double(from.a * from.a + from.b * from.b))
                                    : std::sqrt(double(from.c * from.c + from.d * from.d));
        (width ? g.xScale : g.yScale) = ratio * length * 100.0;
        g.xScale = std::fabs(g.xScale);
        g.yScale = std::fabs(g.yScale);
        ApplyMatrix(vm, o, MatrixOfGeometry(g, now, true));
    }

    // jb_mp_s: 0x100C0230, cases 8 and 9: whole twips
    static double ExtentOf(Host &host, Node *node, bool width)
    {
        const movie::Rect box = host.BoundsIn(node, host.MatrixOf(node));
        return std::floor(width ? box.xMax - box.xMin : box.yMax - box.yMin) / TwipsPerPixel;
    }

    // A text field's place is that of its box, not of its origin: 0x10034CA0, 0x100367B0.
    static movie::Point TextOffset(Host &host, NodeObject *o)
    {
        if (o->kind != NodeKind::Text)
            return {};
        const movie::Rect box = host.LocalBounds(o->node);
        return box.IsEmpty() ? movie::Point{} : movie::Point{box.xMin, box.yMin};
    }

    static std::string SlashPath(Vm &vm, Node *node)
    {
        std::string path = vm.PathOf(node).substr(std::char_traits<char>::length("_level0"));
        if (path.empty())
            return "/";
        std::replace(path.begin(), path.end(), '.', '/');
        return path;
    }

    bool GetNodeProperty(Vm &vm, NodeObject *o, const Name *name, Value &out)
    {
        const auto it = Members().find(name->text);
        if (it == Members().end() || !o->node)
            return false;
        Host &host = vm.GetHost();
        Node *node = o->node;
        const bool clip = o->kind == NodeKind::Clip;
        switch (it->second)
        {
        case Member::X: out = Value(GeometryOf(vm, o).x / TwipsPerPixel + TextOffset(host, o).x / TwipsPerPixel); return true;
        case Member::Y: out = Value(GeometryOf(vm, o).y / TwipsPerPixel + TextOffset(host, o).y / TwipsPerPixel); return true;
        case Member::XScale: out = Value(GeometryOf(vm, o).xScale); return true;
        case Member::YScale: out = Value(GeometryOf(vm, o).yScale); return true;
        case Member::Rotation: out = Value(GeometryOf(vm, o).rotation); return true;
        case Member::CurrentFrame: out = clip ? Value(host.CurrentFrame(node)) : Value(); return clip;
        case Member::TotalFrames:
        case Member::FramesLoaded: out = clip ? Value(host.TotalFrames(node)) : Value(); return clip;
        case Member::Alpha: out = Value(double(host.ColorOf(node).mult[3]) * 100.0); return true;
        case Member::Visible: out = Value(host.VisibleOf(node)); return true;
        case Member::Width: out = Value(ExtentOf(host, node, true)); return true;
        case Member::Height: out = Value(ExtentOf(host, node, false)); return true;
        case Member::Target: out = vm.Str(SlashPath(vm, node)); return true;
        case Member::InstanceName: out = vm.Str(host.NameOf(node)); return true;
        case Member::DropTarget: out = vm.Str(""); return true;
        case Member::Url: out = vm.Str(host.UrlOf(node)); return true;
        case Member::HighQuality: out = Value(1); return true;
        case Member::Quality: out = vm.Str("HIGH"); return true;
        case Member::FocusRect: out = Value(true); return true;
        case Member::SoundBufferTime: out = Value(5); return true;
        case Member::XMouse: out = Value(double(host.MouseIn(node).x) / TwipsPerPixel); return true;
        case Member::YMouse: out = Value(double(host.MouseIn(node).y) / TwipsPerPixel); return true;
        case Member::Parent: out = vm.ValueOf(host.ParentOf(node)); return true;
        case Member::Root: out = vm.ValueOf(host.Level(0)); return true;
        case Member::LockRoot: out = Value(false); return clip;
        case Member::Transform:
        {
            NativeObject *t = vm.Make<NativeObject>(vm.protos.transform, "Transform");
            t->target = Value(o);
            out = Value(t);
            return true;
        }
        case Member::BlendMode:
        {
            const int mode = host.BlendModeOf(node);
            out = vm.Str(BlendModes[mode >= 0 && mode < int(std::size(BlendModes)) ? mode : 0]);
            return true;
        }
        case Member::CacheAsBitmap:
        case Member::TopmostLevel:
        case Member::HitTestDisable:
        case Member::NoAdvance:
        {
            bool flag = false;
            if (!host.GetFlag(node, name->text, flag))
                return false; // an ordinary variable then
            out = Value(flag);
            return true;
        }
        case Member::Filters:
        case Member::Scale9Grid:
            vm.Missing(it->second == Member::Filters ? "MovieClip.filters" : "MovieClip.scale9Grid");
            return false;
        }
        return false;
    }

    bool SetNodeProperty(Vm &vm, NodeObject *o, const Name *name, const Value &value)
    {
        const auto it = Members().find(name->text);
        if (it == Members().end() || !o->node)
            return false;
        Host &host = vm.GetHost();
        Node *node = o->node;
        switch (it->second)
        {
        // jb_mp_s: 0x100BEFD0. A value that is not a number leaves the transform alone; an infinite place is 0.
        case Member::X:
        case Member::Y:
        {
            double d = vm.ToNumber(value);
            if (std::isnan(d))
                return true;
            const bool x = it->second == Member::X;
            const movie::Point offset = TextOffset(host, o);
            d = (d * TwipsPerPixel - (x ? offset.x : offset.y)) / TwipsPerPixel;
            if (std::isinf(d))
                d = 0.0;
            NodeObject::Geometry &g = GeometryOf(vm, o);
            movie::Matrix m = host.MatrixOf(node);
            const int twips = int(std::floor(d * TwipsPerPixel));
            (x ? g.x : g.y) = twips;
            (x ? m.tx : m.ty) = float(twips);
            ApplyMatrix(vm, o, m);
            return true;
        }
        case Member::XScale:
        case Member::YScale:
        case Member::Rotation:
        {
            double d = vm.ToNumber(value);
            if (!std::isfinite(d))
                return true;
            NodeObject::Geometry &g = GeometryOf(vm, o);
            if (it->second == Member::Rotation)
            {
                d = std::fmod(d, 360.0);
                g.rotation = d > 180.0 ? d - 360.0 : d < -180.0 ? d + 360.0 : d;
            }
            else
                (it->second == Member::XScale ? g.xScale : g.yScale) = d;
            ApplyMatrix(vm, o, MatrixOfGeometry(g, host.MatrixOf(node), false));
            return true;
        }
        case Member::Alpha:
        {
            const double d = vm.ToNumber(value);
            if (std::isnan(d))
                return true;
            movie::ColorTransform c = host.ColorOf(node);
            c.mult[3] = float(d / 100.0);
            host.SetColor(node, c);
            return true;
        }
        case Member::Visible: host.SetVisible(node, vm.ToBoolean(value)); return true;
        case Member::Width:
        case Member::Height:
        {
            const double wanted = vm.ToNumber(value);
            if (!std::isfinite(wanted))
                return true;
            const bool width = it->second == Member::Width;
            if (o->kind == NodeKind::Text)
            {
                // The box itself changes, whatever the scale.
                host.SetTextExtent(node, wanted, width);
                return true;
            }
            SetExtent(vm, o, wanted, width);
            return true;
        }
        case Member::InstanceName: host.SetName(node, vm.ToText(value)); return true;
        case Member::BlendMode:
        {
            int mode = 1;
            if (value.IsNumber())
                mode = vm.ToInt32(value);
            else
            {
                const std::string text = vm.ToText(value);
                for (int i = 1; i < int(std::size(BlendModes)); i++)
                    if (text == BlendModes[i])
                        mode = i;
            }
            host.SetBlendMode(node, std::clamp(mode, 1, int(std::size(BlendModes)) - 1));
            return true;
        }
        case Member::Transform:
            if (value.IsObject() && value.o->type == ObjectType::Native)
                if (Node *from = vm.NodeOf(static_cast<NativeObject *>(value.o)->target))
                {
                    host.SetMatrix(node, host.MatrixOf(from));
                    host.SetColor(node, host.ColorOf(from));
                }
            return true;
        case Member::CacheAsBitmap:
        case Member::TopmostLevel:
        case Member::HitTestDisable:
        case Member::NoAdvance:
            return host.SetFlag(node, name->text, vm.ToBoolean(value));
        case Member::Filters:
        case Member::Scale9Grid:
            vm.Missing(it->second == Member::Filters ? "MovieClip.filters" : "MovieClip.scale9Grid");
            return false;
        case Member::FocusRect:
        case Member::Quality:
        case Member::HighQuality:
        case Member::SoundBufferTime:
        case Member::LockRoot:
        case Member::CurrentFrame:
        case Member::TotalFrames:
        case Member::FramesLoaded:
        case Member::Target:
        case Member::DropTarget:
        case Member::Url:
        case Member::XMouse:
        case Member::YMouse:
        case Member::Root:
            return true; // read-only, or without a meaning here
        case Member::Parent:
            return false;
        }
        return false;
    }

    bool NodeObject::GetOwn(Vm &vm, const Name *name, Value &out)
    {
        if (!node)
            return false;
        return GetNodeProperty(vm, this, name, out) || (kind == NodeKind::Text && GetTextProperty(vm, this, name, out));
    }

    bool NodeObject::SetOwn(Vm &vm, const Name *name, const Value &value)
    {
        if (!node)
            return false;
        return SetNodeProperty(vm, this, name, value) ||
               (kind == NodeKind::Text && SetTextProperty(vm, this, name, value));
    }

    void NodeObject::EnumerateOwn(Vm &vm, std::vector<const Name *> &names)
    {
        if (!node || kind != NodeKind::Clip)
            return;
        Host &host = vm.GetHost();
        for (Node *child : host.Children(node))
            if (host.KindOf(child) != NodeKind::Other)
                names.push_back(vm.Intern(host.NameOf(child)));
    }

    Node *SelfNode(Call &c, NodeKind kind)
    {
        Object *o = SelfObject(c);
        if (!o || o->type != ObjectType::Node || static_cast<NodeObject *>(o)->kind != kind)
            return nullptr;
        return static_cast<NodeObject *>(o)->node;
    }

    // ---------------------------------------------------------------------- MovieClip

    static Node *SelfClip(Call &c) { return SelfNode(c, NodeKind::Clip); }

    static Node *AnyNode(Call &c)
    {
        Object *o = SelfObject(c);
        return o && o->type == ObjectType::Node ? static_cast<NodeObject *>(o)->node : nullptr;
    }

    // A clip argument, given as the clip or as a path.
    static Node *NodeArg(Call &c, size_t i, Node *from)
    {
        const Value v = c.Arg(i);
        return v.IsObject() ? c.vm.NodeOf(v) : v.IsString() ? c.vm.FindNode(v.s->text, from) : nullptr;
    }

    // jb_mp_s: 0x1005DDA0
    static Value AttachMovie(Call &c)
    {
        Node *self = SelfClip(c);
        if (!self || c.Count() < 3)
            return Value();
        const std::string linkage = c.vm.ToText(c.args[0]), name = c.vm.ToText(c.args[1]);
        const int depth = c.vm.ToInt32(c.args[2]);
        return c.vm.CreateNow([&] { return c.vm.GetHost().Attach(self, linkage, name, depth); }, c.Arg(3).AsObject());
    }

    // jb_mp_s: 0x1005E4F0
    static Value CreateEmptyMovieClip(Call &c)
    {
        Node *self = SelfClip(c);
        if (!self || c.Count() < 2)
            return Value();
        const std::string name = c.vm.ToText(c.args[0]);
        const int depth = c.vm.ToInt32(c.args[1]);
        return c.vm.CreateNow([&] { return c.vm.GetHost().CreateEmptyClip(self, name, depth); }, nullptr);
    }

    static Value CreateTextFieldFn(Call &c)
    {
        Node *self = SelfClip(c);
        if (!self || c.Count() < 6)
            return Value();
        const std::string name = c.vm.ToText(c.args[0]);
        const int depth = c.vm.ToInt32(c.args[1]);
        double box[4];
        for (size_t i = 0; i < 4; i++)
            box[i] = NumberArg(c, 2 + i, 0.0);
        return c.vm.CreateNow(
            [&] { return c.vm.GetHost().CreateTextField(self, name, depth, box[0], box[1], box[2], box[3]); }, nullptr);
    }

    // jb_mp_s: 0x1005DC50
    static Value DuplicateMovieClip(Call &c)
    {
        Node *self = SelfClip(c);
        if (!self || c.Count() < 2)
            return Value();
        const std::string name = c.vm.ToText(c.args[0]);
        const int depth = c.vm.ToInt32(c.args[1]);
        return c.vm.CreateNow([&] { return c.vm.GetHost().Duplicate(self, name, depth); }, c.Arg(2).AsObject());
    }

    // jb_mp_s: 0x1005E9B0
    static Value RemoveNode(Call &c)
    {
        Node *self = AnyNode(c);
        if (!self)
            return Value();
        if (c.vm.GetHost().DepthOf(self) < 0)
            c.vm.Report("remove:" + c.vm.PathOf(self), "%s.removeMovieClip() failed - depth must be >= 0",
                        c.vm.PathOf(self).c_str());
        else
            c.vm.GetHost().Remove(self);
        return Value();
    }

    // jb_mp_s: 0x10060250
    static Value SwapDepths(Call &c)
    {
        Node *self = AnyNode(c);
        if (!self || !c.Count())
            return Value();
        Host &host = c.vm.GetHost();
        if (c.args[0].IsNumber())
            host.SwapDepths(self, c.vm.ToInt32(c.args[0]));
        else if (Node *other = NodeArg(c, 0, self); other && other != self && host.ParentOf(other) == host.ParentOf(self))
            host.SwapDepths(self, host.DepthOf(other));
        return Value();
    }

    // jb_mp_s: 0x1005D7D0, 0x1005D940
    static Value GotoAnd(Call &c, bool play)
    {
        Node *self = SelfClip(c);
        if (!self || !c.Count())
            return Value();
        Host &host = c.vm.GetHost();
        const Value frame = c.args[0];
        int number = 0;
        if (frame.IsString())
        {
            number = host.FindLabel(self, frame.s->text);
            if (!number)
            {
                const double d = TextToNumber(frame.s->text);
                if (std::isnan(d))
                {
                    c.vm.Report("label:" + frame.s->text, "no frame label '%s' in %s", frame.s->text.c_str(),
                                c.vm.PathOf(self).c_str());
                    return Value();
                }
                number = int(d);
            }
        }
        else
            number = c.vm.ToInt32(frame);
        // The DLL counts from 0 and clamps: anything below 1 is the first frame.
        host.Goto(self, std::max(number, 1), play);
        return Value();
    }

    static Value GetBounds(Call &c)
    {
        Node *self = AnyNode(c);
        if (!self)
            return Value();
        Host &host = c.vm.GetHost();
        movie::Rect r = host.LocalBounds(self);
        Node *space = c.Has(0) ? NodeArg(c, 0, self) : nullptr;
        if (!r.IsEmpty() && space && space != self)
            r = (host.GlobalMatrixOf(space).Inverse() * host.GlobalMatrixOf(self)).ApplyRect(r);
        Object *out = c.vm.NewObject();
        // An empty clip has the largest number Flash can hold in twips.
        const bool empty = r.IsEmpty();
        c.vm.Set(out, "xMin", Value(empty ? 6710886.35 : r.xMin / TwipsPerPixel));
        c.vm.Set(out, "xMax", Value(empty ? 6710886.35 : r.xMax / TwipsPerPixel));
        c.vm.Set(out, "yMin", Value(empty ? 6710886.35 : r.yMin / TwipsPerPixel));
        c.vm.Set(out, "yMax", Value(empty ? 6710886.35 : r.yMax / TwipsPerPixel));
        return Value(out);
    }

    static Value HitTest(Call &c)
    {
        Node *self = AnyNode(c);
        if (!self || !c.Count())
            return Value(false);
        Host &host = c.vm.GetHost();
        if (c.Count() >= 2)
            return Value(host.HitTest(self, c.vm.ToNumber(c.args[0]) * TwipsPerPixel,
                                      c.vm.ToNumber(c.args[1]) * TwipsPerPixel, c.vm.ToBoolean(c.Arg(2))));
        Node *other = NodeArg(c, 0, self);
        if (!other)
            return Value(false);
        const movie::Rect a = host.GlobalMatrixOf(self).ApplyRect(host.LocalBounds(self));
        const movie::Rect b = host.GlobalMatrixOf(other).ApplyRect(host.LocalBounds(other));
        return Value(!a.IsEmpty() && !b.IsEmpty() && a.xMin <= b.xMax && b.xMin <= a.xMax && a.yMin <= b.yMax &&
                     b.yMin <= a.yMax);
    }

    // globalToLocal(point) and localToGlobal(point) change the point they are given. jb_mp_s: 0x1005F670, 0x1005F370
    static Value ConvertPoint(Call &c, bool toLocal)
    {
        Node *self = SelfClip(c);
        Object *point = c.Arg(0).AsObject();
        if (!self || !point || !c.vm.Get(point, "x").IsNumber() || !c.vm.Get(point, "y").IsNumber())
            return Value();
        const movie::Matrix global = c.vm.GetHost().GlobalMatrixOf(self);
        const movie::Point in{float(c.vm.ToNumber(c.vm.Get(point, "x")) * TwipsPerPixel),
                              float(c.vm.ToNumber(c.vm.Get(point, "y")) * TwipsPerPixel)};
        const movie::Point out = (toLocal ? global.Inverse() : global).Apply(in);
        c.vm.Set(point, "x", Value(double(out.x) / TwipsPerPixel));
        c.vm.Set(point, "y", Value(double(out.y) / TwipsPerPixel));
        return Value();
    }

    // jb_mp_s: 0x10060550
    static Value StartDragFn(Call &c)
    {
        Node *self = AnyNode(c);
        if (!self)
            return Value();
        DragBounds bounds;
        bounds.lockCenter = c.vm.ToBoolean(c.Arg(0));
        bounds.bounded = c.Count() >= 5;
        if (bounds.bounded)
        {
            bounds.left = NumberArg(c, 1, 0) * TwipsPerPixel;
            bounds.top = NumberArg(c, 2, 0) * TwipsPerPixel;
            bounds.right = NumberArg(c, 3, 0) * TwipsPerPixel;
            bounds.bottom = NumberArg(c, 4, 0) * TwipsPerPixel;
        }
        c.vm.GetHost().StartDrag(self, bounds);
        return Value();
    }

    static Value LineStyleFn(Call &c)
    {
        Node *self = SelfClip(c);
        if (!self)
            return Value();
        if (!c.Has(0))
        {
            c.vm.GetHost().DrawLineStyle(self, nullptr);
            return Value();
        }
        LineFormat line;
        line.thickness = std::clamp(NumberArg(c, 0, 0.0), 0.0, 255.0);
        line.color = uint32_t(c.vm.ToInt32(c.Arg(1))) & 0xFFFFFF;
        line.alpha = NumberArg(c, 2, 100.0);
        line.pixelHinting = c.vm.ToBoolean(c.Arg(3));
        if (c.Has(4))
            line.scaleMode = c.vm.ToText(c.args[4]);
        if (c.Has(5))
            line.caps = c.vm.ToText(c.args[5]);
        if (c.Has(6))
            line.joints = c.vm.ToText(c.args[6]);
        line.miterLimit = NumberArg(c, 7, 3.0);
        c.vm.GetHost().DrawLineStyle(self, &line);
        return Value();
    }

    static Value BeginGradientFill(Call &c)
    {
        Node *self = SelfClip(c);
        const ArrayObject *colors = ArrayArg(c, 1), *alphas = ArrayArg(c, 2), *ratios = ArrayArg(c, 3);
        if (!self || !colors || !alphas || !ratios)
            return Value();
        GradientFormat g;
        g.radial = c.vm.ToText(c.Arg(0)) == "radial";
        const size_t count = std::min({colors->items.size(), alphas->items.size(), ratios->items.size(), size_t(15)});
        for (size_t i = 0; i < count; i++)
        {
            g.colors.push_back(uint32_t(c.vm.ToInt32(colors->At(i))) & 0xFFFFFF);
            g.alphas.push_back(c.vm.ToNumber(alphas->At(i)));
            g.ratios.push_back(c.vm.ToNumber(ratios->At(i)));
        }
        if (Object *m = c.Arg(4).AsObject())
        {
            if (c.vm.ToText(c.vm.Get(m, "matrixType")) == "box")
            {
                const double w = c.vm.ToNumber(c.vm.Get(m, "w")), h = c.vm.ToNumber(c.vm.Get(m, "h"));
                const double r = c.vm.ToNumber(c.vm.Get(m, "r"));
                const double x = c.vm.ToNumber(c.vm.Get(m, "x")), y = c.vm.ToNumber(c.vm.Get(m, "y"));
                // The gradient square is 32768 twips wide.
                const double sx = w * TwipsPerPixel / 32768.0, sy = h * TwipsPerPixel / 32768.0;
                g.matrix = {float(std::cos(r) * sx), float(std::sin(r) * sx), float(-std::sin(r) * sy),
                            float(std::cos(r) * sy), float((x + w / 2) * TwipsPerPixel),
                            float((y + h / 2) * TwipsPerPixel)};
            }
            else
            {
                g.matrix = ReadMatrix(c.vm, Value(m));
                g.matrix.a /= float(TwipsPerPixel);
                g.matrix.b /= float(TwipsPerPixel);
                g.matrix.c /= float(TwipsPerPixel);
                g.matrix.d /= float(TwipsPerPixel);
            }
        }
        if (c.Has(5))
            g.spread = c.vm.ToText(c.args[5]);
        if (c.Has(6))
            g.interpolation = c.vm.ToText(c.args[6]);
        g.focalPoint = NumberArg(c, 7, 0.0);
        c.vm.GetHost().DrawBeginGradient(self, g);
        return Value();
    }

    template <int Wanted> static Value MissingClipMethod(Call &c)
    {
        static const char *const names[] = {"MovieClip.attachBitmap", "MovieClip.beginBitmapFill",
                                            "MovieClip.lineGradientStyle", "MovieClip.loadVariables"};
        c.vm.Missing(names[Wanted]);
        return Value();
    }

    static double Twips(Call &c, size_t i) { return NumberArg(c, i, 0.0) * TwipsPerPixel; }

    void Vm::DefineMovieClip()
    {
        Object *p = protos.movieClip = NewObject();
        DefineClass(global_, "MovieClip", [](Call &) { return Value(); }, p);
        protos.button = NewObject();
        DefineClass(global_, "Button", [](Call &) { return Value(); }, protos.button);

        DefineMethod(p, "attachMovie", AttachMovie);
        DefineMethod(p, "createEmptyMovieClip", CreateEmptyMovieClip);
        DefineMethod(p, "createTextField", CreateTextFieldFn);
        DefineMethod(p, "duplicateMovieClip", DuplicateMovieClip);
        DefineMethod(p, "removeMovieClip", RemoveNode);
        DefineMethod(p, "swapDepths", SwapDepths);
        DefineMethod(p, "getDepth", [](Call &c) {
            Node *self = AnyNode(c);
            return self ? Value(c.vm.GetHost().DepthOf(self)) : Value();
        });
        DefineMethod(p, "getNextHighestDepth", [](Call &c) {
            Node *self = SelfClip(c);
            return self ? Value(c.vm.GetHost().NextHighestDepth(self)) : Value();
        });
        DefineMethod(p, "getInstanceAtDepth", [](Call &c) {
            Node *self = SelfClip(c);
            return self ? c.vm.ValueOf(c.vm.GetHost().ChildAtDepth(self, c.vm.ToInt32(c.Arg(0)))) : Value();
        });

        DefineMethod(p, "gotoAndPlay", [](Call &c) { return GotoAnd(c, true); });
        DefineMethod(p, "gotoAndStop", [](Call &c) { return GotoAnd(c, false); });
        DefineMethod(p, "play", [](Call &c) {
            if (Node *self = SelfClip(c))
                c.vm.GetHost().Play(self);
            return Value();
        });
        DefineMethod(p, "stop", [](Call &c) {
            if (Node *self = SelfClip(c))
                c.vm.GetHost().Stop(self);
            return Value();
        });
        DefineMethod(p, "nextFrame", [](Call &c) {
            if (Node *self = SelfClip(c))
                c.vm.GetHost().Goto(self, c.vm.GetHost().CurrentFrame(self) + 1, false);
            return Value();
        });
        DefineMethod(p, "prevFrame", [](Call &c) {
            if (Node *self = SelfClip(c))
                c.vm.GetHost().Goto(self, std::max(1, c.vm.GetHost().CurrentFrame(self) - 1), false);
            return Value();
        });

        DefineMethod(p, "loadMovie", [](Call &c) {
            if (Node *self = SelfClip(c); self && c.Count())
                c.vm.GetHost().LoadMovie(self, c.vm.ToText(c.Arg(0)), 0);
            return Value();
        });
        DefineMethod(p, "unloadMovie", [](Call &c) {
            if (Node *self = SelfClip(c))
                c.vm.GetHost().UnloadMovie(self);
            return Value();
        });
        DefineMethod(p, "getBytesLoaded", [](Call &c) {
            uint32_t loaded = 0, total = 0;
            Node *self = SelfClip(c);
            return self && c.vm.GetHost().BytesLoaded(self, loaded, total) ? Value(loaded) : Value(0);
        });
        DefineMethod(p, "getBytesTotal", [](Call &c) {
            uint32_t loaded = 0, total = 0;
            Node *self = SelfClip(c);
            return self && c.vm.GetHost().BytesLoaded(self, loaded, total) ? Value(total) : Value(0);
        });
        DefineMethod(p, "getSWFVersion", [](Call &c) {
            Node *self = SelfClip(c);
            return Value(self ? c.vm.GetHost().SwfVersionOf(self) : -1);
        });

        DefineMethod(p, "getBounds", GetBounds);
        DefineMethod(p, "hitTest", HitTest);
        DefineMethod(p, "globalToLocal", [](Call &c) { return ConvertPoint(c, true); });
        DefineMethod(p, "localToGlobal", [](Call &c) { return ConvertPoint(c, false); });
        DefineMethod(p, "startDrag", StartDragFn);
        DefineMethod(p, "stopDrag", [](Call &c) {
            c.vm.GetHost().StopDrag();
            return Value();
        });
        DefineMethod(p, "setMask", [](Call &c) {
            Node *self = SelfClip(c);
            if (!self)
                return Value(false);
            c.vm.GetHost().SetMask(self, NodeArg(c, 0, self));
            return Value(true);
        });

        DefineMethod(p, "clear", [](Call &c) {
            if (Node *self = SelfClip(c))
                c.vm.GetHost().DrawClear(self);
            return Value();
        });
        DefineMethod(p, "beginFill", [](Call &c) {
            if (Node *self = SelfClip(c))
                c.vm.GetHost().DrawBeginFill(self, uint32_t(c.vm.ToInt32(c.Arg(0))) & 0xFFFFFF, NumberArg(c, 1, 100.0));
            return Value();
        });
        DefineMethod(p, "beginGradientFill", BeginGradientFill);
        DefineMethod(p, "endFill", [](Call &c) {
            if (Node *self = SelfClip(c))
                c.vm.GetHost().DrawEndFill(self);
            return Value();
        });
        DefineMethod(p, "lineStyle", LineStyleFn);
        DefineMethod(p, "moveTo", [](Call &c) {
            if (Node *self = SelfClip(c))
                c.vm.GetHost().DrawMoveTo(self, Twips(c, 0), Twips(c, 1));
            return Value();
        });
        DefineMethod(p, "lineTo", [](Call &c) {
            if (Node *self = SelfClip(c))
                c.vm.GetHost().DrawLineTo(self, Twips(c, 0), Twips(c, 1));
            return Value();
        });
        DefineMethod(p, "curveTo", [](Call &c) {
            if (Node *self = SelfClip(c))
                c.vm.GetHost().DrawCurveTo(self, Twips(c, 0), Twips(c, 1), Twips(c, 2), Twips(c, 3));
            return Value();
        });

        DefineMethod(p, "attachBitmap", MissingClipMethod<0>);
        DefineMethod(p, "beginBitmapFill", MissingClipMethod<1>);
        DefineMethod(p, "lineGradientStyle", MissingClipMethod<2>);
        DefineMethod(p, "loadVariables", MissingClipMethod<3>);
    }
}
