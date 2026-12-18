# Traps: triggers, hazards and their counters by spell

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[puzzles|puzzles]] · [[mechanisms|mechanisms]] · [[magic|magic]] · [[fight|fight]] · [[interactions|interactions]] · [[structures|structures]] · [[fog|fog]]

| | |
|---|---|
| Status | `[trap-1]` built 2026-12-13, headless only (owner check 78 not run): `DamageCause::Trap`, the kinds `Drop` and `Blade` (the blade came forward from `[trap-2]`; `Jet` went to it), `sim::TrapSet`, and the first traps in the summit tower and the goblin dungeon ("`[trap-1]` as built"). Designed 2026-12-10. |
| Decided | - The owner, 2026-12-10 ("traps", in the request quoted in [puzzles.md](puzzles.md)).<br>- Us (this design): a trap is a device (a mechanism) driven by a sensor; it hurts only through `Server::Impl::DealDamage` with a new cause `Trap`; disarming a trap is a puzzle that a spell solves; traps re-arm on a timetable and make no new bodies, except a rope load that already exists. |
| Next | `[trap-2]`; the owner's check 78. |
| Open | "Open questions" 1-8, each with the recommended answer. |
| History | [trap-1.md](../history/traps/trap-1.md) (the stage as built, its measurements) |
| Marks | **(m)** measured, **(c)** computed, **(e)** estimate. Code read at engine `81b2fb1` (protocol 32, `DamageCause` 0-7, `kPlayerRuleRevision` 10). |

Related: [puzzles.md](puzzles.md) ("Devices", sensors, the hint ladder), [mechanisms.md](mechanisms.md) (the timetable,
load ropes, `RopeCut`, crush damage of [mech-5]), [fight.md](fight.md) ("Damage": the one entry `DealDamage`),
[magic.md](magic.md) ("Readability rules": telegraphs; "Combos and counters"), [interactions.md](interactions.md)
(thin ice, falling bodies), [fog.md](fog.md) ("Puzzle fog": mist that hides traps).

## Decision in brief

1. **A trap is a device with a hazard.** The trigger is a sensor ([puzzles.md](puzzles.md) "Devices": `Presence`,
   `Weight`, `Clear` for a tripwire) or a cycle. The motion is the mechanism's timetable. The hazard is a **server-only
   box tied to the device's pose** that hurts what is in it while the device is in its striking range of `p`.
2. **All damage goes through `DealDamage`.** A new `sim::DamageCause::Trap = 8` (wire value: protocol bump with
   `[trap-1]`). Traps hurt everyone, of any team, in any mode where goblins hurt players (PvE rules, the world's `pvp`
   key not needed). Offline the same code hurts the offline player. Goblins take trap damage too.
3. **Cyclic devices need no events.** A device may carry `periodTicks` and a keyframe list: `p(tick)` is a closed
   function of `(tick - phase) mod period`, the same integer function on every peer. A fire jet, a swinging blade or a
   moving platform on a cycle costs 0 bytes after its spawn and is predicted exactly.
4. **Every trap tells before it strikes** (magic.md readability rule 2): at least 0.4 s of tell (a click, dust from a
   slot, a glow in a nozzle, a creak of a rope). A triggered trap's `MechanismMove` goes out at the trigger with the
   lead, and the strike starts at the end of the tell, so a client always draws the tell before the hit.
5. **Every trap has a counter for each element** ("Counters"), and a **disarm** that is a small puzzle. A disarmed trap
   stays disarmed until its cell resets.
6. **No trap kills from full health in one strike** (magic.md readability rule 6 holds): the largest single strike is
   45. A pit with spikes and a fall can reach 60.

## Trap devices

New `MechanismKind` values (wire, in the same bump as `DamageCause::Trap`, `[trap-1]`):

