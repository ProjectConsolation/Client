#include <client/con_channels.h>
#include <universal/q_shared.h>
#include <qcommon/qcommon.h>
#include <qcommon/cmd.h>
#include <qcommon/com_playerprofile.h>
#include <qcommon/com_errors.h>
#include <qcommon/com_configure.h>
#include <qcommon/threads.h>
#include <script/scr_variable.h>
#include <script/scr_vm.h>
#include <universal/com_memory.h>
#include <universal/com_files.h>
#include <win32/win_local.h>
#include <win32/win_localize.h>

#include "com_base.h"

#include <algorithm>
#include <csetjmp>
#include <cstdarg>
#include <map>
#include <stdexcept>
#include <string>

extern char com_errorMessage[4096];
int Com_GetConsoleLineCount();
const char *Com_GetConsoleLine(int index);
extern void (*com_errorHandler)(bool isFatal, const char *text);
extern void (*com_printSink)(int channel, const char *msg, int error);
void Cmd_ForEach(void (*visitor)(const char *name, void *data), void *data); // cmd.cpp
void Cmd_ResetAfterError();                                                     // cmd.cpp

namespace qos::base
{

void Base_Init(char *commandLine)
{
    Com_InitCore(commandLine);
    Con_InitChannels();
}

bool Base_Protect(void (*func)(), const char **text)
{
    // Only base code that a longjmp may leave runs in here: it holds no C++ objects.
    if (setjmp(*(jmp_buf *)Sys_GetValue(2)))
    {
        *text = com_errorMessage;
        return false;
    }
    func();
    return true;
}

void Base_ReportExit(const char *why)
{
    char path[MAX_PATH];
    Com_sprintf(path, sizeof(path), "%s/SUQOS_error.txt", Sys_ReportPath());
    if (FILE *file = fopen(path, "a"))
    {
        fprintf(file, "%s\n", why);
        Sys_WriteCallerStack(file);
        fclose(file);
    }
}

void Base_AddStartupCommands()
{
    // The first one is what stands before the first +.
    for (int i = 1; i < Com_GetConsoleLineCount(); ++i)
    {
        const char *line = Com_GetConsoleLine(i);
        if (!line || !*line || !I_strnicmp(line, "set ", 4) || !I_stricmp(line, "unattended"))
            continue;
        Cbuf_AddText(0, va("%s\n", line));
    }
}

void Base_FatalError(const char *text)
{
    Sys_Error("%s", text);
    ExitProcess(1);
}

void Base_InitScripts()
{
    com_errorHandler = [](bool isFatal, const char *text) {
        if (*text == '\x15')
            ++text;
        if (isFatal)
            throw FatalError(text);
        throw std::runtime_error(text);
    };
    Hunk_InitDebugMemory();
    Scr_InitVariables();
    Scr_Init();
    Com_SetScriptSettings();
}

bool Base_IsUnattended()
{
    return Com_IsUnattended();
}

using PrintFn = void (*)(int channel, const char *fmt, ...);
static void PrintTo(PrintFn print, int32_t channel, const char *fmt, va_list args)
{
    char text[4096];
    vsnprintf(text, sizeof(text), fmt, args);
    // The channels of the DLL and of the base have other numbers: everything goes to the system channel.
    (void)channel;
    print(CON_CHANNEL_SYSTEM, "%s", text);
}

void Print(int32_t channel, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    PrintTo(Com_Printf, channel, fmt, args);
    va_end(args);
}

void PrintWarning(int32_t channel, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    PrintTo(Com_PrintWarning, channel, fmt, args);
    va_end(args);
}

void PrintError(int32_t channel, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    PrintTo(Com_PrintError, channel, fmt, args);
    va_end(args);
}

int32_t Milliseconds()
{
    return Sys_Milliseconds();
}

const char *GameFolder()
{
    // Win_FindGameFolder made it the working directory at the start; it is kept in case that changes.
    static std::string folder;
    if (folder.empty())
    {
        char path[MAX_PATH];
        folder.assign(path, GetCurrentDirectoryA(sizeof(path), path));
    }
    return folder.c_str();
}

const char *HomeFolder()
{
    return Sys_ReportPath();
}

std::string ProfileFilePath(const char *fileName)
{
    char path[64], osPath[256];
    Com_BuildPlayerProfilePath(path, sizeof(path), "%s", fileName);
    FS_BuildOSPath(FS_GetLocationPath(FS_LOCATION_PROFILE), "", path, osPath);
    return osPath;
}

const char *LanguageFolder()
{
    return Win_GetLanguageFolder();
}

int32_t SystemMemoryMB()
{
    MEMORYSTATUSEX status{ sizeof(status) };
    GlobalMemoryStatusEx(&status);
    const uint64_t megabytes = status.ullTotalPhys >> 20;
    return megabytes > INT32_MAX ? INT32_MAX : (int32_t)megabytes;
}

const char *LocalizeRef(const char *ref)
{
    return Win_LocalizeRef(ref);
}

// ---- dvars ----

dvar_s *Dvar_Register(const DvarDef &def)
{
    const dvar_s *dvar = nullptr;
    const float *v = def.reset.vector;
    switch (def.type)
    {
    case DvarType::Bool: dvar = ::Dvar_RegisterBool(def.name, def.reset.enabled, def.flags, def.description); break;
    case DvarType::Float:
        dvar = ::Dvar_RegisterFloat(def.name, v[0], def.floatMin, def.floatMax, def.flags, def.description);
        break;
    case DvarType::Vec2:
        dvar = ::Dvar_RegisterVec2(def.name, v[0], v[1], def.floatMin, def.floatMax, def.flags, def.description);
        break;
    case DvarType::Vec3:
        dvar = ::Dvar_RegisterVec3(def.name, v[0], v[1], v[2], def.floatMin, def.floatMax, def.flags, def.description);
        break;
    case DvarType::Vec4:
        dvar = ::Dvar_RegisterVec4(def.name, v[0], v[1], v[2], v[3], def.floatMin, def.floatMax, def.flags, def.description);
        break;
    case DvarType::Int:
        dvar = ::Dvar_RegisterInt(def.name, def.reset.integer, def.intMin, def.intMax, def.flags, def.description);
        break;
    case DvarType::Enum:
        dvar = ::Dvar_RegisterEnum(def.name, (const char **)def.enumNames, def.reset.integer, def.flags, def.description);
        break;
    case DvarType::String: dvar = ::Dvar_RegisterString(def.name, def.reset.string, def.flags, def.description); break;
    case DvarType::Color:
        dvar = ::Dvar_RegisterColor(def.name, v[0], v[1], v[2], v[3], def.flags, def.description);
        break;
    }
    if (def.configFlags)
        Dvar_AddConfigFlags(dvar, def.configFlags);
    return (dvar_s *)dvar;
}

dvar_s *Dvar_Find(const char *name)
{
    return (dvar_s *)Dvar_FindVar(name);
}

DvarType Dvar_TypeOf(const dvar_s *dvar)
{
    return (DvarType)dvar->type;
}

void Dvar_Read(const dvar_s *dvar, DvarValue *value)
{
    *value = DvarValue();
    switch ((DvarType)dvar->type)
    {
    case DvarType::Bool: value->enabled = dvar->current.enabled; break;
    case DvarType::Float: value->vector[0] = dvar->current.value; break;
    case DvarType::Vec2:
    case DvarType::Vec3:
    case DvarType::Vec4: memcpy(value->vector, dvar->current.vector, sizeof(float) * (dvar->type)); break;
    case DvarType::Int:
    case DvarType::Enum: value->integer = dvar->current.integer; break;
    case DvarType::String: value->string = dvar->current.string; break;
    case DvarType::Color:
        for (int32_t i = 0; i < 4; ++i)
            value->vector[i] = (float)dvar->current.color[i] / 255.0f;
        break;
    }
}

const void *Dvar_Current(const dvar_s *dvar)
{
    return &dvar->current;
}

bool Dvar_IsModified(const dvar_s *dvar)
{
    return dvar->modified;
}

void Dvar_Visit(uint32_t flags, void (*visitor)(const char *name, const char *value))
{
    struct Search
    {
        uint32_t flags;
        std::map<std::string, const dvar_s *> found;
    } search = { flags, {} };
    Dvar_ForEach(
        [](const dvar_s *dvar, void *data) {
            Search *search = (Search *)data;
            if (dvar->flags & search->flags)
                search->found[dvar->name] = dvar;
        },
        &search);
    for (const auto &[name, dvar] : search.found)
        visitor(name.c_str(), Dvar_DisplayableValue(dvar));
}

uint32_t Dvar_ModifiedFlags()
{
    return (uint32_t)dvar_modifiedFlags;
}

void Dvar_ClearModifiedFlags(uint32_t flags)
{
    dvar_modifiedFlags &= ~flags;
}

void Dvar_AddModifiedFlags(uint32_t flags)
{
    dvar_modifiedFlags |= flags;
}

bool Dvar_TakeModified(dvar_s *dvar)
{
    const bool modified = dvar->modified;
    dvar->modified = false;
    return modified;
}

void Dvar_Write(dvar_s *dvar, const DvarValue &value)
{
    const float *v = value.vector;
    switch ((DvarType)dvar->type)
    {
    case DvarType::Bool: Dvar_SetBoolFromSource(dvar, value.enabled, DVAR_SOURCE_INTERNAL); break;
    case DvarType::Float: Dvar_SetFloatFromSource(dvar, v[0], DVAR_SOURCE_INTERNAL); break;
    case DvarType::Vec2: Dvar_SetVec2FromSource(dvar, v[0], v[1], DVAR_SOURCE_INTERNAL); break;
    case DvarType::Vec3: Dvar_SetVec3FromSource(dvar, v[0], v[1], v[2], DVAR_SOURCE_INTERNAL); break;
    case DvarType::Vec4: Dvar_SetVec4FromSource(dvar, v[0], v[1], v[2], v[3], DVAR_SOURCE_INTERNAL); break;
    case DvarType::Int:
    case DvarType::Enum: Dvar_SetIntFromSource(dvar, value.integer, DVAR_SOURCE_INTERNAL); break;
    case DvarType::String: Dvar_SetString(dvar, value.string); break;
    case DvarType::Color: Dvar_SetColorFromSource(dvar, v[0], v[1], v[2], v[3], DVAR_SOURCE_INTERNAL); break;
    }
}

double Dvar_Number(const char *name)
{
    const dvar_s *dvar = Dvar_FindVar(name);
    if (!dvar)
        return 0.0;
    DvarValue value;
    Dvar_Read(dvar, &value);
    switch ((DvarType)dvar->type)
    {
    case DvarType::Bool: return value.enabled;
    case DvarType::Int:
    case DvarType::Enum: return value.integer;
    case DvarType::String: return atof(value.string);
    default: return value.vector[0];
    }
}

const char *Dvar_Text(const char *name)
{
    return Dvar_GetVariantString(name);
}

void Dvar_SetText(const char *name, const char *value)
{
    if (Dvar_FindVar(name))
        Dvar_SetFromStringByName(name, value);
    else
        ::Dvar_RegisterString(name, value, DVAR_EXTERNAL, "External Dvar");
}

int32_t Dvar_EnumCount(const dvar_s *dvar)
{
    return dvar->type == DVAR_TYPE_ENUM ? dvar->domain.enumeration.stringCount : 0;
}

const char *Dvar_EnumName(const dvar_s *dvar, int32_t index)
{
    return index >= 0 && index < Dvar_EnumCount(dvar) ? dvar->domain.enumeration.strings[index] : "";
}

// ---- commands ----

void Command_Add(const char *name, void (*function)())
{
    static std::map<std::string, cmd_function_s> commands;
    cmd_function_s &command = commands[name];
    if (!Cmd_FindCommand(name))
        Cmd_AddCommandInternal(commands.find(name)->first.c_str(), function, &command);
}

static void (*s_printSink)(int32_t severity, const char *text);

void Base_SetPrintSink(void (*sink)(int32_t severity, const char *text))
{
    s_printSink = sink;
    com_printSink = [](int, const char *msg, int error) { s_printSink(error, msg); };
}

struct NameSearch
{
    const char *part;
    std::vector<std::string> starting;
    std::vector<std::string> containing;
};

static void AddFoundName(const char *name, void *data)
{
    NameSearch *search = (NameSearch *)data;
    if (!I_strnicmp(name, search->part, (int)strlen(search->part)))
        search->starting.push_back(name);
    else if (I_stristr(name, search->part))
        search->containing.push_back(name);
}

std::vector<std::string> Console_FindNames(const char *part, bool onlyDvars)
{
    NameSearch search{ part, {}, {} };
    if (!onlyDvars)
        Cmd_ForEach(AddFoundName, &search);
    Dvar_ForEach([](const dvar_s *dvar, void *data) { AddFoundName(((const dvar_t *)dvar)->name, data); }, &search);
    std::sort(search.starting.begin(), search.starting.end());
    std::sort(search.containing.begin(), search.containing.end());
    search.starting.insert(search.starting.end(), search.containing.begin(), search.containing.end());
    return search.starting;
}

std::string Console_CompleteName(const char *start)
{
    while (*start == '/' || *start == '\\' || *start == ' ')
        ++start;
    if (!*start || strchr(start, ' '))
        return "";
    NameSearch search{ start, {}, {} };
    Cmd_ForEach(AddFoundName, &search);
    Dvar_ForEach([](const dvar_s *dvar, void *data) { AddFoundName(((const dvar_t *)dvar)->name, data); }, &search);
    std::vector<std::string> &names = search.starting.empty() ? search.containing : search.starting;
    if (names.empty())
        return "";
    if (names.size() == 1)
        return names[0] + " ";
    if (search.starting.empty())
        return "";
    std::string common = names[0];
    for (const std::string &name : names)
    {
        size_t same = 0;
        while (same < common.size() && same < name.size() && tolower(common[same]) == tolower(name[same]))
            ++same;
        common.resize(same);
    }
    return common;
}

std::string Dvar_Description(const char *name)
{
    const dvar_t *dvar = Dvar_FindVar(name);
    return dvar && dvar->description ? dvar->description : "";
}

std::string Dvar_DefaultText(const char *name)
{
    const dvar_t *dvar = Dvar_FindVar(name);
    return dvar ? Dvar_DisplayableResetValue(dvar) : "";
}

std::string Dvar_LatchedText(const char *name)
{
    const dvar_t *dvar = Dvar_FindVar(name);
    return dvar && Dvar_HasLatchedValue(dvar) ? Dvar_DisplayableLatchedValue(dvar) : "";
}

std::string Dvar_DomainText(const char *name)
{
    const dvar_t *dvar = Dvar_FindVar(name);
    return dvar ? Dvar_GetDomainText(dvar) : "";
}

std::vector<std::string> Console_FindMaps()
{
    std::vector<std::string> maps;
    WIN32_FIND_DATAA file;
    const HANDLE find = FindFirstFileA(va("%s/zone/mp_*.ff", GameFolder()), &file);
    if (find == INVALID_HANDLE_VALUE)
        return maps;
    do
    {
        std::string name = file.cFileName;
        name.resize(name.size() - 3);
        if (!name.ends_with("_load"))
            maps.push_back(name);
    } while (FindNextFileA(find, &file));
    FindClose(find);
    std::sort(maps.begin(), maps.end());
    return maps;
}

void Command_ResetAfterError()
{
    Cmd_ResetAfterError();
}

void Command_Remove(const char *name)
{
    Cmd_RemoveCommand(name);
}

int32_t Command_ArgCount()
{
    return Cmd_Argc();
}

const char *Command_Arg(int32_t index)
{
    return Cmd_Argv(index);
}

void Command_AddText(const char *text)
{
    Cbuf_AddText(0, text);
}

void Command_InsertText(const char *text)
{
    Cbuf_InsertText(0, text);
}

void Command_ExecuteNow(const char *text)
{
    Cbuf_ExecuteBuffer(0, 0, text);
}

void Command_ExecuteBuffer()
{
    Cbuf_Execute(0, 0);
}

// ---- files ----

uint8_t *ReadFile(const char *name, uint32_t *size)
{
    void *buffer = nullptr;
    const int32_t length = FS_ReadFile(name, &buffer);
    if (length < 0 || !buffer)
        return nullptr;
    uint8_t *copy = (uint8_t *)malloc((size_t)length + 1);
    if (copy)
    {
        memcpy(copy, buffer, (size_t)length);
        copy[length] = 0;
        *size = (uint32_t)length;
    }
    FS_FreeFile((char *)buffer);
    return copy;
}

intptr_t OpenLogFile(const char *name)
{
    return FS_FOpenFileAppend(name);
}

void WriteLogFile(intptr_t file, const char *text)
{
    FS_Write(text, (uint32_t)strlen(text), file);
}

void CloseLogFile(intptr_t file)
{
    FS_FCloseFile(file);
}

// ---- config files ----

static constexpr int PROFILE_CONFIG_SIZE = 0x4000;
static constexpr int MACHINE_CONFIG_SIZE = 0x1000;

void Base_SetRawFileReader(const char *(*reader)(const char *name))
{
    cmd_readRawFile = reader;
}

void Base_SetLooseFileReader(bool (*reader)(const std::string &name, std::string *text))
{
    cmd_readLooseFile = reader;
}

void Config_InitProfiles(void (*setDefaults)())
{
    Cmd_ExecFromDisk(0, 0, "gfxConfig.cfg");
    Com_StartupVariable(0);
    setDefaults();
    Com_InitPlayerProfiles(0);
    const bool wasExecuted = Cmd_ExecFromDisk(0, 0, "gfxConfig.cfg");
    ::Dvar_RegisterBool("gfxConfigWasExecuted", wasExecuted, DVAR_ROM, "");
    Com_Configure();
    Com_StartupVariable(0);
    // What the configs set is not saved again.
    dvar_modifiedFlags &= ~DVAR_ARCHIVE;
}

void Config_MarkChanged()
{
    dvar_modifiedFlags |= DVAR_ARCHIVE;
}

// jb_mp_s: 0x1031AE70
static std::string WriteChannelFilters()
{
    std::string text = "con_hidechannel *; con_showchannel";
    for (int32_t channel = 0; channel < 256; ++channel)
        if (Con_IsChannelOpen(channel) && Con_IsChannelVisible(CON_DEST_CONSOLE, channel, 0))
            text += std::string(" ") + Con_GetChannelName(channel);
    return text + "\n";
}

static void WriteConfigFile(const char *name, fsLocation_t location, std::string text)
{
    Cmd_CryptConfig(text.data(), (int)text.size());
    if (!FS_WriteFileToLocation(name, location, text.data(), (uint32_t)text.size()))
        Com_Printf(CON_CHANNEL_SYSTEM, "Couldn't write %s.\n", name);
}

// jb_mp_s: 0x103F7230 (Com_WriteConfiguration), 0x103F6C70, 0x103F6720
void Config_WriteIfChanged(std::string (*writeBindings)())
{
    if (!com_playerProfile || !(dvar_modifiedFlags & DVAR_ARCHIVE))
        return;
    dvar_modifiedFlags &= ~DVAR_ARCHIVE;
    if (!*com_playerProfile->current.string)
    {
        Com_NewPlayerProfile("Default");
        Com_ChangePlayerProfile(0, "Default");
    }
    else if (!Com_HasPlayerProfileConfig())
        Com_RestorePlayerProfile();

    char path[64];
    Com_BuildPlayerProfilePath(path, sizeof(path), "%s", "config_mp.cfg");
    std::string text = "unbindall\n" + writeBindings();
    const std::string filters = WriteChannelFilters();
    std::string dvars(PROFILE_CONFIG_SIZE - text.size() - filters.size(), '\0');
    dvars.resize(Dvar_WriteVariablesToBuffer(dvars.data(), (int)dvars.size(), 0));
    WriteConfigFile(path, FS_LOCATION_PROFILE, text + dvars + filters);

    std::string machine(MACHINE_CONFIG_SIZE, '\0');
    machine.resize(Dvar_WriteVariablesToBuffer(machine.data(), (int)machine.size(), DVAR_CONFIG_MACHINE));
    WriteConfigFile("gfxConfig.cfg", FS_LOCATION_MACHINE, machine);
}

} // namespace qos::base
