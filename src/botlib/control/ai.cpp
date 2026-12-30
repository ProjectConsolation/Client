#include "botlib/control/ai.h"
#include "botlib/control/objectives.h"
#include <cmath>
#include <cstring>

namespace qos::bots
{
    struct ThrowBack
    {
        static constexpr int percent    = 90;
        static constexpr int delayMinMs = 300;
        static constexpr int delayMaxMs = 800;
    };


    struct LifeStart
    {
        static constexpr int timerSpreadMs   = 4000;
        static constexpr int sprintSeedMaxMs = 1000;
        static constexpr int sprintPercent   = 90;
        static constexpr int sprintMinMs     = 3000;
        static constexpr int sprintMaxMs     = 6000;
        static constexpr int defaultTimeBias = -200;
    };

    static constexpr int grenadeEvadeLogGapMs = 2000;

    struct Mood
    {
        static constexpr int checkMs    = 2000;
        static constexpr int tiltDeaths = 3;
        static constexpr int restlessMs = 45000;
    };

    enum MoodFlag
    {
        MoodTilted   = 1,
        MoodRestless = 2,
    };


    static int ClampTrait(int value)
    {
        if (value < 0)
        {
            return 0;
        }
        if (value > 100)
        {
            return 100;
        }
        return value;
    }


    static void UpdateMoods(int clientNum, int now)
    {
        BotState& bot = bots[clientNum];
        if (!bot.hasBasePersonality || now < bot.moodCheckTime)
        {
            return;
        }
        bot.moodCheckTime = now + Mood::checkMs;
        Personality mood = bot.basePersonality;
        int flags = 0;
        if (tuning.moods != 0)
        {
            if (bot.deathsWithoutKill >= Mood::tiltDeaths)
            {
                flags |= MoodTilted;
                mood.aggression = ClampTrait(mood.aggression + 25);
                mood.caution = ClampTrait(mood.caution - 20);
                mood.grenadeHabit = ClampTrait(mood.grenadeHabit + 15);
            }
            if (now - bot.lastEnemySeenTime > Mood::restlessMs)
            {
                flags |= MoodRestless;
                mood.aggression = ClampTrait(mood.aggression + 20);
                mood.caution = ClampTrait(mood.caution - 10);
                mood.objectiveDrive = ClampTrait(mood.objectiveDrive + 15);
            }
        }
        if (flags != bot.moodFlags)
        {
            char note[96] = "";
            if ((flags & MoodTilted) != 0)
            {
                strcat_s(note, " tilted");
            }
            if ((flags & MoodRestless) != 0)
            {
                strcat_s(note, " restless");
            }
            if (flags == 0)
            {
                strcat_s(note, " settled");
            }
            BotLog("mood client %d%s", clientNum, note);
            bot.moodFlags = flags;
        }
        bot.personality = mood;
    }


    static bool IsFrozen(int clientNum)
    {
        const gentity_t* entity = &g_entities[clientNum];
        const gclient_t* gclient = entity->client;
        if (!gclient)
        {
            return false;
        }
        return gclient->bFrozen != 0;
    }


    static void ResetLife(int clientNum)
    {
        BotState& bot = bots[clientNum];
        static_cast<BotLife&>(bot) = BotLife{};

        bot.input.serverTimeBias = LifeStart::defaultTimeBias;
        const float* viewAngles = PlayerStateOf(clientNum)->viewangles;
        bot.input.angles[0] = viewAngles[0];
        bot.input.angles[1] = viewAngles[1];
        bot.input.angles[2] = viewAngles[2];

        if (SkillSetting() != bot.skillSettingSeen)
        {
            RollSkill(clientNum);
        }

        bot.fireHoldTime = ServerTimeMs() + IrandMs(300, 700);
        bot.yyNextTime = ServerTimeMs() + IrandMs(1500, 4000);

        const int now = ServerTimeMs();
        bot.lifeStartTime = now;
        bot.lastEnemySeenTime = now;
        bot.pauseNextTime = now + IrandMs(0, LifeStart::timerSpreadMs);
        bot.glanceNextTime = now + IrandMs(0, LifeStart::timerSpreadMs);
        bot.walkPitchNextTime = now + IrandMs(0, LifeStart::timerSpreadMs);
        bot.walkScaleNextTime = now + IrandMs(0, LifeStart::timerSpreadMs);
        bot.sprintWindowEndTime = now + IrandMs(0, LifeStart::sprintSeedMaxMs);
        bot.input.isActive = true;
    }


