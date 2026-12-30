// TextField and TextFormat.

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <unordered_map>

#include "avm1_lib.h"

namespace gfx::avm1
{
    enum class Type : uint8_t
    {
        Text,
        Number,
        Boolean,
        AutoSize, // true and false are allowed as well as the names
    };

    struct TextMember
    {
        TextProperty property;
        Type type;
        bool readOnly = false;
    };

    static const std::unordered_map<std::string_view, TextMember> &TextMembers()
    {
        static const std::unordered_map<std::string_view, TextMember> table = {
            {"text", {TextProperty::Text, Type::Text}},
            {"htmlText", {TextProperty::HtmlText, Type::Text}},
            {"html", {TextProperty::Html, Type::Boolean}},
            {"autoSize", {TextProperty::AutoSize, Type::AutoSize}},
            {"textColor", {TextProperty::TextColor, Type::Number}},
            {"textWidth", {TextProperty::TextWidth, Type::Number, true}},
            {"textHeight", {TextProperty::TextHeight, Type::Number, true}},
            {"length", {TextProperty::Length, Type::Number, true}},
            {"type", {TextProperty::Type, Type::Text}},
            {"multiline", {TextProperty::Multiline, Type::Boolean}},
            {"wordWrap", {TextProperty::WordWrap, Type::Boolean}},
            {"password", {TextProperty::Password, Type::Boolean}},
            {"selectable", {TextProperty::Selectable, Type::Boolean}},
            {"embedFonts", {TextProperty::EmbedFonts, Type::Boolean}},
            {"border", {TextProperty::Border, Type::Boolean}},
            {"borderColor", {TextProperty::BorderColor, Type::Number}},
            {"background", {TextProperty::Background, Type::Boolean}},
            {"backgroundColor", {TextProperty::BackgroundColor, Type::Number}},
            {"maxChars", {TextProperty::MaxChars, Type::Number}},
            {"restrict", {TextProperty::Restrict, Type::Text}},
            {"scroll", {TextProperty::Scroll, Type::Number}},
            {"maxscroll", {TextProperty::MaxScroll, Type::Number, true}},
            {"bottomScroll", {TextProperty::BottomScroll, Type::Number, true}},
            {"hscroll", {TextProperty::HScroll, Type::Number}},
            {"maxhscroll", {TextProperty::MaxHScroll, Type::Number, true}},
            {"variable", {TextProperty::Variable, Type::Text}},
            {"condenseWhite", {TextProperty::CondenseWhite, Type::Boolean}},
            {"mouseWheelEnabled", {TextProperty::MouseWheelEnabled, Type::Boolean}},
            {"antiAliasType", {TextProperty::AntiAliasType, Type::Text}},
            {"noTranslate", {TextProperty::NoTranslate, Type::Boolean}},
            {"textAutoSize", {TextProperty::TextAutoSize, Type::Text}},
            {"verticalAlign", {TextProperty::VerticalAlign, Type::Text}},
            {"verticalAutoSize", {TextProperty::VerticalAutoSize, Type::Text}},
            {"numLines", {TextProperty::NumLines, Type::Number, true}},
            {"caretIndex", {TextProperty::CaretIndex, Type::Number}},
            {"shadowColor", {TextProperty::ShadowColor, Type::Number}},
            {"shadowStyle", {TextProperty::ShadowStyle, Type::Text}},
        };
        return table;
    }

    bool GetTextProperty(Vm &vm, NodeObject *o, const Name *name, Value &out)
    {
        const auto it = TextMembers().find(name->text);
        if (it == TextMembers().end())
            return false;
        const TextValue v = vm.GetHost().GetText(o->node, it->second.property);
        switch (v.kind)
        {
        case TextValue::Kind::None: return false;
        case TextValue::Kind::Null: out = Value::Null(); return true;
        case TextValue::Kind::Boolean: out = Value(v.number != 0.0); return true;
        case TextValue::Kind::Number: out = Value(v.number); return true;
        case TextValue::Kind::Text: out = vm.Str(v.text); return true;
        }
        return false;
    }

