# Castle interiors: Hollowkeep's story, rooms and people

[[../../../00 Docs Map|Docs map]] · [[../README|engine docs index]] · [[../ROADMAP|roadmap]] · [[fortress|fortress]] · [[castle-siege|castle siege]] · [[characters|characters]] · [[land|land]] · [[spread|spread]]

| | |
|---|---|
| Status | `[room-1]`-`[room-10]` designed (2026-12-03). `[room-1]`-`[room-9]` built, not reviewed (2026-12-03). |
| Decided | The owner, 2026-12-03: "continue improving the castle: add more story, a jail, a kitchen, a market, the king's hall, a mage tower, an armory, living rooms". |
| Next | `[room-1]`-`[room-4]` before Saturday 2026-12-05; `[room-5]`-`[room-10]` after it. The order is in "Stages". |
| Open | None. Questions 1-14 are settled with the recommended answers (2026-12-03, "Open questions (with the answer we recommend)"). |
| History | - |
| Marks | (e) is an estimate. A stage replaces it with a measurement. 1 voxel = 0.125 m. Code read at engine `b06113f`. Plan coordinates as in castle-siege.md "Plan (top view)": x is east, z is south, heights are metres over the outer ward's floor (20.7 m on the world map). |

Related: [castle-siege.md](castle-siege.md) (the layout v2, the event, the routes, the interactions; this document
adds rooms inside that layout and changes none of its walls, gates or spawn points), [fortress.md](fortress.md)
(the stamper, the material matrix, the lean-to kits), [characters.md](characters.md) "Villagers and dialogue" (the
figure, the dialogue file format, the E key), [land.md](land.md) "Structure bench" (the reach check),
[spread.md](spread.md) (fire classes), [mechanisms.md](mechanisms.md) (doors and bars).

Hollowkeep today is a strong shell with few rooms. The hall has 2 tables, the keep has 2 crates, and nothing tells
the player who built the castle or why it is empty. This document gives the castle a history, 7 room groups that
tell that history, and 4 people who live in it now. Every room is plan data: records that `voxel::StampFort`
stamps, as the walls are. Every room keeps the event's spawn points, the hall claim and the attacker routes as they
are.

## Contents

1. Story: the history, 10 story beats, 4 castle people, readable notes.
2. Rooms: the king's hall, the kitchen, the jail, the market, the armory, the mage tower, the living rooms.
3. Rules every room keeps (the event, the routes, the bench).
4. Data: what the plan, the stamper, the materials and the game learn.
5. Budget: chunks, lights, records, hashes.
6. Stages, with the line for Saturday 2026-12-05 ("Stages").
7. Rejected alternatives and open questions.

## 1. Story

### The history of Hollowkeep

About 200 years ago a mason, Corvin Varn, found iron in the Anvil crag over the old iron road. He cut a keep into the
Anvil and a watch tower into the Horn. The road paid a toll, the iron paid for walls, and Corvin's sons called
themselves kings. The village below the ridge fed the castle. Its people baked, brewed and sold in the castle's
market.

The law of the ridge was carved over the king's seat: **WHO HOLDS THE HALL HOLDS THE RIDGE**. A lord who sat in the
hall commanded every wall. That is the event's hall claim (castle-siege.md "Roles: the claim at the hall"), and now it
has a reason.

The last king, Aldous Varn IV, kept a court mage, Ysolde Thane. She found how to knit iron into stone. Knit stone is
hard, but it holds only while the will that made it holds. That is the players' knit spells and their expiry
(magic.md). Her masterwork was to be the **Hollow Ward**: walls that mend themselves. She never finished it. A half
knit ring still stands in her study.

The miners dug deeper for iron and broke into old warrens under the crags. A miner, Wick, told the king that he heard
drums under the north wall. The steward, Morrow, did not want the digging to stop. He put Wick in the jail under the
keep as a liar.

About 40 years ago, on the **Night of the Drums**, the goblins came up through the soft tuff under the north wall
(the shored bay, castle-siege.md "Weak spots and hidden ways as built"). Ysolde went to the wall to hold it with her
ward. The ward failed when she fell. The king sent his people out through the secret tunnel and stayed in the hall
with his guard. Nobody saw him again. The goblins took all the iron they found: the spears from the armory, the
strongboxes' silver, and the king's crown. The goblin chief wears that crown today (characters.md "Goblins").

The villagers are the children and grandchildren of the castle's people:

- Old Bram, the innkeeper, was the kitchen boy.
- Hulda, the smith, is the granddaughter of the castle's armorer.
- Mira's family kept a stall in the market.
- Sergeant Edda's family kept the gate.

Wick is still in his cell. The lock rusted shut long ago, and he does not want to leave: he waits for the king's
word. He knows where the castle's hidden door is, because he dug next to it.

### Story beats

Each beat is in one room. The player finds them in any order. Beats 1, 3, 7 and 9 need no new game system.

| # | Beat | Room | Kind | What the player learns |
|---|---|---|---|---|
| 1 | The hall's law | King's hall | carved inscription over the throne | The hall rules the castle (the claim) |
| 2 | Wick | Jail | castle person (dialogue) | The drums, the steward, the hidden door |
| 3 | Wick's wall | Jail, the lord's cell | carved tally marks and "WICK" | He was here for a very long time |
| 4 | The cook's list | Kitchen | readable note `kitchen_list` | The last feast; the "boy Bram" |
| 5 | Ysolde's journal | Mage tower, the study | readable note `ysolde_journal` | Knit stone, why it fails, the Hollow Ward |
| 6 | The half-knit ring | Mage tower, the study | voxel shape (half iron, half crystal) | Her work stopped in the middle |
| 7 | The empty crown stand | Keep, the king's bedchamber | voxel shape | The crown is gone (to the goblin chief) |
| 8 | The king's letter | Keep, the king's bedchamber | readable note `king_letter` | The king stayed and sent his people out |
| 9 | The queen's slab | Chapel | carved floor slab "ELSA" | The king's wife died before the fall |
| 10 | The armorer's tally and the market board | Armory, market | readable notes `armory_tally`, `market_board` | The goblins took every spear; the market's old rules |

Brother Anselm (the chapel) and Dobbin (the market) tell beats 9 and 10 in speech too.

### Castle people

Castle people use the villager system without a change to its rules: a `voxel::Villager` (id, home, away, home
yaw, seed), placed by a new `voxel::PlanCastleFolk(const FortPlan&)`, moved by `voxel::VillagerAt` of the tick, drawn
by the game's `Villagers` (src/Villagers.cpp), talked to with E within 3 m and 20 degrees. They are presentation
only: no body, nothing on the wire. Differences from the village's 8:

- They are a separate list, at most 4 (`kMaxCastleFolk`), so the village's `kMaxVillagers` 8 does not change.
- Their height comes from a world ray down from 1.5 m over their plan floor, not from the sky. A ray from the sky
  hits the castle's roofs.
- In a session the game draws them only in the event's `Open` phase (wire value `Warmup`). In `Muster`, `Live` and
  `Ended` they are hidden, so no figure stands in a fight. Offline they are always drawn.
- Their dialogue files are in `assets/dialogue/` and use the same loader (`ParseDialogue`, the `{cave_way}` text).

| Id (file) | Name | Room | Home (plan x, y, z) | Away | Look |
|---|---|---|---|---|---|
| `castle_prisoner` | Wick | Jail, the lord's cell | (99, 7, 37) | (100, 7, 38.5), at the bars | old, grey, no hat |
| `castle_chaplain` | Brother Anselm | Chapel | (76, 4, 40.5) | (78, 4, 40.5) | brown robe |
| `castle_scholar` | Lessa | Mage tower, the library | (42, 8.4, 38.5) | (43.5, 8.4, 35.5) | blue robe |
| `castle_peddler` | Dobbin | Market, by the cross | (65.25, 0, 16.75) | (68.5, 0, 16.75) | apron |

Before `[room-6]` and `[room-8]` the jail and the tower do not exist: `PlanCastleFolk` places only the people whose
room is in the plan (`FortPlan::rooms`).

