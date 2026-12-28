# Commands

Open the [console](Console.md) with **F1** and type a command. Settings (dvars) are listed under [Patched Dvars](Patched-Dvars.md), and startup switches under [Launch Options](Launch-Options.md).

**Jump to:** [General](#general) · [Steam and lobbies](#steam-and-lobbies) · [Steam friends](#steam-friends) · [Server browser](#server-browser) · [LAN](#lan-and-direct-connections) · [Video](#video-and-performance) · [Configs](#profile-configs) · [Menus](#menus) · [Modding and debugging](#modding-and-debugging) · [Related settings](#related-settings)

## General

| Command | Purpose | Example |
| :--- | :--- | :--- |
| `addbot [count]` | Add one or more [bots](Bots.md). | `addbot 4` |
| `name <name>` | Use this name instead of your Steam name. Without a name, print the current one. | `name Bond` |
| `clanName <tag>` | Set your clan tag, up to four characters. `CSL` is reserved. | `clanName MI6` |
| `bind <key> "<command>"` | Bind any command to a key. | `bind F5 "noclip"` |
| `controller_status` | Show connected controllers, the active input and the icon style. | |
| `discordRpcStatus` | Show the [Discord](Discord-Rich-Presence.md) connection. | |

## Steam And Lobbies

Normal play only needs the menus; see [Playing Online And LAN](Playing-Online-And-LAN.md). Details are in [Steam Notes](Steam-Notes.md).

| Command | Purpose |
| :--- | :--- |
| `steam_init` | Try to connect to Steam again. |
| `steam_status` | Show the App ID, your Steam user, online state and lobby. |
| `steam_find_match` | Search with the selected playlist, like **Find Match**. |
| `steam_match_cancel` | Cancel the search. |
| `steam_match_vote <1\|2>` | Vote for a map. |
| `steam_match_start` | Host only: start the match. `xpartygo` does the same in a playlist lobby. |
| `steam_lobby_create [friends\|public]` | Create a lobby, friends-only by default. |
| `steam_lobby_list` | Search for lobbies. |
| `steam_lobby_join <lobby ID>` | Join a lobby. |
| `steam_lobby_leave` | Leave the current lobby. |
| `steam_transport_status` | Show the connection to each player. State `3` is connected. |
| `steam_leaderboards_status` | Show the leaderboard upload queue and last result. |
| `steam_presence_status` | Show the state of the custom Steam activity title. |
| `steam_presence_retry` | Try to set up the custom activity title again. |

## Steam Friends

| Command | Purpose |
| :--- | :--- |
| `steam_friends` | Open the friends list. `xshowfriendslist` does the same. |
| `steam_friends_close` | Close it. |
| `steam_friends_refresh` | Refresh it. |
| `steam_friends_page <prev\|next>` | Change the page. |
| `steam_friends_scroll <first>` | Set the first visible row. |
| `steam_friend_select <SteamID>` | Select a friend. |
| `steam_friend_invite` | Invite the selected friend to your lobby. |
| `steam_friend_join` | Join the selected friend's lobby. |
| `steam_lobby_invite` | Open the friends list for the current lobby. |
| `steam_overlay_invite` | Open the invite window of the Steam overlay instead. |
| `csl_clantag [open\|apply\|cancel]` | Open the clan tag window. |

## Server Browser

| Command | Purpose |
| :--- | :--- |
| `steam_browser_refresh` | Refresh the list of running matches. |
| `steam_browser_filter` | Show or hide servers that are not dedicated, like **F6** in the browser. |
| `steam_browser_join <revision> <row>` | Used by the menu to join a row. |

## LAN And Direct Connections

| Command | Purpose |
| :--- | :--- |
| `connectIP <IP>[:port]` | Join a host directly. The default port is 1000. `connect_direct` is an alias. |
| `connectIP cancel` | Cancel the connection attempt. |
| `offlineNetStatus` | Show the state of the LAN connection. |
| `networkSecurityStatus` | Show the network protections and rejected packets. |
| `securityGuardSelfTest` | Test the network protections. |

## Video And Performance

| Command | Purpose |
| :--- | :--- |
| `vid_restart` | Apply video settings that need a restart. |
| `videoInfo` | Compare the requested video settings with the active ones. |
| `gfxinfo` | Show the anti-aliasing and filtering that are really in use. |
| `gfxperf start [frames]` | Measure frame times. `gfxperf stop` ends it early, `gfxperf report` prints the result. |
| `setcustomres <width>x<height>` | Set a custom or [ultrawide](Ultrawide-Support.md) resolution. |
| `clearcustomres` | Remove the custom resolution. |
| `dumpultrawide` | Show the active ultrawide values. |

## Profile Configs

See [Profile Config Tools](Profile-Config-Tools.md).

| Command | Purpose |
| :--- | :--- |
| `profile_show_config_path` | Show which config file is in use. |
| `profile_sync_config` | Load the custom config into the active game profile again. |
| `profile_convert_config` | Convert the stock config to `consolation_mp.cfg`. |
| `profile_decrypt_config` | Write a readable copy of the stock config. |
| `profile_dedupe_config` | Remove duplicate settings from the config. |

## Menus

| Command | Purpose |
| :--- | :--- |
| `sf_restart` | Bring back the main menu when it is empty or frozen after a match. |
| `sf_status` | Show the state of the menu for a bug report. |
| `openmenu <name>` | Open a menu. |
| `reloadMenus` | Reload menu files from disk. Close custom menus first. |
| `cslMenuRoute <page>` | Used by the menus to switch pages. |
| `cslIngameVideo <action>` | Used by the pause menu's graphics page. |

## Modding And Debugging

| Command | Purpose | Example |
| :--- | :--- | :--- |
| `dvarDump [file]` | List all dvars, optionally into a text file in the `consolation` folder. | `dvarDump dvars` |
| `commandDump [file]` | List all commands the same way. Some names can be missing or garbled. | `commandDump commands` |
| `listassetpool <number> [filter]` | List the loaded assets of one type. Without a number, list the types. | `listassetpool 13 weapon` |
| `dumpGametypes` | Write out the stock game type list. | |
| `loadXenonZone <path.ff>` | Experimental: load a converted Xbox 360 fastfile. | |
| `origin [0\|1]` | Debug builds only: print position and speed. | |
| `snd_trace start [seconds]` | Debug builds only: record an [audio trace](Crash-Debugging.md#audio-tracing). | |

## Related Settings

| Dvar | Default | Purpose |
| :--- | :--- | :--- |
| `sv_autostart` | `0` | `1` starts Find Match games automatically when enough players are there. |
| `steam_useSteamName` | `1` | Use your Steam name in the game. |
| `steam_autoLobby` | `1` | List matches you host through other menus on Steam. |
| `steam_presenceStatus` | `1` | Add the lobby or map to the Steam activity title. |
| `steam_hostAddress` | | Old LAN setting, no longer used. |
| `ui_browserShowNonDedicated` | `1` | Show player-hosted matches in the server browser. |
