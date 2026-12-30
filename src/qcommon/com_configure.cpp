// The settings for this computer from configure_mp.csv, at the first start and when the computer or the table changes.

#include <universal/q_shared.h>
#include <qcommon/qcommon.h>
#include <qcommon/cmd.h>
#include <qcommon/com_playerprofile.h>
#include <universal/q_parse.h>
#include <database/db_consolation.h>
#include <win32/win_local.h>
#include <win32/win_configure.h>
#include <win32/win_localize.h>

#include "com_configure.h"

#include <windows.h>

#include <cfloat>
#include <climits>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace qos
{

constexpr int MAX_CONFIGURE_DVARS = 64;
constexpr int MAX_CONFIGURE_STRING = 32;
using DvarTexts = char[MAX_CONFIGURE_DVARS][32];

static const dvar_t *s_cpuGHz;
static const dvar_t *s_sysMB;
static const dvar_t *s_gpu;
static const dvar_t *s_configSum;

// jb_mp_s: 0x102451E0. The base's Sys_RegisterInfoDvars has the CODOL dvars.
static void RegisterInfoDvars()
{
    constexpr uint32_t flags = DVAR_ARCHIVE | DVAR_INIT;
    s_cpuGHz = Dvar_RegisterFloat("sys_cpuGHz", 0.0f, -FLT_MAX, FLT_MAX, flags, "CPU speed");
    s_sysMB = Dvar_RegisterInt("sys_sysMB", 0, INT_MIN, INT_MAX, flags, "Physical memory in the system");
    s_gpu = Dvar_RegisterString("sys_gpu", "", flags, "GPU description");
    s_configSum = Dvar_RegisterInt("sys_configSum", 0, INT_MIN, INT_MAX, flags, "Configuration checksum");
    for (const dvar_t *dvar : { s_cpuGHz, s_sysMB, s_gpu, s_configSum })
        Dvar_AddConfigFlags(dvar, DVAR_CONFIG_MACHINE);
}

static SysInfo GetInfo()
{
    SysInfo info;
    Sys_GetInfo(&info);
    return info;
}

// jb_mp_s: 0x102452B0
static void ArchiveInfo(int32_t checksum)
{
    const SysInfo info = GetInfo();
    RegisterInfoDvars();
    Dvar_SetFloat(s_cpuGHz, (float)info.configureGHz);
    Dvar_SetInt(s_sysMB, info.sysMB);
    Dvar_SetString(s_gpu, info.gpuDescription);
    Dvar_SetInt(s_configSum, checksum);
}

static bool AskToConfigure(const char *title, const char *body)
{
    // SUQOS: DEVIATION - a test run has nobody to answer: it takes the new settings.
    if (Com_IsUnattended())
        return true;
    return MessageBoxA(GetActiveWindow(), Win_LocalizeRef(body), Win_LocalizeRef(title), MB_ICONINFORMATION | MB_YESNO) == IDYES;
}

// jb_mp_s: 0x10245780
// SUQOS: DEVIATION - the DLL compares the name of the card with strcmp, but a config from the disk is run in lower case
// (0x103F4BD0). So it asks at every start; this does not.
static bool HasInfoChanged(int32_t checksum)
{
    const SysInfo info = GetInfo();
    RegisterInfoDvars();
    const double archived = s_cpuGHz->current.value;
    const bool cpuChanged = archived > info.configureGHz * 1.1f || archived < info.configureGHz * 0.9f;
    if (!cpuChanged && s_sysMB->current.integer <= info.sysMB + 32 && s_sysMB->current.integer >= info.sysMB - 32
        && !I_stricmp(s_gpu->current.string, info.gpuDescription))
        return false;
    ArchiveInfo(checksum);
    return AskToConfigure("WIN_COMPUTER_CHANGE_TITLE", "WIN_COMPUTER_CHANGE_BODY");
}

static const char *ReadTable()
{
    const char *text = cmd_readRawFile ? cmd_readRawFile("configure_mp.csv") : nullptr;
    if (!text)
        Com_Error(ERR_FATAL, "EXE_ERR_NOT_FOUND\x15 configure_mp.csv");
    return text;
}

static int32_t TableChecksum(const char *text)
{
    uint32_t sum = 0;
    for (; *text; ++text)
        sum = (uint32_t)(int32_t)(int8_t)*text + 31337u * sum;
    return (int32_t)(sum & 0xFFFFFFF) + 1;
}

// jb_mp_s: 0x103F8AE0
static bool HasTableChanged(int32_t checksum)
{
    RegisterInfoDvars();
    const int32_t archived = s_configSum->current.integer;
    // jb_mp_s: 0x10245740
    const bool changed = archived && archived != checksum
        && AskToConfigure("WIN_CONFIGURE_UPDATED_TITLE", "WIN_CONFIGURE_UPDATED_BODY");
    if (archived != checksum)
        Dvar_SetInt(s_configSum, checksum);
    return changed;
}

static int Com_GetConfigureDvarNames(const char **text, char (*dvarNames)[32])
{
    for (int dvarCount = 0; ; ++dvarCount)
    {
        const char *token = Com_ParseOnLine(text)->token;
        if (!*text)
            Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: unexpected end-of-file");
        if (!*token)
            return dvarCount;
        if (strlen(token) > MAX_CONFIGURE_STRING - 1)
        {
            Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: dvar name \"%s\" longer than %i\n", token,
                MAX_CONFIGURE_STRING - 1);
        }
        if (dvarCount >= MAX_CONFIGURE_DVARS)
            Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: more than %i dvars\n", MAX_CONFIGURE_DVARS);
        I_strncpyz(dvarNames[dvarCount], token, MAX_CONFIGURE_STRING);
    }
}

