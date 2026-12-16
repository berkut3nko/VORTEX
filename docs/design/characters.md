# Characters: the rig, villagers and goblins

[[../../../00 Docs Map|Docs map]] · [[../README|engine docs index]] · [[../ROADMAP|roadmap]] · [[fight|fight]] · [[settlements|settlements]] · [[land|land]] · [[../notes/net|net notes]]

| | |
|---|---|
| Status | `[chr-1]`, `[chr-2]` and `[chr-3]` built, not reviewed (2026-12-01); `[chr-4]` built, not reviewed (2026-12-03); `[chr-5]` built and reviewed by an assistant, not by the owner (2026-12-08): see "As built". |
| Decided | The owner (2026-12-08, `[chr-5]`): figures need not be boxes; the player must be easy to pick out among the NPCs; mages wear cool clothing. The owner, product roadmap (game repository `docs/product/roadmap-and-launch.md` 4.1, 4.3, 6.2 C4 and C7): animation between Minecraft and Hytale, no face animation; NPCs are voxel figures with a small idle motion and text dialogue on the HUD; the cave is a PvE dungeon. The owner (2026-12-03, `[chr-4]`): goblins smarter, faster and more dangerous, an animation when they are hurt, red blood voxels, special attacks for the chief. Us (this design, 2026-12-01 and 2026-12-03): everything else. |
| Marks | (e) is an estimate. (m) is a measurement. Code read at engine `35b81d0`. |

## Decision

1. **A rigid-part rig.** A figure is up to 12 rigid parts (pelvis, torso, head, 2 upper arms, 2 forearms, 2 thighs,
   2 shins, a cape; `[chr-5]`) in a transform hierarchy.
   Each part is a small voxel model of 1/16 m voxels (a scene entity with no body), sculpted from rounded shapes. No
   skinning, no face animation.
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
   respawn at the session's spawn. Players hurt players there only with `pvp` as well (fight.md "Open-world PvP").

## The rig (`[chr-1]`, `[chr-5]`)

- `scene::Bone`: `Pelvis`, `Torso`, `Head`, `ArmL`, `ArmR` (the upper arms), `LegL`, `LegR` (the thighs), then
  `ForearmL`, `ForearmR` (with the hands), `ShinL`, `ShinR` (with the feet) and `Cape` ([chr-5]; appended, so the
  first 7 keep their numbers). The pelvis is the root. Torso and thighs hang on the pelvis; head, upper arms and cape
  on the torso; a forearm on its upper arm, a shin on its thigh. A parent always has a lower number than its child.
