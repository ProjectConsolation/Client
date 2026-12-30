#include "g_dvars.h"
#include "g_local.h"

#include "xanim/xanim_math.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace qos
{

using namespace anim_math;

// ---- the entity string of the map ----

static const char *s_entityParsePoint; // 0x11A3DC58

static constexpr int32_t MAX_TOKEN_CHARS = 1024;

// The next word, without quotes. false at the end.
static bool G_GetEntityToken(char *buffer, int32_t size)
{
    const char *text = s_entityParsePoint;
    buffer[0] = 0;
    if (!text)
        return false;
    while (*text && (uint8_t)*text <= ' ')
        ++text;
    if (!*text)
    {
        s_entityParsePoint = nullptr;
        return false;
    }
    int32_t length = 0;
    if (*text == '"')
    {
        ++text;
        while (*text && *text != '"')
        {
            if (length < size - 1)
                buffer[length++] = *text;
            ++text;
        }
        if (*text)
            ++text;
    }
    else
    {
        do
        {
            if (length < size - 1)
                buffer[length++] = *text;
            ++text;
        } while ((uint8_t)*text > ' ');
    }
    buffer[length] = 0;
    s_entityParsePoint = text;
    return true;
}

static void G_ResetEntityParsePoint()
{
    s_entityParsePoint = CM_EntityString();
}

static const char *G_AddSpawnVarToken(SpawnVar *spawnVar, const char *text)
{
    const int32_t length = (int32_t)strlen(text) + 1;
    if (spawnVar->numSpawnVarChars + length > MAX_SPAWN_VAR_CHARS)
        G_Error("\x15G_AddSpawnVarToken: MAX_SPAWN_CHARS");
    char *const dest = &spawnVar->spawnVarChars[spawnVar->numSpawnVarChars];
    memcpy(dest, text, (size_t)length);
    spawnVar->numSpawnVarChars += length;
    return dest;
}

// jb_mp_s: 0x10197280
static bool G_ParseSpawnVars(SpawnVar *spawnVar)
{
    char key[MAX_TOKEN_CHARS];
    char value[MAX_TOKEN_CHARS];
    spawnVar->spawnVarsValid = false;
    spawnVar->numSpawnVars = 0;
    spawnVar->numSpawnVarChars = 0;

    if (!G_GetEntityToken(key, sizeof(key)))
        return false;
    if (key[0] != '{')
        G_Error("\x15G_ParseSpawnVars: found %s when expecting {", key);
    for (;;)
    {
        if (!G_GetEntityToken(key, sizeof(key)))
            G_Error("\x15G_ParseSpawnVars: EOF without closing brace");
        if (key[0] == '}')
            break;
        if (!G_GetEntityToken(value, sizeof(value)))
            G_Error("\x15G_ParseSpawnVars: EOF without closing brace");
        if (value[0] == '}')
            G_Error("\x15G_ParseSpawnVars: closing brace without data");
        if (spawnVar->numSpawnVars == MAX_SPAWN_VARS)
            G_Error("\x15G_ParseSpawnVars: MAX_SPAWN_VARS");
        spawnVar->spawnVars[spawnVar->numSpawnVars][0] = G_AddSpawnVarToken(spawnVar, key);
        spawnVar->spawnVars[spawnVar->numSpawnVars][1] = G_AddSpawnVarToken(spawnVar, value);
        ++spawnVar->numSpawnVars;
    }
    spawnVar->spawnVarsValid = true;
    return true;
}

// jb_mp_s: 0x10197060
bool G_SpawnString(const char *key, const char *defaultString, const char **out)
{
    for (int32_t i = 0; i < level.spawnVar.numSpawnVars; ++i)
    {
        if (strcmp(key, level.spawnVar.spawnVars[i][0]) == 0)
        {
            *out = level.spawnVar.spawnVars[i][1];
            return true;
        }
    }
    *out = defaultString;
    return false;
}

bool G_SpawnFloat(const char *key, const char *defaultString, float *out)
{
    const char *text;
    const bool present = G_SpawnString(key, defaultString, &text);
    *out = (float)atof(text);
    return present;
}

bool G_SpawnInt(const char *key, const char *defaultString, int32_t *out)
{
    const char *text;
    const bool present = G_SpawnString(key, defaultString, &text);
    *out = atoi(text);
    return present;
}

// ---- fields ----

enum fieldtype_t : int32_t
{
    F_INT = 0,
    F_FLOAT = 1,
    F_STRING = 3, // of the script engine
    F_VECTOR = 4,
    F_MODEL = 8,
    F_ENUM = 9,
    F_BIT = 10,
    F_BITS = 11,
    F_HASH = 12,
};

struct ent_field_t
{
    const char *name;
    size_t ofs;
    fieldtype_t type;
    void (*setter)(gentity_t *ent, const ent_field_t *field);
};

// jb_mp_s: 0x10186FD0
static void Scr_ReadOnlyField(gentity_t *, const ent_field_t *)
{
    Scr_Error("Tried to set a read only entity field");
}

// jb_mp_s: 0x101979B0
static void Scr_SetOrigin(gentity_t *ent, const ent_field_t *)
{
    float origin[3];
    Scr_GetVector(0, origin);
    G_SetOrigin(ent, origin);
    if (ent->r.linked)
        SV_LinkEntity(ent);
}

// jb_mp_s: 0x10197940
static void Scr_SetAngles(gentity_t *ent, const ent_field_t *)
{
    float angles[3];
    Scr_GetVector(0, angles);
    G_SetAngle(ent, angles);
}

// jb_mp_s: 0x10197910
static void Scr_SetHealth(gentity_t *ent, const ent_field_t *)
{
    const int32_t health = Scr_GetInt(0);
    ent->health = health;
    if (ent->client)
        ent->client->ps.stats[STAT_HEALTH] = health;
    else
        ent->maxHealth = health;
}

// The fields of what a player climbs share the part of the state that differs by type.
static constexpr size_t TraversalField(size_t index)
{
    return offsetof(gentity_t, s.lerp.u) + index * sizeof(int32_t);
}

// jb_mp_s: 0x104B2938
static const ent_field_t s_fields[] = {
    { "classname", offsetof(gentity_t, classname), F_STRING, Scr_ReadOnlyField },
    { "origin", offsetof(gentity_t, r.currentOrigin), F_VECTOR, Scr_SetOrigin },
    { "model", offsetof(gentity_t, model), F_MODEL, Scr_ReadOnlyField },
    { "spawnflags", offsetof(gentity_t, spawnflags), F_INT, Scr_ReadOnlyField },
    { "target", offsetof(gentity_t, target), F_STRING, nullptr },
    { "targetname", offsetof(gentity_t, targetname), F_STRING, nullptr },
    { "count", offsetof(gentity_t, count), F_INT, nullptr },
    { "health", offsetof(gentity_t, health), F_INT, Scr_SetHealth },
    { "dmg", offsetof(gentity_t, damage), F_INT, nullptr },
    { "angles", offsetof(gentity_t, r.currentAngles), F_VECTOR, Scr_SetAngles },
    { "traversaltype", TraversalField(0), F_ENUM, nullptr },
    { "customcam", TraversalField(1), F_HASH, nullptr },
    { "traversallinkto", TraversalField(6), F_ENUM, nullptr },
    { "travcustomcam", TraversalField(1), F_HASH, nullptr },
    { "travid", TraversalField(1), F_HASH, nullptr },
    { "travcfg", TraversalField(1), F_HASH, nullptr },
    { "travlinkto", TraversalField(6), F_ENUM, nullptr },
    { "travnogetontop", TraversalField(5), F_BIT, nullptr },
    { "travnogetonbottom", TraversalField(5), F_BIT, nullptr },
    { "travnogetofftop", TraversalField(5), F_BIT, nullptr },
    { "travnogetoffbottom", TraversalField(5), F_BIT, nullptr },
    { "travnojumpoff", TraversalField(5), F_BIT, nullptr },
    { "travtype", TraversalField(0), F_ENUM, nullptr },
    { "travcamcfg", TraversalField(1), F_HASH, nullptr },
    { "travanimcfg", TraversalField(2), F_HASH, nullptr },
    { "travgeneralflags", TraversalField(3), F_BITS, nullptr },
    { "travmantleflags", TraversalField(4), F_BITS, nullptr },
    { "travrestrictflags", TraversalField(5), F_BITS, nullptr },
    { "travlinkflags", TraversalField(6), F_BITS, nullptr },
    { "corneraimmaxcrouch", TraversalField(0), F_FLOAT, nullptr },
    { "corneraimmaxstand", TraversalField(1), F_FLOAT, nullptr },
    { "disablelowcoveraim", TraversalField(2), F_INT, nullptr },
};

// ---- the words of enum and bit fields ----

static const char *const s_travTypeNames[] = { "invalid", "beam", "ladder", "ledge", "mantle_40", "mantle_44",
    "mantle_56", "pipe", "transition", "wallhug", nullptr };
static const char *const s_travLinkNames[] = { "beam", "climbbottom", "climbtop", "cover", "ledge", "mantle",
    "transition", "wallhug", "origin", "nostarthide", nullptr };
static const int32_t s_travLinkValues[] = { 1, 2, 4, 8, 16, 32, 64, 128, 256, 512 };
// "travnotgetofftop" is a mistake of the DLL: the field travnogetofftop never matches and only prints.
static const char *const s_travBitNames[] = { "travnogetontop", "travnogetonbottom", "travnotgetofftop",
    "travnogetoffbottom", "travnojumpoff", "travnoclimbup", "travnoclimbdown", nullptr };
static const char *const s_travGeneralFlags[] = { "requirebutton", "bypassbutton", "suppresshint", nullptr };
static const char *const s_travMantleFlags[] = { "mantleon", "mantleoverlong", "mantleovershort", nullptr };
static const char *const s_travRestrictFlags[] = { "getontop", "getonbottom", "getofftop", "getoffbottom", "jumpoff",
    "climbup", "climbdown", nullptr };

struct enumLookup_t
{
    const char *classname;
    const char *key;
    const char *const *names;
    const int32_t *values; // null: the number of the name
};

// jb_mp_s: 0x10553310
static const enumLookup_t s_enumLookups[] = {
    { "script_brushmodel", "traversaltype", s_travTypeNames, nullptr },
    { "script_brushmodel", "traversallinkto", s_travLinkNames, s_travLinkValues },
    { "script_brushmodel", "travtype", s_travTypeNames, nullptr },
    { "script_brushmodel", "travlinkto", s_travLinkNames, s_travLinkValues },
};

// jb_mp_s: 0x1055335C
static const enumLookup_t s_bitsLookups[] = {
    { "script_brushmodel", "travgeneralflags", s_travGeneralFlags, nullptr },
    { "script_brushmodel", "travmantleflags", s_travMantleFlags, nullptr },
    { "script_brushmodel", "travrestrictflags", s_travRestrictFlags, nullptr },
    { "script_brushmodel", "travlinkflags", s_travLinkNames, nullptr },
};

static int32_t G_FindName(const char *const *names, const char *name)
{
    for (int32_t i = 0; names[i]; ++i)
    {
        if (_stricmp(names[i], name) == 0)
            return i;
    }
    return -1;
}

static bool G_LookupClassMatches(const char *classname, const char *lookupClass)
{
    return _stricmp(classname, "noclass") == 0 || _stricmp(classname, lookupClass) == 0;
}

static constexpr int32_t CHANNEL_LOOKUP = 19;

// jb_mp_s: 0x10186E90
static int32_t G_EnumLookup(const char *classname, const char *key, const char *value)
{
    for (const enumLookup_t &lookup : s_enumLookups)
    {
        if (!G_LookupClassMatches(classname, lookup.classname) || _stricmp(key, lookup.key) != 0)
            continue;
        const int32_t index = G_FindName(lookup.names, value);
        if (index >= 0)
            return lookup.values ? lookup.values[index] : index;
    }
    gi.print(CHANNEL_LOOKUP, "Unknown enum value:\n");
    gi.print(CHANNEL_LOOKUP, va("\tclassname: %s\n", classname));
    gi.print(CHANNEL_LOOKUP, va("\t      key: %s\n", key));
    gi.print(CHANNEL_LOOKUP, va("\t    value: %s\n", value));
    return -1;
}

// jb_mp_s: 0x10186DB0
static int32_t G_BitLookup(const char *classname, const char *key, const char *value)
{
    if (!value || value[0] == '0')
        return 0;
    if (G_LookupClassMatches(classname, "script_brushmodel"))
    {
        const int32_t index = G_FindName(s_travBitNames, key);
        if (index >= 0)
            return 1 << index;
    }
    gi.print(CHANNEL_LOOKUP, "Unknown bit value:\n");
    gi.print(CHANNEL_LOOKUP, va("\tclassname: %s\n", classname));
    gi.print(CHANNEL_LOOKUP, va("\t      key: %s\n", key));
    gi.print(CHANNEL_LOOKUP, va("\t    value: %s\n", value));
    return 0;
}

// Several names, or a number.
// jb_mp_s: 0x10186BA0
static int32_t G_BitsLookup(const char *classname, const char *key, const char *value)
{
    if (!value)
        return 0;
    static constexpr const char *delimiters = ",;|&+/\"\\'` \t\n";
    int32_t bits = atoi(value);
    if (bits > 0)
        return bits;
    for (const enumLookup_t &lookup : s_bitsLookups)
    {
        if (!G_LookupClassMatches(classname, lookup.classname) || _stricmp(key, lookup.key) != 0)
            continue;
        char buffer[1024];
        snprintf(buffer, sizeof(buffer), "%s", value);
        char *context = nullptr;
        for (const char *word = strtok_s(buffer, delimiters, &context); word; word = strtok_s(nullptr, delimiters, &context))
        {
            const int32_t index = G_FindName(lookup.names, word);
            if (index >= 0)
                bits |= 1 << index;
        }
    }
    return bits;
}

// The hash of the names of string tables. jb_mp_s: 0x10273210
int32_t G_HashName(const char *name)
{
    int32_t hash = 0;
    for (int32_t i = 0; name[i]; ++i)
        hash += (119 + i) * (char)tolower((uint8_t)name[i]);
    return hash == -1 ? 0 : hash;
}

// ---- spawning ----

// A key of the map that is no field of entities: it can be one that a script uses.
// jb_mp_s: 0x10187120
static uint32_t G_SetEntityScriptVariableInternal(const char *key, const char *value)
{
    int32_t type;
    const uint32_t field = Scr_FindField(key, &type);
    if (!field)
        return 0;
    switch (type)
    {
    case SCR_VAR_STRING:
        Scr_AddString(value);
        break;
    case SCR_VAR_VECTOR:
    {
        float vector[3]{};
        sscanf_s(value, "%f %f %f", &vector[0], &vector[1], &vector[2]);
        Scr_AddVector(vector);
        break;
    }
    case SCR_VAR_FLOAT:
        Scr_AddFloat((float)atof(value));
        break;
    case SCR_VAR_INTEGER:
        Scr_AddInt(atoi(value));
        break;
    default:
        G_Error("G_SetEntityScriptVariableInternal: bad case %d", type);
        break;
    }
    return field;
}

// jb_mp_s: 0x10188100
static void G_ParseEntityField(const char *key, const char *value, gentity_t *ent)
{
    for (const ent_field_t &field : s_fields)
    {
        if (_stricmp(field.name, key) != 0)
            continue;
        uint8_t *const dest = (uint8_t *)ent + field.ofs;
        const char *const classname = ent->classname ? SL_ConvertToString(ent->classname) : "";
        switch (field.type)
        {
        case F_INT:
            *(int32_t *)dest = atoi(value);
            break;
        case F_FLOAT:
            *(float *)dest = (float)atof(value);
            break;
        case F_STRING:
        {
            scrString_t *const string = (scrString_t *)dest;
            Scr_SetString(string, 0);
            // Lower case, and with / in place of \ and only one of them.
            char canonical[MAX_TOKEN_CHARS];
            int32_t length = 0;
            for (const char *c = value; *c && length < MAX_TOKEN_CHARS - 1; ++c)
            {
                const char next = *c == '\\' ? '/' : (char)tolower((uint8_t)*c);
                if (next == '/' && length && canonical[length - 1] == '/')
                    continue;
                canonical[length++] = next;
            }
            canonical[length] = 0;
            *string = SL_GetString(canonical, 0);
            break;
        }
        case F_VECTOR:
        {
            float vector[3]{};
            sscanf_s(value, "%f %f %f", &vector[0], &vector[1], &vector[2]);
            Vec3Copy(vector, (float *)dest);
            break;
        }
        case F_MODEL:
            if (value[0] == '*')
                ent->s.index = (uint16_t)atoi(value + 1);
            else
                G_SetModel(ent, value);
            break;
        case F_ENUM:
            *(int32_t *)dest = G_EnumLookup(classname, key, value);
            break;
        case F_BIT:
            *(int32_t *)dest |= G_BitLookup(classname, key, value);
            break;
        case F_BITS:
            *(int32_t *)dest |= G_BitsLookup(classname, key, value);
            break;
        case F_HASH:
            *(int32_t *)dest = G_HashName(value);
            break;
        }
        return;
    }
    if (const uint32_t field = G_SetEntityScriptVariableInternal(key, value))
        Scr_SetDynamicEntityField((uint32_t)ent->s.number, SCR_CLASS_ENTITY, field);
}

// jb_mp_s: 0x101884A0
static void G_ParseEntityFields(gentity_t *ent)
{
    for (int32_t i = 0; i < level.spawnVar.numSpawnVars; ++i)
        G_ParseEntityField(level.spawnVar.spawnVars[i][0], level.spawnVar.spawnVars[i][1], ent);
    G_SetOrigin(ent, ent->r.currentOrigin);
    G_SetAngle(ent, ent->r.currentAngles);
}

// Emitters of the sounds of an area. The client plays them.
// jb_mp_s: 0x1017D110
static void SP_zone_emitter(gentity_t *ent)
{
    ent->s.eType = ET_ZONE_EMITTER;
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x10161F20
static void Vehicle_SpawnCollmapEntity(gentity_t *ent)
{
    ent->r.contents = 0;
    ent->s.eType = ET_VEHICLE_COLLMAP;
}

// No zone of the game has the file of a vehicle for multiplayer, not even the default one, so in the DLL these always
// end the game with this error. jb_mp_s: 0x1016ABB0, 0x101698D0
[[noreturn]] void Vehicle_SpawnError(const char *vehicleType)
{
    if (vehicleType && *vehicleType)
        G_PrintWarning("WARNING: couldn't find vehicle info for '%s', attempting to use 'defaultvehicle'.\n", vehicleType);
    G_Error("\x15" "Cannot find vehicle info for 'defaultvehicle'. This is a default vehicle info that you should have.\n");
    abort();
}

static void Vehicle_SpawnEntity(gentity_t *)
{
    const char *vehicleType = nullptr;
    G_SpawnString("vehicletype", nullptr, &vehicleType);
    if (!vehicleType || !*vehicleType)
        G_Error("\x15" "Can't find info for script vehicle [%s]\n", vehicleType ? vehicleType : "(null)");
    Vehicle_SpawnError(vehicleType);
}

// By scripts and by the map. jb_mp_s: 0x104B2BB8
static const SpawnFuncEntry s_dynamicSpawns[] = {
    { "zone_emitter", SP_zone_emitter },
    { "info_notnull", SP_info_notnull },
    { "info_notnull_big", SP_info_notnull },
    { "trigger_radius", SP_trigger_radius },
    { "script_model", SP_script_model },
    { "script_origin", SP_script_origin },
    { "script_vehicle_collmap", Vehicle_SpawnCollmapEntity },
    { "cover_side_link", G_FreeEntity },
};

// Only by the map. jb_mp_s: 0x104B2B48
static const SpawnFuncEntry s_bspOrDynamicSpawns[] = {
    { "trigger_use", SP_trigger_use },
    { "trigger_use_touch", SP_trigger_use_touch },
    { "trigger_multiple", SP_trigger_multiple },
    { "trigger_disk", SP_trigger_disk },
    { "trigger_hurt", SP_trigger_hurt },
    { "trigger_once", SP_trigger_once },
    { "trigger_damage", SP_trigger_damage },
    { "trigger_lookat", SP_trigger_lookat },
    { "light", SP_light },
    { "misc_mg42", SP_turret },
    { "misc_turret", SP_turret },
    { "script_brushmodel", SP_script_brushmodel },
    { "script_struct", G_FreeEntity },
    { "script_vehicle_mp", Vehicle_SpawnEntity },
};

template <size_t N>
static void (*G_FindSpawnFunc(const char *classname, const SpawnFuncEntry (&table)[N]))(gentity_t *)
{
    for (const SpawnFuncEntry &entry : table)
    {
        if (strcmp(classname, entry.classname) == 0)
            return entry.callback;
    }
    return nullptr;
}

// jb_mp_s: 0x101880B0
static int32_t G_GetItemForClassname(const char *classname)
{
    if (strncmp(classname, "weapon_", 7) != 0)
        return 0;
    return gi.getWeaponIndexForName(classname + 7, level.initializing != 0);
}

// For the script function spawn(). jb_mp_s: 0x10188400
bool G_CallSpawnEntity(gentity_t *ent)
{
    if (!ent->classname)
    {
        G_Printf("G_CallSpawnEntity: NULL classname\n");
        return false;
    }
    const char *const classname = SL_ConvertToString(ent->classname);
    if (const int32_t item = G_GetItemForClassname(classname))
    {
        G_SpawnItem(ent, item);
        return true;
    }
    if (const auto spawn = G_FindSpawnFunc(classname, s_dynamicSpawns))
    {
        spawn(ent);
        return true;
    }
    G_Printf("%s cannot be spawned dynamically\n", classname);
    return false;
}

// jb_mp_s: 0x10187F40
static void G_SetupDestructible(gentity_t *ent)
{
    const char *name;
    G_SpawnString("destructibledef", nullptr, &name);
    if (!name)
        return;
    int32_t i = 0;
    for (; i < CS_DESTRUCTIBLEDEFS_COUNT; ++i)
    {
        const char *const text = gi.getConfigstring(CS_DESTRUCTIBLEDEFS + i);
        if (!text[0])
        {
            gi.setConfigstring(CS_DESTRUCTIBLEDEFS + i, name);
            break;
        }
        if (_stricmp(text, name) == 0)
            break;
    }
    ent->s.lerp.eFlags |= 0x100;
    ent->s.un1.eventParm2 = i;
}

// jb_mp_s: 0x101885A0
static void G_CallSpawn()
{
    const char *classname;
    G_SpawnString("classname", "", &classname);
    if (!classname)
    {
        G_Printf("G_CallSpawn: NULL classname\n");
        return;
    }
    if (strncmp(classname, "dyn_", 4) == 0)
        return; // the physics have them
    if (const int32_t item = G_GetItemForClassname(classname))
    {
        gentity_t *const ent = G_Spawn();
        G_ParseEntityFields(ent);
        G_SpawnItem(ent, item);
        return;
    }
    auto spawn = G_FindSpawnFunc(classname, s_dynamicSpawns);
    if (!spawn)
        spawn = G_FindSpawnFunc(classname, s_bspOrDynamicSpawns);
    if (spawn == G_FreeEntity)
        return;
    // An unknown class is kept: scripts look for it, like the spawn points.
    gentity_t *const ent = G_Spawn();
    G_ParseEntityFields(ent);
    G_SetupDestructible(ent);
    if (spawn)
        spawn(ent);
}


// jb_mp_s: 0x10187D50
void SP_worldspawn()
{
    const char *text;
    G_SpawnString("classname", "", &text);
    if (_stricmp(text, "worldspawn") != 0)
        G_Error("\x15SP_worldspawn: The first entity isn't 'worldspawn'");
    gi.setConfigstring(CS_GAME_VERSION, "cod");
    G_SpawnString("message", "", &text);
    gi.setConfigstring(CS_MESSAGE, text);
    gi.setConfigstring(CS_MOTD, g_motd.current.string);
    G_SpawnString("gravity", "800", &text);
    gi.dvarSet(g_gravity.name, text);

    G_SpawnString("northyaw", "", &text);
    if (*text)
    {
        gi.setConfigstring(CS_NORTHYAW, text);
        const float north = (float)atof(text) * 0.017453292f;
        level.compassNorth[0] = std::cos(north);
        level.compassNorth[1] = std::sin(north);
    }
    else
    {
        gi.setConfigstring(CS_NORTHYAW, "0");
        level.compassNorth[0] = 1.0f;
        level.compassNorth[1] = 0.0f;
    }

    gentity_t *const world = G_WorldEntity();
    G_SpawnInt("spawnflags", "0", &world->spawnflags);
    world->s.number = ENTITYNUM_WORLD;
    Scr_SetString(&world->classname, SL_FindString("worldspawn"));
    world->r.inuse = true;
}

// jb_mp_s: 0x10188670
void G_SpawnEntitiesFromString()
{
    G_ResetEntityParsePoint();
    if (!G_ParseSpawnVars(&level.spawnVar))
        G_Error("\x15SpawnEntities: no entities");
    SP_worldspawn();
    while (G_ParseSpawnVars(&level.spawnVar))
        G_CallSpawn();
}

// jb_mp_s: 0x10187C80
static void G_SpawnStruct()
{
    Scr_AddExecThread(g_scr_data.createstruct, 0);
    const uint32_t structId = Scr_GetObject(0);
    for (int32_t i = 0; i < level.spawnVar.numSpawnVars; ++i)
    {
        const uint32_t field = G_SetEntityScriptVariableInternal(level.spawnVar.spawnVars[i][0],
            level.spawnVar.spawnVars[i][1]);
        if (field)
            Scr_SetStructField(structId, field);
    }
}

// The script_struct entities of the map become structs of the scripts.
// jb_mp_s: 0x10188010
void G_LoadStructs()
{
    Scr_FreeThread(Scr_ExecThread(g_scr_data.initstructs, 0));
    G_ResetEntityParsePoint();
    while (G_ParseSpawnVars(&level.spawnVar))
    {
        const char *classname;
        G_SpawnString("classname", "", &classname);
        if (strcmp("script_struct", classname) == 0)
            G_SpawnStruct();
    }
    G_ResetEntityParsePoint();
}

// ---- entities in scripts ----

// jb_mp_s: 0x10187420
void GScr_AddFieldsForEntity()
{
    for (size_t i = 0; i < std::size(s_fields); ++i)
        Scr_AddClassField(SCR_CLASS_ENTITY, s_fields[i].name, (uint32_t)i);
    GScr_AddFieldsForClient();
}

// jb_mp_s: 0x10187080
void Scr_FreeEntity(gentity_t *ent)
{
    for (const ent_field_t &field : s_fields)
    {
        if (field.type == F_STRING)
            Scr_SetString((scrString_t *)((uint8_t *)ent + field.ofs), 0);
    }
    for (int32_t i = 0; i < MAX_ENTITY_ATTACHMENTS; ++i)
    {
        ent->attachModelNames[i] = 0;
        Scr_SetString(&ent->attachTagNames[i], 0);
    }
}

// jb_mp_s: 0x10187010
gentity_t *Scr_GetEntity(uint32_t index)
{
    const scr_entref_t entref = Scr_GetEntityRef(index);
    if (entref.classnum != SCR_CLASS_ENTITY)
        Scr_ParamError(index, "not an entity");
    return &g_entities[entref.entnum];
}

gentity_t *GetEntity(scr_entref_t entref)
{
    if (entref.classnum != SCR_CLASS_ENTITY)
        Scr_ObjectError("not an entity");
    return &g_entities[entref.entnum];
}

void Scr_AddEntity(const gentity_t *ent)
{
    if (ent)
        Scr_AddEntityNum((uint32_t)ent->s.number, SCR_CLASS_ENTITY);
    else
        Scr_AddUndefined();
}

void Scr_Notify(gentity_t *ent, scrString_t name, uint32_t paramcount)
{
    Scr_NotifyNum((uint32_t)ent->s.number, SCR_CLASS_ENTITY, name, paramcount);
}

int32_t Scr_ExecEntThread(gentity_t *ent, int32_t handle, uint32_t paramcount)
{
    return Scr_ExecEntThreadNum((uint32_t)ent->s.number, SCR_CLASS_ENTITY, handle, paramcount);
}

// jb_mp_s: 0x10187350
static void Scr_SetGenericField(uint8_t *base, const ent_field_t &field)
{
    uint8_t *const dest = base + field.ofs;
    switch (field.type)
    {
    case F_INT:
        *(int32_t *)dest = Scr_GetInt(0);
        break;
    case F_FLOAT:
        *(float *)dest = Scr_GetFloat(0);
        break;
    case F_STRING:
        Scr_SetString((scrString_t *)dest, Scr_GetConstStringIncludeNull(0));
        break;
    case F_VECTOR:
        Scr_GetVector(0, (float *)dest);
        break;
    default:
        break; // the DLL does nothing with the others
    }
}

// jb_mp_s: 0x10187250
static void Scr_GetGenericField(const uint8_t *base, const ent_field_t &field)
{
    const uint8_t *const source = base + field.ofs;
    switch (field.type)
    {
    case F_INT:
        Scr_AddInt(*(const int32_t *)source);
        break;
    case F_FLOAT:
        Scr_AddFloat(*(const float *)source);
        break;
    case F_STRING:
        if (const scrString_t string = *(const scrString_t *)source)
            Scr_AddConstString(string);
        break;
    case F_VECTOR:
        Scr_AddVector((const float *)source);
        break;
    case F_MODEL:
        Scr_AddString(G_ModelName(*source));
        break;
    default:
        break;
    }
}

// jb_mp_s: 0x10187A90
bool Scr_SetEntityField(int32_t entnum, int32_t offset)
{
    gentity_t *const ent = &g_entities[entnum];
    if ((offset & SCR_CLIENT_FIELD_BASE) == SCR_CLIENT_FIELD_BASE)
        return ent->client && Scr_SetClientField(ent->client, offset & ~SCR_CLIENT_FIELD_BASE);
    const ent_field_t &field = s_fields[offset];
    if (field.setter)
        field.setter(ent, &field);
    else
        Scr_SetGenericField((uint8_t *)ent, field);
    return true;
}

// jb_mp_s: 0x10187A10
void Scr_GetEntityField(int32_t entnum, int32_t offset)
{
    gentity_t *const ent = &g_entities[entnum];
    if ((offset & SCR_CLIENT_FIELD_BASE) == SCR_CLIENT_FIELD_BASE)
    {
        if (ent->client)
            Scr_GetClientField(ent->client, offset & ~SCR_CLIENT_FIELD_BASE);
        return;
    }
    Scr_GetGenericField((const uint8_t *)ent, s_fields[offset]);
}

// The string field of the entities that a script asks for; null for any other field.
static const ent_field_t *Scr_GetStringField(const char *name)
{
    const int32_t offset = Scr_GetFieldOffset(SCR_CLASS_ENTITY, name);
    if (offset < 0 || offset >= (int32_t)std::size(s_fields) || s_fields[offset].type != F_STRING)
        return nullptr;
    return &s_fields[offset];
}

static scrString_t G_GetStringField(const gentity_t &ent, const ent_field_t &field)
{
    return *(const scrString_t *)((const uint8_t *)&ent + field.ofs);
}

// jb_mp_s: 0x10187950
void Scr_GetEnt()
{
    const scrString_t name = Scr_GetConstString(0);
    const scrString_t key = Scr_GetConstString(1);
    const ent_field_t *const field = Scr_GetStringField(SL_ConvertToString(key));
    if (!field)
        return;
    const gentity_t *result = nullptr;
    for (int32_t i = 0; i < level.num_entities; ++i)
    {
        const gentity_t &ent = g_entities[i];
        if (!ent.r.inuse || !name || G_GetStringField(ent, *field) != name)
            continue;
        if (result)
            Scr_Error("getent used with more than one entity");
        result = &ent;
    }
    if (result)
        Scr_AddEntity(result);
}

// jb_mp_s: 0x10187850
void Scr_GetEntArray()
{
    if (Scr_GetNumParam() == 0)
    {
        Scr_MakeArray();
        for (int32_t i = 0; i < level.num_entities; ++i)
        {
            if (!g_entities[i].r.inuse)
                continue;
            Scr_AddEntity(&g_entities[i]);
            Scr_AddArray();
        }
        return;
    }
    const scrString_t name = Scr_GetConstString(0);
    const scrString_t key = Scr_GetConstString(1);
    const ent_field_t *const field = Scr_GetStringField(SL_ConvertToString(key));
    if (!field)
        return;
    Scr_MakeArray();
    for (int32_t i = 0; i < level.num_entities; ++i)
    {
        const gentity_t &ent = g_entities[i];
        if (!ent.r.inuse || !name || G_GetStringField(ent, *field) != name)
            continue;
        Scr_AddEntity(&ent);
        Scr_AddArray();
    }
}

// entsearch( contents[, origin, radius[, direction, fov]] ): entities in a ball or cone. No stock script calls it.
// jb_mp_s: 0x10187460
void Scr_EntSearch()
{
    const uint32_t count = Scr_GetNumParam();
    const uint32_t contents = count ? (uint32_t)Scr_GetInt(0) : 0;
    if (count <= 1)
    {
        Scr_MakeArray();
        for (int32_t i = 0; i < level.num_entities; ++i)
        {
            if (!g_entities[i].r.inuse || (count && !(g_entities[i].r.contents & contents)))
                continue;
            Scr_AddEntity(&g_entities[i]);
            Scr_AddArray();
        }
        return;
    }
    if (count < 3)
        Scr_ParamError(1, "Cannot specify an origin without a radius");
    float origin[3];
    Scr_GetVector(1, origin);
    const float radius = Scr_GetFloat(2);
    if (radius <= 0.0f)
        Scr_ParamError(2, "Range should be greater than 0");
    float direction[3] = { 1.0f, 0.0f, 0.0f };
    float cosHalfFov = -1.0f;
    if (count > 3)
    {
        if (count < 5)
            Scr_ParamError(3, "Cannot specify an direction without a FOV");
        Scr_GetVector(3, direction);
        float halfFov = Scr_GetFloat(4);
        if (halfFov <= 0.0f)
            Scr_ParamError(4, "FOV should be greater than 0");
        halfFov = std::fmin(halfFov, 360.0f) * 0.5f;
        if (halfFov < 179.89999f)
            cosHalfFov = std::cos(halfFov * 0.017453292f);
    }
    const float length = std::sqrt(Vec3Dot(direction, direction));
    if (length == 0.0f)
        Scr_ParamError(3, "Direction length must be greater than 0");
    Vec3Scale(direction, 1.0f / length, direction);

    Scr_MakeArray();
    const float mins[3] = { origin[0] - radius, origin[1] - radius, origin[2] - radius };
    const float maxs[3] = { origin[0] + radius, origin[1] + radius, origin[2] + radius };
    int32_t list[MAX_GENTITIES];
    const int32_t found = CM_AreaEntities(mins, maxs, list, MAX_GENTITIES, contents);
    for (int32_t i = 0; i < found; ++i)
    {
        float delta[3];
        Vec3Sub(g_entities[list[i]].r.currentOrigin, origin, delta);
        const float distance = std::sqrt(Vec3Dot(delta, delta));
        if (distance > 0.0f)
            Vec3Scale(delta, 1.0f / distance, delta);
        if (distance >= radius || Vec3Dot(delta, direction) < cosHalfFov)
            continue;
        Scr_AddEntity(&g_entities[list[i]]);
        Scr_AddArray();
    }
}

} // namespace qos
