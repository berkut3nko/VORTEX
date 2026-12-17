# Settlements: structures placed by reason, the village on the spawn, furniture and light inside

[[../../../00 Docs Map|Docs map]] · [[../README|engine docs index]] · [[../ROADMAP|roadmap]] · [[land|land]] · [[fortress|fortress]] · [[../../../docs/world/setting|setting]]

| | |
|---|---|
| Status | `[town-1]` built: the settlement planner ("The planner as built"). `[town-2]` built in the engine: the village on the spawn ("The town planner as built"). `[town-3]` built: furniture ("Furniture"). `[town-4]` built in the engine: glowing lanterns, embers and coals and the plans' lights ("Light inside"). `[town-5]` built: the barn and the chapel ("More structure types"; the mill is not built). `[town-6]` built: fences and hay ("Fences and hay"). `[town-7]` built: the village ring ("The village ring"). `[town-8]` built: relief on the houses ("Relief"). `[town-9]` built: relief on the other structures ("Relief"). |
| Decided | The owner, 2026-12-01: "Design complex system of logic structure placement, town creation, continue implementing new structures, furniture, pay attention for lighting inside. Review you're spammed random same structures on maps with no sense at all, default playground is removed, it's ok. Build village on spawn point." Us: this design. |
| Next | `[town-1]`. |
| Marks | (e) is an estimate. (m) is a measurement. |

This design replaces the placement of land.md "Wayside structures" (the roadside pass and the 50 m grid). The types, the
records, the stamper, the structure bench and the determinism rules of land.md stay. land.md "The village" (`[land-7b]`)
is replaced by "The town planner" below.

## The fault

`voxel::PlanLandStructures` put one roadside type every 30 m of road and then filled a jittered 50 m grid with any type
whose relief and road distance held, the least placed type first. Nothing read what the land means. On the first map
the result was 132 sites: 22 tower stumps, 22 hill towers, 24 wall runs, 21 shepherd huts and 20 stone rings, one every
45-90 m, the same few types again and again with no reason (the owner, 2026-12-01).

## Rules for every site

1. **A reason.** Every site has a role, and the role names what the land must give it (below). A spot that gives no role
   its reason stays empty. Empty land is good: fewer sites with a reason are better than many sites with none.
2. **Clusters.** People build in groups. A role places a cluster (a hamlet, a farm, a camp) or a single site where a single
   site has a reason (a waystone at a junction).
3. **Spacing and variety.** The same kind never stands within 300 m of itself, except inside one cluster. Sites of
   different clusters keep 38 m apart. Each role has a quota per region.
4. **Determinism.** As land.md "Wayside structures": +, -, *, /, sqrt and floor on floats, integer hashes of
   `LandGeneratorSettings::seed`, `voxel::LandHeight`, `voxel::LandWaterLevel` and the baked map's fields. No other libm
   function. No `std::clamp` whose low bound can be above its high bound. A session's server and clients plan the same
   sites from the same bake.
5. **Keep-outs.** As land.md: Hollowkeep's curtain plus 30 m, its approach, the landing, the cave, the landmark. The
   village's own area is the town planner's (below).

## The settlement planner

Stage `[town-1]`.

### The land's features

The planner scores the fine grid every 8 m (less 24 m at its border). Per point it reads:

| Feature | How | Meaning |
|---|---|---|
| relief | highest less lowest ground over 12 x 12 m (every 3 m) | flat or steep |
| rise | ground less the mean of 8 points 40 m out | a hill or a ridge (positive), a hollow (negative) |
| road | distance to the nearest road or trail point (every 2 m of route) | on a road or far from roads |
| water | distance to the first water on 8 rays at 6, 12, 24 and 36 m; river or lake | water near, a river bank |
| wood | forest cells (forest, dark forest) of the 3 x 3 coarse cells 16 m apart round it | in a forest (7-9), a forest edge (2-6), open (0-1) |
| biome | the coarse cell's biome | grassland, forest, mountain |

Routes give two more features: the **junctions** (where a later road or trail leaves an earlier one: its last point
within 3 m of the earlier route) and the **crossings** (`LandPointKind::Crossing`).

