# Land detail: the small things that make the ground look designed

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[land|land]] · [[lod|lod]] · [[perf|perf]] · [[ambient|ambient]] · [[fog|fog]] · [[water|water]] · [[exposure|exposure]]

| | |
|---|---|
| Status | Designed 2026-12-15. Built 2026-12-15: `[ground-1]` (the ground colour map), `[ground-7]` (relief), the first part of `[ground-4]`..`[ground-6]` (covers, small things, road edges). |
| Decided | - The owner, 2026-12-15: "there on screen really good to see problems with generating terrain, no gradient for textures, we hve done great work by filling world with trees, and ends same for structures, but that not all what should have bold world to be great designed, every small thing road, rocks, pebble, grass, mointain relief, ground voxel, biome specific embient affect on players mark for game, so plan slot to pay attention to small details and cheap realistic terrain".<br>- Us: colour first. A colour stage changes no voxel, no collision and no hash.<br>- The owner, 2026-12-15, after the colour stage: "add more details and structural deepness in terrain". So relief and the small things came next.<br>- Us: relief is added after the plans, not in the bake. A trial with relief under the plans moved the village and 16 pinned plans. |
| Next | `[ground-2]`, after the owner looked at the relief |
| Open | "Open questions" 1-7, each with a recommended answer. |
| History | - |
| Marks | **(m)** measured, **(c)** computed, **(e)** estimate. Code read at engine `1753f57`. |

