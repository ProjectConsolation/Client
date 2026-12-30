#pragma once

// Images, techniques, materials, light definitions, fonts and the renderer's world.
// Offsets in comments are those of the 32-bit struct.

#include "load_model.h" // cplane_s
#include "zone_assets.h"

#include <cstddef>

namespace qos
{

// ---- image ----

enum MapType : int32_t
{
    MAPTYPE_NONE = 0, // an image of another zone: the name starts with ','
    MAPTYPE_2D = 3,
    MAPTYPE_3D = 4,
    MAPTYPE_CUBE = 5,
};

enum ImageLoadFlags : uint8_t
{
    IMG_LOADFLAG_NOPICMIP = 1,
    IMG_LOADFLAG_NOMIPMAPS = 2, // only the first level is in the data
    IMG_LOADFLAG_CUBEMAP = 4,
};

enum ImageCategory : uint8_t
{
    IMG_CATEGORY_UNKNOWN = 0,
    IMG_CATEGORY_AUTO_GENERATED = 1,
    IMG_CATEGORY_LIGHTMAP = 2,
    IMG_CATEGORY_LOAD_FROM_FILE = 3,
    IMG_CATEGORY_RAW = 4,
    IMG_CATEGORY_WATER = 5, // made by the game: may have no pixel data
    IMG_CATEGORY_RENDERTARGET = 6,
    IMG_CATEGORY_TEMP = 7,
};

enum TextureSemantic : uint8_t
{
    TS_2D = 0,
    TS_FUNCTION = 1,
    TS_COLOR_MAP = 2,
    TS_NORMAL_MAP = 5,
    TS_SPECULAR_MAP = 8,
    TS_WATER_MAP = 11,
};

// Followed by the pixel data, smallest mip level first; for a cube map each level holds its 6 faces.
struct GfxImageLoadDef
{
    uint8_t levelCount; // 0: down to 1x1, unless flags say otherwise
    uint8_t flags;      // ImageLoadFlags
    int16_t dimensions[3];
    uint32_t format; // D3DFORMAT
    int32_t resourceSize;

