#include "avm1_object.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

#include "avm1_vm.h"

namespace gfx::avm1
{
    Property *PropertyMap::Find(const Name *name)
    {
        if (index_.empty())
        {
            for (Property &p : items_)
                if (p.name == name)
                    return &p;
            return nullptr;
        }
        const auto it = index_.find(name);
        return it != index_.end() ? &items_[it->second] : nullptr;
    }

    Property &PropertyMap::Add(const Name *name)
    {
        items_.emplace_back().name = name;
        if (!index_.empty())
            index_.emplace(name, uint32_t(items_.size() - 1));
        else if (items_.size() >= IndexFrom)
            for (uint32_t i = 0; i < items_.size(); i++)
                index_.emplace(items_[i].name, i);
        return items_.back();
    }

    bool PropertyMap::Remove(const Name *name)
    {
        const Property *found = Find(name);
        if (!found)
            return false;
        const uint32_t at = uint32_t(found - items_.data());
        items_.erase(items_.begin() + at);
        if (!index_.empty())
        {
            index_.erase(name);
            for (auto &[key, position] : index_)
                if (position > at)
                    position--;
        }
        return true;
    }

    void PropertyMap::Clear()
    {
        items_.clear();
        index_.clear();
    }

    void Object::Trace(Marker &m) const
    {
        m.Mark(proto);
        for (const Property &p : properties.All())
        {
            m.Mark(p.value);
            m.Mark(p.getter);
            m.Mark(p.setter);
        }
    }

    void Scope::Trace(Marker &m) const
    {
        m.Mark(outer);
        m.Mark(object);
    }

    void ArrayObject::Trace(Marker &m) const
    {
        Object::Trace(m);
        for (const Value &v : items)
            m.Mark(v);
    }

    bool ArrayObject::GetOwn(Vm &vm, const Name *name, Value &out)
    {
        if (name->index != Name::NotIndex)
        {
            if (name->index >= items.size() || items[name->index].IsHole())
                return false;
            out = items[name->index];
            return true;
        }
        if (name != vm.names.length)
            return false;
        out = Value(uint32_t(items.size()));
        return true;
    }

    bool ArrayObject::SetOwn(Vm &vm, const Name *name, const Value &value)
    {
        if (name->index < MaxLength)
        {
            if (name->index >= items.size())
                items.resize(name->index + 1, Value::Hole());
            items[name->index] = value;
            return true;
        }
        if (name != vm.names.length)
            return false;
        const double length = vm.ToNumber(value);
        if (length >= 0 && length <= MaxLength)
            items.resize(size_t(length), Value::Hole());
        return true;
    }

    bool ArrayObject::DeleteOwn(Vm &, const Name *name)
    {
        if (name->index >= items.size() || items[name->index].IsHole())
            return false;
        items[name->index] = Value::Hole();
        return true;
    }

    void ArrayObject::EnumerateOwn(Vm &vm, std::vector<const Name *> &names)
    {
        for (uint32_t i = 0; i < items.size(); i++)
            if (!items[i].IsHole())
                names.push_back(vm.InternIndex(i));
    }

    void FunctionObject::Trace(Marker &m) const
    {
        Object::Trace(m);
        m.Mark(scope);
        m.Mark(home);
    }

    bool FunctionObject::GetOwn(Vm &vm, const Name *wanted, Value &)
    {
        if (wanted == vm.names.prototype && script && !prototypeMade_)
        {
            prototypeMade_ = true;
            Object *made = vm.NewObject();
            Property &constructor = made->properties.Add(vm.names.constructor);
            constructor.value = Value(this);
            constructor.flags = DontEnum;
            Property &property = properties.Add(vm.names.prototype);
            property.value = Value(made);
            property.flags = Builtin;
        }
        return false;
    }

    bool FunctionObject::SetOwn(Vm &vm, const Name *wanted, const Value &)
    {
        if (wanted == vm.names.prototype)
            prototypeMade_ = true;
        return false;
    }

    void NodeObject::Trace(Marker &m) const { Object::Trace(m); }

    void SuperObject::Trace(Marker &m) const
    {
        Object::Trace(m);
        m.Mark(self);
        m.Mark(constructor);
    }

    void BoxedObject::Trace(Marker &m) const
    {
        Object::Trace(m);
        m.Mark(value);
    }

    bool BoxedObject::GetOwn(Vm &vm, const Name *name, Value &out)
    {
        if (!value.IsString() || name != vm.names.length)
            return false;
        out = Value(value.s->Length());
        return true;
    }

    void NativeObject::Trace(Marker &m) const
    {
        Object::Trace(m);
        m.Mark(target);
    }

    // ---------------------------------------------------------------------- members

    constexpr int MaxChain = 256;

