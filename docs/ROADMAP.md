# VORTEX roadmap

[[../../00 Docs Map|Docs map]] · [[README|docs index]] · [[ARCHITECTURE|VORTEX architecture]]

What to build next, what exists today, what it costs, and what the owner decided. It is the one home of the
milestone state, the work queue, the test count and the measured reference values. Per-stage state lives in each
design document's "Stages" table; [ARCHITECTURE.md](ARCHITECTURE.md) says how the pieces fit. History (stage logs,
earlier drafts, the text this page replaced) is in [history/roadmap/](history/roadmap/).

Order of work: the project review's default ([review](../../docs/history/reviews/project-review-2026-11-17.md),
section 4), which the owner did not object to. Under the owner's standing rules (auto-continue in this order, settle
design questions ourselves, fun with few bugs first) the next item starts when the one before it is verified and
committed. Effort is in work days, all estimates (e); calendar time has run about 6-7x faster.

## Now

One line per item that is open or not reviewed, newest first. Each line names its state and where the design keeps
the detail. "Owner check N" is in the game's [owner checks](../../docs/owner-checks.md). The dated reports that
these lines replace (built 2026-11-19 to 2026-12-05) are in
[history/roadmap/now-log-2026-12-07.md](history/roadmap/now-log-2026-12-07.md). Not run on most of them:
`verify.sh full --ci` and the soak ("Next", "Open and partly built" item 7).

- **[phys-1] the scale (2026-12-17, branch `feature/mech-riding`):** built, reviewed by an assistant, not by the owner; owner
  check 89 (its last shrine). 2 pans on one chain: the heavier one sinks and raises the other one. Players, bodies and conjured matter
  weigh, so a conjured wall is a weight that expires. The puzzle template `pulley-gate` is the 12th; gates G34 and G37 solve
  it. No protocol change. [design/interactions.md](design/interactions.md) "Counterweights, balances, pulleys".
- **[mine-5] the maze under the goblin mine (2026-12-17, branch `feature/shrines-world`):** built, reviewed by an assistant, not
  by the owner; owner check 92, gate G37. The owner: "maybe maze under goblins cave"; we answer yes. A stair behind a broken wall of
  the smelter goes down to 3 districts, each with its own stone and landmark. The map's hash cuts their ways (integers, nothing is
  sent). 3 locks (`maze-runes`, `maze-thicket`, `sealed-ledger`) stand between them, a log and 2 blades swing in the narrow ways,
  and a stair leads from the vault up to the Mother Lode. Every wall has bedrock inside, so nobody digs past a lock. The
  reward: 1 tally and the Ledger's robe (`sim::Look_Warden`, protocol 50). [design/goblin-mines.md](design/goblin-mines.md) "The maze".
- **[tower-4] the dragon fight on the summit tower (2026-12-17, branch `feature/boss-fight`):** built, reviewed by an assistant, not by the
  owner; owner check 91, gate G42. The owner: "dragon will flight around tower and attach to edges of tower, some times stand on on top to charge
  powerfull attack compelling player to active jump with spells and dash". The server's dragon flies its lap and burns strips of the floor, clings to the rim to
  bite and breathe, and lands in the middle: 3 s later the whole floor burns, and an island burns 2.5 s after the first foot on it. 3
  phases, health by the party's size, the roof seal, the dead back in the gallery after 10 s, the arena made new after a loss or a win. Offline the same
  functions. Protocol 43 (`BossStatus`, `DamageCause::Boss`); no player rule change. A scripted party of 4 kills it in 190 s with loss and delay. A
  projectile now meets a flying foe on its way, so a shot is led ([design/magic.md](design/magic.md) "Enemies stop spells"). Missing: a recorded roar, a reward.
  [design/summit-tower.md](design/summit-tower.md) "The fight".
- **[foe-7] the smugglers' counters and their ground (2026-12-17, branch `feature/foe-tricks`):** built, reviewed by an
  assistant, not by the owner; owner check 95. Every item they throw has an
  answer: Frost puts a keg's fuse out, a Fireball sets it off early, a Punch shoves it back, heat burns a net in the air, a
  Barricade Wave stops a lob, wind clears the smoke. A wall is cover from a keg. A fire pot
  leaves burning pitch, a keg leaves a crater, smoke blinds (the HUD dims), and the lookout runs to a flank and smokes
  the player who hit the leader. New gate G45 (`--bot-gang`). Protocol 46 (a throw's `id` and `fate`).
  [design/enemies.md](design/enemies.md) "`[foe-7]`: the counters and the ground".
- **[site-2] with [pz-5] puzzles in the world's structures (2026-12-17, branch `feature/shrines-world`):** built, reviewed by
  an assistant, not by the owner; owner check 92, gate G37. Each tally shrine of the land plan gets runes of its 2 elements
  and a seal in its vault's door; 1 ruin in 3 gets a cellar (`RuinCellar`) with `vault-of-three`. 4 shrines and 2 cellars
  on the first map. Both sides plan the sites from the map, so the protocol stays 42; `buildHash` moves. Each is a quest with
  a text and a place on the map, offline too. The design asked for 8 shrines: the starter region has room for 4.
  [design/puzzles.md](design/puzzles.md) "Placed in the world", [design/structures.md](design/structures.md) "The ruin's
  cellar".
- **[phys-6] riding moving mechanisms (2026-12-17, branch `feature/mech-riding`):** built, reviewed by an assistant, not by
  the owner; owner check 94, gate G44 (tier quick). A slide with the `Rideable` flag carries who stands on it. Every peer
  computes the carry from the timetable, so a rider under loss and delay gets no correction. The 4 hill towers of the world
  map have a lift from the open back up to the timber floor, which had no way up. Player rule 12, protocol 45.
  [design/interactions.md](design/interactions.md) "Riding moving mechanisms".
- **[net-10] an even game on a bad link (2026-12-17, branch `feature/smooth-net`):** built, reviewed by an assistant, not by
  the owner; owner check 98. The owner: "make game feel fluent even on big ping and loss". A client's clock changes its
  speed instead of a jump or a hold; its margin follows the jitter and the loss of the link. The other players and the bodies
  are drawn at a delay that follows the gaps between snapshots, and a late sample is blended in. Each input travels in 16
  packets. ENet no longer throws state messages away when a link gets slower. No wire change and no change of the player
  rule. The measured table: [design/networking.md](design/networking.md) "`[net-10]` as built".
- **Every gate and lever can be used (2026-12-17, branch `feature/world-mechanisms`):** built, not seen by the owner; owner
  check 97. The owner: "make sure that all is accessible( have a lot of issues with gates levers in castle)". No player got
  from a gate tower's ground door to its levers: the ring round the stair was 0.5 m wide. It is 0.75 m now. Outside
  the event the castle's gates start open and open again after 30 s. Each prompt names its gate, and a gilt band leads from
  each lever to its gate. A bastion at G2's north tower joins the 2 halves of the second terrace.
  `vortex_server --access-check` (gate G47) walks a real player to every gate, lever, bar and door of the world map
  ([design/castle-siege.md](design/castle-siege.md) "The open castle"). [design/mechanisms.md](design/mechanisms.md) "The access check".
- **[foe-5] the smugglers' loot (2026-12-16, branch `feature/foe-roving`):** built, reviewed by an assistant, not by the
  owner; owner check 88. The leader's fall gives a tally and a key to every player near who hurt the gang. The key opens
  the cache in the ruined hall: a page of lore and the smugglers' hood, which every player sees. 3 crates of goods fall
  round the leader; one carried to the tally board gives a second tally. No combat power. Protocol 42
  (`RosterEntry::look`), `kQuestPlanRevision` 2. A mechanism whose motion ends while a client starts to predict no longer stays
  half way on that client. [design/enemies.md](design/enemies.md) "`[foe-5]` as built".
- **[castle-13] Hollowkeep on its spur (2026-12-16, branch `feature/castle-terrain`):** built, not reviewed. The owner:
  "place whole castle on slope", then yes to the shell and "build rooms". 7 terraces climb the spur behind retaining
  walls, in 3 wards; the curtain steps down the hill at its 6 flank towers; the shield wall and the keep stand uphill.
  Each room stands on its terrace by a pad; G2 and G3 are gatehouses in the ward walls; the old gate, the drain, the shored
  bay, the latrine chute, the postern and the secret tunnel are ways in or out; routes R1 to R5 and R6b open in the bench.
  The flooded cave way (2026-12-17) leads from a cistern under the upper ward to the goblin mines: 169 m, 5 halls with air and 5 dives,
  the longest 25.5 m, no enemy and no trap. Missing: the owner's look at it and a review.
  [design/castle-siege.md](design/castle-siege.md) "The castle on its hill".
- **A slow land bake keeps its session (2026-12-16, branch `feature/map-open-start`):** a client polls its connection
  while it bakes the world map ([land.md](design/land.md), "A client"). Before, a bake longer than 10 s lost the session.
- **[tower-5] the arena on the summit tower's top (2026-12-15, branch `feature/summit-arena`):** built, the owner approved the shape on
  2026-12-16, reviewed by an assistant; owner check 86. The owner: "prepare top of Summit tower for boss fight location", and for the fight: the dragon flies
  round the tower, clings to its edges, and stands on the top for a charged attack that the players avoid with jumps, spells and dashes. A round floor
  of 44 m on struts and 4 stone horns over the keep, a gallery under it where the party gathers, 4 cling places on the rim, 8 islands over
  the fire, 2 ledges that catch a fall, a perch over the door, one last stair with a place for [ascent-1]'s roof seal. The boss is [tower-4] (above).
  [design/summit-tower.md](design/summit-tower.md) "The arena on the top".
- **[foe-4] the smugglers' gang roves the eastern forest (2026-12-16, branch `feature/foe-roving`):** built, reviewed by
  an assistant, not by the owner; owner check 88, gate G35 (two more views) and G26. The owner: "routing gang will route
  on right side from castle and village in forest". The land planner makes one loop of trail (707 m on the first map) with
  4 camps and 2 lookouts; server and clients plan the same loop, nothing is sent. The gang's place is a function of
  the tick: no zone steps it while no player is within 96 m, then it stands in the player's sim zone and parks again at
  120 m. A fight holds its clock; a defeated gang re-forms after 600 s at the camp farthest from every player. Session
  key `gangs` (`world.session` has `gangs = 1`); the offline world has the same gang. Protocol 38 and the player rule did
  not change; `kLandGoldenHash` did. [design/enemies.md](design/enemies.md) "`[foe-4]` as built".
- **[swim-1] swimming (2026-12-16, branch `feature/swimming`):** built, reviewed by an assistant, not by the owner;
  owner check 90. The owner: "Add swimming". A player wades from 0.4 m of water, swims from 1.25 m, floats with the eye
  over the surface, dives along the look, rises with Jump and climbs onto a bank up to 1.125 m over the water. A
  breath lasts 20 s, then the player drowns at 10 health a second; a HUD bar shows it. Water slows falls, puts out
  Burning and halves the Dash; casts work from under water. Goblins and the gang stop at deep water. Figures crawl or tread water, with a splash. Player rule 11, protocol 41.
  [design/swimming.md](design/swimming.md) "Limits for level design" has the numbers for flooded routes.
- **[mine-2] the goblin mine's look and story (2026-12-16, branch `feature/mine-look`):** built, reviewed by an assistant,
  not by the owner; owner check 87. The mine has a name, Lowbell: letters of 1.25 m on the headframe. Carts, a crane, the
  shift bell, 2 brick furnaces, tools, 20 pegs with 6 helmets, a broken seal and the foreman's desk as a throne tell what
  happened. 6 notes are read with E, and the smith, the innkeeper, Pell and Wick have new lines. The rock shows dark and
  pale layers with iron, gold and crystal; the crystal leads to the Mother Lode and up the back stair. New: the record
  `Vein`, the bands of `Cavern`, the dot size of `Carve`, the helpers in `LandStructuresMineKit.cpp`, dust in the lamplight. The
  Great Dig's lighting is -3 % against the old dungeon's (it was +26 %): its coal basket hangs lower and reaches 11 m.
  `--camera flooded-cave` floods the Mother Lode. No protocol or player rule change; the land golden hashes moved. The UHD
  620 is not measured. [design/goblin-mines.md](design/goblin-mines.md) "`[mine-2]` as built".
- **[mine-1] the goblin mine's halls and timber (2026-12-15, branch `feature/goblin-mines`):** built, reviewed by an
  assistant, not by the owner; owner check 81. The starter cave is a mine: a yard with a headframe, an adit, a shift
  hall, the Great Dig (30 x 24 x 17 m) with a ledge, a rock ramp and a scaffold of 4 decks, a pillar gallery, a smelter,
  a low drift with the swinging log, the Mother Lode with the chief, and a back stair. New: the record `Cavern` (rough
  walls from an integer hash), the helpers `TimberSet`, `Scaffold`, `TrackRun`, `Headframe`, `FireBasket`, a light's
  reach, `--camera mine-PLACE`. No protocol or player rule change; the land golden hashes moved. The Great Dig's
  lighting is about 29 % over the old dungeon's on the development PC (target 5 %, missed).
  The UHD 620 is not measured. [design/goblin-mines.md](design/goblin-mines.md) "`[mine-1]` as built".
- **[map-1b] the starter location open on the map (2026-12-15, branch `feature/map-open-start`):** built, reviewed by
  an assistant, not by the owner; owner check 85, gate G29. The owner: "open on map whole starter locataion from start".
  The map and the minimap show the starter region, its roads and every starter landmark with 64 m round each before the
  first frame, offline and in a session; the land outside still opens by walking. The unvisited ground comes from the
  land generator at 0.5 m voxels, Hollowkeep and the structures from the world's own generator; the normal bake replaces
  it. Each name on the full map has a pale plate. Once at the start: 635-1133 ms on a 16-thread laptop under full load; not measured on
  the UHD 620. Presentation only. [design/map.md](design/map.md) "The starter location is open".
- **[water-2] the view under water (2026-12-15, branch `feature/water-2`):** built, reviewed by an assistant, not by the
  owner; owner check 84, gate G39 (tier quick). With the camera in water, rays see through it to the bed, the walls and
  the surface. Distance and depth take the light away, red first. The surface from below shows the land inside the Snell
  window and mirrors the bed outside it; lamps glow in the water; the picture wobbles. A flooded cave keeps its light
  floor. `voxel::CameraWaterTracker` decides the state; the camera crosses the surface in one frame. Own shader variants,
  so the view from air keeps its cost; `--no-water-depth` is the cheap path. Presentation only: no wire byte, player rule
  or voxel changes. The player swims since `[swim-1]`. [design/water.md](design/water.md).
- **Ice Peaks replace Permafrost Climb (2026-12-14, branch `feature/ice-peaks`):** built, reviewed by an assistant,
  not by the owner; owner check 79. The owner: Permafrost Climb's ledges were useless for short climbs; "make few Ice
  Peaks which will be passthough as leaves but apply frost effect". Spell 7 lays 3 spikes of `frost_spike` (5 at a full
  charge; no collider, 1.5 m, gone at 10 s) in a row across the aim, under one Chill zone: enemies in it are slowed
  (the movement rule's Chill) and frosted by the server (`sim::Frost`: 6 HP/s after 1 s, a 1 s linger, Burning thaws
  it; `DamageCause::Frost` 10). Goblins and the gang are frosted and step slower. The turn slows by the Chill's cut on
  the client; the own player's edge vignette is cold blue while chilled and flickers orange while burning (the present
  pass's edge, now coloured: no quad). Heat, the Fireball and Shatter melt the spikes; the zone ends with them. Protocol
  36 (`Map_Spike` 17, cause 10). Left for later: a voice line ("Frost climb!" still plays), the spikes' own sound.
  [design/magic.md](design/magic.md) "Ice Peaks replace Permafrost Climb" and "Frost".
