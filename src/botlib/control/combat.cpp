#include "botlib/control/ai.h"
#include "botlib/control/combat_tuning.h"
#include <cmath>
#include <cstring>

namespace qos::bots
{
    static void AimAndFire(int clientNum, const PlayerView& self, const PlayerView& target,
                           bool hasSight, BotInput& input);
    static bool TryGrenade(int clientNum, const PlayerView& self, const playerState_t* playerState, BotInput& input,
                           bool allowSeen = false);
    static bool TryTactical(int clientNum, const PlayerView& self, const playerState_t* playerState, BotInput& input);
    static bool TryUtilityThrow(int clientNum, const PlayerView& self, const playerState_t* playerState,
                                const Personality& personality, BotInput& input, int now);
    static bool TryPlaceEquipment(int clientNum, const PlayerView& self, const playerState_t* playerState,
                                  const Personality& personality, BotInput& input, int now);
    static void TryStartHeardWallbang(int clientNum, const PlayerView& self, const Personality& personality, int now);

    static bool FinishThrow(int clientNum, const PlayerView& self, const playerState_t* playerState, BotInput& input)
    {
        const BotState& bot = bots[clientNum];
        if (bot.grenadeThrowFrames > 0 && TryGrenade(clientNum, self, playerState, input))
        {
            return true;
        }
        return bot.tacticalThrowFrames > 0 && TryTactical(clientNum, self, playerState, input);
    }

    static float RangeTimeScale(const BotSkill& skill, float distanceSq, float distMulti)
    {
        const float startSq = (skill.distStart * distMulti) * (skill.distStart * distMulti);
        const float maxSq = (skill.distMax * distMulti) * (skill.distMax * distMulti);

        if (distanceSq > maxSq)
        {
            return 0.0f;
        }
        if (distanceSq <= startSq)
        {
            return 1.0f;
        }
        return 1.0f - ((distanceSq - startSq) / (maxSq - startSq));
    }


    static void ReadVelocity(int clientNum, float out[3]);

    unsigned short PreferredHeldWeapon(const Personality& personality, const playerState_t* playerState)
    {
        if (!personality.isMeleeOnly)
        {
            return FindShotgun(playerState);
        }
        const unsigned short sidearm = FindSidearm(playerState);
        if (sidearm)
        {
            return sidearm;
        }
        return FindSecondGun(playerState, FirstHeldRealWeapon(playerState));
    }

    static bool IsMovingFaster(int clientNum, float speed)
    {
        float velocity[3];
        ReadVelocity(clientNum, velocity);
        return velocity[0] * velocity[0] + velocity[1] * velocity[1] > speed * speed;
    }

    static void ReadVelocity(int clientNum, float out[3])
    {
        const playerState_t* ps = PlayerStateOf(clientNum);
        const float* v = ps->velocity;
        out[0] = v[0];
        out[1] = v[1];
        out[2] = v[2];
    }


    static float NoticeScale(const BotState& bot, const PlayerView& self, const PlayerView& target, const BotInput& input)
    {
        const int targetClient = bot.targetClient;
        const float edgeDeg = std::acos(bot.skillRow.fov) * radToDeg * Vision::noticeWidthScale;
        float coneDot = ConeDot(self.eye, target.eye, input.angles[1], input.angles[0]);
        if (coneDot > 1.0f)
        {
            coneDot = 1.0f;
        }
        if (coneDot < -1.0f)
        {
            coneDot = -1.0f;
        }
        const float offDeg = std::acos(coneDot) * radToDeg;
        float offShare = offDeg / edgeDeg;
        if (offShare > 1.0f)
        {
            offShare = 1.0f;
        }
        const float edgeScale = noticeEdgeScaleBySkill[bot.skillIndex];
        float scale = 1.0f - (1.0f - edgeScale) * offShare;

        float velocity[3];
        ReadVelocity(targetClient, velocity);
        if (velocity[0] * velocity[0] + velocity[1] * velocity[1] > Notice::runnerSpeedSq)
        {
            scale *= Notice::runnerScale;
        }

        const float viewHeight = target.eye[2] - target.feetZ;
        if (viewHeight < Notice::proneViewHeightMax)
        {
            scale *= Notice::proneScale;
        }
        else if (viewHeight < Notice::crouchViewHeightMax)
        {
            scale *= Notice::crouchScale;
        }
        return scale;
    }


    static void DriveSwap(int clientNum, const playerState_t* playerState, BotInput& input, int now)
    {
        BotState& b = bots[clientNum];
        const unsigned short held = static_cast<unsigned short>(playerState->weapon);
        if (b.swapWeapon)
        {
            if (held == b.swapWeapon || now >= b.swapGiveUpTime)
            {
                if (held == b.swapWeapon && b.swapIsSidearm)
                {
                    b.swapBackTime = now + WeaponSwap::backMs;
                }
                b.swapWeapon = 0;
                input.weapon = 0;
                return;
            }
            input.weapon = b.swapWeapon;
            return;
        }

        input.weapon = 0;
        if (b.swapBackTime && now >= b.swapBackTime && b.targetClient < 0)
        {
            b.swapBackTime = 0;
            const unsigned short primary = FirstHeldRealWeapon(playerState);
            if (primary && primary != held)
            {
                b.swapWeapon = primary;
                b.swapIsSidearm = false;
                b.swapGiveUpTime = now + WeaponSwap::giveUpMs;
                input.weapon = primary;
                BotLog("swap client %d back to its primary", clientNum);
            }
        }
    }


    static void KickView(int clientNum, const playerState_t* playerState, int weaponIndex)
    {
        BotState& bot = bots[clientNum];
        const WeaponDef* weaponDef = WeaponDefOf(weaponIndex);
        if (!weaponDef)
        {
            return;
        }
        const float adsAmount = playerState->fWeaponPosFrac;
        const bool isAdsKick = adsAmount >= 1.0f;
        const float pitchMin = isAdsKick ? weaponDef->fAdsViewKickPitchMin : weaponDef->fHipViewKickPitchMin;
        const float pitchMax = isAdsKick ? weaponDef->fAdsViewKickPitchMax : weaponDef->fHipViewKickPitchMax;
        const float yawMin = isAdsKick ? weaponDef->fAdsViewKickYawMin : weaponDef->fHipViewKickYawMin;
        const float yawMax = isAdsKick ? weaponDef->fAdsViewKickYawMax : weaponDef->fHipViewKickYawMax;

        float scale = static_cast<float>(tuning.kick) / 100.0f;
        const int restrictMs = playerState->weaponRestrictKickTime;
        float reducedPercent = 100.0f;
        if (restrictMs > 0)
        {
            reducedPercent = isAdsKick ? weaponDef->adsGunKickReducedKickPercent : weaponDef->hipGunKickReducedKickPercent;
            scale *= reducedPercent / 100.0f;
        }
        bot.kickVel[0] = -Flrand(pitchMin, pitchMax) * scale;
        bot.kickVel[1] = Flrand(yawMin, yawMax) * scale;
        bot.kickAdsCenter = weaponDef->fAdsViewKickCenterSpeed;
        bot.kickHipCenter = weaponDef->fHipViewKickCenterSpeed;

        if (bot.kickLoggedWeapon != weaponIndex)
        {
            bot.kickLoggedWeapon = weaponIndex;
            BotLog("kick client %d %s ads %.2f: pitch %.0f..%.0f yaw %.0f..%.0f a second, centre %.0f/%.0f, reduced to %.0f%% for %d ms",
                clientNum, WeaponNameOf(weaponIndex), adsAmount, pitchMin, pitchMax, yawMin, yawMax,
                bot.kickAdsCenter, bot.kickHipCenter, reducedPercent, restrictMs);
        }
    }


    void RemoveViewKick(int clientNum, BotInput& input)
    {
        BotState& bot = bots[clientNum];
        input.angles[0] -= bot.kickAngle[0];
        input.angles[1] -= bot.kickAngle[1];
        bot.isKickLifted = true;
    }


    void ApplyViewKick(int clientNum, BotInput& input)
    {
        BotState& bot = bots[clientNum];

        if (!bot.isKickLifted)
        {
            bot.kickAngle[0] = 0.0f;
            bot.kickAngle[1] = 0.0f;
            bot.kickVel[0] = 0.0f;
            bot.kickVel[1] = 0.0f;
            return;
        }
        bot.isKickLifted = false;

        const bool isStill = bot.kickAngle[0] == 0.0f && bot.kickAngle[1] == 0.0f
            && bot.kickVel[0] == 0.0f && bot.kickVel[1] == 0.0f;
        if (isStill)
        {
            return;
        }

        const float adsAmount = PlayerStateOf(clientNum)->fWeaponPosFrac;
        float center = bot.kickHipCenter;
        if (adsAmount > Kick::adsThreshold)
        {
            center = bot.kickAdsCenter;
        }

        int remainingMs = serverFrameMs;
        while (remainingMs > 0)
        {
            int stepMs = remainingMs;
            if (stepMs > Kick::stepMs)
            {
                stepMs = Kick::stepMs;
            }
            remainingMs -= stepMs;
            const float dt = static_cast<float>(stepMs) * 0.001f;

            for (int axis = 0; axis < 2; ++axis)
            {
                float angle = bot.kickAngle[axis];
                float vel = bot.kickVel[axis];
                if (angle == 0.0f && vel == 0.0f)
                {
                    continue;
                }
                if (angle > 0.0f)
                {
                    vel -= center * dt;
                }
                else if (angle < 0.0f)
                {
                    vel += center * dt;
                }

                float step = vel * dt;
                if (angle * step < 0.0f)
                {
                    step *= Kick::returnShare;
                }
                const float next = angle + step;
                if (angle * next < 0.0f)
                {
                    angle = 0.0f;
                    vel = 0.0f;
                }
                else
                {
                    angle = next;
                    if (angle > Kick::clampDeg)
                    {
                        angle = Kick::clampDeg;
                        vel = 0.0f;
                    }
                    if (angle < -Kick::clampDeg)
                    {
                        angle = -Kick::clampDeg;
                        vel = 0.0f;
                    }
                }
                bot.kickAngle[axis] = angle;
                bot.kickVel[axis] = vel;
            }
        }

        input.angles[0] += bot.kickAngle[0];
        input.angles[1] += bot.kickAngle[1];
        KeepMoveHeading(input, bot.kickAngle[1]);
    }


    static float DamageAt(const GunStats& stats, float distance)
    {
        float damage = static_cast<float>(stats.damage);
        if (distance > stats.minDamageRange)
        {
            damage = static_cast<float>(stats.minDamage);
        }
        else if (distance > stats.maxDamageRange && stats.minDamageRange > stats.maxDamageRange)
        {
            const float share = (distance - stats.maxDamageRange) / (stats.minDamageRange - stats.maxDamageRange);
            damage += (static_cast<float>(stats.minDamage) - damage) * share;
        }
        return damage;
    }


    static int ShotsToKill(const GunStats& stats, float distance)
    {
        const float damage = DamageAt(stats, distance);
        if (damage <= 0.0f)
        {
            return 1;
        }
        return static_cast<int>(std::ceil(Health::full / damage));
    }


    static int SwapMs(const WeaponInfo& weapon, int toIndex)
    {
        int raiseMs = weapon.stats.raiseTimeMs;
        GunStats to = {};
        if (TryGetGunStats(WeaponNameOf(toIndex), &to))
        {
            raiseMs = to.raiseTimeMs;
        }
        return weapon.stats.dropTimeMs + raiseMs;
    }


    static int SwapGiveUpMs(const WeaponInfo& weapon, int toIndex)
    {
        if (!weapon.hasStats)
        {
            return WeaponSwap::giveUpMs;
        }
        return SwapMs(weapon, toIndex) + WeaponSwap::slopMs;
    }


    static int YyPeriodFrames(const WeaponInfo& weapon)
    {
        if (!weapon.hasStats)
        {
            return YySwap::periodFrameCount;
        }
        int frames = weapon.stats.quickDropTimeMs / serverFrameMs + 1 + IrandMs(0, 1);
        if (frames < YySwap::periodMinFrames)
        {
            frames = YySwap::periodMinFrames;
        }
        if (frames > YySwap::periodMaxFrames)
        {
            frames = YySwap::periodMaxFrames;
        }
        return frames;
    }


    static int ReloadGuardMs(const Loadout& loadout, const WeaponInfo& weapon)
    {
        if (!weapon.hasStats)
        {
            return Reload::guardMs;
        }
        int reloadMs = weapon.stats.reloadTimeMs;
        if (weapon.clipRounds == 0)
        {
            reloadMs = weapon.stats.reloadEmptyTimeMs;
        }
        if (HasGadget(loadout, "specialty_faster_reload"))
        {
            reloadMs = static_cast<int>(static_cast<float>(reloadMs) * Reload::fasterReloadShare);
        }
        return reloadMs + Reload::marginMs;
    }


    static bool IsBoltAction(int weaponIndex)
    {
        const WeaponDef* weaponDef = WeaponDefOf(weaponIndex);
        return weaponDef && weaponDef->bBoltAction != 0;
    }


    static int ShotCycleMs(const WeaponInfo& weapon)
    {
        int cycleMs = weapon.stats.fireTimeMs;
        if (weapon.isBurst)
        {
            cycleMs *= weapon.stats.burstRounds > 0 ? weapon.stats.burstRounds : 3;
        }
        if (IsBoltAction(weapon.index))
        {
            cycleMs += weapon.stats.rechamberTimeMs;
        }
        return cycleMs;
    }


    static int SemiGapMs(const BotSkill& skill, int skillIndex, const WeaponInfo& weapon)
    {
        if (!weapon.hasStats)
        {
            return static_cast<int>(skill.semiTime * 1000.0f);
        }
        const int cycleMs = ShotCycleMs(weapon);
        int gapMs = static_cast<int>(static_cast<float>(cycleMs) * semiFingerBySkill[skillIndex] * Flrand(0.85f, 1.25f));
        if (gapMs < cycleMs)
        {
            gapMs = cycleMs;
        }
        return gapMs;
    }


    static int BoltMs(const WeaponInfo& weapon)
    {
        if (!weapon.hasStats)
        {
            return Sniper::boltCycleMs;
        }
        return ShotCycleMs(weapon) + Sniper::boltMarginMs;
    }


    static void SpreadRangeDeg(const WeaponInfo& weapon, const playerState_t* playerState, float* minDeg, float* maxDeg)
    {
        const HipSpread& hip = weapon.stats.hip;
        const float viewHeight = playerState->viewHeightCurrent;
        if (viewHeight <= ViewHeight::ducked)
        {
            const float share = (viewHeight - ViewHeight::prone) / (ViewHeight::ducked - ViewHeight::prone);
            *minDeg = hip.proneMin + (hip.duckedMin - hip.proneMin) * share;
            *maxDeg = hip.proneMax + (hip.duckedMax - hip.proneMax) * share;
        }
        else
        {
            const float share = (viewHeight - ViewHeight::ducked) / (ViewHeight::stand - ViewHeight::ducked);
            *minDeg = hip.duckedMin + (hip.standMin - hip.duckedMin) * share;
            *maxDeg = hip.duckedMax + (hip.standMax - hip.duckedMax) * share;
        }

        const float adsAmount = playerState->fWeaponPosFrac;
        if (adsAmount >= 1.0f)
        {
            *minDeg = weapon.stats.adsSpread;
        }
    }


