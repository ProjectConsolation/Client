// The dvars that nothing here reads, so that menus, scripts, configs and the console find them.

#include "com_base.h"
#include "com_dvar_rest.h"

#include <cfloat>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace qos
{

struct RestDvar
{
    const char *name;
    base::DvarType type;
    base::DvarValue reset;
    float floatMin, floatMax;
    int32_t intMin, intMax;
    uint32_t flags;
    uint16_t configFlags;
    const char *description;
};

static const RestDvar s_restDvars[] = {
#define REST_BOOL(name, value, flags, flags2, description) \
    { name, base::DvarType::Bool, { value }, 0, 0, 0, 0, flags, flags2, description },
#define REST_INT(name, value, low, high, flags, flags2, description) \
    { name, base::DvarType::Int, { false, value }, 0, 0, low, high, flags, flags2, description },
#define REST_FLOAT(name, value, low, high, flags, flags2, description) \
    { name, base::DvarType::Float, { false, 0, { value } }, low, high, 0, 0, flags, flags2, description },
#define REST_COLOR(name, r, g, b, a, flags, flags2, description) \
    { name, base::DvarType::Color, { false, 0, { r, g, b, a } }, 0, 1, 0, 0, flags, flags2, description },
#define REST_STRING(name, value, flags, flags2, description) \
    { name, base::DvarType::String, { false, 0, {}, value }, 0, 0, 0, 0, flags, flags2, description },
#define REST_VEC4(name, x, y, z, w, flags, flags2, description) \
    { name, base::DvarType::Vec4, { false, 0, { x, y, z, w } }, 0, 1, 0, 0, flags, flags2, description },
#define REST_ENUM(name, names, flags, flags2, description) \
    { name, base::DvarType::Enum, { false, 0, {}, names }, 0, 0, 0, 0, flags, flags2, description },
// The dvars that nothing in SUQOS reads: most are read nowhere in the DLL either. Menus, scripts, configs and the console find
// them here. Made from the DLL by a script. A part that is written takes its lines with it.

// CL_InitOnceForAllClients, 0x10320BE0
REST_INT("playlist", 0, 0, INT32_MAX, 0x0, 0, "The playlist number")
REST_BOOL("onlinegameandhost", false, 0x0, 0, "true only if this is an xbox live game AND we're the host, otherwise false")
REST_BOOL("onlineunrankedgameandhost", false, 0x0, 0, "true only if this is an xbox live RANKED game AND we're the host, otherwise false")
REST_BOOL("cl_freezeDemo", false, 0x0, 0, "cl_freezeDemo is used to lock a demo in place for single frame advances")
REST_INT("cl_avidemo", 0, 0, INT32_MAX, 0x0, 0, "AVI demo frames per second")
REST_BOOL("cl_forceavidemo", false, 0x0, 0, "Record AVI demo even if client is not active")
REST_FLOAT("cl_yawspeed_ads", 20.0f, -FLT_MAX, FLT_MAX, 0x0, 0, "Max ads yaw speed in degrees for game pad and keyboard")
REST_FLOAT("cl_pitchspeed_ads", 5.0f, -FLT_MAX, FLT_MAX, 0x0, 0, "Max ads pitch speed in degrees for game pad")
REST_STRING("cl_menu_skin", "default", 0x0, 0, "Used by script to set a skin for the menus (mainly for what team the player is on).")
REST_STRING("cl_objective_text", "No objective", 0x0, 0, "Used to communicate with the menus what the objective for the game mode is")
REST_BOOL("r_inGameVideo", true, 0x0, 0, "Allow in game cinematics")
REST_INT("cl_serverStatusResendTime", 750, 0, 3600, 0x0, 0, "Time in milliseconds to resend a server status message")
REST_FLOAT("input_coverViewSensitivity", 1.0f, 0.0001f, 5.0f, 0x1, 0, "View Sensitivity")
REST_BOOL("input_autoAim", true, 0x0, 0, "Turn on auto aim for consoles")
REST_BOOL("aim_autoaim_enabled", true, 0x0, 0, "Turn on auto aim")
REST_STRING("cl_motdString", "", 0x40, 0, "Message of the day")
REST_STRING("nextdemo", "", 0x0, 0, "The next demo to play")
REST_STRING("motd", "", 0x0, 0, "Message of the day")
REST_FLOAT("vehDriverViewHeightMin", -15.0f, -80.0f, 80.0f, 0x0, 0, "Min orbit altitude for driver's view")
REST_BOOL("massive_enabled", true, 0x10, 0, "Turns Massive Advert system on/off")

// G_RegisterDvars, 0x101AB200
REST_STRING("sv_mapname", "", 0x44, 0, "The current map name")
REST_BOOL("g_logSync", false, 0x0, 0, "Enable synchronous logging")
REST_BOOL("g_debugDamage", false, 0x80, 0, "Show debug information for damage")
REST_INT("g_debugBullets", 0, -3, 6, 0x80, 0, "Show debug information for bullets")
REST_BOOL("g_eyePosFromTagEye", true, 0x80, 0, "For player view pos/dir, use tag_eye rather than tag_camera")
REST_INT("g_voiceChatTalkingDuration", 500, 0, 10000, 0x0, 0, "Time after the last talk packet was received that the player is considered by the\nserver to still be talking in milliseconds")
REST_STRING("g_ScoresBanner_Allies", "mpflag_american", 0x100, 0, "Shader name for the allied scores banner")
REST_STRING("g_ScoresBanner_Axis", "mpflag_german", 0x100, 0, "Shader name for the axis scores banner")
REST_STRING("g_ScoresBanner_None", "mpflag_none", 0x100, 0, "Shader name for the scores of players with no team")
REST_STRING("g_ScoresBanner_Spectators", "mpflag_spectator", 0x100, 0, "Shader name for the scores of players who are spectators")
REST_INT("g_ScoresPing_MaxBars", 4, 1, 10, 0x100, 0, "Number of bars to show in ping graph")
REST_INT("g_ScoresPing_Interval", 50, 1, 500, 0x100, 0, "Number of milliseconds each bar represents")
REST_COLOR("g_ScoresPing_HighColor", 1.0f, 0.0f, 0.0f, 1.0f, 0x100, 0, "Color for high ping")
REST_COLOR("g_ScoresPing_MedColor", 1.0f, 1.0f, 0.0f, 1.0f, 0x100, 0, "Color for medium ping")
REST_COLOR("g_ScoresPing_LowColor", 0.0f, 1.0f, 0.0f, 1.0f, 0x100, 0, "Color for low ping")
REST_COLOR("g_ScoresColor_Allies", 0.15f, 0.15f, 0.15f, 1.0f, 0x100, 0, "Player team color on scoreboard")
REST_COLOR("g_ScoresColor_Axis", 0.15f, 0.15f, 0.15f, 1.0f, 0x100, 0, "Enemy team color on scoreboard")
REST_COLOR("g_ScoresColor_Spectator", 0.15f, 0.15f, 0.15f, 1.0f, 0x100, 0, "Spectator team color on scoreboard")
REST_COLOR("g_ScoresColor_Free", 0.15f, 0.15f, 0.15f, 1.0f, 0x100, 0, "Free Team color on scoreboard")
REST_COLOR("g_ScoresColorOdd_Allies", 0.5f, 0.5f, 0.5f, 1.0f, 0x100, 0, "Player team color on scoreboard")
REST_COLOR("g_ScoresColorOdd_Axis", 0.5f, 0.5f, 0.5f, 1.0f, 0x100, 0, "Enemy team color on scoreboard")
REST_COLOR("g_ScoresColorOdd_Spectator", 0.5f, 0.5f, 0.5f, 1.0f, 0x100, 0, "Spectator team color on scoreboard")
REST_COLOR("g_ScoresColorOdd_Free", 0.5f, 0.5f, 0.5f, 1.0f, 0x100, 0, "Free Team color on scoreboard")
REST_STRING("g_TeamName_Allies", "GAME_ALLIES", 0x100, 0, "Allied team name")
REST_STRING("g_TeamName_Axis", "GAME_AXIS", 0x100, 0, "Axis team name")
REST_STRING("g_TeamIcon_Allies", "hudicon_mi6", 0x100, 0, "Allied team icon")
REST_STRING("g_TeamIcon_Axis", "hudicon_enemy_a", 0x100, 0, "Axis team icon")
REST_BOOL("g_no_script_spam", false, 0x0, 0, "Turn off script debugging info")
REST_BOOL("g_debugLocDamage", false, 0x80, 0, "Turn on debugging information for locational damage")
REST_BOOL("melee_debug", false, 0x80, 0, "Turn on debug lines for melee traces")
REST_BOOL("radius_damage_debug", false, 0x80, 0, "Turn on debug lines for radius damage traces")
REST_INT("g_drawEntBBoxes", 0, 0, 4, 0x80, 0, "Draw entity bounding boxes")
REST_BOOL("g_playerShadow", true, 0x80, 0, "Use a PLAYER_SHADOW entity for the player's shadow")
REST_INT("g_mantleBlockTimeBuffer", 500, 0, 60000, 0x80, 0, "Time that the client think is delayed after mantling")
REST_STRING("g_roundEndReason", "", 0x8, 0, "Which reason string to display on round end summary")

// Party_Init, 0x103255F0
REST_INT("party_minplayers", 2, 1, 12, 0x0, 0, "Minimum number of players in a party")
REST_INT("party_maxplayers", 12, 1, 12, 0x0, 0, "Maximum number of players in a party")
REST_INT("party_gameStartTimerLength", 10, 0, 99999, 0x0, 0, "Time in seconds before a game start once enough party members are ready")
REST_INT("party_pregameStartTimerLength", 5, 0, 99999, 0x0, 0, "Time in seconds before showing and starting the game start timer")
REST_BOOL("party_timerVisible", false, 0x0, 0, "party timer is visible in UI")
REST_INT("party_timer", 0, 0, 99999, 0x0, 0, "Time until game begins in seconds, for UI display")
REST_BOOL("party_vetoButtonVisible", false, 0x0, 0, "The party veto button is visible in the UI")
REST_STRING("party_vetoStatus", "", 0x0, 0, "Veto progress (localized )")
REST_BOOL("party_vetoPassed", false, 0x0, 0, "Did the veto pass?")
REST_FLOAT("party_vetoPercentRequired", 0.501f, 0.0f, 1.0f, 0x0, 0, "The fraction of the waiting players who need to veto for a map to be skipped")
REST_INT("party_vetoDelayTime", 4, 0, INT32_MAX, 0x0, 0, "Delay time in seconds for a successful map vote to execute")
REST_BOOL("party_connectToOthers", true, 0x0, 0, "If false, we will just start our own lobby rather than connect to another lobby, even if others exist")
REST_BOOL("party_debug", false, 0x0, 0, "Debug party functionality")
REST_BOOL("party_host", false, 0x40, 0, "True if we are the host of the party")
REST_BOOL("party_editingsettings", false, 0x0, 0, "True if the host is editing game settings")
REST_STRING("party_gametype", "", 0x40, 0, "Current gametype")
REST_STRING("party_gamesize", "", 0x40, 0, "Current maximum game size")
REST_STRING("party_mapname", "", 0x40, 0, "Current map name")
REST_STRING("party_lobbyPlayerCount", "", 0x40, 0, "Number of players currently in the party/lobby in lobby format (x/y players)")
REST_STRING("party_partyPlayerCount", "", 0x40, 0, "Number of players currently in the party/lobby in party format (x players in y's party)")
REST_STRING("party_hostname", "", 0x40, 0, "The name of the host player")
REST_STRING("party_mappacks", "", 0x40, 0, "The string for the current combination of map packs in use")
REST_BOOL("party_teambased", true, 0x0, 0, "True if the current playlist is team based")
REST_INT("party_matchedPlayerCount", 4, 0, 12, 0x0, 0, "Number of matched players before revealing their true names")
REST_BOOL("party_autoteams", true, 0x80, 0, "Enables/Disables auto team functionality")
REST_INT("party_maxTeamDiff", 1, -1, 6, 0x0, 0, "Maximum difference allowed between teams before starting a match")
REST_INT("party_minLobbyTime", 45, 0, 2147483, 0x0, 0, "Minimum time (in seconds) for a lobby to be open before auto starting a match")
REST_INT("party_connectTimeout", 6000, 0, INT32_MAX, 0x0, 0, "Connect timeout")
REST_BOOL("party_playervisible", false, 0x40, 0, "Whether selected player in party is showing true info or not.  Only valid when used with party feeders.")
REST_BOOL("party_iamhost", false, 0x40, 0, "True if selected player is you and if you are the host.  Only valid when used with party feeders.")
REST_INT("party_firstSubpartyIndex", 0, 0, 12, 0x0, 0, "Determines sort order and coloring of parties in lobbies.  Randomly set by code.  Dvar provided for debugging.")

// Live_Init, 0x1024D860
REST_BOOL("xblive_loggedin", false, 0x0, 0, "User is logged into xbox live")
REST_BOOL("xenon_voiceDegrade", false, 0x0, 0, "Degrade voice quality")
REST_BOOL("xblive_changingProfile", false, 0x0, 0, "true when we are in the process of changing profiles during a load sequence")
REST_BOOL("session_nonblocking", true, 0x0, 0, "Experimental non-blocking Session code")
REST_BOOL("xblive_showmarketplace", false, 0x0, 0, "true if the player doesn't have all the map packs")
REST_BOOL("xblive_hostingprivateparty", false, 0x0, 0, "true only if we're hosting a party")
REST_BOOL("xblive_privatepartyclient", false, 0x0, 0, "true only if we're in a party and not the host")
REST_INT("xblive_mappacks", 0, 0, 2, 0x0, 0, "0 = original maps only, 1 = new maps only, 2 = both original and new")
REST_BOOL("party_simulateLongQoS", false, 0x0, 0, "simulate a real QoS which takes around 30 seconds")
REST_STRING("clanName", "", 0x0, 0, "Your clan abbreviation")

// 0x10166E30
REST_BOOL("vehDebugServer", false, 0x80, 0, "Turn on debug information for vehicles")
REST_FLOAT("vehTestHorsepower", 200.0f, 0.0f, FLT_MAX, 0x80, 0, "")
REST_FLOAT("vehTestMaxMPH", 40.0f, 0.0f, FLT_MAX, 0x80, 0, "")
REST_FLOAT("vehTestWeight", 5200.0f, 0.0f, FLT_MAX, 0x80, 0, "lbs")
REST_FLOAT("vehTextureScrollScale", 0.0f, 0.0f, FLT_MAX, 0x80, 0, "Scale vehicle texture scroll scale by this amount (debug only)")

// 0x10170ED0
REST_FLOAT("vehHelicopterDecelerationFwd", 0.5f, 0.0f, FLT_MAX, 0x80, 0, "Set the deceleration of the player helicopter (as a fraction of acceleration) in the direction the chopper is facing.  So 1.0 makes it equal to the acceleration.")
REST_FLOAT("vehHelicopterDecelerationSide", 1.0f, 0.0f, FLT_MAX, 0x80, 0, "Set the side-to-side deceleration of the player helicopter (as a fraction of acceleration).  So 1.0 makes it equal to the acceleration.")
REST_BOOL("vehHelicopterHeadSwayDontSwayTheTurret", true, 0x0, 0, "If set, the turret will not fire through the crosshairs, but straight ahead of the vehicle, when the player is not freelooking.")
REST_FLOAT("vehHelicopterHoverSpeedThreshold", 400.0f, 0.01f, FLT_MAX, 0x80, 0, "The speed below which the player helicopter begins to jitter the tilt, for hovering")
REST_BOOL("vehHelicopterInvertUpDown", false, 0x80, 0, "Invert the altitude control on the player helicopter.")
REST_FLOAT("vehHelicopterJitterJerkyness", 0.3f, 0.0001f, FLT_MAX, 0x0, 0, "Specifies how jerky the tilt jitter should be")
REST_FLOAT("vehHelicopterLookaheadTime", 1.0f, 0.01f, FLT_MAX, 0x80, 0, "How far ahead (in seconds) the player helicopter looks ahead, to avoid hard collisions.  (Like driving down the highway, you should keep 2 seconds distance between you and the vehicle in front of you)")
REST_FLOAT("vehHelicopterMaxAccel", 45.0f, 0.01f, FLT_MAX, 0x80, 0, "Maximum horizontal acceleration of the player helicopter (in MPH per second)")
REST_FLOAT("vehHelicopterMaxAccelVertical", 30.0f, 0.01f, FLT_MAX, 0x80, 0, "Maximum vertical acceleration of the player helicopter (in MPH per second)")
REST_FLOAT("vehHelicopterMaxPitch", 35.0f, 0.01f, FLT_MAX, 0x80, 0, "Maximum pitch of the player helicopter")
REST_FLOAT("vehHelicopterMaxRoll", 35.0f, 0.01f, FLT_MAX, 0x80, 0, "Maximum roll of the player helicopter")
REST_FLOAT("vehHelicopterMaxSpeed", 150.0f, 0.01f, FLT_MAX, 0x80, 0, "Maximum horizontal speed of the player helicopter (in MPH)")
REST_FLOAT("vehHelicopterMaxSpeedVertical", 65.0f, 0.01f, FLT_MAX, 0x80, 0, "Maximum vertical speed of the player helicopter (in MPH)")
REST_FLOAT("vehHelicopterMaxYawAccel", 90.0f, 0.01f, FLT_MAX, 0x80, 0, "Maximum yaw acceleration of the player helicopter")
REST_FLOAT("vehHelicopterMaxYawRate", 120.0f, 0.01f, FLT_MAX, 0x80, 0, "Maximum yaw speed of the player helicopter")
REST_FLOAT("vehHelicopterRightStickDeadzone", 0.3f, 0.01f, 1.0f, 0x80, 0, "Dead-zone for the axes of the right thumbstick.  This helps to better control the two axes separately.")
REST_BOOL("vehHelicopterScaleMovement", true, 0x80, 0, "Scales down the smaller of the left stick axes.")
REST_BOOL("vehHelicopterSoftCollisions", false, 0x80, 0, "Player helicopters have soft collisions (slow down before they collide).")
REST_FLOAT("vehHelicopterStrafeDeadzone", 0.3f, 0.01f, 1.0f, 0x80, 0, "Dead-zone so that you can fly straight forward easily without accidentally strafing (and thus rolling).")
REST_FLOAT("vehHelicopterTiltFromAcceleration", 2.0f, 0.01f, FLT_MAX, 0x80, 0, "The amount of tilt caused by acceleration")
REST_FLOAT("vehHelicopterTiltFromControllerAxes", 0.0f, 0.0f, FLT_MAX, 0x80, 0, "The amount of tilt caused by the desired velocity (i.e., the amount of controller stick deflection)")
REST_FLOAT("vehHelicopterTiltFromDeceleration", 2.0f, 0.0f, FLT_MAX, 0x80, 0, "The amount of tilt caused by deceleration")
REST_FLOAT("vehHelicopterTiltFromFwdAndYaw", 0.0f, 0.0f, FLT_MAX, 0x80, 0, "The amount of roll caused by yawing while moving forward.")
REST_FLOAT("vehHelicopterTiltFromFwdAndYaw_VelAtMaxTilt", 1.0f, 0.0f, FLT_MAX, 0x80, 0, "The forward speed (as a fraction of top speed) at which the tilt due to yaw reaches is maximum value.")
REST_FLOAT("vehHelicopterTiltFromVelocity", 1.0f, 0.0f, FLT_MAX, 0x80, 0, "The amount of tilt caused by the current velocity")
REST_FLOAT("vehHelicopterTiltMomentum", 0.4f, 0.0001f, FLT_MAX, 0x80, 0, "The amount of rotational momentum the helicopter has with regards to tilting.")
REST_FLOAT("vehHelicopterTiltSpeed", 1.2f, 0.01f, FLT_MAX, 0x80, 0, "The rate at which the player helicopter's tilt responds")
REST_FLOAT("vehHelicopterYawOnLeftStick", 5.0f, 0.0f, FLT_MAX, 0x80, 0, "The yaw speed created by the left stick when pushing the stick diagonally (e.g., moving forward and strafing slightly).")

// 0x10171A70

// 0x10175230
REST_BOOL("missileDebugAttractors", false, 0x0, 0, "Draw the attractors and repulsors.  Attractors are green, and repulsors are yellow.")
REST_BOOL("missileDebugDraw", false, 0x0, 0, "Draw guided missile trajectories.")

// 0x10184B80
REST_FLOAT("scr_vehicle_accel_mph", 20.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_angle_drift_factor", 0.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_brake_decel_factor", 1.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_distance", 12.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_INT("scr_vehicle_collision_frame_delay", 10, 0, INT32_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_height", 12.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_jolt_intensity", 1.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_jolt_speed_frac", 1.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_INT("scr_vehicle_collision_lines", 10, 1, INT32_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_max_relative_speed_MPH", 20.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_min_relative_speed_MPH", 0.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_NPC_jolt_intensity", 1.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_NPC_jolt_speed_frac", 1.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_NPC_max_relative_speed_MPH", 20.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_NPC_min_relative_speed_MPH", 0.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_NPC_wheel_force", 12.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_NPC_wheel_force_duration", 0.5f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_NPC_wheel_force_inner_radius", 60.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_NPC_wheel_force_outer_radius", 120.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_turn_rate", 135.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_wheel_force", 12.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_wheel_force_duration", 0.5f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_wheel_force_inner_radius", 60.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_collision_wheel_force_outer_radius", 120.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_decel_mph", 60.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_drift_factor", 1.25f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_BOOL("scr_vehicle_enable_collision_notify", true, 0x80, 0, "")
REST_FLOAT("scr_vehicle_gas_accel_factor", 1.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_grind_decel_mph", 30.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_grind_min_speed_mph", 30.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_max_rail_turn_offset", 60.0f, 0.0f, 85.0f, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_decel_factor", 0.25f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_offset", 30.0f, 0.0f, 85.0f, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate", 150.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_accel", 720.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_control_exponential", 1.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_decel", 500.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_high", 120.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_high_accel", 720.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_high_decel", 500.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_high_mph", 100.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_low", 180.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_low_accel", 720.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_low_decel", 500.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_low_mph", 0.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_turn_rate_mph", 50.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_powerslide_velocity_lerp", 0.1f, 0.01f, 1.0f, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_return_accel_mph", 10.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_return_decel_mph", 10.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_slam_collision_wheel_force", 6.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_slam_distance", 144.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_INT("scr_vehicle_slam_frames", 3, 0, INT32_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_slam_post_distance", 12.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_INT("scr_vehicle_slam_post_frames", 2, 0, INT32_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_slam_post_steer_factor", 0.5f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_slam_post_turn_rate", 135.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_slam_pre_distance", 36.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_INT("scr_vehicle_slam_pre_frames", 0, 0, INT32_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_slam_pre_steer_factor", 0.5f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_slam_pre_turn_rate", 135.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_slam_steer_factor", 0.5f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_slam_turn_rate", 270.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_speed_drift_factor", 0.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_steer_angle", 25.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_steer_factor", 0.017f, 0.001f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_steer_factor_accel", 1000.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_suspension_max_accel", 15.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_suspension_max_turn", 15.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_suspension_min_accel", 5.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_suspension_min_turn", 10.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_suspension_pitch_accel_factor", 2.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_suspension_pitch_factor", 1.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_suspension_roll_accel_factor", 2.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_suspension_roll_factor", 1.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_sync_accel_factor", 4.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_back_percent", 0.5f, 0.01f, 1.0f, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_back_rate", 135.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_factor", 2000.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate", 75.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_accel", 360.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_control_exponential", 1.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_decel", 500.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_high", 60.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_high_accel", 360.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_high_decel", 500.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_high_mph", 100.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_low", 90.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_low_accel", 360.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_low_decel", 500.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_low_mph", 0.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_turn_rate_mph", 50.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_velocity_lerp", 0.95f, 0.01f, 1.0f, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_velocity_lerp_accel", 0.5f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_velocity_lerp_decel", 10.0f, 0.01f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_wheel_rotation_factor", 1.0f, 0.0f, FLT_MAX, 0x4000, 0, "")
REST_FLOAT("scr_vehicle_wheel_rotation_speed", 11.0f, 0.0f, FLT_MAX, 0x4000, 0, "")

// 0x101AB200
REST_BOOL("g_compassShowEnemies", false, 0x84, 0, "Whether enemies are visible on the compass at all times")
REST_STRING("g_password", "", 0x40, 0, "Password")
REST_COLOR("g_TeamColor_Free", 0.75f, 0.25f, 0.25f, 1.0f, 0x100, 0, "Free Team color")
REST_COLOR("g_TeamColor_Spectator", 0.25f, 0.25f, 0.25f, 1.0f, 0x100, 0, "Spectator team color")
REST_FLOAT("player_maxGrenadeCatchHeight", 80.0f, 0.0f, 200.0f, 0x80, 0, "The maximum height difference from grenade to player viewheight at which the player can catch a grenade")

// 0x101C17C0
REST_INT("phys_impact_max_sfx_per_frame", 100, 0, 200, 0x0, 0, "Maximum number of sound effects spawned on physics objects impact. The value is per frame.")
REST_BOOL("phys_impact_render", false, 0x0, 0, "Render a star at the impact origin.")

// 0x101CB730
REST_BOOL("phys_buoyancyFastComputation", false, 0x0, 0, "Simplify the buoyancy calculations")
REST_BOOL("phys_buoyancyFovOptimization", true, 0x5000, 0, "Fov optimize the buoyancy calculations.")
REST_INT("phys_buoyancyRippleFrequency", 5000, 0, INT32_MAX, 0x0, 0, "How often (in ms) floating objects will play the ripple fx")
REST_INT("phys_buoyancyRippleVariance", 2000, 0, INT32_MAX, 0x0, 0, "How late (in ms) the ripple fx can be played")
REST_BOOL("phys_drawAwake", false, 0x0, 0, "Debug draw a box indicating which bodies are disabled")
REST_BOOL("phys_drawCollisionObj", false, 0x0, 0, "Debug draw collision geometry for each physics object")
REST_BOOL("phys_drawCollisionWorld", false, 0x0, 0, "Debug draw collision brushes and terrain triangles")
REST_BOOL("phys_drawcontacts", false, 0x0, 0, "Debug draw contact points")
REST_BOOL("phys_drawDebugInfo", false, 0x0, 0, "Print info about the physics objects")
REST_BOOL("phys_drawNitrousVehicle", false, 0x0, 0, "Print info about the nitrous vehicles")
REST_INT("phys_floatTimeVariance", 20000, 0, INT32_MAX, 0x5000, 0, "Variance in time (in ms) objects will float for")
REST_FLOAT("phys_frictionScale", 1.0f, 0.0f, FLT_MAX, 0x0, 0, "Scales the amount of physics friction globally.")
REST_BOOL("phys_interBodyCollision", true, 0x0, 0, "Disable to turn off all inter-body collisions")
REST_INT("phys_maxFloatTime", 70000, 0, INT32_MAX, 0x5000, 0, "Maximum time objects can float (in ms)")
REST_INT("phys_msecstep", 0, 0, 1000, 0x0, 0, "Physics simulation update increment in milliseconds")
REST_BOOL("phys_ragdoll_self_collision", true, 0x0, 0, "Enables self collision for ragdolls.")
REST_BOOL("phys_terrain_collision", true, 0x0, 0, "Disable to turn off all collision with the world")
REST_BOOL("phys_userRigidBodies", false, 0x0, 0, "Enables user rigid bodies.")
REST_FLOAT("phys_waterDragAngular", -2.0f, -FLT_MAX, 0.0f, 0x0, 0, "The amount of angular drag for buoyant objects")
REST_FLOAT("phys_waterDragLinear", -4.0f, -FLT_MAX, 0.0f, 0x0, 0, "The amount of linear drag for buoyant objects")

// 0x101D3DC0
REST_FLOAT("ragdoll_bullet_force", 6000.0f, 0.0f, 60000.0f, 0x80, 0, "Bullet force applied to ragdolls")
REST_INT("ragdoll_debug", 0, 0, INT32_MAX, 0x80, 0, "Draw ragdoll debug info")
REST_INT("ragdoll_fps", 20, 0, 100, 0x80, 0, "Ragdoll update frames per second")

// 0x1023F4B0
REST_BOOL("lb_isgettingdata", true, 0x80, 0, "Set when the leaderboards are being updated so the UI can display a dialog.")
REST_INT("lb_maxrows", 50, 1, 100, 0x80, 0, "Maximum number of rows to fetch")
REST_INT("lb_minrefresh", 60, 0, 1800, 0x80, 0, "Minimum time (in seconds) between leaderboard fetches")

// 0x10241050
REST_BOOL("debugStats", true, 0x0, 0, "Print messages showing when persistent stats are set")
REST_INT("stat_version", 10, 0, 255, 0x0, 0, "Stats version number")

// 0x10247820
REST_BOOL("matchmaking_debug", true, 0x0, 0, "Enable matchmaking debugging information")

// 0x1024D860
REST_BOOL("xblive_privatematch", false, 0x0, 0, "Current game is a private match")
REST_BOOL("xblive_rankedmatch", false, 0x0, 0, "Current game is a ranked match")

// 0x1027BA50
REST_BOOL("aim_accel_turnrate_debug", false, 0x80, 0, "Turn on debugging info for the acceleration")
REST_FLOAT("aim_accel_turnrate_lerp_cover", 300.0f, 0.0f, 4000.0f, 0x80, 0, "The acceleration of the turnrates")
REST_FLOAT("aim_accel_turnrate_lerp_cover_ads", 150.0f, 0.0f, 4000.0f, 0x80, 0, "The acceleration of the turnrates")
REST_FLOAT("aim_accel_turnrate_lerp_cover_dash", 390.0f, 0.0f, 4000.0f, 0x80, 0, "The acceleration of the turnrates")
REST_BOOL("aim_autoaim_debug", false, 0x80, 0, "Turn on auto aim debugging")
REST_FLOAT("aim_autoaim_delta_epsilon", 0.1f, 0.015f, 2.0f, 0x80, 0, "The angular delta within which the autoaim will be considered complete")
REST_FLOAT("aim_autoaim_lerp", 40.0f, 0.0f, 100.0f, 0x80, 0, "The rate in degrees per second that the auto aim will converge to its target")
REST_FLOAT("aim_autobayonet_range", 150.0f, 0.0f, 255.0f, 0x80, 0, "The range of the auto bayonet")
REST_BOOL("aim_automelee_debug", false, 0x4080, 0, "Turn on auto melee debugging")
REST_BOOL("aim_input_graph_debug", false, 0x80, 0, "Debug the view input graphs")
REST_BOOL("aim_input_graph_enabled", true, 0x80, 0, "Use graph for adjusting view input")
REST_INT("aim_input_graph_index", 3, 0, 3, 0x80, 0, "Which input graph to use")
REST_BOOL("aim_lockon_debug", false, 0x80, 0, "Turn on debugging info for aim lock on")
REST_FLOAT("aim_lockon_reduction", 0.8f, 0.0f, 1.0f, 0x80, 0, "Amount of reduction to apply based on player speed")
REST_FLOAT("aim_lockon_reduction_player_speed_max", 200.0f, 0.0f, FLT_MAX, 0x80, 0, "Player speed at which full lockon reduction is applied")
REST_FLOAT("aim_lockon_reduction_player_speed_min", 75.0f, 0.0f, FLT_MAX, 0x80, 0, "Player speed at which to begin lockon reduction")
REST_BOOL("aim_slowdown_debug", false, 0x80, 0, "Turn on debugging info for aim slowdown")
REST_FLOAT("aim_slowdown_pitch_scale", 0.4f, 0.0f, 1.0f, 0x80, 0, "The vertical aim assist slowdown ratio from the hip")
REST_FLOAT("aim_slowdown_pitch_scale_ads", 0.5f, 0.0f, 1.0f, 0x80, 0, "The vertical aim assist slowdown ratio when aiming down the sight")
REST_FLOAT("aim_slowdown_yaw_scale", 0.4f, 0.0f, 1.0f, 0x80, 0, "The horizontal aim assist slowdown ratio from the hip")
REST_FLOAT("aim_slowdown_yaw_scale_ads", 0.5f, 0.0f, 1.0f, 0x80, 0, "The horizontal aim assist slowdown ratio when aiming down the sight")
REST_FLOAT("aim_turnrate_pitch_sniper", 55.0f, 0.0f, 1080.0f, 0x80, 0, "The horizontal turn rate for aim assist when aiming down the sight")
REST_FLOAT("aim_turnrate_yaw_sniper", 90.0f, 0.0f, 1080.0f, 0x80, 0, "The horizontal turn rate for aim assist when aiming down the sight")
REST_FLOAT("aim_turnrate_yaw_sprint", 150.0f, 0.0f, 1080.0f, 0x80, 0, "The horizontal turn rate for aim assist when firing from the hip")
REST_INT("cover_aim_input_graph_index", 2, 0, 3, 0x80, 0, "Which input graph to use for cover")
REST_BOOL("cover_aim_slowdown_enabled", true, 0x80, 0, "Slowdown the turn rate when the cross hair passes over a target")
REST_FLOAT("cover_aim_slowdown_pitch_scale", 0.2f, 0.0f, 1.0f, 0x80, 0, "The vertical aim assist slowdown ratio from the hip")
REST_FLOAT("cover_aim_slowdown_pitch_scale_ads", 0.25f, 0.0f, 1.0f, 0x80, 0, "The vertical aim assist slowdown ratio when aiming down the sight")
REST_FLOAT("cover_aim_slowdown_yaw_scale", 0.2f, 0.0f, 1.0f, 0x80, 0, "The horizontal aim assist slowdown ratio from the hip")
REST_FLOAT("cover_aim_slowdown_yaw_scale_ads", 0.25f, 0.0f, 1.0f, 0x80, 0, "The horizontal aim assist slowdown ratio when aiming down the sight")
REST_FLOAT("cover_aim_turnrate_pitch", 120.0f, 0.0f, 1080.0f, 0x80, 0, "The vertical turn rate for aim assist when firing from the hip")
REST_FLOAT("cover_aim_turnrate_pitch_ads", 120.0f, 0.0f, 1080.0f, 0x80, 0, "The turn rate up and down for aim assist when aiming down the sight")
REST_FLOAT("cover_aim_turnrate_pitch_sniper", 120.0f, 0.0f, 1080.0f, 0x80, 0, "The horizontal turn rate for aim assist when aiming down the sight")
REST_FLOAT("cover_aim_turnrate_yaw", 260.0f, 0.0f, 1080.0f, 0x80, 0, "The horizontal turn rate for aim assist when firing from the hip")
REST_FLOAT("cover_aim_turnrate_yaw_ads", 260.0f, 0.0f, 1080.0f, 0x80, 0, "The horizontal turn rate for aim assist when aiming down the sight")
REST_FLOAT("cover_aim_turnrate_yaw_dash", 150.0f, 0.0f, 1080.0f, 0x80, 0, "The horizontal turn rate for aim assist when aiming down the sight")
REST_FLOAT("cover_aim_turnrate_yaw_sniper", 260.0f, 0.0f, 1080.0f, 0x80, 0, "The horizontal turn rate for aim assist when aiming down the sight")

// 0x102C4340
REST_BOOL("r_autopriority", false, 0x0, 0, "Automatically set the priority of the windows process when the game is minimized")

// 0x1030E6B0
REST_FLOAT("cg_hudLegacySplitscreenScale", 1.5f, 1.0f, FLT_MAX, 0x0, 0, "Screen scale for hud elements in splitscreen")

// 0x10314090
REST_FLOAT("con_errormessagetime", 8.0f, 0.0f, FLT_MAX, 0x0, 0, "Onscreen time for error messages in seconds")
REST_FLOAT("con_gameMsgWindow0SplitscreenScale", 1.5f, 0.0f, FLT_MAX, 0x0, 0, "Scaling of game message window 0 in splitscreen")
REST_FLOAT("con_gameMsgWindow1SplitscreenScale", 1.5f, 0.0f, FLT_MAX, 0x0, 0, "Scaling of game message window 1 in splitscreen")
REST_FLOAT("con_gameMsgWindow2SplitscreenScale", 1.5f, 0.0f, FLT_MAX, 0x0, 0, "Scaling of game message window 2 in splitscreen")
REST_FLOAT("con_gameMsgWindow3SplitscreenScale", 1.5f, 0.0f, FLT_MAX, 0x0, 0, "Scaling of game message window 3 in splitscreen")
REST_INT("con_miniconlines", 5, 0, 100, 0x0, 0, "Number of lines in the minicon message window")
REST_FLOAT("con_MiniConSplitscreenScale", 1.4f, 0.0f, FLT_MAX, 0x0, 0, "Splitscreen scale value for the mini console")
REST_FLOAT("con_minicontime", 4.0f, 0.0f, FLT_MAX, 0x0, 0, "Onscreen time for minicon messages in seconds")

// 0x10318280
REST_BOOL("con_matchPrefixOnly", true, 0x0, 0, "Only match the prefix when listing matching Dvars")
REST_BOOL("monkeytoy", true, 0x0, 0, "Restrict console access")

// 0x1031E840
REST_STRING("disconnectFromChangeOfProfile", "1", 0x4000, 0, "External Dvar")

// 0x10320BD0
REST_STRING("customclass1", "", 0x0, 0, "Custom class name")
REST_STRING("customclass2", "", 0x0, 0, "Custom class name")
REST_STRING("customclass3", "", 0x0, 0, "Custom class name")
REST_STRING("customclass4", "", 0x0, 0, "Custom class name")
REST_STRING("customclass5", "", 0x0, 0, "Custom class name")

// 0x10320BE0
REST_STRING("activeAction", "", 0x0, 0, "Action to execute in first frame")
REST_STRING("password", "", 0x40, 0, "password")

// 0x103255F0
REST_STRING("party_kickplayerquestion", "", 0x40, 0, "String to store the question about kicking the selected player")

// 0x103277E0
REST_STRING("partyend_reason", "@XBOXLIVE_PARTYENDED", 0x4000, 0, "External Dvar")

// 0x103F76C0
REST_STRING("com_errorTitle", "", 0x40, 0, "Title of the most recent error message")

// 0x1044D440
REST_FLOAT("perk_parabolicAngle", 90.0f, 0.0f, 180.0f, 0x80, 0, "Parabolic perk's effective FOV angle")

// 0x10314090
REST_VEC4("con_inputBoxColor", 0.25f, 0.25f, 0.2f, 1.0f, 0x0, 0, "Color of the console input box")
REST_VEC4("con_inputHintBoxColor", 0.4f, 0.4f, 0.35f, 1.0f, 0x0, 0, "Color of the console input hint box")
REST_VEC4("con_outputBarColor", 1.0f, 1.0f, 0.95f, 0.6f, 0x0, 0, "Color of the console output slider bar")
REST_VEC4("con_outputSliderColor", 0.15f, 0.15f, 0.1f, 0.6f, 0x0, 0, "Color of the console slider")
REST_VEC4("con_outputWindowColor", 0.35f, 0.35f, 0.3f, 0.75f, 0x0, 0, "Color of the console output")
REST_ENUM("g_entinfo", "off|all ents", 0x80, 0, "Display entity information")
REST_ENUM("lb_filter", "none|friends", 0x0, 0, "Filter applied to the leaderboard display: ('none','friends')")
REST_ENUM("lb_type", "kills|wins|xp|accuracy|mp_stats", 0x0, 0, "Leaderboard type to display")
REST_BOOL("cl_noprint", false, 0x0, 0, "Print nothing to the console")
REST_COLOR("g_TeamColor_MyTeam", 0.25f, 0.75f, 0.25f, 1.0f, 0x100, 0, "Player team color")
REST_COLOR("g_TeamColor_EnemyTeam", 0.75f, 0.25f, 0.25f, 1.0f, 0x100, 0, "Enemy team color")
REST_BOOL("in_mouse", true, 0x21, 0, "Initialize the mouse drivers")
};

// "a|b" as the list that a dvar keeps
static const char *const *SplitNames(const char *names)
{
    static std::deque<std::pair<std::deque<std::string>, std::vector<const char *>>> s_lists; // nothing in it moves
    auto &[words, pointers] = s_lists.emplace_back();
    std::string rest = names;
    while (true)
    {
        const size_t end = rest.find('|');
        words.push_back(rest.substr(0, end));
        pointers.push_back(words.back().c_str());
        if (end == std::string::npos)
            break;
        rest.erase(0, end + 1);
    }
    pointers.push_back(nullptr);
    return pointers.data();
}

void Com_RegisterRestDvars()
{
    for (const RestDvar &row : s_restDvars)
    {
        base::DvarDef def;
        def.name = row.name;
        def.type = row.type;
        def.reset = row.reset;
        def.floatMin = row.floatMin;
        def.floatMax = row.floatMax;
        def.intMin = row.intMin;
        def.intMax = row.intMax;
        def.flags = row.flags;
        def.configFlags = row.configFlags;
        def.description = row.description;
        if (row.type == base::DvarType::Enum)
            def.enumNames = SplitNames(row.reset.string);
        base::Dvar_Register(def);
    }
}

} // namespace qos
