#include <universal/q_shared.h>
#include <qcommon/qcommon.h>
#include <qcommon/cmd.h>
#include <qcommon/com_playerprofile.h>

#include <stringed/stringed_hooks.h>
#include <universal/assertive.h>
#include <universal/com_files.h>
#include <win32/win_local.h>

#include <cstdio>
#include <cstdlib>

static constexpr int MAX_COMBINED_STRING = 4096;
static const char *const EXTERNAL_DVAR = "External Dvar";

extern int dvarCount;

char info1[1024];   // 0x1080B470
char info2[8192];   // 0x1080B870

// jb_mp_s: 0x103ED120
static void Dvar_GetCombinedString(char *combined, int first)
{
    const int argc = Cmd_Argc();
    int combinedLen = 0;

    *combined = 0;
    for (int i = first; i < argc; ++i)
    {
        const char *arg = Cmd_Argv(i);
        combinedLen += (int)strlen(arg) + 1;
        if (combinedLen >= MAX_COMBINED_STRING - 2)
            break;
        I_strncat(combined, MAX_COMBINED_STRING, arg);
        if (i != argc - 1)
            I_strncat(combined, MAX_COMBINED_STRING, " ");
    }
}

// jb_mp_s: 0x103EDEB0
int __cdecl Dvar_Command()
{
    char combined[MAX_COMBINED_STRING];

    const dvar_s *dvar = Dvar_FindVar(Cmd_Argv(0));
    if (!dvar)
        return 0;
    if (Cmd_Argc() != 1)
    {
        Dvar_GetCombinedString(combined, 1);
        Dvar_SetCommand(Cmd_Argv(0), combined);
        return 1;
    }
    Com_Printf(CON_CHANNEL_DONT_FILTER, "\"%s\" is: \"%s^7\" default: \"%s^7\"\n", dvar->name, Dvar_DisplayableValue(dvar),
        Dvar_DisplayableResetValue(dvar));
    if (Dvar_HasLatchedValue(dvar))
        Com_Printf(CON_CHANNEL_DONT_FILTER, "latched: \"%s\"\n", Dvar_DisplayableLatchedValue(dvar));
    Dvar_PrintDomain(dvar->type, dvar->domain);
    return 1;
}

// jb_mp_s: 0x103ED820
static bool Dvar_ToggleSimple(dvar_s *dvar)
{
    iassert(dvar);
    switch (dvar->type)
    {
    case DVAR_TYPE_BOOL:
        Dvar_SetBoolFromSource(dvar, !dvar->current.enabled, DVAR_SOURCE_EXTERNAL);
        return true;
    case DVAR_TYPE_FLOAT:
        if (dvar->domain.value.min <= 0.0f && dvar->domain.value.max >= 1.0f)
            Dvar_SetFloatFromSource(dvar, dvar->current.value == 0.0f ? 1.0f : 0.0f, DVAR_SOURCE_EXTERNAL);
        else if (dvar->current.value == dvar->domain.value.min)
            Dvar_SetFloatFromSource(dvar, dvar->domain.value.max, DVAR_SOURCE_EXTERNAL);
        else
            Dvar_SetFloatFromSource(dvar, dvar->domain.value.min, DVAR_SOURCE_EXTERNAL);
        return true;
    case DVAR_TYPE_INT:
        if (dvar->domain.integer.min <= 0 && dvar->domain.integer.max >= 1)
            Dvar_SetIntFromSource(dvar, dvar->current.integer == 0, DVAR_SOURCE_EXTERNAL);
        else if (dvar->current.integer == dvar->domain.integer.min)
            Dvar_SetIntFromSource(dvar, dvar->domain.integer.max, DVAR_SOURCE_EXTERNAL);
        else
            Dvar_SetIntFromSource(dvar, dvar->domain.integer.min, DVAR_SOURCE_EXTERNAL);
        return true;
    case DVAR_TYPE_ENUM:
        if (dvar->domain.enumeration.stringCount)
        {
            Dvar_SetIntFromSource(dvar, (dvar->current.integer + 1) % dvar->domain.enumeration.stringCount,
                DVAR_SOURCE_EXTERNAL);
        }
        return true;
    default:
        Com_Printf(CON_CHANNEL_DONT_FILTER, "'toggle' with no arguments makes no sense for dvar '%s'\n", dvar->name);
        return false;
    }
}

