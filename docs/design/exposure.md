# Exposure: a light floor for night and caves, and eye adaptation with a delay

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[ambient|ambient]] · [[fog|fog]] · [[perf|perf]] · [[game-ui|game UI]] · [[puzzles|puzzles]] · [[structures|structures]]

| | |
|---|---|
| Status | Designed 2026-12-10. `[eye-1]` (the light floor) and `[eye-2]` (eye adaptation) built 2026-12-10, not reviewed by the owner (owner check 70). |
| Decided | - The owner, 2026-12-10, verbatim: "design higher minimal light for night and dark location as caves, maybe as eye light adoptation delay in shader".<br>- Us (this design): a small **light floor** in the composite pass keeps the shapes of terrain readable in any dark; **eye adaptation** measures the previous frames' luminance on a tiny target, and the CPU moves the exposure toward a target at a slow rate into the dark and a fast rate into the light. Both are presentation only. |
| Next | `[eye-3]`, dark chambers, after `[pz-2]` and `[site-5]`. |
| Open | None: "Open questions" 1-8 settled with the recommended answers on 2026-12-10. |
| History | [history/exposure/eye-1-as-built.md](../history/exposure/eye-1-as-built.md), [history/exposure/eye-2-as-built.md](../history/exposure/eye-2-as-built.md) |
| Marks | **(m)** measured, **(c)** computed, **(e)** estimate; every (e) names the measurement that replaces it. Code read at engine `81b2fb1`. |

Related: [ambient.md](ambient.md) (the day, the moon at 4 % of the sun, the night exposure scale up to 2.4x),
[notes/graphics.md](../notes/graphics.md) (passes, `FrameUniforms` recipe, present and tone mapping, the HUD after tone
mapping), [fog.md](fog.md) (fog is in the measured image), [perf.md](perf.md) (the frame budget and the measuring
method), [game-ui.md](game-ui.md) (the settings tabs), [puzzles.md](puzzles.md) and [structures.md](structures.md)
(dark chambers).

## The renderer today

| Fact | Where | Consequence |
|---|---|---|
| Exposure is `ambientParams.w`, applied in `present.frag` before the ACES fit (`VxTonemapAces(color * exposure)`) and the sRGB curve | `present.frag`, `common.glsl` `ambientParams` | Exposure stays one float; adaptation only changes how the CPU sets it |
| The ambient driver multiplies the exposure by its night factor (up to 2.4x) | ambient.md "Rendering", `fx::AmbientAt` | A time-based stand-in for an eye; adaptation replaces it when on |
| Under cover, the sky ambient rays find no sky: a cave lit by nothing is black (0) | `lighting.frag` ambient rays, `composite.glsl` | A floor is needed; exposure alone cannot lift 0 |
| The HUD is drawn after tone mapping, on display values | notes/graphics.md, `hud.frag` | The HUD is never exposed: no change |
| Pass order gbuffer, lighting, (fog), composite, particles, TAA, present | `Renderer.cpp` | Luminance is measured on the TAA output (fog, particles and the floor included), before exposure |
| No compute path; the only GPU-to-CPU copy is the screenshot's `vkCmdCopyImageToBuffer`; pass timers read results two frames late | notes/graphics.md, fog.md "The renderer today" | The measure is a fragment pass into a tiny target and a copy read two frames later |

## Decision in brief

1. **A light floor, not a brighter moon.** The moon and the night sky stay as ambient.md made them (they light only
   what sees the sky). The floor is a constant, low, cool irradiance `E_floor` that every surface gets in composite:
   `color += albedo * E_floor`, under cover too. It is a readability term, not a light: no direction, no shadow, no
   specular. Its colour is a desaturated blue-grey (0.55, 0.62, 0.80), scaled to a luminance of 1 (0.890, 1.004,
   1.295), so dark reads as night, and fire and torches stay far brighter and warmer.
2. **The floor is set in display terms.** It is chosen so that, at the exposure clamp's maximum, a stone of albedo 0.3
   with no other light shows at about 0.025 linear after the tone map (sRGB about 44 of 255) (c). Poor laptop panels and
   the UHD 620's default gamma crush values under about 20-25 of 255; 44 stays visible, and it is still under a
   fifth of a lit surface at night. The settings' **Dark brightness** (0.5x-2x of the floor) lets an owner of a dark
   panel raise it.
