// Made from docs/DVARS.md. Most are registered in G_RegisterDvars, jb_mp_s: 0x101AB200; the others belong to
// other parts of the engine, which register them with the same values.

#include "g_dvars.h"

namespace qos
{

// clang-format off
GameDvar g_gametype = { "g_gametype", GAME_DVAR_STRING, "dm", 0.0f, 0.0f, 0x24, "The current campaign", {} };
GameDvar g_speed = { "g_speed", GAME_DVAR_INT, "210", 0.0f, 512.0f, 0x40, "Player speed", {} };
GameDvar g_gravity = { "g_gravity", GAME_DVAR_FLOAT, "800", 1.0f, 3.4e38f, 0x40, "Game gravity in inches per second per second", {} };
GameDvar g_knockback = { "g_knockback", GAME_DVAR_FLOAT, "1000", 0.0f, 0.0f, 0x0, "Maximum knockback", {} };
GameDvar g_motd = { "g_motd", GAME_DVAR_STRING, "", 0.0f, 0.0f, 0x0, "The message of the day", {} };
GameDvar g_log = { "g_log", GAME_DVAR_STRING, "games_mp.log", 0.0f, 0.0f, 0x0, "Log file name", {} };
GameDvar g_banIPs = { "g_banIPs", GAME_DVAR_STRING, "", 0.0f, 0.0f, 0x40, "IP addresses to ban from playing", {} };
GameDvar g_inactivity = { "g_inactivity", GAME_DVAR_INT, "0", 0.0f, 3.4e38f, 0x0, "Time delay before player is kicked for inactivity", {} };
GameDvar g_oldVoting = { "g_oldVoting", GAME_DVAR_BOOL, "1", 0.0f, 0.0f, 0x0, "Use old voting method", {} };
GameDvar g_allowVote = { "g_allowVote", GAME_DVAR_BOOL, "1", 0.0f, 0.0f, 0x0, "Enable voting on this server", {} };
GameDvar g_voteAbstainWeight = { "g_voteAbstainWeight", GAME_DVAR_FLOAT, "0.5", 0.0f, 1.0f, 0x0, "How much an abstained vote counts as a 'no' vote", {} };
GameDvar g_deadChat = { "g_deadChat", GAME_DVAR_BOOL, "0", 0.0f, 0.0f, 0x0, "Allow dead players to chat with living players", {} };
GameDvar g_smoothClients = { "g_smoothClients", GAME_DVAR_BOOL, "1", 0.0f, 0.0f, 0x0, "Enable extrapolation between client states", {} };
GameDvar g_synchronousClients = { "g_synchronousClients", GAME_DVAR_BOOL, "0", 0.0f, 0.0f, 0x8, "Call 'client think' exactly once for each server frame to make smooth demos", {} };
GameDvar g_antilag = { "g_antilag", GAME_DVAR_BOOL, "1", 0.0f, 0.0f, 0x4, "Turn on antilag checks for weapon hits", {} };
GameDvar g_listEntity = { "g_listEntity", GAME_DVAR_BOOL, "0", 0.0f, 0.0f, 0x0, "List the entities", {} };
GameDvar g_dumpAnims = { "g_dumpAnims", GAME_DVAR_INT, "-1", -1.0f, 1023.0f, 0x80, "Animation debugging info for the given character number", {} };
GameDvar g_redCrosshairs = { "g_redCrosshairs", GAME_DVAR_BOOL, "1", 0.0f, 0.0f, 0x20, "Whether red crosshairs are enabled", {} };
GameDvar g_friendlyfireDist = { "g_friendlyfireDist", GAME_DVAR_FLOAT, "256", 0.0f, 7874.0156f, 0x80, "Maximum range for disabling fire at a friendly", {} };
GameDvar g_friendlyNameDist = { "g_friendlyNameDist", GAME_DVAR_FLOAT, "7874.0156", 0.0f, 7874.0156f, 0x80, "Maximum range for seeing a friendly's name", {} };
GameDvar g_playerCollisionEjectSpeed = { "g_playerCollisionEjectSpeed", GAME_DVAR_INT, "25", 0.0f, 32000.0f, 0x0, "Speed at which to push intersecting players away from each other", {} };
GameDvar g_minGrenadeDamageSpeed = { "g_minGrenadeDamageSpeed", GAME_DVAR_FLOAT, "400", 0.0f, 3.4e38f, 0x80, "Minimum speed at which getting hit be a grenade will do damage (not the grenade explosion damage)", {} };
GameDvar missileHellfireMaxSlope = { "missileHellfireMaxSlope", GAME_DVAR_FLOAT, "0.5", 0.0f, 3.4028235e38f, 0x80, "This limits how steeply the hellfire missile can turn upward when climbing", {} };
GameDvar missileHellfireUpAccel = { "missileHellfireUpAccel", GAME_DVAR_FLOAT, "1000", 0.1f, 3.4028235e38f, 0x80, "The rate at which the hellfire missile curves upward", {} };
GameDvar missileJavAccelClimb = { "missileJavAccelClimb", GAME_DVAR_FLOAT, "300", 0.0f, 3.4028235e38f, 0x80, "Rocket acceleration when climbing.", {} };
GameDvar missileJavAccelDescend = { "missileJavAccelDescend", GAME_DVAR_FLOAT, "3000", 0.0f, 3.4028235e38f, 0x80, "Rocket acceleration when descending towards target.", {} };
GameDvar missileJavClimbAngleDirect = { "missileJavClimbAngleDirect", GAME_DVAR_FLOAT, "85", 0.0f, 3.4028235e38f, 0x80, "In direct-fire mode, the minimum angle between the rocket and target until the rocket stops climbing.  Smaller angles make for higher climbs.", {} };
GameDvar missileJavClimbAngleTop = { "missileJavClimbAngleTop", GAME_DVAR_FLOAT, "50", 0.0f, 3.4028235e38f, 0x80, "In top-fire mode, the minimum angle between the rocket and target until the rocket stops climbing.  Smaller angles make for higher climbs.", {} };
GameDvar missileJavClimbCeilingDirect = { "missileJavClimbCeilingDirect", GAME_DVAR_FLOAT, "0", 0.0f, 3.4028235e38f, 0x80, "In direct-fire mode, how high the missile needs to reach before it descends.", {} };
GameDvar missileJavClimbCeilingTop = { "missileJavClimbCeilingTop", GAME_DVAR_FLOAT, "3000", 0.0f, 3.4028235e38f, 0x80, "In top-fire mode, how high the missile needs to reach before it descends.", {} };
GameDvar missileJavClimbHeightDirect = { "missileJavClimbHeightDirect", GAME_DVAR_FLOAT, "10000", 0.0f, 3.4028235e38f, 0x80, "In direct-fire mode, how far above the target the rocket will aim for when climbing.", {} };
GameDvar missileJavClimbHeightTop = { "missileJavClimbHeightTop", GAME_DVAR_FLOAT, "15000", 0.0f, 3.4028235e38f, 0x80, "In top-fire mode, how far above the target the rocket will aim for when climbing.", {} };
GameDvar missileJavClimbToOwner = { "missileJavClimbToOwner", GAME_DVAR_FLOAT, "700", 0.0f, 3.4028235e38f, 0x80, "", {} };
GameDvar missileJavSpeedLimitClimb = { "missileJavSpeedLimitClimb", GAME_DVAR_FLOAT, "1000", 0.0f, 3.4028235e38f, 0x80, "Rocket's speed limit when climbing.", {} };
GameDvar missileJavSpeedLimitDescend = { "missileJavSpeedLimitDescend", GAME_DVAR_FLOAT, "6000", 0.0f, 3.4028235e38f, 0x80, "Rocket's speed limit when descending towards target.", {} };
GameDvar missileJavTurnDecel = { "missileJavTurnDecel", GAME_DVAR_FLOAT, "0.05", 0.0f, 1.0f, 0x80, "", {} };
GameDvar missileJavTurnRateDirect = { "missileJavTurnRateDirect", GAME_DVAR_FLOAT, "60", 0.0f, 3.4028235e38f, 0x80, "In direct-fire mode, how sharp the rocket can turn, in angles/sec.", {} };
GameDvar missileJavTurnRateTop = { "missileJavTurnRateTop", GAME_DVAR_FLOAT, "100", 0.0f, 3.4028235e38f, 0x80, "In top-fire mode, how sharp the rocket can turn, in angles/sec.", {} };
GameDvar missileDebugText = { "missileDebugText", GAME_DVAR_BOOL, "0", 0.0f, 0.0f, 0x0, "Print debug missile info to console.", {} };
GameDvar g_dropForwardSpeed = { "g_dropForwardSpeed", GAME_DVAR_FLOAT, "10", 0.0f, 1000.0f, 0x0, "Forward speed of a dropped item", {} };
GameDvar g_dropUpSpeedBase = { "g_dropUpSpeedBase", GAME_DVAR_FLOAT, "10", 0.0f, 1000.0f, 0x0, "Base component of the initial vertical speed of a dropped item", {} };
GameDvar g_dropUpSpeedRand = { "g_dropUpSpeedRand", GAME_DVAR_FLOAT, "5", 0.0f, 1000.0f, 0x0, "Random component of the initial vertical speed of a dropped item", {} };
GameDvar g_dropHorzSpeedRand = { "g_dropHorzSpeedRand", GAME_DVAR_FLOAT, "100", 0.0f, 1000.0f, 0x0, "Random component of the initial horizontal speed of a dropped item", {} };
GameDvar g_maxDroppedWeapons = { "g_maxDroppedWeapons", GAME_DVAR_INT, "16", 1.0f, 32.0f, 0x0, "Maximum number of dropped weapons", {} };
GameDvar g_clonePlayerMaxVelocity = { "g_clonePlayerMaxVelocity", GAME_DVAR_FLOAT, "80", 0.0f, 3.4e38f, 0x0, "Maximum velocity in each axis of a cloned player (for death animations)", {} };
GameDvar g_useholdtime = { "g_useholdtime", GAME_DVAR_INT, "0", 0.0f, 3.4e38f, 0x0, "Time to hold the 'use' button to activate use", {} };
GameDvar g_useholdspawndelay = { "g_useholdspawndelay", GAME_DVAR_INT, "1", 0.0f, 10.0f, 0x80, "Time in milliseconds that the player is unable to 'use' after spawning", {} };
GameDvar g_weaponAmmoPools = { "g_weaponAmmoPools", GAME_DVAR_BOOL, "0", 0.0f, 0.0f, 0x0, "Use shared ammunition", {} };
GameDvar pickupPrints = { "pickupPrints", GAME_DVAR_BOOL, "0", 0.0f, 0.0f, 0x80, "Print a message to the game window when picking up ammo, etc.", {} };
GameDvar player_throwbackInnerRadius = { "player_throwbackInnerRadius", GAME_DVAR_FLOAT, "90", 0.0f, 3.4e38f, 0x80, "The radius to a live grenade player must be within initially to do a throwback", {} };
GameDvar player_throwbackOuterRadius = { "player_throwbackOuterRadius", GAME_DVAR_FLOAT, "160", 0.0f, 3.4e38f, 0x80, "The radius player is allow to throwback a grenade once the player has been in the inner radius", {} };
GameDvar player_dmgtimer_timePerPoint = { "player_dmgtimer_timePerPoint", GAME_DVAR_FLOAT, "100", 0.0f, 3.4e38f, 0x180, "The time in milliseconds that the player is slowed down per point of damage", {} };
GameDvar player_dmgtimer_maxTime = { "player_dmgtimer_maxTime", GAME_DVAR_FLOAT, "750", 0.0f, 3.4e38f, 0x180, "The maximum time that the player is slowed due to damage", {} };
GameDvar com_bullet_penetrationEnabled = { "com_bullet_penetrationEnabled", GAME_DVAR_BOOL, "1", 0.0f, 0.0f, 0x88, "Enable/Disable bullet penetration.", {} };
GameDvar loc_warnings = { "loc_warnings", GAME_DVAR_BOOL, "0", 0.0f, 0.0f, 0x0, "Enable localization warnings", {} };
GameDvar loc_warningsAsErrors = { "loc_warningsAsErrors", GAME_DVAR_BOOL, "0", 0.0f, 0.0f, 0x0, "Throw an error for any unlocalized string", {} };
GameDvar ragdoll_enable = { "ragdoll_enable", GAME_DVAR_BOOL, "1", 0.0f, 0.0f, 0x0, "Turn on ragdoll death animations", {} };
GameDvar ragdoll_explode_upbias = { "ragdoll_explode_upbias", GAME_DVAR_FLOAT, "0.8", 0.0f, 2.0f, 0x80, "Upwards bias applied to ragdoll explosion effects", {} };
GameDvar ragdoll_explode_force = { "ragdoll_explode_force", GAME_DVAR_FLOAT, "10000", 0.0f, 60000.0f, 0x80, "Explosive force applied to ragdolls", {} };
GameDvar perk_bulletPenetrationMultiplier = { "perk_bulletPenetrationMultiplier", GAME_DVAR_FLOAT, "2", 0.0f, 30.0f, 0x80, "PERK_EXTRABP percentage of extra bullet penetration", {} };
GameDvar perk_extraBulletDamage = { "perk_extraBulletDamage", GAME_DVAR_FLOAT, "1.2", 0.0f, 2.0f, 0x80, "PERK_EXTRA_DAMAGE increases bullet damage", {} };
GameDvar perk_flakJacketScale = { "perk_flakJacketScale", GAME_DVAR_FLOAT, "0.666", 0.0f, 1.0f, 0x80, "PERK_FLACK_JACKET scales penetrated bullet damage down", {} };
GameDvar perk_flakVestScale = { "perk_flakVestScale", GAME_DVAR_FLOAT, "0.75", 0.0f, 1.0f, 0x80, "PERK_FLAK_VEST scales penetrated bullet damage down if in cover", {} };
GameDvar perk_explosionDamageScale = { "perk_explosionDamageScale", GAME_DVAR_FLOAT, "1.333", 0.0f, 2.0f, 0x80, "PERK_EXPLOSIVE_DMG increases grenade/explosive damage", {} };
GameDvar sv_clientSideBullets = { "sv_clientSideBullets", GAME_DVAR_BOOL, "1", 0.0f, 0.0f, 0x8, "If true, clients will synthesize tracers and bullet impacts", {} };
GameDvar sv_fps = { "sv_fps", GAME_DVAR_INT, "10", 10.0f, 1000.0f, 0x0, "Server frames per second", {} };
GameDvar cover_hints = { "cover_hints", GAME_DVAR_BOOL, "1", 0.0f, 0.0f, 0x1, "Draw cover hints.", {} };
GameDvar cover_view_aim_cam_fwd_crch = { "cover_view_aim_cam_fwd_crch", GAME_DVAR_FLOAT, "-35", 0.0f, 0.0f, 0x0, "used for calculating cover cam position", {} };
GameDvar cover_view_aim_cam_fwd_stnd = { "cover_view_aim_cam_fwd_stnd", GAME_DVAR_FLOAT, "-35", 0.0f, 0.0f, 0x0, "used for calculating cover cam position", {} };
GameDvar bullet_penetrationMinFxDist = { "bullet_penetrationMinFxDist", GAME_DVAR_FLOAT, "30", 0.0f, 1024.0f, 0x80, "Min distance a penetrated bullet must travel before it'll trigger the effects", {} };
// clang-format on

static GameDvar *const s_dvars[] = {
    &g_gametype,
    &g_speed,
    &g_gravity,
    &g_knockback,
    &g_motd,
    &g_log,
    &g_banIPs,
    &g_inactivity,
    &g_oldVoting,
    &g_allowVote,
    &g_voteAbstainWeight,
    &g_deadChat,
    &g_smoothClients,
    &g_synchronousClients,
    &g_antilag,
    &g_listEntity,
    &g_dumpAnims,
    &g_redCrosshairs,
    &g_friendlyfireDist,
    &g_friendlyNameDist,
    &g_playerCollisionEjectSpeed,
    &g_minGrenadeDamageSpeed,
    &missileHellfireMaxSlope,
    &missileHellfireUpAccel,
    &missileJavAccelClimb,
    &missileJavAccelDescend,
    &missileJavClimbAngleDirect,
    &missileJavClimbAngleTop,
    &missileJavClimbCeilingDirect,
    &missileJavClimbCeilingTop,
    &missileJavClimbHeightDirect,
    &missileJavClimbHeightTop,
    &missileJavClimbToOwner,
    &missileJavSpeedLimitClimb,
    &missileJavSpeedLimitDescend,
    &missileJavTurnDecel,
    &missileJavTurnRateDirect,
    &missileJavTurnRateTop,
    &missileDebugText,
    &g_dropForwardSpeed,
    &g_dropUpSpeedBase,
    &g_dropUpSpeedRand,
    &g_dropHorzSpeedRand,
    &g_maxDroppedWeapons,
    &g_clonePlayerMaxVelocity,
    &g_useholdtime,
    &g_useholdspawndelay,
    &g_weaponAmmoPools,
    &pickupPrints,
    &player_throwbackInnerRadius,
    &player_throwbackOuterRadius,
    &player_dmgtimer_timePerPoint,
    &player_dmgtimer_maxTime,
    &com_bullet_penetrationEnabled,
    &loc_warnings,
    &loc_warningsAsErrors,
    &ragdoll_enable,
    &ragdoll_explode_upbias,
    &ragdoll_explode_force,
    &perk_bulletPenetrationMultiplier,
    &perk_extraBulletDamage,
    &perk_flakJacketScale,
    &perk_flakVestScale,
    &perk_explosionDamageScale,
    &sv_clientSideBullets,
    &sv_fps,
    &cover_hints,
    &cover_view_aim_cam_fwd_crch,
    &cover_view_aim_cam_fwd_stnd,
    &bullet_penetrationMinFxDist,
};

void G_RegisterDvars()
{
    for (GameDvar *const dvar : s_dvars)
        gi.registerDvar(dvar);
}

} // namespace qos
