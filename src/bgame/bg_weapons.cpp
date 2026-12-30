// The weapon state machine: raising, dropping, firing, reloading, melee, grenades and aiming.

#include "bg_local.h"
#include "universal/snap_float.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

bool bg_phoneRaised;

// Bits of playerState_t::perks that this file reads. The names are from the descriptions of the dvars.
enum WeaponPerks : uint32_t
{
    PERK_FASTRELOAD = 0x200000,
    PERK_RATEOFFIRE = 0x400000,
    PERK_EXTRA_BREATH = 0x80000000,
};

// ---- small helpers ----

static const WeaponDef *CurrentWeaponDef(const playerState_t *ps)
{
    return BG_GetWeaponDef(ps->weapon);
}

static bool TestBit(const uint32_t *bits, int32_t index)
{
    return (bits[index >> 5] & (1u << (index & 31))) != 0;
}

static void SetBit(uint32_t *bits, int32_t index)
{
    bits[index >> 5] |= 1u << (index & 31);
}

static void ClearBit(uint32_t *bits, int32_t index)
{
    bits[index >> 5] &= ~(1u << (index & 31));
}

static bool HasText(const char *text)
{
    return text && *text;
}

static bool IsRaising(int32_t state)
{
    return state == WEAPON_RAISING || state == WEAPON_RAISING_ALTSWITCH || state == WEAPON_RAISING_SILENCER_ON ||
        state == WEAPON_RAISING_SILENCER_OFF;
}

static bool IsDropping(int32_t state)
{
    return state == WEAPON_DROPPING || state == WEAPON_DROPPING_QUICK;
}

static bool IsUsingNightVision(int32_t state)
{
    return state == WEAPON_NIGHTVISION_WEAR || state == WEAPON_NIGHTVISION_REMOVE;
}

// Hands busy with something that nothing else may interrupt.
static bool IsBusy(int32_t state)
{
    return IsRaising(state) || IsDropping(state) || BG_IsMeleeing(state) || BG_IsUsingOffhand(state) ||
        IsUsingNightVision(state);
}

// While prone, what the hands do stops the crawling.
static void OverrideProneMove(playerState_t *ps)
{
    if ((ps->pm_flags & PMF_PRONE) != 0)
        ps->pm_flags |= PMF_PRONEMOVE_OVERRIDDEN;
}

static bool IsSw500(const WeaponDef *weapDef)
{
    return !_stricmp(BG_GetPlayerAnimTypeName(weapDef->playerAnimType), "sw500");
}

// weapon may come from a client.
static bool IsPhone(int32_t weapon)
{
    return (uint32_t)weapon < (uint32_t)BG_GetNumWeapons() &&
        BG_GetWeaponDef(weapon)->weapClass == WEAPCLASS_PHONE;
}

static bool IsInCover(const playerState_t *ps)
{
    return (ps->coverState.flags & COVER_IN_COVER) != 0;
}

// jb_mp_s: 0x1021A280
static uint32_t PM_GetWeaponFireButton(int32_t weapon)
{
    const WeaponDef *const weapDef = BG_GetWeaponDef(weapon);
    return weapDef->weapType == WEAPTYPE_GRENADE && weapDef->hasDetonator ? BUTTON_ADS : BUTTON_ATTACK;
}

// ---- spread ----

// jb_mp_s: 0x1021BF40
void PM_AdjustAimSpreadScale(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    const bool inCover = IsInCover(ps);
    const bool inAir = ps->groundEntityNum == ENTITYNUM_NONE && ps->pm_type != PM_NORMAL_LINKED;
    const bool resetting = ps->spreadOverrideState == SPREAD_OVERRIDE_RESETTING;

    float decayRate = weapDef->fHipSpreadDecayRate;
    float overrideFrac = 1.0f;
    double decrease = 1.0;
    double increase = 0.0;
    if (decayRate != 0.0f)
    {
        const double spread = ps->spreadOverride;
        const auto fractionOf = [spread](float min, float max) {
            return (float)((spread - min) / ((double)max - min));
        };
        overrideFrac = fractionOf(weapDef->fHipSpreadStandMin, weapDef->hipSpreadStandMax);
        if (inAir)
        {
            decayRate = decayRate * 0.5f;
        }
        else if (inCover)
        {
            decayRate = (float)((double)weapDef->fHipSpreadCoverDecay * decayRate);
            overrideFrac = fractionOf(weapDef->fHipSpreadCoverMin, weapDef->hipSpreadCoverMax);
        }
        else if ((ps->eFlags & EF_CROUCHING) != 0)
        {
            decayRate = (float)((double)weapDef->fHipSpreadDuckedDecay * decayRate);
            overrideFrac = fractionOf(weapDef->fHipSpreadDuckedMin, weapDef->hipSpreadDuckedMax);
        }

        decrease = (double)pml->frametime * decayRate;
        if (resetting)
        {
            decrease /= overrideFrac;
        }
        else if (ps->fWeaponPosFrac != 1.0f || inCover)
        {
            float add = 0.0f;
            const float turnAdd = inCover ? weapDef->fHipSpreadCoverTurnAdd : weapDef->fHipSpreadTurnAdd;
            for (int32_t i = 0; i < 2 && turnAdd != 0.0f; ++i)
            {
                const float turned = AngleSubtract(ShortToAngle(pm->cmd.angles[i]),
                    ShortToAngle(pm->oldcmd.angles[i]));
                add = (float)(std::fabs(turned) * 0.009999999776482582 * turnAdd / pml->frametime + add);
            }
            const float moveAdd = inCover ? weapDef->fHipSpreadCoverMoveAdd : weapDef->fHipSpreadMoveAdd;
            if (moveAdd != 0.0f && (pm->cmd.forwardmove || pm->cmd.rightmove))
            {
                const float speedSq = Vec2Dot(ps->velocity, ps->velocity);
                const float threshold = BG_GetPlayerAimSpreadMoveSpeedThreshold(ps);
                if (speedSq > (float)((double)threshold * threshold))
                    add = (float)((double)std::sqrt(speedSq) * moveAdd / (float)ps->speed + add);
            }
            if (inAir)
                add = (float)((float)(add + 1.279999971389771) + 1.279999971389771);
            increase = (double)pml->frametime * add;
        }
    }

    if (increase > 0.0)
        ps->aimSpreadScale = (float)(increase * 255.0 + ps->aimSpreadScale);
    else
        ps->aimSpreadScale = (float)(ps->aimSpreadScale - decrease * 255.0);
    if (resetting)
    {
        const float scaled = (float)((double)overrideFrac * ps->aimSpreadScale);
        if (scaled < 255.0f)
        {
            ps->spreadOverrideState = 0;
            ps->aimSpreadScale = scaled;
        }
    }
    ps->aimSpreadScale = ClampFloat(ps->aimSpreadScale, 0.0f, 255.0f);
}

// ---- weapon animations ----

// The rounds of a revolver or drum are drawn turned by the number of shots.
static int32_t PM_GetClipRotateSize(const playerState_t *ps, const WeaponDef *weapDef)
{
    if (!IsSw500(weapDef))
        return weapDef->iClipSize;
    // jb_mp_s: 0x1021A750. Up to the last round that is drawn
    const uint32_t shown = ps->ammoshown[weapDef->iClipIndex];
    for (int32_t i = weapDef->iClipSize - 1; i >= 0; --i)
    {
        if ((shown & (1u << i)) != 0)
            return i + 1;
    }
    return 0;
}

// jb_mp_s: 0x1021BD80
static void PM_Weapon_StartClipRotate(playerState_t *ps, int32_t animEvent)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (ps->grenadeTimeLeft || !HasText(weapDef->szBulletTagFormat))
        return;
    const int32_t shots = PM_GetClipRotateSize(ps, weapDef) - ps->ammoclip[weapDef->iClipIndex];
    if (animEvent == ANIM_ET_FIREWEAPON && weapDef->iClipRotateFireTime)
    {
        ps->clipAngleStart = shots - 1;
        ps->clipAngleEnd = shots;
        ps->clipRotateStart = weapDef->iClipRotateFireDelay + bgs->time;
        ps->clipRotateTime = weapDef->iClipRotateFireTime;
    }
    else if (animEvent == ANIM_ET_RELOAD && weapDef->iClipRotateReloadTime)
    {
        ps->clipAngleStart = shots;
        ps->clipAngleEnd = shots - 1;
        ps->clipRotateStart = weapDef->iClipRotateReloadDelay + bgs->time;
        ps->clipRotateTime = weapDef->iClipRotateReloadTime;
    }
}

// jb_mp_s: 0x1021BEB0
static void PM_Weapon_ResetClipRotate(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (!HasText(weapDef->szBulletTagFormat))
        return;
    const int32_t shots = PM_GetClipRotateSize(ps, weapDef) - ps->ammoclip[weapDef->iClipIndex];
    ps->clipAngleStart = shots;
    ps->clipAngleEnd = shots;
    ps->clipRotateStart = 1;
    ps->clipRotateTime = 2;
}

// jb_mp_s: 0x1021D500
void PM_StartWeaponAnim(playerState_t *ps, int32_t weaponTime, int32_t animTime, int32_t weapAnim)
{
    // jb_mp_s: 0x104B32D0. The third person animation of each weapAnimNumber_t
    static constexpr int8_t playerAnims[MAX_WP_ANIMATIONS] = { -1, -1, ANIM_ET_FIREWEAPON, ANIM_ET_FIREWEAPON, -1,
        ANIM_ET_FIREWEAPON, ANIM_ET_FIREWEAPON, -1, -1, -1, ANIM_ET_DROPWEAPON, ANIM_ET_RAISEWEAPON,
        ANIM_ET_RAISEWEAPON, ANIM_ET_RELOAD, ANIM_ET_RELOAD, ANIM_ET_RELOAD_START, ANIM_ET_RELOAD_END, -1, -1,
        ANIM_ET_DROPWEAPON, ANIM_ET_RAISEWEAPON, ANIM_ET_DROPWEAPON, ANIM_ET_RAISEWEAPON, -1, -1, -1,
        ANIM_ET_HOLDFIRE, -1, -1, -1, ANIM_ET_SILENCER_ON, ANIM_ET_SILENCER_OFF };

    if (ps->pm_type >= PM_DEAD)
        return;
    ps->weapAnim = weapAnim | (~ps->weapAnim & WEAP_ANIM_TOGGLE_BIT);
    ps->weaponTime = weaponTime;
    const int32_t event = playerAnims[weapAnim];
    // SUQOS: DEVIATION - the Client mod gives bolt-action weapons back their animation, which the DLL's table does not have.
    const bool isRechamber = weapAnim == WEAP_RECHAMBER || weapAnim == WEAP_ADS_RECHAMBER;
    if (event == -1 && !(bg_usesConsolation && isRechamber))
        return;
    BG_ClientInfo(ps)->forcedAnimDuration = ps->weaponDelay + (animTime ? animTime : weaponTime) + 50;
    if (event == -1)
    {
        constexpr int32_t RECHAMBER_SLOT = 6, ADS_RECHAMBER_SLOT = 30; // of the weapon's animations
        BG_PlayAnim(ps, weapAnim == WEAP_RECHAMBER ? -RECHAMBER_SLOT : -ADS_RECHAMBER_SLOT, ANIM_BP_TORSO, 0, true, false, true);
        BG_ClientInfo(ps)->forcedAnimDuration = 0;
        return;
    }
    if ((ps->weapFlags & PWF_USING_OFFHAND) == 0)
        PM_Weapon_StartClipRotate(ps, event);
    BG_AnimScriptEvent(ps, (scriptAnimEventTypes_t)event, false, true);
}

