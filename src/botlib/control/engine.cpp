#include "botlib/control/state.h"
#include "botlib/botcontrol.h"
#include "botlib/control/loadout.h"
#include "botlib/control/personality.h"
#include "botlib/control/objectives.h"
#include "botlib/navgen/navgen.h"
#include "botlib/pregame.h"
#include "botlib/waypoints/waypoints.h"
#include "botlib/bot_game.h"
#include "botlib/bot_public.h"
#include <atomic>
#include <Windows.h>
#include <string>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <share.h>

namespace qos::bots
{
    struct SkillAdapt
    {
        static constexpr float jitterMin    = 0.85f;
        static constexpr float jitterMax    = 1.2f;
        static constexpr float kdTarget     = 1.0f;
        static constexpr float hardKdTarget = 0.75f;
        static constexpr int   shiftMax     = 3;
    };

    struct SpawnSteps
    {
        static constexpr int frameGap              = 10;
        static constexpr int burstFrameCount       = 200;
        static constexpr int menuStepFrames        = 20;
        static constexpr int unassignedRetryFrames = 100;
        static constexpr int lostTeamRetryFrames   = 200;
        static constexpr int gametypeWaitFrames    = 60;
    };


    struct Ping
    {
        static constexpr int refreshMin     = 10;
        static constexpr int refreshSpan    = 20;
        static constexpr int jitterMin      = -4;
        static constexpr int jitterMax      = 6;
        static constexpr int spikePercent   = 5;
        static constexpr int spikeMin       = 10;
        static constexpr int spikeMax       = 40;
        static constexpr int wanderPercent  = 10;
        static constexpr int outlierPercent = 10;
        static constexpr int outlierMin     = 30;
        static constexpr int outlierMax     = 120;
    };

    struct ClassChange
    {
        static constexpr int percent       = 8;
        static constexpr int losingPercent = 25;
        static constexpr int losingDeaths  = 3;
    };

    struct LeaveMatch
    {
        static constexpr int minMs = 240000;
        static constexpr int maxMs = 720000;
    };

    static std::atomic<int> desiredBots{ 0 };
    static BotDvar* fillDvar   = nullptr;

    static BotDvar* generateDvar = nullptr;
    static BotDvar* autogenDvar = nullptr;

    static int lastGenerateValue = 0;

    static constexpr int staleRegenFrames = 40;
    static int staleRegenCountdown = 0;
    static constexpr int annotateDelayFrames = 60;
    static int annotateCountdown = 0;
    static const char* autoGenReason = "stale file, regenerated on load";


    static int nextOrdinal = 0;

    static BotDvar* debugDvar  = nullptr;


    bool debugOn = false;

    int debugTick = 0;
    int sightLineCalls = 0;
    int pathFinds = 0;

    static constexpr int perfLogFrames = 100;
    static float perfThinkMsSum = 0.0f;
    static float perfThinkMsMax = 0.0f;
    static int perfFrames = 0;
    static int perfTraces = 0;
    static int perfMovingFrames = 0;
    static int perfSprintFrames = 0;
    static int perfPaths = 0;


    bool pathBuiltThisFrame = false;

    static char activeMap[64] = {};


    BotState bots[clientLimit + 1] = {};

    Tuning tuning = {};


    static int framesSinceSpawn = 0;
    static int matchStartTick = 0;

    struct OpeningRoute
    {
        static constexpr int   holdFrames     = 600;
        static constexpr float climbCostScale = 5.0f;
    };

    static constexpr int tracedBots = 2;
    static bool wasOpeningHeld = false;
    static constexpr int settleFrames = 300;
    static int joinGapFrames = SpawnSteps::frameGap;
    static bool settingsTried = false;


    static int burstFrames = 0;


    static unsigned int rngState = 0;


    struct TuningDvar
    {
        const char* name;
        int Tuning::* field;
        int defaultValue;
        int minValue;
        int maxValue;
        const char* help;
        BotDvar* dvar;
    };

