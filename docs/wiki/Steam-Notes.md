# Steam Notes

> Technical notes for developers and testers. Players: see [Playing Online And LAN](Playing-Online-And-LAN.md).

## Steam lobby integration

Launch with `"Launch Consolation.bat" -noupdate` to bypass the updater entirely
for that launch: no GitHub requests, prompts, downloads or update installation.
Normal game startup and other launch arguments are preserved; the next launch
checks normally unless the flag is supplied again. Direct updater-script users
can pass `-NoUpdate` to `Check Consolation Updates.ps1` for the same early bypass.

Generate the solution with `generate.bat --steamworks-sdk="C:\path\to\sdk"`
or set `STEAMWORKS_SDK` to that SDK root. Plain `generate.bat` also detects SDKs
in `deps/steamworks/sdk`, `deps/steamworks_sdk/sdk`, or your Windows Downloads
folder under `steamworks_sdk_*/sdk`; generation prints the selected SDK or an
explicit warning if none is found. Build the client yourself. Deploy the
SDK's **32-bit** `redistributable_bin/steam_api.dll` beside `JB_LiveEngine_s.exe`;
it is also copied into the build output. With a deployment directory selected
(`--copy-to`, or the detected default game installation), successful VS builds
copy `d3d9.dll`, its build dependency `xlive.dll`, and `steam_api.dll` there.
Close the game before building; locked files or missing write permission cause
the copy step to fail. No Windows system DLL is replaced. Nightly packaging requires this x86
redistributable, includes it at the ZIP root beside the client, and verifies its
packaged hash. Missing or wrong-architecture redistributables fail packaging.
Steam initialization runs by default
on the game's main frame; no `-steam` switch is required. Delay-loading keeps
a missing Steam redistributable from preventing offline startup. If Steam is
unavailable or the user is not signed in, the client warns that online services
require signing into Steam and continues with offline play. A sign-out after
initialization produces the same warning once, not every frame. Failed SDK
initialization retries automatically every five seconds, with repeated identical
errors suppressed. While Steam is closed the client only checks whether it has
started, because each failed SDK attempt permanently uses 32 MB of the game's
address space. With Steam running, automatic retries stop after three failures.
Run `steam_init` to request an immediate attempt after
starting/signing into Steam. A build generated
without SDK support also warns and retains offline play.

Initialization supplies the configured build-time App ID automatically when no
`SteamAppId`/`SteamGameId` launch environment or `steam_appid.txt` in the working
directory exists. An invalid ID, such as the `SteamAppId=0` of a non-Steam
shortcut, counts as missing. It sets only the current process environment, never overwrites
the file, and prints the selected default. `--steam-app-id=<ID>` selects a different
authorized ID during solution generation. The current default **480** is explicitly
a Spacewar development probe, not a finished release identity. Its Steam title
is Spacewar, not Consolation. No manual `steam_init` or App ID file is needed for
this default test startup; initialization still requires Steam to be running.
App 10080 belongs to Quantum of Solace, not this project. The lobby's `name`
metadata is **Project: Consolation**; this does not rename Steam's app title.
The separate Companion adapter publishes the title **Project Consolation**.
It does not rename the storefront App ID or change matchmaking's App ID.

### Steam display names and developer tag

`steam_useSteamName` defaults to `1` (saved). The local offline-shim display
name follows your Steam persona in the lobby; connecting/loading and active
matches freeze that name until returning to the lobby. A Steam rename during
a match applies to the next match, not the current game. Late SDK initialization
retains the already-active name. QoS' LIVE name cache accepts 15 UTF-8 bytes;
names are truncated at a complete character and userinfo/control syntax is removed.
XUID and signed-in profile identity are reserved before display changes and are
not replaced by a Steam ID or derived again from your new display name.

`name <display name>` selects a custom name and disables `steam_useSteamName`.
During a match that custom name is queued for the next lobby/match. `name` with
no arguments prints the current display name. Use `seta steam_useSteamName 1`
to resume Steam naming. This adapter requires the local shim; real GFWL
signed-in identities are not rewritten. Direct `set name` is protected in-game.

