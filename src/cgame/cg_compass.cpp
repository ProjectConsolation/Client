// The minimap and the full map of the hud: map, players, vehicles, objectives, radar.

#include "bgame/bg_weapons.h"
#include "cg_dvars.h"
#include "cg_import.h"
#include "cg_local.h"
#include "cg_math.h"
#include "cg_text.h"
#include "database/zone/load_menu.h"
#include "database/zone/load_render.h"
#include "qcommon/com_configstrings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace qos
{

using namespace bg_math;

constexpr int32_t COMPASS_KEEP_MSEC = 1500;    // how long a place is shown without news
constexpr int32_t COMPASS_TALK_MSEC = 3000;
constexpr int32_t MAX_COMPASS_VEHICLES = 8;
constexpr uint32_t EF_COMPASS_TALKING = 0x400000;    // my name; of an entity
constexpr uint32_t PEF_COMPASS_TALKING = 0x800000;   // my name; of the player state
constexpr uint32_t PERK_SEE_PROXMINES = 1u << 7;     // my name
constexpr uint32_t PERK_SEE_ENEMIES = 1u << 24;      // my name

// What the compass knows of a player. 0x114937D0, 40 bytes
struct CompassPlayer
{
    int32_t lastUpdate;
    float pos[2];     // no more than 1 in both axes: only the direction is known
    float pingPos[2]; // where the radar or a shot showed an enemy
    float yaw;
    int32_t talkEndTime;
    int32_t shotTime;
    int32_t radarTime;
    bool isEnemy;
};
static CompassPlayer s_compassPlayers[MAX_CLIENTS];

// 0x11493710, 24 bytes
struct CompassVehicle
{
    int32_t entityNum;
    int32_t lastUpdate;
    float pos[2];
    float yaw;
    int32_t team;
};
static CompassVehicle s_compassVehicles[MAX_COMPASS_VEHICLES];

struct CompassRect
{
    float x, y, w, h;
    float CenterX() const { return (float)(w * 0.5 + x); }
    float CenterY() const { return (float)(h * 0.5 + y); }
};

static bool RotatesWithView(CompassType type)
{
    return type == COMPASS_TYPE_PARTIAL && cgv.compassRotation.enabled;
}

static bool IsEnemyTeam(int32_t team)
{
    const int32_t own = cg.bgs.clientinfo[cg.nextSnap->ps.clientNum].team;
    return !own || team != own;
}

// ---- what is known ----

// jb_mp_s: 0x102808C0
void CG_ClearCompassPingData()
{
    std::memset(s_compassPlayers, 0, sizeof(s_compassPlayers));
    std::memset(s_compassVehicles, 0, sizeof(s_compassVehicles));
}

// The material and the place of the map. jb_mp_s: 0x102B3E20
void CG_ParseMinimap()
{
    const char *text = CG_ConfigString(CS_MINIMAP);
    cg.compassMapMaterial = CG_RegisterMaterial(CG_ParseToken(&text));
    float corners[4];
    for (float &corner : corners)
        corner = (float)std::atof(CG_ParseToken(&text));
    cg.compassMapUpperLeft[0] = corners[0];
    cg.compassMapUpperLeft[1] = corners[1];
    const float dx = corners[2] - corners[0];
    const float dy = corners[3] - corners[1];
    const float *const north = cg.compassNorth;
    cg.compassMapWorldSize[0] = dx * north[1] - dy * north[0];
    cg.compassMapWorldSize[1] = -dx * north[0] - dy * north[1];
    for (float &size : cg.compassMapWorldSize)
    {
        if (size == 0.0f)
            size = 1000.0f;
    }
}

// The width in the world of the line that the radar sweeps over the map
static double RadarLineWidth()
{
    return std::max((double)cgv.compassMaxRange.value * cgv.compassRadarLineThickness.value,
        (double)cgv.cg_hudMapRadarLineThickness.value * cg.compassMapWorldSize[0]);
}

static double EastOf(const float *pos)
{
    return (double)pos[0] * cg.compassNorth[1] - (double)pos[1] * cg.compassNorth[0];
}

// How far east the radar's line is
static double RadarLineEast(float progress)
{
    const double half = RadarLineWidth() * 0.5;
    return EastOf(cg.compassMapUpperLeft) + (half * 2.0 + cg.compassMapWorldSize[0]) * progress - half;
}

// Which of two places is on the other side of the line. jb_mp_s: 0x10280DF0
static bool CrossedRadarLine(const float *from, const float *to, float progress)
{
    const double line = RadarLineEast(progress);
    return (EastOf(from) - line < 0.0) != (EastOf(to) - line < 0.0);
}

// jb_mp_s: 0x10280940
static void PingByRadar(CompassPlayer &player)
{
    if (player.lastUpdate > cg.time)
        player.lastUpdate = 0;
    if (player.lastUpdate < cg.time - COMPASS_KEEP_MSEC)
        return;
    player.pingPos[0] = player.pos[0];
    player.pingPos[1] = player.pos[1];
    player.radarTime = cg.time;
}

// An enemy that walks through the line is seen, too. jb_mp_s: 0x10281010
static void SetCompassPos(CompassPlayer &player, const float *pos)
{
    if (player.isEnemy && cg.predictedPlayerState.radarEnabled && player.lastUpdate > cg.time - COMPASS_KEEP_MSEC
        && CrossedRadarLine(player.pos, pos, cg.radarProgress))
    {
        PingByRadar(player);
    }
    player.pos[0] = pos[0];
    player.pos[1] = pos[1];
}

// The enemies that the line passed in this frame. jb_mp_s: 0x10280B00
static void CG_CompassRadarPingEnemyPlayers(float oldProgress, float newProgress)
{
    if (oldProgress > newProgress)
        return;
    const double oldLine = RadarLineEast(oldProgress);
    const double newLine = RadarLineEast(newProgress);
    for (int32_t i = 0; i < com_playerSlots; ++i)
    {
        const clientInfo_t &ci = cg.bgs.clientinfo[i];
        if (!ci.infoValid)
            continue;
        CompassPlayer &player = s_compassPlayers[i];
        player.isEnemy = IsEnemyTeam(ci.team);
        const centity_t *const cent = CG_GetEntity(i);
        if (!player.isEnemy
            || (cent->nextValid && (cent->nextState.eType != ET_PLAYER || cent->nextState.lerp.eFlags & EF_DEAD)))
        {
            continue;
        }
        const double east = EastOf(player.pos);
        if ((east - oldLine < 0.0) != (east - newLine < 0.0))
            PingByRadar(player);
    }
}

// Moves the radar's line. jb_mp_s: 0x10280F60
void CG_CompassUpdateRadar()
{
    if (!cg.predictedPlayerState.radarEnabled)
    {
        cg.radarProgress = 0.0f;
        return;
    }
    const float old = cg.radarProgress;
    const float next = (float)(cg.frametime / (cgv.compassRadarUpdateTime.value * 1000.0) + old);
    cg.radarProgress = next - std::floor(next);
    CG_CompassRadarPingEnemyPlayers(old, cg.radarProgress);
}

// Players that fire show on the compass. jb_mp_s: 0x10281070
void CG_CompassAddWeaponPingInfo(const centity_t *cent, const float *origin, int32_t msec)
{
    const int32_t num = cent->nextState.number;
    if (cent->nextState.eType == ET_PLAYER_CORPSE || num == cg.nextSnap->ps.clientNum || num < 0 || num >= com_playerSlots)
        return;
    const int32_t team = cg.bgs.clientinfo[num].team;
    if (team == TEAM_SPECTATOR)
        return;
    CompassPlayer &player = s_compassPlayers[num];
    player.shotTime = msec + cg.time;
    player.isEnemy = IsEnemyTeam(team);
    if (!player.isEnemy)
        return;
    SetCompassPos(player, origin);
    player.pingPos[0] = origin[0];
    player.pingPos[1] = origin[1];
}

// The entry of the vehicle, a free one, or the one with the oldest news. jb_mp_s: 0x10280770
static CompassVehicle &GetCompassVehicle(int32_t entnum)
{
    for (CompassVehicle &vehicle : s_compassVehicles)
    {
        if (vehicle.entityNum == entnum)
            return vehicle;
    }
    CompassVehicle *found = s_compassVehicles;
    for (CompassVehicle &vehicle : s_compassVehicles)
    {
        if (vehicle.lastUpdate < found->lastUpdate)
            found = &vehicle;
        if (!found->lastUpdate)
            break;
    }
    *found = {};
    found->entityNum = entnum;
    return *found;
}

// jb_mp_s: 0x102808F0
void CG_CompassUpdateVehicleInfo(int32_t entnum)
{
    const centity_t *const cent = CG_GetEntity(entnum);
    CompassVehicle &vehicle = GetCompassVehicle(entnum);
    vehicle.lastUpdate = cg.time;
    vehicle.pos[0] = cent->pose.origin[0];
    vehicle.pos[1] = cent->pose.origin[1];
    vehicle.yaw = cent->pose.angles[1];
    vehicle.team = cent->nextState.lerp.u.vehicle.team;
}

// ---- from the world to the map ----

// jb_mp_s: 0x10290420
static CompassRect CG_CompassCalcDimensions(CompassType type, const rectDef_s &parent, const rectDef_s &rect)
{
    CompassRect out;
    if (type == COMPASS_TYPE_PARTIAL)
    {
        const float size = cgv.compassSize.value;
        out.x = (rect.x - parent.x) * size + parent.x;
        out.y = (rect.y - parent.y) * size + (float)(parent.y - (size - 1.0) * parent.h);
        out.w = rect.w * size;
        out.h = rect.h * size;
        if (out.w <= 0.0f || out.h <= 0.0f)
            cgi.error("Compass ownerdraw had width or height of 0");
        return out;
    }
    if (rect.w <= 0.0f || rect.h <= 0.0f)
        cgi.error("Compass ownerdraw had width or height of 0");
    // The map keeps its shape and is in the middle of the rectangle.
    out = { parent.x + rect.x, parent.y + rect.y, rect.w, rect.h };
    const float rectAspect = rect.w / rect.h;
    const float mapAspect = cg.compassMapWorldSize[0] / cg.compassMapWorldSize[1];
    if (mapAspect <= rectAspect)
    {
        out.w = mapAspect / rectAspect * rect.w;
        out.x = (float)(rect.w * 0.5 + out.x - out.w * 0.5);
    }
    else
    {
        out.h = rectAspect / mapAspect * rect.h;
        out.y = (float)(rect.h * 0.5 + out.y - out.h * 0.5);
    }
    const float border = std::min({ cgv.cg_hudMapBorderWidth.value, out.w * 0.25f, out.h * 0.25f });
    out.x += border;
    out.y += border;
    out.w -= border * 2.0f;
    out.h -= border * 2.0f;
    return out;
}

// Where the top of the compass points to. jb_mp_s: 0x1028FEC0
static void CG_CompassUpYawVector(float *up)
{
    if (cgv.compassRotation.enabled)
    {
        const float yaw = (float)(cg.refdefViewAngles[1] * DEG_TO_RAD);
        up[0] = std::cos(yaw);
        up[1] = std::sin(yaw);
    }
    else
    {
        up[0] = cg.compassNorth[0];
        up[1] = cg.compassNorth[1];
    }
}

struct CompassPoint
{
    float x, y;         // from the middle of the map
    float freeX, freeY; // the same, before it was held at the edge
    bool isClipped;
};

// jb_mp_s: 0x1028FF50
static CompassPoint CG_WorldPosToCompass(CompassType type, const CompassRect &rect, const float *up, const float *pos)
{
    CompassPoint out = {};
    if (type == COMPASS_TYPE_FULL)
    {
        const double dx = (double)pos[0] - cg.compassMapUpperLeft[0];
        const double dy = (double)pos[1] - cg.compassMapUpperLeft[1];
        const float *const north = cg.compassNorth;
        out.freeX = (float)(rect.w * ((north[1] * dx - north[0] * dy) / cg.compassMapWorldSize[0] - 0.5));
        out.freeY = (float)(rect.h * ((-north[1] * dy - north[0] * dx) / cg.compassMapWorldSize[1] - 0.5));
    }
    else
    {
        const double scale = rect.h / cgv.compassMaxRange.value;
        const double dx = ((double)pos[0] - cg.refdef.vieworg[0]) * scale;
        const double dy = ((double)pos[1] - cg.refdef.vieworg[1]) * scale;
        out.freeX = (float)(up[1] * dx - up[0] * dy);
        out.freeY = (float)(-up[1] * dy - up[0] * dx);
    }
    out.x = out.freeX;
    out.y = out.freeY;
    const float halfWidth = rect.w * 0.5f;
    const float halfHeight = rect.h * 0.5f;
    if (std::fabs(out.x) > halfWidth)
    {
        const float scale = halfWidth / std::fabs(out.x);
        out.x *= scale;
        out.y *= scale;
        out.isClipped = true;
    }
    if (std::fabs(out.y) > halfHeight)
    {
        const float scale = halfHeight / std::fabs(out.y);
        out.x *= scale;
        out.y *= scale;
        out.isClipped = true;
    }
    return out;
}

// The size of a player's icon. jb_mp_s: 0x10290300
static void CalcCompassFriendlySize(CompassType type, float *w, float *h)
{
    const bool full = type == COMPASS_TYPE_FULL;
    *w = full ? cgv.cg_hudMapFriendlyWidth.value : cgv.compassFriendlyWidth.value * cgv.compassSize.value;
    *h = full ? cgv.cg_hudMapFriendlyHeight.value : cgv.compassFriendlyHeight.value * cgv.compassSize.value;
}

// The size of an objective's icon. jb_mp_s: 0x10290390
static void CalcCompassPointerSize(CompassType type, float *w, float *h)
{
    const bool full = type == COMPASS_TYPE_FULL;
    *w = full ? cgv.compassObjectiveIconWidth.value : cgv.compassObjectiveWidth.value * cgv.compassSize.value;
    *h = full ? cgv.compassObjectiveIconHeight.value : cgv.compassObjectiveHeight.value * cgv.compassSize.value;
}

static float FadeCompass(CompassType type)
{
    return type == COMPASS_TYPE_FULL ? 1.0f : CG_FadeHudMenu(cgv.hud_fade_compass, cg.compassFadeTime);
}

// 1 near, compassObjectiveMinAlpha far away
static float AlphaByDistance(const float *pos)
{
    const double dx = (double)pos[0] - cg.refdef.vieworg[0];
    const double dy = (double)pos[1] - cg.refdef.vieworg[1];
    const double dist = (float)std::sqrt(dx * dx + dy * dy);
    const double nearDist = cgv.compassMaxRange.value;
    const double farDist = cgv.compassObjectiveMaxRange.value;
    const double minAlpha = cgv.compassObjectiveMinAlpha.value;
    if (dist <= nearDist)
        return 1.0f;
    if (dist >= farDist)
        return (float)minAlpha;
    return (float)(1.0 - (1.0 - minAlpha) * ((dist - nearDist) / (farDist - nearDist)));
}

// The same for a player's icon: when compassMaxRange is the larger one, compassObjectiveMaxRange comes first.
static float FriendAlphaByDistance(const float *pos)
{
    const double dx = (double)pos[0] - cg.refdef.vieworg[0];
    const double dy = (double)pos[1] - cg.refdef.vieworg[1];
    const float nearDist = cgv.compassMaxRange.value;
    const float farDist = cgv.compassObjectiveMaxRange.value;
    float dist = (float)std::sqrt(dx * dx + dy * dy);
    dist = dist > farDist ? farDist : std::max(dist, nearDist);
    const float frac = (float)(((double)dist - nearDist) / ((double)farDist - nearDist));
    return (float)(frac * (cgv.compassObjectiveMinAlpha.value - 1.0) + 1.0);
}

// ---- map ----

static void DrawPicST(const rectDef_s &rect, float x, float y, float w, float h, float s0, float t0, float s1, float t1,
    const float *color, Material *material)
{
    cgi.applyRect(&x, &y, &w, &h, rect.horzAlign, rect.vertAlign);
    cgi.drawStretchPicST(x, y, w, h, s0, t0, s1, t1, color, material);
}

// jb_mp_s: 0x10292490
void CG_CompassDrawPlayerBack(CompassType type, const rectDef_s &parent, const rectDef_s &rect, Material *material,
    float *color)
{
    const playerState_t &ps = cg.predictedPlayerState;
    if (ps.pm_flags & PMF_TRAVERSING && ps.travState.type == 3)
        return;
    color[3] *= FadeCompass(type);
    if (color[3] == 0.0f)
        return;
    const CompassRect box = CG_CompassCalcDimensions(type, parent, rect);
    DrawPicST(rect, box.x, box.y, box.w, box.h, 0.0f, 0.0f, 1.0f, 1.0f, color, material);
}

// The line of the radar. jb_mp_s: 0x102814E0
static void CG_CompassDrawRadarEffects(CompassType type, const rectDef_s &rect, const CompassRect &box, const float *color)
{
    if (!cg.predictedPlayerState.radarEnabled)
        return;
    const float mapThickness = cgv.cg_hudMapRadarLineThickness.value;
    if (type == COMPASS_TYPE_FULL)
    {
        const double half = RadarLineWidth() / cg.compassMapWorldSize[0] * 0.5;
        const double line = (half * 2.0 + 1.0) * cg.radarProgress - half;
        if (mapThickness > 0.0f)
        {
            DrawPicST(rect, box.x, box.y, box.w, box.h, (float)(0.5 - line / mapThickness), 0.0f,
                (float)((1.0 - line) / mapThickness + 0.5), (float)(1.0 / ((double)mapThickness * box.w / box.h)), color,
                cgMedia.compass_radarline);
        }
        return;
    }
    const float thickness = cgv.compassRadarLineThickness.value;
    const double fromLine = EastOf(cg.refdef.vieworg) - RadarLineEast(cg.radarProgress);
    cgi.drawPicRotateST(box.x, box.y, box.w, box.h, rect.horzAlign, rect.vertAlign,
        (float)(fromLine / cgv.compassMaxRange.value / thickness + 0.5), 0.0f, (float)(0.5 / thickness), 1.0f, 1.0f,
        cgv.compassRotation.enabled ? cg.compassNorthYaw - cg.refdefViewAngles[1] : 0.0f, color, cgMedia.compass_radarline);
}

// jb_mp_s: 0x10292090, and in CG_OwnerDraw for the minimap
void CG_CompassDrawPlayerMap(CompassType type, const rectDef_s &parent, const rectDef_s &rect, float *color)
{
    color[3] *= FadeCompass(type);
    if (color[3] == 0.0f)
        return;
    const CompassRect box = CG_CompassCalcDimensions(type, parent, rect);
    if (type == COMPASS_TYPE_FULL)
    {
        DrawPicST(rect, box.x, box.y, box.w, box.h, 0.0f, 0.0f, 1.0f, 1.0f, color, cg.compassMapMaterial);
    }
    else
    {
        const double dx = (double)cg.refdef.vieworg[0] - cg.compassMapUpperLeft[0];
        const double dy = (double)cg.refdef.vieworg[1] - cg.compassMapUpperLeft[1];
        const float *const north = cg.compassNorth;
        const float width = cg.compassMapWorldSize[0];
        const float height = cg.compassMapWorldSize[1];
        const float larger = std::max(width, height);
        cgi.drawPicRotateST(box.x, box.y, box.w, box.h, rect.horzAlign, rect.vertAlign,
            (float)((dx * north[1] - dy * north[0]) / width), (float)((-dx * north[0] - dy * north[1]) / height),
            (float)(cgv.compassMaxRange.value * 0.5 / larger), larger / width, larger / height,
            RotatesWithView(type) ? cg.compassNorthYaw - cg.refdefViewAngles[1] : 0.0f, color, cg.compassMapMaterial);
    }
    CG_CompassDrawRadarEffects(type, rect, box, color);
}

// jb_mp_s: 0x10291940
void CG_CompassDrawPlayerMapBorder(const rectDef_s &parent, const rectDef_s &rect, Material *material, float *color)
{
    float border = cgv.cg_hudMapBorderWidth.value;
    if (border <= 0.0f)
        return;
    color[3] = 1.0f;
    const CompassRect box = CG_CompassCalcDimensions(COMPASS_TYPE_FULL, parent, rect);
    border = std::min({ border, box.w * 0.5f, box.h * 0.5f });
    const float size = border * 2.0f;
    const float left = box.x - border, right = box.x + box.w - border;
    const float top = box.y - border, bottom = box.y + box.h - border;
    const auto draw = [&](float x, float y, float w, float h, float s0, float t0, float s1, float t1) {
        DrawPicST(rect, x, y, w, h, s0, t0, s1, t1, color, material);
    };
    draw(left, bottom, size, size, 0.0f, 0.5f, 0.5f, 1.0f);
    draw(left, top, size, size, 0.0f, 0.0f, 0.5f, 0.5f);
    draw(right, bottom, size, size, 0.5f, 0.5f, 1.0f, 1.0f);
    draw(right, top, size, size, 0.5f, 0.0f, 1.0f, 0.5f);
    draw(left, box.y + border, size, box.h - size, 0.0f, 0.5f, 0.5f, 0.5f);
    draw(right, box.y + border, size, box.h - size, 0.5f, 0.5f, 1.0f, 0.5f);
    draw(box.x + border, top, box.w - size, size, 0.5f, 0.0f, 0.5f, 0.5f);
    draw(box.x + border, bottom, box.w - size, size, 0.5f, 0.5f, 0.5f, 1.0f);
}

// The circle with which a place for an air strike is chosen. jb_mp_s: 0x10291CF0
void CG_CompassDrawPlayerMapLocationSelector(const rectDef_s &parent, const rectDef_s &rect, const float *color)
{
    const int32_t info = cg.predictedPlayerState.locationSelectionInfo;
    if (!info)
        return;
    const CompassRect box = CG_CompassCalcDimensions(COMPASS_TYPE_FULL, parent, rect);
    Material *const material = CG_RegisterMaterial(CG_ConfigString(CS_LOCATION_SELECTORS + (info & 2)));
    const double size = (info >> 2) / 63.0 * box.h;
    if (size <= 0.0)
        return;
    const double x = cg.selectedLocation[0] * box.w + box.x;
    const double y = cg.selectedLocation[1] * box.h + box.y;
    // The part of the circle that is on the map
    double x0 = box.x, x1 = box.x + box.w, y0 = box.y, y1 = box.y + box.h;
    double s0 = (x0 - x) / size + 0.5, s1 = (x1 - x) / size + 0.5;
    double t0 = (y0 - y) / size + 0.5, t1 = (y1 - y) / size + 0.5;
    const auto clip = [](double &a0, double &a1, double &from, double &to) {
        if (from < 0.0)
        {
            a0 = -from / (to - from) * (a1 - a0) + a0;
            from = 0.0;
        }
        if (to > 1.0)
        {
            a1 = (1.0 - from) / (to - from) * (a1 - a0) + a0;
            to = 1.0;
        }
    };
    clip(x0, x1, s0, s1);
    clip(y0, y1, t0, t1);
    DrawPicST(rect, (float)x0, (float)y0, (float)(x1 - x0), (float)(y1 - y0), (float)s0, (float)t0, (float)s1, (float)t1,
        color, material);
}

// ---- icons ----

// The followed player. jb_mp_s: 0x102915D0
void CG_CompassDrawPlayer(CompassType type, const rectDef_s &parent, const rectDef_s &rect, Material *material, float *color)
{
    color[3] = FadeCompass(type);
    if (color[3] == 0.0f)
        return;
    const CompassRect box = CG_CompassCalcDimensions(type, parent, rect);
    CompassPoint point = {};
    float w, h;
    if (type == COMPASS_TYPE_FULL)
    {
        w = cgv.cg_hudMapPlayerWidth.value;
        h = cgv.cg_hudMapPlayerHeight.value;
        point = CG_WorldPosToCompass(type, box, nullptr, cg.refdef.vieworg);
    }
    else
    {
        w = cgv.compassPlayerWidth.value * cgv.compassSize.value;
        h = cgv.compassPlayerHeight.value * cgv.compassSize.value;
    }
    const float angle = RotatesWithView(type) ? 0.0f : AngleNormalize360(cg.compassNorthYaw - cg.refdefViewAngles[1]);
    cgi.drawRotatedPic(box.CenterX() - w * 0.5f + point.x, box.CenterY() - h * 0.5f + point.y, w, h, rect.horzAlign,
        rect.vertAlign, angle, color, material);
}

// Draws one icon of the size of a player around a point.
struct CompassIcons
{
    CompassType type;
    const rectDef_s &rect;
    const CompassRect &box;
    float up[2];
    float w, h;

    CompassIcons(CompassType iconType, const rectDef_s &iconRect, const CompassRect &iconBox)
        : type(iconType), rect(iconRect), box(iconBox)
    {
        CG_CompassUpYawVector(up);
        CalcCompassFriendlySize(type, &w, &h);
    }
    // False when it is off the map and does not stay at the edge
    bool Place(const float *pos, CompassPoint *point) const
    {
        *point = CG_WorldPosToCompass(type, box, up, pos);
        return !point->isClipped || cgv.compassClampIcons.enabled;
    }
    float Left(const CompassPoint &point, float width) const { return box.CenterX() - width * 0.5f + point.x; }
    float Top(const CompassPoint &point, float height) const { return box.CenterY() - height * 0.5f + point.y; }
    void Draw(const CompassPoint &point, float angle, const float *color, Material *material) const
    {
        cgi.drawRotatedPic(Left(point, w), Top(point, h), w, h, rect.horzAlign, rect.vertAlign, angle, color, material);
    }
    float Angle(float yaw) const
    {
        return AngleNormalize360((float)((RotatesWithView(type) ? cg.refdefViewAngles[1] : cg.compassNorthYaw) - (double)yaw));
    }
};

// What the snapshot says of the entity.
static void UpdateFromEntity(const CompassIcons &icons, const centity_t *cent, uint32_t perks, const float *color)
{
    constexpr float clippedAlpha = 0.666f;
    constexpr float normalAlpha = 0.9f;
    const entityState_t &es = cent->nextState;
    CompassPoint point;
    if (es.eType == ET_SCRIPTMOVER)
    {
        // The second byte of the third word: a script made it visible on the compass.
        if ((es.un3.anonymous.data[2] >> 8 & 0xFF) && icons.Place(cent->pose.origin, &point))
            icons.Draw(point, 0.0f, color, cgMedia.compassping_awareness);
        return;
    }
    if (perks & PERK_SEE_PROXMINES && es.eType == ET_MISSILE && es.weapon
        && !std::strcmp(cgi.getWeaponDef(es.weapon)->szInternalName, "proxmine_mp"))
    {
        if (icons.Place(cent->pose.origin, &point))
        {
            const float mineColor[4] = { 1.0f, 1.0f, 1.0f, point.isClipped ? clippedAlpha : normalAlpha };
            icons.Draw(point, 0.0f, mineColor, cgMedia.compassping_awareness);
        }
        return;
    }
    if (es.number >= com_playerSlots || !cg.bgs.clientinfo[es.number].infoValid)
        return;
    CompassPlayer &player = s_compassPlayers[es.number];
    player.isEnemy = IsEnemyTeam(cg.bgs.clientinfo[es.number].team);
    if (es.eType != ET_PLAYER || es.lerp.eFlags & EF_DEAD)
        return;
    SetCompassPos(player, cent->pose.origin);
    player.yaw = cent->pose.angles[1];
    player.lastUpdate = cg.time;
    if (es.lerp.eFlags & EF_COMPASS_TALKING && player.talkEndTime <= cg.time)
        player.talkEndTime = cg.time + COMPASS_TALK_MSEC;
}

// A player that is not in the snapshot: 6 bits number, 9 and 9 bits place, 8 bits yaw.
static void UpdateFromPlayerInfo(const playerState_t &ps)
{
    const int32_t info = ps.iCompassPlayerInfo;
    if (!info || (info & 0x3F) >= com_playerSlots)
        return;
    CompassPlayer &player = s_compassPlayers[info & 0x3F];
    player.isEnemy = IsEnemyTeam(cg.bgs.clientinfo[info & 0x3F].team);
    float pos[2] = { (float)(4 * (info >> 6 & 0x1FF) - 1020), (float)(4 * (info >> 15 & 0x1FF) - 1020) };
    const auto isLimit = [](float v) { return v == 1024.0f || v == -1020.0f; };
    if (isLimit(pos[0]) || isLimit(pos[1]))
    {
        Vec2Normalize(pos); // too far away: only the direction
    }
    else
    {
        pos[0] += cg.refdef.vieworg[0];
        pos[1] += cg.refdef.vieworg[1];
    }
    SetCompassPos(player, pos);
    player.yaw = (float)((int8_t)(info >> 24) * 1.40625);
    player.lastUpdate = cg.time;
    if (ps.eFlags & PEF_COMPASS_TALKING && player.talkEndTime <= cg.time)
        player.talkEndTime = cg.time + COMPASS_TALK_MSEC;
}

static void DrawFriend(const CompassIcons &icons, int32_t num, float fade, const float *color)
{
    CompassPlayer &player = s_compassPlayers[num];
    if (player.lastUpdate > cg.time)
        player.lastUpdate = 0;
    if (player.lastUpdate < cg.time - COMPASS_KEEP_MSEC || player.isEnemy || cg.nextSnap->ps.clientNum == num)
        return;
    float alpha;
    if (std::fabs(player.pos[0]) <= 1.0f && std::fabs(player.pos[1]) <= 1.0f)
        alpha = (float)((1.0 - cgv.compassObjectiveMinAlpha.value) * 0.5 + cgv.compassObjectiveMinAlpha.value);
    else
        alpha = FriendAlphaByDistance(player.pos);
    CompassPoint point;
    if (!icons.Place(player.pos, &point))
        return;
    const float angle = icons.Angle(player.yaw);
    const int32_t talkLeft = player.talkEndTime - cg.time;
    const bool talks = talkLeft > 0 && talkLeft % 500 >= 250;

    // The icon of one who fires fades over the normal one.
    const double shotFade = cgv.compassSoundPingFadeTime.value * 1000.0;
    Material *special = nullptr;
    if (player.shotTime + shotFade >= cg.time)
    {
        special = cgMedia.compassping_enemy_y;
        alpha = player.shotTime < cg.time ? (float)(1.0 - (cg.time - player.shotTime) / shotFade) : 1.0f;
    }
    if (!std::strcmp(cgs.gametype, "be")
        && !std::strcmp(CG_ConfigString(CS_HEAD_ICONS - 1 + CG_GetEntity(num)->nextState.iHeadIcon), "mp_bond_hud"))
    {
        special = cgMedia.mp_bond_map;
    }
    const float normalColor[4] = { color[0], color[1], color[2], std::min(fade, 0.75f) };
    alpha = std::min(alpha, fade);
    const float specialColor[4] = { color[0], color[1], color[2], alpha };
    if (talks)
    {
        cgi.drawPic(icons.Left(point, icons.w), icons.Top(point, icons.h), icons.w, icons.h, icons.rect.horzAlign,
            icons.rect.vertAlign, specialColor, cgMedia.friendMaterials[1]);
        return;
    }
    if (!special || alpha != 1.0f)
        icons.Draw(point, angle, normalColor, cgMedia.friendMaterials[0]);
    if (special)
        icons.Draw(point, angle, specialColor, special);
}

static void DrawEnemy(const CompassIcons &icons, CompassPlayer &player, bool showAll, const float *color)
{
    constexpr float clippedAlpha = 0.333f;
    constexpr float normalAlpha = 0.9f;
    if (!player.isEnemy)
        return;
    if (showAll)
    {
        if (player.lastUpdate > cg.time)
            player.lastUpdate = 0;
        if (player.lastUpdate < cg.time - COMPASS_KEEP_MSEC)
            return;
    }
    const double shotFade = cgv.compassSoundPingFadeTime.value * 1000.0;
    const double radarFade = cgv.compassRadarPingFadeTime.value * 1000.0;
    const bool shotSeen = player.shotTime && shotFade + player.shotTime > cg.time;
    const bool radarSeen = showAll || (player.radarTime && radarFade + player.radarTime > cg.time);
    if (!shotSeen && !radarSeen)
        return;
    CompassPoint point;
    if (!icons.Place(showAll ? player.pos : player.pingPos, &point))
        return;
    const float angle = icons.Angle(player.yaw);
    const double radarLeft = showAll || player.radarTime >= cg.time ? 1.0 : 1.0 - (cg.time - player.radarTime) / radarFade;
    const double shotLeft = player.shotTime >= cg.time ? 1.0 : 1.0 - (cg.time - player.shotTime) / shotFade;
    // The time that is left decides only whether the icon is seen; it does not fade.
    const float iconColor[4] = { color[0], color[1], color[2], point.isClipped ? clippedAlpha : normalAlpha };
    if (radarLeft >= 0.0)
        icons.Draw(point, angle, iconColor, cgMedia.compassping_enemy);
    if (shotLeft >= 0.0)
        icons.Draw(point, angle, iconColor, cgMedia.compassping_enemyfiring);
}

// jb_mp_s: 0x10281860
void CG_CompassDrawFriendlies(CompassType type, const rectDef_s &parent, const rectDef_s &rect, float *color)
{
    const float fade = FadeCompass(type);
    if (fade == 0.0f)
        return;
    const snapshot_t &snap = *cg.nextSnap;
    const clientInfo_t &own = cg.bgs.clientinfo[snap.ps.clientNum];
    if (!own.infoValid || own.team == TEAM_SPECTATOR)
        return;
    const uint32_t perks = snap.clients[snap.ps.clientNum].perks;
    const CompassRect box = CG_CompassCalcDimensions(type, parent, rect);
    const CompassIcons icons(type, rect, box);

    for (int32_t i = 0; i < snap.numEntities; ++i)
        UpdateFromEntity(icons, CG_GetEntity(snap.entities[i].number), perks, color);
    UpdateFromPlayerInfo(snap.ps);

    if (own.team != TEAM_FREE)
    {
        color[3] = std::min(color[3], fade);
        for (int32_t i = 0; i < com_playerSlots; ++i)
            DrawFriend(icons, i, fade, color);
    }
    const bool showAll = cgi.isDvarSet("g_compassShowEnemies") || perks & PERK_SEE_ENEMIES;
    for (CompassPlayer &player : s_compassPlayers)
        DrawEnemy(icons, player, showAll, color);
}

// jb_mp_s: 0x10281110
void CG_CompassDrawVehicles(int32_t eType, const rectDef_s &parent, const rectDef_s &rect, const float *color)
{
    const float fade = FadeCompass(COMPASS_TYPE_PARTIAL);
    if (fade == 0.0f)
        return;
    const bool plane = eType == ET_PLANE;
    Material *const enemy = plane ? cgMedia.compass_plane_enemy : cgMedia.compass_helicopter_enemy;
    Material *const ally = plane ? cgMedia.compass_plane_friendly : cgMedia.compass_helicopter_friendly;
    const CompassRect box = CG_CompassCalcDimensions(COMPASS_TYPE_PARTIAL, parent, rect);
    CompassIcons icons(COMPASS_TYPE_PARTIAL, rect, box);
    icons.w = icons.h = cgv.compassSize.value * (plane ? 16.0f : 32.0f);
    const float iconColor[4] = { color[0], color[1], color[2], std::min(color[3], fade) };
    const int32_t team = cg.nextSnap->clients[cg.clientNum].team;
    for (CompassVehicle &vehicle : s_compassVehicles)
    {
        if (CG_GetEntity(vehicle.entityNum)->nextState.eType != eType)
            continue;
        if (vehicle.lastUpdate > cg.time)
            vehicle.lastUpdate = 0;
        CompassPoint point;
        if (vehicle.lastUpdate < cg.time - COMPASS_KEEP_MSEC || !icons.Place(vehicle.pos, &point))
            continue;
        icons.Draw(point, icons.Angle(vehicle.yaw), iconColor, team && team == vehicle.team ? ally : enemy);
    }
}

// ---- objectives ----

// The icon of the script, or the normal one; with "_up" or "_down" for one on another floor. jb_mp_s: 0x102A8F00
static Material *CG_ObjectiveIcon(int32_t icon, int32_t floor)
{
    static const char *const suffixes[] = { "", "_up", "_down" };
    const char *const name = icon >= 1 && icon < CS_SERVER_MATERIALS_COUNT ? CG_ConfigString(CS_SERVER_MATERIALS + icon) : "";
    const size_t length = std::strlen(name);
    if (!length || length >= 64)
        return cgMedia.objectiveMaterials[floor];
    const char *const dot = std::strrchr(name, '.');
    const bool hasExtension = dot && !std::strpbrk(dot, "/\\");
    return CG_RegisterMaterial(
        CG_va("%.*s%s", (int)(hasExtension ? (size_t)(dot - name) : length), name, suffixes[floor]));
}

// jb_mp_s: 0x10292630
static void DrawRival(CompassType type, const rectDef_s &rect, const CompassRect &box, const float *up)
{
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    const CompassPoint point = CG_WorldPosToCompass(type, box, up, CG_GetEntity(cgv.cg_rival.integer)->pose.origin);
    float w, h;
    CalcCompassPointerSize(type, &w, &h);
    cgi.drawPic(point.x + box.CenterX() - w * 0.5f, point.y + box.CenterY() - h * 0.5f, w, h, rect.horzAlign, rect.vertAlign,
        white, cgMedia.compassping_rival);
}

// The material is that of the two lines that cross at the current objective. jb_mp_s: 0x10292770
void CG_CompassDrawPlayerPointers(CompassType type, const rectDef_s &parent, const rectDef_s &rect, Material *material,
    const float *color)
{
    const float fade = FadeCompass(type);
    if (fade == 0.0f)
        return;
    const CompassRect box = CG_CompassCalcDimensions(type, parent, rect);
    const playerState_t &ps = cg.nextSnap->ps;
    if (!cg.bgs.clientinfo[ps.clientNum].infoValid)
        return;
    float up[2];
    CG_CompassUpYawVector(up);
    if (cgv.cg_rival.integer >= 0)
        DrawRival(type, rect, box, up);
    float w, h;
    CalcCompassPointerSize(type, &w, &h);
    for (const objective_t &objective : ps.objective)
    {
        if (objective.state != OBJST_CURRENT && objective.state != OBJST_ACTIVE)
            continue;
        const float *const pos
            = objective.entNum == ENTITYNUM_NONE ? objective.origin : CG_GetEntity(objective.entNum)->pose.origin;
        const float above = pos[2] - cg.refdef.vieworg[2];
        const float alpha = std::min(AlphaByDistance(pos), fade);
        const CompassPoint point = CG_WorldPosToCompass(type, box, up, pos);
        const float freeX = point.freeX + box.CenterX(), freeY = point.freeY + box.CenterY();
        const int32_t floor = above > cgv.compassObjectiveMaxHeight.value ? 1
            : above < cgv.compassObjectiveMinHeight.value                 ? 2
                                                                          : 0;
        Material *const icon = CG_ObjectiveIcon(objective.icon, floor);

        const float right = box.x + box.w, bottom = box.y + box.h;
        const float iconX = freeX - w * 0.5f, iconY = freeY - h * 0.5f;
        // How much of the icon would be outside of the map
        const float outside = std::clamp(std::max({ (box.x - iconX) / w, (box.y - iconY) / h, (iconX + w - right) / w,
                                             (iconY + h - bottom) / h }), 0.0f, 1.0f);
        if (outside < 1.0f && objective.state == OBJST_CURRENT)
        {
            constexpr float thickness = 2.0f;
            const float lineColor[4] = { color[0], color[1], color[2], (1.0f - outside) * alpha };
            if (freeY >= box.y && freeY <= bottom)
                cgi.drawPic(box.x, freeY - 1.0f, box.w, thickness, rect.horzAlign, rect.vertAlign, lineColor, material);
            if (freeX >= box.x && freeX <= right)
            {
                // The same picture, turned: jb_mp_s: 0x102B3750
                float x = freeX, y = box.y, lineW = thickness, lineH = box.h;
                cgi.applyRect(&x, &y, &lineW, &lineH, rect.horzAlign, rect.vertAlign);
                const float x0 = x - lineW * 0.5f, x1 = x + lineW * 0.5f;
                const float verts[4][2] = { { x1, y }, { x1, y + lineH }, { x0, y + lineH }, { x0, y } };
                cgi.drawQuadPic(verts, lineColor, material);
            }
        }
        const float iconColor[4] = { color[0], color[1], color[2], alpha };
        cgi.drawPic(point.x + box.CenterX() - w * 0.5f, point.y + box.CenterY() - h * 0.5f, w, h, rect.horzAlign,
            rect.vertAlign, iconColor, icon);
    }
}

} // namespace qos
