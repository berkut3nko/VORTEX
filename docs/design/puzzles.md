# Puzzles and quests: progress by the right spell

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[magic|magic]] · [[mechanisms|mechanisms]] · [[traps|traps]] · [[interactions|interactions]] · [[structures|structures]] · [[fog|fog]] · [[spread|spread]] · [[open-world|open world]] · [[land|land]]

| | |
|---|---|
| Status | Designed 2026-12-10. `[pz-1]` built 2026-12-10 (offline: the device core and the `rune-pair` shrine; "[pz-1] as built" below). `[pz-2]` built 2026-12-15 (devices in a session, five more templates; "[pz-2] as built" below). `[pz-3]` built 2026-12-15 (quests, the tally board, the save file, the second hint line; "[pz-3] as built" below). `[pz-4]` built 2026-12-16 (five more templates, the crate hatch, the fizzle; "[pz-4] as built" below). `[pz-5]` built 2026-12-17 (puzzles in the shrines and the ruins' cellars; "Placed in the world" below). |
| Decided | - The owner, 2026-12-10, verbatim: "design volumetric fog, more structures, more physical simulations/interactions, traps, harder Summit parkour, make it as quest game of applying right spells, deesign puzzles as in Genshin Impact".<br>- Us (this design, 2026-12-10): puzzles use the genre's well-known ideas (element switches, braziers, frozen crossings, wind, plates and weights, timed trials, a chain of seals that opens a reward). Every puzzle is ours: made of Shredborne's 16 spells, its voxel ids, its mechanisms and its land. We copy no other game's puzzles, names or look.<br>- Us: open questions 1-10 below are settled with the recommended answer when their stage starts, unless the owner objects. |
| Next | `[ascent-1]` (seals and keys at the summit tower): ROADMAP "Next", "Play design". |
| Open | "Open questions" 1-10, each with the recommended answer (settled for `[pz-1]`: [history/puzzles/pz-1-2026-12-10.md](../history/puzzles/pz-1-2026-12-10.md)). |
| History | - [history/puzzles/pz-1-2026-12-10.md](../history/puzzles/pz-1-2026-12-10.md): `[pz-1]` as built, the open questions settled, the decisions taken while building<br>- [history/puzzles/pz-2-2026-12-15.md](../history/puzzles/pz-2-2026-12-15.md): `[pz-2]`, the decisions and the review<br>- [history/puzzles/pz-3-2026-12-15.md](../history/puzzles/pz-3-2026-12-15.md): `[pz-3]`, the decisions and the review<br>- [history/puzzles/pz-4-2026-12-16.md](../history/puzzles/pz-4-2026-12-16.md): `[pz-4]`, the decisions and the review<br>- [history/puzzles/pz-5-2026-12-17.md](../history/puzzles/pz-5-2026-12-17.md): `[pz-5]` with `[site-2]`, the decisions and the review |
| Marks | **(m)** measured, **(c)** computed, **(e)** estimate; every (e) names the measurement that replaces it. Code read at engine `81b2fb1` (protocol 32, `sim::kPlayerRuleRevision` 10); the summit tower at slot1 engine `1f4487e`. |

Related: [magic.md](magic.md) (the 16 spells, "Readability rules", "Combos and counters": the states puzzles read),
[mechanisms.md](mechanisms.md) (the mechanism model every device reuses: an integer travel position on a timetable,
`MechanismMove`, links, `Warded`), [traps.md](traps.md) (traps are devices that hurt), [interactions.md](interactions.md)
(scales, buoyancy, thin ice, riding moving platforms), [structures.md](structures.md) (shrines and the other sites that
hold puzzles), [fog.md](fog.md) (mist chambers and warden lanterns), [spread.md](spread.md) (fire ids that braziers
read), [open-world.md](open-world.md) (zones, idle regeneration, parties), [fight.md](fight.md) (`DealDamage`), the
summit tower design on `feature/summit-tower` (`summit-tower.md`, stages tower-1 to tower-4).

## Decision in brief

1. **A puzzle is world state plus devices. The server decides.** A **device** is a mechanism
   ([mechanisms.md](mechanisms.md) "The model"): a kinematic voxel object whose travel position `p` is an integer
   function of a timetable. A **sensor** is a server-only test of a box in the world. When a sensor's condition holds,
   the server moves the sensor's device, exactly as a lever moves a portcullis. Clients get `MechanismMove` (16 B) and
   draw the result. Nothing a client computes decides a puzzle (R1).
2. **Sensors read state that already exists.** Voxel ids (burning, hot, slag, ice, rime, floe, knit, water), zones
   (`sim::ZoneSet`: Impulse, Lift, Shove), bodies (crates, rubble, loads) and players' feet. A spell solves a puzzle
   because of what it does to the world, not because a script asked for its name. So the combos of magic.md work in
   puzzles with no extra code: a Frost rune is lit by Flash Freeze, by Ice Peaks, or by Rune Trap's ice patch.
3. **The device tells the player the spell.** The rule of magic.md "Readability rules" 1 holds for devices: **the
   element is the colour and the material; the form is the shape.** A cyan basin (Flow shape) wants Frost poured or
   frozen into it; an orange chimney (Plume shape) wants Thermal that rises. Puzzles never need a text to be solved;
   the HUD adds words only as a hint ladder ("Readability").
4. **One protocol bump for the device kinds** (`[pz-2]`), none for sensors. Quest progress gets its own small message
   in `[pz-3]`.
5. **Puzzles cannot be blasted open.** Seals are `Warded` mechanisms. Shrine walls have a bedrock core like the summit
   tower's walls. A puzzle's sensors ignore what a plain blast does (carve and crumbs), so a blast is never the answer
   unless the puzzle asks for one (a Shatter seal reads rime first).
6. **Puzzle state resets with the land.** A solved shrine stays solved until idle regeneration resets its cell
   (open-world.md "Idle regeneration"). The player's own progress (tallies, quest steps) stays with the player.
7. **Every puzzle is proven solvable by a test.** Each template carries its solution as data. A VortexSimTests test
   solves it through `sim::CastSpell` and `sim::StepPlayer`, and fails it with no spells and with the wrong element.
8. **The summit tower becomes "The Ascent":** five spell floors, each with an easy learn line and a hard trial line,
   one combined floor, and the roof as the dragon arena behind a chain of floor seals ("The Ascent").

## The genre's ideas, made ours

| Idea | Our version | The spells that solve it |
|---|---|---|
| Element switch | **Rune**: a stone with a glyph in one element's colour and one form's shape; lit while its sensor holds | the element on the glyph, by any spell of that element that leaves the right ids or zone in the box |
| Lighting braziers | **Brazier**: an iron bowl of pitch-soaked timber; lit while burning ids are in its bowl; stays lit for its `holdTicks` (default 20 s) after the fire dies | Fireball, Pitchfall, Wildfire, Firestorm Sweep, Meltdown Beam; put out by any Frost spell (douse) |
| Freezing water to cross it | **Cistern crossing**: a channel of authored water (fixed level) too wide to jump | Flash Freeze (floe bridge, 15 s); a Rising Spire bridge as the dear answer |
| Wind that carries or pushes | **Vane** (a wheel that turns one step per Pressure zone that meets it) and **shafts** (a tall shaft where only lift reaches the top) | Updraft (lift), Punch (shove), Dash (impulse along the path) |
| Pressure plates, weights | **Plate**: a stone slab that sinks under a weight; weight from players, bodies and conjured matter | stand on it; drop a crate (Q) or carry one (LMB); lay a Barricade Wave or a Molten Pour pile on it (knit voxels weigh) |
| Timed trials | **Trial**: a start plate opens a seal for N seconds (`autoReturnTicks`); reach the goal before it closes | the movement spells: Dash, Updraft, Meteor Leap, Rising Spire |
| A chain of seals | **Vault**: a door with up to 8 required seals; it opens when every required seal is open | each seal's own puzzle |
| Restoring a mechanism | **Mould**: a socket that wants metal; fills as knit or slag voxels land in it | Molten Pour (a Flow fills a basin), Rebar Lance (pegs into an eye socket), Barricade Wave |
| Breaking a seal | **Shatter seal**: warded stone that breaks for good only while it is frozen | Frost first (Shatter Spike), then Punch or another blow |
| Burning a way | **Brush, web, plank barricade**: flammable ids that block a passage | Thermal; careful: fire spreads to the rope bridge you also need |
| Melting | **Old ice**: authored, permanent ice (`ice_old`) that holds a key or blocks a door | Thermal (Heat melts it); no blast and no Pierce goes through it |
| Light and dark | **Warden lantern**: a lantern that clears the mist chamber round it while lit ([fog.md](fog.md) "Puzzle fog") | Thermal lights it; Punch blows a gap in the mist for a few seconds |

## Devices

Every device is a mechanism. New `MechanismKind` values (wire format, protocol bump in `[pz-2]`):

| Kind | Motion and look | Range of `p` | Sensor | Output |
|---|---|---|---|---|
| `Rune` = 7 | no motion; the glyph's glow follows `p` | 0 dark .. 1024 lit | one sensor | a seal's `requires` |
| `Brazier` = 8 | no motion; the glow follows `p` | 0 .. 1024 | Heat in its bowl; Cold in its bowl puts it out at once (the douse) | a seal's `requires` |
| `Plate` = 9 | slide down 1 voxel (0.125 m), solid on its whole way | 0 .. 1 voxel | Weight on its top | a seal's `requires` |
| `Seal` = 10 | slide down into the floor (2.5 m in 1.5 s) | 0 shut .. max open | its `requires` list (fan-in) | none; a vault is a seal |
| `Vane` = 11 | hinge, turns 90 degrees per step | 0 .. 4096 (four steps, then on from 0) | each Pressure zone whose start tick is now and that meets its box turns it one step | a seal's `requires`, while it stands at its wanted step (`want`, 1-4) |

Other parts of a puzzle are existing kinds: `Door`, `Lever`, `Button`, `Portcullis`, `Drawbridge`, `Winch`. Traps add
their own kinds ([traps.md](traps.md) "Trap devices"); interactions add `Scale` ([interactions.md](interactions.md)).

**The wire carries what a client shows, never the sensor** (`[pz-2]`; the sensor stays on the server, so a client cannot
test one). A mechanism spawn of kind 7-11 or 17 (`Scale`) ends with a puzzle block of 2 bytes, plus 4 bytes per input of a seal:
- `look` (u8): `element` (bits 0-1), `form` (bits 2-3), `InOrder` (bit 4), `want` (bits 5-7: a vane's wanted step 1-4, else
  0). The client draws the glyph and the hint from it.
- `count` (u8, at most 8; 0 except for a seal) and one NetId (u32) per input of the seal's `requires`. The client
  counts the lit ones for the hint line.

**A seal's mode** is `All` (default) or `InOrder`. `InOrder`: an input may light only when every input before it in the
list is lit. A wrong order puts every input out (a visible reset, no damage). An input that was put out this way is
**spent**: it lights again only after its own condition stopped once, so matter that still lies in its box cannot relight
it at once. An input is always a sensor's device, never a seal.

**A timed device shows its end on the timetable.** In the last 3 s of its hold the server drives `p` from `maxPos` to 7/8
of it. A client (and the offline game) shows the lit glyph while `p` is at 7/8 of `maxPos` or more, and lets it pulse
while the newest target is below `maxPos`. So both show the same picture from the mechanism alone.

**Worn matter comes back.** Its bowl holds timber in the world (`fuel`, a box of `planks`). Fire burns it out and a blast
carves it. When the brazier is dark and its box held no fire for 2 s, the puzzle step lays the box full again as one
`FillBox` operation, which a server emits like any other. So a Fireball lights a brazier as often as the player wants.
The dais of a face comes back in the same way, because rime needs its stone. The ground under every device is bedrock: no
blast can deepen a pit or a floor past its sensor's box.

**Sensors** (`sim::Sensor`, in `vortex.sim`, GPU-free; server and offline only, never on a client):

| Sensor kind | Holds when (in the box, in world voxels) | Counts |
|---|---|---|
| `Heat` | burning ids (spread.md burn stages, pitch b1-b4), hot metal or slag: count >= threshold | voxel ids |
| `Cold` | ice, floe, rimed ids: count >= threshold | voxel ids |
| `Metal` | knit, knit_hot, knit_rimed, slag ids: count >= threshold | voxel ids |
| `Wet` | water or `knitwater_L` (after [spread-S4]): count of levels >= threshold | voxel ids |
| `Wind` | a zone of kind Impulse, Lift or Shove meets the box on this tick | `sim::ZoneSet` |
| `Weight` | sum in kg >= threshold: a player's feet in the box = 80; a body whose middle is in the box = the sum of its voxels' densities / the voxels of 1 m^3 (`sim::BodyWeight`, integer); conjured voxels (knit, slag, ice; no film) in the box weigh 1/8 of their density | players, bodies, voxel ids |
| `Presence` | a player's feet in the box (count >= threshold, default 1) | players |
| `Solid` | any solid voxel id in the box >= threshold (a plugged vent or a filled gap) | voxel ids |
| `Clear` | fewer solid voxels than the threshold in the box, by default none (a cut, a burned barricade, a melted block) | voxel ids |
| `Shatter` | threshold or more voxels that were frozen at the last test are gone now: matter that broke while it was frozen | the smaller of the lost frozen ids and the lost solid ids |

- **When a sensor is tested.** Not every tick. A voxel sensor tests when a chunk under its box changes
  (`World::ChunkRevision`, the island search's own trigger; the sensor keeps the last revision it saw). A `Wind` sensor
  tests every tick against the live zones (a few box tests; none without a zone). `Weight` and `Presence` test every 6
  ticks while the devices exist. Devices exist only near players, so an idle shrine costs nothing.
- **Box scans are small.** A box is at most 32 x 32 x 32 voxels (4 m); a scan reads the chunk's dense ids or its
  occupancy masks (Uniform and Empty chunks answer at once). At most 4096 voxels typical (a 2 m box), est. 4-10 us.
- **Integer and server-side only.** The result is a decision; it travels as `MechanismMove`. A sensor that reads a
  float (a body's position) quantises it first (`sim::Quantise`, as casts do), so offline and the server agree.

**The step.** `sim::StepPuzzles(simulation, tick)` runs after the spells and the spread step and before
`StepMechanisms`: tests the dirty sensors, drives the devices (one segment each), and
evaluates seals whose inputs moved. One hop stays the rule (mechanisms.md "Linked mechanisms"): a sensor drives its
device; a seal reads its `requires`. A seal never drives another seal's input.

## Where state lives

| State | Offline | Session (world server) |
|---|---|---|
| Device positions (lit, sunk, open) | the offline game's `Simulation` | the server's sim zone that holds the shrine; `MechanismMove` to clients; baselines for joiners |
| Device state away from players | kept in `sim::PuzzleStore` by site and device index (a few bytes each) | the server's `PuzzleStore`, one for the world (not per zone), so two zones never hold two states of one shrine |
| Reset | never in one run (offline has no idle regeneration) | when idle regeneration resets the shrine's cell, its store entries go too: the shrine is unsolved again |
| Quest progress, tallies, keys | `quests.cfg` in the game's settings folder | per player name on that server, in the file of `vortex_server --quests`; the message `QuestState` (below) |

Devices are built near players as building doors are (mechanisms.md "Building doors"). A `sim::DeviceSet` per sim zone
builds a site within 48 m of a player from the site's plan plus its store entries: one whole site a step (a seal needs its
inputs), at most 48 live devices. It takes the site away past 64 m. **One zone holds a site.** The zone that built it
keeps it while one of its players is within 64 m, until a player of another zone is nearer to it by 16 m; then the other zone builds it. The store keeps the full state of
every device (position, lit, spent, the last tick its condition held), so a split or a merge moves a half-solved puzzle
and loses nothing. A player of another zone sees no devices at a held site. Ordinary zones merge at about 80 m, so this
happens only at the edge of the village zone (a member leaves it at 130 m) and of the castle event zone: a site stands
outside the dome and off the village's band (below), and goes to the zone of the player who is nearer by 16 m. This also keeps the double-door case out (ROADMAP "Now").

**The matter of a site (`[pz-2]`).** A world server plans its sites from the land's structures ("Placed in the world" below)
and takes more as a list (`net::Server::SetPuzzles`: template, key, origin; the bots' and the tests' pads). The first zone that builds a site lays its matter as ordinary
operations, cut at the chunk borders and at most 98 304 voxels a tick (a site has up to 2 million), mirrored and kept in the edit store. Idle regeneration of any cell that the site meets makes the server forget
the site: its store entries, its lights and that its matter lies. The next visit lays it again, unsolved.
`SetPuzzles` refuses a site that leaves the play area, meets a spawn area (its spells are refused there), another site, or
lies where a border of a fixed sim zone passes (its box grown by 4 m, where its players stand): within 124 m of the middle of
the castle's dome (the event takes the players there into its own zone, which builds no site, and its reset makes the dome's
chunks again), or across the band of 120 to 130 m round the village ring's middle (two players side by side can be in two
zones there, and only one zone holds the devices).

