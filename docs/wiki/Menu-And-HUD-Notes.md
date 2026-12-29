# Menu And HUD Notes

> Technical notes for developers and testers. Players: see [Video And Performance](Video-And-Performance.md) and [Commands](Commands.md).

## Scaleform frontend recovery

`sf_restart` resumes QoS's saved native frontend movie play state and requests
the multiplayer main menu. Use it from the console if returning from a match
or disconnect leaves an empty/unresponsive frontend. Close the console afterward.
It clears pending custom menu routes and does not automatically reopen System Link.

The command is restricted to a disconnected frontend with a ready native movie
and no running local server. It does not disconnect a match, restart the renderer,
recreate the GFx heap, or change profiles/session settings. This is a manual recovery
adapter, not a confirmed repair of the transition bug; test recovery with a rebuilt
client DLL. Neither command reconstructs the ActionScript loader or restores an
initial-state snapshot; the native resume operation only restores play/pause state.

The frontend transition repair is separate from this recovery command. Native
`startInAnimASAP` now retains a pending destination when its movie has not loaded;
`ScreenLoader.onLoadInit` completes that handoff only for the current destination
after the outgoing animation ends. Missing cache entries no longer count as loaded.
The initial screen and explicit suppressed-Out requests own their handoff directly:
there is no outgoing timeline to signal completion. Already-cached screens start
immediately; asynchronous screens retain their destination for `onLoadInit`.
Superseded navigation cannot activate an old screen. After a match the frontend
starts directly on the screen the match came from, without showing the main menu
first: the Steam lobby (`mpxblobbymatch`) while it is still active, otherwise
`mpxblivemain` for a public match, otherwise `mpsyssetup`, the
System Link Create Game screen with Start Match, Select Map, Select Game Mode
and Match Options. Opening that screen refreshes map/mode fields; it does not
activate Start Match. PC `mpsyslink` is only the Create/Join Option popup, not
the lobby and not a separate `mpsyslink.swf`. Requesting it as a movie plays the
main menu's Out animation and leaves an empty destination marked `Loading`.
Navigation to the same screen name is skipped only when that screen is visible,
interactive and has completed its incoming animation—not when a hidden or
deactivated clip merely retains the requested name.

Deploy the updated client DLL and synchronized embedded/loose frontend movies.
Do not assume a script-only `patch_consolation.ff` contains repaired movies:
inspect its rawfile inventory before relying on it as a frontend override.
`tools/patch_scaleform_transitions.py` updates all embedded class copies without
replacing menu settings or controller art. `tools/package_scaleform_patch.py`
preserves existing patch rawfiles when adding the repaired movie bundle.
If movies are embedded in `common_consolation.ff`, refresh that zone with
`tools/package_controller_resources.py` after changing the loose release bundle.
Its embedded rawfiles must match `required_files/consolation/scaleform` byte for
byte. Either source may resolve and cache first during startup, so updating only
the embedded zone or only the loose files can leave an old movie resident even
with a current DLL. Synchronize the installed `consolation/scaleform` directory
as well as the zone, then fully restart the game to discard cached movies.
`tools/test_build_common_consolation.py` checks this packaging invariant.
Use `--initial-load-only` with the transition patcher to upgrade a bundle that
already contains the previous asynchronous handoff fixes.
Verify ordinary match completion, manual disconnect, and repeated host/join
cycles without invoking `sf_restart`. Compilation/read-back and event-order
tests do not prove that every GFx runtime return path is repaired.

`sf_status` prints the resident frontend's current/destination screen, pending
load, Out-animation flag, readiness, visibility, controller activation and frame
numbers. It also reports the System Link loader cache entry and destination clip
name, loaded frames, timeline position and controller activation, distinguishing
a pending load from an initialized clip that never became interactive.
It is read-only and does not restart the movie. Use its output when
reporting a frontend that freezes at the end of an animation.

## Native Main Menu

The stock GUIDE help text is “Join the Discord for Project: Consolation updates!” and Windows LIVE is labeled PLAY ONLINE. The stock-movie patch removes Single Player and the visible Quit Game entry. Escape at the multiplayer root opens the existing native Yes/No quit popup; cancellation returns to the underlying menu and Yes retains the stock quit action. Options and lobby back navigation are unchanged. Install the complete bundled native menu set described above, keeping rollback copies, and fully restart the game. These files modify the stock movies; they do not install the experimental `.menu` frontend.

