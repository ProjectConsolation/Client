#pragma once

// Plays an ActionScript 1/2 movie: the existing display list (movie/) with the AVM1 machine on top. It needs no
// engine headers; files come through gfx_host.h and the game through Avm1Game.

#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "../movie/gfx_display.h"
#include "../movie/gfx_renderer.h"
#include "avm1_host.h"
#include "avm1_vm.h"

namespace gfx::avm1
{
    class Player;

    // What the engine implements.
    class Avm1Game
    {
    public:
        virtual ~Avm1Game() = default;

        // getURL("FSCommand:<command>", <argument>). The movies read the answer straight after the call, so set it with
        // Player::SetVariable before returning.
        virtual void FsCommand(Player &player, const std::string &command, const std::string &argument) = 0;
        // ExternalInterface.call. False when the game has no such function.
        virtual bool ExternalCall(Player &, const std::string &, const std::vector<GameValue> &, GameValue &)
        {
            return false;
        }
        virtual void Trace(Player &, const std::string &) {}
        virtual void ShowCursor(bool) {}
        virtual void SetCursorType(int) {}
        // The size of an image the movie names, when the engine shows another one under that name.
        virtual bool ImageSize(const std::string &, int &, int &) { return false; }
    };

    class Player final : private movie::MovieHooks, private Host
    {
    public:
        explicit Player(Avm1Game &game);
        ~Player() override;
        Player(const Player &) = delete;
        Player &operator=(const Player &) = delete;

        // Set these before Load: text fields are translated as they are made.
        void SetFontLibrary(movie::FontLibrary *fonts);
        void SetTranslator(movie::Translator *translator);

        // `name` is the file, for example "scaleform/CmFrontEnd.gfx"; movies it loads come from the same folder.
        bool Load(const std::string &name);
        bool IsLoaded() const { return movie_ != nullptr; }

        // Runs input, timers, frames, scripts and loads. Returns the seconds until the next frame is due.
        // At most `catchUp` late frames are played on top of one.
        double Advance(double seconds, int catchUp = 2);
        uint32_t FrameCount() const { return frames_; }

        void SetViewport(int width, int height);
        movie::Matrix ViewMatrix() const; // pixels of the movie to pixels of the viewport
        void Display(movie::Renderer &renderer, const movie::Matrix &view);

        // Input, in viewport pixels and Flash key codes. It is handled in the next Advance, in order.
        void MouseMove(float x, float y);
        void MouseDown(int button);
        void MouseUp(int button);
        void MouseWheel(int delta);
        void KeyDown(int code, uint32_t character);
        void KeyUp(int code, uint32_t character);
        void Char(uint32_t character);

        // The game's side of the script. Paths are as in Scaleform: "_global.dvars.name", "as.shared.X.Method".
        bool SetVariable(const std::string &path, const GameValue &value) { return vm_.SetVariable(path, value); }
        bool GetVariable(const std::string &path, GameValue &value) { return vm_.GetVariable(path, value); }
        bool SetArrayElement(const std::string &path, uint32_t index, const GameValue &value)
        {
            return vm_.SetArrayElement(path, index, value);
        }
        bool GetArrayElement(const std::string &path, uint32_t index, GameValue &value)
        {
            return vm_.GetArrayElement(path, index, value);
        }
        uint32_t ArrayLength(const std::string &path) { return vm_.ArrayLength(path); }
        bool Invoke(const std::string &path, const std::vector<GameValue> &args = {}, GameValue *result = nullptr);

        Vm &Machine() { return vm_; }
        movie::Movie *GetMovie() { return movie_.get(); }

    private:
        using Object = movie::DisplayObject;
        using Clip = movie::MovieClip;
        using TextObject = movie::EditTextObject;

        // MovieClip.beginFill and friends.
        struct Drawing
        {
            std::vector<movie::FillStyle> fills;
            std::vector<movie::LineStyle> lines;
            std::vector<movie::ShapePath> paths;
            int fill = -1, line = -1, group = 0;
            float penX = 0.0f, penY = 0.0f, startX = 0.0f, startY = 0.0f;
            bool open = false;
            bool dirty = false;

            movie::ShapePath &Path();
            void CloseFill();
            void StartFill(const movie::FillStyle &style);
        };

        struct TextState
        {
            std::string autoSize = "none";
            std::string type = "dynamic";
            std::string restrictTo;
            bool restricted = false;
            bool selectable = true;
            bool noTranslate = false;
            int maxChars = 0;
            int caret = 0;
            int selectionBegin = 0, selectionEnd = 0;
        };

        // What the display objects have no room for.
        struct Extra
        {
            std::unique_ptr<Drawing> drawing;
            std::unique_ptr<TextState> text;
            bool hitTestDisable = false;
        };

