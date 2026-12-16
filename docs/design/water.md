# Water: a moving surface that shows its bed in the shallows

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[perf|perf]] · [[land|land]] · [[ambient|ambient]] · [[spread|spread]]

| | |
|---|---|
| Status | `[water-1]` built 2026-12-14: the water column probe, the bed in the shallows, the depth tint, `--camera lake`, gate G36 (the owner's check 77). `[water-2]` built 2026-12-15: the view under water, `--camera underwater`, gate G39 (the owner's check 84). |
| Decided | - The owner, 2026-12-14, verbatim: "plan rendered pass with filter when player camera in water" (`[water-2]`).<br>- The owner, 2026-12-14: a water surface that moves, reflects, is slightly transparent, with a depth tint and a shore fade; a cheap path on the UHD 620 and a measured cost; presentation only.<br>- Us (this design): water stays an opaque voxel for every ray. The G-buffer pass finds the water column under each water pixel, and the composite pass shows the bed through it. No new pass, no new target, no second ray. |
| Next | `[water-3]` only if the owner asks: terrain in the reflection, foam at the shore line. |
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
| `FrameUniforms` | `underwater` after `lightFloor`; `effectLights.zw` the lamp glows | `LayoutContract.FrameUniformsMatchTheGlslBlock` |
| The skip id | `VX_SKIP_ID` (GLSL), `voxel::TraceScene::skipId` (C++); 0 in air; objects never skip | `Trace.SkipIdSeesThroughTheCamerasWater` |
| The primary ray in a liquid | `VxTraceLiquid` == `voxel::TraceLiquid` | `Trace.LiquidRayEndsAtTheBedOrAtTheSurface` |
| `voxel::LiquidMasks` | 36 words for each slot, `VX_LIQUID_STRIDE`, binding 13 `u_Liquid` (`VX_LIQUID_WORD`); they change no hit | `Trace.LiquidMasks*`, `LayoutContract.WordBuffersAreTightlyPacked` |
| The camera's state | One change of side at a surface, the eye clear of it, the level under rock, the daylight and lamp shares | `CameraWater.*`, `WaterGlows.*` |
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

### The view under water

The same PC and picture size, 2026-12-15: 1200 frames, the median of 120 frames, the better of 2 runs (3 for the view
from air). Other work shared the machine, and its power limit slowed some runs by 2 to 3 times in all passes at once.
Not measured on the UHD 620. Estimate about twice these values there.

| View | gbuffer (ms) | lighting (ms) | composite (ms) |
|---|---|---|---|
| `--camera lake`, from air, before / after this stage | 0.77 / 0.74 | 1.37 / 1.32 | 0.29 / 0.28 |
| G21 far, from air, before / after | 0.77 / 0.76 | 0.55 / 0.54 | 0.17 / 0.16 |
| G21 near, from air, before / after | 0.12 / 0.14 | 0.41 / 0.45 | 0.23 / 0.25 |
| `--camera underwater` | 1.16 | 2.92 | 0.24 |
| the same, `--no-water-depth` | 0.94 | 1.24 | 0.17 |
| `--camera underwater-up` | 0.32 | 1.53 | 0.16 |
| the same, `--no-water-depth` | 0.63 | 0.48 | 0.18 |
| `--camera underwater-deep` | 1.21 | 1.09 | 0.14 |
| `--camera flooded-cave` | 0.96 | 3.98 | 0.32 |
| `--camera cave`, the same place dry | 0.68 | 2.59 | 0.25 |

- From air the differences have both signs and are in the spread of the runs (near: 0.12 to 0.37 ms in gbuffer).
- Without the liquid masks, `underwater` took 5.48 + 10.57 ms and `underwater-up` 5.18 + 14.46 ms (gbuffer + lighting).
- CPU: the tracker's step for each frame takes 8-12 us (p50) in a lake and 41-65 us in the flooded cave with 8 lamps.
  In air it only looks for water at the eye.
