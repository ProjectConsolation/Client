#include "gfx_display.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

#include "../gfx_host.h"

namespace gfx::movie
{

    MovieClip *DisplayObject::AsClip()
    {
        return kind == DisplayKind::MovieClip ? static_cast<MovieClip *>(this) : nullptr;
    }

    static Rect ImageRect(const MovieDef &def, const CharacterDef *c)
    {
        if (c && c->type == CharacterType::ExternalImage)
        {
            const auto *img = static_cast<const ExternalImageDef *>(c);
            return {0.0f, 0.0f, img->targetWidth * TwipsPerPixel, img->targetHeight * TwipsPerPixel};
        }
        if (c && c->type == CharacterType::SubImage)
        {
            const auto *sub = static_cast<const SubImageDef *>(c);
            return {0.0f, 0.0f, float(sub->x2 - sub->x1) * TwipsPerPixel, float(sub->y2 - sub->y1) * TwipsPerPixel};
        }
        (void)def;
        return Rect::Empty();
    }

    Rect DisplayObject::LocalBounds()
    {
        Rect r = Rect::Empty();
        if (graphics)
            r.Add(graphics->bounds);
        switch (kind)
        {
        case DisplayKind::Shape:
            if (def)
                r.Add(static_cast<const ShapeDef *>(def)->bounds);
            break;
        case DisplayKind::MorphShape:
        {
            const auto *m = static_cast<const MorphShapeDef *>(def);
            const float t = ratio / 65535.0f;
            r.Add({m->startBounds.xMin + (m->endBounds.xMin - m->startBounds.xMin) * t,
                   m->startBounds.yMin + (m->endBounds.yMin - m->startBounds.yMin) * t,
                   m->startBounds.xMax + (m->endBounds.xMax - m->startBounds.xMax) * t,
                   m->startBounds.yMax + (m->endBounds.yMax - m->startBounds.yMax) * t});
            break;
        }
        case DisplayKind::EditText:
            r.Add(static_cast<const EditTextDef *>(def)->bounds);
            break;
        case DisplayKind::Bitmap:
            if (def)
                r.Add(ImageRect(Source(), def));
            else
            {
                const auto *b = static_cast<const BitmapObject *>(this);
                r.Add({0.0f, 0.0f, b->pixelWidth * TwipsPerPixel, b->pixelHeight * TwipsPerPixel});
            }
            break;
        case DisplayKind::MovieClip:
            for (const auto &child : AsClip()->Children())
                r.Add(child->matrix.ApplyRect(child->LocalBounds()));
            break;
        }
        if (hasScrollRect)
            return {0.0f, 0.0f, scrollRect.Width(), scrollRect.Height()};
        return r;
    }

    // jb_mp_s: 0x10058060 (GFxSprite::GetBounds)
    Rect DisplayObject::BoundsIn(const Matrix &m)
    {
        MovieClip *const clip = AsClip();
        if (!clip || hasScrollRect)
        {
            const Rect local = LocalBounds();
            return local.IsEmpty() ? Rect::Empty() : m.ApplyRect(local);
        }
        Rect r = Rect::Empty();
        for (const auto &child : clip->Children())
            r.Add(child->BoundsIn(m * child->matrix));
        if (graphics)
            r.Add(m.ApplyRect(graphics->bounds));
        return r;
    }

    Matrix DisplayObject::GlobalMatrix() const
    {
        Matrix m = matrix;
        for (const DisplayObject *p = parent; p; p = p->parent)
        {
            if (p->hasScrollRect)
                m = Matrix::Translation(-p->scrollRect.xMin, -p->scrollRect.yMin) * m;
            m = p->matrix * m;
        }
        return m;
    }

    ColorTransform DisplayObject::GlobalColorTransform() const
    {
        ColorTransform c = cxform;
        for (const DisplayObject *p = parent; p; p = p->parent)
            c = p->cxform * c;
        return c;
    }

    DisplayObject *DisplayObject::Top()
    {
        DisplayObject *t = this;
        while (t->parent)
            t = t->parent;
        return t;
    }

    EditTextObject::EditTextObject(Movie *movie, const EditTextDef *def, const MovieDef *sourceDef)
        : DisplayObject(DisplayKind::EditText, movie, def)
    {
        source = sourceDef;
        textColor = def->hasTextColor ? def->textColor : Rgba{0, 0, 0, 255};
        readable = def->csm.present || def->useOutlines; // jb_mp_s: 0x100338E0
        if (const FontDef *font = Source().Get<FontDef>(def->fontId, CharacterType::Font); font && def->hasFont)
        {
            bold = font->bold;
            italic = font->italic;
        }
        SetTranslatedText(def->initialText, def->html);
    }

    // jb_mp_s: 0x10034840. What the translator gives back is HTML in the field's own format: nothing is left of the format
    // that the reference had.
    void EditTextObject::SetTranslatedText(const std::string &utf8, bool html)
    {
        if (html)
            SetHtmlText(utf8);
        else
        {
            text = utf8;
            htmlText.clear();
            paragraph = {};
            runs.clear();
        }
        std::string translated;
        if (movie && movie->translator && !text.empty() && movie->translator->Translate(text, translated))
            SetHtmlText(translated);
    }