// jb_mp_s: 0x1021EB10
static void PM_ContinueWeaponAnim(playerState_t *ps, int32_t weaponTime)
{
    if ((ps->weapAnim & ~WEAP_ANIM_TOGGLE_BIT) != WEAP_IDLE)
        PM_StartWeaponAnim(ps, weaponTime, 0, WEAP_IDLE);
}

static void PM_SetReady(playerState_t *ps, int32_t weaponTime)
{
    ps->weaponstate = WEAPON_READY;
    PM_StartWeaponAnim(ps, weaponTime, 0, WEAP_IDLE);
}

// jb_mp_s: 0x1021FB20
static void PM_Weapon_FinishRechamber(playerState_t *ps)
{
    PM_ContinueWeaponAnim(ps, ps->weaponTime);
    ps->weaponstate = WEAPON_READY;
}

// jb_mp_s: 0x1021DB70, 0x1021EB30
void PM_ResetWeaponState(playerState_t *ps)
{
    ps->weapFlags &= ~PWF_USING_OFFHAND;
    ps->pm_flags &= ~PMF_PRONEMOVE_OVERRIDDEN;
    ps->weaponDelay = 0;
    PM_SetReady(ps, 0);
}

// jb_mp_s: 0x1021E830. false: what the hands do now must finish first.
bool PM_InteruptWeaponWithProneMove(playerState_t *ps)
{
    const int32_t state = ps->weaponstate;
    if (state == WEAPON_READY || IsRaising(state) || IsDropping(state) || BG_IsReloading(state) ||
        state == WEAPON_RECHAMBERING)
        return true;
    if (state == WEAPON_FIRING || BG_IsMeleeing(state) || BG_IsUsingOffhand(state) || IsUsingNightVision(state))
        return false;
    PM_ResetWeaponState(ps);
    return true;
}

// ---- aiming ----

// jb_mp_s: 0x1021A310
bool BG_UsingSniperScope(const playerState_t *ps)
{
    if (!CurrentWeaponDef(ps)->overlayMaterial)
        return false;
    if (ps->fWeaponPosFrac > 0.0f && !IsInCover(ps))
        return true;
    return !Cover_IsUsingSniperButNotADS(ps) && Cover_CanADS(ps) && (int32_t)ps->fWeaponPosFrac;
}

// jb_mp_s: 0x1021A590
static bool PM_IsAdsAllowed(const playerState_t *ps, const pml_t *pml)
{
    switch (ps->pm_type)
    {
    case PM_NORMAL_LINKED:
        if (pml->walking)
            return false;
        break;
    case PM_NOCLIP:
    case PM_UFO:
    case PM_SPECTATOR:
    case PM_INTERMISSION:
    case PM_UNKNOWN_10:
    case PM_DEAD:
    case PM_DEAD_LINKED:
        return false;
    default:
        break;
    }
    if ((ps->pm_flags & PMF_SPRINTING) != 0 || !BG_GetWeaponDef(BG_GetViewmodelWeaponIndex(ps))->aimDownSight)
        return false;
    if (IsBusy(ps->weaponstate) || (ps->weapFlags & PWF_DISABLE_ADS) != 0)
        return false;
    return bgv.cover_autoaim_atpeek_with_ads.enabled || !IsInCover(ps);
}

// The animation that goes with the sight; only crouched players have one.
static void PM_PlayAdsAnim(playerState_t *ps, scriptAnimEventTypes_t event, int32_t duration)
{
    if ((ps->pm_flags & PMF_DUCKED) == 0)
        return;
    BG_ClientInfo(ps)->forcedAnimDuration = duration;
    BG_AnimScriptEvent(ps, event, false, true);
}

// jb_mp_s: 0x1021D0E0
void PM_ExitAimDownSight(playerState_t *ps)
{
    BG_AddEvent(ps, EV_RESET_ADS, 0);
    ps->pm_flags &= ~PMF_SIGHT_AIMING;
    PM_PlayAdsAnim(ps, ANIM_ET_ADS_OUT, BG_GetWeaponDef(BG_GetViewmodelWeaponIndex(ps))->iAdsTransOutTime);
}

// jb_mp_s: 0x1021D250
void PM_UpdateAimDownSightFlag(pmove_t *pm, pml_t *pml)
{
    constexpr uint32_t PWF_ADS_RELEASED = 0x10000; // my name

    playerState_t *const ps = pm->ps;
    const WeaponDef *const weapDef = BG_GetWeaponDef(BG_GetViewmodelWeaponIndex(ps));
    ps->pm_flags &= ~PMF_SIGHT_AIMING;
    const bool allowed = PM_IsAdsAllowed(ps, pml);
    if (weapDef->bAlwaysAds || (pm->cmd.buttons & BUTTON_ADS) != 0)
    {
        ps->weapFlags &= ~PWF_ADS_RELEASED;
        if (allowed)
        {
            if ((ps->pm_flags & PMF_PRONE) == 0 || BG_UsingSniperScope(ps))
            {
                if (Cover_CanADS(ps) || Cover_CanKeepADS(ps))
                    ps->pm_flags |= PMF_SIGHT_AIMING;
            }
            else if ((pm->oldcmd.buttons & BUTTON_ADS) == 0 || (!pm->cmd.forwardmove && !pm->cmd.rightmove))
            {
                ps->pm_flags |= PMF_SIGHT_AIMING | PMF_PRONEMOVE_OVERRIDDEN;
                PM_PlayAdsAnim(ps, ANIM_ET_ADS_IN, weapDef->iAdsTransInTime);
            }
        }
        else if (IsInCover(ps) && (ps->coverState.flags & 0xC00000) == 0)
        {
            BG_AddEvent(ps, EV_RESET_ADS, 0);
        }
    }
    else
    {
        ps->weapFlags |= PWF_ADS_RELEASED;
    }
    BG_ClientInfo(ps)->clientConditions[ANIM_COND_WEAPON_POSITION] = (ps->pm_flags & PMF_SIGHT_AIMING) != 0;
}

// Whether the sight has to go down for what the hands do.
static bool PM_IsAdsBlocked(const playerState_t *ps, const WeaponDef *weapDef)
{
    if (weapDef->bSegmentedReload)
    {
        if (ps->weaponstate >= WEAPON_RELOADING && ps->weaponstate <= WEAPON_RELOAD_START_INTERUPT)
            return true;
        if (ps->weaponstate == WEAPON_RELOAD_END && ps->weaponTime - weapDef->iPositionReloadTransTime > 0)
            return true;
    }
    else if (ps->weaponstate == WEAPON_RELOADING && ps->weaponTime - weapDef->iPositionReloadTransTime > 0)
    {
        return true;
    }
    return !weapDef->bRechamberWhileAds && ps->weaponstate == WEAPON_RECHAMBERING;
}

// jb_mp_s: 0x1021E8C0
void PM_UpdateAimDownSightLerp(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    const WeaponDef *const weapDef = BG_GetWeaponDef(BG_GetViewmodelWeaponIndex(ps));
    // pm_adsExitOnDamage: SUQOS: DEVIATION - Client mod
    const bool hitInScope = BG_GetPlayerScopeExitOnDamage(ps) && ps->damageCount && weapDef->overlayReticle &&
        bgv.pm_adsExitOnDamage.enabled;
    if (hitInScope)
        PM_ExitAimDownSight(ps);
    if (hitInScope || !weapDef->aimDownSight)
    {
        ps->adsDelayTime = 0;
        ps->fWeaponPosFrac = 0.0f;
        return;
    }

    bool aiming = !PM_IsAdsBlocked(ps, weapDef) && (ps->pm_flags & PMF_SIGHT_AIMING) != 0;
    if (weapDef->adsFireOnly && ps->weaponDelay && ps->weaponstate == WEAPON_FIRING)
        aiming = true;
    if (weapDef->bAlwaysAds)
        aiming = true;

    if (ps->fWeaponPosFrac == 1.0f && !aiming && bgv.player_adsExitDelay.integer > 0)
    {
        if (!ps->adsDelayTime)
            ps->adsDelayTime = bgv.player_adsExitDelay.integer + pm->cmd.serverTime;
        if (ps->adsDelayTime > pm->cmd.serverTime)
            return;
    }
    ps->adsDelayTime = 0;
    if (ps->fWeaponPosFrac == (aiming ? 1.0f : 0.0f))
        return;
    const double msec = pml->msec;
    const float frac = (float)(aiming ? msec * weapDef->fOOPosAnimLength[0] + ps->fWeaponPosFrac
                                      : ps->fWeaponPosFrac - msec * weapDef->fOOPosAnimLength[1]);
    ps->fWeaponPosFrac = ClampFloat(frac, 0.0f, 1.0f);
}

static bool PM_IsScopeWeapon(const WeaponDef *weapDef)
{
    return weapDef->overlayReticle && weapDef->weapClass != WEAPCLASS_ITEM;
}

// jb_mp_s: 0x1021A370. The melee button of the quick kill also steps through the zooms of a scope.
static void PM_UpdateScopeZoom(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const WeaponDef *const weapDef = BG_GetWeaponDef(BG_GetViewmodelWeaponIndex(ps));
    if (!bgs->isServer || !PM_IsScopeWeapon(weapDef))
        return;
    if (weapDef->fScopeZoomFov[ps->sniperZoomIndex] == 0.0f)
        ps->sniperZoomIndex = 0;
    if (ps->fWeaponPosFrac != 1.0f)
        return;
    const int32_t oldIndex = ps->sniperZoomIndex;
    if ((pm->cmd.buttons & BUTTON_MELEE_QK) != 0 && (pm->oldcmd.buttons & BUTTON_MELEE_QK) == 0 &&
        pm->cmd.serverTime - ps->sniperZoomTime > 350)
        ps->sniperZoomIndex = (ps->sniperZoomIndex + 1) % WEAPON_SCOPE_ZOOM_COUNT;
    while (weapDef->fScopeZoomFov[ps->sniperZoomIndex] == 0.0f && ps->sniperZoomIndex != oldIndex)
        ps->sniperZoomIndex = (ps->sniperZoomIndex + 1) % WEAPON_SCOPE_ZOOM_COUNT;
    if (ps->sniperZoomIndex != oldIndex)
        ps->sniperZoomTime = pm->cmd.serverTime;
}

