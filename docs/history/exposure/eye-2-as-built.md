# [eye-2] eye adaptation: as built (2026-12-10)

[[../../design/exposure|exposure]] · [[../../ROADMAP|roadmap]]

Eye adaptation of [exposure.md](../../design/exposure.md) "Eye adaptation", as built on `feature/eye-light`. The
current design keeps only the system as it is; this file keeps the build notes.

## What was built

1. `shaders/luma.frag`: a fullscreen draw into a 24 x 14 R16F target (`fx::kLumaWidth` x `fx::kLumaHeight`); each
   texel averages `log2(max(luminance, 1e-4))` over 4 x 4 bilinear taps of the TAA output (`u_LumaSource`, binding
   16); sky taps (`u_GDepth` 0, binding 17) count half.
2. The renderer: `Pass::Luma` (last in the pass list, `"luma"` in the exit log), `PipelineId::Luma`, the target with
   TRANSFER_SRC, a host-visible readback buffer per frame in flight (672 B). `PassLuma` runs after TAA and always
   writes its timestamps (a pool with unwritten queries reports no time at all); it draws and copies only with
   `RenderSettings::eyeAdaptation`. `ReadLuma` takes the copy when the slot's fence has signalled (two frames
   later) and unpacks the halves; `RecoverFailedSubmit` drops a pending copy. `Renderer::LumaReadback(serial)`.
3. `fx::EyeAdaptation` (`src/fx/Eye.cppm`, partition `vortex.fx:eye`): `LumaLogMean` (the middle third at weight 2,
   non-finite texels skipped), `TargetExposure` (`key / L^alpha` in log2, clamped), and the follow in log2 space with
   2.5 s into the dark and 0.4 s into the light, a +-2 stop flash clamp, the first measure taken at once, `Reset`.
   Tests: `EyeAdaptation.*` (5).
4. The engine steps the eye once a new measure arrives (dt summed since the last one) and sets
   `SkyState::exposureScale` from it, replacing the ambient's night factor. Off, it forgets the eye.
   `Engine::SetEyeAdaptation`, `EyeAdaptationOn`, `EyeExposure`, `EyeTarget`; the `Exposure:` line names
   `adaptation on (target, log2 luminance, range, steps, us mean, us max)`.
5. Settings: `GameSettings::eyeAdaptation` (key `eye_adaptation` on / off, default on), the Graphics tab item `Eye
   adaptation`, after Dark brightness. `--headless` turns it off, `--eye-adaptation` on.
6. The game: `--exposure-step` (offline, with `--eye-adaptation`, else exit 2): the cave camera, 8 m outside the
   dungeon's door at frame 500, back at frame 800, `Exposure step:` lines and three expectations.

## Tuning (m, the Windows PC)

The design's estimate (key 0.18, alpha 0.65) was measured first:

| View | log2 L | Exposure with key 0.18, alpha 0.65 | Without adaptation |
|---|---|---|---|
| Noon over the land (`--camera valley`) | -0.58 | x0.50 (the clamp) | x1.00 |
| Night valley (00:30) | -5.74 | x2.39 | x2.40 |
| Unlit night cave | -8.07 | x4.00 (the clamp) | x2.40 |
| The guard room by day | -5.17 | x1.85 | x1.00 |

No key with alpha 0.65 keeps both the day and the night: the fit through noon x1.0 and night x2.4 is alpha 0.25,
key 0.9, which gives the unlit night cave x3.6 and the guard room by day x2.2. The exposure step's check of the
cave's target over the light's went from 1.5 x to 1.25 x with it (measured x2.20 against x1.61: the place 8 m
outside the door is in the hill's shade).

## Measured (m, the Windows PC, not the UHD 620)

- `GPU luma` median 0.02 ms (noon) and 0.03 ms (the exposure step); 0.00 ms with adaptation off.
- CPU follow step 3.2 us mean, 20-118 us max over 400-1200 frames (the first steps; the machine was under full load
  from other builds).
- `--exposure-step`: out 90 % of the way at +1 s, back in 30 % at +1 s.
- Unlit night cave with adaptation on: screen mean 0.079 (0.048 off).

## The floor after the owner's playtest (2026-12-10)

The owner played a build without this branch and wrote that the summit tower inside stayed all black and that the
goblin cave should get more light. Measured at night on the Windows PC (screen means, adaptation off unless named):

| View | 0 (the owner's build) | 0.025 | 0.05 | 0.08 |
|---|---|---|---|---|
| The summit tower inside | 0.089 | 0.114 (0.137 with adaptation) | 0.139 (0.158) | 0.180 with adaptation |
| The goblin dungeon with its torches | 0.117 | 0.155 (0.177) | 0.191 (0.205) | 0.235 with adaptation |
| The guard room with no light | 0.007 | 0.048 | 0.092 | 0.139 |

At 0.025 the tower's lower half and the dungeon's far walls stayed near black; at 0.08 the tower looked flat grey.
The default became 0.05. G33 got the tower inside and the lit dungeon as two more views, with bands that fail
without the floor, and the unlit cave's lower bound went from 0.04 to 0.06. `--camera tower` and `tower-inside` now
log a `Camera:` line.
