#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "avm1_bytecode.h"
#include "avm1_vm.h"

namespace gfx::avm1
{
    constexpr int MaxCallDepth = 255;
    constexpr uintptr_t MaxNativeStack = 600 * 1024;

    const char *CodeReader::Text(uint32_t &length)
    {
        const uint32_t begin = std::min(at_, size_);
        uint32_t end = begin;
        while (end < size_ && data_[end])
            end++;
        length = end - begin;
        at_ = end + 1;
        return reinterpret_cast<const char *>(data_ + begin);
    }

    // One run of a function body or a block of frame actions.
    class Interpreter
    {
    public:
        Interpreter(Vm &vm, const CodeBlock &block, NodeObject *home)
            : vm_(vm), names_(vm.names), block_(block), home_(home), target_(home), stackBase_(vm.stack_.size())
        {
        }
        ~Interpreter() { vm_.stack_.resize(std::min(vm_.stack_.size(), stackBase_)); }
        Interpreter(const Interpreter &) = delete;
        Interpreter &operator=(const Interpreter &) = delete;

        Value RunTimeline()
        {
            self_ = home_;
            Execute(0, block_.size);
            return result_;
        }

        Value RunFunction(FunctionObject *f, const Value &self, Args args, Object *holder);

    private:
        // Runs [begin, end). Returns where to go on: `end`, or a place outside when a branch left the block.
        uint32_t Execute(uint32_t begin, uint32_t end);

        // --- the stack ---
        void Push(const Value &v) { vm_.stack_.push_back(v); }
        Value Pop()
        {
            if (vm_.stack_.size() <= stackBase_)
                return Value();
            const Value v = vm_.stack_.back();
            vm_.stack_.pop_back();
            return v;
        }
        double PopNumber() { return vm_.ToNumber(Pop()); }
        int32_t PopInt() { return vm_.ToInt32(Pop()); }
        std::string PopText() { return vm_.ToText(Pop()); }
        std::vector<Value> PopArgs()
        {
            const double wanted = PopNumber();
            const size_t available = vm_.stack_.size() - stackBase_;
            const size_t count = wanted > 0 ? std::min(size_t(wanted), available) : 0;
            std::vector<Value> args(count);
            for (Value &v : args)
                v = Pop();
            return args;
        }

        Value GetRegister(uint8_t index) const
        {
            if (hasRegisters_)
                return index < registers_.size() ? registers_[index] : Value();
            return index < vm_.globalRegisters_.size() ? vm_.globalRegisters_[index] : Value();
        }
        void SetRegister(uint8_t index, const Value &v)
        {
            if (hasRegisters_)
            {
                if (index < registers_.size())
                    registers_[index] = v;
            }
            else if (index < vm_.globalRegisters_.size())
                vm_.globalRegisters_[index] = v;
        }

        // --- variables ---
        Object *Locals()
        {
            if (!locals_)
            {
                locals_ = vm_.Make<Object>(nullptr);
                scope_ = vm_.Make<Scope>(scope_, locals_);
            }
            return locals_;
        }
        Object *Target() { return vm_.Live(target_); }
        Node *TargetNode() { return static_cast<NodeObject *>(Target())->node; }
        // The clip that timeline actions act on: none after a tellTarget that found nothing.
        Node *TimelineNode() { return targetValid_ ? TargetNode() : nullptr; }
        bool Lookup(const Name *name, Value &out, Object **owner, Object **holder = nullptr);
        bool ReadVariable(const Name *name, Value &out, Object **owner = nullptr, Object **holder = nullptr);
        void WriteVariable(const Name *name, const Value &v);
        void DefineLocal(const Name *name, const Value &v);
        bool DeleteVariable(const Name *name);
        Value MakeArguments();
        Value MakeSuper();

        // --- calls ---
        Value CallValue(const Value &callee, const Value &self, Args args, Object *holder, const char *what);
        Value CallMethod(const Value &target, const Value &name, Args args);
        Value DefineFunction(CodeReader &code, bool second);

        // --- timeline ---
        void GotoFrame(Node *clip, const Value &frame, bool play, int bias);
        void GetUrl(const std::string &url, const std::string &target, uint8_t method);
        void SetTarget(const std::string &path);

        Vm &vm_;
        const Names &names_;
        const CodeBlock &block_;
        NodeObject *const home_;
        NodeObject *target_;
        bool targetValid_ = true;
        const size_t stackBase_;

        Value self_;
        Args args_;
        FunctionObject *callee_ = nullptr;
        Object *holder_ = nullptr;
        Scope *scope_ = nullptr;
        Object *locals_ = nullptr;
        const ConstantPool *pool_ = nullptr;
        std::vector<Value> registers_;
        bool hasRegisters_ = false;
        bool returned_ = false;
        Value result_;
    };

    // ---------------------------------------------------------------------- variables

