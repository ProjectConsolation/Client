#include "load_world.h"

#include <algorithm>
#include <iterator>

namespace qos
{

using float3 = float[3];

// ---- map_ents ----

// jb_mp_s: 0x103D15D0
static void Load_MapEnts(MapEnts *mapEnts)
{
    const MapEntsDisk *disk = Load_Disk<MapEntsDisk>();
    mapEnts->numEntityChars = disk->numEntityChars;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &mapEnts->name);
    mapEnts->entityString = Load_DataInline<char>(disk->entityString, 0, disk->numEntityChars);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0F80
static MapEnts *Load_MapEntsAsset(MapEnts *mapEnts)
{
    return DB_AddXAsset(ASSET_TYPE_MAP_ENTS, mapEnts, mapEnts->name);
}

// jb_mp_s: 0x103D30E0
void Load_MapEntsPtr(DiskPtr *slot, MapEnts **mapEnts)
{
    Load_AssetPtr(slot, mapEnts, Load_MapEnts, Load_MapEntsAsset);
}

// ---- com_map ----

// jb_mp_s: 0x103D2C90 (one light)
static void Load_ComPrimaryLight(const ComPrimaryLightDisk *disk, ComPrimaryLight *light)
{
    light->type = disk->type;
    light->canUseShadowMap = disk->canUseShadowMap;
    memcpy(light->unknown_02, disk->unknown_02, sizeof(light->unknown_02));
    memcpy(light->color, disk->color, sizeof(light->color));
    memcpy(light->dir, disk->dir, sizeof(light->dir));
    memcpy(light->origin, disk->origin, sizeof(light->origin));
    light->radius = disk->radius;
    light->cosHalfFovOuter = disk->cosHalfFovOuter;
    light->cosHalfFovInner = disk->cosHalfFovInner;
    light->exponent = disk->exponent;
    light->pad_36 = disk->pad_36;
    light->rotationLimit = disk->rotationLimit;
    light->translationLimit = disk->translationLimit;

    Load_XString(disk->defName, &light->defName);
}

// jb_mp_s: 0x103D2BC0 (one cell)
static void Load_ComWorldCell(const ComWorldCellDisk *disk, ComWorldCell *cell)
{
    memcpy(cell->unknown_00, disk->unknown_00, sizeof(cell->unknown_00));

    cell->data = Load_DataInline<uint8_t>(disk->data, 3, COM_WORLD_CELL_SIZE);
}

// jb_mp_s: 0x103D3F30
static void Load_ComWorld(ComWorld *world)
{
    const ComWorldDisk *disk = Load_Disk<ComWorldDisk>();
    world->isInUse = disk->isInUse;
    world->primaryLightCount = disk->primaryLightCount;
    world->lightCount = disk->lightCount;
    memcpy(world->unknown_14, disk->unknown_14, sizeof(world->unknown_14));
    memcpy(world->unknown_1C, disk->unknown_1C, sizeof(world->unknown_1C));
    world->cellCount = disk->cellCount;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &world->name);
    world->lights = Load_StructInline<ComPrimaryLight, ComPrimaryLightDisk>(disk->lights, 3,
        (int32_t)disk->lightCount, Load_ComPrimaryLight);
    world->cells = Load_StructInline<ComWorldCell, ComWorldCellDisk>(disk->cells, 3, (int32_t)disk->cellCount,
        Load_ComWorldCell);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E1070
static ComWorld *Load_ComWorldAsset(ComWorld *world)
{
    return DB_AddXAsset(ASSET_TYPE_COMWORLD, world, world->name);
}

// jb_mp_s: 0x103D4AB0
void Load_ComWorldPtr(DiskPtr *slot, ComWorld **world)
{
    Load_AssetPtr(slot, world, Load_ComWorld, Load_ComWorldAsset);
}

// ---- game_map_mp ----

// jb_mp_s: 0x103D17F0
static void Load_GameWorldMp(GameWorldMp *world)
{
    const GameWorldMpDisk *disk = Load_Disk<GameWorldMpDisk>();

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &world->name);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0FD0
static GameWorldMp *Load_GameWorldMpAsset(GameWorldMp *world)
{
    return DB_AddXAsset(ASSET_TYPE_GAMEWORLD_MP, world, world->name);
}

// jb_mp_s: 0x103D31B0
void Load_GameWorldMpPtr(DiskPtr *slot, GameWorldMp **world)
{
    Load_AssetPtr(slot, world, Load_GameWorldMp, Load_GameWorldMpAsset);
}

// ---- game_map_sp ----

// jb_mp_s: 0x103D1920
static void Load_pathnode_constant_t(const pathnode_constant_tDisk *disk, pathnode_constant_t *constant)
{
    constant->type = disk->type;
    constant->spawnflags = disk->spawnflags;
    constant->targetname = disk->targetname;
    constant->script_linkName = disk->script_linkName;
    constant->script_noteworthy = disk->script_noteworthy;
    constant->target = disk->target;
    constant->animscript = disk->animscript;
    constant->animscriptfunc = disk->animscriptfunc;
    memcpy(constant->vOrigin, disk->vOrigin, sizeof(constant->vOrigin));
    constant->fAngle = disk->fAngle;
    memcpy(constant->forward, disk->forward, sizeof(constant->forward));
    constant->fRadius = disk->fRadius;
    constant->minUseDistSq = disk->minUseDistSq;
    memcpy(constant->wOverlapNode, disk->wOverlapNode, sizeof(constant->wOverlapNode));
    constant->wChainId = disk->wChainId;
    constant->wChainDepth = disk->wChainDepth;
    constant->wChainParent = disk->wChainParent;
    constant->totalLinkCount = disk->totalLinkCount;

    Load_ScriptString(&constant->targetname);
    Load_ScriptString(&constant->script_linkName);
    Load_ScriptString(&constant->script_noteworthy);
    Load_ScriptString(&constant->target);
    Load_ScriptString(&constant->animscript);
    constant->Links = Load_DataInline<pathlink_s>(disk->Links, 3, disk->totalLinkCount);
}

// jb_mp_s: 0x103D4110 (one node)
static void Load_pathnode_t(const pathnode_tDisk *disk, pathnode_t *node)
{
    // The pointers of the live state name nothing in the zone and are left at 0.
    const pathnode_dynamic_tDisk &dynamic = disk->dynamic;
    node->dynamic.iFreeTime = dynamic.iFreeTime;
    memcpy(node->dynamic.iValidTime, dynamic.iValidTime, sizeof(node->dynamic.iValidTime));
    node->dynamic.inPlayerLOSTime = dynamic.inPlayerLOSTime;
    node->dynamic.wLinkCount = dynamic.wLinkCount;
    node->dynamic.wOverlapCount = dynamic.wOverlapCount;
    node->dynamic.turretEntNumber = dynamic.turretEntNumber;
    node->dynamic.userCount = dynamic.userCount;
    const pathnode_transient_tDisk &transient = disk->transient;
    node->transient.iSearchFrame = transient.iSearchFrame;
    node->transient.fCost = transient.fCost;
    node->transient.fHeuristic = transient.fHeuristic;
    node->transient.costFactor = transient.costFactor;
    node->transient.visibleFrame = transient.visibleFrame;

    Load_pathnode_constant_t(&disk->constant, &node->constant);
}

// jb_mp_s: 0x103D4180, 0x103D32D0 (Load_pathnode_ptr)
static pathnode_t **Load_pathnode_ptrArray(int32_t count)
{
    const DiskPtr *disk = Load_Disk<DiskPtr>(count);
    pathnode_t **nodes = (pathnode_t **)DB_AllocWide(sizeof(pathnode_t *) * (size_t)count);
    for (int32_t i = 0; i < count; ++i)
        nodes[i] = Load_StructPtr<pathnode_t, pathnode_tDisk>(disk[i], 3, 1, Load_pathnode_t);
    return nodes;
}

// jb_mp_s: 0x103D5920, 0x103D1880 (Load_pathnode_tree_ptrArray)
static void Load_pathnode_tree_t(const pathnode_tree_tDisk *disk, pathnode_tree_t *tree)
{
    tree->axis = disk->axis;
    tree->dist = disk->dist;
    if (disk->axis < 0)
    {
        tree->u.s.nodeCount = disk->u.s.nodeCount;
        tree->u.s.nodes = nullptr;
        if (disk->u.s.nodes)
        {
            DB_AllocStreamPos(3);
            tree->u.s.nodes = Load_pathnode_ptrArray(disk->u.s.nodeCount);
        }
        return;
    }
    for (int32_t i = 0; i < 2; ++i)
    {
        tree->u.child[i] = Load_StructPtr<pathnode_tree_t, pathnode_tree_tDisk>(disk->u.child[i], 3, 1,
            Load_pathnode_tree_t);
    }
}

// jb_mp_s: 0x103D64A0, 0x103D6030 (Load_pathnode_tree_tArray)
static void Load_PathData(const PathDataDisk *disk, PathData *path)
{
    const int32_t nodeCount = (int32_t)disk->nodeCount;
    path->nodeCount = disk->nodeCount;
    path->chainNodeCount = disk->chainNodeCount;
    path->visBytes = disk->visBytes;
    path->nodeTreeCount = disk->nodeTreeCount;

    path->nodes = Load_StructInline<pathnode_t, pathnode_tDisk>(disk->nodes, 3, nodeCount, Load_pathnode_t);
    path->chainNodeForNode = Load_DataInline<uint16_t>(disk->chainNodeForNode, 1, nodeCount);
    path->nodeForChainNode = Load_DataInline<uint16_t>(disk->nodeForChainNode, 1, nodeCount);
    path->pathVis = Load_DataInline<uint8_t>(disk->pathVis, 0, disk->visBytes);
    path->nodeTree = Load_StructInline<pathnode_tree_t, pathnode_tree_tDisk>(disk->nodeTree, 3, disk->nodeTreeCount,
        Load_pathnode_tree_t);
}

// jb_mp_s: 0x103D6910
static void Load_GameWorldSp(GameWorldSp *world)
{
    const GameWorldSpDisk *disk = Load_Disk<GameWorldSpDisk>();

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &world->name);
    Load_PathData(&disk->path, &world->path);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E1020
static GameWorldSp *Load_GameWorldSpAsset(GameWorldSp *world)
{
    return DB_AddXAsset(ASSET_TYPE_GAMEWORLD_SP, world, world->name);
}

// jb_mp_s: 0x103D6BE0
void Load_GameWorldSpPtr(DiskPtr *slot, GameWorldSp **world)
{
    Load_AssetPtr(slot, world, Load_GameWorldSp, Load_GameWorldSpAsset);
}

// ---- col_map_sp, col_map_mp ----

// jb_mp_s: 0x103D8820 (one model)
static void Load_cStaticModel_t(cStaticModel_tDisk *disk, cStaticModel_t *model)
{
    model->writable = disk->writable;
    model->pad_02 = disk->pad_02;
    memcpy(model->origin, disk->origin, sizeof(model->origin));
    memcpy(model->invScaledAxis, disk->invScaledAxis, sizeof(model->invScaledAxis));
    memcpy(model->absmin, disk->absmin, sizeof(model->absmin));
    memcpy(model->absmax, disk->absmax, sizeof(model->absmax));

    Load_XModelPtr(&disk->xmodel, &model->xmodel);
}

// jb_mp_s: 0x103D33C0 (one side), 0x103D1A20 (Load_cplane_ptr)
static void Load_cbrushside_t(const cbrushside_tDisk *disk, cbrushside_t *side)
{
    side->materialNum = disk->materialNum;
    side->firstAdjacentSideOffset = disk->firstAdjacentSideOffset;
    side->edgeCount = disk->edgeCount;
    side->pad_0B = disk->pad_0B;

    side->plane = Load_Data<cplane_s>(disk->plane, 3, 1);
}

// jb_mp_s: 0x103D2FF0 (one node)
static void Load_cNode_t(const cNode_tDisk *disk, cNode_t *node)
{
    memcpy(node->children, disk->children, sizeof(node->children));

    node->plane = Load_Data<cplane_s>(disk->plane, 3, 1);
}

// jb_mp_s: 0x103D4080 (one node), 0x103CFBD0
static void Load_cLeafBrushNode_t(const cLeafBrushNode_tDisk *disk, cLeafBrushNode_t *node)
{
    node->axis = disk->axis;
    node->pad_01 = disk->pad_01;
    node->leafBrushCount = disk->leafBrushCount;
    node->contents = disk->contents;
    if (disk->leafBrushCount > 0)
        node->data.leaf.brushes = Load_Data<LeafBrush>(disk->data.leaf.brushes, 1, disk->leafBrushCount);
    else
        node->data.children = disk->data.children;
}

// jb_mp_s: 0x103D2EC0 (one partition)
static void Load_CollisionPartition(const CollisionPartitionDisk *disk, CollisionPartition *partition)
{
    partition->triCount = disk->triCount;
    partition->borderCount = disk->borderCount;
    partition->firstVertSegment = disk->firstVertSegment;
    partition->pad_03 = disk->pad_03;
    partition->firstTri = disk->firstTri;
    partition->nuinds = disk->nuinds;
    partition->fuind = disk->fuind;

    partition->borders = Load_Data<CollisionBorder>(disk->borders, 3, 1);
}

// jb_mp_s: 0x103D2D40
static void Load_cbrush_t(const cbrush_tDisk *disk, cbrush_t *brush)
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

