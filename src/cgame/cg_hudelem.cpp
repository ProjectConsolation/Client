// The hud elements of the game scripts. cgame/cg_hudelem.cpp of the original.

#include "cg_local.h"
#include "cg_math.h"
#include "cg_text.h"
#include "universal/snap_float.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace qos
{

using namespace bg_math;

constexpr float HUD_ALIGN[4] = { 0.0f, 0.5f, 1.0f, 0.0f }; // 0x104B7834: left or top, middle, right or bottom

struct cg_hudelem_t // 0x238 bytes in the DLL
{
    float x;
    float y;
    float width;
    float height;
    char hudElemLabel[256];
    float labelWidth;
    char hudElemText[256];
    float textWidth;
    Font_s *font;
    float fontScale;
    float fontHeight;
    float color[4];
    int32_t timeNow;
};

static bool CG_IsTextElem(he_type_t type)
{
    return (type >= HE_TYPE_TEXT && type <= HE_TYPE_GAMETYPE)
        || (type >= HE_TYPE_TIMER_DOWN && type <= HE_TYPE_TENTHS_TIMER_UP);
}

// 0 before the start, 1 at the end or without a duration.
static float CG_HudFraction(int32_t now, int32_t start, int32_t duration)
{
    const int32_t passed = now - start;
    if (duration <= 0 || passed >= duration)
        return 1.0f;
    return passed <= 0 ? 0.0f : (float)passed / (float)duration;
}

// jb_mp_s: 0x1020E090
static void BG_LerpHudColors(const hudelem_t *elem, int32_t time, uint8_t (&color)[4])
{
    const hudelem_channels_t &to = elem->color.channels;
    const hudelem_channels_t &from = elem->fromColor.channels;
    const uint8_t a[4] = { from.r, from.g, from.b, from.a };
    const uint8_t b[4] = { to.r, to.g, to.b, to.a };
    const float fraction = CG_HudFraction(time, elem->fadeStartTime, elem->fadeTime);
    for (int32_t i = 0; i < 4; ++i)
        color[i] = fraction == 1.0f ? b[i] : (uint8_t)(int32_t)((double)(b[i] - a[i]) * fraction + a[i]);
}

// jb_mp_s: 0x102BA5F0
static int32_t CG_GetHudElemTime(const hudelem_t *elem, int32_t timeNow)
{
    int32_t time = 0;
    switch (elem->type)
    {
    case HE_TYPE_TIMER_DOWN:
        time = elem->time - timeNow + 999; // a second is shown until it is over
        break;
    case HE_TYPE_TIMER_UP:
    case HE_TYPE_TENTHS_TIMER_UP:
    case HE_TYPE_CLOCK_UP:
        time = timeNow - elem->time;
        break;
    case HE_TYPE_TENTHS_TIMER_DOWN:
        time = elem->time - timeNow + 99;
        break;
    case HE_TYPE_CLOCK_DOWN:
        time = elem->time - timeNow;
        break;
    default:
        break;
    }
    return time < 0 ? 0 : time;
}

// jb_mp_s: 0x102BA9A0, 0x102BA910
static void CG_TimerString(const hudelem_t *elem, int32_t timeNow, bool tenths, char (&text)[256])
{
    const int32_t time = CG_GetHudElemTime(elem, timeNow);
    const int32_t seconds = time / 1000;
    const int32_t minutes = seconds / 60;
    const int32_t hours = minutes / 60;
    if (hours && tenths)
        std::snprintf(text, sizeof(text), "%i:%02i:%02i.%i", hours, minutes % 60, seconds % 60, time / 100 % 10);
    else if (hours)
        std::snprintf(text, sizeof(text), "%i:%02i:%02i", hours, minutes % 60, seconds % 60);
    else if (tenths)
        std::snprintf(text, sizeof(text), "%i:%02i.%i", minutes, seconds % 60, time / 100 % 10);
    else if (seconds < 60)
        std::snprintf(text, sizeof(text), "%02i", seconds);
    else
        std::snprintf(text, sizeof(text), "%i:%02i", minutes, seconds % 60);
}

// jb_mp_s: 0x102A8A50
static Material *CG_GetServerMaterial(int32_t index)
{
    if (index < 1 || index > 127)
        return nullptr;
    const char *name = CG_ConfigString(CS_SERVER_MATERIALS + index);
    return name[0] && std::strlen(name) < 64 ? CG_RegisterMaterial(name) : nullptr;
}

// ---- texts with keys ----

// The keys of a command, or of a command that does the same. jb_mp_s: 0x102BB870
static bool CG_FindBoundKey(int32_t localClientNum, const char *command, char *text, int32_t size)
{
    if (cgi.getKeyBinding(localClientNum, command, text, size))
        return true;
    struct Alternative
    {
        const char *command;
        const char *others[5];
    };
    static const Alternative alternatives[] = {
        { "+use", { "+usereload" } },
        { "+reload", { "+usereload" } },
        { "+gostand", { "+gostand2", "+gostand_corner", "+stance", "+stance2" } },
        { "+holdbreath", { "+walk_breath", "+melee_breath", "+breath_corner" } },
        { "+melee", { "+melee_breath", "+melee_qk", "+melee_qk_coverexit" } },
        { "+melee_breath", { "+melee", "+melee_qk", "+melee_qk_coverexit" } },
        { "+melee_qk", { "+melee", "+melee_breath", "+melee_qk_coverexit" } },
        { "+melee_qk_coverexit", { "+melee", "+melee_breath", "+melee_qk" } },
        { "+cover", { "+cover2" } },
        { "+usereload", { "+use", "+reload" } },
    };
    for (const Alternative &alternative : alternatives)
    {
        if (std::strcmp(alternative.command, command))
            continue;
        for (const char *other : alternative.others)
        {
            if (other && cgi.getKeyBinding(localClientNum, other, text, size))
                return true;
        }
        return false;
    }
    if (std::strcmp(command, "weapnext") && std::strcmp(command, "weapprev"))
    {
        CG_Printf(0, "CG_FindBindedDirective : %s is Unbounded.\n", command);
        return false;
    }
    // Both of the keys that choose a weapon; nothing at all without any.
    char primary[128], sidearm[128];
    text[0] = 0;
    const bool hasPrimary = cgi.getKeyBinding(localClientNum, "weapprimary", primary, sizeof(primary));
    const bool hasSidearm = cgi.getKeyBinding(localClientNum, "weapsidearm", sidearm, sizeof(sidearm));
    if (hasPrimary && hasSidearm)
        std::snprintf(text, size, "%s %s %s", primary, cgi.localize("KEY_OR"), sidearm);
    else if (hasPrimary || hasSidearm)
        strncpy_s(text, size, hasPrimary ? primary : sidearm, _TRUNCATE);
    return true;
}

// "[{+activate}]" in a text becomes the key. jb_mp_s: 0x102BBDA0, 0x102BBC30
void CG_TranslateHudElemMessage(int32_t localClientNum, const char *message, const char *messageType, char *buffer,
    int32_t size)
{
    const char *text = cgi.localizeMessage(message, messageType);
    if (std::strlen(text) + 1 > 256) // left out as a whole
        return;
    std::string out = text;
    for (size_t at = 0; (at = out.find("[{", at)) != std::string::npos;)
    {
        // One without a command, or one whose keys make the text too long, ends it: all behind it stays as it is.
        const size_t end = out.find("}]", at);
        if (end == std::string::npos || end == at + 2)
            break;
        char key[256];
        CG_FindBoundKey(localClientNum, out.substr(at + 2, end - at - 2).c_str(), key, sizeof(key));
        const size_t keyLength = std::strlen(key);
        if (out.size() - (end + 2 - at) + keyLength + 1 > 256)
            break;
        out.replace(at, end + 2 - at, key);
        at += keyLength;
    }
    strncpy_s(buffer, size, out.c_str(), _TRUNCATE);
}

// ---- layout ----

static float CG_TextWidth(const cg_hudelem_t *cghe, const char *text)
{
    const float scale = (float)(cghe->fontScale * 48.0 / (float)cghe->font->pixelHeight);
    return (float)(int32_t)((double)cgi.textWidth(text, 0, cghe->font) * scale);
}

// Which font has the right size. 0x102BBE40
static void CG_SetupHudElemFont(const hudelem_t *elem, cg_hudelem_t *cghe)
{
    float xScale, yScale;
    cgi.getVirtualScale(&xScale, &yScale);
    float scale = elem->fontScale;
    if (elem->font == 0)
        scale = (float)(scale * 0.25);
    else if (elem->font == 1)
        scale = (float)(scale * 0.5);
    else if (elem->font == 2)
        scale = (float)(scale * 0.3333333432674408);
    cghe->fontScale = scale * yScale;
    cghe->font = cgi.getHudFont(elem->font, cghe->fontScale);
    const float height = (float)cghe->font->pixelHeight;
    cghe->fontHeight = (float)(int32_t)((double)(float)(cghe->fontScale * 48.0 / height) * height);
}

// Real pixels of a size of an element, that can change over time. jb_mp_s: 0x102BAD40, 0x102BAE60
static float CG_HudElemSize(const hudelem_t *elem, const cg_hudelem_t *cghe, bool isHeight)
{
    float xScale, yScale;
    cgi.getVirtualScale(&xScale, &yScale);
    int32_t displayWidth, displayHeight;
    float aspect;
    cgi.getDisplay(&displayWidth, &displayHeight, &aspect);
    auto toReal = [&](int32_t size, int32_t alignScreen) {
        if (!size)
            return cghe->fontHeight;
        const int32_t align = isHeight ? alignScreen & 7 : alignScreen >> 3 & 7;
        if (align == 4) // stretched over the whole screen
            return (float)size * (isHeight ? (float)displayHeight / 480.0f : (float)displayWidth / 640.0f);
        return (float)size * (isHeight ? yScale : xScale);
    };
    const float to = toReal(isHeight ? elem->height : elem->width, elem->alignScreen);
    const float fraction = CG_HudFraction(cghe->timeNow, elem->scaleStartTime, elem->scaleTime);
    if (fraction == 1.0f)
        return to;
    const float from = toReal(isHeight ? elem->fromHeight : elem->fromWidth, elem->fromAlignScreen);
    return LerpFloat(from, to, fraction);
}

static void CG_HudElemPlace(float x, float y, int32_t alignOrg, int32_t alignScreen, const cg_hudelem_t *cghe,
    float *out)
{
    cgi.applyAlign(&x, &y, alignScreen >> 3 & 7, alignScreen & 7);
    out[0] = x - HUD_ALIGN[alignOrg >> 2 & 3] * cghe->width;
    out[1] = y - HUD_ALIGN[alignOrg & 3] * cghe->height;
}

// jb_mp_s: 0x102BAAA0
static void CG_SetHudElemPosition(const hudelem_t *elem, cg_hudelem_t *cghe)
{
    float to[2];
    CG_HudElemPlace(elem->x, elem->y, elem->alignOrg, elem->alignScreen, cghe, to);
    const float fraction = CG_HudFraction(cghe->timeNow, elem->moveStartTime, elem->moveTime);
    if (fraction == 1.0f)
    {
        cghe->x = (float)SnapFloatToInt(to[0]);
        cghe->y = (float)SnapFloatToInt(to[1]);
        return;
    }
    float from[2];
    CG_HudElemPlace(elem->fromX, elem->fromY, elem->fromAlignOrg, elem->fromAlignScreen, cghe, from);
    cghe->x = LerpFloat(from[0], to[0], fraction);
    cghe->y = LerpFloat(from[1], to[1], fraction);
}

// The middle of a line that is lower than the element. jb_mp_s: 0x102BA6C0
static float CG_AlignInElem(const hudelem_t *elem, const cg_hudelem_t *cghe, float ownHeight)
{
    const float extra = cghe->height - ownHeight;
    const float to = cghe->y + HUD_ALIGN[elem->alignOrg & 3] * extra;
    const float fraction = CG_HudFraction(cghe->timeNow, elem->moveStartTime, elem->moveTime);
    if (fraction == 1.0f)
        return to;
    // The DLL has the two mixed up: while the element moves, the line goes away from its new place, then it jumps there.
    const float from = cghe->y + HUD_ALIGN[elem->fromAlignOrg & 3] * extra;
    return (float)(((double)from - to) * fraction + from);
}

// jb_mp_s: 0x102BBE40
static void CG_GetHudElemInfo(int32_t localClientNum, const hudelem_t *elem, cg_hudelem_t *cghe)
{
    CG_SetupHudElemFont(elem, cghe);
    cghe->hudElemLabel[0] = 0;
    cghe->hudElemText[0] = 0;
    if (elem->label)
    {
        CG_TranslateHudElemMessage(localClientNum, CG_ConfigString(CS_LOCALIZED_STRINGS + elem->label),
            "hudelem string", cghe->hudElemLabel, sizeof(cghe->hudElemLabel));
    }
    switch (elem->type)
    {
    case HE_TYPE_TEXT:
        if (elem->text)
        {
            CG_TranslateHudElemMessage(localClientNum, CG_ConfigString(CS_LOCALIZED_STRINGS + elem->text),
                "hudelem string", cghe->hudElemText, sizeof(cghe->hudElemText));
        }
        break;
    case HE_TYPE_VALUE:
        std::snprintf(cghe->hudElemText, sizeof(cghe->hudElemText), "%g", elem->value);
        break;
    case HE_TYPE_PLAYERNAME:
    {
        const int32_t client = SnapFloatToInt(elem->value);
        if (client >= 0 && client < com_playerSlots)
            CG_CopyString(cghe->hudElemText, cg.bgs.clientinfo[client].name);
        break;
    }
    case HE_TYPE_MAPNAME:
        CG_CopyString(cghe->hudElemText, CG_ConfigString(CS_MAP_NAME));
        break;
    case HE_TYPE_GAMETYPE:
        CG_CopyString(cghe->hudElemText, CG_ConfigString(CS_GAMETYPE_NAME));
        break;
    case HE_TYPE_TIMER_DOWN:
    case HE_TYPE_TIMER_UP:
        CG_TimerString(elem, cghe->timeNow, false, cghe->hudElemText);
        break;
    case HE_TYPE_TENTHS_TIMER_DOWN:
    case HE_TYPE_TENTHS_TIMER_UP:
        CG_TimerString(elem, cghe->timeNow, true, cghe->hudElemText);
        break;
    default:
        break;
    }
    // "&&1" in the label is where the text goes. jb_mp_s: 0x102BB3F0
    if (cghe->hudElemLabel[0] && cghe->hudElemText[0])
    {
        const char *place = std::strstr(cghe->hudElemLabel, "&&1");
        const int32_t before = place ? (int32_t)(place - cghe->hudElemLabel) : (int32_t)std::strlen(cghe->hudElemLabel);
        char combined[256];
        std::snprintf(combined, sizeof(combined), "%.*s%s%s", before, cghe->hudElemLabel, cghe->hudElemText,
            place ? place + 3 : "");
        CG_CopyString(cghe->hudElemText, combined);
        cghe->hudElemLabel[0] = 0;
    }
    cghe->labelWidth = cghe->hudElemLabel[0] ? CG_TextWidth(cghe, cghe->hudElemLabel) : 0.0f;
    cghe->textWidth = cghe->hudElemText[0] ? CG_TextWidth(cghe, cghe->hudElemText) : 0.0f;
    if (CG_IsTextElem(elem->type))
    {
        cghe->width = cghe->textWidth + cghe->labelWidth;
        cghe->height = cghe->fontHeight;
    }
    else
    {
        cghe->width = CG_HudElemSize(elem, cghe, false) + cghe->labelWidth;
        // Never lower than a line of text: the DLL means to ask for a label, but asks for its address (0x102BB110).
        cghe->height = std::fmax(CG_HudElemSize(elem, cghe, true), cghe->fontHeight);
    }
    CG_SetHudElemPosition(elem, cghe);
}

// jb_mp_s: 0x102BB280
static void CG_DrawHudElemString(const hudelem_t *elem, const cg_hudelem_t *cghe, const char *text)
{
    float xScale, yScale;
    cgi.getVirtualScale(&xScale, &yScale);
    const float scale = (float)(cghe->fontScale * 48.0 / (float)cghe->font->pixelHeight);
    const float y = CG_AlignInElem(elem, cghe, cghe->fontHeight) + cghe->fontHeight;
    cgi.drawScreenText(text, 0x7FFFFFFF, cghe->font, cghe->x, y, scale * (xScale / yScale), scale, cghe->color, 3);
}

// A waypoint in the world. jb_mp_s: 0x102BAF80
static void CG_DrawHudElemWaypoint(const hudelem_t *elem)
{
    uint8_t color[4];
    BG_LerpHudColors(elem, cg.time, color);
    if (!color[3])
        return;
    Material *material = CG_GetServerMaterial(elem->materialIndex);
    if (!material || !cgv.ui_3dwaypointtext.enabled)
        return;
    const float fraction = CG_HudFraction(cg.time, elem->scaleStartTime, elem->scaleTime);
    float size = LerpFloat((float)elem->fromHeight, (float)elem->height, fraction);
    if (size == 0.0f)
        return;
    const bool constantSize = elem->value > 0.0f;
    if (constantSize)
        size = (float)(size * 0.00430000014603138);
    const float origin[3] = { elem->x, elem->y, elem->z };
    // The colour is that of the element; the sprites of the players' heads are always white.
    cgi.addColoredSprite(material, origin, size, color, constantSize);
}

// jb_mp_s: 0x102BC3B0
static void CG_DrawSingleHudElem2d(int32_t localClientNum, const hudelem_t *elem)
{
    if (elem->type == HE_TYPE_WAYPOINT)
        return;
    uint8_t color[4];
    BG_LerpHudColors(elem, cg.time, color);
    if (!color[3])
        return;
    cg_hudelem_t cghe{};
    cghe.timeNow = cg.time;
    for (int32_t i = 0; i < 4; ++i)
        cghe.color[i] = (float)(color[i] * 0.003921568859368563);
    CG_GetHudElemInfo(localClientNum, elem, &cghe);
    if (cghe.hudElemLabel[0])
    {
        CG_DrawHudElemString(elem, &cghe, cghe.hudElemLabel);
        cghe.x += cghe.labelWidth;
    }
    if (CG_IsTextElem(elem->type))
    {
        if (cghe.hudElemText[0])
            CG_DrawHudElemString(elem, &cghe, cghe.hudElemText);
        return;
    }
    Material *material = CG_GetServerMaterial(elem->materialIndex);
    if (!material)
        return;
    const float width = CG_HudElemSize(elem, &cghe, false);
    const float height = CG_HudElemSize(elem, &cghe, true);
    cgi.drawStretchPic(cghe.x, CG_AlignInElem(elem, &cghe, height), width, height, cghe.color, material);
    if (elem->type != HE_TYPE_CLOCK_DOWN && elem->type != HE_TYPE_CLOCK_UP)
        return;
    // The hand of the clock is the material with "needle" behind its name. jb_mp_s: 0x102BB600
    const float time = (float)CG_GetHudElemTime(elem, cghe.timeNow);
    const float angle = elem->duration ? (float)(time * 360.0 / (float)elem->duration)
                                       : (float)(time * 0.006000000052154064);
    Material *needle = CG_RegisterMaterial(CG_va("%sneedle", material->name));
    constexpr int32_t realPixels = 5;
    cgi.drawRotatedPic(cghe.x, CG_AlignInElem(elem, &cghe, height), width, height, realPixels, realPixels,
        AngleNormalize360(angle), cghe.color, needle);
}

// jb_mp_s: 0x102BA4B0
static int CompareHudElems(const void *a, const void *b)
{
    const float difference = (*(const hudelem_t *const *)a)->sort - (*(const hudelem_t *const *)b)->sort;
    return difference < 0.0f ? -1 : difference > 0.0f;
}

// All elements of the snapshot, the lowest 'sort' first. Which of two equal ones comes first is up to qsort, as in the
// DLL. jb_mp_s: 0x102BA650
static int32_t CG_GetSortedHudElems(const hudelem_t *(&elems)[2 * MAX_HUDELEMS])
{
    int32_t count = 0;
    for (const hudelem_t *list : { cg.nextSnap->ps.hud.current, cg.nextSnap->ps.hud.archival })
        for (int32_t i = 0; i < MAX_HUDELEMS && list[i].type != HE_TYPE_FREE; ++i)
            elems[count++] = &list[i];
    std::qsort(elems, (size_t)count, sizeof(elems[0]), CompareHudElems);
    return count;
}

// The waypoints are pictures in the world. jb_mp_s: 0x102BB220
void CG_AddHudElemWaypoints()
{
    if (!CG_ShouldDrawHud())
        return;
    const hudelem_t *elems[2 * MAX_HUDELEMS];
    const int32_t count = CG_GetSortedHudElems(elems);
    for (int32_t i = 0; i < count; ++i)
        if (elems[i]->type == HE_TYPE_WAYPOINT)
            CG_DrawHudElemWaypoint(elems[i]);
}

// jb_mp_s: 0x102BC580
void CG_Draw2dHudElems(int32_t localClientNum, bool foreground)
{
    enum : int32_t // hudelem_t::flags
    {
        HUDELEM_FOREGROUND = 1,
        HUDELEM_HIDE_WHEN_DEAD = 2,
        HUDELEM_HIDE_WHEN_IN_MENU = 4,
    };
    const hudelem_t *elems[2 * MAX_HUDELEMS];
    const int32_t count = CG_GetSortedHudElems(elems);
    const bool isDead = cg.nextSnap->ps.pm_type >= PM_DEAD;
    for (int32_t i = 0; i < count; ++i)
    {
        const int32_t flags = elems[i]->flags;
        if (isDead && flags & HUDELEM_HIDE_WHEN_DEAD)
            continue;
        if (((flags & HUDELEM_FOREGROUND) != 0) != foreground)
            continue;
        if (flags & HUDELEM_HIDE_WHEN_IN_MENU && cgi.isAnyMenuOpen())
            continue;
        CG_DrawSingleHudElem2d(localClientNum, elems[i]);
    }
}

} // namespace qos
