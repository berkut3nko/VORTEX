# Summit tower: the movement course of the starter guide, and the dragon later

[[../../../00 Docs Map|Docs map]] · [[../README|engine docs index]] · [[../ROADMAP|roadmap]] · [[land|land]] · [[magic|magic]] · [[map|map]] · [[game-ui|game UI]] · [[open-world|open world]]

| | |
|---|---|
| Status | `[tower-1]` and `[tower-2]` built (2026-12-09), `[tower-2b]` (the trial lines) built (2026-12-10) and replaced the same day by `[tower-2d]`: the floorless shaft with a spiral stair, nine sections and two sliding stairs; headless only, the owner's windowed check 66 not run yet. `[tower-3]` (the dragon in the sky) is built as ambient.md's `[amb-6]`. `[tower-5]` (the arena on the top) is designed and drafted (2026-12-15) and waits for the owner's approval; `[tower-4]` (the dragon fight) is planned on it. |
| Decided | The owner, 2026-12-15: "prepare top of Summit tower for boss fight location" (`[tower-5]`). The owner, 2026-12-10, after a play on the live build: "Summit tower is bad, make it floorless, maybe like big spiral stairs with broken segments, moveable elements as traps" (`[tower-2d]`). The owner, 2026-12-09: "Plan in summit make big tower with parkur platform inside, it will be as part of starter guide to study how use magic for moving around, later to finish demo we implement dragon fight on top of tower, dragon will as part of embient which flight around hollow keep in sky". Our answers to the open questions (below) were taken with the stage. |
| Next | The owner's approval of `[tower-5]`'s shape, then its part 2; the owner's check 66. |
| History | [floors-2026-12-10.md](../history/summit-tower/floors-2026-12-10.md) (the five decks and the trial lines) |
| Open | "Open questions" 1-10, each with the answer we took. |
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
shaft's floor, a crenellated parapet 1.5 m over it and 4 corner turrets 4 m over it (about 32 m over the floor, about
39 m over the foundation's lowest point). From the summit at 110 m its top stands near 142 m, the highest thing on the
island.

## The tower

All records are the wayside structures' `Box` records (land.md "Wayside structures": a plan of the fort's records in
the site's frame, turned in quarter turns, stamped per chunk by the land generator after the plants). A session's server
and clients plan the same tower from the same bake, as every other structure. Its six sliding slabs are mechanisms
("The sliding stairs"), and so are its three blades and eight crumbling blocks ("The blades and the crumbling corners").

- **Walls:** 2 m thick from 1.5 m under the footprint's lowest ground up to the parapet: 0.5 m of granite on each
  face round a 1 m core of bedrock (indestructible). Granite resists the basic blast (hardness 7.5 against power 6), and
  a spell that bores the face stops at the bedrock. So no one carves a shortcut through a wall.
- **No floors** (the owner, 2026-12-10: "make it floorless, maybe like big spiral stairs with broken segments"): one
  shaft of 20 x 20 m from the floor to the sky. The floor is a granite slab on a bedrock plinth down to the foundation.
- **The spiral stair:** 3 m wide along the inner walls, two turns from the floor to the walkway, the door's wall last in
  each turn. Its flights are steps of 0.5 m by 0.25 m (under the 0.35 m step height), each a granite block 1 m deep
  under its top; its landings are 1 m thick (0.25 m of granite on top and under, 0.5 m of bedrock between). Each break
  in it is a section of the course.
- **Air:** the shaft's air box clears the ground inside the walls from the floor to the sky (the summit's dome is 1-3 m
  higher than the door's ground in the middle; the rule "terrain never comes up" holds).
- **Door:** 3 m wide and 3.5 m high in the front wall, with granite quoins, and a granite step down to the trail.
- **Light:** the open top (14 x 14 m of sky over the shaft), arrow slits 0.375 m wide and 2 m high at five heights in
  each wall (too narrow for a player), and 13 sconces: an iron bracket with a burning torch (the `torch` material, which
  glows) on the wall beside each section's start and one high on each wall, each with a light of radius 12 m
  (`FortPlan::lights`). The offline game and the session client both make the lights (game `src/LandLights.h`); before
  2026-12-10 a session client made no structure lights, and the tower was black inside.
- **Top:** the walkway on the walls' top: the stair's width round the shaft (open over the last climb), the walls' 2 m
  and a parapet 1.5 m high and 0.75 m thick with 4 corner turrets of 3 x 3 m.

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

### The shape