    // The stock zones only have offsets here. For an inline pointer the DLL reads one element, whatever the count.
    brush->sides = Load_StructPtr<cbrushside_t, cbrushside_tDisk>(disk->sides, 3, 1, Load_cbrushside_t);
    brush->baseAdjacentSide = Load_Data<uint8_t>(disk->baseAdjacentSide, 0, 1);
    brush->verts = Load_Data<float3>(disk->verts, 3, 1);
}

// jb_mp_s: 0x103DBDE0
static void Load_DynEntityDef(DynEntityDefDisk *disk, DynEntityDef *def)
{
    def->type = disk->type;
    def->pose = disk->pose;
    def->brushModel = disk->brushModel;
    def->physicsBrushModel = disk->physicsBrushModel;
    memcpy(def->constraints, disk->constraints, sizeof(def->constraints));
    def->health = disk->health;
    memcpy(def->centerOfMass, disk->centerOfMass, sizeof(def->centerOfMass));
    def->damageDynEnt = disk->damageDynEnt;
    def->removeDelay = disk->removeDelay;
    def->removeTime = disk->removeTime;
    def->pad_4E = disk->pad_4E;
    def->flags = disk->flags;
    def->targetnameHash = disk->targetnameHash;

    Load_XModelPtr(&disk->xModel, &def->xModel);
    Load_FxEffectDefHandle(&disk->destroyFx, &def->destroyFx);
    def->destroyPieces = nullptr;
    if (disk->destroyPieces)
        Load_XModelPiecesPtr(&disk->destroyPieces, &def->destroyPieces);
    Load_PhysPresetPtr(&disk->physPreset, &def->physPreset);
}

