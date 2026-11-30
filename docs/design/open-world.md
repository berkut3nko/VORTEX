# Open world: one server for the whole map, sync zones, parties, a start without flags

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[networking|networking]] · [[rendezvous|rendezvous]] · [[land|land]] · [[../notes/net|net notes]] · [[../../../docs/play-with-friends|play with friends]]

| | |
|---|---|
| Status | [world-1] built (no token, the start without flags, the offline fallback). [world-4] built (parties, protocol 19). [world-2a] built (one zone that follows the players). [world-2b] and [world-3] designed, not started. |
| Decided | - Owner's request (2026-11-30): "improve server sessions implement real open online world with sync in zones, remove token system, if server is open on stallion-macau.tun.ply.gg:16487 connect to it if not go to offline, so friends can just double click on exe without argument flags, party maker feature, in game click on player to add to party and discover world together, dynamic sync zone". <br> - Us (2026-11-30): items 1-7 of "Decision in brief", each with the recommended answer. |
| Next | [world-2b]: one sim zone per group of players. |
| Open | "Open questions" 1-4, each with the recommended answer. |
| History | - (nothing moved yet) |
| Marks | **(m)** measured, **(e)** estimate. Code read at engine `d794fe5`, game `c36dd69`. |

Related: [networking.md](networking.md) ("Transport": `Hello`, the refusals; "Chunk sync"; "Server world without a
camera", which plans [net-9]), [rendezvous.md](rendezvous.md) (the room code of `--join`), [land.md](land.md) "The map
in a session" (the land generator in a session), [view-distance.md](view-distance.md) (the full-height window),
[fight.md](fight.md) (`sim::SandboxRules`, teams, damage), the game's
[play-with-friends.md](../../../docs/play-with-friends.md).

## Decision in brief

1. **A start without flags tries the server.** A windowed start with no session flag tries one server address, from
   `server.cfg` next to the executable, else the built-in `stallion-macau.tun.ply.gg:16487`. The try ends after 3 s
   (DNS, the ENet connect and the answer to `Hello`). Any failure starts the offline game with one HUD line that
   names the reason. `--offline` skips the try; `--connect` and `--join` replace it. A headless run never tries,
   unless `--try-connect HOST[:PORT]` asks for it (the test of the fallback).
2. **No token.** `Hello` is `{protocolVersion, buildHash}`. The session files, `--token`, `--new-token` and the
   `Token` refusal (value 3) are gone; value 3 is never reused. The player cap stays (`Full`). The rendezvous keeps
   its 16-byte room code: it finds the server's room and keys the punch proofs, and it is not checked by the server.
   Protocol 18.
3. **The world mode.** A session with `mode = world` and `generator = land` is the whole map. The server keeps no
   fixed window: each player has a **sync zone** (the client window around the feet), and the server loads and
   simulates only the union of zones. A chunk that leaves every zone is unloaded. An edited chunk goes into the
   server's **edit store** as RLE and comes back when a zone reaches it again; a pristine chunk is generated again.
4. **Dynamic zones.** Zones that overlap, or come within 2 chunks of each other, merge into one simulated zone (one
   world window, one physics scene, one op stream). Zones that separate by more than 4 chunks split again. Each client
   gets events, entities and chunk data for its own window only. Bodies outside every zone are put to rest or
   despawned.
5. **Parties.** In the world mode a player aims at another player and presses the middle mouse button: the other
   player sees `<name> invites you to a party - Y join, N decline`. Party members see names and distance markers,
   cannot damage each other, and respawn or join next to the party leader. At most 4 members. A player with no party
   spawns at the starter village. Party state is the server's only and travels in messages.
6. **Damage in the world mode.** The world mode is a sandbox (`sim::SandboxRules`): no damage between players. All
   16 spells, mana and casts work as offline. A later owner decision can turn on damage between players who are not
   in one party.
7. **Budgets.** Zones are capped so that every zone's window fits the server's chunk store. The server logs
   `World: zones Z, chunks C, edited E` every 10 s. Every stage measures its cost (zones, store use, join time,
   tick time).

## The start without flags ([world-1])

```
Shredborne.exe (no flags)
  -> server.cfg next to the exe ("address = HOST:PORT"), else stallion-macau.tun.ply.gg:16487
  -> resolve the name (own thread)          |
  -> ENet connect, Hello                    |  3 s in all
  -> Welcome                                |
  -> play the session                        or  any failure -> the offline game + one HUD line
```

- **Which runs try.** A windowed run without `--offline`, `--connect`, `--join`, `--practice` and without a flag that
  only the offline game takes (`--editor`, the scripts, `--land`, `--play-bounds`, `--camera` and the others that
  `RunSession` refuses). `--try-connect HOST[:PORT]` makes any run try that address, headless runs too; without a
  value it uses `server.cfg` or the default.
- **`server.cfg`.** Plain text next to the executable. `#` starts a comment. One key: `address = HOST[:PORT]`. A file
  that does not parse is logged (`Session: server.cfg: line N: ...`) and the default is used. The friends' zip
  carries one with the default address, so a host can change it without a new build.
- **The time limit.** 3 s from the start of the try to an answer (Welcome or Refuse). The name resolves on its own
  thread: a resolver that hangs (Windows can take 10 s or more for a name that does not exist) does not hold the
  start. A Welcome that waits for this client's map bake is not counted: the bake is this machine's work, not the
  server's answer.
- **The reasons** (the log line `Session: <address>: <reason> - playing offline (T s)`, the HUD line for 600 frames,
  10 s at 60 fps):

| Failure | HUD line |
|---|---|
| the address is not `HOST[:PORT]` | `Server address is not valid - playing offline` |
| the name does not resolve | `Server not found - playing offline` |
| no answer within 3 s | `Server not reachable - playing offline` |
| `Protocol`, `Build` or `Malformed` refusal (an old server cannot decode the new `Hello`) | `Server runs another build - playing offline` |
| `Full` | `Server is full - playing offline` |
| the client cannot take the session (another world map, a bad Welcome) | `Server's world differs - playing offline` |

- An old client (protocol 16 or 17) that sends its old `Hello` to a new server is refused `Protocol`: the server reads
  the protocol version before it decodes the rest (`net::PeekHelloProtocol`).

## No token ([world-1])

- `net::Hello` = `{u8 type, u16 protocolVersion, u64 buildHash}`, 11 B (it was 27 B).
- `net::RefuseReason` keeps `Protocol` 1, `Build` 2, `Full` 4, `Malformed` 5; 3 (the token) and 6 are retired.
- Session files: a `token` line is an error that names the line (`token is retired: delete the line`), so a stale
  install fails loudly at start instead of joining with a meaning it no longer has.
- `vortex_server`: `--token` and `--new-token` are gone. A server that listens on more than the loopback logs who can
  join (`anyone who can reach UDP ADDR:PORT can join`). `--rendezvous` needs `--room HEX` or `--new-room` (the room
  code; printed at start). The punch pair test takes `--room HEX`.
- `Shredborne --connect HOST[:PORT]` and `vortex_bot --connect HOST:PORT` take no token; `Shredborne --join CODE` takes
  the room code.
- **Risk accepted:** anyone who reaches the server's UDP port can join and cast. The owner's server is reached only
  through the playit tunnel, and the server holds no secret. networking.md "Owner decisions" 2 (trusted testers only
  before M7) stays: the trust is now in who knows the address.

## The world mode ([world-2a], [world-2b])

### One zone that follows the players ([world-2a], as built)

- **Session:** `server_window = N` (64-256 chunks per side; `SessionConfig::serverWindowChunks`), only with
  `template = empty` and a sandbox. Its play bounds may reach `sim::kMaxWorldRegionChunks` (1024) per axis; a fixed
  window still stops at `sim::kMaxRegionChunks` (512). `engine/tools/server/sessions/world.session` is the whole map
  (800 x 600 chunks) with a 128-chunk window; it is a server-only key, so no wire byte changed.
- **The window:** `World::Update` centres it on the middle of the joined players' feet (`Server::Impl::WindowFocus`,
  2 chunks of slack, `recenterSlackChunks`); the start loads it at the play bounds' middle, the village.
  `Server::Impl::ServerBox` replaces the region's fixed box in the sync, the checks and the hashes.
