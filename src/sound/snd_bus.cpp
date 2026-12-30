// src/snd.cpp of the original: the bus file, and the console commands for the equalizer and the room

#include "snd_local.h"

#include <database/zone/load_menu.h>
#include <database/zone/zone_registry.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace qos
{

constexpr const char *BUS_FILE = "soundaliases/bus.def";

// jb_mp_s: 0x1055FE34
const char *const snd_eqTypeStrings[] = { "lowpass", "highpass", "lowshelf", "highshelf", "bell", nullptr };

// jb_mp_s: 0x1055FE50. The numbers are EAX's room types.
const char *const snd_roomStrings[] = {
    "generic",
    "paddedcell",
    "room",
    "bathroom",
    "livingroom",
    "stoneroom",
    "auditorium",
    "concerthall",
    "cave",
    "arena",
    "hangar",
    "carpetedhallway",
    "hallway",
    "stonecorridor",
    "alley",
    "forest",
    "city",
    "mountains",
    "quarry",
    "plain",
    "parkinglot",
    "sewerpipe",
    "underwater",
    "drugged",
    "dizzy",
    "psychotic",
    nullptr,
};

static int32_t FindString(const char *const *strings, const char *string)
{
    for (int32_t i = 0; strings[i]; ++i)
        if (SND_NamesEqual(string, strings[i]))
            return i;
    return -1;
}

static void PrintStrings(const char *const *strings)
{
    for (; *strings; ++strings)
        SND_Printf(CON_CHANNEL_SOUND, "  %s\n", *strings);
}

// jb_mp_s: 0x103FF0F0
int32_t SND_RoomtypeFromString(const char *string)
{
    const int32_t roomtype = FindString(snd_roomStrings, string);
    if (roomtype >= 0)
        return roomtype;
    SND_Printf(CON_CHANNEL_SOUND, "invalid roomtype string '%s', it must be one of the following strings:\n", string);
    PrintStrings(snd_roomStrings);
    return 0;
}

// jb_mp_s: 0x103FF060
static SND_EQTYPE SND_EqTypeFromString(const char *string)
{
    const int32_t type = FindString(snd_eqTypeStrings, string);
    if (type >= 0)
        return (SND_EQTYPE)type;
    SND_Printf(CON_CHANNEL_SOUND, "invalid eq type string '%s', it must be one of the following strings:\n", string);
    PrintStrings(snd_eqTypeStrings);
    return SND_EQTYPE_COUNT;
}

// ---------------------------------------------------------------------------------------------------------------------
// The bus file

// The next value of a line, as the original's parser gives it in its mode for comma separated files: without the
// spaces around it, quotes kept together, empty at the end of the line.
static std::string NextValue(const char **line)
{
    const char *c = *line;
    while (*c == ' ' || *c == '\t')
        ++c;
    std::string value;
    if (*c == '"')
    {
        for (++c; *c; ++c)
        {
            if (*c == '"' && *++c != '"')
                break;
            value += *c;
        }
        while (*c && *c != ',')
            ++c;
    }
    else
    {
        while (*c && *c != ',')
            value += *c++;
        while (!value.empty() && (value.back() == ' ' || value.back() == '\t'))
            value.pop_back();
    }
    *line = *c == ',' ? c + 1 : c;
    return value;
}

// jb_mp_s: 0x103FED70
static bool ParseChoice(const std::string &value, const char *yes, const char *no, bool standard)
{
    if (value.empty())
        return standard;
    if (SND_NamesEqual(value.c_str(), yes))
        return true;
    if (SND_NamesEqual(value.c_str(), no))
        return false;
    SND_PrintWarning(CON_CHANNEL_SOUND, "WARNING: unknown value (%s), should be either '%s' or '%s'.  using default: %d.\n", value.c_str(), yes,
        no, standard);
    return standard;
}

static int32_t ParseMaxVoices(const std::string &value, const char *name)
{
    if (value.empty())
        return SND_MAX_CHANNELS;
    const int32_t maxVoices = atoi(value.c_str());
    if (maxVoices <= 0)
    {
        SND_PrintWarning(CON_CHANNEL_SOUND, "WARNING: bus '%s' has nonnumeric or negative value (%s) in file [%s], defaulting to 0.\n", name,
            value.c_str(), BUS_FILE);
        return 0;
    }
    if (maxVoices > SND_MAX_CHANNELS)
    {
        SND_PrintWarning(CON_CHANNEL_SOUND,
            "WARNING: max number (%d) of voices exceeded for channel '%s' in file [%s], defaulting to max.\n", SND_MAX_CHANNELS, name, BUS_FILE);
        return SND_MAX_CHANNELS;
    }
    return maxVoices;
}

static snd_voicelimit_t ParseVoiceLimit(const std::string &value, const char *name)
{
    if (value.empty() || SND_NamesEqual(value.c_str(), "softest"))
        return SND_VOICELIMIT_SOFTEST;
    if (SND_NamesEqual(value.c_str(), "oldest"))
        return SND_VOICELIMIT_OLDEST;
    if (SND_NamesEqual(value.c_str(), "reject"))
        return SND_VOICELIMIT_REJECT;
    SND_PrintWarning(CON_CHANNEL_SOUND,
        "WARNING: bus '%s' has invalid voice limit technique (%s) in file [%s], defaulting to 'softest'.\n", name, value.c_str(), BUS_FILE);
    return SND_VOICELIMIT_SOFTEST;
}

// jb_mp_s: 0x10402B60
// name, volumemod, restricted, pausable, timescaled, maxvoices, voicelimittype, drylevel, shockbusname
void SND_ParseBusFile(const char *text)
{
    g_snd.busCount = 0;
    while (*text)
    {
        const char *end = text + strcspn(text, "\r\n");
        const std::string lineText(text, end);
        text = end;
        while (*text == '\r' || *text == '\n')
            ++text;

        const char *line = lineText.c_str();
        const std::string name = NextValue(&line);
        if (name.empty() || name[0] == '#')
            continue;
        if (name.size() > SND_MAX_BUS_NAME)
            SND_Error("bus name too long (max chars %d): %s in file [%s].\n", SND_MAX_BUS_NAME, name.c_str(), BUS_FILE);
        if (g_snd.busCount == SND_MAX_BUSES)
            SND_Error("bus definition file exceeded max number of buses (%d).\n", SND_MAX_BUSES);
        // The volume of the bus: whoever made the zones put it into the volumes of the aliases.
        NextValue(&line);

        snd_bus_t *bus = &g_snd.buses[g_snd.busCount++];
        *bus = {};
        bus->restricted = ParseChoice(NextValue(&line), "restricted", "unrestricted", true);
        bus->pausable = ParseChoice(NextValue(&line), "pause", "nopause", true);
        bus->timescaled = ParseChoice(NextValue(&line), "timescaled", "nottimescaled", true);
        bus->maxVoices = ParseMaxVoices(NextValue(&line), name.c_str());
        bus->voiceLimit = ParseVoiceLimit(NextValue(&line), name.c_str());
        bus->fullDryLevel = ParseChoice(NextValue(&line), "fulldrylevel", "", false);
        std::string shockName = NextValue(&line);
        if (shockName.size() > SND_MAX_BUS_NAME)
            SND_Error("shock bus name for '%s' is too long (max chars %d): %s in file [%s].\n", name.c_str(), SND_MAX_BUS_NAME,
                shockName.c_str(), BUS_FILE);
        if (shockName.empty())
            shockName = name;
        snprintf(bus->name, sizeof(bus->name), "%s", name.c_str());
        snprintf(bus->shockName, sizeof(bus->shockName), "%s", shockName.c_str());
        bus->isMusic = SND_NamesEqual("music", name.c_str());
    }
}

// jb_mp_s: 0x10403430
void SND_LoadBusFile()
{
    const RawFile *file = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, BUS_FILE);
    if (!file || !file->buffer)
        SND_Error("unable to load bus file [%s].\n", BUS_FILE);
    SND_ParseBusFile(file->buffer);
}