constexpr uint32_t PWF_HOLDING_BREATH = 0x4; // my name

// jb_mp_s: 0x1021C620
static void PM_UpdateHoldBreath(pmove_t *pm, pml_t *pml)
{
    constexpr uint32_t BUTTON_HOLD_BREATH = 0x2000;

    playerState_t *const ps = pm->ps;
    const WeaponDef *const weapDef = BG_GetWeaponDef(BG_GetViewmodelWeaponIndex(ps));
    int32_t holdTime = (int32_t)(BG_GetPlayerBreathHoldTime(ps) * 1000.0);
    const int32_t gaspTime = (int32_t)(BG_GetPlayerBreathGaspTime(ps) * 1000.0);
    if ((ps->perks & PERK_EXTRA_BREATH) != 0)
        holdTime += (int32_t)(bgv.perk_extraBreath.value * 1000.0);
    if (holdTime <= 0)
    {
        ps->weapFlags &= ~PWF_HOLDING_BREATH;
        ps->holdBreathScale = 1.0f;
        ps->holdBreathTimer = 0;
        return;
    }

    if (ps->fWeaponPosFrac != 1.0f || !PM_IsScopeWeapon(weapDef) || (pm->cmd.buttons & BUTTON_HOLD_BREATH) == 0)
        ps->weapFlags &= ~PWF_HOLDING_BREATH;
    else if (!ps->holdBreathTimer)
        ps->weapFlags |= PWF_HOLDING_BREATH;

    const bool holding = (ps->weapFlags & PWF_HOLDING_BREATH) != 0;
    ps->holdBreathTimer = std::max(ps->holdBreathTimer + (holding ? pml->msec : -pml->msec), 0);
    if (holding && ps->holdBreathTimer > holdTime)
    {
        ps->holdBreathTimer = holdTime + gaspTime;
        ps->weapFlags &= ~PWF_HOLDING_BREATH;
    }

    float target;
    float lerp;
    if ((ps->weapFlags & PWF_HOLDING_BREATH) != 0)
    {
        target = 0.0f;
        lerp = bgv.player_breath_hold_lerp.value;
    }
    else
    {
        // The dvar here, not the player type's value
        const float gasp = (float)ps->holdBreathTimer / (float)(holdTime + gaspTime);
        target = (float)((bgv.player_breath_gasp_scale.value - 1.0) * gasp + 1.0);
        lerp = bgv.player_breath_gasp_lerp.value;
    }
    target = (float)((target - 1.0) * ps->fWeaponPosFrac + 1.0);
    ps->holdBreathScale = DiffTrack(target, ps->holdBreathScale, lerp, pml->frametime);
}

// jb_mp_s: 0x1021A4B0. A shot costs breath.
static void PM_HoldBreathFire(playerState_t *ps)
{
    const WeaponDef *const weapDef = BG_GetWeaponDef(BG_GetViewmodelWeaponIndex(ps));
    if (ps->fWeaponPosFrac != 1.0f || !PM_IsScopeWeapon(weapDef))
        return;
    const int32_t holdTime = (int32_t)(BG_GetPlayerBreathHoldTime(ps) * 1000.0);
    if (ps->holdBreathTimer < holdTime)
        ps->holdBreathTimer = std::min(
            ps->holdBreathTimer - (int32_t)(BG_GetPlayerBreathFireDelay(ps) * -1000.0), holdTime);
    ps->weapFlags &= ~PWF_HOLDING_BREATH;
}

// ---- fire types ----

// jb_mp_s: 0x10219880. Whether the fire type has no more shots until the button is let go.
static bool PM_Weapon_MaxShotsFired(const playerState_t *ps)
{
    return ps->curFireType >= WEAPON_FIRETYPE_SINGLESHOT && ps->curFireType <= WEAPON_FIRETYPE_BURSTFIRE4 &&
        (uint32_t)ps->weaponShotCount >= (uint32_t)ps->curFireType;
}

// jb_mp_s: 0x1021ACE0. In the middle of a burst.
static bool PM_Weapon_IsBurstFiring(const playerState_t *ps)
{
    return ps->weapon && ps->curFireType && ps->weaponShotCount && !PM_Weapon_MaxShotsFired(ps) &&
        ps->ammoclip[CurrentWeaponDef(ps)->iClipIndex];
}

// jb_mp_s: 0x1021A2B0
static void PM_Weapon_CheckForBurstRepress(pmove_t *pm)
{
    if ((uint32_t)pm->ps->curFireType >= WEAPON_FIRETYPE_BURSTFIRE2 && (pm->cmd.buttons & BUTTON_ATTACK) != 0 &&
        (pm->oldcmd.buttons & BUTTON_ATTACK) == 0)
        pm->ps->weapFlags |= PWF_BURST_REPRESSED;
}

// ---- reloading ----

// jb_mp_s: 0x1021AD30
static bool PM_Weapon_AllowReload(const playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (!ps->ammo[weapDef->iAmmoIndex])
        return false;
    const int32_t ammoInClip = ps->ammoclip[weapDef->iClipIndex];
    if (ammoInClip >= weapDef->iClipSize)
        return false;
    if (!weapDef->bNoPartialReload)
        return true;
    if (weapDef->iReloadAmmoAdd && weapDef->iReloadAmmoAdd < weapDef->iClipSize)
        return weapDef->iClipSize - ammoInClip >= weapDef->iReloadAmmoAdd;
    return !ammoInClip;
}

static bool PM_IsReloadStarting(const playerState_t *ps)
{
    return ps->weaponstate == WEAPON_RELOAD_START || ps->weaponstate == WEAPON_RELOAD_START_INTERUPT;
}

// When the ammunition is added, from the start of this part of the reload. 0: this part adds none.
static int32_t PM_GetReloadAddTime(const playerState_t *ps, const WeaponDef *weapDef)
{
    if (PM_IsReloadStarting(ps))
        return std::min(weapDef->iReloadStartAddTime, weapDef->iReloadStartTime);
    const int32_t reloadTime = ps->ammoclip[weapDef->iClipIndex] || weapDef->weapType != WEAPTYPE_BULLET
        ? weapDef->iReloadTime : weapDef->iReloadEmptyTime;
    return weapDef->iReloadAddTime && weapDef->iReloadAddTime < reloadTime ? weapDef->iReloadAddTime : reloadTime;
}

// jb_mp_s: 0x1021AD90
static void PM_SetWeaponReloadAddAmmoDelay(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    int32_t delay = PM_GetReloadAddTime(ps, weapDef);
    if (weapDef->bBoltAction && TestBit(ps->weaponrechamber, ps->weapon))
    {
        if (!delay)
            delay = ps->weaponTime;
        delay = std::min(delay, weapDef->iRechamberBoltTime);
        if (!delay)
            delay = 1;
    }
    if (delay)
        ps->weaponDelay = delay;
    if (PM_IsReloadStarting(ps))
        ps->clipDropDelay = weapDef->iReloadStartEjectTime;
    if (ps->weaponstate == WEAPON_RELOADING || ps->weaponstate == WEAPON_RELOADING_INTERUPT)
        ps->clipInsertDelay = weapDef->reloadShowRocketTime;
}

// jb_mp_s: 0x1021E6D0
static void PM_SetReloadingState(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    const bool empty = !ps->ammoclip[weapDef->iClipIndex] && weapDef->weapType == WEAPTYPE_BULLET;
    float time = (float)(empty ? weapDef->iReloadEmptyTime : weapDef->iReloadTime);
    const float multiplier = bgv.perk_weapReloadMultiplier.value;
    if ((ps->perks & PERK_FASTRELOAD) != 0 && multiplier > 0.0f)
        time = (float)((double)multiplier * time);
    PM_StartWeaponAnim(ps, (int32_t)time, 0, empty ? WEAP_RELOAD_EMPTY : WEAP_RELOAD);
    BG_AddEvent(ps, empty ? EV_RELOAD_FROM_EMPTY : EV_RELOAD, 0);
    ps->weaponstate = ps->weaponstate == WEAPON_RELOAD_START_INTERUPT ? WEAPON_RELOADING_INTERUPT : WEAPON_RELOADING;
    PM_SetWeaponReloadAddAmmoDelay(ps);
}

// jb_mp_s: 0x1021FA10
static void PM_BeginWeaponReload(playerState_t *ps)
{
    if (ps->weaponstate != WEAPON_READY && ps->weaponstate != WEAPON_FIRING && ps->weaponstate != WEAPON_RECHAMBERING)
        return;
    if (!ps->weapon || ps->weapon >= BG_GetNumWeapons())
        return;
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    ps->weaponShotCount = 0;
    BG_AddEvent(ps, EV_RESET_ADS, 0);
    BG_AddEvent(ps, EV_RELOAD_START_NOTIFY, 0);
    if (weapDef->bSegmentedReload && weapDef->iReloadStartTime)
    {
        PM_StartWeaponAnim(ps, weapDef->iReloadStartTime, 0, WEAP_RELOAD_START);
        ps->weaponstate = WEAPON_RELOAD_START;
        BG_AddEvent(ps, EV_RELOAD_START, 0);
        PM_SetWeaponReloadAddAmmoDelay(ps);
    }
    else
    {
        PM_SetReloadingState(ps);
    }
}

// jb_mp_s: 0x1021C560. The old clip or the empty shells leave the weapon.
static void PM_Weapon_EjectClip(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    const int32_t clip = weapDef->iClipIndex;
    const int32_t shown = ps->ammoshown[clip];
    if (weapDef->bUnloadOnReload)
    {
        ps->ammo[weapDef->iAmmoIndex] += ps->ammoclip[clip];
        ps->ammoclip[clip] = 0;
        ps->ammoshown[clip] = 0;
        if (IsSw500(weapDef))
            PM_Weapon_ResetClipRotate(ps);
    }
    BG_AddEvent(ps, EV_EJECT_BRASS, (uint8_t)shown);
}

// The second half of 0x1021BAC0
static void PM_ReloadClip(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (PM_IsReloadStarting(ps) && !weapDef->iReloadStartAdd)
        return;
    const int32_t ammoInClip = ps->ammoclip[weapDef->iClipIndex];
    int32_t add = std::min(weapDef->iClipSize - ammoInClip, ps->ammo[weapDef->iAmmoIndex]);
    const int32_t limit = PM_IsReloadStarting(ps) ? weapDef->iReloadStartAdd : weapDef->iReloadAmmoAdd;
    if (limit && limit < weapDef->iClipSize)
        add = std::min(add, limit);
    if (!add)
        return;
    if (HasText(weapDef->szBulletTagFormat))
    {
        int32_t &shown = ps->ammoshown[weapDef->iClipIndex];
        shown |= 1 << ammoInClip;
        shown &= ~(1 << weapDef->iClipSize);
    }
    ps->ammo[weapDef->iAmmoIndex] -= add;
    ps->ammoclip[weapDef->iClipIndex] += add;
    BG_AddEvent(ps, EV_RELOAD_ADDAMMO, 0);
}

