#include "cl_overlay.h"
#include "universal/snap_float.h"

#include <bgame/bg_playertypes.h>
#include <cgame/cg_local.h>
#include <client/cl_public.h>
#include <gfx_d3d/r_gfx.h>
#include <gfx_d3d/r_init.h>
#include <gfx_d3d/r_rendercmds.h>
#include <qcommon/com_base.h>
#include <qcommon/com_dvarwatch.h>
#include <ui/screen_placement.h>

#include <windows.h>

#include <psapi.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>

namespace qos
{

struct OverlaySettings
{
    bool drawWatermark = false;
    bool drawVersion = false;
    bool drawOrigin = false;
    int32_t drawMemInfo = 0;
    float versionX = 50.0f;
    float versionY = 17.0f;
};
static OverlaySettings s_overlay;

constexpr int32_t FRAME_TIME_COUNT = 32;
static int32_t s_frameTimes[FRAME_TIME_COUNT];
static int32_t s_frameTimeIndex;

constexpr float OVERLAY_WHITE[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

static std::string FormatOverlay(const char *format, ...)
{
    char text[256];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    return text;
}

// ---- the stock frame counter ----

// jb_mp_s: 0x102B4830
static void AddFrameTime()
{
    static int32_t s_lastTime = base::Milliseconds();
    const int32_t now = base::Milliseconds();
    s_frameTimes[s_frameTimeIndex++ % FRAME_TIME_COUNT] = now - s_lastTime;
    s_lastTime = now;
}

// Text whose right end is at x, and the label behind it. Returns the height of the line. jb_mp_s: 0x102B4A10
static float DrawCornerText(const std::string &text, const char *label, float x, float y, float labelWidth)
{
    // jb_mp_s: 0x104B7230
    constexpr float labelColor[4] = { 1.0f, 1.0f, 1.0f, 0.75f };
    Font_s *const font = cgMedia.smallDevFont;
    const float height = (float)R_TextHeight(font);
    const auto draw = [&](const char *part, float partX, const float *color) {
        float partY = (float)(height * 1.100000023841858 + y);
        float xScale = 1.0f, yScale = 1.1f;
        ScrPlace_ApplyRect(&scrPlaceFull, &partX, &partY, &xScale, &yScale, ALIGN_MIN, ALIGN_MIN);
        R_AddCmdDrawText(part, INT32_MAX, font, partX, partY, xScale, yScale, 0.0f, color, 0);
    };
    const float right = cgv.cg_drawFPSLabels.enabled ? x - labelWidth : x;
    draw(text.c_str(), right - (float)R_TextWidth(text.c_str(), INT32_MAX, font), OVERLAY_WHITE);
    if (cgv.cg_drawFPSLabels.enabled)
        draw(label, right, labelColor);
    return (float)(height * 0.75);
}

// jb_mp_s: 0x102B48C0
static float DrawCornerTitle(const char *title, float x, float y, float labelWidth)
{
    constexpr float titleColor[4] = { 0.0f, 1.0f, 0.0f, 0.75f };
    Font_s *const font = cgMedia.smallDevFont;
    const float height = (float)R_TextHeight(font);
    const float width = (float)R_TextWidth(title, INT32_MAX, font);
    float partX = cgv.cg_drawFPSLabels.enabled ? (float)((double)(x - labelWidth) - (double)width * 0.5) : x - width;
    float partY = (float)(height * 1.100000023841858 + y);
    float xScale = 1.0f, yScale = 1.1f;
    ScrPlace_ApplyRect(&scrPlaceFull, &partX, &partY, &xScale, &yScale, ALIGN_MIN, ALIGN_MIN);
    R_AddCmdDrawText(title, INT32_MAX, font, partX, partY, xScale, yScale, 0.0f, titleColor, 0);
    return (float)(height * 0.75);
}

// Where the lines of the corner end. SUQOS: DEVIATION - the default offset is for the safe area of a console; on the PC
// it puts the text outside the screen, so it is held at the edge.
static float CornerRight()
{
    const float width = scrPlaceFull.virtualViewableMax[0] - scrPlaceFull.virtualViewableMin[0];
    return std::min<float>(width + cgv.cg_debugInfoCornerOffset.vector[0], width - 4.0f);
}

static float CornerTop()
{
    return std::max<float>(cgv.cg_debugInfoCornerOffset.vector[1], 0.0f);
}

// cg_drawSnapshot. jb_mp_s: 0x102B4C00
static void DrawSnapshotInfo(float y)
{
    if (!cg.nextSnap || !cgMedia.smallDevFont)
        return;
    const float x = CornerRight();
    const float labelWidth = (float)R_TextWidth(" server time", INT32_MAX, cgMedia.smallDevFont);
    y += DrawCornerTitle("-Snapshot-", x, y, labelWidth);
    y += DrawCornerText(std::to_string(cg.nextSnap->serverTime), " server time", x, y, labelWidth);
    y += DrawCornerText(std::to_string(cg.latestSnapshotNum), " snap num", x, y, labelWidth);
    DrawCornerText(std::to_string(cgs.serverCommandSequence), " cmd", x, y, labelWidth);
}

// jb_mp_s: 0x102B4D80
static float DrawFps()
{
    float y = CornerTop();
    if (s_frameTimeIndex < FRAME_TIME_COUNT || !cgMedia.smallDevFont)
        return y;
    const auto [min, max] = std::minmax_element(std::begin(s_frameTimes), std::end(s_frameTimes));
    int32_t total = 0;
    for (const int32_t time : s_frameTimes)
        total += time;
    const float average = (float)(total * 0.03125);
    float variance = 0.0f;
    for (const int32_t time : s_frameTimes)
        variance += std::fabs(average - (float)time);
    variance *= 0.03125f;

    const float x = CornerRight();
    const float labelWidth = (float)R_TextWidth(" cg ms/frame", INT32_MAX, cgMedia.smallDevFont);
    const auto add = [&](const std::string &text, const char *label) { y += DrawCornerText(text, label, x, y, labelWidth); };
    add(FormatOverlay("(%i-%i, %i) %i", SnapFloatToInt(1000.0f / (float)std::max<int32_t>(*max, 1)),
            SnapFloatToInt(1000.0f / (float)std::max<int32_t>(*min, 1)), SnapFloatToInt(variance),
            SnapFloatToInt(32000.0f / (float)std::max<int32_t>(total, 1))),
        " FPS");
    if (bg_usesConsolation && cgv.cg_drawFPS.integer == 1)
        return y;
    add(FormatOverlay("(%i-%i) %1.2f", *min, *max, average), " cg ms/frame");
    // The counting of these is compiled out in the DLL: it shows zeros, too.
    add("0", " view Tris");
    if (cgv.cg_drawFPS.integer < 2)
        return y;
    y += DrawCornerTitle("-Scene-", x, y, labelWidth);
    for (const char *label : { " raw geo tris", " raw fx tris", " prim" })
        add("0", label);
    y += DrawCornerTitle("-Level-", x, y, labelWidth);
    for (const char *label : { " tex", " min pc tex" })
        add("0", label);
    return y;
}

// ---- the lines of the Client mod ----

static void DrawRight(const std::string &text, Font_s *font, float screenWidth, float y, float scale, const float *color)
{
    const float width = (float)R_TextWidth(text.c_str(), INT32_MAX, font) * scale;
    const float x = std::max(1.0f, screenWidth - width - 6.0f);
    constexpr float shadow[4] = { 0.0f, 0.0f, 0.0f, 0.65f };
    R_AddCmdDrawText(text.c_str(), INT32_MAX, font, x + 1.0f, y + 1.0f, scale, scale, 0.0f, shadow, 0);
    R_AddCmdDrawText(text.c_str(), INT32_MAX, font, x, y, scale, scale, 0.0f, color, 0);
}

static void DrawWatermark(float screenWidth)
{
    constexpr float color[4] = { 1.0f, 1.0f, 1.0f, 0.35f };
    constexpr const char *text = "Project: Consolation";
    Font_s *const font = R_RegisterFont("fonts/normalFont");
    if (!font)
        return;
    const float scale = 0.95f;
    const float width = (float)R_TextWidth(text, INT32_MAX, font) * scale;
    R_AddCmdDrawText(text, INT32_MAX, font, std::max(1.0f, screenWidth - width - 6.0f),
        6.0f + (float)R_TextHeight(font) * scale, scale, scale, 0.0f, color, 0);
}

static void DrawVersion(float screenHeight, Font_s *font)
{
    constexpr float color[4] = { 149.0f / 255.0f, 47.0f / 255.0f, 72.0f / 255.0f, 0.85f };
    constexpr float shadow[4] = { 0.0f, 0.0f, 0.0f, 0.65f };
    constexpr const char *text = "SUQOS: Consolation, " __DATE__;
    const float x = s_overlay.versionX;
    const float y = screenHeight - s_overlay.versionY;
    R_AddCmdDrawText(text, INT32_MAX, font, x + 1.0f, y + 1.0f, 1.0f, 1.0f, 0.0f, shadow, 0);
    R_AddCmdDrawText(text, INT32_MAX, font, x, y, 1.0f, 1.0f, 0.0f, color, 0);
}

static void DrawOrigin(float screenWidth, Font_s *font)
{
    const playerState_t &ps = cg.predictedPlayerState;
    const float lineHeight = (float)R_TextHeight(font) * 1.1f;
    // Below the frame counter
    float y = 6.0f + lineHeight * (cgv.cg_drawFPS.integer ? 4.0f : 1.0f);
    DrawRight(FormatOverlay("origin: (%.2f, %.2f, %.2f)", ps.origin[0], ps.origin[1], ps.origin[2]), font, screenWidth, y,
        1.0f, OVERLAY_WHITE);
    y += lineHeight;
    DrawRight(FormatOverlay("velocity: (%.2f, %.2f, %.2f)", ps.velocity[0], ps.velocity[1], ps.velocity[2]), font,
        screenWidth, y, 1.0f, OVERLAY_WHITE);
}

static void DrawMemory(float screenWidth, float screenHeight, Font_s *font)
{
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&memory, sizeof(memory)))
        return;
    const auto megabytes = [](size_t bytes) { return (double)bytes / (1024.0 * 1024.0); };
    const float lineHeight = (float)R_TextHeight(font) * 1.1f;
    float y = screenHeight * 0.5f;
    DrawRight(FormatOverlay("working: %.1f MB", megabytes(memory.WorkingSetSize)), font, screenWidth, y, 1.0f, OVERLAY_WHITE);
    y += lineHeight;
    DrawRight(FormatOverlay("private: %.1f MB", megabytes(memory.PrivateUsage)), font, screenWidth, y, 1.0f, OVERLAY_WHITE);
    y += lineHeight;
    DrawRight(FormatOverlay("peak: %.1f MB", megabytes(memory.PeakWorkingSetSize)), font, screenWidth, y, 1.0f, OVERLAY_WHITE);
}

