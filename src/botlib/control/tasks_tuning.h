#pragma once

#include "botlib/control/state.h"

namespace qos::bots
{
    struct HuntTask
    {
        static constexpr int retargetSpanMs = 20000;
        static constexpr int forcedMs       = 30000;
        static constexpr int revengeMinMs   = 14000;
        static constexpr int revengeSpanMs  = 12000;
        static constexpr int helpMs         = 15000;
    };

    struct HoldTask
    {
        static constexpr int   minMs              = 3500;
        static constexpr int   maxMs              = 7000;
        static constexpr int   sniperMinMs        = 6000;
        static constexpr int   sniperMaxMs        = 12000;
        static constexpr float searchMinUnits     = 400.0f;
        static constexpr float searchMaxUnits     = 1600.0f;
        static constexpr float spreadUnits        = 300.0f;
        static constexpr int   proneMinMs         = 4000;
        static constexpr int   pronePercent       = 20;
        static constexpr float proneEyeRise       = 11.0f;
        static constexpr float proneViewUnits     = 400.0f;
        static constexpr int   pickBasePercent    = 28;
        static constexpr int   anchorBasePercent  = 25;
        static constexpr int   camperExtraPercent = 15;
        static constexpr int   quickscoperPercent = 15;
        static constexpr int   arrivalPercent     = 45;
        static constexpr int   arrivalMinMs       = 2500;
        static constexpr int   arrivalMaxMs       = 6000;
    };

    struct HoldSweep
    {
        static constexpr float deg           = 20.0f;
        static constexpr float scopedDeg     = 8.0f;
        static constexpr float captureDeg    = 35.0f;
        static constexpr int   periodMs      = 9000;
        static constexpr float harmonic      = 2.7f;
        static constexpr float harmonicShare = 0.3f;
    };

    struct HoldGlance
    {
        static constexpr int   gapMinMs  = 2500;
        static constexpr int   gapMaxMs  = 5000;
        static constexpr int   holdMinMs = 500;
        static constexpr int   holdMaxMs = 1000;
        static constexpr float yawMinDeg = 30.0f;
        static constexpr float yawMaxDeg = 50.0f;
        static constexpr float openUnits = 300.0f;
    };

    struct Relocate
    {
        static constexpr int kills       = 2;
        static constexpr int killsSniper = 3;
        static constexpr int basePercent = 50;
        static constexpr int delayMinMs  = 400;
        static constexpr int delayMaxMs  = 1200;
    };

    struct CoverTask
    {
        static constexpr int holdMs       = 3000;
        static constexpr int sniperHoldMs = 9000;
    };

    struct FollowTask
    {
        static constexpr int   minMs     = 15000;
        static constexpr int   maxMs     = 30000;
        static constexpr float pickUnits = 1500.0f;
    };

    struct FlankRoam
    {
        static constexpr float minUnits = 1500.0f;
        static constexpr float maxUnits = 3000.0f;
        static constexpr int   tries    = 16;
    };

    struct Stopgap
    {
        static constexpr float keepSq = 300.0f * 300.0f;
        static constexpr int   roamMs = 3000;
    };

    struct TaskTiming
    {
        static constexpr int   restMs              = 2000;
        static constexpr int   overdueMs           = 90000;
        static constexpr int   failedTargetAvoidMs = 30000;
        static constexpr float carryOnMinSq        = 600.0f * 600.0f;
    };

    struct Defend
    {
        static constexpr int   holdMs       = 40000;
        static constexpr float spotMinUnits = 100.0f;
        static constexpr float spotMaxUnits = 500.0f;
    };

    struct ObjectiveTask
    {
        static constexpr int   checkMs           = 500;
        static constexpr float farUnits          = 1500.0f;
        static constexpr float approachMaxUnits  = 300.0f;
        static constexpr int   carrierMs         = 20000;
        static constexpr int   captureStayMs     = 30000;
        static constexpr float captureTouchUnits = 64.0f;
        static constexpr int   bondPlayerType    = 6;
    };

    struct UseTask
    {
        static constexpr int holdMs    = 30000;
        static constexpr int settleMs  = 150;
        static constexpr int retryMs   = 1800;
        static constexpr int releaseMs = 300;
        static constexpr int fightMs   = 2500;
    };

    struct Pickup
    {
        static constexpr int   checkMs        = 1000;
        static constexpr int   taskMs         = 15000;
        static constexpr int   holdMs         = 4000;
        static constexpr float touchUnits     = 16.0f;
        static constexpr float itemTouchUnits = 12.0f;
        static constexpr int   swapPressMs    = 600;
        static constexpr float swapReachUnits = 48.0f;
    };

    struct SpawnPush
    {
        static constexpr int basePercent = 25;
        static constexpr int durationMs  = 25000;
    };

    struct ArriveLook
    {
        static constexpr int minMs   = 500;
        static constexpr int maxMs   = 1200;
        static constexpr int percent = 60;
    };

    struct RoamStyle
    {
        static constexpr int   biasByArchetype[ArchetypeCount] = { 50, 80, 120, 150, 100, 100, 90, 40, 50, 130, 100, 50 };
        static constexpr float laneScaleMin                    = 0.8f;
        static constexpr float laneScaleMax                    = 1.3f;
    };
}
