# VORTEX roadmap

[[../../00 Docs Map|Docs map]] · [[README|docs index]] · [[ARCHITECTURE|VORTEX architecture]]

What to build next, what exists today, what it costs, and what the owner decided. It is the one home of the
milestone state, the work queue, the test count and the measured reference values. Per-stage state lives in each
design document's "Stages" table; [ARCHITECTURE.md](ARCHITECTURE.md) says how the pieces fit. History (stage logs,
earlier drafts, the text this page replaced) is in [history/roadmap/](history/roadmap/).

Order of work: the project review's default ([review](../../docs/history/reviews/project-review-2026-11-17.md),
section 4), which the owner did not object to. Under the owner's standing rules (auto-continue in this order, settle
design questions ourselves, fun with few bugs first) the next item starts when the one before it is verified and
committed. Effort is in work days, all estimates (e); calendar time has run about 6-7x faster.

## Now

One line per item that is open or not reviewed, newest first. Each line names its state and where the design keeps
the detail. "Owner check N" is in the game's [owner checks](../../docs/owner-checks.md). The dated reports that
these lines replace (built 2026-11-19 to 2026-12-05) are in
[history/roadmap/now-log-2026-12-07.md](history/roadmap/now-log-2026-12-07.md). Not run on most of them:
`verify.sh full --ci` and the soak ("Next", "Open and partly built" item 7).

- **Playtest sound and light (2026-12-05):** built, not reviewed. Open: the owner's ear check of the cast calls and a
  windowed look at the ghosting. [design/audio.md](design/audio.md) "Cast calls", [design/perf.md](design/perf.md)
  "Lighting history".
- **Playtest fixes (2026-12-05), the zone leash and the remote charge rune:** built, not reviewed; owner check 45.
  [design/open-world.md](design/open-world.md) "Zones".