    TextParams EditTextObject::LayoutParams() const
    {
        const EditTextDef &d = Def();
        TextParams p;
        p.bounds = d.bounds;
        if (d.hasFontClass)
            p.font = d.fontClass;
        else if (const FontDef *font = Source().Get<FontDef>(d.fontId, CharacterType::Font))
        {
            p.fontDef = font;
            p.font = font->name;
        }
        p.local = &Source();
        p.height = d.fontHeight;
        p.bold = bold;
        p.italic = italic;
        p.letterSpacing = letterSpacing;
        p.kerning = kerning;
        p.align = paragraph.align.value_or(d.align);
        p.leftMargin = paragraph.leftMargin.value_or(d.leftMargin);
        p.rightMargin = paragraph.rightMargin.value_or(d.rightMargin);
        p.indent = paragraph.indent.value_or(d.indent);
        p.leading = paragraph.leading.value_or(d.leading);
        p.hasLeading = d.hasLayout || paragraph.leading;
        p.editable = editable;
        p.wordWrap = d.wordWrap;
        p.runs = runs.empty() ? nullptr : &runs;
        p.images = images.empty() ? nullptr : &images;
        return p;
    }

    const TextLayout &EditTextObject::Layout()
    {
        TextParams p = LayoutParams();
        const std::string shown = ShownText();
        char key[256];
        snprintf(key, sizeof(key), "%s|%g|%g|%g|%g|%g|%d|%d|%d|%d|%d|%d|%d|%g|%g|%g|%g|%g|%d|%d|", p.font.c_str(), p.bounds.xMin,
                 p.bounds.yMin, p.bounds.xMax, p.bounds.yMax, p.height, p.bold, p.italic, int(p.align), p.hasLeading,
                 p.wordWrap, p.kerning, p.editable, p.letterSpacing, p.leftMargin, p.rightMargin, p.indent, p.leading,
                 shrinkToFit, int(verticalAlign));
        std::string fullKey = key;
        for (const TextRun &run : runs)
        {
            char runKey[128];
            snprintf(runKey, sizeof(runKey), "%u-%u:%d%02x%02x%02x%02x:%g:%d:%d:%d:%g:%d:", run.begin, run.end, run.hasColor,
                     run.color.r, run.color.g, run.color.b, run.color.a, run.height, run.bold, run.italic,
                     run.hasLetterSpacing, run.letterSpacing, run.kerning);
            fullKey += runKey;
            fullKey += run.face;
            fullKey += '|';
        }
        for (const TextImage &image : images)
        {
            char imageKey[96];
            snprintf(imageKey, sizeof(imageKey), "%p:%g:%g:%g:%g:", static_cast<const void *>(image.image), image.width,
                     image.height, image.baseX, image.baseY);
            fullKey += imageKey;
            fullKey.append(reinterpret_cast<const char *>(image.find.data()), image.find.size() * sizeof(char32_t));
            fullKey += '|';
        }
        fullKey += shown;
        if (fullKey == layoutKey_ || !movie->fonts)
            return layout_;
        layoutKey_ = std::move(fullKey);
        LayoutText(*movie->fonts, p, shown, layout_);
        // jb_mp_s: 0x100A4B50, its end
        const float viewHeight = p.bounds.Height() - 4 * TwipsPerPixel;
        VerticalAlign vertical = verticalAlign;
        if (shrinkToFit)
        {
            if (!Def().multiline && vertical == VerticalAlign::None)
                vertical = VerticalAlign::Center;
            const float viewWidth = p.bounds.Width() - 4 * TwipsPerPixel;
            float fit = std::min(layout_.width > viewWidth ? viewWidth / layout_.width : 1.0f,
                                 layout_.height > viewHeight ? viewHeight / layout_.height : 1.0f);
            if (fit != 1.0f)
            {
                constexpr float MinLineHeight = 6.0f * TwipsPerPixel;
                float lowest = layout_.lineBoxes.front().bottom - layout_.lineBoxes.front().top;
                for (const TextLine &line : layout_.lineBoxes)
                    lowest = std::min(lowest, line.bottom - line.top);
                if (lowest > 0.0f && lowest * fit < MinLineHeight)
                    fit = MinLineHeight / lowest;
                ScaleLayout(layout_, p.bounds, fit);
            }
        }
        if (vertical != VerticalAlign::None && !showAllLines)
        {
            // The middle is counted from 0 and not from the field's top.
            float dy = 0.0f;
            if (vertical == VerticalAlign::Bottom)
                dy = viewHeight - layout_.height;
            else if (vertical == VerticalAlign::Center)
                dy = (viewHeight - layout_.height) * 0.5f - (p.bounds.yMin + 2 * TwipsPerPixel);
            if (viewHeight <= layout_.height)
                dy = 0.0f;
            if (dy != 0.0f)
            {
                for (PlacedGlyph &g : layout_.glyphs)
                    g.y += dy;
                for (PlacedImage &image : layout_.images)
                {
                    image.box.yMin += dy;
                    image.box.yMax += dy;
                }
                for (TextLine &line : layout_.lineBoxes)
                {
                    line.top += dy;
                    line.bottom += dy;
                    line.baseline += dy;
                }
            }
        }
        return layout_;
    }

    std::string EditTextObject::ShownText() const
    {
        std::string shown = Def().password ? std::string(DecodeUtf8(text).size(), '*') : text;
        if (!composition.empty())
        {

            size_t at = 0;
            for (uint32_t unit = 0; at < shown.size() && unit < caret;)
            {
                const uint8_t c = uint8_t(shown[at]);
                at += c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
                unit += c >= 0xF0 ? 2 : 1;
            }
            shown.insert(std::min(at, shown.size()), composition);
        }
        return shown;
    }

