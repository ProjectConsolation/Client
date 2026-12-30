#include "xanim_connect.h"

#include <qcommon/com_base.h>
#include <xanim/xanim.h>

#include <stdexcept>

namespace qos
{

void XAnim_ConnectHooks()
{
    g_xanimHooks.print = [](int channel, const char *text) { base::Print(channel, "%s", text); };
    g_xanimHooks.printWarning = [](int channel, const char *text) { base::PrintWarning(channel, "%s", text); };
    g_xanimHooks.error = [](const char *text) { throw std::runtime_error(text); };
}

} // namespace qos
