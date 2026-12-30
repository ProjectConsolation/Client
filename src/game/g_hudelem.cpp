#include "g_local.h"
#include "universal/snap_float.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace qos
{

game_hudelem_t g_hudelems[MAX_HUDELEM_SLOTS];

static constexpr float MAX_HUDELEM_SECONDS = 60.0f;

// ---- life ----

// Whom the element is for stays. jb_mp_s: 0x1015ADD0
static void HudElem_SetDefaults(game_hudelem_t *hud)
{
    hud->elem = {};
    hud->elem.type = HE_TYPE_TEXT;
    hud->elem.color.rgba = -1;
    hud->archived = 1;
}

// jb_mp_s: 0x1015AE60
static game_hudelem_t *HudElem_Alloc(int32_t clientNum, int32_t team)
{
    for (game_hudelem_t &hud : g_hudelems)
    {
        if (hud.elem.type != HE_TYPE_FREE)
            continue;
        HudElem_SetDefaults(&hud);
        hud.clientNum = clientNum;
        hud.team = team;
        return &hud;
    }
    return nullptr;
}

// jb_mp_s: 0x10187BB0 and 0x1015C230
static void HudElem_Free(game_hudelem_t *hud)
{
    const uint32_t index = (uint32_t)(hud - g_hudelems);
    Scr_NotifyNum(index, SCR_CLASS_HUDELEM, SL_FindString("death"), 0);
    Scr_FreeEntityNum(index, SCR_CLASS_HUDELEM);
    hud->elem.type = HE_TYPE_FREE;
}

// jb_mp_s: 0x1015C270
void HudElem_DestroyAll()
{
    for (game_hudelem_t &hud : g_hudelems)
    {
        if (hud.elem.type != HE_TYPE_FREE)
            HudElem_Free(&hud);
    }
    memset(g_hudelems, 0, sizeof(g_hudelems));
}

// jb_mp_s: 0x1015C300
void HudElem_ClientDisconnect(gentity_t *ent)
{
    for (game_hudelem_t &hud : g_hudelems)
    {
        if (hud.elem.type != HE_TYPE_FREE && hud.clientNum == ent->s.number)
            HudElem_Free(&hud);
    }
}

// The elements a client sees go into his player state, those that are not archived apart.
// jb_mp_s: 0x1015AA70
void HudElem_UpdateClient(gclient_t *client, int32_t clientNum, hudelem_update_t which)
{
    playerState_t &ps = client->ps;
    if (which & HUDELEM_UPDATE_ARCHIVAL)
        memset(ps.hud.archival, 0, sizeof(ps.hud.archival));
    if (which & HUDELEM_UPDATE_CURRENT)
        memset(ps.hud.current, 0, sizeof(ps.hud.current));

    int32_t archivalCount = 0;
    int32_t currentCount = 0;
    for (const game_hudelem_t &hud : g_hudelems)
    {
        if (hud.elem.type == HE_TYPE_FREE)
            continue;
        if (hud.team != TEAM_FREE && hud.team != client->sess.cs.team)
            continue;
        if (hud.clientNum != ENTITYNUM_NONE && hud.clientNum != clientNum)
            continue;
        if (hud.archived)
        {
            if ((which & HUDELEM_UPDATE_ARCHIVAL) && archivalCount < MAX_HUDELEMS)
                ps.hud.archival[archivalCount++] = hud.elem;
        }
        else if ((which & HUDELEM_UPDATE_CURRENT) && currentCount < MAX_HUDELEMS)
        {
            ps.hud.current[currentCount++] = hud.elem;
        }
    }
}

// ---- fields ----

struct game_hudelem_field_t
{
    const char *name;
    size_t ofs;
    bool isFloat; // only for the fields without functions
    int32_t mask;
    int32_t shift;
    void (*setter)(game_hudelem_t *hud, const game_hudelem_field_t *field);
    void (*getter)(game_hudelem_t *hud, const game_hudelem_field_t *field);
};

static int32_t *HudElem_IntField(game_hudelem_t *hud, const game_hudelem_field_t *field)
{
    return (int32_t *)((uint8_t *)hud + field->ofs);
}

static const char *const g_he_font[] = { "default", "bigfixed", "smallfixed" };
static const char *const g_he_alignx[] = { "left", "center", "right" };
static const char *const g_he_aligny[] = { "top", "middle", "bottom" };
static const char *const g_he_horzalign[] = { "subleft", "left", "center", "right", "fullscreen", "noscale",
    "alignto640", "center_safearea" };
static const char *const g_he_vertalign[] = { "subtop", "top", "middle", "bottom", "fullscreen", "noscale",
    "alignto480", "center_safearea" };

// jb_mp_s: 0x1015BD20
static void HudElem_SetEnumString(game_hudelem_t *hud, const game_hudelem_field_t *field, const char *const *names,
    int32_t count)
{
    const char *const selected = SL_ConvertToString(Scr_GetConstString(0));
    for (int32_t i = 0; i < count; ++i)
    {
        if (_stricmp(selected, names[i]) != 0)
            continue;
        int32_t *const value = HudElem_IntField(hud, field);
        *value &= ~(field->mask << field->shift);
        *value |= i << field->shift;
        return;
    }
    static char errormsg[2048];
    snprintf(errormsg, sizeof(errormsg), "\"%s\" is not a valid value for hudelem field \"%s\"\nShould be one of:",
        selected, field->name);
    for (int32_t i = 0; i < count; ++i)
    {
        strcat_s(errormsg, " ");
        strcat_s(errormsg, names[i]);
    }
    Scr_Error(errormsg);
}

static void HudElem_GetEnumString(game_hudelem_t *hud, const game_hudelem_field_t *field, const char *const *names)
{
    Scr_AddString(names[(*HudElem_IntField(hud, field) >> field->shift) & field->mask]);
}

template <const char *const *Names, int32_t Count>
static void HudElem_SetEnum(game_hudelem_t *hud, const game_hudelem_field_t *field)
{
    HudElem_SetEnumString(hud, field, Names, Count);
}

template <const char *const *Names>
static void HudElem_GetEnum(game_hudelem_t *hud, const game_hudelem_field_t *field)
{
    HudElem_GetEnumString(hud, field, Names);
}

// jb_mp_s: 0x1015AEB0
static void HudElem_SetFontScale(game_hudelem_t *hud, const game_hudelem_field_t *)
{
    constexpr float minimum = 1.4f;
    constexpr float maximum = 4.6f;
    const float scale = Scr_GetFloat(0);
    if (scale <= 0.0f)
        Scr_Error(va("font scale was %g; should be > 0", scale));
    if (scale < minimum)
        Scr_Error(va("font scale %f is below the expected minimum %f", scale, minimum));
    if (scale > maximum)
        Scr_Error(va("font scale %f is above the expected maximum %f", scale, maximum));
    hud->elem.fontScale = scale;
}

static uint8_t HudElem_ColorByte(float value)
{
    const float limited = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
    return (uint8_t)SnapFloatToInt(limited * 255.0f);
}

// jb_mp_s: 0x1015B0E0
static void HudElem_SetColor(game_hudelem_t *hud, const game_hudelem_field_t *)
{
    float color[3];
    Scr_GetVector(0, color);
    hud->elem.color.channels.r = HudElem_ColorByte(color[0]);
    hud->elem.color.channels.g = HudElem_ColorByte(color[1]);
    hud->elem.color.channels.b = HudElem_ColorByte(color[2]);
}

// jb_mp_s: 0x1015BB10
static void HudElem_GetColor(game_hudelem_t *hud, const game_hudelem_field_t *)
{
    const hudelem_channels_t &from = hud->elem.color.channels;
    const float color[3] = { (float)(from.r * 0.003921568859368563), (float)(from.g * 0.003921568859368563),
        (float)(from.b * 0.003921568859368563) };
    Scr_AddVector(color);
}

// jb_mp_s: 0x1015B060
static void HudElem_SetAlpha(game_hudelem_t *hud, const game_hudelem_field_t *)
{
    hud->elem.color.channels.a = HudElem_ColorByte(Scr_GetFloat(0));
}

// jb_mp_s: 0x1015AFF0
static void HudElem_GetAlpha(game_hudelem_t *hud, const game_hudelem_field_t *)
{
    Scr_AddFloat((float)(hud->elem.color.channels.a * 0.003921568859368563));
}

// jb_mp_s: 0x1015CA00
static void HudElem_SetLocalizedString(game_hudelem_t *hud, const game_hudelem_field_t *field)
{
    *HudElem_IntField(hud, field) = G_LocalizedStringIndex(Scr_GetIString(0));
}

template <int32_t Flag>
static void HudElem_SetFlag(game_hudelem_t *hud, const game_hudelem_field_t *)
{
    if (Scr_GetInt(0))
        hud->elem.flags |= Flag;
    else
        hud->elem.flags &= ~Flag;
}

template <int32_t Flag>
static void HudElem_GetFlag(game_hudelem_t *hud, const game_hudelem_field_t *)
{
    Scr_AddInt(hud->elem.flags & Flag);
}

// jb_mp_s: 0x1015B230
static void HudElem_SetBoolean(game_hudelem_t *hud, const game_hudelem_field_t *field)
{
    *HudElem_IntField(hud, field) = Scr_GetInt(0);
}

#define HUD_ENUM_FIELD(names) HudElem_SetEnum<names, (int32_t)std::size(names)>, HudElem_GetEnum<names>

// jb_mp_s: 0x104B1EC8
static const game_hudelem_field_t s_hudFields[] = {
    { "x", offsetof(game_hudelem_t, elem.x), true, 0, 0, nullptr, nullptr },
    { "y", offsetof(game_hudelem_t, elem.y), true, 0, 0, nullptr, nullptr },
    { "z", offsetof(game_hudelem_t, elem.z), true, 0, 0, nullptr, nullptr },
    { "fontscale", offsetof(game_hudelem_t, elem.fontScale), true, -1, 0, HudElem_SetFontScale, nullptr },
    { "font", offsetof(game_hudelem_t, elem.font), false, -1, 0, HUD_ENUM_FIELD(g_he_font) },
    { "alignx", offsetof(game_hudelem_t, elem.alignOrg), false, 3, 2, HUD_ENUM_FIELD(g_he_alignx) },
    { "aligny", offsetof(game_hudelem_t, elem.alignOrg), false, 3, 0, HUD_ENUM_FIELD(g_he_aligny) },
    { "horzalign", offsetof(game_hudelem_t, elem.alignScreen), false, 7, 3, HUD_ENUM_FIELD(g_he_horzalign) },
    { "vertalign", offsetof(game_hudelem_t, elem.alignScreen), false, 7, 0, HUD_ENUM_FIELD(g_he_vertalign) },
    { "color", offsetof(game_hudelem_t, elem.color), false, -1, 0, HudElem_SetColor, HudElem_GetColor },
    { "alpha", offsetof(game_hudelem_t, elem.color), false, -1, 0, HudElem_SetAlpha, HudElem_GetAlpha },
    { "label", offsetof(game_hudelem_t, elem.label), false, -1, 0, HudElem_SetLocalizedString, nullptr },
    { "sort", offsetof(game_hudelem_t, elem.sort), true, 0, 0, nullptr, nullptr },
    { "foreground", offsetof(game_hudelem_t, elem.flags), false, -1, 0, HudElem_SetFlag<1>, HudElem_GetFlag<1> },
    { "hidewhendead", offsetof(game_hudelem_t, elem.flags), false, -1, 0, HudElem_SetFlag<2>, HudElem_GetFlag<2> },
    { "hidewheninmenu", offsetof(game_hudelem_t, elem.flags), false, -1, 0, HudElem_SetFlag<4>, HudElem_GetFlag<4> },
    { "archived", offsetof(game_hudelem_t, archived), false, -1, 0, HudElem_SetBoolean, nullptr },
};

#undef HUD_ENUM_FIELD

// jb_mp_s: 0x1015BB90
void GScr_AddFieldsForHudElems()
{
    for (size_t i = 0; i < std::size(s_hudFields); ++i)
        Scr_AddClassField(SCR_CLASS_HUDELEM, s_hudFields[i].name, (uint32_t)i);
}

// jb_mp_s: 0x1015C0B0
bool Scr_SetHudElemField(int32_t entnum, int32_t offset)
{
    game_hudelem_t *const hud = &g_hudelems[entnum];
    const game_hudelem_field_t &field = s_hudFields[offset];
    if (field.setter)
        field.setter(hud, &field);
    else if (field.isFloat)
        *(float *)((uint8_t *)hud + field.ofs) = Scr_GetFloat(0);
    else
        *HudElem_IntField(hud, &field) = Scr_GetInt(0);
    return true;
}

// jb_mp_s: 0x1015C0F0
void Scr_GetHudElemField(int32_t entnum, int32_t offset)
{
    game_hudelem_t *const hud = &g_hudelems[entnum];
    const game_hudelem_field_t &field = s_hudFields[offset];
    if (field.getter)
        field.getter(hud, &field);
    else if (field.isFloat)
        Scr_AddFloat(*(const float *)((const uint8_t *)hud + field.ofs));
    else
        Scr_AddInt(*HudElem_IntField(hud, &field));
}

// ---- functions ----

static void Scr_AddHudElem(const game_hudelem_t *hud)
{
    Scr_AddEntityNum((uint32_t)(hud - g_hudelems), SCR_CLASS_HUDELEM);
}

static void HudElem_New(int32_t clientNum, int32_t team)
{
    const game_hudelem_t *const hud = HudElem_Alloc(clientNum, team);
    if (!hud)
        Scr_Error("out of hudelems");
    Scr_AddHudElem(hud);
}

// jb_mp_s: 0x1015C030
void GScr_NewHudElem()
{
    HudElem_New(ENTITYNUM_NONE, TEAM_FREE);
}

// jb_mp_s: 0x1015BF60
void GScr_NewClientHudElem()
{
    const gentity_t *const ent = Scr_GetEntity(0);
    if (!ent->client)
        Scr_ParamError(0, "not a client");
    HudElem_New(ent->s.number, TEAM_FREE);
}

// jb_mp_s: 0x1015BE70
void GScr_NewTeamHudElem()
{
    const char *const name = SL_ConvertToString(Scr_GetConstString(0));
    int32_t team = TEAM_FREE;
    if (strcmp(name, "allies") == 0)
        team = TEAM_ALLIES;
    else if (strcmp(name, "axis") == 0)
        team = TEAM_AXIS;
    else if (strcmp(name, "spectator") == 0)
        team = TEAM_SPECTATOR;
    else
        Scr_ParamError(0, va("team \"%s\" should be \"allies\", \"axis\", or \"spectator\"", name));
    HudElem_New(ENTITYNUM_NONE, team);
}

// ---- methods ----

static game_hudelem_t *HECmd_GetHudElem(scr_entref_t entref)
{
    if (entref.classnum != SCR_CLASS_HUDELEM)
        Scr_ObjectError("not a hud element");
    return &g_hudelems[entref.entnum];
}

// Everything that belongs to one kind of element.
static void HudElem_ClearTypeSettings(game_hudelem_t *hud)
{
    hudelem_t &elem = hud->elem;
    elem.width = 0;
    elem.height = 0;
    elem.materialIndex = 0;
    elem.fromWidth = 0;
    elem.fromHeight = 0;
    elem.scaleStartTime = 0;
    elem.scaleTime = 0;
    elem.fromX = 0.0f;
    elem.fromY = 0.0f;
    elem.fromAlignOrg = 0;
    elem.fromAlignScreen = 0;
    elem.time = 0;
    elem.duration = 0;
    elem.value = 0.0f;
    elem.text = 0;
}

// jb_mp_s: 0x1015C930
static void HECmd_SetText(scr_entref_t entref)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    char string[1024];
    Scr_ConstructMessageString(0, (int32_t)Scr_GetNumParam() - 1, "Hud Elem String", string, sizeof(string));
    HudElem_ClearTypeSettings(hud);
    hud->elem.type = HE_TYPE_TEXT;
    hud->elem.text = G_LocalizedStringIndex(string);
}