- **[water-1] the bed through the shallows, and the shader review (2026-12-14, branch `feature/shader-review`):** built,
  reviewed by an assistant, not by the owner; owner check 77, gate G36 (tier quick). The G-buffer pass probes the water
  column under each up-facing water top (`VxWaterColumn` in `shared/trace.glsl`, at most 15 voxels; the C++ twin
  `voxel::ProbeWaterColumn`) and packs its depth and bed into the material word (bit 23); the composite pass mixes the
  bed's colour in through a depth tint (refracted path, absorption) that fades at the shore. `--no-water-depth` is the
  cheap path (the opaque water of before). Presentation only: no wire, voxel id or simulation change.
  `--camera lake` finds a shallow shore near the spawn.
  [design/water.md](design/water.md). The shader review measured three more code candidates (one trace call site in
  the lighting pass, `textureGather` for history, no step counter): each a loss or no change, so none landed;
  [design/perf.md](design/perf.md) "Shader review of 2026-12-14".
- **[foe-2] / [foe-3] the smugglers' gang (2026-12-11, branch `feature/foe-gang`):** built, reviewed by an assistant,
  not by the owner; owner check 74. The owner's "routing gang of thieves/smugglers ... most of them is AOE": a gang of
  six (a leader, two potters, a lookout, a trapper, a powderman) with their own brain (`sim::StepGang`): each keeps its
  role's range, winds up one attack at a time (0.5-0.6 s), and throws areas that fly 0.6-1.2 s to a ring the clients
  draw for the whole flight (`FoeThrows` 32): fire pots, a smoke bomb, a net (Root), caltrops (Chill), a powder keg
  (3 s fuse, 45 to 10); the leader cleaves (a Shove zone) and blows a rally horn; at most 3 areas a gang; the others
  flee when the leader falls; the gang re-forms at camp after 600 s. Foe kinds on every goblin and in the record (23 B),
  party scaling of the chief and the leader (x 3.25 at most), `DamageCause::Gang` 9; protocol 33. Sessions: the key
  `gang = X Z` (a fixed camp; `world.session` uses `gangs` since [foe-4]). Offline `--gang` (gate G35, tier quick).
  Measured (dev build, this laptop): the server's gang step 0.0034 ms mean, 0.061 ms max a tick; 15 `FoeThrows`
  messages, 608 B in 1500 ticks. A player who stands still in the gang's range dies in about 7 s (G35's log): the
  owner check judges the damage. Left for later: the pitch, ignition and carve ops, the Blind on the HUD, the counters
  on thrown items, `--bot-gang`, the chief's attacks as rows. [design/enemies.md](design/enemies.md) "`[foe-2]` and `[foe-3]` as built".
- **[site-1] the tally shrine (2026-12-10, branch `feature/site-shrine`):** built, reviewed by an assistant, not by
  the owner; owner check 73. A square granite hall of 12 or 14 m on a stepped plinth, on the foundation rule's pad, with
  a vault annex at the back and 2-4 device niches; 3 layouts from the site hash (Pair, Cross, Screen) and an element
  pair. Bedrock cores behind every niche, in the walls, the vault's back wall and the roof slab: no shortcut through
  stone. 2 on the first land map, both on lake shores (role `shrine`, at most 8 on a region, 150 m apart, 40-150 m from
  a road, 150 m from the village, 48 m from a spawn; Hollowkeep and the farms take the rest of the starter region), each
  with a gravel footpath to the road; the map marks `SHRINE`. The shrines' lanterns join the
  structure lights of `src/LandLights.h` (offline and in the session client, presentation). The bench checks the walk to each niche and the vault,
  the sight lines from the door to each glyph (`hidden glyphs`) and the cores (`cores`). The niches, glyphs, stands
  and the vault are `voxel::TallyShrineOf`'s places for `[pz-5]`. No wire, protocol or
  player rule change; the land golden hash moves (buildHash). [design/structures.md](design/structures.md) "The tally
  shrine (`[site-1]`, as built)".
- **[pz-4] more kinds of puzzle (2026-12-16):** built, reviewed by an assistant, not by the owner; owner check 89, gates G34 and
  G37 (11 templates each). Templates `timed-run` (a Dash between two plates), `mould` (Molten Pour into a pit and a high vat),
  `shatter-seal` (freeze, then break), `burn-way` (a thicket that must burn) and `old-ice-key` (a crate on old ice over its
  plate). The material `ice_old`, the `Shatter` sensor, the crate hatch (at most 1 live crate for each), and the fizzle: a grey
  puff and a dull click when a spell of the wrong element lands at a dark device. No wire change. design/puzzles.md "[pz-4] as built".
- **[pz-3] quests and progress (2026-12-15):** built, reviewed by an assistant, not by the owner; owner check 83, gate G37 (a
  bot finishes the chain in a session with 5 % loss). `sim::QuestBook` with the steps `Seal`, `Reach`, `Trial`, `Tally` and
  `Board`, moved by the server only; 3 quests on the world map (the two tally shrines, the race between them, the summit
  tower), given and ended at the tally board in the village chapel; one tally per quest and per puzzle seal. Protocol 38:
  `QuestState` and the player's name in `Hello`. Progress is kept by name in the file of `vortex_server --quests`, offline
  in `quests.cfg`. A quest panel, map marks, the tally row and the second hint line (`Puzzle hints`). Missing: a
  quest that gives a key ([ascent-1]); design/puzzles.md "[pz-3] as built".
- **[pz-2] devices in a session and the first set (2026-12-15):** built, reviewed by an assistant, not by the owner;
  owner check 80, gates G34 (all templates offline) and G37 (a bot solves all of them in a session with 5 % loss).
  Mechanism kinds 7-11 on the wire (protocol 37), `Brazier`, `Plate` (the `Weight` sensor), `Vane` and seals with an
  order; `sim::DeviceSet` per sim zone and one `sim::PuzzleStore` per server, so a site keeps its state when zones split
  and merge; the idle regeneration takes a site back to its start. Templates `brazier-ring`, `frozen-channel`,
  `weight-plate`, `vane-shaft` and `vault-of-three`, each with its solvability and cheese test. `vortex_server
  --puzzles` and `--bot-puzzle`; the session client shows devices, glyphs and the hint line. design/puzzles.md "[pz-2] as built".
- **[pz-1] the device core and the rune-pair shrine (2026-12-10):** built offline, not reviewed by the owner; owner
  check 72, gate G34 (tier full). `sim::Sensor` (Heat, Cold, Metal, Wind, Presence, Clear), the offline kinds `Rune`
  and `Seal`, `sim::StepPuzzles` and `sim::PuzzleStore`, the template `rune-pair` (Pitchfall in a basin, Flash Freeze on
  a dais, a sinking seal), glyph materials at the fixed ids 120-127, the HUD's hint line, `--puzzle` and
  `--puzzle-run`. No wire change. design/puzzles.md "[pz-1] as built".
