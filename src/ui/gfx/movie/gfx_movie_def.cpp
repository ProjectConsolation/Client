#include "gfx_movie_def.h"

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include <zlib/zlib.h>

#include "../gfx_host.h"
#include "gfx_stream.h"
#include "gfx_text.h"

namespace gfx::movie
{
    constexpr int MaxSpriteNesting = 1;

    const char *TagName(uint16_t code)
    {
        switch (TagCode(code))
        {
        case TagCode::End: return "End";
        case TagCode::ShowFrame: return "ShowFrame";
        case TagCode::DefineShape: return "DefineShape";
        case TagCode::PlaceObject: return "PlaceObject";
        case TagCode::RemoveObject: return "RemoveObject";
        case TagCode::SetBackgroundColor: return "SetBackgroundColor";
        case TagCode::DefineText: return "DefineText";
        case TagCode::DoAction: return "DoAction";
        case TagCode::DefineShape2: return "DefineShape2";
        case TagCode::PlaceObject2: return "PlaceObject2";
        case TagCode::RemoveObject2: return "RemoveObject2";
        case TagCode::DefineShape3: return "DefineShape3";
        case TagCode::DefineText2: return "DefineText2";
        case TagCode::DefineEditText: return "DefineEditText";
        case TagCode::DefineSprite: return "DefineSprite";
        case TagCode::ProductInfo: return "ProductInfo";
        case TagCode::FrameLabel: return "FrameLabel";
        case TagCode::DefineMorphShape: return "DefineMorphShape";
        case TagCode::ExportAssets: return "ExportAssets";
        case TagCode::ImportAssets: return "ImportAssets";
        case TagCode::DoInitAction: return "DoInitAction";
        case TagCode::EnableDebugger2: return "EnableDebugger2";
        case TagCode::ScriptLimits: return "ScriptLimits";
        case TagCode::DebugID: return "DebugID";
        case TagCode::FileAttributes: return "FileAttributes";
        case TagCode::PlaceObject3: return "PlaceObject3";
        case TagCode::ImportAssets2: return "ImportAssets2";
        case TagCode::DoABC1: return "DoABC1";
        case TagCode::DefineFontAlignZones: return "DefineFontAlignZones";
        case TagCode::CSMTextSettings: return "CSMTextSettings";
        case TagCode::DefineFont3: return "DefineFont3";
        case TagCode::SymbolClass: return "SymbolClass";
        case TagCode::Metadata: return "Metadata";
        case TagCode::DefineScalingGrid: return "DefineScalingGrid";
        case TagCode::DoABC: return "DoABC";
        case TagCode::DefineShape4: return "DefineShape4";
        case TagCode::DefineMorphShape2: return "DefineMorphShape2";
        case TagCode::DefineSceneAndFrameLabelData: return "DefineSceneAndFrameLabelData";
        case TagCode::DefineFontName: return "DefineFontName";
        case TagCode::GFX_ExporterInfo: return "GFX_ExporterInfo";
        case TagCode::GFX_DefineExternalImage: return "GFX_DefineExternalImage";
        case TagCode::GFX_FontTextureInfo: return "GFX_FontTextureInfo";
        case TagCode::GFX_DefineExternalGradient: return "GFX_DefineExternalGradient";
        case TagCode::GFX_DefineGradientMap: return "GFX_DefineGradientMap";
        case TagCode::GFX_DefineCompactedFont: return "GFX_DefineCompactedFont";
        case TagCode::GFX_DefineExternalSound: return "GFX_DefineExternalSound";
        case TagCode::GFX_DefineExternalStreamSound: return "GFX_DefineExternalStreamSound";
        case TagCode::GFX_DefineSubImage: return "GFX_DefineSubImage";
        case TagCode::GFX_DefineExternalImage2: return "GFX_DefineExternalImage2";
        }
        return "Unknown";
    }

    static void ReadGradient(Stream &s, int shapeVersion, bool focal, Gradient &g)
    {
        s.Align();
        g.spread = SpreadMode(s.Ub(2));
        g.interpolation = InterpolationMode(s.Ub(2));
        const int count = int(s.Ub(4));
        g.records.resize(count);
        for (GradientRecord &r : g.records)
        {
            r.ratio = s.U8();
            r.color = shapeVersion >= 3 ? s.ReadRgba() : s.ReadRgb();
        }
        if (focal)
            g.focalPoint = s.Fixed8();
    }

    static bool ReadFillStyle(Stream &s, int shapeVersion, FillStyle &f)
    {
        f.type = FillType(s.U8());
        switch (f.type)
        {
        case FillType::Solid:
            f.color = shapeVersion >= 3 ? s.ReadRgba() : s.ReadRgb();
            return true;
        case FillType::LinearGradient:
        case FillType::RadialGradient:
        case FillType::FocalGradient:
            f.matrix = s.ReadMatrix();
            ReadGradient(s, shapeVersion, f.type == FillType::FocalGradient, f.gradient);
            return true;
        case FillType::RepeatingBitmap:
        case FillType::ClippedBitmap:
        case FillType::RepeatingBitmapHard:
        case FillType::ClippedBitmapHard:
            f.bitmapId = s.U16();
            f.matrix = s.ReadMatrix();
            return true;
        }
        Host_Warning("gfx: unknown fill style type 0x%02X", unsigned(f.type));
        return false;
    }

    static bool ReadFillStyles(Stream &s, int shapeVersion, std::vector<FillStyle> &out)
    {
        int count = s.U8();
        if (count == 0xFF && shapeVersion >= 2)
            count = s.U16();
        for (int i = 0; i < count; i++)
        {
            FillStyle f;
            if (!ReadFillStyle(s, shapeVersion, f))
                return false;
            out.push_back(std::move(f));
        }
        return !s.Overrun();
    }

    static void ReadLineStyle2Flags(Stream &s, LineStyle &l, bool &hasFill)
    {
        s.Align();
        l.startCap = CapStyle(s.Ub(2));
        l.join = JoinStyle(s.Ub(2));
        hasFill = s.Flag();
        l.noHScale = s.Flag();
        l.noVScale = s.Flag();
        l.pixelHinting = s.Flag();
        s.Ub(5);
        l.noClose = s.Flag();
        l.endCap = CapStyle(s.Ub(2));
        if (l.join == JoinStyle::Miter)
            l.miterLimit = s.Fixed8();
    }

    static bool ReadLineStyles(Stream &s, int shapeVersion, std::vector<LineStyle> &out)
    {
        int count = s.U8();
        if (count == 0xFF && shapeVersion >= 2)
            count = s.U16();
        for (int i = 0; i < count; i++)
        {
            LineStyle l;
            l.width = s.U16();
            if (shapeVersion >= 4)
            {
                ReadLineStyle2Flags(s, l, l.hasFill);
                if (l.hasFill)
                {
                    if (!ReadFillStyle(s, shapeVersion, l.fill))
                        return false;
                }
                else
                    l.color = s.ReadRgba();
            }
            else
                l.color = shapeVersion >= 3 ? s.ReadRgba() : s.ReadRgb();
            out.push_back(std::move(l));
        }
        return !s.Overrun();
    }

