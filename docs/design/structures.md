# Structures: shrines, ruins with vaults, watchtowers, bridges, mines and cave chambers

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[land|land]] · [[settlements|settlements]] · [[puzzles|puzzles]] · [[traps|traps]] · [[interactions|interactions]] · [[fog|fog]] · [[map|map]] · [[../../../docs/world/setting|setting]]

| | |
|---|---|
| Status | Designed 2026-12-10. `[site-1]` (the tally shrine) built 2026-12-10; `[site-2]` (the shrines' puzzles and the ruin's cellar) built 2026-12-17; `[site-3]` to `[site-5]` designed. |
| Decided | - The owner, 2026-12-10 ("more structures", in the request quoted in [puzzles.md](puzzles.md)).<br>- Us (this design): the new structures are land structures (land.md "Wayside structures": a plan of `Box`, `Beam` and `Roof` records in the site's frame, stamped per chunk by the land generator), planned by `voxel::PlanLandStructures` and the settlement planner, and they follow the foundations rule of land-8 (`feature/foundations`) (branch `feature/foundations`, the week plan's item 18). Puzzle sites have a bedrock core so a puzzle cannot be blasted open. |
| Next | `[site-3]` (beacon watchtowers and bridges). |
| Open | None: open questions 1-8 were settled with the recommended answers when `[site-1]` started (2026-12-10). |
| History | - |
| Marks | **(m)** measured, **(c)** computed, **(e)** estimate. Code read at engine `81b2fb1`; land-8 (`feature/foundations`) from its hand-over note of 2026-12-09 (engine `d9cef07`). |

