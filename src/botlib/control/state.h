#pragma once

#include "botlib/bot_game.h"
#include "botlib/botcontrol.h"
#include "botlib/pregame.h"
#include "botlib/control/skill.h"
#include "botlib/control/personality.h"
#include "botlib/control/weapondata.h"
#include "botlib/navgen/navgen.h"

namespace qos::bots
{
    static constexpr float radToDeg = 57.295776f;
    static constexpr int serverFrameMs = 50;

    struct Vision
    {
        static constexpr float fenceSeeThroughSq = 500.0f * 500.0f;
        static constexpr float noticeWidthScale  = 1.0f;
        static constexpr float shinRise          = 12.0f;
        static constexpr float coverEyeRise      = 60.0f;
    };

    struct SharedTiming
    {
        static constexpr int intelMaxAgeMs     = 20000;
        static constexpr int alertMs           = 4000;
        static constexpr int coverCooldownMs   = 8000;
        static constexpr int noSprintAfterMs   = 700;
        static constexpr int huntPauseMs       = 8000;
        static constexpr int huntRetargetMinMs = 20000;
    };

    struct BotLimits
    {
        static constexpr int teams       = 3;
        static constexpr int pathNodes   = 320;
        static constexpr int avoidNodes  = 4;
        static constexpr int turnNotes   = 4;
        static constexpr int queuedTasks = 4;
        static constexpr int searchSpots = 3;
    };

    struct FollowDistance
    {
        static constexpr float standoffUnits = 220.0f;
        static constexpr float resumeUnits   = 360.0f;
        static constexpr float calmUnits     = 500.0f;
    };

    struct RouteHeat
    {
        static constexpr float visit          = 60.0f;
        static constexpr float plan           = 30.0f;
        static constexpr float decayPerSecond = 0.93f;
    };

    struct CasualCrouch
    {
        static constexpr int chancePercent = 4;
        static constexpr int holdMinMs     = 700;
        static constexpr int holdMaxMs     = 1600;
    };

    struct BotInput
    {
        bool isActive;
        int buttons;
        signed char forward;
        signed char right;
        unsigned short weapon;
        unsigned short offhandWeapon;
        float angles[3];
        float meleeYaw;
        unsigned char meleeDist;
        signed char selectedLocation[3];
        signed char remoteAngles[2];
        int serverTimeBias;
    };


    enum TaskKind
    {
        TaskNone = 0,
        TaskRoam,
        TaskHunt,
        TaskPush,
        TaskCover,
        TaskHold,
        TaskFollow,
        TaskCapture,
        TaskDefend,
        TaskDefuse,
        TaskPickup,
        TaskKindCount,
    };

    enum TaskPriority
    {
        PriorityNone  = 0,
        PriorityPlan  = 1,
        PriorityHear  = 2,
        PriorityHelp  = 3,
        PriorityObjective = 4,
        PriorityLost  = 5,
        PriorityCarry = 6,
        PriorityCover = 7,
    };

    struct Task
    {
        int kind;
        int priority;
        int client = -1;
        int node = -1;
        int objective = -1;
        int objectiveRole = 0;
        int entity = -1;
        bool isSwap = false;
        float point[3];
        float lookYaw;
        int until;
        int stage;
        int serial;
        const char* source;
    };

    enum SpawnStage
    {
        StageNone  = 0,
        StageTeam  = 1,
        StageClass = 2,
    };

    enum FightStyle
    {
        FightStrafe = 0,
        FightPlant  = 1,
        FightPush   = 2,
        FightProne  = 3,
        FightHide   = 4,
    };

    struct BotIdentity
    {
        int ping;
        int pingBase;
        int pingNextTick;
        int ordinal;
        Identity identity;
        unsigned short lastHeldWeapon;
        unsigned short lastAskedWeapon;
        bool meleeForced;

        int skillIndex;
        int baseSkillIndex;
        int skillSettingSeen;
        BotSkill skillRow;
        float reactionScale;
        float aimTimeScale;
        float aimErrorScale;
        int killsAtLastDeath;
        bool isTraced;
        float traceLastYaw;
        float traceLastPitch;
        int deathsWithoutKill;
        int dropshotPercent;
        int jumpshotPercent;
        Personality personality;
        Personality basePersonality;
        bool hasBasePersonality;
        Loadout loadout;
        int personalitySettingSeen;

        int lastAttacker = -1;
        bool hasDeathPos;
        float deathPos[3];

        int helpCooldownTime;
        int coverCooldownTime;
        int grenadeCooldownTime;
        int tacticalCooldownTime;
        int taskSerial;
        int leaveAtTime;