#### Dialogue: `castle_prisoner.txt` (Wick)

```
# Wick, the miner in the jail under the keep. He knows the hidden door.
name: Wick
@start
Is that the king's step? No. The king walks heavier.
Forty years I wait for his word. Morrow said I lied.
> What did you see? -> drums
> Why not leave? The lock is rust. -> stay
> Goodbye. -> end
@drums
Drums, under the north wall. Deep in the tuff.
I told the king. The steward told him I was mad.
Then one night the drums came up through the floor.
> Where did they come from? -> warrens
> Back. -> start
@warrens
Old warrens, older than the castle. They still go {cave_way}.
The goblins carry everything iron down there. Even the crown.
> Back. -> start
@stay
The king put me here. The king lets me out.
I dug, when I was young. Not out. Sideways.
There is a door in this castle that nobody built a key for.
> Tell me where. -> door
> Back. -> start
@door
Behind stone, where the wall sounds hollow. Knock and listen.
The king used it the night he sent his people away.
> Back. -> start
```

#### Dialogue: `castle_chaplain.txt` (Brother Anselm)

```
# Brother Anselm keeps the chapel. He tells beat 9 and the king's last night.
name: Brother Anselm
@start
Walk softly. The queen sleeps under this floor.
> Who was she? -> queen
> What happened to the king? -> king
> Goodbye. -> end
@queen
Elsa. She died the winter before the drums.
The king never sat at the feast again. He sat alone in the hall.
> Back. -> start
@king
He sent the cook, the grooms, the children out by the tunnel.
He went back to the hall and barred the door himself.
Who holds the hall holds the ridge. He believed it.
> Back. -> start
```

#### Dialogue: `castle_scholar.txt` (Lessa)

```
# Lessa reads Ysolde's books in the mage tower. She explains knit and its expiry.
name: Lessa
@start
Mind the shelves. Ysolde Thane wrote half of these.
> Who was Ysolde? -> ysolde
> What is knit stone? -> knit
> Goodbye. -> end
@ysolde
The king's mage. She knit iron into stone, so walls stood twice as hard.
Her study is upstairs. Her ring is still half made.
> Back. -> start
@knit
Knit stone holds only while the will that made it holds.
That is why your walls fade. Ysolde wanted walls that mend.
She called it the Hollow Ward. It failed the night she fell.
> Back. -> start
```

#### Dialogue: `castle_peddler.txt` (Dobbin)

```
# Dobbin sells nothing yet. He tells the market's past and beat 10.
name: Dobbin
@start
A market with no buyers. Still, the stalls stand.
> What was sold here? -> market
> Where is the ironmonger? -> iron
> Goodbye. -> end
@market
Bread from the north row, fish, pots, cloth from the weaver.
Read the board by the cross. The castle had rules even for apples.
> Back. -> start
@iron
His stall is empty. The goblins took every nail.
Ask Hulda in the village. Her grandmother made the castle's spears.
> Back. -> start
```

#### Changes to village dialogues

Add 1 answer and 1 node to 2 existing files. Each start node keeps at most 3 answers: replace a "Goodbye" answer only
if the node already has 3.

- `innkeeper.txt` (Old Bram), node `@who`: `> You knew the castle? -> castle`, and `@castle`: "I was the kitchen boy.
  The cook wrote my name on her list for the last feast. Nobody ate it."
- `smith.txt` (Hulda), node `@iron`: `> Who made the castle's spears? -> armorer`, and `@armorer`: "My grandmother.
  She kept a tally of every spear. The goblins have all of them now."

### Readable notes

A readable is a point in the plan with an id. Within 2 m the HUD shows `[E] Read`, and E opens the text in the
dialogue box that the villagers use. The text is `assets/lore/<id>.txt` in the dialogue file format (a `name:` line
for the box's title, one node, answers optional). A readable is presentation only and works in every phase.

| Id | Where (plan x, y, z) | Text (summary; the file holds the final words) |
|---|---|---|
| `kitchen_list` | Kitchen, by the hearth (65.5, 0.5, 42.75) | The cook's list for the king's feast: 3 geese, 40 loaves, ale "from Bram's mother". "Boy Bram to turn the spit." It ends in the middle of a word. |
| `ysolde_journal` | Mage tower, the study desk (43.5, 12.8, 39) | "Iron in stone, the stone keeps the iron's shape while I keep it. Let go and it falls back." Then the Hollow Ward: "a wall that remembers itself". The last page: "drums again tonight". |
| `king_letter` | Keep, the bedchamber desk (100.5, 23, 35) | Aldous to his people: go by the tunnel, do not come back for the iron. "Who holds the hall holds the ridge. I will hold it." |
| `armory_tally` | Armory, on the spear rack (88, 0, 4.5) | "Spears 120, shields 60, helms 58." Below it, in another hand: "Spears 0." |
| `market_board` | Market, by the cross (65.75, 0, 18.25) | The market's rules: no stall on the street, no fire under an awning, bread by weight, the toll to the king. |

## 2. Rooms

Coordinates are plan metres. "Floor" is the walking height. A record named here is a `FortRecord` of today's shapes
(Box, Beam and so on) unless the text names a new shape. Furniture is a kit of boxes (section 4, "Plan").

### 2.1 The king's hall (the existing hall, refitted)

Today: the hall shell x 58-70, z 36-44, floor 4.0, ashlar from 3.0. An upper floor at 7.75-8.0 over the whole room,
its stair well x 58.75-60, z 37-41. The north door x 63.25-64.75. Windows at x 60.5 and 67.5, at 5.25 and 9.0. 2 table
props at (64, 38.75) and (64, 41.5). A torch at (64, 43.25) at 6.0. D1 at (64, 4, 40).

The refit:

- **The upper floor** shrinks to 2 parts. The servants' loft, x 58.75-62.25, z 36.75-43.25 (it keeps the stair
  well). The north gallery, x 62.25-69.25, z 36.75-38.25, with a rail of oak beams 1 m high on its south edge. The
  rest of the hall is open to the roof.
- **The dais**: x 66.75-69.25, z 37.75-42.25, 2 steps of 0.25 m to 4.5. Ashlar.
- **The throne**: at (68.5, 4.5, 40), facing west. An oak seat 0.75 x 0.75 m, a back 1.75 m high, a gold crest (a
  3 x 3 voxel anvil) on the back. A canopy of `cloth_crimson` over it, 2.75 m high, on 2 oak posts.
