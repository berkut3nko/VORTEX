# Cleanup and optimization tour

[[../../../00 Docs Map|Docs map]] · [[../ROADMAP|roadmap]] · [[perf|perf]] · [[../ARCHITECTURE|architecture]]

| | |
|---|---|
| Status | Plan, approved by the owner on 2026-12-07 (start: P0 and D1) |
| Decided | The owner, 2026-12-07 |
| Next | P0 and D1 |
| Open | none |
| History | - |
| Marks | code read at game `564e9a0`, engine `3b100bb` (protocol 27) |

The core is built. Most next work is polish and features, so this plan makes the code cheaper to extend: less
duplication, smaller files by responsibility, cheaper hot paths where a measurement shows a cost, and shorter current
documents. Every step is a short branch from `main`, passes `tools/verify.sh quick`, gets a fresh review and is
committed engine first, then game.

## Rules for every step

- Refactors first. A refactor keeps the wire bytes, the log lines that gates read (docs/verify.md), the golden hashes
  (`kGeneratorGoldenHash`, `kLandGoldenHash` and its parts, `kFortGoldenHash`, `kLandStructuresGoldenHash`) and
  `kPlayerRuleRevision`. A step that must change one of them is not a refactor: it is planned on its own.
- Op order is part of the contract: a helper that replaces a `std::set` or a loop keeps the visit order (CLAUDE.md
  "World edits and blasts").
- Rounding rules are not interchangeable: `Edge` (`-floor(0.5 - e / vs)`), `C` (`ceil(e / vs - 0.5)`) and `floor`
  differ at ties. A shared builder takes the rule as a parameter.
- One branch per step, at most 2 building agents at once.

## Measured (the Windows PC, not the UHD 620)

Measured on 2026-12-07 with the `main` build (`Build:` line game `564e9a0`, engine `3b100bb`, RelWithDebInfo, Clang
23.1.5) on this Windows PC (16 threads, "Intel(R) Graphics"). This GPU is about 8 times faster than the UHD 620
(G21 far view: GPU sum 2.26 ms here, 18.2 ms on the UHD 620), so only the shares carry over. One run each (m).

| Run | CPU frame p50 / p99 | Simulation p50 / p99 | GPU sum p50 | Lighting share of the GPU sum |
|---|---|---|---|---|
| Far (`--frames 1200 --camera=-1,61,65,-0.241,-0.55`) | 2.33 / 7.32 ms | 0.03 / 0.12 ms | 2.26 ms | 1.13 ms, 50 % |
| Near (`--camera probe`) | 3.23 / 5.28 ms | 0.03 / 0.25 ms | 3.16 ms | 1.75 ms, 55 % |
| Dungeon (`--goblins --land assets/world`, 2400 frames) | 3.75 / 5.72 ms | 0.03 / 0.09 ms | 3.68 ms | 2.47 ms, 67 % |
| Siege matrix (`--siege-matrix --after-fill`, 2800 frames) | 3.21 / 8.37 ms | 1.82 / 5.59 ms | 3.13 ms | 1.54 ms, 49 % |
| Practice (`--practice`, 1500 frames) | 2.79 / 3.81 ms | 0.00 / 1.46 ms | 2.70 ms | 1.24 ms, 46 % |

- Casts: the 16 spells of the siege matrix cost 0.02-0.93 ms each at T_run (`Magic:` lines; the slowest are
  Barricade Wave 0.93, Firestorm Sweep 0.93, Pitchfall 0.91 and Molten Pour 0.57 ms). Fire spread: 0.62 ms average,
  1.42 ms at most a logical step.
- Server ticks with 2-4 bots (`Ticks:` line): drill (G11) p50 under 0.25, p99 under 2.75 ms; arena walk (G13) p50
  under 0.50, p99 under 2.25 ms; 2v2 fight (G22) p50 under 0.25, p99 under 2.25 ms. Cast cost per 10 000 work units p50
  under 0.4-0.7 ms.
