#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "avm1_host.h"
#include "avm1_value.h"

namespace gfx::avm1
{
    class FunctionObject;

    class Marker
    {
    public:
        void Mark(const Cell *cell)
        {
            if (cell && !cell->marked)
            {
                const_cast<Cell *>(cell)->marked = true;
                pending_.push_back(cell);
            }
        }
        void Mark(const Value &v);
        void Drain()
        {
            while (!pending_.empty())
            {
                const Cell *cell = pending_.back();
                pending_.pop_back();
                cell->Trace(*this);
            }
        }

    private:
        std::vector<const Cell *> pending_;
    };

    // The bits ASSetPropFlags uses.
    enum PropertyFlags : uint8_t
    {
        DontEnum = 1,
        DontDelete = 2,
        ReadOnly = 4,
        Builtin = DontEnum | DontDelete,
    };

    struct Property
    {
        const Name *name = nullptr;
        uint8_t flags = 0;
        bool accessor = false;
        Value value;                    // of an accessor: the last value given to the setter
        FunctionObject *getter = nullptr;
        FunctionObject *setter = nullptr;
    };

    // Insertion-ordered, with a hash index once it is big enough to need one.
    class PropertyMap
    {
    public:
        Property *Find(const Name *name);
        const Property *Find(const Name *name) const { return const_cast<PropertyMap *>(this)->Find(name); }
        Property &Add(const Name *name);
        bool Remove(const Name *name);
        void Clear();
        const std::vector<Property> &All() const { return items_; }
        std::vector<Property> &All() { return items_; }

    private:
        static constexpr size_t IndexFrom = 12;
        std::vector<Property> items_;
        std::unordered_map<const Name *, uint32_t> index_;
    };

    enum class ObjectType : uint8_t
    {
        Plain,
        Function,
        Array,
        Node,
        Super,
        Boxed, // new String(), new Number(), new Boolean()
        Date,
        Native, // see NativeObject
    };

    class Object : public Cell
    {
    public:
        explicit Object(Object *proto, ObjectType type = ObjectType::Plain) : type(type), proto(proto) {}

        void Trace(Marker &m) const override;

        // Members that are not in the property map: array elements, clip properties and children. Each returns
        // false when the object has no such member.
        virtual bool GetOwn(Vm &, const Name *, Value &) { return false; }
        virtual bool SetOwn(Vm &, const Name *, const Value &) { return false; }
        virtual bool DeleteOwn(Vm &, const Name *) { return false; }
        virtual void EnumerateOwn(Vm &, std::vector<const Name *> &) {}

        const ObjectType type;
        Object *proto;
        PropertyMap properties;
    };

    inline void Marker::Mark(const Value &v)
    {
        if (v.kind == Kind::Object)
            Mark(v.o);
        else if (v.kind == Kind::String)
            Mark(v.s);
    }

    class ArrayObject final : public Object
    {
    public:
        static constexpr uint32_t MaxLength = 1u << 24;

        explicit ArrayObject(Object *proto) : Object(proto, ObjectType::Array) {}

        void Trace(Marker &m) const override;
        bool GetOwn(Vm &, const Name *, Value &) override;
        bool SetOwn(Vm &, const Name *, const Value &) override;
        bool DeleteOwn(Vm &, const Name *) override;
        void EnumerateOwn(Vm &, std::vector<const Name *> &) override;

        Value At(size_t i) const { return i < items.size() && !items[i].IsHole() ? items[i] : Value(); }

        std::vector<Value> items;
    };

    // One link of a scope chain, innermost first. Functions keep the chain they were made in.
    class Scope final : public Cell
    {
    public:
        Scope(Scope *outer, Object *object) : outer(outer), object(object) {}
        void Trace(Marker &m) const override;

        Scope *const outer;
        Object *const object;
    };

    struct ConstantPool
    {
        std::vector<const Name *> names;
    };

    struct ScriptFunction
    {
        struct Parameter
        {
            const Name *name = nullptr;
            uint8_t reg = 0; // 0: a local variable
        };

