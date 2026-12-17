# Interactions: counterweights, pulleys, floating and burning objects, ice, flow, moving platforms

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[puzzles|puzzles]] · [[traps|traps]] · [[mechanisms|mechanisms]] · [[spread|spread]] · [[magic|magic]] · [[shred|shred]] · [[networking|networking]]

| | |
|---|---|
| Status | Designed 2026-12-10. `[phys-6]` (riding) built 2026-12-17. The other stages are not built. |
| Decided | - The owner, 2026-12-10 ("more physical simulations/interactions", in the request quoted in [puzzles.md](puzzles.md)).<br>- Us (this design): each interaction is the cheapest rule that looks physical: an integer device where the outcome decides a puzzle, real Jolt physics only where it is visible and cheap, and every terrain change an integer-exact op. Water and lava flow only through rules that exist or are designed ([spread-S4], the pour grid). |
| Next | `[phys-1]` (the scale) after `[pz-2]`. |
| Open | "Open questions" 1-8, each with the recommended answer. |
| History | [phys-6-2026-12-17.md](../history/interactions/phys-6-2026-12-17.md): the plan of `[phys-6]` as designed |
| Marks | **(m)** measured, **(c)** computed, **(e)** estimate. Code read at engine `81b2fb1` (`kPlayerRuleRevision` 10). |

Related: [mechanisms.md](mechanisms.md) (levers, winches, load ropes, "The drag", "LMB, the hands"),
[puzzles.md](puzzles.md) (devices and sensors, `Weight`), [spread.md](spread.md) (fire ids, liquid S4),
[magic.md](magic.md) (ice and floe, Molten Pour's pour grid `sim::RunPourGrid`, zones), [shred.md](shred.md) (Part 2
R1-R7, the load check), [networking.md](networking.md) ("Entity replication", "Player movement").

## Decision in brief

Each item below says what it is, who decides, what it costs and which budget it obeys. The budgets that bind all of
them:
- **L8:** a body with no ready terrain collider is frozen. Nothing here makes a body move over unloaded terrain.
- **L9:** pieces under 8 voxels are particles; rubble has a lifetime and global caps.
- **Piece slots:** a new body asks `sim::TakePieceSlot` (2 a tick, 64 awake, 256 live). Nothing here makes bodies on
  its own except the crate hatch ([puzzles.md](puzzles.md), at most one live crate per hatch).
