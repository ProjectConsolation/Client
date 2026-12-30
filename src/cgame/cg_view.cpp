// The place of the camera and the order of a frame. cgame_mp/cg_view_mp.cpp of the original.

#include "cg_local.h"
#include "cg_math.h"

#include "bgame/bg_dvars.h"
#include "qcommon/cm_public.h"
#include "xanim/dobj_management.h"

#include <cmath>
#include <cstring>

namespace qos
{

using namespace bg_math;

constexpr int32_t KEYCATCH_LOCATION_SELECTION = 8;
constexpr int32_t KEYCATCH_UI = 0x10;

// ---- field of view ----

// jb_mp_s: 0x1027D6D0
bool CG_GetWeaponZoomFrac(float *zoomFrac)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const WeaponDef *weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(ps));
    *zoomFrac = 0.0f;
    if ((!weapDef->overlayMaterial && !weapDef->overlayReticle) || ps->fWeaponPosFrac == 0.0f)
        return false;
    const uint32_t cover = ps->coverState.flags;
    if (cover & COVER_IN_COVER)
    {
        const bool aims = cover & (COVER_MODE_MOVE_AIM | COVER_MODE_AIM | COVER_MODE_AIM_AROUND_CORNER
            | COVER_MODE_AIM_LOW_COVER);
        if ((!aims || cover & 0x10000000 || ps->coverState.layerFlags & 8) && (cover & 0x8000800) != 0x8000800)
            return false;
    }
    if (ps->weapFlags & 0x10000)
        return false;
    const float zoomTime = cg.playerEntity.bPositionToADS ? weapDef->fAdsZoomInFrac : weapDef->fAdsZoomOutFrac;
    float frac = (float)(ps->fWeaponPosFrac - (1.0 - zoomTime));
    if (frac > 0.0f)
        frac /= zoomTime;
    *zoomFrac = frac;
    if (frac <= 0.0099999998f)
        return false;
    if (frac > 1.0f)
        *zoomFrac = 1.0f;
    return true;
}

// jb_mp_s: 0x10295490
bool CG_IsScoped()
{
    const playerState_t &ps = cg.predictedPlayerState;
    if (ps.eFlags & EF_TURRET_ACTIVE && ps.viewlocked && ps.viewlocked_entNum >= 0 && ps.viewlocked_entNum < MAX_GENTITIES)
    {
        const int32_t weapon = cg_entities[ps.viewlocked_entNum].nextState.weapon;
        if (weapon && cgi.getWeaponDef(weapon)->overlayMaterial)
            return true;
    }
    float zoomFrac;
    return CG_GetWeaponZoomFrac(&zoomFrac);
}

// jb_mp_s: 0x102A0380
float CG_GetViewFov(bool forCustomCamera)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const WeaponDef *weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(ps));
    const uint32_t cover = ps->coverState.flags;
    float fov = cgv.cg_fov.value;
    if (ps->pm_type == PM_INTERMISSION)
    {
        fov = 90.0f;
    }
    else if (weapDef->aimDownSight)
    {
        float posFrac = forCustomCamera || !CG_CustomCameraActive() ? ps->fWeaponPosFrac : 0.0f;
        if (cgi.coverUsesSniperScope(ps))
            posFrac = 0.0f;
        float zoomFov = weapDef->fAdsZoomFov < fov ? weapDef->fAdsZoomFov : fov;
        if (cgi.usesSniperScope(ps))
            zoomFov = (float)(65.0 - cg.adsFovFrac * 60.0);
        const float zoomTime = cg.playerEntity.bPositionToADS ? weapDef->fAdsZoomInFrac : weapDef->fAdsZoomOutFrac;
        if (posFrac == 1.0f)
        {
            fov = zoomFov;
        }
        else if (posFrac != 0.0f && posFrac - (1.0 - zoomTime) > 0.0)
        {
            const float zoomed = (float)((posFrac - (1.0 - zoomTime)) / zoomTime);
            fov = (float)(fov - ((double)fov - zoomFov) * zoomed);
        }
    }
    else if (cover & COVER_IN_COVER && !(cover & (COVER_MODE_EXIT_COVER | COVER_MODE_DASH_STOP)))
    {
        fov = LerpFloat(cgv.cover_view_ads_fov_non_aim.value, cgv.cover_view_non_ads_scope_fov.value,
            ps->coverState.adsFrac);
    }
    if (ps->eFlags & EF_TURRET_ACTIVE)
        fov = 55.0f;
    if (cover & COVER_IN_COVER && cover & (COVER_MODE_DASH | COVER_MODE_DASH_STOP))
        fov = cgi.coverDashFov(ps, fov);
    fov *= cgv.cg_fovScale.value;
    return fov < cgv.cg_fovMin.value ? cgv.cg_fovMin.value : fov;
}

// jb_mp_s: 0x102A0C70
static void CG_CalcFov()
{
    float fov = 0.0f;
    if (CG_CustomCameraActive())
        fov = CG_CustomCameraCalcFov(CG_GetViewFov(true));
    if (fov <= 0.0f)
        fov = CG_GetViewFov(false);
    cg.fov = fov;
    const float half = (float)std::tan(fov * 0.01745329238474369 * 0.5);
    cg.refdef.tanHalfFovY = (float)(half * 0.75);
    cg.refdef.tanHalfFovX = cgs.viewAspect * cg.refdef.tanHalfFovY;
    cg.zoomSensitivity = (float)(half / std::tan(cgv.cg_fov.value * 0.01745329238474369 * 0.5));
}

// ---- the places of the camera ----