    // jb_mp_s: 0x100815E0
    bool Interpreter::Lookup(const Name *name, Value &out, Object **owner, Object **holder)
    {
        if (name == names_.this_)
        {
            out = self_;
            return true;
        }
        if (callee_)
        {
            if (name == names_.arguments)
            {
                out = MakeArguments();
                return true;
            }
            if (name == names_.super)
            {
                out = MakeSuper();
                return true;
            }
        }
        for (Scope *s = scope_; s; s = s->outer)
        {
            if (!s->object)
                return false; // inside a `with` of nothing no variable can be read
            if (vm_.Find(s->object, name, out, holder))
            {
                if (owner)
                    *owner = s->object->proto || s->object->type == ObjectType::Node ? s->object : nullptr;
                return true;
            }
        }
        Object *target = Target();
        if (vm_.Find(target, name, out, holder))
        {
            if (owner)
                *owner = target;
            return true;
        }
        if (name == names_.global)
        {
            out = Value(vm_.global_);
            return true;
        }
        if (name == names_.root || name == names_.level0)
        {
            out = vm_.ValueOf(vm_.host_.Level(0));
            return true;
        }
        if (!vm_.Find(vm_.global_, name, out, holder))
            return false;
        if (owner)
            *owner = vm_.global_;
        return true;
    }

    bool Interpreter::ReadVariable(const Name *name, Value &out, Object **owner, Object **holder)
    {
        if (owner)
            *owner = nullptr;
        if (Lookup(name, out, owner, holder))
            return true;
        if (!name->isPath)
            return false;
        // The first part of a path is an ordinary variable; the rest are members.
        const std::string &path = name->text;
        const size_t end = path.find_first_of("./:");
        Object *from = Target();
        Object *found = nullptr;
        const Name *last = nullptr;
        if (end > 0)
        {
            Value first;
            if (!Lookup(vm_.Intern(std::string_view(path).substr(0, end)), first, nullptr) || !first.IsObject())
                return false;
            const std::string_view rest = std::string_view(path).substr(end + 1);
            if (!vm_.ResolvePath(rest, found, last, vm_.Live(first.o)))
                return false;
        }
        else if (!vm_.ResolvePath(path, found, last, from))
            return false;
        if (owner)
            *owner = found;
        if (last->text.empty())
        {
            out = Value(found);
            return true;
        }
        return vm_.Find(found, last, out, holder);
    }

    // jb_mp_s: 0x10081CD0
    void Interpreter::WriteVariable(const Name *name, const Value &v)
    {
        if (name->isPath)
        {
            Object *owner = nullptr;
            const Name *last = nullptr;
            const std::string &path = name->text;
            const size_t end = path.find_first_of("./:");
            Value first;
            if (end > 0 && Lookup(vm_.Intern(std::string_view(path).substr(0, end)), first, nullptr) &&
                first.IsObject())
            {
                if (vm_.ResolvePath(std::string_view(path).substr(end + 1), owner, last, vm_.Live(first.o)))
                    vm_.Set(owner, last, v);
                return;
            }
            if (end == 0 && vm_.ResolvePath(path, owner, last, Target()))
                vm_.Set(owner, last, v);
            return;
        }
        for (Scope *s = scope_; s; s = s->outer)
        {
            if (s->object && vm_.Has(s->object, name))
            {
                vm_.Set(s->object, name, v);
                return;
            }
        }
        vm_.Set(Target(), name, v);
    }

    void Interpreter::DefineLocal(const Name *name, const Value &v)
    {
        if (!callee_)
        {
            WriteVariable(name, v);
            return;
        }
        Object *locals = Locals();
        Property *p = locals->properties.Find(name);
        (p ? *p : locals->properties.Add(name)).value = v;
    }

    bool Interpreter::DeleteVariable(const Name *name)
    {
        for (Scope *s = scope_; s; s = s->outer)
            if (s->object && vm_.Has(s->object, name))
                return vm_.Delete(s->object, name);
        return vm_.Delete(Target(), name) || vm_.Delete(vm_.global_, name);
    }

    Value Interpreter::MakeArguments()
    {
        ArrayObject *a = vm_.NewArray();
        a->items.assign(args_.begin(), args_.end());
        vm_.Define(a, "callee", Value(callee_), DontEnum);
        return Value(a);
    }

    Value Interpreter::MakeSuper()
    {
        Object *self = self_.IsObject() ? vm_.Live(self_.o) : nullptr;
        if (!self)
            return Value();
        Object *holder = holder_;
        if (!holder)
        {
            // Called without an object, through Function.apply for one: find whose method this is.
            int depth = 0;
            for (Object *at = self; at && !holder && depth < 256; at = at->proto, depth++)
                for (const Property &p : at->properties.All())
                    if (p.value.IsObject() && p.value.o == callee_)
                        holder = at;
            if (!holder)
                holder = self->proto;
        }
        if (!holder || !holder->proto)
            return Value();
        SuperObject *super = vm_.Make<SuperObject>(self, holder->proto);
        const Property *constructor = holder->properties.Find(names_.hiddenConstructor);
        Value f = constructor ? constructor->value : Value();
        if (!f.IsObject())
            vm_.Find(holder->proto, names_.constructor, f);
        if (f.IsObject() && f.o->type == ObjectType::Function)
            super->constructor = static_cast<FunctionObject *>(f.o);
        return Value(super);
    }

    // ---------------------------------------------------------------------- calls