- Memory: 1.7 MB on the GPU for the masks.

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
- `Shredborne --headless --validation --frames 300 --land assets/world --camera underwater --screenshot g39.png` (gate
  G39, tier quick). The camera is 1.5 m under the nearest water that is 2.8 m deep or more. The log line `Water: camera
  under water, D m under the surface, S of 64 view rays through the water to a surface` needs D >= 1 and S >= 32.
- `--camera underwater-up`, `underwater-deep`, `water-cross` and `flooded-cave`
  ([docs/verify.md](../../../docs/verify.md)) show the surface from below, deep water, the crossing and a flooded room.
- Windowed (the owner, [docs/owner-checks.md](../../../docs/owner-checks.md) check 77, and check 84 for the view under water): the waves move, the shore
  does not flicker, the look with and without `--no-water-depth`, the frame time at a lake on the UHD 620.

## The view under water (`[water-2]`)

A camera in water draws the frame from inside the water. The bed, the banks and the things in the water are lit and
fade into blue-green with distance. The water's surface shows the sky and the land over it. Lamps glow. The rule is
per frame: a whole frame is drawn from one side of the surface.

### Which side (CPU, each frame)

`voxel::CameraWaterTracker` (`vortex.voxel:camerawater`, no GPU) reads the voxels at the camera's eye. The engine
calls it just before it builds the frame input.

1. The eye is in a liquid when its voxel is a liquid that does not glow. Lava never counts.
2. The tracker walks up the column to the first other voxel (at most 512 voxels). Air there is a surface. Rock there is
   no surface: the level of the open water the camera came from stays, so a flooded tunnel keeps its depth.
3. Within 2 cm of an open surface the side of the last frame stays. An eye that stands at the water line does not
   flicker.
4. **No split frame.** The tracker returns the eye to draw from. It keeps this eye away from an open surface by the
   distance from the eye to a corner of the near plane (`graphics::NearPlaneReach`, plus 5 mm). So the surface never
   cuts the near plane. The eye makes one step of about 2 x that distance when it changes sides.
5. The daylight share says how much of the sky reaches the camera. 16 rays go up through the water in a cone; 2 of
   them are traced again each frame and the share follows in 0.4 s. It is 0 in a flooded cave, so the water there does
   not shine like a lake.
6. At most 8 lamps near the camera glow (`graphics::SelectWaterGlows`, 16 m). One ray for each lamp says whether rock
   hides it; the glow follows in 0.15 s.

### What the shaders get

`FrameUniforms::underwater`: x the id of the liquid (0 = in air), y metres from the eye up to the level, z the daylight
share, w metres from the eye down to the bed. `effectLights.z` and `.w` give the count and the first record of the lamp glows in `u_Lights`.

### Shader variants

Three passes have a second shader for a camera under water: `gbuffer_world_water.frag`, `lighting_water.frag` and
`composite_water.frag` (`#define VX_UNDERWATER`). The CPU selects them for each frame. The shaders for a camera in air
do not hold the code, so they cost the same as before. `particles.vert` and `present.frag` have one uniform branch.

### Rays through the water

- **The skip id** (`VX_SKIP_ID`, `shared/trace.glsl`). A world voxel of this id does not stop a ray, and a chunk full
  of it is one step. It is the constant 0 in the shaders for air and `underwater.x` in the variants. Objects never
  skip. The sun, sky, lamp and reflection rays of the lighting pass use it: the bed is lit through the water.
- **The primary ray** (`VxTraceLiquid`, C++ `voxel::TraceLiquid`). It starts in the water and ends where the water
  ends: on the bed, a wall, or on air. On air it reports the water's own surface, seen from below. The ray stops at
  36 m, where the water has taken 98 % of the light.
- **The liquid masks** (`voxel::LiquidMasks`, buffer `u_Liquid`, 144 bytes for each chunk slot, 1.7 MB in all). Water
  is solid in the occupancy pyramid, so without the masks each metre of water costs 8 steps. The masks name the 8^3
  cells and the 4^3 blocks that hold nothing but air and water, and those that are full of water. A ray crosses these
  in one step. The renderer builds the masks when it uploads a chunk, for one liquid id. Only the `*_water.frag` passes
  read them.

### The surface from below

