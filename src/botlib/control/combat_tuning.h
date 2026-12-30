#pragma once

#include "botlib/control/state.h"

namespace qos::bots
{
    struct Aim
    {
        static constexpr float teammateLineDot         = 0.9994f;
        static constexpr float errorVerticalShare      = 0.35f;
        static constexpr float maxLeadSec              = 0.08f;
        static constexpr float chestDrop               = 24.0f;
        static constexpr float fireConeDotHip          = 0.95f;
        static constexpr float fireConeDotAds          = 0.995f;
        static constexpr float dropNear                = 40.0f;
        static constexpr float dropFar                 = 55.0f;
        static constexpr float dropFarSq               = 800.0f * 800.0f;
        static constexpr float dropLowSkill            = 10.0f;
        static constexpr int   bodySkillMax            = 2;
        static constexpr int   breakMs                 = 300;
        static constexpr int   flickMs                 = 200;
        static constexpr float slowTurnStartDeg        = 100.0f;
        static constexpr float slowTurnMinShare        = 0.25f;
        static constexpr int   pitchHoldMinMs          = 500;
        static constexpr int   pitchHoldMaxMs          = 1000;
        static constexpr float postKillSweepDeg        = 3.0f;
        static constexpr float shellshockAimTime       = 1.0f;
        static constexpr float shooterTimeScaleFloor   = 0.3f;
        static constexpr float trueGateBodyUnits       = 60.0f;
        static constexpr float fireGateBodyUnits       = 15.0f;
        static constexpr float fireGateScaleBySkill[7] = { 3.0f, 2.8f, 2.6f, 2.4f, 2.2f, 2.1f, 2.0f };
    };

    struct Reaction
    {
        static constexpr float nearUnits        = 250.0f;
        static constexpr float farUnits         = 2000.0f;
        static constexpr float nearScale        = 0.5f;
        static constexpr float farScale         = 1.5f;
        static constexpr int   floorNearMs      = 170;
        static constexpr int   floorFarMs       = 220;
        static constexpr int   reacquireBlindMs = 500;
        static constexpr float reacquireConeDot = 0.5f;
    };

    struct Notice
    {
        static constexpr float reactionShare       = 0.4f;
        static constexpr float runnerScale         = 1.5f;
        static constexpr float runnerSpeedSq       = 150.0f * 150.0f;
        static constexpr float crouchScale         = 0.6f;
        static constexpr float proneScale          = 0.4f;
        static constexpr float crouchViewHeightMax = 50.0f;
        static constexpr float proneViewHeightMax  = 25.0f;
    };

    struct Wobble
    {
        static constexpr float movingSpeedSq = 100.0f * 100.0f;
        static constexpr float movingScale   = 1.5f;
        static constexpr float adsScale      = 0.6f;
    };

    struct Noob
    {
        static constexpr float aimDropMin    = 10.0f;
        static constexpr float aimDropExtra  = 18.0f;
        static constexpr int   strafeDivisor = 3;
        static constexpr int   reloadPercent = 35;
    };

    struct Ads
    {
        static constexpr float onDot                = 0.985f;
        static constexpr float offDot               = 0.906f;
        static constexpr float fireReadyMin         = 0.85f;
        static constexpr float aimSpeedMulti        = 0.5f;
        static constexpr int   holdMs               = 1000;
        static constexpr int   holdSlopMs           = 500;
        static constexpr float closeHipRangeSq      = 350.0f * 350.0f;
        static constexpr float closeHipRangeRifleSq = 180.0f * 180.0f;
        static constexpr int   sightFlickerMs       = 100;
    };

    struct Prefire
    {
        static constexpr float closeRangeSq = 400.0f * 400.0f;
        static constexpr float readyMin     = 0.3f;
    };

    struct LostTarget
    {
        static constexpr int holdSpanMs     = 800;
        static constexpr int lookMaxMs      = 1200;
        static constexpr int spotGraceMs    = 300;
        static constexpr int adsSettleMs    = 300;
        static constexpr int adsMaxMs       = 1000;
        static constexpr int footworkHoldMs = 500;
    };