- **[castle-8] the castle event on the world server:** built in part, not reviewed. Open: the dome shell, the banner
  poles, the HUD line at the crossing, charges for members. [design/castle-siege.md](design/castle-siege.md#stages).
- **Magic rules of 2026-12-04 (charged casts, enemies stop spells, larger areas):** built, not reviewed. Open: a
  rewind of the targets for late inputs, the charge pictures. [design/magic.md](design/magic.md) "Charged casts".
- **[fog-1] fog stage 1:** built, not reviewed; owner check 42. Open: the UHD 620 measurement, the Thermal smoke and
  steam, the SIMD16 check. [design/fog.md](design/fog.md#stages).
- **[map-1] the map:** built, not reviewed; owner check 43. [map-2] waits for a server-held profile.
  [design/map.md](design/map.md#stages).
- **Casting looks:** built, not reviewed; owner check 44. [design/fx-budget.md](design/fx-budget.md) "Casting looks".
- **G27's east walker and prediction errors:** fixed, not reviewed. Open: a replay's first step after a restore can
  differ from the server's step; a fix bumps `sim::kPlayerRuleRevision`. [design/open-world.md](design/open-world.md)
  "Zones" (Transfer), [design/land.md](design/land.md) "Trees".
- **Film mode:** built, not reviewed; owner check 41.
- **The combat feel (damage edge, hit and kill markers, impact spread, the mumble):** built, not reviewed; the look
  and the sounds are the owner's. [design/fx-budget.md](design/fx-budget.md) "Combat feel".
- **[room-1]..[room-9] castle interiors:** built, not reviewed; [room-10] (measure and tune) open.
  [design/castle-interiors.md](design/castle-interiors.md#stages).
- **[castle-1]..[castle-3] Hollowkeep v2:** built, not reviewed. [castle-4]..[castle-7]: built in part (see "Later").
  [design/castle-siege.md](design/castle-siege.md#stages).
- **[world-1]..[world-4] the world mode (no token, one moving zone, sim zones, merge and split, parties):** built,
  not reviewed; owner checks 35-37. [design/open-world.md](design/open-world.md#stages).
- **The drag:** built, not reviewed; the windowed feel is the owner's. [design/mechanisms.md](design/mechanisms.md)
  "The drag".
- **[town-1]..[town-9] settlements and the village ring:** built, not reviewed. Open: the game side (the sandbox out
  of the village, the windowed start on the plaza, scene lights from the plans); the mill.
  [design/settlements.md](design/settlements.md#stages).
- **[chr-1]..[chr-4] characters, villagers and goblins:** built, not reviewed; owner check 40.
  [design/characters.md](design/characters.md#stages).
- **Magic tuning of 2026-12-01 (regulation, fall damage, stronger bar spells, metal builds, the spell bar):** built,
  not reviewed; owner check 38. [design/magic.md](design/magic.md) "The owner's revision".
- **[land-7a] and [land-7c] the starter fill and the goblin dungeon:** built, not reviewed.
  [design/land.md](design/land.md#stages).
- **Structure bench and wayside structures:** built, not reviewed. [design/land.md](design/land.md) "Structure
  bench", "Wayside structures".
- **Status HUD and Firestorm Sweep's rework:** built, not reviewed; owner check 34.
- **Two session fixes of 2026-11-27 (a warmup joiner's first spawn, the headless drain):** built, not reviewed.
- **Siege at Hollowkeep:** built, not reviewed; owner check 33. [design/fight.md](design/fight.md) "Siege".
- **[spread-S1] fire offline:** built, not reviewed; owner check 32. [design/spread.md](design/spread.md) "Stages" S1.
- **[mag-1], [mag-3], [mag-4], [mag-5], [mag-7], [mag-8] spells in sim, mana and gestures:** built, not reviewed;
  owner check 31. Open from [mag-3]: the net test of a walk on an ice film. [design/magic.md](design/magic.md#stages).
- **[audio-1] audio first pass:** built, not reviewed; owner check 30. Open: new takes for 21 rewritten prompts (the
  game's `docs/product/sound-list.md` section 3.1). [design/audio.md](design/audio.md#stages).
- **[wp-7] M2a "first fight":** built and reviewed. Open: owner checks 21 and 22 (a windowed round, the taste check).
- **[wp-6] rules seam and net split:** built, not reviewed; owner check 20.
- **[wp-5] visible play boundary:** built, not reviewed; owner check 15.
- **[wp-4] frame-rate block A and settings:** built, not reviewed; owner checks 18 and 19.
- **[nat-R1] rendezvous and punch-through:** built, not reviewed. Open: the owner deploys the Worker and plays one
  internet session (owner check 17). [design/rendezvous.md](design/rendezvous.md#stages).
- **[nat-R0] NAT probe and pair test:** built; waits for the owner's pair results (owner check 16), which decide
  [nat-R2].
- **M1 acceptance:** the owner's windowed LAN run on stage 8's commits or a later pair
  ([two-PC guide](../../docs/two-pc-test-windows.md) section 6.5).

## Next

### Cleanup and optimization tour (planned 2026-12-07)

Approved by the owner on 2026-12-07, started with P0 and D1: [design/cleanup.md](design/cleanup.md) "Plan" (documents D1-D3, refactors R1-R8, measured
performance items P0-P4; about 50 agent-hours without P4). Behaviour-preserving steps first, one branch each.

### Open and partly built (state of 2026-11-30)

1. **Fire in sessions.** [spread-S1] runs offline only; [spread-S2] (fire as an operation stream) and [spread-S3]
   (collapse from fire) are designed, not built. Until then a session has no fire spread and no Kindle key (G).
2. **Online gaps found by the offline-online audit (2026-11-27).** Not built: game sounds in the session client
   (`GameAudio` is not in `src/Session.cpp`); ropes and the playground castle's log trap on the server; the F3 overlay
   in sessions; the spell name and the refusal note in the session's spell panel; the client's own projectile drawn
   at the Spell edge (today it waits one round trip for `CastFx`); the Hollowkeep template in `land.session`.
3. **A session to explore the map.** The whole map (3.2 x 2.4 km, 800 x 600 chunks) is larger than
   `sim::kMaxRegionChunks` (512). A 1 km square loaded in 76 s (m) and overflowed the server's chunk store (58 140
   dense chunks against about 58 000 slots, `sim::kMaxRegionStoreSlots`). An 800 m square is the next test; it was
   stopped before it ended. Recommended: an `explore.session` of about 800 m around the village, Hollowkeep and the
   cave, sandbox mode.
4. **Builds for older CPUs.** An AVX-only CPU (Intel Xeon E5-2670 v2) cannot run any build: the start-up check exits
   4. A test build with Jolt's `USE_AVX2`, `USE_FMADD`, `USE_LZCNT` and `USE_TZCNT` off ran on that CPU (2026-11-27);
   it needs a preset, the configure check and `CpuCheck.c` made to follow the flags, and a check that its physics
   agrees with the AVX2 builds in a session.
5. **`Land.BakeGoldenHash` fails on Linux.** Its synthetic island uses `sin`, `cos` and `atan2`, which differ
   between C libraries; the real map bakes the same on both since the `PlaceSite` clamp fix. A libm-free test island
   changes `kLandBakeGoldenHash` and so the build hash: do it with the next protocol change.
6. **GPU choice.** `graphics::DeviceConfig::preferredGpu` exists but no setting or flag sets it.
7. **Not run on `llm-tasks`:** `verify.sh full --ci` and the soak since [mag-3]; the `-Werror` ci build after the
   structures merge; reviews of every stage marked "built, not reviewed" in "Now"; owner checks 30-34 (windowed).

The older work queue (its full text and the placement reasoning) is in
[history/roadmap/now-log-2026-12-07.md](history/roadmap/now-log-2026-12-07.md). Its open items, in this order:

1. **[wp-8] Fight measurement + fx-budget 1-2 + 10 clients:** built ([llm/wp-8.md](llm/wp-8.md) cards 1-7), not
   measured or tested yet. [design/fx-budget.md](design/fx-budget.md#stages) 1-2.
2. **[mech-1] Door and gate:** offline and session parts built ([llm/mech-1.md](llm/mech-1.md) cards 1-11), not
   reviewed. Open at card 11: small corrections at a door and for carrying bots, auto-drops of carrying bots,
   `tools/session-check.sh` with two bodies still moving at its end; owner check 25.
   [design/mechanisms.md](design/mechanisms.md#stages) row 1.
3. **[mag-2] First playable spells:** designed. [design/magic.md](design/magic.md#stages). 6-9 d (e).
4. **[si-2] Impacts with crush damage:** designed. [design/shred.md](design/shred.md) "SI-2 - impacts (inertial
   contact)". 7-11 d (e).
5. **[wg-W1] Stamped village:** designed. [design/worldgen.md](design/worldgen.md) "W1: a stamped village,
   offline". About 1.5 weeks (e).

**Side task, any time:** Windows reproducibility. The owner's report (toolchain, shell, `git status` / `git diff`,
golden-test output; about 30 owner-minutes), a `windows-clang64` preset, `.gitattributes`, a one-page build guide.
0.5-1 d (e). [Review](../../docs/history/reviews/project-review-2026-11-17.md) "Side task".

## Later

In rough order:
- The rest of magic ([design/magic.md](design/magic.md), "Stages"; it follows [mag-2] and [si-2], not W1): [mag-6]
  presentation and tuning. None needs spread S4.
- Hollowkeep v2 and its siege event ([design/castle-siege.md](design/castle-siege.md), designed 2026-12-01, the
  owner's request): [castle-1]..[castle-4] (the twin-crag site, the gate sequence, weak spots and the secret tunnel,
  the siege simulation with gate G29) need no protocol change ([castle-4] built in part on 2026-12-02: the walk, the pilots and `--siege-sim` work; no route reaches the sanctum unopposed yet, so G29 waits; castle-siege.md "The siege simulation as built"); [castle-5] interactions (built in part on 2026-12-02: 5 door leaves, 3 bars with the Locked rule, 48 prop spots, tunnel torches), [castle-6] the event rules
  on the fixed session (the hall claim, spawn points inside and round the castle, tickets; protocol 25; built in part on 2026-12-02;
  the open parts built on 2026-12-04 with protocol 27: the claim and tickets on the wire, the HUD lines, the held castle box,
  attacker sides beyond 2, the spawn choice, the leave rule, Abandoned and escaped defenders; castle-siege.md "The event
  rules as built"; open: Forfeit and G29's opposed runs),
  [castle-7] the siege compass (protocol 25; built in part on 2026-12-02; the wall bays, the through-line test and the
  breach mark for its opener built on 2026-12-04), [castle-8] the walk-in event on the world server (built in part on 2026-12-04, no protocol change: the event zone, the hand-over at the band, rules by zone, the dome guard, the reset in place, `--castle-drill`; the dome shell, the poles and the HUD line are open; castle-siege.md "The event in the open world as built") after [world-2b2]
  and [world-3] are merged, [castle-9] after [mech-2]'s session part, [mech-3] and [mech-5], [castle-10] tuning.
  27-35 d (e) for [castle-4]..[castle-8].
- [si-1] objects break under their own weight and [si-3] re-checks away from casts, after W1 (shred.md SI plan).
- [mech-2]..[mech-4] ropes, siege kit, placement (mechanisms.md; the offline part of [mech-2] is built: load ropes,
  chains, cutting, release with E, drawing, the yard's gallows; its session part is not); [spread-S2]..[spread-S6] fire in a session (a
  protocol bump), collapse from fire, liquid, presentation, tuning (spread.md).
- Frame-rate block B: [perf-L1] (= lod.md stage 1 = [vd-4] distance budgets) and [perf-H1] half-resolution lighting
  (perf.md).
- [audio-2]..[audio-4] (audio.md): the fight's sounds in a session, occlusion, spells and the castle.
- [shred-2] / [shred-3] crumble profiles and fracture (shred.md); M2b's characters and training dummy; [net-9] the on-demand server world and
  1 km zones (behind M2, owner decision of 2026-11-11); [vd-5] exact visibility flood (memory); M6 ([vd-6] / [vd-7]
  LOD levels and presets, Windows and CI); M7.

Engine backlog (no order):
- **Scene:** emitter component, transform hierarchy, contact events per entity, entity save / load, a spatial index
  for `QueryBodies` (it tests every body).
- **Physics guard:** parked objects stay static bodies while the game runs (save and unload them with their chunks
  once entities serialise); a chunk that gains terrain keeps its old collider for the few frames of re-cooking, so a
  body can sink into fresh voxels; characters are held by `sim::StepPlayer`'s `HasCollider` gate, not by the guard,
  and nothing keeps colliders around a character the camera has left; bodies touching a chunk whose faces a brush or
  spell keeps uncovering wait for the stroke to pause.
- **Editor:** undo / redo, a voxel brush for objects, scale gizmo and snapping, file dialog, reusing or freeing
  palettes (every import adds one of 256 GPU materials), entity save / load ("Save world" saves terrain only when
  `EngineConfig::world.saveDirectory` is set; the game sets none), pausing the simulation, picking entities without
  a body, inspector edits of motion type, name and material, a material editor.
- **World:** clip-map LOD cascades ([design/lod.md](design/lod.md)); palette-compressed or brick-sparse chunk payloads
  (chunks are dense, 37 KiB); water beyond the animated sky-reflecting surface (ARCHITECTURE.md 5.7: no refraction,
  flow, terrain reflections, foam or underwater look; water next to a crater stands as a wall; an enclosed water
  surface lit only by local lights still reflects sky colour); transparency; biomes, structures and ore veins, a
  data-driven material and generator description (worldgen.md); background saving and save-format versioning.
- **Rendering:** reflections (metals keep 65 % diffuse instead), volumetric light shafts, bloom, depth of field;
  shadowed, lit particles; multi-bounce diffuse light; upscaling better than bilinear; shader width on Intel
  (`INTEL_DEBUG=fs`: `lighting.frag` about 3400 instructions with 9 spills and `gbuffer_world.frag` compile 8 wide
  only; getting them 16 wide is untried); textured materials.
- **Gameplay foundations:** voxel-part rigs, skeletal animation, IK; impact and break sounds per material (ids
  reserved); input action mapping and rebinding, gamepad navigation, Unicode / TTF text, textured widgets, in-game
  chat; double-precision physics for worlds far from the origin.
- **Tooling:** GCC / MSVC builds (only Clang is tested), CI with tests and a headless validation render,
  image-comparison tests, the CPU reference renderer `tools/cpu_render` (planned, not started).

## Playable today

- **Offline** (`./build/Shredborne`): walk 3.8 m/s, run 7, jump 4.6, first / third person, fly; LMB blasts a 1.2 m
  hole, E drops a crate, Esc opens the pause menu; F1 editor, F3 debug overlay. Terrain, crates and the plaza's
  buildings break; a tower falls on the shot that cuts it free, or when its neck is too thin for its weight. 0.125 m
  voxels, 92 m view radius.
- **Sessions** (`vortex_server` + `Shredborne --connect HOST[:PORT]`; no token since [world-1]): players walk together and see each
  other (gold-torso figures); every hole is the server's, one round trip after the click; crates and large pieces
  are shared server bodies, small rubble is each client's own. Regions: `playground.session` (96 m) and
  `arena250.session` (250 m, bare terrain). Played by the owner over a LAN, Linux host and Windows client, on
  2026-11-17.
- **Fights** ([wp-7]): `duel.session` (2v2 deathmatch, first to 5) and `felling.session` (a tower per team; fell the
  enemy's crown); health, charges, kills, 3 s respawns, one round; teams in blue and red. Offline practice:
  `Shredborne --practice [--bots N] [--mode deathmatch|felling]` against fighting bots. Played headless only (the
  owner's windowed round: owner check 21).

## Not a game yet

One round per session and no matchmaking (M2a); sound is a first pass (no fight sounds in a session, no occlusion,
no music); settings are only render scale, vsync, mouse speed, FOV, the play-bounds curtain and five volumes (no key
rebinding); no character animation (one static figure model). A 5v5 has never run (the most so far: 4 bots and a game client in the soak); the GTX 1650 has
never been measured.

## State

Tests: **1474** in ctest: 1466 GoogleTest cases (7 disabled measurements), `CpuCheck.RefusesAMissingFeature` and the
game's `CpuCheck.GameRefusesAMissingFeature` (CMake scripts), `Tools.LocksAndInstallLive` (`tools/selftest-locks.sh`),
`Tools.DocCheck`, `Tools.DocCheckSelftest`, `Tools.SessionCheckVerdict` and `Tools.VerifyAssertions` (WP2's checks
and their self-tests), `Tools.RendezvousWorker` (the rendezvous Worker under `node --test`, registered when `node` is
found), none needing a GPU (the ENet and relay ones use UDP on 127.0.0.1). The owner's windowed checks and their results: [owner checks](../../docs/owner-checks.md).

| Area | State | Gaps |
|---|---|---|
| Build | Pinned dependencies, Vulkan headers fetched, shaders compiled to SPIR-V at build time; presets dev / debug / release / ci (-Werror on engine and game); `tools/build.sh` under build locks; `VORTEX_GRAPHICS=OFF` builds the GPU-free part without a Vulkan loader; BuildInfo (`Build:` line, `--version`); start-up CPU check (exit 4); live server from `tools/install-live.sh`'s copy. | Only Clang tested; no CI; the Windows CPU-check path unverified. |
| Core | Logging, job system, profiler, input state, RNG, command line. | |
| Game UI | Play mode locks the mouse (pointer lock on Wayland, grab on X11) and looks without a button; Esc pause menu. HUD without ImGui (`vortex.core:hud`, one instanced draw after tone mapping, 5 x 9 bitmap font): crosshair, mode, tool, frame rate, key hints, menu, session panel (`fps / cpu / gpu`). Settings page from the pause menu (`[wp-4]`, `vortex.core:settings`): render scale, vsync, mouse speed, field of view, play bounds (`[wp-5]`), kept in `~/.config/shredborne/settings.txt`. The fight HUD (`[wp-7]`, `src/FightHud.cpp`: health, charges, hit marker, damage flash, kill feed, round banner, Tab scoreboard, death screen). ImGui only for F3 and F1. | Windowed behaviour (the settings page with a real mouse included) confirmed only by the owner; no key rebinding, gamepad, TTF text, chat. |
| Voxel world | Streaming window of sparse 32^3 chunks; generation on workers; edits with material hardness; region files for the offline game and editor (record the voxel size, refuse another). Full-height window -48..128 m that follows x / z; column pass for sky and rock; buried chunks Packed (RLE, no slot); build ceiling at 128 m. | Chunks dense (37 KiB); no background saving. |
| Terrain | Built-in generator (hills, mountains, beaches, sea, caves, trees), `IWorldGenerator` for custom ones; voxel size a world setting, 0.125 m default and the only size the game supports; content and debris thresholds keep their metre size. | Biomes, structures, ore veins (worldgen.md). |
| Ray queries | One traversal for GPU and CPU (`shaders/shared/trace.glsl`), world + objects through a BVH. | |
| Objects | Voxel models shared between instances, collider boxes, mass from material density. | |
| Scene | `vortex.scene`: EnTT entities (transform, voxel body, rigid body, point light, lifetime); destroying one frees its body and chunk slots; GPU-free (`Vortex::Sim`). | Emitter component, transform hierarchy, contact events per entity, spatial index, entity save / load. |
| Destruction | `sim::Blast`: integer carve; islands searched on a cell graph cached per chunk (face flood inside a +-96-voxel flood box), one `Detach` per island of 8+ voxels, one `ClearMask` for smaller ones; a max-flow load check releases what its bonds cannot carry (integer strengths per material); object damage (`Scene::Damage`), impulses. `Engine::PresentBlast`: particles, local rubble, flash. Rubble lifetime by size (15 / 20 / 30 s), caps 192 small, 48 bodies, 600 store slots. | No impact damage (contact events never drained: [si-2]); objects not load-checked ([si-1]); no re-checks away from casts ([si-3]); windowed falls not confirmed by the owner. |
| Import | MagicaVoxel `.vox` read / write, glTF voxelisation. | |
| Physics | Jolt behind an engine interface, fixed step, character moved by `sim::StepPlayer` (restorable for replays); terrain colliders streamed and requested by moving bodies; bodies without a ready (or not yet re-cooked) collider frozen with their velocity; a parked body woken when its edited ground gets a collider. | Guard gaps under Later. |
| Particles | CPU pool with emitters, voxel collision, presets. | Pool of 8192, blended particles sorted every frame, additive ones not; fight cost unmeasured ([wp-8]). |
| Renderer | Ray-marched G-buffer (primary rays end at the edge-fog radius), ray-traced sun shadows, AO, emissive voxel light, point lights, temporal accumulation, fog (presets off / low / medium / high: stage 1 adds the sun lobe, a ground mist and 8 blast-dust puffs in composite, [fog-1]), particles, TAA, tone mapping; headless screenshots; validation-clean on the UHD 620. Present mode FIFO_RELAXED / FIFO / IMMEDIATE by preference, 3 images; per-pass GPU timers with `upload`, the `Perf:` line. | perf.md stages 1-3 built: M0, P1, G1, G2; block B next (L1, H1); P1's windowed result is the owner's; reflections, bloom, shadowed particles. |
| Editor | `vortex.editor` (F1): fly camera, selection with translate / rotate gizmo, inspector, terrain brush, primitives, `.vox` / glTF import, environment / render / profiler / world panels; tool logic unit tested. | Editor list under Later. |
| Simulation | `sim::Simulation`: world, physics, terrain colliders and scene on a numbered fixed tick; `sim::WorldOp` / `ApplyOp`; `sim::Blast`; the rules seam `vortex.sim:rules` (`sim::AimAction`, `sim::ResolveAction`: every cast, server and offline; [wp-6]); no renderer or window. The fight's rules `vortex.sim:combat` ([wp-7]: damage, charges, lives, teams, the round, Felling's tower). | Crush damage waits for [si-2]; spells for [mag-1]. |
| Sessions (M1) | Networking stages 0-8 built, reviewed and committed ([design/networking.md](design/networking.md), "Stages"). `vortex.net` over ENet: server-authoritative terrain operations, predicted movement, replicated bodies with NetIds (2 new per tick, 64 awake, 256 live), joins by chunk sync, a moving 48-chunk client window on every region whose window is not exactly 48 chunks (the playground sees 88 m, [wp-5]), the play bounds drawn as a curtain with an edge hint ([wp-5]), hash and entity checks with repair, server terrain mode; `vortex_server`, `vortex_bot`, `tools/soak.sh`, `tools/session-check.sh`. Owner LAN run 2026-11-17 (stage 7b's commits): "seamless". | M1 acceptance (owner's LAN run on stage 8 or a later pair); the play-bounds curtain's look confirmed only by the owner (owner check 15); 5v5 never run; the arena walker's 1.49 s quiet p99 unexplained; the arena walker's 150 s still stretch in G19 of 2026-11-22 unexplained (trees on its line were only a contributing weakness; the walk line now names the next one's surroundings, and the walker's verdict fails one over 20 s); pacer on a slow lossy link (M6); re-sent chunks for a walker (memory); bodies frozen awake count against the cap; a server body that never sleeps (creeps about 1 mm/s) holds a soak bot's drain open: G17 fails intermittently with `drain did not hold again` (known flake since 2026-11-17, 2 of 5 runs on 2026-11-24; measured values 2026-11-24); Windows build not reproducible. |

## Performance and measured values

UHD 620 laptop (8 threads), 1280x720 output, 768x432 internal, optimised `dev` build (-O2 -g; CPU timings before
2026-11-12 are -O0). GPU rows from 2026-11-12 to 2026-11-22 describe the renderer
before `[wp-4]` (2026-11-23: G1 + G2 took 2.6 ms off the far view, 0.4 ms off the near one). (m) measured, (e) estimate. Where to save frame time: [design/perf.md](design/perf.md).

| Date | Measure | Value | Source |
|---|---|---|---|
| 2026-12-07 | The castle reset in place spread over ticks ([design/cleanup.md](design/cleanup.md) P1; the Windows PC, `world.session --land assets/world --clients 2 --client-window 48 --castle-drill --castle-reset-seconds 10`, in-process bots), before / after | one tick of 22.1 ms (the compass's fort plan 8.9, 29 chunks generated 7.8, the bodies 4.3 ms; P3: 16-21 ms) -> 30-31 chunks over 9 ticks, at most 4 a tick, 3.2-5.1 ms in the worst reset tick, 13.5-24.4 ms in all; the reset is no longer among the ticks over 16.7 ms; the run's worst tick 59.5 -> 42.8 / 71.5 ms (streaming both, P0.2) (m, one run before, two after) | [design/castle-siege.md](design/castle-siege.md) "Time limits and the reset" |
| 2026-12-07 | Server ticks at 10 players and the castle event ([design/cleanup.md](design/cleanup.md) P3; the Windows PC, in-process bots) | `fight10.session` 10 bots fighting, 30 000 ticks: 0.67-0.68 ms on average, p99 under 4 ms, at most 13.6 ms, 0 over 16.7 ms; the players phase 44 % of the tick time, snapshots 1.5 %. The castle drill on `world.session`: 0.20-0.22 ms on average, p99 under 2.5 ms, at most 22.6-38.0 ms, 4-5 ticks over 16.7 ms (the event zone made, the one-tick reset 16-21 ms, streaming) (m, two runs each) | [design/cleanup.md](design/cleanup.md) P3 |
| 2026-12-07 | World server ticks, G27's command (3 in-process bots walk 1.5 km apart; the Windows PC, not the laptop), before / after ending a zone off the tick ([design/cleanup.md](design/cleanup.md) P0.1) | worst tick 846.5, 703.8, 648.6 ms -> 137.0 ms; the zones phase at most 640-695 -> 21 ms; p99 under 13-16 ms both, 141-266 -> 171 ticks over 16.7 ms of about 30 000 (unchanged: streaming spikes, P0.2). Streaming is 79 % of the tick time (32 of 41 s) (m, one run each) | [design/cleanup.md](design/cleanup.md) "Measured" |
| 2026-12-01 | Point lights in the lighting pass, before / after the frustum selection (`graphics::SelectShadowedLights`, cap 32; headless, 1280x720, one run each) | UHD 620: dungeon (`--frames 2400 --goblins`) lighting 14.72 -> 13.05 ms, GPU sum 23.32 -> 21.68, frames over 25 ms 180 -> 75, lights 52 -> p50 12; village start (`--frames 900`) lighting 8.22 -> 6.59 ms, GPU sum 19.05 -> 17.43. Windows PC (Intel Graphics, not the UHD 620): dungeon lighting 3.32 -> 3.07 ms, village 1.91 -> 1.72 ms. Dungeon screenshots equal by eye on both devices (m) | [design/perf.md](design/perf.md) "Point lights" |
| 2026-11-27 | [spread-S1] the offline fire step on a burning house (the Windows PC, not the UHD 620; `Shredborne --headless --fire-demo --frames 3200 --camera fire-demo --after-fill`, 0.125 m, `Spread:` line, 2 runs) | 1.22 ms avg, 1.95-2.00 ms max per logical step (site checks not counted), at most 9-10 chunks stepped; fire out after 378 steps (m) | [history/spread/s1-as-built.md](history/spread/s1-as-built.md) |
| 2026-11-26 | [mag-1] the four spells' cast cost (the Windows PC, not the UHD 620; `Shredborne --headless --validation --siege-matrix --after-fill --frames 2200`, 0.125 m, `Magic:` lines) | Barricade Wave: work 1654, 0.75 ms, 4 ops, 140 B, 1332 knit voxels; Updraft: work 680, 0.04 ms, 64 B, a 10 m column (lifted +10.18 m); Dash: work 664, 0.26 ms, 74 B, 7.90 m in 18 ticks; Punch: work 208, under 0.01 ms (the blow's island search runs at its zone tick, on the structure credit), 91 B, 224 planks voxels broken (m). The ms are the cast's wall time at T_run only | [design/magic.md](design/magic.md) "Stages" [mag-1]; the game's `docs/verify.md` |
| 2026-11-26 | [audio-1] the sound set and its cost (the Windows PC, the 13 headless game runs of `verify.sh quick`, offline output) | assets 16.97 MB (256 sounds, 636 files, 1578 s; 16.53 MB and 1528 s after the owner's first listen: one step per footstep file, -4 dBTP; from 1694.5 MB of WAV takes); mixing 0.14-0.54 % of one core (up to 23 voices at once, 24-58 plays a run); main-thread `AudioSystem::Update` 0.008-0.028 ms (once 1.1 ms); the first play of a variant decodes it on the main thread offline: 2.5-4.6 ms (once 29.5 ms); decoded 0.6-4.0 MB a run. A device run decodes the sounds of every fight on miniaudio's job thread at the start instead, 18 MB of 16-bit PCM (e, from the files' lengths); the device thread's cost is the offline mixing cost (e) (m) | `build/verify/quick-20261126-105653` |
| 2026-11-24 | G17 (`tools/soak.sh --short`, both regions) on the batch [wp-5] / [wp-6] / [wp-7] | 5 runs: 2 FAIL, 3 PASS. Both failures were `Bot: N FAILED: its drain did not hold again within 15 s of the leave word`: one server body stayed awake through the whole drain, creeping about 1 cm in 16 s (playground object 842 at (10.8, 8.1, 14.9), arena object 814 at (19.5, 4.5, -8.9)), so the bots' copies never got an `EntityRest`; a copy still moving differed from the server's by 0.05-0.11 m (sample timing, not a desync); terrain hashes and resting objects agreed. The first failure ran last in a loaded `full` run, the second alone on the pre-review tree; on the reviewed HEAD (engine `5b2c193`, game `ba5c851`) `verify.sh full --only G17` passed twice (202 / 192 s). The same symptom predates the batch: G19 of 2026-11-22 (WP2 tree) logged `the drain did not settle in 60 s: ... 1 copies not resting` before its drain held, and the soak of 2026-11-17 (`build/soak-o2`) failed the same way. Recorded as a known intermittent flake (a body that never sleeps), not chased (m) | `build/verify/full-20261124-000048`, `-003255`, `-003917`, `-074054`, `-074416` |
| 2026-11-23 | The cast path through the rules seam and the net split, before / after (drill: G11's command; walk: G13's; session-check: G16) | drill: equal world hash `7cf265595fef59bf` at opSeq 3163, `Drill: freed` line and both `Entities: client N ... agree` lines in 2 runs before and 5 after; arena walk: equal `Drill: freed` line and world / sync-box hashes (`2f47611cfe48a298`), entity id hash `3f44ac910423721e`, in 2 before and 4 after (its end opSeq 770-775, end tick and awake count vary between runs of one build: timing); session-check `PASS` 2 / 2 before, 4 / 4 after, the walking client's corrections 1, 3 before and 2, 2, 6, 2 after, max error 0.063, 0.321 m before and 0.183, 0.467, 0.379, 0.100 m after (wall-clock ENet: its worlds differ run to run) | [wp-6] |
| 2026-11-23 | [wp-7] the fight: G22's command (`duel.session`, 4 fighting bots, 5 % loss, 40 + 0-30 ms) and `Shredborne --headless --practice` | G22: team 1 won 5-4 by score at tick 6197 (Live from tick 126), 9 kills, 64 damage events / 1078 hp, 23 casts refused for no charge, 4 for dead, hashes equal, 33 s wall (Countdown took 22 s of it: the bots' joins); `Fight.ATwoVersusTwoBotMatchEndsWithAWinner` (loopback, flat field, first to 2) about 1.5 s. Practice (UHD 620, headless, 1500 frames): server ready 8.2 s with 1 bot / 18.8 s with 3; CPU frame p50 16.76 / p99 28.94 ms with 1 bot, 17.24 / 31.45 ms with 3; RSS at exit 748 MiB with 1 bot, 1385 MiB with 3 (every bot is a whole client world) | [wp-7] |
| 2026-11-23 | GPU composite, the play-bounds curtain 10 m ahead (`--camera 0,14,0,0,-0.15`, without / with `--play-bounds -48,-10,48,48`) | first version (four wall tests per pixel): 1.06 / 1.23 and 1.08 / 1.25 ms (+0.17, over the 0.15 ms budget); with the inside-camera path (the ray leaves through one wall): 1.05 / 1.17 and 1.07 / 1.16 ms, **+0.09 to +0.12 ms** (m, headless, 700 frames, medians of the last 120, two runs each, on AC). Off (offline, or far camera without bounds): far-view composite 0.94 ms against G21's baseline 0.96 | [wp-5] card 3 |
| 2026-11-23 | Playground session view radius | 88.0 m (48 x 44 x 48 moving window; 56 m with the region's 30-chunk window before [wp-5]); store 5140 / 12 288 slots at the join (m, G16, both clients); G16 corrections 1 and 0, max error 0.102 m | [wp-5] card 1 |
| 2026-11-23 | GPU, far (`--camera=-1,61,65,-0.241,-0.55`), before / after `[wp-4]` G1 + G2 | gbuffer 12.18 -> 10.62, lighting 6.63 -> 5.72, composite 1.00 -> 0.87, TAA 0.52-0.53, present 0.42, upload 0.00 ms: GPU sum 20.8 -> 18.2 ms (m, headless, 1200 frames, medians of the last 120 after the window filled at frame 272-283, two runs each, GPU at 1150 MHz) | [wp-4]: [design/perf.md](design/perf.md) "Stages" |
| 2026-11-23 | GPU, near (`--camera probe`), before / after G1 + G2 | gbuffer 6.22 -> 5.96, lighting 8.86 -> 8.64, composite 1.58-1.60 -> 1.53-1.59 ms (m, same runs) | same |
| 2026-11-23 | CPU frame (`Perf:` line, whole run, headless) | far p50 20.83 -> 18.19-18.25 ms, p99 22.91-23.12 -> 20.4-26.2; near p50 17.71 -> 17.24, p99 19.0-20.0; 1-17 frames over 25 ms and 1 over 33 ms per 1200-frame run (start-up and the window filling) (m). Headless the frame is GPU bound (fence wait p50 about 18 ms in 20) | same |
| 2026-11-23 | Thread split, A defaults (7 job workers + 7 Jolt) / B `--job-threads 6 --physics-threads 2` | GPU medians and CPU p50 equal; window filled far at frame 274-283 / 321-323 (5.0-5.4 / 5.9-6.0 s), near 267-272 / 310-311; `--fly` and `--climb` 0 unfilled columns and 0 unloads both; simulation p99 fly 2.89 / 1.65, climb 2.88 / 0.36 ms (m). Defaults unchanged (perf.md T1b) | same, "Why the windowed game can show 27 fps" item 3 |
| 2026-11-23 | G21 GPU medians, run to run (4 runs) | gbuffer and lighting within 0.05 ms; TAA 0.51-0.66 and composite 0.85-0.96 ms vary by up to 0.15 ms between runs (m): G21 judges them by +5 % **and** +0.10 ms, so a baseline recorded on a low run can fail a later one | [wp-4] card 7 |
| 2026-11-22 | `tools/verify.sh full --ci`, WP2 tree | every gate passed: G12 preload 10.10 s, 48.5 MiB RLE; G11 join p99 9 ticks; G13 store at most 5457 slots, walk -118.1 to 122.0 m; G16 0 and 1 corrections, max error 0.000 / 0.070 m; G2 ran 740 tests (746 less the 6 disabled); `verify.sh soak`: G19 `PASS` (23 min) (m). On battery power the same day, G12's preload took 12.9-13.6 s in 3 runs: G12 is measured on AC | [wp-2]: game [history/wp2/plan-2026-11-21.md](../../docs/history/wp2/plan-2026-11-21.md) |
| 2026-11-21 | G16 corrections, WP1 final tree | alone, 3 runs: 2, 0, 5 corrections (walking client only), max error 0.179 / 0.004 / 0.229 m, server 3-6 late inputs a run (m). Beside G19 (the 35-minute soak sharing the 8 cores), 1 run: 2 corrections, max error 0.500 m, 42 late inputs: the walk's first ticks reached the server late (0.50 m, eight ticks' walk, along the walking direction on flat ground). Run G16 alone. | WP1 gate run |
| 2026-11-19 | G16 corrections (`tools/session-check.sh`, 2 clients each run) | stage 8 (`430fde0` / `10197d2`, 5 runs): per run 2, 3, 2, 2, 3 corrections in all, max error 0.073-0.207 m; WP1 (walls, 12 runs): 4, 2, 2, 5, 2, 2, 1, 3, 3, 2, 3, 2, max 0.063-0.353 m; always one client of the two, 0 snaps (m). The gate was never "0 corrections" in practice. Cause (WP1 runs with the `Client: correction` line): only the walking client (slot 0), 27-37 m inside the play area, no wall met; an input that reached the server late (one run's server `Players:` line: 4 late inputs, 13 ticks that repeated a movement) leaves the server a tick behind: 0.063 m (one tick at 3.8 m/s) on flat ground, often at the walk's first ticks while the clock margin settles, up to a step (0.33-0.35 m vertical) where the path crosses a crater rim of its own casts. G16's bound: under 0.5 m, provisional. | WP1 review recheck |
| 2026-11-17 | GPU frame, session plaza (game client) | gbuffer 10.37, lighting 8.96, composite 1.38, TAA 0.64, present 0.42 = 21.8 ms (46 fps ceiling) (m). Replaces CLAUDE.md's "about 21 ms (gbuffer ~8, lighting ~10, rest ~2.5)" and this page's "~9-11 / ~9-10 / ~2.5". | review section 1 (`live.log`) |
| 2026-11-12 | GPU, near (`--camera probe`), 0.125 m | gbuffer / lighting / composite 6.22 / 8.88-9.23 / 1.97-2.33 ms (m) | [vd-3]: [history/view-distance/stage-3.md](history/view-distance/stage-3.md) |
| 2026-11-12 | GPU, far (`--camera=-1,61,65,-0.241,-0.55`, the peak over the valley), 0.125 m | 12.20-12.21 / 7.29-7.62 / 1.28-1.32 ms (m); about 21.5 ms with TAA and present | same |
| 2026-11-12 | Far gbuffer by voxel size (0.1 / 0.125 / 0.15 m) | 10.58 / 12.20 / 11.54 ms at view radius 73.6 / 92 / 110 m (m) | [vd-2]: [history/view-distance/stage-2.md](history/view-distance/stage-2.md) |
| 2026-11-12 | World window, 0.125 m | 48 x 44 x 48 chunks (192 m, -48..128 m), view radius 92 m with edge fog over its last 15 %; 5300-5600 dense and about 14 800 Packed (23-24 MiB RLE) once filled; store a/b 5314 near / 5632 far; fill 265-268 frames (5.3 s); 473 MiB GPU memory (m) | [vd-3]; this page before the rewrite |
| 2026-11-12 | Generation | about 1000-1100 chunks per worker-second at every voxel size; fill capped at 64 dense integrations per frame (m) | [vd-2] |
| 2026-11-10 | Lighting features (at 0.1 m) | sun shadows ~4.7 ms, AO ~5.9, emissive ~1.5 (m); off with `--no-shadows`, `--no-ao`, `--no-emissive` | this page before the rewrite |
| 2026-11-11 | HUD | 0.01 ms, median of 120 frames, headless 1280x720 (play about 150 quads, pause menu about 70) (m) | same |
| 2026-11-18 | Game client after a 10-minute fight (headless) | gbuffer / lighting 8.8 / 8.0 ms in the ruined plaza, 7.9 / 11.5 ms on the arena; HUD 177 quads (m) | [net-8]: [history/networking/stage-8.md](history/networking/stage-8.md) "Stage 8 measurements" |
| 2026-11-17 | Owner, windowed | LAN session: 24 ms ping, 43 fps on the UHD 620 at the playground's 56 m radius. 2026-11-12, offline: 27 fps at a peak (m) | [history/networking/owner-runs.md](history/networking/owner-runs.md); review section 1 |
| 2026-11-17 | Session client (owner's live server) | join 1.42 s, 130.7 KiB; 10.7 corrections a minute, max error 6.3 cm, 0 snaps; RTT 27 ms; checks 0 mismatches, 2.20 ms max; store 2087 / 12 288 (m) | review section 1 (`live.log`) |
| 2026-11-17 | Session view radius | 56 m on the playground (window 30 x 44 x 30), 88 m on the arena, 92 m offline (m) | review section 1 |
| 2026-11-13 | Load check, `--neck-blast` | tower on a 2 x 2 neck released at 5.61x its cut (0.125 m); 2 x 11 at 1.04x; 2 x 12 stands (m) | [shred-4b]: [history/shred/stage-4b.md](history/shred/stage-4b.md); CLAUDE.md before the rewrite |
| 2026-11-12/13 | Blast cost (quiet CPU) | island search 0.06-1.0 ms per cast incl. cold graph builds; load check 0.13-0.73 ms at a cached site plus up to 1.8 ms of builds at a cold one; in game 0.3-2.9 ms + builds up to 2.8 ms (m) | [history/roadmap/drafts-2026-11-12.md](history/roadmap/drafts-2026-11-12.md) |
| 2026-11-17 | Drill join latency (loopback, simulated clock) | p99 11 ticks for the bot playing, 4 for the joiner; over `--enet` (one thread for every bot) 15-75 ticks (m) | [net-7a]: [history/networking/stage-7a.md](history/networking/stage-7a.md); CLAUDE.md before the rewrite |
| 2026-11-17 | Server terrain mode | join 16.2-16.3 MiB on the playground, 40 MiB for the game's window on the arena, 0.8 MiB per window step while walking there; `TerrainAck` 0.67 KiB per step (was about 6.8); 1.2-1.3 ms on the server per terrain-mode step on average (m) | [net-7b]: [history/networking/stage-7b.md](history/networking/stage-7b.md) |
| 2026-11-17 | Check costs | game client 2.0-3.7 ms at most per check in three-process runs (about 0.3 ms of hashing); server 0.4-3.9 ms per peer and tick (m) | [net-7b] "Review of stage 7b" |
| 2026-11-13 | Arena server preload | 9.6-10.4 s (gate 10 s), 48.5 MiB RLE, 463-488 MiB RSS (m) | [net-3]: [history/networking/stage-3.md](history/networking/stage-3.md) |
| 2026-11-18 | Soak, event latency (5 % loss, 40 + 0-30 ms each way) | p50 0.09-0.11 s; quiet p99 0.58-0.79 s on plain links, 1.49 s (max 2.2 s) for the arena walker, 0.85-1.29 s behind 100 kB/s; at 1 % loss quiet p99 256-281 ms (the 250 ms target is met in-process, not over ENet) (m) | [net-8] "Stage 8 measurements" |
| 2026-11-18 | Soak, bandwidth per player in play (10 casts/s) | down 30.2-31.7 kB/s on the playground (events 22.7-24.5, state 6-8), up 1.85 kB/s; plus up to 45 kB/s of bulk for a player crossing the arena; unchanged re-sends 22.1 KiB/s for that walker (m) | same |
| 2026-11-18 | Soak, server and clients | server tick p50 under 1.25 ms, p99 under 14 ms (everything on one laptop); join ticks at most 8.1 ms, 0 colliders; arena server 583 MiB, preload 10.2 s under load; client stores at most 5813 slots (7498 in terrain mode); corrections 0-38 a minute of play (m) | same |
| 2026-11-17 | Build | about 45 CPU-minutes for a full build; 482 MB of fetched dependencies (m) | review section 1 |
| - | GTX 1650; a 5v5 fight | never measured | |

## Direction

Decided with the project owner on 2026-11-10; the last five rows are later owner decisions.

| Topic | Decision | What it means for the engine |
|---|---|---|
| Structure | Session-based matches with automatic matchmaking and seamless joining; progression is global, MMO-like. The world is a set of region maps loaded separately (Albion Online style). | A dedicated, GPU-free session server per region instance. No endless world: a region is finite. |
| Players per session | Mixed by region type: small instanced maps and larger shared zones. | Player cap is a property of the region type; the design case for fights is 5v5 at about 10 casts per second. |
| Persistence | A region resets every session. | A region is `template + seed`; damage is a temporary edit log. Everything expensive (support graphs, coarse LOD, colliders of prefabs) can be baked offline per prefab. |
| World content | Procedural terrain assembled with hand-made prefabs by rules. Small arenas (about 250 m) and big zones (about 1 km) from the same generator. | Prefab format with baked data; rule-driven region generator; the server holds a whole region, clients stream a window. |
| Combat | PvP and PvE, PvP first. | Server authority, prediction and lag compensation from the first networked build. Monsters, AI and navigation come after PvP works. |
| Camera | First person. | Close-up voxel detail matters most; the horizon is visible. |
| Hardware | Playable on Intel UHD 620, tuned for a GTX 1650 at 60 fps. Windows and Linux clients, Linux server. | Every feature has a cheap path. View distance is a setting: 77 m on integrated GPUs, 150 m and more on discrete ones. |
| Destruction | Whole castles and cities can collapse. Large falling pieces are real (server-simulated, can crush); small debris is cosmetic and local to each client. Rubble fades after seconds. | The server decides which part of a structure is released and simulates a few large bodies; clients add particles and small pieces. |
| Network stability | Large-scale destruction is limited by game rules rather than by technology: bedrock (indestructible) materials, regeneration of locations, destruction costs. | Indestructible material flag in generation rules; a per-region destruction budget; a regrowth system that restores prefabs from their template. |
| Building | Only in fights: created matter is temporary. Medium-sized conjured objects to climb on or use as a shield. | Spell-created voxels and objects carry a lifetime; no free-form persistent building, no player housing. |
| Magic | Create matter, move matter, change materials, spreading fire, summoning enemies. | A data-driven spell system built from a few world operations (carve, fill, swap material, impulse, spawn). |
| Characters | Rigid voxel parts on a skeleton. | Reuses the object renderer; limbs can be separated. No skinned-mesh path. |
| Online services | Later; stubbed now. | The session server reads players and loadouts from a file and writes results to one. |
| Voxel size and view (2026-11-12) | 0.125 m voxels; the 92 m view radius is "the sweet spot" on the UHD 620: frame rate comes before more distance there. Furniture stays blocky world voxels; step height stays 0.35 m. | `voxel::kDefaultVoxelSize` = 0.125 m (view-distance.md). |
| Fun over realism (2026-11-16) | Fun gameplay with few bugs comes before realistic, synced rubble. The replicated piece threshold stays 0.512 m^3 (a crate breaks at its first hit). | Small pieces stay each client's own rubble; realism features rank below bug fixes, frame rate and feel. |
| Spread (2026-11-17) | Fire and liquid spread in lockstep, with no randomness; Claude implements it. | Integer rules stepped the same on every peer ([design/spread.md](design/spread.md)). |
| Magic spells (2026-11-21) | Every spell is a cast type (Liquid, Flame, Solid, Torrent) x an element (Metal, Thermal, Pressure, Frost, the owner's recommended 4th): 16 named siege spells with their tactical roles ([owner's concept](history/magic/owner-concept-2026-11-21.md)). | Four integer form operators (Flow, Plume, Pierce, Burst) x four element tables, no per-spell code; reach solved on the server and sent as ops; conjured matter is terrain with server-scheduled expiries; movement effects are zones announced ahead ([design/magic.md](design/magic.md)). |
| Repository contents (2026-11-21) | No LICENSE files and no licence sections; no third-party model in the repository (`models/frank.glb` deleted, no replacement); the Obsidian vault stays (the game's `00 Docs Map.md`, `.obsidian/` settings, one `[[...]]` nav line per document); web surveys live only in history. | Import tests and scripts make their glTF in code (`tests/support/GltfFixture.h`); `vortex_deploy_assets` copies shaders only; nav links name current files ([README.md](README.md) rules); [history/surveys/](history/surveys/web-survey-2026-11-21.md). |

## Milestones

### M1 - Networking skeleton
Goal: one server and two clients walk in the same region and see each other's destruction. Built: networking stages
[net-0]..[net-8] ([design/networking.md](design/networking.md), "Stages"); stage 5's two-machine run passed on
2026-11-17. Acceptance: the owner's windowed LAN run on stage 8's commits (Now). [net-9] (the on-demand server world
for 1 km zones) moved behind M2 by the owner (2026-11-11). Stage log: [history/roadmap/m1-stage-log.md](history/roadmap/m1-stage-log.md).

### M2 - Fight feel under authority
- **M2a "first fight"** ([wp-7], built 2026-11-23: [design/fight.md](design/fight.md)): server-side health and damage (blast falloff, falls, lava, leaving the play area),
  death and respawn at team spawns, two teams, cast charges, round timer and score, HUD (health, team, score, timer,
  kill feed), bots that fight, rules only on the server, offline practice as an in-process server. A Felling duel on
  the playground (one watch tower per side; releasing the enemy's top wins), team deathmatch as the fallback; one
  round per session (the server ends it, clients rejoin). Decided by us (review 6.2; the owner may veto): 100 HP, a
  blast does 60 at its centre and 0 at 1.2 m, friendly fire off, 3 s respawn (fight.md), 8 min rounds, 3 cast charges with one
  back every 1.2 s, the 15-tick cooldown kept as the burst limit. Owner taste check after the first playtest.
- **Fight performance** ([wp-8]): fx-budget stages 1-2 (measurement with `--stress-fx`, effect lights out of the
  ray-traced pass, queued and coalesced damage) and a 10-client run. Acceptance: 5v5 with 10 casts per second holds
  60 fps on a GTX 1650 and does not fall below the idle frame rate by more than a fixed margin on the UHD 620; server
  tick p99 under 16.7 ms. LOD stage 1 ([design/lod.md](design/lod.md): distance budgets for lighting, shadow casters,
  debris and particles) is frame-rate block B.
- **M2b**: spell framework (data-driven casts - the four forms Flow, Plume, Pierce and Burst - producing world
  operations, zones, damage, impulses and effects; lag-compensated hits); conjured matter (temporary walls and
  medium objects with a lifetime, climbable, usable as cover): [design/magic.md](design/magic.md) [mag-1], [mag-2] and
  [mag-4];
  characters from rigid voxel parts with skeletal animation, a training dummy.

### M3 - Collapse of buildings
Built: the cell graph per terrain chunk ([shred-4]) and the load check ([shred-4b]): terrain that its bonds cannot
carry falls as ordinary `Detach` operations. Next: [si-2] impacts with crush damage, then [si-1] (damaged objects
break under their own weight; collapse.md stage 1, the anchored part of an object stays static) and [si-3]
(re-checks away from casts) - [design/shred.md](design/shred.md), "Structural integrity plan (2026-11-17)".
Structures stamped into terrain ([wg-W1]) let castles and towers larger than 12.8 m (an object tops out at 128^3
voxels, collapse.md) fall by the same check. Stability rules: bedrock
materials, a per-region destruction budget, regrowth of prefabs from their template when no player is near.

### M4 - Region generator
[design/worldgen.md](design/worldgen.md): the server plans an integer `RegionPlan` and every side stamps it into
chunk generation (pristine towns, no join bytes); building kits from real-world traditions, standing proven by
construction rules; stages [wg-W1]..[wg-W6]. Setting and story: the game's
[docs/world/setting.md](../../docs/world/setting.md). Prefab library with baked data, rule-driven placement, region
types (arena about 250 m, zone about 1 km) with player caps, spawn points and bedrock layers; editor work aims at
prefabs and rules, not at painting maps. Mechanisms stages 3-4 (siege kit; gates placed in W3 forts) belong here.

### M5 - Magic that changes the world
The owner's 16 siege spells, four cast types x four elements ([design/magic.md](design/magic.md): integer form
operators and element tables, conjured matter with server-scheduled expiries, zones in the movement rule; the first
slice [mag-1] / [mag-2] comes early, in M2b; Frost [mag-3] and Thermal [mag-5] deliver this milestone's material
changes). Moving matter (telekinesis, thrown pieces), material changes (freeze, melt, petrify), spreading fire and
liquid ([design/spread.md](design/spread.md): lockstep integer rules, no randomness, Claude implements it; S1-S6).
Summoning, which starts the PvE track: enemy AI and navigation on destructible ground.

### M6 - Reach and platforms
Far terrain level 1 (150 m) as a setting for discrete GPUs (view-distance.md stages 6-7, lod.md); later levels only
if wanted. Windows client: the owner built the game on a Windows laptop and played a LAN session against the Linux
server on 2026-11-17 (the probe chunks agreed); missing are a documented, repeatable build, the golden tests run on
Windows, and CI. The bulk pacer on a slow, lossy link (Wi-Fi) is measured here.

### M7 - Online services
Accounts, matchmaking, global progression, seamless transfer between regions; replaces the session file from M1.

## Owner decisions pending

From the review, section 6.3, with the recommended answer:

1. Push and branch policy: a standing OK to push verified stage commits (or to a private backup remote); stage and
   wip branches; tags per accepted stage; merge `engine-rewrite` into `main` at M1's end.
2. CI on the public engine repo (needs pushes): yes, Linux build + tests and Windows goldens, $0 on standard runners.
4. The Windows report (about 30 minutes), before M2a's protocol bump: `clang --version`, `cmake --version`, the shell,
   `git status` / `git diff` of both repos, and the output of
   `VortexCoreTests --gtest_filter=Terrain.*:Materials.*:ChunkHash.*:WorldHash.*`.
5. Windowed check results: which of the 14 checks passed on 2026-11-17 (Linux and Windows); later the WP4 windowed
   run before and after. Filled once into [owner checks](../../docs/owner-checks.md).
6. Looks: render scale 0.5 against 0.6, the flash out of ray-traced lighting, later H1; from screenshot pairs, 0.6
   until chosen.

## Open questions

Settled by the recommended answer when their stage starts (owner's standing rule), unless the owner answers first:
- Player caps per region type (M1 is accepted on a 250 m arena; owner answers in networking.md "Owner decisions").
- Regrowth rules: what regrows, how fast, visible or only when unobserved.
- How much the client is trusted (anti-cheat depth) for PvP.
- The largest conjured object, and the limit of conjured matter per player: for spells settled in
  [design/magic.md](design/magic.md) (6 000 live conjured voxels per player, 60 000 per region); conjured objects
  (bodies) stay open.
- Per design: [shred.md](design/shred.md) (both "Open questions" sections), [fog.md](design/fog.md),
  [mechanisms.md](design/mechanisms.md), [spread.md](design/spread.md), [magic.md](design/magic.md), [worldgen.md](design/worldgen.md),
  [lod.md](design/lod.md), [fx-budget.md](design/fx-budget.md), [collapse.md](design/collapse.md) ("Open questions
  for the game"), [perf.md](design/perf.md) (settled by us in review 6.2), and the game's
  [setting.md](../../docs/world/setting.md) section 11.