| Kind | What it is | Motion | Hazard box and damage (e, tuned in `[trap-4]`) | Re-arm |
|---|---|---|---|---|
| `Drop` = 12 | a slab that falls: a crumbling floor, a falling block from a ceiling | slide down 4-8 m in 0.5 s after a tell | falling block: the box under it while `p` moves, 35 on the first tick of contact and a 0.5 s Pin; a floor slab hurts no one (the fall does) | `autoReturnTicks` 6 s: it rises back |
| `Jet` = 13 | a nozzle in a wall or floor | none (its flame drawn from `p`) | a capsule 4 m long out of the nozzle while `p` = max: 15 a hit every 6 ticks, Burning 2 s; Heat on voxels it meets (ignites timber, melts ice: one `MapMask` per strike, integer) | cyclic (1 s on, 3 s off) or triggered (2 s) |
| `Spikes` = 14 | iron spikes in a pit floor or a plate | slide up 0.5 m in 0.15 s | the pit's floor box when `p` = max: 25 once per entry, Root 1 s | triggered by `Presence` in the pit; down after 3 s |
| `Slit` = 15 | an arrow slit with a hidden bow | none (the volley drawn from the segment start) | a ray per bolt (3 bolts 0.2 s apart) along the slit's axis, 40 m: 12 each to the first player or body it meets (terrain and knit stop it, as `EnemyStop`'s rule) | 2 s after each volley |
| `Blade` = 16 | a swinging blade or a log on a fixed pivot | hinge, cyclic pendulum (keyframes of an ease table) | the blade's swept box at the moment's `p`: 30 and a Shove 10 m/s along the swing | cyclic, 2.5-4 s period |
| (existing) load rope | the castle's log trap: a log held back by a rope | released by a `RopeCut` from a sensor | crush damage of [mech-5] (cause `Crush`, already through `DealDamage`) | none: a released log is a body with a lifetime; the trap is reset by the cell's regeneration |

- **Why a `Blade` kind beside the rope log.** A rope load is a real Jolt body: fun once, but it takes an awake slot while
  it swings, it is not predicted, and it ends on the floor. A cyclic blade is a kinematic mechanism: free to replicate,
  exact on every peer, and it never ends. Traps that fire again and again are cyclic; the rope log is the one-shot set
  piece.
- **Hazard test** (`sim::StepTraps`, server and offline, after `StepPuzzles`): for each trap in its strike range, the
  players' and goblins' capsules against its hazard shape (box, capsule or ray), in integers after quantising (`sim::Quantise`),
  then `DealDamage({cause = Trap, amount, status})`. One hit per trap per target per strike (a per-trap bit set of hit
  targets, cleared when the strike ends).
- **Bodies.** A `Slit` bolt stops at a body; a `Drop` block wakes bodies under it (an impulse, no damage to bodies);
  no trap makes a body. A falling block is a kinematic device, not a rubble piece, so L9's caps and the piece slots are
  untouched.

## Triggers

