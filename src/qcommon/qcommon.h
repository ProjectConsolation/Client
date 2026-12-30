#pragma once
#include <string>
#include <cstdint>
#include <iostream>
#include <format>

#include "../universal/q_shared.h"
#include <universal/com_math.h>

typedef enum
{
    SE_NONE = 0x0,
    SE_KEY = 0x1,
    SE_CHAR = 0x2,
    SE_CONSOLE = 0x3,
} sysEventType_t;

enum SphereEdgeTraceResult : __int32
{
    SPHERE_HITS_EDGE = 0x0,
    SPHERE_MISSES_EDGE = 0x1,
    SPHERE_MAY_HIT_V0 = 0x2,
    SPHERE_MAY_HIT_V1 = 0x3,
};

enum hitLocation_t : int32_t
{
    HITLOC_NONE = 0x0,
    HITLOC_HELMET = 0x1,
    HITLOC_HEAD = 0x2,
    HITLOC_NECK = 0x3,
    HITLOC_TORSO_UPR = 0x4,
    HITLOC_TORSO_LWR = 0x5,
    HITLOC_R_ARM_UPR = 0x6,
    HITLOC_L_ARM_UPR = 0x7,
    HITLOC_R_ARM_LWR = 0x8,
    HITLOC_L_ARM_LWR = 0x9,
    HITLOC_R_HAND = 0xA,
    HITLOC_L_HAND = 0xB,
    HITLOC_R_LEG_UPR = 0xC,
    HITLOC_L_LEG_UPR = 0xD,
    HITLOC_R_LEG_LWR = 0xE,
    HITLOC_L_LEG_LWR = 0xF,
    HITLOC_R_FOOT = 0x10,
    HITLOC_L_FOOT = 0x11,
    HITLOC_GUN = 0x12,
    HITLOC_SHIELD = 0x13,
    HITLOC_NUM = 0x14,
};

enum DemoType : __int32
{
    DEMO_TYPE_NONE = 0x0,
    DEMO_TYPE_CLIENT = 0x1,
    DEMO_TYPE_SERVER = 0x2,
};

extern uint32_t com_errorPrintsCount;

extern int com_errorEntered;

extern int com_consoleLogOpenFailed;

extern const dvar_t *com_dedicated;
extern const dvar_t *com_hiDef;
extern const dvar_t *com_animCheck;
extern const dvar_t *com_developer_script;
extern const dvar_t *dev_timescale;
extern const dvar_t *com_maxfps;

extern const dvar_t *sv_useMapPreloading;
extern const dvar_t *ui_errorMessage;
extern const dvar_t *com_wideScreen;

extern const dvar_t *ui_errorTitle;

extern const dvar_t *sv_paused;
extern const dvar_t *com_fixedtime;

extern const dvar_t *com_logfile;
extern const dvar_t *cl_paused;

extern const dvar_t *version;
extern const dvar_t *com_sv_running;

extern const dvar_t *com_statmon;
extern const dvar_t *com_filter_output;
extern const dvar_t *com_developer;

void Sys_Error(const char *error, ...);

extern int32_t dvar_modifiedFlags;

enum errorParm_t : __int32
{
    ERR_FATAL = 0x0,
    ERR_DROP = 0x1,
    ERR_SERVERDISCONNECT = 0x2,
    ERR_DISCONNECT = 0x3,
    ERR_SCRIPT = 0x4,
    ERR_SCRIPT_DROP = 0x5,
    ERR_LOCALIZATION = 0x6,
    ERR_MAPLOADERRORSUMMARY = 0x7,
};

enum $6ABDC6367E3229B6421BFD1B2626A094 : __int32
{
    CON_CHANNEL_DONT_FILTER = 0,
    CON_CHANNEL_ERROR = 1,
    CON_CHANNEL_GAMENOTIFY = 2,
    CON_CHANNEL_BOLDGAME = 3,
    CON_CHANNEL_SUBTITLE = 4,
    CON_CHANNEL_OBITUARY = 5,
    CON_CHANNEL_LOGFILEONLY = 6,
    CON_CHANNEL_CONSOLEONLY = 7,
    CON_CHANNEL_GFX = 8,
    CON_CHANNEL_SOUND = 9,
    CON_CHANNEL_FILES = 10,
    CON_CHANNEL_DEVGUI = 11,
    CON_CHANNEL_PROFILE = 12,
    CON_CHANNEL_UI = 13,
    CON_CHANNEL_CLIENT = 14,
    CON_CHANNEL_SERVER = 15,
    CON_CHANNEL_SYSTEM = 16,
    CON_CHANNEL_PLAYERWEAP = 17,
    CON_CHANNEL_AI = 18,
    CON_CHANNEL_ANIM = 19,
    CON_CHANNEL_PHYS = 20,
    CON_CHANNEL_FX = 21,
    CON_CHANNEL_LEADERBOARDS = 22,
    CON_CHANNEL_PARSERSCRIPT = 23,
    CON_CHANNEL_SCRIPT = 24,
    CON_CHANNEL_MASSIVE = 25,
    CON_BUILTIN_CHANNEL_COUNT = 26,
};

