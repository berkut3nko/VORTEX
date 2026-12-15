# Water: a moving surface that shows its bed in the shallows

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[perf|perf]] · [[land|land]] · [[ambient|ambient]] · [[spread|spread]]

| | |
|---|---|
| Status | `[water-1]` built 2026-12-14: the water column probe, the bed in the shallows, the depth tint, `--camera lake`, gate G36. The windowed look is the owner's check 77. |
| Decided | - The owner, 2026-12-14, verbatim: "plan rendered pass with filter when player camera in water" (`[water-2]`).<br>- The owner, 2026-12-14: a water surface that moves, reflects, is slightly transparent, with a depth tint and a shore fade; a cheap path on the UHD 620 and a measured cost; presentation only.<br>- Us (this design): water stays an opaque voxel for every ray. The G-buffer pass finds the water column under each water pixel, and the composite pass shows the bed through it. No new pass, no new target, no second ray. |
| Next | `[water-2]`, the view under water: planned 2026-12-14 ("Plan: the view under water"), not built. `[water-3]` only if the owner asks: terrain in the reflection, foam at the shore line. |
| Open | None. |
| Marks | **(m)** measured, **(e)** estimate. Code read at engine `a6de099`. |

Related: [notes/graphics.md](../notes/graphics.md) (passes, the G-buffer), [perf.md](perf.md) (the frame budget, the
measuring method), [land.md](land.md) (water at fixed levels: sea, lakes, rivers), [spread.md](spread.md) (liquid as
voxel ids).

## The renderer before this stage

| Fact | Where | Consequence |
|---|---|---|
| Water is an opaque voxel material with `MaterialFlag_Liquid`; the G-buffer holds a flat, static surface | `voxel::RegisterDefaultWorldMaterials`, `gbuffer_world.frag` | The lighting history, the checkerboard and the spatial filter treat water as stone. This stays. |
| The composite pass replaces the normal of a liquid top with an animated one: one octave of value noise and 4 sine ripples, each faded out before its wavelength reaches a pixel | `composite.glsl` `WaterSlope`, `ShadeLiquid` | Waves, the Fresnel term, the sky reflection and the sun glint exist. They do not change. |
| The body colour uses the view angle as a stand-in for depth | `ShadeLiquid` (`VX_WATER_DEEP`, `VX_WATER_SHALLOW`) | A pool 1 voxel deep looks the same as the sea. The shore is a hard line. |
| A second noise octave in the composite pass made the pass slower for every pixel on the UHD 620 | `WaterSlope` comment | New work must be small and must stay in the liquid branch. |

## Design

1. **The probe (G-buffer pass).** A primary ray that ends on the top face of a liquid that does not glow (water,
   not lava) calls `VxWaterColumn` (`shared/trace.glsl`). The function walks the voxel ids straight down from the
   surface voxel. It counts the voxels of the same id (at most 15, the surface voxel included) and returns the id of
   the first other voxel: the bed. It reads the grid one time for each chunk the column crosses and one id word for
   each voxel. The bed is 0 for air, for a chunk that is not loaded, for the window floor and for a column of the
   full 15 voxels.
2. **The G-buffer word.** The world uses palette 0, so bits 8-21 and 23 of the material word are free on a world pixel. A
   water pixel with a column sets bit 23 (`VX_GBUFFER_WATER`) and carries the bed id in bits 8-15 and the depth in
   bits 16-19. `VxMaterialIndex` returns the voxel id for such a word. Palette numbers stay below 16384 (bit 22 marks the world's voxels,
   design/land-detail.md).
3. **The shading (composite pass).** `ShadeLiquid` mixes the bed colour into the body colour:
   - The bed colour is the bed material's albedo times the surface's accumulated irradiance, times 0.55: a wet bed
     reflects about half of the light a dry one does.
   - The path is the light's path down to the bed (the column depth; the light is taken as straight down) plus the
     view's path back up (the column depth divided by the cosine of the refracted ray; Snell's law, index 1.33).
   - The share of the bed is `exp(-absorb * path)` for each channel, with `absorb = (2.4, 1.2, 0.9)` for each
     metre. Red goes first, so the shallows turn green-blue before they turn dark.
   - The share is multiplied by `1 - (depth / 15)^2`, so the bed is gone before the probe's limit. No line shows
     where the probe stops.
   - The ripple shading, the Fresnel mirror, the sky reflection and the glint apply on top, as before.
4. **The shore fade** follows from 3: a column 1 voxel deep shows about 55 % (red) to 80 % (blue) of its wet bed when the
   view looks down. The water line fades into the ground.
5. **The cheap path.** `RenderSettings::waterDepth` (`Feature_WaterDepth`, bit 512). `--no-water-depth` turns the
   probe off: no word carries a column and the water looks as it did before this stage.

