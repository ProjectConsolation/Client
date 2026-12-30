#pragma once

#include "botlib/control/state.h"

namespace qos::bots
{
    enum LadderState
    {
        LadderStateUp   = 2,
        LadderStateDown = 3,
    };

    struct RouteSmoothing
    {
        static constexpr float reachSq             = 200.0f * 200.0f;
        static constexpr int   lookNodes           = 3;
        static constexpr int   recheckFrames       = 4;
        static constexpr float flatDz              = 12.0f;
        static constexpr float lineHoldUnits       = 18.0f;
        static constexpr float lineLookAheadUnits  = 48.0f;
        static constexpr int   startCandidateCount = 6;
        static constexpr float startSearchSq       = 300.0f * 300.0f;
        static constexpr int   repathGapFrames     = 4;
    };

    struct Alert
    {
        static constexpr int   checkFrames = 3;
        static constexpr float aheadDot    = 0.9f;
        static constexpr int   holdMs      = 2500;
        static constexpr float walkScale   = 0.75f;
        static constexpr int   cautionMin  = 65;
    };

    struct Sprint
    {
        static constexpr int   windowMinMs   = 2500;
        static constexpr int   windowMaxMs   = 5000;
        static constexpr int   restMinMs     = 500;
        static constexpr int   restMaxMs     = 1100;
        static constexpr float headWanderDeg = 3.0f;
        static constexpr float straightDot   = 0.5f;
        static constexpr int   lookNodes     = 3;
        static constexpr float alignDeg      = 15.0f;
        static constexpr int   meleePercent  = 95;
    };

    struct Arrive
    {
        static constexpr float radiusSq         = 48.0f * 48.0f;
        static constexpr float sweepDeg         = 60.0f;
        static constexpr int   sweepPeriodMs    = 2400;
        static constexpr float ladderFootSq     = 16.0f * 16.0f;
        static constexpr float pursuitSq        = 60.0f * 60.0f;
        static constexpr float climbDz          = 16.0f;
        static constexpr float stairDz          = 14.0f;
        static constexpr float stairRiseMin     = 18.0f;
        static constexpr float stairSlopeMin    = 0.35f;
        static constexpr float belowNodeDz      = 18.0f;
        static constexpr float belowNodeSlope   = 0.5f;
        static constexpr float fellBelowRouteDz = 24.0f;
    };

    struct Stuck
    {
        static constexpr float moveSq            = 4.0f * 4.0f;
        static constexpr float proneMoveSq       = 0.5f * 0.5f;
        static constexpr float slowMoveSq        = 1.5f * 1.5f;
        static constexpr int   frameLimit        = 20;
        static constexpr float heatMinUnits      = 90.0f;
        static constexpr int   stanceGraceFrames = 14;
        static constexpr int   avoidNodeMs       = 20000;
    };

    struct Rescue
    {
        static constexpr int   repeats         = 10;
        static constexpr int   repeatsOffGraph = 20;
        static constexpr float spotSq          = 120.0f * 120.0f;
        static constexpr int   windowMs        = 8000;
    };

    struct Escape
    {
        static constexpr int   repeatMin   = 2;
        static constexpr int   directions  = 8;
        static constexpr int   durationMs  = 700;
        static constexpr float probeUnits  = 96.0f;
        static constexpr float probeHeight = 30.0f;
    };

    struct OffGraph
    {
        static constexpr int   recheckFrames = 10;
        static constexpr float distSq        = 200.0f * 200.0f;
    };

    struct Steer
    {
        static constexpr float angleDeg        = 35.0f;
        static constexpr int   framesMin       = 16;
        static constexpr int   framesSpan      = 24;
        static constexpr int   pathFrames      = 10;
        static constexpr int   sidestepFrames  = 6;
        static constexpr int   coastFrames     = 3;
        static constexpr float bodyAheadDistSq = 56.0f * 56.0f;
        static constexpr float bodyAheadDot    = 0.6f;
    };

    struct Sneak
    {
        static constexpr int   checkMs                = 500;
        static constexpr float rangeUnits             = 700.0f;
        static constexpr int   basePercent            = 40;
        static constexpr int   crouchPercent          = 30;
        static constexpr float exposureCautionDivisor = 60.0f;
    };

    struct Glance
    {
        static constexpr int   gapMinMs    = 800;
        static constexpr int   gapMaxMs    = 2000;
        static constexpr int   holdMinMs   = 700;
        static constexpr int   holdMaxMs   = 1800;
        static constexpr float yawMinDeg   = 35.0f;
        static constexpr float yawMaxDeg   = 100.0f;
        static constexpr float openUnits   = 350.0f;
        static constexpr float fallbackDeg = 45.0f;
    };

    struct ThreatGlance
    {
        static constexpr float minDeg    = 10.0f;
        static constexpr float maxDeg    = 110.0f;
        static constexpr float openUnits = 500.0f;
        static constexpr int   holdMinMs = 700;
        static constexpr int   holdMaxMs = 1500;
    };

    struct HuntFace
    {
        static constexpr int   knownMs   = 4000;
        static constexpr float rangeSq   = 900.0f * 900.0f;
        static constexpr float maxOffDeg = 100.0f;
        static constexpr float openUnits = 250.0f;
    };

    struct FollowLook
    {
        static constexpr int   minMs     = 3000;
        static constexpr int   maxMs     = 6000;
        static constexpr float openUnits = 300.0f;
    };