- **The edit store** is the World's own: with `keepUnloadedEdits` a modified chunk that leaves the window waits in the
  RegionStore (memory, no save directory) and comes back with its edits. `WorldStats::keptChunks` counts it.
- **The leash:** a player's client window (its size from its `WindowUpdate`, else 48) plus one chunk of slack and the
  3-chunk flood margin stays inside the server window: past that the server holds the feet at the edge
  (`Server::Impl::LeashPlayer`, a correction for the client, counted as `leashed` ticks). With 128 chunks and 48-chunk
  clients, players can be at most 70 chunks (280 m) apart. [world-2b] removes the limit.
- **Casts:** with a moving window the server asks `sim::CastFitsRegion` for `insideWindow` too (`AimRules::insideWindow`):
  the cast's centre chunk stays 3 chunks inside the window, so its flood box is loaded.
- **The line:** `World: zones 1, window (x0, z0)..(x1, z1) chunks, tick T, chunks D dense / P packed, store U / S slots,
  edited E, kept K in the edit store, R recenters, N pending, L ticks leashed`, every 600 ticks and at a
  `vortex_server` run's end.
- **The drill:** `vortex_server --session=engine/tools/server/sessions/world.session --clients 2 --client-window 48
  --precasts 10 --walk-out 1000 --walk-angle 270 --ticks 22000`. The precasts go 30 m either side of the spawn; the run
  fails unless their chunks hash the same at the end (`World: the precasts' edits came back`). The unit test is
  `WorldMode.AnEditLeavesWithTheWindowAndComesBack`.

