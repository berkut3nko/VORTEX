# Swimming: the player in water

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[water|water]] · [[interactions|interactions]] · [[networking|networking]] · [[magic|magic]]

| | |
|---|---|
| Status | `[swim-1]` built 2026-12-16: the swim rule in `sim::StepPlayer`, the climb out, casts from under water, foes that stay out of deep water, the figures' swim pose, the splash, the breath limit with its bar. Not checked in a window (the owner's check 90). |
| Decided | - The owner, 2026-12-16: "Add swimming" for the castle's flooded cave route, in place of ramps and steps.<br>- The owner, 2026-12-16, on breath: "breathing underwater, after delay player start takes damage, some stylized ui slidebar".<br>- Us (this design): the points under "Choices". |
| Next | Nothing planned. |
| Open | None. |
| Marks | **(m)** measured, **(c)** computed, **(e)** estimate. Code read at engine `b8f188c`. |

Related: [water.md](water.md) (how water looks, from air and from inside), [networking.md](networking.md) "Player movement"
(one rule on server, client and offline), [land.md](land.md) "Water at fixed levels" (nothing moves water).

## Choices

| Point | Choice | Why |
|---|---|---|
| Breath | 20 s, then 10 health a second, full again after 3 s in air ("Breath"). | The owner asked for a limit. 20 s is 49 m of tunnel at the slow speed. A swimmer who turns back in time always lives. |
| Where breath counts | In every session where players have lives, in every phase of a round, and offline. | The open world has no round. A sandbox with no `pve` and no `pvp` hurts nobody, so the breath stays full there. |
| Who decides it | The server. The client shows the server's value and predicts nothing. | Breath moves no player, so a late value is never a correction. The delay of the bar is one round trip. |
| Up | Jump held. | The bit is there, and it is the key a player tries first. |
| Down | Look down and swim forward. No key. | All 8 bits of `PlayerInput::buttons` are in use. A new byte on the wire buys little. |
| No input in deep water | The player rises slowly (0.3 m/s). | A player who lets go of the keys, or whose connection stops, comes up. |
| The capsule | Stays upright, 1.8 m high and 0.6 m wide. | A second shape is one more state to predict. It costs level design 1 rule: the lowest tunnel. |
| Wire | Protocol 41: `DamageCause::Drown` 11, and the owner block's `breath` u8 after `killSeq` (66 B). `PlayerFlag_Swimming` is bit 3 of the flags byte that the owner block and the remote record already carry. | One byte is enough for a bar of 120 steps. |

## The rule

`sim::StepPlayer` reads the water once for each step (`sim::PlayerWaterAt`), from the voxels of `PlayerZones::world`, at the
feet quantised to q (1/16 voxel). Server, predicting client and offline game read the same voxels of the same column.

1. **What is water.** A voxel with `MaterialFlag_Liquid` that does not glow. Lava is not water: a player sinks in it as
   before. Plants in the column (reeds) do not end it.
2. **The depth.** The distance from the feet up to the top of the water in the feet's column, in q. The read stops at
   2.0 m. The column is **open** when air is over it. Rock or ice over it makes it closed.
3. **Dry feet, wet eye.** A crater in a lake's bed stays dry, because nothing moves water. When the feet are dry and the
   eye is in water, the player is in deep water. So a jump in the crater takes the player back into the lake.

| State | Starts | Ends |
|---|---|---|
| Walks | depth under 0.4 m | - |
| Wades | depth 0.4 m or more, not swimming | the wish falls from 100 % at 0.4 m to 65 % at 1.25 m |
| Swims (`PlayerFlag_Swimming`) | depth 1.25 m or more (or the eye in water), and not rising faster than 2.5 m/s | depth under 1.0 m, a rope that is climbed, or a climb out |

The gap of 0.25 m between start and end stops a flicker at the shore. The swimmer floats with the feet 1.30 m under the
surface, so the eye is 0.32 m over it. This is between the two, and a small wave of the depth changes no state.

### Swimming

