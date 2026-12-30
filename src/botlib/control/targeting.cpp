#include "botlib/control/ai.h"
#include "botlib/waypoints/waypoints.h"
#include <cmath>

namespace qos::bots
{
    struct FirstSight
    {
        static constexpr float surpriseRangeSq             = 300.0f * 300.0f;
        static constexpr float surpriseScale               = 2.0f;
        static constexpr float reactionJitterMin           = 0.75f;
        static constexpr float reactionJitterMax           = 1.5f;
        static constexpr int   confirmReactionMsBySkill[7] = { 420, 380, 340, 300, 260, 220, 190 };
        static constexpr int   confirmJitterMs             = 120;
    };

    struct PostKill
    {
        static constexpr int minMs = 250;
        static constexpr int maxMs = 500;
    };


    struct TargetScan
    {
        static constexpr int   maxTraces         = 3;
        static constexpr int   retargetFrames    = 5;
        static constexpr int   rescanFrames      = 10;
        static constexpr float adsFovMulti       = 0.3f;
        static constexpr float noticeHeightShare = 0.62f;
    };

    struct TargetSwitch
    {
        static constexpr float ratio             = 0.25f;
        static constexpr int   hiddenMs          = 1000;
        static constexpr int   cooldownMs        = 1500;
        static constexpr int   shooterCooldownMs = 1500;
        static constexpr float plainNearSq       = 250.0f * 250.0f;
    };

    struct HurtBearing
    {
        static constexpr int   windowMs       = 1000;
        static constexpr int   lookMs         = 1200;
        static constexpr float bearingConeDeg = 45.0f;
        static constexpr float bearingFlipDeg = 180.0f;
        static constexpr int   flinchMs       = 500;
        static constexpr int   flinchGapMs    = 150;
    };

    struct Listen
    {
        static constexpr int   durationMs    = 1000;
        static constexpr int   cooldownMs    = 4000;
        static constexpr float fuzzDeg       = 20.0f;
        static constexpr float openUnits     = 350.0f;
        static constexpr float pitchMaxDeg   = 8.0f;
        static constexpr int   searchSteps   = 3;
        static constexpr float searchStepDeg = 20.0f;
    };

    struct HelpShout
    {
        static constexpr int botsPerShout = 2;
        static constexpr int cooldownMs   = 10000;
        static constexpr int delayMinMs   = 500;
        static constexpr int delayMaxMs   = 2000;
    };

    struct Hearing
    {
        static constexpr int   cooldownMs        = 7000;
        static constexpr float pushMaxSq         = 1200.0f * 1200.0f;
        static constexpr float fuzzUnits         = 250.0f;
        static constexpr float heardSpeedSq      = 40000.0f;
        static constexpr int   gunfireMs         = 600;
        static constexpr float gunfireRangeMulti = 3.0f;
        static constexpr float gunfireWallShare  = 0.7f;
        static constexpr float footstepWallShare = 0.5f;
    };


    struct WorldHurt
    {
        static constexpr int repeats   = 3;
        static constexpr int gapMs     = 1600;
        static constexpr int maxDamage = 60;
        static constexpr int shotMs    = 500;
    };

    static int lastClipRounds[clientLimit + 1] = {};
    static int lastClipWeapon[clientLimit + 1] = {};
    static int firedTime[clientLimit + 1] = {};
    static bool firedSilenced[clientLimit + 1] = {};
    static float firedPos[clientLimit + 1][3] = {};
    static int gunfireTick = -1;

    static void UpdateGunfire(int now)
    {
        if (gunfireTick == debugTick || (debugTick & 1) != 0)
        {
            return;
        }
        gunfireTick = debugTick;

        const int numClients = BotMaxClients();
        for (int i = 0; i < numClients; ++i)
        {
            const playerState_t* ps = PlayerStateOf(i);
            const WeaponInfo weapon = ReadWeapon(ps);
            if (weapon.index && weapon.index == lastClipWeapon[i] && weapon.clipRounds < lastClipRounds[i])
            {
                firedTime[i] = now;
                firedSilenced[i] = weapon.isSilenced;
                FeetOf(ReadPlayerView(i), firedPos[i]);
            }
            lastClipRounds[i] = weapon.clipRounds;
            lastClipWeapon[i] = weapon.index;
        }
    }


