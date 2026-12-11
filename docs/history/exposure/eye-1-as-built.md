# [eye-1] the light floor: as built (2026-12-10)

[[../../design/exposure|exposure]] · [[../../ROADMAP|roadmap]]

The light floor of [exposure.md](../../design/exposure.md) "The light floor", as built on `feature/eye-light`. The
current design keeps only the system as it is; this file keeps the build notes.

## What was built

1. `FrameUniforms.lightFloor` (vec4: rgb the floor, w its scale, 1) at the end of the block, on both sides
   (`common.glsl`, `Frame.cppm`); the `static_assert` and `LayoutContract.FrameUniformsMatchTheGlslBlock` (40 members,
   the last `lightFloor`) follow.
2. The term `color += albedo * (lightFloor.rgb * lightFloor.w)` in `include/composite.glsl`, after the effect lights
   and before fog, so both composite variants have it. `particles.vert` adds the same term to its lit colour.
3. The colour is the design's (0.55, 0.62, 0.80) scaled to a Rec.709 luminance of 1 (0.8904, 1.0037, 1.2951), so the
   floor value is the floor's luminance. `RenderSettings::lightFloor` 0.025 times `darkBrightness` (0.5-2.0), capped at 1.
4. The Dark brightness setting: `GameSettings::darkBrightness` (percent, 50-200, default 100), key `dark_brightness`,
   Graphics tab item `Dark brightness N%` in steps of 25.
5. `Engine::ExposureLine()`: `Exposure: xE (setting xS, ambient xA), adaptation off, light floor F (dark brightness
   N %), screen mean M`. M is the Rec.709 mean of the screenshot's sRGB bytes over 255 (`RenderStats::screenshotMean`),
   or `-` without a screenshot. The offline run and the session client log it at the exit.
6. `--light-floor F` (0..1, engine), `--camera cave` (the goblin dungeon's guard room, 3 m behind the guard, 1.6 m up,
   looking in), `--camera night-valley` (the valley pose at 00:30), `--no-lights` (no settlement, dungeon or tower
   lights; offline only).
7. Gate G33 (quick tier): the night valley and the unlit night cave (`--time-of-day night --no-lights --no-emissive`),
   with `judge_G33`, two fixtures and nine planted faults in `tools/selftest-verify.sh`.

## Measured (m, the Windows PC with Intel graphics, not the UHD 620)

| View | With the floor (0.025) | `--light-floor 0` |
|---|---|---|
| Night valley (`--land`, 00:30), screen mean | 0.215 | 0.195 |
| Night cave, no lights, no emissive, screen mean | 0.048 | 0.007 |
| `GPU composite`, cave view, three runs each | 0.25, 0.32, 0.34 ms | 0.24, 0.25, 0.33 ms |

The composite medians are bimodal on this machine because other worktrees load the same GPU; a rerun in the reverse
order put the floor inside the noise. The design's estimate (under 0.01 ms) is not contradicted; the UHD 620 number is
still to be measured.

## Found while building

- A cave by day is not dark: ambient rays that travel `ambientDistance` (6 m) without a hit count as open sky, and the
  guard room is larger than that. With its torches and emissive voxels the day view's mean was 0.106 without the floor.
  Only a night cave with no lights and no emissive voxels is black (0.007), so G33 uses that view.
- The SIMD16 check (`INTEL_DEBUG=fs`) needs Mesa: it cannot run on Windows and is owner check 70.
