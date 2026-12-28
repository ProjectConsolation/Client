# Playing Online And LAN

Everyone needs the same Consolation version, including the matching `d3d9.dll` and `xlive.dll`.

## Online With Steam

Any Steam account works. You do not need to own the game on Steam, open ports or set up a LAN.

1. Start Steam and sign in.
2. Start Consolation and choose **PLAY ONLINE**.
3. Pick one:
   - **Find Match**: choose a playlist. You join a matching host, or become the host if there is none.
   - **Server Browser**: join a match that is already running.
   - **Party Invite** / **Invite Friends**: invite a friend, or join their lobby.

Steam and your friends may show the game as **Spacewar**, the Steam test app that Consolation currently uses.

### In The Lobby

- Vote for a map with **F4** (left) or **F5** (right).
- The host starts the match with **Start Game**. With `seta sv_autostart 1` it starts by itself when enough players are there.
- After the match, everyone returns to the lobby.
- If the host leaves, the lobby closes. There is no host migration.

Find Match works for one player at a time; it does not bring a party along.

### Your Name

Your Steam name is used by default. `name YourName` sets another one, and `seta steam_useSteamName 1` goes back to the Steam name. Changes during a match apply from the next one. `clanName TAG` sets your clan tag.

## LAN Without Steam

1. Install the same Consolation version on both PCs.
2. **Close Steam** on both PCs before starting the game. LAN connections are blocked while Steam play is active.
3. One player hosts through **SYSTEM LINK** and starts the match.
4. The other joins from the SYSTEM LINK list, or with `connectIP <host-IP>:1000` in the [console](Console.md).

LAN play uses UDP ports 1000 and 1001; allow them in the firewall. It is not encrypted, so only use it on networks you trust.

Do not copy `%LOCALAPPDATA%\ConsolationClient\offline-identities` from one PC to another. Both players would then have the same identity.

## It Does Not Work?

See [Troubleshooting](Troubleshooting.md). Technical details are in [Steam Notes](Steam-Notes.md) and [Networking Notes](Networking-Notes.md).
