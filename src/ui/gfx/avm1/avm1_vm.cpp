#include "avm1_vm.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <iterator>
#include <limits>

namespace gfx::avm1
{
    constexpr double NaN = std::numeric_limits<double>::quiet_NaN();

    const char *EventName(ClipEvent event)
    {
        static const char *const text[] = {
            "onLoad",     "onUnload",   "onEnterFrame", "onData",      "onPress",      "onRelease",   "onReleaseOutside",
            "onRollOver", "onRollOut",  "onDragOver",   "onDragOut",   "onSetFocus",   "onKillFocus", "onKeyDown",
            "onKeyUp",    "onMouseDown", "onMouseUp",   "onMouseMove", "onMouseWheel", "onChanged",   "onScroller"};
        static_assert(std::size(text) == size_t(ClipEvent::Count));
        return text[size_t(event)];
    }

    Vm::Vm(Host &host) : host_(host)
    {
#define AVM1_INTERN_NAME(id, text) names.id = Intern(text);
        AVM1_NAMES(AVM1_INTERN_NAME)
#undef AVM1_INTERN_NAME
        protos.object = Make<Object>(nullptr);
        protos.function = NewObject();
        global_ = NewObject();
        DefineCore();
        DefineTextAndNumbers();
        DefineMovieClip();
        DefineText();
        DefineGeometry();
        DefineInput();
        DefineMisc();
    }

    Vm::~Vm()
    {
        while (cells_)
        {
            Cell *dead = cells_;
            cells_ = dead->next;
            delete dead;
        }
        for (auto &[text, name] : nameTable_)
            delete name->string;
    }

    // ---------------------------------------------------------------------- names and memory

    static uint32_t ArrayIndexOf(std::string_view s)
    {
        if (s.empty() || s.size() > 10 || (s[0] == '0' && s.size() > 1))
            return Name::NotIndex;
        uint64_t v = 0;
        for (const char c : s)
        {
            if (c < '0' || c > '9')
                return Name::NotIndex;
            v = v * 10 + uint64_t(c - '0');
        }
        return v < Name::NotIndex ? uint32_t(v) : Name::NotIndex;
    }

    const Name *Vm::Intern(std::string_view text)
    {
        const auto it = nameTable_.find(text);
        if (it != nameTable_.end())
            return it->second.get();
        auto name = std::make_unique<Name>();
        name->text = text;
        name->index = ArrayIndexOf(text);
        name->isPath = text.find_first_of("./:") != std::string_view::npos;
        name->string = new String(name->text);
        name->string->name = name.get();
        const Name *result = name.get();
        nameTable_.emplace(std::string_view(result->text), std::move(name));
        return result;
    }

    const Name *Vm::InternIndex(uint32_t index)
    {
        char text[16];
        const int length = std::snprintf(text, sizeof(text), "%u", index);
        return Intern({text, size_t(length)});
    }

    const Name *Vm::NameOf(const Value &v)
    {
        if (v.IsString())
        {
            if (!v.s->name)
                v.s->name = Intern(v.s->text);
            return v.s->name;
        }
        return Intern(ToText(v));
    }

    String *Vm::NewString(std::string text)
    {
        if (text.empty())
            return names.empty->string;
        return Make<String>(std::move(text));
    }

    FunctionObject *Vm::NewNative(const char *name, NativeFn fn)
    {
        return Make<FunctionObject>(protos.function, fn, Intern(name));
    }

    void Vm::Own(Cell *cell)
    {
        cell->next = cells_;
        cells_ = cell;
        cellCount_++;
    }

    void Vm::MarkRoots(Marker &m)
    {
        m.Mark(global_);
        const Object *const *proto = reinterpret_cast<const Object *const *>(&protos);
        for (size_t i = 0; i < sizeof(protos) / sizeof(Object *); i++)
            m.Mark(proto[i]);
        for (const Object *o : {keyObject, mouseObject, stageObject, selectionObject})
            m.Mark(o);
        for (const auto &[node, object] : nodes_)
            m.Mark(object);
        for (const auto &[linkage, f] : classes_)
            m.Mark(f);
        for (const auto &list : queue_)
        {
            for (const QueueEntry &entry : list)
            {
                m.Mark(entry.clip);
                m.Mark(entry.function);
            }
        }
        for (const Timer &t : timers_)
        {
            m.Mark(t.function);
            m.Mark(t.self);
            for (const Value &v : t.args)
                m.Mark(v);
        }
        for (const Loader &l : loaders_)
            m.Mark(l.object);
        for (const Value &v : stack_)
            m.Mark(v);
        for (const Value &v : globalRegisters_)
            m.Mark(v);
    }

