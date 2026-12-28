# Crash Debugging

If the game crashes or hangs, send us these files on [Discord](https://discord.gg/XSrTvXJcsw):

- the newest file in the `minidumps` folder of the game
- `boot.log` and `engine.log` from `%LOCALAPPDATA%\Consolation\logs`

A dump is a copy of part of the game's memory and can contain personal data, such as your user name. Send it to a developer directly instead of posting it publicly.

## Crash Dumps

Consolation writes `.dmp` files into a `minidumps` folder under the game working directory.

File names contain the client version and time:

- `consolation-crash-<version>-<time>.dmp`: the game crashed.
- `consolation-exit-<version>-<time>.dmp` and `consolation-gs-failure-<version>-<time>.dmp`: unexpected exits, Debug builds only.
- `quit-hang.dmp` and `quit-hang.log`: quitting was stuck for 15 seconds, so the client ended the process. The log names the stage.

If the folder cannot be written, the dump goes to the temp folder as `Project-consolation-crash-...dmp`.

## Exception Handler

The handler is always installed. It writes the dump, hides the game window and shows the exception, module offset and registers, with the option to copy them. Stack overflows are included. Other modules cannot replace the handler.

Dumps are small by default. Launch flags add more:

- `-bigminidumps`: also global variables (about 100 MB).
- `-reallybigminidumps`: also code.

## Boot and Engine Logs

Two logs are written to help with early startup issues:

- Boot log (component loader):  
  `%LOCALAPPDATA%\Consolation\logs\boot.log`

- Engine log (Com_Printf output):  
  `%LOCALAPPDATA%\Consolation\logs\engine.log`

If the game stalls without crashing, share the last ~50 lines of both logs.

## Audio Tracing

Debug builds only.

`snd_trace start [seconds]` records a bounded, read-only trace of native sound
resumes, ends, pauses, and channel state after `SND_Update`. The default is five
seconds; accepted durations are 1–15 seconds. Close the console and fire/move
while it records. It automatically saves a uniquely named
`consolation/sound-trace-<pid>-<tick>.csv`. `snd_trace stop` stops early and saves
the current records. Capture separately on a silent map and a working map.

The trace records sample status, byte position, volume, native callsite, pause/
mute state, and nonzero values in Miles' software mixer buffer. Mixer values
are not proof of audible output. Resume events precede native channel alias
registration, so their alias field may be empty or refer to the previous voice;
subsequent frame events provide the registered alias. The trace does not alter
audio state, substitute samples, or apply map-specific behavior. Hooks are
installed only on first use, limited to the verified QoS 1.1/Miles build, and
removed during shutdown. Background-thread events are excluded. The capture
is limited to 4096 records and loaded 2D/3D channels, not streamed voices.
This is a temporary investigation tool, not a sound repair, and requires a
rebuilt Debug DLL. Release DLLs do not register it.

## Build Output Note

By default, the generated `d3d9.dll` is written to:

- `C:\Program Files (x86)\Activision\Quantum of Solace(TM)\`

That means local builds usually need administrator rights, because the output path is inside `Program Files`.
