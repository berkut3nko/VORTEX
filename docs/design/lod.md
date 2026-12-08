# Level of detail for distant terrain and objects

[[../../../00 Docs Map|Docs map]] · [[view-distance|view distance (rebase)]] · [[perf|perf]] · [[shred|shred (debris fix)]] · [[fx-budget|fx budget]]

| | |
|---|---|
| Status | Stage 1 (distance budgets of the lighting pass and the instance lists) built and measured on the Windows test PC, 2026-12-07; the simulation part of stage 1 and stages 2-5 designed only. |
| Decided | - Us (this design, 2026-11-10): distance budgets first; far terrain as filled clip-map cascades; no LOD for dynamic objects; simulation LOD = the terrain guard plus distance-scaled debris thresholds ("Decision").<br>- Rebased by [view-distance.md](view-distance.md) (2026-11-11, numbers rewritten for 0.125 m at view-distance stage 3, 2026-11-12): base voxel 0.125 m, levels `0.125 * 2^L` m, a full-height window at every level; the mechanisms below are unchanged. Figures marked *(0.1 m)* are kept from the original 0.1 m text where nothing was re-measured.<br>- Owner, 2026-11-12: the 92 m radius of level 0 at 0.125 m is "the sweet spot" on the UHD 620, so level 1 (192 m) is for stronger presets, not a must there (view-distance.md, "Decided"). |
| Next | The owner reviews [lod-1]'s look and measures it on the UHD 620; then the simulation part of stage 1 (debris threshold, particle scaling). [lod-2]..[lod-5] with view-distance [vd-6] / [vd-7] and M6. |
| Open | The questions in "Open questions for the game" (unanswered). |
| History | [before-rewrite-2026-11-18.md](../history/lod/before-rewrite-2026-11-18.md): the original header; [stage-1.md](../history/lod/stage-1.md): the plan of the distance budgets |
| Marks | Millisecond figures not quoted from ROADMAP are estimates; every stage names the measurement that confirms or kills them. Code claims were checked against the sources of 2026-11-10 (engine `ec073a8`, uncommitted physics work included); the two code `file:line` references (`Renderer.cpp:1146`, `Engine.cpp:234`) are from that tree. |

Related: [view-distance.md](view-distance.md) (rebase, stages 4-7), [perf.md](perf.md) "Ranked list" (L1),
[fx-budget.md](fx-budget.md) (effect costs in fights), [collapse.md](collapse.md) (lifetimes and body budgets).

## Decision

1. **Distance budgets first** (lighting rate, AO cut-off, shadow-BVH membership, debris and
   particle scaling). No data-layout change, and it is the only part that makes fights cheaper.
2. **Far terrain = filled clip-map cascades**: level L is a full 48-chunk-wide window over the same
   height range (-48..128 m: 44 / 22 / 11 rows at levels 0 / 1 / 2) with voxel size `0.125 * 2^L` m
   around the same focus, *including* the region the finer levels cover. A ray
   traces the finest level and continues in the next one where the finer box ends. Level 1 is a
   second `voxel::World` on the shared `ChunkStore` in the existing chunk format (proposal A);
   shader, uniforms and CPU twin are level-indexed for up to 4 levels from the start (proposal B).
3. **Dynamic objects get no LOD representation.** They are visible inside the level-0 window
   only; anything that must be seen further away has to be world voxels, which get LOD through
   edit propagation (same rule as `collapse.md` stage 5).
4. **Simulation LOD** is the terrain guard that already exists plus distance-scaled debris
   thresholds; lifetimes and body budgets are owned by `collapse.md` and not repeated here.

Rejected, and why:

- **Height-map far field.** Second traversal that `trace.glsl` / `Trace.cpp` and its tests do
  not share (ARCHITECTURE 4.5), no trees, overhangs, craters with undercut or built structures.
- **Bigger level-0 window.** 96 x 8 x 96 was about 32 000 slots = 1.1 GiB *(0.1 m)*; at full height 80-96 wide is
  22 000-32 000 slots (view-distance.md).
