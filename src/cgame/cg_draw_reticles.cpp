// The crosshair and the picture of a scope.

#include "cg_dvars.h"
#include "cg_import.h"
#include "cg_local.h"
#include "cg_math.h"

#include <algorithm>
#include <cstring>

namespace qos
{

using namespace bg_math;

constexpr int32_t PLACE_CENTER = 2; // both ways: 0 is the middle of the screen
constexpr int32_t AIM_COVER_MODES = COVER_MODE_MOVE_AIM | COVER_MODE_AIM | COVER_MODE_AIM_AROUND_CORNER
    | COVER_MODE_AIM_LOW_COVER; // 0x740
constexpr uint32_t COVER_AIM_SIDE = 0x10000000; // my name
// playerState_t::weapFlags: what is under the crosshair. My names.
constexpr uint32_t PWF_AIMS_AT_FRIEND = 0x808;
constexpr uint32_t PWF_AIMS_AT_ENEMY = 0x410;

static bool s_scopeMovie;       // jb_mp_s: 0x106CBCC2
static int32_t s_missedFrames;  // jb_mp_s: 0x12B2C370; since an enemy was under the crosshair, 6 is the end

static const float s_white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

// jb_mp_s: 0x1040E7B0
static void SetScopeMovie(bool on)
{
    if (s_scopeMovie == on)
        return;
    s_scopeMovie = on;
    cgi.showScopeMovie(on);
}

// jb_mp_s: 0x102A8ED0
bool CG_ShouldDrawHud()
{
    return cg.drawHud && (cgv.cl_hudDrawsBehindUI.enabled || !cgi.isHudBehindMenu());
}

// ---- scopes ----

// The picture is a quarter of the scope or, when it is large, the whole. The rest of the screen gets its last pixels.
// centerX and centerY: where the weapon points, from the middle of the screen. jb_mp_s: 0x1027E290, 0x1027DED0
static void CG_DrawScopeOverlay(const WeaponDef *weapDef, float centerX, float centerY, const float *color)
{
    Material *const material = weapDef->overlayMaterial;
    if (!material)
        return;
    const float width = weapDef->overlayWidth;
    const float height = weapDef->overlayHeight;
    const auto draw = [&](float x, float y, float s0, float t0, float s1, float t1) {
        float w = width, h = height;
        cgi.applyRect(&x, &y, &w, &h, PLACE_CENTER, PLACE_CENTER);
        cgi.drawStretchPicST(x, y, w, h, s0, t0, s1, t1, color, material);
    };
    float left, top, w = width, h = height, scale = 1.0f;
    if (width > 320.0f || height > 240.0f)
    {
        left = (float)(centerX - 0.5 * width);
        top = (float)(centerY - height * 0.5);
        draw(left, top, 0.0f, 0.0f, 1.0f, 1.0f);
    }
    else
    {
        left = centerX - width;
        top = centerY - height;
        scale = 2.0f;
        draw(left, top, 0.0f, 0.0f, 1.0f, 1.0f);
        draw(centerX, top, 1.0f, 0.0f, 0.0f, 1.0f);
        draw(left, centerY, 0.0f, 1.0f, 1.0f, 0.0f);
        draw(centerX, centerY, 1.0f, 1.0f, 0.0f, 0.0f);
    }
    cgi.applyRect(&left, &top, &w, &h, PLACE_CENTER, PLACE_CENTER);
    const float right = w * scale + left;
    const float bottom = h * scale + top;
    int32_t displayWidth, displayHeight;
    float aspect;
    cgi.getDisplay(&displayWidth, &displayHeight, &aspect);
    const float screenWidth = (float)displayWidth, screenHeight = (float)displayHeight;
    if (left > 0.0f)
        cgi.drawStretchPicST(0.0f, 0.0f, left, screenHeight, 0.0f, 0.0f, 0.0f, 1.0f, color, material);
    if (screenWidth > right)
        cgi.drawStretchPicST(right, 0.0f, screenWidth - right, screenHeight, 0.0f, 0.0f, 0.0f, 1.0f, color, material);
    if (top > 0.0f)
        cgi.drawStretchPicST(left, 0.0f, right - left, top, 0.0f, 0.0f, 1.0f, 0.0f, color, material);
    if (screenHeight > bottom)
        cgi.drawStretchPicST(left, bottom, right - left, screenHeight - bottom, 0.0f, 0.0f, 1.0f, 0.0f, color, material);
}

// The snapshot's player looks through a scope that is a movie.
static bool UsesScopeMovie()
{
    return cg.snap && (int32_t)cg.snap->ps.fWeaponPosFrac && cgi.usesSniperScope(&cg.snap->ps);
}

static bool IsM32(const WeaponDef *weapDef)
{
    return std::strstr(weapDef->szInternalName, "m32") != nullptr;
}

// Returns how much of the crosshair is to be seen. jb_mp_s: 0x1027E670
static float CG_DrawWeapReticle()
{
    const playerState_t &ps = cg.predictedPlayerState;
    const WeaponDef *const weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(&ps));
    const uint32_t cover = ps.coverState.flags;
    float zoomFrac;
    const bool zoomed = CG_GetWeaponZoomFrac(&zoomFrac)
        && (!(cover & COVER_IN_COVER)
            || (cover & AIM_COVER_MODES && !(cover & COVER_AIM_SIDE) && !(ps.coverState.layerFlags & 8))
            || (cover & 0x8000800) == 0x8000800);
    float alpha;
    if (ps.fWeaponPosFrac <= 0.0f || ps.fWeaponPosFrac >= 1.0f)
    {
        if (!zoomed)
        {
            alpha = 1.0f;
            SetScopeMovie(false);
        }
        else
        {
            const float color[4] = { 1.0f, 1.0f, 1.0f, zoomFrac };
            if (!cg.snap || cg.snap->ps.pm_type != PM_UNKNOWN_7)
            {
                if (weapDef->overlayMaterial && !_stricmp(*(const char *const *)weapDef->overlayMaterial, "$default"))
                {
                    if (UsesScopeMovie())
                        SetScopeMovie(true);
                }
                else
                {
                    float x, y;
                    CG_CalcCrosshairPosition(&x, &y);
                    CG_DrawScopeOverlay(weapDef, x, y, color);
                }
            }
            alpha = (float)(1.0 - zoomFrac);
        }
    }
    else if (zoomed || zoomFrac != 0.0f || !CG_CustomCameraActive())
    {
        if (UsesScopeMovie())
        {
            alpha = 0.0f;
            SetScopeMovie(false);
        }
        else
        {
            alpha = 1.0f;
        }
    }
    else
    {
        float x, y;
        CG_CalcCrosshairPosition(&x, &y);
        if (!cg.snap || cg.snap->ps.pm_type != PM_UNKNOWN_7)
            CG_DrawScopeOverlay(weapDef, x, y, s_white);
        alpha = (float)(1.0 - zoomFrac);
    }
    return IsM32(weapDef) ? 1.0f : alpha;
}

