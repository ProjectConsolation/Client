#include "avm1_player.h"

#include <algorithm>
#include <cmath>

#include "../gfx_host.h"

namespace gfx::avm1
{
    // The timeline's depths start here for scripts; depth 0 is the first one that is the scripts' own.
    constexpr int ScriptDepthBase = 16384;

    Player::Player(Avm1Game &game) : game_(game), vm_(static_cast<Host &>(*this)) {}

    Player::~Player() { movie_.reset(); }

    // ---------------------------------------------------------------------- movies

    // "scaleform/CmMainMenu.swf" -> "cmmainmenu". Movies name each other in every mix of cases, and as .swf.
    static std::string MovieKey(const std::string &url)
    {
        const size_t slash = url.find_last_of("/\\");
        std::string key = ToLower(slash == std::string::npos ? url : url.substr(slash + 1));
        const size_t dot = key.rfind('.');
        if (dot != std::string::npos)
            key.resize(dot);
        return key;
    }

    const movie::MovieDef *Player::FindMovie(const std::string &url)
    {
        const std::string key = MovieKey(url);
        const auto known = movies_.find(key);
        if (known != movies_.end())
            return known->second.get();
        if (!loading_.insert(key).second)
        {
            Host_Warning("gfx: %s imports itself, directly or through another movie", key.c_str());
            return nullptr;
        }
        std::unique_ptr<movie::MovieDef> def;
        for (const char *extension : {".gfx", ".swf"})
        {
            const std::string path = folder_ + key + extension;
            const uint8_t *data = nullptr;
            size_t size = 0;
            if (!Host_ReadFile(path.c_str(), &data, &size))
                continue;
            def = movie::MovieDef::Load(data, size, path.c_str(),
                                        [this](const std::string &from) { return FindMovie(from); });
            Host_FreeFile(data);
            break;
        }
        loading_.erase(key);
        return movies_.emplace(key, std::move(def)).first->second.get();
    }

    const CodeBlock *Player::BlockOf(const movie::ActionBlock &actions, const movie::MovieDef &movie)
    {
        std::unique_ptr<CodeBlock> &block = blocks_[actions.data];
        if (!block)
        {
            block = std::make_unique<CodeBlock>();
            block->data = actions.data;
            block->size = actions.size;
            block->movie = movie.Name().c_str();
            block->version = uint8_t(movie.version);
        }
        return block.get();
    }

    void Player::SetFontLibrary(movie::FontLibrary *fonts)
    {
        fonts_ = fonts;
        if (movie_)
            movie_->fonts = fonts;
    }

    void Player::SetTranslator(movie::Translator *translator)
    {
        translator_ = translator;
        if (movie_)
            movie_->translator = translator;
    }

    bool Player::Load(const std::string &name)
    {
        if (movie_)
        {
            Host_Warning("gfx: %s: this player already has a movie", name.c_str());
            return false;
        }
        const size_t slash = name.find_last_of("/\\");
        folder_ = slash == std::string::npos ? std::string() : name.substr(0, slash + 1);
        def_ = FindMovie(name);
        if (!def_)
        {
            Host_Warning("gfx: cannot load %s", name.c_str());
            return false;
        }
        frameTime_ = def_->frameRate > 0.0f ? 1.0 / double(def_->frameRate) : 1.0 / 30.0;
        movie_ = std::make_unique<movie::Movie>(*def_, static_cast<movie::MovieHooks *>(this), false);
        movie_->runsAvm1 = true;
        movie_->fonts = fonts_;
        movie_->translator = translator_;
        if (!viewWidth_ || !viewHeight_)
        {
            viewWidth_ = int(def_->frameRect.Width() / movie::TwipsPerPixel);
            viewHeight_ = int(def_->frameRect.Height() / movie::TwipsPerPixel);
        }
        movie_->ConstructRoot();
        fresh_ = true;
        return true;
    }

    bool Player::Invoke(const std::string &path, const std::vector<GameValue> &args, GameValue *result)
    {
        if (vm_.Invoke(path, args, result))
            return true;
        vm_.Report("invoke:" + path, "Can't find method '%s' to invoke", path.c_str());
        return false;
    }

    // ---------------------------------------------------------------------- frames

    // jb_mp_s: 0x1004C2E0
    double Player::Advance(double seconds, int catchUp)
    {
        if (!movie_)
            return 0.0;
        seconds = std::max(0.0, seconds);
        clock_ += seconds * 1000.0;
        if (fresh_)
        {
            fresh_ = false;
            vm_.RunQueue();
            ProcessLoads();
        }
        const double timer = vm_.RunTimers(clock_, frameTime_ * 1000.0) / 1000.0;
        RunInput();
        pending_ += seconds;
        if (pending_ < frameTime_)
        {
            vm_.RunQueue();
            ProcessLoads();
        }
        for (int left = std::max(0, catchUp); pending_ >= frameTime_; left--)
        {
            // What is left after the last frame stays for the next call; only without catching up it is dropped.
            pending_ = catchUp > 0 ? pending_ - frameTime_ : std::fmod(pending_, frameTime_);
            movie_->AdvanceClips();
            vm_.RunQueue();
            ProcessLoads();
            frames_++;
            if (left <= 0)
                break;
        }
        UpdateDrag();
        UpdateMouse();
        RebuildDrawings();
        vm_.CollectGarbage();
        return std::min(frameTime_ - pending_, timer);
    }