// jb_mp_s: 0x1021BAC0. The bolt first, if it still has to be pulled; then the ammunition.
static void PM_Weapon_ReloadDelayedAction(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (weapDef->bBoltAction && TestBit(ps->weaponrechamber, ps->weapon))
    {
        ClearBit(ps->weaponrechamber, ps->weapon);
        BG_AddEvent(ps, EV_EJECT_BRASS, 0);
        if (PM_IsReloadStarting(ps) && !weapDef->iReloadStartAddTime)
            return;
        if (ps->weaponTime)
        {
            const int32_t addTime = PM_GetReloadAddTime(ps, weapDef);
            const int32_t boltTime = weapDef->iRechamberBoltTime < addTime ? weapDef->iRechamberBoltTime : 1;
            if (addTime - boltTime >= 1)
            {
                ps->weaponDelay = addTime - boltTime;
                return;
            }
        }
    }
    PM_ReloadClip(ps);
}

static void PM_Weapon_EndReload(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (!weapDef->iReloadEndTime)
    {
        PM_SetReady(ps, ps->weaponTime);
        return;
    }
    ps->weaponstate = WEAPON_RELOAD_END;
    PM_StartWeaponAnim(ps, weapDef->iReloadEndTime, 0, WEAP_RELOAD_END);
    BG_AddEvent(ps, EV_RELOAD_END, 0);
}

// jb_mp_s: 0x1021F3B0
static void PM_Weapon_FinishReload(playerState_t *ps, bool delayedAction)
{
    if (delayedAction)
        PM_Weapon_ReloadDelayedAction(ps);
    if (ps->weaponTime)
        return;
    ClearBit(ps->weaponrechamber, ps->weapon);
    if (!CurrentWeaponDef(ps)->bSegmentedReload)
        PM_SetReady(ps, ps->weaponTime);
    else if (ps->weaponstate != WEAPON_RELOADING_INTERUPT && PM_Weapon_AllowReload(ps))
        PM_SetReloadingState(ps);
    else
        PM_Weapon_EndReload(ps);
}

// jb_mp_s: 0x1021F4B0
static void PM_Weapon_FinishReloadStart(playerState_t *ps, bool delayedAction)
{
    if (delayedAction)
        PM_Weapon_ReloadDelayedAction(ps);
    if (ps->weaponTime)
        return;
    const bool interrupted = ps->weaponstate == WEAPON_RELOAD_START_INTERUPT &&
        ps->ammoclip[CurrentWeaponDef(ps)->iClipIndex];
    if (!interrupted && PM_Weapon_AllowReload(ps))
    {
        PM_SetReloadingState(ps);
        return;
    }
    ClearBit(ps->weaponrechamber, ps->weapon);
    PM_Weapon_EndReload(ps);
}

// jb_mp_s: 0x10220070
static void PM_Weapon_CheckForReload(pmove_t *pm)
{
    constexpr uint32_t PWF_RELOAD = 0x1; // my name: asked for by the game

    playerState_t *const ps = pm->ps;
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (BG_IsUsingOffhand(ps->weaponstate) || BG_IsMeleeing(ps->weaponstate))
        return;
    bool wantsReload = (pm->cmd.buttons & BUTTON_RELOAD) != 0;
    if ((ps->weapFlags & PWF_RELOAD) != 0)
    {
        ps->weapFlags &= ~PWF_RELOAD;
        wantsReload = true;
    }
    // Attack ends the reload of a weapon that is loaded round by round
    if (weapDef->bSegmentedReload && ps->weaponstate == WEAPON_RELOADING && (pm->cmd.buttons & BUTTON_ATTACK) != 0 &&
        (pm->oldcmd.buttons & BUTTON_ATTACK) == 0)
        ps->weaponstate = WEAPON_RELOADING_INTERUPT;

    if (IsRaising(ps->weaponstate) || IsDropping(ps->weaponstate))
        return;
    if (BG_IsReloading(ps->weaponstate))
    {
        if (pm->proneChange && !weapDef->bClipOnly)
            BG_AnimScriptEvent(ps, ANIM_ET_RELOAD, false, true);
        return;
    }
    const bool outOfAmmo = !ps->ammoclip[weapDef->iClipIndex] && ps->ammo[weapDef->iAmmoIndex] &&
        ps->weaponstate != WEAPON_FIRING;
    if (outOfAmmo || (wantsReload && PM_Weapon_AllowReload(ps)))
        PM_BeginWeaponReload(ps);
}

// ---- changing weapons ----

enum WeaponSwitchKind : int32_t
{
    SWITCH_NORMAL,
    SWITCH_ALT,
    SWITCH_SILENCER_ON,
    SWITCH_SILENCER_OFF,
};

// Screwing the silencer on or off is a switch between two weapons. It has an animation of its own when the version
// without the silencer names one that is not its drop animation, but not in cover and not in a sprint.
static WeaponSwitchKind PM_GetSwitchKind(const playerState_t *ps, const WeaponDef *oldDef, const WeaponDef *newDef,
    int32_t newWeapon)
{
    if ((ps->pm_flags & PMF_SPRINTING) != 0 || !newWeapon)
        return SWITCH_NORMAL;
    if (!IsInCover(ps) && newWeapon == (int32_t)oldDef->silencerWeaponIndex)
    {
        const WeaponDef *const loudDef = newDef->silenced ? oldDef : newDef;
        const char *const silencerAnim = loudDef->szXAnims[WEAP_ANIM_SILENCER_ON];
        const char *const dropAnim = loudDef->szXAnims[WEAP_ANIM_DROP];
        if (_stricmp(silencerAnim ? silencerAnim : "", dropAnim ? dropAnim : ""))
            return oldDef->silenced ? SWITCH_SILENCER_OFF : SWITCH_SILENCER_ON;
    }
    return newWeapon == (int32_t)oldDef->altWeaponIndex ? SWITCH_ALT : SWITCH_NORMAL;
}

static void PM_SetDropping(playerState_t *ps, bool quick)
{
    ps->weaponstate = quick ? WEAPON_DROPPING_QUICK : WEAPON_DROPPING;
    OverrideProneMove(ps);
}

// jb_mp_s: 0x1021E3A0
static void PM_StartWeaponChange(playerState_t *ps, int32_t newWeapon, bool quick)
{
    if (newWeapon && !BG_HasWeapon(ps, newWeapon))
        return;
    const int32_t state = ps->weaponstate;
    if (IsDropping(state) || state == WEAPON_RAISING_SILENCER_ON || state == WEAPON_RAISING_SILENCER_OFF)
        return;
    if (newWeapon && BG_GetWeaponDef(newWeapon)->weapClass == WEAPCLASS_PISTOL)
        quick = true;
    if (BG_IsReloading(state))
        BG_AddEvent(ps, EV_STOP_WEAPON_SOUND, state);
    ps->weaponDelay = 0;
    ps->clipDropDelay = 0;
    ps->clipInsertDelay = 0;

    if (!ps->weapon || !BG_HasWeapon(ps, ps->weapon) || ps->grenadeTimeLeft > 0)
    {
        if (BG_IsUsingOffhand(state))
            return;
        ps->torsoTimer = 0;
        ps->grenadeTimeLeft = 0;
        ps->weaponTime = 0;
        PM_SetDropping(ps, quick);
        return;
    }

    const WeaponDef *const newDef = BG_GetWeaponDef(newWeapon);
    const WeaponDef *const oldDef = CurrentWeaponDef(ps);
    const bool inCover = IsInCover(ps);
    ps->grenadeTimeLeft = 0;
    if (inCover && (oldDef->weapClass == WEAPCLASS_PHONE || newDef->weapClass == WEAPCLASS_PHONE))
    {
        ps->weaponTime = 0;
        PM_SetDropping(ps, true);
        return;
    }

    switch (PM_GetSwitchKind(ps, oldDef, newDef, newWeapon))
    {
    case SWITCH_SILENCER_ON:
        ps->weaponTime = 0;
        break;
    case SWITCH_SILENCER_OFF:
        BG_AddEvent(ps, EV_WEAPON_SILENCER_OFF, 0);
        PM_StartWeaponAnim(ps, std::max(newDef->iSilencerDetachTime - 100, 0), newDef->iSilencerDetachTime,
            WEAP_SILENCER_OFF);
        break;
    case SWITCH_ALT:
        BG_AddEvent(ps, EV_WEAPON_ALT, 0);
        PM_StartWeaponAnim(ps, inCover ? oldDef->iCoverDropTime : oldDef->iAltDropTime, 0, WEAP_ALTSWITCHFROM);
        break;
    default:
        BG_AddEvent(ps, EV_PUTAWAY_WEAPON, 0);
        if ((ps->pm_flags & PMF_SPRINTING) != 0)
            break;
        // The DLL starts this one and then one of the other two over it
        if (!ps->ammoclip[oldDef->iClipIndex])
            PM_StartWeaponAnim(ps, inCover ? oldDef->iCoverDropTime : oldDef->iEmptyDropTime, 0, WEAP_EMPTY_DROP);
        if (quick)
            PM_StartWeaponAnim(ps, inCover ? oldDef->iCoverDropTime : oldDef->quickDropTime, 0, WEAP_QUICK_DROP);
        else
            PM_StartWeaponAnim(ps, inCover ? oldDef->iCoverDropTime : oldDef->iDropTime, 0, WEAP_DROP);
        break;
    }
    PM_SetDropping(ps, quick);
}

// SUQOS: DEVIATION - pm_legacySwitching of the Client mod: a weapon that is put away in a sprint has no animation.
void PM_BeginWeaponChange(playerState_t *ps, int32_t newWeapon, bool quick)
{
    const bool wasDropping = IsDropping(ps->weaponstate);
    const int32_t animation = ps->weapAnim;
    PM_StartWeaponChange(ps, newWeapon, quick);
    if (!bgv.pm_legacySwitching.enabled || (ps->pm_flags & PMF_SPRINTING) == 0)
        return;
    constexpr int32_t RESTART_TOGGLE = 0x200;
    const bool drops = !wasDropping && IsDropping(ps->weaponstate);
    ps->weapAnim = drops ? ((animation & RESTART_TOGGLE) ^ RESTART_TOGGLE) | WEAP_FORCE_IDLE : animation;
    if (drops)
        ps->torsoTimer = 0;
}

