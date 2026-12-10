# Ambient world: day and night, sky, weather, wildlife

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[fog|fog]] · [[fx-budget|fx budget]] · [[characters|characters]] · [[land|land]]

| | |
|---|---|
| Status | [amb-1]..[amb-4] built (2026-12-08), [amb-5] the same wildlife for every player built (2026-12-09), headless checks only; the owner's windowed look is owner checks 55-58. See "Stages" and "Measured". |
| Decided | - Owner (2026-12-08): rabbits, deer and butterflies in forests; a weather system; a day and night light cycle; stars in the night sky; clouds.<br>- Us (this design, 2026-12-08; the owner may veto): all of it is client presentation. Time and weather come from the session's tick and the region's seed on each side, so nothing travels and nothing changes gameplay ("Decision" 1-9). |
| Next | The owner's windowed look (owner checks 55-58). Then the open questions. |
| Open | Questions 1-4 in "Open questions" (each with the recommended answer). |
| History | - |
| Marks | "Code" = read on engine `4cfb121` / game `dbb846e`. "(m)" measured, "(e)" an estimate. |

## Decision

1. **Presentation only.** The sky, the sun and moon light, stars, clouds, rain, snow, weather fog and the animals
   are drawn on each client. No wire field, no server state, no protocol or player rule bump. No simulation code
   reads any of it: a hash, an op, a collider or a damage never depends on the time of day or the weather.
2. **Time and weather from the tick.** Both are pure functions of the region's seed and a tick
   (`fx::TimeOfDay`, `fx::WeatherAt`). A session client uses the server tick it already predicts
   (`net::Client::PredictTick`, as the villagers), so every player sees the same hour and the same weather within the
   client clock's lead (a few ticks). Offline uses the simulation's own tick and a fixed seed. The day length is the
   engine constant `fx::kDayLengthSeconds` (1200 s, 20 minutes). A per-session day length would need a `RegionDesc`
   field and a protocol bump: not now (open question 1).
3. **One light at a time.** The renderer has one shadowed directional light. By day it is the sun; at night it is the
   moon (opposite the sun, dim and blue). Between them (twilight) the direct light fades to zero and the sky carries
   the light. The sky disc of `VxSkyRadiance` draws the moon as it draws the sun. No new ray, no new pass.
4. **Nights are playable.** The moon gives 4 % of the sun's light, the night sky's ambient is a dark blue, and the
   frame's exposure rises up to 2.4x at night (an eye that adapts). Torches, glowing voxels and spell lights are not
   scaled, so at night they read brighter against the dark.
5. **Stars and clouds in the sky pixels only.** The composite pass's `SkyColor` adds stars (a hashed point per 3D
   cell of the view direction, turned with the hour) and one cloud layer (a plane 600 m over the camera, two octaves
   of periodic value noise, cover from the weather). Surfaces pay nothing. Clouds cast no per-pixel shadow: their
   cover dims the sun for the whole view (the cheap path).
6. **Weather is a schedule.** The tick is cut into slots of 6 minutes. A hash of the seed and the slot picks the
   slot's weather: clear 40 %, cloudy 25 %, rain 20 %, fog 15 %. Slot 0 (the first 6 minutes of a session) is always clear. The first 60 s of a slot blend from the
   previous slot's look. The look is four numbers: cloud cover, cloud darkness, precipitation and a fog factor. Rain falls as
   snow above 90 m (the mountain snow line of the audio beds) and `--weather snow` forces it. Weather is visual: it
   never changes movement, spells or damage.
7. **Rain and snow are particles near the camera.** At most 500 rain drops (each a streak of 4 particles 7 cm apart) or 900 snowflakes live in a box of
   22 x 22 m around the camera (4 m ahead of it), spawned by the game each frame from the shared pool (8192, fx-budget.md). Drops die on the first solid
   voxel. When the camera is under cover (a roof or rock within 10 m above, tested twice a second) nothing spawns.
