#pragma once

// Models, their collision and physics data, destructibles and animations.
// Offsets in comments are those of the 32-bit struct.

#include "zone_assets.h"

#include <cstddef>

namespace qos
{

// ---- xmodelpieces ----

struct XModelPieceDisk
{
    DiskPtr model;
    float offset[3];
};
static_assert(sizeof(XModelPieceDisk) == 16);

struct XModelPiece
{
    XModel *model;
    float offset[3];
};

struct XModelPiecesDisk
{
    DiskPtr name;
    int32_t numpieces;
    DiskPtr pieces;
};
static_assert(sizeof(XModelPiecesDisk) == 12);

struct XModelPieces
{
    const char *name;
    int32_t numpieces;
    XModelPiece *pieces;
};

// ---- physpreset ----

struct PhysPresetDisk
{
    DiskPtr name;
    int32_t type;
    float mass;
    float bounce;
    float friction;
    float bulletForceScale;
    float explosiveForceScale;
    DiskPtr sndAliasPrefix;
    float piecesSpreadFraction;
    float piecesUpwardVelocity;
    int32_t tempDefaultToCylinder; // 0 in every stock preset
    int32_t canFloat;              // negative: taken from the surface type
};
static_assert(sizeof(PhysPresetDisk) == 48);

struct PhysPreset
{
    const char *name;
    int32_t type;
    float mass;
    float bounce;
    float friction;
    float bulletForceScale;
    float explosiveForceScale;
    const char *sndAliasPrefix;
    float piecesSpreadFraction;
    float piecesUpwardVelocity;
    int32_t tempDefaultToCylinder;
    int32_t canFloat;
};

// ---- physconstraints ----

enum ConstraintType : int32_t
{
    CONSTRAINT_NONE = 0,
    CONSTRAINT_POINT = 1,
    CONSTRAINT_DISTANCE = 2,
    CONSTRAINT_HINGE = 3,
    CONSTRAINT_JOINT = 4,
    CONSTRAINT_ACTUATOR = 5,
    CONSTRAINT_FAKE_SHAKE = 6,
    CONSTRAINT_LAUNCH = 7,
};

constexpr int32_t MAX_PHYS_CONSTRAINTS = 16;

struct PhysConstraintDisk
{
    int32_t type; // ConstraintType
    DiskPtr target_bone1;
    DiskPtr target_bone2;
    float offset[3];
    int32_t timeout;    // 0x18, seconds; 0 is never
    int32_t min_health; // the constraint exists while min_health < health <= max_health
    int32_t max_health;
    float damp;       // 0x24
    float power;      // 0x28, launch speed of CONSTRAINT_LAUNCH
    float scale[3];   // 0x2C, shake scale, or the pitch and yaw of CONSTRAINT_LAUNCH
    float spin_scale; // 0x38
    int32_t minAngle; // 0x3C, degrees
    int32_t maxAngle;
};
static_assert(sizeof(PhysConstraintDisk) == 68);

struct PhysConstraint
{
    ConstraintType type;
    const char *target_bone1; // a bone name or "parent"
    const char *target_bone2;
    float offset[3];
    int32_t timeout;
    int32_t min_health;
    int32_t max_health;
    float damp;
    float power;
    float scale[3];
    float spin_scale;
    int32_t minAngle;
    int32_t maxAngle;
};

struct PhysConstraintsDisk
{
    DiskPtr name;
    int32_t count;
    PhysConstraintDisk data[MAX_PHYS_CONSTRAINTS];
};
static_assert(sizeof(PhysConstraintsDisk) == 1096);

struct PhysConstraints
{
    const char *name;
    int32_t count;
    PhysConstraint data[MAX_PHYS_CONSTRAINTS];
};

// ---- destructibledef ----

constexpr int32_t MAX_DESTRUCTIBLE_MODELS = 5;

struct DestructibleModelDisk
{
    DiskPtr model;
    float breakHealth;
    DiskPtr breakEffect;
    DiskPtr breakSound;
    DiskPtr breakNotify;
    DiskPtr spawnModel[3];
};
static_assert(sizeof(DestructibleModelDisk) == 32);

// One damage state of a piece. Sounds are kept as names, the DLL looks them up while loading.
struct DestructibleModel
{
    XModel *model;     // null ends the list
    float breakHealth; // shown while health >= breakHealth * the health of the piece
    FxEffectDef *breakEffect;
    const char *breakSound;
    const char *breakNotify;
    XModel *spawnModel[3];
};

struct DestructiblePieceDisk
{
    DestructibleModelDisk models[MAX_DESTRUCTIBLE_MODELS];
    DiskPtr parentBoneName; // 0xA0
    uint16_t parentBone;
    uint8_t parentPiece;
    uint8_t pad_A7;
    float parentDamagePercent; // 0xA8
    float bulletDamageScale;
    float explosiveDamageScale;
    DiskPtr physConstraints; // 0xB4
    int32_t health;
    DiskPtr unknown_BC; // an effect
    DiskPtr unknown_C0; // a sound
};
static_assert(sizeof(DestructiblePieceDisk) == 196);
static_assert(offsetof(DestructiblePieceDisk, physConstraints) == 0xB4);

struct DestructiblePiece
{
    DestructibleModel models[MAX_DESTRUCTIBLE_MODELS];
    const char *parentBoneName; // null: the root bone
    uint16_t parentBone;        // script string, set from parentBoneName by the client
    uint8_t parentPiece;        // 0xFF: none
    uint8_t pad_A7;
    float parentDamagePercent;
    float bulletDamageScale;
    float explosiveDamageScale;
    PhysConstraints *physConstraints;
    int32_t health;
    FxEffectDef *unknown_BC; // null in the stock files that were looked at
    const char *unknown_C0;  // the same
};

struct DestructibleDefDisk
{
    DiskPtr name;
    int32_t unknown_04; // 32 in every definition of the single player zones; no use found
    int32_t numPieces;
    DiskPtr pieces;
};
static_assert(sizeof(DestructibleDefDisk) == 16);

struct DestructibleDef
{
    const char *name;
    int32_t unknown_04;
    int32_t numPieces;
    DestructiblePiece *pieces;
};

// ---- xanim ----

struct XAnimNotifyInfo
{
    uint16_t name; // script string
    uint16_t pad_02;
    float time; // 0 to 1
};
static_assert(sizeof(XAnimNotifyInfo) == 8);

// 8-bit when numframes is below 256.
union XAnimIndices
{
    uint8_t *_1;
    uint16_t *_2;
    void *data;
};

// size + 1 entries follow the struct; the arrays are longer than declared.
union XAnimDynamicIndices
{
    uint8_t _1[1];
    uint16_t _2[1];
};

union XAnimDynamicFrames
{
    uint8_t (*_1)[3];  // smallTrans
    uint16_t (*_2)[3];
};

struct XAnimPartTransDisk
{
    uint16_t size;
    uint8_t smallTrans;
    uint8_t pad_03;
};
static_assert(sizeof(XAnimPartTransDisk) == 4);

struct XAnimPartTransFramesDisk
{
    float mins[3];
    float size[3];
    DiskPtr frames;
};
static_assert(sizeof(XAnimPartTransFramesDisk) == 28);

struct XAnimPartTransFrames
{
    float mins[3];
    float size[3];
    XAnimDynamicFrames frames;
    XAnimDynamicIndices indices;
};

union XAnimPartTransData
{
    XAnimPartTransFrames frames; // size != 0
    float frame0[3];             // size == 0
};

struct XAnimPartTrans
{
    uint16_t size; // number of frames - 1
    uint8_t smallTrans;
    uint8_t pad_03;
    XAnimPartTransData u;
};

struct XAnimDeltaPartQuatDisk
{
    uint16_t size;
    uint16_t pad_02;
};
static_assert(sizeof(XAnimDeltaPartQuatDisk) == 4);

struct XAnimDeltaPartQuatDataFrames
{
    int16_t (*frames)[2];
    XAnimDynamicIndices indices;
};

union XAnimDeltaPartQuatData
{
    XAnimDeltaPartQuatDataFrames frames; // size != 0
    int16_t frame0[2];                   // size == 0
};

struct XAnimDeltaPartQuat
{
    uint16_t size; // number of frames - 1
    uint16_t pad_02;
    XAnimDeltaPartQuatData u;
};

struct XAnimDeltaPartDisk
{
    DiskPtr trans;
    DiskPtr quat;
};
static_assert(sizeof(XAnimDeltaPartDisk) == 8);

struct XAnimDeltaPart
{
    XAnimPartTrans *trans;
    XAnimDeltaPartQuat *quat;
};

struct XAnimPartsDisk
{
    DiskPtr name;
    DiskPtr unknown_04; // a string; null in every stock zone
    uint16_t dataByteCount; // 0x08
    uint16_t dataShortCount;
    uint16_t dataIntCount;
    uint16_t randomDataByteCount;
    uint16_t randomDataIntCount; // 0x10
    uint16_t numframes;
    uint8_t bLoop;
    uint8_t bDelta;
    uint8_t boneCount[10]; // 0x16, by part type; the last one counts all bones
    uint8_t notifyCount;   // 0x20
    uint8_t assetType;
    uint8_t isDefault;
    uint8_t pad_23;
    uint32_t randomDataShortCount; // 0x24
    uint32_t indexCount;
    float framerate;
    float frequency;
    DiskPtr names; // 0x34
    DiskPtr dataByte;
    DiskPtr dataShort;
    DiskPtr dataInt;
    DiskPtr randomDataShort; // 0x44
    DiskPtr randomDataByte;
    DiskPtr randomDataInt;
    DiskPtr indices;
    DiskPtr notify; // 0x54
    DiskPtr deltaPart;
};
static_assert(sizeof(XAnimPartsDisk) == 92);
static_assert(offsetof(XAnimPartsDisk, names) == 0x34);

constexpr int32_t PART_TYPE_ALL = 9;

struct XAnimParts
{
    const char *name;
    const char *unknown_04;
    uint16_t dataByteCount;
    uint16_t dataShortCount;
    uint16_t dataIntCount;
    uint16_t randomDataByteCount;
    uint16_t randomDataIntCount;
    uint16_t numframes;
    bool bLoop;
    bool bDelta;
    uint8_t boneCount[10];
    uint8_t notifyCount;
    uint8_t assetType;
    bool isDefault;
    uint8_t pad_23;
    uint32_t randomDataShortCount;
    uint32_t indexCount;
    float framerate;
    float frequency; // framerate / numframes
    uint16_t *names; // script strings
    uint8_t *dataByte;
    int16_t *dataShort;
    int32_t *dataInt;
    int16_t *randomDataShort;
    uint8_t *randomDataByte;
    int32_t *randomDataInt;
    XAnimIndices indices;
    XAnimNotifyInfo *notify;
    XAnimDeltaPart *deltaPart;
};

// ---- brushes and physics geometry ----

struct cplane_s
{
    float normal[3];
    float dist;
    uint8_t type;
    uint8_t signbits;
    uint8_t pad[2];
};
static_assert(sizeof(cplane_s) == 20);

struct cbrushside_tDisk
{
    DiskPtr plane;
    uint32_t materialNum;
    int16_t firstAdjacentSideOffset;
    uint8_t edgeCount;
    uint8_t pad_0B;
};
static_assert(sizeof(cbrushside_tDisk) == 12);

struct cbrushside_t
{
    cplane_s *plane;
    uint32_t materialNum;
    int16_t firstAdjacentSideOffset;
    uint8_t edgeCount;
    uint8_t pad_0B;
};

struct BrushWrapperDisk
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
    int32_t totalEdgeCount;
    DiskPtr planes;
    uint32_t unknown_58[2]; // 0 in the stock files
};
static_assert(sizeof(BrushWrapperDisk) == 96);
static_assert(offsetof(BrushWrapperDisk, numverts) == 0x48);