        SpawnStage spawnStage;
        int stageCountdown;
        int unassignedFrames;
        bool hasSpawnedOnce;
        bool wasAlive;
    };


    struct BotLife
    {
        BotInput input;

        short path[BotLimits::pathNodes];
        int pathLength;
        int pathIndex;
        float lastOrigin[2];
        int stuckFrames;
        int strafeDirection;
        int strafeCountdown;
        float approachBestSq;
        int approachStall;
        int avoidNodes[BotLimits::avoidNodes];
        int avoidNodeTimes[BotLimits::avoidNodes];
        int avoidNodeNext;
        float lastStuckPos[2];
        int lastStuckTime;
        int stuckRepeat;
        bool wasWalking;
        bool wasProne;
        int stanceGraceUntilTick;
        int repathNotBeforeTick;
        int worldHurtCount;
        int worldHurtTime;

        bool isOffGraph;
        int offGraphNode;
        int offGraphRecheckTick;
        int steerSide;
        int steerFrames;
        int jumpPulseUntilTick;
        float pursuitPoint[3];
        int pursuitUntilTime;
        bool isRoamer;
        int pathTaskSerial;
        int pathTaskKind;
        int huntReplanTime;
        int huntPauseUntilTime;
        float followMatePos[3];
        int goalNode = -1;
        int hopCheckTime;
        int glanceNextTime;
        int glanceUntilTime;
        float glanceYawDeg;

        Task task;
        Task interrupted;
        Task queue[BotLimits::queuedTasks];
        int queueCount;
        bool lifePlanned;
        int taskStartTime;
        int taskPickNotBeforeTime;
        int holdSweepStartTime;
        int holdGlanceUntilTime;
        float holdGlanceYawDeg;
        int holdGlanceNextTime;
        bool holdCrouched;
        bool holdProne;
        bool pauseCrouched;
        bool sneakCrouched;
        int grenadesThrown;
        int tacticalsThrown;

        const char* aiMode;
        const char* navMode;
        int lastAssistLogNode = -1;
        int scanEnemies;
        int scanInCone;
        int scanVisible;
        int scanRotation;

        int targetClient = -1;
        int traceTime;
        int noTraceTime;
        int fireHoldTime;
        bool wasFrozen;
        float lastSeenPos[3];
        float lastSeenFeetZ;
        float aimOffsetBase[3];
        int semiCooldown;
        int lastFireTime;
        int trackSampleTime;
        float trackSamplePos[3];
        int wideGateUntilTime;
        bool hasOpenedFire;
        int aimBreakNextTime;
        int aimBreakUntilTime;
        int flickUntilTime;
        float reactionJitter = 1.0f;
        int reloadCancelAtTime;
        float turnEase;
        float listenPitch;
        int sentButtons;
        int adsChangeTime;
        float lastCmdYaw;
        int crouchChangeTime;
        int proneChangeTime;
        int throwOverrunFrames;
        int throwAimWaitFrames;
        int stopgapGoal = -1;
        int confirmUntilTime;
        int flinchDamage;
        int lastFlinchTime;
        int adsFlipTimes[3];
        int adsFlipNext;
        int adsFlipLogTime;
        bool isInNarrowGap;
        const char* turnTags[BotLimits::turnNotes];
        float turnYaws[BotLimits::turnNotes];
        int turnCount;
        float gapCorrectionDeg;
        int pendingHelpTime;
        int pendingHelpAttacker;
        int pendingHelpFrom;
        float pendingHelpPoint[3];
        float flickOverYaw;
        float flickOverPitch;
        int meleeNextTime;
        int strafeTarget;
        int fightStepFrames;
        signed char fightStepForward;
        float kickComp[2];
        bool flinchPending;
        bool grenadeAtSeen;
        bool panicRolled;
        int panicUntilTime;
        float huntKnownPos[3];
        int huntKnownTime;
        int huntKnownClient = -1;
        float huntDriftYaw;
        int pauseUntilTime;
        int pauseNextTime;
        int cornerSlowUntilTick;
        int cornerPathIndex = -1;
        float walkScale;
        int walkScaleNextTime;
        int arriveLookUntilTime;
        int arriveLookStartTime;
        float arriveLookYaw;
        bool wasAlert;
        float lanePenaltyScale;
        int nextThrowTime;
        int hipCloseTarget = -1;
        FightStyle fightStyle;
        int yieldUntilTime;
        float followLookYaw;
        int followLookNextTime;
        int threatFaceClient = -1;
        bool facesThreat;
        float ladderFacingYaw;
        int ladderFacingTime;
        float ladderBestZ;
        int ladderStallFrames;
        int ladderShuffleSide;
        int ladderShuffleUntilTime;
        int ladderShuffles;
        int ladderFootJumps;
        float yieldYaw;
        bool isInHall;
        int fightStyleTarget = -1;
        int fightStyleUntilTime;
        int lostHoldMs;
        bool prefersHipClose;
        int footworkUntilTime;
        signed char footworkForward;
        signed char footworkRight;
        int chargeStallFrames;
        int chargeRouteUntilTime;
        float aimDrop;
        int pitchEndTime;
        int crouchEndTime;
        int grenadeThrowFrames;
        float grenadeYaw;
        float grenadePitch;
        int lastThrowBackOwner = -1;
        int throwBackRollOwner = -1;
        bool isThrowingBack;
        int throwBackPressTime;
        int useStartTime;
        int useInsideSince;
        int useRetryTime;
        int objectiveCheckTime;
        int pickupCheckTime;
        int grenadeEvadeLogTime;
        int pickupAvoidEntity;
        int pickupAvoidUntil;
        int pickupAvoidWeapon;
        int pickupAvoidWeaponUntil;
        int hazardShotEntity = -1;
        int hazardShotUntil;
        int hazardShotCheckTime;
        int hazardSkipEntity = -1;
        int hazardSkipUntil;
        int rimHeldFrames;
        int ladderLeaveFrames;
        int switchRollTarget = -2;
        int lastEnemySeenTime;
        int moodCheckTime;
        int moodFlags;
        int lifeStartTime;
        int utilityCheckTime;
        bool isOpeningThrowDone;
        int equipFrames;
        int equipCheckTime;
        int equipGiveUpTime;
        bool isEquipmentDone;
        int noobReloadTarget = -2;
        int quickscopeShotTime;
        int prevClipRounds;
        int reloadGuardUntilTime;
        int prevClipWeapon;
        int kickLoggedWeapon;
        float kickAngle[2];
        float kickVel[2];
        float kickAdsCenter;
        float kickHipCenter;
        bool isKickLifted;
        int deadSince;
        int skipCamNextTime;
        int skipCamTapFrames;
        int skipCamTaps;
        bool isBloomBlocked;
        int yyPeriodFrames;
        float walkPitchDeg;
        int walkPitchNextTime;
        int tacticalThrowFrames;
        int strafeRight;
        int strafeStallFrames;
        int strafeFlipTime;
        int smoothNode = -1;
        int smoothRecheckTick;
        int lookNode = -1;
        int lookRecheckTick;
        int yyFrames;
        int yyNextTime;
        unsigned short yyWeapon;
        unsigned short yySidearm;