    bool ParseShapeRecords(Stream &s, int shapeVersion, std::vector<FillStyle> *fills, std::vector<LineStyle> *lines,
                           int fillBase, int lineBase, std::vector<ShapePath> &paths)
    {
        s.Align();
        int fillBits = int(s.Ub(4));
        int lineBits = int(s.Ub(4));

        ShapePath current;
        int group = 0;
        float x = 0.0f, y = 0.0f;

        auto flush = [&]() {
            if (!current.edges.empty())
                paths.push_back(current);
            current.edges.clear();
            current.startX = x;
            current.startY = y;
        };

        for (;;)
        {
            if (s.Overrun())
                return false;
            if (!s.Flag())
            {
                const uint32_t flags = s.Ub(5);
                if (flags == 0)
                    break;
                const bool newStyles = (flags & 0x10) != 0;
                const bool hasLine = (flags & 0x08) != 0;
                const bool hasFill1 = (flags & 0x04) != 0;
                const bool hasFill0 = (flags & 0x02) != 0;
                const bool hasMove = (flags & 0x01) != 0;

                flush();
                if (hasMove)
                {
                    const int bits = int(s.Ub(5));
                    x = float(s.Sb(bits));
                    y = float(s.Sb(bits));
                    current.startX = x;
                    current.startY = y;
                }
                const int fill0 = hasFill0 ? int(s.Ub(fillBits)) : 0;
                const int fill1 = hasFill1 ? int(s.Ub(fillBits)) : 0;
                const int line = hasLine ? int(s.Ub(lineBits)) : 0;

                if (newStyles)
                {
                    if (!fills || !lines || shapeVersion < 2)
                    {
                        Host_Warning("gfx: new style arrays in shape records that cannot have them (version %d)",
                                     shapeVersion);
                        return false;
                    }
                    fillBase = int(fills->size());
                    lineBase = int(lines->size());
                    if (!ReadFillStyles(s, shapeVersion, *fills) || !ReadLineStyles(s, shapeVersion, *lines))
                        return false;
                    s.Align();
                    fillBits = int(s.Ub(4));
                    lineBits = int(s.Ub(4));
                    group++;

                    current.fill0 = current.fill1 = current.line = -1;
                }
                current.group = group;

                if (hasFill0)
                    current.fill0 = fill0 ? fillBase + fill0 - 1 : -1;
                if (hasFill1)
                    current.fill1 = fill1 ? fillBase + fill1 - 1 : -1;
                if (hasLine)
                    current.line = line ? lineBase + line - 1 : -1;
            }
            else
            {
                const bool straight = s.Flag();
                const int bits = int(s.Ub(4)) + 2;
                PathEdge e;
                if (straight)
                {
                    float dx = 0.0f, dy = 0.0f;
                    if (s.Flag())
                    {
                        dx = float(s.Sb(bits));
                        dy = float(s.Sb(bits));
                    }
                    else if (s.Flag())
                        dy = float(s.Sb(bits));
                    else
                        dx = float(s.Sb(bits));
                    x += dx;
                    y += dy;
                }
                else
                {
                    const float cdx = float(s.Sb(bits));
                    const float cdy = float(s.Sb(bits));
                    const float adx = float(s.Sb(bits));
                    const float ady = float(s.Sb(bits));
                    e.curve = true;
                    e.controlX = x + cdx;
                    e.controlY = y + cdy;
                    x = e.controlX + adx;
                    y = e.controlY + ady;
                }
                e.anchorX = x;
                e.anchorY = y;
                current.edges.push_back(e);
            }
        }
        flush();
        s.Align();
        return !s.Overrun();
    }

    bool ParseShapeWithStyles(Stream &s, int shapeVersion, std::vector<FillStyle> &fills, std::vector<LineStyle> &lines,
                              std::vector<ShapePath> &paths)
    {
        const int fillBase = int(fills.size());
        const int lineBase = int(lines.size());
        if (!ReadFillStyles(s, shapeVersion, fills) || !ReadLineStyles(s, shapeVersion, lines))
            return false;
        return ParseShapeRecords(s, shapeVersion, &fills, &lines, fillBase, lineBase, paths);
    }

    std::unique_ptr<MovieDef> MovieDef::Load(const uint8_t *data, size_t size, const char *name,
                                             const Importer &importer)
    {
        if (size < 8)
        {
            Host_Warning("gfx: %s: too small to be a movie (%zu bytes)", name, size);
            return nullptr;
        }
        std::unique_ptr<MovieDef> def(new MovieDef());
        def->name_ = name;
        def->importer_ = importer ? &importer : nullptr;
        std::memcpy(def->magic, data, 3);
        def->version = data[3];
        def->fileLength = uint32_t(data[4]) | (uint32_t(data[5]) << 8) | (uint32_t(data[6]) << 16) |
                          (uint32_t(data[7]) << 24);

        const bool compressed = !std::memcmp(data, "CFX", 3) || !std::memcmp(data, "CWS", 3);
        const bool plain = !std::memcmp(data, "GFX", 3) || !std::memcmp(data, "FWS", 3);
        if (!compressed && !plain)
        {
            Host_Warning("gfx: %s: not a GFX/SWF movie (magic %02X %02X %02X)", name, data[0], data[1], data[2]);
            return nullptr;
        }
        if (compressed)
        {

            if (def->fileLength < 8 || def->fileLength > 512u * 1024 * 1024)
            {
                Host_Warning("gfx: %s: bad uncompressed length %u", name, def->fileLength);
                return nullptr;
            }
            def->file_.resize(def->fileLength);
            std::memcpy(def->file_.data(), data, 8);
            uLongf outLen = uLongf(def->fileLength - 8);
            const int rc = uncompress(def->file_.data() + 8, &outLen, data + 8, uLong(size - 8));
            if (rc != Z_OK && rc != Z_BUF_ERROR)
            {
                Host_Warning("gfx: %s: zlib error %d", name, rc);
                return nullptr;
            }
            def->file_.resize(8 + outLen);
        }
        else
        {
            def->file_.assign(data, data + size);
            if (def->fileLength != size)
                Host_Warning("gfx: %s: header length %u, file is %zu bytes", name, def->fileLength, size);
        }

        Stream s(def->file_.data(), def->file_.size());
        s.Seek(8);
        def->frameRect = s.ReadRect();
        def->frameRate = float(s.U16()) / 256.0f;
        def->frameCount = s.U16();
        def->rootTimeline.frameCount = def->frameCount;
        if (s.Overrun())
        {
            Host_Warning("gfx: %s: truncated header", name);
            return nullptr;
        }
        if (!def->ParseTags(s, def->rootTimeline, 0))
            return nullptr;
        def->importer_ = nullptr;
        def->BindLateBitmaps();
        def->ResolveClassPlacements();

        for (const Symbol &sym : def->exports)
        {
            auto it = def->characters_.find(sym.id);
            if (it != def->characters_.end())
                it->second->exportName = sym.name;
        }
        for (const Symbol &sym : def->symbolClasses)
        {
            if (sym.id == 0)
            {
                def->documentClass = sym.name;
                continue;
            }
            auto it = def->characters_.find(sym.id);
            if (it != def->characters_.end())
                it->second->className = sym.name;
        }
        return def;
    }

    MovieDef::CharacterRef MovieDef::Resolve(uint16_t id) const
    {
        const auto own = characters_.find(id);
        if (own != characters_.end())
            return {own->second.get(), this};
        const auto imported = imported_.find(id);
        return imported != imported_.end() ? imported->second : CharacterRef{};
    }

