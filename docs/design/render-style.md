# Render style: a review of the look, and 3 directions for one look of our own

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[game-ui|game UI]] · [[exposure|exposure]] · [[ambient|ambient]] · [[fog|fog]] · [[land-detail|land detail]] · [[perf|perf]] · [[map|map]]

| | |
|---|---|
| Status | Phase 1 (the review) and phase 2 (3 directions as prototypes behind `--style N`) done 2026-12-17. Phase 3 (the build of one direction) waits for the owner's choice. |
| Decided | - The owner, 2026-12-17, verbatim: "general style of lighting and ripples on the screen is awesome, gives a game own charm". So every direction keeps the lighting as it is (soft sun shadows, the light of lamps and fire, the fine grain of the light, the water's waves).<br>- Us (this review): daylight, the tone curve, the far distance and the UI are where the look is weak. The night, the mines and the rooms are good and stay. |
| Next | The owner chooses a direction. Then phase 3 in 4 parts: colour and light, the UI, materials and edges, effects. |
| Open | "Open questions" 1-5. |
| History | - |
| Marks | **(m)** measured, **(c)** computed, **(e)** estimate. Pictures and cost on the Windows test PC ("Intel(R) Graphics"), not on the UHD 620. Code read at engine `01b9558`, game `e341826`. |

Related: [game-ui.md](game-ui.md) (the HUD, the presets and their cost), [exposure.md](exposure.md) (the light floor, eye
adaptation, gate G33), [ambient.md](ambient.md) (the day, the sky keys), [fog.md](fog.md), [land-detail.md](land-detail.md)
(the ground colour map), [perf.md](perf.md) ("Shader review of 2026-12-14": the cost review this one does not repeat),
`docs/world/setting.md` (the story; section 4.2's palette rule).

## Reference pictures

`tools/style-refs.sh OUT [world|ui|all] [flags]` makes the set: 24 world views at 1280x720 and 12 UI views at 1280x720,
1920x1080 and 2560x1440, one PNG and one log each. The same call on another commit, or with `--style N`, gives the
pictures to compare. `GAME=<dir>/Shredborne` runs a copy of the binaries (`Shredborne` and `assets/` in one folder).

| Group | Views |
|---|---|
| The land by day, dusk and night | `village-noon`, `village-dusk`, `village-night`, `meadow-noon`, `meadow-dusk`, `meadow-night` (the far view over the valley) |
| Hollowkeep | `castle-far`, `castle-yard`, `castle-room` |
| Under the ground and water | `mine-dig`, `mine-smelter`, `lake`, `underwater` |
| Places and creatures | `gang-camp`, `gang-camp-night`, `tower-arena`, `dragon`, `goblin-fight` |
| Weather | `rain`, `clouds` |
| Spells | `spells-day`, `spells-night`, `charge-demo` (cut scripts: exit 3 is expected) |
| A frame pair | `meadow-noon` and `meadow-noon-f399` (one frame apart, for the question of shimmer in a still view) |
| UI, each at 3 sizes | `ui-hud`, `ui-hud-world`, `ui-wheel`, `ui-pause`, `ui-settings`, `ui-controls`, `ui-map`, `ui-prompt`, `ui-quests`, `ui-breath`, `ui-damage`, `ui-fight` |

## The review

Each finding has its place, its proof, what the player sees, the fix and its cost. Kinds: **fault** (wrong, with a
proof), **cost**, **look** (a matter of taste: the fix belongs to a direction).

### What is good and stays

- The lighting itself: one sun shadow ray, one ambient ray and the lamps' light per pixel, gathered over time. Rooms, the
  mines and the camp fire at night have depth and mood (`castle-room`, `mine-dig`, `mine-smelter`, `gang-camp-night`).
- The night: the screen's brightness spreads from 0.10 to 0.30 of 1 (m), stars, a readable land.
- Water from above and from below (`lake`, `underwater`).
- A still view is stable: 2 frames one frame apart differ by 0.2 of 255 on the mean, and 0.03 % of the pixels differ by
  more than 8 of 255 (m, `meadow-noon`). Motion is not covered by this: owner check 96.
- The full map (parchment and ink): the one UI part that belongs to the world.
- The shader code: no fault found by reading it. Its cost was reviewed on 2026-12-14 (perf.md); nothing there is
  measured again here.

### Findings

| # | Kind | Place | Proof | What the player sees | Fix | Cost |
|---|---|---|---|---|---|---|
| R1 | look, with a measured cause | `present.frag` `main` (the exposure, then `VxTonemapAces`); `fx::AmbientAt` (sun 3.0); `fx::EyeAdaptation` (key 0.9) | By day the picture sits on the curve's shoulder. Screen brightness (m, 0..1): `village-noon` mean 0.74, median 0.82, 95th percentile 0.87; `meadow-noon` 0.84 / 0.87 / 0.87; `castle-far` 0.82 / 0.85 / 0.87. A grey of albedo 0.18 in the sun shows at 213 of 255, in the shade at 115 (c). | Noon is flat and washed out: sun, shade and distance differ little. Half of all pixels are within 5 % of the brightest value. | Lower the day's exposure by 0.5 to 0.75 stop and keep the night's. All 3 directions do this. | 0 ms (one factor on the CPU) |
| R2 | look, with a computed cause | `VxTonemapAces` in `shared/shading.glsl`, used per channel in `present.frag` | (c) The torch colour (255, 190, 110) at 4 times its brightness shows as (252, 246, 216), at 12 times as (255, 254, 244): white. Lava (255, 110, 30) at 3 times shows as (250, 203, 48): yellow, its hue moves from 9 to 46 degrees. The Thermal glyph (255, 138, 40) at 4 times: (252, 232, 89). | Lamps and the staff's tip are plain white squares. Fire and Thermal spells go yellow, then white: the element colours lose their meaning where they are brightest. | Apply the curve to the brightest channel and keep the colour's ratios for a share of 0.65; the rest takes the old curve, so a strong light still goes pale. | about 6 more operations in `present.frag`; measured with the directions below |
| R3 | look | `Material.cpp` (grass `Srgb(96, 148, 62)`, flowers 232, 196, 58 and 150, 92, 192) with R1 | Sunlit grass shows as (190, 230, 128) (c): lime. `setting.md` 4.2 asks for colours "from its own materials: earth, timber, lime, tile and stone" and "no saturated painterly palette". | Lime meadows with strong yellow and violet dots. The picture breaks the rule; the rule is right for a game whose stars are spells and broken edges. | Mostly R1: at the lower exposure the same grass is a calm green. The rest is a palette pass in phase 3 (material colours are outside `MaterialTableHash`). | 0 ms |
| R4 | look | `ApplyFog` and the window's edge fade in `composite.glsl` `main`; `FogSettings` (density 0.006 1/m) | In `meadow-noon`, `castle-far`, `dragon`, `rain`, `clouds` the land ends 92 m out (Low) in a blank field: 60 % of `meadow-noon` is one flat colour. `castle-far`: mean saturation 0.08 (m). | From a height the world is a small disc in white. The castle from far is pale walls in haze. | The view distance is the preset's (game-ui.md). The fix here is what the blank shows: each direction gives the edge a meaning (a survey drawing, a blue distance, a pale haze). | under 0.01 ms (e): only pixels in the edge fade |
| R5 | fault (known) | `lighting.glsl` "Ambient": a ray that travels `ambientDistance` (6 m) with no hit counts as open sky | `goblin-fight` by day: the Great Dig is blue-grey, mean saturation 0.33 against 0.39-0.46 at night (m); exposure.md "A cave by day is not dark" states it. The halls are 30 x 24 x 18 m, so most rays end in air. | By day the mine is lit by a blue sky that it cannot see. The lamps' warm pools are washed out. The gate G33 measures the mine only at night. | A ray that ends in air counts as sky only where its end is above the grid's column top (`VX_GRID_COLUMN_TOP`, one more read of `u_Grid`). Tops may be too high (contract), so ground next to a tall wall gets a little darker. Needs pictures of the village and the castle before it lands: phase 3, "colour and light". | +0.02 to 0.05 ms in lighting (e); measure with G21's cameras |
| R6 | look | `composite.glsl` `main`: `albedo * emissive` for a voxel that glows | Follows from R2: a torch voxel is 12 times its colour. | Every lamp top, eye and crystal is a white block: no warm core, no shape. | R2 fixes most of it. | 0 ms more |
| R7 | fault (structure) | `src/*.cpp` and `engine/src/core/internal/Hud.cpp` | 146 `Rgba(...)` colour literals in 11 files (FightHud 32, GameHud 24, SessionHud 24, Hud.cpp 21, SpellCasting 18, ...); `HudStyle` holds 7 colours. `Menu::Draw` and `BreathBar::Draw` have their own. | Nothing yet. But a new look must touch every panel, and each new widget adds more literals. | `HudStyle` owns every colour and the shared shapes (`Panel`, `Bar`, a slot, a line of text on a panel). The engine's menu and breath bar read the same theme from the canvas. Names and signatures in `GameHud.h` stay. | 0 ms; phase 3 "the UI" |
| R8 | look | `GameHud.cpp`, `Hud.cpp` `Menu::Draw` against `hud.frag` `Parchment` | The map is paper with ink; every other panel is a dark box (10, 12, 16, alpha 150) with a white hairline. The minimap is a third look (saturated, lit from the north-west). | The parts do not belong to one game, and none of them says "Shredborne". | Each direction gives one material to all panels. | 0 to 0.02 ms (the HUD pass is 0.01 ms today) |
| R9 | fault (readability rule) | `FightHud.cpp` `TeamColour`; the health bar's fill | Team 1 is (70, 130, 255), team 2 (230, 70, 60): hue alone. The old health bar goes green, yellow, red: hue alone (it has a number). | A player who cannot tell red from blue cannot tell the teams in the kill feed and on the scoreboard. | A shape with the colour: a mason's mark per team (a square notch, a triangle notch) before each name and on the vitals' stripe. | a few quads |
| R10 | look | `BitmapFont` (5 x 9 cells, whole-number scales: 2 at 720 lines, 3 at 1080, 4 at 1440) | The text is readable at all 3 sizes (pictures `ui-*`). At 900 and 1000 lines the scale stays 2 and the text gets small: 18 px of 900. | Letters are plain and wide; small labels (the key digits at half scale) are 1 pixel per cell at 720 lines and hard to read. | Keep the font (it is ours and it fits a voxel game). Draw key digits at the full scale. A scale of 2.5 needs a new glyph path: not now. | 0 ms |
| R11 | look | goblins are green (`characters.md`), the meadow is green | `six/goblins-s0.png` (`--lineup goblins` at noon): on the pale paving the goblins read by their dark outline of shade; a green goblin on green grass has no such help. In the mine the glowing eyes carry it. | An enemy the colour of the ground. | A direction's readability rule decides (an ink line, a hard rim of light, or colour only for what is loose). | see the directions |

### Not checked in the review

- Motion: shimmer, trails behind moving figures, the readability of a fight. Headless pictures stand still.
- The UHD 620: every cost here is from the Windows test PC.
- Colour on the owner's panel (gamma, a dim laptop screen).

## The 3 directions

Each direction is a prototype in the engine behind one temporary switch: `--style 1`, `--style 2`, `--style 3`
(`RenderSettings::stylePrototype`; the shaders read it from `FrameUniforms.lodParams.w`, the HUD from
`HudCanvas::Theme`). Without the switch the game draws as before: 4 world views differ from the old binary's by at most
1 of 255 in any pixel, but for 2 pixels of the mine (14 of 255; its light has grain) (m).

What all 3 share, because the review asks for it whatever the look:

- **The day is darker by about half a stop** (R1). The night keeps its brightness. `village-noon`: the median goes from
  0.82 to 0.72-0.76, the brightest 5 % from 0.87 to 0.78-0.81 (m). Sun, shade and distance separate again.
- **A light keeps its colour** (R2, R6). The tone curve works on the brightest channel for a share of 0.65. A lamp is
  warm, lava is orange, a Thermal spell is not yellow.
- **The lighting pass is untouched** (the owner's word): shadows, the grain and water are as before. What a direction
  changes is the colour of the sun and of the sky that the pass reads.

The same 6 views of each direction, next to today's: `build/style-refs/six/<view>-s<N>.png` (N = 0 today). Views:
`meadow` (the village and its meadow at noon), `castle` (Hollowkeep from far), `mine` (the Great Dig), `night` (the
village at night), `fight` (the charge demo with the HUD), `wheel` and `pause`.

### 1. Ledger: the world is the survey's drawing

The story's own object is the Ledger: the survey of every stone, cut in slabs by mason-mages. This direction draws the
world the way its surveyors recorded it.

| | |
|---|---|
| Palette | The materials' own colours, a little calmer (86 % of their saturation). White is paper white, black is sepia ink by day and blue-black ink by night. |
| Light and shade | As today, on the darker day. A warm tone in the sun. |
| Sky and distance | A pale sky over a horizon the colour of paper. The distance fades into paper. Where the loaded land ends, the survey's grid shows on it (one square per chunk, 4 m): the blank is the edge of a drawing, not a hole. |
| Materials and edges | A thin ink line where a surface ends or turns. A terrace's step becomes a contour line. Every figure, crate and wall gets a line against what is behind it (the prototype draws it on 2 of its 4 sides). |
| Effects and spells | Unchanged, and the only strong colours on the screen. |
| Darkness | The night stays blue. Ink lines stay visible in moonlight and lamplight, so shapes read with less light. |
| UI | Every panel is a page of the Ledger: parchment, an ink frame, survey ticks that run on past each corner. Bars carry tally strokes at each fifth. Text is ink. It is the full map's look, taken to every panel. |

- **What the player notices first:** the paper sky, the ink lines on the land, and that the HUD and the map are one thing.
- **Readability:** the outline separates a goblin from grass of its own colour (R11) without a colour. Pale panels are
  found at once. Tally strokes let a player read a bar without the number.
- **Risk:** lines on rough rock are busy (the mine's walls). A fresh pixel reads its line from farther taps, so the
  prototype fades the line in over 12 frames. Lines may crawl when the camera moves: only the owner can
  see it (check 96). Pale panels may be too bright at night. Too strong a line reads as a cartoon.
- **Needs later:** the paper look for the minimap, the kill feed, the scoreboard and the settings page; a paper grain
  and a hand-drawn line in `hud.frag`; chalk and tally marks as world decals for signs and puzzle hints; masons' marks
  as the icon set.

### 2. Chisel: cut stone and hard light

The voxel is the star: 12.5 cm with hard edges. This direction lights it like cut stone.

| | |
|---|---|
| Palette | The materials' own colours at 90 % of their saturation, under a warm sun. |
| Light and shade | The darkest day of the 3 (0.6 of today's exposure) and more contrast: sun against shade is the picture. |
| Sky and distance | A deep blue sky, a blue haze in the distance. |
| Materials and edges | Within about 6 m each voxel shows a cut edge that catches the light or falls in shade. A wall shows its courses: "laid stone by stone". Farther away the edges fade out, so nothing shimmers. |
| Effects and spells | Unchanged. |
| Darkness | Deeper than today (the mine's screen mean is 0.177; gate G33 asks for 0.16 or more: a small margin). |
| UI | Plates of cut stone, pale and cool, with a lit and a shaded edge. Dark letters with a light edge under them, as if cut in. Bars are inlays in a dark groove. |

- **What the player notices first:** the strong sun, the deep sky, and the stone courses on a near wall.
- **Readability:** sun against shade gives depth and makes walkable edges clear at noon. It does nothing for an enemy on
  ground of its own colour, and the grass stays the most vivid thing in view.
- **Risk:** it is the nearest to today's look and to what other voxel games do. The cut edge shows only near the
  camera. On grass and earth it reads as tiles. The dark views are near the gate's limit.
- **Needs later:** the cut edge per material (strong on masonry, none on grass and leaves); a palette pass for the
  grass; a rim of light on figures.

### 3. Slack: colour belongs to what is loose

The story: held matter keeps its recorded shape; what a mage unbinds comes loose. This direction shows the difference.

| | |
|---|---|
| Palette | The world's own voxels keep 42 % of their colour. Everything that is loose keeps all of it: players, goblins, villagers, crates, doors, debris, and all that glows (fire, glyphs, crystal, spells). |
| Light and shade | As today, on the darker day. |
| Sky and distance | A pale steel sky and haze. |
| Materials and edges | No edge treatment. A piece that a blast breaks off shows its full colour as it flies out of a pale wall. |
| Effects and spells | Unchanged; against the pale world they are stronger than in any other direction. |
| Darkness | As today; the night's land is a little greyer. |
| UI | No panels. Bars are rows of 10 small voxels; the last one shrinks. Text has a shadow. A row of loose voxels marks the focused menu item. |

- **What the player notices first:** a red mage in a pale world. Then, at the first blast: coloured pieces out of a
  pale wall.
- **Readability:** the best of the 3 for "what can act on me": every figure and every loose thing has colour, the
  ground has none. Fire and pitch keep their colour, so danger areas stay clear.
- **Risk:** a pale world can look faded over a long session, and the village loses its roofs' colours. The rule needs
  care at every new feature (is a door loose? it is an object, so yes). A HUD without panels is hard to read over busy
  ground.
- **Needs later:** a short fade when a piece comes loose (today the colour jumps); a rule for the land's colour map;
  panels behind long text (quests, the tally board) after all.

### Cost

Measured (m) on the Windows test PC ("Intel(R) Graphics"), Low preset (768 x 432), G21's 2 cameras, 1200 frames, the
median of the last 120 frames, today's binary and the 4 settings of the new one in turns, 2 rounds. Other sessions used
the PC, and an unchanged pass (gbuffer) moved between 0.85 and 1.42 ms from run to run. So the table gives each changed
pass as a share of the gbuffer pass of its own run, and the milliseconds for a gbuffer pass of 0.90 ms (c).

| Binary and switch | composite / gbuffer, far | composite / gbuffer, near | present / gbuffer, far | present / gbuffer, near | Against today (c) |
|---|---|---|---|---|---|
| Today's binary | 0.19-0.21 | 0.24-0.27 | 0.10-0.13 | 0.12 | - |
| New binary, switch off | 0.23-0.24 | 0.29-0.31 | 0.13 | 0.12-0.13 | +0.03 to +0.04 ms |
| 1 Ledger | 0.23-0.24 | 0.29-0.30 | 0.16 | 0.15 | +0.06 to +0.08 ms |
| 2 Chisel | 0.24 | 0.30-0.31 | 0.15-0.16 | 0.14 | +0.06 to +0.07 ms |
| 3 Slack | 0.23-0.24 | 0.29 | 0.15 | 0.14 | +0.05 to +0.07 ms |

- **The composite pass is slower with the switch off already** (about +0.03 ms): the prototype reads the edge value
  inside `FilteredLighting`'s loop for every pixel. That is the prototype's cost, not a direction's. No direction adds
  a measurable amount on top. The pass has no registers to spare on Intel (exposure.md "SIMD16"), so phase 3 builds only
  the chosen direction's code and measures it again.
- **The present pass costs about +0.03 ms** in every direction: the tone curve on the brightest channel and the grade.
- **The sum is +0.05 to +0.08 ms** against a budget of +0.10 ms for the whole work on Low. It is too near the limit:
  part 1 of phase 3 must get it under +0.05 ms (the edge value only where a line can show, the grade folded into the
  curve) or save the time elsewhere.
- The HUD pass stays at 0.01 ms in every look (its quads are a few hundred).
- Not measured: the UHD 620, a fight, and a quiet PC. 2 rounds are few: treat every value as +-0.02 ms.

### Recommendation

**Ledger.** No other game can have it, because it comes from this game's story. The game already owns its first piece
(the full map). It gives the blank edge of the world a meaning. Its ink line is the
one edge treatment here that helps readability with a shape and not with a colour. It reads taps that the composite
pass makes already; its cost is in "Cost" above.

From the other 2, phase 3 can take one thing each without mixing the looks: Chisel's cut edge on masonry within a few
metres (Medium and higher), and Slack's rule as a spell effect (matter that a spell unbinds flashes into full colour).

## Phase 3 (after the choice)

| Part | Content | Merges alone |
|---|---|---|
| 1. Colour and light | The darker day (R1) with the eye adaptation's key; the tone curve (R2); the sky, haze and edge of the chosen direction; R5 (the mine by day) with its own pictures; the palette pass (R3). The prototype switches of the other directions go. | yes |
| 2. The UI | `HudStyle` owns every colour and shape (R7); the panels, bars, slots, menu, settings, minimap, kill feed and scoreboard in the chosen look; team marks (R9); key digits at full scale (R10). Names and signatures in `GameHud.h` stay. | yes |
| 3. Materials and edges | The edge treatment per material and per preset; figures; do and don't pictures. | yes |
| 4. Effects | Spells, blasts and loose matter in the look; world marks (chalk, tallies). | yes |

Each part ends with a review by fresh eyes on the diff and the pictures, `tools/verify.sh quick`, G16, G22, G34, G21's
cameras for the cost, and a short report. The rules of the look (palette values, what each colour means, UI sizes) go
into this document in part 1 and grow with each part.

## Contracts touched by the prototypes

| Contract | Change |
|---|---|
| `FrameUniforms` | none in layout: `lodParams.w` (was 0) carries the prototype's number |
| `HudCanvas` | `SetTheme` / `Theme` (kept across `Begin`) |
| `HudStyle` (`src/GameHud.h`) | new members `theme`, `text`, `textShadow`, `slot`, `slotOn` and `Bar`; no name or signature changed |
| Shaders | `present.frag` (the curve, the grade), `include/composite.glsl` (the ink line, the cut edge, the pale world, the survey grid); `FilteredLighting` returns the edge value from its own taps |
| Sim, wire, hashes, material ids | none |
| Checks | none changed; with the switch off every picture is today's |

## Open questions (each with a recommendation)

1. **Which direction?** Recommended: Ledger. The owner decides (owner check 96 lets the owner walk in each).
2. **May the day get darker by half a stop?** It changes the look of every daylight picture of every gate (no gate
   measures a day's brightness; G33 measures dark views only). Recommended: yes, in all 3 directions.
3. **`setting.md` 4.2 or the lime meadow?** Recommended: the rule stays; the meadow gets calmer (R3).
4. **Pale panels at night (Ledger)?** Recommended: one paper for day and night first; if the owner finds it too bright,
   the paper follows the scene's exposure (a second panel colour, no cost).
5. **R5, the mine by day:** fix it in part 1? Recommended: yes, with before and after pictures of the village and the
   castle, because walls may get a little darker at their foot.