| | A: the keep's top, the shaft closed | B: a round crown over the keep (recommended) | C: a broken ring with bridges |
|---|---|---|---|
| Floor | a square of 22.5 m inside the parapet | a circle of 44 m | a ring of 9-19 m radius in 4 parts, 4 bridges of 3 m |
| Area | about 490 m2 | 1520 m2 | about 750 m2 |
| Beside a dragon of 12 m in the middle | 5 m | 16 m: two Dashes of 8 m | nothing: the middle is open |
| Landing | the body fits, the wings and the tail lie on the parapet | a free circle of 24 m, the wings spread over the cover | none on the floor, only a perch |
| Cover from fire | 2-3 pillars, or no room to run | 8 pillars, 4 horns | the parts' edges only |
| Light in the shaft | none from the top | an open gallery under the crown, a barred eye | as today |
| A miss | hard to fall | the rim's 4 breaches | at each step; 4 players and a dragon's push: most of the fight is the way back up |
| From the valley | the same square keep | a cup on a stem with 4 horns: wider than the keep by 10 m on each side | a thin, torn edge |
| Chunks over today's (e) | +50 | +320 | +200 |

**B** is the only shape with room for a landing, a run round the dragon and cover at the same time. It takes the open
view of C through its gallery. It costs the most chunks, under 5 % of the game's 7000.

### The parts

- **The gallery** (28.125 to 32.625 m, 4.5 m clear): today's walkway stays the end of section 9, and the sections do not
  change. The parapet and the turrets over it become piers with bedrock cores: 3 x 3 m at the corners, 2 of 1.5 x 2 m on
  each side. A sill of 1.25 m (a jump is 1.08 m) runs between them, so nobody walks out by mistake. The 3 openings on each side are 5 m
  wide and 3.25 m high over the sill.
- **The crown** (the floor at 34.125 m): a disc of radius 22 m. Its edge is 1 m thick and its middle (radius 18 m)
  1.5 m: 0.25 m of granite on each face round a plate of bedrock. 8 sloped struts (1.5 m wide) carry the edge from the walls, 2 on
  each side, with the openings of the gallery free between them.
- **The horns:** 4 horns of granite round bedrock grow from the keep's corners at 25 m, hold the crown at radius 21 m
  and rise 11 m over the floor. They lean in over the rim, so the top reads as a claw. One is broken at 5.5 m. Their tops stand
  near 155 m in the world.
- **The floor, from the middle out:** the **eye** (radius 3 m), bars of bedrock 0.25 m wide and 0.25 m apart over the shaft; the
  **landing floor** (radius 12 m, a dark ring marks it) with nothing over 0 m on it; the **cover ring** (12-19 m); the
  **rim walk** (19-21.25 m); the parapet.
- **The parapet:** 1.25 m with merlons of 2 m, broken to 0.375 m at 4 breaches of about 4 m (67 degrees from the
  front and the back).

### The dragon's places

- **The perch:** a block of 9 x 8 m over the tower's door, 4 m over the floor, 1.5 m past the rim. The dragon lies on it, its head
  over the floor and its tail down the front of the tower: a player at the door looks up at the tail. Outside a fight it
  can face the valley.
- **The landing:** the landing floor's middle. Its box is the cylinder of radius 12 m from the floor up to the ceiling
  (`SummitTowerCourse::arena`, `clear`). The spread wings (15.5 m from the middle) pass over the pillars (at most 6 m): the shoulders of a
  standing dragon are near 4 m, so it lands with its wings raised.
- **The passes:** the horns' tips stand 37 m under the 192 m ceiling. A pass over the floor flies at 12-25 m over it
  (156-169 m in the world), with 23 m or more over it. Round the top the air is free to 60 m from the middle: the summit falls away, and
  no structure stands there.
- **The ambient route** keeps about 50 m from the tower's middle, so a wing tip passes about 12 m from the rim. It does not
  change. `[tower-4]` takes the dragon out of the route for the fight.

### Cover, damage and falls

| Part | Breaks | Stays |
|---|---|---|
| 8 pillars at radius 16 m, 3.25-5.5 m high (6 m with the broken top) | the shaft (dark ashlar, hardness 3: any blast) | a stump of 2 x 2 x 2.25 m on a bedrock core: higher than a player |
| The parapet, the pillars' fallen drums | granite 7.5 (strong spells only), ashlar | - |
| The floor | the top 0.25 m of granite: under the step height of 0.35 m, so a hole never traps a foot | the bedrock plate |
| The 4 horns, the piers, the struts, the perch, the last stair | the granite skin of 0.25 m | their bedrock cores |

- **The floor cannot fall.** Bedrock is an anchor in shred.md's Part 4b: it never fails and always supports. The plate, the
  piers, the horns and the struts are one connected piece of it. The granite skins (shear 80 000 kg/m2) hang on it over 0.25 m:
  a load of 675 kg/m2 against a tension of 25 000. A pillar of ashlar holds a column of 41 m, so one of 5 m holds until a shot cuts it, and then
  the cut part falls as rubble with its lifetime.