// jb_mp_s: 0x103CFD60 (one constraint)
static void Load_DynEntityPhysConstraint(const DynEntityPhysConstraintDisk *disk, DynEntityPhysConstraint *constraint)
{
    constraint->type = disk->type;
    memcpy(constraint->dynEntId, disk->dynEntId, sizeof(constraint->dynEntId));
    constraint->inUse = disk->inUse;
    memcpy(constraint->drawType, disk->drawType, sizeof(constraint->drawType));
    memcpy(constraint->origin, disk->origin, sizeof(constraint->origin));
    memcpy(constraint->angles, disk->angles, sizeof(constraint->angles));
    constraint->unknown_24 = disk->unknown_24;
    constraint->minHealth = disk->minHealth;
    constraint->damp = disk->damp;
    constraint->distance = disk->distance;
    constraint->minAngle = disk->minAngle;
    constraint->maxAngle = disk->maxAngle;
    constraint->constraint = nullptr;
    constraint->targetnameHash = disk->targetnameHash;
    constraint->entityNum = disk->entityNum;
}

// The live state of the dynamic entities is in the runtime block, one push for each array.
// jb_mp_s: 0x103CFCE0
static DynEntityClient *Load_DynEntityClientList(DiskPtr disk, int32_t count)
{
    DB_PushStreamPos(XFILE_BLOCK_RUNTIME);
    DynEntityClient *list = Load_StructInline<DynEntityClient, DynEntityClientDisk>(disk, 3, count,
        [](const DynEntityClientDisk *, DynEntityClient *) {}); // both are zero filled
    DB_PopStreamPos();
    return list;
}

