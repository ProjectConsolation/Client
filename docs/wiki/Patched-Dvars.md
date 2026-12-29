# Patched Dvars

Settings that Project: Consolation unlocks, changes or adds. Type `<dvar> <value>` in the [console](Console.md) to change one, or `seta <dvar> <value>` to save it. `dvarDump` lists every setting in the game.

Some groups have their own page:

- [Movement And Gameplay](Movement-And-Gameplay.md): `pm_`, `bg_`, respawn and killcam settings
- [Video And Performance](Video-And-Performance.md): display mode, anti-aliasing and FPS
- [Controller Support](Controller-Support.md): `gpad_` settings
- [Bots](Bots.md): `bot_` settings
- [Discord Rich Presence](Discord-Rich-Presence.md): `cl_discord` settings
- [Commands](Commands.md#related-settings): Steam settings

## Dvar List

| Name | Description | Default / Range |
| :--- | :--- | :--- |
| `r_fullscreen` | Made saved and writable so fullscreen behavior can be controlled more reliably and does not get forced back as aggressively by the stock game. | N/A |
| `com_maxfps` | Saved, writable, and not cheat-protected; repaired after native re-registration. Controls the frame rate cap. | N/A |
| `vid_xpos` | Made saved and writable. Controls the window position in windowed mode. | N/A |
| `vid_ypos` | Made saved and writable. Controls the window position in windowed mode. | N/A |
| `developer` | Registered with a `0` to `2` range. Enables the game's development environment behavior and is mainly useful for debugging or internal-style testing. | `0` to `2` |
| `g_speed` | Saved integer dvar. Controls player movement speed. | Default: `210` |
| `pm_noclipScale` | Saved speed multiplier applied only to noclip, including jump/crouch vertical movement. | Default: `1`, Range: `0` to `20` |
| `jump_height` | Saved float dvar. Controls the maximum jump height used by the player movement code. | Default: `41` |
| `cg_fov` | Saved, writable, non-cheat float dvar. Controls the field of view angle in degrees. | Default: `65`, Range: `0` to `160` |
| `cg_fovScale` | Saved, writable, non-cheat float dvar. Applies a multiplier to the base field of view. | Default: `1`, Range: `0` to `2` |
| `r_lodScale` | Saved float dvar. Adjusts level-of-detail distance. Higher values can keep more detail visible at range. | Default: `0`, Range: `0` to `3` |
| `input_viewSensitivity` | Saved float dvar. Controls mouse sensitivity. | Default: `1.0`, Range: `0.01` to `30.0` |
| `m_rawInput` | Saved boolean dvar. Enables raw mouse input handling. See [Patched Raw Input](Patched-Raw-Input.md). | Boolean |
| `r_borderless` | Saved boolean dvar added by Project: Consolation. When used with windowed mode, this removes the normal window border. | Boolean |
| `ui_smallFont` | Saved float dvar. Adjusts the small UI font scale. | Range: `0` to `1` |
| `ui_bigFont` | Saved float dvar. Adjusts the large UI font scale. | Range: `0` to `1` |
| `ui_extraBigFont` | Saved float dvar. Adjusts the extra-large UI font scale. | Range: `0` to `1` |
| `cg_overheadNamesSize` | Saved float dvar. Adjusts the size of overhead player names. | Default: `0.5`, Range: `0` to `1` |
| `cg_overheadNamesFont` | Saved, cheat-protected font selector: `0` native, `1` normal, `2` big, `3` small, `4` bold. Missing fonts fall back to native. Retains the native subtle drop shadow. | Default: `2`, Range: `0` to `4` |
| `cg_drawWatermark` | Saved boolean dvar added by Project: Consolation. Draws the unshadowed Project: Consolation watermark at the top-right edge. | Default: `1` |
| `cg_drawVersion` | Saved boolean dvar added by Project: Consolation. Draws the blue build-version string on the bottom status line. | Default: `1` |
| `cg_drawVersionX` | Saved horizontal position from the left edge for the version string. | Default: `50`, Range: `-1024` to `1024` |
| `cg_drawVersionY` | Saved inset from the bottom edge for the version string. | Default: `17`, Range: `-1024` to `1024` |
| `cg_auto_pickup_knife` | Saved boolean dvar added by Project: Consolation. Picks up [throwing knives](Movement-And-Gameplay.md#throwing-knife) by walking over them. The host needs this client. | Default: `0` |
| `cg_drawOrigin` | Draws live player origin and velocity below the active `cg_drawFPS` block. | Boolean |
| `cg_drawMaterial` | `0` disables material diagnostics; `1` retains the stock material, surface, and contents labels; `2` adds the resolved render material's techset and texture/image bindings below them, using the same native diagnostic font, size and screen placement. Preserves the native trace and cheat protection. Replaces the separate `cg_drawTechset` toggle. | Integer (`0`-`2`) |
| `cg_drawFPS` | Saved debug overlay mode. `1` draws FPS only; values `2` and higher draw the standard three-line FPS, frame-time, and triangle block. | `0` to `7` |
| `cg_drawMemInfo` | Saved live memory overlay, centered at the right edge. Mode `1` shows working, private, peak, then a blank line and free process address space in MB. Mode `2` reproduces the native `meminfo` hunk, physical-memory, and high/low zone breakdown; mode `3` shows those same quantities in bytes. Memory pressure is colored yellow/red. | Default: `0`, Range: `0` to `3` |
| `cg_debugInfoCornerOffset` | Default value corrected to `0 0`. Affects the corner offset used by some debug-style HUD info such as `cg_drawFPS`. | Default: `0 0` |
| `safeArea_horizontal` | Saved horizontal safe-area fraction used by HUD screen placement. | Default: `0.85`, Range: `0` to `1` |
| `safeArea_vertical` | Saved vertical safe-area fraction used by HUD screen placement. | Default: `0.85`, Range: `0` to `1` |
| `ui_hudStyle` | Style of the in-game HUD. `console` uses the lettering of the Xbox 360 version and its position of the scope hint; menus are not changed. Applies immediately and is saved. | Default: `pc`, Values: `pc`, `console` |
| `r_legendsBloom` | Draws the original glow of maps ported from Legends (`mp_icehotel`). `0` uses the stock glow. | Default: `1` |
| `monkeytoy` | Registered as writable. Useful for modding and development-oriented workflows where the stock restrictions are not wanted. | N/A |
| `g_debugVelocity` | Custom debug boolean dvar. Prints velocity-related debug information to the console. | Boolean |
| `g_debugLocalization` | Custom debug boolean dvar. Prints information about unlocalized strings to the console. | Boolean |
| `bot_maxHealth` | Cheat-protected integer dvar. Initialized from `scr_player_maxhealth` per server; later edits apply on each bot’s next respawn. | Fallback: `100`, Range: `1` to `1000` |
| `cg_vm_fov` | Saved field of view for the weapon only. `0` keeps the stock behavior; `65` to `100` is useful. | Default: `0` |
| `r_blur_extra` | Saved boolean dvar. `0` turns motion blur off. | Default: `0` |
| `cl_drawping` | Saved boolean dvar. `1` shows the ping as a number in the scoreboard. | Default: `1` |
| `ui_scorePopup` | Saved boolean dvar. Shows the XP you earn for a kill in public matches. | Default: `1` |
| `ui_menuWineTint` | Saved boolean dvar. Red menu background video; `0` restores the original colours. | Default: `1` |
| `con_outputHeightScale` | Saved height of the large console output pane. | Default: `0.72`, Range: `0.2` to `0.98` |

## Notes

- Dvar lookup uses QoS' locked native lookup. Client registration uses the
  native find-or-re-register path instead of allocating a second entry for
  an existing name. The periodic UI override callback updates existing
  variables only; the native 3,000-dvar limit is not increased.
- Native boolean writes to the extended `cg_thirdPerson` integer are adapted
  to `0`/`1`. Console mode `2` remains available, and native protection and
  domain checks still apply. These changes require runtime regression testing
  in both normal GFWL and optional offline mode after rebuilding.

- Some of these dvars are stock dvars that have been made writable or saved.
- Some are custom dvars added by Project: Consolation.
- A few are mainly intended for testing, debugging, or modding.
- Not every patched dvar is guaranteed to behave perfectly in every mode.
- If a value seems unstable, gets reset by the game, or causes odd behavior, return it to a safer default and test again before assuming the feature itself is broken.