    Rect EditTextObject::TextRect() const
    {
        constexpr float gutter = 2.0f * TwipsPerPixel;
        const Rect &b = Def().bounds;
        return {b.xMin + gutter, b.yMin + gutter, std::max(b.xMin + gutter, b.xMax - gutter),
                std::max(b.yMin + gutter, b.yMax - gutter)};
    }

    float EditTextObject::ScrollY() { return ScrollY(Layout()); }
    bool EditTextObject::LineShown(uint32_t line) { return LineShown(Layout(), line); }

    float EditTextObject::ScrollY(const TextLayout &layout) const
    {
        return scrollLine < layout.lineBoxes.size() ? layout.lineBoxes[scrollLine].top - layout.lineBoxes[0].top : 0.0f;
    }

    bool EditTextObject::LineShown(const TextLayout &layout, uint32_t line) const
    {
        if (line >= layout.lineBoxes.size() || line < scrollLine)
            return false;
        if (showAllLines || line == scrollLine)
            return true;

        return layout.lineBoxes[line].bottom - ScrollY(layout) <= TextRect().yMax + TwipsPerPixel;
    }

    uint32_t EditTextObject::BottomLine()
    {
        const TextLayout &layout = Layout();
        uint32_t bottom = scrollLine;
        while (LineShown(layout, bottom + 1))
            bottom++;
        return bottom;
    }

    uint32_t EditTextObject::MaxScrollLine()
    {
        const TextLayout &layout = Layout();
        if (layout.lineBoxes.empty() || showAllLines)
            return 0;

        const float top = layout.lineBoxes.back().bottom + layout.lineBoxes.back().leading - TextRect().Height();
        size_t line = layout.lineBoxes.size() - 1;
        while (line > 0 && layout.lineBoxes[line - 1].top >= top)
            line--;
        return uint32_t(line);
    }

    float EditTextObject::MaxScrollX()
    {
        if (Def().wordWrap)
            return 0.0f;
        const TextLayout &layout = Layout();
        const Rect view = TextRect();
        float right = view.xMin;
        for (const TextCell &cell : layout.cells)
            right = std::max(right, cell.x + cell.width);

        return std::max(0.0f, right - view.xMax + (editable ? 1200.0f : 0.0f));
    }

    Rect EditTextObject::CaretRect(uint32_t index)
    {
        const TextLayout &layout = Layout();
        if (layout.cells.empty() || layout.lineBoxes.empty())
        {
            const Rect view = TextRect();
            return {view.xMin, view.yMin, view.xMin + TwipsPerPixel, view.yMin + layout.lineHeight};
        }
        const TextCell &cell = layout.cells[std::min(size_t(index), layout.cells.size() - 1)];
        const TextLine &line = layout.lineBoxes[cell.line];
        const float x = cell.x - scrollX, y = ScrollY(layout);
        return {x, line.top - y, x + TwipsPerPixel, line.bottom - y};
    }

    void EditTextObject::ScrollToCaret(uint32_t index)
    {
        const TextLayout &layout = Layout();
        if (layout.cells.empty() || layout.lineBoxes.empty() || showAllLines || shrinkToFit)
            return;
        const Rect view = TextRect();
        const Rect caretBox = CaretRect(index);
        if (caretBox.xMin >= view.xMin && caretBox.xMax <= view.xMax && caretBox.yMin >= view.yMin &&
            caretBox.yMax <= view.yMax)
            return;

        const float step = Def().align == TextAlign::Left ? 1200.0f : 0.0f;
        const size_t at = std::min(size_t(index), layout.cells.size() - 1);
        float x = scrollX;
        if (caretBox.xMax > view.xMax)
        {
            x += caretBox.xMin - view.xMax + step;
            if (at)
                x = std::min(x, layout.cells[at - 1].x - view.xMin);
        }
        else if (caretBox.xMin < view.xMin)
            x -= step + (view.xMin - caretBox.xMin);
        SetScrollX(x);
        const uint32_t line = layout.cells[at].line;
        if (line < scrollLine)
            SetScrollLine(line);
        else if (line > BottomLine())
        {

            const float top = layout.lineBoxes[line].bottom + layout.lineBoxes[line].leading - view.Height();
            uint32_t first = line;
            while (first > 0 && layout.lineBoxes[first - 1].top >= top)
                first--;
            SetScrollLine(first);
        }
    }

    uint32_t EditTextObject::CaretOnLine(uint32_t line, float x)
    {
        const TextLayout &layout = Layout();
        if (line >= layout.lineBoxes.size())
            return 0;
        x += scrollX;
        uint32_t index = layout.lineBoxes[line].begin;
        for (; index + 1 < layout.cells.size() && layout.cells[index].line == line; index++)
        {
            const TextCell &cell = layout.cells[index];
            if (x < cell.x + cell.width * 0.5f)
                return index;
            const bool lastOfLine = layout.cells[index + 1].line != line;
            if (lastOfLine && cell.width == 0.0f)
                return index;
        }

        return index;
    }

    uint32_t EditTextObject::CaretAt(float x, float y)
    {
        const TextLayout &layout = Layout();
        if (layout.lineBoxes.empty())
            return 0;
        const float at = y + ScrollY(layout);
        size_t line = 0;
        while (line + 1 < layout.lineBoxes.size() && at >= layout.lineBoxes[line].bottom)
            line++;
        return CaretOnLine(uint32_t(line), x);
    }