- **Hollow rings.** Save 25 % of the columns per level but make every unloaded fine chunk a hole
  and forbid coarse shadow rays. Filled levels also give a fallback for streaming holes.
- **Compact `LodChunk` format + `LodStore` now (B).** 28 MiB per level instead of 113 MiB, but a
  second chunk format through `World`, the region store, the generator interface, the upload path
  and `VX_VOXEL_ID` before the first far pixel is seen. Level 1 fits in slots that are already
  allocated. Revisited in stage 4, where memory actually decides.
- **Cone LOD for primary rays (B).** A 0.25 m voxel is 1 px only at 94 m; using level 1 from 47 m
  would show 2 px voxels inside the level-0 window. Coarser levels are used only where the
  finer one ends, and for secondary rays of far pixels.
- **Model mips (B) and impostors.** Mip 1 is pixel-exact from 94 m; objects end at 96 m. There is
  no distance at which a mip is both valid and visible at 768x432, and each mip costs slots plus
  a re-bake on every `Scene::Damage`. The proxy box already is the impostor.
- **Physics tiers with Kinematic switching / `Deactivate` (both).** Superseded: the working tree
  already has `PhysicsWorld::SetFrozen` and `TerrainColliders::GuardBodies`, which freeze any
  dynamic body whose terrain is not ready, with no 32-body limit.

## How it works

### Numbers the design rests on

- 768x432, `fovY` 60 deg: one pixel = 2 tan(30 deg) / 432 = 0.00267 rad. Voxel = 1 px at:

