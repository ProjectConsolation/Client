// src/snd.cpp of the original: snd_draw3D

#include "snd_local.h"

#include <cmath>
#include <cstdio>

namespace qos
{

enum : int32_t
{
    DRAW_TARGETS = 1,
    DRAW_NAMES = 2,
    DRAW_VERBOSE = 3,
};

// The sound the player looks at most directly.
struct LookedAt
{
    int32_t channel = -1;
    float dot = -2.0f;
};

static float s_heights[1024]; // of the text drawn at an entity in this frame, below its place

static void DrawCross(const float *center, float size, const float *color)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        float start[3] = { center[0], center[1], center[2] };
        float end[3] = { center[0], center[1], center[2] };
        start[i] += size;
        end[i] -= size;
        g_sndHost.addDebugLine(start, end, color, 1);
    }
}

// jb_mp_s: 0x10401B80
static void DebugDrawWorldSound3D(int32_t channel, int32_t mode, LookedAt *lookedAt)
{
    static const float worldColor[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    static const float entityColor[4] = { 0.0f, 0.75f, 0.75f, 1.0f };
    static const float textColor[4] = { 1.0f, 1.0f, 1.0f, 0.75f };
    const snd_channel_info_t *chaninfo = &g_snd.chaninfo[channel];
    float org[3];
    SND_GetCurrent3DPosition(chaninfo->sndEnt, chaninfo->offset, org);
    const snd_listener &listener = g_snd.listeners[SND_GetListenerIndexNearestToOrigin(org)];
    const float delta[3] = { org[0] - listener.origin[0], org[1] - listener.origin[1], org[2] - listener.origin[2] };
    const float distance = sqrtf(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);
    float scale = distance >= 10.0f ? distance / 2000.0f * 3.5f : 0.05f;
    if (lookedAt)
    {
        const float dot = (listener.axis[0][0] * delta[0] + listener.axis[0][1] * delta[1] + listener.axis[0][2] * delta[2])
            / (distance > 0.0f ? distance : 1.0f);
        if (dot > lookedAt->dot)
        {
            lookedAt->channel = channel;
            lookedAt->dot = dot;
        }
    }
    float *height = &s_heights[(uint32_t)chaninfo->sndEnt % 1024];
    const float *color = worldColor;
    float place[3] = { org[0], org[1], org[2] };
    if (chaninfo->sndEnt != SND_ENTITY_WORLD)
    {
        color = entityColor;
        place[2] += (float)(int32_t)*height;
    }
    const auto drawText = [&](const char *text) { g_sndHost.addDebugString(place, textColor, scale, text, 1); };

    if (mode == DRAW_VERBOSE)
    {
        scale *= 0.85f;
        const float lineHeight = scale * 12.0f;
        const snd_alias_t *alias = chaninfo->alias0;
        char text[256];
        snprintf(text, sizeof(text), "Details: %s", alias->aliasName);
        if (*height == 0.0f)
            DrawCross(place, scale * 5.0f, color);
        drawText(text);
        place[2] -= lineHeight;
        snprintf(text, sizeof(text), "File: %s\\%s", alias->soundFile->dir, alias->soundFile->name);
        drawText(text);
        place[2] -= lineHeight;
        if (chaninfo->sndEnt == SND_ENTITY_WORLD)
            snprintf(text, sizeof(text), "Owner: World");
        else
            snprintf(text, sizeof(text), "Owner: entity #%i", chaninfo->sndEnt);
        drawText(text);
        place[2] -= lineHeight;
        snprintf(text, sizeof(text), "Distance: %.0f / %.0f", distance, alias->distMax);
        drawText(text);
        place[2] -= lineHeight;
        const int32_t time = g_snd.pausetime ? g_snd.pausetime : g_snd.time;
        snprintf(text, sizeof(text), "Time: %.3f", (float)(time - chaninfo->startTime) / 1000.0f);
        drawText(text);
    }
    else
    {
        if (mode == DRAW_NAMES)
            drawText(chaninfo->alias0->aliasName);
        if (*height == 0.0f)
            DrawCross(place, 5.0f, color);
    }
    *height = place[2] - scale * 1.25f * 12.0f - org[2];
}

// jb_mp_s: 0x10402640
void DebugDrawWorldSounds(int32_t mode)
{
    if (!mode || !g_sndHost.addDebugLine || !g_sndHost.addDebugString)
        return;
    for (float &height : s_heights)
        height = 0.0f;
    LookedAt lookedAt;
    for (int32_t i = SND_FIRST_3D_CHANNEL; i < SND_MAX_CHANNELS; ++i)
        if (!SND_IsChannelFree(i) && SND_IsAliasSpatialized(g_snd.chaninfo[i].alias0))
            DebugDrawWorldSound3D(i, mode, mode == DRAW_VERBOSE ? nullptr : &lookedAt);
    if (lookedAt.channel >= 0 && lookedAt.dot >= 0.93f)
        DebugDrawWorldSound3D(lookedAt.channel, DRAW_VERBOSE, nullptr);
}

} // namespace qos
