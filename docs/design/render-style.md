# Render style: a review of the look, the owner's decision, and the HUD's look

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[game-ui|game UI]] · [[exposure|exposure]] · [[ambient|ambient]] · [[fog|fog]] · [[land-detail|land detail]] · [[perf|perf]] · [[map|map]]

| | |
|---|---|
| Status | The review is done and the owner chose on 2026-12-17: the world's picture stays, the HUD takes the Slack look. Part 1 of the HUD is built 2026-12-17 (owner check 96). |
| Decided | - The owner, 2026-12-17, verbatim: "general style of lighting and ripples on the screen is awesome, gives a game own charm". So the lighting stays as it is (soft sun shadows, the light of lamps and fire, the fine grain of the light, the water's waves).<br>- The owner, 2026-12-17, after the 3 prototypes: "i like only ui from Slack in other Today version is the best" ("The decision").<br>- Us (this review): daylight, the tone curve, the far distance and the UI are where the look is weak. The night, the mines and the rooms are good and stay. |
| Next | "Parts" 2 and 3. |
| Open | "Open questions" 1-3. |
| History | [history/render-style/directions-2026-12-17.md](../history/render-style/directions-2026-12-17.md): the 3 directions, their cost and the recommendation |
| Marks | **(m)** measured, **(c)** computed, **(e)** estimate. Pictures and cost on the Windows test PC ("Intel(R) Graphics"), not on the UHD 620. Code read at engine `01b9558`, game `e341826`. |

Related: [game-ui.md](game-ui.md) (the HUD, the presets and their cost), [exposure.md](exposure.md) (the light floor, eye
adaptation, gate G33), [ambient.md](ambient.md) (the day, the sky keys), [fog.md](fog.md), [land-detail.md](land-detail.md)
(the ground colour map), [perf.md](perf.md) ("Shader review of 2026-12-14": the cost review this one does not repeat),
`docs/world/setting.md` (the story; section 4.2's palette rule).

## Reference pictures

`tools/style-refs.sh OUT [world|ui|all] [flags]` makes the set: 24 world views at 1280x720 and 12 UI views at 1280x720,
1920x1080 and 2560x1440, one PNG and one log each. The same call on another commit gives the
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
proof), **cost**, **look** (a matter of taste: the owner decides).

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
| R1 | look, with a measured cause | `present.frag` `main` (the exposure, then `VxTonemapAces`); `fx::AmbientAt` (sun 3.0); `fx::EyeAdaptation` (key 0.9) | By day the picture sits on the curve's shoulder. Screen brightness (m, 0..1): `village-noon` mean 0.74, median 0.82, 95th percentile 0.87; `meadow-noon` 0.84 / 0.87 / 0.87; `castle-far` 0.82 / 0.85 / 0.87. A grey of albedo 0.18 in the sun shows at 213 of 255, in the shade at 115 (c). | Noon is flat and washed out: sun, shade and distance differ little. Half of all pixels are within 5 % of the brightest value. | Lower the day's exposure by 0.5 to 0.75 stop and keep the night's. Not planned: "The decision". | 0 ms (one factor on the CPU) |
| R2 | look, with a computed cause | `VxTonemapAces` in `shared/shading.glsl`, used per channel in `present.frag` | (c) The torch colour (255, 190, 110) at 4 times its brightness shows as (252, 246, 216), at 12 times as (255, 254, 244): white. Lava (255, 110, 30) at 3 times shows as (250, 203, 48): yellow, its hue moves from 9 to 46 degrees. The Thermal glyph (255, 138, 40) at 4 times: (252, 232, 89). | Lamps and the staff's tip are plain white squares. Fire and Thermal spells go yellow, then white: the element colours lose their meaning where they are brightest. | Apply the curve to the brightest channel and keep the colour's ratios for a share of 0.65; the rest takes the old curve, so a strong light still goes pale. | about 6 more operations in `present.frag`; +0.03 ms (m, the prototypes: history) |
| R3 | look | `Material.cpp` (grass `Srgb(96, 148, 62)`, flowers 232, 196, 58 and 150, 92, 192) with R1 | Sunlit grass shows as (190, 230, 128) (c): lime. `setting.md` 4.2 asks for colours "from its own materials: earth, timber, lime, tile and stone" and "no saturated painterly palette". | Lime meadows with strong yellow and violet dots. The picture breaks the rule; the rule is right for a game whose stars are spells and broken edges. | Mostly R1: at a lower exposure the same grass is a calm green. A palette pass could do the rest (material colours are outside `MaterialTableHash`). Not planned: "The decision". | 0 ms |
| R4 | look | `ApplyFog` and the window's edge fade in `composite.glsl` `main`; `FogSettings` (density 0.006 1/m) | In `meadow-noon`, `castle-far`, `dragon`, `rain`, `clouds` the land ends 92 m out (Low) in a blank field: 60 % of `meadow-noon` is one flat colour. `castle-far`: mean saturation 0.08 (m). | From a height the world is a small disc in white. The castle from far is pale walls in haze. | The view distance is the preset's (game-ui.md). A look could give the blank a meaning. Not planned: "The decision". | under 0.01 ms (e): only pixels in the edge fade |
| R5 | fault (known) | `lighting.glsl` "Ambient": a ray that travels `ambientDistance` (6 m) with no hit counts as open sky | `goblin-fight` by day: the Great Dig is blue-grey, mean saturation 0.33 against 0.39-0.46 at night (m); exposure.md "A cave by day is not dark" states it. The halls are 30 x 24 x 18 m, so most rays end in air. | By day the mine is lit by a blue sky that it cannot see. The lamps' warm pools are washed out. The gate G33 measures the mine only at night. | A ray that ends in air counts as sky only where its end is above the grid's column top (`VX_GRID_COLUMN_TOP`, one more read of `u_Grid`). Tops may be too high (contract), so ground next to a tall wall gets a little darker. Needs pictures of the village and the castle before it lands: open question 1. | +0.02 to 0.05 ms in lighting (e); measure with G21's cameras |
| R6 | look | `composite.glsl` `main`: `albedo * emissive` for a voxel that glows | Follows from R2: a torch voxel is 12 times its colour. | Every lamp top, eye and crystal is a white block: no warm core, no shape. | R2 fixes most of it. | 0 ms more |
| R7 | fault (structure) | `src/*.cpp` and `engine/src/core/internal/Hud.cpp` | 146 `Rgba(...)` colour literals in 11 files (FightHud 32, GameHud 24, SessionHud 24, Hud.cpp 21, SpellCasting 18, ...); `HudStyle` holds 7 colours. `Menu::Draw` and `BreathBar::Draw` have their own. | Nothing yet. But a new look must touch every panel, and each new widget adds more literals. | `HudStyle` owns every colour and the shared shapes (`Panel`, `Bar`, a slot, a line of text on a panel). The engine's menu, settings page and breath bar use the same shared colours. Names and signatures in `GameHud.h` stay. | 0 ms; "Parts" 1 and 2 |
| R8 | look | `GameHud.cpp`, `Hud.cpp` `Menu::Draw` against `hud.frag` `Parchment` | The map is paper with ink; every other panel is a dark box (10, 12, 16, alpha 150) with a white hairline. The minimap is a third look (saturated, lit from the north-west). | The parts do not belong to one game, and none of them says "Shredborne". | One look for every widget: "The HUD's look". | 0 to 0.02 ms (the HUD pass is 0.01 ms today) |
| R9 | fault (readability rule) | `FightHud.cpp` `TeamColour`; the health bar's fill | Team 1 is (70, 130, 255), team 2 (230, 70, 60): hue alone. The old health bar goes green, yellow, red: hue alone (it has a number). | A player who cannot tell red from blue cannot tell the teams in the kill feed and on the scoreboard. | A shape with the colour: a mason's mark per team (a square notch, a triangle notch) before each name and on the vitals' stripe. | a few quads |
| R10 | look | `BitmapFont` (5 x 9 cells, whole-number scales: 2 at 720 lines, 3 at 1080, 4 at 1440) | The text is readable at all 3 sizes (pictures `ui-*`). At 900 and 1000 lines the scale stays 2 and the text gets small: 18 px of 900. | Letters are plain and wide; small labels (the key digits at half scale) are 1 pixel per cell at 720 lines and hard to read. | Keep the font (it is ours and it fits a voxel game). Draw key digits at the full scale. A scale of 2.5 needs a new glyph path: not now. | 0 ms |
| R11 | look | goblins are green (`characters.md`), the meadow is green | `--lineup goblins` at noon: on the pale paving the goblins read by their dark outline of shade; a green goblin on green grass has no such help. In the mine the glowing eyes carry it. | An enemy the colour of the ground. | Open. The world's picture stays, so the answer is in the figures' own colours (characters.md). | - |

### Not checked in the review

- Motion: shimmer, trails behind moving figures, the readability of a fight. Headless pictures stand still.
- The UHD 620: every cost here is from the Windows test PC.
- Colour on the owner's panel (gamma, a dim laptop screen).

## The decision

The owner, 2026-12-17, after the 3 directions of phase 2 ([history](../history/render-style/directions-2026-12-17.md):
Ledger, Chisel and Slack, each a prototype in the world and in the HUD): "i like only ui from Slack in other Today
version is the best".

- **The world's picture stays as it is.** No change to exposure, tone curve, sky, haze, colours or edges. The findings
  R1 to R4 and R6 stay in the review as a record, with no work planned. The prototypes and their switch are removed:
  the shaders and the renderer are main's again.
- **The HUD takes the Slack look**: no panels, bars of small voxels, text with a shadow, loose voxels as markers. "The
  HUD's look" below is its rule set.
- R5 (the mine by day) is a fault, not a look. It needs the owner's yes with before and after pictures: open question 1.

## The HUD's look

One sentence: the HUD is made of loose voxels and plain text on the picture; nothing sits in a framed box. The shared
colours are `kHudShadow`, `kHudSlot`, `kHudSlotOn` and `kHudScrim` (`engine/src/core/Hud.cppm`); `HudStyle` carries them
for the game's widgets.

### Rules

| Part | Rule | Where |
|---|---|---|
| Panels | None. No fill and no frame behind a widget. `HudStyle::Panel` draws nothing; a widget still calls it for its place. | `src/GameHud.h` |
| Text | Light text with a shadow (black, alpha 170) one scale step down and right. A widget's text is `HudStyle::text` (235, 235, 240); a title is `title`; a hint is `dim`. | `HudStyle`, `HudCanvas::Text` |
| Bars | 10 voxels across (`HudCanvas::VoxelBar`, `HudStyle::Bar`): 7 px high and 1 px apart at scale 1 (14 and 2 px at 720 lines). The row stands in the middle of its rect. A full voxel has a lit top and a shaded right side. The last voxel of the value is lower (40 % to 100 % of the height). An empty voxel is a frame (white, alpha 70). | `engine/src/core/Hud.cppm` |
| A state on a bar | A white frame (alpha 230) on every voxel: the spawn protection. A dim fill in the bar's colour in the empty voxels: the mana that waits to refill. The frames pulse in the warning colour: low breath. | `HudStyle::Bar`, `BreathBar::Draw` |
| Slots | A spell slot, a tab or a small track: a black fill of alpha 70 (`kHudSlot`, `HudStyle::slot`), alpha 120 when selected (`slotOn`), a thin white line (`frame`, alpha 50). The selected slot's line is the element's colour, 2 px at scale 1. A prompt and a status row keep the same fill behind their one line. | `HudStyle` |
| A page of text | More than 3 lines (a talk, a note, the tally board, the key list): a black veil of alpha 96 (`HudStyle::Scrim`), no frame. | `kHudScrim`, `HudStyle::Scrim` |
| Menus | The picture is dimmed by the present pass (`DimBackground`, no quad). The title is twice the text size. The focused item is bright (245) with 3 loose voxels on each side of its label (4, 3 and 1 px at scale 1, in whole pixels at every scale); the other items are (200, 204, 212). | `Menu::Draw` |
| Sizes | Every size is a number of px at 360 lines times the whole-number text scale (2 at 720 lines, 3 at 1080, 4 at 1440). | `HudCanvas::TextScale` |
| The full map | Stays parchment with ink: it is an object of the world (a sheet of the survey), not a panel. | `hud.frag` `Parchment` |

### What each colour means

| Colour (display values) | Meaning | Never used for |
|---|---|---|
| (220, 70, 60) `health` | the player's health | a warning text |
| (90, 150, 255) `mana` | mana | water, frost |
| (255, 206, 110) `title` | a name: a quest, a page, the overcharge, a tally | a value that changes |
| (255, 90, 80) and (255, 110, 90) | not enough mana, a refusal | health |
| (110, 222, 240), (255, 196, 80), (255, 84, 66) | breath: calm, low, critical | anything else |
| the 4 element colours (`ElementHudColour`) | a spell's element, on its slot's line and its name | a team |
| (70, 130, 255) and (230, 70, 60) (`TeamColour`) | team 1 and team 2 | anything else; R9: a team also needs a shape |
| white, alpha 230, as a frame | protected | selection |

### Do and do not

- Do take colours and shapes from `HudStyle` (`Bar`, `Scrim`, `slot`, `slotOn`, `frame`, `text`, `title`, `dim`, `shadow`).
- Do draw a value that has a limit as a voxel bar, with its number beside it.
- Do give every state a shape too (a frame, a lower voxel, a marker), not only a colour.
- Do not draw a box with a frame behind a widget.
- Do not draw a quad that covers the screen (CLAUDE.md L6): use `DimBackground` or `EdgeVignette`.
- Do not add a colour literal for a meaning that the table above has, or for a shadow, a slot or a veil.

Pictures of the look: `tools/style-refs.sh OUT ui` (the 12 UI views at 3 sizes).

### Cost

The HUD pass is 0.01 ms before and after (m, the Windows test PC, `GPU hud`). A voxel bar is at most 70 quads (10
voxels with a frame of 4 quads and 3 quads of fill each); the old bar was 6. The play HUD stays far under the cap of
8192 quads.

### Not in this look yet

- The minimap: bright, with a white ring. Open question 3.
- The tabs of the settings page and of the spell wheel: the selected tab is a solid amber block.
- The classic spell bar (the old key scheme) and the gesture mode's panel: their own slot colours.
- The kill feed, the scoreboard, the round banners and the session's status lines: text with a shadow already, but with
  their own colour literals (R7).
- The key digits on the hotbar: half the text scale (R10).

## Parts

| Part | Content | State |
|---|---|---|
| 1. The HUD's shapes | `HudCanvas::VoxelBar`; `HudStyle` owns the look (`Panel`, `Scrim`, `Bar`, the slot colours); vitals, hotbar, spell wheel, quest tracker, prompts, pages of text, the breath bar, the pause menu and the settings page | built 2026-12-17 |
| 2. Every colour in `HudStyle` (R7) | The 146 colour literals of the UI code move into `HudStyle`; the kill feed, the scoreboard, the session HUD and the classic spell bar take the shared shapes | open |
| 3. Marks | Team marks beside the colour (R9); key digits at the full text scale (R10); the minimap's look | open |

## Contracts touched

| Contract | Change |
|---|---|
| `HudCanvas` | new `kHudShadow`, `kHudSlot`, `kHudSlotOn`, `kHudScrim`; new `VoxelBar` (`HudCanvas.VoxelBarShowsItsShareInTenVoxelsAndTheLastOneIsLower`) |
| `Menu::Draw` | no panel quad: `HudMenu.DrawDimsTheScreenAndDrawsTheItems` asks that no quad is as large as the menu's rectangle |
| `HudStyle` (`src/GameHud.h`) | new members `text`, `slot`, `slotOn`, `scrim`, `Scrim`, `Bar`; `Panel` keeps its signature and draws nothing; no name or signature changed |
| Shaders, `FrameUniforms`, sim, wire, hashes, material ids | none |

## Open questions (each with a recommendation)

1. **R5, the mine by day:** fix it? Recommended: yes, as a fault, with before and after pictures of the mine, the
   village and the castle for the owner, because walls may get a little darker at their foot. Nothing is done without
   the owner's yes.
2. **A veil behind the quest tracker?** At noon over pale ground its 3 lines have only their shadow. Recommended: wait
   for owner check 96; if the owner finds it hard to read, the tracker takes `Scrim`.
3. **The minimap** is the one bright, boxed part left. Recommended: part 3, with 2 pictures to choose from.
