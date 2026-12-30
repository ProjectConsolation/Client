#pragma once

// The sectors of the map: a tree over x and y that finds the static models and the entities near a place.
// What it must know of an entity comes through CMEntityHooks, so it does not depend on the game's structs.

#include "cm_local.h"

namespace qos
{

constexpr int32_t CM_MAX_ENTITIES = 1024;

// The parts of gentity_s that collision uses.
struct CMEntity
{
    uint32_t contents;
    const float *mins;
    const float *maxs;
    const float *absmin;
    const float *absmax;
    const float *origin; // currentOrigin
    const float *angles; // currentAngles; only used for a brush model
    int32_t ownerNum;
    uint32_t brushModel;
    bool isBrushModel; // otherwise it is the box from mins to maxs
    bool isVehicle;    // entity type 15: moving boxes only collide with its brush model
};

// Which entities a point trace leaves out. ENTITYNUM_NONE as baseEntity: none.
struct IgnoreEntParams
{
    int32_t baseEntity;
    int32_t parentEntity;
    bool ignoreSelf;     // baseEntity
    bool ignoreParent;   // parentEntity
    bool ignoreSiblings; // the others that parentEntity owns
    bool ignoreChildren; // those that baseEntity owns
};

struct pointtrace_t
{
    TraceExtents extents;
    const IgnoreEntParams *ignoreEntParams;
    uint32_t contentmask;
    bool locational;            // against the animated model of an entity, not its box
    const uint8_t *priorityMap; // for hit locations; without it a player's bones are not tested
};

struct sightpointtrace_t
{
    TraceExtents extents;
    int32_t passEntityNum[2]; // these and what they own are left out
    uint32_t contentmask;
    bool locational;
    const uint8_t *priorityMap;
};

struct moveclip_t
{
    float mins[3]; // around the middle of the box
    float maxs[3];
    float outerSize[3];
    TraceExtents extents;
    int32_t passEntityNum;
    int32_t passOwnerNum;
    uint32_t contentmask;
};

struct sightclip_t
{
    float mins[3];
    float maxs[3];
    float outerSize[3];
    TraceExtents extents;
    int32_t passEntityNum[2];
    uint32_t contentmask;
};

struct CMEntityHooks
{
    void (*getEntity)(int32_t entnum, CMEntity *entity) = nullptr;
    // For locational traces. false: the entity has no model to test, its box is used.
    bool (*pointTraceToModel)(const pointtrace_t *clip, int32_t entnum, trace_t *trace) = nullptr;
    bool (*pointSightTraceToModel)(const sightpointtrace_t *clip, int32_t entnum, bool *hit) = nullptr;
};
void CM_SetEntityHooks(const CMEntityHooks &hooks);

// Empties the sectors and links the static models of the map. After CM_LoadMap.
void CM_LinkWorld();

// Puts an entity in the sector for absmin to absmax, which can be bigger than its own bounds (for its model).
void CM_LinkEntity(int32_t entnum, const float *absmin, const float *absmax, uint32_t clipHandle);
void CM_UnlinkEntity(int32_t entnum);
uint32_t CM_ClipHandleForEntity(const CMEntity &entity);

// The entities whose bounds touch the box. Triggers: this first, then CM_EntityContact.
int32_t CM_AreaEntities(const float *mins, const float *maxs, int32_t *entityList, int32_t maxcount,
    uint32_t contentmask);
// Whether the line from start to end goes through the entity.
bool CM_EntityContact(const float *start, const float *end, int32_t entnum);

// These change trace only when they hit something nearer.
void CM_SetupMoveClip(moveclip_t *clip, const float *start, const float *end, const float *mins, const float *maxs,
    int32_t passEntityNum, int32_t passOwnerNum, uint32_t contentmask);
void CM_ClipMoveToEntities(const moveclip_t *clip, trace_t *trace);
void CM_PointTraceToEntities(const pointtrace_t *clip, trace_t *trace);
void CM_PointTraceStaticModels(trace_t *trace, const float *start, const float *end, uint32_t contentmask);

// 0: nothing in between, -1: an entity.
void CM_SetupSightClip(sightclip_t *clip, const float *start, const float *end, const float *mins, const float *maxs,
    int32_t passEntityNum0, int32_t passEntityNum1, uint32_t contentmask);
int32_t CM_ClipSightTraceToEntities(const sightclip_t *clip);
int32_t CM_PointSightTraceToEntities(const sightpointtrace_t *clip);
// true: nothing in between.
bool CM_PointTraceStaticModelsComplete(const float *start, const float *end, uint32_t contentmask);

// Where an entity is for the visibility of the map. A few big ones have more clusters than the list holds;
// then lastCluster is not 0.
struct CMEntityClusters
{
    static constexpr int32_t MAX_CLUSTERS = 16;
    int32_t count;
    int32_t clusters[MAX_CLUSTERS];
    int32_t lastCluster;
};
// false: the bounds are in no leaf.
bool CM_FindEntityClusters(const float *absmin, const float *absmax, CMEntityClusters *clusters);
// Any of the leaves of the box. pvs: that of a cluster.
bool CM_IsBoxInPVS(const float *absmin, const float *absmax, const uint8_t *pvs);
bool CM_IsVisibleFromPoint(const float *point, const CMEntityClusters &clusters);

} // namespace qos
