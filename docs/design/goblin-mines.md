# The goblin mines: the starter cave as a mine with huge halls

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[land|land]] · [[structures|structures]] · [[characters|characters]] · [[enemies|enemies]] · [[traps|traps]] · [[exposure|exposure]] · [[perf|perf]]

| | |
|---|---|
| Status | `[mine-1]` built 2026-12-15, `[mine-2]` built 2026-12-16 ("`[mine-1]` as built", "`[mine-2]` as built"), `[mine-5]` built 2026-12-17 ("The maze"). `[mine-3]` and `[mine-4]` designed. |
| Decided | - The owner, 2026-12-15: "plan step of reworking goblins cave to mines with huge rooms, scaffolding, miners staff, good visual style of location"; the same day: "goblins cave have weak gamedesign of location, corridor small rooms, no note that this was mines, no story of location".<br>- Us (this design): "miners staff" is both things: the miners' gear (picks, carts, rails, lamps) and goblins dressed as miners.<br>- Us: the mines replace the goblin dungeon at the same cave mouth. The kind `LandStructureKind::GoblinDungeon` keeps its value and its place in the planner.<br>- The owner, 2026-12-17: "pazzles in world structures(maybe maze under goblins cave)". Us: the "maybe" is a yes ("The maze"). |
| Next | `[mine-3]` |
| Open | "Open questions" 1-8, each with a recommended answer. |
| History | [history/mines/mine-5-2026-12-17.md](../history/mines/mine-5-2026-12-17.md) |
| Marks | **(m)** measured, **(c)** computed, **(e)** estimate. Code read at engine `024c091`. |