3. **Eye adaptation measures, then follows slowly.** A `luma` pass averages the TAA output into a 24 x 14 target of log
   luminance (R16F, 336 texels); the copy reaches the CPU two frames later. `fx::EyeAdaptation` (GPU-free, tested)
   takes the log-average of the middle-weighted texels, computes a target exposure with **partial compensation** (dark
   scenes stay darker than day), and moves toward it with time constants of **2.5 s into the dark** and **0.4 s into
   the light**, inside clamps. The result is `ambientParams.w`.
4. **Off is today's look plus the floor.** With adaptation off, the ambient's night factor sets the exposure as now;
   the floor still applies. Both are client presentation: no sim, wire or hash change.
5. **Cheap.** GPU: the luma pass 0.02-0.03 ms (m, the Windows PC), the floor one multiply-add per pixel in composite. CPU: under
   5 us a frame.

## The light floor

- **Where:** `include/composite.glsl`, both composite variants (`composite.frag` and `composite_fog.frag`), after the
  effect lights and before fog: `color += albedo * (u_Frame.lightFloor.rgb * u_Frame.lightFloor.w)` (one fetch of
  albedo the pass already holds, one MAD). Emissive and sky pixels get nothing. Particles get the same term in
  `particles.vert`.
- **Value (m):** `E_floor` = `RenderSettings::lightFloor` 0.05 (linear luminance, before exposure) times the Dark
  brightness setting (`darkBrightness` 0.5-2.0), capped at 1; `--light-floor F` sets it for a run. `lightFloor.w` is a
  scale, 1 outside dark chambers. The first build used 0.025; the owner's playtest of 2026-12-10 found the summit
  tower inside all black and asked for more light in the goblin cave, so the floor doubled. Screen means at night
  (the Rec.709 mean of the sRGB bytes over 255; adaptation off; m, the Windows PC):

  | View | 0 (no floor) | 0.025 | 0.05 | 0.05 with adaptation |
  |---|---|---|---|---|
  | The summit tower inside (`--camera tower-inside`) | 0.089 | 0.114 | 0.139 | 0.158 |
  | The goblin dungeon with its torches (`--camera cave`) | 0.117 | 0.155 | 0.191 | 0.205 |
  | The guard room with no light (`--no-lights --no-emissive`) | 0.007 | 0.048 | 0.092 | - |
  | The night valley (`--camera night-valley`) | 0.195 | 0.215 | 0.233 | - |

  At 0.08 the tower looked flat grey (0.180 with adaptation): 0.05 keeps the dark. At the clamp's maximum exposure
  4.0 a stone of albedo 0.3 with no other light gives 0.3 x 0.05 x 4.0 = 0.06 before the tone map (c). At noon the floor adds under 1 % to a lit stone (c): unseen. At night on open ground it is about half the
  moon's ambient (c); in a cave it is all there is.
