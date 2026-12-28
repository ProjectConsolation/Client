# Networking Notes

> Technical notes for developers and testers. Players: see [Playing Online And LAN](Playing-Online-And-LAN.md).

## Direct IP connections

`connectIP <IPv4>:<port>` (for example `connectIP 127.0.0.1:1000`) queries the endpoint for its QoS session information,
then invokes the native session/party connection path. The default UDP port is
1000 when the port is omitted. The old separate-port syntax remains compatible.
`connectIP cancel` cancels a pending query; `connect_direct` remains a
compatibility alias. Replies must match the endpoint, challenge and Consolation
protocol, and include valid session fields and slot counts. A query times out
after five seconds.

Consolation's replacement `xlive.dll` is required for this local LAN transport;
the client detects it automatically without `-offline` or `-offline_test`.
The command checks that the shim exposes a nonzero signed-in XUID before
querying. It does not create a separate GUID or claim peer authentication. Use
normal persistent identities on the two machines. The shim creates random
XUIDs under `%LOCALAPPDATA%\ConsolationClient\offline-identities`, independently
of names, Discord, or hardware IDs. Identical player names no longer derive the
same XUID. Do not copy identity files between peers or include them in packages.
Keep matching client/shim versions and let the host start a multiplayer match
before connecting. Both session join and actual gameplay still require a
two-machine test. This command does not implement NAT traversal; the advertised
UDP endpoint must be reachable through the firewall/router.

### Ordinary two-PC play

Both PCs need the same `d3d9.dll` and `xlive.dll`. Both can use the default UDP
ports 1000/1001 because their IPs differ. Debug flags and `offlineNetStatus` are
not setup requirements. Player renames preserve the selected local identity and
profile. Back up the identity files together with the game's `storage` folder.

## Developer-only isolated two-process test

Rebuild and deploy both matching DLLs yourself. The replacement `xlive.dll` is
still required; Microsoft's system runtime is not. Start the host with:

```text
JB_Launcher_s.exe -multiplayer -offline -offline_test -offline_test_port=1000 -name TestHost
```

Start the playable client with `-offline_test_port=1002 -name TestClient` and
the same other switches. QoS opens a gameplay socket and an adjacent discovery
socket, so reserve 1000/1001 for the host and 1002/1003 for the second process.
`-offline_test_port=<1..65534>` overrides these binds before native networking
starts; it has no effect without `-offline_test`. Do not use `+set net_port` as
a substitute: launcher command forwarding happens after initial socket setup.

In both consoles, run `offlineNetStatus`. It prints test-mode state, process ID,
XUID, bound gameplay port (`0` means not bound), peer count, envelope traffic
counters and isolated storage path, followed by native dedicated/server-running
and session-handle/session-active state. The client-owned diagnostic contains no
session keys. `tools/prepare_offline_connection_test.ps1 -GameDirectory <path>
-Role Host` (or `Client`) checks required files and prints launch instructions
and DLL hashes without launching anything or changing firewall rules.

Create/start a match through the host's SYSTEM LINK / CUSTOM GAME menu, without
bots. On the second instance use `connectIP 127.0.0.1:1000`. For two computers,
use the host's LAN IPv4 address instead and allow the selected UDP ports on a
trusted private network. Foreground each window in turn to control its player.
Verify distinct XUIDs, two roster entries, movement visible to the other player,
fire/damage/death/respawn, disconnect and rejoin. Repeat on two machines with
matching DLL hashes. Keep both console logs; a query reply or increasing packet
counters is not sufficient proof of authoritative gameplay.

Test identities include machine name, process ID and creation time; each launch
gets separate shim profile/title storage under `storage/debug-net/<run>/` and
does not import a real GFWL profile. This isolation does **not** include native
engine graphics/key-binding config files. Console logs use separate
`console-offline-test-<pid>-<tick>.log` filenames in the usual log directories.
Use separate game copies if configs must also be isolated. Ordinary offline identities
and storage are unchanged when the flag is absent.

The local-shim adapter preserves engine datagrams inside a versioned envelope and
keeps advertised peer XNADDR/session records for reverse lookup instead of
fabricating remote identities from the local user. It supports at most 64 peer
records per XNet lifetime. It is plaintext trusted-LAN test infrastructure, not
XNet encryption, authenticated matchmaking, Internet P2P or NAT traversal.
Both peers need matching replacement shims. The adapter also runs for ordinary
offline profiles; only ephemeral identities/storage and bind overrides require
`-offline_test`. Direct queries include QoS's native two-byte VDP header and a
reply route, so the native hard-coded port 1000 does not lose replies to an
ephemeral query socket. Native SYSTEM LINK discovery broadcasts carry the same
identity envelope; replies route to the client's gameplay port, not its adjacent
discovery socket. Refresh SYSTEM LINK on the same private LAN after starting a
host match. Discovery uses UDP broadcast port 1001, so keep the host base port
1000 for this test. Custom host ports require direct IP connection.

## Experimental offline dedicated host

Add `-dedicated -set g_gametype dm -map mp_shipment` to the host launch above.
The client first completes normal initialization, then asks QoS's native
dedicated-latch transition to shut down local client processing before forwarding
map commands. It enables the native System Link session gate and suppresses the
map-start local session-membership call. Native session creation/completion and
server gameplay remain authoritative. Missing prerequisites refuse map startup.

This is **not a renderer-free cold-start server**: graphics/resources still
initialize briefly, and the game window is then hidden. It still requires the
full game installation. Rebuild both DLLs and prove this path at runtime before
using it as a dedicated server: `dedicated=1`, `sv_running=1`, native session
handle/active both `1`, no controllable host/host roster entry, and remote joins,
movement, combat, disconnect/rejoin. A second playable debug instance must omit
`-dedicated`. Do not force native session-active bytes to obtain a reply.

QoS's dedicated `infoResponse` changes only the `hw` field; it uses the same
session fields as a playable host. The actual response gate is an active native
session, not a different dedicated response format. The query/discovery and
dedicated changes are source-verified, not yet two-machine gameplay-verified.

## Network security diagnostics

- `networkSecurityStatus`: reports installation of the bounded native Huffman,
  fragment-capacity and member-join hooks, plus decode/join rejection counts.
  Expect `huffman=1 fragments=1 join=1`. `netchanIncomplete` includes ordinary
  intermediate fragments and is not an attack count.
- `securityGuardSelfTest`: existing malformed-join/directive smoke tests. A pass
  does not certify valid joins, memory safety of the entire engine or absence of RCE.
- `offlineNetStatus`: now also reports `steam_guard=1` once the hardened Steam
  ingress policy activates. The `rejected` count includes discarded raw UDP.

Both `d3d9.dll` and `xlive.dll` must be rebuilt and deployed together. Steam
lobbies use `qos-pc-1.1-lobby-v3-auth`; older relay clients are incompatible.
Authenticated Steam member metadata binds each member's native XNADDR/XUID;
bindings cannot change during the lobby and duplicate identities are rejected.
The native join's claimed XUID must match its authenticated inbound route.
This preserves local profile XUIDs rather than replacing them with Steam IDs.

While Steam ingress is active, native reception accepts only registered loopback
bridge endpoints and their bound identities. Direct LAN UDP is intentionally
blocked, including after leaving/signing out of Steam. Restart with Steam closed
for the separate offline/LAN mode; that plaintext LAN mode is not authenticated.
See [the two-PC acceptance guide](https://github.com/ProjectConsolation/Client/blob/main/required_files/PLAYTEST_STEAM_PLAYLISTS.txt).
