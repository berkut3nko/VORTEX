# Characters: the rig, villagers and goblins

[[../../../00 Docs Map|Docs map]] · [[../README|engine docs index]] · [[../ROADMAP|roadmap]] · [[fight|fight]] · [[settlements|settlements]] · [[land|land]] · [[../notes/net|net notes]]

| | |
|---|---|
| Status | `[chr-1]`, `[chr-2]` and `[chr-3]` built, not reviewed (2026-12-01): see "As built". |
| Decided | The owner, product roadmap (game repository `docs/product/roadmap-and-launch.md` 4.1, 4.3, 6.2 C4 and C7): animation between Minecraft and Hytale, no face animation; NPCs are voxel figures with a small idle motion and text dialogue on the HUD; the cave is a PvE dungeon. Us (this design, 2026-12-01): everything else. |
| Marks | (e) is an estimate. (m) is a measurement. Code read at engine `35b81d0`. |

## Decision

1. **A rigid-part rig.** A figure is 7 rigid parts (pelvis, torso, head, 2 arms, 2 legs) in a transform hierarchy.
   Each part is a small voxel model of 1/16 m voxels (a scene entity with no body). No skinning, no face.
2. **Clips in code.** Each clip is a short table of keys: Euler angles per bone and a pelvis lift. The clips: idle,
   walk, run, fall, cast, hit, die and attack. The animator blends them by speed and state. It is GPU-free, in
   `vortex.scene:rig`, with tests in `VortexSimTests`.
3. **Players: no wire change.** Each side drives a player's figure from what it knows: the feet's speed, the
   on-ground flag, the cast and the hit it sees, and death.
4. **Villagers are presentation.** Their places and loops come from the village plan and the server tick. Every
   client computes them alone. The dialogue is local. Nothing is sent.
5. **Goblins are the server's.** In a session the server steps them, every damage goes through
   `Server::Impl::DealDamage`, and a state message replicates them. Offline, the game steps them with the same sim
   code (`vortex.sim:goblins`).
6. **PvE in a sandbox.** A session key `pve = 1` lets goblins hurt players in a sandbox session: health, death and a
   respawn at the session's spawn. Players never hurt players there.

## The rig (`[chr-1]`)

- `scene::Bone`: `Pelvis`, `Torso`, `Head`, `ArmL`, `ArmR`, `LegL`, `LegR`. The pelvis is the root. Torso and legs
  hang on the pelvis; head and arms hang on the torso.
- `scene::RigDesc`: per bone its parent, its pivot (figure voxels in the parent's frame at rest) and its box (figure
  voxels from the pivot). `scene::HumanRig()` is 29 voxels tall (1.81 m); `scene::GoblinRig()` is 18 voxels (1.13 m)
  with a large head.
- Facing: a figure at yaw 0 faces -z, as `sim::LookDirection`.
- `scene::Animator` keeps the walk phase (advanced by the distance walked, one stride per cycle), the air blend, the
  ages of the last cast, hit and attack, and the time since death. `scene::Animate(animator, input, dt)` returns a
  `scene::Pose` (a local rotation per bone and the pelvis lift).
- Blending: idle to walk to run by the horizontal speed (walk weight from 0.2 to 2 m/s, run from 3.5 to 6 m/s); the
  fall pose by the air blend (in or out in 0.15 s); cast, hit and attack as layers on top (the arms, or the torso and
  the head) with a weight that rises and falls over the clip; die replaces all and holds its last key.
- `scene::BoneTransforms(rig, pose, feet, yaw, voxelSize)` gives each part's world transform. The game sets these on
  the part entities each frame (`Transform::previous` keeps the last frame, for the motion vectors).
- Cost: 7 instances per figure. 10 figures are 70 instances; the measurement is in "Stages".

## Villagers and dialogue (`[chr-2]`)