// jb_mp_s: 0x103CFCA0 (DynEntityServer); the DynEntityColl arrays are inlined in Load_clipMap_t
template <typename T>
static T *Load_RuntimeArray(DiskPtr disk, int32_t count)
{
    DB_PushStreamPos(XFILE_BLOCK_RUNTIME);
    T *list = Load_DataInline<T>(disk, 3, count);
    DB_PopStreamPos();
    return list;
}

// jb_mp_s: 0x103DC280
static void Load_clipMap_t(clipMap_t *clipMap)
{
    clipMap_tDisk *disk = Load_Disk<clipMap_tDisk>();
    clipMap->isInUse = disk->isInUse;
    clipMap->planeCount = disk->planeCount;
    clipMap->numStaticModels = disk->numStaticModels;
    clipMap->numMaterials = disk->numMaterials;
    clipMap->numBrushSides = disk->numBrushSides;
    clipMap->numBrushEdges = disk->numBrushEdges;
    clipMap->numNodes = disk->numNodes;
    clipMap->numLeafs = disk->numLeafs;
    clipMap->leafbrushNodesCount = disk->leafbrushNodesCount;
    clipMap->numLeafBrushes = disk->numLeafBrushes;
    clipMap->numLeafSurfaces = disk->numLeafSurfaces;
    clipMap->vertCount = disk->vertCount;
    clipMap->numBrushVerts = disk->numBrushVerts;
    clipMap->nuinds = disk->nuinds;
    clipMap->triCount = disk->triCount;
    clipMap->borderCount = disk->borderCount;
    clipMap->partitionCount = disk->partitionCount;
    clipMap->aabbTreeCount = disk->aabbTreeCount;
    clipMap->numSubModels = disk->numSubModels;
    clipMap->numBrushes = disk->numBrushes;
    clipMap->pad_9E = disk->pad_9E;
    clipMap->numClusters = disk->numClusters;
    clipMap->clusterBytes = disk->clusterBytes;
    clipMap->vised = disk->vised;
    clipMap->box_model = disk->box_model;
    clipMap->originalDynEntCount = disk->originalDynEntCount;
    memcpy(clipMap->dynEntCount, disk->dynEntCount, sizeof(clipMap->dynEntCount));
    clipMap->pad_10E = disk->pad_10E;
    clipMap->constraintCount = disk->constraintCount;
    clipMap->checksum = disk->checksum;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &clipMap->name);
    clipMap->planes = Load_Data<cplane_s>(disk->planes, 3, disk->planeCount);
    clipMap->staticModelList = Load_StructInline<cStaticModel_t, cStaticModel_tDisk>(disk->staticModelList, 3,
        (int32_t)disk->numStaticModels, Load_cStaticModel_t);
    // jb_mp_s: 0x103D0420
    clipMap->materials = Load_DataInline<dmaterial_t>(disk->materials, 3, (int32_t)disk->numMaterials);
    clipMap->brushsides = Load_StructInline<cbrushside_t, cbrushside_tDisk>(disk->brushsides, 3,
        (int32_t)disk->numBrushSides, Load_cbrushside_t);
    clipMap->brushEdges = Load_DataInline<uint8_t>(disk->brushEdges, 0, (int32_t)disk->numBrushEdges);
    clipMap->nodes = Load_StructInline<cNode_t, cNode_tDisk>(disk->nodes, 3, (int32_t)disk->numNodes, Load_cNode_t);
    // jb_mp_s: 0x103CFC60
    clipMap->leafs = Load_DataInline<cLeaf_t>(disk->leafs, 3, (int32_t)disk->numLeafs);
    // The leaf brushes come before the nodes that point into them.
    clipMap->leafbrushes = Load_DataInline<LeafBrush>(disk->leafbrushes, 1, (int32_t)disk->numLeafBrushes);
    clipMap->leafbrushNodes = Load_StructInline<cLeafBrushNode_t, cLeafBrushNode_tDisk>(disk->leafbrushNodes, 3,
        (int32_t)disk->leafbrushNodesCount, Load_cLeafBrushNode_t);
    clipMap->leafsurfaces = Load_DataInline<uint32_t>(disk->leafsurfaces, 3, (int32_t)disk->numLeafSurfaces);
    // jb_mp_s: 0x103D0740, 0x103D06C0
    clipMap->verts = Load_DataInline<float3>(disk->verts, 3, (int32_t)disk->vertCount);
    clipMap->brushVerts = Load_DataInline<float3>(disk->brushVerts, 3, (int32_t)disk->numBrushVerts);
    clipMap->uinds = Load_DataInline<uint16_t>(disk->uinds, 1, (int32_t)disk->nuinds);
    clipMap->triIndices = Load_DataInline<uint16_t>(disk->triIndices, 1, 3 * disk->triCount);
    clipMap->triEdgeIsWalkable = Load_DataInline<uint8_t>(disk->triEdgeIsWalkable, 0,
        ((3 * disk->triCount + 31) >> 3) & ~3);
    // jb_mp_s: 0x103CFB20
    clipMap->borders = Load_DataInline<CollisionBorder>(disk->borders, 3, disk->borderCount);
    clipMap->partitions = Load_StructInline<CollisionPartition, CollisionPartitionDisk>(disk->partitions, 3,
        disk->partitionCount, Load_CollisionPartition);
    clipMap->aabbTrees = Load_DataInline<CollisionAabbTree>(disk->aabbTrees, 3, disk->aabbTreeCount);
    // jb_mp_s: 0x103CFAA0
    clipMap->cmodels = Load_DataInline<cmodel_t>(disk->cmodels, 3, (int32_t)disk->numSubModels);
    // jb_mp_s: 0x103D4020
    clipMap->brushes = Load_StructInline<cbrush_t, cbrush_tDisk>(disk->brushes, 15, disk->numBrushes, Load_cbrush_t);
    clipMap->visibility = Load_DataInline<uint8_t>(disk->visibility, 0, disk->numClusters * disk->clusterBytes);
    Load_MapEntsPtr(&disk->mapEnts, &clipMap->mapEnts);
    clipMap->box_brush = Load_StructPtr<cbrush_t, cbrush_tDisk>(disk->box_brush, 15, 1, Load_cbrush_t);

    // The first two counts are those of the client, model and brush. The definitions use them as well.
    const uint16_t *counts = disk->dynEntCount;
    // jb_mp_s: 0x103DC0B0
    for (int32_t i = 0; i < DYNENT_DRAW_COUNT; ++i)
    {
        clipMap->dynEntDefList[i] = Load_StructInline<DynEntityDef, DynEntityDefDisk>(disk->dynEntDefList[i], 3,
            counts[i], Load_DynEntityDef);
    }
    for (int32_t i = 0; i < DYNENT_DRAW_COUNT; ++i)
        clipMap->dynEntClientList[i] = Load_DynEntityClientList(disk->dynEntClientList[i], counts[i]);
    for (int32_t i = 0; i < DYNENT_DRAW_COUNT; ++i)
    {
        clipMap->dynEntServerList[i] = Load_RuntimeArray<DynEntityServer>(disk->dynEntServerList[i],
            counts[DYNENT_COLL_SERVER_MODEL + i]);
    }
    for (int32_t i = 0; i < DYNENT_COLL_COUNT; ++i)
        clipMap->dynEntCollList[i] = Load_RuntimeArray<DynEntityColl>(disk->dynEntCollList[i], counts[i]);
    clipMap->constraints = Load_StructInline<DynEntityPhysConstraint, DynEntityPhysConstraintDisk>(disk->constraints,
        3, disk->constraintCount, Load_DynEntityPhysConstraint);
    DB_PopStreamPos();
}

