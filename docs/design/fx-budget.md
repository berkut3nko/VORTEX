# Effects that stay fast in fights

[[../../../00 Docs Map|Docs map]] · [[shred|shred]] · [[lod|LOD]] · [[perf|perf]] · [[../notes/graphics|graphics notes]]

| | |
|---|---|
| Status | Stages 1 and 2 are built, not yet measured or tested ([wp-8]). Stage 1: the game's `--stress-fx N`, the run-wide `Fx:` exit line (`vortex::FxSummary`: per-blast phase times, particle update and build per frame, effect lights after the merge) and the `FxStress:` idle / fight lines (docs/verify.md), and the 10-client fight run (`fight10.session`, docs/verify.md "Fight measurement"). Stage 2: effect lights in the composite pass (at most 8 after the merge, axis clip box), 96 debris bursts per operation, dust on every fourth burst, pool 8192, alpha-only sort, flat shape varying, edited chunks uploaded first, and the collider starvation test. "Measured (stage 1)" and its numbers come with the measured runs. No `FxDirector`. Some defects it lists were fixed by other work: rubble lifetimes by size and caps (shred.md stage 1e: `scene::SceneConfig` `debrisLifetime`, `rubbleMediumLifetime`, `rubbleLargeLifetime`, `maxDebris`, `maxRubbleBodies`), crumbs as particles instead of entities (`scene::MinPieceVoxels`, 8 voxels at 0.125 m), the island search on cached cell graphs (shred.md stage 4). Lasting sites ("Lasting sites": flames, smoke, smoulder, heat and frost on the voxels spread and spells left) are built and measured (2026-12-01). Spell lights ("Spell lights": the light of Thermal spells in flight and at impact) are built (2026-12-04). |
| Decided | - Us (this design, 2026-11-10): a cast splits into a simulation half (queued, coalesced, bounded, never dropped) and a presentation half (same frame, scaled or dropped, never delayed); effect lights leave the ray-traced pass; particle pool 8192 with LOD and a load factor ("Decision").<br>- Us, in the project review of 2026-11-17 (section 6.2; the owner may veto): the fx caps are ours to set; stages 1-2 come with the fight measurement (review WP8). |
| Next | The measured runs of [wp-8] (card 2's three `--stress-fx` runs and the 10-client run, before and after the wins). Then `[fx-3]` (stage 3, `FxDirector`) only when those numbers ask for it. |
| Open | The questions in "Open questions for the game" (unanswered; settled by the recommended reading when the stage starts). |
| History | [before-rewrite-2026-11-18.md](../history/fx-budget/before-rewrite-2026-11-18.md): the original header and "Decision" |
| Marks | "Measured" = ROADMAP "Performance and measured values" (UHD 620, 768x432 internal, about 21 ms GPU per frame); "Est." = from reading the code; stage 1 replaces every estimate with a number. Code names and the one `file:line` reference (`Renderer.cpp:1101`) are from engine `ec073a8` (2026-11-10): `Engine::Explode` is now `sim::Blast` + `Engine::PresentBlast` (the simulation and presentation halves this design asked for), and collapse.md's thresholds were replaced by shred.md stage 1e's. The first text assumed no multiplayer; its row on an `EffectEvent` record in "Decision" is corrected for the built sessions. |

Related: [collapse.md](collapse.md) (object damage, debris lifetimes), [lod.md](lod.md) (distance budgets),
[perf.md](perf.md) (frame-rate items X1 and U1 depend on stages 1-2 here), [shred.md](shred.md) "Budgets".

## Decision

A cast is split into two halves with opposite overload rules:

- **Simulation** (carve, object damage, island search, colliders, bodies): queued, coalesced,
  bounded per frame, **never dropped**.
- **Presentation** (particles, light): same frame as the cast, **scaled or dropped, never delayed**.

One engine-side class, `FxDirector`, owns the queues and fixed per-frame caps. Effect lights
leave the ray-traced lighting pass and are evaluated unshadowed in `composite.frag` (at most 8
after merging). Particles stay on the existing CPU pool, shrunk to 8192, with effect LOD, a load
factor and a pixel overdraw budget. Effects become data (`EffectDesc`) with caps the director
enforces.

Rejected, and why:

| Rejected | Reason |
|---|---|
| Stateless GPU particles (closed-form emitters, proposal B) | Removes CPU cost that is est. 1 ms at 8192 particles; the limit on this GPU is fill, which it does not touch. New binding, shared evaluator, per-emitter sort. Revisit only if stage 1 shows particle CPU > 1.5 ms after stage 2. |
| Tiled effect-light grid (B) | With 8 merged lights a plain loop is est. < 0.5 ms; a tile buffer adds two bindings for no gain at that count. |
| Learned-cost budget + GPU governor (B) | Static caps plus the pool load factor bound the frame; a feedback loop is hard to test headless. Caps are `EngineConfig` fields, so a governor can drive them later. |
| `EffectEvent` network record, server-side library (B) | Not needed with multiplayer either (built since: networking M1). A session client presents the operations it applies (`net::Client::TakePresentations` -> `sim::PresentBlast`), never on the server; effects follow from the replicated operations, so nothing about effects travels. The simulation/presentation split is exactly that seam. Revisit only for effects with no operation behind them (a miss, an aura). |
| Half-resolution particle target, async island search | Kept as conditional stage 6: only if stage 1 numbers demand them. |
| Deferring nothing but shrinking counts (A, stage 1 only) | Does not bound the worst frame: ten casts still run ten island searches and N whole-volume splits in one frame. |

## How it works

### Where one blast costs time today (verified in code)

Reference: `engine.Explode(pos, 1.2f, 6.0f)`, 12-voxel radius, all synchronous in `Engine::Explode`.

| # | Cost | Fact | Size |
|---|---|---|---|
| 1 | Island search | `ExtractFloatingIslands` with margin `radiusVoxels + 24`; runs per blast, always; no minimum island size | 72^3 = 373k `GetVoxel` + flood fill; est. 4-12 ms. Cubic in radius; refused above 192 per axis |
| 2 | Object damage | `Scene::Damage` copies the whole volume (`model->Volume()`) and labels all of it per hit | Scales with object size, not blast size; five hits on one object = five full passes |
| 3 | Flash light | Scene entity, radius `8 * r`; `lighting.frag` loops to `VX_MAX_LIGHTS = 256` and traces one extra shadow ray for the chosen light; result goes through 24-frame history | Est. 2-4 ms when the flash covers the view (sun shadow ray: 4.7 ms measured); flash arrives smeared |
| 4 | Particles | Up to 400 `SpawnVoxelBreak` (6 debris + 2 dust each) + about 120 from `SpawnExplosion` | About 3300 per blast; 10 blasts fill the 32768 pool, later casts are invisible. Dust alone is est. 3 screens of RGBA16F blending at 5 m |
| 5 | Particle CPU | `std::sort` over all live particles; `std::function` solid query per colliding particle per frame; `particles.frag` reads the SSBO per fragment for the shape flag | Est. 4-5 ms with a full pool |
| 6 | Colliders | Up to 32 active bodies become focus points with the full 12 m radius; `NeedsScan` is true whenever the focus count changes; every edit dirties all 6 neighbours | Est. 2-4 ms scans while debris flies |

Defects found on the way (all affect the owner's point 1):

- **Collider starvation.** `MarkDirty` bumps `generation` and clears `cooking`; `InstallResults`
  drops any result that is not the newest. A chunk edited every frame (a beam) never gets a new
  collider while a cook takes longer than a frame: bodies rest on stale ground.
- **Damaged objects blink.** `Damage` bakes pieces into new slots; the renderer skips instances
  whose slot is not uploaded yet (`Renderer.cpp:1101`), so the object vanishes for 1+ frames.
- **Debris never dies.** Nothing gives a piece or a terrain island a `Lifetime`; a 1-voxel island
  becomes an entity with a body and a 37 KiB chunk slot.

### Targets (UHD 620, fight = 30 fps)

GPU: effects add at most 4 ms (particles 2.5, effect lights 0.5, uploads 1.0, lighting pass 0).
CPU main thread: destruction + effects at most 4 ms per frame.

### `FxDirector` and its caps

`Engine::Explode` keeps its signature. It does the presentation half, the impulse and wake
immediately, and enqueues the rest; `Engine::Run` calls `director.Tick()` after the fixed-step
block. Caps are `EngineConfig::fx` fields (start values, tuned in stage 1):

| Work | Cap per frame | Coalescing | Over the cap |
|---|---|---|---|
| Terrain carve | 150k voxels visited (about eight 1.2 m blasts) | - | FIFO, max 6 frames late |
| Island search | 1 region, 2 frames after its last carve | Overlapping pending regions merge into one box (max 192 per axis); margin 24 -> 12 voxels (72^3 -> 48^3, 3.4x less); skipped if the carve removed < 32 voxels | Queue of 8; when full the two oldest merge |
| Object damage | 3 entities, nearest first | All shapes hitting one entity in a frame: one copy, one label pass | Max 0.25 s late, then run without debris particles |
| New bodies | 8 | Pieces/islands under `minPieceVoxels` become one particle puff, never an entity | Wait |
| Collider cooks from edits | 4 submitted | Neighbour re-cooked only if the edit box touches that face | Nearest first |
| Edited chunk uploads | 16, ahead of streaming uploads | - | Wait |
| Particle spawns | 1500; 8192 alive | - | Dropped; additive layers before dust |
| Effect lights | 8 on GPU | Merged | Weakest dropped, replaced by a glow sprite |

Live caps and lifetimes use the values of `collapse.md` (`minPieceVoxels = 24`,
`debrisLifetime = 8 s`, `rubbleLifetime = 30 s`, expire only when asleep, oldest sleeping body
evicted above `maxLiveCollapseBodies`); terrain islands follow the same rules.

Latency cost: falling pieces appear 1-3 frames after the hit (hidden by the fireball). The
nearest three damaged objects are always same-frame.

### Effect LOD and load factor

Chosen once at spawn (no mid-life popping):
`s = boundRadius * renderHeight / (2 * distance * tan(fovY / 2))` pixels.

| LOD | Condition | Particles | Colliding debris | Dust/smoke | Light |
|---|---|---|---|---|---|
| 0 | s > 60 px, or the player's own cast | x1 | yes | yes | yes |
| 1 | 15-60 px | x0.5 | no | x0.5, lifetime x0.7 | yes |
| 2 | 4-15 px | x0.15, fire only | no | no | low merge priority |
| 3 | < 4 px, or behind the camera beyond 20 m | 0 | - | - | none |

Load factor `k = clamp(1 - (alive / capacity - 0.5) * 1.6, 0.2, 1)` multiplies every count: the
tenth simultaneous blast spawns a fifth of the first instead of nothing. Debris sampling drops
from 400 to 96 voxels with dust on every fourth: about 800 particles per LOD 0 blast instead of
3300, so ten blasts fit in the 8192 pool.

### Particle cost

- Simulation stays on the CPU. Sort only alpha-blended particles; additive ones are appended
  unsorted. One draw call as today.
- Overdraw budget: while building render data, sum `(2 * halfSize * pxPerMetre / dist)^2`.
  Budget 2.0 screens (660k px). Over it, alpha particles are thinned by a stride, oldest first,
  with opacity raised by the same factor so smoke thins instead of popping.
- Sprite clamp: projected size at most 96 px; opacity fades to 0 between 1.0 m and 0.4 m from the
  camera (no full-screen quads when standing in smoke).
- Shape flag as a flat varying. No soft particles, no shadowed particles on this tier; the
  per-vertex sun + sky term stays.

### Effect lights

- An effect light is a scene light with `PointLight::effect` set (the blast flash: a scene entity
  with `Lifetime` and decay). It has no shadow ray and no temporal history.
- The renderer uploads shadowed lights first, effect lights after. `counts.z` stays the shadowed
  count. `FrameUniforms::effectLights` carries the effect count and the first effect record
  (`settings.w` is the HUD dim). `lighting.frag` reads only the shadowed records.
- `composite.frag` loops over at most 8 effect lights:
  `diffuseColor * color * VxLightFalloff * max(dot(n, l), 0)` from the position and normal it
  already has. Est. < 0.5 ms, 0 with no effect lights. Flash is crisp and instant.
- Leak control: range `4 * r` instead of 8, lifetime under 0.4 s, and 6 axis `World::Raycast`
  calls at spawn give a clip box relative to the light. The extent on an axis is the hit
  distance plus half a voxel, or the range when the ray hits nothing. The light is cut (zero)
  outside that box. A blast in a room does not light the far side of the wall.
- Merge per frame on the CPU (`fx::MergeEffectLights`): score
  `intensity * radius^2 / max(dist, 1)^2`; a light within half the larger radius of a slot merges
  (colour x intensity summed, position intensity-weighted, radius and clip box = max); else free
  slot; else nearest slot. A glow sprite for a dropped light is not built.
- Shadowed lights keep the nearest 256.

### Lasting sites

Spreading magic leaves looks that last as long as their voxels: flames and embers on burning timber by its burn
stage, smoke over a large fire, smoulder over fresh char, heat motes over hot metal and slag, glints and sinking
mist over ice and rime. `vortex::SiteEffects` (`vortex.engine:sitefx`) holds them as sites in `fx::EffectSites`
(`vortex.fx:sites`), one per voxel, fed with the edits a peer applied: `Engine::PresentSpread` and
`Engine::PresentBlast` (each operation's edits; spell maps, `MapShape` and `MapMask`, also start a look with a
one-shot burst). A session client therefore shows what its own applied operations made. Presentation only: a site
never decides a voxel, an op or a hash, and the world corrects it (a site whose voxel changed without an edit the
set saw is fixed or dropped when it next emits).

Caps (`vortex::SiteFxBudget`, all hard): 16384 sites (a site past it is refused and counted, never an old one
evicted); only the nearest 96 within 40 m emit, chosen every 0.1 s; 720 steady particles a second and 24 a frame
for all sites together, picked by weight (a hotter site gets more); smoke from at most 6 fire clusters (2 m cubes of
24 or more burning sites), 36 puffs a second; 4 effect lights from the largest fire clusters and large hot surfaces
(chosen every 0.25 s, clipped like a blast flash, merged with the blast lights into the 8 of "Effect lights");
48 one-shot bursts per fed edit list; smoulder lasts 6 s. Steady spawning pauses while the particle pool is nearly
full.

Work per frame is bounded, never a scan of every site each frame: expiries leave from a queue ordered by time
(`EffectSites::Expire` visits only the due ones), and the two scans over all sites (the emitters' nearest-first
choice and the clusters) run on their own periods and never in the same frame.

Measured (dev build, this machine, headless, `FxSites:` line, 2026-12-01): `--fire-demo` 900 frames, 5063 sites at
most (4824 flame, 239 smoulder), 0 refused, 9458 steady particles at most 720/s, 456 smoke, 4 lights: update p50
0.004 ms, max 0.195-0.283 ms over three runs; `--spell-demo flash-freeze,permafrost-climb` 4656 frost sites: p50
0.003 ms, max 0.323 ms; `--spell-demo molten-pour` 400 hot sites: p50 0.017 ms, max 0.142 ms. Before the bounded
expiry, the fire demo's max reached 0.5-10.3 ms (a full expiry scan of every site each frame, 0.25-0.45 ms at about
4600 sites, sometimes on the frame of both scans).

### Spell lights

Thermal spells (Pitchfall, Wildfire, Meltdown Beam, Firestorm Sweep) light their surroundings while they fly and
when they land. The game's `SpellFx::AppendLights` (`src/SpellCasting.cpp`, offline and on a session client) makes
the candidates every frame: the head of each Thermal flight in the air (orange `(1.0, 0.5, 0.18)`, intensity 7,
radius 6 m, `fx::FireFlicker`), Firestorm Sweep's front (one light at the middle of the front, half its height up,
intensity 10, radius its larger half width or height plus 3 m, 4-10 m), and an impact flash at each landing
(intensity 18, radius 7 m, 0.5 m off the surface, fading by `fx::SpellFlashFade` over `fx::kSpellFlashSeconds`
0.5 s). Of these the `fx::kMaxSpellLights` (4) nearest to the camera stay (`fx::NearestLights`). Each gets the six
axis rays of a blast flash for its clip box. The game hands them to the engine through `Engine::EffectLights()`
(cleared every frame); the engine appends them after the lasting sites' lights, and the renderer merges all into
the 8 of "Effect lights". No scene entity: a session client's scene holds replicated bodies only. Presentation
only. Other elements give no light. Exit line: `SpellLights:` (docs/verify.md).