// jb_mp_s: 0x1015C500
static void HECmd_ClearAllTextAfterHudElem(scr_entref_t entref)
{
    const game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    if (!hud->elem.text)
        Scr_Error("Hud elem doesn't reference any text.  Make sure to call setText before using "
                  "clearAllTextAfterHudElem.");
    for (int32_t i = hud->elem.text + 1; i < CS_LOCALIZED_STRINGS_COUNT; ++i)
        gi.setConfigstring(CS_LOCALIZED_STRINGS + i, "");
}

// jb_mp_s: 0x1015B990
static void HECmd_SetPlayerNameString(scr_entref_t entref)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    const gentity_t *const ent = Scr_GetEntity(0);
    if (!ent->client)
    {
        gi.print(23, "Invalid entity passed to hudelem setplayernamestring(), entity is not a client\n");
        return;
    }
    HudElem_ClearTypeSettings(hud);
    hud->elem.type = HE_TYPE_PLAYERNAME;
    hud->elem.value = (float)ent->s.number;
}

// jb_mp_s: 0x1015C380
static void HECmd_SetMapNameString(scr_entref_t entref)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    const char *const name = SL_ConvertToString(Scr_GetConstString(0));
    if (!name)
    {
        gi.print(23, "Invalid mapname passed to hudelem setmapnamestring()\n");
        return;
    }
    gi.setConfigstring(CS_MAP_NAME, name);
    HudElem_ClearTypeSettings(hud);
    hud->elem.type = HE_TYPE_MAPNAME;
}

