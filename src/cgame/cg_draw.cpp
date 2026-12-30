// The order of the 2D parts of the screen, and the simple ones among them. cgame_mp/cg_draw_mp.cpp of the original.

#include "cg_local.h"
#include "cg_math.h"
#include "cg_text.h"

#include <cstring>

#include <database/db_consolation.h>

namespace qos
{

using namespace bg_math;

// ---- messages ----

void CG_GameMessage(int32_t localClientNum, const char *text, int32_t lifetime)
{
    cgi.gameMessage(localClientNum, text, 0);
}

void CG_BoldGameMessage(int32_t localClientNum, const char *text, int32_t lifetime)
{
    cgi.boldGameMessage(localClientNum, text);
}

static struct
{
    int32_t time; // 0: nothing to show
    int32_t y;
    char text[256];
    int32_t lines;
    int32_t priority;
} centerPrint; // 0x114932C8

void CG_ClearCenterPrint()
{
    centerPrint.time = 0;
}

// Lines are broken at the first space after 75 characters. jb_mp_s: 0x10284BE0
void CG_PriorityCenterPrint(int32_t localClientNum, const char *text, int32_t priority)
{
    if (centerPrint.time && centerPrint.priority > 1)
        return;
    CG_TranslateHudElemMessage(localClientNum, text, "Center Print", centerPrint.text, sizeof(centerPrint.text));
    centerPrint.priority = 1;
    centerPrint.time = cg.time;
    centerPrint.y = 16;
    centerPrint.lines = 1;
    int32_t length = 0;
    for (char *c = centerPrint.text; *c; ++c)
    {
        if (++length >= 75 && *c == ' ')
            *c = '\n';
        if (*c == '\n')
        {
            ++centerPrint.lines;
            length = 0;
        }
        else if (c[0] == '\\' && c[1] == 'n')
        {
            ++centerPrint.lines; // counts as a line, but is drawn as it is
        }
    }
}

// jb_mp_s: 0x10283BA0
void CG_DrawCenterPrint()
{
    if (!centerPrint.time)
        return;
    const int32_t left = (int32_t)(cgv.cg_centertime.value * 1000.0) - (cg.time - centerPrint.time);
    if (centerPrint.time > cg.time)
    {
        centerPrint.time = 0; // Time went back. The priority stays, as in the DLL.
        return;
    }
    if (left <= 0)
    {
        centerPrint.time = 0;
        centerPrint.priority = 0;
        return;
    }
    const float color[4] = { 1.0f, 1.0f, 1.0f, left < 100 ? (float)left / 100.0f : 1.0f };
    const float scale = (float)centerPrint.y * 0.03125f;
    Font_s *const font = cgi.getHudFont(0, scale);
    const float realScale = (float)(scale * 48.0 / font->pixelHeight);
    const float lineHeight = (float)(int32_t)((double)realScale * font->pixelHeight) * 1.2f;
    float y = cgv.cg_centerPrintY.value - (float)centerPrint.lines * lineHeight;
    constexpr int32_t alignBottom = 3, alignCenterSafe = 7;
    char text[256];
    CG_CopyString(text, centerPrint.text);
    for (char *line = text; line && *line; y += lineHeight)
    {
        char *end = std::strchr(line, '\n');
        if (end)
            *end++ = 0;
        constexpr size_t maxLineLength = 75; // what a word longer than that has more is not drawn
        if (std::strlen(line) > maxLineLength)
            line[maxLineLength] = 0;
        const int32_t width = (int32_t)((double)cgi.textWidth(line, 0, font) * realScale);
        cgi.drawText(line, 0x7FFFFFFF, font, (float)width * -0.5f, y, alignCenterSafe, alignBottom, scale, color, 3);
        line = end;
    }
}

// jb_mp_s: 0x10284870
void CG_DrawTeamChat()
{
    const int32_t chatHeight = cgv.cg_chatHeight.integer < TEAM_CHAT_LINES ? cgv.cg_chatHeight.integer : TEAM_CHAT_LINES;
    if (!chatHeight || cgs.teamLastChatPos == cgs.teamChatPos)
        return;
    if (cg.time - cgs.teamChatMsgTimes[cgs.teamLastChatPos % chatHeight] > cgv.cg_chatTime.integer)
        ++cgs.teamLastChatPos;
    const float x = (float)(int32_t)cgv.cg_hudChatPosition.vector[0];
    const int32_t y = (int32_t)cgv.cg_hudChatPosition.vector[1];
    const float scale = 0.20833333f;
    Font_s *font = cgi.getHudFont(0, scale);
    for (int32_t i = cgs.teamChatPos - 1; i >= cgs.teamLastChatPos; --i)
    {
        const char *text = cgs.teamChatMsgs[i % chatHeight];
        const float left = (float)(cgv.cg_chatTime.integer - (cg.time - cgs.teamChatMsgTimes[i % chatHeight]));
        const float alpha = left > 200.0f ? 1.0f : left / 200.0f;
        if (alpha <= 0.0f)
            continue;
        // The bar behind the line has the colour that the line begins with.
        float color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        if (text[0] == '^' && text[1] >= '0' && text[1] <= '9')
            cgi.getTextColor(text[1], color);
        const float bar[4] = { color[0] * 0.25f, color[1] * 0.25f, color[2] * 0.25f, (float)(alpha * 0.6000000238418579) };
        const float lineY = (float)(y + 10 * (i - cgs.teamChatPos));
        const float width = (float)((int32_t)((double)cgi.textWidth(text, 0x7FFFFFFF, font)
            * (float)(9.999999761581421 / font->pixelHeight)) + 24);
        cgi.drawPic(0.0f, lineY, width, 10.0f, 1, 1, bar, cgMedia.teamStatusBar);
        const float white[4] = { 1.0f, 1.0f, 1.0f, alpha };
        cgi.drawText(text, 0x7FFFFFFF, font, x, lineY + 9.0f, 1, 1, scale, white, 3);
    }
}

// ---- menus that fade ----

// Hides a menu of the hud when it was shown long enough. fadeDvar: seconds, 0 for always.
static void CG_HideTimedMenu(const char *menu, const CgDvar &fadeDvar, int32_t *showTime)
{
    if (fadeDvar.value == 0.0f || !*showTime || (float)(cg.time - *showTime) <= fadeDvar.value * 1000.0)
        return;
    cgi.hideHudMenu(menu);
    *showTime = 0;
}

// What the player does with his keys shows parts of the hud again. jb_mp_s: 0x10283A40, 0x10283730, 0x10283680, 0x10283780
static void CG_CheckForPlayerInput(int32_t localClientNum)
{
    const int32_t current = cgi.getCurrentCmdNumber(localClientNum);
    usercmd_t cmd, old;
    if (current <= 1 || !cgi.getUserCmd(localClientNum, current - 1, &old) || !cgi.getUserCmd(localClientNum, current, &cmd))
        return;
    const playerState_t *ps = &cg.predictedPlayerState;
    const uint32_t changed = cmd.buttons ^ old.buttons;
    bool isActive = std::memcmp(old.angles, cmd.angles, sizeof(cmd.angles)) || cmd.forwardmove || cmd.rightmove;
    const bool onTurret = ps->eFlags & EF_TURRET_ACTIVE;
    if ((cmd.buttons & 0x1 && !onTurret) || (cmd.buttons & 0x30 && !(ps->pm_flags & PMF_TRAVERSING) && !onTurret))
    {
        CG_MenuShowNotify(localClientNum, MENU_SHOW_AMMO);
        isActive = true;
    }
    if (cmd.buttons & 0xC000)
    {
        CG_MenuShowNotify(localClientNum, MENU_SHOW_OFFHAND);
        isActive = true;
    }
    constexpr uint32_t stanceButtons = 0x1300;
    if ((changed | cmd.buttons) & stanceButtons)
        CG_MenuShowNotify(localClientNum, MENU_SHOW_STANCE);
    if (isActive || changed & stanceButtons || changed & 0xFFFFECFF)
        CG_MenuShowNotify(localClientNum, MENU_SHOW_COMPASS);
}

// jb_mp_s: 0x10283110. The time is that of the stance, not hud_fade_sprint: the DLL does so.
static void CG_CheckSprintMeter(int32_t localClientNum)
{
    const playerState_t *ps = &cg.nextSnap->ps;
    if (ps->pm_type < PM_DEAD)
    {
        const float maxTime = cgi.getWeaponDef(ps->weapon)->sprintDurationScale * (cgi.getSprintTime(ps) * 1000.0f);
        const SprintState &sprint = cg.predictedPlayerState.sprintState;
        if (cgi.getSprintLeft(ps, cg.time) < (int32_t)maxTime || sprint.lastSprintStart > sprint.lastSprintEnd)
            CG_MenuShowNotify(localClientNum, MENU_SHOW_SPRINT);
    }
    if (cgv.hud_fade_sprint.value != 0.0f && cg.sprintFadeTime
        && (float)(cg.time - cg.sprintFadeTime) > cgv.hud_fade_stance.value * 1000.0)
    {
        cgi.hideHudMenu("sprintMeter");
        cg.sprintFadeTime = 0;
    }
}

// jb_mp_s: 0x10283ED0, with 0x10283520, 0x102833A0, 0x10283080, 0x102832B0, 0x10282FF0 and 0x10282FA0
static void CG_CheckTimedMenus(int32_t localClientNum)
{
    CG_CheckForPlayerInput(localClientNum);

    const playerState_t *ps = &cg.nextSnap->ps;
    float health = 0.0f;
    if (ps->stats[STAT_HEALTH] && ps->stats[STAT_MAX_HEALTH] && ps->pm_type < PM_DEAD)
        health = ClampFloat((float)ps->stats[STAT_HEALTH] / (float)ps->stats[STAT_MAX_HEALTH], 0.0f, 1.0f);
    if (health < cgv.hud_health_startpulse_injured.value)
        CG_MenuShowNotify(localClientNum, MENU_SHOW_HEALTH);
    else
        CG_HideTimedMenu("Health", cgv.hud_fade_healthbar, &cg.healthFadeTime);

    const int32_t weapon = CG_PlayerHasWeapon(cg.weaponSelect) ? (int32_t)cg.weaponSelect : cg.predictedPlayerState.weapon;
    if (CG_IsReserveLow(weapon) || CG_IsClipLow(weapon))
        CG_MenuShowNotify(localClientNum, MENU_SHOW_AMMO);
    if (cgv.hud_fade_ammodisplay.value != 0.0f && cg.ammoFadeTime
        && (float)(cg.time - cg.ammoFadeTime) > cgv.hud_fade_ammodisplay.value * 1000.0)
    {
        cgi.hideHudMenu("weaponinfo");
        cgi.hideHudMenu("weaponinfo_lowdef");
        cg.ammoFadeTime = 0;
    }
    CG_HideTimedMenu("Compass", cgv.hud_fade_compass, &cg.compassFadeTime);
    if (ps->eFlags & EF_CROUCHING && ps->eFlags & EF_TURRET_ACTIVE)
        CG_MenuShowNotify(localClientNum, MENU_SHOW_STANCE);
    CG_HideTimedMenu("stance", cgv.hud_fade_stance, &cg.stanceFadeTime);
    CG_HideTimedMenu("offhandinfo", cgv.hud_fade_offhand, &cg.offhandFadeTime);
    if (cgi.isScoreboardMenuOpen() && cg.time - cg.scoreFadeTime > 100)
        cgi.hideHudMenu("objectiveinfo");
    CG_CheckSprintMeter(localClientNum);
}

// ---- the whole screen ----

// What the player types to the others. jb_mp_s: 0x102842C0
static void CG_DrawSayLine()
{
    const float *place = cgv.cg_hudSayPosition.vector;
    cgi.drawSayLine((int32_t)place[0], (int32_t)place[1] + 24);
}

// The server has not answered the oldest of the last 128 commands. The DLL calls it at the end of the lagometer, also
// when that is off. jb_mp_s: 0x1027CC80
static void CG_DrawDisconnect(int32_t localClientNum)
{
    usercmd_t cmd;
    if (!cgi.getUserCmd(localClientNum, cgi.getCurrentCmdNumber(localClientNum) - 127, &cmd)
        || cmd.serverTime <= cg.nextSnap->ps.commandTime || cmd.serverTime > cg.time)
    {
        return;
    }
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    const char *const text = cgi.localize("CGAME_CONNECTIONINTERUPTED");
    Font_s *const font = cgi.getMenuFont(0, 0.5f);
    const float scale = (float)(24.0 / font->pixelHeight);
    const int32_t x = (640 - (int32_t)((double)cgi.textWidth(text, 0, font) * scale)) / 2;
    cgi.drawText(text, 0x7FFFFFFF, font, (float)x, 100.0f, 0, 0, 0.5f, white, 3);
    if (!(cg.time & 0x200))
        cgi.drawPic(296.0f, 416.0f, 48.0f, 48.0f, 0, 0, white, CG_RegisterMaterial("net_disconnect"));
}

// jb_mp_s: 0x10285700. The parts that are not written are named, each with its address in the DLL.
void CG_Draw2D(int32_t localClientNum)
{
    if (cg.cubemapShot != CUBEMAPSHOT_NONE || !cgv.cg_draw2D.enabled)
        return;
    const playerState_t *ps = &cg.nextSnap->ps;
    // SUQOS: DEVIATION - of the Client mod: a kill cam shows its own bars and the chat, but not the display of the game,
    // and there are no names while a flashbang blinds.
    const bool isConsolation = DB_UsesConsolation();
    const bool drawHud = CG_ShouldDrawHud() && !(isConsolation && cg.inKillCam);
    const bool drawNames = !(isConsolation && CG_IsFlashbanged());
    if (ps->pm_type == PM_INTERMISSION)
    {
        CG_ScoresDown(localClientNum);
        return;
    }
    if (ps->pm_type == PM_SPECTATOR)
    {
        if (drawHud)
        {
            if (drawNames)
                CG_DrawPlayerNames();
            CG_DrawTeamChat();
            CG_Draw2dHudElems(localClientNum, false);
            cgi.drawHudMenus(localClientNum);
            CG_Draw2dHudElems(localClientNum, true);
        }
    }
    else
    {
        // The DLL has a night vision picture here (0x1027E600), but nothing sets its material.
        if (ps->pm_type < PM_DEAD)
            CG_DrawCrosshair();
        if (drawHud)
        {
            if (ps->pm_type < PM_DEAD && drawNames)
                CG_DrawPlayerNames();
            CG_DrawTeamChat();
        }
        CG_CheckTimedMenus(localClientNum);
        if (drawHud)
        {
            CG_Draw2dHudElems(localClientNum, false);
            cgi.drawHudMenus(localClientNum);
        }
        CG_Draw2dHudElems(localClientNum, true);
        if (isConsolation && cg.inKillCam)
            CG_DrawTeamChat();
    }
    const bool isScoreboardOpen = cgi.isScoreboardMenuOpen();
    if (!drawHud)
    {
        if (isConsolation && cg.inKillCam && !isScoreboardOpen)
            CG_DrawSayLine();
        return;
    }
    CG_UpdateBlur();
    CG_DrawFlashDamage();
    CG_DrawDamageDirectionIndicators();
    // Then the grenade indicators (0x10280330), but in the PC game nothing fills their list (0x11493C30).
    CG_DrawSpectatorControls();
    if (!isScoreboardOpen)
        CG_DrawFollow();
    CG_DrawVote();
    CG_DrawLagometer();
    CG_DrawDisconnect(localClientNum);
    if (isScoreboardOpen)
        return;
    CG_DrawCenterPrint();
    // Here the DLL draws the console's last lines (con_minicon, which only code can switch on) and its errors, of which
    // the retail program prints none.
    CG_DrawSayLine();
}

} // namespace qos