// jb_mp_s: 0x1021F1B0
static void PM_Weapon_CheckForChangeWeapon(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    if ((ps->coverState.flags & COVER_MODE_DASH) != 0)
        return;
    const int32_t state = ps->weaponstate;
    if (IsUsingNightVision(state) || state == WEAPON_RAISING_SILENCER_ON || state == WEAPON_RAISING_SILENCER_OFF)
        return;
    if (ps->weaponTime && !BG_IsReloading(state) && state != WEAPON_RECHAMBERING &&
        (state == WEAPON_FIRING || BG_IsMeleeing(state) || ps->weaponDelay))
        return;

    if (Traversal_IsWeaponInactive(ps) || CustomAnim_IsActive(ps))
    {
        if (ps->weapon)
            PM_BeginWeaponChange(ps, 0, true);
        return;
    }
    const int32_t wanted = pm->cmd.weapon;
    if (((ps->weapFlags & PWF_DISABLE_WEAPONS) != 0 && !IsPhone(wanted)) || (ps->pm_flags & PMF_MOVING_BODY) != 0)
    {
        if (ps->weapon)
            PM_BeginWeaponChange(ps, 0, false);
        return;
    }

    const bool canChange = ((ps->pm_flags & (PMF_RESPAWNED | PMF_FROZEN)) == 0 || !ps->weapon) &&
        (!wanted || BG_IsWeaponValid(ps, wanted));
    if (ps->weapon != wanted && canChange)
    {
        PM_BeginWeaponChange(ps, BG_IsUsingOffhand(state) ? ps->weapon : wanted, false);
        return;
    }
    if (ps->weapon == wanted && IsDropping(state))
    {
        // Back to the weapon that was being put away
        PM_ResetWeaponState(ps);
        PM_StartWeaponAnim(ps, ps->weaponTime, 0, WEAP_FORCE_IDLE);
        if (bgv.pm_legacySwitching.enabled)
            ps->torsoTimer = 0;
        return;
    }
    if (ps->weapon && !BG_HasWeapon(ps, ps->weapon))
        PM_BeginWeaponChange(ps, 0, false);
}

// jb_mp_s: 0x1021B060
static void PM_ShowClipRounds(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    const int32_t clip = weapDef->iClipIndex;
    if (!HasText(weapDef->szBulletTagFormat) || ps->ammoshown[clip])
        return;
    for (int32_t i = 0; i < ps->ammoclip[clip]; ++i)
        ps->ammoshown[clip] |= 1 << i;
}

// jb_mp_s: 0x1021F5C0, 0x1021E320
static void PM_Weapon_FinishWeaponChange(pmove_t *pm, bool quick)
{
    playerState_t *const ps = pm->ps;
    int32_t newWeapon = pm->cmd.weapon;
    if ((bgv.trav_enable.enabled && (ps->pm_flags & PMF_TRAVERSING) != 0) || CustomAnim_IsActive(ps) ||
        ((ps->weapFlags & PWF_DISABLE_WEAPONS) != 0 && !IsPhone(newWeapon)) ||
        (ps->pm_flags & PMF_MOVING_BODY) != 0 || !BG_IsWeaponValid(ps, newWeapon))
        newWeapon = 0;

    const int32_t oldWeapon = ps->weapon;
    const WeaponDef *const oldDef = BG_GetWeaponDef(oldWeapon);
    const WeaponDef *const newDef = BG_GetWeaponDef(newWeapon);
    ps->weapon = newWeapon;
    PM_UpdateScopeZoom(pm);
    BG_SetWeaponConditions(ps->clientNum, newDef);
    PM_ShowClipRounds(ps);
    PM_Weapon_ResetClipRotate(ps);
    if (bgs->weaponChanged)
        bgs->weaponChanged(ps, oldWeapon, newWeapon);
    if (oldWeapon == newWeapon)
    {
        PM_SetReady(ps, ps->weaponTime);
        return;
    }

    const bool firstRaise = !TestBit(ps->weaponold, newWeapon);
    SetBit(ps->weaponold, newWeapon);
    if (!newWeapon)
        return;

    weaponstate_t state;
    int32_t weapAnim;
    int32_t raiseTime;
    float aimSpreadScale = std::max(ps->aimSpreadScale, 128.0f);
    const WeaponSwitchKind kind = oldWeapon ? PM_GetSwitchKind(ps, oldDef, newDef, newWeapon) : SWITCH_NORMAL;
    if (kind == SWITCH_SILENCER_ON)
    {
        state = WEAPON_RAISING_SILENCER_ON;
        weapAnim = WEAP_SILENCER_ON;
        raiseTime = newDef->iSilencerAttachTime;
    }
    else if (kind == SWITCH_SILENCER_OFF)
    {
        // The animation already ran while the old weapon was put away
        state = WEAPON_RAISING_SILENCER_OFF;
        weapAnim = WEAP_IDLE;
        raiseTime = 0;
    }
    else if (kind == SWITCH_ALT)
    {
        state = WEAPON_RAISING_ALTSWITCH;
        weapAnim = WEAP_ALTSWITCHTO;
        raiseTime = newDef->iAltRaiseTime;
    }
    else
    {
        state = WEAPON_RAISING;
        aimSpreadScale = 255.0f;
        if (!ps->ammoclip[newDef->iClipIndex])
        {
            weapAnim = WEAP_EMPTY_RAISE;
            raiseTime = newDef->iEmptyRaiseTime;
        }
        else if (firstRaise)
        {
            weapAnim = WEAP_FIRST_RAISE;
            raiseTime = newDef->iFirstRaiseTime;
        }
        else if (quick)
        {
            weapAnim = WEAP_QUICK_RAISE;
            raiseTime = newDef->quickRaiseTime;
        }
        else
        {
            weapAnim = WEAP_RAISE;
            raiseTime = newDef->iRaiseTime;
        }
        if (oldWeapon)
            BG_AddEvent(ps, firstRaise ? EV_FIRST_RAISE_WEAPON : EV_RAISE_WEAPON, 0);
    }

    const bool inCover = IsInCover(ps);
    if (inCover)
        raiseTime = newDef->iCoverRaiseTime;
    ps->aimSpreadScale = aimSpreadScale;
    if (inCover && (!oldWeapon || oldDef->weapClass == WEAPCLASS_PHONE || newDef->weapClass == WEAPCLASS_PHONE))
    {
        ps->weaponstate = WEAPON_RAISING;
    }
    else if (bgv.pm_legacySwitching.enabled && (ps->pm_flags & PMF_SPRINTING) != 0)
    {
        ps->weaponstate = WEAPON_RAISING;
        OverrideProneMove(ps);
        ps->weaponTime = raiseTime;
    }
    else
    {
        ps->weaponstate = state;
        OverrideProneMove(ps);
        PM_StartWeaponAnim(ps, raiseTime, 0, weapAnim);
    }

    if (pm->handler == PMOVE_HANDLER_SERVER)
    {
        const uint8_t stored = ps->weaponFireType[newWeapon];
        BG_SetFireType(ps, stored ? stored - 1 : newDef->fireType);
    }
}

// jb_mp_s: 0x1021E2E0
static void PM_Weapon_FinishWeaponRaise(playerState_t *ps)
{
    PM_SetReady(ps, ps->weaponTime);
    if (CurrentWeaponDef(ps)->weapClass == WEAPCLASS_PHONE)
        bg_phoneRaised = true;
}

// ---- melee ----

static void PM_PlayMeleeAnim(playerState_t *ps, const WeaponDef *weapDef)
{
    BG_ClientInfo(ps)->forcedAnimDuration = weapDef->iMeleeTime;
    BG_AnimScriptEvent(ps, (ps->weapFlags & PWF_DOOR_BASH) != 0 ? ANIM_ET_DOOR_BASH : ANIM_ET_MELEEATTACK, false, true);
}

// jb_mp_s: 0x1021DC10
static void PM_Weapon_MeleeInit(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    PM_PlayMeleeAnim(ps, weapDef);
    if (ps->weaponstate == WEAPON_MELEE_FIRE)
    {
        ps->weaponDelay = weapDef->meleeChargeDelay;
        ps->weaponstate = WEAPON_MELEE_SECOND_INIT;
        PM_StartWeaponAnim(ps, weapDef->meleeChargeTime, 0, WEAP_MELEE_CHARGE);
    }
    else
    {
        ps->weaponDelay = weapDef->iMeleeDelay;
        ps->weaponstate = WEAPON_MELEE_INIT;
        PM_StartWeaponAnim(ps, weapDef->iMeleeTime, 0, WEAP_MELEE_ATTACK);
    }
    BG_AddEvent(ps, (ps->weapFlags & PWF_DOOR_BASH) != 0 ? EV_DOOR_BASH : EV_MELEE_SWIPE, 0);
    OverrideProneMove(ps);
}

// jb_mp_s: 0x1021DED0. The gun goes down first, for a knife.
static void PM_Weapon_MeleeWindup(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    PM_PlayMeleeAnim(ps, weapDef);
    ps->weaponstate = WEAPON_MELEE_WINDUP;
    ps->weaponDelay = 0;
    PM_StartWeaponAnim(ps, weapDef->quickDropTime, 0, WEAP_QUICK_DROP);
    OverrideProneMove(ps);
}

// jb_mp_s: 0x1021AC70
static void PM_Weapon_MeleeFire(playerState_t *ps)
{
    ps->weaponstate = ps->weaponstate == WEAPON_MELEE_SECOND_INIT ? WEAPON_MELEE_SECOND_FIRE : WEAPON_MELEE_FIRE;
    BG_AddEvent(ps, EV_FIRE_MELEE, 0);
    OverrideProneMove(ps);
}

// jb_mp_s: 0x1021DBA0
static void PM_Weapon_MeleeEnd(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    ps->weaponDelay = 0;
    if (!weapDef->knifeModel)
    {
        PM_ResetWeaponState(ps);
        return;
    }
    ps->weaponstate = WEAPON_MELEE_END;
    PM_StartWeaponAnim(ps, weapDef->quickRaiseTime, 0, WEAP_QUICK_RAISE);
    OverrideProneMove(ps);
}

// jb_mp_s: 0x1021A1E0
static bool PM_Weapon_HasSecondMelee(const playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    return HasText(weapDef->szXAnims[WEAP_ANIM_MELEE2]) && weapDef->meleeChargeTime > 0;
}

// jb_mp_s: 0x1021EF60
static void PM_Weapon_CheckForMelee(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (!bgv.melee_enabled.enabled || (ps->pm_flags & PMF_MOVING_BODY) != 0 || IsInCover(ps) ||
        IsBusy(ps->weaponstate) || !weapDef->iMeleeDamage)
        return;
    if (ps->weaponDelay && !BG_IsReloading(ps->weaponstate))
        return;
    if (ps->fWeaponPosFrac > 0.0f && weapDef->overlayReticle)
        return;
    if ((pm->cmd.buttons & BUTTON_MELEE) == 0 || (pm->oldcmd.buttons & BUTTON_MELEE) != 0)
        return;
    if (pm->cmd.meleeChargeDist)
    {
        ps->pm_flags |= PMF_MELEE_CHARGE;
        ps->meleeChargeYaw = pm->cmd.meleeChargeYaw;
        ps->meleeChargeDist = pm->cmd.meleeChargeDist;
    }
    if (weapDef->knifeModel)
        PM_Weapon_MeleeWindup(ps);
    else
        PM_Weapon_MeleeInit(ps);
}

// ---- grenades and gadgets ----

