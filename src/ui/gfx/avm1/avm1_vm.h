#pragma once

#include <array>
#include <deque>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "avm1_host.h"
#include "avm1_object.h"
#include "avm1_value.h"

namespace gfx::avm1
{
    // A script that ran too long or too deep.
    struct ScriptAbort
    {
    };

    // The queue the player and the scripts put work in. Lower runs first; equal priorities run in the order they
    // came. Whenever something new is queued the machine starts looking from the top again.
    enum class Priority : uint8_t
    {
        ImportedInit, // DoInitAction tags of the movies a movie imports from
        SetClass,     // giving a new clip the prototype of its registered class
        Init,         // the movie's own DoInitAction tags
        Construct,    // constructors of registered classes
        Frame,        // frame actions and clip events
        Load,         // onLoad; moved behind the frame actions once the clip's first frame is queued
        Count,
    };

    enum class ClipEvent : uint8_t
    {
        Load,
        Unload,
        EnterFrame,
        Data,
        Press,
        Release,
        ReleaseOutside,
        RollOver,
        RollOut,
        DragOver,
        DragOut,
        SetFocus,
        KillFocus,
        KeyDown,
        KeyUp,
        MouseDown,
        MouseUp,
        MouseMove,
        MouseWheel,
        Changed,
        Scroller,
        Count,
    };

    // Names the machine itself looks for.
    struct Names
    {
#define AVM1_NAMES(X)                                                                                                  \
    X(this_, "this") X(super, "super") X(arguments, "arguments") X(callee, "callee") X(caller, "caller")               \
    X(global, "_global") X(root, "_root") X(parent, "_parent") X(level0, "_level0") X(prototype, "prototype")          \
    X(proto, "__proto__") X(constructor, "constructor") X(hiddenConstructor, "__constructor__")                        \
    X(resolve, "__resolve") X(toString, "toString") X(valueOf, "valueOf") X(length, "length")                          \
    X(listeners, "_listeners") X(undefined, "undefined") X(null, "null") X(NaN_, "NaN") X(Infinity_, "Infinity")       \
    X(negativeInfinity, "-Infinity") X(gfxExtensions, "gfxExtensions") X(empty, "") X(message, "message")              \
    X(name, "name") X(enabled, "enabled") X(x, "x") X(y, "y") X(width, "width")                  \
    X(height, "height") X(implements_, "__implements__") X(bytesLoaded, "bytesLoaded") X(bytesTotal, "bytesTotal")
#define AVM1_DECLARE_NAME(id, text) const Name *id = nullptr;
        AVM1_NAMES(AVM1_DECLARE_NAME)
#undef AVM1_DECLARE_NAME
    };

    // The prototypes of the built-in classes.
    struct Prototypes
    {
        Object *object = nullptr, *function = nullptr, *array = nullptr, *string = nullptr, *number = nullptr,
               *boolean = nullptr, *movieClip = nullptr, *textField = nullptr, *button = nullptr,
               *textFormat = nullptr, *date = nullptr, *error = nullptr, *movieClipLoader = nullptr, *color = nullptr,
               *sound = nullptr, *point = nullptr, *rectangle = nullptr, *matrix = nullptr, *colorTransform = nullptr,
               *transform = nullptr, *bitmapData = nullptr;
    };

    class Vm
    {
    public:
        explicit Vm(Host &host);
        ~Vm();
        Vm(const Vm &) = delete;
        Vm &operator=(const Vm &) = delete;

        Host &GetHost() { return host_; }
        Object *Global() { return global_; }

        // ------------------------------------------------------------------ what the player calls

        void QueueActions(Node *clip, const CodeBlock *block, Priority priority);
        // A node of a class registered under `linkage` gets the class: at once when it is known already, otherwise
        // when the queue reaches it, because the class may come from an init action that has not run.
        void QueueConstruct(Node *clip, const std::string &linkage);
        // False when the clip has no handler for it.
        bool QueueEvent(Node *clip, ClipEvent event, Priority priority = Priority::Frame);
        // Puts the queued Load events behind the frame actions. The player calls this after a clip's first frame
        // and after a goto.
        void ReleaseLoadEvents();
        void RunQueue();
        bool QueueIsEmpty() const { return queued_ == 0; }

        // The node is about to be destroyed.
        void NodeRemoved(Node *node);

        // The results of Host::LoadMovie. `clip` is the node that now shows the movie.
        void MovieLoaded(uint32_t loader, Node *clip, uint32_t bytes);
        void MovieFailed(uint32_t loader, Node *target, const char *why);

        // In milliseconds. Returns the time until the next one, or `longest` when that is sooner.
        double RunTimers(double now, double longest);

        // Input. Key codes are Flash's, which are the Windows virtual key codes.
        void KeyDown(int code, uint32_t character);
        void KeyUp(int code, uint32_t character);
        void MouseDown(int button);
        void MouseUp(int button);
        void MouseMove();
        void MouseWheel(int delta, Node *over);
        void FocusChanged(Node *from, Node *to);
        void StageResized();

