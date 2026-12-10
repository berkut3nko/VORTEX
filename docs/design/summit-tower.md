# Summit tower: the movement course of the starter guide, and the dragon later

[[../../../00 Docs Map|Docs map]] · [[../README|engine docs index]] · [[../ROADMAP|roadmap]] · [[land|land]] · [[magic|magic]] · [[map|map]] · [[game-ui|game UI]] · [[open-world|open world]]

| | |
|---|---|
| Status | `[tower-1]` and `[tower-2]` built (2026-12-09, headless only; the owner's windowed check 66 not run yet). `[tower-3]` (the dragon in the sky) and `[tower-4]` (the dragon fight on the top) are planned. |
| Decided | The owner, 2026-12-09: "Plan in summit make big tower with parkur platform inside, it will be as part of starter guide to study how use magic for moving around, later to finish demo we implement dragon fight on top of tower, dragon will as part of embient which flight around hollow keep in sky". Our answers to the open questions (below) were taken with the stage. |
| Next | `[tower-3]` after the demo's open work in ROADMAP "Next"; the owner's check 66. |
| Open | "Open questions" 1-6, each with the answer we took. |
| Marks | (e) is an estimate; (m) is measured. 1 voxel = 0.125 m. "Up" heights are metres over the tower's ground floor. Code read at engine `9932eeb` (protocol 30, `sim::kPlayerRuleRevision` 9). |

## The goal

A new player learns to move with magic before the castle and the fights. The summit of the starter region (the map's
`SUMMIT` landmark, the highest dry ground of the fine grid) gets a tall stone tower. Inside, a course of platforms, gaps
and walls climbs to the top in stages. Each stage needs one movement spell, and the HUD names the spell and its key
while the player stands in the stage. The top is a flat platform for the dragon fight of a later stage.

## The site

- **Where:** the landmark point of `voxel::BakeLandStarter` (world (-238, 156) m on the first map, map (2210, 836)).
  The ground there is a broad dome: within 15 m of the point it lies between 107 and 110 m (the drawn heights).
- **Hollowkeep:** the castle's keep stands at world (-188, -156), 316 m away. The castle event's zone (castle-siege.md
  "The event in the open world") loads within 300 m of the dome's centre and holds 72 x 72 chunks (288 m) round it, so
  the tower is outside both.
- **The trail:** `voxel::BakeLandStarter` already runs a trail from the village to the landmark (711 m on the first
  map). The tower's door faces the trail's last metres: the quarter turn nearest to the direction from the point to the
  trail point 30 m back along it.
- **Keep-outs:** the wayside planner keeps sites 36 m from the landmark (was 20 m), so no site stands on the tower or
  its door path.

## The size: why about 32 m and not 60-100 m

The owner's estimate was 60-100 m. Three limits set the height:

1. **The build ceiling.** The summit's ground is about 110 m and a session's world ends at 128 m today
   (`world.session` `height = -48 128`, view-distance.md "Fixed range"). Any tower needs a higher ceiling. A height
   range of -48..192 m costs 16 more chunk rows (60 rows, under the cap of 128): sky cells of 28 bytes and grid words,
   nothing else. 192 m leaves 46 m of sky over the top for the dragon.
2. **The course.** Each stage is one spell's reach (below): 4-8 m of rise. A 60 m course would need 12-15 stages or
   long plain stairs between them, so a tutorial of 20 minutes and repeats of the same 5 spells.
3. **The chunk budget.** A hollow tower of 24 x 24 m is about 7 x 7 chunk columns. Each storey of stone decks and
   walls is a non-uniform chunk row: about 30 chunks a row of 4 m (e). 32 m is about 400-500 stored chunks, 15-18 MB
   in the shared store (e), with the game under 7000 slots. 100 m would be 2.5 times that, in one view.

So: a square keep of 24 x 24 m outside (walls 2 m thick, a 20 x 20 m hall inside), its roof platform 28.25 m over the
ground floor, a crenellated parapet 1.5 m over the roof and 4 corner turrets 4 m over it (about 32.5 m over the floor,
about 39 m over the foundation's lowest point). From the summit at 110 m its top stands near 142 m, the highest thing on the
island.

## The tower

All records are the wayside structures' `Box` records (land.md "Wayside structures": a plan of the fort's records in
the site's frame, turned in quarter turns, stamped per chunk by the land generator after the plants). Nothing new
travels: a session's server and clients plan the same tower from the same bake, as every other structure.

- **Walls:** 2 m thick from 1.5 m under the footprint's lowest ground up to the parapet: 0.5 m of granite on each
  face round a 1 m core of bedrock (indestructible). Granite resists the basic blast (hardness 7.5 against power 6), and
  a spell that bores the face stops at the bedrock. So no one carves a shortcut through a wall.
- **Decks (floors):** 1 m thick: 0.25 m of granite on top and under, 0.5 m of bedrock between. The ground floor is a
  granite slab on a bedrock plinth down to the foundation.
- **Air:** the hall's air box clears the ground inside the walls from the ground floor up (the summit's dome is
  1-3 m higher than the door's ground in the middle; the rule "terrain never comes up" holds).
- **Door:** 3 m wide and 3.5 m high in the front wall, with granite quoins, and a granite step down to the trail.
- **Light:** arrow slits 0.375 m wide and 2 m high in each storey's walls (too narrow for a player), and a lantern at
  each stage's start (`FortPlan::lights`).
- **Top:** a granite platform over the whole 24 x 24 m with a parapet 1.5 m high and 0.75 m thick and 4 corner turrets
  of 3 x 3 m; the course comes up through a notch of 3 x 4 m at one wall. 22.5 x 22.5 m of flat floor inside the parapet.

## The course

Measured reach of the movement rule (`sim::StepPlayer`, `sim::PlayerTuning`, the spell table at `9932eeb`):

| Move | Reach |
|---|---|
| Jump | 4.6 m/s up: 1.08 m high; a running jump at 7 m/s covers about 6.5 m on the level |
| Updraft | a Lift column from the hit floor up to 10 m or the first ceiling; 9 m/s up, a hover 0.5 m over its top, 90 ticks |
| Dash | 8 m along the aim in 18 ticks (0.3 s), gravity on, then 4 m/s of carry |
| Permafrost Climb (a tap on a wall) | ice ledges from the wall's foot up to 4 m, one every 0.75 m, 0.625 m out, alternating sides |
| Rising Spire stairs | knit steps 1 m wide, 0.375 m rise, 0.5 m run, along the drawn line; at most 16 m along the slope |
| Rising Spire bridge | a knit deck 1.5 m wide between two ends 3 m or more apart; at most 16 m |
| Meteor Leap | 12 m/s along the aim, pitch 15-80 degrees; `sim::LeapAimToward` aims at a landing point |

Each stage is sized so the plain jump cannot pass it and its spell passes it with margin. Other spells may pass a stage
too (a sloped bridge also crosses the leap's pit): the guide names the spell the stage teaches. Every stage goes
from one deck to the next or across a pit in a deck, and every pit or opening lies over a lower deck, so a fall lands
inside the tower on the floor under it: at most 6.875 m down, so a jump's 1.08 m in still lands under the 8 m of
fall damage (fight.md). A rider of the Updraft who does not step off falls back as `Lifted`: no fall damage either.

| Stage | Spell | From | To | The obstacle |
|---|---|---|---|---|
| 1 | Updraft | ground floor (up 0) | deck 1 (up 6.875) | a 3.5 x 3.5 m hole in deck 1 over a gold pad in a corner |
| 2 | Dash | deck 1 | the landing past the pit (up 6.5) | a corridor 3 m wide under a ceiling 2.25 m high (no jump) with a pit 7 m long |
| 3 | Permafrost Climb | the landing (up 6.5) | deck 2 (up 10.5) | a shelf of 2 m, then a wall of 2 m to deck 2's edge, each with a dark (damp granite) face; one cast for each |
| 4 | Rising Spire stairs | deck 2 | deck 3 (up 13.875) | a sheer wall of 3.375 m with a dark face beside a slot in deck 3; a tap on the wall raises stairs to its top (under 6 m) |
| 5 | Meteor Leap | deck 3 | deck 4 (up 17.375) | a pit 6.5 m long in deck 3, the landing 3.5 m up on its far side |
| 6 | Rising Spire bridge | deck 4's landing | deck 4's far side | a chasm 10 m across, over deck 3 (4 m down); hold RMB at the edge and sweep the aim up to the far side |
| 7 | Updraft | deck 4's far side | deck 5 (up 24.25) | a 3 x 3 m hole in deck 5, 6.875 m up, over a gold pad |
| 8 | Permafrost Climb | deck 5 | the top (up 28.25) | a shelf of 2 m, then a wall of 2 m to the top's edge, under the top's notch (3 x 4 m) |

**Why each climb is two walls of 2 m:** a tap of Permafrost Climb lays its ledges on alternate sides of one line, so
ledge N + 2 stands 1.5 m over ledge N on the same side: 1.25 m of room under it, and the player is 1.8 m tall. On a wall
of 4 m no one can stand on the first three ledges (measured in `SummitTower.EveryStageIsPassedWithItsSpell` before the
change: the capsule stops under the ledge above). A wall of 2 m gets 2 ledges and no third over the head. This is a
finding for the spell (magic.md "Permafrost Climb"), not for the tower: when the spell's ledges change, the tower still
works.

The exact boxes are in the code (`voxel::SummitTowerCourse`); each stage has a zone (where its hint shows), a start
(where the player stands to cast), an aim (the point the guide's arrow and the test aim at) and a goal (feet in it:
passed).

## The guide

- **The hint:** while the feet are in a stage's zone, the HUD shows a context prompt at the top centre in the use
  prompt's style (`DrawContextPrompt`, game-ui.md "The clean HUD"): `TOWER 3/8: PERMAFROST CLIMB [C]` and a second line
  with what to do (`Cast at the dark wall, jump up its 2 ledges; again at the next wall`). The key is the hotbar slot (1-5) that holds
  the spell, else `[C]` (the spell wheel). The hint is client-only presentation (no state, no wire).
- **The map:** the summit's landmark is labelled `SUMMIT TOWER` on the map and the minimap (map.md "Landmarks").
- **Checkpoints:** none. A fall lands one deck down.
- **The log:** the game logs `Tower: stage N (SPELL)` when the feet enter a stage's zone, and `Tower: stage N passed`
  when they reach its goal; `Tower: top reached` on the platform.

## The harder course (`[tower-2b]`, planned 2026-12-10)

The owner, 2026-12-10: the summit parkour must be harder. `[tower-2b]` keeps the 5 decks and their heights (so every
fall stays under 8 m, as above) and makes the stages harder with what the movement rule has now: wider gaps near a
spell's reach, narrow and slick landings, two moves in one stage, and Updraft as the wind that carries the player to a
place a Dash must finish. Moving and crumbling platforms do not exist yet (no mechanism moves a floor on its own, and
nothing breaks a deck under a player): they are the planned `[tower-2c]`.

The reach that sets each margin (the table in "The course"; mana: a pool of 100, 15 a second back, Dash and Updraft
20, Meteor Leap 45; a charge changes neither Dash nor Meteor Leap):

- Dash works in the air: from the Updraft's hover (0.5 m over the column's top) it carries 8 m and drops 0.44 m.
- Ice is slick: a Dash's 4 m/s of carry decays 6 cm/s a tick there, about 2.2 m of slide (e). A landing of ice shorter
  than that is a timing test: the next Dash must start at once (the spell gap is 12 ticks).
- Two Meteor Leaps in a row cost 90 mana: a full pool. Each stage starts on a floor where the pool refills.

| Stage | Moves | The obstacle (harder) | The margin |
|---|---|---|---|
| 1 | Updraft, then Dash | the gold pad stands in a shaft 3 x 3 m; deck 1 has a ring of air round the hole, so its nearest floor is 5 m from the column | Dash 8 m against 5 m; a miss falls 7.4 m as `Lifted` |
| 2 | Dash, Dash | under the low ceiling: a pit of 7 m, an island of ice 2.5 m long, a pit of 6 m | 8 m against 7 m; the island slides off in about 0.6 s, the spell gap is 0.2 s |
| 3 | Permafrost Climb x2 | as now, but the shelf stands across a gap of 1.5 m from the landing, on a strip 1.5 m wide | the gap is a running jump; the ledges are as now |
| 4 | Rising Spire stairs | a sheer wall of 4.5 m (the stairs reach 6 m) from a ledge 2 m wide | 6 m against 4.5 m |
| 5 | Meteor Leap, Meteor Leap | a pit of 13 m in deck 3 with a pillar of 2.5 x 2.5 m, 2 m up, in its middle; deck 4's landing 1.5 m over the pillar | each leap 6-7 m, half of the leap's reach |
| 6 | Rising Spire bridge | a chasm of 14 m (the bridge reaches 16 m) | 16 m against 14 m |
| 7 | Updraft, then Dash | as stage 1 under deck 5, mirrored | as stage 1 |
| 8 | Permafrost Climb x2 | as stage 3, to the top | as stage 3 |

How it is built so the play-design quest (one floor per movement spell) can extend it:

- A stage becomes a list of steps (`voxel::TowerStep`: the move, the start, the aim, the exit), at most 4. The HUD
  names the step's spell (`TOWER 2/8: DASH 2/2 [key]`); the log keeps `Tower: stage N passed`.
- Each floor is one entry of a table in `LandStructuresTower.cpp` (its height over the ground floor, its obstacle's
  boxes in the hall's frame, its stage's steps). A new floor is a new entry; the decks above move up by its height.
- The test drives every step with the pilot of its move (`SummitTower.EveryStageIsPassedWithItsSpell`); a stage is
  passed only when its steps run in order. `SummitTower.NoStageIsPassedWithoutItsSpell` and
  `SummitTower.FallsLandInsideTheTower` stay.

## Sessions

The tower is a land structure: the server and every client stamp it from their own bake (land.md "The map in a
session"). It has no state: no door, no mechanism, nothing the server owns. `world.session` gets the height range
-48..192 m (`land.session` keeps -48..128 m: the tower lies about 215 m outside its play area, out of its window). The world's buildHash already covers
the land golden hashes, so a client of an older build is refused at the join with the land hash's reason.

Idle regeneration (open-world.md "Idle regeneration") gives the tower back from the generator like any terrain; the
conjured steps, ledges and bridges expire on their own.

## Tests

- `LandStructures.SummitTowerIsTheSameOnTwoBakes`: the tower's records hash the same on two plans (every turn, and on
  flat ground) and equal the pinned golden; `LandStructures.GoldenHash` moves once.
- `LandStructures.TheSummitTowerStandsOnTheLandmark`: one tower on the landmark, no other site within 36 m, 8 stages
  with each start in its own zone.
- `SummitTower.EveryStageIsPassedWithItsSpell` (VortexSimTests): a simulation of flat ground with the tower stamped by
  the land stamper; for each stage the player stands at its start, casts its spell through `sim::CastSpell` (the
  server's cast pipeline) with the guide's aim or drawn stroke, and is stepped by `sim::StepPlayer` with a short pilot
  (walk to a point, jump when blocked) until the feet stand in the goal. It prints `Tower: stage N passed`.
- `SummitTower.NoStageIsPassedWithoutItsSpell`: the same pilot with no spell (walk and jump only) reaches no goal.
- `SummitTower.FallsLandInsideTheTower`: every pit and opening lies over a deck of the tower, under 8 m down with a
  jump's height in.
- Screenshots: `--camera tower` (the tower from the trail) and `--camera tower-inside` (the course from stage 5's start:
  the leap's pit and its landing).

## Stages

| ID | Stage | Acceptance |
|---|---|---|
| `[tower-1]` | The tower on the summit: the plan, the stamp, the keep-out, the height range of `world.session`, the map label. | Golden hash on two bakes; G26 and G27 pass; the screenshots; the chunk count and the frame time at the tower (m). |
| `[tower-2]` | The course and the guide: the 8 stages, the HUD hints, the log lines, the tests. | Every stage passed with its spell and none without (`SummitTower.*`); the owner climbs it in a window (check 66). |
| `[tower-2b]` | Planned. The harder course ("The harder course"): steps per stage, the floor table, the 8 harder stages. | Every step passed with its move (`SummitTower.*`); falls under 8 m; the owner's check 66. |
| `[tower-2c]` | Planned. Moving and crumbling platforms: a mechanism that carries a floor on a timetable from the tick (the server's state, as the doors), and a deck that breaks after a player stands on it. | Every client sees the same platform at the same tick; a bot passes on the timetable; hashes equal. |
| `[tower-3]` | Planned. The dragon in the sky: an ambient flyer (presentation, no collider) that circles over Hollowkeep and the summit on a fixed path from the server's tick, so every client sees it in the same place. | Every client draws it at the same place (from the tick only); its cost under 0.1 ms on the UHD 620; the owner's check 67. |
| `[tower-4]` | Planned. The dragon fight on the top: the server's boss (health, attacks, phases) that lands on the top platform; the tower's top as an event area (event-areas.md) with its own rules and a reset. | A bot party of 4 kills it in a scripted run with hashes equal; it never leaves the top's air box; the owner's check. |

## Open questions (with the answer we took)

1. **The height:** about 32 m (above "The size"), not 60-100 m. A taller tower is a later change of the plan's
   constants, if the owner wants more stages.
2. **Ropes and climbing ([mech-5]):** not a stage. A climbing rope is the server's mechanism and the tower has no state;
   a later stage can hang ropes from the decks as the castle does.
3. **Checkpoints:** none; each deck catches a fall.
4. **Can a player skip a stage with another spell?** Yes in places (a sloped bridge over the leap's pit, an Updraft
   beside a Permafrost wall). The guide teaches; it does not forbid.
5. **Who may use the tower in a fight?** Anyone: the tower has no rules of its own until `[tower-4]` makes its top an
   event area.
6. **The dragon's path:** `[tower-3]` decides it; a fixed loop from the tick keeps it out of the replicated state.