// The six pictures of a cubemap. jb_mp_s: 0x102A0070
static void CG_CalcCubemapViewValues()
{
    refdef_t &rd = cg.refdef;
    rd.x = 0;
    rd.y = 0;
    rd.width = cg.cubemapSize + 2;
    rd.height = cg.cubemapSize + 2;
    rd.tanHalfFovX = rd.tanHalfFovY = (float)rd.width / (float)cg.cubemapSize;
    Vec3Copy(cg.predictedPlayerState.origin, rd.vieworg);
    rd.vieworg[2] += cg.predictedPlayerState.viewHeightCurrent;
    static const float axes[7][3][3] = {
        { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } },
        { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } },
        { { -1, 0, 0 }, { 0, -1, 0 }, { 0, 0, 1 } },
        { { 0, 1, 0 }, { -1, 0, 0 }, { 0, 0, 1 } },
        { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
        { { 0, 0, 1 }, { 0, 1, 0 }, { -1, 0, 0 } },
        { { 0, 0, -1 }, { 0, 1, 0 }, { 1, 0, 0 } },
    };
    std::memcpy(rd.viewaxis, axes[cg.cubemapShot], sizeof(rd.viewaxis));
}

// jb_mp_s: 0x102A02F0
static void CG_CalcVrect()
{
    cg.refdef.x = cgs.viewX;
    cg.refdef.y = cgs.viewY;
    cg.refdef.width = cgs.viewWidth;
    cg.refdef.height = cgs.viewHeight;
}

// The eyes in the snapshots, not in the prediction. All bones are relative to them. jb_mp_s: 0x1029FE40
void CG_SetupSnapshotView()
{
    float *offset = cg.refdef.viewOffset;
    Vec3Lerp(cg.snap->ps.origin, cg.nextSnap->ps.origin, cg.frameInterpolation, offset);
    offset[2] += cg.nextSnap->ps.viewHeightCurrent;
    cgi.clearSkeletons();
}

// SUQOS: DEVIATION - Client mod: pm_mantleFirstPerson and pm_climbFirstPerson.
static bool CG_IsFirstPersonTraversal()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    if (ps->pm_type >= PM_LASTSTAND || !(ps->pm_flags & PMF_TRAVERSING) || CG_GetThirdPersonMode() == CAMERA_CLASSIC)
        return false;
    switch (ps->travState.type)
    {
    case TRAV_MANTLE_40:
    case TRAV_MANTLE_44:
    case TRAV_MANTLE_56:
        return bgv.pm_mantleFirstPerson.enabled;
    case TRAV_LADDER:
    case TRAV_LEDGE:
    case TRAV_PIPE:
        return bgv.pm_climbFirstPerson.enabled;
    default:
        return false;
    }
}

// part: 0 the horizontal part of the amplitude dvars, 1 the vertical one
static float CG_GetBobAmplitude(const playerState_t *ps, float speed, float maxAmp, int32_t part)
{
    const CgDvar *dvar = &cgv.bg_bobAmplitudeStanding;
    if (ps->viewHeightTarget == 11)
        dvar = &cgv.bg_bobAmplitudeProne;
    else if (ps->viewHeightTarget == 40)
        dvar = &cgv.bg_bobAmplitudeDucked;
    else if (ps->pm_flags & PMF_SPRINTING)
        dvar = &cgv.bg_bobAmplitudeSprinting;
    else if (cgv.cg_viewPersBond.enabled)
        dvar = &cgv.bg_bobAmplitudeStandingPersBond;
    float amp = dvar->vector[part] * speed;
    // SUQOS: DEVIATION - Client mod: pm_airborneBobScale
    if (ps->groundEntityNum == ENTITYNUM_NONE && !(ps->pm_flags & PMF_TRAVERSING))
        amp *= bgv.pm_airborneBobScale.value;
    if (ps->fWeaponPosFrac != 0.0f)
        amp = (float)((1.0 - ps->fWeaponPosFrac) * amp);
    return amp > maxAmp ? maxAmp : amp;
}

// jb_mp_s: 0x102A06C0
static float CG_GetVerticalBobFactor(const playerState_t *ps, float cycle, float speed, float maxAmp)
{
    const float amp = CG_GetBobAmplitude(ps, speed, maxAmp, 1);
    const double second = std::sin(cycle * 4.0 + 1.570796370506287) * 0.2000000029802322;
    return (float)((std::sin(cycle * 2.0) + second) * 0.75 * amp);
}

// jb_mp_s: 0x102A05D0
static float CG_GetHorizontalBobFactor(const playerState_t *ps, float cycle, float speed, float maxAmp)
{
    return (float)(std::sin(cycle) * CG_GetBobAmplitude(ps, speed, maxAmp, 0));
}

// How fast the feet go. On a ladder the speed of climbing. jb_mp_s: 0x101DDD00
static float CG_GetMoveSpeed(const playerState_t *ps)
{
    if (!(ps->pm_flags & PMF_TRAVERSING))
        return Vec2Length(ps->velocity);
    return cg.time - ps->jumpTime >= 500 ? ps->velocity[2] : 0.0f;
}

// The script's spinIn: the camera comes around the player from his right and ends in his eyes. (in 0x102A1EE0)
static void CG_SpinIn(const float *right)
{
    float *vieworg = cg.refdef.vieworg;
    float *angles = cg.refdefViewAngles;
    const float done = (float)(1.0
        - (double)(cg.inputBlockedUntil - cg.time) / (double)(cg.inputBlockedUntil - cg.inputBlockedStart));
    const float angle = (float)(270.0 * std::pow(done, cgv.cg_spinin_accel.value));
    float dist = cgv.cg_spinin_distance.value;
    if (angle >= 180.0f)
        dist = (float)((1.0 - (angle - 180.0) / 90.0) * dist);
    const float radians = (float)(angle * 0.01745329238474369);
    float forward[3];
    AngleVectors(angles, forward, nullptr, nullptr);
    Vec3Mad(vieworg, (float)((double)dist * std::sin(radians)), forward, vieworg);
    Vec3Mad(vieworg, (float)((double)dist * std::cos(radians)), right, vieworg);
    angles[1] = (float)(angle + 90.0 + angles[1]);
    AnglesToAxis(angles, cg.refdef.viewaxis);
}

