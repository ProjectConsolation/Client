#include "r_gfx.h"

#include "database/zone/zone_registry.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <iterator>
#include <unordered_set>

namespace qos
{

r_global_permanent_t rgp;

// ---- vertex declarations ----

struct GfxStreamSource
{
    uint8_t stream; // 0xFF: the vertex type does not have it
    uint8_t offset;
    uint8_t type; // D3DDECLTYPE
};

struct GfxStreamDest
{
    uint8_t usage; // D3DDECLUSAGE
    uint8_t usageIndex;
};

constexpr int32_t STREAM_SOURCE_COUNT = 9;

// What the vertex types have for MaterialStreamRouting::source: position, colour, texture coordinates, normal,
// tangent, then the extra layers of world vertices. 0x104BC378
static const GfxStreamSource s_vertexTypeStreams[MATERIAL_VERTEX_DECL_COUNT][STREAM_SOURCE_COUNT] = {
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 1 }, { 0, 28, 5 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 24, 1 }, { 0, 32, 5 }, { 0, 36, 5 }, { 1, 0, 3 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 24, 1 }, { 0, 32, 5 }, { 0, 36, 5 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 1, 0, 1 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 1, 0, 1 }, { 0xFF, 0, 0 }, { 1, 8, 8 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 1, 0, 3 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 1, 0, 3 }, { 0xFF, 0, 0 }, { 1, 16, 8 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 1, 0, 3 }, { 0xFF, 0, 0 }, { 1, 16, 8 }, { 1, 20, 8 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 1, 0, 3 }, { 1, 16, 1 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 1, 0, 3 }, { 1, 16, 1 }, { 1, 24, 8 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 1, 0, 3 }, { 1, 16, 1 }, { 1, 24, 8 }, { 1, 28, 8 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 1, 0, 3 }, { 1, 16, 3 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 1, 0, 3 }, { 1, 16, 3 }, { 1, 32, 8 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 5 }, { 0, 40, 5 }, { 1, 0, 3 }, { 1, 16, 3 }, { 1, 32, 8 }, { 1, 36, 8 } },
    { { 0, 0, 2 }, { 0xFF, 0, 0 }, { 0, 12, 1 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 } },
    { { 0, 0, 3 }, { 0, 24, 1 }, { 0, 32, 5 }, { 0, 36, 5 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0xFF, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } },
    { { 0, 0, 3 }, { 0, 16, 4 }, { 0, 20, 3 }, { 0, 36, 3 }, { 0, 52, 3 }, { 0, 64, 3 }, { 0, 80, 3 }, { 0, 96, 3 }, { 0, 112, 3 } },
    { { 0, 0, 3 }, { 0, 24, 4 }, { 0, 28, 3 }, { 0, 16, 5 }, { 0, 20, 5 }, { 1, 0, 3 }, { 0xFF, 0, 0 }, { 1, 16, 5 }, { 1, 20, 5 } },
};

// MaterialStreamRouting::dest. 0x104BC57C
static const GfxStreamDest s_streamDests[] = {
    { D3DDECLUSAGE_POSITION, 0 }, { D3DDECLUSAGE_NORMAL, 0 }, { D3DDECLUSAGE_COLOR, 0 }, { D3DDECLUSAGE_COLOR, 1 },
    { D3DDECLUSAGE_TEXCOORD, 0 }, { D3DDECLUSAGE_TEXCOORD, 1 }, { D3DDECLUSAGE_TEXCOORD, 2 }, { D3DDECLUSAGE_TEXCOORD, 3 },
    { D3DDECLUSAGE_TEXCOORD, 4 }, { D3DDECLUSAGE_TEXCOORD, 5 }, { D3DDECLUSAGE_TEXCOORD, 6 }, { D3DDECLUSAGE_TEXCOORD, 7 },
    { D3DDECLUSAGE_TEXCOORD, 8 }, { D3DDECLUSAGE_TEXCOORD, 9 }, { D3DDECLUSAGE_TEXCOORD, 10 }, { D3DDECLUSAGE_TEXCOORD, 11 },
    { D3DDECLUSAGE_TEXCOORD, 12 }, { D3DDECLUSAGE_TEXCOORD, 13 },
};