    void Vm::CollectGarbage(bool force)
    {
        if (callDepth_ > 0 || (!force && cellCount_ < nextCollection_))
            return;
        Marker m;
        MarkRoots(m);
        m.Drain();
        Cell **link = &cells_;
        while (*link)
        {
            Cell *cell = *link;
            if (cell->marked)
            {
                cell->marked = false;
                link = &cell->next;
            }
            else
            {
                *link = cell->next;
                delete cell;
                cellCount_--;
            }
        }
        for (auto &[text, name] : nameTable_)
            name->string->marked = false;
        nextCollection_ = std::max<size_t>(200000, cellCount_ * 2);
    }

    // ---------------------------------------------------------------------- reports

    void Vm::Report(const std::string &key, const char *fmt, ...)
    {
        if (!reported_.insert(key).second)
            return;
        char buffer[1024];
        va_list args;
        va_start(args, fmt);
        std::vsnprintf(buffer, sizeof(buffer), fmt, args);
        va_end(args);
        statistics.reports++;
        host_.Report(buffer);
    }

    void Vm::Missing(const char *what) { Report(std::string("missing:") + what, "%s is not implemented", what); }

    // ---------------------------------------------------------------------- conversions

    // jb_mp_s: 0x100CC680
    bool Vm::ToBoolean(const Value &v)
    {
        switch (v.kind)
        {
        case Kind::Boolean: return v.b;
        case Kind::Number: return v.d != 0.0 && !std::isnan(v.d);
        case Kind::String: return !v.s->text.empty();
        case Kind::Object:
            if (v.o->type == ObjectType::Node)
                return static_cast<NodeObject *>(Live(v.o))->node != nullptr;
            return true;
        default: return false;
        }
    }

    // Calls a conversion method of an object. False when it has none.
    bool Vm::Convert(Object *o, const Name *name, Value &out)
    {
        Value method;
        Object *holder = nullptr;
        if (!Find(o, name, method, &holder))
            return false;
        out = method.IsObject() && method.o->type == ObjectType::Function
                  ? CallFunction(static_cast<FunctionObject *>(method.o), Value(o), {}, holder)
                  : Value();
        return true;
    }

    // jb_mp_s: 0x100CD6F0. Only valueOf counts, and what it gives may be an object again.
    Value Vm::ToPrimitive(const Value &v)
    {
        if (!v.IsObject())
            return v;
        Value out;
        return Convert(Live(v.o), names.valueOf, out) ? out : Str(ToText(v));
    }

    // jb_mp_s: 0x100CC1B0
    double Vm::ToNumber(const Value &v)
    {
        switch (v.kind)
        {
        case Kind::Number: return v.d;
        case Kind::Boolean: return v.b ? 1.0 : 0.0;
        case Kind::String: return TextToNumber(v.s->text);
        case Kind::Object:
        {
            if (v.o->type == ObjectType::Node)
                return NaN;
            Value p;
            if (!Convert(Live(v.o), names.valueOf, p))
                return 0.0;
            return p.IsObject() ? NaN : ToNumber(p);
        }
        default: return NaN;
        }
    }

    // jb_mp_s: 0x100CBD80
    std::string Vm::ToText(const Value &v)
    {
        switch (v.kind)
        {
        case Kind::Null: return "null";
        case Kind::Boolean: return v.b ? "true" : "false";
        case Kind::Number: return NumberToText(v.d);
        case Kind::String: return v.s->text;
        case Kind::Object:
        {
            Object *o = Live(v.o);
            if (o->type == ObjectType::Function)
                return "[type Function]";
            Value p;
            if (Convert(o, names.toString, p))
                return p.IsObject() ? "[object Object]" : ToText(p);
            if (o->type == ObjectType::Node)
            {
                const NodeObject *clip = static_cast<NodeObject *>(o);
                return clip->node ? PathOf(clip->node) : clip->path;
            }
            return "[object Object]";
        }
        default: return "undefined";
        }
    }