### Zones (the design for [world-2b] and [world-3])

- A **zone** is a player's sync box: the client's window (48 x 48 chunks today, `kSessionWindowChunks`) around the
  feet, full height. The server keeps it with the same slack as the client (`sim::kClientWindowSlackChunks`), so a
  zone moves in whole chunks and not every tick.
- A **simulated zone** (sim zone) is one `sim::Simulation` with its own `voxel::World` whose toroidal window covers
  the zone boxes of its players plus `sim::kServerWindowMarginChunks` (3) on every side, so the flood box of every cast
  stays loaded (networking.md "Server world without a camera"). Its window moves with its players; the chunks that
  enter it load from the edit store, else from the land generator, and a cast that needs a chunk still loading waits
  in the cast queue (as a late input waits) and never runs on a partial world.
- The server keeps **one op stream** (`opSeq`) for all sim zones. An operation carries the zone it ran in only on the
  server. A client gets the operations whose box meets its window; the others never reach it. This keeps every chunk
  sync rule: an operation that a client did not get touched only chunks outside its window, those chunks are in the
  server's `modified` map, and they come as `ChunkData` (with the current `opSeq` as base) when the window reaches
  them.

### The edit store

- `net::EditStore`: chunk coordinate -> `{opSeq of the last change, RLE bytes}`, in memory. A sim zone writes a
  modified chunk to it when the chunk leaves its window, and reads it back when the chunk enters. It feeds the
  `ChunkData` of a client whose window enters a chunk that no sim zone holds.
- It is the World's region store seam (`WorldConfig::saveDirectory` today writes region files) given a memory
  backend: the World already saves a modified chunk that leaves its window and loads it back when it enters.
- Budget: a chunk's RLE is 0.2-4 KiB (e) (the arena's 9.6 MiB for 7904 packed chunks, m). 100 000 edited chunks
  are about 200 MiB (e). The store is logged (`World: zones Z, chunks C, edited E`) and capped at 512 MiB; over the
  cap the server refuses new casts (`CastRejection::Outside`) and logs it once. It lives while the server runs; a
  restart forgets it (a later stage may write it to disk).

### Bodies, mechanisms, conjured matter

- A replicated body that leaves every sim zone is despawned (`DespawnReason::Lifetime`); a body at rest at the edge of
  a window that moves stays only while its chunk is loaded (L8: a body over unloaded terrain is frozen; here it goes).
- The world mode has no template: no mechanisms, no lights, no crates at start.
- Conjured matter (`sim::KnitRegistry`) belongs to the caster's sim zone and expires there. A chunk with live conjured
  matter keeps its sim zone's window from moving away from it until the matter expires (at most the longest spell
  lifetime).

### Spawn