    static void AppendUtf8(std::string &out, uint32_t cp)
    {
        if (cp < 0x80)
            out += char(cp);
        else if (cp < 0x800)
        {
            out += char(0xC0 | (cp >> 6));
            out += char(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            out += char(0xE0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
        else
        {
            out += char(0xF0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 0x3F));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
    }

    static bool HtmlAttribute(const std::string &tag, const char *name, std::string &out)
    {
        std::string lower = tag;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](char ch) { return char(tolower(ch)); });
        const std::string key = std::string(name) + "=";
        size_t at = 0;
        while ((at = lower.find(key, at)) != std::string::npos)
        {
            if (at > 0 && lower[at - 1] != ' ')
            {
                at += key.size();
                continue;
            }
            size_t v = at + key.size();
            if (v >= tag.size())
                return false;
            const char quote = tag[v];
            if (quote == '"' || quote == '\'')
            {
                const size_t end = tag.find(quote, v + 1);
                out = tag.substr(v + 1, end == std::string::npos ? std::string::npos : end - v - 1);
            }
            else
            {
                const size_t end = tag.find(' ', v);
                out = tag.substr(v, end == std::string::npos ? std::string::npos : end - v);
            }
            return true;
        }
        return false;
    }

    static uint32_t Utf16Length(const std::string &utf8)
    {
        uint32_t n = 0;
        for (unsigned char ch : utf8)
        {
            if ((ch & 0xC0) != 0x80)
                n += ch >= 0xF0 ? 2 : 1;
        }
        return n;
    }

    void EditTextObject::SetHtmlText(const std::string &html)
    {
        htmlText = html;
        text.clear();
        paragraph = {};
        runs.clear();

        std::vector<TextRun> fontStyles;
        int boldDepth = 0;
        uint32_t runStart = 0;
        auto closeRun = [&] {
            const uint32_t now = Utf16Length(text);
            if (now > runStart)
            {
                TextRun run = fontStyles.empty() ? TextRun{} : fontStyles.back();
                if (boldDepth > 0)
                    run.bold = 1;
                if (run.hasColor || run.height > 0.0f || run.bold >= 0 || !run.face.empty() || run.hasLetterSpacing ||
                    run.kerning >= 0)
                {
                    run.begin = runStart;
                    run.end = now;
                    runs.push_back(run);
                }
            }
            runStart = now;
        };
        bool firstParagraph = true;
        const bool multiline = Def().multiline; // else tags start no line
        size_t i = 0;
        while (i < html.size())
        {
            const char c = html[i];
            if (c == '<')
            {
                const size_t end = html.find('>', i);
                if (end == std::string::npos)
                    break;
                std::string tag = html.substr(i + 1, end - i - 1);
                std::string lower = tag;
                std::transform(lower.begin(), lower.end(), lower.begin(), [](char ch) { return char(tolower(ch)); });
                if (lower == "br" || lower == "br/" || lower == "br /")
                {
                    if (multiline)
                        text += '\n';
                }
                else if (lower.rfind("p", 0) == 0 && (lower.size() == 1 || lower[1] == ' '))
                {
                    std::string align;
                    if (!paragraph.align && HtmlAttribute(tag, "align", align))
                    {
                        std::transform(align.begin(), align.end(), align.begin(), [](char ch) { return char(tolower(ch)); });
                        paragraph.align = align == "right"     ? TextAlign::Right
                                          : align == "center"  ? TextAlign::Center
                                          : align == "justify" ? TextAlign::Justify
                                                               : TextAlign::Left;
                    }
                    if (!firstParagraph && multiline)
                        text += '\n';
                    firstParagraph = false;
                }
                else if (lower.rfind("font", 0) == 0 && (lower.size() == 4 || lower[4] == ' '))
                {
                    std::string value;
                    closeRun();
                    TextRun style = fontStyles.empty() ? TextRun{} : fontStyles.back();
                    if (HtmlAttribute(tag, "color", value) && value.size() >= 7 && value[0] == '#')
                    {
                        const unsigned long rgb = strtoul(value.substr(1, 6).c_str(), nullptr, 16);
                        style.hasColor = true;
                        style.color = {uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb), textColor.a};
                    }

                    if (HtmlAttribute(tag, "size", value) && !value.empty() && value[0] != '+' && value[0] != '-')
                    {
                        style.height = float(atof(value.c_str())) * TwipsPerPixel;
                    }
                    if (HtmlAttribute(tag, "face", value))
                        style.face = value;
                    if (HtmlAttribute(tag, "letterspacing", value))
                    {
                        style.hasLetterSpacing = true;
                        style.letterSpacing = float(atof(value.c_str()));
                    }
                    if (HtmlAttribute(tag, "kerning", value))
                        style.kerning = atoi(value.c_str()) != 0;
                    fontStyles.push_back(style);
                }
                else if (lower == "/font")
                {
                    closeRun();
                    if (!fontStyles.empty())
                        fontStyles.pop_back();
                }
                else if (lower == "b")
                {
                    closeRun();
                    boldDepth++;
                }
                else if (lower == "/b")
                {
                    closeRun();
                    if (boldDepth > 0)
                        boldDepth--;
                }
                i = end + 1;
            }
            else if (c == '&')
            {
                const size_t end = html.find(';', i);
                if (end == std::string::npos || end - i > 10)
                {
                    text += c;
                    i++;
                    continue;
                }
                const std::string entity = html.substr(i + 1, end - i - 1);
                if (entity == "lt")
                    text += '<';
                else if (entity == "gt")
                    text += '>';
                else if (entity == "amp")
                    text += '&';
                else if (entity == "quot")
                    text += '"';
                else if (entity == "apos")
                    text += '\'';
                else if (entity == "nbsp")
                    AppendUtf8(text, 0xA0);
                else if (!entity.empty() && entity[0] == '#')
                    AppendUtf8(text, entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X')
                                         ? uint32_t(strtoul(entity.c_str() + 2, nullptr, 16))
                                         : uint32_t(strtoul(entity.c_str() + 1, nullptr, 10)));
                else
                    text += html.substr(i, end - i + 1);
                i = end + 1;
            }
            else
            {
                text += c;
                i++;
            }
        }
        closeRun();
    }