## Quests and progress

A **quest** is a chain of steps. Each step has one condition. The server tests the open step of every player 10 times a
second, and a use of the board at once:

| Step kind | Done when |
|---|---|
| `Seal(site)` | the seal is open while the player is within 16 m of it, or within 16 m of a party member who is within 16 m of it |
| `Reach(site, box)` | the player's feet enter the box |
| `Trial(site, start, goal, ticks)` | the player leaves the start box and reaches the goal box within `ticks`; a return into the start box sets the clock back |
| `Tally(n)` | the player holds n tallies |
| `Bounty` | the smugglers' leader falls within 30 m of the player, who hurt a member of the gang ([enemies.md](enemies.md) "`[foe-5]` as built") |
| `Deliver` | the player holds a crate of the smugglers' goods within 8 m of the tally board |
| `Board` | the player uses the tally board: E at the tally block in the village chapel, from at most 3 m, with no wall and no crate before it |

- **Rewards** are **tallies** (one per shrine, counted on the HUD's vitals panel and shown on the map as filled
  marks: the Ledgerwards' tallies of the setting), **keys** (a quest flag that a seal's `requires` can name: the roof
  of the Ascent, the vault under the ruined hall) and **looks** (a staff rune glyph per tally tier, presentation only,
  not built; `[foe-5]` has one look, the smugglers' hood, in `RosterEntry::look`). **No reward changes combat power** (open question 3).
- **Quests given:** the tally board in the chapel tells the quest open to the player (presentation from
  `QuestState`). One press does every open `Board` step, so the press that ends a quest takes the next one. Villagers are presentation only (the Fight contract), so their dialogue files may hint at a shrine but
  never advance a quest.
- **The quests of the world map** (`sim::MakeQuestPlan`, from the land plan on both sides; a quest whose place is missing is
  left out):

  | Id | Quest | Steps |
  |---|---|---|
  | 1 | THE LEDGER'S SHRINES | the board; stand in the near shrine's hall; stand in the far shrine's hall; the board |
  | 2 | THE COURIER'S RUN (after 1) | the board; run from the near hall to the far one (the way at 7 m/s x 2 + 10 s, rounded up to 5 s); the board |
  | 3 | THE HIGH STAIR (after 2) | hold 2 tallies; the summit tower's door; its top; the board |
  | 4 | THE SMUGGLERS' BOUNTY | the gang's leader falls; gives a key too |
  | 5 | THE SMUGGLERS' CACHE (after 4) | stand in the ruined hall nearest the trail; gives a look, no tally |
  | 6 | STOLEN GOODS (after 4) | carry a crate of their goods to the board |
  | 64 + K | one per puzzle site K | open the seal |

  Each gives 1 tally, quest 5 none. Quests 4-6 need a map with the smugglers' trail.
- **Wire (`[pz-3]`, protocol 38):** `QuestState` (server to one client, on change): count (u8) + per quest {id u8,
  step u8, flags u8}, at most 32 quests (98 B worst case). Flags: 1 taken, 2 done, 4 tally, 8 key. `Hello` carries the
  player's name (length u8, at most 24 letters, digits, `-` or `_`).
- **The save file.** The server keeps a player's progress under its name and writes the quest file (`vortex_server --quests
  FILE`; the live copy uses `quests-PORT.tsv` beside the installed copies) at most every 2 s and at its end. One line per
  quest: `name <tab> quest <tab> step <tab> flags`. It goes through a file beside it and a rename. There is no account
  system (the world has no token, open-world.md "No token"). A name taken by another person takes that progress: accepted
  for the demo (open question 4). Two connections with one name keep the further progress of both.
- **The name.** The game makes `mage-xxxxxxxx` once and saves it as `player_name` in the settings; `--name NAME` sets another.
- **Offline** the same `sim::QuestBook` runs in the offline game and saves `quests.cfg` beside the settings on change.

## Readability: how a player sees what a puzzle wants

1. **The glyph says element and form.** Element colours are magic.md's: Metal violet-grey, Thermal orange, Pressure
   pale white, Frost cyan. Form shapes: Flow a **basin** (open at the top: pour or drop into it), Plume a **chimney**
   (a vent that points up: something must rise there), Pierce an **eye** (a ring with a dark centre: hit it straight),
   Burst a **broad face** (a flat panel: sweep it). A rune is a glyph on a stone; a brazier is a Thermal basin.
2. **State has one look.** Dark = waiting; a ring that fills = partial (the sensor's count / threshold, sent as `p`
   before the threshold is met: `p = 512 * count / threshold`, lit = 1024); full glow = done; a slow pulse = timed and
   running out (the last 3 s of `holdTicks`). Material ids, no new pass.
3. **Feedback for a wrong try.** A spell of the wrong element on a rune gives a short "fizzle" (a grey puff and a
   dull click) and no progress. The server sends nothing new: the client shows it when it presents the landing of a cast
   at most 3.5 m from a dark device of another element, with no device there, dark or lit, that the spell's element lights, and at most once a second
   (`sim::SpellFizzles`). A Dash and a Meteor Leap never fizzle.
4. **The hint ladder on the HUD** (`DrawContextPrompt`, the summit tower guide's line, client only): within 4 m of an
   unsolved device the top line names it (`FROST BASIN`); after 60 s within 12 m of it with no progress a second line
   names a spell that solves it (`TRY FLASH FREEZE [3]`, the hotbar slot or `[C]`); settings can turn the second line
   off (Gameplay tab, `puzzle_hints = on|off`).
5. **Sight lines.** A shrine shows its vault from its door, and each seal's rune is visible from where its puzzle
   starts. Authoring rule, checked by the structure bench (a ray from the door to each glyph's centre, at most 2 m of
   solid on the way).
6. **Fog never hides a device's glyph** without a lantern nearby to clear it ([fog.md](fog.md) "Puzzle fog").

## Rules every puzzle keeps

- **One answer is enough, more are fine.** A puzzle names one intended spell; any spell that makes the same world state
  solves it (the summit tower's rule: the guide teaches, it does not forbid).
- **No soft lock.** Every device returns to a state from which the puzzle can be solved: fire burns out, conjured
  matter expires, timed seals close, `InOrder` resets. A puzzle whose solution consumes something (a crate) has a
  hatch ("The crate hatch" below).
- **Cheap to stand next to.** At most 12 devices per site, at most 2 awake bodies per site.
- **Fair in a session.** Anyone near can help or hinder. A player may relight a brazier another player doused: the
  open world's way. A party solves together; the tally goes to every member within 16 m.
- **Safe.** Puzzles hurt no one. Hurting is for traps ([traps.md](traps.md)), which follow the Fight contract.
- **Spawns and shrines.** No shrine within 48 m of a spawn point (magic.md readability rule 10 keeps spells out of
  spawns; a shrine there would be unsolvable).

## Authoring: templates as data

- **A puzzle template** (`sim::PuzzleTemplate`, data in code, as `sim::VillageGateTemplate`): its devices (kind, model
  id, pose in the site's frame, the sensor block, links, `requires`), its fixed matter (the shrine's records come from
  the site's plan in `voxel::PlanLandStructures`, [structures.md](structures.md)), its quest step, and its
  **solution**: an ordered list of `{stand box, spell id, aim point or stroke, charge, wait ticks}`.
- **Hashing:** the templates' bytes go into `sim::PuzzleTableHash`, folded into `buildHash` (a client with other
  puzzles cannot join).
- **Variation** comes from the site's integer hash (which of 3 layouts, which element pair), never from randomness.
- **Templates of the first set** (`[pz-1]`, `[pz-4]`): `rune-pair` (two runes of two elements open a seal),
  `brazier-ring` (4 braziers lit within 20 s), `frozen-channel`, `vane-shaft`, `weight-plate` (a plate that wants more than
  one player's weight), `timed-run`, `mould`, `shatter-seal`, `burn-way` (a thicket in a tunnel), `old-ice-key`,
  `pulley-gate` (`[phys-1]`: a weight in a basket raises a grid),
  `mist-lanterns` (after `[fog-5]`), `vault-of-three` (the chain).

## Proof of solvability

| Check | What it proves |
|---|---|
| `Puzzles.EveryTemplateIsSolvedByItsSolution` (VortexSimTests) | a simulation with the template stamped on flat ground and on a 20 degree slope; the pilot of `SummitTower.EveryStageIsPassedWithItsSpell` walks to each stand box and casts through `sim::CastSpell`; the seal opens within the solution's ticks + 10 % |
| `Puzzles.NoTemplateIsSolvedWithoutSpells` | the same pilot, walk and jump only, opens nothing |
| `Puzzles.WrongElementDoesNotSolve` | each step's spell replaced by the same form's spell of each other element: nothing opens (a test lists the allowed alternates, such as a Spire bridge across a channel) |
| `Puzzles.CannotBeBlastedOpen` | 40 blasts of power 6 and 10 Meltdown Beams at every device and seal: no seal opens; no device is freed (`Warded`) |
| `Puzzles.ResetsWithItsCell` | idle regeneration of the cell: the store entries go, the devices come back unsolved |
| `Puzzles.NoSoftLock` | every device returns to a solvable state within 60 s of any of the solution's prefixes |
| `Sensors.*` | each sensor kind against a brute-force scan; tests only on revision changes; quantised bodies |
| `Quests.*` | step conditions, party credit within 16 m, the save file round trip |
| `--puzzle-run <template\|all>` (game, offline) | stamps each template beside the spawn, runs its solution, logs `Puzzle: <name> solved in T s with C casts` or `Puzzle: <name> NOT solved` (exit 3); screenshot per template with `--camera puzzle:<name>` |
| `vortex_server ... --bot-puzzle <template>` | a bot solves it in a world session with loss: `hashes equal`, `Entities: ... agree`, `Puzzle: ... solved` |
| The structure bench (`vortex_land --bench`) | every shrine on every preset: reach from the door to each stand box (walk check at 0.5 m, 2 m head room), the sight-line rule, no device in a spawn area |

A new gate **G34**: `G --frames 1500 --puzzle-run all
--camera puzzle:rune-pair --screenshot g34.png`: exit 0; one `solved` line per template; `Expectations: N met, 0
failed`. Tier full.

## [pz-1] as built

The device core, offline only (`vortex.sim:puzzle`, `src/sim/Puzzle.cppm`; the game's `src/PuzzleRun.cpp`).

- **Kinds.** `MechanismKind::Rune` (7: still; `p` 0 dark .. `kRuneLit` 1024 lit is its glow; `PoseAt` ignores it, it
  stays `Dynamic`, the crush rule skips it) and `MechanismKind::Seal` (10: a slide into the floor along axis 3, solid and
  eased as a rising portcullis). Both `Warded`, both driven (never `Usable`). The wire still refuses kinds above 6.
- **Sensors** (`sim::Sensor`, a world voxel box of at most 32 per axis): `Heat` (ids with the `Burning` or `Hot` flag),
  `Cold` (ice, floe, the rimed ids), `Metal` (the knit ids and slag), `Clear` (no collidable id), counted by
  `sim::CountSensorVoxels` over `sim::SensorIds`; `Wind` (`sim::WindMeets`: an Impulse, Lift or Shove zone live at the
  tick meets the box); `Presence` (`sim::CountFeet`, feet quantised to their voxel). A voxel sensor recounts only when
  the key of its chunks' `ChunkRevision` values changes; `Wind` every tick; `Presence` every 6 ticks.
- **The step** (`sim::StepPuzzles`, offline after the spells' follow-ups and before `StepMechanisms`): a rune is lit
  after `armTicks` (6) of its condition and goes dark `holdTicks` (default 1200) after it stops; while waiting its `p`
  is `512 x count / threshold`. A seal opens when every input of its `requires` (`PuzzleDeviceSpec::inputs`) is lit and
  stays open; a site whose seals are all open is solved and keeps its runes lit. Segments start after the lead
  (`kOfflineMechanismLead` offline) and go to an optional `MechanismChange` list ([pz-2]'s `MechanismMove`).
- **State.** `sim::Puzzles` holds the sites, the `sim::PuzzleStore` (by site key and device index: a solved state, a
  few bytes each) and the sensors' counters. `StampPuzzle` builds a site from a `sim::PuzzleTemplate` at the stored
  state; `RemovePuzzle` keeps it; `PuzzleStore::ForgetSite` is the cell reset of [pz-2].
- **The look.** Each rune has two visual-only voxel objects of its glyph (the form's shape on its face, in the
  element's dark id or lit id: `WorldMaterials::glyphDark` / `glyphLit`, fixed ids 120-127); `sim::ShowPuzzleGlyphs`
  shows the lit one at `kRuneLit` (pulsing in the last 3 s of the hold), the dark one otherwise.
- **The hint.** `sim::PuzzleHintLine`: within 4 m of an unsolved device the HUD's top centre names it (`THERMAL BASIN`,
  `FROST FACE`, `SEAL: 1 OF 2 RUNES LIT`).
- **`rune-pair`** (`sim::BuildPuzzleTemplate`): a level pad 14 x 16 m founded 4 m deep; a Thermal basin (Flow: a pit 1 m
  square and 0.5 m deep, flush with the floor) and its rune in the west, a Frost face (Burst: a dais that rime and ice take) and its rune in the east, a seal in a granite
  wall over a bedrock core, a vault with a gold block behind it. Solution: Pitchfall into the basin, Flash Freeze on
  the face (Molten Pour is an allowed alternate: slag is hot).
- **Game.** `--puzzle NAME` stamps a shrine 32 m south of the plaza; `--puzzle-run NAME|all` also solves it with a pilot
  (it stands at each step's spot and casts with the offline hand) and logs the `Puzzle:` lines (docs/verify.md);
  `--camera puzzle:NAME` frames it. Gate G34, owner check 72.
- **Tests.** `Sensors.*` (each kind against a brute-force count, tests only on revision changes), `Puzzles.*` (the
  template solved by its solution within its ticks + 10 %, not without spells, not with the wrong element, not by 40
  blasts and 10 Fireballs, a lone rune going dark, the store across a rebuild and a reset, the hint).

## [pz-2] as built

- **Devices.** `sim::StepPuzzles` drives the five kinds (table "Devices"). A plate weighs with `sim::BodyWeight`,
  `sim::ConjuredWeight` and 80 kg per player (`sim::kPlayerWeight`). A vane turns a quarter for each Pressure zone that
  starts in its box while the wheel stands.
- **The server.** `net::Server::SetPuzzles` takes the sites; `Server::Impl` (`ServerPuzzles.cpp`) steps them: every
  `kDoorStepTicks` each zone gives up the sites its players left or a nearer player of another zone takes, then builds at most one site; every tick it steps the
  devices. The `Puzzle: server:` lines are in docs/verify.md.
- **The client.** It installs the devices as any mechanism, links a seal's inputs by NetId, and shows glyphs
  (`sim::ShowPuzzleGlyphs`) and the hint (`sim::PuzzleHintLine`) with the code of the offline game.
- **The bot.** `net::PuzzlePilot` plays a template's solution with player inputs: it walks to the stand, aims, waits for its
  mana and casts. `vortex_server --bot-puzzle NAME|all` runs it (gate G37). The offline `--puzzle-run` casts the same steps.

### The templates

| Template | Devices | Solution |
|---|---|---|
| `rune-pair` | 2 runes | Pitchfall into the basin, Flash Freeze on the face |
| `brazier-ring` | 4 braziers, all lit at once | 4 Fireballs |
| `frozen-channel` | a plate across 8.5 m of water (60 kg) | 2 Flash Freezes, each aimed at open water, then a walk over the ice |
| `weight-plate` | a plate (120 kg) | Barricade Wave from the floor beside it; 2 players or a heavy crate also do |
| `vane-shaft` | a vane 5.5 m up a chimney, wanted half a turn on | 2 Updrafts (a Rising Spire's launch also turns it) |
| `vault-of-three` | 3 runes in the order of their gold pips | Barricade Wave, Pitchfall, Flash Freeze |
| `timed-run` | 2 plates for feet, 18 m apart; the first stays down for 2.1 s | a Dash from the first, then a run |
| `mould` | 2 moulds that want metal: a pit, and a vat 1 m deep with its mouth 2.5 m up | 2 Molten Pours, the second lobbed against the wall behind the vat |
| `shatter-seal` | a brick panel and 2 runes, in order: frozen, then broken | Shatter Spike, Punch |
| `burn-way` | a thicket in a tunnel (it must burn), a plate for feet behind it | Fireball, then a walk through the burned tunnel |
| `old-ice-key` | a crate of 371 kg on a shelf of old ice, over a plate (250 kg) | a Fireball at the shelf from below |
| `pulley-gate` | a pulley: a basket and a grid of 80 kg; a plate for feet behind the grid | Barricade Wave into the basket, then a walk under the raised grid before the wall expires |

## [pz-3] as built

- **Code.** `vortex.sim:quest` (`engine/src/sim/Quest.cppm`): `QuestPlan`, `QuestBook` (one player's progress and the trial's
  clock), `QuestStore` (the file), `PuzzleHelp` (the second hint line). `net::Server` has the plan, the store and a book per
  player (`ServerQuests.cpp`); a dead player makes no progress. Quests exist on a land world with sim zones and a chapel
  (`world.session`), and offline with `--land`.
- **The game** (`src/QuestHud.h`, shared by the offline game and the session client). A panel under the minimap shows the quest, its
  step, the distance and the trial's seconds. A quest that is not taken shows only within 120 m of the board. The vitals panel
  gets a row `TALLIES N` from the first tally on. The map marks the step's place with a gold ring, at the minimap's rim when
  it is farther away, and a place that gave its tally with a gold dot. E at the board opens its page in the dialogue box.
- **The second hint line.** After 60 s within 12 m of an unlit device with no progress: `TRY FLASH FREEZE [3]`. Gameplay tab
  `Puzzle hints`, `puzzle_hints = on|off`, default on.
- **Not yet.** No quest gives a key yet. The looks per tally tier are not built.
- **Checks.** `Quests.*`, `PuzzleHelp.*` (sim), `QuestWire.*`, `QuestSession.*`, `PuzzleSession.*` (net), `GameSettings.*`,
  `SettingsPage.*` (core). Gate G37 plays the chain with a bot under 5 % loss (`vortex_server --bot-quests`). Pictures:
  `--camera tally-board`, `--quests-done N` (docs/verify.md). Owner check 83.

## [pz-4] as built

- **The templates** are in the table above. The bodies and the wire are unchanged (protocol 38). `MaterialTableHash` moves with
  `ice_old` (fixed id 128), and `sim::PuzzleTableHash` with the templates.
- **`ice_old`** is authored ice: it never melts with time, Frost does not change it, no blast breaks it (hardness 7.5). Heat
  turns it to air. Nothing in the generated land uses it.
- **`Shatter`.** The sensor compares two tests of its box. It counts matter that was frozen and is gone, so ice that melts or
  stone that thaws does not count. Any blow that breaks the frozen panel does.
- **A plate for feet only** (`timed-run`, `burn-way`) has a `Presence` sensor: a wall or a crate on it does nothing.
- **`PuzzleStep::run`** makes a solution's walk a run.
- **Fuel.** `burn-way` gets its thatch back and `shatter-seal` its brick, as a brazier gets its timber, while the puzzle is not
  solved and no player stands in the way.

### The crate hatch

`PuzzleHatchSpec` gives a template a crate on its perch. `StepPuzzles` makes it, at most 1 live crate for each hatch. A new one
comes only after the old one is destroyed: when a blow takes a quarter of its weight, when it lies more than 8 m from its perch, 2 s
after it left the perch while its ice is whole, or 10 s after it left the perch when the ice is gone. A crate that a player
holds is never replaced, and none is made while matter fills its perch. A server asks `sim::TakePieceSlot` first and sends
the crate as any other body; a full budget makes the hatch try again after 1 s. A site that is taken away takes its crate with
it. A solved site makes no crate. A crate that stands on a plate does not go to rest, because Jolt keeps a body awake that
touches a kinematic body: it costs 1 awake body until the site is taken away.

### Other ways to solve them

| Template | Also solves it | Does not |
|---|---|---|
| `timed-run` | 2 players; a Meteor Leap from the first plate | a run, a conjured wall on a plate |
| `mould` | - | a Barricade Wave or a Rebar Lance: too little metal in the box |
| `shatter-seal` | any blow that breaks 100 frozen voxels, also a charged Fireball | a blow on the dry panel; the blow first |
| `burn-way` | any spell that lights the thatch | a cut through the thicket; a wall on the plate |
| `old-ice-key` | any heat that leaves fewer than 48 of the shelf's 128 voxels | a blast, a Pierce, a Frost spell |
| `pulley-gate` | 2 players: 2 stand in the basket and a third one goes in; any conjured matter or crate of more than 100 kg in the basket (a player and more than 20 kg) | one player in the basket, a film of ice |

## The Ascent: the summit tower as a quest of the right spells

The summit tower (`summit-tower.md`) is a hollow shaft with a spiral stair of two turns and a HUD guide (`[tower-2d]`,
2026-12-10: the owner asked for no floors, a spiral stair with broken segments and moving traps). It stays the starter
guide. The Ascent makes it a quest with a hard path after the easy one. The spiral's first turn is the learn line (one
section per move: Sliding Stair, Dash, Updraft, Rising Spire stairs, Rising Spire bridge) and its second turn the trial
line (Sliding Stair as a wave, Meteor Leap, Dash x 2, Updraft x 2 under a ceiling), at the knobs below. The floors of the
table below are now the spiral's sections: each floor seal stands at the end of its spell's trial section. Floor 3 has
no section: Permafrost Climb becomes Ice Peaks (the owner, 2026-12-10), which lays no ledges, so its row waits for a
new climb. A Rising Spire trial is not built yet (its place in a third turn, with floor 6's combined trial, is
`[ascent-3]`'s). Where the shaft forced other numbers than the table (Meteor Leap: a gap of 9.75 m at 3.5 m up, its
reach there being about 11.1 m; Dash: pits of 8 m and 7 m), summit-tower.md "The course" has the built ones. The sliding
stairs are the first moving trap, built on today's mechanisms (summit-tower.md "The sliding stairs"); `[ascent-2]` adds
gusts, the fire jet and the swinging log on traps.md's devices.

**Floors** (a floor is the part of the course between two decks):

| Floor | Spell | Learn line (the spiral's sections) | Trial line (new, beside it) | Floor seal |
|---|---|---|---|---|
| 1 | Updraft | section 3: one Updraft beside a 6.875 m ledge (section 9 is its first trial) | a shaft 14 m tall in a corner: three Updrafts from three ledges, each ledge reached in the 1.5 s hover of the one below; a gust (Shove zone, 4 m/s sideways, 1.5 s on and 2.5 s off, dust streaks 0.5 s before) crosses the shaft at 9 m | a Pressure `Rune` (chimney) at the top of the shaft: Wind sensor |
| 2 | Dash | section 2: a 7.5 m gap (section 8 is its first trial) | a 15 m pit with two **crumbling slabs** (each drops 0.8 s after a foot touches it, back after 6 s; [traps.md](traps.md) `Drop`): dash, land, dash again; a swinging log crosses the second leg every 3 s | a `Plate` at the far end (Presence) |
| 3 | (waits for a new climb: Permafrost Climb becomes Ice Peaks) | none | was a 6 m face in three steps of 2 m, beside a **fire jet** that sweeps the face for 1 s every 4 s and melts the ledges it hits ([traps.md](traps.md) `Jet`): climb in the off window | a Frost `Rune` (eye) at the top: Cold sensor |
| 4 | Rising Spire | sections 4 and 5: stairs up a 3.375 m wall and the 8 m bridge | a 14 m chasm with a gust along it, and the far landing a **moving platform** that shuttles 4 m in a 6 s cycle: draw the bridge to it when it stops near ([interactions.md](interactions.md) "Riding moving mechanisms") | a Metal `Rune` (broad face) on the landing: Metal sensor (the bridge's end touches it) |
| 5 | Meteor Leap | none on the first turn (section 7 is its trial: 9.75 m, 3.5 m up) | a 2 x 2 m pillar top 11 m away and 4 m up, its top a crumbling slab (0.6 s) | a `Plate` on the next pillar |
| 6 (new storey, about 7 m) | combined | none: the learn line ends with the first turn | Updraft, then a Dash out of the hover, a climb on a wet face (when floor 3 has one), a Rising Spire bridge over a gusty gap, a Meteor Leap to the notch, all inside one **timed seal** of 45 s started by a plate; falls land on deck 5 | the trial's goal plate (a `Trial` quest step) |
| Roof | the dragon | - | - | the **roof seal**: `requires` the five floor seals' keys for the user (below); then the arena of tower-4 |

- **How the roof seal works per player.** Each floor seal is a shared device, but the quest step it gives
  (`Seal` with the player within 16 m) is the player's own key. The roof seal is a `Seal` with a `Board`-like use: a
  player whose `QuestState` holds the six keys presses E on it, the server opens it for 10 s (`autoReturnTicks`), and
  anyone may follow in that window (a party goes up together). Recommended over a per-player wall (that needs a
  player-rule change and quest state in prediction).
- **Height.** The new storey makes the walkway about 35 m over the shaft's floor (28.125 m now); the top stands near 149 m on
  the summit's 110 m, 43 m under the 192 m ceiling, which leaves room for the dragon (tower-3). Est. +60-90 stored
  chunks (one storey of 7 x 7 chunk columns, two chunk rows).
- **Learn lines stay hint-led and never time out.** Trial lines have no hints beyond the floor's name.

**How the parkour gets harder** (the knobs, each with its limit):

| Knob | Learn line | Trial line | Limit, and why |
|---|---|---|---|
| Gap against reach | spell's reach >= 1.3 x the gap | 1.08-1.15 x the gap | never under 1.05: aim and the quantised step leave about 3 % of error (e, `Ascent.TrialMarginsHold` measures) |
| Timing window | none or >= 1.5 s | 0.6-1.0 s | never under 0.5 s: a human's reaction; ping does not count, because every timed element runs on a timetable that clients know before it acts |
| Crumbling floors | none | drop 0.6-0.8 s after first contact, back after 6 s | the drop's `MechanismMove` goes out at contact with the lead (4-20 ticks) inside the 36-48 tick delay: every client sees it before it falls |
| Moving platforms | none | at most 2 m/s, cycles of 4-8 s | uses the riding rule (`[phys-6]`, built; player rule 12): the flag `MechanismDesc_Rideable` |
| Wind | none | Shove zones of 3-6 m/s, 1.5 s on, a 0.5 s tell of dust streaks | zones go out with the zone lead (24 ticks), so they are predicted, never corrected |
| Fall | the first sections under 8 m | into the shaft: it hurts, at most 25 (`FightRules::fallMaxDamage`), never a kill from full health | the owner, 2026-12-10: a fall must hurt but not kill |

## Placed in the world (`[pz-5]`)

`sim::PlanLandPuzzles(structures)` makes one `PuzzlePlacement` for each tally shrine and each ruin's cellar, in the plan's
order. The server, the offline game and the client call it on the same land plan, so no byte of a site travels. The halls
belong to the land: a placed template adds only its devices, their targets and its fuel.

| Site | Devices | Seal | Hold |
|---|---|---|---|
| Shrine, layout `pair` | 2 niches: element 1 left, element 2 right | all | 20 s |
| Shrine, layout `cross` | 4 niches: front left, back left, front right, back right, the elements in turn | in order | 45 s |
| Shrine, layout `screen` | 2 front niches, the thicket in the arch, the niche behind it | all | 60 s |
| Ruin's cellar | `vault-of-three`: Barricade Wave, fire in the basin, Flash Freeze | in order | 45 s |
| The mine's maze ([goblin-mines.md](goblin-mines.md) "The maze"), 3 locks | `maze-runes`: 2 niches of 2 elements from the map's hash; `maze-thicket`: a thicket in the arch, a plate behind it; `sealed-ledger`: 3 runes, 2 seals | all; all; in order | 20 s; 60 s; 45 s |

**The niche's device by element.** A rune in the niche shows the element's glyph; its target is on the floor in front of it.
Thermal wants fire in a pit (Pitchfall), Metal matter of metal on a low dais (Barricade Wave), Frost cold on the dais (Flash
Freeze), Pressure a push at the slab itself (Punch). A dais that a blast broke grows back, as a brazier's timber does. The names follow: `shrine-of-metal-and-frost`, `ruin-cellar`.

**Turns.** A site stands at any of 4 turns. `sim::TurnPuzzle` turns a template by integers: boxes, sensors, mechanisms,
steps. A template with a hatch or a rope is refused.

**Keys.** The store key is also the tally quest's number (64 + key): 1 to 32 the pads, 33 to 40 the shrines, 41 to 48 the
cellars, 49 to 51 the locks of the maze (only the third gives a tally). A key never changes its site kind. It follows the order of the plan, so a new site on the map can move the keys
after it, and a saved tally then names another site. A 9th site of a kind gets no puzzle, and the log warns.

**The matter of a site in use.** The first zone that builds a site lays its matter, as for a pad, but not while a player
stands within 1 m of it (`NearPuzzleMatter`): a thicket must not grow round a player.

**Quests.** Each site is a seal quest with 1 tally. A client plans the same quests, so it has their texts and their places.
Within 40 m of an unsolved site the quest panel and the map show its seal, before the quest that runs. The map marks every
shrine, but no cellar: a player finds a cellar by its stair. A solved site has a gold dot. **Offline** the game steps the sites itself (`LandPuzzles`, `src/LandPuzzles.h`).

**Who cheats what.** The bedrock core keeps the vaults shut ([structures.md](structures.md)). The screen has one too, so
the burned thicket is the only way to the third niche.

**The floor under a thicket.** The load check rates a cell of voxels by its weakest material. A stone floor that shares a
cell with straw breaks off when the straw burns, and the block stands in the arch. So the floor under every thicket is
bedrock (`Sill`).

**Checks.** `LandPuzzles.*` (sim). `vortex_server --bot-puzzle world` solves the placed sites, `all` the pads too (G37).
`--camera puzzle:shrine-of-metal-and-frost` looks at one. Owner check 92.

## Stages

| ID | Stage | State | Commits (engine / game) | History |
|---|---|---|---|---|
| `[pz-1]` | **The device core and one shrine, offline.** `sim::Sensor` (Heat, Cold, Metal, Wind, Presence, Clear), kinds `Rune` and `Seal` (the `requires` fan-in, `All` only), `sim::StepPuzzles`, `sim::PuzzleStore`, one template (`rune-pair`) stamped by `--puzzle-run rune-pair`, the glyph looks (4 lit and 4 dark material ids), the HUD's top hint line, `Puzzle:` lines. No wire (offline never encodes a mechanism). Est. 3-4 d | Built 2026-12-10 (offline; gate G34, owner check 72) | branch `feature/puzzle-core` | [pz-1-2026-12-10.md](../history/puzzles/pz-1-2026-12-10.md) |
| `[pz-2]` | **Devices in a session and the first set.** The wire: kinds 7-11, the desc's puzzle block, protocol bump; `Brazier`, `Plate` (Weight, `sim::BodyWeight`), `Vane`, `InOrder` seals; `sim::DeviceSet` per zone; the server's `PuzzleStore`; reset by idle regeneration; `--bot-puzzle`; templates `brazier-ring`, `frozen-channel`, `weight-plate`, `vane-shaft`, `vault-of-three`. Est. 4-5 d | Built 2026-12-15 (protocol 37; gates G34 and G37, owner check 80) | branch `feature/pz-2` | [pz-2-2026-12-15.md](../history/puzzles/pz-2-2026-12-15.md) |
| `[pz-3]` | **Quests and progress.** `sim::QuestBook`, step kinds, the tally board in the village chapel, `QuestState` (protocol bump), `quests.tsv` / `quests.cfg`, tallies on the HUD and the map, the second hint line and its setting | Built 2026-12-15 ("[pz-3] as built") | protocol 38 | [history/puzzles/pz-3-2026-12-15.md](../history/puzzles/pz-3-2026-12-15.md) |
| `[pz-4]` | **More kinds of puzzle.** Templates `timed-run`, `mould`, `shatter-seal`, `burn-way`, `old-ice-key` (the `ice_old` id: `MaterialTableHash`), the crate hatch, the fizzle cue, gates G34 and G37 | Built 2026-12-16 ("[pz-4] as built"; owner check 89) | protocol 38 | [history/puzzles/pz-4-2026-12-16.md](../history/puzzles/pz-4-2026-12-16.md) |
| `[pz-5]` | **Placement in the world.** The shrines and the ruins' cellars of [structures.md](structures.md) `[site-2]` get their templates; `--bot-puzzle all` in a world session. The first map has room for 4 shrines and 2 cellars. | Built 2026-12-17 ("Placed in the world"; gate G37, owner check 92) | `feature/shrines-world` | [history/puzzles/pz-5-2026-12-17.md](../history/puzzles/pz-5-2026-12-17.md) |
| `[pz-6]` | **Tuning after the owner plays.** Thresholds, hold times, hint delays. Small | Designed | - | - |
| `[ascent-1]` | **The Ascent's seals and learn lines.** Floor seals at the ends of the spiral's 9 sections, the roof seal with keys, `Ascent:` log lines; no new storey yet. Needs `[pz-3]` and tower-2 merged. Est. 2 d | Designed | - | - |
| `[ascent-2]` | **Timed elements on the trial turn** (its geometry, the sliding stairs and `SummitTower.TrialMarginsHold` built as `[tower-2d]`). Gusts (server zones on a timetable), crumbling slabs and the fire jet ([traps.md](traps.md) `[trap-1]`, `[trap-2]`), the swinging log; `Ascent.TrialMarginsHold`, `Ascent.EveryTrialIsPassedWithItsSpell`. Est. 3-4 d | Designed | - | - |
| `[ascent-3]` | **Floor 4's moving platform and floor 6, the combined storey.** `[phys-6]` (riding) is built. A third turn of the stair (the Rising Spire trial, the combined trial), the 45 s trial, the tower's plan constants and golden hash. Est. 3-4 d | Designed | - | - |

## Contracts touched

| Contract | Change | Stage |
|---|---|---|
| Wire format (`kProtocolVersion`) | `MechanismKind` 7-11, the spawn's puzzle block (2 B, and 4 B per input of a seal) | `[pz-2]` |
| Wire values | `MechanismKind` 17 `Scale` with the same puzzle block; no byte changes | `[phys-1]` |
| Wire format | `QuestState` message (33), the name in `Hello`: protocol 38 | `[pz-3]` |
| `buildHash` | `sim::PuzzleTableHash` (templates, solutions and `sim::kQuestPlanRevision`); the summit tower's plan (land golden hash) | `[pz-2]`, `[ascent-3]` |
| `MaterialTableHash` | glyph ids (8), `ice_old` | `[pz-1]`, `[pz-4]` |
| Replicated bodies | none new: crates from a hatch take `sim::TakePieceSlot` like any body; at most 1 per hatch | `[pz-4]` |
| Movement | none here; riding is `[phys-6]`'s bump | - |
| Fight | none: puzzles hurt no one | - |
| Verification | `Puzzle:` / `Ascent:` lines, their judges and planted faults (docs/verify.md, `Tools.VerifyAssertions`); gate G34 | `[pz-1]`, `[pz-4]` |

## Cost on the UHD 620

| Item | Cost (e) | Measured by |
|---|---|---|
| Sensors on the server or offline | an idle shrine 0; a voxel sensor 4-10 us per test, tested only when its chunks change; 12 devices with a fight in the shrine: under 0.1 ms per tick | `Puzzle:` exit line: tests, max us |
| `StepPuzzles` | under 20 us per tick with 3 shrines awake | same |
| GPU | devices are mechanism voxel models, about the size of a lever: 12 in view add under 0.05 ms to the G-buffer; glow is an emissive material | `GPU gbuffer` at `--camera puzzle:brazier-ring` with and without `--no-puzzles` |
| Network | `MechanismMove` 16 B per device change; a brazier ring solved: about 10 events; `QuestState` under 100 B per change | `Sync:` / `Objects:` lines |
| Memory | store entries 4-8 B per device; 100 shrines' worth under 10 KiB | - |

## Rejected alternatives

| Rejected | Reason |
|---|---|
| Sensors that test the spell id of a cast | Breaks combos and the world's own rules (an ice patch from a Rune Trap would not count); world state is the honest test. `Wind` reads zones because Pressure leaves no residue |
| Puzzle logic on clients | Two clients could disagree; the server's decision on the existing mechanism wire costs 16 B |
| Chains of links (sensor to rune to seal to door) | mechanisms.md keeps one hop so "what moves when I do this" stays clear; the seal's fan-in covers chains |
| Spells as rewards (unlocks) | the 16 spells are the PvP kit of the open world; locking them would split players by progress. Rewards are tallies, keys and looks |
| Puzzle state per player (each player sees their own shrine) | needs per-player terrain or devices; the open world is shared |
| A scripting language for puzzles | data plus a few sensor kinds covers the list above; a language brings its own bugs and no test |
| Randomised layouts | the spread rule "no randomness" holds here too; the site hash picks among authored layouts |

## Open questions (each with the recommended answer)

1. **Can another player undo my puzzle?** Recommended: yes, it is a shared world; a solved seal stays open until the
   cell resets, and a quest step counts when it was done, so undoing a brazier later takes nothing from you.
2. **How long does a solved shrine stay solved?** Recommended: until idle regeneration resets its cell (120 s with no
   player near on `world.session`); offline for the whole run.
3. **Rewards with power?** Settled with `[pz-3]`: no. Tallies, keys and looks only, in the PvP world.
4. **Progress without accounts?** Settled with `[pz-3]`: by player name on that server, kept in its quest file; an account system
   is M7's.
5. **Hints on by default?** Settled with `[pz-3]`: on, with the spell line after 60 s; off in the Gameplay tab.
6. **Do puzzles and quests exist in `land.session` and the arenas?** Settled with `[pz-3]`: only on the world map (`world.session`) and
   offline; the arenas stay fight maps.
7. **The Ascent's height?** Recommended: one more storey (about 7 m) for the combined floor; a taller tower is a later
   change of the plan's constants.
8. **Per-player pass at the roof?** Recommended: no; the keyed seal opens for 10 s and a party follows.
9. **Liquid puzzles (sluices, filling a cistern)?** Recommended: after [spread-S4] only, as `Wet` sensors on templates
   of their own ([interactions.md](interactions.md) `[phys-5]`).
10. **A puzzle that wants a blast?** Recommended: only through a state that a blast cannot make alone (the Shatter seal
    reads rime first), so a blast never skips a puzzle.
