# [water-2] the view under water: the plan and how it was built

[[../../design/water|water]] · [[../../ROADMAP|roadmap]]

The plan of 2026-12-14, verbatim, and the points where the built stage (2026-12-15) differs. The current system is in
[water.md](../../design/water.md) "The view under water".

## As built: what differs from the plan

1. The camera in water draws with its own shaders (`gbuffer_world_water`, `lighting_water`, `composite_water`, one
   `#define VX_UNDERWATER`). The CPU picks them. The air shaders keep the code of before.
2. The surface from below takes one more ray in the lighting pass, refracted or mirrored, and the lit point behind it
   replaces the pixel's own lighting. The plan had only a colour for the window.
3. The lighting and TAA histories are not reset at the crossing. Pixels reject their old history by depth and normal.
4. The eye stays clear of the surface by the reach of the near plane, and the state has a 2 cm hold. So one frame is
   never half in water.
5. Lamps glow in the water: at most `kMaxWaterGlows` records, a closed form of the inverse square along the ray, dimmed
   on the CPU when rock hides the lamp.
6. The daylight share comes from 16 sky rays, so a flooded cave under rock has no blue daylight in its water. The light
   floor lights the water there.
7. The view has its own extinction constants, not `VX_WATER_ABSORB`: that one is tuned for 2 m of shallows.
8. `FrameUniforms::underwater.y` is measured from the eye, and z is the daylight share.
9. The water column is searched over 512 voxels, and a ray ends after 36 m of water.
10. `voxel::LiquidMasks` and the buffer `u_Liquid` are new. The plan took one step for each water voxel. Measured, that
    made the G-buffer and lighting passes under water 7 to 10 times as slow as from air.
11. `underwater.w` holds the metres down to the bed. With it the G-buffer writes the motion of the picture mirrored in
    the surface. Without it that picture smeared while the camera moved.
12. The cheap path shows the plain sky in the Snell window. The plan had the lit water alone.

Findings of the review and of the pictures, fixed before the commit: the cheap path drew sky through rock; the Fresnel
term did not act on land seen through the surface; lamps outside the view frustum lit nothing in the water; the sun's
highlight on the bed did not lose light with depth; a chunk that is not loaded counted as air; near the critical angle
the waves' own normal left neither land nor bed, only blue (the flat surface and the ray of the shown pixel decide now).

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

## Errata

- 2026-12-15, after a second review. The motion of the mirrored bed used the distance from the eye to the surface once;
  the bed stands as far over the surface as it lies under it, so it counts twice. A wave could take its picture from a
  side face of the water. Both are fixed.
- 2026-12-15, a known limit. Where a ceiling meets the water's surface in a flooded cave, surface pixels can take the
  ceiling's light history for at most 8 frames while the camera moves.