// ---- the crosshair ----

// jb_mp_s: 0x1027D5D0
static void CG_CalcCrosshairColor(float alpha, float *color)
{
    const playerState_t &ps = cg.predictedPlayerState;
    s_missedFrames = std::min(s_missedFrames, 6);
    Vec3Set(color, 1.0f, 1.0f, 1.0f);
    if (cgi.getWeaponDef(ps.weapon)->crosshairColorChange)
    {
        if (ps.weapFlags & PWF_AIMS_AT_FRIEND)
        {
            Vec3Set(color, 0.25f, 1.0f, 0.25f);
        }
        else if (ps.weapFlags & PWF_AIMS_AT_ENEMY && cgs.unknown_298 && cgv.cg_crosshairEnemyColor.enabled)
        {
            Vec3Set(color, 1.0f, 0.25f, 0.25f);
            s_missedFrames = 0;
        }
        else if (s_missedFrames <= 5)
        {
            Vec3Set(color, 1.0f, 0.25f, 0.25f);
            ++s_missedFrames;
        }
    }
    color[3] = cgv.cg_crosshairAlpha.value * alpha;
}

// jb_mp_s: 0x1027D4F0
static void CG_CalcReticleColor(float alpha, float *color)
{
    const playerState_t &ps = cg.predictedPlayerState;
    color[3] = std::max((float)((1.0 - ps.aimSpreadScale / 255.0) * (cgv.cg_crosshairAlpha.value * alpha)),
        cgv.cg_crosshairAlphaMin.value);
    if (ps.weapFlags & 0x610 && cgv.cg_crosshairEnemyColor.enabled)
        Vec3Set(color, 1.0f, 0.0f, 0.0f);
    else if (ps.weapFlags & PWF_AIMS_AT_FRIEND)
        Vec3Set(color, 0.0f, 1.0f, 0.0f);
    else
        Vec3Set(color, 1.0f, 1.0f, 1.0f);
}