Related: [land.md](land.md) "The goblin dungeon (`[land-7c]`)" (what stands today), [structures.md](structures.md)
(`[site-4]`, the mines elsewhere on the island, which use this stage's parts), [characters.md](characters.md) "Goblins",
[enemies.md](enemies.md) (the chief), [traps.md](traps.md) (`Drop`, `Blade`), [exposure.md](exposure.md) (the light
floor, `[eye-3]`), [perf.md](perf.md) "Point lights".

## Decision in brief

1. **The place tells its story without a text box.** The player sees a mine from the trail, learns why it closed on
   the way down, and meets the reason at the bottom. Short notes are there for those who want more ("The story").
2. **A hub with loops in place of a corridor with rooms.** One huge hall is the heart. Every other place opens on it,
   and there are 3 ways down ("The level design").
3. **Three huge halls on three levels.** Today the largest room is 11 x 10 x 5 m. The new first hall is 30 x 24 x 18 m.
4. **Scaffolding is the way and the toy.** The safe path down is a ramp of rock. The timber scaffold is the second
   way: it gives height, it burns, and it falls when its posts are cut. No fight or exit needs the scaffold.
5. **One look.** Dark rock, warm lamplight in pools, cold crystal veins in the far dark, and straight timber lines. Each
   hall has one landmark that the player sees from its entrance.
6. **The same machinery.** Every part is a record of the Builder, so the server and every client plan the same mine
   and nothing travels. Only the goblins' new work needs new rules.
7. **The light budget is fixed first.** At most 12 shadowed lights reach the screen from any place in the mine. The
   other glow comes from emissive voxels.

## The story

**Lowbell Mine** (working name; open question 7). It is told in 4 layers, the oldest at the bottom. It uses what the
villagers say today: Wick the miner sits in Hollowkeep's jail, the smith's grandmother made the castle's spears, the
smith says that the goblins "melt nothing", and a villager hears drums under the hill at night.

1. **The working mine.** The village dug iron here for Hollowkeep's gates and spears. A bell in the great hall rang the
   shifts. The village could hear it under the hill, and the mine got its name from it.
2. **The last shift.** The miners followed a vein of crystal down and struck **keel stone**, the stone that nothing
   can cut (setting.md 2). The crystal began to hum. The Ledgerwards came, closed the low drift with a sealed wall,
   and cut their tally in it. The crew left in one day: the bread is still on the bunks' table.
3. **The goblins.** They found the tools and the helmets, and they copy what they think miners do. They dig where there
   is no ore. They push a cart in a circle. They melt nothing, because they never learnt how. The villager's drums are
   their picks.
4. **The chief.** It heard the hum, broke the seal and sits in front of the crystal. Its crown is the foreman's helmet,
   beaten flat. It thinks that the mine belongs to the one who wears it.

**The question that pulls the player down:** what did the miners find, and why did they run? The answer stands in the
last hall: a floor of keel stone with the Ledger's lines in it, under the crystal.

### How the place tells it

| Where | What the player sees | What it says |
|---|---|---|
| The trail, from 80 m | a timber headframe over the mouth, a spoil heap, a cart track that comes out of the hill | this is a mine |
| The yard | a name board over the mouth, a tipped ore cart, a fallen tool shed, the goblins' palisade built from pit props | it was closed, and somebody else lives here now |
| The shift hall | pegs for 20 helmets, 14 of them empty; a shift board; a toll desk with a ledger | the crew was 20; the goblins wear the helmets |
| The bunks | a set table, boots under the beds, one bed with a goblin's nest on it | they left in one day |
| The Great Dig | the shift bell, clean old cuts beside wild goblin holes | miners dug with skill, goblins do not |
| The smelter | cold furnaces, a goblin cookfire in the mouth of one | they melt nothing |
| The low drift | the broken wall with half a Ledgerwards tally, the miners' chalk arrows that point **out** | do not go in |
| The Mother Lode | the crystal, the keel floor, the foreman's desk turned to a throne | the answer |

**Notes.** 6 readable things: the name board, the shift board, the ledger on the toll desk, a letter on the bunks' table,
the furnace chalk, the sealed wall's tally. Each has at most 3 lines. They use the dialogue box and `core::ParseDialogue`
with files in `assets/dialogue/`, as villagers do: local on the client, nothing on the wire. A note is a place with a
prompt and no figure.

**The village points at it.** New lines for the smith (the mine that fed the forge), the innkeeper (the bell), the
villager (the drums are picks) and Wick (his crew was the last shift, and he knows the back stair). Their old lines
stay true.

## The level design

**What is weak today:** 6 boxes on one floor, joined by tunnels 2.5 m wide; one way in and the same way out; the next
room is always visible through the last door; nothing says what the place is for.

**Rules for the new plan:**
1. **No corridor longer than 8 m** after the adit, and no room smaller than 7 x 7 m. A place opens on the hall with a
   mouth at least 4 m wide.
2. **See it, then reach it.** From the ledge the player sees the bell, the scaffold, the smelter's chimney and the glow
   of the low drift. Each is a place that they can reach.
3. **Always 2 ways.** Every fight place has 2 entrances or more, so a player is never pinned in a door and goblins can
   come round.
4. **Tight, wide, tight, wide.** The adit is close, the Dig opens, the drift closes, the Lode opens.
5. **A loop home.** The last hall leads back to the first ledge in 20 s.
6. **Each place has 1 new idea**, and the boss uses the ideas that came before.

| Beat | Place | The feeling | The new idea |
|---|---|---|---|
| 1 | The yard | "this is a mine" | 2 lookouts on the headframe; the first fight in the open |
| 2 | The adit and the shift hall | close, quiet, work sounds ahead | the helmets: goblins dressed as miners |
| 3 | The ledge | the big view | choose: ramp, scaffold or the bucket's rope side |
| 4 | The Great Dig | a fight on 3 heights | burn or cut the scaffold; ring or drop the bell |
| 5 | The gallery and the smelter | 2 side places, any order | crumbling floors; slag and ice |
| 6 | The low drift | the warning | the swinging log, the broken seal |
| 7 | The Mother Lode | the answer and the chief | pillars stop the charge; the scaffold falls on the chief |
| 8 | The back stair | relief | out on the ledge, the hall below is empty |

**The bell** is the mine's own toy. Any blast or projectile that meets it rings it: every idle goblin within 40 m turns
to the Great Dig and walks there. The player uses it to draw goblins off the smelter, or wakes the hall by accident. Cut its
beam and it falls: a `Drop` with damage under it.

**Secrets:** a crawl way behind the store's timber to the smelter's chimney; a ledge with the foreman's chest over the
gallery, reached by a spell jump only.

## What stands today, and the space there is

- The dungeon has 6 rooms on one floor at 30.8 m, 3 to 5 m high, with box walls and 14 torches. The rooms lie from 4.5 m
  before the chamber's middle to 31.5 m behind it.
- The chamber's middle is at (-140, 77) m. The mine goes on to the west, into the mountain.
- The ground is 52.9 m over the chamber and 56.5 m 12 m further in (m, `vortex_land --bench goblin-dungeon --column`).
  It climbs to about 70 m at 60 m in (e, from the baked height picture). So there are 22 m of rock and air over the
  floor at the chamber, and about 39 m at 60 m.
- The castle's road crosses the hill over the chamber (m, the starter picture). Rule: every hall keeps 8 m of rock over
  its roof, so a blast inside never opens the road. `[mine-1]` measures this at every column of the site.

## The plan

The frame is the dungeon's: `u` goes into the hill, `v` across, the middle is the cave's chamber. F is today's floor
(30.8 m). Sizes are the targets of `[mine-1]`; the bench can move them by 1 or 2 m.

| Place | u, v (m) | Size (m) | Floor | What stands there |
|---|---|---|---|---|
| **The yard** | outside the cave's mouth | 20 x 16 | the ground | The headframe, the spoil heap, the name board, the tipped cart, the shed, the palisade of pit props with totems. |
| **The adit** | the cave's tunnel, 26 m | 4.4 wide | to F | Timber sets every 2.5 m, the cart track, a lamp at every third set (none in the last 2.5 m). |
| **The shift hall** | -5..9, -6..6 | 14 x 12 x 6 | F | The toll desk with its ledger, pegs with helmets, the shift board, the track's turntable. Its far side is open 8 m wide to the ledge. |
| **The bunks and the store** | at both sides of the shift hall, mouths of 4 m | 9 x 8 x 4 each | F | Bunk beds of 2 levels and the set table; lamp oil, rope and timber stacks. |
| **The Great Dig** (hall 1) | 12..42, -12..12 | 30 x 24 x 18 | F - 8, roof F + 10 | The landmark: the shift bell on a beam across the hall, over a timber crane with an ore bucket. A ledge 3 m deep at F on the entrance side, a rock ramp round the south wall, the scaffold on the north wall. |
| **The pillar gallery** | 20..38, 12..26, 3 mouths on the Dig | 18 x 14 x 5 | F - 8 | Room and pillar: 6 pillars of left rock, ore faces, low light. It is the close-quarters fight. |
| **The smelter** (hall 2) | 20..36, -32..-16, 2 mouths on the Dig | 16 x 16 x 9 | F - 8 | The landmark: 2 cold brick furnaces of 5 m. Moulds, a coal heap, a goblin cookfire in one mouth, and one channel where slag still glows. |
| **The low drift** | 42..52 | 4 x 3.5, 10 long | F - 8 to F - 12 | A ramp of 1 in 2.5 to the boss, through the broken seal. Today's swinging log moves here. It is the one passage over 8 m. |
| **The Mother Lode** (hall 3) | 52..78, -11..11 | 26 x 22 x 14 | F - 12, roof F + 2 | The landmark: one crystal vein across the back wall and the roof, over a floor of keel stone (`bedrock`) with inlaid lines. The throne is the foreman's desk on a heap of hoarded iron and gold. Open floor for the slam and the charge. |
| **The way out** | 52..14, behind the south wall | 2 x 2.75 | F - 12 to F | A back stair from the boss to the Great Dig's ledge, shut by a plank wall that opens from the boss's side by any blast. |

- **Huge rooms read as huge.** The player enters each hall above its floor or through a low tunnel, never at its middle.
  Something of known size (a cart, a goblin, a ladder) stands at the far wall.
- **Rough rock, straight timber.** A `Cell` today leaves flat walls. The new record rule **`Cavern`** carves a box whose
  walls, roof and corners step in and out by 0 to 1 m. The steps come from an integer hash on lattices of 2 m and 0.5 m: no float
  decides a voxel. Floors stay flat where the plan needs a walk.
- **Reach.** The plan names every hall, both ends of each ramp and the way out as `walkTargets`. The bench also walks
  the chief's capsule (1.65 x 0.53 m) over the whole Mother Lode and down the low drift.

## The kit: timber and gear

Small Builder helpers, each with one test on the bench. `[site-4]` uses the same helpers for the other mines.

| Helper | Shape | Where |
|---|---|---|
| `TimberSet` | 2 posts, a cap, 2 braces, lagging planks over the cap | adit, drifts, gallery |
| `Scaffold` | bays of 2.5 x 2 m, levels of 2.5 m, posts of 0.25 m, plank decks of 0.125 m, rails, cross braces, ramps of 1 in 2 between levels | Great Dig (4 levels, 5 bays), Mother Lode (2 levels on one side) |
| `TrackRun` | 2 iron rails of 0.125 m on sleepers, straight runs and quarter turns, a buffer at the end | adit to the smelter |
| `OreCart` | a plank box with an iron rim, 1.25 x 0.875 x 1 m, empty, with ore, with gold, or on its side | on the tracks |
| `Crane` | a mast, a jib, a winch drum, a rope, a bucket | Great Dig |
| `OreVein` | a band along a wall from the hash: gold, iron or crystal voxels, at most 12 % of the face | every working face |
| `Gear` | pick, shovel, sledge, helmet on a peg, lamp, coil of rope, bucket, crate | racks and work places |
| `Headframe` | 4 raking legs, a cross beam, a wheel of planks, 8 m high | the yard |
| `Bell` | an iron bell of 1.5 m on a beam with 2 straps | Great Dig |
| `NoteBoard` | a plank board or a desk with a pale sheet, and the place of its prompt | 6 places |
| `Furnace` | a brick stack of 3 x 3 x 5 m with an ember mouth and a slag channel | smelter |

- **Materials.** Only ids that exist: `wood`, `planks`, `iron`, `gold`, `crystal`, `brick`, `slag`, `stone`,
  `stoneDark`, `granite`, `tuff`, `torch`. No change of the material table.
- **The scaffold is structure.** Its posts stand on rock, and its decks rest on the posts. The decks carry a
  bay whose posts are cut; a bay cut off at its decks falls alone ("`[mine-1]` as built"). Fire runs along it and burns out (`[spread-S2]`'s cap). `[mine-1]` proves with a test that a
  fresh scaffold has no overloaded part, so a first touch does not drop it.
- **It comes back.** Idle regeneration rebuilds the mine as it does every structure.

## The visual style

| Rule | Value |
|---|---|
| Base | `stoneDark` and `tuff` in bands of 1 to 2 m that follow the hash, so a wall shows its layers. Floors are lighter than walls, so the walk is readable. |
| Warm | Lamps on timber: colour of today's torch, radius 7 m, 2.25 m over the floor. Pools of light with dark between them, a pool at every turn, ramp foot and door. |
| Cold | Crystal veins, emissive only. They mark the way to the Mother Lode: one small vein at each choice of way, on the correct side. |
| Hot | The smelter: one cookfire and the slag channel. One large light, not many. |
| Lines | Timber is the only straight line. It points at the next room. |
| Air | Dust and thin mist in the Great Dig with the fog that exists ([fog.md](fog.md)), presentation only, off on the cheap path. |
| Sound | Hammer strokes, a creak of timber, a drip; they need new samples, so they are `[mine-4]`. |

**Lights.** The plan has at most 30 lights (14 today). The renderer keeps the nearest 32 and drops those outside the
view (perf.md). The rule for the plan: from every `walkTarget`, at most 12 light spheres can meet the view. A core test
counts them over 16 directions. On the UHD 620 the dungeon's 12 lights cost about 3.5 ms (m, 2026-12-01), so the target
is no increase over that.

**Pictures that decide.** 6 fixed cameras: `mine-yard`, `mine-adit`, `mine-dig` (from the ledge), `mine-scaffold` (from the top
deck down), `mine-smelter`, `mine-lode`. The owner looks at them before the goblins' stage starts.

## The goblins as miners

- **Looks.** 3 variants of the goblin figure from its parts: a digger (helmet with a lamp, pick), a hauler (a basket on
  the back), a cook (apron, ladle). The chief's crown becomes the foreman's helmet, beaten flat. The variant comes from the id, so
  the wire does not change. The pick takes the club's place with the same reach and damage.
- **Work.** A goblin that is `Idle` at a work place plays a work clip (dig, push, hammer) and faces its rock. The cart goblin pushes its cart round the turntable. This is
  presentation on the client: the plan gives each home a work kind and a direction.
- **Places.** Homes come from the plan and not from `walkTargets`. `kMaxGoblins` goes from 12 to 18: 2 yard,
  1 shift hall, 2 bunks, 5 Great Dig (2 on the scaffold), 2 gallery, 2 smelter, 4 Mother Lode with the chief.
- **The route problem.** Today a goblin goes straight to its target and follows a wall when it is blocked. On 3 levels
  with ramps that fails: a goblin under the ledge runs against the wall. The plan therefore names **way points**: about
  24 points with their links (ramp foot, ramp head, door). A chase with no straight walk takes the shortest chain of way
  points, found with integers on the fixed graph. The way points hold no player state and need no wire.
- **Ranges.** The middle of the set moves about 35 m into the hill. `emptyRadius` (60 m) grows to 90 m, so the dead do not
  come back while a player fights in the Mother Lode. The sight range (16 m) and the leash (30 m) stay.

## Fights and dangers

| Place | Play |
|---|---|
| The ledge | The player sees 5 goblins below and picks the start: a Fireball at the scaffold, the ramp, or a jump with a spell. |
| The scaffold | Fire or a bay cut off at its decks (a cut post alone does not, "`[mine-1]` as built") drops the 2 goblins on it. A goblin that falls more than 4 m takes 20 damage from `DamageCause::Trap`. The same holds for nobody else: players keep their own fall rule. |
| The bell | It rings at any hit and draws the idle goblins within 40 m. Its fall is a `Drop` with a spell trigger. |
| The crane | A blast at the rope or the mast drops the ore bucket: a `Drop` of `[trap-1]` with a spell trigger. |
| The old workings | 3 crumbling floor slabs (`Drop`) in the pillar gallery over a pit of 3 m. |
| The low drift | The swinging log of today. |
| The smelter | Slag burns as it does in the world. A Flash Freeze over the channel makes a short way (exists). |
| The Mother Lode | The chief's slam and charge with room to dodge: 4 rock pillars stop a charge. |

## Cost

| Item | Today | Target | Mark |
|---|---|---|---|
| Records of the plan | 138 | under 900 | (e) |
| Stored chunks | - | under 500 for the site, against the game's 7000 | (e) |
| Chunk generation near the mine | 75 us a chunk | under 90 us | (m) today, (e) target |
| Lighting in the Great Dig, UHD 620 | 13.05 ms in the dungeon | not over the dungeon's value by more than 5 % | (m) today |
| A blast at the scaffold | - | the load check stays inside its budget of today's fort scaffolds | measure in `[mine-1]` |
| Goblin states on the wire | 270 B a message | 402 B for 18 | (c) |

A long view across a 30 m hall costs more ambient rays than a small room. This is the risk of the design. `[mine-1]`
measures the hall empty before the gear goes in. If it passes the target, the hall gets one more rock pillar.

## Stages

| ID | Stage | State | Commits (engine / game) | History |
|---|---|---|---|---|
| `[mine-1]` | **The halls and the timber.** `Cavern`, the new rooms, ramps and the way out, `TimberSet`, `Scaffold`, `TrackRun`, the yard, the light plan, 6 cameras, bench runs on the presets and the real site, the empty-hall measurement. The present goblins and the log stand in the new rooms. The land golden hash moves; no protocol change. | Built, reviewed by an assistant, not by the owner (owner check 81) | - | - |
| `[mine-2]` | **The look and the story.** `OreCart`, `Crane`, `Bell`, `OreVein`, `Gear`, `Furnace`, `NoteBoard`, the rock bands, crystal guides, dust; the 6 notes and the villagers' and Wick's new lines. The owner looks at the 6 pictures and reads the texts. | Built, reviewed by an assistant, not by the owner (owner check 87) | - | - |
| `[mine-3]` | **The miners.** 3 looks, work clips, homes from the plan, way points, 18 goblins, the fall damage, the new ranges. G28 and the goblin net tests follow. Est. 3-4 d | Designed | - | - |
| `[mine-4]` | **Dangers and sound.** The bell (ring and fall), the crane's bucket, the crumbling slabs, the mine's sounds. Est. 2 d | Designed | - | - |
| `[mine-5]` | **The Sealed Levels.** The maze under the mine: 3 districts, 3 locks, a log and 2 blades, the vault, the way out, the robe ("The maze"). | Built, reviewed by an assistant, not by the owner (owner check 92) | `feature/shrines-world` | [mine-5](../history/mines/mine-5-2026-12-17.md) |

**Order.** `[mine-1]` needs nothing that is open: it can start when a slot is free. It changes
`LandStructuresDungeon.cpp` and the planner's keep-outs, so it starts after the castle terrain branch is in main (both
move the land golden hash). `[mine-3]` starts after `[pz-2]`, because both change the server's zones. `[site-4]` comes
after `[mine-2]` and is then about 2 days shorter.

## `[mine-1]` as built

The layout is "The plan", with these changes. Each has its reason.

| Item | Built | Why |
|---|---|---|
| The Great Dig | 17 m high in place of 18 m (roof F + 9) | 8 m of rock over its corner at (-162, 64); at 18 m there were 7.6 m (m) |
| The pillar gallery | u 20..40, v 16..30, 2 mouths in place of 3 | the rock ramp fills the wall where the third mouth was; the second mouth opens past the ramp's foot |
| The smelter | u 26..42, v -32..-16 | the scaffold takes the wall from u 15 to 27.5 |
| The low drift, the Mother Lode | u 42..54 and 54..80 | the log needs 2 m of narrow passage before the ramp of 1 in 2 |
| The back stair | 3 flights of 4 m in the rock, then an open gallery at F along the Dig's +v wall that ends in a drop of 2 to 3 m onto the ramp; the plank wall shuts the stair's head | the player walks out over the empty hall and sees the whole of it. The drop makes it a way out: with a gallery level with the ledge, a blast at the planks led from the entrance straight to the chief |
| The bunks and the store | a second way each to the ledge | no fight place has only one mouth |
| The scaffold | decks at 2.75, 5.375, 8 and 10.625 m; the third is level with the ledge | the ledge is 8 m over the Dig's floor |
| The large lights | one large light in each of the 3 huge halls: a coal basket on an iron rod in the Dig, what the cookfire throws in the smelter, the crystal's cold light in the Lode | with lamps of 7 m only, the middle of every hall was black and no hall read as huge |
| The light reach | `kMineLightReach` 35 m: the renderer draws a mine light only within it, with a fade over the last 6 m (`graphics::kLightReachFade`) | without it 23 lights met one view (c); the budget is 12 |
| The light budget | 12 counts the mine's own lights | the village's lights have no reach, and some pass the view test through the rock (up to 32 in the pass, the renderer's cap); they light no pixel there |
| The yard's torches | no reach | the mine shows from the trail |
| The back stair's lamps | 3: one at the foot of each flight, with a reach of 10 m and a power of 9 (the other lamps: 7 m and 4); the first stands in the stair's mouth and lights the Lode's corner too | the risers face down the flight, so a lamp at its head leaves them dark; lamps of 7 m left the flights almost black by day |
| The shift hall's lamps | 3: at the desk and at both sides of the way to the ledge | with 2 lamps the hall's left side was black, and its view at night was darker than the limit of G33 (0.152 against 0.16) |
| The keel floor | inlaid granite lines | plain `bedrock` read as a hole |
| The homes | 12 places named by the plan (`LandStructureSite::homes`), the chief last | walk targets lie on decks and stairs |

### The mouth of the flooded cave

The flooded cave way from the castle ([castle-siege.md](castle-siege.md) "The flooded cave
way") opens here, with 2 timber sets in it. `[mine-2]`, `[mine-3]` and `[mine-4]` put no ore face, work place, lamp, slab or pit
here.
The owner, 2026-12-16: the flooded tunnel has no enemies. Its one problem for the player is to breathe under water. So no
goblin home, way point or trap of the mine goes into the tunnel.

| Item | Value (world metres) |
|---|---|
| Wall | the pillar gallery's far wall (`+v`, north, the castle's side), u 28..32 at v 30 |
| Opening | x -172..-168, y 22.75..26.75, at z 47; the rough rock can be cut up to 1 m deeper |
| Direction out of the mine | -z |
| Floor | y 22.75, the Great Dig's |
| Highest water level | y 22.25: the route climbs out of its pool onto dry rock before the mouth |
| Reserved rock | x -174..-166, y 20.75..28.75, z 38..47 |
| Rock over the opening | about 14 m (c, from the baked 4 m grid) |

- The Mother Lode's floor (y 18.75) is under that water level, so the route keeps away from it. A mouth there would also
  lead straight to the chief.
- The pit under the old workings (`[mine-4]`) stays at least 6 m from the opening.
- The straight line to the castle has no rock over it: on x = -170 the ground is under the mouth's floor from about
  z = -50. At x = -190 and further west it is never under y 32 (c). The route turns west soon after the mouth.

**The scaffold and the load check.** The load check (shred.md Part 4b) counts weight and shear. A bay of planks weighs
about 1 t and the planks between 2 bays carry several times that (c), so the decks carry a bay whose 4 posts are cut. A
bay cut off at its decks falls, and the other bays stand. `[mine-3]` must plan its fall damage with this rule.

**The vault.** The ragged edge of a `Cavern`'s vault is one value for each column. The first build let it change with
the height, and crumbs of 4 to 64 voxels hung in the air.

**Off the map.** On a bench preset whose ground falls away over the mine, `Builder::RockOver` puts rock over the halls. On
the world map the hill covers every hall, so it adds nothing.

**The checks.** `vortex_land --bench` with a map prints the rock cover of each hall and exits 3 under 8 m. The core
tests have no world map; `LandStructures.TheMineKeepsItsRockCover` proves the measure itself.

**Costs** (m: the development PC, not the UHD 620; 1280 x 720, 3 rounds that alternate the old dungeon and the mine, other
work on the machine, medians):

| View | GPU sum | Lighting | Lights in the pass |
|---|---|---|---|
| The old dungeon, `--camera cave` | 4.01 ms | 2.78 ms | 11 |
| `mine-dig` | 5.24 ms | 3.59 ms | 11 |
| `mine-scaffold` | 4.57 ms | 3.05 ms | 26 |
| `mine-smelter` | 3.79 ms | 2.42 ms | 7 |
| `mine-lode` | 4.04 ms | 2.63 ms | 5 |
| `mine-adit` | 4.08 ms | 2.74 ms | 11 |

- **The Great Dig misses the target.** Its lighting is about 29 % over the old dungeon's, and the target is 5 %. With
  `--no-lights` it is still about 2.7 ms against about 2.1 ms: the long view and its ambient rays cost this, not the
  lights. The UHD 620 is not measured. The same ratio there gives about 17 ms of lighting (e). The measurement on that
  machine (owner check 81) decides about one more rock pillar.
- **Chunks.** 6443 stored chunks in `mine-dig` and at most 6593 in `mine-smelter`, against 5187 at the old dungeon's camera.
  The target of 500 for the site is missed; the game's limit of 7000 holds.
- **Records.** 819 on the real site, under the target of 900.
- **The bench.** One mine run takes 0.9 to 1.4 s, and up to 2.2 s under load. Its limit in
  `Bench.EveryStructureTypeRunsOnEveryPresetUnderASecond` is 3 s; every other type keeps 1 s.

## `[mine-2]` as built

The gear is one file of helpers, `LandStructuresMineKit.cpp`; `Builder::MineStory` and `Builder::MineYardGear` place it.

| Item | Built | Why |
|---|---|---|
| The name | LOWBELL MINE in letters of 1.25 m on the headframe's front. `FortShape::Carve` takes a dot size (`half`) | the player reads it from the trail |
| The rock bands | `FortShape::Cavern` paints the rock round its air: dark stone, and in every 3 m one band of 0.75 to 1.25 m of pale tuff, with a small dip | the layers show the height of a hall. The roof stays dark: tuff is weak under its own weight |
| The ore | `FortShape::Vein`: a band of lumps that replaces plain rock and nothing else. Iron in the Great Dig, gold and iron in the gallery | no ore can hang in the air or cut timber |
| The crystal guides | a small vein at each choice of way, on the side that leads to the Mother Lode, and one up each flight of the back stair | it is the way of the last shift; it also lights the stair by day |
| The helmets | 20 pegs, 6 helmets | 14 goblins wear the others |
| The notes | `FortPlan::readables` of the mine's plan, texts in `assets/lore/mine_*.txt`, read with E as the castle's notes are | the castle's notes have the same machinery; the design had named `assets/dialogue/` |
| The last day | the bell rang at noon; Wick's crew was the day shift | all texts agree on it |
| The second furnace | a thin line of slag still glows in its channel | the smith tells of it; nobody knows who lit it |
| The dust | 90 motes at most round the camera, only in the 4 large halls. A mote is pure light: it shines by the lamps near it. Off with the fog preset `off` | the sun and the sky do not reach a hall |
| `--camera flooded-cave` | floods the Mother Lode to 3.5 m | the old guard room is a hall open to the Great Dig now, so its water had no wall on that side |

**The Great Dig's lighting.** The coal basket was the cost. Every pixel that a lamp reaches traces one shadow ray, and the
basket reached the whole hall. The basket hangs 3 m lower now, with a reach of 11 m in place of 22 m: a warm pool on the
floor, and dark rock round it. Measured on the development PC, not the UHD 620 (1280 x 720, 3 rounds that alternate, other
work on the machine, medians):

| `--camera mine-dig` | Lighting | Against the old dungeon |
|---|---|---|
| The old dungeon, `--camera cave` | 3.71 ms | - |
| The basket of `[mine-1]` | 4.66 ms | +26 % |
| The same with 1 or 2 rock pillars of 3 m, up to the roof | 4.62 and 4.42 ms | +25 % and +19 % |
| The same with a roof 4 m lower | 5.06 ms | +36 % |
| No basket | 3.94 ms | +6 % |
| A basket 7 m over the floor, reach 13 m | 4.06 ms | +9 % |
| **Built: 6 m over the floor, reach 11 m** | 3.66 ms; with the final build 6.09 ms against 6.29 ms, the machine busier | -1 % and -3 % |

- A rock pillar does not help: the rays that it stops are as long as the rays that its own faces need.
- At most 12 of the mine's own lights are in one view (the test). 6 to 14 lights are in the pass from most mine cameras, and
  27 to 32 from the scaffold, the gallery and the back stair: the rest are the village's, behind the rock.
- The G-buffer pass costs more than in the old dungeon: 2.23 ms against 1.63 ms. So the whole frame is about 3 % slower.
- Night, `mine-dig`: screen mean 0.187, inside the band 0.16 to 0.30 of G33.
- Records: 1080 (the core test holds them to 1300; the target of 900 is missed by the gear). Stored chunks: 6640 at most,
  under the limit of 7000.
- The bench: 0 defects on the presets, but on `step` (rotations 1 and 3) the terrace covers 4 sleepers of the yard's track. It stamps each record alone, so it stamps a `Vein` and a banded `Cavern` a second
  time over the chunk as it is (`Bench.TheMinesFieldEqualsItsStampedPlan`).

**Left for `[mine-4]`:** the bell does not ring and the crane's bucket is no trap. Each falls only when a blast cuts what holds it.

## The maze: the Sealed Levels (`[mine-5]`)

The owner, 2026-12-17: "pazzles in world structures(maybe maze under goblins cave)". We answer the "maybe" with **yes**: the
mine has a way down, a question ("what did the miners find?") and no reward at its end. The maze gives all three an answer.

### The idea

**The story.** The Ledgerwards did more than shut the low drift. Under the Mother Lode lies the keel stone, and they cut their
own levels through it: the Sealed Levels, with three seals, so that nobody reaches the Ledger's line from below. The miners
broke into them once, from the smelter. The goblins went in too, and some of them never found the way out.

**The goal** stands at the end: the Ledger's vault, with the tally slab under the crystal. The player can read that from the start:
a doorway in the Mother Lode, beside the crystal, shows a stair that goes down to a seal without a rune. It opens from below.

### The level design

The frame is the mine's (`u` into the hill, `v` across). M is the maze's floor, 11.25 m under the Great Dig's and 7.25 m under
the Mother Lode's. The maze is a grid of 8 x 7 cells of 4.5 m (3 m of way, 1.5 m of wall), 3.5 m high.

| Part | Cells (i along u, j along v) | What stands there |
|---|---|---|
| **The shaft** | 0..1, 2..3 | A square stair round a pillar, from a broken wall in the smelter down to M |
| **The miners' drifts** (district 1) | 0..3, 4..6 | Timber sets, lamps, warm light. Landmark: a cart that never came back |
| **Lock 1: the pair** | 2..3, 2..3 | 2 runes in niches, of 2 elements, open the seal (`rune-pair`) |
| **The lost goblins' warren** (district 2) | 0..4, 0..1 | Pale tuff walls, bones, straw beds. Landmark: the totem with its fire. Trap: the swinging log |
| **Lock 2: the burned way** | 5..6, 0..1 | A thicket in an arch, a plate behind it (`burn-way`) |
| **The Ledger's drifts** (district 3) | 7, 0..1 and 4..7, 2..3 | Granite walls, a pale line inlaid in the floor, cold light. Landmark: a crystal column. Traps: 2 iron blades |
| **Lock 3 and the vault** | 4..7, 4..6 | An antechamber with 3 strokes on its wall, then the 3 runes in order (`vault-of-three`), then the vault |
| **The way out** | behind the vault | 29 steps up to the doorway beside the crystal. From there the mine's own way out is near |

- **The passages come from the map's hash.** Each district is a spanning tree of its cells plus 1 loop, made with integers
  (`voxel::PlanMineMaze`). Server, client and offline game plan the same maze, and no byte of it travels.
- **Every district is crossed.** A seal stands between 2 districts. Without its seal a district is shut.
- **How a player finds the way.** (1) Each district has its own stone and light. (2) Each has 1 landmark, at its farthest
  dead end or on its way. (3) The mine's rule holds: a small crystal marks the side that leads on, in each cell with 3 ways or more. The
  player learned it on the way down. (4) The districts are small: 12, 10 and 10 cells.
- **Dead ends pay.** Each holds something to see: the cart with its gold, crates with tools, beds and bones, a block with gold or crystal. These are
  scenery; the tally is the reward.
- **No enemy lives here.** The traps and the dark are the danger. A goblin would fight in passages of 3 m and stand in the
  way of the runes.

### Who digs

**The maze cannot be dug.** Every wall and the floor have a core of keel stone (`bedrock`, 0.5 m thick) behind faces of
0.5 m; over the districts the roof's core is 0.25 m. A blast breaks the face and shows black stone. This is the same answer as the shrines' walls, and the story asks for
it: "the stone that nothing can cut" is what the place is made of. The other choice, soft walls as a fair shortcut, is
rejected: one Fireball opens 1.5 m of rock, so a straight tunnel costs 10 casts and no thought.

**The exit is no way in.** It has its own seal on the same 3 runes. Both open together.

**What a player can still break:** the faces, the timber, the lamps and the traps' beams. The thicket of lock 2 burns, and the
floor under it is bedrock.

### The reward

- The third seal gives **1 tally** (the quest of its site; the first 2 locks give none: they are steps of the same quest).
- A player who has it wears **the Ledger's robe**: a pale robe in place of the charcoal one. It is a look as the smugglers' hood is
  (`sim::Look_Warden`, protocol 50), and every player sees it. It comes before the hood when a player has both.
- No combat power. That is the rule of every reward so far ([puzzles.md](puzzles.md)).

### Where it lies

u 41..85.5, v -38..11.5, floor y 11.5 on the first map: under the smelter, the low drift and the Mother Lode.

- **The flooded tunnel from the castle** (branch `feature/castle-terrain`) comes down west of x = -190 to z = 20 and turns east
  to the pillar gallery's far wall at (-170, 22.75, 47). In the mine's frame that is v 30 and more. The maze
  with its way out ends at v 11.5: at least 18 m of rock lie between them.
- **The mine above.** 2.25 m of rock lie between the maze's roof and the Mother Lode's floor, and the keel floor there is
  bedrock. The pit of `[mine-4]` under the pillar gallery is at v 16 and more.
- The maze is planned only when the mine stands in the map's cave and 8 m of rock (`voxel::kMineRockCover`) cover each of its
  records.

### Light

Lamps stand only at the shaft, the landmarks and the locks: 13 lights, and with the mine's at most 12 in one view (the
mine's limit). Between them the crystals glow without a light of their own. The renderer draws a light of the maze only within
12 m (`voxel::kMazeLightReach`; the mine's is 35 m): the ways are short, and no light of the maze costs anything in the mine over it.

### Open questions, with the answers we take

1. **Does the maze change?** No. The map's hash gives one maze, so friends can tell each other the way.
2. **Is it on the map (M)?** Not from afar. The map shows the land from above. Within 40 m the map and the quest panel show the
   vault's seal, as for every seal of the land.
3. **Do the locks shut again?** Only with the idle regeneration of the place, as every puzzle. Behind a shut lock 1 or 2
   nobody is caught: regeneration needs an empty place.
4. **What if a player gives up?** The way back is open: a seal that opened stays open until the place regenerates.
5. **Can 2 players split up?** Yes. The runes stay lit for 22 s, long enough to share them.
6. **Does a goblin live there?** No, until `[mine-3]` has way points for a maze.
7. **A crumbling floor?** Not built. A hole in a floor of bedrock needs a second level under it.

### As built

- The plan is `LandStructureKind::MineMaze`, one more site of the land plan: `voxel::PlanMineMaze` (the cells), `voxel::MineMazeOf`
  (the places), `LandStructuresMaze.cpp` (the records). The planner sets it after the mine, in the mine's cluster.
- The locks are `sim::BuildMazePuzzle`: the templates `maze-runes`, `maze-thicket` and `sealed-ledger` with the keys 49 to 51
  (`sim::kMazePuzzleKey`). `sim::PlanLandPuzzles` adds them, so the server, the client and the offline game lay the same devices.
  `PuzzlePlacement::tally` is false for the first 2.
- The traps are `voxel::LandTrapsOf`: the log in the warren's narrow way and the 2 blades.
- The walls of a district are one block of its stone with posts and panels of bedrock inside. Single faces for each wall
  gave 14 to 27 seams in the bench.
- The bench: the maze has the mine's time limit of 3 s in `Bench.EveryStructureTypeRunsOnEveryPresetUnderASecond`
  (1.0 to 1.1 s measured under load).
- The walls, the notes (`maze_shaft`, `maze_warren`, `maze_vault`, `maze_exit`) and the lights follow the mine's kit.
- **How a player finds it.** The world map and the minimap show `MAZE` at the shaft's head in the smelter and
  `MAZE EXIT` at the way out to the Mother Lode (map.md, `voxel::LandLandmarks`). The name board at the mine's mouth
  has a chalked line under the Ledgerwards' sign: follow the rails to the smelter, one of its walls is broken. Both
  are presentation only; no byte travels for them.

| Test | Proves |
|---|---|
| `MineMazePlan.EveryHashGivesWholeDistrictsAndAWayThroughEach` | every hash gives whole districts and a way through each |
| `Bench.TheMineMazeHasNoDefectOnEveryPreset` | 0 defects on all 21 presets; every cell and room is reached |
| `Bench.TheMineMazeNeedsEachLock` | with any one seal shut the vault is out of reach |
| `LandStructures.TheMazeOpensIntoTheMine` | on the first map the shaft meets the smelter and the way out meets the Mother Lode |
| `LandStructures.TheMineKeepsItsLightBudget` | the mine and the maze together: at most 12 lights in view |
| `LandPuzzles.TheMazesLocksAreSolvedAtEveryTurn` | each lock opens with player inputs, in 4 directions |
| G37 | 2 clients in a world session: the bot opens the 3 locks, and both clients agree |

The history file [history/mines/mine-5-2026-12-17.md](../history/mines/mine-5-2026-12-17.md) keeps the decisions, the review and the measured values.

## Contracts touched

| Contract | Change | Stage |
|---|---|---|
| Land golden hashes, `buildHash` | the dungeon's hash and `kLandStructuresGoldenHash` move; every player needs the new build | 1, 2, 4 |
| `LandStructureSite` extents | the half size 32 m along u grows to 80 m; the wayside keep-outs follow the new rooms | 1 |
| `voxel::PlanGoblins`, `kMaxGoblins` | homes, work kinds and way points from the plan; 18 goblins | 3 |
| Protocol | 44: `sim::Look_Warden` in `RosterEntry::look` (no byte added) | 5 |
| Player rule | none | - |

## Tests and headless checks

| Test | Proves |
|---|---|
| `LandStructures.GoblinDungeonGoldenHash` | the plan is the same on every machine (new value) |
| `LandStructures.TheMineKeepsItsRockCover` | the measure of the rock over every hall; `vortex_land --bench` holds the real map to 8 m |
| `LandStructures.TheMineKeepsItsLightBudget` | at most 12 lights in view from every walk target |
| `Bench.TheGoblinDungeonReachesEveryRoomUnderAPreset` | every hall, ramp and the way out, also for the chief's capsule |
| `Structure.AFreshScaffoldCarriesItself`, `Structure.ACutBayFallsAloneAndItsDecksCarryCutPosts` | the scaffold stands, and breaks by bay |
| `LandStructures.TheMineTellsItsStory` | the notes, the name and the gear stand where a player can reach them |
| `Structure.TheFreshBellAndCraneCarryThemselves` | the load check releases neither the bell nor the bucket |
| `Fort.CavernPaintsTheRockRoundItInBands`, `Fort.VeinReplacesRockOnly`, `Fort.CarveScalesItsGlyphs`, `Fort.LettersAndVeinsCrossChunkBorders` | the new stamps, at chunk borders and in 4 directions |
| `Bench.TheMinesFieldEqualsItsStampedPlan` | the bench checks the voxels that the game has |
| `LandStructures.TheMineHasTwoWaysToEveryFight` | every fight place is still reached when any one of its mouths is shut |
| `Dialogue.EveryMineNoteParses` | the 6 notes: no error, at most 3 lines |
| `GoblinBrain.AMinerTakesTheRampToATargetOnAnotherLevel` | the way points |
| G28 (`--goblins`) | a fight in the shift hall in place of the guard room |
| G33 (`--camera cave`) | the brightness bands at the shift hall; the band 0.16 to 0.30 for `mine-dig` at night (m: 0.235) |
| G24 | the bench's baseline and its 10 s |

## Rejected alternatives

| Rejected | Reason |
|---|---|
| A second site, the old dungeon stays | two goblin sites near the village divide the same 18 goblins and the same light budget; the cave is the first place that a player finds |
| Natural cave noise for the halls | the reach check, the light plan and the goblins' way points need fixed floors; `Cavern` gives rough walls round a fixed plan |
| A rideable lift | not built here; riding exists since `[phys-6]` (interactions.md), and the crane is still scenery and a trap |
| Scaffold as the only way down | one fire would lock the mine until idle regeneration |
| Flow-field or grid path search for goblins | costs a search on terrain that changes; a fixed graph of 24 points answers every ramp here |

## Open questions (with the answer we recommend)

1. **Does the mine replace the dungeon?** Recommended: yes, at the same mouth ("Decided").
2. **How hard is it for one player?** Recommended: 18 goblins in groups of at most 5, so a single player can clear it
   group by group; the groups do not call each other.
3. **Is there a reward at the Mother Lode?** Answered by `[mine-5]`: the reward lies under it, in the maze's vault.
4. **Do carts move?** Recommended: not in these stages. A cart is terrain; a moving cart can use `[phys-6]`'s riding later.
5. **Is the mine's name on the map?** Recommended: yes, the mine's name in place of the cave's label.
6. **Is the keel floor part of a larger plot?** Recommended: leave it as a hook. `[pz-3]`'s quest chain can start here.
7. **Is the name "Lowbell Mine" good?** Recommended: yes, after the name check of setting.md; the owner may rename.
8. **Do the halls get `[eye-3]`'s dark chambers?** Recommended: only the pillar gallery, when `[eye-3]` exists.
