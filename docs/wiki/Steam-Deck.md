# Steam Deck

Steam Deck support is **experimental and has not been tested on a real Deck yet**.
These steps come from reading the client and Proton 10. Please report what works and what does not.

## Install

1. Install the game, the 1.1 patch and Consolation on a Windows PC, and check that it starts.
2. Copy the whole game folder to the Deck.
3. In Desktop Mode, open Steam and choose **Games > Add a Non-Steam Game**. Browse to `JB_Launcher_s.exe` in that folder.
4. Open the new entry's **Properties > Compatibility**, force a compatibility tool and choose **Proton 10**.
5. Under **Shortcut**, set the launch options:

```
-multiplayer -seta g_gametype dm -set cin_firstRunDone 1 -set cin_skipAllMovies 1
```

Use the `xlive.dll` that comes with Consolation. Do not install Games for Windows - LIVE.

## Good To Know

- **Controls:** choose a gamepad layout in Steam Input. See [Controller Support](Controller-Support.md).
- **Typing:** press **Steam + X** for the on-screen keyboard.
- **Updates:** the automatic updater needs PowerShell, which Proton does not have. Download the new build and copy its files into the game folder.
- **Desktop launcher:** it needs the .NET 10 desktop runtime, so start `JB_Launcher_s.exe` directly.
- **Steam status:** friends see Spacewar, because the Companion add-on is skipped under Proton.

## Troubleshooting

- **The game starts without Consolation:** remove `PROTON_USE_WINED3D` if you set it.
- **Steam multiplayer does not start:** run `steam_status` in the console. It should show app 480. If it does not, use these launch options:

```
SteamAppId=480 SteamGameId=480 %command% -multiplayer -seta g_gametype dm -set cin_firstRunDone 1 -set cin_skipAllMovies 1
```

- **The game does not start:** use the launch options above with `PROTON_LOG=1` in front, start it again, and send us the `steam-*.log` file from the home folder.