struct BrushWrapper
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
    int32_t totalEdgeCount;
    cplane_s *planes; // numsides
    uint32_t unknown_58[2];
};

struct PhysGeomInfoDisk
{
    DiskPtr brush;
    int32_t type;
    float orientation[3][3];
    float offset[3];
    float halfLengths[3];
};
static_assert(sizeof(PhysGeomInfoDisk) == 68);

struct PhysGeomInfo
{
    BrushWrapper *brush; // when set, the rest is not used
    int32_t type;        // 1 is a box, any other value a cylinder
    float orientation[3][3];
    float offset[3];
    float halfLengths[3];
};

struct PhysGeomListDisk
{
    uint32_t count;
    DiskPtr geoms;
    float centerOfMass[3];
};
static_assert(sizeof(PhysGeomListDisk) == 20);

struct PhysGeomList
{
    uint32_t count;
    PhysGeomInfo *geoms;
    float centerOfMass[3];
};

// ---- xmodel ----

struct DObjAnimMat
{
    float quat[4];
    float trans[3];
    float transWeight;
};
static_assert(sizeof(DObjAnimMat) == 32);

// The first vertex stream of a model surface.
struct GfxPackedVertex
{
    float xyz[3];
    float binormalSign;
    uint8_t color[4];
    uint32_t unknown_14; // not in the vertex declaration; 0 to 3
    float texCoord[2];
    uint8_t normal[4];
    uint8_t tangent[4];
};
static_assert(sizeof(GfxPackedVertex) == 40);