| Level | voxel | 1 px at | window (48 chunks wide, -48..128 m) | view (half width) | fog transmittance at edge |
|---|---|---|---|---|---|
| 0 | 0.125 m | 47 m | 192 x 176 x 192 m (44 rows) | 96 m | 59 % |
| 1 | 0.25 m | 94 m | 384 x 176 x 384 m (22 rows) | 192 m | 33 % |
| 2 | 0.5 m | 187 m | 768 x 176 x 768 m (11 rows) | 384 m | 10 % |
| 3 | 1 m | 375 m | 1536 x 176 x 1536 m (6 rows, 192 m) | 768 m | 1 % |

  Each level starts about where its voxel becomes one pixel, so the swap is sub-pixel. Fog
  (`density` 0.006 / m, start 8 m) hides the end only at level 3; the horizontal edge fog of
  view-distance.md fades the last 15 % of the outermost level. The vertical extent no longer limits
  anything: every level spans the full height range, so level boundaries are horizontal only.
  (At 0.1 m, level 0 was 48 x 8 x 48 chunks, 25.6 m tall, and the generator's mountains reach 55 m.)
- Today a ray leaving the window is a miss (`gbuffer_world.frag` discards, `lighting.frag` returns
  for sky), so **far terrain is new cost, not a saving**. Far pixels are about 6 % of the screen
  on flat ground and 30-50 % facing a hillside; every "by distance" saving scales with that share.
- GPU store: `chunkCapacity` 12 288 x 36 936 B = 433 MiB, already allocated; at 0.125 m with
  `Packed` buried chunks 5300-5600 slots are used after a full fill (measured, view-distance.md
  stage 3; it was about 8100 at 0.1 m before the full-height window, half of them unseen caves).
- `TerrainGenerator` works in metres; `TerrainSettings::voxelSize = 0.25`, `caves = false` yields
  the same terrain at half resolution with no new generator code.
- Every `GpuInstance` enters the per-frame BVH (`Renderer.cpp:1146`); frustum culling affects
  only the draw list, so every shadow and AO ray can visit every pebble.

### Terrain cascades

**Data.** One `voxel::World` per level, sharing the `ChunkStore`. Level 1: `voxelSize = 0.25`,
same `windowSize`, `saveDirectory = save/"lod1"`, `maxJobsInFlight = 2`, generator without
caves. Estimated 1.4 dense chunks per column = about 3200 slots = 113 MiB of CPU memory, **no new
GPU memory** (free slots), grid +74 KiB. Slot use becomes about 11 300 of 12 288; the real count is
logged and is the gate for stage 2. Render space stays relative to the level-0 window origin.

**Alignment.** `WorldConfig::windowSnap` (default 1; 2 for every level that has a coarser one):
the window minimum is floored to a multiple of `snap` chunks, so the box of level L always ends on
chunk faces of level L+1 and the exit axis of L is a valid entry axis of L+1 (no epsilon).

**Trace** (`shared/trace.glsl`, compiled as GLSL and by `Trace.cpp`). Today's `VxTraceWorld` body
becomes `VxTraceGrid(level, ro, rd, tMin, tMax, startAxis, hit)`; `VxTraceChunk` and
`VxTraceInstances` are untouched; `VxTraceWorld` stays as `VxTraceGrid(0, ...)` so callers and
tests keep working. New `VxTraceWorldLod(ro, rd, tMin, tMax, minLevel, hit)`:

```
for level = minLevel .. VX_LOD_COUNT-1:
    if VxTraceGrid(level, from the exit of the previous level's box, exit axis) -> hit, hit.level = level
miss
```

A ray never re-enters a convex box, so no level is walked where a finer one was. `minLevel` lets
secondary rays of far pixels skip the fine levels (legal only because levels are filled).
`VxHit` gains `level`; the voxel hash is keyed on (absolute voxel at that level, level).

**Streaming holes (stage 3).** A level-0 cell that is unloaded or not uploaded is written as
`VX_GRID_PENDING` (`0x80000000`, the uniform flag with id 0, since view-distance stage 1) instead of 0.
`VxTraceGrid` then traces the matching octant of the
level-1 chunk: `VxTraceChunk` with `bmin` / `bmax` clipped to that 16^3 sub-box (a fine chunk face
is an integer coarse voxel coordinate, so the existing entry rule stays exact).

**Lighting of pixels beyond level 0.** One any-hit sun ray with `minLevel` = the pixel's level,
no instances, no AO ray, no point-light shadows, refresh period 4 (8 from level 2). Shadow rays of
near pixels still end at the level-0 box; continuing them upwards (mountain shadows, estimated
+0.3-1 ms on the 4.7 ms sun cost) is a flag, off by default.

**Edits.** Edits only happen in loaded level-0 chunks. `World::TakeEditedChunks()` (a second
list; `TakeChangedChunks` stays exclusive to `TerrainColliders`) feeds a pending set in the engine;
up to 4 chunks per frame are downsampled into the parent: coarse voxel solid if >= 4 of 8 children
are, id = most frequent solid child (ties: the upper one). 4096 writes, one 37 KiB upload. A chunk
stays pending until its parent cell is loaded; the parent's own `RegionStore` persists it, and
with more levels the parent is queued for its own parent. Known loss: 1-voxel walls and thin
trunks erode at level 1.

**Cost (estimates, UHD 620).** gbuffer +0.5-1.5 ms in open views (0 looking at near ground),
lighting +0.3-1 ms for level 1; initial fill 3200 chunks at 128 uploads per frame = 25 frames.
The level-1 `World::Update` must have `TakeChangedChunks()` drained every frame.

### Distance budgets (lighting and instances)

Built 2026-12-07 ([lod-1], cleanup.md P4); the plan text is in
[history/lod/stage-1.md](../history/lod/stage-1.md). Each budget is a `graphics::RenderSettings` field whose off value
is the look before it; `--no-distance-budgets` turns all four off (docs/verify.md "Flags"), and every run logs the
`Budgets:` exit line. The lighting budgets read `FrameUniforms::lodParams` (x far period distance, y D, z fade start
0.6) in `lighting.frag` from the ray distance `t` of the pixel.

- **Refresh period** (`farPeriodDistance` 30 m, `--far-period-distance M`). The 8x8 tile checkerboard traces a tile
  every 2nd frame (`((tx + ty + frame) & 1) == 0`). Beyond 30 m a pixel with at least 12 frames of history (at most
  the history length), and no motion sphere on it ("Lighting history" in perf.md), traces only when
  `((bx + 2*by + frame) & 3) == 0`, with `bx, by` its 16x16 block. Pixels with less history (disocclusion) trace as
  before. Why 16x16 and not 8x8 tiles: on the Intel test GPU, the 8x8 patterns `(tx + 2*ty + frame) & 3` (the plan)
  and `(tx + 3*ty + frame) & 3` (a subset of the 2-frame tiles) saved nothing (lighting 1.10-1.12 ms against
  1.14), and the 16x16 blocks saved 0.14-0.16 ms, about what the share of far pixels predicts (skipping every far
  pixel gave 0.79 ms). The cause is not known (SIMD groups, or how the GPU spreads screen tiles over its units), so
  the pattern must be measured again on the UHD 620. A 16x16 block on the 30 m line can trace on up to 3 frames of 4.
- **Detail distance D** (`detailDistance` 50 m, `--detail-distance M`). From 0.6 D to D the ambient occlusion and the
  emission brought back by the ambient ray fade out linearly (a hit gives `sky * (1 - fade)` and `emission * fade`),
  and the point-light estimate fades from the shadowed one into the unshadowed sum. Beyond D no ambient ray and no
  point-light shadow ray is traced: the surface counts as unoccluded and lit by every light in range. Sun shadows do
  not change. With D = 0 the fade is exactly 1 (the look before).
- **Shadow casters** (`shadowCasterBudget`, `--no-caster-budget`). An instance casts (is in the BVH that the lighting
  pass traces) if its box centre is within 15 m of the camera or its bounding radius (half the box diagonal) covers at
  least 3 render pixels: `radius >= 3 * pixelAngle * distance`, with `pixelAngle = 2 tan(fovY / 2) / render height`
  (0.00267 rad at 768 x 432). A cube of 3 voxels of 0.125 m stops casting at about 40 m, a 1 m cube at about 108 m.
  `graphics::OrderShadowCastersFirst` puts the casters first (stable) before the instance upload; the BVH is built
  over that prefix, so a leaf index stays an instance index and no shader changes. An instance out of the prefix
  gives no sun shadow, no occlusion and no emissive light to its surroundings (a small glowing piece at 40 m lights
  nothing). Stateless: a small shadow can pop at the threshold (no hysteresis). Only `lighting.frag` traces the BVH (the G-buffer draws instances from the draw list).
- **Sub-pixel culling** (`subPixelCulling`, `--no-subpixel-culling`). A draw-list entry whose bounding radius is under
  half a render pixel (`graphics::IsSubPixel`) is not drawn: one voxel of 0.125 m from about 81 m. Such an instance is
  also below the caster size, so it is gone from the picture and the shadows alike.

Tests: `DistanceBudgets.*` (GPU-free; the 3-voxel piece at 60 m outside the caster prefix, the order, the off path,
sub-pixel sizes), `LayoutContract.FrameUniformsMatchTheGlslBlock` (`lodParams`).

Measured (2026-12-07, the Windows test PC's GPU "Intel(R) Graphics", not the UHD 620; headless, 1280 x 720, render
768 x 432, 1200 frames, the medians of the last 120 frames, median of 3 runs each; with `--no-distance-budgets`
against the defaults):

| View | lighting off -> on | gbuffer, composite |
|---|---|---|
| G21 far (`--camera=-1,61,65,-0.241,-0.55`, 24 shadowed lights in the pass) | 1.14 -> 0.55 ms (-52 %) | no change |
| G21 near (`--camera probe`) | 1.77 -> 1.71 ms | no change |

The engine before the change (`1824d31`, built clean) gave lighting 1.12 ms far and 1.72 ms near, so
`--no-distance-budgets` costs at most 0.05 ms more than the old shader. Each budget alone on the far view (an earlier
run of the same kind, defaults 0.54 ms): without D 0.97 ms (D is worth 0.43 ms), without the far
period 0.61 ms (0.07 ms), without the caster budget 0.55 ms (0.01 ms: 11 of 146 instances cast, but few rays meet
instances there). No instance was under half a pixel in these views (the siege view: 1). Every run stayed
validation-clean. The look: beyond about 30 m the contact darkening at wall feet, under eaves and between roof tiles
fades out, and beyond 50 m a far cave mouth or room under the sun gets the full sky light; see "Open questions" for
the owner's review. The UHD 620 numbers are not measured yet (estimate: the far lighting pass was about 6 times
slower there, 6.7 ms after G1 and G2, so lighting -2 to -3.5 ms on the far view).