    static int LowClipRounds(const WeaponInfo& weapon)
    {
        if (weapon.hasStats)
        {
            const int low = static_cast<int>(std::ceil(static_cast<float>(weapon.stats.clipSize) * Reload::lowClipShare));
            if (low < 1)
            {
                return 1;
            }
            return low;
        }
        switch (weapon.weapClass)
        {
        case weapClassSniper:
            return Reload::lowClipSniper;
        case weapClassPistol:
            return Reload::lowClipPistol;
        case weapClassSpread:
            return Reload::lowClipShotgun;
        default:
            return Reload::topUpRounds;
        }
    }


    static bool IsQuiet(const BotState& bot, int now)
    {
        return bot.scanInCone == 0 && now >= bot.hurtUntilTime + Reload::afterHurtMs;
    }


    static bool IsSafeToReload(const BotState& bot, int now)
    {
        return IsQuiet(bot, now) && now - bot.lastFireTime >= Reload::safeMs;
    }


    static unsigned short FlickPartner(const playerState_t* playerState, int current)
    {
        const unsigned short sidearm = FindSidearm(playerState);
        if (sidearm && sidearm != current)
        {
            return sidearm;
        }
        return FindSecondGun(playerState, static_cast<unsigned short>(current));
    }


    static void FlipStrafe(BotState& bot, int now)
    {
        if (now - bot.strafeFlipTime < Strafe::flipMinMs)
        {
            bot.strafeDirection = 0;
            bot.strafeCountdown = Strafe::restFrames;
        }
        else
        {
            bot.strafeDirection = -bot.strafeDirection;
        }
        bot.strafeFlipTime = now;
    }


    static void IdleHoldingProne(int clientNum, const PlayerView& self, BotInput& input, bool allowTurn, int now)
    {
        const bool holdsProne = bots[clientNum].dropUntilTime > now;
        if (holdsProne)
        {
            input.buttons |= BUTTON_PRONE;
        }
        Idle(clientNum, self, input, allowTurn);
        if (holdsProne)
        {
            input.buttons &= ~(BUTTON_CROUCH | BUTTON_SPRINT | BUTTON_JUMP);
        }
    }


    static bool IsTeammateInLine(int clientNum, const PlayerView& self, float distance, const BotInput& input)
    {
        if (self.team == 0)
        {
            return false;
        }
        const int numClients = BotMaxClients();
        const float distanceSq = distance * distance;
        for (int k = 0; k < numClients; ++k)
        {
            if (k == clientNum)
            {
                continue;
            }
            const PlayerView mate = ReadPlayerView(k);
            if (!mate.isPlaying || mate.team != self.team)
            {
                continue;
            }
            const float dx = mate.eye[0] - self.eye[0];
            const float dy = mate.eye[1] - self.eye[1];
            const float dz = mate.eye[2] - self.eye[2];
            if (dx * dx + dy * dy + dz * dz > distanceSq)
            {
                continue;
            }
            if (ConeDot(self.eye, mate.eye, input.angles[1], input.angles[0]) > Aim::teammateLineDot)
            {
                return true;
            }
        }
        return false;
    }


    static void EndHazardShot(int clientNum, const char* reason, bool shouldSkip)
    {
        BotState& bot = bots[clientNum];
        if (bot.hazardShotEntity < 0)
        {
            return;
        }
        BotLog("hazard client %d stops on entity %d: %s", clientNum, bot.hazardShotEntity, reason);
        if (shouldSkip)
        {
            bot.hazardSkipEntity = bot.hazardShotEntity;
            bot.hazardSkipUntil = ServerTimeMs() + ExplosiveShot::skipMs;
        }
        bot.hazardShotEntity = -1;
    }


    static bool RunHazardShot(int clientNum, const PlayerView& self, const WeaponInfo& selfWeapon,
                              const Personality& personality, BotInput& input, int now)
    {
        BotState& bot = bots[clientNum];
        const BotSkill& skill = bot.skillRow;
        if (bot.hazardShotEntity < 0)
        {
            if (now < bot.hazardShotCheckTime)
            {
                return false;
            }
            bot.hazardShotCheckTime = now + ExplosiveShot::checkMs;
            if (!selfWeapon.index || !selfWeapon.hasAmmo || bot.swapWeapon || bot.yyFrames > 0
                || bot.grenadeThrowFrames > 0 || bot.tacticalThrowFrames > 0 || IsUsingObjective(clientNum))
            {
                return false;
            }
            int skipEntity = -1;
            if (now < bot.hazardSkipUntil)
            {
                skipEntity = bot.hazardSkipEntity;
            }
            HazardShot shot = {};
            if (!TryGetHazardShot(clientNum, self, skipEntity, &shot))
            {
                return false;
            }
            bot.hazardShotEntity = shot.entity;
            bot.hazardShotUntil = now + ExplosiveShot::durationMs;
            BotLog("hazard client %d shoots the enemy explosive, entity %d at %.0f %.0f %.0f", clientNum, shot.entity,
                shot.point[0], shot.point[1], shot.point[2]);
        }

        float point[3];
        if (!TryGetHazardPoint(bot.hazardShotEntity, point))
        {
            EndHazardShot(clientNum, "it is gone", false);
            return false;
        }
        if (now > bot.hazardShotUntil)
        {
            EndHazardShot(clientNum, "out of time", true);
            return false;
        }
        const float toX = point[0] - self.eye[0];
        const float toY = point[1] - self.eye[1];
        const float toZ = point[2] - self.eye[2];
        const float flatUnits = std::sqrt(toX * toX + toY * toY);
        const float yaw = std::atan2(toY, toX) * radToDeg;
        TurnView(clientNum, input, yaw, -std::atan2(toZ, flatUnits) * radToDeg, "hazard");
        const float distanceSq = toX * toX + toY * toY + toZ * toZ;
        const float distance = std::sqrt(distanceSq);

        if (selfWeapon.clipRounds <= 0)
        {
            input.buttons |= BUTTON_RELOAD;
            return true;
        }
        const bool wantAds = CanAds(selfWeapon, distanceSq, personality.hipScale);
        if (wantAds)
        {
            input.buttons |= BUTTON_ADS;
        }
        const bool isOnPoint = ConeDot(self.eye, point, input.angles[1], input.angles[0]) > ExplosiveShot::coneDot;
        if (!isOnPoint || IsTeammateInLine(clientNum, self, distance, input))
        {
            return true;
        }
        if (selfWeapon.isFullAuto)
        {
            input.buttons |= BUTTON_ATTACK;
            bot.lastFireTime = now;
        }
        else if (bot.semiCooldown <= 0)
        {
            input.buttons |= BUTTON_ATTACK;
            bot.semiCooldown = SemiGapMs(skill, bot.skillIndex, selfWeapon);
            bot.lastFireTime = now;
        }
        return true;
    }


    void RunCombatAi(int clientNum, BotInput& input, bool useTraces)
    {
        BotState& bot = bots[clientNum];
        const BotSkill& skill = bot.skillRow;
        const PlayerView self = ReadPlayerView(clientNum);
        const playerState_t* playerState = PlayerStateOf(clientNum);
        const WeaponInfo selfWeapon = ReadWeapon(playerState);
        const bool meleeForced = selfWeapon.index != 0 && IsDryGun(playerState, selfWeapon.index)
            && FindSecondGun(playerState, static_cast<unsigned short>(selfWeapon.index)) == 0;
        if (meleeForced != bot.meleeForced)
        {
            bot.meleeForced = meleeForced;
            if (meleeForced)
            {
                BotLog("melee client %d goes melee only: %s has no rounds left", clientNum, BG_GetWeaponName(selfWeapon.index));
            }
            else
            {
                BotLog("melee client %d has rounds again", clientNum);
            }
        }
        Personality personality = bot.personality;
        if (meleeForced)
        {
            personality.isMeleeOnly = true;
        }
        const float distMulti = selfWeapon.distMulti;

        input.buttons = 0;
        input.offhandWeapon = 0;
        input.forward = 0;
        input.right = 0;
        input.meleeYaw = 0.0f;
        input.meleeDist = 0;

        if (bot.semiCooldown > 0)
        {
            bot.semiCooldown -= serverFrameMs;
        }

        if (!self.isPlaying)
        {
            bot.aiMode = bot.hasSpawnedOnce ? "dead" : "menu";
            bot.targetClient = -1;
            bot.hasDamageBaseline = false;
            if (bot.hasSpawnedOnce)
            {
                if (!bot.deathRecorded)
                {
                    bot.deathRecorded = true;
                    bot.hasDeathPos = true;
                    FeetOf(self, bot.deathPos);
                }
                input.isActive = false;

                if (bot.deadSince == 0)
                {
                    bot.deadSince = ServerTimeMs();
                    if (RollPercent(KillCam::skipPercent))
                    {
                        bot.skipCamNextTime = bot.deadSince + KillCam::skipStartMs + IrandMs(0, KillCam::skipStartJitterMs);
                    }
                    else
                    {
                        bot.skipCamNextTime = bot.deadSince + KillCam::watchMs;
                        BotLog("killcam client %d watches it", clientNum);
                    }
                }
            }
            return;
        }

        const int now = ServerTimeMs();
        DriveSwap(clientNum, playerState, input, now);
        if (personality.holdsSecondary && !bot.swapWeapon && bot.yyFrames == 0)
        {
            const unsigned short preferred = PreferredHeldWeapon(personality, playerState);
            if (preferred && selfWeapon.index != preferred)
            {
                bot.swapWeapon = preferred;
                bot.swapIsSidearm = false;
                bot.swapGiveUpTime = now + WeaponSwap::giveUpMs;
                input.weapon = preferred;
                BotLog("hand client %d takes out %s", clientNum, WeaponNameOf(preferred));
            }
        }

        {
            const bool roundsLanded = selfWeapon.index && selfWeapon.index == bot.prevClipWeapon
                && selfWeapon.clipRounds > bot.prevClipRounds;
            const bool roundFired = selfWeapon.index && selfWeapon.index == bot.prevClipWeapon
                && selfWeapon.clipRounds < bot.prevClipRounds;
            bot.prevClipRounds = selfWeapon.clipRounds;
            bot.prevClipWeapon = selfWeapon.index;
            if (roundsLanded)
            {
                bot.reloadGuardUntilTime = 0;
            }
            if (roundFired)
            {
                KickView(clientNum, playerState, selfWeapon.index);
            }
            if (roundsLanded && bot.yyFrames == 0 && !bot.swapWeapon && !bot.swapBackTime
                && bot.skillIndex >= Reload::cancelSkillMin
                && RollPercent(ScaleByTrait(Reload::cancelPercent, personality.tricks)))
            {
                bot.reloadCancelAtTime = now + IrandMs(Reload::cancelDelayMinMs, Reload::cancelDelayMaxMs);
            }
            if (bot.reloadCancelAtTime != 0 && now >= bot.reloadCancelAtTime)
            {
                bot.reloadCancelAtTime = 0;
                const unsigned short partner = FlickPartner(playerState, selfWeapon.index);
                if (partner && bot.yyFrames == 0 && !bot.swapWeapon && !bot.swapBackTime)
                {
                    bot.yyWeapon = static_cast<unsigned short>(selfWeapon.index);
                    bot.yySidearm = partner;
                    bot.yyFrames = YyPeriodFrames(selfWeapon);
                    bot.yyPeriodFrames = bot.yyFrames;
                }
            }
            if (bot.yyFrames > 0 && !bot.swapWeapon)
            {
                --bot.yyFrames;
                if (bot.yyPeriodFrames <= 0)
                {
                    bot.yyPeriodFrames = YySwap::periodFrameCount;
                }
                const int phase = bot.yyFrames % bot.yyPeriodFrames;
                if (phase == bot.yyPeriodFrames - 1)
                {
                    input.weapon = bot.yySidearm;
                }
                else if (phase == bot.yyPeriodFrames - 2)
                {
                    input.weapon = bot.yyWeapon;
                }
            }
        }

        ReadHurt(clientNum, self, now);

        PlayerView target = {};
        const int chosen = SelectTarget(clientNum, self, selfWeapon, input, useTraces, now, &target);
        bot.targetClient = chosen;
        if (chosen >= 0)
        {
            EndHazardShot(clientNum, "an enemy turned up", false);
        }
        ApplyFightSkill(clientNum, chosen);
        if (chosen >= 0 && now < bot.reloadGuardUntilTime && selfWeapon.clipRounds > 0 && bot.yyFrames == 0
            && !bot.swapWeapon && !bot.swapBackTime && bot.skillIndex >= Reload::cancelSkillMin
            && DistanceSq2D(self.eye, target.eye) < WeaponSwap::rangeSq * WeaponSwap::reachMulti * WeaponSwap::reachMulti
            && RollPercent(ScaleByTrait(Reload::cancelPercent, personality.tricks)))
        {
            const unsigned short partner = FlickPartner(playerState, selfWeapon.index);
            if (partner)
            {
                bot.yyWeapon = static_cast<unsigned short>(selfWeapon.index);
                bot.yySidearm = partner;
                bot.yyFrames = YyPeriodFrames(selfWeapon);
                bot.yyPeriodFrames = bot.yyFrames;
                bot.reloadGuardUntilTime = 0;
                BotLog("reload client %d cancels for client %d with %d rounds", clientNum, chosen, selfWeapon.clipRounds);
            }
        }
        if (chosen < 0)
        {
            bot.aiMode = "idle";
            bot.flinchPending = false;
            if (FinishThrow(clientNum, self, playerState, input))
            {
                return;
            }
            if (RunHazardShot(clientNum, self, selfWeapon, personality, input, now))
            {
                bot.aiMode = "hazard";
                return;
            }
            if (TryPlaceEquipment(clientNum, self, playerState, personality, input, now))
            {
                bot.aiMode = "equipment";
                return;
            }
            if (TryUtilityThrow(clientNum, self, playerState, personality, input, now))
            {
                bot.aiMode = "throw";
                return;
            }

            const bool isConfirming = now < bot.confirmUntilTime;
            const bool isPostKill = now < bot.postKillUntilTime;
            if (!isConfirming && !isPostKill)
            {
                TryStartHeardWallbang(clientNum, self, personality, now);
            }
            const bool isHeardBanging = !isConfirming && !isPostKill && now < bot.heardBangUntilTime;
            const bool looksAtShot = !isPostKill && !isHeardBanging
                && ((bot.hasHurtBearing && now < bot.hurtLookUntilTime) || now < bot.listenUntilTime);
            IdleHoldingProne(clientNum, self, input, !isConfirming && !isPostKill && !looksAtShot && !isHeardBanging, now);
            const bool hasTurned = bot.turnCount > 0;
            if (isConfirming)
            {
                const float toX = bot.lastSeenPos[0] - self.eye[0];
                const float toY = bot.lastSeenPos[1] - self.eye[1];
                const float toZ = bot.lastSeenPos[2] - Aim::chestDrop - self.eye[2];
                const float bodyYaw = std::atan2(toY, toX) * radToDeg;
                const float bodyPitch = -std::atan2(toZ, std::sqrt(toX * toX + toY * toY)) * radToDeg;
                if (!hasTurned)
                {
                    TurnView(clientNum, input, bodyYaw, bodyPitch, "confirm");
                }
                input.buttons |= bot.sentButtons & BUTTON_ADS;
            }
            else if (isPostKill)
            {
                if (!hasTurned)
                {
                    TurnView(clientNum, input, input.angles[1] + bot.sweepSign * Aim::postKillSweepDeg, 0.0f, "postkill");
                }
            }
            else if (isHeardBanging)
            {
                const float toX = bot.heardBangPoint[0] - self.eye[0];
                const float toY = bot.heardBangPoint[1] - self.eye[1];
                const float toZ = bot.heardBangPoint[2] - self.eye[2];
                const float flatUnits = std::sqrt(toX * toX + toY * toY);
                if (!hasTurned)
                {
                    TurnView(clientNum, input, std::atan2(toY, toX) * radToDeg, -std::atan2(toZ, flatUnits) * radToDeg,
                        "wallbang");
                }
                const float bangDistSq = toX * toX + toY * toY + toZ * toZ;
                const bool isOnPoint = ConeDot(self.eye, bot.heardBangPoint, input.angles[1], input.angles[0]) > Aim::fireConeDotHip;
                if (selfWeapon.index && selfWeapon.hasAmmo && selfWeapon.clipRounds > 0 && isOnPoint
                    && !IsTeammateInLine(clientNum, self, std::sqrt(bangDistSq), input))
                {
                    if (selfWeapon.isFullAuto)
                    {
                        input.buttons |= BUTTON_ATTACK;
                        bot.lastFireTime = now;
                    }
                    else if (bot.semiCooldown <= 0)
                    {
                        input.buttons |= BUTTON_ATTACK;
                        bot.semiCooldown = SemiGapMs(skill, bot.skillIndex, selfWeapon);
                        bot.lastFireTime = now;
                    }
                }
                if (CanAds(selfWeapon, bangDistSq, personality.hipScale))
                {
                    input.buttons |= BUTTON_ADS;
                }
            }
            else if (looksAtShot)
            {
                if (!hasTurned)
                {
                    HurtLook(clientNum, input, now);
                }
                input.buttons &= ~BUTTON_ADS;
            }

            if (now < bot.lingerUntilTime)
            {
                input.buttons |= BUTTON_ATTACK;
                input.buttons |= bot.sentButtons & BUTTON_ADS;
            }

            bot.scopeMisses = 0;
            const float idleAds = playerState->fWeaponPosFrac;
            const bool isBolting = now - bot.lastFireTime < YySwap::afterShotMinMs;
            const bool isReloading = now < bot.reloadGuardUntilTime;
            if (personality.isQuickscoper && !bot.swapWeapon && !bot.swapBackTime && idleAds <= 0.0f && !isBolting && !isReloading)
            {
                if (bot.yyFrames == 0 && now >= bot.yyNextTime)
                {
                    bot.yyNextTime = now + IrandMs(YySwap::gapMinMs, YySwap::gapMaxMs);
                    const unsigned short partner = FlickPartner(playerState, selfWeapon.index);
                    if (selfWeapon.weapClass == weapClassSniper && partner
                        && RollPercent(ScaleByTrait(tuning.yy, personality.tricks)))
                    {
                        bot.yyWeapon = static_cast<unsigned short>(selfWeapon.index);
                        bot.yySidearm = partner;
                        bot.yyPeriodFrames = YyPeriodFrames(selfWeapon);
                        bot.yyFrames = IrandMs(YySwap::repeatsMin, YySwap::repeatsMax) * bot.yyPeriodFrames;
                        input.weapon = partner;
                        BotLog("yy client %d", clientNum);
                    }
                }
            }

            const bool isHolding = IsHolding(clientNum);
            const bool isDry = selfWeapon.clipRounds == 0;
            const bool isLow = selfWeapon.clipRounds < LowClipRounds(selfWeapon);
            if (selfWeapon.index && !bot.swapWeapon
                && (isHolding ? (isDry || isLow)
                              : ((isDry && IsQuiet(bot, now)) || (isLow && IsSafeToReload(bot, now)))))
            {
                input.buttons |= BUTTON_RELOAD;
                if (now >= bot.reloadGuardUntilTime)
                {
                    bot.reloadGuardUntilTime = now + ReloadGuardMs(bot.loadout, selfWeapon);
                }
            }

            const gentity_t* selfEntity = &g_entities[clientNum];
            const int health = selfEntity->health;
            if (tuning.cover && health > 0 && health < Health::low && now < bot.hurtUntilTime + 3000
                && now >= bot.coverCooldownTime && bot.task.kind != TaskCover && !isHolding
                && bot.lastAttacker >= 0 && RollPercent(50 + personality.caution / 2))
            {
                bot.coverCooldownTime = now + SharedTiming::coverCooldownMs;
                float threat[3] = { bot.lastSeenPos[0], bot.lastSeenPos[1], bot.lastSeenPos[2] };
                if (bot.hasHurtBearing)
                {
                    const float bearingRad = bot.hurtBearingYaw / radToDeg;
                    threat[0] = self.eye[0] + std::cos(bearingRad) * ExplosiveShot::coverThreatUnits;
                    threat[1] = self.eye[1] + std::sin(bearingRad) * ExplosiveShot::coverThreatUnits;
                    threat[2] = self.eye[2];
                }
                RequestCover(clientNum, self, threat);
            }
            return;
        }

        const float dx = target.eye[0] - self.eye[0];
        const float dy = target.eye[1] - self.eye[1];
        const float dz = target.eye[2] - self.eye[2];
        const float distanceSq = dx * dx + dy * dy + dz * dz;

        int sight = SightOn(clientNum, self, target, useTraces);
        if (sight != 0 && bot.noTraceTime > Reaction::reacquireBlindMs && now >= bot.hurtUntilTime
            && ConeDot(self.eye, target.eye, input.angles[1], input.angles[0]) < Reaction::reacquireConeDot)
        {
            sight = 0;
        }
        const bool hasSight = sight != 0;
        bot.sightAtFeet = sight == 2;

        if (hasSight)
        {
            float targetFeet[3];
            FeetOf(target, targetFeet);
            ReportSighting(self.team, bot.targetClient, targetFeet, now);
            bot.lastEnemySeenTime = now;
            bot.noTraceTime = 0;
            float rangeScale = RangeTimeScale(skill, distanceSq, distMulti)
                * NoticeScale(bot, self, target, input);
            if (bot.lastAttacker >= 0 && bot.lastAttacker == bot.targetClient && rangeScale < Aim::shooterTimeScaleFloor)
            {
                rangeScale = Aim::shooterTimeScaleFloor;
            }
            bot.traceTime += static_cast<int>(serverFrameMs * rangeScale);
            if (bot.traceTime < 0)
            {
                bot.traceTime = 0;
            }
            bot.lastSeenPos[0] = target.eye[0];
            bot.lastSeenPos[1] = target.eye[1];
            bot.lastSeenPos[2] = target.eye[2];
            bot.lastSeenFeetZ = target.feetZ;
        }
        else
        {
            bot.noTraceTime += serverFrameMs;
            bot.traceTime -= static_cast<int>(serverFrameMs * traceBleedBySkill[bot.skillIndex]);
            if (bot.traceTime < 0)
            {
                bot.traceTime = 0;
            }
            if (bot.noTraceTime > skill.rememberTime)
            {
                bot.aiMode = "idle";
                bot.targetClient = -1;
                OnTargetLost(clientNum, chosen, bot.lastSeenPos);
                if (FinishThrow(clientNum, self, playerState, input))
                {
                    return;
                }
                Idle(clientNum, self, input);
                return;
            }
        }

        bot.aiMode = hasSight ? "combat" : "lost";
        AimAndFire(clientNum, self, target, hasSight, input);
        if (hasSight)
        {
            bot.fightMoveForward = input.forward;
            bot.fightMoveRight = input.right;
        }
        else if (bot.noTraceTime <= Ads::sightFlickerMs && input.forward == 0 && input.right == 0)
        {
            input.forward = bot.fightMoveForward;
            input.right = bot.fightMoveRight;
        }
        if (bot.wantsStillShot)
        {
            bot.wantsStillShot = false;
            input.forward = 0;
            input.right = 0;
            input.buttons &= ~BUTTON_SPRINT;
            bot.wasWalking = false;
        }
    }