    static TuningDvar tuningDvars[] = {
        { "bots_skill", &Tuning::skill, 5, 0, 10,
          "how well every bot aims, reacts and reads the map; a change takes at each bot's next death\n"
          "  0 = mixed lobby, each bot rolls its own level 1 to 7 on a bell curve around 4\n"
          "  1 = clueless: 1 s to notice you, 0.6 s to swing on, 4 units of aim error, no recoil control, hears little, forgets you in 0.75 s\n"
          "  2 = bad: 0.8 s reaction, wide sprays, still misses most of a fight\n"
          "  3 = casual: 0.5 s reaction, starts to control recoil and hold angles\n"
          "  4 = average: 0.4 s reaction, pre-aims corners, tracks a moving target\n"
          "  5 = good: 0.3 s reaction, tight aim, punishes a peek\n"
          "  6 = very good: 0.15 s reaction, almost no aim error, hears you coming\n"
          "  7 = ruthless: 0.05 s reaction, 0.1 s swing, no aim error, full recoil control, remembers you for 7.5 s\n"
          "  8 = adaptive: each bot plays up to three levels harder against a player whose K/D is over 1.0 and easier under it\n"
          "  9 = chaos: every aim, reaction and habit number rolled per bot, so the lobby is uneven\n"
          " 10 = adaptive hard: like 8 but aims to keep every player at a K/D of 0.75" },
        { "bots_freeze", &Tuning::freeze, 0, 0, 1,
          "0 off; 1 holds the bots still" },
        { "bots_pingmin", &Tuning::pingMin, 20, 0, 999,
          "lowest ping (ms) a bot shows on the scoreboard; each bot rolls its own between min and max at join" },
        { "bots_pingmax", &Tuning::pingMax, 180, 0, 999,
          "highest ping (ms) a bot shows on the scoreboard; each bot rolls its own between min and max at join" },
        { "bots_class", &Tuning::botClass, 0, 0, ArchetypeCount,
          "which play style every bot gets; a change takes at each bot's next death\n"
          "  0 = mixed lobby, each bot draws its own style by weight: rusher 22, slayer 28, anchor 14, flanker 12, sniper 16, support 8, grenadier 6, brawler 6, shotgunner 6, camper 6, noob 8, tryhard 6\n"
          "  1 = rusher: SMG, sprints at the fight, chases what it loses\n"
          "  2 = slayer: assault rifle, steady all-rounder\n"
          "  3 = anchor: LMG or rifle, holds ground and lanes, crouches a lot\n"
          "  4 = flanker: silenced SMG or rifle, goes round the long way, hits from behind\n"
          "  5 = sniper: WA2000 or Dragunov, every sniper quickscopes and drops the scope after the shot\n"
          "  6 = support: LMG or rifle, sticks with teammates, plays the objective\n"
          "  7 = grenadier: assault rifle, throws the most grenades\n"
          "  8 = brawler: melee only, never fires, sprints and lunges\n"
          "  9 = shotgunner: pump or automatic shotgun, point blank rusher\n"
          " 10 = camper: LMG, scoped rifle or SMG, long holds, often prone with bots_prone 1\n"
          " 11 = noob: plays like a new player, reloads in a fight, keeps the crosshair low, never checks a corner\n"
          " 12 = tryhard: SMG or rifle, silent footsteps, drop and jump shots" },
        { "bots_sniperlobby", &Tuning::sniperLobby, 0, 0, 1,
          "0 off; 1 makes every bot a quickscoping WA2000 sniper that never holds the scope; takes at each bot's next death" },
        { "bots_type", &Tuning::type, 1, 0, 1,
          "0 roam: walk the waypoints and fight what turns up; 1 hunt: each bot picks an enemy (real players first) and heads for them" },
        { "bots_roam", &Tuning::roam, 10, 0, 100,
          "hunt mode only: percent of lives a bot spends roaming the map instead of hunting; 0 always hunts, 100 always roams" },
        { "bots_max_follow", &Tuning::maxFollow, 2, 0, clientLimit,
          "most bots that hunt the same enemy, and teammates that roam to the same node; 0 no cap" },
        { "bots_hunt_replan", &Tuning::huntReplan, 4000, 500, 20000,
          "ms between a hunting bot re-checking where its enemy is and re-routing; lower is more relentless" },
        { "bots_push", &Tuning::push, 60, 0, 100,
          "percent chance a bot pushes to where it last saw a target it lost; 0 never, 100 always; scaled by each bot's aggression" },
        { "bots_glance", &Tuning::glance, 65, 0, 100,
          "percent chance, every second or three, that a walking bot looks off its route into open space (a side lane, a door, a window); 0 off" },
        { "bots_hear", &Tuning::hear, 400, 0, 2000,
          "units within which a bot hears a moving enemy it cannot see and turns to it; gunfire carries 3x this, a silencer a quarter of that; 0 off" },
        { "bots_ads_walk", &Tuning::adsWalk, 300, 0, 3000,
          "units from a known enemy inside which a careful bot walks slow with the sight up (the reckless and quickscopers never do); 0 off" },
        { "bots_burst", &Tuning::burst, 1, 0, 1,
          "0 holds the trigger on full auto; 1 fires in bursts past 300 units, longer bursts the nearer" },
        { "bots_prefire", &Tuning::prefire, 60, 0, 100,
          "percent of the sight coming up at which a skill 3+ bot starts shooting; 100 waits for it fully; snipers always wait" },
        { "bots_dropshot", &Tuning::dropshot, 100, 0, 300,
          "percent scale on the per-skill drop shot and jump shot chances; 0 off, 100 the table, 300 triple" },
        { "bots_prone", &Tuning::prone, 0, 0, 1,
          "0 bots never go prone, so no drop shots; 1 they may, in fights and on long holds" },
        { "bots_swap", &Tuning::swap, 1, 0, 1,
          "0 reloads where it stands; 1 switches to the pistol when the primary runs dry inside 400 units, back after the fight" },
        { "bots_cover", &Tuning::cover, 1, 0, 1,
          "0 off; 1 runs for a node the enemy cannot see to reload when dry, or to regen when low" },
        { "bots_revenge", &Tuning::revenge, 25, 0, 100,
          "percent of lives that go straight after the last killer; 0 never, 100 every life" },
        { "bots_help", &Tuning::help, 800, 0, 3000,
          "units within which idle teammates go after whoever just hit a bot; 0 off" },
        { "bots_forceTarget", &Tuning::forceTarget, -1, -1, clientLimit,
          "client number every bot that counts them as an enemy goes after; -1 off" },
        { "bots_trace", &Tuning::trace, 1, 0, 1,
          "1 writes every frame of the first two bots to a _trace.log beside the debug log while bots_debug is on; 0 off" },
        { "bots_smooth", &Tuning::smooth, 1, 0, 1,
          "0 walks node to node; 1 cuts corners when the walk to a node further along is clear" },
        { "bots_tactical", &Tuning::tactical, 1, 0, 1,
          "0 off; 1 throws the tactical grenade at a lost target's spot before pushing it" },
        { "bots_kick", &Tuning::kick, 100, 0, 400,
          "percent of the weapon file's view kick a shot puts on a bot's view: 100 is the client's own recoil, more reads stronger in a killcam, 0 off" },
        { "bots_yy", &Tuning::yy, 35, 0, 100,
          "percent chance, every second or two on the move, that a quickscoper flicks to its sidearm and back (and once after every shot); 0 off" },
        { "bots_ignore_humans", &Tuning::ignoreHumans, 0, 0, 1,
          "0 normal; 1 makes bots blind to real players, to watch them fight each other" },
        { "bots_fightmove", &Tuning::fightMove, 1, 0, 1,
          "0 stops and strafes; 1 keeps walking the route while shooting a target beyond footwork range" },
        { "bots_spread", &Tuning::spread, 100, 0, 300,
          "percent scale on how much a bot avoids ground its teammates just walked, so a squad spreads over the lanes; 0 off, 300 triple" },
        { "bots_churn", &Tuning::churn, 10, 0, 100,
          "percent of bots that leave the match on their own four to twelve minutes in, the fill bringing someone new; 0 nobody leaves" },
        { "bots_reserve", &Tuning::reserve, 0, 0, 4,
          "party seats kept open for people joining, in the lobby and mid-match; 0 fills every seat (a joiner then finds the lobby full) and a joining party replaces bots to get in" },
        { "bots_use_grenades", &Tuning::useGrenades, 100, 0, 300,
          "percent scale on how readily bots throw their grenades, frag and tactical (at the objective, at heard enemies, at team intel, before a push, at a target they lost); 0 never" },
        { "bots_equipment", &Tuning::equipment, 1, 0, 1,
          "0 off; 1 a bot that carries proximity mines puts one down behind it when it settles into a long hold" },
        { "bots_sprint", &Tuning::sprint, 60, 0, 200,
          "percent scale on each bot's sprint habit; 100 as rolled, 60 about a real lobby's quarter of the time sprinting, 0 never sprints" },
        { "bots_stance", &Tuning::stance, 100, 0, 300,
          "percent scale on how often a bot crouches when it stops and, with bots_prone 1, goes prone on a long hold; 0 stands" },
        { "bots_ads_class", &Tuning::adsClass, 1, 0, 1,
          "0 the sight by range alone; 1 by weapon class as real players do: rifles and LMGs aim down the sight, SMGs fire from the hip further out, shotguns always from the hip, full-auto sidearms from the hip inside 700" },
        { "bots_jumpshot", &Tuning::jumpshot, 100, 0, 300,
          "percent scale on the jump shot when surprised up close (on top of bots_dropshot); 0 off" },
        { "bots_hop", &Tuning::hop, 100, 0, 500,
          "percent scale on the odd jump on the run, off alert and on the flat (100 is about 3 % a second); 0 off" },
        { "bots_switch", &Tuning::weaponSwitch, 1, 0, 1,
          "0 off; 1 bots switch weapons like players: the shotgun or pistol up close, the secondary instead of a reload mid-fight" },
        { "bots_moods", &Tuning::moods, 1, 0, 1,
          "0 off; 1 moods within a life: reckless after three deaths in a row without a kill, restless after a quiet spell" },
        { "bots_settings", &Tuning::settings, 0, 0, 2,
          "0 idle; 1 loads Bots\\botsettings.txt into the bots dvars; 2 writes the live values to it; goes back to 0 on its own" },
    };


    static client_t* ClientSlot(int clientNum)
    {
        return &svs->clients[clientNum];
    }

    static int NextTestClientSlot()
    {
        const int numClients = BotMaxClients();
        for (int i = 0; i < numClients; ++i)
        {
            if (!ClientSlot(i)->state)
            {
                return i;
            }
        }

        return -1;
    }

    int ReadDvar(const BotDvar* dvar)
    {
        return DvarInteger(dvar);
    }


    const char* TuningHelp(const char* name)
    {
        for (const TuningDvar& entry : tuningDvars)
        {
            if (_stricmp(entry.name, name) == 0)
            {
                return entry.help;
            }
        }
        return nullptr;
    }


    int TuningCount()
    {
        return static_cast<int>(sizeof(tuningDvars) / sizeof(tuningDvars[0]));
    }


    TuningInfo TuningAt(int index)
    {
        const TuningDvar& entry = tuningDvars[index];
        return TuningInfo{ entry.name, entry.minValue, entry.maxValue, entry.help, entry.dvar };
    }


    static void RegisterTuning()
    {
        for (TuningDvar& entry : tuningDvars)
        {
            entry.dvar = BotRegisterInt(
                entry.name, entry.defaultValue, entry.minValue, entry.maxValue, entry.help);
        }
    }


    static void RefreshTuning()
    {
        for (const TuningDvar& entry : tuningDvars)
        {
            tuning.*entry.field = ReadDvar(entry.dvar);
        }
    }


    bool BotsPath(const char* file, char* out, std::size_t outSize)
    {
        const std::string host = HostFolder();
        if (host.empty())
        {
            return false;
        }

        const std::string folder = host + "Bots\\";
        CreateDirectoryA(folder.c_str(), nullptr);
        ImportBotFile(std::string("Bots\\") + file);
        std::snprintf(out, outSize, "%s%s", folder.c_str(), file);
        return true;
    }

