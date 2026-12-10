# Summit tower: the movement course of the starter guide, and the dragon later

[[../../../00 Docs Map|Docs map]] · [[../README|engine docs index]] · [[../ROADMAP|roadmap]] · [[land|land]] · [[magic|magic]] · [[map|map]] · [[game-ui|game UI]] · [[open-world|open world]]

| | |
|---|---|
| Status | `[tower-1]` and `[tower-2]` built (2026-12-09), `[tower-2b]` (the trial lines) built (2026-12-10); headless only, the owner's windowed check 66 not run yet. `[tower-3]` (the dragon in the sky) and `[tower-4]` (the dragon fight on the top) are planned. |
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

## Trial lines (`[tower-2b]`)

The owner, 2026-12-10: the summit parkour must be harder. The play design (puzzles.md "The Ascent") turns the tower
into a quest of the right spells: each spell's floor keeps the course above as its easy **learn line** and gets a
hard **trial line** beside it, with a floor seal at its end. `[tower-2b]` builds the trial lines with what the movement
rule has now, so `[ascent-1]`..`[ascent-3]` add seals, timed elements and the combined storey to them, and never rip
them out. The 5 decks keep their heights, so every fall stays under 8 m.

Each trial is a list of steps (`voxel::SummitTowerTrial`, `voxel::TowerStep`: the move, the feet where it starts, the
aim, the feet once it is done; at most `voxel::kTowerStepsMax` = 4). A new trial is a new entry in
`SummitTowerCourseOf` and its boxes in `LandStructuresTower.cpp`; the tests drive every step with the pilot of its move.
Up is metres over the ground floor; (u, v) the hall's frame (u to the door).

| Floor | Spell | The trial line | The margin (m: measured by `SummitTower.TrialMarginsHold`) |
|---|---|---|---|
| 1 | Updraft x 2 | a gold pad on the ground floor at the west wall under deck 1: its Lift stops under the deck, and the feet hover 0.7 m over a ledge 3.375 m up beside it; the ledge's Lift rises through a hole in deck 1 | 0.7 s of hover to step off (m; puzzles.md: 0.6-1.0 s) |
| 2 | Dash x 2 | a walled corridor along the east part of deck 1 from the lobby to the learn line's landing: two pits of 7.125 m with a slab of 0.875 m between them; each leg lands 0.375 m lower (a step at the start, the slab at deck 1, the landing at 6.5 m), as a dash drops 0.44 m | 1.15 x the gap (m) |
| 3 | Permafrost Climb x 3 | three walls of 2 m from deck 1 against the north wall, under the leap's pit, to 12.875 m; a jump onto deck 3 | the climb's ledges stand on walls up to 2.25 m: 1.125 x |
| 5 | Meteor Leap | from the lip of a pit 12.75 m square in deck 3 (the corner under the bridge) across a gap of 9.75 m to the bridge's far side on deck 4, 3.5 m up | 1.14 x the gap (m) |

- **Floor 4** (Rising Spire) has no trial line yet: puzzles.md's is a bridge to a moving platform, which needs riding
  (`[phys-6]`). It is `[ascent-3]`'s, as is the combined storey.
- **Timed elements** (gusts, crumbling slabs, the fire jet, the swinging log) are `[ascent-2]`'s, on top of these lines:
  they need `[trap-1]`, `[trap-2]` and the server zones on a timetable.
- **Where puzzles.md's numbers did not fit the decks:** floor 1 is 6.875 m high, so its trial is two Updrafts, not three
  in a 14 m shaft; Meteor Leap reaches about 11.1 m at 3.5 m up (m), so floor 5's gap is 9.75 m, not 11 m at 4 m up; floor 3's face is 6 m in three walls as designed.
- **The HUD:** on a trial line only the floor's name, `TRIAL, FLOOR 2: DASH` (no how-to line). The log:
  `Tower: trial N (SPELL)` and `Tower: trial N passed` (N the floor).
- **What changed for the learn line:** a fall off the bridge (stage 6) lands on deck 2 now, not deck 3 (6.875 m: still
  under 8 m), so the player goes up the stairs (stage 4) again. Floor 3's second and third walls stand on deck 2's
  corner too (0.375 m and 2.375 m over it): a player on deck 2 may join that trial halfway.
- **The guide counts a trial** only for feet that stood on its line: grounded outside its zone and outside its goal
  ends it, so the learn line's way into the same goal logs nothing.
- **Skips:** a player who falls into a Dash pit can Updraft back up into the corridor (the learn line's pit allows the
  same). The trials teach; seals (`[ascent-1]`) are the reward, not a lock.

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
- `SummitTower.EveryTrialIsPassedWithItsSpell`: each trial line from its first step's start, step after step with its
  spell, reaches its goal. It prints `Tower: trial N passed`.
- `SummitTower.NoTrialIsPassedWithoutItsSpell`: walking and running jumps reach no trial's goal.
- `SummitTower.TrialMarginsHold`: puzzles.md's knobs, measured: a Dash or Meteor Leap trial passes from a start moved
  back in steps of 0.125 m, and its reach is 1.05-1.2 x its gap; a Permafrost wall is 1.08-1.15 x under 2.25 m; an
  Updraft's hover leaves at least 0.5 s to step off.
- Screenshots: `--camera tower` (the tower from the trail), `--camera tower-inside` (the course from stage 5's start:
  the leap's pit and its landing) and `--camera tower-trial` (floor 5's trial from its lip).

## Stages

| ID | Stage | Acceptance |
|---|---|---|
| `[tower-1]` | The tower on the summit: the plan, the stamp, the keep-out, the height range of `world.session`, the map label. | Golden hash on two bakes; G26 and G27 pass; the screenshots; the chunk count and the frame time at the tower (m). |
| `[tower-2]` | The course and the guide: the 8 stages, the HUD hints, the log lines, the tests. | Every stage passed with its spell and none without (`SummitTower.*`); the owner climbs it in a window (check 66). |
| `[tower-2b]` | Built 2026-12-10. The trial lines of floors 1, 2, 3 and 5 ("Trial lines"): steps, the HUD's floor name, the log lines, the tests, `--camera tower-trial`. | Every trial passed with its spell and none without; the margins in puzzles.md's knobs; falls under 8 m (`SummitTower.*`); the owner's check 66. |
| `[tower-2c]` | Folded into puzzles.md: crumbling slabs are `[ascent-2]` (on `[trap-1]`'s `Drop`), the moving platform `[ascent-3]` (on `[phys-6]`'s riding). | - |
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