// How far the weapon points away from the middle of the screen. jb_mp_s: 0x1027D7D0
void CG_CalcCrosshairPosition(float *x, float *y)
{
    const float angles[3] = { cg.gunPitch, cg.gunYaw, 0.0f };
    float forward[3];
    AngleVectors(angles, forward, nullptr, nullptr);
    const refdef_t &refdef = cg.refdef;
    const float distance = Vec3Dot(refdef.viewaxis[0], forward);
    *x = *y = 0.0f;
    if (distance <= 0.0f || refdef.tanHalfFovX <= 0.0f)
        return;
    *x = (float)((double)Vec3Dot(refdef.viewaxis[1], forward) / ((double)refdef.tanHalfFovX * distance) * -320.0);
    *y = (float)((double)Vec3Dot(refdef.viewaxis[2], forward) / ((double)refdef.tanHalfFovY * distance) * -240.0);
}

// Goes up to where the sight will be and gets smaller. jb_mp_s: 0x1027DB10
static void CG_TransitionToAds(const WeaponDef *weapDef, float adsFrac, float *scale, float *y)
{
    const float time = cg.playerEntity.bPositionToADS ? weapDef->fAdsCrosshairInFrac : weapDef->fAdsCrosshairOutFrac;
    const float left = (float)(adsFrac - (1.0 - time));
    if (left <= 0.0f)
        return;
    const float frac = left / time;
    *scale = (float)(1.0 - frac * 0.5);
    *y = (float)((double)std::tan((float)(weapDef->fAdsAimPitch * DEG_TO_RAD)) * (frac * 240.0 / cg.refdef.tanHalfFovY));
    if (IsM32(weapDef))
        *scale = 1.0f;
}

// How far the lines are from the middle for the spread of the weapon. jb_mp_s: 0x1027D9F0
static void CG_CalcReticleSpread(const WeaponDef *weapDef, const float *size, float scale, float *offset)
{
    const playerState_t &ps = cg.predictedPlayerState;
    float minSpread, maxSpread;
    cgi.getSpreadForWeapon(&ps, weapDef, &minSpread, &maxSpread);
    const float spread = (float)((((double)maxSpread - minSpread) * (ps.aimSpreadScale / 255.0) + minSpread) * scale);
    const double height = (double)std::tan((float)(spread * DEG_TO_RAD)) * 240.0;
    const float pixels = (float)(ps.coverState.flags & COVER_IN_COVER ? height / 0.6000000238418579
                                                                      : height / cg.refdef.tanHalfFovY);
    const float distance = std::max(pixels, (float)weapDef->iReticleMinOfs);
    offset[0] = (float)((double)distance - (double)size[0] * weapDef->fHipReticleSidePos);
    offset[1] = (float)((double)distance - (double)size[1] * weapDef->fHipReticleSidePos);
}

// For cg_drawSpreadDebug. jb_mp_s: 0x1027DCD0
static void CG_DrawSpreadCircle(const WeaponDef *weapDef)
{
    if (!cgMedia.spreadDebugCircle)
        return;
    float color[4], offset[2];
    CG_CalcReticleColor(0.005f, color);
    if (color[3] < 0.0099999998f)
        return;
    color[3] = 0.005f;
    const float none[2] = {};
    CG_CalcReticleSpread(weapDef, none, 1.0f, offset);
    const float width = offset[0] + 10.0f, height = offset[1] + 10.0f;
    cgi.drawRotatedPic(-width * 0.5f, -height * 0.5f, width, height, PLACE_CENTER, PLACE_CENTER, 0.0f, color,
        cgMedia.spreadDebugCircle);
}