    bool TryGetWaypointsPath(const char* mapName, const char* file, char* out, std::size_t outSize)
    {
        const std::string host = HostFolder();
        if (host.empty() || !mapName || !*mapName)
        {
            return false;
        }

        const std::string bots = host + "Bots\\";
        const std::string waypoints = bots + "Waypoints\\";
        const std::string folder = waypoints + mapName + "\\";
        CreateDirectoryA(bots.c_str(), nullptr);
        CreateDirectoryA(waypoints.c_str(), nullptr);
        CreateDirectoryA(folder.c_str(), nullptr);
        ImportBotFile(std::string("Bots\\Waypoints\\") + mapName + "\\" + file);
        std::snprintf(out, outSize, "%s%s", folder.c_str(), file);
        return true;
    }

    static FILE* botLogFile = nullptr;
    static FILE* traceLogFile = nullptr;
    static SYSTEMTIME logOpenTime = {};
    static bool hasLogOpenTime = false;

    static FILE* OpenStucklog(const char* suffix)
    {
        char folder[MAX_PATH * 2];
        if (!BotsPath("Stucklog", folder, sizeof(folder)))
        {
            return nullptr;
        }
        CreateDirectoryA(folder, nullptr);

        const char* mapLabel = "nomap";
        if (*activeMap)
        {
            mapLabel = activeMap;
        }

        if (!hasLogOpenTime)
        {
            GetLocalTime(&logOpenTime);
            hasLogOpenTime = true;
        }

        char path[MAX_PATH * 2];
        std::snprintf(path, sizeof(path), "%s\\%04d-%02d-%02d_%02d-%02d-%02d_%s%s.log", folder,
            logOpenTime.wYear, logOpenTime.wMonth, logOpenTime.wDay, logOpenTime.wHour, logOpenTime.wMinute,
            logOpenTime.wSecond, mapLabel, suffix);
        return _fsopen(path, "a", _SH_DENYNO);
    }

    void AppendBotLog(const char* line)
    {
        if (!botLogFile)
        {
            botLogFile = OpenStucklog("");
            if (!botLogFile)
            {
                return;
            }
        }
        std::fprintf(botLogFile, "%s\n", line);
        std::fflush(botLogFile);
    }

    static void AppendTraceLog(const char* line)
    {
        if (!traceLogFile)
        {
            traceLogFile = OpenStucklog("_trace");
            if (!traceLogFile)
            {
                return;
            }
        }
        std::fprintf(traceLogFile, "%s\n", line);
    }


    void BotLog(const char* format, ...)
    {
        if (!debugOn)
        {
            return;
        }

        char body[512];
        va_list args;
        va_start(args, format);
        _vsnprintf_s(body, sizeof(body), _TRUNCATE, format, args);
        va_end(args);

        char line[544];
        _snprintf_s(line, sizeof(line), _TRUNCATE, "%d %s", ServerTimeMs(), body);
        BotPrint("bots: %s\n", line);
        AppendBotLog(line);
    }


    static void DropBot(int clientNum)
    {
        BotLog("drop client %d", clientNum);
        client_t* client = ClientSlot(clientNum);
        SV_DropClient(client, "EXE_DISCONNECTED", 0);
        client->state = CS_FREE;
        bots[clientNum].spawnStage = StageNone;
    }


    void RescueBot(int clientNum)
    {
        DropBot(clientNum);
    }


    static int AngleToShort(float degrees)
    {
        return static_cast<int>(degrees * (65536.0f / 360.0f)) & 0xFFFF;
    }


    static bool IsRealGun(int index)
    {
        const WeaponDef* weaponDef = WeaponDefOf(index);
        return weaponDef && WeaponClassOf(weaponDef) != weapClassGrenade;
    }


    static bool IsPistolClass(int index)
    {
        const WeaponDef* weaponDef = WeaponDefOf(index);
        return weaponDef && WeaponClassOf(weaponDef) == weapClassPistol;
    }


    static bool IsRealPrimary(int index)
    {
        return IsRealGun(index) && !IsPistolClass(index);
    }


    static bool IsRealPistol(int index)
    {
        return IsRealGun(index) && IsPistolClass(index);
    }


    unsigned short FirstHeldRealWeapon(const playerState_t* playerState)
    {
        const int primary = FindHeldWeapon(playerState, IsRealPrimary);
        if (primary)
        {
            return static_cast<unsigned short>(primary);
        }
        return static_cast<unsigned short>(FindHeldWeapon(playerState, IsRealPistol));
    }


    static bool IsHeldWeapon(const playerState_t* playerState, unsigned short index)
    {
        if (index == 0)
        {
            return false;
        }
        return FindHeldWeapon(playerState, [index](int held)
        {
            return held == static_cast<int>(index);
        }) != 0;
    }

    static unsigned short AnyHeldWeapon(const playerState_t* playerState)
    {
        return static_cast<unsigned short>(FindHeldWeapon(playerState, [](int)
        {
            return true;
        }));
    }


    unsigned short FindSecondGun(const playerState_t* playerState, unsigned short first)
    {
        const int found = FindHeldWeapon(playerState, [first](int index)
        {
            return index != first && IsRealGun(index);
        });
        return static_cast<unsigned short>(found);
    }


    struct SkipCam
    {
        static constexpr int tapFrameCount = 2;
        static constexpr int tapGapMs      = 450;
    };

    struct StanceLimit
    {
        static constexpr int         adsMinOnMs        = 600;
        static constexpr int         adsMinOffMs       = 500;
        static constexpr int         adsFlipWindowMs   = 1500;
        static constexpr int         adsFlipLogGapMs   = 3000;
        static constexpr float       adsReleaseTurnDeg = 6.0f;
        static constexpr int         crouchMinMs       = 700;
        static constexpr int         proneMinMs        = 1200;
        static constexpr signed char sprintStopForward = 100;
    };

    static constexpr float traceOpenReach = 2000.0f;


    static float WrapDeg(float delta)
    {
        float wrapped = std::fmod(delta + 180.0f, 360.0f);
        if (wrapped < 0.0f)
        {
            wrapped += 360.0f;
        }
        return wrapped - 180.0f;
    }

    static void ButtonLetters(int buttons, char* out)
    {
        static const int bits[] = { BUTTON_ATTACK, BUTTON_ADS, BUTTON_SPRINT, BUTTON_CROUCH, BUTTON_PRONE,
                                    BUTTON_JUMP, BUTTON_MELEE, BUTTON_RELOAD, BUTTON_FRAG, BUTTON_SMOKE,
                                    BUTTON_BREATH, BUTTON_USE };
        static const char letters[] = "ADSCPJMRFTBU";
        int count = 0;
        for (int k = 0; k < 12; ++k)
        {
            if ((buttons & bits[k]) != 0)
            {
                out[count] = letters[k];
                ++count;
            }
        }
        if (count == 0)
        {
            out[count] = '-';
            ++count;
        }
        out[count] = 0;
    }