    std::string MovieClip::CurrentLabel() const
    {
        const FrameLabel *best = nullptr;
        for (const FrameLabel &l : timeline_->labels)
            if (l.frame <= currentFrame_ && (!best || l.frame >= best->frame))
                best = &l;
        return best ? best->name : std::string();
    }

    bool MovieClip::GotoLabel(const std::string &label, bool play)
    {
        const int frame = timeline_->FindLabel(label);
        if (!frame)
        {
            movie->WarnOnce("label:" + label, "goto: no frame label \"%s\" in %s %u", label.c_str(),
                            def ? "sprite" : "root", def ? def->id : 0);
            return false;
        }
        Goto(frame, play);
        return true;
    }

    DisplayObject *MovieClip::ChildAtDepth(int d) const
    {
        for (const auto &c : children_)
            if (c->depth == d)
                return c.get();
        return nullptr;
    }

    DisplayObject *MovieClip::ChildByName(const std::string &n) const
    {
        for (const auto &c : children_)
            if (c->name == n)
                return c.get();
        return nullptr;
    }

    void MovieClip::AddChild(std::shared_ptr<DisplayObject> child, int d)
    {
        if (ChildAtDepth(d))
            Host_Error("gfx: AddChild: depth %d is taken", d);
        if (child->parent)
            child->parent->RemoveChild(child.get());
        child->depth = d;
        child->parent = this;

        const bool byDepth = movie->runsAvm1;
        auto at = std::find_if(children_.begin(), children_.end(), [d, byDepth](const std::shared_ptr<DisplayObject> &c) {
            return (byDepth || c->placedByTimeline) && c->depth > d;
        });
        DisplayObject *raw = child.get();
        children_.insert(at, std::move(child));
        if (movie->Hooks())
            movie->Hooks()->OnChildAdded(this, raw);
    }

    void MovieClip::InsertChildAt(std::shared_ptr<DisplayObject> child, size_t index, int d)
    {
        if (ChildAtDepth(d))
            Host_Error("gfx: InsertChildAt: depth %d is taken", d);
        if (child->parent)
            child->parent->RemoveChild(child.get());
        child->depth = d;
        child->parent = this;
        DisplayObject *raw = child.get();
        children_.insert(children_.begin() + std::min(index, children_.size()), std::move(child));
        if (movie->Hooks())
            movie->Hooks()->OnChildAdded(this, raw);
    }

    void MovieClip::MoveChild(DisplayObject *child, size_t index)
    {
        auto it = std::find_if(children_.begin(), children_.end(),
                               [child](const std::shared_ptr<DisplayObject> &c) { return c.get() == child; });
        if (it == children_.end())
            return;
        std::shared_ptr<DisplayObject> keep = *it;
        children_.erase(it);
        children_.insert(children_.begin() + std::min(index, children_.size()), std::move(keep));
    }

    void MovieClip::RemoveChild(DisplayObject *child, bool byTimeline)
    {
        auto it = std::find_if(children_.begin(), children_.end(),
                               [child](const std::shared_ptr<DisplayObject> &c) { return c.get() == child; });
        if (it == children_.end())
            return;

        std::shared_ptr<DisplayObject> keep = *it;
        if (movie->Hooks())
            movie->Hooks()->OnChildRemoved(this, child, byTimeline);

        auto again = std::find(children_.begin(), children_.end(), keep);
        if (again == children_.end())
            return;
        children_.erase(again);
        keep->parent = nullptr;
    }

    void MovieClip::Construct()
    {
        advancedThisTick_ = true;
        currentFrame_ = 0;
        ExecuteFrame(1);
        currentFrame_ = 1;
        movie->QueueFrameScript(this, 1);
    }

    void MovieClip::AdvanceTimeline()
    {
        if (!playing_ || timeline_->frameCount <= 1)
            return;
        const int next = currentFrame_ >= timeline_->frameCount ? 1 : currentFrame_ + 1;
        if (next == currentFrame_ + 1)
            ExecuteFrame(next);
        else
            RebuildFrame(next);
        currentFrame_ = next;
        movie->QueueFrameScript(this, next);
    }

    void MovieClip::Goto(int frame, bool play)
    {
        frame = std::clamp(frame, 1, std::max(1, timeline_->frameCount));
        playing_ = play;
        if (frame == currentFrame_)
            return;
        if (frame == currentFrame_ + 1)
            ExecuteFrame(frame);
        else
            RebuildFrame(frame);
        currentFrame_ = frame;
        movie->QueueFrameScript(this, frame);
    }