    const uint8_t *Data() const { return (const uint8_t *)(this + 1); }
};
static_assert(sizeof(GfxImageLoadDef) == 16);

// The DLL replaces loadDef by the Direct3D texture while the zone loads. Here loadDef stays until the
// renderer creates the texture. Two images can share one.
union GfxTexture
{
    void *basemap;
    const GfxImageLoadDef *loadDef;
};

struct GfxImageDisk
{
    int32_t mapType;
    DiskPtr texture;
    uint8_t picmip[2];
    uint8_t noPicmip;
    uint8_t semantic;
    uint8_t track;
    uint8_t pad_0D[3];
    int32_t cardMemory[2];
    uint16_t width;
    uint16_t height;
    uint16_t depth;
    uint8_t category;
    uint8_t delayLoadPixels;
    DiskPtr name;
};
static_assert(sizeof(GfxImageDisk) == 36);

struct GfxImage
{
    int32_t mapType; // MapType
    GfxTexture texture;
    uint8_t picmip[2];
    bool noPicmip;
    uint8_t semantic; // TextureSemantic
    uint8_t track;
    int32_t cardMemory[2]; // bytes, for each of the two picmip values
    uint16_t width;
    uint16_t height;
    uint16_t depth;
    uint8_t category; // ImageCategory
    bool delayLoadPixels;
    const char *name;
};

// ---- techset ----

struct MaterialStreamRouting
{
    uint8_t source;
    uint8_t dest;
};

constexpr int32_t MATERIAL_VERTEX_DECL_COUNT = 19;

struct MaterialVertexDeclarationDisk
{
    uint8_t streamCount;
    uint8_t hasOptionalSource;
    uint8_t unknown_02[2]; // 0 in every stock zone
    MaterialStreamRouting routing[16];
    DiskPtr decl[MATERIAL_VERTEX_DECL_COUNT];
};
static_assert(sizeof(MaterialVertexDeclarationDisk) == 112);

struct MaterialVertexDeclaration
{
    uint8_t streamCount;
    bool hasOptionalSource;
    uint8_t unknown_02[2];
    MaterialStreamRouting routing[16];
    // IDirect3DVertexDeclaration9, one for each vertex type. The DLL creates them here from the
    // routing (0x103B2890) and leaves null where the vertex type lacks a source.
    void *decl[MATERIAL_VERTEX_DECL_COUNT];
};

enum GfxRendererType : uint16_t
{
    GFX_RENDERER_SHADER_2 = 0,
    GFX_RENDERER_SHADER_3 = 1,
};

// Vertex and pixel shaders have the same form.
struct MaterialShaderDisk
{
    DiskPtr name;
    DiskPtr program;
    uint16_t programSize; // in dwords
    uint16_t loadForRenderer;
};
static_assert(sizeof(MaterialShaderDisk) == 12);

// The DLL replaces program by the Direct3D shader while the zone loads (0x103B2990, 0x103B2920), or by
// null when loadForRenderer is not the renderer in use. Here the program stays until the renderer does it.
struct MaterialVertexShaderProgram
{
    union
    {
        void *vs;
        const uint32_t *program;
    };
    uint16_t programSize;
    uint16_t loadForRenderer; // GfxRendererType
};

struct MaterialVertexShader
{
    const char *name;
    MaterialVertexShaderProgram prog;
};

struct MaterialPixelShaderProgram
{
    union
    {
        void *ps;
        const uint32_t *program;
    };
    uint16_t programSize;
    uint16_t loadForRenderer; // GfxRendererType
};

struct MaterialPixelShader
{
    const char *name;
    MaterialPixelShaderProgram prog;
};

enum MaterialArgumentType : uint16_t
{
    MTL_ARG_MATERIAL_VERTEX_CONST = 0, // nameHash of an entry of the material's constantTable
    MTL_ARG_LITERAL_VERTEX_CONST = 1,
    MTL_ARG_MATERIAL_PIXEL_SAMPLER = 2, // nameHash of an entry of the material's textureTable
    MTL_ARG_CODE_VERTEX_CONST = 3,
    MTL_ARG_CODE_PIXEL_SAMPLER = 4,
    MTL_ARG_CODE_PIXEL_CONST = 5,
    MTL_ARG_MATERIAL_PIXEL_CONST = 6,
    MTL_ARG_LITERAL_PIXEL_CONST = 7,
};

struct MaterialArgumentCodeConst
{
    uint16_t index;
    uint8_t firstRow;
    uint8_t rowCount;
};
static_assert(sizeof(MaterialArgumentCodeConst) == 4);

struct MaterialShaderArgumentDisk
{
    uint16_t type;
    uint16_t dest;
    uint32_t u;
};
static_assert(sizeof(MaterialShaderArgumentDisk) == 8);

union MaterialArgumentDef
{
    const float *literalConst; // 4 floats
    MaterialArgumentCodeConst codeConst;
    uint32_t codeSampler;
    uint32_t nameHash;
};

struct MaterialShaderArgument
{
    uint16_t type; // MaterialArgumentType
    uint16_t dest; // register
    MaterialArgumentDef u;
};

struct MaterialPassDisk
{
    DiskPtr vertexDecl;
    DiskPtr vertexShader;
    DiskPtr pixelShader;
    uint8_t perPrimArgCount;
    uint8_t perObjArgCount;
    uint8_t stableArgCount;
    uint8_t customSamplerFlags;
    DiskPtr args;
};
static_assert(sizeof(MaterialPassDisk) == 20);

struct MaterialPass
{
    MaterialVertexDeclaration *vertexDecl;
    MaterialVertexShader *vertexShader;
    MaterialPixelShader *pixelShader;
    uint8_t perPrimArgCount;
    uint8_t perObjArgCount;
    uint8_t stableArgCount;
    uint8_t customSamplerFlags;
    MaterialShaderArgument *args; // all three groups, in this order
};

struct MaterialTechniqueDisk
{
    DiskPtr name;
    uint16_t flags;
    uint16_t passCount;
    // MaterialPassDisk passArray[passCount]
};
static_assert(sizeof(MaterialTechniqueDisk) == 8);

struct MaterialTechnique
{
    const char *name;
    uint16_t flags;
    uint16_t passCount;
    MaterialPass passArray[1]; // passCount of them
};

constexpr int32_t TECHNIQUE_COUNT = 43;

struct MaterialTechniqueSetDisk
{
    DiskPtr name;
    uint8_t worldVertFormat;
    uint8_t unknown_05[3]; // 0 in every stock zone
    DiskPtr remappedTechniqueSet;
    DiskPtr techniques[TECHNIQUE_COUNT];
};
static_assert(sizeof(MaterialTechniqueSetDisk) == 184);

struct MaterialTechniqueSet
{
    const char *name;
    uint8_t worldVertFormat;
    uint8_t unknown_05[3];
    MaterialTechniqueSet *remappedTechniqueSet; // set by the renderer
    MaterialTechnique *techniques[TECHNIQUE_COUNT];
};

// ---- material ----

struct complex_s
{
    float real;
    float imag;
};
static_assert(sizeof(complex_s) == 8);

// No stock zone has a water map. The fields from Lx to codeConstant have CoD4's names, which nothing in
// the DLL's loader confirms; the others are confirmed by 0x1036FE40 and what it calls.
struct water_tDisk
{
    float floatTime;
    DiskPtr H0;
    DiskPtr wTerm;
    int32_t M;
    int32_t N;
    float Lx;
    float Lz;
    float gravity;
    float windvel;
    float winddir[2];
    float amplitude;
    float codeConstant[4];
    DiskPtr image;
};
static_assert(sizeof(water_tDisk) == 68);

struct water_t
{
    float floatTime; // time of the last update
    complex_s *H0;   // M * N
    float *wTerm;    // M * N
    int32_t M;
    int32_t N;
    float Lx;
    float Lz;
    float gravity;
    float windvel;
    float winddir[2];
    float amplitude;
    float codeConstant[4];
    GfxImage *image;
};

struct MaterialWaterDefDisk
{
    int32_t textureWidth;
    float horizontalWorldLength;
    float verticalWorldLength;
    float amplitude;
    float windSpeed;
    float windDirection[2];
    DiskPtr map;
};
static_assert(sizeof(MaterialWaterDefDisk) == 32);

struct MaterialWaterDef
{
    int32_t textureWidth;
    float horizontalWorldLength;
    float verticalWorldLength;
    float amplitude;
    float windSpeed;
    float windDirection[2];
    water_t *map;
};

struct MaterialTextureDefDisk
{
    uint32_t nameHash;
    char nameStart;
    char nameEnd;
    uint8_t samplerState;
    uint8_t semantic;
    DiskPtr u;
};
static_assert(sizeof(MaterialTextureDefDisk) == 12);

union MaterialTextureDefInfo
{
    GfxImage *image;
    MaterialWaterDef *water; // when semantic is TS_WATER_MAP
};

struct MaterialTextureDef
{
    uint32_t nameHash;
    char nameStart; // first and last character of the name
    char nameEnd;
    uint8_t samplerState;
    uint8_t semantic; // TextureSemantic
    MaterialTextureDefInfo u;
};

struct MaterialConstantDef
{
    uint32_t nameHash;
    char name[12]; // cut off, without a terminator, when it is longer
    float literal[4];
};
static_assert(sizeof(MaterialConstantDef) == 32);

struct GfxStateBits
{
    uint32_t loadBits[2];
};
static_assert(sizeof(GfxStateBits) == 8);

// A 64-bit sort key, low half first. In a material: bits 29-39 are its place among the sorted materials,
// bits 56-61 its sort key. The surface type is added at bits 51-54 when it is drawn.
struct GfxDrawSurf
{
    uint32_t packed[2];
};
static_assert(sizeof(GfxDrawSurf) == 8);

enum MaterialStateFlags : uint8_t
{
    STATE_FLAG_CULL_BACK = 0x01,
    STATE_FLAG_CULL_FRONT = 0x02,
    STATE_FLAG_DECAL = 0x04,
    STATE_FLAG_WRITES_DEPTH = 0x08,
    STATE_FLAG_USES_DEPTH_BUFFER = 0x10,
    STATE_FLAG_USES_STENCIL_BUFFER = 0x20,
    STATE_FLAG_CULL_BACK_SHADOW = 0x40,
    STATE_FLAG_CULL_FRONT_SHADOW = 0x80,
};

struct MaterialDisk
{
    DiskPtr name;
    uint32_t pad_04;
    GfxDrawSurf drawSurf;
    uint8_t gameFlags;
    uint8_t sortKey;
    uint8_t textureAtlasRowCount;
    uint8_t textureAtlasColumnCount;
    uint32_t unknown_14; // 0 in every stock material that was looked at
    uint8_t stateBitsEntry[TECHNIQUE_COUNT];
    uint8_t textureCount;
    uint8_t constantCount;
    uint8_t stateBitsCount;
    uint8_t stateFlags;
    uint8_t colorMapIndex;
    uint8_t unknown_48[2]; // 0 in every stock material that was looked at
    uint8_t animFrameCount;
    uint8_t unknown_4B;
    float animFps;
    float unknown_50;
    DiskPtr techniqueSet;
    DiskPtr textureTable;
    DiskPtr constantTable;
    DiskPtr stateBitsTable;
    uint32_t pad_64;
};
static_assert(sizeof(MaterialDisk) == 104);
static_assert(offsetof(MaterialDisk, stateBitsEntry) == 24);
static_assert(offsetof(MaterialDisk, textureCount) == 67);
static_assert(offsetof(MaterialDisk, animFps) == 76);
static_assert(offsetof(MaterialDisk, techniqueSet) == 84);

struct Material
{
    const char *name;
    GfxDrawSurf drawSurf;
    uint8_t gameFlags; // 0x80: casts no shadow (0x103A0A10, 0x10391730)
    uint8_t sortKey;
    uint8_t textureAtlasRowCount;
    uint8_t textureAtlasColumnCount;
    uint32_t unknown_14;
    uint8_t stateBitsEntry[TECHNIQUE_COUNT]; // first entry of stateBitsTable for a technique, 0xFF: none
    uint8_t textureCount;
    uint8_t constantCount;
    uint8_t stateBitsCount;
    uint8_t stateFlags; // MaterialStateFlags
    // The colour map's entry in textureTable. When animFrameCount is not 0, its image is replaced by that
    // of entry (time * animFps) % animFrameCount before each draw (0x103817B0).
    uint8_t colorMapIndex;
    uint8_t unknown_48[2];
    uint8_t animFrameCount;
    uint8_t unknown_4B;
    float animFps;
    float unknown_50; // 840 for most materials, else 0
    MaterialTechniqueSet *techniqueSet;
    MaterialTextureDef *textureTable;
    MaterialConstantDef *constantTable;
    GfxStateBits *stateBitsTable;
};

// ---- lightdef ----

struct GfxLightImageDisk
{
    DiskPtr image;
    uint8_t samplerState;
    uint8_t pad_05[3];
};
static_assert(sizeof(GfxLightImageDisk) == 8);

struct GfxLightImage
{
    GfxImage *image;
    uint8_t samplerState;
};

struct GfxLightDefDisk
{
    DiskPtr name;
    GfxLightImageDisk attenuation;
    int32_t lmapLookupStart;
};
static_assert(sizeof(GfxLightDefDisk) == 16);

struct GfxLightDef
{
    const char *name;
    GfxLightImage attenuation;
    int32_t lmapLookupStart;
};

// ---- font ----

struct Glyph
{
    uint16_t letter;
    int8_t x0;
    int8_t y0;
    uint8_t dx;
    uint8_t pixelWidth;
    uint8_t pixelHeight;
    uint8_t pad_07;
    float s0;
    float t0;
    float s1;
    float t1;
};
static_assert(sizeof(Glyph) == 24);

struct Font_sDisk
{
    DiskPtr fontName;
    int32_t pixelHeight;
    int32_t glyphCount;
    DiskPtr material;
    DiskPtr glowMaterial;
    DiskPtr glyphs;
};
static_assert(sizeof(Font_sDisk) == 24);

struct Font_s
{
    const char *fontName;
    int32_t pixelHeight;
    int32_t glyphCount;
    Material *material;
    Material *glowMaterial;
    Glyph *glyphs;
};

// ---- gfx_map ----

struct srfTriangles_t
{
    int32_t vertexLayerData; // offset into vld.data
    int32_t firstVertex;
    uint16_t vertexCount;
    uint16_t triCount;
    int32_t baseIndex;
};
static_assert(sizeof(srfTriangles_t) == 16);

struct GfxSurfaceDisk
{
    srfTriangles_t tris;
    DiskPtr material;
    uint8_t lightmapIndex;
    uint8_t reflectionProbeIndex;
    uint8_t primaryLightIndex;
    uint8_t flags;
    float bounds[2][3];
};
static_assert(sizeof(GfxSurfaceDisk) == 48);

struct GfxSurface
{
    srfTriangles_t tris;
    Material *material;
    uint8_t lightmapIndex; // 31: none
    uint8_t reflectionProbeIndex;
    uint8_t primaryLightIndex;
    uint8_t flags;
    float bounds[2][3];
};

struct GfxWorldVertex
{
    float xyz[3];
    float binormalSign;
    uint8_t color[4];
    float texCoord[2];
    float lmapCoord[2];
    uint32_t normal;  // packed unit vector
    uint32_t tangent; // packed unit vector
};
static_assert(sizeof(GfxWorldVertex) == 44);

struct GfxWorldVertexData
{
    GfxWorldVertex *vertices;
    void *worldVb; // IDirect3DVertexBuffer9, made from vertices when the world is set (0x104436D0)
};

struct GfxWorldVertexLayerData
{
    uint8_t *data;
    void *layerVb; // IDirect3DVertexBuffer9, made from data when the world is set (0x104436D0)
};

struct SunLightParseParams
{
    char name[64];
    float ambientScale;
    float ambientColor[3];
    float diffuseFraction;
    float sunLight;
    float sunColor[3];
    float diffuseColor[3];
    uint8_t diffuseColorHasBeenSet;
    uint8_t pad_71[3];
    float angles[3];
};
static_assert(sizeof(SunLightParseParams) == 128);

struct GfxLightDisk
{
    uint8_t type;
    uint8_t canUseShadowMap;
    int16_t unknown_02;
    uint16_t unknown_04;
    uint16_t unknown_06;
    float color[3];
    float dir[3];
    float origin[3];
    float radius;
    float cosHalfFovOuter;
    float cosHalfFovInner;
    float unknown_38;
    uint32_t spotShadowIndex;
    DiskPtr def;
};
static_assert(sizeof(GfxLightDisk) == 68);

struct GfxLight
{
    uint8_t type; // 1: sun
    uint8_t canUseShadowMap;
    int16_t unknown_02;  // -1 when the light comes from the ComWorld (0x10442540)
    uint16_t unknown_04; // 254 when the light comes from the ComWorld
    uint16_t unknown_06; // from the ComWorld's light at 0x34
    float color[3];
    float dir[3];
    float origin[3];
    float radius;
    float cosHalfFovOuter;
    float cosHalfFovInner;
    float unknown_38; // from the ComWorld's light at 0x38
    uint32_t spotShadowIndex;
    GfxLightDef *def;
};

struct GfxReflectionProbeDisk
{
    float origin[3];
    DiskPtr reflectionImage;
};
static_assert(sizeof(GfxReflectionProbeDisk) == 16);

struct GfxReflectionProbe
{
    float origin[3];
    GfxImage *reflectionImage;
};

struct GfxCullGroup
{
    float mins[3];
    float maxs[3];
    int32_t surfaceCount;
    int32_t startSurfIndex; // into sortedSurfIndex
};
static_assert(sizeof(GfxCullGroup) == 32);

struct GfxPackedPlacement
{
    float origin[3];
    float axis[3][3];
    float scale;
};
static_assert(sizeof(GfxPackedPlacement) == 52);

struct GfxStaticModelDrawInstDisk
{
    float cullDist;
    GfxPackedPlacement placement;
    DiskPtr model;
    uint8_t reflectionProbeIndex;
    uint8_t unknown_3D; // 0 in every stock map
    uint16_t lightingHandle;
};
static_assert(sizeof(GfxStaticModelDrawInstDisk) == 64);

struct GfxStaticModelDrawInst
{
    float cullDist;
    GfxPackedPlacement placement;
    XModel *model;
    uint8_t reflectionProbeIndex;
    uint8_t unknown_3D;
    uint16_t lightingHandle; // set by the renderer: its lighting slot + 1
};

struct GfxStaticModelInst
{
    float mins[3];
    float maxs[3];
    uint32_t groundLighting; // a colour; 0: lit by the light grid
    uint8_t primaryLightIndex;
    uint8_t pad_1D[3];
};
static_assert(sizeof(GfxStaticModelInst) == 32);

struct GfxAabbTreeDisk
{
    float mins[3];
    float maxs[3];
    int32_t surfaceCount;
    int32_t startSurfIndex;
    int32_t smodelIndexCount;
    DiskPtr smodelIndexes;
    int32_t childCount;
    DiskPtr children;
};
static_assert(sizeof(GfxAabbTreeDisk) == 48);

struct GfxAabbTree
{
    float mins[3];
    float maxs[3];
    int32_t surfaceCount;
    int32_t startSurfIndex; // into sortedSurfIndex
    int32_t smodelIndexCount;
    uint32_t *smodelIndexes;
    int32_t childCount;
    GfxAabbTree *children;
};

struct DpvsPlane
{
    float coeffs[4];
    uint8_t side[3]; // byte offsets of the bounds' far corner
    uint8_t pad;
};
static_assert(sizeof(DpvsPlane) == 20);

struct GfxCell;
struct GfxPortal;

struct GfxPortalWritableDisk
{
    uint8_t isQueued;
    uint8_t isAncestor;
    uint8_t recursionDepth;
    uint8_t hullPointCount;
    DiskPtr hullPoints;
    DiskPtr queuedParent;
};
static_assert(sizeof(GfxPortalWritableDisk) == 12);

// Only used while the portals are walked.
struct GfxPortalWritable
{
    bool isQueued;
    bool isAncestor;
    uint8_t recursionDepth;
    uint8_t hullPointCount;
    float (*hullPoints)[2];
    GfxPortal *queuedParent;
};

struct GfxPortalDisk
{
    GfxPortalWritableDisk writable;
    DpvsPlane plane;
    DiskPtr cell;
    DiskPtr vertices;
    uint8_t vertexCount;
    uint8_t pad_29[3];
    float hullAxis[2][3];
};
static_assert(sizeof(GfxPortalDisk) == 68);

struct GfxPortal
{
    GfxPortalWritable writable;
    DpvsPlane plane;
    GfxCell *cell; // the cell on the other side
    float (*vertices)[3];
    uint8_t vertexCount;
    float hullAxis[2][3];
};

struct GfxCellDisk
{
    float mins[3];
    float maxs[3];
    DiskPtr aabbTree;
    int32_t portalCount;
    DiskPtr portals;
    int32_t cullGroupCount;
    DiskPtr cullGroups;
    uint8_t reflectionProbeCount;
    uint8_t pad_2D[3];
    DiskPtr reflectionProbes;
};
static_assert(sizeof(GfxCellDisk) == 52);

struct GfxCell
{
    float mins[3];
    float maxs[3];
    GfxAabbTree *aabbTree;
    int32_t portalCount;
    GfxPortal *portals;
    int32_t cullGroupCount;
    int32_t *cullGroups;
    uint8_t reflectionProbeCount;
    uint8_t *reflectionProbes;
};

struct GfxLightmapArrayDisk
{
    DiskPtr primary;
    DiskPtr secondary;
};
static_assert(sizeof(GfxLightmapArrayDisk) == 8);

struct GfxLightmapArray
{
    GfxImage *primary;
    GfxImage *secondary;
};

struct GfxLightGridEntry
{
    uint16_t colorsIndex;
    uint8_t primaryLightIndex;
    uint8_t needsTrace;
};
static_assert(sizeof(GfxLightGridEntry) == 4);

struct GfxLightGridColors
{
    uint8_t rgb[56][3];
};
static_assert(sizeof(GfxLightGridColors) == 168);

struct GfxLightGridDisk
{
    uint32_t sunPrimaryLightIndex;
    uint16_t mins[3];
    uint16_t maxs[3];
    uint32_t rowAxis;
    uint32_t colAxis;
    DiskPtr rowDataStart;
    int32_t rawRowDataSize;
    DiskPtr rawRowData;
    int32_t entryCount;
    DiskPtr entries;
    int32_t colorCount;
    DiskPtr colors;
};
static_assert(sizeof(GfxLightGridDisk) == 52);

struct GfxLightGrid
{
    uint32_t sunPrimaryLightIndex;
    uint16_t mins[3];
    uint16_t maxs[3];
    uint32_t rowAxis;
    uint32_t colAxis;
    uint16_t *rowDataStart; // maxs[rowAxis] - mins[rowAxis] + 1 of them, in dwords, 0xFFFF: no row
    int32_t rawRowDataSize;
    uint8_t *rawRowData;
    int32_t entryCount;
    GfxLightGridEntry *entries;
    int32_t colorCount;
    GfxLightGridColors *colors;
};

struct GfxBrushModel
{
    float writableMins[3]; // bounds in the world, set by the renderer
    float writableMaxs[3];
    float bounds[2][3];
    int32_t surfaceCount;
    int32_t startSurfIndex; // -1 when there are none
    uint32_t unknown_38;    // 0 in every stock map
};
static_assert(sizeof(GfxBrushModel) == 60);

struct MaterialMemoryDisk
{
    DiskPtr material;
    int32_t memory;
};
static_assert(sizeof(MaterialMemoryDisk) == 8);

struct MaterialMemory
{
    Material *material;
    int32_t memory;
};

struct sunflare_tDisk
{
    uint8_t hasValidData;
    uint8_t pad_01[3];
    DiskPtr spriteMaterial;
    DiskPtr flareMaterial;
    float spriteSize;
    float flareMinSize;
    float flareMinDot;
    float flareMaxSize;
    float flareMaxDot;
    float flareMaxAlpha;
    int32_t flareFadeInTime;
    int32_t flareFadeOutTime;
    float blindMinDot;
    float blindMaxDot;
    float blindMaxDarken;
    int32_t blindFadeInTime;
    int32_t blindFadeOutTime;
    float glareMinDot;
    float glareMaxDot;
    float glareMaxLighten;
    int32_t glareFadeInTime;
    int32_t glareFadeOutTime;
    float sunFxPosition[3];
};
static_assert(sizeof(sunflare_tDisk) == 96);

struct sunflare_t
{
    bool hasValidData;
    Material *spriteMaterial;
    Material *flareMaterial;
    float spriteSize;
    float flareMinSize;
    float flareMinDot;
    float flareMaxSize;
    float flareMaxDot;
    float flareMaxAlpha;
    int32_t flareFadeInTime;
    int32_t flareFadeOutTime;
    float blindMinDot;
    float blindMaxDot;
    float blindMaxDarken;
    int32_t blindFadeInTime;
    int32_t blindFadeOutTime;
    float glareMinDot;
    float glareMaxDot;
    float glareMaxLighten;
    int32_t glareFadeInTime;
    int32_t glareFadeOutTime;
    float sunFxPosition[3];
};

// The first cellCount entries are the heads of the cells' lists; the rest are free or in use.
struct GfxDynEntCellRef
{
    uint16_t dynEntIndex;
    uint16_t nextDynEntInCell;
    uint16_t prevDynEntInCell; // the cell's index for the first of the list
    uint16_t nextCellOfDynEnt;
};
static_assert(sizeof(GfxDynEntCellRef) == 8);

struct GfxSceneDynModel
{
    uint16_t lod;
    uint16_t surfId;
    uint16_t dynEntId;
};
static_assert(sizeof(GfxSceneDynModel) == 6);

struct GfxSceneDynBrush
{
    uint16_t surfId;
    uint16_t dynEntId;
};
static_assert(sizeof(GfxSceneDynBrush) == 4);

struct GfxShadowGeometryDisk
{
    uint16_t surfaceCount;
    uint16_t smodelCount;
    DiskPtr sortedSurfIndex;
    DiskPtr smodelIndex;
};
static_assert(sizeof(GfxShadowGeometryDisk) == 12);

struct GfxShadowGeometry
{
    uint16_t surfaceCount;
    uint16_t smodelCount;
    uint16_t *sortedSurfIndex; // filled again by the renderer once the materials are sorted (0x10391050)
    uint16_t *smodelIndex;
};

// In-game advertisement: how well a surface is seen.
struct GfxMassiveAdSurface
{
    uint32_t sortedSurfIndex; // into sortedSurfIndex
    float viewDot;            // 2: not visible
    int32_t screenSize;
    float normal[3];
};
static_assert(sizeof(GfxMassiveAdSurface) == 24);

constexpr int32_t GFX_VIEW_COUNT = 4;       // camera, two sun shadow partitions, and view 3 (0x1039E3D0)
constexpr int32_t GFX_DYNENT_TYPE_COUNT = 2; // models, brushes

struct GfxWorldDisk
{
    DiskPtr name;
    DiskPtr baseName;
    int32_t planeCount;
    DiskPtr planes;
    int32_t nodeCount;
    DiskPtr nodes;
    int32_t indexCount;
    DiskPtr indices;
    int32_t surfaceCount;
    DiskPtr surfaces;
    uint32_t unknown_28;
    uint32_t litSurfsBegin;
    uint32_t litSurfsEnd;
    uint32_t decalSurfsBegin;
    uint32_t decalSurfsEnd;
    int32_t skySurfCount;
    DiskPtr skyStartSurfs;
    DiskPtr skyImage;
    uint8_t skySamplerState;
    uint8_t pad_49[3];
    DiskPtr skyBoxModel;
    int32_t vertexCount;
    DiskPtr vertices;
    DiskPtr worldVb;
    int32_t vertexLayerDataSize;
    DiskPtr vertexLayerData;
    DiskPtr layerVb;
    SunLightParseParams sunParse;
    DiskPtr sunLight;
    float sunColorFromBsp[3];
    uint32_t sunPrimaryLightIndex;
    uint32_t primaryLightCount;
    uint32_t dynamicLightCount;
    int32_t cullGroupCount;
    int32_t reflectionProbeCount;
    DiskPtr reflectionProbes;
    DiskPtr cullGroups;
    int32_t smodelCount;
    DiskPtr smodelDrawInsts;
    DiskPtr smodelInsts;
    int32_t cellCount;
    int32_t cellBitsCount;
    DiskPtr cells;
    int32_t lightmapCount;
    DiskPtr lightmaps;
    GfxLightGridDisk lightGrid;
    int32_t modelCount;
    DiskPtr models;
    float mins[3];
    float maxs[3];
    uint32_t checksum;
    int32_t materialMemoryCount;
    DiskPtr materialMemory;
    sunflare_tDisk sun;
    float outdoorLookupMatrix[4][4];
    DiskPtr outdoorImage;
    int32_t dynEntClientCount[GFX_DYNENT_TYPE_COUNT];
    int32_t dynEntCellRefCount[GFX_DYNENT_TYPE_COUNT];
    DiskPtr smodelVisData[GFX_VIEW_COUNT];
    DiskPtr surfaceVisData[GFX_VIEW_COUNT];
    DiskPtr surfaceMaterials;
    DiskPtr surfaceCastsSunShadow;
    DiskPtr cellCasterBits;
    DiskPtr sceneEntCellBits;
    DiskPtr dynEntVisData[GFX_DYNENT_TYPE_COUNT][GFX_VIEW_COUNT];
    DiskPtr dynEntCellBits[GFX_DYNENT_TYPE_COUNT];
    DiskPtr dynEntFirstCellRef[GFX_DYNENT_TYPE_COUNT];
    DiskPtr dynEntCellRefs[GFX_DYNENT_TYPE_COUNT];
    DiskPtr sceneDynModel;
    DiskPtr sceneDynBrush;
    DiskPtr sortedSurfIndex;
    DiskPtr primaryLightEntityShadowVis;
    DiskPtr primaryLightDynEntShadowVis[GFX_DYNENT_TYPE_COUNT];
    DiskPtr shadowGeom;
    int32_t massiveAdSurfaceCount;
    DiskPtr massiveAdSurfaces;
    DiskPtr unknown_2D4;
};
static_assert(sizeof(GfxWorldDisk) == 728);
static_assert(offsetof(GfxWorldDisk, skyImage) == 0x44);
static_assert(offsetof(GfxWorldDisk, sunParse) == 0x68);
static_assert(offsetof(GfxWorldDisk, sunLight) == 0xE8);
static_assert(offsetof(GfxWorldDisk, reflectionProbes) == 0x10C);
static_assert(offsetof(GfxWorldDisk, cells) == 0x128);
static_assert(offsetof(GfxWorldDisk, lightGrid) == 0x134);
static_assert(offsetof(GfxWorldDisk, models) == 0x16C);
static_assert(offsetof(GfxWorldDisk, sun) == 0x194);
static_assert(offsetof(GfxWorldDisk, outdoorImage) == 0x234);
static_assert(offsetof(GfxWorldDisk, smodelVisData) == 0x248);
static_assert(offsetof(GfxWorldDisk, dynEntVisData) == 0x278);
static_assert(offsetof(GfxWorldDisk, sceneDynModel) == 0x2B0);
static_assert(offsetof(GfxWorldDisk, shadowGeom) == 0x2C8);

struct GfxWorld
{
    const char *name;
    const char *baseName;
    int32_t planeCount;
    cplane_s *planes; // shared with the collision map
    int32_t nodeCount;
    uint16_t *nodes;
    int32_t indexCount;
    uint16_t *indices;
    int32_t surfaceCount;
    GfxSurface *surfaces;
    uint32_t unknown_28; // 0 in every stock map; CoD4 has its empty GfxWorldStreamInfo after surfaceCount
    uint32_t litSurfsBegin;
    uint32_t litSurfsEnd;
    uint32_t decalSurfsBegin;
    uint32_t decalSurfsEnd;
    int32_t skySurfCount;
    int32_t *skyStartSurfs;
    GfxImage *skyImage;
    uint8_t skySamplerState;
    const char *skyBoxModel;
    int32_t vertexCount;
    GfxWorldVertexData vd;
    int32_t vertexLayerDataSize;
    GfxWorldVertexLayerData vld;
    SunLightParseParams sunParse;
    GfxLight *sunLight;
    float sunColorFromBsp[3];
    uint32_t sunPrimaryLightIndex; // 0: no sun
    uint32_t primaryLightCount;
    uint32_t dynamicLightCount; // lights of the ComWorld after the primary ones
    int32_t cullGroupCount;
    int32_t reflectionProbeCount;
    GfxReflectionProbe *reflectionProbes;
    GfxCullGroup *cullGroups;
    int32_t smodelCount;
    GfxStaticModelDrawInst *smodelDrawInsts;
    GfxStaticModelInst *smodelInsts;
    int32_t cellCount;
    int32_t cellBitsCount;
    GfxCell *cells;
    int32_t lightmapCount;
    GfxLightmapArray *lightmaps;
    GfxLightGrid lightGrid;
    int32_t modelCount;
    GfxBrushModel *models; // the first is the map itself
    float mins[3];
    float maxs[3];
    uint32_t checksum;
    int32_t materialMemoryCount;
    MaterialMemory *materialMemory;
    sunflare_t sun;
    float outdoorLookupMatrix[4][4];
    GfxImage *outdoorImage;
    int32_t dynEntClientCount[GFX_DYNENT_TYPE_COUNT];
    int32_t dynEntCellRefCount[GFX_DYNENT_TYPE_COUNT];