The `CSL` clan tag is never automatically applied. Use `clanName CSL` manually;
it is reserved for the configured owner Steam account and requires the initialized
SDK to report that account signed in. Debug and Release builds use the same rule.
Other accounts and signed-out Steam are denied, including case/color/whitespace
variants; native UI/profile/`seta clanName` routes are also checked. Bots no longer
receive the reserved tag automatically.

The server userinfo guard strips `CSL` from unverified remote clients; only the
authorized owner's local loopback client is currently exempt. **Even the owner's
remote connection is denied until Steam authentication tickets are bound to QoS
connections.** A peer-supplied Steam ID or lobby membership does not prove who
owns a gameplay connection. This is fail-closed tag filtering, not completed
Steam gameplay authentication or an authorization role. Modified/older servers
without the guard cannot be secured by this client-side policy.

### Companion custom Steam activity (Windows)

The client implements the documented Companion Windows IPC protocol v1/build 2.
It publishes a per-game registration and automatically runs the official
`companion_attach` entry through hidden native 64-bit `rundll32.exe` when a
compatible `companion64.dll` is present beside `JB_LiveEngine_s.exe`. It never
loads that x64 DLL into the x86 game. Startup is asynchronous and nonfatal.
Attachment is prepared before SDK initialization so Companion can capture the
first activity report. Startup polls without blocking a frame and proceeds
without custom presence if attachment is unavailable or takes over 20 seconds.
The module modifies Steam itself and remains resident until Steam exits; game
shutdown withdraws only this game's registration, not the Steam hook.
The custom title is applied to activity reports sent to friends. Your own Steam
Friends panel can still display the SDK App ID's title (Spacewar for 480); verify
the custom activity from another account rather than using that local label.

- `steam_presence_status`: print registration, actual module state/build/hook,
  Steam PID and requested title. State `1` means active; registration alone
  does not prove friends see the title.
- `steam_presence_retry`: retry attachment after supplying the missing DLL.
  A resident unsupported/failed module cannot be replaced without manually
  restarting Steam. The client does not restart Steam for you.

`steam_presenceStatus` defaults to `1` (saved), adding a short activity suffix:
menus, searching, lobby member count, or the active map/mode. Set it to `0` for
exactly `Project Consolation`. Companion supports changing this title text, not
a separate rich-presence panel or a gameplay/relay implementation. Text fits its
64-byte UTF-8 record; only adapter-generated ASCII status is published.