    void MovieClip::ApplyProperties(DisplayObject &obj, const PlaceObject &po, bool all)
    {
        if (!obj.scriptOwnsTransform)
        {
            if (po.hasMatrix)
                obj.matrix = po.matrix;
            else if (all)
                obj.matrix = Matrix::Identity();
            if (po.hasCxform)
                obj.cxform = po.cxform;
            else if (all)
                obj.cxform = ColorTransform::Identity();
        }
        if (po.hasRatio)
            obj.ratio = po.ratio;
        else if (all)
            obj.ratio = 0;
        if (po.hasName)
            obj.name = po.name;
        if (po.hasClipDepth)
            obj.clipDepth = po.clipDepth;
        else if (all)
            obj.clipDepth = 0;
        if (po.hasBlendMode)
            obj.blendMode = po.blendMode;
        else if (all)
            obj.blendMode = BlendMode::Normal;
        if (po.hasFilters)
            obj.filters = po.filters;
        else if (all)
            obj.filters.clear();
        if (po.hasCacheAsBitmap)
            obj.cacheAsBitmap = po.cacheAsBitmap;
        if (po.hasVisible)
            obj.visible = po.visible;
    }

    std::shared_ptr<DisplayObject> MovieClip::CreateFromPlace(const PlaceObject &po, uint16_t characterId, int frame)
    {
        const MovieDef::CharacterRef ref = Source().Resolve(characterId);
        const CharacterDef *c = ref.def;
        if (!c)
        {
            movie->WarnOnce("missingchar:" + std::to_string(characterId),
                            "PlaceObject of character %u, which the movie does not define", characterId);
            return nullptr;
        }
        std::shared_ptr<DisplayObject> obj = movie->NewObject(c, ref.movie == &movie->Def() ? nullptr : ref.movie);
        if (!obj)
            return nullptr;
        ApplyProperties(*obj, po, true);
        obj->placedByTimeline = true;
        obj->placed = c;
        obj->placeFrame = frame;
        obj->depth = po.depth;
        obj->className = po.hasClassName ? po.className : c->className;
        if (movie->runsAvm1 && movie->Hooks())
            movie->Hooks()->OnObjectCreating(obj.get());
        if (MovieClip *clip = obj->AsClip())
            clip->Construct();
        if (movie->Hooks())
            movie->Hooks()->OnObjectCreated(obj.get());
        return obj;
    }

    std::shared_ptr<DisplayObject> MovieClip::CreateFromClassPlace(const PlaceObject &po, int frame)
    {
        std::shared_ptr<MovieClip> clip = movie->NewCodeClassClip(po.className);
        ApplyProperties(*clip, po, true);
        clip->placedByTimeline = true;
        clip->placeFrame = frame;
        clip->depth = po.depth;
        clip->Construct();
        if (movie->Hooks())
            movie->Hooks()->OnObjectCreated(clip.get());
        return clip;
    }

    void MovieClip::ApplyPlace(const PlaceObject &po, int frame)
    {
        DisplayObject *existing = ChildAtDepth(po.depth);
        if (!po.hasCharacter && po.hasClassName && !existing)
        {
            if (auto obj = CreateFromClassPlace(po, frame))
                AddChild(std::move(obj), po.depth);
            return;
        }
        if (!po.move)
        {
            if (!po.hasCharacter)
                return;
            if (existing)
            {

                movie->WarnOnce("taken:" + std::to_string(def ? def->id : 0) + ":" + std::to_string(po.depth),
                                "sprite %u frame %d: PlaceObject on taken depth %u ignored", def ? def->id : 0, frame,
                                po.depth);
                return;
            }
            if (auto obj = CreateFromPlace(po, po.characterId, frame))
                AddChild(std::move(obj), po.depth);
            return;
        }
        if (!existing)
        {
            if (po.hasCharacter)
                if (auto obj = CreateFromPlace(po, po.characterId, frame))
                    AddChild(std::move(obj), po.depth);
            return;
        }
        if (!existing->placedByTimeline)
            return;
        if (po.hasCharacter && (!existing->placed || existing->placed != Source().GetCharacter(po.characterId)))
        {
            const CharacterDef *c = Source().GetCharacter(po.characterId);
            const bool bothShapes = c && existing->def &&
                                    (existing->kind == DisplayKind::Shape || existing->kind == DisplayKind::MorphShape) &&
                                    (c->type == CharacterType::Shape || c->type == CharacterType::MorphShape) &&
                                    (c->type == existing->def->type);
            if (bothShapes)
                existing->def = existing->placed = c;
            else
            {

                PlaceObject merged = po;
                merged.move = false;
                if (!merged.hasMatrix)
                    merged.hasMatrix = true, merged.matrix = existing->matrix;
                if (!merged.hasCxform)
                    merged.hasCxform = true, merged.cxform = existing->cxform;
                if (!merged.hasName && !existing->name.empty())
                    merged.hasName = true, merged.name = existing->name;
                if (!merged.hasClipDepth && existing->clipDepth)
                    merged.hasClipDepth = true, merged.clipDepth = uint16_t(existing->clipDepth);
                const int oldPlaceFrame = existing->placeFrame;
                RemoveChild(existing, true);
                if (auto obj = CreateFromPlace(merged, po.characterId, oldPlaceFrame))
                    AddChild(std::move(obj), po.depth);
                return;
            }
        }
        ApplyProperties(*existing, po, false);
    }