    static void TraceFrame(int clientNum, const BotInput& input, int sentButtons, int forward, const playerState_t* playerState,
                           unsigned short held, unsigned short asked)
    {
        BotState& bot = bots[clientNum];
        char wanted[16];
        char sent[16];
        ButtonLetters(input.buttons, wanted);
        ButtonLetters(sentButtons, sent);

        char turns[200] = "";
        int shown = bot.turnCount;
        if (shown > BotLimits::turnNotes)
        {
            shown = BotLimits::turnNotes;
        }
        for (int k = 0; k < shown; ++k)
        {
            const std::size_t used = std::strlen(turns);
            _snprintf_s(turns + used, sizeof(turns) - used, _TRUNCATE, " %s:%.0f", bot.turnTags[k], bot.turnYaws[k]);
        }

        const float* origin = playerState->origin;
        const float* velocity = playerState->velocity;
        const float speed = std::sqrt(velocity[0] * velocity[0] + velocity[1] * velocity[1]);
        const float yawStep = WrapDeg(input.angles[1] - bot.traceLastYaw);
        const float pitchStep = WrapDeg(input.angles[0] - bot.traceLastPitch);
        bot.traceLastYaw = input.angles[1];
        bot.traceLastPitch = input.angles[0];

        const char* aiLabel = "-";
        if (bot.aiMode)
        {
            aiLabel = bot.aiMode;
        }
        const char* navLabel = "-";
        if (bot.navMode)
        {
            navLabel = bot.navMode;
        }
        const char* taskSource = "-";
        if (bot.task.source)
        {
            taskSource = bot.task.source;
        }
        const char* heldName = "none";
        if (held)
        {
            heldName = BG_GetWeaponName(held);
        }
        const char* askedName = "none";
        if (asked)
        {
            askedName = BG_GetWeaponName(asked);
        }

        float targetDistance = 0.0f;
        if (bot.targetClient >= 0)
        {
            const float* targetOrigin = PlayerStateOf(bot.targetClient)->origin;
            const float dx = targetOrigin[0] - origin[0];
            const float dy = targetOrigin[1] - origin[1];
            const float dz = targetOrigin[2] - origin[2];
            targetDistance = std::sqrt(dx * dx + dy * dy + dz * dz);
        }

        const float eye[3] = { origin[0], origin[1], origin[2] + playerState->viewHeightCurrent };
        const float viewYawRad = input.angles[1] / radToDeg;
        const float viewPitchRad = input.angles[0] / radToDeg;
        const float viewEnd[3] = {
            eye[0] + std::cos(viewPitchRad) * std::cos(viewYawRad) * traceOpenReach,
            eye[1] + std::cos(viewPitchRad) * std::sin(viewYawRad) * traceOpenReach,
            eye[2] - std::sin(viewPitchRad) * traceOpenReach,
        };
        const Bounds noBounds = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
        trace_t viewTrace = {};
        BotTrace(&viewTrace, eye, viewEnd, &noBounds, MASK_BOT_SIGHT);
        const float viewOpen = viewTrace.fraction * traceOpenReach;

        char line[768];
        _snprintf_s(line, sizeof(line), _TRUNCATE,
            "%d c%d %s/%s task %d:%s pos %.0f %.0f %.0f spd %.0f view %.1f %.1f step %.1f %.1f kick %.2f %.2f"
            " turns %d%s want %s sent %s fwd %d right %d held %s asked %s ads %.2f tgt %d dist %.0f trace %d notrace %d"
            " open %.0f",
            ServerTimeMs(), clientNum, aiLabel, navLabel, bot.task.kind, taskSource, origin[0], origin[1], origin[2],
            speed, input.angles[1], input.angles[0], yawStep, pitchStep, bot.kickAngle[1], bot.kickAngle[0],
            bot.turnCount, turns, wanted, sent, forward, static_cast<int>(input.right), heldName, askedName,
            playerState->fWeaponPosFrac, bot.targetClient, targetDistance, bot.traceTime,
            bot.noTraceTime, viewOpen);
        AppendTraceLog(line);
    }


    static int LimitToggle(int buttons, int bit, int sentButtons, int& changeTime, int now, int minOnMs, int minOffMs)
    {
        const bool wantsOn = (buttons & bit) != 0;
        const bool wasOn = (sentButtons & bit) != 0;
        if (wantsOn == wasOn)
        {
            return buttons;
        }

        int minMs = minOffMs;
        if (wasOn)
        {
            minMs = minOnMs;
        }
        if (now - changeTime < minMs)
        {
            if (wasOn)
            {
                return buttons | bit;
            }
            return buttons & ~bit;
        }
        changeTime = now;
        return buttons;
    }


    static void KeepPlayerType(const playerState_t* playerState, usercmd_t* cmd)
    {
        cmd->playerType = static_cast<unsigned char>(playerState->curPlayerType);
        cmd->phoneMode = static_cast<uint8_t>(playerState->phoneMode);
    }


    static void BuildUserCmd(int clientNum, const BotInput& input, usercmd_t* cmd)
    {
        *cmd = {};

        const playerState_t* playerState = PlayerStateOf(clientNum);
        const float* deltaAngles = playerState->delta_angles;

        const int now = ServerTimeMs();
        cmd->serverTime = now + input.serverTimeBias;

        BotState& limited = bots[clientNum];
        int buttons = input.buttons;
        int adsHoldMs = StanceLimit::adsMinOnMs;
        const float turnStepDeg = std::fabs(WrapDeg(input.angles[1] - limited.lastCmdYaw));
        limited.lastCmdYaw = input.angles[1];
        if (turnStepDeg > StanceLimit::adsReleaseTurnDeg)
        {
            adsHoldMs = 0;
        }
        buttons = LimitToggle(buttons, BUTTON_ADS, limited.sentButtons, limited.adsChangeTime, now, adsHoldMs, StanceLimit::adsMinOffMs);
        if (((input.buttons | buttons) & (BUTTON_ADS | BUTTON_ATTACK | BUTTON_CROUCH | BUTTON_PRONE)) != 0)
        {
            buttons &= ~BUTTON_SPRINT;
        }
        int crouchHoldMs = StanceLimit::crouchMinMs;
        int proneHoldMs = StanceLimit::proneMinMs;
        if ((buttons & BUTTON_JUMP) != 0)
        {
            crouchHoldMs = 0;
            proneHoldMs = 0;
        }
        buttons = LimitToggle(buttons, BUTTON_CROUCH, limited.sentButtons, limited.crouchChangeTime, now, crouchHoldMs, StanceLimit::crouchMinMs);
        buttons = LimitToggle(buttons, BUTTON_PRONE, limited.sentButtons, limited.proneChangeTime, now, proneHoldMs, StanceLimit::proneMinMs);
        if (((buttons ^ limited.sentButtons) & BUTTON_ADS) != 0)
        {
            const int oldest = limited.adsFlipTimes[limited.adsFlipNext];
            limited.adsFlipTimes[limited.adsFlipNext] = now;
            limited.adsFlipNext = (limited.adsFlipNext + 1) % 3;
            if (oldest != 0 && now - oldest < StanceLimit::adsFlipWindowMs && now - limited.adsFlipLogTime > StanceLimit::adsFlipLogGapMs)
            {
                limited.adsFlipLogTime = now;
                const char* aiLabel = "-";
                if (limited.aiMode)
                {
                    aiLabel = limited.aiMode;
                }
                const char* navLabel = "-";
                if (limited.navMode)
                {
                    navLabel = limited.navMode;
                }
                BotLog("adsflip client %d three flips in %d ms, mode %s/%s target %d", clientNum, now - oldest,
                    aiLabel, navLabel, limited.targetClient);
            }
        }
        limited.sentButtons = buttons;
        cmd->buttons = buttons;
        if ((buttons & BUTTON_SMOKE) != 0)
        {
            cmd->buttons |= BUTTON_FRAG;
        }

        for (int i = 0; i < 3; ++i)
        {
            cmd->angles[i] = AngleToShort(input.angles[i] - deltaAngles[i]);
        }

        BotState& bot = bots[clientNum];
        const unsigned short held = static_cast<unsigned short>(playerState->weapon);
        if (held && !bot.swapWeapon && bot.yyFrames == 0)
        {
            bot.lastHeldWeapon = held;
        }

        unsigned short weapon = input.weapon ? input.weapon : held;
        if (!IsHeldWeapon(playerState, weapon))
        {
            weapon = held;
        }
        if (!IsHeldWeapon(playerState, weapon))
        {
            weapon = bot.lastHeldWeapon;
        }
        if (!IsHeldWeapon(playerState, weapon))
        {
            weapon = FirstHeldRealWeapon(playerState);
        }
        if (!IsHeldWeapon(playerState, weapon))
        {
            weapon = AnyHeldWeapon(playerState);
        }
        if (weapon != held && weapon != bot.lastAskedWeapon)
        {
            BotLog("hand client %d asks for %s, held %s", clientNum, BG_GetWeaponName(weapon), held ? BG_GetWeaponName(held) : "none");
        }
        bot.lastAskedWeapon = weapon;

        if (input.forward != 0 || input.right != 0)
        {
            ++perfMovingFrames;
            if ((playerState->pm_flags & PMF_SPRINTING) != 0)
            {
                ++perfSprintFrames;
            }
        }

        cmd->weapon = weapon;
        cmd->offHandIndex = input.offhandWeapon;

        signed char forward = input.forward;
        const int pmFlags = playerState->pm_flags;
        if ((pmFlags & PMF_SPRINTING) != 0 && (buttons & BUTTON_SPRINT) == 0 && forward > StanceLimit::sprintStopForward)
        {
            forward = StanceLimit::sprintStopForward;
        }
        cmd->forwardmove = forward;
        cmd->rightmove = input.right;

        cmd->meleeChargeYaw = input.meleeYaw;
        cmd->meleeChargeDist = static_cast<unsigned char>(input.meleeDist);

        KeepPlayerType(playerState, cmd);

        if (limited.isTraced)
        {
            TraceFrame(clientNum, input, buttons, forward, playerState, held, weapon);
        }
    }