- **Integer ops:** every terrain change is a `WorldOp` (`MapMask`, `ClearMask`, `SpreadStep`, the pour grid's ops), so
  hashes stay equal.

| Interaction | Model | Decides | Wire | Stage |
|---|---|---|---|---|
| Counterweight, balance, pulley | `Scale`: a device pair whose travel follows the integer weight difference | server (`Weight` sensors) | `MechanismMove` | `[phys-1]` |
| Updraft and Punch move bodies | the existing zones push awake bodies too (server physics) | server | body samples (as any stage-6 body) | `[phys-2]` |
| Floating objects | buoyancy from the land's fixed water level on bodies | server physics | body samples | `[phys-2]` |
| Slick ice | exists: `sim::StepPlayer`'s slick rule on ice and floe | every peer (movement rule) | - | built |
| Ice that breaks | `ice_thin`: a voxel id that cracks under feet and is cleared by an integer op | server | `MapMask` | `[phys-3]` |
| Burning objects | a body that took Heat burns for a time, lights what it rests on and burns away if wooden | server | an `EntityBurn` event | `[phys-4]` |
| Water flow | [spread-S4]'s liquid rule from an authored, finite reservoir behind a sluice | lockstep (S4) | `SpreadStep` | `[phys-5]` |
| Lava flow | authored lava vents that run Molten Pour's pour grid on a timetable | server (`sim::RunPourGrid`) | the pour grid's ops | `[phys-5]` |
| Riding moving platforms | `sim::StepPlayer` carries a player standing on a moving mechanism by its timetable | every peer (movement rule) | none new | `[phys-6]` |

## Counterweights, balances, pulleys (`[phys-1]`)

A **`Scale`** (`MechanismKind` = 17, wire) is a pair of slides linked as one device: pan A and pan B (or a gate and its
counterweight basket). Its `p` is pan A's position; pan B is drawn at `maxPos - p` (a pulley: one up, one down).

- **The rule (integer, server):** two `Weight` sensors ([puzzles.md](puzzles.md)), one per pan. Every 6 ticks the
  server compares them: if `wA - wB > deadband` pan A moves down toward `minPos`, if `wB - wA > deadband` toward
  `maxPos`, else it stops. Speed is fixed (1 m/s, est.), so a segment is made only when the sign changes:
  `MechanismMove` with the lead, as a lever. The deadband (default 20, a quarter of a player) stops it from twitching.
- **What weighs:** players (80), bodies (`sim::BodyWeight`: voxel count x material density / 64), conjured voxels
  standing on a pan's top (1 per 8: a Barricade Wave of 1332 knit voxels weighs 166, two players). So conjured matter
  is a timed weight: the pan rises again when the knit expires.
- **Puzzles:** a portcullis on a pulley that a crate in its basket raises; a balance bridge that levels when the two
  pans hold equal weight (a `Weight` difference sensor: |wA - wB| <= deadband); a lift that a party rides by standing
  on one pan while one player stays on the other.
- **Players on a moving pan** need riding (`[phys-6]`). Before it, pans carry bodies and conjured matter only, and a
  player on a pan that starts to move is pushed off as a closing door pushes (mechanisms.md "arrival push-out").
- **Cost:** two sensors every 6 ticks while a body or player is within 8 m: about 10 us (e).

## Updraft and Punch move bodies; floating objects (`[phys-2]`)

- **Zones on bodies.** Today Lift and Shove zones act on players in `sim::StepPlayer`. The server's physics step also
  applies them to **awake dynamic bodies** (and wakes resting ones) inside the zone's shape: Lift sets an upward
  velocity target (9 m/s, capped by the body's mass: heavier than 500 voxels rises at half speed), Shove and Impulse an
  impulse along their axis. Server-only: the body's motion goes to clients as samples. Offline the same code. A puzzle:
  Updraft lifts a crate up a shaft onto a plate; Punch shoves a barrel off a ledge onto a scale.
- **Floating.** The land has water at fixed levels (land.md "Water at fixed levels"). For an awake body whose box
  meets a water column, the server adds buoyancy: `F = rho_water * g * submerged volume` from the body's voxel count
  and the share of its box under the column's water level (sampled at 4 corners), plus linear and angular drag in
  water (Jolt's `ApplyBuoyancyImpulse` with the water plane at that level). Wood, planks and knit-free rubble float;
  stone and iron sink. A floating crate drifts along the channel's slope (a fixed current per authored channel,
  `CurrentBox` in a template: a velocity added to the buoyancy call).
- **Budget:** only awake bodies are tested (64 at most); one column lookup per body per tick, about 1-2 us each: under
  0.15 ms per tick at the cap (e). A floating body at rest on the water sleeps as any body (Jolt's sleep), so a calm
  pond costs nothing.
- **Players swim** by their own rule ([swimming.md](swimming.md)), not by this buoyancy.

## Ice that breaks (`[phys-3]`)

- `ice_thin` (new palette id, `MaterialTableHash`): pale, cracked look, slick like ice, weak (hardness 0.5).
- **The rule (server):** a player whose feet stand on `ice_thin` for 30 ticks (0.5 s) starts a crack: the server emits a
  `MapMask` that turns the 2 x 2 m patch under the feet to `ice_cracked` (a tell: the look changes), and after 30 more
  ticks a `MapMask` to air (or to water if water lies under it). Integer ops through the stream; every peer applies
  them. A body heavier than 300 voxels does the same.
- **Re-forming:** an authored patch (a template's `ThinIceBox`) is set back to `ice_thin` 20 s after it broke, by one
  `MapMask`, only if no player stands within 2 m. So a puzzle never soft-locks. Ice from Flash Freeze stays the
  spell's (it expires); a Frost spell on air over water makes normal ice, not thin.
- **Puzzles:** cross the lake before it breaks (Dash), or freeze it solid with Flash Freeze (floe holds), or lay a
  Rising Spire bridge.

## Burning objects (`[phys-4]`)

- A replicated body (crate, barrel, plank rubble, a rope log) whose model has wood, planks or thatch and that a Thermal
  Heat map meets (the cast's Heat box against the body's box, server) gets **Burning** for 6 s: an `EntityBurn` event
  (8 B: NetId, end tick). Clients draw flames on it (fx, under the fx-budget's caps).
- While it burns: the voxel under its lowest point is ignited (`IgniteSphere` of radius 1 voxel every 30 ticks, the
  landing ignition rule of [spread-S1]); another body it touches catches after 1 s.
- At the end a wooden body is **burned away**: `EntityDespawn` with its crumbs as particles (L9: a model under the
  particle threshold). A stone or iron body only stops burning.
- A player holding a burning crate takes Burning damage through `DealDamage` (cause Blast with the Burning status, as
  fire's hazard scan) and drops it after 1 s (auto-drop).
- Frost on it (any Frost cast whose box meets it) ends Burning at once.
- **Puzzles:** carry a burning barrel to a brazier; burn the wooden counterweight of a gate away so the gate falls
  open.

## Water and lava flow (`[phys-5]`, after [spread-S4])

- **Water** uses [spread.md](spread.md)'s liquid rule unchanged ("Liquid": integer levels, down and sideways, never
  up, finite). A template authors a **reservoir**: a basin of `knitwater_8` behind a `Seal` (the sluice). Opening it
  lets the liquid run by the S4 rule into the next chamber; a `Wet` sensor there reads the level. No source cells
  (S4's rule): the reservoir is the volume, and the sluice room's reservoir is set back to full by one `MapMask` when the
  puzzle resets. Cost is S4's (est. under 1 ms per logical step for a reservoir of 2000 voxels, e).
- **Lava** has no flow rule of its own. A **lava vent** is a template object that runs Molten Pour's pour grid
  (`sim::RunPourGrid`, integers, built 2026-12-08) at a fixed point on a timetable: every 12 s it pours 480 voxels of
  slag that runs downhill, sets in bands and hurts through the existing hazard scan (cause `Lava`). The vent's slag
  expires like the spell's. So lava flow costs what one Molten Pour costs (est. 0.5-1 ms per pulse on the server).
  Puzzle: Frost on the stream quenches it (magic.md "Combos": quench) and makes a walkable crust.
- Both are server work in a session, lockstep or op-carried as their rules already are; nothing new crosses the wire
  but the existing ops.

## Riding moving mechanisms (`[phys-6]`)

A mechanism with the flag `MechanismDesc_Rideable` (16) carries who stands on its top. Every peer computes the carry from the
timetable, so a rider gets no correction.

- **The pose.** `sim::PoseMechanisms(tick)` puts a rideable body at its pose of tick + 1, at rest (velocity 0), before the
  players step. The body stays solid (`Layer::Dynamic`) while it moves. A crate rides it as a body on a moving body.
- **The carry.** `sim::RideAt(simulation, tick, state, tuning)` finds the pad under the player and fills `PlayerZones::ride`.
  It reads only quantised values: the `OnGround` flag, the feet over the top's rectangle, and the feet's height within
  `kRideUnderQ` (4) under and `kRideOverQ` (8) over the top at tick. `sim::StepPlayer` first moves the player by
  `pose(T + 1) - pose(T)`, then takes the usual step.
- **The way off.** A jump adds the platform's vertical speed. A step that ends in the air adds its horizontal speed to
  `PlayerState::push`, so the player leaves with the platform's speed. The speed is the mean of the last
  `kRideVelocityTicks` (4) ticks. A leap, a climb and a swim take nothing.
- **A wall stops the rider, not the platform.** With terrain in the space that the player would be carried into, the
  carry of that tick is 0. The platform goes on under the player.
- **Limits** (`sim::` checks them when the mechanism is made): a slide of kind `Portcullis`, `Warded`, with no anchors, at most 2 m/s
  (`kRideMaxSpeedQ`). The start and the stop are smooth. A hinge carries nobody.
- **Nobody is crushed.** A pad that moves into a player pushes them out: to the nearest free side, up to a step higher, else onto
  its top (`sim::PushOutOfMechanisms`, at every tick of its way). Who only touches its edge or its corner stays. A landing breaks a
  body that lies under the pad. A crate on top is safe.
- **Other riders on a client** are drawn in the past and the pads at the predicted tick. `sim::RideShift` moves a drawn player or
  body along with the pad under its foot (presentation only).
- **In the world: the hoist of the hill tower** (`LandStructureSite::lifts`, `sim::DoorSet` with `TrapKind::Lift`). The world
  map has 4 hill towers. A plank pad goes from a stone landing at the open back up to the timber floor, through a gap
  between the 2 joists. It waits `kLiftWaitTicks` (3 s) at each end and moves at most `kLiftSpeedQ` (1.8 m/s). A lamp hangs over it.
  Before this stage, a player had no way up to that floor. Nobody presses a key: the prompt says `Lift - step on`.
- **Contract.** `kPlayerRuleRevision` 12, protocol 45 (the flag in `MechanismDesc`).
- **Tests:** `Ride.*`, `BuildingDoors.ALiftGoesUpAndDownOnItsCycle`, `LandStructures.TheHillTowersLiftReachesItsFloor`,
  `Movement.RiderOnAMovingPlatformHasNoCorrection`, `Movement.RiderOnALiftHasNoCorrection`,
  `Movement.WalkingOnAMovingPlatformHasNoCorrection`, `Mechanisms.TheRideableFlagTravelsAndIsChecked`. Gate G44
  (`--camera lift`).
- **Not built:** a scale's pan that carries a player, the moving platform of the Ascent (`[ascent-3]`).

## Stages

| ID | Stage | State | Commits (engine / game) | History |
|---|---|---|---|---|
| `[phys-1]` | The `Scale` (balance, pulley, counterweight), `sim::BodyWeight`, conjured weight; a template `pulley-gate`. Needs `[pz-2]`. Est. 2-3 d | Designed | - | - |
| `[phys-2]` | Zones on bodies (Lift, Shove, Impulse), buoyancy and drag in fixed water, `CurrentBox`; `--float-demo`. Est. 3 d | Designed | - | - |
| `[phys-3]` | `ice_thin`, `ice_cracked`, the crack rule, re-forming patches; template `thin-lake`. Est. 2 d | Designed | - | - |
| `[phys-4]` | Burning bodies: `EntityBurn` (protocol bump), ignition under them, burned away, the hold rule, Frost ends it. Est. 2-3 d | Designed | - | - |
| `[phys-5]` | Reservoirs and sluices on [spread-S4]; lava vents on the pour grid; templates `sluice-room`, `lava-stair`. Needs [spread-S4] for water. Est. 2 d (lava) + 2 d (water) | Designed | - | - |
| `[phys-6]` | Riding moving mechanisms: `Rideable`, the carry step, kinematic bodies, player rule 12, the tests above; the hill tower's lift | Built 2026-12-17 | branch `feature/mech-riding` | [phys-6](../history/interactions/phys-6-2026-12-17.md) |

## Contracts touched

| Contract | Change | Stage |
|---|---|---|
| Wire format | `MechanismKind::Scale` 17; `EntityBurn`; the `Rideable` flag | `[phys-1]`, `[phys-4]`, `[phys-6]` |
| Movement | the carry step: `kPlayerRuleRevision` 12 | `[phys-6]` |
| Integer ops | thin ice and re-forming as `MapMask`; reservoirs reset by `MapMask`; vents through the pour grid's ops | `[phys-3]`, `[phys-5]` |
| `MaterialTableHash` | `ice_thin`, `ice_cracked` | `[phys-3]` |
| Replicated bodies | burned away is an `EntityDespawn`; zones wake bodies (a wake event, as today) | `[phys-2]`, `[phys-4]` |
| Fight | a held burning crate hurts through `DealDamage` | `[phys-4]` |

## Cost on the UHD 620

| Item | Cost (e) | Measured by |
|---|---|---|
| Scales | 10 us per active scale per 6 ticks | `Puzzle:` exit line |
| Zones on bodies | one shape test per awake body per live zone: under 0.05 ms per tick at 64 bodies and 8 zones | `Ticks: server:` with `--float-demo` |
| Buoyancy | 1-2 us per awake body in water | same |
| Thin ice | one feet test per player per tick on `ice_thin` (an id lookup) | `Movement` timings unchanged |
| Burning bodies | fx under the caps; 1 ignite op per burning body per 0.5 s | `GPU particles`, `Sync:` |
| Riding | one `PositionAt` and pose per step for a rider: under 2 us, replays included | `Ticks:` and the client's `Perf:` |
| Lava vent | one Molten Pour pulse per 12 s per vent within a zone | `Magic:` cost lines |

## Tests and headless checks

`Scale.HeavierPanGoesDown`, `Scale.ConjuredWeightExpires`, `Scale.DeadbandStopsTwitching`, `Bodies.UpdraftLiftsACrate`,
`Bodies.WoodFloatsStoneSinks`, `Bodies.CurrentCarriesAFloatingCrate`, `ThinIce.BreaksUnderAPlayerAndReforms`,
`ThinIce.OpsAreIntegerExact` (two simulations, same inputs, equal hashes), `Burning.WoodenCrateBurnsAway`,
`Burning.FrostEndsIt`, `Burning.HeldCrateHurtsThroughDealDamage`, `Sluice.FillsTheNextChamber` (after S4),
`LavaVent.QuenchMakesACrust`, and the riding tests above. Headless: `--float-demo` (a crate lifted, floated, carried by
the current: `Bodies: ...` lines and a screenshot), `--thin-ice-demo`, `--burn-demo`, and the drill `--bot-puzzle
pulley-gate` with `hashes equal`.

## Rejected alternatives

| Rejected | Reason |
|---|---|
| Real Jolt counterweights (rope plus bodies) for puzzles | a puzzle outcome must not depend on solver drift; the scale is integer and exact. Ropes stay for set pieces |
| A new flowing-water simulation for puzzles | S4 is designed, lockstep and integer; a second rule would be a second contract |
| Lava as a new liquid in S4 | the pour grid already runs hot metal downhill in integers; a vent reuses it |
| Fire spread inside object models | object models are not in the spread index; a body-level Burning flag gives the look and the effects for a fraction of the cost |
| Swimming | a player rule of its own: [swimming.md](swimming.md) |
| Players riding without a rule change (server-only carry) | the client would predict a fall and correct every tick |

## Open questions (each with the recommended answer)

1. **Do conjured voxels weigh?** Recommended: yes, 1 per 8 voxels standing on the pan: timed weights are good puzzles.
2. **Do players float?** Settled: they swim ([swimming.md](swimming.md), `[swim-1]`).
3. **Riding hinges?** Recommended: no; slides only.
4. **Lava vents in the open world outside puzzles?** Recommended: only in authored places (a mine's deep chamber),
   never on roads.
5. **Does thin ice exist in nature (lakes in winter)?** Recommended: not now; only in templates. The weather's snow is
   presentation.
6. **Burning bodies in PvP?** Recommended: yes, a thrown burning barrel is a fine weapon; its damage is Thermal's
   hazard rule, at most 15 HP/s.
7. **The water current: from the land map's river flow?** Recommended: authored `CurrentBox`es only for now; a river
   current from land.md's flow field is a later stage.
8. **The pulley's speed?** Recommended: 1 m/s; tuned in `[pz-6]`.