// Bob, landing, lean and the cameras of the script. jb_mp_s: 0x102A1EE0
static void CG_OffsetFirstPersonView()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const int32_t pmType = cg.nextSnap->ps.pm_type;
    if (pmType == PM_INTERMISSION || pmType >= PM_DEAD || ps->eFlags & EF_TURRET_ACTIVE)
        return;
    const WeaponDef *weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(ps));
    float *vieworg = cg.refdef.vieworg;
    float *angles = cg.refdefViewAngles;
    if (!cgv.cg_viewPersBond.enabled)
        vieworg[2] += ps->viewHeightCurrent;

    // The DLL reads the field at 0x484, whatever its name in the weapon files was.
    const float bobScale = (float)(weapDef->adsSwayMaxAngle * 0.25);
    float right[3];
    AngleVectors(angles, nullptr, right, nullptr);
    const float cycle = (float)(cg.fBobCycle * 0.5);
    const float vertical = CG_GetVerticalBobFactor(ps, cycle, cg.xyspeed, cgv.bg_bobMax.value) * bobScale;
    const float horizontal = CG_GetHorizontalBobFactor(ps, cycle, cg.xyspeed, cgv.bg_bobMax.value) * bobScale;
    const float standing = ClampFloat((float)((ps->viewHeightCurrent - 40.0) / 20.0), 0.0f, 1.0f);
    const float stanceScale = LerpFloat(cgv.bg_bobAngleScaleDucked.value, cgv.bg_bobAngleScaleStanding.value, standing);
    const float angleScale = LerpFloat(stanceScale, cgv.bg_bobAngleScaleSprinting.value, cg.playerEntity.sprintFrac);
    const float hipFrac = 1.0f - ps->fWeaponPosFrac;
    angles[0] += angleScale * vertical * hipFrac;
    angles[1] += angleScale * horizontal * hipFrac;

    // A landing pushes the view down in 150 ms and lets it up in 300.
    const float sinceLanding = (float)(cg.time - cg.landTime);
    if (sinceLanding > 0.0f && sinceLanding < 150.0f)
        vieworg[2] -= (float)(sinceLanding / 150.0 * cg.landChange * 0.1000000014901161);
    else if (sinceLanding >= 150.0f && sinceLanding < 450.0f)
        vieworg[2] -= (float)((1.0 - (sinceLanding - 150.0) / 300.0) * cg.landChange * 0.1000000014901161);
    cgi.addLeanToPosition(vieworg, angles[1], ps->leanf, 16.0f, 20.0f);
    if (vieworg[2] < ps->origin[2] + 8.0f)
        vieworg[2] = ps->origin[2] + 8.0f;

    if (cg.time < cg.inputBlockedUntil)
        CG_SpinIn(right);
    // The script's setCamera: the view of an entity.
    if (cg.cameraEntity[0])
    {
        const centity_t *camera = CG_GetEntity(cg.cameraEntity[0]);
        cgi.evaluateTrajectory(&camera->nextState.lerp.pos, cg.time, vieworg);
        cgi.evaluateTrajectory(&camera->nextState.lerp.apos, cg.time, angles);
        AnglesToAxis(angles, cg.refdef.viewaxis);
    }
    if (cg.cameraEntity[1])
        CG_Unported("the picture in the phone (setCamera with 1)", 0x102A2C8E);
}

// jb_mp_s: 0x102A0F80
static void ThirdPersonViewTrace(const float *start, const float *end, int32_t passEntity, float *result)
{
    static const float mins[3] = { -4.0f, -4.0f, -4.0f };
    static const float maxs[3] = { 4.0f, 4.0f, 4.0f };
    trace_t trace{};
    cgi.trace(&trace, start, mins, maxs, end, passEntity, 0x811);
    if (trace.fraction == 1.0f)
    {
        Vec3Copy(end, result);
        return;
    }
    // Something is in the way: a little higher there may be more room.
    float raised[3];
    Vec3Lerp(start, end, trace.fraction, raised);
    raised[2] = (float)((1.0 - trace.fraction) * 32.0 + raised[2]);
    trace = {};
    cgi.trace(&trace, start, mins, maxs, raised, passEntity, 0x811);
    Vec3Lerp(start, raised, trace.fraction, result);
}

// Behind the player: only without the body in the view, or dead. jb_mp_s: 0x102A11C0
static void CG_OffsetThirdPersonView()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    float *vieworg = cg.refdef.vieworg;
    float *angles = cg.refdefViewAngles;
    vieworg[2] += ps->viewHeightCurrent;
    float eyes[3];
    Vec3Copy(vieworg, eyes);
    if (ps->pm_type >= PM_DEAD)
        angles[1] = (float)ps->stats[STAT_DEAD_YAW];
    const float focusAngles[3] = { angles[0] > 45.0f ? 45.0f : angles[0], angles[1], 0.0f };
    float forward[3], focus[3];
    AngleVectors(focusAngles, forward, nullptr, nullptr);
    Vec3Mad(eyes, 512.0, forward, focus);
    angles[0] = (float)(angles[0] * 0.5);
    angles[1] -= cgv.cg_thirdPersonAngle.value;
    AngleVectors(angles, forward, nullptr, nullptr);
    float wanted[3] = { eyes[0], eyes[1], eyes[2] + 8.0f };
    Vec3Mad(wanted, -cgv.cg_thirdPersonRange.value, forward, wanted);
    ThirdPersonViewTrace(eyes, wanted, ps->clientNum, vieworg);
    float dir[3];
    Vec3Sub(focus, vieworg, dir);
    const float dist = std::fmax(Vec2Length(dir), 1.0f);
    angles[0] = (float)((float)std::atan2((double)dir[2], (double)dist) * -57.2957763671875);
    if (ps->pm_type >= PM_DEAD && ps->stats[STAT_UNKNOWN_2])
    {
        // unknown: the angle in stats[2] lifts the view of a dead player (0x102A1560)
        const float lift = (float)(ps->stats[STAT_UNKNOWN_2] * 0.01745329238474369);
        const float moved = std::sqrt(Vec3DistanceSq(vieworg, eyes));
        angles[0] = (float)(std::atan2(std::sin(lift) * 100.0, std::cos(lift) * 100.0 + moved) * 57.2957763671875
            * 0.5);
    }
}

