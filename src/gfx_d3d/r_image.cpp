#include "r_gfx.h"
#include "r_image_override.h"

#include "database/zone/zone_registry.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <unordered_set>
#include <vector>

namespace qos
{

GfxImage g_progImages[IMAGE_PROG_COUNT];

// 0x1055DD40
static const char *const s_imageProgNames[IMAGE_PROG_COUNT] = {
    "$shadow_cookie", "$shadow_cookie_blur", "$shadowmap_sun", "$shadowmap_spot", "$shadowmap_playersun", "$floatz",
    "$post_effect_src", "$post_effect_godrays", "$post_effect_0", "$post_effect_1", "$pingpong_0", "$pingpong_1",
    "$resolved_post_sun", "$resolved_scene", "$savedscreen", "$raw", "$model_lighting0", "$model_lighting1",
    "$video_camera", "$video_camera_floatz", "$video_camera_mirror", "$mobile_phone_screen", "$frame_buffer_0",
    "$frame_buffer_1",
};

struct GfxPicmipLevels // 0x11057270
{
    int32_t color;
    int32_t bump;
    int32_t specular;
};
static GfxPicmipLevels s_picmip;

// The textures that exist. An image of a zone has either its loadDef or its texture in the same union;
// both live at the same time, so an address in this set can only be a texture.
static std::unordered_set<const void *> s_textures;
static std::mutex s_texturesLock;

static void AddTexture(GfxImage *image, IUnknown *texture)
{
    image->texture.basemap = texture;
    std::lock_guard lock(s_texturesLock);
    s_textures.insert(texture);
}

size_t Image_GetTextureCount()
{
    std::lock_guard lock(s_texturesLock);
    return s_textures.size();
}

bool Image_HasTexture(const GfxImage *image)
{
    if (!image->texture.basemap)
        return false;
    std::lock_guard lock(s_texturesLock);
    return s_textures.contains(image->texture.basemap);
}

void Image_Release(GfxImage *image)
{
    if (!Image_HasTexture(image))
        return;
    IUnknown *texture = (IUnknown *)image->texture.basemap;
    {
        std::lock_guard lock(s_texturesLock);
        s_textures.erase(texture);
    }
    texture->Release();
    image->texture.basemap = nullptr;
    image->cardMemory[0] = 0;
    image->cardMemory[1] = 0;
    image->mapType = MAPTYPE_NONE;
}

static bool IsDxt(D3DFORMAT format)
{
    return format == D3DFMT_DXT1 || format == D3DFMT_DXT3 || format == D3DFMT_DXT5;
}

// jb_mp_s: 0x10381D20
uint32_t Image_GetCardMemoryAmountForMipLevel(D3DFORMAT format, uint32_t mipWidth, uint32_t mipHeight, uint32_t mipDepth)
{
    const uint32_t blocks = mipDepth * ((mipHeight + 3) >> 2) * ((mipWidth + 3) >> 2);
    const uint32_t pixels = mipDepth * mipHeight * mipWidth;
    switch (format)
    {
    case D3DFMT_DXT1: return 8 * blocks;
    case D3DFMT_DXT3:
    case D3DFMT_DXT5: return 16 * blocks;
    case D3DFMT_A8R8G8B8:
    case D3DFMT_X8R8G8B8:
    case D3DFMT_D24S8:
    case D3DFMT_G16R16F:
    case D3DFMT_R32F: return 4 * pixels;
    case D3DFMT_A8L8:
    case D3DFMT_D16: return 2 * pixels;
    case D3DFMT_A8:
    case D3DFMT_L8: return pixels;
    default: return 0;
    }
}

// jb_mp_s: 0x10381E20
static uint32_t Image_GetCardMemoryAmount(uint32_t flags, D3DFORMAT format, uint32_t width, uint32_t height, uint32_t depth)
{
    uint32_t amount = Image_GetCardMemoryAmountForMipLevel(format, width, height, depth);
    if (!(flags & IMAGE_FLAG_NOMIPMAPS))
    {
        while (width + height + depth > 3)
        {
            width = std::max(width >> 1, 1u);
            height = std::max(height >> 1, 1u);
            depth = std::max(depth >> 1, 1u);
            amount += Image_GetCardMemoryAmountForMipLevel(format, width, height, depth);
        }
    }
    return flags & IMAGE_FLAG_CUBEMAP ? 6 * amount : amount;
}

// jb_mp_s: 0x10381EB0
void Image_TrackTexture(GfxImage *image, uint32_t flags, D3DFORMAT format, int32_t width, int32_t height, int32_t depth)
{
    for (int32_t platform = 0; platform < 2; ++platform)
    {
        const int32_t picmip = flags & IMAGE_FLAG_NOPICMIP ? 0 : image->picmip[platform];
        image->cardMemory[platform] = (int32_t)Image_GetCardMemoryAmount(flags, format, std::max(width >> picmip, 1),
            std::max(height >> picmip, 1), std::max(depth >> picmip, 1));
    }
}

// jb_mp_s: 0x103ADC00
void Image_Create2DTexture_PC(GfxImage *image, uint16_t width, uint16_t height, int32_t mipmapCount, uint32_t flags, D3DFORMAT format)
{
    image->width = width;
    image->height = height;
    image->depth = 1;
    image->mapType = MAPTYPE_2D;
    DWORD usage = 0;
    if (flags & IMAGE_FLAG_RENDERTARGET)
    {
        const bool isDepth = format == D3DFMT_D24S8 || format == D3DFMT_D24X8 || format == D3DFMT_D16;
        usage = isDepth ? D3DUSAGE_DEPTHSTENCIL : D3DUSAGE_RENDERTARGET;
    }
    else if (flags & IMAGE_FLAG_DYNAMIC)
    {
        usage = D3DUSAGE_DYNAMIC;
    }
    D3DPOOL pool = usage ? D3DPOOL_DEFAULT : D3DPOOL_MANAGED;
    if (flags & IMAGE_FLAG_SYSTEMMEM)
        pool = D3DPOOL_SYSTEMMEM;
    std::lock_guard lock(g_dxDeviceLock);
    IDirect3DTexture9 *texture = nullptr;
    const HRESULT hr = dx.device->CreateTexture(width, height, mipmapCount, usage, format, pool, &texture, nullptr);
    if (FAILED(hr))
        R_Error(GFX_ERR_DROP, "Create2DTexture( %s, %i, %i, %i, %i ) failed: %08x = %s", image->name, image->width,
            image->height, 0, format, hr, R_ErrorDescription(hr));
    AddTexture(image, texture);
}

// jb_mp_s: 0x103ADB40
void Image_Create3DTexture_PC(GfxImage *image, uint16_t width, uint16_t height, uint16_t depth, int32_t mipmapCount, uint32_t flags, D3DFORMAT format)
{
    (void)flags; // always managed, as in the DLL
    image->width = width;
    image->height = height;
    image->depth = depth;
    image->mapType = MAPTYPE_3D;
    std::lock_guard lock(g_dxDeviceLock);
    IDirect3DVolumeTexture9 *texture = nullptr;
    const HRESULT hr = dx.device->CreateVolumeTexture(width, height, depth, mipmapCount, 0, format, D3DPOOL_MANAGED, &texture, nullptr);
    if (FAILED(hr))
        R_Error(GFX_ERR_DROP, "Create3DTexture( %s, %i, %i, %i, %i, %i ) failed: %08x = %s", image->name, image->width,
            image->height, image->depth, 0, format, hr, R_ErrorDescription(hr));
    AddTexture(image, texture);
}

// jb_mp_s: 0x103ADA90
void Image_CreateCubeTexture_PC(GfxImage *image, uint16_t edgeLength, int32_t mipmapCount, D3DFORMAT format)
{
    image->width = edgeLength;
    image->height = edgeLength;
    image->depth = 1;
    image->mapType = MAPTYPE_CUBE;
    if (!gfxMetrics.canMipCubemaps)
        mipmapCount = 1;
    std::lock_guard lock(g_dxDeviceLock);
    IDirect3DCubeTexture9 *texture = nullptr;
    const HRESULT hr = dx.device->CreateCubeTexture(edgeLength, mipmapCount, 0, format, D3DPOOL_MANAGED, &texture, nullptr);
    if (FAILED(hr))
        R_Error(GFX_ERR_DROP, "CreateCubeTexture ( %s, %i, %i, %i ) failed: %08x = %s", image->name, image->width, 0,
            format, hr, R_ErrorDescription(hr));
    AddTexture(image, texture);
}

// jb_mp_s: 0x10381F50
void Image_Setup(GfxImage *image, uint16_t width, uint16_t height, uint16_t depth, uint32_t flags, D3DFORMAT format)
{
    image->width = width;
    image->height = height;
    image->depth = depth;
    const int32_t mipmapCount = flags & IMAGE_FLAG_NOMIPMAPS ? 1 : 0;
    if (flags & IMAGE_FLAG_CUBEMAP)
        Image_CreateCubeTexture_PC(image, width, mipmapCount, format);
    else if (flags & IMAGE_FLAG_VOLUMEMAP)
        Image_Create3DTexture_PC(image, width, height, depth, mipmapCount, flags, format);
    else
        Image_Create2DTexture_PC(image, width, height, mipmapCount, flags, format);
    Image_TrackTexture(image, flags, format, width, height, depth);
}

// jb_mp_s: 0x103AD9E0
void Image_SetupProg(GfxProgImage prog, uint8_t category, uint8_t semantic)
{
    GfxImage *image = &g_progImages[prog];
    image->name = s_imageProgNames[prog];
    image->category = category;
    image->semantic = semantic;
}

struct MipLayout
{
    uint32_t rowBytes;
    uint32_t rows;
};

static MipLayout GetMipLayout(D3DFORMAT format, uint32_t width, uint32_t height)
{
    switch (format)
    {
    case D3DFMT_DXT1: return { 8 * ((width + 3) >> 2), (height + 3) >> 2 };
    case D3DFMT_DXT3:
    case D3DFMT_DXT5: return { 16 * ((width + 3) >> 2), (height + 3) >> 2 };
    case D3DFMT_A8R8G8B8:
    case D3DFMT_X8R8G8B8: return { 4 * width, height };
    case D3DFMT_A8L8: return { 2 * width, height };
    case D3DFMT_A8:
    case D3DFMT_L8: return { width, height };
    default: return { 0, 0 }; // the DLL copies nothing for other formats
    }
}

// jb_mp_s: 0x10381B60
static void Image_CopyRows(const MipLayout &layout, const uint8_t *source, int32_t destPitch, uint8_t *dest)
{
    if ((uint32_t)destPitch == layout.rowBytes)
    {
        memcpy(dest, source, (size_t)layout.rowBytes * layout.rows);
        return;
    }
    for (uint32_t row = 0; row < layout.rows; ++row)
        memcpy(dest + (ptrdiff_t)destPitch * row, source + (size_t)layout.rowBytes * row, layout.rowBytes);
}

// jb_mp_s: 0x10381FD0
static void Image_Upload3D(const GfxImage *image, D3DFORMAT format, uint32_t mipLevel, const uint8_t *data)
{
    const uint32_t width = std::max(image->width >> mipLevel, 1);
    const uint32_t height = std::max(image->height >> mipLevel, 1);
    const uint32_t depth = std::max(image->depth >> mipLevel, 1);
    const MipLayout layout = GetMipLayout(format, width, height);
    IDirect3DVolumeTexture9 *texture = (IDirect3DVolumeTexture9 *)image->texture.basemap;
    D3DLOCKED_BOX box;
    if (FAILED(texture->LockBox(mipLevel, &box, nullptr, 0)))
        return;
    for (uint32_t slice = 0; slice < depth; ++slice)
        Image_CopyRows(layout, data + (size_t)layout.rowBytes * layout.rows * slice, box.RowPitch,
            (uint8_t *)box.pBits + (size_t)box.SlicePitch * slice);
    texture->UnlockBox(mipLevel);
}

// jb_mp_s: 0x103820D0
static void Image_Upload2D(const GfxImage *image, D3DFORMAT format, D3DCUBEMAP_FACES face, uint32_t mipLevel, const uint8_t *data)
{
    const uint32_t width = std::max(image->width >> mipLevel, 1);
    const uint32_t height = std::max(image->height >> mipLevel, 1);
    const MipLayout layout = GetMipLayout(format, width, height);
    D3DLOCKED_RECT rect;
    if (image->mapType == MAPTYPE_2D)
    {
        IDirect3DTexture9 *texture = (IDirect3DTexture9 *)image->texture.basemap;
        if (FAILED(texture->LockRect(mipLevel, &rect, nullptr, 0)))
            return;
        Image_CopyRows(layout, data, rect.Pitch, (uint8_t *)rect.pBits);
        texture->UnlockRect(mipLevel);
    }
    else
    {
        IDirect3DCubeTexture9 *texture = (IDirect3DCubeTexture9 *)image->texture.basemap;
        if (FAILED(texture->LockRect(face, mipLevel, &rect, nullptr, 0)))
            return;
        Image_CopyRows(layout, data, rect.Pitch, (uint8_t *)rect.pBits);
        texture->UnlockRect(face, mipLevel);
    }
}

// jb_mp_s: 0x103821F0
void Image_UploadData(const GfxImage *image, D3DFORMAT format, D3DCUBEMAP_FACES face, uint32_t mipLevel, const uint8_t *data)
{
    if (image->mapType == MAPTYPE_CUBE && mipLevel && !gfxMetrics.canMipCubemaps)
        return;
    if (image->mapType == MAPTYPE_3D)
        Image_Upload3D(image, format, mipLevel, data);
    else
        Image_Upload2D(image, format, face, mipLevel, data);
}

// jb_mp_s: 0x103AD930
static int32_t Image_GetPicmip(GfxImage *image)
{
    int32_t picmip;
    if (image->semantic == TS_COLOR_MAP || (image->semantic >= TS_WATER_MAP && image->semantic <= 28))
        picmip = s_picmip.color;
    else if (image->semantic == TS_NORMAL_MAP)
        picmip = s_picmip.bump;
    else if (image->semantic == TS_SPECULAR_MAP)
        picmip = s_picmip.specular;
    else
    {
        image->picmip[0] = 0;
        image->picmip[1] = 0;
        return 0;
    }
    image->picmip[0] = (uint8_t)std::clamp(picmip, 0, 3);
    image->picmip[1] = 2;
    return image->picmip[0];
}

// jb_mp_s: 0x103ADD20
void Load_Texture(GfxImage *image)
{
    // Images of other zones, and those made by the renderer, have no loadDef.
    if (!image->texture.loadDef || Image_HasTexture(image))
        return;
    if (!dx.device)
    {
        image->texture.basemap = nullptr;
        return;
    }
    const GfxImageLoadDef *loadDef = image->texture.loadDef;
    if (const GfxImageLoadDef *const replacement = R_GetImageOverride(image))
        loadDef = replacement;
    image->texture.basemap = nullptr;
    const D3DFORMAT format = (D3DFORMAT)loadDef->format;
    const int32_t fullWidth = loadDef->dimensions[0];
    const int32_t fullHeight = loadDef->dimensions[1];
    if (!loadDef->resourceSize)
    {
        image->cardMemory[0] = 0;
        image->cardMemory[1] = 0;
        if (image->category != IMG_CATEGORY_WATER)
            R_Error(GFX_ERR_DROP, "Couldn't load image '%s'\n", image->name);
        Image_Create2DTexture_PC(image, (uint16_t)fullWidth, (uint16_t)fullHeight, loadDef->levelCount, 0, format);
        return;
    }

    const int32_t fullDepth = std::max<int32_t>(image->depth, 1);
    int32_t mipCount = 1;
    if (!(loadDef->flags & IMG_LOADFLAG_NOMIPMAPS))
        for (int32_t size = 1; size < fullWidth || size < fullHeight || size < image->depth; size *= 2)
            ++mipCount;

    // SUQOS: DEVIATION - the DLL also works out a picmip for volume maps, which it then only half applies.
    int32_t picmip = 0;
    if (image->mapType != MAPTYPE_3D && !loadDef->levelCount && std::min(fullWidth, fullHeight) > 32 && !(loadDef->flags & IMG_LOADFLAG_NOPICMIP))
        picmip = Image_GetPicmip(image);
    const uint16_t width = (uint16_t)std::max(fullWidth >> picmip, 1);
    const uint16_t height = (uint16_t)std::max(fullHeight >> picmip, 1);

    int32_t faceCount = 1;
    if (image->mapType == MAPTYPE_2D)
    {
        Image_Create2DTexture_PC(image, width, height, loadDef->levelCount, 0, format);
    }
    else if (image->mapType == MAPTYPE_3D)
    {
        Image_Create3DTexture_PC(image, (uint16_t)fullWidth, (uint16_t)fullHeight, (uint16_t)loadDef->dimensions[2],
            loadDef->levelCount, 0, format);
    }
    else
    {
        Image_CreateCubeTexture_PC(image, width, loadDef->levelCount, format);
        faceCount = 6;
    }

    // The smallest level comes first. Those left out by picmip are at the end.
    const uint8_t *data = loadDef->Data();
    for (int32_t mip = mipCount - 1; mip >= picmip; --mip)
    {
        for (int32_t face = 0; face < faceCount; ++face)
        {
            Image_UploadData(image, format, (D3DCUBEMAP_FACES)face, (uint32_t)(mip - picmip), data);
            data += Image_GetCardMemoryAmountForMipLevel(format, std::max(fullWidth >> mip, 1), std::max(fullHeight >> mip, 1),
                std::max(fullDepth >> mip, 1));
        }
    }
}

// jb_mp_s: 0x103AE010
void R_InitImages()
{
    rgp.whiteImage = DB_FindXAsset<GfxImage>(ASSET_TYPE_IMAGE, "$white");
    rgp.blackImage = DB_FindXAsset<GfxImage>(ASSET_TYPE_IMAGE, "$black");
    rgp.grayImage = DB_FindXAsset<GfxImage>(ASSET_TYPE_IMAGE, "$gray");
    rgp.identityNormalMapImage = DB_FindXAsset<GfxImage>(ASSET_TYPE_IMAGE, "$identitynormalmap");
}

static int32_t R_AvailableTextureMemory()
{
    // SUQOS: DEVIATION - 0x1036C290 also asks DirectDraw for the size of the video memory, to lower the
    // value for old drivers that count system memory too.
    const int32_t megabytes = (int32_t)(dx.device->GetAvailableTextureMem() >> 20);
    R_Printf(CON_CHANNEL_GFX, "DirectX reports %i MB of available texture memory, but wouldn't tell available video memory.\n", megabytes);
    return megabytes;
}

// jb_mp_s: 0x103AE3A0
void R_SetPicmip()
{
    const int32_t textureMemory = R_AvailableTextureMemory();
    if (rdv.r_picmip_manual.current.enabled)
    {
        R_Printf(CON_CHANNEL_GFX, "Picmip is set manually.\n");
        s_picmip = { rdv.r_picmip.current.integer, rdv.r_picmip_bump.current.integer, rdv.r_picmip_spec.current.integer };
    }
    else
    {
        R_Printf(CON_CHANNEL_GFX, "Texture detail is set automatically.\n");
        if (textureMemory >= 300)
            s_picmip = { 0, 0, 0 };
        else if (textureMemory >= 240)
            s_picmip = { 0, 0, 1 };
        else if (textureMemory >= 190)
            s_picmip = { 0, 1, 1 };
        else if (textureMemory >= 150)
            s_picmip = { 1, 1, 1 };
        else if (textureMemory >= 130)
            s_picmip = { 1, 1, 2 };
        else if (textureMemory >= 120)
            s_picmip = { 1, 2, 2 };
        else
            s_picmip = { 2, 2, 2 };

        const int32_t systemMemory = g_gfxHost.getSystemMemoryMB ? g_gfxHost.getSystemMemoryMB() : 0x7FFFFFFF;
        const int32_t minPicmip = systemMemory < 384 ? 2 : systemMemory < 480 ? 1 : 0;
        if (s_picmip.color < minPicmip || s_picmip.bump < minPicmip || s_picmip.specular < minPicmip)
        {
            s_picmip.color = std::max(s_picmip.color, minPicmip);
            s_picmip.bump = std::max(s_picmip.bump, minPicmip);
            s_picmip.specular = std::max(s_picmip.specular, minPicmip);
            R_Printf(CON_CHANNEL_GFX, "Reducing texture detail based on total system memory of %i MB to improve load times.\n", systemMemory);
        }
    }
    R_SetDvarInt(&rdv.r_picmip, s_picmip.color);
    R_SetDvarInt(&rdv.r_picmip_bump, s_picmip.bump);
    R_SetDvarInt(&rdv.r_picmip_spec, s_picmip.specular);
    R_Printf(CON_CHANNEL_GFX, "Using picmip %i on most textures, %i on normal maps, and %i on specular maps\n",
        s_picmip.color, s_picmip.bump, s_picmip.specular);
}

// jb_mp_s: 0x103AE5E0
void R_SetTextureFilterDvars()
{
    const int32_t maxAnisotropy = std::max(std::min(rdv.r_texFilterAnisoMax.current.integer, gfxMetrics.maxAnisotropy), 1);
    const int32_t minAnisotropy = std::min(rdv.r_texFilterAnisoMin.current.integer, maxAnisotropy);
    const bool anisotropic = maxAnisotropy > 1;
    dx.anisotropicMinFilter = anisotropic && gfxMetrics.hasAnisotropicMinFilter ? D3DTEXF_ANISOTROPIC : D3DTEXF_LINEAR;
    dx.anisotropicMagFilter = anisotropic && gfxMetrics.hasAnisotropicMagFilter ? D3DTEXF_ANISOTROPIC : D3DTEXF_LINEAR;
    dx.linearMippedAnisotropy = minAnisotropy;
    dx.linearMippedMinFilter = minAnisotropy == 1 ? D3DTEXF_LINEAR : dx.anisotropicMinFilter;
    dx.linearMippedMagFilter = minAnisotropy == 1 ? D3DTEXF_LINEAR : dx.anisotropicMagFilter;
    dx.anisotropyFor2x = std::max(minAnisotropy, std::min(maxAnisotropy, 2));
    dx.anisotropyFor4x = std::max(minAnisotropy, std::min(maxAnisotropy, 4));
    dx.linearNonMippedMinFilter = D3DTEXF_LINEAR;
    dx.linearNonMippedMagFilter = D3DTEXF_LINEAR;
    dx.mipFilterMode = rdv.r_texFilterMipMode.current.integer;
    if (rdv.r_texFilterDisable.current.enabled)
    {
        dx.linearMippedAnisotropy = 1;
        dx.anisotropyFor2x = 1;
        dx.anisotropyFor4x = 1;
        dx.anisotropicMinFilter = D3DTEXF_POINT;
        dx.anisotropicMagFilter = D3DTEXF_POINT;
        dx.linearMippedMinFilter = D3DTEXF_POINT;
        dx.linearMippedMagFilter = D3DTEXF_POINT;
        dx.linearNonMippedMinFilter = D3DTEXF_POINT;
        dx.linearNonMippedMagFilter = D3DTEXF_POINT;
        dx.mipFilterMode = 3; // no mipmaps
    }
    dx.mipBias = rdv.r_texFilterMipBias.current.value;
}

// ---- imagelist ----

// jb_mp_s: 0x103AD880
static D3DFORMAT Image_GetFormat(const GfxImage *image)
{
    if (!Image_HasTexture(image))
        return D3DFMT_UNKNOWN;
    if (image->mapType == MAPTYPE_3D)
    {
        D3DVOLUME_DESC desc;
        return SUCCEEDED(((IDirect3DVolumeTexture9 *)image->texture.basemap)->GetLevelDesc(0, &desc)) ? desc.Format : D3DFMT_UNKNOWN;
    }
    D3DSURFACE_DESC desc;
    HRESULT hr;
    if (image->mapType == MAPTYPE_CUBE)
        hr = ((IDirect3DCubeTexture9 *)image->texture.basemap)->GetLevelDesc(0, &desc);
    else
        hr = ((IDirect3DTexture9 *)image->texture.basemap)->GetLevelDesc(0, &desc);
    return SUCCEEDED(hr) ? desc.Format : D3DFMT_UNKNOWN;
}

static const char *GetFormatName(D3DFORMAT format)
{
    switch (format)
    {
    case D3DFMT_A8R8G8B8: return "RGBA32";
    case D3DFMT_X8R8G8B8: return "RGB32 ";
    case D3DFMT_A8: return "A8    ";
    case D3DFMT_L8: return "L8    ";
    case D3DFMT_A8L8: return "AL16  ";
    case D3DFMT_R32F: return "R32F  ";
    case D3DFMT_DXT1: return "DXT1  ";
    case D3DFMT_DXT3: return "DXT3  ";
    case D3DFMT_DXT5: return "DXT5  ";
    default: return "";
    }
}

static void AddImageToList(void *asset, void *data)
{
    ((std::vector<const GfxImage *> *)data)->push_back((const GfxImage *)asset);
}

// jb_mp_s: 0x103AE080
void R_ImageList_f(bool all)
{
    static const char *const platformNames[2] = { "current", " min_pc" }; // 0x1055DDA0
    std::vector<const GfxImage *> images;
    DB_EnumXAssets(ASSET_TYPE_IMAGE, AddImageToList, &images, true);
    if (all)
        for (const GfxImage &image : g_progImages)
            if (image.mapType != MAPTYPE_NONE)
                images.push_back(&image);
    std::sort(images.begin(), images.end(),
        [](const GfxImage *a, const GfxImage *b) { return a->cardMemory[0] < b->cardMemory[0]; });

    R_Printf(CON_CHANNEL_GFX, "\n-fmt- -dimension-");
    for (const char *name : platformNames)
        R_Printf(CON_CHANNEL_GFX, "%s", name);
    R_Printf(CON_CHANNEL_GFX, "  --name-------\n");
    int32_t total[2]{};
    for (const GfxImage *image : images)
    {
        R_Printf(CON_CHANNEL_GFX, "%4i x %-4i ", image->width, image->height);
        R_Printf(CON_CHANNEL_GFX, "%s", GetFormatName(Image_GetFormat(image)));
        for (int32_t platform = 0; platform < 2; ++platform)
        {
            const float kilobytes = (float)image->cardMemory[platform] / 1024.0f;
            R_Printf(CON_CHANNEL_GFX, kilobytes >= 10.0f ? "%7.0fk" : "%7.1fk", kilobytes);
            total[platform] += image->cardMemory[platform];
        }
        R_Printf(CON_CHANNEL_GFX, "  %s\n", image->name);
    }
    R_Printf(CON_CHANNEL_GFX, " ---------\n");
    R_Printf(CON_CHANNEL_GFX, " %i total images\n", (int32_t)images.size());
    for (int32_t platform = 0; platform < 2; ++platform)
        R_Printf(CON_CHANNEL_GFX, " %5.1f MB %s total image size\n", (float)total[platform] / 1048576.0f, platformNames[platform]);
    R_Printf(CON_CHANNEL_GFX, "Related commands: meminfo, imagelist, gfx_world, gfx_model, cg_drawfps, com_statmon, tempmeminfo\n");
}

} // namespace qos
