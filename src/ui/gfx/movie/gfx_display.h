#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "gfx_movie_def.h"
#include "gfx_tessellate.h"
#include "gfx_text.h"

namespace gfx::movie
{
    class Movie;
    class MovieClip;
    class Renderer;

    enum class DisplayKind : uint8_t
    {
        Shape,
        MorphShape,
        MovieClip,
        EditText,
        Bitmap,
    };

    class DisplayObject : public std::enable_shared_from_this<DisplayObject>
    {
    public:
        DisplayObject(DisplayKind kind, Movie *movie, const CharacterDef *def) : kind(kind), movie(movie), def(def) {}
        virtual ~DisplayObject() = default;

        DisplayObject(const DisplayObject &) = delete;
        DisplayObject &operator=(const DisplayObject &) = delete;

        MovieClip *AsClip();

        void SetMatrixFromScript(const Matrix &m)
        {
            matrix = m;
            scriptOwnsTransform = true;
        }
        void SetColorTransformFromScript(const ColorTransform &c)
        {
            cxform = c;
            scriptOwnsTransform = true;
        }

        Rect LocalBounds();
        // Tighter than the transformed LocalBounds when a clip is turned: every child is transformed by itself.
        Rect BoundsIn(const Matrix &m);

        Matrix GlobalMatrix() const;
        ColorTransform GlobalColorTransform() const;

        DisplayObject *Top();

        const MovieDef &Source() const;

        const DisplayKind kind;
        Movie *const movie;
        const MovieDef *source = nullptr;
        const CharacterDef *def;
        MovieClip *parent = nullptr;

        int depth = 0;
        std::string name;
        Matrix matrix;
        ColorTransform cxform;
        uint16_t ratio = 0;
        int clipDepth = 0;
        BlendMode blendMode = BlendMode::Normal;
        bool visible = true;
        bool cacheAsBitmap = false;
        std::vector<FilterData> filters;
        std::string className;

        bool placedByTimeline = false;
        // What the timeline placed. `def` differs from it once a script has loaded another movie into a clip.
        const CharacterDef *placed = nullptr;
        int placeFrame = 0;
        bool scriptOwnsTransform = false;

        void *scriptObject = nullptr;

        std::unique_ptr<CharacterDef> ownDef;
        std::shared_ptr<ShapeMesh> graphics;
        std::weak_ptr<DisplayObject> scriptMask;
        int maskUsers = 0;
        bool hasScrollRect = false;
        Rect scrollRect;
        bool topmost = false;
        bool hasScale9Grid = false;
        Rect scale9Grid;
        std::string rendererString;
    };

    class ShapeObject : public DisplayObject
    {
    public:
        ShapeObject(Movie *movie, const CharacterDef *def)
            : DisplayObject(def && def->type == CharacterType::MorphShape ? DisplayKind::MorphShape : DisplayKind::Shape,
                            movie, def)
        {
        }
    };

    class BitmapObject : public DisplayObject
    {
    public:
        BitmapObject(Movie *movie, const CharacterDef *def) : DisplayObject(DisplayKind::Bitmap, movie, def) {}
        bool smoothing = false;

        int pixelWidth = 0;
        int pixelHeight = 0;
    };

    class EditTextObject : public DisplayObject
    {
    public:
        EditTextObject(Movie *movie, const EditTextDef *def, const MovieDef *source = nullptr);

        const EditTextDef &Def() const { return *static_cast<const EditTextDef *>(def); }

        void SetHtmlText(const std::string &html);

        void SetTranslatedText(const std::string &utf8, bool html);

        TextParams LayoutParams() const;

        const TextLayout &Layout();

        Rect TextRect() const;

        float ScrollY();

        bool LineShown(uint32_t line);
        uint32_t BottomLine();
        uint32_t MaxScrollLine();
        float MaxScrollX();
        void SetScrollLine(uint32_t line) { scrollLine = std::min(line, MaxScrollLine()); }
        void SetScrollX(float twips) { scrollX = std::clamp(twips, 0.0f, MaxScrollX()); }

        void ScrollToCaret(uint32_t index);

        uint32_t CaretAt(float x, float y);
        uint32_t CaretOnLine(uint32_t line, float x);

        Rect CaretRect(uint32_t index);

        std::string text;
        std::string htmlText;
        Rgba textColor;

        bool bold = false;
        bool italic = false;
        bool kerning = false;
        float letterSpacing = 0.0f;

        bool readable = false;

        bool shrinkToFit = false;
        enum class VerticalAlign : uint8_t
        {
            None,
            Top,
            Bottom,
            Center,
        };
        VerticalAlign verticalAlign = VerticalAlign::None;

        // What the text that is there now has instead of the field's own format. New text starts without it.
        // One for the whole text: the layout has no separate paragraphs.
        struct ParagraphFormat
        {
            std::optional<TextAlign> align;
            std::optional<float> leftMargin, rightMargin, indent, leading; // twips
        };
        ParagraphFormat paragraph;

        std::vector<TextRun> runs;

        std::vector<TextImage> images;

        uint32_t scrollLine = 0;
        float scrollX = 0.0f;
        bool showAllLines = false;
        bool background = false;
        Rgba backgroundColor{255, 255, 255, 255};
        Rgba borderColor{0, 0, 0, 255};

        bool editable = false;
        bool caretOn = false;
        uint32_t caret = 0;
        uint32_t selectionBegin = 0, selectionEnd = 0;
        bool selectionActive = false;

        std::string composition;
        uint32_t compositionCaret = 0;

    private:

        std::string ShownText() const;
        float ScrollY(const TextLayout &layout) const;
        bool LineShown(const TextLayout &layout, uint32_t line) const;

        std::string layoutKey_;
        TextLayout layout_;
    };