// An enum value in the list can be written as its index.
static const char *Dvar_ToggleArg(const dvar_s *dvar, int argIndex)
{
    const char *argString = Cmd_Argv(argIndex);
    if (dvar->type == DVAR_TYPE_ENUM)
    {
        const char *enumString = Dvar_IndexStringToEnumString(dvar, argString);
        if (*enumString)
            return enumString;
    }
    return argString;
}

// jb_mp_s: 0x103EDD00
static bool Dvar_ToggleInternal()
{
    if (Cmd_Argc() < 2)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: %s <variable> <optional value sequence>\n", Cmd_Argv(0));
        return false;
    }
    const char *dvarName = Cmd_Argv(1);
    dvar_s *dvar = (dvar_s *)Dvar_FindVar(dvarName);
    if (!dvar)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "toggle failed: dvar '%s' not found.\n", dvarName);
        return false;
    }
    if (Cmd_Argc() == 2)
        return Dvar_ToggleSimple(dvar);

    const char *currentString = Dvar_DisplayableValue(dvar);
    for (int argIndex = 2; argIndex + 1 < Cmd_Argc(); ++argIndex)
    {
        if (!I_stricmp(currentString, Dvar_ToggleArg(dvar, argIndex)))
        {
            Dvar_SetCommand(dvarName, (char *)Cmd_Argv(argIndex + 1));
            return true;
        }
    }
    Dvar_SetCommand(dvarName, (char *)Dvar_ToggleArg(dvar, 2));
    return true;
}

// jb_mp_s: 0x103EE160
void __cdecl Dvar_Toggle_f()
{
    Dvar_ToggleInternal();
}

// jb_mp_s: 0x103EE110
void __cdecl Dvar_TogglePrint_f()
{
    if (!Dvar_ToggleInternal())
        return;
    const char *dvarName = Cmd_Argv(1);
    Com_Printf(CON_CHANNEL_DONT_FILTER, "%s toggled to %s\n", dvarName, Dvar_DisplayableValue(Dvar_FindVar(dvarName)));
}

static bool Dvar_CheckNameArg()
{
    if (Dvar_IsValidName(Cmd_Argv(1)))
        return true;
    Com_Printf(CON_CHANNEL_DONT_FILTER, "invalid variable name: %s\n", Cmd_Argv(1));
    return false;
}

// jb_mp_s: 0x103EDBF0
void __cdecl Dvar_Set_f()
{
    char combined[MAX_COMBINED_STRING];

    if (Cmd_Argc() < 3)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: set <variable> <value>\n");
        return;
    }
    if (!Dvar_CheckNameArg())
        return;
    Dvar_GetCombinedString(combined, 2);
    Dvar_SetCommand(Cmd_Argv(1), combined);
}

static void Dvar_SetWithFlags(DvarFlags flags)
{
    Dvar_Set_f();
    if (const dvar_s *dvar = Dvar_FindVar(Cmd_Argv(1)))
        Dvar_AddFlags(dvar, flags);
}

// jb_mp_s: 0x103EE0B0
void __cdecl Dvar_SetU_f()
{
    if (Cmd_Argc() < 3)
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: setu <variable> <value>\n");
    else
        Dvar_SetWithFlags(DVAR_USERINFO);
}

// jb_mp_s: 0x103EE050
void __cdecl Dvar_SetS_f()
{
    if (Cmd_Argc() < 3)
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: sets <variable> <value>\n");
    else
        Dvar_SetWithFlags(DVAR_SERVERINFO);
}

// jb_mp_s: 0x103EDFF0
void __cdecl Dvar_SetA_f()
{
    if (Cmd_Argc() < 3)
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: seta <variable> <value>\n");
    else
        Dvar_SetWithFlags(DVAR_ARCHIVE);
}

// jb_mp_s: 0x103EDB40
void __cdecl Dvar_SetFromDvar_f()
{
    if (Cmd_Argc() != 3)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: setfromdvar <dest_dvar> <source_dvar>\n");
        return;
    }
    if (const dvar_s *dvar = Dvar_FindVar(Cmd_Argv(2)))
        Dvar_SetCommand(Cmd_Argv(1), (char *)Dvar_DisplayableValue(dvar));
    else
        Com_Printf(CON_CHANNEL_DONT_FILTER, "dvar '%s' doesn't exist\n", Cmd_Argv(2));
}

