# Open world: one server for the whole map, sync zones, parties, a start without flags

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[networking|networking]] · [[rendezvous|rendezvous]] · [[land|land]] · [[../notes/net|net notes]] · [[../../../docs/play-with-friends|play with friends]]

| | |
|---|---|
| Status | [world-1] built (no token, the start without flags, the offline fallback). [world-4] built (parties, protocol 19). [world-2a] built (one zone that follows the players). [world-2b1] built (skip events, audiences, the shared edit store, protocol 20). [world-2b2] and [world-3] built (sim zones, splits and merges, protocol 22, gate G27). [world-5] built (idle regeneration, no protocol change). |
| Decided | - Owner's request (2026-12-07, week plan item 6): idle regeneration, "Idle regeneration" ([world-5]); us (2026-12-08): its answers. <br> - Owner's request (2026-11-30): "improve server sessions implement real open online world with sync in zones, remove token system, if server is open on stallion-macau.tun.ply.gg:16487 connect to it if not go to offline, so friends can just double click on exe without argument flags, party maker feature, in game click on player to add to party and discover world together, dynamic sync zone". <br> - Us (2026-11-30): items 1-7 of "Decision in brief", each with the recommended answer. |
| Next | A review of [world-2a] .. [world-4]. |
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
4. **Dynamic zones.** Players whose feet come within 20 chunks of every member of a group (with `server_window = 96`
   and 48-chunk clients) share one simulated zone (one world window, one physics scene); a group's members more than 24
   chunks apart split into separate zones ("Zones": complete linkage, the hysteresis 20 / 24). One op stream for all.
   Each client gets events, entities and chunk data for its own window only. Bodies outside every zone are put to rest
   or despawned. (Settled at [world-2b]: the first draft's "within 2 chunks of each other" meant zone boxes; the leash
   needs a margin, so the numbers are feet distances derived from the window sizes.)
5. **Parties.** In the world mode a player aims at another player and presses the middle mouse button: the other
   player sees `<name> invites you to a party - Y join, N decline`. Party members see names and distance markers,
   cannot damage each other, and respawn or join next to the party leader. At most 4 members. A player with no party
   spawns at the starter village. Party state is the server's only and travels in messages.
6. **Damage in the world mode.** The world mode is a sandbox (`sim::SandboxRules`). All 16 spells, mana and casts work
   as offline. With the session key `pvp` (in `world.session` since 2026-12-09; fight.md "Open-world PvP") players who
   are not in one party are enemies and hurt each other; party members take only friendly fire's share (fight.md
   "Friendly fire"). Without it there is no damage between players.
7. **Budgets.** Every sim zone draws on one store budget; a new zone that would pass 95 % of it is refused and its
   players stay where they are, held at the edge (`World: zone budget: ...`). The server logs `World: zones Z, chunks C,
   edited E, ...` and one line per zone every 10 s. Every stage measures its cost (zones, store use, join time, tick
   time).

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
| it answered, and the connection ended during this game's bake | `Server connection lost - playing offline` |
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
  window still stops at `sim::kMaxRegionChunks` (512). `engine/tools/server/sessions/world.session` was the whole map
  (800 x 600 chunks) with a 128-chunk window; it is a server-only key, so no wire byte changed. Since [world-2b2]
  `world.session` sets `server_window = 96` and `zone_window = 72` ("Zones" below); a session without `zone_window`
  keeps this one zone.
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
  --precasts 10 --walk-out 1000 --walk-angle 10 --ticks 28000`. The precasts go 30 m either side of the spawn; the run
  fails unless their chunks hash the same at the end (`World: the precasts' edits came back`). The unit test is
  `WorldMode.AnEditLeavesWithTheWindowAndComesBack`.

### Zones (the design for [world-2b] and [world-3])

Settled 2026-11-30 at the start of [world-2b] (the recommended answers; they replace the first draft of this section).

