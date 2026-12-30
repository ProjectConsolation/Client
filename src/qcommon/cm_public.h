#pragma once

// The collision map: loading, queries and traces against the world, its sub models and its static models.
// Entities are in cm_world.h.

#include "qcommon/state_structs.h" // ENTITYNUM_NONE, ENTITYNUM_WORLD
#include "cm_surfaceflags.h"
#include "database/zone/load_world.h"

namespace qos
{


enum TraceHitType : int32_t
{
    TRACE_HITTYPE_NONE = 0,
    TRACE_HITTYPE_ENTITY = 1, // hitId is an entity number, ENTITYNUM_WORLD for the map and its static models
    TRACE_HITTYPE_DYNENT_MODEL = 2,
    TRACE_HITTYPE_DYNENT_BRUSH = 3,
};

struct trace_t
{
    float fraction;
    float normal[3];
    uint32_t surfaceFlags;
    uint32_t contents;
    const char *material; // the name in a dmaterial_t
    TraceHitType hitType;
    uint16_t hitId;
    uint16_t modelIndex; // of the hit animated model
    uint16_t partName;   // its bone, a script string
    uint16_t partGroup;  // its hit location
    bool allsolid;       // the end is in solid too
    bool startsolid;
    bool walkable;
};

struct CMHooks
{
    // Must not return. Without it a problem ends the program.
    void (*error)(const char *text) = nullptr;
    void (*dprint)(int32_t channel, const char *text) = nullptr;
};
void CM_SetHooks(const CMHooks &hooks);

// The loaded map, null before the first CM_LoadMap. The DLL has it at 0x1080DB68.
extern clipMap_t *cm;

// A model handle is the number of a sub model (0 is the whole map) or this one: a box, kept for each thread.
constexpr uint32_t CAPSULE_MODEL_HANDLE = 4095;

// ---- cm_load.cpp ----

// name is the asset's: maps/mp/<map>.d3dbsp. No other thread may trace meanwhile.
void CM_LoadMap(const char *name, uint32_t *checksum);
void CM_Shutdown();
void CM_Unload(); // an error while the map is in use
int32_t CM_LeafCluster(int32_t leafnum);
const char *CM_EntityString(); // of the map
cmodel_t *CM_ClipHandleToModel(uint32_t model);
void CM_ModelBounds(uint32_t model, float *mins, float *maxs);
uint32_t CM_ContentsOfModel(uint32_t model);
uint32_t CM_ModelSurfaceFlags(uint32_t model);
// Sets the calling thread's box. It is traced as a capsule: a box is too when it stands upright.
uint32_t CM_TempBoxModel(const float *mins, const float *maxs, uint32_t contents);

// ---- cm_test.cpp ----

int32_t CM_PointLeafnum(const float *point);
// lastLeaf: the last leaf with a cluster. Returns the count, at most listsize.
int32_t CM_BoxLeafnums(const float *mins, const float *maxs, uint16_t *list, int32_t listsize, int32_t *lastLeaf);
// Only brushes have contents; a point in a triangle mesh is never inside.
uint32_t CM_PointContents(const float *point, uint32_t model);
uint32_t CM_TransformedPointContents(const float *point, uint32_t model, const float *origin, const float *angles);
const uint8_t *CM_ClusterPVS(int32_t cluster);
// Edge 0 is between the vertices 1 and 2 of the triangle, edge 1 between 0 and 2, edge 2 between 0 and 1.
bool CM_IsEdgeWalkable(int32_t triIndex, int32_t edgeIndex);

// ---- cm_trace.cpp ----

// A box is traced as an upright capsule against everything but the axial planes of a brush.
// Nothing is hit when it is wider than high.
void CM_BoxTrace(trace_t *results, const float *start, const float *end, const float *mins, const float *maxs,
    uint32_t model, uint32_t brushmask);
// These two only change results when they hit something nearer than results->fraction.
void CM_Trace(trace_t *results, const float *start, const float *end, const float *mins, const float *maxs,
    uint32_t model, uint32_t brushmask);
void CM_TransformedBoxTrace(trace_t *results, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t model, uint32_t brushmask, const float *origin, const float *angles);
void CM_TransformedBoxTraceRotated(trace_t *results, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t model, uint32_t brushmask, const float *origin, const float axis[3][3]);
// The same with clean results first.
void CM_TransformedBoxTraceExternal(trace_t *results, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t model, uint32_t brushmask, const float *origin, const float *angles);

// 0: nothing in between. Otherwise what was hit: the brush number + 1, the brush count + the number of the
// aabb tree + 1, or -1 for the box model. A hit brush, given as oldHitNum, is tried first the next time.
int32_t CM_BoxSightTrace(int32_t oldHitNum, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t model, uint32_t brushmask);
int32_t CM_TransformedBoxSightTrace(int32_t oldHitNum, const float *start, const float *end, const float *mins,
    const float *maxs, uint32_t model, uint32_t brushmask, const float *origin, const float *angles);

int32_t Trace_GetEntityHitId(const trace_t *trace);
int32_t Trace_GetDynEntHitId(const trace_t *trace, DynEntityDrawType *drawType); // DYNENT_NONE: none

// ---- cm_staticmodel.cpp ----

void CM_TraceStaticModel(const cStaticModel_t *model, trace_t *trace, const float *start, const float *end,
    uint32_t contentmask);
bool CM_TraceStaticModelComplete(const cStaticModel_t *model, const float *start, const float *end,
    uint32_t contentmask); // true: nothing hit

} // namespace qos
