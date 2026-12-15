# Frame rate on the UHD 620: what to do, in what order

[[../../../00 Docs Map|Docs map]] · [[lod|LOD]] · [[view-distance|view distance]] · [[fx-budget|fx budget]] · [[shred|shred]]

| | |
|---|---|
| Status | Stages 1-3 built in `[wp-4]` (2026-11-23; M0, P1, G1, G2, measured below; the windowed P1 result is the owner's check 18); stage 5 (L1) built 2026-12-07 (cleanup.md P4), measured on the Windows test PC only; stages 4, 6, 7 designed; shader review of 2026-12-14: no code change (measured below). |
| Decided | - Us, in the project review of 2026-11-17 (section 6.2; the owner may veto), questions 1 and 3-5: `FIFO_RELAXED` preferred with a FIFO fallback; G3 only after a fight measurement; H1 after L1; target a stable 16.7 ms on the near view and under 20 ms far.<br>- Us, same review (section 4, WP4): block A = stages 1-3 here (M0, P1, G1 + G2) plus a HUD settings page (render scale preset 0.5 / 0.6 / 0.75, vsync, sensitivity, FOV); block B (L1, H1) later.<br>- Owner, 2026-11-12, at a windowed 0.125 m peak view (27 fps windowed): the 92 m view radius is "the sweet spot" on the UHD 620; frame rate comes before more distance there. |
| Next | [perf-B]: the owner reviews [perf-L1]'s look and measures it on the UHD 620; then [perf-H1] (needs its design note), in ROADMAP "Later". [perf-A] ([perf-M0], [perf-P1], [perf-G1], [perf-G2]: stages 1-3) was ROADMAP's [wp-4] "frame-rate block A + settings": built. |
| Open | Question 2 (render scale 0.5 as the integrated-GPU default): the owner's look call from a 0.5 / 0.6 screenshot pair; 0.6 stays the default until then. |
| History | [before-rewrite-2026-11-18.md](../history/perf/before-rewrite-2026-11-18.md): the original header ("draft for the owner") and every section this rewrite changed |
| Marks | **(m)** measured (quoted, with its source), **(e)** estimate; every saving is an estimate unless it cites a measurement, and each item names the measurement that confirms or kills it. Code `file:line` references were read at the working tree of 2026-11-12, committed as engine `0388a78` (shaders and `src/graphics` had no uncommitted changes then); they are not updated. Machine: i7-8650U, 4 cores / 8 threads, 15 W shared with the UHD 620 (max GPU clock 1150 MHz, `/sys/class/drm/card*/gt_max_freq_mhz`). |

Related: [lod.md](lod.md) stage 1 (= [view-distance.md](view-distance.md) stage 4) is the only frame-rate work that
had a design before this one; ROADMAP listed three more ideas without one (a half-resolution depth pre-pass,
half-resolution lighting with better upscaling, `lighting.frag` / `gbuffer_world.frag` 16 pixels wide: C3, H1 / C5
and C4 here). This document ranks those together with new items and keeps the label **planned** / **new** on each.
Destruction spikes are in [shred.md](shred.md) (same folder); effect costs in fights belong to
[fx-budget.md](fx-budget.md) and are only referenced here.

## Decision in brief

1. **Measure first (M0, about half a day).** The exit log prints GPU pass medians only (`engine/src/engine/internal/
   Engine.cpp:280-296`); CPU frame time, frames over budget and the present path are invisible. Without them nobody
   can say whether the owner's windowed 27 fps (owner report, not in the docs) is GPU time, CPU time or vsync.
2. **Then the cheap shader items (G1 + G2, about half a day together)**: about -1 to -3 ms on the far view (e) with
   no change to the picture. G3 (AO any-hit) is worth little on the idle view (0-0.3 ms, e) and is measured in a fight
   scene instead.
3. **Then lod.md stage 1 (planned)**, then **half-resolution lighting (planned in ROADMAP, no design yet)**: the only
   item large enough to bring the far view under 16.7 ms with margin.
4. **Render scale 0.5 is the stopgap** that exists today (`--scale 0.5`, F3 slider): -5 to -6.5 ms (e) at a visible
   blur cost, which TAA upsampling (planned) later buys back.

## Where the frame goes today (measured)

| View | gbuffer | lighting | composite | Source |
|---|---|---|---|---|
| Far: peak over the valley, `--camera=-1,61,65,-0.241,-0.55` | 12.20-12.21 ms | 7.28-7.38 ms | 1.24-1.40 ms | view-distance history [stage-2.md](../history/view-distance/stage-2.md) "Measured" (0.125 m column), re-checked in [stage-3.md](../history/view-distance/stage-3.md) "Measured" |
| Near: `--camera probe` | 6.23 ms | 8.88-9.33 ms | 1.83-2.15 ms | the same two tables |
| HUD | 0.01 ms | | | ROADMAP "Performance and measured values"; [game-ui.md](game-ui.md) "Rendering and cost" |
| Far, 2026-11-23 (`[wp-4]` card 2 baseline) | 12.18-12.19 ms | 6.63 ms | 1.00-1.01 ms | (m) headless, 1200 frames, medians of the last 120 after window filled (frame 274), two runs; taa 0.52-0.53, present 0.42, upload 0.00 ms; build engine `ea41341` + game `58d7b87` with cards 1-2 (uncommitted), GPU at 1150 MHz all run |
| Near, 2026-11-23 (`[wp-4]` card 2 baseline) | 6.22-6.23 ms | 8.85-8.88 ms | 1.58-1.60 ms | (m) the same runs (window filled at frame 266-271); taa 0.56-0.58, present 0.42, upload 0.00 ms |

- CPU of the same runs (the `Perf:` line, whole run including the first 270 frames of streaming): far p50 20.83-20.84
  ms, p99 22.91-23.12 ms, max 129-159 ms (start-up), 2 frames over 25 ms and 1 over 33 ms; near p50 17.71-17.74 ms, p99
  19.55-20.03 ms, 1-2 over 25 ms, 1 over 33 ms. Headless, the CPU frame is mostly the fence wait for the GPU (p50 about
  18 ms of the 20 in a 200-frame run): headless runs are GPU bound (m).
- TAA + present are not timed separately here; "composite, TAA, present ~2.5 ms" (ROADMAP of 2026-11-12) puts them at
  about 1 ms (e). Far total about 21.5 ms = 46 fps of GPU time. (Measured since, on the session plaza, 2026-11-17:
  TAA 0.64 ms, present 0.42 ms; ROADMAP "Performance and measured values".)
- Lighting features, measured: sun shadows ~4.7 ms, AO ~5.9 ms, emissive pickup ~1.5 ms (ROADMAP "Performance and
  measured values"; switches `--no-shadows`, `--no-ao`, `--no-emissive`).
- While caves stream, gbuffer + lighting rise by +1.3 to +2.4 ms: the generation threads take the shared power
  budget (view-distance history [stage-1.md](../history/view-distance/stage-1.md), "Acceptance, measured").
- `INTEL_DEBUG=fs`: `lighting.frag` about 3400 instructions, 9 spills, and `gbuffer_world.frag` both compile only
  8 pixels wide (ROADMAP "Later", engine backlog, rendering: shader width on Intel).
- `build/` is optimised (`-O2 -g`, `build/CMakeCache.txt:60`); CPU numbers from `build/` after 2026-11-12 are usable,
  those in the docs before that are -O0 (CLAUDE.md "Lessons already paid for").

### Why the windowed game can show 27 fps when the GPU needs 21.5 ms (hypotheses, M0 decides)

1. **FIFO quantisation.** `RenderSettings::vsync = true` (`graphics/Renderer.cppm:24`) selects
   `VK_PRESENT_MODE_FIFO_KHR` (`graphics/internal/Swapchain.cpp:145-146`); there is no `--no-vsync`
   (`Engine.cpp:22-36`). A 21.5 ms frame under 60 Hz FIFO lands on 33.3 ms intervals whenever the queue cannot run
   ahead, i.e. 30 fps or less; occasional longer frames give 27.
2. **The submit waits for the acquired image at `ALL_COMMANDS`** (`Renderer.cpp:1674`), so gbuffer, lighting,
   composite and TAA, which never touch the swapchain image, cannot start until it is acquired. With few images this
   adds up to one vblank per frame (e).
3. **CPU and GPU in series**: the fence wait sits inside `RenderFrame` after all CPU work (`Renderer.cpp:1585`), and
   14 CPU-bound threads compete for 8 logical CPUs: the world `JobSystem` takes hw-1 = 7 (`core/internal/
   Jobs.cpp:60-63`), Jolt another 7 (`physics/internal/PhysicsWorld.cpp:430-433`).
   Measured at `[wp-4]` card 8 (m, headless, 1200 frames, two runs each; `--job-threads` / `--physics-threads`):
   A (defaults, 7 + 7) against B (6 job workers, 2 Jolt threads). The GPU medians are equal (far gbuffer 10.62 /
   10.62 ms, lighting 5.73 / 5.71; near 5.96 / 5.96, 8.64-8.65 / 8.63-8.66), and so is the CPU frame (far p50 18.19-18.25
   / 18.19-18.23 ms, near p50 17.24 / 17.22-17.24; a headless frame is GPU bound). B fills the window later: far frame
   283 / 274 against 321-323 (5.0-5.4 s against 5.9-6.0 s), near 267-272 against 310-311. `--fly --frames 1200` and
   `--climb` pass both ways (0 unfilled columns inside 0.85 R, 0 unloads); the simulation section's p99 is lower with
   2 Jolt threads (fly 2.89 -> 1.65 ms, climb 2.88 -> 0.36 ms, p50 0.01-0.08 ms either way) and frames over 25 ms are
   alike (climb 33 / 41, fly 3 / 2). No default changed (T1b waits for a fight measurement). The windowed result
   (hypotheses 1-2 against this one) is the owner's check 18.
4. **Streaming**, as above (+1.3 to +2.4 ms GPU).

Consequence for ranking: under FIFO, a GPU saving shows on screen only if it crosses 16.7 ms (or if vsync is off).
The far view needs about -5 ms; items are ranked by ms per day of work, and the suggested order adds up to that.

## How every item is measured

- **Headless GPU** (frames 1200, no validation, compare only after `World: window filled`, medians of the last 120
  frames as `Engine.cpp:280-296` prints them, two runs each, as view-distance.md did):
  far `./build/Shredborne --headless --frames 1200 --camera=-1,61,65,-0.241,-0.55`, near `--camera probe`, medium
  `--camera probe-far`. Then one `--validation` run per change (must exit 0) and a screenshot of far and near.
- **Shader width**: `MESA_SHADER_CACHE_DISABLE=true INTEL_DEBUG=fs ./build/Shredborne --headless --frames 3 2>&1 |
  grep SIMD` (method in ARCHITECTURE.md 5.7): instruction count, spills, SIMD8 / SIMD16.
- **CPU**: the M0 timers (p50 / p99 / max over the whole run, frames over 25 / 33 ms), from `build/` (now optimised)
  or `build-release/`.
- **Streaming**: `--climb` and `--fly` gate lines must still pass (`0 unloads inside view radius`, `max 0 unfilled
  columns inside 0.85 R`), plus GPU medians during the climb.
- **Windowed only** (owner): present mode, real fps, judder, input latency. Headless never acquires or presents
  (`Renderer.cpp:1639`).
- The baselines above are at 0.125 m (after view-distance [vd-3]); re-take them before the first item lands.

## Ranked list

"ms" is the saving on the far view unless stated, as an estimate range; "ms/day" uses the midpoint and is only for
ordering. Savings are **not additive**: G1 removes far pixels that lod.md's AO cut and period 4 would otherwise
cheapen (every pixel past the fog radius R = 92 m is also past D = 50 m), and anything in the lighting pass is worth
about a quarter after H1 (a quarter of the pixels). The expected path under "Stages" applies each item to what is left
after the earlier ones.

| Rank | Item | Kind | Planned / new | Saving (e) | Effort (e) | ms/day | Risk to the look |
|---|---|---|---|---|---|---|---|
| 0 | M0 Measurement | CPU+GPU | new | 0 (enables the rest) | 0.5 d | - | none |
| 1 | P1 Present path: `--no-vsync`, `FIFO_RELAXED` option, acquire wait at colour output, 3 images | present | new | windowed fps, not GPU ms; up to 27 -> ~40-46 fps if hypothesis 1-2 holds | 0.5 d | - | tearing with vsync off |
| 2 | G1 Stop primary rays at the edge-fog radius | GPU | new | gbuffer 0.5-1.5, lighting 0.2-0.6; near 0 | 0.2 d | ~7 | none (see risk) |
| 3 | S1 Render scale 0.5 as the UHD 620 default | GPU | existing setting | 5-6.5 far, 4.5-5.5 near | 0 code | - | blurrier (bilinear present) |
| 4 | G2 One modulo per ray instead of six per grid step | GPU | new | gbuffer 0.2-0.8, lighting 0.1-0.4 | 0.35 d | ~2 | none (shared tests) |
| 5 | T1a World workers at lower priority, caves throttled after the surface fills | CPU -> GPU | new (`--climb` lesson kept) | 0.5-2 GPU while streaming, 0 at rest; smaller recentre hitches | 0.3 d | ~4 (streaming) | none |
| 6 | H1 Lighting at half resolution (a quarter of the pixels), upsampled in composite's depth-aware filter | GPU | planned (ROADMAP's list of known costs of 2026-11-12; upscaling and half-resolution lighting in ROADMAP "Later", rendering), no design | about 0.75 x remaining lighting - 0.3-0.6 upsample: 4-6 today, about 3.5 after G1, G2, L1 | 3-5 d | ~1 | softer shadow edges, halos on 1-voxel features |
| 7 | L1 Distance budgets (period 4 beyond 30 m, AO fade / cut at D = 50 m, light shadows beyond D, caster prefix, sub-pixel culling) | GPU | **built** 2026-12-07 (lod.md stage 1 = view-distance stage 4): far lighting 1.14 -> 0.55 ms, near 1.77 -> 1.71 on the Windows test PC (m); UHD 620 not measured | 1.5-2.5 far today (lod.md: 2-3 facing a hillside, 0.3 flat); about 1-2 after G1 | 2 d | ~0.75 | far lighting up to 4 frames late |
| 8 | G3 AO ray any-hit with emissive on | GPU | new | idle 0-0.3 (few instances in the BVH); fight unmeasured, est. 0.3-1.5 with 50-250 bodies | 0.15 d | ~1 idle | slight, next to emitters |
| 8b | T1b Jolt 1-2 threads on a session client | CPU | new; **after** shred.md stage 1e's rubble cap and a fight measurement | 0 idle; fight unknown | 0.2 d | - | none if the fight gate holds |
| 9 | B1 One trace call site in lighting, BVH stack 32 -> 16 | GPU | new (part of the ROADMAP SIMD16 idea) | 0.3-1.5, very uncertain | 1 d | ~0.9 | none |
| 10 | U1 Upload timer + byte budget per frame + partial chunk uploads | CPU+GPU | new; sized from shred.md stage 0's per-blast upload log and `--fly` | 0.3-1 GPU and 0.3-0.8 CPU on burst frames (streaming and blasts) | 1 d | burst only | holes while streaming if too tight |
| 11 | B2 Cheaper history fetches (gather for depth / count, one bilinear lighting fetch) | GPU | new | lighting 0.2-0.5 | 0.5 d | ~0.7 | tiny weight differences |
| 12 | C4 `gbuffer_world` 16 pixels wide (smaller traversal state, step counter only in a debug variant) | GPU | planned idea (ROADMAP "Later", rendering: shader width on Intel) | 0-4 (only if SIMD16 is reached) | 2-4 d | ~0.7 | none |
| 13 | C3 Coarse depth pre-pass for primary rays | GPU | planned (ROADMAP's list of known costs of 2026-11-12), no design | net 1-3 far, 0.5-1 near | 3-5 d | ~0.5 | thin features lost if not conservative |
| 14 | C5 TAA upsampling instead of bilinear present | GPU | planned (ROADMAP "Later", rendering: upscaling better than bilinear) | makes S1 look like 0.6: net 4-5 vs today | 3-5 d | ~1.1 with S1 | ghosting |
| 15 | B5 AO ray 6 -> 4 m (existing `--ao-distance`) | GPU | existing setting | 0.5-1.5 | measure only | - | interiors leak sky light |
| 16 | A5 Checkerboard period 4 on every settled pixel | GPU | new, extends lod.md's rule to near pixels | 1.5-3 still camera, less moving | 0.3 d | high | moving shadows and flashes smear (~96 frames) |
| 17 | B4 5-tap filter on settled pixels | GPU | new | composite 0.1-0.3 far, 0.2-0.5 near | 0.5 d | ~0.5 | grainier AO when still |
| 18 | X1 Particle CPU in fights (radix key, template callable, parallel update) | CPU | new; next to fx-budget stage 2 | 2-4 at a full pool, 0 idle | 1 d | fight only | none |
| 19 | X2 Terrain-collider change list on shifts | CPU | **planned** (view-distance.md "Open points", recentre time) | 0.1-1 on shift frames with parked bodies | 0.5 d | small | none |
| 20 | F1 Fence wait at the top of the frame | latency | new | 10-15 ms less input latency, 0 fps | 0.3 d | - | none |
| 21 | I1 Interpolate bodies between ticks | smoothness | new | 0 ms; removes 1-or-2-tick judder | 0.5 d | - | none |
| 22 | J1 Urgent / background job queues | CPU | new | 0 fps; fewer frames a body stays frozen | 0.5 d | - | none |
| 23 | C6 Dynamic resolution (fixed max targets + viewport) | GPU | new | 0 by itself; holds a target in fights | 2-3 d | - | resolution pumping |

### Details per item

**M0 Measurement** (new). `Engine.cpp:280-296`: add the median / p99 / max of `"CPU: frame"`, `"CPU: world"`,
`"CPU: simulation"` (`Engine.cpp:137, 157, 181`) over the whole run, the sum of GPU passes, and counts of frames over
25 / 33 ms. Split the fence wait out of the `Renderer::RenderFrame` scope (the wait at `Renderer.cpp:1585` is inside
it). Add an `upload` timestamp pair around the copies (they run before the gbuffer pass and no timer covers them).
Log `gt_act_freq_mhz` every 60 frames. Add `--debug-view steps` (`VX_DEBUG_STEPS` exists, `shaders/gbuffer_world.
frag:31-33`, with no flag). Accepted when: a headless far run prints CPU p50 / p99, GPU sum and frames over budget;
the owner reads the same line after a windowed session.

**P1 Present path** (new, windowed only). `--no-vsync` in `EngineConfig::ApplyCommandLine` (`Engine.cpp:22-36`) and
a vsync checkbox in F3 (`src/main.cpp:454-458`); `FIFO_RELAXED` as an option (no tearing when on time); submit wait
at `COLOR_ATTACHMENT_OUTPUT` on a second batch that holds only the present, HUD and ImGui passes (a wait holds back its
whole batch at that stage), with the swapchain transition's source stage to match (`Renderer.cpp:1649, 1674`,
`Resources.cpp:31-33`); `set_desired_min_image_count(3)` (`Swapchain.cpp:136-151`). Measured by the owner: F3 fps and
the `Swapchain:` log line (image count, mode) with vsync on / relaxed / off. Validation on the windowed path.

**G1 Edge-fog ray end** (new). `gbuffer_world.frag:18` traces to `tMax = 1.0e9`; composite fades a surface fully to
`SkyColor(rd)` at horizontal distance R (`composite.frag:299-303`, R = `jitter.w` set at `Renderer.cpp:1134-1139`).
Pass `tMax = R / (voxelSize * max(length(rd.xz), 1e-6))` when `jitter.w > 0`: a ray past R misses, lighting returns
at once for it (`lighting.frag:61-62`), and no shadow or AO ray is traced. About 28 % of the 192 m window lies outside
the 92 m circle (e), and the rays going there are the longest grazing ones. Risk: the sky path
(`composite.frag:237-242`) may differ from `SkyColor` (sun disc) and particles beyond R are no longer hidden by
terrain; check the far screenshot at low sun. Measured: far medians, far screenshot diff; near unchanged. Built in `[wp-4]` card 4 (`VxEdgeFogTMax`); measured: far gbuffer 12.18 -> 11.27 ms, lighting 6.63 -> 5.82 ms,
composite 1.00 -> 0.87 ms; near gbuffer 6.22 -> 6.12 ms, lighting 8.86 -> 8.81 ms (-0.6 to -1.6 %); far and near
screenshots equal (4 pixels of 921 600 differ, by at most 4 / 255) (m, headless, two runs each).

**G3 AO any-hit** (new; re-estimated after review). `lighting.frag:178` passes `anyHit = !emissive`. In
`VxTraceScene` that flag changes one thing: after a world hit, any-hit returns before `VxTraceInstances`
(`trace.glsl:387-392`), and inside the instance walk it stops at the first hit. The world DDA finds its first hit
either way, and `HitEmission`, which G3 keeps, is part of the measured 1.5 ms for `--no-emissive` (ROADMAP
"Performance and measured values").
So the saving is the instance BVH walk (clipped to `tBest`) after a world hit: on the idle far view the BVH holds a
handful of objects, est. 0-0.3 ms. It pays off in fights with many rubble and server bodies. Always any-hit, keep
`HitEmission(hit)` for whatever was hit. Risk: emission picked up through a rubble piece in front of a glowing voxel,
first rather than nearest emitter among instances. Measured: M0's BVH leaf-visit counter (lod.md "Distance budgets
(lighting and instances)", shadow-BVH membership) on the far
view and in a `--stress-fx` or `--collapse` scene; lighting median both ways; screenshot next to the lava pit. Built
only if the counter shows instance visits matter.

**S1 Render scale** (existing). `--scale 0.5` (`Engine.cpp:29`), default 0.6 (`Renderer.cppm:23`): 640 x 360 is
0.69 of the pixels of 768 x 432 and every pass scales with pixels. The upscale is bilinear (`present.frag:20`).
Recommended as a preset for integrated GPUs until C5. Measured: far and near medians at 0.5 vs 0.6; screenshots.

**G2 Grid addressing** (new). `shaders/shared/trace.glsl:223` computes
`(((gridMin + cc) % gridSize) + gridSize) % gridSize` on every grid step (six integer modulos by a non-constant,
several ALU ops each on Gen9, e). Compute `phase = ((gridMin % gridSize) + gridSize) % gridSize` once before the loop
and use `w = phase + cc; w -= (w >= gridSize) ? gridSize : 0` (exact because `cc` stays in `[0, gridSize)`). The file
is shared with C++, so `ViewDistance.ColumnSkipMatchesTheTraversalWithoutIt`, `World.WindowSizeNeedNotBePowerOfTwo`
and the `Trace.*` tests cover it. Measured: medians, `INTEL_DEBUG=fs` instruction count. Built in `[wp-4]` card 5
(guarded by `World.RaycastAfterAWindowMoveMatchesTheReference`, which passed before and after); measured: far gbuffer
11.27 -> 10.62 ms, lighting 5.82 -> 5.72 ms; near gbuffer 6.12 -> 5.96 ms, lighting 8.81 -> 8.64 ms (m, two runs
each, on top of G1); instructions (SIMD8, static) `gbuffer_world` 870 -> 879, lighting 3863 -> 3891 (the phase
before the loop is counted once, the saving is inside the loop: Mesa's cycle estimate 177 876 -> 176 284 and 952 987
-> 948 095), spills unchanged (0 and 9:3); screenshots equal to those before G1.

**T1a Worker priority and cave throttle** (new; keeps the CLAUDE.md lesson that 2 jobs per worker starved
streaming). World workers at lower priority (`SCHED_BATCH` / `setpriority` in `WorkerLoop`); after `World: surface
filled`, cave rows limited to about two workers' share of `m_MaxJobs` (`World.cpp:145`, decided in `SubmitJobs`);
surface loading unchanged. Evidence of preemption: recentre is 0.16 ms of thread CPU time at the median but 1.3-2.3 ms
of wall time at the maximum in `--fly` (view-distance history [stage-1.md](../history/view-distance/stage-1.md),
"Acceptance, measured"). Measured: `--fly` and `--climb` gate lines unchanged,
recentre max lower, GPU medians during the climb, `gt_act_freq_mhz` samples.

**T1b Jolt threads 1-2** (new, deferred). The draft argued "the client simulates few bodies, rubble capped at 192".
That is wrong today: the 192 cap and the lifetime apply only to `Debris` entities, which are pieces under
`debrisBodyVoxels` (`Scene.cpp:222`, `Scene.cppm:114-119`), while every island becomes rubble (`Blast.cpp:225-234`);
offline, the local `Simulation` is also the authority and simulates every body, and shred.md stage 1 frees many more
large pieces. So T1b is a **session-client setting only**, taken after shred.md stage 1e gives all rubble a global
cap, and only if a fight measurement (`--collapse` or `--stress-fx`: physics step p99 with 1-2 threads vs hw-1)
shows no loss. Offline keeps hw-1 Jolt threads.

**H1 Half-resolution lighting** (planned, needs its own design note first: it changes history formats). Trace and
accumulate at 384 x 216; upsample inside composite's `FilteredLighting` (`composite.frag:35-73`), which already
weights by depth and normal, so no extra pass. Saving (e) = about 0.75 x the lighting time left when H1 lands, minus
0.3-0.6 ms of upsample: from today's 7.3-9.3 ms that is 4-6 ms; after G1, G2 and L1 (far lighting about 5.2 ms, e)
it is about 3.5 ms.
History at half resolution (count R8 encoding, notes/graphics.md "Invariants"). Measured: lighting and composite medians far and
near, far and probe screenshots, a moving-camera check.

**L1 Distance budgets** (built 2026-12-07: lod.md "Distance budgets (lighting and instances)", with the settings, the
measurements and the look; view-distance.md stage 4 gate: "lighting -2 ms facing a hillside, no change on a near
view", to be measured on the UHD 620 by the owner). The leaf-visit counter was not built; `--no-caster-budget`
measures the caster prefix (0.01 ms on the far view). Far lighting now settles over about 96 frames, not 48.

**B1 Lighting trace call site** (new). `lighting.frag` inlines `VxTraceScene` three times (:152 sun, :178 AO, :239
point light); each copy carries `VxTraceWorld`, `VxTraceInstances` with `uint stack[32]` (`trace.glsl:46, 314`) and
`VxTraceChunk`. Build up to three ray descriptors and run one call in a loop, keeping the RNG draw order. Stack 16:
`BuildBvh` splits at the median, so 16 entries cover more than 30 000 instances; the overflow guard (`trace.glsl:335`)
stays. Measured: `INTEL_DEBUG=fs` (spills, SIMD width), lighting medians, `Trace.InstancesThroughBvhMatchBruteForce`.

**U1 Uploads** (new). Up to 128 chunk uploads per frame (`Renderer.cppm:42`) = 4.73 MB staged and copied on a UMA GPU
(`Renderer.cpp:953-971`); every edit re-uploads whole chunks. Add the timer (M0), then a byte budget nearest-first
when there is no backlog, then block-range uploads for edited chunks. The budget is sized from two measurements:
`--fly` (streaming) and shred.md stage 0's per-blast log (edited chunks and upload bytes per cast, est. 10-20 chunks =
0.4-0.75 MB for a blast that frees a tower), checked against fx-budget's 1 ms upload cap (fx-budget.md "Targets") at 10
casts/s. Measured: upload timer and max uploads per frame in both; `chunkUploadsPending` must drain.

**B2 History fetches** (new). The reprojection loop issues four `texelFetch`es per tap for 4 taps
(`lighting.frag:102-118`), skipped pixels included. `textureGather` for previous depth and count, one bilinear fetch of
`u_PrevLighting` when all four weights are valid. Measured: lighting median, moving-camera trails.

**C4, C3, C5** (planned ideas, each needs a design note): ROADMAP's list of known costs of 2026-11-12 and ROADMAP
"Later", rendering. C4's first step (step
counter `hit.steps` only in a debug variant, `trace.glsl:141, 219, 325`) is cheap and can be tried with B1. C3 must
be conservative and is tested on the CPU twin (hits equal with and without the start offset).