    // jb_mp_s: 0x100C9810
    Value Interpreter::RunFunction(FunctionObject *f, const Value &self, Args args, Object *holder)
    {
        const ScriptFunction &script = *f->script;
        callee_ = f;
        // The old kind of function has no `this` of its own when it is called without an object.
        self_ = self.IsUndefined() && !script.isFunction2 ? Value(Target()) : self;
        args_ = args;
        holder_ = holder;
        scope_ = f->scope;
        pool_ = script.pool;
        if (script.isFunction2)
        {
            hasRegisters_ = true;
            registers_.resize(std::max<size_t>(script.registerCount, 1));
            uint8_t next = 1;
            if (script.flags & PreloadThis)
                SetRegister(next++, self_);
            if (script.flags & PreloadArguments)
                SetRegister(next++, MakeArguments());
            if (script.flags & PreloadSuper)
                SetRegister(next++, MakeSuper());
            if (script.flags & PreloadRoot)
                SetRegister(next++, vm_.ValueOf(vm_.host_.Level(0)));
            if (script.flags & PreloadParent)
                SetRegister(next++, vm_.Get(Value(Target()), names_.parent));
            if (script.flags & PreloadGlobal)
                SetRegister(next++, Value(vm_.global_));
        }
        for (size_t i = 0; i < script.parameters.size(); i++)
        {
            const ScriptFunction::Parameter &p = script.parameters[i];
            const Value v = i < args.size() ? args[i] : Value();
            if (p.reg)
                SetRegister(p.reg, v);
            else
                DefineLocal(p.name, v);
        }
        Execute(script.begin, script.end);
        return result_;
    }

    Value Vm::CallFunction(FunctionObject *f, const Value &self, Args args, Object *holder, bool constructing)
    {
        const uintptr_t here = reinterpret_cast<uintptr_t>(&holder);
        const uintptr_t used = nativeStack_ > here ? nativeStack_ - here : 0;
        if (callDepth_ >= MaxCallDepth || used > MaxNativeStack)
        {
            Report("recursion", "256 levels of recursion is reached in %s", Describe(Value(f)).c_str());
            throw ScriptAbort{};
        }
        callDepth_++;
        struct Leave
        {
            int &depth;
            ~Leave() { depth--; }
        } leave{callDepth_};
        if (f->native)
        {
            Call call{*this, self, args, f, constructing};
            return f->native(call);
        }
        NodeObject *home = f->home ? static_cast<NodeObject *>(Live(f->home)) : ObjectOf(host_.Level(0));
        Interpreter run(*this, *f->script->block, home);
        return run.RunFunction(f, self, args, holder);
    }

    void Vm::RunBlock(const CodeBlock &block, NodeObject *clip)
    {
        callDepth_++;
        struct Leave
        {
            int &depth;
            ~Leave() { depth--; }
        } leave{callDepth_};
        Interpreter(*this, block, clip).RunTimeline();
    }

    Object *Vm::Construct(FunctionObject *constructor, Args args)
    {
        const Value found = Get(Value(constructor), names.prototype);
        Object *prototype = found.IsObject() ? found.o : protos.object;
        AllocateFn allocate = constructor->allocate;
        for (Object *at = prototype; at && !allocate; at = at->proto)
        {
            const Property *base = at->properties.Find(names.hiddenConstructor);
            if (base && base->value.IsObject() && base->value.o->type == ObjectType::Function)
                allocate = static_cast<FunctionObject *>(base->value.o)->allocate;
        }
        Object *made = allocate ? allocate(*this, prototype) : Make<Object>(prototype);
        Define(made, names.hiddenConstructor->text, Value(constructor));
        const Value result = CallFunction(constructor, Value(made), args, prototype, true);
        return constructor->native && result.IsObject() ? result.o : made;
    }

    Value Interpreter::CallValue(const Value &callee, const Value &self, Args args, Object *holder, const char *what)
    {
        if (callee.IsObject() && callee.o->type == ObjectType::Function)
            return vm_.CallFunction(static_cast<FunctionObject *>(callee.o), self, args, holder);
        if (callee.IsObject() && callee.o->type == ObjectType::Super)
        {
            const SuperObject *super = static_cast<SuperObject *>(callee.o);
            return super->constructor
                       ? vm_.CallFunction(super->constructor, Value(super->self), args, super->proto, true)
                       : Value();
        }
        vm_.Report(std::string("notfunction:") + what, "%s: '%s' is not a function (%s)", block_.movie, what,
                   vm_.TypeOf(callee));
        return Value();
    }

    Value Interpreter::CallMethod(const Value &target, const Value &nameValue, Args args)
    {
        if (nameValue.IsUndefined() || (nameValue.IsString() && nameValue.s->text.empty()))
            return CallValue(target, self_, args, nullptr, "(expression)");
        const Name *name = vm_.NameOf(nameValue);
        if (target.IsNullish())
        {
            vm_.Report("methodofnothing:" + name->text, "%s: method '%s' called on %s", block_.movie,
                       name->text.c_str(), vm_.TypeOf(target));
            return Value();
        }
        Value method;
        Object *holder = nullptr;
        Value self = target;
        if (target.IsObject())
        {
            Object *o = vm_.Live(target.o);
            self = o->type == ObjectType::Super ? Value(static_cast<SuperObject *>(o)->self) : Value(o);
            vm_.Find(o, name, method, &holder);
        }
        else
        {
            Object *prototype = target.IsString()   ? vm_.protos.string
                                : target.IsNumber() ? vm_.protos.number
                                                    : vm_.protos.boolean;
            vm_.Find(prototype, name, method, &holder);
        }
        if (!method.IsObject())
        {
            vm_.Report("nomethod:" + name->text, "%s: no method '%s' on %s", block_.movie, name->text.c_str(),
                       vm_.Describe(target).c_str());
            return Value();
        }
        return CallValue(method, self, args, holder, name->text.c_str());
    }

