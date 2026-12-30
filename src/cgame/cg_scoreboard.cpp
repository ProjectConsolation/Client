// The scoreboard. cgame_mp/cg_scoreboard_mp.cpp of the original.

#include "cg_dvars.h"
#include "cg_import.h"
#include "cg_local.h"
#include "cg_text.h"
#include "database/zone/load_render.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>

namespace qos
{

constexpr int32_t PLACE_LEFT = 1; // horizontal, and 0 vertical, for everything here
constexpr float ROW_FONT_SCALE = 0.35f;
constexpr float HEADER_FONT_FACTOR = 0.85f;
constexpr float BORDER = 3.0f + 2.0f;
constexpr float TITLE_HEIGHT = 24.0f;
constexpr float LIST_MARGIN = 4.0f;
constexpr int32_t SCORE_REQUEST_MSEC = 2000;

enum ScoreColumnType : int32_t // the names are mine but for those that the table names
{
    SCORE_COLUMN_NAME = 0,
    SCORE_COLUMN_SCORE = 2,
    SCORE_COLUMN_DEATHS = 3,
    SCORE_COLUMN_PING = 4,
    SCORE_COLUMN_STATUS_ICON = 5,
    SCORE_COLUMN_TALKING = 6,
    SCORE_COLUMN_KILLS = 7,
    SCORE_COLUMN_BOND = 8,
};

struct ScoreColumn
{
    ScoreColumnType type;
    float width; // of the list's width
    const char *title;
    int32_t align; // 0 left, 1 centre, 2 right
};

// 0x104B7750
static const ScoreColumn s_columnsWithPing[] = {
    { SCORE_COLUMN_BOND, 0.05f, "", 0 },
    { SCORE_COLUMN_STATUS_ICON, 0.05f, "", 0 },
    { SCORE_COLUMN_NAME, 0.35f, "", 0 },
    { SCORE_COLUMN_TALKING, 0.05f, "", 0 },
    { SCORE_COLUMN_SCORE, 0.1f, "CGAME_SB_SCORE", 2 },
    { SCORE_COLUMN_KILLS, 0.1f, "CGAME_SB_KILLS", 2 },
    { SCORE_COLUMN_DEATHS, 0.1f, "CGAME_SB_DEATHS", 2 },
    { SCORE_COLUMN_PING, 0.1f, "CGAME_SB_PING", 2 },
};
// 0x104B76E0
static const ScoreColumn s_columns[] = {
    { SCORE_COLUMN_BOND, 0.07f, "", 0 },
    { SCORE_COLUMN_STATUS_ICON, 0.05f, "", 0 },
    { SCORE_COLUMN_NAME, 0.43f, "", 0 },
    { SCORE_COLUMN_TALKING, 0.05f, "", 0 },
    { SCORE_COLUMN_SCORE, 0.1f, "CGAME_SB_SCORE", 2 },
    { SCORE_COLUMN_KILLS, 0.1f, "CGAME_SB_KILLS", 2 },
    { SCORE_COLUMN_DEATHS, 0.1f, "CGAME_SB_DEATHS", 2 },
};

static std::span<const ScoreColumn> Columns()
{
    if (cgv.cg_scoreboardPingText.enabled || cgv.cl_drawping.enabled)
        return s_columnsWithPing;
    return s_columns;
}

// ---- places ----

static float BoardX()
{
    return std::max((cgi.getViewableWidth() - cgv.cg_scoreboardWidth.value) * 0.5f, 0.0f);
}

static float BoardY()
{
    return std::max((480.0f - cgv.cg_scoreboardHeight.value) * 0.5f, 0.0f);
}

static float ListX()
{
    return BoardX() + BORDER + LIST_MARGIN;
}

static float ListWidth()
{
    return cgv.cg_scoreboardWidth.value - 6.0f - 4.0f - 8.0f;
}

static float ListBottom()
{
    return cgv.cg_scoreboardHeight.value + BoardY() - BORDER - TITLE_HEIGHT - 1.0f;
}

static float RowHeight()
{
    return (float)cgv.cg_scoreboardItemHeight.integer;
}

static float BannerHeight()
{
    return (float)cgv.cg_scoreboardBannerHeight.integer;
}

static void DrawPic(float x, float y, float w, float h, const float *color, Material *material)
{
    cgi.drawPic(x, y, w, h, PLACE_LEFT, 0, color, material);
}

static float TextWidth(const char *text, const Font_s *font, float scale)
{
    return (float)(int32_t)((double)cgi.textWidth(text, 0x7FFFFFFF, const_cast<Font_s *>(font))
        * (float)(scale * 48.0 / font->pixelHeight));
}

static float AlignInColumn(int32_t align, float columnWidth, float width) // jb_mp_s: 0x102A4A70
{
    return align == 1 ? (columnWidth - width) * 0.5f : align == 2 ? columnWidth - width : 0.0f;
}

// ---- scrolling ----

static int32_t &SelectedLine()
{
    return cg.scoresSelected[0];
}

static int32_t &TeamLine(int32_t team) // the line of the team's banner
{
    return cg.scoresSelected[1 + team];
}

// The players and the banners of the teams that have any
static int32_t CountLines()
{
    return cg.numScores
        + (int32_t)std::count_if(std::begin(cg.teamPlayers), std::end(cg.teamPlayers), [](int32_t count) { return count != 0; });
}

// jb_mp_s: 0x102A4C50
void CG_ScrollScoreboardDown()
{
    if (cg.scoresOffBottom)
        cg.scoresTop = std::min(cg.scoresTop + cgv.cg_scoreboardScrollStep.integer, CountLines());
}

// In 0x10299420
void CG_ScrollScoreboardUp()
{
    if (cg.scoresTop > 1)
        cg.scoresTop = std::max(cg.scoresTop - cgv.cg_scoreboardScrollStep.integer, 1);
}

// The first line, so that the player sees himself. jb_mp_s: 0x102A4EA0
static void CG_CenterViewOnClient()
{
    const float rows = ListBottom() - (TITLE_HEIGHT + BoardY() + BORDER + 1.0f) - BannerHeight() - RowHeight() - 4.0f;
    const int32_t visible = (int32_t)(rows / RowHeight());
    const int32_t team = cg.bgs.clientinfo[cg.clientNum].team;
    int32_t line = 1;
    if (team != TEAM_SPECTATOR)
    {
        for (int32_t i = 0; i < cg.numScores; ++i)
        {
            if (cg.scores[i].team != team)
                continue;
            if (cg.scores[i].client == cg.clientNum)
                break;
            ++line;
        }
        line = line <= visible ? 1 : line - visible / 2 + 1;
    }
    cg.scoresTop = line;
}

// Whether the next line is in the visible part; counts it. jb_mp_s: 0x102A50A0
static bool TakeLine(int32_t *line, float y, float height)
{
    if (cg.scoresOffBottom)
        return false;
    if (*line < cg.scoresTop)
    {
        ++*line;
        return false;
    }
    if (y + height > ListBottom())
    {
        cg.scoresOffBottom = 1;
        return false;
    }
    ++*line;
    return true;
}

// The arrow keys. True: the key is used. jb_mp_s: 0x102A8750, 0x102A4AE0, 0x102A4BC0
bool CG_ScoreboardKey(int32_t key, bool down)
{
    constexpr int32_t KEY_ENTER = 13, KEY_UP = 154, KEY_DOWN = 155, KEY_LEFT = 156, KEY_RIGHT = 157;
    if (!down || !cgi.isScoreboardMenuOpen() || cgi.connectionState() < 10)
        return false;
    if (key == KEY_ENTER || key == KEY_LEFT)
    {
        const int32_t selected = SelectedLine();
        if (selected >= 2 && cgi.isLiveSignedIn && cgi.isLiveSignedIn(0) && cgi.showGamerCard && selected - 2 < cg.numScores)
        {
            cgi.showGamerCard(0, cg.scores[selected - 2].client);
            return true;
        }
        return false;
    }
    if (key == KEY_RIGHT)
    {
        const int32_t selected = SelectedLine();
        if (selected >= 2 && cgi.toggleMutePlayer && selected - 2 < cg.numScores)
        {
            const int32_t client = cg.scores[selected - 2].client;
            if (client != cg.clientNum)
            {
                cgi.toggleMutePlayer(client);
                return true;
            }
        }
        return false;
    }
    if (key != KEY_UP && key != KEY_DOWN)
        return false;
    const int32_t step = key == KEY_UP ? -1 : 1;
    int32_t &selected = SelectedLine();
    selected += step;
    for (int32_t team = 0; team < 4; ++team)
    {
        if (selected == TeamLine(team))
            selected += step;
    }
    selected = key == KEY_UP ? std::max(selected, 2) : std::min(selected, CountLines());
    return true;
}

// ---- rows ----

// The titles of the columns. Returns the next y. jb_mp_s: 0x102A53C0
static float DrawColumnTitles(const float *color, float y, float height, float listWidth)
{
    const float scale = cgv.cg_scoreboardHeaderFontScale.value * HEADER_FONT_FACTOR;
    Font_s *const font = cgi.getMenuFont(cgv.cg_scoreboardFont.integer, scale);
    float x = ListX();
    for (const ScoreColumn &column : Columns())
    {
        const float width = column.width * listWidth;
        if (column.title[0])
        {
            const char *const title = cgi.localize(column.title);
            cgi.drawText(title, 0x7FFFFFFF, font, width - TextWidth(title, font, scale) - 5.0f + x, y + height - 2.0f,
                PLACE_LEFT, 0, scale, color, 3);
        }
        x += width;
    }
    return y + height;
}

// Smaller until it fits. jb_mp_s: 0x102A5160
static void DrawScoreText(const char *text, float maxWidth, float x, float y, int32_t align, const float *color)
{
    Font_s *const font = cgi.getMenuFont(cgv.cg_scoreboardFont.integer, ROW_FONT_SCALE);
    float scale = ROW_FONT_SCALE;
    while (scale > 0.025f && TextWidth(text, font, scale) > maxWidth)
        scale -= 0.025f;
    float left = AlignInColumn(align, maxWidth, TextWidth(text, font, scale));
    if (align == 2)
        left -= 4.0f;
    const float textY = (RowHeight() + (float)font->pixelHeight * scale) * cgv.cg_scoreboardTextOffset.value + y;
    cgi.drawText(text, 0x7FFFFFFF, font, left + x, textY, PLACE_LEFT, 0, scale, color, scale < 0.2f ? 0 : 3);
}

// jb_mp_s: 0x102A60B0
static void DrawPingGraph(int32_t ping, float x, float y, float width, float height)
{
    if (!cgi.isDvarSet("onlinegame") && !cgi.isDvarSet("systemlink"))
        return;
    DrawPic(x + 7.0f, y, width + 2.0f, height, cgv.cg_ScoresPing_BgColor.vector, cgMedia.whiteMaterial);
    const int32_t maxBars = cgv.cg_ScoresPing_MaxBars.integer;
    const int32_t bars = std::max(maxBars - ping / cgv.cg_ScoresPing_Interval.integer, 1);
    const int32_t half = maxBars / 2;
    const bool isGood = bars >= half;
    const float *const from = isGood ? cgv.cg_ScoresPing_MedColor.vector : cgv.cg_ScoresPing_HighColor.vector;
    const float *const to = isGood ? cgv.cg_ScoresPing_LowColor.vector : cgv.cg_ScoresPing_MedColor.vector;
    // SUQOS: DEVIATION - with a single bar the DLL divides by zero.
    const float frac = (float)(isGood ? bars - half : bars) / (float)std::max(half, 1);
    float color[4];
    for (int32_t i = 0; i < 4; ++i)
        color[i] = (to[i] - from[i]) * frac + from[i];
    const float barWidth = std::max(width / (float)maxBars - 1.0f, 1.0f);
    float barX = x + 8.0f;
    for (int32_t i = 1; i <= bars; ++i)
    {
        const float barHeight = cgv.cg_scoreboardPingHeight.value * height * (float)i / (float)maxBars;
        DrawPic(barX, y + height - barHeight, barWidth, barHeight, color, cgMedia.whiteMaterial);
        barX += barWidth + 1.0f;
    }
}

// Returns the next y. jb_mp_s: 0x102A6580
static float DrawClientScore(const float *rowColor, float y, const score_t &score, float listWidth, bool isSelected)
{
    const clientInfo_t &ci = cg.bgs.clientinfo[score.client];
    if (!ci.infoValid)
        return y;
    const float height = RowHeight();
    const float back[4] = { rowColor[0], rowColor[1], rowColor[2], rowColor[3] * 0.5f };
    DrawPic(ListX(), y, listWidth, height, back, cgMedia.whiteMaterial);
    const float white[4] = { 1.0f, 1.0f, 1.0f, rowColor[3] };
    float color[4] = { 1.0f, 1.0f, 1.0f, rowColor[3] };
    if (score.client == cg.clientNum)
        std::copy_n(cgv.cg_scoreboardMyColor.vector, 3, color);

    float x = ListX();
    for (const ScoreColumn &column : Columns())
    {
        const float width = column.width * listWidth;
        const bool plays = score.team != TEAM_SPECTATOR;
        const char *text = nullptr;
        switch (column.type)
        {
        case SCORE_COLUMN_NAME:
            text = ci.clanAbbrev[0] ? CG_va("[%s]%s", ci.clanAbbrev, ci.name) : ci.name;
            break;
        case SCORE_COLUMN_SCORE:
            text = plays ? CG_va("%i", score.score) : nullptr;
            break;
        case SCORE_COLUMN_KILLS:
            text = plays ? CG_va("%i", score.kills) : nullptr;
            break;
        case SCORE_COLUMN_DEATHS:
            text = plays ? CG_va("%i", score.deaths) : nullptr;
            break;
        case SCORE_COLUMN_PING:
            DrawScoreText(CG_va("%i", score.ping), width, x, y, column.align, color);
            break;
        case SCORE_COLUMN_STATUS_ICON:
            if (score.hStatusIcon)
                DrawPic(AlignInColumn(column.align, width, height) + x, y, height, height, white, score.hStatusIcon);
            break;
        case SCORE_COLUMN_BOND:
            if (!_stricmp(cgi.dvarText("ui_player_whois_bond"), ci.name))
                DrawPic(AlignInColumn(column.align, width, height) + x, y, height, height, white,
                    CG_RegisterMaterial("icon_scoreboard_bond"));
            break;
        case SCORE_COLUMN_TALKING:
            if (cgi.isPlayerMuted && cgi.isPlayerMuted(score.client))
                DrawPic(AlignInColumn(column.align, width, height) + x, y, height, height, white,
                    CG_RegisterMaterial("voice_off"));
            else if (cgi.isPlayerTalking && cgi.isPlayerTalking(score.client))
                DrawPic(AlignInColumn(column.align, width, height) + x, y, height, height, white,
                    CG_RegisterMaterial("voice_on"));
            break;
        }
        if (text)
            DrawScoreText(text, width, x, y + 2.0f, column.align, color);
        x += width;
    }
    if (cgv.cg_scoreboardPingGraph.enabled && !cgv.cl_drawping.enabled)
        DrawPingGraph(score.ping, x, y, cgv.cg_scoreboardPingWidth.value * listWidth, height);
    if (isSelected)
        cgi.drawRect(BoardX() + BORDER, y, cgv.cg_scoreboardWidth.value - 6.0f - 4.0f, height, PLACE_LEFT, 0, 2.0f, white);
    return y + height;
}

// ---- teams ----

// CG_TeamColor, jb_mp_s: 0x102B3690
static void GetRowColor(int32_t team, bool isOdd, float *color)
{
    static const char *const teams[] = { "Free", "Axis", "Allies", "Spectator" };
    if (!cgi.getDvarColor(CG_va("g_ScoresColor%s_%s", isOdd ? "Odd" : "", teams[team]), color))
        std::fill_n(color, 4, 1.0f);
}

// As in the DLL, which means to compare pictures but compares the hashes of the names of their first texture: for
// nearly every material this is the same as for the default one.
bool CG_LooksLikeDefault(const Material *material)
{
    const Material *const other = CG_RegisterMaterial("");
    return material->textureTable == other->textureTable
        || (material->textureTable && other->textureTable && material->textureTable->nameHash == other->textureTable->nameHash);
}

// Icon, name, players and score of a team. Returns the next y. jb_mp_s: 0x102A7410
static float DrawTeamBanner(const float *color, float y, float height, int32_t team)
{
    const char *icon;
    std::string name;
    int32_t score = -1;
    const char *const yText = CG_va("%i", (int32_t)y);
    switch (team)
    {
    case TEAM_FREE:
        cgi.setDvar("ui_sb_allies_headerypos", "-1");
        cgi.setDvar("ui_sb_axis_headerypos", "-1");
        icon = "g_TeamIcon_Free";
        break;
    case TEAM_AXIS:
        cgi.setDvar("ui_sb_axis_headerypos", yText);
        icon = "g_TeamIcon_Axis";
        name = cgi.localizeMessage(cgi.dvarText("g_TeamName_Axis"), "scoreboard team name");
        score = (int32_t)std::strtol(cgi.dvarText("ui_axis_score"), nullptr, 10);
        break;
    case TEAM_ALLIES:
        cgi.setDvar("ui_sb_allies_headerypos", yText);
        icon = "g_TeamIcon_Allies";
        name = cgi.localizeMessage(cgi.dvarText("g_TeamName_Allies"), "scoreboard team name");
        score = (int32_t)std::strtol(cgi.dvarText("ui_allies_score"), nullptr, 10);
        break;
    default:
        icon = "g_TeamIcon_Spectator";
        name = cgi.localizeMessage("CGAME_SPECTATORS", "scoreboard team name");
        break;
    }
    std::string iconName = cgi.dvarText(icon);
    if (!_stricmp(cgs.gametype, "as"))
    {
        iconName.clear();
        name = team == TEAM_AXIS ? cgi.localizeMessage("MPUI_MAN_WITH_GOLDEN_GUN", "scoreboard team name") : "";
        score = -1;
    }
    else if (!_stricmp(cgs.gametype, "be") || !_stricmp(cgs.gametype, "vs"))
    {
        score = -1;
    }

    float x = ListX();
    cgi.setDvar("ui_sb_headerxpos", CG_va("%i", (int32_t)x));
    Material *const material = CG_RegisterMaterial(iconName.c_str());
    if (!CG_LooksLikeDefault(material))
    {
        DrawPic(x, y, height, height, color, material);
        x += height + 8.0f;
    }
    Font_s *const font = cgi.getMenuFont(cgv.cg_scoreboardFont.integer, ROW_FONT_SCALE);
    const auto draw = [&](const char *text, float textX, float textY, float scale) {
        cgi.drawText(text, 0x7FFFFFFF, font, textX, textY, PLACE_LEFT, 0, scale, color, 3);
    };
    if (score != -1)
    {
        const std::string title = cgi.localizeMessage("CGAME_SB_SCORE", "scoreboard score");
        draw(CG_va("%s: %i", title.c_str(), score), x, height * 0.5f + y, ROW_FONT_SCALE * 0.8f);
    }
    draw(name.c_str(), x, y + height, ROW_FONT_SCALE);
    draw(CG_va("[%i]", cg.teamPlayers[team]), TextWidth(name.c_str(), font, ROW_FONT_SCALE) + 8.0f + x, y + height - 2.0f,
        ROW_FONT_SCALE);
    return y + height;
}

// Returns the next y. jb_mp_s: 0x102A7CE0
static float DrawTeam(const float *color, float y, int32_t team, float listWidth, int32_t *line)
{
    TeamLine(team) = *line;
    if (TakeLine(line, y, BannerHeight()))
        y = DrawTeamBanner(color, y, BannerHeight(), team);
    int32_t row = 0;
    bool isSelected = false;
    for (int32_t i = 0; i < cg.numScores; ++i)
    {
        const score_t &score = cg.scores[i];
        if (!cg.bgs.clientinfo[score.client].infoValid || score.team != team)
            continue;
        if (!SelectedLine() && score.client == cg.clientNum)
            SelectedLine() = *line;
        if (*line == SelectedLine())
            isSelected = true; // and the Live id of the player is kept (cg + 0x58968)
        if (!TakeLine(line, y, RowHeight()))
            continue;
        float rowColor[4];
        GetRowColor(team, row % 2 == 1, rowColor);
        rowColor[3] = color[3];
        y = DrawClientScore(rowColor, y, score, listWidth, isSelected);
        isSelected = false;
        ++row;
    }
    return y;
}

// ---- all ----

// jb_mp_s: 0x102A59F0
static void DrawScrollBar(const float *color, float y)
{
    if (cg.scoresTop <= 1 && !cg.scoresOffBottom)
        return;
    const float right = ListWidth() * (cgv.cg_scoreboardPingWidth.value + 1.0f) + ListX() + 8.0f;
    const float height = ListBottom() - y - 1.0f;
    float barColor[4] = { color[0], color[1], color[2], color[3] * 0.5f };
    DrawPic(right + 4.0f, y, 8.0f, height, barColor, CG_RegisterMaterial("black"));
    float thumbY = y + 1.0f;
    float thumbHeight = height - 2.0f;
    if (const int32_t lines = CountLines())
    {
        thumbY += (float)(cg.scoresTop - 1) / (float)lines * (height - 2.0f);
        thumbHeight = (float)(cg.scoresBottom - cg.scoresTop + 1) / (float)lines * (height - 2.0f);
    }
    barColor[3] = color[3] * 0.25f;
    DrawPic(right + 5.0f, thumbY, 6.0f, thumbHeight, barColor, cgMedia.whiteMaterial);

    constexpr float ARROW = 16.0f;
    const float arrowX = right + 8.0f + 8.0f + 2.0f;
    if (cg.scoresTop > 1)
    {
        DrawPic(arrowX, y, ARROW, ARROW, color, CG_RegisterMaterial("hudscoreboardscroll_uparrow"));
        DrawPic(arrowX, y + 18.0f, ARROW, ARROW, color, CG_RegisterMaterial("hudscoreboardscroll_upkey"));
    }
    if (cg.scoresOffBottom)
    {
        const float bottomY = ListBottom() - 1.0f - ARROW;
        DrawPic(arrowX, bottomY, ARROW, ARROW, color, CG_RegisterMaterial("hudscoreboardscroll_downarrow"));
        DrawPic(arrowX, bottomY - 18.0f, ARROW, ARROW, color, CG_RegisterMaterial("hudscoreboardscroll_downkey"));
    }
}

// The team of the player first. jb_mp_s: 0x102A7F30
static void DrawScoreList(float alpha)
{
    if (!cg.numScores)
        return;
    cg.scoresOffBottom = 0;
    const float color[4] = { 1.0f, 1.0f, 1.0f, alpha };
    const float listWidth = ListWidth();
    const float titlesY = TITLE_HEIGHT + BoardY() + BORDER + 1.0f + RowHeight() + 4.0f;
    const float listY = DrawColumnTitles(color, titlesY, BannerHeight(), listWidth);
    // Only a list that is scrolled begins under the titles, else the first banner shares their line.
    float y = cg.scoresTop > 1 ? listY : titlesY;
    int32_t line = 1;
    if (cg.teamPlayers[TEAM_AXIS] || cg.teamPlayers[TEAM_ALLIES])
    {
        const int32_t own = cg.bgs.clientinfo[cg.clientNum].team;
        const int32_t first = own == TEAM_AXIS ? TEAM_AXIS : TEAM_ALLIES;
        y = DrawTeam(color, y, first, listWidth, &line) + 4.0f;
        y = DrawTeam(color, y, first == TEAM_AXIS ? TEAM_ALLIES : TEAM_AXIS, listWidth, &line) + 4.0f;
    }
    if (cg.teamPlayers[TEAM_FREE])
        y = DrawTeam(color, y, TEAM_FREE, listWidth, &line) + 4.0f;
    if (cg.teamPlayers[TEAM_SPECTATOR])
        DrawTeam(color, y, TEAM_SPECTATOR, listWidth, &line);
    cg.scoresBottom = line - 1;
    // The selected line is kept in view.
    if (cg.scoresBottom < SelectedLine())
        CG_ScrollScoreboardDown();
    if (cg.scoresTop > SelectedLine())
        CG_ScrollScoreboardUp();
    DrawScrollBar(color, listY);
}

// jb_mp_s: 0x102A58C0, 0x102A56B0
static void DrawScoreboardHelp(float alpha)
{
    if (!cgi.isLiveSignedIn || !cgi.isLiveSignedIn(0) || SelectedLine() < 2)
        return;
    const float listWidth = cgv.cg_scoreboardWidth.value;
    const float x = ListX();
    const float y = ListBottom() + 4.0f;
    const float halfWidth = listWidth * 0.5f;
    const float color[4] = { 1.0f, 1.0f, 1.0f, alpha };
    Font_s *const font = cgi.getMenuFont(cgv.cg_scoreboardFont.integer, 0.3f);
    const float scale = font && font->pixelHeight > 0 ? 14.4f / (float)font->pixelHeight : 0.3f;
    const char *const cardText = cgi.localize("XBOXLIVE_GAMERCARD");
    const char *const muteText = cgi.localize("XBOXLIVE_TOGGLE_MUTE_PLAYER");
    cgi.drawText(cardText, 0x7FFFFFFF, font, x + (halfWidth - TextWidth(cardText, font, scale)) * 0.5f, y, PLACE_LEFT,
        0, scale, color, 3);
    cgi.drawText(muteText, 0x7FFFFFFF, font, x + halfWidth + (halfWidth - TextWidth(muteText, font, scale)) * 0.5f, y,
        PLACE_LEFT, 0, scale, color, 3);
}

// jb_mp_s: 0x102A82C0
void CG_DrawScoreboard()
{
    if (cgi.isDvarSet("cl_paused") || !cgi.isScoreboardMenuOpen() || !cg.nextSnap)
        return;
    if (cg.scoresRequestTime + SCORE_REQUEST_MSEC < cg.time)
    {
        cg.scoresRequestTime = cg.time;
        cgi.addReliableCommand(0, "score");
    }
    if (cg.scoresTop <= 0)
        CG_CenterViewOnClient();
    DrawScoreboardHelp(1.0f);
    DrawScoreList(1.0f);
}

// For the end of a round. jb_mp_s: 0x10285650
void CG_ScoresDown(int32_t localClientNum)
{
    cg.scoreFadeTime = cg.time;
    cg.showScores = 1;
    if (!cgi.isScoreboardMenuOpen())
    {
        cgi.closeMenusForRestart(localClientNum);
        SelectedLine() = -1;
        cgi.openScoreboard(localClientNum);
    }
    CG_DrawScoreboard();
}

// The key +scores: the list starts empty when it is old. jb_mp_s: 0x102897D0
static void RequestScores()
{
    if (cg.scoresRequestTime + SCORE_REQUEST_MSEC >= cg.time)
        return;
    cg.scoresRequestTime = cg.time;
    cgi.addReliableCommand(0, "score");
    if (cgi.isScoreboardMenuOpen())
        return;
    cg.numScores = 0;
    cg.scoresTop = 0;
    cg.showScores = 1;
    SelectedLine() = -1;
}

// "togglescores". jb_mp_s: 0x10289980
void CG_ToggleScores_f()
{
    if (!cg.nextSnap)
        return;
    if (cgi.isScoreboardMenuOpen())
    {
        cg.showScores = 0;
        cg.scoreFadeTime = cg.time;
        cgi.closeScoreboard(0);
    }
    else if (!cgi.keyCatchers())
    {
        RequestScores();
        cgi.openScoreboard(0);
    }
}

} // namespace qos