    void Player::OnFrameTags(Clip *clip, int frame)
    {
        const movie::Timeline &timeline = clip->GetTimeline();
        const movie::MovieDef &source = clip->Source();
        if (&timeline == &source.rootTimeline)
        {
            int &done = initFrames_[clip];
            for (; done < frame && done < int(timeline.frames.size()); done++)
            {
                for (const movie::InitAction &init : timeline.frames[size_t(done)].inits)
                {
                    if (init.import < 0)
                        vm_.QueueActions(clip, BlockOf(init.code, source), Priority::Init);
                    else if (const movie::MovieDef *from = source.imports[size_t(init.import)].movie)
                        QueueImportedInits(clip, *from, 0);
                }
            }
        }
        QueueFrameActions(clip, frame);
    }

    void Player::QueueImportedInits(Clip *clip, const movie::MovieDef &movie, int depth)
    {
        if (depth > 16)
            return;
        for (const movie::Frame &frame : movie.rootTimeline.frames)
        {
            for (const movie::InitAction &init : frame.inits)
            {
                if (init.import < 0)
                    vm_.QueueActions(clip, BlockOf(init.code, movie), Priority::ImportedInit);
                else if (const movie::MovieDef *from = movie.imports[size_t(init.import)].movie;
                         from && from != &clip->Source())
                    QueueImportedInits(clip, *from, depth + 1);
            }
        }
    }

    void Player::QueueFrameActions(Node *node, int frame)
    {
        Clip *clip = AsClip(node);
        const std::vector<movie::Frame> &frames = clip->GetTimeline().frames;
        if (frame < 1 || frame > int(frames.size()))
            return;
        for (const movie::ActionBlock &actions : frames[size_t(frame) - 1].actions)
            vm_.QueueActions(clip, BlockOf(actions, clip->Source()), Priority::Frame);
    }

    void Player::OnClipAdvance(Clip *clip) { vm_.QueueEvent(clip, ClipEvent::EnterFrame); }

    void Player::OnObjectCreating(Object *object)
    {
        const bool text = object->kind == movie::DisplayKind::EditText;
        if ((text || object->AsClip()) && object->name.empty())
            object->name = NewName();
        if (text)
        {
            const movie::EditTextDef &def = static_cast<TextObject *>(object)->Def();
            TextState &state = StateOf(object);
            state.autoSize = def.autoSize ? "left" : "none";
            state.type = def.readOnly ? "dynamic" : "input";
            state.selectable = !def.noSelect;
            state.maxChars = def.hasMaxLength ? def.maxLength : 0;
            static_cast<TextObject *>(object)->editable = !def.readOnly;
            TextChanged(static_cast<TextObject &>(*object));
        }
        else if (object->AsClip() && object->def)
            vm_.QueueConstruct(object, object->def->exportName);
    }

    void Player::OnObjectCreated(Object *object)
    {
        if (!object->AsClip())
            return;
        vm_.QueueEvent(object, ClipEvent::Load, Priority::Load);
        vm_.ReleaseLoadEvents();
    }

    // Everything under a removed object goes with it.
    void Player::Forget(Object *object)
    {
        if (Clip *clip = object->AsClip())
        {
            for (const std::shared_ptr<Object> &child : clip->Children())
                Forget(child.get());
            initFrames_.erase(clip);
        }
        for (std::weak_ptr<Object> *held : {&active_, &focus_, &drag_.object})
            if (held->lock().get() == object)
                held->reset();
        vm_.NodeRemoved(object);
        extras_.erase(object);
    }

    void Player::OnChildRemoved(Clip *, Object *child, bool) { Forget(child); }

    // ---------------------------------------------------------------------- loading

    void Player::LoadMovie(Node *target, const std::string &url, uint32_t loader)
    {
        loads_.push_back({target->weak_from_this(), vm_.PathOf(target), url, loader});
    }

    void Player::UnloadMovie(Node *target) { loads_.push_back({target->weak_from_this(), vm_.PathOf(target), {}, 0}); }

