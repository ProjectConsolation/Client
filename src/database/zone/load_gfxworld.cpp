#include "load_render.h"

namespace qos
{

// jb_mp_s: 0x103D7C80
static void Load_GfxSurface(GfxSurfaceDisk *disk, GfxSurface *surface)
{
    surface->tris = disk->tris;
    surface->lightmapIndex = disk->lightmapIndex;
    surface->reflectionProbeIndex = disk->reflectionProbeIndex;
    surface->primaryLightIndex = disk->primaryLightIndex;
    surface->flags = disk->flags;
    memcpy(surface->bounds, disk->bounds, sizeof(surface->bounds));
    Load_MaterialHandle(&disk->material, &surface->material);
}

// jb_mp_s: 0x103D60E0
static void Load_GfxLight(GfxLightDisk *disk, GfxLight *light)
{
    light->type = disk->type;
    light->canUseShadowMap = disk->canUseShadowMap;
    light->unknown_02 = disk->unknown_02;
    light->unknown_04 = disk->unknown_04;
    light->unknown_06 = disk->unknown_06;
    memcpy(light->color, disk->color, sizeof(light->color));
    memcpy(light->dir, disk->dir, sizeof(light->dir));
    memcpy(light->origin, disk->origin, sizeof(light->origin));
    light->radius = disk->radius;
    light->cosHalfFovOuter = disk->cosHalfFovOuter;
    light->cosHalfFovInner = disk->cosHalfFovInner;
    light->unknown_38 = disk->unknown_38;
    light->spotShadowIndex = disk->spotShadowIndex;
    Load_GfxLightDefPtr(&disk->def, &light->def);
}

// jb_mp_s: 0x103D50C0
static void Load_GfxReflectionProbe(GfxReflectionProbeDisk *disk, GfxReflectionProbe *probe)
{
    memcpy(probe->origin, disk->origin, sizeof(probe->origin));
    Load_GfxImagePtr(&disk->reflectionImage, &probe->reflectionImage);
}

// jb_mp_s: 0x103D8780
static void Load_GfxStaticModelDrawInst(GfxStaticModelDrawInstDisk *disk, GfxStaticModelDrawInst *inst)
{
    inst->cullDist = disk->cullDist;
    inst->placement = disk->placement;
    inst->reflectionProbeIndex = disk->reflectionProbeIndex;
    inst->unknown_3D = disk->unknown_3D;
    inst->lightingHandle = disk->lightingHandle;
    Load_XModelPtr(&disk->model, &inst->model);
}

// jb_mp_s: 0x103D0E40, 0x103D0DD0, 0x103CF8E0
static void Load_GfxAabbTree(const GfxAabbTreeDisk *disk, GfxAabbTree *tree)
{
    memcpy(tree->mins, disk->mins, sizeof(tree->mins));
    memcpy(tree->maxs, disk->maxs, sizeof(tree->maxs));
    tree->surfaceCount = disk->surfaceCount;
    tree->startSurfIndex = disk->startSurfIndex;
    tree->smodelIndexCount = disk->smodelIndexCount;
    tree->childCount = disk->childCount;
    tree->smodelIndexes = Load_Data<uint32_t>(disk->smodelIndexes, 3, disk->smodelIndexCount);
    tree->children =
        Load_StructInline<GfxAabbTree, GfxAabbTreeDisk>(disk->children, 3, disk->childCount, Load_GfxAabbTree);
}

static void Load_GfxCell(const GfxCellDisk *disk, GfxCell *cell);

// jb_mp_s: 0x103D0D50, 0x103D0740
static void Load_GfxPortal(const GfxPortalDisk *disk, GfxPortal *portal)
{
    // The pointers in writable only mean something while the portals are walked.
    portal->writable = {};
    portal->plane = disk->plane;
    portal->vertexCount = disk->vertexCount;
    memcpy(portal->hullAxis, disk->hullAxis, sizeof(portal->hullAxis));
    portal->cell = Load_StructPtr<GfxCell, GfxCellDisk>(disk->cell, 3, 1, Load_GfxCell);
    portal->vertices = (float(*)[3])Load_DataInline<float>(disk->vertices, 3, 3 * disk->vertexCount);
}

// jb_mp_s: 0x103D2620, 0x103D3C10, 0x103D25C0
static void Load_GfxCell(const GfxCellDisk *disk, GfxCell *cell)
{
    memcpy(cell->mins, disk->mins, sizeof(cell->mins));
    memcpy(cell->maxs, disk->maxs, sizeof(cell->maxs));
    cell->portalCount = disk->portalCount;
    cell->cullGroupCount = disk->cullGroupCount;
    cell->reflectionProbeCount = disk->reflectionProbeCount;
    cell->aabbTree = Load_StructInline<GfxAabbTree, GfxAabbTreeDisk>(disk->aabbTree, 3, 1, Load_GfxAabbTree);
    cell->portals = Load_StructInline<GfxPortal, GfxPortalDisk>(disk->portals, 3, disk->portalCount, Load_GfxPortal);
    cell->cullGroups = Load_DataInline<int32_t>(disk->cullGroups, 3, disk->cullGroupCount);
    cell->reflectionProbes = Load_DataInline<uint8_t>(disk->reflectionProbes, 0, disk->reflectionProbeCount);
}

// jb_mp_s: 0x103D53B0
static void Load_GfxLightmapArray(GfxLightmapArrayDisk *disk, GfxLightmapArray *lightmap)
{
    Load_GfxImagePtr(&disk->primary, &lightmap->primary);
    Load_GfxImagePtr(&disk->secondary, &lightmap->secondary);
}

// jb_mp_s: 0x103D0B40
static void Load_GfxLightGrid(const GfxLightGridDisk *disk, GfxLightGrid *lightGrid)
{
    lightGrid->sunPrimaryLightIndex = disk->sunPrimaryLightIndex;
    memcpy(lightGrid->mins, disk->mins, sizeof(lightGrid->mins));
    memcpy(lightGrid->maxs, disk->maxs, sizeof(lightGrid->maxs));
    lightGrid->rowAxis = disk->rowAxis;
    lightGrid->colAxis = disk->colAxis;
    lightGrid->rawRowDataSize = disk->rawRowDataSize;
    lightGrid->entryCount = disk->entryCount;
    lightGrid->colorCount = disk->colorCount;

    if (disk->rowDataStart)
    {
        if (disk->rowAxis > 2)
            Zone_Error("light grid with row axis %u", disk->rowAxis);
        const int32_t rowCount = disk->maxs[disk->rowAxis] - disk->mins[disk->rowAxis] + 1;
        lightGrid->rowDataStart = Load_DataInline<uint16_t>(disk->rowDataStart, 1, rowCount);
    }
    lightGrid->rawRowData = Load_DataInline<uint8_t>(disk->rawRowData, 0, disk->rawRowDataSize);
    lightGrid->entries = Load_DataInline<GfxLightGridEntry>(disk->entries, 3, disk->entryCount);
    lightGrid->colors = Load_DataInline<GfxLightGridColors>(disk->colors, 3, disk->colorCount);
}

// jb_mp_s: 0x103D76C0
static void Load_MaterialMemory(MaterialMemoryDisk *disk, MaterialMemory *materialMemory)
{
    materialMemory->memory = disk->memory;
    Load_MaterialHandle(&disk->material, &materialMemory->material);
}

// Part of 0x103D8960
static void Load_sunflare_t(sunflare_tDisk *disk, sunflare_t *sun)
{
    sun->hasValidData = disk->hasValidData != 0;
    sun->spriteSize = disk->spriteSize;
    sun->flareMinSize = disk->flareMinSize;
    sun->flareMinDot = disk->flareMinDot;
    sun->flareMaxSize = disk->flareMaxSize;
    sun->flareMaxDot = disk->flareMaxDot;
    sun->flareMaxAlpha = disk->flareMaxAlpha;
    sun->flareFadeInTime = disk->flareFadeInTime;
    sun->flareFadeOutTime = disk->flareFadeOutTime;
    sun->blindMinDot = disk->blindMinDot;
    sun->blindMaxDot = disk->blindMaxDot;
    sun->blindMaxDarken = disk->blindMaxDarken;
    sun->blindFadeInTime = disk->blindFadeInTime;
    sun->blindFadeOutTime = disk->blindFadeOutTime;
    sun->glareMinDot = disk->glareMinDot;
    sun->glareMaxDot = disk->glareMaxDot;
    sun->glareMaxLighten = disk->glareMaxLighten;
    sun->glareFadeInTime = disk->glareFadeInTime;
    sun->glareFadeOutTime = disk->glareFadeOutTime;
    memcpy(sun->sunFxPosition, disk->sunFxPosition, sizeof(sun->sunFxPosition));
    Load_MaterialHandle(&disk->spriteMaterial, &sun->spriteMaterial);
    Load_MaterialHandle(&disk->flareMaterial, &sun->flareMaterial);
}

// jb_mp_s: 0x103D2560, 0x103D0A70
static void Load_GfxShadowGeometry(const GfxShadowGeometryDisk *disk, GfxShadowGeometry *shadowGeom)
{
    shadowGeom->surfaceCount = disk->surfaceCount;
    shadowGeom->smodelCount = disk->smodelCount;
    shadowGeom->sortedSurfIndex = Load_DataInline<uint16_t>(disk->sortedSurfIndex, 1, disk->surfaceCount);
    shadowGeom->smodelIndex = Load_DataInline<uint16_t>(disk->smodelIndex, 1, disk->smodelCount);
}

// Memory the renderer writes to: takes room in the runtime block and nothing from the zone.
template <typename T>
static T *Load_Runtime(DiskPtr disk, int32_t alignmentMask, int32_t count)
{
    DB_PushStreamPos(XFILE_BLOCK_RUNTIME);
    T *data = Load_DataInline<T>(disk, alignmentMask, count);
    DB_PopStreamPos();
    return data;
}

// The runtime block's part of 0x103D8960.
static void Load_GfxWorldRuntime(const GfxWorldDisk *disk, GfxWorld *world, int32_t surfaceCount)
{
    for (int32_t view = 0; view < GFX_VIEW_COUNT; ++view)
        world->smodelVisData[view] = Load_Runtime<uint8_t>(disk->smodelVisData[view], 0, disk->smodelCount);
    for (int32_t view = 0; view < GFX_VIEW_COUNT; ++view)
        world->surfaceVisData[view] = Load_Runtime<uint8_t>(disk->surfaceVisData[view], 0, surfaceCount);
    world->surfaceMaterials = Load_Runtime<GfxDrawSurf>(disk->surfaceMaterials, 3, surfaceCount);
    world->surfaceCastsSunShadow = Load_Runtime<uint32_t>(disk->surfaceCastsSunShadow, 3, (surfaceCount >> 5) + 1);

    const int32_t cellCount = disk->cellCount;
    world->cellCasterBits =
        Load_Runtime<uint32_t>(disk->cellCasterBits, 3, cellCount * (((cellCount - 1) >> 5) + 1));
    world->sceneEntCellBits = Load_Runtime<uint8_t>(disk->sceneEntCellBits, 0, ((cellCount << 12) >> 3) + 1);

    // By view first, then by type.
    for (int32_t view = 0; view < GFX_VIEW_COUNT; ++view)
        for (int32_t type = 0; type < GFX_DYNENT_TYPE_COUNT; ++type)
            world->dynEntVisData[type][view] =
                Load_Runtime<uint8_t>(disk->dynEntVisData[type][view], 0, disk->dynEntClientCount[type]);
    for (int32_t type = 0; type < GFX_DYNENT_TYPE_COUNT; ++type)
        world->dynEntCellBits[type] = Load_Runtime<uint8_t>(
            disk->dynEntCellBits[type], 0, ((cellCount * disk->dynEntClientCount[type]) >> 3) + 1);
    for (int32_t type = 0; type < GFX_DYNENT_TYPE_COUNT; ++type)
        world->dynEntFirstCellRef[type] =
            Load_Runtime<uint16_t>(disk->dynEntFirstCellRef[type], 1, disk->dynEntClientCount[type]);
    for (int32_t type = 0; type < GFX_DYNENT_TYPE_COUNT; ++type)
        world->dynEntCellRefs[type] =
            Load_Runtime<GfxDynEntCellRef>(disk->dynEntCellRefs[type], 3, disk->dynEntCellRefCount[type]);
    world->sceneDynModel = Load_Runtime<GfxSceneDynModel>(disk->sceneDynModel, 3, disk->dynEntClientCount[0]);
    world->sceneDynBrush = Load_Runtime<GfxSceneDynBrush>(disk->sceneDynBrush, 3, disk->dynEntClientCount[1]);

    // One bit for each entity and each primary light after the sun.
    const int32_t shadowLightCount = (int32_t)(disk->primaryLightCount - disk->sunPrimaryLightIndex - 1);
    world->primaryLightEntityShadowVis =
        Load_Runtime<uint32_t>(disk->primaryLightEntityShadowVis, 3, shadowLightCount << 12);
    for (int32_t type = 0; type < GFX_DYNENT_TYPE_COUNT; ++type)
        world->primaryLightDynEntShadowVis[type] = Load_Runtime<uint32_t>(
            disk->primaryLightDynEntShadowVis[type], 3, disk->dynEntClientCount[type] * shadowLightCount);
}

// The fields without a pointer or a load of their own.
static void Load_GfxWorldFields(const GfxWorldDisk *disk, GfxWorld *world)
{
    world->planeCount = disk->planeCount;
    world->nodeCount = disk->nodeCount;
    world->indexCount = disk->indexCount;
    world->surfaceCount = disk->surfaceCount;
    world->unknown_28 = disk->unknown_28;
    world->litSurfsBegin = disk->litSurfsBegin;
    world->litSurfsEnd = disk->litSurfsEnd;
    world->decalSurfsBegin = disk->decalSurfsBegin;
    world->decalSurfsEnd = disk->decalSurfsEnd;
    world->skySurfCount = disk->skySurfCount;
    world->skySamplerState = disk->skySamplerState;
    world->vertexCount = disk->vertexCount;
    world->vertexLayerDataSize = disk->vertexLayerDataSize;
    world->sunParse = disk->sunParse;
    memcpy(world->sunColorFromBsp, disk->sunColorFromBsp, sizeof(world->sunColorFromBsp));
    world->sunPrimaryLightIndex = disk->sunPrimaryLightIndex;
    world->primaryLightCount = disk->primaryLightCount;
    world->dynamicLightCount = disk->dynamicLightCount;
    world->cullGroupCount = disk->cullGroupCount;
    world->reflectionProbeCount = disk->reflectionProbeCount;
    world->smodelCount = disk->smodelCount;
    world->cellCount = disk->cellCount;
    world->cellBitsCount = disk->cellBitsCount;
    world->lightmapCount = disk->lightmapCount;
    world->modelCount = disk->modelCount;
    memcpy(world->mins, disk->mins, sizeof(world->mins));
    memcpy(world->maxs, disk->maxs, sizeof(world->maxs));
    world->checksum = disk->checksum;
    world->materialMemoryCount = disk->materialMemoryCount;
    memcpy(world->outdoorLookupMatrix, disk->outdoorLookupMatrix, sizeof(world->outdoorLookupMatrix));
    memcpy(world->dynEntClientCount, disk->dynEntClientCount, sizeof(world->dynEntClientCount));
    memcpy(world->dynEntCellRefCount, disk->dynEntCellRefCount, sizeof(world->dynEntCellRefCount));
    world->massiveAdSurfaceCount = disk->massiveAdSurfaceCount;
}

// The DLL makes the vertex buffers when the world is set (0x104436D0), not here.
// jb_mp_s: 0x103D8960, 0x103CFFA0, 0x103D01D0, 0x103D0290, 0x103D0C90, 0x103D0D00, 0x103CF6C0
static void Load_GfxWorld(GfxWorld *world)
{
    GfxWorldDisk *disk = Load_Disk<GfxWorldDisk>();
    Load_GfxWorldFields(disk, world);

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &world->name);
    Load_XString(disk->baseName, &world->baseName);
    world->planes = Load_Data<cplane_s>(disk->planes, 3, disk->planeCount);
    world->nodes = Load_DataInline<uint16_t>(disk->nodes, 1, disk->nodeCount);
    world->indices = Load_DataInline<uint16_t>(disk->indices, 1, disk->indexCount);
    world->surfaces =
        Load_StructInline<GfxSurface, GfxSurfaceDisk>(disk->surfaces, 3, disk->surfaceCount, Load_GfxSurface);
    world->skyStartSurfs = Load_DataInline<int32_t>(disk->skyStartSurfs, 3, disk->skySurfCount);
    Load_GfxImagePtr(&disk->skyImage, &world->skyImage);
    Load_XString(disk->skyBoxModel, &world->skyBoxModel);
    world->sunLight = Load_StructPtr<GfxLight, GfxLightDisk>(disk->sunLight, 3, 1, Load_GfxLight);
    world->reflectionProbes = Load_StructInline<GfxReflectionProbe, GfxReflectionProbeDisk>(
        disk->reflectionProbes, 3, disk->reflectionProbeCount, Load_GfxReflectionProbe);
    world->cullGroups = Load_DataInline<GfxCullGroup>(disk->cullGroups, 3, disk->cullGroupCount);
    world->smodelDrawInsts = Load_StructInline<GfxStaticModelDrawInst, GfxStaticModelDrawInstDisk>(
        disk->smodelDrawInsts, 3, disk->smodelCount, Load_GfxStaticModelDrawInst);
    world->smodelInsts = Load_DataInline<GfxStaticModelInst>(disk->smodelInsts, 3, disk->smodelCount);
    world->cells = Load_StructInline<GfxCell, GfxCellDisk>(disk->cells, 3, disk->cellCount, Load_GfxCell);
    world->lightmaps = Load_StructInline<GfxLightmapArray, GfxLightmapArrayDisk>(
        disk->lightmaps, 3, disk->lightmapCount, Load_GfxLightmapArray);
    Load_GfxLightGrid(&disk->lightGrid, &world->lightGrid);
    world->models = Load_DataInline<GfxBrushModel>(disk->models, 3, disk->modelCount);
    world->materialMemory = Load_StructInline<MaterialMemory, MaterialMemoryDisk>(
        disk->materialMemory, 3, disk->materialMemoryCount, Load_MaterialMemory);
    world->vd.vertices = Load_DataInline<GfxWorldVertex>(disk->vertices, 3, disk->vertexCount);
    world->vld.data = Load_DataInline<uint8_t>(disk->vertexLayerData, 0, disk->vertexLayerDataSize);
    Load_sunflare_t(&disk->sun, &world->sun);
    Load_GfxImagePtr(&disk->outdoorImage, &world->outdoorImage);