    Object *Vm::ToObject(const Value &v)
    {
        switch (v.kind)
        {
        case Kind::Object: return Live(v.o);
        case Kind::String: return Make<BoxedObject>(protos.string, v);
        case Kind::Number: return Make<BoxedObject>(protos.number, v);
        case Kind::Boolean: return Make<BoxedObject>(protos.boolean, v);
        default: return nullptr;
        }
    }

    const char *Vm::TypeOf(const Value &v)
    {
        switch (v.kind)
        {
        case Kind::Null: return "null";
        case Kind::Boolean: return "boolean";
        case Kind::Number: return "number";
        case Kind::String: return "string";
        case Kind::Object:
            if (v.o->type == ObjectType::Function)
                return "function";
            return v.o->type == ObjectType::Node && (static_cast<NodeObject *>(v.o)->kind == NodeKind::Clip ||
                                                     !static_cast<NodeObject *>(Live(v.o))->node)
                       ? "movieclip"
                       : "object";
        default: return "undefined";
        }
    }

    // jb_mp_s: 0x100CCD10. The left side decides how the two are compared, so a == b is not always b == a.
    bool Vm::LooselyEqual(const Value &a, const Value &b)
    {
        if (a.IsNullish() || b.IsNullish())
            return a.IsNullish() && b.IsNullish();
        const bool isNode = b.IsObject() && b.o->type == ObjectType::Node;
        switch (a.kind)
        {
        case Kind::Boolean: return LooselyEqual(Value(ToNumber(a)), b);
        case Kind::Number:
        {
            if (b.IsObject() && !isNode)
            {
                const Value p = ToPrimitive(b);
                return !p.IsObject() && LooselyEqual(a, p);
            }
            if (a.integer && (!b.IsNumber() || b.integer))
                return NumberToInt32(a.d) == ToInt32(b); // so 0 is equal to a text that is no number
            const double y = ToNumber(b);
            return std::isnan(a.d) || std::isnan(y) ? std::isnan(a.d) && std::isnan(y) : a.d == y;
        }
        case Kind::String:
        {
            if (b.IsNumber())
                return LooselyEqual(Value(ToNumber(a)), b);
            if (b.IsBoolean())
                return LooselyEqual(a, Value(ToNumber(b)));
            if (b.IsObject() && !isNode)
            {
                const Value p = ToPrimitive(b);
                return !p.IsObject() && LooselyEqual(a, p);
            }
            return a.s->text == ToText(b);
        }
        case Kind::Object:
        {
            if (a.o->type == ObjectType::Node) // clips are the same when their paths are
                return isNode && (Live(a.o) == Live(b.o) || ToText(a) == ToText(b));
            if (b.IsObject())
                return a.o == b.o;
            const Value p = ToPrimitive(a);
            return !p.IsObject() && LooselyEqual(p, b);
        }
        default: return false;
        }
    }

    // jb_mp_s: 0x10071380
    bool Vm::StrictlyEqual(const Value &a, const Value &b)
    {
        return a.kind == b.kind && LooselyEqual(a, b);
    }

    // jb_mp_s: 0x100CD180
    Value Vm::LessThan(const Value &a, const Value &b)
    {
        const Value x = ToPrimitive(a), y = ToPrimitive(b);
        if (x.IsString() && y.IsString())
            return Value(x.s->text < y.s->text);
        const double m = ToNumber(x), n = ToNumber(y);
        if (std::isnan(m) || std::isnan(n))
            return Value();
        return Value(m < n);
    }

    // jb_mp_s: 0x100CCAE0
    Value Vm::Add(const Value &a, const Value &b)
    {
        const Value x = ToPrimitive(a), y = ToPrimitive(b);
        if (!x.IsString() && !y.IsString())
            return Value(ToNumber(x) + ToNumber(y));
        std::string text = ToText(x);
        text += ToText(y);
        return Str(std::move(text));
    }

    bool Vm::InstanceOf(const Value &v, Object *constructor)
    {
        if (!v.IsObject() || !constructor)
            return false;
        Value wanted;
        if (!Find(constructor, names.prototype, wanted) || !wanted.IsObject())
            return false;
        int depth = 0;
        for (const Object *at = Live(v.o)->proto; at && depth < 256; at = at->proto, depth++)
        {
            if (at == wanted.o)
                return true;
            const Property *interfaces = at->properties.Find(names.implements_);
            if (!interfaces || !interfaces->value.IsObject() || interfaces->value.o->type != ObjectType::Array)
                continue;
            for (const Value &i : static_cast<const ArrayObject *>(interfaces->value.o)->items)
                if (i.IsObject() && i.o == wanted.o)
                    return true;
        }
        return false;
    }