    bool SetTextProperty(Vm &vm, NodeObject *o, const Name *name, const Value &value)
    {
        const auto it = TextMembers().find(name->text);
        if (it == TextMembers().end())
            return false;
        const TextMember &member = it->second;
        if (member.readOnly)
            return true;
        const bool clearable = member.property == TextProperty::Restrict || member.property == TextProperty::MaxChars ||
                               member.property == TextProperty::Variable;
        TextValue v;
        if (value.IsNullish() && clearable)
            v = TextValue::OfNull();
        else if (member.type == Type::Text)
            v = TextValue::OfText(vm.ToText(value));
        else if (member.type == Type::Boolean)
            v = TextValue::OfBool(vm.ToBoolean(value));
        else if (member.type == Type::AutoSize)
            v = TextValue::OfText(value.IsString() ? value.s->text : vm.ToBoolean(value) ? "left" : "none");
        else
        {
            const double d = vm.ToNumber(value);
            if (std::isnan(d))
                return true;
            v = TextValue::OfNumber(d);
        }
        if (vm.GetHost().SetText(o->node, member.property, v))
            return true;
        vm.Missing(("TextField." + name->text).c_str());
        return false;
    }

    // ---------------------------------------------------------------------- TextFormat

    static const std::pair<const char *, TextFormat::Field> FormatFields[] = {
        {"font", TextFormat::Font},
        {"size", TextFormat::Size},
        {"color", TextFormat::Color},
        {"bold", TextFormat::Bold},
        {"italic", TextFormat::Italic},
        {"underline", TextFormat::Underline},
        {"align", TextFormat::Align},
        {"leftMargin", TextFormat::LeftMargin},
        {"rightMargin", TextFormat::RightMargin},
        {"indent", TextFormat::Indent},
        {"leading", TextFormat::Leading},
        {"letterSpacing", TextFormat::LetterSpacing},
        {"kerning", TextFormat::Kerning},
        {"alpha", TextFormat::Alpha},
    };

    static Value FieldOf(Vm &vm, const TextFormat &f, TextFormat::Field field)
    {
        if (!f.Has(field))
            return Value::Null();
        switch (field)
        {
        case TextFormat::Font: return vm.Str(f.font);
        case TextFormat::Size: return Value(f.size);
        case TextFormat::Color: return Value(f.color);
        case TextFormat::Bold: return Value(f.bold);
        case TextFormat::Italic: return Value(f.italic);
        case TextFormat::Underline: return Value(f.underline);
        case TextFormat::Align: return vm.Str(f.align);
        case TextFormat::LeftMargin: return Value(f.leftMargin);
        case TextFormat::RightMargin: return Value(f.rightMargin);
        case TextFormat::Indent: return Value(f.indent);
        case TextFormat::Leading: return Value(f.leading);
        case TextFormat::LetterSpacing: return Value(f.letterSpacing);
        case TextFormat::Kerning: return Value(f.kerning);
        case TextFormat::Alpha: return Value(f.alpha);
        }
        return Value::Null();
    }

    static Value FormatObject(Vm &vm, const TextFormat &f)
    {
        Object *o = vm.Make<Object>(vm.protos.textFormat);
        for (const auto &[name, field] : FormatFields)
            vm.Set(o, name, FieldOf(vm, f, field));
        return Value(o);
    }

    static TextFormat ReadFormat(Vm &vm, Object *o)
    {
        TextFormat f;
        for (const auto &[name, field] : FormatFields)
        {
            const Value v = vm.Get(o, name);
            if (v.IsNullish())
                continue;
            f.set |= field;
            switch (field)
            {
            case TextFormat::Font: f.font = vm.ToText(v); break;
            case TextFormat::Size: f.size = vm.ToNumber(v); break;
            case TextFormat::Color: f.color = uint32_t(vm.ToInt32(v)) & 0xFFFFFF; break;
            case TextFormat::Bold: f.bold = vm.ToBoolean(v); break;
            case TextFormat::Italic: f.italic = vm.ToBoolean(v); break;
            case TextFormat::Underline: f.underline = vm.ToBoolean(v); break;
            case TextFormat::Align: f.align = vm.ToText(v); break;
            case TextFormat::LeftMargin: f.leftMargin = vm.ToNumber(v); break;
            case TextFormat::RightMargin: f.rightMargin = vm.ToNumber(v); break;
            case TextFormat::Indent: f.indent = vm.ToNumber(v); break;
            case TextFormat::Leading: f.leading = vm.ToNumber(v); break;
            case TextFormat::LetterSpacing: f.letterSpacing = vm.ToNumber(v); break;
            case TextFormat::Kerning: f.kerning = vm.ToBoolean(v); break;
            case TextFormat::Alpha: f.alpha = vm.ToNumber(v); break;
            }
        }
        return f;
    }

