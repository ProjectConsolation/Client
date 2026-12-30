// MovieClipLoader, ExternalInterface, System, and the classes that only report that they are missing.

#include "avm1_lib.h"

namespace gfx::avm1
{
    static Value LoadClip(Call &c)
    {
        Object *self = SelfObject(c);
        Node *target = c.vm.NodeOf(c.Arg(1));
        if (!self || !target)
        {
            c.vm.Report("loadclip", "MovieClipLoader.loadClip(%s, %s): no such clip", c.vm.Describe(c.Arg(0)).c_str(),
                        c.vm.Describe(c.Arg(1)).c_str());
            return Value(false);
        }
        c.vm.GetHost().LoadMovie(target, c.vm.ToText(c.Arg(0)), c.vm.AddLoader(self));
        return Value(true);
    }

    static Value UnloadClip(Call &c)
    {
        Node *target = c.vm.NodeOf(c.Arg(0));
        if (!target)
            return Value(false);
        c.vm.GetHost().UnloadMovie(target);
        return Value(true);
    }

    static Value GetProgress(Call &c)
    {
        Node *target = c.vm.NodeOf(c.Arg(0));
        uint32_t loaded = 0, total = 0;
        if (!target || !c.vm.GetHost().BytesLoaded(target, loaded, total))
            return Value();
        Object *o = c.vm.NewObject();
        c.vm.Set(o, c.vm.names.bytesLoaded, Value(loaded));
        c.vm.Set(o, c.vm.names.bytesTotal, Value(total));
        return Value(o);
    }

    static GameValue ForGame(Vm &vm, const Value &v)
    {
        GameValue out;
        switch (v.kind)
        {
        case Kind::Undefined: break;
        case Kind::Null: out.kind = GameValue::Kind::Null; break;
        case Kind::Boolean: out = GameValue(v.b); break;
        case Kind::Number: out = GameValue(v.d); break;
        default: out = GameValue(vm.ToText(v)); break;
        }
        return out;
    }

    static Value ExternalCallFn(Call &c)
    {
        if (!c.Count())
            return Value();
        std::vector<GameValue> args;
        for (size_t i = 1; i < c.Count(); i++)
            args.push_back(ForGame(c.vm, c.args[i]));
        const std::string name = c.vm.ToText(c.args[0]);
        GameValue result;
        if (!c.vm.GetHost().ExternalCall(name, args, result))
        {
            c.vm.Report("external:" + name, "ExternalInterface.call(\"%s\"): the game has no such function", name.c_str());
            return Value();
        }
        switch (result.kind)
        {
        case GameValue::Kind::Null: return Value::Null();
        case GameValue::Kind::Boolean: return Value(result.boolean);
        case GameValue::Kind::Number: return Value(result.number);
        case GameValue::Kind::Text: return c.vm.Str(result.text);
        default: return Value();
        }
    }

    template <int Which> static Value MissingClass(Call &c)
    {
        static const char *const names[] = {"new Sound", "new LoadVars", "new XML", "new XMLNode", "new XMLSocket"};
        c.vm.Missing(names[Which]);
        return Value();
    }

    void Vm::DefineMisc()
    {
        Object *loader = protos.movieClipLoader = NewObject();
        DefineClass(global_, "MovieClipLoader", [](Call &c) {
            Object *self = c.constructing ? SelfObject(c) : nullptr;
            if (self)
            {
                // A loader listens to itself, so that its own onLoadInit and the like are called.
                MakeBroadcaster(c.vm, self);
                c.vm.CallMember(self, "addListener", {&c.self, 1});
            }
            return Value();
        }, loader);
        DefineMethod(loader, "addListener", AddListener);
        DefineMethod(loader, "removeListener", RemoveListener);
        DefineMethod(loader, "loadClip", LoadClip);
        DefineMethod(loader, "unloadClip", UnloadClip);
        DefineMethod(loader, "getProgress", GetProgress);

        Value flash, external;
        Find(global_, Intern("flash"), flash);
        Find(flash.o, Intern("external"), external);
        Object *gameInterface = NewObject();
        Define(external.o, "ExternalInterface", Value(gameInterface));
        Define(gameInterface, "available", Value(true), Builtin | ReadOnly);
        DefineMethod(gameInterface, "call", ExternalCallFn);
        DefineMethod(gameInterface, "addCallback", [](Call &c) {
            // Scaleform 2.1 does not have it either.
            c.vm.Missing("ExternalInterface.addCallback");
            return Value(false);
        });

        Object *system = NewObject(), *capabilities = NewObject();
        Define(global_, "System", Value(system));
        Define(system, "capabilities", Value(capabilities));
        Define(capabilities, "version", Str("WIN 8,0,0,0"));
        Define(capabilities, "os", Str("Windows"));
        Define(capabilities, "manufacturer", Str("Scaleform Windows"));
        Define(capabilities, "playerType", Str("External"));
        Define(capabilities, "language", Str("en"));
        Define(capabilities, "screenColor", Str("color"));
        Define(capabilities, "screenDPI", Value(72));
        Define(capabilities, "pixelAspectRatio", Value(1));
        DefineAccessor(capabilities, "screenResolutionX", [](Call &c) { return Value(c.vm.GetHost().Stage().width); },
                       nullptr);
        DefineAccessor(capabilities, "screenResolutionY", [](Call &c) { return Value(c.vm.GetHost().Stage().height); },
                       nullptr);

        protos.sound = NewObject();
        DefineClass(global_, "Sound", MissingClass<0>, protos.sound);
        DefineClass(global_, "LoadVars", MissingClass<1>, NewObject());
        DefineClass(global_, "XML", MissingClass<2>, NewObject());
        DefineClass(global_, "XMLNode", MissingClass<3>, NewObject());
        DefineClass(global_, "XMLSocket", MissingClass<4>, NewObject());

        Define(global_, "gfxVersion", Str("2.1.53"), Builtin | ReadOnly);
        Define(global_, "$version", Str("WIN 8,0,0,0"));
    }
}