Related: [land.md](land.md) "Nature", "Points of interest and roads", "From the map to voxels" (what stands today),
[lod.md](lod.md) (the view distance), [perf.md](perf.md) (the frame budget), [ambient.md](ambient.md) (day, weather,
animals), [fog.md](fog.md) (haze and mist), [goblin-mines.md](goblin-mines.md) (the mine's yard and hill).

## Decision in brief

1. **Colour before shape.** Most of what looks cheap on the owner's picture is colour. The client can repair that with
   one small texture, and the world's voxels stay as they are.
2. **One ground colour map.** The client bakes the land's surface colour at 4 m a texel, with gradients by moisture,
   height, slope, side of the hill and wide noise. The shader blends each ground voxel into it ("The ground colour map").
3. **One rule chooses the cover.** The generator and the colour map use the same function, so they cannot disagree.
4. **Then the covers follow the land.** Soil lies under trees, mud at water, moss on the shady side, scree under
   cliffs. The border between two covers is ragged, not a line.
5. **Then small things, roads and relief.** Pebbles and tufts are single voxels without collision. Roads get a worn
   middle, ruts and ragged edges. Mountains get ridges, gullies, ledges and scree.
6. **The far view stays calm.** Detail of one voxel fades before a voxel is as small as a pixel. Only detail of several
   metres stays in the distance.
7. **Everything has a cheap path.** Each shader effect has a flag and a budget for the UHD 620. Voxel detail has no
   shader cost and a slot budget.

## The views

`tools/land-views.txt` holds 14 fixed cameras. `tools/land-views.sh OUT` draws them, so each stage repeats the same
pictures. 9 are near (the game's window at eye height) and 5 are far (`--far-view`, 368 m, no fog).

| View | What it shows |
|---|---|
| `meadow`, `foot` | flat grassland; the meadow at the foot of the mountain |
| `forest`, `far-forest` | the forest floor between the trees; forest, dry ground and an islet from above |
| `mountain`, `far-ridge` | a trail high on the slope; the whole ridge over the village |
| `road` | the road to the village's gate |
| `desert`, `far-desert` | dunes and the rock that rises from them |
| `coast`, `isle`, `lake` | the beach; a small island; the mill pond's bank |
| `far-castle`, `far-meadow` | the owner's picture from the same side; the meadow from the mountain |

**Two biomes do not exist on the owner's map (m).** The map has sea (151 915 pixels), forest (75 934), mountain
(45 133), desert (26 820), grassland (5 034) and lake (1 724). It has no pixel of `DarkForest` and none of `RockIsle`:
the islands are drawn as mountain. The code of both biomes stays, and open question 3 asks for them.

## The faults, and the code that makes each

| # | What the pictures show | The code that makes it |
|---|---|---|
| F1 | Grass, rock and snow are one flat colour each. The only variation is the voxel's own brightness (3-20 %), which is the same everywhere. | `RegisterDefaultWorldMaterials` (one colour a material), `VxAlbedo` (one brightness factor) |
| F2 | Brown and dark green round blobs cover the forest at even distances. They ignore trees, water, slope and paths. | The forest case of `CoverOf` (`LandGenerator.cpp`): one value noise of 7 m with 2 thresholds |
| F3 | A row of sharp tongues marks the border of the mountain and the meadow. | `Sampler::BiomeCell` takes the nearest 4 m cell after a shift by a 16 m noise; the `Mountain` case switches rock at slope 0.55; `hardness` is also per cell |
| F4 | The mountain is a smooth noise surface. It has no ridges, gullies, ledges or scree. | `Sampler::Height`: Catmull-Rom over 4 m cells plus 2 octaves of value noise (9 m, 3.5 m, 1.6 m high). The bake makes strata cliffs only where the fine grid is steeper than 0.4 |
| F5 | Dark and light stripes follow the contours of far slopes. | Each voxel step shows a bright top and a dark side. `VxEncodeNormal(hit.normal)` gives the two faces of one slope two normals |
| F6 | The meadow holds flower discs and nothing else: no stone, no tuft, no tall grass. | `BiomeOdds`: 18 % flowers, 3 % shrubs, 1 % boulders in a 3 m cell. No feature is smaller than a boulder |
| F7 | A road is a brown strip with a sawtooth edge. | `LandSurface::Road` is a 1 m cell of the fine grid; `CoverOf` turns it into dirt. Its width is fixed (1.6 m, a trail 0.9 m each side) |
| F8 | Mountain, desert, forest and meadow have the same air, light and particles. | `SkySettings` and `FogSettings` have one style for the world; the biome is not an input |
| F9 | The beach and the desert have the same white sand up to a hard edge. | `Cover::Beach` and `Cover::Dune` are the same material |

## The ground colour map

Built in `[ground-1]`. It repairs F1 and F9, and softens F2, F3 and F7.

### The ways we compared

| Way | Good | Bad | Cost on the UHD 620 (e) |
|---|---|---|---|
| A. Noise in the shader by position and height | no data, no bake | It knows nothing of water, biome or slope: the blobs stay. Several octaves are expensive | 0.3-0.6 ms |
| B. More materials (grass 1-8) | no shader cost | It changes voxels, hashes and the wire's palette, uses ids (255 at most), and gives hard steps | 0 |
| C. A colour per chunk or per column in the chunk data | exact | It changes the chunk's contract and 12 288 slots grow | 0.1 ms |
| **D. A small colour map baked from the land map (chosen)** | It knows everything that the generator knows; one fetch; filtered, so it never shimmers | A bake at start; 3.7 MiB | see "Cost" |

### The bake

`voxel::BakeLandTint` (`vortex.voxel:landtint`) runs once on the client, offline and in a session. A server never
runs it. Nothing travels: each client has the land map already.

1. `SampleLandGround` reads the natural ground every 2 m: height, slope and the top material. It uses the generator's
   own `CoverOf`, so the two always agree. Open sea is skipped.
2. Each sample gets a colour from its material and 6 inputs: noise of 120 m and 34 m, the distance to fresh water (up
   to 36 m), height, slope, and whether the slope looks north. Grass goes from lush to dry. Rock goes from cool to warm
   and takes lichen where it is low and gentle. Sand goes from pale to ochre, to red-brown in the desert, and is dark
   where the sea wets it.
3. A tent blur of 5 samples along each axis mixes the colours over about 10 m. This is what softens the borders.
4. 2 x 2 samples make one texel of 4 m. Alpha holds the natural ground's height. Where a solid of
   Hollowkeep or of a wayside structure meets the ground (4 m up or down), it holds `kLandTintBuilt` instead.
   The texels beside it hold the height less 4 m (`kLandTintFade`), so the share fades out over about 1 m.

### The shader

`GroundColor` in `composite.glsl` runs only for a world voxel whose material has a share (`Material::landTint`).

- **The share.** `VxLandTintShare`: grass 0.70, dry grass 0.75, sand 0.65, moss 0.60, litter and mud 0.50,
  snow 0.40. These take the map everywhere. Stone (0.65), gravel (0.60) and dirt (0.35) take it only within
  0.75 m of the natural ground, and not at all beyond 2 m. A cave, a cellar or a crater's floor keeps its own colour,
  and so does a wall.
- **The grain.** Each voxel takes a little more or less of the map. Where two covers meet, the voxels differ from the
  map, so the grain breaks the line up. Inside one cover the grain is light: a few percent of brightness.
- **The patches.** One value noise of 2.5 m makes warm and cool patches of a few steps.
- **The far view.** The grain and 70 % of the material's own brightness jitter fade out while a voxel's face
  shrinks from 3 pixels to 1, the tilt of the face included. The map and the patches are many pixels wide at every distance.

### What it does not do

- A piece of turf that breaks off is an object, not the world: it shows the material's plain colour.
- Flowers, leaves and trunks keep their colours (`[ground-2]` can tint them).
- The minimap keeps its own colours.
- Ground that water shows keeps its plain colour: the bed seen through the shallows, and what a camera under water sees in
  the surface over it (the bank, the mirrored bed). The bed and the banks in front of that camera take the map.
- A world without a land map (classic terrain, the arena, the playground) looks as before.

## Relief

The generator adds relief to the map's ground (`LandGenerator.cpp`, `Sampler::Shaped`). The bake, the roads and every
plan keep the ground without it (`LandHeight`). So no site, road or castle moves, and their golden hashes stay.

| Kind | Where | What it does |
|---|---|---|
| Gullies | mountain, rocky isle | creases of warped 46 m noise cut 0-2.4 m |
| Buttresses | the same | 38 m noise moves the ground by 1.5 m up or down |
| Ledges | the same | layers of 4.4 m that tilt slowly (90 m noise): 55 to 82 % of a layer is a tread that climbs 0.7 m, the rest is a face that climbs 3.7 m. Each layer has its own face and runs out in its own places (24 m noise), so the spacing is uneven and the slope goes through between them |
| Dark seams | in all steep rock, a sea cliff and a road cut too, at the top of some layers; a seam ends where its layer runs out | `stoneDark`, up to 0.6 m thick. A crater shows them too |
| Hummocks, swales | meadow, forest | 15 m noise of 0.45 m up or down; soft channels 0.8 m deep |
| Outcrops | meadow, forest, in groups | up to 5 slabs of rock, 0.25 m each, so a player steps up nearly everywhere. No tree and no flower stands on them |
| Dunes | desert | crests 2 m high and about 50 m long, across one wind |

- **The mask.** `PlanLandRelief` gives each 4 m cell a share, 0 to 255. It is 0 within 8 m of every castle record and
  every structure's bounds and full from 28 m on. The castle keeps 100 m round its keep (full from 150 m), the village, the landing,
  the cave and the landmark keep 50 m (full from 85 m). A road keeps 8 m on each side (full from 24 m), so no wall
  and no drop stands at its edge. A bank or a shore keeps 4 m (full from 20 m). Rock below 11 m and soil below 4 m takes
  less, so no dry hollow goes under the sea.
- **The two heights.** `LandHeight` is the plans' ground. `LandReliefHeight` is the generated ground, at most
  `kMaxLandRelief` (8.5 m) away from the baked height and equal to `LandHeight` at everything planned. The game's
  helpers start from `LandHeight`. Animals and the dragon's ground camera then probe the voxels.
- **The structure bench** switches the relief off (`LandGeneratorSettings::relief`), because it plans and checks on
  `LandHeight`.
- **Walking.** A player stands on 50 degrees and steps 0.35 m. `LandRelief.APlayerFindsAWayOverTheLedges` floods a
  slope of 31 degrees from its foot and reaches more than 95 % of it.
- **Covers that follow it.** Ledges hold gravel in patches. Dry grass ends between 38 and 60 m, not at one height. Snow
  leaves the faces bare. A road's edge is ragged by 0.7 m, and 1 patch in 10 of it is gravel.

### The small things that are built

`PlaceSmallThings` puts at most one thing in each 0.5 m cell, inside the cell, so a chunk needs no neighbour. Tufts and
stones gather in patches (noise of 7 and 10 m).

| Thing | Voxels | Chance in a cell: meadow, dry grass, gravel, rock |
|---|---|---|
| Tuft (`fern`, `reed`: no collision) | 1-4, 1 high, 1 in 8 is 2 high | 11 %, 12 %, 1 %, 0.3 % |
| Pebble | 1 | 0.6 %, 2 %, 10 %, 3.5 % |
| Stone | 1-5, 1-2 high | 0.3 %, 1 %, 4 %, 1.5 % |

The chances are multiplied by the patch noise (0-3 for tufts, 0-2 for stones). None stands on a road, a shore, a site or
within 1.5 m of a structure (4.5 m of the castle). Tufts take the ground colour map, so they match the meadow's green.

## The next layers

### Natural borders and ground covers

- **The edge.** The cover rule gets a score for each cover in place of `if` steps: slope, height, distance to water,
  distance to a tree, hardness. The highest score wins. Each score gets noise of 1.5 m and a hash of the column, so an
  edge becomes a band of 1-3 m with islands of both covers.
- **The biome border.** The scores of the 4 nearest cells mix by distance, in place of one nearest cell. This removes
  the tongues (F3).
- **Under trees.** The tree grid is known before the cover (`PlaceNature` draws from a hash). Litter follows the crowns
  and stays thicker to the north. Open forest ground keeps grass.
- **Trodden earth.** Dirt and short grass lie within 3 m of a door, a gate or a well, with ragged ends.
- **Water's edge.** Wet sand and mud lie 0-1 m from the water, then a line of gravel, then grass.
- **Moss** grows on the north side of rock below 45 m and near fresh water.
- **Strata.** Rock holds bands 0.5-2 m thick that tilt slowly (a plane of noise of 90 m). Each band is stone or dark
  stone. A spell's crater shows them too, because they are voxels of the generator.
- **Cost.** The cover rule grows by about 4 noise reads a column (e): 4 us a chunk of about 50 us.

### Small things

A voxel is 12.5 cm, so a pebble is 1 voxel and a stone is 2-12 voxels. Shader detail cannot give them an outline, so all
of these are voxels. Tufts, tall grass, reeds and leaves have the foliage flag: no collision, as today's flowers. A
pebble is 1 voxel high and a player steps over 0.35 m, so it does not stop a player, a goblin or a cart.

| Thing | Voxels | Where | Density in the open (e) |
|---|---|---|---|
| Pebble | 1, gravel | roads' edges, stream banks, below rock, desert | meadow 1 in 12 m2, scree 1 in 1 m2 |
| Stone | 2-12, half sunk | meadow, forest, mountain foot | meadow 1 in 60 m2 |
| Tuft | 1-3, 2 high | grass, denser at a border, at a wall, at a stone | meadow 1 in 3 m2 |
| Tall grass field | 2-4 high, 4-12 m wide | meadow, away from roads; it bends to the wind only in the far future | 1 field in 900 m2 |
| Reeds, rushes | 4-9 high | fresh banks, in stands | 1 stand in 12 m of bank |
| Fallen leaves | film on grass, 1 | within 4 m of a broadleaf tree | 1 in 2 m2 |
| Roots | wood, 1 high | 1-2 m from a thick trunk | 2-4 a tree |
| Gravel fan | gravel, 3-8 m | where a gully meets flat ground | each gully |
| Dry bush, bones | 4-20 | desert | 1 in 200 m2 |

- **Where they never stand:** the roads' middle, a structure's footprint and 1.5 m round it, a spawn area, a door's way,
  the castle's approach. `PlaceNature`'s masks do this today.
- **The structure bench** sees them as it sees flowers: foliage weighs nothing, and a pebble is below `MinPieceVoxels`.
- **The slots.** Small things stay in chunks that hold the surface already, so they add bytes to no new slot. The
  budget is 2 % more slots in the normal view (e), under 7000 in total.
- **The far view.** A tuft is below a pixel past 90 m. Its colour is near the ground's, so it does not sparkle.

### Roads

- **Width.** The half width changes between 1.2 and 2.0 m over 25 m of road (a trail 0.6-1.0 m). It is wider at a gate, a
  bridge and a crossing.
- **The profile.** 2 ruts, 0.25 m wide and 1 voxel deep, 1.1 m apart, with grass on the crown between them outside the
  village. The worn middle is dirt, the sides are gravel and dirt, then short dry grass.
- **The edge.** The distance to the road's line decides, not a 1 m cell. Noise of 1.5 m and a hash move it by 0.5 m.
- **Repairs.** Every 60-90 m one of: planks over a wet place, a patch of cobbles, a line of kerb stones.
- **Streams.** A small stream under a road gets a stone drain 3 voxels wide with a slab over it. Larger water keeps the
  timber bridge.
- **The ground beside the road.** Pebbles thrown out, a ditch of 1 voxel on the uphill side, a milestone or a cairn.

### Mountain relief

Built as "Relief" above. Still to do: gravel fans where a gully meets flat ground, and gullies that follow the drainage
(`LandMap::flow`) where the map is steep enough to have one.

### A mood for each biome

The client reads the biome round the camera from the land map (5 x 5 cells) and mixes the weights, so a border takes
about 20 m to cross. It then follows the weights over 4 s. Day, weather and the fog preset stay on top.

| Biome | Air and light | Particles (within 18 m) | Sound and animals |
|---|---|---|---|
| Meadow | clear, warm horizon, haze 0.8 | pollen in the sun, seeds in wind | larks, grasshoppers, butterflies (today) |
| Forest | green-grey horizon, ground mist in the morning | single falling leaves | wind in leaves, a woodpecker, deer (today) |
| Mountain | cold zenith, thin haze, hard light | dust or snow along the ground over 60 m | wind that follows the slope, a raven |
| Desert | ochre horizon, haze 1.5, warm bounce | sand streaks 0.3 m over the ground | a low wind, a lizard |
| Coast | pale blue, light haze | spray at the breakers | waves, gulls |
| Lake shore | mist over water at dawn | midges over the reeds | frogs at dusk |

- **No new pass.** The tints go into `SkySettings` and `FogSettings`, which exist. Particles use the existing pool, 150
  at most. Weather wins: rain turns pollen and dust off.
- **No gameplay.** Sight does not change: the fog's distance stays in the preset's range.

### The mark on the player

The owner wrote "biome specific embient affect on players mark for game". We read it in two ways (open question 1).

1. **The world leaves a mark on the player (the goal).** The figure shows where it was: mud and wet to the knee, pale
   dust in the desert, snow on the shoulders, soot after fire. 4 amounts (wet, mud, dust, snow) rise and fall over
   20-60 s. Each client computes them from the figure's position, the cover under it and the weather, so nothing
   travels. The object pass tints the figure by height. The player also hears the ground (steps on gravel, wet mud).
2. **The player leaves a mark on the world (small, optional).** Footprints in sand, snow and mud, and grass pressed flat.
   A ring of 256 marks on each client, from the positions that it has already: no network cost. They are dark ovals in
   the ground shading, not voxels. They fade after 60 s. A mark that everybody sees the same, with voxels, would cost a
   terrain operation a step (about 20 bytes x 2 steps a second a player to every player in range) and is rejected.

## Cost

Budgets for each effect. The frame's budget and its split stay as in the roadmap.

| Effect | Budget on the UHD 620 | Cheap path |
|---|---|---|
| Ground colour map `[ground-1]` | 0.30 ms at 768 x 432 (e) | `--no-land-tint`: 0 |
| Far normals, foliage tint `[ground-2]` | 0.15 ms (e) | the same flag |
| Biome mood `[ground-3]` | 0.05 ms, 0.02 ms CPU (e) | fewer particles on fog preset low |
| Covers, small things, roads `[ground-4]`..`[ground-6]` | no shader cost; at most 10 us a chunk and 2 % more slots (e) | none: the voxels are the same for all |
| Relief `[ground-7]` | no shader cost; "Measured (`[ground-7]`)" | `LandGeneratorSettings::relief`, for tools and tests only: all players need the same voxels |
| The mark on the player `[ground-8]` | 0.03 ms (e) | off with the flag |

### Measured (`[ground-1]`)

Intel Graphics (Core Ultra), composite pass at the game's default size, medians of 3 rounds on 2026-12-15. "Off" is
`--no-land-tint` in the new build. Other work ran on the PC, so the last column gives composite divided by G-buffer of
the same run, which does not follow the clock.

| View | Before (m) | On (m) | Off (m) | Composite / G-buffer, before -> on (m) |
|---|---|---|---|---|
| `far` (G21's camera) | 0.18 ms | 0.20 ms | 0.20 ms | 0.21 -> 0.23 |
| `probe` | 0.26 ms | 0.30 ms | 0.29 ms | 0.24 -> 0.27 |
| `lake` | 0.35 ms | 0.37 ms | 0.34 ms | 0.37 -> 0.39 |
| `foot` | 0.25 ms | 0.27 ms | 0.24 ms | 0.14 -> 0.15 |

The map costs 0.01-0.04 ms here. The UHD 620 has about a quarter of this GPU's speed, so expect 0.05-0.15 ms there (e).
The bake takes 0.28 s on the client when a map loads (m), and the texture takes 3.7 MiB (c).

### Measured (`[ground-7]`)

`vortex_land --chunk-cost`, one thread, 3 runs each way round with other builds on the PC, so the times are rough.

| Place | Without relief | With relief | Chunks |
|---|---|---|---|
| Round the spawn | 120-137 us a chunk | 112-158 us | 7359 to 7391 (+0.4 %) |
| Round the castle | 269-372 us | 251-407 us | 9759 to 9990 (+2.4 %) |
| Round 7 sites | 100-146 us | 107-194 us | 7707 to 7780 (+0.9 %) |

The whole frame on the GPU, Intel Graphics (Core Ultra), sum of the passes, the fastest of 3 rounds on 2026-12-16 with
other builds on the PC. "Before" is the build without the colour map and the relief.

| View | Before (m) | With both (m) | Chunk slots |
|---|---|---|---|
| `far` (G21's camera) | 6.55 ms | 6.76 ms | 3557 -> 3569 |
| `probe` | 12.45 ms | 12.43 ms | 4532 -> 4553 |
| `lake` | 9.84 ms | 9.88 ms | 3356 -> 3357 |
| `foot` | 12.90 ms | 12.87 ms | 4606 -> 4705 |

The difference is at most 0.21 ms, and one build varies more than that from round to round. The map does not flicker: 2
frames in a row differ by the same amount with it and with `--no-land-tint` (0.09 % and 0.08 % of the pixels change by
more than 8 of 255).

## Rules for every stage

- **Presentation** (`[ground-1]`, `[ground-2]`, `[ground-3]`, `[ground-8]`): the client only. It may use floats and libm.
  No voxel, hit, move or byte reads it.
- **Generation** (`[ground-4]`..`[ground-7]`): the server and every client run it. Only `+ - * /`, `sqrt` and `floor` on
  floats and integer hashes decide a voxel (land.md "From the map to voxels"). Each stage moves the land golden hash once,
  in one commit, and `buildHash` refuses an old client.
- **The branches.** The castle terrain, the goblin mines and Ice Peaks move structure hashes. Relief moves only
  `kLandSamplingGoldenHash`, so a merge takes both sides and prints that one hash again.
- **Fights.** Nothing of a stage gives cover in a spawn area, blocks a goblin's way point or stops a spell that passed
  before. Small things have no collision or stay under the step height.

## Stages

| ID | Stage | Kind | State | Commits (engine / game) |
|---|---|---|---|---|
| `[ground-1]` | **The ground's colour.** The colour map, the share per material, the far fade, the views tool. Visible: gradients and soft borders everywhere | colour only | Built 2026-12-15 | - |
| `[ground-2]` | **The calm far slope.** A far face turns its normal towards the smooth ground's (the map's height gives it), so the stripes of F5 go. Leaves and needles take a part of the map. Rock bands by height on steep rock, in colour. Files: `composite.glsl`, `lighting.frag`, `shading.glsl`. Tests: the normal's share, 0 near the camera. Est. 2-3 d | colour only | Designed | - |
| `[ground-3]` | **A mood for each biome.** The biome weights at the camera, tints, particles, sound beds, 2 new animals. Files: the game's `Ambient*`, `vortex.fx`. Tests: weights sum to 1, a border takes 20 m, rain wins. Est. 3-4 d | colour only | Designed | - |
| `[ground-4]` | **Covers that follow the land.** The scores, the ragged edges, soil under trees, the water's edge, strata. Files: `LandGenerator.cpp`, `LandTint.cpp`. Tests: golden hash, no tongue longer than 6 m at a border, chunk time. Est. 3-4 d | voxels, hash moves | Part built 2026-12-15 (ledge gravel, uneven grass and snow lines, ragged outcrops); the scores are open | - |
| `[ground-5]` | **Small things.** Pebbles, stones, tufts, tall grass, reeds, leaves, roots. Files: `LandGenerator.cpp`. Tests: densities per biome, the masks, the slots under 7000, a goblin walks through. Est. 3-4 d | voxels, hash moves | Part built 2026-12-15 (tufts, pebbles, stones); fields of tall grass, leaves and roots are open | - |
| `[ground-6]` | **Roads.** Width, ruts, crown, ragged edges, repairs, drains. Files: `LandStarter.cpp`, `LandGenerator.cpp`. Tests: the grade stays, a player runs every road, width in its range. Est. 3-4 d | voxels, hash moves | Part built 2026-12-15 (ragged edges, gravel patches); ruts, width and drains are open | - |
| `[ground-7]` | **Mountain relief.** Ridges, gullies, ledges, scree, the foot. Files: `Land.cpp`, `LandStarter.cpp`. Tests: the bake's hash, sites keep their height, every ledge has a way down, G24, G26, G27. Est. 5 d | voxels, all land hashes move | Built 2026-12-15, in the generator and not in the bake | - |
| `[ground-8]` | **The mark on the player.** Wet, mud, dust, snow and soot on the figure; steps by ground. Est. 2-3 d | colour only | Designed | - |
| `[ground-9]` | **Footprints** (optional). Est. 2 d | colour only | Designed | - |

**Order.** The colour stages need no other branch. `[ground-4]` comes before `[ground-5]` and `[ground-6]`, because they
use its scores. `[ground-7]` is the largest risk: it comes last among the voxel stages, and after the mines.

## Contracts touched

| Contract | Change | Test |
|---|---|---|
| `FrameUniforms` | `landTintMap`, `landTintParams` at the end | `LayoutContract.FrameUniformsMatchTheGlslBlock` |
| Feature bits | `Feature_LandTint = 1024` / `VX_FEATURE_LAND_TINT` | `LayoutContract.LandTintConstantsMatchTheGlsl` |
| `GpuMaterial::params.w` | below 0: minus `Material::landTint` | `LayoutContract.MaterialSurfaceKindsMatchTheGlslConstants` |
| The G-buffer's material word | bits 0..21 the index, bit 22 `VX_GBUFFER_WORLD` | `LayoutContract.LandTintConstantsMatchTheGlsl` |
| Composite's textures | `u_LandTint`, binding 21 | `ShaderContract.*` |
| `MaterialTableHash` | none: the share is presentation | `Materials.TableHashSeesWhatDecisionsRead` |

## Rejected alternatives

- **A texture on each voxel face** (a grass picture). The game's look is flat blocks; pictures would shimmer far away.
- **Smooth terrain between voxels far away** (a mesh). It needs a second renderer. The far normal gives most of it.
- **Grass blades as geometry.** 30 000 blades in view cost 2-4 ms on the UHD 620 (e).
- **The colour map from the server.** It is 3.7 MiB for data that the client can compute in a moment.
- **A finer colour map (1 m a texel).** 61 MB, and the voxels and the grain give the near detail already.

## Open questions

1. **What does "mark on the player" mean: the world marks the player, or the player marks the world?** Recommended: the
   first (`[ground-8]`), and the second later as the small `[ground-9]`.
2. **How strong are the gradients?** Recommended: as on the pictures of `[ground-1]`. One number (the share) makes all of
   them stronger or weaker.
3. **Do we want a dark forest and rocky isles on the map?** The map has none today. Recommended: yes. Paint them in the
   map picture in the stage that also moves the relief (`[ground-7]`), because both move every land hash.
4. **Is the relief strong enough?** Recommended: keep it for a week of play. `kLedge` and the gully's depth make it stronger.
5. **How dense is the meadow's small stuff?** Recommended: the table's values, then one change after the owner walks there.
6. **Does tall grass hide a player?** Recommended: no. Goblins and players see through it, so it stays presentation.
7. **Which comes next?** Recommended: `[ground-2]`, because the stripes on far slopes are the strongest fault that is left,
   then the rest of `[ground-6]`, the roads.