    // jb_mp_s: 0x1004A7B0
    void Player::ProcessLoads()
    {
        // With the loads that these ones cause. The limit is only for movies that load themselves for ever.
        constexpr int LoadLimit = 256;
        for (int count = 0; !loads_.empty() && count < LoadLimit; count++)
        {
            const PendingLoad load = std::move(loads_.front());
            loads_.pop_front();
            std::shared_ptr<Object> target = load.target.lock();
            Object *now = target && (target->parent || target.get() == movie_->Root()) ? target.get()
                                                                                      : vm_.FindNode(load.path);
            if (!AsClip(now))
                continue; // the clip is gone
            if (now == movie_->Root())
            {
                vm_.Report("loadlevel", "loading a movie into _level0 is not supported (%s)", load.url.c_str());
                continue;
            }
            const movie::MovieDef *with = nullptr;
            if (load.url.rfind("img://", 0) == 0 || load.url.rfind("imgps://", 0) == 0)
                vm_.Report("loadimage", "loading an image as a movie is not supported (%s)", load.url.c_str());
            else if (!load.url.empty())
            {
                with = FindMovie(load.url);
                if (!with)
                    vm_.Report("load:" + load.url, "Error loading URL \"%s\"", load.url.c_str());
            }
            const std::shared_ptr<Object> made = ReplaceClip(now, with);
            // jb_mp_s: 0x1005B540, 0x10049820. The constructors and the actions of the first frame run before the loader
            // hears of anything.
            vm_.RunQueue();
            if (!load.loader || !made->parent)
                continue;
            if (with)
                vm_.MovieLoaded(load.loader, made.get(), with->fileLength);
            else if (!load.url.empty())
                vm_.MovieFailed(load.loader, made.get(), "URLNotFound");
        }
    }

    // The new content takes the old clip's place, name and looks. Scripts keep their references, which are paths.
    std::shared_ptr<movie::DisplayObject> Player::ReplaceClip(Object *target, const movie::MovieDef *with)
    {
        Clip *parent = target->parent;
        const std::shared_ptr<Clip> made = with ? movie_->NewMovieRoot(*with) : movie_->NewCodeClassClip({});
        if (!with)
            made->source = target->source;
        made->name = target->name;
        made->matrix = target->matrix;
        made->cxform = target->cxform;
        made->visible = target->visible;
        made->clipDepth = target->clipDepth;
        made->blendMode = target->blendMode;
        made->placedByTimeline = target->placedByTimeline;
        made->placed = target->placed;
        made->placeFrame = target->placeFrame;
        made->scriptOwnsTransform = target->scriptOwnsTransform;
        const int depth = target->depth;
        parent->RemoveChild(target);
        parent->AddChild(made, depth);
        made->Construct();
        OnObjectCreated(made.get());
        return made;
    }

    bool Player::BytesLoaded(Node *node, uint32_t &loaded, uint32_t &total)
    {
        const Clip *clip = AsClip(node);
        const bool whole = &clip->GetTimeline() == &clip->Source().rootTimeline;
        loaded = total = whole ? clip->Source().fileLength : 0;
        return whole;
    }

    const movie::ExternalImageDef *Player::FindImage(const std::string &linkage) const
    {
        for (const auto &[key, def] : movies_)
        {
            const movie::CharacterDef *found = def ? def->ResolveSymbol(linkage).def : nullptr;
            if (found && found->type == movie::CharacterType::ExternalImage)
                return static_cast<const movie::ExternalImageDef *>(found);
        }
        return nullptr;
    }

    bool Player::FindBitmap(const std::string &linkage, int &width, int &height)
    {
        const movie::ExternalImageDef *image = FindImage(linkage);
        if (!image)
            return false;
        width = image->targetWidth;
        height = image->targetHeight;
        game_.ImageSize(image->imageExportName, width, height);
        return true;
    }

    // ---------------------------------------------------------------------- the tree

    Node *Player::Level(int level) { return level == 0 && movie_ ? movie_->Root() : nullptr; }

    NodeKind Player::KindOf(Node *node)
    {
        return node->kind == movie::DisplayKind::MovieClip  ? NodeKind::Clip
               : node->kind == movie::DisplayKind::EditText ? NodeKind::Text
                                                            : NodeKind::Other;
    }

    Node *Player::ParentOf(Node *node) { return node->parent; }
    std::string Player::NameOf(Node *node) { return node->name; }
    void Player::SetName(Node *node, const std::string &name) { node->name = name; }
    int Player::DepthOf(Node *node) { return node->depth - ScriptDepthBase; }

    Node *Player::ChildByName(Node *node, std::string_view name)
    {
        for (const std::shared_ptr<Object> &child : AsClip(node)->Children())
            if (child->name == name && KindOf(child.get()) != NodeKind::Other)
                return child.get();
        return nullptr;
    }

    Node *Player::ChildAtDepth(Node *node, int depth) { return AsClip(node)->ChildAtDepth(depth + ScriptDepthBase); }

    std::vector<Node *> Player::Children(Node *node)
    {
        std::vector<Node *> out;
        for (const std::shared_ptr<Object> &child : AsClip(node)->Children())
            out.push_back(child.get());
        return out;
    }

    int Player::NextHighestDepth(Node *node)
    {
        int next = 0;
        for (const std::shared_ptr<Object> &child : AsClip(node)->Children())
            next = std::max(next, DepthOf(child.get()) + 1);
        return next;
    }

    std::string Player::LinkageOf(Node *node) { return node->def ? node->def->exportName : std::string(); }
    int Player::SwfVersionOf(Node *node) { return node->Source().version; }
    std::string Player::UrlOf(Node *node) { return node->Source().Name(); }