- World server, G27's command (3 bots walk 1.5 km apart, zones made and moved): ticks average 1.69 ms, p50 under
  0.75 ms, but **p99 under 16 ms, 846.5 ms at most and 266 ticks over 16.7 ms** of 29 749 (wall clock; the 3
  in-process bots share the cores and stream their own worlds, so part of it is the test rig). Zone moves themselves
  log 1.3-4.0 ms; the server's checks 10.12 ms at most per peer and tick. The spikes have no per-phase line yet: item
  P0 finds them. P0.1 (2026-12-07, the phase split): streaming is 79 % of all tick time (32 of 41 s), and most ticks
  over 16.7 ms are 17-25 ms streaming ticks. The worst ticks (300-850 ms) were zone ends: freeing the zone's world
  took 40-620 ms. Inside streaming the slow parts were heap allocations (a 37 KB collider snapshot took 2-9 ms), and
  slow parts also showed in flush and physics: the in-process bots, each zone's own job pool and the Windows heap
  together. A pool of snapshots changed nothing measurable and was dropped. One job pool for all zones did not
  either.
- 10 fighting bots (`duel.session --clients 10 --fight --ticks 3000`, 5 % loss): the round ended (team 1 won 5-4,
  9 kills) and all 10 clients left at tick 1693, but the server then printed nothing more for 15 minutes at 3.2 GB
  and was stopped by hand: no `Ticks:` line. A hang or a very slow end of run with 10 clients (G22 with 4 clients
  ends normally). Cause (P0.1): without `--until-round-end` the session ends itself at the round's end, `Tick` then
  does nothing, and the scripted loop waited for a `--ticks` count that never came. Fixed in `vortex_server`.
- The UHD 620 dungeon of 2026-12-01 (ROADMAP "Performance and measured values"): lighting 13.05 of 21.68 ms GPU sum
  (60 %).

What the numbers say:
1. The frame is GPU bound on both machines, and the lighting pass is half to two thirds of it. The biggest frame-time
   item is still in [perf.md](perf.md) "Ranked list": L1 (distance budgets) and H1 (half-resolution lighting).
2. CPU work per frame is small offline. The siege matrix's simulation p99 (5.6 ms here) is the one CPU item worth a
   look: casts, spread and the island search in the same frames.
3. The open-world server has tick spikes (above): the one measured CPU hot spot that players would feel as
   corrections and late events. It comes first among the performance items.
4. The server is cheap at 2-4 players in one region. The code review found O(P^2) paths (below) that grow with the 5v5 design case
   and the castle event; item P3 measures them at 10 players before any change.

## Plan

Ordered by value for future work, then by risk. "h" is agent-hours (estimate). R = refactor, P = performance,
D = documents.

