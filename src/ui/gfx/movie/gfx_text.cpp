#include "gfx_text.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

#include "gfx_movie_def.h"
#include "gfx_tessellate.h"

namespace gfx::movie
{

    constexpr float GlyphTolerance = 64.0f;
    constexpr float Gutter = 2.0f * TwipsPerPixel;
    constexpr float EmUnit = 20.0f; // a font's numbers are twentieths of 1/1024 em

    static bool IsSpace(uint32_t cp)
    {
        return cp != 0xA0 && cp <= 0xFFFF && std::iswspace(std::wint_t(cp));
    }

    std::u32string DecodeUtf8(const std::string &s)
    {
        std::u32string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size();)
        {
            const uint8_t c = uint8_t(s[i]);
            uint32_t cp = c;
            int n = 0;
            if (c >= 0xF0)
                cp = c & 0x07, n = 3;
            else if (c >= 0xE0)
                cp = c & 0x0F, n = 2;
            else if (c >= 0xC0)
                cp = c & 0x1F, n = 1;
            i++;
            for (int k = 0; k < n && i < s.size(); k++, i++)
                cp = (cp << 6) | (uint8_t(s[i]) & 0x3F);
            out.push_back(cp);
        }
        return out;
    }

    uint32_t Utf16Length(const std::string &s)
    {
        uint32_t units = 0;
        for (const char c : s)
            units += uint8_t(c) >= 0xF0 ? 2 : (uint8_t(c) & 0xC0) != 0x80 ? 1 : 0;
        return units;
    }

    void FontLibrary::AddFontsFrom(std::shared_ptr<const MovieDef> def)
    {
        if (!def)
            return;
        for (const auto &[id, character] : def->Characters())
            if (character->type == CharacterType::Font)
                fonts_.push_back(static_cast<const FontDef *>(character.get()));
        movies_.push_back(std::move(def));
    }

    void FontLibrary::MapFont(const std::string &name, const std::string &target, MapStyle style)
    {
        map_[name] = {target, style};
    }

    void FontLibrary::Clear()
    {
        fonts_.clear();
        map_.clear();
        codes_.clear();
        meshes_.clear();
        movies_.clear();
    }

    const FontDef *FontLibrary::Find(const std::string &name, bool bold, bool italic, const MovieDef *local) const
    {
        std::string target = name;
        if (const auto it = map_.find(name); it != map_.end())
        {
            target = it->second.target;
            if (it->second.style == MapStyle::Bold)
                bold = true;
            else if (it->second.style == MapStyle::Normal)
                bold = italic = false;
        }
        const FontDef *best = nullptr;
        int bestScore = -1;
        auto consider = [&](const FontDef *font) {
            if (font->name != target || font->glyphs.empty())
                return;
            const int score = (font->bold == bold ? 2 : 0) + (font->italic == italic ? 1 : 0);
            if (score > bestScore)
            {
                best = font;
                bestScore = score;
            }
        };
        for (const FontDef *font : fonts_)
            consider(font);

        if (!best && target.size() > 5 && target.compare(target.size() - 5, 5, " Bold") == 0)
        {
            target.resize(target.size() - 5);
            bold = true;
            for (const FontDef *font : fonts_)
                consider(font);
        }
        if (!best && local)
            for (const auto &[id, character] : local->Characters())
                if (character->type == CharacterType::Font)
                    consider(static_cast<const FontDef *>(character.get()));
        return best;
    }

    int FontLibrary::GlyphIndex(const FontDef *font, uint32_t code) const
    {
        if (!font)
            return -1;
        auto it = codes_.find(font);
        if (it == codes_.end())
        {
            std::unordered_map<uint32_t, int> &codes = codes_[font];
            codes.reserve(font->glyphs.size());
            for (int i = 0; i < int(font->glyphs.size()); i++)
                codes.emplace(font->glyphs[size_t(i)].code, i);
            it = codes_.find(font);
        }
        const auto glyph = it->second.find(code);
        return glyph != it->second.end() ? glyph->second : -1;
    }

    const std::vector<MeshVertex> &FontLibrary::GlyphMesh(const FontDef *font, int index)
    {
        std::unordered_map<int, std::vector<MeshVertex>> &perFont = meshes_[font];
        auto it = perFont.find(index);
        if (it == perFont.end())
        {
            std::vector<MeshVertex> mesh;
            if (index >= 0 && size_t(index) < font->glyphs.size())
                TessellateGlyph(font->glyphs[size_t(index)], GlyphTolerance, mesh);
            it = perFont.emplace(index, std::move(mesh)).first;
        }
        return it->second;
    }

    float FontLibrary::Kerning(const FontDef *font, uint32_t left, uint32_t right) const
    {
        if (font)
            for (const FontDef::Kerning &k : font->kerning)
                if (k.code1 == left && k.code2 == right)
                    return k.adjustment;
        return 0.0f;
    }

    static int Pixels(float twips) { return int(twips / TwipsPerPixel) * int(TwipsPerPixel); }

    // Whole twips everywhere, cut and not rounded, as in the DLL: a line of text is as long as its cut advances.
    class TextFormatter
    {
    public:
        TextFormatter(FontLibrary &fonts, const TextParams &params, TextLayout &out) : fonts_(fonts), params_(params), out_(out)
        {
            base_ = MakeStyle(params.font, params.bold, params.italic, params.height);
            base_.spacing = int(params.letterSpacing * TwipsPerPixel);
            base_.kerning = params.kerning;
            if (params.runs)
                for (const TextRun &run : *params.runs)
                {
                    Style style = run.height > 0.0f || !run.face.empty() || run.bold >= 0 || run.italic >= 0
                                      ? MakeStyle(run.face.empty() ? params.font : run.face,
                                                  run.bold >= 0 ? run.bold != 0 : params.bold,
                                                  run.italic >= 0 ? run.italic != 0 : params.italic,
                                                  run.height > 0.0f ? run.height : params.height)
                                      : base_;
                    style.spacing = run.hasLetterSpacing ? int(run.letterSpacing * TwipsPerPixel) : base_.spacing;
                    style.kerning = run.kerning >= 0 ? run.kerning != 0 : params.kerning;
                    style.hasColor = run.hasColor;
                    style.color = run.color;
                    runStyles_.push_back(style);
                }
            left_ = float(Pixels(params.leftMargin));
            right_ = float(Pixels(params.rightMargin));
            viewWidth_ = params.bounds.xMax - params.bounds.xMin - 2 * Gutter;
        }

        void Run(const std::string &utf8)
        {
            text_ = DecodeUtf8(utf8);
            at_.resize(text_.size() + 1);
            for (size_t i = 0; i < text_.size(); i++)
                at_[i + 1] = at_[i] + (text_[i] > 0xFFFF ? 2 : 1);
            out_ = TextLayout();
            out_.lineHeight = base_.ascent + base_.descent;
            out_.cells.assign(size_t(at_.back()) + 1, TextCell{0.0f, 0.0f, UINT32_MAX});

            for (size_t begin = 0;;)
            {
                size_t end = begin;
                while (end < text_.size() && text_[end] != '\r' && text_[end] != '\n')
                    end++;
                FormatParagraph(begin, end);
                if (end == text_.size())
                    break;
                begin = end + 1;
            }
            out_.lines = int(out_.lineBoxes.size());
            for (size_t i = 1; i < out_.cells.size(); i++)
                if (out_.cells[i].line == UINT32_MAX)
                    out_.cells[i] = {out_.cells[i - 1].x + out_.cells[i - 1].width, 0.0f, out_.cells[i - 1].line};
        }

    private:
        struct Style
        {
            const FontDef *font = nullptr;
            float scale = 0.0f;     // from the font's numbers to twips
            float drawScale = 0.0f; // the size is stored in sixteenths of a point
            float ascent = 0.0f, descent = 0.0f, leading = 0.0f;
            int spacing = 0;
            bool kerning = false;
            bool hasColor = false;
            Rgba color;
        };

        struct Item
        {
            const Style *style = nullptr;
            int index = -1;
            float advance = 0.0f;
            int width = 0;
            int pen = 0;
            uint32_t cp = 0;
            uint32_t at = 0;
            bool space = false;
            const TextImage *image = nullptr;
        };

        Style MakeStyle(const std::string &face, bool bold, bool italic, float height) const
        {
            Style style;
            style.font = params_.fontDef;
            if (!face.empty())
                if (const FontDef *named = fonts_.Find(face, bold, italic, params_.local))
                    style.font = named;
            const float points = float(uint16_t(std::max(0.0f, height))) / TwipsPerPixel;
            style.scale = points * TwipsPerPixel / FontEmUnits;
            style.drawScale = (points < 256.0f ? std::floor(points * 16.0f) / 16.0f : std::floor(points)) * TwipsPerPixel / FontEmUnits;
            const FontDef *f = style.font;
            style.ascent = (f && f->ascent ? f->ascent : 960.0f * EmUnit) * style.scale;
            style.descent = (f && f->descent ? f->descent : 64.0f * EmUnit) * style.scale;
            style.leading = f ? f->leading * style.scale : 0.0f;
            return style;
        }

        const Style &StyleAt(uint32_t at) const
        {
            if (params_.runs)
                for (size_t r = params_.runs->size(); r-- > 0;)
                    if (at >= (*params_.runs)[r].begin && at < (*params_.runs)[r].end)
                        return runStyles_[r];
            return base_;
        }

        // `i` goes behind what the item stands for.
        Item Measure(size_t &i) const
        {
            Item item;
            item.at = at_[i];
            item.cp = text_[i];
            item.style = &StyleAt(item.at);
            if (params_.images)
                for (const TextImage &image : *params_.images)
                    if (!image.find.empty() && text_.compare(i, image.find.size(), image.find) == 0)
                    {
                        item.image = &image;
                        item.width = int(image.width);
                        item.advance = float(int(image.width) + 40 + item.style->spacing); // two pixels free behind it
                        i += image.find.size();
                        return item;
                    }
            i++;

            const Style &style = *item.style;
            item.space = IsSpace(item.cp);
            item.index = fonts_.GlyphIndex(style.font, item.cp);
            float advance = 512.0f * EmUnit, right = 512.0f * EmUnit;
            if (item.index >= 0)
            {
                const FontGlyph &g = style.font->glyphs[size_t(item.index)];
                advance = g.advance;
                right = g.bounds.xMax > g.bounds.xMin ? g.bounds.xMax : g.advance;
            }
            advance *= style.scale;
            item.width = int(std::max(right * style.scale + TwipsPerPixel, advance));
            item.advance = advance + float(style.spacing);
            return item;
        }

        // jb_mp_s: 0x100A34D0
        void FormatParagraph(size_t begin, size_t end)
        {
            const bool hasNewLine = end < text_.size();
            const bool counts = end > begin || hasNewLine || params_.editable;
            float indent = float(Pixels(params_.indent));
            std::vector<Item> items;
            size_t savedItems = SIZE_MAX, savedAt = 0;
            const auto advanceOfLast = [&](const Item *next) {
                if (items.empty())
                    return 0;
                const Item &last = items.back();
                float kerning = 0.0f;
                if (next && !last.image && !next->image && last.style->kerning)
                    kerning = fonts_.Kerning(last.style->font, last.cp, next->cp) * next->style->scale;
                return int(last.advance + kerning);
            };
            paragraphY_ = nextY_;
            // `next` is the character behind the line.
            const auto endLine = [&](size_t next, bool wrapped, int termination) {
                EndLine(items, wrapped, termination, indent, next, begin == end, counts);
                items.clear();
                savedItems = SIZE_MAX;
                indent = 0.0f;
            };

            for (size_t i = begin; i < end;)
            {
                const size_t from = i;
                if (params_.wordWrap && !items.empty() && !items.back().image && (items.back().cp == '-' || items.back().space))
                {
                    savedItems = items.size();
                    savedAt = i;
                }
                Item item = Measure(i);
                item.pen = items.empty() ? 0 : items.back().pen + advanceOfLast(&item);
                if (params_.wordWrap && !item.space &&
                    indent + left_ + float(item.width + item.pen) > viewWidth_ - right_)
                {
                    if (savedItems != SIZE_MAX)
                    {
                        items.resize(savedItems);
                        i = savedAt;
                        endLine(i, true, 0);
                        continue;
                    }
                    // Nowhere to break: right here, even when that leaves an empty line.
                    endLine(from, true, 0);
                    item.pen = 0;
                }
                items.push_back(item);
            }
            endLine(end, false, items.empty() ? 0 : items.back().pen + advanceOfLast(nullptr));
        }

        // jb_mp_s: 0x100A2DE0. Only a wrapped line counts the width of its last glyph.
        void EndLine(std::vector<Item> &items, bool wrapped, int termination, float indent, size_t next, bool emptyParagraph,
                     bool counts)
        {
            float ascent = 0.0f, descent = 0.0f, leading = 0.0f;
            const auto measure = [&](const Style &style) {
                ascent = std::max(ascent, style.ascent);
                descent = std::max(descent, style.descent);
                leading = std::max(leading, style.leading);
            };
            int width = termination, inked = 0;
            for (const Item &item : items)
            {
                if (item.image)
                {
                    ascent = std::max(ascent, item.image->baseY);
                    descent = std::max(descent, item.image->height - item.image->baseY);
                }
                else
                    measure(*item.style);
                if (!item.space)
                    inked = item.pen + item.width;
            }
            if (emptyParagraph)
                measure(StyleAt(at_[next]));
            if (wrapped && !items.empty())
                width = items.back().pen + items.back().width;
            if (params_.align == TextAlign::Right || params_.align == TextAlign::Center)
                width += int(right_);
            if (params_.hasLeading)
                leading = float(Pixels(params_.leading));
            const int gap = int(leading + 0.5f) / 20 * 20;
            const float height = ascent + descent;

            if (params_.align == TextAlign::Justify && wrapped && params_.wordWrap)
            {
                int spaces = 0;
                for (const Item &item : items)
                    spaces += item.space && item.pen < inked; // not those at the end
                const int free = int(viewWidth_ - 30.0f) - int(right_) - int(left_) - int(indent) - inked;
                if (spaces && free > 0)
                {
                    int shift = 0;
                    for (Item &item : items)
                    {
                        item.pen += shift;
                        if (item.space)
                            shift += free / spaces;
                    }
                    width += free;
                }
            }

            int x = int(indent + left_);
            if (params_.align == TextAlign::Right)
                x = int(std::max(0.0f, viewWidth_ - float(inked)));
            else if (params_.align == TextAlign::Center)
                x = int(std::max(0.0f, (viewWidth_ - left_) * 0.5f - float(width / 2)) + left_);
            const int y = int(nextY_);

            const float originX = params_.bounds.xMin + Gutter + float(x);
            const float top = params_.bounds.yMin + Gutter + float(y);
            const uint32_t line = uint32_t(out_.lineBoxes.size());
            const uint32_t first = items.empty() ? at_[next] : items.front().at;
            const float baseline = top + float(int(ascent));
            out_.lineBoxes.push_back({first, top, top + float(int(height)), baseline, originX, float(std::max(gap, 0))});
            for (size_t i = 0; i < items.size(); i++)
            {
                const Item &item = items[i];
                const float at = originX + float(item.pen);
                const int behind = i + 1 < items.size() ? items[i + 1].pen : wrapped ? item.pen + int(item.advance) : termination;
                const float advance = float(behind - item.pen);
                out_.cells[item.at] = {at, advance, line};
                if (item.image)
                {
                    const float imageLeft = at - item.image->baseX, imageTop = baseline - item.image->baseY;
                    out_.images.push_back({item.image->image,
                                           {imageLeft, imageTop, imageLeft + item.image->width, imageTop + item.image->height},
                                           item.at, line});
                }
                else if (!item.space)
                {
                    PlacedGlyph g{item.style->font, item.index, at, baseline, item.style->drawScale, advance, item.at, line};
                    g.hasColor = item.style->hasColor;
                    g.color = item.style->color;
                    out_.glyphs.push_back(g);
                }
            }
            if (!wrapped)
                out_.cells[at_[next]] = {originX + float(termination), 0.0f, line};

            out_.width = std::max(out_.width, float(int(indent) + int(left_) + width));
            if (counts)
                out_.height = float(int(float(int(nextY_ + height - paragraphY_)) + paragraphY_));
            nextY_ += float(gap) + height;
        }

        FontLibrary &fonts_;
        const TextParams &params_;
        TextLayout &out_;
        Style base_;
        std::vector<Style> runStyles_;
        float left_ = 0.0f, right_ = 0.0f, viewWidth_ = 0.0f;
        std::u32string text_;
        std::vector<uint32_t> at_; // where each character is in UTF-16
        float nextY_ = 0.0f, paragraphY_ = 0.0f;
    };

    void LayoutText(FontLibrary &fonts, const TextParams &params, const std::string &utf8, TextLayout &out)
    {
        TextFormatter(fonts, params, out).Run(utf8);
    }

    // jb_mp_s: 0x1009A880
    void ScaleLayout(TextLayout &layout, const Rect &bounds, float scale)
    {
        const float left = bounds.xMin + Gutter, top = bounds.yMin + Gutter;
        const auto cut = [scale](float v) { return float(int(v * scale)); };
        std::vector<float> oldBaselines, pens;
        for (TextLine &line : layout.lineBoxes)
        {
            const float ascent = line.baseline - line.top, height = line.bottom - line.top;
            oldBaselines.push_back(line.baseline);
            line.top = top + cut(line.top - top);
            line.baseline = line.top + cut(ascent);
            line.bottom = line.top + cut(height);
            line.left = left + cut(line.left - left);
            line.leading = cut(line.leading);
            pens.push_back(line.left);
        }
        std::vector<float> oldX;
        for (TextCell &cell : layout.cells)
        {
            oldX.push_back(cell.x);
            cell.width = cut(cell.width);
            cell.x = pens[cell.line];
            pens[cell.line] += cell.width;
        }
        for (PlacedGlyph &g : layout.glyphs)
        {
            g.x = layout.cells[g.at].x;
            g.y = layout.lineBoxes[g.line].baseline;
            g.advance = layout.cells[g.at].width;
            g.scale = std::floor(g.scale * scale * FontEmUnits / TwipsPerPixel * 16.0f) / 16.0f * TwipsPerPixel / FontEmUnits;
        }
        for (PlacedImage &image : layout.images)
        {
            const float dx = layout.cells[image.at].x - oldX[image.at];
            const float dy = layout.lineBoxes[image.line].baseline - oldBaselines[image.line];
            image.box = {image.box.xMin + dx, image.box.yMin + dy, image.box.xMax + dx, image.box.yMax + dy};
        }
        layout.width = cut(layout.width);
        layout.height = cut(layout.height);
        layout.lineHeight *= scale;
    }
}