### Roles

Each role takes the points whose features hold, best score first (ties by hash), and places its cluster where every
member fits. Quotas count per region of the map.

| Role | Reason (features) | Score (best first) | Cluster | Quota |
|---|---|---|---|---|
| waypost | a junction or a crossing, at least 120 m from the village | nearer the village | a waystone beside the route (45 % a shrine); at a junction with no water within 36 m, a well too | 4 |
| lookout | rise 6 m or more, relief at most 5 m, a road 30-150 m away | most rise | a hill tower on a slope (relief 1.5 m or more), else a tower stump | 2 |
| farm | grassland, relief at most 1.5 m, water within 36 m, a road 15-60 m away, at least 150 m from the village | least relief | a farmhouse (a house) to the road, a garden beside it, 1-2 fields and a pen behind it | 2 |
| hamlet | grassland or forest edge, relief at most 2 m, water within 36 m or none (a well), a road within 40 m, at least 250 m from the village | least relief | a well in the middle, 2-5 houses round it facing it, a chime tower, gardens and a field at the edge | 1 |
| burned farm | as the farm, its reason the Unmaking's ruins (setting.md 5.1) | least relief | a farmstead or a burned row, and a ruined field beside it | 2 |
| woodcutter | a forest edge, relief at most 1.5 m, a road or trail within 40 m | nearest the route | a woodcutter camp | 2 |
| shepherd | grassland, relief 1-3 m (pasture slopes), roads 40 m or more away | farthest from roads | a shepherd hut | 2 |
| old site | rise 2 m or more, roads 80 m or more away | farthest from roads | a stone ring; or a ruined hall | 2 |
| border | rise 4 m or more on a ridge (relief at most 3 m), roads 60 m or more away | most rise | a wall run across the slope | 2 |

**Members of a cluster** are lots: rectangles of a kind's footprint at a quarter turn. A lot keeps 2 m from every other
lot, no road, trail, site or stream bed under it or 1.5 m round it, no water within 3 m, and its kind's relief. A house
faces what the cluster names (the road for a farm, the well for a hamlet). A cluster whose first member (the farmhouse,
the well) finds no lot is not placed.

### New kinds

| Kind | What stands |
|---|---|
| `house` | a house in 3 sizes by hash: small (5 x 6 m, one stone storey), middle (6 x 8 m) and large (7 x 10 m), the 2 larger with a timber upper storey; a pitched roof (thatch, tile or slate); a door, windows. Its interior: "Furniture". |
| `garden` | a fenced kitchen garden: beds of plants, a gate gap, a scarecrow |
| `field` | a field of 12 x 16 m: furrows of dirt with rows of crops, the rows along its long side and stepping with the ground; a low post fence on 2 sides |
| `pen` | a wattle pen of 6 x 8 m with a gate gap and a water trough |

### The review picture

`vortex_land --map DIR` logs `Structures: N sites (kind n, ...) planned in T s` and writes `land_structures.png`: the
starter picture (`land_starter.png`) with every site's voxel bounds in its kind's colour (`voxel::LandStructureColour`).

### The planner as built

`voxel::PlanLandStructures` (`engine/src/voxel/internal/LandStructures.cpp`) scores the fine grid every 10 m (not 8 m:
the plan stays under 0.05 s) and runs the roles in this order: waypost, hamlet, farm, burned farm, lookout, woodcutter,
shepherd, old site, border. Each site carries `LandStructureSite::role` and `cluster`. A single site is tried at its
spot, 4 m to the 4 sides, 8 m to the 4 corners and 12 m all round, with a fallback kind (a lookout: a tower stump when a
hill tower finds no lot). The 300 m rule holds for landmark kinds and for clusters of one role; the lived-in kinds (a
house, a garden, a field, a pen, a well) keep it only from clusters of their own role, so a farm may stand near a hamlet.
Changes against the table above, found on the first map: the lookout takes a rise of 4 m or more and a relief up to 6 m;
the woodcutter a forest edge of 1-7 forest cells with a route within 80 m.

