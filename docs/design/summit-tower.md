# Summit tower: the movement course of the starter guide, and the dragon later

[[../../../00 Docs Map|Docs map]] · [[../README|engine docs index]] · [[../ROADMAP|roadmap]] · [[land|land]] · [[magic|magic]] · [[map|map]] · [[game-ui|game UI]] · [[open-world|open world]]

| | |
|---|---|
| Status | `[tower-1]` and `[tower-2]` built (2026-12-09), `[tower-2b]` (the trial lines) built (2026-12-10) and replaced the same day by `[tower-2d]`: the floorless shaft with a spiral stair, nine sections and two sliding stairs; headless only, the owner's windowed check 66 not run yet. `[tower-3]` (the dragon in the sky) is built as ambient.md's `[amb-6]`. `[tower-5]` (the arena on the top) is built (2026-12-16; the owner approved the shape that day), headless only: the owner's windowed check 86 is not run yet; `[tower-4]` (the dragon fight, "The fight") is built on it (2026-12-17), headless only: the owner's windowed check 91 is not run yet. |
| Decided | The owner, 2026-12-15, on the fight the arena must serve: "in boss fight plan that dragon will flight around tower and attach to edges of tower, some times stand on on top to charge powerfull attack compelling player to active jump with spells and dash to avoid damage, notes for summit tower fight arena desing" (`[tower-4]`, `[tower-5]`). The owner, 2026-12-15: "prepare top of Summit tower for boss fight location" (`[tower-5]`). The owner, 2026-12-10, after a play on the live build: "Summit tower is bad, make it floorless, maybe like big spiral stairs with broken segments, moveable elements as traps" (`[tower-2d]`). The owner, 2026-12-09: "Plan in summit make big tower with parkur platform inside, it will be as part of starter guide to study how use magic for moving around, later to finish demo we implement dragon fight on top of tower, dragon will as part of embient which flight around hollow keep in sky". Our answers to the open questions (below) were taken with the stage. |
| Next | `[ascent-1]`; the owner's checks 66, 86 and 91. |
| History | [floors-2026-12-10.md](../history/summit-tower/floors-2026-12-10.md) (the five decks and the trial lines) |
| Open | "Open questions" 1-12, each with the answer we took. |
| Marks | (e) is an estimate; (m) is measured. 1 voxel = 0.125 m. "Up" heights are metres over the tower's ground floor. Code read at engine `543e8ad` (protocol 32, `sim::kPlayerRuleRevision` 10). |

## The goal

A new player learns to move with magic before the castle and the fights. The summit of the starter region (the map's
`SUMMIT` landmark, the highest dry ground of the fine grid) gets a tall stone tower. Inside, a course of platforms, gaps
and walls climbs to the top in sections. Each section needs one movement spell, and the HUD names the spell and its
key while the player stands in it. The top is a walkway round the open shaft for the dragon fight of a later stage.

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
2. **The course.** Each section is one spell's reach (below): 1-7 m of rise. A 60 m course would need many more turns
   of the stair or long plain flights between the sections, so a tutorial of 20 minutes and repeats of the same spells.
3. **The chunk budget.** A tower of 24 x 24 m is about 7 x 7 chunk columns. Its walls and stair make each chunk row of
   4 m non-uniform: about 30 chunks a row (e). 32 m is about 400-500 stored chunks, 15-18 MB in the shared store (e),
   with the game under 7000 slots. 100 m would be 2.5 times that, in one view.

So: a square keep of 24 x 24 m outside (walls 2 m thick, a shaft of 20 x 20 m inside), its walkway 28.125 m over the
shaft's floor. Over it stand the gallery and the arena ("The arena on the top"), its floor 34.125 m over the shaft's. From the summit at 110 m
the arena stands near 144 m and its horns near 155 m, the highest thing on the island.

## The tower

All records are the wayside structures' `Box` records (land.md "Wayside structures": a plan of the fort's records in
the site's frame, turned in quarter turns, stamped per chunk by the land generator after the plants). A session's server
and clients plan the same tower from the same bake, as every other structure. Its six sliding slabs are mechanisms
("The sliding stairs"), and so are its three blades and eight crumbling blocks ("The blades and the crumbling corners").

- **Walls:** 2 m thick from 1.5 m under the footprint's lowest ground up to the parapet: 0.5 m of granite on each
  face round a 1 m core of bedrock (indestructible). Granite resists the basic blast (hardness 7.5 against power 6), and
  a spell that bores the face stops at the bedrock. So no one carves a shortcut through a wall.
- **No floors** (the owner, 2026-12-10: "make it floorless, maybe like big spiral stairs with broken segments"): one
  shaft of 20 x 20 m from the floor to the gallery. The floor is a granite slab on a bedrock plinth down to the foundation.
- **The spiral stair:** 3 m wide along the inner walls, two turns from the floor to the walkway, the door's wall last in
  each turn. Its flights are steps of 0.5 m by 0.25 m (under the 0.35 m step height), each a granite block 1 m deep
  under its top; its landings are 1 m thick (0.25 m of granite on top and under, 0.5 m of bedrock between). Each break
  in it is a section of the course.
- **Air:** the shaft's air box clears the ground inside the walls from the floor to the gallery (the summit's dome is 1-3 m
  higher than the door's ground in the middle; the rule "terrain never comes up" holds).
- **Door:** 3 m wide and 3.5 m high in the front wall, with granite quoins, and a granite step down to the trail.
- **Light:** the gallery's openings and the arena's barred eye over the shaft, arrow slits 0.375 m wide and 2 m high at five heights in
  each wall (too narrow for a player), and 13 sconces: an iron bracket with a burning torch (the `torch` material, which
  glows) on the wall beside each section's start and one high on each wall, each with a light of radius 12 m
  (`FortPlan::lights`). The offline game and the session client both make the lights (game `src/LandLights.h`); before
  2026-12-10 a session client made no structure lights, and the tower was black inside.
- **Top:** the walkway on the walls' top: the stair's width round the shaft (open over the last climb) and the walls' 2 m, the gallery's floor
  ("The parts").

## The course

Measured reach of the movement rule (`sim::StepPlayer`, `sim::PlayerTuning`, the spell table at `9932eeb`):