- **The law**: 4 lines carved on the east gable over the throne, centred on z 40. The glyph voxels become
  `ashlarDark`, 1 voxel deep (new shape `Carve`). Lines and their top heights: "WHO HOLDS" 11.875, "THE HALL" 11.125,
  "HOLDS" 10.375, "THE RIDGE" 9.625 (the last line clears the gallery's rail, whose top is 9.0). Glyphs are 3 x 5 voxels (0.375 x 0.625 m), 1 voxel apart. The widest line is
  4.375 m, inside the gable's 6.5 m.
- **The fireplace**: on the south wall, x 63.75-66.25, opening 1.5 m high, hood of ashlar to 7.0. It replaces the
  torch at (64, 43.25). Its flue rises inside the south wall and leaves the roof at 17.25 as a stack. The kitchen
  hearth under it uses the same stack (2.2).
- **Banners**: 3 hangings of `cloth_crimson` from the gallery rail at x 63.5, 65.5, 67.5, each 0.75 m wide and 2.5 m
  long, with a gold anvil of 3 x 3 voxels.
- **Benches**: 2 fixed oak benches, x 62-66. One at z 37.5-37.875, one at z 42.125-42.5. The 2 table props stay.
  The aisle z 39.5-40.75 from the door to the dais stays clear.
- **The service spiral** down to the kitchen at (60, 42.25), radius 1.25 (2.2).

Lights: the fireplace (warm, radius 6 m) replaces the torch. Net 0.

What it gives the siege: the gallery is a firing post over D1 and the door. The loft is a hiding place 3.75 m over
the floor. The dais is 0.5 m of high ground for the claimant. The law on the gable tells new players what the claim
is.

Records it replaces: the upper floor record over x 62.25-69.25, z 38.25-43.25 (the floor becomes 2 records), the
torch's 3 cells and its light.

### 2.2 The kitchen (new, under the hall)

A room cut into the rock under the hall.

- **Box**: x 58.75-69.25, z 36.75-43.25, floor 0.5, ceiling 3.0. The slab 3.0-4.0 is the hall's floor. 2 ashlar
  pillars 0.75 m square at (62.875, 40) and (66.375, 40). Walls lined with `ashlarWarm` 0.25 m thick, `soot` over the
  hearth.
- **Way in**: the service spiral at (60, 42.25), radius 1.25, from 0.5 to 4.0 (`FortStairOf`'s spiral kit). At its
  foot a door (`oakIron`, a `Door` mechanism) with a bar on the spiral's side, so the hall can bar the kitchen.
- **Hearth**: x 64.25-66.75 on the south wall, under the hall's fireplace, 1.25 m high. An iron spit across it at
  1.0 and an iron cauldron (a 0.75 m box with a 1 voxel lip) on the hearth stone.
- **Oven**: a brick dome 1.5 x 1.5 x 1.25 m at (68.25, 42.25).
- **Larder**: x 66.75-69.25, z 36.75-39.75, behind a plank partition with a 1 m gap. Shelves on 2 walls, 3 casks
  (wood boxes 0.625 x 0.5 m, 0.25 m apart), sacks (`thatch` boxes 0.5 m), hams and cheeses (single voxels of `wood` and `sand` on the
  shelves).
- **Work table** x 62-64.5, z 38.25-39 at 0.9, a chopping block, shelves on the north wall.
- **The well link**: a passage x 50.75-58.75, z 39.5-40.5, floor 0.5, head room 2.0, ashlar lined. It ends in a 1 m
  window into the well shaft (x 49.25-50.75), sill 0.75 m over the floor, closed by an iron grate of 2 bars of 1 voxel
  that leave 3 gaps of 0.25 m. A windlass (an oak beam on 2 posts) over the window. The grate is not a way for a player.
- **The slop drain**: a 0.25 m square duct from the kitchen floor at (63.25-63.5, 43.25) south through the wall to
  z 45.75, then west along z 45.5-45.75 to the chute's shaft at x 60.5 (castle-siege.md "Weak spots"). A player cannot
  pass it. It is a weak spot (R6b): an attacker in the chute who carves along it pays less than for solid rock.

Lights: the hearth (warm, radius 5 m). +1.

What it gives the siege: a second way into the hall, from below, that the defenders bar from the hall. The well grate
and the drain are slow ways in for attackers who come up the well or the chute: both end at the barred door. The
kitchen is a defender fallback and a hiding place.

Records it replaces: none (it cuts rock).

### 2.3 The jail (new, under the keep)

A cell block cut into the Anvil's basalt under the keep, next to the undercroft.

- **Box**: x 97.5-106.5, z 35.5-41.75, floor 7, ceiling 9.5. Bedrock and rubble core above 10 stay as they are.
- **Way in**: a passage x 100-101, z 41.75-43 from the undercroft (x 96.5-102.5, z 43-47, floor 7). No door.
- **The guard room**: x 97.5-101, z 39.25-41.75. A table, 2 stools, a key board on the west wall (iron pegs, no
  keys), a weapon rack, a brazier at (98.25, 41).
- **The corridor**: x 101-106.5, z 39.25-41, a torch at (106.25, 40.25) at 8.5.
- **The bars**: iron, 1 voxel bars at 0.25 m along z 39.0-39.125 for the whole length.
- **The cells**, north of the bars:
  - the lord's cell, x 97.5-101 (Wick): a straw pallet, a bucket, tally marks (rows of 1 x 3 voxel cuts in groups of
    5, about 300) on the east wall, "WICK" carved (`Carve`) at 8.5, a dig niche 1 m deep in the north wall at x 99.
  - cell 2, x 101.25-103: its gate stands open (a gap of 0.75 m in the bars). Empty.
  - cell 3, x 103.25-104.75, and cell 4, x 105-106.5: closed, empty, chains (iron voxel lines) on the walls.
- Cell walls are basalt left between the cells, 0.25 m.

Lights: the brazier and the corridor torch. +2. No mechanism: the cell gates are voxels.

What it gives the siege: a dead end with cover under the keep. Wick's dialogue points to the hidden door. It adds no
new way into the keep.

Records it replaces: none (it cuts basalt).

### 2.4 The market (outer ward)

Stalls along the outer ward street, x 56-80, z 8-21.

- **Kept clear**: the street z 11-17.5 (route R1's lane); the old gate's lane x 65.5-70.5, z 0-11; the ramp stair's
  foot x 77-80.5, z 17.5-22.5.
- **Stalls**: each 2.5 x 1.5 m: an oak counter 1.0 m high and 0.5 m deep on the street side, 4 oak posts, an awning
  of cloth stripes at 2.5, sloping to 2.25 at the back. Goods on the counter as voxels.

| Stall | x | z | Goods | Awning |
|---|---|---|---|---|
| N1 baker | 56.5-59 | 8.5-10 | loaves (`wood` voxels), a flour sack | `cloth_ochre` |
| N2 fish | 60-62.5 | 8.5-10 | a tub of `water`, fish (`stone` voxels) | `cloth_indigo` |
| N3 cooper | 72.5-75 | 8.5-10 | small casks | `cloth_crimson` |
| S1 potter | 58-60.5 | 18.5-20 | pots (`brick`) | `cloth_ochre` |
| S2 weaver | 62-64.5 | 18.5-20 | bolts of cloth | `cloth_indigo` |
| S3 fruit | 66-68.5 | 18.5-20 | baskets of `leavesAutumn` voxels | `cloth_crimson` |
| S4 ironmonger | 70-72.5 | 18.5-20 | nothing: empty hooks | none (torn: 2 posts only) |

- **The market cross**: at (65.25, 18.75), between S2 and S3. A round step 1 m across, a granite shaft 0.375 m
  square to 2.5 m, a cross arm. The `market_board` readable is on its east side.
- **Props**: the 5 barrels at x 70-73.5, z 8 move to x 73-76.5, z 7 (behind N3). The prop count stays 48.

Lights: none. The ward's gate lights reach it.

What it gives the siege: low cover (the counters, 1 m) along the street for both sides. The awnings have no collider
(section 4, "Materials (appended ids)"): a player and a spell pass through them, so they add no climbing step. Offline the awnings
burn.

Records it replaces: none. The barrels' props move.

### 2.5 The armory (replaces the barracks lean-to)

The barracks lean-to, x 82.75-95.25, depth 4.5 from z 1.25, becomes a new building kind `FortBuilding::Armory`
(value 6). The lean-to kit (walls, roof, posts) stays. Only the fit-out changes.

- **Forge corner**, west end, x 82.75-85.5: a brick hearth 1.5 x 1.5 m with a hood and a flue through the roof, an
  iron anvil (0.5 x 0.25 m top at 0.75) at (85.5, 2.5), a quench tub (`water` in an oak box), a grindstone (a stone
  disc 0.75 m on an oak frame).
- **Spear racks**, x 87.5-93.5, along the back wall: oak rails at 0.5 and 1.75. 3 spears only (iron and oak lines),
  the rest empty pegs.
- **2 armour stands** (an iron torso of 0.5 x 0.75 m on a post) at (91, 4) and (93, 4).
- **A shield wall**: 6 round shield outlines (`oakIron` discs of 0.5 m) on the east wall.
- The `armory_tally` readable on the rack.
- The barracks' bunks go. The garrison slept in the keep (2.7).

Lights: the forge (orange, radius 5 m). +1.

What it gives the siege: nothing new for the routes. The forge's light marks the ward's east end at night.

Records it replaces: the barracks fit-out (bunks, chests) of the lean-to kit.

### 2.6 The mage tower (new, core north-west)

- **Block**: a new `FortBlock::MageTower` (value 3). An octagon, half 4.5 (x 36.5-45.5, z 32.5-41.5), centre
  (41, 37). Shell 1.25 m: `ashlar` with `graniteQuoin` corners, so inner half 3.25.
- **Kept clear**: the shored bay's lane x 38-42 from the north wall's inner face to z 32.5; the lane between the
  stone stair and the tower, x 33.5-36.5; 3.75 m round the well.
- **Storeys**: floors at 4.0 (core ground), 8.4, 12.8 and the roof deck at 17.2. An open cupola (8 oak posts, a slate
  cone) over the deck to about 21.75.
- **Stair**: a spiral at (39.25, 37), radius 1.25, from 4.0 to 17.2 (`FortStairOf`).
- **Doors**: the ground door on the south face, x 40.5-41.5, a `Door` with a bar inside. The north door at 12.8,
  x 40.5-41.5, a `Door` without a bar, and a plank bridge 1.5 m wide from it to the core's north walk (12.8). The
  bridge spans from z 32.5 to the walk's inner edge (about 2 m; the stage reads it from the wall record).
- **Alchemy (4.0)**: an athanor (a brick cone 1.5 m at (43.5, 35)) with a flue up the shell to the deck, a stone
  bench along the east wall with alembics (`glass` voxels) and jars, a brick scar on the floor.
- **Library (8.4)**: shelves on 5 of the 8 walls, book spines as single voxels of `cloth_crimson`, `cloth_ochre`,
  `cloth_indigo` and `wood`, a lectern, a table. Lessa stands here.
- **The study (12.8)**: Ysolde's desk at (43.5, 39) with the journal. The half-knit ring: a vertical ring, radius
  1 m, 2 voxels thick, centred at (42.5, 14.0, 35.625): its west half `iron`, its east half `crystal` voxels with gaps.
  2 focus stones (`crystal` blocks 0.25 m) on stands.
- **The observatory (17.2)**: an armillary sphere (3 iron rings, radius 0.75 m) and a telescope (a gold tube 1.5 m
  on an oak tripod), pointing north-east.

The ring is plain `iron` and `crystal`, never a conjured id: it never expires and the knit registry never sees it.

Lights: the athanor (orange), the library (warm), the study (blue-violet, from the focus stones). +3, each radius 5 m.

What it gives the siege: a firing post over the core's north-west and the shored bay's exit. A new line for the
defenders from the north walk to the core floor by the spiral, and the same line for an attacker on the walk. The
cupola is the highest view in the core after the keep.

Records it replaces: none. The core's ground in its footprint is open yard today.

### 2.7 The living rooms

Floors and rooms of the keep (block lo 12, hi 34; floors at 17, 23, 29; the room is 10 x 10 m, x 97-107, z 35-45, at
17, and 12 x 12 m, x 96-108, z 34-46, at 23 and 29; the keep's spiral at (105.5, 43.5), radius 1.5).

- **The sanctum (12)**: 3 open strongboxes (`oakIron` boxes 0.75 m, the lids raised) along the north wall, x 98-104,
  z 35.25-36. A brazier at (106, 36). The rest of the floor stays clear (the hold, fight.md "Siege").
- **The guard hall (17)**: spear racks along the west wall, x 97.25, z 36-40; a table at (103, 38) with 2 benches; a
  brazier at (98, 44.5). The 2 crate props at (99, 37) and (99, 43) stay. D2 at (100, 17.25, 42) keeps a clear circle
  of 1.5 m.
- **Floor 23**: a plank partition at x 102 with a door gap at z 38.5-39.5.
  - The king's bedchamber, west: a 4-post bed with `cloth_crimson` curtains at x 96.5-98.75, z 34-36.25; 2 chests at
    the bed's foot; a desk at (100.5, 35) with `king_letter`; a wardrobe at x 96.5-97.25, z 41-43; the crown stand
    at (100.5, 23.25, 44.5), an oak pillar with an empty cushion of `cloth_crimson`; a brazier at (97, 39).
  - The queen's chamber, east: a bed at x 105.5-107.75, z 34-36.25 with `cloth_indigo` curtains, a cradle at
    (104, 35.5), a chest. No light.
- **The solar (29)**: a long table at the room's middle with 6 chairs, a loom by the west window, a tapestry of
  `cloth_indigo` 3 x 2 m on the north wall, a brazier at (98, 44).
- **The chapel** (x 74-80, z 38-43, floor 4, door west, window east): an altar of `ashlar` x 78.75-79.5,
  z 39.75-41.25 under the east window, a `cloth_crimson` cloth on it, 2 candles (single `torch` voxels), the window
  glazed (`glass`); 2 benches at x 75.5-77, z 39 and z 42; the queen's slab in the floor at x 76-78, z 40-41, "ELSA"
  carved flush (`Carve` in the floor's top layer, no change to the walking height).
- **The servants' quarters**: the hall's loft (2.1): 4 straw pallets (`thatch` boxes 0.25 m high), 2 chests, a peg
  rail.

Lights: the bedchamber brazier, the solar brazier, the chapel candles, the sanctum brazier. +4. The guard hall's
brazier is new too, but the keep door's torch (94, 37) already lights the guard hall's door: the guard hall brazier
replaces nothing and is not built unless the light count allows it (open question 13).

What it gives the siege: cover on every keep floor (D2's fight, the climb to the roof). The sanctum stays an open
floor. The bedchamber and the solar are the last rooms before the keep's roof.

Records it replaces: none. The keep floors are empty today except the 2 crates.

## 3. Rules every room keeps

These are checks, not wishes. The tests in "Stages" make each one fire.

1. **Spawn points**: D1 (64, 4, 40), D2 (100, 17.25, 42), D3 (21, 13, 38), D4 (18, 8.8, 4) and A1-A5 do not move.
   No record above the floor within 1.5 m of a D point.
2. **The hall claim**: D1 and the aisle z 39.5-40.75 from the north door to the dais stay clear. The claim rule does
   not change.
3. **The sanctum**: no record inside the sanctum box above its floor except the strip z 35-36.25 along the north
   wall. The hold reads the feet's voxel; a player on a strongbox is inside the box.
4. **Routes**: no record in a route lane (castle-siege.md "Routes"; the street, the gate lanes, the ward and core
   walk lanes, the shored bay lane, the stone stair's lane). The bench's `route` check measures every route before
   and after a stage: a route may not become more than 5 % longer.
5. **Doors**: every room door is at least 1 m wide and 2 m high. Every new door is a plan opening (`FortOpening`),
   so the bench's `interior` and `sealed` checks see it.
6. **The event**: a new room adds no spawn point. Castle people are hidden outside `Open`. Readables work in every
   phase and change no state.
7. **The castle stays inside its records' boxes**: no room record leaves the castle box or meets the dome band.
8. **Cloth never decides the fight**: a cloth voxel has no collider and is not in the cell graph or the load check.
   It burns offline only (sessions run no spread, spread.md).
9. **Readables keep 2 m from every mechanism**, so E never picks the wrong action.

### Reach targets for the bench (G24)

Hollowkeep's plan already walks from D1 (`walkFrom` is D1) to 21 targets, the castle road outside G1 and the camp
among them; the walk's steps are symmetric, so the road reaches every target that D1 reaches (open question 12). Each
room stage adds its targets to `FortPlan::walkTargets`, in plan metres (the plan maps them):

| Stage | Targets (x, y, z) |
|---|---|
| `[room-2]` | the dais (68, 4.5, 40); the gallery (65.5, 7.75, 37.5); the loft (60.5, 7.75, 39) |
| `[room-3]` | the front of each stall: (57.75, 0, 10.75), (61.25, 0, 10.75), (73.75, 0, 10.75), (59.25, 0, 17.75), (63.25, 0, 17.75), (67.25, 0, 17.75), (71.25, 0, 17.75) |
| `[room-5]` | the kitchen (63, 0.5, 40.5); the larder (68, 0.5, 38); the window in the well passage (51.5, 0.5, 40) |
| `[room-6]` | the guard room (99, 7, 40.5); the corridor's end (106, 7, 40) |
| `[room-7]` | the armory (89, 0, 4) |
| `[room-8]` | alchemy (43.5, 4, 37); library (43.5, 8.4, 37); study (43.5, 12.8, 37); deck (43.5, 17.2, 37); the bridge (41, 12.8, 31.5) |
| `[room-9]` | the bedchamber (99, 23, 40); the queen's chamber (104, 23, 38); the solar (101, 29, 40); the chapel (77, 4, 40.5) |

The cells behind the bars are not targets: they are not reachable, on purpose. Cell 2 (open gate) is a target (open
question 4). The Hollowkeep row of `tools/bench-baseline.tsv` stays at 0 defects; a target not
reached is a defect, so it fails G24.

## 4. Data

### Plan

- `FortPart::Interiors` (appended; `kFortParts` 21), so `--fort-parts` can switch the rooms off and the bench can
  compare.
- `FortPlan::rooms`: a list of `FortRoom { name, box, eye, look, floor }` (name is a short id: `hall`, `kitchen`,
  `jail`, `market`, `armory`, `tower-alchemy`, `tower-library`, `tower-study`, `tower-deck`, `guard-hall`,
  `bedchamber`, `queen`, `solar`, `chapel`, `sanctum`). The camera, the castle people and the tests read it. It is
  not in `FortPlanHash`: it changes no voxel.
- `FortPlan::readables`: `{ id, point }`. Not in the hash.
- `FortPlan::walkFrom` and `walkTargets` for Hollowkeep (section 3).
- `FortBuilding::Armory` = 6, `FortBlock::MageTower` = 3 (appended values).
- A new shape `FortShape::Carve` = 13: a record with a box (the face), an axis, a text index and a material. The
  stamper writes the glyphs of the text from a fixed 3 x 5 font (A-Z, 0-9, space) into the face, 1 voxel deep.
- Furniture kits: a table of named kits (`Bench`, `Table`, `Stool`, `Bed`, `Chest`, `Shelf`, `Rack`, `Stall`,
  `Brazier`, `Hearth`, `Cauldron`, `Barrel`, `Throne`, `Lectern`, `Desk`, `Altar`, `Loom`), each a short list of
  boxes in room-local voxels. A helper `Furnish(plan, kit, origin, yaw)` turns a kit into plain `Box` and `Beam`
  records, so the hash sees every furniture voxel.

### Hash rule

`FortPlanHash` hashes the records, so it sees furniture and `Carve` records. It does not see the stamper's tables
(the lean-to kits today, and the glyph font and the text table from `[room-1]`). Add `kFortStampRevision`, a constant
mixed into `FortPlanHash`. Bump it whenever a stamper table changes. Put the text table in the plan (records refer to
it by index) so a text change changes the hash directly.

### Materials (appended ids)

Built in `[room-1]` at the fixed ids 99-101 (`kClothFirstId`), directly after the goblins' blood id 98.

| Name | Colour (sRGB) | Flags | Notes |
|---|---|---|---|
| `cloth_crimson` | (150, 28, 36) | as `leaves` (no collider, weightless, particles only; the foliage fire class) | banners, the canopy, curtains, awnings |
| `cloth_ochre` | (196, 150, 52) | as `leaves` | awnings, book spines |
| `cloth_indigo` | (52, 56, 120) | as `leaves` | awnings, the tapestry, curtains |

The spread table gives them the foliage fire class (spread.md). `MaterialTableHash` changes.

### The game

- `--camera room:<name>`: the eye and look of `FortPlan::rooms[name]` on the world map (`--land assets/world`). It
  sets the same fixed camera as the other presets, so a screenshot is the same each run.
- Castle people: `Villagers` loads `PlanCastleFolk`'s list after the village's, with the height ray of section 1,
  and the phase rule. A log line: `Castle folk: N placed, M dialogues loaded, R readables`.
- Readables: `[E] Read` within 2 m; the text in the dialogue box; `assets/lore/<id>.txt`.

### Mechanisms

`sim::HollowkeepTemplate` adds 5: the kitchen door and its bar (`[room-5]`), the tower's ground door, its bar and the
north door (`[room-8]`). Built 14 becomes 19, designed 44 becomes 49. Props stay 48 (only moved).

## 5. Budget

All numbers are (e) until the stage that builds a room measures it.

### Chunk store (stay under 7 000)

A room in rock or in open air turns uniform chunks into mixed ones. A room inside a shell that is already mixed
(the hall, the keep, the chapel, the lean-tos) adds none.

| Room | New mixed chunks (e) | Why |
|---|---|---|
| Mage tower | 30-45 | 9 x 9 m by 18 m of open air today, 3 x 3 x 5 chunks, some already mixed by the ground |
| Jail | 6-12 | basalt, 9 x 6 m by 2.5 m |
| Kitchen and well passage | 6-10 | rock under the hall and the core yard |
| Market | 0-4 | at the ward's floor, already mixed |
| Armory, hall, keep rooms, chapel | 0 | inside mixed chunks |
| Total | 45-70 | |

The peak today is 6 744 (the tunnel's cleft, castle-siege.md "Relief as built"). With all rooms in view it becomes
about 6 810 (e), under 7 000. `[room-10]` measures the `store a/b` line at the 4 views that castle-siege.md measures,
plus `room:tower-deck`.

### Lights

| | Count |
|---|---|
| Today | 14 |
| `[room-2]` hall | +0 (the fireplace replaces the torch) |
| `[room-5]` kitchen | +1 |
| `[room-6]` jail | +2 |
| `[room-7]` armory | +1 |
| `[room-8]` mage tower | +3 |
| `[room-9]` sanctum, bedchamber, solar, chapel | +4 |
| Total | 25 |

The renderer shadows the 32 nearest lights in the frustum (`kMaxShadowedLights`). Interior lights use a radius of
5 m, so they light only their room. From the core's yard about 12 castle lights are in view (e). Raise the caps test
(`Hollowkeep.TheGuardroomsLeverLightsAndPropsStayUnderTheCaps`) from 16 lights to 28 in `[room-5]`. `[room-10]`
measures the GPU passes with `--camera room:hall` and `room:tower-study` on the UHD 620. If the light pass grows by
more than 0.10 ms, cull interior lights by their room box (the light is in the list only while the camera is in its
room or within 8 m of its door).

### Records and time

- About +400 records (e): hall 50, market 60, kitchen 50, jail 45, armory 30, tower 110, living rooms 70. The plan has
  about 550 today (e).
- Plan time: 51 ms at 317 records (castle-siege.md "The site as built"). Target: under 90 ms with the rooms.
- Chunk cost round the castle's middle: 158 us today. Target: at most 170 us. If it grows past that, give the
  stamper a record index per chunk column for `FortPart::Interiors`.

### Golden hashes and versions

| Value | Changes | Stage |
|---|---|---|
| `kFortGoldenHash` (`Fort.GoldenHash`) | yes, with every room stage | `[room-1]`-`[room-9]` |
| `kFortStampRevision` | new; bumped when a stamper table changes | `[room-1]` |
| `voxel::MaterialTableHash`, `sim::SpellTableHash` | yes (3 cloth ids and their bore cost) | `[room-1]` |
| `kLandGoldenHash` | yes (it folds `kFortGoldenHash`) | each room stage |
| `buildHash` | yes (it folds both) | each room stage |
| `kLandStructuresGoldenHash` | yes in `[room-1]` only: `FortPlanHash` mixes `kFortStampRevision` into every plan's hash | `[room-1]` |
| `kGeneratorGoldenHash` | no | - |
| `net::kProtocolVersion` | no (people and readables are local) | - |
| `sim::kPlayerRuleRevision` | no | - |

A changed `buildHash` means a session server and its clients need the same build: the owner's live server and the
friends' build move together, as with every castle stage.

## Stages

Each stage is one commit in each repository (engine first). Each stage runs `tools/verify.sh quick` and G24, and
names a camera for the screenshot (`G --frames 600 --land assets/world --camera room:<name> --screenshot <name>.png`;
`G` is `./build/Shredborne --headless --validation`).

**Before Saturday 2026-12-05** (`[room-1]`-`[room-4]`: plan data and rooms inside shells that already exist; no new
block, no new mechanism, no light count change):

| ID | Stage | Tests (new) | Bench | Camera | Est. |
|---|---|---|---|---|---|
| `[room-1]` (built 2026-12-03, not reviewed) | Plumbing: `FortPart::Interiors`, `FortPlan::rooms`, `readables`, Hollowkeep's `walkFrom`; `FortShape::Carve` with the font and the text table; `kFortStampRevision`; the 3 cloth materials; `--camera room:<name>` | `Fort.CarveWritesTheGlyphsOfItsText`, `Fort.StampRevisionChangesThePlanHash`, `Materials.ClothHasNoColliderAndBurns`, `Fort.EveryRoomBoxLiesInsideTheCastleBox` | walkFrom stands (no `no start`) | `room:hall` (today's hall) | 0.5 day |
| `[room-2]` (built 2026-12-03, not reviewed) | The king's hall: the loft and the gallery, the dais, the throne and canopy, the law, the fireplace and stack, banners, benches | `Fort.TheHallAisleAndD1StayClear`; the caps test unchanged (14 lights, 48 props) | dais, gallery, loft | `room:hall` | 1 day |
| `[room-3]` (built 2026-12-03, not reviewed) | The market: 7 stalls, the cross, the barrels moved | `Fort.NoMarketRecordInTheStreetOrTheLanes` | 7 stall fronts | `room:market` | 0.5 day |
| `[room-4]` (built 2026-12-03, not reviewed) | Castle people and readables: `PlanCastleFolk` (Dobbin, Anselm now; Wick and Lessa when their rooms exist), the height ray, the phase rule, `[E] Read`, `assets/lore/`, the 4 dialogue files, the 2 village nodes | `CastleFolk.AtMostFourAndEachStandsOnItsFloor`, `CastleFolk.OnlyPeopleWhoseRoomExistsArePlaced`, `CastleFolk.HiddenOutsideTheOpenPhase`, `Fort.ReadablesKeep2mFromEveryMechanism`; the `Castle folk:` log line in docs/verify.md | none | `room:market`, `room:chapel` | 1 day (stretch for Saturday) |

**After Saturday** (`[room-5]`-`[room-10]`: rooms cut into rock, a new block, new mechanisms and lights):

| ID | Stage | Tests (new) | Bench | Camera | Est. |
|---|---|---|---|---|---|
| `[room-5]` (built 2026-12-03, not reviewed) | The kitchen: the cut, the spiral, the door and bar, the hearth under the fireplace, the oven, the larder, the well passage and grate, the slop drain (weak spot R6b); the caps test to 28 lights | `Fort.TheKitchenMeetsTheHallOnlyAtItsDoor`, `Fort.TheWellGrateIsNoWay`; the weak spot test of castle-siege.md "Weak spots" for R6b (its part releases within limits); the caps test at 19 mechanisms when `[room-8]` lands, 16 now | kitchen, larder, well window; route R6b added to the bench routes | `room:kitchen` | 1.5 days |
| `[room-6]` (built 2026-12-03, not reviewed) | The jail: the cut, the guard room, the corridor, the bars, the 4 cells, Wick's marks and niche; Wick placed | `Fort.TheJailStaysInsideTheBasalt` (no jail record within 1 m of the crag's face; the bench's `sealed` check too) | guard room, corridor end | `room:jail` | 1 day |
| `[room-7]` (built 2026-12-03, not reviewed) | The armory: `FortBuilding::Armory`, the forge corner, racks, stands, shields | `Fort.TheArmoryKeepsTheLeanTosShell` | armory | `room:armory` | 0.5 day |
| `[room-8]` (built 2026-12-03, not reviewed) | The mage tower: `FortBlock::MageTower`, the octagon, the spiral, 3 doors, the bridge, the 4 storeys, the cupola, the ring; Lessa placed | `Fort.TheMageTowerKeepsTheShoredBayLaneClear`; the bench's `steps` check on its spiral; a G29 run: the D1-to-D3 defender route and every attacker route within 5 % of the times before | 5 targets | `room:tower-study`, `room:tower-deck` | 2-3 days |
| `[room-9]` (built 2026-12-03, not reviewed) | The living rooms: the sanctum's boxes, the guard hall, floor 23, the solar, the chapel, the servants' loft | `Hollowkeep.TheSanctumFloorStaysClear`, `Fort.D2KeepsItsClearCircle` | 4 targets | `room:bedchamber`, `room:solar`, `room:chapel`, `room:sanctum` | 1.5 days |
| `[room-10]` | Measure and tune: the `store a/b` peak, the light pass, the plan time, the chunk cost, the G29 matrix before and after; the owner walks every room (docs/owner-checks.md, a new item) | none new | the Hollowkeep row at 0 | every `room:` camera | 1 day |

Each stage also updates this document's "Stages" state, ROADMAP "Now" and the test count.

### As built

- `[room-1]` (2026-12-03): `FortShape::Carve` (13) writes the glyphs of `FortPlan::texts[text]` (`FortGlyph`, A-Z, 0-9
  and the space) into one voxel layer that the record decides itself (on a wall the layer on the right of `b`, the
  rows falling from `hi`; on a floor the row under `hi`, the rows along `out`); its bounds only limit it.
  `FortPlanHash` mixes `kFortStampRevision` (1) and the texts; rooms and readables stay out of it. `FortPlan::rooms`
  holds `hall`, `chapel` and `sanctum` (the rooms that exist); `FindFortRoom` finds one by name. The cloth ids are
  99-101 (`kClothFirstId`), bore cost 3 each. `--camera room:<name>` takes the room's eye and look; an unknown name
  fails an expectation. `walkFrom` stays D1 (open question 12).
- `[room-2]` (2026-12-03): the hall's upper floor is split into the loft (x 58.75-62.25) and the gallery (z
  36.75-38.25) with a rail; the dais has 2 steps to 4.5; the throne, its gold crest and a cloth canopy stand on it.
  The fireplace on the south wall has an ashlarDark hearth, a soot back, a hood and a brick stack to 17.25; its embers
  light replaces the torch at (64, 43.25), and the east torch moves to (69.25, 42.75), so the castle keeps 14 lights.
  3 banners with gold anvils, 2 benches (the north one in 2 halves, so the way from the north door stays open) and the 4 lines of the law ("WHO HOLDS / THE HALL / HOLDS / THE RIDGE",
  ashlarDark, carved into the east gable's inner face, tops 11.875 to 9.625: at the design's 9.0 the gallery's
  rail hid "THE RIDGE") are built. The bench's reach targets are the dais, the gallery
  and the loft. The records are in `FortPart::Interiors`; the gable stays in `FortPart::Rooms`.
- `[room-3]` (2026-12-03): 7 stalls as the table in "The market" gives them. Each has an oak counter 1 m high on the
  street's side with a plank front, 4 posts (2.5 m at the front, 2.25 m at the back) and an awning in 2 steps of
  cloth stripes 0.5 m wide (the stall's colour and ochre; crimson on an ochre stall). The goods are boxes on the counter
  and behind it: loaves and a flour sack, a tub of water and fish, casks, pots, bolts of cloth, baskets of fruit. The
  ironmonger's stall keeps its 2 front posts, a bar and 5 empty iron hooks, with no awning. The market cross is a
  granite step 1 m across, a shaft to 2.5 m, an arm, and an oak board on its east side. The 5 barrels stand at x 73-76.5,
  z 7 (the props stay 48). `FortPlan::rooms` has `market`. The bench's reach targets are the 7 stall fronts.
- `[room-4]` (2026-12-03): `voxel::PlanCastleFolk` places the people of the table in "Castle people" whose room is in
  `FortPlan::rooms` (today Brother Anselm and Dobbin; Wick waits for `jail`, Lessa for `tower-library`), at most
  `kMaxCastleFolk` 4, with seeds after the village's 8. `sim::CastleFolkShown(session, phase)` is the phase rule. The
  game's `Villagers` places them after the village's people, lays each on the floor under a ray from 1.5 m over its plan
  floor and logs `Castle folk: N placed, M dialogues loaded, R readables (...)`. `FortPlan::readables` holds the notes
  whose room exists (today `market_board`; the other 4 come with their rooms). Within 2 m of a note, when no person is
  faced, the HUD shows `[E] Read`, and E opens `assets/lore/<id>.txt` in the dialogue box (`[E] Close` when the note
  has no answers). The 4 dialogue files and the innkeeper's and the smith's new nodes are in `assets/dialogue/`. The
  game's `--villagers N` script also presses E 1 m from the first note.
- Measured after `[room-4]` (2026-12-03, world map, dev build on the Windows PC, another worktree's build on the
  machine): 765 records planned in 65 ms (the target is under 90 ms); the chunks round the castle's middle cost 151 us
  each against 79 us without the castle (the target is at most 170 us). The castle keeps 14 lights and its prop spots (45 props stand on the world map, as before the rooms).
  The offline game's store holds 6 399 slots at `room:hall`, 6 375 at `room:market`, 6 575 at `room:chapel`, 6 752 in
  the tunnel's cleft (6 744 before the rooms), 6 659 on the ring road by the camp and 6 075 over the outer ward: under
  7 000. The bench's fort run takes 5.5-6.4 s with 0 defects.
- `[room-5]` (2026-12-03): the kitchen as "The kitchen" gives it. The partition's door is a `Door` mechanism hinged at
  (61.875, 41.25) with its bar on the spiral's side at (61.5, 42.625): 16 mechanisms (6 doors, 4 bars). The spiral
  stands at (60, 42.25) and climbs from 0.5 to 4.0, its top step facing the hall's floor to the east. The partition's north arm
  is at z 40.5-40.75, so the well passage's mouth keeps its 1 m. The grate has 2 bars, not 3: bars 0.125 m apart are
  a near miss for the bench's seam check. The casks are 0.5 m deep with 0.25 m between them for the same reason. The
  hearth's embers light (64.875, 1.0, 42.875), radius 5 m, makes 15 lights; the caps test allows 28. The drain is
  air 0.25 m square from (63.25-63.5, 43.25) to z 45.75, then west to x 60.5; route R6b runs from a ledge at
  (60, 0.5, 46) in the chute to the kitchen. `Hollowkeep.TheSlopDrainIsAWeakSpot`: a blast in the duct carves fewer
  voxels than one in the rock beside it, its largest piece is under 45 000 voxels and the load check releases nothing.
- Measured after `[room-5]` (2026-12-03, as after `[room-4]`): 826 records planned in 60 ms; the chunks round the
  castle's middle cost 143 us (74 us without the castle). The offline game's store holds 6 452 slots at
  `room:kitchen`, 6 413 at `room:hall`, 6 579 at `room:chapel`, 6 779 at the tunnel's mouth (camera
  `-176,22,-172,-0.9,-0.2`), 6 663 by the camp (`-140,23,-190,0.6,-0.15`) and 6 159 over the outer ward
  (`-110,45,-150,1.2,-0.5`): under 7 000. The bench's fort run takes 5.3 s with 0 defects.
- `[room-6]` (2026-12-03): the jail as "The jail" gives it. The bars are one iron row along z 39.0-39.125 with a slot
  of 1 voxel every 0.25 m under a top rail (separate bars 1 voxel apart are near misses for the bench), and cell 2's
  gate is a gap of 0.75 m. The tally marks use 2 new glyphs of `FortGlyph`: '|' (2 marks) and '!' (1 mark), each 3
  voxels high, so "||!" is a group of 5. Wick's cell has 4 rows of 2 groups on its east wall, 4 rows of 9 marks beside
  the niche on its north wall and a row of 2 groups over "WICK" on its west wall: 86 marks, not the 300 of the design
  (more rows would cut the cell's walls to a lattice). `kFortStampRevision` is 2 (the
  font changed), so `kLandStructuresGoldenHash` and the wayside, lived-in, village, dungeon and village ring goldens
  change again. The guard room's brazier is at (98.25, 41) and the corridor's torch on the east wall at (106.5, 40.25),
  8.5 m: 17 lights. The key board has 3 empty pegs. `PlanCastleFolk` places Wick (3 castle people). The reach targets
  are the guard room, the corridor's end and cell 2. `Fort.TheJailStaysInsideTheBasalt` checks a solid shell from
  1 voxel to 1 m round the jail's box (except the passage, the undercroft's spiral and the niche).
- Measured after `[room-6]` (2026-12-03): 919 records planned in 61 ms; 140 us a chunk round the castle's middle (72
  us without it). The store holds 6 594 slots at `room:jail`, 6 466 at `room:kitchen`, 6 793 at the tunnel's mouth,
  6 677 by the camp and 6 173 over the outer ward. The bench's fort run takes 5.2 s with 0 defects.
- `[room-7]` (2026-12-03): the barracks lean-to is `FortBuilding::Armory` (6). Its kit is the lean-to's (walls, roof,
  posts) with 1 storey (no upper floor, no stair) and the hearth of the forge and the kitchen (a brick hearth with a
  hood and a flue at t = 1 m); its floor stays planks. `kFortStampRevision` is 3, so the land structure goldens change
  again. The fit-out: embers in front of the hood, an anvil on a block at (85.5, 2.5), a quench tub of water, a
  grindstone (a square stone between 2 oak posts), 2 rails at 0.5 and 1.75 on 2 uprights along the back wall with 3
  spears and 7 empty pegs, 2 armour stands at (91, 4) and (93, 4), and 6 shields in 2 rows on the east wall. The
  forge light (embers, radius 5 m) at (83.75, 1.25, 2.875) makes 18. `armory_tally` stands at (88, 0, 4.5); the
  reach target is (89, 0, 4).
- Measured after `[room-7]` (2026-12-03): 960 records planned in 59 ms; 140 us a chunk round the castle's middle (72
  us without it). The store holds 6 406 slots at `room:armory`, 6 793 at the tunnel's mouth, 6 677 by the camp and
  6 173 over the outer ward. The bench's fort run takes 6.3 s with 0 defects (the machine was busy with another
  build).