// Both clipmap types are filed as col_map_mp.
// jb_mp_s: 0x103E10C0
static clipMap_t *Load_ClipMapAsset(clipMap_t *clipMap)
{
    return DB_AddXAsset(ASSET_TYPE_CLIPMAP_PVS, clipMap, clipMap->name);
}

// jb_mp_s: 0x103DCD70
void Load_clipMap_ptr(DiskPtr *slot, clipMap_t **clipMap)
{
    Load_AssetPtr(slot, clipMap, Load_clipMap_t, Load_ClipMapAsset);
}

// ---- dumps ----

static constexpr int32_t DUMP_ROWS = 8; // of the large arrays

static void Dump_Rows(FILE *out, const char *label, const void *list, int64_t count)
{
    fprintf(out, "  %s: %lld%s\n", label, (long long)count, list || !count ? "" : " <null>");
}

static int32_t Dump_RowCount(const void *list, int64_t count)
{
    return list ? (int32_t)std::clamp<int64_t>(count, 0, DUMP_ROWS) : 0;
}

// Every asset struct used here starts with its name.
static const char *Dump_AssetName(const void *asset)
{
    const char *name = asset ? *(const char *const *)asset : nullptr;
    return name ? name : "<null>";
}

static void Dump_MapEnts(const void *asset, FILE *out)
{
    const MapEnts &mapEnts = *(const MapEnts *)asset;
    const int32_t length = mapEnts.entityString ? std::max(mapEnts.numEntityChars, 0) : 0;
    int32_t entities = 0;
    for (int32_t i = 0; i < length; ++i)
        entities += mapEnts.entityString[i] == '{';
    fprintf(out, "  %d chars, %d entities, %s\n", mapEnts.numEntityChars, entities,
        length && !mapEnts.entityString[length - 1] ? "ends with 0" : "NO 0 at the end");
    fprintf(out, "%.*s\n", std::min(length, 400), length ? mapEnts.entityString : "");
}

