# How To Obtain And Install

## Quick Version

1. Install the game in its default folder.
2. Install the official **1.1 patch**.
3. Extract all of `consolation-nightly.zip` into the game folder and overwrite everything.
4. Start Steam, then run `Launch Consolation.bat`.

You do **not** need Games for Windows - LIVE or a key. The included `xlive.dll` replaces it.

## How Do I Obtain The Game?

Obtain **007: Quantum of Solace** from **MyAbandonware**, which hosts the English/French version and the 1.1 patch.

The game is no longer sold in the usual digital stores. Availability and legality vary by region, so follow your local rules.

| Version | Supported |
| :--- | :--- |
| English/French 1.1 | Yes |
| Russian 1.1 | Yes, but new and not tested in a match yet |
| 1.0 of any language | No, install the 1.1 patch |
| Other regional releases and repacks | No |

## Install The Game

Use the default folder, because the 1.1 patch may not install correctly anywhere else:

`C:\Program Files (x86)\Activision\Quantum of Solace(TM)\`

Then install the 1.1 patch.

## Install Consolation

1. Open [Releases](https://github.com/ProjectConsolation/Client/releases) and download `consolation-nightly.zip` from the Assets list of the latest nightly.
2. Close the game.
3. Extract the complete archive into the game folder, keeping its folders, and overwrite everything when asked.

If your copy of the game came with its own `xlive.dll`, let Consolation overwrite it. `d3d9.dll` and `xlive.dll` belong together, so always update both. Never delete or replace the `xlive.dll` in the Windows system folder.

## Start The Game

Run `Launch Consolation.bat`. It checks for updates first and asks before installing one.

If the game is in another folder, keep the `.bat` file in the game folder. It then uses that folder automatically.

To start without the `.bat` file, use this command from the game folder:

```bat
JB_Launcher_s.exe -multiplayer -seta g_gametype dm -set cin_firstRunDone 1 -set cin_skipAllMovies 1
```

See [Launch Options](Launch-Options.md) for more switches, and [Playing Online And LAN](Playing-Online-And-LAN.md) for what to do next.

## Desktop Shortcut

1. Create a shortcut to `Launch Consolation.bat`.
2. Open **Properties > Shortcut > Change Icon > Browse** and pick `icon.ico` from the game folder.

## Updating From An Old Nightly

Old nightlies kept `xlive.dll` in `optional\offline`. That copy is no longer used; the one in the game folder is.
