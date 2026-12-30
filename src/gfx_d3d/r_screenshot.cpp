#include "r_screenshot.h"

#include <gfx_d3d/r_gfx.h>
#include <gfx_d3d/r_init.h>
#include <gfx_d3d/r_rendercmds.h>
#include <gfx_d3d/scene/r_scene_local.h>
#include <qcommon/com_base.h>

#include <windows.h>

// Not the older ones of the DirectX SDK, which wincodec.h would take
#include <../shared/dxgicommon.h>
#include <../shared/dxgiformat.h>
#include <../shared/dxgitype.h>
#include <../um/dcommon.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <vector>

namespace qos
{

enum class ScreenshotType : uint8_t
{
    Jpeg = 0,
    Tga = 1,
};

enum class ScreenshotMode : uint8_t
{
    None = 0,
    Levelshot = 1,
    Savegame = 2,
    Normal = 3,
};

struct ScreenshotRequest // 0x11A76370
{
    ScreenshotMode mode = ScreenshotMode::None;
    std::string path; // without a number and extension when there are several
    ScreenshotType type = ScreenshotType::Tga;
    int32_t left = 0;
    int32_t number = 0;
};
static ScreenshotRequest s_request;
static int32_t s_nextNumber; // 0x12B2C2FC
static uint32_t s_targetSize;

// ---- files ----

static bool WriteFile(const char *path, const void *header, size_t headerSize, const std::vector<uint8_t> &pixels)
{
    FILE *out = nullptr;
    if (fopen_s(&out, path, "wb") || !out)
        return false;
    const bool isWritten = fwrite(header, headerSize, 1, out) == 1 && fwrite(pixels.data(), pixels.size(), 1, out) == 1;
    fclose(out);
    return isWritten;
}

static bool WriteBmp(const char *path, uint32_t width, uint32_t height, const std::vector<uint8_t> &pixels)
{
    uint8_t header[sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)];
    BITMAPFILEHEADER file{};
    const BITMAPINFOHEADER info{ sizeof(info), (LONG)width, -(LONG)height, 1, 32, BI_RGB };
    file.bfType = 0x4D42;
    file.bfOffBits = sizeof(header);
    file.bfSize = (DWORD)(sizeof(header) + pixels.size());
    memcpy(header, &file, sizeof(file));
    memcpy(header + sizeof(file), &info, sizeof(info));
    return WriteFile(path, header, sizeof(header), pixels);
}

static std::vector<uint8_t> WithoutAlpha(const std::vector<uint8_t> &pixels)
{
    std::vector<uint8_t> colors;
    colors.reserve(pixels.size() / 4 * 3);
    for (size_t i = 0; i < pixels.size(); i += 4)
        colors.insert(colors.end(), &pixels[i], &pixels[i] + 3);
    return colors;
}

static bool WriteTga(const char *path, uint32_t width, uint32_t height, const std::vector<uint8_t> &pixels)
{
    constexpr uint8_t TYPE_RGB = 2, TOP_LEFT = 0x20;
    const uint8_t header[18] = { 0, 0, TYPE_RGB, 0, 0, 0, 0, 0, 0, 0, 0, 0, (uint8_t)width, (uint8_t)(width >> 8),
        (uint8_t)height, (uint8_t)(height >> 8), 24, TOP_LEFT };
    return WriteFile(path, header, sizeof(header), WithoutAlpha(pixels));
}

static bool WriteJpeg(const char *path, uint32_t width, uint32_t height, const std::vector<uint8_t> &pixels)
{
    using Microsoft::WRL::ComPtr;
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::vector<uint8_t> colors = WithoutAlpha(pixels);
    const auto write = [&] {
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
        return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf())))
            && SUCCEEDED(factory->CreateStream(stream.GetAddressOf()))
            && SUCCEEDED(stream->InitializeFromFilename(std::filesystem::path(path).c_str(), GENERIC_WRITE))
            && SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, encoder.GetAddressOf()))
            && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))
            && SUCCEEDED(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr)) && SUCCEEDED(frame->Initialize(nullptr))
            && SUCCEEDED(frame->SetSize(width, height)) && SUCCEEDED(frame->SetPixelFormat(&format))
            && SUCCEEDED(frame->WritePixels(height, width * 3, (UINT)colors.size(), colors.data())) && SUCCEEDED(frame->Commit())
            && SUCCEEDED(encoder->Commit());
    };
    const bool isWritten = write();
    if (SUCCEEDED(apartment))
        CoUninitialize();
    return isWritten;
}