// The second vertex stream, only on some models (such as plants).
struct GfxPackedVertex1
{
    float texCoord1[4];
};
static_assert(sizeof(GfxPackedVertex1) == 16);

struct XRigidVertList
{
    uint16_t boneOffset; // bone index * 64
    uint16_t vertCount;
    uint16_t triOffset;
    uint16_t triCount;
};
static_assert(sizeof(XRigidVertList) == 8);

struct XSurfaceVertexInfoDisk
{
    int16_t vertCount[4];
    DiskPtr vertsBlend;
    DiskPtr tensionData;
};
static_assert(sizeof(XSurfaceVertexInfoDisk) == 16);

struct XSurfaceVertexInfo
{
    int16_t vertCount[4]; // vertices with 1, 2, 3 and 4 bones
    uint16_t *vertsBlend; // 1, 3, 5 or 7 values for each vertex
    float *tensionData;   // 12 for each vertex; null in the stock files that were looked at
};

struct XSurfaceDisk
{
    uint8_t tileMode;
    uint8_t deformed;
    uint16_t vertCount;
    uint16_t triCount;
    uint16_t unknown_06; // 0 in the stock files
    DiskPtr triIndices;
    XSurfaceVertexInfoDisk vertInfo; // 0x0C
    DiskPtr verts0;
    uint32_t vb0;
    DiskPtr verts1; // 0x24
    uint32_t vb1;
    int32_t vertListCount;
    DiskPtr vertList; // 0x30
    uint32_t indexBuffer;
    uint32_t partBits[6]; // 0x38
};
static_assert(sizeof(XSurfaceDisk) == 80);
static_assert(offsetof(XSurfaceDisk, partBits) == 0x38);