// The player looks out of the tag of the turret. jb_mp_s: 0x102A3980
static void CG_CalcTurretViewValues()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    if (!(ps->eFlags & EF_TURRET_ACTIVE))
        return;
    const centity_t *turret = CG_GetEntity(ps->viewlocked_entNum);
    DObj_s *obj = CG_GetClientDObj(turret->nextState.number);
    if (!obj)
        return;
    if (!CG_DObjGetWorldTagPos(&turret->pose, obj, cgi.internString("tag_player"), cg.refdef.vieworg))
        CG_Error("Turret has no bone: tag_player");
    if (ps->viewlocked != 2 || cg.renderingThirdPerson)
        return;
    const WeaponDef *weapDef = cgi.getWeaponDef(turret->nextState.weapon);
    cg.refdefViewAngles[0] += weapDef->vertViewJitter * CG_CRandom();
    cg.refdefViewAngles[1] += weapDef->horizViewJitter * CG_CRandom();
}

// The camera goes into the head of the body. jb_mp_s: 0x102A3570
static void CG_PlaceViewInBody()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    Vec3Clear(cg.predictedEye);
    if (ps->pm_type == PM_SPECTATOR || ps->pm_type == PM_INTERMISSION || ps->pm_type >= PM_DEAD
        || ps->eFlags & EF_TURRET_ACTIVE)
    {
        return;
    }
    if (ps->coverState.flags & COVER_IN_COVER && !(ps->coverState.flags & COVER_MODE_EXIT_COVER))
        return;
    if (CG_IsFirstPersonTraversal())
    {
        if (cgv.cg_viewPersBond.enabled)
            cg.refdef.vieworg[2] += ps->viewHeightCurrent;
        return;
    }
    const uint32_t cameraTag = cgi.internString("tag_camera");
    const int32_t weapon = CG_GetViewmodelWeapon(ps);
    DObj_s *obj = weapon > 0 ? cg_weaponsArray[weapon].viewModelDObj : nullptr;
    const bool body = CG_GetThirdPersonMode() != 0;
    if (body)
    {
        DObj_s *bodyObj = CG_GetClientDObj(cg.predictedPlayerEntity.nextState.number);
        uint8_t boneIndex = 0xFE;
        if (bodyObj && DObjGetBoneIndex(bodyObj, cameraTag, &boneIndex))
            obj = bodyObj;
    }
    if (!obj)
        return;
    std::memcpy(cg.viewModelAxis, cg.refdef.viewaxis, sizeof(cg.refdef.viewaxis));
    Vec3Copy(cg.refdef.vieworg, cg.viewModelAxis[3]);
    CG_UpdateViewModelPose(obj);
    if (cgv.cg_viewPersBond.enabled && body)
    {
        cpose_t *pose = &cg.predictedPlayerEntity.pose;
        Vec3Copy(cg.refdef.vieworg, pose->origin);
        if (!CG_DObjGetWorldTagMatrix(pose, obj, cameraTag, cg.refdef.viewaxis, cg.refdef.vieworg))
            return;
        if (ps->pm_type != PM_UNKNOWN_7)
            AnglesToAxis(cg.bgs.clientinfo[ps->clientNum].playerAngles, cg.refdef.viewaxis);
        // On a pipe or ladder the camera glides back to see more. (The DLL also tests a byte for mantles, 0x12B2C35C,
        // that nothing sets.)
        const TraversalType type = ps->travState.type;
        const bool glides = ps->pm_flags & PMF_TRAVERSING && (type == TRAV_PIPE || type == TRAV_LADDER);
        const float step = (float)(cg.frametime * 0.1000000014901161);
        cg.traverseCameraDist = ClampFloat(cg.traverseCameraDist + (glides ? step : -step), 0.0f, 50.0f);
        Vec3Mad(cg.refdef.vieworg, -cg.traverseCameraDist, cg.refdef.viewaxis[0], cg.refdef.vieworg);
    }
    AxisToAngles(cg.refdef.viewaxis, cg.refdefViewAngles);
    if (cgv.cg_viewZeroRoll.enabled)
    {
        cg.refdefViewAngles[2] = 0.0f;
        AnglesToAxis(cg.refdefViewAngles, cg.refdef.viewaxis);
    }
    Vec3Copy(cg.refdef.vieworg, cg.predictedEye);
}

// SUQOS: DEVIATION - of the Client mod: lying and while getting up from there the eyes are as high as without the body.
static void CG_PlaceProneView()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    constexpr int32_t CROUCH_VIEW_HEIGHT = 40;
    const float height = ps->viewHeightCurrent;
    const bool isLow = ps->pm_flags & PMF_PRONE || (ps->viewHeightTarget == CROUCH_VIEW_HEIGHT && height < CROUCH_VIEW_HEIGHT);
    if (!isLow || ps->pm_type == PM_SPECTATOR || ps->pm_type == PM_INTERMISSION || ps->pm_type >= PM_DEAD
        || ps->eFlags & EF_TURRET_ACTIVE || ps->coverState.flags & COVER_IN_COVER || !(height >= 0.0f && height <= 60.0f))
    {
        return;
    }
    cg.refdef.vieworg[2] = ps->origin[2] + height;
    cg.predictedEye[2] = cg.refdef.vieworg[2];
}

// What part of the way to its new place the camera should make in a frame. (in 0x102A2F10)
static float CG_GetCameraLag()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const uint32_t cover = ps->coverState.flags;
    if (cg.coverExitFrames > 0 && !(cover & COVER_IN_COVER))
        return 0.0f; // 0x12B2C368, which nothing sets
    if (cgv.mike_view.value != 0.0f)
        return 0.5f;
    if (!(ps->pm_flags & PMF_TRAVERSING) && !(cover & COVER_IN_COVER))
        return CG_CustomCameraActive() ? cgv.cg_customCameraLagValue.value : 1.0f;
    if (cover & (COVER_MODE_MOVE | COVER_MODE_MOVE_AIM | COVER_MODE_AIM_LOW_COVER))
        return 0.6f;
    if (cover & (COVER_MODE_DASH | COVER_MODE_DASH_STOP))
        return 0.7f;
    if (cover & COVER_MODE_DASH_FINISH)
        return 0.1f;
    if (cover & (COVER_MODE_DASH_RECOVER | COVER_MODE_EXIT_COVER))
        return 0.0f; // 0x12B2C364 and 0x12B2C360, which nothing sets
    if (cover & COVER_MODE_CORNER_TRANS)
        return 1.0f;
    return 0.4f;
}