    std::string Vm::Describe(const Value &v)
    {
        if (!v.IsObject())
            return v.IsString() ? "\"" + v.s->text + "\"" : ToText(v);
        if (v.o->type == ObjectType::Node)
            return ToText(v);
        if (v.o->type == ObjectType::Function)
        {
            const Name *name = static_cast<FunctionObject *>(v.o)->name;
            return name && !name->text.empty() ? "function " + name->text : "function";
        }
        const Property *message = v.o->properties.Find(names.message);
        return message ? ToText(message->value) : "object";
    }

    // ---------------------------------------------------------------------- nodes

    NodeObject *Vm::ObjectOf(Node *node)
    {
        const auto it = nodes_.find(node);
        if (it != nodes_.end())
            return it->second;
        const NodeKind kind = host_.KindOf(node);
        NodeObject *object = Make<NodeObject>(kind == NodeKind::Text ? protos.textField : protos.movieClip, node, kind);
        nodes_.emplace(node, object);
        return object;
    }

    Object *Vm::Live(Object *o)
    {
        if (o->type != ObjectType::Node)
            return o;
        const NodeObject *dead = static_cast<NodeObject *>(o);
        if (dead->node || dead->path.empty())
            return o;
        Node *now = FindNode(dead->path);
        return now ? ObjectOf(now) : o;
    }

    Node *Vm::NodeOf(const Value &v)
    {
        if (v.IsString())
            return FindNode(v.s->text);
        if (!v.IsObject() || v.o->type != ObjectType::Node)
            return nullptr;
        return static_cast<NodeObject *>(Live(v.o))->node;
    }

    std::string Vm::PathOf(Node *node)
    {
        std::string path;
        for (Node *at = node; at;)
        {
            Node *parent = host_.ParentOf(at);
            if (!parent)
                return "_level0" + path;
            path.insert(0, "." + host_.NameOf(at));
            at = parent;
        }
        return path;
    }

    Node *Vm::FindNode(const std::string &path, Node *from)
    {
        if (!from)
            from = host_.Level(0);
        if (path.empty())
            return from;
        size_t at = 0;
        if (path[0] == '/')
        {
            from = host_.Level(0);
            at = 1;
        }
        while (from && at < path.size())
        {
            const size_t end = path.find_first_of("./:", at);
            std::string part = path.substr(at, end == std::string::npos ? std::string::npos : end - at);
            at = end == std::string::npos ? path.size() : end + 1;
            if (part.empty() && path.compare(end, 3, "../") != 0 && path.compare(end, 2, "..") != 0)
                continue;
            if (part.empty()) // ".."
            {
                from = host_.ParentOf(from);
                at = end + 2 < path.size() ? end + 3 : path.size();
            }
            else if (part == "_root" || part == "_level0")
                from = host_.Level(0);
            else if (part == "_parent")
                from = host_.ParentOf(from);
            else if (part != "this")
                from = host_.ChildByName(from, part);
        }
        return from;
    }

    void Vm::NodeRemoved(Node *node)
    {
        const auto it = nodes_.find(node);
        if (it == nodes_.end())
            return;
        NodeObject *object = it->second;
        object->path = PathOf(node);
        Guard([&] { FireEvent(object, ClipEvent::Unload); });
        object->node = nullptr;
        nodes_.erase(node);
    }

    FunctionObject *Vm::RegisteredClass(const std::string &linkage) const
    {
        const auto it = classes_.find(linkage);
        return it != classes_.end() ? it->second : nullptr;
    }

    void Vm::RegisterClass(const std::string &linkage, FunctionObject *f)
    {
        if (f)
            classes_[linkage] = f;
        else
            classes_.erase(linkage);
    }

    // ---------------------------------------------------------------------- the queue

    void Vm::Push(Priority priority, QueueEntry entry)
    {
        entry.session = session_;
        queue_[size_t(priority)].push_back(std::move(entry));
        queued_++;
    }

    void Vm::QueueActions(Node *clip, const CodeBlock *block, Priority priority)
    {
        QueueEntry entry;
        entry.kind = QueueEntry::Kind::Actions;
        entry.clip = ObjectOf(clip);
        entry.block = block;
        Push(priority, std::move(entry));
    }