// jb_mp_s: 0x1015C430
static void HECmd_SetGameTypeString(scr_entref_t entref)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    const char *const script = SL_ConvertToString(Scr_GetConstString(0));
    if (!script)
    {
        gi.print(23, "Invalid entity passed to hudelem setgametypestring()\n");
        return;
    }
    if (!Scr_GetGameTypeNameForScript(script))
    {
        gi.print(23, va("Invalid gametype '%s'\n", script));
        return;
    }
    gi.setConfigstring(CS_GAMETYPE_NAME, script);
    HudElem_ClearTypeSettings(hud);
    hud->elem.type = HE_TYPE_GAMETYPE;
    hud->elem.value = (float)CS_GAMETYPE_NAME;
}

static void HudElem_GetSize(uint32_t firstParam, int32_t *width, int32_t *height)
{
    *width = Scr_GetInt(firstParam);
    if (*width < 0)
        Scr_ParamError(firstParam, va("width %i < 0", *width));
    *height = Scr_GetInt(firstParam + 1);
    if (*height < 0)
        Scr_ParamError(firstParam + 1, va("height %i < 0", *height));
}

// jb_mp_s: 0x1015C810
static void HECmd_SetShader(scr_entref_t entref)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    const uint32_t count = Scr_GetNumParam();
    if (count != 1 && count != 3)
        Scr_Error("USAGE: <hudelem> setShader(\"shadername\"[, optional_width, optional_height]);");
    const int32_t materialIndex = G_MaterialIndex(SL_ConvertToString(Scr_GetConstString(0)));
    int32_t width = 0;
    int32_t height = 0;
    if (count == 3)
        HudElem_GetSize(1, &width, &height);
    HudElem_ClearTypeSettings(hud);
    hud->elem.type = HE_TYPE_MATERIAL;
    hud->elem.materialIndex = materialIndex;
    hud->elem.width = width;
    hud->elem.height = height;
}