Measured (dev build, headless, the new PC, not the UHD 620, 2026-12-04): CPU at most 6-11 us a frame for one light and
its six rays (`SpellLights:` line). GPU composite, `--spell-demo firestorm-sweep` with a fixed camera, the front lit in
58 of 108 frames, three A / B runs against `--no-spell-lights`: median 0.26 ms both ways, no difference the timer
shows. The UHD 620 is not measured. `--night` shows the lights in a screenshot.

### Casting looks

The charge rune, the release burst, the launch flash, the splash on a body and the flames on a burning player
(magic.md "Presentation", "Casting looks"; `vortex.fx:cast`, tests `ChargeLook.*`, `ChargeRune.*`, `BodyFlames.*`,
`Dispersion.ScaleAddsFasterLargerParticlesUpToItsCap`). Presentation only: none of it decides a cast, an op or a hash.

Caps (all hard): a rune makes at most `fx::kMaxRuneParticles` (56) particles a frame, each made again every frame with
a life of one and a half frames, so a rune holds at most about 56 alive; its release burst at most
`fx::kMaxRuneBurstParticles` (40); a dispersion at most `fx::kMaxScaledDispersionParticles` (42) at the largest scale;
a burning body 87 particles a second (`fx::BodyFlames`: 70 flames, 12 embers, 5 smoke), at most 8 a frame, and one
fire light candidate at its waist that competes with the spell lights for the `fx::kMaxSpellLights` (4) nearest. Ten
charging players add at most 560 spawns a frame, under the 1 500 of "FxDirector and its caps".