    void Vm::QueueConstruct(Node *clip, const std::string &linkage)
    {
        if (linkage.empty())
            return;
        QueueEntry entry;
        entry.clip = ObjectOf(clip);
        if (FunctionObject *f = RegisteredClass(linkage))
        {
            entry.function = f;
            entry.kind = QueueEntry::Kind::SetClass;
            Push(Priority::SetClass, entry);
            entry.kind = QueueEntry::Kind::Construct;
        }
        else
        {
            entry.kind = QueueEntry::Kind::ConstructByName;
            entry.linkage = linkage;
        }
        Push(Priority::Construct, std::move(entry));
    }

    bool Vm::QueueEvent(Node *clip, ClipEvent event, Priority priority)
    {
        // Load waits for the constructors, which may bring the handler; for the others it has to be there already.
        if (event != ClipEvent::Load)
        {
            if (!nodes_.count(clip))
                return false;
            Value handler;
            if (!Find(ObjectOf(clip), Intern(EventName(event)), handler) || !handler.IsObject())
                return false;
        }
        QueueEntry entry;
        entry.kind = QueueEntry::Kind::Event;
        entry.clip = ObjectOf(clip);
        entry.event = event;
        Push(priority, std::move(entry));
        return true;
    }

    void Vm::ReleaseLoadEvents()
    {
        auto &load = queue_[size_t(Priority::Load)];
        auto &frame = queue_[size_t(Priority::Frame)];
        std::move(load.begin(), load.end(), std::back_inserter(frame));
        load.clear();
    }

    bool Vm::PopEntry(QueueEntry &entry, uint32_t session)
    {
        for (auto &list : queue_)
        {
            const auto it = session ? std::find_if(list.begin(), list.end(),
                                                   [session](const QueueEntry &e) { return e.session == session; })
                                    : list.begin();
            if (it == list.end())
                continue;
            entry = std::move(*it);
            list.erase(it);
            queued_--;
            return true;
        }
        return false;
    }

    template <typename Fn> void Vm::Guard(Fn &&fn)
    {
        const size_t stackSize = stack_.size();
        const int depth = callDepth_;
        const bool outermost = depth == 0;
        if (outermost)
        {
            instructionLimit_ = statistics.instructions + 50'000'000;
            nativeStack_ = reinterpret_cast<uintptr_t>(&stackSize);
        }
        try
        {
            fn();
        }
        catch (const ScriptAbort &)
        {
            callDepth_ = depth;
            stack_.resize(stackSize);
            if (!outermost)
                throw;
            statistics.uncaughtErrors++;
        }
        callDepth_ = depth;
        stack_.resize(stackSize);
    }

    void Vm::RunEntry(const QueueEntry &entry)
    {
        NodeObject *clip = static_cast<NodeObject *>(entry.clip ? Live(entry.clip) : nullptr);
        if (entry.clip && !clip->node)
            return;
        Guard([&] {
            switch (entry.kind)
            {
            case QueueEntry::Kind::Actions:
                RunBlock(*entry.block, clip);
                break;
            case QueueEntry::Kind::Event:
                FireEvent(clip, entry.event);
                break;
            case QueueEntry::Kind::SetClass:
                ApplyClass(clip, entry.function);
                break;
            case QueueEntry::Kind::Construct:
                CallFunction(entry.function, Value(clip), {}, clip->proto, true);
                break;
            case QueueEntry::Kind::ConstructByName:
                if (FunctionObject *f = RegisteredClass(entry.linkage))
                {
                    ApplyClass(clip, f);
                    CallFunction(f, Value(clip), {}, clip->proto, true);
                }
                break;
            }
        });
    }

    void Vm::RunQueue()
    {
        QueueEntry entry;
        for (int count = 0; PopEntry(entry, 0); count++)
        {
            if (count > 100000)
            {
                Report("queueloop", "scripts kept queueing work; %zu entries dropped", queued_);
                for (auto &list : queue_)
                    list.clear();
                queued_ = 0;
                return;
            }
            RunEntry(entry);
        }
    }

    void Vm::RunSession(uint32_t session)
    {
        QueueEntry entry;
        while (PopEntry(entry, session))
            RunEntry(entry);
    }

    void Vm::ApplyClass(NodeObject *clip, FunctionObject *f)
    {
        const Value prototype = Get(Value(f), names.prototype);
        if (prototype.IsObject())
            clip->proto = prototype.o;
    }