// ---------------------------------------------------------------------------------------------------------------------
// Commands

constexpr int32_t EQ_INDEX_COUNT = 2; // accepted, though there is one set

static const char *Argument(int32_t argc, const char *const *argv, int32_t index)
{
    return index < argc ? argv[index] : "";
}

// jb_mp_s: 0x103FEF70
static bool SND_ParseChannelAndBand(int32_t argc, const char *const *argv, int32_t *bus, int32_t *eqIndex, int32_t *band)
{
    const char *busName = Argument(argc, argv, 1);
    *bus = SND_GetBusFromName(busName);
    if (*bus < 0)
    {
        SND_Printf(CON_CHANNEL_SOUND, "Unknown bus name (%s), please check bus definitions file\n", busName);
        return false;
    }
    *eqIndex = atoi(Argument(argc, argv, 2));
    if ((uint32_t)*eqIndex >= EQ_INDEX_COUNT)
    {
        SND_Printf(CON_CHANNEL_SOUND, "invalid 'eqIndex' %i, must be >= 0 and < %i\n", *eqIndex, EQ_INDEX_COUNT);
        return false;
    }
    *band = atoi(Argument(argc, argv, 3));
    if ((uint32_t)*band >= SND_EQ_BANDS)
    {
        SND_Printf(CON_CHANNEL_SOUND, "invalid 'band' %i, must be >= 0 and < %i\n", *band, SND_EQ_BANDS);
        return false;
    }
    return true;
}