- A player with no party spawns at the starter village (the land map's village point, the world origin). A party
  member spawns 2 m beside the party leader ([world-4]).

### Budgets

- Server store: a sim zone of one player is (48 + 2 x 3)^2 x 44 rows = 128 304 cells, of which about 10 000 are dense
  (e: the land session's 9096 dense chunks for a 64-chunk square). The server's store (`sim::kMaxRegionStoreSlots`,
  about 58 000) holds about 5 lone zones (e). The world mode caps the players at `max_clients` and checks at start that
  `max_clients` lone zones fit, else the session does not start.
- The join of a player in a fresh zone generates its window on the server: the land session loaded 64 x 64 chunks in
  4.0 s (m); a 54 x 54 window is about 3 s (e) on this machine. The join waits for it as a client waits for its bulk.

## Merge and split ([world-3])

- Two sim zones **merge** when their zone boxes come within 2 chunks. The larger zone (more players; then the lower
  zone id) takes the other's players: each player's `PlayerState` moves to it, the other zone writes its modified chunks
  to the edit store, despawns its replicated bodies (`DespawnReason::Lifetime`) and ends. The merged zone's window grows
  to cover all its players' boxes plus the margin. The clients see no change: their windows, bases and `opSeq` stream do
  not change.
- A sim zone **splits** when its players fall into groups whose boxes are more than 4 chunks apart (hysteresis: 2 to
  merge, 4 to split). The group with the most players keeps the zone; each other group starts a new sim zone, loaded
  from the edit store and the generator, with the players' states moved to it.
- Merge and split happen between ticks, never inside a cast. A merged zone's window is capped at 128 x 128 chunks
  (e: about 4 lone windows of store); a group of players spread wider plays in separate zones that touch, and an
  operation is never allowed to meet two zones (a cast whose flood box meets another zone's window waits until the
  merge or is refused `Outside`).
- Checks: a merge or a split changes no chunk; the hash and entity checks of every client go on over its own sync box.

## Parties ([world-4])

- **Invite:** aim at another player within 32 m and press the middle mouse button (E is Use, and left and right
  buttons cast: the middle button has no other use in a session). The client sends `PartyInvite{target slot}`.
- **Answer:** the invited player's HUD shows `<name> invites you to a party - Y join, N decline` for 15 s; Y sends
  `PartyAnswer{from slot, accept}`, N or the time limit declines. A player in a party of 4 cannot be invited; a player
  already in a party who accepts leaves the old one.
- **Server state:** `net::Parties` on the server only: party id -> leader slot and members (at most 4). A leader who
  leaves passes the lead to the member who joined first. `PartyUpdate{party id, leader, members}` goes to every member
  whenever it changes; `PartyInvite` goes to the invited player.
- **Rules:** no damage between members (`Server::Impl::DealDamage` drops it, counted in `partyDamageBlocked`); a
  member's respawn lands 2 m beside its living leader (`sim::BesideLeader`, grounded by a ray from 3 m above;
  `Server::Impl::PartySpawn`), else at its team spawn. A join is never in a party (no identity outlives a
  connection), so it lands at the session's spawn; the world mode's spawn is the village ([world-2a]).
- **HUD:** each member's name and distance over the head and, when out of view, at the screen's edge (HUD quads, as
  the status tags).
- **Wire:** `MessageType` `PartyInvite` 26 (client -> server, then server -> invited client), `PartyAnswer` 27
  (client -> server), `PartyUpdate` 28 (server -> member). Protocol 19; notes/net.md section 2 lists them. `PartyUpdate` is count u8 (0, or 2 to 4) and the slots.

## Stages

| ID | Stage | State | Commits (engine / game) | History |
|---|---|---|---|---|
| [world-1] | No token (protocol 18); `--room` / `--new-room` for the rendezvous; the windowed start without flags tries `server.cfg` or the default address and falls back to the offline game with a HUD line; `--offline`, `--try-connect`; the tools, gates and the friends' guide without tokens | **Built** (not reviewed); gate G25 | - | - |
| [world-2a] | `server_window`: one zone whose window follows the players, the World's edit store, the leash, spawn at the village, the `World:` line, `world.session` | **Built** (not reviewed); `WorldMode.*`, the 1 km drill | - | - |
| [world-2b] | One sim zone per group of players (several simulations under one op stream), events filtered by window | **Not started** | - | - |
| [world-3] | Merge and split of sim zones | **Not started** | - | - |
| [world-4] | Parties: invite, answer, HUD markers, no damage between members, spawn at the leader | **Built** (not reviewed); `Party.*`, `PartyNet.*`, `vortex_server --bot-party` | - | - |

Acceptance:
- [world-1]: a start with nothing at the address falls back to the offline game within about 3 s (`--try-connect` to
  an unused local port; never 27015); the session check (G16) and G15 pass without tokens.
- [world-2a]: a `vortex_server` drill with 2 bots that walk 1 km out together and back: hashes equal, an edit made before a
  zone left is there when it comes back, the store use logged and within the slots. A unit test; a gate if it runs
  in under 60 s.
- [world-3]: bots that meet merge into one zone and split again; hashes and entities agree all the time.
- [world-4]: unit tests of the server's party rules; a bot drill line; the HUD in a screenshot of a session client.

[world-4] needs no zone: its rules work in every session. It could be built before [world-2a] when the owner wants
parties first.

## Rejected alternatives

| Rejected | Reason |
|---|---|
| One server window over the whole map | 800 x 600 chunks x 44 rows is 21 million cells; a 1 km square already overflowed the store (58 140 dense chunks, m). |
| A `voxel::World` with sparse cells instead of one toroidal window | It changes the World's grid contract (`World.GridEncodingMatchesShaderContract`), its streaming and its packing; a window per sim zone keeps all of that. |
| One op stream per sim zone | A merge would then join two streams, and every client of the smaller zone would have to join again. One stream with a filter by window costs nothing at a merge. |
| A token kept for the live server | The friends cannot double-click with a token; the address is the only thing to share. |
| E to invite | E is Use (mechanisms, holding); a player near a door would invite instead of open it. |

## Open questions

1. **The edit store on disk.** Recommended: no, in memory while the server runs; decide when the world mode has its
   first long session.
2. **Damage between strangers in the world mode.** Recommended: off (decision 6) until the owner asks for it.
3. **A name for each player.** Today a player is `Player <slot>`. Recommended: a name in the settings file, sent in a
   later `Hello` field with the next protocol change after [world-4].
4. **More than one server address in `server.cfg`.** Recommended: one; a list waits for a second server.