- **[foe-1] the balance fix: the goblin chief and the mana delay (2026-12-10, branch `feature/foe-balance`):** built,
  reviewed by an assistant, not by the owner; owner check 71. The chief is 1.5x larger (1.65 x 0.53 m, `sim::GoblinSize`
  in the step, the ray, the stoppers and the blast test; the figure at scale 1.5) with 360 health and a 4 m slam;
  goblins take each spell's own damage and Burning (the flat 25 of `GoblinSpell` went); mana comes back only 60 ticks
  after a cast, then ramps over 60 ticks (`sim::ManaAt`, closed form); after the owner's playtest of the same day the
  Fireball follows an exponential charge curve (a tap 4 mana and a splash of 8, a 2 s hold 12 mana and 60;
  `SpellTable::fireballCurve`, magic.md "The Fireball's charge curve"), and the server limits Spell captures in its own
  ticks (`castBurst` 2, then one a gap: a burst of late inputs cast 20 Fireballs in one tick; magic.md "The cast
  rate"); Molten Pour's stream pulse 3.75 (6.5), so a full pool still pours about 5 s; the HUD dims the refill during
  the delay. Measured with `--chief-ttk` (gate G32): Fireball taps 23.9 s (1.0 s before), held Fireballs 8.1 s,
  Shatter Spike 5.1 s, good play 6.6 s. The goblin record's health is sent in units of `ceil(maxHealth / 255)`: no wire change, protocol
  32. `SpellTableHash` (buildHash) and the cast golden hashes change. [design/enemies.md](design/enemies.md) "`[foe-1]`".
- **[eye-2] eye adaptation (2026-12-10):** built, not reviewed by the owner; owner check 70. A `luma` pass measures
  the TAA output's log luminance on a 24 x 14 target; `fx::EyeAdaptation` follows it at 2.5 s into the dark and 0.4 s
  into the light (+-2 stop flash clamp, x0.5-x4.0) and replaces the ambient's night factor. Fitted so noon (x1.0) and
  the night valley (x2.4) keep their look; the unlit night cave gets x3.6. Setting `Eye adaptation` (default on);
  headless runs keep it off, so no gate picture changes; `--eye-adaptation`, `--exposure-step`. Cost (m, the Windows
  PC): GPU 0.02-0.03 ms, CPU 3.2 us mean a step. Open: the UHD 620 numbers; the windowed feel.
  [design/exposure.md](design/exposure.md).
- **[eye-1] the light floor (2026-12-10):** built, not reviewed by the owner; owner check 70 (the look, Dark
  brightness, the SIMD16 check on the laptop). Every surface gets a low, cool, constant light in composite and in
  particles (`FrameUniforms.lightFloor`, 0.05 linear times the Dark brightness setting, 50-200 %; doubled from 0.025
  after the owner's playtest found the summit tower inside black), so dark rooms show their shapes at night: the
  tower inside 0.139 in place of 0.089 (screen mean), the goblin dungeon 0.191 in place of 0.117, the guard room with
  no light 0.092 in place of 0.007.
  `Exposure:` exit line, `--camera cave`, `--camera night-valley`, `--no-lights`, `--light-floor`, gate G33 (quick; five night views: the valley, the unlit cave, the tower inside, the dungeon, the Great Dig).
  Cost on the Windows PC inside the noise of a shared GPU; the UHD 620 is not measured. Found: a cave by day is not
  dark (ambient rays that travel 6 m count as sky).
  [design/exposure.md](design/exposure.md).
- **[amb-6] the dragon round Hollowkeep (2026-12-10):** built, not reviewed by the owner; owner check 67. A dragon of
  about 31 m span (ten voxel parts, no body, no collider, no damage) flies a figure eight round
  Hollowkeep's keep and the summit landmark (1235 m, a lap of 51.4 s, 92-157 m high, at least 39 m over the land
  within 40 m of its path), from the land map and the session's time: the same place on every client, no wire change.
  `fx::DragonRoute`, `Dragon.*` tests, gate G31 (`--camera dragon`; `dragon-side`, `dragon-ground` to look at it).
  The model was rebuilt the same day after the owner found it thin, "a flying lizard": a deep chest and broad
  shoulders (about three times the body's volume), four tucked legs with claws, a large horned head at 0.1875 m voxels
  with a jaw that opens every 17 s, glowing eyes and throat seams, back spines, a 14.5 m tail with a bone blade, and
  bat wings with finger bones, a torn rim and holes. Cost (m, the Windows PC under load): CPU 0.003-0.005 ms a frame;
  GPU lighting +0.30 ms in the chase view (the old model +0.13 ms in the same session), none to see from the ground.
  Seam: `Dragon::Show` draws any `fx::DragonPose`, so [tower-4]'s server-owned boss replaces the ambient pose in the fight. Open:
  it ignores structures in its height (the loops keep 50 m from the keep and the tower); no sound and no shadow check
  on the UHD 620. [design/ambient.md](design/ambient.md) "The dragon".
  The flight's animation (2026-12-11, after the owner: "saw dragon its good but need better animation"): built, not
  reviewed by the owner (owner check 67). `fx::DragonRigAt` gives every joint from the pose and the session's time: a
  slow down stroke and a quicker up stroke (1.8 s a beat) in which the hand folds and sweeps back; the body rises about
  0.9 m on each down beat and sinks between; glides on the long straight parts that do not climb (9 % of a lap on the
  first map, where the loops cross); the neck and the head turn into the turn 1.2 s ahead, the tail bends after the
  turn behind, its end further and its sway later; the jaw still opens every 17 s. Nine `Dragon.*` tests. CPU update 0.007 ms a frame (m).
- **The overcharge (2026-12-09):** built, reviewed by an assistant, not by the owner; owner check 65. A cast held
  120 ticks (2 s) or longer of the spells in `SpellTable::overchargePermille` (Pitchfall, Meteor Leap, Rune Trap,
  Rebar Lance, the Fireball, Shatter Spike, the Punch) casts at x 1.5 in place of x 1.3, for the same mana
  (`sim::CastPermille`); drawn spells and the Dash stay at x 1.3. Spell 9 is only the Fireball now: the Meltdown Beam
  is gone (text in [history/magic/meltdown-beam-2026-12-09.md](history/magic/meltdown-beam-2026-12-09.md)); the
  Fireball's blow power is 70 (64) so the overcharged one carves oak and iron; the siege bot casts it in place of the beam (not shown yet: its R2 run
  of 2026-12-09 reached the outer ward with no breach cast, as on 2026-12-08).
  Measured: removed voxels from a tap to the overcharge x 3.2 to x 3.4; the largest overcharged damage 67 (under
  100); the biggest cast work is Pitchfall's, 15.7 k visits (7.6 k at a tap; budget 60 k). No wire, protocol or
  player-rule change; `SpellTableHash` changes. The HUD's meter turns gold with a flash at the overcharge.
  [design/magic.md](design/magic.md) "The overcharge (decided 2026-12-09)".
- **[tower-1] / [tower-2] the summit tower and its course (2026-12-09, branch `feature/summit-tower`):** built,
  reviewed by an assistant, not by the owner; owner check 66. A granite keep of 24 x 24 m on the summit's landmark
  (bedrock cores: no shortcut through a wall or a deck), its top platform 28.25 m over the ground floor (22.5 x 22.5 m
  inside the parapet, for `[tower-4]`'s fight), and inside a course of 8 stages, one movement spell each: Updraft,
  Dash, Permafrost Climb, Rising Spire stairs, Meteor Leap, a drawn Rising Spire bridge, Updraft, Permafrost Climb.
  Every opening lies over a deck at most 6.875 m down (a jump in stays under 8 m). The HUD names the stage's spell and
  key at the top centre (`TOWER N/8: SPELL [key]`) and logs `Tower: stage N passed`; the map's label reads `SUMMIT
  TOWER`. `world.session` reaches 192 m. `SummitTower.*` passes every stage with its spell and none without;
  `LandStructures.SummitTowerIsTheSameOnTwoBakes`. No wire, protocol or player rule change; the land golden hash moves
  (buildHash). Found: a tap of Permafrost Climb on a wall over 2.25 m lays ledges no player can stand on (the ledge
  two steps up is 1.25 m over it); the tower uses walls of 2 m (summit-tower.md "The course"). Planned: the dragon
  (`[tower-3]`; `[tower-4]` is built, above).
- **[trap-1] blades and crumbling blocks (2026-12-13, branch `feature/traps`):** built, reviewed by an assistant, not
  by the owner; owner check 78. The owner: "moveable elements as traps". Two new mechanism kinds driven by
  `sim::DoorSet` from the tick, so server, clients and the offline game agree with no new event: `Blade` (16, a hinged
  pendulum on a periodic timetable) and `Drop` (12, a block that sags and falls 24 ticks after feet touch it, then
  rises back after 4 s; a fallen block is a ghost). A blade's strike is predicted: `sim::TrapSet` sends a `Shove` zone
  30 ticks before the bottom of a swing and deals `DamageCause::Trap` (8, 20 damage, never a kill from full health)
  through `Server::Impl::DealDamage` on that tick; offline the same set hurts `m_OfflineHealth`. The summit tower has
  three iron blades on its stairs (one on the first turn, two a quarter swing apart on the second) and two landings of
  crumbling blocks; the goblin dungeon's tunnel to the boss hall has a timber log. Protocol 34 (the mechanism kinds
  and the cause; 33 is the gang branch's). Measured (dev build, `Traps.*`): the trap step 0.11-0.24 us a tick on
  average for the tower's 3 blades (at most 30 us), the server's 0.0002 ms (at most 0.0134 ms); the blades leave a
  window of 66 ticks (turn 1) and 42 ticks (turn 2); a strike pushes the feet 1.45-2.21 m; a crumbling block drops a
  standing player 83 ticks after it stood on it. Not built: pressure plates, goblins hurt by traps, tells by sound and
  dust (`[trap-2]`). The land golden hash moves (buildHash).
- **The view distance in a session (2026-12-11):** built, reviewed by an assistant,
  not by the owner; owner check 75. The owner: "graphical changes such as render distance doesn`t work it saves param
  but fog on same distance". A session client kept a 48-chunk window whatever the setting. Now it takes the setting,
  at most the server's limit: `Welcome::maxWindowChunks` (protocol 35), the widest window the server's sim zones hold
  with a lone zone's 12 chunks of room (`net::MaxClientWindowChunks`: the zone window less 24). The world session
  (`zone_window` 72) holds 48, so the live server keeps 92 m and the settings row says `(server limit 92 m)`; a session
  file with `zone_window` 88 holds 64 (124 m). A server clamps a peer's window to its limit in the leash and the zones.
  The window is built once, so the change applies at the next join (offline at the next start, as before). The other
  Graphics settings were checked: each applies at once, offline and in a session. Measured on the world map at the
  plaza (this PC, headless): 48 chunks 3126 store slots, GPU sum 2.54 ms; 64 chunks 6423 slots, 2.67 ms; the
  structure lights the session client makes since [tower-2d] cost nothing measurable (GPU sum 2.51 ms with them,
  2.57-2.59 ms with `--no-land-lights`). [design/game-ui.md](design/game-ui.md) "Settings".
- **[tower-2d] the floorless summit tower (2026-12-10, branch `feature/tower-harder`):** built, reviewed by an
  assistant, not by the owner; owner check 66. The owner played the decks on the live build: "Summit tower is bad, make
  it floorless, maybe like big spiral stairs with broken segments, moveable elements as traps", and "everything stays
  black" inside. Now one open shaft of 20 x 20 m with a spiral stair of two turns to the walkway (28.125 m), nine
  sections: the first turn teaches (a sliding stair, Dash over 7.5 m, Updraft beside a 6.875 m ledge, Rising Spire stairs
  up a 3.375 m wall, a Rising Spire bridge over 8 m), the second is puzzles.md's trial line (the sliding stair as a
  wave, Meteor Leap over 9.75 m and 3.5 m up, Dash x 2 over pits of 8 m and 7 m, Updraft x 2 under the walkway). No section
  uses Permafrost Climb (the owner remakes it into Ice Peaks). The sliding stairs are the first moving
  trap: six `Portcullis`-kind granite slabs that slide into the wall on a 5 s cycle (a slab sliding in is a ghost: who
  stands on it falls), planned with the building doors and driven by `sim::DoorSet` from the tick, each segment sent
  30 ticks ahead; no wire change. A fall hurts (at most 25), never kills; none from the first two sections.
  `SummitTower.TrialMarginsHold`: the wave's window 1.0 s, Meteor Leap 1.14 x its gap, Dash 1.17 x, the last Updraft's hover 0.8 s. Light: the open top, 13 sconces with torches, and the
  session client now makes the land structures' lights (it made none: the cause of the black tower on the live server).
  The HUD: `TOWER N/9: SPELL [key]` and a how-to line, `TRIAL N/9: SPELL` on the second turn. The old decks and trial
  lines: history/summit-tower/floors-2026-12-10.md. Blades and crumbling blocks: `[trap-1]` above. Not built: gusts
  (`[trap-2]`), riding (`[phys-6]`). The land golden hash moves (buildHash).
- **[land-8] foundations (2026-12-09):** built, reviewed by an assistant, not by the owner; owner check 64. The
  owner: "make general rule structures follows terrain, or build realistic support platform". Every land structure
  with a floor (11 kinds) takes its floor from `landbuild::Builder::Foundation`: the middle of its footprint's ground,
  or 0.75 m under the highest point when that is higher; a `Crag` terrain pad cuts and fills the footprint and a margin
  to it with 45-degree grass banks; a fill over 0.75 m becomes a platform with a sheer dry-stone (or log crib) rim and
  steps to each door. Before, every floor was the footprint's lowest ground in a pit with a sheer bank: on the world
  map the ruined hall was dug in 1.40 m, the tower stump 0.81 m, houses and the burned row up to 0.70 m; after, at most
  0.68 m (hall), 0.40 m (stump), 0.33 m (houses), no air under any floor (the bench's new `footings` check: 857 defects
  before, 0 after on the 2072 runs of `--bench all`; the fort's preset defects are as before). Golden hashes and buildHash change (old clients cannot join). land.md "Foundations".
- **Gesture-free (the playtest of 2026-12-10, "barricade wave 90% of time shows bad gesture" on stairs up a house):**
  the server refuses no gesture. `sim::FitGesture` fits the points (the first 16, pulled in to 31 m of the eye, the
  path cut at 24 m, the form made the spell's); a drawn wall with no ground under its line hangs from the line, and a
  Rise in the air starts at S's height; the bar's Barricade Wave keeps its samples on the line where there is no
  ground close under them. The caps stay: 16 m, the height, mana, the cast work budget, the conjured cap, the build
  ceiling, the spawn guard. No wire, rule or table change (`BadGesture` keeps its value, no longer sent). magic.md
  "Casting: mana, gestures and projectiles" ("Gesture-free"); owner check 76.
- **Molten Pour's aim (the playtest of 2026-12-10, "molten pour locked to one direction"):** fixed offline. A stream
  pulse in the offline game aimed at the last gesture's release point (the world origin before any cast), so every pulse
  went one way; it now aims along the stepped input's look, as the server does. The server and the sim were right:
  `Stream.APulseFollowsTheAim` and `Magic.AStreamPoursAlongTheClientsYaw` pin it (four yaws, aimed down and up). No
  wire, rule or table change. magic.md "The stream". The owner's windowed look: check 53.
- **Spell tuning after the 4-player playtest (2026-12-09):** built, reviewed by an assistant, not by the owner; owner
  checks 48 and 53. Molten Pour's stream is a jet: 96 voxels a pulse at 12 m/s for 6.5 mana (48 at 7 m/s
  for 8 before): 480 voxels and 32.5 mana a second (240 and 40), a reach of 6.2 m aimed level (3.75 m); half the pool
  pours 2.6 s, a pile 2.1 x 3.1 m of 855 knit voxels (219 voxels, 1.6 x 1.5 m before), and a full pool runs 5.4 s
  (3.8 s); a pulse costs 38 k visits of cast work (23.6 k). Permafrost Climb's rework was in the friends' and the live build; a floor
  hit laid the old sheet, and players aim at the ground in front of a wall: a floor hit 1.5 m or less from a wall's
  foot, along the aim or the stroke, now climbs the wall (`SpellDef::wallProbe`); the bar's hint says so. No wire,
  protocol or player-rule change; `SpellTableHash` changes (old clients cannot join a new server). Open: stream pulses
  aimed at one spot keep about half of their metal (each plans before the ones ahead of it land; a per-caster overlay
  would fix it). [history/magic/permafrost-climb-2026-12-14.md](history/magic/permafrost-climb-2026-12-14.md) "Permafrost
  Climb at a wall's foot (decided 2026-12-09)" (Ice Peaks replaced the spell) and [design/magic.md](design/magic.md)
  "The stream's mana and force (decided 2026-12-09)".
- **Open-world PvP and friendly fire (2026-12-09):** built, reviewed by an assistant, not by the owner; owner check 61.
  The owner's report: a Punch moved its caster forward and back and did nothing to the target. Causes: the open world
  had no damage and no enemies between players of no team, and a player who left the castle event kept team 2 on its
  client (the roster went to the event's members only), so it predicted its own Punch's shove and the server took it
  back. Fixed: the session key `pvp` (on in `world.session`): players of no team outside a party are enemies and hurt
  each other, the dead respawn at the village; a zone spares its caster and party (`Zone::spared`); the leaver gets its
  roster. Friendly fire: a team mate or a party member takes `friendly_fire` / 1000 of a player's area damage (default
  250, 0 = none), with no hit, attacker or credit. Protocol 31, player rule 10. [design/fight.md](design/fight.md)
  "Open-world PvP (decided 2026-12-09)" and "Friendly fire (decided 2026-12-09)".
- **[mech-4] building doors (2026-12-09):** built, reviewed by an assistant, not by the owner; owner check 62. Each
  doorway that a land structure cuts (house, longhouse, barn, chapel, farmstead, shepherd hut; 3 in 4 of the ruins)
  gets a hinged plank door that E opens (`sim::PlanBuildingDoors`, the size and the hinge side from the doorway and an
  integer hash). A `sim::DoorSet` builds the doors within 48 m of a player, at most 4 a step (every 10 ticks) and 32
  live, and takes away the ones past 64 m. The server keeps one set per sim zone; a broken door stays away until the
  idle regeneration heals its cell (G26 logs `Doors: ... built B`). Offline the game steps one set. The world map
  plans 21 doors; the bot run through the longhouse doors at the spawn: 13 passed, 1 not (a first press out of reach),
  door step at most 0.74 ms. No wire, protocol or player rule change. A door waits while a player stands within half
  its width plus 0.6 m (at least 1.5 m) of its doorway's middle. Open: overlapping zones each build their own copy of
  a door in the overlap; a broken door comes back only when its own regen cell is reset (a blast whose edits fell in
  the next cell leaves it away); the windowed look and feel is the owner's. mechanisms.md "Building doors".
- **Session sync fixes (2026-12-09, the owner's 4-player playtest on game a1638d1):** built, reviewed by an
  assistant, not by the owner. (1) Goblins: a player near them saw none, and was not hunted, when it played in another
  sim zone than the one that steps them (the starter cave lies 143 m from the village's middle, on the village zone's
  edge); now every player near the goblins sees them and every player the stepping zone's window holds is a target, and
  a death from a goblin of another zone stops the victim in its own zone's physics (the review found it).
  `WorldZones.EveryPlayerNearTheGoblinsSeesThemWhateverItsZone`; characters.md "Goblins in sim zones". (2) Wildlife
  ([amb-5]): herd cells and closed-form plans from the region's seed and the session's time, butterflies from cells,
  the other players scare animals too; every client shows the same animals in the same places, flights and deaths stay
  each client's own. `Wildlife.TwoClientsShowTheSameAnimalsWhereverTheyStandAndWheneverTheyJoined`; ambient.md
  "Wildlife". (3) Mage colours: the own figure started red (team 2) and kept it in a sandbox, where the others drew it
  gold; now one rule for the own figure and the others' (`SessionGame::FigureTeam`), checked by G16 across its two
  clients. No wire, protocol or player rule change. Open: a party has no colour (only its members know it); the
  windowed look of the herds and the goblins in the cave is the owner's (owner checks 52 and 58).
- **[ui-1] the hotbar, the spell wheel, the clean HUD and the settings tabs (2026-12-09):** built, not reviewed by the
  owner; owner check 60. A hotbar of 5 slots on keys 1-5 (the mouse wheel steps through the 5 only) and a hold-C wheel
  of 8 sectors per page (FIGHT / BUILD; time not slowed; 1-5 bind the lit spell, saved) replace the 16-slot bar; the
  old keys stay as `number_keys = classic`. The HUD keeps the minimap, a vitals panel, the hotbar, the crosshair and
  one context prompt; the key hints and the mode panel move to the settings page's Controls tab. The settings page
  has four tabs (Graphics, Controls, Audio, Gameplay) and graphics presets Low (the default, the old values) /
  Medium / High / Ultra: render scale up to 200 %, fog and sky detail, the offline view distance 92-124 m. Client
  only: no wire, protocol or player rule change. Costs: game-ui.md "Graphics presets and their cost". Not done: items
  on the hotbar (the session's view distance came on 2026-12-11, the entry above).
- **The live world server's end and three border bugs (2026-12-09, branch `feature/server-crash`):** built, not
  reviewed by the owner. (1) The server ended its session when a spell's op met a chunk its sim zone had not loaded
  (a carve under the floor or over the top of the full-height window, or into a moving zone's loading strip). A
  zone's world now makes all-or-nothing edits (`voxel::World::SetWholeEdits`): rows outside the window are left out
  (no machine holds them), and an op that meets a chunk not loaded inside the window changes nothing and is not sent
  (`Server: an operation ... refused whole, not sent`); an island search that meets one only counts. (2) A Dash or a
  Meteor Leap refused after its move started (Outside at the edge) still costs its mana; player rule 9 caps a fall at
  55 m/s, gates the player over its step's sweep and stops the feet 24 m over a full-height window's build ceiling.
  (3) The castle event zone loads within 200 m (was 300 m: the village kept it loaded and the zone budget leashed
  players), only with room left for one more player zone, and gives its slots to a player's new zone when unused;
  the owner block's flag `kLeashed` (protocol 30) shows a HUD line while the leash holds the player. (4)
  Shared areas (open-world.md "Shared areas"): `RosterEntry::area` (protocol 30) names each player's sim zone; the HUD
  says when another player leaves or rejoins the own area, and the minimap keeps every player (on the rim when far, a
  ring when apart). Open: the first crash's exact op is not proven (the new warning names the next one); the HUD
  lines are unchecked in a window (owner check 59).
- **[amb-1]..[amb-4] the ambient world (2026-12-08):** built, not reviewed by the owner; owner checks 55-58. A
  20-minute day (sun from the east, the moon at night with the exposure up to 2.4x), stars and one cloud layer in the
  composite pass's sky pixels, seeded weather in 6-minute slots (clear, cloudy, rain, fog; snow above 90 m and by
  flag) with rain and snow particles near the camera, and rabbits, deer and butterflies in forests that flee from the
  player and from blasts and die in a blast. All of it is client presentation from the session tick and the region's
  seed: no wire field, no protocol or player rule bump; `FrameUniforms` gains `skyLayer` and `skyClouds`. Flags
  `--time-of-day`, `--weather`, `--wildlife`, `--sky low|high` (the cheap sky, one cloud octave, is the default; fog
  medium or high picks the detailed one). Cost (m, the Windows PC, a sky view): composite +0.00 to +0.03 ms cheap,
  +0.03 to +0.04 detailed; rain spawn 0.001 ms, wildlife 0.013 ms a frame; UHD 620 cheap sky up to 0.15 ms on a cloudy
  night (e; owner check 56 measures it). Still animals follow the ground under them (sampled every 0.5 s). Since [amb-5] every client shows the same animals (above). Open: the editor's sun is overwritten each frame by the clock; the
  day length is an engine constant; no verify gate runs the ambient scripts. [design/ambient.md](design/ambient.md).
- **Molten Pour's pour (2026-12-08, the owner's week plan item "a more realistic molten metal spread"):** built, not
  reviewed by the owner; owner check 53. On open ground and slopes the server runs the pour grid (`sim::RunPourGrid`,
  integers only): 960 voxels from the Flow's landings over 0.8 s, metal that runs downhill past its yield, a film left
  behind, heat lost faster where it is thin. Flat ground holds a thick puddle; a slope a thin, long tongue; a dip
  fills on the way. A hollow still fills level, now from the bottom up. The cells land in 4 slag bands by arrival and
  set in up to 4 groups by heat (the crust from about 1 s, the core 4.2 s after the landing); each band heats what
  it touches (timber kindles, iron and knit glow hot). Protocol 29 (the stream flag on the spell byte), no player rule
  bump; `SpellTableHash` changes and the cast goldens are re-pinned. On the bar Molten Pour is now a stream (the owner, 2026-12-08: "pour metal stream
  from player on RMB hold with active mana drain"): while RMB holds it, the Charge level with Molten Pour's spell byte and
  `sim::kStreamSpellFlag` makes the server (and the offline game) cast a 96-voxel pulse from the hands at 12 m/s every 12 ticks (`sim::StreamPulseDue`),
  6.5 mana each since 2026-12-09 (48 voxels at 7 m/s and 8 mana before), so a full pool pours for 5.4 s; too little mana makes the stream dry until RMB is released. The
  lobbed pour stays in the advanced mode. Open: no liquid look while it runs (slag ids appear band by band); the
  stream's look is the pulses' glowing flights; a watcher also sees the caster's charge rune. A pulse is about 6 ops, so
  a streaming player adds about 30 ops a second (four of them wrap a client's 1024-op ring in about 9 s, lesson L12): not
  yet run in G17 / G19 with streaming bots.
  [design/magic.md](design/magic.md) "Molten Pour's pour (decided 2026-12-08)".
- **[chr-5] characters remade (2026-12-08, the owner's request):** built, reviewed by an assistant, not by the owner;
  owner check 52. 12 bones (forearms, shins, a cape) with rest poses (the goblin's hunch); parts sculpted from rounded
  blobs, tapers and cones (`vortex.voxel:sculpt`); players are mages (a pointed hat, a robe, a cape, trim in the team
  colour, a rune, a staff); villagers show their trade; goblins have big ears, a hooked nose, long arms and a club.
  New walk, run, idle, cast, charge, hit, die and swing clips, a lean into a start and a cape on a spring.
  The staff stays upright in every clip. Far figures (beyond 35 m, the owner's choice; `--figure-detail M`) draw 7
  parts at half the resolution, with no cape or tool. Presentation only: no wire, rule or protocol bump. Cost (m,
  Windows PC, 40 mages 7-21 m away): +0.74 ms GPU near, +0.54 ms on the far path, +0.23 ms with the old figures.
  Open: the pointed hat's box is the largest cost (a tighter hat part would cut it); not measured on the UHD 620.
  [design/characters.md](design/characters.md) "Far figures", "As built".
- **Longer walls and sloped bridges (2026-12-08, the owner's week plan items 4 and 5):** built, not reviewed by the
  owner; owner check 50. A drawn Barricade Wave wall reaches 16 m (10 m before; 90 mana at most), Rising Spire's stairs
  and bridges 16 m along the slope, the gesture path 24 m on the server (12 m) and 20 m in the client's sampler (it
  drops inner points when full). A Rise over a gap between two heights (no steeper than 0.75) makes a knit ramp, flush
  with each bank and walkable (steps of 0.25 m at most); a stroke up a block with no gap still makes stairs. No
  protocol or player rule bump; `SpellTableHash` changes. Open: the tapped wall stays 4.5 m; the G23 yard has no sloped
  bridge row (unit tests only). [design/magic.md](design/magic.md) "Longer walls and sloped bridges".
- **[world-5] idle regeneration (2026-12-08, the owner's week plan item 6):** built, not reviewed by the owner; owner
  check 51. On a world server with `idle_regen` (120 s on `world.session`), a cell of 8 x 8 chunk columns with no
  player near for the idle time gets its edited chunks back from the generator (out of the modified map and the edit
  store, made again in a zone that holds them); bodies at rest and ropes there go; the castle's dome is left to the
  castle's reset. No message, no protocol or player rule bump. G26 now wants the precasts healed. Cost (m, Windows
  PC, G26): 30 chunks in 4 cells, at most 3.63 ms in one tick, 3.4-5.6 ms a cell; the scan under 0.02 ms. Open: offline play does not heal (by design); bodies on pristine ground in a loaded zone stay; a destroyed village
  door is not made again. [design/open-world.md](design/open-world.md) "Idle regeneration".
- **The Fireball and LMB, the hands (2026-12-08, the owner's week plan item 2):** built, not reviewed by the owner;
  owner check 47. Spell 9 on a tap or a part charge is the Fireball, the basic spell (a 50 m/s ball, Heat and a small
  blast on its arrival, a 20 splash with Burning 1 s, 5 mana); a full charge (RMB held 2 s) was the Meltdown Beam
  until 2026-12-09; now it is an overcharged Fireball ("The overcharge (2026-12-09)" above).
  Spell 9 is FIGHT slot 1 and the default selection. LMB is the hands (pick up, lift, drag, throw); it never sends a
  lone Cast edge. No protocol or player rule bump; `SpellTableHash` changes. Open: the bots, drills and the siege tool
  still use the server's blast on the Cast button; a cast call for the Fireball; ropes and items on LMB (designed only).
  [design/magic.md](design/magic.md) "The Fireball and LMB, the hands", [design/mechanisms.md](design/mechanisms.md)
  "LMB, the hands".
- **Punch and Permafrost Climb, reworked (2026-12-08, the owner: "they dont work"):** built, not reviewed by the owner;
  owner check 48. Permafrost Climb at a wall lays a column of ice ledges (4 m on a tap, 5.2 m at a full charge, one
  every 0.75 m, alternating sides; a Rise stroke sets the start and the height); a floor keeps the sheet. Punch reaches
  4 m (was 2.5) and shoves 16 m/s to 4 m. [design/magic.md](design/magic.md) "Punch and Permafrost Climb, reworked".
- **[mech-2] session part, [mech-3] siege kit, [mech-5] climbing, rope tool, team locks, crush (2026-12-08):** built
  and tested headless, not reviewed; protocol 28, player rule 8. Open: ladders, warding release, the beam drag, a
  two-client tether test, owner check 49 (climbing, the rope tool on T, the gatehouse winch, crush).
  [design/mechanisms.md](design/mechanisms.md#stages) rows 2, 3 and 5.
- **Playtest sound and light (2026-12-05):** built, not reviewed. Open: the owner's ear check of the cast calls and a
  windowed look at the ghosting. [design/audio.md](design/audio.md) "Cast calls", [design/perf.md](design/perf.md)
  "Lighting history".
- **Playtest fixes (2026-12-05), the zone leash and the remote charge rune:** built, not reviewed; owner check 45.
  [design/open-world.md](design/open-world.md) "Zones".
- **[castle-4]..[castle-7] the castle-finish work (2026-12-08):** built in part, not reviewed; owner check 46.
  Built: Forfeit, the held box judged where ops land, the gates' marks, cauldrons, the bell's marks, tunnel torches
  that go out, the event in `--siege-sim`. The siege gate is G30 (tier full); G2's and G3's jambs reach the
  passage. The castle guide (2026-12-09, after the owner's 4-player playtest): a marker and the map's `EVENT START`
  at the hall, lines in the dome that say how to start the event and why magic is off, the claim's prompt in the
  hall, and every portcullis up while the castle is open; owner check 68. Open: R3 to the sanctum, the well, the
  other doors, the defend bots' use of bars and cauldrons.
- **[castle-11] the castle on its hill (2026-12-10):** built, not reviewed. After the owner's "structures should
  adapt to terrain": each ward stands on its own terrace on the hill's flank (masonry retaining walls, no platform),
  every part keeps its design height over its ward, and the joints (walks, the walled ramp, the rock stair, a spiral
  above 8 m) are sized from the real levels; routes round the terraces (the north path, the berms).
  The structure bench's `face banked` check holds the walls free of the hill; the fort bench is clean on the world
  map. Open: the owner's windowed look (owner check 69) and more paths between the south terraces.
  [design/castle-siege.md](design/castle-siege.md) "The castle on its hill".

  First siege matrix (2026-12-09, `--siege-sim att:RN`, one attacker, unopposed, no loss, 18 000 ticks; every run
  `hashes equal`):

  | Route | Way in | Sanctum at | Blasts | Stairs | Casts that hit a body |
  |---|---|---|---|---|---|
  | R1 | G2's two portcullises and doors, the outer ward, G3 | 43.6 s | 31 | 0 | 0 |
  | R2 | stairs, breach 1, the ward, G3 | 29.2 s | 38 | 2 | 0 |
  | R3 | one flight up the east wall to the ward | not reached (held on the flight's top landing) | 0 | 2 | 0 |
  | R4 | the mouth stairs, breaches 1 and 3, stairs, the ward, G3 | 41.9-61.1 s | 89-96 | 2-5 | 1-2 |
  | R5 | breach 1, the tunnel, the undercroft | 15.9 s | 7 | 0 | 0 |
  [design/castle-siege.md](design/castle-siege.md#stages).
- **[castle-12] the hill falls to the castle in banks (2026-12-11):** built, not reviewed. After the owner's playtest of
  main `fe7820a` ("the castle does not adapt to the terrain"): where a terrace, a berm, a ditch, the apron, the camp or
  a road cuts into the hill, the hill falls to it in a bank (1 in 1 in earth, grass over dirt; 2 in 1 in rock) instead
  of a sheer face round a box dug into the slope. Each terrace edge carries its own bank; an edge that meets another
  ward stays sheer, and no bank reaches round its corner into that ward. The structure bench's new `hill cut sheer`
  check (under buried) holds it; the fort bench is clean on the world map. Open: the owner's windowed look (owner
  check 69). [design/castle-siege.md](design/castle-siege.md) "The castle on its hill" 8.
- **The keep's rock as a hill (2026-12-15):** built in part, not reviewed. The owner refused the keep's rock with sheer
  sides. The rock now falls to the land in ledges, a low wall follows its edge and closes the castle, and the neck ditch
  is gone. Open: the rock's west face over the core, slopes and steps between the wards, the keep's stepped base, a way
  for defenders onto the keep's wall. [design/castle-siege.md](design/castle-siege.md) "The castle on its hill" 9.
- **[castle-8] the castle event on the world server:** built in part, not reviewed. Open: the dome shell, the banner
  poles, the HUD line at the crossing, charges for members. [design/castle-siege.md](design/castle-siege.md#stages).
- **Magic rules of 2026-12-04 (charged casts, enemies stop spells, larger areas):** built, not reviewed. Open: a
  rewind of the targets for late inputs, the charge pictures. [design/magic.md](design/magic.md) "Charged casts".
- **[fog-1] fog stage 1:** built, not reviewed; owner check 42. Open: the UHD 620 measurement, the Thermal smoke and
  steam, the SIMD16 check. [design/fog.md](design/fog.md#stages).
- **[map-1] the map:** built, not reviewed; owner check 43. [map-2] waits for a server-held profile.
  [design/map.md](design/map.md#stages).
- **Casting looks:** built, not reviewed; owner check 44. [design/fx-budget.md](design/fx-budget.md) "Casting looks".
- **G27's east walker and prediction errors:** fixed, not reviewed. Open: a replay's first step after a restore can
  differ from the server's step; a fix bumps `sim::kPlayerRuleRevision`. [design/open-world.md](design/open-world.md)
  "Zones" (Transfer), [design/land.md](design/land.md) "Trees".
- **Film mode:** built, not reviewed; owner check 41.
- **The combat feel (damage edge, hit and kill markers, impact spread, the mumble):** built, not reviewed; the look
  and the sounds are the owner's. [design/fx-budget.md](design/fx-budget.md) "Combat feel".
- **[room-1]..[room-9] castle interiors:** built, not reviewed; [room-10] (measure and tune) open.
  [design/castle-interiors.md](design/castle-interiors.md#stages).
- **[castle-1]..[castle-3] Hollowkeep v2:** built, not reviewed. [castle-4]..[castle-7]: built in part (above).
  [design/castle-siege.md](design/castle-siege.md#stages).
- **[world-1]..[world-4] the world mode (no token, one moving zone, sim zones, merge and split, parties):** built,
  not reviewed; owner checks 35-37. [design/open-world.md](design/open-world.md#stages).
- **The drag:** built, not reviewed; the windowed feel is the owner's. [design/mechanisms.md](design/mechanisms.md)
  "The drag".
- **[town-1]..[town-9] settlements and the village ring:** built, not reviewed. Open: the game side (the sandbox out
  of the village, the windowed start on the plaza, scene lights from the plans); the mill.
  [design/settlements.md](design/settlements.md#stages).
- **[chr-1]..[chr-4] characters, villagers and goblins:** built, not reviewed; owner check 40.
  [design/characters.md](design/characters.md#stages).
- **Magic tuning of 2026-12-01 (regulation, fall damage, stronger bar spells, metal builds, the spell bar):** built,
  not reviewed; owner check 38. [design/magic.md](design/magic.md) "The owner's revision".
- **[land-7a] and [land-7c] the starter fill and the goblin dungeon:** built, not reviewed.
  [design/land.md](design/land.md#stages).
- **Structure bench and wayside structures:** built, not reviewed. [design/land.md](design/land.md) "Structure
  bench", "Wayside structures".
- **Status HUD and Firestorm Sweep's rework:** built, not reviewed; owner check 34.
- **Two session fixes of 2026-11-27 (a warmup joiner's first spawn, the headless drain):** built, not reviewed.
- **Siege at Hollowkeep:** built, not reviewed; owner check 33. [design/fight.md](design/fight.md) "Siege".
- **[spread-S2] fire in a session, more materials that burn:** built and reviewed; owner check 63. The server's fire
  goes out as `MapMask` ops (protocol 32); Pitchfall's pitch always burns out. [design/spread.md](design/spread.md)
  "[spread-S2]: fire in a session".
- **[spread-S1] fire offline:** built, not reviewed; owner check 32. [design/spread.md](design/spread.md) "Stages" S1.
- **[mag-1], [mag-3], [mag-4], [mag-5], [mag-7], [mag-8] spells in sim, mana and gestures:** built, not reviewed;
  owner check 31. Open from [mag-3]: the net test of a walk on an ice film. [design/magic.md](design/magic.md#stages).
- **[audio-1] audio first pass:** built, not reviewed; owner check 30. Open: new takes for 21 rewritten prompts (the
  game's `docs/product/sound-list.md` section 3.1). [design/audio.md](design/audio.md#stages).
- **[wp-7] M2a "first fight":** built and reviewed. Open: owner checks 21 and 22 (a windowed round, the taste check).
- **[wp-6] rules seam and net split:** built, not reviewed; owner check 20.
- **[wp-5] visible play boundary:** built, not reviewed; owner check 15.
- **[wp-4] frame-rate block A and settings:** built, not reviewed; owner checks 18 and 19.
- **[nat-R1] rendezvous and punch-through:** built, not reviewed. Open: the owner deploys the Worker and plays one
  internet session (owner check 17). [design/rendezvous.md](design/rendezvous.md#stages).
- **[nat-R0] NAT probe and pair test:** built; waits for the owner's pair results (owner check 16), which decide
  [nat-R2].
- **M1 acceptance:** the owner's windowed LAN run on stage 8's commits or a later pair
  ([two-PC guide](../../docs/two-pc-test-windows.md) section 6.5).

## Next

### Balance fix: the goblin chief and the mana delay (planned 2026-12-10)

The owner, 2026-12-10, verbatim: "plan increase size of goblin chief and x3 healts amout, and add new kind of enemies
is routing gang of thieves/smugglers, with different attack set and most of them is AOE like at goblin chief. BTW now
0.5 sec to kill chief, just spam fireballs, they too cheap and we need mana regen delay after use". Designed in
[design/enemies.md](design/enemies.md). First, before the play design below:

1. **[foe-1] The balance fix** (built 2026-12-10: "Now"; 2-3 d, one slot): the chief 1.5x larger (1.65 x 0.53 m) with 360 health; goblins
   take each spell's own damage (the flat 25 goes); mana comes back only 1 s after a cast, then ramps over 1 s; the
   Fireball costs 10 (then its charge curve: a tap 4 mana, a 2 s hold 12; the server's cast rate). No wire, protocol or player rule change; `SpellTableHash` changes. The chief's time to kill by
   one player goes from 1.0 s (6 Fireballs; 0.2 s with 2 Shatter Spikes) to 12.6 s with Fireball spam and 6-8 s with
   good play (enemies.md "Time to kill the chief").
2. **[foe-2]** the foe framework and **[foe-3]** the gang at a fixed camp: built 2026-12-11 ("Now"; protocol 33). Then,
   inside the play design's order: the rest of [foe-3] is **[foe-7]** (terrain ops, Blind, item counters, `--bot-gang`): built
   2026-12-17; **[foe-4]** roving: built 2026-12-16; **[foe-5]** loot: built 2026-12-16; **[foe-6]** tuning with [pz-6].

### Play design: puzzles, traps, interactions, structures, fog (planned 2026-12-10)

The owner's request of 2026-12-10, verbatim: "design volumetric fog, more structures, more physical
simulations/interactions, traps, harder Summit parkour, make it as quest game of applying right spells, deesign
puzzles as in Genshin Impact". Designed in [design/puzzles.md](design/puzzles.md), [design/traps.md](design/traps.md),
[design/interactions.md](design/interactions.md), [design/structures.md](design/structures.md) and the re-check and
stage 5 of [design/fog.md](design/fog.md). [pz-1] to [pz-4] built ("Now" names the rest that is). The recommended order (each stage one slot; efforts (e)):

1. **[pz-1] The device core and one shrine, offline** (3-4 d; built 2026-12-10, see "Now"). Sensors, `Rune` and `Seal`, `sim::StepPuzzles`, the
   `rune-pair` template and its solvability test, `--puzzle-run`. No wire change. The first stage: small, GPU-free,
   testable, and every later stage builds on it.
2. **[site-1] The tally shrine** (3-4 d): built 2026-12-10 (branch `feature/site-shrine`; owner check 73). Land
   plans only, no shared files with [pz-1]; [structures.md](design/structures.md) "The tally shrine (`[site-1]`, as
   built)".
3. **[eye-1] The light floor** (1-2 d; the owner's second request of 2026-12-10: "design higher minimal light for
   night and dark location as caves, maybe as eye light adoptation delay in shader", [design/exposure.md](design/exposure.md)):
   composite and settings only, no shared files with [pz-1]; built 2026-12-10 ("Now"); then **[eye-2] eye
   adaptation**, built 2026-12-10 ("Now").
4. **[pz-2] Devices in a session and the first set**: built 2026-12-15 ("Now"; protocol 37).
5. **[trap-1] Cycles, `Drop`, `DamageCause::Trap`**: built 2026-12-13 ("Now"); `Jet` moved to [trap-2].
6. **[pz-3] Quests and progress**: built 2026-12-15 ("Now"; protocol 38).
7. **[ascent-1] and [ascent-2] The summit tower as a quest: seals and timed elements on the spiral's trial turn**
   (5-6 d), after `feature/tower-harder` merges.
8. **[fog-5] Puzzle fog** and **[eye-3] dark chambers** (3-4 d), after the review of [fog-1] and its UHD 620 numbers (owner check 42).
9. **[pz-4] More kinds of puzzle**: built 2026-12-16 ("Now"). **[site-2] with [pz-5]**: built 2026-12-17 ("Now"). [phys-1],
   the scale: built 2026-12-17 ("Now"). Then **[trap-2]**: spikes, slits and blades (about 3 d).
10. **[phys-6] Riding moving mechanisms**: built 2026-12-17 ("Now"). Then **[ascent-3]** the moving platform and the
   combined storey (3-4 d).
11. **[trap-3], [site-3], [phys-2], [phys-3], [phys-4], [site-4], [site-5]**: disarms and trap rooms, beacons and
    bridges, zones and buoyancy on bodies, thin ice, burning bodies, mines, cave chambers (about 22 d).
12. **[fog-2], [fog-3]** with the re-check's changes (the moving sun, weather fog, the skip rule); **[phys-5]**'s water
    after [spread-S4]; **[pz-6], [trap-4]** tuning after the owner plays.

### Land detail (planned 2026-12-15)

The owner's request: "every small thing road, rocks, pebble, grass, mointain relief, ground voxel, biome specific
embient ... pay attention to small details and cheap realistic terrain". Designed in
[design/land-detail.md](design/land-detail.md). `[ground-1]`, the ground colour map (gradients and soft borders, colour
only), is built: the client bakes it from the land map and the composite pass blends natural ground into it;
`--no-land-tint` is the cheap path. `[ground-7]`, the relief (gullies, ledges, outcrops, swales, dunes), is built in the
generator and fades out round everything planned, so no structure moves. With it came tufts, pebbles and stones, and
ragged road edges. Still to do, efforts (e):

1. **[ground-2] The calm far slope** (2-3 d) and **[ground-3] A mood for each biome** (3-4 d): colour only.
2. The rest of **[ground-4] Covers, [ground-5] Small things, [ground-6] Roads** (6-8 d): the cover scores, fields of tall
   grass, leaves and roots, ruts and drains.
3. **[ground-8] The mark on the player** (2-3 d); `[ground-9]` is optional.

### The look (review of 2026-12-17)

The brief: one clear look of our own, in the world and in the UI. [design/render-style.md](design/render-style.md) holds
the review and the owner's decision after 3 prototypes: the world's picture stays as it is, and the HUD takes the
"Slack" look (no panels, bars of 10 small voxels, text with a shadow, loose voxels as markers). Part 1 is built
(`HudCanvas::VoxelBar`, `HudStyle` owns the look; owner check 96). Still to do: every colour literal of the UI code into
`HudStyle`, team marks beside the colour, the minimap. Open with the owner: the mine's blue light by day (a fault).

### The goblin mines (planned 2026-12-15)

The owner's request: "reworking goblins cave to mines with huge rooms, scaffolding, miners staff, good visual style of
location"; then "weak gamedesign of location, corridor small rooms, no note that this was mines, no story of location".
Designed in [design/goblin-mines.md](design/goblin-mines.md). Efforts (e):

1. **[mine-1] The halls and the timber:** built ("Now").
2. **[mine-2] The look and the story:** built ("Now").
3. **[mine-3] The miners** (3-4 d), after [pz-2].
4. **[mine-4] Dangers and sound** (2 d). Then [site-4] uses the same parts.
5. **[mine-5] The maze under the mine:** built ("Now").

### Cleanup and optimization tour (planned 2026-12-07)

Approved by the owner on 2026-12-07, started with P0 and D1: [design/cleanup.md](design/cleanup.md) "Plan" (documents D1-D3, refactors R1-R8, measured
performance items P0-P4; about 50 agent-hours without P4). Behaviour-preserving steps first, one branch each.

### Open and partly built (state of 2026-11-30)

1. **Fire in sessions.** [spread-S2] (2026-12-09) runs the fire on the server; the S3 collapse comes with it (the
   step's site checks). Not built: the Kindle key (G) in a session, fire presentation (S5: flames, smoke, sound).
2. **Online gaps found by the offline-online audit (2026-11-27).** Not built: game sounds in the session client
   (`GameAudio` is not in `src/Session.cpp`); ropes and the playground castle's log trap on the server; the F3 overlay
   in sessions; the spell name and the refusal note in the session's spell panel; the client's own projectile drawn
   at the Spell edge (today it waits one round trip for `CastFx`); the Hollowkeep template in `land.session`.
3. **A session to explore the map.** The whole map (3.2 x 2.4 km, 800 x 600 chunks) is larger than
   `sim::kMaxRegionChunks` (512). A 1 km square loaded in 76 s (m) and overflowed the server's chunk store (58 140
   dense chunks against about 58 000 slots, `sim::kMaxRegionStoreSlots`). An 800 m square is the next test; it was
   stopped before it ended. Recommended: an `explore.session` of about 800 m around the village, Hollowkeep and the
   cave, sandbox mode.
4. **Builds for older CPUs.** An AVX-only CPU (Intel Xeon E5-2670 v2) cannot run any build: the start-up check exits
   4. A test build with Jolt's `USE_AVX2`, `USE_FMADD`, `USE_LZCNT` and `USE_TZCNT` off ran on that CPU (2026-11-27);
   it needs a preset, the configure check and `CpuCheck.c` made to follow the flags, and a check that its physics
   agrees with the AVX2 builds in a session.
5. **`Land.BakeGoldenHash` fails on Linux.** Its synthetic island uses `sin`, `cos` and `atan2`, which differ
   between C libraries; the real map bakes the same on both since the `PlaceSite` clamp fix. A libm-free test island
   changes `kLandBakeGoldenHash` and so the build hash: do it with the next protocol change.
6. **GPU choice.** `graphics::DeviceConfig::preferredGpu` exists but no setting or flag sets it.
7. **Not run on `llm-tasks`:** `verify.sh full --ci` and the soak since [mag-3]; the `-Werror` ci build after the
   structures merge; reviews of every stage marked "built, not reviewed" in "Now"; owner checks 30-34 (windowed).

The older work queue (its full text and the placement reasoning) is in
[history/roadmap/now-log-2026-12-07.md](history/roadmap/now-log-2026-12-07.md). Its open items, in this order:

1. **[wp-8] Fight measurement + fx-budget 1-2 + 10 clients:** built ([llm/wp-8.md](llm/wp-8.md) cards 1-7), not
   measured or tested yet. [design/fx-budget.md](design/fx-budget.md#stages) 1-2.
2. **[mech-1] Door and gate:** offline and session parts built ([llm/mech-1.md](llm/mech-1.md) cards 1-11), not
   reviewed. Open at card 11: small corrections at a door and for carrying bots, auto-drops of carrying bots,
   `tools/session-check.sh` with two bodies still moving at its end; owner check 25.
   [design/mechanisms.md](design/mechanisms.md#stages) row 1.
3. **[mag-2] First playable spells:** designed. [design/magic.md](design/magic.md#stages). 6-9 d (e).
4. **[si-2] Impacts with crush damage:** designed. [design/shred.md](design/shred.md) "SI-2 - impacts (inertial
   contact)". 7-11 d (e).
5. **[wg-W1] Stamped village:** designed. [design/worldgen.md](design/worldgen.md) "W1: a stamped village,
   offline". About 1.5 weeks (e).

**Side task, any time:** Windows reproducibility. The owner's report (toolchain, shell, `git status` / `git diff`,
golden-test output; about 30 owner-minutes), a `windows-clang64` preset, `.gitattributes`, a one-page build guide.
0.5-1 d (e). [Review](../../docs/history/reviews/project-review-2026-11-17.md) "Side task".

## Later

In rough order:
- The rest of magic ([design/magic.md](design/magic.md), "Stages"; it follows [mag-2] and [si-2], not W1): [mag-6]
  presentation and tuning. None needs spread S4.
- Hollowkeep v2 and its siege event ([design/castle-siege.md](design/castle-siege.md), designed 2026-12-01, the
  owner's request): [castle-1]..[castle-4] (the twin-crag site, the gate sequence, weak spots and the secret tunnel,
  the siege simulation with gate G29) need no protocol change ([castle-4] built in part on 2026-12-02: the walk, the pilots and `--siege-sim` work; on 2026-12-08 R2 reaches the sanctum unopposed and the siege gate is G30; R1, R3-R5 do not yet; castle-siege.md "Bots"); [castle-5] interactions (built in part on 2026-12-02: 5 door leaves, 3 bars with the Locked rule, 48 prop spots, tunnel torches; on 2026-12-08: cauldrons, the bell's marks, tunnel torches that go out), [castle-6] the event rules
  on the fixed session (the hall claim, spawn points inside and round the castle, tickets; protocol 25; built in part on 2026-12-02;
  the open parts built on 2026-12-04 with protocol 27: the claim and tickets on the wire, the HUD lines, the held castle box,
  attacker sides beyond 2, the spawn choice, the leave rule, Abandoned and escaped defenders; castle-siege.md "The event
  rules as built"; Forfeit built on 2026-12-08; open: the siege gate's opposed runs),
  [castle-7] the siege compass (protocol 25; built in part on 2026-12-02; the wall bays, the through-line test and the
  breach mark for its opener built on 2026-12-04; the gates' marks and the bell's marks on 2026-12-08), [castle-8] the walk-in event on the world server (built in part on 2026-12-04, no protocol change: the event zone, the hand-over at the band, rules by zone, the dome guard, the reset in place, `--castle-drill`; the dome shell, the poles and the HUD line are open; castle-siege.md "Entry: walk in from the open world") after [world-2b2]
  and [world-3] are merged, [castle-9] after [mech-2]'s session part, [mech-3] and [mech-5], [castle-10] tuning.
  27-35 d (e) for [castle-4]..[castle-8].
- [si-1] objects break under their own weight and [si-3] re-checks away from casts, after W1 (shred.md SI plan).
- [mech-4] placement (building doors are built, "Now") and [mech-2]'s cosmetic strands, cut halves and `--rope-stress` (mechanisms.md; [mech-2]'s
  offline and session parts, [mech-3] and [mech-5] are built, "Now"); [spread-S2]..[spread-S6] fire in a session (a
  protocol bump), collapse from fire, liquid, presentation, tuning (spread.md).
- Frame-rate block B: [perf-L1] (= lod.md stage 1 = [vd-4] distance budgets) is built for lighting and instances
  (2026-12-07, cleanup.md P4; the owner reviews the look and measures the UHD 620); its debris and particle part and
  [perf-H1] half-resolution lighting (perf.md) are not.
- [audio-2]..[audio-4] (audio.md): the fight's sounds in a session, occlusion, spells and the castle.
- [shred-2] / [shred-3] crumble profiles and fracture (shred.md); M2b's characters and training dummy; [net-9] the on-demand server world and
  1 km zones (behind M2, owner decision of 2026-11-11); [vd-5] exact visibility flood (memory); M6 ([vd-6] / [vd-7]
  LOD levels and presets, Windows and CI); M7.

Engine backlog (no order):
- **Scene:** emitter component, transform hierarchy, contact events per entity, entity save / load, a spatial index
  for `QueryBodies` (it tests every body).
- **Physics guard:** parked objects stay static bodies while the game runs (save and unload them with their chunks
  once entities serialise); a chunk that gains terrain keeps its old collider for the few frames of re-cooking, so a
  body can sink into fresh voxels; characters are held by `sim::StepPlayer`'s `HasCollider` gate, not by the guard,
  and nothing keeps colliders around a character the camera has left; bodies touching a chunk whose faces a brush or
  spell keeps uncovering wait for the stroke to pause.
- **Editor:** undo / redo, a voxel brush for objects, scale gizmo and snapping, file dialog, reusing or freeing
  palettes (every import adds one of 256 GPU materials), entity save / load ("Save world" saves terrain only when
  `EngineConfig::world.saveDirectory` is set; the game sets none), pausing the simulation, picking entities without
  a body, inspector edits of motion type, name and material, a material editor.
- **World:** clip-map LOD cascades ([design/lod.md](design/lod.md)); palette-compressed or brick-sparse chunk payloads
  (chunks are dense, 37 KiB); water beyond the animated sky-reflecting surface (ARCHITECTURE.md 5.7: no refraction,
  flow, terrain reflections, foam; water next to a crater stands as a wall; an enclosed water
  surface lit only by local lights still reflects sky colour); transparency; biomes, structures and ore veins, a
  data-driven material and generator description (worldgen.md); background saving and save-format versioning.
- **Rendering:** reflections (metals keep 65 % diffuse instead), volumetric light shafts, bloom, depth of field;
  shadowed, lit particles; multi-bounce diffuse light; upscaling better than bilinear; shader width on Intel
  (`INTEL_DEBUG=fs`: `lighting.frag` about 3400 instructions with 9 spills and `gbuffer_world.frag` compile 8 wide
  only; getting them 16 wide is untried); textured materials.
- **Gameplay foundations:** voxel-part rigs, skeletal animation, IK; impact and break sounds per material (ids
  reserved); input action mapping and rebinding, gamepad navigation, Unicode / TTF text, textured widgets, in-game
  chat; double-precision physics for worlds far from the origin.
- **Tooling:** GCC / MSVC builds (only Clang is tested), CI with tests and a headless validation render,
  image-comparison tests, the CPU reference renderer `tools/cpu_render` (planned, not started).

## Playable today

- **Offline** (`./build/Shredborne`): walk 3.8 m/s, run 7, jump 4.6, first / third person, fly; LMB blasts a 1.2 m
  hole, E drops a crate, Esc opens the pause menu; F1 editor, F3 debug overlay. Terrain, crates and the plaza's
  buildings break; a tower falls on the shot that cuts it free, or when its neck is too thin for its weight. 0.125 m
  voxels, 92 m view radius.
- **Sessions** (`vortex_server` + `Shredborne --connect HOST[:PORT]`; no token since [world-1]): players walk together and see each
  other (gold-torso figures); every hole is the server's, one round trip after the click; crates and large pieces
  are shared server bodies, small rubble is each client's own. Regions: `playground.session` (96 m) and
  `arena250.session` (250 m, bare terrain). Played by the owner over a LAN, Linux host and Windows client, on
  2026-11-17.
- **Fights** ([wp-7]): `duel.session` (2v2 deathmatch, first to 5) and `felling.session` (a tower per team; fell the
  enemy's crown); health, charges, kills, 3 s respawns, one round; teams in blue and red. Offline practice:
  `Shredborne --practice [--bots N] [--mode deathmatch|felling]` against fighting bots. Played headless only (the
  owner's windowed round: owner check 21).

## Not a game yet

One round per session and no matchmaking (M2a); sound is a first pass (no fight sounds in a session, no occlusion,
no music); settings are only render scale, vsync, mouse speed, FOV, the play-bounds curtain and five volumes (no key
rebinding); no character animation (one static figure model). A 5v5 has never run (the most so far: 4 bots and a game client in the soak); the GTX 1650 has
never been measured.

## State

Tests: **1966** in ctest: 1958 GoogleTest cases (9 disabled measurements), `CpuCheck.RefusesAMissingFeature` and the
game's `CpuCheck.GameRefusesAMissingFeature` (CMake scripts), `Tools.LocksAndInstallLive` (`tools/selftest-locks.sh`),
`Tools.DocCheck`, `Tools.DocCheckSelftest`, `Tools.SessionCheckVerdict` and `Tools.VerifyAssertions` (WP2's checks
and their self-tests), `Tools.RendezvousWorker` (the rendezvous Worker under `node --test`, registered when `node` is
found), none needing a GPU (the ENet and relay ones use UDP on 127.0.0.1). The owner's windowed checks and their results: [owner checks](../../docs/owner-checks.md).

| Area | State | Gaps |
|---|---|---|
| Build | Pinned dependencies, Vulkan headers fetched, shaders compiled to SPIR-V at build time; presets dev / debug / release / ci (-Werror on engine and game); `tools/build.sh` under build locks; `VORTEX_GRAPHICS=OFF` builds the GPU-free part without a Vulkan loader; BuildInfo (`Build:` line, `--version`); start-up CPU check (exit 4); live server from `tools/install-live.sh`'s copy. | Only Clang tested; no CI; the Windows CPU-check path unverified. |
| Core | Logging, job system, profiler, input state, RNG, command line. | |
| Game UI | Play mode locks the mouse (pointer lock on Wayland, grab on X11) and looks without a button; Esc pause menu. HUD without ImGui (`vortex.core:hud`, one instanced draw after tone mapping, 5 x 9 bitmap font): crosshair, minimap, vitals, hotbar and spell wheel ([ui-1]), menu with a tabbed settings page, session panel (`fps / cpu / gpu`). Settings page from the pause menu (`[wp-4]`, `vortex.core:settings`): render scale, vsync, mouse speed, field of view, play bounds (`[wp-5]`), kept in `~/.config/shredborne/settings.txt`. The fight HUD (`[wp-7]`, `src/FightHud.cpp`: health, charges, hit marker, damage flash, kill feed, round banner, Tab scoreboard, death screen). ImGui only for F3 and F1. | Windowed behaviour (the settings page with a real mouse included) confirmed only by the owner; no key rebinding, gamepad, TTF text, chat. |
| Voxel world | Streaming window of sparse 32^3 chunks; generation on workers; edits with material hardness; region files for the offline game and editor (record the voxel size, refuse another). Full-height window -48..128 m that follows x / z; column pass for sky and rock; buried chunks Packed (RLE, no slot); build ceiling at 128 m. | Chunks dense (37 KiB); no background saving. |
| Terrain | Built-in generator (hills, mountains, beaches, sea, caves, trees), `IWorldGenerator` for custom ones; voxel size a world setting, 0.125 m default and the only size the game supports; content and debris thresholds keep their metre size. | Biomes, structures, ore veins (worldgen.md). |
| Ray queries | One traversal for GPU and CPU (`shaders/shared/trace.glsl`), world + objects through a BVH. | |
| Objects | Voxel models shared between instances, collider boxes, mass from material density. | |
| Scene | `vortex.scene`: EnTT entities (transform, voxel body, rigid body, point light, lifetime); destroying one frees its body and chunk slots; GPU-free (`Vortex::Sim`). | Emitter component, transform hierarchy, contact events per entity, spatial index, entity save / load. |
| Destruction | `sim::Blast`: integer carve; islands searched on a cell graph cached per chunk (face flood inside a +-96-voxel flood box), one `Detach` per island of 8+ voxels, one `ClearMask` for smaller ones; a max-flow load check releases what its bonds cannot carry (integer strengths per material); object damage (`Scene::Damage`), impulses. `Engine::PresentBlast`: particles, local rubble, flash. Rubble lifetime by size (15 / 20 / 30 s), caps 192 small, 48 bodies, 600 store slots. | No impact damage (contact events never drained: [si-2]); objects not load-checked ([si-1]); no re-checks away from casts ([si-3]); windowed falls not confirmed by the owner. |
| Import | MagicaVoxel `.vox` read / write, glTF voxelisation. | |
| Physics | Jolt behind an engine interface, fixed step, character moved by `sim::StepPlayer` (restorable for replays); terrain colliders streamed and requested by moving bodies; bodies without a ready (or not yet re-cooked) collider frozen with their velocity; a parked body woken when its edited ground gets a collider. | Guard gaps under Later. |
| Particles | CPU pool with emitters, voxel collision, presets. | Pool of 8192, blended particles sorted every frame, additive ones not; fight cost unmeasured ([wp-8]). |
| Renderer | Ray-marched G-buffer (primary rays end at the edge-fog radius), ray-traced sun shadows, AO, emissive voxel light, point lights, temporal accumulation, fog (presets off / low / medium / high: stage 1 adds the sun lobe, a ground mist and 8 blast-dust puffs in composite, [fog-1]), particles, TAA, tone mapping; headless screenshots; validation-clean on the UHD 620. Present mode FIFO_RELAXED / FIFO / IMMEDIATE by preference, 3 images; per-pass GPU timers with `upload`, the `Perf:` line. | perf.md stages 1-3 built: M0, P1, G1, G2; block B next (L1, H1); P1's windowed result is the owner's; reflections, bloom, shadowed particles. |
| Editor | `vortex.editor` (F1): fly camera, selection with translate / rotate gizmo, inspector, terrain brush, primitives, `.vox` / glTF import, environment / render / profiler / world panels; tool logic unit tested. | Editor list under Later. |
| Simulation | `sim::Simulation`: world, physics, terrain colliders and scene on a numbered fixed tick; `sim::WorldOp` / `ApplyOp`; `sim::Blast`; the rules seam `vortex.sim:rules` (`sim::AimAction`, `sim::ResolveAction`: every cast, server and offline; [wp-6]); no renderer or window. The fight's rules `vortex.sim:combat` ([wp-7]: damage, charges, lives, teams, the round, Felling's tower). | Crush damage waits for [si-2]; spells for [mag-1]. |
| Sessions (M1) | Networking stages 0-8 built, reviewed and committed ([design/networking.md](design/networking.md), "Stages"). `vortex.net` over ENet: server-authoritative terrain operations, predicted movement, replicated bodies with NetIds (2 new per tick, 64 awake, 256 live), joins by chunk sync, a moving 48-chunk client window on every region whose window is not exactly 48 chunks (the playground sees 88 m, [wp-5]), the play bounds drawn as a curtain with an edge hint ([wp-5]), hash and entity checks with repair, server terrain mode; `vortex_server`, `vortex_bot`, `tools/soak.sh`, `tools/session-check.sh`. Owner LAN run 2026-11-17 (stage 7b's commits): "seamless". | M1 acceptance (owner's LAN run on stage 8 or a later pair); the play-bounds curtain's look confirmed only by the owner (owner check 15); 5v5 never run; the arena walker's 1.49 s quiet p99 unexplained; the arena walker's 150 s still stretch in G19 of 2026-11-22 unexplained (trees on its line were only a contributing weakness; the walk line now names the next one's surroundings, and the walker's verdict fails one over 20 s); pacer on a slow lossy link (M6); re-sent chunks for a walker (memory); bodies frozen awake count against the cap; a server body that never sleeps (creeps about 1 mm/s) holds a soak bot's drain open: G17 fails intermittently with `drain did not hold again` (known flake since 2026-11-17, 2 of 5 runs on 2026-11-24; measured values 2026-11-24); Windows build not reproducible. |

## Performance and measured values

UHD 620 laptop (8 threads), 1280x720 output, 768x432 internal, optimised `dev` build (-O2 -g; CPU timings before
2026-11-12 are -O0). GPU rows from 2026-11-12 to 2026-11-22 describe the renderer
before `[wp-4]` (2026-11-23: G1 + G2 took 2.6 ms off the far view, 0.4 ms off the near one). (m) measured, (e) estimate. Where to save frame time: [design/perf.md](design/perf.md).

| Date          | Measure                                                                                                                                                                                                    | Value                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              | Source                                                                                                   |
| ------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ | -------------------------------------------------------------------------------------------------------- |
| 2026-12-16 | [swim-1] a player's step in water (a shared Windows PC, not the UHD 620; `Swim.CostOfTheStep`, dev build) | On land 3.4 us without and 3.5 us with the water read; at the surface 2.4 us, under water 2.6 us. 2 bots swam 300 m each across the lake with 5 % loss and 40 ms delay: 0 corrections (m) |
| 2026-12-15 | [water-2] the view under water (the same Windows PC, not the UHD 620; headless 768x432, 1200 frames, 120-frame medians, the better of 2-3 runs) | From air: no change (lake gbuffer 0.77 before, 0.74 ms after; lighting 1.37, 1.32 ms). Under water gbuffer + lighting: shallow lake 4.1 ms (`--no-water-depth` 2.2), up at the surface 1.9, deep 2.3, flooded cave 4.9 (the same cave dry 3.3). CPU 8-12 us a frame in a lake, 41-65 us in a cave with 8 lamps; 1.7 MB of GPU memory. [design/water.md](design/water.md) "Cost" |
| 2026-12-14 | [water-1] the bed through the shallows, and the shader review (the Windows PC's "Intel(R) Graphics", not the UHD 620; headless 768x432, 1200 frames, 120-frame medians, 2 clean runs each) | `--camera lake` (60 % water) against `--no-water-depth`: gbuffer +0.02-0.05 ms, composite +0.00-0.01 ms, lighting 0; G21 views with no water: gbuffer +0.00-0.01 ms. Review candidates against the unchanged shaders (far / near lighting 0.65 / 2.05 ms): one trace call site 0.93 / 2.86 ms, `textureGather` history 0.66 / 2.07 ms, no step counter gbuffer +0.07 / +0.09 ms: none landed. Near lighting split (estimates): sun shadows 0.43 ms, ambient ray 0.6 ms, light shadows 0.13 ms. [design/water.md](design/water.md) "Cost", [design/perf.md](design/perf.md) "Shader review of 2026-12-14" |
| 2026-12-10 | [eye-2] eye adaptation (the Windows PC, not the UHD 620; headless 768x432, `--land assets/world`, `--eye-adaptation`, one run each) | `GPU luma` 0.02 ms at noon, 0.03 ms in the exposure step, 0.00 ms off; CPU step 3.2 us mean; exposure noon x1.0, night valley x2.4, unlit night cave x3.6 (screen mean 0.079), guard room by day x2.2 (m) | [design/exposure.md](design/exposure.md) "Cost on the UHD 620" |
| 2026-12-10 | [eye-1] the light floor (the Windows PC, not the UHD 620; headless 768x432, `--land assets/world`, 400 frames, against `--light-floor 0`, 3 runs) | screen mean: night valley 0.215 (0.195 without), unlit night cave 0.048 (0.007 without); `GPU composite` at `--camera cave` 0.25-0.34 ms with the floor, 0.24-0.33 ms without: inside the noise of a GPU shared with other worktrees (m); under 0.01 ms (e) | [design/exposure.md](design/exposure.md) "Cost on the UHD 620" |
| 2026-12-09 | [spread-S2] fire in a session as masked ops (the Windows PC, not the UHD 620; `VortexSimTests` / `VortexNetTests` `Spread:` lines, one run each) | S1 test house: 160 steps, 328 ops, 34 193 B, at most 755 B a step; session planks slab (12 x 2 x 12): 304 ops, 8 913 B, at most 140 B a step, server step 0.46 ms avg, 0.97 ms max (m) | [design/spread.md](design/spread.md) "[spread-S2]: fire in a session" item 9 |
| 2026-12-08 | [amb-2] / [amb-3] / [amb-4] the sky layers, rain and wildlife (the Windows PC's "Intel(R) Graphics", not the UHD 620; headless 768x432, `--camera=-1,61,65,-0.241,0.35` about 60 % sky, after the window filled, 120-frame medians, 3 runs) | composite 0.06 ms before; cheap sky (`--sky low`, default) noon clear 0.06, rain 0.08, night cloudy with stars 0.09 ms; detailed sky (`--sky high`) 0.09, 0.09-0.10, 0.10 ms; rain spawn 0.001 ms a frame, pool peak 1634 of 8192, particles pass 0.00 ms; wildlife update 0.012-0.014 ms a frame (max 1.1 ms on the first frames) (m). UHD 620 cheap sky 0-0.15 ms, detailed 0.15-0.20 ms (e) | [design/ambient.md](design/ambient.md) "Measured" |
| 2026-12-10 | [amb-6] the dragon (the Windows PC; headless 768x432, `--camera dragon` against `--dragon-unseen`, 120-frame medians, 3 runs) | lighting +0.05-0.08 ms, gbuffer within noise, composite and taa 0, in the chase view (15 % of the picture); CPU update 0.003-0.005 ms a frame, route built in 1.7 ms (m); from the ground about a tenth (e) | [design/ambient.md](design/ambient.md) "Measured" |
| 2026-12-10 | [amb-6] the rebuilt dragon, ten parts (the Windows PC under five other slots' load, passes 2-3x slower; the same A / B) | chase view lighting +0.30-0.32 ms, gbuffer +0.05-0.09 ms (the old model +0.13 ms and 0 in the same session); from the ground (`--camera dragon-ground`) none to see; CPU update 0.003-0.005 ms a frame (m) | [design/ambient.md](design/ambient.md) "Measured" |
| 2026-12-11 | [amb-6] the dragon's flight animation (`fx::DragonRigAt`; G31, the Windows PC under other slots' load) | CPU update 0.007 ms a frame, max 0.047 ms (0.003-0.005 before: the rig adds a few sines and two table reads); no GPU change (the same ten parts) (m) | [design/ambient.md](design/ambient.md) "Measured" |
| 2026-12-07 | Distance budgets of the lighting pass and the instance lists ([design/cleanup.md](design/cleanup.md) P4 = perf.md L1 = lod.md stage 1; the Windows test PC's GPU "Intel(R) Graphics", not the UHD 620; headless, 1280x720, G21's cameras, median of 3 runs each, `--no-distance-budgets` against the defaults) | far lighting 1.14 -> 0.55 ms (D = 50 m alone is worth 0.43, the far period 0.07, the caster prefix 0.01; no instance under half a pixel), near (`--camera probe`) 1.77 -> 1.71 ms; gbuffer, composite and TAA unchanged; the look: no AO and no point-light shadows beyond 50 m (m). UHD 620: lighting -2 to -3.5 ms far (e) | [design/lod.md](design/lod.md) "Distance budgets (lighting and instances)" |
| 2026-12-07 | The castle reset in place spread over ticks ([design/cleanup.md](design/cleanup.md) P1; the Windows PC, `world.session --land assets/world --clients 2 --client-window 48 --castle-drill --castle-reset-seconds 10`, in-process bots), before / after | one tick of 22.1 ms (the compass's fort plan 8.9, 29 chunks generated 7.8, the bodies 4.3 ms; P3: 16-21 ms) -> 30-31 chunks over 9 ticks, at most 4 a tick, 3.2-5.1 ms in the worst reset tick, 13.5-24.4 ms in all; the reset is no longer among the ticks over 16.7 ms; the run's worst tick 59.5 -> 42.8 / 71.5 ms (streaming both, P0.2) (m, one run before, two after) | [design/castle-siege.md](design/castle-siege.md) "Time limits and the reset" |
| 2026-12-07 | Spell cast cost before / after the box bitsets ([design/cleanup.md](design/cleanup.md) P2; the Windows PC, not the UHD 620; G23's command, `Magic:` lines, median of 3 runs each) | Barricade Wave 0.942 -> 0.337 ms, Firestorm Sweep 0.682 -> 0.428, Rising Spire 0.299 -> 0.213, Rise stairs 0.180 -> 0.108, Rise bridge 0.136 -> 0.080; the 16 casts 4.16 -> 3.27 ms in all; the rest within the runs' spread (about 20 %). A last-chunk memo in `VoxelCache::Get` measured no gain and was left out (m) | [design/cleanup.md](design/cleanup.md) P2 |
| 2026-12-07    | Server ticks at 10 players and the castle event ([design/cleanup.md](design/cleanup.md) P3; the Windows PC, in-process bots)                                                                               | `fight10.session` 10 bots fighting, 30 000 ticks: 0.67-0.68 ms on average, p99 under 4 ms, at most 13.6 ms, 0 over 16.7 ms; the players phase 44 % of the tick time, snapshots 1.5 %. The castle drill on `world.session`: 0.20-0.22 ms on average, p99 under 2.5 ms, at most 22.6-38.0 ms, 4-5 ticks over 16.7 ms (the event zone made, the one-tick reset 16-21 ms, streaming) (m, two runs each)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                | [design/cleanup.md](design/cleanup.md) P3                                                                |
| 2026-12-07    | World server ticks, G27's command (3 in-process bots walk 1.5 km apart; the Windows PC, not the laptop), before / after ending a zone off the tick ([design/cleanup.md](design/cleanup.md) P0.1)           | worst tick 846.5, 703.8, 648.6 ms -> 137.0 ms; the zones phase at most 640-695 -> 21 ms; p99 under 13-16 ms both, 141-266 -> 171 ticks over 16.7 ms of about 30 000 (unchanged: streaming spikes, P0.2). Streaming is 79 % of the tick time (32 of 41 s) (m, one run each)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         | [design/cleanup.md](design/cleanup.md) "Measured"                                                        |
| 2026-12-01    | Point lights in the lighting pass, before / after the frustum selection (`graphics::SelectShadowedLights`, cap 32; headless, 1280x720, one run each)                                                       | UHD 620: dungeon (`--frames 2400 --goblins`) lighting 14.72 -> 13.05 ms, GPU sum 23.32 -> 21.68, frames over 25 ms 180 -> 75, lights 52 -> p50 12; village start (`--frames 900`) lighting 8.22 -> 6.59 ms, GPU sum 19.05 -> 17.43. Windows PC (Intel Graphics, not the UHD 620): dungeon lighting 3.32 -> 3.07 ms, village 1.91 -> 1.72 ms. Dungeon screenshots equal by eye on both devices (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  | [design/perf.md](design/perf.md) "Point lights"                                                          |
| 2026-11-27    | [spread-S1] the offline fire step on a burning house (the Windows PC, not the UHD 620; `Shredborne --headless --fire-demo --frames 3200 --camera fire-demo --after-fill`, 0.125 m, `Spread:` line, 2 runs) | 1.22 ms avg, 1.95-2.00 ms max per logical step (site checks not counted), at most 9-10 chunks stepped; fire out after 378 steps (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                | [history/spread/s1-as-built.md](history/spread/s1-as-built.md)                                           |
| 2026-11-26    | [mag-1] the four spells' cast cost (the Windows PC, not the UHD 620; `Shredborne --headless --validation --siege-matrix --after-fill --frames 2200`, 0.125 m, `Magic:` lines)                              | Barricade Wave: work 1654, 0.75 ms, 4 ops, 140 B, 1332 knit voxels; Updraft: work 680, 0.04 ms, 64 B, a 10 m column (lifted +10.18 m); Dash: work 664, 0.26 ms, 74 B, 7.90 m in 18 ticks; Punch: work 208, under 0.01 ms (the blow's island search runs at its zone tick, on the structure credit), 91 B, 224 planks voxels broken (m). The ms are the cast's wall time at T_run only                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              | [design/magic.md](design/magic.md) "Stages" [mag-1]; the game's `docs/verify.md`                         |
| 2026-11-26    | [audio-1] the sound set and its cost (the Windows PC, the 13 headless game runs of `verify.sh quick`, offline output)                                                                                      | assets 16.97 MB (256 sounds, 636 files, 1578 s; 16.53 MB and 1528 s after the owner's first listen: one step per footstep file, -4 dBTP; from 1694.5 MB of WAV takes); mixing 0.14-0.54 % of one core (up to 23 voices at once, 24-58 plays a run); main-thread `AudioSystem::Update` 0.008-0.028 ms (once 1.1 ms); the first play of a variant decodes it on the main thread offline: 2.5-4.6 ms (once 29.5 ms); decoded 0.6-4.0 MB a run. A device run decodes the sounds of every fight on miniaudio's job thread at the start instead, 18 MB of 16-bit PCM (e, from the files' lengths); the device thread's cost is the offline mixing cost (e) (m)                                                                                                                                                                                                                                                                                                                                                           | `build/verify/quick-20261126-105653`                                                                     |
| 2026-11-24    | G17 (`tools/soak.sh --short`, both regions) on the batch [wp-5] / [wp-6] / [wp-7]                                                                                                                          | 5 runs: 2 FAIL, 3 PASS. Both failures were `Bot: N FAILED: its drain did not hold again within 15 s of the leave word`: one server body stayed awake through the whole drain, creeping about 1 cm in 16 s (playground object 842 at (10.8, 8.1, 14.9), arena object 814 at (19.5, 4.5, -8.9)), so the bots' copies never got an `EntityRest`; a copy still moving differed from the server's by 0.05-0.11 m (sample timing, not a desync); terrain hashes and resting objects agreed. The first failure ran last in a loaded `full` run, the second alone on the pre-review tree; on the reviewed HEAD (engine `5b2c193`, game `ba5c851`) `verify.sh full --only G17` passed twice (202 / 192 s). The same symptom predates the batch: G19 of 2026-11-22 (WP2 tree) logged `the drain did not settle in 60 s: ... 1 copies not resting` before its drain held, and the soak of 2026-11-17 (`build/soak-o2`) failed the same way. Recorded as a known intermittent flake (a body that never sleeps), not chased (m) | `build/verify/full-20261124-000048`, `-003255`, `-003917`, `-074054`, `-074416`                          |
| 2026-11-23    | The cast path through the rules seam and the net split, before / after (drill: G11's command; walk: G13's; session-check: G16)                                                                             | drill: equal world hash `7cf265595fef59bf` at opSeq 3163, `Drill: freed` line and both `Entities: client N ... agree` lines in 2 runs before and 5 after; arena walk: equal `Drill: freed` line and world / sync-box hashes (`2f47611cfe48a298`), entity id hash `3f44ac910423721e`, in 2 before and 4 after (its end opSeq 770-775, end tick and awake count vary between runs of one build: timing); session-check `PASS` 2 / 2 before, 4 / 4 after, the walking client's corrections 1, 3 before and 2, 2, 6, 2 after, max error 0.063, 0.321 m before and 0.183, 0.467, 0.379, 0.100 m after (wall-clock ENet: its worlds differ run to run)                                                                                                                                                                                                                                                                                                                                                                   | [wp-6]                                                                                                   |
| 2026-11-23    | [wp-7] the fight: G22's command (`duel.session`, 4 fighting bots, 5 % loss, 40 + 0-30 ms) and `Shredborne --headless --practice`                                                                           | G22: team 1 won 5-4 by score at tick 6197 (Live from tick 126), 9 kills, 64 damage events / 1078 hp, 23 casts refused for no charge, 4 for dead, hashes equal, 33 s wall (Countdown took 22 s of it: the bots' joins); `Fight.ATwoVersusTwoBotMatchEndsWithAWinner` (loopback, flat field, first to 2) about 1.5 s. Practice (UHD 620, headless, 1500 frames): server ready 8.2 s with 1 bot / 18.8 s with 3; CPU frame p50 16.76 / p99 28.94 ms with 1 bot, 17.24 / 31.45 ms with 3; RSS at exit 748 MiB with 1 bot, 1385 MiB with 3 (every bot is a whole client world)                                                                                                                                                                                                                                                                                                                                                                                                                                          | [wp-7]                                                                                                   |
| 2026-11-23    | GPU composite, the play-bounds curtain 10 m ahead (`--camera 0,14,0,0,-0.15`, without / with `--play-bounds -48,-10,48,48`)                                                                                | first version (four wall tests per pixel): 1.06 / 1.23 and 1.08 / 1.25 ms (+0.17, over the 0.15 ms budget); with the inside-camera path (the ray leaves through one wall): 1.05 / 1.17 and 1.07 / 1.16 ms, **+0.09 to +0.12 ms** (m, headless, 700 frames, medians of the last 120, two runs each, on AC). Off (offline, or far camera without bounds): far-view composite 0.94 ms against G21's baseline 0.96                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     | [wp-5] card 3                                                                                            |
| 2026-11-23    | Playground session view radius                                                                                                                                                                             | 88.0 m (48 x 44 x 48 moving window; 56 m with the region's 30-chunk window before [wp-5]); store 5140 / 12 288 slots at the join (m, G16, both clients); G16 corrections 1 and 0, max error 0.102 m                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                | [wp-5] card 1                                                                                            |
| 2026-11-23    | GPU, far (`--camera=-1,61,65,-0.241,-0.55`), before / after `[wp-4]` G1 + G2                                                                                                                               | gbuffer 12.18 -> 10.62, lighting 6.63 -> 5.72, composite 1.00 -> 0.87, TAA 0.52-0.53, present 0.42, upload 0.00 ms: GPU sum 20.8 -> 18.2 ms (m, headless, 1200 frames, medians of the last 120 after the window filled at frame 272-283, two runs each, GPU at 1150 MHz)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           | [wp-4]: [design/perf.md](design/perf.md) "Stages"                                                        |
| 2026-11-23    | GPU, near (`--camera probe`), before / after G1 + G2                                                                                                                                                       | gbuffer 6.22 -> 5.96, lighting 8.86 -> 8.64, composite 1.58-1.60 -> 1.53-1.59 ms (m, same runs)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    | same                                                                                                     |
| 2026-11-23    | CPU frame (`Perf:` line, whole run, headless)                                                                                                                                                              | far p50 20.83 -> 18.19-18.25 ms, p99 22.91-23.12 -> 20.4-26.2; near p50 17.71 -> 17.24, p99 19.0-20.0; 1-17 frames over 25 ms and 1 over 33 ms per 1200-frame run (start-up and the window filling) (m). Headless the frame is GPU bound (fence wait p50 about 18 ms in 20)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        | same                                                                                                     |
| 2026-11-23    | Thread split, A defaults (7 job workers + 7 Jolt) / B `--job-threads 6 --physics-threads 2`                                                                                                                | GPU medians and CPU p50 equal; window filled far at frame 274-283 / 321-323 (5.0-5.4 / 5.9-6.0 s), near 267-272 / 310-311; `--fly` and `--climb` 0 unfilled columns and 0 unloads both; simulation p99 fly 2.89 / 1.65, climb 2.88 / 0.36 ms (m). Defaults unchanged (perf.md T1b)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 | same, "Why the windowed game can show 27 fps" item 3                                                     |
| 2026-11-23    | G21 GPU medians, run to run (4 runs)                                                                                                                                                                       | gbuffer and lighting within 0.05 ms; TAA 0.51-0.66 and composite 0.85-0.96 ms vary by up to 0.15 ms between runs (m): G21 judges them by +5 % **and** +0.10 ms, so a baseline recorded on a low run can fail a later one                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           | [wp-4] card 7                                                                                            |
| 2026-11-22    | `tools/verify.sh full --ci`, WP2 tree                                                                                                                                                                      | every gate passed: G12 preload 10.10 s, 48.5 MiB RLE; G11 join p99 9 ticks; G13 store at most 5457 slots, walk -118.1 to 122.0 m; G16 0 and 1 corrections, max error 0.000 / 0.070 m; G2 ran 740 tests (746 less the 6 disabled); `verify.sh soak`: G19 `PASS` (23 min) (m). On battery power the same day, G12's preload took 12.9-13.6 s in 3 runs: G12 is measured on AC                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        | [wp-2]: game [history/wp2/plan-2026-11-21.md](../../docs/history/wp2/plan-2026-11-21.md)                 |
| 2026-11-21    | G16 corrections, WP1 final tree                                                                                                                                                                            | alone, 3 runs: 2, 0, 5 corrections (walking client only), max error 0.179 / 0.004 / 0.229 m, server 3-6 late inputs a run (m). Beside G19 (the 35-minute soak sharing the 8 cores), 1 run: 2 corrections, max error 0.500 m, 42 late inputs: the walk's first ticks reached the server late (0.50 m, eight ticks' walk, along the walking direction on flat ground). Run G16 alone.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                | WP1 gate run                                                                                             |
| 2026-11-19    | G16 corrections (`tools/session-check.sh`, 2 clients each run)                                                                                                                                             | stage 8 (`430fde0` / `10197d2`, 5 runs): per run 2, 3, 2, 2, 3 corrections in all, max error 0.073-0.207 m; WP1 (walls, 12 runs): 4, 2, 2, 5, 2, 2, 1, 3, 3, 2, 3, 2, max 0.063-0.353 m; always one client of the two, 0 snaps (m). The gate was never "0 corrections" in practice. Cause (WP1 runs with the `Client: correction` line): only the walking client (slot 0), 27-37 m inside the play area, no wall met; an input that reached the server late (one run's server `Players:` line: 4 late inputs, 13 ticks that repeated a movement) leaves the server a tick behind: 0.063 m (one tick at 3.8 m/s) on flat ground, often at the walk's first ticks while the clock margin settles, up to a step (0.33-0.35 m vertical) where the path crosses a crater rim of its own casts. G16's bound: under 0.5 m, provisional.                                                                                                                                                                                   | WP1 review recheck                                                                                       |
| 2026-11-17    | GPU frame, session plaza (game client)                                                                                                                                                                     | gbuffer 10.37, lighting 8.96, composite 1.38, TAA 0.64, present 0.42 = 21.8 ms (46 fps ceiling) (m). Replaces CLAUDE.md's "about 21 ms (gbuffer ~8, lighting ~10, rest ~2.5)" and this page's "~9-11 / ~9-10 / ~2.5".                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              | review section 1 (`live.log`)                                                                            |
| 2026-11-12    | GPU, near (`--camera probe`), 0.125 m                                                                                                                                                                      | gbuffer / lighting / composite 6.22 / 8.88-9.23 / 1.97-2.33 ms (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 | [vd-3]: [history/view-distance/stage-3.md](history/view-distance/stage-3.md)                             |
| 2026-11-12    | GPU, far (`--camera=-1,61,65,-0.241,-0.55`, the peak over the valley), 0.125 m                                                                                                                             | 12.20-12.21 / 7.29-7.62 / 1.28-1.32 ms (m); about 21.5 ms with TAA and present                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     | same                                                                                                     |
| 2026-11-12    | Far gbuffer by voxel size (0.1 / 0.125 / 0.15 m)                                                                                                                                                           | 10.58 / 12.20 / 11.54 ms at view radius 73.6 / 92 / 110 m (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      | [vd-2]: [history/view-distance/stage-2.md](history/view-distance/stage-2.md)                             |
| 2026-11-12    | World window, 0.125 m                                                                                                                                                                                      | 48 x 44 x 48 chunks (192 m, -48..128 m), view radius 92 m with edge fog over its last 15 %; 5300-5600 dense and about 14 800 Packed (23-24 MiB RLE) once filled; store a/b 5314 near / 5632 far; fill 265-268 frames (5.3 s); 473 MiB GPU memory (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               | [vd-3]; this page before the rewrite                                                                     |
| 2026-11-12    | Generation                                                                                                                                                                                                 | about 1000-1100 chunks per worker-second at every voxel size; fill capped at 64 dense integrations per frame (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   | [vd-2]                                                                                                   |
| 2026-11-10    | Lighting features (at 0.1 m)                                                                                                                                                                               | sun shadows ~4.7 ms, AO ~5.9, emissive ~1.5 (m); off with `--no-shadows`, `--no-ao`, `--no-emissive`                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               | this page before the rewrite                                                                             |
| 2026-11-11    | HUD                                                                                                                                                                                                        | 0.01 ms, median of 120 frames, headless 1280x720 (play about 150 quads, pause menu about 70) (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   | same                                                                                                     |
| 2026-11-18    | Game client after a 10-minute fight (headless)                                                                                                                                                             | gbuffer / lighting 8.8 / 8.0 ms in the ruined plaza, 7.9 / 11.5 ms on the arena; HUD 177 quads (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 | [net-8]: [history/networking/stage-8.md](history/networking/stage-8.md) "Stage 8 measurements"           |
| 2026-11-17    | Owner, windowed                                                                                                                                                                                            | LAN session: 24 ms ping, 43 fps on the UHD 620 at the playground's 56 m radius. 2026-11-12, offline: 27 fps at a peak (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          | [history/networking/owner-runs.md](history/networking/owner-runs.md); review section 1                   |
| 2026-11-17    | Session client (owner's live server)                                                                                                                                                                       | join 1.42 s, 130.7 KiB; 10.7 corrections a minute, max error 6.3 cm, 0 snaps; RTT 27 ms; checks 0 mismatches, 2.20 ms max; store 2087 / 12 288 (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 | review section 1 (`live.log`)                                                                            |
| 2026-11-17    | Session view radius                                                                                                                                                                                        | 56 m on the playground (window 30 x 44 x 30), 88 m on the arena, 92 m offline (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  | review section 1                                                                                         |
| 2026-11-13    | Load check, `--neck-blast`                                                                                                                                                                                 | tower on a 2 x 2 neck released at 5.61x its cut (0.125 m); 2 x 11 at 1.04x; 2 x 12 stands (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      | [shred-4b]: [history/shred/stage-4b.md](history/shred/stage-4b.md); CLAUDE.md before the rewrite         |
| 2026-11-12/13 | Blast cost (quiet CPU)                                                                                                                                                                                     | island search 0.06-1.0 ms per cast incl. cold graph builds; load check 0.13-0.73 ms at a cached site plus up to 1.8 ms of builds at a cold one; in game 0.3-2.9 ms + builds up to 2.8 ms (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       | [history/roadmap/drafts-2026-11-12.md](history/roadmap/drafts-2026-11-12.md)                             |
| 2026-11-17    | Drill join latency (loopback, simulated clock)                                                                                                                                                             | p99 11 ticks for the bot playing, 4 for the joiner; over `--enet` (one thread for every bot) 15-75 ticks (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       | [net-7a]: [history/networking/stage-7a.md](history/networking/stage-7a.md); CLAUDE.md before the rewrite |
| 2026-11-17    | Server terrain mode                                                                                                                                                                                        | join 16.2-16.3 MiB on the playground, 40 MiB for the game's window on the arena, 0.8 MiB per window step while walking there; `TerrainAck` 0.67 KiB per step (was about 6.8); 1.2-1.3 ms on the server per terrain-mode step on average (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        | [net-7b]: [history/networking/stage-7b.md](history/networking/stage-7b.md)                               |
| 2026-11-17    | Check costs                                                                                                                                                                                                | game client 2.0-3.7 ms at most per check in three-process runs (about 0.3 ms of hashing); server 0.4-3.9 ms per peer and tick (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  | [net-7b] "Review of stage 7b"                                                                            |
| 2026-11-13    | Arena server preload                                                                                                                                                                                       | 9.6-10.4 s (gate 10 s), 48.5 MiB RLE, 463-488 MiB RSS (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          | [net-3]: [history/networking/stage-3.md](history/networking/stage-3.md)                                  |
| 2026-11-18    | Soak, event latency (5 % loss, 40 + 0-30 ms each way)                                                                                                                                                      | p50 0.09-0.11 s; quiet p99 0.58-0.79 s on plain links, 1.49 s (max 2.2 s) for the arena walker, 0.85-1.29 s behind 100 kB/s; at 1 % loss quiet p99 256-281 ms (the 250 ms target is met in-process, not over ENet) (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                             | [net-8] "Stage 8 measurements"                                                                           |
| 2026-11-18    | Soak, bandwidth per player in play (10 casts/s)                                                                                                                                                            | down 30.2-31.7 kB/s on the playground (events 22.7-24.5, state 6-8), up 1.85 kB/s; plus up to 45 kB/s of bulk for a player crossing the arena; unchanged re-sends 22.1 KiB/s for that walker (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   | same                                                                                                     |
| 2026-11-18    | Soak, server and clients                                                                                                                                                                                   | server tick p50 under 1.25 ms, p99 under 14 ms (everything on one laptop); join ticks at most 8.1 ms, 0 colliders; arena server 583 MiB, preload 10.2 s under load; client stores at most 5813 slots (7498 in terrain mode); corrections 0-38 a minute of play (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 | same                                                                                                     |
| 2026-11-17    | Build                                                                                                                                                                                                      | about 45 CPU-minutes for a full build; 482 MB of fetched dependencies (m)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          | review section 1                                                                                         |
| -             | GTX 1650; a 5v5 fight                                                                                                                                                                                      | never measured                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     |                                                                                                          |

## Direction

Decided with the project owner on 2026-11-10; the last five rows are later owner decisions.

| Topic | Decision | What it means for the engine |
|---|---|---|
| Structure | Session-based matches with automatic matchmaking and seamless joining; progression is global, MMO-like. The world is a set of region maps loaded separately (Albion Online style). | A dedicated, GPU-free session server per region instance. No endless world: a region is finite. |
| Players per session | Mixed by region type: small instanced maps and larger shared zones. | Player cap is a property of the region type; the design case for fights is 5v5 at about 10 casts per second. |
| Persistence | A region resets every session. | A region is `template + seed`; damage is a temporary edit log. Everything expensive (support graphs, coarse LOD, colliders of prefabs) can be baked offline per prefab. |
| World content | Procedural terrain assembled with hand-made prefabs by rules. Small arenas (about 250 m) and big zones (about 1 km) from the same generator. | Prefab format with baked data; rule-driven region generator; the server holds a whole region, clients stream a window. |
| Combat | PvP and PvE, PvP first. | Server authority, prediction and lag compensation from the first networked build. Monsters, AI and navigation come after PvP works. |
| Camera | First person. | Close-up voxel detail matters most; the horizon is visible. |
| Hardware | Playable on Intel UHD 620, tuned for a GTX 1650 at 60 fps. Windows and Linux clients, Linux server. | Every feature has a cheap path. View distance is a setting: 77 m on integrated GPUs, 150 m and more on discrete ones. |
| Destruction | Whole castles and cities can collapse. Large falling pieces are real (server-simulated, can crush); small debris is cosmetic and local to each client. Rubble fades after seconds. | The server decides which part of a structure is released and simulates a few large bodies; clients add particles and small pieces. |
| Network stability | Large-scale destruction is limited by game rules rather than by technology: bedrock (indestructible) materials, regeneration of locations, destruction costs. | Indestructible material flag in generation rules; a per-region destruction budget; a regrowth system that restores prefabs from their template. |
| Building | Only in fights: created matter is temporary. Medium-sized conjured objects to climb on or use as a shield. | Spell-created voxels and objects carry a lifetime; no free-form persistent building, no player housing. |
| Magic | Create matter, move matter, change materials, spreading fire, summoning enemies. | A data-driven spell system built from a few world operations (carve, fill, swap material, impulse, spawn). |
| Characters | Rigid voxel parts on a skeleton. | Reuses the object renderer; limbs can be separated. No skinned-mesh path. |
| Online services | Later; stubbed now. | The session server reads players and loadouts from a file and writes results to one. |
| Voxel size and view (2026-11-12) | 0.125 m voxels; the 92 m view radius is "the sweet spot" on the UHD 620: frame rate comes before more distance there. Furniture stays blocky world voxels; step height stays 0.35 m. | `voxel::kDefaultVoxelSize` = 0.125 m (view-distance.md). |
| Fun over realism (2026-11-16) | Fun gameplay with few bugs comes before realistic, synced rubble. The replicated piece threshold stays 0.512 m^3 (a crate breaks at its first hit). | Small pieces stay each client's own rubble; realism features rank below bug fixes, frame rate and feel. |
| Spread (2026-11-17) | Fire and liquid spread in lockstep, with no randomness; Claude implements it. | Integer rules stepped the same on every peer ([design/spread.md](design/spread.md)). |
| Magic spells (2026-11-21) | Every spell is a cast type (Liquid, Flame, Solid, Torrent) x an element (Metal, Thermal, Pressure, Frost, the owner's recommended 4th): 16 named siege spells with their tactical roles ([owner's concept](history/magic/owner-concept-2026-11-21.md)). | Four integer form operators (Flow, Plume, Pierce, Burst) x four element tables, no per-spell code; reach solved on the server and sent as ops; conjured matter is terrain with server-scheduled expiries; movement effects are zones announced ahead ([design/magic.md](design/magic.md)). |
| Repository contents (2026-11-21) | No LICENSE files and no licence sections; no third-party model in the repository (`models/frank.glb` deleted, no replacement); the Obsidian vault stays (the game's `00 Docs Map.md`, `.obsidian/` settings, one `[[...]]` nav line per document); web surveys live only in history. | Import tests and scripts make their glTF in code (`tests/support/GltfFixture.h`); `vortex_deploy_assets` copies shaders only; nav links name current files ([README.md](README.md) rules); [history/surveys/](history/surveys/web-survey-2026-11-21.md). |

## Milestones

### M1 - Networking skeleton
Goal: one server and two clients walk in the same region and see each other's destruction. Built: networking stages
[net-0]..[net-8] ([design/networking.md](design/networking.md), "Stages"); stage 5's two-machine run passed on
2026-11-17. Acceptance: the owner's windowed LAN run on stage 8's commits (Now). [net-9] (the on-demand server world
for 1 km zones) moved behind M2 by the owner (2026-11-11). Stage log: [history/roadmap/m1-stage-log.md](history/roadmap/m1-stage-log.md).

### M2 - Fight feel under authority
- **M2a "first fight"** ([wp-7], built 2026-11-23: [design/fight.md](design/fight.md)): server-side health and damage (blast falloff, falls, lava, leaving the play area),
  death and respawn at team spawns, two teams, cast charges, round timer and score, HUD (health, team, score, timer,
  kill feed), bots that fight, rules only on the server, offline practice as an in-process server. A Felling duel on
  the playground (one watch tower per side; releasing the enemy's top wins), team deathmatch as the fallback; one
  round per session (the server ends it, clients rejoin). Decided by us (review 6.2; the owner may veto): 100 HP, a
  blast does 60 at its centre and 0 at 1.2 m, friendly fire off, 3 s respawn (fight.md), 8 min rounds, 3 cast charges with one
  back every 1.2 s, the 15-tick cooldown kept as the burst limit. Owner taste check after the first playtest.
- **Fight performance** ([wp-8]): fx-budget stages 1-2 (measurement with `--stress-fx`, effect lights out of the
  ray-traced pass, queued and coalesced damage) and a 10-client run. Acceptance: 5v5 with 10 casts per second holds
  60 fps on a GTX 1650 and does not fall below the idle frame rate by more than a fixed margin on the UHD 620; server
  tick p99 under 16.7 ms. LOD stage 1 ([design/lod.md](design/lod.md): distance budgets for lighting, shadow casters,
  debris and particles) is frame-rate block B.
- **M2b**: spell framework (data-driven casts - the four forms Flow, Plume, Pierce and Burst - producing world
  operations, zones, damage, impulses and effects; lag-compensated hits); conjured matter (temporary walls and
  medium objects with a lifetime, climbable, usable as cover): [design/magic.md](design/magic.md) [mag-1], [mag-2] and
  [mag-4];
  characters from rigid voxel parts with skeletal animation, a training dummy.

### M3 - Collapse of buildings
Built: the cell graph per terrain chunk ([shred-4]) and the load check ([shred-4b]): terrain that its bonds cannot
carry falls as ordinary `Detach` operations. Next: [si-2] impacts with crush damage, then [si-1] (damaged objects
break under their own weight; collapse.md stage 1, the anchored part of an object stays static) and [si-3]
(re-checks away from casts) - [design/shred.md](design/shred.md), "Structural integrity plan (2026-11-17)".
Structures stamped into terrain ([wg-W1]) let castles and towers larger than 12.8 m (an object tops out at 128^3
voxels, collapse.md) fall by the same check. Stability rules: bedrock
materials, a per-region destruction budget, regrowth of prefabs from their template when no player is near.

### M4 - Region generator
[design/worldgen.md](design/worldgen.md): the server plans an integer `RegionPlan` and every side stamps it into
chunk generation (pristine towns, no join bytes); building kits from real-world traditions, standing proven by
construction rules; stages [wg-W1]..[wg-W6]. Setting and story: the game's
[docs/world/setting.md](../../docs/world/setting.md). Prefab library with baked data, rule-driven placement, region
types (arena about 250 m, zone about 1 km) with player caps, spawn points and bedrock layers; editor work aims at
prefabs and rules, not at painting maps. Mechanisms stages 3-4 (siege kit; gates placed in W3 forts) belong here.

### M5 - Magic that changes the world
The owner's 16 siege spells, four cast types x four elements ([design/magic.md](design/magic.md): integer form
operators and element tables, conjured matter with server-scheduled expiries, zones in the movement rule; the first
slice [mag-1] / [mag-2] comes early, in M2b; Frost [mag-3] and Thermal [mag-5] deliver this milestone's material
changes). Moving matter (telekinesis, thrown pieces), material changes (freeze, melt, petrify), spreading fire and
liquid ([design/spread.md](design/spread.md): lockstep integer rules, no randomness, Claude implements it; S1-S6).
Summoning, which starts the PvE track: enemy AI and navigation on destructible ground.

### M6 - Reach and platforms
Far terrain level 1 (150 m) as a setting for discrete GPUs (view-distance.md stages 6-7, lod.md); later levels only
if wanted. Windows client: the owner built the game on a Windows laptop and played a LAN session against the Linux
server on 2026-11-17 (the probe chunks agreed); missing are a documented, repeatable build, the golden tests run on
Windows, and CI. The bulk pacer on a slow, lossy link (Wi-Fi) is measured here.

### M7 - Online services
Accounts, matchmaking, global progression, seamless transfer between regions; replaces the session file from M1.

## Owner decisions pending

From the review, section 6.3, with the recommended answer:

1. Push and branch policy: a standing OK to push verified stage commits (or to a private backup remote); stage and
   wip branches; tags per accepted stage; merge `engine-rewrite` into `main` at M1's end.
2. CI on the public engine repo (needs pushes): yes, Linux build + tests and Windows goldens, $0 on standard runners.
4. The Windows report (about 30 minutes), before M2a's protocol bump: `clang --version`, `cmake --version`, the shell,
   `git status` / `git diff` of both repos, and the output of
   `VortexCoreTests --gtest_filter=Terrain.*:Materials.*:ChunkHash.*:WorldHash.*`.
5. Windowed check results: which of the 14 checks passed on 2026-11-17 (Linux and Windows); later the WP4 windowed
   run before and after. Filled once into [owner checks](../../docs/owner-checks.md).
6. Looks: render scale 0.5 against 0.6, the flash out of ray-traced lighting, later H1; from screenshot pairs, 0.6
   until chosen.

## Open questions

Settled by the recommended answer when their stage starts (owner's standing rule), unless the owner answers first:
- Player caps per region type (M1 is accepted on a 250 m arena; owner answers in networking.md "Owner decisions").
- Regrowth rules: what regrows, how fast, visible or only when unobserved.
- How much the client is trusted (anti-cheat depth) for PvP.
- The largest conjured object, and the limit of conjured matter per player: for spells settled in
  [design/magic.md](design/magic.md) (6 000 live conjured voxels per player, 60 000 per region); conjured objects
  (bodies) stay open.
- Per design: [shred.md](design/shred.md) (both "Open questions" sections), [fog.md](design/fog.md),
  [mechanisms.md](design/mechanisms.md), [spread.md](design/spread.md), [magic.md](design/magic.md), [worldgen.md](design/worldgen.md),
  [lod.md](design/lod.md), [fx-budget.md](design/fx-budget.md), [collapse.md](design/collapse.md) ("Open questions
  for the game"), [perf.md](design/perf.md) (settled by us in review 6.2), and the game's
  [setting.md](../../docs/world/setting.md) section 11.