| Move | Reach |
|---|---|
| Jump | 4.6 m/s up: 1.08 m high; a running jump at 7 m/s covers about 6.5 m on the level and 6.9 m to a landing 0.375 m lower (measured) |
| Updraft | a Lift column from the hit floor up to 10 m or the first ceiling; 9 m/s up, a hover 0.5 m over its top, 90 ticks |
| Dash | 8 m along the aim in 18 ticks (0.3 s), gravity on (it drops 0.44 m), then 4 m/s of carry |
| Rising Spire stairs | a tap on a wall: knit steps 1 m wide, 0.375 m rise, 0.5 m run, up to its top (at most 6 m) |
| Rising Spire bridge | a knit deck 1.5 m wide between two ends 3 m or more apart; at most 16 m |
| Meteor Leap | 12 m/s along the aim, pitch 15-80 degrees; `sim::LeapAimToward` aims at a landing point |

Nine sections in two turns (`voxel::SummitTowerCourse::stages`). No section needs Permafrost Climb: the owner remakes
it into Ice Peaks (2026-12-10), which lays no ledges. The first turn teaches each move with room to spare;
the second turn is the Ascent's trial line (puzzles.md "The Ascent"): the same moves at the edge of their reach, and the
HUD names them only. Up is metres over the shaft's floor; (u, v) the shaft's frame, u to the door.

| # | Turn | Move | Where | The break |
|---|---|---|---|---|
| 1 | learn | Sliding Stair | the south wall, 1.75 m up | three slabs of 2 m that slide into the wall together: out 3 s of every 5 |
| 2 | learn | Dash | the west wall, 4.5 m up | a gap of 7.5 m (a running jump covers about 6.9 m); the landing 0.375 m lower (a dash drops 0.44 m) |
| 3 | learn | Updraft | the north-west corner, 4.125 m up | a gold pad; a ledge 6.875 m up beside its column (over Rising Spire's 6 m) |
| 4 | learn | Rising Spire stairs | the north wall, 11 m up | a sheer wall of 3.375 m with a dark (damp granite) face 6 m along the ledge: a tap on it raises stairs to its top |
| 5 | learn | Rising Spire bridge | the east wall, 14.375 m up | a level gap of 8 m: hold RMB at the edge and sweep the aim to the far side |
| 6 | trial | Sliding Stair | the south wall, 15.375 m up | three slabs as a wave: each fully out 0.6 s (80 ticks from the start of its 45-tick slide), half a second after the one before |
| 7 | trial | Meteor Leap | the west wall, 18.375 m up | a gap of 9.75 m, the landing 3.5 m up |
| 8 | trial | Dash x 2 | the north wall, 22.375 m up | pits of 8 m and 7 m from a step 2.5 m deep in the corner, a slab of 0.875 m between them; the slab 0.5 m under the step and the landing 0.625 m under the slab, so a chained second Dash (a dash drops 0.44 m) goes over the slab's edge |
| 9 | trial | Updraft x 2 | the east wall, 21.25 m up | a gold pad under the walkway: its Lift stops under it, and the feet hover over a ledge 3.375 m up and 1.5 m off; step onto it in the hover, then Updraft from the ledge up past the walkway (28.125 m) and step onto it |

Each section is a list of steps (`voxel::TowerStep`: the move, the feet where it starts, the aim, the feet once it is
done; at most `voxel::kTowerStepsMax` = 4), a zone (where its hint shows), a goal (feet in it: passed) and its widest gap
or face. Plain flights join the sections. A new section is a new entry in `SummitTowerCourseOf` and its boxes in
`LandStructuresTower.cpp`; the tests drive every step with the pilot of its move.

- **Sized so that** the plain jump cannot pass a spell's section and the spell passes it. Other spells may pass a section
  too (a Meteor Leap over the bridge's gap, a Dash over the sliding slabs: traps.md names Dash as the slabs' counter).
  The guide names the move the section teaches.
- **The trial margins** (puzzles.md "How the parkour gets harder", measured by `SummitTower.TrialMarginsHold`):

| Section | Knob | Measured |
|---|---|---|
| 6 Sliding Stair | timing window 0.6-1.0 s, never under 0.5 s | 60 ticks (1.0 s) |
| 7 Meteor Leap | reach 1.08-1.15 x the gap, never under 1.05 | 1.14 x its gap of 9.75 m |
| 8 Dash x 2 | the same | 1.17 x its first gap of 8 m |
| 9 Updraft x 2 | the hover's window to step off 0.6-1.0 s, never under 0.5 s | 48 ticks (0.8 s) |

- **Falls** (the owner: a fall must hurt but not kill from low sections): the shaft is open, so a miss falls to the
  floor or onto the first turn's stair. From sections 1 and 2 the fall stays under the 8 m of fall damage (fight.md);
  from higher it hurts, at most `FightRules::fallMaxDamage` (25 of 100), so no fall kills from full health. A rider of
  the Updraft who does not step off falls back as `Lifted`: no fall damage. The way back up is the stair from the door.

### The sliding stairs

Sections 1 and 6 are traps of moving elements on what the mechanism system has now (mechanisms.md; traps.md's devices
are not built): each slab is a `Portcullis`-kind mechanism of granite, 2 m along the stair, 1.75 m deep and 0.5 m thick,
that slides out of a slot in the wall into the stair and back.

- **The plan:** `voxel::SummitTowerCourse::slabs` (box, the step into the wall, the travel, the phase, the time out).
  `sim::PlanBuildingDoors` makes each a template mechanism with the tower's doors' plan, keys `site index * 8 + slab`,
  so the server's and the offline game's door set build them near players as the building doors (mechanisms.md
  "Building doors"): within 48 m, the budget's 32 live, taken away past 64 m.
- **The cycle:** `voxel::kTowerSlabPeriod` 300 ticks (5 s). A slab starts to slide out (45 ticks) at `phase + n * 300`
  and to slide back in (20 ticks) `outTicks` later. Section 1: phases 0, 0, 0, out 180 ticks. Section 6: phases 0, 30,
  60 (the wave runs the way the player walks), out 80 ticks.
- **Who drives it:** `sim::DoorSet::Step` (every `kDoorStepTicks`) gives each live slab its next segment
  `sim::kSlabLeadTicks` (30) ticks before it starts, at least `kMechanismLeadMax`, so every client has it before it
  starts. A server sends each as a `MechanismMove` (`DoorStepResult::moves`); a slab built in the step carries its
  segment in its spawn. The segments are a function of the tick: no new wire value, no protocol bump. A step pushes only
  the next segment, so two slide starts must be at least `kSlabLeadTicks + kDoorStepTicks` (40) ticks apart
  (`SummitTower.TheCourseClimbsTheShaft`). The lead is 21-30 ticks, as the building doors': a client with a round trip
  over about 350 ms gets a segment late and sees a correction beside the slab. A slab built while it slides out appears
  out at once (built at 48 m, so no player stands in it in practice).
- **Why it is a trap:** a `Portcullis` that moves away from its passage stays solid, and one that moves into it is a
  ghost (mechanisms.md "Collision with players"). Here the passage is the wall's slot: a slab sliding out is solid and
  becomes the stair; a slab sliding in is a ghost at once, and whoever stands on it falls into the shaft.
- **Cost:** 6 kinematic bodies near the tower (in the door budget), one segment of 16 B per slab every 2.5 s to each
  client of the zone (about 40 B/s), a step of a few microseconds every 10 ticks (e).
- **Not built:** fire jets (traps.md `[trap-2]`); a platform that carries the player sideways needs `[phys-6]`'s riding.
  puzzles.md's `[ascent-2]`, `[ascent-3]` add more traps to these sections.

### The blades and the crumbling corners

The owner's "moveable elements as traps" (2026-12-10), built with traps.md's `[trap-1]` (its "`[trap-1]` as built" has
the mechanics). They stand between the sections, so every section is still passed with its move and its own tests
are unchanged; the traps add their own timing.

- **Blades** (`SummitTowerCourse::traps.blades`): an iron head of 1.25 x 0.75 x 0.25 m on an arm of 2.5 m, hung from an
  iron beam out of the south wall over the stair's middle, swinging 32 degrees each way across the stair (the head
  stays a voxel off the wall and reaches 0.4 m over the shaft). Turn 1: one over the flight after the first sliding
  stair (u 4.75, a swing of 1.5 s). Turn 2: two over the flight after the wave (u 5.5 and 3.75, swings of 1.2 s a
  quarter of a cycle apart). A strike takes 20 and pushes 9 m/s the way the blade swings: every second swing pushes
  toward the shaft, so a struck player may fall (at most 25 more, never a kill from full health).