    struct Burst
    {
        static constexpr float sprayRangeSq = 300.0f * 300.0f;
        static constexpr float farRangeSq   = 800.0f * 800.0f;
        static constexpr int   farMinMs     = 150;
        static constexpr int   farMaxMs     = 300;
        static constexpr int   midMinMs     = 300;
        static constexpr int   midMaxMs     = 600;
        static constexpr int   gapMinMs     = 200;
        static constexpr int   gapMaxMs     = 450;
        static constexpr int   overRounds   = 1;
        static constexpr int   fingerMinMs  = 80;
        static constexpr int   fingerMaxMs  = 220;
    };

    struct Tap
    {
        static constexpr float rangeSq       = 1800.0f * 1800.0f;
        static constexpr int   disciplineMin = 50;
        static constexpr int   roundsMin     = 1;
        static constexpr int   roundsMax     = 3;
    };

    struct Kick
    {
        static constexpr int   stepMs          = 5;
        static constexpr float returnShare     = 0.06f;
        static constexpr float clampDeg        = 10.0f;
        static constexpr float adsThreshold    = 0.5f;
        static constexpr float yawControlShare = 0.25f;
    };

    struct Bloom
    {
        static constexpr float bodyMulti     = 2.0f;
        static constexpr float lowSkillShare = 0.25f;
        static constexpr int   crouchPercent = 15;
        static constexpr float bodyHalfWidth = 15.0f;
        static constexpr float overRest      = 1.5f;
    };

    struct ViewHeight
    {
        static constexpr float prone        = 11.0f;
        static constexpr float ducked       = 40.0f;
        static constexpr float stand        = 60.0f;
        static constexpr float proneEyeRise = 11.0f;
    };

    struct Health
    {
        static constexpr float full = 100.0f;
        static constexpr int   hide = 70;
        static constexpr int   low  = 35;
    };

    struct StyleChoice
    {
        static constexpr int   minMs            = 2500;
        static constexpr int   maxMs            = 5000;
        static constexpr float proneMinRangeSq  = 300.0f * 300.0f;
        static constexpr float proneYawLimitDeg = 45.0f;
    };

    struct Footwork
    {
        static constexpr float closeInOffShare        = 0.8f;
        static constexpr float backOffOffShare        = 1.4f;
        static constexpr float walkingFightOffShare   = 0.7f;
        static constexpr int   walkingFightNoSprintMs = 300;
        static constexpr int   breakOffPercent        = 20;
        static constexpr float ledgeDropUnits         = 60.0f;
    };

    struct Strafe
    {
        static constexpr int   amount         = 110;
        static constexpr float amountMinShare = 0.45f;
        static constexpr int   chanceFloor    = 15;
        static constexpr int   flipPercent    = 70;
        static constexpr int   flipMinMs      = 800;
        static constexpr int   framesMin      = 14;
        static constexpr int   rampFrames     = 3;
        static constexpr int   restFrames     = 30;
        static constexpr int   stallLimit     = 6;
        static constexpr float probe          = 26.0f;
        static constexpr float minSpeedSq     = 400.0f;
    };

    struct FightStep
    {
        static constexpr int         percent   = 12;
        static constexpr int         minFrames = 4;
        static constexpr int         maxFrames = 10;
        static constexpr signed char amount    = 48;
    };

    struct Panic
    {
        static constexpr int   percent = 35;
        static constexpr float rangeSq = 500.0f * 500.0f;
        static constexpr int   minMs   = 150;
        static constexpr int   maxMs   = 350;
    };

    struct Flinch
    {
        static constexpr int   crouchPercent = 8;
        static constexpr int   crouchMinMs   = 400;
        static constexpr int   crouchMaxMs   = 900;
        static constexpr int   flipPercent   = 50;
        static constexpr float pitchMinDeg   = 0.6f;
        static constexpr float pitchMaxDeg   = 3.0f;
        static constexpr float yawMaxDeg     = 1.5f;
        static constexpr float degPerDamage  = 0.08f;
    };

    struct DropShot
    {
        static constexpr int   beatMinMs = 150;
        static constexpr int   beatMaxMs = 300;
        static constexpr float rangeSq   = 700.0f * 700.0f;
        static constexpr int   holdMs    = 2500;
    };

    struct JumpShot
    {
        static constexpr int   beatMinMs       = 100;
        static constexpr int   beatMaxMs       = 200;
        static constexpr float rangeSq         = 500.0f * 500.0f;
        static constexpr int   frameCount      = 3;
        static constexpr float surpriseRangeSq = 400.0f * 400.0f;
        static constexpr int   surpriseScale   = 3;
    };