    static bool HasEnemyFiredLately(const PlayerView& self, int now)
    {
        UpdateGunfire(now);
        const int numClients = BotMaxClients();
        for (int i = 0; i < numClients; ++i)
        {
            if (firedTime[i] == 0 || now - firedTime[i] > WorldHurt::shotMs)
            {
                continue;
            }
            if (IsEnemy(self, ReadPlayerView(i)))
            {
                return true;
            }
        }
        return false;
    }


    void ForgetGunfire()
    {
        for (int i = 0; i <= clientLimit; ++i)
        {
            lastClipRounds[i] = 0;
            lastClipWeapon[i] = 0;
            firedTime[i] = 0;
            firedSilenced[i] = false;
        }
        gunfireTick = -1;
    }


    bool LastShotOf(int clientNum, float outFeet[3], int* outTime)
    {
        if (clientNum < 0 || clientNum > clientLimit || firedTime[clientNum] == 0 || firedSilenced[clientNum])
        {
            return false;
        }
        outFeet[0] = firedPos[clientNum][0];
        outFeet[1] = firedPos[clientNum][1];
        outFeet[2] = firedPos[clientNum][2];
        *outTime = firedTime[clientNum];
        return true;
    }


    static void ReadVelocity(int clientNum, float out[3])
    {
        const playerState_t* ps = PlayerStateOf(clientNum);
        const float* v = ps->velocity;
        out[0] = v[0];
        out[1] = v[1];
        out[2] = v[2];
    }


    static void CallForHelp(int clientNum, const PlayerView& self, int attacker, int now)
    {
        const int helpUnits = tuning.help;
        if (helpUnits <= 0 || self.team == 0)
        {
            return;
        }
        const float helpSq = static_cast<float>(helpUnits) * static_cast<float>(helpUnits);
        const int numClients = BotMaxClients();
        float here[3];
        FeetOf(self, here);
        int answered = 0;
        for (int k = 0; k < numClients && answered < HelpShout::botsPerShout; ++k)
        {
            BotState& mate = bots[k];
            if (k == clientNum || !mate.input.isActive || mate.targetClient >= 0 || TaskHuntClient(k) == attacker
                || now < mate.helpCooldownTime)
            {
                continue;
            }
            const PlayerView view = ReadPlayerView(k);
            if (!view.isPlaying || view.team != self.team)
            {
                continue;
            }
            if (DistanceSq2D(view.eye, self.eye) > helpSq)
            {
                continue;
            }
            if (!RollPercent(mate.personality.teamplay))
            {
                continue;
            }

            if (mate.pendingHelpTime != 0)
            {
                continue;
            }
            mate.pendingHelpTime = now + IrandMs(HelpShout::delayMinMs, HelpShout::delayMaxMs);
            mate.pendingHelpAttacker = attacker;
            mate.pendingHelpFrom = clientNum;
            mate.pendingHelpPoint[0] = here[0];
            mate.pendingHelpPoint[1] = here[1];
            mate.pendingHelpPoint[2] = here[2];
            mate.helpCooldownTime = now + JitterMs(HelpShout::cooldownMs);
            ++answered;
        }
    }


    void ReadHurt(int clientNum, const PlayerView& self, int now)
    {
        BotState& bot = bots[clientNum];
        const playerState_t* playerState = PlayerStateOf(clientNum);
        const int damageEvent = playerState->damageEvent;
        if (!bot.hasDamageBaseline)
        {
            bot.hasDamageBaseline = true;
            bot.lastDamageEvent = damageEvent;
            return;
        }
        if (damageEvent == bot.lastDamageEvent)
        {
            return;
        }
        bot.lastDamageEvent = damageEvent;

        const int yawByte = playerState->damageYaw;
        const int pitchByte = playerState->damagePitch;
        const int count = playerState->damageCount;
        if (yawByte == 255 && pitchByte == 255)
        {
            BotLog("hurt client %d by the world for %d", clientNum, count);
            return;
        }

        bot.hurtUntilTime = now + HurtBearing::windowMs;
        bot.hurtScanPending = true;
        bot.flinchUntilTime = now + HurtBearing::flinchMs;
        if (now - bot.lastFlinchTime >= HurtBearing::flinchGapMs)
        {
            bot.flinchPending = true;
            bot.flinchDamage = count;
            bot.lastFlinchTime = now;
        }
        bot.noSprintUntilTime = now + SharedTiming::noSprintAfterMs;

        const float bearing = AngleDelta(0.0f, static_cast<float>(yawByte) * (360.0f / 256.0f) + HurtBearing::bearingFlipDeg);
        bot.hasHurtBearing = true;
        bot.hurtBearingYaw = bearing;
        bot.hurtLookUntilTime = now + HurtBearing::lookMs;

        BotLog("hurt client %d for %d from bearing %.0f (yaw byte %d pitch byte %d) at %.0f %.0f %.0f", clientNum,
            count, bearing, yawByte, pitchByte, self.eye[0], self.eye[1], self.feetZ);

        const bool mayBeWorld = bot.targetClient < 0 && count < WorldHurt::maxDamage && !HasEnemyFiredLately(self, now);
        if (!mayBeWorld || now - bot.worldHurtTime > WorldHurt::gapMs)
        {
            bot.worldHurtCount = mayBeWorld ? 1 : 0;
            bot.worldHurtTime = now;
            return;
        }

        bot.worldHurtTime = now;
        if (++bot.worldHurtCount < WorldHurt::repeats)
        {
            return;
        }

        bot.worldHurtCount = 0;
        bot.coverCooldownTime = now + SharedTiming::coverCooldownMs;

        float feet[3];
        FeetOf(self, feet);
        const int here = waypoints::Nearest(feet);
        if (here >= 0)
        {
            AddStuckHeat(here);
        }
        BotLog("hazard client %d at %.0f %.0f %.0f node %d: hurt on a beat with nobody to blame",
            clientNum, self.eye[0], self.eye[1], self.feetZ, here);

        const int away = here >= 0 ? PickRoamGoal(clientNum, self, feet, here) : -1;
        if (away >= 0)
        {
            RequestPush(clientNum, waypoints::Origin(away), PriorityLost, "hazard");
        }
    }