Measured (dev build, headless, the new PC, not the UHD 620, 2026-12-04, while other builds loaded the PC): `--charge-demo`
with two runes (the caster's and the first-person one) and one burning body: a rune 39-48 particles a frame, 3.6-9.8 us
a frame to make and emit it at most; the flames 4.5-7.6 us a frame at most; GPU particles median 0.01 ms over the last
120 frames of three runs that end while Frost charges. The composite with the body's light is not split out (0.64-0.65
ms under load). The UHD 620 is not measured.

### Combat feel

How damage feels on the screen (`vortex.fx:feel`, GPU-free, tests `DamageVignette.*`, `HitMarker.*`, `Dispersion.*`;
the game's `CombatFeel` and `SpellFx` feed and draw them; fight.md "HUD" says when). Presentation only: none of it
decides damage, an op or a hash, and `sim::Blast` makes none of it.

- **The damage vignette** (`fx::DamageVignette`): a red screen edge drawn in the present pass from
  `FrameUniforms::edgeVignette` (strength, a screen direction, the direction's share; `HudCanvas::EdgeVignette` keeps the
  strongest request of a frame). No HUD quad: the present pass already reads every pixel, and the edge is a uniform
  branch that costs nothing while the strength is 0 (L6). A hit rises in 0.05 s to a peak of 0.35 for the smallest hit
  and 1 for a hit of 40 % of the health, then decays with 0.32 s; a hit during a pulse adds half its peak. Under 35 %
  health a faint edge (at most 0.3) beats about 70 times a minute; a dead player has none. With a known source the
  pulse is up to 75 % stronger on the source's side of the screen, turned with the camera's yaw.
- **The hit marker** (`fx::HitMarker`): an X at the crosshair for 0.22 s, a kill's larger and red for 0.5 s; a hit
  during a kill's marker keeps the kill's.
- **The dispersion burst** (`fx::MakeDispersion`, `fx::EmitDispersion`): a spell's impact (`SpellFx`, where its
  flight lands) spreads particles by its element and the hit surface's normal (from a world ray, else up): Metal fast
  sparks in a cone that die at the first contact, Thermal embers that rise, Pressure a ring of dust along the surface,
  Frost shards that bounce. At most `kMaxDispersionParticles` (28) a burst, a Pierce 60 % of them; a full pool takes
  what fits. Deterministic for a seed; no allocation once its scratch vector has grown.

