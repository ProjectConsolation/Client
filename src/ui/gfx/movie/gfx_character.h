#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "gfx_types.h"

namespace gfx::movie
{
    enum class TagCode : uint16_t
    {
        End = 0,
        ShowFrame = 1,
        DefineShape = 2,
        PlaceObject = 4,
        RemoveObject = 5,
        SetBackgroundColor = 9,
        DefineText = 11,
        DoAction = 12,
        DefineShape2 = 22,
        PlaceObject2 = 26,
        RemoveObject2 = 28,
        DefineShape3 = 32,
        DefineText2 = 33,
        DefineBitsLossless2 = 36,
        DefineEditText = 37,
        DefineSprite = 39,
        ProductInfo = 41,
        FrameLabel = 43,
        DefineMorphShape = 46,
        ExportAssets = 56,
        ImportAssets = 57,
        DoInitAction = 59,
        EnableDebugger2 = 64,
        ScriptLimits = 65,
        DebugID = 63,
        FileAttributes = 69,
        PlaceObject3 = 70,
        ImportAssets2 = 71,
        DoABC1 = 72,
        DefineFontAlignZones = 73,
        CSMTextSettings = 74,
        DefineFont3 = 75,
        SymbolClass = 76,
        Metadata = 77,
        DefineScalingGrid = 78,
        DoABC = 82,
        DefineShape4 = 83,
        DefineMorphShape2 = 84,
        DefineSceneAndFrameLabelData = 86,
        DefineFontName = 88,

        GFX_ExporterInfo = 1000,
        GFX_DefineExternalImage = 1001,
        GFX_FontTextureInfo = 1002,
        GFX_DefineExternalGradient = 1003,
        GFX_DefineGradientMap = 1004,
        GFX_DefineCompactedFont = 1005,
        GFX_DefineExternalSound = 1006,
        GFX_DefineExternalStreamSound = 1007,
        GFX_DefineSubImage = 1008,
        GFX_DefineExternalImage2 = 1009,
    };

    const char *TagName(uint16_t code);

    struct CharacterDef;
    struct ExternalImageDef;

    enum class FillType : uint8_t
    {
        Solid = 0x00,
        LinearGradient = 0x10,
        RadialGradient = 0x12,
        FocalGradient = 0x13,
        RepeatingBitmap = 0x40,
        ClippedBitmap = 0x41,
        RepeatingBitmapHard = 0x42,
        ClippedBitmapHard = 0x43,
    };

    inline bool IsBitmap(FillType t)
    {
        return uint8_t(t) >= 0x40 && uint8_t(t) <= 0x43;
    }

    enum class SpreadMode : uint8_t
    {
        Pad = 0,
        Reflect = 1,
        Repeat = 2,
    };

    enum class InterpolationMode : uint8_t
    {
        Rgb = 0,
        LinearRgb = 1,
    };

    struct GradientRecord
    {
        uint8_t ratio = 0;
        Rgba color;
    };

    struct Gradient
    {
        SpreadMode spread = SpreadMode::Pad;
        InterpolationMode interpolation = InterpolationMode::Rgb;
        float focalPoint = 0.0f;
        std::vector<GradientRecord> records;
    };

    constexpr uint16_t NoBitmapId = 0xFFFF;

    struct FillStyle
    {
        FillType type = FillType::Solid;
        Rgba color;
        Matrix matrix;
        Gradient gradient;
        uint16_t bitmapId = 0;

        const CharacterDef *bitmap = nullptr;
    };

    enum class CapStyle : uint8_t
    {
        Round = 0,
        None = 1,
        Square = 2,
    };

    enum class JoinStyle : uint8_t
    {
        Round = 0,
        Bevel = 1,
        Miter = 2,
    };

    struct LineStyle
    {
        uint16_t width = 0;
        Rgba color;
        CapStyle startCap = CapStyle::Round;
        CapStyle endCap = CapStyle::Round;
        JoinStyle join = JoinStyle::Round;
        float miterLimit = 3.0f;
        bool noHScale = false;
        bool noVScale = false;
        bool pixelHinting = false;
        bool noClose = false;
        bool hasFill = false;
        FillStyle fill;
    };

    struct PathEdge
    {
        float controlX = 0.0f;
        float controlY = 0.0f;
        float anchorX = 0.0f;
        float anchorY = 0.0f;
        bool curve = false;
    };

    struct ShapePath
    {
        int fill0 = -1;
        int fill1 = -1;
        int line = -1;
        int group = 0;
        float startX = 0.0f;
        float startY = 0.0f;
        std::vector<PathEdge> edges;
    };

