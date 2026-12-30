// The commands of the server's console. jb_mp_s: 0x10454DE0

#include "g_dvars.h"
#include "g_local.h"

#include "server/net_host.h"

#include <cstdlib>
#include <cstring>
#include <iterator>

namespace qos
{

constexpr int32_t MAX_IPFILTERS = 1024;
constexpr int32_t CON_CHANNEL_DONTFILTER = 0;
constexpr int32_t CON_CHANNEL_SERVER = 15;

// The list is kept, but nothing in the DLL asks it whether someone may join.
struct ipFilter_t
{
    uint8_t mask[4];
    uint8_t compare[4]; // all 255: free
};
static ipFilter_t s_ipFilters[MAX_IPFILTERS]; // 0x11A3BC58
static int32_t s_numIPFilters;

static bool IsFree(const ipFilter_t &filter)
{
    static const uint8_t none[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
    return memcmp(filter.compare, none, sizeof(none)) == 0;
}

static void SetFree(ipFilter_t *filter)
{
    memset(filter->compare, 0xFF, sizeof(filter->compare));
}

// A number that is 0 or missing fits all. jb_mp_s: 0x10454950
static bool StringToFilter(const char *text, ipFilter_t *filter)
{
    ipFilter_t result{};
    for (int32_t i = 0; i < 4; ++i)
    {
        if (*text < '0' || *text > '9')
        {
            gi.print(CON_CHANNEL_SERVER, va("Bad filter address: %s\n", text));
            return false;
        }
        char number[128];
        size_t length = 0;
        while (*text >= '0' && *text <= '9' && length < sizeof(number) - 1)
            number[length++] = *text++;
        number[length] = 0;
        result.compare[i] = (uint8_t)atoi(number);
        if (result.compare[i])
            result.mask[i] = 0xFF;
        if (!*text)
            break;
        ++text;
    }
    *filter = result;
    return true;
}

// jb_mp_s: 0x10454A20
static void UpdateIPBans()
{
    char list[1024] = "";
    for (int32_t i = 0; i < s_numIPFilters; ++i)
    {
        const uint8_t *const ip = s_ipFilters[i].compare;
        if (!IsFree(s_ipFilters[i]))
            strncat_s(list, va("%i.%i.%i.%i ", ip[0], ip[1], ip[2], ip[3]), _TRUNCATE);
    }
    gi.dvarSet(g_banIPs.name, list);
}

// jb_mp_s: 0x10454C20
static void AddIP(const char *text)
{
    int32_t i = 0;
    while (i < s_numIPFilters && !IsFree(s_ipFilters[i]))
        ++i;
    if (i == s_numIPFilters)
    {
        if (s_numIPFilters == MAX_IPFILTERS)
        {
            gi.print(CON_CHANNEL_SERVER, "IP filter list is full\n");
            return;
        }
        ++s_numIPFilters;
    }
    if (!StringToFilter(text, &s_ipFilters[i]))
        SetFree(&s_ipFilters[i]);
    UpdateIPBans();
}

// One without a space behind it is passed over, as in the DLL. jb_mp_s: 0x10454D40
void G_ProcessIPBans()
{
    char list[1024];
    strncpy_s(list, g_banIPs.current.string, _TRUNCATE);
    s_numIPFilters = 0;
    char *next = list;
    while (*next)
    {
        const char *const entry = next;
        next = strchr(next, ' ');
        if (!next)
            break;
        while (*next == ' ')
            *next++ = 0;
        if (*entry)
            AddIP(entry);
    }
}

// jb_mp_s: 0x10454AF0
static void Svcmd_RemoveIP_f(const NetArgs &args)
{
    if (args.Count() < 2)
    {
        gi.print(CON_CHANNEL_DONTFILTER, "Usage:  sv removeip <ip-mask>\n");
        return;
    }
    ipFilter_t filter;
    if (!StringToFilter(args[1], &filter))
        return;
    for (int32_t i = 0; i < s_numIPFilters; ++i)
    {
        if (memcmp(&s_ipFilters[i], &filter, sizeof(filter)) != 0)
            continue;
        SetFree(&s_ipFilters[i]);
        gi.print(CON_CHANNEL_DONTFILTER, "Removed.\n");
        UpdateIPBans();
        return;
    }
    gi.print(CON_CHANNEL_DONTFILTER, va("Didn't find %s.\n", args[1]));
}

// jb_mp_s: 0x10553398
static const char *const s_entityTypeNames[] = { "ET_GENERAL", "ET_PLAYER", "ET_PLAYER_SHADOW", "ET_PLAYER_CORPSE",
    "ET_ITEM", "ET_MISSILE", "ET_INVISIBLE", "ET_SCRIPTMOVER", "ET_SOUND_BLEND", "ET_FX", "ET_LOOP_FX",
    "ET_PRIMARY_LIGHT", "ET_MG42", "ET_HELICOPTER", "ET_PLANE", "ET_VEHICLE", "ET_VEHICLE_COLLMAP", "ET_VEHICLE_CORPSE",
    "ET_DOOR", "ET_ZONE_EMITTER", "ET_TRIGGER" };

// Not the first one. jb_mp_s: 0x104548B0
static void Svcmd_EntityList_f()
{
    for (int32_t i = 1; i < level.num_entities; ++i)
    {
        const gentity_t &ent = g_entities[i];
        if (!ent.r.inuse)
            continue;
        const uint32_t type = (uint32_t)ent.s.eType;
        gi.print(CON_CHANNEL_DONTFILTER, va("%3i: ", i));
        // SUQOS: DEVIATION - for an event the DLL reads behind the list.
        gi.print(CON_CHANNEL_DONTFILTER, va("'%s'", type < std::size(s_entityTypeNames) ? s_entityTypeNames[type] : "ET_EVENTS"));
        if (ent.classname)
            gi.print(CON_CHANNEL_DONTFILTER, va(", '%s'", SL_ConvertToString(ent.classname)));
        gi.print(CON_CHANNEL_DONTFILTER, "\n");
    }
}

// false: it is none of these. jb_mp_s: 0x10454DE0
bool ConsoleCommand(const NetArgs &args)
{
    const char *const command = args[0];
    if (_stricmp(command, "entitylist") == 0)
    {
        Svcmd_EntityList_f();
        return true;
    }
    if (_stricmp(command, "addip") == 0) // jb_mp_s: 0x10454CA0
    {
        if (args.Count() < 2)
            gi.print(CON_CHANNEL_DONTFILTER, "Usage:  addip <ip-mask>\n");
        else
            AddIP(args[1]);
        return true;
    }
    if (_stricmp(command, "removeip") == 0)
    {
        Svcmd_RemoveIP_f(args);
        return true;
    }
    if (_stricmp(command, "listip") == 0)
    {
        gi.addCommand("g_banIPs\n");
        return true;
    }
    if (atoi(gi.dvarString("dedicated")) && _stricmp(command, "say") == 0)
    {
        char text[1024];
        args.Join(1, text, sizeof(text));
        gi.sendServerCommand(-1, G_CMD_CAN_IGNORE, va("%c \"GAME_SERVER\x15: %s\"", 'e', text));
        return true;
    }
    return false;
}

} // namespace qos