- **Speed.** 65 % of the walk speed and 50 % of the run speed: 2.47 m/s and 3.5 m/s. A charge, a chill and a pin cut it
  as they do on land. A root stops the swimmer at once.
- **Drag.** The player's own horizontal velocity moves toward the wish by at most 10 m/s^2, so a swimmer glides. The
  vertical velocity moves toward its target by at most 12 m/s^2, or by 12.5 % of the difference each tick when that is more.
- **At an open surface** (depth under 1.9 m) the player floats: the target is 3/s times the distance to the float line,
  at most 0.6 m/s. Forward moves level, whatever the look is, down to a pitch of -30 degrees. A steeper look dives.
- **Deeper, or under a ceiling,** forward follows the look in 3 dimensions. Jump adds 1.8 m/s up. With no input the player
  rises at 0.3 m/s. A level look with forward keeps the depth. A swimmer who touches a roof slides along it
  (`PhysicsWorld::UpdateCharacter`: Jolt would count the roof as a steep slope and stop the player).
- **Push.** A knockback works in water. It loses about 17 cm/s each tick: the glide takes up part of its decay
  (`kPushDecayWater` 20; air 1, ground 45).

### The climb out

At an open surface, with the feet 0.5 m to 1.9 m under it, **Jump held and a move key toward a bank** climbs out. The step
reads the voxel column 0.5 m ahead of the feet along the move. It looks for the lowest place to stand: a solid voxel with
1.8 m free over it. The place is at least 0.35 m over the feet and at most 1.125 m over the water. When it finds one, the
player leaves the water with the speed that takes the feet 0.12 m over the ledge: `sqrt(2 g (h + 0.12))`. No state is kept.
While the feet are still in the water, each tick computes the speed again for the height that is left.

### Falls

Water slows a fall from the first tick in it: what is over 3 m/s loses 12.5 % each tick, wading or swimming. No damage
rule changes: `sim::FallDamage` reads the speed at the landing, and that is now lower. From 10 m, 1 m of
water is enough for no damage. Computed from the drag: 1.25 m is enough to about 20 m of fall, and 3 m to about 50 m.
The cap is 25 HP, as on land. See "Measured".

### Other moves

| Move | In water |
|---|---|
| Dash | Half the speed: 4 m in 18 ticks, level, then the carry of any dash (under 1.2 m). Its wind (the Impulse zone) is as long. |
| Meteor Leap | Launches as on land, from any depth. It ends when the player swims. |
| Updraft, Rising Spire | The Lift's speed is the lowest vertical speed, as on land. |
| Rope | A climb volume takes the swimmer at forward. It wins over swimming. |
| Held objects | Stay in the hands. Nothing changes. |
| Slick ground | Does not act on a swimmer. |

## Breath

One table holds the numbers: `sim::BreathRules` (`kBreathRules`). One function makes one tick: `sim::StepBreath`.

| Head | Breath | Damage |
|---|---|---|
| under water | from full to empty in 1200 ticks (20 s) | none |
| under water, empty | stays empty | 5 every 30 ticks (10 a second), the first one 30 ticks after empty |
| in air | from empty to full in 180 ticks (3 s) | none, from the first tick in air on |

- **The head is under water** when the voxel at the player's eye (the feet plus `PlayerTuning::eyeHeight`, quantised to q)
  is water: `sim::HeadUnderWater`. It reads the simulation's voxels, not the camera. A swimmer at the surface has the
  eye 0.32 m over the water and loses no breath.
- **Any water counts**: a lake, a flooded room, water that a spell or an edit put round the head. Lava does not (it burns).
- **The server** keeps `FighterState::breath` and steps it after each player's step (`Server::Impl::StepPlayerBreath`).
  The damage goes through `DealDamage` with `DamageCause::Drown` and no attacker. An enemy who hit the player in the last
  5 s gets the kill, as for a fall, in `Live` only. A dead player and a spectator do not breathe.
- **A new life** and a new player of a slot start with a full breath. A player who leaves takes the breath along.
- **The castle event on a world server**: in the dome in `Live` the hit is the event's. In the band and before `Live`
  it is the open world's.
