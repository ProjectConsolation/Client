// What a frame tells Direct3D, as text: one call on each line, floats as the bits in hex, objects by the names of the
// assets. work/agent_render/d3dcmp.py runs the back end of the DLL on the same view and compares each draw call.
// The functions of the device are replaced in its table, so nothing of the renderer knows about it.

#ifdef QOS_SCENE_CHECK

#include "r_scene_local.h"

#include "database/zone/zone_registry.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace qos
{

// The places in the table of IDirect3DDevice9.
enum DeviceMethod : int32_t
{
    DEVICE_STRETCH_RECT = 34,
    DEVICE_SET_RENDER_TARGET = 37,
    DEVICE_SET_DEPTH_STENCIL_SURFACE = 39,
    DEVICE_CLEAR = 43,
    DEVICE_SET_VIEWPORT = 47,
    DEVICE_SET_RENDER_STATE = 57,
    DEVICE_SET_TEXTURE = 65,
    DEVICE_SET_SAMPLER_STATE = 69,
    DEVICE_SET_SCISSOR_RECT = 75,
    DEVICE_DRAW_PRIMITIVE = 81,
    DEVICE_DRAW_INDEXED_PRIMITIVE = 82,
    DEVICE_SET_VERTEX_SHADER = 92,
    DEVICE_SET_VERTEX_SHADER_CONSTANT_F = 94,
    DEVICE_SET_STREAM_SOURCE = 100,
    DEVICE_SET_PIXEL_SHADER = 107,
    DEVICE_SET_PIXEL_SHADER_CONSTANT_F = 109,
    DEVICE_METHOD_COUNT = 119,
};

static FILE *s_d3dLog;
static bool s_isLogging;
static void *s_originalMethods[DEVICE_METHOD_COUNT];
static std::unordered_map<const void *, std::string> s_objectNames;

static const char *GetObjectName(const void *object)
{
    if (!object)
        return "0";
    const auto found = s_objectNames.find(object);
    return found == s_objectNames.end() ? "?" : found->second.c_str();
}

static void WriteFloats(const char *what, UINT start, const float *data, UINT count)
{
    fprintf(s_d3dLog, "%s %u", what, start);
    for (UINT i = 0; i < 4 * count; ++i)
        fprintf(s_d3dLog, " %08x", ((const uint32_t *)data)[i]);
    fputc('\n', s_d3dLog);
}

static void WriteRect(const RECT *rect)
{
    if (rect)
        fprintf(s_d3dLog, " %li,%li,%li,%li", rect->left, rect->top, rect->right, rect->bottom);
    else
        fputs(" all", s_d3dLog);
}

// Calls the function of the device that was in the table.
template <typename... Args>
static HRESULT CallDevice(DeviceMethod method, IDirect3DDevice9 *device, Args... args)
{
    using Method = HRESULT(STDMETHODCALLTYPE *)(IDirect3DDevice9 *, Args...);
    return ((Method)s_originalMethods[method])(device, args...);
}

static HRESULT STDMETHODCALLTYPE LogStretchRect(IDirect3DDevice9 *device, IDirect3DSurface9 *source, const RECT *sourceRect,
    IDirect3DSurface9 *dest, const RECT *destRect, D3DTEXTUREFILTERTYPE filter)
{
    if (s_isLogging)
    {
        fprintf(s_d3dLog, "COPY %s %s %i", GetObjectName(source), GetObjectName(dest), filter);
        WriteRect(sourceRect);
        WriteRect(destRect);
        fputc('\n', s_d3dLog);
    }
    return CallDevice(DEVICE_STRETCH_RECT, device, source, sourceRect, dest, destRect, filter);
}

static HRESULT STDMETHODCALLTYPE LogSetRenderTarget(IDirect3DDevice9 *device, DWORD index, IDirect3DSurface9 *surface)
{
    if (s_isLogging)
        fprintf(s_d3dLog, "RT %lu %s\n", index, GetObjectName(surface));
    return CallDevice(DEVICE_SET_RENDER_TARGET, device, index, surface);
}

static HRESULT STDMETHODCALLTYPE LogSetDepthStencilSurface(IDirect3DDevice9 *device, IDirect3DSurface9 *surface)
{
    if (s_isLogging)
        fprintf(s_d3dLog, "DS %s\n", GetObjectName(surface));
    return CallDevice(DEVICE_SET_DEPTH_STENCIL_SURFACE, device, surface);
}

static HRESULT STDMETHODCALLTYPE LogClear(IDirect3DDevice9 *device, DWORD count, const D3DRECT *rects, DWORD flags, D3DCOLOR color,
    float z, DWORD stencil)
{
    if (s_isLogging)
        fprintf(s_d3dLog, "CLEAR %lu %lu %08lx %08x %lu\n", count, flags, color, *(const uint32_t *)&z, stencil);
    return CallDevice(DEVICE_CLEAR, device, count, rects, flags, color, z, stencil);
}

static HRESULT STDMETHODCALLTYPE LogSetViewport(IDirect3DDevice9 *device, const D3DVIEWPORT9 *viewport)
{
    if (s_isLogging)
        fprintf(s_d3dLog, "VP %lu %lu %lu %lu %08x %08x\n", viewport->X, viewport->Y, viewport->Width, viewport->Height,
            *(const uint32_t *)&viewport->MinZ, *(const uint32_t *)&viewport->MaxZ);
    return CallDevice(DEVICE_SET_VIEWPORT, device, viewport);
}

static HRESULT STDMETHODCALLTYPE LogSetRenderState(IDirect3DDevice9 *device, D3DRENDERSTATETYPE state, DWORD value)
{
    if (s_isLogging)
        fprintf(s_d3dLog, "RS %i %08lx\n", state, value);
    return CallDevice(DEVICE_SET_RENDER_STATE, device, state, value);
}

static HRESULT STDMETHODCALLTYPE LogSetTexture(IDirect3DDevice9 *device, DWORD sampler, IDirect3DBaseTexture9 *texture)
{
    if (s_isLogging)
        fprintf(s_d3dLog, "TX %lu %s\n", sampler, GetObjectName(texture));
    return CallDevice(DEVICE_SET_TEXTURE, device, sampler, texture);
}

static HRESULT STDMETHODCALLTYPE LogSetSamplerState(IDirect3DDevice9 *device, DWORD sampler, D3DSAMPLERSTATETYPE state, DWORD value)
{
    if (s_isLogging)
        fprintf(s_d3dLog, "SS %lu %i %08lx\n", sampler, state, value);
    return CallDevice(DEVICE_SET_SAMPLER_STATE, device, sampler, state, value);
}

static HRESULT STDMETHODCALLTYPE LogSetScissorRect(IDirect3DDevice9 *device, const RECT *rect)
{
    if (s_isLogging)
    {
        fputs("SC", s_d3dLog);
        WriteRect(rect);
        fputc('\n', s_d3dLog);
    }
    return CallDevice(DEVICE_SET_SCISSOR_RECT, device, rect);
}

static HRESULT STDMETHODCALLTYPE LogDrawPrimitive(IDirect3DDevice9 *device, D3DPRIMITIVETYPE type, UINT start, UINT count)
{
    if (s_isLogging)
        fprintf(s_d3dLog, "DRAW %i %u %u\n", type, start, count);
    return CallDevice(DEVICE_DRAW_PRIMITIVE, device, type, start, count);
}

// The vertices the call can use, from a buffer that the frame fills; nothing for the others.
static void WriteVertices(IDirect3DDevice9 *device, INT baseVertex, UINT minVertex, UINT vertexCount)
{
    IDirect3DVertexBuffer9 *buffer = nullptr;
    UINT offset, stride;
    if (vertexCount > 64 || FAILED(device->GetStreamSource(0, &buffer, &offset, &stride)) || !buffer)
        return;
    D3DVERTEXBUFFER_DESC desc;
    void *data;
    buffer->GetDesc(&desc);
    if (desc.Usage & D3DUSAGE_DYNAMIC
        && SUCCEEDED(buffer->Lock(offset + (baseVertex + minVertex) * stride, vertexCount * stride, &data, D3DLOCK_NOOVERWRITE)))
    {
        fprintf(s_d3dLog, "VERTICES %u", stride);
        for (UINT i = 0; i < vertexCount * stride / 4; ++i)
            fprintf(s_d3dLog, " %08x", ((const uint32_t *)data)[i]);
        fputc('\n', s_d3dLog);
        buffer->Unlock();
    }
    buffer->Release();
}

static HRESULT STDMETHODCALLTYPE LogDrawIndexedPrimitive(IDirect3DDevice9 *device, D3DPRIMITIVETYPE type, INT baseVertex, UINT minVertex,
    UINT vertexCount, UINT startIndex, UINT count)
{
    if (s_isLogging)
    {
        WriteVertices(device, baseVertex, minVertex, vertexCount);
        fprintf(s_d3dLog, "DRAWI %i %i %u %u %u %u\n", type, baseVertex, minVertex, vertexCount, startIndex, count);
    }
    return CallDevice(DEVICE_DRAW_INDEXED_PRIMITIVE, device, type, baseVertex, minVertex, vertexCount, startIndex, count);
}

static HRESULT STDMETHODCALLTYPE LogSetVertexShader(IDirect3DDevice9 *device, IDirect3DVertexShader9 *shader)
{
    if (s_isLogging)
        fprintf(s_d3dLog, "VS %s\n", GetObjectName(shader));
    return CallDevice(DEVICE_SET_VERTEX_SHADER, device, shader);
}

static HRESULT STDMETHODCALLTYPE LogSetPixelShader(IDirect3DDevice9 *device, IDirect3DPixelShader9 *shader)
{
    if (s_isLogging)
        fprintf(s_d3dLog, "PS %s\n", GetObjectName(shader));
    return CallDevice(DEVICE_SET_PIXEL_SHADER, device, shader);
}

static HRESULT STDMETHODCALLTYPE LogSetVertexShaderConstantF(IDirect3DDevice9 *device, UINT start, const float *data, UINT count)
{
    if (s_isLogging)
        WriteFloats("VC", start, data, count);
    return CallDevice(DEVICE_SET_VERTEX_SHADER_CONSTANT_F, device, start, data, count);
}

static HRESULT STDMETHODCALLTYPE LogSetPixelShaderConstantF(IDirect3DDevice9 *device, UINT start, const float *data, UINT count)
{
    if (s_isLogging)
        WriteFloats("PC", start, data, count);
    return CallDevice(DEVICE_SET_PIXEL_SHADER_CONSTANT_F, device, start, data, count);
}

static HRESULT STDMETHODCALLTYPE LogSetStreamSource(IDirect3DDevice9 *device, UINT stream, IDirect3DVertexBuffer9 *buffer, UINT offset,
    UINT stride)
{
    if (s_isLogging)
        fprintf(s_d3dLog, "SV %u %i %u %u\n", stream, buffer != nullptr, offset, stride);
    return CallDevice(DEVICE_SET_STREAM_SOURCE, device, stream, buffer, offset, stride);
}

template <typename T>
static std::vector<T *> GetLoadedAssets(XAssetType type)
{
    std::vector<void *> assets(DB_GetXAssetHandler(type).poolSize);
    const int32_t count = std::min(DB_GetAllXAssetOfType(type, assets.data(), (int32_t)assets.size()), (int32_t)assets.size());
    std::vector<T *> result;
    for (int32_t i = 0; i < count; ++i)
        result.push_back((T *)assets[i]);
    return result;
}

static void NameObject(const void *object, const std::string &name)
{
    if (object)
        s_objectNames.emplace(object, name); // the first name stays
}

static void NameObjects()
{
    for (int32_t i = 0; i < R_RENDERTARGET_COUNT; ++i)
    {
        const GfxRenderTarget &target = gfxRenderTargets[i];
        const std::string name = "target" + std::to_string(i);
        if (target.image)
            NameObject(target.image->texture.basemap, name);
        NameObject(target.surface.color, name);
        NameObject(target.surface.depthStencil, name + "depth");
        fprintf(s_d3dLog, "target %i %u %u %s %s %s\n", i, target.width, target.height,
            GetObjectName(target.image ? target.image->texture.basemap : nullptr), GetObjectName(target.surface.color),
            GetObjectName(target.surface.depthStencil));
    }
    for (const GfxImage *image : GetLoadedAssets<GfxImage>(ASSET_TYPE_IMAGE))
        NameObject(image->texture.basemap, image->name);
    for (const MaterialTechniqueSet *techniqueSet : GetLoadedAssets<MaterialTechniqueSet>(ASSET_TYPE_TECHNIQUE_SET))
        for (const MaterialTechnique *technique : techniqueSet->techniques)
            for (int32_t i = 0; technique && i < technique->passCount; ++i)
            {
                const MaterialPass &pass = technique->passArray[i];
                if (pass.vertexShader)
                    NameObject(pass.vertexShader->prog.vs, pass.vertexShader->name);
                if (pass.pixelShader)
                    NameObject(pass.pixelShader->prog.ps, pass.pixelShader->name);
            }
}

static void ReplaceMethod(DeviceMethod method, void *function)
{
    void **table = *(void ***)dx.device;
    DWORD protection;
    if (!VirtualProtect(&table[method], sizeof(void *), PAGE_READWRITE, &protection))
        throw std::runtime_error("cannot change the table of the device");
    s_originalMethods[method] = table[method];
    table[method] = function;
    VirtualProtect(&table[method], sizeof(void *), protection, &protection);
}

// After the world is loaded, so that all images are there.
void SceneD3DLog_Open(const std::string &path)
{
    s_d3dLog = fopen(path.c_str(), "wb");
    if (!s_d3dLog)
        throw std::runtime_error("cannot write " + path);
    NameObjects();
    ReplaceMethod(DEVICE_STRETCH_RECT, (void *)LogStretchRect);
    ReplaceMethod(DEVICE_SET_RENDER_TARGET, (void *)LogSetRenderTarget);
    ReplaceMethod(DEVICE_SET_DEPTH_STENCIL_SURFACE, (void *)LogSetDepthStencilSurface);
    ReplaceMethod(DEVICE_CLEAR, (void *)LogClear);
    ReplaceMethod(DEVICE_SET_VIEWPORT, (void *)LogSetViewport);
    ReplaceMethod(DEVICE_SET_RENDER_STATE, (void *)LogSetRenderState);
    ReplaceMethod(DEVICE_SET_TEXTURE, (void *)LogSetTexture);
    ReplaceMethod(DEVICE_SET_SAMPLER_STATE, (void *)LogSetSamplerState);
    ReplaceMethod(DEVICE_SET_SCISSOR_RECT, (void *)LogSetScissorRect);
    ReplaceMethod(DEVICE_DRAW_PRIMITIVE, (void *)LogDrawPrimitive);
    ReplaceMethod(DEVICE_DRAW_INDEXED_PRIMITIVE, (void *)LogDrawIndexedPrimitive);
    ReplaceMethod(DEVICE_SET_VERTEX_SHADER, (void *)LogSetVertexShader);
    ReplaceMethod(DEVICE_SET_VERTEX_SHADER_CONSTANT_F, (void *)LogSetVertexShaderConstantF);
    ReplaceMethod(DEVICE_SET_STREAM_SOURCE, (void *)LogSetStreamSource);
    ReplaceMethod(DEVICE_SET_PIXEL_SHADER, (void *)LogSetPixelShader);
    ReplaceMethod(DEVICE_SET_PIXEL_SHADER_CONSTANT_F, (void *)LogSetPixelShaderConstantF);
}

void SceneD3DLog_BeginView(const std::string &name)
{
    if (!s_d3dLog)
        return;
    fprintf(s_d3dLog, "view %s\n", name.c_str());
    s_isLogging = true;
}

void SceneD3DLog_EndView()
{
    s_isLogging = false;
}

void SceneD3DLog_Close()
{
    if (s_d3dLog)
        fclose(s_d3dLog);
    s_d3dLog = nullptr;
}

} // namespace qos

#endif // QOS_SCENE_CHECK
