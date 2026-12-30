// The names over the heads of other players, and what the screen shows of damage and votes.

#include "cg_dvars.h"
#include "cg_import.h"
#include "cg_local.h"
#include "cg_math.h"
#include "cg_text.h"
#include "qcommon/cm_public.h"

#include <database/zone/zone_registry.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace qos
{

// SUQOS: DEVIATION - cg_overheadNamesFont of the Client mod
static Font_s *GetNameFont()
{
    static const char *const names[] = { nullptr, "fonts/normalFont", "fonts/bigfont", "fonts/smallfont", "fonts/boldfont" };
    const char *const name = names[cgv.cg_overheadNamesFont.integer];
    if (!name || DB_IsXAssetDefault(ASSET_TYPE_FONT, name))
        return cgMedia.smallDevFont;
    return (Font_s *)DB_FindXAssetHeader(ASSET_TYPE_FONT, name);
}

using namespace bg_math;

constexpr int32_t NAME_TRACE_MASK = 0x2810011;
constexpr int32_t MAX_NAME_LETTERS = 32;

// Whether the names over the heads were seen in the last frames. 0x11493238
struct OverheadName
{
    int32_t lastSeen;
    int32_t firstSeen;
    bool isSeen;
};
static OverheadName s_overheadNames[MAX_CLIENTS];

// ---- names ----

// 1, then down to 0. A name that was seen for less than minTime is gone after fadeTime, too. jb_mp_s: 0x10282A90
static float FadeName(int32_t lastSeen, int32_t firstSeen, int32_t minTime, int32_t fadeTime)
{
    const int32_t since = cg.time - lastSeen;
    if (since >= fadeTime)
        return 0.0f;
    if (lastSeen - firstSeen >= minTime)
        return (float)(fadeTime - since) / (float)fadeTime;
    return 1.0f;
}

// In real pixels, of the whole screen. False behind the view. jb_mp_s: 0x10282CF0
static bool WorldPosToScreenPos(const float *pos, float *x, float *y)
{
    const refdef_t &refdef = cg.refdef;
    float dir[3];
    Vec3Sub(pos, refdef.vieworg, dir);
    const double depth = Vec3Dot(refdef.viewaxis[0], dir);
    if (depth < 0.0)
        return false;
    int32_t width, height;
    float aspect;
    cgi.getDisplay(&width, &height, &aspect);
    *x = (float)((1.0 - Vec3Dot(refdef.viewaxis[1], dir) / refdef.tanHalfFovX / depth) * (width * 0.5));
    *y = (float)((1.0 - Vec3Dot(refdef.viewaxis[2], dir) / refdef.tanHalfFovY / depth) * (height * 0.5));
    return true;
}

// The dvars g_TeamColor_*, which the server sends. The alpha stays. jb_mp_s: 0x102B35D0
static void CG_RelativeTeamColor(int32_t team, float *color)
{
    const char *const name = team == TEAM_FREE ? "g_TeamColor_Free"
        : team == TEAM_SPECTATOR              ? "g_TeamColor_Spectator"
        : cg.bgs.clientinfo[cg.clientNum].team == team ? "g_TeamColor_MyTeam"
                                                       : "g_TeamColor_EnemyTeam";
    float read[4];
    const bool found = cgi.getDvarColor(name, read);
    for (int32_t i = 0; i < 3; ++i)
        color[i] = found ? read[i] : 1.0f;
}

static bool GetHeadPos(const centity_t *cent, float *pos)
{
    DObj_s *const obj = CG_GetClientDObj(cent->nextState.number);
    return obj && CG_DObjGetWorldTagPos(&cent->pose, obj, cgi.internString("head"), pos);
}

// jb_mp_s: 0x10284FD0
static void DrawOverheadName(const centity_t *cent, float alpha)
{
    if (alpha <= 0.005f)
        return;
    float pos[3];
    if (GetHeadPos(cent, pos))
    {
        pos[2] += 10.0f;
    }
    else
    {
        Vec3Copy(cent->pose.origin, pos);
        pos[2] += 82.0f;
    }
    const clientInfo_t &ci = cg.bgs.clientinfo[cent->nextState.clientNum];
    char name[37];
    if (ci.clanAbbrev[0])
        std::snprintf(name, sizeof(name), "[%s]%s", ci.clanAbbrev, ci.name);
    else
        std::snprintf(name, sizeof(name), "%s", ci.name);
    float color[4];
    CG_RelativeTeamColor(ci.team, color);
    color[3] = alpha;
    float x, y;
    if (!WorldPosToScreenPos(pos, &x, &y))
        return;
    Font_s *const font = GetNameFont();
    const float scale = (float)(cgv.cg_overheadNamesSize.value * 48.0 / font->pixelHeight);
    x = std::floor((float)(x - cgi.textWidth(name, MAX_NAME_LETTERS, font) * (scale * 0.5) + 0.5));
    y = std::floor((float)(y + 0.5));
    cgi.drawScreenText(name, MAX_NAME_LETTERS, font, x, y, scale, scale, color, 3);
}

// jb_mp_s: 0x10284D80
static bool CanSeeFriendlyHead(const centity_t *cent)
{
    if (cgv.cg_drawThroughWalls.enabled)
        return true;
    float head[3];
    if (!GetHeadPos(cent, head))
        Vec3Copy(cent->pose.origin, head);
    float dir[3];
    Vec3Sub(head, cg.refdef.vieworg, dir);
    const float maxDist = cgv.cg_overheadNamesMaxDist.value;
    if (Vec3Dot(cg.refdef.viewaxis[0], dir) < 0.0f || Vec3Dot(dir, dir) > maxDist * maxDist)
        return false;
    static const float zero[3] = {};
    trace_t trace;
    cgi.trace(&trace, cg.refdef.vieworg, zero, zero, head, cg.nextSnap->ps.clientNum, NAME_TRACE_MASK);
    if (trace.hitType == TRACE_HITTYPE_NONE || (trace.hitType == TRACE_HITTYPE_ENTITY && trace.hitId == ENTITYNUM_NONE))
        return true;
    return trace.hitType == TRACE_HITTYPE_ENTITY && trace.hitId == cent->nextState.clientNum;
}

// Who is under the crosshair. jb_mp_s: 0x10284580
static void CG_ScanForCrosshairEntity()
{
    const float *const start = cg.refdef.vieworg;
    float end[3];
    for (int32_t i = 0; i < 3; ++i)
        end[i] = (float)(cg.refdef.viewaxis[0][i] * 8192.0 + start[i]);
    static const float zero[3] = {};
    const playerState_t &ps = cg.nextSnap->ps;
    trace_t trace;
    cgi.trace(&trace, start, zero, zero, end, ps.clientNum, NAME_TRACE_MASK);
    if (trace.hitType != TRACE_HITTYPE_ENTITY || trace.hitId >= com_playerSlots)
        return;
    int32_t keepTime = cgv.cg_enemyNameFadeTime.integer;
    const int32_t team = cg.bgs.clientinfo[ps.clientNum].team;
    const int32_t last = cg.crosshairClientNum;
    // As in the DLL: the team is that of the player who was found before this one.
    const bool isFriend = team == TEAM_SPECTATOR
        || (team && last >= 0 && last < com_playerSlots && cg.bgs.clientinfo[last].team == team);
    if (!isFriend)
    {
        const float range = cgi.getWeaponDef(ps.weapon)->enemyCrosshairRange;
        if (Vec3DistanceSq(CG_GetEntity(trace.hitId)->pose.origin, start) > range * range)
            return;
        keepTime = cgv.cg_friendlyNameFadeTime.integer;
    }
    float hit[3];
    for (int32_t i = 0; i < 3; ++i)
        hit[i] = (end[i] - start[i]) * trace.fraction + start[i];
    if (cgi.getVisibility(start, hit) < 0.2f) // smoke
        return;
    if (last != trace.hitId || cg.time - cg.crosshairClientLastTime > keepTime)
    {
        cg.crosshairClientNum = trace.hitId;
        cg.crosshairClientStartTime = cg.time;
    }
    cg.crosshairClientLastTime = cg.time;
}

static bool SeesOwnPlayer()
{
    return cg.renderingThirdPerson && !cgv.cg_viewPersBond.enabled;
}

// jb_mp_s: 0x10285210
static void CG_DrawCrosshairNames()
{
    if (!cgv.cg_drawCrosshairNames.enabled || SeesOwnPlayer())
        return;
    CG_ScanForCrosshairEntity();
    const int32_t num = cg.crosshairClientNum;
    const snapshot_t &snap = *cg.nextSnap;
    const clientInfo_t &own = cg.bgs.clientinfo[snap.ps.clientNum];
    if (num < 0 || num >= com_playerSlots || !own.infoValid || !cg.bgs.clientinfo[num].infoValid)
        return;
    for (int32_t i = 0; i < snap.numEntities; ++i)
    {
        const centity_t *const cent = CG_GetEntity(snap.entities[i].number);
        if (cent->nextState.eType != ET_PLAYER || cent->nextState.clientNum != num)
            continue;
        const bool isFriend
            = own.team == TEAM_SPECTATOR || (own.team && own.team == cg.bgs.clientinfo[num].team);
        const int32_t friendTime = cgv.cg_friendlyNameFadeTime.integer;
        const int32_t enemyTime = cgv.cg_enemyNameFadeTime.integer;
        DrawOverheadName(cent, FadeName(cg.crosshairClientLastTime, cg.crosshairClientStartTime,
                                   isFriend ? friendTime : enemyTime, isFriend ? enemyTime : friendTime));
        return;
    }
}

// jb_mp_s: 0x10285370
static void CG_DrawFriendlyNames()
{
    if (!cgv.cg_drawFriendlyNames.enabled)
        return;
    const snapshot_t &snap = *cg.nextSnap;
    const int32_t team = cg.bgs.clientinfo[snap.ps.clientNum].team;
    if (!team)
        return;
    for (int32_t i = 0; i < snap.numEntities; ++i)
    {
        const centity_t *const cent = CG_GetEntity(snap.entities[i].number);
        const entityState_t &es = cent->nextState;
        const bool isOwn = snap.ps.otherFlags & 6 && es.number == snap.ps.clientNum && !SeesOwnPlayer();
        if (es.eType != ET_PLAYER || isOwn || es.clientNum < 0 || es.clientNum >= com_playerSlots
            || (team != TEAM_SPECTATOR && team != cg.bgs.clientinfo[es.clientNum].team))
        {
            continue;
        }
        OverheadName &name = s_overheadNames[es.clientNum];
        const bool isSeen = CanSeeFriendlyHead(cent);
        if (isSeen && !name.isSeen)
            name.firstSeen = cg.time;
        name.isSeen = isSeen;
        if (isSeen)
            name.lastSeen = cg.time;
        DrawOverheadName(cent,
            FadeName(name.lastSeen, name.firstSeen, cgv.cg_friendlyNameFadeTime.integer, cgv.cg_enemyNameFadeTime.integer));
    }
}

// jb_mp_s: 0x10285530
void CG_DrawPlayerNames()
{
    CG_DrawCrosshairNames();
    CG_DrawFriendlyNames();
}

// ---- damage ----

// jb_mp_s: 0x10280230
void CG_DrawFlashDamage()
{
    if (cg.v_dmg_time <= cg.time)
        return;
    const double strength = std::min(std::fabs((cg.v_dmg_time - cg.time) * (double)cg.v_dmg_pitch / 500.0), 5.0);
    const float color[4] = { 0.2f, 0.0f, 0.0f, (float)(strength / 5.0 * 0.699999988079071) };
    int32_t width, height;
    float aspect;
    cgi.getDisplay(&width, &height, &aspect);
    cgi.drawStretchPicST(-10.0f, -10.0f, (float)width + 10.0f, (float)height + 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, color,
        cgMedia.whiteMaterial);
}

// The marks around the crosshair that show where a hit came from. jb_mp_s: 0x1027FC90
void CG_DrawDamageDirectionIndicators()
{
    float centerX = 0.0f, centerY = 0.0f, scopeFrac;
    if (CG_GetWeaponZoomFrac(&scopeFrac))
    {
        if (!cgv.cg_hudDamageIconInScope.enabled)
            return;
        CG_CalcCrosshairPosition(&centerX, &centerY);
    }
    constexpr int32_t alignCenter = 2;
    cgi.applyAlign(&centerX, &centerY, alignCenter, alignCenter);
    float scaleX, scaleY;
    cgi.getVirtualScale(&scaleX, &scaleY);
    const float halfWidth = cgv.cg_hudDamageIconWidth.value * scaleX * 0.5f;
    const float inner = cgv.cg_hudDamageIconOffset.value * scaleY;
    const float outer = cgv.cg_hudDamageIconHeight.value * scaleY + inner;
    const float *const forward = cg.refdef.viewaxis[0];
    for (int32_t i = 0; i < (int32_t)std::size(cg.viewDamage); ++i)
    {
        const viewDamage_t &damage = cg.viewDamage[i];
        const int32_t elapsed = cg.time - damage.time;
        if (elapsed <= 0 || elapsed >= damage.duration)
            continue;
        // Marks that lie on each other have different pictures.
        int32_t picture = 0;
        for (int32_t k = 0; k < i; ++k)
            picture += std::fabs((double)damage.yaw - cg.viewDamage[k].yaw) < 25.0;
        picture = std::min(picture, 4);
        const float alpha = std::min(2.0f - (float)elapsed * 2.0f / (float)damage.duration, 1.0f);
        const float color[4] = { 1.0f, 1.0f, 1.0f, alpha };
        const float angle = (float)((vectoyaw(forward) - (double)damage.yaw) * DEG_TO_RAD);
        const float c = std::cos(angle), s = std::sin(angle);
        const auto corner = [&](float side, float distance, float *vert) {
            vert[0] = centerX + side * c - distance * s;
            vert[1] = centerY + side * s + distance * c;
        };
        float verts[4][2];
        corner(halfWidth, outer, verts[0]);
        corner(-halfWidth, outer, verts[1]);
        corner(-halfWidth, inner, verts[2]);
        corner(halfWidth, inner, verts[3]);
        cgi.drawQuadPic(verts, color, cgMedia.damageMaterial[picture]);
    }
}

// ---- spectators ----

// jb_mp_s: 0x10283830. False: the player plays for himself.
bool CG_DrawFollow()
{
    const playerState_t &ps = cg.nextSnap->ps;
    if (!(ps.otherFlags & 2) || cg.inKillCam)
        return false;
    constexpr float scale = 0.33333334f;
    constexpr int32_t alignTop = 1, alignCenterSafe = 7;
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    const clientInfo_t &ci = cg.bgs.clientinfo[ps.clientNum];
    Font_s *const font = cgi.getHudFont(0, scale);
    const auto draw = [&](const char *text, float y) {
        const int32_t width = (int32_t)((double)cgi.textWidth(text, 0, font) * (float)(16.00000047683716 / font->pixelHeight));
        cgi.drawText(text, 0x7FFFFFFF, font, -width * 0.5f, y, alignCenterSafe, alignTop, scale, white, 3);
    };
    draw(cgi.localize("CGAME_FOLLOWING"), 40.0f);
    draw(ci.infoValid ? ci.name : "?", 65.0f);
    return true;
}

// The keys of a spectator. jb_mp_s: 0x102842F0
void CG_DrawSpectatorControls()
{
    const uint32_t flags = cg.nextSnap->ps.otherFlags;
    if (!cgv.cg_descriptiveText.enabled || cgi.keyCatchers() & 0x10 || cgi.isScoreboardMenuOpen() || !(flags & 0x18))
        return;
    constexpr float scale = 0.20833333f;
    constexpr float lineHeight = 10.0f;
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    Font_s *const font = cgi.getHudFont(0, scale);
    float y = 436.0f - lineHeight * 2.0f;
    // The second command counts when the first has no key.
    const auto draw = [&](const char *command, const char *other, const char *reference) {
        char key[256] = "";
        if (!cgi.getKeyBindingText(0, command, key, true) && other)
            cgi.getKeyBindingText(0, other, key, true);
        cgi.drawText(cgi.replaceConversion(cgi.localize(reference), key), 0x7FFFFFFF, font, 240.0f, y, 0, 0, scale, white, 3);
        y += lineHeight;
    };
    draw("pause", nullptr, "PLATFORM_MP_OPEN_MENU");
    draw("+scores", nullptr, "PLATFORM_SCOREBOARD");
    if (flags & 8)
    {
        draw("+attack", nullptr, "PLATFORM_FOLLOWNEXTPLAYER");
        draw("toggleads", "+speed", "PLATFORM_FOLLOWPREVIOUSPLAYER");
    }
    if (flags & 0x10)
        draw("+melee", "+melee_breath", "PLATFORM_FOLLOWSTOP");
}

// ---- votes ----

// jb_mp_s: 0x10283FD0
void CG_DrawVote()
{
    if (!cgs.voteTime)
        return;
    constexpr float scale = 0.20833333f;
    static const float yellow[4] = { 1.0f, 1.0f, 0.0f, 1.0f };
    Font_s *const font = cgi.getHudFont(0, scale);
    const auto draw = [&](const char *text, float y) { cgi.drawText(text, 0x7FFFFFFF, font, 8.0f, y, 0, 0, scale, yellow, 3); };
    const int32_t seconds = std::max((cgs.voteTime - cg.time) / 1000, 0);
    char text[1024];
    std::snprintf(text, sizeof(text), "%s(%i):%s", cgi.localize("CGAME_VOTE"), seconds, cgs.voteString);
    draw(text, 200.0f);
    const char *const yes = cgi.localize("CGAME_YES");
    const char *const no = cgi.localize("CGAME_NO");
    if (cg.nextSnap->ps.eFlags & EF_VOTED)
    {
        std::snprintf(text, sizeof(text), "%s:%i, %s:%i", yes, cgs.voteYes, no, cgs.voteNo);
    }
    else
    {
        char yesKey[256], noKey[256];
        if (!cgi.getKeyBindingText(0, "vote yes", yesKey, false))
            CG_CopyString(yesKey, "vote yes");
        if (!cgi.getKeyBindingText(0, "vote no", noKey, false))
            CG_CopyString(noKey, "vote no");
        std::snprintf(text, sizeof(text), "%s(%s):%i, %s(%s):%i", yes, yesKey, cgs.voteYes, no, noKey, cgs.voteNo);
    }
    draw(text, 210.0f);
}

} // namespace qos