    void Player::Place(Clip *parent, const std::shared_ptr<Object> &object, const std::string &name, int depth)
    {
        const int raw = depth + ScriptDepthBase;
        if (Object *taken = parent->ChildAtDepth(raw))
            parent->RemoveChild(taken);
        object->name = name;
        OnObjectCreating(object.get());
        parent->AddChild(object, raw);
        if (Clip *clip = object->AsClip())
            clip->Construct();
        OnObjectCreated(object.get());
    }

    Node *Player::Attach(Node *parent, const std::string &linkage, const std::string &name, int depth)
    {
        movie::MovieDef::CharacterRef ref = parent->Source().ResolveSymbol(linkage);
        if (!ref.def)
            ref = def_->ResolveSymbol(linkage);
        std::shared_ptr<Object> object = ref.def ? movie_->NewObject(ref.def, ref.movie == def_ ? nullptr : ref.movie)
                                                 : nullptr;
        if (!object)
        {
            vm_.Report("attach:" + linkage, "attachMovie: \"%s\" is not exported from %s", linkage.c_str(),
                       parent->Source().Name().c_str());
            return nullptr;
        }
        Place(AsClip(parent), object, name, depth);
        return object.get();
    }

    Node *Player::CreateEmptyClip(Node *parent, const std::string &name, int depth)
    {
        const std::shared_ptr<Clip> clip = movie_->NewCodeClassClip({});
        clip->source = parent->source; // attachMovie on it finds the parent's symbols
        Place(AsClip(parent), clip, name, depth);
        return clip.get();
    }

    Node *Player::Duplicate(Node *node, const std::string &name, int depth)
    {
        Clip *from = AsClip(node);
        if (!from || !from->parent)
            return nullptr;
        std::shared_ptr<Object> copy;
        if (from->def)
            copy = movie_->NewObject(from->def, from->source);
        else if (&from->GetTimeline() == &from->Source().rootTimeline)
            copy = movie_->NewMovieRoot(from->Source());
        else
        {
            copy = movie_->NewCodeClassClip({});
            copy->source = from->source;
        }
        copy->matrix = from->matrix;
        copy->cxform = from->cxform;
        copy->visible = from->visible;
        copy->clipDepth = from->clipDepth;
        copy->blendMode = from->blendMode;
        copy->filters = from->filters;
        copy->graphics = from->graphics;
        Place(from->parent, copy, name, depth);
        return copy.get();
    }

    void Player::Remove(Node *node)
    {
        if (node->parent)
            node->parent->RemoveChild(node);
    }

    void Player::SwapDepths(Node *node, int depth)
    {
        Clip *parent = node->parent;
        const int raw = depth + ScriptDepthBase, old = node->depth;
        if (!parent || raw == old || raw < 0)
            return;
        Object *other = parent->ChildAtDepth(raw);
        // A script that moves an object takes it from the timeline.
        const auto move = [&](Object *object, int to) {
            object->depth = to;
            object->placedByTimeline = false;
            size_t index = 0;
            for (const std::shared_ptr<Object> &child : parent->Children())
                index += child.get() != object && child->depth < to;
            parent->MoveChild(object, index);
        };
        if (other)
            other->depth = old;
        move(node, raw);
        if (other)
            move(other, old);
    }

    // ---------------------------------------------------------------------- the timeline

    int Player::CurrentFrame(Node *clip) { return AsClip(clip)->CurrentFrame(); }
    int Player::TotalFrames(Node *clip) { return AsClip(clip)->TotalFrames(); }

    int Player::FindLabel(Node *clip, std::string_view label)
    {
        return AsClip(clip)->GetTimeline().FindLabel(std::string(label));
    }

    void Player::Goto(Node *node, int frame, bool play)
    {
        Clip *clip = AsClip(node);
        if (play)
            clip->GotoAndPlay(frame);
        else
            clip->GotoAndStop(frame);
        vm_.ReleaseLoadEvents();
    }

    void Player::Play(Node *clip) { AsClip(clip)->Play(); }
    void Player::Stop(Node *clip) { AsClip(clip)->Stop(); }

    // ---------------------------------------------------------------------- appearance

    movie::Matrix Player::MatrixOf(Node *node) { return node->matrix; }
    void Player::SetMatrix(Node *node, const movie::Matrix &m) { node->SetMatrixFromScript(m); }
    movie::Matrix Player::GlobalMatrixOf(Node *node) { return node->GlobalMatrix(); }
    movie::ColorTransform Player::ColorOf(Node *node) { return node->cxform; }
    void Player::SetColor(Node *node, const movie::ColorTransform &c) { node->SetColorTransformFromScript(c); }
    bool Player::VisibleOf(Node *node) { return node->visible; }
    void Player::SetVisible(Node *node, bool visible) { node->visible = visible; }

    movie::Rect Player::LocalBounds(Node *node)
    {
        RebuildDrawings();
        return node->LocalBounds();
    }

    movie::Rect Player::BoundsIn(Node *node, const movie::Matrix &matrix)
    {
        RebuildDrawings();
        const movie::Rect box = node->BoundsIn(matrix);
        return box.IsEmpty() ? movie::Rect{0.0f, 0.0f, 0.0f, 0.0f} : box;
    }