    static void RunGrenadeEvasion(int clientNum, const PlayerView& self, BotInput& input)
    {
        BotState& bot = bots[clientNum];
        const int throwBackOwner = PlayerStateOf(clientNum)->throwBackGrenadeOwner;
        if (bot.isThrowingBack && throwBackOwner != ENTITYNUM_NONE)
        {
            return;
        }
        float grenade[3];
        if (!TryGetGrenadeThreat(clientNum, self, grenade))
        {
            return;
        }
        const float awayYaw = std::atan2(self.eye[1] - grenade[1], self.eye[0] - grenade[0]) * radToDeg;
        MoveTowards(awayYaw, input.angles[1], input);
        input.buttons &= ~(BUTTON_CROUCH | BUTTON_PRONE | BUTTON_USE);
        if ((input.buttons & (BUTTON_ATTACK | BUTTON_ADS)) == 0)
        {
            input.buttons |= BUTTON_SPRINT;
        }
        bot.useStartTime = 0;
        const int now = ServerTimeMs();
        if (now - bot.grenadeEvadeLogTime > grenadeEvadeLogGapMs)
        {
            bot.grenadeEvadeLogTime = now;
            BotLog("grenade client %d runs from a grenade at %.0f %.0f %.0f", clientNum, grenade[0], grenade[1], grenade[2]);
        }
    }