static void WatchOverlayBool(const char *name, bool *value, uint32_t flags, const char *description)
{
    base::DvarDef def;
    def.name = name;
    def.type = base::DvarType::Bool;
    def.flags = flags;
    def.description = description;
    base::Dvar_Watch(def, [value](const base::DvarValue &current) { *value = current.enabled; });
}

static void WatchOverlayFloat(const char *name, float *value, const char *description)
{
    base::DvarDef def;
    def.name = name;
    def.type = base::DvarType::Float;
    def.reset.vector[0] = *value;
    def.floatMin = -1024.0f;
    def.floatMax = 1024.0f;
    def.flags = 0x1; // archived
    def.description = description;
    base::Dvar_Watch(def, [value](const base::DvarValue &current) { *value = current.vector[0]; });
}

void CL_InitOverlay()
{
    WatchOverlayBool("cg_drawWatermark", &s_overlay.drawWatermark, 0x1, "Draw the name of the project");
    WatchOverlayBool("cg_drawVersion", &s_overlay.drawVersion, 0x1, "Draw the version of the game");
    WatchOverlayBool("cg_drawOrigin", &s_overlay.drawOrigin, 0x0, "Draw the place and speed of the player");
    base::DvarDef memInfoDef;
    memInfoDef.name = "cg_drawMemInfo";
    memInfoDef.type = base::DvarType::Int;
    memInfoDef.reset.integer = 0;
    memInfoDef.intMin = 0;
    memInfoDef.intMax = 3;
    memInfoDef.flags = 0x1;
    memInfoDef.description = "Draw how much memory the game uses";
    base::Dvar_Watch(memInfoDef, [](const base::DvarValue &current) { s_overlay.drawMemInfo = current.integer; });
    WatchOverlayFloat("cg_drawVersionX", &s_overlay.versionX, "Distance of the version from the left");
    WatchOverlayFloat("cg_drawVersionY", &s_overlay.versionY, "Distance of the version from the bottom");
}

void CL_DrawOverlay()
{
    AddFrameTime();
    const bool inGame = CL_GetConnectionState() == CA_ACTIVE;
    if (inGame)
    {
        const float y = cgv.cg_drawFPS.integer ? DrawFps() : CornerTop();
        if (cgv.cg_drawSnapshot.enabled)
            DrawSnapshotInfo(y);
    }

    int32_t width, height;
    R_GetDisplaySize(&width, &height);
    if (s_overlay.drawWatermark)
        DrawWatermark((float)width);
    if (!s_overlay.drawVersion && !s_overlay.drawOrigin && !s_overlay.drawMemInfo)
        return;
    Font_s *const font = R_RegisterFont("fonts/consolefont");
    if (!font)
        return;
    if (s_overlay.drawVersion)
        DrawVersion((float)height, font);
    if (s_overlay.drawOrigin && inGame)
        DrawOrigin((float)width, font);
    if (s_overlay.drawMemInfo)
        DrawMemory((float)width, (float)height, font);
}

} // namespace qos