static void Dump_ComWorld(const void *asset, FILE *out)
{
    const ComWorld &world = *(const ComWorld *)asset;
    fprintf(out, "  isInUse %d, %u primary lights of %u, unknown_14 %d %d, unknown_1C %d %d, %u cells\n", world.isInUse,
        world.primaryLightCount, world.lightCount, world.unknown_14[0], world.unknown_14[1], world.unknown_1C[0],
        world.unknown_1C[1], world.cellCount);
    static const char *const typeNames[] = { "none", "dir", "spot", "omni" };
    for (uint32_t i = 0; world.lights && i < world.lightCount; ++i)
    {
        const ComPrimaryLight &light = world.lights[i];
        fprintf(out, "  %u: %s shadow %u color %g %g %g dir %g %g %g origin %g %g %g radius %g\n", i,
            light.type < std::size(typeNames) ? typeNames[light.type] : "<bad type>", light.canUseShadowMap,
            light.color[0], light.color[1], light.color[2], light.dir[0], light.dir[1], light.dir[2], light.origin[0],
            light.origin[1], light.origin[2], light.radius);
        fprintf(out, "     cos outer %g inner %g exponent %u rotation %g translation %g def \"%s\"\n",
            light.cosHalfFovOuter, light.cosHalfFovInner, light.exponent, light.rotationLimit, light.translationLimit,
            light.defName ? light.defName : "<null>");
    }
}

static void Dump_GameWorldMp(const void *asset, FILE *out)
{
    fprintf(out, "  %s\n", Dump_AssetName(asset));
}

static void Dump_PathTree(FILE *out, const pathnode_tree_t *tree, int32_t depth, int32_t *leafs, int32_t *nodes,
    int32_t *maxDepth)
{
    *maxDepth = std::max(*maxDepth, depth);
    if (!tree || depth > 64)
    {
        fprintf(out, "  <%s in the node tree at depth %d>\n", tree ? "loop" : "null", depth);
        return;
    }
    if (tree->axis < 0)
    {
        ++*leafs;
        *nodes += tree->u.s.nodeCount;
        return;
    }
    Dump_PathTree(out, tree->u.child[0], depth + 1, leafs, nodes, maxDepth);
    Dump_PathTree(out, tree->u.child[1], depth + 1, leafs, nodes, maxDepth);
}

static void Dump_GameWorldSp(const void *asset, FILE *out)
{
    const PathData &path = ((const GameWorldSp *)asset)->path;
    fprintf(out, "  %u nodes, %u chain nodes, %d vis bytes, %d tree nodes\n", path.nodeCount, path.chainNodeCount,
        path.visBytes, path.nodeTreeCount);
    if (path.nodeTree && path.nodeTreeCount > 0)
    {
        int32_t leafs = 0, nodes = 0, maxDepth = 0;
        Dump_PathTree(out, path.nodeTree, 0, &leafs, &nodes, &maxDepth);
        fprintf(out, "  tree: %d leafs with %d nodes, %d deep\n", leafs, nodes, maxDepth);
    }
    for (uint32_t i = 0; path.nodes && i < path.nodeCount; ++i)
    {
        const pathnode_constant_t &node = path.nodes[i].constant;
        fprintf(out, "  %u: type %d flags 0x%X origin %g %g %g angle %g radius %g chain %d depth %d parent %d\n", i,
            node.type, node.spawnflags, node.vOrigin[0], node.vOrigin[1], node.vOrigin[2], node.fAngle, node.fRadius,
            node.wChainId, node.wChainDepth, node.wChainParent);
        fprintf(out, "     targetname \"%s\" linkName \"%s\" noteworthy \"%s\" target \"%s\" animscript \"%s\"\n",
            Zone_ScriptString(node.targetname), Zone_ScriptString(node.script_linkName),
            Zone_ScriptString(node.script_noteworthy), Zone_ScriptString(node.target),
            Zone_ScriptString(node.animscript));
        fprintf(out, "     links %u:", node.totalLinkCount);
        for (int32_t k = 0; node.Links && k < node.totalLinkCount; ++k)
            fprintf(out, " %u(%g)", node.Links[k].nodeNum, node.Links[k].fDist);
        fputc('\n', out);
    }
}

static void Dump_Brush(FILE *out, const char *label, int32_t index, const cbrush_t &brush)
{
    fprintf(out, "    %s %d: %g %g %g to %g %g %g contents 0x%X, %u sides, %d verts\n", label, index, brush.mins[0],
        brush.mins[1], brush.mins[2], brush.maxs[0], brush.maxs[1], brush.maxs[2], brush.contents, brush.numsides,
        brush.numverts);
    for (uint32_t i = 0; brush.sides && i < brush.numsides; ++i)
    {
        const cbrushside_t &side = brush.sides[i];
        if (side.plane)
        {
            fprintf(out, "      side %g %g %g dist %g material %u, %u edges\n", side.plane->normal[0],
                side.plane->normal[1], side.plane->normal[2], side.plane->dist, side.materialNum, side.edgeCount);
        }
    }
}