    enum class CharacterType : uint8_t
    {
        Shape,
        MorphShape,
        Sprite,
        EditText,
        Font,
        ExternalImage,
        SubImage,
    };

    struct CharacterDef
    {
        explicit CharacterDef(CharacterType t) : type(t) {}
        virtual ~CharacterDef() = default;

        CharacterType type;
        uint16_t id = 0;
        uint16_t tagCode = 0;

        bool hasScalingGrid = false;
        Rect scalingGrid;

        std::string exportName;
        std::string className;
    };

    struct ShapeDef : CharacterDef
    {
        ShapeDef() : CharacterDef(CharacterType::Shape) {}

        int version = 1;
        Rect bounds;
        Rect edgeBounds;
        bool usesNonScalingStrokes = false;
        bool usesScalingStrokes = false;
        bool usesFillWindingRule = false;
        std::vector<FillStyle> fillStyles;
        std::vector<LineStyle> lineStyles;
        std::vector<ShapePath> paths;
    };

    struct MorphShapeDef : CharacterDef
    {
        MorphShapeDef() : CharacterDef(CharacterType::MorphShape) {}

        int version = 1;
        Rect startBounds;
        Rect endBounds;
        Rect startEdgeBounds;
        Rect endEdgeBounds;
        bool usesNonScalingStrokes = false;
        bool usesScalingStrokes = false;
        std::vector<FillStyle> startFills;
        std::vector<FillStyle> endFills;
        std::vector<LineStyle> startLines;
        std::vector<LineStyle> endLines;

        std::vector<ShapePath> startPaths;
        std::vector<ShapePath> endPaths;
    };

    struct FilterData
    {
        enum Type : uint8_t
        {
            DropShadow = 0,
            Blur = 1,
            Glow = 2,
            Bevel = 3,
            GradientGlow = 4,
            Convolution = 5,
            ColorMatrix = 6,
            GradientBevel = 7,
        };

        uint8_t type = 0;
        Rgba color;
        Rgba highlightColor;
        float blurX = 0.0f;
        float blurY = 0.0f;
        float angle = 0.0f;
        float distance = 0.0f;
        float strength = 0.0f;
        bool innerShadow = false;
        bool knockout = false;
        bool compositeSource = false;
        bool onTop = false;
        int passes = 0;
        std::vector<GradientRecord> gradient;
        float colorMatrix[20] = {};
        int matrixX = 0;
        int matrixY = 0;
        float divisor = 0.0f;
        float bias = 0.0f;
        std::vector<float> convolution;
        bool clamp = false;
        bool preserveAlpha = false;
    };

    struct PlaceObject
    {
        int version = 2;
        uint16_t depth = 0;
        bool move = false;
        bool hasCharacter = false;
        uint16_t characterId = 0;
        bool hasMatrix = false;
        Matrix matrix;
        bool hasCxform = false;
        ColorTransform cxform;
        bool hasRatio = false;
        uint16_t ratio = 0;
        bool hasName = false;
        std::string name;
        bool hasClipDepth = false;
        uint16_t clipDepth = 0;
        bool hasClassName = false;
        std::string className;
        bool hasFilters = false;
        std::vector<FilterData> filters;
        bool hasBlendMode = false;
        BlendMode blendMode = BlendMode::Normal;
        bool hasCacheAsBitmap = false;
        bool cacheAsBitmap = false;
        bool hasVisible = false;
        bool visible = true;
        bool hasBackgroundColor = false;
        Rgba backgroundColor;
        bool hasImage = false;
        bool hasClipActions = false;
    };

    struct FrameCommand
    {
        enum class Kind : uint8_t
        {
            Place,
            Remove,
        };
        Kind kind = Kind::Place;
        PlaceObject place;
    };

    // A run of AVM1 bytecode. The data belongs to the MovieDef.
    struct ActionBlock
    {
        const uint8_t *data = nullptr;
        uint32_t size = 0;
    };

    // Work that comes before a frame's actions, in tag order: a DoInitAction, or the init actions of an imported movie.
    struct InitAction
    {
        uint16_t spriteId = 0;
        ActionBlock code;
        int import = -1; // index into MovieDef::imports
    };

    struct Frame
    {
        std::vector<FrameCommand> commands;
        std::vector<ActionBlock> actions;
        std::vector<InitAction> inits;
    };

    struct FrameLabel
    {
        std::string name;
        int frame = 1;
    };

    struct Timeline
    {
        int frameCount = 1;
        std::vector<Frame> frames;
        std::vector<FrameLabel> labels;

        int FindLabel(const std::string &name) const
        {
            for (const FrameLabel &l : labels)
                if (l.name == name)
                    return l.frame;
            return 0;
        }
    };