- `[room-8]` (2026-12-03): the mage tower as "The mage tower" gives it. `FortBlock::MageTower` (3) is an octagon
  (`kMageTowerShell` 1.25 m, no batter, graniteQuoin on the 8 corners, a parapet 1 m high round the deck). Its floors
  are planks on joists at 8.4 and 12.8 and an ashlar slab at 17.2; `FortStairOf` puts its spiral 1.75 m west of the
  middle (`kMageTowerStairOffset`), so the spiral stands at (39.25, 37). The ground door has its bar at (40.125, 39.875);
  the north door has none (19 mechanisms: 8 door leaves, 5 bars). The bridge is planks x 40.25-41.75 from the north
  wall's inner face (z 30) to the door, on 2 stringers with a rail each side. The ring is 2 voxels thick at z 35.625,
  not 1 voxel at z 35.5: a 1-voxel ring on the grid's rows touches itself only at its corners (floating pieces for the
  bench), and at 35.5 it was a near miss to the athanor's flue. Its rows span every x the ring has in their band, on the
  voxel grid, so the 2 halves mirror each other; the crystal half's gaps are in its south layer. The telescope is 2
  gold tubes under 1 m that meet over the tripod (a beam of 1 m or more needs a rest at each end). The armillary
  stands on a voxel's centre at (42.3125, 38.8125), and its diagonal sides are 2 voxels across, so each ring is one
  piece. The bench's "roof on block" seam leaves out the tower's cone: it is a cupola on 8 posts, and the floating
  check sees the posts. The west focus stone has a torch voxel on it for the study's light (21 lights). The core's
  ward point and its reach target move from (45, 4, 36) to (47, 4, 36): the old point is in the tower's shell.