static float s_cameraLag = 1.0f; // 0x10559A54

// A test camera: mike_view 1 looks from the place in the cg_mikeView... dvars, not in cover. jb_mp_s: 0x102A1AD0
static void CG_ApplyMikeView()
{
    if (cgv.mike_view.value == 0.0f)
        return;
    if (cgv.mike_view_reset.value != 0.0f)
    {
        cgi.setDvar("cg_mikeViewPosX", "50");
        cgi.setDvar("cg_mikeViewPosY", "-15");
        cgi.setDvar("cg_mikeViewPosZ", "5");
        cgi.setDvar("mike_view_reset", "0");
    }
    const playerState_t *ps = &cg.predictedPlayerState;
    if (ps->coverState.flags & COVER_IN_COVER)
        return;
    float *vieworg = cg.refdef.vieworg;
    float *angles = cg.refdefViewAngles;
    angles[0] += cgv.cg_mikeViewAngY.value;
    angles[1] += cgv.cg_mikeViewAngZ.value;
    angles[2] += cgv.cg_mikeViewAngX.value;
    AnglesToAxis(angles, cg.refdef.viewaxis);
    Vec3Mad(ps->origin, -cgv.cg_mikeViewPosX.value, cg.refdef.viewaxis[0], vieworg);
    Vec3Mad(vieworg, cgv.cg_mikeViewPosY.value, cg.refdef.viewaxis[1], vieworg);
    Vec3Mad(vieworg, cgv.cg_mikeViewPosZ.value + ps->viewHeightCurrent, cg.refdef.viewaxis[2], vieworg);
    // The DLL also brings the three angle dvars into -180 to 180, which changes nothing that is seen.
}

// The camera may not go through walls, and glides. jb_mp_s: 0x102A2F10
static void CG_CollideAndLagView()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const centity_t *cent = &cg.predictedPlayerEntity;
    float *vieworg = cg.refdef.vieworg;
    const uint32_t cover = ps->coverState.flags;
    if (cover & (COVER_MODE_DASH | COVER_MODE_DASH_STOP))
    {
        const bool alongWall = cover & 0x80000000;
        Vec3Mad(vieworg, alongWall ? -36.0 : -30.0, cg.refdef.viewaxis[0], vieworg);
        Vec3Mad(vieworg, alongWall ? 0.0 : 5.0, cg.refdef.viewaxis[2], vieworg);
    }
    float start[3];
    Vec3Copy(ps->pm_type == PM_SPECTATOR ? ps->origin : cent->pose.origin, start);
    if (ps->pm_flags & PMF_TRAVERSING)
    {
        float axis[3][3];
        DObj_s *obj = CG_GetClientDObj(ps->clientNum);
        if (!obj || !CG_DObjGetWorldTagMatrix(&cent->pose, obj, cgi.internString("tag_eye"), axis, start))
            start[2] += 60.0f;
    }
    else if (ps->pm_type == PM_UNKNOWN_7)
    {
        start[2] += 60.0f;
    }
    else
    {
        start[2] = vieworg[2];
    }
    if (cgv.bg_customCameraCollision.enabled || !CG_CustomCameraActive())
    {
        static const float point[3]{};
        static const float mins[3] = { -3.0f, -3.0f, -3.0f };
        static const float maxs[3] = { 3.0f, 3.0f, 3.0f };
        trace_t trace{};
        float fraction;
        if (!(ps->pm_type & 7))
        {
            cgi.trace(&trace, start, point, point, vieworg, ps->clientNum, 0x2806811);
            fraction = trace.fraction;
        }
        else
        {
            cgi.trace(&trace, start, mins, maxs, vieworg, ps->clientNum, 0x806C31);
            fraction = trace.fraction;
            trace = {};
            cgi.trace(&trace, start, point, point, vieworg, ps->clientNum, 0x806C31);
            fraction = std::fmin(fraction, trace.fraction);
        }
        if (fraction != 1.0f)
            Vec3Lerp(start, vieworg, fraction, vieworg);
    }
    // The lag itself glides to a new value. The DLL does this only when 50 ms have passed since a time that nothing
    // sets, so it is always so, except in the first 50 ms of the program. jb_mp_s: 0x1029FFE0
    s_cameraLag = (float)((CG_GetCameraLag() - s_cameraLag) * 0.8999999761581421 + s_cameraLag);
    Vec3Lerp(cg.refdef.viewModelOrigin, vieworg, s_cameraLag, vieworg);
}

