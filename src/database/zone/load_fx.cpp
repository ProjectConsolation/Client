#include "load_fx.h"

namespace qos
{

// The part of FxElemDef in front of its first pointer is the same in both forms.
static constexpr size_t FX_ELEM_DEF_HEAD_SIZE = offsetof(FxElemDefDisk, velSamples);
static_assert(offsetof(FxElemDef, spawnFrustumCullRadius) == offsetof(FxElemDefDisk, spawnFrustumCullRadius));
static_assert(offsetof(FxElemDef, atlas) == offsetof(FxElemDefDisk, atlas));
static_assert(offsetof(FxElemDef, visStateIntervalCount) == offsetof(FxElemDefDisk, visStateIntervalCount));
static_assert(offsetof(FxElemDefDisk, visStateIntervalCount) + 1 == FX_ELEM_DEF_HEAD_SIZE);

// jb_mp_s: 0x103D17B0, without the search for the effect of that name
static void Load_FxEffectDefFromName(DiskPtr disk, FxEffectDefRef *effectDef)
{
    Load_XString(disk, &effectDef->name);
}

// jb_mp_s: 0x103D86B0
static void Load_FxElemVisuals(uint8_t elemType, DiskPtr *disk, FxElemVisuals *visuals)
{
    switch (elemType)
    {
    case FX_ELEM_TYPE_MODEL:
        Load_XModelPtr(disk, &visuals->model);
        break;
    case FX_ELEM_TYPE_RUNNER:
        Load_FxEffectDefFromName(*disk, &visuals->effectDef);
        break;
    case FX_ELEM_TYPE_SOUND:
        Load_XString(*disk, &visuals->soundName);
        break;
    case FX_ELEM_TYPE_OMNI_LIGHT:
    case FX_ELEM_TYPE_SPOT_LIGHT:
        visuals->anonymous = nullptr;
        break;
    default:
        Load_MaterialHandle(disk, &visuals->material);
        break;
    }
}

// jb_mp_s: 0x103D7EA0 (the loop of Load_FxElemMarkVisualsArray)
static void Load_FxElemMarkVisuals(FxElemMarkVisualsDisk *disk, FxElemMarkVisuals *visuals)
{
    for (int32_t i = 0; i < 2; ++i)
        Load_MaterialHandle(&disk->materials[i], &visuals->materials[i]);
}

// jb_mp_s: 0x103D9D90, 0x103D8890 (Load_FxElemVisualsArray)
static void Load_FxElemDefVisuals(FxElemDefDisk *disk, FxElemDef *elemDef)
{
    const uint8_t elemType = disk->elemType;
    if (elemType == FX_ELEM_TYPE_DECAL)
    {
        elemDef->visuals.markArray = Load_StructInline<FxElemMarkVisuals, FxElemMarkVisualsDisk>(
            disk->visuals, 3, disk->visualCount, Load_FxElemMarkVisuals);
    }
    else if (disk->visualCount > 1)
    {
        elemDef->visuals.array = Load_StructInline<FxElemVisuals, DiskPtr>(disk->visuals, 3, disk->visualCount,
            [elemType](DiskPtr *slot, FxElemVisuals *visuals) { Load_FxElemVisuals(elemType, slot, visuals); });
    }
    else
    {
        Load_FxElemVisuals(elemType, &disk->visuals, &elemDef->visuals.instance);
    }
}

// jb_mp_s: 0x103D16D0
static void Load_FxTrailDef(FxTrailDefDisk *disk, FxTrailDef *trailDef)
{
    trailDef->scrollTimeMsec = disk->scrollTimeMsec;
    trailDef->repeatDist = disk->repeatDist;
    trailDef->splitDist = disk->splitDist;
    trailDef->vertCount = disk->vertCount;
    trailDef->verts = Load_DataInline<FxTrailVertex>(disk->verts, 3, disk->vertCount);
    trailDef->indCount = disk->indCount;
    trailDef->inds = Load_DataInline<uint16_t>(disk->inds, 1, disk->indCount);
}

// jb_mp_s: 0x103DA320
static void Load_FxElemDef(FxElemDefDisk *disk, FxElemDef *elemDef)
{
    memcpy(elemDef, disk, FX_ELEM_DEF_HEAD_SIZE);
    memcpy(elemDef->collMins, disk->collMins, sizeof(elemDef->collMins));
    memcpy(elemDef->collMaxs, disk->collMaxs, sizeof(elemDef->collMaxs));
    elemDef->emitDist = disk->emitDist;
    elemDef->emitDistVariance = disk->emitDistVariance;
    elemDef->sortOrder = disk->sortOrder;
    elemDef->lightingFrac = disk->lightingFrac;
    elemDef->useItemClip = disk->useItemClip;
    elemDef->unused[0] = disk->unused[0];

    elemDef->velSamples = Load_DataInline<FxElemVelStateSample>(disk->velSamples, 3, disk->velIntervalCount + 1);
    elemDef->visSamples = Load_DataInline<FxElemVisStateSample>(disk->visSamples, 3, disk->visStateIntervalCount + 1);
    Load_FxElemDefVisuals(disk, elemDef);
    Load_FxEffectDefFromName(disk->effectOnImpact, &elemDef->effectOnImpact);
    Load_FxEffectDefFromName(disk->effectOnDeath, &elemDef->effectOnDeath);
    Load_FxEffectDefFromName(disk->effectEmitted, &elemDef->effectEmitted);
    elemDef->trailDef = Load_StructInline<FxTrailDef, FxTrailDefDisk>(disk->trailDef, 3, 1, Load_FxTrailDef);
}

// jb_mp_s: 0x103DA790, 0x103DA6D0 (Load_FxElemDefArray)
static void Load_FxEffectDef(FxEffectDef *fx)
{
    const FxEffectDefDisk *disk = Load_Disk<FxEffectDefDisk>();
    fx->totalSize = disk->totalSize;
    fx->flags = disk->flags;
    fx->msecLoopingLife = disk->msecLoopingLife;
    fx->elemDefCountLooping = disk->elemDefCountLooping;
    fx->elemDefCountOneShot = disk->elemDefCountOneShot;
    fx->elemDefCountEmission = disk->elemDefCountEmission;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &fx->name);
    fx->elemDefs = Load_StructInline<FxElemDef, FxElemDefDisk>(disk->elemDefs, 3,
        disk->elemDefCountLooping + disk->elemDefCountOneShot + disk->elemDefCountEmission, Load_FxElemDef);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0CD0
static FxEffectDef *Load_FxEffectDefAsset(FxEffectDef *fx)
{
    return DB_AddXAsset(ASSET_TYPE_FX, fx, fx->name);
}

// jb_mp_s: 0x103DA860
void Load_FxEffectDefHandle(DiskPtr *slot, FxEffectDef **fx)
{
    Load_AssetPtr(slot, fx, Load_FxEffectDef, Load_FxEffectDefAsset);
}

// jb_mp_s: 0x103DBF80
static void Load_FxImpactEntry(FxImpactEntryDisk *disk, FxImpactEntry *entry)
{
    for (int32_t i = 0; i < FX_IMPACT_NONFLESH_COUNT; ++i)
        Load_FxEffectDefHandle(&disk->nonflesh[i], &entry->nonflesh[i]);
    for (int32_t i = 0; i < FX_IMPACT_FLESH_COUNT; ++i)
        Load_FxEffectDefHandle(&disk->flesh[i], &entry->flesh[i]);
}

// jb_mp_s: 0x103DCCB0, 0x103DC220 (Load_FxImpactEntryArray)
static void Load_FxImpactTable(FxImpactTable *table)
{
    const FxImpactTableDisk *disk = Load_Disk<FxImpactTableDisk>();
    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &table->name);
    table->table =
        Load_StructInline<FxImpactEntry, FxImpactEntryDisk>(disk->table, 3, FX_IMPACT_TYPE_COUNT, Load_FxImpactEntry);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0C80
static FxImpactTable *Load_FxImpactTableAsset(FxImpactTable *table)
{
    return DB_AddXAsset(ASSET_TYPE_IMPACT_FX, table, table->name);
}

// jb_mp_s: 0x103DCF00
void Load_FxImpactTablePtr(DiskPtr *slot, FxImpactTable **table)
{
    Load_AssetPtr(slot, table, Load_FxImpactTable, Load_FxImpactTableAsset);
}

static const char *const g_fxElemTypeNames[FX_ELEM_TYPE_COUNT] = {
    "billboard sprite", "oriented sprite", "tail", "trail", "cloud", "model", "omni light", "spot light", "sound",
    "decal", "runner",
};

static const char *Dump_Text(const char *text)
{
    return text ? text : "<null>";
}

// Materials, models and effects have their name first.
static const char *Dump_AssetName(const void *asset)
{
    return asset ? Dump_Text(*(const char *const *)asset) : "<null>";
}

static void Dump_Range(FILE *out, const char *label, const FxFloatRange &range)
{
    if (range.base != 0.0f || range.amplitude != 0.0f)
        fprintf(out, " %s %g+%g", label, range.base, range.amplitude);
}

static void Dump_Range(FILE *out, const char *label, const FxFloatRange (&range)[3])
{
    fprintf(out, " %s (%g+%g %g+%g %g+%g)", label, range[0].base, range[0].amplitude, range[1].base,
        range[1].amplitude, range[2].base, range[2].amplitude);
}

static void Dump_FxVisuals(FILE *out, uint8_t elemType, const FxElemVisuals &visuals)
{
    switch (elemType)
    {
    case FX_ELEM_TYPE_OMNI_LIGHT:
    case FX_ELEM_TYPE_SPOT_LIGHT:
        break;
    case FX_ELEM_TYPE_SOUND:
        fprintf(out, "      sound %s\n", Dump_Text(visuals.soundName));
        break;
    case FX_ELEM_TYPE_RUNNER:
        fprintf(out, "      effect %s\n", Dump_Text(visuals.effectDef.name));
        break;
    default:
        fprintf(out, "      %s %s\n", elemType == FX_ELEM_TYPE_MODEL ? "model" : "material",
            Dump_AssetName(visuals.anonymous));
        break;
    }
}

static void Dump_FxElemDef(FILE *out, int32_t index, const char *spawnType, const FxElemDef &elem)
{
    fprintf(out, "    elem %d (%s): %s, flags 0x%X, sortOrder %u\n", index, spawnType,
        elem.elemType < FX_ELEM_TYPE_COUNT ? g_fxElemTypeNames[elem.elemType] : "<bad elem type>", elem.flags,
        elem.sortOrder);
    fprintf(out, "      spawn %d %d, delay %d+%d ms, life %d+%d ms, cull radius %g", elem.spawn.looping.intervalMsec,
        elem.spawn.looping.count, elem.spawnDelayMsec.base, elem.spawnDelayMsec.amplitude, elem.lifeSpanMsec.base,
        elem.lifeSpanMsec.amplitude, elem.spawnFrustumCullRadius);
    Dump_Range(out, "range", elem.spawnRange);
    Dump_Range(out, "fadeIn", elem.fadeInRange);
    Dump_Range(out, "fadeOut", elem.fadeOutRange);
    fputs("\n     ", out);
    Dump_Range(out, "origin", elem.spawnOrigin);
    Dump_Range(out, "radius", elem.spawnOffsetRadius);
    Dump_Range(out, "height", elem.spawnOffsetHeight);
    fputs("\n     ", out);
    Dump_Range(out, "angles", elem.spawnAngles);
    Dump_Range(out, "angularVelocity", elem.angularVelocity);
    fputs("\n     ", out);
    Dump_Range(out, "rotation", elem.initialRotation);
    Dump_Range(out, "gravity", elem.gravity);
    Dump_Range(out, "reflection", elem.reflectionFactor);
    Dump_Range(out, "emitDist", elem.emitDist);
    Dump_Range(out, "emitDistVariance", elem.emitDistVariance);
    fprintf(out, " coll (%g %g %g) (%g %g %g)\n", elem.collMins[0], elem.collMins[1], elem.collMins[2],
        elem.collMaxs[0], elem.collMaxs[1], elem.collMaxs[2]);
    fprintf(out, "      atlas behavior 0x%X index %u fps %u loops %u bits %u x %u entries %d\n", elem.atlas.behavior,
        elem.atlas.index, elem.atlas.fps, elem.atlas.loopCount, elem.atlas.colIndexBits, elem.atlas.rowIndexBits,
        elem.atlas.entryCount);
    fprintf(out, "      lightingFrac %u useItemClip %u\n", elem.lightingFrac, elem.useItemClip);
    if (elem.velSamples)
    {
        const FxElemVelStateSample &last = elem.velSamples[elem.velIntervalCount];
        fprintf(out, "      %u velocity samples, last local delta (%g %g %g) world delta (%g %g %g)\n",
            elem.velIntervalCount + 1, last.local.totalDelta.base[0], last.local.totalDelta.base[1],
            last.local.totalDelta.base[2], last.world.totalDelta.base[0], last.world.totalDelta.base[1],
            last.world.totalDelta.base[2]);
    }
    if (elem.visSamples)
    {
        const FxElemVisualState &first = elem.visSamples[0].base;
        fprintf(out, "      %u visual samples, first color %u %u %u %u size %g x %g scale %g rotation %g\n",
            elem.visStateIntervalCount + 1, first.color[0], first.color[1], first.color[2], first.color[3],
            first.size[0], first.size[1], first.scale, first.rotationTotal);
    }
    if (elem.elemType == FX_ELEM_TYPE_DECAL)
    {
        for (int32_t i = 0; elem.visuals.markArray && i < elem.visualCount; ++i)
            fprintf(out, "      mark materials %s, %s\n", Dump_AssetName(elem.visuals.markArray[i].materials[0]),
                Dump_AssetName(elem.visuals.markArray[i].materials[1]));
    }
    else if (elem.visualCount > 1)
    {
        for (int32_t i = 0; elem.visuals.array && i < elem.visualCount; ++i)
            Dump_FxVisuals(out, elem.elemType, elem.visuals.array[i]);
    }
    else
    {
        Dump_FxVisuals(out, elem.elemType, elem.visuals.instance);
    }
    if (elem.effectOnImpact.name)
        fprintf(out, "      effectOnImpact %s\n", elem.effectOnImpact.name);
    if (elem.effectOnDeath.name)
        fprintf(out, "      effectOnDeath %s\n", elem.effectOnDeath.name);
    if (elem.effectEmitted.name)
        fprintf(out, "      effectEmitted %s\n", elem.effectEmitted.name);
    if (elem.trailDef)
        fprintf(out, "      trail scroll %d ms repeat %d split %d, %d verts, %d inds\n", elem.trailDef->scrollTimeMsec,
            elem.trailDef->repeatDist, elem.trailDef->splitDist, elem.trailDef->vertCount, elem.trailDef->indCount);
}

static void Dump_FxEffectDef(const void *asset, FILE *out)
{
    const FxEffectDef &fx = *(const FxEffectDef *)asset;
    fprintf(out, "  totalSize %d flags 0x%X msecLoopingLife %d, elems: %d looping, %d one shot, %d emission\n",
        fx.totalSize, fx.flags, fx.msecLoopingLife, fx.elemDefCountLooping, fx.elemDefCountOneShot,
        fx.elemDefCountEmission);
    const int32_t oneShotEnd = fx.elemDefCountLooping + fx.elemDefCountOneShot;
    for (int32_t i = 0; fx.elemDefs && i < oneShotEnd + fx.elemDefCountEmission; ++i)
    {
        const char *spawnType = i < fx.elemDefCountLooping ? "looping" : i < oneShotEnd ? "one shot" : "emission";
        Dump_FxElemDef(out, i, spawnType, fx.elemDefs[i]);
    }
}

static void Dump_FxImpactTable(const void *asset, FILE *out)
{
    const FxImpactTable &table = *(const FxImpactTable *)asset;
    for (int32_t type = 0; table.table && type < FX_IMPACT_TYPE_COUNT; ++type)
    {
        const FxImpactEntry &entry = table.table[type];
        fprintf(out, "  impact type %d\n", type);
        for (int32_t i = 0; i < FX_IMPACT_NONFLESH_COUNT; ++i)
            fprintf(out, "    surface %2d %s\n", i, Dump_AssetName(entry.nonflesh[i]));
        for (int32_t i = 0; i < FX_IMPACT_FLESH_COUNT; ++i)
            fprintf(out, "    flesh %d %s\n", i, Dump_AssetName(entry.flesh[i]));
    }
}

void Dump_RegisterFx()
{
    DB_SetDumpFunction(ASSET_TYPE_FX, Dump_FxEffectDef);
    DB_SetDumpFunction(ASSET_TYPE_IMPACT_FX, Dump_FxImpactTable);
    Dump_RegisterFxScene();
}

} // namespace qos