The Companion DLL is an external dependency, not built by this project. No
Windows release asset was available from its official repository at integration
time. The adapter is present but custom activity is unavailable until a compatible
module is supplied. Distribute the external module with its license notices and
corresponding source information; the adapter does not link its library code.
Protocol-layout declarations are attributed to the
[IW4x Companion manual](https://github.com/iw4x/companion/blob/main/libcompanion/doc/manual.cli).

- `steam_init`: retry SDK initialization and re-enable automatic retries; print a
  nonfatal warning on failure.
- `steam_status`: show actual App ID, Steam user, online state and current lobby.
  Also reports `public`, native stats `fetched`, and `dirty` progression flags.
  Public matchmaking uses the native profile/stat serializer on hosts and guests;
  System Link transport does not make these matches private/unranked.
- `steam_find_match`: same search as confirming a playlist in **Find Match**.
  Search public Steam hosts whose current/planned map/mode is an entry in the
  selected native playlist, then join a compatible lobby and query its Steam
  endpoint. If none exists, reserve a public lobby, select an entry with QoS'
  native weighted rotation and wait for the host to start (or start automatically
  when `sv_autostart` is `1`). Native playlist rules are applied before waiting.
- `steam_match_start`: start the selected match from your waiting Find Match
  lobby. Host-only; pending Steam operations must complete first. The higher
  voted option wins; ties retain the native weighted first option.
- `xpartygo`: in a Steam playlist lobby, the host can manually start the winning
  map/mode, like `steam_match_start`. Non-hosts cannot launch it. Outside Steam
  playlist lobbies, the original private-match/System Link command is retained.
- `steam_match_vote <1|2>`: vote for one of the two map/mode options in the
  current Steam match lobby. One changeable vote per current member; ballots
  from departed members or previous rounds are not counted.
  F4 votes for the left card; F5 votes for the right card. Voting shortcuts are
  in the native bottom help bar, not separate rows in the main action list.
  Each card uses a full-size map image behind its text. Cards show a
  independent map preview, the localized map name, then the localized mode on
  the next line. The redundant playlist block is hidden.
- `steam_match_cancel`: cancel Find Match without stopping a manually hosted
  lobby. Leaving the native match-search screen also cancels the search.
- `steam_lobby_create [friends|public]`: create an 18-member
  lobby, friends-only by default. Public lobbies appear in searches. No LAN
  address or port forwarding is required by the Steam transport. The native
  match publishes its actual shim bind port for datagram routing.
- `steam_lobby_list`: search worldwide for available Consolation protocol-v2
  lobbies, excluding unrelated games sharing a development App ID.
- `steam_browser_refresh`: populate the shared System Link Join Game / online
  Server Browser with compatible **running** Steam hosts, independent of the
  selected playlist. Full lobbies are shown but cannot be joined. Waiting
  pregame lobbies remain Find Match results, not active-server rows.
- `steam_browser_join <revision> <row>`: join a zero-based row from the current
  browser snapshot. The UI passes its revision so stale refresh results cannot
  silently join a different host. Rechecks compatibility and capacity.
- `steam_browser_filter`: toggle **Dedicated Only** and refresh the
  browser snapshot. `ui_browserShowNonDedicated 1` (default) includes player-hosted
  games; `0` shows dedicated servers only. F6 also toggles this in the browser.
  The dedicated-only query is filtered by Steam before the result limit and
  checked again locally. Changes during an outstanding query queue a refresh.
  This filter does not change Find Match eligibility.
  The native browser footer shows **F6 — SHOW NON-DEDICATED SERVERS: ON/OFF**
  using the same authored help controls as Enter/Select, not a generated panel.

The frontend **Party Invite** and **Invite Friends** buttons open the Scaleform
friends screen. Select a row, then Invite or Join. Scroll with the mouse wheel
or arrow keys; Page Up/Down scroll eight rows. Enter selects,
F5 refreshes, and Escape returns to the owning menu. `steam_friends_scroll <first>`
sets the first visible row (0–256, clamped to the current list). The internal
`steam_friends scaleform` bridge uses the same validated Steam friend snapshot
as the console/native fallback; displayed names are plain text, not commands.
The live **N Steam Friends** count appears above the first player. The
separate status column shows Offline, Busy, Away or Online, or the published
game title while playing. Games that do not publish their title use an
`In game (App ID)` fallback; the public Steam friends interface does not supply
store names for arbitrary App IDs. F5/Refresh and Wheel/Arrows/Scroll hints
appear in the bottom help bar alongside Enter/Select and Escape/Back.
The video-options Bond illustration is removed without adding a covering panel.
A successful Invite action
means Steam accepted the request, not that the recipient received or joined it.
To verify invites, use two signed-in accounts running matching builds: create a
waiting lobby, select the other account and Invite, then accept on the other PC
while it is outside a lobby/match. Confirm both names appear in the same lobby
and both enter the host's match.

Match-lobby names include their progression rank, resolved through QoS's native
rank table. Remote XP metadata is cosmetic and is not trusted as an authoritative
stats or leaderboard submission. Vote cards are cropped below their vote count;
F4/F5 are labelled **VOTE MAP 1/2**. Cards, text and hints fade on screen exit and
their image-loading callbacks and fade timer are cleaned up afterward.
- `steam_lobby_join <decimal lobby SteamID>`: join and check protocol metadata;
  incompatible lobbies are immediately left. Wait for the host to start a
  match, establish the Steam connection, query its local bridge and enter the
  native QoS connection handshake. A failed query does not retry forever;
  fix connectivity, leave the lobby and rejoin to retry.
- `steam_lobby_leave`: leave the current lobby. Pending create/join/list
  completion is handled automatically, so an asynchronous join cannot create
  untracked membership. Escape in a Steam match lobby explicitly leaves it;
  when its host leaves, the waiting lobby closes for the remaining members.
- `steam_lobby_invite`: open the native Steam friends panel for the current lobby.
  `steam_overlay_invite` opens the Steam overlay picker instead.
- `steam_transport_status`: print packet counters and each peer's connection
  state/relay POP. Connected is state `3`; a nonzero relay POP confirms relay
  routing, not completion of the native game handshake.

Gameplay datagrams now use **Steam Networking Messages / SDR**, via loopback-only
UDP bridges. Both peers need matching Steam-enabled clients and the offline
`xlive.dll` shim. Public host IPs and router forwarding are no longer part of
the Steam join path. Cross-network gameplay still requires a two-PC runtime
playtest; local transport tests alone cannot establish that it works in-game.
No System Link navigation or
lobby commands are needed for discovery: use **Find Match** to join or create a
lobby. With the default `sv_autostart 0`, the host uses `steam_match_start` when
ready; `steam_status` shows the lobby member count. This is Steam lobby membership,
not a native QoS party roster. The original QoS Scaleform match lobby shows Steam names,
two vote options and totals, and Start Match/Invite Friends/Leave Lobby actions.
The old custom match-lobby panel is not loaded or packaged in nightly builds.
Normal round completion retains the Steam lobby; Back/Leave Lobby explicitly leaves it. Starting
a hosted game through other menus or a map command also creates a public Steam
lobby automatically. The manual `steam_lobby_create` command remains a diagnostic
operation and does not itself launch a server.
Gun Game matches `gg` entries; `Camille Moshpit` accepts any
mode on the four Camille Pack maps. Hosts publish their current map/mode.
Search/reservation requests are bounded to 20 seconds and preserve cancellation
across late Steam join/create callbacks. Reserved starting hosts are discoverable;
joining peers remain in deliberately waiting lobbies without a startup timeout.
Once startup begins they wait up to 60 seconds for the actual running endpoint.
A five-second reservation visibility window and follow-up search prefer an
existing running match or a lower visible Steam owner before launching another
host. This is best-effort lobby coordination, not an authoritative distributed
matchmaker; simultaneous starts require a two-account runtime test.
Finding a host does not prove the subsequent QoS handshake succeeded; verify
both players enter the map.

The online party lobby has **Server Browser** immediately below **Find Match**.
It uses the existing System Link join screen and controls; Back returns to
the online party lobby without destroying that party. The System Link entry
uses the same active Steam-host listing when Steam relay support is available;
otherwise the original native browser remains in place. Steam discovery is
not a replacement LAN discovery provider for unsigned-in offline peers.
The browser's occupancy currently represents Steam lobby members, not a
separately queried native connected-player count. F5 refreshes the list.

Hosts advertise `csl_server_kind=listen` or `dedicated`. Find Match accepts only
explicit listen hosts; the browser accepts either kind. Unknown/old unclassified
advertisements are rejected. This is a separation boundary, **not** a completed
headless dedicated-server directory: a future server provider must publish real
availability, player counts and a supported connection endpoint. No fabricated
dedicated listings are added.

`cslMenuRoute browseronline` opens the shared browser from online play;
`browserlocal` marks a System Link entry without switching screens; `browserback`
returns to its owning menu. These are frontend integration routes.

`steam_autoLobby` defaults to `1` and advertises manually started native hosts;
set it to `0` to disable that implicit advertisement. Explicit Find Match still
creates a host when necessary. `steam_hostAddress` is a legacy LAN setting and
is no longer used to route Steam gameplay or override the actual bind port.
Find Match lobbies persist when the match stops: members return to the voting
screen, retaining the lobby ID. The host prepares another pair of playlist
map/mode options. With `sv_autostart 0`, Start Match launches the winning option;
`sv_autostart 1` waits for the playlist's minimum players, minimum lobby time,
pregame delay and visible countdown; voting stays open until launch. Dropping
below minimum players, editing settings or disabling autostart cancels the
countdown. Gameplay still uses the native
datagram serialization, but its System Link return page no longer owns Steam lobby routing.
Host migration after the host leaves is not implemented; remaining members must
leave and find/create another lobby. Diagnostic/manual-map auto-advertisements,
which have no playlist rotation, are still left when the match stops.
Explicitly leaving a lobby
during a running match suppresses recreation until that match ends.

`sv_autostart` is a saved boolean preference, default `0`. Set
`seta sv_autostart 1` to enable automatic starts, including subsequent rounds.
The host reads QoS' `party_minplayers`, `party_maxplayers`,
`party_minLobbyTime`, `party_pregameStartTimerLength` and
`party_gameStartTimerLength`, rather than imposing a new fixed countdown.
The Steam lobby screen receives the host's timer; Steam members, not a synthetic
native party roster, provide its player count. Native team assignment and the
gameplay handshake remain separate; the original LIVE party/team-readiness
state machine is not restored by this adapter. Use
`seta sv_autostart 0` to wait for a manual `steam_match_start`. It does not gate
explicit System Link Start Match actions or `map`/`devmap` commands.

Find Match currently supports solo joining, not moving a multi-player party.
It will not silently leave an existing Steam lobby or stop your own match.
Old hosts without map/mode metadata are not eligible; rebuild both peers.

Lobby operations and callbacks run on the main pipeline. XUIDs/profiles stay
unchanged. Steam authenticates transport peer identities, and the bridge admits
only current lobby members. Native QoS client/userinfo authorization (including
the reserved clan tag) is still separate and not yet bound to those identities.
Accepted overlay invites follow the same validated lobby/game handoff without
silently leaving an existing lobby. Only locally allocated bridge IP/port fields
are passed to `connectIP`, never command text from lobby metadata. Test on two
Steam accounts with matching App IDs; validate failure/offline behavior separately.

References: [Steamworks API](https://partner.steamgames.com/doc/sdk/api),
[matchmaking and lobbies](https://partner.steamgames.com/doc/features/multiplayer/matchmaking),
[Steam Networking Messages](https://partner.steamgames.com/doc/api/ISteamNetworkingMessages).

## In-game Steam friends panel

- `csl_clantag [open|apply|cancel]`: opens the four-character clan-tag input. Apply uses the same validation and profile persistence as `clanName`; Cancel/Escape discards edits. Available through **Clan Tag** in online, match, private-match and System Link setup menus. The reserved `CSL` tag remains restricted to the authorized Steam ID.
  The frontend Clan Tag entry opens the native QoS modal popup over the current
  lobby rather than navigating to a separate screen. Its focused text input
  reuses the popup's authored font binding rather than a dynamically resolved font,
  accepts up to four letters, numbers or underscores. OK/Enter validates and
  saves; Cancel/Escape discards the draft and restores the underlying menu.
  Rejected tags leave the popup open with an error. `prepare` and `apply_scaleform` are internal UI bridge actions;
  the latter still runs the normal clan-tag validator, never a raw console command.
- **Start Game** appears first in the Steam match lobby only for its waiting host. It uses `steam_match_start`, which rechecks host ownership before starting; guests cannot launch a match.
- **Leave Lobby** and Back in a retained Steam match lobby request the existing
  Steam leave action, wait for lobby retention to clear, then run native party
  cleanup and navigate to the online menu through Scaleform's screen controller.
  A failed leave keeps the screen in place and allows retry; it does not report
  success by hiding the lobby locally. Deploy matching loose movies and patch
  zone, then fully restart to discard cached menu classes.

The Friends/Party Invite entry and Steam match lobby's Invite Friends button
open a Scaleform screen using the authored QoS video-options controls and fonts.
The console command retains a native fallback. This adapts the sorted SteamID-based
selection/paging approach from KisakBlack's `live_friends_pc.cpp` and
`ui_friends.cpp`, not BO1 binary layouts or Xbox dashboard assets.

- `steam_friends` (also native `xshowfriendslist`): open the frontend/lobby panel.
- `steam_friends_close`: Back, preserving the owning menu and Steam lobby.
- `steam_friends_refresh`: refresh names/status; open panels also refresh once a second.
- `steam_friends_page <prev|next>`: page through eight friends at a time, online first.
- `steam_friend_select <SteamID>`: select a friend from the current snapshot.
- `steam_friend_invite`: invite the selected current friend to your existing lobby.
- `steam_friend_join`: join the selected friend's advertised lobby through the existing
  product/protocol/security checks. Leave your own lobby/match first; this does not
  silently abandon it. App ID 480 alone is never treated as product compatibility.
- `steam_lobby_invite`: now opens this panel; `steam_overlay_invite` retains Steam's
  overlay invitation picker as an explicit fallback.

Install `consolation/menu/ui_mp/steam_friends.menu` with the rebuilt client. The
panel currently opens in frontends/lobbies, not during gameplay/map loading.
Use keyboard, mouse, or the existing native-menu controller navigation. Offline
Steam shows a sign-in message; empty/removed friends cannot produce valid actions.
Friends use app-scoped `csl_lobby` presence so Companion title customization does
not become a dependency of friend joining. Names are display-only, not commands.
The stock Scaleform Party Invite and Invite Friends buttons explicitly execute
`steam_friends`. Install matching loose movies and `patch_consolation.ff`; a new
DLL alone does not supply a missing friends-menu asset. Stock party/match lists
consume the display-only `csl_roster_active`, `csl_roster_count` and
`csl_roster_name0` through `csl_roster_name17` values. Signed-in users appear as
the local member before queueing; Steam membership supplies names after joining.
Steam row indices never invoke native LIVE kick/gamercard actions.

Two-account acceptance: open Party Invite, page/select a friend, invite them,
then leave your own lobby and use Join Lobby. Verify native map entry, not just
Steam membership. Rename/remove a selected friend and refresh; selection must
remain on the same ID or clear, never move to another person. Back/Escape must
restore the prior menu and controller focus without leaving the lobby. Test
Steam signed out, no friends, unrelated Spacewar lobbies and both input methods.

## Local QoS playlists

The adapted `playlists.info` preserves the dumped QoS stock playlists 1–9,
including their localized text and weighted map rotations. Stock modes and Gun
Game set `scr_player_respawndelay` to zero. CTF definitions, if present in the
source, retain their existing delay; CTF is absent from the current retail dump.
Playlist 10 adds Gun Game (`gg`) on Conflict's stock rotation. Playlist 11 is
`Camille Moshpit`, rotating all eight modes on the Camille Pack maps. It is
selectable but excluded from random Quick Match.

`tools/package_playlists.py` adapts an original dump without transcoding its
localized bytes, preserves existing patch rawfiles, and bundles the playlist
and the existing Gun Game script under its canonical `gg.gsc` name. Install the
resulting `patch_consolation.ff` and rebuild the client for the local acquisition
adapter. With the offline LIVE shim, playlist acquisition invokes QoS's native
parser and reports ready only after nonempty native playlist tables exist.
The local adapter waits for the unique `consolation/playlists.info` rawfile;
parsing the stock asset before the patch zone loads would permanently cache
only the retail nine playlists. Both canonical and namespaced copies are bundled.
This replaces the earlier success-only download probe; it does not supply a
remote playlist server. Find Match uses the loaded native rotation to filter
Steam hosts (see the Steam section below).
The shim does not advertise its own private party as a discovered remote host:
native session search is empty until a real discovery provider is connected.
With no XHV voice engine, the native join headset query reports no headset
instead of dereferencing null. This is not an implementation of voice chat.

## Steam leaderboards

- `steam_leaderboards_status`: print the Steam leaderboard queue and last result.
  Requires a Steam-enabled client build and the local LIVE shim.

The native QoS leaderboard UI reads global, friends and around-player rankings
from Steam. The five native views (10–14) use namespaced
`consolation_qos_v1_view_<id>` boards. Public-match completion queues the local
player's real cumulative stats using QoS's playerStatsTable mapping. Remote
players cannot submit another account's score through this client.

Uploads obey Steam's ten-per-ten-minutes limit; queued uploads may take longer
when several matches end close together. Errors and timeouts are reported rather
than returning fabricated successful writes. Stats/progression saves remain
separate from leaderboard uploads. Leaderboards are scoped to the active Steam
App ID; development App ID 480 rankings do not transfer automatically to a future
Project Consolation App ID. These are client-submitted playtest rankings, not
server-verified or tamper-proof scores.

The bridge maps QoS's upload property order to its display column order: K/D and
W/L ratios use thousandths, while streaks remain whole counts. Version-3 uploads
also use accuracy, rather than hits, as the accuracy board's primary score.
Existing version-2 rows are decoded with their original layout; old accuracy
scores need a subsequent valid stats upload before Steam's ordering is corrected.