- Measured after `[room-8]` (2026-12-03): the bench's route walks are the same with and without the tower (G2's
  winch room 133.00 m, the barbican's walk 141.75 m, G3's murder room 39.88 m, the north walk at T2 94.88 m, the
  postern 81.75 m, the sanctum 59.00 m; R1 292.00 m, R2 23.88 m, R3 39.62 m, R4 14.50 m, R5 52.88 m, R6b 7.62 m).
  G29 does not exist yet: the D1-to-D3 walk, measured with a defence at (21, 13, 38) added for the run only, is 65.25
  m with and without the tower. 1 151 records planned in 61 ms; 139 us a chunk round the castle's middle (73 us
  without it). The store holds 6 341 slots at each of the 4 `room:tower-*` cameras and 6 578 over the core from the
  south-east (camera `-146,55.7,-171,-2.33,-0.52`). The bench's fort run takes 5.7-6.6 s with 0 defects.
- `[room-9]` (2026-12-03): the living rooms as "The living rooms" gives them, on the keep's floors as the block stamps
  them: the walking heights are 12, 17.25, 23.25 and 29.25 (not 17, 23 and 29), and the reach targets use them. The
  sanctum has 3 open `oakIron` strongboxes at x 98.5-103.5, z 35.25-36, their lids raised against the north wall, and a
  brazier at (106, 36): all in the strip. The guard hall has a rack of 4 spears on 2 rails at x 97, z 36-39.25 (clear of
  the west slit), a table at (103, 38) and 2 benches; it has no brazier (open question 13). Floor 23's partition is
  planks at x 102-102.25 with a door 1 m wide and 2.25 m high at z 38.5-39.5 (a `FortOpening`). The king's bedchamber
  has the bed with crimson curtains, 2 chests at its foot, the desk on the north wall with a stool, the wardrobe at x
  96-96.75, z 40-41.75 (against the wall, between the 2 west windows; at z 41-43 it covered a window) and the crown
  stand with its empty cushion. `king_letter` stands at (100.5, 23.25, 35). The queen's chamber has her bed with indigo
  curtains, the cradle and a chest. The solar's long table runs along z at x 102.75-103.75 with 3 chairs either side,
  so the reach target (101, 29.25, 40) stays clear; the loom stands by the west window, the tapestry between the north
  windows. In the chapel the altar is x 78.5-79.25 (inside the east wall's face), the benches stand against the north
  and south walls (no 1 voxel gap), the window has 1 layer of glass, and the slab is ashlar at x 75.875-78, z
  40.125-41 with "ELSA" carved `ashlarDark` into its top layer (a `Carve` on a floor, rows to the south). The loft has
  4 pallets against its south wall, 2 chests at their feet and a peg rail on the west wall; the way from its stair to
  the gallery stays clear. The braziers of the sanctum, the bedchamber and the solar and the chapel's candles have a
  radius of 5 m: 22 lights. No stamper table changed, so `kFortStampRevision` stays 3. The reach targets are the
  bedchamber, the queen's chamber, the solar and the chapel; `FortPlan::rooms` adds `guard-hall`, `bedchamber`,
  `queen` and `solar`. `Hollowkeep.TheSanctumFloorStaysClear` checks the sanctum box's voxels up to 2 m (except the
  strip and the 2 stairs); `Fort.D2KeepsItsClearCircle` checks D2's circle and the rooms' pieces.
