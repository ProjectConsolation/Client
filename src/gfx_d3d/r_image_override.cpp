// After image_overrides.cpp, image_file.hpp and image_png.hpp of the Client mod.

#include "r_image_override.h"

#include "r_gfx.h"

// Not the older ones of the DirectX SDK, which wincodec.h would take
#include <../shared/dxgicommon.h>
#include <../shared/dxgiformat.h>
#include <../shared/dxgitype.h>
#include <../um/dcommon.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <zlib/zlib.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace qos
{

using ImageBytes = std::vector<uint8_t>;

constexpr size_t MAX_OVERRIDE_SIZE = 64 * 1024 * 1024;
constexpr uint32_t MAX_OVERRIDE_EDGE = 4096;
constexpr uint32_t FOURCC_DXT1 = 0x31545844, FOURCC_DXT3 = 0x33545844, FOURCC_DXT5 = 0x35545844, FOURCC_DX10 = 0x30315844;

// Where the file of an image is: loose, or in an archive.
struct OverrideSource
{
    std::string path;
    int32_t rank = 0; // the lowest one counts
    bool isInArchive = false;
    bool isDeflated = false;
    uint32_t offset = 0; // of the local header
    uint32_t packedSize = 0, size = 0;
    uint32_t extension = 0; // index into s_extensions
};

static const char *const s_extensions[] = { ".png", ".dds", ".iwi" };
static std::unordered_map<std::string, OverrideSource> s_overrides; // by lower case name without the extension
static std::vector<uint32_t> s_definition;                          // aligned for GfxImageLoadDef

static uint32_t Read32(std::span<const uint8_t> data, size_t offset)
{
    if (offset > data.size() || data.size() - offset < sizeof(uint32_t))
        throw std::runtime_error("the header is cut off");
    uint32_t value;
    memcpy(&value, &data[offset], sizeof(value));
    return value;
}

static std::string ToLower(std::string text)
{
    for (char &letter : text)
        letter = letter == '\\' ? '/' : (char)tolower((uint8_t)letter);
    return text;
}

// ---- which files there are ----

static void AddOverride(const std::string &file, OverrideSource source)
{
    const std::string name = ToLower(file);
    for (uint32_t i = 0; i < std::size(s_extensions); ++i)
    {
        if (!name.ends_with(s_extensions[i]))
            continue;
        source.extension = i;
        source.rank += (int32_t)i;
        const std::string key = name.substr(0, name.size() - strlen(s_extensions[i]));
        const auto known = s_overrides.find(key);
        if (known == s_overrides.end() || source.rank < known->second.rank)
            s_overrides[key] = source;
    }
}

// An .iwd is a zip archive: only its table at the end is read.
static void AddArchive(const std::filesystem::path &path)
{
    constexpr uint32_t END_SIGNATURE = 0x06054B50, ENTRY_SIGNATURE = 0x02014B50;
    constexpr size_t END_SIZE = 22, ENTRY_SIZE = 46, MAX_COMMENT = 65535;
    constexpr const char *FOLDER = "images/";
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const size_t fileSize = (size_t)file.tellg();
    ImageBytes tail(std::min(fileSize, END_SIZE + MAX_COMMENT));
    file.seekg((std::streamoff)(fileSize - tail.size()));
    if (tail.size() < END_SIZE || !file.read((char *)tail.data(), (std::streamsize)tail.size()))
        return;
    size_t end = tail.size() - END_SIZE;
    while (end && Read32(tail, end) != END_SIGNATURE)
        --end;
    if (Read32(tail, end) != END_SIGNATURE)
        return;
    ImageBytes table(Read32(tail, end + 12));
    file.seekg(Read32(tail, end + 16));
    if (table.empty() || !file.read((char *)table.data(), (std::streamsize)table.size()))
        return;
    for (size_t at = 0; at + ENTRY_SIZE <= table.size() && Read32(table, at) == ENTRY_SIGNATURE;)
    {
        const uint32_t method = Read32(table, at + 10) & 0xFFFF;
        const uint32_t nameLength = Read32(table, at + 28) & 0xFFFF;
        const uint32_t restLength = (Read32(table, at + 28) >> 16) + (Read32(table, at + 32) & 0xFFFF);
        if (at + ENTRY_SIZE + nameLength > table.size())
            return;
        const std::string name = ToLower(std::string((const char *)&table[at + ENTRY_SIZE], nameLength));
        if (name.starts_with(FOLDER) && (method == 0 || method == Z_DEFLATED))
        {
            OverrideSource source;
            source.path = path.string();
            source.rank = (int32_t)std::size(s_extensions); // loose files come first
            source.isInArchive = true;
            source.isDeflated = method == Z_DEFLATED;
            source.packedSize = Read32(table, at + 20);
            source.size = Read32(table, at + 24);
            source.offset = Read32(table, at + 42);
            AddOverride(name.substr(strlen(FOLDER)), source);
        }
        at += ENTRY_SIZE + nameLength + restLength;
    }
}

void R_InitImageOverrides(const std::string &folder)
{
    std::error_code error;
    const std::filesystem::path images = std::filesystem::path(folder) / "images";
    for (const auto &entry : std::filesystem::recursive_directory_iterator(images, error))
    {
        OverrideSource source;
        source.path = entry.path().string();
        if (entry.is_regular_file(error))
            AddOverride(std::filesystem::relative(entry.path(), images, error).generic_string(), source);
    }
    for (const auto &entry : std::filesystem::directory_iterator(folder, error))
        if (ToLower(entry.path().extension().string()) == ".iwd")
            AddArchive(entry.path());
    if (!s_overrides.empty())
        R_Printf(CON_CHANNEL_GFX, "%i images of the zones are replaced by files\n", (int32_t)s_overrides.size());
}

// The name of the file: what no file name may have, and % itself, as %XX.
static std::string GetFileName(const char *imageName)
{
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    for (const char *letter = imageName; *letter; ++letter)
    {
        const uint8_t c = (uint8_t)*letter;
        if (c < ' ' || c >= 127 || strchr(":*?\"<>|%", c))
            result += { '%', hex[c >> 4], hex[c & 15] };
        else
            result += (char)c;
    }
    return ToLower(result);
}

static ImageBytes ReadSource(const OverrideSource &source)
{
    std::ifstream file(source.path, std::ios::binary | std::ios::ate);
    const size_t fileSize = (size_t)file.tellg();
    if (!file)
        throw std::runtime_error("could not read it");
    size_t packedSize = fileSize;
    file.seekg(0);
    if (source.isInArchive)
    {
        constexpr size_t LOCAL_HEADER_SIZE = 30;
        uint8_t header[LOCAL_HEADER_SIZE];
        file.seekg(source.offset);
        if (!file.read((char *)header, sizeof(header)))
            throw std::runtime_error("the archive is damaged");
        file.seekg((std::streamoff)(header[26] | header[27] << 8) + (header[28] | header[29] << 8), std::ios::cur);
        packedSize = source.packedSize;
    }
    if (packedSize > MAX_OVERRIDE_SIZE || source.size > MAX_OVERRIDE_SIZE)
        throw std::runtime_error("the file is too large");
    ImageBytes packed(packedSize);
    if (!file.read((char *)packed.data(), (std::streamsize)packed.size()))
        throw std::runtime_error("could not read all of it");
    if (!source.isDeflated)
        return packed;
    ImageBytes data(source.size);
    z_stream stream{};
    stream.next_in = packed.data();
    stream.avail_in = (uInt)packed.size();
    stream.next_out = data.data();
    stream.avail_out = (uInt)data.size();
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
        throw std::runtime_error("could not unpack it");
    const int result = inflate(&stream, Z_FINISH);
    inflateEnd(&stream);
    if (result != Z_STREAM_END || stream.total_out != data.size())
        throw std::runtime_error("could not unpack it");
    return data;
}

// ---- formats ----

// Room for the pixels behind the header. levels 1: no smaller levels.
static uint8_t *BeginDefinition(uint32_t width, uint32_t height, uint32_t levels, bool isCube, uint32_t format, size_t size)
{
    s_definition.assign((sizeof(GfxImageLoadDef) + size + 3) / sizeof(uint32_t), 0);
    GfxImageLoadDef *const def = (GfxImageLoadDef *)s_definition.data();
    def->levelCount = (uint8_t)levels;
    def->flags = (uint8_t)(IMG_LOADFLAG_NOPICMIP | (levels == 1 ? IMG_LOADFLAG_NOMIPMAPS : 0) | (isCube ? IMG_LOADFLAG_CUBEMAP : 0));
    def->dimensions[0] = (int16_t)width;
    def->dimensions[1] = (int16_t)height;
    def->dimensions[2] = 1;
    def->format = format;
    def->resourceSize = (int32_t)size;
    return (uint8_t *)(def + 1);
}

static void CheckSize(uint32_t width, uint32_t height)
{
    if (!width || !height || width > MAX_OVERRIDE_EDGE || height > MAX_OVERRIDE_EDGE)
        throw std::runtime_error("the size must be 1 to 4096");
}

static size_t GetLevelSize(uint32_t format, uint32_t width, uint32_t height)
{
    if (format == D3DFMT_A8R8G8B8)
        return (size_t)width * height * 4;
    return (size_t)((width + 3) / 4) * ((height + 3) / 4) * (format == FOURCC_DXT1 ? 8 : 16);
}

static uint32_t GetFullLevelCount(uint32_t width, uint32_t height)
{
    uint32_t count = 1;
    for (uint32_t edge = std::max(width, height); edge > 1; edge /= 2)
        ++count;
    return count;
}

static void DecodePng(std::span<const uint8_t> file)
{
    using Microsoft::WRL::ComPtr;
    struct ComScope
    {
        HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ~ComScope()
        {
            if (SUCCEEDED(result))
                CoUninitialize();
        }
    } comScope;
    const auto check = [](HRESULT result) {
        if (FAILED(result))
            throw std::runtime_error("Windows could not decode it");
    };
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf())));
    ComPtr<IWICStream> stream;
    check(factory->CreateStream(stream.GetAddressOf()));
    check(stream->InitializeFromMemory((BYTE *)file.data(), (DWORD)file.size()));
    ComPtr<IWICBitmapDecoder> decoder;
    check(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf()));
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0, frame.GetAddressOf()));
    UINT width = 0, height = 0;
    check(frame->GetSize(&width, &height));
    CheckSize(width, height);
    ComPtr<IWICFormatConverter> converter;
    check(factory->CreateFormatConverter(converter.GetAddressOf()));
    check(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
        WICBitmapPaletteTypeCustom));
    // There are no smaller levels in it and none are made up.
    const size_t size = GetLevelSize(D3DFMT_A8R8G8B8, width, height);
    uint8_t *const pixels = BeginDefinition(width, height, 1, false, D3DFMT_A8R8G8B8, size);
    check(converter->CopyPixels(nullptr, width * 4, (UINT)size, pixels));
}

