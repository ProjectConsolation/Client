#include "load_weapon.h"

#include <iterator>

namespace qos
{

// jb_mp_s: 0x103D3860, 0x102660D0, 0x103D23C0
// The slot points to a slot with the name. Sounds with the same name share that second slot.
// The DLL then looks the list up with DB_FindXAssetHeader; here the name is kept for the engine to do that.
void Load_SndAliasCustom(DiskPtr *slot, const char **name)
{
    if (!*slot)
    {
        *name = nullptr;
        return;
    }
    if (*slot != DISK_PTR_INLINE)
    {
        *name = (const char *)DB_ConvertOffsetToAlias(*slot);
        return;
    }
    DB_AllocStreamPos(3);
    DiskPtr *nameSlot = Load_Disk<DiskPtr>();
    Load_XString(*nameSlot, name);
    DB_SetPointer(nameSlot, *name);
}

// jb_mp_s: 0x103D1F80
static void Load_SndCurve(SndCurve *curve)
{
    const SndCurveDisk *disk = Load_Disk<SndCurveDisk>();
    curve->knotCount = disk->knotCount;
    memcpy(curve->knots, disk->knots, sizeof(curve->knots));

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->filename, &curve->filename);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E1110
static SndCurve *Load_SndCurveAsset(SndCurve *curve)
{
    return DB_AddXAsset(ASSET_TYPE_SOUND_CURVE, curve, curve->filename);
}

// jb_mp_s: 0x103D38A0
void Load_SndCurvePtr(DiskPtr *slot, SndCurve **curve)
{
    Load_AssetPtr(slot, curve, Load_SndCurve, Load_SndCurveAsset);
}

// jb_mp_s: 0x103D2130, 0x102C3230
// The data stays in the zone's memory in the format of the file; the DLL gives this struct to Miles when it plays.
static void Load_MssSound(const MssSoundDisk *disk, MssSound *sound)
{
    sound->format = disk->format;
    sound->dataLen = disk->dataLen;
    sound->rate = disk->rate;
    sound->bits = disk->bits;
    sound->channels = disk->channels;
    sound->channelMask = disk->channelMask;
    sound->samples = disk->samples;
    sound->blockSize = disk->blockSize;
    // Directly behind the struct, without alignment.
    sound->data = Load_DataArray<uint8_t>((int32_t)disk->dataLen);
    sound->initialData = sound->data;
}

// jb_mp_s: 0x103D2020
static void Load_PrimedSound(const PrimedSoundDisk *disk, PrimedSound *sound)
{
    sound->size = disk->size;
    Load_XString(disk->name, &sound->name);
    DB_PushStreamPos(XFILE_BLOCK_3);
    sound->buffer = Load_DataInline<uint8_t>(disk->buffer, 2047, (int32_t)disk->size);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103D47A0, 0x103D3970
static void Load_SoundFileRef(const SoundFileDisk *disk, SoundFile *file)
{
    if (disk->type == SAT_PRIMED)
        file->u.primedSnd = Load_StructPtr<PrimedSound, PrimedSoundDisk>(disk->u, 3, 1, Load_PrimedSound);
    else
        file->u.loadSnd = Load_StructInline<MssSound, MssSoundDisk>(disk->u, 3, 1, Load_MssSound);
}

// jb_mp_s: 0x103D4F00
static void Load_SoundFile(const SoundFileDisk *disk, SoundFile *file)
{
    file->exists = disk->exists;
    memcpy(file->pack, disk->pack, sizeof(file->pack));
    memcpy(file->packOffset, disk->packOffset, sizeof(file->packOffset));
    memcpy(file->packSize, disk->packSize, sizeof(file->packSize));
    file->type = disk->type;

    Load_XString(disk->dir, &file->dir);
    Load_XString(disk->name, &file->name);
    Load_SoundFileRef(disk, file);
}

// jb_mp_s: 0x103D5640
static void Load_snd_alias_t(snd_alias_tDisk *disk, snd_alias_t *alias)
{
    alias->sequence = disk->sequence;
    alias->volMin = disk->volMin;
    alias->volMax = disk->volMax;
    alias->pitchMin = disk->pitchMin;
    alias->pitchMax = disk->pitchMax;
    alias->distMin = disk->distMin;
    alias->distMax = disk->distMax;
    alias->flags = disk->flags;
    alias->slavePercentage = disk->slavePercentage;
    alias->probability = disk->probability;
    alias->lfePercentage = disk->lfePercentage;
    alias->centerPercentage = disk->centerPercentage;
    alias->reverbPercentage = disk->reverbPercentage;
    alias->startDelay = disk->startDelay;

    Load_XString(disk->aliasName, &alias->aliasName);
    Load_XString(disk->subtitle, &alias->subtitle);
    Load_XString(disk->secondaryAliasName, &alias->secondaryAliasName);
    Load_XString(disk->chainAliasName, &alias->chainAliasName);
    alias->soundFile = Load_StructPtr<SoundFile, SoundFileDisk>(disk->soundFile, 3, 1, Load_SoundFile);
    Load_SndCurvePtr(&disk->volumeFalloffCurve, &alias->volumeFalloffCurve);
}

// jb_mp_s: 0x103D61E0, 0x103D5BA0
static void Load_snd_alias_list_t(snd_alias_list_t *sound)
{
    const snd_alias_list_tDisk *disk = Load_Disk<snd_alias_list_tDisk>();
    sound->count = disk->count;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->aliasName, &sound->aliasName);
    sound->head = Load_StructPtr<snd_alias_t, snd_alias_tDisk>(disk->head, 3, disk->count, Load_snd_alias_t);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E1160
static snd_alias_list_t *Load_snd_alias_list_Asset(snd_alias_list_t *sound)
{
    return DB_AddXAsset(ASSET_TYPE_SOUND, sound, sound->aliasName);
}

// jb_mp_s: 0x103D6700
void Load_snd_alias_list_ptr(DiskPtr *slot, snd_alias_list_t **sound)
{
    Load_AssetPtr(slot, sound, Load_snd_alias_list_t, Load_snd_alias_list_Asset);
}

static const char *Text(const char *string)
{
    return string && *string ? string : "-";
}

static void DumpSoundFile(const SoundFile *file, FILE *out)
{
    static const char *const types[] = { "unknown", "loaded", "streamed", "primed" };
    fprintf(out, "      file %s/%s, %s", Text(file->dir), Text(file->name),
        (uint32_t)file->type < std::size(types) ? types[file->type] : "<bad type>");
    if (file->type == SAT_PRIMED)
    {
        if (const PrimedSound *primed = file->u.primedSnd)
            fprintf(out, ", %s, %u bytes", Text(primed->name), primed->size);
    }
    else if (const MssSound *sound = file->u.loadSnd)
    {
        fprintf(out, ", format %d, %u bytes, %u Hz, %d bits, %d channels (mask 0x%X), %u samples, block %u",
            sound->format, sound->dataLen, sound->rate, sound->bits, sound->channels, sound->channelMask, sound->samples,
            sound->blockSize);
    }
    fprintf(out, "\n");
    if (file->type == SAT_STREAMED || file->type == SAT_PRIMED)
    {
        fprintf(out, "      exists %d, pack*size*offset", file->exists);
        for (int32_t i = 0; i < SOUND_LANGUAGE_COUNT; ++i)
            if (file->packSize[i])
                fprintf(out, " [%d] %d*%u*%u", i, file->pack[i], file->packSize[i], file->packOffset[i]);
        fprintf(out, "\n");
    }
}

static void Dump_snd_alias_list_t(const void *asset, FILE *out)
{
    const snd_alias_list_t *sound = (const snd_alias_list_t *)asset;
    for (int32_t i = 0; sound->head && i < sound->count; ++i)
    {
        const snd_alias_t *alias = &sound->head[i];
        fprintf(out, "  [%d] %s: secondary %s, chain %s, subtitle %s\n", i, Text(alias->aliasName),
            Text(alias->secondaryAliasName), Text(alias->chainAliasName), Text(alias->subtitle));
        fprintf(out, "      vol %g to %g, pitch %g to %g, dist %g to %g, flags 0x%X, bus %d\n", alias->volMin,
            alias->volMax, alias->pitchMin, alias->pitchMax, alias->distMin, alias->distMax, alias->flags,
            (alias->flags >> SNDALIASFLAG_BUS_SHIFT) & SNDALIASFLAG_BUS_MASK);
        fprintf(out, "      sequence %d, slave %g, probability %g, lfe %g, center %g, reverb %g, delay %d, curve %s\n",
            alias->sequence, alias->slavePercentage, alias->probability, alias->lfePercentage, alias->centerPercentage,
            alias->reverbPercentage, alias->startDelay,
            alias->volumeFalloffCurve ? Text(alias->volumeFalloffCurve->filename) : "-");
        if (alias->soundFile)
            DumpSoundFile(alias->soundFile, out);
    }
}

static void Dump_SndCurve(const void *asset, FILE *out)
{
    const SndCurve *curve = (const SndCurve *)asset;
    fprintf(out, "  %d knots:", curve->knotCount);
    for (int32_t i = 0; i < curve->knotCount && i < (int32_t)std::size(curve->knots); ++i)
        fprintf(out, " (%g %g)", curve->knots[i][0], curve->knots[i][1]);
    fprintf(out, "\n");
}

void Dump_RegisterSound()
{
    DB_SetDumpFunction(ASSET_TYPE_SOUND, Dump_snd_alias_list_t);
    DB_SetDumpFunction(ASSET_TYPE_SOUND_CURVE, Dump_SndCurve);
}

} // namespace qos