    static int BotThink(client_t* client)
    {
        const int clientNum =
            static_cast<int>(client - svs->clients);
        if (clientNum < 0 || clientNum > clientLimit)
        {
            return 0;
        }

        BotState& bot = bots[clientNum];
        const BotInput& input = bot.input;
        if (!EntityOf(client))
        {
            return 0;
        }

        usercmd_t cmd;
        if (!input.isActive)
        {
            if (bot.deadSince == 0)
            {
                return 0;
            }
            const int now = ServerTimeMs();
            if (bot.skipCamTapFrames == 0 && now >= bot.skipCamNextTime)
            {
                bot.skipCamTapFrames = SkipCam::tapFrameCount;
                bot.skipCamNextTime = now + SkipCam::tapGapMs;
                if (bot.skipCamTaps == 0)
                {
                    BotLog("skipcam client %d taps use %d ms after dying", clientNum, now - bot.deadSince);
                }
                ++bot.skipCamTaps;
            }
            if (bot.skipCamTapFrames == 0)
            {
                return 0;
            }
            --bot.skipCamTapFrames;

            BotInput tap = input;
            tap.buttons = BUTTON_USE;
            tap.forward = 0;
            tap.right = 0;
            tap.weapon = 0;
            BuildUserCmd(clientNum, tap, &cmd);
            client->deltaMessage =
                client->netchan.outgoingSequence - 1;
            SV_ClientThink(client, &cmd);
            return 1;
        }

        BuildUserCmd(clientNum, input, &cmd);

        client->deltaMessage =
            client->netchan.outgoingSequence - 1;
        SV_ClientThink(client, &cmd);
        return 1;
    }


    static void ApplyIdentity(int clientNum, client_t* client)
    {
        gentity_t* entity = EntityOf(client);
        if (!entity)
        {
            return;
        }

        gclient_t* gclient = entity->client;
        if (!gclient)
        {
            return;
        }

        const bool isAlive = entity->health > 0
            && gclient->sess.sessionState == 0;

        if (isAlive)
        {
            bots[clientNum].hasSpawnedOnce = true;
        }

        const int sessionState = gclient->sess.sessionState;
        if (bots[clientNum].wasAlive && !isAlive && sessionState <= 1)
        {
            const int kills = gclient->sess.kills;
            if (kills < bots[clientNum].killsAtLastDeath)
            {
                bots[clientNum].killsAtLastDeath = 0;
            }
            if (kills > bots[clientNum].killsAtLastDeath)
            {
                bots[clientNum].deathsWithoutKill = 0;
            }
            else
            {
                ++bots[clientNum].deathsWithoutKill;
            }
            bots[clientNum].killsAtLastDeath = kills;

            int changePercent = ClassChange::percent;
            if (bots[clientNum].deathsWithoutKill >= ClassChange::losingDeaths)
            {
                changePercent = ClassChange::losingPercent;
            }
            bool hasNewLoadout = true;
            if (PersonalitySettingChanged(clientNum))
            {
                RollPersonality(clientNum);
            }
            else if (RollPercent(changePercent))
            {
                RerollLoadout(clientNum);
                bots[clientNum].deathsWithoutKill = 0;
            }
            else
            {
                hasNewLoadout = false;
            }
            if (hasNewLoadout && !bots[clientNum].spawnStage)
            {
                bots[clientNum].spawnStage = StageClass;
                bots[clientNum].stageCountdown = SpawnSteps::menuStepFrames;
            }
        }
        bots[clientNum].wasAlive = isAlive;

        const int team = gclient->sess.cs.team;
        const bool lostTeam = bots[clientNum].hasSpawnedOnce && !isAlive && IsTeamBased() && team != 1 && team != 2;
        if (bots[clientNum].spawnStage || (bots[clientNum].hasSpawnedOnce && !lostTeam))
        {
            bots[clientNum].unassignedFrames = 0;
        }
        else if (++bots[clientNum].unassignedFrames > (lostTeam ? SpawnSteps::lostTeamRetryFrames : SpawnSteps::unassignedRetryFrames))
        {
            if (lostTeam)
            {
                BotLog("reteam client %d sits on team %d in session state %d, menus again", clientNum, team, sessionState);
            }
            bots[clientNum].unassignedFrames = 0;
            bots[clientNum].spawnStage = StageTeam;
            bots[clientNum].stageCountdown = SpawnSteps::menuStepFrames;
        }
    }


    unsigned int NextRand()
    {
        if (!rngState)
        {
            rngState = static_cast<unsigned int>(Sys_Milliseconds()) | 1u;
        }

        unsigned int x = rngState;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        rngState = x;
        return x;
    }


    float Flrand(float low, float high)
    {
        return low + (static_cast<float>(NextRand() % 10001u) / 10000.0f) * (high - low);
    }


    int IrandMs(int low, int high)
    {
        if (high <= low)
        {
            return low;
        }
        return low + static_cast<int>(NextRand() % static_cast<unsigned int>(high - low + 1));
    }


    int JitterMs(int ms)
    {
        return IrandMs(ms * 7 / 10, ms * 13 / 10);
    }


    bool RollPercent(int percent)
    {
        return static_cast<int>(NextRand() % 100u) < percent;
    }


    static void UpdatePing(int clientNum, client_t* client)
    {
        int low = tuning.pingMin;
        int high = tuning.pingMax;
        if (high < low)
        {
            const int swap = low;
            low = high;
            high = swap;
        }

        BotState& bot = bots[clientNum];
        if (bot.pingBase <= 0)
        {
            bot.pingBase = IrandMs(low, high);
            if (RollPercent(Ping::outlierPercent))
            {
                bot.pingBase = high + IrandMs(Ping::outlierMin, Ping::outlierMax);
            }
            bot.ping = bot.pingBase;
            bot.pingNextTick = debugTick;
        }

        if (debugTick >= bot.pingNextTick)
        {
            bot.pingNextTick = debugTick + Ping::refreshMin
                + static_cast<int>(NextRand() % static_cast<unsigned int>(Ping::refreshSpan));

            if (RollPercent(Ping::wanderPercent))
            {
                bot.pingBase += (NextRand() & 1u) ? 1 : -1;
            }
            if (bot.pingBase < low)
            {
                bot.pingBase = low;
            }
            if (bot.pingBase > high + Ping::outlierMax)
            {
                bot.pingBase = high + Ping::outlierMax;
            }

            int shown = bot.pingBase + IrandMs(Ping::jitterMin, Ping::jitterMax);
            if (RollPercent(Ping::spikePercent))
            {
                shown += IrandMs(Ping::spikeMin, Ping::spikeMax);
            }

            if (shown < low)
            {
                shown = low;
            }
            if (shown > high + Ping::outlierMax + Ping::spikeMax)
            {
                shown = high + Ping::outlierMax + Ping::spikeMax;
            }
            bot.ping = shown;
        }

        client->ping = bot.ping;
    }


    int ChooseSkill()
    {
        const int configured = tuning.skill;
        if (configured >= 1 && configured <= skillCount)
        {
            return configured - 1;
        }

        const float u1 = (static_cast<float>(NextRand() % 10000u) + 1.0f) / 10001.0f;
        const float u2 = static_cast<float>(NextRand() % 10000u) / 10000.0f;
        const float normal = std::sqrt(-2.0f * std::log(u1)) * std::cos(6.2831853f * u2);
        int skill = static_cast<int>(3.5f + 1.75f * normal + 0.5f);
        if (skill < 1)
        {
            skill = 1;
        }
        if (skill > skillCount)
        {
            skill = skillCount;
        }
        return skill - 1;
    }


    bool IsSkillFixed()
    {
        const int configured = tuning.skill;
        return configured >= 1 && configured <= skillCount;
    }


    int SkillSetting()
    {
        return tuning.skill;
    }