- **Fire comes from over the cover.** From a dragon on the perch (its mouth about 9 m over the floor) a pillar of 4 m at radius 16 m gives a
  shadow of 3 m or more behind it. A stump gives about 1 m: the player must stand close. So cover gets worse as the fight goes on, and
  never ends.
- **A fall over the edge** goes 34 m to the summit's ground. It costs at most 25 (`FightRules::fallMaxDamage`) and never kills from full health.
  The way back is the door and the whole course, so in a fight a fall is a knock-out: `[tower-4]` brings a player of the
  fight whose feet pass under the gallery's floor back to the gallery, as it does with the dead. Without a fight the rule of today
  stays.

### The way in

1. Section 9 ends on the gallery's east side, as today (`Tower: top reached`).
2. The party **gathers in the gallery**: about 280 m2 of floor, 4 torches, a view over the valley on all sides.
3. **The last stair** starts in the middle of the back wall, opposite the door. Its portal (an opening of 2.5 x 2.5 m) is the place
   of `[ascent-1]`'s roof seal: a `Seal` slides 2.5 m down, into a stone pocket under the walkway. The stair is closed in
   stone with a bedrock core, so no spell opens a way round the seal. Until `[ascent-1]` it is open.
4. 24 steps of 0.25 m go out under the crown and come up through a well at the back rim (19.5 m from the middle),
   under an arch of 3.5 m. A kerb of 1 m goes round the well. The perch is opposite, 39 m away: a player sees the dragon first.
5. **The dead come back in the gallery** beside the portal (`TowerArena::gather`), 4 m from the stair. Our answer for
   `[tower-4]`: after 10 s, and the seal lets players of the fight up again; the party loses when nobody is on the floor. The gallery
   is under bedrock, so the dragon does not reach it.

No other way leads up: a Lift ends under the crown, the eye's bars are too narrow, and the rim is 10 m out from the
gallery's sill and 6 m up. `SummitTower.*` tests that in part 2.

### Light

- **By day** the shaft gets light through the gallery's 12 openings (about 185 m2 past the stair, against the 196 m2 of the open top) and
  through the eye (28 m2, half of it bars). It comes from the side, so the lower turn gets less of it than today.
- **By night** nothing changes for the shaft's 13 sconces. The gallery gets 4 more.
- **The arena** has 6 fire bowls (radius 14 m): 2 at the perch, 2 at the arch, 2 at the sides.
- **Measured on the draft** (`--camera tower-inside`, the screen mean of the `Exposure:` line): at night 0.127, the same as before the
  arena and inside gate G33's range of 0.11-0.25; at noon 0.174 against 0.219 before. The sun still draws a patch on
  the wall through the gallery.

### The reset and the fight's zone

- **The box of the fight:** 16 x 16 chunk columns (64 x 64 m) round the middle, from the gallery's floor to the ceiling. The crown and the perch
  (radius 23.5 m) lie in it with 8 m to spare. `[tower-4]` makes it one sim zone, as the castle event's, with the 3-chunk
  flood margin round it: 22 x 22 columns.
- **After a fight** the server makes the box's edited chunks again from the generator, whole in a tick, as the castle does in place
  (`Server::Impl::MakeChunkPristine`). The tower has no state of its own there, so the pillars, the parapet and the floor are back.
- **Without a fight** idle regeneration does it: 120 s after the last player went more than about 128 m away.

### Cost