// jb_mp_s: 0x103EE170
void __cdecl Dvar_SetFromLocalizedStr_f()
{
    char combined[MAX_COMBINED_STRING];

    if (Cmd_Argc() < 3)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: setFromLocalizedString <variable> <string>\n");
        return;
    }
    if (!Dvar_CheckNameArg())
        return;
    Dvar_GetCombinedString(combined, 2);
    if (combined[0] == '@')
    {
        const char *localized = SEH_LocalizeTextMessage(&combined[1], "dvar string", LOCMSG_NOERR);
        if (localized && *localized)
            I_strncpyz(combined, localized, sizeof(combined));
    }
    Dvar_SetCommand(Cmd_Argv(1), combined);
}

// jb_mp_s: 0x103EDA60
void __cdecl Dvar_SetToTime_f()
{
    if (Cmd_Argc() < 2)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: set <variable>\n");
        return;
    }
    if (Dvar_CheckNameArg())
        Dvar_SetCommand(Cmd_Argv(1), va("%i", Sys_Milliseconds()));
}

// jb_mp_s: 0x103ED7D0
void __cdecl Dvar_Reset_f()
{
    if (Cmd_Argc() != 2)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: reset <variable>\n");
        return;
    }
    if (const dvar_s *dvar = Dvar_FindVar(Cmd_Argv(1)))
        Dvar_Reset(dvar, DVAR_SOURCE_EXTERNAL);
}

static bool Dvar_CanRegisterExternal(const dvar_s *dvar)
{
    return !dvar || dvar->type == DVAR_TYPE_STRING && (dvar->flags & DVAR_EXTERNAL) != 0;
}

// jb_mp_s: 0x103ED9B0
static void __cdecl Dvar_RegisterBool_f()
{
    if (Cmd_Argc() != 3)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: %s <name> <default>\n", Cmd_Argv(0));
        return;
    }
    const char *dvarName = Cmd_Argv(1);
    const bool value = atoi(Cmd_Argv(2)) != 0;
    const dvar_s *dvar = Dvar_FindVar(dvarName);
    if (Dvar_CanRegisterExternal(dvar))
        Dvar_RegisterBool(dvarName, value, DVAR_EXTERNAL, EXTERNAL_DVAR);
    else if (dvar->type != DVAR_TYPE_BOOL)
        Com_Printf(CON_CHANNEL_DONT_FILTER, "dvar '%s' is not a boolean dvar\n", dvar->name);
}

// jb_mp_s: 0x103ED6B0
static void __cdecl Dvar_RegisterInt_f()
{
    if (Cmd_Argc() != 5)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: %s <name> <default> <min> <max>\n", Cmd_Argv(0));
        return;
    }
    const char *dvarName = Cmd_Argv(1);
    const int value = atoi(Cmd_Argv(2));
    const int min = atoi(Cmd_Argv(3));
    const int max = atoi(Cmd_Argv(4));
    if (min > max)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "dvar %s: min %i should not be greater than max %i\n", dvarName, min, max);
        return;
    }
    const dvar_s *dvar = Dvar_FindVar(dvarName);
    if (Dvar_CanRegisterExternal(dvar))
        Dvar_RegisterInt(dvarName, value, min, max, DVAR_EXTERNAL, EXTERNAL_DVAR);
    else if (dvar->type != DVAR_TYPE_INT && dvar->type != DVAR_TYPE_ENUM)
        Com_Printf(CON_CHANNEL_DONT_FILTER, "dvar '%s' is not an integer dvar\n", dvar->name);
}

// jb_mp_s: 0x103ED540
static void __cdecl Dvar_RegisterFloat_f()
{
    if (Cmd_Argc() != 5)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "USAGE: %s <name> <default> <min> <max>\n", Cmd_Argv(0));
        return;
    }
    const char *dvarName = Cmd_Argv(1);
    const float value = (float)atof(Cmd_Argv(2));
    const float min = (float)atof(Cmd_Argv(3));
    const float max = (float)atof(Cmd_Argv(4));
    if (min > max)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "dvar %s: min %g should not be greater than max %g\n", dvarName, min, max);
        return;
    }
    const dvar_s *dvar = Dvar_FindVar(dvarName);
    if (Dvar_CanRegisterExternal(dvar))
        Dvar_RegisterFloat(dvarName, value, min, max, DVAR_EXTERNAL, EXTERNAL_DVAR);
    else if (dvar->type != DVAR_TYPE_FLOAT)
        Com_Printf(CON_CHANNEL_DONT_FILTER, "dvar '%s' is not an integer dvar\n", dvar->name);
}