    void Player::SetMask(Node *node, Node *mask)
    {
        if (const std::shared_ptr<Object> old = node->scriptMask.lock())
            old->maskUsers--;
        node->scriptMask.reset();
        if (mask)
        {
            node->scriptMask = mask->weak_from_this();
            mask->maskUsers++;
        }
    }

    int Player::BlendModeOf(Node *node) { return int(node->blendMode); }
    void Player::SetBlendMode(Node *node, int mode) { node->blendMode = movie::BlendMode(mode); }

    bool Player::GetFlag(Node *node, std::string_view name, bool &value)
    {
        if (name == "cacheAsBitmap")
            value = node->cacheAsBitmap;
        else if (name == "topmostLevel" && vm_.gfxExtensions)
            value = node->topmost;
        else if (name == "hitTestDisable" && vm_.gfxExtensions)
        {
            const auto it = extras_.find(node);
            value = it != extras_.end() && it->second.hitTestDisable;
        }
        else
            return false;
        return true;
    }

    bool Player::SetFlag(Node *node, std::string_view name, bool value)
    {
        if (name == "cacheAsBitmap")
            node->cacheAsBitmap = value;
        else if (name == "topmostLevel" && vm_.gfxExtensions)
            node->topmost = value;
        else if (name == "hitTestDisable" && vm_.gfxExtensions)
            extras_[node].hitTestDisable = value;
        else
            return false;
        return true;
    }

    void Player::SetViewport(int width, int height)
    {
        if (width == viewWidth_ && height == viewHeight_)
            return;
        viewWidth_ = width;
        viewHeight_ = height;
        if (movie_ && scaleMode_ == "noScale")
            vm_.StageResized();
    }

    StageInfo Player::Stage()
    {
        StageInfo info;
        const bool noScale = scaleMode_ == "noScale";
        info.width = noScale || !def_ ? viewWidth_ : def_->frameRect.Width() / movie::TwipsPerPixel;
        info.height = noScale || !def_ ? viewHeight_ : def_->frameRect.Height() / movie::TwipsPerPixel;
        info.scaleMode = scaleMode_;
        info.align = align_;
        return info;
    }

    void Player::SetStageScale(const std::string &scaleMode, const std::string &align)
    {
        for (const char *mode : {"showAll", "noScale", "exactFit", "noBorder"})
            if (ToLower(scaleMode) == ToLower(mode))
                scaleMode_ = mode;
        align_ = ToUpper(align);
    }

    movie::Matrix Player::ViewMatrix() const
    {
        const float width = def_ ? def_->frameRect.Width() / movie::TwipsPerPixel : 1.0f;
        const float height = def_ ? def_->frameRect.Height() / movie::TwipsPerPixel : 1.0f;
        const float viewWidth = float(viewWidth_), viewHeight = float(viewHeight_);
        float sx = viewWidth / std::max(1.0f, width), sy = viewHeight / std::max(1.0f, height);
        if (scaleMode_ == "showAll")
            sx = sy = std::min(sx, sy);
        else if (scaleMode_ == "noBorder")
            sx = sy = std::max(sx, sy);
        else if (scaleMode_ == "noScale")
            sx = sy = 1.0f;
        const auto has = [this](char c) { return align_.find(c) != std::string::npos; };
        const float freeX = viewWidth - width * sx, freeY = viewHeight - height * sy;
        const float x = has('L') ? 0.0f : has('R') ? freeX : freeX * 0.5f;
        const float y = has('T') ? 0.0f : has('B') ? freeY : freeY * 0.5f;
        return {sx, 0.0f, 0.0f, sy, std::floor(x), std::floor(y)};
    }

    static void CollectTopmost(movie::DisplayObject &object, std::vector<movie::DisplayObject *> &out)
    {
        if (!object.visible)
            return;
        if (object.topmost)
            out.push_back(&object);
        else if (movie::MovieClip *clip = object.AsClip())
            for (const std::shared_ptr<movie::DisplayObject> &child : clip->Children())
                CollectTopmost(*child, out);
    }

    void Player::Display(movie::Renderer &renderer, const movie::Matrix &view)
    {
        if (!movie_)
            return;
        const movie::Matrix twips = view * movie::Matrix::Scale(1.0f / movie::TwipsPerPixel, 1.0f / movie::TwipsPerPixel);
        renderer.BeginDisplay(def_->backgroundColor);
        movie_->DrawObject(renderer, *movie_->Root(), twips);
        std::vector<Object *> topmost;
        CollectTopmost(*movie_->Root(), topmost);
        for (Object *object : topmost)
            movie_->DrawTopmost(renderer, *object, twips);
        renderer.EndDisplay();
    }

    // ---------------------------------------------------------------------- input

    void Player::MouseMove(float x, float y) { input_.push_back({InputEvent::Kind::Move, x, y}); }
    void Player::MouseDown(int button) { input_.push_back({InputEvent::Kind::ButtonDown, 0, 0, button}); }
    void Player::MouseUp(int button) { input_.push_back({InputEvent::Kind::ButtonUp, 0, 0, button}); }
    void Player::MouseWheel(int delta) { input_.push_back({InputEvent::Kind::Wheel, 0, 0, delta}); }
    void Player::KeyDown(int code, uint32_t c) { input_.push_back({InputEvent::Kind::KeyDown, 0, 0, code, c}); }
    void Player::KeyUp(int code, uint32_t c) { input_.push_back({InputEvent::Kind::KeyUp, 0, 0, code, c}); }
    void Player::Char(uint32_t c) { input_.push_back({InputEvent::Kind::Char, 0, 0, 0, c}); }