// jb_mp_s: 0x1021AED0
static void PM_WeaponUseAmmo(playerState_t *ps, int32_t weapon, int32_t amount)
{
    if (bgv.player_sustainAmmo.enabled)
        return;
    int32_t &ammoInClip = ps->ammoclip[BG_GetWeaponDef(weapon)->iClipIndex];
    ammoInClip -= std::min(ammoInClip, amount);
}

// jb_mp_s: 0x1021B860. true: a grenade went off in the hand.
static bool PM_UpdateGrenadeThrow(pmove_t *pm, pml_t *pml)
{
    constexpr int32_t EXPLOSION_FLASHBANG = 2; // WeaponDef::projExplosion

    playerState_t *const ps = pm->ps;
    const int32_t weapon = BG_GetViewmodelWeaponIndex(ps);
    if (!weapon && (ps->weapFlags & PWF_USING_OFFHAND) == 0)
        return false;
    const WeaponDef *const weapDef = BG_GetWeaponDef(weapon);
    if (weapDef->weapType != WEAPTYPE_GRENADE)
        return false;
    if (ps->grenadeTimeLeft <= 0)
    {
        ps->launchTime = 0;
        return false;
    }
    if (weapDef->bCookOffHold)
    {
        if (ps->grenadeTimeLeft == weapDef->fuseTime)
            ps->launchTime = pm->cmd.serverTime;
        ps->grenadeTimeLeft -= pml->msec;
        BG_AddEvent(ps, EV_GRENADE_BLINK_WHILE_HOLDING, (uint8_t)weapon);
    }
    if (ps->grenadeTimeLeft > 0)
        return false;
    ps->grenadeTimeLeft = -1;
    if (weapDef->projExplosion != EXPLOSION_FLASHBANG)
        BG_AddEvent(ps, EV_GRENADE_SUICIDE, (uint8_t)ps->offHandIndex);
    if (ps->throwBackGrenadeOwner == ENTITYNUM_NONE)
        PM_WeaponUseAmmo(ps, weapon, 1);
    return true;
}

// Whether the player holds a grenade ready: the word at 0xFA of his entity state, the upper half of un2.
static void PM_SetGrenadeReady(const pmove_t *pm, bool ready)
{
    entityState_t *const s = bgs->getEntityState(bgs->getLocalClientNum(pm), pm->ps->clientNum);
    if (s)
        s->un2.anonymous = (s->un2.anonymous & 0xFFFF) | (ready ? 0x10000 : 0);
}

// jb_mp_s: 0x1021DB10
static void PM_Weapon_OffHandInit(playerState_t *ps)
{
    ps->weapFlags &= ~PWF_USING_OFFHAND;
    ps->weaponstate = WEAPON_OFFHAND_INIT;
    ps->weaponDelay = 0;
    ps->throwBackGrenadeOwner = ENTITYNUM_NONE;
    PM_ExitAimDownSight(ps);
    if (ps->weapon)
        PM_StartWeaponAnim(ps, CurrentWeaponDef(ps)->quickDropTime, 0, WEAP_QUICK_DROP);
    else
        ps->weaponTime = 100;
}

// jb_mp_s: 0x1021DA40
static void PM_Weapon_OffHandPrepare(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const WeaponDef *const weapDef = BG_GetWeaponDef(ps->offHandIndex);
    ps->weapFlags |= PWF_USING_OFFHAND;
    ps->weaponstate = WEAPON_OFFHAND_PREPARE;
    ps->weaponDelay = 0;
    PM_SetGrenadeReady(pm, true);
    if (ps->throwBackGrenadeOwner == ENTITYNUM_NONE)
    {
        BG_AddEvent(ps, EV_PREP_OFFHAND, (uint8_t)ps->offHandIndex);
        PM_StartWeaponAnim(ps, weapDef->iHoldFireTime, 0, WEAP_HOLD_FIRE);
    }
    else
    {
        PM_StartWeaponAnim(ps, weapDef->iHoldFireTime, 0, WEAP_ALTSWITCHTO);
    }
    OverrideProneMove(ps);
}

// jb_mp_s: 0x1021A180
static void PM_Weapon_OffHandHold(playerState_t *ps)
{
    ps->weapFlags |= PWF_USING_OFFHAND;
    ps->weaponstate = WEAPON_OFFHAND_START;
    ps->weaponTime = 0;
    ps->weaponDelay = 0;
    if (ps->throwBackGrenadeOwner == ENTITYNUM_NONE)
        ps->grenadeTimeLeft = BG_GetWeaponDef(ps->offHandIndex)->fuseTime;
}

constexpr uint32_t OFFHAND_BUTTONS = BUTTON_FRAG | BUTTON_SMOKE;

// jb_mp_s: 0x1021D9B0
static void PM_Weapon_OffHandStart(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const WeaponDef *const weapDef = BG_GetWeaponDef(ps->offHandIndex);
    if (ps->grenadeTimeLeft > 0 && !weapDef->holdButtonToThrow && (pm->oldcmd.buttons & OFFHAND_BUTTONS) != 0 &&
        (pm->cmd.buttons & OFFHAND_BUTTONS) != 0)
    {
        ps->weaponDelay = 1;
        return;
    }
    ps->weaponstate = WEAPON_OFFHAND_HOLD;
    ps->weapFlags |= PWF_USING_OFFHAND;
    ps->weaponDelay = weapDef->iFireDelay;
    PM_StartWeaponAnim(ps, weapDef->iFireTime, weapDef->iFireAnimTime, WEAP_ATTACK);
}

// jb_mp_s: 0x1021B970
static void PM_Weapon_OffHand(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    BG_AddEvent(ps, EV_USE_OFFHAND, (uint8_t)ps->offHandIndex);
    if (ps->throwBackGrenadeOwner == ENTITYNUM_NONE)
    {
        if (BG_WeaponAmmo(ps, ps->offHandIndex))
            PM_WeaponUseAmmo(ps, ps->offHandIndex, 1);
        else
            BG_AddEvent(ps, EV_EMPTY_OFFHAND, 0);
    }
    ps->weapFlags |= PWF_USING_OFFHAND;
    ps->weaponstate = WEAPON_OFFHAND;
    PM_SetGrenadeReady(pm, false);
}

// jb_mp_s: 0x1021D940
static void PM_Weapon_OffHandEnd(playerState_t *ps)
{
    if (ps->weapon)
    {
        const WeaponDef *const weapDef = CurrentWeaponDef(ps);
        ps->weaponDelay = 0;
        BG_SetWeaponConditions(ps->clientNum, weapDef);
        PM_StartWeaponAnim(ps, weapDef->quickRaiseTime, 0, WEAP_QUICK_RAISE);
    }
    else
    {
        ps->weaponTime = 0;
        ps->weaponDelay = 1;
    }
    ps->weapFlags &= ~PWF_USING_OFFHAND;
    ps->pm_flags &= ~PMF_PRONEMOVE_OVERRIDDEN;
    ps->throwBackGrenadeTimeLeft = 0;
    ps->throwBackGrenadeOwner = ENTITYNUM_NONE;
    ps->weaponstate = WEAPON_OFFHAND_END;
}

// jb_mp_s: 0x1021ABF0
static bool PM_IsThrowingGrenadeWeapon(const pmove_t *pm)
{
    const int32_t weapon = pm->ps->weapon;
    if (!weapon)
        return false;
    const WeaponDef *const weapDef = BG_GetWeaponDef(weapon);
    return weapDef->weapType == WEAPTYPE_GRENADE && !weapDef->holdButtonToThrow &&
        (pm->cmd.buttons & PM_GetWeaponFireButton(weapon)) != 0;
}

// jb_mp_s: 0x1021ED80
static void PM_Weapon_CheckForOffHand(pmove_t *pm)
{
    constexpr uint32_t PWF_THROW_OFFHAND = 0x8000; // my name: asked for by the game

    playerState_t *const ps = pm->ps;
    if ((ps->eFlags & EF_TURRET_ACTIVE) != 0 || (ps->weapFlags & PWF_DISABLE_WEAPONS) != 0 ||
        (ps->pm_flags & PMF_SPRINTING) != 0 || PM_IsThrowingGrenadeWeapon(pm))
        return;
    const int32_t state = ps->weaponstate;
    if ((state >= WEAPON_OFFHAND_INIT && state <= WEAPON_OFFHAND) || IsUsingNightVision(state) || IsRaising(state) ||
        IsDropping(state))
        return;
    if (BG_IsWeaponValid(ps, pm->cmd.offHandIndex))
        ps->offHandIndex = pm->cmd.offHandIndex;
    if ((pm->cmd.buttons & BUTTON_FRAG) == 0 && (ps->weapFlags & PWF_THROW_OFFHAND) == 0)
        return;
    ps->weapFlags &= ~PWF_THROW_OFFHAND;
    if (!Cover_CanThrowGrenade(ps))
        return;
    if (!ps->offHandIndex)
    {
        BG_AddEvent(ps, EV_EMPTY_OFFHAND, 0);
        return;
    }

    BG_AddEvent(ps, EV_SWITCH_OFFHAND, (uint8_t)ps->offHandIndex);
    if (ps->throwBackGrenadeTimeLeft <= 0 && BG_WeaponAmmo(ps, ps->offHandIndex) <= 0)
        return;
    const WeaponDef *const weapDef = BG_GetWeaponDef(ps->offHandIndex);
    if (weapDef->weapType != WEAPTYPE_GRENADE)
        BG_Error("[%s] Only grenades are currently supported for off hand use\n", weapDef->szInternalName);
    if (weapDef->inventoryType != WEAPINVENTORY_OFFHAND)
        BG_Error("[%s] No offhand class set\n", weapDef->szInternalName);
    if (ps->cursorHintEntIndex == ENTITYNUM_NONE && (!ps->weapon || ps->weaponstate == WEAPON_OFFHAND_END))
        PM_Weapon_OffHandPrepare(pm);
    else
        PM_Weapon_OffHandInit(ps);
}

// jb_mp_s: 0x1021ECC0. Lets go of a grenade that is only thrown while its button is held.
void PM_Weapon_CheckForGrenadeThrowCancel(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    if (ps->weaponstate == WEAPON_OFFHAND_PREPARE)
    {
        if (BG_GetWeaponDef(ps->offHandIndex)->holdButtonToThrow && (pm->cmd.buttons & OFFHAND_BUTTONS) == 0)
            PM_Weapon_OffHandEnd(ps);
        return;
    }
    if (!ps->weapon || ps->weaponstate != WEAPON_FIRING)
        return;
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (weapDef->weapType == WEAPTYPE_GRENADE && weapDef->holdButtonToThrow &&
        (pm->cmd.buttons & BUTTON_ATTACK) == 0 && std::strcmp(weapDef->szInternalName, "proxmine_mp"))
    {
        PM_ResetWeaponState(ps);
        PM_StartWeaponAnim(ps, ps->weaponTime, 0, WEAP_FORCE_IDLE);
    }
}

