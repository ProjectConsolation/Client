#pragma once

// All objects of the client and the server, found by entity handle. The original file is dobj_management.cpp.

#include "dobj.h"

namespace qos
{

constexpr int32_t MAX_DOBJS = 2048; // number 0 is not used
constexpr int32_t MAX_CLIENT_DOBJ_HANDLES = 1280;
constexpr int32_t MAX_SERVER_DOBJ_HANDLES = 1024;

void Com_InitDObj();
void Com_ShutdownDObj();
int32_t Com_GetAllocatedDObjNum();

// Null when the entity has none.
DObj_s *Com_GetClientDObj(int32_t handle, int32_t localClientNum);
DObj_s *Com_GetServerDObj(int32_t handle);
// isLocalPlayer: the entity is the one the client sees through.
DObj_s *Com_ClientDObjCreate(const DObjModel_s *dobjModels, uint32_t numModels, XAnimTree_s *tree, int32_t handle,
                             int32_t localClientNum, bool isLocalPlayer);
DObj_s *Com_ServerDObjCreate(const DObjModel_s *dobjModels, uint32_t numModels, XAnimTree_s *tree, int32_t handle);
void Com_SafeClientDObjFree(int32_t handle, int32_t localClientNum);
void Com_SafeServerDObjFree(int32_t handle);
void Com_ClientDObjClearAllSkel();

// Around a change of zones, for DBHooks::beginArchive and endArchive.
void DB_SaveDObjs();
void DB_LoadDObjs();

} // namespace qos