static void DecodeDds(std::span<const uint8_t> file)
{
    constexpr uint32_t DDS_SIGNATURE = 0x20534444, CAPS2_CUBE = 0x200, CAPS2_ALL_FACES = 0xFC00, CAPS2_VOLUME = 0x200000;
    constexpr uint32_t PIXELS_FOURCC = 0x4, PIXELS_RGB = 0x40;
    if (Read32(file, 0) != DDS_SIGNATURE || Read32(file, 4) != 124 || Read32(file, 76) != 32)
        throw std::runtime_error("the DDS header is wrong");
    const uint32_t width = Read32(file, 16), height = Read32(file, 12), caps2 = Read32(file, 112);
    CheckSize(width, height);
    if (Read32(file, 24) > 1 || caps2 & CAPS2_VOLUME)
        throw std::runtime_error("volume textures are not supported");
    bool isCube = caps2 & CAPS2_CUBE;
    if (isCube && (caps2 & CAPS2_ALL_FACES) != CAPS2_ALL_FACES)
        throw std::runtime_error("a cube map needs all six faces");
    uint32_t format = D3DFMT_A8R8G8B8;
    bool isRgba = false, isOpaque = false;
    size_t start = 128;
    if (Read32(file, 80) & PIXELS_FOURCC)
    {
        format = Read32(file, 84);
        if (format == FOURCC_DX10)
        {
            constexpr uint32_t ALPHA_PREMULTIPLIED = 2, ALPHA_OPAQUE = 3;
            if (Read32(file, 132) != 3 || Read32(file, 140) != 1 || Read32(file, 144) == ALPHA_PREMULTIPLIED)
                throw std::runtime_error("this kind of DX10 texture is not supported");
            isCube = Read32(file, 136) & 4;
            isOpaque = Read32(file, 144) == ALPHA_OPAQUE;
            start = 148;
            switch (Read32(file, 128)) // DXGI_FORMAT
            {
            case 71: format = FOURCC_DXT1; break;
            case 74: format = FOURCC_DXT3; break;
            case 77: format = FOURCC_DXT5; break;
            case 28: format = D3DFMT_A8R8G8B8; isRgba = true; break;
            case 87: format = D3DFMT_A8R8G8B8; break;
            case 88: format = D3DFMT_A8R8G8B8; isOpaque = true; break;
            default: throw std::runtime_error("the format must be BC1, BC2, BC3, RGBA8 or BGRA8");
            }
        }
        else if (format != FOURCC_DXT1 && format != FOURCC_DXT3 && format != FOURCC_DXT5)
            throw std::runtime_error("the format must be DXT1, DXT3 or DXT5");
    }
    else
    {
        const uint32_t red = Read32(file, 92), green = Read32(file, 96), blue = Read32(file, 100), alpha = Read32(file, 104);
        isRgba = red == 0xFF && blue == 0xFF0000;
        if (!(Read32(file, 80) & PIXELS_RGB) || Read32(file, 88) != 32 || green != 0xFF00
            || (!isRgba && !(red == 0xFF0000 && blue == 0xFF)) || (alpha && alpha != 0xFF000000))
        {
            throw std::runtime_error("uncompressed pixels must be RGBA8 or BGRA8");
        }
        isOpaque = !alpha;
    }
    if (isCube && width != height)
        throw std::runtime_error("the faces of a cube map must be square");
    // The number of levels follows from the size when the texture is made: a chain that ends early would not do.
    const uint32_t levels = std::max(1u, Read32(file, 28));
    if (levels != 1 && (levels != GetFullLevelCount(width, height) || width & (width - 1) || height & (height - 1)))
        throw std::runtime_error("it needs all smaller levels and sizes that are powers of two, or a single level");
    std::vector<size_t> sizes, offsets;
    size_t faceSize = 0;
    for (uint32_t level = 0; level < levels; ++level)
    {
        offsets.push_back(faceSize);
        sizes.push_back(GetLevelSize(format, std::max(1u, width >> level), std::max(1u, height >> level)));
        faceSize += sizes.back();
    }
    const size_t faces = isCube ? 6 : 1;
    if (faceSize * faces != file.size() - start)
        throw std::runtime_error("the file has the wrong size");
    // The file has face after face, largest level first; the game level after level, smallest first.
    uint8_t *out = BeginDefinition(width, height, levels, isCube, format, faceSize * faces);
    for (uint32_t level = levels; level-- > 0;)
    {
        for (size_t face = 0; face < faces; ++face)
        {
            memcpy(out, &file[start + face * faceSize + offsets[level]], sizes[level]);
            for (size_t i = 0; format == D3DFMT_A8R8G8B8 && i < sizes[level]; i += 4)
            {
                if (isRgba)
                    std::swap(out[i], out[i + 2]);
                if (isOpaque)
                    out[i + 3] = 255;
            }
            out += sizes[level];
        }
    }
}