// jb_mp_s: 0x1038BC20
static std::vector<uint8_t> ResizeBgra(const std::vector<uint8_t> &src, uint32_t srcW, uint32_t srcH, uint32_t dstW, uint32_t dstH)
{
    std::vector<uint8_t> dst((size_t)dstW * dstH * 4);
    for (uint32_t y = 0; y < dstH; ++y)
    {
        const float sy = ((float)y + 0.5f) * (float)srcH / (float)dstH - 0.5f;
        const uint32_t y0 = (uint32_t)std::clamp((int32_t)floorf(sy), 0, (int32_t)srcH - 1);
        const uint32_t y1 = std::min(y0 + 1, srcH - 1);
        const float fy = std::clamp(sy - (float)y0, 0.0f, 1.0f);
        for (uint32_t x = 0; x < dstW; ++x)
        {
            const float sx = ((float)x + 0.5f) * (float)srcW / (float)dstW - 0.5f;
            const uint32_t x0 = (uint32_t)std::clamp((int32_t)floorf(sx), 0, (int32_t)srcW - 1);
            const uint32_t x1 = std::min(x0 + 1, srcW - 1);
            const float fx = std::clamp(sx - (float)x0, 0.0f, 1.0f);
            const uint8_t *p00 = &src[((size_t)y0 * srcW + x0) * 4];
            const uint8_t *p10 = &src[((size_t)y0 * srcW + x1) * 4];
            const uint8_t *p01 = &src[((size_t)y1 * srcW + x0) * 4];
            const uint8_t *p11 = &src[((size_t)y1 * srcW + x1) * 4];
            uint8_t *out = &dst[((size_t)y * dstW + x) * 4];
            for (int c = 0; c < 4; ++c)
            {
                const float top = p00[c] + (p10[c] - p00[c]) * fx;
                const float bot = p01[c] + (p11[c] - p01[c]) * fx;
                out[c] = (uint8_t)std::clamp((int32_t)(top + (bot - top) * fy + 0.5f), 0, 255);
            }
        }
    }
    return dst;
}

void R_SaveScreenshot(const char *path)
{
    IDirect3DSurface9 *source = gfxRenderTargets[R_RENDERTARGET_FRAME_BUFFER].surface.color;
    D3DSURFACE_DESC desc;
    IDirect3DSurface9 *copy = nullptr;
    D3DLOCKED_RECT rect{};
    if (FAILED(source->GetDesc(&desc))
        || FAILED(dx.device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr)))
    {
        base::PrintError(0, "screenshot: no surface\n");
        return;
    }
    if (SUCCEEDED(dx.device->GetRenderTargetData(source, copy)) && SUCCEEDED(copy->LockRect(&rect, nullptr, D3DLOCK_READONLY)))
    {
        const size_t rowSize = (size_t)desc.Width * 4;
        std::vector<uint8_t> pixels(rowSize * desc.Height);
        for (uint32_t y = 0; y < desc.Height; ++y)
            memcpy(&pixels[rowSize * y], (const uint8_t *)rect.pBits + (size_t)rect.Pitch * y, rowSize);
        copy->UnlockRect();
        uint32_t width = desc.Width, height = desc.Height;
        if (s_targetSize)
        {
            pixels = ResizeBgra(pixels, width, height, s_targetSize, s_targetSize);
            width = height = s_targetSize;
            s_targetSize = 0;
        }
        const std::string extension = std::filesystem::path(path).extension().string();
        const auto write = extension == ".tga" ? WriteTga : extension == ".jpg" ? WriteJpeg : WriteBmp;
        if (write(path, width, height, pixels))
            base::Print(8, "Wrote %s\n", path);
        else
            base::PrintError(8, "Couldn't write %s\n", path);
    }
    copy->Release();
}