| Trigger | Sensor | Typical trap |
|---|---|---|
| A plate | `Weight` >= 80 (a player) on a `Plate`: its target is the trap | falling block, spikes, a slit volley |
| A tripwire | `Clear` on a 1-voxel line of `rope` ids across a passage at shin height: the line is cut when a player walks through it (the server's walk test carves the line: one `MapMask` op) or a spell burns or cuts it | a rope log, a slit |
| Standing on it | `Presence` in a slab's box | crumbling floor (`Drop`) |
| A cycle | `periodTicks` | jets, blades, gusts |
| A door | a `Door`'s use edge as a link source (the existing lever rule, one hop) | a jet behind a door, a block over a door |

## Counters by spell

Each row lists what each element does to the trap. The hint ladder of [puzzles.md](puzzles.md) names one of them.

| Trap | Metal | Thermal | Pressure | Frost |
|---|---|---|---|---|
| Plate trigger | weigh it down from afar with a Barricade Wave or a Molten Pour pile: the trap fires empty, then stays down while the matter lasts | burn the wooden plate's linkage (wood plates only: `Clear` on its link box) | Punch from range sets it off safely (a Shove zone counts as weight 80) | Flash Freeze over it: ice on the plate holds it **jammed** while the ice lasts (rule below) |
| Falling block | a Rising Spire pillar under the block: `Drop` stops at the first solid voxel in its path (the pillar takes the hit) | - | Dash under it in the tell | jam it with ice in its slot |
| Spike pit | a Barricade Wave as a lid, or a Rising Spire bridge over it | - | Updraft or Meteor Leap over it | Flash Freeze ice on the pit's floor covers the spikes (`Spikes` stops at solid voxels) |
| Fire jet | plug the nozzle with knit (`Solid` sensor on the nozzle box: blocked, it does not strike) | - (Thermal adds to it) | Dash through in the off window | Frost in the nozzle jams it 8 s; the jet melts its ice, so it comes back |
| Arrow slit | a Barricade Wave in its line (bolts stop at terrain and knit) | burn the wooden shutter behind it: disarmed for good | no block (Punch's dispel does not stop bolts): Dash across its line in the 2 s re-arm | ice in the slit's mouth jams it 8 s (rule below) |
| Swinging blade | a Rising Spire pillar in its arc stops the blade there (`Blade` holds at the first solid voxel in its next sweep) | burn the wooden log (wood blades only): disarmed | Punch at the top of the swing gives nothing; time the pass | Frost on its pivot jams it 8 s |
| Rope log | - | burn the rope (a Thermal hit on a rope cuts it, `RopeCut`): fires it while you stand clear | Pierce or any cast through the rope cuts it from range | - |
| Crumbling floor | a Barricade Wave or Molten Pour plate across it carries you (the slab drops, the knit stays) | - | Dash across before the drop | Flash Freeze over the gap after it drops |

- **The jam rule** (Frost on a device): when a `Cold` sensor bound to a trap's pivot, slot or nozzle box holds (ice or
  rime ids there), the trap gets `MechanismFlag_Jammed` while it holds; it neither triggers nor moves. Ice expires
  (10-12 s) or melts (a jet's own heat), so the jam ends: a jam is time, not a fix.
- A "-" cell means that element has no counter there; the table keeps it so authors see it. Every trap has at least
  two counters.

## Disarming is a puzzle

A trap may carry a **disarm**: a sensor whose condition sets `MechanismFlag_Broken` (sticky until the cell resets):
- **Cut the line:** a tripwire's rope burned or cut away from range (`Clear`) disarms its trap.
- **Plug the vent:** a jet's nozzle filled with knit for 10 s (`Solid`, `armTicks` 600) welds it shut for good.
- **Burn the works:** a wooden mechanism box behind a wall (`Heat`) burns, and the trap it drives is broken.
- **Break the counterweight:** a `Drop` block hung on a rope ([interactions.md](interactions.md) `Scale`) falls safely
  when its rope is cut while no one stands under it.

A disarm's sensor box is visible (the rope, the vent, the wooden box), and its glyph follows [puzzles.md](puzzles.md)
"Readability" (a wooden box with an orange chimney mark wants fire).

## Trap rooms and placement

- Traps stand in shrines' approaches, mines, caves and the castle's tunnel ([structures.md](structures.md)), never on
  roads, in the village or within 48 m of a spawn.
- **Fog over traps** ([fog.md](fog.md) "Puzzle fog"): a mist chamber may hide a pit's spikes, but each trap in mist
  keeps its sound tell and a lantern within 12 m that clears the mist round it.
- A room holds at most 6 traps, 2 of them cyclic in one sight line (the eye can follow two rhythms, not more).

## Fairness in a session

- **Timed elements are known ahead.** Cyclic traps are functions of the tick; triggered ones carry the lead in their
  `MechanismMove`. A client draws every tell before the strike, whatever its ping (within the 20-tick maximum lead).
- **Damage is the server's.** A client predicts no trap damage, only the motion. A `Blade`'s Shove is a zone (`Shove`,
  issued with the zone lead at the strike's start tick), so the player's step predicts it: no correction.
- **Players use traps on each other.** Anyone can step on a plate while an enemy stands in the pit. Damage then has no
  attacker and gives no kill credit (as friendly fire's rule).

## `[trap-1]` as built

The owner asked for "moveable elements as traps" in the summit tower (2026-12-10). The first traps use the door set of
the building doors (mechanisms.md "Building doors") as the sliding stairs do: planned from the land structures, built
within 48 m of a player, driven from the tick, each segment sent `kSlabLeadTicks` (30) ahead. No sensor of `[pz-1]` was
needed: a blade is a cycle, and a crumbling block reads the feet the door set already has.

- **The plan:** `voxel::LandTrapsOf(site)`: a summit tower's `SummitTowerCourse::traps`, a goblin dungeon's log, and the log
  and the 2 blades of the maze under it ([goblin-mines.md](goblin-mines.md) "The maze").
  `sim::PlanBuildingDoors` makes each a template mechanism with `sim::TrapKind` `Blade` or `Crumble`, keys
  `sim::kTrapKeyBase + site index * 256 + k`.
- **`Blade` = 16:** a hinge about a horizontal pivot (the head on an iron arm, or a timber log on two rods), from
  -swing to +swing in `periodTicks / 2` and back, `kEaseSmooth` both ways (fastest at the bottom). A ghost while it
  swings (it is always swinging). It passes the bottom (p 0, exact) at `sim::BladeBottomTick`: phaseTicks +
  periodTicks / 4 + j x periodTicks / 2.
- **The strike** (`sim::TrapSet`, server per sim zone and offline, every tick before the players step): for a blade
  with a player within 40 m, `kTrapZoneLeadTicks` (30) before a bottom tick, a Shove zone goes out: a capsule on the
  hazard line under the swing's bottom (across the stair, or along the dungeon's tunnel), pushing the way the blade
  moves, 9 m/s along and 3 m/s up at its line, falling to 0 at its rim. On the bottom tick the feet in the zone's
  shape take `kBladeDamage` 20 (`DealDamage`, cause `Trap`; offline the player's own health). The push is the zone's,
  so a client predicts it; the damage is the server's. A player in the arc but off the line at the bottom tick is
  not struck (one tick of hazard per swing: readable, and the swing itself is the tell).
- **`Drop` = 12:** a slide along -y, p 0 in place .. maxPos fallen. The door set's step (every 10 ticks) sees feet on
  a block at rest (its top, grown by 0.2 m) and gives it two segments `kCrumbleLeadTicks` (24) ahead: a sag of one
  voxel in `kCrumbleSagTicks` (30; solid: a move of at most `kDropSagQ` keeps the layer, the tell) and the fall in
  `kCrumbleFallTicks` (30; a ghost: the feet fall through). Its `autoReturnTicks` (240) bring it back in 90 ticks (a
  ghost while it rises; `PushOutOfMechanisms` on arrival). It hurts no one; the fall does (at most 25, and none in a
  sandbox world).
- **The jam rule, tells by sound and dust, `--trap-run`, plates:** not built (`[trap-2]`, `[trap-3]`).

| Place | Traps | Timing |
|---|---|---|
| Summit tower, turn 1, the flight after the first sliding stair | one iron blade across the stair (pivot on an iron beam out of the south wall) | period 180 (a swing of 1.5 s) |
| Summit tower, turn 2, the flight after the wave | two blades, 1.75 m apart | period 144, phases 0 and 36 (a quarter apart) |
| Summit tower, the corner after the first flight (4 m up) | 4 crumbling blocks of 1.5 x 1.5 x 0.75 m | a fall of 3 m; the player lands on the floor unhurt |
| Summit tower, the corner after the bridge (14.375 m up) | 4 crumbling blocks | the player falls into the shaft |
| Goblin mine, where the low drift to the Mother Lode starts | a timber log 2 m long, swinging along the tunnel | period 168, 45 degrees each way |

## Stages

| ID | Stage | State | Commits (engine / game) | History |
|---|---|---|---|---|
| `[trap-1]` | **The first traps.** `DamageCause::Trap` (protocol 34), kinds `Drop` and `Blade` on the door set's cycles, `sim::TrapSet` (a Shove zone ahead, the strike on its start tick), the summit tower's 3 blades and 2 crumbling corners, the dungeon's log. Built 2026-12-13 | Built (headless; owner check 78) | see the history | [trap-1.md](../history/traps/trap-1.md) |
| `[trap-2]` | **Jets, spikes and slits.** Kinds `Jet` (from `[trap-1]`), `Spikes`, `Slit`; the jam rule; tells by sound and dust; plates (a `Weight` sensor of `[pz-2]`) that fire a trap; the tripwire (`rope` ids, the walk test); counters by spell in tests; goblins take trap damage. Est. 4-5 d | Designed | - | - |
| `[trap-3]` | **Disarms and trap rooms.** Disarm sensors, `Broken` by disarm, the rope log in a room, 3 room templates (`pit-hall`, `jet-stair`, `slit-corridor`), `--bot-trap` in a session. Est. 3 d | Designed | - | - |
| `[trap-4]` | **Tuning after the owner plays.** Damage, tells, periods. Small | Designed | - | - |

## Tests and headless checks

| Test | Proves |
|---|---|
| `Traps.CyclicPositionIsAFunctionOfTheTick` | `PositionAt` of a cyclic device equals a brute-force table over 10 periods; equal on a fresh client with no events |
| `Traps.EveryDamageGoesThroughDealDamage` | a server run with every trap kind: the damage counters equal the `DealDamage` counters with cause `Trap` |
| `Traps.TellComesBeforeTheStrike` | for every kind, the first hazard tick >= the tell's start + 24 ticks (0.4 s) on the server and in a lagged client's replay |
| `Traps.NoStrikeKillsFromFullHealth` | each kind's strike on a full-health player leaves health > 0 |
| `Traps.EachCounterWorks` | each table cell with a counter, cast through `sim::CastSpell`: the trap does not hurt the pilot that crosses after it |
| `Traps.JamEndsWhenTheIceGoes` | Frost jam holds while ice is in the box, then ends |
| `Traps.DisarmIsSticky` | a disarmed trap stays broken until `ResetsWithItsCell` |
| `Traps.SlitStopsAtKnit` | a bolt stops at a Barricade Wave |
| `Movement.BladeShoveIsPredicted` | a client crossing a cyclic blade's Shove: 0 corrections over 2 cm |
| `--trap-run <room\|all>` (game, offline) | each room: a pilot crosses with its counters, logs `Trap: <room> crossed, hits H, damage D`; screenshot `--camera trap:<room>` |
| `vortex_server --session=world.session ... --bot-trap` | bots cross a trap room under loss: `hashes equal`, `Entities: ... agree`, `Fight:` damage by cause `trap` |

## Contracts touched

| Contract | Change | Stage |
|---|---|---|
| Fight | `DamageCause::Trap = 8`, through `DealDamage` only; no attacker credit | `[trap-1]` |
| Wire format | `DamageCause` value, `MechanismKind` 12-16, `periodTicks` + keyframes in the desc | `[trap-1]`, `[trap-2]` |
| Movement | none: Shove zones exist; a `Drop` slab moving is a ghost (mechanisms.md "Collision with players") so a player falls through, as wanted | - |
| Replicated bodies | none new | - |
| Integer ops | a jet's Heat is a `MapMask` op (integer, as Thermal's); a tripwire's cut a `MapMask` | `[trap-1]`, `[trap-2]` |
| Verification | `Trap:` lines, their judge and planted fault | `[trap-1]` |

## Cost on the UHD 620

| Item | Cost (e) | Measured by |
|---|---|---|
| `StepTraps` | per trap in strike range per tick: capsule tests against players within 16 m, about 1 us; 6 traps in a room 6-10 us | `Trap:` exit line, max us |
| Cyclic devices | `PositionAt` 0.2 us each; the client poses those within reach only (`PoseMechanisms`) | `Mechanisms:` line's pose max |
| Network | 0 for cyclic traps after the spawn; 16 B per triggered strike; a jet's Heat op 25-60 B per strike (only when it meets voxels that change) | `Sync:` lines |
| GPU | traps are mechanism models; a jet's flame is fx particles under the fx-budget's caps (at most 64 particles per jet, 4 jets in view: est. 0.05 ms) | `GPU particles` at `--camera trap:jet-stair` |

## Rejected alternatives

| Rejected | Reason |
|---|---|
| Traps as rubble bodies (a real falling block) | an awake slot, not predicted, and it must be cleaned up; a kinematic `Drop` costs nothing and returns |
| Damage zones on clients | damage is the server's (Fight contract) |
| Hidden traps with no tell | readability rule 2; a trap must be learnable, not a coin toss |
| A trap per voxel material (lava floors everywhere) | lava stays a hazard of the scan where it exists; traps are authored places |

## Open questions (each with the recommended answer)

1. **Do traps hurt in a sandbox with no PvE?** Recommended: they follow goblin damage: where goblins hurt players,
   traps do; in the fight arenas there are none.
2. **Kill credit when a player springs a trap on another?** Recommended: none (no attacker), as friendly fire.
3. **Can players build traps?** Recommended: not now; the spells are the players' traps (Rune Trap).
4. **The largest strike?** Recommended: 35 (a falling block) and 45 at most for any later kind.
5. **Do cyclic traps run with nobody near?** Recommended: they are functions of the tick; nothing runs, nothing costs.
6. **Do traps reset?** Recommended: with their cell (idle regeneration); offline never in one run.
7. **Arrow slits against bodies?** Recommended: a body stops a bolt (carrying a crate as a shield is fun and honest).
8. **Traps in the castle event?** Recommended: not in `[trap-*]`; castle-siege.md decides with `[castle-10]`.
