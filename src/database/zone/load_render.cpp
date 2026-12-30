#include "load_render.h"

#include <iterator>

namespace qos
{

// ---- image ----

// The load definition and its pixels are in the temp block, where the DLL creates the texture from them
// (Load_Texture, 0x103ADD20) and drops them. The renderer does that later here, so they are copied.
// jb_mp_s: 0x103D1DC0, 0x103D1D40
static void Load_GfxTextureLoad(DiskPtr *slot, GfxTexture *texture)
{
    const GfxImageLoadDef *disk = nullptr;
    size_t size = 0;
    GfxImageLoadDef *loadDef;
    Load_AssetPtr(
        slot, &loadDef,
        [&](GfxImageLoadDef *) {
            disk = Load_Disk<GfxImageLoadDef>();
            if (disk->resourceSize < 0)
                Zone_Error("image with %d bytes of pixels", disk->resourceSize);
            Load_DataArray<uint8_t>(disk->resourceSize);
            size = sizeof(GfxImageLoadDef) + (size_t)disk->resourceSize;
        },
        [&](GfxImageLoadDef *) {
            void *kept = Zone_Alloc(size);
            memcpy(kept, disk, size);
            return (GfxImageLoadDef *)kept;
        });
    texture->loadDef = loadDef;
}

// jb_mp_s: 0x103D3610
static void Load_GfxImage(GfxImage *image)
{
    GfxImageDisk *disk = Load_Disk<GfxImageDisk>();
    image->mapType = disk->mapType;
    memcpy(image->picmip, disk->picmip, sizeof(image->picmip));
    image->noPicmip = disk->noPicmip != 0;
    image->semantic = disk->semantic;
    image->track = disk->track;
    memcpy(image->cardMemory, disk->cardMemory, sizeof(image->cardMemory));
    image->width = disk->width;
    image->height = disk->height;
    image->depth = disk->depth;
    image->category = disk->category;
    image->delayLoadPixels = disk->delayLoadPixels != 0;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &image->name);
    Load_GfxTextureLoad(&disk->texture, &image->texture);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E11B0
static GfxImage *Load_GfxImageAsset(GfxImage *image)
{
    return DB_AddXAsset(ASSET_TYPE_IMAGE, image, image->name);
}

// jb_mp_s: 0x103D45B0
void Load_GfxImagePtr(DiskPtr *slot, GfxImage **image)
{
    Load_AssetPtr(slot, image, Load_GfxImage, Load_GfxImageAsset);
}

// ---- techset ----

// jb_mp_s: 0x103D00B0
static void Load_MaterialVertexDeclaration(const MaterialVertexDeclarationDisk *disk, MaterialVertexDeclaration *decl)
{
    decl->streamCount = disk->streamCount;
    decl->hasOptionalSource = disk->hasOptionalSource != 0;
    memcpy(decl->unknown_02, disk->unknown_02, sizeof(decl->unknown_02));
    memcpy(decl->routing, disk->routing, sizeof(decl->routing));
}

// jb_mp_s: 0x103D4DC0 (vertex), 0x103D4D70 (pixel), 0x103D1CD0, 0x103D1C60
template <typename Shader>
static void Load_MaterialShader(const MaterialShaderDisk *disk, Shader *shader)
{
    shader->prog.programSize = disk->programSize;
    shader->prog.loadForRenderer = disk->loadForRenderer;
    Load_XString(disk->name, &shader->name);
    shader->prog.program = Load_DataInline<uint32_t>(disk->program, 3, disk->programSize);
}

// jb_mp_s: 0x103D1BF0
static void Load_MaterialShaderArgument(const MaterialShaderArgumentDisk *disk, MaterialShaderArgument *arg)
{
    arg->type = disk->type;
    arg->dest = disk->dest;
    if (disk->type == MTL_ARG_LITERAL_VERTEX_CONST || disk->type == MTL_ARG_LITERAL_PIXEL_CONST)
        arg->u.literalConst = Load_Data<float>(disk->u, 3, 4);
    else
        memcpy(&arg->u, &disk->u, sizeof(disk->u));
}

// jb_mp_s: 0x103D5580, 0x103D4400
static void Load_MaterialPass(const MaterialPassDisk *disk, MaterialPass *pass)
{
    pass->perPrimArgCount = disk->perPrimArgCount;
    pass->perObjArgCount = disk->perObjArgCount;
    pass->stableArgCount = disk->stableArgCount;
    pass->customSamplerFlags = disk->customSamplerFlags;

    pass->vertexDecl = Load_StructPtr<MaterialVertexDeclaration, MaterialVertexDeclarationDisk>(
        disk->vertexDecl, 3, 1, Load_MaterialVertexDeclaration);
    pass->vertexShader = Load_StructPtr<MaterialVertexShader, MaterialShaderDisk>(
        disk->vertexShader, 3, 1, Load_MaterialShader<MaterialVertexShader>);
    pass->pixelShader = Load_StructPtr<MaterialPixelShader, MaterialShaderDisk>(
        disk->pixelShader, 3, 1, Load_MaterialShader<MaterialPixelShader>);
    pass->args = Load_StructInline<MaterialShaderArgument, MaterialShaderArgumentDisk>(
        disk->args, 3, disk->perPrimArgCount + disk->perObjArgCount + disk->stableArgCount,
        Load_MaterialShaderArgument);
}

// jb_mp_s: 0x103D6150, 0x103D5B40
static MaterialTechnique *Load_MaterialTechnique()
{
    const MaterialTechniqueDisk *disk = Load_Disk<MaterialTechniqueDisk>();
    const int32_t passCount = disk->passCount;
    MaterialTechnique *technique = (MaterialTechnique *)DB_AllocWide(
        offsetof(MaterialTechnique, passArray) + sizeof(MaterialPass) * (size_t)passCount);
    DB_RegisterWide(disk, sizeof(*disk), technique, sizeof(*technique), 1);
    technique->flags = disk->flags;
    technique->passCount = disk->passCount;

    const MaterialPassDisk *passes = Load_Disk<MaterialPassDisk>(passCount);
    for (int32_t i = 0; i < passCount; ++i)
        Load_MaterialPass(&passes[i], &technique->passArray[i]);
    Load_XString(disk->name, &technique->name);
    return technique;
}

// jb_mp_s: 0x103D69E0
static MaterialTechnique *Load_MaterialTechniquePtr(DiskPtr disk)
{
    if (!disk)
        return nullptr;
    if (disk != DISK_PTR_INLINE)
        return (MaterialTechnique *)DB_ConvertOffsetToWide(disk);
    DB_AllocStreamPos(3);
    return Load_MaterialTechnique();
}

// jb_mp_s: 0x103D6CB0
static void Load_MaterialTechniqueSet(MaterialTechniqueSet *techniqueSet)
{
    const MaterialTechniqueSetDisk *disk = Load_Disk<MaterialTechniqueSetDisk>();
    techniqueSet->worldVertFormat = disk->worldVertFormat;
    memcpy(techniqueSet->unknown_05, disk->unknown_05, sizeof(techniqueSet->unknown_05));
    // The DLL's loader leaves remappedTechniqueSet alone: the renderer sets it.
    techniqueSet->remappedTechniqueSet = nullptr;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &techniqueSet->name);
    for (int32_t i = 0; i < TECHNIQUE_COUNT; ++i)
        techniqueSet->techniques[i] = Load_MaterialTechniquePtr(disk->techniques[i]);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E1200
// The DLL also sets byte_11054A06 here (the technique set overrides are out of date): left to the renderer.
static MaterialTechniqueSet *Load_MaterialTechniqueSetAsset(MaterialTechniqueSet *techniqueSet)
{
    return DB_AddXAsset(ASSET_TYPE_TECHNIQUE_SET, techniqueSet, techniqueSet->name);
}

// jb_mp_s: 0x103D6E40
void Load_MaterialTechniqueSetPtr(DiskPtr *slot, MaterialTechniqueSet **techniqueSet)
{
    Load_AssetPtr(slot, techniqueSet, Load_MaterialTechniqueSet, Load_MaterialTechniqueSetAsset);
}

// ---- material ----

// jb_mp_s: 0x103D4E10, 0x103D0460
static void Load_water_t(water_tDisk *disk, water_t *water)
{
    water->floatTime = disk->floatTime;
    water->M = disk->M;
    water->N = disk->N;
    water->Lx = disk->Lx;
    water->Lz = disk->Lz;
    water->gravity = disk->gravity;
    water->windvel = disk->windvel;
    memcpy(water->winddir, disk->winddir, sizeof(water->winddir));
    water->amplitude = disk->amplitude;
    memcpy(water->codeConstant, disk->codeConstant, sizeof(water->codeConstant));

    water->H0 = Load_DataInline<complex_s>(disk->H0, 3, disk->M * disk->N);
    water->wTerm = Load_DataInline<float>(disk->wTerm, 3, disk->M * disk->N);
    Load_GfxImagePtr(&disk->image, &water->image);
}

// jb_mp_s: 0x103D54F0
static void Load_MaterialWaterDef(const MaterialWaterDefDisk *disk, MaterialWaterDef *waterDef)
{
    waterDef->textureWidth = disk->textureWidth;
    waterDef->horizontalWorldLength = disk->horizontalWorldLength;
    waterDef->verticalWorldLength = disk->verticalWorldLength;
    waterDef->amplitude = disk->amplitude;
    waterDef->windSpeed = disk->windSpeed;
    memcpy(waterDef->windDirection, disk->windDirection, sizeof(waterDef->windDirection));
    waterDef->map = Load_StructPtr<water_t, water_tDisk>(disk->map, 3, 1, Load_water_t);
}

// jb_mp_s: 0x103D6650, 0x103D5AF0
static void Load_MaterialTextureDef(MaterialTextureDefDisk *disk, MaterialTextureDef *textureDef)
{
    textureDef->nameHash = disk->nameHash;
    textureDef->nameStart = disk->nameStart;
    textureDef->nameEnd = disk->nameEnd;
    textureDef->samplerState = disk->samplerState;
    textureDef->semantic = disk->semantic;
    if (disk->semantic == TS_WATER_MAP)
        textureDef->u.water =
            Load_StructInline<MaterialWaterDef, MaterialWaterDefDisk>(disk->u, 3, 1, Load_MaterialWaterDef);
    else
        Load_GfxImagePtr(&disk->u, &textureDef->u.image);
}

// jb_mp_s: 0x103D6F70, 0x103D1F30, 0x103D0020, 0x103D0060
static void Load_Material(Material *material)
{
    MaterialDisk *disk = Load_Disk<MaterialDisk>();
    material->drawSurf = disk->drawSurf;
    material->gameFlags = disk->gameFlags;
    material->sortKey = disk->sortKey;
    material->textureAtlasRowCount = disk->textureAtlasRowCount;
    material->textureAtlasColumnCount = disk->textureAtlasColumnCount;
    material->unknown_14 = disk->unknown_14;
    memcpy(material->stateBitsEntry, disk->stateBitsEntry, sizeof(material->stateBitsEntry));
    material->textureCount = disk->textureCount;
    material->constantCount = disk->constantCount;
    material->stateBitsCount = disk->stateBitsCount;
    material->stateFlags = disk->stateFlags;
    material->colorMapIndex = disk->colorMapIndex;
    memcpy(material->unknown_48, disk->unknown_48, sizeof(material->unknown_48));
    material->animFrameCount = disk->animFrameCount;
    material->unknown_4B = disk->unknown_4B;
    material->animFps = disk->animFps;
    material->unknown_50 = disk->unknown_50;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &material->name);
    Load_MaterialTechniqueSetPtr(&disk->techniqueSet, &material->techniqueSet);
    material->textureTable = Load_StructPtr<MaterialTextureDef, MaterialTextureDefDisk>(
        disk->textureTable, 3, disk->textureCount, Load_MaterialTextureDef);
    material->constantTable = Load_Data<MaterialConstantDef>(disk->constantTable, 15, disk->constantCount);
    material->stateBitsTable = Load_Data<GfxStateBits>(disk->stateBitsTable, 3, disk->stateBitsCount);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E1260
static Material *Load_MaterialAsset(Material *material)
{
    return DB_AddXAsset(ASSET_TYPE_MATERIAL, material, material->name);
}

// jb_mp_s: 0x103D7140
void Load_MaterialHandle(DiskPtr *slot, Material **material)
{
    Load_AssetPtr(slot, material, Load_Material, Load_MaterialAsset);
}

// ---- lightdef ----

// jb_mp_s: 0x103D5440
static void Load_GfxLightDef(GfxLightDef *lightDef)
{
    GfxLightDefDisk *disk = Load_Disk<GfxLightDefDisk>();
    lightDef->attenuation.samplerState = disk->attenuation.samplerState;
    lightDef->lmapLookupStart = disk->lmapLookupStart;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &lightDef->name);
    Load_GfxImagePtr(&disk->attenuation.image, &lightDef->attenuation.image);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0EE0
static GfxLightDef *Load_LightDefAsset(GfxLightDef *lightDef)
{
    return DB_AddXAsset(ASSET_TYPE_LIGHT_DEF, lightDef, lightDef->name);
}

// jb_mp_s: 0x103D5A20
void Load_GfxLightDefPtr(DiskPtr *slot, GfxLightDef **lightDef)
{
    Load_AssetPtr(slot, lightDef, Load_GfxLightDef, Load_LightDefAsset);
}

// ---- font ----

// jb_mp_s: 0x103D7210, 0x103CF680
static void Load_Font(Font_s *font)
{
    Font_sDisk *disk = Load_Disk<Font_sDisk>();
    font->pixelHeight = disk->pixelHeight;
    font->glyphCount = disk->glyphCount;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->fontName, &font->fontName);
    Load_MaterialHandle(&disk->material, &font->material);
    Load_MaterialHandle(&disk->glowMaterial, &font->glowMaterial);
    font->glyphs = Load_Data<Glyph>(disk->glyphs, 3, disk->glyphCount);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0E90
static Font_s *Load_FontAsset(Font_s *font)
{
    return DB_AddXAsset(ASSET_TYPE_FONT, font, font->fontName);
}

// jb_mp_s: 0x103D75F0
void Load_FontHandle(DiskPtr *slot, Font_s **font)
{
    Load_AssetPtr(slot, font, Load_Font, Load_FontAsset);
}

// ---- dumps ----

static const char *Dump_Text(const char *string)
{
    return string ? string : "<null>";
}

// "DXT5", or the number for a format without a four character code.
static const char *Dump_Format(uint32_t format, char (&text)[16])
{
    bool fourCC = true;
    for (int32_t i = 0; i < 4; ++i)
    {
        text[i] = (char)(format >> (8 * i));
        fourCC = fourCC && text[i] >= ' ' && text[i] <= '~';
    }
    text[4] = 0;
    if (!fourCC)
        snprintf(text, sizeof(text), "%u", format);
    return text;
}

static void Dump_GfxImage(const void *asset, FILE *out)
{
    const GfxImage &image = *(const GfxImage *)asset;
    fprintf(out, "  mapType %d size %ux%ux%u category %u semantic %u track %u picmip %u/%u noPicmip %d delayLoad %d\n",
        image.mapType, image.width, image.height, image.depth, image.category, image.semantic, image.track,
        image.picmip[0], image.picmip[1], image.noPicmip, image.delayLoadPixels);
    fprintf(out, "  cardMemory %d %d\n", image.cardMemory[0], image.cardMemory[1]);
    const GfxImageLoadDef *loadDef = image.texture.loadDef;
    if (!loadDef)
    {
        fprintf(out, "  no load definition\n");
        return;
    }
    char format[16];
    fprintf(out, "  levels %u flags 0x%X dimensions %dx%dx%d format %s pixels %d bytes\n", loadDef->levelCount,
        loadDef->flags, loadDef->dimensions[0], loadDef->dimensions[1], loadDef->dimensions[2],
        Dump_Format(loadDef->format, format), loadDef->resourceSize);
}

static void Dump_ShaderProgram(FILE *out, const char *kind, const char *name, const uint32_t *program, uint32_t size,
    uint32_t renderer)
{
    // The first dword is the shader version: 0xFFFE0300 is vs_3_0, 0xFFFF0200 is ps_2_0.
    fprintf(out, "      %s '%s' %u dwords renderer %u version 0x%08X\n", kind, Dump_Text(name), size, renderer,
        program && size ? program[0] : 0);
}

static void Dump_ShaderArgument(FILE *out, const MaterialShaderArgument &arg)
{
    static const char *const typeNames[] = {
        "material vertex const", "literal vertex const", "material sampler", "code vertex const",
        "code sampler", "code pixel const", "material pixel const", "literal pixel const",
    };
    if (arg.type >= std::size(typeNames))
    {
        fprintf(out, "      arg with bad type %u\n", arg.type);
        return;
    }
    fprintf(out, "      arg %s -> %u: ", typeNames[arg.type], arg.dest);
    switch (arg.type)
    {
    case MTL_ARG_LITERAL_VERTEX_CONST:
    case MTL_ARG_LITERAL_PIXEL_CONST:
        if (arg.u.literalConst)
            fprintf(out, "%g %g %g %g\n", arg.u.literalConst[0], arg.u.literalConst[1], arg.u.literalConst[2],
                arg.u.literalConst[3]);
        else
            fprintf(out, "<null>\n");
        break;
    case MTL_ARG_CODE_VERTEX_CONST:
    case MTL_ARG_CODE_PIXEL_CONST:
        fprintf(out, "code %u rows %u+%u\n", arg.u.codeConst.index, arg.u.codeConst.firstRow,
            arg.u.codeConst.rowCount);
        break;
    case MTL_ARG_CODE_PIXEL_SAMPLER:
        fprintf(out, "code %u\n", arg.u.codeSampler);
        break;
    default:
        fprintf(out, "hash 0x%08X\n", arg.u.nameHash);
        break;
    }
}

static void Dump_MaterialPass(FILE *out, const MaterialPass &pass)
{
    if (const MaterialVertexDeclaration *decl = pass.vertexDecl)
    {
        fprintf(out, "      decl %u streams%s:", decl->streamCount, decl->hasOptionalSource ? " (optional)" : "");
        for (int32_t i = 0; i < decl->streamCount && i < (int32_t)std::size(decl->routing); ++i)
            fprintf(out, " %u>%u", decl->routing[i].source, decl->routing[i].dest);
        fputc('\n', out);
    }
    if (const MaterialVertexShader *shader = pass.vertexShader)
        Dump_ShaderProgram(out, "vs", shader->name, shader->prog.program, shader->prog.programSize,
            shader->prog.loadForRenderer);
    if (const MaterialPixelShader *shader = pass.pixelShader)
        Dump_ShaderProgram(out, "ps", shader->name, shader->prog.program, shader->prog.programSize,
            shader->prog.loadForRenderer);
    fprintf(out, "      args prim %u obj %u stable %u samplerFlags 0x%X\n", pass.perPrimArgCount, pass.perObjArgCount,
        pass.stableArgCount, pass.customSamplerFlags);
    const int32_t argCount = pass.perPrimArgCount + pass.perObjArgCount + pass.stableArgCount;
    for (int32_t i = 0; pass.args && i < argCount; ++i)
        Dump_ShaderArgument(out, pass.args[i]);
}

static void Dump_MaterialTechniqueSet(const void *asset, FILE *out)
{
    const MaterialTechniqueSet &techniqueSet = *(const MaterialTechniqueSet *)asset;
    fprintf(out, "  worldVertFormat %u\n", techniqueSet.worldVertFormat);
    for (int32_t i = 0; i < TECHNIQUE_COUNT; ++i)
    {
        const MaterialTechnique *technique = techniqueSet.techniques[i];
        if (!technique)
            continue;
        fprintf(out, "  technique %d '%s' flags 0x%X passes %u\n", i, Dump_Text(technique->name), technique->flags,
            technique->passCount);
        for (int32_t pass = 0; pass < technique->passCount; ++pass)
            Dump_MaterialPass(out, technique->passArray[pass]);
    }
}

static void Dump_TextureDef(FILE *out, const MaterialTextureDef &textureDef)
{
    fprintf(out, "  texture 0x%08X '%c..%c' sampler 0x%02X semantic %u ", textureDef.nameHash, textureDef.nameStart,
        textureDef.nameEnd, textureDef.samplerState, textureDef.semantic);
    if (textureDef.semantic != TS_WATER_MAP)
    {
        fprintf(out, "image '%s'\n", textureDef.u.image ? Dump_Text(textureDef.u.image->name) : "<null>");
        return;
    }
    const MaterialWaterDef *waterDef = textureDef.u.water;
    if (!waterDef)
    {
        fprintf(out, "water <null>\n");
        return;
    }
    fprintf(out, "water width %d lengths %g %g amplitude %g wind %g (%g %g)\n", waterDef->textureWidth,
        waterDef->horizontalWorldLength, waterDef->verticalWorldLength, waterDef->amplitude, waterDef->windSpeed,
        waterDef->windDirection[0], waterDef->windDirection[1]);
    if (const water_t *map = waterDef->map)
        fprintf(out, "    map %dx%d L %g %g gravity %g windvel %g (%g %g) amplitude %g image '%s'\n", map->M, map->N,
            map->Lx, map->Lz, map->gravity, map->windvel, map->winddir[0], map->winddir[1], map->amplitude,
            map->image ? Dump_Text(map->image->name) : "<null>");
}

static void Dump_Material(const void *asset, FILE *out)
{
    const Material &material = *(const Material *)asset;
    fprintf(out, "  techset '%s'\n", material.techniqueSet ? Dump_Text(material.techniqueSet->name) : "<null>");
    fprintf(out, "  gameFlags 0x%02X sortKey %u atlas %ux%u stateFlags 0x%02X drawSurf 0x%08X%08X\n",
        material.gameFlags, material.sortKey, material.textureAtlasRowCount, material.textureAtlasColumnCount,
        material.stateFlags, material.drawSurf.packed[1], material.drawSurf.packed[0]);
    fprintf(out, "  colorMapIndex %u animation %u frames at %g fps\n", material.colorMapIndex, material.animFrameCount,
        material.animFps);
    fprintf(out, "  unknown_14 0x%X unknown_48 %u %u unknown_4B %u unknown_50 %g\n", material.unknown_14,
        material.unknown_48[0], material.unknown_48[1], material.unknown_4B, material.unknown_50);
    fprintf(out, "  stateBitsEntry");
    for (const uint8_t entry : material.stateBitsEntry)
    {
        if (entry == 0xFF)
            fprintf(out, " -");
        else
            fprintf(out, " %u", entry);
    }
    fputc('\n', out);
    for (int32_t i = 0; material.textureTable && i < material.textureCount; ++i)
        Dump_TextureDef(out, material.textureTable[i]);
    for (int32_t i = 0; material.constantTable && i < material.constantCount; ++i)
    {
        const MaterialConstantDef &constant = material.constantTable[i];
        fprintf(out, "  constant 0x%08X '%.*s' %g %g %g %g\n", constant.nameHash, (int)sizeof(constant.name),
            constant.name, constant.literal[0], constant.literal[1], constant.literal[2], constant.literal[3]);
    }
    for (int32_t i = 0; material.stateBitsTable && i < material.stateBitsCount; ++i)
        fprintf(out, "  stateBits %d 0x%08X 0x%08X\n", i, material.stateBitsTable[i].loadBits[0],
            material.stateBitsTable[i].loadBits[1]);
}

static void Dump_GfxLightDef(const void *asset, FILE *out)
{
    const GfxLightDef &lightDef = *(const GfxLightDef *)asset;
    fprintf(out, "  attenuation '%s' sampler 0x%02X lmapLookupStart %d\n",
        lightDef.attenuation.image ? Dump_Text(lightDef.attenuation.image->name) : "<null>",
        lightDef.attenuation.samplerState, lightDef.lmapLookupStart);
}

static void Dump_Font(const void *asset, FILE *out)
{
    const Font_s &font = *(const Font_s *)asset;
    fprintf(out, "  pixelHeight %d glyphs %d material '%s' glow '%s'\n", font.pixelHeight, font.glyphCount,
        font.material ? Dump_Text(font.material->name) : "<null>",
        font.glowMaterial ? Dump_Text(font.glowMaterial->name) : "<null>");
    for (int32_t i = 0; font.glyphs && i < font.glyphCount; ++i)
    {
        const Glyph &glyph = font.glyphs[i];
        fprintf(out, "  glyph %u at %d %d dx %u size %ux%u st %g %g %g %g\n", glyph.letter, glyph.x0, glyph.y0,
            glyph.dx, glyph.pixelWidth, glyph.pixelHeight, glyph.s0, glyph.t0, glyph.s1, glyph.t1);
    }
}

void Dump_RegisterRender()
{
    DB_SetDumpFunction(ASSET_TYPE_MATERIAL, Dump_Material);
    DB_SetDumpFunction(ASSET_TYPE_TECHNIQUE_SET, Dump_MaterialTechniqueSet);
    DB_SetDumpFunction(ASSET_TYPE_IMAGE, Dump_GfxImage);
    DB_SetDumpFunction(ASSET_TYPE_LIGHT_DEF, Dump_GfxLightDef);
    DB_SetDumpFunction(ASSET_TYPE_FONT, Dump_Font);
    DB_SetDumpFunction(ASSET_TYPE_GFXWORLD, Dump_GfxWorld);
}

} // namespace qos