// Null when the vertex type lacks one of the sources. jb_mp_s: 0x103B26D0
static IDirect3DVertexDeclaration9 *Material_BuildVertexDecl(const MaterialStreamRouting *routing, int32_t streamCount,
    const GfxStreamSource *sources)
{
    D3DVERTEXELEMENT9 elements[16 + 1];
    int32_t count = 0;
    for (int32_t i = 0; i < streamCount; ++i)
    {
        if (routing[i].source >= STREAM_SOURCE_COUNT || routing[i].dest >= std::size(s_streamDests))
            R_Error(GFX_ERR_DROP, "Vertex declaration with stream source %i and destination %i\n", routing[i].source, routing[i].dest);
        const GfxStreamSource &source = sources[routing[i].source];
        if (source.stream == 0xFF)
            return nullptr;
        const GfxStreamDest &dest = s_streamDests[routing[i].dest];
        // Direct3D wants the elements sorted by stream.
        int32_t place = count++;
        for (; place > 0 && elements[place - 1].Stream > source.stream; --place)
            elements[place] = elements[place - 1];
        elements[place] = { source.stream, source.offset, source.type, D3DDECLMETHOD_DEFAULT, dest.usage, dest.usageIndex };
    }
    elements[count] = D3DDECL_END();
    IDirect3DVertexDeclaration9 *decl = nullptr;
    dx.device->CreateVertexDeclaration(elements, &decl);
    return decl;
}

// jb_mp_s: 0x103B2890
void Load_BuildVertexDecl(MaterialVertexDeclaration *vertexDecl)
{
    if (!dx.device)
        return;
    for (const void *decl : vertexDecl->decl)
        if (decl)
            return; // shared with a technique that was loaded before
    std::lock_guard lock(g_dxDeviceLock);
    for (int32_t type = 0; type < MATERIAL_VERTEX_DECL_COUNT; ++type)
        vertexDecl->decl[type] = Material_BuildVertexDecl(vertexDecl->routing, vertexDecl->streamCount, s_vertexTypeStreams[type]);
}

// ---- shaders ----

// The shaders that exist: a shader of a zone has its program or its object in the same field (see Image_HasTexture).
static std::unordered_set<const void *> s_shaders;
static std::mutex s_shadersLock;

static bool IsShaderObject(const void *pointer)
{
    std::lock_guard lock(s_shadersLock);
    return s_shaders.contains(pointer);
}

static void AddShaderObject(const void *shader)
{
    if (!shader)
        return;
    std::lock_guard lock(s_shadersLock);
    s_shaders.insert(shader);
}

static void ReleaseShaderObject(void **shader)
{
    if (!*shader || !IsShaderObject(*shader))
        return;
    {
        std::lock_guard lock(s_shadersLock);
        s_shaders.erase(*shader);
    }
    ((IUnknown *)*shader)->Release();
    *shader = nullptr;
}

// jb_mp_s: 0x103B2990
void Load_CreateMaterialVertexShader(MaterialVertexShader *shader)
{
    if (!shader->prog.program || IsShaderObject(shader->prog.vs))
        return;
    const DWORD *program = (const DWORD *)shader->prog.program;
    shader->prog.vs = nullptr;
    if (shader->prog.loadForRenderer != rdv.r_rendererInUse.current.integer || !dx.device)
        return;
    std::lock_guard lock(g_dxDeviceLock);
    IDirect3DVertexShader9 *vs = nullptr;
    dx.device->CreateVertexShader(program, &vs);
    shader->prog.vs = vs;
    AddShaderObject(vs);
}

// jb_mp_s: 0x103B2920
void Load_CreateMaterialPixelShader(MaterialPixelShader *shader)
{
    if (!shader->prog.program || IsShaderObject(shader->prog.ps))
        return;
    const DWORD *program = (const DWORD *)shader->prog.program;
    shader->prog.ps = nullptr;
    if (shader->prog.loadForRenderer != rdv.r_rendererInUse.current.integer || !dx.device)
        return;
    std::lock_guard lock(g_dxDeviceLock);
    IDirect3DPixelShader9 *ps = nullptr;
    dx.device->CreatePixelShader(program, &ps);
    shader->prog.ps = ps;
    AddShaderObject(ps);
}