- Measured after `[room-9]` (2026-12-03): 1 084 records planned in 66 ms; 155 us a chunk round the castle's middle (80
  us without it). The store holds 6 656 slots at `room:bedchamber` and `room:solar`, 6 596 at `room:queen`, 6 664 at
  `room:guard-hall`, 6 640 at `room:sanctum`, 6 595 at `room:chapel` and 6 429 at `room:hall`. The bench's fort run
  takes 5.8 s with 0 defects (the quick bench 8.3 s in all, run alone).
- Measured after `[room-8]` and `[room-9]` together (2026-12-03): 25 lights (18 + 3 + 4) and 19 mechanisms.

## Rejected alternatives

- **Rooms as a separate prefab layer over the stamped castle** (glTF models placed at load). Rejected: the castle's
  voxels must be one generator output (hashes, saves, session terrain), and prefabs would need a second path for
  carving and the bench.
- **Cloth as a solid material**. Rejected: awnings and banners would be free climbing steps and spell cover, and the
  routes would change.
- **Castle people as goblin-style sim characters**. Rejected: they need no body, no fight and no wire. The villager
  system already does all they need.
- **A new spawn point in the mage tower**. Rejected: the event's spawn table is tuned (castle-siege.md "Spawn
  points"), and the tower is 1 spiral away from the north walk.
