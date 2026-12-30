#pragma once

// The collision map, the primary lights, the path data and the map entities.
// Offsets in comments and in unknown_ names are those of the 32-bit struct.

#include "load_model.h" // cplane_s, cbrushside_t, ConstraintType

namespace qos
{

// ---- map_ents ----

struct MapEntsDisk
{
    DiskPtr name;
    DiskPtr entityString;
    int32_t numEntityChars;
};
static_assert(sizeof(MapEntsDisk) == 12);

struct MapEnts
{
    const char *name;
    char *entityString;
    int32_t numEntityChars; // with the 0 at the end
};

// ---- com_map ----

enum ComPrimaryLightType : uint8_t
{
    PRIMARY_LIGHT_NONE = 0,
    PRIMARY_LIGHT_DIR = 1,
    PRIMARY_LIGHT_SPOT = 2,
    PRIMARY_LIGHT_OMNI = 3,
};

struct ComPrimaryLightDisk
{
    ComPrimaryLightType type;
    uint8_t canUseShadowMap;
    uint8_t unknown_02[2]; // never read by the DLL
    float color[3];
    float dir[3];
    float origin[3];
    float radius; // 0x28
    float cosHalfFovOuter;
    float cosHalfFovInner;
    uint16_t exponent; // 0x34
    uint16_t pad_36;
    float rotationLimit;    // 0x38, a cosine; 1 cannot turn. The lights after primaryLightCount have 1600 or 3000
    float translationLimit; // 0 cannot move
    DiskPtr defName;        // 0x40
};
static_assert(sizeof(ComPrimaryLightDisk) == 68);
static_assert(offsetof(ComPrimaryLightDisk, exponent) == 0x34);

struct ComPrimaryLight
{
    ComPrimaryLightType type;
    uint8_t canUseShadowMap;
    uint8_t unknown_02[2];
    float color[3];
    float dir[3];
    float origin[3];
    float radius;
    float cosHalfFovOuter;
    float cosHalfFovInner;
    uint16_t exponent;
    uint16_t pad_36;
    float rotationLimit;
    float translationLimit;
    const char *defName;
};

constexpr int32_t COM_WORLD_CELL_SIZE = 5120;

// No stock multiplayer map has any, and neither DLL has code that reads them.
struct ComWorldCellDisk
{
    uint32_t unknown_00[8];
    DiskPtr data; // COM_WORLD_CELL_SIZE bytes
};
static_assert(sizeof(ComWorldCellDisk) == 36);

struct ComWorldCell
{
    uint32_t unknown_00[8];
    uint8_t *data;
};

struct ComWorldDisk
{
    DiskPtr name;
    int32_t isInUse;
    uint32_t primaryLightCount;
    uint32_t lightCount;
    DiskPtr lights; // 0x10
    int32_t unknown_14[2];
    int32_t unknown_1C[2];
    uint32_t cellCount; // 0x24
    DiskPtr cells;
};
static_assert(sizeof(ComWorldDisk) == 44);

struct ComWorld
{
    const char *name;
    int32_t isInUse;
    uint32_t primaryLightCount; // Com_IsPrimaryLight: index < primaryLightCount
    uint32_t lightCount;        // Com_IsDynamicLight: primaryLightCount <= index < lightCount
    ComPrimaryLight *lights;    // lightCount
    int32_t unknown_14[2];      // INT_MAX in the stock maps, like the minimum of empty 2D bounds
    int32_t unknown_1C[2];      // INT_MIN, the maximum
    uint32_t cellCount;
    ComWorldCell *cells;
};

// ---- game_map_mp ----

struct GameWorldMpDisk
{
    DiskPtr name;
};
static_assert(sizeof(GameWorldMpDisk) == 4);

struct GameWorldMp
{
    const char *name;
};

// ---- game_map_sp ----
// jb_mp_s.dll loads this but has no use for it. The meanings come from jb_sp_s.dll, whose gameWorldSp is at 0x10E405BC.

// The order of the name table at 0x1060C2D0 in jb_sp_s.dll.
enum nodeType : int32_t
{
    NODE_BADNODE = 0,
    NODE_PATHNODE = 1,
    NODE_COVER_STAND = 2,
    NODE_COVER_CROUCH = 3,
    NODE_COVER_CROUCH_WINDOW = 4,
    NODE_COVER_PRONE = 5,
    NODE_COVER_RIGHT = 6,
    NODE_COVER_LEFT = 7,
    NODE_COVER_WIDE_RIGHT = 8,
    NODE_COVER_WIDE_LEFT = 9,
    NODE_CONCEALMENT_STAND = 10,
    NODE_CONCEALMENT_CROUCH = 11,
    NODE_CONCEALMENT_PRONE = 12,
    NODE_REACQUIRE = 13,
    NODE_BALCONY = 14,
    NODE_SCRIPTED = 15,
    NODE_NEGOTIATION_BEGIN = 16,
    NODE_NEGOTIATION_END = 17,
    NODE_TURRET = 18,
    NODE_GUARD = 19,
    NODE_CHASE = 20,
    NODE_PATROL = 21,
    NODE_DISTRACTION = 22,
    NODE_SPECTATOR = 23,
    NODE_COMMAND = 24,
    NODE_SEARCH = 25,
    NODE_NUMTYPES = 26,
};

struct pathlink_s
{
    float fDist;
    uint16_t nodeNum;
    uint8_t disconnectCount;
    uint8_t negotiationLink;
    uint8_t ubBadPlaceCount[4];
};
static_assert(sizeof(pathlink_s) == 12);

struct pathnode_constant_tDisk
{
    nodeType type;
    uint16_t spawnflags;
    uint16_t targetname; // 0x06, the first of five script strings
    uint16_t script_linkName;
    uint16_t script_noteworthy;
    uint16_t target;
    uint16_t animscript;
    int32_t animscriptfunc; // 0x10
    float vOrigin[3];
    float fAngle; // 0x20
    float forward[2];
    float fRadius;
    float minUseDistSq; // 0x30
    int16_t wOverlapNode[2];
    int16_t wChainId; // 0x38
    int16_t wChainDepth;
    int16_t wChainParent;
    uint16_t totalLinkCount;
    DiskPtr Links; // 0x40
};
static_assert(sizeof(pathnode_constant_tDisk) == 68);
static_assert(offsetof(pathnode_constant_tDisk, totalLinkCount) == 0x3E);

struct pathnode_constant_t
{
    nodeType type;
    uint16_t spawnflags;
    uint16_t targetname;
    uint16_t script_linkName;
    uint16_t script_noteworthy;
    uint16_t target;
    uint16_t animscript;
    int32_t animscriptfunc;
    float vOrigin[3];
    float fAngle;
    float forward[2];
    float fRadius;
    float minUseDistSq;
    int16_t wOverlapNode[2];
    int16_t wChainId;
    int16_t wChainDepth;
    int16_t wChainParent;
    uint16_t totalLinkCount;
    pathlink_s *Links;
};

struct pathnode_dynamic_tDisk
{
    DiskPtr pOwner; // 0x44
    int32_t iFreeTime;
    int32_t iValidTime[3];
    int32_t inPlayerLOSTime;
    int16_t wLinkCount; // 0x5C
    int16_t wOverlapCount;
    int16_t turretEntNumber;
    int16_t userCount;
};
static_assert(sizeof(pathnode_dynamic_tDisk) == 32);

struct sentient_s;

struct pathnode_dynamic_t
{
    sentient_s *pOwner;
    int32_t iFreeTime;
    int32_t iValidTime[3];
    int32_t inPlayerLOSTime;
    int16_t wLinkCount;
    int16_t wOverlapCount;
    int16_t turretEntNumber;
    int16_t userCount;
};

struct pathnode_transient_tDisk
{
    int32_t iSearchFrame; // 0x64
    DiskPtr pNextOpen;
    DiskPtr pPrevOpen;
    DiskPtr pParent;
    float fCost;
    float fHeuristic;
    float costFactor;
    int32_t visibleFrame; // 0x80
};
static_assert(sizeof(pathnode_transient_tDisk) == 32);

struct pathnode_t;

struct pathnode_transient_t
{
    int32_t iSearchFrame;
    pathnode_t *pNextOpen;
    pathnode_t *pPrevOpen;
    pathnode_t *pParent;
    float fCost;
    float fHeuristic;
    float costFactor;
    int32_t visibleFrame; // jb_sp_s 0x1002C7D0: the count, modulo 256, of the last check that could see the node
};

struct pathnode_tDisk
{
    pathnode_constant_tDisk constant;
    pathnode_dynamic_tDisk dynamic;
    pathnode_transient_tDisk transient;
};
static_assert(sizeof(pathnode_tDisk) == 132);

struct pathnode_t
{
    pathnode_constant_t constant;
    pathnode_dynamic_t dynamic;
    pathnode_transient_t transient;
};

struct pathnode_tree_nodes_tDisk
{
    int32_t nodeCount;
    DiskPtr nodes;
};

struct pathnode_tree_nodes_t
{
    int32_t nodeCount;
    pathnode_t **nodes;
};

union pathnode_tree_info_tDisk
{
    DiskPtr child[2];
    pathnode_tree_nodes_tDisk s;
};
static_assert(sizeof(pathnode_tree_info_tDisk) == 8);

struct pathnode_tree_t;

union pathnode_tree_info_t
{
    pathnode_tree_t *child[2];
    pathnode_tree_nodes_t s;
};

struct pathnode_tree_tDisk
{
    int32_t axis;
    float dist;
    pathnode_tree_info_tDisk u;
};
static_assert(sizeof(pathnode_tree_tDisk) == 16);

struct pathnode_tree_t
{
    int32_t axis; // negative: a leaf, u.s
    float dist;
    pathnode_tree_info_t u;
};

struct PathDataDisk
{
    uint32_t nodeCount;
    DiskPtr nodes;
    uint32_t chainNodeCount;
    DiskPtr chainNodeForNode;
    DiskPtr nodeForChainNode; // 0x10
    int32_t visBytes;
    DiskPtr pathVis;
    int32_t nodeTreeCount;
    DiskPtr nodeTree; // 0x20
};
static_assert(sizeof(PathDataDisk) == 36);

struct PathData
{
    uint32_t nodeCount;
    pathnode_t *nodes;
    uint32_t chainNodeCount;
    uint16_t *chainNodeForNode; // nodeCount
    uint16_t *nodeForChainNode; // room for nodeCount, chainNodeCount are used
    int32_t visBytes;
    uint8_t *pathVis;
    int32_t nodeTreeCount;
    pathnode_tree_t *nodeTree;
};

struct GameWorldSpDisk
{
    DiskPtr name;
    PathDataDisk path;
};
static_assert(sizeof(GameWorldSpDisk) == 40);

struct GameWorldSp
{
    const char *name;
    PathData path;
};

// ---- col_map_sp, col_map_mp ----

struct cStaticModelWritable
{
    uint16_t nextModelInWorldSector;
};

struct cStaticModel_tDisk
{
    cStaticModelWritable writable;
    uint16_t pad_02;
    DiskPtr xmodel;
    float origin[3];
    float invScaledAxis[3][3]; // 0x14
    float absmin[3];           // 0x38
    float absmax[3];
};
static_assert(sizeof(cStaticModel_tDisk) == 80);

struct cStaticModel_t
{
    cStaticModelWritable writable;
    uint16_t pad_02;
    XModel *xmodel;
    float origin[3];
    float invScaledAxis[3][3];
    float absmin[3]; // 0 in the zone
    float absmax[3];
};

struct dmaterial_t
{
    char material[64];
    int32_t surfaceFlags;
    int32_t contentFlags;
};
static_assert(sizeof(dmaterial_t) == 72);

struct cNode_tDisk
{
    DiskPtr plane;
    int16_t children[2];
};
static_assert(sizeof(cNode_tDisk) == 8);

struct cNode_t
{
    cplane_s *plane;
    int16_t children[2]; // negative: leaf -1 - child
};

struct cLeaf_t
{
    uint16_t firstCollAabbIndex;
    uint16_t collAabbCount;
    int32_t brushContents;
    int32_t terrainContents;
    float mins[3];
    float maxs[3];
    int32_t leafBrushNode; // 0x24
    int16_t cluster;
    uint16_t pad_2A;
};
static_assert(sizeof(cLeaf_t) == 44);

using LeafBrush = uint16_t;

struct cLeafBrushNodeChildren_t
{
    float dist;
    float range;
    uint16_t childOffset[2];
};
static_assert(sizeof(cLeafBrushNodeChildren_t) == 12);

struct cLeafBrushNodeLeaf_tDisk
{
    DiskPtr brushes;
};

struct cLeafBrushNodeLeaf_t
{
    LeafBrush *brushes;
};

union cLeafBrushNodeData_tDisk
{
    cLeafBrushNodeLeaf_tDisk leaf;
    cLeafBrushNodeChildren_t children;
};
static_assert(sizeof(cLeafBrushNodeData_tDisk) == 12);

union cLeafBrushNodeData_t
{
    cLeafBrushNodeLeaf_t leaf;
    cLeafBrushNodeChildren_t children;
};

struct cLeafBrushNode_tDisk
{
    uint8_t axis;
    uint8_t pad_01;
    int16_t leafBrushCount;
    int32_t contents;
    cLeafBrushNodeData_tDisk data;
};
static_assert(sizeof(cLeafBrushNode_tDisk) == 20);

struct cLeafBrushNode_t
{
    uint8_t axis;
    uint8_t pad_01;
    int16_t leafBrushCount; // above 0: data.leaf. Otherwise data.children, and -1 means the next node also applies
    int32_t contents;
    cLeafBrushNodeData_t data;
};

struct CollisionBorder
{
    float distEq[3];
    float zBase;
    float zSlope;
    float start;
    float length;
};
static_assert(sizeof(CollisionBorder) == 28);

struct CollisionPartitionDisk
{
    uint8_t triCount;
    uint8_t borderCount;
    uint8_t firstVertSegment;
    uint8_t pad_03;
    int32_t firstTri;
    int32_t nuinds;
    int32_t fuind;
    DiskPtr borders; // 0x10
};
static_assert(sizeof(CollisionPartitionDisk) == 20);

struct CollisionPartition
{
    uint8_t triCount;
    uint8_t borderCount;
    uint8_t firstVertSegment;
    uint8_t pad_03;
    int32_t firstTri;
    int32_t nuinds; // the vertices of the partition: clipMap_t::uinds[fuind .. fuind + nuinds]
    int32_t fuind;
    CollisionBorder *borders;
};

union CollisionAabbTreeIndex
{
    int32_t firstChildIndex;
    int32_t partitionIndex;
};

struct CollisionAabbTree
{
    float origin[3];
    float halfSize[3];
    uint16_t materialIndex;
    uint16_t childCount; // 0: u.partitionIndex
    CollisionAabbTreeIndex u;
};
static_assert(sizeof(CollisionAabbTree) == 32);

struct cmodel_t
{
    float mins[3];
    float maxs[3];
    float radius;
    cLeaf_t leaf; // 0x1C
};
static_assert(sizeof(cmodel_t) == 72);

struct cbrush_tDisk
{
    float mins[3];
    int32_t contents;
    float maxs[3];
    uint32_t numsides;
    DiskPtr sides; // 0x20
    int16_t axialMaterialNum[2][3];
    DiskPtr baseAdjacentSide; // 0x30
    int16_t firstAdjacentSideOffsets[2][3];
    uint8_t edgeCount[2][3]; // 0x40
    uint8_t pad_46[2];
    int32_t numverts; // 0x48
    DiskPtr verts;
};
static_assert(sizeof(cbrush_tDisk) == 80);
static_assert(offsetof(cbrush_tDisk, numverts) == 0x48);

struct cbrush_t
{
    float mins[3];
    int32_t contents;
    float maxs[3];
    uint32_t numsides;
    cbrushside_t *sides;
    int16_t axialMaterialNum[2][3];
    uint8_t *baseAdjacentSide;
    int16_t firstAdjacentSideOffsets[2][3];
    uint8_t edgeCount[2][3];
    uint8_t pad_46[2];
    int32_t numverts;
    float (*verts)[3];
};

// The first index of the dynamic entity arrays.
enum DynEntityDrawType : int32_t
{
    DYNENT_DRAW_MODEL = 0,
    DYNENT_DRAW_BRUSH = 1,
    DYNENT_DRAW_COUNT = 2,
};

enum DynEntityCollType : int32_t
{
    DYNENT_COLL_CLIENT_MODEL = 0,
    DYNENT_COLL_CLIENT_BRUSH = 1,
    DYNENT_COLL_SERVER_MODEL = 2,
    DYNENT_COLL_SERVER_BRUSH = 3,
    DYNENT_COLL_COUNT = 4,
};

// dynEntProps, jb_mp_s 0x104B7A08
enum DynEntityType : int32_t
{
    DYNENT_TYPE_INVALID = 0,
    DYNENT_TYPE_CLUTTER = 1,
    DYNENT_TYPE_DESTRUCT = 2,
    DYNENT_TYPE_SOLID = 3,
    DYNENT_TYPE_COUNT = 4,
};

struct GfxPlacement
{
    float quat[4];
    float origin[3];
};
static_assert(sizeof(GfxPlacement) == 28);

constexpr uint8_t DYNENT_NO_CONSTRAINT = 0xFF;
constexpr uint16_t DYNENT_NONE = 0xFFFF;

struct DynEntityDefDisk
{
    DynEntityType type;
    GfxPlacement pose;
    DiskPtr xModel; // 0x20
    uint16_t brushModel;
    uint16_t physicsBrushModel;
    DiskPtr destroyFx;
    DiskPtr destroyPieces;
    DiskPtr physPreset; // 0x30
    uint8_t constraints[4];
    int32_t health;
    float centerOfMass[3]; // 0x3C
    uint16_t damageDynEnt; // 0x48
    uint16_t removeDelay;
    uint16_t removeTime;
    uint16_t pad_4E;
    int32_t flags; // 0x50
    uint32_t targetnameHash;
};
static_assert(sizeof(DynEntityDefDisk) == 88);
static_assert(offsetof(DynEntityDefDisk, flags) == 0x50);

struct DynEntityDef
{
    DynEntityType type;
    GfxPlacement pose;
    XModel *xModel;
    uint16_t brushModel;
    uint16_t physicsBrushModel;
    FxEffectDef *destroyFx;
    XModelPieces *destroyPieces;
    PhysPreset *physPreset;
    uint8_t constraints[4]; // into clipMap_t::constraints, and after those the ones made at run time
    int32_t health;
    float centerOfMass[3];
    uint16_t damageDynEnt; // takes the damage in place of this one; the top bit is its DynEntityDrawType
    uint16_t removeDelay;  // with flag 0x40: it goes away removeDelay + removeTime ms after its physics started
    uint16_t removeTime;
    uint16_t pad_4E;
    // 1: physics from the start, 2: collides with physics objects, 0x20: damageDynEnt only when destroyed
    int32_t flags;
    uint32_t targetnameHash;
};

// The live state of a dynamic entity on the client. In the runtime block: 0 when loaded.
struct DynEntityClientDisk
{
    GfxPlacement pose;
    DiskPtr physObj; // 0x1C
    uint16_t flags;
    uint16_t lightingHandle;
    int32_t health;
    int32_t physicsStartTime;
    uint32_t gravityDir;
    float gravityScale; // 0x30
};
static_assert(sizeof(DynEntityClientDisk) == 52);

struct DynEntityClient
{
    GfxPlacement pose;
    void *physObj;
    uint16_t flags; // 1 active, 2 visible, 4 linked, 8 has had physics
    uint16_t lightingHandle;
    int32_t health;
    int32_t physicsStartTime;
    uint32_t gravityDir; // packed, 11:11:10 bits (jb_mp_s 0x102E6510)
    float gravityScale;
};

struct DynEntityServer
{
    GfxPlacement pose;
    uint16_t flags; // 1 active, 2 linked
    uint16_t pad_1E;
    int32_t health;
};
static_assert(sizeof(DynEntityServer) == 36);

struct DynEntityColl
{
    uint16_t sector;
    uint16_t nextEntInSector;
    float linkMins[3];
    float linkMaxs[3];
    int32_t contents;
};
static_assert(sizeof(DynEntityColl) == 32);

struct DynEntityPhysConstraintDisk
{
    ConstraintType type; // CONSTRAINT_POINT, CONSTRAINT_DISTANCE or CONSTRAINT_HINGE
    int16_t dynEntId[2];
    uint16_t inUse; // 0x08
    uint8_t drawType[2];
    float origin[3];
    float angles[3];     // 0x18
    int32_t unknown_24;  // never read by the DLL
    int32_t minHealth;   // 0x28
    float damp;
    float distance;      // 0x30
    float minAngle;
    float maxAngle;
    DiskPtr constraint;  // 0x3C
    uint32_t targetnameHash;
    int32_t entityNum;   // 0x44
};
static_assert(sizeof(DynEntityPhysConstraintDisk) == 72);
static_assert(offsetof(DynEntityPhysConstraintDisk, constraint) == 0x3C);

struct DynEntityPhysConstraint
{
    ConstraintType type;
    int16_t dynEntId[2]; // -1: the world
    uint16_t inUse;      // only for the ones made at run time
    uint8_t drawType[2]; // DynEntityDrawType of dynEntId
    float origin[3];
    float angles[3];
    int32_t unknown_24;
    int32_t minHealth; // breaks when more damage than this was taken; 0: never
    float damp;
    float distance;
    float minAngle; // degrees
    float maxAngle;
    void *constraint; // the physics system's object, set at run time
    uint32_t targetnameHash;
    int32_t entityNum; // the entity it is linked to at run time
};

struct clipMap_tDisk
{
    DiskPtr name;
    int32_t isInUse;
    int32_t planeCount;
    DiskPtr planes;
    uint32_t numStaticModels; // 0x10
    DiskPtr staticModelList;
    uint32_t numMaterials;
    DiskPtr materials;
    uint32_t numBrushSides; // 0x20
    DiskPtr brushsides;
    uint32_t numBrushEdges;
    DiskPtr brushEdges;
    uint32_t numNodes; // 0x30
    DiskPtr nodes;
    uint32_t numLeafs;
    DiskPtr leafs;
    uint32_t leafbrushNodesCount; // 0x40
    DiskPtr leafbrushNodes;
    uint32_t numLeafBrushes;
    DiskPtr leafbrushes;
    uint32_t numLeafSurfaces; // 0x50
    DiskPtr leafsurfaces;
    uint32_t vertCount;
    DiskPtr verts;
    uint32_t numBrushVerts; // 0x60
    DiskPtr brushVerts;
    uint32_t nuinds;
    DiskPtr uinds;
    int32_t triCount; // 0x70
    DiskPtr triIndices;
    DiskPtr triEdgeIsWalkable;
    int32_t borderCount;
    DiskPtr borders; // 0x80
    int32_t partitionCount;
    DiskPtr partitions;
    int32_t aabbTreeCount;
    DiskPtr aabbTrees; // 0x90
    uint32_t numSubModels;
    DiskPtr cmodels;
    uint16_t numBrushes;
    uint16_t pad_9E;
    DiskPtr brushes; // 0xA0
    int32_t numClusters;
    int32_t clusterBytes;
    DiskPtr visibility;
    int32_t vised; // 0xB0
    DiskPtr mapEnts;
    DiskPtr box_brush;
    cmodel_t box_model;           // 0xBC
    uint16_t originalDynEntCount; // 0x104
    uint16_t dynEntCount[DYNENT_COLL_COUNT];
    uint16_t pad_10E;
    DiskPtr dynEntDefList[DYNENT_DRAW_COUNT];    // 0x110
    DiskPtr dynEntClientList[DYNENT_DRAW_COUNT]; // 0x118
    DiskPtr dynEntServerList[DYNENT_DRAW_COUNT]; // 0x120
    DiskPtr dynEntCollList[DYNENT_COLL_COUNT];   // 0x128
    int32_t constraintCount;                     // 0x138
    DiskPtr constraints;
    uint32_t checksum; // 0x140
};
static_assert(sizeof(clipMap_tDisk) == 324);
static_assert(offsetof(clipMap_tDisk, leafbrushNodesCount) == 0x40);
static_assert(offsetof(clipMap_tDisk, borders) == 0x80);
static_assert(offsetof(clipMap_tDisk, brushes) == 0xA0);
static_assert(offsetof(clipMap_tDisk, originalDynEntCount) == 0x104);
static_assert(offsetof(clipMap_tDisk, dynEntDefList) == 0x110);
static_assert(offsetof(clipMap_tDisk, dynEntCollList) == 0x128);
static_assert(offsetof(clipMap_tDisk, checksum) == 0x140);

// jb_mp_s: cm is at 0x1080DB68
struct clipMap_t
{
    const char *name;
    int32_t isInUse;
    int32_t planeCount;
    cplane_s *planes; // shared with the GfxWorld
    uint32_t numStaticModels;
    cStaticModel_t *staticModelList;
    uint32_t numMaterials;
    dmaterial_t *materials;
    uint32_t numBrushSides;
    cbrushside_t *brushsides;
    uint32_t numBrushEdges;
    uint8_t *brushEdges;
    uint32_t numNodes;
    cNode_t *nodes;
    uint32_t numLeafs;
    cLeaf_t *leafs;
    uint32_t leafbrushNodesCount;
    cLeafBrushNode_t *leafbrushNodes;
    uint32_t numLeafBrushes;
    LeafBrush *leafbrushes;
    uint32_t numLeafSurfaces;
    uint32_t *leafsurfaces;
    uint32_t vertCount;
    float (*verts)[3];
    uint32_t numBrushVerts;
    float (*brushVerts)[3];
    uint32_t nuinds;
    uint16_t *uinds;
    int32_t triCount;
    uint16_t *triIndices;       // 3 for each triangle
    uint8_t *triEdgeIsWalkable; // 3 bits for each triangle
    int32_t borderCount;
    CollisionBorder *borders;
    int32_t partitionCount;
    CollisionPartition *partitions;
    int32_t aabbTreeCount;
    CollisionAabbTree *aabbTrees;
    uint32_t numSubModels;
    cmodel_t *cmodels;
    uint16_t numBrushes;
    uint16_t pad_9E;
    cbrush_t *brushes;
    int32_t numClusters;
    int32_t clusterBytes;
    uint8_t *visibility; // numClusters rows of clusterBytes
    int32_t vised;
    MapEnts *mapEnts;
    cbrush_t *box_brush;
    cmodel_t box_model;
    uint16_t originalDynEntCount;            // models that belong to the map; dynEntCount[0] has room for more
    uint16_t dynEntCount[DYNENT_COLL_COUNT]; // DynEntityCollType
    uint16_t pad_10E;
    DynEntityDef *dynEntDefList[DYNENT_DRAW_COUNT];
    DynEntityClient *dynEntClientList[DYNENT_DRAW_COUNT];
    DynEntityServer *dynEntServerList[DYNENT_DRAW_COUNT];
    DynEntityColl *dynEntCollList[DYNENT_COLL_COUNT];
    int32_t constraintCount;
    DynEntityPhysConstraint *constraints;
    uint32_t checksum;
};

} // namespace qos