    struct Melee
    {
        static constexpr float rangeSq                 = 90.0f * 90.0f;
        static constexpr int   chancePercent           = 40;
        static constexpr int   gapMinMs                = 900;
        static constexpr int   gapMaxMs                = 1400;
        static constexpr int   gapSkillMs              = 50;
        static constexpr float chargeMinSq             = 64.0f * 64.0f;
        static constexpr float lungeRangeSq            = 128.0f * 128.0f;
        static constexpr float chaseRangeSq            = 700.0f * 700.0f;
        static constexpr float chaseSprintRangeSq      = 250.0f * 250.0f;
        static constexpr int   rushSprintAggressionMin = 45;
        static constexpr int   chargeStallLimit        = 20;
        static constexpr int   chargeRouteMs           = 4000;
    };

    struct Wallbang
    {
        static constexpr float maxRangeSq          = 1600.0f * 1600.0f;
        static constexpr float minShare            = 0.3f;
        static constexpr float openShare           = 0.99f;
        static constexpr int   minMs               = 500;
        static constexpr int   maxMs               = 1200;
        static constexpr int   percentBySkill[7]   = { 10, 20, 30, 40, 55, 70, 85 };
        static constexpr int   seeThroughProbeMask = 0x21FCF97B;
    };

    struct HeardWallbang
    {
        static constexpr int   freshMs    = 400;
        static constexpr int   cooldownMs = 4000;
        static constexpr float rangeSq    = 1000.0f * 1000.0f;
        static constexpr float tableMin   = 0.3f;
        static constexpr float fuzzUnits  = 24.0f;
    };

    struct Quickscope
    {
        static constexpr float scopeInDot       = 0.996f;
        static constexpr int   reactMinMs       = 350;
        static constexpr int   scopeMs          = 700;
        static constexpr int   scopeMaxMs       = 900;
        static constexpr int   beatMinMs        = 600;
        static constexpr int   beatMaxMs        = 1200;
        static constexpr int   beatSkillMs      = 50;
        static constexpr int   beatFloorMs      = 500;
        static constexpr int   missBeatMs       = 400;
        static constexpr int   missMax          = 3;
        static constexpr float downAmount       = 0.1f;
        static constexpr int   lostGraceMs      = 400;
        static constexpr int   inScopeFramesMin = 2;
        static constexpr int   inScopeFramesMax = 4;
        static constexpr float jumpRangeSq      = 300.0f * 300.0f;
        static constexpr float closeRange       = 150.0f;
        static constexpr float farRange         = 1000.0f;
    };

    struct Sniper
    {
        static constexpr int   settleMaxFrames     = 3;
        static constexpr float stillSpeed          = 20.0f;
        static constexpr float bodyHalfWidth       = 15.0f;
        static constexpr int   adsFallbackMs       = 400;
        static constexpr int   rescopeMs           = 2000;
        static constexpr int   scopedStrafeDivisor = 3;
        static constexpr int   boltCycleMs         = 1400;
        static constexpr int   boltMarginMs        = 300;
    };

    struct Reload
    {
        static constexpr int   chancePercent    = 20;
        static constexpr int   safeMs           = 1500;
        static constexpr int   afterHurtMs      = 1000;
        static constexpr int   lostDryMs        = 500;
        static constexpr int   guardMs          = 2600;
        static constexpr int   marginMs         = 300;
        static constexpr int   cancelPercent    = 20;
        static constexpr int   cancelSkillMin   = 3;
        static constexpr int   cancelDelayMinMs = 50;
        static constexpr int   cancelDelayMaxMs = 300;
        static constexpr int   topUpRounds      = 18;
        static constexpr float fasterReloadShare = 0.5625f;
        static constexpr float lowClipShare     = 0.3f;
        static constexpr int   lowClipSniper    = 3;
        static constexpr int   lowClipPistol    = 5;
        static constexpr int   lowClipShotgun   = 3;
    };

    struct WeaponSwap
    {
        static constexpr float rangeSq              = 400.0f * 400.0f;
        static constexpr float reachMulti           = 2.0f;
        static constexpr int   backMs               = 2500;
        static constexpr int   giveUpMs             = 2000;
        static constexpr int   edgeMs               = 300;
        static constexpr int   slopMs               = 500;
        static constexpr float closeSwitchRangeSq   = 250.0f * 250.0f;
        static constexpr int   closeSwitchPercent   = 35;
        static constexpr float lowClipSwitchRangeSq = 600.0f * 600.0f;
        static constexpr int   lowClipSwitchPercent = 40;
    };