**B5, A5, B4** (settings or experiments): only after L1, because L1 already takes the far share of what they save;
A5 keeps period 2 inside any point light's radius (`lighting.frag:197-223`) or flashes smear.

**X1 Particles** (fights, with fx-budget): full `std::sort` of all live particles each frame (`fx/internal/
Particles.cpp:358`), a `std::function` solid query per colliding particle, est. 4-5 ms with the 32 768 pool full
(fx-budget.md "Where one blast costs time today", row 5). fx-budget stage 1-2 already shrinks the pool to 8192; do
this only if `--stress-fx` shows particle CPU over 1.5 ms after that (fx-budget.md "Decision", rejected stateless
GPU particles).

**X2, F1, I1, J1** (CPU, small): X2 skips collider wake queries for chunks farther than `dropRadius` from every focus
and frozen body (`physics/internal/Terrain.cpp:581-592`). F1 adds `Renderer::WaitFrameSlot()` before `PollEvents`
(input is sampled at `Engine.cpp:139-147`, the wait comes after all CPU work). I1 keeps a per-tick previous pose and
draws `mix(previous, current, StepAlpha)`; today `GatherInstances` draws `transform.current` and only the player uses
`StepAlpha` (`src/main.cpp:338`). J1 splits the single FIFO job queue (`Jobs.cpp:82-88`) so collider cooks and island
retries do not wait behind up to 56 generation jobs.

