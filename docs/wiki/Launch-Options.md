# Launch Options

Add these after `Launch Consolation.bat` or `JB_Launcher_s.exe`.

## Common

| Option | Purpose |
| :--- | :--- |
| `-multiplayer` | Start multiplayer. Required; the `.bat` file already adds it. |
| `-noupdate` | Skip the update check once. Only for `Launch Consolation.bat`. |
| `-name "YourName"` | Start with this player name. |
| `-set <dvar> <value>` | Set a dvar for this session. |
| `-seta <dvar> <value>` | Set a dvar and save it. |
| `+<command>` | Run a console command, for example `+devmap mp_barge`. |

Example:

```bat
"Launch Consolation.bat" -noupdate -seta com_maxfps 125
```

## Diagnostics

| Option | Purpose |
| :--- | :--- |
| `-bigminidumps` | Crash dumps also contain global variables (about 100 MB). |
| `-reallybigminidumps` | Crash dumps also contain code. |
| `-offline` | Not needed for normal play; the included `xlive.dll` is detected automatically. |
| `-offline_test`, `-offline_test_port=<port>` | Run two copies on one PC. See [Networking Notes](Networking-Notes.md). |
| `-dedicated` | Experimental dedicated host. See [Networking Notes](Networking-Notes.md). |
