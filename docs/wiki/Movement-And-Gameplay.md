# Movement And Gameplay

These settings are experimental. The host decides them, and every player should use the same Consolation version.

## Quick Setup

| I want | Command |
| :--- | :--- |
| CoD4-style movement without cover | `pm_movement_mode iw3` |
| the original movement | `pm_movement_mode stock` |
| CoD4-style weapon switching | `pm_legacySwitching 1` |
| to respawn at once | `scr_player_respawndelay 0` and `scr_player_forcerespawn 1` |
| no killcam | `sv_allowKillcams 0` |
| bullets that stop at walls, as in the original game | `com_bullet_penetrationEnabled 0` |

## Movement Settings

| Dvar | Default | Behavior |
| :--- | :--- | :--- |
| `pm_movement_mode` | `stock` | Server-replicated enum: `stock` restores native behavior for the seven movement controls below; `iw3` selects the experimental COD4-style preset. Applied on preset changes by the host/frontend, not repeatedly over custom tuning or remote server settings. |
| `pm_adsStopsSprint` | `0` | Server-replicated. ADS ends sprint through the native sprint-ending routine; sprint remains suppressed for the remainder of the movement step. `0` restores stock behavior. |
| `pm_adsExitOnDamage` | `1` | Server-replicated. `0` suppresses native scoped-ADS cancellation on damage, including per-player overrides. `1` permits the original policy; it does not force cancellation. Damage, recoil, flinch and script `allowads` restrictions are unchanged. |
| `pm_allowProne` | `2` | Server-replicated integer: `0` rejects new prone permission checks, `1` allows native prone despite the weapon gate, `2` restores stock weapon permission. Clearance, ladder and script restrictions remain native. Does not forcibly stand an already-prone player. Animation and prediction require testing. |
| `pm_allowCover` | `1` | Server-replicated. `0` blocks native cover entry, including automatic/queued entry, clears the entry hint, and begins a native forced exit when already in cover. Native exit animation and cleanup continue normally. `1` permits the original rules; it does not override stock `cover_disable` or script restrictions. |
| `pm_mantleFirstPerson` | `0` | Server-replicated experimental camera option for native `mantle_40`, `mantle_44` and `mantle_56` traversals. Uses the native first-person view branch and suppresses traversal/model camera replacement. `0` restores the stock camera. Does not port COD4 mantle movement or add COD4 hand animations. |
| `pm_climbFirstPerson` | `0` | Server-replicated experimental camera option for native ladders, ledges and pipes. Same camera-only behavior as the mantle option; balance, generic transitions and wallhug retain their stock camera. Explicit `cg_thirdPerson` requests and death/spectator views are preserved. |
| `pm_airborneBobScale` | `0` | Server-replicated float, range `0`–`1`. Scales native movement camera bob and the separate local weapon-bob translation while airborne and outside traversal. `0` suppresses these bob components; `1` restores stock amplitude. Both movement presets default to `0`; the dvar can still be changed afterward. Grounded bob, remote-player animation, velocity, recoil, landing effects, damage kick and body-bone animation are not changed. The weapon-bob adapter still needs rebuilt-client runtime testing. |
| `pm_legacySwitching` | `0` | Server-replicated. `1` uses COD4 weapon handling: selecting the held weapon again while it is being put away readies it immediately, switching while sprinting plays no switch animation and blends out of the sprint, and sprinting no longer interrupts working the bolt of a bolt-action weapon. `0` keeps the stock behavior. Not part of the `pm_movement_mode` presets. |
| `g_anyTwoWeapons` | `1` | Server-replicated. Players carry any two weapons, for example two primaries. With one weapon the use key adds the one on the ground; with two it swaps the held weapon for it, also a pistol. This also works while a P99 or Glock 18 is held, with which the stock game refuses every pickup. `0` restores the stock limits: one pistol and one primary, or two primaries with the perk. |


Use `pm_movement_mode iw3` for sprint-to-ADS, retained ADS on damage, prone permission, disabled cover, first-person mantle/climb cameras and suppressed airborne bob. Use `pm_movement_mode stock` to restore all seven native policies. Individual controls remain adjustable after applying a preset; selecting a different preset replaces those adjustments. Re-entering the same preset does not reapply it. This does not reset unrelated jump/speed settings.

QoS already contains jump-step collision logic matching the KisakCOD algorithm, including the native 18-unit jump step. The preset preserves that path; broader ledge/strafe and traversal parity is not yet verified or a complete COD4 physics port.

## First-Person Climbing

First-person traversal toggles now accept native camera mode `1`, including
when snapshot parsing selects it for the native body camera. `pm_climbFirstPerson 1` requests first-person
ladder/ledge/pipe cameras, and `pm_mantleFirstPerson 1` requests first-person
mantling. `0` preserves native traversal cameras; explicit `cg_thirdPerson 2`
takes precedence over both. This changes camera selection, not traversal
collision or animations. Verify entry, movement and exit on each traversal type.

## Weapon Switching

`pm_legacySwitching` is a replicated host-controlled boolean (default `0`)
for COD4-style weapon handling. `0` restores stock behavior. When enabled:

- Selecting the held weapon again while it is being put away ends the put-away
  animation, so the weapon is ready immediately.
- Switching while sprinting plays no switch animation. The sprint animation
  blends out through weapon animation `1` (force idle), and raise timing and
  spread updates are kept.
