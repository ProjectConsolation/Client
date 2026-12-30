#pragma once

// What the AVM1 machine needs from the movie player. The machine never looks inside a node: every read and
// write of the display list goes through Host. All lengths and matrices are in twips, all text is UTF-8,
// frames count from 1.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "../movie/gfx_types.h"

namespace gfx::movie
{
    class DisplayObject;
}

namespace gfx::avm1
{
    using Node = movie::DisplayObject;

    enum class NodeKind : uint8_t
    {
        Clip,
        Text,
        Other, // shapes and bitmaps, which scripts cannot reach
    };

    // One run of bytecode in a loaded movie. The movie must outlive the machine.
    struct CodeBlock
    {
        const uint8_t *data = nullptr;
        uint32_t size = 0;
        const char *movie = "";
        uint8_t version = 8;
    };

    struct TextFormat
    {
        enum Field : uint32_t
        {
            Font = 1 << 0,
            Size = 1 << 1,
            Color = 1 << 2,
            Bold = 1 << 3,
            Italic = 1 << 4,
            Underline = 1 << 5,
            Align = 1 << 6,
            LeftMargin = 1 << 7,
            RightMargin = 1 << 8,
            Indent = 1 << 9,
            Leading = 1 << 10,
            LetterSpacing = 1 << 11,
            Kerning = 1 << 12,
            Alpha = 1 << 13,
        };
        uint32_t set = 0; // the fields that hold something; the others are null in the script object

        std::string font;
        double size = 12.0; // pixels, like the margins, indent, leading and letter spacing
        uint32_t color = 0;
        double alpha = 100.0;
        bool bold = false;
        bool italic = false;
        bool underline = false;
        bool kerning = false;
        std::string align = "left";
        double leftMargin = 0.0;
        double rightMargin = 0.0;
        double indent = 0.0;
        double leading = 0.0;
        double letterSpacing = 0.0;

        bool Has(Field f) const { return (set & f) != 0; }
    };

    // The text field properties that are plain values.
    enum class TextProperty : uint8_t
    {
        Text,
        HtmlText,
        Html,
        AutoSize, // "none", "left", "center", "right"
        TextColor,
        TextWidth,  // read-only
        TextHeight, // read-only
        Length,     // read-only
        Type,       // "dynamic", "input"
        Multiline,
        WordWrap,
        Password,
        Selectable,
        EmbedFonts,
        Border,
        BorderColor,
        Background,
        BackgroundColor,
        MaxChars,
        Restrict,
        Scroll,
        MaxScroll,    // read-only
        BottomScroll, // read-only
        HScroll,
        MaxHScroll, // read-only
        Variable,
        CondenseWhite,
        MouseWheelEnabled,
        AntiAliasType,
        // Scaleform's own
        NoTranslate,
        TextAutoSize,  // "none", "shrink", "fit"
        VerticalAlign, // "none", "top", "center", "bottom"
        VerticalAutoSize,
        NumLines, // read-only
        CaretIndex,
        ShadowColor,
        ShadowStyle,
    };

    struct TextValue
    {
        enum class Kind : uint8_t
        {
            None, // the player does not support the property
            Null,
            Boolean,
            Number,
            Text,
        };
        Kind kind = Kind::None;
        double number = 0.0; // also the boolean
        std::string text;

        static TextValue OfBool(bool b) { return {Kind::Boolean, b ? 1.0 : 0.0, {}}; }
        static TextValue OfNumber(double d) { return {Kind::Number, d, {}}; }
        static TextValue OfText(std::string s) { return {Kind::Text, 0.0, std::move(s)}; }
        static TextValue OfNull() { return {Kind::Null, 0.0, {}}; }
    };

    // TextField.setImageSubstitutions: every `find` in the text is drawn as the image.
    struct ImageSubstitution
    {
        std::string find;
        std::string image; // export name of the bitmap
        std::string id;
        double width = 0.0; // pixels; 0 means the image's own size
        double height = 0.0;
        double baseLineX = 0.0;
        double baseLineY = 0.0;
        bool hasBaseLineY = false;
    };

    // A value that crosses between the game and a movie.
    struct GameValue
    {
        enum class Kind : uint8_t
        {
            Undefined,
            Null,
            Boolean,
            Number,
            Text,
        };
        Kind kind = Kind::Undefined;
        bool boolean = false;
        double number = 0.0;
        std::string text;