        int lastDamageEvent;
        bool hasDamageBaseline;
        int hurtUntilTime;
        bool hurtScanPending;
        bool hasHurtBearing;
        float hurtBearingYaw;
        int hurtLookUntilTime;
        float listenYaw;
        int listenUntilTime;
        int listenNextTime;
        int flinchUntilTime;
        int hearCooldownTime;
        int switchNotBeforeTime;
        int shooterSwitchNotBeforeTime;

        int alertUntilTime;
        int alertSightedUntilTime;
        int alertCheckTick;
        int lostSpotOccludedSince;
        bool lostSpotDropped;
        int wallbangUntilTime;
        int wallbangTarget = -1;
        bool hasWallbangRoll;
        int flankSerial = -1;
        bool isFlanking;
        int searchAreas[BotLimits::searchSpots];
        int searchCount;
        int searchIndex;
        int searchSerial = -1;
        int searchUntilTime;
        bool hasRevealPoint;
        float revealPoint[3];
        int heardClient = -1;
        int heardTime;
        float heardBangPoint[3];
        int heardBangUntilTime;
        int heardBangNextTime;
        int settleFrames;
        bool wantsStillShot;
        bool isFollowWaiting;
        bool isNearFollowMate;
        signed char fightMoveForward;
        signed char fightMoveRight;
        int escapeUntilTime;
        float escapeYaw;
        bool escapeJumps;
        int holdKills;
        int holdKillsNode = -1;
        float relocateFrom[3];
        bool hasRelocateFrom;
        bool isSneaking;
        bool hasSneakRoll;
        int coastUntilTick;
        float lastTravelYaw;
        int sneakCheckTime;
        int noSprintUntilTime;
        int sprintWindowEndTime;
        bool wantSprint;
        bool wasSlow;

        bool stanceDecided;
        int dropUntilTime;
        int jumpshotFrames;

        int burstEndTime;
        bool isBurstFiring;
        int lingerUntilTime;
        int adsHoldUntilTime;
        int scopeUpTime;
        bool isClosingIn;
        bool isBackingOff;
        int lastFootworkSign;
        int footworkLogTime;
        int ladderJumpTime;
        int scopeDownUntilTime;
        int scopeMisses;
        bool sightAtFeet;