Measured on the draft (2026-12-15, the owner's Windows PC with other builds running; before: main at `050b35b`):

| | Before | With the arena |
|---|---|---|
| Dense chunks in the window, from over the top | 5481 | 5703: +222 (the estimate was +320) |
| Store slots | 5606 | 5828 of the game's 7000 |
| Lights in the view, from over the top; from the floor | 16; 14 | 26; 24 |
| GPU sum, from over the top | 1.53 ms | 3.30 ms |
| GPU sum, from the floor | 1.65 ms (an open view: no floor is there) | 3.96 ms |

- **The lights are over the limit of 12.** The old top was over it too: the shaft's 13 sconces count through the stone. Part 2 makes the game
  show the arena's 6 bowls only to a camera over the crown and the shaft's and the gallery's lights only to one under
  it (game `src/LandLights.h`, presentation only). From the floor that leaves about 8 (e).
- **The GPU times are not a verdict:** the PC was busy, and the two views do not show the same things. Part 2 measures again on a quiet PC
  after the lights' change. The UHD 620 is owner check 86.
- **The plan** has about 1600 records (the discs and the parapet are strips). The stamp of the chunks costs nothing that the window's fill shows.

### What part 2 adds

The seal's pocket, the lights' change, the tests, the final golden hashes, the bench's seams (185 reports on the draft: strips of discs whose cores
touch, and the well's air), the bench's baseline, gate G33's arena picture if its range needs it, and owner check 86.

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
- `SummitTower.TrialMarginsHold`: puzzles.md's knobs, measured on the second turn (the table above).
- `Traps.TheTowerBladesSwingOnTheirCycle`, `Traps.ABladeStrikePushesAndNeverKills`, `Traps.TheBladesLeaveATimingWindow`,
  `Traps.ACrumblingBlockDropsAStandingPlayerAndComesBack`, `Traps.CrumblingBlocksCarryAWalker` (the same yard, with the
  traps' step of the server).
- Screenshots: `--camera tower` (the tower from the trail), `--camera tower-inside` (the shaft from section 2's edge:
  the stair, the sconces and the open top) and `--camera tower-trial` (section 7 from the leap's lip).

## Stages

| ID | Stage | Acceptance |
|---|---|---|
| `[tower-1]` | The tower on the summit: the plan, the stamp, the keep-out, the height range of `world.session`, the map label. | Golden hash on two bakes; G26 and G27 pass; the screenshots; the chunk count and the frame time at the tower (m). |
| `[tower-2]` | The course and the guide: the 8 stages, the HUD hints, the log lines, the tests. | Every stage passed with its spell and none without (`SummitTower.*`); the owner climbs it in a window (check 66). |
| `[tower-2b]` | Built 2026-12-10, replaced by `[tower-2d]` the same day ([history](../history/summit-tower/floors-2026-12-10.md)). The trial lines of floors 1, 2, 3 and 5 beside the decks. | - |
| `[tower-2c]` | Folded into `[tower-2d]` (the sliding stairs) and puzzles.md's `[ascent-2]`, `[ascent-3]` (traps of `[trap-1]`, riding of `[phys-6]`). | - |
| `[tower-2d]` | Built 2026-12-10. The floorless shaft: the spiral stair, nine sections in two turns (the second the trial line), the sliding stairs on the door set, the sconces, the structure lights in a session, the tests, `--camera tower-inside` from the stair. | Every section passed with its move and none of the spells' without; the margins in puzzles.md's knobs; falls hurt, never kill (`SummitTower.*`); G26 and G27 pass; the owner's check 66. |
| `[tower-3]` | Built 2026-12-10 as `[amb-6]` (ambient.md "The dragon"). The dragon in the sky: an ambient flyer (presentation, no collider) that circles over Hollowkeep and the summit on a fixed path from the server's tick, so every client sees it in the same place. | Every client draws it at the same place (from the tick only); its cost under 0.1 ms on the UHD 620; the owner's check 67. |
| `[tower-4]` | Planned. The dragon fight on the top: the server's boss (health, attacks, phases) that lands on the top platform; the tower's top as an event area (event-areas.md) with its own rules and a reset. Needs `[tower-5]`. | A bot party of 4 kills it in a scripted run with hashes equal; it never leaves the top's air box; the owner's check. |
| `[tower-5]` | Designed and drafted 2026-12-15 ("The arena on the top"): the round crown, the gallery, the perch, the cover, the last stair. Part 2 (after the owner approves the shape): the tests, the seal's pocket, the golden hashes, `--camera tower-arena`. No boss, no zone, no wire change. | `SummitTower.*`: the 9 sections still pass with their moves and none of the spells' without; the floor is reached by the last stair only; it holds its load after blasts; the landing box is clear; G26 and G33 pass; the owner's check 86. |

## Open questions (with the answer we took)

1. **The height:** about 32 m (above "The size"), not 60-100 m. A taller tower is a later change of the plan's
   constants, if the owner wants more stages.
2. **Ropes and climbing ([mech-5]):** not a stage. A climbing rope is the server's mechanism and the tower has no state;
   a later stage can hang ropes from the decks as the castle does.
3. **Checkpoints:** none; the floor or the first turn's stair catches a fall, and the stair from the door leads back.
4. **Can a player skip a section with another spell?** Yes in places (a Meteor Leap over the bridge's gap, a Dash over
   the sliding slabs). The guide teaches; it does not forbid.
5. **Who may use the tower in a fight?** Anyone: the tower has no rules of its own until `[tower-4]` makes its top an
   event area.
6. **The dragon's path:** `[tower-3]` decides it; a fixed loop from the tick keeps it out of the replicated state.
7. **The arena's shape** (`[tower-5]`): B, the round crown of 44 m. The owner decides on the pictures.
8. **A fall in the fight:** a knock-out that brings the player back to the gallery, not a death and not a climb of the whole course.
   `[tower-4]` builds it.
9. **`[ascent-3]`'s third turn** lifts the walkway by about 7 m. The gallery and the arena follow it (their heights count from the walkway): the
   horns then stand near 162 m, 30 m under the ceiling. It still fits.
10. **The perch's side:** over the door, so a player who arrives sees the tail. The other choice is the back, with the stair at the front.