### Simulation by distance

- **Ground.** Already handled: `GuardBodies` freezes a dynamic body while any chunk it touches is
  unloaded, outside the window or without a collider; sleeping rubble left behind is parked for
  free. Addition: an entity with a `Lifetime` whose body has been frozen outside the level-0
  window for longer than 2 s is destroyed; authored entities stay frozen.
- **Debris threshold.** `Scene::SetViewPoint(pos)`; in `Scene::Damage` the piece threshold is
  `minPieceVoxels * clamp((d / 15 m)^2, 1, 16)`: with the 24 voxels of 0.1 m of `collapse.md`
  (0.024 m^3, 12 voxels of 0.125 m), 12 voxels up to 15 m, 48 at 30 m, 197 (0.38 m^3) from 60 m.
  Smaller pieces become particles as today.
- **Particles.** Effect counts (fx presets, the 400-voxel sample in `Engine::Explode`) scale by
  `clamp(20 m / d, 0.1, 1)^2`; the `SolidQuery` lambda at `Engine.cpp:234` returns false beyond
  30 m (saves one `World::IsSolidAt` per far particle per frame); 25 % of the pool is reserved
  for effects within 15 m so a far fight cannot starve a near cast.

## What changes in the engine

| File | Change |
|---|---|
| `shaders/lighting.frag` | Distance period, AO fade / cut, far-pixel path (stage 2) |
| `shaders/include/common.glsl`, `src/graphics/Frame.cppm` | `FrameUniforms` += `ivec4 lodMinChunk[4]` (w of [0] = level count), `vec4 lodOrigin[4]` (xyz = window minimum in render space, w = voxel size), `vec4 lodParams`: +144 B, `static_assert` becomes `3*64 + 30*16`; contract test updated. Stage 1 adds `lodParams` only |
| `shaders/shared/trace.glsl`, `src/voxel/internal/Trace.cpp` | `VX_GRID_ENTRY(l,i)`, `VX_GRID_MIN_CHUNK(l)`, `VX_GRID_ORIGIN(l)`, `VX_VOXEL_SIZE(l)`, `VX_LOD_COUNT`, `VX_GRID_PENDING`; `VxTraceGrid`, `VxTraceWorldLod`, `VxHit::level`; `TraceScene` gains per-level grids. `World::Raycast`, physics and gameplay queries stay level 0 |
| `shaders/gbuffer_world.frag` | Calls `VxTraceWorldLod`, level in the voxel hash |
| `src/voxel/World.cppm`, `internal/World.cpp` | `WorldConfig::windowSnap`, `TakeEditedChunks()`. Additions only |
| `src/graphics/Frame.cppm`, `internal/Renderer.cpp` | `FrameInput::lodWorlds` (span of `const World*`); grids concatenated in `u_Grid` (level * cells), one revision per level; caster partition; sub-pixel culling; `PENDING` instead of the "hide it" 0 |
| `src/engine/Engine.cppm`, `internal/Engine.cpp` | `EngineConfig::lodLevels` (0 = off) and `lodGeneratorFactory` (`std::function<std::shared_ptr<IWorldGenerator>(float voxelSize)>`, default: terrain generator without caves); LOD worlds update, edit downsample queue, particle query radius, `--lod N` |
| `src/scene/Scene.cppm`, `internal/Scene.cpp` | `SetViewPoint`, distance-scaled piece threshold, frozen-debris removal |
| `src/fx/internal/Effects.cpp` | Distance scale for preset counts, near reserve in the pool |

