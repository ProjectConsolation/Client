# Crash Debugging

This page documents how Consolation writes crash and hang dumps, where logs land, and which launch flags affect behavior.

## Build Output Note

By default, the generated `d3d9.dll` is written to:

- `C:\Program Files (x86)\Activision\Quantum of Solace(TM)\`

That means local builds usually need administrator rights, because the output path is inside `Program Files`.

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