// jb_mp_s: 0x103F7A60
static void Com_GetConfigureDvarValues(int dvarCount, const char **text, char (*dvarValues)[32])
{
    const char *token;

    for (int dvarIndex = 0; dvarIndex < dvarCount; ++dvarIndex)
    {
        token = Com_ParseOnLine(text)->token;
        if (!*text)
            Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: unexpected end-of-file");
        if (!*token)
            Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: missing entry in dvar value column %i\n", dvarIndex);
        if (strlen(token) > MAX_CONFIGURE_STRING - 1)
        {
            Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: entry '%s' in dvar value column %i is longer than %i\n", token,
                dvarIndex, MAX_CONFIGURE_STRING - 1);
        }
        if (dvarValues)
            I_strncpyz(dvarValues[dvarIndex], token, MAX_CONFIGURE_STRING);
    }
    token = Com_ParseOnLine(text)->token;
    if (*token)
        Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: extra dvar value column(s): value = %s\n", token);
}

static void SetDvars(int count, const DvarTexts &names, const DvarTexts &values)
{
    for (int i = 0; i < count; ++i)
    {
        if (Dvar_FindVar(names[i]))
            Dvar_SetFromStringByNameFromSource(names[i], values[i], DVAR_SOURCE_EXTERNAL);
        else
            Dvar_RegisterString(names[i], values[i], DVAR_EXTERNAL, "External Dvar");
    }
}

// jb_mp_s: 0x103F80A0
static bool SetRecommendedCpu(double cpuGHz, int32_t sysMB, const char **text)
{
    DvarTexts names, values, bestValues;
    int count = 0;
    double bestGHz = -1.0;
    int32_t bestMB = 0;
    bool found = false;

    while (true)
    {
        const char *token = Com_Parse(text)->token;
        if (!*text)
            break;
        if (!*token || *token == '#')
        {
            Com_SkipRestOfLine(text);
            continue;
        }
        if (!I_stricmp(token, "gpu"))
        {
            Com_UngetToken();
            break;
        }
        if (!count)
        {
            if (I_stricmp(token, "cpu ghz"))
                Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: \"cpu ghz\" should be the first column\n");
            if (I_stricmp(Com_ParseOnLine(text)->token, "sys mb"))
                Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: \"sys mb\" should be the second column\n");
            count = Com_GetConfigureDvarNames(text, names);
            continue;
        }
        const double rowGHz = atof(token);
        if (rowGHz < 0.0)
            Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: cpu ghz %g not allowed to be less than 0\n", rowGHz);
        const int32_t rowMB = atoi(Com_ParseOnLine(text)->token);
        if (rowMB < 128)
            Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: sys mb %i not allowed to be less than 128\n", rowMB);
        const bool isBetter = cpuGHz >= rowGHz && sysMB >= rowMB
            && (rowGHz > bestGHz || (rowGHz == bestGHz && bestMB < rowMB));
        Com_GetConfigureDvarValues(count, text, values);
        if (isBetter)
        {
            bestGHz = rowGHz;
            bestMB = rowMB;
            memcpy(bestValues, values, sizeof(bestValues));
            found = true;
        }
    }
    if (!found)
        return false;
    Com_Printf(CON_CHANNEL_SYSTEM, "configure_mp.csv: using CPU configuration %.0f GHz %i MB\n", bestGHz, bestMB);
    Cbuf_AddText(0, "exec configure_mp.cfg");
    Cbuf_Execute(0, 0);
    SetDvars(count, names, bestValues);
    return true;
}