    static bool CanSeeFromProne(int clientNum, const PlayerView& self, const PlayerView& target)
    {
        const float proneEye[3] = { self.eye[0], self.eye[1], self.feetZ + ViewHeight::proneEyeRise };
        const float chest[3] = { target.eye[0], target.eye[1], target.eye[2] - Aim::chestDrop };
        return SightLine(proneEye, chest, clientNum);
    }


    static bool IsGrenadeInHand(const playerState_t* playerState)
    {
        const int state = playerState->weaponstate;
        return state >= WEAPON_OFFHAND_INIT && state <= WEAPON_OFFHAND_START;
    }


    static bool IsTeammateNear(int clientNum, const PlayerView& self, const float* point)
    {
        if (self.team == 0)
        {
            return false;
        }
        const int numClients = BotMaxClients();
        for (int other = 0; other < numClients; ++other)
        {
            if (other == clientNum)
            {
                continue;
            }
            const PlayerView mate = ReadPlayerView(other);
            if (!mate.isPlaying || mate.team != self.team)
            {
                continue;
            }
            float feet[3];
            FeetOf(mate, feet);
            if (DistanceSq2D(feet, point) < Throw::mateClearSq)
            {
                return true;
            }
        }
        return false;
    }


    static void AimGrenadeAt(int clientNum, BotInput& input, float yaw, float pitch)
    {
        BotState& bot = bots[clientNum];
        NoteTurn(bot, "throw", yaw);
        const float share = grenadeTurnBySkill[bot.skillIndex];
        const float rate = turnRateDegBySkill[bot.skillIndex];
        const float yawStep = TurnStep(AngleDelta(input.angles[1], yaw), share, rate);
        input.angles[1] += yawStep;
        KeepMoveHeading(input, yawStep);
        input.angles[0] += TurnStep(AngleDelta(input.angles[0], pitch), share, rate);
        input.angles[2] = 0.0f;
    }


    static bool IsThrowAimOff(const BotInput& input, const BotState& bot)
    {
        return std::fabs(AngleDelta(input.angles[1], bot.grenadeYaw)) > Throw::releaseErrorDeg
            || std::fabs(AngleDelta(input.angles[0], bot.grenadePitch)) > Throw::releaseErrorDeg;
    }


    static bool SolveThrow(int clientNum, const PlayerView& self, int weaponIndex, const float* target, float* outYaw,
                           float* outPitch)
    {
        const float dx = target[0] - self.eye[0];
        const float dy = target[1] - self.eye[1];
        const float dz = target[2] - self.eye[2];
        const float range = std::sqrt(dx * dx + dy * dy);
        *outYaw = std::atan2(dy, dx) * radToDeg;

        float pitchUpDeg = Grenade::upMin + range * Grenade::upPerUnit;
        if (pitchUpDeg > Grenade::upMax)
        {
            pitchUpDeg = Grenade::upMax;
        }
        pitchUpDeg += dz * Grenade::upPerHeight;

        const WeaponDef* weaponDef = WeaponDefOf(weaponIndex);
        const float speed = weaponDef
            ? static_cast<float>(weaponDef->iProjectileSpeed)
            : 0.0f;
        const float speedUp = weaponDef
            ? static_cast<float>(weaponDef->iProjectileSpeedUp)
            : 0.0f;
        if (speed > 1.0f && range > 1.0f)
        {
            const float speedSq = speed * speed;
            float flightSec = range / speed;
            bool isSolved = false;
            float solvedRad = 0.0f;
            for (int step = 0; step < Grenade::solveSteps; ++step)
            {
                const float rise = dz - speedUp * flightSec;
                const float discriminant = speedSq * speedSq
                    - Grenade::gravityUnits * (Grenade::gravityUnits * range * range + 2.0f * rise * speedSq);
                isSolved = discriminant >= 0.0f;
                if (!isSolved)
                {
                    break;
                }
                solvedRad = std::atan((speedSq - std::sqrt(discriminant)) / (Grenade::gravityUnits * range));
                flightSec = range / (speed * std::cos(solvedRad));
            }
            if (isSolved)
            {
                pitchUpDeg = solvedRad * radToDeg + Flrand(Grenade::liftMinDeg, Grenade::liftMaxDeg);
            }
        }
        *outPitch = -pitchUpDeg;

        const float yawRad = *outYaw / radToDeg;
        const float pitchRad = *outPitch / radToDeg;
        const float end[3] = {
            self.eye[0] + std::cos(pitchRad) * std::cos(yawRad) * Grenade::sightUnits,
            self.eye[1] + std::cos(pitchRad) * std::sin(yawRad) * Grenade::sightUnits,
            self.eye[2] - std::sin(pitchRad) * Grenade::sightUnits,
        };
        return SightLine(self.eye, end, clientNum);
    }


    static int SeenAreaCount(int area)
    {
        int seen = 0;
        const int areaCount = waypoints::AreaCount();
        for (int other = 0; other < areaCount; ++other)
        {
            if (other != area && waypoints::AreasSee(area, other))
            {
                ++seen;
            }
        }
        return seen;
    }

    static int PickThrowPoint(int clientNum, bool isAtLastSeen, float out[3])
    {
        const BotState& b = bots[clientNum];
        out[0] = b.lastSeenPos[0];
        out[1] = b.lastSeenPos[1];
        out[2] = b.lastSeenPos[2];
        if (isAtLastSeen)
        {
            return -1;
        }
        const float lastFeet[3] = { b.lastSeenPos[0], b.lastSeenPos[1], b.lastSeenFeetZ };
        int area = -1;
        if (FindHiddenAreas(AreaOfClient(clientNum), lastFeet, Throw::hiddenUnits, &area, 1) == 0)
        {
            return -1;
        }
        const float* origin = waypoints::Origin(waypoints::AreaAt(area)->node);
        out[0] = origin[0];
        out[1] = origin[1];
        out[2] = origin[2] + Throw::pointRise;
        return area;
    }