// jb_mp_s: 0x102A3D30
void CG_CalcViewValues(int32_t localClientNum)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    refdef_t &rd = cg.refdef;
    rd.zNear = 0.0f;
    rd.time = cg.time;
    rd.localClientNum = localClientNum;
    const float scriptBlur = ps->pm_type != PM_SPECTATOR ? CG_GetBlur() : 0.0f;
    const float hudBlur = cgi.getHudMenuBlur();
    const float menuBlur = cgi.keyCatchers() & KEYCATCH_UI ? cgi.getMenuBlur() : 0.0f;
    rd.blurRadius = (float)std::sqrt((double)scriptBlur * scriptBlur + (double)hudBlur * hudBlur
        + (double)menuBlur * menuBlur);
    CG_VisionSetApplyToRefdef();
    if (cg.cubemapShot != CUBEMAPSHOT_NONE)
    {
        CG_CalcCubemapViewValues();
        return;
    }
    CG_CalcVrect();
    if (ps->pm_type == PM_INTERMISSION)
    {
        Vec3Copy(ps->origin, rd.vieworg);
        Vec3Copy(ps->viewangles, cg.refdefViewAngles);
        AnglesToAxis(cg.refdefViewAngles, rd.viewaxis);
        CG_CalcFov();
        return;
    }
    const clientInfo_t *ci = &cg.bgs.clientinfo[ps->clientNum];
    if (ci->infoValid && ci->attachedVehEntNum != ENTITYNUM_NONE)
        CG_Unported("CalcViewValuesVehicle", 0x102A3CF0); // the view of a player on foot instead
    cg.fBobCycle = (float)((float)(uint8_t)ps->bobCycle / 255.0 * 3.141592741012573 * 2.0 + 6.283185482025146);
    cg.xyspeed = CG_GetMoveSpeed(ps);
    Vec3Copy(ps->origin, rd.vieworg);
    Vec3Copy(ps->viewangles, cg.refdefViewAngles);
    const float decay = cgv.cg_errordecay.value;
    if (!(ps->coverState.flags & COVER_IN_COVER) && decay > 0.0f)
    {
        const float f = (float)((decay - (float)(cg.time - cg.predictedErrorTime)) / decay);
        if (f > 0.0f && f < 1.0f)
            Vec3Mad(ps->origin, f, cg.predictedError, rd.vieworg);
        else
            cg.predictedErrorTime = 0;
    }
    CG_CalcTurretViewValues();
    const bool bond = cgv.cg_viewPersBond.enabled && CG_GetThirdPersonMode() != CAMERA_CLASSIC;
    if (!cg.renderingThirdPerson)
    {
        if (!bond || !CG_IsFirstPersonTraversal()) // else below
            CG_OffsetFirstPersonView();
    }
    else if (!bond || ps->pm_type >= PM_DEAD)
        CG_OffsetThirdPersonView();
    if (CG_GetThirdPersonMode() != CAMERA_CLASSIC)
        CG_PlaceViewInBody();
    if (bg_usesConsolation && bond)
        CG_PlaceProneView();
    CG_UpdateCoverCamera(localClientNum);
    cg.lastCoverFlags = ps->coverState.flags;
    cg.lastDucked = ps->pm_flags & PMF_DUCKED;
    if (bond)
        CG_OffsetFirstPersonView();
    if (CG_CustomCameraActive())
    {
        CG_CustomCameraCalcView(ps, rd.vieworg, cg.refdefViewAngles);
    }
    else
    {
        Vec3Copy(rd.vieworg, cg.playerCamera.origin);
        Vec3Copy(cg.refdefViewAngles, cg.playerCamera.angles);
    }
    CG_ShakeCamera();
    if (!CG_CustomCameraActive())
        CG_ApplyShellShockKick();
    CG_CalcFov();
    CG_ApplyMikeView();
    CG_CollideAndLagView();
    cgi.setCoverView(!(ps->coverState.flags & COVER_IN_COVER));
    AnglesToAxis(cg.refdefViewAngles, rd.viewaxis);
    std::memcpy(rd.viewModelAxis, rd.viewaxis, sizeof(rd.viewModelAxis));
    Vec3Copy(rd.vieworg, rd.viewModelOrigin);
    cg.viewMoved = Vec3DistanceSq(cg.predictedEye, rd.vieworg) >= 36.0f;
}

// jb_mp_s: 0x102A0320
static void CG_UpdateThirdPerson()
{
    cg.renderingThirdPerson = CG_GetThirdPersonMode() || cg.nextSnap->ps.pm_type >= PM_DEAD;
    const clientInfo_t *ci = &cg.bgs.clientinfo[cg.predictedPlayerState.clientNum];
    if (ci->attachedVehEntNum != ENTITYNUM_NONE && !ci->attachedVehSlotIndex)
        cg.renderingThirdPerson = 1;
    if (cg.nextSnap->ps.pm_type < PM_DEAD && CG_IsFirstPersonTraversal())
        cg.renderingThirdPerson = 0;
}

// jb_mp_s: 0x102A4350
void CG_InitView(int32_t localClientNum)
{
    cg.refdef.zNear = 1.0f;
    CG_UpdateThirdPerson();
    CG_SetupSnapshotView();
    CG_PredictPlayerState(localClientNum);
    CG_UpdateViewWeaponAnim(localClientNum);
    CG_CalcViewValues(localClientNum);
    cgi.setEffectsTime(cg.time);
    cgi.setEffectsCamera(&cg.refdef);
}

// ---- what goes on in a frame ----

// The kick of the weapon goes on and comes back, in steps of 5 ms. jb_mp_s: 0x102A0830
static void CG_KickAngles()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const int32_t weapon = CG_GetViewmodelWeapon(ps);
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    float centerSpeed = 2400.0f;
    if (weapon)
        centerSpeed = ps->fWeaponPosFrac <= 0.5f ? weapDef->fHipViewKickCenterSpeed : weapDef->fAdsViewKickCenterSpeed;
    for (int32_t msec = cg.frametime; msec > 0; msec -= 5)
    {
        const float dt = (float)((msec < 5 ? msec : 5) * 0.001000000047497451);
        for (int32_t i = 0; i < 3; ++i)
        {
            float &vel = cg.kickAVel[i];
            float &angle = cg.kickAngles[i];
            if (vel == 0.0f && angle == 0.0f)
                continue;
            // Against the angle. The first step of a kick, with the angle still at 0, keeps its speed.
            if (angle != 0.0f)
                vel += (angle > 0.0f ? -centerSpeed : centerSpeed) * dt;
            float change = vel * dt;
            if (angle * change < 0.0f)
                change = (float)(change * 0.05999999865889549);
            const float moved = angle + change;
            if (angle * moved < 0.0f || moved == 0.0f)
            {
                angle = 0.0f;
                vel = 0.0f;
                continue;
            }
            angle = moved;
            if (std::fabs(angle) > 10.0f)
            {
                angle = angle > 0.0f ? 10.0f : -10.0f;
                vel = 0.0f;
            }
        }
    }
}