    void Vm::FireEvent(NodeObject *clip, ClipEvent event)
    {
        Value handler;
        Object *holder = nullptr;
        if (Find(clip, Intern(EventName(event)), handler, &holder) && handler.IsObject() &&
            handler.o->type == ObjectType::Function)
            CallFunction(static_cast<FunctionObject *>(handler.o), Value(clip), {}, holder);
    }

    // ---------------------------------------------------------------------- calls from outside a script

    Value Vm::CallSafely(FunctionObject *f, const Value &self, Args args, Object *holder)
    {
        Value result;
        Guard([&] { result = CallFunction(f, self, args, holder); });
        return result;
    }

    Value Vm::CallMember(Object *o, const Name *name, Args args)
    {
        Value method;
        Object *holder = nullptr;
        if (!Find(o, name, method, &holder) || !method.IsObject() || method.o->type != ObjectType::Function)
            return Value();
        return CallFunction(static_cast<FunctionObject *>(method.o), Value(Live(o)), args, holder);
    }

    void Vm::Broadcast(Object *broadcaster, const Name *event, Args args)
    {
        Value list;
        if (!Find(broadcaster, names.listeners, list) || !list.IsObject() || list.o->type != ObjectType::Array)
            return;
        const std::vector<Value> listeners = static_cast<ArrayObject *>(list.o)->items;
        for (const Value &listener : listeners)
        {
            if (!listener.IsObject())
                continue;
            Guard([&] { CallMember(listener.o, event, args); });
        }
    }

    uint32_t Vm::AddTimer(FunctionObject *f, const Value &self, const Name *method, double interval, bool repeat,
                          Args args)
    {
        Timer &t = timers_.emplace_back();
        t.id = ++lastTimer_;
        t.function = f;
        t.self = self;
        t.method = method;
        t.interval = std::isfinite(interval) ? std::max(0.0, interval) : 0.0;
        t.next = host_.Milliseconds() + t.interval;
        t.repeat = repeat;
        t.args.assign(args.begin(), args.end());
        return t.id;
    }

    void Vm::RemoveTimer(uint32_t id)
    {
        std::erase_if(timers_, [id](const Timer &t) { return t.id == id; });
    }

    // jb_mp_s: 0x100CF850. No interval is shorter than a tenth of a frame (`longest`), and one that was missed keeps its beat.
    double Vm::RunTimers(double now, double longest)
    {
        std::vector<uint32_t> due;
        for (const Timer &t : timers_)
            if (t.next <= now)
                due.push_back(t.id);
        for (const uint32_t id : due)
        {
            const auto it = std::find_if(timers_.begin(), timers_.end(), [id](const Timer &t) { return t.id == id; });
            if (it == timers_.end())
                continue;
            const Timer timer = *it;
            if (timer.repeat)
            {
                const int interval = std::max(int(it->interval), int(longest / 10.0));
                const double late = interval > 0 ? double(int(now - it->next + interval) / interval) * interval : 0.0;
                it->next = late > 0.0 ? it->next + late : now;
            }
            else
                timers_.erase(it);
            if (timer.method)
                Guard([&] { CallMember(timer.self.o, timer.method, timer.args); });
            else
                CallSafely(timer.function, timer.self, timer.args);
        }
        for (const Timer &t : timers_)
            longest = std::min(longest, t.next - now);
        return longest;
    }

    uint32_t Vm::AddLoader(Object *listener)
    {
        for (const Loader &l : loaders_)
            if (l.object == listener)
                return l.id;
        loaders_.push_back({++lastLoader_, listener});
        return lastLoader_;
    }

    void Vm::MovieLoaded(uint32_t loader, Node *clip, uint32_t bytes)
    {
        const auto it = std::find_if(loaders_.begin(), loaders_.end(), [&](const Loader &l) { return l.id == loader; });
        if (it == loaders_.end())
            return;
        Object *object = it->object;
        const Value target = ValueOf(clip);
        const Value progress[] = {target, Value(bytes), Value(bytes)};
        const Value complete[] = {target, Value(0)};
        Broadcast(object, Intern("onLoadStart"), {&target, 1});
        Broadcast(object, Intern("onLoadProgress"), progress);
        Broadcast(object, Intern("onLoadComplete"), complete);
        Broadcast(object, Intern("onLoadInit"), {&target, 1});
    }