void QDECL Com_Printf(int channel, const char* fmt, ...);
void QDECL Com_Error(errorParm_t code, const char* fmt, ...);

void __cdecl Com_InitPlayerProfiles(int localClientNum);
void __cdecl Com_PrintMessage(int channel, const char* msg, int error);

void Com_PrintError(int channel, const char* fmt, ...);
void Com_PrintWarning(int channel, const char* fmt, ...);
void __cdecl Com_SetLocalizedErrorMessage(const char* localizedErrorMessage, const char* titleToken);
void __cdecl Com_SetErrorMessage(char* errorMessage);

int __cdecl Com_SafeMode();
void __cdecl Com_StartupVariable(const char* match);
void Com_InitCore(char *commandLine);

void __cdecl Com_SetScriptSettings();

void __cdecl Com_ExecStartupConfigs(int localClientNum, const char* configFile);

void Com_InitDvars();

bool __cdecl Com_LogFileOpen();

void Com_InitHunkMemory();

struct XAnimTree_s *Com_XAnimCreateSmallTree(struct XAnim_s *anims);

enum DvarSetSource : __int32
{
    DVAR_SOURCE_INTERNAL = 0x0,
    DVAR_SOURCE_EXTERNAL = 0x1,
    DVAR_SOURCE_SCRIPT = 0x2,
    DVAR_SOURCE_DEVGUI = 0x3,
};

int __cdecl Dvar_Command();
void __cdecl Dvar_Toggle_f();
void __cdecl Dvar_TogglePrint_f();
void __cdecl Dvar_Set_f();
void __cdecl Dvar_SetU_f();
void __cdecl Dvar_SetS_f();
void __cdecl Dvar_SetA_f();
void __cdecl Dvar_SetFromDvar_f();
void __cdecl Dvar_Reset_f();

void __cdecl Dvar_List_f();
void __cdecl Dvar_Dump_f();

void __cdecl Dvar_SetFromLocalizedStr_f();
void __cdecl Dvar_SetToTime_f();

void __cdecl Dvar_ForEach(void(__cdecl *callback)(const dvar_s *, void *), void *userData);

void __cdecl Dvar_SetInAutoExec(bool inAutoExec);
char __cdecl Dvar_IsValidName(const char *dvarName);

const char *__cdecl Dvar_IndexStringToEnumString(const dvar_s *dvar, const char *indexString);
const char *__cdecl Dvar_DisplayableValue(const dvar_s *dvar);
const char *__cdecl Dvar_ValueToString(const dvar_s *dvar, DvarValue value);
const char *__cdecl Dvar_DisplayableResetValue(const dvar_s *dvar);
const char *__cdecl Dvar_DisplayableLatchedValue(const dvar_s *dvar);
bool __cdecl Dvar_ValueInDomain(uint8_t type, DvarValue value, DvarLimits domain);

void __cdecl Dvar_PrintDomain(uint8_t type, DvarLimits domain);
std::string Dvar_GetDomainText(const dvar_s *dvar);

// What the Client mod registers other than the stock game (its Dvar_RegisterNew hook). Counts for what is registered, too.
struct DvarOverride
{
    const char *name;
    const char *value;   // null: the stock default
    bool hasLimits;
    float min, max;
    uint32_t addFlags, removeFlags;
    const char *const *names; // of an enum, ends with null
};
void Dvar_AddOverride(const DvarOverride &change);

bool __cdecl Dvar_HasLatchedValue(const dvar_s *dvar);
const dvar_s *__cdecl Dvar_FindVar(const char *dvarName);
void __cdecl Dvar_ClearModified(dvar_s *dvar);

const char *__cdecl Dvar_GetVariantString(const char *dvarName);
const char *__cdecl Dvar_GetVariantStringWithDefault(const char *dvarName, const char *defaultValue);

void __cdecl Dvar_SetVariant(dvar_s *dvar, DvarValue value, DvarSetSource source);

void __cdecl Dvar_ReinterpretDvar(
    dvar_s *dvar,
    const char *dvarName,
    uint8_t type,
    uint32_t flags,
    DvarValue value,
    DvarLimits domain);