// jb_mp_s: 0x1027E090
static void CG_DrawReticleCenter(const WeaponDef *weapDef, const float *color, float x, float y, float scale)
{
    if (cgv.cg_drawGun.enabled || scale >= 1.0f || !weapDef->reticleCenter)
        return;
    const float size = (float)((float)(weapDef->iReticleCenterSize * (1.5 - scale)) * 2.0);
    cgi.drawPic(x - size * 0.5f, y - size * 0.5f, size, size, PLACE_CENTER, PLACE_CENTER, color, weapDef->reticleCenter);
}

// The four lines. jb_mp_s: 0x1027E900
static void CG_DrawReticleSides(const WeaponDef *weapDef, float centerX, float centerY, float scale)
{
    Material *const material = weapDef->reticleSide;
    if (!material || weapDef->weapClass == WEAPCLASS_UNARMED)
        return;
    const float alpha = CG_DrawWeapReticle(); // a second time, as in the DLL
    const uint32_t cover = cg.predictedPlayerState.coverState.flags;
    if (cover & COVER_IN_COVER && cover & COVER_AIM_SIDE)
        return;
    float color[4], offset[2];
    CG_CalcReticleColor(alpha, color);
    if (color[3] < 0.0099999998f)
        return;
    const float size = (float)weapDef->iReticleSideSize * scale;
    const float sizes[2] = { size, size };
    CG_CalcReticleSpread(weapDef, sizes, scale, offset);
    const float shift = size * 0.125f; // the line is not in the middle of its picture
    const auto draw = [&](float x, float y, float angle) {
        cgi.drawRotatedPic(x, y, size, size, PLACE_CENTER, PLACE_CENTER, angle, color, material);
    };
    const float left = centerX - size * 0.5f;
    const float top = centerY - size * 0.5f;
    draw(left, centerY - size - offset[1] - shift, 0.0f);
    draw(offset[0] + centerX, top, 90.0f);
    draw(left - shift, offset[1] + centerY, 180.0f);
    draw(centerX - size - offset[0] - shift, top - shift, 270.0f);
}

// jb_mp_s: 0x1027DE10
static void CG_DrawCoverCircle(float x, float y, float scale, const float *color)
{
    const float size = (float)((float)(scale * 0.5) * 64.0);
    cgi.drawPic(x - size * 0.5f, y - size * 0.5f, size, size, PLACE_CENTER, PLACE_CENTER, color, cgMedia.reticleCircle);
}

static bool HidesCrosshair(weaponstate_t state)
{
    return (state >= WEAPON_RAISING && state <= WEAPON_DROPPING_QUICK) || state == WEAPON_RELOADING
        || (state >= WEAPON_MELEE_WINDUP && state <= WEAPON_MELEE_END) || state == WEAPON_RAISING_SILENCER_ON
        || state == WEAPON_RAISING_SILENCER_OFF;
}

// jb_mp_s: 0x1027DC00
static bool CG_ShouldDrawCrosshair()
{
    const playerState_t &ps = cg.predictedPlayerState;
    if (!cgv.cg_drawCrosshair.enabled)
        return false;
    if (ps.coverState.flags & COVER_IN_COVER && !cgi.coverShowsReticle(&ps))
        return false;
    if (!cgi.coverCanFire(&ps) && !(ps.coverState.flags & COVER_MODE_AIM_AROUND_CORNER))
        return false;
    if (cgv.cl_paused.integer && cgv.cg_drawpaused.enabled)
        return false;
    return !HidesCrosshair(ps.weaponstate) && !CG_CustomCameraActive() && !(ps.pm_flags & PMF_TRAVERSING);
}

// ---- turrets ----

// jb_mp_s: 0x10294F80
static const WeaponDef *CG_GetTurretWeapon()
{
    const playerState_t &ps = cg.predictedPlayerState;
    if (!(ps.eFlags & EF_TURRET_ACTIVE) || !ps.viewlocked || ps.viewlocked_entNum == ENTITYNUM_NONE)
        return nullptr;
    const int32_t weapon = CG_GetEntity(ps.viewlocked_entNum)->nextState.weapon;
    return weapon ? cgi.getWeaponDef(weapon) : nullptr;
}