    // The DLL sizes these by the surfaces of the first model, which leaves out those of the other models.
    const int32_t surfaceCount = world->models && world->modelCount > 0 ? world->models[0].surfaceCount : 0;
    Load_GfxWorldRuntime(disk, world, surfaceCount);

    world->sortedSurfIndex = Load_DataInline<uint16_t>(disk->sortedSurfIndex, 1, surfaceCount);
    world->shadowGeom = Load_StructInline<GfxShadowGeometry, GfxShadowGeometryDisk>(
        disk->shadowGeom, 3, (int32_t)disk->primaryLightCount, Load_GfxShadowGeometry);
    world->massiveAdSurfaces =
        Load_DataInline<GfxMassiveAdSurface>(disk->massiveAdSurfaces, 3, disk->massiveAdSurfaceCount);
    Load_MaterialHandle(&disk->unknown_2D4, &world->unknown_2D4);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0F30
static GfxWorld *Load_GfxWorldAsset(GfxWorld *world)
{
    return DB_AddXAsset(ASSET_TYPE_GFXWORLD, world, world->name);
}

// jb_mp_s: 0x103D9ED0
void Load_GfxWorldPtr(DiskPtr *slot, GfxWorld **world)
{
    Load_AssetPtr(slot, world, Load_GfxWorld, Load_GfxWorldAsset);
}

// ---- dump ----

static constexpr int32_t DUMP_LIMIT = 8; // of the long arrays only the first entries are printed

static const char *Dump_Text(const char *string)
{
    return string ? string : "<null>";
}

template <typename T>
static const char *Dump_Name(const T *asset)
{
    return asset ? Dump_Text(asset->name) : "<null>";
}

static void Dump_Vec3(FILE *out, const char *label, const float *v)
{
    fprintf(out, " %s (%g %g %g)", label, v[0], v[1], v[2]);
}

static int32_t Dump_Count(const void *array, int32_t count)
{
    return !array ? 0 : count < DUMP_LIMIT ? count : DUMP_LIMIT;
}

static void Dump_Sun(FILE *out, const GfxWorld &world)
{
    const SunLightParseParams &parse = world.sunParse;
    fprintf(out, "  sunParse '%.*s' ambientScale %g diffuseFraction %g sunLight %g", (int)sizeof(parse.name),
        parse.name, parse.ambientScale, parse.diffuseFraction, parse.sunLight);
    Dump_Vec3(out, "ambient", parse.ambientColor);
    Dump_Vec3(out, "sun", parse.sunColor);
    Dump_Vec3(out, "diffuse", parse.diffuseColor);
    Dump_Vec3(out, "angles", parse.angles);
    fprintf(out, " diffuseSet %u\n", parse.diffuseColorHasBeenSet);
    if (const GfxLight *light = world.sunLight)
    {
        fprintf(out, "  sunLight type %u shadow %u", light->type, light->canUseShadowMap);
        Dump_Vec3(out, "color", light->color);
        Dump_Vec3(out, "dir", light->dir);
        Dump_Vec3(out, "origin", light->origin);
        fprintf(out, " radius %g def '%s'\n", light->radius, Dump_Name(light->def));
    }
    const sunflare_t &sun = world.sun;
    fprintf(out, "  sunflare valid %d sprite '%s' flare '%s' spriteSize %g flare size %g..%g dot %g..%g alpha %g "
                 "fade %d/%d\n",
        sun.hasValidData, Dump_Name(sun.spriteMaterial), Dump_Name(sun.flareMaterial), sun.spriteSize,
        sun.flareMinSize, sun.flareMaxSize, sun.flareMinDot, sun.flareMaxDot, sun.flareMaxAlpha, sun.flareFadeInTime,
        sun.flareFadeOutTime);
    fprintf(out, "    blind dot %g..%g darken %g fade %d/%d glare dot %g..%g lighten %g fade %d/%d", sun.blindMinDot,
        sun.blindMaxDot, sun.blindMaxDarken, sun.blindFadeInTime, sun.blindFadeOutTime, sun.glareMinDot,
        sun.glareMaxDot, sun.glareMaxLighten, sun.glareFadeInTime, sun.glareFadeOutTime);
    Dump_Vec3(out, "fxPosition", sun.sunFxPosition);
    fputc('\n', out);
}

static void Dump_Surfaces(FILE *out, const GfxWorld &world)
{
    fprintf(out, "  %d surfaces, lit %u..%u decal %u..%u, %d indices, %d vertices, %d bytes of layer data\n",
        world.surfaceCount, world.litSurfsBegin, world.litSurfsEnd, world.decalSurfsBegin, world.decalSurfsEnd,
        world.indexCount, world.vertexCount, world.vertexLayerDataSize);
    for (int32_t i = 0; i < Dump_Count(world.surfaces, world.surfaceCount); ++i)
    {
        const GfxSurface &surface = world.surfaces[i];
        fprintf(out, "    surface '%s' vertex %d+%u tris %u at index %d layer %d lightmap %u probe %u light %u "
                     "flags 0x%X",
            Dump_Name(surface.material), surface.tris.firstVertex, surface.tris.vertexCount, surface.tris.triCount,
            surface.tris.baseIndex, surface.tris.vertexLayerData, surface.lightmapIndex, surface.reflectionProbeIndex,
            surface.primaryLightIndex, surface.flags);
        Dump_Vec3(out, "mins", surface.bounds[0]);
        Dump_Vec3(out, "maxs", surface.bounds[1]);
        fputc('\n', out);
    }
    for (int32_t i = 0; i < Dump_Count(world.vd.vertices, world.vertexCount); ++i)
    {
        const GfxWorldVertex &vertex = world.vd.vertices[i];
        fprintf(out, "    vertex");
        Dump_Vec3(out, "xyz", vertex.xyz);
        fprintf(out, " binormalSign %g color %u %u %u %u st %g %g lmap %g %g\n", vertex.binormalSign, vertex.color[0],
            vertex.color[1], vertex.color[2], vertex.color[3], vertex.texCoord[0], vertex.texCoord[1],
            vertex.lmapCoord[0], vertex.lmapCoord[1]);
    }
    fprintf(out, "  sky image '%s' sampler 0x%02X model '%s' surfaces", Dump_Name(world.skyImage),
        world.skySamplerState, Dump_Text(world.skyBoxModel));
    for (int32_t i = 0; world.skyStartSurfs && i < world.skySurfCount; ++i)
        fprintf(out, " %d", world.skyStartSurfs[i]);
    fputc('\n', out);
}

static void Dump_StaticModels(FILE *out, const GfxWorld &world)
{
    fprintf(out, "  %d static models\n", world.smodelCount);
    for (int32_t i = 0; i < Dump_Count(world.smodelDrawInsts, world.smodelCount); ++i)
    {
        const GfxStaticModelDrawInst &draw = world.smodelDrawInsts[i];
        // Every asset but an image starts with its name.
        const char *model = draw.model ? *(const char *const *)draw.model : nullptr;
        fprintf(out, "    '%s' scale %g cullDist %g probe %u", Dump_Text(model), draw.placement.scale, draw.cullDist,
            draw.reflectionProbeIndex);
        Dump_Vec3(out, "origin", draw.placement.origin);
        if (world.smodelInsts)
        {
            const GfxStaticModelInst &inst = world.smodelInsts[i];
            Dump_Vec3(out, "mins", inst.mins);
            Dump_Vec3(out, "maxs", inst.maxs);
            fprintf(out, " groundLighting 0x%08X light %u", inst.groundLighting, inst.primaryLightIndex);
        }
        fputc('\n', out);
    }
}

static void Dump_Cells(FILE *out, const GfxWorld &world)
{
    fprintf(out, "  %d cells (%d bytes of bits), %d planes, %d nodes\n", world.cellCount, world.cellBitsCount,
        world.planeCount, world.nodeCount);
    for (int32_t i = 0; world.cells && i < world.cellCount; ++i)
    {
        const GfxCell &cell = world.cells[i];
        fprintf(out, "    cell %d", i);
        Dump_Vec3(out, "mins", cell.mins);
        Dump_Vec3(out, "maxs", cell.maxs);
        fprintf(out, " cullGroups %d probes %u", cell.cullGroupCount, cell.reflectionProbeCount);
        if (const GfxAabbTree *tree = cell.aabbTree)
            fprintf(out, " tree surfs %d+%d smodels %d children %d", tree->startSurfIndex, tree->surfaceCount,
                tree->smodelIndexCount, tree->childCount);
        fprintf(out, " portals to");
        for (int32_t j = 0; cell.portals && j < cell.portalCount; ++j)
        {
            const GfxPortal &portal = cell.portals[j];
            fprintf(out, " %d(%u)", portal.cell ? (int32_t)(portal.cell - world.cells) : -1, portal.vertexCount);
        }
        fputc('\n', out);
    }
}

static void Dump_Lighting(FILE *out, const GfxWorld &world)
{
    fprintf(out, "  sun is light %u, %u primary lights, %u dynamic lights\n", world.sunPrimaryLightIndex,
        world.primaryLightCount, world.dynamicLightCount);
    for (uint32_t i = 0; world.shadowGeom && i < world.primaryLightCount; ++i)
        fprintf(out, "    shadowGeom %u: %u surfaces %u static models\n", i, world.shadowGeom[i].surfaceCount,
            world.shadowGeom[i].smodelCount);
    for (int32_t i = 0; world.lightmaps && i < world.lightmapCount; ++i)
        fprintf(out, "  lightmap %d '%s' '%s'\n", i, Dump_Name(world.lightmaps[i].primary),
            Dump_Name(world.lightmaps[i].secondary));
    for (int32_t i = 0; world.reflectionProbes && i < world.reflectionProbeCount; ++i)
    {
        fprintf(out, "  probe %d '%s'", i, Dump_Name(world.reflectionProbes[i].reflectionImage));
        Dump_Vec3(out, "origin", world.reflectionProbes[i].origin);
        fputc('\n', out);
    }
    const GfxLightGrid &grid = world.lightGrid;
    fprintf(out, "  lightGrid sun %u mins %u %u %u maxs %u %u %u axes %u %u rowData %d entries %d colors %d\n",
        grid.sunPrimaryLightIndex, grid.mins[0], grid.mins[1], grid.mins[2], grid.maxs[0], grid.maxs[1], grid.maxs[2],
        grid.rowAxis, grid.colAxis, grid.rawRowDataSize, grid.entryCount, grid.colorCount);
    for (int32_t i = 0; i < Dump_Count(grid.entries, grid.entryCount); ++i)
        fprintf(out, "    entry colors %u light %u needsTrace %u\n", grid.entries[i].colorsIndex,
            grid.entries[i].primaryLightIndex, grid.entries[i].needsTrace);
}

void Dump_GfxWorld(const void *asset, FILE *out)
{
    const GfxWorld &world = *(const GfxWorld *)asset;
    fprintf(out, "  baseName '%s' checksum 0x%08X unknown_28 %u unknown_2D4 '%s'", Dump_Text(world.baseName),
        world.checksum, world.unknown_28, Dump_Name(world.unknown_2D4));
    Dump_Vec3(out, "mins", world.mins);
    Dump_Vec3(out, "maxs", world.maxs);
    fputc('\n', out);
    Dump_Surfaces(out, world);
    Dump_StaticModels(out, world);
    Dump_Cells(out, world);
    Dump_Lighting(out, world);
    Dump_Sun(out, world);

    fprintf(out, "  outdoor image '%s'\n", Dump_Name(world.outdoorImage));
    for (const float(&row)[4] : world.outdoorLookupMatrix)
        fprintf(out, "    %g %g %g %g\n", row[0], row[1], row[2], row[3]);
    fprintf(out, "  %d brush models\n", world.modelCount);
    for (int32_t i = 0; i < Dump_Count(world.models, world.modelCount); ++i)
    {
        const GfxBrushModel &model = world.models[i];
        fprintf(out, "    surfaces %d+%d unknown_38 %u", model.startSurfIndex, model.surfaceCount, model.unknown_38);
        Dump_Vec3(out, "mins", model.bounds[0]);
        Dump_Vec3(out, "maxs", model.bounds[1]);
        fputc('\n', out);
    }
    fprintf(out, "  %d cull groups\n", world.cullGroupCount);
    for (int32_t i = 0; i < Dump_Count(world.cullGroups, world.cullGroupCount); ++i)
        fprintf(out, "    surfaces %d+%d\n", world.cullGroups[i].startSurfIndex, world.cullGroups[i].surfaceCount);
    fprintf(out, "  %d materials with memory\n", world.materialMemoryCount);
    for (int32_t i = 0; i < Dump_Count(world.materialMemory, world.materialMemoryCount); ++i)
        fprintf(out, "    '%s' %d\n", Dump_Name(world.materialMemory[i].material), world.materialMemory[i].memory);
    fprintf(out, "  dynamic entities: models %d (%d cell refs) brushes %d (%d cell refs)\n", world.dynEntClientCount[0],
        world.dynEntCellRefCount[0], world.dynEntClientCount[1], world.dynEntCellRefCount[1]);
    for (int32_t i = 0; world.massiveAdSurfaces && i < world.massiveAdSurfaceCount; ++i)
    {
        fprintf(out, "  advertisement on sorted surface %u", world.massiveAdSurfaces[i].sortedSurfIndex);
        Dump_Vec3(out, "normal", world.massiveAdSurfaces[i].normal);
        fputc('\n', out);
    }
}

} // namespace qos