        const CodeBlock *block = nullptr;
        uint32_t begin = 0;
        uint32_t end = 0;
        std::vector<Parameter> parameters;
        const ConstantPool *pool = nullptr;
        uint8_t registerCount = 0; // 0 for DefineFunction, which uses the global registers
        uint16_t flags = 0;
        bool isFunction2 = false;
    };

    struct Call
    {
        Vm &vm;
        Value self; // `this`
        Args args;
        FunctionObject *callee = nullptr;
        bool constructing = false;

        Value Arg(size_t i) const { return i < args.size() ? args[i] : Value(); }
        size_t Count() const { return args.size(); }
        bool Has(size_t i) const { return i < args.size() && !args[i].IsUndefined(); }
    };

    using NativeFn = Value (*)(Call &);
    // Makes the object for `new`, so that natives and the classes that extend them get the right storage.
    using AllocateFn = Object *(*)(Vm &, Object *proto);

    class NodeObject;

    class FunctionObject final : public Object
    {
    public:
        FunctionObject(Object *proto, NativeFn native, const Name *name)
            : Object(proto, ObjectType::Function), native(native), name(name)
        {
        }
        FunctionObject(Object *proto, std::shared_ptr<const ScriptFunction> script, const Name *name)
            : Object(proto, ObjectType::Function), script(std::move(script)), name(name)
        {
        }

        void Trace(Marker &m) const override;
        bool GetOwn(Vm &, const Name *, Value &) override;
        bool SetOwn(Vm &, const Name *, const Value &) override;

        NativeFn native = nullptr;
        AllocateFn allocate = nullptr;
        std::shared_ptr<const ScriptFunction> script;
        const Name *name = nullptr;
        Scope *scope = nullptr;       // script functions only
        NodeObject *home = nullptr;   // the clip whose timeline the function was made on

    private:
        // Script functions make their prototype when somebody first asks for it.
        bool prototypeMade_ = false;
    };

    // The script side of a clip or text field. It outlives its node: a reference to a clip is really a path, so
    // when the clip is gone the object finds whatever has the same path now (see Vm::Live).
    class NodeObject final : public Object
    {
    public:
        NodeObject(Object *proto, Node *node, NodeKind kind) : Object(proto, ObjectType::Node), node(node), kind(kind) {}

        void Trace(Marker &m) const override;
        bool GetOwn(Vm &, const Name *, Value &) override;
        bool SetOwn(Vm &, const Name *, const Value &) override;
        void EnumerateOwn(Vm &, std::vector<const Name *> &) override;

        Node *node;
        const NodeKind kind;
        std::string path; // set when the node goes away

        // The transform as scripts see it. It is made at the first change; from then on every matrix is made of these
        // numbers and the matrix of that moment.
        struct Geometry
        {
            int x = 0, y = 0; // twips
            double xScale = 100.0, yScale = 100.0;
            double rotation = 0.0; // degrees
            movie::Matrix original;
        };
        Geometry geometry;
        movie::Matrix geometryMatrix; // what `geometry` was read from or written as
        bool geometryKnown = false;
    };

    // `super`: looks members up from `base` on, but calls them on `self`.
    class SuperObject final : public Object
    {
    public:
        SuperObject(Object *self, Object *base) : Object(base, ObjectType::Super), self(self) {}
        void Trace(Marker &m) const override;
        Object *const self;
        FunctionObject *constructor = nullptr;
    };

    class BoxedObject final : public Object
    {
    public:
        BoxedObject(Object *proto, Value value) : Object(proto, ObjectType::Boxed), value(value) {}
        void Trace(Marker &m) const override;
        bool GetOwn(Vm &, const Name *, Value &) override;
        Value value;
    };

    class DateObject final : public Object
    {
    public:
        explicit DateObject(Object *proto) : Object(proto, ObjectType::Date) {}
        double time = 0.0; // milliseconds since 1970, UTC
    };

    // Objects of the smaller native classes: a tag that tells which class, and their data as plain properties.
    class NativeObject final : public Object
    {
    public:
        NativeObject(Object *proto, const char *className) : Object(proto, ObjectType::Native), className(className) {}
        void Trace(Marker &m) const override;
        const char *const className;
        Value target;     // Color, Transform, Sound: the clip
        std::string text; // BitmapData: the linkage name
    };
}