// jb_mp_s: 0x103FF720
static void SND_SetEq_f(int32_t argc, const char *const *argv)
{
    if (argc != 8)
    {
        SND_Printf(CON_CHANNEL_SOUND,
            "USAGE: snd_setEq <const char *busName> <int eqIndex> <int band> <const char *type> <float gain> <float freq> <float q>\n");
        SND_PrintEqParams();
        return;
    }
    int32_t bus, eqIndex, band;
    if (!SND_ParseChannelAndBand(argc, argv, &bus, &eqIndex, &band))
        return;
    const SND_EQTYPE type = SND_EqTypeFromString(argv[4]);
    if (type == SND_EQTYPE_COUNT)
        return;
    const float gain = (float)atof(argv[5]);
    const float freq = (float)atof(argv[6]);
    if (freq < 0.0f || freq > 20000.0f)
    {
        SND_Printf(CON_CHANNEL_SOUND, "invalid 'freq' %f, must be >= 0 and <= %i\n", freq, 20000);
        return;
    }
    const float q = (float)atof(argv[7]);
    if (q <= 0.0f)
    {
        SND_Printf(CON_CHANNEL_SOUND, "invalid 'q' %f, must be > 0\n", q);
        return;
    }
    SND_SetEqParams(bus, eqIndex, band, type, gain, freq, q);
}

// jb_mp_s: 0x103FF640
static void SND_SetEqFreq_f(int32_t argc, const char *const *argv)
{
    if (argc != 5)
    {
        SND_Printf(CON_CHANNEL_SOUND, "USAGE: snd_setEqFreq <const char *busName> <int eqIndex> <int band> <float freq>\n");
        return;
    }
    int32_t bus, eqIndex, band;
    if (!SND_ParseChannelAndBand(argc, argv, &bus, &eqIndex, &band))
        return;
    const float freq = (float)atof(argv[4]);
    if (freq < 0.0f || freq > 20000.0f)
    {
        SND_Printf(CON_CHANNEL_SOUND, "invalid 'freq' %f, must be >= 0 and < %i\n", freq, 20000);
        return;
    }
    g_snd.eq[band][bus].freq = freq;
    g_snd.eq[band][bus].enabled = true;
}

// jb_mp_s: 0x103FF510
static void SND_SetEqGain_f(int32_t argc, const char *const *argv)
{
    if (argc != 5)
    {
        SND_Printf(CON_CHANNEL_SOUND, "USAGE: snd_setEqGain <const char *busName> <int eqIndex> <int band> <float gain>\n");
        return;
    }
    int32_t bus, eqIndex, band;
    if (!SND_ParseChannelAndBand(argc, argv, &bus, &eqIndex, &band))
        return;
    g_snd.eq[band][bus].gain = (float)atof(argv[4]);
    g_snd.eq[band][bus].enabled = true;
}

// jb_mp_s: 0x103FF440
static void SND_SetEqQ_f(int32_t argc, const char *const *argv)
{
    if (argc != 5)
    {
        SND_Printf(CON_CHANNEL_SOUND, "USAGE: snd_setEqQ <const char *busName> <int eqIndex> <int band> <float q>\n");
        return;
    }
    int32_t bus, eqIndex, band;
    if (!SND_ParseChannelAndBand(argc, argv, &bus, &eqIndex, &band))
        return;
    const float q = (float)atof(argv[4]);
    if (q <= 0.0f)
    {
        SND_Printf(CON_CHANNEL_SOUND, "invalid 'q' %f, must be > 0\n", q);
        return;
    }
    g_snd.eq[band][bus].q = q;
    g_snd.eq[band][bus].enabled = true;
}

// jb_mp_s: 0x103FF5B0
static void SND_SetEqType_f(int32_t argc, const char *const *argv)
{
    if (argc != 5)
    {
        SND_Printf(CON_CHANNEL_SOUND, "USAGE: snd_setEqType <const char *busName> <int eqIndex> <int band> <const char *type>\n");
        return;
    }
    int32_t bus, eqIndex, band;
    if (!SND_ParseChannelAndBand(argc, argv, &bus, &eqIndex, &band))
        return;
    const SND_EQTYPE type = SND_EqTypeFromString(argv[4]);
    if (type == SND_EQTYPE_COUNT)
        return;
    g_snd.eq[band][bus].type = type;
    g_snd.eq[band][bus].enabled = true;
}