    void MovieClip::ExecuteFrame(int frame)
    {
        if (movie->runsAvm1 && movie->Hooks())
            movie->Hooks()->OnFrameTags(this, frame);
        if (frame < 1 || frame > int(timeline_->frames.size()))
            return;
        for (const FrameCommand &cmd : timeline_->frames[frame - 1].commands)
        {
            if (cmd.kind == FrameCommand::Kind::Remove)
            {
                DisplayObject *obj = ChildAtDepth(cmd.place.depth);
                if (obj && obj->placedByTimeline)
                    RemoveChild(obj, true);
            }
            else
                ApplyPlace(cmd.place, frame);
        }
    }

    static void MergePlace(PlaceObject &acc, const PlaceObject &po)
    {
        if (po.hasMatrix)
            acc.hasMatrix = true, acc.matrix = po.matrix;
        if (po.hasCxform)
            acc.hasCxform = true, acc.cxform = po.cxform;
        if (po.hasRatio)
            acc.hasRatio = true, acc.ratio = po.ratio;
        if (po.hasName)
            acc.hasName = true, acc.name = po.name;
        if (po.hasClipDepth)
            acc.hasClipDepth = true, acc.clipDepth = po.clipDepth;
        if (po.hasBlendMode)
            acc.hasBlendMode = true, acc.blendMode = po.blendMode;
        if (po.hasFilters)
            acc.hasFilters = true, acc.filters = po.filters;
        if (po.hasCacheAsBitmap)
            acc.hasCacheAsBitmap = true, acc.cacheAsBitmap = po.cacheAsBitmap;
        if (po.hasVisible)
            acc.hasVisible = true, acc.visible = po.visible;
        if (po.hasClassName)
            acc.hasClassName = true, acc.className = po.className;
    }

    void MovieClip::RebuildFrame(int target)
    {
        if (movie->runsAvm1 && movie->Hooks())
            movie->Hooks()->OnFrameTags(this, target);

        struct State
        {
            uint16_t characterId;
            int placeFrame;
            PlaceObject props;
        };
        std::map<int, State> states;
        for (int f = 1; f <= target && f <= int(timeline_->frames.size()); f++)
        {
            for (const FrameCommand &cmd : timeline_->frames[f - 1].commands)
            {
                const PlaceObject &po = cmd.place;
                if (cmd.kind == FrameCommand::Kind::Remove)
                {
                    states.erase(po.depth);
                    continue;
                }
                auto it = states.find(po.depth);
                if (!po.move)
                {
                    if (po.hasCharacter && it == states.end())
                        states[po.depth] = {po.characterId, f, po};
                }
                else if (it == states.end())
                {
                    if (po.hasCharacter)
                        states[po.depth] = {po.characterId, f, po};
                }
                else
                {
                    MergePlace(it->second.props, po);
                    if (po.hasCharacter)
                        it->second.characterId = po.characterId;
                }
            }
        }

        std::vector<std::shared_ptr<DisplayObject>> current = children_;
        for (const auto &child : current)
        {
            if (!child->placedByTimeline)
                continue;
            auto it = states.find(child->depth);
            const bool same = it != states.end() && it->second.placeFrame == child->placeFrame;
            if (same && child->placed && child->placed == Source().GetCharacter(it->second.characterId))
                ApplyProperties(*child, it->second.props, true);
            else if (same && child->def && child->def->type == CharacterType::Shape &&
                     Source().Get<ShapeDef>(it->second.characterId, CharacterType::Shape))
            {
                child->def = child->placed = Source().GetCharacter(it->second.characterId);
                ApplyProperties(*child, it->second.props, true);
            }
            else
                RemoveChild(child.get(), true);
        }
        for (auto &[stateDepth, state] : states)
        {
            DisplayObject *existing = ChildAtDepth(stateDepth);
            if (existing)
            {
                if (!existing->placedByTimeline)
                    movie->WarnOnce("scriptdepth:" + std::to_string(stateDepth),
                                    "goto: depth %d holds a script object, timeline object not placed", stateDepth);
                continue;
            }
            PlaceObject po = state.props;
            po.depth = uint16_t(stateDepth);
            if (auto obj = CreateFromPlace(po, state.characterId, state.placeFrame))
                AddChild(std::move(obj), stateDepth);
        }
    }

    Movie::Movie(const MovieDef &def, MovieHooks *hooks, bool constructRoot)
        : def_(def), hooks_(hooks ? hooks : &defaultHooks_)
    {
        root_ = std::make_shared<MovieClip>(this, nullptr, &def_.rootTimeline);
        root_->className = def_.documentClass;
        if (constructRoot)
            ConstructRoot();
    }

    void Movie::ConstructRoot()
    {
        root_->Construct();
        hooks_->OnObjectCreated(root_.get());
    }

    Movie::~Movie() = default;

    const MovieDef &DisplayObject::Source() const { return source ? *source : movie->Def(); }

    std::shared_ptr<DisplayObject> Movie::NewObject(const CharacterDef *c, const MovieDef *source)
    {
        std::shared_ptr<DisplayObject> obj;
        switch (c->type)
        {
        case CharacterType::Shape:
        case CharacterType::MorphShape:
            obj = std::make_shared<ShapeObject>(this, c);
            break;
        case CharacterType::Sprite:
            obj = std::make_shared<MovieClip>(this, c, &static_cast<const SpriteDef *>(c)->timeline);
            break;
        case CharacterType::EditText:
            obj = std::make_shared<EditTextObject>(this, static_cast<const EditTextDef *>(c), source);
            break;
        case CharacterType::ExternalImage:
        case CharacterType::SubImage:
            obj = std::make_shared<BitmapObject>(this, c);
            break;
        case CharacterType::Font:
            break;
        }
        if (obj)
        {
            obj->source = source;
            return obj;
        }
        WarnOnce("nodisplay:" + std::to_string(c->id), "character %u (tag %s) cannot be displayed", c->id,
                 TagName(c->tagCode));
        return nullptr;
    }

