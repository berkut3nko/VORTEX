# Structures: shrines, ruins with vaults, watchtowers, bridges, mines and cave chambers

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[land|land]] · [[settlements|settlements]] · [[puzzles|puzzles]] · [[traps|traps]] · [[interactions|interactions]] · [[fog|fog]] · [[map|map]] · [[../../../docs/world/setting|setting]]

| | |
|---|---|
| Status | Designed 2026-12-10. Nothing built. |
| Decided | - The owner, 2026-12-10 ("more structures", in the request quoted in [puzzles.md](puzzles.md)).<br>- Us (this design): the new structures are land structures (land.md "Wayside structures": a plan of `Box`, `Beam` and `Roof` records in the site's frame, stamped per chunk by the land generator), planned by `voxel::PlanLandStructures` and the settlement planner, and they follow the foundations rule of land-8 (`feature/foundations`) (branch `feature/foundations`, the week plan's item 18). Puzzle sites have a bedrock core so a puzzle cannot be blasted open. |
| Next | `[site-1]` after land-8 (`feature/foundations`) merges. |
| Open | "Open questions" 1-8, each with the recommended answer. |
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
- **Doors.** A shrine's front doorway is open (no door: the puzzle must be seen from outside). A mine's entrance gets a
  building door (`sim::PlanBuildingDoors`).
- **Light.** Each type adds lanterns to `FortPlan::lights` (offline today; a session client makes none for any
  structure, a known gap: ROADMAP "Next", "Open and partly built"). Puzzle sites need their light online too: `[site-1]`
  makes `BuildSettlementLights` run in the session client for land structures (client presentation, no wire).

## Placement

- **The planner.** `voxel::PlanLandStructures` gains the new types as roles. Each role scores candidate points from
  the land's fields (height, slope, relief over 12 m, distance to roads, rivers, caves and other sites, as
  settlements.md "The land's features" does) and takes the best by an integer hash, never randomness.
- **Spacing.** A tally shrine every 150-300 m along the footpaths of the starter region (8 on it); no two puzzle sites
  within 80 m; none within 48 m of a spawn or 36 m of the summit tower's landmark (its keep-out).
- **Paths.** Each site gets a footpath from the nearest road (land.md "Points of interest and roads": the trail tool),
  so a walk finds it. Shrines and beacons are map landmarks with a label from a small name table (`TALLY SHRINE`,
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
| `[site-1]` | **The tally shrine.** Its plan (3 layouts), the bedrock core, the planner role, footpaths, the map label, lights in the session client, bench checks (reach, sight lines, cores). Needs land-8 (`feature/foundations`) merged. Est. 3-4 d | Designed | - | - |
| `[site-2]` | **Shrine content and the ruins' vaults.** Each shrine's template from [puzzles.md](puzzles.md) (with `[pz-5]`), cellars under 1 in 3 ruins, the `vault-of-three` placement. Est. 2-3 d | Designed | - | - |
| `[site-3]` | **Beacon watchtowers and bridges.** The beacon (brazier on top, the map reveal as a quest step), rope bridges, broken stone bridges with the pulley drawbridge (after `[phys-1]`). Est. 3-4 d | Designed | - | - |
| `[site-4]` | **Mines.** Adit, timber sets, winch shaft, galleries, ore veins, crumbling floors and the lava vent (after `[trap-1]` and `[phys-5]`'s lava part). Est. 4-5 d | Designed | - | - |
| `[site-5]` | **Cave chambers and the wind ruin.** Chambers off the land's caves, the mist variant (after `[fog-5]`), the wind ruin's shaft. Est. 3 d | Designed | - | - |

## Tests and headless checks

| Test | Proves |
|---|---|
| `LandStructures.<Type>IsTheSameOnTwoBakes` | each type's records hash the same on two plans and every turn; `LandStructures.GoldenHash` moves once per stage |
| `LandStructures.PuzzleSitesKeepTheirSpacing` | spacing and keep-out rules on the real map |
| `LandStructures.EveryDeviceNicheHasABedrockCore` | a voxel scan behind each niche |
| `Bench.*` on every preset | footings 0 defects, reach, sight lines |
| `Puzzles.EveryPlacedShrineIsSolvable` | for each shrine on the real map, its template's solution in the stamped site (sim, real terrain) |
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

## Open questions (each with the recommended answer)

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