What does not change: the simulation, the voxel ids, the wire format, `FrameUniforms`, the pass list, the render
targets. Side faces of water, liquid objects and lava keep the opaque body.

## Contracts

| Contract | Change | Test |
|---|---|---|
| `shared/trace.glsl` compiles as GLSL and as C++ | `VxWaterColumn` is in the common subset; `voxel::ProbeWaterColumn` is its C++ entry | `World.WaterColumnMatchesGetVoxel` (against `World::GetVoxel`: shallow pools, a column across a chunk boundary onto a uniform chunk, a column deeper than the probe, after a window move) |
| G-buffer attachment 0 | Bit 23 marks a water word (`common.glsl` "G-buffer") | `LayoutContract.WaterProbeConstantsMatchTheTraversal` (the probe depth fits 4 bits; the composite copy of the depth and the feature bit match C++) |
| Feature bits of `settings.x` | `Feature_WaterDepth = 512` / `VX_FEATURE_WATER_DEPTH` | the same test |

## Cost

Measured on the Windows test PC (Intel(R) Graphics, not the UHD 620; 1280x720 output, 768x432 internal), headless,
medians of the last 120 of 1200 frames, 2 clean runs each (a third pair was disturbed by other work on the machine and
is left out). The UHD 620 cost is the owner's check 77; estimate about twice these deltas.

| View | Pass | Probe on (ms) | `--no-water-depth` (ms) | Cost (ms) |
|---|---|---|---|---|
| `--camera lake` (about 60 % of the picture is water, 38 of 64 rays) | gbuffer | 0.76 / 0.75 | 0.71 / 0.73 | +0.02 to +0.05 |
| `--camera lake` | composite | 0.29 / 0.29 | 0.28 / 0.29 | +0.00 to +0.01 |
| `--camera lake` | lighting | 1.33 / 1.33 | 1.33 / 1.34 | 0 |
| G21 far and near (no water in view) | gbuffer | 0.89 / 1.12 | 0.89 / 1.11 (the shaders before this stage) | +0.00 to +0.01 |

The probe reads one grid entry and up to 15 id words for each water pixel; other up-facing pixels pay one material
read. Lighting does not change: it reads only the id. The cheap path (`--no-water-depth`) is the renderer of before.

## Checks

- `Shredborne --headless --validation --frames 300 --land assets/world --camera lake --screenshot g36.png` (gate G36,
  tier quick). `--camera lake` puts the camera at the nearest shallow shore to the spawn (water 0.5-1.6 m deep with a
  dry bank at most 1.5 m over the water). The eye is 3 m from that water toward the spawn, 2 m over the water
  or 1.7 m over the ground (the higher), pitch -0.5, looking out over the water.
- On the last frame the game casts 8 x 8 rays over the view and runs `voxel::ProbeWaterColumn` on each water top. It
  logs `Water: N of 64 view rays on water, T on its top, B of them over a bed within 15 voxels, mean column D voxels`
  and expects N >= 16 and B >= 4.
- Look at `g36.png`: the bed shows near the shore, the water darkens with depth, waves and the sky reflection show
  farther out.
- Windowed (the owner, [docs/owner-checks.md](../../../docs/owner-checks.md) check 77): the waves move, the shore
  does not flicker, the look with and without `--no-water-depth`, the frame time at a lake on the UHD 620.

## Plan: the view under water (`[water-2]`)

Today a camera inside water sees nothing useful. Water is solid for every ray, so the primary ray starts inside a
solid voxel and hits it at once (`Trace.RayStartingInsideSolidHitsImmediately`): the screen fills with the water
voxel. The player can walk into deep water (liquid has no collider, `voxel::kNonColliderFlags`), so this happens in
play. The plan has 4 parts: the camera knows that it is under water, the rays see through the water it is in, the
composite pass draws the water between the camera and each surface, and the present pass adds a light wobble.

1. **Under water or not (CPU, each frame).** The engine reads the voxel at the camera's eye (`World::GetVoxel`). It
   is under water when that voxel is a liquid that does not glow (lava is never entered alive: the camera stays
   outside it). It then walks up the column to the first non-liquid voxel (at most 64 voxels, 8 m) for the depth
   under the surface. Cost: under 1 us (e).
2. **The data (`FrameUniforms`).** One new `vec4 underwater`: x the liquid's voxel id (exact as a float, 1-255; 0 =
   not under water), y the depth under the surface in metres, zw 0. The absorption stays composite's
   `VX_WATER_ABSORB`, the same as in the shallows. The C++ mirror and `LayoutContract.FrameUniformsMatchTheGlslBlock`
   change with it (CLAUDE.md section 5).
