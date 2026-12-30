// Key, Mouse, Selection and Stage.

#include <algorithm>
#include <cmath>
#include <iterator>

#include "avm1_lib.h"

namespace gfx::avm1
{
    static const std::pair<const char *, int> KeyCodes[] = {
        {"BACKSPACE", 8}, {"TAB", 9},     {"ENTER", 13}, {"SHIFT", 16},  {"CONTROL", 17}, {"ALT", 18},
        {"CAPSLOCK", 20}, {"ESCAPE", 27}, {"SPACE", 32}, {"PGUP", 33},   {"PGDN", 34},    {"END", 35},
        {"HOME", 36},     {"LEFT", 37},   {"UP", 38},    {"RIGHT", 39},  {"DOWN", 40},    {"INSERT", 45},
        {"DELETEKEY", 46}};

    // Scaleform's Mouse.setCursorType takes these.
    static const std::pair<const char *, int> CursorTypes[] = {{"ARROW", 0}, {"HAND", 1}, {"IBEAM", 2}};

    static Value SetFocusFn(Call &c)
    {
        Host &host = c.vm.GetHost();
        const Value target = c.Arg(0);
        if (target.IsNullish())
        {
            host.SetFocus(nullptr);
            return Value(true);
        }
        Node *node = c.vm.NodeOf(target);
        if (!node)
            return Value(false);
        host.SetFocus(node);
        return Value(host.Focus() == node);
    }

    enum class SelectionPart
    {
        Begin,
        End,
        Caret,
    };

    template <SelectionPart Part> static Value SelectionIndex(Call &c)
    {
        Host &host = c.vm.GetHost();
        Node *node = host.Focus();
        if (!node || host.KindOf(node) != NodeKind::Text)
            return Value(-1);
        int begin = 0, end = 0, caret = 0;
        host.GetSelection(node, begin, end, caret);
        return Value(Part == SelectionPart::Begin ? std::min(begin, end)
                     : Part == SelectionPart::End ? std::max(begin, end)
                                                  : caret);
    }

    void Vm::DefineInput()
    {
        Object *key = keyObject = NewObject();
        Define(global_, "Key", Value(key));
        MakeBroadcaster(*this, key);
        for (const auto &[name, code] : KeyCodes)
            Define(key, name, Value(code), Builtin | ReadOnly);
        DefineMethod(key, "getCode", [](Call &c) { return Value(c.vm.lastKeyCode); });
        DefineMethod(key, "getAscii", [](Call &c) { return Value(c.vm.lastKeyCharacter); });
        DefineMethod(key, "isDown", [](Call &c) { return Value(c.vm.GetHost().IsKeyDown(c.vm.ToInt32(c.Arg(0)))); });
        DefineMethod(key, "isToggled", [](Call &c) { return Value(c.vm.GetHost().IsKeyToggled(c.vm.ToInt32(c.Arg(0)))); });

        Object *mouse = mouseObject = NewObject();
        Define(global_, "Mouse", Value(mouse));
        MakeBroadcaster(*this, mouse);
        for (const auto &[name, code] : CursorTypes)
            Define(mouse, name, Value(code), Builtin | ReadOnly);
        // Both return whether the cursor was shown before, as 1 or 0.
        DefineMethod(mouse, "show", [](Call &c) { return Value(c.vm.GetHost().ShowCursor(true) ? 1 : 0); });
        DefineMethod(mouse, "hide", [](Call &c) { return Value(c.vm.GetHost().ShowCursor(false) ? 1 : 0); });
        DefineMethod(mouse, "setCursorType", [](Call &c) {
            c.vm.GetHost().SetCursorType(c.vm.ToInt32(c.Arg(0)));
            return Value();
        });
        DefineMethod(mouse, "getTopMostEntity", [](Call &c) {
            Host &host = c.vm.GetHost();
            double x = 0.0, y = 0.0;
            if (c.Count() >= 2)
            {
                x = c.vm.ToNumber(c.args[0]) * TwipsPerPixel;
                y = c.vm.ToNumber(c.args[1]) * TwipsPerPixel;
            }
            else if (Node *root = host.Level(0))
            {
                const movie::Point at = host.GlobalMatrixOf(root).Apply(host.MouseIn(root));
                x = at.x;
                y = at.y;
            }
            return c.vm.ValueOf(host.TopMostAt(x, y));
        });

        Object *selection = selectionObject = NewObject();
        Define(global_, "Selection", Value(selection));
        MakeBroadcaster(*this, selection);
        DefineMethod(selection, "getFocus", [](Call &c) {
            Node *node = c.vm.GetHost().Focus();
            return node ? c.vm.Str(c.vm.PathOf(node)) : Value::Null();
        });
        DefineMethod(selection, "setFocus", SetFocusFn);
        DefineMethod(selection, "getBeginIndex", SelectionIndex<SelectionPart::Begin>);
        DefineMethod(selection, "getEndIndex", SelectionIndex<SelectionPart::End>);
        DefineMethod(selection, "getCaretIndex", SelectionIndex<SelectionPart::Caret>);
        DefineMethod(selection, "setSelection", [](Call &c) {
            Host &host = c.vm.GetHost();
            Node *node = host.Focus();
            if (node && host.KindOf(node) == NodeKind::Text)
                host.SetSelection(node, c.vm.ToInt32(c.Arg(0)), c.vm.ToInt32(c.Arg(1)));
            return Value();
        });
        DefineMethod(selection, "captureFocus", [](Call &c) {
            c.vm.Missing("Selection.captureFocus");
            return Value();
        });

        Object *stage = stageObject = NewObject();
        Define(global_, "Stage", Value(stage));
        MakeBroadcaster(*this, stage);
        DefineAccessor(stage, "width", [](Call &c) { return Value(c.vm.GetHost().Stage().width); }, nullptr);
        DefineAccessor(stage, "height", [](Call &c) { return Value(c.vm.GetHost().Stage().height); }, nullptr);
        DefineAccessor(stage, "scaleMode", [](Call &c) { return c.vm.Str(c.vm.GetHost().Stage().scaleMode); },
                       [](Call &c) {
                           c.vm.GetHost().SetStageScale(c.vm.ToText(c.Arg(0)), c.vm.GetHost().Stage().align);
                           return Value();
                       });
        DefineAccessor(stage, "align", [](Call &c) { return c.vm.Str(c.vm.GetHost().Stage().align); }, [](Call &c) {
            c.vm.GetHost().SetStageScale(c.vm.GetHost().Stage().scaleMode, c.vm.ToText(c.Arg(0)));
            return Value();
        });
        Define(stage, "showMenu", Value(false), DontEnum);
    }
}