Measured (dev build, the owner's Windows PC, not the UHD 620, 2026-12-03): `--feel-test` 4 bursts, 112 particles, 10 us
to emit them (6.7 us at most). The present pass with the edge on every frame (a temporary hook, 3 runs each, the median
of 120 frames at `--camera=-1,61,65,-0.241,-0.55`): 0.08-0.09 ms without and 0.10 ms with it (one run 0.19 ms while
another build ran): about +0.01 ms, an estimate.

### Authoring

```
struct EffectLayer { fx::EmitterDesc emitter; float countBase, countPerRadius, radiusExponent;
                     uint32_t countCap; uint8_t maxLod; bool collide; };
struct EffectLight { glm::vec3 color; float intensityPerRadius, radiusScale, decay; };
struct EffectDesc  { std::string name; uint8_t priority; std::vector<EffectLayer> layers;
                     std::optional<EffectLight> light; };
```

`SpawnExplosion` / `SpawnVoxelBreak` become library entries built from the presets in
`Effects.cpp` (no visual change). Later: `assets/effects/*.json` via the `json.hpp` shipped with
tinygltf, editor reload, and a load-time check that rejects an effect whose LOD 0 fill at 3 m
exceeds 40% of the overdraw budget. Designers set counts and caps, never budgets.

## What changes in the engine

| File | Change |
|---|---|
| `src/engine/Engine.cppm` | `EngineConfig::fx` (`FxBudget` caps); `maxParticles` default 8192; later `PlayEffect(const fx::EffectDesc&, position, radius)` beside `Explode` (additions only) |
| `src/engine/internal/FxDirector.cpp` (new, engine-internal) | Queues, caps, region merge, LOD + load factor, scratch vectors kept as members |
| `src/engine/internal/Engine.cpp` | `Explode` becomes a producer; `Run` calls `Tick`; body focus points use a 2 m radius, camera/player keep 12 m |
| `src/fx/Particles.cppm`, `internal/Particles.cpp` | Alpha-only sort, overdraw budget + size clamp, `Stats` gains fill pixels |
| `src/fx/Effects.cppm`, `internal/Effects.cpp` | `EffectDesc`, `EffectLibrary`, `Spawn(desc, pos, radius, lod, load)`; effect light pool + merge |
| `src/graphics/Renderer.cppm`, `internal/Renderer.cpp` | `PointLight::effect`, upload order, `settings.w`, shadowed cap 16; edited slots uploaded first; `IsSlotUploaded(slot)` |
| `shaders/composite.frag`, `particles.vert/.frag`, `include/common.glsl` | Effect light loop; flat shape varying; `settings.w` documented. ARCHITECTURE 5.x updated |
| `src/physics/Terrain.cppm`, `internal/Terrain.cpp` | `installedGeneration`: accept a result newer than what is installed; `Update` overload with a radius per focus; face-aware neighbour dirtying; cook cap |
| `src/scene/internal/Scene.cpp` | Per-entity damage coalescing; old model drawn until all new slots are uploaded; `Lifetime` on pieces (shared with `collapse.md` stage 1) |
| `src/voxel/internal/Connectivity.cpp`, `World` | Minimum island size parameter; `TakeChangedRegions()` for face-aware dirtying |

## Stages

1. **Measure.** `ProfileScope` around carve, island search, damage, particle update/sort,
   collider scan; `--stress-fx N` (N blasts in one frame, then 3 per second for 10 s); log
   "particles", "lighting", "composite" pass times. *Verify:* headless run prints the table;
   numbers replace the estimates above and fix the order of stage 2 items.
   *As built ([wp-8]):* per-call wall-clock timers instead of `ProfileScope` (its samples are summed
   per frame); the per-blast times come from `sim::BlastTimes`, and the `Fx:` exit line and the two
   `FxStress:` lines (idle and fight CPU frame and GPU sum) report them (docs/verify.md). Not yet run.
2. **Cheap wins, no new system.** Effect lights in composite with merge and axis clip; debris
   sample 400 -> 96; island margin 12, early-out, minimum island size; alpha-only sort; flat
   varying; pool 8192; `Lifetime` on pieces and islands; collider `installedGeneration` fix.
   *Verify:* `--stress-fx 10`: "lighting" pass time unchanged by casts (within 0.3 ms),
   particles alive <= 8192 with the last blast still visible in a screenshot, island scope >= 3x
   cheaper; unit test: chunk edited every frame for 60 frames receives a collider; a 5-voxel
   island yields no entity; a sleeping piece is gone after its lifetime.
   *As built ([wp-8], effect lights; not yet measured or tested):* the flash stays a scene entity
   (`Lifetime` and decay, now 18 per second: about 0.38 s at r = 1.2) with `PointLight::effect`, range
   `4 * r` and a clip box relative to the light from six axis `World::Raycast` calls in
   `sim::PresentBlast`. A hit extent is the hit distance plus half a voxel, not the hit distance:
   with the box face on the lit surface, the composite test lit about half of its pixels by float
   rounding. No fixed pool in `vortex.fx`: `fx::MergeEffectLights` merges the gathered
   effect lights to at most 8 by the rule above, and a light that finds no free slot merges into
   the nearest one (no glow sprite yet). `FrameUniforms` gains `effectLights` (count, first record)
   instead of using `settings.w` (the HUD dim took it); `lighting.frag` is unchanged and reads only
   the shadowed records. Shadowed lights keep the nearest 256.
   *As built ([wp-8], particles; not yet measured or tested):* pool 8192 in `EngineConfig` and
   `sim::SimulationConfig`; `sim::PresentBlast` makes at most 96 bursts per `CarveSphere` and per
   `ClearMask` operation (stride `ceil(n / 96)`), and `fx::SpawnVoxelBreak(..., dust)` adds dust on
   every fourth burst only: at most 96 x 6 + 24 x 2 = 624 particles per operation at 0.1 m voxels.
   `BuildRenderData` sorts only the blended particles and appends the additive ones in pool order.
   `particles.frag` reads the shape from a flat varying, so its stage no longer binds `u_Particles`.
   *As built ([wp-8], uploads and colliders; not yet tested):* `World::EditRegion` marks its slots with
   `ChunkStore::MarkEdited`; `TakeDirty` returns edited slots first and `SyncVoxelData` puts them at the
   front of the upload queue (the per-frame budget is unchanged). This item of stage 3 ("edited uploads
   first") is done here. The collider fix was in the code already (`InstallResults` takes any result newer
   than the installed generation); `TerrainColliders.AChunkEditedEveryFrameGetsACollider` pins it.
3. **`FxDirector`.** Queues and caps, region merge, per-entity damage coalescing, LOD + load
   factor, overdraw budget and clamp, swap on upload, edited uploads first. *Verify:*
   `--stress-fx 10` worst CPU frame for destruction + effects <= 4 ms, GPU effects <= 4 ms; all
   ten carves applied within 6 frames; no frame where a damaged object has zero instances.
4. **Collider churn.** Per-focus radius, face-aware neighbour dirtying, cook cap. *Verify:*
   cooks per blast and scan time in the stage 1 table drop; existing headless run still reports
   the player "on the ground" and the beam cut.
5. **Authoring.** `EffectLibrary` in C++, then JSON + editor reload + fill read-out, `PlayEffect`.
   *Verify:* explosion screenshot unchanged against stage 3; an over-budget file is rejected with
   a logged reason.
6. **Only if stage 1/3 numbers demand it.** Island search as a frontier flood on occupancy masks
   on a worker (snapshot by value, revision check on install); half-resolution target for large
   soft sprites with depth-aware upsample; stateless GPU emitters for continuous effects.

Every stage also passes the standard build, `ctest` and both headless validation runs.

## Open questions for the game

- **Frame target in fights:** locked 30 fps on the UHD 620 tier, or is 60 required on some
  higher tier that should get its own caps (more particles, shadowed hero flash)?
- **How many simultaneous casts must look full?** The caps assume about 10 blasts within 1.5 s;
  beyond that the newest thin out. Is a 20+ caster fight planned?
- **Is a 1-3 frame delay between hit and falling pieces acceptable**, and up to 0.25 s for
  objects beyond the nearest three? Or must some spells (beam cut) always be instant?
- **Unshadowed spell light:** acceptable that flashes do not cast shadows from characters and
  objects? If not, one shadowed "hero" light per frame costs est. 2-4 ms.
- **Debris chips bouncing on the ground:** only for the player's own nearby casts (LOD 0), or
  also for enemies' casts?
- **Largest spell radius:** island search is refused above 192 voxels per axis (about 8 m
  radius with the 12-voxel margin). Are larger blasts planned?
- **Continuous effects** (auras, torches, projectile trails): how many on screen at once? This
  decides whether stage 6 stateless emitters are needed.
- **Who authors effects:** programmers in C++ is enough for now, or is the JSON + editor panel
  needed early for a designer?