    struct SpriteDef : CharacterDef
    {
        SpriteDef() : CharacterDef(CharacterType::Sprite) {}
        Timeline timeline;
    };

    struct CsmTextSettings
    {
        bool present = false;
        uint8_t useFlashType = 0;
        uint8_t gridFit = 0;
        float thickness = 0.0f;
        float sharpness = 0.0f;
    };

    enum class TextAlign : uint8_t
    {
        Left = 0,
        Right = 1,
        Center = 2,
        Justify = 3,
    };

    struct EditTextDef : CharacterDef
    {
        EditTextDef() : CharacterDef(CharacterType::EditText) {}

        Rect bounds;
        bool wordWrap = false;
        bool multiline = false;
        bool password = false;
        bool readOnly = false;
        bool autoSize = false;
        bool noSelect = false;
        bool border = false;
        bool wasStatic = false;
        bool html = false;
        bool useOutlines = false;
        bool hasFont = false;
        uint16_t fontId = 0;
        bool hasFontClass = false;
        std::string fontClass;
        uint16_t fontHeight = 0;
        bool hasTextColor = false;
        Rgba textColor;
        bool hasMaxLength = false;
        uint16_t maxLength = 0;
        bool hasLayout = false;
        TextAlign align = TextAlign::Left;
        uint16_t leftMargin = 0;
        uint16_t rightMargin = 0;
        uint16_t indent = 0;
        int16_t leading = 0;
        std::string variableName;
        bool hasText = false;
        std::string initialText;
        CsmTextSettings csm;
    };

    struct FontGlyph
    {
        uint16_t code = 0;
        int16_t advance = 0;
        Rect bounds;
        std::vector<ShapePath> paths;

        // Scaleform's exporter can leave the outlines out and give a picture of the glyph instead.
        int texture = -1; // index into FontDef::textures
        Rect uv;          // of the picture, 0 to 1
        Point uvOrigin;   // where the pen is, in the same units
    };

    struct FontTexture
    {
        std::string fileName;
        int width = 0;
        int height = 0;
        float glyphSize = 0.0f; // pixels of the texture per em
    };

    struct FontAlignZone
    {
        float left = 0.0f, width = 0.0f, bottom = 0.0f, height = 0.0f;
        bool hasX = false, hasY = false;
    };

    struct FontDef : CharacterDef
    {
        FontDef() : CharacterDef(CharacterType::Font) {}

        int version = 3;
        std::string name;
        uint8_t language = 0;
        bool hasLayout = false;
        bool shiftJis = false;
        bool smallText = false;
        bool ansi = false;
        bool wideOffsets = false;
        bool wideCodes = false;
        bool italic = false;
        bool bold = false;
        int16_t ascent = 0;
        int16_t descent = 0;
        int16_t leading = 0;
        std::vector<FontGlyph> glyphs;
        std::vector<FontTexture> textures;
        struct Kerning
        {
            uint16_t code1, code2;
            int16_t adjustment;
        };
        std::vector<Kerning> kerning;

        bool hasAlignZones = false;
        uint8_t csmTableHint = 0;
        std::vector<std::vector<FontAlignZone>> alignZones;

        const FontGlyph *FindGlyph(uint16_t code) const
        {
            for (const FontGlyph &g : glyphs)
                if (g.code == code)
                    return &g;
            return nullptr;
        }
    };

    struct ExternalImageDef : CharacterDef
    {
        ExternalImageDef() : CharacterDef(CharacterType::ExternalImage) {}

        uint16_t imageKind = 0;
        uint16_t bitmapFormat = 0;
        uint16_t targetWidth = 0;
        uint16_t targetHeight = 0;
        std::string imageExportName;
        std::string fileName;
    };

    // A picture inside the movie file. Its ExternalImageDef has the name "embedded:<movie>#<id>".
    struct EmbeddedImage
    {
        uint16_t width = 0;
        uint16_t height = 0;
        std::vector<uint32_t> pixels; // A8R8G8B8, not premultiplied
    };
    const EmbeddedImage *FindEmbeddedImage(const std::string &name);

    struct SubImageDef : CharacterDef
    {
        SubImageDef() : CharacterDef(CharacterType::SubImage) {}

        uint16_t imageId = 0;
        const ExternalImageDef *atlas = nullptr;
        uint16_t x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    };

    struct AbcBlock
    {
        uint32_t flags = 0;
        std::string name;
        const uint8_t *data = nullptr;
        size_t size = 0;
    };

    struct ExporterInfo
    {
        bool present = false;
        uint16_t version = 0;
        uint32_t flags = 0;
        uint16_t bitmapFormat = 0;
        std::string prefix;
        std::string swfName;
        std::vector<uint8_t> extra;
    };
}
