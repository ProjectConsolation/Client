#include "cm_connect.h"

#include <qcommon/cm_public.h>
#include <qcommon/com_base.h>

#include <stdexcept>

namespace qos
{

void CM_ConnectHooks()
{
    CMHooks collision;
    collision.error = [](const char *text) { throw std::runtime_error(text); };
    collision.dprint = [](int32_t channel, const char *text) { base::Print(channel, "%s", text); };
    CM_SetHooks(collision);
}

} // namespace qos