    class MovieClip : public DisplayObject
    {
    public:
        MovieClip(Movie *movie, const CharacterDef *def, const Timeline *timeline)
            : DisplayObject(DisplayKind::MovieClip, movie, def), timeline_(timeline)
        {
        }

        const Timeline &GetTimeline() const { return *timeline_; }
        int CurrentFrame() const { return currentFrame_; }
        int TotalFrames() const { return timeline_->frameCount; }
        bool IsPlaying() const { return playing_; }

        std::string CurrentLabel() const;

        void Play() { playing_ = true; }
        void Stop() { playing_ = false; }

        void GotoAndPlay(int frame) { Goto(frame, true); }
        void GotoAndStop(int frame) { Goto(frame, false); }

        bool GotoLabel(const std::string &label, bool play);
        void NextFrame() { Goto(currentFrame_ + 1, false); }
        void PrevFrame() { Goto(currentFrame_ - 1, false); }

        const std::vector<std::shared_ptr<DisplayObject>> &Children() const { return children_; }
        DisplayObject *ChildAtDepth(int depth) const;
        DisplayObject *ChildByName(const std::string &name) const;

        // In an AVM1 movie the children are always in the order of their depths.
        void AddChild(std::shared_ptr<DisplayObject> child, int depth);

        void RemoveChild(DisplayObject *child, bool byTimeline = false);

        void InsertChildAt(std::shared_ptr<DisplayObject> child, size_t index, int depth);
        void MoveChild(DisplayObject *child, size_t index);

        void Construct();

        void AdvanceTimeline();

    private:
        friend class Movie;

        void Goto(int frame, bool play);
        void ExecuteFrame(int frame);
        void RebuildFrame(int frame);
        void ApplyPlace(const PlaceObject &po, int frame);
        std::shared_ptr<DisplayObject> CreateFromPlace(const PlaceObject &po, uint16_t characterId, int frame);
        std::shared_ptr<DisplayObject> CreateFromClassPlace(const PlaceObject &po, int frame);
        static void ApplyProperties(DisplayObject &obj, const PlaceObject &po, bool all);

        const Timeline *timeline_;
        int currentFrame_ = 0;
        bool playing_ = true;
        bool advancedThisTick_ = false;
        std::vector<std::shared_ptr<DisplayObject>> children_;
    };

    class MovieHooks
    {
    public:
        virtual ~MovieHooks() = default;

        virtual void OnObjectCreated(DisplayObject *) {}

        // AVM1 movies only (Movie::runsAvm1).
        // The object has its properties but no children yet, and is not in its parent yet.
        virtual void OnObjectCreating(DisplayObject *) {}
        // The clip is about to place the objects of this frame; its scripts run later, but are queued first.
        virtual void OnFrameTags(MovieClip *, int  ) {}
        // The clip is about to move on one frame. Called for stopped clips too.
        virtual void OnClipAdvance(MovieClip *) {}

        virtual void OnChildAdded(MovieClip *  , DisplayObject *  ) {}

        virtual void OnChildRemoved(MovieClip *  , DisplayObject *  , bool  ) {}

        virtual void OnEnterFrame(Movie *) {}
        virtual void OnFrameConstructed(Movie *) {}

        virtual void OnFrameScript(MovieClip *, int  ) {}
        virtual void OnExitFrame(Movie *) {}
    };

    class Movie
    {
    public:

        explicit Movie(const MovieDef &def, MovieHooks *hooks = nullptr, bool constructRoot = true);
        void ConstructRoot();
        ~Movie();

        const MovieDef &Def() const { return def_; }
        MovieClip *Root() { return root_.get(); }
        MovieHooks *Hooks() { return hooks_; }

        void Advance();

        void RunQueuedFrameScripts() { RunFrameScripts(); }

        // The movie runs ActionScript 1/2. Set it before ConstructRoot. The player then queues all scripts itself, in
        // the hooks above, and moves the clips on with AdvanceClips instead of Advance.
        bool runsAvm1 = false;
        void AdvanceClips();

        bool noInvisibleAdvance = false;

        void Draw(Renderer &renderer, const Matrix &view);
        void DrawObject(Renderer &renderer, DisplayObject &obj, const Matrix &view);

        void DrawTopmost(Renderer &renderer, DisplayObject &obj, const Matrix &view);

        std::shared_ptr<DisplayObject> CreateCharacter(uint16_t id);

        std::shared_ptr<DisplayObject> NewObject(const CharacterDef *def, const MovieDef *source = nullptr);

        std::shared_ptr<MovieClip> NewMovieRoot(const MovieDef &source);

        std::shared_ptr<MovieClip> NewCodeClassClip(const std::string &className);

        const ShapeMesh &GetShapeMesh(const ShapeDef &def);
        const ShapeMesh &GetMorphMesh(const MorphShapeDef &def, uint16_t ratio);

        void WarnOnce(const std::string &key, const char *fmt, ...);

        FontLibrary *fonts = nullptr;
        Translator *translator = nullptr;

        void QueueFrameScript(MovieClip *clip, int frame);

    private:
        void AdvanceTree(MovieClip *clip);
        void AdvanceClip(MovieClip *clip);
        void ClearTickFlags(MovieClip *clip);
        void RunFrameScripts();

        const MovieDef &def_;
        MovieHooks *hooks_;
        MovieHooks defaultHooks_;
        std::shared_ptr<MovieClip> root_;
        Timeline emptyTimeline_;
        std::unordered_map<const ShapeDef *, ShapeMesh> shapeMeshes_;
        std::map<std::pair<const MorphShapeDef *, uint16_t>, ShapeMesh> morphMeshes_;
        std::map<std::string, bool> warned_;
        std::vector<std::pair<std::weak_ptr<DisplayObject>, int>> frameScripts_;
    };
}