**The first map (2026-12-01, m):** 23 sites in 14 clusters, planned in 0.03-0.04 s: a waypost (a waystone at the junction
where the cave trail leaves the castle road), a hamlet (a well, 2 houses, 2 gardens, a field), a farm (a house, a garden,
2 fields, a pen), a burned row, 2 lookouts (a hill tower, a tower stump), a woodcutter camp, 2 shepherd huts, 3 old sites
(2 stone rings, a ruined hall), 2 border walls. Before: 132 sites of the fill. The review pictures:
`build/land-before/land_structures.png` (the fill) and `build/land/land_structures.png`. `--bench all`: 1371 runs, 0 defects (18 s). `--bench --terrain presets`:
house, garden, field and pen 0 defects in 84 runs each. Tests: `LandStructures.KindsAndRolesKeep300mOutsideTheirCluster`,
`LandStructures.EachRoleStandsWhereItsReasonHolds`, `LandStructures.LivedInKindsGoldenHash`.

## The town planner

Stage `[town-2]`: the town planner and the village on the spawn.

The village is planned round the village point, which is the world origin (`voxel::LandWorldOrigin`) and the spawn
(`voxel::LandSpawn`; `world.session`'s empty template spawns over the middle of its play bounds, the origin). So the
plaza is planned **on** the village point, and the spawn stands on it.

1. **The plaza:** a paved square of 16 x 16 m cut level with its middle on the village point. A well 9 m from the
   middle, market stalls along 2 sides. The spawn area (4 m round the middle) holds nothing: no stall, no well, no wall.
2. **The streets:** the routes that start at the village are the main streets. Lots line them every 2 m from the
   plaza's edge to 110 m out, on both sides, the lot's front 3 m from the route's middle, its door to the street.
   Side lanes: none in this stage (the routes give 2-4 streets).
3. **Zones by distance from the plaza:** the centre (first 35 m: the longhouse as the inn, the chime tower as the
   shrine, market stalls on the plaza); the craft zone (next: the smithy with its forge, a workshop); the homes (houses
   of 3 sizes); the edge (barns from `[town-5]`, pens, fields).
4. **10-16 buildings.** Every building stands on a level pad (the floor at the lowest ground of its pad, the pad cut
   down to it), has a door onto the street and a walkable interior.
5. **The palisade:** a gate where each road leaves the village, 2 posts with a lintel and a palisade of sharpened logs
   either side, where the slope allows (relief at most 3 m along it).

The wayside planner keeps its sites 38 m from every village lot.

### The town planner as built

`voxel::PlanLandStructures` plans the village first, as the cluster of role `Village` (`LandStructureSite::group` =
`Village`). New kinds: `market` (the plaza: 16 x 16 m paving cut level, a well at (6.5, 6.5) m from the middle, 3
stalls with counters and gable roofs along the back at 6.5 m, crates and barrels; every record's bounds but its pad's
(land.md "Foundations") keep 4 m from the middle), `longhouse`, `smithy` and `village gate` (the plans of `[land-7b]`). The lots: every 2 m of each route
that starts at the village from 12 m to 110 m, both sides, the lot's front 3 to 10 m from the route's middle (6 m or more
beside a diagonal route), its front to the route; the kinds in a fixed order (longhouse, chime tower, smithy, then houses with 3 gardens, a pen and a
field) until 18 lots stand, so the nearest lots are the centre's. A gate on each road (not a trail) where it lies 6 m
past the farthest lot, within 20 degrees of an axis, its palisade clear of every route and lot, 30 m from another gate,
and the ground along its 18 m within 3 m. Each house, the longhouse and the smithy names a walk for the bench's reach
check (`FortPlan::walkFrom` outside the door, `walkTargets` a back corner). The structure bench gains `village`
(every village site as one plan on its place, no walk targets); `--bench all` and `quick` run it.

The sandbox's playground plaza is searched round `sim::PlaygroundArea::centre` (default the origin, as before).

**The first map (2026-12-01, m):** 16 village sites: the market on the spawn (0, 0) at 9.7 m, the longhouse, the chime
tower, the smithy, 9 houses, 2 gardens and a gate, along the road south from the plaza (13 buildings); the whole plan 39
sites in 0.05 s. `--bench village`: 0 defects in 0.24 s; `--bench all`: 1724 runs, 0 defects. Pictures (headless,
`--land`): `build/town/above.png`, `build/town/street.png`, `build/town/market.png`. Tests:
`LandStructures.TheVillageStandsOnTheSpawnWithAClearPlaza`, `LandStructures.VillageKindsGoldenHash`.

**Not done here:** the offline game without `--land` still builds the sandbox round the origin, on the village plaza.
The game moves it out of the village and starts a windowed player on the plaza (a game change, not in this engine
commit).

## Furniture

Stage `[town-3]`.

A library of small pieces of `Box` records, placed by the room's purpose. Furniture keeps 1 m clear in front of every
door and a path of 1 m from the door to the room's back, so the bench's reach check reaches every room.

| Piece | Rooms |
|---|---|
| table and 2 benches | house, longhouse |
| bed (a frame and a straw mattress) | house |
| shelf on the wall | house, smithy, workshop |
| chest | house |
| barrels and crates | longhouse, market, workshop, barn |
| hearth with embers and a chimney | house, longhouse |
| forge with coals, anvil on a block, trough | smithy |
| counter | longhouse (the inn), market stall |
| stall awning | market stall |

**As built (2026-12-01):** `Builder::Bed`, `Chest`, `Barrel`, `Crate`, `Shelf` and `Lantern` in
`engine/src/voxel/internal/LandStructures.cpp`. A house: the bed along the side wall on the table's side, a chest at
its foot, a shelf over it, a lantern on the other side wall at 2.125 m (a walk under it keeps 2 m of head room), with
the table, 2 stools and the hearth it had. The longhouse: a counter across one end with 3 barrels and a shelf behind
it, 2 crates, a lantern on each end wall, with its long table, benches and 2 hearths. The smithy: a tool shelf at
2.125 m and a barrel, with its forge, anvil and trough. Every piece touches its neighbour or a wall face (the bench's
`near miss` found one-voxel gaps between a bed and its chest, a mattress and a wall, a lamp and its wall, a counter and
its barrels: closed). `--bench all`: 1724 runs, 0 defects, the reach check included.

## Light inside

Stage `[town-4]`.

Every room with a hearth, a forge or a lantern has a point light (`FortPlan::lights`, the fort's `FortLight`: the
records' plan already carries them for Hollowkeep). A lantern is a `torch` voxel (emissive, the material table's own)
on a bracket, with a light of radius 6 m. The offline game makes a `scene::PointLight` for each light of the sites
within 160 m of the spawn (the village). The renderer keeps the 256 nearest lights; the cost is measured with
`--camera` on the village (the `lighting` pass, GPU ms) with and without the lights.

**As built (2026-12-01):** each hearth (`Builder::Hearth`), the smithy's forge and each lantern adds a `FortLight`
to its site's plan (`FortPlan::lights`, in `FortPlanHash`): a house has 2, the longhouse 4, the smithy 1. The lamp of a
lantern and the embers and coals are `torch` voxels: with the renderer's emissive light
(`RenderSettings::emissiveLighting`, on by default) they light the room through the lighting pass's rays with no scene
light. The game's own scene lights from `FortPlan::lights` are a game change (not in the engine commit).

**Measured (2026-12-01, the owner's new PC, not the UHD 620, m):** inside a house of the first map's village
(`--land --camera=6.6,11.0,38,-1.5708,-0.25`, 120 frames): `lighting` 1.17 ms median with the emissive light and 1.16
ms with `--no-emissive`; `gbuffer` 0.48 ms and `composite` 0.18 ms both. The room with it: warm light from the hearth
over the walls and floor (`build/town/room.png`); without it: black but for the glowing voxels
(`build/town/room--no-emissive.png`). The UHD 620 is not measured; no scene light was added, so the 256-light cap is not
touched.

## More structure types

Stage `[town-5]`.

The barn (a timber barn on a stone plinth with wide doors), the mill (a water mill on a river bank, when the planner finds
one), the chapel (the Ledgerwards' shrine house: a hall with a chime turret, no real sacred forms, setting.md 4.2) and
the market stalls as their own kind.

**As built (2026-12-01):** `barn` (6 x 10 m wall faces: a stone plinth 1 m high under plank walls to 4 m, a door 2.5 m
wide and 3 m high, a thatch or plank gable roof, hay stacked at the back, a barrel; a walk to the back corner) and
`chapel` (the Ledgerwards' chapter house, 6 x 9 m: ashlar walls 4 m high, a slate gable roof, a door and 2 windows in
the long front, a granite tally block with its slab at the back, 4 benches with an aisle, 2 lanterns; a stone chime
tower 1 m off the front corner, 2 m over the eave, with 4 posts, a pyramid roof and an iron bell, its yard cut level
like the pad). The farm places a barn beside its pen; the village plans the chapel as its shrine in place of the chime
tower, and a barn at its edge in place of the pen. The stalls stay part of the market. Not built: the mill (no
planner role for a river bank yet). Bench: barn and chapel on every preset at 4 turns, 0 defects (the chapel's tower
first stood against the hall: the bench's `eaves off centre`; and in a 40 degree slope: `top under ground`).

## Fences and hay

Stage `[town-6]`.

The yards of a farming village: what fences a plot, what fills a barn, and where the yards stand.

**As built (2026-12-01):** the field has a dry-stone wall round it (1 m pieces, each 0.75 m over the highest ground of
its piece, piers 0.375 m higher either side of a 2 m gate in the front); 4 fields in 10 are a mown hay meadow with 3
haystacks (3 tiers of thatch and a pole) in place of the crop rows. The pen has a post-and-rail fence (bays of about
2 m, 2 rails at each bay's own ground, taller gate posts either side of a 1.75 m gate) and a heap of hay in the back
corner. The garden's fence is wattle, with 2 gate posts either side of its 1.5 m gap. The house's pad reaches 1.5 m before
its front, and on it a dooryard: a post-and-rail fence 1.25 m before the front with a gate where the door path meets it,
its sides back to posts clear of the eaves, and a woodpile behind the back wall, clear of the eaves too. The barn has a hay loft over its back half (a plank deck 2.375 m over the floor on a beam and 2 posts, bales in 2
layers), a hay cart inside by the door and bales stacked against the outside of a side wall. Each market stall keeps a
crate and a barrel behind its counter. The village puts a pen, a barn and a field that its street did not take behind
the homes farthest from the plaza, each turned as its house (tried on the house's axis, then 3 m to either side). Bench:
`--bench all` 1895 runs, 0 defects (the dooryard's sides first ran to the front wall and the woodpile stood under the
eaves: the bench's `eaves off centre`; rails that ended on another run's post at another ground: `slab end`).

## The review of 2026-12-02

The owner (2026-12-02): "review village realisation, i would like to see fence/walls around whole village, with
holes(broken wall segments), small ditch(almost flat) around village walls, all homes have even walls which is not
realistic, add relief of structure of framed structures, beams, lianas, follow this rule for all structures to add more
architectural volume".

What read flat or unrealistic, from the ground and from above (`build/review/before*.png`):
- The village has no edge: one straight street of houses with the fields and pens beside it, open to the country on
  every side; the only gate stands alone on the road at its far end.
- Every wall is one plane: the stone ground floors have no plinth, no quoins and no course; the windows are holes with
  no frame or sill; the doors have no frame.
- The timber upper storeys are daub panels between 4 corner posts and 2 plates: no studs, rails or braces, and the
  frame lies flush with the infill, so it reads as paint.
- No beam ends, no overhang detail under the eaves; the gable ends are flat stone.
- Nothing grows on any wall; every house has the same blue-grey stone.
- The other kinds (the inn, the smithy, the barn, the chapel, the market's stalls, the wayside structures) share the
  same flat faces.

## The village ring

Stage `[town-7]`.

**Decision.** A dry-stone wall with timber posts, not a palisade: the village's houses stand on stone ground floors and
the land round it has stone walls (the fields' since `[town-6]`), so the ring is built the same way; the timber posts
through it and the gates' posts and lintels carry the village's timber.
- **Where.** A circle round the middle of the village's sites (the middle of their bounds) that holds every corner of
  every site (40 m at least), then 8 m more. A gate stays within 105 m of the middle, so the village zone gives it its
  doors. The ring is a polygon of 64 chords (`kRingChords`), its vertices turned by multiplication only (no libm). Built as 8
  arcs, each a `village wall` site (`LandStructureKind::VillageWall`); an arc boundary within 8 m of a gate moves on a
  chord, so no gate is cut. The wayside sites keep 12 m out of it and 38 m from each arc's middle.
- **The wall.** Pieces of about 1 m along each chord, each on its own ground: a footing course of dark stone a voxel
  proud on both faces to 0.375 m over the highest ground of the piece, the wall 0.75 m thick to 1.75-2.125 m over it (a
  ragged top by the piece's hash), a timber post through every third piece, a voxel proud and 0.625 m over the top.
- **Gates.** Where a route from the village crosses the ring: a gap of the route's width plus 1 m (5 m for a road, 3 m
  for a trail), a timber post at each end, a lintel over a road 4.25 m over its highest ground. The old lone gate
  (`VillageGate`) is no longer planned for the village; the kind stays for the bench.
- **Breaches.** Every eighth chord, and about 1 in 12 of the others, with no gate within 6 m (a chord of 6 pieces or
  more). So a player finds a way through the wall without a long walk. The chord's middle 4 pieces are gone (the ground shows through), a
  broken stump stands either side (0.25-1 m of wall over the footing) with rubble at its foot inside and outside, and a
  fallen section 2.5 m long lies outward from the first stump.
- **The ditch.** Outside, 3 bands carved from the ground: 0.3 m deep from 1.75 to 2.75 m out, 0.6 m deep from 2.75 to
  4.25 m, 0.3 m from 4.25 to 5.25 m; steps of 0.3 m a player walks over. None at a gate or within 4 m of a route, none
  in water, none where the ground across it slopes more than 1 in 8.
- **Nothing** within 3.5 m of any route or in water.
- **Reach.** Each arc with a gate or a breach names its middle as a walk target, and a point 6.5 m outside the first;
  the walk starts 5 m inside it.

## Relief

Stages `[town-8]` (the houses) and `[town-9]` (every other structure).

**Rule.** No wall is one plane. Every structure carries relief a voxel (0.125 m) proud of its outer faces, Box and Beam
records like the rest, stamped integer-exact by the same stamper:
- a plinth course at the foot of a stone wall, quoins at its corners (on most, by the plan's hash);
- a timber frame on a framed wall: corner posts, posts at the openings and the middle, a rail, braces (Beams rising
  along the face), a sill beam and a top plate as courses round the storey;
- frames round the doors (2 posts and a lintel) and the windows (jambs, a lintel, a stone sill);
- beam ends 0.375 m out under the eaves, the same on the front and the back;
- ivy (leaves, no collision) in strips of uneven height up a back or a side wall of some.
What stands within 2 m under the eaves is the same depth on opposite faces, so the roof stays centred on what carries
it (the bench's `eaves off centre`). Lights do not change.

**The houses as built (2026-12-02, `[town-8]`).** Every house: a plinth course to 0.5 m over the floor (dark stone or
granite by hash), granite quoins at the 4 corners of the stone storey on 7 in 10, oak frames round the 2 side windows
(jambs, a lintel, a stone sill) and round the door (2 posts and a lintel). The small house: 2 beam ends under each
eave. The 2 larger: a jettied sill beam and a top plate as courses round the timber storey, corner posts proud of both
faces, a post either side of each front window with a sill under it and one in the middle, posts at the back's middle
and quarters, a rail along the back and the sides, braces from the corner posts (rising or falling by hash on the back,
down to the middle post on the sides), beam ends over the posts. Ivy on 45 in 100: up the back or up one side clear of
its window, in strips of uneven height. Each brace runs a voxel into the sill beam and the top plate: a floor off the
voxel planes otherwise left a voxel of air at its ends (the bench's `beam end` seam). `LandStructures.EveryHouseCarriesRelief`.

**The other structures as built (2026-12-02, `[town-9]`).**
- The longhouse: a plinth course, quoins, frames round its 2 doors and 4 windows, 6 beam ends under each eave, ivy up
  the back of half of them.
- The smithy: a plinth course round its 3 stone walls, quoins, 3 beam ends under each eave, ivy up a side of half.
- The barn: a plinth course, battens 0.25 m wide over the planks' joints every 0.75 m, corner posts and a top plate a
  voxel proud, a frame round the wide door, beam ends over 4 battens of the front and the back.
- The chapel: a granite plinth course, quoins, a corbel course under the eaves, frames round the door and the 2 tall
  windows; the chime tower its own plinth course and quoins.
- The market's stalls: knee braces from every post up into its plate. The woodcutter's shelter: the same.
- The garden: oak stakes through the wattle on every joint of its pieces, a voxel proud of both faces and 0.25 m over
  the top.
- The shepherd's hut: a plinth course over the highest ground of its footprint, quoins, a door frame.
- The goblin dungeon's palisade: a sharpened tip on every log.
- Not changed: the ruins (the burned farmstead and row, the tower stump, the hill tower, the ruined hall, the wall run)
  keep their ragged pieces: a proud plinth band on `Ruin` put a voxel of air beside their door posts and beams and
  buried its toe on slopes (750 seams, 160 buried on the bench), so it was taken out. The well, the waystone, the
  chime tower and the stone ring are small blocks and posts with no flat face to relieve.
- Every brace runs a voxel into the plate or beam it meets, as on the houses.

## Stages

| ID | Stage | Acceptance |
|---|---|---|
| `[town-1]` | The settlement planner: features, roles, clusters, spacing; house, garden, field, pen. **Built** ("The planner as built") | the review picture before and after; no kind within 300 m of itself outside a cluster (a test); `--bench all` 0 defects; golden hashes |
| `[town-2]` | The town planner and the village on the spawn. **Built** in the engine ("The town planner as built") | 10-16 buildings with doors to the streets; the spawn area clear (a test); the player starts on the plaza; `--bench all` 0 defects |
| `[town-3]` | Furniture by room purpose. **Built** ("Furniture") | the reach check reaches every room; `--bench all` 0 defects |
| `[town-4]` | Light inside. **Built** in the engine ("Light inside") | rooms lit in a screenshot; the GPU cost with and without the lights (m) |
| `[town-5]` | More structure types: barn, mill, chapel, market stalls. **Built**: the barn and the chapel ("More structure types") | each on every preset at every turn with 0 defects |
| `[town-6]` | Fences and hay: stone walls, post and rail, the dooryard, the hay loft, haystacks, the yards at the village edge. **Built** ("Fences and hay") | `--bench all` 0 defects; the village's edge in a screenshot |
| `[town-7]` | The village ring: a dry-stone wall round the village with gates at the routes, breaches and a shallow ditch. **Built** ("The village ring") | `--bench all` 0 defects; every gate and breach reached; the ring, a breach and the ditch in screenshots; the store's use before and after |
| `[town-8]` | Relief on the houses. **Built** ("Relief") | `--bench all` 0 defects; a house from the ground in a screenshot |
| `[town-9]` | Relief on every other structure. **Built** ("Relief") | `--bench all` 0 defects; screenshots; the stamp cost and the store's use |

## Rejected alternatives

- **Tuning the old fill** (fewer tries, a larger grid): fewer sites, still with no reason.
- **Placing towns from noise:** a town needs roads, water and level ground; the features give them.

## Open questions (with the answer we recommend)

1. **Side lanes off the main street:** none until a village needs more lots than its routes give. We recommend waiting.
