# Troubleshooting

Commands on this page go into the in-game [console](Console.md) (**F1**).

## The Game Does Not Start

| Problem | Solution |
| :--- | :--- |
| "Does not support this version of Quantum of Solace 1.0" | Install the [1.1 patch](https://community.pcgamingwiki.com/files/file/1089-007-quantum-of-solace-patch/). Other regional versions are not supported. |
| "No Games for Windows - LIVE runtime was detected" | `xlive.dll` is missing from the game folder. Extract the complete nightly again. You do not need to install Games for Windows - LIVE. |
| `Launch Consolation.bat` cannot find the game | Put the `.bat` file in the game folder. |
| It broke after an update | Extract the complete nightly again, or try an older one from [Releases](https://github.com/ProjectConsolation/Client/releases). |
| It crashes | See [Crash Debugging](Crash-Debugging.md) for where the dump and logs are, and send them to us on [Discord](https://discord.gg/XSrTvXJcsw). |

## Online Play

| Problem | Solution |
| :--- | :--- |
| Steam features are missing | Start Steam, sign in and run `steam_init`. `steam_status` should then show an App ID and `online=1`. |
| I cannot join a friend | Both players need the same version. Leave your own lobby or match first. |
| Joining a match fails | Run `steam_transport_status`: state `3` means the Steam connection works. Leave the lobby and join again. |
| `connectIP` or SYSTEM LINK does not connect | Close Steam on both PCs, restart the game and allow UDP ports 1000 and 1001. |

## Picture And Menus

| Problem | Solution |
| :--- | :--- |
| The menu is empty or frozen after a match | Open the console, run `sf_restart` and close the console. |
| The picture is stretched or a video setting broke it | See [Video And Performance](Video-And-Performance.md) and [Ultrawide Support](Ultrawide-Support.md). |
| Text shows as squares or is in the wrong language | Create `localization.txt` in the game folder with the language on the first line, for example `russian` or `english`. The matching `zone\<language>` folder must exist. Without the file, Consolation uses the language that is installed. |
| Wrong button icons | `seta ui_controllerIcons xbox` or `seta ui_controllerIcons ps3`. |

## Reporting A Bug

Tell us the version shown at the bottom of the screen, what you did and what happened, and attach the logs from [Crash Debugging](Crash-Debugging.md). Use [GitHub issues](https://github.com/ProjectConsolation/Client/issues) or [Discord](https://discord.gg/XSrTvXJcsw).