- **Places** (`voxel::PlanVillagers`, from `voxel::PlanLandStructures`): the smith outside the smithy's door, the
  innkeeper outside the longhouse's door, 2 traders at the market's stalls, a guard inside the gate of the village
  ring nearest the plaza (settlements.md "The village ring"; a lone village gate counts too; the plaza's edge without a
  gate), and up to 2 villagers at the nearest house doors. At most 8.
- **Loops**: each villager walks between its place and a second point 3-5 m away, and stands between walks. The
  position is a function of the server tick only (`voxel::VillagerAt`). A walk is at 1.2 m/s; a stand is 4-9 s,
  hashed from the villager's index. The height comes from a world ray on each side.
- **Dialogue files**: `assets/dialogue/<id>.txt`, one per villager. The format:
  - `name: <text>` names the speaker.
  - `@<node>` starts a node; the first node is the start.
  - A plain line is a line of text in the current node.
  - `> <answer> -> <node>` is an answer (at most 3 per node). The target `end` closes the dialogue.
  - `#` starts a comment line.
  `core::ParseDialogue` reads it and lists errors (a missing node, more than 3 answers).
- **Talk**: E on a villager within 3 m in the crosshair's direction (within 20 degrees) opens a HUD box: the name,
  the lines, the numbered answers. Keys 1-3 answer; E or Escape closes (Escape then never opens the pause menu). The
  villager turns to the player. The box has the bottom of the screen alone: the bottom HUD panels and bars are hidden
  while it is open. While the
  box is open, E does not pick up objects. The line shows letter by letter while the villager mumbles it
  (audio.md "Mumble"); the box has its full size from the start.

## Goblins (`[chr-3]`)

- **Places** (`voxel::PlanGoblins`): 2 goblins per room of the dungeon's `walkTargets` (1 in the guard room near the
  entrance, 3 in the boss hall, the last one the chief). At most 12.
- **State** (`sim::Goblin`): id, feet, yaw, health (50; the chief 120: 2 and 3 direct blasts of 42 since the regulation of 2026-12-01), brain state, target slot, and counters of
  attacks and hits (for the animation on the clients).
- **The brain** (`sim::StepGoblins`, once per tick): `Idle` (stand, turn now and then); `Chase` when a living player
  is within 14 m with a clear line from eye to eye (checked every 10 ticks); `Attack` within 1.4 m (a hit of 6, the
  chief 12, every 60 ticks); `Flee` from the target at 25 % health or less for 3 s, then back; `Dead` (it falls and
  stays 10 s, then is gone). A goblin never leaves 30 m from its home; past that it goes back.
- **Movement** is kinematic on voxels: 2.6 m/s (chase), 1.4 m/s (back), steps up 0.6 m, falls at most 1 m per tick;
  a solid voxel at knee or head height blocks the move; the move along x or z alone is tried next.
- **Damage to goblins**: a blast's damage with `sim::BlastDamageAt` at the goblin's feet; a spell's damage boxes with
  15 per hit. On the server each goes through `DealDamage` as a `sim::DamageEvent` with `goblin` set. Offline the game
  applies the same values.
- **Damage to players**: `DamageCause::Goblin` (6) through `DealDamage`.
- **Respawn**: when no player has been within 60 m of the dungeon's middle for 3 minutes, every dead goblin comes
  back at its home with full health.
- **Wire** (protocol 21): `MessageType::GoblinStates` (29), server to client on the events channel (taken on receipt),
  every 6th tick to each client with a goblin within 64 m of its feet (and one empty message when the last one leaves).
  6 bytes (the type, tick u32, count u8) and 19 bytes per goblin: id u16, feet as 3 x i32 in 1/256 m, yaw u8, health u8,
  flags u8 (the state, chief, moving, gone), attack and hit counters u8. The values: engine/docs/notes/net.md section 2.
  `GoblinWire.StatesRoundTripAtTheirSizes`.
- **Cost**: 12 goblins, one line check every 10 ticks each; the per-tick time is in "Stages".

## Stages