// The settings for the first name that fits this graphics card. Their number, 0 when there is none.
static int ReadGpuSettings(const char *gpuDescription, const char **text, DvarTexts &names, DvarTexts &values)
{
    if (I_stricmp(Com_Parse(text)->token, "gpu"))
    {
        Com_UngetToken();
        return 0;
    }
    const int count = Com_GetConfigureDvarNames(text, names);
    bool found = false;
    while (true)
    {
        const char *token = Com_Parse(text)->token;
        if (!*text)
            return found ? count : 0;
        if (!*token || *token == '#')
        {
            Com_SkipRestOfLine(text);
            continue;
        }
        if (found || !Com_DoesGpuStringMatch(token, gpuDescription))
        {
            Com_GetConfigureDvarValues(count, text, nullptr);
            continue;
        }
        Com_Printf(CON_CHANNEL_SYSTEM, "configure_mp.csv: using GPU configuration \"%s\"\n", token);
        Com_GetConfigureDvarValues(count, text, values);
        found = true;
    }
}

// jb_mp_s: 0x103F7DB0
static bool SetRecommendedGpu(const char *gpuDescription, const char **text)
{
    DvarTexts names, values;
    const int count = ReadGpuSettings(gpuDescription, text, names, values);
    SetDvars(count, names, values);
    return count > 0;
}

// Only the part for the graphics card: in the DLL it takes the place of that for the processor.
std::vector<std::pair<std::string, std::string>> Com_GetRecommendedSettings()
{
    Com_Printf(CON_CHANNEL_SYSTEM, "========= getting best configuration\n");
    const SysInfo info = GetInfo();
    const char *text = ReadTable();
    Com_BeginParseSession("configure_mp.csv");
    Com_SetCSV(1);
    while (true)
    {
        const char *const token = Com_Parse(&text)->token;
        if (!text)
            break;
        if (!I_stricmp(token, "gpu"))
        {
            Com_UngetToken();
            break;
        }
        Com_SkipRestOfLine(&text);
    }
    DvarTexts names, values;
    const int count = text ? ReadGpuSettings(info.gpuDescription, &text, names, values) : 0;
    Com_EndParseSession();
    std::vector<std::pair<std::string, std::string>> settings;
    for (int i = 0; i < count; ++i)
        settings.emplace_back(names[i], values[i]);
    return settings;
}

// jb_mp_s: 0x103F8760
static void SetRecommended()
{
    Com_Printf(CON_CHANNEL_SYSTEM, "========= autoconfigure\n");
    const SysInfo info = GetInfo();
    const double cpuGHz = info.configureGHz * 1.02;
    const int32_t sysMB = info.sysMB >= 128 ? info.sysMB + 8 : 128;
    const char *table = ReadTable();
    const char *text = table;
    Com_BeginParseSession("configure_mp.csv");
    Com_SetCSV(1);
    if (!SetRecommendedCpu(cpuGHz, sysMB, &text))
        Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: \x14" "EXE_ERR_COULDNT_CONFIGURE\x15 %.0f GHz %i MB\n", info.configureGHz, info.sysMB);
    if (!SetRecommendedGpu(info.gpuDescription, &text))
        Com_Error(ERR_FATAL, "\x15" "configure_mp.csv: \x14" "EXE_ERR_COULDNT_CONFIGURE\x15 \"%s\"\n", info.gpuDescription);
    Com_EndParseSession();
    ArchiveInfo(TableChecksum(table));
}

// jb_mp_s: 0x103F9ABA, in Com_Init_Try_Block_Function
void Com_Configure()
{
    const dvar_t *recommendedSet = Dvar_RegisterBool("com_recommendedSet", false, DVAR_ARCHIVE, "Use recommended settings");
    Dvar_AddConfigFlags(recommendedSet, DVAR_CONFIG_MACHINE);
    const int32_t checksum = TableChecksum(ReadTable());
    if (!recommendedSet->current.enabled || HasTableChanged(checksum))
    {
        SetRecommended();
        Dvar_SetBool(recommendedSet, true);
    }
    if (HasInfoChanged(checksum))
        SetRecommended();

    // r_lodScale follows r_lodScaleParam: the DLL's table (0x104BC080) has 1.0 for all three values.
    // The Client mod keeps what the player has set.
    if (!Dvar_FindVar("r_lodScale"))
        Dvar_RegisterString("r_lodScale", "1", DVAR_EXTERNAL, "External Dvar");
    else if (!qos::DB_UsesConsolation())
        Dvar_SetFloatByName("r_lodScale", 1.0f);
}

} // namespace qos