No existing exported signature changes; defaults keep every current test valid.

## Stages

1. **Distance budgets.** Lighting and instances **built** 2026-12-07 (cleanup.md P4, perf.md L1): the far period, the
   detail distance D, the caster prefix and sub-pixel culling ("Distance budgets" above, with the measurements).
   Not built: the leaf-visit counter (measured with `--no-caster-budget` instead), the distance-scaled piece threshold
   and the particle scaling and query radius ("Simulation by distance"; the piece threshold is presentation-only after
   shred.md Part 3). *Verify* for the rest: unit test `Damage` at 60 m creates no entity below 197 voxels; the
   lighting target on the UHD 620 (-2 ms facing a hillside, no change near) is the owner's measurement.
2. **One terrain level** (1-1.5 weeks). Second `World`, `windowSnap`, level-indexed trace and
   uniforms, concatenated grid, far-pixel lighting, CPU twin, `--lod 0/1`.
   *Verify*: unit test: a ray leaving level 0 hits level 1 within one coarse voxel of a 0.125 m
   reference; logged dense level-1 chunk count <= 3500; screenshot at a mountain view with
   `--lod 0` and `--lod 1`; gbuffer + lighting <= +2.5 ms with `VX_DEBUG_STEPS` showing no steps in
   level 1 under level 0. If slots run out: 40 x 8 x 40 level-1 window, or ROADMAP memory item 1 first.