        GameValue() = default;
        GameValue(bool b) : kind(Kind::Boolean), boolean(b) {}
        GameValue(double d) : kind(Kind::Number), number(d) {}
        GameValue(int i) : GameValue(double(i)) {}
        GameValue(std::string s) : kind(Kind::Text), text(std::move(s)) {}
        GameValue(const char *s) : kind(s ? Kind::Text : Kind::Undefined), text(s ? s : "") {}
    };

    struct LineFormat
    {
        double thickness = 0.0; // pixels
        uint32_t color = 0;
        double alpha = 100.0;
        bool pixelHinting = false;
        std::string scaleMode = "normal";
        std::string caps = "round";
        std::string joints = "round";
        double miterLimit = 3.0;
    };

    struct GradientFormat
    {
        bool radial = false;
        std::vector<uint32_t> colors;
        std::vector<double> alphas; // 0 to 100
        std::vector<double> ratios; // 0 to 255
        movie::Matrix matrix;       // gradient square to twips
        std::string spread = "pad";
        std::string interpolation = "RGB";
        double focalPoint = 0.0;
    };

    struct StageInfo
    {
        double width = 0.0; // pixels
        double height = 0.0;
        std::string scaleMode = "showAll";
        std::string align;
    };

    struct DragBounds
    {
        bool lockCenter = false;
        bool bounded = false;
        double left = 0.0, top = 0.0, right = 0.0, bottom = 0.0; // twips, in the parent's space
    };

    class Host
    {
    public:
        virtual ~Host() = default;

        // --- the tree ---
        virtual Node *Level(int level) = 0;
        virtual NodeKind KindOf(Node *node) = 0;
        virtual Node *ParentOf(Node *node) = 0;
        virtual std::string NameOf(Node *node) = 0;
        virtual void SetName(Node *node, const std::string &name) = 0;
        virtual int DepthOf(Node *node) = 0; // as scripts count: the timeline starts at -16384
        virtual Node *ChildByName(Node *clip, std::string_view name) = 0;
        virtual Node *ChildAtDepth(Node *clip, int depth) = 0;
        virtual std::vector<Node *> Children(Node *clip) = 0;
        virtual int NextHighestDepth(Node *clip) = 0;
        // The linkage name the node was placed or attached under, for Object.registerClass.
        virtual std::string LinkageOf(Node *node) = 0;
        virtual int SwfVersionOf(Node *node) = 0;
        virtual std::string UrlOf(Node *node) = 0;

        // Creating a node queues its constructor and first frame through the machine (Vm::QueueConstruct,
        // Vm::QueueActions), as the timeline does. The machine then runs that work before it returns to the script.
        virtual Node *Attach(Node *parent, const std::string &linkage, const std::string &name, int depth) = 0;
        virtual Node *CreateEmptyClip(Node *parent, const std::string &name, int depth) = 0;
        virtual Node *CreateTextField(Node *parent, const std::string &name, int depth, double x, double y,
                                      double width, double height) = 0;
        virtual Node *Duplicate(Node *clip, const std::string &name, int depth) = 0;
        virtual void Remove(Node *node) = 0;
        virtual void SwapDepths(Node *node, int depth) = 0;

        // --- the timeline ---
        virtual int CurrentFrame(Node *clip) = 0;
        virtual int TotalFrames(Node *clip) = 0;
        virtual int FindLabel(Node *clip, std::string_view label) = 0; // 0: no such label
        virtual void Goto(Node *clip, int frame, bool play) = 0;
        virtual void Play(Node *clip) = 0;
        virtual void Stop(Node *clip) = 0;
        // Runs the actions of a frame at once, without going there (the `call` action).
        virtual void QueueFrameActions(Node *clip, int frame) = 0;