- **The kitchen as a lean-to in the core yard**. Rejected: the yard is the defenders' lane between the hall, the well
  and the stone stair, and the story wants the kitchen under the hall.

## Open questions (with the answer we recommend)

All 14 are settled with the recommended answer (2026-12-03, the standing rule: the recommended answer when the stage
starts). Each item ends with what the stages built. Item 12 differs from its text: see there.

1. **New cloth ids, or reuse `wattleDaub` and `thatch` for cloth?** Recommended: 3 new ids. The castle needs colour
   that no existing id has, and the foliage flags keep cloth out of the fight.
   Settled: 3 new ids. They are set at the fixed ids 99-101, not appended after the last id: id 98 stays free for the
   blood id of the goblin branch, so the merge renumbers nothing (`kClothFirstId`).
2. **Castle people during a siege?** Recommended: hidden outside `Open`. Figures in a fight confuse targets, and they
   have no body to hit.
   Settled: hidden outside `Open` (`[room-4]`).
3. **Is the slop drain (R6b) a real route?** Recommended: yes, as a slow weak spot that ends at the kitchen's barred
   door. If G29 shows attackers take it more than 20 % of runs, make its duct 0.125 m.
   Settled: yes (`[room-5]`).
4. **Is cell 2 (open gate) a reach target?** Recommended: yes. It shows players that the bars are not all closed.
   Settled: yes (`[room-6]`).