    static bool TryGrenade(int clientNum, const PlayerView& self, const playerState_t* playerState, BotInput& input,
                           bool allowSeen)
    {
        BotState& b = bots[clientNum];
        const int now = ServerTimeMs();

        if (b.grenadeThrowFrames > 0)
        {
            --b.grenadeThrowFrames;
            if (b.grenadeThrowFrames == Grenade::followFrames - 1 && IsThrowAimOff(input, b)
                && b.throwAimWaitFrames < Throw::aimWaitMax)
            {
                ++b.throwAimWaitFrames;
                b.grenadeThrowFrames = Grenade::followFrames;
            }
            if (b.grenadeThrowFrames >= Grenade::followFrames)
            {
                AimGrenadeAt(clientNum, input, b.grenadeYaw, b.grenadePitch);
                input.buttons |= BUTTON_FRAG;
                input.offhandWeapon = static_cast<unsigned short>(FindLethalOffhand(playerState));
                input.forward = 0;
                input.right = 0;
                return true;
            }

            if (b.grenadeThrowFrames == 0 && IsGrenadeInHand(playerState) && b.throwOverrunFrames < Throw::overrunMaxFrames)
            {
                b.grenadeThrowFrames = 1;
                ++b.throwOverrunFrames;
            }
            IdleHoldingProne(clientNum, self, input, false, now);
            input.buttons &= ~(BUTTON_SPRINT | BUTTON_ADS | BUTTON_ATTACK | BUTTON_MELEE
                               | BUTTON_RELOAD | BUTTON_JUMP);
            AimGrenadeAt(clientNum, input, b.grenadeYaw, b.grenadePitch);
            return true;
        }

        b.grenadeAtSeen = false;
        const int lethal = FindLethalOffhand(playerState);
        if (now < b.grenadeCooldownTime || (!allowSeen && b.noTraceTime < Grenade::minLostMs) || !lethal
            || b.grenadesThrown >= b.personality.grenadesPerLife || b.tacticalThrowFrames > 0 || now < b.nextThrowTime
            || (!allowSeen && b.noTraceTime > Grenade::maxLostMs))
        {
            return false;
        }

        float throwPoint[3];
        int throwArea = PickThrowPoint(clientNum, allowSeen, throwPoint);
        const float dx = throwPoint[0] - self.eye[0];
        const float dy = throwPoint[1] - self.eye[1];
        const float horizSq = dx * dx + dy * dy;
        if (horizSq < Grenade::minRangeSq || horizSq > Grenade::maxRangeSq)
        {
            return false;
        }
        int chance = ScaleByTrait(Grenade::chancePercent, b.personality.grenadeHabit);
        bool isCloset = throwArea >= 0 && SeenAreaCount(throwArea) <= Throw::closetSeenMax;
        if (isCloset)
        {
            chance *= Throw::closetThrowScale;
        }
        if (!RollPercent(chance))
        {
            return false;
        }
        if (throwArea >= 0 && !SightLine(b.lastSeenPos, throwPoint, clientNum))
        {
            throwArea = PickThrowPoint(clientNum, true, throwPoint);
            isCloset = false;
        }
        if (IsTeammateNear(clientNum, self, throwPoint))
        {
            return false;
        }
        if (!SolveThrow(clientNum, self, lethal, throwPoint, &b.grenadeYaw, &b.grenadePitch))
        {
            b.grenadeCooldownTime = now + Grenade::blockedMs;
            return false;
        }

        b.grenadeThrowFrames = Grenade::holdFrames + Grenade::followFrames;
        b.throwOverrunFrames = 0;
        b.throwAimWaitFrames = 0;
        b.grenadeCooldownTime = now + Grenade::cooldownMs;
        b.nextThrowTime = now + IrandMs(Throw::gapMinMs, Throw::gapMaxMs);
        b.grenadeAtSeen = allowSeen;
        ++b.grenadesThrown;
        AimGrenadeAt(clientNum, input, b.grenadeYaw, b.grenadePitch);
        input.buttons |= BUTTON_FRAG;
        input.offhandWeapon = static_cast<unsigned short>(lethal);
        input.forward = 0;
        input.right = 0;
        const char* placeNote = "";
        if (allowSeen)
        {
            placeNote = ", in sight";
        }
        else if (isCloset)
        {
            placeNote = ", into the closed room beside where they vanished";
        }
        else if (throwArea >= 0)
        {
            placeNote = ", into the hidden area beside where they vanished";
        }
        BotLog("frag client %d at %.0f %.0f %.0f pitch %.0f (%d of %d this life%s)", clientNum, throwPoint[0],
            throwPoint[1], throwPoint[2], b.grenadePitch, b.grenadesThrown, b.personality.grenadesPerLife, placeNote);
        return true;
    }

    static bool StartUtilityThrow(int clientNum, const PlayerView& self, BotInput& input, int weapon, bool isTactical,
                                  const float* point, const char* reason)
    {
        BotState& b = bots[clientNum];
        const int now = ServerTimeMs();
        if (IsTeammateNear(clientNum, self, point))
        {
            return false;
        }
        if (!SolveThrow(clientNum, self, weapon, point, &b.grenadeYaw, &b.grenadePitch))
        {
            if (isTactical)
            {
                b.tacticalCooldownTime = now + Grenade::blockedMs;
            }
            else
            {
                b.grenadeCooldownTime = now + Grenade::blockedMs;
            }
            return false;
        }
        b.throwOverrunFrames = 0;
        b.throwAimWaitFrames = 0;
        b.nextThrowTime = now + IrandMs(Throw::gapMinMs, Throw::gapMaxMs);
        input.offhandWeapon = static_cast<unsigned short>(weapon);
        if (isTactical)
        {
            b.tacticalThrowFrames = Tactical::holdFrames + Grenade::followFrames;
            b.tacticalCooldownTime = now + Tactical::cooldownMs;
            ++b.tacticalsThrown;
            input.buttons |= BUTTON_SMOKE;
        }
        else
        {
            b.grenadeThrowFrames = Grenade::holdFrames + Grenade::followFrames;
            b.grenadeCooldownTime = now + Grenade::cooldownMs;
            b.grenadeAtSeen = false;
            ++b.grenadesThrown;
            input.buttons |= BUTTON_FRAG;
        }
        AimGrenadeAt(clientNum, input, b.grenadeYaw, b.grenadePitch);
        input.forward = 0;
        input.right = 0;
        const char* kind = "frag";
        if (isTactical)
        {
            kind = "tactical";
        }
        BotLog("%s client %d at %.0f %.0f %.0f, %s", kind, clientNum, point[0], point[1], point[2], reason);
        return true;
    }


    static bool TryUtilityThrow(int clientNum, const PlayerView& self, const playerState_t* playerState,
                                const Personality& personality, BotInput& input, int now)
    {
        BotState& b = bots[clientNum];
        if (tuning.useGrenades == 0 || now < b.utilityCheckTime || b.grenadeThrowFrames > 0 || b.tacticalThrowFrames > 0
            || now < b.nextThrowTime || IsUsingObjective(clientNum) || b.swapWeapon
            || b.equipFrames > 0 || personality.isMeleeOnly || tuning.sniperLobby != 0)
        {
            return false;
        }
        b.utilityCheckTime = now + Utility::checkMs;
        const int lethal = FindLethalOffhand(playerState);
        int tactical = 0;
        if (tuning.tactical != 0 && !personality.isQuickscoper)
        {
            tactical = FindTacticalOffhand(playerState);
        }
        const bool mayLethal = lethal && now >= b.grenadeCooldownTime && b.grenadesThrown < personality.grenadesPerLife;
        const bool mayTactical = tactical && now >= b.tacticalCooldownTime && b.tacticalsThrown < personality.grenadesPerLife;
        if (!mayLethal && !mayTactical)
        {
            return false;
        }

        float feet[3];
        FeetOf(self, feet);
        float point[3] = {};
        const char* reason = nullptr;
        int chance = Utility::throwPercent;
        if (b.heardClient >= 0 && now - b.heardTime < Utility::heardFreshMs)
        {
            const PlayerView heard = ReadPlayerView(b.heardClient);
            if (heard.isPlaying && IsEnemy(self, heard))
            {
                const float bearing = Flrand(0.0f, 6.2831853f);
                const float fuzz = Flrand(0.0f, Utility::heardFuzzUnits);
                point[0] = heard.eye[0] + std::cos(bearing) * fuzz;
                point[1] = heard.eye[1] + std::sin(bearing) * fuzz;
                point[2] = heard.feetZ + Throw::pointRise;
                reason = "at a heard enemy";
            }
        }
        if (!reason && TryGetFreshIntel(self.team, feet, Utility::minUnits, Utility::maxUnits, Utility::intelFreshMs, point))
        {
            point[2] += Throw::pointRise;
            reason = "at a teammate's callout";
        }
        const bool isObjectiveTask = b.task.kind == TaskCapture;
        if (!reason && !b.isOpeningThrowDone && isObjectiveTask && now - b.lifeStartTime < Utility::openingThrowMs)
        {
            const float toObjectiveSq = DistanceSq2D(feet, b.task.point);
            if (toObjectiveSq > Utility::minUnits * Utility::minUnits && toObjectiveSq < Utility::maxUnits * Utility::maxUnits)
            {
                b.isOpeningThrowDone = true;
                point[0] = b.task.point[0];
                point[1] = b.task.point[1];
                point[2] = b.task.point[2] + Throw::pointRise;
                reason = "onto the objective on the way in";
                chance = Utility::openingThrowPercent;
            }
        }
        if (!reason)
        {
            return false;
        }
        const float distanceSq = DistanceSq2D(feet, point);
        if (distanceSq < Utility::minUnits * Utility::minUnits || distanceSq > Utility::maxUnits * Utility::maxUnits)
        {
            return false;
        }
        if (!RollPercent(ScaleByTrait(chance * tuning.useGrenades / 100, personality.grenadeHabit)))
        {
            return false;
        }
        const bool isPushing = b.task.kind == TaskHunt || b.task.kind == TaskPush;
        bool useTactical = !mayLethal;
        if (mayLethal && mayTactical && isPushing && distanceSq < Tactical::pushRangeSq)
        {
            useTactical = RollPercent(Tactical::pushPercent);
        }
        if (useTactical)
        {
            return StartUtilityThrow(clientNum, self, input, tactical, true, point, reason);
        }
        return StartUtilityThrow(clientNum, self, input, lethal, false, point, reason);
    }


    static bool IsEquipmentName(const char* name)
    {
        return name && HasSubstring(name, "proxmine");
    }


    static int FindEquipment(const playerState_t* playerState)
    {
        return FindHeldWeapon(playerState, [](int index)
        {
            const WeaponDef* weaponDef = WeaponDefOf(index);
            return weaponDef && weaponDef->inventoryType == WEAPINVENTORY_OFFHAND && IsEquipmentName(WeaponNameOf(index));
        });
    }


    static bool TryPlaceEquipment(int clientNum, const PlayerView& self, const playerState_t* playerState,
                                  const Personality& personality, BotInput& input, int now)
    {
        BotState& b = bots[clientNum];
        if (b.equipFrames > 0 && now > b.equipGiveUpTime)
        {
            b.equipFrames = 0;
            BotLog("equipment client %d gives up putting it down", clientNum);
            return false;
        }
        if (b.equipFrames > 0)
        {
            --b.equipFrames;
            AimGrenadeAt(clientNum, input, b.grenadeYaw, b.grenadePitch);
            input.forward = 0;
            input.right = 0;
            input.buttons &= ~(BUTTON_SPRINT | BUTTON_ADS | BUTTON_ATTACK | BUTTON_PRONE);
            const bool isOnAim = !IsThrowAimOff(input, b);
            if (b.equipFrames < Equipment::pressFrames)
            {
                if (!isOnAim)
                {
                    b.equipFrames = Equipment::pressFrames;
                    return true;
                }
                input.buttons |= BUTTON_FRAG;
                input.offhandWeapon = static_cast<unsigned short>(FindEquipment(playerState));
            }
            return true;
        }
        if (tuning.equipment == 0 || b.isEquipmentDone || now < b.equipCheckTime || !IsHolding(clientNum)
            || (b.task.kind != TaskHold && b.task.kind != TaskDefend) || b.task.until - now < Equipment::minHoldLeftMs
            || personality.isMeleeOnly || b.grenadeThrowFrames > 0 || b.tacticalThrowFrames > 0)
        {
            return false;
        }
        b.equipCheckTime = now + Equipment::checkMs;
        const int item = FindEquipment(playerState);
        b.isEquipmentDone = true;
        if (!item || !RollPercent(ScaleByTrait(Equipment::percent, personality.caution))
            || !IsViewOpen(clientNum, self, b.task.lookYaw + 180.0f, Equipment::plantUnits))
        {
            return false;
        }
        const char* itemName = WeaponNameOf(item);
        b.grenadeYaw = b.task.lookYaw + 180.0f;
        b.grenadePitch = Equipment::plantPitchDeg;
        b.equipFrames = Equipment::turnFrames + Equipment::pressFrames;
        b.equipGiveUpTime = now + Equipment::giveUpMs;
        BotLog("equipment client %d puts its %s behind its hold at %.0f %.0f %.0f", clientNum, itemName,
            self.eye[0], self.eye[1], self.feetZ);
        AimGrenadeAt(clientNum, input, b.grenadeYaw, b.grenadePitch);
        input.forward = 0;
        input.right = 0;
        return true;
    }


    static bool BurstAllows(int clientNum, const WeaponInfo& weapon, const playerState_t* playerState, float distanceSq, int now)
    {
        BotState& b = bots[clientNum];
        if (tuning.burst == 0 || distanceSq < Burst::sprayRangeSq)
        {
            return true;
        }

        if (weapon.hasStats)
        {
            const float bloom = playerState->aimSpreadScale / 255.0f;
            float restDeg = 0.0f;
            float maxDeg = 0.0f;
            SpreadRangeDeg(weapon, playerState, &restDeg, &maxDeg);
            const float spreadDeg = restDeg + (maxDeg - restDeg) * bloom;
            const float bodyDeg = std::atan(Bloom::bodyHalfWidth / std::sqrt(distanceSq)) * radToDeg;
            const float bodyAllowance = Bloom::bodyMulti * (1.0f + static_cast<float>(6 - b.skillIndex) * Bloom::lowSkillShare);
            if (spreadDeg > bodyDeg * bodyAllowance && spreadDeg > restDeg * Bloom::overRest)
            {
                b.isBloomBlocked = true;
                return false;
            }

            if (now >= b.burstEndTime)
            {
                b.isBurstFiring = !b.isBurstFiring;
                if (!b.isBurstFiring)
                {
                    int decayMs = 0;
                    if (weapon.stats.hip.decayRate > 0.0f)
                    {
                        decayMs = static_cast<int>(bloom / weapon.stats.hip.decayRate * 1000.0f);
                    }
                    b.burstEndTime = now + decayMs + IrandMs(Burst::fingerMinMs, Burst::fingerMaxMs);
                }
                else
                {
                    int rounds = ShotsToKill(weapon.stats, std::sqrt(distanceSq)) + Burst::overRounds
                        + IrandMs(0, 1 + (6 - b.skillIndex) / 2);
                    if (distanceSq > Tap::rangeSq && b.personality.sightDiscipline >= Tap::disciplineMin)
                    {
                        rounds = IrandMs(Tap::roundsMin, Tap::roundsMax);
                    }
                    b.burstEndTime = now + rounds * weapon.stats.fireTimeMs;
                }
            }
            return b.isBurstFiring;
        }

        if (now >= b.burstEndTime)
        {
            b.isBurstFiring = !b.isBurstFiring;
            if (!b.isBurstFiring)
            {
                b.burstEndTime = now + IrandMs(Burst::gapMinMs, Burst::gapMaxMs);
            }
            else if (distanceSq > Burst::farRangeSq)
            {
                b.burstEndTime = now + IrandMs(Burst::farMinMs, Burst::farMaxMs);
            }
            else
            {
                b.burstEndTime = now + IrandMs(Burst::midMinMs, Burst::midMaxMs);
            }
        }
        return b.isBurstFiring;
    }