const dvar_s *__cdecl Dvar_RegisterNew(
    const char *dvarName,
    uint8_t type,
    uint32_t flags,
    DvarValue value,
    DvarLimits domain,
    const char *description);
void __cdecl Dvar_Reregister(
    dvar_s *dvar,
    const char *dvarName,
    uint8_t type,
    uint32_t flags,
    DvarValue resetValue,
    DvarLimits domain,
    const char *description);
const dvar_s *__cdecl Dvar_RegisterBool(
    const char *dvarName,
    bool value,
    uint32_t flags,
    const char *description);
const dvar_s *__cdecl Dvar_RegisterVariant(
    const char *dvarName,
    uint8_t type,
    uint32_t flags,
    DvarValue value,
    DvarLimits domain,
    const char *description);
void __cdecl Dvar_MakeExplicitType(
    dvar_s *dvar,
    const char *dvarName,
    uint8_t type,
    uint32_t flags,
    DvarValue resetValue,
    DvarLimits domain);
const dvar_t *__cdecl Dvar_RegisterInt(
    const char *dvarName,
    int value,
    int min,
    int max,
    uint32_t flags,
    const char *description);
const dvar_s *__cdecl Dvar_RegisterFloat(
    const char *dvarName,
    float value,
    float min,
    float max,
    uint32_t flags,
    const char *description);
const dvar_s *__cdecl Dvar_RegisterVec2(
    const char *dvarName,
    float x,
    float y,
    float min,
    float max,
    uint32_t flags,
    const char *description);

const dvar_s *__cdecl Dvar_RegisterVec3(
    const char *dvarName,
    float x,
    float y,
    float z,
    float min,
    float max,
    uint32_t flags,
    const char *description);
const dvar_s *__cdecl Dvar_RegisterVec4(
    const char *dvarName,
    float x,
    float y,
    float z,
    float w,
    float minimum,
    float maximum,
    uint32_t flags,
    const char *description);
const dvar_s *__cdecl Dvar_RegisterString(
    const char *dvarName,
    const char *value,
    uint32_t flags,
    const char *description);
const dvar_s *__cdecl Dvar_RegisterEnum(
    const char *dvarName,
    const char **valueList,
    int defaultIndex,
    uint32_t flags,
    const char *description);

inline const dvar_s *Dvar_RegisterInt(const char *dvarName, int value, DvarLimits domain, uint32_t flags, const char *description)
{
    return Dvar_RegisterInt(dvarName, value, domain.integer.min, domain.integer.max, flags, description);
}
inline const dvar_s *Dvar_RegisterFloat(const char *dvarName, float value, DvarLimits domain, uint32_t flags, const char *description)
{
    return Dvar_RegisterFloat(dvarName, value, domain.value.min, domain.value.max, flags, description);
}
inline const dvar_s *Dvar_RegisterVec2(const char *dvarName, float x, float y, DvarLimits domain, uint32_t flags, const char *description)
{
    return Dvar_RegisterVec2(dvarName, x, y, domain.vector.min, domain.vector.max, flags, description);
}
inline const dvar_s *Dvar_RegisterVec3(const char *dvarName, float x, float y, float z, DvarLimits domain, uint32_t flags, const char *description)
{
    return Dvar_RegisterVec3(dvarName, x, y, z, domain.vector.min, domain.vector.max, flags, description);
}
inline const dvar_s *Dvar_RegisterVec4(const char *dvarName, float x, float y, float z, float w, DvarLimits domain, uint32_t flags, const char *description)
{
    return Dvar_RegisterVec4(dvarName, x, y, z, w, domain.vector.min, domain.vector.max, flags, description);
}

const dvar_s *__cdecl Dvar_RegisterColor(
    const char *dvarName,
    float r,
    float g,
    float b,
    float a,
    uint32_t flags,
    const char *description);