        unsigned short swapWeapon;
        bool swapIsSidearm;
        int swapGiveUpTime;
        int swapBackTime;

        int postKillUntilTime;
        bool isWalkingFight;
        float sweepSign;
        bool deathRecorded;
    };


    struct BotState : BotIdentity, BotLife
    {
    };

    struct PlayerView
    {
        bool isPlaying;
        int team;
        float eye[3];
        float feetZ;
        bool isOnLadder;
        bool isMantling;
    };

    struct WeaponInfo
    {
        int index;
        int weapClass;
        bool isFullAuto;
        bool hasAmmo;
        int clipRounds;
        float distMulti;
        float hipRange;
        bool isSilenced;
        bool isBurst;
        bool hasStats;
        GunStats stats;
    };


    struct Tuning
    {
        int skill;
        int freeze;
        int pingMin;
        int pingMax;
        int botClass;
        int sniperLobby;
        int type;
        int roam;
        int maxFollow;
        int huntReplan;
        int push;
        int glance;
        int hear;
        int adsWalk;
        int burst;
        int prefire;
        int dropshot;
        int prone;
        int swap;
        int cover;
        int revenge;
        int help;
        int smooth;
        int tactical;
        int yy;
        int kick;
        int ignoreHumans;
        int forceTarget;
        int trace;
        int fightMove;
        int spread;
        int churn;
        int reserve;
        int settings;
        int useGrenades;
        int equipment;
        int sprint;
        int stance;
        int adsClass;
        int jumpshot;
        int hop;
        int weaponSwitch;
        int moods;
    };


    extern BotState bots[clientLimit + 1];
    extern Tuning tuning;
    extern bool debugOn;
    extern int debugTick;
    extern bool pathBuiltThisFrame;

    inline int ServerTimeMs()
    {
        return SV_GetTime();
    }

    inline const playerState_t* PlayerStateOf(int clientNum)
    {
        return SV_GetPlayerstateForClientNum(clientNum);
    }

    inline const WeaponDef* WeaponDefOf(int index)
    {
        return BotWeaponDef(index);
    }

    inline const char* WeaponNameOf(int index)
    {
        return BG_GetWeaponName(index);
    }

    extern int sightLineCalls;
    extern int pathFinds;

    bool IsSmokeBlocked(const float* from, const float* to);

    inline bool SightLine(const float* from, const float* to, int passEntNum)
    {
        ++sightLineCalls;
        if (G_LocationalTracePassed(from, to, passEntNum, ENTITYNUM_NONE, MASK_BOT_SIGHT_GLASS, nullptr) == 0)
        {
            return false;
        }
        if (navgen::IsRenderBlocked(from, to))
        {
            return false;
        }
        const float dx = to[0] - from[0];
        const float dy = to[1] - from[1];
        const float dz = to[2] - from[2];
        if (dx * dx + dy * dy + dz * dz < Vision::fenceSeeThroughSq)
        {
            return true;
        }
        ++sightLineCalls;
        return G_LocationalTracePassed(from, to, passEntNum, ENTITYNUM_NONE, CONTENTS_MISSILECLIP, nullptr) != 0;
    }

    template <typename Predicate>
    int FindHeldWeapon(const playerState_t* playerState, Predicate matches)
    {
        return VisitHeldWeapons(playerState, matches);
    }

    float Flrand(float low, float high);
    int IrandMs(int low, int high);
    int JitterMs(int ms);
    bool RollPercent(int percent);

    int ChooseSkill();
    bool IsSkillFixed();
    int SkillSetting();
    void RollSkill(int clientNum);
    bool IsSkillAdaptive();
    void ApplyFightSkill(int clientNum, int targetClient);
    unsigned short FirstHeldRealWeapon(const playerState_t* playerState);
    void SendMenuResponse(gentity_t* entity, const char* response, const char* menu);
    unsigned short FindSecondGun(const playerState_t* playerState, unsigned short first);
    void AppendBotLog(const char* line);
    void BotLog(const char* format, ...);
    void RescueBot(int clientNum);
    void DriveBot(int clientNum, bool wantFrozen);
    bool IsUsingObjective(int clientNum);

    void DropPath(BotState& bot);
    void ClearRouteHeat();
    void StartOpening(int now);
    void ForgetTeamKnowledge();
    void ForgetGunfire();
    void ResetOpening();
    bool IsOpening(int now);

    void NoteKill(int victim, int killer, int weapon);
    void RefreshMapInfo();
    void ForgetMapInfo();
    void ScanHazards();
    void ForgetHazards();
}
