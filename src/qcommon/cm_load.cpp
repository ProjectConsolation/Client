#include "cm_local.h"

#include "database/zone/zone_registry.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace qos
{

// SUQOS: DEVIATION - the DLL has room for 10 threads and does not check it. The box of each one is kept for the map.
constexpr int32_t CM_MAX_TRACE_THREADS = 32;

clipMap_t *cm;

static CMHooks s_hooks;
static TraceThreadInfo s_threadInfo[CM_MAX_TRACE_THREADS];
static cbrush_t s_boxBrush[CM_MAX_TRACE_THREADS];
static cmodel_t s_boxModel[CM_MAX_TRACE_THREADS];
static std::vector<int32_t> s_partitionData;
static std::atomic<int32_t> s_threadCount;
static int32_t s_loadCount;

static thread_local TraceThreadInfo *t_threadInfo;
static thread_local int32_t t_loadCount;

void CM_SetHooks(const CMHooks &hooks)
{
    s_hooks = hooks;
}

void CM_Error(const char *text)
{
    if (s_hooks.error)
        s_hooks.error(text);
    fprintf(stderr, "%s\n", text);
    abort();
}

void CM_DPrint(int32_t channel, const char *text)
{
    if (s_hooks.dprint)
        s_hooks.dprint(channel, text);
}

// jb_mp_s: 0x103ED060
void CM_LoadMap(const char *name, uint32_t *checksum)
{
    if (!name || !*name)
        CM_Error("\x15" "CM_LoadMap: NULL name");
    cm = DB_FindXAsset<clipMap_t>(ASSET_TYPE_CLIPMAP_PVS, name);
    // SUQOS: DEVIATION - the DLL's only pool entry always exists, here a missing map is noticed.
    if (!cm || !cm->box_brush)
        CM_Error("\x15" "CM_LoadMap: the map has no collision data");
    ++s_loadCount;
    s_threadCount = 0;
    s_partitionData.assign((size_t)CM_MAX_TRACE_THREADS * cm->partitionCount, 0);
    cm->isInUse = 1;
    *checksum = cm->checksum;
}

// The stamps, box brush and box model of the calling thread, made anew after each map load.
// jb_mp_s: 0x103ECED0
TraceThreadInfo *CM_GetTraceThreadInfo()
{
    if (!t_threadInfo || t_loadCount != s_loadCount)
    {
        const int32_t index = s_threadCount++;
        if (index >= CM_MAX_TRACE_THREADS)
            CM_Error("\x15" "CM_GetTraceThreadInfo: too many threads");
        s_boxBrush[index] = *cm->box_brush;
        s_boxModel[index] = cm->box_model;
        TraceThreadInfo *info = &s_threadInfo[index];
        info->checkcount.global = 0;
        info->checkcount.partitions = s_partitionData.data() + (size_t)index * cm->partitionCount;
        info->box_brush = &s_boxBrush[index];
        info->box_model = &s_boxModel[index];
        t_threadInfo = info;
        t_loadCount = s_loadCount;
    }
    return t_threadInfo;
}

// jb_mp_s: in Com_Close, 0x103F7070, and Com_Restart, 0x103F7300
void CM_Shutdown()
{
    // SUQOS: DEVIATION - the DLL clears its static clipMap_t but for the name. Here the asset belongs to the registry.
    if (cm)
        cm->isInUse = 0;
    cm = nullptr;
}

void CM_Unload()
{
    if (cm && cm->isInUse)
        CM_Error("Cannot unload collision while it is in use");
}

int32_t CM_LeafCluster(int32_t leafnum)
{
    return cm->leafs[leafnum].cluster;
}

const char *CM_EntityString()
{
    return cm->mapEnts->entityString;
}

// Inlined in the DLL, as in CM_ModelBounds.
cmodel_t *CM_ClipHandleToModel(uint32_t model)
{
    if (model < cm->numSubModels)
        return &cm->cmodels[model];
    return CM_GetTraceThreadInfo()->box_model;
}

// jb_mp_s: 0x103ECFA0
void CM_ModelBounds(uint32_t model, float *mins, float *maxs)
{
    const cmodel_t *cmod = CM_ClipHandleToModel(model);
    CM_Copy(cmod->mins, mins);
    CM_Copy(cmod->maxs, maxs);
}

// jb_mp_s: in SV_SetTriggerModel, 0x102F4850
uint32_t CM_ContentsOfModel(uint32_t model)
{
    const cmodel_t *cmod = CM_ClipHandleToModel(model);
    return (uint32_t)(cmod->leaf.brushContents | cmod->leaf.terrainContents);
}

// The flags of the first brush that has any, from its lowest x side.
// jb_mp_s: 0x103ECE00
static uint32_t CM_ModelSurfaceFlags_internal(const cLeafBrushNode_t *node)
{
    if (node->leafBrushCount > 0)
    {
        const cbrush_t &brush = cm->brushes[node->data.leaf.brushes[0]];
        return (uint32_t)cm->materials[brush.axialMaterialNum[0][0]].surfaceFlags;
    }
    if (node->leafBrushCount == -1)
    {
        for (const uint16_t offset : node->data.children.childOffset)
        {
            if (!offset)
                continue;
            if (const uint32_t surfaceFlags = CM_ModelSurfaceFlags_internal(node + offset))
                return surfaceFlags;
        }
    }
    return 0;
}

uint32_t CM_ModelSurfaceFlags(uint32_t model)
{
    if (model >= cm->numSubModels)
        return 0;
    return CM_ModelSurfaceFlags_internal(&cm->leafbrushNodes[cm->cmodels[model].leaf.leafBrushNode]);
}

// jb_mp_s: 0x103E8BC0
uint32_t CM_TempBoxModel(const float *mins, const float *maxs, uint32_t contents)
{
    const TraceThreadInfo *info = CM_GetTraceThreadInfo();
    CM_Copy(mins, info->box_model->mins);
    CM_Copy(maxs, info->box_model->maxs);
    CM_Copy(mins, info->box_brush->mins);
    CM_Copy(maxs, info->box_brush->maxs);
    info->box_brush->contents = (int32_t)contents;
    return CAPSULE_MODEL_HANDLE;
}

} // namespace qos
