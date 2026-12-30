#pragma once

#include "botlib/control/state.h"

namespace qos::bots
{
    struct Behind
    {
        static constexpr float dot               = -0.2f;
        static constexpr float units             = 10.0f;
        static constexpr float penaltySq         = 80.0f * 80.0f;
        static constexpr int   huntWeightPercent = 35;
    };

    struct Pursuit
    {
        static constexpr float maxDistSq  = 700.0f * 700.0f;
        static constexpr int   durationMs = 2500;
    };

    struct Hunt
    {
        static constexpr float nearUnits     = 1000.0f;
        static constexpr float maxUnits      = 3000.0f;
        static constexpr float replanMoveSq  = 900.0f * 900.0f;
        static constexpr int   shotMemoryMs  = 8000;
        static constexpr float shotFuzzUnits = 150.0f;
        static constexpr float driftMaxUnits = 500.0f;
        static constexpr int   driftFullMs   = 20000;
        static constexpr float dryRangeSq    = 300.0f * 300.0f;
        static constexpr int   dryMinAgeMs   = 1500;
        static constexpr int   goalChoices   = 5;
        static constexpr float goalSpreadSq  = 250.0f * 250.0f;
    };

    struct Callout
    {
        static constexpr int   delayMinMs   = 1500;
        static constexpr int   delayMaxMs   = 3000;
        static constexpr float fuzzMinUnits = 100.0f;
        static constexpr float fuzzMaxUnits = 300.0f;
    };

    struct Contact
    {
        static constexpr int   memoryMs = 20000;
        static constexpr float rangeSq  = 1200.0f * 1200.0f;
    };

    struct Roam
    {
        static constexpr float minSq         = 500.0f * 500.0f;
        static constexpr float maxSq         = 2000.0f * 2000.0f;
        static constexpr int   goalTries     = 64;
        static constexpr float shareRadiusSq = 300.0f * 300.0f;
    };

    struct Opening
    {
        static constexpr int   durationMs  = 15000;
        static constexpr float spreadSq    = 800.0f * 800.0f;
        static constexpr int   spreadTries = 48;
    };

    struct CoverSpot
    {
        static constexpr float searchSq            = 900.0f * 900.0f;
        static constexpr int   candidates          = 12;
        static constexpr float minMoveUnits        = 150.0f;
        static constexpr int   threatPenetrateType = 2;
        static constexpr float shareMax            = 0.2f;
        static constexpr float wallReachUnits      = 64.0f;
        static constexpr int   wallShareMax        = 64;
        static constexpr float lowOpenUnits        = 256.0f;
    };

    struct Exposure
    {
        static constexpr float cost                = 40.0f;
        static constexpr int   memoryMs            = 10000;
        static constexpr int   clientAreaRefreshMs = 250;
    };

    struct ThreatLook
    {
        static constexpr float minUnits     = 300.0f;
        static constexpr float maxUnits     = 2500.0f;
        static constexpr float knownRangeSq = 600.0f * 600.0f;
        static constexpr float knownScale   = 4.0f;
        static constexpr float weight       = 2.0f;
    };

    struct SniperSight
    {
        static constexpr float minUnits = 1000.0f;
        static constexpr float maxUnits = 8000.0f;
    };

    struct HoldSpot
    {
        static constexpr float frontConeDeg         = 90.0f;
        static constexpr float coverBonus           = 1.3f;
        static constexpr float minAreaScore         = 20.0f;
        static constexpr int   minLinks             = 5;
        static constexpr int   minSeen              = 2;
        static constexpr int   poolSize             = 32;
        static constexpr int   candidates           = 8;
        static constexpr int   candidateTries       = 40;
        static constexpr int   samples              = 4;
        static constexpr int   sampleTries          = 14;
        static constexpr float sampleMinUnits       = 500.0f;
        static constexpr float sampleMaxUnits       = 1400.0f;
        static constexpr float watchConeDeg         = 60.0f;
        static constexpr float watchedAreaShare     = 0.35f;
        static constexpr float relocateSpacingUnits = 400.0f;
    };

    struct Flank
    {
        static constexpr float nodeCost       = 30.0f;
        static constexpr float freeUnits      = 600.0f;
        static constexpr int   flankerPercent = 80;
        static constexpr float attackNodeCost = 20.0f;
    };

    struct Search
    {
        static constexpr float radiusUnits = 900.0f;
        static constexpr int   durationMs  = 20000;
    };

    struct SeeingNode
    {
        static constexpr int   candidates = 8;
        static constexpr float reachUnits = 400.0f;
        static constexpr float eyeRise    = 40.0f;
    };

    struct SneakWindow
    {
        static constexpr int heardMs = 3000;
        static constexpr int intelMs = 4000;
    };

    struct HiddenSpot
    {
        static constexpr float spacingUnits = 250.0f;
        static constexpr float riseUnits    = 120.0f;
    };

    struct LookDirection
    {
        static constexpr int   yawSamples    = 8;
        static constexpr float openFarUnits  = 600.0f;
        static constexpr float openNearUnits = 250.0f;
        static constexpr float frontWeight   = 2.0f;
    };

    struct Playable
    {
        static constexpr float probeUnits = 400.0f;
        static constexpr float nodeSq     = 250.0f * 250.0f;
        static constexpr float nodeDz     = 300.0f;
    };

    struct RouteStart
    {
        static constexpr float riseMaxUnits   = 24.0f;
        static constexpr float stairRiseUnits = 18.0f;
        static constexpr float stairSlope     = 0.35f;
    };

    struct NodeCost
    {
        static constexpr int   laneLinks         = 4;
        static constexpr int   laneGoalLinks     = 3;
        static constexpr int   openLinks         = 7;
        static constexpr float narrowLinkPenalty = 70.0f;
        static constexpr float wallHugPenalty    = 90.0f;
        static constexpr float neighbourHugShare = 0.6f;
        static constexpr float deadEndPenalty    = 300.0f;
        static constexpr float crouchPenalty     = 120.0f;
        static constexpr float pronePenalty      = 300.0f;
        static constexpr float climbPenalty      = 90.0f;
        static constexpr float ledgePenalty      = 260.0f;
    };

    struct FollowGoal
    {
        static constexpr float maxUnits     = 500.0f;
        static constexpr float riseUnits    = 80.0f;
        static constexpr float replanMoveSq = 600.0f * 600.0f;
    };

    struct StuckHeat
    {
        static constexpr float amount         = 1500.0f;
        static constexpr float decayPerSecond = 0.98f;
    };

    struct TrapCost
    {
        static constexpr float escalation       = 1.5f;
        static constexpr float floor            = 50.0f;
        static constexpr int   cap              = 64;
        static constexpr int   deadLinkFailures = 4;
        static constexpr float deadLinkPenalty  = 1000000.0f;
        static constexpr int   deadNodeLinks    = 2;
        static constexpr float deadNodePenalty  = 1000000.0f;
        static constexpr int   siblingMax       = 12;
        static constexpr float siblingUnits     = 48.0f;
    };
}