- **Crumbling corners** (`SummitTowerCourse::traps.crumbles`): the landing after the first flight (4 m up: a fall to
  the floor that does not hurt) and the corner after the bridge (14.375 m up) are four crumbling blocks each. A walk
  across never falls; a player who stops on a block for about a second does. The blocks come back after 4 s.
- **Margins** (`Traps.TheBladesLeaveATimingWindow`, puzzles.md's 0.5 s rule): a walk up the flight started on every
  6th tick of the first blade's cycle; the longest run of starts that pass untouched (the history file has the
  measured windows).

## The arena on the top

`[tower-5]`. The owner, 2026-12-15: "prepare top of Summit tower for boss fight location". The fight itself is `[tower-4]`.
Places on the arena are (x, y) metres from the shaft's middle, x to the front (over the door). Heights are over the
shaft's floor, as in the rest of this document. The floor stands near 144 m in the world.

### The dragon's size

From the parts of `src/Dragon.cpp` (ambient.md "The dragon"): 35.6 m from the snout to the tail's blade, of which the
tail is 14.5 m; a wing span of 31 m; the body 6 x 6.5 x 11.5 m; at rest with its wings folded about 12 m wide. It
stands 2.5 m from its body's middle to the ground. The keep is 24 m wide, so the dragon covers the whole of today's top.

### The fight it serves

The plan of `[tower-4]`, from the owner's words of 2026-12-15 ("Decided"). "The fight" has what is built and its numbers.

1. **Flight.** The dragon flies round the tower. Its lap is a circle of radius 48 m, 10-14 m over the floor. It breathes fire at the
   players as it passes. They take cover, and hit it with fast spells.
2. **Cling.** It lands on the rim at one of 4 fixed places, for about 8-12 s. Its claws hold the edge, its head and chest come in over the
   floor. It bites and breathes in an arc. The head is 0-7 m over the floor, so every spell and a Punch reach it. This is the party's
   best time to do damage.
3. **The charged attack.** It lands in the middle of the floor and charges for 3 s. Then fire covers the whole floor for 4 s. The players
   must jump, dash and leap over islands ("The charged attack").
4. It flies again. With less health it clings for a shorter time, charges more often and burns the islands faster.

### The shape

| | A: the keep's top, the shaft closed | B: a round crown over the keep (recommended) | C: a broken ring with bridges |
|---|---|---|---|
| Floor | a square of 22.5 m inside the parapet | a circle of 44 m | a ring of 9-19 m radius in 4 parts, 4 bridges of 3 m |
| Area | about 490 m2 | 1520 m2 | about 750 m2 |
| **Flight:** what a player sees | the whole lap | 73 % of the lap on average (a lap 10 m over the floor) | the whole lap |
| **Cling:** the floor in front of its head | 11 m, and the body hides half of the top | 4 places, 20 m to the middle | its weight is on a part 10 m wide: one blast area, no way round it |
| **Standing** in the middle | the body fits, the wings and the tail lie on the parapet; 5 m beside it | a free circle of 24 m; 16 m beside it | no: the middle is open |
| **The charged attack** | no room: 4 players stand on the dragon's feet | 8 islands over the fire, 4.5-7 m apart | the gaps are there, but the dragon cannot stand for it |
| A miss | hard to fall | the 4 cling places, with a ledge under them | at each step; most of the fight is the way back up |
| Light in the shaft | none from the top | an open gallery under the crown, a barred eye | as today |
| From the valley | the same square keep | a cup on a stem with 4 horns | a thin, torn edge |
| Chunks over today's | +50 (e) | +286 (m) | +200 (e) |

**B** is the only shape that serves all 3 of the dragon's positions and the charged attack. It takes the open view of C through its
gallery, and C's gaps as the gaps between its islands. It costs the most chunks, under 5 % of the game's 7000.

### The parts