    void Vm::MovieFailed(uint32_t loader, Node *target, const char *why)
    {
        const auto it = std::find_if(loaders_.begin(), loaders_.end(), [&](const Loader &l) { return l.id == loader; });
        if (it == loaders_.end())
            return;
        const Value args[] = {ValueOf(target), Str(why), Value(0)};
        Broadcast(it->object, Intern("onLoadError"), args);
    }

    // ---------------------------------------------------------------------- input

    void Vm::KeyDown(int code, uint32_t character)
    {
        lastKeyCode = code;
        lastKeyCharacter = character;
        Broadcast(keyObject, Intern("onKeyDown"), {});
    }

    void Vm::KeyUp(int code, uint32_t character)
    {
        lastKeyCode = code;
        lastKeyCharacter = character;
        Broadcast(keyObject, Intern("onKeyUp"), {});
    }

    // The player has told the clips by now.
    void Vm::MouseDown(int button)
    {
        const Value args[] = {Value(button)};
        Broadcast(mouseObject, Intern("onMouseDown"), args);
    }

    void Vm::MouseUp(int button)
    {
        const Value args[] = {Value(button)};
        Broadcast(mouseObject, Intern("onMouseUp"), args);
    }

    void Vm::MouseMove() { Broadcast(mouseObject, Intern("onMouseMove"), {}); }

    void Vm::MouseWheel(int delta, Node *over)
    {
        const Value args[] = {Value(delta), ValueOf(over)};
        Broadcast(mouseObject, Intern("onMouseWheel"), args);
    }

    void Vm::FocusChanged(Node *from, Node *to)
    {
        const Value was = ValueOf(from), is = ValueOf(to);
        if (from)
            Guard([&] { CallMember(was.o, "onKillFocus", {&is, 1}); });
        if (to)
            Guard([&] { CallMember(is.o, "onSetFocus", {&was, 1}); });
        const Value args[] = {was.IsUndefined() ? Value::Null() : was, is.IsUndefined() ? Value::Null() : is};
        Broadcast(selectionObject, Intern("onSetFocus"), args);
    }

    void Vm::StageResized() { Broadcast(stageObject, Intern("onResize"), {}); }

    // ---------------------------------------------------------------------- the game's side

    Object *Vm::FirstOfPath(std::string_view part, Object *from)
    {
        if (part == "_global")
            return global_;
        if (part == "_root" || part == "_level0" || !from)
            return ObjectOf(host_.Level(0));
        if (part == "this")
            return from;
        const Name *name = Intern(part);
        Value found;
        if (Find(from, name, found) || Find(global_, name, found))
            return found.IsObject() ? Live(found.o) : nullptr;
        return nullptr;
    }

    bool Vm::ResolvePath(std::string_view path, Object *&owner, const Name *&name, Object *from)
    {
        owner = nullptr;
        bool first = true;
        size_t at = 0;
        if (!path.empty() && path[0] == '/')
        {
            owner = ObjectOf(host_.Level(0));
            first = false;
            at = 1;
        }
        for (;;)
        {
            if (path.substr(at, 2) == ".." && (at + 2 == path.size() || path[at + 2] == '/' || path[at + 2] == ':'))
            {
                Node *node = NodeOf(Value(owner ? owner : from));
                node = node ? host_.ParentOf(node) : nullptr;
                if (!node || at + 2 == path.size())
                    return false;
                owner = ObjectOf(node);
                first = false;
                at += 3;
                continue;
            }
            const size_t end = path.find_first_of("./:", at);
            const std::string_view part = path.substr(at, end == std::string_view::npos ? end : end - at);
            if (end == std::string_view::npos)
            {
                name = Intern(part);
                if (first)
                    owner = from;
                return owner != nullptr;
            }
            if (!part.empty())
            {
                if (first)
                    owner = FirstOfPath(part, from);
                else
                {
                    Value found;
                    owner = Find(owner, Intern(part), found) && found.IsObject() ? Live(found.o) : nullptr;
                }
                if (!owner)
                    return false;
                first = false;
            }
            at = end + 1;
        }
    }

    Value Vm::FromGame(const GameValue &v)
    {
        switch (v.kind)
        {
        case GameValue::Kind::Null: return Value::Null();
        case GameValue::Kind::Boolean: return Value(v.boolean);
        case GameValue::Kind::Number: return Value(v.number);
        case GameValue::Kind::Text: return Str(v.text);
        default: return Value();
        }
    }

