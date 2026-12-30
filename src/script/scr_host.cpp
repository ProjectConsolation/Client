#include <universal/q_shared.h>
#include <qcommon/qcommon.h>

#include "scr_host.h"

ScrHost scr_host;

XAnim_s *Scr_CreateAnims(const char *name, uint32_t size, void *(__cdecl *alloc)(int))
{
    return scr_host.createAnims(name, size, alloc);
}

void Scr_BlendAnim(XAnim_s *anims, uint32_t index, const char *name, uint32_t children, uint32_t count, uint32_t flags)
{
    scr_host.blendAnim(anims, index, name, children, count, flags);
}

void Scr_CreateAnim(XAnim_s *anims, uint32_t index, const char *name)
{
    scr_host.createAnim(anims, index, name);
}

void Scr_SetupSyncNodes(XAnim_s *anims)
{
    scr_host.setupSyncNodes(anims);
}

char *Scr_AnimDebugName(const XAnim_s *anims, uint32_t index)
{
    return const_cast<char *>(scr_host.animDebugName(anims, index));
}