// jb_mp_s: 0x1015B850
static void HECmd_SetTimer_Internal(scr_entref_t entref, he_type_t type, const char *cmdName)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    if (Scr_GetNumParam() != 1)
        Scr_Error(va("USAGE: <hudelem> %s(time_in_seconds);\n", cmdName));
    const int32_t time = SnapFloatToIntUp(Scr_GetFloat(0) * 1000.0f);
    if (time <= 0 && type != HE_TYPE_TIMER_UP)
        Scr_ParamError(0, va("time %g should be > 0", (float)time * 0.001f));
    HudElem_ClearTypeSettings(hud);
    hud->elem.type = type;
    hud->elem.time = level.time + time;
}

static void HECmd_SetTimer(scr_entref_t entref)
{
    HECmd_SetTimer_Internal(entref, HE_TYPE_TIMER_DOWN, "setTimer");
}

static void HECmd_SetTimerUp(scr_entref_t entref)
{
    HECmd_SetTimer_Internal(entref, HE_TYPE_TIMER_UP, "setTimerUp");
}

static void HECmd_SetTenthsTimer(scr_entref_t entref)
{
    HECmd_SetTimer_Internal(entref, HE_TYPE_TENTHS_TIMER_DOWN, "setTenthsTimer");
}

static void HECmd_SetTenthsTimerUp(scr_entref_t entref)
{
    HECmd_SetTimer_Internal(entref, HE_TYPE_TENTHS_TIMER_UP, "setTenthsTimerUp");
}