    Value Interpreter::DefineFunction(CodeReader &code, bool second)
    {
        std::shared_ptr<const ScriptFunction> &cached = vm_.functions_[code.Here()];
        uint32_t length = 0;
        const char *text = code.Text(length);
        const Name *name = vm_.Intern({text, length});
        if (!cached)
        {
            auto made = std::make_shared<ScriptFunction>();
            made->block = &block_;
            made->isFunction2 = second;
            made->pool = pool_;
            const uint16_t count = code.U16();
            if (second)
            {
                made->registerCount = code.U8();
                made->flags = code.U16();
            }
            made->parameters.resize(count);
            for (ScriptFunction::Parameter &p : made->parameters)
            {
                p.reg = second ? code.U8() : uint8_t(0);
                text = code.Text(length);
                p.name = vm_.Intern({text, length});
            }
            const uint16_t size = code.U16();
            made->begin = code.At();
            made->end = std::min(made->begin + size, block_.size);
            cached = std::move(made);
        }
        code.Seek(cached->end);
        FunctionObject *f = vm_.Make<FunctionObject>(vm_.protos.function, cached, name);
        if (callee_)
            Locals(); // so that the closure sees locals which are made after it
        f->scope = scope_;
        f->home = target_;
        if (!name->text.empty())
        {
            // Also inside a function: a named function belongs to the timeline.
            vm_.Define(Target(), name->text, Value(f), 0);
            return Value();
        }
        return Value(f);
    }

    // ---------------------------------------------------------------------- timeline

    void Interpreter::GotoFrame(Node *clip, const Value &frame, bool play, int bias)
    {
        if (!clip)
            return;
        int number = 0;
        if (frame.IsString())
        {
            // "path:frame" is allowed as well.
            std::string text = frame.s->text;
            for (size_t colon = text.find(':'); colon != std::string::npos; colon = text.find(':', colon + 1))
            {
                if (Node *named = vm_.FindNode(text.substr(0, colon), clip))
                {
                    clip = named;
                    text.erase(0, colon + 1);
                    break;
                }
            }
            number = vm_.host_.FindLabel(clip, text);
            if (!number)
            {
                const double d = TextToNumber(text);
                if (std::isnan(d))
                {
                    vm_.Report("label:" + text, "%s: no frame label '%s' in %s", block_.movie, text.c_str(),
                               vm_.PathOf(clip).c_str());
                    return;
                }
                number = int(d);
            }
        }
        else if (frame.IsNumber())
            number = int(frame.d);
        else
            return;
        number += bias;
        vm_.host_.Goto(clip, std::max(1, number), play);
    }

    void Interpreter::GetUrl(const std::string &url, const std::string &target, uint8_t method)
    {
        constexpr std::string_view prefix = "FSCommand:";
        if (url.starts_with(prefix))
        {
            vm_.host_.FsCommand(url.substr(prefix.size()), target);
            return;
        }
        if (method & 0x80)
        {
            vm_.Missing("loadVariables");
            return;
        }
        Node *into = vm_.FindNode(target, TargetNode());
        if (!into || target.empty() || target[0] == '_')
        {
            if (target.rfind("_level", 0) != 0 || !into)
            {
                vm_.Report("geturl:" + url, "%s: getURL('%s', '%s') has nowhere to go", block_.movie, url.c_str(),
                           target.c_str());
                return;
            }
        }
        if (url.empty())
            vm_.host_.UnloadMovie(into);
        else
            vm_.host_.LoadMovie(into, url, 0);
    }

    void Interpreter::SetTarget(const std::string &path)
    {
        targetValid_ = true;
        if (path.empty())
        {
            target_ = home_;
            return;
        }
        Node *node = vm_.FindNode(path, TargetNode());
        if (node && vm_.host_.KindOf(node) == NodeKind::Clip)
        {
            target_ = vm_.ObjectOf(node);
            return;
        }
        target_ = home_;
        targetValid_ = false;
        vm_.Report("target:" + path, "%s: SetTarget(tellTarget) with invalid target '%s'", block_.movie,
                   path.c_str());
    }

    static const char *const PropertyNames[] = {
        "_x",      "_y",      "_xscale",      "_yscale", "_currentframe", "_totalframes", "_alpha",       "_visible",
        "_width",  "_height", "_rotation",    "_target", "_framesloaded", "_name",        "_droptarget",  "_url",
        "_highquality", "_focusrect", "_soundbuftime", "_quality", "_xmouse", "_ymouse"};

    // ---------------------------------------------------------------------- the loop

