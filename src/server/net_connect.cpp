#include "net_connect.h"

#include <client/cl_connect.h>
#include <client/cl_public.h>
#include <qcommon/cmd.h>
#include <qcommon/com_base.h>
#include <qcommon/com_errors.h>
#include <server/net_host.h>
#include <server/net_session.h>
#include <server/net_udp.h>
#include <server/sv_connect.h>
#include <server/sv_public.h>

#include <cfloat>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>

namespace qos
{

static const NetDvarValue *RegisterNetDvar(const NetDvarDef &def)
{
    base::DvarDef engine;
    engine.name = def.name;
    engine.flags = def.flags;
    engine.description = def.description ? def.description : "";
    switch (def.type)
    {
    case NET_DVAR_BOOL:
        engine.type = base::DvarType::Bool;
        engine.reset.enabled = atoi(def.defaultValue) != 0;
        break;
    case NET_DVAR_INT:
        engine.type = base::DvarType::Int;
        engine.reset.integer = atoi(def.defaultValue);
        engine.intMin = def.minimum <= INT_MIN ? INT_MIN : (int32_t)def.minimum;
        engine.intMax = def.maximum >= INT_MAX ? INT_MAX : (int32_t)def.maximum;
        break;
    case NET_DVAR_FLOAT:
        engine.type = base::DvarType::Float;
        engine.reset.vector[0] = (float)atof(def.defaultValue);
        engine.floatMin = def.minimum <= -FLT_MAX ? -FLT_MAX : (float)def.minimum;
        engine.floatMax = def.maximum >= FLT_MAX ? FLT_MAX : (float)def.maximum;
        break;
    case NET_DVAR_STRING:
        engine.type = base::DvarType::String;
        engine.reset.string = def.defaultValue;
        break;
    }
    return (const NetDvarValue *)base::Dvar_Current(base::Dvar_Register(engine));
}

// Console commands are found in upper and lower case.
struct CommandNameLess
{
    bool operator()(const std::string &a, const std::string &b) const { return _stricmp(a.c_str(), b.c_str()) < 0; }
};
static std::map<std::string, NetCommandFunction, CommandNameLess> s_netCommands;

// The commands of the network code get their arguments as an object.
static void RunNetCommand()
{
    std::string text;
    for (int32_t i = 0; i < base::Command_ArgCount(); ++i)
        text += (i ? " \"" : "\"") + std::string(base::Command_Arg(i)) + "\"";
    const auto found = s_netCommands.find(base::Command_Arg(0));
    if (found != s_netCommands.end())
        found->second(NetArgs(text.c_str()));
}

static NetHost MakeNetHost()
{
    NetHost host;
    host.print = [](int32_t channel, const char *text) { base::Print(channel, "%s", text); };
    host.printDeveloper = [](int32_t channel, const char *text) {
        if (base::Dvar_Number("developer"))
            base::Print(channel, "%s", text);
    };
    host.printWarning = [](int32_t channel, const char *text) { base::PrintWarning(channel, "%s", text); };
    host.error = [](int32_t code, const char *text) {
        if (code == NET_ERR_FATAL)
            throw FatalError(text);
        MatchEndedError error(*text == '\x15' ? text + 1 : text);
        error.isNotice = code == NET_ERR_DISCONNECT;
        throw error;
    };
    host.milliseconds = base::Milliseconds;
    host.registerDvar = RegisterNetDvar;
    host.dvarString = base::Dvar_Text;
    host.setDvar = base::Dvar_SetText;
    host.isDvarModified = [](const char *name) {
        const dvar_s *dvar = base::Dvar_Find(name);
        return dvar && base::Dvar_IsModified(dvar);
    };
    host.clearDvarModified = [](const char *name) {
        if (dvar_s *dvar = base::Dvar_Find(name))
            base::Dvar_TakeModified(dvar);
    };
    host.visitDvars = [](uint16_t flags, NetDvarVisitor visitor) { base::Dvar_Visit(flags, visitor); };
    host.dvarModifiedFlags = base::Dvar_ModifiedFlags;
    host.clearDvarModifiedFlags = base::Dvar_ClearModifiedFlags;
    host.addCommand = [](const char *name, NetCommandFunction function) {
        s_netCommands[name] = function;
        base::Command_Add(name, RunNetCommand);
    };
    host.addCommandText = base::Command_AddText;
    host.insertCommandText = base::Command_InsertText;
    return host;
}

void Net_Connect()
{
    Net_SetHost(MakeNetHost());
    SV_ConnectEngine();
    CL_ConnectEngine();
    cmd_gameCommand = SV_GameCommand;
    cmd_forwardToServer = CL_ForwardCommandToServer;
}

void Net_Start()
{
    Netchan_Init();
    SV_Init();
    CL_InitDvars();
    CL_Init();
    if (!NET_Init())
        base::PrintWarning(0, "The network did not start: only games of this program\n");
    CL_SetIdentity();
}

void Net_Stop()
{
    SV_Shutdown("EXE_SERVERQUIT");
    CL_Shutdown();
    NET_Shutdown();
}

void Net_ServerFrame(int32_t msec)
{
    CL_PacketEventLoop();
    SV_Frame(msec);
}

void Net_ClientFrame(int32_t msec)
{
    CL_PacketEventLoop();
    CL_Frame(msec);
    SV_FinishEndedGame();
}

void Net_DedicatedFrame()
{
    CL_PacketEventLoop();
    SV_FinishEndedGame();
}

} // namespace qos