void Load_CreateTechniqueSetObjects(MaterialTechniqueSet *techniqueSet)
{
    for (MaterialTechnique *technique : techniqueSet->techniques)
    {
        if (!technique)
            continue;
        for (int32_t i = 0; i < technique->passCount; ++i)
        {
            MaterialPass &pass = technique->passArray[i];
            if (pass.vertexDecl)
                Load_BuildVertexDecl(pass.vertexDecl);
            if (pass.vertexShader)
                Load_CreateMaterialVertexShader(pass.vertexShader);
            if (pass.pixelShader)
                Load_CreateMaterialPixelShader(pass.pixelShader);
        }
    }
}

// jb_mp_s: 0x103B2830, 0x103B2630
void Material_ReleaseTechniqueSet(MaterialTechniqueSet *techniqueSet)
{
    for (MaterialTechnique *technique : techniqueSet->techniques)
    {
        if (!technique)
            continue;
        for (int32_t i = 0; i < technique->passCount; ++i)
        {
            MaterialPass &pass = technique->passArray[i];
            if (pass.pixelShader)
                ReleaseShaderObject(&pass.pixelShader->prog.ps);
            if (pass.vertexShader)
                ReleaseShaderObject(&pass.vertexShader->prog.vs);
            if (!pass.vertexDecl)
                continue;
            for (void *&decl : pass.vertexDecl->decl)
            {
                if (decl)
                    ((IDirect3DVertexDeclaration9 *)decl)->Release();
                decl = nullptr;
            }
        }
    }
}

// ---- the renderer's materials ----

struct BuiltInMaterial
{
    const char *name;
    Material **material;
};