// jb_mp_s: 0x1021A130. false for a proximity mine in the hand: the state machine leaves it alone.
static bool PM_Weapon_CheckForProxmine(const playerState_t *ps)
{
    return !ps->weapon || IsDropping(ps->weaponstate) || ps->weaponstate == WEAPON_RAISING_SILENCER_ON ||
        ps->weaponstate == WEAPON_RAISING_SILENCER_OFF ||
        std::strcmp(CurrentWeaponDef(ps)->szInternalName, "proxmine_mp") != 0;
}

// jb_mp_s: 0x1021D820
static void PM_Weapon_CheckForDetonation(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    if (!ps->weapon)
        return;
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (weapDef->weapType != WEAPTYPE_GRENADE || !weapDef->hasDetonator)
        return;
    const int32_t state = ps->weaponstate;
    if (state == WEAPON_DETONATING || BG_IsReloading(state) || state == WEAPON_FIRING ||
        state == WEAPON_RECHAMBERING || IsBusy(state) || (pm->cmd.buttons & BUTTON_ATTACK) == 0)
        return;
    ps->weaponstate = WEAPON_DETONATING;
    ps->weaponDelay = weapDef->iDetonateDelay;
    PM_StartWeaponAnim(ps, weapDef->iDetonateTime, 0, WEAP_DETONATE);
}

// ---- night vision and sprinting ----

// jb_mp_s: 0x1021D6A0
static void PM_Weapon_CheckForNightVision(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if ((pm->oldcmd.buttons & BUTTON_NIGHTVISION) != 0 || (pm->cmd.buttons & BUTTON_NIGHTVISION) == 0 ||
        BG_IsReloading(ps->weaponstate) || IsBusy(ps->weaponstate))
        return;
    BG_AddEvent(ps, EV_RESET_ADS, 0);
    if ((ps->weapFlags & PWF_NIGHTVISION_ON) != 0)
    {
        ps->weapFlags &= ~PWF_NIGHTVISION_ON;
        ps->weaponstate = WEAPON_NIGHTVISION_REMOVE;
        PM_StartWeaponAnim(ps, weapDef->nightVisionRemoveTime, 0, WEAP_NIGHTVISION_REMOVE);
        BG_AddEvent(ps, EV_NIGHTVISION_REMOVE, 0);
    }
    else
    {
        ps->weapFlags |= PWF_NIGHTVISION_ON;
        ps->weaponstate = WEAPON_NIGHTVISION_WEAR;
        PM_StartWeaponAnim(ps, weapDef->nightVisionWearTime, 0, WEAP_NIGHTVISION_WEAR);
        BG_AddEvent(ps, EV_NIGHTVISION_WEAR, 0);
    }
}

// jb_mp_s: 0x1021EB60, 0x1021D600, 0x1021D590
static void PM_Weapon_CheckForSprint(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const int32_t state = ps->weaponstate;
    if (!pm->cmd.weapon || BG_IsReloading(state) || state == WEAPON_FIRING || state == WEAPON_RECHAMBERING ||
        IsBusy(state))
        return;
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    const bool sprinting = (ps->pm_flags & PMF_SPRINTING) != 0;
    if (sprinting && (state < WEAPON_SPRINT_RAISE || state > WEAPON_SPRINT_DROP))
    {
        ps->weaponstate = WEAPON_SPRINT_RAISE;
        ps->weaponDelay = 0;
        PM_StartWeaponAnim(ps, weapDef->sprintInTime, 0, WEAP_SPRINT_IN);
    }
    else if (!sprinting && (state == WEAPON_SPRINT_RAISE || state == WEAPON_SPRINT_LOOP))
    {
        ps->weaponstate = WEAPON_SPRINT_DROP;
        ps->weaponDelay = 0;
        PM_StartWeaponAnim(ps, weapDef->sprintOutTime, 0, WEAP_SPRINT_OUT);
    }
}

// ---- firing ----

// jb_mp_s: 0x1021E0E0
static void PM_Weapon_StartFiring(playerState_t *ps, bool delayedAction)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (weapDef->weapType == WEAPTYPE_GRENADE)
    {
        if (!delayedAction)
        {
            if (ps->ammoclip[weapDef->iClipIndex])
            {
                ps->grenadeTimeLeft = weapDef->fuseTime;
                PM_StartWeaponAnim(ps, 0, 0, WEAP_HOLD_FIRE);
                BG_AddEvent(ps, EV_PULLBACK_WEAPON, (uint8_t)ps->weapon);
            }
            ps->weaponDelay = weapDef->iHoldFireTime;
            ps->weaponTime = 0;
        }
    }
    else
    {
        ps->weaponDelay = weapDef->iFireDelay;
        ps->weaponTime = (int32_t)((double)Cover_GetFireTimeScale(ps, weapDef) * (float)weapDef->iFireTime);
        if (weapDef->adsFireOnly)
            ps->weaponDelay = (int32_t)(1.0 / weapDef->fOOPosAnimLength[0] * (1.0 - ps->fWeaponPosFrac));
        if (weapDef->bBoltAction)
            SetBit(ps->weaponrechamber, ps->weapon);
        if (ps->weaponstate != WEAPON_FIRING)
        {
            const int32_t bullets = ps->fWeaponPosFrac < 1.0f ? weapDef->hipGunKickReducedKickBullets
                                                              : weapDef->adsGunKickReducedKickBullets;
            ps->weaponRestrictKickTime = weapDef->iFireDelay + weapDef->iFireTime * bullets;
        }
    }

    ps->weaponstate = WEAPON_FIRING;
    OverrideProneMove(ps);
    if (ps->curFireType)
    {
        if (!ps->weaponShotCount)
            ps->weapFlags &= ~PWF_BURST_REPRESSED;
        ps->weaponShotCount = std::min(ps->weaponShotCount + 1, 4);
    }
}

// jb_mp_s: 0x1021FB50. false: nothing to fire; reloads if it can.
static bool PM_Weapon_CheckFiringAmmo(playerState_t *ps)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    const int32_t needed = weapDef->weapClass != WEAPCLASS_PHONE;
    if (needed <= ps->ammoclip[weapDef->iClipIndex])
        return true;
    if (needed <= ps->ammo[weapDef->iAmmoIndex])
    {
        PM_BeginWeaponReload(ps);
        return false;
    }
    const bool isGrenade = weapDef->weapType == WEAPTYPE_GRENADE;
    if (!isGrenade)
        BG_AddEvent(ps, EV_NOAMMO, 0);
    ClearBit(ps->weaponrechamber, ps->weapon);
    if (!isGrenade)
        ps->weaponTime += 500;
    PM_ContinueWeaponAnim(ps, ps->weaponTime);
    return false;
}

// jb_mp_s: 0x1021E060
static void PM_Weapon_StartFireAnim(playerState_t *ps, int32_t weaponTime, int32_t animTime)
{
    const bool lastShot = !ps->ammoclip[CurrentWeaponDef(ps)->iClipIndex];
    if (ps->fWeaponPosFrac <= 0.75f)
        PM_StartWeaponAnim(ps, weaponTime, animTime, lastShot ? WEAP_ATTACK_LASTSHOT : WEAP_ATTACK);
    else
        PM_StartWeaponAnim(ps, weaponTime, animTime, lastShot ? WEAP_ADS_ATTACK_LASTSHOT : WEAP_ADS_ATTACK);
}

// jb_mp_s: 0x10220480
static void PM_Weapon_FireWeapon(playerState_t *ps, bool delayedAction)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (!PM_Weapon_CheckFiringAmmo(ps))
        return;
    PM_Weapon_StartFiring(ps, delayedAction);
    if (ps->weaponDelay)
        return;
    if (ps->ammoclip[weapDef->iClipIndex] != -1 && (ps->eFlags & EF_TURRET_ACTIVE) == 0)
        PM_WeaponUseAmmo(ps, ps->weapon, 1);
    if (weapDef->weapType == WEAPTYPE_GRENADE)
        ps->weaponTime = weapDef->iFireTime;
    PM_Weapon_StartFireAnim(ps, ps->weaponTime, weapDef->iFireAnimTime);
    BG_AddEvent(ps, ps->ammoclip[weapDef->iClipIndex] ? EV_FIRE_WEAPON : EV_FIRE_WEAPON_LASTSHOT, 0);
    PM_HoldBreathFire(ps);
    if (ps->fWeaponPosFrac != 1.0f)
        ps->aimSpreadScale = std::min((float)(weapDef->fHipSpreadFireAdd * 255.0 + ps->aimSpreadScale), 255.0f);
}

// jb_mp_s: 0x1021F100. true: the trigger is not pulled, back to ready.
static bool PM_Weapon_StopFiring(pmove_t *pm, bool delayedAction)
{
    playerState_t *const ps = pm->ps;
    const bool pressed = (pm->cmd.buttons & PM_GetWeaponFireButton(ps->weapon)) != 0;
    if ((pressed && Cover_CanFire(ps)) || delayedAction || PM_Weapon_IsBurstFiring(ps))
        return false;
    if (ps->weaponstate == WEAPON_FIRING)
        PM_ContinueWeaponAnim(ps, ps->weaponTime);
    ps->weaponstate = WEAPON_READY;
    return true;
}

// jb_mp_s: 0x102202F0
static bool PM_Weapon_CheckForRechamber(playerState_t *ps, bool delayedAction)
{
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    if (BG_IsUsingOffhand(ps->weaponstate) || !weapDef->bBoltAction || !TestBit(ps->weaponrechamber, ps->weapon))
        return false;
    if (ps->weaponstate == WEAPON_RECHAMBERING && delayedAction)
    {
        ClearBit(ps->weaponrechamber, ps->weapon);
        BG_AddEvent(ps, EV_EJECT_BRASS, 0);
        if (ps->weaponTime)
            return true;
    }
    else if (ps->weaponTime && (ps->weaponstate == WEAPON_FIRING || ps->weaponstate == WEAPON_RECHAMBERING ||
                                   BG_IsMeleeing(ps->weaponstate) || ps->weaponDelay))
    {
        return false;
    }
    if (ps->weaponstate == WEAPON_RECHAMBERING)
    {
        PM_Weapon_FinishRechamber(ps);
    }
    else if (ps->weaponstate == WEAPON_READY)
    {
        PM_StartWeaponAnim(ps, weapDef->iRechamberTime, 0,
            ps->fWeaponPosFrac <= 0.75f ? WEAP_RECHAMBER : WEAP_ADS_RECHAMBER);
        ps->weaponstate = WEAPON_RECHAMBERING;
        const bool hasBoltTime = weapDef->iRechamberBoltTime && weapDef->iRechamberBoltTime < weapDef->iRechamberTime;
        ps->weaponDelay = hasBoltTime ? weapDef->iRechamberBoltTime : 1;
        BG_AddEvent(ps, EV_RECHAMBER_WEAPON, 0);
    }
    return false;
}

// ---- time ----