3. **Edits, persistence, holes.** `TakeEditedChunks`, downsample queue, `lod1` region store,
   one-off rebuild for old saves, `VX_GRID_PENDING` fallback.
   *Verify*: test: a crater carved in level 0 is present in level 1 after N frames and after a
   save / reload; a teleport (`LoadBlocking` off) shows coarse terrain instead of sky holes.
4. **Levels 2 and 3** (only if stage 2 measures well). Needs about 6400 more slots: do ROADMAP
   memory item 1 (skip unseen underground chunks, about -4000 slots) and then choose by measured
   slot count between the palette-compressed chunks ROADMAP already plans (helps every level) and
   B's 8264 B `LodChunk` (same `ChunkOccupancy`, one id per 2^3 group). Optional flag for sun rays
   continuing into coarser levels.
   *Verify*: total GPU memory <= today's 473 MiB; window edge invisible in fog at 614 m; frame
   time in an open view within +1 ms of stage 2.
5. **Multiplayer** (with networking). Server keeps no LOD grids but runs the same edit downsample
   into LOD region files and sends coarse deltas to far clients.

## Open questions for the game

- **How far must the player see?** 154 m (level 1, cheap) or the horizon at 600 m (levels 2-3,
  needs the memory work of stage 4)? Denser fog would hide the level-1 edge and make stage 4
  unnecessary.
- **Is +1-2.5 ms acceptable for doubled view distance** on the UHD 620, where a frame already
  costs 21 ms, or should `--lod` default to off on integrated GPUs?
- **Do distant caves and thin structures matter?** Coarse levels have no caves and erode 1-voxel
  walls; a player-built thin tower may vanish beyond 96 m.
- **Should far mountains cast shadows on the player** (estimated +0.3-1 ms), or is fog enough?
- **Objects beyond 96 m are not drawn.** Acceptable for creatures and loose props, or must
  something (bosses, flying objects, other players) be visible further out?
- **Late far lighting**: beyond 30 m the first new sample comes up to 4 frames late, and a change settles over about
  96 frames instead of 48 (a far crater keeps its old AO and shadows that long; a terrain edit or a new effect light
  marks no motion sphere). Acceptable? The review's other open risks: history/lod/stage-1.md "Review".
- **Far ambient light** (built, stage 1): beyond D = 50 m there is no ambient occlusion and no point-light shadow, so a
  far cave mouth or room gets the full sky light and a far lamp lights through walls in its range. Acceptable at 50 m,
  or must D grow (each 10 m costs part of the 0.43 ms measured above)?
- **Debris at range**: pieces under 197 voxels of 0.125 m (0.38 m^3, about 0.7 m) hit beyond 60 m become particles
  only. Is a fight ever watched from that far (ranged spells, sieges)?
