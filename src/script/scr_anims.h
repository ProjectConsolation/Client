#pragma once

#include <cstdint>

namespace qos
{

// The QoS animation trees without their types, because the base has others of the same names.
void *ScriptAnims_Create(const char *name, uint32_t size, void *(*alloc)(int size));
void ScriptAnims_Blend(void *anims, uint32_t index, const char *name, uint32_t children, uint32_t count, uint32_t flags);
void ScriptAnims_Set(void *anims, uint32_t index, const char *name);
void ScriptAnims_SetupSyncNodes(void *anims);
const char *ScriptAnims_DebugName(const void *anims, uint32_t index);
void *ScriptAnims_OfTree(const void *tree);
const char *ScriptAnims_TreeName(const void *anims);

} // namespace qos