static void Dvar_ListSingle(const dvar_s *dvar, void *userData)
{
    const char *match = (const char *)userData;
    if (match && !Com_Filter(match, (char *)dvar->name, 0))
        return;
    const auto flagLetter = [dvar](uint32_t flags, char letter) { return (dvar->flags & flags) != 0 ? letter : ' '; };
    Com_Printf(CON_CHANNEL_DONT_FILTER, "%c%c%c%c%c%c%c %s \"%s\"\n",
        flagLetter(DVAR_SERVERINFO | DVAR_SCRIPTINFO, 'S'), flagLetter(DVAR_USERINFO, 'U'), flagLetter(DVAR_ROM, 'R'),
        flagLetter(DVAR_INIT, 'I'), flagLetter(DVAR_ARCHIVE, 'A'), flagLetter(DVAR_LATCH, 'L'), flagLetter(DVAR_CHEAT, 'C'),
        dvar->name, Dvar_DisplayableValue(dvar));
}

// SUQOS: DEVIATION - dvarlist and dvardump are in the Wii build (0x17B4A4, 0x17B2EC). The PC build has only the dump, for
// the log of a dedicated server (inline at 0x102F5920).
void __cdecl Dvar_List_f()
{
    Dvar_ForEach(Dvar_ListSingle, Cmd_Argc() > 1 ? (void *)Cmd_Argv(1) : nullptr);
    Com_Printf(CON_CHANNEL_DONT_FILTER, "\n%i total dvars\n", dvarCount);
}

struct DvarDumpInfo
{
    int count;
    int channel;
    const char *match;
};

static void Com_DvarDumpSingle(const dvar_s *dvar, void *userData)
{
    char message[2048];

    DvarDumpInfo *info = (DvarDumpInfo *)userData;
    ++info->count;
    if (info->match && !Com_Filter(info->match, (char *)dvar->name, 0))
        return;
    if (Dvar_HasLatchedValue(dvar))
    {
        Com_sprintf(message, sizeof(message), "      %s \"%s\" -- latched \"%s\"\n", dvar->name, Dvar_DisplayableValue(dvar),
            Dvar_DisplayableLatchedValue(dvar));
    }
    else
    {
        Com_sprintf(message, sizeof(message), "      %s \"%s\"\n", dvar->name, Dvar_DisplayableValue(dvar));
    }
    Com_PrintMessage(info->channel, message, 0);
}

void __cdecl Com_DvarDump(int channel, const char *match)
{
    char summary[128];

    if (channel == CON_CHANNEL_LOGFILEONLY && (!com_logfile || !com_logfile->current.integer))
        return;
    Com_PrintMessage(channel, "=============================== DVAR DUMP ========================================\n", 0);
    DvarDumpInfo dumpInfo = { 0, channel, match };
    Dvar_ForEach(Com_DvarDumpSingle, &dumpInfo);
    Com_sprintf(summary, sizeof(summary), "\n%i total dvars\n%i dvar indexes\n", dumpInfo.count, dvarCount);
    Com_PrintMessage(channel, summary, 0);
    Com_PrintMessage(channel, "=============================== END DVAR DUMP =====================================\n", 0);
}

void __cdecl Dvar_Dump_f()
{
    Com_DvarDump(CON_CHANNEL_DONT_FILTER, Cmd_Argc() > 1 ? Cmd_Argv(1) : nullptr);
}

static bool Dvar_IsWritten(const dvar_s *dvar)
{
    return (dvar->flags & DVAR_ARCHIVE) != 0 && I_stricmp(dvar->name, "cl_cdkey");
}

struct DvarWriteInfo
{
    char *buffer;
    int size;
    int used;
    uint16_t machineFlag;
};

