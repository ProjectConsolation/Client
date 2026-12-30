// Puts the bots into the server and the program.

#include "botlib/bot_game.h"
#include "botlib/bot_public.h"
#include "botlib/botcontrol.h"
#include "botlib/navgen/overlay.h"
#include "cgame/cg_local.h"
#include "game/g_public.h"
#include "gfx_d3d/r_gfx.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_rendercmds.h"
#include "qcommon/com_base.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

static dvar_s *s_botsAi;
static dvar_s *s_svBots;
static dvar_s *s_svBotCount;
static int32_t s_lastMatchBotsWanted = -1;

static bool Bots_AreActive()
{
    return bots::DvarInteger(s_botsAi) != 0;
}

static void Bots_UpdateMatchBots()
{
    if (!s_svBots || !s_svBotCount || !SV_IsRunning())
        return;
    const bool isPublic = base::Dvar_Number("csl_public_match") != 0.0;
    const int32_t wanted = (!isPublic && bots::DvarInteger(s_svBots) != 0)
        ? std::clamp<int32_t>(bots::DvarInteger(s_svBotCount), 0, std::max<int32_t>(0, bots::BotMaxClients() - 1))
        : 0;
    if (wanted == s_lastMatchBotsWanted)
        return;
    s_lastMatchBotsWanted = wanted;
    if (Bots_AreActive())
        bots::SetDesiredBotCount(wanted);
}

// addbot [count]: one more bot, or that many. addbot 0: none.
static void AddBot_f()
{
    if (!SV_IsRunning())
    {
        base::PrintError(0, "addbot: no server is running\n");
        return;
    }
    const bool hasCount = base::Command_ArgCount() >= 2;
    const int32_t count = hasCount ? std::atoi(base::Command_Arg(1)) : 1;
    if (hasCount && !std::strcmp(base::Command_Arg(1), "0") && Bots_AreActive())
    {
        bots::SetDesiredBotCount(0);
        base::Print(0, "addbot: removing all bots\n");
        return;
    }
    if (count <= 0)
    {
        base::Print(0, "usage: addbot [count]\n");
        return;
    }
    if (Bots_AreActive())
    {
        const int32_t wanted = std::clamp<int32_t>(bots::DesiredBotCount() + count, 0, bots::BotMaxClients() - 1);
        bots::SetDesiredBotCount(wanted);
        base::Print(0, "addbot: keeping %i bot(s) in the match\n", wanted);
        return;
    }
    for (int32_t i = 0; i < count; ++i)
        if (SV_AddTestClient() < 0)
            break;
}

void Bots_Connect()
{
    bots::Install(bots::clientLimit + 1);
    bots::navgen::RegisterOverlayDvars();
    s_botsAi = bots::BotRegisterInt(
        "bots_ai", 1, 0, 1, "Bot AI: 0 the test clients of the stock game, 1 the bots of the Client mod");
    base::DvarDef svBotsDef;
    svBotsDef.name = "sv_bots";
    svBotsDef.type = base::DvarType::Bool;
    svBotsDef.reset.enabled = false;
    svBotsDef.flags = 1;
    svBotsDef.description = "Add bots to your own matches (Match Options)";
    s_svBots = base::Dvar_Register(svBotsDef);

    base::DvarDef svBotCountDef;
    svBotCountDef.name = "sv_bot_count";
    svBotCountDef.type = base::DvarType::Int;
    svBotCountDef.reset.integer = 5;
    svBotCountDef.intMin = 1;
    svBotCountDef.intMax = 11;
    svBotCountDef.flags = 1;
    svBotCountDef.description = "Number of bots in your own matches when sv_bots is on";
    s_svBotCount = base::Dvar_Register(svBotCountDef);

    base::Command_Add("addbot", AddBot_f);

    GameBotHooks hooks;
    hooks.runFrame = [] {
        Bots_UpdateMatchBots();
        if (Bots_AreActive())
            bots::RunFrame();
    };
    hooks.playerDied = [](const gentity_t *self, const gentity_t *attacker, int32_t weapon) {
        if (Bots_AreActive())
            bots::OnPlayerDie(self, attacker, weapon);
    };
    G_SetBotHooks(hooks);
    SV_SetBotThink([](client_t *client) { return Bots_AreActive() && bots::Think(client); });
}

static void DrawBotQuad(const float (&corners)[4][2], uint32_t color)
{
    const float rgba[4] = { (float)(color & 0xFF) / 255.0f, (float)(color >> 8 & 0xFF) / 255.0f,
        (float)(color >> 16 & 0xFF) / 255.0f, (float)(color >> 24 & 0xFF) / 255.0f };
    R_AddCmdDrawQuadPic(corners, rgba, cgMedia.whiteMaterial);
}

void Bots_DrawOverlay()
{
    if (!SV_IsRunning() || !Bots_AreActive())
        return;
    static constexpr bots::navgen::OverlayPainter painter{
        [](float fromX, float fromY, float toX, float toY, float thickness, unsigned int color) {
            const float dx = toX - fromX, dy = toY - fromY;
            const float length = std::sqrt(dx * dx + dy * dy);
            if (length < 0.5f)
                return;
            const float nx = -dy / length * thickness * 0.5f, ny = dx / length * thickness * 0.5f;
            const float corners[4][2] = { { fromX - nx, fromY - ny }, { toX - nx, toY - ny }, { toX + nx, toY + ny },
                { fromX + nx, fromY + ny } };
            DrawBotQuad(corners, color);
        },
        [](float x, float y, float size, unsigned int color) {
            const float half = size * 0.5f;
            const float corners[4][2] = { { x - half, y - half }, { x + half, y - half }, { x + half, y + half },
                { x - half, y + half } };
            DrawBotQuad(corners, color);
        },
        [](float x, float y, unsigned int color, const char *text) {
            Font_s *const font = R_RegisterFont("fonts/consolefont");
            if (!font)
                return;
            const float rgba[4] = { (float)(color & 0xFF) / 255.0f, (float)(color >> 8 & 0xFF) / 255.0f,
                (float)(color >> 16 & 0xFF) / 255.0f, (float)(color >> 24 & 0xFF) / 255.0f };
            R_AddCmdDrawText(text, INT32_MAX, font, x, y + (float)R_TextHeight(font), 1.0f, 1.0f, 0.0f, rgba, 0);
        },
    };
    int32_t width, height;
    R_GetDisplaySize(&width, &height);
    const refdef_t &view = cg.refdef;
    bots::navgen::OverlayView overlayView;
    overlayView.tanHalfFovX = view.tanHalfFovX;
    overlayView.tanHalfFovY = view.tanHalfFovY;
    std::memcpy(overlayView.vieworg, view.vieworg, sizeof(view.vieworg));
    std::memcpy(overlayView.viewaxis, view.viewaxis, sizeof(view.viewaxis));
    bots::navgen::DrawOverlay(painter, overlayView, (float)width, (float)height);
}

} // namespace qos
