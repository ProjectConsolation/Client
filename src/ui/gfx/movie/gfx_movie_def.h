#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "gfx_character.h"

namespace gfx::movie
{
    class Stream;

    class MovieDef
    {
    public:

        // Gives the movie an ImportAssets tag names, or null. Called while the importing movie is being read.
        using Importer = std::function<const MovieDef *(const std::string &url)>;

        static std::unique_ptr<MovieDef> Load(const uint8_t *data, size_t size, const char *name,
                                              const Importer &importer = {});

        const std::string &Name() const { return name_; }

        char magic[4] = {};
        int version = 0;
        uint32_t fileLength = 0;
        Rect frameRect;
        float frameRate = 0.0f;
        int frameCount = 0;

        Rgba backgroundColor = {255, 255, 255, 255};
        uint32_t fileAttributes = 0;
        std::string metadata;
        uint8_t debugId[16] = {};
        ExporterInfo exporterInfo;
        Timeline rootTimeline;
        std::vector<AbcBlock> abcBlocks;
        struct Symbol
        {
            uint16_t id;
            std::string name;
        };
        std::vector<Symbol> exports;
        struct Import
        {
            std::string url;
            const MovieDef *movie = nullptr;
            std::vector<Symbol> symbols;
        };
        std::vector<Import> imports;

        // A character with the movie that defines it, which is another one when it is imported.
        struct CharacterRef
        {
            const CharacterDef *def = nullptr;
            const MovieDef *movie = nullptr;
        };
        CharacterRef Resolve(uint16_t id) const;
        CharacterRef ResolveSymbol(const std::string &name) const;
        std::vector<Symbol> symbolClasses;
        std::string documentClass;
        struct Scene
        {
            int frame;
            std::string name;
        };
        std::vector<Scene> scenes;

        const CharacterDef *GetCharacter(uint16_t id) const;
        template <typename T> const T *Get(uint16_t id, CharacterType type) const
        {
            const CharacterDef *def = GetCharacter(id);
            return def && def->type == type ? static_cast<const T *>(def) : nullptr;
        }
        const std::map<uint16_t, std::unique_ptr<CharacterDef>> &Characters() const { return characters_; }

        const ExternalImageDef *GetAtlasImage(uint16_t id) const;
        const std::map<uint16_t, std::unique_ptr<ExternalImageDef>> &AtlasImages() const { return atlasImages_; }

        const CharacterDef *FindSymbol(const std::string &name) const;

        std::map<uint16_t, int> topLevelTagCounts;
        std::map<uint16_t, int> spriteTagCounts;
        std::map<uint16_t, int> unknownTagCounts;
        int parseErrors = 0;
        std::vector<uint16_t> missingBitmapIds;

    private:
        MovieDef() = default;

        bool ParseTags(Stream &s, Timeline &timeline, int spriteDepth);
        void ParseTag(uint16_t code, Stream &s, Timeline &timeline, Frame &frame, int spriteDepth);

        void ParseShape(Stream &s, uint16_t code);
        void ParseMorphShape(Stream &s, uint16_t code);
        void ParseSprite(Stream &s, int spriteDepth);
        void ParseEditText(Stream &s);
        void ParseFont3(Stream &s);
        void ParseFontTexture(Stream &s);
        void ParseFontAlignZones(Stream &s);
        void ParseCsmTextSettings(Stream &s);
        void ParseScalingGrid(Stream &s);
        void ParseExternalImage(Stream &s);
        void ParseExternalImage2(Stream &s);
        void ParseLosslessImage(Stream &s);
        void ParseImport(Stream &s, uint16_t code, Frame &frame);
        void ParseStaticText(Stream &s, uint16_t code);
        void ParseSubImage(Stream &s);
        void ParseExporterInfo(Stream &s);
        void ParseSymbols(Stream &s, std::vector<Symbol> &out);
        void ParseSceneAndFrameLabels(Stream &s);
        static bool ParsePlaceObject(Stream &s, int version, int swfVersion, PlaceObject &po);

        CharacterDef *AddCharacter(std::unique_ptr<CharacterDef> def, uint16_t code);
        void BindBitmaps(std::vector<FillStyle> &fills, std::vector<LineStyle> &lines);
        void BindLateBitmaps();
        void ResolveClassPlacements();
        void Warn(const char *what, uint16_t code);
        void WarnOnce(const std::string &key, const char *fmt, ...);

        std::string name_;
        const Importer *importer_ = nullptr; // only while loading
        std::map<uint16_t, CharacterRef> imported_;
        std::vector<uint8_t> file_;
        std::map<uint16_t, std::unique_ptr<CharacterDef>> characters_;
        std::map<uint16_t, std::unique_ptr<ExternalImageDef>> atlasImages_;
        std::vector<FillStyle *> pendingBitmapFills_;
        std::set<std::string> warned_;
    };

    bool ParseShapeWithStyles(Stream &s, int shapeVersion, std::vector<FillStyle> &fills, std::vector<LineStyle> &lines,
                              std::vector<ShapePath> &paths);
    bool ParseShapeRecords(Stream &s, int shapeVersion, std::vector<FillStyle> *fills, std::vector<LineStyle> *lines,
                           int fillBase, int lineBase, std::vector<ShapePath> &paths);
}