// 0x104BC170
static const BuiltInMaterial s_builtInMaterials[] = {
    { "$default", &rgp.defaultMaterial },
    { "white", &rgp.whiteMaterial },
    { "$additive", &rgp.additiveMaterial },
    { "$glare_blind", &rgp.glareBlindMaterial },
    { "$point", &rgp.pointMaterial },
    { "$line", &rgp.lineMaterial },
    { "$line_nodepth", &rgp.lineMaterialNoDepth },
    { "clear_alpha_stencil", &rgp.clearAlphaStencilMaterial },
    { "depthprepass", &rgp.depthPrepassMaterial },
    { "shadowclear", &rgp.shadowClearMaterial },
    { "shadowcookieoverlay", &rgp.shadowCookieOverlayMaterial },
    { "shadowcookieblur", &rgp.shadowCookieBlurMaterial },
    { "shadowcaster", &rgp.shadowCasterMaterial },
    { "shadowoverlay", &rgp.shadowOverlayMaterial },
    { "stencilshadow", &rgp.stencilShadowMaterial },
    { "stencildisplay", &rgp.stencilDisplayMaterial },
    { "floatz_display", &rgp.floatZDisplayMaterial },
    { "shellshock", &rgp.shellShockBlurredMaterial },
    { "shellshock_flashed", &rgp.shellShockFlashedMaterial },
    { "color_channel_mixer", &rgp.colorChannelMixerMaterial },
    { "frame_color_debug", &rgp.frameColorDebugMaterial },
    { "frame_alpha_debug", &rgp.frameAlphaDebugMaterial },
    { "feedbackblend", &rgp.feedbackBlendMaterial },
    { "feedbackfilmblend", &rgp.feedbackFilmBlendMaterial },
    { "feedbackreplace", &rgp.feedbackReplaceMaterial },
    { "cinematic", &rgp.cinematicMaterial },
    { "dof_downsample", &rgp.dofDownsampleMaterial },
    { "dof_near_coc", &rgp.dofNearCocMaterial },
    { "small_blur", &rgp.smallBlurMaterial },
    { "postfx_dof", &rgp.postFxDofMaterial },
    { "postfx_dof_color", &rgp.postFxDofColorMaterial },
    { "revivefx", &rgp.reviveFxMaterial },
    { "motion_blur", &rgp.motionBlurMaterial },
    { "postfx_color", &rgp.postFxColorMaterial },
    { "glow_consistent_setup", &rgp.glowConsistentSetupMaterial },
    { "glow_apply_bloom", &rgp.glowApplyBloomMaterial },
    { "godrays_stencil", &rgp.godraysStencilMaterial },
    { "godrays_alpha", &rgp.godraysAlphaMaterial },
    { "godrays_zbuffer", &rgp.godraysZBufferMaterial },
    { "godrays_test", &rgp.godraysTestMaterial },
    { "poison", &rgp.poisonMaterial },
    { "resample_msaa", &rgp.resampleMsaaMaterial },
    { "upscale_x", &rgp.upscaleXMaterial },
    { "upscale_y", &rgp.upscaleYMaterial },
    { "gamma_smpte240m", &rgp.gammaSmpte240mMaterial },
    { "gamma_rec709", &rgp.gammaRec709Material },
    { "gamma_srgb", &rgp.gammaSrgbMaterial },
    { "gamma_user", &rgp.gammaUserMaterial },
    { "ssao", &rgp.ssaoMaterial },
    { "glow_godrays", &rgp.glowGodraysMaterial },
    { "filter_symmetric_1", &rgp.symmetricFilterMaterial[0] },
    { "filter_symmetric_2", &rgp.symmetricFilterMaterial[1] },
    { "filter_symmetric_3", &rgp.symmetricFilterMaterial[2] },
    { "filter_symmetric_4", &rgp.symmetricFilterMaterial[3] },
    { "filter_symmetric_5", &rgp.symmetricFilterMaterial[4] },
    { "filter_symmetric_6", &rgp.symmetricFilterMaterial[5] },
    { "filter_symmetric_7", &rgp.symmetricFilterMaterial[6] },
    { "filter_symmetric_8", &rgp.symmetricFilterMaterial[7] },
    { "pixel_cost_add_depth_always", &rgp.pixelCostAddDepthAlwaysMaterial },
    { "pixel_cost_add_depth_disable", &rgp.pixelCostAddDepthDisableMaterial },
    { "pixel_cost_add_depth_equal", &rgp.pixelCostAddDepthEqualMaterial },
    { "pixel_cost_add_depth_less", &rgp.pixelCostAddDepthLessMaterial },
    { "pixel_cost_add_depthwrite", &rgp.pixelCostAddDepthWriteMaterial },
    { "pixel_cost_add_nodepthwrite", &rgp.pixelCostAddNoDepthWriteMaterial },
    { "pixel_cost_color_code", &rgp.pixelCostColorCodeMaterial },
};
static_assert(std::size(s_builtInMaterials) == 65);

// jb_mp_s: 0x103B2A00
void Material_Init()
{
    for (const BuiltInMaterial &builtIn : s_builtInMaterials)
    {
        *builtIn.material = DB_FindXAsset<Material>(ASSET_TYPE_MATERIAL, builtIn.name);
        if (!*builtIn.material)
            R_Error(GFX_ERR_FATAL, "Could not find material '%s'", builtIn.name);
    }
}

// jb_mp_s: 0x103B2A50
Material *Material_RegisterHandle(const char *name)
{
    if (!name[0])
        return rgp.defaultMaterial;
    return DB_FindXAsset<Material>(ASSET_TYPE_MATERIAL, name);
}

// ---- technique sets for the options in use ----

constexpr size_t MAX_TECHSET_NAME = 64;

enum GfxMtlFeature : uint32_t
{
    MTL_FEATURE_ZFEATHER = 0x001,
    MTL_FEATURE_OUTDOOR = 0x002,
    MTL_FEATURE_SPECULAR = 0x004,
    MTL_FEATURE_DETAIL = 0x008,
    MTL_FEATURE_NORMAL = 0x010,
    MTL_FEATURE_ENVMAP_TWEAK = 0x020,
    MTL_FEATURE_SHADOWMAP = 0x080,
    MTL_FEATURE_HARDWARE_SHADOWMAP = 0x100,
    MTL_FEATURE_SHADOWMAP_MASK = 0x180,
};

