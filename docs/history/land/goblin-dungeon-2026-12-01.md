# The goblin dungeon of 2026-12-01 (`[land-7c]`)

Frozen. The text of [land.md](../../design/land.md) "The goblin dungeon" until `[mine-1]` replaced its rooms with the
goblin mine ([goblin-mines.md](../../design/goblin-mines.md)).

### The goblin dungeon (`[land-7c]`)

Goblins hold the starter cave (`goblin dungeon`, one site with all its records). Its frame: the middle of the cave's
chamber on the chamber's floor, its front (+u) the cave's direction into the hill turned to the nearest quarter turn.
On a bench preset (no cave) the same rooms are dug under the ground, reached by a ramp of 1 in 2.5 from the surface
behind the guard room (the depth and the grade: "As built" below).
- **The entrance**: a palisade of lashed logs across the cave's mouth with a gate gap, 2 totems (a log, bone-white
  skulls of `bark_pale`, a torch) either side of the gap.
- **The rooms**, each a carved room on a stone floor, joined by tunnels 2.5 m wide and 2.75 m high (a ramp where the
  floors differ): the guard room (the chamber, 9 x 9 m: a table, stools, a weapon rack, standing torches); the store
  (crates and barrels); the sleeping den (straw beds of `thatch`, a fire); the pit room (a pit 3 m wide and 6 m deep
  across the room, a rope bridge of planks with rope rails over it, a scaffold down into it); the shaman room (a fire pit
  of embers in a stone ring, a cauldron, a totem, bone piles); the boss hall (11 x 10 m, 5 m high: a dais and a stone
  throne with a bone crown, torches, a gold hoard).
- **Torches** are `torch` voxels (emissive, the material table's own): no new material.
- Under ground a floor is a slab on the rock; where a room meets open air (a bench preset that falls away) its floor
  reaches 1.5 m under the lowest ground of its footprint, so nothing floats.
- **Reach**: the plan names the entrance (`walkFrom`, outside the palisade's gate) and the floor of every room
  (`walkTargets`, the pit room's far side); the bench's reach check walks there at a 0.5 m step and 2 m of head room.

**As built (2026-12-01):** `goblin dungeon` (`LandStructureKind::GoblinDungeon`, the `Dungeon` group and role), one site
planned before the wayside fill when the bake placed a cave and its rooms keep out of Hollowkeep's 30 m (the rule of every
site); the wayside sites keep 38 m from its middle and 24 m from a
point 13.5 m into the hill. Its frame: the chamber's middle, the front turned to the quarter turn nearest the line from
the mouth to the chamber.
- **One floor.** On the map the floor is the cave tunnel's floor at the chamber (the axis less 0.55 of its radius): the
  guard room's stone fill raises the chamber's floor 1.3 m to it, so the tunnel walks straight in. On a preset the floor
  lies 7.8 m under the ground 19.5 m behind the guard room, and a ramp of 1 in 2.5 (a sloped Beam of stone under a sloped
  Beam of air, 2.5 m wide and 2.75 m high) climbs those 19.5 m to the surface on any slope at any turn. The design's 1
  in 2.2 is changed to 1 in 2.5: the 19.5 m ramp then ends 7.8 m over the floor, which leaves 2.8 m of rock over the
  boss hall's 5 m on level ground, and its 0.125 m voxel rises repeat every 0.3125 m, an even stair underfoot.
- **Cells.** Each room and tunnel is a carved cell: a stone block from 1.5 m under the floor (or 1.5 m under the lowest
  ground of its footprint, where a slope falls away under it) to the floor, and air over it. The rock round a cell is
  the terrain's; no wall or ceiling record is laid under the ground (the bench's `top under ground`). The rooms in the
  frame (u into the hill): the guard room 9 x 9 m on the middle, the pit room 8 x 8 m and the boss hall 11 x 10 m (5 m
  high) along +u, the store 6 x 6 m and the sleeping den 7 x 7 m to either side, the shaman room 6 x 6 m off the pit
  room's far side; tunnels of 4 m between them.
- **Fittings.** The guard room: a table, 2 stools, a weapon rack with 3 iron spears, 2 standing torches. The store: 5
  crates (one stacked) and 3 barrels, a torch. The den: 5 straw beds round a cookfire. The pit room: the pit 3 x 8 m and
  6 m deep with a mud floor, a plank bridge 1.5 m wide with 2 rails on 4 posts, a scaffold of 4 posts and 3 decks down
  into it, 2 torches. The shaman room: a fire pit, an iron cauldron, a totem, 2 bone piles. The boss hall: a dais, a
  granite throne with a bone crown, a gold hoard, 4 torches. The entrance: a palisade of 14 logs (2 wings of 7, each log
  on its own ground, every second one 0.25 m higher) 2 m outside the mouth (on a preset, at the ramp's top) with a gate
  of 2.5 m, and a totem 0.75 m outside either side of the gate.
- **Light.** Only standing torches (a post with a `torch` head), the 2 fires and the 3 totems' torches: 14 `FortLight`s
  in the plan. The game makes a scene light of each (`BuildSettlementLights`, whatever the dungeon's distance from the
  plaza).
- **Reach.** `walkFrom` is 1.5 m outside the palisade; the 7 targets are the guard room, the store, the den, both sides
  of the pit room, the shaman room and the boss hall.
- **Bench.** `--bench all`: the dungeon on every preset at 4 turns and on its site (`site:19` on the first map), 0
  defects (first: 3 `near miss` between rack, barrels and crown pieces a voxel apart, and the shaman's totem torch
  `top under ground` at the room's ceiling). Tests: `LandStructures.GoblinDungeonGoldenHash`,
  `LandStructures.TheGoblinDungeonStandsInTheCave`, `Bench.TheGoblinDungeonReachesEveryRoomUnderAPreset`.
- **Cost (2026-12-01, the owner's new PC, m).** On the first map: 138 records at (-140, 77) m, the plan with the other 42
  sites in 0.052 s; chunk generation round it (`vortex_land --chunk-cost`, one thread, 32 x 32 columns) 75 us per chunk
  (8754 chunks) against 75 us without it (8548 chunks): the stamping cost is in the noise. In the game the plan's 14
  lights are scene lights (`Settlements: ... 14 in the goblin dungeon`); the entrance, the lit guard room and the boss
  hall in headless screenshots (`--camera=-100,37,66,1.5708,-0.12`, `-136.5,33,77,...`, `-161,33,77,...`).