- A **zone box** is a player's client window (its `WindowUpdate`, else 48 x 48 chunks) around the feet, full height.
  The server names the widest client window its zones hold in the Welcome (`maxWindowChunks`, protocol 35;
  `net::MaxClientWindowChunks`: `zone_window` less 24, so a lone zone keeps 12 chunks of room; 48 with `zone_window`
  72). A client takes min(its view distance, that limit); the server counts a wider `WindowUpdate` as the limit in the
  leash and the zones (game-ui.md "Settings").
- A **sim zone** is one `sim::Simulation` (its own `voxel::World` window, physics, scene, `sim::CastContext` and cast
  queue) in `Server::Impl::zoneSet.zones`. Its window follows the middle of its members (the leash keeps every member's zone box
  plus the 3-chunk flood margin inside it). A sim zone has one of two sizes: **lone** (`zone_window`, 72 chunks on the world
  map: a 48-chunk zone box, the leash inset and members up to 12 chunks apart) or **wide** (`server_window`, 96 chunks:
  members up to 38 chunks apart). (Settled at [world-2b2]: with a 64-chunk lone window two players who walk together
  could be only 4 chunks apart, and the leash held the leader in the drills: 72 chunks.) The session key `zone_window` turns the zones on; without it a `server_window` session keeps [world-2a]'s one
  zone.
- **The spawn is a member.** Every grouping counts the spawn point (the village) as a member without a player, so one
  sim zone always holds the spawn: a join lands in a loaded world and is never held. The spawn's zone is wide (about
  17 000 store slots on the world map, m) and never moves away from the spawn: players who leave it get a new zone.
- **Grouping** (`net::PlanZones`, a pure function, every 30 ticks and at an admin teleport): complete linkage in key
  order (the spawn first, then the slots): a member joins the first group whose every member's feet are at most `merge`
  chunks from its own (x and z), or `split` chunks for one in its own sim zone (the hysteresis); else it starts a
  group. So no group is wider than `split`. With `cap` = the wide window less twice the leash inset (half a client
  window, a chunk of slack, the flood margin and one more), `split` = cap - 14 and `merge` = split - 4: with
  `server_window = 96` and 48-chunk clients, cap 38, split 24 chunks (96 m), merge 20 chunks (80 m). The 14 chunks
  between the split and the leash are the time a new zone has to load before a leaver is held (about 11 s at a walk).
  These are the spawn's group's distances. A group without the spawn uses the lone ones: `lone split` = the lone window
  less twice the leash inset and twice the follow slack (12 chunks at 72), `lone merge` = lone split - 4 (8 chunks).
  So such a group always fits a lone zone; two players who drift further apart get a lone zone each, never one wide
  zone (a wide zone for two drifting walkers took 18 000 slots, the budget refused it and the leash held them for
  4 480 ticks in a drill). The spawn's group gets a wide zone; every other group a lone one (a wide one only when its
  feet are further apart than a lone window holds).
- **Which zone a group gets.** The spawn's group chooses first and keeps the spawn's zone. Then, the groups with more
  players first, the sim zone that holds most of a group (2 per player, 1 for the spawn; then the lower zone id) keeps
  it, if it is big enough and no group took it before; its focus moves to the group's middle. Otherwise the group gets
  a new sim zone of the size it needs, centred on its middle. (Settled at [world-2b2]: when the spawn's zone followed
  the larger group, its window stayed on the middle of the spawn and the leavers until the spawn's new zone loaded, and
  the leash held the leavers for 10 s; G26 measured 608 leashed ticks and 0.70 m of error.) A new zone loads in the background (edit store, else
  the generator) while its players go on in their old zones.