    static bool TryTactical(int clientNum, const PlayerView& self, const playerState_t* playerState, BotInput& input)
    {
        BotState& b = bots[clientNum];
        const int now = ServerTimeMs();

        if (b.tacticalThrowFrames > 0)
        {
            --b.tacticalThrowFrames;
            if (b.tacticalThrowFrames == Grenade::followFrames - 1 && IsThrowAimOff(input, b)
                && b.throwAimWaitFrames < Throw::aimWaitMax)
            {
                ++b.throwAimWaitFrames;
                b.tacticalThrowFrames = Grenade::followFrames;
            }
            if (b.tacticalThrowFrames >= Grenade::followFrames)
            {
                AimGrenadeAt(clientNum, input, b.grenadeYaw, b.grenadePitch);
                input.buttons |= BUTTON_SMOKE;
                input.offhandWeapon = static_cast<unsigned short>(FindTacticalOffhand(playerState));
                input.forward = 0;
                input.right = 0;
                return true;
            }

            if (b.tacticalThrowFrames == 0 && IsGrenadeInHand(playerState) && b.throwOverrunFrames < Throw::overrunMaxFrames)
            {
                b.tacticalThrowFrames = 1;
                ++b.throwOverrunFrames;
            }
            IdleHoldingProne(clientNum, self, input, false, now);
            input.buttons &= ~(BUTTON_SPRINT | BUTTON_ADS | BUTTON_ATTACK | BUTTON_MELEE
                               | BUTTON_RELOAD | BUTTON_JUMP);
            AimGrenadeAt(clientNum, input, b.grenadeYaw, b.grenadePitch);
            return true;
        }

        const int tactical = FindTacticalOffhand(playerState);
        if (tuning.tactical == 0 || tuning.sniperLobby != 0 || b.personality.isQuickscoper || now < b.tacticalCooldownTime
            || b.noTraceTime < Grenade::minLostMs || b.noTraceTime > Grenade::maxLostMs
            || !tactical || b.tacticalsThrown >= b.personality.grenadesPerLife
            || b.grenadeThrowFrames > 0 || now < b.nextThrowTime)
        {
            return false;
        }

        float throwPoint[3];
        int throwArea = PickThrowPoint(clientNum, false, throwPoint);
        const float dx = throwPoint[0] - self.eye[0];
        const float dy = throwPoint[1] - self.eye[1];
        const float horizSq = dx * dx + dy * dy;
        if (horizSq < Tactical::minRangeSq || horizSq > Tactical::maxRangeSq)
        {
            return false;
        }
        int chance = ScaleByTrait(Tactical::chancePercent, b.personality.grenadeHabit);
        if (throwArea >= 0 && SeenAreaCount(throwArea) <= Throw::closetSeenMax)
        {
            chance *= Throw::closetThrowScale;
        }
        if (!RollPercent(chance))
        {
            return false;
        }
        if (throwArea >= 0 && !SightLine(b.lastSeenPos, throwPoint, clientNum))
        {
            throwArea = PickThrowPoint(clientNum, true, throwPoint);
        }
        if (IsTeammateNear(clientNum, self, throwPoint))
        {
            return false;
        }
        if (!SolveThrow(clientNum, self, tactical, throwPoint, &b.grenadeYaw, &b.grenadePitch))
        {
            b.tacticalCooldownTime = now + Grenade::blockedMs;
            return false;
        }

        b.tacticalThrowFrames = Tactical::holdFrames + Grenade::followFrames;
        b.throwOverrunFrames = 0;
        b.throwAimWaitFrames = 0;
        b.tacticalCooldownTime = now + Tactical::cooldownMs;
        b.nextThrowTime = now + IrandMs(Throw::gapMinMs, Throw::gapMaxMs);
        ++b.tacticalsThrown;
        AimGrenadeAt(clientNum, input, b.grenadeYaw, b.grenadePitch);
        input.buttons |= BUTTON_SMOKE;
        input.offhandWeapon = static_cast<unsigned short>(tactical);
        input.forward = 0;
        input.right = 0;
        const char* placeNote = "";
        if (throwArea >= 0)
        {
            placeNote = ", into the hidden area beside where they vanished";
        }
        BotLog("tactical client %d at %.0f %.0f %.0f%s", clientNum, throwPoint[0], throwPoint[1], throwPoint[2], placeNote);
        return true;
    }


    static int JumpShotPercent(const BotState& bot, int scale, float distanceSq)
    {
        int percent = bot.jumpshotPercent * scale / 100;
        if (distanceSq < JumpShot::surpriseRangeSq)
        {
            percent = percent * JumpShot::surpriseScale * tuning.jumpshot / 100;
        }
        return percent;
    }


    static int SniperAdsInMs(int weaponIndex)
    {
        int adsInMs = Sniper::adsFallbackMs;
        GunStats stats = {};
        if (TryGetGunStats(WeaponNameOf(weaponIndex), &stats) && stats.adsInTimeMs > 0)
        {
            adsInMs = stats.adsInTimeMs;
        }
        return adsInMs;
    }


    static int QuickscopeBeatMs(int skillIndex, const WeaponInfo& weapon)
    {
        int beat = IrandMs(Quickscope::beatMinMs, Quickscope::beatMaxMs) - skillIndex * Quickscope::beatSkillMs;
        if (beat < Quickscope::beatFloorMs)
        {
            beat = Quickscope::beatFloorMs;
        }
        if (weapon.hasStats && beat < weapon.stats.adsOutTimeMs)
        {
            beat = weapon.stats.adsOutTimeMs;
        }
        return beat;
    }


    static float WallbangShareFor(const float* eye, int weaponIndex, const float* point)
    {
        const WeaponDef* def = WeaponDefOf(weaponIndex);
        if (!def)
        {
            return 0.0f;
        }
        return navgen::PenetrationShare(eye, point, def->penetrateType, 1.0f);
    }

    static bool IsWallbanging(const BotState& bot, int now)
    {
        return now < bot.wallbangUntilTime && bot.wallbangTarget == bot.targetClient;
    }

    static void TryStartWallbang(int clientNum, const PlayerView& self, const Personality& personality, int now)
    {
        BotState& bot = bots[clientNum];
        if (bot.hasWallbangRoll)
        {
            return;
        }
        bot.hasWallbangRoll = true;
        if (personality.isQuickscoper || personality.isMeleeOnly)
        {
            return;
        }
        const WeaponInfo weapon = ReadWeapon(PlayerStateOf(clientNum));
        if (!weapon.index || !weapon.hasAmmo || weapon.clipRounds <= 0 || weapon.weapClass == weapClassSpread
            || weapon.weapClass == weapClassSniper || weapon.weapClass == weapClassGrenade)
        {
            return;
        }
        const float dx = bot.lastSeenPos[0] - self.eye[0];
        const float dy = bot.lastSeenPos[1] - self.eye[1];
        const float dz = bot.lastSeenPos[2] - self.eye[2];
        if (dx * dx + dy * dy + dz * dz > Wallbang::maxRangeSq)
        {
            return;
        }
        if (!RollPercent(ScaleByTrait(Wallbang::percentBySkill[bot.skillIndex], personality.aggression)))
        {
            return;
        }
        const float chest[3] = { bot.lastSeenPos[0], bot.lastSeenPos[1], bot.lastSeenPos[2] - Aim::chestDrop };
        const float share = WallbangShareFor(self.eye, weapon.index, chest);
        if (share >= Wallbang::openShare || navgen::IsRenderBlocked(self.eye, chest))
        {
            BotLog("wallbang client %d holds off client %d: nothing solid between, only drawn cover hides them", clientNum,
                bot.targetClient);
            return;
        }
        if (share < Wallbang::minShare)
        {
            BotLog("wallbang client %d holds off client %d: %.2f of a round would get through", clientNum,
                bot.targetClient, share);
            return;
        }
        bot.wallbangUntilTime = now + IrandMs(Wallbang::minMs, Wallbang::maxMs);
        bot.wallbangTarget = bot.targetClient;
        BotLog("wallbang client %d fires through the wall at client %d, %.2f of each round gets through", clientNum,
            bot.targetClient, share);
    }

    static void TryStartHeardWallbang(int clientNum, const PlayerView& self, const Personality& personality, int now)
    {
        BotState& bot = bots[clientNum];
        if (bot.heardClient < 0 || now - bot.heardTime > HeardWallbang::freshMs || now < bot.heardBangNextTime)
        {
            return;
        }
        bot.heardBangNextTime = now + HeardWallbang::cooldownMs;
        if (personality.isQuickscoper || personality.isMeleeOnly)
        {
            return;
        }
        const PlayerView heard = ReadPlayerView(bot.heardClient);
        if (!IsEnemy(self, heard))
        {
            return;
        }
        const float dx = heard.eye[0] - self.eye[0];
        const float dy = heard.eye[1] - self.eye[1];
        const float dz = heard.eye[2] - self.eye[2];
        if (dx * dx + dy * dy + dz * dz > HeardWallbang::rangeSq)
        {
            return;
        }
        const int here = AreaOfClient(clientNum);
        const int there = AreaOfClient(bot.heardClient);
        if (here < 0 || there < 0 || waypoints::AreasSee(here, there)
            || waypoints::WallbangShare(here, there) < HeardWallbang::tableMin)
        {
            return;
        }
        const WeaponInfo weapon = ReadWeapon(PlayerStateOf(clientNum));
        if (!weapon.index || !weapon.hasAmmo || weapon.clipRounds <= 0 || weapon.weapClass == weapClassSpread
            || weapon.weapClass == weapClassSniper || weapon.weapClass == weapClassGrenade)
        {
            return;
        }
        if (!RollPercent(ScaleByTrait(Wallbang::percentBySkill[bot.skillIndex], personality.aggression)))
        {
            return;
        }
        const float bearing = Flrand(0.0f, 6.2831853f);
        const float fuzz = Flrand(0.0f, HeardWallbang::fuzzUnits);
        const float chest[3] = { heard.eye[0] + std::cos(bearing) * fuzz, heard.eye[1] + std::sin(bearing) * fuzz,
                                 heard.eye[2] - Aim::chestDrop };
        const float share = WallbangShareFor(self.eye, weapon.index, chest);
        if (share >= Wallbang::openShare || navgen::IsRenderBlocked(self.eye, chest))
        {
            return;
        }
        if (share < Wallbang::minShare)
        {
            BotLog("wallbang client %d holds off the sound of client %d: %.2f of a round would get through", clientNum,
                bot.heardClient, share);
            return;
        }
        bot.heardBangPoint[0] = chest[0];
        bot.heardBangPoint[1] = chest[1];
        bot.heardBangPoint[2] = chest[2];
        bot.heardBangUntilTime = now + IrandMs(Wallbang::minMs, Wallbang::maxMs);
        BotLog("wallbang client %d fires through the wall at the sound of client %d, %.2f of each round gets through",
            clientNum, bot.heardClient, share);
    }

