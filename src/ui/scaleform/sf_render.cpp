// Draws the movies with Direct3D 9: the base's renderer (src/ui/gfx/gfx_render_d3d.cpp) on the QoS device.
//
// The main thread records a movie into a list, which is the "player" of the render command RC_DRAW_SCALEFORM. The
// render thread plays the list at the command's place.
// SUQOS: DEVIATION - Scaleform's renderer (GRendererD3D9Impl) draws straight from the movie on the render thread and
// makes smooth edges with a strip of blended triangles (EdgeAA). Here a multisampled target does that.

#include "sf_render.h"

#include "sf_glyph_cache.h"
#include "ui/gfx/movie/gfx_text.h"

#include "gfx_d3d/r_cinematic.h"
#include "gfx_d3d/r_rendercmds.h"
#include "ui/gfx/gfx_render_d3d_shaders.h"

#include "database/zone/zone_registry.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace qos::sf
{
using gfx::movie::BlendMode;
using gfx::movie::ColorTransform;
using gfx::movie::DrawFill;
using gfx::movie::DrawMesh;
using gfx::movie::FontEmUnits;
using gfx::movie::GlyphDraw;
using gfx::movie::GradientImage;
using gfx::movie::Matrix;
using gfx::movie::MeshVertex;
using gfx::movie::Point;
using gfx::movie::Rect;
using gfx::movie::Renderer;
using gfx::movie::Rgba;

enum class Op : uint8_t
{
    Draw,
    BeginMask,
    EndMask,
    PopMask,
};

enum class Shader : uint8_t
{
    Solid,
    Image,
    Text,
    Video,
    Count,
};

struct Vertex
{
    float x, y;
    float u, v;
};
static_assert(sizeof(Vertex) == 16);

struct DrawCmd
{
    Op op = Op::Draw;
    Shader shader = Shader::Solid;
    BlendMode blend = BlendMode::Normal;
    bool smooth = true;
    bool maskShape = false;
    uint32_t firstVertex = 0;
    uint32_t vertexCount = 0;
    const GfxImage *image = nullptr;
    int32_t video = MOVIE_VIDEO_NONE;
    int32_t glyphPage = -1;
    std::shared_ptr<const GradientImage> gradient; // for Shader::Image, in place of an image
    bool lineStrip = false;
    float consts[6][4] = {};
};

struct RecordedMovie
{
    std::vector<Vertex> vertices;
    std::vector<DrawCmd> cmds;
    bool usesMasks = false;

    void Clear()
    {
        vertices.clear();
        cmds.clear();
        usesMasks = false;
    }
};

// The lists of the frame that is being made and of the one that is being drawn. A frame that was handed over is drawn
// before the one after the next is begun (R_IssueRenderCommands).
struct FrameMovies
{
    uint32_t frameCount = 0;
    size_t used = 0;
    std::vector<std::unique_ptr<RecordedMovie>> movies;
};
static FrameMovies s_frames[2];

static std::mutex s_warnedLock;
static std::set<std::string> s_warned;

static void WarnOnce(const std::string &key, const char *fmt, ...)
{
    {
        std::lock_guard lock(s_warnedLock);
        if (!s_warned.insert(key).second)
            return;
    }
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    R_PrintWarning(CON_CHANNEL_GFX, "movie: %s\n", text);
}

// ---- images ----

// The images that texture_swap can replace: 0x10561648.
static const char *const s_swapNames[] = {
    "mapimg_mp_sciencecenter",
    "compass_map_default",
    "sp_ig_ob_image",
    "cm_bs_a_0",
    "cm_bs_b_0",
    "cm_bs_a_1",
    "cm_bs_b_1",
    "cm_bs_a_2",
    "cm_bs_b_2",
    "cm_bs_a_3",
    "cm_bs_b_3",
    "cm_bs_a_4",
    "cm_bs_b_4",
    "cm_bs_a_5",
    "cm_bs_b_5",
    "cm_bs_a_6",
    "cm_bs_b_6",
    "MpWeaponStoreImage",
    "MpCustomLoadoutPrimaryImage",
    "MpCustomLoadoutSecondaryImage",
    "MpCustomLoadoutGrenadeImage",
    "MpCustomLoadoutGadget1Image",
    "MpCustomLoadoutGadget2Image",
    "MpCustomLoadoutSelectItemImage",
    "MpCustomLoadoutPWAttach1Image",
    "MpCustomLoadoutPWAttach2Image",
    "MpCustomLoadoutSWAttachImage",
    "MpCustomLoadoutSelectAttach1Image",
    "MpCustomLoadoutSelectAttach2Image",
};
constexpr int32_t SwapCount = (int32_t)std::size(s_swapNames);
static const Material *s_swappedImages[SwapCount]; // 0x106CDB48

struct ImageEntry
{
    const GfxImage *image = nullptr;
    int32_t video = MOVIE_VIDEO_NONE;
};

static const GfxImage *GetMaterialImage(const Material *material)
{
    if (!material || !material->textureCount || material->textureTable[0].semantic == TS_WATER_MAP)
        return nullptr;
    return material->textureTable[0].u.image;
}

// All images of the movies are materials: "folder/Name.dds" is the first texture of the material "name".
// SUQOS: DEVIATION - the DLL looks when a movie is loaded, this in every frame, so a swap shows at once.
// jb_mp_s: 0x10002840 (SfImageCreator)
static std::unordered_map<std::string, std::unique_ptr<GfxImage>> s_embeddedImages;

// A picture that lies in the movie file. The texture is managed: a lost device does not harm it.
static const GfxImage *GetEmbeddedImage(const std::string &name)
{
    std::unique_ptr<GfxImage> &image = s_embeddedImages[name];
    if (image)
        return image.get();
    const gfx::movie::EmbeddedImage *const picture = gfx::movie::FindEmbeddedImage(name);
    if (!picture)
        return nullptr;
    image = std::make_unique<GfxImage>();
    *image = {};
    image->name = "$embedded";
    R_SyncRenderThread();
    Image_Setup(image.get(), picture->width, picture->height, 1, IMAGE_FLAG_NOPICMIP | IMAGE_FLAG_NOMIPMAPS,
        D3DFMT_A8R8G8B8);
    IDirect3DTexture9 *const texture = (IDirect3DTexture9 *)image->texture.basemap;
    D3DLOCKED_RECT rect;
    if (texture && SUCCEEDED(texture->LockRect(0, &rect, nullptr, 0)))
    {
        for (uint32_t y = 0; y < picture->height; ++y)
            memcpy((uint8_t *)rect.pBits + (ptrdiff_t)rect.Pitch * y, &picture->pixels[(size_t)picture->width * y],
                (size_t)picture->width * 4);
        texture->UnlockRect(0);
    }
    return image.get();
}

static ImageEntry ResolveImage(const char *url)
{
    if (url && !strncmp(url, "embedded:", 9))
        return { GetEmbeddedImage(url) };
    std::string name;
    for (const char *c = url ? url : ""; *c && *c != '.'; ++c)
    {
        if (*c == '/' || *c == '\\')
            name.clear();
        else
            name += (char)tolower((uint8_t)*c);
    }
    ImageEntry entry;
    const Material *material = nullptr;
    for (int32_t i = 0; i < SwapCount; ++i)
        if (s_swappedImages[i] && !_stricmp(name.c_str(), s_swapNames[i]))
            material = s_swappedImages[i];
    if (!material)
    {
        material = name.empty() ? rgp.defaultMaterial : Material_RegisterHandle(name.c_str());
        if (name.empty() || DB_IsXAssetDefault(ASSET_TYPE_MATERIAL, name.c_str()))
            WarnOnce("image:" + name, "there is no material '%s' for the image '%s'", name.c_str(), url ? url : "");
    }
    entry.image = GetMaterialImage(material);
    if (!strncmp(name.c_str(), "bink", 4))
        entry.video = R_MovieVideo_Find(name.c_str());
    return entry;
}

// ---- recording ----

class Recorder final : public Renderer
{
public:
    void Begin(RecordedMovie *frame)
    {
        frame_ = frame;
        building_ = false;
        images_.clear();
    }

    void BeginDisplay(Rgba) override
    {
    }
    void EndDisplay() override {}

    void DrawTriangles(const DrawMesh &mesh, const DrawFill &fill, const Matrix &toTarget,
                       const ColorTransform &cxform, BlendMode blend) override
    {
        if (!mesh.vertexCount)
            return;
        DrawCmd cmd;
        cmd.blend = blend;
        SetCxform(cmd, cxform);
        cmd.maskShape = building_;
        const bool needsUv = !building_ && fill.kind != DrawFill::Kind::Solid;
        if (!building_)
        {
            switch (fill.kind)
            {
            case DrawFill::Kind::Solid:
                cmd.shader = Shader::Solid;
                SetColor(cmd.consts[0], fill.color);
                break;
            case DrawFill::Kind::Gradient:
                if (!fill.gradient)
                    return;
                cmd.shader = Shader::Image;
                cmd.gradient = fill.gradient;
                cmd.consts[4][2] = cmd.consts[4][3] = 1.0f;
                cmd.consts[5][2] = 0.5f / (float)fill.gradient->width;
                cmd.consts[5][3] = 0.5f / (float)fill.gradient->height;
                break;
            case DrawFill::Kind::Image:
            {
                const ImageEntry entry = FindImage(fill.imageName);
                if (!entry.image)
                    return;
                cmd.shader = entry.video == MOVIE_VIDEO_NONE ? Shader::Image : Shader::Video;
                cmd.image = entry.image;
                cmd.video = entry.video;
                cmd.smooth = fill.imageSmooth;
                cmd.consts[4][0] = fill.uvClamp.xMin;
                cmd.consts[4][1] = fill.uvClamp.yMin;
                cmd.consts[4][2] = fill.uvClamp.xMax;
                cmd.consts[4][3] = fill.uvClamp.yMax;
                cmd.consts[5][0] = fill.imageRepeat ? 1.0f : 0.0f;
                cmd.consts[5][2] = 0.5f / (float)std::max<int32_t>(1, entry.image->width);
                cmd.consts[5][3] = 0.5f / (float)std::max<int32_t>(1, entry.image->height);
                break;
            }
            case DrawFill::Kind::Video:
                // Only Flash's own video objects, which these movies do not have.
                WarnOnce("video", "a video object is not drawn");
                return;
            }
        }
        cmd.firstVertex = uint32_t(frame_->vertices.size());
        cmd.vertexCount = uint32_t(mesh.vertexCount - mesh.vertexCount % 3);
        frame_->vertices.reserve(frame_->vertices.size() + cmd.vertexCount);

        for (size_t i = 0; i < cmd.vertexCount; i++)
        {
            const MeshVertex &v = mesh.vertices[i];
            const Point p = toTarget.Apply({v.x, v.y});
            Vertex out{p.x, p.y, 0.0f, 0.0f};
            if (needsUv)
            {
                const MeshVertex &fc = mesh.fillCoords ? mesh.fillCoords[i] : v;
                const Point uv = fill.fillMatrix.Apply({fc.x, fc.y});
                out.u = uv.x;
                out.v = uv.y;
            }
            frame_->vertices.push_back(out);
        }
        frame_->cmds.push_back(cmd);
    }

    // jb_mp_s: 0x10005C80
    void DrawLineStrip(const std::vector<MeshVertex> &points, Rgba color, const Matrix &toTarget,
                       const ColorTransform &cxform, BlendMode blend) override
    {
        if (points.size() < 2)
            return;
        DrawCmd cmd;
        cmd.blend = blend;
        cmd.lineStrip = true;
        cmd.maskShape = building_;
        SetColor(cmd.consts[0], color);
        SetCxform(cmd, cxform);
        cmd.firstVertex = uint32_t(frame_->vertices.size());
        cmd.vertexCount = uint32_t(points.size());
        for (const MeshVertex &v : points)
        {
            const Point p = toTarget.Apply({v.x, v.y});
            frame_->vertices.push_back({p.x, p.y, 0.0f, 0.0f});
        }
        frame_->cmds.push_back(cmd);
    }

    bool DrawGlyph(const GlyphDraw &g, const Matrix &toTarget, const ColorTransform &cxform, BlendMode blend) override
    {
        if (building_ || !g.font || g.index < 0)
            return false;
        const float em = g.scale * FontEmUnits;
        const float size = em * std::sqrt(toTarget.c * toTarget.c + toTarget.d * toTarget.d);
        const CachedGlyph *glyph = GlyphCache_Find(g.font, g.index, *g.mesh, size, g.readable);
        if (!glyph)
            return false;
        if (glyph->page < 0)
            return true;

        const float xRatio = g.scale / glyph->xScale, yRatio = g.scale / glyph->yScale;
        float x0 = g.x + float(glyph->left + 1) * xRatio;
        float x1 = g.x + float(glyph->left + glyph->width - 1) * xRatio;
        const float y0 = g.y + float(glyph->top + 1) * yRatio;
        const float y1 = g.y + float(glyph->top + glyph->height - 1) * yRatio;
        constexpr float Texel = 1.0f / GlyphPageSize;
        float u0 = float(glyph->x + 1) * Texel;
        float u1 = float(glyph->x + glyph->width - 1) * Texel;
        const float v0 = float(glyph->y + 1) * Texel;
        const float v1 = float(glyph->y + glyph->height - 1) * Texel;
        if (g.clipped)
        {
            const float perUnit = (u1 - u0) / (x1 - x0);
            if (x0 < g.xMin)
                u0 += (g.xMin - x0) * perUnit, x0 = g.xMin;
            if (x1 > g.xMax)
                u1 -= (x1 - g.xMax) * perUnit, x1 = g.xMax;
            if (x0 >= x1)
                return true;
        }

        Matrix m = toTarget;

        // jb_mp_s: 0x1002CA40. The line starts on a whole pixel already.
        if (g.readable && m.b == 0.0f && m.c == 0.0f)
        {
            const float pen = m.a * g.x + m.tx;
            m.tx += std::floor(pen + 0.5f) - pen;
        }

        DrawCmd cmd;
        cmd.shader = Shader::Text;
        cmd.blend = blend;
        cmd.glyphPage = glyph->page;
        SetColor(cmd.consts[0], g.color);
        SetCxform(cmd, cxform);
        DrawCmd *last = frame_->cmds.empty() ? nullptr : &frame_->cmds.back();
        if (!last || last->op != Op::Draw || last->shader != Shader::Text || last->glyphPage != cmd.glyphPage ||
            last->blend != blend || last->maskShape || memcmp(last->consts, cmd.consts, sizeof(cmd.consts)))
        {
            cmd.firstVertex = uint32_t(frame_->vertices.size());
            frame_->cmds.push_back(cmd);
            last = &frame_->cmds.back();
        }
        AddQuad(m, x0, y0, x1, y1, u0, v0, u1, v1);
        last->vertexCount += 6;
        return true;
    }

    void BeginMask() override
    {
        building_ = true;
        frame_->usesMasks = true;
        AddOp(Op::BeginMask);
    }

    void EndMask() override
    {
        building_ = false;
        AddOp(Op::EndMask);
    }

    void PopMask() override
    {
        AddOp(Op::PopMask);
    }

    bool GetImageSize(const char *name, int *width, int *height) override
    {
        const ImageEntry entry = FindImage(name);
        if (!entry.image)
            return false;
        *width = entry.image->width;
        *height = entry.image->height;
        return true;
    }

private:
    // Names are strings of the movie, so their addresses tell them apart while one is drawn.
    ImageEntry FindImage(const char *name)
    {
        const auto known = images_.find(name);
        return known != images_.end() ? known->second : images_.emplace(name, ResolveImage(name)).first->second;
    }

    void AddOp(Op op)
    {
        DrawCmd cmd;
        cmd.op = op;
        frame_->cmds.push_back(cmd);
    }

    static void SetColor(float *out, Rgba c)
    {
        out[0] = c.r / 255.0f;
        out[1] = c.g / 255.0f;
        out[2] = c.b / 255.0f;
        out[3] = c.a / 255.0f;
    }

    static void SetCxform(DrawCmd &cmd, const ColorTransform &cx)
    {
        for (int i = 0; i < 4; i++)
        {
            cmd.consts[1][i] = cx.mult[i];
            cmd.consts[2][i] = cx.add[i] / 255.0f;
        }
    }

    void AddQuad(const Matrix &m, float x0, float y0, float x1, float y1, float s0, float t0, float s1, float t1)
    {
        const Point a = m.Apply({x0, y0}), b = m.Apply({x1, y0}), c = m.Apply({x1, y1}), d = m.Apply({x0, y1});
        const Vertex q[6] = {{a.x, a.y, s0, t0}, {b.x, b.y, s1, t0}, {c.x, c.y, s1, t1},
                             {a.x, a.y, s0, t0}, {c.x, c.y, s1, t1}, {d.x, d.y, s0, t1}};
        frame_->vertices.insert(frame_->vertices.end(), q, q + 6);
    }

    RecordedMovie *frame_ = nullptr;
    bool building_ = false;
    std::unordered_map<const char *, ImageEntry> images_;
};

static Recorder s_recorder;

struct DeviceObjects
{
    IDirect3DStateBlock9 *stateBlock = nullptr;
    IDirect3DVertexShader9 *vs = nullptr;
    IDirect3DPixelShader9 *ps[size_t(Shader::Count)] = {};
    IDirect3DVertexDeclaration9 *decl = nullptr;
    bool failed = false;
};
static DeviceObjects s_dev;

static std::unordered_map<uint64_t, IDirect3DTexture9 *> s_gradientTextures; // by GradientImage::id
constexpr size_t GradientTextureLimit = 512;

static void ReleaseGradientTextures()
{
    for (auto &[id, texture] : s_gradientTextures)
        R_ReleaseCom(texture);
    s_gradientTextures.clear();
}

static bool CreateDeviceObjects(IDirect3DDevice9 *device)
{
    if (s_dev.stateBlock)
        return true;
    if (s_dev.failed)
        return false;

    HRESULT hr = device->CreateStateBlock(D3DSBT_ALL, &s_dev.stateBlock);
    if (FAILED(hr))
    {
        R_PrintWarning(CON_CHANNEL_GFX, "Couldn't create a Direct3D stateblock: %s.\n", R_ErrorDescription(hr));
        s_dev.failed = true;
        return false;
    }
    static const BYTE *const pixelShaders[size_t(Shader::Count)] = {
        g_PS_Solid, g_PS_Image, g_PS_Text, g_PS_Video};
    hr = device->CreateVertexShader(reinterpret_cast<const DWORD *>(g_VS_Main), &s_dev.vs);
    for (size_t i = 0; SUCCEEDED(hr) && i < size_t(Shader::Count); i++)
        hr = device->CreatePixelShader(reinterpret_cast<const DWORD *>(pixelShaders[i]), &s_dev.ps[i]);
    if (SUCCEEDED(hr))
    {
        static const D3DVERTEXELEMENT9 elements[] = {
            {0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
            {0, 8, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
            D3DDECL_END(),
        };
        hr = device->CreateVertexDeclaration(elements, &s_dev.decl);
    }
    if (FAILED(hr))
    {
        R_PrintWarning(CON_CHANNEL_GFX, "movie: couldn't create the movie shaders: %s\n",
                       R_ErrorDescription(hr));
        RB_ReleaseDeviceObjects();
        s_dev.failed = true;
        return false;
    }
    return true;
}

// jb_mp_s: 0x1040B100 (GTextureD3D9Impl::InitTexture), which makes one level of a picture without levels.
static IDirect3DTexture9 *GetGradientTexture(IDirect3DDevice9 *device, const GradientImage &image)
{
    const auto known = s_gradientTextures.find(image.id);
    if (known != s_gradientTextures.end())
        return known->second;
    if (s_gradientTextures.size() >= GradientTextureLimit)
        ReleaseGradientTextures();
    IDirect3DTexture9 *texture = nullptr;
    if (FAILED(device->CreateTexture(image.width, image.height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr)))
        return nullptr;
    D3DLOCKED_RECT locked;
    if (FAILED(texture->LockRect(0, &locked, nullptr, 0)))
    {
        texture->Release();
        return nullptr;
    }
    for (int y = 0; y < image.height; ++y)
        memcpy((uint8_t *)locked.pBits + (ptrdiff_t)locked.Pitch * y, &image.pixels[(size_t)image.width * y],
               (size_t)image.width * 4);
    texture->UnlockRect(0);
    s_gradientTextures.emplace(image.id, texture);
    return texture;
}

static bool HasStencil(D3DFORMAT format)
{
    return format == D3DFMT_D24S8 || format == D3DFMT_D24FS8 || format == D3DFMT_D15S1 ||
           format == D3DFMT_D24X4S4 || format == (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z');
}

// jb_mp_s: 0x10571DC0 (the table of operations and factors). The colours are already multiplied by their alpha here.
static void SetBlend(IDirect3DDevice9 *device, BlendMode blend)
{
    D3DBLEND src = D3DBLEND_ONE, dst = D3DBLEND_INVSRCALPHA;
    D3DBLENDOP op = D3DBLENDOP_ADD;
    switch (blend)
    {
    case BlendMode::Multiply:
        src = D3DBLEND_DESTCOLOR;
        break;
    case BlendMode::Lighten:
        dst = D3DBLEND_ONE;
        op = D3DBLENDOP_MAX;
        break;
    case BlendMode::Darken:
        dst = D3DBLEND_ONE;
        op = D3DBLENDOP_MIN;
        break;
    case BlendMode::Add:
        dst = D3DBLEND_ONE;
        break;
    case BlendMode::Subtract:
        dst = D3DBLEND_ONE;
        op = D3DBLENDOP_REVSUBTRACT;
        break;
    case BlendMode::Alpha:
    case BlendMode::Erase:
        src = D3DBLEND_ZERO;
        dst = D3DBLEND_ONE;
        break;
    default: // Screen, Difference, Invert, Overlay and HardLight are drawn as normal
        break;
    }
    device->SetRenderState(D3DRS_SRCBLEND, src);
    device->SetRenderState(D3DRS_DESTBLEND, dst);
    device->SetRenderState(D3DRS_BLENDOP, op);
}

static void SetStencil(IDirect3DDevice9 *device, bool enable, DWORD ref, D3DSTENCILOP pass)
{
    device->SetRenderState(D3DRS_STENCILENABLE, enable);
    if (!enable)
        return;
    device->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_EQUAL);
    device->SetRenderState(D3DRS_STENCILREF, ref);
    device->SetRenderState(D3DRS_STENCILPASS, pass);
}

static void DrawVertices(IDirect3DDevice9 *device, const RecordedMovie &frame, const DrawCmd &cmd)
{
    if (cmd.lineStrip)
    {
        device->DrawPrimitiveUP(D3DPT_LINESTRIP, cmd.vertexCount - 1, &frame.vertices[cmd.firstVertex], sizeof(Vertex));
        return;
    }
    constexpr uint32_t SliceVerts = 3 * 0x4000;
    for (uint32_t done = 0; done < cmd.vertexCount; done += SliceVerts)
    {
        const uint32_t count = std::min(SliceVerts, cmd.vertexCount - done);
        device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, count / 3, &frame.vertices[cmd.firstVertex + done],
                                sizeof(Vertex));
    }
}

// jb_mp_s: 0x10005540
static void SetSampler(IDirect3DDevice9 *device, bool smooth)
{
    const DWORD filter = smooth ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    device->SetSamplerState(0, D3DSAMP_MINFILTER, filter);
    device->SetSamplerState(0, D3DSAMP_MAGFILTER, filter);
    device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
}

static void SetCommonStates(IDirect3DDevice9 *device, uint32_t width, uint32_t height)
{
    const D3DVIEWPORT9 viewport = {0, 0, width, height, 0.0f, 1.0f};
    device->SetViewport(&viewport);
    device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
    device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    device->SetRenderState(D3DRS_FOGENABLE, FALSE);
    device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_TWOSIDEDSTENCILMODE, FALSE);
    device->SetRenderState(D3DRS_STENCILMASK, 0xFF);
    device->SetRenderState(D3DRS_STENCILWRITEMASK, 0xFF);
    device->SetRenderState(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
    device->SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
    device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
    device->SetSamplerState(0, D3DSAMP_MAXMIPLEVEL, 0);
    device->SetSamplerState(0, D3DSAMP_MIPMAPLODBIAS, std::bit_cast<DWORD>(-0.5f)); // jb_mp_s: 0x100045D0
    device->SetVertexShader(s_dev.vs);
    device->SetVertexDeclaration(s_dev.decl);
    const float pixelToClip[4] = {2.0f / width, -2.0f / height, -1.0f - 1.0f / width, 1.0f + 1.0f / height};
    device->SetVertexShaderConstantF(0, pixelToClip, 1);
}

struct SmoothTarget
{
    IDirect3DTexture9 *copy = nullptr;
    IDirect3DSurface9 *copySurface = nullptr;
    IDirect3DSurface9 *surface = nullptr;
    IDirect3DSurface9 *depthStencil = nullptr;
    D3DSURFACE_DESC desc = {};
    bool failed = false;
};
static SmoothTarget s_smooth;

static void ReleaseSmoothTarget()
{
    R_ReleaseCom(s_smooth.copySurface);
    R_ReleaseCom(s_smooth.copy);
    R_ReleaseCom(s_smooth.surface);
    R_ReleaseCom(s_smooth.depthStencil);
    s_smooth = SmoothTarget();
}

static bool PrepareSmoothTarget(IDirect3DDevice9 *device, const D3DSURFACE_DESC &desc)
{
    if (desc.MultiSampleType != D3DMULTISAMPLE_NONE)
        return false;
    if (s_smooth.desc.Width != desc.Width || s_smooth.desc.Height != desc.Height || s_smooth.desc.Format != desc.Format)
        ReleaseSmoothTarget();
    if (s_smooth.surface)
        return true;
    if (s_smooth.failed)
        return false;
    s_smooth.desc = desc;
    for (const D3DMULTISAMPLE_TYPE samples : {D3DMULTISAMPLE_8_SAMPLES, D3DMULTISAMPLE_4_SAMPLES, D3DMULTISAMPLE_2_SAMPLES})
    {
        if (SUCCEEDED(device->CreateRenderTarget(desc.Width, desc.Height, desc.Format, samples, 0, FALSE, &s_smooth.surface, nullptr)) &&
            SUCCEEDED(device->CreateDepthStencilSurface(desc.Width, desc.Height, D3DFMT_D24S8, samples, 0, TRUE, &s_smooth.depthStencil, nullptr)) &&
            SUCCEEDED(device->CreateTexture(desc.Width, desc.Height, 1, D3DUSAGE_RENDERTARGET, desc.Format, D3DPOOL_DEFAULT, &s_smooth.copy, nullptr)) &&
            SUCCEEDED(s_smooth.copy->GetSurfaceLevel(0, &s_smooth.copySurface)))
            return true;
        R_ReleaseCom(s_smooth.copySurface);
        R_ReleaseCom(s_smooth.copy);
        R_ReleaseCom(s_smooth.surface);
        R_ReleaseCom(s_smooth.depthStencil);
    }
    s_smooth.failed = true;
    WarnOnce("smooth", "no multisampled target: the movie's edges are not smooth");
    return false;
}

static bool BeginSmoothTarget(IDirect3DDevice9 *device, IDirect3DSurface9 *target)
{
    if (FAILED(device->StretchRect(target, nullptr, s_smooth.copySurface, nullptr, D3DTEXF_NONE)))
        return false;
    device->SetDepthStencilSurface(nullptr);
    device->SetRenderTarget(0, s_smooth.surface);
    device->SetDepthStencilSurface(s_smooth.depthStencil);
    const float w = float(s_smooth.desc.Width), h = float(s_smooth.desc.Height);
    const Vertex q[6] = {{0, 0, 0, 0}, {w, 0, 1, 0}, {w, h, 1, 1}, {0, 0, 0, 0}, {w, h, 1, 1}, {0, h, 0, 1}};

    const float plain[5][4] = {{1.0f, 1.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {}, {0.0f, 0.0f, 1.0f, 1.0f}, {}};
    device->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, TRUE);
    device->SetRenderState(D3DRS_MULTISAMPLEMASK, 0xFFFFFFFF);
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    device->SetPixelShader(s_dev.ps[size_t(Shader::Image)]);
    device->SetPixelShaderConstantF(1, &plain[0][0], 5);
    device->SetTexture(0, s_smooth.copy);
    device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, q, sizeof(Vertex));
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetTexture(0, nullptr);
    return true;
}

class FrameReplay
{
public:
    FrameReplay(IDirect3DDevice9 *device, const RecordedMovie &frame, bool stencil, const RECT &clip)
        : device_(device), frame_(frame), stencil_(stencil)
    {
        device_->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
        device_->SetScissorRect(&clip);
    }

    void Run()
    {
        for (size_t i = 0; i < frame_.cmds.size(); i++)
        {
            const DrawCmd &cmd = frame_.cmds[i];
            switch (cmd.op)
            {
            case Op::EndMask:
                continue;
            case Op::BeginMask:
                level_++;
                maskShapes_.emplace_back();
                continue;
            case Op::PopMask:
                if (maskShapes_.empty())
                    continue;
                if (stencil_)
                    for (size_t shape : maskShapes_.back())
                        DrawMaskShape(frame_.cmds[shape], level_, D3DSTENCILOP_DECR);
                maskShapes_.pop_back();
                level_--;
                continue;
            case Op::Draw:
                break;
            }
            if (!cmd.vertexCount)
                continue;
            if (cmd.maskShape)
            {
                if (!maskShapes_.empty())
                {
                    maskShapes_.back().push_back(i);
                    if (stencil_)
                        DrawMaskShape(cmd, level_ - 1, D3DSTENCILOP_INCR);
                }
                continue;
            }
            DrawFill(cmd);
        }
        for (DWORD stage = 0; stage < 3; stage++)
            device_->SetTexture(stage, nullptr);
    }

private:
    void SetShader(Shader shader)
    {
        if (boundShader_ != shader)
        {
            device_->SetPixelShader(s_dev.ps[size_t(shader)]);
            boundShader_ = shader;
        }
    }

    void DrawMaskShape(const DrawCmd &cmd, DWORD ref, D3DSTENCILOP op)
    {
        SetStencil(device_, true, ref, op);
        device_->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
        SetShader(Shader::Solid);
        DrawVertices(device_, frame_, cmd);
    }

    // Binds Cr, Cb and alpha; the caller binds Y.
    IDirect3DBaseTexture9 *BindVideo(int32_t video, bool *hasAlpha)
    {
        IDirect3DTexture9 *planes[4] = {};
        if (!RB_MovieVideo_GetPlanes(video, planes) || !planes[0] || !planes[1] || !planes[2])
            return nullptr;
        for (DWORD stage = 1; stage < 4; stage++)
        {
            device_->SetTexture(stage, planes[stage]);
            device_->SetSamplerState(stage, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
            device_->SetSamplerState(stage, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
            device_->SetSamplerState(stage, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
            device_->SetSamplerState(stage, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
            device_->SetSamplerState(stage, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
            device_->SetSamplerState(stage, D3DSAMP_SRGBTEXTURE, FALSE);
        }
        *hasAlpha = planes[3] != nullptr;
        return planes[0];
    }

    static IDirect3DBaseTexture9 *GetTexture(const GfxImage *image)
    {
        return image && Image_HasTexture(image) ? (IDirect3DBaseTexture9 *)image->texture.basemap : nullptr;
    }

    // A movie video can be gone by now: then the picture of the material is drawn.
    void DrawFill(const DrawCmd &cmd)
    {
        IDirect3DBaseTexture9 *texture = nullptr;
        Shader shader = cmd.shader;
        float consts[6][4];
        memcpy(consts, cmd.consts, sizeof(consts));
        if (shader == Shader::Video)
        {
            bool hasAlpha = false;
            texture = BindVideo(cmd.video, &hasAlpha);
            consts[0][0] = hasAlpha ? 1.0f : 0.0f;
            if (!texture)
                shader = Shader::Image;
        }
        if (shader == Shader::Image)
            texture = cmd.gradient ? GetGradientTexture(device_, *cmd.gradient) : GetTexture(cmd.image);
        else if (shader == Shader::Text)
            texture = RB_GlyphCache_Texture(cmd.glyphPage);
        if (shader != Shader::Solid && !texture)
            return;
        SetStencil(device_, stencil_ && level_ > 0, level_, D3DSTENCILOP_KEEP);
        device_->SetRenderState(D3DRS_COLORWRITEENABLE,
                                D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
        SetBlend(device_, cmd.blend);
        SetShader(shader);
        device_->SetPixelShaderConstantF(0, &consts[0][0], 6);
        device_->SetTexture(0, texture);
        if (texture)
            SetSampler(device_, shader != Shader::Image || cmd.smooth);
        DrawVertices(device_, frame_, cmd);
    }

    IDirect3DDevice9 *device_;
    const RecordedMovie &frame_;
    bool stencil_;

    std::vector<std::vector<size_t>> maskShapes_;
    DWORD level_ = 0;
    Shader boundShader_ = Shader::Count;
};

// ---- the thread that runs the movies ----

RecordedMovie *Render_BeginMovie()
{
    const uint32_t frameCount = frontEndDataOut->frameCount;
    FrameMovies &frame = s_frames[frameCount & 1];
    if (frame.frameCount != frameCount)
    {
        frame.frameCount = frameCount;
        frame.used = 0;
        GlyphCache_BeginFrame();
    }
    if (frame.used == frame.movies.size())
        frame.movies.push_back(std::make_unique<RecordedMovie>());
    RecordedMovie *movie = frame.movies[frame.used++].get();
    movie->Clear();
    s_recorder.Begin(movie);
    return movie;
}

Renderer &Render_GetRecorder()
{
    return s_recorder;
}

void Render_EndMovie()
{
    s_recorder.Begin(nullptr);
}

void Render_SwapImage(int32_t index, const Material *material)
{
    if (index >= 0 && index < SwapCount)
        s_swappedImages[index] = material;
}

void Render_ClearSwappedImages()
{
    std::fill(std::begin(s_swappedImages), std::end(s_swappedImages), nullptr);
}

bool Render_GetImageSize(const char *name, int *width, int *height)
{
    const ImageEntry entry = ResolveImage(name);
    if (!entry.image)
        return false;
    *width = entry.image->width;
    *height = entry.image->height;
    return true;
}

void Render_Shutdown()
{
    R_SyncRenderThread();
    for (FrameMovies &frame : s_frames)
        frame = {};
    Render_ClearSwappedImages();
    for (auto &[name, image] : s_embeddedImages)
        if (image)
            Image_Release(image.get());
    s_embeddedImages.clear();
    GlyphCache_Clear();
}

// ---- the thread that draws ----

void RB_ReleaseDeviceObjects()
{
    R_ReleaseCom(s_dev.stateBlock);
    R_ReleaseCom(s_dev.vs);
    for (IDirect3DPixelShader9 *&ps : s_dev.ps)
        R_ReleaseCom(ps);
    R_ReleaseCom(s_dev.decl);
    s_dev.failed = false;
    ReleaseGradientTextures();
    ReleaseSmoothTarget();
    RB_GlyphCache_ReleaseDevice();
}

void RB_DrawMovie(IDirect3DDevice9 *device, void *player, int32_t x, int32_t y, int32_t width, int32_t height)
{
    const RecordedMovie &frame = *static_cast<const RecordedMovie *>(player);
    if (frame.cmds.empty() || !CreateDeviceObjects(device))
        return;

    IDirect3DSurface9 *target = nullptr;
    if (FAILED(device->GetRenderTarget(0, &target)) || !target)
        return;
    D3DSURFACE_DESC targetDesc;
    target->GetDesc(&targetDesc);
    const LONG targetWidth = (LONG)targetDesc.Width, targetHeight = (LONG)targetDesc.Height;
    const RECT clip = { std::clamp<LONG>(x, 0, targetWidth), std::clamp<LONG>(y, 0, targetHeight),
        std::clamp<LONG>(x + width, 0, targetWidth), std::clamp<LONG>(y + height, 0, targetHeight) };

    bool stencil = false;
    IDirect3DSurface9 *depthStencil = nullptr;
    if (SUCCEEDED(device->GetDepthStencilSurface(&depthStencil)) && depthStencil)
    {
        D3DSURFACE_DESC desc;
        depthStencil->GetDesc(&desc);
        stencil = HasStencil(desc.Format) && desc.Width >= targetDesc.Width && desc.Height >= targetDesc.Height;
    }
    else
    {
        depthStencil = nullptr;
    }

    RB_GlyphCache_Upload(device);
    s_dev.stateBlock->Capture();
    const bool smooth = PrepareSmoothTarget(device, targetDesc);
    SetCommonStates(device, targetDesc.Width, targetDesc.Height);
    if (smooth && BeginSmoothTarget(device, target))
    {
        SetCommonStates(device, targetDesc.Width, targetDesc.Height);
        if (frame.usesMasks)
            device->Clear(0, nullptr, D3DCLEAR_STENCIL, 0, 1.0f, 0);
        FrameReplay replay(device, frame, true, clip);
        replay.Run();
        device->StretchRect(s_smooth.surface, nullptr, target, nullptr, D3DTEXF_NONE);
        device->SetDepthStencilSurface(nullptr);
        device->SetRenderTarget(0, target);
        device->SetDepthStencilSurface(depthStencil);
    }
    else
    {
        if (frame.usesMasks && !stencil)
            WarnOnce("nostencil", "no stencil buffer: masks are not applied");
        if (frame.usesMasks && stencil)
            device->Clear(0, nullptr, D3DCLEAR_STENCIL, 0, 1.0f, 0);
        FrameReplay replay(device, frame, stencil, clip);
        replay.Run();
    }
    s_dev.stateBlock->Apply();
    R_ReleaseCom(depthStencil);
    R_ReleaseCom(target);
}

} // namespace qos::sf