    void Player::RunInput()
    {
        const std::vector<InputEvent> events = std::move(input_);
        input_.clear();
        for (const InputEvent &e : events)
        {
            switch (e.kind)
            {
            case InputEvent::Kind::Move:
                if (e.x == mouseX_ && e.y == mouseY_)
                    break;
                mouseX_ = e.x;
                mouseY_ = e.y;
                UpdateDrag();
                TellClips(movie_->Root(), ClipEvent::MouseMove);
                vm_.MouseMove();
                UpdateMouse();
                // The handlers have to know the new place before a button that comes behind it.
                vm_.RunQueue();
                RepeatRollOver();
                vm_.RunQueue();
                break;
            case InputEvent::Kind::ButtonDown:
            {
                if (e.code == 0)
                    TellClips(movie_->Root(), ClipEvent::MouseDown);
                vm_.MouseDown(e.code);
                if (e.code != 0)
                    break;
                const movie::Point at = StageMouse();
                TextObject *text = AsText(Pick(movie_->Root(), at));
                if (text && (StateOf(text).type == "input" || StateOf(text).selectable))
                    SetFocus(text);
                else if (AsText(focus_.lock().get()))
                    SetFocus(nullptr);
                buttonDown_ = true;
                UpdateMouse();
                break;
            }
            case InputEvent::Kind::ButtonUp:
                if (e.code == 0)
                    TellClips(movie_->Root(), ClipEvent::MouseUp);
                vm_.MouseUp(e.code);
                if (e.code != 0)
                    break;
                buttonDown_ = false;
                UpdateMouse();
                break;
            case InputEvent::Kind::Wheel:
            {
                const movie::Point at = StageMouse();
                vm_.MouseWheel(e.code, TopMostAt(at.x, at.y));
                break;
            }
            case InputEvent::Kind::KeyDown:
                if (keysDown_.insert(e.code).second && !keysToggled_.erase(e.code))
                    keysToggled_.insert(e.code);
                if (TextObject *text = AsText(focus_.lock().get()); text && StateOf(text).type == "input")
                    EditKey(*text, e.code);
                vm_.KeyDown(e.code, e.character);
                break;
            case InputEvent::Kind::KeyUp:
                keysDown_.erase(e.code);
                vm_.KeyUp(e.code, e.character);
                break;
            case InputEvent::Kind::Char:
                if (TextObject *text = AsText(focus_.lock().get()); text && StateOf(text).type == "input")
                    EditCharacter(*text, e.character);
                break;
            }
        }
    }

    // jb_mp_s: 0x10059E60, 0x100DBD00. The children first, from the top down; what cannot be seen hears nothing.
    void Player::TellClips(Object *object, ClipEvent event)
    {
        Clip *clip = object->AsClip();
        if (!clip || !clip->visible)
            return;
        const std::vector<std::shared_ptr<Object>> children = clip->Children();
        for (size_t i = children.size(); i-- > 0;)
            TellClips(children[i].get(), event);
        vm_.QueueEvent(clip, event);
    }

    bool Player::IsEnabled(Object *object)
    {
        const Value enabled = vm_.Get(vm_.ObjectOf(object), "enabled");
        return enabled.IsUndefined() || vm_.ToBoolean(enabled);
    }

    bool Player::TracksAsMenu(Object *object)
    {
        return object->AsClip() && vm_.ToBoolean(vm_.Get(vm_.ObjectOf(object), "trackAsMenu"));
    }

    // jb_mp_s: 0x1005C140. An event that a clip has no handler for goes to its parent. A disabled clip stops it.
    void Player::QueueButtonEvent(Object *object, ClipEvent event)
    {
        for (; object && object->AsClip() && IsEnabled(object); object = object->parent)
            if (vm_.QueueEvent(object, event))
                return;
    }