The G-buffer holds the surface. The lighting pass traces one more ray from it: refracted inside the Snell window (48.6
degrees from straight up), mirrored outside it. It lights the point that this ray finds in place of the pixel's own.
So the window shows the real bank, the cave ceiling or a lamp over the water, and outside it the surface mirrors the
bed. Where the ray meets only sky, composite draws the sky. The waves bend the whole picture
and the Fresnel term closes the window at its edge. The G-buffer writes the motion of the picture, not of the
surface: the mirrored bed stands at one fixed point behind the surface (for a level bed), and the window's picture is
far away. So the lighting history (8 frames here) and TAA keep the picture sharp while the camera moves.

### The water between

`include/underwater.glsl`, in place of the air's fog:

- Light loses `exp(-extinction * d)` for each channel over d metres, red first.
- Daylight loses less for each metre of depth, because it comes from above and scatters forward. The light that the
  water sends to the eye has a closed form along the ray: bright toward the surface, dark downward.
- The light floor ([exposure.md](exposure.md)) lights the water too, 2.5 times as strong. In a dark flooded cave this tells near walls from
  far ones.
- A lamp's glow is the closed form of the inverse square along the ray, dimmed by the water.

### The wobble

`present.frag` moves the picture with two slow sine waves, under 2 output pixels at 720 lines. The HUD stays still.

### The cheap path

`--no-water-depth` takes away the extra ray at the surface, the waves on it and the wobble. The surface then shows
the plain sky in the Snell window, by the daylight share, and the lit water outside it. The fog and the skip id stay: without them the picture is not usable.

### Crossing the surface

The lighting history and TAA are not reset. The lighting pass rejects a history whose depth or normal does not match,
and TAA clamps the old colour to the new neighbourhood. A reset would give one noisy frame.

## The player in water (the facts today)

The rule is [swimming.md](swimming.md) (`[swim-1]`, `sim::StepPlayer`, player rule 11).

| Question | Fact |
|---|---|
| Does the player step know water? | Yes: `sim::PlayerWaterAt` reads the feet's column. Liquid still has no collider (`voxel::kNonColliderFlags`). |
| Does a player float? | Yes, from 1.25 m of water on. The eye is then 0.32 m over the surface. |
| Can a player swim or dive? | Yes. Forward follows the look under water, Jump goes up. |
| How fast is a swimmer? | 2.47 m/s, 3.5 m/s with Run. A wader is between that and the land speed. |
| Can a player get out? | By a slope, or with Jump held toward a bank at most 1.125 m over the water. A Lift zone, a rope and the Meteor Leap also work. |
| Is there breath or drowning? | Yes: 20 s of breath, then 10 health a second ([swimming.md](swimming.md) "Breath"). |
| Does water break a fall? | Yes. It slows the player; `sim::FallDamage` uses the landing speed on the bed. |

The limits for level design are in [swimming.md](swimming.md) "Limits for level design".

## Stages

| ID | Stage | State |
|---|---|---|
| `[water-1]` | The column probe, the bed in the shallows, the depth tint, `--camera lake`, gate G36 | built 2026-12-14 |
| `[water-2]` | The view under water: the camera's state, `FrameUniforms::underwater`, the skip id in the traversal, the water fog and the Snell window in composite, the wobble in present, `--camera underwater`, gate G39 | built 2026-12-15 ([history](../history/water/water-2.md)) |
| `[water-3]` | Terrain in the reflection (a short screen-space march), foam at the shore line, caustics on the bed | not planned; only if the owner asks |

## Rejected

| Item | Why |
|---|---|
| A second primary ray through the water | It doubles the trace cost on water pixels and needs a "skip this id" path in the shared traversal. The column probe gives the same picture where it matters: the shallows. |
| A separate transparent water pass with blending | A new pass and a full-screen read and write (about 0.15 ms on the UHD 620 for a blended quad, CLAUDE.md L6), and the lighting history would need a second layer. |
| The probe in the composite pass | The composite pass's 16-wide variant on Intel has no registers to spare (`ShadeLiquid` comment). The G-buffer pass already holds the traversal buffers. |