        // --- appearance ---
        virtual movie::Matrix MatrixOf(Node *node) = 0;
        virtual void SetMatrix(Node *node, const movie::Matrix &m) = 0;
        virtual movie::Matrix GlobalMatrixOf(Node *node) = 0;
        virtual movie::ColorTransform ColorOf(Node *node) = 0;
        virtual void SetColor(Node *node, const movie::ColorTransform &c) = 0;
        virtual bool VisibleOf(Node *node) = 0;
        virtual void SetVisible(Node *node, bool visible) = 0;
        virtual movie::Rect LocalBounds(Node *node) = 0; // empty when there is nothing to draw
        virtual movie::Rect BoundsIn(Node *node, const movie::Matrix &matrix) = 0; // all 0 when there is nothing to draw
        // A text field's own rectangle changes size; everything else is scaled by the machine.
        virtual void SetTextExtent(Node *text, double pixels, bool width) = 0;
        virtual void SetMask(Node *node, Node *mask) = 0;
        virtual int BlendModeOf(Node *node) = 0; // the SWF numbers, 1 to 14
        virtual void SetBlendMode(Node *node, int mode) = 0;
        // Anything of the player's own that has no other call, such as "cacheAsBitmap", "topmostLevel" or "hitTestDisable".
        // False when the player has no such property.
        virtual bool GetFlag(Node *node, std::string_view name, bool &value) = 0;
        virtual bool SetFlag(Node *node, std::string_view name, bool value) = 0;

        // --- drawing ---
        virtual void DrawClear(Node *clip) = 0;
        virtual void DrawBeginFill(Node *clip, uint32_t rgb, double alpha) = 0;
        virtual void DrawBeginGradient(Node *clip, const GradientFormat &gradient) = 0;
        virtual void DrawEndFill(Node *clip) = 0;
        virtual void DrawLineStyle(Node *clip, const LineFormat *line) = 0; // null: no line
        virtual void DrawMoveTo(Node *clip, double x, double y) = 0;
        virtual void DrawLineTo(Node *clip, double x, double y) = 0;
        virtual void DrawCurveTo(Node *clip, double cx, double cy, double x, double y) = 0;

        // --- text fields ---
        virtual TextValue GetText(Node *text, TextProperty property) = 0;
        virtual bool SetText(Node *text, TextProperty property, const TextValue &value) = 0; // false: not supported
        virtual TextFormat GetTextFormat(Node *text, int begin, int end) = 0; // -1, -1: the whole text
        virtual void SetTextFormat(Node *text, int begin, int end, const TextFormat &format) = 0;
        virtual TextFormat GetNewTextFormat(Node *text) = 0;
        virtual void SetNewTextFormat(Node *text, const TextFormat &format) = 0;
        virtual void ReplaceText(Node *text, int begin, int end, const std::string &with) = 0;
        virtual void SetImageSubstitutions(Node *text, const std::vector<ImageSubstitution> &images) = 0;

        // --- input ---
        virtual movie::Point MouseIn(Node *node) = 0; // twips, in the node's own space
        virtual bool HitTest(Node *node, double stageX, double stageY, bool shape) = 0;
        virtual void StartDrag(Node *node, const DragBounds &bounds) = 0;
        virtual void StopDrag() = 0;
        virtual Node *TopMostAt(double stageX, double stageY) = 0;
        virtual Node *Focus() = 0;
        virtual void SetFocus(Node *node) = 0;
        virtual void GetSelection(Node *text, int &begin, int &end, int &caret) = 0;
        virtual void SetSelection(Node *text, int begin, int end) = 0;
        // Returns whether the cursor was shown before.
        virtual bool ShowCursor(bool show) = 0;
        virtual void SetCursorType(int type) = 0;
        virtual bool IsKeyDown(int code) = 0;
        virtual bool IsKeyToggled(int code) = 0;

        // --- loading ---
        // Both only queue: the player loads after the scripts of the frame have run. `loader` is a token that
        // comes back in Vm::MovieLoaded and Vm::MovieFailed; 0 when nobody listens.
        virtual void LoadMovie(Node *target, const std::string &url, uint32_t loader) = 0;
        virtual void UnloadMovie(Node *target) = 0;
        virtual bool BytesLoaded(Node *clip, uint32_t &loaded, uint32_t &total) = 0;
        virtual bool FindBitmap(const std::string &linkage, int &width, int &height) = 0;

        // --- stage and time ---
        virtual StageInfo Stage() = 0;
        virtual void SetStageScale(const std::string &scaleMode, const std::string &align) = 0;
        virtual double Milliseconds() = 0; // since the movie started

        // --- the game ---
        virtual void FsCommand(const std::string &command, const std::string &argument) = 0;
        virtual bool ExternalCall(const std::string &name, const std::vector<GameValue> &args, GameValue &result) = 0;
        virtual void Trace(const std::string &text) = 0;
        // Something a movie wants and the machine or the player does not have. Reported once per name.
        virtual void Report(const std::string &text) = 0;
    };
}