    static Value TextFormatNew(Call &c)
    {
        Object *self = c.constructing ? SelfObject(c) : nullptr;
        if (!self)
            return Value();
        static const char *const order[] = {"font",   "size",  "color",      "bold",        "italic", "underline", "url",
                                            "target", "align", "leftMargin", "rightMargin", "indent", "leading"};
        for (size_t i = 0; i < std::size(order); i++)
            c.vm.Set(self, order[i], c.Has(i) ? c.args[i] : Value::Null());
        return Value();
    }

    // ---------------------------------------------------------------------- TextField

    static Node *SelfField(Call &c) { return SelfNode(c, NodeKind::Text); }

    // (), (begin) and (begin, end), in front of `extra` other arguments. One alone goes to the end of the text, unlike in
    // Flash: 0x1003A340, 0x1003A5D0.
    static void RangeArgs(Call &c, size_t extra, int &begin, int &end)
    {
        begin = end = -1;
        const size_t count = c.Count() > extra ? c.Count() - extra : 0;
        if (count >= 1)
        {
            begin = std::max(0, c.vm.ToInt32(c.args[0]));
            end = count >= 2 ? c.vm.ToInt32(c.args[1]) : std::numeric_limits<int>::max();
        }
    }

    static Value SetTextFormatFn(Call &c)
    {
        Node *self = SelfField(c);
        Object *format = c.Count() ? c.args[c.Count() - 1].AsObject() : nullptr;
        if (!self || !format)
            return Value();
        int begin, end;
        RangeArgs(c, 1, begin, end);
        c.vm.GetHost().SetTextFormat(self, begin, end, ReadFormat(c.vm, format));
        return Value();
    }

    static bool ReadSubstitution(Call &c, const Value &v, ImageSubstitution &out, unsigned index)
    {
        Vm &vm = c.vm;
        if (!v.IsObject())
            return false;
        const std::string path = vm.Describe(c.self);
        const Value find = vm.Get(v.o, "subString");
        if (!find.IsString() || find.s->text.empty())
        {
            vm.Report("imagesub1", "%s.setImageSubstitutions() failed for #%u element - subString should be specified",
                      path.c_str(), index);
            return false;
        }
        if (find.s->Length() > 15)
        {
            vm.Report("imagesub2",
                      "%s.setImageSubstitutions() failed for #%u element - length of subString should not exceed 15 "
                      "characters",
                      path.c_str(), index);
            return false;
        }
        const Value image = vm.Get(v.o, "image");
        if (!image.IsObject() || image.o->type != ObjectType::Native || image.o->proto != vm.protos.bitmapData)
        {
            vm.Report("imagesub3",
                      "%s.setImageSubstitutions() failed for #%u element - 'image' is not specified or not a BitmapData",
                      path.c_str(), index);
            return false;
        }
        out.find = find.s->text;
        out.image = static_cast<NativeObject *>(image.o)->text;
        const auto number = [&](const char *name) {
            const Value field = vm.Get(v.o, name);
            const double d = field.IsNullish() ? 0.0 : vm.ToNumber(field);
            return std::isnan(d) ? 0.0 : d;
        };
        out.width = number("width");
        out.height = number("height");
        out.baseLineX = number("baseLineX");
        out.baseLineY = number("baseLineY");
        out.hasBaseLineY = !vm.Get(v.o, "baseLineY").IsNullish();
        const Value id = vm.Get(v.o, "id");
        if (!id.IsNullish())
            out.id = vm.ToText(id);
        return true;
    }