    // jb_mp_s: 0x1007B960
    uint32_t Interpreter::Execute(uint32_t begin, uint32_t end)
    {
        CodeReader code(block_.data, block_.size, begin);
        while (code.At() >= begin && code.At() < end && !returned_)
        {
            if (++vm_.statistics.instructions > vm_.instructionLimit_)
            {
                vm_.Report("toolong:" + std::string(block_.movie), "%s: a script in %s runs too long; stopped",
                           block_.movie, vm_.Describe(Value(Target())).c_str());
                throw ScriptAbort{};
            }
            const uint32_t at = code.At();
            const Op op = Op(code.U8());
            const uint32_t length = uint8_t(op) >= 0x80 ? code.U16() : 0;
            const uint32_t next = code.At() + length;
            switch (op)
            {
            case Op::End:
                returned_ = true;
                return end;

            // --- timeline ---
            case Op::NextFrame:
                if (Node *clip = TimelineNode())
                    vm_.host_.Goto(clip, vm_.host_.CurrentFrame(clip) + 1, false);
                break;
            case Op::PreviousFrame:
                if (Node *clip = TimelineNode())
                    vm_.host_.Goto(clip, std::max(1, vm_.host_.CurrentFrame(clip) - 1), false);
                break;
            case Op::Play:
                if (Node *clip = TimelineNode())
                    vm_.host_.Play(clip);
                break;
            case Op::Stop:
                if (Node *clip = TimelineNode())
                    vm_.host_.Stop(clip);
                break;
            case Op::ToggleQuality:
            case Op::StopSounds:
                break;
            case Op::GotoFrame:
                if (Node *clip = TimelineNode())
                    vm_.host_.Goto(clip, code.U16() + 1, false);
                break;
            case Op::GotoLabel:
            {
                uint32_t size = 0;
                const char *text = code.Text(size);
                GotoFrame(TimelineNode(), Value(vm_.Intern({text, size})->string), false, 0);
                break;
            }
            case Op::GotoFrame2:
            {
                const uint8_t flags = code.U8();
                const int bias = (flags & 2) ? code.U16() : 0;
                GotoFrame(TimelineNode(), Pop(), (flags & 1) != 0, bias);
                break;
            }
            case Op::Call:
            {
                const Value frame = Pop();
                Node *clip = TimelineNode();
                int number = 0;
                if (clip)
                    number = frame.IsString() ? vm_.host_.FindLabel(clip, frame.s->text) : vm_.ToInt32(frame);
                if (number > 0)
                {
                    const uint32_t outer = vm_.session_;
                    const uint32_t mine = vm_.session_ = ++vm_.lastSession_;
                    vm_.host_.QueueFrameActions(clip, number);
                    vm_.session_ = outer;
                    vm_.RunSession(mine);
                }
                break;
            }
            case Op::WaitForFrame: // everything is always loaded
                break;
            case Op::WaitForFrame2:
                Pop();
                break;
            case Op::SetTarget:
            {
                uint32_t size = 0;
                const char *text = code.Text(size);
                SetTarget(std::string(text, size));
                break;
            }
            case Op::SetTarget2:
            {
                const Value target = Pop();
                if (Node *node = target.IsObject() ? vm_.NodeOf(target) : nullptr)
                {
                    target_ = vm_.ObjectOf(node);
                    targetValid_ = true;
                }
                else
                    SetTarget(vm_.ToText(target));
                break;
            }
            case Op::GetURL:
            {
                uint32_t urlSize = 0, targetSize = 0;
                const char *url = code.Text(urlSize);
                const char *target = code.Text(targetSize);
                GetUrl(std::string(url, urlSize), std::string(target, targetSize), 0);
                break;
            }
            case Op::GetURL2:
            {
                const uint8_t method = code.U8();
                const std::string target = PopText();
                const std::string url = PopText();
                GetUrl(url, target, method);
                break;
            }
            case Op::GetProperty:
            {
                const int index = PopInt();
                const std::string path = PopText();
                Node *node = vm_.FindNode(path, TargetNode());
                Push(node && index >= 0 && index < int(std::size(PropertyNames))
                         ? vm_.Get(vm_.ValueOf(node), vm_.Intern(PropertyNames[index]))
                         : Value());
                break;
            }
            case Op::SetProperty:
            {
                const Value value = Pop();
                const int index = PopInt();
                const std::string path = PopText();
                Node *node = vm_.FindNode(path, TargetNode());
                if (node && index >= 0 && index < int(std::size(PropertyNames)))
                    vm_.Set(vm_.ObjectOf(node), vm_.Intern(PropertyNames[index]), value);
                break;
            }
            case Op::CloneSprite:
            {
                const int depth = PopInt();
                const std::string name = PopText();
                const Value source = Pop();
                Node *node = source.IsObject() ? vm_.NodeOf(source) : vm_.FindNode(vm_.ToText(source), TargetNode());
                if (node)
                    vm_.CreateNow([&] { return vm_.host_.Duplicate(node, name, depth); }, nullptr);
                break;
            }
            case Op::RemoveSprite:
            {
                const Value target = Pop();
                Node *node = target.IsObject() ? vm_.NodeOf(target) : vm_.FindNode(vm_.ToText(target), TargetNode());
                if (node && vm_.host_.DepthOf(node) >= 0)
                    vm_.host_.Remove(node);
                break;
            }
            case Op::StartDrag:
            {
                const Value target = Pop();
                DragBounds bounds;
                bounds.lockCenter = vm_.ToBoolean(Pop());
                bounds.bounded = vm_.ToBoolean(Pop());
                if (bounds.bounded)
                {
                    bounds.bottom = PopNumber() * 20.0;
                    bounds.right = PopNumber() * 20.0;
                    bounds.top = PopNumber() * 20.0;
                    bounds.left = PopNumber() * 20.0;
                }
                Node *node = target.IsObject() ? vm_.NodeOf(target) : vm_.FindNode(vm_.ToText(target), TargetNode());
                if (node)
                    vm_.host_.StartDrag(node, bounds);
                break;
            }
            case Op::EndDrag:
                vm_.host_.StopDrag();
                break;

            // --- arithmetic and logic ---
            case Op::Add:
            case Op::Add2:
            {
                const Value b = Pop(), a = Pop();
                Push(a.IsNumber() && b.IsNumber() ? Value(a.d + b.d) : vm_.Add(a, b));
                break;
            }
            case Op::Subtract:
            {
                const double b = PopNumber(), a = PopNumber();
                Push(Value(a - b));
                break;
            }
            case Op::Multiply:
            {
                const double b = PopNumber(), a = PopNumber();
                Push(Value(a * b));
                break;
            }
            case Op::Divide:
            {
                const double b = PopNumber(), a = PopNumber();
                Push(Value(a / b));
                break;
            }
            case Op::Modulo:
            {
                const double b = PopNumber(), a = PopNumber();
                Push(Value(b != 0.0 ? std::fmod(a, b) : 0.0)); // not NaN, as Flash has it
                break;
            }
            case Op::Increment:
                Push(vm_.Add(Pop(), Value(1))); // so a text gets a "1" behind it
                break;
            case Op::Decrement:
                Push(Value(PopNumber() - 1.0));
                break;
            case Op::Equals:
            case Op::Equals2:
            {
                const Value b = Pop(), a = Pop();
                Push(Value(vm_.LooselyEqual(a, b)));
                break;
            }
            case Op::StrictEquals:
            {
                const Value b = Pop(), a = Pop();
                Push(Value(vm_.StrictlyEqual(a, b)));
                break;
            }
            case Op::Less:
            case Op::Less2:
            {
                const Value b = Pop(), a = Pop();
                Push(vm_.LessThan(a, b));
                break;
            }
            case Op::Greater:
            {
                const Value b = Pop(), a = Pop();
                Push(vm_.LessThan(b, a));
                break;
            }
            case Op::And:
            {
                const bool b = vm_.ToBoolean(Pop()), a = vm_.ToBoolean(Pop());
                Push(Value(a && b));
                break;
            }
            case Op::Or:
            {
                const bool b = vm_.ToBoolean(Pop()), a = vm_.ToBoolean(Pop());
                Push(Value(a || b));
                break;
            }
            case Op::Not:
                Push(Value(!vm_.ToBoolean(Pop())));
                break;
            case Op::BitAnd:
            {
                const int32_t b = PopInt(), a = PopInt();
                Push(Value(a & b));
                break;
            }
            case Op::BitOr:
            {
                const int32_t b = PopInt(), a = PopInt();
                Push(Value(a | b));
                break;
            }
            case Op::BitXor:
            {
                const int32_t b = PopInt(), a = PopInt();
                Push(Value(a ^ b));
                break;
            }
            case Op::BitLShift:
            {
                const int32_t b = PopInt(), a = PopInt();
                Push(Value(int32_t(uint32_t(a) << (b & 31))));
                break;
            }
            case Op::BitRShift:
            {
                const int32_t b = PopInt(), a = PopInt();
                Push(Value(a >> (b & 31)));
                break;
            }
            case Op::BitURShift:
            {
                const int32_t b = PopInt(), a = PopInt();
                Push(Value(uint32_t(a) >> (b & 31)));
                break;
            }
            case Op::ToInteger:
                Push(Value(PopInt()));
                break;
            case Op::ToNumber:
                Push(Value(PopNumber()));
                break;
            case Op::RandomNumber:
            {
                const int32_t limit = std::max(1, PopInt());
                Push(Value(NextRandom() % uint32_t(limit)));
                break;
            }
            case Op::GetTime:
                Push(Value(std::floor(vm_.host_.Milliseconds())));
                break;

            // --- strings ---
            case Op::ToString:
            {
                const Value v = Pop();
                Push(v.IsString() ? v : vm_.Str(vm_.ToText(v)));
                break;
            }
            case Op::StringAdd:
            {
                const std::string b = PopText(), a = PopText();
                Push(vm_.Str(a + b));
                break;
            }
            case Op::StringEquals:
            {
                const std::string b = PopText(), a = PopText();
                Push(Value(a == b));
                break;
            }
            case Op::StringLess:
            {
                const std::string b = PopText(), a = PopText();
                Push(Value(a < b));
                break;
            }
            case Op::StringGreater:
            {
                const std::string b = PopText(), a = PopText();
                Push(Value(b < a));
                break;
            }
            case Op::StringLength:
            case Op::MBStringLength:
                Push(Value(String(PopText()).Length()));
                break;
            case Op::StringExtract:
            case Op::MBStringExtract:
            {
                const int32_t count = PopInt(), first = std::max(1, PopInt());
                const String text(PopText());
                const uint32_t from = uint32_t(first - 1);
                Push(vm_.Str(text.Slice(from, count < 0 ? 0xFFFFFFFFu : from + uint32_t(count))));
                break;
            }
            case Op::CharToAscii:
            {
                const std::string text = PopText();
                Push(Value(text.empty() ? 0 : int(int8_t(text[0])))); // the first byte, whatever it is
                break;
            }
            case Op::MBCharToAscii:
            {
                const std::string text = PopText();
                size_t position = 0;
                Push(Value(text.empty() ? 0u : NextUtf8(text, position)));
                break;
            }
            case Op::AsciiToChar:
            {
                const char character = char(PopInt());
                Push(vm_.Str(character ? std::string(1, character) : std::string()));
                break;
            }
            case Op::MBAsciiToChar:
            {
                const int32_t character = PopInt();
                std::string text;
                if (character > 0)
                    AppendUtf8(text, uint32_t(character));
                Push(vm_.Str(std::move(text)));
                break;
            }
            case Op::Trace:
                vm_.host_.Trace(PopText());
                break;

            // --- the stack ---
            case Op::Push:
                while (code.At() < next)
                {
                    const PushType type = PushType(code.U8());
                    switch (type)
                    {
                    case PushType::String:
                    {
                        uint32_t size = 0;
                        const char *text = code.Text(size);
                        Push(Value(vm_.Intern({text, size})->string));
                        break;
                    }
                    case PushType::Float: Push(Value(std::bit_cast<float>(code.U32()))); break;
                    case PushType::Null: Push(Value::Null()); break;
                    case PushType::Undefined: Push(Value()); break;
                    case PushType::Register: Push(GetRegister(code.U8())); break;
                    case PushType::Boolean: Push(Value(code.U8() != 0)); break;
                    case PushType::Double:
                    {
                        const uint64_t high = code.U32(); // the halves are swapped in the file
                        const uint64_t low = code.U32();
                        Push(Value(std::bit_cast<double>(high << 32 | low)));
                        break;
                    }
                    case PushType::Integer: Push(Value(int32_t(code.U32()))); break;
                    case PushType::Constant8:
                    case PushType::Constant16:
                    {
                        const uint32_t index = type == PushType::Constant8 ? code.U8() : code.U16();
                        if (pool_ && index < pool_->names.size())
                            Push(Value(pool_->names[index]->string));
                        else
                        {
                            vm_.Report("pool:" + std::string(block_.movie), "%s: constant %u is not in the pool",
                                       block_.movie, index);
                            Push(Value());
                        }
                        break;
                    }
                    default:
                        vm_.Report("pushtype", "%s: unknown push type %u", block_.movie, unsigned(type));
                        vm_.statistics.unknownOpcodes++;
                        code.Seek(next);
                        break;
                    }
                }
                break;
            case Op::Pop:
                Pop();
                break;
            case Op::PushDuplicate:
            {
                const Value v = Pop();
                Push(v);
                Push(v);
                break;
            }
            case Op::StackSwap:
            {
                const Value a = Pop(), b = Pop();
                Push(a);
                Push(b);
                break;
            }
            case Op::StoreRegister:
            {
                const Value v = Pop();
                Push(v);
                SetRegister(code.U8(), v);
                break;
            }
            case Op::ConstantPool:
            {
                std::unique_ptr<ConstantPool> &pool = vm_.pools_[code.Here()];
                if (!pool)
                {
                    pool = std::make_unique<ConstantPool>();
                    const uint16_t count = code.U16();
                    pool->names.reserve(count);
                    for (uint32_t i = 0; i < count && code.At() < next; i++)
                    {
                        uint32_t size = 0;
                        const char *text = code.Text(size);
                        pool->names.push_back(vm_.Intern({text, size}));
                    }
                }
                pool_ = pool.get();
                break;
            }

            // --- variables and members ---
            case Op::GetVariable:
            {
                Value out;
                ReadVariable(vm_.NameOf(Pop()), out);
                Push(out);
                break;
            }
            case Op::SetVariable:
            {
                const Value v = Pop();
                WriteVariable(vm_.NameOf(Pop()), v);
                break;
            }
            case Op::DefineLocal:
            {
                const Value v = Pop();
                DefineLocal(vm_.NameOf(Pop()), v);
                break;
            }
            case Op::DefineLocal2:
            {
                const Name *name = vm_.NameOf(Pop());
                if (callee_ && !vm_.Has(Locals(), name)) // on a timeline `var x;` does nothing
                    DefineLocal(name, Value());
                break;
            }
            case Op::GetMember:
            {
                const Value name = Pop(), object = Pop();
                if (object.IsObject() && object.o->type == ObjectType::Array && name.IsNumber() && name.d >= 0 &&
                    name.d == std::floor(name.d) && name.d < ArrayObject::MaxLength)
                    Push(static_cast<ArrayObject *>(object.o)->At(size_t(name.d)));
                else
                    Push(vm_.Get(object, vm_.NameOf(name)));
                break;
            }
            case Op::SetMember:
            {
                const Value v = Pop(), name = Pop(), object = Pop();
                if (object.IsObject())
                    vm_.Set(object.o, vm_.NameOf(name), v);
                break;
            }
            case Op::Delete:
            {
                const Name *name = vm_.NameOf(Pop());
                const Value object = Pop();
                Push(Value(object.IsObject() && vm_.Delete(object.o, name)));
                break;
            }
            case Op::Delete2:
                Push(Value(DeleteVariable(vm_.NameOf(Pop()))));
                break;
            case Op::Enumerate:
            case Op::Enumerate2:
            {
                Value object = Pop();
                if (op == Op::Enumerate)
                {
                    const Name *name = vm_.NameOf(object);
                    object = Value();
                    ReadVariable(name, object);
                }
                Push(Value::Null());
                if (object.IsObject())
                {
                    std::vector<const Name *> members;
                    vm_.Enumerate(object.o, members);
                    for (const Name *member : members)
                        Push(Value(member->string));
                }
                break;
            }
            case Op::InitArray:
            {
                ArrayObject *array = vm_.NewArray();
                array->items = PopArgs();
                Push(Value(array));
                break;
            }
            case Op::InitObject:
            {
                Object *object = vm_.NewObject();
                for (int32_t count = PopInt(); count > 0 && vm_.stack_.size() > stackBase_; count--)
                {
                    const Value v = Pop(), name = Pop();
                    if (name.IsString()) // a member that is named by a number gets lost
                        vm_.Set(object, vm_.NameOf(name), v);
                }
                Push(Value(object));
                break;
            }
            case Op::TypeOf:
                Push(Value(vm_.Intern(vm_.TypeOf(Pop()))->string));
                break;
            case Op::TargetPath:
            {
                Node *node = vm_.NodeOf(Pop());
                Push(node ? vm_.Str(vm_.PathOf(node)) : Value());
                break;
            }
            case Op::With:
            {
                const uint32_t size = code.U16();
                const Value object = Pop();
                Scope *outer = scope_;
                scope_ = vm_.Make<Scope>(scope_, object.IsObject() ? vm_.Live(object.o) : nullptr);
                const uint32_t to = Execute(next, std::min(next + size, end));
                scope_ = outer;
                code.Seek(to);
                continue;
            }

            // --- functions and classes ---
            case Op::DefineFunction:
            case Op::DefineFunction2:
            {
                const Value f = DefineFunction(code, op == Op::DefineFunction2);
                if (!f.IsUndefined())
                    Push(f);
                continue; // the reader is past the body already
            }
            case Op::CallFunction:
            {
                const Value nameValue = Pop();
                const std::vector<Value> args = PopArgs();
                if (nameValue.IsObject())
                {
                    Push(CallValue(nameValue, Value(), args, nullptr, "(expression)"));
                    break;
                }
                const Name *name = vm_.NameOf(nameValue);
                Value f;
                Object *owner = nullptr, *holder = nullptr;
                ReadVariable(name, f, &owner, &holder);
                Push(CallValue(f, Value(owner), args, owner ? holder : nullptr,
                               name->text.c_str()));
                break;
            }
            case Op::CallMethod:
            {
                const Value name = Pop(), object = Pop();
                const std::vector<Value> args = PopArgs();
                Push(CallMethod(object, name, args));
                break;
            }
            case Op::Return:
                result_ = Pop();
                returned_ = true;
                return end;
            case Op::NewObject:
            case Op::NewMethod:
            {
                const Value nameValue = Pop();
                Value f;
                const char *what = "(expression)";
                if (op == Op::NewObject)
                {
                    const Name *name = vm_.NameOf(nameValue);
                    what = name->text.c_str();
                    ReadVariable(name, f);
                }
                else
                {
                    const Value object = Pop();
                    if (nameValue.IsUndefined() || (nameValue.IsString() && nameValue.s->text.empty()))
                        f = object;
                    else
                    {
                        const Name *name = vm_.NameOf(nameValue);
                        what = name->text.c_str();
                        f = vm_.Get(object, name);
                    }
                }
                const std::vector<Value> args = PopArgs();
                if (f.IsObject() && f.o->type == ObjectType::Function)
                    Push(Value(vm_.Construct(static_cast<FunctionObject *>(f.o), args)));
                else
                {
                    vm_.Report(std::string("noclass:") + what, "%s: can't create object with unknown class '%s'",
                               block_.movie, what);
                    Push(Value());
                }
                break;
            }
            case Op::InstanceOf:
            {
                const Value constructor = Pop(), object = Pop();
                Push(Value(vm_.InstanceOf(object, constructor.AsObject())));
                break;
            }
            case Op::CastOp:
            {
                const Value object = Pop(), constructor = Pop();
                Push(vm_.InstanceOf(object, constructor.AsObject()) ? object : Value::Null());
                break;
            }
            case Op::ImplementsOp:
            {
                const Value constructor = Pop();
                const std::vector<Value> interfaces = PopArgs();
                const Value prototype = vm_.Get(constructor, names_.prototype);
                if (prototype.IsObject())
                {
                    ArrayObject *list = vm_.NewArray();
                    for (const Value &i : interfaces)
                        list->items.push_back(vm_.Get(i, names_.prototype));
                    vm_.Define(prototype.o, names_.implements_->text, Value(list));
                }
                break;
            }
            case Op::Extends:
            {
                const Value super = Pop(), sub = Pop();
                if (!super.IsObject() || !sub.IsObject() || super.o->type != ObjectType::Function)
                {
                    vm_.Report("extends", "%s: a class extends an unknown class", block_.movie);
                    break;
                }
                const Value superPrototype = vm_.Get(super, names_.prototype);
                Object *prototype = vm_.Make<Object>(superPrototype.AsObject());
                vm_.Define(prototype, names_.hiddenConstructor->text, super);
                vm_.Define(prototype, names_.constructor->text, sub, DontEnum);
                vm_.Set(sub.o, names_.prototype, Value(prototype));
                break;
            }
            // This player has no exceptions: `throw` does nothing, and a try block is only passed through.
            case Op::Throw:
            case Op::Try:
                vm_.Report("op" + std::to_string(int(op)), "%s: Unsupported opcode %02X", block_.movie, unsigned(op));
                break;

            // --- branches ---
            case Op::Jump:
                code.Seek(uint32_t(int32_t(next) + code.S16()));
                continue;
            case Op::If:
            {
                const int32_t offset = code.S16();
                if (vm_.ToBoolean(Pop()))
                {
                    code.Seek(uint32_t(int32_t(next) + offset));
                    continue;
                }
                break;
            }

            default:
                vm_.statistics.unknownOpcodes++;
                vm_.Report("op" + std::to_string(int(op)), "%s: unknown action 0x%02X at %u", block_.movie,
                           unsigned(op), at);
                break;
            }
            code.Seek(next);
        }
        return returned_ ? end : code.At();
    }
}