    GameValue Vm::ToGame(const Value &v)
    {
        GameValue out;
        switch (v.kind)
        {
        case Kind::Null: out.kind = GameValue::Kind::Null; break;
        case Kind::Boolean: out = GameValue(v.b); break;
        case Kind::Number: out = GameValue(v.d); break;
        case Kind::String: out = GameValue(v.s->text); break;
        case Kind::Object: out = GameValue(ToText(v)); break;
        default: break;
        }
        return out;
    }

    bool Vm::SetVariable(const std::string &path, const GameValue &value)
    {
        Node *root = host_.Level(0);
        Object *owner = nullptr;
        const Name *name = nullptr;
        bool done = false;
        if (root)
            Guard([&] {
                if (!ResolvePath(path, owner, name, ObjectOf(root)))
                    return;
                Set(owner, name, FromGame(value));
                done = true;
            });
        return done;
    }

    bool Vm::GetVariable(const std::string &path, GameValue &value)
    {
        Node *root = host_.Level(0);
        bool done = false;
        if (root)
            Guard([&] {
                Object *owner = nullptr;
                const Name *name = nullptr;
                Value found;
                if (ResolvePath(path, owner, name, ObjectOf(root)) &&
                    (Find(owner, name, found) || (owner == ObjectOf(root) && Find(global_, name, found))))
                {
                    value = ToGame(found);
                    done = true;
                }
            });
        return done;
    }

    bool Vm::SetArrayElement(const std::string &path, uint32_t index, const GameValue &value)
    {
        Node *root = host_.Level(0);
        bool done = false;
        if (root)
            Guard([&] {
                Object *owner = nullptr;
                const Name *name = nullptr;
                if (!ResolvePath(path, owner, name, ObjectOf(root)))
                    return;
                Value array;
                if (!Find(owner, name, array) || !array.IsObject() || array.o->type != ObjectType::Array)
                {
                    array = Value(NewArray());
                    Set(owner, name, array);
                }
                Set(array.o, InternIndex(index), FromGame(value));
                done = true;
            });
        return done;
    }

    bool Vm::GetArrayElement(const std::string &path, uint32_t index, GameValue &value)
    {
        Node *root = host_.Level(0);
        bool done = false;
        if (root)
            Guard([&] {
                Object *owner = nullptr;
                const Name *name = nullptr;
                Value array;
                if (ResolvePath(path, owner, name, ObjectOf(root)) && Find(owner, name, array) && array.IsObject() &&
                    array.o->type == ObjectType::Array && index < static_cast<ArrayObject *>(array.o)->items.size())
                {
                    value = ToGame(static_cast<ArrayObject *>(array.o)->At(index));
                    done = true;
                }
            });
        return done;
    }

    uint32_t Vm::ArrayLength(const std::string &path)
    {
        Node *root = host_.Level(0);
        uint32_t length = 0;
        if (root)
            Guard([&] {
                Object *owner = nullptr;
                const Name *name = nullptr;
                Value array;
                if (ResolvePath(path, owner, name, ObjectOf(root)) && Find(owner, name, array) && array.IsObject() &&
                    array.o->type == ObjectType::Array)
                    length = uint32_t(static_cast<ArrayObject *>(array.o)->items.size());
            });
        return length;
    }

    bool Vm::Invoke(const std::string &path, const std::vector<GameValue> &args, GameValue *result)
    {
        Node *root = host_.Level(0);
        bool done = false;
        if (root)
            Guard([&] {
                Object *owner = nullptr;
                const Name *name = nullptr;
                Value method;
                Object *holder = nullptr;
                if (!ResolvePath(path, owner, name, ObjectOf(root)))
                    return;
                if (!Find(owner, name, method, &holder) && owner == ObjectOf(root))
                    Find(global_, name, method, &holder);
                if (!method.IsObject() || method.o->type != ObjectType::Function)
                    return;
                std::vector<Value> values;
                values.reserve(args.size());
                for (const GameValue &a : args)
                    values.push_back(FromGame(a));
                done = true;
                const Value returned = CallFunction(static_cast<FunctionObject *>(method.o), Value(owner), values, holder);
                if (result)
                    *result = ToGame(returned);
            });
        return done;
    }
}