    // jb_mp_s: 0x1006CFC0
    void Player::UpdateMouse()
    {
        Object *const topmost = Pick(movie_->Root(), StageMouse());
        std::shared_ptr<Object> active = active_.lock();
        const auto activate = [&](Object *object) {
            active = object ? object->shared_from_this() : nullptr;
        };

        if (buttonWasDown_)
        {
            if (mouseInside_ ? topmost != active.get() : topmost == active.get())
            {
                QueueButtonEvent(active.get(), mouseInside_ ? ClipEvent::DragOut : ClipEvent::DragOver);
                mouseInside_ = !mouseInside_;
            }
            if ((!active || TracksAsMenu(active.get())) && topmost && topmost != active.get() && TracksAsMenu(topmost))
            {
                activate(topmost);
                QueueButtonEvent(active.get(), ClipEvent::DragOver);
                mouseInside_ = true;
            }
            if (!buttonDown_)
            {
                buttonWasDown_ = false;
                if (active && mouseInside_)
                    QueueButtonEvent(active.get(), ClipEvent::Release);
                else if (active)
                {
                    if (!TracksAsMenu(active.get()))
                        QueueButtonEvent(active.get(), ClipEvent::ReleaseOutside);
                    activate(nullptr);
                }
            }
        }
        if (!buttonWasDown_)
        {
            if (topmost != active.get())
            {
                QueueButtonEvent(active.get(), ClipEvent::RollOut);
                activate(topmost);
                QueueButtonEvent(active.get(), ClipEvent::RollOver);
                mouseInside_ = true;
            }
            if (buttonDown_)
            {
                QueueButtonEvent(active.get(), ClipEvent::Press);
                buttonWasDown_ = true;
                mouseInside_ = true;
            }
        }
        active_ = active;
    }

    // SUQOS: DEVIATION - an entry of a menu ignores the mouse while the menu still opens, and would not hear of it again
    // until the mouse has left it. So it is told once more when the mouse moves on it and its menu has not noticed.
    void Player::RepeatRollOver()
    {
        const std::shared_ptr<Object> over = active_.lock();
        if (!over || buttonDown_ || !IsEnabled(over.get()))
            return;
        const Value menu = vm_.Get(vm_.ObjectOf(over.get()), "selectMenu");
        if (menu.IsObject() && !vm_.ToBoolean(vm_.Get(menu.o, "_isMouseOver")))
            vm_.QueueEvent(over.get(), ClipEvent::RollOver);
    }

    movie::Point Player::StageMouse() const
    {
        const movie::Matrix view = ViewMatrix();
        return {(mouseX_ - view.tx) / view.a * movie::TwipsPerPixel, (mouseY_ - view.ty) / view.d * movie::TwipsPerPixel};
    }

    movie::Point Player::MouseIn(Node *node) { return node->GlobalMatrix().Inverse().Apply(StageMouse()); }

    // jb_mp_s: 0x10062560. A disabled one still covers what is behind it.
    bool Player::ActsAsButton(Object *object)
    {
        avm1::Object *script = vm_.ObjectOf(object);
        for (const ClipEvent event : {ClipEvent::Press, ClipEvent::Release, ClipEvent::ReleaseOutside, ClipEvent::RollOver,
                                      ClipEvent::RollOut, ClipEvent::DragOver, ClipEvent::DragOut})
            if (vm_.Get(script, EventName(event)).IsObject())
                return true;
        return false;
    }

    // jb_mp_s: 0x100589F0. The object the mouse is on: the outermost clip with button handlers, or a text field that takes the mouse.
    movie::DisplayObject *Player::Pick(Object *object, const movie::Point &at)
    {
        if (!object->visible)
            return nullptr;
        const auto extra = extras_.find(object);
        if (extra != extras_.end() && extra->second.hitTestDisable)
            return nullptr;
        if (const std::shared_ptr<Object> mask = object->scriptMask.lock(); mask && !ShapeHit(mask.get(), at))
            return nullptr;
        if (AsText(object))
        {
            const TextState &state = StateOf(object);
            return (state.selectable || state.type == "input") && ShapeHit(object, at) ? object : nullptr;
        }
        Clip *clip = object->AsClip();
        if (!clip)
            return nullptr;
        if (ActsAsButton(clip))
            return ShapeHit(clip, at) ? clip : nullptr;
        const std::vector<std::shared_ptr<Object>> &children = clip->Children();
        for (size_t i = children.size(); i-- > 0;)
        {
            Object *child = children[i].get();
            if (child->clipDepth > 0)
                continue;
            bool masked = false;
            for (const std::shared_ptr<Object> &mask : children)
                if (mask->clipDepth >= child->depth && mask->depth < child->depth && !ShapeHit(mask.get(), at))
                    masked = true;
            if (masked)
                continue;
            if (Object *found = Pick(child, at))
                return found;
        }
        return nullptr;
    }

    bool Player::MeshHit(const movie::ShapeMesh &mesh, const movie::Point &at) const
    {
        for (const movie::MeshBatch &batch : mesh.batches)
        {
            for (size_t i = 0; i + 2 < batch.triangles.size(); i += 3)
            {
                const movie::MeshVertex &a = batch.triangles[i], &b = batch.triangles[i + 1], &c = batch.triangles[i + 2];
                const float ab = (b.x - a.x) * (at.y - a.y) - (b.y - a.y) * (at.x - a.x);
                const float bc = (c.x - b.x) * (at.y - b.y) - (c.y - b.y) * (at.x - b.x);
                const float ca = (a.x - c.x) * (at.y - c.y) - (a.y - c.y) * (at.x - c.x);
                if ((ab >= 0 && bc >= 0 && ca >= 0) || (ab <= 0 && bc <= 0 && ca <= 0))
                    return true;
            }
        }
        return false;
    }

