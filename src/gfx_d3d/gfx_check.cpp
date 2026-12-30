// Offline check of the renderer: loads zones, makes every image, shader and vertex declaration of them on a
// device whose window is never shown, and can draw a material or a text into a .bmp.
//
//   gfx_check -game <game folder> [-language english] [-zones a,b,c] [-sm2] [-size 640x480]
//             [-out <folder>] [-material <name>]... [-text <text>]... [-font fonts/normalFont]
//
// The zones code_post_gfx_mp, common_mp and ui_mp are always loaded. The exit code is 0 when nothing failed.
// Only built with QOS_GFX_CHECK, so that the engine can take the whole folder.

#ifdef QOS_GFX_CHECK

#include "r_init.h"
#include "rb_backend.h"

#include "database/zone/zone_registry.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

namespace qos
{

struct CheckOptions
{
    std::string game;
    std::string language = "english";
    std::string out;
    std::string font = "fonts/normalFont";
    std::vector<std::string> zones = { "code_post_gfx_mp", "common_mp", "ui_mp" };
    std::vector<std::string> materials;
    std::vector<std::string> texts;
    GfxToolDeviceOptions device;
};
static CheckOptions g_options;
static int32_t g_failures;

static void Fail(const char *what, const char *name, const char *detail)
{
    ++g_failures;
    printf("FAIL %s '%s': %s\n", what, name, detail);
}

static void HostPrint(int32_t, const char *text)
{
    fputs(text, stdout);
}

// Caught where the asset is known.
static void HostError(GfxErrorCode, const char *text)
{
    throw std::runtime_error(text);
}

static void HostFatal(const char *, const char *)
{
    throw std::runtime_error("Direct3D failed, see above");
}

// May come from the database thread, where nothing would catch an exception.
static void DatabaseError(const char *text)
{
    printf("FAIL database: %s\n", text);
    fflush(stdout);
    std::_Exit(1);
}

static const char *GetBasePath()
{
    return g_options.game.c_str();
}

static const char *GetLanguageFolder()
{
    return g_options.language.c_str();
}

static bool FileExists(const std::string &path)
{
    return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

template <typename T>
static std::vector<T *> GetAssets(XAssetType type)
{
    std::vector<void *> assets(DB_GetXAssetHandler(type).poolSize);
    const int32_t count = std::min(DB_GetAllXAssetOfType(type, assets.data(), (int32_t)assets.size()), (int32_t)assets.size());
    std::vector<T *> result;
    for (int32_t i = 0; i < count; ++i)
        result.push_back((T *)assets[i]);
    return result;
}

static void CheckImages()
{
    int32_t made = 0, without = 0;
    for (GfxImage *image : GetAssets<GfxImage>(ASSET_TYPE_IMAGE))
    {
        if (!image->texture.loadDef)
        {
            ++without;
            continue;
        }
        const GfxImageLoadDef *loadDef = image->texture.loadDef;
        char detail[256];
        snprintf(detail, sizeof(detail), "%i x %i x %i, format 0x%08x, %i levels, flags %i, %i bytes", loadDef->dimensions[0],
            loadDef->dimensions[1], loadDef->dimensions[2], loadDef->format, loadDef->levelCount, loadDef->flags, loadDef->resourceSize);
        // Formats the copy does not know would leave the texture empty.
        const bool hasPixels = loadDef->resourceSize != 0;
        const bool knownFormat = Image_GetCardMemoryAmountForMipLevel((D3DFORMAT)loadDef->format, 4, 4, 1) != 0;
        try
        {
            Load_Texture(image);
            if (!Image_HasTexture(image))
                Fail("image", image->name, detail);
            else if (hasPixels && !knownFormat)
                Fail("image", image->name, (std::string("unknown format: ") + detail).c_str());
            else
                ++made;
        }
        catch (const std::exception &error)
        {
            Fail("image", image->name, (std::string(error.what()) + " (" + detail + ")").c_str());
        }
    }
    printf("images: %i made, %i without pixel data\n", made, without);
}

static void CheckTechniqueSets()
{
    int32_t techniqueSets = 0, declarations = 0, vertexShaders = 0, pixelShaders = 0, otherRenderer = 0;
    std::unordered_set<const void *> seen;
    for (MaterialTechniqueSet *techniqueSet : GetAssets<MaterialTechniqueSet>(ASSET_TYPE_TECHNIQUE_SET))
    {
        ++techniqueSets;
        for (MaterialTechnique *technique : techniqueSet->techniques)
        {
            for (int32_t i = 0; technique && i < technique->passCount; ++i)
            {
                MaterialPass &pass = technique->passArray[i];
                const std::string name = std::string(techniqueSet->name) + " / " + (technique->name ? technique->name : "?");
                try
                {
                    if (pass.vertexDecl && seen.insert(pass.vertexDecl).second)
                    {
                        Load_BuildVertexDecl(pass.vertexDecl);
                        bool any = false;
                        for (const void *decl : pass.vertexDecl->decl)
                            any |= decl != nullptr;
                        if (any)
                            ++declarations;
                        else
                            Fail("vertex declaration", name.c_str(), "no vertex type has all of its sources");
                    }
                    if (pass.vertexShader && seen.insert(pass.vertexShader).second)
                    {
                        const bool wanted = pass.vertexShader->prog.loadForRenderer == rdv.r_rendererInUse.current.integer;
                        Load_CreateMaterialVertexShader(pass.vertexShader);
                        if (!wanted)
                            ++otherRenderer;
                        else if (pass.vertexShader->prog.vs)
                            ++vertexShaders;
                        else
                            Fail("vertex shader", pass.vertexShader->name, name.c_str());
                    }
                    if (pass.pixelShader && seen.insert(pass.pixelShader).second)
                    {
                        const bool wanted = pass.pixelShader->prog.loadForRenderer == rdv.r_rendererInUse.current.integer;
                        const bool hasProgram = pass.pixelShader->prog.program != nullptr;
                        Load_CreateMaterialPixelShader(pass.pixelShader);
                        if (!wanted)
                            ++otherRenderer;
                        else if (pass.pixelShader->prog.ps)
                            ++pixelShaders;
                        else if (hasProgram)
                            Fail("pixel shader", pass.pixelShader->name, name.c_str());
                    }
                }
                catch (const std::exception &error)
                {
                    Fail("technique", name.c_str(), error.what());
                }
            }
        }
    }
    printf("technique sets: %i, vertex declarations: %i, vertex shaders: %i, pixel shaders: %i, shaders for the other renderer: %i\n",
        techniqueSets, declarations, vertexShaders, pixelShaders, otherRenderer);
}

// Every argument must name something the material has, and code indices must exist.
static void CheckMaterials()
{
    int32_t materials = 0;
    for (const Material *material : GetAssets<Material>(ASSET_TYPE_MATERIAL))
    {
        ++materials;
        if (!material->techniqueSet)
        {
            Fail("material", material->name, "no technique set");
            continue;
        }
        for (int32_t techType = 0; techType < TECHNIQUE_COUNT; ++techType)
        {
            const MaterialTechnique *technique = material->techniqueSet->techniques[techType];
            if (!technique)
                continue;
            if (material->stateBitsEntry[techType] + technique->passCount > material->stateBitsCount)
            {
                Fail("material", material->name, "a technique without state bits");
                continue;
            }
            for (int32_t i = 0; i < technique->passCount; ++i)
            {
                const MaterialPass &pass = technique->passArray[i];
                const int32_t argCount = pass.perPrimArgCount + pass.perObjArgCount + pass.stableArgCount;
                for (int32_t j = 0; j < argCount; ++j)
                {
                    const MaterialShaderArgument &arg = pass.args[j];
                    bool ok = true;
                    switch (arg.type)
                    {
                    case MTL_ARG_MATERIAL_VERTEX_CONST:
                    case MTL_ARG_MATERIAL_PIXEL_CONST:
                        ok = false;
                        for (int32_t k = 0; k < material->constantCount; ++k)
                            ok |= material->constantTable[k].nameHash == arg.u.nameHash;
                        break;
                    case MTL_ARG_MATERIAL_PIXEL_SAMPLER:
                        ok = false;
                        for (int32_t k = 0; k < material->textureCount; ++k)
                            ok |= material->textureTable[k].nameHash == arg.u.nameHash;
                        break;
                    case MTL_ARG_CODE_VERTEX_CONST:
                    case MTL_ARG_CODE_PIXEL_CONST: ok = arg.u.codeConst.index < CONST_SRC_TOTAL_COUNT; break;
                    case MTL_ARG_CODE_PIXEL_SAMPLER: ok = arg.u.codeSampler < TEXTURE_SRC_CODE_COUNT; break;
                    case MTL_ARG_LITERAL_VERTEX_CONST:
                    case MTL_ARG_LITERAL_PIXEL_CONST: ok = arg.u.literalConst != nullptr; break;
                    default: ok = false; break;
                    }
                    if (!ok)
                    {
                        char detail[256];
                        snprintf(detail, sizeof(detail), "technique %i (%s): argument of type %i for register %i is unknown",
                            techType, technique->name ? technique->name : "?", arg.type, arg.dest);
                        Fail("material", material->name, detail);
                    }
                }
            }
        }
    }
    printf("materials: %i\n", materials);
}

static void LoadZones()
{
    std::vector<XZoneInfo> localized, common;
    for (const std::string &zone : g_options.zones)
    {
        const std::string folder = g_options.game + "\\zone\\";
        if (FileExists(folder + g_options.language + "\\" + zone + ".ff"))
            localized.push_back({ zone.c_str(), 1, 0 });
        else if (FileExists(folder + zone + ".ff"))
            common.push_back({ zone.c_str(), 1, 0 });
        else
            Fail("zone", zone.c_str(), "not found");
    }
    if (!localized.empty())
    {
        DB_LoadXAssets(localized.data(), (uint32_t)localized.size(), true);
        DB_SyncXAssets();
    }
    if (!common.empty())
    {
        DB_LoadXAssets(common.data(), (uint32_t)common.size(), false);
        DB_SyncXAssets();
    }
    CheckMaterials(); // before the programs are replaced by their shaders
    CheckImages();
    CheckTechniqueSets();
}

// ---- drawing ----

struct Pixels
{
    int32_t width = 0;
    int32_t height = 0;
    std::vector<uint8_t> bgr; // bottom row first, rows filled up to 4 bytes
};

static Pixels ReadFrameBuffer()
{
    IDirect3DSurface9 *source = gfxRenderTargets[R_RENDERTARGET_FRAME_BUFFER].surface.color;
    D3DSURFACE_DESC desc;
    source->GetDesc(&desc);
    IDirect3DSurface9 *copy = nullptr;
    HRESULT hr = dx.device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr);
    if (SUCCEEDED(hr))
        hr = dx.device->GetRenderTargetData(source, copy);
    D3DLOCKED_RECT rect{};
    if (SUCCEEDED(hr))
        hr = copy->LockRect(&rect, nullptr, D3DLOCK_READONLY);
    if (FAILED(hr))
    {
        R_ReleaseCom(copy);
        throw std::runtime_error(std::string("cannot read the frame buffer: ") + R_ErrorDescription(hr));
    }
    Pixels pixels;
    pixels.width = (int32_t)desc.Width;
    pixels.height = (int32_t)desc.Height;
    const size_t stride = (size_t)(pixels.width * 3 + 3) & ~(size_t)3;
    pixels.bgr.resize(stride * pixels.height);
    for (int32_t y = 0; y < pixels.height; ++y)
    {
        const uint8_t *from = (const uint8_t *)rect.pBits + (ptrdiff_t)rect.Pitch * (pixels.height - 1 - y);
        uint8_t *to = &pixels.bgr[stride * y];
        for (int32_t x = 0; x < pixels.width; ++x)
            memcpy(to + 3 * x, from + 4 * x, 3);
    }
    copy->UnlockRect();
    copy->Release();
    return pixels;
}

static void SaveBmp(const Pixels &pixels, const std::string &path)
{
    BITMAPFILEHEADER file{};
    BITMAPINFOHEADER info{};
    info.biSize = sizeof(info);
    info.biWidth = pixels.width;
    info.biHeight = pixels.height;
    info.biPlanes = 1;
    info.biBitCount = 24;
    info.biSizeImage = (DWORD)pixels.bgr.size();
    file.bfType = 0x4D42; // BM
    file.bfOffBits = sizeof(file) + sizeof(info);
    file.bfSize = file.bfOffBits + info.biSizeImage;
    FILE *out = fopen(path.c_str(), "wb");
    if (!out)
        throw std::runtime_error("cannot write " + path);
    fwrite(&file, sizeof(file), 1, out);
    fwrite(&info, sizeof(info), 1, out);
    fwrite(pixels.bgr.data(), 1, pixels.bgr.size(), out);
    fclose(out);
}

static std::string MakeFileName(const char *kind, const std::string &name)
{
    std::string file = std::string(kind) + "_" + name.substr(0, 60);
    for (char &c : file)
        if (!isalnum((unsigned char)c) && c != '_' && c != '-')
            c = '_';
    return g_options.out + "\\" + file + ".bmp";
}

// Draws on a grey background, so that alpha shows.
template <typename DrawFn>
static void DrawPicture(const char *kind, const std::string &name, DrawFn draw)
{
    const float width = (float)vidConfig.displayWidth, height = (float)vidConfig.displayHeight;
    static const float grey[4] = { 0.3f, 0.3f, 0.3f, 1.0f };
    const auto drawFrame = [&](bool withPicture) {
        R_BeginFrame();
        R_AddCmdClearScreen(1.0f);
        R_AddCmdProjectionSet2D();
        R_AddCmdDrawStretchPic(0.0f, 0.0f, width, height, 0.0f, 0.0f, 1.0f, 1.0f, grey, rgp.whiteMaterial);
        if (withPicture)
            draw(width, height);
        R_EndFrameWithoutSwap();
        return ReadFrameBuffer();
    };
    try
    {
        const Pixels empty = drawFrame(false);
        const Pixels pixels = drawFrame(true);
        size_t changed = 0;
        for (size_t i = 0; i < pixels.bgr.size(); ++i)
            changed += pixels.bgr[i] != empty.bgr[i];
        const std::string path = MakeFileName(kind, name);
        SaveBmp(pixels, path);
        if (changed)
            printf("%s '%s': %s\n", kind, name.c_str(), path.c_str());
        else
            Fail(kind, name.c_str(), "nothing was drawn");
    }
    catch (const std::exception &error)
    {
        R_ComErrorCleanup();
        Fail(kind, name.c_str(), error.what());
    }
}

static void DrawPictures()
{
    for (const std::string &name : g_options.materials)
    {
        if (DB_IsXAssetDefault(ASSET_TYPE_MATERIAL, name.c_str()))
        {
            Fail("material", name.c_str(), "not in the loaded zones");
            continue;
        }
        const Material *material = Material_RegisterHandle(name.c_str());
        DrawPicture("material", name, [&](float width, float height) {
            const float size = (width < height ? width : height) * 0.8f;
            R_AddCmdDrawStretchPic((width - size) * 0.5f, (height - size) * 0.5f, size, size, 0.0f, 0.0f, 1.0f, 1.0f, nullptr, material);
        });
    }
    for (const std::string &text : g_options.texts)
    {
        const Font_s *font = R_RegisterFont(g_options.font.c_str());
        if (!font)
        {
            Fail("font", g_options.font.c_str(), "not in the loaded zones");
            break;
        }
        printf("text '%s': %i wide, %i high\n", text.c_str(), R_TextWidth(text.c_str(), 0, font), R_TextHeight(font));
        DrawPicture("text", text, [&](float, float) {
            // Plain, with a shadow, turned.
            const float line = (float)R_TextHeight(font);
            R_AddCmdDrawText(text.c_str(), 0x7FFFFFFF, font, 20.0f, 20.0f + line, 1.0f, 1.0f, 0.0f, nullptr, ITEM_TEXTSTYLE_NORMAL);
            R_AddCmdDrawText(text.c_str(), 0x7FFFFFFF, font, 20.0f, 40.0f + 3.0f * line, 1.0f, 1.0f, 0.0f, nullptr, ITEM_TEXTSTYLE_SHADOWED);
            R_AddCmdDrawText(text.c_str(), 0x7FFFFFFF, font, 20.0f, 60.0f + 5.0f * line, 1.0f, 1.0f, 20.0f, nullptr, ITEM_TEXTSTYLE_NORMAL);
        });
    }
}

// ---- command line ----

static bool ParseOptions(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::string option = argv[i];
        if (option == "-sm2")
        {
            g_options.device.shaderModel3 = false;
            continue;
        }
        if (i + 1 >= argc)
            return false;
        const std::string value = argv[++i];
        if (option == "-game")
            g_options.game = value;
        else if (option == "-language")
            g_options.language = value;
        else if (option == "-out")
            g_options.out = value;
        else if (option == "-font")
            g_options.font = value;
        else if (option == "-material")
            g_options.materials.push_back(value);
        else if (option == "-text")
            g_options.texts.push_back(value);
        else if (option == "-size")
        {
            if (sscanf(value.c_str(), "%ix%i", &g_options.device.width, &g_options.device.height) != 2)
                return false;
        }
        else if (option == "-zones")
        {
            for (size_t start = 0; start <= value.size();)
            {
                const size_t end = value.find(',', start) == std::string::npos ? value.size() : value.find(',', start);
                if (end > start)
                    g_options.zones.push_back(value.substr(start, end - start));
                start = end + 1;
            }
        }
        else
            return false;
    }
    if (g_options.game.empty())
        return false;
    return g_options.out.empty() ? g_options.materials.empty() && g_options.texts.empty() : true;
}