5. **A defender spawn in the kitchen or the tower?** Recommended: no ("Rejected alternatives").
   Settled: no.
6. **Fire in the rooms offline?** Recommended: yes for cloth and wood furniture (the spread rules already burn wood).
   Sessions keep spread off, so the siege does not change.
   Settled: yes. Cloth is in the foliage fire class from `[room-1]`.
7. **Mage tower height?** Recommended: deck at 17.2 and the cupola to about 21.75, under the keep's 34, so the keep
   stays the skyline.
   Settled: the deck at 17.2 and the cupola to about 21.75 (`[room-8]`).
8. **Readables in a session?** Recommended: yes in every phase. Reading changes no state and sends nothing.
   Settled: yes, in every phase (`[room-4]`).
9. **Kitchen under the hall or beside it?** Recommended: under it ("Rejected alternatives"). It gives the hall a second door that
   only the defenders control.
   Settled: under it (`[room-5]`).
10. **Inscription font?** Recommended: 3 x 5 voxels, capitals and digits only. A 5 x 7 font is 2.7 times the voxels
    and does not fit the gable.
    Settled: 3 x 5 voxels, capitals and digits (`FortGlyph`, `[room-1]`).
11. **What happens to the old forge lean-to (x 43-49.25)?** Recommended: it stays as the farrier's smithy by the
    stables. The armory has its own forge corner.
    Settled: it stays as the farrier's smithy.
12. **Hollowkeep's `walkFrom` outside G1 or inside?** Recommended: outside, on the castle road. If the drawbridge or a
    slot blocks the walk, move it into the outer ward behind G1 and say so in the stage's as-built text.
    Settled differently, because the code read at `b06113f` was not as the text says: `walkFrom` is D1 already, and the
    bench times the defence points (`interior`) from it, so it stays D1. The castle road outside G1 (`arrive`, plan
    (-12, -1, 12)) and the camp are reach targets from D1 already. The walk's steps are symmetric (the same step and
    head room up and down), so a walk from the road reaches each target that the walk from D1 reaches.
13. **The guard hall brazier (the 26th light)?** Recommended: leave it out until `[room-10]` measures the light pass.
    Settled: left out until `[room-10]`.
14. **Does the goblin chief's crown tie to the story in game?** Recommended: yes, in words only: Wick, the
    `king_letter` and the empty stand name it. A crown item or a return quest is a later design.
    Settled: words only (`[room-4]`, `[room-6]`, `[room-9]`).