| # | Item | Files | Gain | Risk | h |
|---|---|---|---|---|---|
| P0 | World-server tick spikes: a per-phase split of slow ticks (zones, streaming, mirror, checks, sends) in the `Ticks:` output, G27's command run with the bots out of process (or `vortex_bot`) to remove the rig's share, then the fix the split points at | `engine/src/net/internal/Server*.cpp`, `engine/tools/server/main.cpp` | p99 under 16 ms and ticks over budget toward 0 (m after) | low (a new log line; no judged line changes) | 3 + fix |
| P0.1 | Done 2026-12-07: the phase split (`Ticks: slow tick ...`, `Ticks: phases ...`), an ended zone's simulation freed on its own thread, the `vortex_server` loop after a session's end | as P0 | G27's command: worst tick 648-846 ms -> 137 ms, worst zones phase 640 -> 21 ms; p99 and ticks over 16.7 ms unchanged (m, this PC, one run each) | low | done |
| P0.2 | Streaming spikes: G27's command with the bots out of process (`vortex_bot`) and on Linux (the live server's system) before any fix; then a cap or one shared job pool if they hold there | `engine/src/sim`, `engine/src/physics/internal/Terrain.cpp` | p99 under 16 ms (m after) | medium | 3 |
| D1 | Done 2026-12-07: ROADMAP 992 -> 398 lines, the Now log in `history/roadmap/now-log-2026-12-07.md`. Was: ROADMAP "Now" (about 610 lines of stage reports) to `history/roadmap/`, one line per open item; built items leave "Later" | `engine/docs/ROADMAP.md`, `history/roadmap/` | ROADMAP 987 -> about 350 lines | low (doc-check) | 2 |
| D2 | Done 2026-12-07: CLAUDE.md section 5 to one or two lines per contract with its tests, the full text verbatim in `notes/contracts.md`; the gate table's "Must" shortened, the full text in the game's `docs/verify.md` "Gate pass criteria"; the old file and a rule mapping in the game's `docs/history/claude-md/` (`CLAUDE-2026-12-07.md`, `rule-mapping-2026-12-07.md`) | `CLAUDE.md`, `docs/verify.md`, `notes/contracts.md` | CLAUDE.md 525 -> 267 lines, 57 886 -> 24 702 bytes (58 -> 25 KB) read at every session start (m) | medium: every test name cited stays in a checked document (`TEST_DOCS`); doc-check PASS | done |
| R1 | Done 2026-12-07: `main.cpp` 4256 -> 4068 lines (-188), `Session.cpp` 2066 -> 1883 (-183), 371 lines out of the two files (577 removed, 223 added in the old files; the new files hold 572 lines); `SessionOver()`, `m_Scale` and the copies of the film camera, latch, leap aim, pause menu, cursor and Escape, spell hand, spell panel, spell FX, use prompt, HUD frame, land bake and offline-only flags gone; where the copies differed each caller passes its value; `tools/verify.sh quick` PASS. Was: shared helpers for the copies in `main.cpp` and `Session.cpp` (camera rig, input to `sim::PlayerInput`, pause menu, spell input and spell panel, use prompt, HUD frame, land bake, flag table) | `src/` new `GameCamera`, `GameInput`, `GameHud`, `PauseController`, `UsePrompt`, `WorldSetup` | about 300 duplicated lines gone; session and offline features stay in step | low: no judged log line moves | done |
| R2 | Done 2026-12-07: `main.cpp` 4068 -> 658 lines (the flags and `main()`, 513 -> 120 lines), `Session.cpp` 1883 -> 475 (connect, `PlaySession`); new `ShredborneGame.h` 731, `ShredborneGame.cpp` 521 (the frame; `OnUpdate` 297 -> 170 lines: `UpdateHeadlessScripts`, `UpdateCharacters`, `HandleClick`), `ShredborneScripts.cpp` 407, `ShredborneCharacters.cpp` 395, `ShredborneSpells.cpp` 166, `ShredborneHud.cpp` 305, `ShredborneEditor.cpp` 105, `ShredborneBuild.cpp` 403, `ShredborneBlasts.cpp` 475, `ShredborneHold.cpp` 260, `OfflineWorld.h` 37 / `.cpp` 206 (the start-up terrain), `SessionGame.h` 289, `SessionGame.cpp` 542 (`OnUpdate` 234 lines, unchanged), `SessionHud.cpp` 315, `SessionPlayers.cpp` 292, `SessionControls.cpp` 178; `SessionGame` left the anonymous namespace; rebuild after touching one game file (`tools/build.sh`, about 5 s of it configure, the Windows PC): `main.cpp` 29 s and `Session.cpp` 19-20 s before, one new `.cpp` 14-16 s after (`ShredborneGame.h` 22 s, `SessionGame.h` 17 s); `tools/verify.sh quick` and G15 PASS. Was: split `ShredborneGame` (3430 lines in `main.cpp`) and `SessionGame` (1560 lines) into a class header and out-of-line files by responsibility (HUD, scripts, build, destruction, hold, editor; session net, HUD, players, connect) | `src/` | no file over about 750 lines; `main()` and `OnUpdate` under 300 lines | low (`CMakeLists.txt` globs `src/*.cpp`); the shutdown log order stays | done |
| R3 | Done 2026-12-07: `Peer::id`; a slot index (`slotPeer`, `joinedSlots`: set at the join, cleared where a peer leaves the map) behind `PlayerPeer` / `PeerOfSlot` / `JoinedPeer` replaces 25 scans of `peers` for a slot or for a peer's own id; `PlayersBySlot` walks the index (no map walk, no sort) and `ForEachPlayerBySlot` serves the read-only callers without a list (`HoldEnvFor` in the `StepHolds` loop, the views, targets, roster); `MarkRejected` (8 copies), `StartNewLife` (3), `GroundFeet` (3), `BoxLoaded` (3), `NewZone` (2). No order changed (the index is in slot order, as the sort was; send loops still walk `peers`). `CastGate`, `SendTo` and `ForEachZone` were left out: their copies differ in counters, order and bodies. Server*.cpp + ServerImpl.cppm 7152 -> 7144 lines (265 removed, 257 added: the helpers are documented). Ticks (the Windows PC, in-process bots; P3's commands, before -> after): fight10 0.67-0.68 -> 0.68 ms a tick on average, p99 under 4 -> under 4.25 ms, at most 13.0-13.6 -> 9.3 ms, players 9.0 -> 9.4 s, casts 3.0 -> 3.0 s, snapshots 0.3 -> 0.28 s; world castle drill 0.20-0.22 -> 0.21 ms, p99 under 2.0-2.5 -> under 2.5-2.75 ms, at most 22.6-38.0 -> 37.9-44.6 ms (6 ticks over 16.7 ms): no measurable change (at 10 players the scans were not the cost). Was: a slot-to-peer index, `Peer::id`, one players-by-slot list per tick, and small helpers | `engine/src/net/internal/Server*.cpp`, `ServerImpl.cppm` | done | medium: map order decides send order and slots; kept | done |
| P1 | Deferred by P3 (2026-12-07): at 10 players snapshots are 1.5 % of the server's tick time and a join tick takes at most 3.5 ms, so the index and per-zone records save little. The measured targets instead, in order: the castle reset runs in one tick (16-21 ms in the `fight` phase: spread its chunks over ticks) - done 2026-12-07 (castle-siege.md "Time limits and the reset"; the Windows PC, the castle drill: the one-tick reset took 22.1 ms, of which planning the fort again for the compass 8.9 ms, generating 29 chunks 7.8 ms, the bodies 4.3 ms; now the compass keeps its plan and at most 4 chunks are made again a tick: 30-31 chunks over 9 ticks, at most 3.2-5.1 ms a tick, 13.5-24.4 ms in all; the largest `fight` phase of the run 22.16 -> 3.17-10.57 ms (the second run loaded: 16 ticks over 16.7 ms, all streaming or zones), the reset no longer among the ticks over 16.7 ms; `EventZone.TheResetIsSpreadOverTicksAndEveryChunkComesBack`); still open: the `players` phase at 10 players (0.30 ms a tick, 44 % of the tick time); `RefreshHashes` on the world server (the `hashes` phase, 2.4-2.7 s over 47 000 ticks, at most 4.3 ms). Was: a NetId-to-entity index per zone (today `EntityOf` scans the registry: a join's baseline is O(N^2)); `ZoneAudience` once per zone and tick; snapshot records per zone, not per pair | `ServerEntities.cpp`, `ServerZones.cpp`, `ServerPeers.cpp` | join and snapshot cost; measured by P3 | medium (snapshot bytes must stay equal: per zone, not global) | 3 |
| P3 | Done 2026-12-07 (the Windows PC, in-process bots, two runs each; ROADMAP "Performance and measured values"). `fight10.session --clients 10 --fight --ticks 30000` with G22's loss: 0.67-0.68 ms a tick on average, p99 under 4 ms, at most 13.0-13.6 ms, 0 ticks over 16.7 ms; phases of the 20 s: players 9.0 s, streaming 3.6-3.8 s, casts 3.0 s, physics 1.7 s, flush 1.4 s, hashes 0.8 s, snapshots 0.3 s. The 10 bots took 17 minutes to load their worlds before the round (ticks 6-306): a bot cost, not a server one. `world.session --land assets/world --clients 2 --client-window 48 --castle-drill --castle-reset-seconds 10`: 0.20-0.22 ms on average, p99 under 2.0-2.5 ms, at most 22.6-38.0 ms, 4-5 ticks over 16.7 ms: the event zone made (zones 13-15 ms), the reset (fight 16-21 ms) and streaming (20-38 ms, P0.2). Run the same commands again after R3 | `engine/tools/server` runs | the numbers that decide P1 | none | 1 |
| R4 | Done 2026-12-07: `internal/Codec.cppm` (an internal partition, 151 lines: `Write` / `Read` message frame, `WriteList` / `ReadList` / `ReadItems` with a `ListLimit` per list, one `Finite`, the shared ivec3, size, vec3 and velocity fields); Messages.cpp 1162 -> 1017 and Wire.cpp 979 -> 939 lines (2141 -> 1956, 2107 with the partition); no byte or refusal rule changed (net tests, G22). Was: Messages: a `Write(MessageType, body)` / `Read(bytes, type, body)` pair and counted-list helpers for about 70 encoders and decoders; one `Finite` | `engine/src/net/internal/Messages.cpp`, `Wire.cpp` | about 250 lines gone; a new message costs a body only | low: `Wire.*` round trips pin the bytes | done |
| R5 | Done 2026-12-07: `CastSpell` is a driver over one `castplan::CastPlanner` (`internal/CastPlan.cppm`, an internal partition, 497 lines: the context, the shared helpers' declarations, `CylinderShape` / `CapsuleShape`, `PlumeCellSet` / `ColumnSet`) in steps (`Prepare`, `Plan`, `Flight`, `GuardSpawns`, `CheckCaps`, `ChargeMana`, `Apply`); `Plan` hands each spell to its planner. `Cast.cpp` 3013 -> 571 lines (the public functions, the driver, the steps, the shared prologues `AimFace`, `PierceAt`, `BoreParams`, `RunPlume`, `RunFlow`, `GuardCells`, `GuardPool`, `NewOwner`, `ZoneFrom` / `ZoneOf`); `CastFlow.cpp` 263 (Molten Pour, Pitchfall, Rune Trap, Meteor Leap), `CastPlume.cpp` 246 (Rising Spire, Updraft, Wildfire, Permafrost Climb), `CastBore.cpp` 195 (Rebar Lance, Shatter Spike, Meltdown Beam, Dash), `CastBurst.cpp` 294 (Barricade Wave, Punch, Flash Freeze, Firestorm Sweep), `CastDrawn.cpp` 163 (Lines and Rise's stairs and bridge), `CastApply.cpp` 210, `CastHelpers.cpp` 605 (geometry and hit tests), `CastScheduled.cpp` 412 (`RunScheduled`, `CastWorkOf`, runes, spawn areas). The spawn guard is one loop over the planned boxes in the old order. 3456 lines in all (the module headers and the planner's declarations: no lines saved). Ops, their order and every counter as before: `CastGolden.EveryOpOfEverySpellIsAsBefore` gives the hash recorded before the split. Kept as they were: Rebar Lance adds its bores' counters (`+=`, two sockets) where Shatter Spike and Meltdown Beam set them; Punch's fist skips only the caster and its team (`t.team == cast.team`), not `Hostile`'s no-team players and party members (a suspected difference, not changed; since 2026-12-09 the fist uses `Hostile`, fight.md "Open-world PvP") | `engine/src/sim/internal/Cast*.cpp`, `CastPlan.cppm` | a new spell is one planner | low: the golden op stream pins it | done |
| P2 | Done 2026-12-07 (the Windows PC, G23's command, median of 3 runs each, `Magic:` lines): box bitsets (`internal/CellSet.cppm`, a bit per cell of a box given up front, an ordered set for any cell outside it) in place of the `std::set` dedupe of `BarricadeFill`, `ShatterFlood`, the drawn columns, Rise's stairs and bridge, Rising Spire, Wildfire, Permafrost Climb and Firestorm's columns; `ContactChangedBy` sorts a vector in (z, y, x) order. Barricade Wave 0.942 -> 0.337 ms, Firestorm Sweep 0.682 -> 0.428, Rising Spire 0.299 -> 0.213, Rise stairs 0.180 -> 0.108, Rise bridge 0.136 -> 0.080, Wildfire 0.078 -> 0.064; the other spells within the runs' spread (about 20 %); the 16 casts' sum 4.16 -> 3.27 ms. The last-chunk memo in `VoxelCache::Get` gave no measurable gain (sum 4.42 ms alone, the flow spells slower within the spread) and was reverted. Rebar Lance's peg set (two sockets) stays a `std::set`. | `engine/src/sim/internal/Propagate.cpp`, `Cast.cpp`, `CellSet.cppm` | cast ms, as measured | low: the ops are unchanged, `CastGolden.EveryOpOfEverySpellIsAsBefore` pins every op of every spell | done |
| R6 | Done 2026-12-07: `Mix64` and `HashStream` (vortex.core) (Put, PutFloat) replace 4 copies of `Mix` and 4 hash-stream lambdas; `math::ValueNoise2` (a lattice template and a seeded `Hash3` form) replaces the noise of `Land.cpp`, `LandStarter.cpp` and `LandGenerator.cpp`; `math::FloorDiv` 64-bit and `CeilDiv` (32 and 64-bit) replace 7 local copies (Generator, LandGenerator, Land, StructureBench, World, the 2 `cellOf` lambdas); `voxel::MetresToQ` serves `Goblins.cpp` and `Mechanism.cpp`; the internal partition `voxel/internal/FortRecords.cppm` (97 lines: box, beam, cone and gable records, the bounds rule) serves `Fort.cpp` and `LandStructures.cpp`. Fort.cpp 2861 -> 2773 lines, LandStructures.cpp 2919 -> 2865; the 9 voxel files 13 166 -> 12 971 (13 068 with the partition); in all 345 lines removed and 302 added (net -43: the shared helpers are documented). Kept, because their arithmetic differs: `Cast.cpp`'s `ToQ` (R5's file), `Player.cpp`'s quantisers (int64 and clamping), `Rope.cpp`'s `Quantised` (a dvec3), `NearLandStructure`'s float floor, the 3D lattice of `Generator.cpp`, `HashMix64` (another combine). Every golden hash equal; `tools/verify.sh quick` PASS. Was: Voxel: one `Mix` / `HashStream`, one `ValueNoise2`, `math::FloorDiv` 64-bit and `CeilDiv`, `voxel::MetresToQ`, a shared `FortRecord` builder (box, beam, roof, gable) used by `Fort.cpp` and `LandStructures.cpp` | `engine/src/voxel/internal/*`, `math/Util.cppm` | about 250 lines gone | medium: every golden hash must stay equal (the golden tests run in G2) | done |
| R7 | Done 2026-12-07: `PlanFort` is `FortPlanner` (22 steps run in order by `Plan`; the old lambdas are member helpers, the locals that later sections read are members) and `StampFort` is `FortStamper` (one step per shape), both in the internal partition `FortPlanner.cppm` (279 lines); Fort.cpp 2773 -> 365 lines, with FortPlanSite.cpp 330, FortPlanGates.cpp 384, FortPlanRooms.cpp 416, FortPlanInteriors.cpp 519, FortStamp.cpp 378, FortStampBuildings.cpp 455 (3126 in all). LandStructures.cpp 2865 -> 799 lines (the planner), with the partition `LandBuilder.cppm` 611 (the rules, the ring, `Builder`), LandStructuresWayside.cpp 557, LandStructuresVillage.cpp 712, LandStructuresDungeon.cpp 146, LandStructuresIndex.cpp 173 (2998 in all). No file over 800 lines; every statement in its old order (every golden hash equal); `tools/verify.sh quick` PASS. Was: Voxel: `PlanFort` (about 1750 lines) and `StampFort` into step functions on a `FortPlanner`; `LandStructures.cpp` split by kind | `Fort*.cpp`, `LandStructures*.cpp` | files under about 800 lines | low if R6's goldens hold | done |
| D3 | Done 2026-12-07: 752 design lines moved verbatim to `history/` (castle-siege 392, castle-interiors 125, fog 54, land 53, mechanisms 71, shred 46, magic 11) and about 260 lines of "As built" text written into the current sections; the 8 documents 9257 -> 8769 lines (castle-siege 1162 -> 898, castle-interiors 826 -> 771, land 820 -> 780, mechanisms 1497 -> 1447, magic 2069 -> 2063, shred 1442 -> 1408, spread 889 -> 889, fog 552 -> 513). Spread had nothing to move (its S1 as-built was in history already). 10 finished packs (8974 lines: nat-r0, nat-r1, wp-4 to wp-7, mag-1, fog-1, spread-s1, map-1) to `history/llm/`; `llm/` 14 972 -> 6002 lines. Kept: wp-8 (not measured), mech-1 (open cards), mag-2, si-2, wg-w1, area-1 to area-3 (not built). Less than the target, because the rest of the text is design of stages not built. The 9 castle-siege "... as built" headings got an anchor-table row; land's "Hollowkeep's greybox" stays with a short current body. Was: Design documents: as-built, review and plan text to `history/` verbatim, with the differences first written into the current text (castle-siege, castle-interiors, land, mechanisms, magic, shred, spread, fog); the finished `llm/` packs to `history/llm/` | `engine/docs/design/`, `engine/docs/llm/` | about 1500 design lines and 11 000 pack lines out of the current set | medium: code quotes about 250 headings; a moved cited heading gets an anchor-table row | done |
| R8 | Done 2026-12-07 (layout: "R8: the parts of the server's state" below): 56 fields of `Server::Impl` into five parts held by value, the member functions unchanged and their accesses rewritten (`peerTable` 3 fields, `eventLog` 6, `zoneSet` 16, `fight` 10, `castleEvent` 10 with its `run` of 12); `FinishCastleReset` resets the run with one `CastleEvent::ResetRun` (27 -> 13 lines); the fight and castle parts are exported (`ServerParts.cppm`, 118 lines) and tested alone (`ServerParts.*`, 2 tests; `sim::CastleEventState` got a defaulted `==`). `ServerImpl.cppm` 1104 -> 1071 lines, `ServerCastleWorld.cpp` 586 -> 572, Server*.cpp + ServerImpl.cppm + ServerParts.cppm 7242 -> 7313 (641 lines removed, 713 added in `src/net`: the part structs are documented). No wire byte, order or log line changed: G22, G26, G27 and the castle drill pass as before, G26 and G27 with the same server hashes. Was: `Server::Impl` (about 150 fields) into parts (peer table, event log, zone set, fight state, castle event); `ResetCastle` becomes one reset of its part | `ServerImpl.cppm` | the castle reset cannot miss a field; parts can be tested alone | high: `CastleScope` swaps state by scope; NetId counters pass between zones | done |
| P4 | L1 done 2026-12-07 (the Windows test PC's GPU "Intel(R) Graphics", not the UHD 620; G21's cameras, median of 3 runs each; ROADMAP "Performance and measured values"): far lighting 1.14 -> 0.55 ms, near 1.77 -> 1.71, gbuffer and composite unchanged; the settings `farPeriodDistance`, `detailDistance`, `shadowCasterBudget`, `subPixelCulling` (`--no-distance-budgets` is the look before; lod.md "Distance budgets"). The owner reviews the look and measures the UHD 620. H1 (half-resolution lighting) is next and needs its design note | renderer, shaders | lighting -2 ms (L1) and about 4 ms (H1) on the UHD 620 (perf.md, e) | look changes: the owner reviews screenshots | per perf.md |

Small removals that go with R1 / R2: `SessionGame::SessionOver()` and `SessionGame::m_Scale` (unused; removed in R1), and the
retired `--token` once no document names it.

## R8: the parts of the server's state

`Server::Impl` holds its state in five parts, each a plain struct held by value. The member functions stay on
`Server::Impl` and reach a field through its part (`fight.round`, `castleEvent.run.state`). No function, order, counter,
wire byte or log line changes.

| Part | Impl member | Type and file | Fields |
|---|---|---|---|
| Peer table | `peerTable` | `detail::PeerTable`, `internal/ServerImpl.cppm` | `peers`, the slot index `slotPeer` and `joinedSlots` (3) |
| Event log | `eventLog` | `detail::EventLog`, `internal/ServerImpl.cppm` | `backlog`, `backlogFirst`, `lastOpSeq`, `backlogBytes`, `modified`, `recentChanged` (6) |
| Zone set | `zoneSet` | `detail::ZoneSet`, `internal/ServerImpl.cppm` | the zones and `retiring`, the zone id, NetId and magic zone id counters, `zoneConfig`, `generator`, the edit store and its bytes and flag, the spawn zone and its target, `zoneStats`, `refusedGroups`, the leash's plan flag and ticks (16) |
| Fight state | `fight` | `parts::FightState`, `ServerParts.cppm` | `fighters`, `round`, `teamSpawnCount`, `crowns`, `towerOps`, `rosterChanged`, `felled`, `sessionOver`, `endNow`, `loggedPhase` (10) |
| Castle event | `castleEvent` | `parts::CastleEvent`, `ServerParts.cppm` | `plan`, `run` (`parts::CastleEventRun`: the event state, tickets, the dead and spawn choices by slot, the view and the view sent, the hold side, escaped, winner side, sides kept, members, marks sent: 12), `joins`, `compass` and its 3 timings, `opCaster`, `world` (`parts::CastleWorld`), `scope` (10; 21 fields of `Server::Impl` before) |

Rules of the layout:

- The zone set is the first of the parts in `Server::Impl` (after the settings, the transport and the region): every
  other part is destroyed before the zones and their simulations, as before (`retiring` still waits for every free
  before `zones` goes).
- `Server::Impl::zone`, the current zone, stays on `Server::Impl`: `ZoneScope` and `CastleScope` move it, and
  `SwitchZone` hands the NetId and magic zone id counters between the current zone and the zone set, as before.
- `CastleScope` swaps only `tmpl` and sets `castleEvent.scope`; no field moved into or out of what it swaps.
- `parts::CastleEventRun` is what one run of the event sets and the reset in place sets back:
  `FinishCastleReset` calls `CastleEvent::ResetRun` (the run to its default, new compass marks on the kept plan). A new
  field of the run is reset with the others. The joins (side ids), the plan, the compass's plan and the world part
  outlive a run. The round and its logged phase are the fight part's, reset beside it.
- The fight part and the castle part need no peer, zone or transport: they are exported (`vortex.net:server_parts`,
  namespace `net::parts`) so a test makes one alone (`ServerParts.*`). The other three hold internal types (`Peer`,
  `Zone`, `LoggedEvent`) and stay in the internal partition.
- Left on `Server::Impl`: the settings, transport, region, template, credits, stats, casts, magic, parties, goblins,
  village, holds, lights and the per-tick counters.

## Order

1. D1, D2 (docs that every session reads), with P0's split and P3 (numbers only).
2. R1, then R2 (the game layer most features touch).
3. R3 + P1, R4 (server and wire helpers).
4. R5 + P2 (spells), R6 + R7 (structures).
5. D3, then R8 and P4 when the owner chooses.

About 50 agent-hours in all without P4. Each step records its measured gain (or "no change") in ROADMAP
"Performance and measured values" and updates its row here.

## Stages

| Step | State |
|---|---|
| D1, D2, D3 | D1, D2 and D3 done (2026-12-07) |
| R1-R8 | R1-R8 done (2026-12-07) |
| P0-P4 | P0.1, P2, P3 and P4 (L1) done (2026-12-07); P1 deferred by P3, its first measured target (the castle reset) done 2026-12-07; P0.2 and P4 H1 planned |