Related: [land.md](land.md) ("Wayside structures", "Starter structures", "Structure bench", "Points of interest and
roads"), [settlements.md](settlements.md) (roles, clusters, "Rules for every site", "Relief"), [puzzles.md](puzzles.md)
(the templates each site holds), [traps.md](traps.md) (trap rooms), [interactions.md](interactions.md) (scales,
sluices, lava vents, thin ice), [fog.md](fog.md) ("Puzzle fog"), [map.md](map.md) (landmarks), the summit tower design
on `feature/summit-tower` (the bedrock-core wall it set first), the game's `docs/world/setting.md` (the Ledgerwards and
their tallies, the Unmaking's ruins).

## Decision in brief

1. **Same machinery, new types.** Each new type is a plan of the fort's records in its own frame, turned in quarter
   turns, its sizes and variant from an integer hash of the site. The server and every client plan the same site from
   the same bake (land.md "The map in a session"); nothing travels; `kLandStructuresGoldenHash` moves once per stage
   and `buildHash` covers it.
2. **Foundations (land-8 (`feature/foundations`)).** Every wall piece, post footing and plinth reaches 1.5 m under the footprint's lowest
   ground, with footings where the ground falls away; no gap under any floor (the bench's footing check, 0 defects).
   New types are written against that rule and the bench checks them on every preset.
3. **Puzzle sites are hard to cheese.** A shrine's outer walls, its vault and every device niche have a **bedrock core**
   (0.5 m of a face stone on each side of 1 m of bedrock, the summit tower's wall). Inner walls that a puzzle wants
   broken are authored of the material the puzzle wants (timber for fire, rime-able stone for Shatter).
4. **Placed by reason.** Each type has a role for the planner (settlements.md "Roles"): shrines on high ground or by
   water, watchtowers on ridges that see far, bridges where a road meets a gorge or a river, mines in steep rock, cave
   chambers in the land's caves. Spacing rules keep a walk meeting a puzzle site every 150-300 m.
5. **Budget per site in chunks.** Every type states its stored chunks (non-uniform chunks it makes). The starter region
   stays well inside the client's 7000 slots and a sim zone's store ("Budgets").

## The types

| Type | What stands | Puzzle or trap content | Where (planner rule) | Chunks (e) |
|---|---|---|---|---|
| **Tally shrine** | a Ledgerwards chapter shrine: a square stone hall 10-14 m wide on a stepped plinth, a tally slab on the axis, a vault door at the back (a `Seal`), 2-4 device niches; layouts by element pair from the site hash | one puzzle template ([puzzles.md](puzzles.md) "Authoring"), the vault's tally (a quest step) | high ground with a view or a lake shore (for `frozen-channel`); 40 m or more from a road, a footpath to it; 48 m from any spawn | 30-50 |
| **Ruin with a vault** | the existing ruined hall or tower stump (land.md) with a stair down to a vaulted cellar of 8 x 8 m | `vault-of-three`: the cellar's seal needs three shrines' keys; or a single puzzle | the existing ruins: 1 in 3 gets a cellar | +12-20 |
| **Beacon watchtower** | a stone tower 10-14 m high on a ridge, a spiral of steps inside to a fire basket on top | a `Brazier` on top: lit, it **reveals** the map round it (map.md: the region's texels within 300 m are known; a quest step); a `Drop` slab trap on one stair landing | the highest point of a ridge, 400 m or more from another beacon; 4-6 on the starter region | 25-40 |
| **Rope bridge** | two log posts on each bank, plank deck, rope rails (the goblin dungeon's bridge, larger) over a gorge or river, 8-24 m | the deck burns (fire spreads along it): a burn-way puzzle can cost you the bridge; Rising Spire or Flash Freeze replace it | where a footpath crosses a gorge or a river under 24 m wide | 6-15 |
| **Broken stone bridge** | a stone arch bridge with its middle span fallen into the river | cross by Flash Freeze on the water, a Rising Spire bridge, Meteor Leap, or a `pulley-gate` drawbridge on the far pier ([interactions.md](interactions.md)) | where a road crosses a river 10-20 m wide | 15-25 |
| **Mine** | an adit in a steep rock face: a timbered entrance, tunnels 2.5 m wide on timber sets (posts and caps of wood), a winch shaft down to a lower gallery, ore veins (existing ids), rails | a winch lift (`Winch`, or a `Scale` with a counterweight), crumbling floors over old workings (`Drop`), thin ice in a flooded gallery in winter-high mines (`ice_thin`), a lava vent in the deepest chamber, fire danger: the timber sets burn and the load check brings the roof down (spread.md S3) | steep rock (slope > 35 degrees over 12 m of relief) 60 m or more from the village; 2-3 on the starter region | 40-80 |
| **Cave chamber** | a carved chamber of 10-16 m off one of the land's caves (not the goblin dungeon), reached by a tunnel; a mist chamber variant | one template per chamber, `mist-lanterns` among them ([fog.md](fog.md) "Puzzle fog"); a trap room (`pit-hall`) in front of the larger ones | the land's cave mouths other than the dungeon's; 1 in 2 caves | 20-40 |
| **Wind ruin** | a broken tower on a windy summit with a tall open shaft | `vane-shaft` (Updraft and vanes) | the second-highest dry ground, 300 m from the summit tower | 15-25 |

- **Look.** Shrines use granite and ashlar with slate roofs, as the chapel does; their glyphs are emissive ids
  ([puzzles.md](puzzles.md) "Readability"). Mines use the woodcutter camp's timber and the dungeon's torches. Every type
  keeps the setting's rule: no real sacred forms (setting.md 4.2).
- **Doors.** A shrine's front doorway is open (no door: the puzzle must be seen from outside). Since `[site-1]`
  `sim::PlanBuildingDoors` hangs no leaf in a puzzle site's openings (the vault door is the Seal's place). A mine's
  entrance gets a building door (`sim::PlanBuildingDoors`; a mine is not a puzzle site).
- **Light.** Each type adds lanterns to `FortPlan::lights`. The session client makes them too (the game's
  `LandStructureLights`, client presentation, no wire; "Lights online" below).

## The tally shrine (`[site-1]`, as built)

`LandStructureKind::TallyShrine` (`engine/src/voxel/internal/LandStructuresShrine.cpp`), the `Puzzle` group, the `Shrine`
role. Its frame: the hall's middle, u to the door (it faces the nearest road), v to its left, quarter turns. The
records and `voxel::TallyShrineOf` come from one shape, so the places below always match the stone.

**Layouts** (from the site's hash, `ShrineLayout`):

| Layout | Hall (outside) | Niches | Other |
|---|---|---|---|
| `pair` | 12 x 12 m (8 x 8 m inside) | 2: the middle of each side wall | - |
| `cross` | 14 x 14 m (10 x 10 m inside) | 4: 2.25 m before and behind the middle of each side wall | - |
| `screen` | 14 x 14 m | 3: one in each side wall 2 m before the middle, one behind the screen (3 m back, left wall) | a stone screen of 0.5 m with a bedrock core across the hall 1.1 m behind the middle, from the floor to the ceiling, with an arch 2 m wide and 3 m high on the axis |

The element pair (`ShrineElement`: metal, thermal, pressure, frost) comes from the hash too, one of the 6 pairs; the
niches take the 2 elements in turn. The glyphs of `[pz-5]`'s runes show them.

**What stands.** On the foundation rule's pad (`Builder::Foundation`, a stone platform where the fill passes 0.75 m,
steps down from its front): a plinth of 2 granite steps (0.25 m each, 1 m and 0.5 m out), whose top is the hall's floor
(ashlar paving). Walls of 2 m: 0.5 m of ashlar, 1 m of bedrock, 0.5 m of ashlar, from 1.5 m under the footprint's lowest
ground to 5 m over the floor; granite quoins. A roof slab of 1 m (granite round a bedrock core of 0.5 m), a cornice a
voxel proud, a slate pyramid over it (pitch 0.5). Behind the back wall the vault's annex: a vault 3 x 3 m and 3 m high
inside walls of 2 m with the same core, a roof slab, a slate gable; the annex is solid to the vault's floor round a
bedrock core. The front door (2 m wide, 3 m high) and the vault door (2 m wide, 2.5 m high) are lined with granite; the
front door has a quoin surround. Lights (`FortPlan::lights`): a wall lantern on each side wall 0.75 m inside the front
wall, a torch over the tally slab: 3 per shrine.

**The bedrock core** (decision 3, open question 2): every outer wall, the roof slabs, the vault's walls and floor and
the wall behind every niche. A niche is a recess of 1.5 x 2 m (0.5-2.5 m over the floor), 0.375 m into the inner face;
its back is 0.125 m of damp granite, then the 1 m of bedrock. The core of each wall reaches into the roof slab's core;
the annex's core reaches into the back wall's outer face, so no way under the vault door leads past it. The
screen has a core too: the first one was of planks, and a blast at the thicket dropped it into the arch.

**Places for `[pz-5]`** (`voxel::TallyShrine`, world metres; what stands there: [puzzles.md](puzzles.md) "Placed in the
world"):
- `niches[k].box`: the niche's air, where a device (a `Rune`, a `Brazier` basin) stands; `glyph` the middle of its back
  face 1.5 m over the floor; `stand` the floor 1.25 m in front of it; `element` its element.
- `vaultDoor`: the opening in the back wall, where the vault's `Seal` stands. Under it the back wall's core stays
  bedrock: the seal slides aside into the vault (3 m wide) or `[pz-5]` cuts its own slot.
- `vaultGlyph`: the seal's glyph on the hall's side, 1.25 m over the floor.
- `vault`, `tally`: the vault's air and the tally slab's top (the quest step's reward, `[pz-3]`).
- `screen`: the `screen` layout's arch, where the thicket stands.
- `hall`, `door`, `eye`: the hall's air, the walk's start on the ground in front of the steps, and the sight lines' start
  (the doorway's inner end, 1.6 m over the sill).

**The footpath.** `LandStructureKind::Footpath`, sites of the shrine's cluster after it: a `Road` record each (a bed
1.5 m wide of gravel over dirt, cut or filled to its line, a stone kerb where it stands more than 0.25 m on fill),
pieces of 8 m (5 points 2 m apart on the natural ground), from 0.75 m past the walk's start (the steps' foot) straight to
2 m short of a route point (the nearest whose line is clear, of those within 30 m of the nearest and within 60 degrees
of the front, so no line crosses back over the shrine). Pieces rather than one site: a site's voxel bounds keep trees
and plants away (`NearLandStructure`), and a diagonal path's bounds would clear a square of forest.

**Placement as built** (`voxel::PlanLandStructures`, after the summit tower, so no earlier site moves): candidate spots
40-150 m from a route, 150 m from the village point, relief at most 4 m, and a rise of 2 m over the ring 40 m round or
water within 24 m that is not a river (a lake shore); best rise first (a lake shore counts 6 m more). Relief at most 5 m
under the body (the hall and the annex; the foundation rule levels it). At most 8 on a region, 150 m between shrines
(`kShrineApart`; other shrines' footpaths do not count), 48 m and the shrine's reach from the village and the landing (the
spawns), the landmark's 36 m and every keep-out of a wayside site, ground up to 100 m with its top under 126 m. Each spot
is tried at 17 places (its middle, 4, 8 and 12 m round); a place whose footpath meets water, a route (but its last 3 m),
Hollowkeep or another lot (1.5 m round), or climbs more than 1.0 between points (`kPathSlope`, 45 degrees; the character
walks 50), is not taken.

On the first map (`assets/world`) this plans **2 shrines**, both on lake shores south of the village. The starter
region has no more room: its high ground is Hollowkeep's (the west ridge, the castle's keep-outs) and the hill south of
the village lies in Hollowkeep's works; the other lake shore by the village is within 38 m of the farms. Measured with
the planner's counters, 2026-12-10: 58 candidate spots tried at up to 17 places each: 217 places met Hollowkeep's
works, 201 stood within 38 m of another cluster, 146 had too much relief under the body, 65 stood within 150 m of a
shrine, 41 footpaths found no way.
The spacing of 150-300 m ("Spacing" below) is a target for a larger region.

**Map label.** `voxel::LandLandmarks(map, settings, extent, &structures)` adds a `MapLandmarkKind::Shrine` mark named
`SHRINE` (its own icon) for each shrine; the offline game and the session client pass their plan (open question 7:
one name for the type; names per site wait for the owner). `SHRINE`, not `TALLY SHRINE`: the two shrines of the first
map stand about 190 m apart, and at the map's first zoom the longer labels overlapped.

**Lights online** (open question 6). `LandStructureLights` (`src/LandLights.h`) gives the scene lights of every site
within 160 m of the plaza and of the dungeon, the summit tower and the shrines wherever they are; the offline game and
the session client (`SessionGame::BuildCharacters`) call it with the same plan. Client presentation,
nothing on the wire. Log: `Settlements: N lights in the rooms within 160 m of the village plaza, D in the goblin
dungeon, T in the summit tower, S in the tally shrines`.

**Bench checks.** `FortPlan::sights` and `FortPlan::cores` (not in `FortPlanHash`): `BenchCheck::Sight` (`hidden glyphs`:
more than `kFortSightSolid` = 2 m of solid on the ray from the eye to a glyph, sampled every quarter voxel, the last half
voxel not counted) and `BenchCheck::Core` (`cores`: a voxel in a core box that is not bedrock). The reach check walks
from `door` to every niche's stand, the vault door's stand and the vault. "No device in a spawn area" is the planner's
48 m (`LandStructures.PuzzleSitesKeepTheirSpacing`).

## The ruin's cellar (`[site-2]`, as built)

`LandStructureKind::RuinCellar`: the strong room under a fallen house. It is a lot of its own beside the ruin, in the
ruin's cluster, so no golden part of the ruin moves. Code: `LandStructuresCellar.cpp`, `voxel::RuinCellarOf`.

**What stands.** An open stair of granite (1 in 1.5, steps of 0.25 m, 2.5 m wide) goes down between 2 shaft walls. A curb
0.5 m high stands round the shaft. At its foot a door 2 m wide leads into a room of 9 x 10 m, 4 m high, with quoined piers.
Behind its back wall lies a vault of 3 x 3 m with the tally slab, an iron plate and a chest. At least 0.5 m of earth lies
over the roof. 3 lanterns and a torch light it.

**The core.** Walls, floor and roof are 1 m thick: 0.5 m of bedrock between 2 granite faces. The vault's core meets the
room's round the door, so no digging leads past the seal. The stair's shaft has no core: it only leads to the room.

**Placement.** `(ruins + 1) / 3` ruins get a cellar, the ruined halls first, then burned rows, tower stumps, farmsteads and
hill towers. The planner tries 60 places beside each ruin, the stair's top towards the ruin. It keeps 132 m from the
castle event's middle and 136 m from the village's (a server refuses a puzzle there), and the stair has at most 32 steps
(`kCellarStair`). A cellar keeps only 2 m from other lots, because it lies under the ground: the 38 m and 80 m spacings
do not count for it. The pass runs before the smugglers' camp. On the first map 6 ruins give **2 cellars**, both beside hill
towers, at (188, 224) and (-112, 234). The first is about 24 m from the shrine at (164, 218).

**What it holds.** The runes of `vault-of-three`, closer together: [puzzles.md](puzzles.md) "Placed in the world".

**Checks.** `Bench.TheRuinCellarHasNoDefectOnEveryPreset`, `LandStructures.OneRuinInThreeHasACellar`,
`LandPuzzles.TheCellarIsSolvedAtEveryTurn`, 2 runs in the quick bench's baseline (G24).

## Placement

- **The planner.** `voxel::PlanLandStructures` gains the new types as roles. Each role scores candidate points from
  the land's fields (height, slope, relief over 12 m, distance to roads, rivers, caves and other sites, as
  settlements.md "The land's features" does) and takes the best by an integer hash, never randomness.
- **Spacing.** A tally shrine every 150-300 m along the footpaths of the starter region (8 on it); no two puzzle sites
  within 80 m; none within 48 m of a spawn or 36 m of the summit tower's landmark (its keep-out).
- **Paths.** Each site gets a footpath from the nearest road (land.md "Points of interest and roads": the trail tool),
  so a walk finds it. Shrines and beacons are map landmarks with a label from a small name table (`SHRINE`,
  `BEACON`; map.md "Landmarks").
- **Foundations.** Every new type passes the bench's footing check on every preset and at the real sites
  (`vortex_land --bench all --map assets/world --footings`: 0 defects).
- **The structure bench** adds per type: reach from the entrance to every stand box and goal of its templates (walk
  check at 0.5 m, 2 m head room), the sight-line rule of [puzzles.md](puzzles.md) "Readability" 5, "no device in a spawn
  area", and the bedrock core under every device niche (a voxel scan).

## Budgets

| Item | Value (e) | Limit |
|---|---|---|
| Starter region's new sites | 8 shrines, 3 ruins with vaults, 5 beacons, 4 bridges, 2 mines, 4 cave chambers, 1 wind ruin | - |
| Stored chunks they add | about 700-1100 over the region (c, from the table) | a client window holds a few of them at once (48-chunk window: at most 2-3 sites): under 200 chunks in view, against the game's 7000 |
| Server store | the region's sites are generated on demand like all terrain; edits go to the edit store | `sim::kMaxRegionStoreSlots` unchanged |
| Bake time | each type's plan under 1 ms; stamping per chunk as the fort's stamper | `Bench.EveryStructureTypeRunsOnEveryPresetUnderASecond` |
| GPU | structures are terrain: no new cost beyond their voxels; glyphs are emissive ids | G21 baselines unchanged outside the sites; `--camera structure:N` frame at a shrine |

## Stages

| ID | Stage | State | Commits (engine / game) | History |
|---|---|---|---|---|
| `[site-1]` | **The tally shrine.** Its plan (3 layouts), the bedrock core, the planner role, footpaths, the map label, lights in the session client, bench checks (reach, sight lines, cores). | Built 2026-12-10 ("The tally shrine (`[site-1]`, as built)") | `feature/site-shrine` | - |
| `[site-2]` | **Shrine content and the ruins' vaults.** Each shrine's template from [puzzles.md](puzzles.md) (with `[pz-5]`), cellars beside 1 in 3 ruins, the `vault-of-three` placement. | Built 2026-12-17 ("The ruin's cellar"; owner check 92) | `feature/shrines-world` | [history/puzzles/pz-5-2026-12-17.md](../history/puzzles/pz-5-2026-12-17.md) |
| `[site-3]` | **Beacon watchtowers and bridges.** The beacon (brazier on top, the map reveal as a quest step), rope bridges, broken stone bridges with the pulley drawbridge (after `[phys-1]`). Est. 3-4 d | Designed | - | - |
| `[site-4]` | **Mines.** Adit, timber sets, winch shaft, galleries, ore veins, crumbling floors and the lava vent (after `[trap-1]`, `[phys-5]`'s lava part and `[mine-2]`, whose timber and gear helpers it uses: [goblin-mines.md](goblin-mines.md)). Est. 4-5 d | Designed | - | - |
| `[site-5]` | **Cave chambers and the wind ruin.** Chambers off the land's caves, the mist variant (after `[fog-5]`), the wind ruin's shaft. Est. 3 d | Designed | - | - |

## Tests and headless checks

| Test | Proves |
|---|---|
| `LandStructures.<Type>IsTheSameOnTwoBakes` | each type's records hash the same on two plans and every turn; `LandStructures.GoldenHash` moves once per stage |
| `LandStructures.PuzzleSitesKeepTheirSpacing` | spacing and keep-out rules on the real map |
| `LandStructures.EveryDeviceNicheHasABedrockCore` | a voxel scan behind each niche |
| `Bench.*` on every preset | footings 0 defects, reach, sight lines |
| `LandPuzzles.EveryShrineIsSolvedInItsHall`, `LandPuzzles.TheCellarIsSolvedAtEveryTurn` | each layout and element pair, and the cellar at 4 turns: the template's solution in the stamped site, then the walk into the vault |
| G37 | a bot solves every site of the real map in a world session |
| `--camera structure:N` screenshots | each type at one real site (the owner looks; an assistant compares with the plan) |
| G24 (`vortex_land --bench quick`) | baseline held, 0 regressions, under 10 s (the new types join the quick set) |
| G26 / G27 | the world session with the new sites: hashes equal, zones split and merge |

## Contracts touched

| Contract | Change | Stage |
|---|---|---|
| Land golden hashes, `buildHash` | `kLandStructuresGoldenHash` moves per stage (a client of an older build is refused at the join) | every stage |
| `MaterialTableHash` | none new here (glyph ids are `[pz-1]`'s) | - |
| Foundations | new types follow land-8 (`feature/foundations`)'s footing rule; the bench checks it | every stage |
| Verification | bench lines for reach, sight lines and cores (`Tools.VerifyAssertions` fixtures) | `[site-1]` |

## Rejected alternatives

| Rejected | Reason |
|---|---|
| Puzzle sites as templates placed by hand | the island is generated; a role in the planner places them on every map the generator makes |
| Shrines in the village | the village is the safe spawn hub; puzzles there would crowd it |
| Indestructible shrines (all bedrock) | the look and the destruction game matter; only the cores and the niches are bedrock |
| Mines as procedural tunnel networks | a fixed set of plans with hashed variants is testable on the bench |

## Open questions (settled 2026-12-10 with the recommended answers)

1. **How many shrines on the starter region?** Recommended: 8, one per element pair and form mix; more on later regions.
2. **Can players blast into a shrine through the roof?** Recommended: the roof is a bedrock-core slab too; the open
   door is the way in.
3. **Do mines collapse for good?** Recommended: until idle regeneration resets their cells, like every structure.
4. **Do beacons reveal the map for the party?** Recommended: for every player within 16 m when it is lit (the quest
   step's rule).
5. **Bridges: do roads route over them?** Recommended: yes, the road tool treats a bridge as the crossing it was made
   for.
6. **Lights online for every land structure?** Recommended: yes, in `[site-1]`; client presentation only.
7. **Names of sites?** Recommended: a small table per type in the setting's tone; the owner may rename.
8. **Other regions (Brodvel Fens, W5)?** Recommended: the same types with the fen fog style and more mist chambers,
   when that region exists.