- **Offline** the game calls the same `sim::StepBreath` with the same head test. At 0 health the player wakes at the spawn.
- **Texts**: the kill feed and the death screen of a fight say `DROWNED`. The open world says `DROWNED - you wake in the
  village in N s`.

### The breath bar

`BreathBar` (`vortex.core:hud`, drawn with the HUD canvas) at the bottom centre, over the status row.

- It slides in within 0.25 s when the breath is not full, and out when it is full. At the surface there is no bar.
- The fill follows the value smoothly. The number at the right is the seconds that are left. 3 marks show the quarters.
- Over 40 % it is light blue. From 40 % on it is amber and pulses once a second, from 20 % on red, twice a second.
- Empty: the panel itself pulses red, and `OUT OF BREATH` stands over it. Each hit also shows the edge and the sound of
  any other damage.
- Small bubbles rise from the fill's end while the breath runs down.
- The place holds at every text scale and covers no minimap, vitals, hotbar, status row or prompt
  (`BreathBar.ItsPlaceCoversNoOtherPartOfTheHudAtAnyTextScale`).

## Spells

- **A ray that starts in water goes on through it.** `voxel::World::Raycast` skips the liquid that its origin is in, until
  it leaves it. So casts, the use key, the hands, the rope tool and the camera's pull-back work under water. Before, such
  a ray ended at the eye. A ray from air still ends at the surface.
- **Building spells** fill air only. They make nothing in water.
- **Frost.** Flash Freeze makes a floe slab on the surface. A floe is solid: it closes the column, and a player under it
  swims under it. It melts after 15 s, or sooner from Heat. A player can climb onto it. A
  swimmer held under a floe loses breath.
- **Fire.** Burning ends when the feet are 0.6 m or more under the water (server and offline; `sim::RunScheduled`). Goblins
  too.
- **Craters** in a bed or a bank stay dry. The water beside them stands as a wall ([land.md](land.md)).

## Foes and villagers

Goblins and smugglers do not swim. `TryStep` refuses a step to a floor with more than 0.9 m of water over it, unless the foe
is already in water that deep (it must be able to walk out). They stop at the bank, and throw if they can. The
villagers walk their own paths, which cross no deep water.

## Looks and sound

Presentation only.

- **Figures** (own and others): `scene::Clip::Swim` (the body level, a crawl stroke, its pace by the speed) and
  `scene::Clip::Tread` (upright, arms and legs scull), blended in over 0.25 s from `PlayerFlag_Swimming`.
- **Splash** (`fx::SpawnSplash`): drops and a ring at the surface when a player enters faster than 2.5 m/s, and small
  drops at the surface while a player swims there.
- **Sound** (offline, as all movement sounds): `sfx.foot.water` for a wade step, for each stroke and, louder, for the splash.
- **First person:** the view is the eye's, as before. Under water [water.md](water.md) draws it.

## Limits for level design

| Limit | Value | From |
|---|---|---|
| Lowest flooded tunnel | 1.875 m (15 voxels) high. 1.75 m does not pass. Use 2.25 m or more on a main route | measured, `Swim.AFloodedTunnelIsSwumFromEndToEndWithNoAir` |
| Narrowest flooded tunnel | 0.75 m (6 voxels) wide, as tested. Use 1.5 m or more | measured, same test |
| Air gap over the water in a tunnel | 0.5 m lets a surface swimmer through. Under a lower gap the player dives | measured, `Swim.ATunnelWithAnAirGapKeepsTheSwimmerOffTheRoof` |
| Highest ledge out of water | 1.125 m (9 voxels) over the water, with 1.8 m free over it. 1.25 m does not work | measured, `Swim.ItClimbsOntoALedgeUpToNineVoxelsOverTheWater` |
| Ledge width | 0.75 m or more. The bank test reads one voxel column ahead, so a narrow post can be missed | from the rule |
| Depth to climb from | water 0.5 m deep or more at the ledge. From less, walk or jump | from the rule |
| Speed | 2.47 m/s, with Run 3.5 m/s | measured |
| Longest dive before the first damage | 50 m, with Run 71 m (20.5 s) | computed from the measured speeds |
| Longest dive to death with full health | 74 m, with Run 105 m (30 s) | computed |
| Suggested distance between air pockets | 35 m or less: it leaves a third of the breath to a player who does not run | advice |
| Water that foes do not enter | more than 0.9 m deep | from the rule |