3. **Rays through the camera's water (`shared/trace.glsl`).** `VxTraceWorld` and `VxTraceChunk` take a skip id
   (0 = none). With a skip id, an occupied voxel of that id does not stop the ray, and a uniform chunk of that id
   counts as empty. The id test reads the voxel's id only where the occupancy says "solid", and only while the
   camera is under water: the branch is uniform, so a camera in air pays one compare a ray (e). The primary ray in
   `gbuffer_world.frag` and the lighting pass's sun, ambient and light rays use the skip id, so the bed, the banks
   and anything in the water are lit as on land (the sun through the water, not blocked by it). The water surface
   is the place where the ray leaves the water: the trace reports it as a hit with a flag, so the G-buffer holds the
   surface seen from below. Its C++ twin is tested: a ray from inside a water box hits the same bed voxel as the
   same ray with the water removed (`Trace.SkipIdSeesThroughTheCamerasWater`).
4. **The filter (composite pass, uniform branch on `underwater.x > 0`).**
   - The water between the camera and a surface at distance t replaces the atmospheric fog:
     `color * exp(-absorb * t) + inscatter * (1 - exp(-absorb * t))`. The in-scatter colour is the water albedo
     times the sun and sky light at the camera's depth, darkened by `exp(-absorb * depth)`.
   - The surface seen from below: inside the Snell window (the view ray within 48.6 degrees of straight up) it shows
     the sky and the land above, dimmed by the Fresnel transmission and moved by the same animated normal as the top
     (`WaterSlope`). Outside the window it shows total internal reflection: the in-scatter colour.
   - Sky pixels (a ray that left the window through the surface) take the same rule.
   - Light shafts and caustics are left out of this stage: a caustic pattern on the bed is one more `WaterSlope`
     evaluation per bed pixel; it is `[water-3]` material if the owner asks.
5. **The wobble (present pass, uniform branch).** The upscale's texture coordinate moves by under 2 pixels with two
   slow sine waves over the screen. It costs a few ALU a pixel in a pass that reads every pixel anyway (no new pass,
   CLAUDE.md L6). Off with the cheap path.
6. **Crossing the surface.** The switch is per frame and sharp. When the eye is within 2 cm of the surface the
   previous frame's state is kept, so standing at the water line does not flicker between the two looks. The
   lighting history and TAA are reset for the first frame on each side (their reprojection is not valid across the
   change).
7. **The cheap path on the UHD 620.** The filter and the skip id are always on under water, because without them the
   picture is unusable. The Snell window and the wobble are off with `--no-water-depth` (the same setting as
   `[water-1]`). Estimated cost under water: G-buffer +5-15 % (the id reads in the water's own chunks), composite
   +0.05 ms, present +0.02 ms on the UHD 620 (e). Above water: one uniform compare in each pass, 0 ms (e).

What stays: the simulation, the voxel ids and the wire format (a session client decides "under water" from its own
world copy). No player movement change: swimming is not part of this stage. Sound under water (a low-pass on the mix)
belongs to audio.md and is not planned here.

Checks when it is built:
- `--camera underwater` (with `--land`): the camera 1.5 m under the surface of the lake that `--camera lake` finds,
  looking at the bed and up at the surface. Log line `Water: camera under water, D m under the surface, S of 64 view
  rays through the water to a surface` with D >= 1 and S >= 32. A gate after G36, with a screenshot (the bed, the
  water's fog, the Snell window).
- `Trace.SkipIdSeesThroughTheCamerasWater` and the `FrameUniforms` layout test (G2).
- The owner: walk into a lake windowed; the change at the water line, the look, the frame rate under water on the
  UHD 620 (a new row in docs/owner-checks.md).

## Stages

| ID | Stage | State |
|---|---|---|
| `[water-1]` | The column probe, the bed in the shallows, the depth tint, `--camera lake`, gate G36 | built 2026-12-14 |
| `[water-2]` | The view under water: the camera's state, `FrameUniforms::underwater`, the skip id in the traversal, the water fog and the Snell window in composite, the wobble in present, `--camera underwater` | planned 2026-12-14 |
| `[water-3]` | Terrain in the reflection (a short screen-space march), foam at the shore line, caustics on the bed | not planned; only if the owner asks |

## Rejected

| Item | Why |
|---|---|
| A second primary ray through the water | It doubles the trace cost on water pixels and needs a "skip this id" path in the shared traversal. The column probe gives the same picture where it matters: the shallows. |
| A separate transparent water pass with blending | A new pass and a full-screen read and write (about 0.15 ms on the UHD 620 for a blended quad, CLAUDE.md L6), and the lighting history would need a second layer. |
| The probe in the composite pass | The composite pass's 16-wide variant on Intel has no registers to spare (`ShadeLiquid` comment). The G-buffer pass already holds the traversal buffers. |