// jb_mp_s: 0x1015C5A0
static void HECmd_SetClock_Internal(scr_entref_t entref, he_type_t type, const char *cmdName)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    const uint32_t count = Scr_GetNumParam();
    if (count != 3 && count != 5)
        Scr_Error(va("USAGE: <hudelem> %s(time_in_seconds, total_clock_time_in_seconds, shadername[, width, "
                     "height]);\n",
            cmdName));
    const int32_t time = SnapFloatToIntUp(Scr_GetFloat(0) * 1000.0f);
    if (time <= 0 && type != HE_TYPE_CLOCK_UP)
        Scr_ParamError(0, va("time %g should be > 0", (float)time * 0.001f));
    const int32_t duration = SnapFloatToIntUp(Scr_GetFloat(1) * 1000.0f);
    if (duration <= 0)
        Scr_ParamError(1, va("duration %g should be > 0", (float)duration * 0.001f));
    const int32_t materialIndex = G_MaterialIndex(SL_ConvertToString(Scr_GetConstString(2)));
    int32_t width = 0;
    int32_t height = 0;
    if (count == 5)
        HudElem_GetSize(3, &width, &height);
    HudElem_ClearTypeSettings(hud);
    hud->elem.type = type;
    hud->elem.time = level.time + time;
    hud->elem.duration = duration;
    hud->elem.materialIndex = materialIndex;
    hud->elem.width = width;
    hud->elem.height = height;
}