8. **Wildlife is the same for every player, without the server** ([amb-5], 2026-12-09, after the owner's playtest:
   players saw different rabbits, deer and butterflies). Rabbits and deer live in herd cells on forest ground (the
   land map's `Forest` and `DarkForest` biomes); which animals a cell has comes from the region's seed and the cell,
   and where one is comes from its plan at the session's tick time (grazing and walking between spots near its home),
   so every client computes the same animal in the same place, as the villagers. They flee from every player (the
   other players' feet as each client draws them) and from blasts, and die in a blast with a puff of fur and a few red
   specks (particles: no body, no loot). A flight is each client's own (the others' feet lag a little), and so is a
   death (a client far from the blast never saw it): after a flight the animal walks back to its plan, a killed one
   stays away for 3 minutes on the client that saw it die. That is acceptable because no animal blocks, hurts or
   rewards anyone; true agreement on flights and deaths would need the server to step them (a message per animal),
   not worth it for presentation. Butterflies flutter by day over flowers and grass near the player as two wing
   particles each, from 12 m cells and the minute of the session's time, the same on every client.
9. **GPU-free logic with tests.** The cycle, the sky colours, the schedule and the animal brain are in
   `vortex.fx:ambient` and `vortex.fx:wildlife` (Core, no GPU). The game draws: `src/Ambient.*` writes the engine's
   sun, sky and fog each frame and spawns the precipitation; `src/Wildlife.*` makes the figures (own `FigureKind`
   makers for a rabbit and a deer on the 7-bone rig) and the butterflies. `Figures.*` is not changed.

## The day cycle

`fx::TimeOfDay` gives the time of day `f` in [0, 1) (0 midnight, 0.5 noon):
`f = frac(start + tick * tickSeconds / kDayLengthSeconds)`. The start is `fx::DayStart(seed)`, from 0.30 to 0.45 of
the day (07:12 to 10:48), so a new session begins in the morning. Offline the seed is fixed (start 0.36, 08:38).

The sun direction (x east, y up, z south, as the land map) at latitude 45 degrees and declination 23 degrees, hour
angle `H = 2 pi (f - 0.5)`:

- `up = sin(lat) sin(dec) + cos(lat) cos(dec) cos(H)`
- `east = -cos(dec) sin(H)`
- `south = -(cos(lat) sin(dec) - sin(lat) cos(dec) cos(H))`

The sun is up 64 % of the cycle (12.8 minutes; its noon elevation is 68 degrees), the night is 7.2 minutes, twilight
included. The moon is the opposite direction.

`fx::AmbientLook AmbientAt(f, weather)` returns the sun (or moon) direction and radiance, the sky's zenith, horizon
and ground colours, the fog colour and density factor, the star amount, the star turn, the cloud cover and darkness
and the exposure factor. The sky colours are keyed by the sun's elevation `e` (sine): night (`e <= -0.18`), twilight
(`e = -0.04`), golden hour (`e = 0.08`), day (`e >= 0.35`), interpolated linearly between keys. The direct light is
`3.0 * smoothstep(-0.02, 0.10, e)` times a colour that reddens near the horizon, times `1 - 0.75 * cover^1.5`. The moon
shines when `e <= -0.06`: `0.12 * smoothstep(0.06, 0.20, -e)` (blue-white) times the same cloud factor, so the
light is 0 at the switch from the sun to the moon. Weather turns the sky towards grey by its cover and darkness.

## Weather

`fx::WeatherAt(seed, tick, tickSeconds)` returns the blended `fx::WeatherLook`:

| Kind | Cover | Darkness | Precipitation | Fog factor |
|---|---|---|---|---|
| Clear | 0.15 | 0.0 | 0 | 1.0 |
| Cloudy | 0.6 | 0.15 | 0 | 1.2 |
| Rain | 0.95 | 0.7 | 1 | 2.0 |
| Fog | 0.7 | 0.2 | 0 | 5.0 |
| Snow (forced only) | 0.9 | 0.3 | 1 (snow) | 2.5 |

The fog factor multiplies the base fog density (the floor fog of `FogSettings::density`); the ground mist and the
dust puffs of fog.md are not changed. A pinned weather (`--weather`) has no blend.

## Rendering

- `graphics::SkySettings` gains `stars`, `starTurn`, `cloudCover`, `cloudDarkness`, `cloudOffset` (world metres) and
  `exposureScale`. The engine copies it as before.
- `FrameUniforms` gains two `vec4` at the end (contract: both sides, `LayoutContract.FrameUniformsMatchTheGlslBlock`):
  `skyLayer` (x stars 0..1, y star turn in radians, z cloud cover 0..1, w cloud darkness 0..1) and `skyClouds` (xy
  the cloud layer's offset in metres, wrapped to the noise period; zw the cos and sin of the star turn). The exposure
  scale multiplies `ambientParams.w`.
- `composite.glsl` `SkyColor`: clouds and stars only when their amount is above 0 (a uniform branch), only in sky
  pixels. Two paths, chosen by `RenderSettings::skyDetail` (the feature bit `VX_FEATURE_SKY_DETAIL`):
  - **Cheap (the default, for the UHD 620):** one cloud octave (four hashes a sky pixel) with a softer edge, and no
    clouds under cover 0.2 (a clear day's sky costs one compare).
  - **Detailed (`--fog medium|high`, or `--sky high`):** two octaves; the fine one is skipped where the coarse one
    cannot reach the threshold.

  Both: one hash a corner, and the cloud colour only where the density is above 0. The noise is periodic in 1024 cells of 700 m,
  so the wrapped offset never jumps. Stars: one hash a 3D cell (600 cells across the radius, the cell's three coordinates mixed into one PCG round); 4 cells in 4096 hold a
  star, 0.4-0.6 into the cell with a glow under 0.38 cell, so none is cut at a cell face. The window edge's fade over
  terrain uses the sky without the layers.

## Wildlife

`fx::StepAnimal` steps one animal from its state, the players' positions (the viewer and, [amb-5], the others), the
blasts of the frame and a ground query that the game supplies (height, walkable, and whether the spot is forest
ground). States: `Graze` (stand, head down,
2-6 s), `Walk` (to a point 3-10 m away at a slow pace, at most 12 s), `Flee` (away from the threat at full speed until
it is past the safe distance, a rabbit at most 5 s, a deer 6 s), `Dead`. A rabbit hops at 1.0 / 6.0 m/s (walk / flee),
notices the player at 9 m and is safe at 25 m; a deer walks at 1.2 / 9.0 m/s, notices at 18 m and is safe at 35 m. A
blast within 30 m makes every animal in range flee; a blast within its radius plus 1 m kills it. The animal samples
the ground under it every 0.5 s while it stands still (`fx::kGroundRecheck`) and at once after a blast within 30 m, so
it stands on ground a spell or a blast lowered or raised. It steers round ground it cannot take (water, trunks, steps
over 0.5 m for a rabbit, 0.7 m for a deer) with probes ahead. Its random numbers come from a counter-based hash of its
id and step: the brain has no global state and is the same in every run of a script.

**Herds** ([amb-5]). The world is cut into herd cells of 48 m (`fx::HerdOfCell`). A cell has a group with a chance of
0.55: its home is a hashed point inside the cell, and the group exists only when the site query calls the home
walkable forest; it is deer (1-3, chance 0.35) or rabbits (1-2). Ids, kinds and homes are a hash of the seed (the
region's) and the cell. The site query is the land map (`Wildlife::Site`: the biome and `voxel::LandHeight`, the same on
every client whether its chunks are loaded or not); the classic terrain has none and uses the voxels. An animal's plan
(`fx::HerdPoseAt`) is closed-form in the session's time: periods of 20 s (a rabbit) or 24 s (a deer), each animal's
shifted by a hashed offset; in period k it grazes 3-8 s at spot k, then walks to spot k + 1 at its walking pace and
grazes there. A spot is a hashed point within 5 m (a rabbit) or 9 m (a deer) of the home on walkable site ground (3
tries, else the home), so a walk takes at most 15 s and ends inside its period. `fx::StepHerdAnimal` puts an animal on
its plan on the voxel ground there, turning and pacing as a living one does; a player within its notice distance or a
blast starts a flight as `StepAnimal`; afterwards it walks back to where its plan is now at twice its walking pace and
is on it again within 0.5 m (or after 20 s of trying). `fx::WildlifeSpawner` looks at the cells whose middle lies
within 70 m of the viewer four times a second and brings out each animal not yet out where its plan has it (one over
ground this client has not loaded waits for it); an animal goes when its cell's middle is past 84 m, and a killed one
stays away for 180 s on that client. There are no caps: a forest has about 4 groups within 70 m. Scripts and tests can
still place free animals (`Spawn`), which keep the old brain and go past 80 m.

Limits of the herd agreement (known, accepted for [amb-5]): every client reads its own clock (the session tick that
its prediction leads by a few ticks), so the same animal can stand 0.1-0.3 m apart on two screens. On its plan an
animal does not probe its path: a walk between two spots can cross a trunk or a narrow stream; only a flight and the
walk back steer. The classic terrain (no land map) asks this client's voxels for the site, so two clients can disagree
there and each animal there costs about 9 ground rays a frame; the sessions that players use have a land map. A flight
and a kill stay on the client that saw them. True agreement on flights and kills needs the server to own the animals
(open question 4).

Butterflies ([amb-5], `fx::ButterfliesOfCell`): cells of 12 m; each cell has 0-2 butterflies a minute (each cell's
minutes start at a hashed offset), at hashed spots, from the seed, the cell and the minute. The game shows those within
18 m in daylight (`sun elevation > 0.05`) and without rain, each over the flower, grass or fern voxel under its spot
(none where there is none), and the pose is `fx::ButterflyAt` of its id at the session's time. A butterfly comes and goes at its cell's minute
edge, so one can appear or go in view.

## Headless flags (game)

| Flag | What it does |
|---|---|
| `--time-of-day dawn\|noon\|dusk\|night\|H` | Fixes the clock at that time (H in hours, 0-24; dawn 04:30 and dusk 19:30 with the sun on the horizon, noon 12:00, night 00:30 with the moon 22 degrees up). `--night` is `--time-of-day night`. Offline and in a session client. |
| `--weather clear\|cloudy\|rain\|fog\|snow` | Pins the weather (no schedule). Offline and in a session client. |
| `--wildlife` | Offline script: spawns a deer and two rabbits 6-10 m before the camera on the ground and butterflies at the feet, flees them at frame 220 and blasts one rabbit at frame 300. Expects 1 kill and the flight. |

Headless runs without `--weather` pin clear weather with no cloud layer, and without `--time-of-day` hold the clock
at its first frame (08:38 offline): the gates' pictures, particle counts and GPU passes do not drift with the hour.
Their pictures changed once with [amb-1] (the sun of 08:38 in place of the old fixed sun). While the editor is open
the clock and the weather wait, so its Environment panel owns the sun, sky and fog. Exit lines (docs/verify.md): `Ambient: time HH:MM (f F[, fixed|, held]), sun elevation E deg, sun|moon light,
stars S, clouds C, exposure xX`, `Weather: W[ (pinned)] (cover C, precipitation P[ as snow], fog xF), N drops made,
pool peak P, spawn T ms per frame` and `Wildlife: N spawned (R rabbits, D deer alive), A alive at most, F fled, K
killed by blasts, B kill puffs, M butterflies, update T ms per frame (max U)`.

## Cost

Targets on the UHD 620 at 768x432: the sky additions at most 0.10 ms on a view with sky (composite pass), rain and snow
at most 0.25 ms CPU a frame (spawn, simulate, sort), wildlife at most 0.15 ms CPU. Measured values: "Measured".

## Stages

1. **[amb-1] Sky and day and night.** `fx::TimeOfDay`, `fx::AmbientAt`, the moon swap, the exposure scale, the game's
   `Ambient` driver offline and in a session, `--time-of-day`. Tests: `DayCycle.*`.
2. **[amb-2] Clouds and stars.** `SkySettings` and `FrameUniforms` fields, `SkyColor` in the composite pass. Tests:
   `LayoutContract.FrameUniformsMatchTheGlslBlock`, `DayCycle.StarsOnlyAtNight`.
3. **[amb-3] Weather.** `fx::WeatherAt`, the rain and snow particles, the fog factor, `--weather`. Tests: `Weather.*`.
4. **[amb-4] Wildlife.** `fx::StepAnimal`, `fx::WildlifeSpawner`, the rabbit and deer figures, butterflies, the blast
   hook, `--wildlife`. Tests: `Wildlife.*`.
5. **[amb-5] The same wildlife for every player** (2026-12-09). Herd cells and plans from the seed and the session's
   time (`fx::HerdOfCell`, `fx::HerdPoseAt`, `fx::StepHerdAnimal`), the other players as threats, butterflies from
   cells (`fx::ButterfliesOfCell`). No wire change. Tests:
   `Wildlife.TwoClientsShowTheSameAnimalsWhereverTheyStandAndWheneverTheyJoined` and the herd tests.

## Measured

2026-12-08, dev build, the owner's Windows PC ("Intel(R) Graphics", not the UHD 620), headless 768x432, after
`World: window filled`, camera `--camera=-1,61,65,-0.241,0.35` (about 60 % sky), 120-frame medians, 3 runs each, the
same in all 3 (m). Composite pass, main before the change: 0.06 ms.

| Sky | Noon clear | Rain (cover 0.95) | Night cloudy (stars and clouds) |
|---|---|---|---|
| Cheap (`--sky low`, the default) | 0.06 ms (+0.00) | 0.08 ms (+0.02) | 0.09 ms (+0.03) |
| Detailed (`--sky high`) | 0.09 ms (+0.03) | 0.09-0.10 ms (+0.03) | 0.10 ms (+0.04) |

| CPU | Value |
|---|---|
| Rain spawn (500 drops x 4 particles) | 0.001 ms a frame; pool peak 1634 of 8192; particles pass 0.00 ms |
| Wildlife update (3 animals, 9 butterflies) | 0.012-0.014 ms a frame on average, 1.1 ms max (the first frames) |

UHD 620 (e: its passes run about 5x slower than this PC's, ROADMAP "Performance" 2026-12-07): the cheap sky 0 ms on
a clear day, about 0.10 ms in rain and 0.15 ms on a cloudy night on this sky-filled view, less with less sky in view;
the detailed sky 0.15-0.20 ms. Owner check 56 measures both there.

## Open questions (each with the recommended answer)

1. **A per-session day length?** Recommended: not now. Add a `dayLength` byte to `RegionDesc` with the next protocol
   bump that needs one, and read it from the session file then.
2. **Night sounds and night creatures?** Recommended: the audio beds switch to night variants with [audio-4]
   (crickets, owls); bats or moths later.
3. **Cloud shadows on the ground?** Recommended: not on the UHD 620. On a GTX 1650 tier, one noise lookup in the
   lighting pass's sun term (cost to measure).
4. **Animals that agree between players (hunting)?** Settled in part by [amb-5] (2026-12-09): every client shows the
   same animals in the same places from the seed and the session's time; flights and deaths stay each client's own.
   Recommended for the rest: only with a gameplay reason (hunting, loot); then the server steps them as it steps
   goblins, from the same brain, and sends their states.