**Blast spikes** are owned by shred.md, but they are what the owner feels as low frame rate in a fight, so this
draft depends on them: offline (today's game, where the client is the authority) one cast costs est. 5-20 ms of
main-thread CPU in one frame (carve, island search est. 4-12 ms optimised (fx-budget.md "Where one blast costs
time today", row 1), face flood 0-6 ms,
`ClearMask`, rubble bodies, uploads), over fx-budget's 4 ms destruction cap by itself; a session client pays est.
0.5-3 ms per cast (shred.md, "Budgets", client table). shred.md stage 0 logs a per-blast total (CPU ms, edited chunks,
upload bytes) and **lands the safe speed-up now**: gathering the box by chunk instead of `GetVoxel` per voxel
(`voxel/internal/Connectivity.cpp:205-211`; keeps labels and order). Skipping the search when the carve removed few
voxels is **not** safe (one removed voxel can free an island). The fight gate (ROADMAP M2's fight acceptance) cannot be judged until
that log and fx-budget's `--stress-fx 10` exist; U1 is sized from them.

## Stages

| # | Built | Accepted when | Effort (e) |
|---|---|---|---|
| 1 | M0 measurement. **Built** (`[wp-4]` cards 1-2): the `Perf:` line, the fence wait timer, `GPU upload`, `GPU clock:`, `--debug-view`, the per-run log file; baselines in "Where the frame goes today" | Headless far / near runs print CPU p50 / p99 / max, GPU sum, frames over 25 / 33 ms, upload ms; numbers recorded in this doc. Met (m): far CPU p50 20.83 ms, p99 22.91-23.12, GPU sum 20.8 ms (18.2 ms after G1 + G2), upload 0.00 ms; the owner's windowed `Perf:` line is check 18 | 0.5 d |
| 2 | P1 present path. **Built** (`[wp-4]` card 3): `PresentPreference` (FIFO_RELAXED default, `--present`, `--no-vsync`), 3 images, the acquire wait at colour output, `TransitionAcquiredImage`. Review fix: a semaphore wait holds back every command of its batch at its stage, so one batch still made the offscreen passes' colour writes wait; the frame is now two batches in one `vkQueueSubmit2` (uploads through TAA wait for nothing; present, HUD, ImGui and the screenshot copy wait for the image at colour output and signal `renderFinished`; the fence covers both). The acquire stays before recording (CPU side) | Owner: windowed fps with vsync on / relaxed / off recorded with the `Swapchain:` line; validation clean. Waiting for owner check 18 (headless cannot present) | 0.5 d |
| 3 | G1 + G2. **Built** (`[wp-4]` cards 4-5) | Far median at least -1.5 ms in total, near unchanged within 5 %; far and near screenshots equal; `Trace.*`, `ViewDistance.*` green; both headless runs exit 0. Met (m): far gbuffer 12.18 -> 10.62 ms, lighting 6.63 -> 5.72, composite 1.00 -> 0.87 (-2.6 ms in total); near gbuffer 6.22 -> 5.96 (-4 %), lighting 8.86 -> 8.64 (-2.5 %); screenshots equal (4 of 921 600 far pixels differ, by at most 4 / 255; near none); the suites and validation runs green | 0.5-1 d |
| 4 | S1 preset + T1a | Scale 0.5 offered as the integrated-GPU default (owner decides); `--fly` and `--climb` gates pass, GPU medians during the climb within +0.5 ms of a filled window | 0.5 d |
| 5 | L1 = lod.md stage 1 (its debris threshold made presentation-only, shred.md Part 3). **Built** 2026-12-07 for lighting and instances (cleanup.md P4); the debris and particle part is not | lod.md's criteria (lighting -2 ms facing a hillside, no change near). On the Windows test PC (m): far lighting -0.59 ms (-52 %), near -0.06 ms; the UHD 620 measurement is the owner's | 2 d |
| 6 | H1 half-resolution lighting | Far frame <= 16.7 ms GPU at scale 0.6; near lighting -3 ms; screenshots reviewed by the owner | 3-5 d |
| 7 | B1, B2, U1, then C4 / C3 / C5 by measured need; G3 and T1b once a fight scene (`--stress-fx` / `--collapse`) exists | each: its own measurement above shows the saving; otherwise reverted | 1-2 weeks |

Expected path on the far view (e, midpoints, each item applied to what the earlier ones left; today gbuffer 12.2,
lighting 7.3, composite 1.3, TAA + present about 0.65 ms):

| After | gbuffer | lighting | Frame |
|---|---|---|---|
| today | 12.2 | 7.3 | 21.5 |
| stage 3: G1 (gbuffer -1.0, lighting -0.4), G2 (-0.5, -0.25) | 10.7 | 6.7 | about 19.4 |
| stage 5: L1 on what G1 left (lighting -1 to -2) | 10.7 | about 5.2 | about 17.9 |
| stage 6: H1 = 0.75 x 5.2 - 0.45 upsample | 10.7 | about 1.75 | **about 14.5 (14-15.5)** |

Stage 6's acceptance (far <= 16.7 ms) holds with about 2 ms of margin (e). After it, most of the far frame is gbuffer
(about 10.7 of 14.5 ms), which only G1, G2 and C3 / C4 touch; lighting items (B1, B2, A5, B4, G3) are then worth a
quarter of their listed saving. Stage 4's scale 0.5 alone reaches about 15-16.5 ms at once.

## Point lights

The game adds lights at any distance: 25 room lights near the village plaza and 29 in the goblin mine
(`BuildSettlementLights`), plus template and effect-site lights, 52 shadowed lights in one frame at most. Before
2026-12-01 the lighting pass looped over all of them for every pixel. Now the renderer gives it only the lights
that can light the screen (`graphics::SelectShadowedLights`): a light whose sphere lies outside the view frustum
is left out, and at most `RenderSettings::maxLights` (32, `--max-lights N`) of the nearest stay. A light outside
the frustum lights no pixel on screen, so the picture does not change. A light with a reach (`PointLight::reach`, 35 m in
the goblin mine) is also left out past it, after a fade over the last 6 m. The `Lights:` exit line gives the counts.

Measured on the UHD 620 (headless, 1280x720, one run each, 2026-12-01; the live server had 0 clients):

| Run | Lights in the pass, p50 / max | lighting before -> after | GPU sum before -> after |
|---|---|---|---|
| Dungeon (`--frames 2400 --goblins`) | 52 -> 12 / 17 | 14.72 -> 13.05 ms | 23.32 -> 21.68 ms; frames over 25 ms 180 -> 75 |
| Village start (`--frames 900`) | 52 -> 0 / 6 | 8.22 -> 6.59 ms | 19.05 -> 17.43 ms |

What is left in the dungeon (same day, after): `--max-lights 0` gives lighting 9.57 ms and `--no-light-shadows`
10.17 ms. So the point-light shadow ray costs about 2.9 ms and the loop over 12 lights about 0.6 ms. The other
9.6 ms are the sun and ambient rays in the cave: no light cap reaches the village's 8-9 ms. The next steps there
are B1 (one trace call site) and L1 (light shadows beyond D).

## Lighting history

The lighting pass keeps up to `RenderSettings::lightingHistory` (24) frames per pixel, and with the checkerboard a
settled pixel traces every other frame, so a change of light takes about 48 frames to settle. A moving body's shadow
on still ground is such a change: the ground's history still held the shadow after the body had gone, a dark smear
behind every walking figure, worst under a strong point light (the owner's playtest of 2026-12-05). The history
check (depth and normal of the reprojected tap) cannot see it: the ground itself did not move.

Since 2026-12-05 the renderer marks where objects moved: every instance whose transform differs from the last
frame's adds its box (grown by last frame's box unless the centre jumped more than 2 m, a teleport) to
`graphics::MotionVolumes`, which keeps the last 12 frames as spheres (tests `Motion.*`). A sphere merges into the one
it grows least while the merge stays within 1 m (the bones of one figure become one sphere); at most 16 spheres are
kept, and when they are full a merge may grow to 1.5 m, else the sphere farthest from the camera is dropped (never a
giant sphere over spread-out movers). `graphics::PairMotionWithLights` pairs each sphere with the shadowed lights
whose range it meets (at most 32 pairs). `lighting.frag` ("Motion") cuts the history of a pixel to `motionHistory`
(3) frames when a sphere is within 0.5 m of it (the body's own surface and its contact occlusion), on its ray to the
sun, or on its segment to a paired light in range. Such a pixel keeps the 8x8 checkerboard (it traces every other
frame), so what the body left behind fades within the 12 marked frames. Nothing moved: the pass does one test and
nothing else, and the settled picture does not change (`--ghost-test --night` with and without `--motion-history 0`:
the walk frame loses the dark trail behind the figure's feet; the still frames differ by PSNR 49 dB, noise only). The
cost is more noise inside the marked places while things move (3 frames instead of 24, the spatial filter widens
there); `--motion-history N` sets the frames (0: off). Not covered: a shadowed light that moves (none today; the game's
moving lights are effect lights without history).

Measured (2026-12-05, the Windows test PC's GPU, not the UHD 620; lighting pass medians, `--motion-history 0`
against 3): G21's far camera 1.05 -> 1.13 ms, `--camera probe` (a walking figure in view) 1.66-1.68 ->
1.71-1.73 ms, `--figures 10` (ten walkers in view) 1.89 -> 2.06 ms; 16 spheres were in use in each view. The cost is the per-pixel sphere loop (contact
and sun tests), not the light pairs: grouping a figure's bones into one sphere took the probe view from +0.10 to
+0.05 ms. The UHD 620 cost is not measured yet (estimate: about twice these deltas).

## Shader review of 2026-12-14

Every shader in `engine/shaders/` was read for its cost on the UHD 620 and the GTX 1650. G1, G2, L1, the light
selection ("Point lights") and the motion spheres already removed the large costs. Three code candidates were left. Each
was built as a separate `.spv` and measured against the unchanged shaders, in the same run, with G21's far camera and
`--camera probe` (1200 frames, median of the last 120). Machine: the Windows test PC's GPU ("Intel(R) Graphics"), not
the UHD 620.

| Candidate | Far gbuffer / lighting (ms) | Near gbuffer / lighting (ms) | Result |
|---|---|---|---|
| Unchanged shaders | 0.89 / 0.65 | 1.11 / 2.05 | the reference |
| B1: one trace call site in `lighting.frag` for the sun, light and ambient rays (`[[dont_unroll]]` loop, less code) | 0.89 / 0.93 | 1.11 / 2.86 | +43 % / +40 % lighting: rejected (the compiler lost the per-ray constants) |
| B2: `textureGather` for the history depth and count in `lighting.frag` | 0.89 / 0.66 | 1.11 / 2.07 | no change: rejected |
| No step counter in `VxTraceWorld` (first step without the counter test) | 0.96 / - | 1.20 / - | +0.07 / +0.09 ms gbuffer: rejected |
| The water column probe of `[water-1]` ([water.md](water.md)), on these views with no water | 0.89 / - | 1.12 / - | +0.00-0.01 ms |

Where the near lighting pass goes (one run per flag, noise about +-0.15 ms; estimates from differences): sun shadows
about 0.43 ms (`--no-shadows` 1.62 ms); the ambient ray about 0.6 ms (`--no-ao --no-emissive` together 1.13 ms against
1.77 ms; each alone saves nothing, because the ray is traced while either is on); light shadows about 0.13 ms (6 lights
in the pass); motion history about 0.10 ms; `--no-checkerboard` costs +1.09 ms (the 8x8 tile pattern stays).

Result: no shader code change lands from this review. What is left is design work, in this order: H1 (half-resolution
lighting; the ambient and sun rays are 1 ms of the near 2 ms), S1 (render scale), then G3 (an any-hit ambient ray) after
the fight measurement.

## Rejected or low value now

| Item | Why |
|---|---|
| Shorter sun shadow rays (`VX_SHADOW_DISTANCE = 1e4`, `lighting.frag:28`) | Rising rays already end above the content top and skip air by column / region prisms; 0-0.4 ms (e) for lost mountain shadows at low sun. |
| Coherent AO directions per 2x2 quad | -0.3 to -1 ms (e) for structured noise the 3x3 filter cannot remove. |
| Moving gbuffer / lighting to compute | `DescriptorWriter` has no storage-image writer (notes/graphics.md "Traps") and register pressure stays the same. |
| Per-pixel checkerboarding | No gain on Intel (CLAUDE.md lessons); the 8x8 tile pattern stays. |
| HUD work | 0.01 ms ([game-ui.md](game-ui.md) "Rendering and cost"). |
| More sky-pixel work | Sky pixels already return early in lighting (`lighting.frag:61-62`) and in the trace; G1 is the only sky-related win. |
| A tile or cluster light list | After the frustum selection ("Point lights") the loop costs about 0.6 ms in the dungeon; the shadow ray, not the loop, is the cost. |
| One trace call site for all lighting rays (B1, shader review of 2026-12-14) | Measured +40 % lighting: the compiler loses the per-ray constants. |
| `textureGather` for the lighting history (B2, same review) | Measured no change. |
| No step counter on the first trace step (same review) | Measured +0.07 to +0.09 ms gbuffer. |
| ImGui `NewFrame` / `Render` when hidden, `World::Stats` scans, `SubmitJobs` column scans, per-frame vector reallocations | Each under 0.1 ms (e); fold into whatever touches the code next. |

## Open questions (each with a recommendation)

Questions 1 and 3-5 were decided by us in the project review of 2026-11-17 (section 6.2), taking the recommended
answers; the owner may veto. Question 2 is the owner's look call.

1. **Vsync default on the UHD 620?** Recommendation: `FIFO_RELAXED` when available, FIFO otherwise; a vsync toggle in
   the pause menu later (game UI is HUD, not ImGui). *Decided by us (review 2026-11-17): `FIFO_RELAXED` preferred,
   with a FIFO fallback.*
2. **Render scale 0.5 as the integrated-GPU default until TAA upsampling exists?** Recommendation: yes, after you look
   at a 0.5 vs 0.6 screenshot pair; keep 0.6 for the GTX 1650. *Open: the owner decides from the screenshot pair;
   0.6 stays the default until then.* Screenshot pair taken at `[wp-4]` card 2 (far view, 0.5 / 0.6); the owner's look decides.
3. **Accept the slight emissive change of G3** (glow seen through a rubble piece)? Recommendation: decide only after
   the fight measurement; on the idle view it saves 0-0.3 ms (e), which is not worth a visible change. It is visible
   only next to emitters. *Decided by us (review 2026-11-17): G3 only after a fight measurement.*
4. **Half-resolution lighting (H1) before or after lod.md stage 1?** Recommendation: after; L1 is designed and smaller,
   H1 needs a design note and changes history formats. *Decided by us (review 2026-11-17): H1 after L1.*
5. **Target for the far view on the UHD 620**: 60 fps (16.7 ms) or a stable 30 / 45 fps? Recommendation: a stable 16.7
   ms on the near view and under 20 ms far, with FIFO_RELAXED; fights are judged by fx-budget's own gate (no more
   than a fixed margin below idle, ROADMAP M2's fight acceptance). *Decided by us (review 2026-11-17): 16.7 ms near
   and under 20 ms far.*
