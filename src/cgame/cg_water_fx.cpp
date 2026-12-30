// What a player does to the water he wades in: a splash when he gets in, rings around him and drops at his feet.
// The effects come from the server (the config strings from CS_CUSTOM_IMPACTS). No stock map names any, so of all this
// only the sound of the splash is heard.

#include "cg_local.h"
#include "cg_math.h"

#include "EffectsCore/fx_system.h"
#include "physics/phys_main.h"
#include "qcommon/cm_public.h"
#include "qcommon/cm_surfaceflags.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace qos
{

using namespace bg_math;

constexpr int32_t MAX_WATER_PLAYERS = 32;
constexpr float NO_WATER = 1000000.0f; // the height before the first frame in the water
constexpr float NO_GROUND = -1000000.0f;

enum waterEffect_t : int32_t // indices of customEffects
{
    WATERFX_SPLASH = 0,
    WATERFX_FOOT = 1,
    WATERFX_STANDING = 2,
    WATERFX_WADING = 3,
};

struct cgWaterPlayer_t
{
    int32_t entnum = ENTITYNUM_NONE;
    int32_t time = 0;
    float ground[3]{ 0.0f, 0.0f, NO_GROUND };
    float lastGround[3]{ 0.0f, 0.0f, NO_GROUND };
    float surface[3]{ 0.0f, 0.0f, NO_WATER };
    float lastSurface[3]{ 0.0f, 0.0f, NO_WATER };
    bool isStanding = false;
    FxEffect *effect = nullptr; // the rings
};
static cgWaterPlayer_t s_waterPlayers[MAX_WATER_PLAYERS]; // 0x12B26690

static int32_t ReferenceCount(const FxEffect *effect)
{
    return (int32_t)(effect->status & FX_STATUS_REF_COUNT_MASK);
}

static void ReleaseEffect(cgWaterPlayer_t *player)
{
    if (player->effect && ReferenceCount(player->effect))
        FX_ThroughWithEffect(player->effect);
    player->effect = nullptr;
}

static void ForgetPlayer(cgWaterPlayer_t *player)
{
    ReleaseEffect(player);
    *player = {};
}

// Up, and turned by chance.
static void GetEffectAxis(float (*axis)[3])
{
    Vec3Set(axis[0], 0.0f, 0.0f, 1.0f);
    CG_RandomRightAndUp(axis);
}

// jb_mp_s: 0x101A8F10
static cgWaterPlayer_t *FindPlayer(int32_t entnum)
{
    for (cgWaterPlayer_t &player : s_waterPlayers)
        if (player.entnum == entnum)
            return &player;
    return nullptr;
}

// jb_mp_s: 0x101A9040
static void KeepPlayer(const centity_t *cent, const float *surface, const float *ground)
{
    cgWaterPlayer_t *player = FindPlayer(cent->nextState.number);
    if (player)
    {
        Vec3Copy(player->surface, player->lastSurface);
        Vec3Copy(surface, player->surface);
        Vec3Copy(player->ground, player->lastGround);
        Vec3Copy(ground, player->ground);
        player->time = cg.time;
        return;
    }
    player = FindPlayer(ENTITYNUM_NONE);
    if (!player)
    {
        // Instead of the one who is least deep in the water
        float depth = surface[2] - cent->pose.origin[2];
        for (cgWaterPlayer_t &other : s_waterPlayers)
        {
            const float otherDepth = other.surface[2] - CG_GetEntity(other.entnum)->pose.origin[2];
            if (depth > otherDepth)
            {
                depth = otherDepth;
                player = &other;
            }
        }
        if (!player)
            return;
    }
    ForgetPlayer(player);
    player->entnum = cent->nextState.number;
    player->time = cg.time;
    Vec3Copy(surface, player->surface);
    Vec3Set(player->lastSurface, surface[0], surface[1], NO_WATER);
    Vec3Copy(ground, player->ground);
    Vec3Copy(ground, player->lastGround);
}

// jb_mp_s: 0x101A9410
void CG_FindWaterAroundPlayer(const centity_t *cent)
{
    if (!cgv.cg_water_fx_enabled.enabled)
        return;
    const float *const origin = cent->pose.origin;
    const int32_t entnum = cent->nextState.number;
    const float above[3] = { origin[0], origin[1],
        (float)(cgv.cg_water_fx_character_height.value + 36.0 + origin[2]) };
    const float below[3] = { origin[0], origin[1], origin[2] - 36.0f };
    trace_t trace{};
    cgi.trace(&trace, above, vec3_origin, vec3_origin, below, entnum, CONTENTS_WATER);
    float height = above[2];
    if (!trace.allsolid && !trace.startsolid)
        height = trace.fraction >= 1.0f ? below[2] : (below[2] - above[2]) * trace.fraction + above[2];
    const float surface[3] = { origin[0], origin[1], std::max(height, origin[2]) };
    if (cgv.cg_water_fx_debug.enabled && cgi.addDebugLine)
    {
        static const float cyan[4] = { 0.0f, 1.0f, 1.0f, 1.0f };
        static const float blue[4] = { 0.0f, 0.4f, 1.0f, 1.0f };
        cgi.addDebugLine(above, below, cyan, true, 1);
        const float x0[3] = { surface[0] - 8.0f, surface[1], surface[2] };
        const float x1[3] = { surface[0] + 8.0f, surface[1], surface[2] };
        const float y0[3] = { surface[0], surface[1] - 8.0f, surface[2] };
        const float y1[3] = { surface[0], surface[1] + 8.0f, surface[2] };
        cgi.addDebugLine(x0, x1, blue, true, 1);
        cgi.addDebugLine(y0, y1, blue, true, 1);
    }
    if (surface[2] <= origin[2] || trace.fraction >= 1.0f)
    {
        if (cgWaterPlayer_t *player = FindPlayer(entnum))
            ForgetPlayer(player);
        return;
    }
    const float deep[3] = { surface[0], surface[1], surface[2] - 1000.0f };
    trace = {};
    cgi.trace(&trace, surface, vec3_origin, vec3_origin, deep, entnum, 0x811);
    float ground[3] = { surface[0], surface[1], surface[2] };
    if (!trace.allsolid && !trace.startsolid)
        ground[2] = trace.fraction >= 1.0f ? deep[2] : (deep[2] - surface[2]) * trace.fraction + surface[2];
    KeepPlayer(cent, surface, ground);
}

// jb_mp_s: 0x101A9C20, 0x101A9A70
void CG_WaterFxEvent(const centity_t *cent, int32_t event)
{
    if (cent->nextState.eType != ET_PLAYER || !cgv.cg_water_fx_enabled.enabled)
        return;
    const cgWaterPlayer_t *const player = FindPlayer(cent->nextState.number);
    if (!player || (event != EV_FOOTSTEP_SPRINT && event != EV_FOOTSTEP_RUN))
        return;
    const float depth = player->surface[2] - cent->pose.origin[2];
    if (depth <= 0.0f || player->surface[2] - player->ground[2] <= 0.0f)
        return;
    if (depth < cgv.cg_water_fx_character_depth_for_foot_splash.value
        || cgv.cg_water_fx_character_depth_for_wading.value <= depth)
        return;
    if (const FxEffectDef *const effect = cgMedia.customEffects[WATERFX_FOOT])
    {
        float axis[3][3];
        GetEffectAxis(axis);
        cgi.playOrientedEffect(effect, cg.oldTime, player->surface, axis);
    }
}

// jb_mp_s: 0x101A9B60
static void Splash(const cgWaterPlayer_t *player)
{
    const auto *const sound =
        (const snd_alias_list_t *)Phys_GetImpactAlias(SURF_TYPE_FLESH, SURF_TYPE_WATER); // 0x10554D9C, 0x10554DD0
    if (const FxEffectDef *const effect = cgMedia.customEffects[WATERFX_SPLASH])
    {
        float axis[3][3];
        GetEffectAxis(axis);
        cgi.playOrientedEffect(effect, cg.oldTime, player->surface, axis);
    }
    if (sound)
        cgi.playSound(ENTITYNUM_WORLD, player->surface, sound);
}

// The rings: others for one who stands than for one who walks. jb_mp_s: 0x101A97A0
static void UpdateRings(cgWaterPlayer_t *player)
{
    const float seconds = std::max((float)((float)(cg.time - cg.oldTime) * 0.001000000047497451), 0.001f);
    const float perSecond = 1.0f / seconds;
    const float depth = player->surface[2] - CG_GetEntity(player->entnum)->pose.origin[2];
    const bool wasStanding = player->isStanding;
    player->isStanding = true;
    if (cgv.cg_water_fx_character_height.value <= depth
        || depth < cgv.cg_water_fx_character_depth_for_wading.value)
    {
        ReleaseEffect(player);
        return;
    }
    const float velocity[2] = { (player->surface[0] - player->lastSurface[0]) * perSecond,
        (player->surface[1] - player->lastSurface[1]) * perSecond };
    if (Vec2Length(velocity) >= cgv.cg_water_fx_min_velocity_for_wading.value)
        player->isStanding = false;
    // One reference is that of this table: the effect itself is over.
    if (player->effect && (wasStanding != player->isStanding || ReferenceCount(player->effect) <= 1))
        ReleaseEffect(player);
    if (!player->effect)
    {
        if (const FxEffectDef *const effect =
                cgMedia.customEffects[player->isStanding ? WATERFX_STANDING : WATERFX_WADING])
        {
            float axis[3][3];
            GetEffectAxis(axis);
            player->effect = cgi.spawnOrientedEffect(effect, cg.oldTime, player->surface, axis);
        }
    }
    if (player->effect && ReferenceCount(player->effect) != 1)
    {
        FX_LockEffect(player->effect);
        Vec3Copy(player->surface, player->effect->frameNow.origin);
        FX_UnlockEffect(player->effect);
    }
}

// jb_mp_s: 0x101A9CA0
void CG_UpdateWaterEffects()
{
    if (!cgv.cg_water_fx_enabled.enabled)
        return;
    for (cgWaterPlayer_t &player : s_waterPlayers)
    {
        if (player.entnum == ENTITYNUM_NONE)
            continue;
        const centity_t *const cent = CG_GetEntity(player.entnum);
        if (cent->nextState.eType != ET_PLAYER || player.surface[2] - cent->pose.origin[2] < 0.0f
            || (uint32_t)(cg.time - player.time) > 100)
        {
            ForgetPlayer(&player);
            continue;
        }
        if (player.lastSurface[2] == NO_WATER
            && player.surface[2] - player.ground[2] >= cgv.cg_water_fx_water_depth_for_splash.value)
        {
            Splash(&player);
        }
        UpdateRings(&player);
    }
}

// SUQOS: DEVIATION - the DLL keeps the table over a change of maps and gives effects back that are long gone
void CG_InitWaterEffects()
{
    for (cgWaterPlayer_t &player : s_waterPlayers)
        player = {};
}

} // namespace qos