    struct YySwap
    {
        static constexpr int periodFrameCount = 6;
        static constexpr int periodMinFrames  = 3;
        static constexpr int periodMaxFrames  = 8;
        static constexpr int repeatsMin       = 1;
        static constexpr int repeatsMax       = 2;
        static constexpr int gapMinMs         = 35000;
        static constexpr int gapMaxMs         = 65000;
        static constexpr int afterShotMinMs   = 1300;
        static constexpr int afterShotMaxMs   = 1900;
    };

    struct Throw
    {
        static constexpr float releaseErrorDeg  = 5.0f;
        static constexpr int   aimWaitMax       = 8;
        static constexpr int   overrunMaxFrames = 20;
        static constexpr float hiddenUnits      = 350.0f;
        static constexpr float pointRise        = 20.0f;
        static constexpr int   gapMinMs         = 4000;
        static constexpr int   gapMaxMs         = 8000;
        static constexpr float mateClearSq      = 350.0f * 350.0f;
        static constexpr int   closetSeenMax    = 8;
        static constexpr int   closetThrowScale = 2;
    };

    struct Grenade
    {
        static constexpr int   chancePercent     = 5;
        static constexpr int   cooldownMs        = 6000;
        static constexpr int   holdFrames        = 14;
        static constexpr int   followFrames      = 4;
        static constexpr int   minLostMs         = 400;
        static constexpr int   maxLostMs         = 3000;
        static constexpr float minRangeSq        = 350.0f * 350.0f;
        static constexpr float maxRangeSq        = 1000.0f * 1000.0f;
        static constexpr float upMin             = 12.0f;
        static constexpr float upMax             = 45.0f;
        static constexpr float upPerUnit         = 0.02f;
        static constexpr float upPerHeight       = 0.03f;
        static constexpr float liftMinDeg        = 3.0f;
        static constexpr float liftMaxDeg        = 8.0f;
        static constexpr float sightUnits        = 384.0f;
        static constexpr int   blockedMs         = 2000;
        static constexpr float gravityUnits      = 800.0f;
        static constexpr int   solveSteps        = 3;
        static constexpr float sightedRangeSq    = 800.0f * 800.0f;
        static constexpr int   sightedPerMille   = 3;
        static constexpr float sightedMaxSpeedSq = 60.0f * 60.0f;
    };

    struct Tactical
    {
        static constexpr int   chancePercent = 8;
        static constexpr int   cooldownMs    = 10000;
        static constexpr int   holdFrames    = 6;
        static constexpr float minRangeSq    = 300.0f * 300.0f;
        static constexpr float maxRangeSq    = 900.0f * 900.0f;
        static constexpr float pushRangeSq   = 800.0f * 800.0f;
        static constexpr int   pushPercent   = 60;
    };

    struct Utility
    {
        static constexpr int   checkMs             = 700;
        static constexpr int   throwPercent        = 18;
        static constexpr float minUnits            = 350.0f;
        static constexpr float maxUnits            = 1000.0f;
        static constexpr int   heardFreshMs        = 1500;
        static constexpr float heardFuzzUnits      = 120.0f;
        static constexpr int   intelFreshMs        = 3000;
        static constexpr int   openingThrowPercent = 45;
        static constexpr int   openingThrowMs      = 25000;
    };

    struct Equipment
    {
        static constexpr int   checkMs       = 1500;
        static constexpr int   percent       = 60;
        static constexpr int   minHoldLeftMs = 3000;
        static constexpr int   turnFrames    = 14;
        static constexpr int   pressFrames   = 4;
        static constexpr float plantPitchDeg = 5.0f;
        static constexpr float plantUnits    = 275.0f;
        static constexpr int   giveUpMs      = 2000;
    };

    struct ExplosiveShot
    {
        static constexpr int   checkMs          = 600;
        static constexpr int   durationMs       = 2500;
        static constexpr float coneDot          = 0.9995f;
        static constexpr int   skipMs           = 30000;
        static constexpr float coverThreatUnits = 600.0f;
    };

    struct KillCam
    {
        static constexpr int skipStartMs       = 1200;
        static constexpr int skipStartJitterMs = 1300;
        static constexpr int skipPercent       = 70;
        static constexpr int watchMs           = 7000;
    };
}
