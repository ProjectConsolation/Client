// The player's text fields and the drawing API.

#include <algorithm>
#include <cmath>

#include "avm1_player.h"

namespace gfx::avm1
{
    static movie::Rgba ColorFrom(uint32_t rgb, double alpha = 100.0)
    {
        return {uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb),
                uint8_t(std::clamp(alpha, 0.0, 100.0) * 2.55 + 0.5)};
    }

    static uint32_t RgbOf(const movie::Rgba &c) { return uint32_t(c.r) << 16 | uint32_t(c.g) << 8 | c.b; }
    static float ToTwips(double pixels) { return float(pixels * movie::TwipsPerPixel); }

    // ---------------------------------------------------------------------- text fields

    movie::EditTextObject *Player::AsText(Object *node)
    {
        return node && node->kind == movie::DisplayKind::EditText ? static_cast<TextObject *>(node) : nullptr;
    }

    Player::TextState &Player::StateOf(Object *text)
    {
        std::unique_ptr<TextState> &state = extras_[text].text;
        if (!state)
            state = std::make_unique<TextState>();
        return *state;
    }

    // Fields share the definition from the file until a script changes one of them.
    movie::EditTextDef &Player::OwnDef(TextObject &text)
    {
        if (!text.ownDef)
        {
            text.ownDef = std::make_unique<movie::EditTextDef>(text.Def());
            text.def = text.ownDef.get();
        }
        return *static_cast<movie::EditTextDef *>(text.ownDef.get());
    }

    static int LengthOf(const std::string &utf8) { return int(String(utf8).Length()); }

    void Player::TextChanged(TextObject &text)
    {
        TextState &state = StateOf(&text);
        const int length = LengthOf(text.text);
        state.caret = std::clamp(state.caret, 0, length);
        state.selectionBegin = std::clamp(state.selectionBegin, 0, length);
        state.selectionEnd = std::clamp(state.selectionEnd, 0, length);
        text.caret = uint32_t(state.caret);
        text.selectionBegin = uint32_t(state.selectionBegin);
        text.selectionEnd = uint32_t(state.selectionEnd);
        text.showAllLines = state.autoSize != "none";
        if (!movie_ || !movie_->fonts || state.autoSize == "none")
            return;
        movie::EditTextDef &def = OwnDef(text);
        const movie::TextLayout &layout = text.Layout();
        const float width = layout.width + ToTwips(4), height = layout.height + ToTwips(4);
        movie::Rect &box = def.bounds;
        if (!def.wordWrap)
        {
            if (state.autoSize == "right")
                box.xMin = box.xMax - width;
            else if (state.autoSize == "center")
            {
                const float middle = (box.xMin + box.xMax) * 0.5f;
                box.xMin = middle - width * 0.5f;
                box.xMax = middle + width * 0.5f;
            }
            else
                box.xMax = box.xMin + width;
        }
        box.yMax = box.yMin + height;
    }

    Node *Player::CreateTextField(Node *parent, const std::string &name, int depth, double x, double y, double width,
                                  double height)
    {
        auto def = std::make_unique<movie::EditTextDef>();
        def->bounds = {0.0f, 0.0f, ToTwips(std::max(0.0, width)), ToTwips(std::max(0.0, height))};
        def->readOnly = true;
        def->noSelect = false;
        def->hasFontClass = true;
        def->fontClass = "Times New Roman";
        def->fontHeight = uint16_t(ToTwips(12));
        def->hasTextColor = true;
        const std::shared_ptr<TextObject> text = std::make_shared<TextObject>(movie_.get(), def.get(), parent->source);
        text->ownDef = std::move(def);
        text->matrix = movie::Matrix::Translation(ToTwips(x), ToTwips(y));
        text->scriptOwnsTransform = true;
        Place(AsClip(parent), text, name, depth);
        return text.get();
    }

    void Player::SetTextExtent(Node *node, double pixels, bool width)
    {
        TextObject &text = *AsText(node);
        movie::Rect &box = OwnDef(text).bounds;
        if (width)
            box.xMax = ToTwips(pixels) + box.xMin;
        else
            box.yMax = ToTwips(pixels) + box.yMin;
        TextChanged(text);
    }

    static const char *const VerticalAlignNames[] = {"none", "top", "bottom", "center"};

    TextValue Player::GetText(Node *node, TextProperty property)
    {
        TextObject &text = *AsText(node);
        const movie::EditTextDef &def = text.Def();
        const TextState &state = StateOf(node);
        const bool laidOut = movie_->fonts != nullptr;
        const auto pixels = [](float twips) { return TextValue::OfNumber(double(twips) / movie::TwipsPerPixel); };
        switch (property)
        {
        case TextProperty::Text: return TextValue::OfText(text.text);
        case TextProperty::HtmlText:
            return TextValue::OfText(text.htmlText.empty() ? def.html ? EscapeHtml(text.text) : text.text : text.htmlText);
        case TextProperty::Html: return TextValue::OfBool(def.html);
        case TextProperty::AutoSize: return TextValue::OfText(state.autoSize);
        case TextProperty::TextColor: return TextValue::OfNumber(RgbOf(text.textColor));
        // Whole pixels: 0x100367B0, cases 38 and 39.
        case TextProperty::TextWidth:
            return TextValue::OfNumber(laidOut ? int(text.Layout().width / movie::TwipsPerPixel) : 0);
        case TextProperty::TextHeight:
            return TextValue::OfNumber(laidOut ? int(text.Layout().height / movie::TwipsPerPixel) : 0);
        case TextProperty::Length: return TextValue::OfNumber(LengthOf(text.text));
        case TextProperty::Type: return TextValue::OfText(state.type);
        case TextProperty::Multiline: return TextValue::OfBool(def.multiline);
        case TextProperty::WordWrap: return TextValue::OfBool(def.wordWrap);
        case TextProperty::Password: return TextValue::OfBool(def.password);
        case TextProperty::Selectable: return TextValue::OfBool(state.selectable);
        case TextProperty::EmbedFonts: return TextValue::OfBool(def.useOutlines);
        case TextProperty::Border: return TextValue::OfBool(def.border);
        case TextProperty::BorderColor: return TextValue::OfNumber(RgbOf(text.borderColor));
        case TextProperty::Background: return TextValue::OfBool(text.background);
        case TextProperty::BackgroundColor: return TextValue::OfNumber(RgbOf(text.backgroundColor));
        case TextProperty::MaxChars: return state.maxChars ? TextValue::OfNumber(state.maxChars) : TextValue::OfNull();
        case TextProperty::Restrict: return state.restricted ? TextValue::OfText(state.restrictTo) : TextValue::OfNull();
        case TextProperty::Scroll: return TextValue::OfNumber(text.scrollLine + 1.0);
        case TextProperty::MaxScroll: return TextValue::OfNumber(laidOut ? text.MaxScrollLine() + 1.0 : 1.0);
        case TextProperty::BottomScroll: return TextValue::OfNumber(laidOut ? text.BottomLine() + 1.0 : 1.0);
        case TextProperty::HScroll: return pixels(text.scrollX);
        case TextProperty::MaxHScroll: return pixels(laidOut ? text.MaxScrollX() : 0.0f);
        case TextProperty::AntiAliasType: return TextValue::OfText(text.readable ? "advanced" : "normal");
        case TextProperty::NoTranslate: return TextValue::OfBool(state.noTranslate);
        case TextProperty::TextAutoSize: return TextValue::OfText(text.shrinkToFit ? "shrink" : "none");
        case TextProperty::VerticalAlign:
            return TextValue::OfText(VerticalAlignNames[size_t(text.verticalAlign)]);
        case TextProperty::NumLines: return TextValue::OfNumber(laidOut ? text.Layout().lines : 1);
        case TextProperty::CaretIndex: return TextValue::OfNumber(state.caret);
        case TextProperty::Variable: return TextValue::OfNull();
        default: return {};
        }
    }

    bool Player::SetText(Node *node, TextProperty property, const TextValue &value)
    {
        TextObject &text = *AsText(node);
        TextState &state = StateOf(node);
        const bool on = value.number != 0.0;
        switch (property)
        {
        case TextProperty::Text:
        case TextProperty::HtmlText:
        {
            // Plain text is taken as it is, even by an html field.
            const bool html = property == TextProperty::HtmlText && text.Def().html;
            if (state.noTranslate && !html)
            {
                text.text = value.text;
                text.htmlText.clear();
                text.paragraph = {};
                text.runs.clear();
            }
            else if (state.noTranslate)
                text.SetHtmlText(value.text);
            else
                text.SetTranslatedText(value.text, html);
            break;
        }
        case TextProperty::Html: OwnDef(text).html = on; return true;
        case TextProperty::AutoSize: state.autoSize = value.text; break;
        case TextProperty::TextColor:
            text.textColor = ColorFrom(uint32_t(int64_t(value.number)));
            for (movie::TextRun &run : text.runs)
                run.hasColor = false;
            return true;
        case TextProperty::Type:
            state.type = value.text == "input" ? "input" : "dynamic";
            text.editable = state.type == "input";
            return true;
        case TextProperty::Multiline: OwnDef(text).multiline = on; break;
        case TextProperty::WordWrap: OwnDef(text).wordWrap = on; break;
        case TextProperty::Password: OwnDef(text).password = on; break;
        case TextProperty::Selectable: state.selectable = on; return true;
        case TextProperty::EmbedFonts: OwnDef(text).useOutlines = on; return true;
        case TextProperty::Border: OwnDef(text).border = on; return true;
        case TextProperty::BorderColor: text.borderColor = ColorFrom(uint32_t(int64_t(value.number))); return true;
        case TextProperty::Background: text.background = on; return true;
        case TextProperty::BackgroundColor:
            text.backgroundColor = ColorFrom(uint32_t(int64_t(value.number)));
            return true;
        case TextProperty::MaxChars:
            state.maxChars = value.kind == TextValue::Kind::Null ? 0 : int(value.number);
            return true;
        case TextProperty::Restrict:
            state.restricted = value.kind != TextValue::Kind::Null;
            state.restrictTo = value.text;
            return true;
        case TextProperty::Scroll:
            text.SetScrollLine(uint32_t(std::max(0.0, value.number - 1.0)));
            vm_.QueueEvent(node, ClipEvent::Scroller);
            return true;
        case TextProperty::HScroll: text.SetScrollX(ToTwips(value.number)); return true;
        case TextProperty::AntiAliasType: text.readable = value.text == "advanced"; return true;
        case TextProperty::NoTranslate: state.noTranslate = on; return true;
        case TextProperty::TextAutoSize:
            if (value.text == "fit")
                return false;
            text.shrinkToFit = value.text == "shrink";
            break;
        case TextProperty::VerticalAlign:
            text.verticalAlign = TextObject::VerticalAlign::None;
            for (size_t i = 1; i < std::size(VerticalAlignNames); i++)
                if (value.text == VerticalAlignNames[i])
                    text.verticalAlign = TextObject::VerticalAlign(i);
            break;
        case TextProperty::CondenseWhite:
        case TextProperty::MouseWheelEnabled: return !on; // off is what the player does anyway
        case TextProperty::Variable: return value.kind == TextValue::Kind::Null || value.text.empty();
        default: return false;
        }
        TextChanged(text);
        return true;
    }

    static const char *const AlignNames[] = {"left", "right", "center", "justify"};

    static std::string FontNameOf(const movie::EditTextObject &text)
    {
        const movie::EditTextDef &def = text.Def();
        if (def.hasFontClass)
            return def.fontClass;
        const movie::FontDef *font = text.Source().Get<movie::FontDef>(def.fontId, movie::CharacterType::Font);
        return font ? font->name : std::string();
    }

    static TextFormat WholeFormat(const movie::EditTextObject &text)
    {
        const movie::EditTextDef &def = text.Def();
        TextFormat f;
        f.set = TextFormat::Font | TextFormat::Size | TextFormat::Color | TextFormat::Bold | TextFormat::Italic |
                TextFormat::Underline | TextFormat::Align | TextFormat::LeftMargin | TextFormat::RightMargin |
                TextFormat::Indent | TextFormat::Leading | TextFormat::LetterSpacing | TextFormat::Kerning |
                TextFormat::Alpha;
        f.font = FontNameOf(text);
        f.size = def.fontHeight / movie::TwipsPerPixel;
        f.color = RgbOf(text.textColor);
        f.alpha = text.textColor.a / 2.55;
        f.bold = text.bold;
        f.italic = text.italic;
        f.align = AlignNames[int(def.align) & 3];
        f.leftMargin = def.leftMargin / movie::TwipsPerPixel;
        f.rightMargin = def.rightMargin / movie::TwipsPerPixel;
        f.indent = def.indent / movie::TwipsPerPixel;
        f.leading = def.leading / movie::TwipsPerPixel;
        f.letterSpacing = text.letterSpacing;
        f.kerning = text.kerning;
        return f;
    }

    TextFormat Player::GetTextFormat(Node *node, int begin, int end)
    {
        const TextObject &text = *AsText(node);
        TextFormat f = WholeFormat(text);
        const bool whole = begin < 0;
        const uint32_t from = whole ? 0u : uint32_t(begin);
        const uint32_t length = std::max(1u, uint32_t(LengthOf(text.text)));
        const uint32_t to = whole ? length : std::min(length, uint32_t(std::max(begin, end)));
        const auto twips = [](const std::optional<float> &value, double &out) {
            if (value)
                out = *value / movie::TwipsPerPixel;
        };
        if (text.paragraph.align)
            f.align = AlignNames[int(*text.paragraph.align) & 3];
        twips(text.paragraph.leftMargin, f.leftMargin);
        twips(text.paragraph.rightMargin, f.rightMargin);
        twips(text.paragraph.indent, f.indent);
        twips(text.paragraph.leading, f.leading);
        for (const movie::TextRun &run : text.runs)
        {
            if (run.begin >= to || run.end <= from)
                continue;
            // What only part of the range has is not known for the whole of it.
            const bool covers = run.begin <= from && run.end >= to;
            const auto take = [&](bool has, TextFormat::Field field, auto &&set) {
                if (!has)
                    return;
                if (covers)
                    set();
                else
                    f.set &= ~uint32_t(field);
            };
            take(run.hasColor, TextFormat::Color, [&] { f.color = RgbOf(run.color); });
            take(run.height > 0.0f, TextFormat::Size, [&] { f.size = run.height / movie::TwipsPerPixel; });
            take(run.bold >= 0, TextFormat::Bold, [&] { f.bold = run.bold != 0; });
            take(run.italic >= 0, TextFormat::Italic, [&] { f.italic = run.italic != 0; });
            take(!run.face.empty(), TextFormat::Font, [&] { f.font = run.face; });
            take(run.hasLetterSpacing, TextFormat::LetterSpacing, [&] { f.letterSpacing = run.letterSpacing; });
            take(run.kerning >= 0, TextFormat::Kerning, [&] { f.kerning = run.kerning != 0; });
            take(run.underline, TextFormat::Underline, [&] { f.underline = true; });
        }
        return f;
    }

    static float FontHeightOf(const TextFormat &f) { return ToTwips(std::clamp(f.size, 0.0, 3000.0)); }

    // jb_mp_s: 0x1003A340, 0x1009F310. Only the text that is there now changes: text that is set later has the field's own
    // format again.
    void Player::SetTextFormat(Node *node, int begin, int end, const TextFormat &f)
    {
        TextObject &text = *AsText(node);
        const uint32_t length = uint32_t(LengthOf(text.text));
        // Behind the last character is the end of the text, which has a format too: it is all that an empty text has.
        const uint32_t from = begin < 0 ? 0 : uint32_t(begin);
        const uint32_t to = begin < 0 || uint32_t(std::max(end, 0)) >= length ? length + 1 : uint32_t(std::max(end, 0));

        if (f.Has(TextFormat::Align))
            for (int i = 0; i < 4; i++)
                if (f.align == AlignNames[i])
                    text.paragraph.align = movie::TextAlign(i);
        if (f.Has(TextFormat::LeftMargin))
            text.paragraph.leftMargin = std::max(0.0f, ToTwips(f.leftMargin));
        if (f.Has(TextFormat::RightMargin))
            text.paragraph.rightMargin = std::max(0.0f, ToTwips(f.rightMargin));
        if (f.Has(TextFormat::Indent))
            text.paragraph.indent = ToTwips(f.indent);
        if (f.Has(TextFormat::Leading))
            text.paragraph.leading = ToTwips(f.leading);

        const auto apply = [&](movie::TextRun &run) {
            if (f.Has(TextFormat::Color) || f.Has(TextFormat::Alpha))
            {
                const movie::Rgba now = run.hasColor ? run.color : text.textColor;
                run.hasColor = true;
                run.color = ColorFrom(f.Has(TextFormat::Color) ? f.color : RgbOf(now),
                                      f.Has(TextFormat::Alpha) ? f.alpha : now.a / 2.55);
            }
            if (f.Has(TextFormat::Size))
                run.height = FontHeightOf(f);
            if (f.Has(TextFormat::Bold))
                run.bold = f.bold;
            if (f.Has(TextFormat::Italic))
                run.italic = f.italic;
            if (f.Has(TextFormat::LetterSpacing))
            {
                run.hasLetterSpacing = true;
                run.letterSpacing = float(f.letterSpacing);
            }
            if (f.Has(TextFormat::Kerning))
                run.kerning = f.kerning;
            if (f.Has(TextFormat::Font))
                run.face = f.font;
        };

        // The runs are cut where the range begins and ends, so that each piece keeps what the format leaves alone.
        std::vector<uint32_t> cuts{0, from, to, length + 1};
        for (const movie::TextRun &run : text.runs)
            cuts.insert(cuts.end(), {std::min(run.begin, length + 1), std::min(run.end, length + 1)});
        std::sort(cuts.begin(), cuts.end());
        cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
        std::vector<movie::TextRun> runs;
        for (size_t i = 0; i + 1 < cuts.size(); i++)
        {
            movie::TextRun piece;
            bool formatted = false;
            for (const movie::TextRun &run : text.runs)
                if (run.begin <= cuts[i] && run.end >= cuts[i + 1])
                {
                    piece = run;
                    formatted = true;
                }
            if (cuts[i] >= from && cuts[i + 1] <= to)
            {
                apply(piece);
                formatted = true;
            }
            piece.begin = cuts[i];
            piece.end = cuts[i + 1];
            if (formatted)
                runs.push_back(piece);
        }
        text.runs = std::move(runs);

        if (f.Has(TextFormat::Underline) && f.underline)
            vm_.Missing("TextFormat.underline");
        TextChanged(text);
    }

    TextFormat Player::GetNewTextFormat(Node *node) { return WholeFormat(*AsText(node)); }

    // jb_mp_s: 0x1003A970. The field's own format; the text that is there now keeps the old one.
    void Player::SetNewTextFormat(Node *node, const TextFormat &f)
    {
        TextObject &text = *AsText(node);
        if (!text.text.empty())
        {
            // The runs lie over the old format, so they get what they do not say themselves.
            const std::vector<movie::TextRun> runs = text.runs;
            const TextObject::ParagraphFormat paragraph = text.paragraph;
            text.runs.clear();
            SetTextFormat(node, -1, -1, WholeFormat(text));
            const movie::TextRun base = text.runs.front();
            for (movie::TextRun run : runs)
            {
                if (!run.hasColor)
                    run.hasColor = true, run.color = base.color;
                run.height = run.height > 0.0f ? run.height : base.height;
                run.bold = run.bold >= 0 ? run.bold : base.bold;
                run.italic = run.italic >= 0 ? run.italic : base.italic;
                run.kerning = run.kerning >= 0 ? run.kerning : base.kerning;
                if (!run.hasLetterSpacing)
                    run.hasLetterSpacing = true, run.letterSpacing = base.letterSpacing;
                if (run.face.empty())
                    run.face = base.face;
                text.runs.push_back(run);
            }
            text.paragraph.align = paragraph.align ? paragraph.align : text.paragraph.align;
            text.paragraph.leftMargin = paragraph.leftMargin ? paragraph.leftMargin : text.paragraph.leftMargin;
            text.paragraph.rightMargin = paragraph.rightMargin ? paragraph.rightMargin : text.paragraph.rightMargin;
            text.paragraph.indent = paragraph.indent ? paragraph.indent : text.paragraph.indent;
            text.paragraph.leading = paragraph.leading ? paragraph.leading : text.paragraph.leading;
        }

        movie::EditTextDef &def = OwnDef(text);
        if (f.Has(TextFormat::Align))
            for (int i = 0; i < 4; i++)
                if (f.align == AlignNames[i])
                    def.align = movie::TextAlign(i);
        if (f.Has(TextFormat::LeftMargin))
            def.leftMargin = uint16_t(std::max(0.0f, ToTwips(f.leftMargin)));
        if (f.Has(TextFormat::RightMargin))
            def.rightMargin = uint16_t(std::max(0.0f, ToTwips(f.rightMargin)));
        if (f.Has(TextFormat::Indent))
            def.indent = uint16_t(std::max(0.0f, ToTwips(f.indent)));
        if (f.Has(TextFormat::Leading))
        {
            def.leading = int16_t(ToTwips(f.leading));
            def.hasLayout = true;
        }
        if (f.Has(TextFormat::Font) && f.font != FontNameOf(text))
        {
            def.hasFontClass = true;
            def.fontClass = f.font;
        }
        if (f.Has(TextFormat::Size))
            def.fontHeight = uint16_t(FontHeightOf(f));
        if (f.Has(TextFormat::Color) || f.Has(TextFormat::Alpha))
            text.textColor = ColorFrom(f.Has(TextFormat::Color) ? f.color : RgbOf(text.textColor),
                                       f.Has(TextFormat::Alpha) ? f.alpha : text.textColor.a / 2.55);
        if (f.Has(TextFormat::Bold))
            text.bold = f.bold;
        if (f.Has(TextFormat::Italic))
            text.italic = f.italic;
        if (f.Has(TextFormat::LetterSpacing))
            text.letterSpacing = float(f.letterSpacing);
        if (f.Has(TextFormat::Kerning))
            text.kerning = f.kerning;
        TextChanged(text);
    }

    void Player::ReplaceText(Node *node, int begin, int end, const std::string &with)
    {
        TextObject &text = *AsText(node);
        const String now(text.text);
        const int length = int(now.Length());
        begin = std::clamp(begin, 0, length);
        end = std::clamp(end, begin, length);
        text.text = now.Slice(0, uint32_t(begin)) + with + now.Slice(uint32_t(end), uint32_t(length));
        const int moved = LengthOf(with) - (end - begin);
        for (movie::TextRun &run : text.runs)
        {
            if (int(run.begin) >= end)
                run.begin = uint32_t(std::max(0, int(run.begin) + moved));
            if (int(run.end) >= end)
                run.end = uint32_t(std::max(0, int(run.end) + moved));
        }
        text.htmlText.clear();
        TextState &state = StateOf(node);
        state.caret = state.selectionBegin = state.selectionEnd = begin + LengthOf(with);
        TextChanged(text);
    }

    // jb_mp_s: 0x1003C660, 0x1003BE90
    void Player::SetImageSubstitutions(Node *node, const std::vector<ImageSubstitution> &images)
    {
        // They come on top of those that the text has; only an empty list takes them away.
        TextObject &text = *AsText(node);
        if (images.empty())
            text.images.clear();
        for (const ImageSubstitution &from : images)
        {
            movie::TextImage image;
            const movie::ExternalImageDef *def = FindImage(from.image);
            if (!def)
                continue;
            image.image = def;
            image.find = movie::DecodeUtf8(from.find);
            if (def->targetWidth <= 0 || def->targetHeight <= 0)
                continue;
            const float ownWidth = ToTwips(def->targetWidth), ownHeight = ToTwips(def->targetHeight);
            image.width = from.width > 0.0 ? ToTwips(from.width) : ownWidth;
            image.height = from.height > 0.0 ? ToTwips(from.height) : ownHeight;
            // The baseline is in pixels of the image itself. Without one the lowest of them is below the line.
            image.baseX = ToTwips(from.baseLineX) * image.width / ownWidth;
            image.baseY = (from.hasBaseLineY ? ToTwips(from.baseLineY) : ownHeight - movie::TwipsPerPixel) * image.height / ownHeight;
            text.images.push_back(std::move(image));
        }
        TextChanged(text);
    }

    void Player::GetSelection(Node *node, int &begin, int &end, int &caret)
    {
        const TextState &state = StateOf(node);
        begin = state.selectionBegin;
        end = state.selectionEnd;
        caret = state.caret;
    }

    void Player::SetSelection(Node *node, int begin, int end)
    {
        TextState &state = StateOf(node);
        state.selectionBegin = begin;
        state.selectionEnd = state.caret = end;
        TextObject &text = *AsText(node);
        TextChanged(text);
        text.ScrollToCaret(text.caret);
    }

    // ---------------------------------------------------------------------- typing

    void Player::EditKey(TextObject &text, int code)
    {
        const TextState &state = StateOf(&text);
        const int begin = std::min(state.selectionBegin, state.selectionEnd);
        const int end = std::max(state.selectionBegin, state.selectionEnd);
        const int length = LengthOf(text.text);
        const auto go = [&](int to) {
            to = std::clamp(to, 0, length);
            SetSelection(&text, IsKeyDown(16) ? StateOf(&text).selectionBegin : to, to);
        };
        switch (code)
        {
        case 8:  // backspace
        case 46: // delete
            if (begin != end)
                ReplaceText(&text, begin, end, {});
            else if (code == 8 && begin > 0)
                ReplaceText(&text, begin - 1, begin, {});
            else if (code == 46 && begin < length)
                ReplaceText(&text, begin, begin + 1, {});
            else
                return;
            vm_.QueueEvent(&text, ClipEvent::Changed);
            break;
        case 35: go(length); break;
        case 36: go(0); break;
        case 37: go(state.caret - 1); break;
        case 39: go(state.caret + 1); break;
        default: break;
        }
    }

    // TextField.restrict: "A-Z 0-9" allows those, "^a-z" allows everything else, and a backslash takes ^, - and \.
    static bool Allowed(const std::string &rule, uint32_t character)
    {
        bool allow = !rule.empty() && rule[0] == '^', wanted = !allow;
        uint32_t previous = 0;
        bool range = false;
        for (size_t at = rule.empty() || rule[0] != '^' ? 0 : 1; at < rule.size();)
        {
            uint32_t c = NextUtf8(rule, at);
            if (c == '^')
            {
                wanted = !wanted;
                previous = 0;
                continue;
            }
            if (c == '-' && previous)
            {
                range = true;
                continue;
            }
            if (c == '\\' && at < rule.size())
                c = NextUtf8(rule, at);
            const uint32_t first = range ? previous : c;
            if (character >= first && character <= c)
                allow = wanted;
            previous = c;
            range = false;
        }
        return allow;
    }

    void Player::EditCharacter(TextObject &text, uint32_t character)
    {
        const TextState &state = StateOf(&text);
        if (character == '\r')
            character = '\n';
        if (character == '\n' ? !text.Def().multiline : character < 32 || character == 127)
            return;
        const int begin = std::min(state.selectionBegin, state.selectionEnd);
        const int end = std::max(state.selectionBegin, state.selectionEnd);
        if (state.restricted && !Allowed(state.restrictTo, character))
            return;
        if (state.maxChars && LengthOf(text.text) - (end - begin) >= state.maxChars)
            return;
        std::string typed;
        AppendUtf8(typed, character);
        ReplaceText(&text, begin, end, typed);
        text.ScrollToCaret(text.caret);
        vm_.QueueEvent(&text, ClipEvent::Changed);
    }

    // ---------------------------------------------------------------------- drawing

    movie::ShapePath &Player::Drawing::Path()
    {
        if (!open || paths.empty())
        {
            movie::ShapePath path;
            path.fill1 = fill;
            path.line = line;
            path.group = group;
            path.startX = penX;
            path.startY = penY;
            paths.push_back(std::move(path));
            open = true;
        }
        dirty = true;
        return paths.back();
    }

    // A fill is closed with a straight edge that is not stroked.
    void Player::Drawing::CloseFill()
    {
        if (fill >= 0 && (penX != startX || penY != startY))
        {
            movie::ShapePath close;
            close.fill1 = fill;
            close.group = group;
            close.startX = penX;
            close.startY = penY;
            close.edges.push_back({0.0f, 0.0f, startX, startY, false});
            paths.push_back(std::move(close));
            penX = startX;
            penY = startY;
            dirty = true;
        }
        open = false;
    }

    void Player::Drawing::StartFill(const movie::FillStyle &style)
    {
        CloseFill();
        fills.push_back(style);
        fill = int(fills.size()) - 1;
        group++;
        startX = penX;
        startY = penY;
    }

    void Player::RebuildDrawings()
    {
        for (auto &[object, extra] : extras_)
        {
            if (!extra.drawing || !extra.drawing->dirty)
                continue;
            Drawing &d = *extra.drawing;
            d.dirty = false;
            object->graphics.reset();
            if (d.paths.empty())
                continue;
            auto mesh = std::make_shared<movie::ShapeMesh>();
            movie::TessellatePaths(d.fills, d.lines, d.paths, movie::FillRule::EvenOdd, movie::DefaultTolerance, *mesh);
            object->graphics = std::move(mesh);
        }
    }

    void Player::DrawClear(Node *clip)
    {
        std::unique_ptr<Drawing> &d = extras_[clip].drawing;
        d = std::make_unique<Drawing>();
        d->dirty = true;
    }

    // The clip's drawing, made when there is none.
    template <typename Extra> static auto &DrawingOf(Extra &extra)
    {
        if (!extra.drawing)
            extra.drawing = std::make_unique<typename decltype(extra.drawing)::element_type>();
        return *extra.drawing;
    }

    void Player::DrawBeginFill(Node *clip, uint32_t rgb, double alpha)
    {
        movie::FillStyle style;
        style.color = ColorFrom(rgb, alpha);
        DrawingOf(extras_[clip]).StartFill(style);
    }

    void Player::DrawBeginGradient(Node *clip, const GradientFormat &g)
    {
        movie::FillStyle style;
        style.type = !g.radial               ? movie::FillType::LinearGradient
                     : g.focalPoint != 0.0 ? movie::FillType::FocalGradient
                                             : movie::FillType::RadialGradient;
        style.matrix = g.matrix;
        style.gradient.focalPoint = float(std::clamp(g.focalPoint, -1.0, 1.0));
        style.gradient.spread = g.spread == "reflect"  ? movie::SpreadMode::Reflect
                                : g.spread == "repeat" ? movie::SpreadMode::Repeat
                                                       : movie::SpreadMode::Pad;
        style.gradient.interpolation =
            g.interpolation == "linearRGB" ? movie::InterpolationMode::LinearRgb : movie::InterpolationMode::Rgb;
        for (size_t i = 0; i < g.colors.size(); i++)
            style.gradient.records.push_back(
                {uint8_t(std::clamp(g.ratios[i], 0.0, 255.0)), ColorFrom(g.colors[i], g.alphas[i])});
        DrawingOf(extras_[clip]).StartFill(style);
    }

    void Player::DrawEndFill(Node *clip)
    {
        Drawing &d = DrawingOf(extras_[clip]);
        d.CloseFill();
        d.fill = -1;
    }

    void Player::DrawLineStyle(Node *clip, const LineFormat *line)
    {
        Drawing &d = DrawingOf(extras_[clip]);
        d.open = false;
        if (!line)
        {
            d.line = -1;
            return;
        }
        movie::LineStyle style;
        style.width = uint16_t(ToTwips(line->thickness));
        style.color = ColorFrom(line->color, line->alpha);
        style.pixelHinting = line->pixelHinting;
        style.noHScale = line->scaleMode == "none" || line->scaleMode == "vertical";
        style.noVScale = line->scaleMode == "none" || line->scaleMode == "horizontal";
        style.startCap = style.endCap = line->caps == "none"     ? movie::CapStyle::None
                                        : line->caps == "square" ? movie::CapStyle::Square
                                                                 : movie::CapStyle::Round;
        style.join = line->joints == "bevel"   ? movie::JoinStyle::Bevel
                     : line->joints == "miter" ? movie::JoinStyle::Miter
                                               : movie::JoinStyle::Round;
        style.miterLimit = float(line->miterLimit);
        d.lines.push_back(style);
        d.line = int(d.lines.size()) - 1;
    }

    void Player::DrawMoveTo(Node *clip, double x, double y)
    {
        Drawing &d = DrawingOf(extras_[clip]);
        d.CloseFill();
        d.penX = d.startX = float(x);
        d.penY = d.startY = float(y);
    }

    void Player::DrawLineTo(Node *clip, double x, double y)
    {
        Drawing &d = DrawingOf(extras_[clip]);
        d.Path().edges.push_back({0.0f, 0.0f, float(x), float(y), false});
        d.penX = float(x);
        d.penY = float(y);
    }

    void Player::DrawCurveTo(Node *clip, double cx, double cy, double x, double y)
    {
        Drawing &d = DrawingOf(extras_[clip]);
        d.Path().edges.push_back({float(cx), float(cy), float(x), float(y), true});
        d.penX = float(x);
        d.penY = float(y);
    }
}