    bool Vm::Find(Object *o, const Name *name, Value &out, Object **holder)
    {
        o = Live(o);
        Object *self = o->type == ObjectType::Super ? static_cast<SuperObject *>(o)->self : o;
        if (name == names.proto)
        {
            out = Value(o->proto);
            if (holder)
                *holder = o;
            return o->proto != nullptr;
        }
        int depth = 0;
        for (Object *at = o->type == ObjectType::Super ? o->proto : o; at && depth < MaxChain; at = at->proto, depth++)
        {
            if (at->GetOwn(*this, name, out))
            {
                if (holder)
                    *holder = at;
                return true;
            }
            if (const Property *p = at->properties.Find(name))
            {
                if (holder)
                    *holder = at;
                if (!p->accessor)
                    out = p->value;
                else
                    out = p->getter ? CallFunction(p->getter, Value(self), {}, at) : Value();
                return true;
            }
        }
        if (o->type == ObjectType::Node)
        {
            NodeObject *clip = static_cast<NodeObject *>(o);
            if (clip->node && clip->kind == NodeKind::Clip)
            {
                Node *child = host_.ChildByName(clip->node, name->text);
                if (child && host_.KindOf(child) != NodeKind::Other)
                {
                    out = ValueOf(child);
                    if (holder)
                        *holder = o;
                    return true;
                }
            }
        }
        if (resolveUsed_ && name != names.resolve)
        {
            Value resolver;
            if (Find(o, names.resolve, resolver) && resolver.IsObject() &&
                resolver.o->type == ObjectType::Function)
            {
                const Value argument(name->string);
                out = CallFunction(static_cast<FunctionObject *>(resolver.o), Value(self), {&argument, 1});
                return true;
            }
        }
        out = Value();
        return false;
    }

    Value Vm::Get(const Value &target, const Name *name)
    {
        Value out;
        if (target.IsString() && name == names.length)
            return Value(target.s->Length());
        if (Object *o = ToObject(target))
            Find(o, name, out);
        return out;
    }

    bool Vm::Has(Object *o, const Name *name)
    {
        o = Live(o);
        int depth = 0;
        for (Object *at = o; at && depth < MaxChain; at = at->proto, depth++)
        {
            Value ignored;
            if (at->properties.Find(name) || at->GetOwn(*this, name, ignored))
                return true;
        }
        if (o->type != ObjectType::Node)
            return false;
        const NodeObject *clip = static_cast<NodeObject *>(o);
        if (!clip->node || clip->kind != NodeKind::Clip)
            return false;
        Node *child = host_.ChildByName(clip->node, name->text);
        return child && host_.KindOf(child) != NodeKind::Other;
    }

    void Vm::Set(Object *o, const Name *name, const Value &value)
    {
        o = Live(o);
        if (o->type == ObjectType::Super)
            o = static_cast<SuperObject *>(o)->self;
        if (name == names.proto)
        {
            Object *proto = value.AsObject();
            for (Object *at = proto; at; at = at->proto)
                if (at == o)
                    return; // a loop
            o->proto = proto;
            return;
        }
        if (o->SetOwn(*this, name, value))
            return;
        if (Property *p = o->properties.Find(name))
        {
            if (p->accessor)
            {
                if (FunctionObject *setter = p->setter)
                    CallFunction(setter, Value(o), {&value, 1}, o);
            }
            else if (!(p->flags & ReadOnly))
                p->value = value;
        }
        else
        {
            int depth = 0;
            for (Object *at = o->proto; at && depth < MaxChain; at = at->proto, depth++)
            {
                const Property *inherited = at->properties.Find(name);
                if (!inherited)
                    continue;
                if (!inherited->accessor)
                    break;
                if (FunctionObject *setter = inherited->setter)
                    CallFunction(setter, Value(o), {&value, 1}, at);
                return;
            }
            o->properties.Add(name).value = value;
        }
        if (name == names.resolve)
            resolveUsed_ = true;
        else if (name == names.gfxExtensions && o == global_)
            gfxExtensions = ToBoolean(value);
    }

    bool Vm::Delete(Object *o, const Name *name)
    {
        o = Live(o);
        if (o->DeleteOwn(*this, name))
            return true;
        const Property *p = o->properties.Find(name);
        if (!p || (p->flags & DontDelete))
            return false;
        return o->properties.Remove(name);
    }

    void Vm::Enumerate(Object *o, std::vector<const Name *> &out)
    {
        o = Live(o);
        if (o->type == ObjectType::Super)
            o = static_cast<SuperObject *>(o)->self;
        std::unordered_set<const Name *> seen;
        std::vector<const Name *> own;
        int depth = 0;
        for (Object *at = o; at && depth < MaxChain; at = at->proto, depth++)
        {
            own.clear();
            at->EnumerateOwn(*this, own);
            for (const Name *name : own)
                if (seen.insert(name).second)
                    out.push_back(name);
            for (const Property &p : at->properties.All())
                if (seen.insert(p.name).second && !(p.flags & DontEnum))
                    out.push_back(p.name);
        }
    }

    void Vm::Define(Object *o, std::string_view text, const Value &value, uint8_t flags)
    {
        const Name *name = Intern(text);
        Property *p = o->properties.Find(name);
        if (!p)
            p = &o->properties.Add(name);
        p->value = value;
        p->flags = flags;
    }

    void Vm::DefineMethod(Object *o, const char *name, NativeFn fn) { Define(o, name, Value(NewNative(name, fn))); }

    void Vm::DefineAccessor(Object *o, const char *text, NativeFn getter, NativeFn setter)
    {
        const Name *name = Intern(text);
        FunctionObject *get = NewNative(text, getter);
        FunctionObject *set = setter ? NewNative(text, setter) : nullptr;
        Property *p = o->properties.Find(name);
        if (!p)
            p = &o->properties.Add(name);
        p->accessor = true;
        p->getter = get;
        p->setter = set;
        p->flags = Builtin;
    }

    FunctionObject *Vm::DefineClass(Object *where, const char *name, NativeFn construct, Object *prototype,
                                    AllocateFn allocate)
    {
        FunctionObject *f = NewNative(name, construct);
        f->allocate = allocate;
        if (prototype)
        {
            Define(f, "prototype", Value(prototype));
            Define(prototype, "constructor", Value(f));
        }
        Define(where, name, Value(f));
        return f;
    }
}