    static Value SetImageSubstitutionsFn(Call &c)
    {
        Node *self = SelfField(c);
        if (!self || !c.Count())
            return Value(false);
        std::vector<ImageSubstitution> images;
        ImageSubstitution image;
        if (const ArrayObject *list = ArrayArg(c, 0))
        {
            for (size_t i = 0; i < list->items.size(); i++)
            {
                image = {};
                if (ReadSubstitution(c, list->At(i), image, unsigned(i)))
                    images.push_back(image);
            }
        }
        else if (ReadSubstitution(c, c.Arg(0), image, 0))
            images.push_back(image);
        if (!images.empty() || c.Arg(0).kind == Kind::Null)
            c.vm.GetHost().SetImageSubstitutions(self, images);
        return Value(false); // whatever became of it
    }

    static int LengthOf(Host &host, Node *text) { return int(host.GetText(text, TextProperty::Length).number); }

    void Vm::DefineText()
    {
        Object *p = protos.textField = NewObject();
        FunctionObject *field = DefineClass(global_, "TextField", [](Call &) { return Value(); }, p);
        DefineMethod(field, "getFontList", [](Call &c) {
            c.vm.Missing("TextField.getFontList");
            return Value(c.vm.NewArray());
        });
        DefineMethod(p, "getTextFormat", [](Call &c) {
            Node *self = SelfField(c);
            if (!self)
                return Value();
            int begin, end;
            RangeArgs(c, 0, begin, end);
            return FormatObject(c.vm, c.vm.GetHost().GetTextFormat(self, begin, end));
        });
        DefineMethod(p, "setTextFormat", SetTextFormatFn);
        DefineMethod(p, "getNewTextFormat", [](Call &c) {
            Node *self = SelfField(c);
            return self ? FormatObject(c.vm, c.vm.GetHost().GetNewTextFormat(self)) : Value();
        });
        DefineMethod(p, "setNewTextFormat", [](Call &c) {
            Node *self = SelfField(c);
            if (Object *format = c.Arg(0).AsObject(); self && format)
                c.vm.GetHost().SetNewTextFormat(self, ReadFormat(c.vm, format));
            return Value();
        });
        DefineMethod(p, "replaceText", [](Call &c) {
            if (Node *self = SelfField(c))
                c.vm.GetHost().ReplaceText(self, c.vm.ToInt32(c.Arg(0)), c.vm.ToInt32(c.Arg(1)), c.vm.ToText(c.Arg(2)));
            return Value();
        });
        DefineMethod(p, "replaceSel", [](Call &c) {
            if (Node *self = SelfField(c))
            {
                int begin = 0, end = 0, caret = 0;
                c.vm.GetHost().GetSelection(self, begin, end, caret);
                c.vm.GetHost().ReplaceText(self, std::min(begin, end), std::max(begin, end), c.vm.ToText(c.Arg(0)));
            }
            return Value();
        });
        DefineMethod(p, "appendText", [](Call &c) {
            if (Node *self = SelfField(c))
            {
                const int length = LengthOf(c.vm.GetHost(), self);
                c.vm.GetHost().ReplaceText(self, length, length, c.vm.ToText(c.Arg(0)));
            }
            return Value();
        });
        DefineMethod(p, "removeTextField", [](Call &c) {
            Node *self = SelfField(c);
            if (self && c.vm.GetHost().DepthOf(self) >= 0)
                c.vm.GetHost().Remove(self);
            return Value();
        });
        DefineMethod(p, "getDepth", [](Call &c) {
            Node *self = SelfField(c);
            return self ? Value(c.vm.GetHost().DepthOf(self)) : Value();
        });
        DefineMethod(p, "setImageSubstitutions", SetImageSubstitutionsFn);
        DefineMethod(p, "updateImageSubstitution", [](Call &c) {
            c.vm.Missing("TextField.updateImageSubstitution");
            return Value();
        });
        // Every field has its own listeners, so only the methods are shared; the list is made on first use.
        DefineMethod(p, "addListener", AddListener);
        DefineMethod(p, "removeListener", RemoveListener);

        protos.textFormat = NewObject();
        DefineClass(global_, "TextFormat", TextFormatNew, protos.textFormat);
        DefineMethod(protos.textFormat, "getTextExtent", [](Call &c) {
            c.vm.Missing("TextFormat.getTextExtent");
            return Value();
        });
    }
}