// The fov of a scope follows its steps, with a sound. jb_mp_s: 0x102999E0
static void CG_UpdateScopeZoom()
{
    const playerState_t *ps = &cg.snap->ps;
    const WeaponDef *weapDef = cgi.getWeaponDef(ps->weapon);
    const int32_t zoomIndex = cg.predictedPlayerState.sniperZoomIndex;
    if (zoomIndex < 0 || zoomIndex >= WEAPON_SCOPE_ZOOM_COUNT)
        return;
    const float fov = weapDef->fScopeZoomFov[zoomIndex];
    if (fov == 0.0f)
        return;
    float sum = 0.0f;
    for (float step : weapDef->fScopeZoomFov)
        sum += step;
    const float target = (float)((65.0 - fov) / 60.0);
    const float maxStep = sum == fov ? 99999.898f : 0.05f; // a scope with one step is there at once
    float &frac = cg.adsFovFrac;
    if (frac == 0.0f)
        frac = target;
    const float diff = target - frac;
    if (diff > maxStep)
        frac = (float)(frac + 0.05000000074505806);
    else if (diff < -maxStep)
        frac = (float)(frac - 0.05000000074505806);
    else
        frac = target;
    frac = ClampFloat(frac, 0.0f, 1.0f);
    const int32_t nextIndex = cg.nextSnap->ps.sniperZoomIndex;
    if (ps->sniperZoomIndex != nextIndex)
    {
        cgi.playSound(cg.nextSnap->ps.clientNum, cg.nextSnap->ps.origin,
            nextIndex ? cgSounds.scopeZoomIn : cgSounds.scopeZoomOut);
    }
}

// The depth of field of a custom camera, and of the weapon for the next frame. jb_mp_s: 0x102A0A40
static void CG_UpdateDepthOfField()
{
    if (CG_CustomCameraActive())
        CG_CustomCameraCalcDof();
    cg.playerCamera.dof = cg.refdef.dof;
    const WeaponDef *weapDef = cgi.getWeaponDef((int32_t)cg.weaponSelect);
    cg.weaponDofActive = true;
    if (weapDef->weapClass == WEAPCLASS_PHONE)
    {
        cg.weaponDofBlur = 5.0f;
        cg.weaponDofStart = 4.0f;
        cg.weaponDofEnd = 4.0f;
        return;
    }
    const float ads = cg.predictedPlayerState.fWeaponPosFrac;
    cg.weaponDofBlur = ads * 5.0f;
    cg.weaponDofStart = ClampFloat(LerpFloat(weapDef->hipDofStart, weapDef->adsDofStart, ads), 4.0f, 100.0f);
    cg.weaponDofEnd = ClampFloat(LerpFloat(weapDef->hipDofEnd, weapDef->adsDofEnd, ads), 4.0f, 100.0f);
}

// The free height above the head. jb_mp_s: 0x102A0EB0
static void CG_UpdateHeightToCeiling()
{
    static const float mins[3] = { -15.0f, -15.0f, 0.0f };
    static const float maxs[3] = { 15.0f, 15.0f, 70.0f };
    const float *origin = cg.predictedPlayerState.origin;
    const float end[3] = { origin[0], origin[1], origin[2] + 1024.0f };
    trace_t trace{};
    cgi.trace(&trace, origin, mins, maxs, end, ENTITYNUM_NONE, 1);
    cg.heightToCeiling = trace.fraction < 1.0f ? (float)(1024.0 * trace.fraction) : 3.4028235e38f;
}

// A weapon that does not exist: takes the first one that the player has.
static void CG_CheckWeaponSelect()
{
    const uint32_t count = (uint32_t)CG_GetWeaponCount();
    if (cg.weaponSelect < count)
        return;
    CG_PrintWarning(CON_CHANNEL_PLAYERWEAP, "WARNING: Invalid weaponSelect setting %i (out of range 0 - %i)\n",
        cg.weaponSelect, count);
    cg.weaponSelect = 0;
    for (uint32_t i = 1; i < count && !cg.weaponSelect; ++i)
    {
        if (cg.predictedPlayerState.weapons[i >> 5] & 1u << (i & 31))
            cg.weaponSelect = i;
    }
}

// What the next user commands take from the view. jb_mp_s: 0x10285560
static void CG_SetUserCmdValues()
{
    CgUserCmdValues values{};
    values.weapon = cg.weaponSelect;
    values.offHandIndex = cg.equippedOffHand;
    values.sensitivity = cg.zoomSensitivity;
    if (cg.shellshock.sensitivity != 0.0f)
        values.sensitivity = cg.shellshock.sensitivity * cg.zoomSensitivity;
    values.extraButtons = cg.extraButtons;
    Vec3Add(cg.kickAngles, cg.offsetAngles, values.kickAngles);
    cg.extraButtons = 0;
    cgi.setUserCmdValues(values);
}