- Starting a sprint while working the bolt of a bolt-action weapon keeps the
  weapon state, timers and arm animation, so the bolt finishes.

Native validity checks still decide whether a switch or cancellation is
allowed. It replaces the short-lived `pm_weap_iw3switching` dvar.

## Throwing Knife

While the knife is held ready, reload, use or a weapon switch puts it away
without throwing it and without using it up. Release the throw key before
drawing it again. A hit always kills.

A thrown knife has a yellow outline. Pick it up with the use key, or set `cg_auto_pickup_knife 1` to
pick it up by walking over it. The host needs this client for the setting to work.

## Bullet Penetration

The stock game loads a table of penetration depths (`info/bullet_penetration_mp`) but never reads
it, so every bullet stops at the first player or wall. Project: Consolation applies the table as
*Call of Duty 4* does:

- A weapon's penetration class (small, medium or large) and the surface decide how deep a bullet
  can go. The shallower of the entry and exit surface counts.
- The bullet loses damage in proportion to the thickness it crossed, and stops when none is left.
- Medium and large classes, which include the sniper rifles, also pass through players and can hit
  the player behind. The small class stops at the first player.

The server decides damage, so the host needs this client. `com_bullet_penetrationEnabled 0` turns
penetration off.

## Melee

`bg_improvedMeleeLunge` is a server-replicated boolean, default `0` (stock QoS).
`bg_improvedMeleeLunge 1` replaces the native distance-times-scale launch speed
with COD4's distance-based `sqrt(2 * 1200 * distance)` launch. The shared
movement path applies it to server simulation and client prediction. It does
not widen hit range or targeting angles, change damage, or port COD4's entire
friction-timed charge state machine. Native QoS collision and subsequent
movement remain active. Verify player and bot melee on a listen server and
with remote clients before relying on the experimental option.

## Respawn

`scr_player_respawndelay` controls the player respawn wait in seconds, default `0`.
The native script fallback supplies zero when no value exists. Retail rule
initialization can create an external string with value/reset `5` before that
fallback runs; the DLL changes that initial stock registration to `0` as well.
Later console/script writes are not forced back to zero. The
client adapts the original QoS `_tweakables.gsc` getter to read this setting
live instead of its server-start cache; changes also shorten an already-running
player-delay wait. Negative values are treated as zero.
Restart the client after installing the DLL so scripts are compiled with the
adaptation. Custom disk `_tweakables.gsc` overrides retain their own behavior.
`scr_player_forcerespawn 1` bypasses the native use-button prompt, including an
already-running prompt. `0` retains manual spawning. For immediate automatic
respawn use `set scr_player_respawndelay 0` and
`set scr_player_forcerespawn 1`. With killcam inactive, zero delay also skips the
death-camera hold after one server-frame yield needed to finish the death callback.
Team-wave waits, active killcam, limited-life modes and native mode-specific
respawn overrides remain separate policies. Custom disk `_globallogic.gsc`
overrides retain their own behavior. These controls adapt the built-in scripts;
users do not need to install their own scripts.

## Killcam

`sv_allowKillcams` is a server-owned boolean, default `1`. It enables the
existing QoS archived-snapshot killcam through its built-in `_killcam.gsc`;
it does not introduce a separate replay recorder. Console changes apply during
the match, and `sv_allowKillcams 0` also ends an active killcam through native
cleanup. Native eligibility rules, archive availability, skip input and
round-end limits remain in force. Custom disk `_killcam.gsc` overrides keep
their own policy. Restart with the updated DLL before testing script changes.
For immediate respawn without watching a killcam, additionally use
`set sv_allowKillcams 0`. Replay and its HUD require runtime verification;
the archive writer and replay consumer have been verified in the QoS PC binary.

## Noclip Movement

While `noclip` is enabled, hold your existing jump binding to ascend and crouch
binding to descend. Holding both cancels vertical input. No new binds or dvars
are required. Movement follows the camera's up axis, matching the COD4 noclip
path; native speed scaling, friction and acceleration remain in use. Normal
walking, jumping, crouching and UFO movement are unchanged.

`pm_noclipScale` multiplies noclip movement speed in every direction, including
jump/crouch movement. It is saved, defaults to `1`, and accepts `0` to `20`.
For example, `pm_noclipScale 0.5` halves speed and `pm_noclipScale 2` doubles it.
`0` removes movement acceleration; existing momentum still slows through native
friction. Walking and UFO speed are not affected.

The QoS PC 1.1 patch restores vertical input at two noclip-only calculation
sites, guarded by expected instruction bytes. Verify ascent, descent, both
buttons together, diagonal movement and normal movement after leaving noclip.

## Third-Person Camera

`cg_thirdPerson` retains its native cheat protection and default, but accepts integer modes `0` through `2`:

- `0`: native first-person selection.
- `1`: native QoS third-person/body-camera behavior.
- `2`: classic IW3-style trailing camera, using QoS's retained distance, angle and collision-trace implementation rather than the body-bone camera. Adjust `cg_thirdPersonRange` and `cg_thirdPersonAngle` as usual.

Mode `2` is implemented in source but still requires a rebuild and in-game testing. Check camera collision near walls, stance transitions, switching all three modes, and map restart. It is not an independent free camera or a complete replacement of QoS's special cameras.