// Version 6, as in CoD4. The pixels are in the same order as in a zone.
static void DecodeIwi(std::span<const uint8_t> file)
{
    constexpr size_t HEADER_SIZE = 28;
    constexpr uint8_t FORMAT_DXT1 = 11, FORMAT_DXT5 = 13, FLAG_NOMIPMAPS = 2, KNOWN_FLAGS = 0xC7;
    if (file.size() < HEADER_SIZE || memcmp(file.data(), "IWi\x06", 4))
        throw std::runtime_error("it must be an IWI of version 6");
    const uint32_t width = Read32(file, 6) & 0xFFFF, height = Read32(file, 8) & 0xFFFF, depth = Read32(file, 10) & 0xFFFF;
    CheckSize(width, height);
    if (depth != 1 || file[5] & ~KNOWN_FLAGS || file[4] < FORMAT_DXT1 || file[4] > FORMAT_DXT5)
        throw std::runtime_error("only flat images and cube maps in DXT1, DXT3 or DXT5 are supported");
    static constexpr uint32_t formats[] = { FOURCC_DXT1, FOURCC_DXT3, FOURCC_DXT5 };
    const uint32_t format = formats[file[4] - FORMAT_DXT1];
    const bool isCube = file[5] & IMG_LOADFLAG_CUBEMAP;
    const uint32_t levels = file[5] & FLAG_NOMIPMAPS ? 1 : GetFullLevelCount(width, height);
    size_t size = 0;
    for (uint32_t level = 0; level < levels; ++level)
        size += GetLevelSize(format, std::max(1u, width >> level), std::max(1u, height >> level)) * (isCube ? 6 : 1);
    if (size != file.size() - HEADER_SIZE)
        throw std::runtime_error("the file has the wrong size");
    memcpy(BeginDefinition(width, height, levels, isCube, format, size), &file[HEADER_SIZE], size);
}

const GfxImageLoadDef *R_GetImageOverride(GfxImage *image)
{
    if (s_overrides.empty() || !image->name)
        return nullptr;
    const auto found = s_overrides.find(GetFileName(image->name));
    if (found == s_overrides.end())
        return nullptr;
    try
    {
        const ImageBytes file = ReadSource(found->second);
        static constexpr void (*decoders[])(std::span<const uint8_t>) = { DecodePng, DecodeDds, DecodeIwi };
        decoders[found->second.extension](file);
        const GfxImageLoadDef *const def = (const GfxImageLoadDef *)s_definition.data();
        if (image->mapType != (def->flags & IMG_LOADFLAG_CUBEMAP ? MAPTYPE_CUBE : MAPTYPE_2D))
            throw std::runtime_error("the image of the zone is of another kind (flat or cube)");
        image->width = (uint16_t)def->dimensions[0];
        image->height = (uint16_t)def->dimensions[1];
        image->depth = 1;
        image->noPicmip = true;
        return def;
    }
    catch (const std::exception &error)
    {
        R_Printf(CON_CHANNEL_GFX, "^3The image %s from %s is not used: %s\n", image->name, found->second.path.c_str(), error.what());
        return nullptr;
    }
}

} // namespace qos