- **A cave by day is not dark.** Ambient rays that travel `ambientDistance` (6 m) without a hit count as open sky, so
  a cave room larger than that gets sky light by day (the guard room's mean is 0.106 by day without the floor). The
  floor matters at night and in small rooms; `[eye-3]`'s dark chambers are the tool for a dark room by day.
- **Dark chambers** (`[eye-3]`): a puzzle site may mark a box as a dark chamber; inside it the floor scales to
  `lightFloor.w` x 0.4 (never 0), so fire and braziers matter more there. The CPU picks the one chamber box the camera
  is in or nearest within 24 m and passes it in two vec4s (`darkBoxMin`: xyz, w the scale; `darkBoxMax`: xyz, w a 2 m
  fade). The boxes come from the site plans (land bake), so every client has them.
- **SIMD16:** composite has no registers to spare on Intel (ARCHITECTURE.md 5.7). The floor adds one vec3 uniform and
  one MAD; the dark box adds a box test (about 8 ALU). Both variants are checked with `INTEL_DEBUG=fs` as fog.md says
  (Linux only; the owner's laptop: owner check 70).

## Eye adaptation

- **Measure (GPU).** A new pass `luma` after TAA, before present: a fullscreen draw into a 24 x 14 R16F target; each
  texel takes 16 bilinear taps over its 32 x 31 block of the TAA output (768 x 432 internal) and writes the mean of
  `log2(max(luminance, 1e-4))`. Sky pixels count at half weight (a sky in view should not darken a cave mouth too much);
  the HUD is not in the image. A `vkCmdCopyImageToBuffer` copies the 672 B into a host-visible buffer per frame in
  flight; the CPU reads the one from two frames ago (the pass timers' rule).
- **Target (CPU, `fx::EyeAdaptation`, in `vortex.fx`).** `L = 2^(weighted mean)`, the middle third of the screen at
  weight 2. `target = clamp(key / L^alpha, eMin, eMax)` with `key` 0.9, `alpha` 0.25 (partial: a scene 10x darker
  gets 1.8x more exposure, not 10x), `eMin` 0.5, `eMax` 4.0. key and alpha are fitted to the measured views (m):
  noon over the land (log2 L -0.58) gets x1.0 and the night valley (-5.74) x2.4, the exposures the game had without
  adaptation, so day and night keep their look; the unlit night cave (-8.07) gets x3.6 (screen mean 0.079 in place
  of 0.048) and the guard room by day (-5.17) x2.2. The first estimate (key 0.18, alpha 0.65) gave noon x0.5 (the
  clamp): too dark a day.
- **Follow.** `e += (target - e) * (1 - exp(-dt / tau))` in log2 space, `tau` 2.5 s when the target is darker than the
  current exposure would need (going into the dark: the exposure rises slowly), 0.4 s when brighter (leaving a cave:
  the glare fades fast but is seen). A blast flash (a frame much brighter than its neighbours) is limited by clamping
  the measured log luminance to +-2 stops of the previous frame's before the follow.
- **The ambient factor.** With adaptation on, the followed exposure replaces the ambient's night factor
  (`SkyState::exposureScale`; both would count twice). The adaptation's `eMax` 4.0 against the ambient's 2.4 is the
  "higher minimum" in caves together with the floor.
- **Start and stop.** The first measure is taken at once (no fade from a wrong value at the start); turning the
  setting off forgets the eye, so the next start is again immediate. `EngineConfig::ApplyCommandLine`: `--headless`
  turns it off, `--eye-adaptation` on.
- **Fog.** Fog is in the measured image: thick fog brightens the mean and lowers the exposure a little. That is what an
  eye does; the clamp keeps it small. Fog's own transmittance and its fairness rules are untouched (fog.md decision 2).
- **Sessions and fairness.** Each client adapts to its own view, so two players see the same place differently for
  a second. A player who turns adaptation off sees the ambient's fixed exposure and the same floor: never more than the
  floor shows in a cave, so no setting reveals more than the floor gives everyone at the Dark brightness cap (2x).
- **Settings** (game-ui.md, Graphics tab): `Eye adaptation: on | off` (default on), `Dark brightness: 50-200 %`
  (default 100). `vortex::GameSettings` keys `eye_adaptation`, `dark_brightness`. Headless runs default to **off** with
  a fixed exposure, so every existing screenshot gate stays as it is; `--eye-adaptation` turns it on.

## Puzzle uses

- **Dark caves and chambers** ([structures.md](structures.md) cave chambers and mines, `[eye-3]`): with the floor at
  40 %, a room is shapes only. Light decides what a player sees: a lit `Brazier` device gives a point light (its `p`
  drives the light's strength); a Pitchfall carpet or a burning brush lights the room for its 3-4 s; the Fireball's
  flight carries a short light (the planned effect lights of fx-budget.md) that shows the room as it flies. No new
  spell: Thermal is the light.
- **Glyphs stay readable.** Device glyphs are emissive ([puzzles.md](puzzles.md) "Readability"), so a dark chamber
  never hides what a puzzle wants; it hides the way and the traps' details, and each trap keeps its sound tell.
- **Leaving a cave.** The 0.4 s glare at a bright cave mouth is a look. Authoring rule: no trap and no goblin ambush
  point within 10 m outside a cave mouth that a player leaves (the glare must not be a hidden penalty). Going in, the
  2.5 s slow rise means a player who rushes into a dark mine sees less than one who waits: a light (a brazier at the
  entrance, a thrown Fireball) is the answer.

## Stages

| ID | Stage | State | Commits (engine / game) | History |
|---|---|---|---|---|
| `[eye-1]` | **The light floor.** `FrameUniforms.lightFloor` (rgb floor, w scale), the composite term in both variants and in particles, the Dark brightness setting, `--camera cave` and `--camera night-valley`, the `Exposure:` exit line with the screen's mean display value, gate G33; the SIMD16 check is owner check 70 | Built 2026-12-10 | `feature/eye-light` | [eye-1-as-built.md](../history/exposure/eye-1-as-built.md) |
| `[eye-2]` | **Eye adaptation.** The `luma` pass and its timer, the readback, `fx::EyeAdaptation` with tests, the ambient factor rule, the setting, `--eye-adaptation`, `--exposure-step` | Built 2026-12-10 | `feature/eye-light` | [eye-2-as-built.md](../history/exposure/eye-2-as-built.md) |
| `[eye-3]` | **Dark chambers.** The dark box in `FrameUniforms`, chamber boxes from site plans, brazier point lights, the cave-mouth authoring rule on the structure bench. After `[pz-2]` and `[site-5]` (or the first mine). Est. 1-2 d | Designed | - | - |

## Contracts touched

| Contract | Change | Stage |
|---|---|---|
| `FrameUniforms` (`common.glsl` / `Frame.cppm`) | `lightFloor` (vec4) at the end; `darkBoxMin`, `darkBoxMax` (vec4 each) in `[eye-3]`; the `static_assert` and `LayoutContract.FrameUniformsMatchTheGlslBlock` follow (notes/graphics.md recipe A) | `[eye-1]`, `[eye-3]` |
| New texture name | `u_LumaSource` (the TAA output) in the `luma` pass; resolved by name | `[eye-2]` |
| Pipelines and timers | `luma` pipeline; `Pass::Luma`, `"luma"` in `kPassNames` (the exit log) | `[eye-2]` |
| `composite.frag` SPIR-V | changes once (the floor in the shared body): fog.md's "`off` equals the previous commit" check is re-based on `[eye-1]`'s commit | `[eye-1]` |
| Sim, wire, hashes | none | - |
| Verification | `Exposure:` line, its judge and planted fault (docs/verify.md, `Tools.VerifyAssertions`) | `[eye-1]` |

## Cost on the UHD 620

| Item | Cost (e) | Measured by |
|---|---|---|
| Floor in composite | 1 MAD: under 0.01 ms (e); with the dark box about +0.01 ms (e). Measured on the Windows PC (m): `GPU composite` at `--camera cave` 0.25-0.34 ms with the floor, 0.24-0.33 ms without, inside the noise of a shared GPU. The UHD 620 run is still to do | `GPU composite` at `--camera probe` and `--camera cave`, with `--light-floor 0` as the baseline |
| `luma` pass | 336 px x 16 taps: est. 0.01-0.03 ms (fill is tiny; the cost is the pass switch). Measured on the Windows PC (m): `GPU luma` median 0.02 ms at noon, 0.03 ms in the exposure step; 0.00 ms with adaptation off (the pass only writes its timestamps) | `GPU luma` median |
| Readback | 672 B a frame | - |
| CPU | 336 log values and one follow step: under 5 us (e). Measured (m, the Windows PC): 3.2 us mean, 20-118 us max (the first steps and scheduling under load) | `Exposure:` line, mean and max us |

## Tests and headless checks

| Check | Proves |
|---|---|
| `EyeAdaptation.SlowIntoTheDarkFastIntoTheLight` | from noon to a cave: 63 % of the way in 2.5 s; back: in 0.4 s |
| `EyeAdaptation.ClampsHold` | any input stays within `eMin`..`eMax` |
| `EyeAdaptation.FlashIsLimited` | one frame 6 stops brighter moves the exposure by at most the +-2 stop clamp's share |
| `EyeAdaptation.PartialCompensation` | a scene 10x darker gets 10^alpha (1.8x) more exposure; L = 1 gets the key |
| `EyeAdaptation.TheMiddleThirdCountsTwice` | the log mean weights the middle third of the screen twice |
| `LayoutContract.*`, `ShaderContract.*` | the `luma` pipeline and its textures `u_LumaSource` (16), `u_GDepth` (17) |
| `LayoutContract.FrameUniformsMatchTheGlslBlock` | the new members |
| G33 night: `G --frames 400 --land assets/world --camera night-valley --no-hud --screenshot g33-night.png` | `Exposure: ... screen mean M`: M between 0.06 and 0.30 (readable, still dark); look at `g33-night.png` |
| G33 cave: `G --frames 400 --land assets/world --camera cave --time-of-day night --no-lights --no-emissive --no-hud --screenshot g33-cave.png` (the dungeon's guard room, no light at all) | `Exposure: ... screen mean M`: M between 0.06 and 0.15 with the floor (0.007 with `--light-floor 0`); look at `g33-cave.png` |
| G33 tower: `G --frames 400 --land assets/world --camera tower-inside --time-of-day night --no-hud --screenshot g33-tower.png` | M between 0.11 and 0.25 (0.089 without the floor); look at `g33-tower.png` |
| G33 dungeon: `G --frames 400 --land assets/world --camera cave --time-of-day night --no-hud --screenshot g33-dungeon.png` (the guard room with its torches) | M between 0.16 and 0.30 (0.117 without the floor); look at `g33-dungeon.png` |
| G33 dig: the same with `--camera mine-dig --screenshot g33-dig.png` (the mine's Great Dig with its lights) | M between 0.16 and 0.30 (m: 0.235); look at `g33-dig.png` |
| `G --frames 1200 --land assets/world --eye-adaptation --exposure-step --time-of-day noon` | the cave camera, out 8 m before the dungeon's door at frame 500, back in at frame 800; `Exposure step:` lines at +0.25, +0.5, +1, +2 s; at least 80 % of the way out at +1 s (m: 90 %), 15-45 % back in (m: 30 %), the cave's target over 1.25 x the light's (m: x2.20 against x1.61); `Expectations: N met, 0 failed`. Not a verify gate |
| Existing gates (G3, G21, G23, G25, G28, G29) | unchanged: headless runs keep adaptation off; G21's medians re-based once for the floor's MAD (within +0.10 ms) |

## Rejected alternatives

| Rejected | Reason |
|---|---|
| A brighter moon only | lights only what sees the sky; caves stay black |
| A floor by raising the ambient intensity | ambient comes from rays that find no sky under cover: 0 times anything is 0 |
| Histogram exposure on the GPU | needs compute and storage images the renderer lacks; a 336-texel log mean is enough for a game this bright |
| Reading the full image back | megabytes a frame over a shared-memory GPU; 672 B does the job |
| Adaptation in the shader with a 1 x 1 history target | the same result, but untestable on the CPU and harder to clamp; the CPU path is GPU-free code with tests (CLAUDE.md section 7) |
| Full compensation (alpha 1) | night would look like a grey day; the owner wants dark to feel dark |

## Open questions (settled 2026-12-10 with the recommended answers)

1. **Floor or moon?** Recommended: a floor (readability under cover) and the moon as it is.
2. **Adaptation on by default?** Recommended: on in windowed play, off in headless runs and gates (stable pictures).
3. **Rates?** Recommended: 2.5 s into the dark, 0.4 s into the light; tuned with the owner's look.
4. **Can a player turn the floor off?** Recommended: no; Dark brightness goes down to 50 %, never 0.
5. **Is adaptation fair in PvP?** Recommended: yes enough: it only spends the floor's light differently over time; the
   Dark brightness cap (2x) bounds what any setting shows.
6. **Does the measure see the HUD?** Recommended: no; the HUD is drawn after the image the measure reads.
7. **Dark chambers below 40 %?** Recommended: no; 40 % of the floor keeps shapes; fire shows the rest.
8. **Where does exposure apply?** Recommended: in `present.frag` as today (the brief said composite; the floor goes in
   composite, the exposure stays in present before the tone map).