- **A held member leaves its group** (the owner's playtest of 2026-12-05, "some weak force pulls players to each
  other"): the follow slack keeps a window up to a chunk off its members' middle, so the leash held a member who walked
  away from the others at 11 chunks, short of the 12-chunk lone split; no plan split them, and its client was corrected
  back toward the others every snapshot. Now a player in a sim zone that the leash would hold, with no zone to move to,
  is not held: it asks for a plan at the start of the next tick (`Server::Impl::LeashPlayer`, `StepZones`; never
  inside the zones' steps, where a new zone would miss the tick), in which it is linked to no other member and counts
  for no zone (`net::ZoneMember::held`), so its group gets a new zone centred on its feet and the leash spares it. One
  tick's step past the leash stays inside the leash's slack chunk. A zone the budget refuses leaves it held, as a wall
  (it asks again every 30 ticks). `ZonePlan.AMemberTheLeashHoldsGetsANewZoneOfItsOwn`,
  `PartyNet.PartyMembersWhoWalkApartFeelNoPull`.
- **Transfer** (between ticks, never inside a cast): a player moves into the group's zone once that zone has its reach
  and the flood margin loaded (5 chunks round the feet, every row) and its feet are inside the leash. While it waits,
  the server asks the new zone to load that box first (`World::RequestLoad`): in the World's own order (every surface,
  then the caves) the box's lowest rows came last, the move came after 455-605 ticks, the old zone's window left the
  leaver meanwhile and the server held it while its client walked on (G27: 123-175 corrections of a held player in one run, max error up to
  0.52 m). With the request the move comes after 5-75 ticks
  (`Region250.ALeaverMovesBeforeItsNewZoneLoadsItsWholeWindow`). The rest of its box loads
  after the move (a hash check skips a chunk the zone has not loaded; `ChunkData` of a changed chunk comes from the
  edit store meanwhile, and the `ChunkData` of any other cell the zone still loads waits for it, never dropped: a
  terrain-mode client gets every chunk, `WorldZones.ATerrainModeClientGetsEveryChunkAfterAQuickMove`). A held body is let
  go with the echo of an auto-drop (`Hold.AUseEdgeRightAfterAMoveWithAHeldBodyIsAnEcho`). A wait for the whole box (765 ticks in a drill) let the old zone's window move away from the
  leaver, which then stood outside its colliders. Its `PlayerState` and input queue go on unchanged; the character is
  made again in the new physics at the same feet, and its caster state (mana, the spell gap, burning) moves with it. A
  sim zone with no player left and no conjured matter waiting to expire ends (the spawn's zone never ends).
- **One op stream.** `opSeq` stays global: every client applies the same numbered stream. Each logged event has an
  **audience**: a terrain operation goes to the clients whose window meets the chunks it changed; a magic zone start or
  cancel to every client (a magic zone acts where it lies, whichever sim zone a player is in); every other event (bodies,
  cast effects) to the members of the sim zone that made it at the time it was made. A client gets a `SkipEvent` (kind
  43, count u16) for each run of events that are not for it and counts their opSeqs as applied (protocol 20). Every
  chunk sync rule holds: an operation a client did not get changed no chunk of its window, and a chunk that enters its
  window later comes as `ChunkData` from the `modified` map.
- **One terrain.** Sim zone windows may overlap. Every chunk an operation changes is written to the shared edit store at
  once (`EncodeChunkAt`) and copied whole into every other sim zone whose window holds it (`SetChunkEncoded`; a cell
  still loading takes the copy and drops its generation). So two sim zones never hold different voxels for one chunk,
  and a chunk that enters any window comes from the store, else from the generator.
- **NetIds and magic zone ids** are allocated from one server counter (each simulation's counter is set from it before
  its zone runs and read back after): unique across sim zones. A new sim zone continues the counter (its cast context
  starts with it, never at 1). `Magic.MagicZoneIdsStayUniqueWhenANewSimZoneStarts`.
- **Ops stay in their zone.** A spell's operators stop at its zone's window less the flood margin (and at the play
  bounds), as a blast's centre does (`AimRules::insideWindow`): no op changes a chunk outside the zone that ran it, so a
  client of another zone, which applies the whole op, and that zone's copies agree.
- **Crates and holds across a move.** A player's crates stay its own (the cap and a leave remove them in whichever zone
  holds them: `Server::Impl::DespawnNetId`). A teleport (an admin's or a respawn) runs the grouping at once and moves the
  player in the same tick when the zone it joins already holds it (`Server::Impl::Relocate`), so its old zone never
  refocuses on it. `Hold.ACrateDroppedBeforeAMoveStaysItsOwnersCrate`, `WorldZones.ATeleportIntoALoadedZoneMovesInTheSameTick`.
- **Bodies.** A replicated body lives in the sim zone that made it and stays there; the entity checks of a client are
  over its sim zone's bodies. When a player moves, its client alone gets an `EntityDespawn` (`Left`, protocol 22) of every body
  of the zone it leaves and an `EntitySpawn` of every body of the zone it enters, as its baseline would hold it (the rest
  pose of a resting body, the holder of a held one): `Server::Impl::HandOverBodies`. No body is destroyed and the other
  clients see nothing. A `Left` despawn leaves no tombstone, so a client takes a later spawn of the NetId (it met the
  body again); every other despawn still tombstones. What the mover holds is released in the zone it leaves. A sim zone ends only with nobody in it, so its
  bodies go with no event. The smugglers' crates of goods are the exception: `Server::Impl::MoveGoods` makes them again in the
  other zone ([enemies.md](enemies.md) "`[foe-5]` as built"). A copy a zone could not install (no store slot) is not saved over the newer edit store
  entry (`World::ForgetEdits`, `World.ForgottenEditsAreNotSavedOverTheSharedStore`). A Detach with a NetId reaches the clients of other zones as a Detach without it (client
  rubble). `WorldZones.BodiesSurviveAMoveAndComeBackToTheMover`.
- **Goblins** ([chr-3]). The server has one goblin set. The sim zone that steps it is the one whose window holds the
  dungeon's middle with the flood margin (of several, the one with most players, then the lower id:
  `Server::Impl::GoblinZone`); the goblins see only that zone's players, and only its clients get `GoblinStates` (the
  others get one empty message, which removes what they drew). With no such zone the goblins wait. A goblin's kill
  respawns the player at the village and the grouping runs at once, so the player moves into the spawn's zone.