        // Frees unreachable objects when enough have been made. Only call it while no script is running.
        void CollectGarbage(bool force = false);

        // ------------------------------------------------------------------ what the game calls

        // A path from the root: "_global.dvars.name", "_root.clip.member". False when it leads nowhere.
        bool SetVariable(const std::string &path, const GameValue &value);
        bool GetVariable(const std::string &path, GameValue &value);
        // Element access; makes the array when there is none.
        bool SetArrayElement(const std::string &path, uint32_t index, const GameValue &value);
        bool GetArrayElement(const std::string &path, uint32_t index, GameValue &value);
        uint32_t ArrayLength(const std::string &path);
        // Calls a method by path. False when there is no such method.
        bool Invoke(const std::string &path, const std::vector<GameValue> &args, GameValue *result = nullptr);

        // ------------------------------------------------------------------ names, strings, objects

        const Name *Intern(std::string_view text);
        const Name *InternIndex(uint32_t index);
        const Name *NameOf(const Value &v);
        String *NewString(std::string text);
        Value Str(std::string text) { return Value(NewString(std::move(text))); }

        Object *NewObject() { return Make<Object>(protos.object); }
        ArrayObject *NewArray() { return Make<ArrayObject>(protos.array); }
        FunctionObject *NewNative(const char *name, NativeFn fn);
        template <typename T, typename... A> T *Make(A &&...args)
        {
            T *cell = new T(std::forward<A>(args)...);
            Own(cell);
            return cell;
        }

        NodeObject *ObjectOf(Node *node);
        Value ValueOf(Node *node) { return node ? Value(ObjectOf(node)) : Value(); }
        // The object a value stands for now. A clip that went away is looked up again by its path; what is left of
        // it stays when nothing has the path.
        Object *Live(Object *o);
        Node *NodeOf(const Value &v);
        std::string PathOf(Node *node);
        Node *FindNode(const std::string &path, Node *from = nullptr);

        // ------------------------------------------------------------------ conversions

        bool ToBoolean(const Value &v);
        double ToNumber(const Value &v);
        int32_t ToInt32(const Value &v) { return NumberToInt32(ToNumber(v)); }
        std::string ToText(const Value &v);
        // Numbers prefer valueOf, text prefers toString; Date prefers toString either way.
        Value ToPrimitive(const Value &v);
        bool Convert(Object *o, const Name *name, Value &out);
        // Boxes primitives; null for undefined and null.
        Object *ToObject(const Value &v);
        const char *TypeOf(const Value &v);
        bool LooselyEqual(const Value &a, const Value &b);
        bool StrictlyEqual(const Value &a, const Value &b);
        Value LessThan(const Value &a, const Value &b); // undefined when either is not a number
        Value Add(const Value &a, const Value &b);
        bool InstanceOf(const Value &v, Object *constructor);
        // Text for messages and the log.
        std::string Describe(const Value &v);

        // ------------------------------------------------------------------ members

        // `holder` is the object in the prototype chain that had the member: what `super` starts from.
        bool Find(Object *o, const Name *name, Value &out, Object **holder = nullptr);
        Value Get(const Value &target, const Name *name);
        Value Get(Object *o, std::string_view name) { return Get(Value(o), Intern(name)); }
        bool Has(Object *o, const Name *name);
        void Set(Object *o, const Name *name, const Value &value);
        void Set(Object *o, std::string_view name, const Value &value) { Set(o, Intern(name), value); }
        bool Delete(Object *o, const Name *name);
        void Enumerate(Object *o, std::vector<const Name *> &names);
        // Adds a member that for..in does not show and scripts cannot delete.
        void Define(Object *o, std::string_view name, const Value &value, uint8_t flags = Builtin);
        void DefineMethod(Object *o, const char *name, NativeFn fn);
        void DefineAccessor(Object *o, const char *name, NativeFn getter, NativeFn setter);
        FunctionObject *DefineClass(Object *where, const char *name, NativeFn construct, Object *prototype,
                                    AllocateFn allocate = nullptr);

        // ------------------------------------------------------------------ calls

        Value CallFunction(FunctionObject *f, const Value &self, Args args, Object *holder = nullptr,
                           bool constructing = false);
        Value CallMember(Object *o, const Name *name, Args args);
        Value CallMember(Object *o, std::string_view name, Args args) { return CallMember(o, Intern(name), args); }
        Object *Construct(FunctionObject *constructor, Args args);
        // For code outside any script: catches what the script throws and reports it.
        Value CallSafely(FunctionObject *f, const Value &self, Args args, Object *holder = nullptr);

        FunctionObject *RegisteredClass(const std::string &linkage) const;
        void RegisterClass(const std::string &linkage, FunctionObject *f);

        uint32_t AddTimer(FunctionObject *f, const Value &self, const Name *method, double interval, bool repeat,
                          Args args);
        void RemoveTimer(uint32_t id);