    bool Player::ShapeHit(Object *object, const movie::Point &at)
    {
        const movie::Point local = object->GlobalMatrix().Inverse().Apply(at);
        if (object->graphics && MeshHit(*object->graphics, local))
            return true;
        switch (object->kind)
        {
        case movie::DisplayKind::Shape:
            return object->def &&
                   MeshHit(movie_->GetShapeMesh(*static_cast<const movie::ShapeDef *>(object->def)), local);
        case movie::DisplayKind::MorphShape:
            return MeshHit(movie_->GetMorphMesh(*static_cast<const movie::MorphShapeDef *>(object->def), object->ratio),
                           local);
        case movie::DisplayKind::MovieClip:
        {
            // What a mask hides is not there for the mouse either.
            const std::vector<std::shared_ptr<Object>> &children = object->AsClip()->Children();
            const auto isMasked = [&](const Object &child) {
                if (const std::shared_ptr<Object> mask = child.scriptMask.lock(); mask && !ShapeHit(mask.get(), at))
                    return true;
                for (const std::shared_ptr<Object> &mask : children)
                    if (mask->clipDepth >= child.depth && mask->depth < child.depth && !ShapeHit(mask.get(), at))
                        return true;
                return false;
            };
            for (const std::shared_ptr<Object> &child : children)
                if (child->visible && !child->clipDepth && !child->maskUsers && ShapeHit(child.get(), at)
                    && !isMasked(*child))
                    return true;
            return false;
        }
        default:
        {
            const movie::Rect box = object->LocalBounds();
            return local.x >= box.xMin && local.x < box.xMax && local.y >= box.yMin && local.y < box.yMax;
        }
        }
    }

    bool Player::HitTest(Node *node, double x, double y, bool shape)
    {
        RebuildDrawings();
        const movie::Point at{float(x), float(y)};
        if (shape)
            return ShapeHit(node, at);
        const movie::Rect box = node->GlobalMatrix().ApplyRect(node->LocalBounds());
        return at.x >= box.xMin && at.x < box.xMax && at.y >= box.yMin && at.y < box.yMax;
    }

    Node *Player::TopMostAt(double x, double y) { return Pick(movie_->Root(), {float(x), float(y)}); }

    void Player::StartDrag(Node *node, const DragBounds &bounds)
    {
        drag_ = {};
        drag_.object = node->weak_from_this();
        drag_.bounds = bounds;
        if (!bounds.lockCenter && node->parent)
        {
            const movie::Point at = MouseIn(node->parent);
            drag_.offsetX = node->matrix.tx - at.x;
            drag_.offsetY = node->matrix.ty - at.y;
        }
        UpdateDrag();
    }

    void Player::StopDrag() { drag_ = {}; }

    // jb_mp_s: 0x100BE570
    void Player::UpdateDrag()
    {
        const std::shared_ptr<Object> object = drag_.object.lock();
        if (!object || !object->parent)
            return;
        const movie::Point at = MouseIn(object->parent);
        movie::Matrix m = object->matrix;
        m.tx = at.x + drag_.offsetX;
        m.ty = at.y + drag_.offsetY;
        const DragBounds &b = drag_.bounds;
        if (b.bounded)
        {
            m.tx = float(std::clamp(double(m.tx), std::min(b.left, b.right), std::max(b.left, b.right)));
            m.ty = float(std::clamp(double(m.ty), std::min(b.top, b.bottom), std::max(b.top, b.bottom)));
        }
        // It moves like _x and _y do, in whole twips.
        m.tx = std::floor(m.tx);
        m.ty = std::floor(m.ty);
        object->SetMatrixFromScript(m);
    }

    Node *Player::Focus() { return focus_.lock().get(); }

    void Player::SetFocus(Node *node)
    {
        const std::shared_ptr<Object> was = focus_.lock();
        if (was.get() == node)
            return;
        if (TextObject *text = AsText(was.get()))
            text->caretOn = text->selectionActive = false;
        focus_.reset();
        if (node)
            focus_ = node->weak_from_this();
        if (TextObject *text = AsText(node))
            text->caretOn = text->selectionActive = StateOf(text).type == "input";
        vm_.FocusChanged(was.get(), node);
    }

    bool Player::ShowCursor(bool show)
    {
        const bool was = cursorShown_;
        cursorShown_ = show;
        game_.ShowCursor(show);
        return was;
    }

    void Player::SetCursorType(int type) { game_.SetCursorType(type); }
    bool Player::IsKeyDown(int code) { return code == 1 ? buttonDown_ : keysDown_.count(code) != 0; }
    bool Player::IsKeyToggled(int code) { return keysToggled_.count(code) != 0; }

    // ---------------------------------------------------------------------- the game

    void Player::FsCommand(const std::string &command, const std::string &argument)
    {
        game_.FsCommand(*this, command, argument);
    }

    bool Player::ExternalCall(const std::string &name, const std::vector<GameValue> &args, GameValue &result)
    {
        return game_.ExternalCall(*this, name, args, result);
    }

    void Player::Trace(const std::string &text) { game_.Trace(*this, text); }

    void Player::Report(const std::string &text)
    {
        Host_Warning("gfx: %s: %s", def_ ? def_->Name().c_str() : "movie", text.c_str());
    }
}