struct XSurface
{
    uint8_t tileMode;
    bool deformed; // skinned by vertInfo; otherwise by vertList
    uint16_t vertCount;
    uint16_t triCount;
    uint16_t unknown_06;
    uint16_t *triIndices; // 3 * triCount
    XSurfaceVertexInfo vertInfo;
    GfxPackedVertex *verts0;
    void *vb0; // the buffers are made by the renderer, from verts0, verts1 and triIndices
    GfxPackedVertex1 *verts1;
    void *vb1;
    int32_t vertListCount;
    XRigidVertList *vertList;
    void *indexBuffer;
    uint32_t partBits[6]; // bone 0 is the highest bit of the first value
};

struct XModelLodInfo
{
    float dist;
    uint16_t numsurfs;
    uint16_t surfIndex;
    uint32_t partBits[6];
};
static_assert(sizeof(XModelLodInfo) == 32);

struct XModelCollTri_s
{
    float plane[4];
    float svec[4];
    float tvec[4];
};
static_assert(sizeof(XModelCollTri_s) == 48);

struct XModelCollSurf_sDisk
{
    DiskPtr collTris;
    int32_t numCollTris;
    float mins[3];
    float maxs[3];
    int32_t boneIdx;
    int32_t contents;
    int32_t surfFlags;
};
static_assert(sizeof(XModelCollSurf_sDisk) == 44);

