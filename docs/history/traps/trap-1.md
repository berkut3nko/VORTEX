# [trap-1] as built: blades and crumbling blocks (2026-12-13)

[[../../design/traps|traps]] · [[../../design/summit-tower|summit tower]] · [[../../ROADMAP|roadmap]]

Branch `feature/traps` in both repositories. The system as it is: [design/traps.md](../../design/traps.md)
"`[trap-1]` as built". This file keeps the decisions, the measurements and the findings of the stage.

## The request

The owner, on the summit tower (2026-12-10): "make it floorless, maybe like big spiral stairs with broken segments,
moveable elements as traps". The sliding stairs of `[tower-2d]` were the first moving trap. `[trap-1]` adds swinging
blades and crumbling blocks, in the tower's spiral and in one other place (the goblin dungeon).

## Decisions

1. **Door-set traps, no sensor.** The blades and the crumbling blocks are planned and driven as the sliding slabs are:
   `sim::PlanBuildingDoors` makes them from `voxel::LandTrapsOf(site)`, `sim::DoorSet` builds them within 48 m and
   sends each segment 30 ticks ahead. A blade is a cycle. A crumbling block reads the feet that the door set already
   has. No `[pz-1]` sensor and no new event go on the wire.
2. **`Blade` came forward from `[trap-2]`; `Jet` went to it.** The owner asked for swinging blades; `Jet` needs a
   trigger of its own.
3. **A predicted push, a server-side strike.** A blade's push is a `Shove` zone sent 30 ticks before the bottom of a
   swing, so a client predicts it (no correction). The damage (20, `DamageCause::Trap`) lands on the bottom tick
   through `Server::Impl::DealDamage`, counted where a goblin's is (`sim::IsFoeCause`, so a `pve` sandbox applies it).
   One tick of hazard a swing: the blade itself is the tell.
4. **Never a kill from full health.** 20 for a strike, at most 25 for the fall after it (`Traps.ABladeStrikePushesAndNeverKills`).
5. **No new bodies.** The traps are mechanisms of the door set: its budget (32 live, 4 builds a step) and its drop
   distance (64 m) hold them (L9). A fallen block rises back after 240 ticks.
6. **Protocol 34, cause 8.** The gang branch has protocol 33 and `DamageCause::Gang` = 9 (its decoder refuses 8, which
   was reserved for `Trap`). When both branches merge: `kMaxDamageCause` = 9, `sim::IsFoeCause` covers Goblin, Gang and
   Trap, `kProtocolVersion` = 35, and the version comments name both.

## Placement and timing

| Place | Traps | Measured window |
|---|---|---|
| Summit tower, turn 1, the flight after the first sliding stair | 1 iron blade, period 180 | 66 ticks of starts that pass; 8 of 30 starts struck |
| Summit tower, turn 2, the flight after the wave | 2 iron blades, period 144, phases 0 and 36 | 42 ticks; 10 of 24 starts struck |
| Summit tower, the corner after the first flight | 4 crumbling blocks | a walker crosses at walking speed; a player who stands falls 83 ticks later |
| Summit tower, the corner after the bridge | 4 crumbling blocks | as above |
| Goblin dungeon, the tunnel to the boss hall | 1 timber log, period 168 | `Traps.TheServerSwingsALogAndItsDamageGoesThroughDealDamage` |

## Measurements (dev build, 2026-12-14)

- **The trap step** (`sim::TrapSet::Step`, the tower's 3 blades, one player): 0.11-0.24 us a tick on average, at most
  10-30 us over two runs (`Traps.TheTowerBladesSwingOnTheirCycle`).
- **The server** (`Server::Impl::StepTraps`, the dungeon's log, one player, `TrapLine`): 0.0002 ms a tick on average,
  at most 0.0134 ms (`Traps.TheServerSwingsALogAndItsDamageGoesThroughDealDamage`).
- **The push:** a strike carries the feet 1.45-2.21 m (`Traps.ABladeStrikePushesAndNeverKills`).
- **The client:** a blade or a block is one more mechanism that `sim::PoseMechanisms` poses, as a sliding slab is
  (estimate: no measurable change).

## Findings

1. The door set builds at most 4 mechanisms a step (`DoorBudget::buildsPerStep`). The tower has 17 mechanisms, so a
   test must wait 5 steps (50 ticks) before every trap exists.
2. The structure bench (G24) found 2 defects in the first build. The dungeon log's beam touched the tunnel's roof of
   natural ground ("top under ground"); its pivot moved down to 2.375 m. The tower blades' bars hang from the wall at
   one end; they carry `FortTrim_Free`.
3. Not built: pressure plates, goblins hurt by traps, tells by sound and dust, the jam rule (`[trap-2]`, `[trap-3]`).
