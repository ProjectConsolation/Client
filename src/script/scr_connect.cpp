#include <universal/q_shared.h>
#include <qcommon/qcommon.h>
#include <qcommon/cmd.h>
#include <script/scr_host.h>

#include "scr_connect.h"

#include "scr_anims.h"

namespace qos
{

void Scr_ConnectHost()
{
    scr_host.readRawFile = cmd_readRawFile;
    scr_host.createAnims = [](const char *name, uint32_t size, void *(*alloc)(int)) { return (XAnim_s *)ScriptAnims_Create(name, size, alloc); };
    scr_host.blendAnim = [](XAnim_s *anims, uint32_t index, const char *name, uint32_t children, uint32_t count, uint32_t flags) {
        ScriptAnims_Blend(anims, index, name, children, count, flags);
    };
    scr_host.createAnim = [](XAnim_s *anims, uint32_t index, const char *name) { ScriptAnims_Set(anims, index, name); };
    scr_host.setupSyncNodes = [](XAnim_s *anims) { ScriptAnims_SetupSyncNodes(anims); };
    scr_host.animDebugName = [](const XAnim_s *anims, uint32_t index) { return ScriptAnims_DebugName(anims, index); };
    scr_host.getTreeAnims = [](const XAnimTree_s *tree) { return (XAnim_s *)ScriptAnims_OfTree(tree); };
    scr_host.animTreeName = [](const XAnim_s *anims) { return ScriptAnims_TreeName(anims); };
}

} // namespace qos