// jb_mp_s: 0x103FEEA0, 0x103FEDD0, 0x103FEE10
static void SND_DeactivateEq_f(int32_t argc, const char *const *argv)
{
    if (argc < 2 || argc > 4)
    {
        SND_Printf(CON_CHANNEL_SOUND, "USAGE: snd_deactivateEq <int eqIndex> [(optional) const char *busName] [(optional) int band]\n");
        return;
    }
    const int32_t eqIndex = atoi(argv[1]);
    if ((uint32_t)eqIndex >= EQ_INDEX_COUNT)
    {
        SND_Printf(CON_CHANNEL_SOUND, "invalid 'eqIndex' %i, must be >= 0 and < %i\n", eqIndex, EQ_INDEX_COUNT);
        return;
    }
    if (argc == 2)
    {
        for (int32_t bus = 0; bus < g_snd.busCount; ++bus)
            for (int32_t band = 0; band < SND_EQ_BANDS; ++band)
                SND_DisableEq(bus, eqIndex, band);
        return;
    }
    int32_t firstBand = 0;
    int32_t lastBand = SND_EQ_BANDS - 1;
    if (argc == 4)
    {
        firstBand = lastBand = atoi(argv[3]);
        if ((uint32_t)firstBand >= SND_EQ_BANDS)
        {
            SND_Printf(CON_CHANNEL_SOUND, "invalid 'band' %i, must be >= 0 and < %i\n", firstBand, SND_EQ_BANDS);
            return;
        }
    }
    const int32_t bus = SND_GetBusFromName(argv[2]);
    if (bus < 0)
    {
        SND_PrintError("Unknown bus name (%s), please check bus definitions file\n", argv[2]);
        return;
    }
    for (int32_t band = firstBand; band <= lastBand; ++band)
        SND_DisableEq(bus, eqIndex, band);
}

// jb_mp_s: 0x103FF180
static bool SND_ValidateEnvEffectsPriorityValue(const char *string, int32_t *priority)
{
    static const char *const names[SND_ENVEFFECTSPRIO_COUNT] = { "none", "level", "shellshock" };
    for (int32_t i = SND_ENVEFFECTSPRIO_LEVEL; i < SND_ENVEFFECTSPRIO_COUNT; ++i)
    {
        if (!SND_NamesEqual(string, names[i]))
            continue;
        *priority = i;
        return true;
    }
    SND_Printf(CON_CHANNEL_SOUND, "invalid priority string '%s', it must be one of the following strings:\n", string);
    for (int32_t i = SND_ENVEFFECTSPRIO_LEVEL; i < SND_ENVEFFECTSPRIO_COUNT; ++i)
        SND_Printf(CON_CHANNEL_SOUND, "  %s\n", names[i]);
    return false;
}

// jb_mp_s: 0x103FF950
static void SND_SetEnvironmentEffects_f(int32_t argc, const char *const *argv)
{
    if (argc != 6)
    {
        SND_Printf(CON_CHANNEL_SOUND,
            "USAGE: snd_setEnvironmentEffects <const char *priority> <const char *roomstring> <float drylevel> <float wetlevel> <int fademsec>\n");
        return;
    }
    int32_t priority;
    if (!SND_ValidateEnvEffectsPriorityValue(argv[1], &priority))
        return;
    if (!SND_RoomtypeFromString(argv[2]) && !SND_NamesEqual(argv[2], snd_roomStrings[0]))
        return;
    const float drylevel = (float)atof(argv[3]);
    if (drylevel < 0.0f || drylevel > 1.0f)
    {
        SND_Printf(CON_CHANNEL_SOUND, "invalid 'drylevel' %g, must be in the range of 0.0-1.0\n", drylevel);
        return;
    }
    const float wetlevel = (float)atof(argv[4]);
    if (wetlevel < 0.0f || wetlevel > 1.0f)
    {
        SND_Printf(CON_CHANNEL_SOUND, "invalid 'wetlevel' %g, must be in the range of 0.0-1.0\n", wetlevel);
        return;
    }
    const int32_t fademsec = atoi(argv[5]);
    if (fademsec < 0)
    {
        SND_Printf(CON_CHANNEL_SOUND, "invalid 'fademsec' %i, must be greater than or equal to zero\n", fademsec);
        return;
    }
    SND_SetEnvironmentEffects(priority, argv[2], drylevel, wetlevel, fademsec);
}