        struct InputEvent
        {
            enum class Kind : uint8_t
            {
                Move,
                ButtonDown,
                ButtonUp,
                Wheel,
                KeyDown,
                KeyUp,
                Char,
            };
            Kind kind;
            float x = 0.0f, y = 0.0f;
            int code = 0;
            uint32_t character = 0;
        };

        struct PendingLoad
        {
            std::weak_ptr<Object> target;
            std::string path;
            std::string url; // empty: unload
            uint32_t loader = 0;
        };

        struct Drag
        {
            std::weak_ptr<Object> object;
            DragBounds bounds;
            float offsetX = 0.0f, offsetY = 0.0f;
        };

        // --- movies ---
        const movie::MovieDef *FindMovie(const std::string &url);
        const movie::ExternalImageDef *FindImage(const std::string &linkage) const;
        const CodeBlock *BlockOf(const movie::ActionBlock &actions, const movie::MovieDef &movie);
        void QueueImportedInits(Clip *clip, const movie::MovieDef &movie, int depth);
        void ProcessLoads();
        std::shared_ptr<Object> ReplaceClip(Object *target, const movie::MovieDef *with);

        // --- movie::MovieHooks ---
        void OnObjectCreating(Object *object) override;
        void OnObjectCreated(Object *object) override;
        void OnChildRemoved(Clip *parent, Object *child, bool byTimeline) override;
        void OnFrameTags(Clip *clip, int frame) override;
        void OnClipAdvance(Clip *clip) override;

        // --- the tree ---
        static Clip *AsClip(Object *node) { return node ? node->AsClip() : nullptr; }
        void Place(Clip *parent, const std::shared_ptr<Object> &object, const std::string &name, int depth);
        void Forget(Object *object);
        std::string NewName() { return "instance" + std::to_string(++instances_); }

        // --- text ---
        static TextObject *AsText(Object *node);
        TextState &StateOf(Object *text);
        static movie::EditTextDef &OwnDef(TextObject &text);
        void TextChanged(TextObject &text);
        void EditKey(TextObject &text, int code);
        void EditCharacter(TextObject &text, uint32_t character);

        // --- input ---
        void RunInput();
        void TellClips(Object *object, ClipEvent event);
        void UpdateMouse();
        bool IsEnabled(Object *object);
        bool TracksAsMenu(Object *object);
        void QueueButtonEvent(Object *object, ClipEvent event);
        void RepeatRollOver();
        void UpdateDrag();
        movie::Point StageMouse() const; // twips
        Object *Pick(Object *object, const movie::Point &at);
        bool ShapeHit(Object *object, const movie::Point &at);
        bool MeshHit(const movie::ShapeMesh &mesh, const movie::Point &at) const;
        bool ActsAsButton(Object *object);
        void RebuildDrawings();