    struct Hop
    {
        static constexpr int   checkMs    = 1000;
        static constexpr int   percent    = 3;
        static constexpr float maxRise    = 24.0f;
        static constexpr float clearUnits = 96.0f;
        static constexpr float minSpeed   = 150.0f;
    };

    struct YieldToMate
    {
        static constexpr int   durationMs   = 700;
        static constexpr float rangeSq      = 90.0f * 90.0f;
        static constexpr float heightUnits  = 60.0f;
        static constexpr float stillSpeedSq = 60.0f * 60.0f;
        static constexpr float mateSpeed    = 80.0f;
        static constexpr float headingDot   = 0.7f;
        static constexpr float stepUnits    = 48.0f;
    };

    struct WalkLook
    {
        static constexpr int   aheadNodes    = 14;
        static constexpr int   recheckFrames = 5;
        static constexpr int   traces        = 4;
        static constexpr float maxSq         = 800.0f * 800.0f;
        static constexpr float coneDeg       = 60.0f;
        static constexpr float leadDeg       = 30.0f;
        static constexpr float leadMaxDeg    = 40.0f;
    };

    struct WalkPitch
    {
        static constexpr float minDeg      = 1.0f;
        static constexpr float maxDeg      = 8.0f;
        static constexpr float steadyShare = 0.6f;
        static constexpr int   gapMinMs    = 3000;
        static constexpr int   gapMaxMs    = 6000;
        static constexpr float deadbandDeg = 3.0f;
    };

    struct Ledge
    {
        static constexpr float probeReach         = 44.0f;
        static constexpr float lowFaceProbeHeight = 24.0f;
        static constexpr float dropRimUnits       = 90.0f;
        static constexpr float dropRimSpeed       = 40.0f;
        static constexpr int   dropRimHeldFrames  = 3;
        static constexpr float climbReachMargin   = 16.0f;
        static constexpr float climbFaceReachSq   = 160.0f * 160.0f;
    };

    struct NarrowGap
    {
        static constexpr float probeHeight    = 40.0f;
        static constexpr float probeReach     = 96.0f;
        static constexpr float lookAheadUnits = 40.0f;
        static constexpr float width          = 90.0f;
        static constexpr float hallWidth      = 160.0f;
    };

    struct WallKeep
    {
        static constexpr float keepUnits        = 48.0f;
        static constexpr float keepNodeSq       = 64.0f * 64.0f;
        static constexpr float lookAheadUnits   = 80.0f;
        static constexpr float maxCorrectionDeg = 20.0f;
    };

    struct WalkScale
    {
        static constexpr float min      = 0.92f;
        static constexpr int   gapMinMs = 1200;
        static constexpr int   gapMaxMs = 3000;
        static constexpr float queue    = 0.3f;
    };

    struct Pause
    {
        static constexpr int   gapMinMs       = 10000;
        static constexpr int   gapMaxMs       = 25000;
        static constexpr int   minMs          = 350;
        static constexpr int   maxMs          = 700;
        static constexpr int   chancePercent  = 12;
        static constexpr int   crouchPercent  = 25;
        static constexpr int   crouchMinMs    = 800;
        static constexpr int   crouchSpreadMs = 900;
        static constexpr float glanceMinDeg   = 30.0f;
        static constexpr float glanceMaxDeg   = 70.0f;
    };

    struct Corner
    {
        static constexpr int   slowFrames  = 5;
        static constexpr int   slowPercent = 35;
        static constexpr float walkScale   = 0.65f;
        static constexpr float leadDeg     = 70.0f;
    };

    struct TurnFirst
    {
        static constexpr float lookDeg   = 75.0f;
        static constexpr float stopDeg   = 110.0f;
        static constexpr float slowDeg   = 70.0f;
        static constexpr float walkScale = 0.35f;
    };

    struct Reveal
    {
        static constexpr int   lookNodes  = 6;
        static constexpr float minUnits   = 150.0f;
        static constexpr float maxUnits   = 1500.0f;
        static constexpr float coneDeg    = 75.0f;
        static constexpr int   minMembers = 3;
    };

    struct ShoulderCheck
    {
        static constexpr int   percent      = 8;
        static constexpr float frontSafeDeg = 70.0f;
        static constexpr float yawMinDeg    = 100.0f;
        static constexpr float yawMaxDeg    = 160.0f;
        static constexpr int   holdMinMs    = 400;
        static constexpr int   holdMaxMs    = 700;
    };

    struct Ladder
    {
        static constexpr float downSlack          = 8.0f;
        static constexpr float centerUnits        = 20.0f;
        static constexpr float climbPitchDeg      = -50.0f;
        static constexpr float climbMinRise       = 2.0f;
        static constexpr int   regrabMs           = 500;
        static constexpr int   stallLimit         = 8;
        static constexpr int   shuffleMs          = 800;
        static constexpr int   shuffleLimit       = 2;
        static constexpr float shuffleOffsets[3]  = { 16.0f, 32.0f, 48.0f };
        static constexpr float centreMaxUnits     = 32.0f;
        static constexpr float headroomUnits      = 56.0f;
        static constexpr int   exitMs             = 600;
        static constexpr int   jumpGapMs          = 1500;
        static constexpr float leaveRise          = 32.0f;
        static constexpr int   leaveFrames        = 10;
        static constexpr int   approachNoSprintMs = 400;
        static constexpr int   footJumpLimit      = 2;
        static constexpr float footJumpRise       = 20.0f;
        static constexpr float climberAboveUnits  = 40.0f;
        static constexpr float climberAboveRise   = 120.0f;
    };
}