    const CharacterDef *MovieDef::GetCharacter(uint16_t id) const { return Resolve(id).def; }

    MovieDef::CharacterRef MovieDef::ResolveSymbol(const std::string &symbol) const
    {
        for (const Symbol &sym : exports)
            if (sym.name == symbol)
                return Resolve(sym.id);
        for (const Import &import : imports)
            for (const Symbol &sym : import.symbols)
                if (sym.name == symbol)
                    return Resolve(sym.id);
        return {};
    }

    const ExternalImageDef *MovieDef::GetAtlasImage(uint16_t id) const
    {
        auto it = atlasImages_.find(id);
        if (it != atlasImages_.end())
            return it->second.get();
        return Get<ExternalImageDef>(id, CharacterType::ExternalImage);
    }

    const CharacterDef *MovieDef::FindSymbol(const std::string &symbol) const
    {
        for (const Symbol &sym : symbolClasses)
            if (sym.name == symbol)
                return GetCharacter(sym.id);
        for (const Symbol &sym : exports)
            if (sym.name == symbol)
                return GetCharacter(sym.id);
        return nullptr;
    }

    void MovieDef::WarnOnce(const std::string &key, const char *fmt, ...)
    {
        if (!warned_.insert(key).second)
            return;
        char buffer[1024];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buffer, sizeof(buffer), fmt, ap);
        va_end(ap);
        Host_Warning("gfx: %s: %s", name_.c_str(), buffer);
    }

    void MovieDef::Warn(const char *what, uint16_t code)
    {
        parseErrors++;
        Host_Warning("gfx: %s: %s in tag %s (%u)", name_.c_str(), what, TagName(code), code);
    }

    CharacterDef *MovieDef::AddCharacter(std::unique_ptr<CharacterDef> def, uint16_t code)
    {
        def->tagCode = code;
        const uint16_t id = def->id;
        if (characters_.count(id))
        {
            WarnOnce("dup" + std::to_string(id), "character %u defined twice, keeping the first", id);
            return nullptr;
        }
        CharacterDef *added = def.get();
        characters_[id] = std::move(def);
        return added;
    }

    void MovieDef::BindBitmaps(std::vector<FillStyle> &fills, std::vector<LineStyle> &lines)
    {

        for (FillStyle &f : fills)
            if (IsBitmap(f.type))
                pendingBitmapFills_.push_back(&f);
        for (LineStyle &l : lines)
            if (l.hasFill && IsBitmap(l.fill.type))
                pendingBitmapFills_.push_back(&l.fill);
    }

    void MovieDef::ResolveClassPlacements()
    {
        auto resolve = [this](Timeline &t) {
            for (Frame &f : t.frames)
                for (FrameCommand &cmd : f.commands)
                {
                    PlaceObject &po = cmd.place;
                    if (cmd.kind != FrameCommand::Kind::Place || po.hasCharacter || !po.hasClassName)
                        continue;
                    if (const CharacterDef *c = FindSymbol(po.className))
                    {
                        po.hasCharacter = true;
                        po.characterId = c->id;
                    }
                    else
                        WarnOnce("placeclass:" + po.className,
                                 "PlaceObject3 names class %s, which no SymbolClass symbol has (placed as a code-only class)",
                                 po.className.c_str());
                }
        };
        resolve(rootTimeline);
        for (auto &[id, c] : characters_)
            if (c->type == CharacterType::Sprite)
                resolve(static_cast<SpriteDef *>(c.get())->timeline);
    }

    void MovieDef::BindLateBitmaps()
    {
        std::set<uint16_t> missing;
        for (FillStyle *f : pendingBitmapFills_)
        {
            const CharacterDef *c = GetCharacter(f->bitmapId);
            if (!c || (c->type != CharacterType::ExternalImage && c->type != CharacterType::SubImage))
                c = GetAtlasImage(f->bitmapId);
            if (c)
                f->bitmap = c;
            else if (f->bitmapId != NoBitmapId)
                missing.insert(f->bitmapId);
        }
        pendingBitmapFills_.clear();
        missingBitmapIds.assign(missing.begin(), missing.end());
        if (!missing.empty())
        {
            std::string list;
            for (uint16_t id : missing)
                list += " " + std::to_string(id);
            Host_Warning("gfx: %s: bitmap fills name images the movie does not define (drawn as nothing):%s",
                         name_.c_str(), list.c_str());
        }
    }

    bool MovieDef::ParseTags(Stream &s, Timeline &timeline, int spriteDepth)
    {
        Frame frame;
        while (s.Remaining() >= 2)
        {
            const uint16_t header = s.U16();
            const uint16_t code = header >> 6;
            uint32_t length = header & 0x3F;
            if (length == 0x3F)
                length = s.U32();
            if (s.Overrun() || length > s.Remaining())
            {
                Host_Warning("gfx: %s: tag %s (%u) runs past the end (%u bytes, %zu left)", name_.c_str(),
                             TagName(code), code, length, s.Remaining());
                parseErrors++;
                return false;
            }
            (spriteDepth ? spriteTagCounts : topLevelTagCounts)[code]++;

            const size_t bodyStart = s.Position();
            Stream body(s.Current(), length);
            if (code == uint16_t(TagCode::End))
                break;
            if (code == uint16_t(TagCode::ShowFrame))
            {
                timeline.frames.push_back(std::move(frame));
                frame = Frame();
            }
            else if (code == uint16_t(TagCode::DefineSprite))
            {
                if (spriteDepth >= MaxSpriteNesting)
                    Warn("nested DefineSprite", code);
                else
                    ParseSprite(body, spriteDepth + 1);
            }
            else
                ParseTag(code, body, timeline, frame, spriteDepth);
            s.Seek(bodyStart + length);
        }
        if (!frame.commands.empty())
            WarnOnce("trailing", "commands after the last ShowFrame are dropped");

        while (int(timeline.frames.size()) < timeline.frameCount)
            timeline.frames.emplace_back();
        if (int(timeline.frames.size()) > timeline.frameCount)
            timeline.frameCount = int(timeline.frames.size());
        if (timeline.frameCount == 0)
        {
            timeline.frameCount = 1;
            timeline.frames.resize(1);
        }
        return true;
    }

    void MovieDef::ParseTag(uint16_t code, Stream &s, Timeline &timeline, Frame &frame, int spriteDepth)
    {
        const int frameNumber = int(timeline.frames.size()) + 1;
        switch (TagCode(code))
        {

        case TagCode::DefineShape:
        case TagCode::DefineShape2:
        case TagCode::DefineShape3:
        case TagCode::DefineShape4:
            ParseShape(s, code);
            break;
        case TagCode::DefineMorphShape:
        case TagCode::DefineMorphShape2:
            ParseMorphShape(s, code);
            break;
        case TagCode::DefineEditText:
            ParseEditText(s);
            break;
        case TagCode::DefineFont3:
            ParseFont3(s);
            break;
        case TagCode::GFX_FontTextureInfo:
            ParseFontTexture(s);
            break;
        case TagCode::DefineFontAlignZones:
            ParseFontAlignZones(s);
            break;
        case TagCode::CSMTextSettings:
            ParseCsmTextSettings(s);
            break;
        case TagCode::DefineScalingGrid:
            ParseScalingGrid(s);
            break;
        case TagCode::GFX_DefineExternalImage:
            ParseExternalImage(s);
            break;
        case TagCode::GFX_DefineExternalImage2:
            ParseExternalImage2(s);
            break;
        case TagCode::DefineBitsLossless2:
            ParseLosslessImage(s);
            break;
        case TagCode::DefineText:
        case TagCode::DefineText2:
            ParseStaticText(s, code);
            break;
        case TagCode::ImportAssets:
        case TagCode::ImportAssets2:
            ParseImport(s, code, frame);
            break;
        case TagCode::DoAction:
            frame.actions.push_back({s.Current(), uint32_t(s.Remaining())});
            break;
        case TagCode::DoInitAction:
        {
            InitAction init;
            init.spriteId = s.U16();
            init.code = {s.Current(), uint32_t(s.Remaining())};
            frame.inits.push_back(init);
            break;
        }
        case TagCode::GFX_DefineSubImage:
            ParseSubImage(s);
            break;

        case TagCode::GFX_ExporterInfo:
            ParseExporterInfo(s);
            break;
        case TagCode::FileAttributes:
            fileAttributes = s.U32();
            break;
        case TagCode::Metadata:
            metadata = s.String();
            break;
        case TagCode::DebugID:
            for (uint8_t &b : debugId)
                b = s.U8();
            break;
        case TagCode::SetBackgroundColor:
            backgroundColor = s.ReadRgb();
            break;
        case TagCode::ExportAssets:
            ParseSymbols(s, exports);
            break;
        case TagCode::SymbolClass:
            ParseSymbols(s, symbolClasses);
            break;
        case TagCode::DefineSceneAndFrameLabelData:
            ParseSceneAndFrameLabels(s);
            break;
        case TagCode::DoABC:
        case TagCode::DoABC1:
        {
            AbcBlock block;
            if (code == uint16_t(TagCode::DoABC))
            {
                block.flags = s.U32();
                block.name = s.String();
            }
            block.data = s.Current();
            block.size = s.Remaining();
            abcBlocks.push_back(block);
            break;
        }
        case TagCode::EnableDebugger2:
        case TagCode::ScriptLimits:
        case TagCode::ProductInfo:

            break;

        case TagCode::PlaceObject:
        case TagCode::PlaceObject2:
        case TagCode::PlaceObject3:
        {
            FrameCommand cmd;
            cmd.kind = FrameCommand::Kind::Place;
            const int placeVersion = code == uint16_t(TagCode::PlaceObject)    ? 1
                                     : code == uint16_t(TagCode::PlaceObject2) ? 2
                                                                               : 3;
            if (!ParsePlaceObject(s, placeVersion, version, cmd.place))
                Warn("bad PlaceObject", code);
            else
            {
                if (cmd.place.hasClipActions)
                    WarnOnce("clipactions", "AS2 clip actions ignored (depth %u)", cmd.place.depth);
                frame.commands.push_back(std::move(cmd));
            }
            break;
        }
        case TagCode::RemoveObject:
        case TagCode::RemoveObject2:
        {
            FrameCommand cmd;
            cmd.kind = FrameCommand::Kind::Remove;
            if (code == uint16_t(TagCode::RemoveObject))
                s.U16();
            cmd.place.depth = s.U16();
            frame.commands.push_back(std::move(cmd));
            break;
        }
        case TagCode::FrameLabel:
        {
            FrameLabel label;
            label.name = s.String();
            label.frame = frameNumber;
            timeline.labels.push_back(std::move(label));

            break;
        }

        default:
            unknownTagCounts[code]++;
            WarnOnce("tag" + std::to_string(code), "tag %s (%u) not handled%s", TagName(code), code,
                     spriteDepth ? " (in a sprite)" : "");
            return;
        }
        if (s.Overrun())
            Warn("truncated body", code);
    }

    void MovieDef::ParseShape(Stream &s, uint16_t code)
    {
        auto shape = std::make_unique<ShapeDef>();
        shape->id = s.U16();
        shape->version = code == uint16_t(TagCode::DefineShape)    ? 1
                         : code == uint16_t(TagCode::DefineShape2) ? 2
                         : code == uint16_t(TagCode::DefineShape3) ? 3
                                                                   : 4;
        shape->bounds = s.ReadRect();
        shape->edgeBounds = shape->bounds;
        if (shape->version == 4)
        {
            shape->edgeBounds = s.ReadRect();
            s.Ub(5);
            shape->usesFillWindingRule = s.Flag();
            shape->usesNonScalingStrokes = s.Flag();
            shape->usesScalingStrokes = s.Flag();
        }
        if (!ParseShapeWithStyles(s, shape->version, shape->fillStyles, shape->lineStyles, shape->paths))
            Warn("bad shape records", code);
        ShapeDef *added = shape.get();
        if (AddCharacter(std::move(shape), code))
            BindBitmaps(added->fillStyles, added->lineStyles);
    }

    static bool ReadMorphFillStyle(Stream &s, FillStyle &start, FillStyle &end)
    {
        start.type = end.type = FillType(s.U8());
        switch (start.type)
        {
        case FillType::Solid:
            start.color = s.ReadRgba();
            end.color = s.ReadRgba();
            return true;
        case FillType::LinearGradient:
        case FillType::RadialGradient:
        case FillType::FocalGradient:
        {
            start.matrix = s.ReadMatrix();
            end.matrix = s.ReadMatrix();

            const uint8_t head = s.U8();
            start.gradient.spread = end.gradient.spread = SpreadMode((head >> 6) & 3);
            start.gradient.interpolation = end.gradient.interpolation = InterpolationMode((head >> 4) & 3);
            const int count = head & 0x0F;
            for (int i = 0; i < count; i++)
            {
                GradientRecord a, b;
                a.ratio = s.U8();
                a.color = s.ReadRgba();
                b.ratio = s.U8();
                b.color = s.ReadRgba();
                start.gradient.records.push_back(a);
                end.gradient.records.push_back(b);
            }
            if (start.type == FillType::FocalGradient)
            {
                start.gradient.focalPoint = s.Fixed8();
                end.gradient.focalPoint = s.Fixed8();
            }
            return true;
        }
        case FillType::RepeatingBitmap:
        case FillType::ClippedBitmap:
        case FillType::RepeatingBitmapHard:
        case FillType::ClippedBitmapHard:
            start.bitmapId = end.bitmapId = s.U16();
            start.matrix = s.ReadMatrix();
            end.matrix = s.ReadMatrix();
            return true;
        }
        Host_Warning("gfx: unknown morph fill style type 0x%02X", unsigned(start.type));
        return false;
    }

    void MovieDef::ParseMorphShape(Stream &s, uint16_t code)
    {
        auto morph = std::make_unique<MorphShapeDef>();
        morph->id = s.U16();
        morph->version = code == uint16_t(TagCode::DefineMorphShape) ? 1 : 2;
        morph->startBounds = s.ReadRect();
        morph->endBounds = s.ReadRect();
        morph->startEdgeBounds = morph->startBounds;
        morph->endEdgeBounds = morph->endBounds;
        if (morph->version == 2)
        {
            morph->startEdgeBounds = s.ReadRect();
            morph->endEdgeBounds = s.ReadRect();
            s.Ub(6);
            morph->usesNonScalingStrokes = s.Flag();
            morph->usesScalingStrokes = s.Flag();
        }
        const uint32_t endEdgesOffset = s.U32();
        const size_t endEdgesPos = s.Position() + endEdgesOffset;

        bool ok = true;
        int count = s.U8();
        if (count == 0xFF)
            count = s.U16();
        for (int i = 0; i < count && ok; i++)
        {
            FillStyle a, b;
            ok = ReadMorphFillStyle(s, a, b);
            morph->startFills.push_back(std::move(a));
            morph->endFills.push_back(std::move(b));
        }
        count = s.U8();
        if (count == 0xFF)
            count = s.U16();
        for (int i = 0; i < count && ok; i++)
        {
            LineStyle a, b;
            a.width = s.U16();
            b.width = s.U16();
            if (morph->version == 2)
            {
                bool hasFill = false;
                ReadLineStyle2Flags(s, a, hasFill);
                b.startCap = a.startCap;
                b.endCap = a.endCap;
                b.join = a.join;
                b.miterLimit = a.miterLimit;
                b.noHScale = a.noHScale;
                b.noVScale = a.noVScale;
                b.pixelHinting = a.pixelHinting;
                b.noClose = a.noClose;
                a.hasFill = b.hasFill = hasFill;
                if (hasFill)
                    ok = ReadMorphFillStyle(s, a.fill, b.fill);
                else
                {
                    a.color = s.ReadRgba();
                    b.color = s.ReadRgba();
                }
            }
            else
            {
                a.color = s.ReadRgba();
                b.color = s.ReadRgba();
            }
            morph->startLines.push_back(std::move(a));
            morph->endLines.push_back(std::move(b));
        }

        ok = ok && ParseShapeRecords(s, 3, nullptr, nullptr, 0, 0, morph->startPaths);
        if (ok)
        {
            if (s.Position() != endEdgesPos)
                WarnOnce("morphofs" + std::to_string(morph->id), "morph %u: end edges at %zu, offset says %zu",
                         morph->id, s.Position(), endEdgesPos);
            s.Seek(endEdgesPos);
            ok = ParseShapeRecords(s, 3, nullptr, nullptr, 0, 0, morph->endPaths);
        }
        if (!ok)
            Warn("bad morph shape", code);
        MorphShapeDef *added = morph.get();
        if (AddCharacter(std::move(morph), code))
        {
            BindBitmaps(added->startFills, added->startLines);
            BindBitmaps(added->endFills, added->endLines);
        }
    }

    void MovieDef::ParseSprite(Stream &s, int spriteDepth)
    {
        auto sprite = std::make_unique<SpriteDef>();
        sprite->id = s.U16();
        sprite->timeline.frameCount = s.U16();
        Stream tags(s.Current(), s.Remaining());
        if (!ParseTags(tags, sprite->timeline, spriteDepth))
            Warn("bad sprite tag stream", uint16_t(TagCode::DefineSprite));
        AddCharacter(std::move(sprite), uint16_t(TagCode::DefineSprite));
    }

    void MovieDef::ParseEditText(Stream &s)
    {
        auto text = std::make_unique<EditTextDef>();
        text->id = s.U16();
        text->bounds = s.ReadRect();
        const uint8_t f1 = s.U8();
        const uint8_t f2 = s.U8();
        text->hasText = (f1 & 0x80) != 0;
        text->wordWrap = (f1 & 0x40) != 0;
        text->multiline = (f1 & 0x20) != 0;
        text->password = (f1 & 0x10) != 0;
        text->readOnly = (f1 & 0x08) != 0;
        text->hasTextColor = (f1 & 0x04) != 0;
        text->hasMaxLength = (f1 & 0x02) != 0;
        text->hasFont = (f1 & 0x01) != 0;
        text->hasFontClass = (f2 & 0x80) != 0;
        text->autoSize = (f2 & 0x40) != 0;
        text->hasLayout = (f2 & 0x20) != 0;
        text->noSelect = (f2 & 0x10) != 0;
        text->border = (f2 & 0x08) != 0;
        text->wasStatic = (f2 & 0x04) != 0;
        text->html = (f2 & 0x02) != 0;
        text->useOutlines = (f2 & 0x01) != 0;
        if (text->hasFont)
            text->fontId = s.U16();
        if (text->hasFontClass)
            text->fontClass = s.String();
        if (text->hasFont || text->hasFontClass)
            text->fontHeight = s.U16();
        if (text->hasTextColor)
            text->textColor = s.ReadRgba();
        if (text->hasMaxLength)
            text->maxLength = s.U16();
        if (text->hasLayout)
        {
            text->align = TextAlign(s.U8());
            text->leftMargin = s.U16();
            text->rightMargin = s.U16();
            text->indent = s.U16();
            text->leading = s.S16();
        }
        text->variableName = s.String();
        if (text->hasText)
            text->initialText = s.String();
        if (s.Overrun())
            Warn("truncated", uint16_t(TagCode::DefineEditText));
        AddCharacter(std::move(text), uint16_t(TagCode::DefineEditText));
    }

    void MovieDef::ParseFont3(Stream &s)
    {
        auto font = std::make_unique<FontDef>();
        font->id = s.U16();
        const uint8_t flags = s.U8();
        font->hasLayout = (flags & 0x80) != 0;
        font->shiftJis = (flags & 0x40) != 0;
        font->smallText = (flags & 0x20) != 0;
        font->ansi = (flags & 0x10) != 0;
        font->wideOffsets = (flags & 0x08) != 0;
        font->wideCodes = (flags & 0x04) != 0;
        font->italic = (flags & 0x02) != 0;
        font->bold = (flags & 0x01) != 0;
        font->language = s.U8();
        const uint8_t nameLength = s.U8();
        for (int i = 0; i < nameLength; i++)
        {
            const char c = char(s.U8());
            if (c)
                font->name.push_back(c);
        }
        const int glyphCount = s.U16();
        const size_t tableStart = s.Position();
        const auto readOffset = [&] { return font->wideOffsets ? s.U32() : uint32_t(s.U16()); };
        std::vector<uint32_t> offsets;
        // A font without outlines has a single zero where the glyphs' offsets would be. The first glyph can never be
        // at zero otherwise, because that is where this table is.
        if (glyphCount)
            offsets.push_back(readOffset());
        const bool stripped = glyphCount && offsets[0] == 0;
        while (!stripped && int(offsets.size()) < glyphCount)
            offsets.push_back(readOffset());
        const uint32_t codeTableOffset = glyphCount ? readOffset() : 0;

        font->glyphs.resize(glyphCount);
        bool ok = true;
        for (int i = 0; i < glyphCount && ok && !stripped; i++)
        {
            s.Seek(tableStart + offsets[i]);
            ok = ParseShapeRecords(s, 1, nullptr, nullptr, 0, 0, font->glyphs[i].paths);
        }
        if (glyphCount)
            s.Seek(tableStart + codeTableOffset);
        for (FontGlyph &g : font->glyphs)
            g.code = font->wideCodes ? s.U16() : s.U8();
        if (font->hasLayout)
        {
            font->ascent = s.S16();
            font->descent = s.S16();
            font->leading = s.S16();
            for (FontGlyph &g : font->glyphs)
                g.advance = s.S16();
            for (FontGlyph &g : font->glyphs)
                g.bounds = s.ReadRect();
            const int kerningCount = s.U16();
            for (int i = 0; i < kerningCount; i++)
            {
                FontDef::Kerning k;
                k.code1 = font->wideCodes ? s.U16() : s.U8();
                k.code2 = font->wideCodes ? s.U16() : s.U8();
                k.adjustment = s.S16();
                font->kerning.push_back(k);
            }
        }
        if (!ok || s.Overrun())
            Warn("bad font", uint16_t(TagCode::DefineFont3));
        AddCharacter(std::move(font), uint16_t(TagCode::DefineFont3));
    }

    // Pictures of glyphs for one or more of the fonts that came before.
    void MovieDef::ParseFontTexture(Stream &s)
    {
        s.U32(); // texture id
        s.U16(); // format
        FontTexture texture;
        texture.fileName = s.LengthString();
        texture.width = s.U16();
        texture.height = s.U16();
        s.U8(); // padding around each glyph, in pixels
        // The size is that of a box of 1536 units, for an em of 1024.
        texture.glyphSize = float(s.U16()) * 1024.0f / 1536.0f;
        std::vector<FontGlyph> pictures(s.U16());
        for (FontGlyph &g : pictures)
        {
            g.uv.xMin = s.Float32();
            g.uv.yMin = s.Float32();
            g.uv.xMax = s.Float32();
            g.uv.yMax = s.Float32();
            g.uvOrigin.x = s.Float32();
            g.uvOrigin.y = s.Float32();
        }
        const int fontCount = s.U16();
        for (int f = 0; f < fontCount && !s.Overrun(); f++)
        {
            const uint16_t fontId = s.U16();
            const auto it = characters_.find(fontId);
            FontDef *font = it != characters_.end() && it->second->type == CharacterType::Font
                                ? static_cast<FontDef *>(it->second.get())
                                : nullptr;
            if (!font)
                WarnOnce("glyphfont" + std::to_string(fontId), "glyph texture %s is for font %u, which is missing",
                         texture.fileName.c_str(), fontId);
            else
                font->textures.push_back(texture);
            const int count = s.U16();
            for (int i = 0; i < count; i++)
            {
                const uint16_t glyph = s.U16(), picture = s.U16();
                if (!font || glyph >= font->glyphs.size() || picture >= pictures.size())
                    continue;
                font->glyphs[glyph].texture = int(font->textures.size()) - 1;
                font->glyphs[glyph].uv = pictures[picture].uv;
                font->glyphs[glyph].uvOrigin = pictures[picture].uvOrigin;
            }
        }
    }

    static float HalfToFloat(uint16_t h)
    {
        const int sign = (h >> 15) & 1;
        const int exponent = (h >> 10) & 0x1F;
        const int mantissa = h & 0x3FF;
        float v;
        if (exponent == 0)
            v = std::ldexp(float(mantissa), -24);
        else if (exponent == 31)
            v = mantissa ? NAN : INFINITY;
        else
            v = std::ldexp(float(mantissa | 0x400), exponent - 25);
        return sign ? -v : v;
    }

    void MovieDef::ParseFontAlignZones(Stream &s)
    {
        const uint16_t fontId = s.U16();
        auto it = characters_.find(fontId);
        if (it == characters_.end() || it->second->type != CharacterType::Font)
        {
            Warn("align zones for a missing font", uint16_t(TagCode::DefineFontAlignZones));
            return;
        }
        FontDef &font = static_cast<FontDef &>(*it->second);
        font.hasAlignZones = true;
        font.csmTableHint = uint8_t(s.U8() >> 6);
        font.alignZones.resize(font.glyphs.size());
        for (auto &zones : font.alignZones)
        {
            const int count = s.U8();
            zones.resize(1);
            float values[2][2] = {};
            for (int i = 0; i < count; i++)
            {
                const float coord = HalfToFloat(s.U16());
                const float range = HalfToFloat(s.U16());
                if (i < 2)
                {
                    values[i][0] = coord;
                    values[i][1] = range;
                }
            }
            const uint8_t mask = s.U8();
            zones[0].left = values[0][0];
            zones[0].width = values[0][1];
            zones[0].bottom = values[1][0];
            zones[0].height = values[1][1];
            zones[0].hasX = (mask & 0x01) != 0;
            zones[0].hasY = (mask & 0x02) != 0;
        }
    }

    void MovieDef::ParseCsmTextSettings(Stream &s)
    {
        const uint16_t id = s.U16();
        CsmTextSettings csm;
        csm.present = true;
        s.Align();
        csm.useFlashType = uint8_t(s.Ub(2));
        csm.gridFit = uint8_t(s.Ub(3));
        s.Ub(3);
        csm.thickness = s.Float32();
        csm.sharpness = s.Float32();
        s.U8();
        auto it = characters_.find(id);
        if (it != characters_.end() && it->second->type == CharacterType::EditText)
            static_cast<EditTextDef &>(*it->second).csm = csm;
        else
            WarnOnce("csm" + std::to_string(id), "CSMTextSettings for %u, which is not an edit text: ignored", id);
    }

    void MovieDef::ParseScalingGrid(Stream &s)
    {
        const uint16_t id = s.U16();
        const Rect grid = s.ReadRect();
        auto it = characters_.find(id);
        if (it == characters_.end())
        {
            Warn("scaling grid for a missing character", uint16_t(TagCode::DefineScalingGrid));
            return;
        }
        it->second->hasScalingGrid = true;
        it->second->scalingGrid = grid;
    }

    void MovieDef::ParseImport(Stream &s, uint16_t code, Frame &frame)
    {
        Import import;
        import.url = s.String();
        if (code == uint16_t(TagCode::ImportAssets2))
            s.U16(); // version and digest, both unused
        ParseSymbols(s, import.symbols);

        // Scaleform never opens gfxfontlib: what is imported from it are names for the font library to resolve.
        std::string file = import.url.substr(import.url.find_last_of("/\\") + 1);
        std::transform(file.begin(), file.end(), file.begin(), [](char c) { return char(tolower(uint8_t(c))); });
        if (importer_ && file == "gfxfontlib.swf")
        {
            for (const Symbol &sym : import.symbols)
            {
                auto font = std::make_unique<FontDef>();
                font->id = sym.id;
                font->name = sym.name;
                AddCharacter(std::move(font), code);
            }
            return;
        }
        import.movie = importer_ ? (*importer_)(import.url) : nullptr;
        if (!import.movie)
            Host_Warning("gfx: %s: cannot import from %s", name_.c_str(), import.url.c_str());
        else
        {
            for (const Symbol &sym : import.symbols)
            {
                const CharacterRef ref = import.movie->ResolveSymbol(sym.name);
                if (ref.def)
                    imported_[sym.id] = ref;
                else
                    WarnOnce("import" + sym.name, "resource '%s' is not exported from movie '%s'", sym.name.c_str(),
                             import.url.c_str());
            }
            InitAction init;
            init.import = int(imports.size());
            frame.inits.push_back(init);
        }
        imports.push_back(std::move(import));
    }

    // Static text becomes a shape: its glyphs' outlines, scaled and coloured.
    void MovieDef::ParseStaticText(Stream &s, uint16_t code)
    {
        auto shape = std::make_unique<ShapeDef>();
        shape->id = s.U16();
        shape->version = 3;
        shape->bounds = shape->edgeBounds = s.ReadRect();
        const Matrix place = s.ReadMatrix();
        s.Align();
        const int glyphBits = s.U8(), advanceBits = s.U8();
        const FontDef *font = nullptr;
        float x = 0.0f, y = 0.0f, scale = 0.0f;
        int group = 0;
        while (!s.Overrun())
        {
            const uint8_t flags = s.U8();
            if (!flags)
                break;
            if (flags & 0x08)
            {
                const uint16_t fontId = s.U16();
                font = Get<FontDef>(fontId, CharacterType::Font);
                if (!font)
                    WarnOnce("textfont" + std::to_string(fontId), "static text %u uses font %u, which is missing",
                             shape->id, fontId);
            }
            if (flags & 0x04 || shape->fillStyles.empty())
            {
                FillStyle fill;
                if (flags & 0x04)
                    fill.color = code == uint16_t(TagCode::DefineText2) ? s.ReadRgba() : s.ReadRgb();
                shape->fillStyles.push_back(fill);
            }
            if (flags & 0x01)
                x = float(s.S16());
            if (flags & 0x02)
                y = float(s.S16());
            if (flags & 0x08)
                scale = float(s.U16()) / FontEmUnits;
            const int count = s.U8();
            if (font && (font->glyphs.empty() || font->glyphs[0].texture >= 0))
                WarnOnce("textoutline" + std::to_string(shape->id),
                         "static text %u uses font %s, which has no outlines: not drawn", shape->id, font->name.c_str());
            for (int i = 0; i < count; i++)
            {
                const uint32_t index = s.Ub(glyphBits);
                const float advance = float(s.Sb(advanceBits));
                if (font && index < font->glyphs.size())
                {
                    const Matrix glyph = place * Matrix{scale, 0.0f, 0.0f, scale, x, y};
                    group++;
                    for (ShapePath path : font->glyphs[index].paths)
                    {
                        const int fill = int(shape->fillStyles.size()) - 1;
                        path.fill0 = path.fill0 >= 0 ? fill : -1;
                        path.fill1 = path.fill1 >= 0 ? fill : -1;
                        path.line = -1;
                        path.group = group;
                        const Point start = glyph.Apply({path.startX, path.startY});
                        path.startX = start.x;
                        path.startY = start.y;
                        for (PathEdge &e : path.edges)
                        {
                            const Point control = glyph.Apply({e.controlX, e.controlY});
                            const Point anchor = glyph.Apply({e.anchorX, e.anchorY});
                            e.controlX = control.x;
                            e.controlY = control.y;
                            e.anchorX = anchor.x;
                            e.anchorY = anchor.y;
                        }
                        shape->paths.push_back(std::move(path));
                    }
                }
                x += advance;
            }
            s.Align();
        }
        AddCharacter(std::move(shape), code);
    }

    void MovieDef::ParseExternalImage(Stream &s)
    {
        auto image = std::make_unique<ExternalImageDef>();
        image->id = s.U16();
        image->bitmapFormat = s.U16();
        image->targetWidth = s.U16();
        image->targetHeight = s.U16();
        image->imageExportName = s.LengthString();
        image->fileName = s.LengthString();
        AddCharacter(std::move(image), uint16_t(TagCode::GFX_DefineExternalImage));
    }

    void MovieDef::ParseExternalImage2(Stream &s)
    {
        auto image = std::make_unique<ExternalImageDef>();
        image->id = s.U16();
        image->imageKind = s.U16();
        image->bitmapFormat = s.U16();
        image->targetWidth = s.U16();
        image->targetHeight = s.U16();
        image->imageExportName = s.LengthString();
        image->fileName = s.LengthString();
        if (s.Remaining())
            WarnOnce("ext2tail", "DefineExternalImage2 %u: %zu unexpected trailing bytes", image->id, s.Remaining());
        if (image->imageKind != 0 && image->imageKind != 9)
            WarnOnce("ext2kind" + std::to_string(image->imageKind), "DefineExternalImage2: unseen image kind %u",
                     image->imageKind);
        if (image->imageKind == 9)
        {

            image->tagCode = uint16_t(TagCode::GFX_DefineExternalImage2);
            const uint16_t id = image->id;
            if (atlasImages_.count(id))
                WarnOnce("dupatlas" + std::to_string(id), "atlas image %u defined twice, keeping the first", id);
            else
                atlasImages_[id] = std::move(image);
            return;
        }
        AddCharacter(std::move(image), uint16_t(TagCode::GFX_DefineExternalImage2));
    }

    static std::map<std::string, EmbeddedImage> &EmbeddedImages()
    {
        static std::map<std::string, EmbeddedImage> images;
        return images;
    }

    const EmbeddedImage *FindEmbeddedImage(const std::string &name)
    {
        const auto found = EmbeddedImages().find(name);
        return found == EmbeddedImages().end() ? nullptr : &found->second;
    }

    // The stock movies have none. Those of the Client mod carry the pictures of the gamepad's buttons.
    void MovieDef::ParseLosslessImage(Stream &s)
    {
        auto image = std::make_unique<ExternalImageDef>();
        image->id = s.U16();
        const uint8_t format = s.U8();
        image->targetWidth = s.U16();
        image->targetHeight = s.U16();
        image->fileName = "embedded:" + name_ + "#" + std::to_string(image->id);
        if (format != 5)
        {
            WarnOnce("lossless" + std::to_string(format), "DefineBitsLossless2: format %u is not known", format);
            return;
        }
        EmbeddedImage picture;
        picture.width = image->targetWidth;
        picture.height = image->targetHeight;
        std::vector<uint8_t> bytes((size_t)picture.width * picture.height * 4);
        uLongf size = uLongf(bytes.size());
        if (uncompress(bytes.data(), &size, s.Current(), uLong(s.Remaining())) != Z_OK || size != bytes.size())
        {
            Warn("bad picture", uint16_t(TagCode::DefineBitsLossless2));
            return;
        }
        s.Seek(s.Position() + s.Remaining());
        picture.pixels.reserve(bytes.size() / 4);
        for (size_t i = 0; i < bytes.size(); i += 4)
        {
            const uint32_t alpha = bytes[i];
            uint32_t pixel = alpha;
            for (size_t c = 1; c < 4; ++c)
                pixel = pixel << 8 | (alpha ? std::min<uint32_t>(bytes[i + c] * 255u / alpha, 255u) : 0u);
            picture.pixels.push_back(pixel);
        }
        EmbeddedImages()[image->fileName] = std::move(picture);
        AddCharacter(std::move(image), uint16_t(TagCode::DefineBitsLossless2));
    }

    void MovieDef::ParseSubImage(Stream &s)
    {
        auto sub = std::make_unique<SubImageDef>();
        sub->id = s.U16();
        sub->imageId = s.U16();
        sub->x1 = s.U16();
        sub->y1 = s.U16();
        sub->x2 = s.U16();
        sub->y2 = s.U16();

        const ExternalImageDef *atlas = GetAtlasImage(sub->imageId);
        sub->atlas = atlas;
        if (!atlas)
            WarnOnce("subimg" + std::to_string(sub->id), "sub-image %u: atlas %u is not an external image", sub->id,
                     sub->imageId);
        AddCharacter(std::move(sub), uint16_t(TagCode::GFX_DefineSubImage));
    }

    void MovieDef::ParseExporterInfo(Stream &s)
    {
        ExporterInfo &info = exporterInfo;
        info.present = true;
        info.version = s.U16();
        if (info.version >= 0x010A)
            info.flags = s.U32();
        info.bitmapFormat = s.U16();
        info.prefix = s.LengthString();
        info.swfName = s.LengthString();
        info.extra.assign(s.Current(), s.Current() + s.Remaining());
    }

    void MovieDef::ParseSymbols(Stream &s, std::vector<Symbol> &out)
    {
        const int count = s.U16();
        for (int i = 0; i < count && !s.Overrun(); i++)
        {
            Symbol sym;
            sym.id = s.U16();
            sym.name = s.String();
            out.push_back(std::move(sym));
        }
    }

    void MovieDef::ParseSceneAndFrameLabels(Stream &s)
    {
        const uint32_t sceneCount = s.EncodedU32();
        for (uint32_t i = 0; i < sceneCount && !s.Overrun(); i++)
        {
            Scene scene;
            scene.frame = int(s.EncodedU32()) + 1;
            scene.name = s.String();
            scenes.push_back(std::move(scene));
        }
        const uint32_t labelCount = s.EncodedU32();
        for (uint32_t i = 0; i < labelCount && !s.Overrun(); i++)
        {
            FrameLabel label;
            label.frame = int(s.EncodedU32()) + 1;
            label.name = s.String();

            if (!rootTimeline.FindLabel(label.name))
                rootTimeline.labels.push_back(std::move(label));
        }
    }

    static bool ReadFilter(Stream &s, FilterData &f)
    {
        f.type = s.U8();
        switch (f.type)
        {
        case FilterData::DropShadow:
            f.color = s.ReadRgba();
            f.blurX = s.Fixed16();
            f.blurY = s.Fixed16();
            f.angle = s.Fixed16();
            f.distance = s.Fixed16();
            f.strength = s.Fixed8();
            f.innerShadow = s.Flag();
            f.knockout = s.Flag();
            f.compositeSource = s.Flag();
            f.passes = int(s.Ub(5));
            return true;
        case FilterData::Blur:
            f.blurX = s.Fixed16();
            f.blurY = s.Fixed16();
            f.passes = int(s.Ub(5));
            s.Ub(3);
            return true;
        case FilterData::Glow:
            f.color = s.ReadRgba();
            f.blurX = s.Fixed16();
            f.blurY = s.Fixed16();
            f.strength = s.Fixed8();
            f.innerShadow = s.Flag();
            f.knockout = s.Flag();
            f.compositeSource = s.Flag();
            f.passes = int(s.Ub(5));
            return true;
        case FilterData::Bevel:
            f.color = s.ReadRgba();
            f.highlightColor = s.ReadRgba();
            f.blurX = s.Fixed16();
            f.blurY = s.Fixed16();
            f.angle = s.Fixed16();
            f.distance = s.Fixed16();
            f.strength = s.Fixed8();
            f.innerShadow = s.Flag();
            f.knockout = s.Flag();
            f.compositeSource = s.Flag();
            f.onTop = s.Flag();
            f.passes = int(s.Ub(4));
            return true;
        case FilterData::GradientGlow:
        case FilterData::GradientBevel:
        {
            const int count = s.U8();
            f.gradient.resize(count);
            for (GradientRecord &r : f.gradient)
                r.color = s.ReadRgba();
            for (GradientRecord &r : f.gradient)
                r.ratio = s.U8();
            f.blurX = s.Fixed16();
            f.blurY = s.Fixed16();
            f.angle = s.Fixed16();
            f.distance = s.Fixed16();
            f.strength = s.Fixed8();
            f.innerShadow = s.Flag();
            f.knockout = s.Flag();
            f.compositeSource = s.Flag();
            f.onTop = s.Flag();
            f.passes = int(s.Ub(4));
            return true;
        }
        case FilterData::Convolution:
        {
            f.matrixX = s.U8();
            f.matrixY = s.U8();
            f.divisor = s.Float32();
            f.bias = s.Float32();
            f.convolution.resize(size_t(f.matrixX) * f.matrixY);
            for (float &v : f.convolution)
                v = s.Float32();
            f.color = s.ReadRgba();
            s.Ub(6);
            f.clamp = s.Flag();
            f.preserveAlpha = s.Flag();
            return true;
        }
        case FilterData::ColorMatrix:
            for (float &v : f.colorMatrix)
                v = s.Float32();
            return true;
        }
        Host_Warning("gfx: unknown filter type %u", f.type);
        return false;
    }

    bool MovieDef::ParsePlaceObject(Stream &s, int version, int swfVersion, PlaceObject &po)
    {
        po.version = version;
        if (version == 1)
        {
            po.hasCharacter = true;
            po.characterId = s.U16();
            po.depth = s.U16();
            po.hasMatrix = true;
            po.matrix = s.ReadMatrix();
            if (s.Remaining())
            {
                po.hasCxform = true;
                po.cxform = s.ReadCxform(false);
            }
            return !s.Overrun();
        }
        const uint8_t f1 = s.U8();
        const uint8_t f2 = version >= 3 ? s.U8() : 0;
        po.hasClipActions = (f1 & 0x80) != 0;
        po.hasClipDepth = (f1 & 0x40) != 0;
        po.hasName = (f1 & 0x20) != 0;
        po.hasRatio = (f1 & 0x10) != 0;
        po.hasCxform = (f1 & 0x08) != 0;
        po.hasMatrix = (f1 & 0x04) != 0;
        po.hasCharacter = (f1 & 0x02) != 0;
        po.move = (f1 & 0x01) != 0;

        po.hasBackgroundColor = swfVersion >= 11 && (f2 & 0x40) != 0;
        po.hasVisible = swfVersion >= 11 && (f2 & 0x20) != 0;
        po.hasImage = (f2 & 0x10) != 0;
        po.hasClassName = (f2 & 0x08) != 0;
        po.hasCacheAsBitmap = (f2 & 0x04) != 0;
        po.hasBlendMode = (f2 & 0x02) != 0;
        po.hasFilters = (f2 & 0x01) != 0;

        po.depth = s.U16();

        if (po.hasClassName)
            po.className = s.String();
        if (po.hasCharacter)
            po.characterId = s.U16();
        if (po.hasMatrix)
            po.matrix = s.ReadMatrix();
        if (po.hasCxform)
            po.cxform = s.ReadCxform(true);
        if (po.hasRatio)
            po.ratio = s.U16();
        if (po.hasName)
            po.name = s.String();
        if (po.hasClipDepth)
            po.clipDepth = s.U16();
        if (po.hasFilters)
        {
            const int count = s.U8();
            for (int i = 0; i < count; i++)
            {
                FilterData f;
                if (!ReadFilter(s, f))
                    return false;
                po.filters.push_back(std::move(f));
            }
        }
        if (po.hasBlendMode)
        {
            const uint8_t mode = s.U8();
            po.blendMode = mode <= 1 ? BlendMode::Normal : BlendMode(std::min<uint8_t>(mode, 14));
        }
        if (po.hasCacheAsBitmap)
            po.cacheAsBitmap = s.U8() != 0;
        if (po.hasVisible)
            po.visible = s.U8() != 0;
        if (po.hasBackgroundColor)
            po.backgroundColor = s.ReadRgba();

        return !s.Overrun();
    }
}