        // --- Host ---
        Node *Level(int level) override;
        NodeKind KindOf(Node *node) override;
        Node *ParentOf(Node *node) override;
        std::string NameOf(Node *node) override;
        void SetName(Node *node, const std::string &name) override;
        int DepthOf(Node *node) override;
        Node *ChildByName(Node *clip, std::string_view name) override;
        Node *ChildAtDepth(Node *clip, int depth) override;
        std::vector<Node *> Children(Node *clip) override;
        int NextHighestDepth(Node *clip) override;
        std::string LinkageOf(Node *node) override;
        int SwfVersionOf(Node *node) override;
        std::string UrlOf(Node *node) override;
        Node *Attach(Node *parent, const std::string &linkage, const std::string &name, int depth) override;
        Node *CreateEmptyClip(Node *parent, const std::string &name, int depth) override;
        Node *CreateTextField(Node *parent, const std::string &name, int depth, double x, double y, double width,
                              double height) override;
        Node *Duplicate(Node *clip, const std::string &name, int depth) override;
        void Remove(Node *node) override;
        void SwapDepths(Node *node, int depth) override;
        int CurrentFrame(Node *clip) override;
        int TotalFrames(Node *clip) override;
        int FindLabel(Node *clip, std::string_view label) override;
        void Goto(Node *clip, int frame, bool play) override;
        void Play(Node *clip) override;
        void Stop(Node *clip) override;
        void QueueFrameActions(Node *clip, int frame) override;
        movie::Matrix MatrixOf(Node *node) override;
        void SetMatrix(Node *node, const movie::Matrix &m) override;
        movie::Matrix GlobalMatrixOf(Node *node) override;
        movie::ColorTransform ColorOf(Node *node) override;
        void SetColor(Node *node, const movie::ColorTransform &c) override;
        bool VisibleOf(Node *node) override;
        void SetVisible(Node *node, bool visible) override;
        movie::Rect LocalBounds(Node *node) override;
        movie::Rect BoundsIn(Node *node, const movie::Matrix &matrix) override;
        void SetTextExtent(Node *text, double pixels, bool width) override;
        void SetMask(Node *node, Node *mask) override;
        int BlendModeOf(Node *node) override;
        void SetBlendMode(Node *node, int mode) override;
        bool GetFlag(Node *node, std::string_view name, bool &value) override;
        bool SetFlag(Node *node, std::string_view name, bool value) override;
        void DrawClear(Node *clip) override;
        void DrawBeginFill(Node *clip, uint32_t rgb, double alpha) override;
        void DrawBeginGradient(Node *clip, const GradientFormat &gradient) override;
        void DrawEndFill(Node *clip) override;
        void DrawLineStyle(Node *clip, const LineFormat *line) override;
        void DrawMoveTo(Node *clip, double x, double y) override;
        void DrawLineTo(Node *clip, double x, double y) override;
        void DrawCurveTo(Node *clip, double cx, double cy, double x, double y) override;
        TextValue GetText(Node *text, TextProperty property) override;
        bool SetText(Node *text, TextProperty property, const TextValue &value) override;
        TextFormat GetTextFormat(Node *text, int begin, int end) override;
        void SetTextFormat(Node *text, int begin, int end, const TextFormat &format) override;
        TextFormat GetNewTextFormat(Node *text) override;
        void SetNewTextFormat(Node *text, const TextFormat &format) override;
        void ReplaceText(Node *text, int begin, int end, const std::string &with) override;
        void SetImageSubstitutions(Node *text, const std::vector<ImageSubstitution> &images) override;
        movie::Point MouseIn(Node *node) override;
        bool HitTest(Node *node, double stageX, double stageY, bool shape) override;
        void StartDrag(Node *node, const DragBounds &bounds) override;
        void StopDrag() override;
        Node *TopMostAt(double stageX, double stageY) override;
        Node *Focus() override;
        void SetFocus(Node *node) override;
        void GetSelection(Node *text, int &begin, int &end, int &caret) override;
        void SetSelection(Node *text, int begin, int end) override;
        bool ShowCursor(bool show) override;
        void SetCursorType(int type) override;
        bool IsKeyDown(int code) override;
        bool IsKeyToggled(int code) override;
        void LoadMovie(Node *target, const std::string &url, uint32_t loader) override;
        void UnloadMovie(Node *target) override;
        bool BytesLoaded(Node *clip, uint32_t &loaded, uint32_t &total) override;
        bool FindBitmap(const std::string &linkage, int &width, int &height) override;
        StageInfo Stage() override;
        void SetStageScale(const std::string &scaleMode, const std::string &align) override;
        double Milliseconds() override { return clock_; }
        void FsCommand(const std::string &command, const std::string &argument) override;
        bool ExternalCall(const std::string &name, const std::vector<GameValue> &args, GameValue &result) override;
        void Trace(const std::string &text) override;
        void Report(const std::string &text) override;

        Avm1Game &game_;
        std::string folder_;
        std::map<std::string, std::unique_ptr<movie::MovieDef>> movies_; // by lower-case name without folder and extension
        std::set<std::string> loading_;
        std::unordered_map<const uint8_t *, std::unique_ptr<CodeBlock>> blocks_;
        const movie::MovieDef *def_ = nullptr;
        movie::FontLibrary *fonts_ = nullptr;
        movie::Translator *translator_ = nullptr;

        Vm vm_;
        std::unique_ptr<movie::Movie> movie_;
        std::unordered_map<Object *, Extra> extras_;
        std::unordered_map<Clip *, int> initFrames_; // the last frame whose init actions have been queued
        uint32_t instances_ = 0;

        double clock_ = 0.0; // milliseconds
        double frameTime_ = 1.0 / 30.0;
        double pending_ = 0.0;
        uint32_t frames_ = 0;
        bool fresh_ = false;

        std::deque<PendingLoad> loads_;
        std::vector<InputEvent> input_;
        std::set<int> keysDown_, keysToggled_;
        int viewWidth_ = 0, viewHeight_ = 0;
        std::string scaleMode_ = "showAll", align_;
        float mouseX_ = 0.0f, mouseY_ = 0.0f;
        std::weak_ptr<Object> active_, focus_; // active: the object that hears of the mouse
        bool buttonDown_ = false;
        bool buttonWasDown_ = false;
        bool mouseInside_ = false; // whether the mouse was on the active object
        bool cursorShown_ = true;
        Drag drag_;
    };
}