static int Run()
{
    DBHooks databaseHooks;
    databaseHooks.print = HostPrint;
    databaseHooks.error = DatabaseError;
    databaseHooks.basePath = GetBasePath;
    databaseHooks.languageFolder = GetLanguageFolder;
    DB_SetHooks(databaseHooks);

    GfxHost host;
    host.print = HostPrint;
    host.error = HostError;
    host.fatalInitError = HostFatal;
    host.allowWindowed = true;
    R_SetHost(host);

    try
    {
        if (!R_InitForTool(g_options.device, LoadZones))
            Fail("device", "Direct3D 9", "could not be started");
        else
            DrawPictures();
    }
    catch (const std::exception &error)
    {
        Fail("renderer", "start", error.what());
    }
    printf("%s: %i failures\n", g_failures ? "FAIL" : "OK", g_failures);
    fflush(stdout);
    return g_failures ? 1 : 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    if (!qos::ParseOptions(argc, argv))
    {
        printf("gfx_check -game <game folder> [-language english] [-zones a,b,c] [-sm2] [-size 640x480]\n"
               "          [-out <folder> [-material <name>]... [-text <text>]... [-font fonts/normalFont]]\n");
        return 2;
    }
    const int result = qos::Run();
    // Without unwinding the database thread and the device: the process ends here.
    std::_Exit(result);
}

#endif // QOS_GFX_CHECK