static void Dump_DynEntity(FILE *out, int32_t index, const DynEntityDef &def)
{
    fprintf(out, "    %d: type %d origin %g %g %g quat %g %g %g %g model \"%s\" brush %u %u\n", index, def.type,
        def.pose.origin[0], def.pose.origin[1], def.pose.origin[2], def.pose.quat[0], def.pose.quat[1],
        def.pose.quat[2], def.pose.quat[3], Dump_AssetName(def.xModel), def.brushModel, def.physicsBrushModel);
    fprintf(out, "       fx \"%s\" pieces \"%s\" preset \"%s\" constraints %u %u %u %u health %d\n",
        Dump_AssetName(def.destroyFx), Dump_AssetName(def.destroyPieces), Dump_AssetName(def.physPreset),
        def.constraints[0], def.constraints[1], def.constraints[2], def.constraints[3], def.health);
    fprintf(out, "       center %g %g %g damageDynEnt 0x%X remove %u + %u flags 0x%X targetname 0x%X\n",
        def.centerOfMass[0], def.centerOfMass[1], def.centerOfMass[2], def.damageDynEnt, def.removeDelay,
        def.removeTime, def.flags, def.targetnameHash);
}

static void Dump_ClipMap(const void *asset, FILE *out)
{
    const clipMap_t &cm = *(const clipMap_t *)asset;
    fprintf(out, "  isInUse %d vised %d checksum 0x%08X map_ents \"%s\"\n", cm.isInUse, cm.vised, cm.checksum,
        Dump_AssetName(cm.mapEnts));

    Dump_Rows(out, "planes", cm.planes, cm.planeCount);
    for (int32_t i = 0; i < Dump_RowCount(cm.planes, cm.planeCount); ++i)
    {
        const cplane_s &plane = cm.planes[i];
        fprintf(out, "    %g %g %g dist %g type %u signbits %u\n", plane.normal[0], plane.normal[1], plane.normal[2],
            plane.dist, plane.type, plane.signbits);
    }
    Dump_Rows(out, "static models", cm.staticModelList, cm.numStaticModels);
    for (int32_t i = 0; i < Dump_RowCount(cm.staticModelList, cm.numStaticModels); ++i)
    {
        const cStaticModel_t &model = cm.staticModelList[i];
        fprintf(out, "    \"%s\" origin %g %g %g axis[0] %g %g %g\n", Dump_AssetName(model.xmodel), model.origin[0],
            model.origin[1], model.origin[2], model.invScaledAxis[0][0], model.invScaledAxis[0][1],
            model.invScaledAxis[0][2]);
    }
    Dump_Rows(out, "materials", cm.materials, cm.numMaterials);
    for (int32_t i = 0; i < Dump_RowCount(cm.materials, cm.numMaterials); ++i)
    {
        fprintf(out, "    \"%.64s\" surface 0x%X contents 0x%X\n", cm.materials[i].material,
            cm.materials[i].surfaceFlags, cm.materials[i].contentFlags);
    }
    Dump_Rows(out, "brush sides", cm.brushsides, cm.numBrushSides);
    Dump_Rows(out, "brush edges", cm.brushEdges, cm.numBrushEdges);
    Dump_Rows(out, "nodes", cm.nodes, cm.numNodes);
    for (int32_t i = 0; i < Dump_RowCount(cm.nodes, cm.numNodes); ++i)
    {
        fprintf(out, "    plane %lld children %d %d\n", (long long)(cm.nodes[i].plane - cm.planes),
            cm.nodes[i].children[0], cm.nodes[i].children[1]);
    }
    Dump_Rows(out, "leafs", cm.leafs, cm.numLeafs);
    for (int32_t i = 0; i < Dump_RowCount(cm.leafs, cm.numLeafs); ++i)
    {
        const cLeaf_t &leaf = cm.leafs[i];
        fprintf(out, "    aabb %u +%u contents 0x%X 0x%X, %g %g %g to %g %g %g, brush node %d cluster %d\n",
            leaf.firstCollAabbIndex, leaf.collAabbCount, leaf.brushContents, leaf.terrainContents, leaf.mins[0],
            leaf.mins[1], leaf.mins[2], leaf.maxs[0], leaf.maxs[1], leaf.maxs[2], leaf.leafBrushNode, leaf.cluster);
    }
    Dump_Rows(out, "leaf brush nodes", cm.leafbrushNodes, cm.leafbrushNodesCount);
    for (int32_t i = 0; i < Dump_RowCount(cm.leafbrushNodes, cm.leafbrushNodesCount); ++i)
    {
        const cLeafBrushNode_t &node = cm.leafbrushNodes[i];
        fprintf(out, "    axis %u contents 0x%X count %d:", node.axis, node.contents, node.leafBrushCount);
        if (node.leafBrushCount > 0)
        {
            for (int32_t k = 0; node.data.leaf.brushes && k < node.leafBrushCount; ++k)
                fprintf(out, " %u", node.data.leaf.brushes[k]);
            fputc('\n', out);
        }
        else
        {
            fprintf(out, " dist %g range %g children +%u +%u\n", node.data.children.dist, node.data.children.range,
                node.data.children.childOffset[0], node.data.children.childOffset[1]);
        }
    }
    Dump_Rows(out, "leaf brushes", cm.leafbrushes, cm.numLeafBrushes);
    Dump_Rows(out, "leaf surfaces", cm.leafsurfaces, cm.numLeafSurfaces);
    Dump_Rows(out, "verts", cm.verts, cm.vertCount);
    Dump_Rows(out, "brush verts", cm.brushVerts, cm.numBrushVerts);
    Dump_Rows(out, "unique indices", cm.uinds, cm.nuinds);
    Dump_Rows(out, "triangles", cm.triIndices, cm.triCount);
    Dump_Rows(out, "borders", cm.borders, cm.borderCount);
    Dump_Rows(out, "partitions", cm.partitions, cm.partitionCount);
    for (int32_t i = 0; i < Dump_RowCount(cm.partitions, cm.partitionCount); ++i)
    {
        const CollisionPartition &partition = cm.partitions[i];
        fprintf(out, "    tris %d +%u, borders %lld +%u, uinds %d +%d, vert segment %u\n", partition.firstTri,
            partition.triCount, partition.borders ? (long long)(partition.borders - cm.borders) : -1LL,
            partition.borderCount, partition.fuind, partition.nuinds, partition.firstVertSegment);
    }
    Dump_Rows(out, "aabb trees", cm.aabbTrees, cm.aabbTreeCount);
    for (int32_t i = 0; i < Dump_RowCount(cm.aabbTrees, cm.aabbTreeCount); ++i)
    {
        const CollisionAabbTree &tree = cm.aabbTrees[i];
        fprintf(out, "    origin %g %g %g half %g %g %g material %u, %u children, %s %d\n", tree.origin[0],
            tree.origin[1], tree.origin[2], tree.halfSize[0], tree.halfSize[1], tree.halfSize[2], tree.materialIndex,
            tree.childCount, tree.childCount ? "first child" : "partition", tree.u.partitionIndex);
    }
    Dump_Rows(out, "sub models", cm.cmodels, cm.numSubModels);
    for (int32_t i = 0; i < Dump_RowCount(cm.cmodels, cm.numSubModels); ++i)
    {
        const cmodel_t &model = cm.cmodels[i];
        fprintf(out, "    %g %g %g to %g %g %g radius %g brush node %d\n", model.mins[0], model.mins[1], model.mins[2],
            model.maxs[0], model.maxs[1], model.maxs[2], model.radius, model.leaf.leafBrushNode);
    }
    Dump_Rows(out, "brushes", cm.brushes, cm.numBrushes);
    for (int32_t i = 0; i < Dump_RowCount(cm.brushes, cm.numBrushes); ++i)
        Dump_Brush(out, "brush", i, cm.brushes[i]);
    if (cm.box_brush)
        Dump_Brush(out, "box brush", 0, *cm.box_brush);
    fprintf(out, "  visibility: %d clusters of %d bytes\n", cm.numClusters, cm.clusterBytes);

    fprintf(out, "  dynamic entities: %u of the map, counts %u %u %u %u\n", cm.originalDynEntCount, cm.dynEntCount[0],
        cm.dynEntCount[1], cm.dynEntCount[2], cm.dynEntCount[3]);
    for (int32_t drawType = 0; drawType < DYNENT_DRAW_COUNT; ++drawType)
    {
        for (int32_t i = 0; cm.dynEntDefList[drawType] && i < cm.dynEntCount[drawType]; ++i)
        {
            // The rest of the models are free slots for the ones made at run time.
            if (cm.dynEntDefList[drawType][i].type != DYNENT_TYPE_INVALID)
                Dump_DynEntity(out, i, cm.dynEntDefList[drawType][i]);
        }
    }
    Dump_Rows(out, "constraints", cm.constraints, cm.constraintCount);
    for (int32_t i = 0; cm.constraints && i < cm.constraintCount; ++i)
    {
        const DynEntityPhysConstraint &constraint = cm.constraints[i];
        fprintf(out, "    type %d between %d (%u) and %d (%u) origin %g %g %g angles %g %g %g\n", constraint.type,
            constraint.dynEntId[0], constraint.drawType[0], constraint.dynEntId[1], constraint.drawType[1],
            constraint.origin[0], constraint.origin[1], constraint.origin[2], constraint.angles[0],
            constraint.angles[1], constraint.angles[2]);
        fprintf(out, "      minHealth %d damp %g distance %g angle %g to %g name 0x%X entity %d\n",
            constraint.minHealth, constraint.damp, constraint.distance, constraint.minAngle, constraint.maxAngle,
            constraint.targetnameHash, constraint.entityNum);
    }
}

void Dump_RegisterWorld()
{
    DB_SetDumpFunction(ASSET_TYPE_CLIPMAP, Dump_ClipMap);
    DB_SetDumpFunction(ASSET_TYPE_CLIPMAP_PVS, Dump_ClipMap);
    DB_SetDumpFunction(ASSET_TYPE_COMWORLD, Dump_ComWorld);
    DB_SetDumpFunction(ASSET_TYPE_GAMEWORLD_SP, Dump_GameWorldSp);
    DB_SetDumpFunction(ASSET_TYPE_GAMEWORLD_MP, Dump_GameWorldMp);
    DB_SetDumpFunction(ASSET_TYPE_MAP_ENTS, Dump_MapEnts);
}

} // namespace qos
