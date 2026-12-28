# Video And Performance

Most settings are under **OPTIONS > GRAPHICS** and **OPTIONS > GAMEPLAY**, and in the pause menu. Graphics changes take effect when you choose Apply.

## Quick Settings

| I want | Menu | Console |
| :--- | :--- | :--- |
| higher FPS limit | GAMEPLAY > MAXIMUM FPS | `seta com_maxfps 125` |
| wider view | GAMEPLAY > FOV | `seta cg_fov 80` |
| borderless fullscreen | GRAPHICS > DISPLAY MODE | `seta r_fullscreen 0`, `seta r_borderless 1`, `vid_restart` |
| no V-Sync | GRAPHICS > V-SYNC | `seta r_vsync 0`, `vid_restart` |
| smoother edges | GRAPHICS > ANTI-ALIASING | `seta r_aaSamples 4`, `vid_restart` |
| HUD closer to the edges | GAMEPLAY > SAFE AREA | `seta safeArea_horizontal 1`, `seta safeArea_vertical 1` |
| another resolution or ultrawide | | [Ultrawide Support](Ultrawide-Support.md) |

More than 333 FPS can break the game's physics, so avoid the unlimited setting.

If a video setting goes wrong, use `seta r_aaSamples 1` and `vid_restart`. `gfxinfo` and `videoInfo` show what is really active.

## Weapon Position, Blur And Ping

- `cg_vm_fov <degrees>`: saved viewmodel-only FOV, `0` (default) retains stock behavior. Use `65`–`100` to adjust weapon framing without changing world FOV. Native ADS zoom is retained; valid nonzero range is 1–160 degrees.
- `r_blur_extra <0|1>`: saved toggle, default `0`. Disables the common motion-blur pass, including normal camera motion, falling, and cover dash. `1` restores the stock motion-blur rules. Flashbangs, damage effects, depth of field, and menu blur are unchanged.
- `cl_drawping <0|1>`: saved toggle, default `1`. Shows numeric ping in the Tab scoreboard; `0` restores the stock connection bars. Uses the native scoreboard ping value.

## Menu Options

The stock Graphics menu exposes these console settings; Apply uses the native
renderer restart and Keep/Restore confirmation flow:

| Dvar | Menu control |
| --- | --- |
| `r_fullscreen`, `r_borderless` | DISPLAY MODE: FULLSCREEN, BORDERLESS FULLSCREEN, WINDOWED |
| `r_aaSamples` | ANTI-ALIASING; the accepted hardware mode can be lower than the request |
| `r_texFilterAnisoMin`, `r_texFilterAnisoMax` | ANISOTROPIC FILTERING changes both |
| `r_vsync` | V-SYNC |
| `vid_xpos`, `vid_ypos` | RESET VIDEO POSITION confirmation sets both to 0 and restarts the renderer |

## Anti-aliasing and texture filtering

On the verified QoS PC 1.1 build, `r_aaSamples` accepts `1` through `16`.
`1` disables MSAA; higher values request that sample count. The default stays
`1`, and the dvar remains saved and latched. Apply with `vid_restart`, for example:

```text
seta r_aaSamples 8
vid_restart
gfxinfo
```

Requests of `1` through `4` retain the stock selector. Higher requests check
both A8R8G8B8 and QoS's selected depth format, descending to a supported count
or disabling MSAA if none works. Extended requests use quality index zero for
compatibility with auxiliary depth surfaces. The saved request is not replaced
by the fallback; `gfxinfo` distinguishes requested and actual settings.
Capability support is not a guarantee of successful allocation or performance;
test map loading, shadows, water, killcams, resizing and `vid_restart`. Revert
to `r_aaSamples 1` if higher modes fail. Patch-byte mismatches skip the extension.

Anisotropic filtering uses QoS's existing `r_texFilterAnisoMin` and
`r_texFilterAnisoMax` dvars (`1` to `16`, defaults `1` and `16`). For stronger
filtering of eligible mipped material samplers:

```text
seta r_texFilterAnisoMax 16
seta r_texFilterAnisoMin 16
```

Native filtering refreshes these settings at runtime and clamps them to GPU
support. Point-filtered/non-mipped samplers retain native policy; no global
sampler override is applied. AF cannot repair incorrect mipmaps or materials.
These changes retain D3D9, do not add D3D9Ex, and leave existing defaults intact.

## Measuring frame times

`gfxperf start [frames]` starts an opt-in CPU wall-clock capture of successful
native swaps (default `600`, range `30` to `4096`). It stops automatically at
the sample limit, or after that many failed presents. `gfxperf stop`,
`gfxperf report`, or bare `gfxperf` stops capture and prints the retained results.
Starting again clears the previous capture. No files are written.

The report includes mean, median, p95, p99 and maximum milliseconds for:

- Swap-end intervals: cadence including rendering, simulation, caps and waits.
- Native swap phase: includes QoS's focus/critical-section wait and Present.
- Inside Present: CPU time in the swap-chain call, not GPU execution duration.
- Swap outside Present: native phase overhead/waits outside that call.

The first interval and intervals above 250 ms are excluded from cadence stats
to avoid counting debugger pauses or map-load gaps; long swap durations remain
visible. Failed presents are counted separately and break the cadence chain.
Zero sample counts mean no valid timing data for that metric. Settings printed
at report time are context only, not a history of changes during the capture.

For comparison, keep map, camera, bots, resolution, AA, focus, frame cap and
VSync unchanged. Capture with the console closed, then reopen it to report.
A long Present can reflect VSync or queued GPU work; these timings alone do
not prove CPU/GPU saturation or predict a D3D9Ex speedup. Profiling is off by
default and performs no GPU queries, forced flushes, or resource/device changes.
The QoS PC 1.1 patch sites are guarded; this requires an updated client and
in-game validation.

`gfxinfo` prints the D3D9 AA request, pending latched request, actual sample
type (`0` means disabled), quality index, native depth format, AF settings and
hardware/effective filtering limits. It lists sample counts supported by both
the color and depth formats in the current window mode. It changes no settings.
This command requires the updated client; capability queries do not establish
that a mode has passed in-game testing.