- **Budgets.** All sim zones share the server's store budget (`chunk_capacity`, else `sim::kMaxRegionStoreSlots`):
  before a new sim zone is made, its slots are estimated from the dense chunks per column of the sim zones loaded now;
  a zone that would pass 95 % of the budget is not made, its players stay where they are (the leash holds them at the
  edge) and `World: zone budget: ...` is logged once per group. The line `World: zones Z, chunks C, edited E, ...` is
  logged every 600 ticks with one `World: zone N ...` line per sim zone.

### The edit store

- The edit store is one `voxel::RegionStore` without a directory (memory only), shared by the World of every sim zone
  (`WorldConfig::editStore`). Every chunk an operation changes is written to it at once (`Server::Impl::MirrorChunks`);
  a World also writes a modified chunk that leaves its window and reads it back when the chunk enters again. A client
  window stays inside its sim zone's window (the leash), so a client's `ChunkData` always comes from its sim zone.
- Budget: a chunk's RLE is 0.2-4 KiB (e) (the arena's 9.6 MiB for 7904 packed chunks, m). 100 000 edited chunks
  are about 200 MiB (e). The store is logged (`World: zones Z, ..., kept K in the edit store (X MiB)`) and capped at
  512 MiB (`ServerSettings::editStoreCapBytes`, read every 30 ticks); over the cap the server refuses new casts and
  spells of players (`CastRejection::Outside`), logs `World: edit store full: ...` once and adds `full: casts refused`
  to the line. It lives while the server runs; a restart forgets it (a later stage may write it to disk).

### Bodies, mechanisms, conjured matter

- A replicated body that leaves every sim zone is despawned (`DespawnReason::Destroyed`); a body at rest at the edge of
  a window that moves stays only while its chunk is loaded (L8: a body over unloaded terrain is frozen; here it goes).
- The world mode has no template: no lights, no crates at start. Its mechanisms are the village gates' doors
  (`sim::VillageGateTemplate`: two hinged `Door` leaves per gate of the ring wall, from `LandStructureSite::gateSpans`,
  the same plan data on the server and offline), which live in the village zone ("Spawn"), and the buildings' doors
  (`sim::PlanBuildingDoors`, one per doorway a land structure cuts): every sim zone builds those within 48 m of its
  players, at most 32, and takes them away past 64 m (mechanisms.md "Building doors").