// jb_mp_s: 0x102A4400
bool CG_DrawActiveFrame(int32_t localClientNum, int32_t serverTime, DemoType demoType, CubemapShot cubemapShot,
    int32_t cubemapSize, int32_t renderScreen)
{
    cgi.beginFrame();
    cg.demoType = demoType;
    cg.cubemapShot = cubemapShot;
    cg.cubemapSize = cubemapSize;
    cg.renderScreen = renderScreen;
    cg.oldTime = cg.time;
    cg.frametime = serverTime - cg.time;
    cg.time = serverTime;
    cg.pendingFireEffect = nullptr;
    if (cg.frametime < 0)
    {
        // Back in time: the kill cam.
        cgi.rewindEffects(serverTime);
        cg.frametime = 0;
        cg.oldTime = cg.time;
    }
    CG_AddLagometerFrameInfo();
    cg.bgs.time = cg.time;
    cg.bgs.frametime = cg.frametime;
    if (cg.isLoading)
        return false;
    const CgBgsScope bgsScope;
    CG_ProcessSnapshots(localClientNum);
    if (!cg.renderScreen || !cg.nextSnap || cg.nextSnap->snapFlags & SNAPFLAG_NOT_ACTIVE)
        return false;

    CG_VisionSetsUpdate();
    // jb_mp_s: 0x1029FF60
    cgi.updateIK(cg.time, cg.predictedPlayerState.clientNum);
    for (int32_t i = 0; i < cg.nextSnap->numEntities; ++i)
    {
        const int32_t entnum = cg.nextSnap->entities[i].number;
        if (CG_GetClientDObj(entnum))
            cgi.updateIK(cg.time, entnum);
    }
    // 300 ms from walking to sprinting. jb_mp_s: 0x1029FD60
    const float sprintStep = (float)cg.frametime / 300.0f;
    const bool sprints = cg.predictedPlayerState.pm_flags & PMF_SPRINTING;
    cg.playerEntity.sprintFrac = ClampFloat(cg.playerEntity.sprintFrac + (sprints ? sprintStep : -sprintStep), 0.0f, 1.0f);
    CG_SetupSnapshotView();
    Vec3Copy(cg.refdef.viewOffset, cg.refdef.vieworg);
    cg.refdef.time = cg.time;
    cgi.setEffectsTime(cg.time);
    cgi.updateEffects(localClientNum);

    const playerState_t *snapPS = &cg.snap->ps;
    const bool serverShock = snapPS->shellshockIndex > 0 && snapPS->shellshockIndex <= CG_MAX_SHOCKS;
    cg.shellshock.parms = &cg_shellshockParms[serverShock ? snapPS->shellshockIndex : 0];
    cg.shellshock.startTime = serverShock ? snapPS->shellshockTime : cg.testShock.time;
    cg.shellshock.duration = serverShock ? snapPS->shellshockDuration : cg.testShock.duration;
    CG_UpdateShellShock(cg.shellshock.parms, cg.shellshock.startTime, cg.shellshock.duration);
    CG_UpdateThirdPerson();
    CG_UpdateEntInfo(localClientNum);
    cgi.clearAimTargets(localClientNum);
    cgi.processDynamicEntities(localClientNum);

    const int32_t catchers = cgi.keyCatchers();
    if (!cg.predictedPlayerState.locationSelectionInfo)
        cgi.setKeyCatchers(catchers & ~KEYCATCH_LOCATION_SELECTION);
    else if (!(catchers & KEYCATCH_LOCATION_SELECTION))
        cgi.setKeyCatchers(catchers | KEYCATCH_LOCATION_SELECTION);
    if (!cg.predictedPlayerState.locationSelectionInfo || !(catchers & KEYCATCH_LOCATION_SELECTION))
        cg.selectedLocation[0] = cg.selectedLocation[1] = 0.5f;
    if (cg.nextSnap->ps.otherFlags & 4)
    {
        CG_KickAngles();
    }
    else
    {
        Vec3Clear(cg.kickAVel);
        Vec3Clear(cg.kickAngles);
    }
    cgi.updateInput(localClientNum);
    CG_UpdateScopeZoom();
    CG_PredictPlayerState(localClientNum);
    const bool followsPlayer = CG_IsPlayerFollowed();
    if (followsPlayer)
        CG_CalcEntityLerpPositions(localClientNum, &cg.predictedPlayerEntity);
    CG_UpdateViewWeaponAnim(localClientNum);
    CG_UpdatePlayerAnimation(localClientNum, &cg.predictedPlayerEntity);
    CG_CalcViewValues(localClientNum);

    // What waited until the view is known.
    if (cg.pendingFireEffect)
        CG_PlayBoltedEffect(cg.pendingFireEffect, cg.predictedPlayerState.clientNum, cgi.internString("tag_weapon_right"));
    if (cg.pendingBrassEvents)
    {
        // The DLL skips the shell after each that it takes, so neighbours fall in two frames.
        uint32_t shells = 0;
        uint32_t left = cg.pendingBrassEvents;
        for (int32_t i = 0; i < 32 && 1u << i <= left; ++i)
        {
            if (left & 1u << i)
            {
                shells |= 1u << i;
                left &= ~(1u << i);
                ++i;
            }
        }
        cg.pendingBrassEvents = left;
        CG_EjectWeaponBrass(localClientNum, &cg.predictedPlayerEntity.nextState, EV_EJECT_BRASS, shells);
    }
    const bool hasTurret = CG_AddPacketEntities(localClientNum);
    cgi.setEffectsCamera(&cg.refdef);
    cgi.setListener(localClientNum, cg.nextSnap->ps.clientNum, cg.refdef.vieworg, cg.refdef.viewaxis);
    CG_AddViewWeapon(localClientNum);
    CG_UpdateTestFx();
    if (followsPlayer)
    {
        const int32_t clientNum = cg.nextSnap->ps.clientNum;
        if (DObj_s *obj = CG_GetClientDObj(clientNum))
        {
            DObjUpdateClientInfo(obj, (float)(cg.frametime * 0.001000000047497451), true);
            CG_ProcessClientNoteTracks(clientNum);
        }
        cg.predictedPlayerEntity.pose.info.player.tag[0] = 0xFE;
        CG_ProcessEntity(localClientNum, &cg.predictedPlayerEntity);
    }
    if (hasTurret)
        CG_ProcessEntity(localClientNum, CG_GetEntity(cg.predictedPlayerState.viewlocked_entNum));
    CG_UpdateHeightToCeiling();
    CG_UpdateWaterEffects();
    CG_AddLocalEntityTracerBeams();
    CG_AddAllPlayerSpriteDrawSurfs(localClientNum);
    CG_AddHudElemWaypoints();
    cgi.finishEffects(localClientNum);
    cgi.updateAimTargets(localClientNum, cg.refdef.tanHalfFovX, cg.refdef.tanHalfFovY);
    CG_UpdateDepthOfField();
    cgi.beginDraw2D();
    CG_DrawShellShockBlend();
    CG_CompassUpdateRadar();
    CG_Draw2D(localClientNum);
    CG_CheckWeaponSelect();
    CG_SetUserCmdValues();
    cgi.renderScene(&cg.refdef);
    return true;
}

} // namespace qos