- **The gallery** (28.125 to 32.625 m, 4.5 m clear): today's walkway stays the end of section 9, and the sections do not
  change. Over it stand piers with bedrock cores: 3 x 3 m at the corners, 2 of 1.5 x 2 m on
  each side. A sill of 1.25 m (a jump is 1.08 m) runs between them. Bars of bedrock stand in the 12 openings, 0.5 m apart, from the walls' core up: a player is
  0.6 m wide, so nobody gets out to the ledges and past the seal, with the sill broken too.
- **The crown** (the floor at 34.125 m): a disc of radius 22 m. Its edge is 1 m thick and its middle (radius 18 m)
  1.5 m: 0.25 m of granite on each face round a plate of bedrock. 8 sloped struts (1.5 m wide) carry the edge from the walls.
- **The horns:** 4 horns of granite round bedrock grow from the keep's corners at 25 m, hold the crown at radius 21 m
  and rise 11 m over the floor. They lean in over the rim, so the top reads as a claw. One is broken at 5.5 m. Their tops stand
  near 155 m in the world.
- **The floor, from the middle out:** the **eye** (radius 3 m), bars of bedrock 0.25 m wide and 0.25 m apart over the shaft; the
  **landing floor** (radius 12 m, a dark ring marks it) with nothing over 0 m on it; the **ring of islands** (12-19 m); the
  **rim walk** (19-21.25 m); the parapet.
