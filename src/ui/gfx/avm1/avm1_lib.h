#pragma once

// Shared by the built-in classes.

#include "avm1_vm.h"

namespace gfx::avm1
{
    // `this` as an object; null when the method was called on nothing.
    inline Object *SelfObject(Call &c) { return c.self.IsObject() ? c.vm.Live(c.self.o) : nullptr; }
    inline Value Unbox(const Value &v)
    {
        return v.IsObject() && v.o->type == ObjectType::Boxed ? static_cast<BoxedObject *>(v.o)->value : v;
    }

    FunctionObject *FunctionArg(const Call &c, size_t i);
    ArrayObject *ArrayArg(const Call &c, size_t i);
    double NumberArg(Call &c, size_t i, double otherwise);

    Value AddListener(Call &c);
    Value RemoveListener(Call &c);
    void MakeBroadcaster(Vm &vm, Object *o);

    // `this` as a live clip or text field; null otherwise.
    Node *SelfNode(Call &c, NodeKind kind);

    // Clip members that text fields have too: _x, _visible, _parent and so on. False: not one of them.
    bool GetNodeProperty(Vm &vm, NodeObject *o, const Name *name, Value &out);
    bool SetNodeProperty(Vm &vm, NodeObject *o, const Name *name, const Value &value);
    bool GetTextProperty(Vm &vm, NodeObject *o, const Name *name, Value &out);
    bool SetTextProperty(Vm &vm, NodeObject *o, const Name *name, const Value &value);

    Object *NewPoint(Vm &vm, double x, double y);
    Object *NewRectangle(Vm &vm, double x, double y, double width, double height);
    Object *NewMatrix(Vm &vm, const movie::Matrix &m);   // twips to pixels
    movie::Matrix ReadMatrix(Vm &vm, const Value &v);    // pixels to twips
    Object *NewColorTransform(Vm &vm, const movie::ColorTransform &c);
    movie::ColorTransform ReadColorTransform(Vm &vm, const Value &v);

    constexpr double TwipsPerPixel = 20.0;
}
