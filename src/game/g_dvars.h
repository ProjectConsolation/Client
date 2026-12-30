#pragma once

// The dvars that the game uses. Made from docs/DVARS.md, which has the address of each.

#include "g_import.h"

namespace qos
{

extern GameDvar g_gametype;
extern GameDvar g_speed;
extern GameDvar g_gravity;
extern GameDvar g_knockback;
extern GameDvar g_motd;
extern GameDvar g_log;
extern GameDvar g_banIPs;
extern GameDvar g_inactivity;
extern GameDvar g_oldVoting;
extern GameDvar g_allowVote;
extern GameDvar g_voteAbstainWeight;
extern GameDvar g_deadChat;
extern GameDvar g_smoothClients;
extern GameDvar g_synchronousClients;
extern GameDvar g_antilag;
extern GameDvar g_listEntity;
extern GameDvar g_dumpAnims;
extern GameDvar g_redCrosshairs;
extern GameDvar g_friendlyfireDist;
extern GameDvar g_friendlyNameDist;
extern GameDvar g_playerCollisionEjectSpeed;
extern GameDvar g_minGrenadeDamageSpeed;
extern GameDvar missileHellfireMaxSlope;
extern GameDvar missileHellfireUpAccel;
extern GameDvar missileJavAccelClimb;
extern GameDvar missileJavAccelDescend;
extern GameDvar missileJavClimbAngleDirect;
extern GameDvar missileJavClimbAngleTop;
extern GameDvar missileJavClimbCeilingDirect;
extern GameDvar missileJavClimbCeilingTop;
extern GameDvar missileJavClimbHeightDirect;
extern GameDvar missileJavClimbHeightTop;
extern GameDvar missileJavClimbToOwner;
extern GameDvar missileJavSpeedLimitClimb;
extern GameDvar missileJavSpeedLimitDescend;
extern GameDvar missileJavTurnDecel;
extern GameDvar missileJavTurnRateDirect;
extern GameDvar missileJavTurnRateTop;
extern GameDvar missileDebugText;
extern GameDvar g_dropForwardSpeed;
extern GameDvar g_dropUpSpeedBase;
extern GameDvar g_dropUpSpeedRand;
extern GameDvar g_dropHorzSpeedRand;
extern GameDvar g_maxDroppedWeapons;
extern GameDvar g_clonePlayerMaxVelocity;
extern GameDvar g_useholdtime;
extern GameDvar g_useholdspawndelay;
extern GameDvar g_weaponAmmoPools;
extern GameDvar pickupPrints;
extern GameDvar player_throwbackInnerRadius;
extern GameDvar player_throwbackOuterRadius;
extern GameDvar player_dmgtimer_timePerPoint;
extern GameDvar player_dmgtimer_maxTime;
extern GameDvar com_bullet_penetrationEnabled;
extern GameDvar loc_warnings;
extern GameDvar loc_warningsAsErrors;
extern GameDvar ragdoll_enable;
extern GameDvar ragdoll_explode_upbias;
extern GameDvar ragdoll_explode_force;
extern GameDvar perk_bulletPenetrationMultiplier;
extern GameDvar perk_extraBulletDamage;
extern GameDvar perk_flakJacketScale;
extern GameDvar perk_flakVestScale;
extern GameDvar perk_explosionDamageScale;
extern GameDvar sv_clientSideBullets;
extern GameDvar sv_fps;
extern GameDvar cover_hints;
extern GameDvar cover_view_aim_cam_fwd_crch;
extern GameDvar cover_view_aim_cam_fwd_stnd;
extern GameDvar bullet_penetrationMinFxDist;

void G_RegisterDvars();

} // namespace qos
