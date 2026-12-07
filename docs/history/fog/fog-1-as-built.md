# Fog: stage 1 ([fog-1]) as built and measured (2026-12-03)

Moved verbatim from `docs/design/fog.md` lines 391-444 at engine `1824d31` on 2026-12-07 (cleanup tour D3).
The text below is unchanged; corrections go only under "Errata" at the end.

   *As built (2026-12-03, not reviewed):*
   - Shaders: `include/composite.glsl` holds the old `composite.frag` body; `composite.frag` includes it as it is,
     `composite_fog.frag` defines `VX_LOCAL_FOG` first. `shared/fog.glsl` (GLSL and C++): `VxFogPhase`,
     `VxFogMistDepth` (the clamped mist, split at its base), `VxFogPuffDepth` (the closed-form sphere integral up to
     the surface depth, so a wall in front hides a puff). Composite adds the lobe to the fog colour of the floor and of
     the sky, the mist after the floor (its optical depth also capped at sigma_add_max x the length past the fog
     start), and the summed, capped puffs after `ApplyFog` and before the edge fog, on surfaces and on the sky.
     `particles.vert` takes the same terms (the puffs without the rectangle test).
   - `FrameUniforms` +6 members (`fogSun`, `fogMist`, `fogLocal`, `fogMap`, `fogWind`, `fogCounts`; `fogMap` and
     `fogWind` are 0 until stages 2 and 3): 33 members, `sizeof == 3 * 64 + 30 * 16` (the block had grown from the
     21 vec4 slots the design read to 24 before stage 1). Binding 11 `u_FogPuffs`, one buffer per frame in flight (8 x 48 B).
   - `vortex.fx:fog`: `fx::FogPuffs` (8 slots, the oldest replaced, 2.5 s lifetime, radius 1.5 x the blast radius
     growing by 60 %, strength in over 0.2 s and out from 0.5 s to 2.5 s, frustum culling and pixel rectangles from
     the 8 corners of the puff's box), `fx::FogStyleOf` (`default` d0 0.006 / m, `fen` 0.02 / m, `clear` 0; k 0.3 / m;
     base 1 m above the lowest water; sigma_add_max 0.017 / 0.054 / 0). The puff clock is the engine's frame time,
     so headless runs repeat.
   - `Engine::PresentBlast` adds a puff for every blast with a sphere that is not a late search, offline and in a
     session (see "Sessions" under "Rendering": the presented casts only). `Engine::SetFogStyle`: the game sets the
     default style offline and in a session; offline `--fog-style` chooses another. The game's land world puts the
     mist on its lowest lake (3.0 m), the generated terrain on its sea (y = 0); a session uses the region's sea level.
   - `RenderSettings::fogPreset` (`graphics::FogPreset`; `RenderSettings::fog`, the old on / off switch of the floor
     fog, stays): `off` picks the `composite` pipeline, `low` / `medium` / `high` the `composite_fog` pipeline. In
     a session `off` becomes `low`.
   - Not built: the Thermal smoke and the steam of magic.md "Presentation" (a puff colour per cause; a small step on
     this code, left for the review); a SIMD16 check (`INTEL_DEBUG=fs` needs Mesa on Linux).
   - Tests: `FogShading.PhaseIntegratesToOne`, `FogShading.MistBelowItsBaseIsBounded`,
     `FogShading.MistMatchesNumericIntegral`, `FogShading.PuffMatchesNumericIntegral`,
     `FogShading.OverlappingPuffsKeepTheCap`, `FogPuffs.OldestIsReplacedWhenFull`, `FogPuffs.ExpireAfterTheirLifetime`,
     `FogPuffs.RectangleContainsTheSphere`, `FogPuffs.BehindTheCameraIsCulled`, `FogPuffs.StylesAndNames`,
     `LayoutContract.FogPuffMatchesVxFogPuff`, `Blast.CueCentreIsTheBlastCentre` (a session's puff sits at the blast's
     centre within 1/16 voxel), and the changed `LayoutContract.FrameUniformsMatchTheGlslBlock` and
     `ShaderContract.*` rows.
   - `composite.frag`'s SPIR-V against the previous commit (`spirv-dis --raw-id`, debug names stripped): the same
     instructions; only the `FrameUniforms` struct type has the 6 new members and their offsets.

   *Measured (m) (2026-12-03, the stronger PC: `Intel(R) Graphics`, Vulkan 1.4, 768 x 432 internal; `GPU composite`
   median of the last 120 frames, `--frames 1200`, no validation, 3 runs each, off and low alternated):*

   | View | `--fog off` | `--fog low` | Gate |
   |---|---|---|---|
   | `--camera valley` | 0.11, 0.11, 0.11 ms | 0.15, 0.15, 0.15 ms | +0.04 ms; gate +0.08 ms: held |
   | `--camera probe` | 0.26, 0.19, 0.18 ms | 0.23, 0.24, 0.23 ms | +0.05 ms against runs 2 and 3 (run 1's `off` had a slower GPU clock: GPU sum 3.69 ms against 3.0); held |
   | `--fog-blast 8 --after-fill`, `--camera valley` | | 0.160, 0.155, 0.154 ms before, 0.182, 0.186, 0.182 ms with 8 puffs | +0.07 ms over `off`; gate +0.15 ms: held |
   | `--fog-blast 8 --after-fill`, `--camera probe-far` | | 0.218, 0.190, 0.190 ms before, 0.265, 0.236, 0.239 ms with 8 puffs | +0.05 ms over `low` idle |

   The particles pass stays at 0.00 ms in these views (no particles alive in the measured frames); the GPU sum at
   the valley view went from 2.09 to 2.13 ms. The UHD 620 numbers are still to be measured (the gates are written
   for it). Screenshots (headless, `--validation`, exit 0): the haze is 1.5-1.8 levels of 255 brighter than with
   `--fog off` towards the sun and 0.2-0.4 levels away from it (a mean over the horizon band, camera at y = 40 m,
   pitch -0.1): the lobe at `Engine::kFogSunScatter` 0.12 is faint, for the owner's look. `--fog-blast 3 --camera
   probe-far`: a soft grey-brown cloud over each crater at +1 s, behind the walls in front of it, gone at +8 s.
   `--fog-style fen --camera valley`: the village ground lies about 8 m over the lake's mist base, so the mist there
   is thin (a light wash). `tools/session-check.sh`: `PASS`, both clients log `Fog: preset low ...` with 5 and 8
   puffs made; a client with `--fog off --connect` logs `Fog: off is offline only, low in a session`.