static void HECmd_SetClock(scr_entref_t entref)
{
    HECmd_SetClock_Internal(entref, HE_TYPE_CLOCK_DOWN, "setClock");
}

static void HECmd_SetClockUp(scr_entref_t entref)
{
    HECmd_SetClock_Internal(entref, HE_TYPE_CLOCK_UP, "setClockUp");
}

// jb_mp_s: 0x1015B7E0
static void HECmd_SetValue(scr_entref_t entref)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    const float value = Scr_GetFloat(0);
    HudElem_ClearTypeSettings(hud);
    hud->elem.type = HE_TYPE_VALUE;
    hud->elem.value = value;
}

// jb_mp_s: 0x1015B7A0
static void HECmd_SetWaypoint(scr_entref_t entref)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    hud->elem.value = (float)Scr_GetInt(0);
    hud->elem.type = HE_TYPE_WAYPOINT;
}

static int32_t HudElem_GetEffectTime(const char *what)
{
    const float seconds = Scr_GetFloat(0);
    if (seconds <= 0.0f)
        Scr_ParamError(0, va("%s time %g <= 0", what, seconds));
    if (seconds > MAX_HUDELEM_SECONDS)
        Scr_ParamError(0, va("%s time %g > 60", what, seconds));
    return SnapFloatToInt(seconds * 1000.0f);
}

// The color in the middle of a fade. BG_LerpHudColors, jb_mp_s: 0x1020E090
static void HudElem_LerpColors(const hudelem_t *elem, int32_t time, hudelem_color_t *toColor)
{
    int32_t delta = time - elem->fadeStartTime;
    if (elem->fadeTime <= 0 || delta >= elem->fadeTime)
    {
        *toColor = elem->color;
        return;
    }
    if (delta < 0)
        delta = 0;
    const float lerp = (float)delta / (float)elem->fadeTime;
    const auto mix = [lerp](uint8_t from, uint8_t to) {
        return (uint8_t)(int32_t)((double)(to - from) * lerp + from);
    };
    toColor->channels.r = mix(elem->fromColor.channels.r, elem->color.channels.r);
    toColor->channels.g = mix(elem->fromColor.channels.g, elem->color.channels.g);
    toColor->channels.b = mix(elem->fromColor.channels.b, elem->color.channels.b);
    toColor->channels.a = mix(elem->fromColor.channels.a, elem->color.channels.a);
}