// Two perks let time pass faster for reloads and shots.
static int32_t PM_Weapon_GetMsec(const playerState_t *ps, int32_t msec)
{
    float multiplier;
    if (BG_IsReloading(ps->weaponstate) && (ps->perks & PERK_FASTRELOAD) != 0)
        multiplier = bgv.perk_weapReloadMultiplier.value;
    else if ((ps->weaponstate == WEAPON_FIRING || ps->weaponstate == WEAPON_RECHAMBERING ||
                 BG_IsMeleeing(ps->weaponstate)) && (ps->perks & PERK_RATEOFFIRE) != 0)
        multiplier = bgv.perk_weapRateMultiplier.value;
    else
        return msec;
    if (multiplier == 0.0f)
        return std::max(ps->weaponTime, ps->weaponDelay);
    return SnapFloatToInt((float)((double)(float)msec / multiplier));
}

// The weapon time has run out. true: a burst is over and with it the work of this frame.
static bool PM_Weapon_FinishWeaponTime(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    const WeaponDef *const weapDef = CurrentWeaponDef(ps);
    const int32_t state = ps->weaponstate;
    if (state == WEAPON_FIRING && ps->curFireType >= WEAPON_FIRETYPE_BURSTFIRE2 &&
        ps->curFireType <= WEAPON_FIRETYPE_BURSTFIRE4 && !PM_Weapon_IsBurstFiring(ps))
    {
        const float cooldown = bgv.player_burstFireCooldown.value;
        ps->weaponTime = cooldown == 0.0f ? 1 : SnapFloatToInt((float)(cooldown * 1000.0));
        PM_ContinueWeaponAnim(ps, ps->weaponTime);
        ps->weaponstate = WEAPON_READY;
        return true;
    }

    const bool attack = (pm->cmd.buttons & BUTTON_ATTACK) != 0;
    const bool repressed = (ps->weapFlags & PWF_BURST_REPRESSED) != 0;
    const bool mustRelease = (!repressed && PM_Weapon_MaxShotsFired(ps)) ||
        (weapDef->weapType == WEAPTYPE_GRENADE && weapDef->holdButtonToThrow);
    if (!BG_IsUsingOffhand(state) && mustRelease && attack && ps->weapon == pm->cmd.weapon &&
        ps->ammoclip[weapDef->iClipIndex])
    {
        // Wait for the button
        ps->weaponTime = 1;
        if (BG_IsReloading(state))
        {
            ps->weaponTime = 0;
            ps->weaponShotCount = 0;
        }
        else if (state == WEAPON_RECHAMBERING)
        {
            PM_Weapon_FinishRechamber(ps);
        }
        else if (state == WEAPON_FIRING || BG_IsMeleeing(state))
        {
            PM_ContinueWeaponAnim(ps, 1);
            ps->weaponstate = WEAPON_READY;
        }
        return false;
    }

    if (state == WEAPON_DETONATING && !ps->weaponDelay && (pm->cmd.buttons & BUTTON_ADS) != 0)
    {
        PM_ContinueWeaponAnim(ps, 1);
        return false;
    }
    if ((!attack || repressed) && !PM_Weapon_IsBurstFiring(ps))
        ps->weaponShotCount = 0;
    ps->weaponTime = 0;
    return false;
}

// Counts down; true when it reaches 0 now.
static bool PM_Weapon_DropDelay(int32_t *delay, int32_t msec)
{
    if (!*delay)
        return false;
    *delay -= msec;
    if (*delay > 0)
        return false;
    *delay = 0;
    return true;
}

// jb_mp_s: 0x1021FC60. true: the delayed action of the state (the shot, the ammunition, the bolt) is due.
static bool PM_Weapon_WeaponTimeAdjust(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    if (ps->weaponRestrictKickTime > 0)
        ps->weaponRestrictKickTime = std::max(ps->weaponRestrictKickTime - pml->msec, 0);
    const int32_t msec = PM_Weapon_GetMsec(ps, pml->msec);
    if (ps->weaponTime)
    {
        ps->weaponTime -= msec;
        if (ps->weaponTime <= 0 && PM_Weapon_FinishWeaponTime(pm))
            return false;
    }

    // Blind fire from cover: the shot waits until the gun is over the edge
    const uint32_t coverFlags = ps->coverState.flags;
    if ((coverFlags & COVER_IN_COVER) != 0 && (coverFlags & COVER_MODE_DASH) == 0 && !Cover_CanFire(ps) &&
        ((pm->cmd.buttons & BUTTON_ATTACK) != 0 || ps->weaponDelay) && (coverFlags & 0x10000000) != 0 &&
        ps->weaponDelay < msec + 1)
        ps->weaponDelay = msec + 1;

    if (PM_Weapon_DropDelay(&ps->clipDropDelay, msec))
        PM_Weapon_EjectClip(ps);
    if (PM_Weapon_DropDelay(&ps->clipInsertDelay, msec))
    {
        const WeaponDef *const weapDef = CurrentWeaponDef(ps);
        ps->ammoshown[weapDef->iClipIndex] |= 1 << weapDef->iClipSize;
    }
    return PM_Weapon_DropDelay(&ps->weaponDelay, msec);
}

// What follows when the time of a state is over, or its delayed action is due.
static void PM_Weapon_RunState(pmove_t *pm, bool delayedAction)
{
    playerState_t *const ps = pm->ps;
    switch (ps->weaponstate)
    {
    case WEAPON_RAISING:
    case WEAPON_RAISING_ALTSWITCH:
    case WEAPON_RAISING_SILENCER_ON:
    case WEAPON_RAISING_SILENCER_OFF:
        PM_Weapon_FinishWeaponRaise(ps);
        break;
    case WEAPON_DROPPING:
    case WEAPON_DROPPING_QUICK:
        PM_Weapon_FinishWeaponChange(pm, ps->weaponstate == WEAPON_DROPPING_QUICK);
        break;
    case WEAPON_RELOADING:
    case WEAPON_RELOADING_INTERUPT:
        PM_Weapon_FinishReload(ps, delayedAction);
        break;
    case WEAPON_RELOAD_START:
    case WEAPON_RELOAD_START_INTERUPT:
        PM_Weapon_FinishReloadStart(ps, delayedAction);
        break;
    case WEAPON_RELOAD_END:
        PM_SetReady(ps, ps->weaponTime);
        PM_Weapon_ResetClipRotate(ps);
        break;
    case WEAPON_MELEE_WINDUP:
        PM_Weapon_MeleeInit(ps);
        break;
    case WEAPON_MELEE_INIT:
    case WEAPON_MELEE_SECOND_INIT:
        PM_Weapon_MeleeFire(ps);
        break;
    case WEAPON_MELEE_FIRE:
        if (PM_Weapon_HasSecondMelee(ps))
            PM_Weapon_MeleeInit(ps);
        else
            PM_Weapon_MeleeEnd(ps);
        break;
    case WEAPON_MELEE_SECOND_FIRE:
        PM_Weapon_MeleeEnd(ps);
        break;
    case WEAPON_MELEE_END:
    case WEAPON_OFFHAND_END:
    case WEAPON_SPRINT_DROP:
        PM_ResetWeaponState(ps);
        break;
    case WEAPON_OFFHAND_INIT:
        PM_Weapon_OffHandPrepare(pm);
        break;
    case WEAPON_OFFHAND_PREPARE:
        PM_Weapon_OffHandHold(ps);
        break;
    case WEAPON_OFFHAND_HOLD:
        PM_Weapon_OffHand(pm);
        break;
    case WEAPON_OFFHAND_START:
        PM_Weapon_OffHandStart(pm);
        break;
    case WEAPON_OFFHAND:
        PM_Weapon_OffHandEnd(ps);
        break;
    case WEAPON_DETONATING:
        // jb_mp_s: 0x1021EC50
        if (delayedAction)
            BG_AddEvent(ps, EV_DETONATE, 0);
        else
            PM_ResetWeaponState(ps);
        break;
    case WEAPON_SPRINT_RAISE:
        ps->weaponstate = WEAPON_SPRINT_LOOP;
        ps->weaponDelay = 0;
        PM_StartWeaponAnim(ps, 0, 0, WEAP_SPRINT_LOOP);
        break;
    case WEAPON_SPRINT_LOOP:
        break;
    case WEAPON_NIGHTVISION_WEAR:
    case WEAPON_NIGHTVISION_REMOVE:
        if (!ps->weaponTime)
            PM_SetReady(ps, 0);
        break;
    default:
        if (!ps->weapon || PM_Weapon_StopFiring(pm, delayedAction))
            break;
        if (delayedAction && PM_IsThrowingGrenadeWeapon(pm))
        {
            // jb_mp_s: 0x1021B820. A grenade in the hand waits until the button is let go
            ps->weaponDelay = 1;
            break;
        }
        if ((ps->pm_flags & (PMF_TIME_KNOCKBACK | PMF_FROZEN)) == 0 && (!IsInCover(ps) || Cover_CanFire(ps)))
            PM_Weapon_FireWeapon(ps, delayedAction);
        break;
    }
}

// jb_mp_s: 0x10220590
void PM_Weapon(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    if ((ps->pm_flags & PMF_UNKNOWN_40000) != 0)
        return;
    if (ps->pm_type >= PM_DEAD)
    {
        ps->weapon = 0;
        return;
    }
    if ((ps->pm_flags & PMF_RESPAWNED) != 0 || (ps->eFlags & EF_TURRET_ACTIVE) != 0)
        return;

    PM_UpdateAimDownSightLerp(pm, pml);
    PM_UpdateScopeZoom(pm);
    PM_UpdateHoldBreath(pm, pml);
    if (PM_UpdateGrenadeThrow(pm, pml))
        return;
    PM_Weapon_CheckForBurstRepress(pm);
    const bool delayedAction = PM_Weapon_WeaponTimeAdjust(pm, pml);
    if (!PM_Weapon_IsBurstFiring(ps))
    {
        PM_Weapon_CheckForNightVision(pm);
        PM_Weapon_CheckForSprint(pm);
        PM_Weapon_CheckForOffHand(pm);
        PM_Weapon_CheckForChangeWeapon(pm);
        PM_Weapon_CheckForReload(pm);
        PM_Weapon_CheckForMelee(pm);
        PM_Weapon_CheckForDetonation(pm);
        PM_Weapon_CheckForGrenadeThrowCancel(pm);
    }
    if (!PM_Weapon_CheckForProxmine(ps) || PM_Weapon_CheckForRechamber(ps, delayedAction))
        return;

    const bool crawling = (ps->pm_flags & PMF_PRONE) != 0 && (pm->cmd.forwardmove || pm->cmd.rightmove) &&
        ps->fWeaponPosFrac != 1.0f;
    if (crawling || BG_IsMeleeing(ps->weaponstate))
        ps->aimSpreadScale = 255.0f;
    if (delayedAction || (!ps->weaponTime && !ps->weaponDelay) || IsPhone(ps->weapon))
        PM_Weapon_RunState(pm, delayedAction);
}

} // namespace qos