    static void DriveBotInner(int clientNum, bool wantFrozen)
    {
        BotInput& input = bots[clientNum].input;
        bots[clientNum].turnCount = 0;
        bots[clientNum].aiMode = "idle";
        bots[clientNum].navMode = "-";

        const PlayerView self = ReadPlayerView(clientNum);
        if (!input.isActive && bots[clientNum].hasSpawnedOnce && !self.isPlaying)
        {
            bots[clientNum].aiMode = "dead";
            return;
        }

        if (!input.isActive)
        {
            ResetLife(clientNum);
        }

        {
            const float* viewAngles = PlayerStateOf(clientNum)->viewangles;
            if (IsFiniteVec(viewAngles))
            {
                input.angles[0] = viewAngles[0];
                input.angles[1] = viewAngles[1];
            }
        }
        RemoveViewKick(clientNum, input);

        if (wantFrozen || IsFrozen(clientNum))
        {
            input.buttons = 0;
            input.forward = 0;
            input.right = 0;
            bots[clientNum].grenadeThrowFrames = 0;
            bots[clientNum].tacticalThrowFrames = 0;
            bots[clientNum].throwOverrunFrames = 0;
            bots[clientNum].wasFrozen = true;
            bots[clientNum].useStartTime = 0;
            bots[clientNum].aiMode = "frozen";
            if (!wantFrozen && self.isPlaying && bots[clientNum].personality.holdsSecondary)
            {
                const unsigned short preferred = PreferredHeldWeapon(bots[clientNum].personality,
                                                                     PlayerStateOf(clientNum));
                if (preferred)
                {
                    input.weapon = preferred;
                }
            }
            return;
        }

        if (bots[clientNum].wasFrozen)
        {
            bots[clientNum].wasFrozen = false;
            StartOpening(ServerTimeMs());
            bots[clientNum].wantSprint = RollPercent(LifeStart::sprintPercent);
            bots[clientNum].sprintWindowEndTime = ServerTimeMs() + IrandMs(LifeStart::sprintMinMs, LifeStart::sprintMaxMs);
            bots[clientNum].fireHoldTime = ServerTimeMs() + IrandMs(400, 900);
            bots[clientNum].yyNextTime = ServerTimeMs() + IrandMs(1500, 4000);
        }

        if (self.isPlaying)
        {
            UpdateMoods(clientNum, ServerTimeMs());
            TickTasks(clientNum, self);
        }

        RunCombatAi(clientNum, input, true);

        {
            BotState& bot = bots[clientNum];
            const int now = ServerTimeMs();
            const bool isJumping = (input.buttons & BUTTON_JUMP) != 0;
            if (bot.targetClient >= 0 && !isJumping && !self.isOnLadder)
            {
                if (bot.dropUntilTime > now)
                {
                    input.buttons |= BUTTON_PRONE;
                    input.buttons &= ~(BUTTON_CROUCH | BUTTON_SPRINT);
                }
                else if (bot.crouchEndTime > now && (input.buttons & BUTTON_PRONE) == 0)
                {
                    input.buttons |= BUTTON_CROUCH;
                    input.buttons &= ~BUTTON_SPRINT;
                }
            }
        }

        if (bots[clientNum].yyFrames > 0)
        {
            input.buttons &= ~BUTTON_ADS;
        }

        {
            BotState& bot = bots[clientNum];
            const int throwBackOwner = PlayerStateOf(clientNum)->throwBackGrenadeOwner;
            if (throwBackOwner == ENTITYNUM_NONE)
            {
                bot.throwBackRollOwner = -1;
            }
            else
            {
                const int now = ServerTimeMs();
                if (bot.throwBackRollOwner != throwBackOwner)
                {
                    bot.throwBackRollOwner = throwBackOwner;
                    bot.isThrowingBack = RollPercent(ThrowBack::percent);
                    bot.throwBackPressTime = now + IrandMs(ThrowBack::delayMinMs, ThrowBack::delayMaxMs);
                }
                if (bot.isThrowingBack && now >= bot.throwBackPressTime)
                {
                    input.buttons &= ~(BUTTON_ATTACK | BUTTON_ADS | BUTTON_SPRINT);
                    input.buttons |= BUTTON_FRAG;
                    input.offhandWeapon = 0;
                    if (bot.lastThrowBackOwner != throwBackOwner)
                    {
                        bot.lastThrowBackOwner = throwBackOwner;
                        BotLog("throwback client %d grenade %d", clientNum, throwBackOwner);
                    }
                }
            }
        }

        if (self.isPlaying)
        {
            RunObjectiveAction(clientNum, self, input);
            RunGrenadeEvasion(clientNum, self, input);
        }
    }


    void DriveBot(int clientNum, bool wantFrozen)
    {
        DriveBotInner(clientNum, wantFrozen);
        if (tuning.prone == 0)
        {
            bots[clientNum].input.buttons &= ~BUTTON_PRONE;
        }
        ApplyViewKick(clientNum, bots[clientNum].input);

        if (!debugOn || ((debugTick + clientNum * 5) % 100) != 0)
        {
            return;
        }

        const BotState& bot = bots[clientNum];
        const PlayerView self = ReadPlayerView(clientNum);
        const int weaponIndex = PlayerStateOf(clientNum)->weapon;
        const char* weaponName = weaponIndex ? WeaponNameOf(weaponIndex) : nullptr;
        BotLog("state client %d at %.0f %.0f %.0f %s/%s task %s node %d/%d goal %d team %d target %d%s sight %d scan %d/%d/%d skill %d/%d %s%s %s %s",
            clientNum, self.eye[0], self.eye[1], self.feetZ, bot.aiMode, bot.navMode, TaskLabel(clientNum),
            bot.pathIndex, bot.pathLength, bot.goalNode,
            self.team, bot.targetClient, bot.isRoamer ? " roamer" : "",
            (bot.targetClient >= 0 && bot.noTraceTime == 0) ? 1 : 0,
            bot.scanEnemies, bot.scanInCone, bot.scanVisible,
            bot.skillIndex + 1, bot.baseSkillIndex + 1, ArchetypeName(bot.personality.archetype),
            bot.personality.isQuickscoper ? "(qs)" : "",
            weaponName ? weaponName : "none", GametypeName());
    }
}
