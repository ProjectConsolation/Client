# Discord Rich Presence

Discord can show the map, mode and player count while you play. It works by itself when the Discord **desktop app** is running and activity sharing is on in Discord's settings.

- Turn it off: `seta cl_discordRichPresence 0`
- Check the connection: `discordRpcStatus`

## How It Works

The client uses Discord's local Windows IPC connection for basic Rich Presence.
Run the Discord **desktop application** alongside the game. No bot, token, client
secret, OAuth redirect or additional runtime DLL is needed. Presence shows menu
status or the current map/gametype and elapsed match time. It does not share the
player's name, server address, XUID or join secrets. While in a match, it sends
`X of Y players` and Discord party-size data. Hosted games count only active
clients (including bots) and read `sv_maxclients`; joined games use the received
snapshot roster and the server's advertised `sv_maxclients`. Unavailable or
invalid counts are omitted, and returning to menus clears the match count.
This does not implement Discord game invites or a Join button.

The match timer starts on entering gameplay, resets on a map change, and is
removed in menus. Reconnecting Discord does not restart an ongoing match timer.
Match status identifies public versus private play and includes the player count
when available. System Link, offline play and `xblive_privatematch` are private;
online play without those flags is public. The same classification is sent as
Discord party privacy when player counts are available; it does not alter the
game's own matchmaking or access rules.

## Developer Portal setup

Only needed by the project itself, not by players.

1. Open the [Developer Portal](https://discord.com/developers/applications) and
   select application `1469023860073693278`.
2. In **General Information**, set its name to **Project: Consolation**. Confirm
   that the **Application ID** matches the public ID above; this is also called
   the Client ID. Never put a client secret or bot token into the game.
3. Open **Rich Presence → Art Assets**, upload the project logo and save its key
   as `consolation` (lowercase). Discord recommends 1024×1024 artwork. The key,
   not a local image filename, is what the client sends.
   Upload stock map previews under `<mapname>_preview`, for example
   `mp_barge_preview` and `mp_constructionsite_preview`. Keys are lowercase;
   Miami Concourse uses `mp_miamiconcourse_preview`.
4. Run Discord signed in. Enable activity sharing in Discord's activity privacy
   settings if you want other users to see it.
5. Rebuild/install the client, start the game yourself, then run
   `discordRpcStatus`. **activity acknowledged** means Discord accepted the
   activity; confirm its actual appearance from a profile/activity panel too.

## Configuration

All three dvars are saved:

| Dvar | Default | Purpose |
| --- | --- | --- |
| `cl_discordRichPresence` | `1` | `0` clears presence and disconnects; `1` enables it. |
| `cl_discordApplicationId` | `1469023860073693278` | Public application/client ID. Changes reconnect the IPC session. |
| `cl_discordImage` | `consolation` | Menu/fallback artwork key. Stock maps automatically use `<mapname>_preview`; DLC/custom maps retain this fallback until their artwork is supported. Set to `""` to omit all artwork. |

`discordRpcStatus` reports disconnected/disabled, Discord READY, activity
acknowledged, or Discord error. READY alone does not prove the activity was
accepted. Updates are throttled to at most once per 15 seconds. An unavailable
Discord client is retried every five seconds without blocking the game thread.
The status command also prints the selected image key. In a stock match it
should show the map preview key; returning to menus restores the fallback.
Map artwork uses the active server's `mapname`, not the menu's `ui_mapname`.
Arena display names prefixed with `@` are resolved through the native localization
lookup after removing that menu-reference marker. Artwork hover text reads
"Click to visit on GitHub." and links to the client repository.

If text works but artwork is missing, check the uploaded key and try
`cl_discordImage ""` to isolate it. Allow time for Discord to propagate new
artwork. No presence is expected with the browser-only Discord client.

Protocol and setup references: [Discord RPC](https://docs.discord.com/developers/topics/rpc)
and [Setting Rich Presence](https://docs.discord.com/developers/discord-social-sdk/development-guides/setting-rich-presence).
