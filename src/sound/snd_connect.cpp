#include "snd_connect.h"

#include <qcommon/com_base.h>
#include <cgame/cg_connect.h>
#include <gfx_d3d/r_init.h>
#include <gfx_d3d/r_rendercmds.h>
#include <sound/snd_public.h>
#include <sound/snd_voice.h>
#include <win32/win_window.h>

#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

struct SndDvarLink
{
    SndDvar *dvar;
    dvar_s *engine;
};
static std::vector<SndDvarLink> s_sndDvars;

static void ReadSndDvar(const SndDvarLink &link)
{
    base::DvarValue value;
    base::Dvar_Read(link.engine, &value);
    switch (base::Dvar_TypeOf(link.engine))
    {
    case base::DvarType::Bool: link.dvar->current.enabled = value.enabled; break;
    case base::DvarType::Float: link.dvar->current.value = value.vector[0]; break;
    default: link.dvar->current.integer = value.integer; break;
    }
}

static void RegisterSndDvar(SndDvar *dvar)
{
    base::DvarDef def;
    def.name = dvar->name;
    def.flags = dvar->flags;
    def.configFlags = dvar->flags2;
    def.description = dvar->description;
    switch (dvar->type)
    {
    case SND_DVAR_BOOL:
        def.type = base::DvarType::Bool;
        def.reset.enabled = dvar->current.enabled;
        break;
    case SND_DVAR_INT:
        def.type = base::DvarType::Int;
        def.reset.integer = dvar->current.integer;
        def.intMin = (int32_t)dvar->min;
        def.intMax = (int32_t)dvar->max;
        break;
    case SND_DVAR_FLOAT:
        def.type = base::DvarType::Float;
        def.reset.vector[0] = dvar->current.value;
        def.floatMin = dvar->min;
        def.floatMax = dvar->max;
        break;
    case SND_DVAR_ENUM:
        def.type = base::DvarType::Enum;
        def.reset.integer = dvar->current.integer;
        def.enumNames = dvar->values;
        break;
    }
    const SndDvarLink link = { dvar, base::Dvar_Register(def) };
    ReadSndDvar(link);
    s_sndDvars.push_back(link);
}

void SND_UpdateDvars()
{
    for (const SndDvarLink &link : s_sndDvars)
    {
        if (!base::Dvar_TakeModified(link.engine))
            continue;
        ReadSndDvar(link);
        link.dvar->modified = true;
    }
}

static std::map<std::string, SndCommandFunction> s_sndCommands;

static void RunSndCommand()
{
    std::vector<const char *> argv(base::Command_ArgCount());
    for (int32_t i = 0; i < (int32_t)argv.size(); ++i)
        argv[i] = base::Command_Arg(i);
    const auto command = argv.empty() ? s_sndCommands.end() : s_sndCommands.find(argv[0]);
    if (command != s_sndCommands.end())
        command->second((int32_t)argv.size(), argv.data());
}

static void AddSndCommand(const char *name, SndCommandFunction function)
{
    s_sndCommands[name] = function;
    base::Command_Add(name, RunSndCommand);
}

// jb_mp_s: 0x103FB5E0. A window in the background is not enough: Windows has to take the device too.
static bool IsPaused()
{
    return (!Win_IsActive() && R_IsDeviceLost()) || base::Dvar_Number("cl_paused") != 0;
}

void SND_ConnectHost()
{
    SndHost host;
    host.print = [](int32_t channel, const char *text) { base::Print(channel, "%s", text); };
    host.printDeveloper = [](int32_t channel, const char *text) {
        if (base::Dvar_Number("developer") != 0)
            base::Print(channel, "%s", text);
    };
    host.printWarning = [](int32_t channel, const char *text) { base::PrintWarning(channel, "%s", text); };
    host.printError = [](int32_t channel, const char *text) { base::PrintError(channel, "%s", text); };
    host.error = [](const char *text) { throw std::runtime_error(text); };
    host.registerDvar = RegisterSndDvar;
    host.addCommand = AddSndCommand;
    host.removeCommand = base::Command_Remove;
    host.milliseconds = base::Milliseconds;
    host.getTimescale = [] {
        const float fixedTime = (float)base::Dvar_Number("fixedtime");
        return fixedTime != 0.0f ? fixedTime : (float)base::Dvar_Number("timescale");
    };
    host.isPaused = IsPaused;
    host.isClientActive = [] { return true; }; // the DLL has one client, which is always there
    host.getEntityOrientation = CG_GetSoundEntityOrientation;
    host.getEntityType = CG_GetSoundEntityType;
    host.addDebugLine = [](const float *start, const float *end, const float *color, int32_t duration) {
        R_AddDebugLine(start, end, color, true, duration);
    };
    host.addDebugString = [](const float *, const float *, float, const char *, int32_t) {};
    host.getGameFolder = base::GameFolder;
    host.printSubtitle = CG_PrintSubtitle;
    host.getSubtitleMinTime = CG_GetSubtitleMinTime;
    host.getLanguage = [] { return (int32_t)base::Dvar_Number("loc_language"); };
    host.loadFile = base::ReadFile;
    SND_SetHost(host);
    SND_SetVoiceBackend(SND_GetMixerBackend());
}

} // namespace qos