void __cdecl Dvar_SetBoolFromSource(dvar_s *dvar, bool value, DvarSetSource source);
void __cdecl Dvar_SetIntFromSource(dvar_s *dvar, int value, DvarSetSource source);
void __cdecl Dvar_SetFloatFromSource(dvar_s *dvar, float value, DvarSetSource source);
void __cdecl Dvar_SetVec2FromSource(dvar_s *dvar, float x, float y, DvarSetSource source);
void __cdecl Dvar_SetVec3FromSource(dvar_s *dvar, float x, float y, float z, DvarSetSource source);
void __cdecl Dvar_SetVec4FromSource(dvar_s *dvar, float x, float y, float z, float w, DvarSetSource source);
void __cdecl Dvar_SetColorFromSource(dvar_s *dvar, float r, float g, float b, float a, DvarSetSource source);
void __cdecl Dvar_SetBool(dvar_s *dvar, bool value);
inline void Dvar_SetBool(const dvar_s *dvar, bool value)
{
    Dvar_SetBool((dvar_s *)dvar, value);
}
void __cdecl Dvar_SetInt(dvar_s *dvar, int value);
inline void __cdecl Dvar_SetInt(const dvar_s *dvar, int value)
{
    Dvar_SetInt((dvar_s *)dvar, value);
}
void __cdecl Dvar_SetFloat(dvar_s *dvar, float value);
inline void Dvar_SetFloat(const dvar_s *dvar, float value)
{
    Dvar_SetFloat((dvar_s *)dvar, value);
}

void __cdecl Dvar_SetString(dvar_s *dvar, char *value);
inline void Dvar_SetString(const dvar_s *dvar, char* value)
{
    Dvar_SetString((dvar_s *)dvar, value);
}
inline void Dvar_SetString(const dvar_s *dvar, const char *value)
{
    Dvar_SetString((dvar_s *)dvar, (char *)value);
}

void __cdecl Dvar_SetBoolByName(const char *dvarName, bool value);

void __cdecl Dvar_SetFloatByName(const char *dvarName, float value);

const dvar_s *__cdecl Dvar_SetFromStringByNameFromSource(const char *dvarName, const char *string, DvarSetSource source);
void __cdecl Dvar_SetFromStringByName(const char *dvarName, const char *string);
void __cdecl Dvar_SetCommand(const char *dvarName, char *string);

void __cdecl Dvar_AddFlags(dvar_s *dvar, int flags);
inline void __cdecl Dvar_AddFlags(const dvar_s *dvar, int flags)
{
    Dvar_AddFlags((dvar_s *)dvar, flags);
}

void __cdecl Dvar_Reset(dvar_s *dvar, DvarSetSource setSource);
inline void Dvar_Reset(const dvar_s *dvar, DvarSetSource src)
{
    Dvar_Reset((dvar_s *)dvar, src);
}
void __cdecl Dvar_Init();

char __cdecl Dvar_AnyLatchedValues();

void __cdecl Dvar_Toggle_f();
void __cdecl Dvar_TogglePrint_f();
void __cdecl Dvar_Set_f();
void __cdecl Dvar_SetU_f();
void __cdecl Dvar_SetS_f();
void __cdecl Dvar_SetA_f();
void __cdecl Dvar_SetFromDvar_f();
void __cdecl Dvar_Reset_f();

void __cdecl Dvar_List_f();
void __cdecl Com_DvarDump(int channel, const char *match);
void __cdecl Dvar_Dump_f();

void __cdecl Dvar_AddCommands();
void __cdecl Dvar_SetFromLocalizedStr_f();
void __cdecl Dvar_SetToTime_f();

extern char info1[1024];
extern char info2[8192];

#define RoundUp(N, M) ((N) + ((uint32_t)(M)) - (((uint32_t)(N)) % ((uint32_t)(M))))
#define RoundDown(N, M) ((N) - (((uint32_t)(N)) % ((uint32_t)(M))))

struct XAnimTree_s;

#define CAPSULE_SIZE_EPSILON 0.01f

struct TraceExtents
{

    TraceExtents()
    {
        memset(this, 0, sizeof(*this));
    }
    float midPoint[3];
    float halfDelta[3];
    float halfDeltaAbs[3];
    float invDeltaAbs[3];
    float start[3];
    float end[3];
};

struct CM_WorldTraceCallbacks
{
    bool(__cdecl *isGlassSolid)(int32_t);
};

struct traceWork_t
{
    TraceExtents extents;
    float delta[3];
    float deltaLen;
    float deltaLenSq;
    float delta2DLen;
    float delta2DLenSq;
    float size[3];
    Bounds bounds;
    int contents;
    bool isPoint;
    bool axialCullOnly;
    const struct ClipInfo *clipInfo;
    float radius;
    float offset[3];
    float radiusOffset[3];
    float boundingRadius;
    TraceThreadInfo threadInfo;
    CM_WorldTraceCallbacks *callbacks;
    bool isAxisStill[3];
};

struct cLeafBrushNode_s;
struct cLeaf_t;
struct cmodel_t;

enum DynEntityDrawType : __int32
{
    DYNENT_DRAW_MODEL = 0x0,
    DYNENT_DRAW_BRUSH = 0x1,
    DYNENT_DRAW_COUNT = 0x2,
};