    // From here to primaryLightDynEntShadowVis, except sortedSurfIndex: runtime block, zero when loaded.
    uint8_t *smodelVisData[GFX_VIEW_COUNT]; // level of detail + 1, 0: not visible
    uint8_t *surfaceVisData[GFX_VIEW_COUNT];
    GfxDrawSurf *surfaceMaterials;
    uint32_t *surfaceCastsSunShadow; // a bit for each surface
    uint32_t *cellCasterBits;        // a row of cell bits for each cell
    uint8_t *sceneEntCellBits;       // 4096 bits for each cell
    uint8_t *dynEntVisData[GFX_DYNENT_TYPE_COUNT][GFX_VIEW_COUNT];
    uint8_t *dynEntCellBits[GFX_DYNENT_TYPE_COUNT];
    uint16_t *dynEntFirstCellRef[GFX_DYNENT_TYPE_COUNT]; // into dynEntCellRefs
    GfxDynEntCellRef *dynEntCellRefs[GFX_DYNENT_TYPE_COUNT];
    GfxSceneDynModel *sceneDynModel;
    GfxSceneDynBrush *sceneDynBrush;
    uint16_t *sortedSurfIndex; // for each surface of models[0]: its index in surfaces
    uint32_t *primaryLightEntityShadowVis;
    uint32_t *primaryLightDynEntShadowVis[GFX_DYNENT_TYPE_COUNT];

    GfxShadowGeometry *shadowGeom; // one for each primary light
    int32_t massiveAdSurfaceCount;
    GfxMassiveAdSurface *massiveAdSurfaces;
    Material *unknown_2D4; // null in every stock map; nothing in the DLL reads it through its world pointer
};

void Dump_GfxWorld(const void *asset, FILE *out);

} // namespace qos