static void Dvar_WriteSingleVariable(const dvar_s *dvar, void *userData)
{
    DvarWriteInfo *info = (DvarWriteInfo *)userData;
    if (!Dvar_IsWritten(dvar) || (Dvar_GetConfigFlags(dvar) & DVAR_CONFIG_MACHINE) != info->machineFlag)
        return;
    const int space = info->size - info->used;
    const int written = _snprintf(info->buffer + info->used, space, "seta %s \"%s\"\n", dvar->name,
        Dvar_DisplayableLatchedValue(dvar));
    // SUQOS: DEVIATION - the DLL writes past the end of the buffer.
    if (written < 0 || written >= space)
    {
        info->buffer[info->used] = 0;
        Com_PrintError(CON_CHANNEL_SYSTEM, "ERROR: no room for dvar '%s' in the config\n", dvar->name);
        return;
    }
    info->used += written;
}

// jb_mp_s: 0x103ED240
// The archived dvars of gfxConfig.cfg (DVAR_CONFIG_MACHINE) or of the profile's config_mp.cfg (0). Returns the length.
int __cdecl Dvar_WriteVariablesToBuffer(char *buffer, int bufferSize, uint16_t machineFlag)
{
    iassert(bufferSize > 0);
    DvarWriteInfo info = { buffer, bufferSize, 0, machineFlag };
    buffer[0] = 0;
    Dvar_ForEach(Dvar_WriteSingleVariable, &info);
    return info.used;
}

// jb_mp_s: 0x103EE2B0
void __cdecl Dvar_AddCommands()
{
    static cmd_function_s Dvar_Toggle_f_VAR;
    static cmd_function_s Dvar_TogglePrint_f_VAR;
    static cmd_function_s Dvar_Set_f_VAR;
    static cmd_function_s Dvar_SetS_f_VAR;
    static cmd_function_s Dvar_SetA_f_VAR;
    static cmd_function_s Dvar_SetFromDvar_f_VAR;
    static cmd_function_s Dvar_SetFromLocalizedStr_f_VAR;
    static cmd_function_s Dvar_SetToTime_f_VAR;
    static cmd_function_s Dvar_Reset_f_VAR;
    static cmd_function_s Dvar_RegisterBool_f_VAR;
    static cmd_function_s Dvar_RegisterInt_f_VAR;
    static cmd_function_s Dvar_RegisterFloat_f_VAR;
    static cmd_function_s Dvar_SetU_f_VAR;
    static cmd_function_s Dvar_List_f_VAR;
    static cmd_function_s Dvar_Dump_f_VAR;

    Cmd_AddCommandInternal("toggle", Dvar_Toggle_f, &Dvar_Toggle_f_VAR);
    Cmd_AddCommandInternal("togglep", Dvar_TogglePrint_f, &Dvar_TogglePrint_f_VAR);
    Cmd_AddCommandInternal("set", Dvar_Set_f, &Dvar_Set_f_VAR);
    Cmd_AddCommandInternal("sets", Dvar_SetS_f, &Dvar_SetS_f_VAR);
    Cmd_AddCommandInternal("seta", Dvar_SetA_f, &Dvar_SetA_f_VAR);
    Cmd_AddCommandInternal("setfromdvar", Dvar_SetFromDvar_f, &Dvar_SetFromDvar_f_VAR);
    Cmd_AddCommandInternal("setfromlocString", Dvar_SetFromLocalizedStr_f, &Dvar_SetFromLocalizedStr_f_VAR);
    Cmd_AddCommandInternal("setdvartotime", Dvar_SetToTime_f, &Dvar_SetToTime_f_VAR);
    Cmd_AddCommandInternal("reset", Dvar_Reset_f, &Dvar_Reset_f_VAR);
    Cmd_AddCommandInternal("dvar_bool", Dvar_RegisterBool_f, &Dvar_RegisterBool_f_VAR);
    Cmd_AddCommandInternal("dvar_int", Dvar_RegisterInt_f, &Dvar_RegisterInt_f_VAR);
    Cmd_AddCommandInternal("dvar_float", Dvar_RegisterFloat_f, &Dvar_RegisterFloat_f_VAR);
    Cmd_AddCommandInternal("setu", Dvar_SetU_f, &Dvar_SetU_f_VAR);
    Cmd_AddCommandInternal("dvarlist", Dvar_List_f, &Dvar_List_f_VAR);
    Cmd_AddCommandInternal("dvardump", Dvar_Dump_f, &Dvar_Dump_f_VAR);
}

