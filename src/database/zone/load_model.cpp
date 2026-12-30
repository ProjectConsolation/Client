#include "load_model.h"

#include <algorithm>
#include <iterator>

namespace qos
{

// Load_SndAliasCustom, with the test against 0 that the DLL makes in the callers.
static void Load_SoundName(DiskPtr *slot, const char **name)
{
    *name = nullptr;
    if (*slot)
        Load_SndAliasCustom(slot, name);
}

// ---- physpreset ----

// jb_mp_s: 0x103D1B10
static void Load_PhysPreset(PhysPreset *preset)
{
    const PhysPresetDisk *disk = Load_Disk<PhysPresetDisk>();
    preset->type = disk->type;
    preset->mass = disk->mass;
    preset->bounce = disk->bounce;
    preset->friction = disk->friction;
    preset->bulletForceScale = disk->bulletForceScale;
    preset->explosiveForceScale = disk->explosiveForceScale;
    preset->piecesSpreadFraction = disk->piecesSpreadFraction;
    preset->piecesUpwardVelocity = disk->piecesUpwardVelocity;
    preset->tempDefaultToCylinder = disk->tempDefaultToCylinder;
    preset->canFloat = disk->canFloat;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &preset->name);
    Load_XString(disk->sndAliasPrefix, &preset->sndAliasPrefix);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E13F0
static PhysPreset *Load_PhysPresetAsset(PhysPreset *preset)
{
    return DB_AddXAsset(ASSET_TYPE_PHYSPRESET, preset, preset->name);
}

// jb_mp_s: 0x103D34E0
void Load_PhysPresetPtr(DiskPtr *slot, PhysPreset **preset)
{
    Load_AssetPtr(slot, preset, Load_PhysPreset, Load_PhysPresetAsset);
}

// ---- physconstraints ----

// jb_mp_s: 0x103D1A70
static void Load_PhysConstraint(const PhysConstraintDisk *disk, PhysConstraint *constraint)
{
    constraint->type = (ConstraintType)disk->type;
    memcpy(constraint->offset, disk->offset, sizeof(constraint->offset));
    constraint->timeout = disk->timeout;
    constraint->min_health = disk->min_health;
    constraint->max_health = disk->max_health;
    constraint->damp = disk->damp;
    constraint->power = disk->power;
    memcpy(constraint->scale, disk->scale, sizeof(constraint->scale));
    constraint->spin_scale = disk->spin_scale;
    constraint->minAngle = disk->minAngle;
    constraint->maxAngle = disk->maxAngle;

    Load_XString(disk->target_bone1, &constraint->target_bone1);
    Load_XString(disk->target_bone2, &constraint->target_bone2);
}

// jb_mp_s: 0x103D4340, 0x103D34B0 (Load_PhysConstraintArray)
static void Load_PhysConstraints(PhysConstraints *constraints)
{
    const PhysConstraintsDisk *disk = Load_Disk<PhysConstraintsDisk>();
    constraints->count = disk->count;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &constraints->name);
    // All 16 are read, whatever the count is.
    for (int32_t i = 0; i < MAX_PHYS_CONSTRAINTS; ++i)
        Load_PhysConstraint(&disk->data[i], &constraints->data[i]);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E13A0
static PhysConstraints *Load_PhysConstraintsAsset(PhysConstraints *constraints)
{
    return DB_AddXAsset(ASSET_TYPE_PHYSCONSTRAINTS, constraints, constraints->name);
}

// jb_mp_s: 0x103D4C50
void Load_PhysConstraintsPtr(DiskPtr *slot, PhysConstraints **constraints)
{
    Load_AssetPtr(slot, constraints, Load_PhysConstraints, Load_PhysConstraintsAsset);
}

// ---- destructibledef ----

// jb_mp_s: 0x103DBC30
static void Load_DestructibleModel(DestructibleModelDisk *disk, DestructibleModel *model)
{
    model->breakHealth = disk->breakHealth;

    Load_XModelPtr(&disk->model, &model->model);
    Load_FxEffectDefHandle(&disk->breakEffect, &model->breakEffect);
    Load_SoundName(&disk->breakSound, &model->breakSound);
    Load_XString(disk->breakNotify, &model->breakNotify);
    for (int32_t i = 0; i < 3; ++i)
        Load_XModelPtr(&disk->spawnModel[i], &model->spawnModel[i]);
}

// jb_mp_s: 0x103DC110, 0x103DBF50 (Load_DestructibleModelArray)
static void Load_DestructiblePiece(DestructiblePieceDisk *disk, DestructiblePiece *piece)
{
    piece->parentBone = disk->parentBone;
    piece->parentPiece = disk->parentPiece;
    piece->pad_A7 = disk->pad_A7;
    piece->parentDamagePercent = disk->parentDamagePercent;
    piece->bulletDamageScale = disk->bulletDamageScale;
    piece->explosiveDamageScale = disk->explosiveDamageScale;
    piece->health = disk->health;

    for (int32_t i = 0; i < MAX_DESTRUCTIBLE_MODELS; ++i)
        Load_DestructibleModel(&disk->models[i], &piece->models[i]);
    Load_XString(disk->parentBoneName, &piece->parentBoneName);
    Load_ScriptString(&piece->parentBone);
    Load_PhysConstraintsPtr(&disk->physConstraints, &piece->physConstraints);
    Load_FxEffectDefHandle(&disk->unknown_BC, &piece->unknown_BC);
    Load_SoundName(&disk->unknown_C0, &piece->unknown_C0);
}

// jb_mp_s: 0x103DCE40, 0x103DCC50 (Load_DestructiblePieceArray)
static void Load_DestructibleDef(DestructibleDef *def)
{
    const DestructibleDefDisk *disk = Load_Disk<DestructibleDefDisk>();
    def->unknown_04 = disk->unknown_04;
    def->numPieces = disk->numPieces;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &def->name);
    def->pieces = Load_StructInline<DestructiblePiece, DestructiblePieceDisk>(
        disk->pieces, 3, disk->numPieces, Load_DestructiblePiece);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E1350
static DestructibleDef *Load_DestructibleDefAsset(DestructibleDef *def)
{
    return DB_AddXAsset(ASSET_TYPE_DESTRUCTIBLEDEF, def, def->name);
}

// jb_mp_s: 0x103DCFD0
void Load_DestructibleDefPtr(DiskPtr *slot, DestructibleDef **def)
{
    Load_AssetPtr(slot, def, Load_DestructibleDef, Load_DestructibleDefAsset);
}

// ---- xanim ----

static bool XAnim_HasWideIndices(uint16_t numframes)
{
    return numframes >= 256;
}

// The indices of a delta part lie directly behind it, in 8 or 16 bits.
static uint32_t XAnim_DynamicIndicesSize(uint16_t numframes, uint16_t size)
{
    return ((uint32_t)size + 1) * (XAnim_HasWideIndices(numframes) ? 2 : 1);
}

// jb_mp_s: 0x103D5000, 0x103D3A40, 0x103D2280 (indices), 0x103D21F0 (frames), 0x103D0780 (frame0)
static XAnimPartTrans *Load_XAnimPartTrans(uint16_t numframes)
{
    const XAnimPartTransDisk *disk = Load_Disk<XAnimPartTransDisk>();
    const uint32_t indicesSize = disk->size ? XAnim_DynamicIndicesSize(numframes, disk->size) : 0;
    XAnimPartTrans *trans = (XAnimPartTrans *)DB_AllocWide(
        std::max(sizeof(XAnimPartTrans), offsetof(XAnimPartTrans, u.frames.indices) + indicesSize));
    trans->size = disk->size;
    trans->smallTrans = disk->smallTrans;
    trans->pad_03 = disk->pad_03;
    if (!disk->size)
    {
        memcpy(trans->u.frame0, Load_DataArray<float>(3), sizeof(trans->u.frame0));
        return trans;
    }

    const XAnimPartTransFramesDisk *framesDisk = Load_Disk<XAnimPartTransFramesDisk>();
    XAnimPartTransFrames &frames = trans->u.frames;
    memcpy(frames.mins, framesDisk->mins, sizeof(frames.mins));
    memcpy(frames.size, framesDisk->size, sizeof(frames.size));
    memcpy(&frames.indices, Load_DataArray<uint8_t>((int32_t)indicesSize), indicesSize);
    const int32_t frameCount = disk->size + 1;
    if (disk->smallTrans)
        frames.frames._1 = (uint8_t(*)[3])Load_DataInline<uint8_t>(framesDisk->frames, 0, 3 * frameCount);
    else
        frames.frames._2 = (uint16_t(*)[3])Load_DataInline<uint16_t>(framesDisk->frames, 3, 3 * frameCount);
    return trans;
}

// jb_mp_s: 0x103D5060, 0x103D3AB0, 0x103D22F0 (indices), 0x103D0600 (frame0)
static XAnimDeltaPartQuat *Load_XAnimDeltaPartQuat(uint16_t numframes)
{
    const XAnimDeltaPartQuatDisk *disk = Load_Disk<XAnimDeltaPartQuatDisk>();
    const uint32_t indicesSize = disk->size ? XAnim_DynamicIndicesSize(numframes, disk->size) : 0;
    XAnimDeltaPartQuat *quat = (XAnimDeltaPartQuat *)DB_AllocWide(
        std::max(sizeof(XAnimDeltaPartQuat), offsetof(XAnimDeltaPartQuat, u.frames.indices) + indicesSize));
    quat->size = disk->size;
    quat->pad_02 = disk->pad_02;
    if (!disk->size)
    {
        memcpy(quat->u.frame0, Load_DataArray<int16_t>(2), sizeof(quat->u.frame0));
        return quat;
    }

    const DiskPtr *framesDisk = Load_Disk<DiskPtr>();
    XAnimDeltaPartQuatDataFrames &frames = quat->u.frames;
    memcpy(&frames.indices, Load_DataArray<uint8_t>((int32_t)indicesSize), indicesSize);
    frames.frames = (int16_t(*)[2])Load_DataInline<int16_t>(*framesDisk, 3, 2 * (disk->size + 1));
    return quat;
}

// jb_mp_s: 0x103D57E0
static XAnimDeltaPart *Load_XAnimDeltaPart(DiskPtr disk, uint16_t numframes)
{
    return Load_StructInline<XAnimDeltaPart, XAnimDeltaPartDisk>(
        disk, 3, 1, [numframes](const XAnimDeltaPartDisk *partDisk, XAnimDeltaPart *part) {
            if (partDisk->trans)
            {
                DB_AllocStreamPos(3);
                part->trans = Load_XAnimPartTrans(numframes);
            }
            if (partDisk->quat)
            {
                DB_AllocStreamPos(3);
                part->quat = Load_XAnimDeltaPartQuat(numframes);
            }
        });
}

// jb_mp_s: 0x103D5C00, 0x103D24F0 (names), 0x103D39C0 (notify), 0x103D2360 (indices)
static void Load_XAnimParts(XAnimParts *parts)
{
    const XAnimPartsDisk *disk = Load_Disk<XAnimPartsDisk>();
    parts->dataByteCount = disk->dataByteCount;
    parts->dataShortCount = disk->dataShortCount;
    parts->dataIntCount = disk->dataIntCount;
    parts->randomDataByteCount = disk->randomDataByteCount;
    parts->randomDataIntCount = disk->randomDataIntCount;
    parts->numframes = disk->numframes;
    parts->bLoop = disk->bLoop != 0;
    parts->bDelta = disk->bDelta != 0;
    memcpy(parts->boneCount, disk->boneCount, sizeof(parts->boneCount));
    parts->notifyCount = disk->notifyCount;
    parts->assetType = disk->assetType;
    parts->isDefault = disk->isDefault != 0;
    parts->pad_23 = disk->pad_23;
    parts->randomDataShortCount = disk->randomDataShortCount;
    parts->indexCount = disk->indexCount;
    parts->framerate = disk->framerate;
    parts->frequency = disk->frequency;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &parts->name);
    Load_XString(disk->unknown_04, &parts->unknown_04);
    if (disk->names)
    {
        const int32_t boneCount = disk->boneCount[PART_TYPE_ALL];
        parts->names = Load_DataInline<uint16_t>(disk->names, 1, boneCount);
        Load_ScriptStringArray(parts->names, boneCount);
    }
    if (disk->notify)
    {
        parts->notify = Load_DataInline<XAnimNotifyInfo>(disk->notify, 3, disk->notifyCount);
        for (int32_t i = 0; i < disk->notifyCount; ++i)
            Load_ScriptString(&parts->notify[i].name);
    }
    parts->deltaPart = Load_XAnimDeltaPart(disk->deltaPart, disk->numframes);
    parts->dataByte = Load_DataInline<uint8_t>(disk->dataByte, 0, disk->dataByteCount);
    parts->dataShort = Load_DataInline<int16_t>(disk->dataShort, 1, disk->dataShortCount);
    parts->dataInt = Load_DataInline<int32_t>(disk->dataInt, 3, disk->dataIntCount);
    parts->randomDataShort =
        Load_DataInline<int16_t>(disk->randomDataShort, 1, (int32_t)disk->randomDataShortCount);
    parts->randomDataByte = Load_DataInline<uint8_t>(disk->randomDataByte, 0, disk->randomDataByteCount);
    parts->randomDataInt = Load_DataInline<int32_t>(disk->randomDataInt, 3, disk->randomDataIntCount);
    if (XAnim_HasWideIndices(disk->numframes))
        parts->indices._2 = Load_DataInline<uint16_t>(disk->indices, 1, (int32_t)disk->indexCount);
    else
        parts->indices._1 = Load_DataInline<uint8_t>(disk->indices, 0, (int32_t)disk->indexCount);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E1300
static XAnimParts *Load_XAnimPartsAsset(XAnimParts *parts)
{
    return DB_AddXAsset(ASSET_TYPE_XANIMPARTS, parts, parts->name);
}

// jb_mp_s: 0x103D62D0
void Load_XAnimPartsPtr(DiskPtr *slot, XAnimParts **parts)
{
    Load_AssetPtr(slot, parts, Load_XAnimParts, Load_XAnimPartsAsset);
}

// ---- brushes and physics geometry ----

// jb_mp_s: 0x103D33C0 (one side)
static void Load_cbrushside_t(const cbrushside_tDisk *disk, cbrushside_t *side)
{
    side->materialNum = disk->materialNum;
    side->firstAdjacentSideOffset = disk->firstAdjacentSideOffset;
    side->edgeCount = disk->edgeCount;
    side->pad_0B = disk->pad_0B;
    side->plane = Load_Data<cplane_s>(disk->plane, 3, 1);
}

// jb_mp_s: 0x103D41E0
static void Load_BrushWrapper(const BrushWrapperDisk *disk, BrushWrapper *brush)
{
    memcpy(brush->mins, disk->mins, sizeof(brush->mins));
    brush->contents = disk->contents;
    memcpy(brush->maxs, disk->maxs, sizeof(brush->maxs));
    brush->numsides = disk->numsides;
    memcpy(brush->axialMaterialNum, disk->axialMaterialNum, sizeof(brush->axialMaterialNum));
    memcpy(brush->firstAdjacentSideOffsets, disk->firstAdjacentSideOffsets, sizeof(brush->firstAdjacentSideOffsets));
    memcpy(brush->edgeCount, disk->edgeCount, sizeof(brush->edgeCount));
    memcpy(brush->pad_46, disk->pad_46, sizeof(brush->pad_46));
    brush->numverts = disk->numverts;
    brush->totalEdgeCount = disk->totalEdgeCount;
    memcpy(brush->unknown_58, disk->unknown_58, sizeof(brush->unknown_58));

    const int32_t numsides = (int32_t)disk->numsides;
    brush->sides = Load_StructInline<cbrushside_t, cbrushside_tDisk>(disk->sides, 3, numsides, Load_cbrushside_t);
    brush->baseAdjacentSide = Load_DataInline<uint8_t>(disk->baseAdjacentSide, 0, disk->totalEdgeCount);
    brush->verts = (float(*)[3])Load_Data<float>(disk->verts, 3, 3 * disk->numverts);
    brush->planes = Load_Data<cplane_s>(disk->planes, 3, numsides);
}

// jb_mp_s: 0x103D5310 (one geom)
static void Load_PhysGeomInfo(const PhysGeomInfoDisk *disk, PhysGeomInfo *geom)
{
    geom->type = disk->type;
    memcpy(geom->orientation, disk->orientation, sizeof(geom->orientation));
    memcpy(geom->offset, disk->offset, sizeof(geom->offset));
    memcpy(geom->halfLengths, disk->halfLengths, sizeof(geom->halfLengths));
    geom->brush = Load_StructPtr<BrushWrapper, BrushWrapperDisk>(disk->brush, 3, 1, Load_BrushWrapper);
}

// jb_mp_s: 0x103D59B0
static void Load_PhysGeomList(const PhysGeomListDisk *disk, PhysGeomList *geomList)
{
    geomList->count = disk->count;
    memcpy(geomList->centerOfMass, disk->centerOfMass, sizeof(geomList->centerOfMass));
    geomList->geoms = Load_StructInline<PhysGeomInfo, PhysGeomInfoDisk>(
        disk->geoms, 3, (int32_t)disk->count, Load_PhysGeomInfo);
}

// ---- xmodel ----

// jb_mp_s: 0x103D1E50
static void Load_XSurfaceVertexInfo(const XSurfaceVertexInfoDisk *disk, XSurfaceVertexInfo *vertInfo)
{
    memcpy(vertInfo->vertCount, disk->vertCount, sizeof(vertInfo->vertCount));
    const int16_t *count = disk->vertCount;
    vertInfo->vertsBlend =
        Load_Data<uint16_t>(disk->vertsBlend, 1, count[0] + 3 * count[1] + 5 * count[2] + 7 * count[3]);
    vertInfo->tensionData =
        Load_Data<float>(disk->tensionData, 3, 12 * (count[0] + count[1] + count[2] + count[3]));
}

// jb_mp_s: 0x103D36D0
static void Load_XSurface(const XSurfaceDisk *disk, XSurface *surf)
{
    surf->tileMode = disk->tileMode;
    surf->deformed = disk->deformed != 0;
    surf->vertCount = disk->vertCount;
    surf->triCount = disk->triCount;
    surf->unknown_06 = disk->unknown_06;
    surf->vertListCount = disk->vertListCount;
    memcpy(surf->partBits, disk->partBits, sizeof(surf->partBits));

    Load_XSurfaceVertexInfo(&disk->vertInfo, &surf->vertInfo);
    surf->verts0 = Load_Data<GfxPackedVertex>(disk->verts0, 15, disk->vertCount);
    surf->verts1 = Load_Data<GfxPackedVertex1>(disk->verts1, 15, disk->vertCount);
    surf->vertList = Load_Data<XRigidVertList>(disk->vertList, 3, disk->vertListCount);
    surf->triIndices = Load_Data<uint16_t>(disk->triIndices, 1, 3 * disk->triCount);
    // vb0, vb1 and indexBuffer stay null: the renderer makes them.
}

// jb_mp_s: 0x103D3360 (one surface), 0x103D19B0
static void Load_XModelCollSurf(const XModelCollSurf_sDisk *disk, XModelCollSurf_s *collSurf)
{
    collSurf->numCollTris = disk->numCollTris;
    memcpy(collSurf->mins, disk->mins, sizeof(collSurf->mins));
    memcpy(collSurf->maxs, disk->maxs, sizeof(collSurf->maxs));
    collSurf->boneIdx = disk->boneIdx;
    collSurf->contents = disk->contents;
    collSurf->surfFlags = disk->surfFlags;
    collSurf->collTris = Load_DataInline<XModelCollTri_s>(disk->collTris, 3, disk->numCollTris);
}

// jb_mp_s: 0x103D7580
static Material **Load_MaterialHandleArray(DiskPtr disk, int32_t count)
{
    if (!disk)
        return nullptr;
    DB_AllocStreamPos(3);
    DiskPtr *slots = Load_Disk<DiskPtr>(count);
    Material **materials = (Material **)DB_AllocWide(sizeof(Material *) * (size_t)count);
    for (int32_t i = 0; i < count; ++i)
        Load_MaterialHandle(&slots[i], &materials[i]);
    return materials;
}

// jb_mp_s: 0x103D78B0
static void Load_XModel(XModel *model)
{
    XModelDisk *disk = Load_Disk<XModelDisk>();
    model->numBones = disk->numBones;
    model->numRootBones = disk->numRootBones;
    model->numsurfs = disk->numsurfs;
    model->lodRampType = disk->lodRampType;
    memcpy(model->lodInfo, disk->lodInfo, sizeof(model->lodInfo));
    model->numCollSurfs = disk->numCollSurfs;
    model->contents = disk->contents;
    model->radius = disk->radius;
    memcpy(model->mins, disk->mins, sizeof(model->mins));
    memcpy(model->maxs, disk->maxs, sizeof(model->maxs));
    model->numLods = disk->numLods;
    model->collLod = disk->collLod;
    model->unknown_D8 = disk->unknown_D8;
    model->memUsage = disk->memUsage;
    model->flags = disk->flags;
    memcpy(model->unknown_E1, disk->unknown_E1, sizeof(model->unknown_E1));

    const int32_t boneCount = disk->numBones;
    const int32_t childBoneCount = disk->numBones - disk->numRootBones;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &model->name);
    model->boneNames = Load_Data<uint16_t>(disk->boneNames, 1, boneCount);
    // Names that are shared with an earlier model have already been converted.
    if (disk->boneNames == DISK_PTR_INLINE)
        Load_ScriptStringArray(model->boneNames, boneCount);
    model->parentList = Load_Data<uint8_t>(disk->parentList, 0, childBoneCount);
    model->quats = (int16_t(*)[4])Load_Data<int16_t>(disk->quats, 1, 4 * childBoneCount);
    model->trans = (float(*)[3])Load_Data<float>(disk->trans, 3, 4 * childBoneCount);
    model->partClassification = Load_Data<uint8_t>(disk->partClassification, 0, boneCount);
    model->baseMat = Load_Data<DObjAnimMat>(disk->baseMat, 15, boneCount);
    model->surfs = Load_StructInline<XSurface, XSurfaceDisk>(disk->surfs, 3, disk->numsurfs, Load_XSurface);
    model->materialHandles = Load_MaterialHandleArray(disk->materialHandles, disk->numsurfs);
    model->collSurfs = Load_StructInline<XModelCollSurf_s, XModelCollSurf_sDisk>(
        disk->collSurfs, 3, disk->numCollSurfs, Load_XModelCollSurf);
    model->boneInfo = Load_DataInline<XBoneInfo>(disk->boneInfo, 3, boneCount);
    Load_PhysPresetPtr(&disk->physPreset, &model->physPreset);
    model->physGeoms = Load_StructPtr<PhysGeomList, PhysGeomListDisk>(disk->physGeoms, 3, 1, Load_PhysGeomList);
    Load_PhysConstraintsPtr(&disk->physConstraints, &model->physConstraints);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E12B0
static XModel *Load_XModelAsset(XModel *model)
{
    return DB_AddXAsset(ASSET_TYPE_XMODEL, model, model->name);
}

// jb_mp_s: 0x103D7F30
void Load_XModelPtr(DiskPtr *slot, XModel **model)
{
    Load_AssetPtr(slot, model, Load_XModel, Load_XModelAsset);
}

// ---- xmodelpieces ----

// jb_mp_s: 0x103D88F0 (one piece)
static void Load_XModelPiece(XModelPieceDisk *disk, XModelPiece *piece)
{
    memcpy(piece->offset, disk->offset, sizeof(piece->offset));
    Load_XModelPtr(&disk->model, &piece->model);
}

// jb_mp_s: 0x103D9E20
static void Load_XModelPieces(const XModelPiecesDisk *disk, XModelPieces *pieces)
{
    pieces->numpieces = disk->numpieces;
    Load_XString(disk->name, &pieces->name);
    pieces->pieces =
        Load_StructInline<XModelPiece, XModelPieceDisk>(disk->pieces, 3, disk->numpieces, Load_XModelPiece);
}

// jb_mp_s: 0x103DA5B0
// Not a registered asset: it is read in the current block, for the dynamic entities of the clip map only.
void Load_XModelPiecesPtr(DiskPtr *slot, XModelPieces **pieces)
{
    *pieces = Load_StructPtr<XModelPieces, XModelPiecesDisk>(*slot, 3, 1, Load_XModelPieces);
}

// ---- dumps ----

static const char *Dump_Name(const char *string)
{
    return string ? string : "-";
}

// Materials and effects start with their name.
static const char *Dump_AssetName(const void *asset)
{
    return asset ? Dump_Name(*(const char *const *)asset) : "-";
}

static void Dump_Vec3(FILE *out, const char *label, const float *vec)
{
    fprintf(out, "%s (%g %g %g)", label, vec[0], vec[1], vec[2]);
}

static void Dump_PhysPreset(const void *asset, FILE *out)
{
    const PhysPreset *preset = (const PhysPreset *)asset;
    fprintf(out, "  type %d mass %g bounce %g friction %g bulletForceScale %g explosiveForceScale %g\n", preset->type,
        preset->mass, preset->bounce, preset->friction, preset->bulletForceScale, preset->explosiveForceScale);
    fprintf(out, "  sndAliasPrefix %s piecesSpreadFraction %g piecesUpwardVelocity %g cylinder %d canFloat %d\n",
        Dump_Name(preset->sndAliasPrefix), preset->piecesSpreadFraction, preset->piecesUpwardVelocity,
        preset->tempDefaultToCylinder, preset->canFloat);
}

static void Dump_PhysConstraints(const void *asset, FILE *out)
{
    static const char *const typeNames[] = {
        "none", "point", "distance", "hinge", "joint", "actuator", "fake_shake", "launch",
    };
    const PhysConstraints *constraints = (const PhysConstraints *)asset;
    fprintf(out, "  count %d\n", constraints->count);
    for (int32_t i = 0; i < constraints->count && i < MAX_PHYS_CONSTRAINTS; ++i)
    {
        const PhysConstraint &constraint = constraints->data[i];
        const uint32_t type = (uint32_t)constraint.type;
        fprintf(out, "  [%d] %s bones %s, %s", i, type < std::size(typeNames) ? typeNames[type] : "<bad type>",
            Dump_Name(constraint.target_bone1), Dump_Name(constraint.target_bone2));
        Dump_Vec3(out, " offset", constraint.offset);
        fprintf(out, " timeout %d health %d to %d damp %g power %g", constraint.timeout, constraint.min_health,
            constraint.max_health, constraint.damp, constraint.power);
        Dump_Vec3(out, " scale", constraint.scale);
        fprintf(out, " spin %g angle %d to %d\n", constraint.spin_scale, constraint.minAngle, constraint.maxAngle);
    }
}

static void Dump_DestructibleDef(const void *asset, FILE *out)
{
    const DestructibleDef *def = (const DestructibleDef *)asset;
    fprintf(out, "  numPieces %d unknown_04 %d\n", def->numPieces, def->unknown_04);
    for (int32_t i = 0; def->pieces && i < def->numPieces; ++i)
    {
        const DestructiblePiece &piece = def->pieces[i];
        fprintf(out, "  piece %d: health %d bone %s (%s) parent %u damage parent %g bullet %g explosive %g\n", i,
            piece.health, Dump_Name(piece.parentBoneName), Zone_ScriptString(piece.parentBone), piece.parentPiece,
            piece.parentDamagePercent, piece.bulletDamageScale, piece.explosiveDamageScale);
        fprintf(out, "    constraints %s effect_BC %s sound_C0 %s\n", Dump_AssetName(piece.physConstraints),
            Dump_AssetName(piece.unknown_BC), Dump_Name(piece.unknown_C0));
        for (const DestructibleModel &model : piece.models)
        {
            if (!model.model)
                break;
            fprintf(out, "    %s breakHealth %g effect %s sound %s notify %s spawn %s %s %s\n", model.model->name,
                model.breakHealth, Dump_AssetName(model.breakEffect), Dump_Name(model.breakSound),
                Dump_Name(model.breakNotify), Dump_AssetName(model.spawnModel[0]), Dump_AssetName(model.spawnModel[1]),
                Dump_AssetName(model.spawnModel[2]));
        }
    }
}

static void Dump_XAnimParts(const void *asset, FILE *out)
{
    const XAnimParts *parts = (const XAnimParts *)asset;
    fprintf(out, "  numframes %u framerate %g frequency %g loop %d delta %d assetType %u default %d unknown_04 %s\n",
        parts->numframes, parts->framerate, parts->frequency, parts->bLoop, parts->bDelta, parts->assetType,
        parts->isDefault, Dump_Name(parts->unknown_04));
    fprintf(out, "  data byte %u short %u int %u, random byte %u short %u int %u, indices %u\n", parts->dataByteCount,
        parts->dataShortCount, parts->dataIntCount, parts->randomDataByteCount, parts->randomDataShortCount,
        parts->randomDataIntCount, parts->indexCount);
    fprintf(out, "  boneCount");
    for (const uint8_t count : parts->boneCount)
        fprintf(out, " %u", count);
    fprintf(out, "\n  bones");
    for (int32_t i = 0; parts->names && i < parts->boneCount[PART_TYPE_ALL]; ++i)
        fprintf(out, " %s", Zone_ScriptString(parts->names[i]));
    fprintf(out, "\n");
    for (int32_t i = 0; parts->notify && i < parts->notifyCount; ++i)
        fprintf(out, "  notify %g %s\n", parts->notify[i].time, Zone_ScriptString(parts->notify[i].name));
    if (!parts->deltaPart)
        return;
    if (const XAnimPartTrans *trans = parts->deltaPart->trans)
    {
        fprintf(out, "  delta trans size %u small %u", trans->size, trans->smallTrans);
        if (trans->size)
        {
            Dump_Vec3(out, " mins", trans->u.frames.mins);
            Dump_Vec3(out, " size", trans->u.frames.size);
        }
        else
        {
            Dump_Vec3(out, " frame0", trans->u.frame0);
        }
        fprintf(out, "\n");
    }
    if (const XAnimDeltaPartQuat *quat = parts->deltaPart->quat)
    {
        const int16_t *frame0 = quat->u.frame0;
        if (quat->size && quat->u.frames.frames)
            frame0 = quat->u.frames.frames[0];
        fprintf(out, "  delta quat size %u frame0 (%d %d)\n", quat->size, frame0[0], frame0[1]);
    }
}

static void Dump_PhysGeomList(const PhysGeomList *geomList, FILE *out)
{
    fprintf(out, "  physGeoms %u", geomList->count);
    Dump_Vec3(out, " centerOfMass", geomList->centerOfMass);
    fprintf(out, "\n");
    for (uint32_t i = 0; geomList->geoms && i < geomList->count; ++i)
    {
        const PhysGeomInfo &geom = geomList->geoms[i];
        if (const BrushWrapper *brush = geom.brush)
        {
            fprintf(out, "    brush contents 0x%X", brush->contents);
            Dump_Vec3(out, " mins", brush->mins);
            Dump_Vec3(out, " maxs", brush->maxs);
            fprintf(out, " sides %u edges %d verts %d", brush->numsides, brush->totalEdgeCount, brush->numverts);
            if (brush->verts && brush->numverts > 0)
                Dump_Vec3(out, " first", brush->verts[0]);
            fprintf(out, "\n");
            for (uint32_t side = 0; brush->planes && side < brush->numsides; ++side)
            {
                Dump_Vec3(out, "      plane", brush->planes[side].normal);
                fprintf(out, " %g material %u\n", brush->planes[side].dist,
                    brush->sides ? brush->sides[side].materialNum : 0);
            }
        }
        else
        {
            fprintf(out, "    type %d", geom.type);
            Dump_Vec3(out, " offset", geom.offset);
            Dump_Vec3(out, " halfLengths", geom.halfLengths);
            fprintf(out, "\n");
        }
    }
}

static void Dump_XSurface(const XSurface &surf, const Material *material, FILE *out)
{
    fprintf(out, "    %s verts %u tris %u tileMode %u deformed %d weights %d %d %d %d", Dump_AssetName(material),
        surf.vertCount, surf.triCount, surf.tileMode, surf.deformed, surf.vertInfo.vertCount[0],
        surf.vertInfo.vertCount[1], surf.vertInfo.vertCount[2], surf.vertInfo.vertCount[3]);
    fprintf(out, " partBits %08X %08X %08X %08X %08X %08X\n", surf.partBits[0], surf.partBits[1], surf.partBits[2],
        surf.partBits[3], surf.partBits[4], surf.partBits[5]);
    if (surf.verts0 && surf.vertCount)
    {
        const GfxPackedVertex &vert = surf.verts0[0];
        Dump_Vec3(out, "      first vertex", vert.xyz);
        fprintf(out, " binormalSign %g color %02X%02X%02X%02X uv (%g %g)", vert.binormalSign, vert.color[0],
            vert.color[1], vert.color[2], vert.color[3], vert.texCoord[0], vert.texCoord[1]);
        if (surf.verts1)
        {
            const float *texCoord1 = surf.verts1[0].texCoord1;
            fprintf(out, " uv1 (%g %g %g %g)", texCoord1[0], texCoord1[1], texCoord1[2], texCoord1[3]);
        }
        fprintf(out, "\n");
    }
    for (int32_t i = 0; surf.vertList && i < surf.vertListCount; ++i)
    {
        const XRigidVertList &list = surf.vertList[i];
        fprintf(out, "      bone %u verts %u triOffset %u tris %u\n", list.boneOffset / 64, list.vertCount,
            list.triOffset, list.triCount);
    }
}

static void Dump_XModel(const void *asset, FILE *out)
{
    const XModel *model = (const XModel *)asset;
    fprintf(out, "  radius %g", model->radius);
    Dump_Vec3(out, " mins", model->mins);
    Dump_Vec3(out, " maxs", model->maxs);
    fprintf(out, " contents 0x%X flags %u memUsage %d lodRampType %u collLod %d\n", model->contents, model->flags,
        model->memUsage, model->lodRampType, model->collLod);
    for (int32_t i = 0; i < model->numLods && i < MAX_LODS; ++i)
        fprintf(out, "  lod %d dist %g surfs %u from %u partBits %08X\n", i, model->lodInfo[i].dist,
            model->lodInfo[i].numsurfs, model->lodInfo[i].surfIndex, model->lodInfo[i].partBits[0]);
    fprintf(out, "  bones %u roots %u\n", model->numBones, model->numRootBones);
    for (int32_t i = 0; model->boneNames && i < model->numBones; ++i)
    {
        fprintf(out, "    %s", Zone_ScriptString(model->boneNames[i]));
        const int32_t child = i - model->numRootBones;
        if (child >= 0 && model->parentList)
            fprintf(out, " parent %d", i - model->parentList[child]);
        if (child >= 0 && model->trans)
            Dump_Vec3(out, " trans", model->trans[child]);
        if (model->baseMat)
            Dump_Vec3(out, " base", model->baseMat[i].trans);
        if (model->boneInfo)
        {
            Dump_Vec3(out, " mins", model->boneInfo[i].bounds[0]);
            Dump_Vec3(out, " maxs", model->boneInfo[i].bounds[1]);
        }
        if (model->partClassification)
            fprintf(out, " part %u", model->partClassification[i]);
        fprintf(out, "\n");
    }
    fprintf(out, "  surfaces %u\n", model->numsurfs);
    for (int32_t i = 0; model->surfs && i < model->numsurfs; ++i)
        Dump_XSurface(model->surfs[i], model->materialHandles ? model->materialHandles[i] : nullptr, out);
    for (int32_t i = 0; model->collSurfs && i < model->numCollSurfs; ++i)
    {
        const XModelCollSurf_s &collSurf = model->collSurfs[i];
        fprintf(out, "  collSurf bone %d tris %d", collSurf.boneIdx, collSurf.numCollTris);
        Dump_Vec3(out, " mins", collSurf.mins);
        Dump_Vec3(out, " maxs", collSurf.maxs);
        fprintf(out, " contents 0x%X surfFlags 0x%X\n", collSurf.contents, collSurf.surfFlags);
    }
    fprintf(out, "  physPreset %s physConstraints %s\n", Dump_AssetName(model->physPreset),
        Dump_AssetName(model->physConstraints));
    if (model->physGeoms)
        Dump_PhysGeomList(model->physGeoms, out);
}

void Dump_RegisterModel()
{
    // XModelPieces are never registered as an asset.
    DB_SetDumpFunction(ASSET_TYPE_PHYSPRESET, Dump_PhysPreset);
    DB_SetDumpFunction(ASSET_TYPE_PHYSCONSTRAINTS, Dump_PhysConstraints);
    DB_SetDumpFunction(ASSET_TYPE_DESTRUCTIBLEDEF, Dump_DestructibleDef);
    DB_SetDumpFunction(ASSET_TYPE_XANIMPARTS, Dump_XAnimParts);
    DB_SetDumpFunction(ASSET_TYPE_XMODEL, Dump_XModel);
}

} // namespace qos