    void RollSkill(int clientNum)
    {
        BotState& bot = bots[clientNum];
        bot.skillSettingSeen = SkillSetting();

        if (SkillSetting() == SkillRandom)
        {
            bot.skillIndex = static_cast<int>(NextRand() % static_cast<unsigned int>(skillCount));
            BotSkill& row = bot.skillRow;
            row.aimTime = Flrand(0.1f, 0.6f);
            row.reactionTime = IrandMs(100, 1000);
            row.noTraceLookTime = IrandMs(500, 4000);
            row.noTraceAdsTime = IrandMs(500, 2500);
            row.rememberTime = IrandMs(750, 7500);
            row.fov = Flrand(0.866f, 0.940f);
            row.distStart = Flrand(1000.0f, 10000.0f);
            row.distMax = row.distStart * 2.0f;
            row.aimOffsetTime = Flrand(0.0f, 1.5f);
            row.aimOffsetAmount = Flrand(0.0f, 4.0f);
            row.semiTime = Flrand(0.1f, 0.9f);
            row.strafeChance = IrandMs(0, 65);
            row.shootAfterMs = IrandMs(0, 1000);
        }
        else
        {
            bot.skillIndex = ChooseSkill();
            bot.skillRow = skills[bot.skillIndex];
        }
        bot.baseSkillIndex = bot.skillIndex;

        bot.reactionScale = Flrand(SkillAdapt::jitterMin, SkillAdapt::jitterMax);
        bot.aimTimeScale = Flrand(SkillAdapt::jitterMin, SkillAdapt::jitterMax);
        bot.aimErrorScale = Flrand(SkillAdapt::jitterMin, SkillAdapt::jitterMax);
        bot.skillRow.reactionTime = static_cast<int>(static_cast<float>(bot.skillRow.reactionTime) * bot.reactionScale);
        bot.skillRow.aimTime *= bot.aimTimeScale;

        bot.dropshotPercent = dropshotPercentBySkill[bot.skillIndex];
        bot.jumpshotPercent = jumpshotPercentBySkill[bot.skillIndex];
        BotLog("skill client %d rolled %d under bots_skill %d", clientNum, bot.skillIndex + 1, tuning.skill);
    }


    static int humanKills[clientLimit + 1] = {};
    static int humanDeaths[clientLimit + 1] = {};

    static void ReadHumanScore(int clientNum)
    {
        const gentity_t* entity = &g_entities[clientNum];
        const gclient_t* gclient = entity->client;
        if (!gclient)
        {
            humanKills[clientNum] = 0;
            humanDeaths[clientNum] = 0;
            return;
        }
        humanKills[clientNum] = gclient->sess.kills;
        humanDeaths[clientNum] = gclient->sess.deaths;
    }


    bool IsSkillAdaptive()
    {
        return tuning.skill == SkillAdaptive || tuning.skill == SkillAdaptiveHard;
    }


    static float HumanKd(int clientNum)
    {
        return (static_cast<float>(humanKills[clientNum]) + 1.0f) / (static_cast<float>(humanDeaths[clientNum]) + 1.0f);
    }


    static int AdaptiveSkillIndex(int baseIndex, int humanClient)
    {
        const float target = tuning.skill == SkillAdaptiveHard ? SkillAdapt::hardKdTarget : SkillAdapt::kdTarget;
        float pressure = (HumanKd(humanClient) - target) / target;
        if (pressure < -1.0f)
        {
            pressure = -1.0f;
        }
        if (pressure > 1.0f)
        {
            pressure = 1.0f;
        }
        int index = baseIndex + static_cast<int>(std::lround(pressure * static_cast<float>(SkillAdapt::shiftMax)));
        if (index < 0)
        {
            index = 0;
        }
        if (index >= skillCount)
        {
            index = skillCount - 1;
        }
        return index;
    }


    void ApplyFightSkill(int clientNum, int targetClient)
    {
        BotState& bot = bots[clientNum];
        int index = bot.baseSkillIndex;
        const bool againstHuman = targetClient >= 0 && targetClient <= clientLimit
            && ClientSlot(targetClient)->bIsTestClient == 0;
        if (IsSkillAdaptive() && againstHuman)
        {
            index = AdaptiveSkillIndex(bot.baseSkillIndex, targetClient);
        }
        if (index == bot.skillIndex || tuning.skill == SkillRandom)
        {
            return;
        }
        bot.skillIndex = index;
        bot.skillRow = skills[index];
        bot.skillRow.reactionTime = static_cast<int>(static_cast<float>(bot.skillRow.reactionTime) * bot.reactionScale);
        bot.skillRow.aimTime *= bot.aimTimeScale;
        bot.dropshotPercent = dropshotPercentBySkill[index];
        bot.jumpshotPercent = jumpshotPercentBySkill[index];
        if (againstHuman)
        {
            BotLog("skill client %d plays %d against client %d (base %d, their kd %.2f)", clientNum, index + 1,
                targetClient, bot.baseSkillIndex + 1, HumanKd(targetClient));
        }
        else
        {
            BotLog("skill client %d back to its own %d", clientNum, index + 1);
        }
    }


    static const char* const extraSettingNames[] = { "sv_bots_fill", "bots_debug", "bots_autogen" };

    static bool SaveSettingsFile()
    {
        char path[MAX_PATH * 2];
        if (!BotsPath("botsettings.txt", path, sizeof(path)))
        {
            return false;
        }
        FILE* file = nullptr;
        if (fopen_s(&file, path, "w") != 0 || !file)
        {
            BotPrint("bots: could not write %s\n", path);
            return false;
        }
        std::fprintf(file, "// bot settings: read once when the first match starts, and again with bots_settings 1;\n");
        std::fprintf(file, "// bots_settings 2 rewrites this file from the live values. one dvar a line: name value\n\n");
        for (const char* name : extraSettingNames)
        {
            int value = 0;
            if (TryReadDvarInt(name, value))
            {
                std::fprintf(file, "%s %d\n", name, value);
            }
        }
        std::fprintf(file, "\n");
        for (const TuningDvar& entry : tuningDvars)
        {
            if (std::strcmp(entry.name, "bots_settings") == 0)
            {
                continue;
            }
            const char* helpLine = entry.help;
            while (helpLine && *helpLine)
            {
                const char* lineEnd = std::strchr(helpLine, '\n');
                const int lineLength = lineEnd ? static_cast<int>(lineEnd - helpLine) : static_cast<int>(std::strlen(helpLine));
                std::fprintf(file, "// %.*s\n", lineLength, helpLine);
                helpLine = lineEnd ? lineEnd + 1 : nullptr;
            }
            std::fprintf(file, "// (default %d, %d to %d)\n%s %d\n\n", entry.defaultValue, entry.minValue,
                entry.maxValue, entry.name, ReadDvar(entry.dvar));
        }
        std::fclose(file);
        BotPrint("bots: wrote %s\n", path);
        BotLog("settings written to %s", path);
        return true;
    }


    static bool LoadSettingsFile(bool writeWhenMissing)
    {
        char path[MAX_PATH * 2];
        if (!BotsPath("botsettings.txt", path, sizeof(path)))
        {
            return false;
        }
        FILE* file = nullptr;
        if (fopen_s(&file, path, "r") != 0 || !file)
        {
            if (writeWhenMissing)
            {
                SaveSettingsFile();
            }
            return false;
        }
        char line[512];
        int applied = 0;
        int skipped = 0;
        while (std::fgets(line, sizeof(line), file))
        {
            char name[64] = {};
            int value = 0;
            if (line[0] == '/' || line[0] == '#' || sscanf_s(line, "%63s %d", name, static_cast<unsigned int>(sizeof(name)), &value) != 2)
            {
                continue;
            }
            if (std::strcmp(name, "bots_settings") == 0)
            {
                continue;
            }
            const bool isOurs = std::strncmp(name, "bots", 4) == 0 || std::strcmp(name, "sv_bots_fill") == 0;
            if (!isOurs || !TrySetDvarInt(name, value))
            {
                ++skipped;
                continue;
            }
            ++applied;
        }
        std::fclose(file);
        BotPrint("bots: %d settings loaded from %s, %d lines skipped\n", applied, path, skipped);
        BotLog("settings loaded %d from %s, %d skipped", applied, path, skipped);
        return true;
    }


    void SendMenuResponse(gentity_t* entity, const char* response, const char* menu)
    {
        Scr_AddString(response);
        Scr_AddString(menu);
        Scr_Notify(entity, SL_FindString("menuresponse"), 2);
    }