void __cdecl CM_TraceCapsuleThroughTriangle(
    const traceWork_t *tw,
    int triIndex,
    const uint16_t *indices,
    const float (*verts)[3],
    trace_t *trace);

bool __cdecl CM_DoesCapsuleIntersectTriangle(
    const float *start,
    const float *end,
    float radiusSq,
    const uint16_t *indices,
    const float (*verts)[3]);

struct MapEnts *CMod_LoadEntityString();

#define BOXSIDE_FRONT 1
#define BOXSIDE_BACK 2
#define BOXSIDE_BOTH 3

struct cLeaf_t
{
    uint16_t firstCollAabbIndex;
    uint16_t collAabbCount;
    int brushContents;
    int terrainContents;
    Bounds bounds;
    int leafBrushNode;
};
static_assert(sizeof(cLeaf_t) == 0x28);

struct TriggerModel
{
    int contents;
    uint16_t hullCount;
    uint16_t firstHull;
};
static_assert(sizeof(TriggerModel) == 0x8);

struct TriggerHull
{
    Bounds bounds;
    int contents;
    uint16_t slabCount;
    uint16_t firstSlab;
};
static_assert(sizeof(TriggerHull) == 0x20);

struct TriggerSlab
{
    float dir[3];
    float midPoint;
    float halfSize;
};
static_assert(sizeof(TriggerSlab) == 0x14);

struct MapTriggers
{
    uint32_t count;
    TriggerModel *models;
    uint32_t hullCount;
    TriggerHull *hulls;
    uint32_t slabCount;
    TriggerSlab *slabs;
};
static_assert(sizeof(MapTriggers) == 0x30);

struct ClipInfo
{
    int32_t planeCount;
    struct cplane_s *planes;
    uint32_t numMaterials;
    struct ClipMaterial *materials;
    uint32_t numBrushSides;
    struct cbrushside_t *brushsides;
    uint32_t numBrushEdges;
    uint8_t *brushEdges;
    uint32_t leafbrushNodesCount;
    struct cLeafBrushNode_s *leafbrushNodes;
    uint32_t numLeafBrushes;
    uint16_t *leafbrushes;
    uint16_t numBrushes;
    struct cbrush_t *brushes;
    Bounds *brushBounds;
    int *brushContents;
};
static_assert(sizeof(ClipInfo) == 0x80);

struct cmodel_t
{
    Bounds bounds;
    float radius;
    ClipInfo *info;
    cLeaf_t leaf;
};
static_assert(sizeof(cmodel_t) == 0x50);

struct clipMap_t
{
    const char *name;
    int32_t isInUse;
    ClipInfo info;
    ClipInfo *pInfo;
    uint32_t numStaticModels;
    struct cStaticModel_s *staticModelList;
    uint32_t numNodes;
    struct cNode_t *nodes;
    uint32_t numLeafs;
    struct cLeaf_t *leafs;
    uint32_t vertCount;
    float (*verts)[3];
    int32_t triCount;
    uint16_t *triIndices;
    uint8_t *triEdgeIsWalkable;
    int32_t borderCount;
    struct CollisionBorder *borders;
    int32_t partitionCount;
    struct CollisionPartition *partitions;
    int32_t aabbTreeCount;
    struct CollisionAabbTree *aabbTrees;
    uint32_t numSubModels;
    struct cmodel_t *cmodels;
    struct MapEnts *mapEnts;
    struct Stage *stages;
    uint8_t stageCount;
    MapTriggers stageTrigger;
    uint16_t smodelNodeCount;
    struct SModelAabbNode *smodelNodes;
    uint16_t dynEntCount[2];
    struct DynEntityDef *dynEntDefList[2];
    struct DynEntityPose *dynEntPoseList[2];
    struct DynEntityClient *dynEntClientList[2];
    struct DynEntityColl *dynEntCollList[2];
    uint32_t checksum;
};
static_assert(sizeof(clipMap_t) == 0x1D8);

enum MapProfileTrackedValue : __int32
{
    MAP_PROFILE_FILE_OPEN = 0x0,
    MAP_PROFILE_FILE_SEEK = 0x1,
    MAP_PROFILE_FILE_READ = 0x2,
    MAP_PROFILE_VALUE_MAX = 0x3,
};

void __cdecl ProfLoad_Begin(const char *label);
void __cdecl ProfLoad_End();

#define FloatAsInt(f) (*(int*)&(f))

#define qmemcpy memcpy

inline bool IsPowerOf2(int num)
{
    return (num & (num - 1)) == 0;
}

#include <xmmintrin.h>
#include <intrin.h>

#include "universal/snap_float.h"