Stock Scaleform menus are used when the custom `.menu` definitions and main-menu `.gfx` override are not installed. The stock GUIDE item is relabeled DISCORD and its native `xshowguideui` command opens the community invite in the default browser. Other stock labels, actions and layout are preserved. This source change requires a rebuilt client and restart; already-loaded movies remain cached. To temporarily restore stock menus, move the custom assets outside the game directory and keep a rollback copy—no opt-in switch is required. Avoid reinstalling the custom assets when testing the stock menu.

DLL post-build deployment no longer copies experimental menu assets automatically. Regenerate existing Visual Studio projects after this deployment change so their old post-build steps cannot reinstall those assets. Custom menu sources remain available for manual installation later.

Development implementation; the matching client must be rebuilt and the menu files installed before testing.

`consolation/menu/ui_mp/main.menu` defines five horizontal navigation tabs and two play cards. ONLINE PLAY opens the custom matchmaking/private-match hub; LOCAL PLAY opens the custom create/join hub. Campaign has been removed. DISCORD opens the community invite in the default browser. The right-aligned logo has 65% opacity; native black fills at 35% opacity dim the background video and preview images without a black PNG.

The focus/action/dialog pattern follows the [COD4 Mod Tools main menu](https://github.com/promod/CoD4-Mod-Tools/blob/master/raw/ui_mp/main.menu). Syntax references: [OpenAssetTools](https://openassettools.dev/asset/menu/structure.html) and [Quake III menu guide](https://icculus.org/~phaethon/q3tamenu/q3tamenu-1.html). Definitions are expanded rather than importing unsupported macros or expressions.

Slideshow backgrounds select `consolation/images/preview_mp_*.png` (or `preview_sp_*.png` for the corresponding special background). They preserve aspect ratio, move only right within a fixed inset preview rectangle, advance every eight seconds, and crossfade for 1.5 seconds. Labels and controls are painted above the preview. Missing images leave the panel intact.

`lobbies.menu` supplies seven custom pages: online/local hubs, private/System Link lobbies, settings, map selection and game-mode selection. Online Play retains Create a Class, statistics, invites and private-match actions. Player panels use the native party-name feeder (`25`) inside a bordered list, with QoS's native signed-in-player fallback. This is not a fabricated roster or a replacement online service. Session initialization, sign-in and match ownership remain native.

Map selection uses QoS feeder `1`; game modes use feeder `29`. Their native selection handler updates `ui_mapname`/`ui_mapname_text` and `ui_gametype`/`ui_gametype_text`, respectively. The ABI field is a float at item offset `376`, not an integer; listbox union data also requires `dataType == 6`. `execKeyInt` supplies native Enter/keypad-Enter handlers so moving through a list does not accidentally confirm or join. Matchmaking playlist selection, loadouts, statistics and advanced rules retain their native screens. The selected-map lobby background resolves `preview_mp_<ui_mapname>.png` and makes a slow, eased two-minute right/left round trip; the main-menu card slides remain right-only. A 35% black fill dims both without an opaque bitmap.

Mode display files use their first token as the localization reference; subsequent fields such as `team` and `maxPlayers` are not part of the label. Labels resolve through the loaded game language. The internal `MENU` mode is visible only with a Debug client DLL, including after native UI list reloads. Release clients filter it by ID without hiding the last playable mode. Feeder count, text and selection bounds use the same full list.

Button actions play `ui_pause_select`, focus changes play `ui_pause_updown`, and Escape plays `ui_pause_back` through QoS's native menu `play` command. These aliases match the shipped PC Scaleform shared-library actions rather than names borrowed from another game.

`sf_enable` is zero while a managed custom screen is active so the original background video can remain visible. Native destination screens temporarily re-enable Scaleform; returning reopens the corresponding custom root or host screen. Escape at the main menu opens quit confirmation. Escape in a hub returns to the root; leaving an online host lobby also uses native party cleanup. `cslMenuRoute main` is a recovery route, while `leave` performs online lobby cleanup first.

Custom frontend pages close when the client begins connecting/loading and stay closed during gameplay, even if `sf_current_menu` still reports the previous lobby. The native return-to-main-menu transition enables the custom frontend again. Loading screens, HUDs and native pause menus are not replaced by this lifecycle guard.

Native decorations do not take button focus. PNG materials use private copies of the engine's 2D pipeline. `reloadMenus` rescans definitions only after they are closed. The parser, crop/fade timing, menu layout, Escape behavior, LIVE sign-in, host/guest permissions, return transitions, and display scaling require verification with the rebuilt client. Never treat a successful screen transition alone as proof of a valid party or match.

The optional legacy disk browser `csl_serverbrowser` uses native feeder `2` and
the custom LOCAL PLAY return route. The current Scaleform `mpsysjoin` browser
retains its original four-column layout and consumes the Steam browser snapshot
when available; see the Steam section above. Its online entry has its own return
route. Do not confuse legacy native discovery with the new Steam provider.

Loadouts opened from the System Link host (including its settings tab) go directly to QoS's native `mpcustomloadout` class editor using local sign-in, rather than the LIVE-gated `mploadout` shop wrapper. Online and private-online lobbies retain the original LIVE route. This does not introduce separate loadout storage or unlock equipment; native profile ownership still applies. Returning to the frontend restores the originating custom lobby. This routing change requires a rebuilt DLL and in-game validation.

## Game Settings: FOV and FPS

Game-mode selector labels use the loaded language's native StringEd translations
for retail, custom/title-storage and appended mode rows. Quoted or `@`-prefixed
references are normalized before lookup; literal custom names remain literal.
This is a client code fix and requires rebuilding/restarting the DLL, not
replacing gametype scripts in `patch_consolation.ff`.

Options → Gameplay (Game Settings) includes native **FOV** and **MAXIMUM FPS** sliders with visible numeric values. FOV selects 65–160 degrees in steps of 5. Maximum FPS selects 30 (NATIVE), 60, 85, 125, 250, 333, or 0 (UNLIMITED). FPS help warns that going over 333 FPS may break physics. Mouse dragging, keyboard arrows and controller navigation use the stock slider handling.

**HORIZONTAL SAFE AREA** and **VERTICAL SAFE AREA** use the same native slider
handling with integer percentages from 0 to 100 in steps of 5 (default 85).
They control `safeArea_horizontal` and `safeArea_vertical`; console values remain
fractions (for example, `safeArea_horizontal 0.85`). Both are saved and apply to
the in-game HUD without changing front-end menus or overlays.

Both controls apply immediately and use the saved, non-cheat `cg_fov` and `com_maxfps` dvars; no video restart is needed. Graphics retains its FPS control. Console values outside these presets are not rewritten merely by opening Game Settings; adjusting a slider selects a preset.

Ship both `common_consolation.ff` (menu movies/controller art) and `patch_consolation.ff` (gameplay scripts) under `consolation/zone/`. The script zone contains namespaced adaptations of retail respawn, killcam, match-clock and System Link money scripts, plus authored ambience source/placement inputs for all 12 retail MP maps. Namespaced lookup prevents later map-zone loading from replacing fixes. Explicit loose gametype overrides still take priority. Ambience retains runtime sound-alias validation rather than blindly enabling all CreateFX content. Install the matching client DLL and restart; regenerating assets alone does not update the lookup hook.

`tools/package_patch_consolation.py` packages scripts from the local retail zone directory through the standalone `tools/patch_gameplay_scripts.cpp` asset transform utility. It rejects unsupported script anchors and existing output paths, and verifies the compressed fastfile by reading it back. Nightly packaging requires and hash-checks both zones; ordinary local builds do not generate a nightly.

## HUD style

`ui_hudStyle console` shows the in-game HUD in the style of the Xbox 360 version;
`ui_hudStyle pc` (default) returns to the PC one. The change is immediate and saved.

The 360 multiplayer HUD places its ammo, compass, objective and score elements
like the PC version, so two things change: the lettering (the six text fonts, with
their own glyph sheet and sizes) and the hint shown while aiming through a scope,
which PC moves 10 units left and 40 up. Menus outside the HUD keep the PC font. The
font is part of the client DLL (`required_files/console_font.bin`), so no extra file
is needed. A font whose letters differ from the console's, as in some languages,
stays as it is.

## Settings in the menus

Options → Gameplay (Game Settings) also exposes FOV (`cg_fov`) as a native
integer-valued slider from 65 to 160 in steps of 5, and MAXIMUM FPS
(`com_maxfps`) as a native preset slider: 30 (NATIVE), 60, 85, 125, 250,
333, 0 (UNLIMITED). Unlimited warns that exceeding 333 FPS may break physics.
These saved non-cheat controls apply immediately, without a renderer restart.
Opening the menu does not replace custom console values; changing the slider
selects a supported menu value. The console FOV domain remains unchanged.

Game Settings also contains **HORIZONTAL SAFE AREA** and **VERTICAL SAFE AREA**
sliders. Their visible integer percentages run from 0 to 100 in steps of 5
(default 85), writing `safeArea_horizontal` / `safeArea_vertical` as fractions
from 0 to 1. They apply immediately to HUD bounds and are saved; front-end menus,
the watermark and version overlay are not shifted. Very small values can crowd
HUD elements together.

The native in-game pause menu exposes the same controls under **GAMEPLAY**.
Opening it preserves custom console values; moving FOV or safe-area sliders
snaps to five-unit steps. The FPS slider selects the same seven presets.
**CONTROLS → CONTROLLER** exposes supported button/stick layouts, sensitivity,
inversion, rumble, inner/trigger deadzones, icon selection, reset, and the
original controller picture. Its picture follows `ui_controllerIcons` and
the resolved Xbox/PS3 family from automatic detection.

The pause menu's **GRAPHICS** page stages renderer changes until Apply and
asks **EXIT WITHOUT SAVING?** before discarding changes. It uses the retail
texture presets and the real `r_vsync` presentation control; rollback dvars
are not additional V-Sync controls. These source additions require regenerating
the project, rebuilding the client, and an in-game layout/navigation test.

Apply or discard other pending video changes before resetting window position.
Menu-generator changes require regenerated menu movies, not just a rebuilt DLL.

## Native video options

The patched stock video menu uses the native Apply and Keep/Restore confirmation flow. It adds Display mode (Fullscreen, Fullscreen Windowed, Windowed), Maximum FPS presets (30 Native, 60, 85, 125, 250, 333, 0 Unlimited), and 1x/2x/4x/8x/16x anisotropic filtering. Selecting 0 displays a warning that going over 333 FPS may break physics. V-Sync retains its stock toggle. AA requests are Off/2x/4x/8x/16x; unsupported extended requests fall back to a supported color-and-depth sample mode. `gfxinfo` reports the actual result, which can differ from the requested menu value.

Display mode uses the existing `r_fullscreen` and `r_borderless` dvars: `1/0` is exclusive fullscreen, `0/1` is fullscreen windowed, and `0/0` is bordered windowed. Fullscreen windowed uses the complete monitor nearest `vid_xpos`/`vid_ypos`, including the taskbar area. Scene and display buffers use the monitor resolution; the resolution selector applies to the other two modes. For lower-end hardware, a smaller bordered window may be cheaper than desktop-resolution borderless mode. A console `com_maxfps` or filtering value outside the menu presets is retained as a Custom entry. Opening the menu does not change it. AF controls both `r_texFilterAnisoMin` and `r_texFilterAnisoMax`; native material policy and hardware clamping are retained.

Install all nine bundled native menu files under `consolation/scaleform/`, preserving rollback copies, then fully restart the game. These are `cmfrontend.gfx`, `MpMainMenu.gfx`, `cmsharedplatform.gfx`, `pcsharedlibrary.gfx`, `CmOptions.gfx`, `cmoptionsgraphics.gfx`, `cmaftervidrestart.gfx`, `CmOptCntlr.gfx` and `mpcustomloadout.gfx`. The frontend bootstrap constructs the menus before the first screen loads, so the bootstrap and companion files must be installed together. The graphics layout moves the settings divider and help down while preserving the native bottom separator, title and footer. The release copies live under `required_files/consolation/scaleform/`; nightly packaging requires all nine and checks their archived hashes. DLL-only post-build deployment remains unchanged. No D3D9Ex backend or performance-default changes are enabled by this patch.

The video row is labeled V-Sync and uses native `r_vsync` apply/revert behavior. QoS PC registers this single VSync control at `0x103AF210`; the presentation parameters routine at `0x103BCFB0` reads its boolean to select synchronized or immediate presentation. `sf_revertvalues_r_vsync` is native confirmation rollback storage, not a second renderer control. No nonexistent VSync aliases are registered. Apply changes to restart the renderer. The native Escape footer reads QUIT on the multiplayer main menu and BACK elsewhere. Submenus go back, while the multiplayer root opens the native Yes/No quit confirmation without immediately exiting. Set Optimal Settings has native separators aligned with its row edges; APPLY and the help text have separate space, and the bottom footer separator remains intact.

Leaving Graphics with pending changes opens the native **EXIT WITHOUT SAVING?** Yes/No popup. No or Escape returns to Graphics with pending selections intact; Yes discards those selections and returns to the previous menu without applying settings or restarting the renderer. Leaving with no pending changes goes back directly. The existing Apply and post-restart Keep/Restore confirmations remain unchanged.

The PLAY ONLINE help text is “Play online multiplayer.” The shared button-list Escape dispatcher intercepts the main menu before its native empty-stack guard, opening the existing quit confirmation instead of ignoring Escape. Other screens retain their native Back behavior. Archive verification does not replace an in-game check after restart.

The Discord help text reads “Join the Discord for Project: Consolation updates!” Controls includes a Controller tab immediately below Multiplayer, using the native Controls screen. Its ordering is adapted from [IW4x's gamepad menu](https://github.com/iw4x/iw4x-rawfiles/blob/main/iw4x/iw4x_00/ui_mp/pc_options_gamepad.menu), with this project's actual dvars: enablement (`gpad_enabled`), inversion (`input_invertPitch`), stick layout (`gpad_sticksConfig`), button layout (`gpad_buttonsConfig`), sensitivity level (`gpad_sensitivity`), sensitivity multiplier (`input_viewSensitivity`), inner/outer stick deadzones, and menu stick threshold (`gpad_stick_pressed`). Changes take effect without a renderer restart. Selecting a button preset reapplies controller bindings through `bindgpbuttonsconfigs`; it does not replace keyboard/mouse bindings. Default/Tactical and their Alt variants are exposed; selecting Tactical swaps melee/stance, while Alt swaps grenade shoulder buttons. Stick presets are Default, Southpaw, Legacy, and Legacy Southpaw. Opening the tab does not reset custom bindings. Feedback and cheat-protected aim settings are not exposed as working user options.

New setting labels and values use uppercase, including CONTROLLER and V-SYNC. The decorative P99 plane is hidden only in the Controls movie; binding rows, native panels and other screens are preserved.

Native LOADOUT now opens the class editor directly. A shopping-bag STORE tab labeled 0 sits to the left of class 1. Click it, or cycle left from class 1 with Page Up / `[` and confirm with Enter, to open the native store. Store navigation is separate from the six real profile classes; it never writes class 0. Returning from the store restores the class editor. Existing equipment selectors, purchase rules and profile storage remain native. Verify mouse, keyboard and controller navigation, purchases, cancellation and persistence after restarting.

After rebuilding and restarting, test all three modes, Alt-Tab, repeat Apply/Keep, reject a change with No and with the timeout, reopen video options, and relaunch with saved settings. Compare `gfxinfo` before/after AA and AF changes. Test both fullscreen and windowed sample support; do not assume a menu request proves the device accepted it. These source changes require runtime validation.

## In-game video menu adapter

`cslIngameVideo <action>` is the native pause menu's staged-video adapter.
Normal use is **Pause → GRAPHICS**, not manual console invocation. Supported
actions are `begin`, `mode`, `quality`, `display`, `aa`, `aniso`, `vsync`,
`shadows`, `lights`, `textures`, `models`, `marks`, `position`, `apply`, `exit`,
and `discard`. `begin` snapshots the current values; adjustments remain
pending until `apply` sets the dvars and requests a native renderer restart.
`position` stages `vid_xpos=0` / `vid_ypos=0`; it also requires Apply.
`exit` opens an Exit Without Saving confirmation when pending values differ,
and `discard` leaves engine values unchanged.

## Menu background, pickers and System Link balance

`ui_menuWineTint 1` requests a wine-red background movie matching the launcher's
original `#952F48` accent; `0` restores the native movie colours. The video
adapter colours the visible native cinematic draw as well as Scaleform's
separate offscreen video copy, rather than painting a solid rectangle over the
flag. The visible draw is restricted to the frontend `bink_bkg_loop_1` movie
and its native cinematic material; other cinematics are unchanged. Native alpha
and transition fades remain unchanged.
The existing gray information-strip artwork and its installed transparency are
not modified by this source change. Text, orange selection highlights, map
previews and gameplay are not recoloured. The saved setting defaults to enabled.
Rebuild the client to apply the adapter/palette changes; a launcher-only build
does not update the game DLL. Complete background appearance and transitions
remain pending runtime confirmation. The console reports the guarded
`visible menu cinematic tint installed` hook and `visible menu cinematic: tint=1`
when that draw is tinted. An `offscreen Scaleform video adapter active` message
alone does not verify the visible background.

The tall left gray gradient is authored at one-quarter of its original alpha
strength, independently of the wine tint and horizontal information panels.
The same shape is softened in loadout, weapon store, online/playlist menus,
party and private/match lobbies, and System Link join/setup/map/mode/options
screens. The asset generator audits retail `ui_mp.ff` as well as customized
loose and embedded movies, so screens without previous overrides are covered.
Deploy the matching loose movie set and `patch_consolation.ff`, then fully
restart the game to discard cached artwork; these asset changes need no DLL rebuild.

The System Link/private-lobby gamemode picker displays up to 12 modes per page.
Page Up/Down changes pages when more modes are available. The server browser's
first column is labelled **Server Hostname**, not Gamertag.

The online playlist picker fits 14 entries in its original list area without a
scrollbar. Up/Down navigates all entries; Left/Right or Page Up/Down jumps by 14.
Rows are never enlarged beyond their authored size and remain above the footer.
`Camille Moshpit` rotates all four maps across Conflict, Team Conflict,
Bond Versus, Bond Evasion, Golden Gun, Territory Control, Classic, and Gun Game.
It is excluded from automatic Quick Match. Entries for DLC maps that are not
installed are skipped, and the playlist is hidden when none of them are.

With the local XLive shim installed, offline mode retains QoS's native `mpdata` loading and session-end saving through the shim's local title storage. The System Link script adaptation permits the existing money award/read path; other ranked-only statistics remain ranked-only. It does not create an online leaderboard service or bypass Store purchase rules.

After rebuilding, verify this with two machines: note each player's starting balance, earn money in a System Link match, finish the match normally, then restart and check that each balance persists independently. Source/script regression tests are not proof that the full runtime session and storage transitions work.

## Killcam and flash HUD behavior

The packaged killcam script places the countdown 12 virtual pixels lower and
shows `Killed by NAME` above it, resolving the actual attacker entity. The label
is a live, non-archived foreground element and is destroyed with the other
killcam elements. The native damage-feedback hitmarker remains archived, but
uses the foreground pass so recorded killer hits remain visible while the
ordinary gameplay HUD is hidden. Chat retains its existing replay drawing path.
The marker uses a zero-position center/middle origin rather than signed
half-size offsets, keeping its center on the crosshair in archived snapshots.

The DLL suppresses the native crosshair/friendly-name drawing pass during the
same flash state tested by QoS's `Flashbanged()` menu expression. It does not
disable all HUD elements, alter shellshock duration, or change spectator names.
The guard reads native game time as a scalar, including valid time zero, and
only examines screen-blend parameters while the effect is active.
Install the matching `patch_consolation.ff`, rebuild the DLL, and restart to
validate replay hits, label cleanup, and name suppression/recovery after flashes.

## Text chat and killcam HUD

The default chat keys are **T** for all-chat (`chatmodepublic`) and **Y** for
team-chat (`chatmodeteam`). The old T/team + Y/public pair is migrated after
config loading; custom and unbound keys are left alone. To explicitly select
these bindings, use `bind t chatmodepublic` and `bind y chatmodeteam`.

During killcam, native chat messages remain visible while normal gameplay HUD
is suppressed. The match clock uses the live, non-foreground HUD pass rather
than a killer's archived clock. The killcam's own countdown remains visible.
Verify both receiving chat during replay and restoration of the normal clock
after respawning; source/contract tests are not an in-game rendering test.

## Ammo warning

The native ammo warning keeps the binding-aware Reload prompt when reserve
ammo exists. Without reserve, it displays pulsating yellow **LOW AMMO** while
the clip has rounds, and red **NO AMMO** when the clip is empty. Native weapon,
reload-state and HUD visibility checks remain authoritative.