struct XModelCollSurf_s
{
    XModelCollTri_s *collTris;
    int32_t numCollTris;
    float mins[3];
    float maxs[3];
    int32_t boneIdx;
    int32_t contents;
    int32_t surfFlags;
};

struct XBoneInfo
{
    float bounds[2][3];
    float offset[3];
    float radiusSquared;
};
static_assert(sizeof(XBoneInfo) == 40);

constexpr int32_t MAX_LODS = 4;

struct XModelDisk
{
    DiskPtr name;
    uint8_t numBones;
    uint8_t numRootBones;
    uint8_t numsurfs;
    uint8_t lodRampType;
    DiskPtr boneNames;
    DiskPtr parentList;
    DiskPtr quats;
    DiskPtr trans;
    DiskPtr partClassification;
    DiskPtr baseMat;
    DiskPtr surfs; // 0x20
    DiskPtr materialHandles;
    XModelLodInfo lodInfo[MAX_LODS]; // 0x28
    DiskPtr collSurfs;               // 0xA8
    int32_t numCollSurfs;
    int32_t contents;
    DiskPtr boneInfo;
    float radius; // 0xB8
    float mins[3];
    float maxs[3];
    int16_t numLods; // 0xD4
    int16_t collLod;
    uint32_t unknown_D8; // 0 in the stock files
    int32_t memUsage;
    uint8_t flags; // 0xE0
    uint8_t unknown_E1[3];
    DiskPtr physPreset;
    DiskPtr physGeoms;
    DiskPtr physConstraints;
};
static_assert(sizeof(XModelDisk) == 240);
static_assert(offsetof(XModelDisk, collSurfs) == 0xA8);
static_assert(offsetof(XModelDisk, numLods) == 0xD4);

struct XModel
{
    const char *name;
    uint8_t numBones;
    uint8_t numRootBones;
    uint8_t numsurfs;
    uint8_t lodRampType;
    uint16_t *boneNames;         // script strings
    uint8_t *parentList;         // numBones - numRootBones; distance back to the parent
    int16_t (*quats)[4];         // numBones - numRootBones
    float (*trans)[3];           // numBones - numRootBones, packed; the zone has 4 floats per bone, the rest is unused
    uint8_t *partClassification; // hit location of each bone
    DObjAnimMat *baseMat;
    XSurface *surfs;
    Material **materialHandles;
    XModelLodInfo lodInfo[MAX_LODS];
    XModelCollSurf_s *collSurfs;
    int32_t numCollSurfs;
    int32_t contents;
    XBoneInfo *boneInfo;
    float radius;
    float mins[3];
    float maxs[3];
    int16_t numLods;
    int16_t collLod; // -1: none
    uint32_t unknown_D8;
    int32_t memUsage;
    uint8_t flags;
    uint8_t unknown_E1[3];
    PhysPreset *physPreset;
    PhysGeomList *physGeoms;
    PhysConstraints *physConstraints;
};

} // namespace qos
