#include "scr_anims.h"

#include <xanim/xanim.h>

#include <cstdlib>

namespace qos
{

void *ScriptAnims_Create(const char *name, uint32_t size, void *(*)(int))
{
    // The size of the memory is this module's business, and it stays until the program ends.
    return XAnimCreateAnims(name, size, [](size_t bytes) { return calloc(1, bytes); });
}

void ScriptAnims_Blend(void *anims, uint32_t index, const char *name, uint32_t children, uint32_t count, uint32_t flags)
{
    XAnimBlend((XAnim_s *)anims, index, name, children, count, flags);
}

void ScriptAnims_Set(void *anims, uint32_t index, const char *name)
{
    XAnimCreate((XAnim_s *)anims, index, name);
}

void ScriptAnims_SetupSyncNodes(void *anims)
{
    XAnimSetupSyncNodes((XAnim_s *)anims);
}

const char *ScriptAnims_DebugName(const void *anims, uint32_t index)
{
    return XAnimGetAnimDebugName((const XAnim_s *)anims, index);
}

void *ScriptAnims_OfTree(const void *tree)
{
    return XAnimGetAnims((const XAnimTree_s *)tree);
}

const char *ScriptAnims_TreeName(const void *anims)
{
    return ((const XAnim_s *)anims)->debugName;
}

} // namespace qos