        uint32_t AddLoader(Object *listener);

        // Makes a node through the host and runs what that queued, so the caller gets a finished clip.
        // `init` is copied in before the constructor runs.
        template <typename Fn> Value CreateNow(Fn &&create, Object *init);

        void Broadcast(Object *broadcaster, const Name *event, Args args);

        void Report(const std::string &key, const char *fmt, ...);
        // A native that the machine knows of but does not implement.
        void Missing(const char *what);

        Names names;
        Prototypes protos;
        bool gfxExtensions = false;
        Object *keyObject = nullptr;
        Object *mouseObject = nullptr;
        Object *stageObject = nullptr;
        Object *selectionObject = nullptr;
        int lastKeyCode = 0;
        uint32_t lastKeyCharacter = 0;

        // Counted for avm1_check.
        struct Statistics
        {
            uint32_t uncaughtErrors = 0;
            uint32_t unknownOpcodes = 0;
            uint32_t reports = 0;
            uint64_t instructions = 0;
        } statistics;

    private:
        friend class Interpreter;

        struct QueueEntry
        {
            enum class Kind : uint8_t
            {
                Actions,
                Event,
                SetClass,
                Construct,       // the class was known when the clip was placed
                ConstructByName, // look the class up now
            };
            Kind kind = Kind::Actions;
            NodeObject *clip = nullptr;
            const CodeBlock *block = nullptr;
            ClipEvent event = ClipEvent::Load;
            FunctionObject *function = nullptr;
            std::string linkage;
            uint32_t session = 0;
        };

        struct Timer
        {
            uint32_t id = 0;
            FunctionObject *function = nullptr;
            Value self;
            const Name *method = nullptr;
            double interval = 0.0;
            double next = 0.0;
            bool repeat = true;
            std::vector<Value> args;
        };

        struct Loader
        {
            uint32_t id = 0;
            Object *object = nullptr;
        };

        void Own(Cell *cell);
        void MarkRoots(Marker &m);
        void Push(Priority priority, QueueEntry entry);
        bool PopEntry(QueueEntry &entry, uint32_t session);
        void RunEntry(const QueueEntry &entry);
        void RunSession(uint32_t session);
        void ApplyClass(NodeObject *clip, FunctionObject *f);
        void FireEvent(NodeObject *clip, ClipEvent event);
        void RunBlock(const CodeBlock &block, NodeObject *clip);
        template <typename Fn> void Guard(Fn &&fn);

        // The object and last name a path like "_global.a.b" leads to.
        bool ResolvePath(std::string_view path, Object *&owner, const Name *&name, Object *from);
        Object *FirstOfPath(std::string_view part, Object *from);
        Value FromGame(const GameValue &v);
        GameValue ToGame(const Value &v);

        void DefineCore();
        void DefineTextAndNumbers();
        void DefineMovieClip();
        void DefineText();
        void DefineGeometry();
        void DefineInput();
        void DefineMisc();

        Host &host_;
        Cell *cells_ = nullptr;
        size_t cellCount_ = 0;
        size_t nextCollection_ = 200000;

        std::unordered_map<std::string_view, std::unique_ptr<Name>> nameTable_;
        std::unordered_map<Node *, NodeObject *> nodes_;
        std::unordered_map<std::string, FunctionObject *> classes_;
        std::unordered_map<const uint8_t *, std::unique_ptr<ConstantPool>> pools_;
        std::unordered_map<const uint8_t *, std::shared_ptr<const ScriptFunction>> functions_;

        Object *global_ = nullptr;
        std::array<std::deque<QueueEntry>, size_t(Priority::Count)> queue_;
        size_t queued_ = 0;
        uint32_t session_ = 0;
        uint32_t lastSession_ = 0;

        std::vector<Timer> timers_;
        uint32_t lastTimer_ = 0;
        std::vector<Loader> loaders_;
        uint32_t lastLoader_ = 0;

        std::vector<Value> stack_;
        std::array<Value, 4> globalRegisters_;
        int callDepth_ = 0;
        bool resolveUsed_ = false; // somebody defined a __resolve
        uint64_t instructionLimit_ = 0;
        uintptr_t nativeStack_ = 0; // where the C++ stack was when the outermost script started
        std::set<std::string> reported_;
    };

    template <typename Fn> Value Vm::CreateNow(Fn &&create, Object *init)
    {
        const uint32_t outer = session_;
        const uint32_t mine = session_ = ++lastSession_;
        Node *node = create();
        session_ = outer;
        if (!node)
            return Value();
        NodeObject *object = ObjectOf(node); // the node itself may be gone once the constructor has run
        if (init)
        {
            std::vector<const Name *> members;
            Enumerate(init, members);
            for (const Name *name : members)
                Set(object, name, Get(Value(init), name));
        }
        RunSession(mine);
        return Value(object);
    }

    const char *EventName(ClipEvent event);
}