    static bool TryOpenYawToward(int clientNum, const PlayerView& self, float yawDeg, float range, float* outYaw)
    {
        for (int step = 0; step <= Listen::searchSteps; ++step)
        {
            const float offset = static_cast<float>(step) * Listen::searchStepDeg;
            if (IsViewOpen(clientNum, self, yawDeg + offset, range))
            {
                *outYaw = yawDeg + offset;
                return true;
            }
            if (step > 0 && IsViewOpen(clientNum, self, yawDeg - offset, range))
            {
                *outYaw = yawDeg - offset;
                return true;
            }
        }
        return false;
    }


    int SelectTarget(int clientNum, const PlayerView& self, const WeaponInfo& selfWeapon,
                     const BotInput& input, bool useTraces, int now, PlayerView* outTarget)
    {
        BotState& bot = bots[clientNum];
        const BotSkill& skill = bot.skillRow;
        const Personality& personality = bot.personality;
        const float distMulti = selfWeapon.distMulti;

        int chosen = bot.targetClient;
        PlayerView target = chosen >= 0 ? ReadPlayerView(chosen) : PlayerView{};
        if (chosen >= 0 && (!IsEnemy(self, target) || (tuning.ignoreHumans != 0 && IsHuman(chosen))))
        {
            if (now - bot.lastFireTime < 300)
            {
                const int confirmMs = bot.ping + FirstSight::confirmReactionMsBySkill[bot.skillIndex] + IrandMs(0, FirstSight::confirmJitterMs);
                if (selfWeapon.weapClass != weapClassSniper && selfWeapon.isFullAuto)
                {
                    bot.lingerUntilTime = now + confirmMs;
                }
                bot.confirmUntilTime = now + confirmMs;
                bot.postKillUntilTime = bot.confirmUntilTime + IrandMs(PostKill::minMs, PostKill::maxMs);
                bot.sweepSign = (NextRand() & 1u) ? 1.0f : -1.0f;
                OnKillConfirmed(clientNum);
            }
            chosen = -1;
        }

        const bool isHurt = now < bot.hurtUntilTime;
        const int forcedTarget = ForcedTargetFor(clientNum, self);
        const bool isFightingBack = isHurt && chosen == bot.lastAttacker;
        if (chosen >= 0 && forcedTarget >= 0 && chosen != forcedTarget && !isFightingBack)
        {
            chosen = -1;
            target = PlayerView{};
        }

        const bool isPostKill = chosen < 0 && now < bot.confirmUntilTime && !isHurt;
        const bool mayScan = ((debugTick + clientNum) % TargetScan::retargetFrames) == 0;
        const bool mayRescan = ((debugTick + clientNum) % TargetScan::rescanFrames) == 0;
        const bool wantScan = bot.hurtScanPending || (!isPostKill && (chosen < 0 ? mayScan : mayRescan));
        if (wantScan)
        {
            const int numClients = BotMaxClients();
            const float maxSq = (skill.distMax * distMulti) * (skill.distMax * distMulti);
            const float hearUnits = static_cast<float>(tuning.hear) * hearScaleBySkill[bot.skillIndex];
            const float hearDistSq = hearUnits * hearUnits;
            const float gunfireDistSq = hearDistSq * Hearing::gunfireRangeMulti * Hearing::gunfireRangeMulti;
            const bool ignoreHumans = tuning.ignoreHumans != 0;
            UpdateGunfire(now);

            const playerState_t* playerState = PlayerStateOf(clientNum);
            const float selfAds = playerState->fWeaponPosFrac;
            float noticeFov = skill.fov;
            if (selfAds > 0.0f)
            {
                noticeFov = std::cos(std::acos(skill.fov) * (1.0f - TargetScan::adsFovMulti * selfAds));
            }
            const float noticeYawHalfDeg = std::acos(noticeFov) * radToDeg * Vision::noticeWidthScale;
            const float noticePitchHalfDeg = noticeYawHalfDeg * TargetScan::noticeHeightShare;
            const int incumbent = chosen;
            const int forced = ForcedTargetFor(clientNum, self);
            bot.hurtScanPending = false;

            bool incumbentOnBearing = false;
            if (incumbent >= 0 && isHurt && bot.hasHurtBearing)
            {
                const float incumbentYaw = std::atan2(target.eye[1] - self.eye[1], target.eye[0] - self.eye[0]) * radToDeg;
                incumbentOnBearing = std::fabs(AngleDelta(incumbentYaw, bot.hurtBearingYaw)) < HurtBearing::bearingConeDeg;
            }
            const bool mayShooterSwitch = incumbent < 0
                || (!incumbentOnBearing && now >= bot.shooterSwitchNotBeforeTime);

            float switchBar = 0.0f;
            if (incumbent >= 0)
            {
                const float idx = target.eye[0] - self.eye[0];
                const float idy = target.eye[1] - self.eye[1];
                const float idz = target.eye[2] - self.eye[2];
                const float incumbentDistSq = idx * idx + idy * idy + idz * idz;
                if (now < bot.switchNotBeforeTime)
                {
                    switchBar = 0.0f;
                }
                else if (bot.noTraceTime > TargetSwitch::hiddenMs)
                {
                    switchBar = 1.0e30f;
                }
                else
                {
                    const float focusScale = static_cast<float>(150 - personality.focus) / 100.0f;
                    switchBar = incumbentDistSq * TargetSwitch::ratio * focusScale;
                }
            }

            bot.scanEnemies = 0;
            bot.scanInCone = 0;
            bot.scanVisible = 0;

            struct ScanCandidate
            {
                int client;
                float effDistSq;
                float realDistSq;
                float bearingYaw;
                bool heard;
                bool onBearing;
                PlayerView view;
            };
            ScanCandidate candidates[clientLimit + 1];
            int candidateCount = 0;
            int heardUnseen = -1;
            float heardUnseenDistSq = 0.0f;
            PlayerView heardView = {};

            for (int i = 0; i < numClients && candidateCount <= clientLimit; ++i)
            {
                if (i == clientNum || i == incumbent)
                {
                    continue;
                }

                const PlayerView other = ReadPlayerView(i);
                if (!IsEnemy(self, other) || (ignoreHumans && IsHuman(i)))
                {
                    continue;
                }
                ++bot.scanEnemies;

                const float dx = other.eye[0] - self.eye[0];
                const float dy = other.eye[1] - self.eye[1];
                const float dz = other.eye[2] - self.eye[2];
                const float realDistSq = dx * dx + dy * dy + dz * dz;

                const float effDistSq = realDistSq;
                const float bearingYaw = std::atan2(dy, dx) * radToDeg;
                const bool isForced = i == forced;
                const bool onBearing = isForced || (isHurt && bot.hasHurtBearing && mayShooterSwitch
                    && std::fabs(AngleDelta(bearingYaw, bot.hurtBearingYaw)) < HurtBearing::bearingConeDeg);
                if (forced >= 0 && !onBearing)
                {
                    continue;
                }
                if (realDistSq > maxSq && !onBearing)
                {
                    continue;
                }
                if (incumbent >= 0)
                {
                    const bool beatsBar = effDistSq < switchBar
                        && (realDistSq < TargetSwitch::plainNearSq || switchBar >= 1.0e30f);
                    if (!onBearing && !beatsBar)
                    {
                        continue;
                    }
                }

                const float yawOffShare = AngleDelta(input.angles[1], bearingYaw) / noticeYawHalfDeg;
                const float pitchTo = -std::atan2(dz, std::sqrt(dx * dx + dy * dy)) * radToDeg;
                const float pitchOffShare = AngleDelta(input.angles[0], pitchTo) / noticePitchHalfDeg;
                const bool inCone = yawOffShare * yawOffShare + pitchOffShare * pitchOffShare <= 1.0f;
                bool heard = false;
                if (!inCone && !onBearing)
                {
                    if (hearDistSq <= 0.0f)
                    {
                        continue;
                    }

                    float shotRangeSq = gunfireDistSq;
                    if (firedSilenced[i])
                    {
                        shotRangeSq = gunfireDistSq * 0.25f;
                    }
                    float stepRangeSq = hearDistSq;
                    if (IsWalledOff(clientNum, i))
                    {
                        shotRangeSq *= Hearing::gunfireWallShare * Hearing::gunfireWallShare;
                        stepRangeSq *= Hearing::footstepWallShare * Hearing::footstepWallShare;
                    }
                    heard = now - firedTime[i] < Hearing::gunfireMs && realDistSq < shotRangeSq;
                    if (!heard && realDistSq <= stepRangeSq)
                    {
                        float velocity[3];
                        ReadVelocity(i, velocity);
                        heard = velocity[0] * velocity[0] + velocity[1] * velocity[1] > Hearing::heardSpeedSq;
                    }
                    if (!heard)
                    {
                        continue;
                    }

                    if (now >= bot.listenNextTime)
                    {
                        bot.listenNextTime = now + Listen::cooldownMs;
                        const float toX = other.eye[0] - self.eye[0];
                        const float toY = other.eye[1] - self.eye[1];
                        const float soundYaw = std::atan2(toY, toX) * radToDeg + Flrand(-Listen::fuzzDeg, Listen::fuzzDeg);
                        float openRange = std::sqrt(toX * toX + toY * toY);
                        if (openRange > Listen::openUnits)
                        {
                            openRange = Listen::openUnits;
                        }
                        float lookYaw = soundYaw;
                        if (TryOpenYawToward(clientNum, self, soundYaw, openRange, &lookYaw))
                        {
                            float pitch = -std::atan2(other.eye[2] - self.eye[2], std::sqrt(toX * toX + toY * toY)) * radToDeg;
                            if (pitch > Listen::pitchMaxDeg)
                            {
                                pitch = Listen::pitchMaxDeg;
                            }
                            if (pitch < -Listen::pitchMaxDeg)
                            {
                                pitch = -Listen::pitchMaxDeg;
                            }
                            bot.listenYaw = lookYaw;
                            bot.listenPitch = pitch;
                            bot.listenUntilTime = now + Listen::durationMs;
                        }
                    }
                    if (heardUnseen < 0 || realDistSq < heardUnseenDistSq)
                    {
                        heardUnseen = i;
                        heardUnseenDistSq = realDistSq;
                        heardView = other;
                    }
                    continue;
                }
                ++bot.scanInCone;

                int slot = candidateCount;
                while (slot > 0)
                {
                    const ScanCandidate& before = candidates[slot - 1];
                    const bool goesBefore = (onBearing && !before.onBearing)
                        || (onBearing == before.onBearing && effDistSq < before.effDistSq);
                    if (!goesBefore)
                    {
                        break;
                    }
                    candidates[slot] = candidates[slot - 1];
                    --slot;
                }
                candidates[slot] = { i, effDistSq, realDistSq, bearingYaw, heard, onBearing, other };
                ++candidateCount;
            }

            int traces = 0;
            float chosenBearing = 0.0f;
            bool chosenOnBearing = false;
            ++bot.scanRotation;
            for (int step = 0; step < candidateCount && traces < TargetScan::maxTraces; ++step)
            {
                int k = step;
                if (step > 0 && candidateCount > TargetScan::maxTraces)
                {
                    k = 1 + (bot.scanRotation + step - 1) % (candidateCount - 1);
                }
                const ScanCandidate& candidate = candidates[k];
                ++traces;
                if (SightOn(clientNum, self, candidate.view, useTraces) == 0)
                {
                    if (candidate.heard && (heardUnseen < 0 || candidate.realDistSq < heardUnseenDistSq))
                    {
                        heardUnseen = candidate.client;
                        heardUnseenDistSq = candidate.realDistSq;
                        heardView = candidate.view;
                    }
                    continue;
                }
                ++bot.scanVisible;

                chosen = candidate.client;
                target = candidate.view;
                chosenBearing = candidate.bearingYaw;
                chosenOnBearing = candidate.onBearing;
                break;
            }

            if (chosen >= 0 && chosen != bot.targetClient)
            {
                if (incumbent >= 0)
                {
                    BotLog("switch client %d from client %d to client %d%s", clientNum, incumbent, chosen,
                        chosenOnBearing ? " (shot)" : "");
                    if (chosenOnBearing)
                    {
                        bot.shooterSwitchNotBeforeTime = now + TargetSwitch::shooterCooldownMs;
                    }
                }
                else if (isHurt)
                {
                    BotLog("hit client %d turns on client %d at bearing %.0f (shot from %.0f%s)", clientNum, chosen,
                        chosenBearing, bot.hurtBearingYaw, chosenOnBearing ? ", on it" : "");
                }

                bot.traceTime = 0;
                bot.noTraceTime = 0;
                bot.isBurstFiring = false;
                bot.burstEndTime = 0;
                bot.switchNotBeforeTime = now + TargetSwitch::cooldownMs * personality.focus / 50;
                bot.stanceDecided = false;
                bot.hasOpenedFire = false;
                bot.wideGateUntilTime = 0;
                bot.trackSampleTime = 0;
                bot.aimBreakNextTime = 0;
                bot.aimBreakUntilTime = 0;
                bot.flickUntilTime = 0;
                bot.adsHoldUntilTime = 0;
                bot.panicRolled = false;
                bot.panicUntilTime = 0;
                bot.isWalkingFight = false;
                bot.isClosingIn = false;
                bot.isBackingOff = false;

                const float freshX = target.eye[0] - self.eye[0];
                const float freshY = target.eye[1] - self.eye[1];
                const float freshZ = target.eye[2] - self.eye[2];
                const float freshDistSq = freshX * freshX + freshY * freshY + freshZ * freshZ;
                const float errorScale = freshDistSq < FirstSight::surpriseRangeSq ? FirstSight::surpriseScale : 1.0f;
                for (int axis = 0; axis < 3; ++axis)
                {
                    bot.aimOffsetBase[axis] = Flrand(-1.0f, 1.0f) * errorScale;
                }
                bot.reactionJitter = Flrand(FirstSight::reactionJitterMin, FirstSight::reactionJitterMax);

                if (isHurt)
                {
                    bot.lastAttacker = chosen;
                    bot.hurtLookUntilTime = 0;
                    CallForHelp(clientNum, self, chosen, now);
                }
            }

            if (heardUnseen >= 0)
            {
                bot.heardClient = heardUnseen;
                bot.heardTime = now;
            }
            const bool onSpell = bot.task.kind == TaskHold || bot.task.kind == TaskFollow
                || bot.task.kind == TaskCover || bot.task.kind == TaskCapture || bot.task.kind == TaskDefend;
            if (chosen < 0 && heardUnseen >= 0 && now >= bot.hearCooldownTime && bot.pursuitUntilTime <= now
                && !onSpell && heardUnseenDistSq < Hearing::pushMaxSq)
            {
                bot.hearCooldownTime = now + JitterMs(Hearing::cooldownMs);
                if (RollPercent(personality.aggression))
                {
                    float heardFeet[3];
                    FeetOf(heardView, heardFeet);
                    const float fuzzBearing = Flrand(0.0f, 6.2831853f);
                    const float fuzz = Flrand(0.0f, Hearing::fuzzUnits);
                    heardFeet[0] += std::cos(fuzzBearing) * fuzz;
                    heardFeet[1] += std::sin(fuzzBearing) * fuzz;
                    if (RequestPush(clientNum, heardFeet, PriorityHear, "hear"))
                    {
                        BotLog("hear client %d walks toward client %d %.0f away", clientNum, heardUnseen,
                            std::sqrt(heardUnseenDistSq));
                    }
                }
            }
        }

        *outTarget = target;
        return chosen;
    }


    bool HurtLook(int clientNum, BotInput& input, int now)
    {
        BotState& bot = bots[clientNum];
        float lookYaw = bot.hurtBearingYaw;
        float lookPitch = 0.0f;
        if (!bot.hasHurtBearing || now >= bot.hurtLookUntilTime)
        {
            if (now >= bot.listenUntilTime)
            {
                return false;
            }
            lookYaw = bot.listenYaw;
            lookPitch = bot.listenPitch;
        }
        TurnView(clientNum, input, lookYaw, lookPitch, "hurt");
        return true;
    }
}
