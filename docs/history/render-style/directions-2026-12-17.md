# Render style: the 3 directions of 2026-12-17 (prototypes, not built)

[[../../design/render-style|render style]] · [[../../ROADMAP|roadmap]]

Phase 2 of [render-style.md](../../design/render-style.md): 3 directions as prototypes behind a switch `--style 1|2|3`
(engine `5442167`, game `271e471`, branch `feature/render-style`). The owner chose on 2026-12-17: "i like only ui from
Slack in other Today version is the best". The switch and the world prototypes were removed after that; the HUD of
direction 3 became the game's HUD. The text below is the proposal as it was written, verbatim.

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