| ID | Stage | Acceptance |
|---|---|---|
| `[chr-1]` | The rig: parts, clips, blending; players' figures offline and in a session | pose tests; 10 figures' draw cost (m); a screenshot of a walking and of a casting figure. **Built** |
| `[chr-2]` | Villagers and dialogue | the placement and the loop are functions of the plan and the tick (a test); the dialogue parser (a test); a screenshot of the dialogue box. **Built** |
| `[chr-3]` | Goblins: the brain, damage, the wire, respawn | sim tests; a `vortex_server` bot run in the dungeon with hashes equal and entities agreeing; a headless offline script. **Built** |

## As built

Measured on 2026-12-01 on the owner's Windows PC (dev build, headless; except where a line says so, a parallel build shared
the machine, so the GPU figures are noisy).

- **[chr-1]** `vortex.scene:rig` (`scene::HumanRig`, `scene::GoblinRig`, `scene::Animate`, `scene::BoneTransforms`); the
  game's `Figures.cpp` builds the part models and poses 7 entities per figure. Offline the own figure; in a session the
  own figure (from the predicted state) and every remote figure (speed from the drawn feet, the ground flag, a spell's
  `CastFx`, a blast along its look, a health drop, death: a dead player now lies on the ground instead of being hidden).
  `--figures 10 --camera=84,12.5,92,0,-0.25` (m, nothing else running, 3 runs each, the means of frames 300-499): the
  pose costs 0.02 ms per frame for 10 figures (70 instances); the GPU frame is 2.84-2.98 ms (mean 2.90) without them and
  3.12-3.99 ms (mean 3.49) with them, about +0.6 ms on this PC (not the UHD 620; not measured there). Tests `Rig.*`.
- **[chr-2]** `voxel::PlanVillagers` gives 7 villagers on the first map (smith, innkeeper, 2 traders, the guard at the
  gate, 2 at house doors); `voxel::VillagerAt` walks them by the tick. `--villagers 0` shows the smith's dialogue box.
  In a session each client plans them from its own map (`Villagers: 7 placed` in the client's log). Tests
  `Villagers.*`, `Dialogue.*`.
- **[chr-3]** 12 goblins (the chief in the boss hall). `--goblins` (gate G28): 7 kills and 10 hits on the player in
  1500 frames. `vortex_server --session=world.session --land assets/world --clients 2 --client-window 48 --dungeon
  --min-goblin-kills 1 --ticks 12000 --loss 0.05 --delay-ms 40 --jitter-ms 30` (m): both bots walk into the dungeon,
  103 casts, 12 kills, hashes equal, both `Entities: ... agree`, no check mismatch; the goblins' step 0.001 ms mean,
  0.14 ms max per tick; 929 GoblinStates, 135 KiB in 200 s for 2 clients. In an earlier run of the same command, before
  the bots fought on their waypoints, the goblins hit the bots 13 times (78 hp). Tests `GoblinBrain.*`, `GoblinWire.*`.
- **A game client in a session** (`world.session`, local server): `--to-villagers` shows the traders at their stalls;
  `--to-dungeon` walks into the guard room, draws all 12 goblins, kills them (12 deaths drawn lying, 304 GoblinStates
  taken) and ends with its world hash equal to the server's window hash. `{cave_way}` names the direction with +x east and
  +z south, as the map image's rows and the structure bench's terrain directions (north is -z).
- **G26 with `pve = 1`** (by hand, 22000 ticks): exit 0, hashes equal, both entity checks agree, the window reached
  z -67 chunks, 30 edits kept and back; the goblins saw nobody (0 sight rays, 0 hits).
- **Not checked by us:** a windowed walk, the dialogue keys with a real keyboard, and the feel of the clips.

## Rejected alternatives

- **Skinned meshes**: a new render path and an asset pipeline; rigid voxel parts are the look the owner chose.
- **Goblins as physics characters**: a Jolt character each costs more and decides nothing a voxel query does not.
- **Villagers on the server**: nothing they do changes the world; the tick and the plan are enough.

## Open questions (with the answer we recommend)

1. **Goblin loot**: a dead goblin drops nothing that stays (no items exist yet). We recommend gold particles only.