struct GfxMtlFeatureMap
{
    const char *name; // a part of a technique set's name, between underscores
    uint32_t mask;
    uint32_t value;
};

// 0x104BBE88
static const GfxMtlFeatureMap s_materialFeatures[] = {
    { "s0", MTL_FEATURE_SPECULAR, 0 }, { "s1", MTL_FEATURE_SPECULAR, 0 }, { "s2", MTL_FEATURE_SPECULAR, 0 },
    { "s3", MTL_FEATURE_SPECULAR, 0 }, { "s4", MTL_FEATURE_SPECULAR, 0 },
    { "d0", MTL_FEATURE_DETAIL, 0 }, { "d1", MTL_FEATURE_DETAIL, 0 }, { "d2", MTL_FEATURE_DETAIL, 0 },
    { "d3", MTL_FEATURE_DETAIL, 0 }, { "d4", MTL_FEATURE_DETAIL, 0 },
    { "n0", MTL_FEATURE_NORMAL, 0 }, { "n1", MTL_FEATURE_NORMAL, 0 }, { "n2", MTL_FEATURE_NORMAL, 0 },
    { "n3", MTL_FEATURE_NORMAL, 0 }, { "n4", MTL_FEATURE_NORMAL, 0 },
    { "zfeather", MTL_FEATURE_ZFEATHER, 0 },
    { "outdoor", MTL_FEATURE_OUTDOOR, 0 },
    { "sm", MTL_FEATURE_SHADOWMAP_MASK, MTL_FEATURE_SHADOWMAP },
    { "hsm", MTL_FEATURE_SHADOWMAP_MASK, MTL_FEATURE_HARDWARE_SHADOWMAP },
    { "twk", MTL_FEATURE_ENVMAP_TWEAK, 0 },
};

struct GfxMtlFeatures
{
    uint32_t mask;  // features that are replaced or left out
    uint32_t value; // what replaces them
};

static GfxMtlFeatures s_overrideFeatures; // 0x11054A08
static bool s_techniqueSetOverridesDirty = true; // 0x11054A06
static uint32_t s_overrideCount;

// jb_mp_s: 0x103AE8E0
static size_t Material_AppendTechniqueSetName(char *name, size_t length, const char *part, bool addUnderscore)
{
    if (addUnderscore)
        name[length++] = '_';
    const size_t partLength = strlen(part);
    if (length + partLength >= MAX_TECHSET_NAME)
        R_Error(GFX_ERR_DROP, "Can't extend techset name '%s' with '%s'; would exceed %i chars", name, part, (int32_t)MAX_TECHSET_NAME - 1);
    memcpy(&name[length], part, partLength + 1);
    return length + partLength;
}

// The next part: up to an underscore, or to where letters follow a digit. jb_mp_s: 0x103AE9A0
static size_t Material_NextTechniqueSetNamePart(const char **name, char *part)
{
    size_t length = 0;
    while (**name)
    {
        const char c = **name;
        if (c == '_')
        {
            ++*name;
            break;
        }
        if (length && isdigit((uint8_t)part[length - 1]) && !isdigit((uint8_t)c))
            break;
        if (length + 1 >= MAX_TECHSET_NAME)
            break;
        part[length++] = c;
        ++*name;
    }
    part[length] = 0;
    return length;
}

// jb_mp_s: 0x103AE940
static const GfxMtlFeatureMap *Material_FindFeature(const char *part)
{
    for (const GfxMtlFeatureMap &feature : s_materialFeatures)
        if (!strcmp(part, feature.name))
            return &feature;
    return nullptr;
}