- Conjured matter (`sim::KnitRegistry`) belongs to the caster's sim zone and expires there: a sim zone with scheduled
  work (`CastContext::schedule`) does not end, even with nobody in it, until the work is done (at most the longest spell
  lifetime). Its expiry operations reach every zone through the copies of changed chunks.

### Spawn

- A player with no party spawns at the starter village (the land map's village point, the world origin). A party
  member spawns 2 m beside the party leader ([world-4]).
- The village zone (`Server::Impl::StartVillage`, `ServerVillage.cpp`; land sessions with `zone_window`): the spawn
  zone stays loaded for the whole session with its focus fixed on the middle of the village ring, as the castle
  event's zone does. It holds the gate doors (built once their chunks are loaded; `Village: N gate doors built`).
  `PlanZones` never plans it: a player within 120 m of the middle moves into it, a member stays up to 110 m and is
  planned past that, and a pending move is held while the member is within 130 m (a band, no flicker at the edge).
  Its window leash is loose, as in the event zone. `vortex_server --bot-use P --bot-through --stand --spawn-at -6,122`
  makes each bot open the nearest door and walk through (`Mechanisms: bot N: X doors walked through, Y not passed`).

### Budgets

- Server store: every sim zone's `ChunkStore` takes slots only for its dense chunks; all of them share the session's
  budget (`chunk_capacity`, else `sim::kMaxRegionStoreSlots`, 58 140). A new zone is made only if the slots in use plus
  its estimate (its window's columns times the dense chunks per column of the zones loaded now) stay within 95 % of the
  budget; else `World: zone budget: ...` is logged once for the group, and its players stay in their zones (the leash
  holds them at the edge). On the world map a lone zone (72) takes about 9 500-10 900 slots and the spawn's wide one
  (96) about 17 200 (m, G27): the spawn's zone and 3 lone zones fit; a 4th is refused and its players are held.
- A new zone loads in the background (the World's own jobs) while its players play on in their old zones; a player
  moves when its box and the flood margin are loaded. The `World: slot N moved ... after T ticks of loading` line
  names the wait.

## Idle regeneration ([world-5])

Owner's request (2026-12-07, week plan item 6): "implement chunk regeneration of terrain, structures when no activity
in region, 2 min delay like". Settled 2026-12-08 at the start of [world-5], each with the recommended answer.

- **What it does.** On a world server, a part of the map where no player was near for `idle_regen` seconds (120 on
  `world.session`) gets its edited chunks back from the generator: blast holes, conjured matter, broken walls and
  houses (the land generator stamps the structures). The edit store and the `modified` map lose those entries, so the
  open world heals and the store does not grow without limit. Session key `idle_regen = S` (seconds, 0 off, the
  default; only with `zone_window`); `vortex_server --idle-regen-seconds S` sets it for a run
  (`ServerSettings::session.idleRegenTicks`). Server-only: no wire byte, no protocol change, no player rule change.
- **The unit is a cell:** 8 x 8 chunk columns (32 x 32 m), full height (`net::kRegenCellChunks`). Only the cell's
  chunks in the `modified` map are made again; a pristine chunk costs nothing. A cell is never split over a client:
  either all its chunks are made again, or the ones a client window holds wait (below).
- **Activity keeps a cell.** A cell's idle clock starts again (its `lastActive` tick) when, at the scan (every 60
  ticks, `kRegenScanTicks`), any of these holds:
  1. A joined player's client window (as its last `WindowUpdate`, else 48 chunks round the feet) grown by one cell
     (8 chunks, `kRegenMarginChunks`) meets it. With 48-chunk clients a player keeps everything within about 128 m
     on x and z. So a cell that resets is at least 32 m outside every client window: no client sees it change.
  2. An operation changed a chunk of it (`EmitOp`; also an expiry of conjured matter).
  3. A sim zone whose window meets it has scheduled work (`CastContext::schedule`: conjured matter waiting to expire,
     a moving front); the expiry operation must find its matter.
  4. A replicated body in it is awake (not at rest), or a held one.
  An operation in the first tick of a cell's reset counts too (`>=`). Recommended over "edits only" (a player who watches a ruin would see it heal) and over "a player within a radius"
  alone (an expiry would land on pristine ground).
- **How the clients get it: no message.** The reset marks the chunks pristine (out of the `modified` map, out of the
  edit store, `World::ForgetEdits` in every sim zone). A client window never holds a reset chunk (activity 1), and a
  client keeps no chunk outside its window (`keepUnloadedEdits` is refused on a client). When a client's window later
  enters the chunk, the `WindowAck` has no modified bit for it, and the client generates it, as the server's zones
  do: the same generator (`buildHash`), so the hashes are equal by construction. Recommended over ops in the opSeq
  stream (a "restore" op would carry whole chunks to clients that do not hold them, and every op is integer contract)
  and over `ChunkData` (no client holds the chunk). Guard: a chunk that a client window holds at the reset tick (a
  teleport or a respawn landed there since the scan) is not made again; its cell is active again. A `WindowUpdate`
  that arrives after the reset is answered from the new `modified` map; one that came before has put the chunk in
  `p.window`, so the guard holds it.
- **A sim zone that holds the chunk** (the village's zone, which never ends, or a lone zone near its edge) makes it
  again from the generator, whole within the tick: `SetChunkEncoded(Edit)` in every zone whose window holds it, as the
  castle's reset does (`Server::Impl::MakeChunkPristine`, shared with it), the hash cache marked stale. A chunk no zone
  holds is only forgotten: the next zone that loads it generates it. Physics: the installed chunk counts as edited, so
  its colliders are made again and a parked body over it wakes.
- **Bodies, ropes, mechanisms, fires.** At the start of a cell's reset (after a last look that no client window holds
  it: a respawn or a teleport since the scan makes the cell active again and nothing goes), in every sim zone whose
  window meets the cell: replicated bodies at rest whose centre is in the cell are despawned (`Destroyed`: rubble,
  detached pieces, crates; a crate leaves its owner's list), except mechanisms (the village's gate doors stay as they
  are: they hinge on plan data, not on the terrain) and held bodies; a rope whose anchor is in the cell, or whose load
  goes, is cut away (`EntityDespawn`), except a mechanism's chain. Fire on the server is voxel
  ids only (spread is offline only), so it goes with its chunk; hot slag or metal too. Magic zones (slick ground,
  wards) hold their zone's schedule, so their cell waits (activity 3).
- **The castle event keeps priority.** A chunk that meets the dome (`ChunkMeetsDome`) is never in a cell's list: the
  castle's own reset ("Time limits and the reset" in [castle-siege.md](castle-siege.md)) makes those, and only after
  its event. While the castle's reset runs, the idle regeneration does no work that tick, so their two budgets never
  add up in one tick.
- **Budget, no hitch.** A due cell goes into a queue (key order: x, then z). Per tick at most 4 cells start
  (`kRegenStartsPerTick`), at most 4 chunks are made again in a zone (`kRegenMadePerTick`) and at most 256 chunks are
  only forgotten (`kRegenForgottenPerTick`; a map erase and a store erase each, e: 1-3 us). A cell may take several
  ticks; every chunk is whole within its tick, so a check never sees half a chunk. A chunk whose zone has no free store
  slot is not made again (`ZonesCanTake`): its cell waits, so no zone keeps an old copy that a later unload would write
  back. The scan turns the keep boxes into the set of cells they cover (about 100 per player) and looks up each cell
  that holds edited chunks once (a map of cell -> chunks, fed by `EmitOp`): under 0.1 ms with 1 000 cells (e).
- **What is logged.** One line per reset cell, `Regen: cell (X, Z) after S s idle: N chunks (M made in zones, F
  forgotten), B bodies, R ropes, T ticks, X ms` (a cell stopped on the way: `Regen: cell (X, Z) waits ...`), and one
  more line in `WorldLine()`: `Regen: idle S s, C cells waiting, R cells reset, N chunks (M made in zones, F
  forgotten), B bodies, R ropes, H held by a client window, F by a full store, at most X ms a tick (scan Y ms)`.
- **Measured** (2026-12-08, Windows PC, dev build, G26: 2 bots 1 km out, the village's 10 precasts): 4 cells, 30
  chunks made again in the village's zone, 2-3 ticks a cell (4 chunks a tick), 3.4-5.6 ms a cell, at most 3.63 ms in
  one tick (about 0.9 ms a chunk under the drill's load), the scan under 0.02 ms; hashes equal, 0 hash mismatches. A
  chunk that is only forgotten costs no generation (unit tests). On the UHD 620 laptop the tick cost is estimated at
  1.5-2 times that (e).
- **Offline: skipped.** The offline game has no server: its world is the player's own, and its region files keep the
  edits on purpose (the editor). The in-process server of `--connect` is a world server like any other and does it
  when its session sets `idle_regen`.
- **The gates.** G26's bots are about 1 km out for longer than 120 s, so the village's precasts heal while they are
  away: G26 now wants `World: the precasts' chunks healed` (their hash at the end equals the hash before the casts)
  and a `Regen:` line with at least one cell reset. G27 proves the edit store across zones (the walkers' far edits
  come back from it), and its walkers are away longer than 120 s too: it runs with `--idle-regen-seconds 0` (without
  it, 3 of the walkers' cells healed and the far-edit check failed, as it should).

Rejected: a reset by sim zone (a zone ends whenever its players leave, and the spawn's never ends, so the village would
never heal); a reset of whole 1 km squares (one player at the edge would keep a whole square edited); a saved copy of
the old chunks (memory for nothing: the generator makes them).

## Merge and split ([world-3])

- **Split:** a sim zone whose members fall into more than one group keeps the spawn's group, else the group with most
  players (then the lowest key); each other group gets a new sim zone ("Zones" above) and moves when it is
  loaded. While it waits, its old zone centres on all its members if one window holds them, else on those it keeps.
- **Merge:** members of other zones whose feet come within `merge` chunks of every member of a group join it. The spawn's zone, else the sim zone that holds
  most of them (2 per player, 1 for the spawn), takes the others if it is wide enough: its focus moves to the group's middle, the others
  move in once their boxes are loaded. Else a new wide zone is made for the group and every member moves into it. A
  sim zone left without players and without scheduled work ends (the spawn's never does).
- Clients see no change of their window, base or opSeq stream: a move is a server matter. The mover's client gets the despawns
  of the bodies it leaves and the spawns of the bodies it meets ("Zones", bodies), as ordinary events.
- Checks: a merge or a split changes no chunk; the hash and entity checks of every client go on over its own sync box
  and its sim zone's bodies.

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
- **No distance bound:** a party holds its members together by nothing (the owner, 2026-12-05: with dashes a player
  goes any distance, so a soft pull has no use). Members far apart play in different sim zones, as any two players.
- **HUD:** each member's name and distance over the head and, when out of view, at the screen's edge (HUD quads, as
  the status tags).
- **Wire:** `MessageType` `PartyInvite` 26 (client -> server, then server -> invited client), `PartyAnswer` 27
  (client -> server), `PartyUpdate` 28 (server -> member). Protocol 19; notes/net.md section 2 lists them. `PartyUpdate` is count u8 (0, or 2 to 4) and the slots.

## Shared areas (2026-12-09)

A shared area is one sim zone as the players see it. The owner read a player who left the area as a bug: the player
went out of sync with no word on the HUD. The rule:

- **Who sees what:** players in the same area see each other's terrain changes, bodies and spells. A player in another
  area still shows as a figure and a map marker (every snapshot carries every player), but its changes are not sent
  here until the two areas meet again (the edit store keeps them; a zone that loads the chunks later has them).
- **Wire:** `RosterEntry::area` u8 (protocol 30): equal tags share a sim zone; 0 on a server without sim zones (all
  share one). The server numbers the areas 1, 2, ... in slot order in each `Roster`, so a tag means nothing across two
  rosters. A server with sim zones sends the `Roster` in a sandbox too: on a join, a leave and every zone transfer
  (a split, a merge, a move into the castle's zone).
- **HUD (the game's party notice line, 4 s):** `Player N is too far away: you no longer share changes` when another
  player leaves the own area, `Player N shares your area again` when it comes back; several at once (the own move into
  another zone) give one line with the count. The first roster gives no notice. Players in the castle event zone get
  the event's own Roster (its members only), so they see no notice for the players outside it.
  The minimap keeps every player: one past its 96 m circle sits on the rim, dimmed, and a player in another area has a
  hollow ring round its dot. The full map writes each player's name beside the dot.
- **Party members:** the zone plan keeps a party's members in one zone while they fit in it (the `PartyNet` test);
  past that they split as any two players, and the notice says so. When no new zone fits the budget, the leash holds
  a player at its zone's edge (a castle event zone that nobody uses gives its slots first, castle-siege.md "The event
  zone"), and the HUD says `TOO FAR FROM THE OTHERS - THE WORLD CANNOT LOAD MORE HERE` while it
  does (`Snapshot::Fight::kLeashed`, protocol 30).

## Stages

| ID | Stage | State | Commits (engine / game) | History |
|---|---|---|---|---|
| [world-1] | No token (protocol 18); `--room` / `--new-room` for the rendezvous; the windowed start without flags tries `server.cfg` or the default address and falls back to the offline game with a HUD line; `--offline`, `--try-connect`; the tools, gates and the friends' guide without tokens | **Built** (not reviewed); gate G25 | - | - |
| [world-2a] | `server_window`: one zone whose window follows the players, the World's edit store, the leash, spawn at the village, the `World:` line, `world.session` | **Built** (not reviewed); `WorldMode.*`, the 1 km drill | - | - |
| [world-2b] | One sim zone per group of players: [world-2b1] and [world-2b2] | **Built** (not reviewed) | - | - |
| [world-2b1] | The base: `SkipEvent` and event audiences (protocol 20), `WorldConfig::editStore` shared by worlds, the server's `Zone` (one zone) | **Built** (not reviewed); `World.ASharedEditStoreAndAWholeCopyKeepTwoWorldsEqual`, `Wire.ASkipEventRoundTripsAndStandsForItsOpSeqs`, `Client.ASkipEventCountsItsOpSeqsAsApplied` | - | - |
| [world-2b2] | Several sim zones (`zone_window`): the grouping (`net::PlanZones`), splits into new zones, moves, the write-through edit store and the copies between zones, budgets, the `World:` lines | **Built** (not reviewed); `ZonePlan.*`, `WorldZones.AFarPlayerGetsItsOwnZoneAndEditsPassBetweenZones`, `WorldZones.AnEditStoreOverItsCapRefusesCasts`, `WorldZones.BodiesSurviveAMoveAndComeBackToTheMover`, `Hold.AHeldBodyStaysInItsZoneWhenTheHolderMovesAway`, gate G27; a member the leash would hold leaves its group (playtest fix of 2026-12-05, `PartyNet.PartyMembersWhoWalkApartFeelNoPull`) | - | - |
| [world-3] | Merge and split of sim zones (the same plan as [world-2b2]: a group takes a zone wide enough or a new one), `vortex_server --walk-apart`, gate G27 | **Built** (not reviewed); gate G27 | - | - |
| [world-4] | Parties: invite, answer, HUD markers, no damage between members, spawn at the leader | **Built** (not reviewed); `Party.*`, `PartyNet.*`, `vortex_server --bot-party` | - | - |
| [world-5] | Idle regeneration: cells of 8 x 8 chunk columns with no player near for `idle_regen` seconds get their edited chunks back from the generator (no message; the castle's dome excluded), bodies at rest and ropes there go, 4 made and 256 forgotten chunks a tick at most | **Built** (not reviewed); `IdleRegen.*`, gate G26's `healed` check | - | - |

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