// jb_mp_s: 0x1027E180
static void CG_DrawTurretCrosshair()
{
    if (!cgv.cg_drawTurretCrosshair.enabled || (cgv.cl_paused.integer && cgv.cg_drawpaused.enabled))
        return;
    // playerState_t::viewlocked does not count here, as in the DLL
    const int32_t weapon = CG_GetEntity(cg.predictedPlayerState.viewlocked_entNum)->nextState.weapon;
    const WeaponDef *const weapDef = weapon ? cgi.getWeaponDef(weapon) : nullptr;
    if (!weapDef || !weapDef->reticleCenter || cgv.cg_crosshairAlpha.value < 0.0099999998f)
        return;
    float color[4];
    CG_CalcCrosshairColor(1.0f, color);
    const float size = (float)weapDef->iReticleCenterSize;
    cgi.drawPic(size * -0.5f, size * -0.5f, size, size, PLACE_CENTER, PLACE_CENTER, color, weapDef->reticleCenter);
}

// ---- all ----

// jb_mp_s: 0x1027EBC0
void CG_DrawCrosshair()
{
    const playerState_t &ps = cg.predictedPlayerState;
    const WeaponDef *const weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(&ps));
    if (cg.cameraEntity[0] || cg.cameraEntity[1] || cg.time < cg.inputBlockedUntil || ps.pm_type == PM_UNKNOWN_10)
        return;
    const bool inCover = ps.coverState.flags & COVER_IN_COVER;
    const float ads = ps.fWeaponPosFrac;
    if (cg.renderingThirdPerson && !inCover && !(weapDef->overlayMaterial && ads == 1.0f)
        && !cgv.cg_drawcenterdot.enabled && !cgv.cg_drawCrosshair.enabled)
    {
        SetScopeMovie(false);
        if (cgv.mike_view.value == 0.0f)
            return;
    }
    const bool drawHud = CG_ShouldDrawHud();
    if (ps.eFlags & EF_TURRET_ACTIVE)
    {
        const WeaponDef *const turret = CG_GetTurretWeapon();
        if (turret && turret->overlayMaterial)
            CG_DrawScopeOverlay(turret, 0.0f, 0.0f, s_white);
        else if (!CG_IsFlashbanged() && drawHud && ps.viewlocked_entNum != ENTITYNUM_NONE)
            CG_DrawTurretCrosshair();
        return;
    }
    if (ps.pm_flags & PMF_TIME_KNOCKBACK || weapDef->weapClass == WEAPCLASS_PHONE
        || weapDef->weapClass == WEAPCLASS_TASER)
        return;
    const float alpha = CG_DrawWeapReticle();
    if (CG_IsFlashbanged() || !drawHud)
        return;
    float color[4];
    CG_CalcCrosshairColor(alpha, color);
    if (color[3] < 0.0099999998f)
        return;
    if (cgv.cg_drawSpreadDebug.enabled)
        CG_DrawSpreadCircle(weapDef);

    float x, y, scale = 1.0f, adsY = 0.0f;
    CG_CalcCrosshairPosition(&x, &y);
    if (ads != 0.0f && !inCover)
    {
        CG_TransitionToAds(weapDef, ads, &scale, &adsY);
        CG_DrawReticleCenter(weapDef, color, x, y, scale);
    }
    if (ads == 1.0f && !cgv.cg_drawGun.enabled)
        return;
    if (!cgv.cg_crosshairDynamic.enabled)
    {
        x = 0.0f;
        y = adsY;
    }
    if (ps.pm_type != PM_UNKNOWN_7 && !CG_CustomCameraActive() && !weapDef->bLaserSight && ps.weapon && inCover
        && ps.weaponstate != WEAPON_RELOADING && !(ps.coverState.flags & AIM_COVER_MODES))
    {
        color[3] = 0.5f;
        CG_DrawCoverCircle(x, y, scale, color);
    }
    if (CG_ShouldDrawCrosshair() && (inCover || ads != 1.0f || IsM32(weapDef)))
        CG_DrawReticleSides(weapDef, x, y, scale);
}

} // namespace qos