// ---- commands ----

static std::string GetScreenshotPath(const std::string &name, int32_t number, ScreenshotType type)
{
    char text[32];
    snprintf(text, sizeof(text), "%04i.%s", number, type == ScreenshotType::Tga ? "tga" : "jpg");
    return std::string(base::Dvar_Text("fs_screenshotPath")) + "/screenshots/" + name + text;
}

// jb_mp_s: 0x1038CC10
static void R_ScreenshotCommand(ScreenshotType type)
{
    constexpr int32_t MAX_NUMBER = 9999;
    if (s_request.left)
    {
        base::Print(8, "Screenshot: previous screenshot still active\n");
        return;
    }
    const int32_t argCount = base::Command_ArgCount();
    if (argCount == 1)
    {
        base::Print(8, "Screenshot: command needs the params \"levelshot\" or \"savegame\" \"filename\" or\n");
        base::Print(8, "Screenshot: \"filename\" count or [\"silent\"] count\n");
        return;
    }
    const std::string first = base::Command_Arg(1);
    if (first == "levelshot" && type == ScreenshotType::Tga)
    {
        if (!g_world || !g_world->baseName)
            return;
        s_request = { ScreenshotMode::Levelshot, g_world->baseName, ScreenshotType::Tga, 1, 0 };
        return;
    }
    if (first == "savegame" && argCount >= 3)
    {
        const char *name = base::Command_Arg(2);
        if (*name && type == ScreenshotType::Jpeg)
        {
            s_request = { ScreenshotMode::Savegame, name, ScreenshotType::Jpeg, 1, 0 };
            return;
        }
    }
    const bool isSilent = first == "silent";
    ScreenshotRequest request;
    request.mode = ScreenshotMode::Normal;
    request.type = type;
    if (argCount >= 3 && !isSilent)
    {
        request.path = first;
        request.left = std::max(atoi(base::Command_Arg(2)), 0);
    }
    else
    {
        request.path = "shot";
        request.left = std::max(atoi(base::Command_Arg(isSilent ? 2 : 1)), 0);
        std::error_code error;
        while (s_nextNumber <= MAX_NUMBER && std::filesystem::exists(GetScreenshotPath(request.path, s_nextNumber, type), error))
            ++s_nextNumber;
        if (s_nextNumber + request.left > MAX_NUMBER + 1)
        {
            base::Print(8, "ScreenShot: couldn't create a file with index %d\n", s_nextNumber + request.left - 1);
            return;
        }
        request.number = s_nextNumber;
        s_nextNumber += request.left;
    }
    if (request.path.find_first_of("/\\:") != std::string::npos)
        return;
    if (!isSilent)
        base::Print(8, "Screenshot: Capturing %d shots with path screenshots/%s\n", request.left, request.path.c_str());
    s_request = request;
}

void R_AddScreenshotCommands()
{
    base::Command_Add("screenshot", [] { R_ScreenshotCommand(ScreenshotType::Tga); });
    base::Command_Add("screenshotJpeg", [] { R_ScreenshotCommand(ScreenshotType::Jpeg); });
    base::Command_Add("TakeScreenshot", [] { base::Command_AddText("screenshot 1\n"); });
}

std::string R_TakeScreenshotRequest()
{
    if (!s_request.left)
        return "";
    std::string path;
    if (s_request.mode == ScreenshotMode::Levelshot)
    {
        path = std::string(base::Dvar_Text("fs_screenshotPath")) + "/levelshots/" + s_request.path + ".tga";
        s_targetSize = 128;
    }
    else if (s_request.mode == ScreenshotMode::Savegame)
    {
        path = std::string(base::Dvar_Text("fs_screenshotPath")) + "/" + s_request.path + ".jpg";
        s_targetSize = 512;
    }
    else
    {
        path = GetScreenshotPath(s_request.path, s_request.number++, s_request.type);
        s_targetSize = 0;
    }
    --s_request.left;
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), error);
    return path;
}

} // namespace qos