- **The parapet:** 1.125 m (over a jump) with merlons of 1.625 m (a player's eye is at 1.62 m). It has 4 gaps of 6 m, the cling places.
- **The islands:** 8 blocks round bedrock. 4 corner islands of 4 x 4 m at (+-12, +-10.5). 2 side islands of 6 x 4 m at (0, +-15.5). The
  **gatehouse** of 7.5 x 5.5 m over the last stair. All of them are 3.5 m high. The 8th is the perch, 4 m high.
- **The catch ledges:** 2 platforms under the sides +-y, 4.25 m under the floor, out to radius 29 m and 25 m wide, with a rail of 1.125 m on the outer side and the ends. Each has a stair of 17 steps
  back up along the rim.

### The dragon's places

- **The lap:** a ring of free air from radius 30 m to 64 m, 4 m to 25 m over the floor, for a circle of 48 m with a span of 31 m. The inner wing
  tip passes 3 m outside the catch ledges and 10 m outside the rim. Nothing else stands there: the summit falls away. From the
  floor a player sees 73 % of a lap 10 m up, 78 % of one 14 m up (the mean of 266 points, 2 m apart; from the plan's boxes, not from the
  game). Close behind an island at the rim it is 35 %: that is the cover.
- **The cling places:** 4 gaps in the parapet at (+-7.5, +-20.75), 6 m wide for a body of 6 m. The dragon faces straight across the
  floor. Its fore claws hold a **sill of bare bedrock** (0.25 m high, 1.5 m deep), its hind claws the rail of the ledge. Under each place stand a strut
  and a ledge with bedrock cores. So no blast takes the edge away, however long the party shoots at it. The head comes in to about radius 14 m
  through a lane 7 m wide between a side island and a corner island: no island hides it.
- **The standing place:** the landing floor's middle. Its box is the cylinder of radius 12 m from the floor up to the ceiling
  (`TowerArena::clear`). With a dragon of 12 x 21 m on it (the tail lies between the islands), about 1270 m2 of the floor stay free for 4 players.
  The spread wings (15.5 m from the middle) pass over the islands (3.5 m, 6 m with their broken walls): it lands with its wings raised.
- **The perch:** a block of 9 x 8 m over the tower's door, 4 m over the floor, 1.5 m past the rim. The dragon lies on it before the fight, its head
  over the floor and its tail down the front of the tower: a player at the door looks up at the tail.
- **The ceiling:** the horns' tips stand 37 m under the 192 m ceiling. The lap at 14 m over the floor is at 158 m.
- **The ambient route** keeps about 50 m from the tower's middle. It does not change. `[tower-4]` takes the dragon out of the route for the fight.

### The charged attack

The owner wants an attack that makes a player "active jump with spells and dash". So cover must not be an answer.

1. **The warning, 3 s.** The dragon lands in the middle, lifts its head and its throat glows. The dark ring on the floor lights up. 3 s is
   the time to run 15 m to an island (about 2 s at 7 m/s) and cast.
2. **The fire, 4 s.** It fills the floor from the middle to the rim, 2 m high. It goes round every wall, down the stair's well and over the catch ledges. A
   player behind a stone burns. A player with the feet over 2 m does not.
3. **An island burns too.** An island that someone stands on glows at once and burns 2.5 s later. So one move is not enough: the player goes on to the
   next island before the fire ends.

How a player gets onto an island from the floor, and from one island to the next (`SummitTower.TheArenasIslandsAreReachedByMoves` runs the moves on the draft's stone; the times are from it):

| From | To | Ways | Feet over the fire (2 m) after | On the island after | Mana |
|---|---|---|---|---|---|
| the floor | any island | Updraft beside it | 0.6 s | 3.2 s (the Lift holds the player up until then) | 20 |
| the floor | any island | Meteor Leap from about 9 m away | 0.3 s | 1.2 s | 45 |
| the floor | any island | Rising Spire stairs at its wall | 2.2 s | 3.2 s | about 41 (from the price rule) |
| the floor | a corner island | 3 fallen drums, by jumps. A blast breaks them: for the first attack only | not measured | not measured (the test walks it) | 0 |
| a side island | a corner island, 7.1 m away, and back | a Dash aimed up (a jump is too short: 6.5 m) | always | 0.4 s | 20 |
| a side island | a corner island | a Rising Spire bridge | always | 3.7 s: too slow alone, for a party mate | about 50 (from the price rule) |
| a corner island | the perch, 4.5 m away; the gatehouse, 5.75 m away | a running jump | always | one jump | 0 |

- **Every island has 3 ways up with 3 different spells.** A step between islands needs a jump or a Dash; a Meteor Leap (about 11 m) covers each of them by its reach (not run).
- **The stairs need 2.2 s**, so a player who uses them must stand at the island when the warning starts. The Updraft and the leap answer in the last second.
- **The mana is enough.** The pool is 100. An Updraft and 2 Dashes cost 60. The most expensive answer (Meteor Leap and 2 Dashes) costs
  85. Mana comes back at 15 a second from 2 s after the last cast. A player who spent the pool on damage during the cling has too little: that is the choice of the fight.
- **The size:** the 8 islands have about 225 m2. 4 players on 4 islands burn 4 of them, and 4 are free to go to.

### Cover, damage and falls

| Part | Breaks | Stays |
|---|---|---|
| The islands | the broken walls on them (1.75-2.5 m of dark ashlar, hardness 3: any blast), the drums, the granite skin of 0.25 m | the bedrock core: the block and its top |
| The parapet, the ledges' rails | granite 7.5 (strong spells only) | - |
| The cling places | nothing | a sill of bare bedrock |
| The floor | the top 0.25 m of granite: under the step height of 0.35 m, so a hole never traps a foot | the bedrock plate |
| The 4 horns, the piers, the struts, the perch, the gatehouse, the ledges | the granite skin of 0.25 m | their bedrock cores |

- **The floor cannot fall.** Bedrock is an anchor in shred.md's Part 4b: it never fails and always supports. The plate, the
  piers, the horns, the struts and the ledges are one connected piece of it. The granite skins (shear 80 000 kg/m2) hang on it over 0.25 m:
  a load of 675 kg/m2 against a tension of 25 000.
- **Cover from a breath of the lap or the cling:** the islands' sides. A block of 3.5 m gives a shadow of 5 m or more against a mouth 10 m up at 46 m. On an island the
  broken wall gives cover until it breaks.
- **A missed jump inside** lands on the floor: in the fire it costs the fire's damage, and a spell brings the player up again.
- **A step over the rim** is possible at the 4 cling places only. A jump goes over the parapet from what stands on the floor: an island, the perch and
  the blocks beside it, a horn's foot. That fall goes down the side, as a push does (below). The catch ledge takes the fall 4.25 m lower, walking or running: no damage (it starts at 8 m),
  about 6 s for the way back by the stair, or 1 s with an Updraft (20 mana). The fire reaches the ledge, so it is no place to hide.
- **A push, a Dash or a running jump over a sill goes past the ledge** (a running jump lands about 31 m from the middle, the ledge ends at 29 m). That fall goes 34 m to the summit's ground. It costs at most 25 (`FightRules::fallMaxDamage`) and
  never kills from full health. `[tower-4]` brings a player of the fight whose feet pass under the gallery's floor back to the gallery, as it
  does with the dead. Without a fight the rule of today stays.

### The way in

1. Section 9 ends on the gallery's east side, as today (`Tower: top reached`).
2. The party **gathers in the gallery**: about 280 m2 of floor, 4 torches, a view over the valley on all sides.
3. **The last stair** starts in the middle of the back wall, opposite the door, from a landing of 2.5 x 8 m over the shaft. Its portal (an
   opening of 2.5 x 2.5 m) is the place of `[ascent-1]`'s roof seal: a `Seal` slides 2.5 m down, into its pocket under the portal
   (`TowerArena::pocket`: a hanging block with a bedrock shell). The slab sinks into the stone: the pocket stays full of granite, because an
   empty one would be a hole in the floor. The stair is closed in stone with a bedrock core, so no spell opens a way round the seal. The fight
   drives the seal ("The fight", "The seal"). Without a fight it is open.
4. 24 steps of 0.25 m go out under the crown and come up through a well at the back rim (19.5 m from the middle),
   out of the gatehouse. Its roof is an island. The perch is opposite, 39 m away: a player sees the dragon first.
5. **The dead come back in the gallery** beside the portal (`TowerArena::gather`), 4 m from the stair. They come
   back after 10 s, and the seal lets them up again; the party loses when nobody is on the floor. The gallery
   is under bedrock, so the dragon does not reach it.

From inside no other way leads up: a Lift ends under the crown, and the bars of the eye and of the gallery's openings are too narrow.
`SummitTower.TheSealIsTheOnlyWayUpFromInside` floods the air of the shaft and the gallery with a box smaller than a player, with only the bedrock left standing. **From outside** a player can climb any wall with Rising Spire stairs one over the other (6 m each, about 60 mana), as
today: "Open questions" 12.

### Light

- **By day** the shaft gets light through the gallery's 12 openings (about 185 m2 past the stair, against the 196 m2 of the open top) and
  through the eye (28 m2, half of it bars). It comes from the side, so the lower turn gets less of it than today.
- **By night** nothing changes for the shaft's 13 sconces. The gallery gets 4 more.
- **What burns for the camera** (game `src/TowerLights.h`, presentation only): within 30 m of the middle the 6 fire bowls over the arena's floor and the
  sconces under it; from farther off all of them. Of these the 12 nearest burn; a change fades over 0.5 s. The stone hides the
  others, and a hidden light would still cost its shadow rays.
- **The arena** has 6 fire bowls (radius 14 m): 2 at the perch, 2 at the arch, 2 at the sides.
- **Measured on the draft** (`--camera tower-inside`, the screen mean of the `Exposure:` line): at night 0.127, the same as before the
  arena and inside gate G33's range of 0.11-0.25; at noon 0.170 against 0.219 before. The sun still draws a patch on
  the wall through the gallery.

### The reset and the fight's zone

- **The box of the fight:** 16 x 16 chunk columns (64 x 64 m) round the middle, from the gallery's floor to the ceiling. The crown and the perch
  (radius 23.5 m) and the ledges (29 m) lie in it with 3 m to spare. The lap does not: the dragon has no voxels there, only its place. The fight has no sim zone of its own: it
  steps in the zone that holds the floor's middle, as the goblins do ("The fight", "Where it runs").
- **After a fight** the server makes the box's edited chunks again from the generator, each whole in a tick and at most 4 a tick, in place
  (`Server::Impl::MakeChunkPristine`). It takes the loose bodies and the ropes out first, and lifts a player whom the stone would bury. The tower has no state of its own there, so the broken walls, the drums, the parapet and the floor are back.
- **Without a fight** idle regeneration does it: 120 s after the last player went more than about 128 m away.

### Cost

Measured on the draft (2026-12-15, the owner's Windows PC with other builds running; before: main at `050b35b`):

| | Before | With the arena |
|---|---|---|
| Dense chunks in the window, from over the top | 5481 | 5767: +286 (the estimate was +320; the second view is 4 m beside the first) |
| Store slots | 5606; - | 5910; 6081 from an island, of the game's 7000 |
| Lights in the view, from over the top; from the floor | 16; 14 | 26; 24 (the first draft), 16 from an island |
| GPU sum, from over the top | 1.53 ms | 3.30 ms (the first draft, no dragon) |
| GPU sum, from the floor | 1.65 ms (an open view: no floor is there) | 3.96 ms (the first draft, no dragon) |

- **The lights** of the draft were over the limit of 12, as the old top was: the shaft's 13 sconces count through the stone. Now at most 12 of the tower's
  lights burn for a camera ("Light"). The lighting pass counts 12 from inside, 13 from the gallery and 15 from the trail. From the arena it counts 31, of which at most 6
  are the tower's: the view over the land takes in the lights of the village and Hollowkeep.
- **With the dragon near** the same PC took 7.1 ms from over the top and 11.5 ms beside it, with other work on the GPU. "The fight", "Cost" has the measurement with the PC less busy.
- **The GPU times are not a verdict:** the PC was busy, and the two views do not show the same things. The UHD 620 is owner check 86.
- **The plan** has about 2100 records (the discs, the horns and the parapet are strips and layers). One run of the structure bench takes 0.4 s on the owner's Windows PC, under
  its limit of 1 s; with all cores busy it can pass the limit.

## The fight

`[tower-4]`. `vortex.sim`'s `Boss.cppm` owns the rules: `StepBoss` is one tick, `BossView` is all a client draws. The server steps it in a session
and the game steps it offline, with the same functions. `fx::DragonFramesAt` gives the dragon's parts, so the picture, the hit volumes and the
mouth are one thing.

### Its states

| State | Length | What happens |
|---|---|---|
| Away | - | The ambient dragon flies its route. A living player in the gallery or on the arena calls it. |
| Arrive | 4-15 s by its distance | It comes from its place on the route to the perch. |
| Perch | until a player stands on the arena; 1 s at least | It lies on the perch. 60 s without a player near sends it back to its route (Leave). |
| Wake | 3 s | The fight starts. No damage counts in either direction. |
| Launch | 1.7 s | It rises to the lap, the other way round each time. |
| Lap | 12, 10, 8 s | **The strafe:** a strip of 14 x 4 m through a player's place, marked for 1 s. Then it burns for 2 s. |
| Approach, Cling | 1.8 s; 12, 10, 8 s | It takes the cling place nearest to 70 degrees on. **The bite:** a circle of 3.2 m round a player within 10 m of its neck, marked for 0.7 s. **The breath:** a wedge that sweeps 70 degrees in 1.5 s, marked for 1 s. A wall is cover from both fires. |
| Land | 2.3 s | It comes down in the middle. **The stomp** hurts within 7 m and pushes within 9 m. The ring shows from the start. |
| Charge | 3 s | It draws its breath. The islands' edges light up. |
| Fire | 4 s | The whole floor burns up to 2 m, from the middle out in 0.75 s. No wall is cover. An island burns 2.5, 2.2 or 1.7 s after the first foot on it. |
| Fall, Dead, Gone | 1.5 s; 30 s; 10 minutes | The win. It falls, lies, and is gone. Then the ambient dragon flies again. |
| Return | 3.3 s | The loss: it goes back to the perch, whole again. |

The lengths with 3 values are for the 3 phases: from full health, from 2/3 and from 1/3. After each lap it comes down by a list: in phase 1
cling, cling, fire; in phase 2 cling, fire; in phase 3 fire, cling.

### The fight's numbers

`BossRules` has all of them; the scripted party below tuned them.

| Number | Value |
|---|---|
| Health | 2000 for one player, and 0.75 of it more for each further member, 4 at most (`PartyScaledHealth`): 6500 for a party of 4 |
| Strafe; the burning strip | 14; 5 every 0.5 s |
| Bite | 28 |
| Breath | 6 every 0.25 s |
| Stomp | 18, and a push |
| The floor's fire | 12 every 0.33 s: a player who stays in it dies |
| The way back of the dead | 10 s |

### The rules of the top

- **A member** is a player who stood on the arena while the dragon was awake. Only a member's damage counts. The members are one party: their area spells hurt
  each other as a party's do (`friendly_fire`).
- **The loss:** nobody alive on the arena for 3 s. The dragon goes home whole, and the arena is made new.
- **A fall past the gallery** puts a member back in the gallery with the health it has. It goes as a new life, so a client makes no correction.
- **The arena is made new** after a loss at once, and after a win when nobody stands on it, at the latest before the dragon comes back. A living
  player whom the new stone buries is lifted out with the health it has; the dead wait for their respawn. The server looks again 2 times, 5 s apart,
  for what changed later (a spell's matter that expires). It waits while somebody stands on the arena, and a new fight ends it.
- **The dead** wake in the gallery after 10 s, also when the fight is over by then.
- **The seal** (`TrapKind::Seal`, a mechanism of the door set): it shuts 10 s after the wake. A player who waits within 6 m of it opens it for 5 s,
  then it stays shut for 10 s at least. It opens when the fight ends.

### Where it runs

- **The server** (`ServerBoss.cpp`, session key `boss`; it needs `generator = land`, the sandbox and `pve = 1`): the fight steps in the sim zone that holds the floor's middle
  (`FoeZone`). The first design had one sim zone for the arena. A zone of its own gives nothing here: no rule of the fight depends on its edge,
  and the zones of the players near are one zone already.
- **Damage** goes through `Server::Impl::DealDamage` as `DamageCause::Boss` (12). The dragon is `sim::kBossId` (3001) for the spells: 6 balls along its
  head, neck and body stop a projectile, and an area counts once.
- **The stomp's push** is an Impulse zone, sent 45 ticks ahead: a client predicts it. It is cancelled when the dragon dies before it lands.
- **The wire:** `BossStatus` (protocol 43), the whole view on each change, 21 to 53 bytes. A change of the health alone goes out every 6 ticks to the players
  within 150 m; one farther off gets it when it comes near. Everything a client draws follows from it and the tick.
- **Offline** (`src/BossFight.cpp`) the player is slot 1 of the same fight. The loose bodies and the ropes in the fight's box go first, then the arena's changed chunks are made new one a tick.
  A player who dies wakes in the gallery at once: offline nobody is dead for a time.

### What a player sees

The dragon in the fight's stance; a red outline of each attack on the floor that gets brighter until it hurts; the flames; white edges on the
islands that are free and a red flash on one that burns next; one light at the mouth or over the floor. The HUD has the health bar with its
2 phase marks and one line for what to do now ("THE FLOOR WILL BURN - GET ONTO AN ISLAND"). The sounds are those the game has: no roar is
recorded.

### The scripted party

`vortex_server --boss-party S` puts the bots in the gallery and lets them fight (`net::BossPilot`): up the last stair, held Fireballs at the dragon's chest,
a step out of each tell, an Updraft to an island before the fire, then a Dash or a second Updraft when the island burns. They aim without an error, so
their fight is near the shortest one a party can have. Measured 2026-12-17 with 4 bots, 5 % loss, 40 ms delay and 30 ms jitter:

| Run | Result |
|---|---|
| The first pilot, which shot over the islands and at a dragon that could not be led | 41 shots in 420 s: not won |
| It stands in the lane before the dragon's head | won after 455 s: 346 shots, 108 hits |
| Shots meet the flying dragon on its way (magic.md "Enemies stop spells") | won after 190 s: 145 shots, 2 fires, 396 hp of damage to the party, no death, equal hashes |

A player who hits half as often needs about twice as long. The breath is the only attack that hurt the bots: its sweep crosses the whole lane.

### Cost

Measured 2026-12-17 with `--boss-show` and `--dragon-unseen` in turns (p50 of 600 frames, the median of 4 runs each in a balanced order, the owner's Windows PC with builds
of other work running):

| View (`--boss-show`) | Scale | Without the dragon | With it | It costs |
|---|---|---|---|---|
| clings, 15 m from the camera | 0.6 | 2.53 ms | 3.05 ms | 0.52 ms |
| clings | 0.4 | 1.14 ms | 1.65 ms | 0.51 ms |
| draws its breath, 20 m from the camera | 0.6 | 2.66 ms | 3.52 ms | 0.86 ms |
| draws its breath | 0.4 | 1.52 ms | 1.95 ms | 0.43 ms |

- Nearly all of it is the lighting pass: the dragon's body fills a large part of the screen with surfaces that trace their rays. The particle
  pass takes 0.03 ms with the fire over the whole floor (one run with the validation layer).
- **The cheap path** is the render scale (`--scale 0.4`, or the Graphics tab). The whole picture with the dragon then costs less than the picture at 0.6
  without it. The dragon's own share falls only in the breath view. The PC was not quiet: a difference under 0.2 ms says nothing.
- The fight has one light for all its fire, its tells are particles, and the dragon is hidden past 1500 m.
- The UHD 620 is not measured: owner check 91.

## The guide

- **The hint:** while the feet are in a section's zone, the HUD shows a context prompt at the top centre in the use
  prompt's style (`DrawContextPrompt`, game-ui.md "The clean HUD"): `TOWER 4/9: RISING SPIRE [C]` and a second line
  with what to do (`Cast at the dark wall: stairs rise up it`). The key is the hotbar slot
  (1-5) that holds the spell, else `[C]` (the spell wheel); the sliding stair has no key. On the second turn the name
  only: `TRIAL 7/9: METEOR LEAP [4]`. The hint is client-only presentation (no state, no wire).
- **The map:** the summit's landmark is labelled `SUMMIT TOWER` on the map and the minimap (map.md "Landmarks").
- **Checkpoints:** none. A fall lands on the floor or the first turn's stair.
- **The log:** the game logs `Tower: stage N (SPELL)` (`, trial` on the second turn) when the feet enter a section's
  zone, and `Tower: stage N passed` when they reach a later one; `Tower: top reached` on the walkway.

## Sessions

The tower is a land structure: the server and every client stamp it from their own bake (land.md "The map in a
session"). Its only state is the sliding slabs: mechanisms of the server's door set, replicated as every building door
("The sliding stairs"). `world.session` gets the height range -48..192 m (`land.session` keeps -48..128 m: the tower
lies about 215 m outside its play area, out of its window). The world's buildHash already covers the land golden hashes,
so a client of an older build is refused at the join with the land hash's reason.

Idle regeneration (open-world.md "Idle regeneration") gives the tower back from the generator like any terrain; the
conjured steps, ledges and bridges expire on their own.

## Tests

- `LandStructures.SummitTowerIsTheSameOnTwoBakes`: the tower's records hash the same on two plans (every turn, and on
  flat ground) and equal the pinned golden; `LandStructures.GoldenHash` moves once.
- `LandStructures.TheSummitTowerStandsOnTheLandmark`: one tower on the landmark, no other site within 36 m, 9 sections
  with each start in its own zone, 6 slabs.
- `SummitTower.TheCourseClimbsTheShaft` (VortexSimTests): a simulation of flat ground with the tower stamped by the land
  stamper and its slabs built by a `sim::DoorSet`; the sections' starts in their zones, the second turn the trial, the
  last goal on the top, the six slabs live.
- `SummitTower.EveryStageIsPassedWithItsMove`: for each section the player stands at its start, casts its spell through
  `sim::CastSpell` (the server's cast pipeline) with the guide's aim or drawn stroke (or waits for the slabs), and is
  stepped by `sim::StepPlayer` between `sim::PoseMechanisms` and `sim::StepMechanisms` with a short pilot (walk to a
  point, jump when blocked) until the feet stand in the goal. It prints `Tower: section N passed`.
- `SummitTower.NoStageIsPassedWithoutItsSpell`: the same pilot with no spell (walk and jump only) reaches no spell
  section's goal.
- `SummitTower.TheSlabsDropALateWalker`: a walk that reaches the first slab as it slides in falls into the shaft.
- `SummitTower.TheSlabsSlideOnTheirCycle`: every slab is out or in on its cycle's ticks for two cycles, and every
  segment was given at least `kMechanismLeadMax` ticks ahead.
- `SummitTower.FallsHurtButNeverKill`: a fall over each step's gap, with a jump's height in, lands inside the tower and
  takes at most 25; none from sections 1 and 2.
- `SummitTower.TheArenasIslandsAreReachedByMoves`: each island from the floor with 3 spells, the next one by a jump or a Dash, the catch ledges
  and their stairs, the mana of an answer.
- `Boss.*`: the fight's timetable, its movement without a jump, each attack against a player who stands still and one who steps aside, cover, the
  2 islands a fire asks for, health and phases, the loss, the seal and the fall, the volumes. `BossSession.*`: the server's fight over a link with loss: the dead in the
  gallery, the arena made new with equal hashes, the rescue. Gate G42: the scripted party and the pictures.
- `SummitTower.TheLastStairLeadsToTheArena`: from the gallery by walking alone up the last stair onto the floor; the drums by jumps.
- `SummitTower.TheSealIsTheOnlyWayUpFromInside`: with the portal closed and only the bedrock standing, a box of 0.625 x 1.75 x 0.625 m that flies finds no way
  from the gallery to the arena or the ledges; with it open it does.
- `SummitTower.TheDragonsPlacesAreClear`: no voxel in the landing box, the sills of the cling places are bedrock and the air over them is free.
- `SummitTower.TheArenaHoldsAfterBlasts`: 75 blasts of 3 m radius on the floor, its underside, the sills, the struts, the horns and the islands: the plate and
  the islands' cores stay whole and no loose part is over 4 m3.
- `SummitTower.TrialMarginsHold`: puzzles.md's knobs, measured on the second turn (the table above).
- `Traps.TheTowerBladesSwingOnTheirCycle`, `Traps.ABladeStrikePushesAndNeverKills`, `Traps.TheBladesLeaveATimingWindow`,
  `Traps.ACrumblingBlockDropsAStandingPlayerAndComesBack`, `Traps.CrumblingBlocksCarryAWalker` (the same yard, with the
  traps' step of the server).
- Screenshots: `--camera tower-arena` (the arena from its stair), `--camera tower-gallery` (the gallery and the portal), `--camera tower` (the tower from the trail), `--camera tower-inside` (the shaft from section 2's edge:
  the stair, the sconces and the gallery) and `--camera tower-trial` (section 7 from the leap's lip).

## Stages

| ID | Stage | Acceptance |
|---|---|---|
| `[tower-1]` | The tower on the summit: the plan, the stamp, the keep-out, the height range of `world.session`, the map label. | Golden hash on two bakes; G26 and G27 pass; the screenshots; the chunk count and the frame time at the tower (m). |
| `[tower-2]` | The course and the guide: the 8 stages, the HUD hints, the log lines, the tests. | Every stage passed with its spell and none without (`SummitTower.*`); the owner climbs it in a window (check 66). |
| `[tower-2b]` | Built 2026-12-10, replaced by `[tower-2d]` the same day ([history](../history/summit-tower/floors-2026-12-10.md)). The trial lines of floors 1, 2, 3 and 5 beside the decks. | - |
| `[tower-2c]` | Folded into `[tower-2d]` (the sliding stairs) and puzzles.md's `[ascent-2]`, `[ascent-3]` (traps of `[trap-1]`, riding of `[phys-6]`). | - |
| `[tower-2d]` | Built 2026-12-10. The floorless shaft: the spiral stair, nine sections in two turns (the second the trial line), the sliding stairs on the door set, the sconces, the structure lights in a session, the tests, `--camera tower-inside` from the stair. | Every section passed with its move and none of the spells' without; the margins in puzzles.md's knobs; falls hurt, never kill (`SummitTower.*`); G26 and G27 pass; the owner's check 66. |
| `[tower-3]` | Built 2026-12-10 as `[amb-6]` (ambient.md "The dragon"). The dragon in the sky: an ambient flyer (presentation, no collider) that circles over Hollowkeep and the summit on a fixed path from the server's tick, so every client sees it in the same place. | Every client draws it at the same place (from the tick only); its cost under 0.1 ms on the UHD 620; the owner's check 67. |
| `[tower-4]` | Built 2026-12-17 ("The fight"). The dragon fight on the top: the server's boss (health, attacks, phases) that flies its lap, clings to the 4 places of the rim and lands in the middle for the charged attack; the rules of the top, the roof seal, the reset in place; offline the same functions; the pictures, the bar and the sounds. | A bot party of 4 kills it in a scripted run with loss and delay, with hashes equal (G42); it never leaves the top's air box; the owner's check 91. |
| `[tower-5]` | Designed 2026-12-15, built 2026-12-16 ("The arena on the top"): the round crown, the gallery, the perch, the 4 cling places, the 8 islands, the 2 catch ledges, the last stair. The seal's pocket, `--camera tower-arena`. No boss, no zone, no wire change. | `SummitTower.*`: the 9 sections still pass with their moves and none of the spells' without; the floor is reached by the last stair only; it holds its load after blasts; the landing box is clear; G26 and G33 pass; the owner's check 86. |

## Open questions (with the answer we took)

1. **The height:** about 32 m (above "The size"), not 60-100 m. A taller tower is a later change of the plan's
   constants, if the owner wants more stages.
2. **Ropes and climbing ([mech-5]):** not a stage. A climbing rope is the server's mechanism and the tower has no state;
   a later stage can hang ropes from the decks as the castle does.
3. **Checkpoints:** none; the floor or the first turn's stair catches a fall, and the stair from the door leads back.
4. **Can a player skip a section with another spell?** Yes in places (a Meteor Leap over the bridge's gap, a Dash over
   the sliding slabs). The guide teaches; it does not forbid.
5. **Who may use the tower in a fight?** Anyone. The top has rules of its own while the dragon is awake ("The fight").
6. **The dragon's path:** `[tower-3]` decides it; a fixed loop from the tick keeps it out of the replicated state.
7. **The arena's shape** (`[tower-5]`): B, the round crown of 44 m. The owner chose it on the pictures (2026-12-16).
8. **A fall in the fight:** the catch ledge takes most falls. A fall past it brings the player back to the gallery: not a death and not a climb of the whole course.
9. **`[ascent-3]`'s third turn** lifts the walkway by about 7 m. The gallery and the arena follow it (their heights count from the walkway): the
   horns then stand near 162 m, 30 m under the ceiling. It still fits.
10. **The perch's side:** over the door, so a player who arrives sees the tail. The other choice is the back, with the stair at the front.
11. **Does an island that is stood on burn?** Yes, after 2.5 s. Without it one Updraft answers the whole attack, and the owner asks for jumps, spells
    and dashes. The time is 2.5 s, 2.2 s and 1.7 s by phase.
12. **A climb outside the tower** passes the seal with Rising Spire stairs. It passes the whole course today too. Our answer: the fight takes any player who
    stands on the arena, however it came there. The climb costs more time than the stair, and nobody loses by it.