## Contracts

| Contract | Change | Test |
|---|---|---|
| Movement | `kPlayerRuleRevision` 11; the water read is in the quantised feet's column | `Swim.*`, `SessionFile.BuildHashSeesThePlayerRuleRevision` |
| Dry land | With no water at the feet and the eye the step is bit for bit the one of revision 10 | `Swim.DryLandIsTheSameWithAndWithoutTheWaterRead`, `Movement.NoCorrectionAbove2cmOnFlatGround` |
| `World::Raycast` | Skips the liquid of its origin | `Swim.ARayFromUnderWaterGoesThroughTheWater` |
| Wire | Protocol 41: `DamageCause::Drown` 11, the owner block's `breath` (`kSnapshotOwnerBytes` 66) | `FightWire.*`, `GoblinWire.*` |
| Breath | The server's breath equals `sim::StepBreath` over the server's positions, tick for tick | `Breath.*` |

## Measured

2026-12-16, a Windows PC that other builds shared, so the times are estimates to about 30 %. `Swim.CostOfTheStep` runs all
cases in one binary.

| Step of one player | Time |
|---|---|
| on land, without the water read | 3.4 us |
| on land, with the water read | 3.5 us |
| at the surface | 2.4 us |
| under water | 2.6 us |
| at a bank with Jump held | 2.8 us |

A fall from 10 m:

| Water | Speed at the bed | Damage |
|---|---|---|
| none | 13.9 m/s | 14 |
| 0.5 m | 12.7 m/s | 1 |
| 1.0 m | 9.5 m/s | 0 |
| 1.5 m | 6.4 m/s | 0 |
| 2.0 m or more | the player floats | 0 |

## Checks

| Check | What it shows |
|---|---|
| `Swim.*`, `Breath.*` (sim), `Breath.*` (net), `BreathBar.*` (core) | the rules above, with no window |
| `Movement.ASwimAcrossALakeNeedsNoCorrection` (net) | a bot swims, dives and climbs out for 30 s on a link with delay and jitter: 0 corrections |
| `Movement.ASwimWithLossIsCorrectedOnlyForLateInputs` (net) | the same swim with 5 % loss on 3 seeds: 0 snaps, and no more corrections than inputs that came after their tick |
| `--camera swim` ([verify](../../../docs/verify.md)) | the offline game on the world map: in from a bank, a dive, out again; a picture from the side |
| `--camera swim-breath` | the offline game: the player is held on a lake's bed; the bar at any moment (`--frames`), the exact ticks of empty and of the first hit |
| `vortex_server --session=engine/tools/server/sessions/world.session --land assets/world --clients 2 --client-window 48 --spawn-at=-100,0 --walk-out 1017 --walk-angle 176.6 --ticks 24000 --loss 0.05 --delay-ms 40 --jitter-ms 30` | 2 bots cross the lake and come back: `Client N swim: ...` about 300 m each, 0 snaps, `hashes equal` |
| Owner check 90 | the feel, in a window |

## Stages

| ID | Stage | State |
|---|---|---|
| `[swim-1]` | The swim rule, the climb out, casts under water, foes at the bank, pose, splash, bot, `--camera swim`, the breath limit and its bar | built 2026-12-16 |

## Rejected

| Item | Why |
|---|---|
| A low capsule for a swimmer (a dive through a 1 m gap) | One more shape on every side, and a stand-up test at the exit. Make the tunnel 2 m high. |
| Ballistic dolphin jumps in open water | They look wrong and they skip over the bank's design. Jump needs a bank ahead. |
| The breath in `PlayerState`, predicted by the client | It moves no player. It would put a counter in every replay and every state compare, for a bar that shows a late value well. |
| Currents | The land has no flow ([land.md](land.md)). |