    static void AdvanceMenuStages()
    {
        const int numClients = BotMaxClients();
        for (int i = 0; i < numClients; ++i)
        {
            if (!bots[i].spawnStage)
            {
                continue;
            }

            client_t* client = ClientSlot(i);
            gentity_t* entity = EntityOf(client);

            if (client->state == 0
                || !client->bIsTestClient
                || !entity)
            {
                bots[i].spawnStage = StageNone;
                continue;
            }

            --bots[i].stageCountdown;
            if (bots[i].stageCountdown > 0)
            {
                continue;
            }

            if (bots[i].spawnStage == StageTeam)
            {
                if (CurrentGametype() == GametypeUnknown && bots[i].stageCountdown > -SpawnSteps::gametypeWaitFrames)
                {
                    --bots[i].stageCountdown;
                    continue;
                }

                const gclient_t* gclient = entity->client;
                const int team = gclient ? gclient->sess.cs.team : 0;
                if (IsTeamBased() && team != 1 && team != 2)
                {
                    BotLog("team client %d has none yet, asks for autoassign", i);
                    SendMenuResponse(entity, "autoassign", "team_marinesopfor");
                }
                bots[i].spawnStage = StageClass;
                bots[i].stageCountdown = SpawnSteps::menuStepFrames;
                continue;
            }

            if (TryWriteLoadout(i, bots[i].loadout))
            {
                SendMenuResponse(entity, BuildClassResponse(i), "class");
            }
            bots[i].spawnStage = StageNone;
        }
    }


    static bool IsAnyHumanFrozen(int numClients)
    {
        for (int i = 0; i < numClients && i <= clientLimit; ++i)
        {
            const client_t* client = ClientSlot(i);
            if (client->state == 0 || client->bIsTestClient)
            {
                continue;
            }
            const gentity_t* entity = &g_entities[i];
            const gclient_t* gclient = entity->client;
            if (!gclient || gclient->sess.sessionState != 0)
            {
                continue;
            }
            if (gclient->bFrozen != 0)
            {
                return true;
            }
        }
        return false;
    }


    static void ForgetRoutes()
    {
        for (int i = 0; i <= clientLimit; ++i)
        {
            DropPath(bots[i]);
        }
        ClearRouteHeat();
    }


    static void Reconcile()
    {
        if (sv.state != 2)
        {
            activeMap[0] = '\0';
            framesSinceSpawn = 0;
            return;
        }

        RefreshTuning();
        if (!settingsTried)
        {
            settingsTried = true;
            LoadSettingsFile(true);
            RefreshTuning();
        }
        if (tuning.settings == 1)
        {
            LoadSettingsFile(true);
            TrySetDvarInt("bots_settings", 0);
            RefreshTuning();
        }
        else if (tuning.settings == 2)
        {
            SaveSettingsFile();
            TrySetDvarInt("bots_settings", 0);
            RefreshTuning();
        }
        AdvanceMenuStages();

        const bool freeze = tuning.freeze != 0;
        debugOn = ReadDvar(debugDvar) != 0;
        ++debugTick;
        pathBuiltThisFrame = false;

        const char* mapName = sv_mapname.String();
        if (mapName && std::strcmp(mapName, activeMap) != 0)
        {
            _snprintf_s(activeMap, sizeof(activeMap), _TRUNCATE, "%s", mapName);
            if (botLogFile)
            {
                std::fclose(botLogFile);
                botLogFile = nullptr;
            }
            if (traceLogFile)
            {
                std::fclose(traceLogFile);
                traceLogFile = nullptr;
            }
            hasLogOpenTime = false;
            navgen::CancelAnnotation();

            const bool generated = navgen::TryLoadFile(mapName);
            const bool loaded = generated || waypoints::Load(mapName);
            annotateCountdown = 0;
            if (generated && !navgen::TryLoadAnnotations(mapName))
            {
                annotateCountdown = annotateDelayFrames;
            }
            staleRegenCountdown = 0;
            if (generated && navgen::IsLoadedStale())
            {
                staleRegenCountdown = staleRegenFrames;
                autoGenReason = "stale file, regenerated on load";
            }
            else if (!generated && ReadDvar(autogenDvar))
            {
                staleRegenCountdown = staleRegenFrames;
                autoGenReason = "bots_autogen: no file for this map";
            }
            burstFrames = SpawnSteps::burstFrameCount;
            nextOrdinal = 0;
            matchStartTick = debugTick;
            ForgetRoutes();
            ForgetObjectives();
            ForgetMapInfo();
            ForgetHazards();
            ResetOpening();
            ForgetTeamKnowledge();
            ForgetGunfire();
            for (int i = 0; i <= clientLimit; ++i)
            {
                bots[i].ping = 0;
                bots[i].ordinal = 0;
                bots[i].hasSpawnedOnce = false;
            }
            BotPrint("bots: %s waypoints for %s\n",
                loaded ? (generated ? "generated" : "baked") : "no", activeMap);

            BotLog("map %s (%s waypoints, %d nodes) build %s %s", activeMap,
                loaded ? (generated ? "generated" : "baked") : "no", waypoints::Count(),
                __DATE__, __TIME__);
            if (staleRegenCountdown > 0)
            {
                BotLog("map %s queues a waypoint build: %s", activeMap, autoGenReason);
            }
        }

        navgen::ApplyQueuedEdits(activeMap);
        navgen::RunGenQueue(activeMap);

        const int generateValue = ReadDvar(generateDvar);
        if (generateValue && !lastGenerateValue && *activeMap)
        {
            navgen::Generate(activeMap, "bots_generatenodes");
            ForgetRoutes();
            ForgetObjectives();
            ForgetMapInfo();
            ForgetHazards();
            staleRegenCountdown = 0;
            annotateCountdown = 0;
            BotLog("map %s generated waypoints (bots_generatenodes), %d nodes now in use", activeMap, waypoints::Count());
        }
        lastGenerateValue = generateValue;

        const bool wantsBots = desiredBots > 0 || ReadDvar(fillDvar) > 0;
        const bool isBuildPending = staleRegenCountdown > 0 && *activeMap
            && (generateValue || (ReadDvar(autogenDvar) && wantsBots));
        if (isBuildPending && !navgen::IsGenQueueActive())
        {
            --staleRegenCountdown;
            if (staleRegenCountdown == 0)
            {
                navgen::Generate(activeMap, autoGenReason);
                ForgetRoutes();
                ForgetObjectives();
                ForgetMapInfo();
                ForgetHazards();
                annotateCountdown = 0;
                BotLog("map %s generated waypoints (%s), %d nodes now in use", activeMap, autoGenReason, waypoints::Count());
            }
        }

        navgen::RefreshSightBlockers(activeMap);
        navgen::RefreshWalls(activeMap);

        if (annotateCountdown > 0 && *activeMap && !navgen::IsGenQueueActive())
        {
            --annotateCountdown;
            if (annotateCountdown == 0)
            {
                navgen::StartAnnotation(activeMap);
                BotLog("map %s annotating its waypoints a slice at a time", activeMap);
            }
        }
        navgen::StepAnnotation(activeMap);

        RefreshObjectives();
        RefreshMapInfo();
        ScanHazards();

        int target = desiredBots;
        const bool isGenerating = navgen::IsGenQueueActive() || isBuildPending;
        if (isGenerating)
        {
            target = 0;
        }
        const int numClients = BotMaxClients();

        const auto thinkStart = std::chrono::steady_clock::now();
        int botCount = 0;
        int humanCount = 0;
        int lastBot = -1;
        int leaver = -1;
        int botSlots[clientLimit + 1] = {};
        const int now = ServerTimeMs();

        bool isOpeningHeld = false;
        if (debugTick - matchStartTick < OpeningRoute::holdFrames)
        {
            isOpeningHeld = IsAnyHumanFrozen(numClients);
        }
        if (isOpeningHeld != wasOpeningHeld)
        {
            wasOpeningHeld = isOpeningHeld;
            if (isOpeningHeld)
            {
                BotLog("opening: bots held, a player is still frozen");
            }
            else
            {
                BotLog("opening: bots released, no player is frozen");
            }
        }
        const bool driveFrozen = freeze || isOpeningHeld;
        int tracedCount = 0;
        if (IsOpening(now))
        {
            waypoints::SetClimbCostScale(OpeningRoute::climbCostScale);
        }
        else
        {
            waypoints::SetClimbCostScale(1.0f);
        }

        static constexpr int clientDropped = 1;
        static constexpr int clientConnected = 2;
        bool hasReentered = false;
        for (int i = 0; i < numClients; ++i)
        {
            const client_t* client = ClientSlot(i);
            if (client->state == 0)
            {
                bots[i] = BotState{};
                continue;
            }
            if (client->bIsTestClient)
            {
                botSlots[botCount] = i;
                ++botCount;
                lastBot = i;
                if (leaver < 0 && bots[i].leaveAtTime != 0 && now >= bots[i].leaveAtTime)
                {
                    leaver = i;
                }

                bots[i].isTraced = debugOn && tuning.trace != 0 && tracedCount < tracedBots;
                if (bots[i].isTraced)
                {
                    ++tracedCount;
                }
                if (client->state == clientConnected)
                {
                    if (!hasReentered)
                    {
                        hasReentered = true;
                        static_cast<BotLife&>(bots[i]) = BotLife{};
                        const bool hadUnsent = ReenterTestClient(ClientSlot(i));
                        bots[i].spawnStage = StageTeam;
                        bots[i].stageCountdown = SpawnSteps::menuStepFrames;
                        BotLog("reenter client %d after a map load, state %d%s", i, client->state,
                            hadUnsent ? ", had a message half sent" : "");
                        if (client->state == clientDropped)
                        {
                            ClientSlot(i)->state = CS_FREE;
                        }
                    }
                    continue;
                }
                UpdatePing(i, ClientSlot(i));
                ApplyIdentity(i, ClientSlot(i));
                DriveBot(i, driveFrozen);
            }
            else
            {
                ++humanCount;
                ReadHumanScore(i);
            }
        }

        const int nextSlot = NextTestClientSlot();
        const bool hasFreeSlot = nextSlot >= 0;

        const int fill = isGenerating ? 0 : ReadDvar(fillDvar);
        const int peopleCount = humanCount;
        if (fill > 0 && fill - peopleCount > target)
        {
            target = fill - peopleCount;
        }
        const int seatCap = numClients - tuning.reserve - peopleCount;
        if (target > seatCap)
        {
            if ((debugTick % 200) == 0 && seatCap >= 0)
            {
                BotLog("fill capped at %d bots: %d people and %d seat(s) kept open (bots_reserve)", seatCap, peopleCount, tuning.reserve);
            }
            target = seatCap;
        }
        if (target < 0)
        {
            target = 0;
        }

        {
            const float thinkMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - thinkStart).count();
            perfThinkMsSum += thinkMs;
            if (thinkMs > perfThinkMsMax)
            {
                perfThinkMsMax = thinkMs;
            }
            perfTraces += sightLineCalls;
            perfPaths += pathFinds;
            sightLineCalls = 0;
            pathFinds = 0;
            ++perfFrames;
            if (perfFrames >= perfLogFrames)
            {
                BotLog("perf %d bots think avg %.2f ms max %.2f ms a frame, %.1f traces and %.2f routes a frame, sprinting %d%% of the moving frames", botCount,
                    perfThinkMsSum / static_cast<float>(perfFrames), perfThinkMsMax,
                    static_cast<float>(perfTraces) / static_cast<float>(perfFrames),
                    static_cast<float>(perfPaths) / static_cast<float>(perfFrames),
                    perfMovingFrames > 0 ? perfSprintFrames * 100 / perfMovingFrames : 0);
                perfThinkMsSum = 0.0f;
                perfThinkMsMax = 0.0f;
                perfFrames = 0;
                perfTraces = 0;
                perfPaths = 0;
                perfMovingFrames = 0;
                perfSprintFrames = 0;
            }
        }