// jb_mp_s: 0x103AEA10
static void Material_RemapTechniqueSetName(const char *name, const GfxMtlFeatures &features, char *remapped)
{
    size_t length = 0;
    remapped[0] = 0;
    if (rdv.r_rendererInUse.current.integer == GFX_RENDERER_SHADER_2)
        length = Material_AppendTechniqueSetName(remapped, 0, "sm2/", false);
    if (!strncmp(name, "sm2/", 4))
        name += 4;
    const char *pos = name;
    for (;;)
    {
        const bool addUnderscore = length > 0 && pos > name && pos[-1] == '_';
        char part[MAX_TECHSET_NAME];
        if (!Material_NextTechniqueSetNamePart(&pos, part))
            break;
        const GfxMtlFeatureMap *feature = Material_FindFeature(part);
        if (!feature || !(feature->mask & features.mask))
        {
            length = Material_AppendTechniqueSetName(remapped, length, part, addUnderscore);
            continue;
        }
        const uint32_t value = features.value & feature->mask;
        if (!feature->value || !value)
            continue; // left out
        for (const GfxMtlFeatureMap &replacement : s_materialFeatures)
        {
            if (replacement.mask != feature->mask || replacement.value != value)
                continue;
            length = Material_AppendTechniqueSetName(remapped, length, replacement.name, addUnderscore);
            break;
        }
    }
}

// jb_mp_s: 0x103AEBE0
static GfxMtlFeatures Material_GetOverrideFeatures()
{
    GfxMtlFeatures features{};
    if (!rdv.r_detail.current.enabled)
        features.mask |= MTL_FEATURE_DETAIL;
    if (!rdv.r_specular.current.enabled)
        features.mask |= MTL_FEATURE_SPECULAR;
    if (!rdv.r_normal.current.enabled)
        features.mask |= MTL_FEATURE_NORMAL;
    if (!rdv.r_zFeather.current.enabled || !gfxRenderTargets[R_RENDERTARGET_FLOAT_Z].surface.color)
        features.mask |= MTL_FEATURE_ZFEATHER;
    if (!rdv.r_outdoor.current.enabled)
        features.mask |= MTL_FEATURE_OUTDOOR;
    features.mask |= MTL_FEATURE_SHADOWMAP_MASK;
    features.value = gfxMetrics.hasHardwareShadowmap ? MTL_FEATURE_HARDWARE_SHADOWMAP : MTL_FEATURE_SHADOWMAP;
    if (rdv.r_envMapOverride.current.enabled)
        features.mask |= MTL_FEATURE_ENVMAP_TWEAK;
    return features;
}

// jb_mp_s: 0x103AEB80
void Material_RemapTechniqueSet(MaterialTechniqueSet *techniqueSet)
{
    char name[MAX_TECHSET_NAME];
    Material_RemapTechniqueSetName(techniqueSet->name, s_overrideFeatures, name);
    techniqueSet->remappedTechniqueSet = strcmp(name, techniqueSet->name)
        ? DB_FindXAsset<MaterialTechniqueSet>(ASSET_TYPE_TECHNIQUE_SET, name)
        : techniqueSet;
    if (!techniqueSet->remappedTechniqueSet)
        techniqueSet->remappedTechniqueSet = techniqueSet;
}

// jb_mp_s: 0x103AE8D0
void Material_DirtyTechniqueSetOverrides()
{
    s_techniqueSetOverridesDirty = true;
}

bool Material_AreTechniqueSetOverridesDirty()
{
    return s_techniqueSetOverridesDirty;
}

// jb_mp_s: 0x103AEC80, 0x103B2A80
void Material_OverrideTechniqueSets()
{
    const GfxMtlFeatures features = Material_GetOverrideFeatures();
    if (!s_techniqueSetOverridesDirty && features.mask == s_overrideFeatures.mask && features.value == s_overrideFeatures.value)
        return;
    s_techniqueSetOverridesDirty = false;
    s_overrideFeatures = features;
    ++s_overrideCount;
    void *techniqueSets[1024]; // the size of the pool
    const int32_t count = std::min(DB_GetAllXAssetOfType(ASSET_TYPE_TECHNIQUE_SET, techniqueSets, (int32_t)std::size(techniqueSets)),
        (int32_t)std::size(techniqueSets));
    for (int32_t i = 0; i < count; ++i)
        Material_RemapTechniqueSet((MaterialTechniqueSet *)techniqueSets[i]);
}

uint32_t Material_GetOverrideCount()
{
    return s_overrideCount;
}

} // namespace qos