// jb_mp_s: 0x103FF8C0
static void SND_DeactivateEnvironmentEffects_f(int32_t argc, const char *const *argv)
{
    if (argc != 3)
    {
        SND_Printf(CON_CHANNEL_SOUND, "USAGE: snd_deactivateEnvironmentEffects <int priority> <int fademsec>\n");
        return;
    }
    int32_t priority;
    if (!SND_ValidateEnvEffectsPriorityValue(argv[1], &priority))
        return;
    const int32_t fademsec = atoi(argv[2]);
    if (fademsec < 0)
    {
        SND_Printf(CON_CHANNEL_SOUND, "invalid 'fademsec' %i, must be greater than or equal to zero\n", fademsec);
        return;
    }
    SND_DeactivateEnvironmentEffects(priority, fademsec);
}

// jb_mp_s: 0x104006A0, 0x103FD200
static void SND_PlayLocal_f(int32_t argc, const char *const *argv)
{
    if (argc < 2 || argc > 5)
    {
        SND_Printf(0, "USAGE: %s <sndalias> [<dist> <yaw> <pitch>]\n", Argument(argc, argv, 0));
        return;
    }
    const float dist = argc > 2 ? (float)atof(argv[2]) : 100.0f;
    const float yaw = argc > 3 ? (float)atof(argv[3]) : 0.0f;
    const float pitch = argc > 4 ? (float)atof(argv[4]) : 0.0f;
    // The DLL draws one more alias before this one and forgets it.
    Com_PickSoundAlias(argv[1]);
    const snd_alias_t *alias = Com_PickSoundAlias(argv[1]);
    if (!alias)
    {
        SND_Printf(14, "Couldn't find sound alias \"%s\".\n", argv[1]);
        return;
    }
    constexpr float RADIANS = 0.017453292f;
    const snd_listener &listener = g_snd.listeners[0];
    const float listenerYaw =
        listener.axis[0][0] != 0.0f || listener.axis[0][1] != 0.0f ? atan2f(listener.axis[0][1], listener.axis[0][0]) : 0.0f;
    const float turn = listenerYaw - yaw * RADIANS;
    const float tilt = -pitch * RADIANS;
    const float org[3] = {
        listener.origin[0] + cosf(tilt) * cosf(turn) * dist,
        listener.origin[1] + cosf(tilt) * sinf(turn) * dist,
        listener.origin[2] - sinf(tilt) * dist,
    };
    SND_PlaySoundAlias(alias, 0, org, 0, SND_SYSTEM_CGAME);
    SND_Printf(14, "Playing local sound alias \"%s\" at (%.2f, %.2f, %.2f).\n", argv[1], org[0], org[1], org[2]);
    if (!g_sndHost.addDebugLine || !g_sndHost.addDebugString)
        return;
    static const float color[4] = { 0.7f, 0.7f, 0.0f, 1.0f };
    const float scale = dist >= 400.0f ? 1.5f : 0.5f;
    for (int32_t i = 0; i < 3; ++i)
    {
        float start[3] = { org[0], org[1], org[2] };
        float end[3] = { org[0], org[1], org[2] };
        start[i] += scale * 5.0f;
        end[i] -= scale * 5.0f;
        g_sndHost.addDebugLine(start, end, color, 200);
    }
    g_sndHost.addDebugString(org, color, scale, argv[1], 200);
}

struct SndCommand
{
    const char *name;
    SndCommandFunction function;
};
static const SndCommand s_commands[] = {
    { "snd_setEnvironmentEffects", SND_SetEnvironmentEffects_f },
    { "snd_deactivateEnvironmentEffects", SND_DeactivateEnvironmentEffects_f },
    { "snd_playLocal", SND_PlayLocal_f },
    { "snd_setEq", SND_SetEq_f },
    { "snd_setEqFreq", SND_SetEqFreq_f },
    { "snd_setEqGain", SND_SetEqGain_f },
    { "snd_setEqQ", SND_SetEqQ_f },
    { "snd_setEqType", SND_SetEqType_f },
    { "snd_deactivateEq", SND_DeactivateEq_f },
};

void SND_AddCommands()
{
    if (g_sndHost.addCommand)
        for (const SndCommand &command : s_commands)
            g_sndHost.addCommand(command.name, command.function);
}

void SND_RemoveCommands()
{
    if (g_sndHost.removeCommand)
        for (const SndCommand &command : s_commands)
            g_sndHost.removeCommand(command.name);
}

} // namespace qos