- `scene::RigDesc`: per bone its parent, its pivot (figure voxels in the parent's frame at rest), its box (figure
  voxels from the pivot) and its rest rotation (`BoneDesc::rest`, Euler degrees under every pose). `scene::HumanRig()`
  is 29 voxels tall (1.81 m): 4 x 6 x 4 upper arms with a round shoulder, soft elbows (6 degrees at rest).
  `scene::GoblinRig()` is 19 voxels (1.19 m) before its hunch: the torso leans 24 degrees forward at rest, the head
  looks up again, the long arms (10 voxels, to below the hips) hang forward and the knees are bent. A kind may make a
  box larger for what it wears or holds (a hat, a robe's skirt, a staff); the game does that, never the clips.
- Facing: a figure at yaw 0 faces -z, as `sim::LookDirection`.
- `scene::Animator` keeps the walk phase (advanced by the distance walked, one stride per cycle), the air blend, the
  ages of the last cast, hit and attack, the time since death, the smoothed speed and its change, and the cape's swing
  and rate. `scene::Animate(animator, input, dt)` returns a `scene::Pose` (a local rotation per bone over its rest
  rotation, and the pelvis lift).
- Blending: idle to walk to run by the horizontal speed (walk weight from 0.2 to 2 m/s, run from 3.5 to 6 m/s); the
  fall pose by the air blend (in or out in 0.15 s); cast and attack as layers on the upper body (torso, head, arms,
  forearms), hit and flinch on all but the cape, with a weight that rises and falls over the clip; die replaces all and
  holds its last key.
- `scene::BoneTransforms(rig, pose, feet, yaw, voxelSize)` gives each part's world transform. The game sets these on
  the part entities each frame (`Transform::previous` keeps the last frame, for the motion vectors).

## Clips and secondary motion (`[chr-5]`)

- **Idle**: a breath every 3 s (the chest rises 2 degrees, the shoulders open, the pelvis lifts 0.25 voxel) and a slow
  look 9 degrees to one side.
- **Walk**: 4 keys a cycle. At a contact the front thigh is 28 degrees forward, the back shin bends 18 degrees and the
  body is 0.4 voxel low; at a passing the swinging knee bends 48 degrees and the body is 0.5 voxel high. The arms swing
  24 degrees against the legs with the elbows bent 10 to 28 degrees; the pelvis turns 5 degrees and the torso 8 degrees
  against it.
- **Run**: the torso leans 14 degrees forward, the thighs swing 55 degrees forward and 35 back, the heel rises to a
  105-degree knee on the back swing, the elbows stay at 80-85 degrees, a flight phase lifts the body 1.2 voxels.
- **Lean**: the body leans into a start and back against a stop: -1.6 degrees per m/s^2 of the smoothed speed's
  change, at most 10 degrees, on the ground only.
- **Cast**: the right hand is drawn back (0.06 s), then thrust at the target with the arm straight and the torso
  turned 16 degrees (0.15 s), the left hand to the chest, a short step; back to the pose under it by 0.45 s.
- **Charge** (the game's layer, `PoseFigure`): both upper arms forward 50-76 degrees and inward, the elbows bent 32-52
  degrees so the hands meet in front of the chest at the rune; more charge raises them and leans the torso back.
- **Hit**: the torso and head thrown back, the arms out, the knees give 12 degrees (0.3 s). **Flinch** (goblins):
  stronger, the elbows up to 60 degrees.
- **Die**: the knees give and the body folds forward (0.25 s), then it falls on its back (1 s) and lies there.
- **Attack** (the goblins' club swing): the club high behind the head with the torso turned back 24 degrees (0.16 s),
  then down and across with a step, the torso turned 22 degrees the other way (0.27 s).
- **The cape** is a damped spring (stiffness 90, damping 11 per second, in steps of at most 1/60 s, so the same at
  any frame rate) after `scene::CapeTarget(speed, air, walkPhase)`: 4 degrees back at rest, 10 more per m/s up to 70,
  30 more in the air, and a flap of 4 degrees twice per walk cycle. A dead figure's cape lies along its back.
- **The robe** has no bone of its own: its skirt is part of each thigh, so it swings with the legs and the boots show
  under its hem.

## Shapes and looks (`[chr-5]`)

- **Sculpting** (`vortex.voxel:sculpt`, GPU-free, tests `Sculpt.*`): `FillBlob` (a superellipsoid: n = 2 an
  ellipsoid, 4 a soft cube), `FillTaper` (a prism along y whose superellipse section grows or shrinks: a waist under a
  chest, a bell sleeve), `FillCone` (a bent cone: a hat), `Paint` (recolour solid voxels), `PaintFront` (the first
  solid voxel of each column from the front: eyes, a seam, an apron) and `MirroredX`. They test voxel centres and clip
  to the volume. They only build figure models, which nothing replicates, so a float decides nothing in the world.
- **People** (the game's `MakeHumanKind` from a `HumanLook`): a soft-cube head with a nose, eyes, brows and a mouth,
  hair (or a bald fringe, a beard); a chest wider than the waist with round shoulders; tapered arms and legs; hands; a
  boot with a toe and a cuff. Headwear: hair, bald, hood, iron helmet with a nose guard, straw hat, cap, or the mage's
  pointed hat. Extras: apron, tabard with trim, belly, pack, long robe, cape, chest rune. Tools in the right hand:
  hammer, spear, pitchfork, book.
- **Trades** (`VillagerLook` by the dialogue id): the smith (bald, bearded, leather apron, bare forearms, hammer); the
  innkeeper (bald, round belly, white apron); trader 1 (violet coat and cap, a book of accounts); trader 2 (crimson
  hood, apron, pack); the guard (iron helmet and mail, crimson tabard trimmed in gold, spear); the farmers (straw hats,
  one with a pitchfork); in the castle the prisoner (grey beard, rags), the chaplain (brown robe and hood, book), the
  scholar (blue robe, book) and the peddler (cap, apron, pack).
- **Mages** (`MageLook`, every player): a charcoal robe to the ankles with a seam, collar, cuffs and hem in the team
  colour; a tall pointed hat with its tip bent back, in the team's cloth (gold team ochre, red team crimson, blue team
  indigo) with a band in the team colour and a glowing gem; a cape of the team's cloth with a trimmed hem and gold
  clasps; a glowing ring rune on the chest; a staff with a glowing orb through the left fist, across the forearm (the right hand casts): `PoseFigure` sets the left elbow so that the hips, the torso, the upper arm and the forearm add up to 90 degrees of pitch, and the staff stays upright in every clip (when charging, the left hand holds it out in front; a dead mage drops it with the arm). The
  hat's point and the cape make the silhouette that no villager has, and the orb and the rune glow at night.
  The colour is the roster's team (`net::Client::TeamOf`; 0 in a sandbox, gold), the same rule for the own figure and
  every other player's (`SessionGame::FigureTeam`), so every client draws a player in one colour. Before 2026-12-09 the
  own figure started in team 2's red and kept it in a sandbox, where every other client drew that player gold (the
  owner's playtest: "charaters color sync broken"). Each change logs `Characters: slot N figure in team colour K (own)`
  or `(remote)`; G16 compares them across its two clients. A party has no colour of its own: only its members know
  it (`PartyUpdate`), so a party colour would need the roster to carry the party (a wire change).
- **Goblins** (`MakeGoblinKind`): hunched (the rig), a round skull with a jutting muzzle, ears out and up in 2 steps
  with red insides, a long nose hooked down, glowing eyes under a dark brow, 2 teeth; an open leather vest over the
  bare belly with a strap and a bone belt, a ragged loincloth, a wooden pauldron on the left shoulder, wrapped wrists,
  big hands and flat feet with pale claws, a bone club thick at its end. The chief: an iron vest and pauldron, a gold
  crown with spikes and a glowing gem, a larger club with iron spikes. The blood stages are as `[chr-4]` (the glowing
  eyes and gems stay clean).
- **Cost**: a person is 11 parts (12 with a cape), a goblin 11: 11-12 instances a figure instead of 7. A kind shares
  its part models (left and right share where they match); each model is one small chunk-store model. The kinds made
  in a game: 3 mages, up to 11 villager looks, 2 goblins x 4 blood stages. The measurement is in "As built". Far figures draw 7 ("Far figures").

## Far figures (`[chr-5]`)

The cheap path. A figure farther than the far distance from the camera (35 m, the owner's choice of 2026-12-08: the
detail is much of the look, so it stays where it can be seen; `--figure-detail M`; 1 m of hysteresis,
`scene::FarDetail`) draws its far parts on the kind's far rig: 7 parts, as many as the `[chr-1]` figures, at half the
resolution (1/8 m voxels, the world's).
- **Merged limbs**: each upper arm with its forearm and each thigh with its shin are one model
  (`scene::MergeChildPart`: the child at its rest rotation, sampled back so a bent child has no holes; the far rig
  takes the merged box), so the elbows and the knees no longer bend.
- **No cape, no tool** on a person (the parts that cost the most, under a pixel wide at 35 m); a goblin keeps its club.
- **Half the resolution** (`voxel::Halved`): a coarse voxel is solid when 2 of its 8 fine voxels are; its id is the one
  with the most voxels in the cell for its count in the whole part, so a rare id (the eyes, the mouth, the rune, the
  trim, a goblin's glowing eyes) wins its cells and stays, a little bolder. The far boxes sit on even fine voxels and
  the parts are drawn at twice the figure voxel.
- The kind makes them once (`MakeHumanKind`, `MakeGoblinKind`); a figure makes its far entities the first time it
  turns far and then shows one set or the other. The pose is the same, so the hat, the robe and the team colours stay
  in place. The game sets the viewer once a frame (`SetFigureViewer`, offline and in a session).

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

- **Places** (`voxel::PlanGoblins`): the homes that the mine's plan names (`LandStructureSite::homes`, goblin-mines.md):
  2 in the shift hall, 1 in the bunks, 3 in the Great Dig, 1 in the pillar gallery, 2 in the smelter, 3 in the Mother
  Lode, the last one the chief. At most 12. The set's middle is that of the box round the homes and the way in, so a
  player in any hall is within `GoblinRules::emptyRadius` (60 m) of it.
- **State** (`sim::Goblin`): id, feet, yaw, health (50; the chief 360 since [foe-1], 120 before: enemies.md), the capsule (1.1 x 0.35 m; the chief
  1.65 x 0.53 m and drawn at 1.5x since [foe-1]: `sim::GoblinSize`), brain state, target slot, counters of attacks and hits (for the animation on the clients), the retreat
  (once per life, its cover point) and the chief's action (`sim::GoblinAction`, the tick its phase ends, cooldowns, the
  charge's direction and length). [chr-4]
- **The brain** (`sim::StepGoblins`, once per tick): `Idle` (stand, turn now and then); `Chase` when a living player
  is within 16 m with a clear line from eye to eye (checked every 10 ticks); `Attack` within 1.4 m (a hit of 9, the
  chief 15, every 42 ticks: one goblin takes 12.9 health a second, so a player of 100 lasts 7.8 s against one);
  `Dead` (it falls and stays 10 s, then is gone). A goblin never leaves 30 m from its home; past that it goes back.
- **Flanks** ([chr-4]): the goblins that chase one target spread round it. The one with the lowest id keeps its
  bearing from the target; the others keep their order round the target and take the bearings 360 / n degrees apart.
  Farther than 4 m each goes to its point 2.5 m from the target, nearer to its point inside the reach. A goblin alone
  goes straight; a blocked flank goes straight too. `GoblinBrain.ThreeGoblinsSpreadRoundTheTargetInsteadOfALine`.
- **Retreat to cover** ([chr-4]): a goblin (never the chief) at 40 % health or less retreats once per life for 150
  ticks (`Flee`). It tests 7 points 5 m away (straight away from the target, then 45, 90 and 135 degrees either side),
  one ray each, once: the first with a floor near its own and no line from the target's eye is its cover; else the first
  with a floor. It runs there at 4.2 m/s, gets 1 health back every 15 ticks, then chases the same target again.
  `GoblinBrain.AHurtGoblinRetreatsToCoverHealsAndComesBack`, `GoblinBrain.TheChiefNeverRetreats`.
- **The chief's specials** ([chr-4]); an action runs to its end whatever the target does, and nothing breaks it off but
  death:
  - **Slam**: with the target within 3.0 m ([foe-1]; 2.6 before), at most every 6 s. A wind-up of 48 ticks (0.8 s) standing with the club
    raised, then damage round its feet: 24 at the centre to 8 at 4.0 m ([foe-1]; 3.5 before) (horizontal, within 1.5 m up or down), 0
    outside; then 24 ticks of recovery. The push is an Impulse zone (`sim::GoblinSlamZone`: a y-cylinder of 4.0 m, 1100
    cm/s away and 450 cm/s up at the centre, on the landing tick alone) that the server starts with a `ZoneStart` when
    the wind-up starts: the wind-up is the clients' lead, so prediction takes the push without a correction. A chief
    killed in its wind-up cancels the zone (`ZoneCancel` at the tick of its death). Only where goblins may hurt players
    (a fight, or `pve`). `GoblinBrain.TheChiefsSlamWindsUpThenHitsWithinItsRadiusOnly`.
  - **Charge**: with the target 5 to 13 m away and seen in the last 10 ticks, at most every 7 s. A wind-up of 42 ticks
    (0.7 s) crouched, turning to the target until 8 ticks before the run; then a straight run at 10 m/s along the locked
    direction, to 2.5 m past the target's place at the lock (at most 54 ticks). The first living player within 1.1 m of
    its feet takes 20 and stops it; a voxel in the way stops it too. `GoblinBrain.TheChiefsChargeWindsUpThenHitsThePlayerInItsPathOnly`.
- **Movement** is kinematic on voxels: 3.8 m/s (chase; a player walks at 3.8 and runs at 7), 1.8 m/s (back), 4.2 m/s
  (retreat), steps up 0.6 m, falls at most 1 m per tick; a solid voxel at knee or head height blocks the move; the move
  along x or z alone is tried next (not in a charge); when that is blocked too, or makes less than a third of the step,
  it follows the wall to one side (by its id, the other side when that is blocked) until the whole move is open again.
- **Damage to goblins**: a blast's damage with `sim::BlastDamageAt` at the goblin's feet; a spell's damage boxes with
  15 per hit. On the server each goes through `DealDamage` as a `sim::DamageEvent` with `goblin` set. Offline the game
  applies the same values.
- **Damage to players**: swings, slams and charges are `DamageCause::Goblin` (6) through `DealDamage`.
- **Respawn**: when no player has been within 60 m of the dungeon's middle for 3 minutes, every dead goblin comes
  back at its home with full health.
- **Goblins in sim zones** ([world-2b2]; fixed 2026-12-09 after the owner's 4-player playtest: "goblins in cave doesnt
  sync properlly between party members"): the server steps the one goblin set in the sim zone whose window holds the
  dungeon's middle (the one with the most players, else the lowest id), on that zone's voxels. Every player whose feet
  that zone's window holds (inside its margin) is a target, whatever zone the player plays in, and every player gets
  the goblins within 64 m of its feet. Before the fix both were limited to the stepping zone's players: the starter cave
  of `world.session` lies 143 m from the village's middle, on the village zone's edge (in at 120 m, out at 130 m), so a
  party at the cave could be split over the village zone and a world zone, and the members in the other zone saw no
  goblins and were not attacked. A player out of that window still sees the goblins within 64 m but is no target. A slam's Impulse zone already went to every zone and client (`Emit` of a
  `ZoneStartEvent`). `WorldZones.EveryPlayerNearTheGoblinsSeesThemWhateverItsZone`.
- **Wire** (protocol 25): `MessageType::GoblinStates` (29), server to client on the events channel (taken on receipt),
  every 6th tick to each client with a goblin within 64 m of its feet (and one empty message when the last one leaves).
  6 bytes (the type, tick u32, count u8) and 22 bytes per goblin: id u16, feet as 3 x i32 in 1/256 m, yaw u8, health u8,
  flags u8 (the state, chief, moving, gone), attack and hit counters u8, and since protocol 25 action u8, actionTicks u8
  (ticks left in the phase) and maxHealth u8. The values: engine/docs/notes/net.md section 2.
  `GoblinWire.StatesRoundTripAtTheirSizes`, `GoblinWire.TheActionBytesRoundTripAndAnUnknownActionIsRefused`.
- **On the client** ([chr-4], the game's `GoblinCrowd`; presentation only):
  - **Blood**: 3 stages by the health fraction (`sim::GoblinBloodStage`: above 3/4 none, above 1/2 stage 1, above 1/4
    stage 2, else 3; a dead goblin 3). Each stage is its own set of part models with blotches of 2 x 2 x 2 voxels and
    single drops of the world palette's `blood` (id 98, after Hollowkeep's basalt, tuff and 2 ashlar tones at 94-97), from a fixed hash, more with each stage (a stage holds the
    voxels of the stages below). A stage change gives the figure the other set (`ChangeFigureKind`); no model is changed
    in place. 2 kinds x 4 stages, made once.
  - **Hurt**: a new hitSeq plays the `Flinch` clip (the body thrown back), throws the drawn figure 0.35 m away from the
    viewer and back in 0.3 s, and sprays blood particles. `GoblinCrowd::HurtThisFrame()` lists the hits learnt of on
    the last Draw (id, feet, health lost, hits, killed, chief) and `GoblinCrowd::WasHit(id)` asks for one goblin: the
    HUD's hit marker and sound read these.
  - **Wind-ups**: the slam's wind-up holds the `SlamRaise` pose and draws a red ring at its 3.5 m reach and a second
    ring that closes on the chief as the landing nears; the landing plays `SlamStrike` and throws dust round it. The
    charge's wind-up holds `ChargeCrouch` and draws a red lane 13 m long and as wide as the hit along its facing; the run
    plays `ChargeRun` with dust at its feet. `--goblin-show slam|charge` shows the 4 blood stages, a flinch every 40
    frames and the chief's wind-up in front of the camera.
- **Cost**: 12 goblins, one line check every 10 ticks each, 7 rays at most per retreat; the flank angles are one pass
  over the goblins per tick; the per-tick time is in "Stages".

## Stages

| ID | Stage | Acceptance |
|---|---|---|
| `[chr-1]` | The rig: parts, clips, blending; players' figures offline and in a session | pose tests; 10 figures' draw cost (m); a screenshot of a walking and of a casting figure. **Built** |
| `[chr-2]` | Villagers and dialogue | the placement and the loop are functions of the plan and the tick (a test); the dialogue parser (a test); a screenshot of the dialogue box. **Built** |
| `[chr-3]` | Goblins: the brain, damage, the wire, respawn | sim tests; a `vortex_server` bot run in the dungeon with hashes equal and entities agreeing; a headless offline script. **Built** |
| `[chr-4]` | Goblins remade: faster and harder hits, flanks, a retreat to cover, the chief's slam and charge with wind-ups, the hurt flinch and 3 blood stages (protocol 25) | `GoblinBrain.*` tests of the flanks, the retreat and each special (wind-up ticks, then damage in range only); `GoblinWire.*` for the new bytes; G28; a `vortex_server` bot run in the dungeon with hashes equal and entities agreeing; screenshots of the blood stages and of each wind-up. **Built** |
| `[chr-5]` | Characters remade: 12 bones (forearms, shins, cape), rest poses (the goblin's hunch), sculpted rounded parts, trades for the villagers, mages in robes, pointed hats, capes and staffs, new walk, run, idle, cast, charge, hit, die and swing clips, the lean and the cape's spring; the upright staff; far figures (7 parts at half the resolution beyond 35 m). Presentation only: no wire, rule or server change | `Rig.*` (bones, hunch, knees, cape, lean, swing) and `Sculpt.*` tests; `--lineup` close-ups of every kind; the frame cost of many figures (m); G3, G23, G28 screenshots; owner check 52. **Built** |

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
- **[chr-4]** (2026-12-03, the owner's Windows PC, dev build, headless.) `GoblinBrain.DISABLED_StepCostWithManyGoblins`
  (48 goblins in 4 packs, 4 players, 1200 ticks): the step costs 0.0075 ms mean, 0.048 ms max per tick (11 353 sight
  rays, 16 slams, 4 charges, 10 retreats). `--goblins` (G28): 6 kills, 2 hits on the player; the script now blasts from
  frame 60, as the faster goblins killed a player who waited until frame 240 (12 hits in 4 s, the player slain at
  tick 232; from frame 90 in the goblin mine, whose first goblin swings by frame 75).
  `vortex_server ... --dungeon --min-goblin-kills 1 --ticks 12000` (the [chr-3] command): 12 kills,
  hashes equal, both `Entities: ... agree`, no check mismatch, the step 0.0047 ms mean, 0.91 ms max, 10 retreats; the
  bots kill from range, so no goblin hit them. With `--dungeon-passive` (the bots walk on and never fight, 30 000
  ticks): 24 hits, 200 hp, both bots slain once in the first rooms, hashes equal, entities agree, no check mismatch,
  0 snaps, at most 0.44 m of correction. The respawned bots do not walk back, so no run reached the chief: the slam's
  zone in a session (`ZoneStart`, `ZoneCancel`) is checked only by the sim tests and the code, not by a bot run.
  `--goblin-show slam` and `--goblin-show charge`: the 4 blood stages read, the chief holds the raised club or the
  crouch; the red marks show, paler in daylight than in the cave.
- **Not checked by us ([chr-4]):** the feel and the difficulty of a fight in a window, whether the wind-ups can be read
  and dodged, how the flanks and the retreat look, and the slam's push in a real session (owner check 40).
- **[chr-5]** (2026-12-08, the owner's Windows PC, dev build, headless, on AC power.) `vortex.voxel:sculpt`
  (`voxel::FillBlob`, `FillTaper`, `FillCone`, `Paint`, `PaintFront`, `MirroredX`, `Halved`); the 12-bone
  `scene::HumanRig` and `scene::GoblinRig` with rest rotations; the new clips, the lean and the cape's spring in
  `scene::Animate`; `scene::MergeChildPart` and `scene::FarDetail` for far figures; the game's `Figures.cpp` sculpts
  every kind, keeps the staff upright and switches far figures; `--lineup` shows the kinds side by side. Tests `Rig.*`
  (18) and `Sculpt.*` (7). Cost: `--figures N --camera=84,12.5,92,0,-0.25` (the [chr-1] command; mages, the heaviest
  kind, 7-21 m from the camera; the means of frames 300-499; the least of 4 runs, each run started only with no build,
  test or game of another worktree running; the old figures: main's build before the merge of `feature/characters`,
  the least of 4 runs in the same way):

  | Figures | Old ([chr-1], 7 parts) | Near ([chr-5], `--figure-detail -1`) | Far path (`--figure-detail 0`) |
  |---|---|---|---|
  | 0 | GPU 2.71 ms | 2.69 ms | 2.68 ms |
  | 10 | 2.89 ms (70 instances), +0.18 ms | 3.22 ms (120), +0.53 ms | 3.06 ms (70), +0.38 ms |
  | 40 | 2.94 ms (280), +0.23 ms | 3.43 ms (480), +0.74 ms | 3.22 ms (280), +0.54 ms |

  The far path takes 0.15-0.2 ms (about 30 %) off; with the default 35 m it works only on figures that far, so this
  view (7-21 m) costs the near column. Halving the resolution took off less than merging the limbs (7 parts at full
  resolution: +0.42 / +0.60 ms in a noisier run), so the cost follows the screen area of the part boxes more than
  their voxels. Part by part (`--figures`, 10 / 40 mages, a noisy hour, the differences only): no cape -0.03 / 0 ms,
  no staff -0.19 / -0.25 ms, no pointed hat (a hood) -0.71 / -0.33 ms. The hat's tall box, mostly empty round its
  cone, is the largest term. A tighter hat (the cone as a part of its own, its box round the cone) is the next step if
  the cost matters: open. The pose costs 0.011-0.036 ms per frame for 10-40 figures. Not measured on the UHD 620 (an
  estimate from the usual 3-4x ratio: 1.5-3 ms for 40 mages near the camera).
- **Not checked by us ([chr-5]):** the windowed look and the feel of the clips; the switch at 35 m in motion; the cost
  on the UHD 620 (owner check 52).

## Rejected alternatives

- **Skinned meshes**: a new render path and an asset pipeline; rigid voxel parts are the look the owner chose.
- **Goblins as physics characters**: a Jolt character each costs more and decides nothing a voxel query does not.
- **Villagers on the server**: nothing they do changes the world; the tick and the plan are enough.

## Open questions (with the answer we recommend)

1. **Goblin loot**: a dead goblin drops nothing that stays (no items exist yet). We recommend gold particles only.