// jb_mp_s: 0x1015B670
static void HECmd_FadeOverTime(scr_entref_t entref)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    const int32_t fadeTime = HudElem_GetEffectTime("fade");
    hudelem_color_t fromColor;
    HudElem_LerpColors(&hud->elem, level.time, &fromColor);
    hud->elem.fromColor = fromColor;
    hud->elem.fadeStartTime = level.time;
    hud->elem.fadeTime = fadeTime;
}

// The size in the middle of a scaling is not used: the start is the full size of the last one.
// jb_mp_s: 0x1015B500
static void HECmd_ScaleOverTime(scr_entref_t entref)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    if (Scr_GetNumParam() != 3)
        Scr_Error("hudelem scaleOverTime(time_in_seconds, new_width, new_height)");
    const int32_t scaleTime = HudElem_GetEffectTime("scale");
    const int32_t width = Scr_GetInt(1);
    const int32_t height = Scr_GetInt(2);
    hud->elem.scaleStartTime = level.time;
    hud->elem.scaleTime = scaleTime;
    hud->elem.fromWidth = hud->elem.width;
    hud->elem.fromHeight = hud->elem.height;
    hud->elem.width = width;
    hud->elem.height = height;
}

// jb_mp_s: 0x1015B3D0
static void HECmd_MoveOverTime(scr_entref_t entref)
{
    game_hudelem_t *const hud = HECmd_GetHudElem(entref);
    const int32_t moveTime = HudElem_GetEffectTime("move");
    hud->elem.moveStartTime = level.time;
    hud->elem.moveTime = moveTime;
    hud->elem.fromX = hud->elem.x;
    hud->elem.fromY = hud->elem.y;
    hud->elem.fromAlignOrg = hud->elem.alignOrg;
    hud->elem.fromAlignScreen = hud->elem.alignScreen;
}

// jb_mp_s: 0x1015B3A0
static void HECmd_Reset(scr_entref_t entref)
{
    HudElem_SetDefaults(HECmd_GetHudElem(entref));
}

// jb_mp_s: 0x1015C230
static void HECmd_Destroy(scr_entref_t entref)
{
    HudElem_Free(HECmd_GetHudElem(entref));
}

// Does nothing on PC. jb_mp_s: 0x1015AD80
static void HECmd_SetPulseFX(scr_entref_t)
{
}

// jb_mp_s: 0x104B20C0
static const ScriptMethod s_hudMethods[] = {
    { "settext", HECmd_SetText, 0x1015C930, false },
    { "clearalltextafterhudelem", HECmd_ClearAllTextAfterHudElem, 0x1015C500, false },
    { "setplayernamestring", HECmd_SetPlayerNameString, 0x1015B990, false },
    { "setmapnamestring", HECmd_SetMapNameString, 0x1015C380, false },
    { "setgametypestring", HECmd_SetGameTypeString, 0x1015C430, false },
    { "setshader", HECmd_SetShader, 0x1015C810, false },
    { "settimer", HECmd_SetTimer, 0x1015BAA0, false },
    { "settimerup", HECmd_SetTimerUp, 0x1015BA80, false },
    { "settenthstimer", HECmd_SetTenthsTimer, 0x1015BA60, false },
    { "settenthstimerup", HECmd_SetTenthsTimerUp, 0x1015BA40, false },
    { "setclock", HECmd_SetClock, 0x1015CA80, false },
    { "setclockup", HECmd_SetClockUp, 0x1015CA60, false },
    { "setvalue", HECmd_SetValue, 0x1015B7E0, false },
    { "setwaypoint", HECmd_SetWaypoint, 0x1015B7A0, false },
    { "fadeovertime", HECmd_FadeOverTime, 0x1015B670, false },
    { "scaleovertime", HECmd_ScaleOverTime, 0x1015B500, false },
    { "moveovertime", HECmd_MoveOverTime, 0x1015B3D0, false },
    { "reset", HECmd_Reset, 0x1015B3A0, false },
    { "destroy", HECmd_Destroy, 0x1015C230, false },
    { "setpulsefx", HECmd_SetPulseFX, 0x1015AD80, false },
};

const ScriptMethod *HudElem_GetMethod(const char *name)
{
    for (const ScriptMethod &method : s_hudMethods)
    {
        if (strcmp(method.name, name) == 0)
            return &method;
    }
    return nullptr;
}

} // namespace qos
