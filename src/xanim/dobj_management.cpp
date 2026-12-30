#include "dobj_management.h"

#include <cassert>
#include <mutex>

namespace qos
{

static DObj_s s_objBuf[MAX_DOBJS];
static bool s_objAlloced[MAX_DOBJS];
static int16_t s_clientObjMap[MAX_CLIENT_DOBJ_HANDLES]; // one local client, as in the DLL
static int16_t s_serverObjMap[MAX_SERVER_DOBJ_HANDLES];
static int32_t s_objFreeCount;
static int32_t s_lastDObjIndex;
static bool s_dobjInited;
static std::mutex s_objMutex; // the DLL's critical section 0x114DAC88

// jb_mp_s: 0x103F1E90
void Com_InitDObj()
{
    memset(s_objAlloced, 0, sizeof(s_objAlloced));
    memset(s_clientObjMap, 0, sizeof(s_clientObjMap));
    memset(s_serverObjMap, 0, sizeof(s_serverObjMap));
    s_objFreeCount = MAX_DOBJS - 1;
    s_lastDObjIndex = 1;
    s_dobjInited = true;
}

void Com_ShutdownDObj()
{
    s_dobjInited = false;
}

int32_t Com_GetAllocatedDObjNum()
{
    return MAX_DOBJS - s_objFreeCount;
}

static int16_t &Com_GetClientSlot(int32_t handle, int32_t localClientNum)
{
    assert(s_dobjInited);
    const int32_t slot = localClientNum * MAX_CLIENT_DOBJ_HANDLES + handle;
    if (slot < 0 || slot >= MAX_CLIENT_DOBJ_HANDLES)
        XAnim_Error("bad client dobj handle %d of client %d", handle, localClientNum);
    return s_clientObjMap[slot];
}

static int16_t &Com_GetServerSlot(int32_t handle)
{
    assert(s_dobjInited);
    if (handle < 0 || handle >= MAX_SERVER_DOBJ_HANDLES)
        XAnim_Error("bad server dobj handle %d", handle);
    return s_serverObjMap[handle];
}

static DObj_s *Com_GetDObj(int16_t index)
{
    return index ? &s_objBuf[index] : nullptr;
}

// jb_mp_s: 0x103F1DB0
static int16_t Com_GetFreeDObjIndex()
{
    std::lock_guard lock(s_objMutex);
    for (int32_t i = 0; i < MAX_DOBJS - 1; ++i)
    {
        // From the one after the last, around the end to 1.
        const int32_t index = (s_lastDObjIndex + i) % (MAX_DOBJS - 1) + 1;
        if (s_objAlloced[index])
            continue;
        s_objAlloced[index] = true;
        s_lastDObjIndex = index;
        --s_objFreeCount;
        return (int16_t)index;
    }
    XAnim_Error("No free DObjs");
}

static void Com_FreeDObj(int16_t *slot)
{
    const int16_t index = *slot;
    if (!index)
        return;
    *slot = 0;
    std::lock_guard lock(s_objMutex);
    DObjFree(&s_objBuf[index]);
    s_objAlloced[index] = false;
    ++s_objFreeCount;
}

// jb_mp_s: 0x103F1E60
DObj_s *Com_GetClientDObj(int32_t handle, int32_t localClientNum)
{
    return Com_GetDObj(Com_GetClientSlot(handle, localClientNum));
}

// jb_mp_s: 0x103F1E40
DObj_s *Com_GetServerDObj(int32_t handle)
{
    return Com_GetDObj(Com_GetServerSlot(handle));
}

// jb_mp_s: 0x103F2020 (the name XAnimBlend there is wrong)
DObj_s *Com_ClientDObjCreate(const DObjModel_s *dobjModels, uint32_t numModels, XAnimTree_s *tree, int32_t handle,
                             int32_t localClientNum, bool isLocalPlayer)
{
    int16_t &slot = Com_GetClientSlot(handle, localClientNum);
    assert(!slot);
    slot = Com_GetFreeDObjIndex();
    DObj_s *obj = &s_objBuf[slot];
    DObjCreateExt(dobjModels, numModels, tree, obj, handle + 1, false, isLocalPlayer, localClientNum);
    if (!s_objFreeCount)
        XAnim_Error("No free DObjs");
    return obj;
}

// jb_mp_s: 0x103F2130
DObj_s *Com_ServerDObjCreate(const DObjModel_s *dobjModels, uint32_t numModels, XAnimTree_s *tree, int32_t handle)
{
    int16_t &slot = Com_GetServerSlot(handle);
    assert(!slot);
    slot = Com_GetFreeDObjIndex();
    DObj_s *obj = &s_objBuf[slot];
    DObjCreateExt(dobjModels, numModels, tree, obj, handle + 1, true, false, -1);
    if (!s_objFreeCount)
        XAnim_Error("No free DObjs");
    return obj;
}

// jb_mp_s: 0x103F1F40
void Com_SafeClientDObjFree(int32_t handle, int32_t localClientNum)
{
    Com_FreeDObj(&Com_GetClientSlot(handle, localClientNum));
}

// jb_mp_s: 0x103F1EE0
void Com_SafeServerDObjFree(int32_t handle)
{
    Com_FreeDObj(&Com_GetServerSlot(handle));
}

// Wii: 0x17AC7C
void Com_ClientDObjClearAllSkel()
{
    for (const int16_t index : s_clientObjMap)
    {
        if (index)
            DObjSkelClear(&s_objBuf[index]);
    }
}

static void Com_ForEachDObj(void (*func)(DObj_s *obj))
{
    for (const int16_t index : s_clientObjMap)
    {
        if (index)
            func(&s_objBuf[index]);
    }
    for (const int16_t index : s_serverObjMap)
    {
        if (index)
            func(&s_objBuf[index]);
    }
}

// jb_mp_s: 0x103F1FB0
void DB_SaveDObjs()
{
    Com_ForEachDObj(DObjArchive);
}

// jb_mp_s: 0x103F20C0
void DB_LoadDObjs()
{
    Com_ForEachDObj(DObjUnarchive);
}

} // namespace qos