    std::shared_ptr<MovieClip> Movie::NewCodeClassClip(const std::string &className)
    {
        auto clip = std::make_shared<MovieClip>(this, nullptr, &emptyTimeline_);
        clip->className = className;
        return clip;
    }

    std::shared_ptr<MovieClip> Movie::NewMovieRoot(const MovieDef &source)
    {
        auto clip = std::make_shared<MovieClip>(this, nullptr, &source.rootTimeline);
        clip->source = &source;
        clip->className = source.documentClass;
        return clip;
    }

    std::shared_ptr<DisplayObject> Movie::CreateCharacter(uint16_t id)
    {
        const CharacterDef *c = def_.GetCharacter(id);
        if (!c)
        {
            WarnOnce("create:" + std::to_string(id), "CreateCharacter: no character %u", id);
            return nullptr;
        }
        std::shared_ptr<DisplayObject> obj = NewObject(c);
        if (!obj)
            return nullptr;
        obj->className = c->className;
        if (MovieClip *clip = obj->AsClip())
            clip->Construct();
        hooks_->OnObjectCreated(obj.get());
        return obj;
    }

    void Movie::QueueFrameScript(MovieClip *clip, int frame)
    {
        if (runsAvm1)
            return;
        frameScripts_.emplace_back(clip->weak_from_this(), frame);
    }

    void Movie::ClearTickFlags(MovieClip *clip)
    {
        clip->advancedThisTick_ = false;
        for (const auto &child : clip->children_)
            if (MovieClip *c = child->AsClip())
                ClearTickFlags(c);
    }

    void Movie::AdvanceTree(MovieClip *clip)
    {
        if (clip->advancedThisTick_)
            return;
        if (noInvisibleAdvance && !clip->visible)
            return;
        clip->advancedThisTick_ = true;
        clip->AdvanceTimeline();

        std::vector<std::shared_ptr<DisplayObject>> children = clip->children_;
        for (const auto &child : children)
            if (child->parent == clip)
                if (MovieClip *c = child->AsClip())
                    AdvanceTree(c);
    }

    void Movie::AdvanceClip(MovieClip *clip)
    {
        hooks_->OnClipAdvance(clip);
        clip->AdvanceTimeline();

        // From the top down. A clip that was placed since its parent last moved on waits for the next frame.
        const std::vector<std::shared_ptr<DisplayObject>> children = clip->children_;
        for (auto it = children.rbegin(); it != children.rend(); ++it)
        {
            MovieClip *child = (*it)->AsClip();
            if (!child || child->parent != clip)
                continue;
            if (child->advancedThisTick_)
                child->advancedThisTick_ = false;
            else
                AdvanceClip(child);
        }
    }

    void Movie::AdvanceClips()
    {
        root_->advancedThisTick_ = false;
        AdvanceClip(root_.get());
    }

    void Movie::RunFrameScripts()
    {

        for (int round = 0; round < 16 && !frameScripts_.empty(); round++)
        {
            auto queue = std::move(frameScripts_);
            frameScripts_.clear();
            for (auto &[weak, frame] : queue)
                if (auto obj = weak.lock())
                    hooks_->OnFrameScript(static_cast<MovieClip *>(obj.get()), frame);
        }
        if (!frameScripts_.empty())
        {
            WarnOnce("framescriptloop", "frame scripts kept queueing gotos; %zu dropped", frameScripts_.size());
            frameScripts_.clear();
        }
    }

    void Movie::Advance()
    {
        hooks_->OnEnterFrame(this);

        MovieClip *top = root_.get();
        while (top->parent)
            top = top->parent;
        ClearTickFlags(top);
        AdvanceTree(top);
        hooks_->OnFrameConstructed(this);
        RunFrameScripts();
        hooks_->OnExitFrame(this);
    }

    const ShapeMesh &Movie::GetShapeMesh(const ShapeDef &shape)
    {
        auto it = shapeMeshes_.find(&shape);
        if (it != shapeMeshes_.end())
            return it->second;
        ShapeMesh &mesh = shapeMeshes_[&shape];
        TessellateShape(shape, DefaultTolerance, mesh);
        if (mesh.failedBatches || mesh.missingStyles)
            WarnOnce("tess:" + std::to_string(shape.id), "shape %u: %d batches failed, %d missing styles", shape.id,
                     mesh.failedBatches, mesh.missingStyles);
        return mesh;
    }

    const ShapeMesh &Movie::GetMorphMesh(const MorphShapeDef &morph, uint16_t ratio)
    {
        const auto key = std::make_pair(&morph, ratio);
        auto it = morphMeshes_.find(key);
        if (it != morphMeshes_.end())
            return it->second;

        ShapeMesh &mesh = morphMeshes_[key];
        TessellateMorphShape(morph, ratio / 65535.0f, DefaultTolerance, mesh);
        return mesh;
    }

    void Movie::WarnOnce(const std::string &key, const char *fmt, ...)
    {
        if (warned_.count(key))
            return;
        warned_[key] = true;
        char buffer[1024];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buffer, sizeof(buffer), fmt, ap);
        va_end(ap);
        Host_Warning("gfx: %s: %s", def_.Name().c_str(), buffer);
    }
}
