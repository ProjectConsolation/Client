#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "gfx_character.h"
#include "gfx_sweep.h"

namespace gfx::movie
{
    class MovieDef;

    constexpr float FontEmUnits = 1024.0f * 20.0f;

    class Translator
    {
    public:
        virtual ~Translator() = default;

        virtual bool Translate(const std::string &utf8, std::string &out) = 0;
    };

    class FontLibrary
    {
    public:

        enum class MapStyle : uint8_t
        {
            Original,
            Normal,
            Bold,
        };

        void AddFontsFrom(std::shared_ptr<const MovieDef> def);
        void MapFont(const std::string &name, const std::string &target, MapStyle style);

        void Clear();
        bool IsEmpty() const { return fonts_.empty(); }

        const FontDef *Find(const std::string &name, bool bold, bool italic, const MovieDef *local) const;

        int GlyphIndex(const FontDef *font, uint32_t code) const;
        float Kerning(const FontDef *font, uint32_t left, uint32_t right) const;

        const std::vector<MeshVertex> &GlyphMesh(const FontDef *font, int index);

    private:
        struct MapEntry
        {
            std::string target;
            MapStyle style;
        };
        std::vector<std::shared_ptr<const MovieDef>> movies_;
        std::vector<const FontDef *> fonts_;
        std::unordered_map<std::string, MapEntry> map_;
        mutable std::unordered_map<const FontDef *, std::unordered_map<uint32_t, int>> codes_;
        std::unordered_map<const FontDef *, std::unordered_map<int, std::vector<MeshVertex>>> meshes_;
    };

    struct TextRun
    {
        uint32_t begin = 0, end = 0;
        bool hasColor = false;
        Rgba color;
        float height = 0.0f;
        int bold = -1;
        int italic = -1;
        bool underline = false;
        bool hasLetterSpacing = false;
        float letterSpacing = 0.0f; // pixels
        int kerning = -1;
        std::string face;
    };

    // Every `find` in the text is laid out as the image instead. Sizes are in twips.
    struct TextImage
    {
        std::u32string find;
        const CharacterDef *image = nullptr;
        float width = 0.0f, height = 0.0f;
        float baseX = 0.0f, baseY = 0.0f; // the point of the image that sits on the pen and the baseline
    };

    struct TextParams
    {
        Rect bounds;
        std::string font;
        const FontDef *fontDef = nullptr;
        const MovieDef *local = nullptr;
        float height = 0.0f;
        bool bold = false, italic = false;
        float letterSpacing = 0.0f;
        bool kerning = false;
        TextAlign align = TextAlign::Left;
        float leftMargin = 0.0f, rightMargin = 0.0f, indent = 0.0f, leading = 0.0f;
        bool hasLeading = false; // else the fonts say it
        bool wordWrap = false;
        bool editable = false;
        const std::vector<TextRun> *runs = nullptr;
        const std::vector<TextImage> *images = nullptr;
    };

    struct PlacedGlyph
    {
        const FontDef *font = nullptr;
        int index = -1; // -1: the font does not have it
        float x = 0.0f, y = 0.0f;
        float scale = 0.0f;
        float advance = 0.0f;
        uint32_t at = 0;
        uint32_t line = 0;
        bool hasColor = false;
        Rgba color;
    };

    struct PlacedImage
    {
        const CharacterDef *image = nullptr;
        Rect box;
        uint32_t at = 0;
        uint32_t line = 0;
    };

    struct TextLine
    {
        uint32_t begin = 0;
        float top = 0.0f, bottom = 0.0f;
        float baseline = 0.0f;
        float left = 0.0f;    // where the pen starts
        float leading = 0.0f; // never less than 0
    };

    struct TextCell
    {
        float x = 0.0f;
        float width = 0.0f;
        uint32_t line = 0;
    };

    struct TextLayout
    {
        std::vector<PlacedGlyph> glyphs;
        std::vector<PlacedImage> images;
        std::vector<TextLine> lineBoxes;
        std::vector<TextCell> cells;
        float width = 0.0f;
        float height = 0.0f;
        int lines = 1;
        float lineHeight = 0.0f;
    };

    void LayoutText(FontLibrary &fonts, const TextParams &params, const std::string &utf8, TextLayout &out);

    // For a field that shrinks its text: the lines stay as they are.
    void ScaleLayout(TextLayout &layout, const Rect &bounds, float scale);

    std::u32string DecodeUtf8(const std::string &s);

    uint32_t Utf16Length(const std::string &s);
}