    static void AimAndFire(int clientNum, const PlayerView& self, const PlayerView& target,
                           bool hasSight, BotInput& input)
    {
        BotState& bot = bots[clientNum];
        const BotSkill& skill = bot.skillRow;
        Personality personality = bot.personality;
        if (bot.meleeForced)
        {
            personality.isMeleeOnly = true;
        }
        const int now = ServerTimeMs();

        if (hasSight)
        {
            bot.lostSpotOccludedSince = 0;
            bot.lostSpotDropped = false;
            bot.hasWallbangRoll = false;
            bot.wallbangUntilTime = 0;
        }

        const playerState_t* playerState = PlayerStateOf(clientNum);
        const float adsAmount = playerState->fWeaponPosFrac;
        const bool isShellshocked = IsShellshocked(clientNum, now);

        float aimTime = skill.aimTime;
        if (adsAmount > 0.0f && !personality.isQuickscoper)
        {
            aimTime *= 1.0f + Ads::aimSpeedMulti * adsAmount;
        }
        if (isShellshocked && aimTime < Aim::shellshockAimTime)
        {
            aimTime = Aim::shellshockAimTime;
        }

        float predictSteps = aimTime * (1000.0f / serverFrameMs);
        if (predictSteps < 1.0f)
        {
            predictSteps = 1.0f;
        }

        float aimPos[3];
        if (hasSight)
        {
            if (now >= bot.trackSampleTime)
            {
                const int lagMs = trackLagMsBySkill[bot.skillIndex];
                bot.trackSamplePos[0] = target.eye[0];
                bot.trackSamplePos[1] = target.eye[1];
                bot.trackSamplePos[2] = target.eye[2];
                bot.trackSampleTime = now + IrandMs(lagMs * 7 / 10, lagMs * 13 / 10);
            }
            aimPos[0] = bot.trackSamplePos[0];
            aimPos[1] = bot.trackSamplePos[1];
            aimPos[2] = bot.trackSamplePos[2];

            if (bot.pitchEndTime <= now)
            {
                const float seenX = target.eye[0] - self.eye[0];
                const float seenY = target.eye[1] - self.eye[1];
                float maxDrop = (seenX * seenX + seenY * seenY) < Aim::dropFarSq ? Aim::dropNear : Aim::dropFar;
                if (bot.skillIndex <= Aim::bodySkillMax)
                {
                    maxDrop += Aim::dropLowSkill;
                }
                float minDrop = 0.0f;
                if (bot.personality.isNoob)
                {
                    minDrop = Noob::aimDropMin;
                    maxDrop += Noob::aimDropExtra;
                }
                bot.aimDrop = Flrand(minDrop, maxDrop);
                bot.pitchEndTime = now + IrandMs(Aim::pitchHoldMinMs, Aim::pitchHoldMaxMs);
            }
            aimPos[2] -= bot.aimDrop;
            if (aimPos[2] < target.feetZ + Vision::shinRise)
            {
                aimPos[2] = target.feetZ + Vision::shinRise;
            }

            if (bot.sightAtFeet)
            {
                FeetOf(target, aimPos);
                aimPos[2] += Vision::shinRise;
            }
        }
        else
        {
            int lookMs = skill.noTraceLookTime;
            if (lookMs > LostTarget::lookMaxMs)
            {
                lookMs = LostTarget::lookMaxMs;
            }
            if (bot.noTraceTime > lookMs)
            {
                if (FinishThrow(clientNum, self, playerState, input))
                {
                    return;
                }
                Idle(clientNum, self, input);
                return;
            }

            if (SightLine(self.eye, bot.lastSeenPos, clientNum))
            {
                bot.lostSpotOccludedSince = 0;
            }
            else if (bot.lostSpotOccludedSince == 0)
            {
                bot.lostSpotOccludedSince = now;
                TryStartWallbang(clientNum, self, personality, now);
            }
            else if (now - bot.lostSpotOccludedSince >= LostTarget::spotGraceMs && !IsWallbanging(bot, now))
            {
                bot.lostSpotDropped = true;
            }
            if (bot.lostSpotDropped)
            {
                if (TryGrenade(clientNum, self, playerState, input)
                    || TryTactical(clientNum, self, playerState, input))
                {
                    return;
                }
                IdleHoldingProne(clientNum, self, input, true, now);
                return;
            }
            aimPos[0] = bot.lastSeenPos[0];
            aimPos[1] = bot.lastSeenPos[1];
            aimPos[2] = bot.lastSeenPos[2];
            if (IsWallbanging(bot, now))
            {
                aimPos[2] -= Aim::chestDrop;
            }
        }

        const float settleMs = static_cast<float>(aimSettleMsBySkill[bot.skillIndex]);
        float errorDeg = 0.0f;
        if (static_cast<float>(bot.traceTime) < settleMs)
        {
            errorDeg = aimErrorDegBySkill[bot.skillIndex] * bot.aimErrorScale
                * (1.0f - static_cast<float>(bot.traceTime) / settleMs);
        }

        if (hasSight)
        {
            const int breakMs = errorBreakMsBySkill[bot.skillIndex];
            if (bot.aimBreakNextTime == 0)
            {
                bot.aimBreakNextTime = now + IrandMs(breakMs * 7 / 10, breakMs * 13 / 10);
            }
            else if (now >= bot.aimBreakNextTime)
            {
                bot.aimBreakNextTime = now + IrandMs(breakMs * 7 / 10, breakMs * 13 / 10);
                bot.aimBreakUntilTime = now + Aim::breakMs;
                for (int axis = 0; axis < 3; ++axis)
                {
                    bot.aimOffsetBase[axis] = Flrand(-1.0f, 1.0f);
                }
                BotLog("aim client %d hand slips on client %d", clientNum, bot.targetClient);
            }
        }
        if (bot.aimBreakUntilTime > now)
        {
            const float slipDeg = slipDegBySkill[bot.skillIndex] * bot.aimErrorScale;
            if (errorDeg < slipDeg)
            {
                errorDeg = slipDeg;
            }
        }
        if (errorDeg > 0.0f)
        {
            const float errX = aimPos[0] - self.eye[0];
            const float errY = aimPos[1] - self.eye[1];
            const float errZ = aimPos[2] - self.eye[2];
            const float errorUnits = std::sqrt(errX * errX + errY * errY + errZ * errZ) * std::tan(errorDeg / radToDeg);
            const float flatUnits = std::sqrt(errX * errX + errY * errY);
            if (flatUnits > 1.0f)
            {
                aimPos[0] += -errY / flatUnits * bot.aimOffsetBase[0] * errorUnits;
                aimPos[1] += errX / flatUnits * bot.aimOffsetBase[0] * errorUnits;
            }
            aimPos[2] += bot.aimOffsetBase[2] * errorUnits * Aim::errorVerticalShare;
        }

        if (hasSight)
        {
            const playerState_t* targetState = PlayerStateOf(bot.targetClient);
            const float* targetVelocity = targetState->velocity;
            float lead = (serverFrameMs / 1000.0f) * (predictSteps - 1.0f);
            if (lead > Aim::maxLeadSec)
            {
                lead = Aim::maxLeadSec;
            }
            for (int axis = 0; axis < 3; ++axis)
            {
                aimPos[axis] += targetVelocity[axis] * lead;
            }

            if (!SightLine(self.eye, aimPos, clientNum))
            {
                if (bot.sightAtFeet)
                {
                    FeetOf(target, aimPos);
                    aimPos[2] += Vision::shinRise;
                }
                else
                {
                    aimPos[0] = target.eye[0];
                    aimPos[1] = target.eye[1];
                    aimPos[2] = target.eye[2];
                }
            }
        }

        const float toX = aimPos[0] - self.eye[0];
        const float toY = aimPos[1] - self.eye[1];
        const float toZ = aimPos[2] - self.eye[2];

        float yaw = std::atan2(toY, toX) * radToDeg;
        float pitch = -std::atan2(toZ, std::sqrt(toX * toX + toY * toY)) * radToDeg;
        const float kickControl = kickControlBySkill[bot.skillIndex];
        const float kickFollow = static_cast<float>(serverFrameMs)
            / static_cast<float>(kickControlLagMsBySkill[bot.skillIndex] + serverFrameMs);
        bot.kickComp[0] += (bot.kickAngle[0] * kickControl - bot.kickComp[0]) * kickFollow;
        bot.kickComp[1] += (bot.kickAngle[1] * kickControl * Kick::yawControlShare - bot.kickComp[1]) * kickFollow;
        pitch -= bot.kickComp[0];
        yaw -= bot.kickComp[1];

        float wobble = wobbleDegBySkill[bot.skillIndex];
        float selfVelocity[3];
        ReadVelocity(clientNum, selfVelocity);
        if (selfVelocity[0] * selfVelocity[0] + selfVelocity[1] * selfVelocity[1] > Wobble::movingSpeedSq)
        {
            wobble *= Wobble::movingScale;
        }
        if (playerState->fWeaponPosFrac > 0.5f)
        {
            wobble *= Wobble::adsScale;
        }
        const float wobbleTime = static_cast<float>(now);
        const float phase = personality.wobblePhase;
        const float yawWave = std::sin(wobbleTime * 0.0055f * personality.wobbleYawRate + phase) * 0.7f
            + std::sin(wobbleTime * 0.0079f * personality.wobbleYawRate + phase * 1.7f) * 0.3f;
        const float pitchWave = std::sin(wobbleTime * 0.0043f * personality.wobblePitchRate + 1.0f + phase) * 0.7f
            + std::sin(wobbleTime * 0.0067f * personality.wobblePitchRate + phase * 2.3f) * 0.3f;
        yaw += yawWave * wobble;
        pitch += pitchWave * wobble * 0.6f;

        float turn = 1.0f / predictSteps;
        const float noticeMs = static_cast<float>(skill.reactionTime) * Notice::reactionShare;
        const bool noticed = static_cast<float>(bot.traceTime) > noticeMs;
        if (!noticed)
        {
            turn *= driftTurnShareBySkill[bot.skillIndex];
        }
        else
        {
            float ramp = (static_cast<float>(bot.traceTime) - noticeMs) / acquireRampMsBySkill[bot.skillIndex];
            if (ramp > 1.0f)
            {
                ramp = 1.0f;
            }
            const float rampFloor = acquireRampFloorBySkill[bot.skillIndex];
            turn *= rampFloor + (1.0f - rampFloor) * ramp;
        }
        const float yawDelta = AngleDelta(input.angles[1], yaw);
        if (std::fabs(yawDelta) >= Aim::slowTurnStartDeg)
        {
            float slowShare = 1.0f - std::fabs(yawDelta) / 180.0f;
            if (slowShare < Aim::slowTurnMinShare)
            {
                slowShare = Aim::slowTurnMinShare;
            }
            turn *= slowShare;
        }
        if (noticed && hasSight && bot.flickUntilTime == 0)
        {
            const float overShare = flickOverShareBySkill[bot.skillIndex];
            bot.flickOverYaw = yawDelta * overShare;
            bot.flickOverPitch = AngleDelta(input.angles[0], pitch) * overShare;
            bot.flickUntilTime = now + Aim::flickMs;
        }
        if (bot.flickUntilTime > now)
        {
            const float flickShare = static_cast<float>(bot.flickUntilTime - now) / static_cast<float>(Aim::flickMs);
            yaw += bot.flickOverYaw * flickShare;
            pitch += bot.flickOverPitch * flickShare;
        }
        const float turnRate = turnRateDegBySkill[bot.skillIndex];
        const bool isMidThrow = bot.grenadeThrowFrames > 0 || bot.tacticalThrowFrames > 0;
        if (!isMidThrow)
        {
            NoteTurn(bot, "aim", yaw);
            input.angles[1] += TurnStep(AngleDelta(input.angles[1], yaw), turn, turnRate);
            input.angles[0] += TurnStep(AngleDelta(input.angles[0], pitch), turn, turnRate);
        }
        input.angles[2] = 0.0f;

        if (!hasSight)
        {
            bot.flinchPending = false;

            const bool keepsScope = personality.isQuickscoper && bot.scopeUpTime != 0
                && bot.noTraceTime <= Quickscope::lostGraceMs && now - bot.scopeUpTime <= Quickscope::scopeMs;
            if (!keepsScope)
            {
                bot.scopeUpTime = 0;
            }

            if (TryGrenade(clientNum, self, playerState, input) || TryTactical(clientNum, self, playerState, input))
            {
                return;
            }

            const WeaponInfo pursuitWeapon = ReadWeapon(playerState);
            const bool wasFiringAtLoss = now - bot.lastFireTime < bot.noTraceTime + 300;
            const bool spraysAfter = pursuitWeapon.index && pursuitWeapon.hasAmmo && wasFiringAtLoss
                && pursuitWeapon.weapClass != weapClassSniper
                && bot.noTraceTime <= skill.shootAfterMs
                && ConeDot(self.eye, aimPos, input.angles[1], input.angles[0]) > Aim::fireConeDotHip
                && !navgen::IsRenderBlocked(self.eye, aimPos);
            const bool isWallbanging = IsWallbanging(bot, now) && pursuitWeapon.index && pursuitWeapon.hasAmmo
                && pursuitWeapon.clipRounds > 0
                && ConeDot(self.eye, aimPos, input.angles[1], input.angles[0]) > Aim::fireConeDotHip;
            if (spraysAfter || isWallbanging)
            {
                if (pursuitWeapon.isFullAuto)
                {
                    input.buttons |= BUTTON_ATTACK;
                    bot.lastFireTime = now;
                }
                else if (bot.semiCooldown <= 0)
                {
                    input.buttons |= BUTTON_ATTACK;
                    bot.semiCooldown = SemiGapMs(skill, bot.skillIndex, pursuitWeapon);
                    bot.lastFireTime = now;
                }
            }
            else if (pursuitWeapon.index
                     && ((pursuitWeapon.clipRounds == 0 && bot.noTraceTime >= Reload::lostDryMs)
                         || (pursuitWeapon.clipRounds < LowClipRounds(pursuitWeapon)
                             && bot.noTraceTime >= Reload::safeMs && IsQuiet(bot, now)
                             && RollPercent(Reload::chancePercent))))
            {
                input.buttons |= BUTTON_RELOAD;
                if (now >= bot.reloadGuardUntilTime)
                {
                    bot.reloadGuardUntilTime = now + ReloadGuardMs(bot.loadout, pursuitWeapon);
                }
            }

            const float lostDistSq = toX * toX + toY * toY + toZ * toZ;
            float lostAdsGateDot = Ads::onDot;
            if ((bot.sentButtons & BUTTON_ADS) != 0)
            {
                lostAdsGateDot = Ads::offDot;
            }
            const bool isScopeHolderLost = pursuitWeapon.weapClass == weapClassSniper && !personality.isQuickscoper;
            int lostAdsMs = skill.noTraceAdsTime;
            if (!isScopeHolderLost && lostAdsMs > LostTarget::adsMaxMs)
            {
                lostAdsMs = LostTarget::adsMaxMs;
            }

            if (keepsScope)
            {
                input.buttons |= BUTTON_ADS;
            }
            else if (bot.noTraceTime <= LostTarget::adsSettleMs)
            {
                input.buttons |= bot.sentButtons & BUTTON_ADS;
            }
            else if ((bot.noTraceTime <= lostAdsMs || IsWallbanging(bot, now)) && pursuitWeapon.index
                     && !personality.isQuickscoper
                     && pursuitWeapon.weapClass != weapClassSniper
                     && CanAds(pursuitWeapon, lostDistSq, personality.hipScale)
                     && ConeDot(self.eye, aimPos, input.angles[1], input.angles[0]) > lostAdsGateDot)
            {
                input.buttons |= BUTTON_ADS;
            }

            int lostHoldMs = bot.lostHoldMs;
            if (bot.fightStyle == FightPush)
            {
                lostHoldMs /= 2;
            }
            if (bot.noTraceTime < lostHoldMs)
            {
                input.forward = 0;
                input.right = 0;
                return;
            }
            if (now < bot.footworkUntilTime)
            {
                input.forward = bot.footworkForward;
                input.right = bot.footworkRight;
                return;
            }
            IdleHoldingProne(clientNum, self, input, false, now);
            return;
        }

        const float distanceSq = toX * toX + toY * toY + toZ * toZ;
        const WeaponInfo weapon = ReadWeapon(playerState);
        bot.isBloomBlocked = false;

        if (bot.flinchPending)
        {
            bot.flinchPending = false;
            NoteTurn(bot, "flinch", input.angles[1]);
            float flinchPitch = static_cast<float>(bot.flinchDamage) * Flinch::degPerDamage;
            if (flinchPitch < Flinch::pitchMinDeg)
            {
                flinchPitch = Flinch::pitchMinDeg;
            }
            if (flinchPitch > Flinch::pitchMaxDeg)
            {
                flinchPitch = Flinch::pitchMaxDeg;
            }
            input.angles[0] -= flinchPitch * Flrand(0.8f, 1.2f);
            input.angles[1] += Flrand(-Flinch::yawMaxDeg, Flinch::yawMaxDeg) * flinchPitch / Flinch::pitchMaxDeg;
            const gentity_t* selfEntity = &g_entities[clientNum];
            const int health = selfEntity->health;
            if (tuning.cover && health > 0 && health < Health::low && now >= bot.coverCooldownTime
                && bot.task.kind != TaskCover && !personality.isQuickscoper
                && RollPercent(Footwork::breakOffPercent + personality.caution / 2))
            {
                bot.coverCooldownTime = now + SharedTiming::coverCooldownMs;
                if (RequestCover(clientNum, self, target.eye))
                {
                    BotLog("cover client %d breaks off from client %d at %d hp", clientNum, bot.targetClient, health);
                    Idle(clientNum, self, input, false);
                    return;
                }
            }
            if (bot.crouchEndTime <= now && RollPercent(Flinch::crouchPercent + personality.caution / 4))
            {
                bot.crouchEndTime = now + IrandMs(Flinch::crouchMinMs, Flinch::crouchMaxMs);
                BotLog("flinch client %d ducks under fire from client %d", clientNum, bot.targetClient);
            }
            if (bot.strafeDirection != 0 && RollPercent(Flinch::flipPercent))
            {
                FlipStrafe(bot, now);
            }
        }

        if (weapon.index && !weapon.hasAmmo && !personality.isMeleeOnly)
        {
            bool handled = bot.swapWeapon != 0;
            if (!handled && tuning.swap && weapon.weapClass != weapClassPistol && !bot.swapBackTime)
            {
                const unsigned short sidearm = FindSidearm(playerState);

                bool sidearmWins = distanceSq < WeaponSwap::rangeSq;
                if (!sidearmWins && sidearm && weapon.hasStats && distanceSq < WeaponSwap::rangeSq * WeaponSwap::reachMulti * WeaponSwap::reachMulti)
                {
                    sidearmWins = weapon.stats.reloadAddTimeMs > SwapMs(weapon, sidearm) + WeaponSwap::edgeMs;
                }
                if (sidearmWins && sidearm && sidearm != weapon.index)
                {
                    bot.swapWeapon = sidearm;
                    bot.swapIsSidearm = true;
                    bot.swapGiveUpTime = now + SwapGiveUpMs(weapon, sidearm);
                    input.weapon = sidearm;
                    handled = true;
                    BotLog("swap client %d to its sidearm, dry on client %d at %.0f", clientNum,
                        bot.targetClient, std::sqrt(distanceSq));
                }
            }
            if (!handled && tuning.cover && now >= bot.coverCooldownTime && bot.task.kind != TaskCover)
            {
                bot.coverCooldownTime = now + SharedTiming::coverCooldownMs;
                handled = RequestCover(clientNum, self, target.eye);
            }
            if (!handled)
            {
                input.buttons |= BUTTON_RELOAD;
                if (now >= bot.reloadGuardUntilTime)
                {
                    bot.reloadGuardUntilTime = now + ReloadGuardMs(bot.loadout, weapon);
                }
            }
        }

        if (weapon.index && weapon.hasAmmo && !personality.isMeleeOnly && !personality.isQuickscoper
            && !personality.holdsSecondary && bot.switchRollTarget != bot.targetClient && !bot.swapWeapon && !bot.swapBackTime
            && bot.yyFrames == 0 && tuning.weaponSwitch != 0)
        {
            const unsigned short second = FindSecondGun(playerState, static_cast<unsigned short>(weapon.index));
            const WeaponDef* secondDef = nullptr;
            if (second)
            {
                secondDef = WeaponDefOf(second);
            }
            int secondClass = -1;
            if (secondDef)
            {
                secondClass = WeaponClassOf(secondDef);
            }
            const bool isLongGun = weapon.weapClass == weapClassRifle || weapon.weapClass == weapClassMg
                || weapon.weapClass == weapClassSniper;
            const bool isCloseGun = secondClass == weapClassSpread || (second && IsMachinePistolName(WeaponNameOf(second)));
            const bool isLowClip = weapon.clipRounds <= LowClipRounds(weapon);
            const bool isCloseCase = isLongGun && isCloseGun && distanceSq < WeaponSwap::closeSwitchRangeSq;
            const bool isLowCase = isLowClip && secondClass == weapClassPistol && distanceSq < WeaponSwap::lowClipSwitchRangeSq;
            if (isCloseCase || isLowCase)
            {
                bot.switchRollTarget = bot.targetClient;
            }
            const char* reason = nullptr;
            if (isCloseCase && RollPercent(ScaleByTrait(WeaponSwap::closeSwitchPercent, personality.aggression)))
            {
                reason = "up close";
            }
            else if (isLowCase && RollPercent(WeaponSwap::lowClipSwitchPercent))
            {
                reason = "low on rounds";
            }
            if (reason)
            {
                bot.swapWeapon = second;
                bot.swapIsSidearm = true;
                bot.swapGiveUpTime = now + SwapGiveUpMs(weapon, second);
                input.weapon = second;
                BotLog("swap client %d to its %s on client %d at %.0f, %s", clientNum, WeaponNameOf(second),
                    bot.targetClient, std::sqrt(distanceSq), reason);
            }
        }

        if (personality.isNoob && weapon.index && weapon.hasAmmo && bot.noobReloadTarget != bot.targetClient
            && weapon.clipRounds <= LowClipRounds(weapon) * 2)
        {
            bot.noobReloadTarget = bot.targetClient;
            if (RollPercent(Noob::reloadPercent))
            {
                input.buttons |= BUTTON_RELOAD;
                bot.reloadGuardUntilTime = now + ReloadGuardMs(bot.loadout, weapon);
                BotLog("reload client %d reloads with client %d in front of it", clientNum, bot.targetClient);
            }
        }

        const bool isSniper = weapon.weapClass == weapClassSniper;

        const bool isQuickscoper = isSniper && personality.isQuickscoper;

        const bool justFired = !isQuickscoper && IsBoltAction(weapon.index) && bot.lastFireTime != 0
            && (now - bot.lastFireTime) < Sniper::rescopeMs;

        const float coneDot = ConeDot(self.eye, aimPos, input.angles[1], input.angles[0]);
        const float distance = std::sqrt(distanceSq);
        float reactScale = Reaction::nearScale
            + (distance - Reaction::nearUnits) / (Reaction::farUnits - Reaction::nearUnits) * (Reaction::farScale - Reaction::nearScale);
        if (reactScale < Reaction::nearScale)
        {
            reactScale = Reaction::nearScale;
        }
        if (reactScale > Reaction::farScale)
        {
            reactScale = Reaction::farScale;
        }
        float farShare = (distance - Reaction::nearUnits) / (Reaction::farUnits - Reaction::nearUnits);
        if (farShare < 0.0f)
        {
            farShare = 0.0f;
        }
        if (farShare > 1.0f)
        {
            farShare = 1.0f;
        }
        float reactMs = static_cast<float>(skill.reactionTime) * reactScale * bot.reactionJitter;
        const float reactFloorMs = static_cast<float>(Reaction::floorNearMs)
            + static_cast<float>(Reaction::floorFarMs - Reaction::floorNearMs) * farShare;
        if (reactMs < reactFloorMs)
        {
            reactMs = reactFloorMs;
        }
        const bool reacted = static_cast<float>(bot.traceTime) > reactMs;

        bool wantAds = !personality.isMeleeOnly && CanAds(weapon, distanceSq, personality.hipScale)
            && IsInRange(weapon, distanceSq);
        if (bot.hipCloseTarget != bot.targetClient)
        {
            bot.hipCloseTarget = bot.targetClient;
            bot.prefersHipClose = RollPercent(closeHipPercentBySkill[bot.skillIndex]);
            const int holdMinMs = lostHoldMinMsBySkill[bot.skillIndex];
            bot.lostHoldMs = IrandMs(holdMinMs, holdMinMs + LostTarget::holdSpanMs) * (70 + personality.caution * 6 / 10) / 100;
        }
        const bool isHipCloseGun = weapon.weapClass == weapClassRifle || weapon.weapClass == weapClassSmg
            || weapon.weapClass == weapClassMg;
        float hipCloseSq = Ads::closeHipRangeSq;
        if (weapon.weapClass == weapClassRifle || weapon.weapClass == weapClassMg)
        {
            hipCloseSq = Ads::closeHipRangeRifleSq;
        }
        if (bot.prefersHipClose && isHipCloseGun && distanceSq < hipCloseSq)
        {
            wantAds = false;
        }
        if (isQuickscoper)
        {
            const int scopeAgeMs = bot.scopeUpTime != 0 ? now - bot.scopeUpTime : 0;
            const bool nearlyOn = coneDot > Aim::fireConeDotAds && scopeAgeMs < Quickscope::scopeMaxMs;
            if (bot.scopeUpTime != 0 && scopeAgeMs > Quickscope::scopeMs && !nearlyOn)
            {
                bot.scopeUpTime = 0;
                if (bot.scopeMisses < Quickscope::missMax)
                {
                    ++bot.scopeMisses;
                }
                bot.scopeDownUntilTime = now + QuickscopeBeatMs(bot.skillIndex, weapon)
                    + bot.scopeMisses * Quickscope::missBeatMs;
            }
            const bool fullyReacted = reacted && bot.traceTime > Quickscope::reactMinMs;
            const bool isUp = bot.scopeUpTime != 0;
            const bool isDown = adsAmount <= Quickscope::downAmount;
            wantAds = now >= bot.scopeDownUntilTime && fullyReacted
                && (isUp || (isDown && coneDot > Quickscope::scopeInDot));
            if (wantAds && !isUp)
            {
                bot.scopeUpTime = now;
                bot.quickscopeShotTime = now + SniperAdsInMs(weapon.index)
                    + IrandMs(Quickscope::inScopeFramesMin, Quickscope::inScopeFramesMax) * serverFrameMs;
            }
            if (!wantAds)
            {
                bot.scopeUpTime = 0;
            }
        }
        else if (wantAds)
        {
            int holdMs = Ads::holdMs;
            if (weapon.hasStats && holdMs < weapon.stats.adsInTimeMs + weapon.stats.adsOutTimeMs + Ads::holdSlopMs)
            {
                holdMs = weapon.stats.adsInTimeMs + weapon.stats.adsOutTimeMs + Ads::holdSlopMs;
            }
            bot.adsHoldUntilTime = now + holdMs;
        }
        else if (now < bot.adsHoldUntilTime)
        {
            wantAds = true;
        }
        if (wantAds && isSniper && justFired)
        {
            wantAds = false;
            bot.adsHoldUntilTime = 0;
        }
        float adsKeepDot = Ads::onDot;
        if ((bot.sentButtons & BUTTON_ADS) != 0)
        {
            adsKeepDot = Ads::offDot;
        }
        if (wantAds && !isSniper && coneDot < adsKeepDot)
        {
            wantAds = false;
        }

        if (wantAds)
        {
            input.buttons |= BUTTON_ADS;
            if (isSniper && !isQuickscoper && adsAmount >= 1.0f)
            {
                input.buttons |= BUTTON_BREATH;
            }
        }

        if (FinishThrow(clientNum, self, playerState, input))
        {
            return;
        }
        float targetVelocity[3];
        ReadVelocity(bot.targetClient, targetVelocity);
        const bool isTargetStill = targetVelocity[0] * targetVelocity[0] + targetVelocity[1] * targetVelocity[1]
            < Grenade::sightedMaxSpeedSq;
        if (distanceSq > Grenade::sightedRangeSq && !wantAds && bot.grenadeThrowFrames == 0 && isTargetStill
            && static_cast<int>(NextRand() % 1000u) < Grenade::sightedPerMille * personality.grenadeHabit / 50
            && TryGrenade(clientNum, self, playerState, input, true))
        {
            return;
        }

        float adsReady = 1.0f;
        if (!isSniper)
        {
            adsReady = 1.0f - (1.0f - static_cast<float>(tuning.prefire) / 100.0f) * prefireShareBySkill[bot.skillIndex];
            if (adsReady < Prefire::readyMin)
            {
                adsReady = Prefire::readyMin;
            }
            if (distanceSq > Prefire::closeRangeSq && adsReady < Ads::fireReadyMin)
            {
                adsReady = Ads::fireReadyMin;
            }
        }
        bool scoped = !wantAds || adsAmount >= adsReady;
        float coneGate = wantAds ? Aim::fireConeDotAds : Aim::fireConeDotHip;
        const float sizeGateDot = std::cos(std::atan(Aim::fireGateBodyUnits * Aim::fireGateScaleBySkill[bot.skillIndex] / distance));
        if (sizeGateDot > coneGate)
        {
            coneGate = sizeGateDot;
        }
        if (reacted && !bot.hasOpenedFire)
        {
            bot.hasOpenedFire = true;
            const int wideMs = wideBurstMsBySkill[bot.skillIndex];
            bot.wideGateUntilTime = now + IrandMs(wideMs * 7 / 10, wideMs * 13 / 10);
            BotLog("fire client %d opens on client %d at %.0f, wide for %d ms", clientNum, bot.targetClient, distance,
                bot.wideGateUntilTime - now);
            if (debugOn)
            {
                const Bounds bounds = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
                trace_t trace = {};
                BotTrace(&trace, self.eye, target.eye, &bounds, Wallbang::seeThroughProbeMask);
                const float fraction = trace.fraction;
                if (fraction < 1.0f)
                {
                    const int contents = trace.contents;
                    const int surfaceFlags = trace.surfaceFlags;
                    BotLog("seethrough client %d on client %d: contents 0x%x surface %d flags 0x%x at %.0f of %.0f",
                        clientNum, bot.targetClient, contents, (surfaceFlags >> 20) & 0x1F, surfaceFlags,
                        fraction * distance, distance);
                }
            }
        }
        if (!isSniper && bot.wideGateUntilTime > now)
        {
            coneGate = Aim::fireConeDotHip;
        }
        if (isSniper)
        {
            scoped = wantAds && adsAmount >= 1.0f;
            if (isQuickscoper && (bot.scopeUpTime == 0 || now < bot.quickscopeShotTime))
            {
                scoped = false;
            }
            coneGate = Aim::fireConeDotAds;
            const float bodyDot = std::cos(std::atan(Sniper::bodyHalfWidth / distance));
            if (!isQuickscoper && bodyDot > coneGate)
            {
                coneGate = bodyDot;
            }
        }

        bool isWellSeen = true;
        if (isSniper)
        {
            const float chest[3] = { target.eye[0], target.eye[1], target.eye[2] - Aim::chestDrop };
            isWellSeen = !bot.sightAtFeet && SightLine(self.eye, chest, clientNum);
        }

        bool onTarget = coneDot > coneGate;
        {
            const float chest[3] = { target.eye[0], target.eye[1], target.eye[2] - Aim::chestDrop };
            const float trueDot = ConeDot(self.eye, chest, input.angles[1] + bot.kickAngle[1], input.angles[0] + bot.kickAngle[0]);
            const float trueGateDot = std::cos(std::atan(Aim::trueGateBodyUnits / distance));
            if (trueDot < trueGateDot)
            {
                onTarget = false;
            }
        }
        if (noticed && !bot.panicRolled)
        {
            bot.panicRolled = true;
            if (weapon.isFullAuto && !isSniper && distanceSq < Panic::rangeSq
                && RollPercent(ScaleByTrait(Panic::percent, personality.aggression)))
            {
                bot.panicUntilTime = now + IrandMs(Panic::minMs, Panic::maxMs);
                BotLog("panic client %d sprays at client %d before it has reacted", clientNum, bot.targetClient);
            }
        }
        const bool panicking = !reacted && now < bot.panicUntilTime && coneDot > Aim::fireConeDotHip;
        if (panicking)
        {
            onTarget = true;
            scoped = true;
        }
        const bool mayShoot = (reacted || panicking) && scoped && onTarget && isWellSeen && !personality.isMeleeOnly
            && weapon.index && weapon.hasAmmo && IsInRange(weapon, distanceSq)
            && now >= bot.fireHoldTime && !IsTeammateInLine(clientNum, self, distance, input);

        if (mayShoot)
        {
            if (weapon.isFullAuto)
            {
                if (BurstAllows(clientNum, weapon, playerState, distanceSq, now))
                {
                    input.buttons |= BUTTON_ATTACK;
                    bot.lastFireTime = now;
                }
            }
            else if (bot.semiCooldown <= 0 && isSniper && bot.settleFrames < Sniper::settleMaxFrames
                     && IsMovingFaster(clientNum, Sniper::stillSpeed))
            {
                ++bot.settleFrames;
                bot.wantsStillShot = true;
            }
            else if (bot.semiCooldown <= 0)
            {
                bot.settleFrames = 0;
                input.buttons |= BUTTON_ATTACK;
                bot.semiCooldown = SemiGapMs(skill, bot.skillIndex, weapon);
                bot.lastFireTime = now;
                const int boltMs = BoltMs(weapon);
                if (isSniper && bot.noSprintUntilTime < now + boltMs)
                {
                    bot.noSprintUntilTime = now + boltMs;
                }
                if (isQuickscoper)
                {
                    bot.scopeUpTime = 0;
                    bot.scopeMisses = 0;
                    bot.scopeDownUntilTime = now + QuickscopeBeatMs(bot.skillIndex, weapon);

                    const int afterShotTime = now + IrandMs(YySwap::afterShotMinMs, YySwap::afterShotMaxMs);
                    if (bot.yyNextTime < afterShotTime)
                    {
                        bot.yyNextTime = afterShotTime;
                    }
                }
            }
        }
        else
        {
            bot.settleFrames = 0;
        }

        const float lungeSq = personality.isMeleeOnly ? Melee::lungeRangeSq : Melee::rangeSq;
        if (reacted && now >= bot.meleeNextTime && distanceSq < lungeSq && RollPercent(Melee::chancePercent))
        {
            input.buttons |= BUTTON_MELEE;
            if (distanceSq >= Melee::chargeMinSq)
            {
                input.meleeYaw = input.angles[1];
                input.meleeDist = static_cast<unsigned char>(distance);
            }
            bot.meleeNextTime = now + IrandMs(Melee::gapMinMs, Melee::gapMaxMs) - bot.skillIndex * Melee::gapSkillMs;
            BotLog("melee client %d swings at client %d at %.0f", clientNum, bot.targetClient, distance);
        }

        const bool walksSlow = (input.buttons & (BUTTON_ADS | BUTTON_CROUCH)) != 0;
        if (bot.task.kind == TaskCover && !IsHolding(clientNum))
        {
            if (walksSlow)
            {
                bot.wasSlow = true;
            }
            Idle(clientNum, self, input, false);
            return;
        }

        float closeRange = personality.closeRange;
        float farRange = personality.farRange;
        if (isQuickscoper)
        {
            closeRange = Quickscope::closeRange;
            farRange = Quickscope::farRange;
        }
        const float closeRangeSq = closeRange * closeRange;
        const float farRangeSq = farRange * farRange;
        if (distanceSq > farRangeSq)
        {
            bot.isWalkingFight = true;
        }
        else if (distanceSq < farRangeSq * Footwork::walkingFightOffShare * Footwork::walkingFightOffShare)
        {
            bot.isWalkingFight = false;
        }
        if (personality.isMeleeOnly && distanceSq < Melee::chaseRangeSq && now >= bot.chargeRouteUntilTime)
        {
            bot.isWalkingFight = false;
        }
        if (tuning.fightMove != 0 && bot.isWalkingFight && !(isSniper && (wantAds || isQuickscoper))
            && bot.pathLength > 0 && bot.pathIndex < bot.pathLength)
        {
            bot.dropUntilTime = 0;
            if (hasSight && !personality.isMeleeOnly && IsInRange(weapon, distanceSq)
                && bot.noSprintUntilTime < now + Footwork::walkingFightNoSprintMs)
            {
                bot.noSprintUntilTime = now + Footwork::walkingFightNoSprintMs;
            }
            if (walksSlow)
            {
                bot.wasSlow = true;
            }
            Idle(clientNum, self, input, false);
            return;
        }

        const bool isProneLocked = bot.fightStyle == FightProne && bot.dropUntilTime > now;
        if (bot.fightStyleTarget != bot.targetClient || (now >= bot.fightStyleUntilTime && !isProneLocked))
        {
            const bool isNewFight = bot.fightStyleTarget != bot.targetClient;
            const FightStyle previousStyle = bot.fightStyle;
            bot.fightStyleTarget = bot.targetClient;
            bot.fightStyleUntilTime = now + IrandMs(StyleChoice::minMs, StyleChoice::maxMs);
            const gentity_t* selfEntity = &g_entities[clientNum];
            const int health = selfEntity->health;
            const bool suitsProne = tuning.prone != 0 && !isSniper && weapon.weapClass != weapClassSpread && distanceSq > StyleChoice::proneMinRangeSq;
            int strafeWeight = 40;
            int plantWeight = 10 + personality.caution / 4;
            int pushWeight = personality.aggression / 2;
            int proneWeight = 0;
            int hideWeight = personality.caution / 10;
            if (suitsProne && isNewFight)
            {
                proneWeight = (personality.tricks + personality.caution) / 60;
            }
            if (health < Health::hide)
            {
                hideWeight = personality.caution / 4;
            }
            if (isSniper && !isQuickscoper)
            {
                plantWeight += 40;
                pushWeight = 0;
            }
            if (personality.isMeleeOnly)
            {
                strafeWeight = 0;
                plantWeight = 0;
                proneWeight = 0;
                hideWeight = 0;
                pushWeight = 100;
            }
            int roll = static_cast<int>(NextRand() % static_cast<unsigned int>(
                strafeWeight + plantWeight + pushWeight + proneWeight + hideWeight + 1));
            bot.fightStyle = FightStrafe;
            if (roll < plantWeight)
            {
                bot.fightStyle = FightPlant;
            }
            else if ((roll -= plantWeight) < pushWeight)
            {
                bot.fightStyle = FightPush;
            }
            else if ((roll -= pushWeight) < proneWeight)
            {
                bot.fightStyle = FightProne;
            }
            else if ((roll -= proneWeight) < hideWeight)
            {
                bot.fightStyle = FightHide;
            }
            if (bot.fightStyle == FightProne && (isShellshocked || !CanSeeFromProne(clientNum, self, target)))
            {
                bot.fightStyle = FightPlant;
            }
            if (bot.fightStyle == FightProne)
            {
                bot.dropUntilTime = now + DropShot::holdMs;
            }
            else if (previousStyle == FightProne && !isNewFight)
            {
                bot.dropUntilTime = 0;
            }
            if (bot.fightStyle == FightHide && tuning.cover && bot.task.kind != TaskCover
                && now >= bot.coverCooldownTime && !isQuickscoper)
            {
                bot.coverCooldownTime = now + SharedTiming::coverCooldownMs;
                if (RequestCover(clientNum, self, target.eye))
                {
                    BotLog("fight client %d hides from client %d at %d hp", clientNum, bot.targetClient, health);
                    Idle(clientNum, self, input, false);
                    return;
                }
                bot.fightStyle = FightPlant;
            }
            static const char* const styleNames[] = { "strafe", "plant", "push", "prone", "hide" };
            if (isNewFight)
            {
                BotLog("fight client %d on client %d: %s", clientNum, bot.targetClient, styleNames[bot.fightStyle]);
            }
        }

        if (--bot.strafeCountdown <= 0)
        {
            bot.strafeCountdown = Strafe::framesMin + static_cast<int>(NextRand() % 20u);
            int strafeChance = skill.strafeChance;
            if (strafeChance < Strafe::chanceFloor)
            {
                strafeChance = Strafe::chanceFloor;
            }
            if (personality.isNoob)
            {
                strafeChance /= Noob::strafeDivisor;
            }
            const bool wantStrafe = RollPercent(strafeChance);
            if (!wantStrafe)
            {
                bot.strafeDirection = 0;
            }
            else if (bot.strafeDirection == 0)
            {
                bot.strafeDirection = (NextRand() & 1u) ? 1 : -1;
            }
            else if (RollPercent(Strafe::flipPercent))
            {
                bot.strafeDirection = -bot.strafeDirection;
            }
            bot.strafeTarget = static_cast<int>(static_cast<float>(Strafe::amount) * Flrand(Strafe::amountMinShare, 1.0f));
            if (bot.fightStepFrames == 0 && RollPercent(FightStep::percent))
            {
                bot.fightStepFrames = IrandMs(FightStep::minFrames, FightStep::maxFrames);
                bot.fightStepForward = (NextRand() & 1u) ? FightStep::amount : static_cast<signed char>(-FightStep::amount);
            }

            if (bot.isBloomBlocked)
            {
                bot.strafeDirection = 0;
                if (bot.crouchEndTime <= now && weapon.stats.hip.duckedDecay > 1.0f && RollPercent(Bloom::crouchPercent))
                {
                    bot.crouchEndTime = now + IrandMs(CasualCrouch::holdMinMs, CasualCrouch::holdMaxMs);
                }
            }

            if (bot.crouchEndTime <= now
                && RollPercent(ScaleByTrait(CasualCrouch::chancePercent, personality.caution)))
            {
                bot.crouchEndTime = now + IrandMs(CasualCrouch::holdMinMs, CasualCrouch::holdMaxMs);
            }

            if (distanceSq < JumpShot::rangeSq && bot.jumpshotFrames == 0
                && bot.dropUntilTime <= now && !isShellshocked && !isSniper
                && RollPercent(ScaleByTrait(bot.jumpshotPercent * tuning.dropshot / 100, personality.tricks)))
            {
                float hopVelocity[3];
                ReadVelocity(clientNum, hopVelocity);
                if (std::fabs(hopVelocity[2]) < 10.0f)
                {
                    bot.jumpshotFrames = JumpShot::frameCount;
                }
            }
        }

        if (bot.crouchEndTime > now)
        {
            input.buttons |= BUTTON_CROUCH;
        }

        if (reacted && !bot.stanceDecided && !isShellshocked)
        {
            bot.stanceDecided = true;
            float velocity[3];
            ReadVelocity(clientNum, velocity);
            const bool isGrounded = std::fabs(velocity[2]) < 10.0f;
            const bool suits = !isSniper && weapon.weapClass != weapClassSpread;
            const bool suitsJump = suits || (isQuickscoper && distanceSq < Quickscope::jumpRangeSq);
            const int scale = isQuickscoper ? tuning.dropshot / 2 : tuning.dropshot;
            if (tuning.prone != 0 && isGrounded && suits && distanceSq < DropShot::rangeSq
                && RollPercent(ScaleByTrait(bot.dropshotPercent * scale / 100, personality.tricks))
                && CanSeeFromProne(clientNum, self, target))
            {
                bot.dropUntilTime = now + DropShot::holdMs;
                bot.fireHoldTime = now + IrandMs(DropShot::beatMinMs, DropShot::beatMaxMs);
                BotLog("dropshot client %d on client %d at %.0f", clientNum, bot.targetClient,
                    std::sqrt(distanceSq));
            }
            else if (isGrounded && suitsJump && distanceSq < JumpShot::rangeSq
                     && RollPercent(ScaleByTrait(JumpShotPercent(bot, scale, distanceSq), personality.tricks)))
            {
                bot.jumpshotFrames = JumpShot::frameCount;
                bot.fireHoldTime = now + IrandMs(JumpShot::beatMinMs, JumpShot::beatMaxMs);
                BotLog("jumpshot client %d on client %d at %.0f", clientNum, bot.targetClient,
                    std::sqrt(distanceSq));
            }
        }

        if (bot.dropUntilTime > now)
        {
            const float* actualView = playerState->viewangles;
            if (std::fabs(AngleDelta(actualView[1], yaw)) > StyleChoice::proneYawLimitDeg)
            {
                bot.dropUntilTime = 0;
            }
            else
            {
                bot.dropUntilTime = now + DropShot::holdMs;
                input.buttons |= BUTTON_PRONE;
                input.buttons &= ~BUTTON_CROUCH;
            }
        }
        if (bot.jumpshotFrames > 0)
        {
            --bot.jumpshotFrames;
            if (!isShellshocked)
            {
                input.buttons |= BUTTON_JUMP;
            }
        }

        if (distanceSq > farRangeSq)
        {
            bot.isClosingIn = true;
        }
        else if (distanceSq < farRangeSq * Footwork::closeInOffShare * Footwork::closeInOffShare)
        {
            bot.isClosingIn = false;
        }
        if (distanceSq < closeRangeSq)
        {
            bot.isBackingOff = true;
        }
        else if (distanceSq > closeRangeSq * Footwork::backOffOffShare * Footwork::backOffOffShare)
        {
            bot.isBackingOff = false;
        }
        signed char forward = 0;
        if (bot.isClosingIn)
        {
            forward = 96;
            if (!personality.isMeleeOnly && !isSniper && (!hasSight || !IsInRange(weapon, distanceSq))
                && personality.aggression >= Melee::rushSprintAggressionMin && !isShellshocked)
            {
                forward = 127;
                input.buttons |= BUTTON_SPRINT;
            }
            if (personality.isMeleeOnly)
            {
                float chargeVelocity[3];
                ReadVelocity(clientNum, chargeVelocity);
                if (chargeVelocity[0] * chargeVelocity[0] + chargeVelocity[1] * chargeVelocity[1] < Strafe::minSpeedSq)
                {
                    if (++bot.chargeStallFrames >= Melee::chargeStallLimit)
                    {
                        bot.chargeStallFrames = 0;
                        bot.chargeRouteUntilTime = now + Melee::chargeRouteMs;
                        BotLog("charge client %d is stuck on the way to client %d, takes the route", clientNum, bot.targetClient);
                    }
                }
                else
                {
                    bot.chargeStallFrames = 0;
                }
                if (distanceSq > Melee::chaseSprintRangeSq)
                {
                    forward = 127;
                    input.buttons |= BUTTON_SPRINT;
                }
            }
        }
        else if (bot.isBackingOff)
        {
            forward = -96;
        }
        else if (bot.fightStepFrames > 0)
        {
            --bot.fightStepFrames;
            forward = bot.fightStepForward;
        }
        if (!bot.isClosingIn && (bot.fightStyle == FightPlant || bot.fightStyle == FightProne))
        {
            forward = 0;
            bot.strafeDirection = 0;
        }
        if (bot.fightStyle == FightPush && forward <= 0 && !personality.isMeleeOnly)
        {
            forward = 80;
        }
        const int footworkSign = forward > 0 ? 1 : (forward < 0 ? -1 : 0);
        if (footworkSign != 0 && footworkSign == -bot.lastFootworkSign && now - bot.footworkLogTime > 1000)
        {
            bot.footworkLogTime = now;
            BotLog("footwork client %d turns %s at %.0f units (close %.0f far %.0f, step %d)", clientNum,
                footworkSign > 0 ? "in" : "back", distance, closeRange, farRange, bot.fightStepFrames);
        }
        if (footworkSign != 0)
        {
            bot.lastFootworkSign = footworkSign;
        }

        if (isSniper && !personality.isQuickscoper && wantAds)
        {
            input.forward = 0;
            input.right = 0;
            return;
        }

        if (bot.strafeDirection != 0)
        {
            float vel[3];
            ReadVelocity(clientNum, vel);
            const float speedSq = vel[0] * vel[0] + vel[1] * vel[1];
            if (speedSq <= Strafe::minSpeedSq)
            {
                if (++bot.strafeStallFrames > Strafe::stallLimit)
                {
                    bot.strafeStallFrames = 0;
                    FlipStrafe(bot, now);
                }
            }
            else
            {
                bot.strafeStallFrames = 0;
                const float scale = Strafe::probe / std::sqrt(speedSq);
                const float probe[3] = { self.eye[0] + vel[0] * scale, self.eye[1] + vel[1] * scale, self.eye[2] };
                const bool wallAhead = !SightLine(self.eye, probe, clientNum);

                const float floorTop[3] = { probe[0], probe[1], self.feetZ + 20.0f };
                const float floorBottom[3] = { probe[0], probe[1], self.feetZ - Footwork::ledgeDropUnits };
                const bool ledgeAhead = SightLine(floorTop, floorBottom, clientNum);

                if (wallAhead || ledgeAhead)
                {
                    FlipStrafe(bot, now);
                }
            }
        }

        int wantRight = bot.strafeDirection * (bot.strafeTarget > 0 ? bot.strafeTarget : Strafe::amount);
        if (isQuickscoper && adsAmount > 0.5f)
        {
            wantRight /= Sniper::scopedStrafeDivisor;
        }
        const int rampStep = Strafe::amount / Strafe::rampFrames;
        if (bot.strafeRight < wantRight)
        {
            bot.strafeRight += rampStep;
            if (bot.strafeRight > wantRight)
            {
                bot.strafeRight = wantRight;
            }
        }
        else if (bot.strafeRight > wantRight)
        {
            bot.strafeRight -= rampStep;
            if (bot.strafeRight < wantRight)
            {
                bot.strafeRight = wantRight;
            }
        }

        input.forward = forward;
        input.right = static_cast<signed char>(bot.strafeRight);
        if ((input.buttons & BUTTON_SPRINT) != 0)
        {
            input.right = 0;
        }
        bot.footworkForward = input.forward;
        bot.footworkRight = input.right;
        bot.footworkUntilTime = now + LostTarget::footworkHoldMs;
    }
}