        if (botCount > target)
        {
            if (lastBot >= 0)
            {
                DropBot(botSlots[NextRand() % static_cast<unsigned int>(botCount)]);
            }
            return;
        }

        if (leaver >= 0 && !isGenerating)
        {
            BotLog("leave client %d goes on its own", leaver);
            bots[leaver].leaveAtTime = 0;
            DropBot(leaver);
            return;
        }

        if (botCount >= target)
        {
            return;
        }

        if (burstFrames > 0)
        {
            --burstFrames;
        }

        ++framesSinceSpawn;
        if (framesSinceSpawn < (burstFrames > 0 ? 1 : joinGapFrames))
        {
            return;
        }
        framesSinceSpawn = 0;
        joinGapFrames = IrandMs(SpawnSteps::frameGap / 2, SpawnSteps::frameGap * 2);

        if (!hasFreeSlot)
        {
            return;
        }

        const int ordinal = nextOrdinal++;

        Identity identity = {};
        {
            const char* taken[clientLimit + 1] = {};
            int takenCount = 0;
            for (int i = 0; i < numClients && takenCount < clientLimit + 1; ++i)
            {
                const client_t* client = ClientSlot(i);
                if (client->state != 0
                    && client->bIsTestClient
                    && bots[i].identity.name)
                {
                    taken[takenCount++] = bots[i].identity.name;
                }
            }
            identity = RollIdentity(taken, takenCount);
        }
        gentity_t* entity = AddNamedTestClient(identity.name);
        if (!entity)
        {
            return;
        }

        const int clientNum =
            static_cast<int>(entity - g_entities);
        if (clientNum >= 0 && clientNum < numClients)
        {
            bots[clientNum] = BotState{};
            bots[clientNum].spawnStage = StageTeam;
            bots[clientNum].stageCountdown = SpawnSteps::menuStepFrames;
            bots[clientNum].ordinal = ordinal;
            bots[clientNum].identity = identity;

            if (clientNum != nextSlot)
            {
                BotLog("fill wanted slot %d for the new bot, the engine seated it in %d", nextSlot, clientNum);
            }
            RollSkill(clientNum);
            RollPersonality(clientNum);
            if (RollPercent(tuning.churn))
            {
                bots[clientNum].leaveAtTime = ServerTimeMs() + IrandMs(LeaveMatch::minMs, LeaveMatch::maxMs);
            }

            BotLog("join client %d ordinal %d name %s skill %d %s%s", clientNum, ordinal,
                identity.name, bots[clientNum].skillIndex + 1,
                ArchetypeName(bots[clientNum].personality.archetype),
                bots[clientNum].personality.isQuickscoper ? " quickscoper" : "");
        }
    }


    void OnPlayerDie(const gentity_t* self, const gentity_t* attacker, int weapon)
    {
        const int victim = self->s.number;
        if (!self->client || victim > clientLimit)
        {
            return;
        }
        const int killer = attacker && attacker->client ? attacker->s.number : -1;
        NoteKill(victim, killer, weapon);
    }

    void RunFrame()
    {
        Reconcile();
    }

    bool Think(client_t* client)
    {
        return BotThink(client) != 0;
    }


    int DesiredBotCount()
    {
        return desiredBots;
    }


    void SetDesiredBotCount(int count)
    {
        desiredBots = count;
    }


    int DesiredFillCount()
    {
        return ReadDvar(fillDvar);
    }


    void Install(const int maxPlayers)
    {
        LoadIdentities();
        fillDvar = BotRegisterInt(
            "sv_bots_fill", 0, 0, maxPlayers,
            "players to keep in the lobby and the match in total, bots making up the difference (bots_reserve keeps seats open for joiners); 0 off, and addbot wins where it asks for more");
        debugDvar = BotRegisterInt(
            "bots_debug", 0, 0, 1,
            "0 off; 1 prints a breadcrumb through the bot AI pass, to find where a hang is");
        generateDvar = BotRegisterInt(
            "bots_generatenodes", 0, 0, 1,
            "0 idle; 1 builds and saves a waypoint graph for the running map, then set it back to 0 to re-arm");
        autogenDvar = BotRegisterInt(
            "bots_autogen", 1, 0, 1,
            "0 off; 1 generates the waypoint graph when bots are wanted on a map with no file or a stale one (kept in botsettings.txt)");
        RegisterTuning();
        RefreshTuning();
        {
            char settingsPath[MAX_PATH * 2];
            if (BotsPath("botsettings.txt", settingsPath, sizeof(settingsPath)))
            {
                settingsTried = true;
                LoadSettingsFile(true);
                RefreshTuning();
            }
        }
        navgen::RegisterCommands();
    }
}
